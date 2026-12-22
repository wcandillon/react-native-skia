#pragma once

#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>

#include "api/JsiSkNativeObjects.h"
#include "api/JsiSkPicture.h"

#include "RNRecorder.h"

#include <jsi/jsi.h>

namespace RNSkia {

namespace jsi = facebook::jsi;

/** What the recordings of a canvas have in common. */
struct CanvasStore {
  std::shared_ptr<ValueStore> values = std::make_shared<ValueStore>();
  std::shared_ptr<NodeStore> nodes = std::make_shared<NodeStore>();
};

/**
 * The JS handle on the store of a canvas, which the container keeps from one
 * recording to the next.
 */
class JSICanvasStore
    : public JsiSkWrappingSharedPtrNativeObject<JSICanvasStore, CanvasStore> {
public:
  static constexpr const char *CLASS_NAME = "CanvasStore";

  explicit JSICanvasStore(std::shared_ptr<RNSkPlatformContext> context)
      : JsiSkWrappingSharedPtrNativeObject<JSICanvasStore, CanvasStore>(
            std::move(context), std::make_shared<CanvasStore>()) {}

  static void definePrototype(jsi::Runtime &runtime, jsi::Object &prototype) {
    installCommon(runtime, prototype);
  }

  size_t getMemoryPressure() override { return kMinMemoryPressure; }

  static const jsi::HostFunctionType
  createCtor(std::shared_ptr<RNSkPlatformContext> context) {
    return JSI_HOST_FUNCTION_LAMBDA {
      return makeJsiObject(runtime, std::make_shared<JSICanvasStore>(context));
    };
  }
};

/**
 * The JS handle on a recording. The scene graph visitor records through it
 * on the JS thread; the handle is then either passed to the view, which takes
 * ownership of the recording (SkiaViewApi.setJSIProperty), or played into a
 * picture (makePicture) for offscreen rendering.
 */
class JSIRecorder
    : public JsiSkWrappingSharedPtrNativeObject<JSIRecorder, Recorder> {
public:
  static constexpr const char *CLASS_NAME = "Recorder";

  explicit JSIRecorder(std::shared_ptr<RNSkPlatformContext> context,
                       const std::shared_ptr<CanvasStore> &store = nullptr)
      : JsiSkWrappingSharedPtrNativeObject<JSIRecorder, Recorder>(
            std::move(context),
            store != nullptr
                ? std::make_shared<Recorder>(store->values, store->nodes)
                : std::make_shared<Recorder>()) {
    getObject()->_context = getContext();
  }

  /**
   * Runs on the JS thread, when the runtime finalizes the wrapper. A view may
   * still own the recording and destroy it on another thread: the shared
   * values, which are objects of this runtime, must go first.
   */
  ~JSIRecorder() override { releaseSharedValues(); }

  JSI_HOST_FUNCTION(savePaint) {
    getObject()->savePaint(runtime, arguments[0].asObject(runtime),
                           arguments[1].asBool());
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(materializePaint) {
    getObject()->materializePaint();
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawCircle) {
    getObject()->drawCircle(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(restorePaint) {
    getObject()->restorePaint();
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawPaint) {
    getObject()->drawPaint();
    return jsi::Value::undefined();
  }

  /**
   * Plays the recording into a picture, on the calling thread, with the
   * current values of the shared values it still holds, read here on this
   * runtime (see Recorder::readSharedValues). A value invalid for its prop
   * throws, as recording it used to. Once getSharedValues() has taken the
   * shared values, only applyUpdates can read them: until it has, the picture
   * would draw the animated properties unset.
   */
  JSI_HOST_FUNCTION(makePicture) {
    auto recorder = getObject();
    recorder->readSharedValues(runtime);
    if (auto error = recorder->readError()) {
      throw std::runtime_error(*error);
    }
    if (!recorder->isReady()) {
      throw std::runtime_error("Cannot play a recording whose shared values "
                               "getSharedValues() took before they were read");
    }
    auto picture = recorder->makePicture();
    return makeJsiObject(runtime, std::make_shared<JsiSkPicture>(
                                      getContext(), std::move(picture)));
  }

  /**
   * The shared values the recording reads, in the order
   * SkiaViewApi.applyUpdates expects them. They are handed out once: the
   * recording lets go of them here, so that it can outlive the runtime's
   * interest in it (see Variables). (known?): those of the last recording,
   * for the nodes taken from it.
   */
  JSI_HOST_FUNCTION(getSharedValues) {
    std::optional<jsi::Array> known;
    if (count > 0 && arguments[0].isObject()) {
      known = arguments[0].asObject(runtime).asArray(runtime);
    }
    return getObject()->variables.takeSharedValues(runtime,
                                                   known ? &*known : nullptr);
  }

  /** See Recording::useCurrentValues. */
  JSI_HOST_FUNCTION(useCurrentValues) {
    return jsi::Value(getObject()->useCurrentValues());
  }

  /** See Recorder::openReader. */
  JSI_HOST_FUNCTION(openReader) {
    return jsi::Value(getObject()->openReader());
  }

  JSI_HOST_FUNCTION(saveGroup) {
    const jsi::Value *value = count > 0 ? &arguments[0] : nullptr;
    getObject()->saveGroup(runtime, value);
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(restoreGroup) {
    return jsi::Value(getObject()->restoreGroup());
  }

  /**
   * (handles, count): the handles of nodes, as doubles in an ArrayBuffer. One
   * call for many nodes: calls are what recording a large scene costs. See
   * Recording::retain.
   */
  JSI_HOST_FUNCTION(retain) {
    auto buffer = arguments[0].asObject(runtime).getArrayBuffer(runtime);
    const auto handles = static_cast<size_t>(arguments[1].asNumber());
    if (handles > buffer.size(runtime) / sizeof(double)) {
      throw std::runtime_error("retain(): the buffer has fewer handles");
    }
    return jsi::Value(getObject()->retain(
        reinterpret_cast<double *>(buffer.data(runtime)), handles));
  }

  /** See Recorder::isReading. */
  JSI_HOST_FUNCTION(isReading) {
    return jsi::Value(getObject()->isReading(arguments[0].asNumber()));
  }

  /** See Recorder::finish. */
  JSI_HOST_FUNCTION(finish) {
    Recorder::finish(getObject());
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(restorePaintDeclaration) {
    getObject()->restorePaintDeclaration();
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(pushPathEffect) {
    getObject()->pushPathEffect(runtime,
                                arguments[0].asString(runtime).utf8(runtime),
                                arguments[1].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(pushImageFilter) {
    getObject()->pushImageFilter(runtime,
                                 arguments[0].asString(runtime).utf8(runtime),
                                 arguments[1].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(pushColorFilter) {
    getObject()->pushColorFilter(runtime,
                                 arguments[0].asString(runtime).utf8(runtime),
                                 arguments[1].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(pushShader) {
    getObject()->pushShader(
        runtime, arguments[0].asString(runtime).utf8(runtime),
        arguments[1].asObject(runtime), arguments[2].asNumber());
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(pushBlurMaskFilter) {
    getObject()->pushBlurMaskFilter(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(composePathEffect) {
    getObject()->composePathEffect();
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(composeColorFilter) {
    getObject()->composeColorFilter();
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(composeImageFilter) {
    getObject()->composeImageFilter();
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(saveCTM) {
    getObject()->saveCTM(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(restoreCTM) {
    getObject()->restoreCTM();
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(saveLayer) {
    getObject()->saveLayer();
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(saveBackdropFilter) {
    getObject()->saveBackdropFilter();
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawBox) {
    auto boxProps = arguments[0].asObject(runtime);
    auto shadowsArray = arguments[1].asObject(runtime).asArray(runtime);
    getObject()->drawBox(runtime, boxProps, shadowsArray);
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawImage) {
    getObject()->drawImage(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawPoints) {
    getObject()->drawPoints(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawPath) {
    getObject()->drawPath(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawRect) {
    getObject()->drawRect(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawRRect) {
    getObject()->drawRRect(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawOval) {
    getObject()->drawOval(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawLine) {
    getObject()->drawLine(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawPatch) {
    getObject()->drawPatch(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawVertices) {
    getObject()->drawVertices(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawDiffRect) {
    getObject()->drawDiffRect(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawText) {
    getObject()->drawText(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawTextPath) {
    getObject()->drawTextPath(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawTextBlob) {
    getObject()->drawTextBlob(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawGlyphs) {
    getObject()->drawGlyphs(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawPicture) {
    getObject()->drawPicture(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawImageSVG) {
    getObject()->drawImageSVG(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawParagraph) {
    getObject()->drawParagraph(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawAtlas) {
    getObject()->drawAtlas(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawSkottie) {
    getObject()->drawSkottie(runtime, arguments[0].asObject(runtime));
    return jsi::Value::undefined();
  }

  static void definePrototype(jsi::Runtime &runtime, jsi::Object &prototype) {
    installCommon(runtime, prototype);
    installHostMethod(runtime, prototype, "saveGroup", &JSIRecorder::saveGroup);
    installHostMethod(runtime, prototype, "restoreGroup",
                      &JSIRecorder::restoreGroup);
    installHostMethod(runtime, prototype, "retain", &JSIRecorder::retain);
    installHostMethod(runtime, prototype, "isReading", &JSIRecorder::isReading);
    installHostMethod(runtime, prototype, "finish", &JSIRecorder::finish);
    installHostMethod(runtime, prototype, "savePaint", &JSIRecorder::savePaint);
    installHostMethod(runtime, prototype, "restorePaint",
                      &JSIRecorder::restorePaint);
    installHostMethod(runtime, prototype, "restorePaintDeclaration",
                      &JSIRecorder::restorePaintDeclaration);
    installHostMethod(runtime, prototype, "materializePaint",
                      &JSIRecorder::materializePaint);
    installHostMethod(runtime, prototype, "pushPathEffect",
                      &JSIRecorder::pushPathEffect);
    installHostMethod(runtime, prototype, "pushImageFilter",
                      &JSIRecorder::pushImageFilter);
    installHostMethod(runtime, prototype, "pushColorFilter",
                      &JSIRecorder::pushColorFilter);
    installHostMethod(runtime, prototype, "pushShader",
                      &JSIRecorder::pushShader);
    installHostMethod(runtime, prototype, "pushBlurMaskFilter",
                      &JSIRecorder::pushBlurMaskFilter);
    installHostMethod(runtime, prototype, "composePathEffect",
                      &JSIRecorder::composePathEffect);
    installHostMethod(runtime, prototype, "composeColorFilter",
                      &JSIRecorder::composeColorFilter);
    installHostMethod(runtime, prototype, "composeImageFilter",
                      &JSIRecorder::composeImageFilter);
    installHostMethod(runtime, prototype, "saveCTM", &JSIRecorder::saveCTM);
    installHostMethod(runtime, prototype, "restoreCTM",
                      &JSIRecorder::restoreCTM);
    installHostMethod(runtime, prototype, "drawPaint", &JSIRecorder::drawPaint);
    installHostMethod(runtime, prototype, "saveLayer", &JSIRecorder::saveLayer);
    installHostMethod(runtime, prototype, "saveBackdropFilter",
                      &JSIRecorder::saveBackdropFilter);
    installHostMethod(runtime, prototype, "drawBox", &JSIRecorder::drawBox);
    installHostMethod(runtime, prototype, "drawImage", &JSIRecorder::drawImage);
    installHostMethod(runtime, prototype, "drawCircle",
                      &JSIRecorder::drawCircle);
    installHostMethod(runtime, prototype, "drawPoints",
                      &JSIRecorder::drawPoints);
    installHostMethod(runtime, prototype, "drawPath", &JSIRecorder::drawPath);
    installHostMethod(runtime, prototype, "drawRect", &JSIRecorder::drawRect);
    installHostMethod(runtime, prototype, "drawRRect", &JSIRecorder::drawRRect);
    installHostMethod(runtime, prototype, "drawOval", &JSIRecorder::drawOval);
    installHostMethod(runtime, prototype, "drawLine", &JSIRecorder::drawLine);
    installHostMethod(runtime, prototype, "drawPatch", &JSIRecorder::drawPatch);
    installHostMethod(runtime, prototype, "drawVertices",
                      &JSIRecorder::drawVertices);
    installHostMethod(runtime, prototype, "drawDiffRect",
                      &JSIRecorder::drawDiffRect);
    installHostMethod(runtime, prototype, "drawText", &JSIRecorder::drawText);
    installHostMethod(runtime, prototype, "drawTextPath",
                      &JSIRecorder::drawTextPath);
    installHostMethod(runtime, prototype, "drawTextBlob",
                      &JSIRecorder::drawTextBlob);
    installHostMethod(runtime, prototype, "drawGlyphs",
                      &JSIRecorder::drawGlyphs);
    installHostMethod(runtime, prototype, "drawPicture",
                      &JSIRecorder::drawPicture);
    installHostMethod(runtime, prototype, "drawImageSVG",
                      &JSIRecorder::drawImageSVG);
    installHostMethod(runtime, prototype, "drawParagraph",
                      &JSIRecorder::drawParagraph);
    installHostMethod(runtime, prototype, "drawAtlas", &JSIRecorder::drawAtlas);
    installHostMethod(runtime, prototype, "drawSkottie",
                      &JSIRecorder::drawSkottie);
    installHostMethod(runtime, prototype, "makePicture",
                      &JSIRecorder::makePicture);
    installHostMethod(runtime, prototype, "getSharedValues",
                      &JSIRecorder::getSharedValues);
    installHostMethod(runtime, prototype, "useCurrentValues",
                      &JSIRecorder::useCurrentValues);
    installHostMethod(runtime, prototype, "openReader",
                      &JSIRecorder::openReader);
  }

  // The recorder itself is a small command list. The resources it references
  // (images, pictures, paths) report their own size through their wrappers
  // and the pictures produced by makePicture() report theirs. Do not put a
  // made-up number here: a new recorder is created on every React commit, and
  // the wrapper is disposed as soon as the view takes ownership of the
  // recording (see Container.native.ts), so the charge would never drive a
  // collection anyway.
  size_t getMemoryPressure() override { return kMinMemoryPressure; }

  static const jsi::HostFunctionType
  createCtor(std::shared_ptr<RNSkPlatformContext> context) {
    return JSI_HOST_FUNCTION_LAMBDA {
      // (store?, ids?): the store of the canvas the recording is for,
      // and the WeakMap its shared values get their IDs from. A recording
      // played on its own needs neither.
      std::shared_ptr<CanvasStore> store;
      if (count > 0 && arguments[0].isObject()) {
        store =
            getJsiObject<JSICanvasStore>(runtime, arguments[0])->getObject();
      }
      auto recorder = std::make_shared<JSIRecorder>(context, store);
      if (count > 1 && arguments[1].isObject()) {
        recorder->getObject()->variables.setIDs(
            SharedValueIDs(runtime, arguments[1].asObject(runtime)));
      }
      return makeJsiObject(runtime, std::move(recorder));
    };
  }

protected:
  /**
   * Runs on the JS thread (dispose() or the finalizer). The shared values the
   * recording still holds are runtime objects: they must go here, before the
   * recording is left to the view and the threads that replay it.
   */
  void releaseResources() override {
    releaseSharedValues();
    JsiSkWrappingSharedPtrNativeObject<JSIRecorder,
                                       Recorder>::releaseResources();
  }

private:
  /**
   * The shared values are objects of the recording runtime: both the
   * containers take them (getSharedValues) right after recording, so this is
   * normally a no-op by the time the wrapper goes, and the runtime that
   * finalizes it is the one that recorded.
   */
  void releaseSharedValues() {
    if (auto recorder = getObjectUnchecked()) {
      recorder->variables.releaseSharedValues();
    }
  }
};

} // namespace RNSkia
