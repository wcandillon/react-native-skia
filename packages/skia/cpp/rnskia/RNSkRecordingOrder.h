#pragma once

#include <deque>
#include <iterator>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

namespace RNSkia {

/**
 * The recordings snapped from recorders that several views share, until each
 * first runs on the GPU, in the order they were snapped.
 *
 * A recorder caches textures (the lookup table of a blur, for one) that the
 * recording which first draws with them uploads, and the recordings after it
 * only sample. Each view presents its own recordings in order, but the views
 * sharing a recorder present in any order: a recording can come up before the
 * one, of another view, that uploads what it samples. takeUpTo() says which
 * those may be, so that their uploads run first.
 *
 * Not thread-safe: DawnContext guards it with a lock of its own.
 */
template <typename Recorder, typename Recording, typename Target>
class RNSkRecordingOrder {
public:
  struct Entry {
    // Owned: the uploads of a recording whose view is gone before it was
    // presented are still what later recordings sample.
    std::shared_ptr<Recording> recording;
    Target target;
  };

  /** Adds a recording just snapped, on the thread of its recorder. */
  void add(const Recorder *recorder, std::shared_ptr<Recording> recording,
           const Target &target) {
    _entries[recorder].push_back({std::move(recording), target});
  }

  /**
   `recording` is about to run: forgets it and the ones snapped before it on
   its recorder, and returns those, oldest first. Nothing for a recording
   that ran before, or that was never added.
   */
  std::vector<Entry> takeUpTo(const Recording *recording) {
    for (auto &[recorder, entries] : _entries) {
      for (auto it = entries.begin(); it != entries.end(); ++it) {
        if (it->recording.get() == recording) {
          std::vector<Entry> earlier(std::make_move_iterator(entries.begin()),
                                     std::make_move_iterator(it));
          entries.erase(entries.begin(), std::next(it));
          return earlier;
        }
      }
    }
    return {};
  }

  /** Forgets every recording of a recorder and returns them, oldest first. */
  std::vector<Entry> takeAll(const Recorder *recorder) {
    auto it = _entries.find(recorder);
    if (it == _entries.end()) {
      return {};
    }
    std::vector<Entry> all(std::make_move_iterator(it->second.begin()),
                           std::make_move_iterator(it->second.end()));
    _entries.erase(it);
    return all;
  }

  /** How many recordings of a recorder have not run. */
  size_t size(const Recorder *recorder) const {
    auto it = _entries.find(recorder);
    return it == _entries.end() ? 0 : it->second.size();
  }

  /** Forgets everything: the GPU device it was recorded for is lost. */
  void clear() { _entries.clear(); }

private:
  std::unordered_map<const Recorder *, std::deque<Entry>> _entries;
};

} // namespace RNSkia
