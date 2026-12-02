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

// The number of polls once they have stopped coming.
int settled(const std::atomic<int> &polls) {
  int last = polls.load();
  for (;;) {
    std::this_thread::sleep_for(milliseconds(60));
    const int now = polls.load();
    if (now == last) {
      return now;
    }
    last = now;
  }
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
  std::this_thread::sleep_for(milliseconds(100));
  expect(polls.load() == after, "nothing polls once the operation is over");
}

void aPollMayEndItsOperation() {
  DawnEventPump pump;
  std::atomic<int> polls{0};
  std::shared_ptr<void> operation;
  operation = pump.operationStarted(kDevice, [&] {
    // What a work-done callback run by the tick does.
    polls++;
    operation.reset();
    return false;
  });
  expect(eventually([&polls] { return polls >= 1; }),
         "the operation's device is polled");
  const int after = settled(polls);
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
