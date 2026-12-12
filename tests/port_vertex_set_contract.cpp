// Standalone C++20 test. djultra64
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>

#include "port_vertex_set.h"
using fnr3::port::mesh::Set;
int main() {
  constexpr uint32_t addr = 0xc0110000, sp = 0x72f00ac0, cnt = 0x8283804c;
  static_assert(Set::Eligible(addr, 128, sp, cnt, 0, 0));
  static_assert(Set::Eligible(addr, 128, sp, cnt, addr + 512, 50));
  static_assert(!Set::Eligible(addr, 128, sp, cnt, addr + 508, 50));
  static_assert(!Set::Eligible(addr, 128, sp, cnt, addr - 4, 8));
  static_assert(!Set::Eligible(addr, 128, sp, cnt, addr + 0x20004000, 50));
  static_assert(!Set::Eligible(0xdffffff0, 128, sp, cnt, 0, 0));
  static_assert(!Set::Eligible(addr, 128, sp, cnt + 1, 0, 0));
  static_assert(!Set::Eligible(addr, 128, sp, cnt + 28, 0, 0));
  static_assert(!Set::Eligible(addr, 0xffffffff, sp, cnt, 0, 0));
  static_assert(!Set::Eligible(addr, 128, sp, cnt, addr + 512, 0x80000000));
  std::mt19937 random(20261212);
  Set set;
  unsigned total = 0;
  for (auto n : {8, 250, 322, 533, 542, 691, 1007, 65536}) {
    std::vector<uint32_t> ids{1, 1, 63, 64, 0, 65534, 65535, 0xffffffff};
    while (ids.size() < unsigned(n)) ids.push_back(random() % 70000);
    set.Build(addr, n, [&](uint32_t a) { return ids.at((a - addr) / 4); });
    for (int i = 0; i < 20000; ++i) {
      unsigned a = random() % 65535, b = random() % 65535, c = random() % 65535;
      if (i % 2 == 0) a = b = c = ids.at(i % n) % 65535;
      unsigned m = 0;
      for (auto v : ids) m |= (v == a) | ((v == b) << 1) | ((v == c) << 2);
      assert(set.Mask(a, b, c) == m);
      ++total;
    }
    assert(set.Mask(65534, 64, 0) == 7 && !set.Has(65535) &&
           !set.Has(0xffffffff));
  }
  std::printf("%u masks OK\n", total);
}
