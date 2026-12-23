// Native guest canvas policy shared by the game host and the GPU plugin.
// One EDRAM band per frame and GPU-only planes outside guest RAM.
// Project work: djultra64.
#pragma once
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace fnr3::port::canvas {

// The Xenos has 2048 tiles of 80x16 32-bit samples. The host has no such limit:
// only the address space of the ownership map grows, the bases keep the 16 bits
// available below the format field of RB_COLOR_INFO and RB_DEPTH_INFO.
inline constexpr uint32_t kRetailEdramTiles = 2048;
inline constexpr uint32_t kNativeEdramTiles = 65536;
inline constexpr uint32_t kTileWidth = 80, kTileHeight = 16;
inline constexpr uint32_t kGuestPhysicalBytes = 512u << 20;
// Largest address reachable by the shared memory containers of the plugin.
inline constexpr uint32_t kMaxPhysicalBytes = 1024u << 20;
inline constexpr uint32_t kPlaneGranularity = 1u << 20;
// Two front buffers and six post-process planes, plus slack for a layout
// change that creates the new set before releasing the old one.
inline constexpr uint32_t kPlaneSlots = 12;
// Guest memory kept behind each plane, only to own a unique physical page.
inline constexpr uint32_t kPlaneHandleBytes = 4096;

constexpr uint32_t Align(uint32_t value, uint32_t alignment) {
  return (value + alignment - 1) / alignment * alignment;
}
constexpr uint32_t PowerOfTwoCeil(uint32_t value) {
  uint32_t result = 1;
  while (result < value) result <<= 1;
  return result;
}

struct NativeCanvas {
  // Zero for the original 2048-tile, 512 MiB behavior.
  uint32_t width = 0, height = 0;

  constexpr bool Enabled() const { return width && height; }
  constexpr bool Valid() const {
    return Enabled() && !(width % 32) && !(height % 8) && width <= 3840 && height <= 2176;
  }
  // BeginTiling clears rectangles rounded to 32 rows.
  constexpr uint32_t SurfaceHeight() const { return Align(height, 32); }
  constexpr uint32_t PitchTiles() const { return (width + kTileWidth - 1) / kTileWidth; }
  // samples_y: 1 without antialiasing, 2 for 2x and 4x.
  constexpr uint32_t Rows(uint32_t samples_y) const {
    return (SurfaceHeight() * samples_y + kTileHeight - 1) / kTileHeight;
  }
  // One 32bpp 2x surface covering the whole canvas.
  constexpr uint32_t SurfaceTiles() const { return PitchTiles() * Rows(2); }
  constexpr uint32_t EdramTiles() const {
    return Enabled() ? kNativeEdramTiles : kRetailEdramTiles;
  }
  // The scene owns two color surfaces and the depth surface. Temporary ones get
  // the size of the whole original EDRAM behind them, and those that never fit
  // it, such as a full canvas video, a region of one scene surface.
  constexpr uint32_t TemporaryTile() const { return 3 * SurfaceTiles(); }
  constexpr uint32_t LargeTemporaryTile() const { return TemporaryTile() + kRetailEdramTiles; }
  constexpr uint32_t GuestTileLimit() const {
    return Enabled() ? LargeTemporaryTile() + SurfaceTiles() : kRetailEdramTiles;
  }
  // With host render targets the EDRAM buffer only carries a copy between two
  // consecutive passes, so it needs one surface rather than the address space.
  constexpr uint32_t EdramBufferTiles() const {
    return Enabled() ? std::max(kRetailEdramTiles, PowerOfTwoCeil(SurfaceTiles()))
                     : kRetailEdramTiles;
  }
  constexpr uint32_t PlaneBytes() const {
    return Enabled() ? Align(Align(width, 32) * SurfaceHeight() * 4, kPlaneGranularity) : 0;
  }
  constexpr uint32_t WindowBytes() const { return PlaneBytes() * kPlaneSlots; }
  constexpr uint32_t PhysicalBytes() const { return kGuestPhysicalBytes + WindowBytes(); }
  constexpr uint32_t PlaneAddress(uint32_t slot) const {
    return kGuestPhysicalBytes + slot * PlaneBytes();
  }
  // Rows of 80x16 tiles of a host render target. The original rule (down to the
  // next 2048-tile period) covers every surface that fits the console; surfaces
  // derived from the canvas may be as tall as it.
  constexpr uint32_t RenderTargetRows(uint32_t pitch_tiles, uint32_t samples_y) const {
    const uint32_t retail = (kRetailEdramTiles + pitch_tiles - 1) / pitch_tiles;
    if (!Enabled()) return retail;
    return std::max(retail, std::min(Rows(samples_y), EdramBufferTiles() / pitch_tiles));
  }
};

// EDRAM tiles of a guest surface, as computed by the title and its driver.
// msaa: 0 none, 1 for 2x, 2 for 4x.
constexpr uint32_t GuestSurfaceTiles(uint32_t width, uint32_t height, uint32_t msaa, bool is_64bpp) {
  const uint32_t pitch = (width * (msaa == 2 ? 2 : 1) + kTileWidth - 1) / kTileWidth;
  return pitch * ((height * (msaa ? 2 : 1) + kTileHeight - 1) / kTileHeight) * (is_64bpp ? 2 : 1);
}

// The title allocates EDRAM with a pointer that returns to tile 0 when a
// surface does not fit, over the surfaces of the scene. It got away with it on
// the console; here it would cost ownership transfers of full canvas targets,
// and a temporary surface destroyed the depth buffer in an earlier 1440p test.
// Nothing overlaps the scene, and the number of distinct bases, thus of host
// render targets, stays bounded.
struct SurfaceCursor {
  uint32_t colors = 0, large = 0;
};
struct SurfacePlacement {
  uint32_t base;     // Where this surface goes.
  uint32_t pointer;  // Value of the title's pointer afterwards.
};
inline SurfacePlacement PlaceSurface(const NativeCanvas& canvas, SurfaceCursor& cursor,
                                     uint32_t pointer, uint32_t tiles, bool scene, bool depth) {
  const uint32_t surface = canvas.SurfaceTiles(), temporary = canvas.TemporaryTile();
  if (scene) return {depth ? surface : cursor.colors++ % 2 * 2 * surface, pointer};
  if (tiles <= kRetailEdramTiles) {
    if (pointer < temporary || pointer + tiles > canvas.LargeTemporaryTile()) pointer = temporary;
    return {pointer, pointer + tiles};
  }
  if (cursor.large + tiles > surface) cursor.large = 0;
  const uint32_t base = canvas.LargeTemporaryTile() + cursor.large;
  cursor.large += tiles;
  return {base, pointer};
}

static_assert(!NativeCanvas{}.Enabled() && NativeCanvas{}.EdramTiles() == 2048 &&
              NativeCanvas{}.PhysicalBytes() == kGuestPhysicalBytes);
static_assert(NativeCanvas{3840, 2160}.GuestTileLimit() <= kNativeEdramTiles);
static_assert(NativeCanvas{3840, 2160}.PhysicalBytes() <= kMaxPhysicalBytes);

// The precompiled resolve shaders wrap the EDRAM address, in 32-bit samples, at
// the end of the 2048 tiles. Replaces that single OpConstant in a SPIR-V copy.
inline bool PatchResolvePeriod(uint32_t* code, size_t words, uint32_t buffer_tiles) {
  constexpr uint32_t kOpConstant = 43, kHeaderWords = 5;
  constexpr uint32_t kSamplesPerTile = kTileWidth * kTileHeight;
  uint32_t* period = nullptr;
  for (size_t i = kHeaderWords; i < words;) {
    const uint32_t length = code[i] >> 16;
    if (!length || length > words - i) return false;
    if ((code[i] & 0xFFFF) == kOpConstant && length == 4 &&
        code[i + 3] == kRetailEdramTiles * kSamplesPerTile) {
      if (period) return false;
      period = &code[i + 3];
    }
    i += length;
  }
  if (!period) return false;
  *period = buffer_tiles * kSamplesPerTile;
  return true;
}

// Host to plugin table: physical page of a plane's handle -> physical page in
// the window above guest RAM. Written by the guest thread owning the layout,
// read by the command processor.
inline constexpr uint32_t kPlaneBridgeVersion = 1;
struct PlaneBridge {
  uint32_t version = kPlaneBridgeVersion;
  std::atomic<uint32_t> active{0};
  // handle page << 32 | window page, 0 if free.
  std::atomic<uint64_t> slots[kPlaneSlots]{};
};
// Same conversion as the guest driver: the 4 KiB heap starts one page later.
constexpr uint32_t PhysicalPage(uint32_t guest_address) {
  return ((guest_address & 0x1FFFFFFF) + (((guest_address >> 20) + 512) & 0x1000)) >> 12;
}
// Returns the window page, or 0 if every slot is in use.
inline uint32_t RegisterPlane(PlaneBridge& bridge, const NativeCanvas& canvas, uint32_t page) {
  if (!canvas.Enabled() || !page) return 0;
  for (uint32_t i = 0; i < kPlaneSlots; ++i) {
    if (bridge.slots[i].load(std::memory_order_relaxed)) continue;
    const uint32_t window = canvas.PlaneAddress(i) >> 12;
    bridge.slots[i].store(uint64_t(page) << 32 | window, std::memory_order_release);
    bridge.active.fetch_add(1, std::memory_order_release);
    return window;
  }
  return 0;
}
inline bool ReleasePlane(PlaneBridge& bridge, uint32_t page) {
  for (auto& slot : bridge.slots) {
    if (!page || uint32_t(slot.load(std::memory_order_relaxed) >> 32) != page) continue;
    slot.store(0, std::memory_order_release);
    bridge.active.fetch_sub(1, std::memory_order_release);
    return true;
  }
  return false;
}
// Only complete handle pages are translated: the front of a plane is always at
// the page the guest allocator returned.
inline uint32_t TranslatePlanePage(const PlaneBridge* bridge, uint32_t page) {
  if (!bridge || !page || !bridge->active.load(std::memory_order_acquire)) return page;
  for (const auto& slot : bridge->slots) {
    const uint64_t value = slot.load(std::memory_order_acquire);
    if (uint32_t(value >> 32) == page && value) return uint32_t(value);
  }
  return page;
}

}  // namespace fnr3::port::canvas

namespace rex::graphics {
// Plugin only: read once from fnr3_canvas_width and fnr3_canvas_height.
const fnr3::port::canvas::NativeCanvas& FNR3NativeCanvas();
}  // namespace rex::graphics

// The host exports extern "C" PlaneBridge* Fnr3GetPlaneBridge().
#if defined(_WIN32)
#define FNR3_PLANE_BRIDGE_EXPORT __declspec(dllexport)
#else
#define FNR3_PLANE_BRIDGE_EXPORT __attribute__((visibility("default")))
#endif
