#pragma once

#include <cstdint>
#include <memory>
#include <vector>

namespace RNSkia {

/**
 * What the commands of a recording keep from one replay to the next: the
 * Skia objects they derive from their properties (the blob of a text), so
 * that a replay only rebuilds what changed. A command finds its entry by its
 * index in the recording.
 *
 * One replay uses a cache at a time (see Recording::play). A replay without
 * one draws the same thing: the commands then build what they need.
 */
class ReplayCache {
public:
  struct Entry {
    virtual ~Entry() = default;
  };

  /** Makes room for the entries of `commandCount` commands. */
  void reserve(uint32_t commandCount) {
    if (_entries.size() < commandCount) {
      _entries.resize(commandCount);
    }
  }

  /** The entry of a command, created empty the first time. */
  template <typename T> T &entry(uint32_t commandIndex) {
    auto &entry = _entries[commandIndex];
    if (entry == nullptr) {
      entry = std::make_unique<T>();
    }
    return static_cast<T &>(*entry);
  }

private:
  std::vector<std::unique_ptr<Entry>> _entries;
};

} // namespace RNSkia
