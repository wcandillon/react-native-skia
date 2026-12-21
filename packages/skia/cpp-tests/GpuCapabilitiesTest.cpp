// Read a real Dawn device into Hermes. A Metal adapter supports core even
// when asked for a compatibility device, so interchanging the adapter's and
// the device's features or limits would show up here.
#include <cstdio>
#include <memory>

#include <hermes/hermes.h>

#include "api/JsiSkGpuCapabilities.h"

namespace jsi = facebook::jsi;

namespace {

bool check(jsi::Runtime &runtime, const char *expression) {
  auto result = runtime.evaluateJavaScript(
      std::make_shared<jsi::StringBuffer>(expression),
      "GpuCapabilitiesTest.js");
  if (!result.getBool()) {
    std::fprintf(stderr, "FAIL: %s\n", expression);
    return false;
  }
  return true;
}

bool testLimits(jsi::Runtime &runtime) {
  RNSkia::GpuCapabilitySet set;
  set.limits.maxBufferSize = 1ULL << 33;
  set.compatibility.maxStorageBuffersInVertexStage = 0;
  runtime.global().setProperty(runtime, "sample",
                               RNSkia::gpuCapabilitySetToJS(runtime, set));
  return check(runtime, R"JS(
    Object.keys(sample.limits).length === 2 &&
    sample.limits.maxBufferSize === 8589934592 &&
    sample.limits.maxStorageBuffersInVertexStage === 0
  )JS");
}

bool testDevice(jsi::Runtime &runtime, dawn::native::Instance &instance,
                wgpu::FeatureLevel level) {
  wgpu::RequestAdapterOptions options;
  options.backendType = wgpu::BackendType::Metal;
  options.featureLevel = level;
  auto adapters = instance.EnumerateAdapters(&options);
  if (adapters.empty()) {
    std::fprintf(stderr, "FAIL: expected a Metal adapter\n");
    return false;
  }
  auto device = wgpu::Device::Acquire(adapters.front().CreateDevice());
  auto caps = device ? RNSkia::GpuCapabilities::read(device) : nullptr;
  if (!caps) {
    std::fprintf(stderr, "FAIL: could not read device capabilities\n");
    return false;
  }
  runtime.global().setProperty(runtime, "snapshot",
                               RNSkia::gpuCapabilitiesToJS(runtime, *caps));
  if (!check(runtime, R"JS(
    var copy = JSON.parse(JSON.stringify(snapshot));
    copy.adapter.backend === "Metal" && copy.adapter.vkDriverVersion === null &&
    copy.adapter.features.includes("core-features-and-limits") &&
    copy.adapter.limits.maxTextureDimension2D >= 8192 &&
    copy.adapter.limits.maxStorageBuffersInVertexStage > 0
  )JS")) {
    return false;
  }
  if (level == wgpu::FeatureLevel::Core) {
    return check(runtime, R"JS(
      copy.device.featureLevel === "core" &&
      copy.device.features.includes("core-features-and-limits") &&
      copy.device.limits.maxTextureDimension2D === 8192
    )JS");
  }
  return check(runtime, R"JS(
    copy.device.featureLevel === "compatibility" &&
    !copy.device.features.includes("core-features-and-limits") &&
    copy.device.limits.maxTextureDimension2D === 4096 &&
    copy.device.limits.maxStorageBuffersInVertexStage === 0
  )JS");
}

} // namespace

int main() {
  auto hermes = facebook::hermes::makeHermesRuntime();
  if (!testLimits(*hermes)) {
    return 1;
  }
  dawn::native::Instance instance;
  wgpu::RequestAdapterOptions options;
  options.backendType = wgpu::BackendType::Metal;
  if (instance.EnumerateAdapters(&options).empty()) {
    std::printf(
        "GpuCapabilitiesTest: limits passed, no Metal device available\n");
    return 0;
  }
  if (!testDevice(*hermes, instance, wgpu::FeatureLevel::Core) ||
      !testDevice(*hermes, instance, wgpu::FeatureLevel::Compatibility)) {
    return 1;
  }
  std::printf("GpuCapabilitiesTest: passed\n");
  return 0;
}
