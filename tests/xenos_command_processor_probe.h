// Real VulkanCommandProcessor without a device, for register and wait
// contracts. Compile with -fno-access-control. Work by djultra64.
#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <vector>

#include <rex/graphics/registers.h>
#include <rex/graphics/vulkan/command_processor.h>
#include <rex/graphics/vulkan/graphics_system.h>
#include <rex/graphics/vulkan/texture_cache.h>
#include <rex/memory.h>
#include <rex/memory/ring_buffer.h>
#include <rex/ui/vulkan/provider.h>

#define CHECK(x)                                                    \
  do {                                                              \
    if (!(x)) {                                                     \
      std::cerr << "FAIL line " << __LINE__ << ": " << #x << '\n'; \
      std::_Exit(1);                                                \
    }                                                               \
  } while (false)

namespace probe {
using namespace rex::graphics;
using vulkan::VulkanCommandProcessor;

struct System : vulkan::VulkanGraphicsSystem {
  explicit System(rex::memory::Memory* memory) {
    memory_ = memory;
    provider_.reset(new rex::ui::vulkan::VulkanProvider);
  }
};

// Nothing here is destroyed. Teardown expects the device that is absent.
template <class Processor = VulkanCommandProcessor>
Processor* Create(rex::memory::Memory* memory = nullptr) {
  return new Processor(new System(memory), nullptr);
}

// The register path touches one plain field of the texture cache, through a
// non-virtual inline method. Zeroed storage is enough for that and no more.
inline vulkan::VulkanTextureCache* TextureStorage() {
  using Cache = vulkan::VulkanTextureCache;
  void* storage = std::aligned_alloc(64, (sizeof(Cache) + 63) & ~size_t(63));
  std::memset(storage, 0, sizeof(Cache));
  return static_cast<Cache*>(storage);
}

struct Packet {
  std::vector<uint32_t> words;
  rex::memory::RingBuffer Reader() {
    rex::memory::RingBuffer reader(reinterpret_cast<uint8_t*>(words.data()),
                                   (words.size() + 1) * sizeof(uint32_t));
    reader.set_write_offset(words.size() * sizeof(uint32_t));
    return reader;
  }
  explicit Packet(std::initializer_list<uint32_t> host) {
    words.reserve(host.size() + 1);
    for (uint32_t word : host) Add(word);
  }
  void Add(uint32_t word) {
    words.push_back(__builtin_bswap32(word));
    words.reserve(words.size() + 1);
  }
};
}  // namespace probe
