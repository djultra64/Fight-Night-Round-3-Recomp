// The SDK's real fault handler and physical heaps, with the write watch lookup
// and with the original protection query. Project work: djultra64. Compile with
// -fno-access-control. Usage: contract [check | bench]
#include <rex/exception_handler.h>
#include <rex/system/mmio_handler.h>
#include <rex/system/xmemory.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <barrier>
#include <chrono>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>
#include <dlfcn.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#define CHECK(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #__VA_ARGS__); std::_Exit(1); } } while (false)
#define UNCHECKED __attribute__((no_sanitize("thread", "address"), noinline))

// Changed inside signal handlers, which the compiler cannot see: external, and
// each access that may fault is a barrier.
struct Call { uint32_t start, length; bool exact; bool operator==(const Call&) const = default; };
std::vector<Call> calls;
uint32_t mmio_value; int mmio_reads, mmio_writes;
#define BARRIER() asm volatile("" ::: "memory")

// Every way to open a file by name, to count the reads of the process maps.
namespace {
std::atomic<uint64_t> maps_opens{0};
void Opened(const char* path) { if (path && !std::strcmp(path, "/proc/self/maps")) ++maps_opens; }
template <class T> T Next(const char* name) { return reinterpret_cast<T>(dlsym(RTLD_NEXT, name)); }
const auto next_fopen = Next<FILE* (*)(const char*, const char*)>("fopen");
const auto next_fopen64 = Next<FILE* (*)(const char*, const char*)>("fopen64");
}  // namespace
extern "C" FILE* fopen(const char* path, const char* mode) { Opened(path); return next_fopen(path, mode); }
extern "C" FILE* fopen64(const char* path, const char* mode) { Opened(path); return next_fopen64(path, mode); }
#if __has_feature(address_sanitizer)
// The sanitizer's shadow is where guest memory usually goes. Make the SDK's
// first choices fail, and it takes the next one, as it does in general.
extern "C" void* mmap64(void* address, size_t length, int protection, int flags, int file, off64_t offset) {
  if (flags & MAP_FIXED && reinterpret_cast<uintptr_t>(address) - 1 < 0x100000000000) { errno = EINVAL; return MAP_FAILED; }
  return reinterpret_cast<void*>(syscall(SYS_mmap, address, length, protection, flags, file, offset));
}
#endif
#define OPEN(name, directory, declared_directory)                                               \
  extern "C" int name(declared_directory const char* path, int flags, ...) {                    \
    va_list arguments; va_start(arguments, flags); const int mode = va_arg(arguments, int); va_end(arguments); \
    Opened(path); return int(syscall(SYS_openat, directory, path, flags, mode));                \
  }
#define COMMA ,
OPEN(open, AT_FDCWD, ) OPEN(open64, AT_FDCWD, ) OPEN(openat, directory, int directory COMMA) OPEN(openat64, directory, int directory COMMA)

namespace {
using rex::memory::Memory;
using Access = rex::memory::PageAccess;
using Operation = rex::arch::Exception::AccessViolationOperation;
using Clock = std::chrono::steady_clock;
constexpr uint32_t kPage = 4096, kPages = 64;
constexpr uint32_t kReserveCommit = rex::memory::kMemoryAllocationReserve | rex::memory::kMemoryAllocationCommit;
constexpr uint32_t kReadWrite = rex::memory::kMemoryProtectRead | rex::memory::kMemoryProtectWrite;

Memory* memory;
rex::runtime::MMIOHandler* handler;
rex::runtime::MMIOHandler::WriteWatchQuery query;
void Route(bool with_watch) { handler->write_watch_query_ = with_watch ? query : nullptr; }

// Protection of each host page as the kernel has it.
std::vector<int> Protection(const uint8_t* start, uint32_t pages) {
  static std::vector<char> text(8 << 20);
  const int file = int(syscall(SYS_openat, AT_FDCWD, "/proc/self/maps", O_RDONLY));
  size_t size = 0;
  for (ssize_t n; (n = read(file, text.data() + size, text.size() - size - 1)) > 0;) size += size_t(n);
  close(file); text[size] = 0;
  std::vector<int> result(pages, -1);
  for (const char* line = text.data(); *line; line = std::strchr(line, '\n') + 1) {
    unsigned long first, last; char r, w;
    CHECK(std::sscanf(line, "%lx-%lx %c%c", &first, &last, &r, &w) == 4);
    for (uint32_t n = 0; n < pages; ++n) {
      const auto page = reinterpret_cast<uintptr_t>(start) + size_t(n) * kPage;
      if (page >= first && page < last) result[n] = (r == 'r') | (w == 'w') << 1;
    }
  }
  return result;
}

// The same physical memory is seen through one of three guest heaps.
struct Region {
  uint32_t guest, physical;
  rex::memory::PhysicalHeap* heap;
  explicit Region(uint32_t heap_address) : heap(static_cast<rex::memory::PhysicalHeap*>(memory->LookupHeap(heap_address))) {
    CHECK(heap->Alloc(std::max(kPages * kPage, heap->page_size()), heap->page_size(), kReserveCommit, kReadWrite, false, &guest));
    physical = memory->GetPhysicalAddress(guest);
  }
  uint8_t* Host(uint32_t offset = 0) const { return memory->TranslateVirtual(guest + offset); }
  uint8_t* Physical(uint32_t offset = 0) const { return memory->TranslatePhysical(physical + offset); }
  uint64_t Watched() const {
    uint64_t bits = 0;
    const auto lock = rex::thread::global_critical_region::AcquireDirect();
    for (uint32_t n = 0; n < kPages; ++n) bits |= uint64_t(heap->IsWriteWatched(guest + n * kPage)) << n;
    return bits;
  }
  void Watch(uint32_t page, uint32_t count = 1) const {
    memory->EnablePhysicalMemoryAccessCallbacks(physical + page * kPage, count * kPage, true, false);
  }
  void Trigger(uint32_t page, uint32_t count = 1) const {
    memory->TriggerPhysicalMemoryCallbacks(rex::thread::global_critical_region::AcquireDirect(), guest + page * kPage, count * kPage, true, true);
  }
};
UNCHECKED void Store(uint8_t* address, uint8_t value) { *const_cast<volatile uint8_t*>(address) = value; BARRIER(); }
UNCHECKED uint8_t Load(const uint8_t* address) { return *const_cast<const volatile uint8_t*>(address); }

std::pair<uint32_t, uint32_t> Invalidated(void*, uint32_t start, uint32_t length, bool exact) {
  calls.push_back({start, length, exact});
  return {start & ~0x3FFFu, 0x4000};  // gives up a little more than the page, like the GPU's memory
}

bool Handle(const void* address, Operation operation) {
  rex::arch::HostThreadContext context{};
  rex::arch::Exception exception;
  exception.InitializeAccessViolation(&context, reinterpret_cast<uintptr_t>(address), operation);
  return handler->ExceptionCallback(&exception);
}

struct Faults { uint64_t watched, queried, opens; };
Faults Count() { const auto counts = memory->GetFaultCounts(); return {counts.watched, counts.queried, maps_opens}; }
Faults Since(const Faults& before) { const auto now = Count(); return {now.watched - before.watched, now.queried - before.queried, now.opens - before.opens}; }

// A long random mix of what the title and the GPU do to watched memory.
struct Step { std::vector<Call> calls; uint64_t watched; std::vector<int> protection; uint8_t loaded; bool operator==(const Step&) const = default; };
std::vector<Step> Sequence(const Region& region, bool with_watch, uint32_t steps, Faults& faults, uint64_t& stores) {
  Route(with_watch);
  region.Trigger(0, kPages);
  for (uint32_t at = 0; at < kPages * kPage; at += 64) Store(region.Physical(at), 0);
  std::vector<Step> result; uint32_t random = 11; stores = 0;
  const auto next = [&](uint32_t limit) { random = random * 1664525u + 1013904223u; return (random >> 8) % limit; };
  const auto before = Count();
  for (uint32_t n = 0; n < steps; ++n) {
    calls.clear();
    Step step{};
    const uint32_t page = next(kPages), offset = page * kPage + next(kPage);
    switch (next(8)) {
      case 0: case 1: region.Watch(page, 1 + next(std::min(8u, kPages - page))); break;
      case 2: case 3: case 4: stores += region.Watched() >> page & 1; Store(region.Host(offset), uint8_t(n)); break;
      case 5: step.loaded = Load(region.Host(offset)); break;
      case 6: Store(region.Physical(offset), uint8_t(n)); step.loaded = Load(region.Host(offset)); break;
      case 7:  // the title marks a page read only, and later writable
        if (region.heap->page_size() == kPage) {
          CHECK(region.heap->Protect(region.guest + page * kPage, kPage, rex::memory::kMemoryProtectRead, nullptr));
          CHECK(region.heap->Protect(region.guest + page * kPage, kPage, kReadWrite, nullptr));
        } else {
          region.Trigger(page);
        }
        break;
    }
    step.calls = calls; step.watched = region.Watched(); step.protection = Protection(region.Host(), kPages);
    for (uint32_t p = 0; p < kPages; ++p) CHECK(step.protection[p] == (step.watched >> p & 1 ? 1 : 3));
    result.push_back(std::move(step));
  }
  faults = Since(before);
  return result;
}
void SameAsOriginal(const Region& region, const char* name, uint32_t steps) {
  Faults fast, original; uint64_t stores[2];
  const auto with_watch = Sequence(region, true, steps, fast, stores[0]);
  const auto without = Sequence(region, false, steps, original, stores[1]);
  std::printf("%s: %u steps alike; %lu faults: %lu from the watch with %lu reads of the maps, before %lu queries with %lu\n",
              name, steps, stores[0], fast.watched, fast.opens, original.queried, original.opens);
  CHECK(with_watch == without && stores[0] == stores[1] && stores[0] > steps / 20);
  CHECK(std::ranges::count_if(with_watch, [](const Step& step) { return !step.calls.empty(); }) >= long(stores[0]));
  CHECK(fast.watched == stores[0] && !fast.queried && !fast.opens);
  CHECK(!original.watched && original.queried == stores[1] && original.opens >= stores[1]);
}

uint32_t ReadRegister(void*, void*, uint32_t address) { ++mmio_reads; return address; }
void WriteRegister(void*, void*, uint32_t, uint32_t value) { ++mmio_writes; mmio_value = value; }

// Everything that is not a write to a watched page goes the original way.
void OtherFaults(const Region& region) {
  const auto both = [](auto body) { for (bool with_watch : {true, false}) { Route(with_watch); body(with_watch); } };
  region.Trigger(0, kPages);
  // Registers of the GPU: decoded and served before any of this.
  CHECK(memory->AddVirtualMappedRange(0x7FC80000, 0xFFFF0000, 0xFFFF, nullptr, ReadRegister, WriteRegister));
  auto* const mapped = memory->TranslateVirtual(0x7FC80714);
  both([&](bool) {
    const auto before = Count(); mmio_reads = mmio_writes = 0;
    asm volatile("movl %0, (%1)" :: "r"(0x78563412), "r"(mapped) : "memory");  // one of the forms it decodes
    CHECK(mmio_writes == 1 && mmio_value == 0x12345678);
    uint32_t value;
    asm volatile("movl (%1), %0" : "=r"(value) : "r"(mapped) : "memory");
    CHECK(__builtin_bswap32(value) == 0x7FC80714 && mmio_reads == 1);
    const auto count = Since(before);
    CHECK(!count.watched && !count.queried && !count.opens);
  });
  both([&](bool with_watch) {
    // Another thread has already taken the watch away: try the store again.
    auto before = Count(); calls.clear();
    CHECK(Handle(region.Host(5 * kPage), Operation::kWrite) && calls.empty());
    CHECK(Since(before).queried == 1 && !Since(before).watched && Since(before).opens);
    // Reads, also of a watched page, and the physical view of a watched page.
    region.Watch(5); before = Count();
    CHECK(Handle(region.Host(5 * kPage), Operation::kRead) && Handle(region.Physical(5 * kPage), Operation::kWrite) && calls.empty());
    CHECK(Since(before).queried == 2 && region.Watched() == 1u << 5);
    // A watched page takes exactly one path and loses its watch.
    before = Count();
    CHECK(Handle(region.Host(5 * kPage + 123), Operation::kWrite));
    CHECK(calls.size() == 1 && calls[0] == Call{region.physical + 5 * kPage, kPage, false} && !region.Watched());
    CHECK(Since(before).watched == uint64_t(with_watch) && Since(before).queried == uint64_t(!with_watch));
    // Outside guest memory the handler does not take the fault at all.
    before = Count();
    CHECK(!Handle(&before, Operation::kWrite) && !Handle(nullptr, Operation::kWrite) && !Handle(region.Host(), Operation::kUnknown));
    CHECK(!Since(before).queried && !Since(before).watched);
    // Virtual memory is a real error. A physical page that the title made read
    // only is not watched, and the SDK lets the write through without callbacks.
    uint32_t own; auto* heap = memory->LookupHeap(0x00100000);
    CHECK(heap->Alloc(kPage, kPage, kReserveCommit, kReadWrite, false, &own));
    CHECK(heap->Protect(own, kPage, rex::memory::kMemoryProtectRead, nullptr));
    CHECK(!Handle(memory->TranslateVirtual(own), Operation::kWrite));
    CHECK(heap->Release(own));
    CHECK(region.heap->Protect(region.guest + 7 * kPage, kPage, rex::memory::kMemoryProtectRead, nullptr));
    region.Watch(7); calls.clear();
    CHECK(!region.Watched() && Handle(region.Host(7 * kPage), Operation::kWrite) && calls.empty());
    CHECK(region.heap->Protect(region.guest + 7 * kPage, kPage, kReadWrite, nullptr));
    // Read only after being watched: callbacks once, and then the same.
    region.Watch(9); calls.clear();
    CHECK(region.heap->Protect(region.guest + 9 * kPage, kPage, rex::memory::kMemoryProtectRead, nullptr));
    CHECK(Handle(region.Host(9 * kPage), Operation::kWrite) && calls.size() == 1 && Handle(region.Host(9 * kPage), Operation::kWrite) && calls.size() == 1);
    CHECK(region.heap->Protect(region.guest + 9 * kPage, kPage, kReadWrite, nullptr));
  });
  // The one difference: watched although the host page is writable, which
  // Protect leaves behind if the GPU watches the page halfway through it. The
  // original repeats the store and the GPU keeps stale contents.
  both([&](bool with_watch) {
    region.Watch(3); calls.clear();
    CHECK(!mprotect(region.Host(3 * kPage), kPage, PROT_READ | PROT_WRITE));
    CHECK(Handle(region.Host(3 * kPage), Operation::kWrite));
    CHECK(calls.size() == size_t(with_watch) && region.Watched() == (with_watch ? 0 : 1u << 3));
    region.Trigger(3);
  });
}

// Two threads fault on the same page at once: the watch is taken once.
void SamePage(const Region& region, uint32_t rounds) {
  Route(true); calls.clear(); region.Trigger(0, kPages);
  std::barrier turn(2);
  const auto before = Count();
  const auto side = [&](uint32_t id) {
    for (uint32_t round = 0; round < rounds; ++round) {
      if (!id) { region.Watch(20); calls.clear(); }
      turn.arrive_and_wait();
      Store(region.Host(20 * kPage + 8 * id), uint8_t(round));
      turn.arrive_and_wait();
      if (!id) CHECK(calls.size() == 1 && Load(region.Physical(20 * kPage)) == uint8_t(round) && Load(region.Physical(20 * kPage + 8)) == uint8_t(round));
      turn.arrive_and_wait();
    }
  };
  std::thread other(side, 1); side(0); other.join();
  const auto count = Since(before);
  std::printf("same page: %u rounds, %lu from the watch, %lu found it already taken\n", rounds, count.watched, count.queried);
  CHECK(count.watched == rounds && count.queried <= rounds);
}

// The GPU's shared memory: a page is valid from just before its upload until a
// callback. Whatever is valid at the end must hold the title's last bytes.
struct Uploads {
  std::vector<Region>* regions; std::vector<std::array<bool, kPages>> valid; std::vector<std::vector<uint8_t>> copy;
  static std::pair<uint32_t, uint32_t> Invalidate(void* context, uint32_t start, uint32_t length, bool) {
    auto& self = *static_cast<Uploads*>(context);
    for (size_t r = 0; r < self.regions->size(); ++r)
      for (uint32_t page = 0; page < kPages; ++page) {
        const uint32_t address = (*self.regions)[r].physical + page * kPage;
        if (address < start + length && address + kPage > start) self.valid[r][page] = false;
      }
    return {start, length};
  }
};
UNCHECKED void Copy(uint8_t* to, const uint8_t* from) { for (uint32_t n = 0; n < kPage; n += 64) to[n] = *const_cast<const volatile uint8_t*>(from + n); }
void Stress(std::vector<Region>& regions, bool with_watch, std::chrono::milliseconds time) {
  Route(with_watch);
  for (auto& region : regions) region.Trigger(0, kPages);
  Uploads uploads{&regions, std::vector<std::array<bool, kPages>>(regions.size()), std::vector(regions.size(), std::vector<uint8_t>(kPages * kPage))};
  void* const callback = memory->RegisterPhysicalMemoryInvalidationCallback(Uploads::Invalidate, &uploads);
  std::atomic<bool> stop{false}; std::vector<std::thread> threads;
  const auto before = Count();
  for (uint32_t id = 0; id < 3; ++id)
    threads.emplace_back([&, id] {
      for (uint32_t random = id + 1, n = 0; !stop; ++n) {
        random = random * 1664525u + 1013904223u;
        auto& region = regions[(random >> 8) % regions.size()];
        Store(region.Host((random >> 12) % kPages * kPage + (random >> 20) % (kPage / 64) * 64), uint8_t(n));
      }
    });
  uint64_t uploaded = 0;
  std::thread gpu([&] {
    for (uint32_t random = 99; !stop;) {
      random = random * 1664525u + 1013904223u;
      const uint32_t r = (random >> 8) % regions.size(), page = (random >> 12) % kPages;
      {
        const auto lock = rex::thread::global_critical_region::AcquireDirect();
        if (uploads.valid[r][page]) continue;
        uploads.valid[r][page] = true;
        regions[r].Watch(page);
      }
      Copy(uploads.copy[r].data() + page * kPage, regions[r].Physical(page * kPage));
      ++uploaded;
    }
  });
  std::this_thread::sleep_for(time);
  stop = true;
  for (auto& thread : threads) thread.join();
  gpu.join();
  const auto count = Since(before);
  uint32_t kept = 0;
  for (size_t r = 0; r < regions.size(); ++r)
    for (uint32_t page = 0; page < kPages; ++page)
      if (uploads.valid[r][page]) {
        ++kept;
        for (uint32_t n = 0; n < kPage; n += 64) CHECK(uploads.copy[r][page * kPage + n] == Load(regions[r].Physical(page * kPage + n)));
      }
  memory->UnregisterPhysicalMemoryInvalidationCallback(callback);
  std::printf("%s: %lu uploads against 3 writers, %lu faults from the watch, %lu queried, %u valid pages exact at the end\n",
              with_watch ? "watch" : "query", uploaded, count.watched, count.queried, kept);
  CHECK(uploaded > 100 && (with_watch ? count.watched > count.queried : !count.watched));
}

double Median(std::vector<double> values) { std::sort(values.begin(), values.end()); return values[values.size() / 2]; }
size_t MapsLines() {
  static std::vector<char> text(8 << 20); size_t lines = 0;
  const int file = int(syscall(SYS_openat, AT_FDCWD, "/proc/self/maps", O_RDONLY));
  for (ssize_t n; (n = read(file, text.data(), text.size())) > 0;) lines += size_t(std::count(text.data(), text.data() + n, '\n'));
  close(file);
  return lines;
}
// Time of a store that faults, by length of the process maps. No other thread.
void Bench(const Region& region) {
  std::printf("%8s %14s %14s\n", "maps", "query us", "watch us");
  // The search ends at the page, so only the mappings below it count. The
  // watches themselves break guest memory into this many pieces.
  uint8_t* const below = memory->TranslateVirtual(0x10000000);
  for (uint32_t pieces : {0u, 100u, 400u, 1600u}) {
    for (uint32_t n = 0; n < pieces; n += 2) CHECK(!mprotect(below + size_t(n) * kPage, kPage, PROT_READ));
    double median[2];
    for (bool with_watch : {false, true}) {
      Route(with_watch);
      std::vector<double> times;
      for (int round = 0; round < 60; ++round) {
        region.Trigger(0, kPages);
        for (uint32_t page = 2; page < kPages; page += 8) region.Watch(page);  // apart from each other
        for (uint32_t page = 2; page < kPages; page += 8) {
          const auto start = Clock::now();
          Store(region.Host(page * kPage), 1);
          times.push_back(std::chrono::duration<double, std::micro>(Clock::now() - start).count());
        }
      }
      median[with_watch] = Median(times);
    }
    std::printf("%8zu %14.2f %14.2f\n", MapsLines(), median[0], median[1]);
    CHECK(!mprotect(below, size_t(1600) * kPage, PROT_READ | PROT_WRITE));
  }
}
}  // namespace

int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "check";
  const uint32_t scale = argc > 2 ? uint32_t(std::atoi(argv[2])) : 1;
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  static Memory instance;
  CHECK(instance.Initialize());
  memory = &instance; handler = memory->mmio_handler_.get(); query = handler->write_watch_query_;
  CHECK(query);
  std::vector<Region> regions; for (uint32_t heap : {0xA0000000u, 0xC0000000u, 0xE0000000u}) regions.emplace_back(heap);
  void* const callback = memory->RegisterPhysicalMemoryInvalidationCallback(Invalidated, nullptr);
  if (mode == "bench") {
    Bench(regions[2]);
  } else {
    SameAsOriginal(regions[0], "0xA0000000", 3000 / scale);
    SameAsOriginal(regions[1], "0xC0000000", 3000 / scale);
    SameAsOriginal(regions[2], "0xE0000000", 3000 / scale);
    OtherFaults(regions[2]);
    SamePage(regions[2], 5000 / scale);
    memory->UnregisterPhysicalMemoryInvalidationCallback(callback);
    for (bool with_watch : {true, false}) Stress(regions, with_watch, std::chrono::milliseconds(1000));
  }
  std::puts("PASS");
  std::_Exit(0);
}
