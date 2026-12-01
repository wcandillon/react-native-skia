#pragma once

#include <array>
#include <optional>
#include <utility>

namespace RNSkia {

/**
 The WebGPU feature levels Skia asks Dawn for an adapter at, in order, as
 Chrome does for Graphite (DawnSharedContext::Initialize in
 gpu/command_buffer/service/dawn_context_provider.cc). Core is asked first,
 and a device that has a core adapter renders on it exactly as it did before
 the compatibility level was tried at all. Compatibility is asked only when
 there is none: on drivers that fall short of a core limit or feature but
 meet the compatibility ones (for example a 2D texture limit of 4096 against
 core's 8192, as PowerVR Rogue GE8300, GE8320 and GE8322 report on
 vulkan.gpuinfo.org). Graphite reads the device's limits and takes its
 texture limit from them.

 Nothing here depends on Dawn or Skia, so that the rules are checked on the
 host (see cpp-tests).
 */
enum class FeatureLevel { Core, Compatibility };

inline constexpr std::array<FeatureLevel, 2> kFeatureLevels = {
    FeatureLevel::Core, FeatureLevel::Compatibility};

/** The level's name as Skia.gpu.featureLevel reports it. */
inline const char *featureLevelName(FeatureLevel level) {
  switch (level) {
  case FeatureLevel::Core:
    return "core";
  case FeatureLevel::Compatibility:
    return "compatibility";
  }
  return "";
}

/**
 The level a device runs at, from whether it has CoreFeaturesAndLimits: Dawn
 enables that feature on every device created from a core adapter, and on no
 other.
 */
inline FeatureLevel featureLevelOfDevice(bool hasCoreFeaturesAndLimits) {
  return hasCoreFeaturesAndLimits ? FeatureLevel::Core
                                  : FeatureLevel::Compatibility;
}

/**
 The adapter `find` returns at the first level, in kFeatureLevels order,
 where it returns one, with that level; nullopt when it returns none at any
 level. `find` is not asked at the compatibility level once the core level
 has an adapter.
 */
template <typename Adapter, typename Find>
std::optional<std::pair<Adapter, FeatureLevel>> chooseAdapter(Find &&find) {
  for (auto level : kFeatureLevels) {
    std::optional<Adapter> adapter = find(level);
    if (adapter) {
      return std::make_pair(std::move(*adapter), level);
    }
  }
  return std::nullopt;
}

} // namespace RNSkia
