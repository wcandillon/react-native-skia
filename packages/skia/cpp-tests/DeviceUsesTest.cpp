// Host-side check of RNSkia::RNSkDeviceUses (see run.sh): a device is
// destroyed once the calls into it in flight end; ending its uses lasts as
// long as those do; a use held once the destruction has begun does not wait
// for it and is refused, so no call is made on it; a call made only while
// the device is not lost makes none once it is, and the wait for those in
// flight refuses no other use; a thread's uses of one device hold it until
// the last of them ends, whichever ends first, moved or not, a nested one
// never waiting for a destruction that waits for the outer one; and what a
// call refused during the destruction lets go of is let go of after the
// destroy.

#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <optional>
#include <thread>
#include <utility>

#include "rnskia/RNSkDeviceUses.h"

namespace {

using namespace std::chrono_literals;
using RNSkia::RNSkDeviceUses;

int failures = 0;

void expect(bool condition, const char *what) {
  if (!condition) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    failures++;
  }
}

// Long enough for a thread that is not held to have run.
constexpr auto kSettle = 50ms;

// Whether `event` happens within a bound no passing run nears: for the
// checks that something ran, which a loaded runner may schedule late.
bool happens(std::future<void> event) {
  return event.wait_for(5s) == std::future_status::ready;
}

} // namespace

int main() {
  // A use or a destruction that never ends fails the run instead of hanging
  // it.
  alarm(30);
  {
    // A call in flight as the device is lost ends before it is destroyed.
    std::atomic<bool> lost{false};
    RNSkDeviceUses uses(lost);
    std::atomic<bool> inCall{false};
    std::promise<void> entered;
    std::promise<void> finish;
    std::thread caller([&]() {
      uses.runUnlessLost([&]() {
        inCall = true;
        entered.set_value();
        finish.get_future().wait();
        inCall = false;
      });
    });
    entered.get_future().wait();
    lost = true;
    std::atomic<bool> destroyed{false};
    bool destroyedDuringCall = false;
    std::thread destroyer([&]() {
      uses.destroyAfterUses([&]() {
        destroyedDuringCall = inCall.load();
        destroyed = true;
      });
    });
    std::this_thread::sleep_for(kSettle);
    expect(!destroyed, "the destruction waits for the call in flight");
    finish.set_value();
    caller.join();
    destroyer.join();
    expect(destroyed && !destroyedDuringCall,
           "the device is destroyed once the call ended");
  }
  {
    // Waiting for the calls made only while the device is not lost lasts as
    // long as the one in flight, refuses no other use, and none of those
    // calls begun after it is made.
    std::atomic<bool> lost{false};
    RNSkDeviceUses uses(lost);
    std::promise<void> entered;
    std::promise<void> finish;
    std::thread caller([&]() {
      uses.runUnlessLost([&]() {
        entered.set_value();
        finish.get_future().wait();
      });
    });
    entered.get_future().wait();
    lost = true;
    std::atomic<bool> waited{false};
    std::thread waiter([&]() {
      uses.waitForCallsUnlessLost();
      waited = true;
    });
    std::this_thread::sleep_for(kSettle);
    expect(!waited, "the wait for the calls unless lost lasts as long as the "
                    "one in flight");
    bool otherCallRan = false;
    {
      RNSkDeviceUses::Use use(uses);
      expect(!use.refused(), "a use held during the wait for the calls "
                             "unless lost is not refused");
      otherCallRan = uses.runUnlessDestroyed([]() {});
    }
    expect(otherCallRan, "a call unless destroyed runs during the wait for "
                         "the calls unless lost");
    finish.set_value();
    caller.join();
    waiter.join();
    expect(waited, "the wait for the calls unless lost ends with the call");
    int laterCalls = 0;
    expect(!uses.runUnlessLost([&]() { laterCalls++; }) && laterCalls == 0,
           "a call unless lost begun after the wait is not made");
  }
  {
    // Ending the uses lasts as long as those in flight, and a use held after
    // finds the device destroyed.
    std::atomic<bool> lost{true};
    RNSkDeviceUses uses(lost);
    std::promise<void> entered;
    std::promise<void> finish;
    std::thread user([&]() {
      RNSkDeviceUses::Use use(uses);
      entered.set_value();
      finish.get_future().wait();
    });
    entered.get_future().wait();
    std::atomic<bool> waited{false};
    std::thread waiter([&]() {
      uses.endUses();
      waited = true;
    });
    std::this_thread::sleep_for(kSettle);
    expect(!waited, "the wait lasts as long as the use in flight");
    finish.set_value();
    user.join();
    waiter.join();
    expect(waited, "the wait ends with the use");
    bool laterDestroyed = false;
    std::thread later([&]() {
      RNSkDeviceUses::Use use(uses);
      laterDestroyed = use.refused();
    });
    later.join();
    expect(laterDestroyed, "a use held once the uses ended finds the device "
                           "destroyed");
  }
  {
    // A use that comes during the destruction does not wait for it, and
    // finds the device destroyed.
    std::atomic<bool> lost{true};
    RNSkDeviceUses uses(lost);
    std::promise<void> destroying;
    std::promise<void> finishDestroy;
    std::atomic<bool> destroyFinished{false};
    std::thread destroyer([&]() {
      uses.destroyAfterUses([&]() {
        destroying.set_value();
        finishDestroy.get_future().wait();
        destroyFinished = true;
      });
    });
    destroying.get_future().wait();
    std::promise<void> used;
    std::atomic<bool> foundDestroyed{false};
    std::thread user([&]() {
      RNSkDeviceUses::Use use(uses);
      foundDestroyed = use.refused();
      used.set_value();
    });
    expect(happens(used.get_future()) && !destroyFinished,
           "a use held during the destruction does not wait for it");
    expect(foundDestroyed, "a use held during the destruction finds the "
                           "device destroyed");
    finishDestroy.set_value();
    destroyer.join();
    user.join();
  }
  {
    // A call made only while the device is not lost is not made once its
    // destruction began, before the loss flag reads set, nor waits for it.
    std::atomic<bool> lost{false};
    RNSkDeviceUses uses(lost);
    std::promise<void> destroying;
    std::promise<void> finishDestroy;
    std::thread destroyer([&]() {
      uses.destroyAfterUses([&]() {
        destroying.set_value();
        finishDestroy.get_future().wait();
      });
    });
    destroying.get_future().wait();
    std::atomic<bool> called{false};
    std::promise<void> returned;
    std::thread caller([&]() {
      uses.runUnlessLost([&]() { called = true; });
      returned.set_value();
    });
    expect(happens(returned.get_future()) && !called,
           "a call begun during the destruction returns without being made");
    finishDestroy.set_value();
    destroyer.join();
    caller.join();
  }
  {
    // Once the device is lost, a call made only while it is not lost is
    // not made.
    std::atomic<bool> lost{false};
    RNSkDeviceUses uses(lost);
    int calls = 0;
    expect(uses.runUnlessLost([&]() { calls++; }) && calls == 1,
           "a call runs while the device is not lost");
    lost = true;
    expect(!uses.runUnlessLost([&]() { calls++; }) && calls == 1,
           "no call runs once the device is lost");
  }
  {
    // A call made only while the device is not destroyed runs on a lost
    // device until it is destroyed, and not after.
    std::atomic<bool> lost{true};
    RNSkDeviceUses uses(lost);
    int calls = 0;
    expect(uses.runUnlessDestroyed([&]() { calls++; }) && calls == 1,
           "a call runs on a lost device not yet destroyed");
    uses.destroyAfterUses([]() {});
    expect(!uses.runUnlessDestroyed([&]() { calls++; }) && calls == 1,
           "no call runs once the device is destroyed");
  }
  {
    // A call made only while the device is not destroyed, begun while the
    // destruction runs, returns without being made.
    std::atomic<bool> lost{true};
    RNSkDeviceUses uses(lost);
    std::promise<void> destroying;
    std::promise<void> finishDestroy;
    std::thread destroyer([&]() {
      uses.destroyAfterUses([&]() {
        destroying.set_value();
        finishDestroy.get_future().wait();
      });
    });
    destroying.get_future().wait();
    std::atomic<bool> called{false};
    std::promise<void> returned;
    std::thread caller([&]() {
      uses.runUnlessDestroyed([&]() { called = true; });
      returned.set_value();
    });
    expect(happens(returned.get_future()) && !called,
           "a call begun during the destruction finds the device destroyed "
           "and returns unmade");
    finishDestroy.set_value();
    destroyer.join();
    caller.join();
  }
  {
    // A call made only while the device is not lost does not wait for the
    // lost device's destruction in progress.
    std::atomic<bool> lost{true};
    RNSkDeviceUses uses(lost);
    std::promise<void> destroying;
    std::promise<void> finishDestroy;
    std::thread destroyer([&]() {
      uses.destroyAfterUses([&]() {
        destroying.set_value();
        finishDestroy.get_future().wait();
      });
    });
    destroying.get_future().wait();
    std::promise<void> returned;
    std::thread caller([&]() {
      uses.runUnlessLost([]() {});
      returned.set_value();
    });
    expect(happens(returned.get_future()),
           "a call on a lost device returns during its destruction");
    finishDestroy.set_value();
    destroyer.join();
    caller.join();
  }
  {
    // A thread's uses of one device hold it until the last of them ends,
    // whichever ends first.
    std::atomic<bool> lost{true};
    RNSkDeviceUses uses(lost);
    std::optional<RNSkDeviceUses::Use> outer(std::in_place, uses);
    std::optional<RNSkDeviceUses::Use> nested(std::in_place, uses);
    outer.reset();
    std::atomic<bool> destroyed{false};
    std::thread destroyer(
        [&]() { uses.destroyAfterUses([&]() { destroyed = true; }); });
    std::this_thread::sleep_for(kSettle);
    expect(!destroyed, "a nested use holds the device once the outer ended");
    nested.reset();
    destroyer.join();
    expect(destroyed, "the device is destroyed once the nested use ended");
  }
  {
    // A use moved holds the device until the one it moved to ends.
    std::atomic<bool> lost{true};
    RNSkDeviceUses uses(lost);
    std::optional<RNSkDeviceUses::Use> moved;
    {
      RNSkDeviceUses::Use use(uses);
      moved.emplace(std::move(use));
    }
    std::atomic<bool> destroyed{false};
    std::thread destroyer(
        [&]() { uses.destroyAfterUses([&]() { destroyed = true; }); });
    std::this_thread::sleep_for(kSettle);
    expect(!destroyed, "a moved use holds the device");
    moved.reset();
    destroyer.join();
    expect(destroyed, "the device is destroyed once the moved use ended");
  }
  {
    // A use nested in one of the same device is held while a destruction
    // waits for the outer one.
    std::atomic<bool> lost{true};
    RNSkDeviceUses uses(lost);
    std::promise<void> outerHeld;
    std::promise<void> destroyWaits;
    std::promise<void> nestedHeld;
    bool nestedRefused = false;
    std::thread user([&]() {
      RNSkDeviceUses::Use outer(uses);
      outerHeld.set_value();
      destroyWaits.get_future().wait();
      RNSkDeviceUses::Use nested(uses);
      nestedRefused = nested.refused();
      nestedHeld.set_value();
    });
    outerHeld.get_future().wait();
    std::thread destroyer([&]() { uses.destroyAfterUses([]() {}); });
    std::this_thread::sleep_for(kSettle);
    destroyWaits.set_value();
    if (nestedHeld.get_future().wait_for(kSettle * 10) !=
        std::future_status::ready) {
      std::fprintf(stderr, "FAIL: a nested use waits for the destruction "
                           "that waits for the outer one\n");
      std::_Exit(1);
    }
    user.join();
    destroyer.join();
    expect(nestedRefused, "a use nested in one the destruction waits for is "
                          "refused");
  }
  {
    // What a call refused during the destruction lets go of waits for the
    // destroy, while a use held before it still runs; once the device is
    // destroyed it is let go of at once.
    std::atomic<bool> lost{true};
    RNSkDeviceUses uses(lost);
    std::promise<void> held;
    std::promise<void> finish;
    std::thread user([&]() {
      RNSkDeviceUses::Use use(uses);
      held.set_value();
      finish.get_future().wait();
    });
    held.get_future().wait();
    std::atomic<bool> destroyed{false};
    std::atomic<bool> releasedBeforeDestroy{false};
    std::promise<void> ending;
    std::thread destroyer([&]() {
      ending.set_value();
      uses.destroyAfterUses([&]() { destroyed = true; });
    });
    ending.get_future().wait();
    std::this_thread::sleep_for(kSettle);
    std::promise<void> released;
    {
      RNSkDeviceUses::Use refused(uses);
      expect(refused.refused(), "a use held during the ending is refused");
      uses.afterDestroy([&]() {
        releasedBeforeDestroy = !destroyed;
        released.set_value();
      });
    }
    auto releasedFuture = released.get_future();
    expect(releasedFuture.wait_for(kSettle) != std::future_status::ready,
           "a release during the ending waits while a use is held");
    finish.set_value();
    user.join();
    destroyer.join();
    expect(happens(std::move(releasedFuture)) && !releasedBeforeDestroy,
           "a release during the ending runs after the destroy");
    bool releasedAtOnce = false;
    uses.afterDestroy([&]() { releasedAtOnce = true; });
    expect(releasedAtOnce, "a release once the device is destroyed runs at "
                           "once");
  }
  if (failures == 0) {
    std::printf("DeviceUsesTest: passed\n");
    return 0;
  }
  std::fprintf(stderr, "DeviceUsesTest: %d failure(s)\n", failures);
  return 1;
}
