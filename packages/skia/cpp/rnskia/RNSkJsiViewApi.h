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

#include "RNSkGraphiteProducer.h"
#include "RNSkGraphiteTarget.h"
#include "RNSkPlatformContext.h"
#include "RNSkView.h"
#include "api/JsiSkGraphiteContext.h"
#include "api/JsiSkNativeObjects.h"
#include "api/SkiaErrors.h"

#include "jsi/ViewProperty.h"
#include <jsi/jsi.h>

namespace RNSkia {

namespace jsi = facebook::jsi;

using RNSkViewInfo = struct RNSkViewInfo {
  RNSkViewInfo() { view = nullptr; }
  std::shared_ptr<RNSkView> view;
  // The latest value of each property, kept after it reaches a view: a view
  // that replaces this one for the same id draws it too. Fabric tears native
  // views down under a mounted canvas (display: none, view recycling), and JS
  // only sends a recording when the scene changes.
  std::unordered_map<std::string, RNJsi::ViewProperty> props;
  // Set while the canvas is mounted in JS (retainView/releaseView): the entry
  // then outlives the native views torn down under the canvas.
  bool retained = false;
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

  // Unregisters `view` (the caller's own view, or nullptr when it has none
  // any more) from the id. Returns false when another view has taken the id
  // over: a view torn down late must neither detach nor remove it.
  bool removeViewInfo(size_t id, const RNSkView *view) {
    std::unique_lock<std::shared_mutex> lock(_mutex);
    auto it = _registry.find(id);
    if (it != _registry.end()) {
      if (it->second->view != nullptr && it->second->view.get() != view) {
        return false;
      }
      if (it->second->retained) {
        // The canvas is still mounted: the entry waits for the view Fabric
        // creates for it next.
        it->second->view = nullptr;
        return true;
      }
    }
    _registry.erase(id);
    // Remember that this id was explicitly unregistered. Property updates
    // can arrive after unregistration (e.g. a Reanimated worklet setting the
    // picture racing with unmount); without a tombstone they would recreate
    // the entry and its props (an SkPicture retaining every image it draws)
    // would stay in this global registry forever.
    _unregistered.insert(id);
    return true;
  }

  // The canvas for the id is mounted in JS.
  void retainViewInfo(size_t id) {
    std::unique_lock<std::shared_mutex> lock(_mutex);
    _unregistered.erase(id);
    auto &info = _registry[id];
    if (info == nullptr) {
      info = std::make_shared<RNSkViewInfo>();
    }
    info->retained = true;
  }

  // The canvas for the id has unmounted in JS. A view still attached keeps the
  // entry until it is torn down, as for a canvas that was never retained.
  void releaseViewInfo(size_t id) {
    std::unique_lock<std::shared_mutex> lock(_mutex);
    auto it = _registry.find(id);
    if (it == _registry.end()) {
      return;
    }
    it->second->retained = false;
    if (it->second->view == nullptr) {
      _registry.erase(it);
      _unregistered.insert(id);
    }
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
            // Update view! It gets the property that changed; the map keeps
            // every property for the next view (see RNSkViewInfo).
            std::unordered_map<std::string, RNJsi::ViewProperty> changed{
                {name, info->props.at(name)}};
            info->view->setNativeId(nativeId);
            info->view->setJsiProperties(changed);
          }
          return nullptr; // Return type for template deduction
        });

    return jsi::Value::undefined();
  }

  /**
   Marks the canvas for the id as mounted in JS: (nativeId). Its properties
   then outlive the native views torn down under it.
   */
  JSI_HOST_FUNCTION(retainView) {
    if (count != 1 || !arguments[0].isNumber()) {
      throw jsi::JSError(runtime, "retainView: expected (nativeId)");
    }
    ViewRegistry::getInstance().retainViewInfo(
        static_cast<size_t>(arguments[0].asNumber()));
    return jsi::Value::undefined();
  }

  /**
   Marks the canvas for the id as unmounted in JS: (nativeId).
   */
  JSI_HOST_FUNCTION(releaseView) {
    if (count != 1 || !arguments[0].isNumber()) {
      throw jsi::JSError(runtime, "releaseView: expected (nativeId)");
    }
    ViewRegistry::getInstance().releaseViewInfo(
        static_cast<size_t>(arguments[0].asNumber()));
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
          // The view has not registered yet (or was torn down under a mounted
          // canvas): the recording waits in the registry and is drawn, with
          // whatever values it holds by then, once a view registers.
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
    if (view == nullptr) {
      throw SkiaErrors::validation(
          "makeImageSnapshot: the canvas is not mounted");
    }
    if (DawnContext::tryGetInstance() == nullptr) {
      throw SkiaErrors::gpuUnavailable(DawnContext::getGpuInfo().error);
    }
    std::shared_ptr<SkRect> rect;
    if (count > 1 && !arguments[1].isUndefined() && !arguments[1].isNull()) {
      rect = JsiSkRect::fromValue(runtime, arguments[1]);
    }
    // Like the GPU objects of a lost WebGPU device, the snapshot of a view
    // whose device is lost is a dead image (see JsiSkImage::makeDead).
    auto deadImage = [&]() {
      return makeJsiObject(runtime,
                           JsiSkImage::makeDead(_platformContext,
                                                view->getScaledWidth(),
                                                view->getScaledHeight(), 0));
    };
    if (DawnContext::isDeviceLost()) {
      return deadImage();
    }
    try {
      image = view->makeImageSnapshot(rect.get());
    } catch (const std::exception &error) {
      if (DawnContext::isDeviceLost()) {
        return deadImage();
      }
      throw SkiaErrors::outOfMemory(
          std::string("makeImageSnapshot: no GPU memory for the snapshot (") +
          error.what() + ")");
    }
    if (image == nullptr) {
      if (DawnContext::isDeviceLost()) {
        return deadImage();
      }
      throw SkiaErrors::internal(
          "makeImageSnapshot: the snapshot of the canvas failed");
    }
    return makeJsiObject(runtime,
                         std::make_shared<JsiSkImage>(_platformContext, image));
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
    installHostMethod(runtime, prototype, "retainView",
                      &RNSkJsiViewApi::retainView);
    installHostMethod(runtime, prototype, "releaseView",
                      &RNSkJsiViewApi::releaseView);
    installHostMethod(runtime, prototype, "applyUpdates",
                      &RNSkJsiViewApi::applyUpdates);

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
    ViewRegistry::getInstance().withViewInfo(
        nativeId,
        [&](std::shared_ptr<RNSkViewInfo> info) {
          // A view registers again on every props update: it already has
          // the properties, which only a new view needs.
          if (info->view == view) {
            return nullptr;
          }
          info->view = view;
          info->view->setNativeId(nativeId);

          info->view->setJsiProperties(info->props);

          return nullptr;
        },
        /* revive= */ true);
  }

  /**
   * Unregisters a Skia draw view
   * @param nativeId View id
   * @param view The view being torn down: nothing happens when another view
   * has taken the id over since
   */
  void unregisterSkiaView(size_t nativeId, const RNSkView *view) {
    if (ViewRegistry::getInstance().removeViewInfo(nativeId, view)) {
      RNSkGraphiteTargetRegistry::getInstance().remove(nativeId);
    }
  }

private:
  std::shared_ptr<RNSkPlatformContext> _platformContext;
};
} // namespace RNSkia
