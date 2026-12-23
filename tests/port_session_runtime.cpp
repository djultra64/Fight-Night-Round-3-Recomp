// Session evidence against the real logging library. Project work: djultra64.
#include "port_session.h"
#include <SDL3/SDL.h>
#include <rex/cvar.h>
#include <rex/logging.h>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <new>
#include <vector>
REXCVAR_DEFINE_STRING(fnr3_resolution, "720p", "Port/Video", "Resolution");
REXCVAR_DEFINE_STRING(fnr3_frame_rate, "60", "Port/Video", "Frame rate");
REXCVAR_DEFINE_STRING(fnr3_glyph_root, "", "Port", "Folder");
REXCVAR_DEFINE_STRING(fnr3_frame_trace, "", "Port", "File");
// Two of the four pacing options: the log names the ones that exist.
REXCVAR_DEFINE_BOOL(fnr3_real_time_steps, true, "FNR3", "Steps");
REXCVAR_DEFINE_INT32(fnr3_guest_queue_frames, 2, "FNR3", "Queue");

namespace { size_t allocations = 0; }
void* operator new(std::size_t size) {
  ++allocations;
  if (void* value = std::malloc(size ? size : 1)) return value;
  throw std::bad_alloc();
}
void operator delete(void* value) noexcept { std::free(value); }
void operator delete(void* value, std::size_t) noexcept { std::free(value); }

// probe LOG CONFIG [options]: the same order the application uses.
int main(int argc, char** argv) {
  using namespace fnr3::port::session;
  rex::cvar::Init(argc, argv);
  OnSwap();  // before the session begins
  rex::InitLogging(rex::BuildLogConfig(argv[1], rex::cvar::GetFlagByName("log_level"),
                                       rex::ParseCategoryLevelsFromConfig(argv[2])));
  InitializeLog(argv[2]);
  REXLOG_INFO("core startup event");
  REXGPU_INFO("gpu detail");
  REXGPU_ERROR("gpu failure");
  if (!SDL_Init(SDL_INIT_VIDEO)) std::cout << "no video: " << SDL_GetError() << "\n";
  std::vector<std::function<void()>> posted;
  Begin("9.8.7 {test}", [&](std::function<void()> task) { posted.push_back(std::move(task)); });
  gameplay_pass = true;
  constexpr int kSwaps = 2'000'000;
  const auto before = allocations;
  const auto start = std::chrono::steady_clock::now();
  for (int i = 0; i < kSwaps; ++i) OnSwap();
  const auto spent = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count();
  if (allocations != before || !posted.empty()) return 3;
  std::cout << "ns per swap " << spent / kSwaps << "\n";
  End();
  OnSwap();
  End();
  rex::FlushLogging();
}
