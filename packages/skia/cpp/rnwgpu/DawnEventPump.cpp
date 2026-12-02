#include "DawnEventPump.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <system_error>
#include <utility>
#include <vector>

#if defined(__APPLE__) || defined(__ANDROID__) || defined(__linux__)
#include <pthread.h>
#endif

namespace rnwgpu {

DawnEventPump::Duration
DawnEventPump::Policy::awaitedInterval(Duration sinceStart) const {
  for (const auto &step : awaited) {
    if (sinceStart < step.until) {
      return step.interval;
    }
  }
  return awaited.back().interval;
}

std::size_t
DawnEventPump::SourceHash::operator()(const Source &source) const noexcept {
  const auto device = std::hash<const void *>()(source.device);
  const auto thread = std::hash<const void *>()(source.thread);
  return device ^
         (thread + 0x9e3779b97f4a7c15ULL + (device << 6) + (device >> 2));
}

DawnEventPump &DawnEventPump::shared() {
  static auto *pump = new DawnEventPump();
  return *pump;
}

DawnEventPump::DawnEventPump() : DawnEventPump(Policy{}) {}

DawnEventPump::DawnEventPump(const Policy &policy) : _policy(policy) {}

DawnEventPump::~DawnEventPump() {
  {
    std::lock_guard<std::mutex> lock(_mutex);
    _stopping = true;
  }
  _condition.notify_one();
  if (_thread.joinable()) {
    _thread.join();
  }
}

std::shared_ptr<void> DawnEventPump::operationStarted(const Source &source,
                                                      const Poll &poll) {
  {
    std::lock_guard<std::mutex> lock(_mutex);
    // Throws when no thread is to be had: nothing would learn of the
    // operation's completion, and the caller must not promise it.
    startThread();
    const auto now = Clock::now();
    Entry &entry = entryFor(source, poll, now);
    if (entry.awaited++ == 0) {
      entry.awaitedSince = now;
    }
    // Asked about soon, as short work may be (a pipeline made off the
    // queue): the polls after that go by how long the device has been
    // awaited, so that a stream of operations over long GPU work does not
    // keep it polled often.
    entry.due =
        std::min(entry.due, now + _policy.awaitedInterval(Duration::zero()));
    wakeFor(entry.due);
  }
  // The pump itself as the token's address: it is only there to make the
  // token a non-null one.
  return std::shared_ptr<void>(
      this, [this, source](void *) { operationFinished(source); });
}

void DawnEventPump::operationFinished(const Source &source) {
  std::lock_guard<std::mutex> lock(_mutex);
  auto it = _entries.find(source);
  if (it == _entries.end()) {
    return;
  }
  Entry &entry = it->second;
  if (--entry.awaited > 0) {
    return;
  }
  // Later than the poll the thread sleeps until: it finds out when it wakes.
  // The entry is dropped there too, never here: this may be a callback of
  // Dawn, where the last reference to its device must not go.
  const auto now = Clock::now();
  entry.due =
      now + (entry.idlePolls == kNoIdlePolls ? _policy.linger
                                             : _policy.idle[entry.idlePolls]);
}

void DawnEventPump::workSubmitted(const Source &source, const Poll &poll) {
  try {
    std::lock_guard<std::mutex> lock(_mutex);
    startThread();
    const auto now = Clock::now();
    Entry &entry = entryFor(source, poll, now);
    entry.idlePolls = 0;
    entry.work++;
    if (entry.awaited == 0) {
      // Usually later than before (a render loop submits again before the
      // poll is due), which wakes nobody.
      entry.due = now + _policy.idle[0];
      wakeFor(entry.due);
    }
  } catch (const std::system_error &) {
    // No thread to be had: Dawn frees what this work was using with the next
    // tick, whoever makes it.
  }
}

DawnEventPump::Entry &DawnEventPump::entryFor(const Source &source,
                                              const Poll &poll,
                                              Clock::time_point now) {
  auto [it, inserted] = _entries.try_emplace(source);
  if (inserted) {
    it->second.poll = std::make_shared<const Poll>(poll);
    it->second.due = now + _policy.linger;
  }
  return it->second;
}

void DawnEventPump::wakeFor(Clock::time_point due) {
  if (due < _wakeAt) {
    _wakeAt = due;
    _condition.notify_one();
  }
}

void DawnEventPump::startThread() {
  if (_started) {
    return;
  }
  _thread = std::thread([this]() { run(); });
  _started = true;
}

void DawnEventPump::run() {
#if defined(__APPLE__)
  pthread_setname_np("Dawn Event Pump");
#elif defined(__ANDROID__) || defined(__linux__)
  pthread_setname_np(pthread_self(), "Dawn Event Pump");
#endif
  struct Due {
    Source source;
    std::shared_ptr<const Poll> poll;
    unsigned work = 0;
    bool more = false;
  };
  std::vector<Due> due;
  std::vector<std::shared_ptr<const Poll>> dropped;
  std::unique_lock<std::mutex> lock(_mutex);
  for (;;) {
    if (_stopping) {
      return;
    }
    const auto now = Clock::now();
    auto next = Clock::time_point::max();
    for (auto it = _entries.begin(); it != _entries.end();) {
      Entry &entry = it->second;
      if (entry.due > now) {
        next = std::min(next, entry.due);
        ++it;
      } else if (entry.awaited == 0 && entry.idlePolls == kNoIdlePolls) {
        // Nothing left to poll for, and nothing came since.
        dropped.push_back(std::move(entry.poll));
        it = _entries.erase(it);
      } else {
        due.push_back({it->first, entry.poll, entry.work});
        ++it;
      }
    }
    if (due.empty() && dropped.empty()) {
      _wakeAt = next;
      if (next == Clock::time_point::max()) {
        _condition.wait(lock);
      } else {
        _condition.wait_until(lock, next);
      }
      continue;
    }
    // Awake until the next sleep: nobody needs to wake the thread meanwhile.
    _wakeAt = Clock::time_point::min();
    lock.unlock();
    // The polls run, and those of the dropped sources go, with no lock held:
    // a poll runs callbacks of Dawn, which may start or finish operations
    // here, and the last reference to a device may be a poll's.
    dropped.clear();
    for (auto &item : due) {
      item.more = (*item.poll)();
    }
    lock.lock();
    const auto after = Clock::now();
    for (auto &item : due) {
      auto it = _entries.find(item.source);
      if (it == _entries.end()) {
        continue;
      }
      Entry &entry = it->second;
      if (entry.awaited > 0) {
        entry.due = after + _policy.awaitedInterval(after - entry.awaitedSince);
        continue;
      }
      if (entry.work != item.work) {
        // Work came while the poll ran, and set when to ask about it.
        continue;
      }
      if (entry.idlePolls != kNoIdlePolls) {
        // A lazy poll, or the poll that completed the last awaited operation:
        // either way Dawn said whether it has anything left.
        entry.idlePolls = item.more ? entry.idlePolls + 1 : kNoIdlePolls;
        if (entry.idlePolls >= static_cast<int>(_policy.idle.size())) {
          entry.idlePolls = kNoIdlePolls;
        }
      }
      entry.due = after + (entry.idlePolls == kNoIdlePolls
                               ? _policy.linger
                               : _policy.idle[entry.idlePolls]);
    }
    // The entries still hold their polls: nothing is destroyed here, with the
    // lock held.
    due.clear();
  }
}

} // namespace rnwgpu
