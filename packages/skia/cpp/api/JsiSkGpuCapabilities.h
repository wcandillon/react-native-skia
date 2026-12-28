#pragma once

#include <jsi/jsi.h>
#include <limits>

#include "rnskia/RNDawnCapabilities.h"
#include "rnskia/RNDawnUtils.h"

namespace RNSkia {

namespace jsi = facebook::jsi;

inline const char *adapterTypeName(wgpu::AdapterType type) {
  switch (type) {
  case wgpu::AdapterType::DiscreteGPU:
    return "discrete GPU";
  case wgpu::AdapterType::IntegratedGPU:
    return "integrated GPU";
  case wgpu::AdapterType::CPU:
    return "CPU";
  default:
    return "unknown";
  }
}

inline jsi::Object gpuCapabilitySetToJS(jsi::Runtime &runtime,
                                        const GpuCapabilitySet &set) {
  jsi::Array features(runtime, set.features.size());
  for (size_t i = 0; i < set.features.size(); ++i) {
    features.setValueAtIndex(
        runtime, i, jsi::String::createFromUtf8(runtime, set.features[i]));
  }
  jsi::Object limits(runtime);
  auto add = [&](const char *name, auto value) {
    // Dawn's undefined sentinel is the maximum of the field's integer
    // type. A zero is meaningful, e.g. no storage buffers in a vertex shader.
    if (value != std::numeric_limits<decltype(value)>::max()) {
      limits.setProperty(runtime, name, static_cast<double>(value));
    }
  };
#define RNSKIA_LIMIT(group, name) add(#name, set.group.name)
  RNSKIA_LIMIT(limits, maxTextureDimension1D);
  RNSKIA_LIMIT(limits, maxTextureDimension2D);
  RNSKIA_LIMIT(limits, maxTextureDimension3D);
  RNSKIA_LIMIT(limits, maxTextureArrayLayers);
  RNSKIA_LIMIT(limits, maxBindGroups);
  RNSKIA_LIMIT(limits, maxBindGroupsPlusVertexBuffers);
  RNSKIA_LIMIT(limits, maxBindingsPerBindGroup);
  RNSKIA_LIMIT(limits, maxDynamicUniformBuffersPerPipelineLayout);
  RNSKIA_LIMIT(limits, maxDynamicStorageBuffersPerPipelineLayout);
  RNSKIA_LIMIT(limits, maxSampledTexturesPerShaderStage);
  RNSKIA_LIMIT(limits, maxSamplersPerShaderStage);
  RNSKIA_LIMIT(limits, maxStorageBuffersPerShaderStage);
  RNSKIA_LIMIT(limits, maxStorageTexturesPerShaderStage);
  RNSKIA_LIMIT(limits, maxUniformBuffersPerShaderStage);
  RNSKIA_LIMIT(limits, maxUniformBufferBindingSize);
  RNSKIA_LIMIT(limits, maxStorageBufferBindingSize);
  RNSKIA_LIMIT(limits, minUniformBufferOffsetAlignment);
  RNSKIA_LIMIT(limits, minStorageBufferOffsetAlignment);
  RNSKIA_LIMIT(limits, maxVertexBuffers);
  RNSKIA_LIMIT(limits, maxBufferSize);
  RNSKIA_LIMIT(limits, maxVertexAttributes);
  RNSKIA_LIMIT(limits, maxVertexBufferArrayStride);
  RNSKIA_LIMIT(limits, maxInterStageShaderVariables);
  RNSKIA_LIMIT(limits, maxColorAttachments);
  RNSKIA_LIMIT(limits, maxColorAttachmentBytesPerSample);
  RNSKIA_LIMIT(limits, maxComputeWorkgroupStorageSize);
  RNSKIA_LIMIT(limits, maxComputeInvocationsPerWorkgroup);
  RNSKIA_LIMIT(limits, maxComputeWorkgroupSizeX);
  RNSKIA_LIMIT(limits, maxComputeWorkgroupSizeY);
  RNSKIA_LIMIT(limits, maxComputeWorkgroupSizeZ);
  RNSKIA_LIMIT(limits, maxComputeWorkgroupsPerDimension);
  RNSKIA_LIMIT(limits, maxImmediateSize);
  RNSKIA_LIMIT(compatibility, maxStorageBuffersInVertexStage);
  RNSKIA_LIMIT(compatibility, maxStorageTexturesInVertexStage);
  RNSKIA_LIMIT(compatibility, maxStorageBuffersInFragmentStage);
  RNSKIA_LIMIT(compatibility, maxStorageTexturesInFragmentStage);
  RNSKIA_LIMIT(texelCopy, minTexelCopyBufferRowAlignment);
  RNSKIA_LIMIT(hostMapped, hostMappedPointerAlignment);
#undef RNSKIA_LIMIT
  jsi::Object result(runtime);
  result.setProperty(runtime, "features", std::move(features));
  result.setProperty(runtime, "limits", std::move(limits));
  return result;
}

inline jsi::Object gpuCapabilitiesToJS(jsi::Runtime &runtime,
                                       const GpuCapabilities &caps) {
  const auto &info = caps.info;
  auto string = [&](wgpu::StringView value) {
    return jsi::String::createFromUtf8(runtime, DawnUtils::toString(value));
  };
  auto adapter = gpuCapabilitySetToJS(runtime, caps.adapter);
  adapter.setProperty(runtime, "vendor", string(info.vendor));
  adapter.setProperty(runtime, "architecture", string(info.architecture));
  adapter.setProperty(runtime, "device", string(info.device));
  adapter.setProperty(runtime, "description", string(info.description));
  adapter.setProperty(runtime, "backend",
                      string(DawnUtils::backendTypeName(info.backendType)));
  adapter.setProperty(runtime, "type",
                      string(adapterTypeName(info.adapterType)));
  adapter.setProperty(runtime, "isFallbackAdapter",
                      info.adapterType == wgpu::AdapterType::CPU);
  adapter.setProperty(runtime, "vendorID", static_cast<double>(info.vendorID));
  adapter.setProperty(runtime, "deviceID", static_cast<double>(info.deviceID));
  adapter.setProperty(runtime, "subgroupMinSize",
                      static_cast<double>(info.subgroupMinSize));
  adapter.setProperty(runtime, "subgroupMaxSize",
                      static_cast<double>(info.subgroupMaxSize));
  adapter.setProperty(runtime, "vkDriverVersion",
                      caps.vkDriverVersion ? jsi::Value(static_cast<double>(
                                                 *caps.vkDriverVersion))
                                           : jsi::Value::null());

  jsi::Array heaps(runtime, caps.heaps.heapCount);
  for (size_t i = 0; i < caps.heaps.heapCount; ++i) {
    const auto &heap = caps.heaps.heapInfo[i];
    jsi::Object entry(runtime);
    entry.setProperty(runtime, "size", static_cast<double>(heap.size));
    entry.setProperty(runtime, "properties",
                      static_cast<double>(heap.properties));
    heaps.setValueAtIndex(runtime, i, std::move(entry));
  }
  adapter.setProperty(runtime, "memoryHeaps", std::move(heaps));

  auto device = gpuCapabilitySetToJS(runtime, caps.device);
  device.setProperty(runtime, "featureLevel",
                     string(featureLevelName(caps.featureLevel)));
  jsi::Object result(runtime);
  result.setProperty(runtime, "adapter", std::move(adapter));
  result.setProperty(runtime, "device", std::move(device));
  return result;
}

} // namespace RNSkia
