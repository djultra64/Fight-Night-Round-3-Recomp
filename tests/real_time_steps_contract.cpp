// One or two 1/60 s steps per gameplay image, over the title's own loop: task
// phases, world update, round clock, input hand-off, listeners, crowd and present.
// The images leave through the title's own swap callback and interrupt handler, behind
// the queue measured in recorded fights. Guest memory, devices, scene, command
// processor and time are synthetic. Project work: djultra64.
#include "generated/default/fnr3_pch.h"
#include "port_frame_times.h"
#include "port_session.h"
#include "port_timing.h"
#include <rex/cvar.h>
#include <sys/mman.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>
[[noreturn]] void Fail(const char* what) { std::fprintf(stderr, "FAILED %s\n", what); std::exit(1); }
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "line %d: ", __LINE__); Fail(#expr); } } while (false)
#define R(address) uint32_t(REX_LOAD_U32(address))
#define W(address, value) REX_STORE_U32(address, value)
#define GUEST(address) extern "C" void sub_##address(PPCContext& __restrict ctx, uint8_t* base)
#undef REX_CALL_INDIRECT_FUNC
#define REX_CALL_INDIRECT_FUNC(address) Dispatch(address, ctx, base)
#undef REX_MM_LOAD_U32
#undef REX_MM_STORE_U32
#define REX_MM_LOAD_U32(address) ReadGpu(address)
#define REX_MM_STORE_U32(address, value) REX_STORE_U32(address, value)
REXCVAR_DEFINE_STRING(fnr3_resolution, "1080p", "Port/Video", "Resolution");
REXCVAR_DEFINE_STRING(fnr3_frame_rate, "60", "Port/Video", "Frame rate");

constexpr uint32_t sched = 0x100000, head = 0x110000, clock_object = 0x120000, manager = 0x130000, scene = 0x140000,
    input = 0x150000, listeners = 0x160000, crowd = 0x170000, clip = 0x180000, aggregate = 0x190000, device = 0x200000,
    renderer = 0x210000, retire = 0x220000, dispatch = 0x230000, item = 0x240000, data = 0x250000, timer = 0x300000,
    mode = 0x310000, effect = 0x320000, tracking = 0x330000, match = 0x460000, round_clock = 0x470000,
    second_clock = 0x480000, options = 0x490000, parent = 0x4A0000;
// The display device of the interrupts and its shared words, apart from the memory that is compared.
constexpr uint32_t display = 0x900000, shared = 0x910000, processor = 0x920000, interrupt_stack = 0x940000;
constexpr uint32_t kRate = clock_object + 484, kPhases = 0x827C4508, kInterval = 0x8280F184, kTasks = 0x82842B84;
constexpr double kMs = 1e6, kStep = 1e9 / 60;

uint32_t ReadGpu(uint32_t address) {
  switch (address) {
    case 0x7FC86544: return 1;                 // blank interrupt status
    case 0x7FC86530: return 720;               // the SDK reports the frame height as scan line
    case 0x7FC86584: return 1280u << 16 | 720;
  }
  Fail("unexpected register");
}
void HandleInterrupt(PPCContext& ctx, uint8_t* base);
// Command processor and blanks around the title's own interrupt handler, which decides
// when each image is released. The game thread hands over image n once image n - depth is
// released, and its next pass starts at that moment. Depth 0 waits for its own image.
// Only interrupts up to the present have run: a pass cannot know what comes later.
struct Screen {
  uint8_t* base = nullptr;
  unsigned depth = 0;
  bool late_release = true;
  double period = kStep;                    // ns between blanks
  double cpu = 2.8 * kMs, gpu = 6.2 * kMs;  // game thread, then graphics once the previous image is out
  std::function<double(unsigned)> hitch, slow, jitter;  // more of each for an image; delay of the wake-up
  std::function<double(unsigned)> speed;                // relative change of the period at an image
  double released = 0, next_blank = kStep;
  std::deque<std::pair<double, uint32_t>> queue;  // hand-over and swap argument of images not released
  bool arrived = false;                           // the first one waits for its blank
  std::vector<double> commits, releases;
  std::vector<uint32_t> blanks;  // from the previous release to the one of each image

  double Arrival() const {
    if (arrived || queue.empty()) return 1e30;
    return std::max(queue.front().first, released) + gpu + (slow ? slow(unsigned(releases.size())) : 0);
  }
  double Next() const { return std::min(Arrival(), next_blank); }
  void Step() {
    const double arrival = Arrival(), time = Next();
    const uint32_t last = R(display + 15604);
    PPCContext ctx{};
    ctx.r1.u64 = interrupt_stack; ctx.r4.u64 = display; ctx.r13.u64 = processor;
    if (arrival <= next_blank) {
      W(shared + 4, 1); W(shared + 16, fnr3::port::timing::kSwapCallback); W(shared + 20, queue.front().second);
      arrived = true; ctx.r3.u64 = 1;
    } else next_blank += period;
    HandleInterrupt(ctx, base);
    if (!arrived || R(shared + 4)) return;
    released = time; arrived = false; queue.pop_front();
    releases.push_back(time); blanks.push_back(R(display + 15604) - last);
    CHECK(R(display + 15612) == releases.size());
  }
  // Returns when the game thread goes on.
  double Commit(unsigned image, double now, uint32_t word) {
    if (speed) if (const double other = kStep * (1 + speed(image)); other != period) next_blank += other - period, period = other;
    const auto hand_over = [&](double time) { queue.push_back({time, word}); commits.push_back(time); };
    double time = now + cpu + (hitch ? hitch(image) : 0);
    if (!depth) hand_over(time);
    while (releases.size() + depth < image + 1) Step();
    if (image >= depth) time = std::max(time, releases[image - depth]);
    if (jitter) time += jitter(image);
    if (depth) hand_over(time);
    while (Next() <= time) Step();
    return time;
  }
  // What an image kept the screen for, in blanks: not whole if it was late and released on arrival.
  double Shown(size_t image) const { return (releases[image] - (image ? releases[image - 1] : 0)) / period; }
};
struct State {
  uint64_t log = 14695981039346656037ull;  // every modelled call and its argument
  unsigned tasks = 0, worlds = 0, images = 0, hand_offs = 0, signals = 0, polls = 0, owned = 0, releases = 0, stamp = 0;
  unsigned interval = 4, freed = 0, ends = 0;
  std::array<double, 3> listened{};
  std::array<unsigned, 3> listens{};
  double world_time = 0, task_time = 0;
  std::vector<uint32_t> samples, seconds, steps, words;
};
State s;
Screen screen;
double now = 0;
unsigned last_image = 0;
std::function<void(uint8_t*)> before_pass;
extern "C" void __imp__KeGetCurrentProcessType(PPCContext& __restrict ctx, uint8_t*) { ctx.r3.u64 = 1; }
extern "C" void __imp__KeAcquireSpinLockAtRaisedIrql(PPCContext& __restrict, uint8_t*) {}
extern "C" void __imp__KeReleaseSpinLockFromRaisedIrql(PPCContext& __restrict, uint8_t*) {}
void Mark(uint64_t tag, uint64_t value) {
  for (uint64_t part : {tag, value}) s.log = (s.log ^ part) * 1099511628211ull;
}
void Dispatch(uint32_t address, PPCContext& ctx, uint8_t* base);

#define GETTER(address, object) GUEST(address) { ctx.r3.u64 = object; }
GETTER(82203970, clock_object) GETTER(822039E8, aggregate) GETTER(82218D48, listeners) GETTER(82216700, renderer)
GETTER(8221D0E8, retire) GETTER(822188E0, dispatch) GETTER(82218878, dispatch) GETTER(8221B1D8, dispatch)
GETTER(822490E8, dispatch) GETTER(8226FB40, sched) GETTER(8228AE78, effect) GETTER(8228A688, 0)
GETTER(8229B448, options) GETTER(822990D8, options)
GUEST(82243660) { W(clock_object + 436, R(clock_object + 436) + 1); ++s.owned; ctx.r3.u64 = device; }
GUEST(8251B628) { ++s.releases; }
GUEST(8226D988) { ++s.freed; Mark(1, ctx.r3.u32); }
// The producer thread samples the pads after each request. The stamp is the order
// in which samples were taken, so a repeated or older sample shows up as such.
GUEST(8251A9F0) { CHECK(ctx.r4.u32 == 0xFFFFFFFF); ++s.hand_offs; W(input + 708, ++s.stamp); }
GUEST(8251A9F8) { ++s.signals; }
GUEST(8251AA38) {
  const uint32_t user = ctx.r3.u32, out = ctx.r4.u32;
  CHECK(user == s.polls++ % 4);
  if (!user) ++s.stamp;
  W(out, 0); W(out + 4, (user ? 0x8000u : s.stamp) << 16); W(out + 8, 0); W(out + 12, 0);
  ctx.r3.u64 = 0;
}
GUEST(826FC370) { CHECK(ctx.r5.u32 == 700); std::memcpy(base + ctx.r3.u32, base + ctx.r4.u32, 700); }
GUEST(821EE228) {
  ++s.worlds; s.world_time += ctx.f1.f64;
  s.steps.push_back(unsigned(std::lround(ctx.f1.f64 * 60)));
  // The camera and its asynchronous job read the rate again inside the update.
  Mark(2, std::bit_cast<uint64_t>(ctx.f1.f64)); Mark(3, R(kRate));
}
GUEST(82301E48) { W(ctx.r3.u32 + 4, 0); }
GUEST(82201FB8) { Mark(4, ctx.r4.u32); }
GUEST(820ED390) {
  const uint32_t event = R(ctx.r4.u32);
  Mark(event, R(ctx.r4.u32 + 4));
  if (event == 0x82803E10) s.seconds.push_back(R(ctx.r4.u32 + 4));
  s.ends += event == 0x82803DF0;
}
extern "C" void __imp__sub_82388048(PPCContext&, uint8_t*) {}
extern "C" void __imp__sub_8237A898(PPCContext& ctx, uint8_t*) { s.words.push_back(ctx.r7.u32); }
extern "C" void sub_82388048(PPCContext&, uint8_t*);
extern "C" void sub_8237A898(PPCContext&, uint8_t*);
GUEST(826DD188) {
  Mark(5, ctx.r3.u32);
  PPCContext swap{};
  swap.r6.u64 = fnr3::port::timing::kSwapCallback; swap.r7.u64 = R(kInterval) << 16;
  sub_8237A898(swap, base);
  sub_82388048(swap, base);
  using namespace fnr3::port::session;  // the summary in the log counts the same steps
  if (gameplay_pass && rex::cvar::GetFlagByName("fnr3_native60_beta") == "true") CHECK(gameplay_steps == s.steps.back());
  now = screen.Commit(s.images++, now, s.words.back());
}
#include "guest_functions.inc"
void HandleInterrupt(PPCContext& ctx, uint8_t* base) { sub_8237A9B8(ctx, base); }

void Dispatch(uint32_t address, PPCContext& ctx, uint8_t* base) {
  switch (address) {
    case 0x8226F2C0: return sub_8226F2C0(ctx, base);
    case 0x8226E838: return sub_8226E838(ctx, base);
    case 0x820F6178: return sub_820F6178(ctx, base);
    case 0x82265A20:
      // Whatever the scene selects is in place when the mode job runs.
      if (before_pass) before_pass(base);
      return sub_82265A20(ctx, base);
    case 0x8217E588: return sub_8217E588(ctx, base);
    case 0x821820C8: return sub_821820C8(ctx, base);
    case 0x82203A68: return sub_82203A68(ctx, base);
    case 0x82223260: return sub_82223260(ctx, base);
    case 0x82387E08: return sub_82387E08(ctx, base);
    case 0x824C57A0:
      sub_824C57A0(ctx, base);
      ++s.tasks;
      if (s.images + 1 >= last_image) W(sched, R(sched) & ~1u);
      return;
    case 1: s.task_time += ctx.f1.f64; return;
    case 4: s.samples.push_back(R(input + 8)); return;
    case 5: case 6: case 7:
      s.listened[address - 5] += ctx.f1.f64; ++s.listens[address - 5];
      return Mark(address, std::bit_cast<uint64_t>(ctx.f1.f64));
    case 8: ctx.r3.u64 = s.interval; return;
    case 9: s.interval = ctx.r4.u32; return;
    case 10: case 12: return Mark(address, ctx.r3.u32);
    case 11: ctx.r3.u64 = item; return;
    default: std::fprintf(stderr, "%08x from %08x\n", address, unsigned(ctx.lr)); Fail("unexpected target");
  }
}

constexpr std::pair<uint32_t, uint32_t> kRam[] = {{0x100000, 0x810000}, {0x827C0000, 0x82960000}};
bool Set(const char* name, bool on) { return rex::cvar::SetFlagByName(name, on ? "true" : "false"); }

// A 180 s round of a fight in progress, at the title's 30 Hz pass.
struct Fight {
  static constexpr size_t kSpan = 0x100010000ull;
  uint8_t* base;
  PPCContext ctx{};
  Fight(bool real_time, bool late_release = true, bool native60 = true) {
    CHECK(Set("fnr3_real_time_steps", real_time) && Set("fnr3_late_frame_release", late_release) && Set("fnr3_native60_beta", native60));
    base = static_cast<uint8_t*>(mmap(nullptr, kSpan, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
    CHECK(base != MAP_FAILED);
    s = {}; screen = {}; screen.base = base; screen.late_release = late_release; now = 0; before_pass = nullptr;
    auto& stats = fnr3::port::timing::step_stats;
    auto& blanks = fnr3::port::timing::lost_blanks;
    stats.passes = stats.doubles = blanks.lost = blanks.given_up = blanks.stops = blanks.images = 0;
    W(0x82000640, processor + 1024); W(processor + 1024, display); REX_STORE_U8(processor + 268, 2);
    W(display + 10388, shared);
    W(0x820BBFD4, 0x3F800000); W(0x82074AAC, 0x40000000); W(0x820BCB88, 0x3C888889); W(0x82066120, 0x42700000);
    W(0x820BD250, 0x3F7FBE77); W(0x82096F20, 0x43340000); W(0x82073944, 0x42F00000);
    W(0x8295D030, clock_object); W(0x8283FDBC, manager); W(manager + 16, scene); W(manager + 60, scene);
    W(0x82842B48, mode); W(mode + 76, 1); W(kRate, 30); W(kPhases, 1);
    W(0x8284230C, input); W(0x8284236C, data); W(0x82843130, data + 1024); W(0x82843014, data + 2048);
    W(0x8284286C, tracking); W(0x8280F144, device); W(device + 944, 8); W(device + 476, 9);
    W(dispatch, dispatch + 512); W(dispatch + 516, 10); W(dispatch + 12, dispatch + 1024);
    W(retire + 6408, 1); W(retire + 3208, 4); W(retire + 8, 0x300);
    W(manager + 88, 1); W(manager + 12, manager + 256); W(manager + 84, manager + 256); W(manager + 256, item);
    W(item, item + 2048); W(item + 2048 + 20, 11); W(item + 2048 + 12, 12); W(item + 1552, 1); W(effect + 488, 0xFFFFFFFF);
    W(0x82842A2C, 1); W(renderer + 12436, 1); W(0x82804988, 0xFFFFFFFF); W(0x827C44C0, 7);
    W(aggregate, aggregate + 256); W(aggregate + 260, 0x82203A68); W(aggregate + 44, 1); W(aggregate + 12, crowd);
    W(crowd, crowd + 2048); W(crowd + 2052, 0x82223260); W(crowd + 24, clip); W(clip + 176, 1000000);
    W(listeners, listeners + 64);
    for (unsigned i = 0; i < 3; ++i) {  // two chosen by parity, one that always runs
      const uint32_t node = listeners + 128 + 16 * i, object = listeners + 256 + 32 * i;
      W(i ? node - 16 : listeners + 64, node); W(node, listeners + 64); W(node + 8, object);
      W(object, object + 16); W(object + 20, 5 + i); W(object + 4, i == 2 ? 0xFFFFFFFF : i); REX_STORE_U8(object + 8, 1);
    }
    W(sched + 4, head); W(head, head);
    uint32_t previous = head;
    const auto job = [&](uint32_t target, uint32_t object) {
      const uint32_t node = previous + 16, table = object + 1024;
      W(previous, node); W(node, head); W(node + 8, object); previous = node;
      W(object, table); W(object + 4, 0x8226F2C0); W(object + 8, 1); REX_STORE_U16(object + 18, 1); W(table + 16, target);
    };
    job(0x8226E838, 0x400000); job(0x820F6178, match); job(0x82265A20, mode); job(0x8217E588, 0x410000);
    W(0x410000 + 36, 1); W(0x410000 + 24, 0x420000); W(0x420000, 0x420100); W(0x42010C, 1);
    job(0x821820C8, timer); REX_STORE_U8(timer + 144, 1); W(timer + 36, 0x49742400);
    job(4, 0x450000);
    std::memset(static_cast<void*>(&ctx), 0, sizeof(ctx));  // its constructor leaves registers unset
    ctx.r1.u64 = 0x800000;
    W(0x82842350, options); W(options + 320, 0x3F800000); W(options + 352, 2u << 22);
    W(match + 40, round_clock); W(match + 44, second_clock); W(round_clock + 4, 1);
    ctx.r3.u64 = match; sub_820F5DB0(ctx, base);
    REX_STORE_U8(round_clock + 8, 1); REX_STORE_U8(second_clock + 8, 1);
    CHECK(RoundTicks() == 10800);
  }
  ~Fight() {
    while (!screen.queue.empty()) screen.Step();  // no image of this fight reaches the next one
    Fnr3Native60Begin(base);
    W(mode + 76, 0); Fnr3PassBegin(); Fnr3Native60End(base);  // leaves the fight, so its clock stops
    CHECK(!munmap(base, kSpan));
  }
  double RoundTicks() const { return std::bit_cast<float>(R(round_clock + 12)); }
  void Play(unsigned images) {
    last_image = s.images + images;
    ctx.r3.u64 = sched; W(sched, R(sched) & ~1u);
    sub_8226F878(ctx, base);
    CHECK(s.images == last_image && ctx.r1.u32 == 0x800000);
  }
  std::vector<uint8_t> Ram() const {
    std::vector<uint8_t> copy;
    for (auto [from, to] : kRam) copy.insert(copy.end(), base + from, base + to);
    return copy;
  }
  void Ram(const std::vector<uint8_t>& copy) {
    size_t at = 0;
    for (auto [from, to] : kRam) { std::memcpy(base + from, copy.data() + at, to - from); at += to - from; }
  }
  uint64_t Fingerprint() const {
    uint64_t value = 14695981039346656037ull;
    for (auto byte : Ram()) value = (value ^ byte) * 1099511628211ull;
    return value;
  }
  // What must hold however many steps each image takes.
  void CheckClocks() const {
    unsigned steps = 0, twice = 0;
    for (auto n : s.steps) { CHECK(n == 1 || n == 2); steps += n; twice += n == 2; }
    CHECK(s.worlds == s.images && s.tasks == steps && R(kTasks) == steps);          // both time domains agree
    CHECK(twice == fnr3::port::timing::step_stats.doubles);
    CHECK(std::abs(s.world_time - steps / 60.) < 1e-5 && std::abs(s.listened[2] - steps / 60.) < 1e-5);
    for (int parity : {0, 1})  // chosen every other phase, for twice the time
      CHECK(std::abs(s.listened[parity] - steps / 60.) < 1.001 / 60);
    CHECK(s.listens[0] + s.listens[1] == steps && s.listens[2] == s.images);       // one step still calls only half
    CHECK(s.task_time == 0 || std::abs(s.task_time - steps / 60.) < 1e-4);
    CHECK(RoundTicks() == 10800 - double(steps) && R(crowd + 20) == steps);        // round clock and crowd
    CheckInput();
    CHECK(s.owned == s.releases && s.owned == 3 * s.images && !R(clock_object + 436));
    CHECK(s.interval == 1 && R(kInterval) == 1 && R(kRate) == 60 && R(kPhases) == 0 && !REX_LOAD_U8(listeners + 8));
    for (auto word : s.words) CHECK(word == (screen.late_release ? 0x00010064u : 0x00010000u));
  }
  void CheckInput() const {
    CHECK(s.hand_offs == s.images && s.signals == s.images && s.polls == 4 * s.images);  // one hand-off per image
    CHECK(s.samples.size() == s.tasks);
    // Never an input twice, nor an older one. The second phase keeps 16 bits of the order.
    for (size_t i = 1; i < s.samples.size(); ++i) CHECK(int16_t(uint16_t(s.samples[i]) - uint16_t(s.samples[i - 1])) > 0);
  }
  unsigned Steps() const { return s.tasks; }
};
double Noise(unsigned n) { n = n * 2654435761u; n ^= n >> 15; return (n * 2246822519u >> 8) / 16777216. * 2 - 1; }

const auto& counts = fnr3::port::timing::lost_blanks;
const auto& doubles = fnr3::port::timing::step_stats.doubles;
using Setup = std::function<void(Screen&)>;
struct Seen { uint64_t ram, log; unsigned steps, images; double time; auto operator<=>(const Seen&) const = default; };
Seen Observe(bool real_time, bool late_release, unsigned images, const Setup& setup) {
  Fight fight(real_time, late_release);
  setup(screen);
  fight.Play(images);
  fight.CheckClocks();
  CHECK(real_time ? counts.images > 0 : !counts.images);  // nothing is followed with the option off
  return {fight.Fingerprint(), s.log, fight.Steps(), s.images, now};
}
// Blanks that the images kept the screen for beyond their own, except the first one.
unsigned Lost() { unsigned n = 0; for (size_t i = 1; i < screen.blanks.size(); ++i) n += screen.blanks[i] - 1; return n; }

// Images at 60 per second: with and without the option every byte, call and time is the same.
void Sustained() {
  for (unsigned depth : {0u, 1u, 2u})
    for (bool late_release : {false, true})
      for (double hz : {59.94, 59.974, 60., 60.001, 60.06})
        for (double jitter : {0., 2., 6.}) {
          const auto setup = [&](Screen& d) {
            d.depth = depth; d.period = d.next_blank = 1e9 / hz;
            d.slow = [=](unsigned n) { return jitter * kMs * Noise(n); };
          };
          const auto before = Observe(false, late_release, 3600, setup), after = Observe(true, late_release, 3600, setup);
          CHECK(before == after && after.steps == 3600 && !doubles && !counts.lost && !counts.stops && !Lost());
          std::printf("%.3f Hz, late release %d, queue %u, graphics 6.2 +- %.0f ms: 3600 images, 3600 steps, RAM %016llx, calls %016llx, equal\n", hz,
                      late_release, depth, jitter, (unsigned long long)after.ram, (unsigned long long)after.log);
        }
}

// An hour of a fight, blanks slower or faster than 1/60 s, the game thread up to 4 ms late to
// wake up and the system clock corrected all the time. Nothing is lost and nothing is added.
void Hour() {
  const auto refill = [](uint8_t* base) { if (s.images % 5000 == 4999) W(round_clock + 12, std::bit_cast<uint32_t>(10800.f)); };
  const auto play = [&](unsigned images, bool late_release, const Setup& setup) {
    Fight fight(true, late_release);
    const auto* base = fight.base;
    setup(screen); before_pass = refill;
    fight.Play(images);
    fight.CheckInput();
    CHECK(s.worlds == images && fight.Steps() == images && R(kTasks) == images && !doubles);
    CHECK(!counts.lost && !counts.given_up && !counts.stops && !Lost());
    return now / kStep;
  };
  for (double hz : {59.974, 60.0006, 59.94})
    for (bool late_release : {false, true})
      for (unsigned depth : {1u, 2u}) {
        const unsigned images = unsigned(3600 * hz);
        const double blanks = play(images, late_release, [&](Screen& d) {
          d.depth = depth; d.period = d.next_blank = 1e9 / hz;
          d.jitter = [](unsigned n) { return 4 * kMs * (Noise(n) + 1) / 2; };
          d.slow = [](unsigned n) { return 3 * kMs * Noise(~n); };
        });
        std::printf("%.4f Hz, late release %d, queue %u: 60 minutes, %u images, %u steps, 0 lost, %.1f steps of 1/60 s in real time\n", hz, late_release, depth, images, images, blanks);
      }
  // Blanks that change speed under the fight, as a corrected clock would see them.
  for (double change : {.002, .01, .0833, -.002, -.01, -.0833}) {
    play(6000, true, [&](Screen& d) { d.depth = 1; d.speed = [=](unsigned n) { return n < 1500 ? 0. : change; }; });
    std::printf("blanks %+.2f %% from one image on: 6000 images, 6000 steps\n", change * 100);
  }
}

// A two step pass and the title's 30 Hz pass, from the same memory. The listeners run as
// in a recorded fight, without the selection by parity.
void Original() {
  constexpr std::pair<uint32_t, uint32_t> kScreen{display, shared + 0x1000};
  for (unsigned images : {1u, 2u, 10u, 60u}) {
    Fight fight(true);
    auto* base = fight.base;
    W(scene + 108, 1);
    screen.gpu = 1e9 / 30 - screen.cpu;
    fight.Play(6);
    CHECK(s.steps == (std::vector<uint32_t>{1, 1, 2, 2, 2, 2}));
    const auto ram = fight.Ram(); const State state = s; const Screen shown = screen; const double time = now;
    const std::vector<uint8_t> device(base + kScreen.first, base + kScreen.second);
    fight.Play(images);
    CHECK(fight.Steps() == state.tasks + 2 * images);
    fight.CheckInput();
    const auto twice = fight.Ram(); const State seen = s;
    fight.Ram(ram); s = state; screen = shown; now = time;
    std::memcpy(base + kScreen.first, device.data(), device.size());
    CHECK(Set("fnr3_native60_beta", false));
    fight.Play(images);
    const auto original = fight.Ram();
    std::vector<std::pair<uint32_t, std::pair<uint32_t, uint32_t>>> different;
    size_t at = 0;
    const auto word = [](const std::vector<uint8_t>& v, size_t i) { return uint32_t(v[i]) << 24 | v[i + 1] << 16 | v[i + 2] << 8 | v[i + 3]; };
    for (auto [from, to] : kRam)
      for (uint32_t a = from; a < to; a += 4, at += 4)
        if (word(twice, at) != word(original, at)) different.push_back({a, {word(twice, at), word(original, at)}});
    // Only the rate, phases and interval left for the present differ: one blank instead of two.
    const decltype(different) expected{{kRate, {60, 30}}, {kPhases, {0, 1}}, {kInterval, {1, 2}}};
    CHECK(different == expected);
    CHECK(seen.log == s.log && seen.samples == s.samples && seen.steps == s.steps && seen.tasks == s.tasks && seen.listened == s.listened);
    CHECK(seen.hand_offs == s.hand_offs && seen.polls == s.polls && seen.interval == 1 && s.interval == 2);
    CHECK(Set("fnr3_native60_beta", true));  // the fight ends with the option that it had
    std::printf("%u images of two steps: every call, input and byte of the 30 Hz pass, except rate, phases and interval\n", images);
  }
}

// A minute of images slower than 1/60 s, at the blanks of each system.
void Slow() {
  for (double hz : {60., 59.974})
    for (unsigned depth : {0u, 1u, 2u})
      for (bool late_release : {true, false})
        for (double work : {17.2, 18., 20., 22.2, 23.6, 25., 28.6, 33.2}) {
          const double period = 1e9 / hz;
          const unsigned images = unsigned(60000 / (late_release ? work : 2 * period / kMs));
          const auto setup = [&](Screen& d) { d.depth = depth; d.period = d.next_blank = period; d.gpu = work * kMs - (depth ? 0 : d.cpu); };
          const auto before = Observe(false, late_release, images, setup), after = Observe(true, late_release, images, setup);
          const unsigned twice = after.steps - images;
          // Measured like a recorded round, from one image to the last.
          constexpr unsigned first = 60;
          const double seconds = (screen.releases[images - 1 - depth] - screen.releases[first]) / 1e9;
          unsigned steps = 0;
          for (unsigned i = first + 1; i < images - depth; ++i) steps += s.steps[i];
          const double rate = steps / seconds, shown = (images - 1 - depth - first) / seconds;
          CHECK(before.steps == images && before.time == after.time && twice == doubles && twice);
          // Every lost blank is recovered but those of the last images, which are not known yet.
          CHECK(twice <= counts.lost && counts.lost == Lost() && counts.lost - counts.given_up - twice <= 2 && !counts.stops && counts.given_up <= images / 500);
          std::printf("%.3f Hz, %.1f ms of graphics, late release %d, queue %u: %.2f images/s and as many steps before, %.2f steps/s now, %u of one step, %u of two, round clock ratio %.4f\n",
                      hz, work, late_release, depth, shown, rate, images - twice, twice, rate / 60);
          CHECK(rate >= 59.9 && rate <= 60.02 && std::abs(rate / 60 - 1) <= .001);
        }
  // Below 30 images per second two steps per image are not enough and the debt is dropped.
  const auto after = Observe(true, true, 200, [](Screen& d) { d.depth = 1; d.gpu = 40 * kMs; });
  CHECK(after.steps >= 396 && counts.given_up);
  std::printf("40.0 ms of graphics: %.2f images/s, %.2f steps/s, slow motion again\n", 200e9 / after.time, after.steps * 1e9 / after.time);
}

// One image that reaches the command processor late, in ten seconds of images at 60 per second.
void Late() {
  for (unsigned depth : {0u, 1u, 2u}) {
    const auto lose = [&](bool late_release, double lag) {
      const auto setup = [&](Screen& d) {
        d.depth = depth;  // the image arrives so long after its blank
        d.slow = [=, &d](unsigned n) { return n == 30 ? kStep - d.gpu - (depth ? 0 : d.cpu) + lag * kMs : 0; };
      };
      const auto before = Observe(false, late_release, 600, setup), after = Observe(true, late_release, 600, setup);
      CHECK(before.steps == 600 && before.time == after.time && doubles == after.steps - 600);
      for (size_t i = 0; i < s.steps.size(); ++i) CHECK(s.steps[i] == 1 || (i >= 31 + depth && i <= 32 + depth));
      return after.steps - 600;
    };
    for (bool late_release : {false, true})
      for (double lag : {.5, 2., 5., 16.}) {
        const unsigned extra = lose(late_release, lag);
        CHECK(extra == !late_release && counts.lost == extra);  // only a whole blank without an image is lost
        std::printf("%.1f ms late, late release %d, queue %u: 600 images, %u steps\n", lag, late_release, depth, 600 + extra);
      }
    for (auto [lag, due, stops] : {std::tuple{17., 1u, 0u}, {20., 1u, 0u}, {40., 2u, 0u}, {100., 2u, 0u}, {230., 2u, 0u}, {240., 0u, 1u}, {2000., 0u, 1u}}) {
      const unsigned extra = lose(true, lag);
      CHECK(extra == due && counts.stops == stops && counts.lost == counts.given_up + due);
      std::printf("%.0f ms late, late release 1, queue %u: %u extra steps, %u blanks given up, %u stops\n", lag, depth, extra, unsigned(counts.given_up), stops);
    }
  }
}

// A hitch of the game thread that the queue hides, or part of it, at 60 per second. The time
// between two passes says that one was lost; the images say that none was.
void Hitch() {
  for (double hz : {60., 59.974})
    for (unsigned depth : {1u, 2u})
      for (bool late_release : {true, false})
        for (double lag : {20., 25., 27., 28.5, 29.5, 31., 33., 35., 45., 60.}) {
          const auto setup = [&](Screen& d) {
            d.depth = depth; d.period = d.next_blank = 1e9 / hz; d.gpu = 2.5 * kMs;
            d.hitch = [=](unsigned n) { return n == 1500 ? lag * kMs - d.cpu : 0; };
          };
          const auto before = Observe(false, late_release, 2000, setup), after = Observe(true, late_release, 2000, setup);
          const unsigned lost = Lost();
          CHECK(before.steps == 2000 && before.time == after.time && after.steps == 2000 + std::min(lost, 2u) && counts.lost == lost);
          if (!lost) CHECK(before == after);
          if (depth == 2 && lag <= 35) CHECK(!lost);
          double longest = 0;
          for (size_t i = 1490; i < 1510; ++i) longest = std::max(longest, screen.Shown(i));
          std::printf("%.3f Hz, hitch of %.1f ms, late release %d, queue %u: passes up to %.1f ms apart, longest image %.2f blanks, %u extra steps\n",
                      hz, lag, late_release, depth, (screen.commits[1500] - screen.commits[1499]) / kMs, longest, after.steps - 2000);
        }
}

// Into the fight from a stretch at 30 or 20 images per second. The first pass waits for the
// slower images still queued, and the first image may wait for its scene.
void Entry() {
  using Select = std::function<void(uint8_t*)>;
  const std::tuple<const char*, Select, bool> stretches[] = {
      {"corner", [](uint8_t* base) { W(mode + 76, 0); }, false},
      {"presentation", [](uint8_t* base) { W(scene + 56, 1); }, false},
      {"replay", [](uint8_t* base) { W(scene + 56, 1); W(kRate, 20); W(0x82842B24, 1); }, true}};
  for (auto& [name, select, replay] : stretches)
    for (double hz : {60., 59.974})
      for (unsigned depth : {0u, 1u, 2u, 3u})
        for (bool late_release : {false, true})
          for (auto [last_ms, scene_ms] : {std::pair{0., 0.}, {45., 0.}, {0., 40.}, {0., 164.}, {45., 315.}}) {
            Seen seen[2];
            for (bool real_time : {false, true}) {
              Fight fight(real_time, late_release);
              auto* base = fight.base;
              screen.depth = depth; screen.period = screen.next_blank = 1e9 / hz;
              screen.slow = [=, last_ms = last_ms, scene_ms = scene_ms](unsigned n) { return (n == 59 ? last_ms : n == 60 ? scene_ms : 0) * kMs; };
              if (replay) { W(parent + 112, 8); Fnr3ReplaySequenceBegin(base, parent); }
              before_pass = [&, &select = select, &replay = replay](uint8_t* base) {
                if (s.images < 60) return select(base);
                if (s.images == 60 && replay) Fnr3ReplaySequenceEnd(base);
                if (s.images == 60) { W(mode + 76, 1); W(scene + 56, 0); W(kRate, 30); W(kPhases, 1); W(0x82842B24, 0); }
              };
              fight.Play(400);
              CHECK(s.steps.size() >= 340 && std::count(s.steps.end() - 340, s.steps.end(), 1u) == 340);
              for (size_t i = 61; i < screen.blanks.size(); ++i) CHECK(screen.blanks[i] == 1);
              CHECK(!doubles && !counts.lost && !counts.stops);
              fight.CheckInput();
              seen[real_time] = {fight.Fingerprint(), s.log, fight.Steps(), s.images, now};
            }
            CHECK(seen[0] == seen[1]);
            if (late_release && hz < 60 && scene_ms != 40)
              std::printf("%s, queue %u, last image %.0f ms late and first %.0f ms: passes %.1f, %.1f and %.1f ms apart, one step each, equal\n", name, depth, last_ms, scene_ms,
                          (screen.commits[60] - screen.commits[59]) / kMs, (screen.commits[61] - screen.commits[60]) / kMs, (screen.commits[62] - screen.commits[61]) / kMs);
          }
}

// Pauses, menus, corners, replays and 30 FPS mode never take a step more or less.
void Scenes() {
  const auto& passes = fnr3::port::timing::step_stats.passes;
  const auto compare = [&](const char* name, const std::function<void(uint8_t*)>& select, bool replay = false, bool native60 = true) {
    Seen seen[2];
    for (bool real_time : {false, true}) {
      Fight fight(real_time, true, native60);
      auto* base = fight.base;
      screen.depth = 1; screen.gpu = 36 * kMs;  // slow enough to ask for two steps in a fight
      before_pass = select;
      if (select) select(base);
      if (replay) { W(parent + 112, 8); Fnr3ReplaySequenceBegin(base, parent); }
      fight.Play(120);
      if (replay) Fnr3ReplaySequenceEnd(base);
      seen[real_time] = {fight.Fingerprint(), s.log, s.tasks, s.images, now};
      CHECK(!doubles && !passes && !counts.lost);
    }
    CHECK(seen[0] == seen[1]);
    std::printf("%s: %u images, %u tasks, equal\n", name, seen[1].images, seen[1].steps);
  };
  compare("other mode", [](uint8_t* base) { W(mode + 76, 0); });
  compare("scene state 1", [](uint8_t* base) { W(scene + 56, 1); });
  compare("replay", [](uint8_t* base) { W(scene + 56, 1); W(kRate, 20); W(0x82842B24, 1); }, true);
  compare("30 FPS setting", nullptr, false, false);
  {  // the mode job always leaves 30 Hz: any other clock is left alone
    Fight fight(true);
    auto* base = fight.base;
    for (auto [rate, phases] : {std::pair{20u, 1u}, {60u, 0u}, {60u, 1u}, {30u, 0u}})
      for (int pass = 0; pass < 4; ++pass) {
        W(kRate, rate); W(kPhases, phases);
        Fnr3PassBegin(); Fnr3Native60Begin(base); Fnr3Native60End(base); Fnr3PassPresent(base);
        CHECK(R(kRate) == rate && R(kPhases) == phases && !passes);
      }
  }
  // Out of the fight and back, for long or for a moment: nothing of the time away is recovered,
  // not even what the last images of the fight had lost.
  for (unsigned away : {1u, 4u, 90u})
    for (unsigned depth : {0u, 1u, 2u}) {
      Fight fight(true);
      screen.depth = depth;
      before_pass = [=](uint8_t* base) { W(mode + 76, s.images >= 60 && s.images < 60 + away ? 0 : 1); };
      screen.slow = [=](unsigned n) { return n >= 59 && n < 60 + away ? 40 * kMs : 0; };
      fight.Play(300);
      CHECK(passes == 300 - away && !doubles);
      for (size_t i = 0; i < 300; ++i) CHECK(s.steps[i] == (i >= 60 && i < 60 + away ? 2 : 1));  // away, the title's own pass
      std::printf("%u images out of the fight, queue %u: no extra steps\n", away, depth);
    }
  {  // Images that the title submits outside a pass, or more than one in it, are not of the fight.
    Fight fight(true);
    auto* base = fight.base;
    fight.Play(30);
    PPCContext swap{};
    for (int n = 0; n < 5; ++n) {
      swap.r6.u64 = fnr3::port::timing::kSwapCallback; swap.r7.u64 = 1 << 16;
      sub_8237A898(swap, base);
      now = screen.Commit(s.images++, now + 60 * kMs, s.words.back());
    }
    fight.Play(30);
    CHECK(!doubles && !counts.lost && Lost() >= 10);
  }
  // The world is masked out: nothing is drawn, and the next pass starts from the title's selection.
  Fight masked(true);
  screen.gpu = 36 * kMs;
  masked.Play(4);
  CHECK(s.steps == (std::vector<uint32_t>{1, 1, 2, 2}));
}

// The recorded signals carry steps, not images, and the round countdown.
void Signals(const char* output) {
  using namespace fnr3::port;
  std::string error;
  FrameTimeOptions trace;
  trace.output = output; trace.capacity = 1000; trace.real_time_steps = true;
  Fight fight(true);
  screen.depth = 1; screen.gpu = 23.6 * kMs;
  CHECK(InitializeFrameTimes(trace, &error));
  fight.Play(420);
  CHECK(FlushFrameTimes(&error));
  fight.CheckClocks();
  std::printf("420 images, %u steps, %u blanks lost\n", fight.Steps(), unsigned(counts.lost));
}

int main(int argc, char** argv) {
  const std::string test = argc > 1 ? argv[1] : "";
  if (test == "sustained") Sustained();
  else if (test == "hour") Hour();
  else if (test == "original") Original();
  else if (test == "slow") Slow();
  else if (test == "late") Late();
  else if (test == "hitch") Hitch();
  else if (test == "entry") Entry();
  else if (test == "scenes") Scenes();
  else if (test == "signals" && argc > 2) Signals(argv[2]);
  else Fail("usage: probe sustained|hour|original|slow|late|hitch|entry|scenes|signals OUTPUT");
}
