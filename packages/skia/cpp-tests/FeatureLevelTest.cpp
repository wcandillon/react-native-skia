// Host-side check of the WebGPU feature level choice (see run.sh and
// rnskia/RNDawnFeatureLevel.h): core is asked first and wins when it has an
// adapter, compatibility is asked only when core has none, and a device's
// level is read from its CoreFeaturesAndLimits feature.

#include <cstdio>
#include <optional>
#include <string>
#include <vector>

#include "rnskia/RNDawnFeatureLevel.h"

namespace {

using RNSkia::FeatureLevel;

int failures = 0;

void expect(bool condition, const char *what) {
  if (!condition) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    failures++;
  }
}

// A device's adapters by level, and the levels chooseAdapter asked at.
struct Device {
  std::optional<std::string> core;
  std::optional<std::string> compatibility;
  std::vector<FeatureLevel> asked;

  auto choose() {
    return RNSkia::chooseAdapter<std::string>(
        [this](FeatureLevel level) -> std::optional<std::string> {
          asked.push_back(level);
          return level == FeatureLevel::Core ? core : compatibility;
        });
  }
};

void testCoreAdapterWins() {
  Device device{"core adapter", "compatibility adapter", {}};
  auto chosen = device.choose();
  expect(chosen.has_value(), "a device with a core adapter has an adapter");
  expect(chosen->first == "core adapter", "the core adapter is chosen");
  expect(chosen->second == FeatureLevel::Core, "at the core level");
  expect(device.asked == std::vector<FeatureLevel>{FeatureLevel::Core},
         "compatibility is not asked once core has an adapter");
}

void testCompatibilityOnlyWithoutCore() {
  Device device{std::nullopt, "compatibility adapter", {}};
  auto chosen = device.choose();
  expect(chosen.has_value(), "a compatibility-only device has an adapter");
  expect(chosen->first == "compatibility adapter",
         "the compatibility adapter is chosen");
  expect(chosen->second == FeatureLevel::Compatibility,
         "at the compatibility level");
  expect(device.asked == std::vector<FeatureLevel>{FeatureLevel::Core,
                                                   FeatureLevel::Compatibility},
         "core is asked before compatibility");
}

void testNoAdapter() {
  Device device{std::nullopt, std::nullopt, {}};
  expect(!device.choose().has_value(),
         "a device without an adapter at either level has none");
  expect(device.asked.size() == 2, "both levels are asked, once each");
}

void testNamesAndDerivation() {
  expect(std::string(RNSkia::featureLevelName(FeatureLevel::Core)) == "core",
         "core is named as Skia.gpu.featureLevel reports it");
  expect(std::string(RNSkia::featureLevelName(FeatureLevel::Compatibility)) ==
             "compatibility",
         "compatibility is named as Skia.gpu.featureLevel reports it");
  expect(RNSkia::featureLevelOfDevice(true) == FeatureLevel::Core,
         "a device with CoreFeaturesAndLimits runs at the core level");
  expect(RNSkia::featureLevelOfDevice(false) == FeatureLevel::Compatibility,
         "a device without it runs at the compatibility level");
}

} // namespace

int main() {
  testCoreAdapterWins();
  testCompatibilityOnlyWithoutCore();
  testNoAdapter();
  testNamesAndDerivation();
  if (failures == 0) {
    std::printf("FeatureLevelTest: passed\n");
    return 0;
  }
  std::fprintf(stderr, "FeatureLevelTest: %d failure(s)\n", failures);
  return 1;
}
