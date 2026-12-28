#pragma once

#include <optional>
#include <string>
#include <variant>

#include "include/core/SkBlurTypes.h"

#include "Command.h"
#include "DrawingCtx.h"
#include "PropTypes.h"

namespace RNSkia {

struct BlurMaskFilterCmdProps {
  Prop<float> blur;
  Prop<SkBlurStyle> style;
  Prop<bool> respectCTM;

  template <typename Reader> void read(Reader &reader) {
    reader("blur", blur);
    reader("style", style);
    reader("respectCTM", respectCTM);
  }
};

class BlurMaskFilterCmd : public Command {
private:
  BlurMaskFilterCmdProps props;

public:
  template <typename Reader>
  explicit BlurMaskFilterCmd(Reader &reader)
      : Command(CommandType::PushBlurMaskFilter) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    ctx->getPaint().setMaskFilter(derive<sk_sp<SkMaskFilter>>(ctx, [&]() {
      return SkMaskFilter::MakeBlur(props.style.get(values),
                                    props.blur.get(values),
                                    props.respectCTM.get(values));
    }));
  }
};

struct BlurImageFilterProps {
  Prop<Radius> blur;
  Prop<SkTileMode> mode;

  template <typename Reader> void read(Reader &reader) {
    reader("blur", blur);
    reader("mode", mode);
  }
};

class BlurImageFilterCmd : public Command {
private:
  BlurImageFilterProps props;

public:
  template <typename Reader>
  explicit BlurImageFilterCmd(Reader &reader)
      : Command(CommandType::PushImageFilter) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    ctx->imageFilters.push_back(derive<sk_sp<SkImageFilter>>(ctx, [&]() {
      const auto blur = props.blur.get(ctx->values);
      return SkImageFilters::Blur(blur.rX, blur.rY, props.mode.get(ctx->values),
                                  nullptr);
    }));
  }
};

struct OffsetImageFilterProps {
  Prop<float> x;
  Prop<float> y;

  template <typename Reader> void read(Reader &reader) {
    reader("x", x);
    reader("y", y);
  }
};

class OffsetImageFilterCmd : public Command {
private:
  OffsetImageFilterProps props;

public:
  template <typename Reader>
  explicit OffsetImageFilterCmd(Reader &reader)
      : Command(CommandType::PushImageFilter) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    ctx->imageFilters.push_back(derive<sk_sp<SkImageFilter>>(ctx, [&]() {
      return SkImageFilters::Offset(props.x.get(ctx->values),
                                    props.y.get(ctx->values), nullptr);
    }));
  }
};

struct DisplacementMapImageFilterProps {
  Prop<SkColorChannel> channelX;
  Prop<SkColorChannel> channelY;
  Prop<float> scale;

  template <typename Reader> void read(Reader &reader) {
    reader("channelX", channelX);
    reader("channelY", channelY);
    reader("scale", scale);
  }
};

class DisplacementMapImageFilterCmd : public Command {
private:
  DisplacementMapImageFilterProps props;

public:
  template <typename Reader>
  explicit DisplacementMapImageFilterCmd(Reader &reader)
      : Command(CommandType::PushImageFilter) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    // The displacement is the shader child: without one, there is no filter
    // to make.
    if (ctx->shaders.empty()) {
      return;
    }
    const auto *values = ctx->values;
    const sk_sp<SkShader> shader[1] = {ctx->shaders.back()};
    ctx->shaders.pop_back();
    ctx->imageFilters.push_back(derive<sk_sp<SkImageFilter>, sk_sp<SkShader>>(
        ctx, SkSpan<const sk_sp<SkShader>>(shader), [&]() {
          auto map = SkImageFilters::Shader(shader[0], nullptr);
          return SkImageFilters::DisplacementMap(
              props.channelX.get(values), props.channelY.get(values),
              props.scale.get(values), map, nullptr);
        }));
  }
};

struct DropShadowImageFilterProps {
  Prop<float> dx;
  Prop<float> dy;
  Prop<float> blur;
  Prop<SkColor> color;
  Prop<std::optional<bool>> inner;
  Prop<std::optional<bool>> shadowOnly;

  template <typename Reader> void read(Reader &reader) {
    reader("dx", dx);
    reader("dy", dy);
    reader("blur", blur);
    reader("color", color);
    reader("inner", inner);
    reader("shadowOnly", shadowOnly);
  }
};

class DropShadowImageFilterCmd : public Command {
private:
  DropShadowImageFilterProps props;

  static sk_sp<SkImageFilter> MakeInnerShadow(bool shadowOnly, float dx,
                                              float dy, float sigmaX,
                                              float sigmaY, SkColor color,
                                              sk_sp<SkImageFilter> input) {
    auto sourceGraphic = SkImageFilters::ColorFilter(
        SkColorFilters::Blend(SK_ColorBLACK, SkBlendMode::kDst), nullptr);

    auto sourceAlpha = SkImageFilters::ColorFilter(
        SkColorFilters::Blend(SK_ColorBLACK, SkBlendMode::kSrcIn), nullptr);

    // The shadow is generated outside the shape and then clipped back into it,
    // so "outside" has to be the complement of the shape's silhouette. Taking
    // SrcOut against the source graphic itself makes it the complement of the
    // source's *alpha*: inside a translucent shape 1 - alpha is non-zero, so
    // the shadow is generated across the whole interior and tints it, no matter
    // how small the blur and the offset are (issue #2990). Saturating alpha
    // first keeps the shadow tied to the shape's outline instead of to its
    // opacity. 255 is the saturation point of an 8-bit alpha channel, so one
    // unit of coverage is enough to reach 1.
    static constexpr float kAlphaSaturate[20] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 255, 0};
    auto coverage = SkImageFilters::ColorFilter(
        SkColorFilters::Matrix(kAlphaSaturate), nullptr);

    auto f1 = SkImageFilters::ColorFilter(
        SkColorFilters::Blend(color, SkBlendMode::kSrcOut), coverage);

    auto f2 = SkImageFilters::Offset(dx, dy, f1);
    auto f3 = SkImageFilters::Blur(sigmaX, sigmaY, SkTileMode::kDecal, f2);
    auto f4 = SkImageFilters::Blend(SkBlendMode::kSrcIn, sourceAlpha, f3);

    if (shadowOnly) {
      return f4;
    }

    return SkImageFilters::Compose(
        input, SkImageFilters::Blend(SkBlendMode::kSrcOver, sourceGraphic, f4));
  }

public:
  template <typename Reader>
  explicit DropShadowImageFilterCmd(Reader &reader)
      : Command(CommandType::PushImageFilter) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    ctx->imageFilters.push_back(derive<sk_sp<SkImageFilter>>(ctx, [&]() {
      auto shadowOnly = props.shadowOnly.get(values).value_or(false);
      auto inner = props.inner.get(values).value_or(false);
      const auto dx = props.dx.get(values);
      const auto dy = props.dy.get(values);
      const auto blur = props.blur.get(values);
      const auto color = props.color.get(values);
      if (inner) {
        return MakeInnerShadow(shadowOnly, dx, dy, blur, blur, color, nullptr);
      }
      if (shadowOnly) {
        return SkImageFilters::DropShadowOnly(dx, dy, blur, blur, color,
                                              nullptr);
      }
      return SkImageFilters::DropShadow(dx, dy, blur, blur, color, nullptr);
    }));
  }
};

struct MorphologyImageFilterProps {
  Prop<std::string> op; // "erode" or "dilate"
  Prop<Radius> radius;

  template <typename Reader> void read(Reader &reader) {
    reader("operator", op);
    reader("radius", radius);
  }
};

class MorphologyImageFilterCmd : public Command {
private:
  MorphologyImageFilterProps props;

public:
  template <typename Reader>
  explicit MorphologyImageFilterCmd(Reader &reader)
      : Command(CommandType::PushImageFilter) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    ctx->imageFilters.push_back(derive<sk_sp<SkImageFilter>>(ctx, [&]() {
      const auto radius = props.radius.get(ctx->values);
      if (props.op.get(ctx->values) == "erode") {
        return SkImageFilters::Erode(radius.rX, radius.rY, nullptr);
      }
      return SkImageFilters::Dilate(radius.rX, radius.rY, nullptr);
    }));
  }
};

struct BlendImageFilterProps {
  Prop<SkBlendMode> mode;

  template <typename Reader> void read(Reader &reader) { reader("mode", mode); }
};

class BlendImageFilterCmd : public Command {
private:
  BlendImageFilterProps props;

public:
  template <typename Reader>
  explicit BlendImageFilterCmd(Reader &reader)
      : Command(CommandType::PushImageFilter) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto mode = props.mode.get(ctx->values);
    // Get all filters
    auto filters = std::move(ctx->imageFilters);
    ctx->imageFilters.clear();

    // Create composer function
    auto composer = [mode](sk_sp<SkImageFilter> outer,
                           sk_sp<SkImageFilter> inner) {
      return SkImageFilters::Blend(mode, outer, inner);
    };

    // Compose filters
    auto composedFilter = derive<sk_sp<SkImageFilter>, sk_sp<SkImageFilter>>(
        ctx, SkSpan<const sk_sp<SkImageFilter>>(filters),
        [&]() { return composeEffects<SkImageFilter>(filters, composer); });

    if (composedFilter) {
      ctx->imageFilters.push_back(composedFilter);
    }
  }
};

struct RuntimeShaderImageFilterProps {
  Prop<sk_sp<SkRuntimeEffect>> source;
  Prop<std::optional<Uniforms>> uniforms;

  template <typename Reader> void read(Reader &reader) {
    reader("source", source);
    reader("uniforms", uniforms);
  }

  const char *validationError(const ValueBlock *values) const {
    const auto &inputs = uniforms.get(values);
    return inputs ? uniformError(source.get(values), *inputs) : nullptr;
  }
};

class RuntimeShaderImageFilterCmd : public Command {
public:
  RuntimeShaderImageFilterProps props;

  template <typename Reader>
  explicit RuntimeShaderImageFilterCmd(Reader &reader)
      : Command(CommandType::PushImageFilter) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    const auto &source = props.source.get(values);
    if (source) {
      // Get the input filter (if any)
      sk_sp<SkImageFilter> input[1];
      if (!ctx->imageFilters.empty()) {
        input[0] = ctx->imageFilters.back();
        ctx->imageFilters.pop_back();
      }

      // Create and push the runtime shader image filter
      ctx->imageFilters.push_back(
          derive<sk_sp<SkImageFilter>, sk_sp<SkImageFilter>>(
              ctx, SkSpan<const sk_sp<SkImageFilter>>(input), [&]() {
                // Create the runtime shader builder
                SkRuntimeShaderBuilder builder(source);

                // Process uniforms if present
                const auto &uniforms = props.uniforms.get(values);
                if (uniforms.has_value()) {
                  processUniforms(builder, source, uniforms.value());
                }
                return SkImageFilters::RuntimeShader(builder, "", input[0]);
              }));
    }
  }
};

struct ImageFilterCmdProps {
  Prop<sk_sp<SkImageFilter>> filter;

  template <typename Reader> void read(Reader &reader) {
    reader("filter", filter);
  }
};

class ImageFilterCmd : public Command {
private:
  ImageFilterCmdProps props;

public:
  template <typename Reader>
  explicit ImageFilterCmd(Reader &reader)
      : Command(CommandType::PushImageFilter) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    ctx->imageFilters.push_back(props.filter.get(ctx->values));
  }
};

} // namespace RNSkia
