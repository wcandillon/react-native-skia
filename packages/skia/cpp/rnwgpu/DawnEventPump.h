#pragma once

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace rnwgpu {

// Asks Dawn about the devices that have work in flight, so that nothing ever
// has to wait in Dawn for it.
//
// Dawn completes an operation (a buffer mapped, submitted work done) when it
// learns that the GPU is through with it. Metal tells it; on the other
// backends nobody does, and Dawn only finds out when it is asked: a tick of
// the device, which never waits. A tick is also when Dawn frees what it had to
// keep until submitted work completed, and runs the tasks it deferred.
//
// Waiting in Dawn instead (Instance::WaitAny with a timeout) is ruled out. On
// Vulkan the wait holds the list of the queue's fences for as long as it
// lasts, which a submit needs: a thread waiting for 200 ms of GPU work held
// the next submit of every other thread for those 200 ms. Dawn also refuses
// to wait for futures of different sources at once off Metal.
//
// So one thread polls, and only while there is something to learn:
//
// - Often, while an operation someone awaits is in flight on a device whose
//   completions nothing reports (operationStarted): its callback runs within
//   a poll of the GPU being done.
// - A few times, lazily, after work nobody awaits (workSubmitted): an app
//   that submitted its last frame has Dawn free what that frame was using,
//   and nothing polls while frames keep coming, since each submit ticks.
//
// What a poll does is the caller's, which knows the device and the thread
// that may use it. The pump knows when. A poll costs a thread waking up, a
// few tens of microseconds on a phone, far more than the tick it makes.
//
// Precedents: Chrome polls Dawn from its GPU thread while there is polling
// work (WebGPUDecoderImpl::PerformPollingWork), Dawn's Node binding from the
// event loop while promises are pending (AsyncRunner). A thread of its own
// here, because the timers of a JS runtime fire on frames. It stands in for
// the thread Dawn means to have for this (the spontaneous_queue_events
// toggle, crbug.com/412761228), and goes the day Dawn completes queue events
// by itself on every backend.
class DawnEventPump {
public:
  using Clock = std::chrono::steady_clock;
  using Duration = Clock::duration;

  // Asks Dawn about one device without waiting, and returns whether Dawn has
  // work left on it. Called on the pump's thread, with no lock of the pump
  // held: it may call back into the pump. It is destroyed on that thread
  // too, never inside a callback of Dawn.
  using Poll = std::function<bool()>;

  // What is polled: a device, and the thread it has to be polled on when
  // that is not the pump's. Addresses, used as an identity only.
  struct Source {
    const void *device = nullptr;
    const void *thread = nullptr;
    bool operator==(const Source &other) const {
      return device == other.device && thread == other.thread;
    }
  };

  // When to poll.
  struct Policy {
    // While an operation is awaited: the interval between polls, by how long
    // operations have been awaited on the device without a break (a new one
    // is asked about once at the first step's). Short work is learned of at
    // once, long work without spinning for it. The last step has no end.
    struct Step {
      Duration until;
      Duration interval;
    };
    std::array<Step, 5> awaited = {{
        {std::chrono::microseconds(500), std::chrono::microseconds(100)},
        {std::chrono::milliseconds(4), std::chrono::microseconds(250)},
        {std::chrono::milliseconds(32), std::chrono::milliseconds(1)},
        {std::chrono::milliseconds(128), std::chrono::milliseconds(2)},
        {Duration::max(), std::chrono::milliseconds(4)},
    }};
    // After work nobody awaits: the delay before each poll, the first one
    // counted from the latest work. Longer than a frame, so that a render
    // loop is never polled. The polls end with the list, or as soon as Dawn
    // has nothing left.
    std::array<Duration, 8> idle = {{
        std::chrono::milliseconds(100),
        std::chrono::milliseconds(200),
        std::chrono::milliseconds(400),
        std::chrono::milliseconds(800),
        std::chrono::milliseconds(1600),
        std::chrono::milliseconds(1600),
        std::chrono::milliseconds(1600),
        std::chrono::milliseconds(1600),
    }};
    // How long a source with nothing left to poll for is kept, with its poll:
    // operations often come one after the other.
    Duration linger = std::chrono::seconds(1);

    Duration awaitedInterval(Duration sinceStart) const;
  };

  // The pump of this library, never destroyed: an operation may be in flight
  // while the process exits.
  static DawnEventPump &shared();

  DawnEventPump();
  explicit DawnEventPump(const Policy &policy);
  // Stops the thread. Only a pump of its own (a test's) is ever destroyed.
  ~DawnEventPump();

  DawnEventPump(const DawnEventPump &) = delete;
  DawnEventPump &operator=(const DawnEventPump &) = delete;

  // An operation someone awaits is in flight on `source`: it is polled often
  // until the returned token goes. `poll` is copied if the source is new,
  // and not looked at otherwise. Any thread, a callback of Dawn included,
  // and so is letting go of the token.
  [[nodiscard]] std::shared_ptr<void> operationStarted(const Source &source,
                                                       const Poll &poll);

  // Work nobody awaits was handed to `source` (a submit): it is polled
  // lazily, until Dawn has nothing left on it. Any thread.
  void workSubmitted(const Source &source, const Poll &poll);

private:
  struct SourceHash {
    std::size_t operator()(const Source &source) const noexcept;
  };

  struct Entry {
    std::shared_ptr<const Poll> poll;
    // Operations in flight, and since when the source has had some.
    int awaited = 0;
    Clock::time_point awaitedSince;
    // Lazy polls made since the latest work, kNoIdlePolls when none is due.
    int idlePolls = kNoIdlePolls;
    // Counts the work handed over (workSubmitted): what a poll learned says
    // nothing of work that came while it ran.
    unsigned work = 0;
    // When the source is next looked at: polled, or dropped when nothing is
    // left to poll for.
    Clock::time_point due;
  };

  static constexpr int kNoIdlePolls = -1;

  Entry &entryFor(const Source &source, const Poll &poll,
                  Clock::time_point now);
  void operationFinished(const Source &source);
  // Wakes the thread when `due` comes before what it sleeps until. Called
  // with the lock held.
  void wakeFor(Clock::time_point due);
  void startThread();
  void run();

  const Policy _policy;
  std::mutex _mutex;
  std::condition_variable _condition;
  std::unordered_map<Source, Entry, SourceHash> _entries;
  // What the thread sleeps until.
  Clock::time_point _wakeAt = Clock::time_point::max();
  bool _started = false;
  bool _stopping = false;
  std::thread _thread;
};

} // namespace rnwgpu
