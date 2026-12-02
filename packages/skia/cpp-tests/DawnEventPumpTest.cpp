// Host-side check that rnwgpu::DawnEventPump, the file shared with React
// Native WebGPU (see cpp/rnwgpu/README.md), does what the readback thread
// relies on (see RNDawnContext.h and run.sh): it polls a device for as long as
// an operation is in flight on it and no longer, and a poll may end the
// operation it polls for, which is what Dawn's callback does from a tick. The
// pump's own behaviour (its intervals, the lazy polls after a submit, where a
// poll is dropped) is covered by the suite next to the original,
// packages/webgpu/tests/cpp/DawnEventPumpTest.cpp.

#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <mutex>
#include <thread>

#include "rnwgpu/DawnEventPump.h"

namespace {

using rnwgpu::DawnEventPump;
using std::chrono::milliseconds;

int failures = 0;

void expect(bool condition, const char *what) {
  if (!condition) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    failures++;
  }
}

template <typename Predicate> bool eventually(Predicate predicate) {
  const auto deadline = std::chrono::steady_clock::now() + milliseconds(5000);
  while (!predicate()) {
    if (std::chrono::steady_clock::now() > deadline) {
      return false;
    }
    std::this_thread::sleep_for(std::chrono::microseconds(200));
  }
  return true;
}

// The number of polls once they have stopped coming, or -1 when they keep
// coming for longer than 5 s.
int settled(const std::atomic<int> &polls) {
  const auto deadline = std::chrono::steady_clock::now() + milliseconds(5000);
  int last = polls.load();
  while (std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(milliseconds(60));
    const int now = polls.load();
    if (now == last) {
      return now;
    }
    last = now;
  }
  return -1;
}

int device = 0;
const DawnEventPump::Source kDevice{&device, nullptr};

void pollsWhileAnOperationIsInFlightAndNoLonger() {
  DawnEventPump pump;
  std::atomic<int> polls{0};
  auto operation = pump.operationStarted(kDevice, [&polls] {
    polls++;
    return true;
  });
  expect(operation != nullptr, "an operation has a token");
  expect(eventually([&polls] { return polls >= 5; }),
         "a device is polled while an operation is in flight");
  operation.reset();
  const int after = settled(polls);
  expect(after >= 0, "the polls stop once the operation is over");
  std::this_thread::sleep_for(milliseconds(100));
  expect(polls.load() == after, "nothing polls once the operation is over");
}

void aPollMayEndItsOperation() {
  DawnEventPump pump;
  std::atomic<int> polls{0};
  // The token is stored before a poll can end it: the first poll may come
  // before operationStarted has returned it.
  std::mutex mutex;
  std::shared_ptr<void> operation;
  {
    std::lock_guard<std::mutex> lock(mutex);
    operation = pump.operationStarted(kDevice, [&] {
      // What a work-done callback run by the tick does.
      polls++;
      std::shared_ptr<void> ended;
      {
        std::lock_guard<std::mutex> lock(mutex);
        ended.swap(operation);
      }
      return false;
    });
  }
  expect(eventually([&polls] { return polls >= 1; }),
         "the operation's device is polled");
  const int after = settled(polls);
  expect(after >= 0, "the polls stop when a poll ended the operation");
  std::this_thread::sleep_for(milliseconds(100));
  expect(polls.load() == after,
         "the polls stop when a poll ended the operation");
}

} // namespace

int main() {
  pollsWhileAnOperationIsInFlightAndNoLonger();
  aPollMayEndItsOperation();
  if (failures > 0) {
    return 1;
  }
  std::printf("DawnEventPumpTest: passed\n");
  return 0;
}
