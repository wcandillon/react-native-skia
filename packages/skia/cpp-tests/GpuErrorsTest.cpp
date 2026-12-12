// Host-side check of RNSkia::RNSkGpuErrors, which keeps the GPU errors Dawn
// reports for Skia.getGpuErrors(): the latest ones, a repeated error counted
// rather than kept again, and long messages cut between two characters.

#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "rnskia/RNSkGpuErrors.h"

using RNSkia::RNSkGpuErrors;

static int failures = 0;

static void check(bool condition, const char *message) {
  if (!condition) {
    std::fprintf(stderr, "FAIL: %s\n", message);
    failures++;
  }
}

int main() {
  check(RNSkGpuErrors::entries().empty(), "nothing before the first error");

  {
    RNSkGpuErrors::report("validation", "first", 1000);
    RNSkGpuErrors::report("out-of-memory", "second", 2000);
    const auto entries = RNSkGpuErrors::entries();
    check(entries.size() == 2, "an entry per error");
    check(entries[0].id == 1 && entries[1].id == 2, "ranked from 1");
    check(entries[0].type == "validation" && entries[0].message == "first",
          "oldest first");
    check(entries[1].type == "out-of-memory" && entries[1].count == 1 &&
              entries[1].timestamp == 2000,
          "the second error as reported");
  }

  {
    // The latest error again: counted on its entry, at the time of the last
    // report. The same message under another type is another error.
    RNSkGpuErrors::report("out-of-memory", "second", 3000);
    RNSkGpuErrors::report("out-of-memory", "second", 4000);
    RNSkGpuErrors::report("internal", "second", 5000);
    const auto entries = RNSkGpuErrors::entries();
    check(entries.size() == 3, "a repeated error takes no place");
    check(entries[1].id == 2 && entries[1].count == 3 &&
              entries[1].timestamp == 4000,
          "counted, with the time of the last report");
    check(entries[2].id == 3 && entries[2].type == "internal",
          "another type is another error");
    // An error that comes back after another one is a new entry.
    RNSkGpuErrors::report("validation", "first", 6000);
    check(RNSkGpuErrors::entries().back().id == 4, "not repeated in a row");
  }

  {
    // More than the capacity: the oldest go, the ranks tell how many.
    for (size_t i = 0; i < RNSkGpuErrors::kCapacity + 5; i++) {
      RNSkGpuErrors::report("validation", "error " + std::to_string(i), 7000);
    }
    const auto entries = RNSkGpuErrors::entries();
    check(entries.size() == RNSkGpuErrors::kCapacity, "bounded");
    check(entries.back().id == 4 + RNSkGpuErrors::kCapacity + 5,
          "ranks keep counting");
    check(entries.front().id ==
              entries.back().id - RNSkGpuErrors::kCapacity + 1,
          "the latest are kept");
    check(entries.back().message ==
              "error " + std::to_string(RNSkGpuErrors::kCapacity + 4),
          "latest last");
  }

  {
    // A long message is cut, and never inside a character: "é" is two bytes
    // in UTF-8, and an odd limit would land in the middle of one.
    std::string accents;
    while (accents.size() <= RNSkGpuErrors::kMaxMessageLength + 16) {
      accents += "\xC3\xA9";
    }
    RNSkGpuErrors::report("validation", "x" + accents, 8000);
    const auto message = RNSkGpuErrors::entries().back().message;
    check(message.size() <= RNSkGpuErrors::kMaxMessageLength, "cut");
    check(message.size() >= RNSkGpuErrors::kMaxMessageLength - 1,
          "to the limit");
    check((message.size() - 1) % 2 == 0, "between two characters");
    check(static_cast<unsigned char>(message.back()) == 0xA9,
          "ends with a whole character");
    RNSkGpuErrors::report(
        "validation", std::string(RNSkGpuErrors::kMaxMessageLength, 'a'), 9000);
    check(RNSkGpuErrors::entries().back().message.size() ==
              RNSkGpuErrors::kMaxMessageLength,
          "a message at the limit is kept whole");
  }

  {
    // Shader diagnostics can first differ beyond the part shown to JS.
    const std::string prefix(RNSkGpuErrors::kMaxMessageLength, 'x');
    const auto before = RNSkGpuErrors::entries().back().id;
    RNSkGpuErrors::report("validation", prefix);
    RNSkGpuErrors::report("validation", prefix + "A");
    RNSkGpuErrors::report("validation", prefix + "B");
    RNSkGpuErrors::report("validation", prefix + "B");
    const auto entries = RNSkGpuErrors::entries();
    check(entries.back().id == before + 3, "different suffixes get new ids");
    check(entries.back().message == prefix && entries.back().count == 2,
          "only the identical long message repeats");
    RNSkGpuErrors::report("validation", prefix);
    check(RNSkGpuErrors::entries().back().id == before + 4,
          "the prefix alone is a different error");
  }

  {
    // Dawn reports from any thread.
    const auto before = RNSkGpuErrors::entries().back().id;
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; t++) {
      threads.emplace_back([t] {
        for (int i = 0; i < 100; i++) {
          RNSkGpuErrors::report("internal", "thread " + std::to_string(t) +
                                                " error " + std::to_string(i));
        }
      });
    }
    for (auto &thread : threads) {
      thread.join();
    }
    const auto entries = RNSkGpuErrors::entries();
    check(entries.size() == RNSkGpuErrors::kCapacity, "still bounded");
    check(entries.back().id == before + 400, "every report ranked");
    check(entries.back().timestamp > 1.0e12, "timed in milliseconds");
  }

  if (failures > 0) {
    std::fprintf(stderr, "GpuErrorsTest: %d failure(s)\n", failures);
    return 1;
  }
  std::printf("GpuErrorsTest: ok\n");
  return 0;
}
