// The hint that ends a guest thread's sleep, alone and under contention. Built
// plain and with the thread, address and undefined behaviour sanitizers.
// Project work: djultra64.
#include <rex/graphics/fnr3_fence_wait.h>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <thread>
#include <vector>
#include <pthread.h>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); std::_Exit(1); } } while (false)
using fnr3::fence_wait::Hint;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

namespace {
uint32_t Swap(uint32_t value) { return __builtin_bswap32(value); }
void Store(uint32_t& word, uint32_t value) { __atomic_store_n(&word, Swap(value), __ATOMIC_RELEASE); }
uint32_t Load(const uint32_t& word) { return Swap(__atomic_load_n(&word, __ATOMIC_ACQUIRE)); }
int64_t Now() { return Clock::now().time_since_epoch().count(); }

void Slots() {
  auto hint = std::make_unique<Hint>();
  CHECK(!hint->Connected()); hint->Connect(); CHECK(hint->Connected());
  std::vector<Hint::Slot*> slots;
  for (uint32_t n = 0; n < Hint::kSlots; ++n) {
    slots.push_back(hint->Claim());
    CHECK(slots.back());
    for (uint32_t m = 0; m < n; ++m) CHECK(slots[m] != slots[n]);
  }
  CHECK(!hint->Claim());
  hint->Release(slots[3]);
  CHECK(hint->Claim() == slots[3] && !hint->Claim());
}

// Which writes end a sleep. The comparison wraps like the title's.
void Predicate() {
  Hint hint; auto* slot = hint.Claim(); uint32_t word;
  const auto wakes = [&](uint32_t from, uint32_t to, uint32_t value, bool any_change) {
    Store(word, from);
    const uint32_t generation = hint.Arm(slot, &word, value, any_change);
    Store(word, to); hint.Written();
    return slot->generation != generation;
  };
  CHECK(!wakes(10, 12, 20, false) && !wakes(10, 18, 20, false));  // fences before the awaited one
  CHECK(wakes(10, 20, 20, false) && wakes(10, 24, 20, false));
  CHECK(!wakes(0xFFFFFFFA, 0xFFFFFFFE, 2, false) && wakes(0xFFFFFFFA, 2, 2, false) && wakes(0xFFFFFFFA, 6, 2, false));
  CHECK(!wakes(7, 7, 7, true) && wakes(7, 8, 7, true) && wakes(7, 1, 7, true));
  hint.Release(slot);
  const uint32_t generation = slot->generation;
  Store(word, 99); hint.Written();
  CHECK(slot->generation == generation);  // nobody waits any more
}

void Limit() {
  Hint hint; auto* slot = hint.Claim(); uint32_t word = 0;
  const uint32_t generation = hint.Arm(slot, &word, 1, false);
  auto start = Clock::now();
  CHECK(!Hint::Sleep(slot, generation));
  CHECK(Clock::now() - start >= 900us);
  Store(word, 1); hint.Written();  // between the comparison and the sleep
  start = Clock::now();
  CHECK(Hint::Sleep(slot, generation));
  CHECK(Clock::now() - start < 900us);
}

// One writer, several waiters, writes as close as possible to Arm and Sleep. A
// sleep that reaches its limit although the hint was complete is a lost hint.
void Stress(unsigned waiters, uint32_t rounds, bool any_change) {
  Hint hint;
  struct alignas(64) Lane { uint32_t word = 0; std::atomic<uint32_t> asked{0}; std::atomic<int64_t> complete{0}; };
  std::vector<Lane> lanes(waiters);
  std::atomic<uint32_t> lost{0}, limits{0}, sleeps{0};
  std::vector<std::thread> threads;
  for (unsigned id = 0; id < waiters; ++id)
    threads.emplace_back([&, id] {
      Lane& lane = lanes[id];
      for (uint32_t round = 1; round <= rounds; ++round) {
        Hint::Slot* slot = nullptr;
        while (!(slot = hint.Claim())) std::this_thread::yield();
        lane.asked.store(round, std::memory_order_release);
        const auto reached = [&] { return any_change ? Load(lane.word) != 2 * round - 2 : int32_t(Load(lane.word) - 2 * round) >= 0; };
        while (true) {
          const uint32_t generation = hint.Arm(slot, &lane.word, any_change ? 2 * round - 2 : 2 * round, any_change);
          if (reached()) break;
          const int64_t start = Now();
          ++sleeps;
          if (!Hint::Sleep(slot, generation)) {
            ++limits;
            // Not a late wake for the slot's previous owner, which also ends a sleep.
            const int64_t end = Now(), complete = lane.complete.load(std::memory_order_acquire);
            if (end - start >= 900000 && complete && complete < start + 300000) ++lost;
          }
        }
        hint.Release(slot);
        while (!lane.complete.load(std::memory_order_acquire)) std::this_thread::yield();
        lane.complete.store(0, std::memory_order_relaxed);
      }
    });
  std::thread writer([&] {
    std::vector<uint32_t> done(waiters); uint32_t random = 7, left = waiters;
    while (left)
      for (unsigned id = 0; id < waiters; ++id) {
        const uint32_t asked = lanes[id].asked.load(std::memory_order_acquire);
        if (asked == done[id]) continue;
        random = random * 1664525u + 1013904223u;
        for (uint32_t spin = random >> 23; spin; --spin) std::atomic_signal_fence(std::memory_order_seq_cst);
        if (!any_change) { Store(lanes[id].word, 2 * asked - 1); hint.Written(); }  // an intermediate fence
        Store(lanes[id].word, 2 * asked); hint.Written();
        done[id] = asked; left -= asked == rounds;
        lanes[id].complete.store(Now(), std::memory_order_release);
      }
  });
  for (auto& thread : threads) thread.join();
  writer.join();
  std::fprintf(stderr, "%u waiters, %s: %u rounds, %u sleeps, %u without a hint, %u lost\n", waiters,
              any_change ? "any change" : "fence", rounds * waiters, sleeps.load(), limits.load(), lost.load());
  CHECK(!lost);
}

// The runtime stops guest threads with a signal wherever they are. The command
// processor must not depend on them.
std::atomic<bool> stopped{false}, resume{false};
void Stop(int) { stopped = true; while (!resume) {} }
void Suspended() {
  std::signal(SIGUSR1, Stop);
  Hint hint; uint32_t word = 0; std::atomic<bool> ready{false};
  std::thread guest([&] {
    auto* slot = hint.Claim();
    while (true) {
      const uint32_t generation = hint.Arm(slot, &word, 2, false);
      ready = true;
      if (Load(word) == 2) break;
      Hint::Sleep(slot, generation);
    }
    hint.Release(slot);
  });
  while (!ready) std::this_thread::yield();
  pthread_kill(guest.native_handle(), SIGUSR1);
  while (!stopped) std::this_thread::yield();
  for (int n = 0; n < 1000; ++n) hint.Written();
  Store(word, 2); hint.Written();  // returns with its reader stopped
  resume = true;
  guest.join();
}
}  // namespace

int main(int argc, char** argv) {
  const uint32_t rounds = argc > 1 ? std::strtoul(argv[1], nullptr, 10) : 200000;
  Slots(); Predicate(); Limit(); Suspended();
  Stress(1, rounds, false); Stress(1, rounds, true);
  Stress(3, rounds / 4, false); Stress(12, rounds / 40, false);
  std::puts("PASS");
}
