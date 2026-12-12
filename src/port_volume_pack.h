// CPU packing for the color editor. djultra64
#pragma once
#include <bit>
#include <cstdint>
namespace fnr3::port::volume {
struct Output {
  uint32_t src, dst, src_step, dst_step, weights, object;
};
constexpr bool Apart(uint32_t a, uint32_t bytes, uint32_t b, uint32_t other) {
  return uint64_t(a) + bytes <= b || uint64_t(b) + other <= a;
}
constexpr bool Supports(const Output& r) {
  const bool reverse = r.src_step == 0u - 16 && r.dst_step == 0u - 4;
  if (!reverse && (r.src_step != 16 || r.dst_step != 4)) return false;
  const uint32_t start = r.src - (reverse ? 496u : 0u);
  const uint32_t output = r.dst - (reverse ? 124u : 0u);
  return !((start | output | r.weights | r.object) & 3) &&
         start >= 0x40000000 && start <= 0x4ffffe00 && output >= 0x40000000 &&
         output <= 0x4fffff80 && r.weights <= 0xfffffff0 &&
         r.object <= 0xffffff80 && Apart(output, 128, start, 512) &&
         Apart(output, 128, r.weights, 16) && Apart(output, 128, r.object, 128);
}
template <class Read>
inline bool Pack(const Output& r, Read read, uint32_t (&words)[32]) noexcept {
  float bias[4];
  for (unsigned i = 0; i < 4; ++i) {
    uint32_t value = read(r.weights + 4 * i);
    if (value >= 0x3f800000) return false;
    bias[i] = std::bit_cast<float>(value);
  }
  for (unsigned x = 0; x < 32; ++x) {
    uint32_t word = 0;
    for (unsigned c = 0; c < 4; ++c) {
      const uint32_t value = read(r.src + x * r.src_step + 4 * c);
      if (value > 0x3f800000) return false;
      // PPC fmuls and fadds round separately. Reject anything outside [0,1].
      volatile float scaled = std::bit_cast<float>(value) * 255.f;
      const uint32_t channel = static_cast<uint32_t>(scaled + bias[x & 3]);
      word |= (channel > 255 ? 255u : channel) << ((2 - c) & 3) * 8;
    }
    words[x] = word;
  }
  return true;
}
}  // namespace fnr3::port::volume
