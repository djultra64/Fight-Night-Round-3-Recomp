// Native gameplay/replay phase policies. Project work: djultra64.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
namespace fnr3::port::timing {
struct PhaseClock { uint32_t object, rate, phases; };
struct PhaseGate { uint32_t mode, scene, state; };
struct PhaseBackup { bool applied = false; PhaseClock previous{}; };
inline void RestoreOriginalPhase(PhaseBackup& saved, PhaseClock& clock) noexcept {
  if (!saved.applied) return;
  if (clock.object == saved.previous.object &&
      (clock.rate == 60 || clock.rate == saved.previous.rate) && clock.phases == 0)
    clock = saved.previous;
  saved.applied = false;
}
// The title's own 30 Hz gameplay pass, before any change of rate.
inline bool IsGameplayPass(PhaseClock clock, PhaseGate gate) noexcept {
  return clock.object && clock.rate == 30 && clock.phases == 1 && gate.mode == 1 && gate.state == 0;
}
inline bool ApplyNativePhase(PhaseBackup& saved, PhaseClock& clock, bool enabled,
                             PhaseGate expected, PhaseGate actual) noexcept {
  if (!enabled || expected.mode != actual.mode || expected.scene != actual.scene ||
      expected.state != actual.state || clock.rate != 30 || clock.phases != 1) return false;
  saved.previous = clock; saved.applied = true;
  clock.rate = 60; clock.phases = 0;
  return true;
}
inline bool ApplyReplayPhase(PhaseBackup& saved, PhaseClock& clock, bool enabled,
                             bool replay, PhaseGate expected, PhaseGate actual) noexcept {
  if (!enabled || !replay || actual.mode != expected.mode || actual.scene != expected.scene ||
      actual.state != 1 || (clock.rate != 20 && clock.rate != 30) || clock.phases != 1) return false;
  saved.previous = clock; saved.applied = true;
  clock.rate = 60; clock.phases = 0;
  return true;
}
struct ReplayCountdown {
  uint32_t object = 0, remaining = 0;
  float fraction = 0;
  uint32_t Advance(uint32_t obj, uint32_t current, float scale) noexcept {
    if (obj != object || current != remaining || scale == 1.f) { object = obj; fraction = 0; }
    fraction += scale;
    const auto count = uint32_t(fraction + 1e-6f);
    fraction -= count;
    remaining = current > count ? current - count : 0;
    return remaining;
  }
};
struct ReplayStepClock {
  uint64_t previous = 0;
  bool valid = false;
  void Reset() noexcept { valid = false; }
  float Step(uint64_t now, uint32_t original_callbacks) noexcept {
    const float initial = float(original_callbacks) / 60.f;
    if (!valid) { previous = now; valid = true; return initial; }
    const uint64_t elapsed = now > previous ? now - previous : 0;
    previous = now;
    // Pauses, debugger stops and discontinuities are not replay time.
    if (!elapsed || elapsed > 250000000ull) return initial;
    return float(double(elapsed) * 1e-9 * original_callbacks);
  }
};
// The swap callback 0x82387E08 receives interval << 16 | threshold. Once the
// interval has elapsed it releases the frame only if the scan-out percentage
// is within the threshold, otherwise it waits for one more vertical blank.
// The title keeps the threshold at zero, so any late frame costs a full period.
// At 100 a late gameplay frame is released on arrival. The callback still
// requires a new blank after every release: 1/60 s steps never outrun it.
constexpr uint32_t kSwapCallback = 0x82387E08;
inline bool LateFrameEligible(bool enabled, bool native_phase, bool replay) noexcept {
  return enabled && native_phase && !replay;
}
inline uint32_t LateFrameArgument(uint32_t argument, bool eligible) noexcept {
  if (!eligible || argument >> 16 != 1 || (argument & 0xFFFF) >= 100) return argument;
  return (argument & 0xFFFF0000) | 100;
}
// How many 1/60 s steps the next gameplay image stands for. The title can draw
// one image after one step (its 60 Hz pass) or after two (its own 30 Hz pass:
// both task phases and one world update of 1/30 s). A second step is due only
// when an image of the fight kept the screen for more blanks than its own.
//
// The title counts the blanks and releases every image at one of them, so that
// count is the only clock here. It cannot drift from the images or be corrected
// like the system time, and it does not see a hitch that the queue absorbed.
class LostBlanks {
 public:
  static constexpr uint32_t kQueue = 64;  // images submitted and not released: the title keeps three
  static constexpr uint32_t kStop = 15;   // blanks, 250 ms: longer is a stop, not a late image
  static constexpr uint32_t kKept = 2;    // most lost blanks that later images recover
  // Totals of the session, for the log and the recorded signals.
  std::atomic<uint64_t> images{0}, lost{0}, given_up{0}, stops{0};

  // Scheduling thread. Once per gameplay pass; Stop at the first pass of anything else.
  uint32_t Next() noexcept {
    if (!fighting_) {
      fighting_ = true;
      debt_.store(uint64_t(++stretch_) << 32, std::memory_order_release);
      return 1;
    }
    uint64_t debt = debt_.load(std::memory_order_acquire);
    while (uint32_t(debt))
      if (debt_.compare_exchange_weak(debt, debt - 1, std::memory_order_acq_rel)) return 2;
    return 1;
  }
  void Stop() noexcept { fighting_ = false; }
  // Every image, in the order of the command stream. Zero: not of a fight.
  void Submit(bool gameplay, uint32_t interval) noexcept {
    const auto n = submitted_.load(std::memory_order_relaxed);
    queue_[n % kQueue].store(uint64_t(gameplay && fighting_ ? stretch_ : 0) << 32 | interval, std::memory_order_relaxed);
    submitted_.store(n + 1, std::memory_order_release);
  }
  // Interrupts of the title, one at a time: the next image reached the command
  // processor, and it was released so many blanks after the previous one.
  void Arrive() noexcept {
    images.fetch_add(1, std::memory_order_relaxed);
    image_ = arrived_ < submitted_.load(std::memory_order_acquire) ? queue_[arrived_++ % kQueue].load(std::memory_order_relaxed) : 0;
  }
  void Release(uint32_t blanks) noexcept {
    const auto stretch = uint32_t(image_ >> 32), interval = uint32_t(image_), previous = previous_;
    previous_ = stretch;
    // The first image of a stretch waits for the ones queued before it, or for
    // the scene. Only the time between two images of the same fight is its own.
    if (!stretch || stretch != previous || blanks <= interval) return;
    const uint32_t late = blanks - interval;
    uint64_t debt = debt_.load(std::memory_order_acquire), next = 0;
    do {
      if (debt >> 32 != stretch) return;  // the fight already ended
      next = blanks < kStop ? std::min(debt + late, (debt >> 32 << 32) + kKept) : debt >> 32 << 32;
    } while (!debt_.compare_exchange_weak(debt, next, std::memory_order_acq_rel));
    if (blanks >= kStop) { stops.fetch_add(1, std::memory_order_relaxed); return; }
    lost.fetch_add(late, std::memory_order_relaxed);
    given_up.fetch_add(debt + late - next, std::memory_order_relaxed);
  }

 private:
  bool fighting_ = false;      // scheduling thread
  uint32_t stretch_ = 0;       // number of the current stretch of gameplay passes
  std::atomic<uint64_t> debt_{0};  // stretch << 32 | lost blanks not recovered yet
  std::array<std::atomic<uint64_t>, kQueue> queue_{};  // stretch << 32 | interval of each image
  std::atomic<uint64_t> submitted_{0};
  uint64_t arrived_ = 0, image_ = 0;  // interrupts
  uint32_t previous_ = 0;
};
struct CrowdAdvance { uint32_t samples = 2; float remainder = 0; };
inline CrowdAdvance AdvanceCrowd(double elapsed_samples) noexcept {
  CrowdAdvance advance;
  if (elapsed_samples >= .999 && elapsed_samples < 1000000.) {
    advance.samples = uint32_t(elapsed_samples + .001);
    advance.remainder = float(elapsed_samples - double(advance.samples));
    if (advance.remainder < 0) advance.remainder = 0;
  }
  return advance;
}
} // namespace fnr3::port::timing
