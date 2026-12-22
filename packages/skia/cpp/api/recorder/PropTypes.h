#pragma once

#include <array>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "include/core/SkData.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPath.h"
#include "include/core/SkPoint.h"
#include "include/core/SkRRect.h"
#include "include/core/SkRect.h"
#include "include/core/SkTypes.h"
#include "include/effects/SkRuntimeEffect.h"

#include "api/RuntimeEffectUniform.h"

// The types of the properties of the commands that are not Skia's own, and
// what replays them. Nothing here depends on JSI: Convertor.h reads them from
// JS values.

namespace RNSkia {

struct Radius {
  float rX;
  float rY;

  bool operator==(const Radius &) const = default;
};

using Patch = std::array<SkPoint, 12>;

struct GlyphData {
  std::vector<SkGlyphID> glyphIds;
  std::vector<SkPoint> positions;

  bool operator==(const GlyphData &) const = default;
};

// Wrapper type for blend mode to avoid conflict with int template
// specialization
struct BlendModeValue {
  int value;
  explicit BlendModeValue(int v = 0) : value(v) {}
  operator int() const { return value; }
};

using ClipDef = std::variant<SkPath, SkRRect, SkRect, std::string>;
using Layer = std::variant<SkPaint, bool>;

struct StrokeOpts {
  std::optional<float> width;
  std::optional<float> miter_limit;
  std::optional<float> precision;
  std::optional<SkPaint::Join> join;
  std::optional<SkPaint::Cap> cap;

  bool operator==(const StrokeOpts &) const = default;
};

// std::less<> lets processUniforms look a uniform up by its string_view name
// without allocating a std::string on every replay.
using Uniforms = std::map<std::string, std::vector<float>, std::less<>>;

// A replacement can pair the previous uniforms with a different effect.
// Check the layout without building a shader on the recording thread.
inline const char *uniformError(const sk_sp<SkRuntimeEffect> &effect,
                                const Uniforms &uniforms) {
  if (!effect) {
    return "Missing runtime effect";
  }
  for (const auto &uniform : effect->uniforms()) {
    const auto it = uniforms.find(uniform.name);
    if (it == uniforms.end() ||
        it->second.size() * sizeof(float) != uniform.sizeInBytes()) {
      return "Uniforms do not match the runtime effect";
    }
  }
  return nullptr;
}

// Function to process uniforms and return SkData for PushShaderCmd
inline sk_sp<SkData> processUniforms(const sk_sp<SkRuntimeEffect> &effect,
                                     const Uniforms &uniforms) {

  size_t uniformSize = effect->uniformSize();
  auto uniformsData = SkData::MakeUninitialized(uniformSize);
  auto uniformDataPtr = static_cast<float *>(uniformsData->writable_data());

  const auto &sourceUniforms = effect->uniforms();
  for (const auto &uniform : sourceUniforms) {
    auto it = uniforms.find(uniform.name);
    if (it == uniforms.end()) {
      throw std::runtime_error("Missing uniform value for: " +
                               std::string(uniform.name));
    }

    const auto &uniformValues = it->second;
    RuntimeEffectUniform reu = RuntimeEffectUniform::Make(uniform);
    size_t expectedSize = reu.columns * reu.rows;

    if (uniformValues.size() != expectedSize) {
      throw std::runtime_error(
          "Incorrect uniform size for: " + std::string(uniform.name) +
          ". Expected " + std::to_string(expectedSize) + " got " +
          std::to_string(uniformValues.size()));
    }

    // Process each element in the uniform
    for (std::size_t j = 0; j < expectedSize; ++j) {
      const std::size_t offset = reu.slot + j;
      float fValue = uniformValues[j];

      if (reu.isInteger) {
        int iValue = static_cast<int>(fValue);
        uniformDataPtr[offset] = SkBits2Float(iValue);
      } else {
        uniformDataPtr[offset] = fValue;
      }
    }
  }

  return uniformsData;
}

inline void processUniforms(SkRuntimeShaderBuilder &builder,
                            const sk_sp<SkRuntimeEffect> &effect,
                            const Uniforms &uniforms) {

  const auto &sourceUniforms = effect->uniforms();
  for (const auto &uniform : sourceUniforms) {
    auto it = uniforms.find(uniform.name);
    if (it == uniforms.end()) {
      throw std::runtime_error("Missing uniform value for: " +
                               std::string(uniform.name));
    }

    const auto &uniformValues = it->second;
    RuntimeEffectUniform reu = RuntimeEffectUniform::Make(uniform);
    size_t expectedSize = reu.columns * reu.rows;

    if (uniformValues.size() != expectedSize) {
      throw std::runtime_error(
          "Incorrect uniform size for: " + std::string(uniform.name) +
          ". Expected " + std::to_string(expectedSize) + " got " +
          std::to_string(uniformValues.size()));
    }

    auto builderUniform = builder.uniform(uniform.name);

    if (reu.isInteger) {
      std::vector<float> convertedValues(uniformValues.size());
      for (size_t i = 0; i < uniformValues.size(); ++i) {
        int iValue = static_cast<int>(uniformValues[i]);
        convertedValues[i] = SkBits2Float(iValue);
      }
      builderUniform.set(convertedValues.data(), convertedValues.size());
    } else {
      builderUniform.set(uniformValues.data(), uniformValues.size());
    }
  }
}

} // namespace RNSkia
