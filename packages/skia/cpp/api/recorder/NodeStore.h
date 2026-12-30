#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#include "Command.h"

namespace RNSkia {

/**
 * The nodes of the scene graph that the recordings of a canvas can share. A
 * node records as a group (see visitNode in Visitor.ts) that depends on
 * nothing outside of it, and never changes once recorded: the next recording
 * takes the groups of the nodes React left as they were, whole, and records
 * the others.
 *
 * JS holds a handle, a number, on the group of a node. It does not own it:
 * the recordings do, and the last one of the canvas is kept here, so that its
 * groups are there for the next one. A group goes away with the last
 * recording that draws it, not when a garbage collector gets to its node.
 *
 * JS thread only.
 */
class NodeStore {
public:
  NodeStore() = default;
  NodeStore(const NodeStore &) = delete;
  NodeStore &operator=(const NodeStore &) = delete;

  /** Starts a recording; returns its number. */
  uint64_t beginRecording() { return ++_recordings; }

  /** The recording of the canvas from here on: the one to take groups from. */
  void setLast(uint64_t number, std::shared_ptr<const void> recording) {
    _lastNumber = number;
    _last = std::move(recording);
  }

  double add(const std::shared_ptr<GroupCommand> &group) {
    if (_groups.size() >= _sweepAt) {
      std::erase_if(_groups,
                    [](const auto &entry) { return entry.second.expired(); });
      _sweepAt = std::max(kMinSweep, _groups.size() * 2);
    }
    // Unique for the life of the process: a node may outlive the store.
    static std::atomic<uint64_t> counter{0};
    const auto handle = ++counter;
    _groups.emplace(handle, group);
    return static_cast<double>(handle);
  }

  /**
   * The group of a handle, or nullptr when the node has to be recorded: its
   * group is gone, or an object it was recorded from has changed since.
   */
  std::shared_ptr<GroupCommand> find(double handle) const {
    const auto found = _groups.find(static_cast<uint64_t>(handle));
    if (found == _groups.end()) {
      return nullptr;
    }
    auto group = found->second.lock();
    // The shared values of an animated group are those JS knows from the last
    // recording. One that only an older recording still draws has others.
    if (group != nullptr &&
        ((group->isAnimated && group->recordedIn != _lastNumber) ||
         !group->isUpToDate())) {
      return nullptr;
    }
    return group;
  }

  /** The number of groups known, those that are gone included. */
  size_t size() const { return _groups.size(); }

private:
  static constexpr size_t kMinSweep = 1024;

  std::unordered_map<uint64_t, std::weak_ptr<GroupCommand>> _groups;
  size_t _sweepAt = kMinSweep;
  uint64_t _recordings = 0;
  uint64_t _lastNumber = 0;
  std::shared_ptr<const void> _last;
};

} // namespace RNSkia
