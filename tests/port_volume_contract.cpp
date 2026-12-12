// Standalone C++20. djultra64
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>

#include "port_career_native.h"
#include "port_volume_pack.h"
using namespace fnr3::port::volume;
int main() {
  const uint32_t scratchBase = 0x40000100;
  uint32_t wordsWritten = 0;
  for (uint32_t invalid :
       {1u, 0x80000000u, 0x7f800000u, 0x7fc00000u, 0x3f800001u, 0u}) {
    auto load = [&](uint32_t a) {
      return a == scratchBase + 492 ? invalid : 0x3f800000u;
    };
    auto store = [&](uint32_t a, uint32_t value) {
      assert(a == scratchBase + 512 + 4 * wordsWritten &&
             value == load(a - 512));
      ++wordsWritten;
    };
    assert(!CopyNormalized(scratchBase, scratchBase + 508, 0x40000400, load,
                           store));
    assert(!CopyNormalized(scratchBase, scratchBase + 512, scratchBase + 520,
                           load, store));
    assert(CopyNormalized(scratchBase, scratchBase + 512, 0x40000500, load,
                          store) == !invalid);
    assert(wordsWritten == (invalid ? 0 : 124));
  }
  Row row{0x822499a0, 0x8252f0d8, 32,  32,         32,
          31,         31,         256, 0xc0000000, 0x40000000};
  assert(Supports(row));
  auto bad = row;
  bad.src = 0xdffff000;
  assert(!Supports(bad));
  bad = row;
  bad.writer++;
  assert(!Supports(bad));
  bad = row;
  bad.y = 32;
  assert(!Supports(bad));
  bad = row;
  bad.src = 0xfffffffc;
  assert(!Supports(bad));
  bad = row;
  bad.dst = 0x4ffffe10;
  assert(!Supports(bad));
  bad = row;
  bad.pitch = 128;
  assert(!Supports(bad));
  uint32_t words[32];
  std::array<uint32_t, 128> scratch;
  unsigned tested = 0;
  for (bool reverse : {false, true}) {
    Output out{row.dst + (reverse ? 496u : 0u),
               0x40000200u + (reverse ? 124u : 0u),
               reverse ? 0u - 16 : 16u,
               reverse ? 0u - 4 : 4u,
               0x80001000,
               0x40000300};
    assert(Supports(out));
    auto nope = out;
    nope.dst -= 4;
    assert(!Supports(nope));
    nope = out;
    nope.weights = 0x4000027c;
    assert(!Supports(nope));
    nope = out;
    nope.object = 0x400001f0;
    assert(!Supports(nope));
    nope = out;
    nope.dst_step = 0;
    assert(!Supports(nope));
    for (unsigned offset = 0; offset < 256; ++offset) {
      auto input = [&](uint32_t a) -> uint8_t {
        unsigned i = a - row.src - 1023 * 256;
        assert(i < 128);
        return uint8_t(i + offset);
      };
      scratch.fill(0);
      auto store = [&](uint32_t a, uint32_t x) {
        scratch.at((a - row.dst) / 4) = x;
      };
      Convert<31>(row, input, store);
      assert(scratch[124] == 0 && scratch[127] == 0);
      Convert<32>(row, input, store);
      for (unsigned weight = 0; weight < 32; ++weight) {
        auto read = [&](uint32_t a) -> uint32_t {
          if (a >= out.weights) {
            assert(a - out.weights < 16);
            return std::bit_cast<uint32_t>(
                float((weight + (a - out.weights) / 4) % 32) / 32);
          }
          return scratch.at((a - row.dst) / 4);
        };
        assert(Pack(out, read, words));
        for (unsigned x = 0; x < 32; ++x) {
          unsigned pixel = reverse ? 31 - x : x;
          uint32_t expected = 0xff000000;
          for (unsigned c = 0; c < 3; ++c) {
            const unsigned src = (offset + 4 * pixel + c + 1) % 256;
            expected |= src << (16 - 8 * c);
            assert(scratch.at(4 * pixel + c) ==
                   std::bit_cast<uint32_t>(
                       float(double(src) * double(1.f / 255.f))));
          }
          assert(words[x] == expected);
          ++tested;
        }
        for (auto b : {0xffc00000u, 0x80000000u, 0x40000000u}) {
          auto saved = scratch[7];
          scratch[7] = b;
          assert(!Pack(out, read, words));
          scratch[7] = saved;
        }
      }
    }
  }
  std::printf("%u packed pixels OK\n", tested);
}
