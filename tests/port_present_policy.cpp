// FNR3 presentation budget tests. Work by djultra64.
#include <cassert>
#include <cstdint>
#include <initializer_list>
#include <rex/ui/fnr3_present_policy.h>
using fnr3::presentation::Limiter;
int main() {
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
