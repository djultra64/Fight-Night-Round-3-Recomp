// Runs the SDK's real WAIT_REG_MEM packet against early, spurious and lost
// hints and against shutdown. Work by djultra64.
#include <algorithm>
#include <chrono>
#include <functional>
#include <thread>

#include "fnr3_linux_wait.h"
#include "xenos_command_processor_probe.h"

using namespace probe;
using namespace std::chrono;
using Steady = steady_clock;

struct Waiter : VulkanCommandProcessor {
  using VulkanCommandProcessor::VulkanCommandProcessor;
  std::function<void()> prepare;
  unsigned waits = 0, returns = 0;
  // Called after the failed comparison and before the wait.
  void PrepareForWait() override {
    VulkanCommandProcessor::PrepareForWait();
    ++waits;
    if (prepare) prepare();
  }
  void ReturnFromWait() override {
    ++returns;
    VulkanCommandProcessor::ReturnFromWait();
  }
};

static Waiter* cp;
static uint32_t* guest;  // Big-endian guest word.
static uint32_t address;
static bool in_memory;

static void Store(uint32_t value) {
  if (in_memory) {
    __atomic_store_n(guest, __builtin_bswap32(value), __ATOMIC_RELEASE);
  } else {
    __atomic_store_n(&cp->register_file_->values[XE_GPU_REG_SCRATCH_REG1], value, __ATOMIC_RELEASE);
  }
}
static void Hint() { fnr3::linux_pacing::Hint().Notify(); }

struct Result {
  bool ok;
  unsigned waits;
  Steady::duration spent;
};
// Waits until (word & 0xFF) equals zero, like the game's scratch wait.
static Result Wait(std::function<void()> prepare, uint32_t interval = 0x100) {
  // Endian mode 2 swaps the four bytes, as the address of the game's packet does.
  Packet packet({in_memory ? 0x13u : 0x03u, in_memory ? address | 2 : uint32_t(XE_GPU_REG_SCRATCH_REG1),
                 0, 0xFF, interval});
  auto reader = packet.Reader();
  cp->waits = cp->returns = 0;
  cp->prepare = std::move(prepare);
  const auto start = Steady::now();
  const bool ok = cp->ExecutePacketType3_WAIT_REG_MEM(&reader, 0, 5);
  const auto spent = Steady::now() - start;
  CHECK(cp->waits == cp->returns && !reader.read_count());
  return {ok, cp->waits, spent};
}

static void Contract() {
  // Masked bits outside the predicate do not matter, and no wait is made.
  Store(0x100);
  Result r = Wait(nullptr);
  CHECK(r.ok && r.waits == 0);

  // Early: the write and its hint land between the comparison and the wait.
  auto best = Steady::duration::max();
  for (int i = 0; i < 64; ++i) {
    Store(1);
    r = Wait([] {
      Store(0);
      Hint();
    });
    CHECK(r.ok && r.waits == 1);
    best = std::min(best, r.spent);
  }
  CHECK(best < microseconds(900));

  // From another thread while the packet is already blocked.
  best = Steady::duration::max();
  for (int i = 0; i < 200; ++i) {
    Store(1);
    std::thread vblank;
    r = Wait([&] {
      if (vblank.joinable()) return;
      vblank = std::thread([] {
        std::this_thread::sleep_for(microseconds(100));
        Store(0);
        Hint();
      });
    });
    vblank.join();
    CHECK(r.ok && r.waits >= 1);
    best = std::min(best, r.spent);
  }
  CHECK(best < microseconds(900));

  // Spurious: hints alone never satisfy the guest predicate.
  Store(1);
  r = Wait([] {
    if (cp->waits == 300) Store(0);
    Hint();
  });
  CHECK(r.ok && r.waits == 300);

  // Lost: without any hint the original poll finds the value.
  for (int i = 0; i < 10; ++i) {
    Store(1);
    r = Wait([] { Store(0); });
    CHECK(r.ok && r.waits == 1 && r.spent >= milliseconds(1) && r.spent < seconds(2));
  }

  // Longer packet intervals keep their own sleep, with or without a hint.
  Store(1);
  r = Wait([] { Hint(); if (cp->waits == 3) Store(0); }, 0x200);
  CHECK(r.ok && r.waits == 3 && r.spent >= milliseconds(6));

  // Close before the wait, then while blocked. The value never arrives.
  Store(1);
  r = Wait([] {
    if (cp->waits == 3) cp->worker_running_ = false;
  });
  CHECK(!r.ok && r.waits == 3);
  for (int i = 0; i < 20; ++i) {
    cp->worker_running_ = true;
    std::thread closer;
    Steady::time_point closed;
    r = Wait([&] {
      if (closer.joinable()) return;
      closer = std::thread([&] {
        std::this_thread::sleep_for(microseconds(1500));
        closed = Steady::now();
        cp->worker_running_ = false;
      });
    });
    const auto finish = Steady::now();
    closer.join();
    CHECK(!r.ok && finish - closed < seconds(2));
  }
  cp->worker_running_ = true;
}

int main() {
  static rex::memory::Memory memory;
  CHECK(memory.Initialize());
  cp = Create<Waiter>(&memory);
  address = memory.GetPhysicalAddress(
      memory.SystemHeapAlloc(64, 0x20, rex::memory::kSystemHeapPhysical));
  CHECK(address && address != ~0u);
  guest = memory.TranslatePhysical<uint32_t*>(address);
  for (bool memory_poll : {false, true}) {
    in_memory = memory_poll;
    Contract();
    std::cout << "PASS " << (in_memory ? "memory" : "register") << " wait\n" << std::flush;
  }
  std::_Exit(0);
}
