// Host-side check of RNSkia::RNSkRecordingOrder, which recordings have to run
// their uploads before one that is about to be presented (see run.sh).

#include <cstdio>
#include <memory>
#include <vector>

#include "rnskia/RNSkRecordingOrder.h"

namespace {

struct Recorder {};
using Order = RNSkia::RNSkRecordingOrder<Recorder, int, int>;

int failures = 0;

void expect(bool condition, const char *what) {
  if (!condition) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    failures++;
  }
}

std::vector<int> values(const std::vector<Order::Entry> &entries) {
  std::vector<int> result;
  for (const auto &entry : entries) {
    result.push_back(*entry.recording);
  }
  return result;
}

void recordingsThatRunInOrderNeedNothing() {
  Order order;
  Recorder recorder;
  auto first = std::make_shared<int>(1);
  auto second = std::make_shared<int>(2);
  order.add(&recorder, first, 0);
  order.add(&recorder, second, 0);
  expect(order.takeUpTo(first.get()).empty(), "the first needs nothing");
  expect(order.takeUpTo(second.get()).empty(), "nor does the second, after it");
  expect(order.size(&recorder) == 0, "what ran is forgotten");
}

void aRecordingThatOvertakesNeedsTheOnesBeforeItOnce() {
  Order order;
  Recorder recorder;
  std::vector<std::shared_ptr<int>> recordings;
  for (int i = 0; i < 4; i++) {
    recordings.push_back(std::make_shared<int>(i));
    order.add(&recorder, recordings.back(), i * 10);
  }
  auto earlier = order.takeUpTo(recordings[2].get());
  expect(values(earlier) == std::vector<int>({0, 1}), "oldest first");
  expect(earlier[1].target == 10, "each with its target");
  expect(order.takeUpTo(recordings[0].get()).empty(),
         "one that was overtaken needs nothing");
  expect(order.takeUpTo(recordings[2].get()).empty(),
         "one replayed again needs nothing");
  expect(order.takeUpTo(recordings[3].get()).empty(),
         "the uploads of the overtaken ones run once");
}

void recordersAreIndependent() {
  Order order;
  Recorder one;
  Recorder other;
  auto first = std::make_shared<int>(1);
  auto second = std::make_shared<int>(2);
  order.add(&one, first, 0);
  order.add(&other, second, 0);
  expect(order.takeUpTo(second.get()).empty(),
         "a recording does not wait for another recorder's");
  expect(order.size(&one) == 1, "which still waits");
}

void aRecordingItsViewDroppedIsKept() {
  Order order;
  Recorder recorder;
  order.add(&recorder, std::make_shared<int>(1), 0);
  auto second = std::make_shared<int>(2);
  order.add(&recorder, second, 0);
  expect(values(order.takeUpTo(second.get())) == std::vector<int>({1}),
         "the recording of a view that is gone runs its uploads");
}

void takeAllEmptiesTheRecorder() {
  Order order;
  Recorder recorder;
  order.add(&recorder, std::make_shared<int>(1), 0);
  order.add(&recorder, std::make_shared<int>(2), 0);
  expect(values(order.takeAll(&recorder)) == std::vector<int>({1, 2}),
         "all of them, oldest first");
  expect(order.takeAll(&recorder).empty(), "once");
}

} // namespace

int main() {
  recordingsThatRunInOrderNeedNothing();
  aRecordingThatOvertakesNeedsTheOnesBeforeItOnce();
  recordersAreIndependent();
  aRecordingItsViewDroppedIsKept();
  takeAllEmptiesTheRecorder();
  if (failures > 0) {
    return 1;
  }
  std::printf("RecordingOrderTest: passed\n");
  return 0;
}
