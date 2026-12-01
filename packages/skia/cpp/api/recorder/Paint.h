#pragma once

#include <optional>
#include <string>
#include <variant>

#include "include/core/SkM44.h"
#include "include/core/SkMatrix.h"
#include "include/utils/SkParsePath.h"

#include "../CustomBlendModes.h"
#include "Command.h"
#include "DrawingCtx.h"
#include "PropTypes.h"

namespace RNSkia {

struct TransformProps {
  Prop<std::optional<SkM44>> transform;
  Prop<std::optional<SkPoint>> origin;
  Prop<std::optional<SkMatrix>> matrix;

  template <typename Reader> void readTransform(Reader &reader) {
    reader("transform", transform);
    reader("origin", origin);
    reader("matrix", matrix);
  }

  /** The matrix of the transform (or of `matrix`) around the origin. */
  SkMatrix localMatrix(const ValueBlock *values) const {
    const auto pivot = origin.get(values);
    SkMatrix m3;
    if (const auto m = matrix.get(values)) {
      m3 = *m;
      if (pivot.has_value()) {
        m3.postTranslate(pivot->x(), pivot->y());
        m3.preTranslate(-pivot->x(), -pivot->y());
      }
    } else if (const auto t = transform.get(values)) {
      auto m4 = *t;
      if (pivot.has_value()) {
        m4.postTranslate(pivot->x(), pivot->y());
        m4.preTranslate(-pivot->x(), -pivot->y());
      }
      m3 = m4.asM33();
    }
    return m3;
  }
};

struct CTMCmdProps : TransformProps {
  Prop<std::optional<ClipDef>> clip;
  Prop<std::optional<bool>> invertClip;
  Prop<std::optional<Layer>> layer;

  template <typename Reader> void read(Reader &reader) {
    readTransform(reader);
    reader("clip", clip);
    reader("invertClip", invertClip);
    reader("layer", layer);
  }
};

class SaveCTMCmd : public Command {
private:
  CTMCmdProps props;

public:
  template <typename Reader>
  explicit SaveCTMCmd(Reader &reader) : Command(CommandType::SaveCTM) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    const auto &clip = props.clip.get(values);
    const auto invertClip = props.invertClip.get(values);
    const auto &layer = props.layer.get(values);
    auto hasTransform = props.matrix.get(values).has_value() ||
                        props.transform.get(values).has_value();
    auto hasClip = clip.has_value();
    auto op = invertClip.has_value() && invertClip.value()
                  ? SkClipOp::kDifference
                  : SkClipOp::kIntersect;
    auto shouldSave = hasTransform || hasClip || layer.has_value();
    if (shouldSave) {
      if (layer.has_value()) {
        if (std::holds_alternative<bool>(layer.value())) {
          ctx->canvas->saveLayer(nullptr, nullptr);
        } else {
          const auto &paint = std::get<SkPaint>(layer.value());
          ctx->canvas->saveLayer(nullptr, &paint);
        }
      } else {
        ctx->canvas->save();
      }
      ctx->canvas->concat(props.localMatrix(values));
    }
    if (clip.has_value()) {
      // Anti-aliased like the JS recorder (CTM.ts), so clips look the same on
      // every platform.
      const auto &c = clip.value();
      if (std::holds_alternative<SkPath>(c)) {
        const auto &path = std::get<SkPath>(c);
        ctx->canvas->clipPath(path, op, true);
      } else if (std::holds_alternative<std::string>(c)) {
        const auto &pathString = std::get<std::string>(c);
        SkPath result;
        if (SkParsePath::FromSVGString(pathString.c_str(), &result)) {
          ctx->canvas->clipPath(result, op, true);
        } else {
          throw std::runtime_error("Could not parse path from string.");
        }
      } else if (std::holds_alternative<SkRect>(c)) {
        const auto &rect = std::get<SkRect>(c);
        ctx->canvas->clipRect(rect, op, true);
      } else if (std::holds_alternative<SkRRect>(c)) {
        const auto &rrect = std::get<SkRRect>(c);
        ctx->canvas->clipRRect(rrect, op, true);
      }
    }
  }
};

struct PaintCmdProps {
  Prop<std::optional<SkColor>> color;
  Prop<std::optional<BlendModeValue>> blendMode;
  Prop<std::optional<SkPaint::Style>> style;
  Prop<std::optional<SkPaint::Join>> strokeJoin;
  Prop<std::optional<SkPaint::Cap>> strokeCap;
  Prop<std::optional<float>> strokeMiter;
  Prop<std::optional<float>> strokeWidth;
  Prop<std::optional<float>> opacity;
  Prop<std::optional<bool>> antiAlias;
  Prop<std::optional<bool>> dither;
  Prop<std::optional<SkPaint>> paint;

  template <typename Reader> void read(Reader &reader) {
    reader("color", color);
    reader("blendMode", blendMode);
    reader("style", style);
    reader("strokeJoin", strokeJoin);
    reader("strokeCap", strokeCap);
    reader("strokeMiter", strokeMiter);
    reader("strokeWidth", strokeWidth);
    reader("opacity", opacity);
    reader("antiAlias", antiAlias);
    reader("dither", dither);
    reader("paint", paint);
  }
};

class SavePaintCmd : public Command {
private:
  PaintCmdProps props;
  bool standalone;

public:
  template <typename Reader>
  SavePaintCmd(Reader &reader, bool lStandalone)
      : Command(CommandType::SavePaint), standalone(lStandalone) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    const auto &paintRef = props.paint.get(values);
    if (paintRef.has_value()) {
      ctx->pushPaint(paintRef.value());
      return;
    }
    ctx->savePaint();
    if (standalone) {
      // Reset the paint that savePaint() just pushed instead of pushing a
      // second one: the matching RestorePaintDeclaration pops a single frame,
      // so an extra push would leave the enclosing group's opacity on the
      // stack and leak it onto every sibling drawn afterwards. The fresh
      // paint is anti-aliased to match the TS player, which resets with
      // Skia.Paint().
      SkPaint freshPaint;
      freshPaint.setAntiAlias(true);
      ctx->getPaint() = freshPaint;
    }
    auto &paint = ctx->getPaint();
    if (const auto opacity = props.opacity.get(values)) {
      if (standalone) {
        paint.setAlphaf(paint.getAlphaf() * opacity.value());
      } else {
        ctx->setOpacity(ctx->getOpacity() * opacity.value());
      }
    }
    if (const auto color = props.color.get(values)) {
      paint.setShader(nullptr);
      paint.setColor(color.value());
    }
    if (const auto blendMode = props.blendMode.get(values)) {
      applyBlendMode(paint, blendMode.value().value);
    }
    if (const auto style = props.style.get(values)) {
      paint.setStyle(style.value());
    }
    if (const auto strokeJoin = props.strokeJoin.get(values)) {
      paint.setStrokeJoin(strokeJoin.value());
    }
    if (const auto strokeCap = props.strokeCap.get(values)) {
      paint.setStrokeCap(strokeCap.value());
    }
    if (const auto strokeMiter = props.strokeMiter.get(values)) {
      paint.setStrokeMiter(strokeMiter.value());
    }
    if (const auto strokeWidth = props.strokeWidth.get(values)) {
      paint.setStrokeWidth(strokeWidth.value());
    }
    if (const auto antiAlias = props.antiAlias.get(values)) {
      paint.setAntiAlias(antiAlias.value());
    }
    if (const auto dither = props.dither.get(values)) {
      paint.setDither(dither.value());
    }
  }
};

} // namespace RNSkia
