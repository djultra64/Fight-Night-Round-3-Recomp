// Which guest images reach the host when the driver holds one paint at a time.
// Real: the SDK's presenter mailbox, the FNR3 paint limiter and the rule for the
// guest frame to await. Fake, in virtual time: GPU cost and the driver's wait.
// Without arguments it checks synthetic scenes. With a recorded
// x.signals.jsonl it replays the run at both depths. Project work: djultra64.
#include <rex/graphics/vulkan/fnr3_guest_queue.h>
#include <rex/ui/fnr3_present_policy.h>
#include <rex/ui/presenter.h>
#include <rex/ui/surface.h>
#include <rex/ui/window.h>
#include <rex/ui/windowed_app_context.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (false)
namespace {
using namespace rex::ui;
using Ns = int64_t;
constexpr Ns kMs = 1'000'000, kBlank = 16'674'000;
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
  std::unique_ptr<Surface> CreateSurfaceImpl(Surface::TypeFlags) override { return std::make_unique<FakeSurface>(); }
  void RequestPaintImpl() override { pending = true; }  // like WindowSDL: one queued request
  bool pending = false;
};
struct FakePresenter final : Presenter {
  FakePresenter() : Presenter(nullptr) { CHECK(InitializeCommonSurfaceIndependent()); }
  Surface::TypeFlags GetSupportedSurfaceTypes() const override { return Surface::kTypeFlag_WaylandSurface; }
  bool CaptureGuestOutput(RawImage&) override { return false; }
  SurfacePaintConnectResult ConnectOrReconnectPaintingToSurfaceFromUIThread(
      Surface&, uint32_t, uint32_t, bool, bool& implicit_vsync) override {
    implicit_vsync = true;
    return SurfacePaintConnectResult::kSuccess;
  }
  void DisconnectPaintingFromSurfaceFromUIThreadImpl() override {}
  bool RefreshGuestOutputImpl(uint32_t, uint32_t, uint32_t,
                              std::function<bool(GuestOutputRefreshContext&)>, bool&) override { return true; }
  PaintResult PaintAndPresentImpl(bool) override {
    uint32_t index;
    { const auto lock = ConsumeGuestOutput(index, nullptr, nullptr); }
    return PaintResult::kPresented;
  }
};
uint64_t shown_image = 0;

// One guest frame: the command processor needs `cpu`, the GPU `gpu`, and the
// title does not hand it over before `earliest` nor sooner than `pace` later.
struct Frame { Ns earliest, pace, cpu, gpu; };
struct Guest { std::vector<Ns> ready, done; };
Guest Run(const std::vector<Frame>& frames, uint32_t depth) {
  Guest guest;
  Ns closed[fnr3::guest_queue::kSdkDepth] = {};  // GPU completion, by closed frame slot
  for (uint64_t i = 0; i < frames.size(); ++i) {
    const auto& f = frames[i];
    const uint64_t frame = i + 1;  // the SDK numbers frames from 1
    const Ns previous = i ? guest.ready.back() : 0;
    const Ns open = std::max(previous, closed[fnr3::guest_queue::AwaitSlot(frame, depth)]);
    const Ns ready = std::max({f.earliest, previous + f.pace, open + f.cpu});
    // Draws are submitted as the guest buffers end, ahead of the swap.
    const Ns done = std::max(i ? guest.done.back() : 0, open + f.cpu / 2) + f.gpu;
    guest.ready.push_back(ready);
    guest.done.push_back(closed[frame % fnr3::guest_queue::kSdkDepth] = std::max(done, ready));
  }
  return guest;
}
enum class Driver { kNoWait, kPreviousPaint, kOwnPaint };
struct Paint { uint64_t image; Ns returned; bool operator==(const Paint&) const = default; };
std::vector<Paint> Present(const Guest& guest, Driver driver) {
  Context context;
  FakeWindow window(context);
  FakePresenter presenter;
  CHECK(window.Open());
  window.SetPresenter(&presenter);  // the real request path
  Presenter::SetPresentObserver([](uint64_t image) noexcept { shown_image = image; });
  fnr3::presentation::Limiter limiter;
  window.pending = false;
  std::vector<Paint> paints;
  size_t next = 0;
  Ns now = 0, previous_paint = 0;
  const auto until = [&](Ns time) {
    for (; next < guest.ready.size() && guest.ready[next] <= time; ++next)
      presenter.RefreshGuestOutput(1920, 1080, 16, 9, {});
  };
  while (true) {
    until(now);
    if (!window.pending) {
      if (next == guest.ready.size()) break;
      until(now = std::max(now, guest.ready[next]));
    }
    now = Ns(limiter.Next(uint64_t(now), 60));  // WindowSDL::HandlePaintEvent
    until(now);
    window.pending = false;
    if (driver == Driver::kPreviousPaint) until(now = std::max(now, previous_paint));
    presenter.PaintFromUIThread(true);
    previous_paint = std::max(now, guest.done[shown_image - 1]) + kMs / 5;
    now += 3 * kMs / 10;
    if (driver == Driver::kOwnPaint) now = std::max(now, previous_paint);
    paints.push_back({shown_image, now});
  }
  Presenter::SetPresentObserver(nullptr);
  window.SetPresenter(nullptr);
  return paints;
}
size_t Lost(const std::vector<Paint>& paints, size_t from = 0) {
  size_t lost = 0;
  for (size_t i = std::max<size_t>(from, 1); i < paints.size(); ++i) lost += paints[i].image - paints[i - 1].image - 1;
  return lost;
}
constexpr Driver kWaiting[] = {Driver::kPreviousPaint, Driver::kOwnPaint};

void Synthetic(uint32_t fixed) {
  // Saturated GPU: every cost seen in the 2160p run, and beyond.
  for (Ns gpu : {18 * kMs, 21 * kMs, Ns(23.6 * kMs), Ns(26.3 * kMs), 33 * kMs, 40 * kMs})
    for (Ns cpu : {2 * kMs, 5 * kMs, 8 * kMs, 12 * kMs}) {
      const std::vector<Frame> scene(3000, {0, kBlank, cpu, gpu});
      const Guest before = Run(scene, 3), after = Run(scene, fixed);
      for (Driver driver : kWaiting) {
        const auto half = Present(before, driver), all = Present(after, driver);
        CHECK(Lost(half) > 1450);              // the defect: one image in two
        CHECK(Lost(all, 20) == 0);             // every one is shown
      }
      CHECK(Lost(Present(before, Driver::kNoWait)) == 0);  // neither limiter nor mailbox drops any
      // The GPU never runs dry: it finishes the last frame at the same time.
      CHECK(after.done.back() - before.done.back() <= kMs);
    }
  // On pace the shorter queue is never awaited: same images at the same times.
  for (Ns pace : {kBlank, 2 * kBlank})
    for (Ns gpu : {6 * kMs, 10 * kMs, 14 * kMs, 16 * kMs}) {
      const std::vector<Frame> scene(3000, {0, pace, 8 * kMs, gpu});
      for (Driver driver : {Driver::kNoWait, kWaiting[0], kWaiting[1]}) {
        const auto before = Present(Run(scene, 3), driver), after = Present(Run(scene, fixed), driver);
        CHECK(before == after && Lost(after) == 0);
      }
    }
  // The rule itself: the ring slot of frame N - depth.
  using namespace fnr3::guest_queue;
  for (uint64_t frame = 3; frame < 100; ++frame) {
    CHECK(AwaitSlot(frame, 3) == frame % 3 && AwaitSlot(frame, 2) == (frame - 2) % 3);
    CHECK(AwaitSlot(frame, 0) == frame % 3 && AwaitSlot(frame, 9) == frame % 3);
  }
  CHECK(AwaitSlot(1, 2) == 2 && AwaitSlot(1, 3) == 1);  // before frame 1: empty slots
  CHECK(Depth(2) == 2 && Depth(3) == 3 && Depth(0) == 3 && Depth(7) == 3);
}

// Recorded swaps. The guest hands an image over as it enters the next swap. A
// scene paced at 60 or 30 keeps those times; a slower one is limited by the GPU,
// whose cost per frame is then the interval itself.
void Replay(const char* path, double cost60) {
  std::FILE* file = std::fopen(path, "r");
  CHECK(file);
  std::vector<Ns> swaps;
  std::vector<uint64_t> recorded;
  char line[512];
  while (std::fgets(line, sizeof line, file)) {
    if (const char* at = std::strstr(line, "\"type\":\"swap\"") ? std::strstr(line, "\"steady_ns\":") : nullptr)
      swaps.push_back(std::strtoll(at + 12, nullptr, 10));
    else if (const char* image = std::strstr(line, "\"image\":")) recorded.push_back(std::strtoull(image + 8, nullptr, 10));
  }
  std::fclose(file);
  CHECK(swaps.size() > 100);
  std::vector<Frame> frames;
  size_t limited = 0;
  Ns base = swaps[0] - kMs;
  for (size_t i = 0; i + 1 < swaps.size(); ++i) {
    std::vector<Ns> near;
    for (size_t j = i > 8 ? i - 8 : 0; j < std::min(swaps.size() - 1, i + 9); ++j) near.push_back(swaps[j + 1] - swaps[j]);
    std::nth_element(near.begin(), near.begin() + near.size() / 2, near.end());
    const Ns median = near[near.size() / 2];
    const bool saturated = median > 18 * kMs && median < 30 * kMs;
    limited += saturated;
    if (saturated) frames.push_back({0, std::min<Ns>(kBlank, swaps[i + 1] - swaps[i]), 3 * kMs, swaps[i + 1] - swaps[i]});
    else frames.push_back({swaps[i + 1] - base, 0, 0, median < 18 * kMs ? Ns(cost60 * kMs) : 22 * kMs});
  }
  size_t real = 0;
  for (size_t i = 1; i < recorded.size(); ++i) real += recorded[i] > recorded[i - 1] ? recorded[i] - recorded[i - 1] - 1 : 0;
  const Guest three = Run(frames, 3), two = Run(frames, 2);
  std::printf("%zu images, %zu GPU-limited; recorded run lost %zu\n", frames.size(), limited, real);
  const char* names[] = {"no wait", "previous paint", "own paint"};
  for (Driver driver : {Driver::kNoWait, Driver::kPreviousPaint, Driver::kOwnPaint}) {
    const auto a = Present(three, driver), b = Present(two, driver);
    std::printf("  driver waits for %-14s depth 3 loses %5zu, depth 2 loses %5zu, %s\n", names[int(driver)], Lost(a), Lost(b),
                a == b ? "identical images and times" : "different");
  }
}
}  // namespace

int main(int count, char** arguments) {
  if (count > 1 && std::strncmp(arguments[1], "--depth=", 8)) {
    Replay(arguments[1], count > 2 ? std::atof(arguments[2]) : 10);
    return 0;
  }
  Synthetic(count > 1 ? uint32_t(std::atoi(arguments[1] + 8)) : 2);  // --depth=3 is the SDK rule: it must fail
  std::puts("ok");
}
