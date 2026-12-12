// Editor mesh membership. No saved game pointers or cross-frame cache.
// djultra64
#pragma once
#include <algorithm>
#include <cstdint>
namespace fnr3::port::mesh {
constexpr bool Disjoint(uint32_t p, uint32_t n, uint32_t q,
                        uint32_t m) noexcept {
  return uint64_t(p) + n <= q || uint64_t(q) + m <= p;
}
struct Set {
  uint64_t bits[1024];
  static constexpr bool Heap(uint32_t src, uint32_t bytes) noexcept {
    // Only the observed physical window. Do not compare raw offsets across
    // aliases.
    return src >= 0xc0000000u && uint64_t(src) + bytes <= 0xe0000000ull;
  }
  static constexpr bool Eligible(uint32_t p, uint32_t count, uint32_t sp,
                                 uint32_t counter, uint32_t dst,
                                 uint32_t triangles) noexcept {
    if (count < 8 || count > 65536 || (p & 3) || !Heap(p, count * 4) ||
        sp < 0x70000000 || sp > 0x7ffff000 || (counter & 3) ||
        counter < 0x8283804c || counter > 0x82838064)
      return false;
    if (!triangles) return true;
    return triangles <= 65536 && Heap(dst, triangles * 6) &&
           Disjoint(p, count * 4, dst, triangles * 6);
  }
  template <typename Load>
  void Build(uint32_t start, uint32_t count, Load read) noexcept {
    std::fill_n(bits, 1024, 0ull);
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t v = read(start + 4 * i);
      if (v < 65535) bits[v >> 6] |= uint64_t{1} << (v & 63);
    }
  }
  unsigned Has(uint32_t v) const noexcept {
    return v < 65535 && ((bits[v >> 6] >> (v & 63)) & 1u);
  }
  unsigned Mask(uint32_t a, uint32_t b, uint32_t c) const noexcept {
    return Has(a) | (Has(b) << 1) | (Has(c) << 2);
  }
};
static_assert(sizeof(Set) == 8192);
}  // namespace fnr3::port::mesh
