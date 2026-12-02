#pragma once

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <include/core/SkColorFilter.h>
#include <include/effects/SkLumaColorFilter.h>

#include "Command.h"
#include "DrawingCtx.h"

namespace RNSkia {

struct MatrixColorFilterProps {
  Prop<std::vector<float>> matrix;

  template <typename Reader> void read(Reader &reader) {
    reader("matrix", matrix);
  }
};

class MatrixColorFilterCmd : public Command {
private:
  MatrixColorFilterProps props;

public:
  template <typename Reader>
  explicit MatrixColorFilterCmd(Reader &reader)
      : Command(CommandType::PushColorFilter) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto &matrix = props.matrix.get(ctx->values);
    if (matrix.size() == 20) {
      ctx->colorFilters.push_back(derive<sk_sp<SkColorFilter>>(
          ctx, [&]() { return SkColorFilters::Matrix(matrix.data()); }));
    }
  }
};

struct BlendColorFilterProps {
  Prop<SkBlendMode> mode;
  Prop<SkColor> color;

  template <typename Reader> void read(Reader &reader) {
    reader("mode", mode);
    reader("color", color);
  }
};

class BlendColorFilterCmd : public Command {
private:
  BlendColorFilterProps props;

public:
  template <typename Reader>
  explicit BlendColorFilterCmd(Reader &reader)
      : Command(CommandType::PushColorFilter) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    ctx->colorFilters.push_back(derive<sk_sp<SkColorFilter>>(ctx, [&]() {
      return SkColorFilters::Blend(props.color.get(ctx->values),
                                   props.mode.get(ctx->values));
    }));
  }
};

class LinearToSRGBGammaColorFilterCmd : public Command {
public:
  LinearToSRGBGammaColorFilterCmd() : Command(CommandType::PushColorFilter) {}

  void play(DrawingCtx *ctx) const override {
    auto cf = SkColorFilters::LinearToSRGBGamma();
    ctx->colorFilters.push_back(cf);
  }
};

class SRGBToLinearGammaColorFilterCmd : public Command {
public:
  SRGBToLinearGammaColorFilterCmd() : Command(CommandType::PushColorFilter) {}

  void play(DrawingCtx *ctx) const override {
    auto cf = SkColorFilters::SRGBToLinearGamma();
    ctx->colorFilters.push_back(cf);
  }
};

class LumaColorFilterCmd : public Command {
public:
  LumaColorFilterCmd() : Command(CommandType::PushColorFilter) {}

  void play(DrawingCtx *ctx) const override {
    auto cf = SkLumaColorFilter::Make();
    ctx->colorFilters.push_back(cf);
  }
};

struct LerpColorFilterProps {
  Prop<float> t;

  template <typename Reader> void read(Reader &reader) { reader("t", t); }
};

class LerpColorFilterCmd : public Command {
private:
  LerpColorFilterProps props;

public:
  template <typename Reader>
  explicit LerpColorFilterCmd(Reader &reader)
      : Command(CommandType::PushColorFilter) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    if (ctx->colorFilters.size() >= 2) {
      auto &filters = ctx->colorFilters;
      const sk_sp<SkColorFilter> inputs[2] = {filters[filters.size() - 2],
                                              filters[filters.size() - 1]};
      filters.resize(filters.size() - 2);
      filters.push_back(derive<sk_sp<SkColorFilter>, sk_sp<SkColorFilter>>(
          ctx, SkSpan<const sk_sp<SkColorFilter>>(inputs), [&]() {
            return SkColorFilters::Lerp(props.t.get(ctx->values), inputs[0],
                                        inputs[1]);
          }));
    } else {
      // Handle error - not enough filters
      // Could throw an exception or handle gracefully
    }
  }
};

} // namespace RNSkia
