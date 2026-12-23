// The optional recorder and the always-on session summary share the swap hook.
// Runs the port's real hooks at 60 Hz over a fake guest. Project work: djultra64.
#include "port_frame_times.h"
#include "port_session.h"
#include "port_timing.h"
#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>
#include <sys/mman.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <new>
#include <string>
#include <thread>
#include <vector>
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (false)
REXCVAR_DEFINE_STRING(fnr3_resolution, "1080p", "Port/Video", "Resolution");
REXCVAR_DEFINE_STRING(fnr3_frame_rate, "60", "Port/Video", "Frame rate");

namespace {
thread_local size_t allocations = 0;
unsigned guest_swaps = 0, guest_steps = 0;
uint32_t callback_argument = 0;
}
void* operator new(std::size_t size) {
  ++allocations;
  if (void* value = std::malloc(size ? size : 1)) return value;
  throw std::bad_alloc();
}
void operator delete(void* value) noexcept { std::free(value); }
void operator delete(void* value, std::size_t) noexcept { std::free(value); }

extern "C" void __imp__sub_82388048(PPCContext&, uint8_t*) { ++guest_swaps; }
extern "C" void __imp__sub_82218AC0(PPCContext&, uint8_t*) { ++guest_steps; }
extern "C" void __imp__sub_8237A898(PPCContext& ctx, uint8_t*) { callback_argument = ctx.r7.u32; }
extern "C" void __imp__sub_8237A9B8(PPCContext&, uint8_t*) {}
extern "C" void sub_82388048(PPCContext&, uint8_t*);
extern "C" void sub_82218AC0(PPCContext&, uint8_t*);
extern "C" void sub_8237A898(PPCContext&, uint8_t*);

namespace {
void Write(uint8_t* base, uint32_t address, uint32_t value) {
  for (int i = 0; i < 4; ++i) base[address + i] = uint8_t(value >> (24 - 8 * i));
}
// Values the scheduling hooks read; the title selects 30 Hz before each pass.
void SetScene(uint8_t* base, bool gameplay) {
  constexpr uint32_t object = 0x40000000, manager = 0x40010000, modes = 0x40020000, scene = 0x40030000;
  Write(base, 0x8295D030, object); Write(base, object + 484, 30); Write(base, 0x827C4508, 1);
  Write(base, 0x8283FDBC, manager); Write(base, manager + 16, scene); Write(base, scene + 56, 0);
  Write(base, 0x82842B48, modes); Write(base, modes + 76, gameplay);
}
uint64_t WriteCalls() {
  std::ifstream io("/proc/self/io");
  for (std::string name; io >> name;) {
    uint64_t value; io >> value;
    if (name == "syscw:") return value;
  }
  CHECK(!"no write counter"); return 0;
}
}  // namespace

// probe FRAMES LOG CONFIG record|quiet [options]
int main(int argc, char** argv) {
  using namespace fnr3::port;
  rex::cvar::Init(argc, argv);
  rex::InitLogging(rex::BuildLogConfig(argv[2], "error", rex::ParseCategoryLevelsFromConfig(argv[3])));
  session::InitializeLog(argv[3]);
  const bool record = std::string(argv[4]) == "record";
  const std::filesystem::path frames = argv[1];
  std::string error;
  FrameTimeOptions options;
  if (record) { options.output = argv[1]; options.capacity = 10000; }
  CHECK(InitializeFrameTimes(options, &error));
  std::vector<std::function<void()>> posted;
  posted.reserve(16);
  session::Begin("fixture", [&](std::function<void()> task) { posted.push_back(std::move(task)); });
  auto* base = static_cast<uint8_t*>(mmap(nullptr, size_t(1) << 32, PROT_READ | PROT_WRITE,
                                          MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  CHECK(base != MAP_FAILED);
  std::atomic<uint64_t> image{0};
  std::atomic<bool> stop{false};
  std::thread host([&] {  // the UI thread presenting each image once
    for (uint64_t shown = 0; !stop.load();) {
      if (const auto next = image.load(); next != shown) RecordFramePresent(shown = next);
      std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
  });
  auto next = std::chrono::steady_clock::now();
  double hook_ns = 0;
  size_t allocated = 0;
  unsigned swaps = 0, unmarked = 0;
  const auto run = [&](unsigned count, bool gameplay, bool replay = false) {
    for (unsigned i = 0; i < count; ++i) {
      SetScene(base, gameplay);
      Fnr3Native60End(base);
      PPCContext ctx{};
      if (gameplay) { ctx.lr = 0x82203DA0; sub_82218AC0(ctx, base); }
      if (replay) { ctx.lr = 0x82253384; sub_82218AC0(ctx, base); }
      ctx.r6.u64 = 0x82387E08; ctx.r7.u64 = 0x00010000;
      sub_8237A898(ctx, base);
      unmarked += callback_argument != (gameplay ? 0x00010064u : 0x00010000u);
      next += std::chrono::nanoseconds(gameplay && i == 300 ? 40'000'000 : 16'666'667);
      std::this_thread::sleep_until(next);
      const auto before = allocations;
      const auto events = posted.size();
      const auto start = std::chrono::steady_clock::now();
      sub_82388048(ctx, base);
      hook_ns += std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count();
      if (posted.size() == events) allocated += allocations - before;
      ++swaps;
      image.fetch_add(1);
      Fnr3Native60Begin(base);
    }
  };
  run(1, true);  // announces the late release once in the log, before counting writes
  const auto writes = WriteCalls();
  run(60, false); run(720, true);
  CHECK(posted.empty());                              // 12 s of play queue nothing
  run(100, false, true); run(100, false);
  CHECK(WriteCalls() == writes);                      // nothing reaches the disk per frame
  CHECK(!std::filesystem::exists(frames));
  stop.store(true); host.join();
  CHECK(guest_swaps == swaps && guest_steps == 821 && unmarked == 0 && allocated == 0);
  CHECK(posted.size() == 1);                          // one summary, after the play
  for (auto& task : posted) task();
  session::End();
  CHECK(FlushFrameTimes(&error));
  std::printf("ns per hooked swap %.0f\n", hook_ns / swaps);
  rex::FlushLogging();
}
