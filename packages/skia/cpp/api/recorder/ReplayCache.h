#pragma once

#include <atomic>
#include <mutex>

namespace RNSkia {

/**
 * What the replays of a canvas share. The commands keep the Skia objects they
 * derive from their properties (the blob of a text) from one replay to the
 * next, so that a replay only rebuilds what changed. They keep them for as
 * long as they are drawn, in however many recordings (see NodeStore).
 *
 * One replay uses them at a time, the one that holds the lease. A replay
 * without it (a snapshot drawn while the render thread replays) draws the
 * same thing: the commands then build what they need. It never waits.
 */
class ReplayCache {
public:
  /** What a command keeps. */
  struct Entry {
    virtual ~Entry() = default;
  };

  class Lease {
  public:
    explicit Lease(ReplayCache &cache)
        : _cache(cache),
          _taken(!cache._taken.test_and_set(std::memory_order_acquire)) {}
    ~Lease() {
      if (_taken) {
        _cache._taken.clear(std::memory_order_release);
      }
    }
    Lease(const Lease &) = delete;
    Lease &operator=(const Lease &) = delete;

    explicit operator bool() const { return _taken; }

  private:
    ReplayCache &_cache;
    const bool _taken;
  };

  /**
   * For the commands that draw through an object that drawing changes (see
   * DrawingCtx::statefulResources): held for the time of that one draw.
   */
  std::mutex statefulResources;

private:
  std::atomic_flag _taken;
};

} // namespace RNSkia
