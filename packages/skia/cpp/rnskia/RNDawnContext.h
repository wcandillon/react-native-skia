#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(__APPLE__)
#include <pthread.h>
#elif defined(__ANDROID__)
#include <pthread.h>
#endif

#include "RNDawnCapabilities.h"
#include "RNDawnUtils.h"
#include "RNImageProvider.h"
#include "RNSkGpuActivity.h"
#include "RNSkGpuBudgets.h"
#include "RNSkGraphiteTargetInfo.h"
#include "RNSkPipelineWarmup.h"
#include "RNSkRecordingOrder.h"
#include "RNSkThreadPool.h"
#include "rnwgpu/DawnBlobCache.h"
#include "rnwgpu/DawnEventPump.h"
#include "utils/RNSkLog.h"

#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/gpu/graphite/BackendTexture.h"
#include "include/gpu/graphite/Context.h"
#include "include/gpu/graphite/ContextOptions.h"
#include "include/gpu/graphite/GraphiteTypes.h"
#include "include/gpu/graphite/Image.h"
#include "include/gpu/graphite/Recorder.h"
#include "include/gpu/graphite/Recording.h"
#include "include/gpu/graphite/Surface.h"
#include "include/gpu/graphite/dawn/DawnBackendContext.h"
#include "include/gpu/graphite/dawn/DawnTypes.h"
#include "include/gpu/graphite/dawn/DawnUtils.h"

#include "src/gpu/graphite/ContextOptionsPriv.h"

namespace RNSkia {

/** The pixels read back from a Graphite image; nullptr when the read failed. */
using ReadResult = std::unique_ptr<const SkImage::AsyncReadResult>;

/**
 * The GPU Skia renders with: a Dawn device and the Graphite context on it.
 *
 * The device can be lost while the app runs (a driver reset, the GPU out of
 * memory, GPU work refused while the app is in the background on iOS). Dawn
 * reports it and fails every later operation on that device instead of
 * crashing. The context then replaces the device: a new one is created on
 * the same adapter, with a new Graphite context, and the views configure
 * their windows on it and record their frames again. Everything made on the
 * lost device stays valid memory, but is good for nothing: the recordings of
 * its recorders are dropped rather than run on the new device, offscreen
 * surfaces and texture images made on it draw nothing, and JS is told through
 * Skia.gpu.lost so that the app makes them again. Each device and its
 * context are a generation (see generation()).
 */
class DawnContext {
public:
  DawnContext(const DawnContext &) = delete;
  DawnContext &operator=(const DawnContext &) = delete;

  /**
   The GPU Skia renders with, or why there is none: a device without a
   Vulkan 1.1 driver on Android, a driver short of the WebGPU core
   requirements, a device creation failure. Probed once per process, on
   whichever thread asks for the context first (a view's window, a GPU call,
   Skia.gpu), and reported to JS as Skia.gpu.
   */
  struct GpuInfo {
    bool available = false;
    /** The adapter Skia renders on; empty when unavailable. */
    DawnUtils::AdapterDescription adapter;
    /**
     The WebGPU feature level the device runs at: "core", or "compatibility"
     on a device without a core adapter (see FeatureLevel); empty when no
     device was created, and kept while a lost device is replaced.
     */
    std::string featureLevel;
    /** Why the GPU is unavailable; empty when it is. */
    std::string error;
    /** The device in use (see generation()); 0 without one. */
    uint64_t generation = 0;
  };

  /**
   A device that was lost, for the loss listeners (see addLossListener) and
   Skia.gpu.lost: which generation, the reason in WebGPU's terms ("unknown"
   for a loss React Native Skia did not cause) and the driver's message.
   */
  struct LossInfo {
    uint64_t generation = 0;
    std::string reason;
    std::string message;
  };
  using LossListener = std::function<void(const LossInfo &)>;

  /**
   The context. Throws std::runtime_error, with the reason, when the device
   has no GPU Skia can render with: a JSI host function lets it propagate
   and JS gets an Error; native code on a thread of its own, or called from
   Java or Objective-C, uses tryGetInstance() instead, since an exception
   there takes the process down.
   */
  static DawnContext &getInstance() {
    auto *instance = tryGetInstance();
    if (instance == nullptr) {
      throw std::runtime_error(getGPUInfo().error);
    }
    return *instance;
  }

  /** The context, or nullptr when the GPU is unavailable. Never throws. */
  static DawnContext *tryGetInstance() noexcept { return probe().instance; }

  /**
   The context if the GPU was probed already, nullptr otherwise. Unlike
   tryGetInstance() it never probes: for what must not start the GPU itself
   (a memory warning, see RNSkGpuPurge). Any thread.
   */
  static DawnContext *peekInstance() noexcept {
    return probedInstance().load(std::memory_order_acquire);
  }

  /**
   Probes the GPU if not done yet and describes it. While the device in use
   is lost (see isDeviceLost), unavailable, with the loss as the error.
   Never throws.
   */
  static GpuInfo getGPUInfo() noexcept {
    GpuInfo info = probe().info;
    if (!info.available) {
      return info;
    }
    auto *instance = probe().instance;
    auto *current = instance->_current.load(std::memory_order_acquire);
    info.generation = current->id;
    if (current->lost.load(std::memory_order_acquire)) {
      std::lock_guard<std::mutex> lock(instance->_lostMutex);
      info.available = false;
      info.error = current->lostMessage;
      info.error += current->recoveryFailure.empty()
                        ? " A replacement is being made."
                        : " " + current->recoveryFailure;
    }
    return info;
  }

  // Startup
  // --------------------------------------------------------------------

  /**
   Where Dawn's blob cache keeps the shaders and pipeline caches it compiled
   (see rnwgpu::DawnBlobCache, the cache React Native WebGPU keeps for the
   devices it creates, here for Skia's), and where the pipelines the app used
   are recorded, for the next process to find (see RNSkPipelineWarmup): the
   platform's cache directory. Set by the platform before the GPU is first
   asked for (see RNSkiaModule, PlatformContext); set later, it applies to
   the devices created from then on. Any thread.
   */
  static void setCacheDirectory(const std::string &directory) noexcept {
    rnwgpu::DawnBlobCache::setDirectory(directory);
    RNSkPipelineWarmup::getInstance().setDirectory(directory);
  }

  /**
   Whether the pipeline warmup (see RNSkPipelineWarmup) builds the Display
   P3 pipelines as well as the sRGB ones: on Apple platforms, when the main
   screen has a wide gamut. Set by the platform before the GPU is first
   asked for. Any thread.
   */
  static void setPrecompileDisplayP3(bool displayP3) noexcept {
    precompileDisplayP3().store(displayP3, std::memory_order_release);
  }

  // Generations ---------------------------------------------------------------

  /**
   The device in use, by number: 1 for the one probed, one more for each
   replacement of a lost device (see the class comment); 0 without a GPU.
   Whoever keeps a recorder or a recording remembers the generation it was
   made for and checks it with isCurrent() before using it. Any thread.
   */
  static uint64_t generation() noexcept {
    auto *instance = tryGetInstance();
    return instance == nullptr
               ? 0
               : instance->_current.load(std::memory_order_acquire)->id;
  }

  /**
   Whether the device in use was lost and not replaced yet: a replacement is
   on its way (see onDeviceLost), or none could be made. Nothing renders
   meanwhile: views keep their last frame (RNSkWindowSurface), recordings
   are dropped (RNSkGraphiteTarget), GPU APIs return nothing, and Skia.gpu
   reports the loss. Any thread.
   */
  static bool isDeviceLost() noexcept {
    auto *instance = tryGetInstance();
    return instance != nullptr &&
           instance->_current.load(std::memory_order_acquire)
               ->lost.load(std::memory_order_acquire);
  }

  /**
   Whether the app is in the foreground and active, where the GPU work it
   submits runs (Skia.gpu.foreground): false from the moment it starts to
   resign active (a lock, a swipe home, an incoming call; the inactive and
   background states of iOS) until it is active again. A frame callback or a
   player reads it to skip its work meanwhile. Set by the platform on its main
   thread (see setForeground), read from any thread; true where the platform
   says nothing.
   */
  static bool isForeground() noexcept {
    return foregroundFlag().load(std::memory_order_acquire);
  }

  /** Sets isForeground(); the platform calls it from its main thread. */
  static void setForeground(bool foreground) noexcept {
    auto &waiters = foregroundWaiters();
    {
      // Under the lock, so that waitForForeground() cannot miss it.
      std::lock_guard<std::mutex> lock(waiters.mutex);
      foregroundFlag().store(foreground, std::memory_order_release);
    }
    waiters.condition.notify_all();
  }

  /**
   Blocks until isForeground(). For a background thread whose GPU work can
   wait (see RNSkGpuPurge): iOS refuses GPU work in the background.
   */
  static void waitForForeground() {
    auto &waiters = foregroundWaiters();
    std::unique_lock<std::mutex> lock(waiters.mutex);
    waiters.condition.wait(lock, []() { return isForeground(); });
  }

  /**
   Whether something made for the given generation can be used right now:
   it is the device in use, and that device is not lost. Any thread.
   */
  static bool isCurrent(uint64_t generation) noexcept {
    auto *instance = tryGetInstance();
    if (instance == nullptr) {
      return false;
    }
    auto *current = instance->_current.load(std::memory_order_acquire);
    return current->id == generation &&
           !current->lost.load(std::memory_order_acquire);
  }

  /**
   Replaces a lost device now rather than when the backoff allows (see
   scheduleRecovery): the app came back to the foreground, where GPU work
   is allowed again. Nothing happens unless the device in use is lost. Any
   thread.
   */
  static void requestRecovery() noexcept {
    auto *instance = tryGetInstance();
    if (instance == nullptr) {
      return;
    }
    auto *current = instance->_current.load(std::memory_order_acquire);
    if (!current->lost.load(std::memory_order_acquire)) {
      return;
    }
    instance->scheduleRecovery(current, /* failedAttempt= */ false);
  }

  /**
   Registers a listener told of every loss of the device in use, once React
   Native Skia has tried to replace it (so that Skia.gpu describes the new
   device, or why there is none, by the time it runs). Called on the thread
   that made the attempt, outside of the context lock; the listener must
   not need the caller to still exist. Returns the id to remove it with.
   */
  static size_t addLossListener(LossListener listener) {
    auto &registry = lossListeners();
    std::lock_guard<std::mutex> lock(registry.mutex);
    const auto id = ++registry.lastId;
    registry.listeners.emplace(id, std::move(listener));
    return id;
  }

  static void removeLossListener(size_t id) {
    auto &registry = lossListeners();
    std::lock_guard<std::mutex> lock(registry.mutex);
    registry.listeners.erase(id);
  }

  // Readbacks ----------------------------------------------------------------
  //
  // Graphite reads pixels back asynchronously: the request goes to the GPU
  // with the next submit and the result is delivered by the context once it
  // sees the GPU done with it, from checkAsyncWorkCompletion() or from any
  // later submit. A thread of its own is told when the GPU is done and then
  // has the context deliver (see awaitReadbacks), so that no caller waits
  // inside the context lock (which would hold up the frames of every view
  // meanwhile). There is no synchronous readback: JS awaits a Promise (see
  // RNSkAsync), which is what the GPU offers.

  /**
   Reads `srcRect` of a Graphite image back into CPU memory, in the color
   type and color space of the image. The callback runs on whichever thread
   completes the GPU work, inside the context lock, or right away, outside
   of it, with nullptr while the device is lost: it must not use the context
   nor a JS runtime (hand the result to the right thread instead). It is
   called exactly once, with nullptr when the read failed.
   */
  void readPixels(const sk_sp<SkImage> &image, const SkIRect &srcRect,
                  std::function<void(ReadResult)> callback) {
    struct Request {
      std::function<void(ReadResult)> callback;
      std::shared_ptr<std::atomic<bool>> delivered;
    };
    auto info = image->imageInfo().makeDimensions(srcRect.size());
    Readback readback;
    {
      std::unique_lock<std::mutex> lock(_mutex);
      auto *current = _current.load(std::memory_order_acquire);
      if (current->lost.load(std::memory_order_acquire)) {
        // A lost device reads nothing back.
        lock.unlock();
        callback(nullptr);
        return;
      }
      // GPU work from here until the result is delivered: the readback
      // thread is told when the GPU is done (see workDone, which has the
      // pump tick the device where that is needed), and the warmup must
      // not hold that up (see RNSkGpuActivity).
      readback.activity = std::make_shared<RNSkGpuActivity::Scope>();
      readback.delivered = std::make_shared<std::atomic<bool>>(false);
      auto *request = new Request{std::move(callback), readback.delivered};
      current->context->asyncRescaleAndReadPixels(
          image.get(), info, srcRect, SkImage::RescaleGamma::kSrc,
          SkImage::RescaleMode::kNearest,
          [](void *context, ReadResult result) {
            auto *request = static_cast<Request *>(context);
            request->callback(std::move(result));
            request->delivered->store(true, std::memory_order_release);
            delete request;
          },
          request);
      current->context->submit();
      readback.generation = current;
      readback.done = workDone(current);
    }
    awaitReadback(std::move(readback));
  }

  /**
   A raster image over the pixels of a read result (nullptr for a failed
   read). `info` describes the pixels: the image's, for the size that was
   read.
   */
  static sk_sp<SkImage> MakeRasterImage(const SkImageInfo &info,
                                        ReadResult result) {
    if (result == nullptr) {
      return nullptr;
    }
    auto rowBytes = result->rowBytes(0);
    auto size = rowBytes * static_cast<size_t>(info.height());
    auto *raw = result.release();
    auto data = SkData::MakeWithProc(
        raw->data(0), size,
        [](const void *, void *context) {
          delete static_cast<const SkImage::AsyncReadResult *>(context);
        },
        const_cast<SkImage::AsyncReadResult *>(raw));
    return SkImages::RasterFromData(info, std::move(data), rowBytes);
  }

  // Recorders ----------------------------------------------------------------
  //
  // The recorders of the threads (see getRecorder) are known with the
  // generation each was made for (see generation()): a recording is only run
  // on the device it was recorded for (submitRecording), and the recorders
  // of a lost device are kept alive, since a surface made on a recorder
  // cannot be drawn into once the recorder is gone. The render thread pool
  // records the frames of every view on the recorders of its threads (see
  // getThreadRecorder); a target JS records into has a recorder of its own
  // (makeRecorder), tracked by the target (RNSkGraphiteRecorder).

  /**
   A recorder of its own for a target JS records into across calls
   (SkiaViewApi.makeGraphiteContext, see RNSkGraphiteTarget::beginRecording):
   unlike getRecorder() it is not tied to the calling thread. Made for the
   device in use (see generation()), to be replaced once that device is
   lost; its recordings go through insertRecordings(), with the generation
   the target remembers. Creating a recorder is a Context operation, hence
   the lock.
   */
  std::unique_ptr<skgpu::graphite::Recorder> makeRecorder() {
    std::lock_guard<std::mutex> lock(_mutex);
    return makeRecorderLocked();
  }

  /**
   A recorder of its own, as makeRecorder(), for an offscreen surface (see
   RNSkSurfaceRecorder): with a GPU budget of its own, and `generation`
   receives the generation it was made for, to submit its recordings with
   (see submitRecording). Throws when no recorder can be made. Any thread.
   */
  std::unique_ptr<skgpu::graphite::Recorder>
  makeRecorder(size_t budget, uint64_t *generation) {
    std::lock_guard<std::mutex> lock(_mutex);
    auto recorder = makeRecorderLocked(/* forUploads= */ false, budget);
    if (recorder == nullptr) {
      throw std::runtime_error("Failed to create graphite context");
    }
    *generation = _current.load(std::memory_order_acquire)->id;
    return recorder;
  }

  /**
   The recorder of the calling thread, for the device in use: a thread
   whose recorder was made for a lost device gets a new one, and the old one
   stays alive for the surfaces made on it (which draw nothing from then on).
   Throws when no recorder can be made.
   */
  skgpu::graphite::Recorder *getRecorder() {
    return drawingRecorder(threadSlot());
  }

  /** A thread's recorder with the generation it was made for. */
  struct RecorderRef {
    skgpu::graphite::Recorder *recorder = nullptr;
    uint64_t generation = 0;
  };

  /**
   The recorder of the calling thread (see getRecorder) with the generation
   it was made for: what a frame snapped from it on one thread and replayed
   on another remembers, to be dropped once that device is lost (see
   RNSkGraphiteTarget). Throws when no recorder can be made.
   */
  RecorderRef getThreadRecorder() {
    auto &slot = threadSlot();
    auto *recorder = drawingRecorder(slot);
    return {recorder, slot.generation};
  }

  /**
   Trims the recorders of the calling thread, on that thread (a recorder
   belongs to the thread it records on): frees the GPU memory they hold and
   did not use for `unusedFor`. The routine of a thread that keeps recording
   (see trimThreadIfDue, RNSkGraphiteProducer). The upload recorder lets go
   of everything either way: what it made belongs to the image cache (see
   makeRecorderLocked). The GPU work that finished releases its resources
   first, and Dawn runs the deletions it deferred after. Never makes a
   recorder. Any thread.
   */
  static void trimThreadRecorders(std::chrono::milliseconds unusedFor) {
    freeFromThreadRecorders([unusedFor](skgpu::graphite::Recorder &drawing) {
      drawing.performDeferredCleanup(unusedFor);
    });
  }

  /**
   Purges the recorders of the calling thread: frees all they can let go of,
   the pages of their atlases included. For a thread that records nothing
   for now (a render thread once idle, see RNSkGraphiteProducer) and for
   Skia.purgeGPUResources() (see RNSkGpuPurge). The atlases lose no content
   by it, as Graphite empties them at every snap when recordings may be
   inserted in any order. Otherwise as trimThreadRecorders().
   */
  static void purgeThreadRecorders() {
    freeFromThreadRecorders(
        [](skgpu::graphite::Recorder &drawing) { drawing.freeGpuResources(); });
  }

  /**
   The throttle of trimThreadIfDue(), and how long a resource went unused
   before it goes: the delay of the render pool's idle task
   (RNSkThreadPool::kIdleDelay).
   */
  static constexpr std::chrono::milliseconds kThreadTrimDelay =
      RNSkThreadPool::kIdleDelay;

  /**
   trimThreadRecorders(), throttled to once per kThreadTrimDelay: called
   after a submit by a thread outside the render pool (the JS thread, a
   worklet runtime), which has no idle task to trim it. Its drawing recorder
   otherwise keeps every scratch texture, up to Graphite's budget (256 MB by
   default), for as long as the thread lives. Nothing happens on a render
   thread (see RNSkGraphiteProducer). Never makes a recorder. Any thread.
   */
  static void trimThreadIfDue() {
    if (RNSkThreadPool::isPoolThread()) {
      return;
    }
    auto &slot = threadSlot();
    if (slot.recorder == nullptr && uploadSlot().recorder == nullptr) {
      return;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now - slot.lastTrim < kThreadTrimDelay) {
      return;
    }
    slot.lastTrim = now;
    trimThreadRecorders(kThreadTrimDelay);
  }

  /**
   Snaps what the recorder recorded and runs it on the GPU. `recorder` is a
   thread's (see getRecorder); any other submits nothing. A recording made
   for a lost device (see generation()) is dropped: nothing can run it, and
   the device in use would refuse its resources. Called on the recorder's
   thread. Returns whether the recording runs: false when there was nothing
   to run, when it was dropped, or when Graphite could not snap, insert or
   submit it (which is logged).
   */
  bool submitRecording(
      skgpu::graphite::Recorder *recorder,
      skgpu::graphite::SyncToCpu syncToCpu = skgpu::graphite::SyncToCpu::kNo) {
    const bool inserted = submitRecording(recorder, std::nullopt, syncToCpu);
    if (recorder != nullptr && recorder == threadSlot().recorder.get()) {
      trimThreadIfDue();
    }
    return inserted;
  }

  /**
   Same, for a recorder made for `generation`: one of its own, which the
   context does not track (see makeRecorder). Without a generation, a
   thread's, looked up. Never trims: an offscreen surface does that for its
   own recorder (see RNSkSurfaceRecorder).
   */
  bool submitRecording(skgpu::graphite::Recorder *recorder,
                       std::optional<uint64_t> generation,
                       skgpu::graphite::SyncToCpu syncToCpu) {
    if (recorder == nullptr) {
      return false;
    }
    // The snap compiles the pipelines the recording needs, inline: GPU work
    // the warmup stays behind (see RNSkGpuActivity), as is the run.
    RNSkGpuActivity::Scope activity;
    auto recording = recorder->snap();
    std::lock_guard<std::mutex> lock(_mutex);
    auto *current = _current.load(std::memory_order_acquire);
    if (generation.value_or(generationOf(recorder)) != current->id ||
        current->lost.load(std::memory_order_acquire)) {
      return false;
    }
    // After the check above: a snap failing for a lost device is a drop.
    if (recording == nullptr) {
      RNSkLogger::logToConsole("Graphite could not snap a recording");
      return false;
    }
    skgpu::graphite::InsertRecordingInfo info;
    info.fRecording = recording.get();
    auto status = current->context->insertRecording(info);
    // InsertStatus converts to true on success.
    const bool inserted = static_cast<bool>(status);
    if (!inserted) {
      RNSkLogger::logToConsole(
          "Graphite rejected a recording (InsertStatus %d): %s",
          static_cast<int>(
              static_cast<skgpu::graphite::InsertStatus::V>(status)),
          status.message().c_str());
    }
    // Submitted either way, for the work other recordings inserted.
    const bool submitted = current->context->submit(syncToCpu);
    // Unless the device was lost meanwhile: its work is dropped, as above.
    if (!submitted && !current->lost.load(std::memory_order_acquire)) {
      RNSkLogger::logToConsole("Graphite could not submit a recording");
    }
    return inserted && submitted;
  }

  /**
   submitRecording() for a caller that awaits the GPU (Surface.flushAsync()):
   `callback` is called exactly once, with an empty string once the GPU has
   run the recording, or with what lost the draws: Graphite could not snap,
   insert or submit the recording, the GPU failed to run it, or its device
   was lost, before or since. It runs on whichever thread sees the work
   done, inside the context lock, or right away, outside of it, when nothing
   was submitted: it must not use the context nor a JS runtime (hand the
   result to the right thread instead). The readback thread is told when
   the GPU is done (see awaitReadbacks), so that the callback runs even when
   nothing else submits. `generation` as for submitRecording(): the one a
   recorder of its own was made for (see makeRecorder), or none for a thread's,
   looked up. Never trims (see RNSkSurfaceRecorder). Called on the recorder's
   thread.
   */
  void submitRecordingAsync(skgpu::graphite::Recorder *recorder,
                            std::optional<uint64_t> generation,
                            std::function<void(std::string)> callback) {
    if (recorder == nullptr) {
      callback("");
      return;
    }
    // Lives until Graphite calls the finished proc, which it does exactly
    // once, whatever happens to the recording. The fields are guarded by
    // the context lock, which every call into the context holds.
    struct Request {
      std::function<void(std::string)> callback;
      Generation *generation;
      std::shared_ptr<std::atomic<bool>> delivered;
      // While the recording is inserted and submitted, the proc leaves the
      // result here: only the caller knows what failed by then.
      bool submitting = true;
      bool finished = false;
      bool succeeded = false;
    };
    static const char *kLost = "the GPU device was lost";
    std::string failure;
    Readback readback;
    {
      RNSkGpuActivity::Scope activity;
      auto recording = recorder->snap();
      std::unique_lock<std::mutex> lock(_mutex);
      auto *current = _current.load(std::memory_order_acquire);
      if (generation.value_or(generationOf(recorder)) != current->id ||
          current->lost.load(std::memory_order_acquire)) {
        failure = kLost;
      } else if (recording == nullptr) {
        failure = "Graphite could not snap the recording";
      }
      if (!failure.empty()) {
        lock.unlock();
        callback(failure);
        return;
      }
      readback.delivered = std::make_shared<std::atomic<bool>>(false);
      auto *request =
          new Request{std::move(callback), current, readback.delivered};
      skgpu::graphite::InsertRecordingInfo info;
      info.fRecording = recording.get();
      info.fFinishedContext = request;
      info.fFinishedProc = [](skgpu::graphite::GpuFinishedContext context,
                              skgpu::CallbackResult result) {
        auto *request = static_cast<Request *>(context);
        const bool succeeded = result == skgpu::CallbackResult::kSuccess;
        if (request->submitting) {
          request->finished = true;
          request->succeeded = succeeded;
          return;
        }
        // A lost device reports its work as done: the draws are lost.
        if (request->generation->lost.load(std::memory_order_acquire)) {
          request->callback(kLost);
        } else {
          request->callback(succeeded ? ""
                                      : "the GPU could not run the recording");
        }
        request->delivered->store(true, std::memory_order_release);
        delete request;
      };
      auto status = current->context->insertRecording(info);
      // Submitted either way, for the work other recordings inserted.
      const bool submitted = current->context->submit();
      request->submitting = false;
      if (request->finished) {
        // Failed, or run by the GPU already.
        if (current->lost.load(std::memory_order_acquire)) {
          failure = kLost;
        } else if (!static_cast<bool>(status)) {
          const int code = static_cast<int>(
              static_cast<skgpu::graphite::InsertStatus::V>(status));
          failure = "Graphite rejected the recording (InsertStatus " +
                    std::to_string(code) + "): " + status.message();
        } else if (!submitted) {
          failure = "Graphite could not submit the recording";
        } else if (!request->succeeded) {
          failure = "the GPU could not run the recording";
        }
        request->callback(failure);
        delete request;
        return;
      }
      // GPU work from here until the callback ran (see RNSkGpuActivity).
      readback.activity = std::make_shared<RNSkGpuActivity::Scope>();
      readback.generation = current;
      readback.done = workDone(current);
    }
    awaitReadback(std::move(readback));
  }

  /**
   Replays the recordings, in order, onto the target surface (a deferred
   canvas target) and submits them as one batch. The uploads of the
   recordings snapped before one of them on the same recorder, for other
   views, run first if they have not yet (see trackRecording). A recording
   Graphite rejects is logged and skipped; the others are still submitted. The
   recordings and the surface must be the device's in use (see isCurrent);
   nothing runs while it is lost.
   */
  void
  insertRecordings(const std::vector<skgpu::graphite::Recording *> &recordings,
                   SkSurface *targetSurface) {
    RNSkGpuActivity::Scope activity;
    // Released after the lock.
    std::vector<RecordingOrder::Entry> earlier;
    std::lock_guard<std::mutex> lock(_mutex);
    auto *current = _current.load(std::memory_order_acquire);
    if (current->lost.load(std::memory_order_acquire)) {
      return;
    }
    for (auto *recording : recordings) {
      auto entries = takeRecordingsUpTo(recording);
      runUploadsLocked(current, entries, targetSurface->recorder());
      std::move(entries.begin(), entries.end(), std::back_inserter(earlier));
      skgpu::graphite::InsertRecordingInfo info;
      info.fRecording = recording;
      info.fTargetSurface = targetSurface;
      auto status = current->context->insertRecording(info);
      // InsertStatus converts to true on success.
      if (!static_cast<bool>(status)) {
        RNSkLogger::logToConsole(
            "Graphite rejected a recording (InsertStatus %d): %s",
            static_cast<int>(
                static_cast<skgpu::graphite::InsertStatus::V>(status)),
            status.message().c_str());
      }
    }
    current->context->submit();
  }

  /**
   Remembers a recording just snapped from the recorder of the calling
   thread (see getThreadRecorder), made for `generation`, until it runs. The
   recorder caches textures that the recording which first draws with them
   uploads. Graphite does not upload them again for a recording that finds
   them in the cache (a TODO in Skia's ProxyCache, b/409888039), so a
   recording must not run before the uploads of the ones snapped before it.
   Views share the recorder and present in any order: insertRecordings() runs
   what was skipped.
   */
  void trackRecording(skgpu::graphite::Recorder *recorder,
                      std::shared_ptr<skgpu::graphite::Recording> recording,
                      uint64_t generation,
                      const RNSkGraphiteTargetInfo &target) {
    bool full;
    {
      std::lock_guard<std::mutex> lock(_recordingOrderMutex);
      if (!isCurrent(generation)) {
        return;
      }
      _recordingOrder.add(recorder, std::move(recording), target);
      full = _recordingOrder.size(recorder) > kMaxTrackedRecordings;
    }
    if (full) {
      runPendingUploads(recorder);
    }
  }

  // Submitted work -----------------------------------------------------------

  /**
   A future of everything submitted so far to the device in use, whose
   generation `generation` receives, to ask isDone() about: WebGPU's
   queue.onSubmittedWorkDone(), and what a present made now waits for on
   Android (see RNSkWindowSurface::isPreviousWorkDone).
   Dawn forgets it once the work is done and its events are processed, so
   one nobody asks about again (a frame dropped with its window) is not kept
   for the instance's lifetime, as a WaitAnyOnly future would be. Any
   thread.
   */
  wgpu::Future onSubmittedWorkDone(uint64_t *generation) {
    std::lock_guard<std::mutex> lock(_mutex);
    auto *current = _current.load(std::memory_order_acquire);
    *generation = current->id;
    return current->backendContext.fQueue.OnSubmittedWorkDone(
        wgpu::CallbackMode::AllowSpontaneous,
        [](wgpu::QueueWorkDoneStatus, wgpu::StringView) {});
  }

  /**
   Whether the GPU is done with the work `work` stands for (see
   onSubmittedWorkDone), without waiting for it. It never waits: on Vulkan a
   wait for the queue holds the list of its fences for as long as it lasts,
   which a submit needs, so a thread waiting there would hold up every frame;
   the zero timeout only asks the fence. Work submitted to a device replaced
   since is done: nothing presents onto that device any more. So is work
   Dawn cannot tell about, rather than never. Any thread.
   */
  bool isDone(wgpu::Future work, uint64_t generation) {
    if (generation != _current.load(std::memory_order_acquire)->id) {
      return true;
    }
    wgpu::Instance waiter(instance->Get());
    return waiter.WaitAny(work, 0) != wgpu::WaitStatus::TimedOut;
  }

  // GPU objects --------------------------------------------------------------

  /**
   A Graphite image of `image`: uploaded on an upload recorder of this thread
   and submitted, so that any recorder can draw it once this returns. The image
   itself when it already is one (with mipmaps when asked for). An encoded
   image is decoded on the calling thread first. nullptr when the upload
   failed, or did not run (the device is lost). The image provider of every
   recorder uploads the same way (see upload()).
   */
  sk_sp<SkImage> MakeTextureImage(const sk_sp<SkImage> &image, bool mipmapped) {
    if (image->isTextureBacked() && (!mipmapped || image->hasMipmaps())) {
      return image;
    }
    return upload(image, mipmapped).texture;
  }

  // Create an offscreen surface, on the recorder of this thread unless given
  // one of its own (see RNSkSurfaceRecorder).
  sk_sp<SkSurface>
  MakeOffscreen(int width, int height, bool useP3ColorSpace = false,
                skgpu::graphite::Recorder *recorder = nullptr) {
    sk_sp<SkColorSpace> colorSpace =
        useP3ColorSpace ? SkColorSpace::MakeRGB(SkNamedTransferFn::kSRGB,
                                                SkNamedGamut::kDisplayP3)
                        : nullptr;
    SkImageInfo info =
        SkImageInfo::Make(width, height, DawnUtils::PreferedColorType,
                          kPremul_SkAlphaType, colorSpace);
    sk_sp<SkSurface> surface = SkSurfaces::RenderTarget(
        recorder != nullptr ? recorder : getRecorder(), info);

    if (!surface) {
      throw std::runtime_error("Failed to create offscreen Skia surface.");
    }

    return surface;
  }

  // Get the wgpu::Instance for WebGPU bindings. The instance outlives every
  // device (see generation()).
  wgpu::Instance getWGPUInstance() { return wgpu::Instance(instance->Get()); }

  /**
   The largest width or height of a 2D texture the device in use takes
   (maxTextureDimension2D); 0 when it cannot say.
   */
  uint32_t getMaxTextureDimension() {
    wgpu::Limits limits{};
    if (getWGPUDevice().GetLimits(&limits) != wgpu::Status::Success) {
      return 0;
    }
    return limits.maxTextureDimension2D;
  }

  // Get the wgpu::Device for WebGPU bindings: the device in use, which a
  // loss replaces (see generation()); the previous one is then good for
  // nothing, and Skia.gpu.lost tells JS to ask again.
  wgpu::Device getWGPUDevice() {
    return _current.load(std::memory_order_acquire)->backendContext.fDevice;
  }

  // Read only when asked, once per device. Keep the snapshot alive outside
  // the lock while the caller copies it into its own JS runtime.
  std::shared_ptr<const GpuCapabilities> getGPUCapabilities() {
    std::lock_guard<std::mutex> lock(_mutex);
    auto *current = _current.load(std::memory_order_acquire);
    if (current->lost.load(std::memory_order_acquire)) {
      return nullptr;
    }
    if (!_capabilities) {
      _capabilities = GpuCapabilities::read(current->backendContext.fDevice);
    }
    return current->lost.load(std::memory_order_acquire) ? nullptr
                                                         : _capabilities;
  }

  // Create a secondary Dawn device from the same adapter, with its own command
  // queue: GPU work of the app's own (ML inference, the camera) runs alongside
  // Skia rendering without waiting for it. It has a device lock of its own
  // (ImplicitDeviceSynchronization), which never contends with the primary
  // device's: Dawn relies on it to use a device from several threads, and the
  // hold of its submissions while the app is in the background (see
  // DawnUtils::requestDevice) is only atomic against an in-flight submit
  // through it.
  wgpu::Device createSecondaryDevice() {
    auto matched = DawnUtils::getMatchedAdapter(instance.get());

    std::vector<wgpu::FeatureName> features = {
        wgpu::FeatureName::ImplicitDeviceSynchronization,
        wgpu::FeatureName::BufferMapExtendedUsages,
#ifdef __APPLE__
        wgpu::FeatureName::SharedTextureMemoryIOSurface,
        wgpu::FeatureName::DawnMultiPlanarFormats,
    // Note: SharedFenceMTLSharedEvent intentionally NOT enabled — it causes
    // EndAccess to encode fence signals that crash with "uncommitted encoder".
    // IOSurface data is already written by the camera before we read it.
#endif
    };

    return DawnUtils::requestDevice(matched.adapter, matched.featureLevel,
                                    features, /* listener= */ nullptr);
  }

  // Create an SkImage from a WebGPU texture
  // The texture must have TextureBinding usage
  sk_sp<SkImage> MakeImageFromTexture(wgpu::Texture texture, int width,
                                      int height, wgpu::TextureFormat format) {
    if (!texture) {
      return nullptr;
    }

    // Map the WebGPU format to a Skia color type; fall back to the preferred
    // color type for formats Skia does not sample.
    SkColorType colorType =
        DawnUtils::colorTypeForTextureFormat(format).value_or(
            DawnUtils::PreferedColorType);

    skgpu::graphite::BackendTexture backendTexture =
        skgpu::graphite::BackendTextures::MakeDawn(texture.Get());

    // Wrap the texture - we use a release proc that adds a reference to the
    // texture to prevent it from being destroyed while the SkImage is alive
    struct TextureRef {
      wgpu::Texture texture;
    };
    auto textureRef = new TextureRef{texture};

    return SkImages::WrapTexture(
        getRecorder(), backendTexture, colorType, kPremul_SkAlphaType, nullptr,
        [](void *context) {
          auto ref = static_cast<TextureRef *>(context);
          delete ref;
        },
        textureRef);
  }

  // Create an SkSurface that draws straight into a WebGPU texture (zero-copy).
  // The texture must have RenderAttachment usage; give it TextureBinding too
  // to sample it from WebGPU (e.g. as a three.js texture) after each flush.
  // The surface retains the texture for its lifetime.
  // `recorder` is the surface's own (see RNSkSurfaceRecorder).
  sk_sp<SkSurface> MakeSurfaceFromTexture(wgpu::Texture texture,
                                          skgpu::graphite::Recorder *recorder) {
    if (!texture) {
      return nullptr;
    }
    if (!(texture.GetUsage() & wgpu::TextureUsage::RenderAttachment)) {
      throw std::runtime_error(
          "MakeSurfaceFromTexture: the texture needs RenderAttachment usage");
    }

    skgpu::graphite::BackendTexture backendTexture =
        skgpu::graphite::BackendTextures::MakeDawn(texture.Get());

    struct TextureRef {
      wgpu::Texture texture;
    };
    auto textureRef = new TextureRef{texture};

    // The color type is derived from the texture format.
    return SkSurfaces::WrapBackendTexture(
        recorder, backendTexture,
        nullptr, // colorspace
        nullptr, // surfaceProps
        [](void *context) {
          auto ref = static_cast<TextureRef *>(context);
          delete ref;
        },
        textureRef);
  }

  // Create a WebGPU texture from an SkImage
  // Returns a texture with CopySrc and TextureBinding usage
  wgpu::Texture MakeTextureFromImage(sk_sp<SkImage> image) {
    if (!image) {
      return nullptr;
    }

    int width = image->width();
    int height = image->height();

    // Create a texture with the appropriate format
    wgpu::TextureDescriptor textureDesc;
    textureDesc.label = "SkImage Texture";
    textureDesc.size = {static_cast<uint32_t>(width),
                        static_cast<uint32_t>(height), 1};
    textureDesc.format = DawnUtils::PreferredTextureFormat;
    textureDesc.usage = wgpu::TextureUsage::CopyDst |
                        wgpu::TextureUsage::CopySrc |
                        wgpu::TextureUsage::TextureBinding |
                        wgpu::TextureUsage::RenderAttachment;
    textureDesc.dimension = wgpu::TextureDimension::e2D;
    textureDesc.mipLevelCount = 1;
    textureDesc.sampleCount = 1;

    wgpu::Texture texture = getWGPUDevice().CreateTexture(&textureDesc);
    if (!texture) {
      return nullptr;
    }

    // Create a surface backed by this texture
    skgpu::graphite::BackendTexture backendTexture =
        skgpu::graphite::BackendTextures::MakeDawn(texture.Get());

    auto *recorder = getRecorder();
    sk_sp<SkSurface> surface = SkSurfaces::WrapBackendTexture(
        recorder, backendTexture, DawnUtils::PreferedColorType,
        nullptr,  // colorspace
        nullptr); // surfaceProps

    if (!surface) {
      return nullptr;
    }

    // Draw the image onto the surface
    SkCanvas *canvas = surface->getCanvas();
    canvas->drawImage(image, 0, 0);

    // Submit without waiting on the CPU. A Dawn texture belongs to the device
    // that made it, so whoever reads this one (adoptTexture() on the imported
    // device) submits to the same queue, which runs this draw first. Waiting
    // here blocked the JS thread until the GPU had drained every queued frame.
    submitRecording(recorder);

    return texture;
  }

  // The Dawn surface over a native window: a CAMetalLayer on Apple
  // platforms, an ANativeWindow on Android (see RNSkWindowSurface).
  wgpu::Surface MakeWGPUSurface(void *window) {
    wgpu::SurfaceDescriptor surfaceDescriptor;
#ifdef __APPLE__
    wgpu::SurfaceSourceMetalLayer metalSurfaceDesc;
    metalSurfaceDesc.layer = window;
    surfaceDescriptor.nextInChain = &metalSurfaceDesc;
#else
    wgpu::SurfaceSourceAndroidNativeWindow androidSurfaceDesc;
    androidSurfaceDesc.window = window;
    surfaceDescriptor.nextInChain = &androidSurfaceDesc;
#endif
    return wgpu::Instance(instance->Get()).CreateSurface(&surfaceDescriptor);
  }

  /**
   Destroys the Dawn device of a replaced generation (see generation()), so
   that Dawn runs the deletions it deferred on it: a lost device never ticks
   again, and on Android the VkSurfaceKHR of a window's old swapchain keeps
   the window connected until then, so that no swapchain can be made over it
   on the new device (VK_ERROR_NATIVE_WINDOW_IN_USE_KHR). The Generation, its
   device handle and its Graphite context stay: what still points at them
   keeps failing validation, as destroyed rather than lost. Every
   wgpu::Surface configured on the device must be gone first: Dawn does not
   destroy swapchains with their device, and detaching one afterwards
   dereferences the device's deleted fenced deleter (see
   RNSkWindowSurface::ensureDevice). Nothing happens for the device in use,
   or for one destroyed already. Any thread.
   */
  void destroyRetiredDevice(uint64_t generation) {
    // Before the context lock, as in reduceMemoryUsage().
    std::lock_guard<std::mutex> destroyLock(_destroyMutex);
    std::lock_guard<std::mutex> lock(_mutex);
    for (auto *retired : _retired) {
      if (retired->id == generation && !retired->deviceDestroyed) {
        retired->deviceDestroyed = true;
        retired->backendContext.fDevice.Destroy();
        return;
      }
    }
  }

  /**
   One pass of Dawn's ReduceMemoryUsage() on the device in use: Dawn gives
   the memory it keeps for reuse (of disposed surfaces and images) back to
   the system. Returns whether Dawn still has deletions pending on submitted
   work, in which case another pass shortly frees more. Nothing happens
   while the device is lost. Any thread; RNSkGpuPurge decides when.
   */
  bool reduceMemoryUsage() noexcept {
    // Keeps destroyRetiredDevice() from destroying the device under Dawn.
    std::lock_guard<std::mutex> destroyLock(_destroyMutex);
    wgpu::Device device;
    {
      std::lock_guard<std::mutex> lock(_mutex);
      auto *current = _current.load(std::memory_order_acquire);
      if (current->lost.load(std::memory_order_acquire)) {
        return false;
      }
      tick();
      current->context->checkAsyncWorkCompletion();
      // Both may have waited for a device.destroy() from JS (the device is
      // shared with react-native-webgpu) to finish. One that starts after
      // this is caught by Dawn's ReduceMemoryUsage().
      if (current->lost.load(std::memory_order_acquire)) {
        return false;
      }
      device = current->backendContext.fDevice;
    }
    // Outside the context lock, which frames need.
    return dawn::native::ReduceMemoryUsage(device.Get());
  }

  /** What a GPU memory cache holds and its budget, in bytes. */
  struct MemoryUsage {
    size_t bytes = 0;
    size_t budget = 0;
  };

  /**
   Gives the Graphite context of the device in use the budget JS set (see
   RNSkGpuBudgets, which a replacement device reads when made). Lowered, the
   context frees the oldest of what it keeps. Any thread.
   */
  void setContextBudget(size_t bytes) {
    std::lock_guard<std::mutex> lock(_mutex);
    _current.load(std::memory_order_acquire)
        ->context->setMaxBudgetedBytes(bytes);
  }

  /** What the Graphite context of the device in use holds. Any thread. */
  MemoryUsage contextMemory() {
    std::lock_guard<std::mutex> lock(_mutex);
    auto *context = _current.load(std::memory_order_acquire)->context.get();
    return {context->currentBudgetedBytes(), context->maxBudgetedBytes()};
  }

  /**
   Has the drawing recorder of the calling thread adopt the budget JS set
   (see RNSkGpuBudgets), now rather than at its next use. Never makes a
   recorder. Any thread.
   */
  static void updateThreadRecorderBudget() {
    auto &slot = threadSlot();
    if (slot.recorder != nullptr) {
      slot.budget.update(*slot.recorder);
    }
  }

private:
  struct Probe {
    DawnContext *instance = nullptr;
    GpuInfo info;
  };

  /**
   A device and the Graphite context on it (see generation()). Never
   destroyed: Dawn reports its loss from any of its threads, at any time,
   and the recorders, surfaces and images made on it keep pointing at it.
   The Dawn device itself is destroyed once replaced and let go of by the
   windows (see destroyRetiredDevice); the handle stays valid.
   */
  struct Generation {
    uint64_t id = 0;
    std::chrono::steady_clock::time_point created;
    // Declared before the device it listens to, so that it outlives it.
    DawnUtils::DeviceLostListener listener;
    skgpu::graphite::DawnBackendContext backendContext;
    std::unique_ptr<skgpu::graphite::Context> context;
    // Whether the device was destroyed (see destroyRetiredDevice). Guarded
    // by _mutex.
    bool deviceDestroyed = false;
    // Set once, by the loss callback (any thread, see onDeviceLost); the
    // strings are guarded by _lostMutex.
    std::atomic<bool> lost{false};
    std::string lostReason;
    std::string lostMessage;
    // Why the last attempt to replace the device failed, if it did.
    std::string recoveryFailure;
    // Whether Dawn has to be asked for the device's queue to complete its
    // events (see workDone): nothing reports the GPU's completions to it, on
    // every backend but Metal. Set once, as the generation is created.
    bool polled = false;
  };

  /**
   The recorder of one thread, with the generation it was made for (see
   currentRecorder). Forgotten when the thread ends.
   */
  struct ThreadRecorder {
    std::unique_ptr<skgpu::graphite::Recorder> recorder;
    uint64_t generation = 0;
    // The latest trim (see trimThreadIfDue).
    std::chrono::steady_clock::time_point lastTrim{};
    // The drawing recorder's budget (see RNSkGpuBudgets); unused for the
    // upload recorder.
    RNSkRecorderBudget budget;
    ~ThreadRecorder() {
      if (recorder == nullptr) {
        return;
      }
      if (auto *instance = tryGetInstance()) {
        // Its recordings may still be presented, by any thread.
        instance->runPendingUploads(recorder.get());
        instance->forgetRecorder(recorder.get());
      }
    }
  };

  struct LossListeners {
    std::mutex mutex;
    std::map<size_t, LossListener> listeners;
    size_t lastId = 0;
  };

  // Never destroyed: a listener may be added before the GPU is probed, and
  // a loss reported during process teardown.
  static LossListeners &lossListeners() noexcept {
    static auto *registry = new LossListeners();
    return *registry;
  }

  // See setPrecompileDisplayP3. Not tied to the context: the platform sets it
  // before the GPU is probed.
  static std::atomic<bool> &precompileDisplayP3() noexcept {
    static std::atomic<bool> flag{false};
    return flag;
  }

  // Whether the app is in the foreground and active (see isForeground). Not
  // tied to the context: the platform sets it before the GPU is probed.
  static std::atomic<bool> &foregroundFlag() noexcept {
    static std::atomic<bool> foreground{true};
    return foreground;
  }

  // The threads waiting for the foreground (see waitForForeground). Never
  // destroyed, as the flag.
  struct ForegroundWaiters {
    std::mutex mutex;
    std::condition_variable condition;
  };

  static ForegroundWaiters &foregroundWaiters() noexcept {
    static auto *waiters = new ForegroundWaiters();
    return *waiters;
  }

  // See peekInstance.
  static std::atomic<DawnContext *> &probedInstance() noexcept {
    static std::atomic<DawnContext *> instance{nullptr};
    return instance;
  }

  static const Probe &probe() noexcept {
    // Attempted once: a device without a usable GPU does not get one by
    // asking again, and the attempt enumerates drivers. The context is never
    // destroyed: the readback poller is a detached thread using it, which
    // the process takes down at exit instead of a static destructor tearing
    // the context down under it.
    static const Probe *result = []() noexcept {
      auto *probe = new Probe();
      try {
        probe->instance = new DawnContext();
        probedInstance().store(probe->instance, std::memory_order_release);
        probe->info.available = true;
        const auto device = probe->instance->getWGPUDevice();
        probe->info.adapter = DawnUtils::describeAdapter(device.GetAdapter());
        const auto level = featureLevelOfDevice(
            device.HasFeature(wgpu::FeatureName::CoreFeaturesAndLimits));
        probe->info.featureLevel = featureLevelName(level);
        if (level == FeatureLevel::Compatibility) {
          RNSkLogger::logToConsole(
              "React Native Skia found no GPU adapter meeting the WebGPU core "
              "requirements on this device and renders on %s at the WebGPU "
              "compatibility feature level.",
              probe->info.adapter.device.c_str());
        }
      } catch (const std::exception &e) {
        probe->info.error = e.what();
        RNSkLogger::logToConsole(probe->info.error);
      }
      return probe;
    }();
    return *result;
  }

  // Loss and recovery --------------------------------------------------------

  /**
   Dawn's loss callback for `generation`, on whichever thread Dawn detects
   the loss: possibly inside a context call of this very thread, which holds
   the context lock, so nothing here takes it. Records the loss and, for the
   device in use, schedules its replacement.
   */
  void onDeviceLost(Generation *generation, wgpu::DeviceLostReason reason,
                    const std::string &message) noexcept {
    {
      std::lock_guard<std::mutex> lock(_lostMutex);
      if (generation->lost.load(std::memory_order_relaxed)) {
        return;
      }
      generation->lostReason = DawnUtils::deviceLostReasonName(reason);
      generation->lostMessage =
          "React Native Skia lost its GPU device. Reason: " + message;
      generation->lost.store(true, std::memory_order_release);
    }
    if (generation != _current.load(std::memory_order_acquire)) {
      // A device already replaced (or one still being made, which recover()
      // checks once it is in place): nothing more to do.
      return;
    }
    RNSkLogger::logToConsole("%s", generation->lostMessage.c_str());
    // A device lost right after it was made did not take: GPU work is
    // refused where the app is (the background, on iOS).
    const bool shortLived =
        std::chrono::steady_clock::now() - generation->created < kShortLived;
    scheduleRecovery(generation, shortLived);
  }

  /**
   Schedules the replacement of `lost`, the device in use (see recover()), on
   a thread of its own. The delay grows with the attempts in a row that did
   not take (`failedAttempt`): a replacement that could not be made, or one
   lost right after it was made, as while the app is in the background on
   iOS, where GPU work is refused. After kMaxFailedRecoveries the attempts
   stop until requestRecovery(), when the app comes back to the foreground.
   */
  void scheduleRecovery(Generation *lost, bool failedAttempt) noexcept {
    std::chrono::seconds delay;
    {
      std::lock_guard<std::mutex> lock(_lostMutex);
      _failedRecoveries = failedAttempt ? _failedRecoveries + 1 : 0;
      if (_failedRecoveries > kMaxFailedRecoveries) {
        RNSkLogger::logToConsole(
            "React Native Skia stops trying to replace its lost GPU device "
            "for now; it tries again when the app comes back to the "
            "foreground.");
        return;
      }
      delay =
          _failedRecoveries == 0
              ? std::chrono::seconds(0)
              : std::chrono::seconds(1 << std::min(_failedRecoveries - 1, 5));
    }
    std::thread([this, lost, delay]() {
#if defined(__APPLE__)
      pthread_setname_np("RNSkia GPU Recovery");
#elif defined(__ANDROID__)
      pthread_setname_np(pthread_self(), "RNSkia GPU Recovery");
#endif
      if (delay.count() > 0) {
        std::this_thread::sleep_for(delay);
      }
      recover(lost);
    }).detach();
  }

  /**
   Replaces `lost` with a new device and Graphite context, unless it was
   replaced meanwhile, then tells the loss listeners. The new device is
   validated (see DawnUtils::requestDevice): a resource of the lost device
   that reaches it is refused with an error rather than handed to the
   driver. A replacement that could not be made, or that was lost before it
   was in place, is tried again (see scheduleRecovery).
   */
  void recover(Generation *lost) noexcept {
    LossInfo info;
    Generation *next = nullptr;
    {
      std::lock_guard<std::mutex> lock(_mutex);
      if (_current.load(std::memory_order_acquire) != lost) {
        return;
      }
      {
        std::lock_guard<std::mutex> lostLock(_lostMutex);
        info.generation = lost->id;
        info.reason = lost->lostReason;
        info.message = lost->lostMessage;
      }
      try {
        next = createGeneration(/* validate= */ true);
        _retired.push_back(lost);
        _capabilities.reset();
        _current.store(next, std::memory_order_release);
        // Nothing can run what was recorded for the lost device.
        {
          std::lock_guard<std::mutex> orderLock(_recordingOrderMutex);
          _recordingOrder.clear();
        }
        RNSkLogger::logToConsole(
            "React Native Skia replaced its lost GPU device.");
      } catch (const std::exception &e) {
        std::lock_guard<std::mutex> lostLock(_lostMutex);
        lost->recoveryFailure =
            std::string("No replacement could be made: ") + e.what();
        RNSkLogger::logToConsole("React Native Skia could not replace its "
                                 "lost GPU device: %s",
                                 e.what());
      }
    }
    if (next != nullptr) {
      // The textures cached for the lost device are good for nothing on the
      // new one (see ImageProvider).
      ImageProvider::invalidateAll();
    }
    if (next == nullptr) {
      scheduleRecovery(lost, /* failedAttempt= */ true);
    } else if (next->lost.load(std::memory_order_acquire)) {
      // Lost while it was being made (its callback found it not in use yet):
      // GPU work is refused where the app is.
      scheduleRecovery(next, /* failedAttempt= */ true);
    }
    notifyLossListeners(info);
  }

  /**
   A new device on the adapter, with a Graphite context on it, numbered
   after the last one. Throws, with the reason, when either cannot be made.
   Called with the context lock held.
   */
  Generation *createGeneration(bool validate) {
    // Never destroyed (see Generation), also when its creation fails
    // halfway: a device that was made reports its loss to the listener.
    auto *generation = new Generation();
    generation->id = ++_lastGenerationId;
    generation->created = std::chrono::steady_clock::now();
    generation->listener.onLost = [this,
                                   generation](wgpu::DeviceLostReason reason,
                                               const std::string &message) {
      onDeviceLost(generation, reason, message);
    };
    generation->backendContext = DawnUtils::createDawnBackendContext(
        instance.get(), &generation->listener, validate);
    generation->polled = needsPolling(generation->backendContext.fDevice);

    skgpu::graphite::ContextOptions ctxOptions;
    skgpu::graphite::ContextOptionsPriv contextOptionsPriv;
    ctxOptions.fOptionsPriv = &contextOptionsPriv;
    ctxOptions.fOptionsPriv->fStoreContextRefInRecorder = true;
    // The budget JS set (Skia.setGPUBudgets), on a replacement device too.
    ctxOptions.fGpuBudgetInBytes = RNSkGpuBudgets::context();
    // Records the pipelines the frames compile, for the next launch (see
    // RNSkPipelineWarmup).
    RNSkPipelineWarmup::getInstance().install(ctxOptions);
    generation->context = skgpu::graphite::ContextFactory::MakeDawn(
        generation->backendContext, ctxOptions);
    if (!generation->context) {
      throw std::runtime_error(
          "React Native Skia could not create its Graphite context on the "
          "GPU device.");
    }
    // The common pipelines, built while the frames leave the device alone
    // (see RNSkPipelineWarmup), until this device is lost. The precompile
    // context is a Context operation, made here under the lock, and used
    // on the warmup thread only.
    RNSkPipelineWarmup::getInstance().start(
        generation->context->makePrecompileContext(),
        precompileDisplayP3().load(std::memory_order_acquire),
        &generation->lost, generation->backendContext.fDevice);
    return generation;
  }

  static void notifyLossListeners(const LossInfo &info) {
    std::vector<LossListener> listeners;
    {
      auto &registry = lossListeners();
      std::lock_guard<std::mutex> lock(registry.mutex);
      listeners.reserve(registry.listeners.size());
      for (const auto &entry : registry.listeners) {
        listeners.push_back(entry.second);
      }
    }
    for (const auto &listener : listeners) {
      listener(info);
    }
  }

  // Recorders ----------------------------------------------------------------

  /**
   A recorder for the device in use; `forUploads` for the upload recorder of
   a thread (see upload()). A drawing recorder gets the recorder budget JS
   set, `budget` at most (see RNSkGpuBudgets). Called with the context lock
   held.
   */
  std::unique_ptr<skgpu::graphite::Recorder>
  makeRecorderLocked(bool forUploads = false,
                     size_t budget = RNSkGpuBudgets::kNoLimit) {
    auto *current = _current.load(std::memory_order_acquire);
    if (forUploads) {
      // Skia's default image provider, and no budget: the textures it makes
      // belong to the image cache, or to whoever asked for one. Graphite
      // keeps a texture that comes back to its recorder, for reuse, until the
      // recorder goes over budget (256 MB by default): with a budget, the
      // textures the image cache lets go of would stay on the GPU.
      skgpu::graphite::RecorderOptions options;
      options.fGpuBudgetInBytes = 0;
      return current->context->makeRecorder(options);
    }
    skgpu::graphite::RecorderOptions options;
    options.fGpuBudgetInBytes = RNSkGpuBudgets::recorder(budget);
    // The provider uploads through upload() (see ImageProvider), and serves
    // the recorder textures of the device in use only. The context is never
    // destroyed, so the capture is safe.
    options.fImageProvider = ImageProvider::Make(
        [this, generation = current->id](const SkImage *image, bool mipmapped) {
          try {
            return upload(sk_ref_sp(image), mipmapped);
          } catch (const std::exception &e) {
            // No recorder could be made: a failed upload, which the provider
            // remembers for a moment (see ImageProvider::Uploader).
            RNSkLogger::logToConsole("Uploading an image failed: %s", e.what());
            return ImageProvider::Upload{nullptr, generation};
          }
        },
        current->id);
    return current->context->makeRecorder(options);
  }

  /**
   Uploads a CPU image (decoded first when encoded) on the upload recorder of
   this thread and submits the upload (see MakeTextureImage), with the
   generation of the device it ran on (see ImageProvider::Upload): no texture
   when the upload failed or did not run. Throws when no recorder can be
   made.
   */
  ImageProvider::Upload upload(const sk_sp<SkImage> &image, bool mipmapped) {
    // A recorder of its own: snapping the recorder of this thread would also
    // submit what was recorded on it so far. It only uploads, so it keeps
    // Skia's default image provider rather than the image cache, which
    // uploads through here.
    auto &slot = uploadSlot();
    auto *recorder = currentRecorder(slot, /* forUploads= */ true);
    ImageProvider::Upload result;
    result.generation = slot.generation;
    auto texture =
        SkImages::TextureFromImage(recorder, image.get(), {mipmapped});
    if (texture == nullptr || !submitRecording(recorder)) {
      // Not run: the texture would hold nothing.
      return result;
    }
    result.texture = std::move(texture);
    return result;
  }

  /**
   The recorder in the slot, made for the device in use: one made for a
   lost device is retired first (see getRecorder), kept alive and known with
   its generation, so that a recording it snaps from now on is dropped (see
   submitRecording). Throws when none can be made.
   */
  skgpu::graphite::Recorder *currentRecorder(ThreadRecorder &slot,
                                             bool forUploads = false) {
    if (slot.recorder != nullptr &&
        slot.generation == _current.load(std::memory_order_acquire)->id) {
      return slot.recorder.get();
    }
    std::lock_guard<std::mutex> lock(_mutex);
    auto *current = _current.load(std::memory_order_acquire);
    auto recorder = makeRecorderLocked(forUploads);
    if (recorder == nullptr) {
      throw std::runtime_error("Failed to create graphite context");
    }
    if (slot.recorder != nullptr) {
      _retiredRecorders.push_back(std::move(slot.recorder));
    }
    _recorders[recorder.get()] = current->id;
    slot.recorder = std::move(recorder);
    slot.generation = current->id;
    return slot.recorder.get();
  }

  /**
   currentRecorder() for the drawing recorder of a thread, with the budget JS
   set (see RNSkGpuBudgets): applied, and what it holds published, at each
   use.
   */
  skgpu::graphite::Recorder *drawingRecorder(ThreadRecorder &slot) {
    auto *recorder = currentRecorder(slot);
    slot.budget.update(*recorder);
    return recorder;
  }

  /**
   The generation a thread's recorder was made for (see currentRecorder); 0
   for any other recorder. Called with the context lock held.
   */
  uint64_t generationOf(const skgpu::graphite::Recorder *recorder) const {
    auto it = _recorders.find(recorder);
    return it != _recorders.end() ? it->second : 0;
  }

  /** The slot of the calling thread's recorder (see getRecorder). */
  static ThreadRecorder &threadSlot() {
    static thread_local ThreadRecorder slot;
    return slot;
  }

  /** The slot of the calling thread's upload recorder (see upload()). */
  static ThreadRecorder &uploadSlot() {
    static thread_local ThreadRecorder slot;
    return slot;
  }

  /**
   What trimThreadRecorders() and purgeThreadRecorders() share: `freeDrawing`
   frees what the drawing recorder of the calling thread is to let go of.
   */
  template <typename FreeDrawing>
  static void freeFromThreadRecorders(FreeDrawing &&freeDrawing) {
    // Looked at first: the GPU is not probed for a thread that has nothing.
    auto &drawing = threadSlot();
    auto &uploads = uploadSlot();
    if (drawing.recorder == nullptr && uploads.recorder == nullptr) {
      return;
    }
    auto *instance = tryGetInstance();
    if (instance == nullptr) {
      return;
    }
    if (drawing.recorder != nullptr) {
      // Lets go of the recordings of views gone before they were presented.
      instance->runPendingUploads(drawing.recorder.get());
    }
    instance->checkFinishedWork();
    if (drawing.recorder != nullptr) {
      freeDrawing(*drawing.recorder);
    }
    if (uploads.recorder != nullptr) {
      // Not performDeferredCleanup(0): a resource it takes back from the
      // return queue counts as used at that moment, so it would keep every
      // texture the image cache let go of since the last call.
      uploads.recorder->freeGpuResources();
    }
    instance->checkFinishedWork();
    if (drawing.recorder != nullptr) {
      drawing.budget.update(*drawing.recorder);
    }
  }

  using RecordingOrder =
      RNSkRecordingOrder<skgpu::graphite::Recorder, skgpu::graphite::Recording,
                         RNSkGraphiteTargetInfo>;

  /**
   How many recordings of a recorder wait to run before their uploads run
   without them: what the recordings of views that never present hold on to
   is bounded.
   */
  static constexpr size_t kMaxTrackedRecordings = 64;

  /** See RNSkRecordingOrder::takeUpTo. */
  std::vector<RecordingOrder::Entry>
  takeRecordingsUpTo(const skgpu::graphite::Recording *recording) {
    std::lock_guard<std::mutex> lock(_recordingOrderMutex);
    return _recordingOrder.takeUpTo(recording);
  }

  /**
   Runs the uploads of every recording of `recorder`, the calling thread's,
   that did not run yet (see trackRecording).
   */
  void runPendingUploads(skgpu::graphite::Recorder *recorder) {
    RNSkGpuActivity::Scope activity;
    // Released after the lock.
    std::vector<RecordingOrder::Entry> entries;
    std::lock_guard<std::mutex> lock(_mutex);
    {
      std::lock_guard<std::mutex> orderLock(_recordingOrderMutex);
      entries = _recordingOrder.takeAll(recorder);
    }
    auto *current = _current.load(std::memory_order_acquire);
    if (entries.empty() || current->lost.load(std::memory_order_acquire)) {
      return;
    }
    runUploadsLocked(current, entries, recorder);
    current->context->submit();
  }

  /**
   Runs the recordings for their uploads only: replayed onto a texture like
   the one each was made for, with a clip outside of it, their passes on that
   texture are skipped. What they draw into textures of their own (layers)
   runs too: it may be cached as well. They are replayed in full when their
   view presents them. `recorder` is any of the calling thread's, to wrap the
   texture with. Called with the context lock held.
   */
  void runUploadsLocked(Generation *current,
                        const std::vector<RecordingOrder::Entry> &entries,
                        skgpu::graphite::Recorder *recorder) {
    sk_sp<SkSurface> surface;
    const RNSkGraphiteTargetInfo *surfaceTarget = nullptr;
    for (const auto &entry : entries) {
      if (surface == nullptr || *surfaceTarget != entry.target) {
        surface = makeReplayTargetLocked(current, entry.target, recorder);
        surfaceTarget = &entry.target;
      }
      if (surface == nullptr) {
        RNSkLogger::logToConsole("Graphite could not make a %dx%d texture to "
                                 "run the uploads of a recording",
                                 entry.target.width, entry.target.height);
        continue;
      }
      skgpu::graphite::InsertRecordingInfo info;
      info.fRecording = entry.recording.get();
      info.fTargetSurface = surface.get();
      info.fTargetClip = SkIRect::MakeXYWH(-1, -1, 1, 1);
      auto status = current->context->insertRecording(info);
      if (!static_cast<bool>(status)) {
        RNSkLogger::logToConsole(
            "Graphite rejected the uploads of a recording (InsertStatus %d): "
            "%s",
            static_cast<int>(
                static_cast<skgpu::graphite::InsertStatus::V>(status)),
            status.message().c_str());
      }
    }
  }

  /** A texture as `target` describes it. Called with the context lock held. */
  sk_sp<SkSurface> makeReplayTargetLocked(Generation *current,
                                          const RNSkGraphiteTargetInfo &target,
                                          skgpu::graphite::Recorder *recorder) {
    wgpu::TextureDescriptor descriptor;
    descriptor.size = {static_cast<uint32_t>(target.width),
                       static_cast<uint32_t>(target.height), 1};
    descriptor.format = DawnUtils::textureFormatForColorType(target.colorType);
    descriptor.usage = DawnUtils::DefaultTargetUsage;
    auto texture = current->backendContext.fDevice.CreateTexture(&descriptor);
    if (texture == nullptr) {
      return nullptr;
    }
    // The surface keeps a reference to the texture.
    return SkSurfaces::WrapBackendTexture(
        recorder, skgpu::graphite::BackendTextures::MakeDawn(texture.Get()),
        target.colorType, DawnUtils::viewColorSpace(target.useP3ColorSpace),
        nullptr);
  }

  /** The recorder of a thread that ended (see ThreadRecorder). */
  void forgetRecorder(const skgpu::graphite::Recorder *recorder) noexcept {
    std::lock_guard<std::mutex> lock(_mutex);
    _recorders.erase(recorder);
  }

  // Readbacks ----------------------------------------------------------------

  // Whether Dawn has to be asked for the device's queue to complete its
  // events. Not when it completes them as the GPU finishes, which it says
  // with a toggle that only the Metal backend sets (its command buffers
  // report their completion), and not for a device that could not be made.
  static bool needsPolling(const wgpu::Device &device) {
    if (device == nullptr) {
      return false;
    }
    for (const char *toggle : dawn::native::GetTogglesUsed(device.Get())) {
      if (std::strcmp(toggle, "spontaneous_queue_events") == 0) {
        return false;
      }
    }
    return true;
  }

  // How long the readback thread waits to be told before it asks Dawn
  // itself (see waitForGpu): a safety net where something tells it,
  // often where nothing does (no pump thread could be started).
  static constexpr std::chrono::milliseconds kReadbackRecheck{1000};
  static constexpr std::chrono::milliseconds kUnpolledReadbackRecheck{4};
  // After how long a readback still waiting for the GPU is logged, once.
  static constexpr std::chrono::seconds kReadbackStalled{5};

  // What the readback thread is told (see workDone).
  struct WorkDone {
    // Set by Dawn's callback, with _readbacksMutex held.
    std::atomic<bool> done{false};
    // Has the device asked until then, where nothing reports the GPU's
    // completions (see rnwgpu::DawnEventPump). Set before the callback is
    // registered, and let go of by it.
    std::shared_ptr<void> polling;
    // The callback's, which the readback thread asks Dawn about again when
    // it is not told within `recheck` (see waitForGpu).
    wgpu::Future future = {};
    std::chrono::milliseconds recheck = kReadbackRecheck;
  };

  // Has the readback thread told once the GPU is done with everything
  // submitted on the generation's queue so far; right away once the device
  // is lost. Nothing waits in Dawn for it: on Vulkan a wait for the queue
  // holds the list of its fences for as long as it lasts, which a submit
  // needs, so that a thread waiting there for a readback held up the frames
  // of every view (see isDone, and rnwgpu::DawnEventPump). Dawn calls back
  // instead, as soon as it learns that the work is done: by itself on Metal,
  // and elsewhere from a tick of the device, which the pump makes for as
  // long as the callback has not run. Called with the context lock held.
  std::shared_ptr<WorkDone> workDone(Generation *generation) {
    auto work = std::make_shared<WorkDone>();
    if (generation->polled) {
      try {
        work->polling = rnwgpu::DawnEventPump::shared().operationStarted(
            {generation->backendContext.fDevice.Get(), nullptr},
            [this, generation]() { return pollDevice(generation); });
      } catch (const std::system_error &) {
        // No thread to poll with: the readback thread asks Dawn itself,
        // every few milliseconds (see waitForGpu).
        work->recheck = kUnpolledReadbackRecheck;
      }
    }
    // The callback runs on any thread, also right here and inside Dawn's
    // device lock: it only tells the readback thread.
    work->future = generation->backendContext.fQueue.OnSubmittedWorkDone(
        wgpu::CallbackMode::AllowSpontaneous,
        [this, work](wgpu::QueueWorkDoneStatus, wgpu::StringView) {
          work->polling.reset();
          {
            std::lock_guard<std::mutex> lock(_readbacksMutex);
            work->done.store(true, std::memory_order_release);
          }
          _readbacksCondition.notify_all();
        });
    // Asked once, without waiting: Dawn submits the commands of its own that
    // the work may still wait for (what another thread had it write since
    // the last submit), which nothing else would do in an app that goes
    // idle, on Metal least of all, where nothing polls.
    wgpu::Instance(instance->Get()).WaitAny(work->future, 0);
    return work;
  }

  // A poll of the pump (see workDone): a tick of the generation's device,
  // which never waits, and returns whether Dawn has work left on it. With
  // the context lock held, because the tick also runs the Dawn callbacks of
  // Graphite, which belong to the thread using the context. A poll that
  // finds the lock taken leaves it at that: whoever holds it is drawing or
  // submitting, and a submit ticks the device too. So does one made during a
  // warmup step: the tick would wait for Dawn's device lock, which the step
  // holds to its end, with the context lock held, and hold up the frames of
  // every view meanwhile (see RNSkGpuActivity::BackgroundStep). On the pump's
  // thread.
  bool pollDevice(Generation *generation) {
    std::unique_lock<std::mutex> lock(_mutex, std::try_to_lock);
    if (!lock.owns_lock() ||
        RNSkGpuActivity::getInstance().isBackgroundStepRunning()) {
      return true;
    }
    return dawn::native::DeviceTick(generation->backendContext.fDevice.Get());
  }

  // What the readback thread waits for (see _readbacks).
  struct Readback {
    Generation *generation = nullptr;
    std::shared_ptr<WorkDone> done;
    // Set by the readback's callback (see readPixels), once it ran.
    std::shared_ptr<std::atomic<bool>> delivered;
    // The readback as GPU work in flight, until the last copy of this
    // entry goes: once delivered, or dropped (see RNSkGpuActivity).
    std::shared_ptr<RNSkGpuActivity::Scope> activity;
    // The times the context was asked without the callback having run.
    int retries = 0;
  };

  // Hands a readback to the readback thread, which the first one starts.
  void awaitReadback(Readback readback) {
    {
      std::lock_guard<std::mutex> lock(_readbacksMutex);
      _readbacks.push_back(std::move(readback));
    }
    std::call_once(_readbackThreadOnce, [this]() {
      std::thread([this]() { awaitReadbacks(); }).detach();
    });
    _readbacksCondition.notify_all();
  }

  // The readback thread: for each readback, in order, sleeps until told that
  // the GPU is done with it (see workDone), then has its context (the one it
  // was asked of: a generation since lost delivers its own) deliver the
  // result. In order is enough: the work of one queue completes in the order
  // it was submitted.
  void awaitReadbacks() {
#if defined(__APPLE__)
    pthread_setname_np("RNSkia Readback");
#elif defined(__ANDROID__)
    pthread_setname_np(pthread_self(), "RNSkia Readback");
#endif
    for (;;) {
      Readback readback;
      {
        std::unique_lock<std::mutex> lock(_readbacksMutex);
        _readbacksCondition.wait(lock,
                                 [this]() { return !_readbacks.empty(); });
        readback = _readbacks.front();
        _readbacks.pop_front();
        waitForGpu(lock, readback);
      }
      {
        std::lock_guard<std::mutex> lock(_mutex);
        tick();
        readback.generation->context->checkAsyncWorkCompletion();
        if (readback.delivered->load(std::memory_order_acquire)) {
          continue;
        }
        // Dawn may complete the mapping of the read buffer a tick after the
        // queue's work: the context is asked again after the queue's next
        // completion (which is immediate when it is idle).
        readback.done = workDone(readback.generation);
      }
      std::unique_lock<std::mutex> lock(_readbacksMutex);
      if (_readbacks.empty()) {
        // Nothing else to wait for in between: ask again shortly, less
        // often the longer it takes.
        lock.unlock();
        std::this_thread::sleep_for(
            std::chrono::milliseconds(readback.retries < 2 ? 1 : 4));
        lock.lock();
      }
      readback.retries++;
      _readbacks.push_back(readback);
    }
  }

  // Sleeps until the readback thread is told that the GPU is done with the
  // readback's work (see workDone). Each `recheck` without word, Dawn is
  // asked about it again, without waiting: the one ask of workDone is what
  // flushes the commands the work may wait for, and a readback left
  // unflushed would hold up every readback after it. Also how the work is
  // learned of when no pump thread could be started. Called with
  // _readbacksMutex held, which is let go of meanwhile: Dawn may run the
  // callback in the ask.
  void waitForGpu(std::unique_lock<std::mutex> &lock, Readback &readback) {
    const auto &work = readback.done;
    const auto isDone = [&work]() {
      return work->done.load(std::memory_order_acquire);
    };
    const auto since = std::chrono::steady_clock::now();
    bool logged = false;
    while (!_readbacksCondition.wait_for(lock, work->recheck, isDone)) {
      lock.unlock();
      wgpu::Instance(instance->Get()).WaitAny(work->future, 0);
      lock.lock();
      const auto waited = std::chrono::steady_clock::now() - since;
      if (!logged && !isDone() && waited >= kReadbackStalled) {
        logged = true;
        RNSkLogger::logToConsole(
            "React Native Skia: a readback has waited %lld s for the GPU.",
            static_cast<long long>(
                std::chrono::duration_cast<std::chrono::seconds>(waited)
                    .count()));
      }
    }
  }

  /**
   Lets the GPU work that finished release its resources (command buffers
   hold on to what they use until the context sees them done), and Dawn run
   the deletions it deferred until its next tick. Takes the context lock.
   */
  void checkFinishedWork() {
    std::lock_guard<std::mutex> lock(_mutex);
    tick();
    _current.load(std::memory_order_acquire)
        ->context->checkAsyncWorkCompletion();
  }

  // Processes the instance's events: the completions of every device on it.
  void tick() {
    const auto &backendContext =
        _current.load(std::memory_order_acquire)->backendContext;
    if (backendContext.fTick) {
      backendContext.fTick(backendContext.fInstance);
    }
  }

  // Construction -------------------------------------------------------------

  DawnContext() {
    // No dawnProcSetProcs() here: the monolithic libwebgpu_dawn (shared with
    // react-native-webgpu) exposes the real wgpu* C entry points directly
    // rather than the settable dawn_proc trampoline, which it does not ship.
    static const auto kTimedWaitAny = wgpu::InstanceFeatureName::TimedWaitAny;

    wgpu::InstanceDescriptor instanceDesc{.requiredFeatureCount = 1,
                                          .requiredFeatures = &kTimedWaitAny};

    // For limits:
    wgpu::InstanceLimits limits{.timedWaitAnyMaxCount = 64};
    instanceDesc.requiredLimits = &limits;

    // When webgpu adopts this instance (rnskia_getWGPUInstance), its
    // external-texture path expects experimental adapter features to be
    // visible. These only un-hide features in adapter.features.
    static const char *const kInstanceToggles[] = {
        "allow_unsafe_apis",
        "expose_wgsl_experimental_features",
#if defined(__ANDROID__)
        // Dawn applies this only to ImgTec devices during adapter discovery.
        "vulkan_relax_max_inter_stage_shader_variables",
#endif
    };
    wgpu::DawnTogglesDescriptor instanceToggles;
    instanceToggles.enabledToggleCount = std::size(kInstanceToggles);
    instanceToggles.enabledToggles = kInstanceToggles;
    instanceDesc.nextInChain = &instanceToggles;

    // Dawn reports why it drops an adapter only through this callback (see
    // DawnUtils::InstanceWarnings); it replaces Dawn's default, which wrote
    // to the system log only.
    dawn::native::DawnInstanceDescriptor dawnInstanceDesc;
    dawnInstanceDesc.loggingCallbackInfo.callback = &DawnUtils::onInstanceLog;
    instanceToggles.nextInChain = &dawnInstanceDesc;

    instance = std::make_unique<dawn::native::Instance>(&instanceDesc);

    // The first device skips Dawn's validation in release builds; the ones
    // replacing a lost device are validated (see recover).
    _current.store(createGeneration(/* validate= */ false),
                   std::memory_order_release);
  }

  // Never run: the context lives as long as the process (see probe).
  ~DawnContext() = default;

  // The instance outlives every device made on it.
  std::unique_ptr<dawn::native::Instance> instance;

  // The device in use, and the ones it replaced, kept for what still points
  // at them (see Generation). Written under _mutex; read on every frame of
  // every view (isDeviceLost, isCurrent), hence atomic.
  std::atomic<Generation *> _current{nullptr};
  std::shared_ptr<const GpuCapabilities> _capabilities; // Guarded by _mutex.
  std::vector<Generation *> _retired;
  // Held while Dawn is asked to free memory of a device (see
  // reduceMemoryUsage) and while one is destroyed. Taken before _mutex.
  std::mutex _destroyMutex;
  uint64_t _lastGenerationId = 0;
  // Guards every Context operation, and the replacement of the device.
  std::mutex _mutex;

  // The loss records of the generations and the recovery backoff (see
  // scheduleRecovery). Taken by Dawn's loss callback, possibly inside a
  // Context operation: never wait for _mutex while holding it.
  std::mutex _lostMutex;
  int _failedRecoveries = 0;
  static constexpr int kMaxFailedRecoveries = 6;
  static constexpr auto kShortLived = std::chrono::seconds(5);

  // The recorders of the threads (see currentRecorder), with the generation
  // each was made for, and the ones retired, kept alive. Guarded by _mutex.
  std::unordered_map<const skgpu::graphite::Recorder *, uint64_t> _recorders;
  std::vector<std::unique_ptr<skgpu::graphite::Recorder>> _retiredRecorders;
  // The recordings of the threads' recorders that did not run yet (see
  // trackRecording). A lock of its own, taken after _mutex, so that a render
  // thread does not wait for a submit to remember a recording.
  std::mutex _recordingOrderMutex;
  RecordingOrder _recordingOrder;

  // The readbacks waiting for the GPU, for the readback thread (see
  // readPixels and awaitReadbacks); the thread is started by the first one.
  // A recording whose completion is awaited is one too (see
  // submitRecordingAsync).
  std::once_flag _readbackThreadOnce;
  std::mutex _readbacksMutex;
  std::condition_variable _readbacksCondition;
  std::deque<Readback> _readbacks;
};

} // namespace RNSkia
