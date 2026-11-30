#include "RNSkGpuPurge.h"

#include <exception>
#include <thread>

#include "RNDawnContext.h"
#include "RNSkGpuActivity.h"
#include "utils/RNSkLog.h"

namespace RNSkia {

void RNSkGpuPurge::post(Request request) noexcept {
  auto *context = DawnContext::peekInstance();
  if (context == nullptr) {
    return;
  }
  auto &state = getState();
  {
    std::lock_guard<std::mutex> lock(state.mutex);
    state.pending = merge(state.pending, request);
    if (state.running) {
      return;
    }
    state.running = true;
  }
  try {
    std::thread([context]() { runRequests(context); }).detach();
  } catch (const std::exception &e) {
    RNSkLogger::logToConsole("Purging GPU resources failed: %s", e.what());
    std::lock_guard<std::mutex> lock(state.mutex);
    state.running = false;
  }
}

void RNSkGpuPurge::runRequests(DawnContext *context) noexcept {
  auto &state = getState();
  for (;;) {
    Request running;
    {
      std::lock_guard<std::mutex> lock(state.mutex);
      if (!state.pending.has_value()) {
        state.running = false;
        return;
      }
      running = *state.pending;
      state.pending.reset();
    }
    switch (running) {
    case Request::kNow:
      runPurge(context);
      break;
    case Request::kWhenIdle:
      runPasses(context, Request::kWhenIdle);
      break;
    }
  }
}

void RNSkGpuPurge::runPurge(DawnContext *context) noexcept {
  RNSkThreadPool::getInstance().requestIdleTask();
  runPasses(context, Request::kNow);
  std::this_thread::sleep_for(kRenderThreadsDelay);
  runPasses(context, Request::kNow);
}

void RNSkGpuPurge::runPasses(DawnContext *context, Request running) noexcept {
  auto &state = getState();
  auto &activity = RNSkGpuActivity::getInstance();
  for (int pass = 0; pass < kMaxPasses;) {
#if defined(__APPLE__)
    // iOS refuses GPU work in the background: the passes go on once the app
    // is back.
    DawnContext::waitForForeground();
#endif
    std::optional<Request> pending;
    {
      std::lock_guard<std::mutex> lock(state.mutex);
      pending = state.pending;
    }
    switch (nextPass(running, pending, activity.isIdle(kIdleTime))) {
    case Pass::kYieldToPurge:
      return;
    case Pass::kWaitForIdle:
      std::this_thread::sleep_for(kIdleTime);
      continue;
    case Pass::kRun:
      break;
    }
    if (!context->reduceMemoryUsage()) {
      return;
    }
    pass++;
    std::this_thread::sleep_for(kPassInterval);
  }
}

} // namespace RNSkia
