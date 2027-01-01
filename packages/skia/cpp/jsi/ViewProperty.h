#pragma once

#include <functional>
#include <jsi/jsi.h>
#include <memory>
#include <string>
#include <utility>
#include <variant>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdocumentation"

#include "include/core/SkPicture.h"

#pragma clang diagnostic pop

namespace RNSkia {
class Recording;
}

namespace RNJsi {
namespace jsi = facebook::jsi;

class ViewProperty {
public:
  /**
   * Probes the JS value for a picture, which a view can display, and for
   * booleans (view options, such as deviceIndependentFonts); anything else
   * yields an empty property. Defined in RNSkManager.cpp.
   */
  ViewProperty(jsi::Runtime &runtime, const jsi::Value &value);

  /** The recording to display (see presentRecording in JSICanvasStore.h). */
  explicit ViewProperty(std::shared_ptr<const RNSkia::Recording> recording)
      : _value(std::move(recording)) {}

  bool isPicture() { return std::holds_alternative<sk_sp<SkPicture>>(_value); }

  bool isRecording() {
    return std::holds_alternative<std::shared_ptr<const RNSkia::Recording>>(
        _value);
  }

  sk_sp<SkPicture> getPicture() { return std::get<sk_sp<SkPicture>>(_value); }

  std::shared_ptr<const RNSkia::Recording> getRecording() {
    return std::get<std::shared_ptr<const RNSkia::Recording>>(_value);
  }

  bool isBool() { return std::holds_alternative<bool>(_value); }

  bool getBool() { return std::get<bool>(_value); }

private:
  std::variant<std::nullptr_t, sk_sp<SkPicture>,
               std::shared_ptr<const RNSkia::Recording>, bool>
      _value = nullptr;
};
} // namespace RNJsi
