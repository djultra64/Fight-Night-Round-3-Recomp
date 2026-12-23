"""Run the SDK's real vblank loop on a simulated clock.

Work: djultra64. The loop is extracted from the prepared SDK, never vendored.
Usage: python tests/linux_vblank_emitter_fixture.py SDK_ROOT OUTPUT.cpp
Compile with SDK_ROOT/src/graphics on the header path.
"""
from pathlib import Path
import sys


def generate(sdk):
    source = (sdk / 'src/graphics/graphics_system.cpp').read_text(encoding='utf-8')
    start = source.index('        uint64_t last_frame_time = chrono::Clock::QueryGuestTickCount();')
    end = source.index('        return 0;\n', start)
    return PREFIX + source[start:end] + SUFFIX


PREFIX = r'''
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <vector>
#if __has_include("fnr3_linux_wait.h")
#include "fnr3_linux_wait.h"
static uint64_t Hints() { return fnr3::linux_pacing::Hint().Generation(); }
#else
static uint64_t Hints() { return 0; }
#endif
#define CHECK(x) do { if (!(x)) { std::cerr << "FAIL line " << __LINE__ << ": " << #x << '\n'; std::_Exit(1); } } while (false)
constexpr uint64_t kFrequency = 50'000'000;
constexpr uint64_t kInterval = uint64_t(double(kFrequency) / 60);
static bool vsync = true;
#define REXCVAR_GET(name) name
// Nanoseconds are the simulated host time. The guest runs at 50 MHz.
static uint64_t now_ns, sleep_overhead_ns, end_ns, sleeps, longest_us, vblanks;
static uint64_t hints_at_start, worst_late_ns, stall_at, stall_ns;
static double scalar = 1.0;
namespace chrono {
struct Clock {
  static double guest_time_scalar() { return scalar; }
  static uint64_t QueryGuestTickCount() {
    now_ns += 40;  // The query itself takes time, so a busy loop is visible.
    return uint64_t(double(now_ns / 20) * scalar);
  }
};
}
struct Worker {
  bool vsync_worker_running_ = true;
  uint64_t interval = kInterval;
  uint64_t first = 0;
  void MarkVblank() {
#if __has_include("fnr3_linux_wait.h")
    // Each earlier guest interrupt was followed by exactly one hint, and this
    // one has none yet. A hint sent before the guest write would be wasted.
    CHECK(Hints() - hints_at_start == vblanks);
#endif
    ++vblanks;
    const uint64_t due = uint64_t(double((first + vblanks * interval) * 20) / scalar);
    CHECK(now_ns + 20 >= due);
    if (!stall_ns || vblanks < stall_at) worst_late_ns = std::max(worst_late_ns, now_ns - std::min(now_ns, due));
    if (vblanks == stall_at) now_ns += stall_ns;
  }
  void Run();
};
static Worker* worker;
namespace rex::thread {
void Sleep(std::chrono::microseconds d) {
  ++sleeps;
  CHECK(d.count() >= 1);
  longest_us = std::max<uint64_t>(longest_us, d.count());
  now_ns += d.count() * 1000 + sleep_overhead_ns;
  if (now_ns >= end_ns) worker->vsync_worker_running_ = false;
}
}
void Worker::Run() {
  const uint64_t guest_tick_frequency = kFrequency;
  const uint64_t vsync_interval_ticks = kInterval;
  const uint64_t no_vsync_interval_ticks = kFrequency / 1000;
  (void)guest_tick_frequency;
  first = uint64_t(double((now_ns + 40) / 20) * scalar);
'''
SUFFIX = r'''
}
static void Simulate(uint64_t overhead, uint64_t seconds) {
  now_ns = 1'000'000'000; sleep_overhead_ns = overhead; end_ns = now_ns + seconds * 1'000'000'000;
  sleeps = longest_us = vblanks = worst_late_ns = 0;
  hints_at_start = Hints();
  Worker w; worker = &w; w.interval = vsync ? kInterval : kFrequency / 1000;
  w.Run();
  CHECK(!w.vsync_worker_running_);
  // The loop never invents or drops a vblank.
  const uint64_t guest = uint64_t(double(now_ns / 20) * scalar) - w.first;
  CHECK(guest / w.interval - vblanks <= 1 + (stall_ns != 0));
  CHECK(longest_us <= 1000);
}
int main() {
  for (uint64_t overhead : {1'000, 55'000, 300'000}) {
    Simulate(overhead, 20);
    std::cout << "overhead " << overhead / 1000 << " us: vblanks " << vblanks << ", worst delay "
              << worst_late_ns / 1000 << " us, sleeps " << sleeps << '\n';
    CHECK(vblanks >= 1199 && vblanks <= 1201);
    CHECK(worst_late_ns <= overhead + 2'000);
    CHECK(sleeps <= vblanks * 20);  // Bounded polling, not a spin.
  }
  // Catch up after a slow guest interrupt instead of skipping vblanks.
  stall_at = 100; stall_ns = 70'000'000;
  Simulate(55'000, 20);
  CHECK(vblanks >= 1199 && vblanks <= 1201);
  stall_at = stall_ns = 0;
  // Scaled guest time and disabled vsync keep the original 1 ms poll.
  scalar = 0.5; Simulate(55'000, 5); CHECK(longest_us == 1000 && worst_late_ns <= 1'100'000); scalar = 1.0;
  vsync = false; Simulate(55'000, 5); CHECK(longest_us == 1000 && vblanks >= 4990);
  std::cout << "PASS real vblank loop on a simulated clock\n";
}
'''

if __name__ == '__main__':
    Path(sys.argv[2]).write_text(generate(Path(sys.argv[1])), encoding='utf-8')
