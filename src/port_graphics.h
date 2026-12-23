// Original-rate resolution port policy. Project work: djultra64.
#pragma once
#include "port_native_canvas.h"
#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
namespace fnr3::port {
// Every preset is the exact guest canvas; the draw scale is always 1.
struct Resolution {
  std::string_view id;
  unsigned width, height;
  // Eight padded 32-bit planes grow with the canvas. Keep the original
  // allocator margin, rounding up to MiB. Coarser rounding takes unused memory
  // from the asset heap when root growth reaches its cap.
  constexpr unsigned ExtraPlaneMiB() const {
    const uint64_t original = uint64_t(1280) * 736 * 32;
    const uint64_t required = uint64_t(width) * ((height + 31u) & ~31u) * 32;
    return required <= original ? 0u :
        unsigned((required - original + (1u << 20) - 1) / (1u << 20));
  }
  // Bands of the original layout: 2x MSAA, two colors and a depth surface in
  // 2048 tiles, band heights rounded to 32 rows.
  constexpr unsigned ConsoleBands() const {
    unsigned bands = 1;
    for (;; ++bands) {
      const canvas::NativeCanvas band{width, (height / bands + 7) / 8 * 8};
      if (3 * band.SurfaceTiles() <= canvas::kRetailEdramTiles) return bands;
    }
  }
};
// The engine stores eight band rectangles; the ninth overwrites its scene state.
inline constexpr unsigned kEngineBandRects = 8;
inline constexpr auto Resolutions() {
  return std::array{Resolution{"720p", 1280, 720}, Resolution{"1080p", 1920, 1080},
                    Resolution{"1440p", 2560, 1440}, Resolution{"2160p", 3840, 2160}};
}
// 900p and 1800p were the intermediate presets up to 1.0.9. Each becomes the
// closest native preset by linear ratio, 1.2 up against 1.25 down, so nobody
// loses resolution.
inline constexpr std::array<std::pair<std::string_view, std::string_view>, 2> kRetiredResolutions{{
    {"900p", "1080p"}, {"1800p", "2160p"}}};
inline constexpr std::string_view NativePreset(std::string_view id) {
  for (const auto& [retired, native] : kRetiredResolutions)
    if (id == retired) return native;
  return id;
}
// The console layout remains available for comparisons where it fits.
inline constexpr canvas::NativeCanvas SingleBandCanvas(const Resolution& p, bool single_band) {
  return single_band || p.ConsoleBands() > kEngineBandRects
      ? canvas::NativeCanvas{p.width, p.height} : canvas::NativeCanvas{};
}
struct GraphicsSettings {
  std::string resolution = "720p", post_effect = "none", texture_filter = "4x";
  bool fullscreen = false;
  unsigned frame_rate = 60;
  bool single_band = true;
};
using FlagList = std::vector<std::pair<std::string, std::string>>;
inline FlagList GraphicsFlags(const GraphicsSettings &settings) {
  if(settings.frame_rate!=30 && settings.frame_rate!=60)
    throw std::invalid_argument("Unsupported port frame rate");
  const Resolution *selected = nullptr;
  const auto resolutions = Resolutions();
  for (const auto &p : resolutions)
    if (p.id == settings.resolution)
      selected = &p;
  if (!selected)
    throw std::invalid_argument("Unsupported port resolution");
  if (settings.post_effect != "none" && settings.post_effect != "fxaa" &&
      settings.post_effect != "fxaa_extreme")
    throw std::invalid_argument("Unsupported port post effect");
  constexpr std::array<std::pair<std::string_view, int>, 6> filters = {
      {{"original", -1},
       {"1x", 1},
       {"2x", 2},
       {"4x", 3},
       {"8x", 4},
       {"16x", 5}}};
  int filter = -2;
  for (const auto &[name, value] : filters)
    if (name == settings.texture_filter)
      filter = value;
  if (filter == -2)
    throw std::invalid_argument("Unsupported port texture filter");
  const auto canvas = SingleBandCanvas(*selected, settings.single_band);
  FlagList flags = {{"fnr3_native60_beta", settings.frame_rate==60?"true":"false"},
          // Schedule host paints on the UI thread, outside the graphics queue.
          {"host_present_from_non_ui_thread", "false"},
          {"fnr3_present_fps", std::to_string(settings.frame_rate)},
          {"fullscreen", settings.fullscreen ? "true" : "false"},
          {"resolution_scale", "1"},
          {"draw_resolution_scale_x", "1"},
          {"draw_resolution_scale_y", "1"},
          {"fnr3_canvas_width", std::to_string(canvas.width)},
          {"fnr3_canvas_height", std::to_string(canvas.height)},
          {"window_width", std::to_string(selected->width)},
          {"window_height", std::to_string(selected->height)},
          {"window_size_in_pixels", "true"},
    {"vulkan_complete_draws", "true"},
    {"shader_preload_blocking", "false"},
          {"swap_post_effect", settings.post_effect},
          {"anisotropic_override", std::to_string(filter)},
          {"store_shaders", "true"},
          {"vsync", "true"},
          {"vulkan_allow_present_mode_mailbox", "true"},
          {"vulkan_allow_present_mode_immediate", "false"},
          {"vulkan_allow_present_mode_fifo_relaxed", "false"}};
  // The eight planes also live in the host texture cache. The SDK limits, 384
  // and 768 MiB, were set for the 720p canvas; without this room the planes of
  // the larger ones would evict game textures.
  if (const unsigned planes = canvas.Enabled() ? selected->ExtraPlaneMiB() : 0) {
    flags.push_back({"texture_cache_memory_limit_soft", std::to_string(384 + planes)});
    flags.push_back({"texture_cache_memory_limit_hard", std::to_string(768 + planes)});
  }
  return flags;
}
// Preserve the accepted audio/input runtime behavior in standalone packages;
// these repaired SDK switches default off for other games.
inline FlagList StableRuntimeFlags() {
  return {{"fnr3_audio_frame_pacing","true"},
          {"fnr3_xma_no_lookahead","true"},
          {"fnr3_xmp_no_delay","false"},
          {"fnr3_direct_resolve","false"},
          {"input_backend","sdl"}, {"mnk_mode","true"}};
}
// Called after GPU plugin registration, before creating its device/caches.
void ApplyGraphicsSettings();
} // namespace fnr3::port
