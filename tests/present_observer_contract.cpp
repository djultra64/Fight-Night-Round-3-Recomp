// The SDK's real presenter and the port's guest hooks feeding the frame recorder.
// The window, surface and GPU backend are fakes. Project work: djultra64.
#include "port_frame_times.h"
#include <rex/ppc/context.h>
#include <rex/ui/presenter.h>
#include <rex/ui/surface.h>
#include <rex/ui/window.h>
#include <rex/ui/windowed_app_context.h>
#include <cstdio>
#include <cstdlib>
#include <string>
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::abort(); } } while (false)

namespace { unsigned guest_steps = 0, guest_swaps = 0; }
extern "C" void __imp__sub_82388048(PPCContext&, uint8_t*) { ++guest_swaps; }
extern "C" void __imp__sub_82218AC0(PPCContext&, uint8_t*) { ++guest_steps; }
extern "C" void Fnr3PassListeners(uint8_t*, uint32_t) noexcept {}  // port_timing.cpp is not in this probe
extern "C" void sub_82388048(PPCContext&, uint8_t*);
extern "C" void sub_82218AC0(PPCContext&, uint8_t*);

namespace {
using namespace rex::ui;
struct Context final : WindowedAppContext {
  void NotifyUILoopOfPendingFunctions() override {}
  void PlatformQuitFromUIThread() override {}
};
struct FakeSurface final : Surface {
  TypeIndex GetType() const override { return kTypeIndex_WaylandSurface; }
  bool GetSizeImpl(uint32_t& width, uint32_t& height) const override { width = 1920; height = 1080; return true; }
};
struct FakeWindow final : Window {
  explicit FakeWindow(WindowedAppContext& context) : Window(context, "fixture", 1920, 1080) {}
  ~FakeWindow() override { EnterDestructor(); }
  bool OpenImpl() override { return true; }
  void RequestCloseImpl() override {}
  std::unique_ptr<Surface> CreateSurfaceImpl(Surface::TypeFlags) override { return nullptr; }
  void RequestPaintImpl() override {}
};
struct FakePresenter final : Presenter {
  FakePresenter() : Presenter(nullptr) { CHECK(InitializeCommonSurfaceIndependent()); }
  Surface::TypeFlags GetSupportedSurfaceTypes() const override { return Surface::kTypeFlag_WaylandSurface; }
  bool CaptureGuestOutput(RawImage&) override { return false; }
  // Implicit vertical sync keeps painting on the UI thread, as the port does.
  SurfacePaintConnectResult ConnectOrReconnectPaintingToSurfaceFromUIThread(
      Surface&, uint32_t, uint32_t, bool, bool& implicit_vsync) override {
    implicit_vsync = true;
    return SurfacePaintConnectResult::kSuccess;
  }
  void DisconnectPaintingFromSurfaceFromUIThreadImpl() override {}
  bool RefreshGuestOutputImpl(uint32_t, uint32_t, uint32_t,
                              std::function<bool(GuestOutputRefreshContext&)>, bool&) override { return refresh; }
  PaintResult PaintAndPresentImpl(bool) override {
    uint32_t index;
    { const auto lock = ConsumeGuestOutput(index, nullptr, nullptr); }
    return result;
  }
  bool refresh = true;
  PaintResult result = PaintResult::kPresented;
  bool Refresh() { return RefreshGuestOutput(1920, 1080, 16, 9, {}); }
  void Paint() { PaintFromUIThread(true); }
  void Lose() { result = PaintResult::kNotPresented; Paint(); result = PaintResult::kPresented; }
  void PaintSuboptimal() { result = PaintResult::kPresentedSuboptimal; Paint(); result = PaintResult::kPresented; }
};
void Step(uint32_t return_address) {
  PPCContext context{};
  context.lr = return_address;
  sub_82218AC0(context, nullptr);
}
void Swap() { PPCContext context{}; sub_82388048(context, nullptr); }
constexpr uint32_t kWorldFrame = 0x82203DA0, kReplay = 0x82253384;
}  // namespace

int main(int, char** argv) {
  using namespace fnr3::port;
  Context context;
  FakeWindow window(context);
  FakeSurface surface;
  FakePresenter presenter;
  presenter.SetWindowSurfaceFromUIThread(&window, &surface);
  // No recorder and no observer: the guest and the host run as before.
  Step(kWorldFrame); Swap(); CHECK(presenter.Refresh()); presenter.Paint();         // image 1
  std::string error;
  FrameTimeOptions options;
  options.output = argv[1];
  options.capacity = 64;
  CHECK(InitializeFrameTimes(options, &error));
  Presenter::SetPresentObserver(&RecordFramePresent);
  for (int i = 0; i < 3; ++i) { Step(kWorldFrame); Swap(); CHECK(presenter.Refresh()); presenter.Paint(); }  // 2 3 4
  presenter.Paint();                                                                // repaint of 4
  Swap(); CHECK(presenter.Refresh()); presenter.PaintSuboptimal();                  // paused world: 5
  Step(kReplay); Swap(); CHECK(presenter.Refresh()); presenter.Paint();             // the replay advances: 6
  CHECK(presenter.Refresh()); CHECK(presenter.Refresh()); presenter.Paint();        // 7 replaced by 8
  presenter.refresh = false; CHECK(!presenter.Refresh()); presenter.refresh = true; // 9 failed
  presenter.Paint();                                                                // still 8
  CHECK(presenter.Refresh()); presenter.Lose(); presenter.Paint();                  // 10, second try
  CHECK(FlushFrameTimes(&error));
  presenter.Paint();                                                                // after the flush
  Presenter::SetPresentObserver(nullptr);
  presenter.SetWindowSurfaceFromUIThread(nullptr, nullptr);
  CHECK(guest_steps == 5 && guest_swaps == 6);
}
