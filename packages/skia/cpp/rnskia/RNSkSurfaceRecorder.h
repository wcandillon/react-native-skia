#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

#include "RNDawnContext.h"
#include "RNSkDeviceUses.h"
#include "RNSkGpuBudgets.h"

#include "include/gpu/graphite/GraphiteTypes.h"
#include "include/gpu/graphite/Recorder.h"

namespace RNSkia {

/**
 * The Graphite recorder of one offscreen surface JS made
 * (Skia.Surface.MakeOffscreen, MakeFromGPUTexture).
 *
 * A recorder has a single owner. A surface that borrowed the recorder of the
 * thread that made it (DawnContext::getRecorder) would race with that thread
 * as soon as another one draws into it, a worklet for instance. So each
 * surface owns its recorder, and whichever thread uses the surface uses the
 * recorder: one thread at a time, as for the surface itself.
 *
 * The recorder must outlive the surface (see SurfaceAndRecorder). One made
 * for a GPU device lost since submits nothing (see DawnContext::generation),
 * and once that device is destroyed nothing is drawn into it (see use).
 */
class RNSkSurfaceRecorder {
public:
  struct Made {
    std::shared_ptr<RNSkSurfaceRecorder> recorder;
    RNSkDeviceUses::Use use;
  };

  /**
   The recorder of a surface of that size, for the GPU device in use, with a
   Use of that device to make the surface under (see
   DawnContext::makeRecorder). Throws when none can be made. Any thread.
   */
  static Made Make(int width, int height) {
    const auto limit = budgetFor(width, height);
    auto made = DawnContext::getInstance().makeRecorder(limit);
    return {std::shared_ptr<RNSkSurfaceRecorder>(
                new RNSkSurfaceRecorder(std::move(made.recorder), limit)),
            std::move(made.use)};
  }

  skgpu::graphite::Recorder *get() const { return _own.recorder.get(); }

  /** The uses of the GPU device the recorder records on. */
  RNSkDeviceUses &deviceUses() const { return *_own.deviceUses; }

  /**
   A use of the recorder's device for a call into the surface or its
   recorder, unless that device is destroyed: none then, and the call is
   not made. Called by the thread using the surface.
   */
  std::optional<RNSkDeviceUses::Use> use() const {
    return _own.deviceUses->useUnlessDestroyed();
  }

  /**
   Lets go of the recorder of a destroyed device before the surface goes:
   Graphite flushes what a surface holds into its recorder as the surface
   goes, into buffers the destruction freed, unless the recorder went first
   and abandoned it. Called once the device is destroyed (see
   RNSkDeviceUses::afterDestroy), by whichever thread lets go of the surface.
   */
  void abandon() {
    std::call_once(_abandoned, [this]() { _own.recorder.reset(); });
  }

  /** The GPU device the recorder was made for (see DawnContext::generation). */
  uint64_t generation() const { return _own.generation; }

  /** Something is about to be drawn into the surface (see flushIfDirty). */
  void markDirty() { _dirty = true; }

  /**
   surface.flush(): snaps what was drawn into the surface and submits it to
   the GPU. Returns whether it runs (see DawnContext::submitRecording).
   Called by the thread using the surface.
   */
  bool flush(
      skgpu::graphite::SyncToCpu syncToCpu = skgpu::graphite::SyncToCpu::kNo) {
    _dirty = false;
    auto use = this->use();
    if (!use) {
      return false;
    }
    const bool submitted = DawnContext::getInstance().submitRecording(
        _own.recorder.get(), _own.generation, syncToCpu);
    trimIfDue();
    return submitted;
  }

  /**
   surface.flushAsync(): flush(), with `callback` called exactly once: with
   an empty string once the GPU has run what was drawn into the surface, or
   with what lost it (see DawnContext::submitRecordingAsync, which says where
   the callback runs). Called by the thread using the surface.
   */
  void flushAsync(std::function<void(std::string)> callback) {
    _dirty = false;
    auto use = this->use();
    if (!use) {
      callback(DawnContext::kDeviceLost);
      return;
    }
    DawnContext::getInstance().submitRecordingAsync(
        _own.recorder.get(), _own.generation, std::move(callback));
    trimIfDue();
  }

  /**
   flush(), unless nothing was drawn since the last one. For a surface about
   to go: what is not submitted by then is lost with the recorder, and the
   texture may outlive both (asImage(), MakeFromGPUTexture).
   */
  void flushIfDirty() {
    if (_dirty) {
      flush();
    }
  }

private:
  /**
   After a flush. Trimmed, throttled: the scratch textures the recorder
   cached and did not use for a while go. The images the drawing uploaded
   went through the upload recorder of this thread, not this one.
   */
  void trimIfDue() {
    const auto now = std::chrono::steady_clock::now();
    if (now - _lastTrim >= DawnContext::kThreadTrimDelay) {
      _lastTrim = now;
      _own.recorder->performDeferredCleanup(DawnContext::kThreadTrimDelay);
    }
    _budget.update(*_own.recorder);
    DawnContext::trimThreadIfDue();
  }

  RNSkSurfaceRecorder(DawnContext::OwnRecorder own, size_t limit)
      : _own(std::move(own)), _budget(limit) {
    _budget.update(*_own.recorder);
  }

  /**
   The GPU budget of the recorder: what it may keep cached for reuse. The
   layers and blurs of a surface take textures of its size, several at once,
   hence 8 times its pixels, and no less than 32 MB. Graphite's default (256
   MB, made for a thread's whole content) is the most it gets, and the
   recorder budget JS set too (see RNSkGpuBudgets).
   */
  static size_t budgetFor(int width, int height) {
    constexpr uint64_t kMin = 32 * 1024 * 1024;
    // 64 bits: the product overflows a 32-bit size_t.
    const auto bytes = static_cast<uint64_t>(std::max(width, 0)) *
                       static_cast<uint64_t>(std::max(height, 0)) * 4;
    return static_cast<size_t>(std::clamp<uint64_t>(
        bytes * 8, kMin,
        skgpu::graphite::RecorderOptions::kDefaultRecorderBudget));
  }

  DawnContext::OwnRecorder _own;
  // Applied and published after each flush (see trimIfDue).
  RNSkRecorderBudget _budget;
  std::once_flag _abandoned;
  // Whether something was drawn and not submitted. A new surface is dirty:
  // its initial clear is yet to be submitted.
  bool _dirty = true;
  // The latest trim (see flush).
  std::chrono::steady_clock::time_point _lastTrim =
      std::chrono::steady_clock::now();
};

} // namespace RNSkia
