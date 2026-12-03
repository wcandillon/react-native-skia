#pragma once

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "CustomBlendModes.h"
#include "JsiSkConverters.h"
#include "JsiSkFont.h"
#include "JsiSkImage.h"
#include "JsiSkImageInfo.h"
#include "JsiSkMatrix.h"
#include "JsiSkNativeObjects.h"
#include "JsiSkPaint.h"
#include "JsiSkPath.h"
#include "JsiSkPicture.h"
#include "JsiSkPoint.h"
#include "JsiSkRRect.h"
#include "JsiSkRSXform.h"
#include "JsiSkSVG.h"
#include "JsiSkShapeBlob.h"
#include "JsiSkTextBlob.h"
#include "JsiSkVertices.h"

#include "utils/RNSkTypedArray.h"

#include "rnskia/RNDawnContext.h"
#include "rnskia/RNSkAtlas.h"
#include "rnskia/RNSkSurfaceRecorder.h"

#include <jsi/jsi.h>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdocumentation"

#include "include/core/SkCanvas.h"
#include "include/core/SkFont.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPath.h"
#include "include/core/SkPicture.h"
#include "include/core/SkRegion.h"
#include "include/core/SkSurface.h"
#include "include/core/SkTypeface.h"
#include "include/utils/SkNoDrawCanvas.h"

#pragma clang diagnostic pop

namespace RNSkia {

namespace jsi = facebook::jsi;

/**
 * A surface with the recorder it was made on, let go of in that order, as a
 * use of the recorder's GPU device: the surface flushes what it holds into
 * its recorder and deregisters itself from it. Once that device's
 * destruction has begun, they are let go of after the destroy, which waits
 * for the uses another holder of the recorder still makes, the recorder
 * first (see RNSkSurfaceRecorder::abandon).
 */
struct SurfaceAndRecorder {
  SurfaceAndRecorder(std::shared_ptr<RNSkSurfaceRecorder> recorder,
                     sk_sp<SkSurface> surface)
      : recorder(std::move(recorder)), surface(std::move(surface)) {}
  SurfaceAndRecorder(const SurfaceAndRecorder &) = delete;
  SurfaceAndRecorder &operator=(const SurfaceAndRecorder &) = delete;

  ~SurfaceAndRecorder() {
    if (recorder == nullptr) {
      return;
    }
    auto use = recorder->use();
    if (use) {
      surface.reset();
      recorder.reset();
      return;
    }
    auto &deviceUses = recorder->deviceUses();
    deviceUses.afterDestroy([recorder = std::move(recorder),
                             surface = std::move(surface)]() mutable {
      recorder->abandon();
      surface.reset();
      recorder.reset();
    });
  }

  std::shared_ptr<RNSkSurfaceRecorder> recorder;
  sk_sp<SkSurface> surface;
};

/**
 * A copy of what `surface` holds, within `bounds` when given, submitted with
 * what was drawn into it; a null image where there is none to make (bounds
 * outside the surface, a texture Graphite can neither copy nor sample, or the
 * surface of a destroyed GPU device, which lost what it held). `recorder` is
 * the one the surface was made on, nullptr for a raster surface.
 */
inline sk_sp<SkImage> snapshotSurface(SkSurface &surface,
                                      RNSkSurfaceRecorder *recorder,
                                      std::optional<SkIRect> bounds) {
  auto use = recorder ? recorder->use() : std::optional<RNSkDeviceUses::Use>();
  if (recorder && !use) {
    return nullptr;
  }
  auto image =
      bounds ? surface.makeImageSnapshot(*bounds) : surface.makeImageSnapshot();
  if (recorder) {
    recorder->flush();
  }
  return image;
}

/**
 * The canvas a draw goes to, holding the GPU device it draws on meanwhile
 * (see RNSkDeviceUses): the wrapped canvas, or one that draws nothing once
 * that device is destroyed.
 */
class CanvasAccess {
public:
  CanvasAccess(SkCanvas *canvas, std::optional<RNSkDeviceUses::Use> use)
      : _canvas(canvas), _use(std::move(use)) {}

  SkCanvas *operator->() const { return _canvas; }
  SkCanvas *get() const { return _canvas; }

private:
  SkCanvas *_canvas;
  std::optional<RNSkDeviceUses::Use> _use;
};

class JsiSkCanvas : public JsiSkNativeObject<JsiSkCanvas> {
public:
  static constexpr const char *CLASS_NAME = "Canvas";

  void drawPaint(std::shared_ptr<SkPaint> paint) {
    getCanvas()->drawPaint(*paint);
  }

  void drawLine(double x1, double y1, double x2, double y2,
                std::shared_ptr<SkPaint> paint) {
    getCanvas()->drawLine(x1, y1, x2, y2, *paint);
  }

  void drawRect(std::shared_ptr<SkRect> rect, std::shared_ptr<SkPaint> paint) {
    getCanvas()->drawRect(*rect, *paint);
  }

  // The drawImage* variants stay raw: they dispatch on exact argument counts
  // (count == 4 / count == 6) with null-tolerant trailing paints.
  JSI_HOST_FUNCTION(drawImage) {
    auto image = JsiSkImage::fromValue(runtime, arguments[0]);
    auto x = arguments[1].asNumber();
    auto y = arguments[2].asNumber();
    std::shared_ptr<SkPaint> paint;
    if (count >= 4 && !arguments[3].isNull() && !arguments[3].isUndefined()) {
      paint = JsiSkPaint::fromValue(runtime, arguments[3]);
    }
    getCanvas()->drawImage(image, x, y, SkSamplingOptions(), paint.get());
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawImageRect) {
    auto image = JsiSkImage::fromValue(runtime, arguments[0]);
    auto src = JsiSkRect::fromValue(runtime, arguments[1]);
    auto dest = JsiSkRect::fromValue(runtime, arguments[2]);
    auto paint = JsiSkPaint::fromValue(runtime, arguments[3]);
    auto fastSample = count >= 5 && arguments[4].getBool();
    getCanvas()->drawImageRect(
        image, *src, *dest, SkSamplingOptions(), paint.get(),
        fastSample ? SkCanvas::kFast_SrcRectConstraint
                   : SkCanvas::kStrict_SrcRectConstraint);
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawImageCubic) {
    auto image = JsiSkImage::fromValue(runtime, arguments[0]);
    auto x = arguments[1].asNumber();
    auto y = arguments[2].asNumber();
    float B = arguments[3].asNumber();
    float C = arguments[4].asNumber();
    std::shared_ptr<SkPaint> paint;
    if (count >= 6 && !arguments[5].isNull() && !arguments[5].isUndefined()) {
      paint = JsiSkPaint::fromValue(runtime, arguments[5]);
    }
    getCanvas()->drawImage(image, x, y, SkSamplingOptions({B, C}), paint.get());
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawImageOptions) {
    auto image = JsiSkImage::fromValue(runtime, arguments[0]);
    auto x = arguments[1].asNumber();
    auto y = arguments[2].asNumber();
    auto fm = (SkFilterMode)arguments[3].asNumber();
    auto mm = (SkMipmapMode)arguments[4].asNumber();
    std::shared_ptr<SkPaint> paint;
    if (count >= 6 && !arguments[5].isNull() && !arguments[5].isUndefined()) {
      paint = JsiSkPaint::fromValue(runtime, arguments[5]);
    }
    getCanvas()->drawImage(image, x, y, SkSamplingOptions(fm, mm), paint.get());
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawImageNine) {
    auto image = JsiSkImage::fromValue(runtime, arguments[0]);
    auto center = JsiSkRect::fromValue(runtime, arguments[1]);
    auto dest = JsiSkRect::fromValue(runtime, arguments[2]);
    auto fm = (SkFilterMode)arguments[3].asNumber();
    std::shared_ptr<SkPaint> paint;
    if (count >= 5 && !arguments[4].isNull() && !arguments[4].isUndefined()) {
      paint = JsiSkPaint::fromValue(runtime, arguments[4]);
    }
    getCanvas()->drawImageNine(image.get(), center->round(), *dest, fm,
                               paint.get());
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawImageRectCubic) {
    auto image = JsiSkImage::fromValue(runtime, arguments[0]);
    auto src = JsiSkRect::fromValue(runtime, arguments[1]);
    auto dest = JsiSkRect::fromValue(runtime, arguments[2]);
    float B = arguments[3].asNumber();
    float C = arguments[4].asNumber();
    std::shared_ptr<SkPaint> paint;
    if (count >= 6 && !arguments[5].isNull() && !arguments[5].isUndefined()) {
      paint = JsiSkPaint::fromValue(runtime, arguments[5]);
    }
    auto constraint =
        SkCanvas::kStrict_SrcRectConstraint; // TODO: get from caller
    getCanvas()->drawImageRect(image.get(), *src, *dest,
                               SkSamplingOptions({B, C}), paint.get(),
                               constraint);
    return jsi::Value::undefined();
  }

  JSI_HOST_FUNCTION(drawImageRectOptions) {
    auto image = JsiSkImage::fromValue(runtime, arguments[0]);
    auto src = JsiSkRect::fromValue(runtime, arguments[1]);
    auto dest = JsiSkRect::fromValue(runtime, arguments[2]);
    auto filter = (SkFilterMode)arguments[3].asNumber();
    auto mipmap = (SkMipmapMode)arguments[4].asNumber();
    std::shared_ptr<SkPaint> paint;
    if (count >= 6 && !arguments[5].isNull() && !arguments[5].isUndefined()) {
      paint = JsiSkPaint::fromValue(runtime, arguments[5]);
    }
    auto constraint = SkCanvas::kStrict_SrcRectConstraint;
    getCanvas()->drawImageRect(image.get(), *src, *dest, {filter, mipmap},
                               paint.get(), constraint);
    return jsi::Value::undefined();
  }

  void drawCircle(double cx, double cy, double radius,
                  std::shared_ptr<SkPaint> paint) {
    getCanvas()->drawCircle(cx, cy, radius, *paint);
  }

  void drawArc(std::shared_ptr<SkRect> oval, double startAngle,
               double sweepAngle, bool useCenter,
               std::shared_ptr<SkPaint> paint) {
    getCanvas()->drawArc(*oval, startAngle, sweepAngle, useCenter, *paint);
  }

  void drawRRect(std::shared_ptr<SkRRect> rect,
                 std::shared_ptr<SkPaint> paint) {
    getCanvas()->drawRRect(*rect, *paint);
  }

  void drawDRRect(std::shared_ptr<SkRRect> outer,
                  std::shared_ptr<SkRRect> inner,
                  std::shared_ptr<SkPaint> paint) {
    getCanvas()->drawDRRect(*outer, *inner, *paint);
  }

  void drawOval(std::shared_ptr<SkRect> rect, std::shared_ptr<SkPaint> paint) {
    getCanvas()->drawOval(*rect, *paint);
  }

  void restoreToCount(double c) { getCanvas()->restoreToCount(c); }

  int getSaveCount() { return static_cast<int>(getCanvas()->getSaveCount()); }

  std::shared_ptr<JsiSkMatrix> getTotalMatrix() {
    return std::make_shared<JsiSkMatrix>(getContext(),
                                         getCanvas()->getTotalMatrix());
  }

  void drawPoints(double pointMode, std::vector<SkPoint> points,
                  std::shared_ptr<SkPaint> paint) {
    if (points.empty()) {
      return;
    }
    auto p = SkSpan(points.data(), points.size());
    getCanvas()->drawPoints(static_cast<SkCanvas::PointMode>(pointMode), p,
                            *paint);
  }

  void drawVertices(sk_sp<SkVertices> vertices, double blendMode,
                    std::shared_ptr<SkPaint> paint) {
    getCanvas()->drawVertices(vertices, toBlendMode(blendMode), *paint);
  }

  JSI_HOST_FUNCTION(drawPatch) {
    std::vector<SkPoint> cubics;
    std::vector<SkColor> colors;
    std::vector<SkPoint> texs;

    auto jsiCubics = arguments[0].asObject(runtime).asArray(runtime);
    auto cubicsSize = jsiCubics.size(runtime);

    // Validate cubic points - must be exactly 12 points
    if (cubicsSize != 12) {
      throw std::invalid_argument(
          "Cubic points array must contain exactly 12 points");
    }

    cubics.reserve(cubicsSize);
    for (int i = 0; i < cubicsSize; i++) {
      std::shared_ptr<SkPoint> point = JsiSkPoint::fromValue(
          runtime, jsiCubics.getValueAtIndex(runtime, i).asObject(runtime));
      cubics.push_back(*point.get());
    }

    if (count >= 2 && !arguments[1].isNull() && !arguments[1].isUndefined()) {
      auto jsiColors = arguments[1].asObject(runtime).asArray(runtime);
      auto colorsSize = jsiColors.size(runtime);

      // Validate colors array - must be exactly 4 colors
      if (colorsSize != 4) {
        throw std::invalid_argument(
            "Colors array must contain exactly 4 colors");
      }

      colors.reserve(colorsSize);
      for (int i = 0; i < colorsSize; i++) {
        SkColor color = JsiSkColor::fromValue(
            runtime, jsiColors.getValueAtIndex(runtime, i));
        colors.push_back(color);
      }
    }

    if (count >= 3 && !arguments[2].isNull() && !arguments[2].isUndefined()) {
      auto jsiTexs = arguments[2].asObject(runtime).asArray(runtime);
      auto texsSize = jsiTexs.size(runtime);

      // Validate textures array - must be exactly 4 points
      if (texsSize != 4) {
        throw std::invalid_argument(
            "Texture coordinates array must contain exactly 4 points");
      }

      texs.reserve(texsSize);
      for (int i = 0; i < texsSize; i++) {
        auto point = JsiSkPoint::fromValue(
            runtime, jsiTexs.getValueAtIndex(runtime, i).asObject(runtime));
        texs.push_back(*point.get());
      }
    }

    auto blendMode =
        count >= 4 && !arguments[3].isNull() && !arguments[3].isUndefined()
            ? toBlendMode(arguments[3].asNumber())
            : SkBlendMode::kModulate;

    std::shared_ptr<SkPaint> paint;
    if (count >= 5 && !arguments[4].isNull() && !arguments[4].isUndefined()) {
      paint = JsiSkPaint::fromValue(runtime, arguments[4]);
    }
    SkPaint defaultPaint;
    getCanvas()->drawPatch(cubics.data(),
                           colors.empty() ? nullptr : colors.data(),
                           texs.empty() ? nullptr : texs.data(), blendMode,
                           paint ? *paint : defaultPaint);
    return jsi::Value::undefined();
  }

  void drawPath(std::shared_ptr<SkPathBuilder> path,
                std::shared_ptr<SkPaint> paint) {
    getCanvas()->drawPath(path->snapshot(), *paint);
  }

  void drawText(std::string textVal, double x, double y,
                std::shared_ptr<SkPaint> paint, std::shared_ptr<SkFont> font) {
    auto text = textVal.c_str();
    getCanvas()->drawSimpleText(text, strlen(text), SkTextEncoding::kUTF8, x, y,
                                *font, *paint);
  }

  void drawTextBlob(sk_sp<SkTextBlob> blob, double x, double y,
                    std::shared_ptr<SkPaint> paint) {
    getCanvas()->drawTextBlob(blob, x, y, *paint);
  }

  // One drawVertices call for every shape of the blob (see RNSkShapeBlob.h).
  void drawShapes(std::shared_ptr<RNSkShapeBlob> blob,
                  JsiOptional<std::shared_ptr<SkPaint>> paint) {
    blob->draw(getCanvas().get(),
               paint.has_value() ? paint.value().get() : nullptr);
  }

  void drawGlyphs(std::vector<int> glyphIds, std::vector<SkPoint> positions,
                  double x, double y, std::shared_ptr<SkFont> font,
                  std::shared_ptr<SkPaint> paint) {
    SkPoint origin = SkPoint::Make(x, y);

    // Validate that glyphs and positions arrays have the same size
    if (glyphIds.size() != positions.size()) {
      throw std::invalid_argument(
          "Glyphs and positions arrays must have the same length");
    }

    std::vector<SkGlyphID> glyphs;
    glyphs.reserve(glyphIds.size());
    for (auto glyph : glyphIds) {
      glyphs.push_back(static_cast<SkGlyphID>(glyph));
    }

    auto g = SkSpan(glyphs.data(), glyphs.size());
    auto p = SkSpan(positions.data(), positions.size());
    getCanvas()->drawGlyphs(g, p, origin, *font, *paint);
  }

  void drawSvg(sk_sp<SkSVGDOM> svgdom, JsiOptional<double> w,
               JsiOptional<double> h) {
    if (w.has_value() && h.has_value()) {
      svgdom->setContainerSize(SkSize::Make(*w, *h));
    } else {
      auto canvasSize = getCanvas()->getBaseLayerSize();
      svgdom->setContainerSize(SkSize::Make(canvasSize));
    }
    svgdom->render(getCanvas().get());
  }

  void clipPath(std::shared_ptr<SkPathBuilder> path, double op,
                bool doAntiAlias) {
    getCanvas()->clipPath(path->snapshot(), static_cast<SkClipOp>(op),
                          doAntiAlias);
  }

  void clipRect(std::shared_ptr<SkRect> rect, double op, bool doAntiAlias) {
    getCanvas()->clipRect(*rect, static_cast<SkClipOp>(op), doAntiAlias);
  }

  void clipRRect(std::shared_ptr<SkRRect> rrect, double op, bool doAntiAlias) {
    getCanvas()->clipRRect(*rrect, static_cast<SkClipOp>(op), doAntiAlias);
  }

  int save() { return getCanvas()->save(); }

  JSI_HOST_FUNCTION(saveLayer) {
    // Keep the wrapper smart pointers alive for the duration of the call:
    // JsiSkRect::fromValue() (and, in principle, the others) may return a
    // freshly allocated temporary when the argument is a plain JS object
    // rather than a host object, so taking .get() from a temporary would
    // leave a dangling pointer once the expression finishes evaluating.
    std::shared_ptr<SkPaint> paintPtr =
        (count >= 1 && !arguments[0].isNull() && !arguments[0].isUndefined())
            ? JsiSkPaint::fromValue(runtime, arguments[0])
            : nullptr;
    std::shared_ptr<SkRect> boundsPtr =
        (count >= 2 && !arguments[1].isNull() && !arguments[1].isUndefined())
            ? JsiSkRect::fromValue(runtime, arguments[1])
            : nullptr;
    sk_sp<SkImageFilter> backdropPtr =
        (count >= 3 && !arguments[2].isNull() && !arguments[2].isUndefined())
            ? JsiSkImageFilter::fromValue(runtime, arguments[2])
            : nullptr;
    SkCanvas::SaveLayerFlags flags =
        count >= 4 && !arguments[3].isNull() && !arguments[3].isUndefined()
            ? static_cast<SkCanvas::SaveLayerFlags>(arguments[3].asNumber())
            : 0;
    return jsi::Value(getCanvas()->saveLayer(SkCanvas::SaveLayerRec(
        boundsPtr.get(), paintPtr.get(), backdropPtr.get(), flags)));
  }

  void restore() { getCanvas()->restore(); }

  void rotate(double degrees, double rx, double ry) {
    getCanvas()->rotate(degrees, rx, ry);
  }

  void translate(double dx, double dy) { getCanvas()->translate(dx, dy); }

  void scale(double sx, double sy) { getCanvas()->scale(sx, sy); }

  void skew(double sx, double sy) { getCanvas()->skew(sx, sy); }

  void drawColor(JsiColor cl, JsiOptional<double> mode) {
    if (mode.has_value()) {
      getCanvas()->drawColor(cl, toBlendMode(*mode));
    } else {
      getCanvas()->drawColor(cl);
    }
  }

  void clear(JsiColor cl) { getCanvas()->clear(cl); }

  void concat(std::shared_ptr<SkMatrix> matrix) {
    getCanvas()->concat(*matrix);
  }

  void drawPicture(sk_sp<SkPicture> picture) {
    getCanvas()->drawPicture(picture);
  }

  JSI_HOST_FUNCTION(drawAtlas) {
    auto atlas = JsiSkImage::fromValue(runtime, arguments[0]);
    auto rects = arguments[1].asObject(runtime).asArray(runtime);
    auto transforms = arguments[2].asObject(runtime).asArray(runtime);
    auto paint = JsiSkPaint::fromValue(runtime, arguments[3]);
    auto blendMode =
        count > 4 && !arguments[4].isNull() && !arguments[4].isUndefined()
            ? toBlendMode(arguments[4].asNumber())
            : SkBlendMode::kDstOver;

    std::vector<SkRSXform> xforms;
    int xformsSize = static_cast<int>(transforms.size(runtime));
    xforms.reserve(xformsSize);
    for (int i = 0; i < xformsSize; i++) {
      auto xform = JsiSkRSXform::fromValue(
          runtime, transforms.getValueAtIndex(runtime, i).asObject(runtime));
      xforms.push_back(*xform.get());
    }

    std::vector<SkRect> skRects;
    int rectsSize = static_cast<int>(rects.size(runtime));
    skRects.reserve(rectsSize);
    for (int i = 0; i < rectsSize; i++) {
      auto rect = JsiSkRect::fromValue(
          runtime, rects.getValueAtIndex(runtime, i).asObject(runtime));
      skRects.push_back(*rect.get());
    }

    // Validate transforms and rects have the same size
    if (xformsSize != rectsSize) {
      throw std::invalid_argument(
          "Transforms and rects arrays must have the same length");
    }

    std::vector<SkColor> colors;
    if (count >= 6 && !arguments[5].isNull() && !arguments[5].isUndefined()) {
      auto colorsArray = arguments[5].asObject(runtime).asArray(runtime);
      int colorsSize = static_cast<int>(colorsArray.size(runtime));

      // Validate colors array matches the size of sprites and transforms
      if (colorsSize != rectsSize) {
        throw std::invalid_argument(
            "Colors array must have the same length as rects/transforms");
      }

      colors.reserve(colorsSize);
      for (int i = 0; i < colorsSize; i++) {
        // Convert from [r,g,b,a] in [0,1] to SkColor
        auto val = colorsArray.getValueAtIndex(runtime, i).asObject(runtime);
        float r = val.getProperty(runtime, "0").asNumber();
        float g = val.getProperty(runtime, "1").asNumber();
        float b = val.getProperty(runtime, "2").asNumber();
        float a = val.getProperty(runtime, "3").asNumber();

        // Convert to 8-bit color channels and pack into SkColor
        uint8_t r8 = static_cast<uint8_t>(r * 255);
        uint8_t g8 = static_cast<uint8_t>(g * 255);
        uint8_t b8 = static_cast<uint8_t>(b * 255);
        uint8_t a8 = static_cast<uint8_t>(a * 255);

        SkColor color = SkColorSetARGB(a8, r8, g8, b8);
        colors.push_back(color);
      }
    }
    SkSamplingOptions sampling(SkFilterMode::kLinear);
    if (count >= 7 && !arguments[6].isNull() && !arguments[6].isUndefined()) {
      sampling = SamplingOptionsFromValue(runtime, arguments[6]);
    }
    auto x = SkSpan(xforms.data(), xforms.size());
    auto t = SkSpan(skRects.data(), skRects.size());
    auto c = SkSpan(colors.data(), colors.size());
    drawAtlasAsVertices(getCanvas().get(), atlas.get(), x, t, c, blendMode,
                        sampling, paint.get());

    return jsi::Value::undefined();
  }

  // Resolves to the pixels of the canvas under `imageInfo` at (srcX, srcY),
  // and rejects, like image.readPixels(). A Graphite canvas has no readback
  // of its own: the canvas of a surface reads from a snapshot of the surface
  // (a copy task on its recorder, submitted so that the texture can be read
  // back). A canvas without an owning surface has its pixels at hand, read
  // right here; a picture-recording canvas has none, and rejects with a
  // SkiaValidationError.
  JSI_HOST_FUNCTION(readPixels) {
    auto srcX = static_cast<int>(arguments[0].asNumber());
    auto srcY = static_cast<int>(arguments[1].asNumber());
    auto info = JsiSkImageInfo::fromValue(runtime, arguments[2]);
    if (!info) {
      throw SkiaErrors::typeError("readPixels expects an image info");
    }
    if (_surface) {
      auto image = snapshotSurface(*_surface, _recorder.get(), std::nullopt);
      if (image == nullptr) {
        // A GPU surface's readback fails on the device of its recorder.
        auto generation =
            _recorder ? _recorder->generation() : DawnContext::generation();
        return RNSkAsync::settled(
            runtime, JsiSkImage::settleError(
                         JsiSkImage::readbackError("readPixels", generation)));
      }
      return JsiSkImage::readPixelsAsync(runtime, getContext(),
                                         std::move(image), *info, srcX, srcY);
    }
    auto canvas = getCanvas();
    auto rowBytes = info->minRowBytes();
    auto pixels = JsiSkImage::allocatePixels(*info, rowBytes);
    if (pixels == nullptr) {
      return JsiSkImage::unreadable(runtime, *info);
    }
    if (!canvas->readPixels(*info, pixels->writable_data(), rowBytes, srcX,
                            srcY)) {
      return RNSkAsync::settled(
          runtime, JsiSkImage::settleError(SkiaErrors::validation(
                       "readPixels: this canvas has no pixels to read (it "
                       "records a picture), or the rectangle lies outside "
                       "of it")));
    }
    return RNSkAsync::settled(runtime, JsiSkImage::settlePixels(pixels, *info));
  }

  static void definePrototype(jsi::Runtime &runtime, jsi::Object &prototype) {
    installMethod(runtime, prototype, "drawPaint", &JsiSkCanvas::drawPaint);
    installMethod(runtime, prototype, "drawLine", &JsiSkCanvas::drawLine);
    installMethod(runtime, prototype, "drawRect", &JsiSkCanvas::drawRect);
    installHostMethod(runtime, prototype, "drawImage", &JsiSkCanvas::drawImage);
    installHostMethod(runtime, prototype, "drawImageRect",
                      &JsiSkCanvas::drawImageRect);
    installHostMethod(runtime, prototype, "drawImageCubic",
                      &JsiSkCanvas::drawImageCubic);
    installHostMethod(runtime, prototype, "drawImageOptions",
                      &JsiSkCanvas::drawImageOptions);
    installHostMethod(runtime, prototype, "drawImageNine",
                      &JsiSkCanvas::drawImageNine);
    installHostMethod(runtime, prototype, "drawImageRectCubic",
                      &JsiSkCanvas::drawImageRectCubic);
    installHostMethod(runtime, prototype, "drawImageRectOptions",
                      &JsiSkCanvas::drawImageRectOptions);
    installMethod(runtime, prototype, "drawCircle", &JsiSkCanvas::drawCircle);
    installMethod(runtime, prototype, "drawArc", &JsiSkCanvas::drawArc);
    installMethod(runtime, prototype, "drawRRect", &JsiSkCanvas::drawRRect);
    installMethod(runtime, prototype, "drawDRRect", &JsiSkCanvas::drawDRRect);
    installMethod(runtime, prototype, "drawOval", &JsiSkCanvas::drawOval);
    installMethod(runtime, prototype, "restoreToCount",
                  &JsiSkCanvas::restoreToCount);
    installMethod(runtime, prototype, "getSaveCount",
                  &JsiSkCanvas::getSaveCount);
    installMethod(runtime, prototype, "getTotalMatrix",
                  &JsiSkCanvas::getTotalMatrix);
    installMethod(runtime, prototype, "drawPoints", &JsiSkCanvas::drawPoints);
    installHostMethod(runtime, prototype, "drawPatch", &JsiSkCanvas::drawPatch);
    installMethod(runtime, prototype, "drawPath", &JsiSkCanvas::drawPath);
    installMethod(runtime, prototype, "drawVertices",
                  &JsiSkCanvas::drawVertices);
    installMethod(runtime, prototype, "drawText", &JsiSkCanvas::drawText);
    installMethod(runtime, prototype, "drawTextBlob",
                  &JsiSkCanvas::drawTextBlob);
    installMethod(runtime, prototype, "drawShapes", &JsiSkCanvas::drawShapes);
    installMethod(runtime, prototype, "drawGlyphs", &JsiSkCanvas::drawGlyphs);
    installMethod(runtime, prototype, "drawSvg", &JsiSkCanvas::drawSvg);
    installMethod(runtime, prototype, "clipPath", &JsiSkCanvas::clipPath);
    installMethod(runtime, prototype, "clipRect", &JsiSkCanvas::clipRect);
    installMethod(runtime, prototype, "clipRRect", &JsiSkCanvas::clipRRect);
    installMethod(runtime, prototype, "save", &JsiSkCanvas::save);
    installHostMethod(runtime, prototype, "saveLayer", &JsiSkCanvas::saveLayer);
    installMethod(runtime, prototype, "restore", &JsiSkCanvas::restore);
    installMethod(runtime, prototype, "rotate", &JsiSkCanvas::rotate);
    installMethod(runtime, prototype, "translate", &JsiSkCanvas::translate);
    installMethod(runtime, prototype, "scale", &JsiSkCanvas::scale);
    installMethod(runtime, prototype, "skew", &JsiSkCanvas::skew);
    installMethod(runtime, prototype, "drawColor", &JsiSkCanvas::drawColor);
    installMethod(runtime, prototype, "clear", &JsiSkCanvas::clear);
    installMethod(runtime, prototype, "concat", &JsiSkCanvas::concat);
    installMethod(runtime, prototype, "drawPicture", &JsiSkCanvas::drawPicture);
    installHostMethod(runtime, prototype, "drawAtlas", &JsiSkCanvas::drawAtlas);
    installHostMethod(runtime, prototype, "readPixels",
                      &JsiSkCanvas::readPixels);
  }

  size_t getMemoryPressure() override { return 1024; }

  explicit JsiSkCanvas(std::shared_ptr<RNSkPlatformContext> context)
      : JsiSkNativeObject<JsiSkCanvas>(std::move(context)) {}

  JsiSkCanvas(std::shared_ptr<RNSkPlatformContext> context, SkCanvas *canvas)
      : JsiSkCanvas(std::move(context)) {
    setCanvas(canvas);
  }

  ~JsiSkCanvas() override { detach(); }

  void setCanvas(SkCanvas *canvas) { _canvas = canvas; }

  // Every draw goes through here: once the owner of the SkCanvas has
  // detached the wrapper (see detach), the call throws instead of drawing
  // through a dangling pointer.
  CanvasAccess getCanvas() {
    if (_canvas == nullptr) {
      throw std::runtime_error("Attempted to use a canvas whose surface was "
                               "disposed or whose recording has finished.");
    }
    if (_deviceUses == nullptr) {
      return CanvasAccess(_canvas, std::nullopt);
    }
    auto use = _deviceUses->useUnlessDestroyed();
    if (!use) {
      if (_destroyedDeviceCanvas == nullptr) {
        _destroyedDeviceCanvas = std::make_unique<SkNoDrawCanvas>(0, 0);
      }
      return CanvasAccess(_destroyedDeviceCanvas.get(), std::nullopt);
    }
    if (_recorder) {
      _recorder->markDirty();
    }
    return CanvasAccess(_canvas, std::move(use));
  }

  // The GPU device a canvas of a recording target draws on (see
  // RNSkGraphiteTarget::ownDeviceUses); a surface's comes with its recorder.
  void setDeviceUses(RNSkDeviceUses &deviceUses) { _deviceUses = &deviceUses; }

  // Associates the canvas with its owning surface, keeping it alive as long
  // as the canvas, along with the recorder of the surface. This lets readPixels
  // fall back to a surface snapshot on Graphite, which has no synchronous
  // canvas readback.
  void setSurface(sk_sp<SkSurface> surface,
                  std::shared_ptr<RNSkSurfaceRecorder> recorder) {
    _surface = std::move(surface);
    _recorder = std::move(recorder);
    _deviceUses = _recorder ? &_recorder->deviceUses() : nullptr;
  }

  // Called by the owner of the SkCanvas (JsiSkSurface, JsiSkPictureRecorder,
  // JsiSkGraphiteContext) once that canvas is gone, and by the destructor:
  // forgets the pointer and lets go of the surface and its recorder.
  void detach() {
    _canvas = nullptr;
    SurfaceAndRecorder released(std::move(_recorder), std::move(_surface));
  }

private:
  SkCanvas *_canvas = nullptr;
  sk_sp<SkSurface> _surface;
  std::shared_ptr<RNSkSurfaceRecorder> _recorder;
  // The uses of the GPU device the canvas draws on; nullptr for a raster or
  // picture-recording canvas.
  RNSkDeviceUses *_deviceUses = nullptr;
  // What the canvas draws on once that device is destroyed.
  std::unique_ptr<SkNoDrawCanvas> _destroyedDeviceCanvas;
};
} // namespace RNSkia
