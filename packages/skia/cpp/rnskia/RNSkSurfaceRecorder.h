#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "RNDawnContext.h"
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
 * for a GPU device lost since submits nothing (see DawnContext::generation).
 */
class RNSkSurfaceRecorder {
public:
  /**
   The recorder of a surface of that size, for the GPU device in use. Throws
   when none can be made. Any thread.
   */
  static std::shared_ptr<RNSkSurfaceRecorder> Make(int width, int height) {
    uint64_t generation = 0;
    const auto limit = budgetFor(width, height);
    auto recorder = DawnContext::getInstance().makeRecorder(limit, &generation);
    return std::shared_ptr<RNSkSurfaceRecorder>(
        new RNSkSurfaceRecorder(std::move(recorder), generation, limit));
  }

  skgpu::graphite::Recorder *get() const { return _recorder.get(); }

  /** The GPU device the recorder was made for (see DawnContext::generation). */
  uint64_t generation() const { return _generation; }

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
    const bool submitted = DawnContext::getInstance().submitRecording(
        _recorder.get(), _generation, syncToCpu);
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
    DawnContext::getInstance().submitRecordingAsync(
        _recorder.get(), _generation, std::move(callback));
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
      _recorder->performDeferredCleanup(DawnContext::kThreadTrimDelay);
    }
    _budget.update(*_recorder);
    DawnContext::trimThreadIfDue();
  }

  RNSkSurfaceRecorder(std::unique_ptr<skgpu::graphite::Recorder> recorder,
                      uint64_t generation, size_t limit)
      : _recorder(std::move(recorder)), _generation(generation),
        _budget(limit) {
    _budget.update(*_recorder);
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

  std::unique_ptr<skgpu::graphite::Recorder> _recorder;
  // The GPU device the recorder was made for (see DawnContext::generation).
  uint64_t _generation;
  // Applied and published after each flush (see trimIfDue).
  RNSkRecorderBudget _budget;
  // Whether something was drawn and not submitted. A new surface is dirty:
  // its initial clear is yet to be submitted.
  bool _dirty = true;
  // The latest trim (see flush).
  std::chrono::steady_clock::time_point _lastTrim =
      std::chrono::steady_clock::now();
};

} // namespace RNSkia
