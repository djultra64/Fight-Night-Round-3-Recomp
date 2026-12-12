// Native evaluation of the verified 32 x 32 x 32 color volume. Work by
// djultra64.
#pragma once
#include <bit>
#include <cstdint>

namespace fnr3::port::volume {
struct Row {
  uint32_t callback, writer, width, height, depth, y, z;
  uint32_t pitch, src, dst;
};

constexpr bool Supports(const Row& r) noexcept {
  // No overlap with scratch on the guest stack or guest physical aliases.
  // Limit the source to one 512 MiB alias and the row to the virtual heap.
  constexpr uint32_t bytes = 1023u * 256u + 128u;
  return r.callback == 0x822499A0 && r.writer == 0x8252F0D8 && r.width == 32 &&
         r.height == 32 && r.depth == 32 && r.y < 32 && r.z < 32 &&
         r.pitch == 256 && (r.src & 3) == 0 && r.src >= 0xC0000000u &&
         (r.src & 0x1fffffffu) <= 0x20000000u - bytes && (r.dst & 15) == 0 &&
         r.dst >= 0x40000000u && r.dst <= 0x4ffffe00u;
}

inline uint32_t Channel(uint8_t byte) noexcept {
  // Multiplication uses the same rounded guest float as the callback.
  constexpr float factor = std::bit_cast<float>(uint32_t{0x3B808081});
  return std::bit_cast<uint32_t>(static_cast<float>(byte) * factor);
}

template <unsigned Pixels, typename ReadByte, typename StoreWord>
inline void Convert(const Row& row, ReadByte read, StoreWord store) noexcept {
  static_assert(Pixels <= 32);
  // At pixel centers the scaled coordinates truncate to (-x,y,-z).
  const uint32_t start = row.src + (row.z * 32 + row.y) * row.pitch;
  for (unsigned x = 0; x < Pixels; ++x) {
    const uint32_t in = start + x * 4, out = row.dst + x * 16;
    store(out + 8, Channel(read(in + 3)));
    store(out + 4, Channel(read(in + 2)));
    store(out + 12, 0x3F800000u);
    store(out, Channel(read(in + 1)));
  }
}
}  // namespace fnr3::port::volume
