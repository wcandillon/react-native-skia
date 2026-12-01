#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "RNSkAsync.h"
#include "RNSkGraphiteProducer.h"
#include "RNSkGraphiteTarget.h"
#include "RNSkPlatformContext.h"
#include "RNSkView.h"
#include "api/JsiSkGraphiteContext.h"
#include "api/JsiSkNativeObjects.h"

#include "jsi/ViewProperty.h"
#include <jsi/jsi.h>

namespace RNSkia {

namespace jsi = facebook::jsi;

using RNSkViewInfo = struct RNSkViewInfo {
  RNSkViewInfo() { view = nullptr; }
  std::shared_ptr<RNSkView> view;
  std::unordered_map<std::string, RNJsi::ViewProperty> props;
  // The waits for a frame made before the view registered (see
  // RNSkJsiViewApi::whenFrameReady), handed to it when it does.
  std::vector<std::function<void()>> frameReadyWaits;
};

class ViewRegistry {
public:
  static ViewRegistry &getInstance() {
    static ViewRegistry instance;
    return instance;
  }

  ViewRegistry(const ViewRegistry &) = delete;
  ViewRegistry &operator=(const ViewRegistry &) = delete;

  // The id of a view about to mount. Ids are handed out here, once for the
  // life of the process, rather than counted by each JS runtime from the
  // same start: this registry outlives a reload, and the views of the bundle
  // being replaced leave it (as tombstones, see removeViewInfo) while the
  // new bundle is already mounting. A view counted from the same start as
  // its predecessor would hand its first picture to the predecessor's
  // tombstone and show nothing until its next one (#4312).
  size_t allocateId() { return _nextId.fetch_add(1); }

  void removeViewInfo(size_t id) {
    std::unique_lock<std::shared_mutex> lock(_mutex);
    _registry.erase(id);
    // Remember that this id was explicitly unregistered. Property updates
    // can arrive after unregistration (e.g. a Reanimated worklet setting the
    // picture racing with unmount); without a tombstone they would recreate
    // the entry and its props (an SkPicture retaining every image it draws)
    // would stay in this global registry forever.
    _unregistered.insert(id);
  }

  // Execute a function while holding the registry lock.
  // When `revive` is true (registration paths), a previously unregistered id
  // becomes valid again; otherwise calls for unregistered ids receive a
  // transient info object that is not stored in the registry.
  template <typename F>
  auto withViewInfo(size_t id, F &&func, bool revive = false)
      -> decltype(func(std::shared_ptr<RNSkViewInfo>())) {
    std::unique_lock<std::shared_mutex> lock(_mutex);
    if (revive) {
      _unregistered.erase(id);
    }
    auto it = _registry.find(id);
    std::shared_ptr<RNSkViewInfo> info;
    if (it != _registry.end()) {
      info = it->second;
    } else {
      info = std::make_shared<RNSkViewInfo>();
      if (_unregistered.find(id) == _unregistered.end()) {
        _registry[id] = info;
      }
    }
    return func(info);
  }

  // Runs func on an existing entry under the registry's shared lock. Unlike
  // withViewInfo(), this never creates an entry: func is not called for an
  // unknown id. Other readers may hold the entry at the same time, so func
  // must not modify it; the objects its props reference may be modified
  // under their own lock.
  template <typename F> void withExistingViewInfo(size_t id, F &&func) {
    std::shared_lock<std::shared_mutex> lock(_mutex);
    auto it = _registry.find(id);
    if (it != _registry.end()) {
      func(it->second);
    }
  }

  // Read-only lookup: never creates a registry entry.
  std::shared_ptr<RNSkView> getView(size_t id) {
    std::shared_lock<std::shared_mutex> lock(_mutex);
    auto it = _registry.find(id);
    return it != _registry.end() ? it->second->view : nullptr;
  }

  // The views registered right now, for a call on each of them outside of
  // the registry lock. Any thread.
  std::vector<std::shared_ptr<RNSkView>> getViews() {
    std::vector<std::shared_ptr<RNSkView>> views;
    std::shared_lock<std::shared_mutex> lock(_mutex);
    views.reserve(_registry.size());
    for (const auto &entry : _registry) {
      if (entry.second->view != nullptr) {
        views.push_back(entry.second->view);
      }
    }
    return views;
  }

  void clear() {
    std::unique_lock<std::shared_mutex> lock(_mutex);
    _registry.clear();
    _unregistered.clear();
  }

private:
  ViewRegistry() = default;
  mutable std::shared_mutex _mutex;
  std::unordered_map<size_t, std::shared_ptr<RNSkViewInfo>> _registry;
  std::unordered_set<size_t> _unregistered;
  std::atomic<size_t> _nextId{1000};
};

class RNSkJsiViewApi : public JsiSkNativeObject<RNSkJsiViewApi> {
public:
  static constexpr const char *CLASS_NAME = "ViewApi";

  /**
   Returns the id for a view about to mount, unique for the life of the
   process (see ViewRegistry::allocateId).
   */
  JSI_HOST_FUNCTION(allocateNativeId) {
    return jsi::Value(
        static_cast<double>(ViewRegistry::getInstance().allocateId()));
  }

  /**
   Sets a custom property on a view given a view id. The property name/value
   will be stored in a map alongside the id of the view and propagated to the
   view when needed.
   */
  JSI_HOST_FUNCTION(setJsiProperty) {
    if (count != 3) {
      _platformContext->raiseError(
          std::string("setJsiProperty: Expected 3 arguments, got " +
                      std::to_string(count) + "."));
      return jsi::Value::undefined();
    }

    if (!arguments[0].isNumber()) {
      _platformContext->raiseError(
          "setJsiProperty: First argument must be a number");
      return jsi::Value::undefined();
    }

    if (!arguments[1].isString()) {
      _platformContext->raiseError("setJsiProperty: Second argument must be "
                                   "the name of the property to set.");

      return jsi::Value::undefined();
    }

    auto nativeId = arguments[0].asNumber();

    // Safely execute operations while holding the registry lock
    ViewRegistry::getInstance().withViewInfo(
        nativeId, [&](std::shared_ptr<RNSkViewInfo> info) {
          auto name = arguments[1].asString(runtime).utf8(runtime);
          info->props.insert_or_assign(
              name, RNJsi::ViewProperty(runtime, arguments[2]));
          // Now let's see if we have a view that we can update
          if (info->view != nullptr) {
            // Update view!
            info->view->setNativeId(nativeId);
            info->view->setJsiProperties(info->props);
            info->props.clear();
          }
          return nullptr; // Return type for template deduction
        });

    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(requestRedraw) {
    if (count != 1) {
      _platformContext->raiseError(
          std::string("requestRedraw: Expected 1 arguments, got " +
                      std::to_string(count) + "."));

      return jsi::Value::undefined();
    }

    if (!arguments[0].isNumber()) {
      _platformContext->raiseError(
          "requestRedraw: First argument must be a number");

      return jsi::Value::undefined();
    }

    // find Skia View
    int nativeId = arguments[0].asNumber();
    auto view = ViewRegistry::getInstance().getView(nativeId);
    if (view != nullptr) {
      view->requestRedraw();
    }
    return jsi::Value::undefined();
  }

  /**
   Reads the given shared values into the recording held for the view and
   schedules a redraw. Called from the Reanimated mapper on every frame; the
   only things crossing runtimes are the view id, the recording id and the
   shared values. The recording is either owned by the view or, until the
   view registers, queued for it in the registry. Updates for a recording
   that is neither (a stale mapper, a view that has been torn down) are
   ignored.
   */
  JSI_HOST_FUNCTION(applyUpdates) {
    if (count != 3 || !arguments[0].isNumber() || !arguments[1].isNumber() ||
        !arguments[2].isObject() ||
        !arguments[2].asObject(runtime).isArray(runtime)) {
      _platformContext->raiseError(
          "applyUpdates: expected (nativeId: number, recorderId: number, "
          "values: SharedValue[])");
      return jsi::Value::undefined();
    }
    int nativeId = arguments[0].asNumber();
    auto recorderId = arguments[1].asNumber();
    auto values = arguments[2].asObject(runtime).asArray(runtime);
    std::shared_ptr<RNSkView> view;
    ViewRegistry::getInstance().withExistingViewInfo(
        nativeId, [&](const std::shared_ptr<RNSkViewInfo> &info) {
          view = info->view;
          if (view != nullptr) {
            return;
          }
          // The view has not registered yet: the recording waits in the
          // registry and is drawn, with whatever values it holds by then,
          // once the view registers.
          // Keep it current, under the registry lock so that a registration
          // cannot slip in between; the recording would otherwise wait,
          // unready (it reads no value while recording), until the next
          // change, and the view would show nothing until then.
          auto it = info->props.find("recorder");
          if (it != info->props.end() && it->second.isRecorder()) {
            RNSkGraphiteProducer::applyUpdatesTo(it->second.getRecorder(),
                                                 runtime, recorderId, values);
          }
        });
    if (view == nullptr) {
      return jsi::Value::undefined();
    }
    // Outside the registry lock: the update must not hold up the commits
    // and registrations of other views. The view schedules its own frame.
    view->applyUpdates(runtime, recorderId, values);
    return jsi::Value::undefined();
  }

  /**
   A promise of a frame of the view's content: (nativeId). It resolves once
   the content the view holds now, or newer content, was recorded with its
   pipelines compiled (see RNSkGraphiteProducer::whenFrameReady); it does
   not wait for the present, which needs a surface. A wait made before the
   view registered is kept with its registry entry and handed to the view
   when it does. Rejected when the view goes away first: the wait is
   dropped, with the view's producer or with its registry entry.
   */
  JSI_HOST_FUNCTION(whenFrameReady) {
    if (count != 1 || !arguments[0].isNumber()) {
      throw jsi::JSError(runtime, "whenFrameReady: expected (nativeId)");
    }
    auto nativeId = static_cast<size_t>(arguments[0].asNumber());
    return RNSkAsync::run(
        runtime, getContext(), [nativeId](RNSkAsync::Complete complete) {
          // Settles once: with a frame, or when the last copy of the wait is
          // dropped without one.
          struct Wait {
            explicit Wait(RNSkAsync::Complete complete)
                : complete(std::move(complete)) {}
            ~Wait() { settle(false); }
            void settle(bool ready) {
              if (settled.exchange(true, std::memory_order_acq_rel)) {
                return;
              }
              complete([ready](jsi::Runtime &, RNSkAsync::Promise &promise) {
                if (ready) {
                  promise.resolve(jsi::Value::undefined());
                } else {
                  promise.reject(
                      std::string("whenFrameReady: the canvas was unmounted "
                                  "before a frame of it was ready."));
                }
              });
            }
            RNSkAsync::Complete complete;
            std::atomic<bool> settled{false};
          };
          auto wait = std::make_shared<Wait>(std::move(complete));
          std::function<void()> callback = [wait]() { wait->settle(true); };
          wait = nullptr;
          std::shared_ptr<RNSkView> view;
          // A view that unregistered gets a transient entry, dropped with
          // the wait as this returns.
          ViewRegistry::getInstance().withViewInfo(
              nativeId, [&](std::shared_ptr<RNSkViewInfo> info) {
                if (info->view != nullptr) {
                  view = info->view;
                } else {
                  info->frameReadyWaits.push_back(callback);
                }
                return nullptr;
              });
          // Outside the registry lock: the callback may run right here.
          if (view != nullptr) {
            view->whenFrameReady(std::move(callback));
          }
        });
  }

  JSI_HOST_FUNCTION(makeImageSnapshot) {
    if (count < 1) {
      _platformContext->raiseError(
          std::string("makeImageSnapshot: Expected at least 1 argument, got " +
                      std::to_string(count) + "."));
      return jsi::Value::undefined();
    }

    if (!arguments[0].isNumber()) {
      _platformContext->raiseError(
          "makeImageSnapshot: First argument must be a number");
      return jsi::Value::undefined();
    }

    // find Skia view
    int nativeId = arguments[0].asNumber();
    sk_sp<SkImage> image;
    std::shared_ptr<RNSkView> view =
        ViewRegistry::getInstance().getView(nativeId);
    if (view != nullptr) {
      if (count > 1 && !arguments[1].isUndefined() && !arguments[1].isNull()) {
        auto rect = JsiSkRect::fromValue(runtime, arguments[1]);
        image = view->makeImageSnapshot(rect.get());
      } else {
        image = view->makeImageSnapshot(nullptr);
      }
      if (image == nullptr) {
        throw jsi::JSError(runtime,
                           "Could not create image from current surface.");
        return jsi::Value::undefined();
      }
      return makeJsiObject(
          runtime, std::make_shared<JsiSkImage>(_platformContext, image));
    }
    throw jsi::JSError(runtime, "No Skia View currently available.");
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(size) {
    if (count != 1) {
      _platformContext->raiseError(std::string(
          "size: Expected 1 argument, got " + std::to_string(count) + "."));
      return jsi::Value::undefined();
    }

    if (!arguments[0].isNumber()) {
      _platformContext->raiseError("size: First argument must be a number");
      return jsi::Value::undefined();
    }

    // find Skia View
    int nativeId = arguments[0].asNumber();
    std::shared_ptr<RNSkView> view =
        ViewRegistry::getInstance().getView(nativeId);
    if (view != nullptr) {
      auto pixelDensity = view->getPixelDensity();
      auto sizeObj = jsi::Object(runtime);
      sizeObj.setProperty(runtime, "width",
                          view->getScaledWidth() / pixelDensity);
      sizeObj.setProperty(runtime, "height",
                          view->getScaledHeight() / pixelDensity);
      return sizeObj;
    }

    // Return default size if view not found
    auto sizeObj = jsi::Object(runtime);
    sizeObj.setProperty(runtime, "width", 0);
    sizeObj.setProperty(runtime, "height", 0);
    return sizeObj;
  }

  /**
   Returns the recording side of a view: (nativeId, width, height, opaque,
   highBitDepth, deviceIndependentFonts), the size in points as laid out, the
   props the surface format follows from and the font option of the
   recordings (set again through setJsiProperty when it changes). The view may
   not exist yet; the context binds to it by id when it does, and the registry
   owns the target in between, so a frame submitted before then is kept whether
   or not JS keeps the context.
   */
  JSI_HOST_FUNCTION(makeGraphiteContext) {
    if (count < 3 || !arguments[0].isNumber() || !arguments[1].isNumber() ||
        !arguments[2].isNumber()) {
      throw jsi::JSError(runtime, "makeGraphiteContext: expected (nativeId, "
                                  "width, height, opaque, highBitDepth, "
                                  "deviceIndependentFonts)");
    }
    auto nativeId = static_cast<size_t>(arguments[0].asNumber());
    auto width = static_cast<float>(arguments[1].asNumber());
    auto height = static_cast<float>(arguments[2].asNumber());
    bool opaque = count > 3 && arguments[3].isBool() && arguments[3].getBool();
    bool highBitDepth =
        count > 4 && arguments[4].isBool() && arguments[4].getBool();
    auto target = RNSkGraphiteTargetRegistry::getInstance().getOrCreate(
        nativeId, _platformContext);
    target->setLayout(width, height, opaque, highBitDepth);
    target->setDeviceIndependentFonts(count > 5 && arguments[5].isBool() &&
                                      arguments[5].getBool());
    return makeJsiObject(runtime, std::make_shared<JsiSkGraphiteContext>(
                                      _platformContext, std::move(target)));
  }

  /**
   Retires the target made for a view id from the JS side: (nativeId). Called
   when the view component unmounts; a no-op once a view bound to the id,
   whose teardown retires it. A context JS still holds keeps the target for
   the view to bind to, as React's StrictMode runs this cleanup right after
   mount (see RNSkGraphiteTargetRegistry).
   */
  JSI_HOST_FUNCTION(destroyGraphiteContext) {
    if (count < 1 || !arguments[0].isNumber()) {
      throw jsi::JSError(runtime,
                         "destroyGraphiteContext: expected (nativeId)");
    }
    auto nativeId = static_cast<size_t>(arguments[0].asNumber());
    RNSkGraphiteTargetRegistry::getInstance().removeIfUnbound(nativeId);
    return jsi::Value::undefined();
  }

  static void definePrototype(jsi::Runtime &runtime, jsi::Object &prototype) {
    installHostMethod(runtime, prototype, "allocateNativeId",
                      &RNSkJsiViewApi::allocateNativeId);
    installHostMethod(runtime, prototype, "setJsiProperty",
                      &RNSkJsiViewApi::setJsiProperty);
    installHostMethod(runtime, prototype, "requestRedraw",
                      &RNSkJsiViewApi::requestRedraw);
    installHostMethod(runtime, prototype, "applyUpdates",
                      &RNSkJsiViewApi::applyUpdates);
    installHostMethod(runtime, prototype, "whenFrameReady",
                      &RNSkJsiViewApi::whenFrameReady);

    installHostMethod(runtime, prototype, "makeImageSnapshot",
                      &RNSkJsiViewApi::makeImageSnapshot);
    installHostMethod(runtime, prototype, "size", &RNSkJsiViewApi::size);
    installHostMethod(runtime, prototype, "makeGraphiteContext",
                      &RNSkJsiViewApi::makeGraphiteContext);
    installHostMethod(runtime, prototype, "destroyGraphiteContext",
                      &RNSkJsiViewApi::destroyGraphiteContext);
  }

  /**
   * Constructor
   * @param platformContext Platform context
   */
  explicit RNSkJsiViewApi(std::shared_ptr<RNSkPlatformContext> platformContext)
      : JsiSkNativeObject<RNSkJsiViewApi>(platformContext),
        _platformContext(platformContext) {}

  /**
   * Registers a skia view
   * @param nativeId Id of view to register
   * @param view View to register
   */
  void registerSkiaView(size_t nativeId, std::shared_ptr<RNSkView> view) {
    std::vector<std::function<void()>> frameReadyWaits;
    ViewRegistry::getInstance().withViewInfo(
        nativeId,
        [&](std::shared_ptr<RNSkViewInfo> info) {
          info->view = view;
          info->view->setNativeId(nativeId);

          info->view->setJsiProperties(info->props);
          info->props.clear();
          frameReadyWaits = std::exchange(info->frameReadyWaits, {});

          return nullptr;
        },
        /* revive= */ true);
    // The waits made before the view registered, outside the registry lock:
    // one whose frame is recorded already is called back right here.
    for (auto &wait : frameReadyWaits) {
      view->whenFrameReady(std::move(wait));
    }
  }

  /**
   * Unregisters a Skia draw view
   * @param nativeId View id
   */
  void unregisterSkiaView(size_t nativeId) {
    ViewRegistry::getInstance().removeViewInfo(nativeId);
    RNSkGraphiteTargetRegistry::getInstance().remove(nativeId);
  }

private:
  std::shared_ptr<RNSkPlatformContext> _platformContext;
};
} // namespace RNSkia
