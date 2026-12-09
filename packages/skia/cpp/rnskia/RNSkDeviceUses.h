#pragma once

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

namespace RNSkia {

/**
 * The calls into one GPU device from outside the context lock that its
 * destruction waits out: one that compiles a pipeline on it, which Dawn does
 * outside its device lock once it has checked the device alive, leaving
 * keeping Device::Destroy() apart from it to its caller
 * (crbug.com/475530346), one that writes or reads a buffer Graphite keeps
 * mapped on it, which Destroy() unmaps, as every call into a recorder made
 * on it may (a draw, a snapshot, letting go of a surface).
 *
 * A Use never waits: one held once the destruction has begun is refused and
 * makes nothing on the device, so a Use nested in another of the same
 * device, or held by a thread the destruction waits for, never waits for
 * itself. What a refused call must still let go of waits for the device to
 * be destroyed (see afterDestroy).
 */
class RNSkDeviceUses {
public:
  /**
   `lost` is the device's loss flag, which outlives the uses, set with
   std::memory_order_seq_cst (see waitForCallsUnlessLost).
   */
  explicit RNSkDeviceUses(const std::atomic<bool> &lost) : _lost(lost) {}

  /** The device's loss flag, set once by its loss. */
  const std::atomic<bool> &lost() const { return _lost; }

  /**
   One call: the device is not destroyed before it ends, unless its
   destruction had begun by the time the Use was held (see refused).
   */
  class Use {
  public:
    explicit Use(RNSkDeviceUses &uses)
        : _uses(&uses), _refused(uses.enter(uses._inFlight, uses._ending)) {}

    Use(Use &&other) noexcept
        : _uses(std::exchange(other._uses, nullptr)), _refused(other._refused) {
    }
    Use(const Use &) = delete;
    Use &operator=(const Use &) = delete;
    Use &operator=(Use &&) = delete;

    ~Use() {
      if (_uses != nullptr) {
        _uses->leave(_uses->_inFlight, _uses->_ending);
      }
    }

    /**
     Whether the device's destruction had begun by the time the Use was
     held: nothing may be made on the device then.
     */
    bool refused() const { return _refused; }

  private:
    RNSkDeviceUses *_uses;
    bool _refused;
  };

  /**
   A Use unless the device's destruction has begun by the time it is held:
   none then. For calls that write into the buffers Graphite mapped on the
   device, which its destruction frees.
   */
  std::optional<Use> useUnlessDestroyed() {
    std::optional<Use> use(std::in_place, *this);
    if (use->refused()) {
      use.reset();
    }
    return use;
  }

  /**
   Runs `call` as a Use unless the device is lost by the time the Use is
   held: false, with nothing run. For a call that is for nothing on a lost
   device.
   */
  template <typename Call> bool runUnlessLost(Call &&call) {
    Use use(*this);
    CallUnlessLost counted(*this);
    if (use.refused() || counted.lost()) {
      return false;
    }
    call();
    return true;
  }

  /**
   Runs `call` as a Use unless the device's destruction has begun by the
   time the Use is held (see useUnlessDestroyed): false, with nothing run.
   */
  template <typename Call> bool runUnlessDestroyed(Call &&call) {
    auto use = useUnlessDestroyed();
    if (!use) {
      return false;
    }
    call();
    return true;
  }

  /**
   Runs `release` once the device is destroyed: at once if it is, otherwise
   on the thread that destroys it, right after the destroy. For what a call
   refused during the destruction lets go of that a Use still held may be
   using.
   */
  void afterDestroy(std::function<void()> release) {
    {
      std::lock_guard<std::mutex> lock(_releasesMutex);
      if (!_destroyed) {
        _releases.push_back(std::move(release));
        return;
      }
    }
    release();
  }

  /**
   Returns once the calls runUnlessLost began before the loss have ended:
   none begun after it is made. Every other Use goes on. Returns at once on
   a device not lost.
   */
  void waitForCallsUnlessLost() {
    if (_lost.load(std::memory_order_seq_cst)) {
      waitUntilNone(_callsUnlessLost);
    }
  }

  /**
   Begins the destruction: every Use held from now on is refused. Returns
   once the Uses held before have ended. Called once the device is lost, by
   a thread that holds none of its Uses.
   */
  void endUses() {
    _ending.store(true, std::memory_order_seq_cst);
    waitUntilNone(_inFlight);
  }

  /**
   Runs `destroy` once the Uses are ended (see endUses), then the releases
   that waited for it (see afterDestroy).
   */
  template <typename Destroy> void destroyAfterUses(Destroy &&destroy) {
    endUses();
    destroy();
    std::vector<std::function<void()>> releases;
    {
      std::lock_guard<std::mutex> lock(_releasesMutex);
      _destroyed = true;
      releases.swap(_releases);
    }
    for (auto &release : releases) {
      release();
    }
  }

private:
  class CallUnlessLost {
  public:
    explicit CallUnlessLost(RNSkDeviceUses &uses)
        : _uses(uses), _lost(uses.enter(uses._callsUnlessLost, uses._lost)) {}
    CallUnlessLost(const CallUnlessLost &) = delete;
    CallUnlessLost &operator=(const CallUnlessLost &) = delete;
    ~CallUnlessLost() { _uses.leave(_uses._callsUnlessLost, _uses._lost); }

    bool lost() const { return _lost; }

  private:
    RNSkDeviceUses &_uses;
    bool _lost;
  };

  /**
   Counts one in `count`, then reads `waited`, both sequentially consistent
   with the store of `waited` and the wait's read of `count`: either the
   wait sees this one, or this one sees `waited` set.
   */
  static bool enter(std::atomic<int> &count, const std::atomic<bool> &waited) {
    count.fetch_add(1, std::memory_order_seq_cst);
    return waited.load(std::memory_order_seq_cst);
  }

  /** Ends one of `count`, waking a wait for none once `waited` is set. */
  void leave(std::atomic<int> &count, const std::atomic<bool> &waited) {
    if (count.fetch_sub(1, std::memory_order_seq_cst) == 1 &&
        waited.load(std::memory_order_seq_cst)) {
      // Taken so that the notification cannot fall between the wait's check
      // and its wait.
      {
        std::lock_guard<std::mutex> lock(_endedMutex);
      }
      _ended.notify_all();
    }
  }

  void waitUntilNone(const std::atomic<int> &count) {
    std::unique_lock<std::mutex> lock(_endedMutex);
    _ended.wait(lock, [&count]() {
      return count.load(std::memory_order_seq_cst) == 0;
    });
  }

  const std::atomic<bool> &_lost;
  std::atomic<int> _inFlight{0};
  std::atomic<int> _callsUnlessLost{0};
  std::atomic<bool> _ending{false};
  std::mutex _endedMutex;
  std::condition_variable _ended;
  std::mutex _releasesMutex;
  bool _destroyed = false;
  std::vector<std::function<void()>> _releases;
};

} // namespace RNSkia
