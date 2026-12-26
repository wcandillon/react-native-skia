#pragma once

#include <atomic>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <set>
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
#include "api/JsiSkCanvasStats.h"
#include "api/JsiSkGraphiteContext.h"
#include "api/JsiSkNativeObjects.h"
#include "api/SkiaErrors.h"
#include "rnsurface/FrameClock.h"

#include "jsi/ViewProperty.h"
#include <jsi/jsi.h>

namespace RNSkia {

namespace jsi = facebook::jsi;

using RNSkViewInfo = struct RNSkViewInfo {
  RNSkViewInfo() { view = nullptr; }
  std::shared_ptr<RNSkView> view;
  std::unordered_map<std::string, RNJsi::ViewProperty> props;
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

  // A bundle's manager is being made: the ids allocated from here on, until
  // the next bundle's manager is made, are the ids of its views. Returns the
  // bundle's floor, the first of them, which endBundle takes back. The floor
  // is allocated like a view id, so that no two bundles share one (two
  // reloads with no canvas mounted in between). Floors increase with the
  // order the bundles were made in, and a bundle allocates no id before its
  // manager installed the bindings, so the ids of a bundle's views are those
  // between its floor and the next bundle's.
  size_t beginBundle() {
    auto floor = allocateId();
    std::unique_lock<std::shared_mutex> lock(_mutex);
    _bundles.insert(floor);
    return floor;
  }

  // The bundle's manager is going away: the entries and the tombstones of
  // its views are dropped, so that they do not stay for the life of the
  // process (Fabric tears the views down with no ordering against the
  // manager, and their late unregistrations are no-ops, as the views only
  // hold the manager weakly). Only those are dropped: the manager may go
  // away after the next bundle's views registered, when its JS thread was
  // busy when the reload came (#4376), and those keep drawing. Returns the
  // range of ids dropped, [floor, next bundle's floor), for the registries
  // keyed the same way.
  std::pair<size_t, size_t> endBundle(size_t floor) {
    std::unique_lock<std::shared_mutex> lock(_mutex);
    _bundles.erase(floor);
    auto next = _bundles.upper_bound(floor);
    auto ceiling =
        next == _bundles.end() ? std::numeric_limits<size_t>::max() : *next;
    for (auto it = _registry.begin(); it != _registry.end();) {
      it = it->first >= floor && it->first < ceiling ? _registry.erase(it)
                                                     : ++it;
    }
    for (auto it = _unregistered.begin(); it != _unregistered.end();) {
      it = *it >= floor && *it < ceiling ? _unregistered.erase(it) : ++it;
    }
    return {floor, ceiling};
  }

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

  // Passes a property on to the view, or keeps it until the view registers.
  void setProperty(size_t id, const std::string &name,
                   RNJsi::ViewProperty property) {
    withViewInfo(id, [&](std::shared_ptr<RNSkViewInfo> info) {
      info->props.insert_or_assign(name, std::move(property));
      // Now let's see if we have a view that we can update
      if (info->view != nullptr) {
        // Update view!
        info->view->setNativeID(id);
        info->view->setJSIProperties(info->props);
        info->props.clear();
      }
      return nullptr; // Return type for template deduction
    });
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

private:
  ViewRegistry() = default;
  mutable std::shared_mutex _mutex;
  std::unordered_map<size_t, std::shared_ptr<RNSkViewInfo>> _registry;
  std::unordered_set<size_t> _unregistered;
  // The floors of the bundles whose manager is alive (see beginBundle).
  std::set<size_t> _bundles;
  std::atomic<size_t> _nextId{1000};
};

class RNSkJsiViewApi : public JsiSkNativeObject<RNSkJsiViewApi> {
public:
  static constexpr const char *CLASS_NAME = "ViewApi";

  /**
   Returns the id for a view about to mount, unique for the life of the
   process (see ViewRegistry::allocateId).
   */
  JSI_HOST_FUNCTION(allocateNativeID) {
    return jsi::Value(
        static_cast<double>(ViewRegistry::getInstance().allocateId()));
  }

  /**
   Sets a custom property on a view given a view id. The property name/value
   will be stored in a map alongside the id of the view and propagated to the
   view when needed.
   */
  JSI_HOST_FUNCTION(setJSIProperty) {
    if (count != 3) {
      _platformContext->raiseError(
          std::string("setJSIProperty: Expected 3 arguments, got " +
                      std::to_string(count) + "."));
      return jsi::Value::undefined();
    }

    if (!arguments[0].isNumber()) {
      _platformContext->raiseError(
          "setJSIProperty: First argument must be a number");
      return jsi::Value::undefined();
    }

    if (!arguments[1].isString()) {
      _platformContext->raiseError("setJSIProperty: Second argument must be "
                                   "the name of the property to set.");

      return jsi::Value::undefined();
    }

    auto nativeId = arguments[0].asNumber();

    ViewRegistry::getInstance().setProperty(
        nativeId, arguments[1].asString(runtime).utf8(runtime),
        RNJsi::ViewProperty(runtime, arguments[2]));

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
   only things crossing runtimes are the view id, the reader id (see
   ValueStore::openReader) and the shared values. The recording is either
   owned by the view or, until the view registers, queued for it in the
   registry. Updates from a reader its value store does not know (a stale
   mapper), or for a view that has been torn down, are ignored.
   */
  JSI_HOST_FUNCTION(applyUpdates) {
    if (count != 3 || !arguments[0].isNumber() || !arguments[1].isNumber() ||
        !arguments[2].isObject() ||
        !arguments[2].asObject(runtime).isArray(runtime)) {
      _platformContext->raiseError(
          "applyUpdates: expected (nativeId: number, readerId: number, "
          "values: SharedValue[])");
      return jsi::Value::undefined();
    }
    int nativeId = arguments[0].asNumber();
    auto readerId = arguments[1].asNumber();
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
          auto it = info->props.find("recording");
          if (it != info->props.end() && it->second.isRecording()) {
            RNSkGraphiteProducer::applyUpdatesTo(it->second.getRecording(),
                                                 runtime, readerId, values);
          }
        });
    if (view == nullptr) {
      return jsi::Value::undefined();
    }
    // Outside the registry lock: the update must not hold up the commits
    // and registrations of other views. The view schedules its own frame.
    view->applyUpdates(runtime, readerId, values);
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
      throw SkiaErrors::gpuUnavailable(DawnContext::getGPUInfo().error);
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

  JSI_HOST_FUNCTION(getStats) {
    if (count != 1 || !arguments[0].isNumber()) {
      throw jsi::JSError(runtime, "getStats expects a native view id");
    }
    auto nativeId = static_cast<size_t>(arguments[0].asNumber());
    auto view = ViewRegistry::getInstance().getView(nativeId);
    RNSkGraphiteTargetInfo target;
    auto stats =
        view ? view->getStats(target) : rnsurface::FrameScheduler::Stats{};
    return canvasStatsToJS(runtime, rnsurface::frameClockNow(), stats, target);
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
   recordings (set again through setJSIProperty when it changes). The view may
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
    installHostMethod(runtime, prototype, "allocateNativeID",
                      &RNSkJsiViewApi::allocateNativeID);
    installHostMethod(runtime, prototype, "setJSIProperty",
                      &RNSkJsiViewApi::setJSIProperty);
    installHostMethod(runtime, prototype, "requestRedraw",
                      &RNSkJsiViewApi::requestRedraw);
    installHostMethod(runtime, prototype, "applyUpdates",
                      &RNSkJsiViewApi::applyUpdates);

    installHostMethod(runtime, prototype, "makeImageSnapshot",
                      &RNSkJsiViewApi::makeImageSnapshot);
    installHostMethod(runtime, prototype, "size", &RNSkJsiViewApi::size);
    installHostMethod(runtime, prototype, "getStats",
                      &RNSkJsiViewApi::getStats);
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
          info->view = view;
          info->view->setNativeID(nativeId);

          info->view->setJSIProperties(info->props);
          info->props.clear();

          return nullptr;
        },
        /* revive= */ true);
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
