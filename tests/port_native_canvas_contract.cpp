// Native canvas policy: bands, targets, copy buffer, planes and their bridge.
// Project work: djultra64.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "port_graphics.h"
#include <algorithm>
#include <cassert>
#include <iostream>
#include <vector>
using namespace fnr3::port;
using canvas::NativeCanvas;

namespace {
struct Expected {
  uint32_t width, height, surface_height, pitch, rows, tiles, guest_limit, copy_tiles, plane_mib, bands, two_surface_bands;
};
// Written by hand from the hardware rules: 80x16-sample tiles, 2x MSAA doubles
// the rows, bands and clears are aligned to 32 rows.
constexpr Expected kPresets[] = {
    {1280, 720, 736, 16, 92, 1472, 7936, 2048, 4, 3, 2},
    {1920, 1080, 1088, 24, 136, 3264, 15104, 4096, 8, 5, 4},
    {2560, 1440, 1440, 32, 180, 5760, 25088, 8192, 15, 9, 6},
    {3840, 2160, 2176, 48, 272, 13056, 54272, 16384, 32, 23, 14}};
// The title's loop: smallest count whose surfaces fit 2048 tiles.
uint32_t Bands(uint32_t width, uint32_t height, uint32_t surfaces) {
  const uint32_t pitch = (width + 79) / 80;
  for (uint32_t bands = 1;; ++bands) {
    const uint32_t band = (((height / bands + 7) & ~7u) + 31) & ~31u;
    if (surfaces * pitch * (band * 2 / 16) <= 2048) return bands;
  }
}

void Presets() {
  constexpr auto presets = Resolutions();
  static_assert(presets.size() == std::size(kPresets));
  for (size_t i = 0; i < presets.size(); ++i) {
    const auto& p = presets[i];
    const auto& e = kPresets[i];
    const NativeCanvas c = SingleBandCanvas(p, true);
    assert(p.width == e.width && p.height == e.height);
    assert(c.Enabled() && c.Valid() && c.width == e.width && c.height == e.height);
    assert(c.SurfaceHeight() == e.surface_height && c.PitchTiles() == e.pitch && c.Rows(2) == e.rows);
    assert(c.SurfaceTiles() == e.tiles && c.GuestTileLimit() == e.guest_limit);
    // Two colors, depth, the console's room for temporary surfaces and one
    // large surface fit the 16-bit bases, and every resolve the copy buffer.
    assert(4 * e.tiles + 2048 == e.guest_limit && e.guest_limit <= c.EdramTiles());
    assert(c.EdramTiles() == 65536 && c.EdramBufferTiles() == e.copy_tiles);
    assert(c.EdramBufferTiles() >= e.tiles && !(c.EdramBufferTiles() & (c.EdramBufferTiles() - 1)));
    // Bands of the original layout, by both rules of the title.
    assert(Bands(e.width, e.height, 3) == e.bands && p.ConsoleBands() == e.bands);
    assert(Bands(e.width, e.height, 2) == e.two_surface_bands);
    assert((e.bands > kEngineBandRects) == (e.height > 1080));
    // Opting out exists only where the original table holds the bands.
    assert(SingleBandCanvas(p, false).Enabled() == (e.height > 1080));
    // Planes: 32bpp, 32x32 blocks, whole MiB, outside guest RAM, no overlap.
    assert(c.PlaneBytes() == e.plane_mib << 20);
    assert(c.PlaneBytes() >= uint64_t(e.width) * e.surface_height * 4);
    for (uint32_t slot = 0; slot < canvas::kPlaneSlots; ++slot) {
      assert(c.PlaneAddress(slot) == (512u << 20) + slot * c.PlaneBytes());
      assert(uint64_t(c.PlaneAddress(slot)) + c.PlaneBytes() <= c.PhysicalBytes());
    }
    assert(c.PhysicalBytes() <= 1024u << 20);
    // Host targets hold the whole surface, never more than the copy buffer,
    // and small surfaces keep the console's size.
    assert(c.RenderTargetRows(e.pitch, 2) >= e.rows);
    assert(c.RenderTargetRows(e.pitch, 2) * e.pitch <= std::max(e.copy_tiles, 2048u + e.pitch));
    assert(c.RenderTargetRows(4, 1) == 512 && c.RenderTargetRows(1, 1) == 2048);
  }
}

// Any creation order keeps the scene apart and the temporaries inside theirs.
void Surfaces() {
  assert(canvas::GuestSurfaceTiles(1280, 256, 1, false) == 512);   // original 720p band
  assert(canvas::GuestSurfaceTiles(2560, 1440, 0, false) == 2880); // full canvas video
  assert(canvas::GuestSurfaceTiles(320, 180, 0, false) == 48 && canvas::GuestSurfaceTiles(320, 180, 0, true) == 96);
  assert(canvas::GuestSurfaceTiles(640, 32, 2, false) == 64);
  for (const auto& p : Resolutions()) {
    const NativeCanvas c{p.width, p.height};
    const uint32_t surface = c.SurfaceTiles();
    assert(canvas::GuestSurfaceTiles(p.width, c.SurfaceHeight(), 1, false) == surface);
    canvas::SurfaceCursor cursor;
    uint32_t pointer = 0;
    auto place = [&](uint32_t tiles, bool scene, bool depth) {
      const auto at = canvas::PlaceSurface(c, cursor, pointer, tiles, scene, depth);
      assert(at.base + tiles <= c.GuestTileLimit());
      assert(scene == (at.base < c.TemporaryTile()));
      assert(scene || tiles > 2048 || at.base + tiles <= c.LargeTemporaryTile());
      pointer = at.pointer;
      return at.base;
    };
    const uint32_t color = place(surface, true, false), depth = place(surface, true, true);
    assert(color == 0 && depth == surface);
    assert(place(48, false, false) == 3 * surface && pointer == 3 * surface + 48);
    const uint32_t second = place(surface, true, false);
    assert(second == 2 * surface);
    // A new layout reuses the tiles of the released pair, never the live color.
    assert(place(surface, true, false) == color && place(surface, true, true) == depth);
    assert(pointer == 3 * surface + 48);
    // A video and its depth live together and leave the small ones alone.
    const uint32_t video = canvas::GuestSurfaceTiles(p.width, p.height, 0, false);
    const uint32_t first = place(video, false, false), other = place(video, false, true);
    assert(first + video <= other || other + video <= first || video <= 2048);
    // Thousands of leaked surfaces: bounded bases, no contact with the scene.
    std::vector<uint32_t> bases;
    for (int i = 0; i < 5000; ++i) bases.push_back(place(64, false, false));
    std::sort(bases.begin(), bases.end());
    assert(std::unique(bases.begin(), bases.end()) - bases.begin() <= 2 * 2048 / 64);
  }
}

void Disabled() {
  constexpr NativeCanvas off;
  assert(!off.Enabled() && !off.Valid());
  assert(off.EdramTiles() == 2048 && off.GuestTileLimit() == 2048 && off.EdramBufferTiles() == 2048);
  assert(off.PlaneBytes() == 0 && off.PhysicalBytes() == 512u << 20);
  for (uint32_t pitch = 1; pitch <= 103; ++pitch)
    for (uint32_t samples : {1u, 2u}) assert(off.RenderTargetRows(pitch, samples) == (2048 + pitch - 1) / pitch);
  for (NativeCanvas bad : {NativeCanvas{1366, 768}, NativeCanvas{3872, 2160}, NativeCanvas{1920, 1081},
                           NativeCanvas{1920, 0}, NativeCanvas{3840, 2400}})
    assert(!bad.Valid());
}

void Planes() {
  const NativeCanvas c{2560, 1440};
  canvas::PlaneBridge bridge;
  // Physical page of guest addresses in the 64 KiB, 16 MiB and 4 KiB heaps.
  assert(canvas::PhysicalPage(0xA3001000) == 0x3001 && canvas::PhysicalPage(0xC3001000) == 0x3001);
  assert(canvas::PhysicalPage(0xE3001000) == 0x3002);
  assert(canvas::TranslatePlanePage(nullptr, 7) == 7 && canvas::TranslatePlanePage(&bridge, 7) == 7);
  std::vector<uint32_t> windows;
  for (uint32_t i = 0; i < canvas::kPlaneSlots; ++i) {
    const uint32_t window = canvas::RegisterPlane(bridge, c, 0x3000 + i);
    assert(window == c.PlaneAddress(i) >> 12);
    windows.push_back(window);
  }
  assert(bridge.active == canvas::kPlaneSlots);
  assert(!canvas::RegisterPlane(bridge, c, 0x4000));  // full: the caller keeps guest memory
  for (uint32_t i = 0; i < canvas::kPlaneSlots; ++i)
    assert(canvas::TranslatePlanePage(&bridge, 0x3000 + i) == windows[i]);
  // Neighbours and window pages are never translated again.
  assert(canvas::TranslatePlanePage(&bridge, 0x2FFF) == 0x2FFF);
  assert(canvas::TranslatePlanePage(&bridge, windows[0]) == windows[0]);
  assert(canvas::ReleasePlane(bridge, 0x3004) && !canvas::ReleasePlane(bridge, 0x3004));
  assert(!canvas::ReleasePlane(bridge, 0));
  assert(canvas::TranslatePlanePage(&bridge, 0x3004) == 0x3004);
  assert(canvas::RegisterPlane(bridge, c, 0x5000) == windows[4] && bridge.active == canvas::kPlaneSlots);
  canvas::PlaneBridge unused;
  assert(!canvas::RegisterPlane(unused, NativeCanvas{}, 0x3000) && !unused.active);
}

void ResolvePeriod() {
  // Header, OpCapability, two constants, the period, a string-like operand.
  const std::vector<uint32_t> good{0x07230203, 0x10000, 0, 9, 0, 2u << 16 | 17, 1,
                                   4u << 16 | 43, 1, 2, 80, 4u << 16 | 43, 1, 3, 2621440,
                                   3u << 16 | 5, 2621440, 0};
  auto code = good;
  assert(canvas::PatchResolvePeriod(code.data(), code.size(), 16384));
  assert(code[14] == 16384 * 1280);
  code[14] = good[14];
  assert(code == good);  // nothing else changes
  auto missing = good; missing[14] = 5;
  auto twice = good; twice[10] = 2621440;
  auto broken = good; broken[5] = 0;
  auto truncated = good; truncated.pop_back();
  for (auto* bad : {&missing, &twice, &broken, &truncated})
    assert(!canvas::PatchResolvePeriod(bad->data(), bad->size(), 4096));
}
}  // namespace

int main() {
  Presets();
  Surfaces();
  Disabled();
  Planes();
  ResolvePeriod();
  std::cout << "PASS one band per preset, surface placement, target and copy sizes, GPU-only planes, original policy when disabled\n";
}
