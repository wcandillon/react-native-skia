#include "RNSkWindowSurface.h"

#include <algorithm>
#include <exception>
#include <unordered_map>
#include <utility>
#include <vector>

#include "RNDawnContext.h"
#include "RNDawnUtils.h"
#include "RNSkGpuActivity.h"
#include "utils/RNSkLog.h"

#ifdef __APPLE__
#include "dawn/native/MetalBackend.h"
#endif

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdocumentation"

#include "include/core/SkSurface.h"
#include "include/gpu/graphite/BackendTexture.h"
#include "include/gpu/graphite/Surface.h"
#include "include/gpu/graphite/dawn/DawnGraphiteTypes.h"
#include "include/gpu/graphite/dawn/DawnTypes.h"

#pragma clang diagnostic pop

namespace RNSkia {

namespace {

// The windows alive, so that every surface made on a lost GPU device can be
// let go of at once before the device is destroyed (see
// RNSkWindowSurface::retireReplacedDevice). The mutex guards the list, and
// is held for the whole sweep over it, so that no window goes away under
// the sweep (see the class comment on locks).
std::mutex &windowsMutex() {
  static std::mutex mutex;
  return mutex;
}

std::vector<RNSkWindowSurface *> &windows() {
  static std::vector<RNSkWindowSurface *> list;
  return list;
}

/**
 A window no view holds (see RNSkWindowSurface::park): its Dawn surface, kept
 configured, and what it takes to give the native handle back.
 */
struct ParkedWindow {
  wgpu::Device device;
  uint64_t generation = 0;
  wgpu::Surface surface;
  void *nativeHandle = nullptr;
  RNSkWindowSurface::Releaser releaser;
  int width = 0;
  int height = 0;
  wgpu::TextureFormat format = wgpu::TextureFormat::Undefined;
  wgpu::TextureUsage usage = wgpu::TextureUsage::RenderAttachment;
  SkColorType colorType = kUnknown_SkColorType;
  bool useP3ColorSpace = false;
};

// The parked windows by token, under the mutex of the list of windows: the
// sweep that lets go of the surfaces of a lost device covers them too (see
// releaseSurfacesOn). Never destroyed: a window may be parked while the
// process exits.
std::unordered_map<uint64_t, ParkedWindow> &parkedWindows() {
  static auto *parked = new std::unordered_map<uint64_t, ParkedWindow>();
  return *parked;
}

} // namespace

RNSkWindowSurface::RNSkWindowSurface() {
  std::lock_guard<std::mutex> lock(windowsMutex());
  windows().push_back(this);
}

RNSkWindowSurface::~RNSkWindowSurface() {
  // Out of the list before letting go of the surface: the destructor runs
  // wherever the last owner lets go of the window, and the list is swept on
  // the presenting thread (see releaseSurfacesOn).
  {
    std::lock_guard<std::mutex> lock(windowsMutex());
    auto &list = windows();
    list.erase(std::remove(list.begin(), list.end(), this), list.end());
  }
  detachNow();
}

void RNSkWindowSurface::attach(void *nativeHandle, int width, int height,
                               bool highBitDepth, bool useP3ColorSpace,
                               Releaser releaser) {
  RNSURFACE_ASSERT_THREAD(_presentingThread, "RNSkWindowSurface::attach");
  // The window held already, attached again (Apple's attachSurface, as the
  // bit depth or the color space changes), keeps what it shows. A layout
  // does not attach: it resizes the attached window (see resize).
  const bool showsFrame = _showsFrame && nativeHandle == _nativeHandle;
  // Not detach(): an abandon that lands while this runs (the platform taking
  // the window back as it attaches) must be kept for the detach posted
  // behind, not taken down here.
  releaseWindow();
  _showsFrame = showsFrame;
  _nativeHandle = nativeHandle;
  _releaser = std::move(releaser);
  // Called from the platform view (Java or Objective-C), where an exception
  // would take the process down: without a GPU (probed the first time the
  // GPU is asked for, see DawnContext::getGPUInfo) the window is given back
  // and the view stays blank.
  auto *context = DawnContext::tryGetInstance();
  if (context == nullptr) {
    releaseWindow();
    return;
  }
  _device = context->getWGPUDevice();
  _generation = DawnContext::generation();
  _surface = context->MakeWGPUSurface(nativeHandle);
  if (!_surface) {
    RNSkLogger::logToConsole("Could not create a surface over the window");
    releaseWindow();
    return;
  }
  _width = width;
  _height = height;
  _useP3ColorSpace = useP3ColorSpace;
  _format = DawnUtils::PreferredTextureFormat;
  _colorType = DawnUtils::PreferedColorType;
  if (highBitDepth) {
    if (surfaceSupportsFormat(DawnUtils::HighBitDepthTextureFormat)) {
      _format = DawnUtils::HighBitDepthTextureFormat;
      _colorType = DawnUtils::HighBitDepthColorType;
    } else {
      RNSkLogger::logToConsole(
          "High bit depth was requested but the surface does not support "
          "it, falling back to the 8-bit format");
    }
  }
  _usage = supportedSurfaceUsage();
  _needsConfigure = true;
  {
    std::lock_guard<std::mutex> infoLock(_targetInfoMutex);
    _hasPendingSize = false;
  }
  updateTargetInfo();
  requestRedraw();
}

void RNSkWindowSurface::resize(int width, int height) {
  {
    std::lock_guard<std::mutex> lock(_targetInfoMutex);
    if (!_hasTargetInfo) {
      return;
    }
    // What frames are recorded for from now. The window follows by its next
    // present (see takePendingSize).
    _targetInfo.width = width;
    _targetInfo.height = height;
    // The platform laid the view out at this size first: with that layout's
    // density (see setLayoutSize).
    _targetInfo.pixelDensity = _layoutPixelDensity;
    _pendingWidth = width;
    _pendingHeight = height;
    _hasPendingSize = true;
  }
  requestRedraw();
}

void RNSkWindowSurface::detach() {
  RNSURFACE_ASSERT_THREAD(_presentingThread, "RNSkWindowSurface::detach");
  detachNow();
}

void RNSkWindowSurface::detach(void *nativeHandle) {
  RNSURFACE_ASSERT_THREAD(_presentingThread, "RNSkWindowSurface::detach");
  if (nativeHandle != nullptr && nativeHandle == _nativeHandle) {
    detachNow();
  }
}

void RNSkWindowSurface::detachNow() {
  releaseWindow();
  // The window the platform took back is let go of now (see abandon). Only
  // here, not in attach(): an abandon is always followed by this detach,
  // and an attach for another window comes behind it.
  _abandoned.store(false, std::memory_order_release);
}

uint64_t RNSkWindowSurface::park() {
  RNSURFACE_ASSERT_THREAD(_presentingThread, "RNSkWindowSurface::park");
  // Only a window another view can draw onto as it is: configured, at the
  // size the view has, with nothing of this view left to present.
  if (!_surface || _nativeHandle == nullptr || _needsConfigure ||
      !_showsFrame || _presentDeferred ||
      _abandoned.load(std::memory_order_acquire) ||
      DawnContext::isDeviceLost() || _generation != DawnContext::generation()) {
    return 0;
  }
  {
    std::lock_guard<std::mutex> infoLock(_targetInfoMutex);
    if (_hasPendingSize &&
        (_pendingWidth != _width || _pendingHeight != _height)) {
      return 0;
    }
  }
  if (!presentClear()) {
    return 0;
  }
  ParkedWindow parked;
  parked.device = std::move(_device);
  parked.generation = _generation;
  parked.surface = std::move(_surface);
  parked.nativeHandle = _nativeHandle;
  parked.releaser = std::move(_releaser);
  parked.width = _width;
  parked.height = _height;
  parked.format = _format;
  parked.usage = _usage;
  parked.colorType = _colorType;
  parked.useP3ColorSpace = _useP3ColorSpace;
  // What releaseWindow() does, but for giving the handle back.
  _device = nullptr;
  _surface = nullptr;
  _hasPresentedWork = false;
  {
    std::lock_guard<std::mutex> infoLock(_targetInfoMutex);
    _hasPendingSize = false;
  }
  _generation = 0;
  updateTargetInfo();
  _releaser = nullptr;
  _nativeHandle = nullptr;
  _showsFrame = false;
  static uint64_t lastToken = 0;
  std::lock_guard<std::mutex> lock(windowsMutex());
  const auto token = ++lastToken;
  parkedWindows().emplace(token, std::move(parked));
  return token;
}

bool RNSkWindowSurface::adopt(uint64_t token, int width, int height) {
  RNSURFACE_ASSERT_THREAD(_presentingThread, "RNSkWindowSurface::adopt");
  ParkedWindow parked;
  {
    std::lock_guard<std::mutex> lock(windowsMutex());
    auto &all = parkedWindows();
    auto it = all.find(token);
    if (it == all.end()) {
      return false;
    }
    parked = std::move(it->second);
    all.erase(it);
  }
  // The surface is null once its device was lost and replaced (see
  // releaseSurfacesOn): the window is then a new one for the device in use.
  if (!parked.surface || parked.generation != DawnContext::generation() ||
      DawnContext::isDeviceLost() || parked.width != width ||
      parked.height != height) {
    parked.surface = nullptr;
    attach(parked.nativeHandle, width, height,
           parked.colorType == DawnUtils::HighBitDepthColorType,
           parked.useP3ColorSpace, std::move(parked.releaser));
    return true;
  }
  releaseWindow();
  _device = std::move(parked.device);
  _generation = parked.generation;
  _surface = std::move(parked.surface);
  _nativeHandle = parked.nativeHandle;
  _releaser = std::move(parked.releaser);
  _width = parked.width;
  _height = parked.height;
  _format = parked.format;
  _usage = parked.usage;
  _colorType = parked.colorType;
  _useP3ColorSpace = parked.useP3ColorSpace;
  // The swapchain is the one the window was parked with.
  _needsConfigure = false;
  updateTargetInfo();
  requestRedraw();
  return true;
}

void RNSkWindowSurface::releaseParked(uint64_t token) {
  ParkedWindow parked;
  {
    std::lock_guard<std::mutex> lock(windowsMutex());
    auto &all = parkedWindows();
    auto it = all.find(token);
    if (it == all.end()) {
      return;
    }
    parked = std::move(it->second);
    all.erase(it);
  }
  // The surface goes before the window it draws into.
  parked.surface = nullptr;
  if (parked.releaser && parked.nativeHandle != nullptr) {
    parked.releaser(parked.nativeHandle);
  }
}

bool RNSkWindowSurface::presentClear() {
  RNSkGpuActivity::Scope activity;
  wgpu::SurfaceTexture surfaceTexture;
  _surface.GetCurrentTexture(&surfaceTexture);
  auto texture = surfaceTexture.texture;
  if (!texture) {
    return false;
  }
  auto *recorder = presentRecorder();
  if (recorder == nullptr) {
    return false;
  }
  auto backendTex = skgpu::graphite::BackendTextures::MakeDawn(texture.Get());
  SkSurfaceProps surfaceProps;
  auto surface = SkSurfaces::WrapBackendTexture(
      recorder, backendTex, _colorType,
      DawnUtils::viewColorSpace(_useP3ColorSpace), &surfaceProps);
  if (!surface) {
    return false;
  }
  surface->getCanvas()->clear(SK_ColorTRANSPARENT);
  DawnContext::getInstance().submitRecording(recorder);
  _surface.Present();
  return true;
}

void RNSkWindowSurface::releaseWindow() {
  // The surface goes before the window it draws into, and with it the frame
  // it held. The next window has presented nothing yet.
  _surface = nullptr;
  _presentDeferred = false;
  _hasPresentedWork = false;
  _needsConfigure = false;
  {
    std::lock_guard<std::mutex> infoLock(_targetInfoMutex);
    _hasPendingSize = false;
    // The handle is still here for its releaser, but there is no longer a
    // drawing target. Keep the layout and the last granted format.
    _hasTargetInfo = false;
  }
  _generation = 0;
  if (_releaser && _nativeHandle != nullptr) {
    _releaser(_nativeHandle);
  }
  _releaser = nullptr;
  _nativeHandle = nullptr;
  _showsFrame = false;
}

void RNSkWindowSurface::abandon() {
  _abandoned.store(true, std::memory_order_release);
}

bool RNSkWindowSurface::isAttached() {
  RNSURFACE_ASSERT_THREAD(_presentingThread, "RNSkWindowSurface::isAttached");
  return _nativeHandle != nullptr;
}

bool RNSkWindowSurface::showsFrame() {
  RNSURFACE_ASSERT_THREAD(_presentingThread, "RNSkWindowSurface::showsFrame");
  return _showsFrame;
}

bool RNSkWindowSurface::isPreviousWorkDone() {
  RNSURFACE_ASSERT_THREAD(_presentingThread,
                          "RNSkWindowSurface::isPreviousWorkDone");
  if (!_hasPresentedWork) {
    return true;
  }
  auto *context = DawnContext::tryGetInstance();
  if (context != nullptr &&
      !context->isDone(_presentedWork, _presentedWorkGeneration)) {
    return false;
  }
  _hasPresentedWork = false;
  return true;
}

bool RNSkWindowSurface::hasDeferredPresent() {
  RNSURFACE_ASSERT_THREAD(_presentingThread,
                          "RNSkWindowSurface::hasDeferredPresent");
  return _presentDeferred;
}

bool RNSkWindowSurface::presentDeferredFrame() {
  RNSURFACE_ASSERT_THREAD(_presentingThread,
                          "RNSkWindowSurface::presentDeferredFrame");
  if (!_presentDeferred) {
    return false;
  }
  _presentDeferred = false;
  // The window the platform took back gets nothing (see abandon), and a
  // device lost since has nothing to present with: the frame is lost with
  // either, and the view shows its last one again on what comes next. The
  // same once that device is replaced: the surface stays on the lost one,
  // where the frame is, until a present sweeps it (see
  // retireReplacedDevice), and presenting it would show nothing and count
  // as a frame shown.
  if (!_surface || _abandoned.load(std::memory_order_acquire) ||
      DawnContext::isDeviceLost() || _generation != DawnContext::generation()) {
    return false;
  }
  RNSkGpuActivity::Scope activity;
  presentNow();
  return true;
}

void RNSkWindowSurface::setLayoutSize(int width, int height) {
  std::lock_guard<std::mutex> lock(_targetInfoMutex);
  _layoutWidth = width;
  _layoutHeight = height;
}

void RNSkWindowSurface::setLayoutSize(int width, int height,
                                      float pixelDensity) {
  std::lock_guard<std::mutex> lock(_targetInfoMutex);
  _layoutWidth = width;
  _layoutHeight = height;
  _layoutPixelDensity = pixelDensity;
  // A window that already has this size takes the density now: no resize
  // will come for it (see updateTargetInfo).
  if (_hasTargetInfo && _targetInfo.width == width &&
      _targetInfo.height == height) {
    _targetInfo.pixelDensity = pixelDensity;
  }
}

bool RNSkWindowSurface::getPixelDensity(float *pixelDensity) {
  std::lock_guard<std::mutex> lock(_targetInfoMutex);
  // The one that goes with the window's size, until it has one.
  float density =
      _hasTargetInfo ? _targetInfo.pixelDensity : _layoutPixelDensity;
  if (density <= 0) {
    return false;
  }
  *pixelDensity = density;
  return true;
}

bool RNSkWindowSurface::getLayoutSize(int *width, int *height) {
  std::lock_guard<std::mutex> lock(_targetInfoMutex);
  if (_layoutWidth <= 0 || _layoutHeight <= 0) {
    return false;
  }
  *width = _layoutWidth;
  *height = _layoutHeight;
  return true;
}

int RNSkWindowSurface::getWidth() {
  std::lock_guard<std::mutex> lock(_targetInfoMutex);
  return _hasTargetInfo ? _targetInfo.width : 0;
}

int RNSkWindowSurface::getHeight() {
  std::lock_guard<std::mutex> lock(_targetInfoMutex);
  return _hasTargetInfo ? _targetInfo.height : 0;
}

void RNSkWindowSurface::setHighBitDepth(bool highBitDepth) {
  std::lock_guard<std::mutex> lock(_targetInfoMutex);
  _knownHighBitDepth = highBitDepth;
  _hasKnownHighBitDepth = true;
}

bool RNSkWindowSurface::getHighBitDepth(bool *highBitDepth) {
  std::lock_guard<std::mutex> lock(_targetInfoMutex);
  if (!_hasKnownHighBitDepth) {
    return false;
  }
  *highBitDepth = _knownHighBitDepth;
  return true;
}

void RNSkWindowSurface::setUseP3ColorSpace(bool useP3ColorSpace) {
  std::lock_guard<std::mutex> lock(_targetInfoMutex);
  _knownUseP3ColorSpace = useP3ColorSpace;
  _hasKnownUseP3ColorSpace = true;
}

bool RNSkWindowSurface::getUseP3ColorSpace(bool *useP3ColorSpace) {
  std::lock_guard<std::mutex> lock(_targetInfoMutex);
  if (!_hasKnownUseP3ColorSpace) {
    return false;
  }
  *useP3ColorSpace = _knownUseP3ColorSpace;
  return true;
}

bool RNSkWindowSurface::getTargetInfo(RNSkGraphiteTargetInfo *info) {
  std::lock_guard<std::mutex> lock(_targetInfoMutex);
  if (!_hasTargetInfo) {
    return false;
  }
  *info = _targetInfo;
  return true;
}

void RNSkWindowSurface::updateTargetInfo() {
  std::lock_guard<std::mutex> lock(_targetInfoMutex);
  // Kept while the surface is away for a device replacement (see
  // ensureDevice): the frames recorded meanwhile are for this window.
  if (_nativeHandle == nullptr) {
    _hasTargetInfo = false;
    return;
  }
  _targetInfo = describe();
  // A size resize() noted and no present has taken yet is what frames are
  // recorded for.
  if (_hasPendingSize) {
    _targetInfo.width = _pendingWidth;
    _targetInfo.height = _pendingHeight;
  }
  // The platform lays the view out before its window follows the new size:
  // the density of that layout goes with the size, rather than the one of
  // the layout the window had until now.
  _targetInfo.pixelDensity = _layoutPixelDensity;
  _hasTargetInfo = true;
  // What the surface granted, kept once the window is detached: it is what
  // the window comes back with.
  _knownHighBitDepth = _colorType == DawnUtils::HighBitDepthColorType;
  _hasKnownHighBitDepth = true;
  _knownUseP3ColorSpace = _useP3ColorSpace;
  _hasKnownUseP3ColorSpace = true;
}

RNSkGraphiteTargetInfo RNSkWindowSurface::describe() const {
  RNSkGraphiteTargetInfo info;
  info.width = _width;
  info.height = _height;
  info.colorType = _colorType;
  info.useP3ColorSpace = _useP3ColorSpace;
  info.textureInfo = getTextureInfo();
  return info;
}

skgpu::graphite::TextureInfo RNSkWindowSurface::getTextureInfo() const {
  return skgpu::graphite::TextureInfos::MakeDawn(
      skgpu::graphite::DawnTextureInfo(skgpu::graphite::SampleCount::k1,
                                       skgpu::Mipmapped::kNo, _format, _usage,
                                       wgpu::TextureAspect::All));
}

void RNSkWindowSurface::takePendingSize() {
  std::lock_guard<std::mutex> lock(_targetInfoMutex);
  if (!_hasPendingSize) {
    return;
  }
  _hasPendingSize = false;
  if (_pendingWidth == _width && _pendingHeight == _height) {
    return;
  }
  _width = _pendingWidth;
  _height = _pendingHeight;
  _needsConfigure = true;
}

void RNSkWindowSurface::configureIfNeeded() {
  if (!_needsConfigure) {
    return;
  }
  _needsConfigure = false;
  configureSurface();
}

void RNSkWindowSurface::configureSurface() {
  // The swapchain is made again: Dawn destroys the image the previous one
  // had acquired, and the frame whose present was deferred with it.
  _presentDeferred = false;
  wgpu::SurfaceConfiguration config;
  config.device = _device;
  config.format = _format;
  config.width = _width;
  config.height = _height;
  config.presentMode = wgpu::PresentMode::Fifo;
  config.usage = _usage;
#ifdef __APPLE__
  config.alphaMode = wgpu::CompositeAlphaMode::Premultiplied;
#endif
  // The colorspace of a CAMetalLayer is not set here: the platform view tags
  // the layer on the main thread as it makes it (see
  // apple/MetalLayerColorSpace.h), and makes it non-opaque for the alpha mode
  // above, so that nothing here changes the layer on the present thread.
  _surface.Configure(&config);
}

wgpu::TextureUsage RNSkWindowSurface::supportedSurfaceUsage() {
  wgpu::TextureUsage usage = wgpu::TextureUsage::RenderAttachment;
  wgpu::SurfaceCapabilities capabilities;
  if (_surface.GetCapabilities(_device.GetAdapter(), &capabilities) !=
      wgpu::Status::Success) {
    return usage;
  }
  for (auto extra :
       {wgpu::TextureUsage::TextureBinding, wgpu::TextureUsage::CopySrc}) {
    if ((capabilities.usages & extra) &&
        (DawnUtils::DefaultTargetUsage & extra)) {
      usage |= extra;
    }
  }
  return usage;
}

bool RNSkWindowSurface::surfaceSupportsFormat(wgpu::TextureFormat format) {
  wgpu::SurfaceCapabilities capabilities;
  if (_surface.GetCapabilities(_device.GetAdapter(), &capabilities) !=
      wgpu::Status::Success) {
    return false;
  }
  for (size_t i = 0; i < capabilities.formatCount; i++) {
    if (capabilities.formats[i] == format) {
      return true;
    }
  }
  return false;
}

RNSkWindowState RNSkWindowSurface::readState(RNSkGraphiteTargetInfo *info) {
  RNSURFACE_ASSERT_THREAD(_presentingThread, "RNSkWindowSurface::readState");
  // Whether a window is attached is its handle, not its description, which
  // detach() takes once more before it lets go of the window.
  if (_nativeHandle == nullptr) {
    return RNSkWindowState::kNone;
  }
  // A lost device (see DawnContext::isDeviceLost) takes no frame until it
  // is replaced: the view keeps its last one and the queue waits. A window
  // whose surface is away for the replacement (see ensureDevice) is ready:
  // presenting is what brings the surface back.
  if (DawnContext::isDeviceLost()) {
    return RNSkWindowState::kNoDevice;
  }
  if (_canPresent && !_canPresent()) {
    return RNSkWindowState::kCannotPresent;
  }
  if (info != nullptr) {
    std::lock_guard<std::mutex> infoLock(_targetInfoMutex);
    *info = _targetInfo;
  }
  return RNSkWindowState::kReady;
}

bool RNSkWindowSurface::isTarget(const RNSkGraphiteTargetInfo &target) {
  if (describe() == target) {
    return true;
  }
  // A frame for the size resize() noted: the window moves on to it now. A
  // frame for the size the window still has goes onto it as it is (above).
  takePendingSize();
  return describe() == target;
}

void RNSkWindowSurface::retireReplacedDevice() {
  const auto generation = _generation;
  if (generation == 0 || generation == DawnContext::generation()) {
    return;
  }
  auto *context = DawnContext::tryGetInstance();
  if (context == nullptr) {
    return;
  }
  // Once the sweep is through, no window holds a surface on that device:
  // a window attached meanwhile is configured on the device in use.
  releaseSurfacesOn(generation);
  context->destroyRetiredDevice(generation);
}

void RNSkWindowSurface::releaseSurfacesOn(uint64_t generation) {
  std::lock_guard<std::mutex> listLock(windowsMutex());
  for (auto *window : windows()) {
    if (window->_generation == generation) {
      window->_surface = nullptr;
      window->_presentDeferred = false;
      window->_hasPresentedWork = false;
      window->_generation = 0;
    }
  }
  // A parked window keeps its native handle: the view that takes it attaches
  // it again, on the device in use by then (see adopt).
  for (auto &[token, parked] : parkedWindows()) {
    if (parked.generation == generation) {
      parked.surface = nullptr;
      parked.device = nullptr;
      parked.generation = 0;
    }
  }
}

bool RNSkWindowSurface::ensureDevice() {
  const auto generation = DawnContext::generation();
  if (_surface) {
    // A surface on a device replaced since the sweep (see
    // retireReplacedDevice) is let go of on the next frame, not configured
    // on a device that is gone.
    return _generation == generation;
  }
  auto *context = DawnContext::tryGetInstance();
  if (context == nullptr) {
    return false;
  }
  _device = context->getWGPUDevice();
  _generation = generation;
  _surface = context->MakeWGPUSurface(_nativeHandle);
  if (!_surface) {
    RNSkLogger::logToConsole("Could not create a surface over the window");
    return false;
  }
  _usage = supportedSurfaceUsage();
  configureSurface();
  _needsConfigure = false;
  updateTargetInfo();
  return true;
}

skgpu::graphite::Recorder *RNSkWindowSurface::presentRecorder() {
  try {
    return DawnContext::getInstance().getRecorder();
  } catch (const std::exception &e) {
    RNSkLogger::logToConsole("Could not get a recorder to present with: %s",
                             e.what());
    return nullptr;
  }
}

bool RNSkWindowSurface::presentRecordings(
    const RNSkGraphiteTargetInfo &target,
    const std::vector<skgpu::graphite::Recording *> &recordings) {
  RNSURFACE_ASSERT_THREAD(_presentingThread,
                          "RNSkWindowSurface::presentRecordings");
  RNSkGpuActivity::Scope activity;
  retireReplacedDevice();
  // The device check first: it may configure the window again.
  if (!canPresent() || !ensureDevice() || !isTarget(target)) {
    return false;
  }
  // Before the window acquires an image: a frame it does not take holds
  // nothing.
  if (!takesFrame()) {
    return false;
  }
  configureIfNeeded();
  wgpu::SurfaceTexture surfaceTexture;
  _surface.GetCurrentTexture(&surfaceTexture);
  auto texture = surfaceTexture.texture;
  if (!texture) {
    return false;
  }
  auto *recorder = presentRecorder();
  if (recorder == nullptr) {
    return false;
  }
  // The surface only names the replay target; wrapping the swapchain texture
  // records nothing on the recorder.
  auto backendTex = skgpu::graphite::BackendTextures::MakeDawn(texture.Get());
  SkSurfaceProps surfaceProps;
  auto surface = SkSurfaces::WrapBackendTexture(
      recorder, backendTex, DawnUtils::viewColorSpace(_useP3ColorSpace),
      &surfaceProps);
  if (!surface) {
    return false;
  }
  // A recording Graphite rejects is logged there and dropped: it would be
  // rejected again on every frame, and the frames behind it would never come.
  DawnContext::getInstance().insertRecordings(recordings, surface.get());
  return presentTexture();
}

bool RNSkWindowSurface::presentImage(const RNSkGraphiteTargetInfo &target,
                                     const sk_sp<SkImage> &image) {
  RNSURFACE_ASSERT_THREAD(_presentingThread, "RNSkWindowSurface::presentImage");
  RNSkGpuActivity::Scope activity;
  retireReplacedDevice();
  if (!canPresent() || !ensureDevice() || !isTarget(target)) {
    return false;
  }
  // Before the window acquires an image: a frame it does not take holds
  // nothing.
  if (!takesFrame()) {
    return false;
  }
  configureIfNeeded();
  wgpu::SurfaceTexture surfaceTexture;
  _surface.GetCurrentTexture(&surfaceTexture);
  auto texture = surfaceTexture.texture;
  if (!texture) {
    return false;
  }
  auto *recorder = presentRecorder();
  if (recorder == nullptr) {
    return false;
  }
  auto backendTex = skgpu::graphite::BackendTextures::MakeDawn(texture.Get());
  SkSurfaceProps surfaceProps;
  auto surface = SkSurfaces::WrapBackendTexture(
      recorder, backendTex, _colorType,
      DawnUtils::viewColorSpace(_useP3ColorSpace), &surfaceProps);
  if (!surface) {
    return false;
  }
  drawOnto(surface->getCanvas(), image, surface->width(), surface->height());
  DawnContext::getInstance().submitRecording(recorder);
  return presentTexture();
}

bool RNSkWindowSurface::canPresent() {
  return readState(nullptr) == RNSkWindowState::kReady &&
         !_abandoned.load(std::memory_order_acquire);
}

bool RNSkWindowSurface::presentTexture() {
#ifdef __APPLE__
  dawn::native::metal::WaitForCommandsToBeScheduled(_device.Get());
#endif
  // The platform is taking the window back (see abandon, set before the
  // detach that clears it is posted, so always ahead of this check): the
  // frame is lost with it, and the device is kept. The recordings were
  // replayed all the same; the caller keeps them and replays them again onto
  // the next window (see presentRecordings).
  if (_abandoned.load(std::memory_order_acquire)) {
    return false;
  }
  // The GPU is still on the frame presented before: a present now would
  // wait for it, here, with every other canvas behind. The work is
  // submitted, so the GPU goes on to it without a pause; the present is
  // the view's to make once the GPU is done (see presentDeferredFrame). The
  // same for a present the view asked to defer (see deferNextPresent).
  if (_waitForPreviousWork ==
          rnsurface::FrameScheduler::WaitForPreviousWork::kBeforePresent &&
      (_deferNextPresent || !isPreviousWorkDone())) {
    _presentDeferred = true;
    return true;
  }
  presentNow();
  return true;
}

void RNSkWindowSurface::presentNow() {
  _surface.Present();
  _showsFrame = true;
  _presentCount++;
  if (_waitForPreviousWork ==
      rnsurface::FrameScheduler::WaitForPreviousWork::kNever) {
    return;
  }
  // Everything submitted so far, this frame's work included: what the fence
  // of its buffer waits for, and the next present for that fence.
  if (auto *context = DawnContext::tryGetInstance()) {
    _presentedWork = context->onSubmittedWorkDone(&_presentedWorkGeneration);
    _hasPresentedWork = true;
  }
}

} // namespace RNSkia
