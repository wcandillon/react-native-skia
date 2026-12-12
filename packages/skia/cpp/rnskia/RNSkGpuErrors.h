#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace RNSkia {

/**
 * Skia.getGpuErrors(): the GPU errors of the process, kept for JS to read.
 *
 * An error is what Dawn reports on a device of Skia's outside of an error
 * scope: an uncaptured error, in WebGPU's terms (a validation error, the GPU
 * out of memory, an internal error of the driver). Dawn tells the code that
 * created the device, through a callback given at creation and never again:
 * a GPUDevice React Native WebGPU imports from Skia.getNativeDevice() gets
 * no `uncapturederror` for them. They were only logged, where an app in
 * production cannot read them.
 *
 * The latest kCapacity errors are kept. An error that repeats the latest one
 * (same type, same message) counts on that entry instead of taking a place:
 * a frame that fails the same way on every draw would otherwise push out
 * what came before it within a second.
 *
 * Nothing is delivered to JS: JS reads when it wants to (see entries()), so
 * that reporting costs a lock and a string, and that an error reported
 * before any JS ran, or on a runtime that is gone, is not lost. Any thread:
 * Dawn reports an error on whichever thread detects it, possibly inside a
 * call on the device.
 */
class RNSkGpuErrors {
public:
  struct Entry {
    /** The rank of the entry among those of the process, from 1. */
    uint64_t id = 0;
    /** "validation", "out-of-memory", "internal" or "unknown". */
    std::string type;
    /** Dawn's message, cut to kMaxMessageLength bytes. */
    std::string message;
    /** How many times in a row the error was reported. */
    uint64_t count = 1;
    /** When it was last reported, in milliseconds since the Unix epoch. */
    double timestamp = 0;
  };

  static constexpr size_t kCapacity = 32;
  static constexpr size_t kMaxMessageLength = 4096;

  /** Reports an error, as of now. */
  static void report(std::string_view type, std::string_view message) {
    const auto now = std::chrono::duration<double, std::milli>(
                         std::chrono::system_clock::now().time_since_epoch())
                         .count();
    report(type, message, now);
  }

  /** Reports an error as of `timestamp` (see Entry::timestamp). */
  static void report(std::string_view type, std::string_view message,
                     double timestamp) {
    const auto prefix = truncate(message);
    // Two shader errors can share the entire prefix. Only the latest entry
    // needs a fingerprint of the omitted text to recognize a repeat.
    std::optional<size_t> suffixHash;
    if (prefix.size() < message.size()) {
      suffixHash = std::hash<std::string_view>{}(message.substr(prefix.size()));
    }
    auto &journal = get();
    std::lock_guard<std::mutex> lock(journal.mutex);
    if (!journal.entries.empty()) {
      auto &latest = journal.entries.back();
      if (latest.type == type && latest.message == prefix &&
          journal.lastSuffixHash == suffixHash) {
        latest.count++;
        latest.timestamp = timestamp;
        return;
      }
    }
    if (journal.entries.size() == kCapacity) {
      journal.entries.pop_front();
    }
    Entry entry;
    entry.id = ++journal.lastId;
    entry.type = type;
    // Copy only the prefix. Resizing a long string keeps its allocation.
    entry.message = prefix;
    entry.timestamp = timestamp;
    journal.entries.push_back(std::move(entry));
    journal.lastSuffixHash = suffixHash;
  }

  /** The errors kept, oldest first. */
  static std::vector<Entry> entries() {
    auto &journal = get();
    std::lock_guard<std::mutex> lock(journal.mutex);
    return {journal.entries.begin(), journal.entries.end()};
  }

private:
  struct Journal {
    std::mutex mutex;
    std::deque<Entry> entries;
    uint64_t lastId = 0;
    std::optional<size_t> lastSuffixHash;
  };

  // Never destroyed: an error may be reported during process teardown.
  static Journal &get() {
    static auto *journal = new Journal();
    return *journal;
  }

  /**
   Cuts a message to kMaxMessageLength bytes, between two characters: the
   message is UTF-8 (it can quote the source of a shader), and half a
   character would not make a JS string.
   */
  static std::string_view truncate(std::string_view message) {
    if (message.size() <= kMaxMessageLength) {
      return message;
    }
    size_t length = kMaxMessageLength;
    while (length > 0 &&
           (static_cast<unsigned char>(message[length]) & 0xC0) == 0x80) {
      length--;
    }
    return message.substr(0, length);
  }
};

} // namespace RNSkia
