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
 * Recording); the Reanimated mapper reads the shared values into its value
 * store meanwhile.
 */
class Recorder : public Recording {
private:
  /** Records a command whose properties are read from the props of a node. */
  template <typename Cmd, typename... Args>
  void record(jsi::Runtime &runtime, const jsi::Object &props, Args &&...args) {
    JsiPropsReader reader(runtime, props, variables);
    auto command = std::make_unique<Cmd>(reader, std::forward<Args>(args)...);
    command->versionCells = reader.takeVersions();
    // Only commands with interdependent animated props need a check. The
    // command and its props stay at the same address for the recording.
    if constexpr (requires { command->props.validationError(nullptr); }) {
      if (!command->versionCells.empty()) {
        addCheck([props = &command->props](const ValueBlock *values) {
          return props->validationError(values) == nullptr;
        });
      }
    }
    pushCommand(std::move(command));
  }

  void record(CommandType type) {
    pushCommand(std::make_unique<Command>(type));
  }

public:
  std::shared_ptr<RNSkPlatformContext> _context;
  Variables variables{*this};

  /**
   * `store` and `nodes` are those of the canvas the recording is for: without
   * them it has its own values, and shares no node.
   */
  explicit Recorder(std::shared_ptr<ValueStore> store = nullptr,
                    std::shared_ptr<NodeStore> nodes = nullptr)
      : Recording(std::move(store)), _nodes(std::move(nodes)) {
    if (_nodes != nullptr) {
      _number = _nodes->beginRecording();
      setNumber(_number);
    }
  }

  /**
   * Registers the shared values of the recording, in the order of
   * JSIRecorder.getSharedValues(), for readUpdates(); returns the ID of the
   * reader. It reads them for the recordings that follow too.
   */
  double openReader() const { return store()->openReader(valueIDs()); }

  /** Whether this reader reads the shared values of the recording, only. */
  bool isReading(double readerId) const {
    return store()->isReading(readerId, valueIDs());
  }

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
    JsiPropsReader reader(runtime, props, variables);
    auto box = std::make_unique<BoxCmd>(reader);
    // The box and its shadows are one command.
    auto versions = reader.takeVersions();
    const auto shadowCount = shadows.size(runtime);
    box->shadows.reserve(shadowCount);
    for (size_t i = 0; i < shadowCount; i++) {
      auto shadow = shadows.getValueAtIndex(runtime, i).asObject(runtime);
      JsiPropsReader shadowReader(runtime, shadow, variables);
      box->addShadow(shadowReader);
      const auto added = shadowReader.takeVersions();
      versions.insert(versions.end(), added.begin(), added.end());
    }
    box->versionCells = std::move(versions);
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
    auto &group = pushGroup();
    if (propsValue != nullptr && propsValue->isObject()) {
      auto object = propsValue->asObject(runtime);
      JsiPropsReader reader(runtime, object, variables);
      group.read(reader);
    }
  }

  /** Returns the handle of the group for retain(), 0 without a NodeStore. */
  double restoreGroup() {
    const auto group = popGroup();
    return group != nullptr && _nodes != nullptr ? _nodes->add(group) : 0;
  }

  /** See Recording::retain. */
  bool retain(double *handles, size_t count) {
    if (_nodes == nullptr) {
      std::fill_n(handles, count, 0);
      return count == 0;
    }
    return Recording::retain(*_nodes, handles, count);
  }

  /**
   * To call once the recording is the one of the canvas: the next one takes
   * the nodes that did not change from it. Nothing can be recorded after.
   */
  static void finish(const std::shared_ptr<Recorder> &recorder) {
    // The recording lets go of the nodes: they hold it from here on.
    if (const auto nodes = std::move(recorder->_nodes)) {
      nodes->finishRecording(recorder->_number, recorder);
    }
  }

  struct ReadResult {
    /** Whether the reader is one of the store. */
    bool isKnown;
    /** The error to report, once (see ValueStore::Read::publish). */
    std::optional<std::string> error;
  };

  /**
   * Reads the current value of each shared value of a reader, passed in its
   * order, on the calling runtime, and publishes them in one step. The
   * replays that start from there on (on whichever thread replays) draw with
   * them: the caller never waits for a replay.
   */
  ReadResult readUpdates(jsi::Runtime &runtime, double readerId,
                         const jsi::Array &values) {
    ValueStore::Read read(store(), readerId);
    if (!read.isKnown()) {
      return {false, std::nullopt};
    }
    const auto count = std::min(read.size(), values.size(runtime));
    for (size_t i = 0; i < count; i++) {
      readSharedValue(runtime,
                      values.getValueAtIndex(runtime, i).asObject(runtime),
                      read, i);
    }
    return {true, read.publish()};
  }

  /**
   * Reads the shared values the recording still holds (getSharedValues() has
   * not taken them), on the recording runtime. For a recording played on the
   * JS thread, which no mapper updates: on Reanimated 4, each read is a
   * blocking round trip to the UI thread, so a view's recording gets its
   * values from the mapper instead. Errors as readUpdates().
   */
  std::optional<std::string> readSharedValues(jsi::Runtime &runtime) {
    const auto &sharedValues = variables.sharedValues();
    if (sharedValues.empty()) {
      return std::nullopt;
    }
    ValueStore::Read read(store(), variables.valueIDs());
    for (size_t i = 0; i < sharedValues.size(); i++) {
      readSharedValue(runtime, sharedValues[i], read, i);
    }
    return read.publish();
  }

private:
  std::shared_ptr<NodeStore> _nodes;
  uint64_t _number = 0;
};

} // namespace RNSkia
