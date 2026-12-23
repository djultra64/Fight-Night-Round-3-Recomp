// Portable scheduler regression tests. Project work: djultra64.
// Run with assertions enabled (no NDEBUG).
#include "port_timing_policy.h"
#include <cmath>
#include <initializer_list>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>
using namespace fnr3::port::timing;
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::abort(); } } while (false)
namespace {
// Model of the title's swap protocol: 82387E08 runs when the command processor
// reaches the frame, 8237A9B8 runs at each vertical blank. Times in ms.
constexpr double kPeriod = 1000. / 59.97403;
struct Swap { double time, previous_blank; int blanks; };
struct SwapQueue {
  double work = 0;           // earliest arrival after the previous release
  double released = 0;
  int last = 0;              // blank counter stored by the latest release
  static int Blanks(double t) { return int(std::floor(t / kPeriod + 1e-9)); }
  Swap Frame(double arrival, uint32_t argument) {
    if (arrival < released + work) arrival = released + work;
    const int interval = int(argument >> 16), threshold = int(argument & 0xFFFF);
    const int now = Blanks(arrival), pending = interval - (now - last);
    // The SDK reports the frame height as scan line, clamped to 100 %.
    const bool at_once = pending <= 0 && 100 <= threshold;
    const int count = at_once ? now : now + (pending > 0 ? pending : 1);
    const double time = at_once ? arrival : count * kPeriod;
    const Swap swap{time, count * kPeriod, count - last};
    released = time; last = count;
    return swap;
  }
};
uint32_t Argument(uint32_t interval, uint32_t threshold = 0) { return interval << 16 | threshold; }

void CheckLateFramePolicy() {
  // Off, outside gameplay, and at intervals 2 and 3 the title's word is untouched.
  for (uint32_t interval : {0u, 1u, 2u, 3u, 0xFFFFu})
    for (uint32_t threshold : {0u, 1u, 50u, 99u, 100u, 127u})
      CHECK(LateFrameArgument(Argument(interval, threshold), false) == Argument(interval, threshold));
  for (uint32_t interval : {0u, 2u, 3u, 0xFFFFu})
    CHECK(LateFrameArgument(Argument(interval), true) == Argument(interval));
  CHECK(LateFrameArgument(Argument(1), true) == Argument(1, 100));
  CHECK(LateFrameArgument(Argument(1, 99), true) == Argument(1, 100));
  CHECK(LateFrameArgument(Argument(1, 127), true) == Argument(1, 127));

  // Early arrivals leave at the same blank with either word.
  for (double early : {.5, 2., 5., 20.})
    for (bool gameplay : {false, true}) {
      SwapQueue queue; const uint32_t word = LateFrameArgument(Argument(1), gameplay);
      const auto swap = queue.Frame(kPeriod - early, word);
      CHECK(std::abs(swap.time - kPeriod) < 1e-9 && swap.blanks == 1);
    }
  // One late arrival, then frames that are ready 2 ms before their blank.
  for (double late : {.5, 2., 5., 20.})
    for (bool gameplay : {false, true}) {
      SwapQueue queue; const uint32_t word = LateFrameArgument(Argument(1), gameplay);
      double previous = queue.Frame(kPeriod - 2, word).time;
      const double due = 2 * kPeriod, arrival = due + late;
      const auto swap = queue.Frame(arrival, word);
      const int passed = SwapQueue::Blanks(arrival) - 2;
      if (gameplay) CHECK(std::abs(swap.time - arrival) < 1e-9);  // released on arrival
      else CHECK(std::abs(swap.time - (3 + passed) * kPeriod) < 1e-9);  // a full period lost
      previous = swap.time;
      // The next frame returns to the blank grid: no phase shift, no burst.
      const auto next = queue.Frame((queue.last + 1) * kPeriod - 2, word);
      CHECK(next.blanks == 1 && std::abs(next.time - queue.last * kPeriod) < 1e-9);
      const double gap = next.time - previous;
      CHECK(gap > kPeriod - std::fmod(late, kPeriod) - 1e-6 && gap < kPeriod + 1e-6);
      CHECK(std::abs(queue.Frame((queue.last + 1) * kPeriod - 2, word).time - next.time - kPeriod) < 1e-9);
    }
  // Long mixed run: each release owns at least one new blank, so 1/60 s steps
  // cannot outrun real time, even when the machine could work far faster.
  uint32_t random = 12345;
  auto next_random = [&] { random = random * 1664525u + 1013904223u; return (random >> 8) / 16777216.; };
  for (double work : {1., 8., 13.7}) {
    SwapQueue queue; queue.work = work;
    int frames = 0, slow_frames = 0; SwapQueue original; original.work = work;
    for (int n = 0; n < 200000; ++n) {
      const double extra = next_random() < .05 ? 25 * next_random() : 3 * next_random();
      const double before = queue.released;
      const auto swap = queue.Frame(before + work + extra, LateFrameArgument(Argument(1), true));
      CHECK(swap.blanks >= 1);
      CHECK(swap.time - before >= work - 1e-6);
      ++frames;
      CHECK(frames * 1000. / 60. <= swap.time + kPeriod);
      original.Frame(original.released + work + extra, Argument(1)); ++slow_frames;
    }
    CHECK(queue.last >= frames);
    CHECK(queue.released <= original.released && slow_frames == frames);
  }
  // Sustained overload: original halves the rate, policy degrades with the work.
  SwapQueue before, after; before.work = after.work = kPeriod + 1;
  for (int n = 0; n < 6000; ++n) {
    before.Frame(0, Argument(1)); after.Frame(0, LateFrameArgument(Argument(1), true));
  }
  CHECK(std::abs(before.released / 6000 - 2 * kPeriod) < .01);
  CHECK(std::abs(after.released / 6000 - kPeriod - 1) < .01);
  // 30 and 20 FPS scenes keep the original schedule frame by frame, also when late.
  for (uint32_t interval : {2u, 3u}) {
    SwapQueue a, b;
    for (int n = 0; n < 1000; ++n) {
      const double arrival = a.released + interval * kPeriod + (n % 7 - 3) * 2.;
      CHECK(a.Frame(arrival, Argument(interval)).time ==
            b.Frame(arrival, LateFrameArgument(Argument(interval), true)).time);
    }
  }
}

void CheckLateFrameGate() {
  // Gameplay only: replay sequences, menus, 30 FPS mode and pauses never qualify.
  const PhaseGate fight{1, 0x1000, 0};
  CHECK(LateFrameEligible(true, true, false));
  CHECK(!LateFrameEligible(false, true, false));
  CHECK(!LateFrameEligible(true, false, false));
  CHECK(!LateFrameEligible(true, true, true));
  PhaseBackup saved; PhaseClock clock{0x2000, 30, 1};
  // Scene change, load and return: eligibility follows the applied phase of the pass.
  for (auto actual : {fight, PhaseGate{0, 0x1000, 0}, PhaseGate{1, 0x1000, 1}, PhaseGate{1, 0x3000, 0}, fight}) {
    RestoreOriginalPhase(saved, clock); clock = {0x2000, 30, 1};
    const bool applied = ApplyNativePhase(saved, clock, true, fight, actual);
    const bool same = actual.mode == 1 && actual.scene == 0x1000 && actual.state == 0;
    CHECK(LateFrameEligible(true, applied, false) == same);
  }
}

// A fight whose images are released after the given blanks each. The pass of image n
// runs when image n - depth is released, so it cannot know what the later ones lost.
template <class Blanks>
std::vector<unsigned> Steps(LostBlanks& blanks, int images, int depth, Blanks shown, uint32_t interval = 1) {
  std::vector<unsigned> steps;
  for (int n = 0; n < images; ++n) {
    steps.push_back(blanks.Next());
    CHECK(steps.back() == 1 || steps.back() == 2);
    blanks.Submit(true, interval);
    if (n >= depth) { blanks.Arrive(); blanks.Release(shown(n - depth)); }
  }
  return steps;
}
unsigned Sum(const std::vector<unsigned>& steps) { unsigned sum = 0; for (auto n : steps) sum += n; return sum; }
void CheckLostBlanks() {
  uint32_t random = 777;
  const auto below = [&](uint32_t n) { random = random * 1664525u + 1013904223u; return (random >> 8) % n; };
  for (int depth : {0, 1, 2, 3}) {
    {  // an hour of images on time
      LostBlanks blanks;
      CHECK(Sum(Steps(blanks, 216000, depth, [](int) { return 1; })) == 216000);
      CHECK(blanks.images == 216000u - depth && !blanks.lost && !blanks.given_up && !blanks.stops);
    }
    // Every rate from 60 down to 30 images per second advances one step per blank.
    for (double hz : {59., 55., 50., 42.16, 42.59, 40., 36., 30.5, 30.}) {
      LostBlanks blanks;
      const auto edge = [=](int n) { return int64_t(std::floor((n + 1) * 60 / hz + 1e-9)); };
      const int images = int(600 * hz);
      const unsigned steps = Sum(Steps(blanks, images, depth, [&](int n) { return uint32_t(edge(n) - edge(n - 1)); }));
      const auto real = unsigned(edge(images - 1));
      CHECK(steps <= real && steps + 2 + 2 * depth >= real && !blanks.given_up && !blanks.stops);
    }
    // Slower than that, two steps per image and nothing accumulates.
    for (uint32_t each : {3u, 4u, 14u}) {
      LostBlanks blanks;
      const auto steps = Steps(blanks, 1000, depth, [=](int) { return each; });
      CHECK(Sum(steps) == 2000u - 2 - depth && blanks.lost == uint64_t(each - 1) * (999 - depth));
      const uint64_t recovered = Sum(steps) - 1000;
      CHECK(blanks.given_up <= blanks.lost - recovered && blanks.given_up + 2 >= blanks.lost - recovered);
    }
    // Lost blanks are recovered by the images that follow, two at most.
    for (uint32_t lost : {1u, 2u, 3u, 5u, 13u}) {
      LostBlanks blanks;
      const auto steps = Steps(blanks, 600, depth, [=](int n) { return n == 30 ? 1 + lost : 1; });
      const unsigned due = std::min(lost, 2u);
      CHECK(Sum(steps) == 600 + due && blanks.lost == lost && blanks.given_up == lost - due && !blanks.stops);
      for (int n = 0; n < 600; ++n) CHECK(steps[n] == (n > 30 + depth && n <= 30 + depth + int(due) ? 2u : 1u));
    }
    // A stop is not simulated, and it takes with it what was still owed.
    for (uint32_t stop : {15u, 120u, 216000u, 0x80000000u, 0xFFFFFFFFu}) {
      LostBlanks blanks;
      CHECK(Sum(Steps(blanks, 600, depth, [=](int n) { return n == 30 ? stop : 1; })) == 600);
      CHECK(blanks.stops == 1 && !blanks.lost && !blanks.given_up);
      LostBlanks owed;
      CHECK(Sum(Steps(owed, 600, depth + 2, [=](int n) { return n == 30 ? 3 : n == 31 ? stop : 1; })) <= 601);
    }
    {  // the first image of a fight waits for the scene and for the images queued before it
      LostBlanks blanks;
      CHECK(Sum(Steps(blanks, 600, depth, [](int n) { return n ? 1 : 9; })) == 600 && !blanks.lost);
    }
    {  // an image that asks for two blanks loses none with two
      LostBlanks blanks;
      CHECK(Sum(Steps(blanks, 600, depth, [](int) { return 2; }, 2)) == 600 && !blanks.lost);
    }
  }
  // Images of anything else, before the fight, between two fights or in the middle of one.
  LostBlanks blanks;
  const auto pass = [&](bool gameplay, uint32_t shown) {
    unsigned steps = 1;
    if (gameplay) steps = blanks.Next(); else blanks.Stop();
    blanks.Submit(gameplay, 1); blanks.Arrive(); blanks.Release(shown);
    return steps;
  };
  for (int n = 0; n < 50; ++n) CHECK(pass(n % 10 > 6, n % 10 > 7 ? 1 : 1 + below(20)) == 1);
  CHECK(!blanks.lost && !blanks.stops);
  // What an ended fight still owed or loses later is not for the next one.
  blanks.Next(); blanks.Submit(true, 1); blanks.Submit(true, 1); blanks.Submit(true, 1);
  blanks.Arrive(); blanks.Release(1); blanks.Arrive(); blanks.Release(3);
  blanks.Stop();
  CHECK(blanks.lost == 2 && blanks.Next() == 1);
  blanks.Arrive(); blanks.Release(3);
  CHECK(blanks.lost == 2 && blanks.Next() == 1);
  // An interrupt without an image that this port saw is nobody's.
  for (int n = 0; n < 5; ++n) { blanks.Arrive(); blanks.Release(9); }
  CHECK(blanks.lost == 2 && blanks.Next() == 1);
  // The interrupts run on their own threads: no blank is recovered twice or forgotten.
  LostBlanks shared; std::atomic<int> submitted{0}, released{0}; uint64_t twice = 0;
  std::thread interrupts([&] {
    for (int n = 0; n < 200000; ++n) {
      while (submitted.load(std::memory_order_acquire) <= n) std::this_thread::yield();
      shared.Arrive(); shared.Release(n % 3 ? 1 : 2);
      released.store(n + 1, std::memory_order_release);
    }
  });
  for (int n = 0; n < 200000; ++n) {
    while (n - released.load(std::memory_order_acquire) > 2) std::this_thread::yield();
    twice += shared.Next() == 2; shared.Submit(true, 1);
    submitted.store(n + 1, std::memory_order_release);
  }
  interrupts.join();
  for (int n = 0; n < 3; ++n) twice += shared.Next() == 2;
  CHECK(shared.lost == 66666 && twice + shared.given_up == shared.lost);
}

void CheckGameplayPass() {
  const PhaseGate fight{1, 0x1000, 0};
  CHECK(IsGameplayPass({0x2000, 30, 1}, fight));
  for (auto clock : {PhaseClock{0, 30, 1}, PhaseClock{0x2000, 60, 0}, PhaseClock{0x2000, 20, 1}, PhaseClock{0x2000, 30, 0}})
    CHECK(!IsGameplayPass(clock, fight));
  CHECK(!IsGameplayPass({0x2000, 30, 1}, {0, 0x1000, 0}) && !IsGameplayPass({0x2000, 30, 1}, {1, 0x1000, 1}));
}
}  // namespace

int main() {
  CheckLateFramePolicy();
  CheckLateFrameGate();
  CheckLostBlanks();
  CheckGameplayPass();
  const PhaseGate fight{1, 0x1000, 0}, replay{1, 0x1000, 1};
  PhaseBackup saved;
  PhaseClock clock{0x2000, 30, 1};
  CHECK(!ApplyNativePhase(saved, clock, false, fight, fight));
  for (auto actual : {PhaseGate{0,0x1000,0}, PhaseGate{1,0x3000,0}, replay})
    CHECK(!ApplyNativePhase(saved, clock, true, fight, actual));
  CHECK(ApplyNativePhase(saved, clock, true, fight, fight));
  CHECK(clock.rate == 60 && clock.phases == 0 && saved.applied);
  RestoreOriginalPhase(saved, clock);
  CHECK(clock.rate == 30 && clock.phases == 1 && !saved.applied);
  CHECK(ApplyNativePhase(saved, clock, true, fight, fight));
  clock.object = 0x3000; RestoreOriginalPhase(saved, clock);
  CHECK(clock.object == 0x3000 && clock.rate == 60 && !saved.applied);
  for (auto rate : {20u,30u}) {
    clock = {0x2000, rate, 1};
    CHECK(ApplyReplayPhase(saved, clock, true, true, replay, replay));
    RestoreOriginalPhase(saved, clock); CHECK(clock.rate == rate && clock.phases == 1);
  }
  clock = {0x2000,20,1};
  CHECK(!ApplyNativePhase(saved, clock, true, fight, fight));
  CHECK(!ApplyReplayPhase(saved, clock, true, false, replay, replay));
  CHECK(!ApplyReplayPhase(saved, clock, true, true, replay, fight));
  clock = {0x2000,60,1}; CHECK(!ApplyReplayPhase(saved, clock, true, true, replay, replay));
  ReplayStepClock step;
  CHECK(step.Step(1000000000,40) == 40.f/60.f);
  CHECK(std::abs(step.Step(1025000000,40) - 1.f) < 1e-6f);
  CHECK(step.Step(2000000000,40) == 40.f/60.f); // pause is not replay time
  CHECK(step.Step(1000000000,40) == 40.f/60.f); // clock discontinuity
  step.Reset(); CHECK(step.Step(3000000000,60) == 1.f);
  ReplayCountdown countdown;
  uint32_t remaining=100;
  for(int n=0;n<60;++n) remaining=countdown.Advance(1,remaining,40.f/60.f);
  CHECK(remaining == 60);
  CHECK(countdown.Advance(2,50,0.5f) == 50); // new object resets fraction
  CHECK(countdown.Advance(2,50,0.5f) == 49);
  CHECK(countdown.Advance(2,20,0.5f) == 20); // external countdown change resets
  CHECK(countdown.Advance(2,20,1.f) == 19);
  CHECK(countdown.Advance(2,1,5.f) == 0); // saturate
  auto crowd = AdvanceCrowd(1.5); CHECK(crowd.samples == 1 && crowd.remainder == .5f);
  crowd = AdvanceCrowd(2.0); CHECK(crowd.samples == 2 && crowd.remainder == 0);
  crowd = AdvanceCrowd(.9995); CHECK(crowd.samples == 1 && crowd.remainder == 0);
  crowd = AdvanceCrowd(1000000); CHECK(crowd.samples == 2 && crowd.remainder == 0);
}
