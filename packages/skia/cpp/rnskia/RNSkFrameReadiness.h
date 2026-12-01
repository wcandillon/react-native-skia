#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace RNSkia {

/**
 * Who waits for a frame of a view's content (Canvas.whenFrameReady): JS can
 * no longer tell from a calm UI thread that what it handed a canvas has been
 * drawn, as the content is recorded on a render thread and presented on a
 * later frame of the display.
 *
 * The content has a revision, which advances whenever a frame recorded
 * before would no longer do: the content was replaced (a React commit), its
 * animated values were read again (a Reanimated mapper), or the view records
 * for another target. A recording replays the revision current when it
 * started. A wait is for the revision current when it is made, or a later
 * one, and is over once a frame of it was recorded for the view's target:
 * its commands replayed, its pipelines compiled, ready for the window. It
 * does not wait for the present itself, which needs a surface: an Android
 * TextureView gets one only when its window draws, so a wait for the
 * present would never end under a splash screen that holds the first draw.
 *
 * It holds no lock and calls nothing: the owner (RNSkGraphiteProducer)
 * serializes the entries and runs the callbacks they return outside of its
 * lock. Nothing here depends on Skia, so that it is checked on the host
 * (see cpp-tests).
 */
class RNSkFrameReadiness {
public:
  using Callback = std::function<void()>;

  /** A frame recorded before now no longer shows what the view holds. */
  void advance() { _revision++; }

  /** What a recording that starts now replays. */
  uint64_t revision() const { return _revision; }

  /**
   Waits for a frame of the current revision. Returns whether the wait was
   kept: false when such a frame was recorded already, and the caller runs
   the callback itself. A wait made before the view has any content is for
   its first content.
   */
  bool wait(Callback &callback) {
    const auto needed = std::max<uint64_t>(_revision, 1);
    if (_recorded >= needed) {
      return false;
    }
    _waiters.emplace_back(needed, std::move(callback));
    return true;
  }

  /**
   A frame of `revision` was recorded for the view's current target. Returns
   the callbacks of the waits it ends, in the order they were made.
   */
  std::vector<Callback> onFrameRecorded(uint64_t revision) {
    _recorded = std::max(_recorded, revision);
    std::vector<Callback> ended;
    auto keep = std::stable_partition(
        _waiters.begin(), _waiters.end(),
        [this](const auto &waiter) { return waiter.first > _recorded; });
    for (auto it = keep; it != _waiters.end(); ++it) {
      ended.push_back(std::move(it->second));
    }
    _waiters.erase(keep, _waiters.end());
    return ended;
  }

  /**
   Whether a wait is for a revision no recording has replayed yet: the frame
   it waits for is recorded even when the view's pipeline is full (see
   rnsurface::FrameScheduler::onRecordingForced).
   */
  bool hasWaiters() const { return !_waiters.empty(); }

  size_t waiterCount() const { return _waiters.size(); }

private:
  uint64_t _revision = 0;
  uint64_t _recorded = 0;
  std::vector<std::pair<uint64_t, Callback>> _waiters;
};

} // namespace RNSkia
