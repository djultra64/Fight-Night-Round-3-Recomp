// What a fresh installation and an edited settings file give to the options
// that decide the pace of a fight. Same order as the application: command line,
// settings file and, after it, the GPU plugin with its own option. No guest code
// runs here. Project work: djultra64.
#include "port_session.h"
#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>
#include <dlfcn.h>
#include <cstdio>
#include <functional>
#include <vector>
#define STUB(name) extern "C" void name(PPCContext&, uint8_t*) {}
REXCVAR_DEFINE_STRING(fnr3_resolution, "720p", "Port/Video", "Resolution");
REXCVAR_DEFINE_STRING(fnr3_frame_rate, "60", "Port/Video", "Frame rate");
STUB(__imp__sub_8237A898) STUB(__imp__sub_8237A9B8)
STUB(__imp__sub_82383350) STUB(__imp__sub_8237A7B0) STUB(__imp__sub_82379FA8) STUB(__imp__sub_82379B00)

// probe PLUGIN CONFIG LOG [options]
int main(int argc, char** argv) {
  if (argc < 4) return 64;
  rex::cvar::Init(argc, argv);
  rex::cvar::LoadConfig(argv[2]);
  if (!dlopen(argv[1], RTLD_NOW | RTLD_LOCAL)) { std::fprintf(stderr, "%s\n", dlerror()); return 2; }
  rex::InitLogging(rex::BuildLogConfig(argv[3], "error", rex::ParseCategoryLevelsFromConfig(argv[2])));
  fnr3::port::session::InitializeLog(argv[2]);
  fnr3::port::session::Begin("fixture", [](std::function<void()>) {});
  fnr3::port::session::End();
  rex::FlushLogging();
  for (const char* name : {"fnr3_late_frame_release", "fnr3_real_time_steps", "fnr3_guest_queue_frames", "fnr3_fence_wait",
                           "fnr3_native60_beta", "fnr3_guest_queue_compare", "fnr3_trace_steps"})
    std::printf("%s=%s\n", name, rex::cvar::GetFlagInfo(name) ? rex::cvar::GetFlagByName(name).c_str() : "(missing)");
}
