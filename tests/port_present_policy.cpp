// FNR3 presentation budget tests. Work by djultra64.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <initializer_list>
#include <random>
#include <vector>
#include <rex/ui/fnr3_present_policy.h>
using fnr3::presentation::Limiter;
namespace {
constexpr uint64_t kMs = 1'000'000, kSecond = 1'000 * kMs;
// The measured guest blank is slightly slower than 60 Hz, so a limiter that
// falls behind the guest grid recovers only about 7 us per frame.
constexpr uint64_t kBlank = 16'674'000;

// Released 1.0.9 policy, kept as the reference for unchanged behavior.
class Limiter109 {
 public:
  uint64_t Next(uint64_t now, uint32_t hz) noexcept {
    if (hz != 30 && hz != 60) { next_ = 0; return now; }
    const uint64_t period = kSecond / hz;
    if (!next_ || hz != hz_ || (now > next_ && now - next_ >= period)) { hz_ = hz; next_ = now; }
    const uint64_t due = next_;
    next_ += period;
    return due > now && due - now > kMs ? due : now;
  }
 private:
  uint64_t next_ = 0;
  uint32_t hz_ = 0;
};

// WindowSDL::HandlePaintEvent over the times at which guest images are ready:
// one pending request, a sleep until the deadline, then the newest image.
struct Shown { uint64_t image = 0, delay = 0; size_t dropped = 0; };
template <typename Policy>
std::vector<Shown> Paint(Policy& policy, const std::vector<uint64_t>& ready, uint32_t hz = 60) {
  std::vector<Shown> shown;
  uint64_t idle = 0;
  for (size_t i = 0; i < ready.size();) {
    const uint64_t now = std::max(ready[i], idle), due = policy.Next(now, hz);
    assert(due >= now);
    size_t last = i;
    while (last + 1 < ready.size() && ready[last + 1] <= due) ++last;
    shown.push_back({ready[last], due - now, last - i});
    idle = due + 300'000;
    i = last + 1;
  }
  return shown;
}
uint64_t WorstDelay(const std::vector<Shown>& shown) {
  uint64_t worst = 0;
  for (const auto& s : shown) { worst = std::max(worst, s.delay); assert(!s.dropped); }
  return worst;
}

// A frame released `late` ns after its blank, then frames back on the grid.
// `lead` punctual frames first place the limiter anywhere in its drift cycle.
std::vector<uint64_t> LateFrame(unsigned lead, uint64_t late, uint64_t blank = kBlank) {
  std::vector<uint64_t> ready;
  uint64_t grid = kSecond;
  for (unsigned i = 0; i < lead; ++i, grid += blank) ready.push_back(grid);
  // The callback releases at most one frame per blank after a late one.
  ready.push_back(grid + late);
  for (grid += late / blank * blank + blank; ready.size() < lead + 3000; grid += blank) ready.push_back(grid);
  return ready;
}

void LateFrames() {
  for (uint64_t late : {500'000ull, 2'000'000ull, 5'000'000ull, 15'000'000ull,  // within a blank
                        20'000'000ull, 40'000'000ull, 180'000'000ull, 1'200'000'000ull})  // stalls
    for (unsigned lead = 1; lead < 2600; lead += 37) {
      Limiter p;
      assert(WorstDelay(Paint(p, LateFrame(lead, late))) <= kMs);
    }
  // The defect this replaces: 1.0.9 delays hundreds of punctual frames.
  Limiter109 old;
  const auto before = Paint(old, LateFrame(2100, 5'000'000));
  assert(std::count_if(before.begin(), before.end(), [](const Shown& s) { return s.delay > kMs; }) > 400);
  // Repeated late frames, including two in a row, at any phase. The very
  // first paint has no credit; the title has painted long before gameplay.
  std::mt19937_64 random(60);
  for (unsigned round = 0; round < 40; ++round) {
    std::vector<uint64_t> ready;
    uint64_t grid = kSecond, previous = 0;
    for (unsigned i = 0; i < 5000; ++i) {
      // At most one release per blank, and never before the previous one.
      uint64_t at = grid + (!i || random() % 8 ? random() % 200'000 : random() % (15 * kMs));
      at = std::max(at, previous + 1);
      ready.push_back(previous = at);
      grid += kBlank;
    }
    Limiter p;
    assert(WorstDelay(Paint(p, ready)) <= kMs);
  }
  // 30 FPS keeps its own cadence through the same delays.
  for (uint64_t late : {500'000ull, 2'000'000ull, 5'000'000ull, 15'000'000ull, 30'000'000ull}) {
    Limiter p;
    assert(WorstDelay(Paint(p, LateFrame(900, late, 2 * kBlank), 30)) <= kMs);
  }
}

void SameAs109WithoutLateFrames() {
  std::mt19937_64 random(109);
  for (uint32_t hz : {30u, 60u})
    for (uint64_t jitter : {0ull, 100'000ull, 700'000ull}) {
      Limiter p;
      Limiter109 old;
      const uint64_t blank = hz == 60 ? kBlank : 2 * kBlank;
      for (unsigned i = 0; i < 40'000; ++i) {  // over 11 minutes: 17 drift cycles
        const uint64_t now = kSecond + i * blank + (jitter ? random() % jitter : 0);
        const uint64_t due = p.Next(now, hz);
        assert(due == now && old.Next(now, hz) == now);
      }
    }
}

// For any requests at all, never later than 1.0.9 and never above its bound:
// a window of n periods holds at most n + 2 paints, one of them saved credit.
void NeverWorseThan109() {
  std::mt19937_64 random(12);
  for (unsigned round = 0; round < 400; ++round) {
    const uint32_t hz = round % 2 ? 30 : 60;
    const uint64_t period = kSecond / hz;
    Limiter p;
    Limiter109 old;
    std::vector<uint64_t> paints, paints109;
    uint64_t now = kSecond;
    for (unsigned i = 0; i < 4000; ++i) {
      switch (random() % 6) {
        case 0: now += random() % 50'000; break;           // repaint storm
        case 1: now += random() % (4 * period); break;     // stall
        case 2: now += random() % 50 ? 0 : 3 * kSecond; break;
        default: now += period - kMs + random() % (2 * kMs);
      }
      const uint64_t due = p.Next(now, hz), due109 = old.Next(now, hz);
      assert(now <= due && due <= due109);
      paints.push_back(due);
      paints109.push_back(due109);
    }
    for (auto* series : {&paints, &paints109}) {
      std::sort(series->begin(), series->end());
      for (size_t n : {2u, 3u, 10u, 60u, 600u})
        for (size_t i = n; i < series->size(); ++i)
          assert((*series)[i] - (*series)[i - n] + kMs >= (n - 1) * period);
    }
  }
}

// A dialog that repaints without rest: after any idle time it keeps the
// selected rate, plus a single paint of saved credit. 1.0.9 spent that credit
// too, except right after a pause.
void RepaintLimit() {
  Limiter pause;
  const uint64_t late = 999 * kSecond, period = kSecond / 60;
  assert(pause.Next(kSecond, 60) == kSecond);
  assert(pause.Next(late, 60) == late && pause.Next(late + 1, 60) == late + 1);
  assert(pause.Next(late + 2, 60) == late + period && pause.Next(late + period + 1, 60) == late + 2 * period);
  for (uint32_t hz : {30u, 60u})
    for (uint64_t idle : {0ull, 5'000'000ull, 17'000'000ull, 40'000'000ull, 999'000'000'000ull}) {
      Limiter p;
      uint64_t now = p.Next(kSecond, hz) + idle;
      const uint64_t start = now;
      unsigned paints = 0;
      for (uint64_t due; (due = p.Next(now, hz)) < start + 10 * kSecond; now = due + 100'000) ++paints;
      assert(paints <= 10 * hz + 2);
      assert(paints >= 10 * hz - 1);
    }
}
}  // namespace
int main() {
  LateFrames();
  SameAs109WithoutLateFrames();
  NeverWorseThan109();
  RepaintLimit();
  const uint64_t sec = 1'000'000'000;
  for (uint32_t hz : {30u,60u}) {
    Limiter p;
    // New images or an interactive UI arriving at 120, 144, 165, 240, or unlimited.
    // Each loop starts no earlier than the previous paint was permitted.
    for (auto source : {120,144,165,240,6000}) {
      p = {};
      uint64_t t=sec;
      for (int i=0;i<6000;++i) {
        auto due=p.Next(t,hz);
        assert(due>=t && due-t<=sec/hz+1);
        uint64_t expected=sec+uint64_t(i)*sec/hz;
        assert(due+10'000>expected && due<=expected+10'000);
        t=due+sec/source;
      }
    }
    // Normal game jitter must not drift or add a whole frame of latency.
    p={};
    for (int i=0;i<20000;++i) {
      auto t=sec+uint64_t(i)*sec/hz+(i%2==0?0u:380'000u);
      auto due=p.Next(t,hz);
      assert(due==t);
    }
    // Avoid a timer wakeup for a game frame that is just under a millisecond
    // early. The next deadline stays on the same grid, even under a burst.
    p={};
    assert(p.Next(sec,hz)==sec);
    auto early=sec+sec/hz-720'000;
    assert(p.Next(early,hz)==early);
    assert(p.Next(early+1,hz)==sec+2*(sec/hz));
    assert(p.Next(early+2,0)==early+2);
    assert(p.Next(sec*2,hz)==sec*2);
    assert(p.Next(sec*2+1,hz==30 ? 60 : 30)==sec*2+1);
    // After a pause the next image must show immediately. No catch-up paints.
    uint64_t late=sec*999;
    assert(p.Next(late,hz)==late);
    auto next=p.Next(late+100,hz);
    assert(next>=late+sec/hz-1 && next<=late+sec/hz+1);
    // Never manufacture frames in a lower-rate scene.
    p={};
    for (int i=0;i<500;++i) {
      auto t=sec+uint64_t(i)*sec/20;
      assert(p.Next(t,hz)==t);
    }
  }
}
