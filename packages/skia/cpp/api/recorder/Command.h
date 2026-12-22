#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "include/core/SkSpan.h"

#include "DrawingCtx.h"
#include "ReplayCache.h"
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
  DrawSkottie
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
  /** The position of the command in its recording (see ReplayCache). */
  uint32_t index = 0;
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
   * What a command builds from its properties (a shader, a filter, a blob),
   * kept from one replay to the next: `make` only runs again once a read
   * changed an animated property of the command, and never for a command
   * without any. Without a cache (see ReplayCache) it runs on each replay.
   * A command derives a single type of object.
   */
  template <typename T, typename Make>
  T derive(DrawingCtx *ctx, Make &&make) const {
    if (ctx->cache == nullptr) {
      return make();
    }
    auto &derived = ctx->cache->entry<Derived<T>>(index);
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
    if (ctx->cache == nullptr) {
      return make();
    }
    auto &derived = ctx->cache->entry<DerivedFrom<T, Input>>(index);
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
 * order of their z-index.
 */
class GroupCommand : public Command {
public:
  Prop<std::optional<float>> zIndex;
  std::vector<std::unique_ptr<Command>> children;
  /**
   * Whether the z-index of a child group is animated. The children are then
   * ordered at each replay; otherwise they were when the group was recorded
   * (see Recording::popGroup).
   */
  bool ordersAtReplay = false;

  GroupCommand() : Command(CommandType::Group) {}

  template <typename Reader> void read(Reader &reader) {
    reader("zIndex", zIndex);
  }
};

} // namespace RNSkia
