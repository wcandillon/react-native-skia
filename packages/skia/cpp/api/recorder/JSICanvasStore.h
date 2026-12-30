#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>

#include <jsi/jsi.h>

#include "api/JsiSkNativeObjects.h"

#include "JSIDisplayList.h"
#include "NodeStore.h"
#include "RNRecording.h"
#include "ValueStore.h"

namespace RNSkia {

namespace jsi = facebook::jsi;

/**
 * Hands a recording to the view with this id, which draws it from here on, or
 * to the view registry until the view is there. Defined in RNSkManager.cpp.
 */
void presentRecording(size_t nativeId,
                      std::shared_ptr<const Recording> recording);

/** What the recordings of a canvas have in common. */
struct CanvasStore {
  std::shared_ptr<ValueStore> values = std::make_shared<ValueStore>();
  std::shared_ptr<NodeStore> nodes = std::make_shared<NodeStore>();
};

/**
 * The JS handle on the store of a canvas, which the container keeps from one
 * recording to the next, and which puts them on screen.
 *
 * `reader` is what reads the shared values of the recording on screen: {id,
 * sharedValues}, or null for a static one. It is a property of the JS object
 * rather than a member of this one: a reference held from here would be a root
 * for the garbage collector.
 */
class JSICanvasStore
    : public JsiSkWrappingSharedPtrNativeObject<JSICanvasStore, CanvasStore> {
public:
  static constexpr const char *CLASS_NAME = "CanvasStore";

  explicit JSICanvasStore(
      std::shared_ptr<RNSkPlatformContext> context,
      std::shared_ptr<CanvasStore> store = std::make_shared<CanvasStore>())
      : JsiSkWrappingSharedPtrNativeObject<JSICanvasStore, CanvasStore>(
            std::move(context), std::move(store)) {}

  /**
   * (nativeId, list): puts a display list recorded with this store on screen.
   * Returns null when what reads the shared values goes on as it is, for this
   * recording too. Otherwise returns the new reader: a mapper has to be
   * started for it, or only the old one stopped if it has no shared value.
   *
   * Should it throw, the canvas is as it was: the reader and the nodes to
   * insert are those of the recording before.
   */
  JSI_HOST_FUNCTION(present) {
    const auto store = getObject();
    const auto nativeId = static_cast<size_t>(arguments[0].asNumber());
    const auto list = getJsiObject<JSIDisplayList>(runtime, arguments[1]);
    const auto recording = list->getObject();
    if (recording->store() != store->values) {
      throw std::runtime_error(
          "present(): the display list was recorded for another canvas");
    }
    // With the values it needs in the store, it is drawn right away.
    const bool isCurrent = recording->useCurrentValues();
    auto self = thisValue.asObject(runtime);
    std::optional<jsi::Object> reader;
    if (auto value = self.getProperty(runtime, "reader"); value.isObject()) {
      reader = value.asObject(runtime);
    }
    const bool goesOn =
        isCurrent && reader &&
        store->values->isReading(reader->getProperty(runtime, "id").asNumber(),
                                 recording->valueIDs());
    std::optional<jsi::Array> sharedValues;
    if (!goesOn) {
      std::optional<jsi::Array> known;
      if (reader) {
        known = reader->getPropertyAsObject(runtime, "sharedValues")
                    .asArray(runtime);
      }
      sharedValues = list->takeSharedValues(runtime, known ? &*known : nullptr);
    }
    presentRecording(nativeId, recording);
    // Only now that the view has it: the next recording takes the nodes that
    // do not change from this one.
    store->nodes->setLast(recording->number(), recording);
    if (goesOn || (!recording->isAnimated() && !reader)) {
      return jsi::Value::null();
    }
    // The mapper of the previous reader runs until its stop reaches the UI
    // thread. The store knows both readers, and what the previous one reads
    // until then is good for this recording.
    jsi::Object next(runtime);
    next.setProperty(runtime, "id",
                     recording->isAnimated()
                         ? store->values->openReader(recording->valueIDs())
                         : 0.0);
    next.setProperty(runtime, "sharedValues", *sharedValues);
    if (recording->isAnimated()) {
      self.setProperty(runtime, "reader", next);
    } else {
      self.setProperty(runtime, "reader", jsi::Value::null());
    }
    return next;
  }

  /** The recording the view owns keeps the values it draws with. */
  JSI_HOST_FUNCTION(dispose) {
    thisValue.asObject(runtime).setProperty(runtime, "reader",
                                            jsi::Value::null());
    return JsiSkWrappingSharedPtrNativeObject<JSICanvasStore,
                                              CanvasStore>::dispose(runtime,
                                                                    thisValue,
                                                                    arguments,
                                                                    count);
  }

  static void definePrototype(jsi::Runtime &runtime, jsi::Object &prototype) {
    installCommon(runtime, prototype);
    installHostMethod(runtime, prototype, "present", &JSICanvasStore::present);
    prototype.setProperty(runtime, "reader", jsi::Value::null());
  }

  size_t getMemoryPressure() override { return kMinMemoryPressure; }

  static const jsi::HostFunctionType
  createCtor(std::shared_ptr<RNSkPlatformContext> context) {
    return JSI_HOST_FUNCTION_LAMBDA {
      return makeJsiObject(runtime, std::make_shared<JSICanvasStore>(context));
    };
  }
};

} // namespace RNSkia
