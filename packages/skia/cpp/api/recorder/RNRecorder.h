#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <jsi/jsi.h>

#include "ColorFilters.h"
#include "Command.h"
#include "Convertor.h"
#include "DrawingCtx.h"
#include "Drawings.h"
#include "ImageFilters.h"
#include "Paint.h"
#include "PathEffects.h"
#include "RNRecording.h"
#include "Shaders.h"
#include "rnskia/RNSkPlatformContext.h"

namespace RNSkia {

/**
 * Records a scene from the JS props of the scene graph, on the JS thread,
 * and reads the shared values that drive it (see Variables). A view takes
 * ownership of the recording and replays it on a render thread (see
 * Recording); the Reanimated mapper reads the shared values into it
 * meanwhile.
 */
class Recorder : public Recording {
private:
  static double nextId() {
    static std::atomic<uint64_t> counter{0};
    return static_cast<double>(++counter);
  }

  /** Records a command whose properties are read from the props of a node. */
  template <typename Cmd, typename... Args>
  void record(jsi::Runtime &runtime, const jsi::Object &props, Args &&...args) {
    JsiPropsReader reader(runtime, props, variables);
    auto command = std::make_unique<Cmd>(reader, std::forward<Args>(args)...);
    command->versionCell = reader.version();
    pushCommand(std::move(command));
  }

  void record(CommandType type) {
    pushCommand(std::make_unique<Command>(type));
  }

public:
  std::shared_ptr<RNSkPlatformContext> _context;
  Variables variables{layout};

  // Unique per recording. The Reanimated mapper tags its updates with it so a
  // mapper that outlives its recording (stopMapper() is asynchronous) cannot
  // write into the recording that replaced it.
  const double id = nextId();

  /**
   * Runs on whichever thread drops the last reference: the UI thread when a
   * mapper is the last to let go of a replaced recording, a render thread when
   * a replay is. The commands and the values hold GPU backed resources
   * (images, pictures, paragraphs), which are destroyed on the main thread to
   * release safely.
   */
  ~Recorder() {
    if (!_context) {
      return;
    }
    if (auto resources = detachResources()) {
      _context->runOnMainThread(
          [resources = std::move(resources)]() mutable { resources.reset(); });
    }
  }

  void savePaint(jsi::Runtime &runtime, const jsi::Object &props,
                 bool standalone) {
    record<SavePaintCmd>(runtime, props, standalone);
  }

  void pushShader(jsi::Runtime &runtime, const std::string &nodeType,
                  const jsi::Object &props, int children) {
    if (nodeType == "skShader") {
      record<PushShaderCmd>(runtime, props, children);
    } else if (nodeType == "skImageShader") {
      record<PushImageShaderCmd>(runtime, props);
    } else if (nodeType == "skColorShader") {
      record<ColorShaderCmd>(runtime, props);
    } else if (nodeType == "skTurbulence") {
      record<TurbulenceCmd>(runtime, props);
    } else if (nodeType == "skFractalNoise") {
      record<FractalNoiseCmd>(runtime, props);
    } else if (nodeType == "skLinearGradient") {
      record<LinearGradientCmd>(runtime, props);
    } else if (nodeType == "skRadialGradient") {
      record<RadialGradientCmd>(runtime, props);
    } else if (nodeType == "skSweepGradient") {
      record<SweepGradientCmd>(runtime, props);
    } else if (nodeType == "skTwoPointConicalGradient") {
      record<TwoPointConicalGradientCmd>(runtime, props);
    } else if (nodeType == "skBlend") {
      record<BlendShaderCmd>(runtime, props);
    } else {
      throw std::runtime_error("Invalid shader type: " + nodeType);
    }
  }

  void pushPathEffect(jsi::Runtime &runtime, const std::string &nodeType,
                      const jsi::Object &props) {
    if (nodeType == "skDiscretePathEffect") {
      record<DiscretePathEffectCmd>(runtime, props);
    } else if (nodeType == "skDashPathEffect") {
      record<DashPathEffectCmd>(runtime, props);
    } else if (nodeType == "skPath1DPathEffect") {
      record<Path1DPathEffectCmd>(runtime, props);
    } else if (nodeType == "skPath2DPathEffect") {
      record<Path2DPathEffectCmd>(runtime, props);
    } else if (nodeType == "skCornerPathEffect") {
      record<CornerPathEffectCmd>(runtime, props);
    } else if (nodeType == "skSumPathEffect") {
      pushCommand(std::make_unique<SumPathEffectCmd>());
    } else if (nodeType == "skLine2DPathEffect") {
      record<Line2DPathEffectCmd>(runtime, props);
    } else {
      throw std::runtime_error("Invalid path effect type: " + nodeType);
    }
  }

  void pushColorFilter(jsi::Runtime &runtime, const std::string &nodeType,
                       const jsi::Object &props) {
    if (nodeType == "skMatrixColorFilter") {
      record<MatrixColorFilterCmd>(runtime, props);
    } else if (nodeType == "skBlendColorFilter") {
      record<BlendColorFilterCmd>(runtime, props);
    } else if (nodeType == "skLinearToSRGBGammaColorFilter") {
      pushCommand(std::make_unique<LinearToSRGBGammaColorFilterCmd>());
    } else if (nodeType == "skSRGBToLinearGammaColorFilter") {
      pushCommand(std::make_unique<SRGBToLinearGammaColorFilterCmd>());
    } else if (nodeType == "skLumaColorFilter") {
      pushCommand(std::make_unique<LumaColorFilterCmd>());
    } else if (nodeType == "skLerpColorFilter") {
      record<LerpColorFilterCmd>(runtime, props);
    } else {
      throw std::runtime_error("Invalid color filter type: " + nodeType);
    }
  }

  void pushImageFilter(jsi::Runtime &runtime, const std::string &nodeType,
                       const jsi::Object &props, int children) {
    if (nodeType == "skOffsetImageFilter") {
      record<OffsetImageFilterCmd>(runtime, props);
    } else if (nodeType == "skDisplacementMapImageFilter") {
      record<DisplacementMapImageFilterCmd>(runtime, props);
    } else if (nodeType == "skBlurImageFilter") {
      record<BlurImageFilterCmd>(runtime, props);
    } else if (nodeType == "skDropShadowImageFilter") {
      record<DropShadowImageFilterCmd>(runtime, props);
    } else if (nodeType == "skMorphologyImageFilter") {
      record<MorphologyImageFilterCmd>(runtime, props);
    } else if (nodeType == "skBlendImageFilter") {
      record<BlendImageFilterCmd>(runtime, props, children);
    } else if (nodeType == "skRuntimeShaderImageFilter") {
      record<RuntimeShaderImageFilterCmd>(runtime, props);
    } else if (nodeType == "skImageFilter") {
      record<ImageFilterCmd>(runtime, props);
    } else {
      throw std::runtime_error("Invalid image filter type: " + nodeType);
    }
  }

  void composePathEffect() { record(CommandType::ComposePathEffect); }

  void composeImageFilter() { record(CommandType::ComposeImageFilter); }

  void composeColorFilter() { record(CommandType::ComposeColorFilter); }

  void pushBlurMaskFilter(jsi::Runtime &runtime, const jsi::Object &props) {
    record<BlurMaskFilterCmd>(runtime, props);
  }

  void saveCTM(jsi::Runtime &runtime, const jsi::Object &props) {
    record<SaveCTMCmd>(runtime, props);
  }

  void restoreCTM() { record(CommandType::RestoreCTM); }

  void restorePaint() { record(CommandType::RestorePaint); }

  void drawRect(jsi::Runtime &runtime, const jsi::Object &props) {
    record<RectCmd>(runtime, props);
  }

  void drawCircle(jsi::Runtime &runtime, const jsi::Object &props) {
    record<CircleCmd>(runtime, props);
  }

  void drawLine(jsi::Runtime &runtime, const jsi::Object &props) {
    record<LineCmd>(runtime, props);
  }

  void drawTextPath(jsi::Runtime &runtime, const jsi::Object &props) {
    record<TextPathCmd>(runtime, props);
  }

  void drawText(jsi::Runtime &runtime, const jsi::Object &props) {
    record<TextCmd>(runtime, props);
  }

  void drawPath(jsi::Runtime &runtime, const jsi::Object &props) {
    record<PathCmd>(runtime, props);
  }

  void drawPaint() { record(CommandType::DrawPaint); }

  void drawBox(jsi::Runtime &runtime, const jsi::Object &props,
               const jsi::Array &shadows) {
    JsiPropsReader reader(runtime, props, variables);
    auto box = std::make_unique<BoxCmd>(reader);
    // The box and its shadows are one command: one version cell for all of
    // their properties, as record() gives a command.
    auto version = reader.version();
    const auto shadowCount = shadows.size(runtime);
    box->shadows.reserve(shadowCount);
    for (size_t i = 0; i < shadowCount; i++) {
      auto shadow = shadows.getValueAtIndex(runtime, i).asObject(runtime);
      JsiPropsReader shadowReader(runtime, shadow, variables, version);
      box->addShadow(shadowReader);
      version = shadowReader.version();
    }
    box->versionCell = version;
    pushCommand(std::move(box));
  }

  void drawImage(jsi::Runtime &runtime, const jsi::Object &props) {
    record<ImageCmd>(runtime, props);
  }

  void drawPoints(jsi::Runtime &runtime, const jsi::Object &props) {
    record<PointsCmd>(runtime, props);
  }

  void drawRRect(jsi::Runtime &runtime, const jsi::Object &props) {
    record<RRectCmd>(runtime, props);
  }

  void drawOval(jsi::Runtime &runtime, const jsi::Object &props) {
    record<OvalCmd>(runtime, props);
  }

  void drawPatch(jsi::Runtime &runtime, const jsi::Object &props) {
    record<PatchCmd>(runtime, props);
  }

  void drawVertices(jsi::Runtime &runtime, const jsi::Object &props) {
    record<VerticesCmd>(runtime, props);
  }

  void drawDiffRect(jsi::Runtime &runtime, const jsi::Object &props) {
    record<DiffRectCmd>(runtime, props);
  }

  void drawTextBlob(jsi::Runtime &runtime, const jsi::Object &props) {
    record<TextBlobCmd>(runtime, props);
  }

  void drawGlyphs(jsi::Runtime &runtime, const jsi::Object &props) {
    record<GlyphsCmd>(runtime, props);
  }

  void drawPicture(jsi::Runtime &runtime, const jsi::Object &props) {
    record<PictureCmd>(runtime, props);
  }

  void drawImageSVG(jsi::Runtime &runtime, const jsi::Object &props) {
    record<ImageSVGCmd>(runtime, props);
  }

  void drawParagraph(jsi::Runtime &runtime, const jsi::Object &props) {
    record<ParagraphCmd>(runtime, props);
  }

  void drawAtlas(jsi::Runtime &runtime, const jsi::Object &props) {
    record<AtlasCmd>(runtime, props);
  }

  void drawSkottie(jsi::Runtime &runtime, const jsi::Object &props) {
    record<SkottieCmd>(runtime, props);
  }

  void materializePaint() { record(CommandType::MaterializePaint); }

  void restorePaintDeclaration() {
    record(CommandType::RestorePaintDeclaration);
  }

  void saveLayer() { record(CommandType::SaveLayer); }

  void saveBackdropFilter() { record(CommandType::SaveBackdropFilter); }

  void saveGroup(jsi::Runtime &runtime,
                 const jsi::Value *propsValue = nullptr) {
    auto group = std::make_unique<GroupCommand>();
    if (propsValue != nullptr && propsValue->isObject()) {
      auto object = propsValue->asObject(runtime);
      JsiPropsReader reader(runtime, object, variables);
      group->read(reader);
    }
    pushGroup(std::move(group));
  }

  void restoreGroup() { popGroup(); }

  /**
   * Reads the current value of each shared value, in slot order (the order
   * of JsiRecorder.getSharedValues()), on the calling runtime, and publishes
   * them in one step. The replays that start from there on (on whichever
   * thread replays) draw with them: the caller never waits for a replay.
   *
   * A value that cannot be read (invalid for its prop) leaves that property
   * as it was, and the recording is not ready before a read of every value
   * succeeds. The error is returned once, for the caller to report (see
   * Recording::endRead).
   */
  std::optional<std::string> readUpdates(jsi::Runtime &runtime,
                                         const jsi::Array &values) {
    if (variables.empty()) {
      return std::nullopt;
    }
    auto next = beginRead();
    std::optional<std::string> error;
    const auto count = std::min(values.size(runtime), variables.size());
    for (size_t slot = 0; slot < count; slot++) {
      auto sharedValue =
          values.getValueAtIndex(runtime, slot).asObject(runtime);
      readSlot(runtime, slot, sharedValue, *next, error);
    }
    return endRead(std::move(next), std::move(error),
                   count == variables.size());
  }

  /**
   * Reads the shared values the recording still holds (getSharedValues() has
   * not taken them), on the recording runtime. For a recording played on the
   * JS thread, which no mapper updates: on Reanimated 4, each read is a
   * blocking round trip to the UI thread, so a view's recording gets its
   * values from the mapper instead. Errors as readUpdates().
   */
  std::optional<std::string> readSharedValues(jsi::Runtime &runtime) {
    // getSharedValues() takes every shared value at once, and only then can
    // a mapper read them: returning here keeps the two reads from ever
    // running on the same recording, where the read published last would
    // undo the other one (each publishes a whole block).
    if (variables.empty() || variables.sharedValue(0) == nullptr) {
      return std::nullopt;
    }
    auto next = beginRead();
    std::optional<std::string> error;
    for (size_t slot = 0; slot < variables.size(); slot++) {
      readSlot(runtime, slot, *variables.sharedValue(slot), *next, error);
    }
    return endRead(std::move(next), std::move(error), true);
  }

private:
  /**
   * Reads one shared value, once, and writes it through the bindings of its
   * slot into `next`. A binding that throws (a value invalid for its prop)
   * writes nothing; the others of the slot still run. `error` keeps the first
   * failure.
   */
  void readSlot(jsi::Runtime &runtime, size_t slot,
                const jsi::Object &sharedValue, ValueBlock &next,
                std::optional<std::string> &error) {
    const auto fail = [&error](const std::exception &failure) {
      if (!error) {
        error = failure.what();
      }
    };
    jsi::Value value;
    try {
      value = sharedValue.getProperty(runtime, "value");
    } catch (const std::exception &failure) {
      fail(failure);
      return;
    }
    for (const auto &binding : variables.bindings(slot)) {
      try {
        if (!binding.hasKey) {
          if (binding.write(runtime, value, next, binding.cell)) {
            next.write(binding.version, nextVersion());
          }
          continue;
        }
        // A selector reads one key of the object the shared value holds, and
        // writes nothing while the object does not have a value for it.
        if (!value.isObject()) {
          continue;
        }
        auto object = value.asObject(runtime);
        if (!object.hasProperty(runtime, binding.key.c_str())) {
          continue;
        }
        auto selected = object.getProperty(runtime, binding.key.c_str());
        if (selected.isUndefined() || selected.isNull() ||
            (selected.isObject() &&
             selected.asObject(runtime).isFunction(runtime))) {
          continue;
        }
        if (binding.write(runtime, selected, next, binding.cell)) {
          next.write(binding.version, nextVersion());
        }
      } catch (const std::exception &failure) {
        fail(failure);
      }
    }
  }
};

} // namespace RNSkia
