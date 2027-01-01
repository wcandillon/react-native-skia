#pragma once

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "webgpu/webgpu_cpp.h"

#include "RNDawnFeatureLevel.h"
#include "rnwgpu/api/GPUFeatures.h"

namespace RNSkia {

// The features and limits Dawn reports for an adapter (supported) or a
// device (enabled). The two can differ even on a core device.
struct GpuCapabilitySet {
  std::vector<std::string> features;
  wgpu::Limits limits;
  wgpu::CompatibilityModeLimits compatibility;
  wgpu::DawnTexelCopyBufferRowAlignmentLimits texelCopy;
  wgpu::DawnHostMappedPointerLimits hostMapped;

  template <typename Source> bool read(const Source &source) {
    wgpu::SupportedFeatures supported;
    source.GetFeatures(&supported);
    features.reserve(supported.featureCount);
    for (size_t i = 0; i < supported.featureCount; ++i) {
      // Use the same names as importDevice(). Dawn's GetFeatureInfo spells
      // some differently, e.g. "float32filterable" for "float32-filterable".
      std::string name;
      rnwgpu::convertEnumToJSUnion(supported.features[i], &name);
      if (!name.empty()) {
        features.push_back(std::move(name));
      }
    }
    std::sort(features.begin(), features.end());

    // The per-stage storage limits are in the compatibility chain even on
    // core devices. Dawn leaves unsupported extension limits undefined.
    limits.nextInChain = &compatibility;
    compatibility.nextInChain = &texelCopy;
    texelCopy.nextInChain = &hostMapped;
    return source.GetLimits(&limits) == wgpu::Status::Success;
  }
};

// Owns the output chains and the strings and heaps Dawn allocates. The
// snapshot holds no device, adapter or JS runtime references.
struct GpuCapabilities {
  wgpu::AdapterInfo info;
  wgpu::AdapterPropertiesMemoryHeaps heaps;
  std::optional<uint32_t> vkDriverVersion;
  GpuCapabilitySet adapter;
  GpuCapabilitySet device;
  FeatureLevel featureLevel = FeatureLevel::Core;

  static std::shared_ptr<const GpuCapabilities>
  read(const wgpu::Device &device) {
    const auto adapter = device.GetAdapter();
    auto result = std::make_shared<GpuCapabilities>();
    // Unlike GetLimits, GetInfo rejects an unsupported output chain.
    auto &info = result->info;
    if (adapter.HasFeature(wgpu::FeatureName::AdapterPropertiesMemoryHeaps)) {
      info.nextInChain = &result->heaps;
    }
    wgpu::AdapterPropertiesVk vk;
    const bool hasVk =
        adapter.HasFeature(wgpu::FeatureName::AdapterPropertiesVk);
    if (hasVk) {
      vk.nextInChain = info.nextInChain;
      info.nextInChain = &vk;
    }
    const auto status = adapter.GetInfo(&info);
    info.nextInChain = nullptr;
    if (status != wgpu::Status::Success || !result->adapter.read(adapter) ||
        !result->device.read(device)) {
      return nullptr;
    }
    if (hasVk) {
      result->vkDriverVersion = vk.driverVersion;
    }
    result->featureLevel = featureLevelOfDevice(
        device.HasFeature(wgpu::FeatureName::CoreFeaturesAndLimits));
    return result;
  }
};

} // namespace RNSkia
