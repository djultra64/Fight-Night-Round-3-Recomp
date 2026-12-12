// Color LUT staging on the host. Keep the last iteration in the generated code
// for guest register, flag and temporary stack writes. Project work by
// djultra64.
#pragma once
#include "port_color_volume.h"
#include "port_volume_pack.h"

namespace fnr3::port::volume {
constexpr bool Stack(uint32_t sp) noexcept {
  return sp >= 0x70000000u && sp < 0x7ffff000u;
}
constexpr bool Scratch(uint32_t start) noexcept {
  return start >= 0x40000000u && start <= 0x4ffffe00u && !(start & 3);
}
template <class C, class Load>
bool FromReader(const C& c, Load read) noexcept {
  const auto sp = c.r1.u32;
  return Stack(sp) && read(sp + 232) == 0x82522E64u &&
         read(sp + 240 + 876) == 0x822499A0u;
}

template <class C, class Read, class Load, class Store>
void ReadColors(C& c, Read byte, Load load, Store write) noexcept {
  if (c.r26.u32 != 32 || c.r25.u32 != 32 || c.r24.u32 != 32 || c.r31.u64 ||
      c.r30.u64 != c.r18.u64 || !Stack(c.r1.u32) || !Scratch(c.r18.u32) ||
      c.f31.f64 != 0.5 || c.f26.f64 != 0.03125 || c.f28.f64 != 0.03125 ||
      c.f27.f64 != 0.03125 || load(c.r1.u32 + 876) != 0x822499A0u ||
      !Scratch(c.r27.u32))
    return;
  // Only the verified -32, +32, 1/255 and 1 constants.
  if (load(uint32_t(-2113142784 - 13244)) != 0xC2000000u ||
      load(uint32_t(-2113470464 + 15744)) != 0x42000000u ||
      load(uint32_t(-2113142784 - 13556)) != 0x3B808081u ||
      load(uint32_t(-2113142784 - 16428)) != 0x3F800000u)
    return;
  const auto args = load(c.r1.u32 + 884);
  if (args > 0xfffffff8u || (args & 3) || !Apart(args, 8, c.r18.u32, 512) ||
      !Apart(args, 8, c.r1.u32 - 16, 16))
    return;
  const Row row{0x822499A0u,
                load(load(c.r27.u32) + 8),
                32,
                32,
                32,
                c.r29.u32,
                c.r28.u32,
                load(args),
                load(args + 4),
                c.r18.u32};
  if (!Supports(row)) return;
  Convert<31>(row, byte, write);
  c.r30.u64 += 31 * 16;
  c.r31.u64 = 31;
}

template <class Load, class Store>
bool CopyNormalized(uint32_t src, uint32_t dst, uint32_t obj, Load read,
                    Store write) noexcept {
  if (!Scratch(src) || !Scratch(dst) || !Scratch(obj) ||
      !Apart(src, 512, dst, 512) || !Apart(dst, 512, obj, 128))
    return false;
  // Stage before writing. A single outlier falls back for the entire row.
  uint32_t words[31 * 4];
  for (unsigned i = 0; i < 31 * 4; ++i) {
    uint32_t value = read(src + i * 4);
    if (value > 0x3f800000u || (value && value < 0x00800000u)) return false;
    words[i] = value;
  }
  for (unsigned i = 0; i < 31 * 4; ++i) write(dst + i * 4, words[i]);
  return true;
}

template <class C, class Load, class Store>
void ClampColors(C& c, Load load, Store write) noexcept {
  if (c.lr != 0x8252F110u || c.f13.f64 != 0 || c.f12.f64 != 1 ||
      !FromReader(c, load) || load(c.r3.u32 + 104) != 32 ||
      !CopyNormalized(c.r4.u32, load(c.r3.u32 + 88), c.r3.u32, load, write))
    return;
  c.r11.u64 += 31 * 16;
  c.r8.u64 = 31;
}

template <class C, class Load, class Store>
void StoreColors(C& c, Load load, Store write) noexcept {
  auto obj = c.r31.u32;
  if (!FromReader(c, load) || c.r27.u32 || !Scratch(obj) ||
      load(obj + 104) != 32 || load(obj + 16) || load(obj + 84) != 4 ||
      load(obj + 92) || c.f4.f64 != 255 || c.f31.f64 || c.f30.f64 ||
      c.f29.f64 || c.f28.f64)
    return;
  const Output out{c.r30.u32 - 8, c.r26.u32, c.r29.u32,
                   c.r25.u32,     c.r24.u32, obj};
  uint32_t words[32];
  if (!Supports(out) || !Pack(out, load, words)) return;
  for (unsigned i = 0; i < 31; ++i) write(out.dst + i * out.dst_step, words[i]);
  c.r26.u64 += 31 * c.r25.u64;
  c.r30.u64 += 31 * c.r29.u64;
  c.r11.u64 += 31 * c.r29.u64;
  c.r10.u64 += 31 * c.r29.u64;
  c.r9.u64 += 31 * c.r29.u64;
  c.r27.u64 = 31;
}
}  // namespace fnr3::port::volume
