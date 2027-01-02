#pragma once

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Command.h"
#include "DrawingCtx.h"
#include "ImageFit.h"
#include "PropTypes.h"

#include "rnskia/RNSkAtlas.h"

#include "include/core/SkBlurTypes.h"
#include "include/core/SkContourMeasure.h"
#include "include/core/SkFont.h"
#include "include/core/SkImage.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkPathUtils.h"
#include "include/core/SkPicture.h"
#include "include/core/SkRSXform.h"
#include "include/core/SkStrokeRec.h"
#include "include/core/SkTextBlob.h"
#include "include/core/SkVertices.h"
#include "include/effects/SkTrimPathEffect.h"
#include "modules/skottie/include/Skottie.h"
#include "modules/skparagraph/include/Paragraph.h"
#include "modules/svg/include/SkSVGDOM.h"

namespace RNSkia {

struct CircleCmdProps {
  Prop<std::optional<float>> cx;
  Prop<std::optional<float>> cy;
  Prop<std::optional<SkPoint>> c;
  Prop<float> r;

  template <typename Reader> void read(Reader &reader) {
    reader("cx", cx);
    reader("cy", cy);
    reader("c", c);
    reader("r", r);
  }
};

class CircleCmd : public Command {
public:
  CircleCmdProps props;

  template <typename Reader>
  explicit CircleCmd(Reader &reader) : Command(CommandType::DrawCircle) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    const auto &paint = ctx->getPaint();
    const auto r = props.r.get(values);
    if (const auto c = props.c.get(values)) {
      ctx->canvas->drawCircle(c.value(), r, paint);
    } else {
      auto cx = props.cx.get(values).value_or(0);
      auto cy = props.cy.get(values).value_or(0);
      ctx->canvas->drawCircle(cx, cy, r, paint);
    }
  }
};

struct RectCmdProps {
  Prop<float> x;
  Prop<float> y;
  Prop<std::optional<float>> width;
  Prop<std::optional<float>> height;
  Prop<std::optional<SkRect>> rect;

  template <typename Reader> void read(Reader &reader) {
    reader("x", x);
    reader("y", y);
    reader("width", width);
    reader("height", height);
    reader("rect", rect);
  }

  const char *validationError(const ValueBlock *values) const {
    if (!rect.get(values).has_value() &&
        (!width.get(values).has_value() || !height.get(values).has_value())) {
      return "Invalid properties received for Rect";
    }
    return nullptr;
  }
};

class RectCmd : public Command {
public:
  RectCmdProps props;

  template <typename Reader>
  explicit RectCmd(Reader &reader) : Command(CommandType::DrawRect) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    if (auto error = props.validationError(values)) {
      throw std::runtime_error(error);
    }
    if (const auto rect = props.rect.get(values)) {
      ctx->canvas->drawRect(rect.value(), ctx->getPaint());
    } else {
      const auto width = props.width.get(values);
      const auto height = props.height.get(values);
      auto rct = SkRect::MakeXYWH(props.x.get(values), props.y.get(values),
                                  width.value(), height.value());
      ctx->canvas->drawRect(rct, ctx->getPaint());
    }
  }
};

struct PathCmdProps {
  Prop<SkPath> path;
  Prop<float> start;
  Prop<float> end;
  Prop<std::optional<StrokeOpts>> stroke;
  Prop<std::optional<SkPathFillType>> fillType;

  template <typename Reader> void read(Reader &reader) {
    reader("path", path);
    reader("start", start);
    reader("end", end);
    reader("stroke", stroke);
    reader("fillType", fillType);
  }
};

class PathCmd : public Command {
public:
  PathCmdProps props;

  template <typename Reader>
  explicit PathCmd(Reader &reader) : Command(CommandType::DrawPath) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    const auto &path = props.path.get(values);
    const auto strokeOpts = props.stroke.get(values);
    const auto fillType = props.fillType.get(values);
    // Saturate start and end values (clamp between 0 and 1)
    float start = std::clamp(props.start.get(values), 0.0f, 1.0f);
    float end = std::clamp(props.end.get(values), 0.0f, 1.0f);

    // Check conditions that require path mutation
    bool hasStartOffset = start != 0.0f;
    bool hasEndOffset = end != 1.0f;
    bool hasStrokeOptions = strokeOpts.has_value();
    bool hasFillType = fillType.has_value();
    bool willMutatePath =
        hasStartOffset || hasEndOffset || hasStrokeOptions || hasFillType;

    if (!willMutatePath) {
      // Draw the recorded path directly
      ctx->canvas->drawPath(path, ctx->getPaint());
      return;
    }

    // Create a filtered path for modifications
    SkPath filteredPath(path);

    // Handle path trimming
    if (hasStartOffset || hasEndOffset) {
      auto pe =
          SkTrimPathEffect::Make(start, end, SkTrimPathEffect::Mode::kNormal);
      if (pe != nullptr) {
        SkStrokeRec rec(SkStrokeRec::InitStyle::kHairline_InitStyle);
        SkPathBuilder filteredBuilder;
        if (!pe->filterPath(&filteredBuilder, filteredPath, &rec)) {
          throw std::runtime_error(
              "Failed trimming path with parameters start: " +
              std::to_string(start) + ", end: " + std::to_string(end));
        }
        filteredPath = filteredBuilder.detach();
      } else {
        throw std::runtime_error(
            "Failed trimming path with parameters start: " +
            std::to_string(start) + ", end: " + std::to_string(end));
      }
    }

    // Set fill type
    if (hasFillType) {
      filteredPath.setFillType(fillType.value());
    }

    // Handle stroke options
    if (hasStrokeOptions) {
      const auto &stroke = strokeOpts.value();
      SkPaint strokePaint;
      // A default SkPaint is fill-style, and FillPathWithPaint only
      // outlines a paint that strokes.
      strokePaint.setStyle(SkPaint::kStroke_Style);

      if (stroke.cap.has_value()) {
        strokePaint.setStrokeCap(stroke.cap.value());
      }

      if (stroke.join.has_value()) {
        strokePaint.setStrokeJoin(stroke.join.value());
      }

      if (stroke.width.has_value()) {
        strokePaint.setStrokeWidth(stroke.width.value());
      }

      if (stroke.miter_limit.has_value()) {
        strokePaint.setStrokeMiter(stroke.miter_limit.value());
      }

      float precision = stroke.precision.value_or(1.0f);

      SkPathBuilder resultBuilder;
      auto ctm = SkMatrix::Scale(precision, precision);
      if (skpathutils::FillPathWithPaint(filteredPath, strokePaint,
                                         &resultBuilder, nullptr, ctm)) {
        filteredPath = resultBuilder.detach();
      }
      // Otherwise keep the unstroked path, like the JS player does when
      // Path.Stroke returns null (e.g. a hairline width of 0).
    }

    // Draw the final path
    ctx->canvas->drawPath(filteredPath, ctx->getPaint());
  }
};

struct LineCmdProps {
  Prop<SkPoint> p1;
  Prop<SkPoint> p2;

  template <typename Reader> void read(Reader &reader) {
    reader("p1", p1);
    reader("p2", p2);
  }
};

class LineCmd : public Command {
public:
  LineCmdProps props;

  template <typename Reader>
  explicit LineCmd(Reader &reader) : Command(CommandType::DrawLine) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto p1 = props.p1.get(ctx->values);
    const auto p2 = props.p2.get(ctx->values);
    ctx->canvas->drawLine(p1.x(), p1.y(), p2.x(), p2.y(), ctx->getPaint());
  }
};

struct TextPathProps {
  Prop<std::optional<SkFont>> font;
  Prop<std::string> text;
  Prop<SkPath> path;
  Prop<float> initialOffset;

  template <typename Reader> void read(Reader &reader) {
    reader("font", font);
    reader("text", text);
    reader("path", path);
    reader("initialOffset", initialOffset);
  }
};

class TextPathCmd : public Command {
public:
  TextPathProps props;

  template <typename Reader>
  explicit TextPathCmd(Reader &reader) : Command(CommandType::DrawTextPath) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    const auto &font = props.font.get(values);
    const auto &text = props.text.get(values);
    const auto &path = props.path.get(values);
    const auto initialOffset = props.initialOffset.get(values);
    if (font.has_value()) {
      // Get glyphs
      auto numGlyphIds =
          font->countText(text.c_str(), text.length(), SkTextEncoding::kUTF8);

      std::vector<SkGlyphID> glyphIds;
      glyphIds.resize(numGlyphIds);
      auto ids = font->textToGlyphs(
          text.c_str(), text.length(), SkTextEncoding::kUTF8,
          SkSpan(static_cast<SkGlyphID *>(glyphIds.data()), numGlyphIds));

      // Get glyph widths
      int glyphsSize = static_cast<int>(ids);

      // Validate glyph count
      if (glyphsSize > numGlyphIds) {
        throw std::runtime_error(
            "Glyph count mismatch: got " + std::to_string(glyphsSize) +
            " glyphs but expected " + std::to_string(numGlyphIds));
      }

      std::vector<SkScalar> widthPtrs;
      widthPtrs.resize(glyphsSize);
      font->getWidthsBounds(
          SkSpan(glyphIds.data(), glyphsSize),
          SkSpan(static_cast<SkScalar *>(widthPtrs.data()), widthPtrs.size()),
          {},
          nullptr); // TODO: Should we use paint somehow here?

      std::vector<SkRSXform> rsx;
      SkContourMeasureIter meas(path, false, 1);

      auto cont = meas.next();
      auto dist = initialOffset;

      for (int i = 0; i < glyphsSize && cont != nullptr; ++i) {
        auto width = widthPtrs[i];
        dist += width / 2;
        if (dist > cont->length()) {
          // jump to next contour
          cont = meas.next();
          if (cont == nullptr) {
            // We have come to the end of the path - terminate the string
            // right here.
            break;
          }
          dist = width / 2;
        }
        // Gives us the (x, y) coordinates as well as the cos/sin of the
        // tangent line at that position.
        SkPoint pos;
        SkVector tan;
        if (!cont->getPosTan(dist, &pos, &tan)) {
          throw std::runtime_error(
              "Could not calculate distance when resolving text path");
        }
        auto px = pos.x();
        auto py = pos.y();
        auto tx = tan.x();
        auto ty = tan.y();

        auto adjustedX = px - (width / 2) * tx;
        auto adjustedY = py - (width / 2) * ty;

        rsx.push_back(SkRSXform::Make(tx, ty, adjustedX, adjustedY));
        dist += width / 2;
      }
      // The glyphs that fit on the path, one transform each: by glyph id, as
      // the text up to the last of them would take a byte count that UTF-8
      // does not give.
      auto x = SkSpan(rsx.data(), rsx.size());
      auto blob = SkTextBlob::MakeFromRSXform(glyphIds.data(),
                                              rsx.size() * sizeof(SkGlyphID), x,
                                              *font, SkTextEncoding::kGlyphID);
      ctx->canvas->drawTextBlob(blob, 0, 0, ctx->getPaint());
    }
  }
};

struct TextCmdProps {
  Prop<std::optional<SkFont>> font;
  Prop<std::string> text;
  Prop<float> x;
  Prop<float> y;

  template <typename Reader> void read(Reader &reader) {
    reader("font", font);
    reader("text", text);
    reader("x", x);
    reader("y", y);
  }
};

class TextCmd : public Command {
public:
  TextCmdProps props;

  template <typename Reader>
  explicit TextCmd(Reader &reader) : Command(CommandType::DrawText) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    const auto &font = props.font.get(values);
    const auto &text = props.text.get(values);
    if (!font.has_value()) {
      return;
    }
    // The same blob for as long as the text and the font stay the same, so
    // that Graphite finds the glyph runs it made for it on the previous frame
    // (it caches them by blob, under any whole pixel translation) and their
    // glyphs in its atlas: drawSimpleText() shapes the text and looks up
    // every glyph again on each frame.
    sk_sp<SkTextBlob> blob;
    if (ctx->hasCache) {
      auto &cached = entry<Blob>();
      if (cached.blob == nullptr || cached.text != text ||
          cached.font != font.value()) {
        cached.blob = makeBlob(text, font.value());
        cached.text = text;
        cached.font = font.value();
      }
      blob = cached.blob;
    } else {
      blob = makeBlob(text, font.value());
    }
    // No blob for a text without glyphs.
    if (blob != nullptr) {
      ctx->canvas->drawTextBlob(blob, props.x.get(values), props.y.get(values),
                                ctx->getPaint());
    }
  }

private:
  struct Blob : ReplayCache::Entry {
    sk_sp<SkTextBlob> blob;
    std::string text;
    SkFont font;
  };

  static sk_sp<SkTextBlob> makeBlob(const std::string &text,
                                    const SkFont &font) {
    return SkTextBlob::MakeFromText(text.c_str(), text.length(), font,
                                    SkTextEncoding::kUTF8);
  }
};

struct BoxShadowCmdProps {
  Prop<float> dx;
  Prop<float> dy;
  Prop<float> spread;
  Prop<float> blur;
  Prop<std::optional<SkColor>> color;
  Prop<std::optional<bool>> inner;

  template <typename Reader> void read(Reader &reader) {
    reader("dx", dx);
    reader("dy", dy);
    reader("spread", spread);
    reader("blur", blur);
    reader("color", color);
    reader("inner", inner);
  }
};

struct BoxCmdProps {
  Prop<std::variant<SkRect, SkRRect>> box;

  template <typename Reader> void read(Reader &reader) { reader("box", box); }
};

class BoxCmd : public Command {
public:
  BoxCmdProps props;
  std::vector<BoxShadowCmdProps> shadows;

  // Helper function to inflate RRect (deflate is just negative inflation)
  static SkRRect inflate(const SkRRect &box, float dx, float dy, float tx = 0,
                         float ty = 0) {
    const auto &rect = box.rect();
    SkRect newRect =
        SkRect::MakeXYWH(rect.x() - dx + tx, rect.y() - dy + ty,
                         rect.width() + 2 * dx, rect.height() + 2 * dy);

    SkRRect result;
    result.setRectXY(newRect, box.radii()[0].fX + dx, box.radii()[0].fY + dy);
    return result;
  }

  static SkRRect deflate(const SkRRect &box, float dx, float dy, float tx = 0,
                         float ty = 0) {
    return inflate(box, -dx, -dy, tx, ty);
  }

  template <typename Reader>
  explicit BoxCmd(Reader &reader) : Command(CommandType::DrawBox) {
    props.read(reader);
  }

  /** Adds a shadow (a <BoxShadow> child of the box), read from its props. */
  template <typename Reader> void addShadow(Reader &reader) {
    shadows.emplace_back().read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;

    // Get current paint properties
    const auto &paint = ctx->getPaint();
    float opacity = paint.getAlphaf();

    // Convert box to RRect if needed
    const auto boxProp = props.box.get(values);
    SkRRect box;
    if (std::holds_alternative<SkRect>(boxProp)) {
      auto rect = std::get<SkRect>(boxProp);
      box.setRectXY(rect, 0, 0);
    } else {
      box = std::get<SkRRect>(boxProp);
    }

    // Draw outer shadows first
    for (const auto &shadow : shadows) {
      if (!shadow.inner.get(values).value_or(false)) {
        const auto spread = shadow.spread.get(values);
        SkPaint shadowPaint;
        shadowPaint.setAntiAlias(true);
        shadowPaint.setColor(shadow.color.get(values).value_or(SK_ColorBLACK));
        shadowPaint.setAlphaf(opacity * shadowPaint.getAlphaf());
        shadowPaint.setMaskFilter(SkMaskFilter::MakeBlur(
            SkBlurStyle::kNormal_SkBlurStyle, shadow.blur.get(values), true));

        auto shadowBox = inflate(box, spread, spread, shadow.dx.get(values),
                                 shadow.dy.get(values));
        ctx->canvas->drawRRect(shadowBox, shadowPaint);
      }
    }

    // Draw main box
    ctx->canvas->drawRRect(box, paint);

    // Draw inner shadows
    for (const auto &shadow : shadows) {
      if (shadow.inner.get(values).value_or(false)) {
        const auto spread = shadow.spread.get(values);
        const auto dx = shadow.dx.get(values);
        const auto dy = shadow.dy.get(values);
        ctx->canvas->save();

        // Clip to box bounds
        ctx->canvas->clipRRect(box, SkClipOp::kIntersect, true);

        SkPaint shadowPaint;
        shadowPaint.setAntiAlias(true);
        shadowPaint.setColor(shadow.color.get(values).value_or(SK_ColorBLACK));
        shadowPaint.setAlphaf(opacity * shadowPaint.getAlphaf());
        shadowPaint.setMaskFilter(SkMaskFilter::MakeBlur(
            SkBlurStyle::kNormal_SkBlurStyle, shadow.blur.get(values), true));

        // Calculate shadow bounds
        float delta = 10 + std::max(std::abs(dx), std::abs(dy));
        auto inner = deflate(box, spread, spread, dx, dy);
        auto outer = inflate(box, delta, delta);

        ctx->canvas->drawDRRect(outer, inner, shadowPaint);
        ctx->canvas->restore();
      }
    }
  }
};

struct ImageCmdProps {
  Prop<float> x;
  Prop<float> y;
  Prop<std::optional<float>> width;
  Prop<std::optional<float>> height;
  Prop<std::optional<SkRect>> rect;
  Prop<std::string> fit;
  Prop<std::optional<sk_sp<SkImage>>> image;
  Prop<std::optional<SkSamplingOptions>> sampling;

  template <typename Reader> void read(Reader &reader) {
    reader("rect", rect);
    reader("image", image);
    reader("sampling", sampling);
    reader("fit", fit);
    reader("x", x);
    reader("y", y);
    reader("width", width);
    reader("height", height);
  }

  const char *validationError(const ValueBlock *values) const {
    // Without an image nothing is drawn, whatever the dimensions.
    if (image.get(values).has_value() && !rect.get(values).has_value() &&
        (!width.get(values).has_value() || !height.get(values).has_value())) {
      return "Image node could not resolve image dimension props.";
    }
    return nullptr;
  }
};

class ImageCmd : public Command {
public:
  ImageCmdProps props;

  template <typename Reader>
  explicit ImageCmd(Reader &reader) : Command(CommandType::DrawImage) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    if (auto error = props.validationError(values)) {
      throw std::runtime_error(error);
    }
    const auto &image = props.image.get(values);
    if (image.has_value()) {
      const auto &img = image.value();
      const auto rect = props.rect.get(values);
      const auto width = props.width.get(values);
      const auto height = props.height.get(values);
      const auto &sampling = props.sampling.get(values);
      auto src = SkRect::MakeXYWH(0, 0, img->width(), img->height());
      auto dst =
          rect.has_value()
              ? rect.value()
              : SkRect::MakeXYWH(props.x.get(values), props.y.get(values),
                                 width.value(), height.value());
      auto rects = RNSkiaImage::fitRects(props.fit.get(values), src, dst);
      ctx->canvas->drawImageRect(
          img, rects.src, rects.dst,
          sampling.value_or(SkSamplingOptions(SkFilterMode::kLinear)),
          &(ctx->getPaint()), SkCanvas::kStrict_SrcRectConstraint);
    }
  }
};

struct PointsCmdProps {
  Prop<std::vector<SkPoint>> points;
  Prop<SkCanvas::PointMode> mode;

  template <typename Reader> void read(Reader &reader) {
    reader("points", points);
    reader("mode", mode);
  }
};

class PointsCmd : public Command {
public:
  PointsCmdProps props;

  template <typename Reader>
  explicit PointsCmd(Reader &reader) : Command(CommandType::DrawPoints) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto &list = props.points.get(ctx->values);
    auto points = SkSpan(list.data(), list.size());
    ctx->canvas->drawPoints(props.mode.get(ctx->values), points,
                            ctx->getPaint());
  }
};

struct RRectCmdProps {
  Prop<std::optional<SkRRect>> rect;
  Prop<float> x;
  Prop<float> y;
  Prop<std::optional<float>> width;
  Prop<std::optional<float>> height;
  Prop<std::optional<Radius>> r;

  template <typename Reader> void read(Reader &reader) {
    reader("rect", rect);
    reader("x", x);
    reader("y", y);
    reader("width", width);
    reader("height", height);
    reader("r", r);
  }

  const char *validationError(const ValueBlock *values) const {
    if (!rect.get(values).has_value() &&
        (!width.get(values).has_value() || !height.get(values).has_value() ||
         !r.get(values).has_value())) {
      return "Invalid properties for rounded rect";
    }
    return nullptr;
  }
};

class RRectCmd : public Command {
public:
  RRectCmdProps props;

  template <typename Reader>
  explicit RRectCmd(Reader &reader) : Command(CommandType::DrawRRect) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    if (auto error = props.validationError(values)) {
      throw std::runtime_error(error);
    }
    if (const auto rect = props.rect.get(values)) {
      ctx->canvas->drawRRect(rect.value(), ctx->getPaint());
    } else {
      const auto width = props.width.get(values);
      const auto height = props.height.get(values);
      const auto r = props.r.get(values);
      auto rct = SkRRect::MakeRectXY(
          SkRect::MakeXYWH(props.x.get(values), props.y.get(values),
                           width.value(), height.value()),
          r.value().rX, r.value().rY);
      ctx->canvas->drawRRect(rct, ctx->getPaint());
    }
  }
};

struct OvalCmdProps {
  Prop<std::optional<SkRect>> rect;
  Prop<std::optional<float>> x;
  Prop<std::optional<float>> y;
  Prop<std::optional<float>> width;
  Prop<std::optional<float>> height;

  template <typename Reader> void read(Reader &reader) {
    reader("x", x);
    reader("y", y);
    reader("width", width);
    reader("height", height);
    reader("rect", rect);
  }

  const char *validationError(const ValueBlock *values) const {
    if (!rect.get(values).has_value() &&
        (!width.get(values).has_value() || !height.get(values).has_value())) {
      return "Expected rect or both width and height for the bounding oval";
    }
    return nullptr;
  }

  SkRect getRect(const ValueBlock *values) const {
    if (auto error = validationError(values)) {
      throw std::runtime_error(error);
    }
    if (const auto bounds = rect.get(values)) {
      return bounds.value();
    }
    return SkRect::MakeXYWH(
        x.get(values).value_or(0), y.get(values).value_or(0),
        width.get(values).value(), height.get(values).value());
  }
};

class OvalCmd : public Command {
public:
  OvalCmdProps props;

  template <typename Reader>
  explicit OvalCmd(Reader &reader) : Command(CommandType::DrawOval) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    ctx->canvas->drawOval(props.getRect(ctx->values), ctx->getPaint());
  }
};

struct ArcCmdProps : OvalCmdProps {
  Prop<float> startAngle;
  Prop<float> sweepAngle;
  Prop<std::optional<bool>> useCenter;

  template <typename Reader> void read(Reader &reader) {
    OvalCmdProps::read(reader);
    reader("startAngle", startAngle);
    reader("sweepAngle", sweepAngle);
    reader("useCenter", useCenter);
  }
};

class ArcCmd : public Command {
public:
  ArcCmdProps props;

  template <typename Reader>
  explicit ArcCmd(Reader &reader) : Command(CommandType::DrawArc) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    ctx->canvas->drawArc(props.getRect(values), props.startAngle.get(values),
                         props.sweepAngle.get(values),
                         props.useCenter.get(values).value_or(false),
                         ctx->getPaint());
  }
};

struct PatchCmdProps {
  Prop<Patch> patch;
  Prop<std::optional<std::vector<SkColor>>> colors;
  Prop<std::optional<std::vector<SkPoint>>> texture;
  Prop<std::optional<SkBlendMode>> blendMode;

  template <typename Reader> void read(Reader &reader) {
    reader("patch", patch);
    reader("colors", colors);
    reader("texture", texture);
    reader("blendMode", blendMode);
  }

  const char *validationError(const ValueBlock *values) const {
    const auto &tints = colors.get(values);
    const auto &coords = texture.get(values);
    if (tints && tints->size() != 4) {
      return "Colors array for patch must have exactly 4 colors";
    }
    if (coords && coords->size() != 4) {
      return "Texture coordinates array for patch must have exactly 4 points";
    }
    return nullptr;
  }
};

class PatchCmd : public Command {
public:
  PatchCmdProps props;

  template <typename Reader>
  explicit PatchCmd(Reader &reader) : Command(CommandType::DrawPatch) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    const auto patch = props.patch.get(values);
    const auto &colors = props.colors.get(values);
    const auto &texture = props.texture.get(values);
    if (auto error = props.validationError(values)) {
      throw std::invalid_argument(error);
    }

    // Determine default blend mode based on presence of colors
    SkBlendMode defaultBlendMode =
        colors.has_value() ? SkBlendMode::kDstOver : SkBlendMode::kSrcOver;

    ctx->canvas->drawPatch(
        patch.data(), colors.has_value() ? colors.value().data() : nullptr,
        texture.has_value() ? texture.value().data() : nullptr,
        props.blendMode.get(values).value_or(defaultBlendMode),
        ctx->getPaint());
  }
};

struct VerticesCmdProps {
  Prop<std::vector<SkPoint>> vertices;
  Prop<std::optional<std::vector<SkColor>>> colors;
  Prop<std::optional<std::vector<SkPoint>>> textures;
  Prop<SkVertices::VertexMode> mode;
  Prop<std::optional<SkBlendMode>> blendMode;
  Prop<std::optional<std::vector<uint16_t>>> indices;

  template <typename Reader> void read(Reader &reader) {
    reader("vertices", vertices);
    reader("colors", colors);
    reader("textures", textures);
    reader("mode", mode);
    reader("blendMode", blendMode);
    reader("indices", indices);
  }

  const char *validationError(const ValueBlock *values) const {
    const auto count = vertices.get(values).size();
    const auto &tints = colors.get(values);
    const auto &coords = textures.get(values);
    // An empty array counts as none.
    if ((tints && !tints->empty() && tints->size() < count) ||
        (coords && !coords->empty() && coords->size() < count)) {
      return "Colors and textures must have an entry for each vertex";
    }
    const auto &order = indices.get(values);
    if (order && std::any_of(order->begin(), order->end(),
                             [count](uint16_t i) { return i >= count; })) {
      return "Indices must refer to existing vertices";
    }
    return nullptr;
  }
};

class VerticesCmd : public Command {
public:
  VerticesCmdProps props;

  template <typename Reader>
  explicit VerticesCmd(Reader &reader) : Command(CommandType::DrawVertices) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    const auto &positions = props.vertices.get(values);
    const auto &colors = props.colors.get(values);
    const auto &textures = props.textures.get(values);
    const auto &indices = props.indices.get(values);
    const bool hasColors = colors.has_value() && !colors->empty();
    const bool hasTextures = textures.has_value() && !textures->empty();
    auto vertices = derive<sk_sp<SkVertices>>(ctx, [&]() {
      // MakeCopy reads one color and texture coordinate per position, and
      // does not check the indices.
      if (auto error = props.validationError(values)) {
        throw std::invalid_argument(error);
      }
      return SkVertices::MakeCopy(
          props.mode.get(values), static_cast<int>(positions.size()),
          positions.data(), hasTextures ? textures->data() : nullptr,
          hasColors ? colors->data() : nullptr,
          indices.has_value() ? static_cast<int>(indices.value().size()) : 0,
          indices.has_value() ? indices.value().data() : nullptr);
    });

    // Determine blend mode - use DstOver if colors are provided, SrcOver
    // otherwise
    const auto defaultBlendMode =
        hasColors ? SkBlendMode::kDstOver : SkBlendMode::kSrcOver;

    // Draw the vertices with the determined blend mode
    ctx->canvas->drawVertices(
        vertices, props.blendMode.get(values).value_or(defaultBlendMode),
        ctx->getPaint());
  }
};

struct DiffRectCmdProps {
  Prop<SkRRect> outer;
  Prop<SkRRect> inner;

  template <typename Reader> void read(Reader &reader) {
    reader("outer", outer);
    reader("inner", inner);
  }
};

class DiffRectCmd : public Command {
public:
  DiffRectCmdProps props;

  template <typename Reader>
  explicit DiffRectCmd(Reader &reader) : Command(CommandType::DrawDiffRect) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    ctx->canvas->drawDRRect(props.outer.get(ctx->values),
                            props.inner.get(ctx->values), ctx->getPaint());
  }
};

struct TextBlobCmdProps {
  Prop<sk_sp<SkTextBlob>> blob;
  Prop<float> x;
  Prop<float> y;

  template <typename Reader> void read(Reader &reader) {
    reader("blob", blob);
    reader("x", x);
    reader("y", y);
  }
};

class TextBlobCmd : public Command {
public:
  TextBlobCmdProps props;

  template <typename Reader>
  explicit TextBlobCmd(Reader &reader) : Command(CommandType::DrawTextBlob) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    ctx->canvas->drawTextBlob(props.blob.get(values), props.x.get(values),
                              props.y.get(values), ctx->getPaint());
  }
};

struct GlyphsCmdProps {
  Prop<std::optional<SkFont>> font;
  Prop<float> x;
  Prop<float> y;
  Prop<GlyphData> glyphs;

  template <typename Reader> void read(Reader &reader) {
    reader("font", font);
    reader("x", x);
    reader("y", y);
    reader("glyphs", glyphs);
  }
};

class GlyphsCmd : public Command {
public:
  GlyphsCmdProps props;

  template <typename Reader>
  explicit GlyphsCmd(Reader &reader) : Command(CommandType::DrawGlyphs) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    const auto &font = props.font.get(values);
    if (font.has_value()) {
      const auto &data = props.glyphs.get(values);
      auto glyphs = SkSpan(data.glyphIds.data(), data.glyphIds.size());
      auto positions = SkSpan(data.positions.data(), data.positions.size());
      ctx->canvas->drawGlyphs(
          glyphs, positions,
          SkPoint::Make(props.x.get(values), props.y.get(values)), font.value(),
          ctx->getPaint());
    }
  }
};

struct PictureCmdProps {
  Prop<sk_sp<SkPicture>> picture;

  template <typename Reader> void read(Reader &reader) {
    reader("picture", picture);
  }
};

class PictureCmd : public Command {
public:
  PictureCmdProps props;

  template <typename Reader>
  explicit PictureCmd(Reader &reader) : Command(CommandType::DrawPicture) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    ctx->canvas->drawPicture(props.picture.get(ctx->values));
  }
};

struct ImageSVGCmdProps {
  Prop<sk_sp<SkSVGDOM>> svg;
  Prop<std::optional<float>> x;
  Prop<std::optional<float>> y;
  Prop<std::optional<float>> width;
  Prop<std::optional<float>> height;
  Prop<std::optional<SkRect>> rect;

  template <typename Reader> void read(Reader &reader) {
    reader("svg", svg);
    reader("x", x);
    reader("y", y);
    reader("width", width);
    reader("height", height);
    reader("rect", rect);
  }
};

class ImageSVGCmd : public Command {
public:
  ImageSVGCmdProps props;

  template <typename Reader>
  explicit ImageSVGCmd(Reader &reader) : Command(CommandType::DrawImageSVG) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    const auto &svg = props.svg.get(values);
    if (svg != nullptr) {
      // The container size is set on the document itself.
      const auto lock = ctx->lockStatefulResources();
      ctx->canvas->save();

      if (const auto rectProp = props.rect.get(values)) {
        // If rect is provided, use it for translation and container size
        auto rect = rectProp.value();
        ctx->canvas->translate(rect.x(), rect.y());
        svg->setContainerSize(SkSize::Make(rect.width(), rect.height()));
      } else {
        // Otherwise use individual x, y, width, height properties
        const auto x = props.x.get(values);
        const auto y = props.y.get(values);
        const auto width = props.width.get(values);
        const auto height = props.height.get(values);

        if (x.has_value() && y.has_value()) {
          ctx->canvas->translate(x.value(), y.value());
        }

        if (width.has_value() && height.has_value()) {
          svg->setContainerSize(SkSize::Make(width.value(), height.value()));
        }
      }

      // Render the SVG
      svg->render(ctx->canvas);
      ctx->canvas->restore();
    }
  }
};

struct ParagraphCmdProps {
  Prop<std::shared_ptr<skia::textlayout::Paragraph>> paragraph;
  Prop<float> x;
  Prop<float> y;
  Prop<float> width;

  template <typename Reader> void read(Reader &reader) {
    reader("paragraph", paragraph);
    reader("x", x);
    reader("y", y);
    reader("width", width);
  }
};

class ParagraphCmd : public Command {
public:
  ParagraphCmdProps props;

  template <typename Reader>
  explicit ParagraphCmd(Reader &reader) : Command(CommandType::DrawParagraph) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    const auto &paragraph = props.paragraph.get(values);
    if (paragraph) {
      // Laying the paragraph out changes it.
      const auto lock = ctx->lockStatefulResources();
      paragraph->layout(props.width.get(values));
      paragraph->paint(ctx->canvas, props.x.get(values), props.y.get(values));
    }
  }
};

struct SkottieCmdProps {
  Prop<sk_sp<skottie::Animation>> animation;
  Prop<float> frame;

  template <typename Reader> void read(Reader &reader) {
    reader("animation", animation);
    reader("frame", frame);
  }
};

class SkottieCmd : public Command {
public:
  SkottieCmdProps props;

  template <typename Reader>
  explicit SkottieCmd(Reader &reader) : Command(CommandType::DrawSkottie) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto &animation = props.animation.get(ctx->values);
    // Unset when the prop is missing, or selected by a key that is not there
    // (yet).
    if (!animation) {
      return;
    }
    // Seeking changes the animation.
    const auto lock = ctx->lockStatefulResources();
    animation->seekFrame(props.frame.get(ctx->values));
    animation->render(ctx->canvas);
  }
};

struct AtlasCmdProps {
  Prop<sk_sp<SkImage>> image;
  Prop<std::vector<SkRect>> sprites;
  Prop<std::vector<SkRSXform>> transforms;
  Prop<std::optional<std::vector<SkColor>>> colors;
  Prop<std::optional<SkBlendMode>> blendMode;
  Prop<std::optional<SkSamplingOptions>> sampling;

  template <typename Reader> void read(Reader &reader) {
    reader("image", image);
    reader("sprites", sprites);
    reader("transforms", transforms);
    reader("colors", colors);
    reader("colorBlendMode", blendMode);
    reader("sampling", sampling);
  }

  const char *validationError(const ValueBlock *values) const {
    const auto count = sprites.get(values).size();
    if (transforms.get(values).size() != count) {
      return "transforms and sprites arrays must have the same length";
    }
    const auto &tints = colors.get(values);
    if (tints && tints->size() != count) {
      return "colors array must have the same length as transforms/sprites";
    }
    return nullptr;
  }
};

class AtlasCmd : public Command {
public:
  AtlasCmdProps props;

  template <typename Reader>
  explicit AtlasCmd(Reader &reader) : Command(CommandType::DrawAtlas) {
    props.read(reader);
  }

  void play(DrawingCtx *ctx) const override {
    const auto *values = ctx->values;
    const auto &image = props.image.get(values);
    if (image) {
      const auto &xforms = props.transforms.get(values);
      const auto &rects = props.sprites.get(values);
      const auto &tints = props.colors.get(values);
      if (auto error = props.validationError(values)) {
        throw std::invalid_argument(error);
      }

      auto colors = SkSpan(tints.has_value() ? tints.value().data() : nullptr,
                           tints.has_value() ? tints.value().size() : 0);
      auto blendMode =
          props.blendMode.get(values).value_or(SkBlendMode::kDstOver);
      const auto &samplingProp = props.sampling.get(values);
      auto sampling =
          samplingProp.value_or(SkSamplingOptions(SkFilterMode::kLinear));
      auto transforms = SkSpan(xforms.data(), xforms.size());
      auto sprites = SkSpan(rects.data(), rects.size());
      drawAtlasAsVertices(ctx->canvas, image.get(), transforms, sprites, colors,
                          blendMode, sampling, &(ctx->getPaint()));
    }
  }
};

} // namespace RNSkia
