#pragma once

#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <include/core/SkSamplingOptions.h>
#include <include/effects/SkGradient.h>
#include <include/effects/SkPerlinNoiseShader.h>

#include <include/core/SkImage.h>

#include "Command.h"
#include "DrawingCtx.h"
#include "ImageFit.h"
#include "Paint.h"
#include "PropTypes.h"

namespace RNSkia {

struct PushShaderProps : TransformProps {
  Prop<sk_sp<SkRuntimeEffect>> source;
  Prop<Uniforms> uniforms;

  template <typename Reader> void read(Reader &reader) {
    readTransform(reader);
    reader("source", source);
    reader("uniforms", uniforms);
  }

  const char *validationError(const ValueBlock *values) const {
    return uniformError(source.get(values), uniforms.get(values));
  }
};

class PushShaderCmd : public Command {
private:
  int children;

public:
  PushShaderProps props;

  template <typename Reader>
  PushShaderCmd(Reader &reader, int children)
      : Command(CommandType::PushShader), children(children) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    std::vector<sk_sp<SkShader>> childrenShaders = ctx->popShaders(children);
    ctx->shaders.push_back(derive<sk_sp<SkShader>, sk_sp<SkShader>>(
        ctx, SkSpan<const sk_sp<SkShader>>(childrenShaders), [&]() {
          const auto &source = props.source.get(values);
          auto m3 = props.localMatrix(values);
          auto uniformsData =
              processUniforms(source, props.uniforms.get(values));
          return source->makeShader(std::move(uniformsData),
                                    childrenShaders.data(),
                                    childrenShaders.size(), &m3);
        }));
  }
};

struct PushImageShaderProps : TransformProps {
  Prop<SkTileMode> tx;
  Prop<SkTileMode> ty;
  Prop<float> x;
  Prop<float> y;
  Prop<std::optional<float>> width;
  Prop<std::optional<float>> height;
  Prop<std::optional<SkRect>> rect;
  Prop<std::string> fit;
  Prop<std::optional<sk_sp<SkImage>>> image;
  Prop<std::optional<SkSamplingOptions>> sampling;

  template <typename Reader> void read(Reader &reader) {
    reader("tx", tx);
    reader("ty", ty);
    reader("rect", rect);
    reader("image", image);
    reader("sampling", sampling);
    readTransform(reader);
    reader("fit", fit);
    reader("x", x);
    reader("y", y);
    reader("width", width);
    reader("height", height);
  }
};

class PushImageShaderCmd : public Command {
private:
  PushImageShaderProps props;

public:
  template <typename Reader>
  explicit PushImageShaderCmd(Reader &reader)
      : Command(CommandType::PushShader) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    const auto &image = props.image.get(values);
    if (!image.has_value()) {
      return;
    }
    ctx->shaders.push_back(derive<sk_sp<SkShader>>(ctx, [&]() {
      const auto &img = image.value();
      SkMatrix m33;
      const auto rect = props.rect.get(values);
      const auto width = props.width.get(values);
      const auto height = props.height.get(values);
      auto hasRect =
          rect.has_value() || (width.has_value() && height.has_value());
      if (hasRect) {
        auto src = SkRect::MakeXYWH(0, 0, img->width(), img->height());
        auto dst =
            rect.has_value()
                ? rect.value()
                : SkRect::MakeXYWH(props.x.get(values), props.y.get(values),
                                   width.value(), height.value());
        auto rects = RNSkiaImage::fitRects(props.fit.get(values), src, dst);
        auto m = RNSkiaImage::rect2rect(rects.src, rects.dst);
        m33.preConcat(m);
      }
      SkMatrix lm;
      lm.preConcat(m33);
      lm.preConcat(props.localMatrix(values));
      const auto &sampling = props.sampling.get(values);
      return img->makeShader(
          props.tx.get(values), props.ty.get(values),
          sampling.value_or(SkSamplingOptions(SkFilterMode::kLinear)), &lm);
    }));
  }
};

struct ColorShaderProps {
  Prop<SkColor> color;

  template <typename Reader> void read(Reader &reader) {
    reader("color", color);
  }
};

class ColorShaderCmd : public Command {
private:
  ColorShaderProps props;

public:
  template <typename Reader>
  explicit ColorShaderCmd(Reader &reader) : Command(CommandType::PushShader) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    ctx->shaders.push_back(derive<sk_sp<SkShader>>(
        ctx, [&]() { return SkShaders::Color(props.color.get(ctx->values)); }));
  }
};

struct NoiseProps {
  Prop<float> freqX;
  Prop<float> freqY;
  Prop<int> octaves;
  Prop<float> seed;
  Prop<float> tileWidth;
  Prop<float> tileHeight;

  template <typename Reader> void read(Reader &reader) {
    reader("freqX", freqX);
    reader("freqY", freqY);
    reader("octaves", octaves);
    reader("seed", seed);
    reader("tileWidth", tileWidth);
    reader("tileHeight", tileHeight);
  }
};

class TurbulenceCmd : public Command {
private:
  NoiseProps props;

public:
  template <typename Reader>
  explicit TurbulenceCmd(Reader &reader) : Command(CommandType::PushShader) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    ctx->shaders.push_back(derive<sk_sp<SkShader>>(ctx, [&]() {
      auto size = SkISize::Make(props.tileWidth.get(values),
                                props.tileHeight.get(values));
      return SkShaders::MakeTurbulence(
          props.freqX.get(values), props.freqY.get(values),
          props.octaves.get(values), props.seed.get(values), &size);
    }));
  }
};

class FractalNoiseCmd : public Command {
private:
  NoiseProps props;

public:
  template <typename Reader>
  explicit FractalNoiseCmd(Reader &reader) : Command(CommandType::PushShader) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    ctx->shaders.push_back(derive<sk_sp<SkShader>>(ctx, [&]() {
      auto size = SkISize::Make(props.tileWidth.get(values),
                                props.tileHeight.get(values));
      return SkShaders::MakeFractalNoise(
          props.freqX.get(values), props.freqY.get(values),
          props.octaves.get(values), props.seed.get(values), &size);
    }));
  }
};

struct GradientProps : TransformProps {
  Prop<std::vector<SkColor>> colors;
  Prop<std::optional<std::vector<float>>> positions;
  Prop<std::optional<SkTileMode>> mode;
  Prop<std::optional<uint32_t>> flags;

  template <typename Reader> void readGradient(Reader &reader) {
    reader("colors", colors);
    reader("positions", positions);
    reader("mode", mode);
    reader("flags", flags);
    readTransform(reader);
  }

  const char *validationError(const ValueBlock *values) const {
    const auto &offsets = positions.get(values);
    if (offsets && offsets->size() != colors.get(values).size()) {
      return "Positions array must have the same size as colors array";
    }
    return nullptr;
  }

  /**
   * Builds the gradient the props describe and hands it, with the local
   * matrix, to `make`, which returns the shader of a gradient geometry.
   */
  template <typename Make>
  sk_sp<SkShader> makeGradient(const ValueBlock *values, Make &&make) const {
    const auto &stops = colors.get(values);
    const auto &offsets = positions.get(values);
    if (auto error = validationError(values)) {
      throw std::invalid_argument(error);
    }

    SkMatrix m3 = localMatrix(values);

    // Convert SkColor to SkColor4f
    std::vector<SkColor4f> colors4f;
    colors4f.reserve(stops.size());
    for (const auto &c : stops) {
      colors4f.push_back(SkColor4f::FromColor(c));
    }

    auto tileMode = mode.get(values).value_or(SkTileMode::kClamp);
    SkGradient::Colors gradColors(
        SkSpan(colors4f),
        offsets ? SkSpan<const float>(offsets->data(), offsets->size())
                : SkSpan<const float>(),
        tileMode);
    SkGradient grad(gradColors, SkGradient::Interpolation::FromFlags(
                                    flags.get(values).value_or(0)));
    return make(grad, m3);
  }
};

struct LinearGradientProps : GradientProps {
  Prop<SkPoint> start;
  Prop<SkPoint> end;

  template <typename Reader> void read(Reader &reader) {
    reader("start", start);
    reader("end", end);
    readGradient(reader);
  }
};

class LinearGradientCmd : public Command {
public:
  LinearGradientProps props;

  template <typename Reader>
  explicit LinearGradientCmd(Reader &reader)
      : Command(CommandType::PushShader) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    ctx->shaders.push_back(derive<sk_sp<SkShader>>(ctx, [&]() {
      return props.makeGradient(values, [&](const SkGradient &grad,
                                            const SkMatrix &m3) {
        const SkPoint pts[2] = {props.start.get(values), props.end.get(values)};
        return SkShaders::LinearGradient(pts, grad, &m3);
      });
    }));
  }
};

struct RadialGradientProps : GradientProps {
  Prop<SkPoint> center;
  Prop<float> radius;

  template <typename Reader> void read(Reader &reader) {
    reader("c", center);
    reader("r", radius);
    readGradient(reader);
  }
};

class RadialGradientCmd : public Command {
public:
  RadialGradientProps props;

  template <typename Reader>
  explicit RadialGradientCmd(Reader &reader)
      : Command(CommandType::PushShader) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    ctx->shaders.push_back(derive<sk_sp<SkShader>>(ctx, [&]() {
      return props.makeGradient(values, [&](const SkGradient &grad,
                                            const SkMatrix &m3) {
        return SkShaders::RadialGradient(props.center.get(values),
                                         props.radius.get(values), grad, &m3);
      });
    }));
  }
};

struct SweepGradientProps : GradientProps {
  Prop<SkPoint> center;
  Prop<std::optional<float>> start;
  Prop<std::optional<float>> end;

  template <typename Reader> void read(Reader &reader) {
    reader("c", center);
    reader("start", start);
    reader("end", end);
    readGradient(reader);
  }
};

class SweepGradientCmd : public Command {
public:
  SweepGradientProps props;

  template <typename Reader>
  explicit SweepGradientCmd(Reader &reader) : Command(CommandType::PushShader) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    ctx->shaders.push_back(derive<sk_sp<SkShader>>(ctx, [&]() {
      return props.makeGradient(
          values, [&](const SkGradient &grad, const SkMatrix &m3) {
            return SkShaders::SweepGradient(
                props.center.get(values), props.start.get(values).value_or(0),
                props.end.get(values).value_or(360), grad, &m3);
          });
    }));
  }
};

struct TwoPointConicalGradientProps : GradientProps {
  Prop<SkPoint> start;
  Prop<float> startRadius;
  Prop<SkPoint> end;
  Prop<float> endRadius;

  template <typename Reader> void read(Reader &reader) {
    reader("start", start);
    reader("startR", startRadius);
    reader("end", end);
    reader("endR", endRadius);
    readGradient(reader);
  }
};

class TwoPointConicalGradientCmd : public Command {
public:
  TwoPointConicalGradientProps props;

  template <typename Reader>
  explicit TwoPointConicalGradientCmd(Reader &reader)
      : Command(CommandType::PushShader) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    ctx->shaders.push_back(derive<sk_sp<SkShader>>(ctx, [&]() {
      return props.makeGradient(
          values, [&](const SkGradient &grad, const SkMatrix &m3) {
            return SkShaders::TwoPointConicalGradient(
                props.start.get(values), props.startRadius.get(values),
                props.end.get(values), props.endRadius.get(values), grad, &m3);
          });
    }));
  }
};

struct BlendShaderProps {
  Prop<SkBlendMode> mode;

  template <typename Reader> void read(Reader &reader) { reader("mode", mode); }
};

class BlendShaderCmd : public Command {
private:
  BlendShaderProps props;

public:
  template <typename Reader>
  explicit BlendShaderCmd(Reader &reader) : Command(CommandType::PushShader) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto mode = props.mode.get(ctx->values);
    // Get all existing shaders from the context
    std::vector<sk_sp<SkShader>> shaders = ctx->popAllShaders();

    // We need at least 2 shaders to blend
    if (shaders.size() >= 2) {
      ctx->shaders.push_back(derive<sk_sp<SkShader>, sk_sp<SkShader>>(
          ctx, SkSpan<const sk_sp<SkShader>>(shaders), [&]() {
            // Start from the last shader and blend backwards
            sk_sp<SkShader> blendedShader = shaders.back();

            // Iterate from second-to-last to first shader
            for (int i = shaders.size() - 2; i >= 0; i--) {
              blendedShader = SkShaders::Blend(mode, shaders[i], blendedShader);
            }
            return blendedShader;
          }));
    } else if (shaders.size() == 1) {
      // If only one shader, just push it back
      ctx->shaders.push_back(shaders[0]);
    }
  }
};

} // namespace RNSkia
