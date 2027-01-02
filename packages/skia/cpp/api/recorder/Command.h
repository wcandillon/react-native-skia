#pragma once

#include <algorithm>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "include/core/SkSpan.h"

#include "DrawingCtx.h"
#include "ReplayCache.h"
#include "ValueStore.h"
#include "Values.h"

namespace RNSkia {

enum CommandType {
  // Context
  Group,
  SavePaint,
  RestorePaint,
  SaveCTM,
  RestoreCTM,
  PushColorFilter,
  PushBlurMaskFilter,
  PushImageFilter,
  PushPathEffect,
  PushShader,
  ComposeColorFilter,
  ComposeImageFilter,
  ComposePathEffect,
  MaterializePaint,
  SaveBackdropFilter,
  SaveLayer,
  RestorePaintDeclaration,
  // Drawing: from here on, every command draws with the current paint (see
  // isDrawingCommand).
  DrawBox,
  DrawImage,
  DrawCircle,
  DrawPaint,
  DrawPoints,
  DrawPath,
  DrawRect,
  DrawRRect,
  DrawOval,
  DrawLine,
  DrawPatch,
  DrawVertices,
  DrawDiffRect,
  DrawText,
  DrawTextPath,
  DrawTextBlob,
  DrawGlyphs,
  DrawPicture,
  DrawImageSVG,
  DrawParagraph,
  DrawAtlas,
  DrawSkottie,
  DrawArc
};

inline bool isDrawingCommand(CommandType type) {
  return type >= CommandType::DrawBox;
}

/**
 * A recorded command. The context commands without properties (restore,
 * compose, materialize, the layers) and DrawPaint are plain instances of this
 * class and play through their type; every command with properties is a
 * subclass that overrides play().
 *
 * A command is immutable once recorded: a property driven by a shared value
 * is read from the value block of the replay (DrawingCtx::values, see Prop),
 * so the same command list can be replayed with any block.
 */
class Command {
public:
  const CommandType type;
  /**
   * Where the value block holds the versions of the animated properties of
   * the command: a read that changes one of them gives it a version greater
   * than any before. Empty for a command without animated properties.
   */
  std::vector<int32_t> versionCells;

  explicit Command(CommandType t) : type(t) {}
  virtual ~Command() = default;

  /**
   * Applies the command to the drawing context. A context command pushes its
   * effect, paint or CTM; a drawing command draws with the current paint, and
   * the recorder plays it once per paint declared on the node.
   */
  virtual void play(DrawingCtx *ctx) const {
    switch (type) {
    case CommandType::RestorePaint:
      ctx->restorePaint();
      break;
    case CommandType::RestoreCTM:
      ctx->canvas->restore();
      break;
    case CommandType::ComposeColorFilter:
      compose(ctx, ctx->colorFilters,
              [](const sk_sp<SkColorFilter> &outer,
                 const sk_sp<SkColorFilter> &inner) {
                return SkColorFilters::Compose(outer, inner);
              });
      break;
    case CommandType::ComposeImageFilter:
      compose(ctx, ctx->imageFilters,
              [](const sk_sp<SkImageFilter> &outer,
                 const sk_sp<SkImageFilter> &inner) {
                return SkImageFilters::Compose(outer, inner);
              });
      break;
    case CommandType::ComposePathEffect:
      compose(ctx, ctx->pathEffects,
              [](const sk_sp<SkPathEffect> &outer,
                 const sk_sp<SkPathEffect> &inner) {
                return SkPathEffect::MakeCompose(outer, inner);
              });
      break;
    case CommandType::MaterializePaint:
      ctx->materializePaint();
      break;
    case CommandType::RestorePaintDeclaration: {
      ctx->materializePaint();
      auto paint = ctx->restorePaint();
      ctx->paintDeclarations.push_back(paint);
      break;
    }
    case CommandType::SaveBackdropFilter:
      ctx->saveBackdropFilter();
      break;
    case CommandType::SaveLayer: {
      ctx->materializePaint();
      // A <Layer> draws through the paint declared on it (its <Paint> child),
      // or without one when it has none.
      const SkPaint *paint = nullptr;
      SkPaint layerPaint;
      if (!ctx->paintDeclarations.empty()) {
        layerPaint = ctx->paintDeclarations.back();
        ctx->paintDeclarations.pop_back();
        paint = &layerPaint;
      }
      ctx->canvas->saveLayer(
          SkCanvas::SaveLayerRec(nullptr, paint, nullptr, 0));
      break;
    }
    case CommandType::DrawPaint:
      ctx->canvas->drawPaint(ctx->getPaint());
      break;
    default:
      throw std::runtime_error("Command " + std::to_string(type) +
                               " cannot play itself");
    }
  }

protected:
  /**
   * What the command keeps between replays, created empty the first time: a
   * T, always the same one. Only for a replay that has the cache
   * (DrawingCtx::hasCache).
   */
  template <typename T> T &entry() const {
    if (_kept == nullptr) {
      _kept = std::make_unique<T>();
    }
    return static_cast<T &>(*_kept);
  }

  /**
   * What a command builds from its properties (a shader, a filter, a blob),
   * kept from one replay to the next: `make` only runs again once a read
   * changed an animated property of the command, and never for a command
   * without any. Without a cache (see ReplayCache) it runs on each replay.
   * A command derives a single type of object.
   */
  template <typename T, typename Make>
  T derive(DrawingCtx *ctx, Make &&make) const {
    if (!ctx->hasCache) {
      return make();
    }
    auto &derived = entry<Derived<T>>();
    const auto current = version(ctx->values);
    if (!derived.valid || derived.version != current) {
      derived.object = make();
      derived.version = current;
      derived.valid = true;
    }
    return derived.object;
  }

  /**
   * Same, for what is also built from objects of the context (the children
   * of a shader, the filters a blend takes): `make` runs again when one of
   * them is another object than at the previous replay.
   */
  template <typename T, typename Input, typename Make>
  T derive(DrawingCtx *ctx, SkSpan<const Input> inputs, Make &&make) const {
    if (!ctx->hasCache) {
      return make();
    }
    auto &derived = entry<DerivedFrom<T, Input>>();
    const auto current = version(ctx->values);
    if (!derived.valid || derived.version != current ||
        !std::equal(inputs.begin(), inputs.end(), derived.inputs.begin(),
                    derived.inputs.end())) {
      derived.object = make();
      derived.inputs.assign(inputs.begin(), inputs.end());
      derived.version = current;
      derived.valid = true;
    }
    return derived.object;
  }

private:
  mutable std::unique_ptr<ReplayCache::Entry> _kept;

  template <typename T> struct Derived : ReplayCache::Entry {
    T object{};
    uint64_t version = 0;
    bool valid = false;
  };

  template <typename T, typename Input> struct DerivedFrom : Derived<T> {
    // Kept alive, so that an input cannot be mistaken for a later object
    // allocated where it was.
    std::vector<Input> inputs;
  };

  uint64_t version(const ValueBlock *values) const {
    uint64_t version = 0;
    for (const auto cell : versionCells) {
      version = std::max(version, values->read<uint64_t>(cell));
    }
    return version;
  }

  /** Replaces the two effects on top of a stack with their composition. */
  template <typename T, typename Make>
  void compose(DrawingCtx *ctx, std::vector<sk_sp<T>> &effects,
               Make &&make) const {
    if (effects.size() < 2) {
      return;
    }
    const sk_sp<T> inputs[2] = {effects[effects.size() - 1],
                                effects[effects.size() - 2]};
    effects.resize(effects.size() - 2);
    effects.push_back(
        derive<sk_sp<T>, sk_sp<T>>(ctx, SkSpan<const sk_sp<T>>(inputs), [&]() {
          return make(inputs[0], inputs[1]);
        }));
  }
};

/**
 * Played by the recording, which draws the groups among the children in the
 * order of their z-index. It has everything its commands need: the recordings
 * of a canvas share the groups of the nodes that did not change (see
 * NodeStore).
 */
class GroupCommand : public Command {
public:
  /** Whether an object that JS can change is as it was when recorded. */
  using Source = std::function<bool()>;
  using Check = std::function<bool(const ValueBlock *)>;

  /** For the commands of the group itself, not of the groups in it. */
  struct Resources {
    explicit Resources(std::shared_ptr<ValueStore> store)
        : cells(std::move(store)) {}
    /** The values that drive the animated properties. */
    ValueStore::CellRefs cells;
    /** What the values have to satisfy (see Recording::useCurrentValues). */
    // A deque: the recordings point to them.
    std::deque<Check> checks;
    std::vector<Source> sources;
  };

  Prop<std::optional<float>> zIndex;
  std::vector<std::shared_ptr<Command>> children;
  /** Only for a group that is animated or was recorded from sources. */
  std::unique_ptr<Resources> resources;
  /** Whether a property of the group, or of one in it, is animated. */
  bool isAnimated = false;
  /** Whether the group, or one in it, was recorded from sources. */
  bool hasSources = false;

  // On the JS thread only, which can change them once the group is recorded.
  /** The last recording that has the group, when it is animated. */
  uint64_t recordedIn = 0;

  /**
   * Whether the z-index of a child group is animated. The children are then
   * ordered at each replay; otherwise they were when the group was recorded
   * (see RecordingBuilder::popGroup).
   */
  bool ordersAtReplay = false;

  GroupCommand() : Command(CommandType::Group) {}

  template <typename Reader> void read(Reader &reader) {
    reader("zIndex", zIndex);
  }

  /** Calls `visit` with each group in this one, itself included, for which
   * `enter` is true, and that is in no group for which it is not. */
  template <typename Enter, typename Visit>
  void walk(const Enter &enter, const Visit &visit) {
    if (!enter(*this)) {
      return;
    }
    visit(*this);
    for (const auto &child : children) {
      if (child->type == CommandType::Group) {
        static_cast<GroupCommand &>(*child).walk(enter, visit);
      }
    }
  }

  /** Whether the objects it was recorded from are as they were. */
  bool isUpToDate() {
    bool upToDate = true;
    walk(
        [&](const GroupCommand &group) { return upToDate && group.hasSources; },
        [&](const GroupCommand &group) {
          if (group.resources != nullptr) {
            const auto &sources = group.resources->sources;
            upToDate =
                std::all_of(sources.begin(), sources.end(),
                            [](const Source &source) { return source(); });
          }
        });
    return upToDate;
  }
};

} // namespace RNSkia
