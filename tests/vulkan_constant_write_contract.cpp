// Runs the SDK's real register writes and records every observable effect.
// The runner links it once with the accepted objects and once without the
// constant-write patch, then compares both records byte for byte.
// Work by djultra64. Usage: contract normal|fast RECORD
#include <array>
#include <cstdio>
#include <string>

#include "xenos_command_processor_probe.h"

using namespace probe;
static uint64_t lookups;
extern "C" const RegisterInfo* __real__ZN3rex8graphics12RegisterFile15GetRegisterInfoEj(uint32_t);
extern "C" const RegisterInfo* __wrap__ZN3rex8graphics12RegisterFile15GetRegisterInfoEj(uint32_t i) {
  ++lookups;
  return __real__ZN3rex8graphics12RegisterFile15GetRegisterInfoEj(i);
}

constexpr uint32_t kCount = RegisterFile::kRegisterCount;
static VulkanCommandProcessor* cp;
static vulkan::VulkanTextureCache* textures;
static std::FILE* record;
static std::vector<uint32_t> shadow(kCount);

static bool Fast(uint32_t i) {
  return (i >= 0x4000 && i <= 0x48BF) || (i >= 0x4900 && i <= 0x4927);
}

template <class T>
static void Put(const T& value) {
  CHECK(std::fwrite(&value, sizeof(value), 1, record) == 1);
}

static void Arm(uint32_t bits = ~0u) {
  cp->current_constant_buffers_up_to_date_ = bits;
  cp->vertex_buffers_in_sync_[0] = cp->vertex_buffers_in_sync_[1] = bits * 0x100000001ull;
  textures->texture_bindings_in_sync_ = bits;
}

// Every changed register, the dirty state and the base class's own state.
static void Snapshot() {
  uint32_t* values = cp->register_file_->values;
  if (std::memcmp(values, shadow.data(), kCount * 4)) {
    for (uint32_t i = 0; i < kCount; ++i) {
      if (values[i] != shadow[i]) {
        Put(i);
        Put(shadow[i] = values[i]);
      }
    }
  }
  Put(~0u);
  Put(cp->current_constant_buffers_up_to_date_);
  Put(cp->vertex_buffers_in_sync_);
  Put(textures->texture_bindings_in_sync_);
  Put(cp->gamma_ramp_rw_component_);
  Put(cp->gamma_ramp_256_entry_table_current_frame_);
  Put(cp->gamma_ramp_pwl_current_frame_);
  Put(uint32_t(cp->extended_register_values_.size()));
}

static uint64_t Digest() {
  uint64_t hash = 14695981039346656037ull;
  auto add = [&](const void* data, size_t size) {
    for (size_t i = 0; i < size; ++i) {
      hash = (hash ^ static_cast<const uint8_t*>(data)[i]) * 1099511628211ull;
    }
  };
  add(cp->register_file_->values, kCount * 4);
  add(cp->gamma_ramp_256_entry_table_, sizeof(cp->gamma_ramp_256_entry_table_));
  add(cp->gamma_ramp_pwl_rgb_, sizeof(cp->gamma_ramp_pwl_rgb_));
  return hash;
}

static void Maps(uint64_t vertex, uint64_t pixel) {
  for (int i = 0; i < 4; ++i) {
    cp->current_float_constant_map_vertex_[i] = vertex;
    cp->current_float_constant_map_pixel_[i] = pixel;
  }
}

int main(int argc, char** argv) {
  CHECK(argc == 3);
  const std::string mode = argv[1];
  CHECK(mode == "normal" || mode == "fast");
  CHECK((record = std::fopen(argv[2], "wb")) != nullptr);

  // The assumption behind the shortcut: no unknown register in either range.
  uint32_t known = 0;
  for (uint32_t i = 0; i < kCount; ++i) {
    if (!Fast(i)) continue;
    CHECK(RegisterFile::GetRegisterInfo(i) != nullptr);
    ++known;
  }
  CHECK(known == 2280);
  CHECK(!RegisterFile::GetRegisterInfo(0x48C0) && !RegisterFile::GetRegisterInfo(0x48FF));

  rex::memory::Memory memory;
  CHECK(memory.Initialize());
  cp = Create(&memory);
  textures = TextureStorage();
  const uint32_t all = ~0u;
  std::array<bool, 5> cleared{};
  uint32_t seed = 1;
  auto random = [&] { return seed = seed * 1664525u + 1013904223u; };

  // Every register, its neighbours and past the file, in each dirty context.
  // Each value is written twice with the state armed again, since a repeated
  // write must still invalidate.
  uint64_t inside = 0, outside = 0;
  const uint64_t maps[][2] = {{0, 0}, {~0ull, ~0ull}, {0x5555555555555555, 0xF0F0F0F0F0F0F0F0}};
  for (int context = 0; context < 12; ++context) {
    cp->frame_open_ = context & 1;
    cp->texture_cache_.release();
    if (context & 2) cp->texture_cache_.reset(textures);
    Maps(maps[context >> 2][0], maps[context >> 2][1]);
    for (uint32_t i = 0; i < kCount + 16; ++i) {
      const uint32_t value = random();
      // Writeback to a random address is not under test here. See below.
      if (i == XE_GPU_REG_SCRATCH_REG0) cp->register_file_->values[XE_GPU_REG_SCRATCH_UMSK] = 0;
      for (int repeat = 0; repeat < 2; ++repeat) {
        Arm();
        lookups = 0;
        static_cast<CommandProcessor*>(cp)->WriteRegister(i, value);
        const uint64_t calls = lookups;
        if (Fast(i)) {
          CHECK(cp->register_file_->values[i] == value);
          inside += calls;
        } else {
          // Direct write, plus the index register that a LUT write advances.
          if (i < kCount) CHECK(calls >= 1);
          outside += calls;
        }
        CHECK(i < kCount || cp->ReadRegisterValue(i) == value);
        Snapshot();
        const uint32_t dirty = ~cp->current_constant_buffers_up_to_date_;
        using Translator = SpirvShaderTranslator;
        cleared[0] |= dirty >> Translator::kConstantBufferFloatVertex & 1;
        cleared[1] |= dirty >> Translator::kConstantBufferFloatPixel & 1;
        cleared[2] |= dirty >> Translator::kConstantBufferBoolLoop & 1;
        cleared[3] |= dirty >> Translator::kConstantBufferFetch & 1;
        cleared[4] |= textures->texture_bindings_in_sync_ != all;
      }
    }
    Put(Digest());
  }
  for (bool seen : cleared) CHECK(seen);
  std::cout << mode << ": lookups inside " << inside << ", outside " << outside << '\n';
  CHECK(inside == (mode == "fast" ? 0 : 2ull * 12 * known));

  // Real packets and bulk writes across both ends of every range.
  cp->texture_cache_.release();
  cp->texture_cache_.reset(textures);
  Maps(~0ull, 0x0123456789ABCDEF);
  for (uint32_t edge : {0x4000u, 0x4400u, 0x4800u, 0x48C0u, 0x4900u, 0x4908u, 0x4928u, 0x5003u}) {
    for (uint32_t first = edge - 8; first < edge + 4; ++first) {
      for (uint32_t count : {1u, 7u, 200u}) {
        for (uint32_t one = 0; one < 2; ++one) {
          Packet packet({((count - 1) << 16) | (one << 15) | first});
          for (uint32_t n = 0; n < count; ++n) packet.Add(random());
          Arm();
          cp->frame_open_ = random() >> 31;
          auto reader = packet.Reader();
          CHECK(static_cast<CommandProcessor*>(cp)->ExecutePacket(&reader));
          CHECK(!reader.read_count());
          Snapshot();
          if (first + count > kCount) continue;
          Arm();
          static_cast<CommandProcessor*>(cp)->WriteRegistersFromMem(first, packet.words.data() + 1, count);
          Snapshot();
        }
      }
    }
  }

  // Scratch writeback next to constant writes, to real guest memory.
  const uint32_t scratch = memory.SystemHeapAlloc(64, 0x20, rex::memory::kSystemHeapPhysical);
  CHECK(scratch);
  const uint32_t physical = memory.GetPhysicalAddress(scratch);
  CHECK(physical != ~0u);
  cp->WriteRegister(XE_GPU_REG_SCRATCH_UMSK, 0xFF);
  cp->WriteRegister(XE_GPU_REG_SCRATCH_ADDR, physical);
  for (uint32_t i = 0; i < 8; ++i) {
    cp->WriteRegister(0x4000 + i, 0x1000 + i);
    cp->WriteRegister(XE_GPU_REG_SCRATCH_REG0 + i, 0x2000 + i);
    CHECK(rex::memory::load_and_swap<uint32_t>(memory.TranslatePhysical(physical + i * 4)) == 0x2000 + i);
  }
  Snapshot();

  // Long mixed sequence whose dirty state carries over between writes.
  for (uint32_t n = 0; n < 400000; ++n) {
    const uint32_t choice = random() >> 24;
    if (choice < 8) Arm(random());
    if (choice == 8) cp->frame_open_ = !cp->frame_open_;
    if (choice == 9) Maps(random() * 0x100000001ull, random() * 0x100000001ull);
    // Weighted to the ranges and their gap. Low registers stay below scratch.
    const uint32_t index = choice < 16 ? (random() >> 8) % 0x500 : 0x3FF0 + (random() >> 8) % 0x950;
    cp->WriteRegister(index, random());
    Snapshot();
  }
  Put(Digest());
  CHECK(std::fclose(record) == 0);
  std::cout << "PASS " << mode << " register writes\n" << std::flush;
  std::_Exit(0);
}
