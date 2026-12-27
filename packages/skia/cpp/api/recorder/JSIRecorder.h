#pragma once

#include <memory>
#include <stdexcept>
#include <utility>

#include "api/JsiSkNativeObjects.h"

#include "JSICanvasStore.h"
#include "JSIDisplayList.h"
#include "RNRecorder.h"

#include <jsi/jsi.h>

namespace RNSkia {

namespace jsi = facebook::jsi;

/**
 * The JS handle on a recorder. The scene graph visitor records through it on
 * the JS thread; finish() returns what it recorded, a DisplayList.
 */
class JSIRecorder
    : public JsiSkWrappingSharedPtrNativeObject<JSIRecorder, Recorder> {
public:
  static constexpr const char *CLASS_NAME = "Recorder";

  explicit JSIRecorder(std::shared_ptr<RNSkPlatformContext> context,
                       const std::shared_ptr<CanvasStore> &store = nullptr)
      : JsiSkWrappingSharedPtrNativeObject<JSIRecorder, Recorder>(
            context, store != nullptr
                         ? std::make_shared<Recorder>(context, store->values,
                                                      store->nodes)
                         : std::make_shared<Recorder>(context)) {}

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

  /** See Recorder::finish. */
  JSI_HOST_FUNCTION(finish) {
    auto [recording, sharedValues] = getObject()->finish();
    return makeJsiObject(runtime, std::make_shared<JSIDisplayList>(
                                      getContext(), std::move(recording),
                                      std::move(sharedValues)));
  }

  JSI_HOST_FUNCTION(beginList) {
    const jsi::Value *value = count > 0 ? &arguments[0] : nullptr;
    getObject()->beginList(runtime, value);
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(endList) { return jsi::Value(getObject()->endList()); }

  /**
   * (handles, count): the handles of nodes, as doubles in an ArrayBuffer. One
   * call for many nodes: calls are what recording a large scene costs. See
   * RecordingBuilder::insert.
   */
  JSI_HOST_FUNCTION(insert) {
    auto buffer = arguments[0].asObject(runtime).getArrayBuffer(runtime);
    const auto handles = static_cast<size_t>(arguments[1].asNumber());
    if (handles > buffer.size(runtime) / sizeof(double)) {
      throw std::runtime_error("insert(): the buffer has fewer handles");
    }
    return jsi::Value(getObject()->insert(
        reinterpret_cast<double *>(buffer.data(runtime)), handles));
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

  JSI_HOST_FUNCTION(drawArc) {
    getObject()->drawArc(runtime, arguments[0].asObject(runtime));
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
    installHostMethod(runtime, prototype, "beginList", &JSIRecorder::beginList);
    installHostMethod(runtime, prototype, "endList", &JSIRecorder::endList);
    installHostMethod(runtime, prototype, "insert", &JSIRecorder::insert);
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
    installHostMethod(runtime, prototype, "drawArc", &JSIRecorder::drawArc);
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
  }

  // What it records reports its own size through its wrappers. Do not put a
  // made-up number here: a new recorder is made on every React commit and
  // disposed of right after (see Container.native.ts), so the charge would
  // never drive a collection anyway.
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
        recorder->getObject()->setIDs(
            SharedValueIDs(runtime, arguments[1].asObject(runtime)));
      }
      return makeJsiObject(runtime, std::move(recorder));
    };
  }

protected:
  /**
   * JS thread (dispose() or the finalizer): a recording that failed still
   * holds shared values, which are objects of this runtime.
   */
  void releaseResources() override {
    if (auto recorder = getObjectUnchecked()) {
      recorder->releaseSharedValues();
    }
    JsiSkWrappingSharedPtrNativeObject<JSIRecorder,
                                       Recorder>::releaseResources();
  }
};

} // namespace RNSkia
