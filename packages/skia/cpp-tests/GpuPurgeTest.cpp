// Host-side check of RNSkia::RNSkGpuPurge's decisions (see run.sh): which
// request a pending one becomes when another comes, and whether a run's next
// pass asks Dawn now, waits for the frames to leave the GPU idle, or gives way
// to a purge.

#include <cstdio>
#include <optional>

#include "rnskia/RNSkGpuPurge.h"

namespace {

using RNSkia::RNSkGpuPurge;
using Pass = RNSkGpuPurge::Pass;
using Request = RNSkGpuPurge::Request;

int failures = 0;

void expect(bool condition, const char *what) {
  if (!condition) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    failures++;
  }
}

void aRequestWithNothingPendingIsPending() {
  expect(RNSkGpuPurge::merge(std::nullopt, Request::kWhenIdle) ==
             Request::kWhenIdle,
         "a release once idle is pending when nothing was");
  expect(RNSkGpuPurge::merge(std::nullopt, Request::kNow) == Request::kNow,
         "a purge is pending when nothing was");
}

void aPurgeCoversARelease() {
  expect(RNSkGpuPurge::merge(Request::kWhenIdle, Request::kNow) ==
             Request::kNow,
         "a purge replaces a pending release once idle");
  expect(RNSkGpuPurge::merge(Request::kNow, Request::kWhenIdle) ==
             Request::kNow,
         "a release once idle leaves a pending purge as it is");
  expect(RNSkGpuPurge::merge(Request::kWhenIdle, Request::kWhenIdle) ==
             Request::kWhenIdle,
         "a release once idle merges with a pending one");
}

void aPurgeAsksDawnWhateverTheFramesDo() {
  expect(RNSkGpuPurge::nextPass(Request::kNow, std::nullopt, false) ==
             Pass::kRun,
         "a purge asks Dawn while the frames use the GPU");
  expect(RNSkGpuPurge::nextPass(Request::kNow, Request::kNow, true) ==
             Pass::kRun,
         "a purge goes on when another is pending");
}

void aReleaseAsksDawnOnlyOnceTheFramesLeftTheGpuIdle() {
  expect(RNSkGpuPurge::nextPass(Request::kWhenIdle, std::nullopt, false) ==
             Pass::kWaitForIdle,
         "a release waits while the frames use the GPU");
  expect(RNSkGpuPurge::nextPass(Request::kWhenIdle, std::nullopt, true) ==
             Pass::kRun,
         "a release asks Dawn once the frames left the GPU idle");
  expect(RNSkGpuPurge::nextPass(Request::kWhenIdle, Request::kWhenIdle, true) ==
             Pass::kRun,
         "a release goes on when another release is pending");
}

void aReleaseGivesWayToAPurge() {
  expect(RNSkGpuPurge::nextPass(Request::kWhenIdle, Request::kNow, false) ==
             Pass::kYieldToPurge,
         "a release waiting for idle gives way to a purge");
  expect(RNSkGpuPurge::nextPass(Request::kWhenIdle, Request::kNow, true) ==
             Pass::kYieldToPurge,
         "a release gives way to a purge before its next pass");
}

} // namespace

int main() {
  aRequestWithNothingPendingIsPending();
  aPurgeCoversARelease();
  aPurgeAsksDawnWhateverTheFramesDo();
  aReleaseAsksDawnOnlyOnceTheFramesLeftTheGpuIdle();
  aReleaseGivesWayToAPurge();
  if (failures > 0) {
    return 1;
  }
  std::printf("GpuPurgeTest: passed\n");
  return 0;
}
