#pragma once

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <jsi/jsi.h>

#include "ColorFilters.h"
#include "Command.h"
#include "Convertor.h"
#include "DrawingCtx.h"
#include "Drawings.h"
#include "ImageFilters.h"
#include "NodeStore.h"
#include "Paint.h"
#include "PathEffects.h"
#include "RNRecording.h"
#include "RNRecordingBuilder.h"
#include "Shaders.h"
#include "rnskia/RNSkPlatformContext.h"

namespace RNSkia {

/** What a Recorder produces. */
struct Recorded {
  std::shared_ptr<Recording> recording;
  /** Those it reads, apart from what only inserted nodes read. */
  SharedValues sharedValues;
};

/**
 * Records a scene from the JS props of the scene graph, on the JS thread, into
 * a Recording, which finish() hands out.
 */
class Recorder {
private:
  /** Records a command whose properties are read from the props of a node. */
  template <typename Cmd, typename... Args>
  void record(jsi::Runtime &runtime, const jsi::Object &props, Args &&...args) {
    JsiPropsReader reader(runtime, props, _variables);
    auto command = std::make_unique<Cmd>(reader, std::forward<Args>(args)...);
    command->versionCells = reader.takeVersions();
    // Only commands with interdependent animated props need a check. The
    // command and its props stay at the same address for the recording.
    if constexpr (requires { command->props.validationError(nullptr); }) {
      if (!command->versionCells.empty()) {
        _builder.addCheck([props = &command->props](const ValueBlock *values) {
          return props->validationError(values) == nullptr;
        });
      }
    }
    _builder.pushCommand(std::move(command));
  }

  void record(CommandType type) {
    _builder.pushCommand(std::make_unique<Command>(type));
  }

public:
  /**
   * `store` and `nodes` are those of the canvas the recording is for: without
   * them it has its own values, and shares no node. What the recording holds
   * is destroyed on the main thread of `context`, wherever its last owner is.
   */
  explicit Recorder(const std::shared_ptr<RNSkPlatformContext> &context,
                    std::shared_ptr<ValueStore> store = nullptr,
                    std::shared_ptr<NodeStore> nodes = nullptr)
      : _nodes(std::move(nodes)),
        _builder(std::move(store),
                 _nodes != nullptr ? _nodes->beginRecording() : 0,
                 releaseOn(context)) {}

  /** Before recording. See SharedValues::setIDs. */
  void setIDs(SharedValueIDs ids) {
    _variables.sharedValues.setIDs(std::move(ids));
  }

  /** The recording. Nothing can be recorded after. */
  Recorded finish() {
    auto recording = _builder.finish();
    return {std::move(recording),
            std::exchange(_variables.sharedValues, SharedValues{})};
  }

  /** Lets go of the shared values of a recording that is abandoned. */
  void releaseSharedValues() { _variables.sharedValues.release(); }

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
      _builder.pushCommand(std::make_unique<SumPathEffectCmd>());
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
      _builder.pushCommand(std::make_unique<LinearToSRGBGammaColorFilterCmd>());
    } else if (nodeType == "skSRGBToLinearGammaColorFilter") {
      _builder.pushCommand(std::make_unique<SRGBToLinearGammaColorFilterCmd>());
    } else if (nodeType == "skLumaColorFilter") {
      _builder.pushCommand(std::make_unique<LumaColorFilterCmd>());
    } else if (nodeType == "skLerpColorFilter") {
      record<LerpColorFilterCmd>(runtime, props);
    } else {
      throw std::runtime_error("Invalid color filter type: " + nodeType);
    }
  }

  void pushImageFilter(jsi::Runtime &runtime, const std::string &nodeType,
                       const jsi::Object &props) {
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
      record<BlendImageFilterCmd>(runtime, props);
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
    JsiPropsReader reader(runtime, props, _variables);
    auto box = std::make_unique<BoxCmd>(reader);
    // The box and its shadows are one command.
    auto versions = reader.takeVersions();
    const auto shadowCount = shadows.size(runtime);
    box->shadows.reserve(shadowCount);
    for (size_t i = 0; i < shadowCount; i++) {
      auto shadow = shadows.getValueAtIndex(runtime, i).asObject(runtime);
      JsiPropsReader shadowReader(runtime, shadow, _variables);
      box->addShadow(shadowReader);
      const auto added = shadowReader.takeVersions();
      versions.insert(versions.end(), added.begin(), added.end());
    }
    box->versionCells = std::move(versions);
    _builder.pushCommand(std::move(box));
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

  void drawArc(jsi::Runtime &runtime, const jsi::Object &props) {
    record<ArcCmd>(runtime, props);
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

  /**
   * Starts the display list of a node, nested in the one being recorded. Its
   * props have the z-index.
   */
  void beginList(jsi::Runtime &runtime,
                 const jsi::Value *propsValue = nullptr) {
    auto &group = _builder.pushGroup();
    if (propsValue != nullptr && propsValue->isObject()) {
      auto object = propsValue->asObject(runtime);
      JsiPropsReader reader(runtime, object, _variables);
      group.read(reader);
    }
  }

  /** Returns the handle of the list for insert(), 0 without a NodeStore. */
  double endList() {
    const auto group = _builder.popGroup();
    return group != nullptr && _nodes != nullptr ? _nodes->add(group) : 0;
  }

  /** See RecordingBuilder::insert. */
  bool insert(double *handles, size_t count) {
    if (_nodes == nullptr) {
      std::fill_n(handles, count, 0);
      return count == 0;
    }
    return _builder.insert(*_nodes, handles, count);
  }

private:
  static Recording::Release
  releaseOn(const std::shared_ptr<RNSkPlatformContext> &context) {
    if (context == nullptr) {
      return nullptr;
    }
    return [context](std::shared_ptr<void> resources) {
      context->runOnMainThread(
          [resources = std::move(resources)]() mutable { resources.reset(); });
    };
  }

  std::shared_ptr<NodeStore> _nodes;
  RecordingBuilder _builder;
  Variables _variables{_builder};
};

} // namespace RNSkia
