// Portable native gameplay and recorded-replay timing. Project work: djultra64.
#include "port_timing.h"
#include "port_session.h"
#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>
#include <rex/system/xmemory.h>
#include <cerrno>
#include <chrono>
#include <utility>
REXCVAR_DEFINE_BOOL(fnr3_native60_beta, true, "FNR3",
    "Native 60 Hz gameplay and time-correct recorded replays")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_BOOL(fnr3_late_frame_release, true, "FNR3",
    "Release a late 60 FPS gameplay frame on arrival instead of waiting for another vertical blank")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_BOOL(fnr3_real_time_steps, true, "FNR3",
    "Keep 60 FPS gameplay at full speed when images take longer than 1/60 s, with two steps per image")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
namespace {
using namespace fnr3::port::timing;
// Guest phase/sequence hooks run on the guest scheduling thread.
PhaseBackup phase_backup;
bool replay_sequence = false;
ReplayCountdown replay_countdown;
ReplayStepClock replay_clock;
// Set for the current pass on the scheduling thread, which also submits its
// frame. The title's idle swap worker keeps its own copy and stays unmarked.
thread_local bool late_frame_release = false;
// Same thread: the steps that its current pass stands for, zero until its first
// mode job decides and in any pass that is not of a fight.
thread_local uint32_t pass_steps = 0;
thread_local bool pass_image = false;  // and whether its image is still to be submitted
uint32_t GuestWord(const uint8_t* base, uint32_t addr) noexcept {
  const auto* p = base + addr;
  return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}
void GuestWord(uint8_t* base, uint32_t addr, uint32_t value) noexcept {
  auto* p = base + addr;
  p[0] = uint8_t(value >> 24); p[1] = uint8_t(value >> 16);
  p[2] = uint8_t(value >> 8); p[3] = uint8_t(value);
}
PhaseClock ReadPhaseClock(const uint8_t* base) noexcept {
  const auto object = GuestWord(base, 0x8295D030);
  return {object, object ? GuestWord(base, object + 484) : 0, GuestWord(base, 0x827C4508)};
}
void WritePhaseClock(uint8_t* base, PhaseClock clock) noexcept {
  GuestWord(base, clock.object + 484, clock.rate);
  GuestWord(base, 0x827C4508, clock.phases);
}
bool ReadPhaseGate(const uint8_t* base, PhaseGate& gate) noexcept {
  const auto manager = GuestWord(base, 0x8283FDBC), modes = GuestWord(base, 0x82842B48);
  if (!manager || !modes) return false;
  const auto scene = GuestWord(base, manager + 16);
  if (!scene) return false;
  gate = {GuestWord(base, modes + 76), scene, GuestWord(base, scene + 56)};
  return true;
}
bool RealTimeSteps() { return REXCVAR_GET(fnr3_real_time_steps) && REXCVAR_GET(fnr3_native60_beta); }
// Decides, once per pass, what to do with the 30 Hz pass that the title's mode
// job selected. Two steps keep it: phase B runs and the world advances 1/30 s.
uint32_t TakeSteps() noexcept {
  const uint32_t steps = lost_blanks.Next();
  if (!step_stats.passes.fetch_add(1, std::memory_order_relaxed))
    REXLOG_INFO("FNR3 real time steps active, one or two steps of 1/60 s per gameplay image, {} images released before",
                lost_blanks.images.load(std::memory_order_relaxed));
  if (steps == 2) step_stats.doubles.fetch_add(1, std::memory_order_relaxed);
  return steps;
}
} // namespace
// Before the input hand-off of phase A, once per image.
extern "C" void Fnr3PassBegin() noexcept { pass_steps = 0; pass_image = false; }
// Before the listeners of a world update. The title can run half of them on even
// task phases and half on odd ones, with twice the time. A two step pass covers one
// phase of each, but updates the world once: every listener runs, with its own time.
extern "C" void Fnr3PassListeners(uint8_t* base, uint32_t listeners) noexcept {
  if (pass_steps == 2) base[listeners + 8] = 1;  // the title's request for that, cleared by the update
}
// After the last use of the rate by the world update, before the image is drawn
// and submitted. A two step image is also released after one vertical blank.
extern "C" void Fnr3PassPresent(uint8_t* base) noexcept {
  if (pass_steps != 2) return;
  PhaseGate actual{};
  if (!ReadPhaseGate(base, actual)) return;
  auto clock = ReadPhaseClock(base);
  if (clock.object && ApplyNativePhase(phase_backup, clock, true, {1, actual.scene, 0}, actual)) {
    WritePhaseClock(base, clock);
    late_frame_release = LateFrameEligible(REXCVAR_GET(fnr3_late_frame_release), true, replay_sequence);
  }
}
extern "C" void Fnr3RoundTick(uint32_t remaining) noexcept {
  step_stats.round_ticks.store(remaining, std::memory_order_relaxed);
}
void fnr3::port::timing::LogSteps() {
  if (!RealTimeSteps()) return;
  REXLOG_INFO("FNR3 real time steps: {} gameplay images, {} with two steps, {} blanks lost, {} given up, {} stops",
              step_stats.passes.load(), step_stats.doubles.load(), lost_blanks.lost.load(),
              lost_blanks.given_up.load(), lost_blanks.stops.load());
}
extern "C" void Fnr3Native60Begin(uint8_t* base) noexcept {
  late_frame_release = false;
  fnr3::port::session::gameplay_pass = false;
  if (!phase_backup.applied) return;
  auto clock = ReadPhaseClock(base);
  const auto before = clock;
  RestoreOriginalPhase(phase_backup, clock);
  if (clock.rate != before.rate || clock.phases != before.phases) WritePhaseClock(base, clock);
}
extern "C" void Fnr3Native60End(uint8_t* base) noexcept {
  PhaseGate actual{};
  if (!ReadPhaseGate(base, actual)) { lost_blanks.Stop(); return; }
  auto clock = ReadPhaseClock(base);
  fnr3::port::session::gameplay_pass = IsGameplayPass(clock, actual);
  fnr3::port::session::gameplay_steps = 1;
  if (!REXCVAR_GET(fnr3_native60_beta)) return;
  if (REXCVAR_GET(fnr3_real_time_steps) && !pass_steps) {
    if ((pass_image = IsGameplayPass(clock, actual))) pass_steps = TakeSteps();
    else lost_blanks.Stop();
  }
  if (pass_steps == 2) {  // both phases of a two step pass
    fnr3::port::session::gameplay_steps = 2;
    return;
  }
  if (clock.object && ApplyNativePhase(phase_backup, clock, true, {1, actual.scene, 0}, actual)) {
    WritePhaseClock(base, clock);
    late_frame_release = LateFrameEligible(REXCVAR_GET(fnr3_late_frame_release), true, replay_sequence);
  }
}
extern "C" void Fnr3ReplaySequenceBegin(uint8_t* base, uint32_t parent) noexcept {
  const auto event = GuestWord(base, parent + 112);
  replay_clock.Reset();
  replay_sequence = event == 8 || event == 9 || event == 10 || event == 13;
}
extern "C" void Fnr3ReplaySequenceEnd(uint8_t* base) noexcept {
  if (replay_sequence) Fnr3Native60Begin(base);
  replay_sequence = false; replay_countdown = {}; replay_clock.Reset();
}
extern "C" void Fnr3ReplayPhaseEnd(uint8_t* base) noexcept {
  if (!replay_sequence || !REXCVAR_GET(fnr3_native60_beta)) { replay_clock.Reset(); return; }
  PhaseGate actual{};
  if (!ReadPhaseGate(base, actual)) return;
  auto clock = ReadPhaseClock(base);
  if (clock.object && GuestWord(base, 0x82842B24) &&
      ApplyReplayPhase(phase_backup, clock, true, true, {1, actual.scene, 1}, actual))
    WritePhaseClock(base, clock);
  else replay_clock.Reset();
}
extern "C" float Fnr3ReplayTickScale(uint8_t*) noexcept {
  if (!replay_sequence || !phase_backup.applied) { replay_clock.Reset(); return 1.f; }
  const int saved_errno = errno;
  const auto now = std::chrono::steady_clock::now();
  errno = saved_errno;
  const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(now.time_since_epoch()).count();
  return replay_clock.Step(static_cast<uint64_t>(ns), phase_backup.previous.rate * 2);
}
extern "C" uint32_t Fnr3ReplayCountdown(uint32_t object, uint32_t current, float scale) noexcept {
  return replay_countdown.Advance(object, current, scale);
}
// Appends an interrupt callback (r6) and its argument (r7) to the command stream.
extern "C" void __imp__sub_8237A898(PPCContext&, uint8_t*);
extern "C" void sub_8237A898(PPCContext& ctx, uint8_t* base) {
  if (ctx.r6.u32 == kSwapCallback) {
    if (late_frame_release) {
      static bool announced = false;  // only the scheduling thread gets here
      if (!announced) REXLOG_INFO("FNR3 late frame release active, original swap argument {:08X}", ctx.r7.u32);
      announced = true;
      ctx.r7.u64 = LateFrameArgument(ctx.r7.u32, true);
    }
    if (RealTimeSteps()) lost_blanks.Submit(std::exchange(pass_image, false), ctx.r7.u32 >> 16);
  }
  __imp__sub_8237A898(ctx, base);
}
// Interrupt handler of the title's display device (r4): a vertical blank, or a
// callback of the command stream. Every image is released inside one of the two,
// and the device keeps the blank of the last release and the images that arrived.
// The SDK holds its global lock during an interrupt.
extern "C" void __imp__sub_8237A9B8(PPCContext&, uint8_t*);
extern "C" void sub_8237A9B8(PPCContext& ctx, uint8_t* base) {
  if (!RealTimeSteps()) return __imp__sub_8237A9B8(ctx, base);
  const uint32_t device = ctx.r4.u32;
  const auto word = [=](uint32_t offset) -> uint32_t { return *rex::memory::GuestPtr<rex::be<uint32_t>*>(base, device + offset); };
  const uint32_t released = word(15604), arrived = word(15612);
  __imp__sub_8237A9B8(ctx, base);
  if (word(15612) != arrived) lost_blanks.Arrive();
  if (const uint32_t blanks = word(15604) - released) lost_blanks.Release(blanks);
}
