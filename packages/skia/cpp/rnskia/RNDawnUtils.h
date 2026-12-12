#pragma once

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#include <algorithm>
#include <functional>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "webgpu/webgpu_cpp.h"

#include "dawn/native/DawnNative.h"

#include "include/core/SkColorSpace.h"
#include "include/core/SkColorType.h"
#include "include/gpu/graphite/dawn/DawnBackendContext.h"
#include "rnskia/RNDawnFeatureLevel.h"
#include "rnskia/RNSkGpuErrors.h"
#include "rnwgpu/DawnBlobCache.h"
#include "utils/RNSkLog.h"

namespace DawnUtils {

#ifdef __APPLE__
static const SkColorType PreferedColorType = kBGRA_8888_SkColorType;
static const wgpu::TextureFormat PreferredTextureFormat =
    wgpu::TextureFormat::BGRA8Unorm;
#else
static const SkColorType PreferedColorType = kRGBA_8888_SkColorType;
static const wgpu::TextureFormat PreferredTextureFormat =
    wgpu::TextureFormat::RGBA8Unorm;
#endif

// On-screen format used when the view requests high bit depth. The values
// stay sRGB-encoded (SDR), only with more precision than 8 bits per channel;
// this is about banding, not HDR.
// - Apple: 16-bit float, displayed through the extended sRGB layer colorspace
//   so colors match the 8-bit path exactly.
// - Android: 10-bit unorm. SurfaceFlinger quantizes SDR float16 layers during
//   composition, but RGBA_1010102 buffers keep their precision through
//   composition, including direct scanout on 10-bit panels.
#ifdef __APPLE__
static const SkColorType HighBitDepthColorType = kRGBA_F16_SkColorType;
static const wgpu::TextureFormat HighBitDepthTextureFormat =
    wgpu::TextureFormat::RGBA16Float;
#else
static const SkColorType HighBitDepthColorType = kRGBA_1010102_SkColorType;
static const wgpu::TextureFormat HighBitDepthTextureFormat =
    wgpu::TextureFormat::RGB10A2Unorm;
#endif

// The color space a view renders in: Display P3 (with the sRGB transfer
// function) where the platform prefers it (a wide gamut display on Apple
// platforms, see RNSkPlatformContext::prefersP3ColorSpace), sRGB otherwise.
// Colors are managed either way: content looks the same in both, Display P3
// only adds the colors sRGB cannot represent.
inline sk_sp<SkColorSpace> viewColorSpace(bool useP3ColorSpace) {
  return useP3ColorSpace ? SkColorSpace::MakeRGB(SkNamedTransferFn::kSRGB,
                                                 SkNamedGamut::kDisplayP3)
                         : SkColorSpace::MakeSRGB();
}

// Usage requested for a window texture when the surface supports it (see
// RNSkWindowSurface::supportedSurfaceUsage), and assumed for a Graphite
// recording made before its window exists: TextureBinding lets a render pass
// reload the existing contents, CopySrc serves copy tasks.
static const wgpu::TextureUsage DefaultTargetUsage =
    wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding |
    wgpu::TextureUsage::CopySrc;

// The texture format backing a surface of the given color type; the
// preferred format for color types no surface uses.
inline wgpu::TextureFormat textureFormatForColorType(SkColorType colorType) {
  switch (colorType) {
  case kBGRA_8888_SkColorType:
    return wgpu::TextureFormat::BGRA8Unorm;
  case kRGBA_8888_SkColorType:
    return wgpu::TextureFormat::RGBA8Unorm;
  case kRGBA_F16_SkColorType:
    return wgpu::TextureFormat::RGBA16Float;
  case kRGBA_1010102_SkColorType:
    return wgpu::TextureFormat::RGB10A2Unorm;
  default:
    return PreferredTextureFormat;
  }
}

// The color type Skia samples a texture of the given format with, or none
// when Skia cannot sample the format: multi-planar YUV (the biplanar
// 4:2:0 formats of an NV12 IOSurface, OpaqueYCbCrAndroid), depth/stencil and
// compressed formats.
inline std::optional<SkColorType>
colorTypeForTextureFormat(wgpu::TextureFormat format) {
  switch (format) {
  case wgpu::TextureFormat::RGBA8Unorm:
    return kRGBA_8888_SkColorType;
  case wgpu::TextureFormat::BGRA8Unorm:
    return kBGRA_8888_SkColorType;
  case wgpu::TextureFormat::RGBA16Float:
    return kRGBA_F16_SkColorType;
  case wgpu::TextureFormat::RGB10A2Unorm:
    return kRGBA_1010102_SkColorType;
  case wgpu::TextureFormat::R8Unorm:
    return kGray_8_SkColorType;
  default:
    return std::nullopt;
  }
}

inline const char *backendTypeName(wgpu::BackendType type) {
  switch (type) {
  case wgpu::BackendType::Metal:
    return "Metal";
  case wgpu::BackendType::Vulkan:
    return "Vulkan";
  case wgpu::BackendType::OpenGL:
    return "OpenGL";
  case wgpu::BackendType::OpenGLES:
    return "OpenGLES";
  case wgpu::BackendType::WebGPU:
    return "WebGPU";
  case wgpu::BackendType::Null:
    return "Null";
  default:
    return "Undefined";
  }
}

// Through Dawn's own conversion: a length of wgpu::kStrlen means
// null-terminated, which a std::string built from (data, length) would not
// survive.
inline std::string toString(wgpu::StringView view) {
  return std::string(std::string_view(view));
}

// Dawn's instance-level warnings, which say why it dropped an adapter while
// enumerating them: a Vulkan loader or instance that failed to initialize, a
// driver reporting no physical device, or a physical device missing a feature
// or limit Dawn requires at every feature level (PhysicalDeviceVk.cpp,
// InitializeImpl). Dawn never returns these from EnumerateAdapters(); it
// hands each one, once, to the instance logging callback, whose default only
// writes it to logcat. DawnContext installs onInstanceLog() as that callback,
// so that describeMissingAdapter() can name the reason in the error raised to
// JS, where the app's own crash and RUM reporting picks it up.
//
// Only the first line of each message is kept: the rest is Dawn's context
// and backtrace, which still reach the system log through onInstanceLog().
class InstanceWarnings {
public:
  // Leaked on purpose: the Dawn instance logs into it for as long as the
  // process lives (DawnContext is never destroyed), static destruction
  // included.
  static InstanceWarnings &get() {
    static auto *warnings = new InstanceWarnings();
    return *warnings;
  }

  void add(std::string_view message) {
    auto end = message.find('\n');
    std::string firstLine(message.substr(0, end));
    if (firstLine.empty()) {
      return;
    }
    std::lock_guard<std::mutex> lock(_mutex);
    // Dawn already reports each message once per instance; the bound only
    // keeps a misbehaving driver from growing the error without limit.
    if (_messages.size() < kMaxMessages) {
      _messages.push_back(std::move(firstLine));
    }
  }

  std::vector<std::string> messages() const {
    std::lock_guard<std::mutex> lock(_mutex);
    return _messages;
  }

private:
  static constexpr size_t kMaxMessages = 8;

  InstanceWarnings() = default;

  mutable std::mutex _mutex;
  std::vector<std::string> _messages;
};

// The Dawn instance logging callback (see InstanceWarnings), for
// DawnInstanceDescriptor::loggingCallbackInfo. Everything still goes to the
// system log, as with Dawn's default callback; warnings and errors are also
// kept for describeMissingAdapter().
inline void onInstanceLog(WGPULoggingType type, WGPUStringView message,
                          void * /* userdata1 */, void * /* userdata2 */) {
  std::string text = toString(wgpu::StringView(message));
  const char *level = "info";
  switch (static_cast<wgpu::LoggingType>(type)) {
  case wgpu::LoggingType::Verbose:
    level = "verbose";
    break;
  case wgpu::LoggingType::Info:
    break;
  case wgpu::LoggingType::Warning:
    level = "warning";
    InstanceWarnings::get().add(text);
    break;
  case wgpu::LoggingType::Error:
    level = "error";
    InstanceWarnings::get().add(text);
    break;
  default:
    break;
  }
  RNSkia::RNSkLogger::logToConsole(std::string("Dawn ") + level + ": " + text);
}

// What an adapter reports about itself, in the terms of GPUAdapterInfo.
struct AdapterDescription {
  std::string backend;
  std::string vendor;
  std::string architecture;
  std::string device;
  std::string description;
  // A software adapter, which renders on the CPU: SwiftShader, on an
  // emulator without GPU acceleration.
  bool isFallbackAdapter = false;
};

inline AdapterDescription describeAdapter(const wgpu::Adapter &adapter) {
  wgpu::AdapterInfo info;
  adapter.GetInfo(&info);
  AdapterDescription result;
  result.backend = backendTypeName(info.backendType);
  result.vendor = toString(info.vendor);
  result.architecture = toString(info.architecture);
  result.device = toString(info.device);
  result.description = toString(info.description);
  result.isFallbackAdapter = info.adapterType == wgpu::AdapterType::CPU;
  return result;
}

// Dawn's own Imagination test (gpu_info::IsImgTec): the PCI vendor ID of
// Imagination Technologies, whose PowerVR GPUs ship in the Pixel 10 and 11.
inline bool isImagination(const wgpu::Adapter &adapter) {
  wgpu::AdapterInfo info;
  adapter.GetInfo(&info);
  constexpr uint32_t kVendorIDImagination = 0x1010;
  return info.vendorID == kVendorIDImagination;
}

// The backend Skia renders with: Metal on Apple, Vulkan on Android.
#ifdef __APPLE__
constexpr auto kPlatformBackendType = wgpu::BackendType::Metal;
#elif __ANDROID__
constexpr auto kPlatformBackendType = wgpu::BackendType::Vulkan;
#endif

// Why no adapter was found, for the error raised to JS: every adapter Dawn
// can see on any backend and at the compatibility feature level, so that the
// message tells a device without Vulkan apart from one whose only adapters
// are on another backend, followed by what Dawn reported while dropping
// adapters (see InstanceWarnings), which says why a driver is missing from
// that list. The Null backend is left out: it is Dawn's no-op backend for its
// own tests, never a GPU, and listed alone it read as if Dawn had found one
// (#4488). The Dawn build no longer includes it (see
// scripts/dawn-configuration.ts); this covers binaries that still do. On
// Android it names v2, which renders with OpenGL ES on such devices.
inline std::string describeMissingAdapter(dawn::native::Instance *instance) {
  std::string message = "React Native Skia renders with ";
  message += backendTypeName(kPlatformBackendType);
#ifdef __ANDROID__
  message += " (Vulkan 1.1 or later)";
#endif
  message += " and found no GPU adapter meeting the WebGPU core or "
             "compatibility requirements on this device.";
  wgpu::RequestAdapterOptions options;
  options.featureLevel = wgpu::FeatureLevel::Compatibility;
  std::string found;
  for (const auto &adapter : instance->EnumerateAdapters(&options)) {
    wgpu::Adapter wgpuAdapter = adapter.Get();
    wgpu::AdapterInfo backendInfo;
    wgpuAdapter.GetInfo(&backendInfo);
    if (backendInfo.backendType == wgpu::BackendType::Null) {
      continue;
    }
    auto info = describeAdapter(wgpuAdapter);
    found += " [" + info.backend + ": " + info.device;
    if (!info.description.empty()) {
      found += ", " + info.description;
    }
    found += "]";
  }
  if (found.empty()) {
    message += " Dawn found no GPU adapter on any backend.";
  } else {
    message += " Adapters found:" + found;
  }
  // After the enumeration above, so that a reason Dawn only reports there is
  // included too.
  auto warnings = InstanceWarnings::get().messages();
  if (!warnings.empty()) {
    message += " Dawn reported:";
    for (const auto &warning : warnings) {
      message += " [" + warning + "]";
    }
  }
#ifdef __ANDROID__
  message += " v2 (react-native-skia@2) renders with OpenGL ES on devices "
             "without Vulkan.";
#endif
  return message;
}

// The level as Dawn's adapter request names it.
inline wgpu::FeatureLevel toWGPUFeatureLevel(RNSkia::FeatureLevel level) {
  switch (level) {
  case RNSkia::FeatureLevel::Core:
    return wgpu::FeatureLevel::Core;
  case RNSkia::FeatureLevel::Compatibility:
    return wgpu::FeatureLevel::Compatibility;
  }
  return wgpu::FeatureLevel::Core;
}

// The best adapter on the platform backend (Metal on Apple, Vulkan on
// Android) at the given feature level, sorted by adapter type (DiscreteGPU >
// IntegratedGPU > CPU), or nullopt when Dawn has none there.
inline std::optional<dawn::native::Adapter>
findPlatformAdapter(dawn::native::Instance *instance,
                    RNSkia::FeatureLevel level) {
  constexpr auto kDefaultBackendType = kPlatformBackendType;

  wgpu::RequestAdapterOptions options;
  options.backendType = kDefaultBackendType;
  options.featureLevel = toWGPUFeatureLevel(level);

  std::vector<dawn::native::Adapter> adapters =
      instance->EnumerateAdapters(&options);

  std::sort(adapters.begin(), adapters.end(),
            [](dawn::native::Adapter a, dawn::native::Adapter b) {
              wgpu::Adapter wgpuA = a.Get();
              wgpu::Adapter wgpuB = b.Get();
              wgpu::AdapterInfo infoA;
              wgpu::AdapterInfo infoB;
              wgpuA.GetInfo(&infoA);
              wgpuB.GetInfo(&infoB);
              return std::tuple(infoA.adapterType, infoA.backendType) <
                     std::tuple(infoB.adapterType, infoB.backendType);
            });

  for (const auto &adapter : adapters) {
    wgpu::Adapter wgpuAdapter = adapter.Get();
    wgpu::AdapterInfo props;
    wgpuAdapter.GetInfo(&props);
    if (kDefaultBackendType == props.backendType) {
      return adapter;
    }
  }

  return std::nullopt;
}

// The adapter Skia renders on, and the WebGPU feature level it was found
// at. A device created from a compatibility adapter runs at the
// compatibility level.
struct MatchedAdapter {
  dawn::native::Adapter adapter;
  RNSkia::FeatureLevel featureLevel;
};

// The best adapter at the WebGPU core feature level and, only on a device
// that has none, the best one at the compatibility level (see
// RNSkia::FeatureLevel). Throws std::runtime_error, with a message
// describing the device, when there is none at either level.
inline MatchedAdapter getMatchedAdapter(dawn::native::Instance *instance) {
  auto chosen = RNSkia::chooseAdapter<dawn::native::Adapter>(
      [instance](RNSkia::FeatureLevel level) {
        return findPlatformAdapter(instance, level);
      });
  if (!chosen) {
    throw std::runtime_error(describeMissingAdapter(instance));
  }
  return {chosen->first, chosen->second};
}

// The limits a device at `level` requires of its adapter, or nullopt for
// none. A core device requires none and its adapter's limits are not read,
// so that it is requested exactly as before the compatibility level was
// tried. A compatibility device requires everything its adapter supports, as
// Chrome's Graphite device does (DawnSharedContext::Initialize): the level's
// defaults are lower than what Dawn and Graphite expect of a device (4
// color attachments, while Dawn's own MSAA expand-resolve pipeline declares
// 8 targets and fails validation on such a device).
inline std::optional<wgpu::Limits>
requiredDeviceLimits(const wgpu::Adapter &adapter, RNSkia::FeatureLevel level) {
  if (level != RNSkia::FeatureLevel::Compatibility) {
    return std::nullopt;
  }
  wgpu::Limits supported{};
  if (adapter.GetLimits(&supported) != wgpu::Status::Success) {
    RNSkia::RNSkLogger::logToConsole(
        "Could not read the GPU adapter's limits; the device keeps the "
        "defaults of the WebGPU compatibility feature level.");
    return std::nullopt;
  }
  return supported;
}

// Where requestDevice() reports what becomes of the device. A loss after
// creation (a driver reset, the GPU out of memory, a device-level error)
// goes to onLost with Dawn's reason and message, on whichever thread Dawn
// detects it: possibly inside a call on the device itself, on the calling
// thread. A creation failure leaves Dawn's message in creationFailure, for
// the caller of requestDevice(): that callback runs inside CreateDevice, on
// the calling thread. The listener must outlive the device.
struct DeviceLostListener {
  std::function<void(wgpu::DeviceLostReason reason, const std::string &message)>
      onLost;
  std::string creationFailure;
};

// The name WebGPU gives a loss reason (GPUDeviceLostReason, lower case).
inline const char *deviceLostReasonName(wgpu::DeviceLostReason reason) {
  switch (reason) {
  case wgpu::DeviceLostReason::Destroyed:
    return "destroyed";
  case wgpu::DeviceLostReason::FailedCreation:
    return "failed-creation";
  case wgpu::DeviceLostReason::CallbackCancelled:
    return "callback-cancelled";
  default:
    return "unknown";
  }
}

// The name WebGPU gives the type of an error (the GPUErrorFilter of its
// scope, and "unknown" for what has none).
inline const char *errorTypeName(wgpu::ErrorType type) {
  switch (type) {
  case wgpu::ErrorType::Validation:
    return "validation";
  case wgpu::ErrorType::OutOfMemory:
    return "out-of-memory";
  case wgpu::ErrorType::Internal:
    return "internal";
  default:
    return "unknown";
  }
}

// Create a Dawn device from the given adapter, at the feature level the
// adapter was found at (see getMatchedAdapter), with the requested features.
// Features not supported by the adapter are silently skipped. The device's
// loss is reported to `listener` (see DeviceLostListener), or only logged
// without one (a secondary device). Neither takes the process down: a lost
// device fails its later operations, which the callers handle.
//
// A release build skips Dawn's validation on the device, unless `validate`
// asks for it: the device that replaces a lost one is validated, so that a
// texture or buffer made on the lost device and used again is refused with
// an error rather than reaching the driver (see DawnContext).
inline wgpu::Device
requestDevice(dawn::native::Adapter &nativeAdapter,
              RNSkia::FeatureLevel featureLevel,
              const std::vector<wgpu::FeatureName> &requestedFeatures,
              DeviceLostListener *listener, bool validate = false) {
  wgpu::Adapter adapter = nativeAdapter.Get();

  // Filter to only features the adapter supports.
  // Dawn's Vulkan backend accepts at most one shared-fence feature per device
  // (SyncFD, VkSemaphoreOpaqueFD or VkSemaphoreZirconHandle) and fails device
  // creation otherwise. Some drivers (Samsung Xclipse, the Android emulator)
  // advertise several, so keep only the first supported one in request order.
  std::vector<wgpu::FeatureName> features;
  bool hasVulkanSharedFence = false;
  for (auto feature : requestedFeatures) {
    if (!adapter.HasFeature(feature)) {
      continue;
    }
    const bool isVulkanSharedFence =
        feature == wgpu::FeatureName::SharedFenceSyncFD ||
        feature == wgpu::FeatureName::SharedFenceVkSemaphoreOpaqueFD ||
        feature == wgpu::FeatureName::SharedFenceVkSemaphoreZirconHandle;
    if (isVulkanSharedFence) {
      if (hasVulkanSharedFence) {
        continue;
      }
      hasVulkanSharedFence = true;
    }
    features.push_back(feature);
  }

  std::vector<const char *> toggles = {
      "disable_lazy_clear_for_mapped_at_creation_buffer",
      "allow_unsafe_apis",
#if !defined(__ANDROID__)
      // Not on Android: with robustness disabled, Qualcomm's shader compiler
      // (libllvm-qgl, CreateQGLCProgram) segfaults inside
      // vkCreateGraphicsPipelines while Dawn builds some Graphite render
      // pipelines (Adreno 740, driver 3df4c357f0). It is not yet known whether
      // the driver or the SPIR-V Tint emits without robustness is at fault.
      // Robustness only adds bounds checks to shader buffer and texture
      // accesses; Chrome ships WebGPU with it on.
      "disable_robustness",
#endif
#if defined(__ANDROID__)
      // One VkPipelineCache per device, as Chrome configures Dawn on every
      // Vulkan device. Without it Dawn creates a VkPipelineCache for each
      // pipeline it compiles, serializes it (for a blob cache this device
      // does not have) and destroys it, on each of its worker threads at
      // once: that destructor is where the Imagination PowerVR driver
      // (MediaTek mt6855) segfaults while Graphite compiles its pipelines
      // (#4340). With one cache the only vkDestroyPipelineCache runs at
      // device teardown, and pipelines that share binaries compile faster.
      // The blob cache keeps it across launches, from PerformIdleTasks (see
      // RNSkPipelineWarmup::storePipelineCache).
      "vulkan_monolithic_pipeline_cache",
#endif
#ifdef __APPLE__
      // iOS refuses GPU work from an app in the background, and Dawn loses
      // the device over a refused command buffer (#4290). With this toggle
      // Dawn holds the commits while the app is in the background, from the
      // application's own notifications, and commits them when it comes back:
      // nothing is lost, nothing is refused. Dawn applies it on iOS and tvOS
      // only, and a Dawn built without the patch drops the name. See scripts/dawn-patches.
      "metal_suspend_submissions_in_background",
#endif
  };
#if defined(NDEBUG)
  if (!validate) {
    toggles.push_back("skip_validation");
  }
#else
  (void)validate;
#endif
#ifdef __ANDROID__
  // Dawn checks an imported AHardwareBuffer's allocation size against the
  // VkImage it binds to, and some drivers report that size wrong: Dawn skips
  // the check itself on Samsung, Qualcomm and Huawei, and the emulator
  // (gfxstream, on SwiftShader or the host GPU) reports 0 for every buffer
  // (#4508). A failed check is an internal error, which Dawn turns into a
  // device loss: nothing renders for the rest of the process. Skip it on all
  // of Android, as Chromium (https://crbug.com/377935752) and
  // react-native-webgpu do on the devices they create.
  toggles.push_back("ignore_imported_ahardwarebuffer_vulkan_image_size");
#endif
  wgpu::DawnTogglesDescriptor togglesDesc;
  togglesDesc.enabledToggleCount = toggles.size();
  togglesDesc.enabledToggles = toggles.data();
#if defined(TARGET_OS_SIMULATOR) && TARGET_OS_SIMULATOR
  // The iOS Simulator only advertises MTLFeatureSet_iOS_GPUFamily2, so Dawn
  // defaults disable_base_instance/disable_base_vertex on and then rejects
  // every draw with a non-zero firstInstance or baseVertex, which Graphite
  // emits routinely. The simulator forwards Metal calls to the host GPU,
  // which does support base vertex/instance drawing, so force the toggles
  // off. Device builds are unaffected: Graphite-capable iPhones and iPads
  // are all GPUFamily3+. (Same override as react-native-webgpu; see
  // https://issues.chromium.org/issues/42241591.)
  static constexpr const char *kDisabledToggles[] = {"disable_base_instance",
                                                     "disable_base_vertex"};
  togglesDesc.disabledToggleCount = std::size(kDisabledToggles);
  togglesDesc.disabledToggles = kDisabledToggles;
#endif

  wgpu::DeviceDescriptor desc;
  desc.requiredFeatureCount = features.size();
  desc.requiredFeatures = features.data();
  desc.nextInChain = &togglesDesc;
  // Dawn's blob cache, on disk once the platform gave it a directory (see
  // DawnContext::setCacheDirectory): the shaders Dawn translated, and on
  // Vulkan its pipeline cache, found again by the next process. The same
  // cache as React Native WebGPU's, chained in front of the toggles and
  // alive for the RequestDevice call below, like them.
  WGPUDawnCacheDeviceDescriptor blobCache =
      WGPU_DAWN_CACHE_DEVICE_DESCRIPTOR_INIT;
  rnwgpu::DawnBlobCache::chain(desc, blobCache);

  // At the compatibility level, the adapter's limits instead of the level's
  // defaults; alive for the CreateDevice call below.
  auto requiredLimits = requiredDeviceLimits(adapter, featureLevel);
  if (requiredLimits) {
    desc.requiredLimits = &*requiredLimits;
  }

  // Destroyed is the context tearing the device down on purpose, and
  // CallbackCancelled the instance going away: neither is a loss.
  desc.SetDeviceLostCallback(
      wgpu::CallbackMode::AllowSpontaneous,
      [](const wgpu::Device &, wgpu::DeviceLostReason reason,
         wgpu::StringView message, DeviceLostListener *listener) {
        switch (reason) {
        case wgpu::DeviceLostReason::Destroyed:
        case wgpu::DeviceLostReason::CallbackCancelled:
          return;
        case wgpu::DeviceLostReason::FailedCreation:
          if (listener != nullptr) {
            listener->creationFailure = toString(message);
          }
          return;
        default:
          if (listener != nullptr && listener->onLost) {
            listener->onLost(reason, toString(message));
          } else {
            RNSkia::RNSkLogger::logToConsole("Device lost: " +
                                             toString(message));
          }
          return;
        }
      },
      listener);
  // On whichever thread Dawn detects the error, possibly inside a call on
  // the device: logged, and kept for JS to read (Skia.getGpuErrors()).
  desc.SetUncapturedErrorCallback(
      [](const wgpu::Device &, wgpu::ErrorType type, wgpu::StringView message) {
        RNSkia::RNSkLogger::logToConsole("Device error: " + toString(message));
        RNSkia::RNSkGpuErrors::report(errorTypeName(type),
                                      std::string_view(message));
      });

  return wgpu::Device::Acquire(nativeAdapter.CreateDevice(&desc));
}

// `listener` is told of the primary device's loss (see DeviceLostListener)
// and must outlive the device. `validate` is passed on to requestDevice().
inline skgpu::graphite::DawnBackendContext
createDawnBackendContext(dawn::native::Instance *instance,
                         DeviceLostListener *listener, bool validate = false) {

  auto matched = getMatchedAdapter(instance);
  wgpu::Adapter adapter = matched.adapter.Get();

  // Log selected adapter info
  auto adapterInfo = describeAdapter(adapter);
  RNSkia::RNSkLogger::logToConsole(
      "Selected Dawn adapter - Backend: %s, Device: %s, Description: %s, "
      "Feature level: %s",
      adapterInfo.backend.c_str(), adapterInfo.device.c_str(),
      adapterInfo.description.c_str(),
      RNSkia::featureLevelName(matched.featureLevel));

  // Primary device features — request everything Skia/Graphite can use
  std::vector<wgpu::FeatureName> features = {
#if !defined(__ANDROID__)
      // Not on Android: Dawn creates its Vulkan swapchain images without
      // VK_IMAGE_CREATE_MULTISAMPLED_RENDER_TO_SINGLE_SAMPLED_BIT_EXT, so every
      // MSAA pass Graphite draws onto the window with this feature violates
      // VUID-VkFramebufferCreateInfo-samples-06881 (confirmed with the
      // validation layers on a Pixel 8). Mali tolerates it; Adreno crashes in
      // vkCreateFramebuffer (#4158). Without the feature Graphite renders
      // through a transient MSAA attachment and resolves, the same path as on
      // GPUs without the extension. Re-enable once Dawn creates swapchains
      // with the flag or reports which textures cannot take an implicit
      // sample count: https://issues.chromium.org/issues/571594984
      wgpu::FeatureName::MSAARenderToSingleSampled,
#endif
      wgpu::FeatureName::TransientAttachments,
      wgpu::FeatureName::Unorm16TextureFormats,
      wgpu::FeatureName::DualSourceBlending,
      wgpu::FeatureName::FramebufferFetch,
      wgpu::FeatureName::BufferMapExtendedUsages,
      wgpu::FeatureName::TextureCompressionETC2,
      wgpu::FeatureName::TextureCompressionBC,
      wgpu::FeatureName::BGRA8UnormStorage,
      wgpu::FeatureName::DawnLoadResolveTexture,
      wgpu::FeatureName::DawnPartialLoadResolveTexture,
      wgpu::FeatureName::TimestampQuery,
      wgpu::FeatureName::DawnTexelCopyBufferRowAlignment,
      wgpu::FeatureName::ImplicitDeviceSynchronization,
#ifdef __APPLE__
      wgpu::FeatureName::SharedTextureMemoryIOSurface,
      // Required to call SharedTextureMemory::EndAccess on Metal (it exports a
      // MTLSharedEvent fence). importExternalTexture /
      // importSharedTextureMemory end the access window after submit; without
      // this EndAccess errors with "Required feature
      // (SharedFenceMTLSharedEvent) is missing". Safe here because we always
      // queue.submit() before EndAccess (the secondary device omits it on
      // purpose; its camera path doesn't commit first).
      wgpu::FeatureName::SharedFenceMTLSharedEvent,
      wgpu::FeatureName::DawnMultiPlanarFormats,
      wgpu::FeatureName::MultiPlanarFormatP010,
      wgpu::FeatureName::MultiPlanarFormatP210,
      wgpu::FeatureName::MultiPlanarFormatExtendedUsages,
#else
      wgpu::FeatureName::SharedTextureMemoryAHardwareBuffer,
      // Vulkan equivalent of the above: EndAccess exports a sync-fd fence.
      // Only one of these is enabled (see requestDevice). SyncFD comes first
      // because AHardwareBuffer interop is sync-fd based; OpaqueFD is a
      // fallback for drivers that do not advertise sync-fd semaphores.
      wgpu::FeatureName::SharedFenceSyncFD,
      wgpu::FeatureName::SharedFenceVkSemaphoreOpaqueFD,
      // Video and camera frames are YUV AHardwareBuffers. Dawn imports them
      // as OpaqueYCbCrAndroid textures, a format it only accepts on a device
      // with one of its two YCbCr features, and react-native-webgpu samples
      // them as external textures (importExternalTexture,
      // copyExternalImageToTexture), which needs this one in particular.
      // Without it, importing a frame on the shared device fails with
      // "Unsupported texture format TextureFormat::OpaqueYCbCrAndroid".
      // Experimental in Dawn, hence the allow_unsafe_apis instance toggle.
      wgpu::FeatureName::OpaqueYCbCrAndroidForExternalTexture,
#endif
  };
#ifdef __ANDROID__
  // Not on Imagination: with transient attachments, a frame whose recording
  // holds an MSAA pass presents nothing on the PowerVR driver (Pixel 11,
  // driver 25.3@6908880), whether the pass resolves into the window or into
  // a layer, while the same pass on an offscreen surface works and no error
  // is reported (#4371). It surfaced when #4177 stopped requesting
  // MSAARenderToSingleSampled on Android. Without the feature, and because
  // Dawn's Vulkan backend never advertises DawnPartialLoadResolveTexture,
  // Graphite takes its emulated load/store resolve (DawnCaps
  // fEmulateLoadStoreResolve): the MSAA texture gets real memory and
  // TextureBinding usage, the resolve is a draw, 4x MSAA stays on.
  //
  // Stopgap. Revisit it when:
  // - Dawn stops advertising TransientAttachments on ImgTec itself
  //   (PhysicalDeviceVk.cpp, IsImgTec), which makes this redundant;
  // - MSAARenderToSingleSampled is requested on Android again
  //   (https://issues.chromium.org/issues/571594984), which makes it moot;
  // - a Skia bump changes the fEmulateLoadStoreResolve condition in
  //   DawnCaps, or Dawn's Vulkan backend starts advertising
  //   DawnPartialLoadResolveTexture: PowerVR would then move to a plain
  //   MSAA texture with a native resolve, untested there.
  // Verify any change with the Issue 4371 diagnostics screen on a Pixel
  // 10 or 11 with this block disabled; a driver fix shows up there, not in
  // any log.
  if (isImagination(adapter)) {
    std::erase(features, wgpu::FeatureName::TransientAttachments);
  }
#endif

  wgpu::Device device = requestDevice(matched.adapter, matched.featureLevel,
                                      features, listener, validate);
  if (!device) {
    std::string error =
        "React Native Skia could not create a GPU device on the " +
        adapterInfo.backend + " adapter " + adapterInfo.device + " (" +
        adapterInfo.description + ") at the WebGPU " +
        RNSkia::featureLevelName(matched.featureLevel) + " feature level.";
    if (listener != nullptr && !listener->creationFailure.empty()) {
      error += " Reason: " + listener->creationFailure;
    }
    throw std::runtime_error(error);
  }

  skgpu::graphite::DawnBackendContext backendContext;
  backendContext.fInstance = wgpu::Instance(instance->Get());
  backendContext.fDevice = device;
  backendContext.fQueue = device.GetQueue();

  return backendContext;
}

} // namespace DawnUtils
