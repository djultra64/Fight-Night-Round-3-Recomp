// Contract for the SDK's fnr3_linux_wait.h. Work by djultra64.
// Compile with the prepared SDK's src/graphics on the header path. The checks
// do not use assert, so NDEBUG cannot remove them.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <thread>
#include <type_traits>
#include <vector>
#define private public  // A raw condition wakeup simulates a spurious one.
#include "fnr3_linux_wait.h"
#undef private

#define CHECK(x)                                                    \
  do {                                                              \
    if (!(x)) {                                                     \
      std::cerr << "FAIL line " << __LINE__ << ": " << #x << '\n'; \
      std::_Exit(1);                                                \
    }                                                               \
  } while (false)

using namespace fnr3::linux_pacing;
using std::chrono::microseconds;
using std::chrono::milliseconds;
using Steady = std::chrono::steady_clock;

template <class F>
Steady::duration Time(F&& f) {
  const auto start = Steady::now();
  f();
  return Steady::now() - start;
}

struct SimulatedClock {
  static inline uint64_t ticks = 0;
  static inline double scalar = 1.0;
  static double guest_time_scalar() { return scalar; }
  static uint64_t QueryGuestTickCount() { return ticks; }
};

void TimeoutAndLost() {
  VblankHint hint;
  // No hint at all. Never shorter than the original poll, never unbounded.
  for (int i = 0; i < 20; ++i) {
    const auto spent = Time([&] { hint.Wait(hint.Generation()); });
    CHECK(spent >= milliseconds(1) && spent < std::chrono::seconds(2));
  }
  // The guest value changes but its hint is lost.
  std::atomic<bool> done{false};
  int polls = 0;
  std::thread guest([&] {
    std::this_thread::sleep_for(milliseconds(5));
    done = true;
  });
  while (true) {
    const uint64_t seen = hint.Generation();
    if (done) break;
    hint.Wait(seen);
    ++polls;
  }
  guest.join();
  CHECK(polls >= 1 && hint.Generation() == 0);
}

void Early() {
  VblankHint hint;
  auto best = Steady::duration::max();
  // A missed early hint would cost the full 1 ms on every one of these.
  for (int i = 0; i < 64; ++i) {
    const uint64_t seen = hint.Generation();
    hint.Notify();
    best = std::min(best, Time([&] { hint.Wait(seen); }));
    CHECK(hint.Generation() == seen + 1);
  }
  CHECK(best < microseconds(900));
}

void Spurious() {
  // Condition wakeups without a hint must not cut the poll short.
  VblankHint hint;
  std::atomic<bool> stop{false};
  std::thread noise([&] {
    while (!stop) hint.changed_.notify_all();
  });
  for (int i = 0; i < 50; ++i) {
    CHECK(Time([&] { hint.Wait(hint.Generation()); }) >= milliseconds(1));
  }
  stop = true;
  noise.join();

  // Redundant hints may only repeat the guest comparison.
  std::atomic<unsigned> value{0};
  std::atomic<bool> released{false};
  std::atomic<unsigned> checks{0};
  std::thread waiter([&] {
    while (true) {
      const uint64_t seen = hint.Generation();
      if (value == 4) break;
      ++checks;
      hint.Wait(seen);
    }
    released = true;
  });
  for (int i = 0; i < 200; ++i) {
    hint.Notify();
    std::this_thread::sleep_for(microseconds(50));
    CHECK(!released);
  }
  CHECK(checks > 1);
  value = 4;
  hint.Notify();
  waiter.join();
  CHECK(released);
}

void Close() {
  // Closing sends no hint. The current poll still ends and sees the flag.
  for (int i = 0; i < 20; ++i) {
    VblankHint hint;
    std::atomic<bool> running{true}, waiting{false};
    std::thread waiter([&] {
      while (true) {
        const uint64_t seen = hint.Generation();
        waiting = true;
        hint.Wait(seen);
        if (!running) return;
      }
    });
    while (!waiting) std::this_thread::yield();
    CHECK(Time([&] {
            running = false;
            waiter.join();
          }) < std::chrono::seconds(2));
  }
  // The shared hint has no destructor to run under a waiting thread.
  CHECK(&Hint() == &Hint());
  static_assert(std::is_same_v<decltype(Hint()), VblankHint&>);
}

void Handoffs() {
  // Every return must be explained by a newer hint or by the elapsed poll.
  VblankHint hint;
  std::atomic<unsigned> value{0}, seen_value{0};
  constexpr unsigned kRounds = 20000;
  std::thread waiter([&] {
    for (unsigned last = 0; last < kRounds;) {
      const uint64_t seen = hint.Generation();
      const unsigned now = value;
      if (now != last) {
        CHECK(now == last + 1);
        seen_value = last = now;
        continue;
      }
      const auto spent = Time([&] { hint.Wait(seen); });
      CHECK(hint.Generation() != seen || spent >= milliseconds(1));
    }
  });
  for (unsigned i = 1; i <= kRounds; ++i) {
    value = i;
    hint.Notify();
    while (seen_value != i) std::this_thread::yield();
  }
  waiter.join();
  CHECK(hint.Generation() == kRounds);
}

void BoundedSleep() {
  using Clock = SimulatedClock;
  std::vector<int64_t> sleeps;
  auto sleep = [&](microseconds d) { sleeps.push_back(d.count()); };
  constexpr uint64_t kFrequency = 50'000'000, kInterval = kFrequency / 60;
  constexpr uint64_t kStart = UINT64_MAX - 1000;  // Also crosses a wrap.

  for (uint64_t elapsed = 0; elapsed < kInterval; elapsed += 7) {
    Clock::ticks = kStart + elapsed;
    sleeps.clear();
    CHECK(PollUntilVblank<Clock>(kStart, kInterval, kFrequency, sleep));
    CHECK(sleeps.size() == 1 && sleeps[0] >= 1 && sleeps[0] <= 1000);
    const uint64_t left_ns = (kInterval - elapsed) * 20;
    // At least 1 us, otherwise never past the boundary and never needlessly short.
    CHECK(sleeps[0] == 1 || uint64_t(sleeps[0]) * 1000 <= left_ns);
    CHECK(uint64_t(sleeps[0]) * 1000 + 1000 > std::min<uint64_t>(left_ns, 1'000'000));
  }
  // Due and overdue vblanks return to the catch-up loop at once.
  for (uint64_t elapsed : {kInterval, kInterval + 1, 10 * kInterval}) {
    Clock::ticks = kStart + elapsed;
    sleeps.clear();
    CHECK(PollUntilVblank<Clock>(kStart, kInterval, kFrequency, sleep) && sleeps.empty());
  }
  // Extreme clocks stay bounded.
  Clock::ticks = 0;
  sleeps.clear();
  CHECK(PollUntilVblank<Clock>(0, UINT64_MAX, 1, sleep) && sleeps[0] == 1000);
  CHECK(PollUntilVblank<Clock>(0, 1, UINT64_MAX, sleep) && sleeps[1] == 1);
  // Scaled or unknown guest time keeps the caller's original sleep.
  sleeps.clear();
  CHECK(!PollUntilVblank<Clock>(0, kInterval, 0, sleep));
  for (double scalar : {0.5, 2.0}) {
    Clock::scalar = scalar;
    CHECK(!PollUntilVblank<Clock>(0, kInterval, kFrequency, sleep));
  }
  Clock::scalar = 1.0;
  CHECK(sleeps.empty());
}

int main() {
  BoundedSleep();
  TimeoutAndLost();
  Early();
  Spurious();
  Close();
  Handoffs();
  std::cout << "PASS bounded sleep, timeout, lost, early, spurious, close and handoffs\n";
}
