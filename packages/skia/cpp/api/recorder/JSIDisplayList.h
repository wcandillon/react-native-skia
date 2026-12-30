#pragma once

#include <memory>
#include <stdexcept>
#include <utility>

#include <jsi/jsi.h>

#include "api/JsiSkNativeObjects.h"
#include "api/JsiSkPicture.h"

#include "Convertor.h"
#include "RNRecording.h"

namespace RNSkia {

namespace jsi = facebook::jsi;

/**
 * The JS handle on a finished recording, which nothing can change. It is
 * either presented on a view, which owns the recording from there on
 * (JSICanvasStore::present), or played into a picture (makePicture) for
 * offscreen rendering.
 */
class JSIDisplayList
    : public JsiSkWrappingSharedPtrNativeObject<JSIDisplayList, Recording> {
public:
  static constexpr const char *CLASS_NAME = "DisplayList";

  JSIDisplayList(std::shared_ptr<RNSkPlatformContext> context,
                 std::shared_ptr<Recording> recording,
                 SharedValues sharedValues)
      : JsiSkWrappingSharedPtrNativeObject<JSIDisplayList, Recording>(
            std::move(context), std::move(recording)),
        _sharedValues(std::move(sharedValues)) {}

  /**
   * Plays the recording into a picture, on the calling thread, with the
   * current values of its shared values, read here on this runtime (see
   * readSharedValues). A value invalid for its prop throws. Once presented,
   * the list does not have its shared values anymore: until the mapper has
   * read them, the picture would draw the animated properties unset.
   */
  JSI_HOST_FUNCTION(makePicture) {
    const auto recording = getObject();
    readSharedValues(runtime, recording->store(), _sharedValues);
    if (auto error = recording->readError()) {
      throw std::runtime_error(*error);
    }
    if (!recording->isReady()) {
      throw std::runtime_error("Cannot play a display list whose shared values "
                               "were taken before they were read");
    }
    auto picture = recording->makePicture();
    return makeJsiObject(runtime, std::make_shared<JsiSkPicture>(
                                      getContext(), std::move(picture)));
  }

  /**
   * The shared values the recording reads, in the order of its reader (see
   * Recording::valueIDs). They are handed out once. `known`: those of the
   * last recording, for the nodes inserted from it.
   */
  jsi::Array takeSharedValues(jsi::Runtime &runtime, const jsi::Array *known) {
    return _sharedValues.take(runtime, getObject()->valueIDs(), known);
  }

  static void definePrototype(jsi::Runtime &runtime, jsi::Object &prototype) {
    installCommon(runtime, prototype);
    installHostMethod(runtime, prototype, "makePicture",
                      &JSIDisplayList::makePicture);
  }

  // A new list is made on every React commit and disposed of right after the
  // handoff (see Container.native.ts); the resources it references report
  // their own size.
  size_t getMemoryPressure() override { return kMinMemoryPressure; }

protected:
  /**
   * JS thread (dispose() or the finalizer): the shared values, objects of this
   * runtime, go here, before the recording is left to the view and the threads
   * that replay it.
   */
  void releaseResources() override {
    _sharedValues.release();
    JsiSkWrappingSharedPtrNativeObject<JSIDisplayList,
                                       Recording>::releaseResources();
  }

private:
  SharedValues _sharedValues;
};

} // namespace RNSkia
