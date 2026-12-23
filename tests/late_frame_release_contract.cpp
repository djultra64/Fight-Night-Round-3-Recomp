// Runs the title's own swap wait, interrupt callback and blank handler against a
// simulated command processor. No game, device or window. Project work: djultra64.
// guest_functions.inc holds private generated code extracted by the test runner.
#include "generated/default/fnr3_pch.h"
#include "port_timing.h"
#include <rex/cvar.h>
#include <sys/mman.h>
#include <cmath>
#include <cstdio>
#include <deque>
#include <string>
#include <thread>
#include <vector>
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::abort(); } } while (false)

namespace {
constexpr uint32_t kHeight = 720;  // graphics_system.cpp returns the frame height as scan line
uint32_t ReadGpu(uint32_t address) {
  switch (address) {
    case 0x7FC86544: return 1;                    // blank interrupt status
    case 0x7FC86530: return kHeight;              // D1MODE_V_COUNTER
    case 0x7FC86584: return 1280u << 16 | kHeight;  // D1MODE_VIEWPORT_SIZE
  }
  std::fprintf(stderr, "unexpected register %08X\n", address); std::abort();
}
void CallGuest(uint32_t address, PPCContext& ctx, uint8_t* base);
}  // namespace
#undef REX_MM_LOAD_U32
#undef REX_MM_STORE_U32
#undef REX_CALL_INDIRECT_FUNC
#define REX_MM_LOAD_U32(a) ReadGpu(a)
#define REX_MM_STORE_U32(a, v) REX_STORE_U32(a, v)
#define REX_CALL_INDIRECT_FUNC(a) CallGuest(a, ctx, base)
#define STUB(name) extern "C" void name(PPCContext& __restrict, uint8_t*)
STUB(sub_8237A6B8) { std::abort(); }  // command segment switch: capacity is reserved
STUB(sub_82382FC8) { std::abort(); }
extern "C" void __imp__KeGetCurrentProcessType(PPCContext& __restrict ctx, uint8_t*) { ctx.r3.u64 = 1; }
STUB(__imp__KeAcquireSpinLockAtRaisedIrql) {}
STUB(__imp__KeReleaseSpinLockFromRaisedIrql) {}
#include "guest_functions.inc"

namespace {
void CallGuest(uint32_t address, PPCContext& ctx, uint8_t* base) {
  CHECK(address == 0x82387E08);
  sub_82387E08(ctx, base);
}
constexpr double kPeriod = 1000. / 59.97403;
constexpr uint32_t kDevice = 0x40000000, kScratch = 0x00200000, kCommands = 0x00300000,
                   kHandlerStack = 0x00500000, kGuestStack = 0x00600000, kSlot = 0x00700000;

struct Machine {
  uint8_t* base;
  double released = 0, next_blank = kPeriod;
  int blanks = 0;
  uint32_t scratch_registers[8]{}, argument = 0;

  explicit Machine(uint8_t* memory) : base(memory) {
    Write(0x82000640, kSlot); Write(0x82000644, kSlot); Write(kSlot, kDevice);
    Write(kDevice + 10388, kScratch); Write(kDevice + 13976, 1);
    for (uint32_t offset : {11452u, 15596u, 15600u, 15604u, 15608u, 15612u, 13772u}) Write(kDevice + offset, 0);
    for (uint32_t n = 0; n < 8; ++n) Write(kScratch + 4 * n, 0);
  }
  uint32_t Read(uint32_t a) const { return REX_LOAD_U32(a); }
  void Write(uint32_t a, uint32_t v) { REX_STORE_U32(a, v); }
  void Interrupt(uint32_t source) {
    PPCContext ctx{};
    ctx.r1.u64 = kHandlerStack; ctx.r3.u64 = source; ctx.r4.u64 = kDevice; ctx.r13.u64 = kSlot + 0x1000;
    REX_STORE_U8(kSlot + 0x1000 + 268, 2);  // processor 2, as DispatchInterruptCallback
    sub_8237A9B8(ctx, base);
  }
  void AdvanceTo(double time) {
    while (next_blank <= time) { Interrupt(0); ++blanks; next_blank += kPeriod; }
  }
  // Guest side: append the wait, callback and second wait for one frame.
  std::vector<uint32_t> Submit(uint32_t interval_state) {
    Write(kDevice + 13772, interval_state);
    Write(kDevice, kCommands); Write(kDevice + 8, kCommands + 0x10000);
    PPCContext ctx{};
    ctx.r1.u64 = kGuestStack; ctx.r3.u64 = kDevice;
    sub_82387ED8(ctx, base);
    std::vector<uint32_t> words;
    for (uint32_t a = kCommands + 4; a <= Read(kDevice); a += 4) words.push_back(Read(a));
    return words;
  }
  // Command processor side: returns when the frame's last wait is satisfied.
  double Execute(const std::vector<uint32_t>& words, double arrival) {
    AdvanceTo(arrival);
    double time = arrival;
    for (size_t i = 0; i < words.size();) {
      const uint32_t packet = words[i++], count = (packet >> 16 & 0x3FFF) + 1;
      if (packet >> 30 == 0) {
        for (uint32_t n = 0; n < count; ++n) {
          const uint32_t index = (packet & 0x7FFF) + (packet & 0x8000 ? 0 : n), value = words[i + n];
          if (index >= 0x578 && index < 0x580) {  // scratch registers are written back to memory
            scratch_registers[index - 0x578] = value;
            Write(kScratch + 4 * (index - 0x578), value);
            if (index == 0x57D) argument = value;
          }
        }
      } else if (const uint32_t opcode = packet >> 8 & 0x7F; opcode == 0x54) {
        CHECK(words[i] == 4); Interrupt(1);
      } else if (opcode == 0x3C) {
        CHECK((words[i] & 0x17) == 0x13);  // memory equals reference
        const uint32_t address = words[i + 1] & ~3u;
        CHECK(address >= kScratch && address < kScratch + 32);
        while ((Read(address) & words[i + 3]) != words[i + 2]) {
          time = next_blank; AdvanceTo(time);
          CHECK(time < arrival + 10 * kPeriod);  // a hang would be an accepted regression
        }
      }
      i += count;
    }
    return released = time;
  }
};

// Values the scheduling hooks read to recognise native gameplay.
struct Scene {
  uint8_t* base;
  void Set(uint32_t mode, uint32_t state) {
    REX_STORE_U32(0x8295D030, 0x00800000); REX_STORE_U32(0x8283FDBC, 0x00810000);
    REX_STORE_U32(0x82842B48, 0x00820000); REX_STORE_U32(0x00810010, 0x00830000);
    REX_STORE_U32(0x0082004C, mode); REX_STORE_U32(0x00830038, state);
  }
  void Pass() {  // one scheduler pass: restore, stock clock selection, native override
    Fnr3Native60Begin(base);
    REX_STORE_U32(0x008001E4, 30); REX_STORE_U32(0x827C4508, 1);
    Fnr3Native60End(base);
  }
  uint32_t Rate() const { return REX_LOAD_U32(0x008001E4); }
};

struct Run { std::vector<double> gaps; std::vector<uint32_t> arguments; int blanks; };
// late[n]: arrival relative to the frame's next blank; negative is early.
Run Play(uint8_t* base, uint32_t interval_state, const std::vector<double>& late, Scene& scene) {
  Machine machine(base); Run run;
  const int interval = interval_state == 4 ? 3 : interval_state == 2 ? 2 : 1;
  double target = machine.next_blank;
  for (double offset : late) {
    scene.Pass();
    const auto words = machine.Submit(interval_state);
    const double before = machine.released, arrival = std::max(before, target + offset);
    const double now = machine.Execute(words, arrival);
    run.gaps.push_back(now - before); run.arguments.push_back(machine.argument);
    CHECK(machine.Read(kDevice + 15604) == uint32_t(machine.blanks));   // release bound to a blank
    CHECK(int32_t(machine.Read(kDevice + 15608)) <= 0);                 // nothing left pending
    target = machine.next_blank + (interval - 1) * kPeriod;
  }
  run.blanks = machine.blanks;
  return run;
}
bool Near(double a, double b) { return std::abs(a - b) < 1e-6; }
}  // namespace

int main(int argc, char** argv) {
  const bool enabled = argc > 1 && std::string(argv[1]) == "on";
  CHECK(rex::cvar::SetFlagByName("fnr3_late_frame_release", enabled ? "true" : "false"));
  auto* base = static_cast<uint8_t*>(mmap(nullptr, 0x100010000ull, PROT_READ | PROT_WRITE,
                                          MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  CHECK(base != MAP_FAILED);
  Scene scene{base}; scene.Set(1, 0);

  // Early frames always leave at their blank.
  for (double early : {.5, 2., 5., 15.}) {
    const auto run = Play(base, 1, {-2, -early, -early, -2}, scene);
    for (double gap : run.gaps) CHECK(Near(gap, kPeriod));
    CHECK(scene.Rate() == 60);
    for (uint32_t argument : run.arguments) CHECK(argument == (enabled ? 0x00010064u : 0x00010000u));
  }
  // A late frame: the original waits for a second blank, the policy does not.
  for (double late : {.013, .5, 2., 5., 20.}) {
    const auto run = Play(base, 1, {-2, late, -2, -2}, scene);
    const int passed = int(late / kPeriod);
    std::printf("late %6.3f ms: gaps %.3f %.3f %.3f\n", late, run.gaps[1], run.gaps[2], run.gaps[3]);
    if (enabled) {
      CHECK(Near(run.gaps[1], kPeriod + late));
      CHECK(Near(run.gaps[2], kPeriod - (late - passed * kPeriod)));  // back on the grid
    } else {
      CHECK(Near(run.gaps[1], (2 + passed) * kPeriod));
      CHECK(Near(run.gaps[2], kPeriod));
    }
    CHECK(Near(run.gaps[3], kPeriod));
  }
  // Long mixed run: never more releases than blanks.
  std::vector<double> mixed; uint32_t random = 7;
  for (int n = 0; n < 20000; ++n) {
    random = random * 1664525u + 1013904223u;
    mixed.push_back(random >> 8 & 15 ? -double(random >> 16 & 7) : double(random >> 16 & 31));
  }
  const auto fast = Play(base, 1, mixed, scene);
  CHECK(int(mixed.size()) <= fast.blanks);
  std::printf("mixed: %zu frames, %d blanks\n", mixed.size(), fast.blanks);
  // 30 and 20 FPS intervals keep the original word and schedule, also in gameplay.
  for (uint32_t state : {2u, 4u})
    for (double late : {-2., .5, 2., 5., 20.}) {
      const auto run = Play(base, state, {-2, late, -2}, scene);
      const int interval = state == 4 ? 3 : 2;
      CHECK(run.arguments[1] == uint32_t(interval) << 16);
      CHECK(Near(run.gaps[1], late < 0 ? interval * kPeriod : (interval + 1 + int(late / kPeriod)) * kPeriod));
    }
  // Scene change, load, pause and return: only native gameplay passes are marked.
  for (auto [mode, state, marked] : {std::array{1, 0, 1}, {0, 0, 0}, {1, 1, 0}, {1, 0, 1}}) {
    scene.Set(mode, state);
    const auto run = Play(base, 1, {-2, 2, -2}, scene);
    CHECK(run.arguments[1] == (enabled && marked ? 0x00010064u : 0x00010000u));
  }
  // Recorded replay sequences advance with wall time and are left alone.
  scene.Set(1, 0); REX_STORE_U32(0x00840070, 8); Fnr3ReplaySequenceBegin(base, 0x00840000);
  CHECK(Play(base, 1, {-2}, scene).arguments[0] == 0x00010000u);
  Fnr3ReplaySequenceEnd(base);
  // The title's idle swap worker submits from its own thread and is not marked.
  scene.Pass();
  Machine machine(base); std::vector<uint32_t> words;
  std::thread([&] { words = machine.Submit(1); }).join();
  machine.Execute(words, 1); CHECK(machine.argument == 0x00010000u);
  machine.Execute(machine.Submit(1), kPeriod + 1);
  CHECK(machine.argument == (enabled ? 0x00010064u : 0x00010000u));
  // Other callbacks inserted through the same helper keep their argument.
  PPCContext ctx{}; ctx.r1.u64 = kGuestStack; ctx.r3.u64 = kDevice; ctx.r4.u64 = kCommands;
  ctx.r5.u64 = 0x01000001; ctx.r6.u64 = 0x82386858; ctx.r7.u64 = 0x00010000;
  sub_8237A898(ctx, base);
  bool seen = false;
  for (uint32_t a = kCommands; a < kCommands + 64; a += 4)
    if (machine.Read(a) == 0x82386858) seen = machine.Read(a + 4) == 0x00010000;
  CHECK(seen);
  std::puts("ok");
  return 0;
}
