// Host-side check of RNSkia::RNSkFrameReadiness (see run.sh): a wait is for
// the revision of the content current when it is made, and ends with the
// first frame recorded of that revision or a later one.

#include <cstdio>
#include <string>
#include <vector>

#include "rnskia/RNSkFrameReadiness.h"

namespace {

using RNSkia::RNSkFrameReadiness;

int failures = 0;

void expect(bool condition, const char *what) {
  if (!condition) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    failures++;
  }
}

// A wait that says which one it is when it ends.
bool wait(RNSkFrameReadiness &readiness, std::vector<std::string> &ended,
          const std::string &name) {
  RNSkFrameReadiness::Callback callback = [&ended, name]() {
    ended.push_back(name);
  };
  return readiness.wait(callback);
}

void run(std::vector<RNSkFrameReadiness::Callback> callbacks) {
  for (auto &callback : callbacks) {
    callback();
  }
}

void aWaitEndsWithAFrameOfItsRevision() {
  RNSkFrameReadiness readiness;
  std::vector<std::string> ended;
  readiness.advance(); // the first content
  expect(wait(readiness, ended, "a"),
         "a wait for a frame not recorded is kept");
  expect(readiness.hasWaiters(), "and is waited for");
  run(readiness.onFrameRecorded(1));
  expect(ended == std::vector<std::string>{"a"},
         "a frame of the revision ends the wait");
  expect(!readiness.hasWaiters(), "and nobody waits any more");
}

void aWaitForARecordedRevisionIsNotKept() {
  RNSkFrameReadiness readiness;
  std::vector<std::string> ended;
  readiness.advance();
  run(readiness.onFrameRecorded(1));
  expect(!wait(readiness, ended, "a"),
         "a wait for a revision recorded already is the caller's to end");
  expect(ended.empty() && !readiness.hasWaiters(), "nothing is kept of it");
}

void anOlderFrameEndsNoWait() {
  RNSkFrameReadiness readiness;
  std::vector<std::string> ended;
  readiness.advance();
  readiness.advance(); // new content while the first frame is recorded
  expect(wait(readiness, ended, "a"), "the wait is for the new content");
  run(readiness.onFrameRecorded(1));
  expect(ended.empty() && readiness.hasWaiters(),
         "a frame of the previous content does not end it");
  run(readiness.onFrameRecorded(2));
  expect(ended == std::vector<std::string>{"a"},
         "the frame of the new content does");
}

void aNewerFrameEndsEveryWaitBeforeIt() {
  RNSkFrameReadiness readiness;
  std::vector<std::string> ended;
  readiness.advance();
  wait(readiness, ended, "a");
  readiness.advance();
  wait(readiness, ended, "b");
  readiness.advance();
  readiness.advance();
  wait(readiness, ended, "c");
  run(readiness.onFrameRecorded(3));
  expect((ended == std::vector<std::string>{"a", "b"}),
         "a frame ends the waits for its revision and the ones before, in "
         "the order they were made");
  expect(readiness.waiterCount() == 1, "the wait for newer content stays");
  run(readiness.onFrameRecorded(2));
  expect(ended.size() == 2, "a frame recorded out of order ends nothing new");
  run(readiness.onFrameRecorded(4));
  expect(ended.size() == 3 && ended.back() == "c", "its own frame ends it");
}

void aWaitBeforeAnyContentIsForTheFirstContent() {
  RNSkFrameReadiness readiness;
  std::vector<std::string> ended;
  expect(wait(readiness, ended, "a"),
         "a wait made before the view has content is kept");
  readiness.advance();
  run(readiness.onFrameRecorded(1));
  expect(ended == std::vector<std::string>{"a"},
         "the first frame of the first content ends it");
}

void aWaitAfterANewTargetIsForAFrameOfIt() {
  RNSkFrameReadiness readiness;
  std::vector<std::string> ended;
  readiness.advance();
  run(readiness.onFrameRecorded(1));
  // The view records for another target: the owner advances the revision.
  readiness.advance();
  expect(wait(readiness, ended, "a"),
         "a frame of the previous target does not answer a wait made after "
         "the view left it");
  run(readiness.onFrameRecorded(2));
  expect(ended.size() == 1, "the frame recorded for the new target does");
}

} // namespace

int main() {
  aWaitEndsWithAFrameOfItsRevision();
  aWaitForARecordedRevisionIsNotKept();
  anOlderFrameEndsNoWait();
  aNewerFrameEndsEveryWaitBeforeIt();
  aWaitBeforeAnyContentIsForTheFirstContent();
  aWaitAfterANewTargetIsForAFrameOfIt();
  if (failures == 0) {
    std::printf("FrameReadinessTest: passed\n");
    return 0;
  }
  std::fprintf(stderr, "FrameReadinessTest: %d failure(s)\n", failures);
  return 1;
}
