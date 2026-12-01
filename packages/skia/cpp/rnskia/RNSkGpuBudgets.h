#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <limits>

#include "include/gpu/graphite/ContextOptions.h"
#include "include/gpu/graphite/Recorder.h"

namespace RNSkia {

/**
 * Skia.setGpuBudgets() and Skia.getGpuMemory(): the GPU budgets JS sets, and
 * what the recorders hold against them.
 *
 * A budget is how much GPU memory Graphite keeps cached for reuse before it
 * frees the oldest: the context's (ContextOptions::fGpuBudgetInBytes), each
 * drawing recorder's (RecorderOptions::fGpuBudgetInBytes) and the image
 * cache's (see ImageProvider). The defaults are Graphite's and the image
 * cache's own.
 *
 * A recorder belongs to the thread that records on it: only that thread may
 * change its budget or read what it holds. So each one does both itself, on
 * its next use and after a trim (see RNSkRecorderBudget), and publishes what
 * it holds here: what JS reads is the sum of the latest figures.
 */
class RNSkGpuBudgets {
public:
  /** The budget of the Graphite context, for the contexts made from now on.
   */
  static size_t context() noexcept {
    return contextBudget().load(std::memory_order_acquire);
  }
  static void setContext(size_t bytes) noexcept {
    contextBudget().store(bytes, std::memory_order_release);
  }

  /**
   The budget of a drawing recorder that asks for `limit` at most: an
   offscreen surface asks for one sized from its pixels (see
   RNSkSurfaceRecorder), the others for no limit, and get the recorder budget
   JS set.
   */
  static size_t recorder(size_t limit = kNoLimit) noexcept {
    return std::min(limit, recorderBudget().load(std::memory_order_acquire));
  }
  static void setRecorder(size_t bytes) noexcept {
    recorderBudget().store(bytes, std::memory_order_release);
  }

  /** What the live drawing recorders hold, and their budgets, summed. */
  static size_t recorderBytes() noexcept {
    return totals().bytes.load(std::memory_order_acquire);
  }
  static size_t recorderBudgets() noexcept {
    return totals().budgets.load(std::memory_order_acquire);
  }

  static constexpr size_t kNoLimit = std::numeric_limits<size_t>::max();

private:
  friend class RNSkRecorderBudget;

  struct Totals {
    std::atomic<size_t> bytes{0};
    std::atomic<size_t> budgets{0};
  };

  static std::atomic<size_t> &contextBudget() noexcept {
    static std::atomic<size_t> bytes{
        skgpu::graphite::ContextOptions::kDefaultContextBudget};
    return bytes;
  }

  static std::atomic<size_t> &recorderBudget() noexcept {
    static std::atomic<size_t> bytes{
        skgpu::graphite::RecorderOptions::kDefaultRecorderBudget};
    return bytes;
  }

  // Never destroyed: a thread's recorder goes with the thread, possibly
  // during process teardown.
  static Totals &totals() noexcept {
    static auto *instance = new Totals();
    return *instance;
  }

  // Moves `total` from `from` to `to`.
  static void adjust(std::atomic<size_t> &total, size_t from,
                     size_t to) noexcept {
    if (to > from) {
      total.fetch_add(to - from, std::memory_order_acq_rel);
    } else if (from > to) {
      total.fetch_sub(from - to, std::memory_order_acq_rel);
    }
  }
};

/**
 * The budget of one drawing recorder, kept beside it: update() adopts the
 * budget JS set since and publishes what the recorder holds (see
 * RNSkGpuBudgets). Called by the thread using the recorder, while nothing
 * else does. What it published is taken back when it goes.
 */
class RNSkRecorderBudget {
public:
  /** `limit` as for RNSkGpuBudgets::recorder(). */
  explicit RNSkRecorderBudget(size_t limit = RNSkGpuBudgets::kNoLimit)
      : _limit(limit) {}

  RNSkRecorderBudget(const RNSkRecorderBudget &) = delete;
  RNSkRecorderBudget &operator=(const RNSkRecorderBudget &) = delete;

  ~RNSkRecorderBudget() { publish(0, 0); }

  /** The budget to make the recorder with. */
  size_t budget() const noexcept { return RNSkGpuBudgets::recorder(_limit); }

  void update(skgpu::graphite::Recorder &recorder) {
    const auto wanted = budget();
    // Frees the oldest of what the recorder keeps when lowered.
    if (recorder.maxBudgetedBytes() != wanted) {
      recorder.setMaxBudgetedBytes(wanted);
    }
    publish(recorder.currentBudgetedBytes(), wanted);
  }

private:
  void publish(size_t bytes, size_t budget) noexcept {
    auto &totals = RNSkGpuBudgets::totals();
    RNSkGpuBudgets::adjust(totals.bytes, _bytes, bytes);
    RNSkGpuBudgets::adjust(totals.budgets, _budget, budget);
    _bytes = bytes;
    _budget = budget;
  }

  const size_t _limit;
  // What this recorder last published.
  size_t _bytes = 0;
  size_t _budget = 0;
};

} // namespace RNSkia
