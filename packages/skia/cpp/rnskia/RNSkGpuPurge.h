#pragma once

#include <chrono>
#include <mutex>
#include <optional>

#include "RNSkThreadPool.h"

namespace RNSkia {

class DawnContext;

/**
 * Gives the GPU memory nothing uses back to the system: Dawn keeps the memory
 * of disposed surfaces and images for reuse otherwise. What is alive keeps
 * its content and its caches. Two requests (see Request):
 *
 *   - a purge: Skia.purgeGpuResources(), which the system also brings about
 *     when it is short of memory and, on Android, when the app goes to the
 *     background. The platform only reports what the system said
 *     (onMemoryWarning, onLowMemory, onTrimMemory): whether it calls for a
 *     purge is decided here.
 *   - a release once idle (requestWhenIdle): whatever hands Dawn GPU memory
 *     asks for it back, a render thread's trim, a window letting go of its
 *     surface, a recorder's end. Dawn is asked once the frames left the GPU
 *     idle for kIdleTime: the frames that follow would allocate again what
 *     it gave up.
 *
 * A request returns at once. The work runs on a thread of its own, started
 * by a request and gone once done; a request made while it runs is served
 * by one more run of the same thread, however many came in, a purge
 * covering a release (see merge).
 *
 * A purge's run:
 *   1. asks the render threads to free what their recorders hold (their
 *      idle task, see RNSkGraphiteProducer);
 *   2. has Dawn free what it can now (DawnContext::reduceMemoryUsage);
 *   3. does that once more after the render threads did.
 * A release's run is step 2, each pass once the frames left the GPU idle
 * (see nextPass).
 */
class RNSkGpuPurge {
public:
  /** The requests, a later one covering those before it (see merge). */
  enum class Request { kWhenIdle, kNow };

  /** What a run does before its next pass (see nextPass). */
  enum class Pass { kRun, kWaitForIdle, kYieldToPurge };

  /**
   Skia.purgeGpuResources(), after the caller purged its own recorders. Any
   thread. Nothing happens before the GPU is first used.
   */
  static void request() noexcept { post(Request::kNow); }

  /**
   Asks for the GPU memory just handed to Dawn back once the frames left the
   GPU idle. Any thread, a destructor's included. Nothing happens before the
   GPU is first used.
   */
  static void requestWhenIdle() noexcept { post(Request::kWhenIdle); }

  /**
   iOS, UIApplicationDidReceiveMemoryWarningNotification: the system is short
   of memory, and ends the apps that hold the most of it first. Any thread.
   */
  static void onMemoryWarning() noexcept { request(); }

  /**
   Android, ComponentCallbacks.onLowMemory(): the whole system is short of
   memory. Any thread.
   */
  static void onLowMemory() noexcept { request(); }

  /**
   Android, ComponentCallbacks2.onTrimMemory(): purges from
   kTrimMemoryUiHidden, which is each time the app goes to the background.
   Any thread.
   */
  static void onTrimMemory(int level) noexcept {
    if (level >= kTrimMemoryUiHidden) {
      request();
    }
  }

  /** The request pending once `incoming` comes. */
  static constexpr Request merge(std::optional<Request> pending,
                                 Request incoming) noexcept {
    return pending.has_value() && *pending > incoming ? *pending : incoming;
  }

  /**
   What the run of `running` does before its next pass, with `pending` the
   request that came since it started, and `gpuIdle` whether the frames left
   the GPU idle for kIdleTime. A purge yielded to serves the release too.
   */
  static constexpr Pass nextPass(Request running,
                                 std::optional<Request> pending,
                                 bool gpuIdle) noexcept {
    if (running == Request::kNow) {
      return Pass::kRun;
    }
    if (pending == Request::kNow) {
      return Pass::kYieldToPurge;
    }
    return gpuIdle ? Pass::kRun : Pass::kWaitForIdle;
  }

private:
  /**
   A round of passes asks Dawn again for as long as it says deletions are
   pending on submitted work, this many times at most and this far apart:
   about a second in all.
   */
  static constexpr int kMaxPasses = 10;
  static constexpr std::chrono::milliseconds kPassInterval{100};

  /**
   How long the frames leave the GPU idle before a release asks Dawn, and how
   often a release waiting for it looks again (see RNSkGpuActivity::isIdle).
   */
  static constexpr std::chrono::milliseconds kIdleTime{1000};

  /**
   How long a purge waits for the render threads between its two rounds of
   passes: they run their idle task RNSkThreadPool::kIdleDelay after the
   request, and what they free reaches Dawn shortly after.
   */
  static constexpr std::chrono::milliseconds kRenderThreadsDelay =
      std::chrono::milliseconds(RNSkThreadPool::kIdleDelay) +
      std::chrono::milliseconds(500);

  /**
   ComponentCallbacks2.TRIM_MEMORY_UI_HIDDEN: the app is no longer visible.
   It draws nothing there, and the system ends the processes in the
   background that hold the most memory first. The system sends it each time
   the app leaves the foreground, and it may be all it sends:
   TRIM_MEMORY_BACKGROUND did not come to an app left in the background
   until it was cached and frozen (a Samsung on Android 17). The levels
   below this one are for an app in the foreground, and are no longer sent
   since Android 14.
   */
  static constexpr int kTrimMemoryUiHidden = 20;

  struct State {
    std::mutex mutex;
    // Whether the purge thread is alive.
    bool running = false;
    // The request that came since the thread last started a run, if any.
    std::optional<Request> pending;
  };

  // Never destroyed: a request may come while the process exits.
  static State &getState() noexcept {
    static auto *state = new State();
    return *state;
  }

  // Notes the request and starts the purge thread unless it is alive.
  static void post(Request request) noexcept;
  // The purge thread: runs until no request is pending.
  static void runRequests(DawnContext *context) noexcept;
  // A purge's run (see the class).
  static void runPurge(DawnContext *context) noexcept;
  // A round of passes: Dawn frees what it can, again for as long as it says
  // deletions are pending on submitted work, each pass as nextPass says.
  static void runPasses(DawnContext *context, Request running) noexcept;
};

} // namespace RNSkia
