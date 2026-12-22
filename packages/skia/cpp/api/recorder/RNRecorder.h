#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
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
    // Only commands with interdependent animated props need a check. The
    // command and its props stay at the same address for the recording.
    if constexpr (requires { command->props.validationError(&layout); }) {
      if (command->versionCell >= 0) {
        _inheritanceChecks.emplace_back(
            [props = &command->props](const ValueBlock *values) {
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
  Variables variables{layout};

  // The mapper tags updates with this id so a replacement can distinguish
  // its own updates from those of a mapper that has yet to stop.
  const double id = nextId();

  /**
   * The recording this one replaces in its view, and where it reads the
   * shared values this one reads: for each slot of this recording, the slot
   * of the same shared value there, or -1 when it does not read it. Set on
   * the JS thread before the view is handed the recording (see
   * Container.native.ts), and not changed afterwards.
   */
  void setPredecessor(double recorderId, std::vector<int32_t> slots) {
    _predecessorId = recorderId;
    _predecessorSlots = std::move(slots);
  }

  /**
   * Takes from the recording this one replaces the values it read last, for
   * the shared values both read, and publishes them: this recording is ready
   * from here on, and replays with them until its own mapper has run. A
   * commit that replaces the recording while a shared value animates would
   * otherwise leave the view without a frame to draw until the next run of
   * the mappers, on the next frame of the UI thread, and a commit per frame
   * (a chart that re-renders as it is panned) one frame in two or three.
   *
   * Every binding of this recording needs one of the same shared value, the
   * same type and the same key in `previous`: both then hold the same value,
   * whichever property each is for. Returns false, and takes nothing,
   * otherwise: a shared value `previous` does not read, or reads for
   * another type, a failed or incomplete read, or values incompatible with
   * the new recording (e.g. fewer colors than vertices). The recording
   * then waits for its mapper.
   */
  bool inheritValues(const Recorder &previous) {
    if (variables.empty() || _predecessorId != previous.id ||
        _predecessorSlots.size() != variables.size()) {
      return false;
    }
    const auto from = previous.inheritableBlock();
    if (!from || std::any_of(_predecessorSlots.begin(), _predecessorSlots.end(),
                             [&previous](int32_t slot) {
                               return slot < 0 || static_cast<size_t>(slot) >=
                                                      previous.variables.size();
                             })) {
      return false;
    }
    // Nothing is published until the whole block has been matched and
    // checked against the static properties of this recording.
    auto next = beginRead();
    for (size_t slot = 0; slot < variables.size(); slot++) {
      const auto source = _predecessorSlots[slot];
      const auto &candidates = previous.variables.bindings(source);
      const auto &bindings = variables.bindings(slot);
      // Usually the bindings are still in order. On the first mismatch
      // index the slot once: a grouped value can drive thousands of keys.
      std::unordered_map<Binding::Key, const Binding *, Binding::Key::Hash>
          index;
      for (size_t i = 0; i < bindings.size(); i++) {
        const auto &binding = bindings[i];
        const auto key = binding.bindingKey();
        const Binding *match;
        if (i < candidates.size() && candidates[i].bindingKey() == key) {
          match = &candidates[i];
        } else {
          if (index.empty()) {
            index.reserve(candidates.size());
            for (const auto &candidate : candidates) {
              index.try_emplace(candidate.bindingKey(), &candidate);
            }
          }
          const auto found = index.find(key);
          if (found == index.end()) {
            return false;
          }
          match = found->second;
        }
        binding.copy(*from, match->cell, *next, binding.cell);
        next->write(binding.version, nextVersion());
      }
    }
    for (const auto &check : _inheritanceChecks) {
      if (!check(next.get())) {
        return false;
      }
    }
    endRead(std::move(next), std::nullopt, true);
    _followsPredecessor = true;
    return true;
  }

  /**
   * Whether an update tagged `recorderId` is one for this recording: its
   * own, or one of the recording it took its values from, whose mapper runs
   * until its stop reaches the UI thread and reads the same shared values.
   */
  bool takesUpdatesOf(double recorderId) const {
    return recorderId == id ||
           (_followsPredecessor && recorderId == _predecessorId);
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
   * of JSIRecorder.getSharedValues()), on the calling runtime, and publishes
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
    return readUpdates(runtime, values, nullptr);
  }

  /** The previous mapper sends the same shared values in its slot order. */
  std::optional<std::string> readPredecessorUpdates(jsi::Runtime &runtime,
                                                    const jsi::Array &values) {
    return readUpdates(runtime, values, &_predecessorSlots);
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
    ReadStatus status;
    for (size_t slot = 0; slot < variables.size(); slot++) {
      readSlot(runtime, slot, *variables.sharedValue(slot), *next, status);
    }
    return endRead(std::move(next), std::move(status.error), true,
                   status.everySelector);
  }

private:
  // The recording this one replaces (see setPredecessor), and whether this
  // one took its values (see inheritValues).
  double _predecessorId = 0;
  std::vector<int32_t> _predecessorSlots;
  bool _followsPredecessor = false;
  std::vector<std::function<bool(const ValueBlock *)>> _inheritanceChecks;

  struct ReadStatus {
    std::optional<std::string> error;
    bool everySelector = true;
  };

  std::optional<std::string> readUpdates(jsi::Runtime &runtime,
                                         const jsi::Array &values,
                                         const std::vector<int32_t> *slots) {
    if (variables.empty() || (slots && slots->size() != variables.size())) {
      return std::nullopt;
    }
    auto next = beginRead();
    ReadStatus status;
    const auto size = values.size(runtime);
    bool everyValue = true;
    for (size_t slot = 0; slot < variables.size(); slot++) {
      const auto source = slots ? static_cast<size_t>((*slots)[slot]) : slot;
      if (source >= size) {
        everyValue = false;
        continue;
      }
      auto sharedValue =
          values.getValueAtIndex(runtime, source).asObject(runtime);
      readSlot(runtime, slot, sharedValue, *next, status);
    }
    return endRead(std::move(next), std::move(status.error), everyValue,
                   status.everySelector);
  }

  /**
   * Reads one shared value, once, and writes it through the bindings of its
   * slot into `next`. A binding that throws (a value invalid for its prop)
   * writes nothing; the others of the slot still run. `status` keeps the first
   * failure.
   */
  void readSlot(jsi::Runtime &runtime, size_t slot,
                const jsi::Object &sharedValue, ValueBlock &next,
                ReadStatus &status) {
    const auto fail = [&status](const std::exception &failure) {
      if (!status.error) {
        status.error = failure.what();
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
          status.everySelector = false;
          continue;
        }
        auto object = value.asObject(runtime);
        if (!object.hasProperty(runtime, binding.key.c_str())) {
          status.everySelector = false;
          continue;
        }
        auto selected = object.getProperty(runtime, binding.key.c_str());
        if (selected.isUndefined() || selected.isNull() ||
            (selected.isObject() &&
             selected.asObject(runtime).isFunction(runtime))) {
          status.everySelector = false;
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
