#pragma once

#include <algorithm>
#include <memory>
#include <mutex>
#include <numeric>
#include <stdexcept>
#include <utility>
#include <vector>

#include "include/core/SkCanvas.h"
#include "include/core/SkColorFilter.h"
#include "include/core/SkImageFilter.h"
#include "include/core/SkMaskFilter.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPathEffect.h"
#include "include/core/SkShader.h"
#include "include/effects/SkImageFilters.h"

#include "ReplayCache.h"
#include "Values.h"

namespace RNSkia {

// Generic composition function: `composer` makes one effect of an outer and
// an inner one.
template <typename T, typename Composer>
sk_sp<T> composeEffects(const std::vector<sk_sp<T>> &effects,
                        Composer &&composer) {
  if (effects.empty()) {
    return nullptr;
  }
  if (effects.size() == 1) {
    return effects[0];
  }
  // Use std::accumulate with reverse iterators to mimic JavaScript's
  // reduceRight
  return std::accumulate(
      std::next(effects.rbegin()), // Start from second-to-last
      effects.rend(),              // End at first
      effects.back(),              // Initial value is last element
      [&composer](const sk_sp<T> &inner, const sk_sp<T> &outer) {
        return inner ? composer(outer, inner) : outer;
      });
}

struct Composers {
  static sk_sp<SkColorFilter> colorFilter(const sk_sp<SkColorFilter> &outer,
                                          const sk_sp<SkColorFilter> &inner) {
    return SkColorFilters::Compose(outer, inner);
  }

  static sk_sp<SkImageFilter> imageFilter(const sk_sp<SkImageFilter> &outer,
                                          const sk_sp<SkImageFilter> &inner) {
    return SkImageFilters::Compose(outer, inner);
  }

  static sk_sp<SkPathEffect> pathEffect(const sk_sp<SkPathEffect> &outer,
                                        const sk_sp<SkPathEffect> &inner) {
    return SkPathEffect::MakeCompose(outer, inner);
  }
};

class DrawingCtx {
public:
  explicit DrawingCtx(SkCanvas *canvas) : canvas(canvas) {
    SkPaint paint;
    paint.setAntiAlias(true);
    paints.push_back(paint);
    opacities.push_back(1.0f);
  }

  float getOpacity() const { return opacities.back(); }

  void setOpacity(float newOpacity) {
    opacities.back() = std::clamp(newOpacity, 0.0f, 1.0f);
  }

  void pushPaint(const SkPaint &paint) {
    paints.push_back(paint);
    opacities.push_back(opacities.back());
  }

  void savePaint() {
    paints.push_back(SkPaint(getPaint()));
    opacities.push_back(opacities.back());
  }

  void saveBackdropFilter() {
    // Initialize image filter as nullptr
    sk_sp<SkImageFilter> imageFilter = nullptr;

    // Try to get image filter first
    if (!imageFilters.empty()) {
      imageFilter = imageFilters.back();
      imageFilters.pop_back();
    } else if (!colorFilters.empty()) {
      // If no image filter, try to create one from color filter
      auto colorFilter = colorFilters.back();
      colorFilters.pop_back();
      imageFilter = SkImageFilters::ColorFilter(colorFilter, nullptr);
    }

    // Save layer with the image filter
    SkPaint layerPaint;
    if (imageFilter) {
      layerPaint.setImageFilter(imageFilter);
    }
    canvas->saveLayer(
        SkCanvas::SaveLayerRec(nullptr, nullptr, imageFilter.get(), 0));
    canvas->restore();
  }

  SkPaint &getPaint() { return paints.back(); }
  const SkPaint &getPaint() const { return paints.back(); }

  SkPaint restorePaint() {
    if (paints.empty()) {
      throw std::runtime_error("No paint available");
    }
    auto paint = std::move(paints.back());
    paints.pop_back();
    opacities.pop_back();
    return paint;
  }

  std::vector<sk_sp<SkShader>> popAllShaders() {
    auto result = std::move(shaders);
    shaders.clear();
    return result;
  }

  std::vector<sk_sp<SkShader>> popShaders(int count) {
    return popLast(shaders, count);
  }

  std::vector<sk_sp<SkImageFilter>> popImageFilters(int count) {
    return popLast(imageFilters, count);
  }

  void materializePaint() {
    if (!colorFilters.empty()) {
      getPaint().setColorFilter(
          composeEffects<SkColorFilter>(colorFilters, Composers::colorFilter));
    }

    if (!shaders.empty()) {
      getPaint().setShader(shaders.back());
    }

    if (!maskFilters.empty()) {
      getPaint().setMaskFilter(maskFilters.back());
    }

    if (!imageFilters.empty()) {
      getPaint().setImageFilter(
          composeEffects<SkImageFilter>(imageFilters, Composers::imageFilter));
    }

    // Handle path effects
    if (!pathEffects.empty()) {
      getPaint().setPathEffect(
          composeEffects<SkPathEffect>(pathEffects, Composers::pathEffect));
    }

    // Clear all vectors
    colorFilters.clear();
    shaders.clear();
    imageFilters.clear();
    pathEffects.clear();
    maskFilters.clear();
  }

  SkCanvas *canvas;
  /** The animated values of the recording being replayed, when it has any. */
  const ValueBlock *values = nullptr;
  /** What the commands keep between replays, when this replay has it. */
  ReplayCache *cache = nullptr;
  /**
   * Held by a command while it draws through an object that drawing changes
   * (a paragraph is laid out, an SVG sized, a Skottie animation sought): two
   * replays of a recording can run at once (a snapshot while the render
   * thread draws), and such an object is not made for two threads. Set by
   * the recording for the time of a replay.
   */
  std::mutex *statefulResources = nullptr;

  std::unique_lock<std::mutex> lockStatefulResources() const {
    return statefulResources != nullptr
               ? std::unique_lock<std::mutex>(*statefulResources)
               : std::unique_lock<std::mutex>();
  }
  std::vector<SkPaint> paints;
  std::vector<sk_sp<SkMaskFilter>> maskFilters;
  std::vector<sk_sp<SkColorFilter>> colorFilters;
  std::vector<sk_sp<SkShader>> shaders;
  std::vector<sk_sp<SkImageFilter>> imageFilters;
  std::vector<sk_sp<SkPathEffect>> pathEffects;
  std::vector<SkPaint> paintDeclarations;

private:
  /** Takes the last `count` effects, or all of them when there are fewer. */
  template <typename T>
  static std::vector<sk_sp<T>> popLast(std::vector<sk_sp<T>> &effects,
                                       int count) {
    std::vector<sk_sp<T>> result;
    int actualCount = std::min(count, static_cast<int>(effects.size()));

    if (actualCount > 0) {
      auto start = effects.end() - actualCount;
      result.assign(start, effects.end());
      effects.erase(start, effects.end());
    }

    return result;
  }

  std::vector<float> opacities;
};

} // namespace RNSkia
