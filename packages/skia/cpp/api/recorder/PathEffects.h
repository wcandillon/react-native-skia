#pragma once

#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <include/effects/Sk1DPathEffect.h>
#include <include/effects/Sk2DPathEffect.h>
#include <include/effects/SkCornerPathEffect.h>
#include <include/effects/SkDashPathEffect.h>
#include <include/effects/SkDiscretePathEffect.h>

#include <include/core/SkMatrix.h>
#include <include/core/SkPath.h>

#include "Command.h"
#include "DrawingCtx.h"

namespace RNSkia {

struct DiscretePathEffectProps {
  Prop<float> length;
  Prop<float> deviation;
  Prop<uint32_t> seed;

  template <typename Reader> void read(Reader &reader) {
    reader("length", length);
    reader("deviation", deviation);
    reader("seed", seed);
  }
};

class DiscretePathEffectCmd : public Command {
private:
  DiscretePathEffectProps props;

public:
  template <typename Reader>
  explicit DiscretePathEffectCmd(Reader &reader)
      : Command(CommandType::PushPathEffect) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    ctx->pathEffects.push_back(derive<sk_sp<SkPathEffect>>(ctx, [&]() {
      return SkDiscretePathEffect::Make(props.length.get(values),
                                        props.deviation.get(values),
                                        props.seed.get(values));
    }));
  }
};

struct DashPathEffectProps {
  Prop<std::vector<float>> intervals;
  Prop<float> phase;

  template <typename Reader> void read(Reader &reader) {
    reader("intervals", intervals);
    reader("phase", phase);
  }
};

class DashPathEffectCmd : public Command {
private:
  DashPathEffectProps props;

public:
  template <typename Reader>
  explicit DashPathEffectCmd(Reader &reader)
      : Command(CommandType::PushPathEffect) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    ctx->pathEffects.push_back(derive<sk_sp<SkPathEffect>>(ctx, [&]() {
      const auto &list = props.intervals.get(ctx->values);
      auto intervals = SkSpan(list.data(), list.size());
      return SkDashPathEffect::Make(intervals, props.phase.get(ctx->values));
    }));
  }
};

struct Path1DPathEffectProps {
  Prop<SkPath> path;
  Prop<float> advance;
  Prop<float> phase;
  Prop<SkPath1DPathEffect::Style> style;

  template <typename Reader> void read(Reader &reader) {
    reader("path", path);
    reader("advance", advance);
    reader("phase", phase);
    reader("style", style);
  }
};

class Path1DPathEffectCmd : public Command {
private:
  Path1DPathEffectProps props;

public:
  template <typename Reader>
  explicit Path1DPathEffectCmd(Reader &reader)
      : Command(CommandType::PushPathEffect) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    auto pe = derive<sk_sp<SkPathEffect>>(ctx, [&]() {
      return SkPath1DPathEffect::Make(
          props.path.get(values), props.advance.get(values),
          props.phase.get(values), props.style.get(values));
    });
    if (pe) {
      ctx->pathEffects.push_back(pe);
    }
  }
};

struct Path2DPathEffectProps {
  Prop<SkMatrix> matrix;
  Prop<SkPath> path;

  template <typename Reader> void read(Reader &reader) {
    reader("matrix", matrix);
    reader("path", path);
  }
};

class Path2DPathEffectCmd : public Command {
private:
  Path2DPathEffectProps props;

public:
  template <typename Reader>
  explicit Path2DPathEffectCmd(Reader &reader)
      : Command(CommandType::PushPathEffect) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    auto pe = derive<sk_sp<SkPathEffect>>(ctx, [&]() {
      return SkPath2DPathEffect::Make(props.matrix.get(ctx->values),
                                      props.path.get(ctx->values));
    });
    if (pe) {
      ctx->pathEffects.push_back(pe);
    }
  }
};

struct CornerPathEffectProps {
  Prop<float> r;

  template <typename Reader> void read(Reader &reader) { reader("r", r); }
};

class CornerPathEffectCmd : public Command {
private:
  CornerPathEffectProps props;

public:
  template <typename Reader>
  explicit CornerPathEffectCmd(Reader &reader)
      : Command(CommandType::PushPathEffect) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    auto pe = derive<sk_sp<SkPathEffect>>(ctx, [&]() {
      return SkCornerPathEffect::Make(props.r.get(ctx->values));
    });
    if (pe) {
      ctx->pathEffects.push_back(pe);
    }
  }
};

class SumPathEffectCmd : public Command {
public:
  SumPathEffectCmd() : Command(CommandType::PushPathEffect) {}

  void play(DrawingCtx *ctx) const override {
    // Get all path effects
    auto effects = std::move(ctx->pathEffects);
    ctx->pathEffects.clear(); // Clear the vector since we moved from it

    // Create composer function for path effects
    auto pathEffectComposer = [](sk_sp<SkPathEffect> outer,
                                 sk_sp<SkPathEffect> inner) {
      return SkPathEffect::MakeSum(outer, inner);
    };

    // Compose all effects
    auto composedEffect = derive<sk_sp<SkPathEffect>, sk_sp<SkPathEffect>>(
        ctx, SkSpan<const sk_sp<SkPathEffect>>(effects), [&]() {
          return composeEffects<SkPathEffect>(effects, pathEffectComposer);
        });

    // If we got a valid composed effect, push it back
    if (composedEffect) {
      ctx->pathEffects.push_back(std::move(composedEffect));
    }
  }
};

struct Line2DPathEffectProps {
  Prop<float> width;
  Prop<SkMatrix> matrix;

  template <typename Reader> void read(Reader &reader) {
    reader("width", width);
    reader("matrix", matrix);
  }
};

class Line2DPathEffectCmd : public Command {
private:
  Line2DPathEffectProps props;

public:
  template <typename Reader>
  explicit Line2DPathEffectCmd(Reader &reader)
      : Command(CommandType::PushPathEffect) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    auto pe = derive<sk_sp<SkPathEffect>>(ctx, [&]() {
      return SkLine2DPathEffect::Make(props.width.get(ctx->values),
                                      props.matrix.get(ctx->values));
    });
    if (pe) {
      ctx->pathEffects.push_back(pe);
    }
  }
};

} // namespace RNSkia
