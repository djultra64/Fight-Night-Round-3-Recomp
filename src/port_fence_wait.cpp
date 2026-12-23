// Sleeps through the title's long waits for the command processor. Linux only.
// Project work: djultra64.
//
// The title waits in three loops for a word that the command processor writes:
// a fence (sub_8237A7B0) and free room in the ring (sub_82379FA8) or in the
// command segment (sub_82379B00). Each failed comparison calls the same hang
// watchdog, sub_82383350. The pause goes there, so the title's comparisons, its
// watchdog and everything it writes stay as they are.
#include "port_fence_wait.h"
#include <rex/cvar.h>
#include <rex/graphics/fnr3_fence_wait.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>
#include <atomic>
#include <cerrno>
#include <chrono>
REXCVAR_DEFINE_BOOL(fnr3_fence_wait, true, "FNR3",
    "Sleep through long waits for the graphics commands instead of spinning (Linux)")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
namespace {
using fnr3::fence_wait::Hint;
using Clock = std::chrono::steady_clock;
// A shorter wait never sleeps: waking up can cost as much as what is left of it.
constexpr auto kSpin = std::chrono::microseconds(100);
// Direct3D device: pointer to the words written by the command processor.
constexpr uint32_t kWrittenWords = 10384;

Hint hint;
struct { std::atomic<uint64_t> waits, sleeps, unhinted, nanoseconds; } totals;

bool Enabled() {
  static const bool enabled = REXCVAR_GET(fnr3_fence_wait);
  return enabled;
}
void Announce() {
  static std::atomic<bool> announced{false};
  if (!announced.exchange(true, std::memory_order_relaxed))
    REXLOG_INFO("FNR3 fence wait active, {} us of spinning, then asleep until the command processor writes", kSpin.count());
}

class Wait final {
 public:
  // One of the title's loops on this thread. fence: guest address of the
  // awaited fence, or 0 when any change of the word deserves a comparison.
  Wait(uint8_t* base, uint32_t device, uint32_t word, uint32_t fence)
      : base_(base), device_(device), offset_(word), fence_(fence), outer_(current_) { current_ = this; }
  Wait(const Wait&) = delete;
  Wait& operator=(const Wait&) = delete;
  ~Wait() {
    current_ = outer_;
    if (!slot_) return;
    hint.Release(slot_);
    totals.waits.fetch_add(1, std::memory_order_relaxed);
    totals.sleeps.fetch_add(sleeps_, std::memory_order_relaxed);
    totals.unhinted.fetch_add(unhinted_, std::memory_order_relaxed);
    totals.nanoseconds.fetch_add(uint64_t(asleep_.count()), std::memory_order_relaxed);
  }
  static Wait* Current() { return current_; }

  // Between two comparisons. Returns early rather than late: the title compares again.
  void Pause() {
    const int saved_errno = errno;
    const auto now = Clock::now();
    if (slot_) {
      ++sleeps_;
      unhinted_ += !Hint::Sleep(slot_, generation_);
      asleep_ += Clock::now() - now;
    } else {
      if (spin_until_ == Clock::time_point{}) spin_until_ = now + kSpin;
      if (now >= spin_until_ && hint.Connected()) slot_ = hint.Claim();
    }
    if (slot_) {
      Announce();
      const auto* word = reinterpret_cast<const uint32_t*>(base_ + Load(device_ + kWrittenWords) + offset_);
      generation_ = hint.Arm(slot_, word, fence_ ? Load(fence_) : __builtin_bswap32(__atomic_load_n(word, __ATOMIC_RELAXED)), !fence_);
    } else {
#if defined(__x86_64__)
      __builtin_ia32_pause();
#endif
    }
    errno = saved_errno;
  }

 private:
  uint32_t Load(uint32_t address) const {
    return __builtin_bswap32(__atomic_load_n(reinterpret_cast<const uint32_t*>(base_ + address), __ATOMIC_RELAXED));
  }
  static inline thread_local Wait* current_ = nullptr;
  uint8_t* base_;
  uint32_t device_, offset_, fence_;
  Wait* outer_;
  Clock::time_point spin_until_{};
  Hint::Slot* slot_ = nullptr;
  uint32_t generation_ = 0;
  uint64_t sleeps_ = 0, unhinted_ = 0;
  std::chrono::nanoseconds asleep_{};
};
}  // namespace

extern "C" Hint* Fnr3GetFenceHint() { return Enabled() ? &hint : nullptr; }

extern "C" void __imp__sub_82383350(PPCContext&, uint8_t*);
extern "C" void __imp__sub_8237A7B0(PPCContext&, uint8_t*);
extern "C" void __imp__sub_82379FA8(PPCContext&, uint8_t*);
extern "C" void __imp__sub_82379B00(PPCContext&, uint8_t*);
// r3: device, r4: address of the awaited fence.
extern "C" void sub_8237A7B0(PPCContext& ctx, uint8_t* base) {
  if (!Enabled()) return __imp__sub_8237A7B0(ctx, base);
  Wait wait(base, ctx.r3.u32, 0, ctx.r4.u32);
  __imp__sub_8237A7B0(ctx, base);
}
extern "C" void sub_82379FA8(PPCContext& ctx, uint8_t* base) {
  if (!Enabled()) return __imp__sub_82379FA8(ctx, base);
  Wait wait(base, ctx.r3.u32, 60, 0);
  __imp__sub_82379FA8(ctx, base);
}
extern "C" void sub_82379B00(PPCContext& ctx, uint8_t* base) {
  if (!Enabled()) return __imp__sub_82379B00(ctx, base);
  Wait wait(base, ctx.r3.u32, 4, 0);
  __imp__sub_82379B00(ctx, base);
}
extern "C" void sub_82383350(PPCContext& ctx, uint8_t* base) {
  if (auto* wait = Wait::Current()) wait->Pause();
  __imp__sub_82383350(ctx, base);
}

void fnr3::port::LogFenceWaits() {
  if (!Enabled()) return;
  REXLOG_INFO("FNR3 fence wait: {} waits slept {} times and {} ms, {} sleeps ended without a hint",
              totals.waits.load(), totals.sleeps.load(), totals.nanoseconds.load() / 1000000, totals.unhinted.load());
}
