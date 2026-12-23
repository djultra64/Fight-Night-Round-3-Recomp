// The title's own three waits for the command processor against the SDK's real
// command processor thread. No game, device or window. Project work: djultra64.
// fence_wait_guest.cpp, written by the test runner, holds the extracted title
// functions. The option is read once, so each mode is a process of its own.
#include "../src/port_fence_wait.cpp"

#include <algorithm>
#include <csignal>
#include <cstdio>
#include <functional>
#include <string>
#include <thread>
#include <pthread.h>

#include "xenos_command_processor_probe.h"

using namespace probe;
using namespace std::chrono_literals;

extern "C" void sub_8237A3E0(PPCContext&, uint8_t*);
extern std::atomic<uint32_t> hang_reports;  // fence_wait_guest.cpp

namespace {
constexpr uint32_t kTick = 0x12345000, kHangSeen = 0x82843364;  // the watchdog keeps a word in the image
constexpr uint32_t kRingLog2 = 13, kRingWords = 1u << (kRingLog2 + 1);

// The real worker and packets. Only the draw-side registers are left out.
struct Commands : VulkanCommandProcessor {
  using VulkanCommandProcessor::VulkanCommandProcessor;
  std::function<void(uint32_t)> before_store;  // each EVENT_WRITE_SHD, before it writes
  std::atomic<uint32_t> stores{0};
  std::atomic<int64_t> store_time{0};
  bool SetupContext() override { return true; }
  void ShutdownContext() override {}
  void PrepareForWait() override {}
  void ReturnFromWait() override {}
  void OnPrimaryBufferEnd() override {}
  void WriteRegister(uint32_t index, uint32_t) override {
    if (index != XE_GPU_REG_VGT_EVENT_INITIATOR) return;
    const uint32_t store = stores++;
    if (before_store) before_store(store);
    store_time = Clock::now().time_since_epoch().count();
  }
};

rex::memory::Memory* memory;
uint8_t* base;
Commands* commands;
uint32_t device, area, ring, segment, write_index;

uint32_t Read(uint32_t address) { return __builtin_bswap32(__atomic_load_n(reinterpret_cast<uint32_t*>(base + address), __ATOMIC_ACQUIRE)); }
void Write(uint32_t address, uint32_t value) { __atomic_store_n(reinterpret_cast<uint32_t*>(base + address), __builtin_bswap32(value), __ATOMIC_RELEASE); }
uint32_t Allocate(uint32_t size, bool physical = false) {
  const uint32_t address = memory->SystemHeapAlloc(size, 0x1000, physical ? rex::memory::kSystemHeapPhysical : rex::memory::kSystemHeapDefault);
  CHECK(address);
  std::memset(base + address, 0, size);
  return address;
}

// What a title thread needs: a stack and its thread block.
struct Guest {
  uint32_t stack = Allocate(0x1000), pcr = Allocate(0x1000), thread = Allocate(0x1000);
  Guest() { Write(pcr + 256, thread); Write(thread + 332, 0x77); Write(thread + 88, kTick); }
  PPCContext Context() const {
    PPCContext ctx;
    std::memset(static_cast<void*>(&ctx), 0, sizeof(ctx));  // also between fields: contexts are compared as bytes
    ctx.r1.u64 = stack + 0xF00; ctx.r13.u64 = pcr;
    for (auto* r : {&ctx.r14, &ctx.r20, &ctx.r29, &ctx.r30, &ctx.r31}) r->u64 = 0x5A5A0000 + (reinterpret_cast<uintptr_t>(r) - reinterpret_cast<uintptr_t>(&ctx));
    return ctx;
  }
};
using Function = void (*)(PPCContext&, uint8_t*);
PPCContext Call(const Guest& guest, Function function, uint32_t r3, uint32_t r4, uint32_t r5 = 0) {
  auto ctx = guest.Context();
  ctx.r3.u64 = r3; ctx.r4.u64 = r4; ctx.r5.u64 = r5;
  function(ctx, base);
  return ctx;
}

struct Totals { uint64_t waits, sleeps, unhinted, nanoseconds; };
Totals Count() { return {totals.waits, totals.sleeps, totals.unhinted, totals.nanoseconds}; }
Totals Since(const Totals& before) {
  const auto now = Count();
  return {now.waits - before.waits, now.sleeps - before.sleeps, now.unhinted - before.unhinted, now.nanoseconds - before.nanoseconds};
}
void Spin(std::chrono::nanoseconds time) { for (const auto end = Clock::now() + time; Clock::now() < end;) {} }

// The title's own fence packets, sent through the real ring. Returns the fence.
uint32_t Submit(const Guest& guest, uint32_t count = 1, uint32_t segment_word = 0) {
  uint32_t fence = 0;
  for (uint32_t n = 0; n < count; ++n) {
    fence = Read(device + 10396);
    Write(device, segment_word & ~3u); Write(device + 14004, segment_word & 3);
    Call(guest, sub_8237A3E0, device, segment);
    CHECK(Read(device + 10396) == fence + 2);
    for (uint32_t word = 0; word < 8; ++word) {
      Write(ring + 4 * write_index, Read(segment + 4 * word));
      write_index = (write_index + 1) % kRingWords;
    }
  }
  commands->UpdateWritePointer(write_index);
  return fence;
}
void Drain() { while (Read(area + 60) != write_index) std::this_thread::yield(); }

struct Percentiles { double p50, p99, worst; };
Percentiles Summarise(std::vector<double> values) {
  std::sort(values.begin(), values.end());
  return {values[values.size() / 2], values[values.size() * 99 / 100], values.back()};
}
double Microseconds(int64_t nanoseconds) { return nanoseconds / 1000.; }
double ThreadCpu() { timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return t.tv_sec * 1e6 + t.tv_nsec / 1e3; }

// Same registers, same memory and same end, whichever way the title waited.
// With hang, the word never comes, and the title's own watchdog ends the wait.
void Same(const Guest& guest, Function hooked, Function original, uint32_t r3, uint32_t r4, uint32_t r5, bool hang) {
  std::vector<uint8_t> images[2]; PPCContext registers[2]; uint32_t reports[2];
  const uint32_t flags = Read(device + 10432), fence = Read(area);
  for (int n = 0; n < 2; ++n) {
    std::memset(base + guest.stack, 0xCD, 0x1000);
    Write(device + 10432, flags); Write(area, fence); Write(device + 10492, 1); Write(kHangSeen, 0);
    Write(guest.thread + 88, kTick);
    const uint32_t before = hang_reports;
    std::thread clock;
    if (hang)
      clock = std::thread([&] {  // once the wait has noted its start
        for (uint32_t at = 0; Read(guest.stack + at) != kTick; at = (at + 4) & 0xFFF) {}
        std::this_thread::sleep_for(3ms);
        Write(guest.thread + 88, kTick + 2000);
      });
    registers[n] = Call(guest, n ? original : hooked, r3, r4, r5);
    if (hang) clock.join();
    reports[n] = hang_reports - before;
    for (auto [address, size] : {std::pair{device, 0x6000u}, {area, 0x100u}, {guest.stack, 0x1000u}, {guest.thread, 0x1000u}})
      images[n].insert(images[n].end(), base + address, base + address + size);
  }
  CHECK(reports[0] == reports[1] && reports[0] == uint32_t(hang));
  CHECK(images[0] == images[1]);
  CHECK(!std::memcmp(&registers[0], &registers[1], offsetof(PPCContext, v127) + sizeof(PPCVRegister)));
  Write(device + 10432, flags); Write(area, fence); Write(guest.thread + 88, kTick);
}
void SameEnds() {
  Drain();
  Guest guest;
  const uint32_t newest = Read(device + 10396), read = Read(area + 60), current = Read(area + 4);
  const auto fence = [&](uint32_t value, uint32_t counter, bool hang) {
    Write(device + 10396, counter);
    // The awaited fence lives outside the stack image, which is refilled.
    Write(segment + 0x100, value);
    Same(guest, sub_8237A7B0, __imp__sub_8237A7B0, device, segment + 0x100, 0, hang);
    Write(device + 10396, newest);
  };
  fence(Read(area), newest, false);
  fence(Read(area) + 20, newest + 40, true);
  Write(area + 60, 100);
  Same(guest, sub_82379FA8, __imp__sub_82379FA8, device, 108, 4, false);
  Same(guest, sub_82379FA8, __imp__sub_82379FA8, device, 99, 4, true);
  Write(area + 60, read);
  Same(guest, sub_82379B00, __imp__sub_82379B00, device, 0, current & 3, false);
  Same(guest, sub_82379B00, __imp__sub_82379B00, device, 0, (current + 2) & 3, true);
  // The watchdog outside the three waits.
  Write(segment + 0x140, device); Write(segment + 0x144, kTick); Write(segment + 0x148, Read(area));
  Same(guest, sub_82383350, __imp__sub_82383350, segment + 0x140, 0, 0, false);
  std::puts("same registers, memory and end as the title's own loops");
}

void WaitFence(const Guest& guest, uint32_t fence) {
  const uint32_t wanted = guest.pcr + 0x800;
  Write(wanted, fence);
  Call(guest, sub_8237A7B0, device, wanted);
  CHECK(int32_t(Read(area) - fence) >= 0);
  CHECK(!Wait::Current());
}

// Random spacing around the end of the spin, with fences before the awaited one.
void Fences(const char* mode, uint32_t rounds) {
  Guest guest; std::vector<double> latency;
  uint32_t random = 7;
  const auto before = Count();
  for (uint32_t round = 0; round < rounds; ++round) {
    Drain();
    const uint32_t first = commands->stores, last = first + 5;
    random = random * 1664525u + 1013904223u;
    const auto delay = std::chrono::microseconds((random >> 16) % 120);
    commands->before_store = [=](uint32_t) { Spin(delay); };
    const uint32_t fence = Submit(guest, 3);
    errno = EDOM;
    WaitFence(guest, fence);
    const int64_t end = Clock::now().time_since_epoch().count();
    CHECK(errno == EDOM);
    CHECK(commands->stores == last + 1);
    latency.push_back(Microseconds(end - commands->store_time));
  }
  const auto count = Since(before); const auto time = Summarise(latency);
  std::printf("%s: %u fences, %lu waits slept %lu times, %lu without a hint; store to return %.1f us median, %.1f p99, %.1f worst\n",
              mode, rounds, count.waits, count.sleeps, count.unhinted, time.p50, time.p99, time.worst);
  // Every wait is shorter than the limit of one sleep.
  CHECK(time.p50 < 500 && count.unhinted <= rounds / 50);
}

void RingAndSegment(uint32_t rounds) {
  Guest guest; std::vector<double> ring_latency, segment_latency;
  commands->before_store = [](uint32_t) { Spin(150us); };
  for (uint32_t round = 0; round < rounds; ++round) {
    Drain();
    while (write_index < 8 || write_index + 16 >= kRingWords) { Submit(guest); Drain(); }
    const uint32_t read = write_index;
    Submit(guest);
    Call(guest, sub_82379FA8, device, read - 1, 4);  // room that ends inside the packets
    int64_t end = Clock::now().time_since_epoch().count();
    CHECK(Read(area + 60) == write_index);
    ring_latency.push_back(Microseconds(end - commands->store_time));
    const uint32_t next = (Read(area + 4) + 1) & 3;
    Submit(guest, 1, 0x00100000 | next);
    Call(guest, sub_82379B00, device, 0x7FFFFFFF, next);
    CHECK(Read(area + 4) == (0x00100000 | next));
  }
  Drain();
  const auto time = Summarise(ring_latency);
  std::printf("ring room: store to return %.1f us median, %.1f worst\n", time.p50, time.worst);
}

// Ten fences 300 us apart: only the awaited one may end a sleep.
void Intermediate() {
  Guest guest; Drain();
  commands->before_store = [](uint32_t) { Spin(150us); };
  const auto before = Count();
  WaitFence(guest, Submit(guest, 10));
  const auto count = Since(before);
  std::printf("20 stores in 3 ms: %lu sleeps, %lu of them to their limit\n", count.sleeps, count.unhinted);
  CHECK(count.sleeps - count.unhinted == 1);
}

void Reached() {
  Guest guest; Drain();
  const auto before = Count();
  for (int n = 0; n < 1000; ++n) WaitFence(guest, Read(area));
  CHECK(!Since(before).waits);
  // Shorter than the spin. Another program may still take the processor away.
  commands->before_store = [](uint32_t) { Spin(10us); };
  for (int n = 0; n < 200; ++n) WaitFence(guest, Submit(guest));
  std::printf("200 waits of 20 us: %lu slept\n", Since(before).waits);
  CHECK(Since(before).waits < 40);
}

// The word arrives without the command processor: at most one more sleep.
void Silent() {
  Guest guest; Drain();
  std::vector<double> late;
  for (int n = 0; n < 40; ++n) {
    const uint32_t fence = Read(area) + 2, newest = Read(device + 10396);
    Write(device + 10396, fence + 2);
    int64_t stored = 0;
    std::thread other([&] { std::this_thread::sleep_for(2300us); stored = Clock::now().time_since_epoch().count(); Write(area, fence); });
    WaitFence(guest, fence);
    const int64_t end = Clock::now().time_since_epoch().count();
    other.join();
    late.push_back(Microseconds(end - stored));
    Write(area, fence - 2); Write(device + 10396, newest);
  }
  const auto time = Summarise(late);
  std::printf("without hints: %.1f us median, %.1f worst\n", time.p50, time.worst);
  CHECK(time.p50 < 1500);
}

// More sleepers than slots: the rest spins. Everybody returns.
void Crowd() {
  constexpr uint32_t kGuests = Hint::kSlots + 4;
  std::vector<Guest> guests(kGuests);
  for (int round = 0; round < 30; ++round) {
    Drain();
    commands->before_store = [](uint32_t) { Spin(100us); };
    const uint32_t last = Submit(guests[0], kGuests);
    std::vector<std::thread> threads;
    for (uint32_t n = 0; n < kGuests; ++n) threads.emplace_back([&, n] { WaitFence(guests[n], last - 2 * n); });
    for (auto& thread : threads) thread.join();
  }
  CHECK(hint.claimed_ == 0 && hint.armed_ == 0);
}

// The runtime suspends guest threads with a signal and ends them with
// pthread_cancel. Neither may stop the command processor or cut a wait short.
std::atomic<bool> stopped, resume, returned;
void Stop(int) { stopped = true; while (!resume) {} }
void StoppedAndCancelled() {
  std::signal(SIGUSR1, Stop);
  Guest guest, other; Drain();
  std::atomic<bool> go{false};
  commands->before_store = [&](uint32_t) { while (!go) std::this_thread::yield(); };
  uint32_t fence = Submit(other);
  const auto before = totals.sleeps.load();
  std::thread stopped_guest([&] { WaitFence(guest, fence); });
  while (!hint.armed_) std::this_thread::yield();
  std::this_thread::sleep_for(3ms);
  pthread_kill(stopped_guest.native_handle(), SIGUSR1);
  while (!stopped) std::this_thread::yield();
  go = true; Drain();                       // the fence is written while its reader is stopped
  Submit(other, 5); Drain();
  resume = true; stopped_guest.join();
  CHECK(totals.sleeps > before);

  go = false; fence = Submit(other);
  std::thread cancelled([&] {
    WaitFence(guest, fence);
    returned = true;
    pthread_testcancel();
    CHECK(!"cancelled");
  });
  while (!hint.armed_) std::this_thread::yield();
  std::this_thread::sleep_for(3ms);
  pthread_cancel(cancelled.native_handle());
  std::this_thread::sleep_for(5ms);
  CHECK(!returned);
  go = true; cancelled.join();
  CHECK(returned && hint.claimed_ == 0 && hint.armed_ == 0);
  commands->before_store = nullptr;
  std::puts("stopped and cancelled sleepers leave the command processor alone");
}

double CpuShare() {
  Guest guest; Drain();
  commands->before_store = [](uint32_t) { std::this_thread::sleep_for(3ms); };
  const double cpu = ThreadCpu(); const auto start = Clock::now();
  std::vector<double> latency;
  for (int n = 0; n < 60; ++n) {
    WaitFence(guest, Submit(guest));
    latency.push_back(Microseconds(Clock::now().time_since_epoch().count() - commands->store_time));
  }
  const double share = (ThreadCpu() - cpu) / (double((Clock::now() - start).count()) / 1000);
  const auto time = Summarise(latency);
  std::printf("waits of 6 ms: %.1f%% of a processor; store to return %.1f us median, %.1f worst\n", share * 100, time.p50, time.worst);
  return share;
}

int Run(const std::string& mode) {
  static rex::memory::Memory instance;
  CHECK(instance.Initialize());
  memory = &instance; base = memory->virtual_membase();
  CHECK(memory->LookupHeap(0x82840000)->AllocFixed(0x82840000, 0x10000, 0x10000, rex::memory::kMemoryAllocationReserve | rex::memory::kMemoryAllocationCommit,
                                                  rex::memory::kMemoryProtectRead | rex::memory::kMemoryProtectWrite));
  device = Allocate(0x6000); area = Allocate(0x1000, true); ring = Allocate(4 * kRingWords, true); segment = Allocate(0x1000);
  Write(device + 10384, area); Write(device + 10396, 0xFFFFFF00);  // the fence counter wraps early in the run
  Write(area, 0xFFFFFEFE); Write(device + 13984, ~0u); Write(device + 13628, 1);
  commands = Create<Commands>(memory);
  commands->InitializeRingBuffer(memory->GetPhysicalAddress(ring), kRingLog2);
  commands->EnableReadPointerWriteBack(memory->GetPhysicalAddress(area + 60), 6);

  if (mode == "unconnected") {
    // A plugin that never asks for the hint: the title spins as always.
    Silent();
    CHECK(Fnr3GetFenceHint() == &hint && !hint.Connected() && !Count().sleeps && !hint.claimed_);
    return 0;
  }
  std::thread([] { commands->WorkerThreadMain(); }).detach();
  Guest guest; Submit(guest); Drain();
  if (mode == "off") {
    CHECK(!Fnr3GetFenceHint());
    Fences("off", 300); RingAndSegment(100); SameEnds();
    CHECK(CpuShare() > .8);
    CHECK(!hint.Connected() && !Count().waits && !hint.claimed_ && !Wait::Current());
    return 0;
  }
  CHECK(hint.Connected());
  Reached(); Fences("on", 1500); RingAndSegment(300); Intermediate(); Silent(); Crowd(); StoppedAndCancelled(); SameEnds();
  CHECK(CpuShare() < .5);
  const auto start = Clock::now();
  for (int n = 0; n < 1000000; ++n) hint.Written();
  std::printf("each write with nobody asleep: %.1f ns\n", double((Clock::now() - start).count()) / 1e6);
  return 0;
}
}  // namespace

int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "off";
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  CHECK(rex::cvar::SetFlagByName("fnr3_fence_wait", mode == "off" ? "false" : "true"));
  const int result = Run(mode);
  fnr3::port::LogFenceWaits();
  std::puts("PASS");
  std::_Exit(result);
}
