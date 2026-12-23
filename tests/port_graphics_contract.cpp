// Port graphics policy regression. Project work: djultra64.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "port_graphics.h"
#include <cassert>
#include <iostream>
#include <map>
using namespace fnr3::port;
int main() {
  auto runtime = StableRuntimeFlags();
  std::map<std::string,std::string> required(runtime.begin(),runtime.end());
  assert(required.at("fnr3_audio_frame_pacing")=="true");
  assert(required.at("fnr3_xma_no_lookahead")=="true");
  assert(required.at("fnr3_xmp_no_delay")=="false");
  assert(required.at("input_backend")=="sdl");
  assert(required.at("mnk_mode")=="true");
  auto defaults = GraphicsFlags({});
  std::map<std::string, std::string> flags(defaults.begin(), defaults.end());
  assert(flags.at("window_width") == "1280");
  assert(flags.contains("window_size_in_pixels") && flags.at("window_size_in_pixels") == "true");
  assert(flags.contains("fnr3_native60_beta") && flags.at("fnr3_native60_beta")=="true");
  GraphicsSettings thirty;thirty.frame_rate=30;auto f30=GraphicsFlags(thirty);
  std::map<std::string,std::string> map30(f30.begin(),f30.end());
  assert(map30.at("fnr3_native60_beta")=="false");
  assert(flags.at("fnr3_present_fps")=="60");
  assert(map30.at("fnr3_present_fps")=="30");
  assert(map30.at("vsync")=="true" && flags.at("vsync")=="true");
  assert(map30.at("host_present_from_non_ui_thread")=="false");
  assert(flags.at("host_present_from_non_ui_thread")=="false");
  thirty.frame_rate=120;bool invalid_rate=false;try{(void)GraphicsFlags(thirty);}catch(const std::invalid_argument&){invalid_rate=true;}assert(invalid_rate);
  assert(flags.at("fullscreen") == "false");
  assert(flags.at("draw_resolution_scale_x") == "1");
  assert(flags.at("vulkan_allow_present_mode_immediate") == "false");
  assert(flags.at("store_shaders") == "true");
  assert(!flags.contains("fnr3_60fps") &&
         !flags.contains("fnr3_visual_interpolation"));
  auto high = GraphicsFlags({"2160p", "fxaa", "16x", true});
  flags = {high.begin(), high.end()};
  assert(flags.at("window_width") == "3840" &&
         flags.at("window_height") == "2160");
  // Every preset draws its own guest canvas; no integer upscaling.
  assert(flags.at("draw_resolution_scale_x") == "1" &&
         flags.at("draw_resolution_scale_y") == "1" &&
         flags.at("resolution_scale") == "1");
  assert(flags.at("fnr3_canvas_width") == "3840" &&
         flags.at("fnr3_canvas_height") == "2160");
  // The SDK takes an enumeration, not the anisotropy multiplier.
  assert(flags.at("anisotropic_override") == "5");
  assert(flags.at("swap_post_effect") == "fxaa");
  assert(flags.at("fullscreen") == "true");
  for (const auto &resolution : Resolutions()) {
    const auto &p = resolution;
    assert(p.width * 9 == p.height * 16);
    const auto list = GraphicsFlags({std::string(p.id), "none", "4x", true});
    flags = {list.begin(), list.end()};
    // The guest canvas, the scale and the window describe the same pixels.
    assert(flags.at("draw_resolution_scale_x") == "1" &&
           flags.at("draw_resolution_scale_y") == "1");
    assert(flags.at("fnr3_canvas_width") == std::to_string(p.width) &&
           flags.at("fnr3_canvas_height") == std::to_string(p.height));
    assert(flags.at("window_width") == std::to_string(p.width) &&
           flags.at("window_height") == std::to_string(p.height));
    // The host texture cache keeps its room for game textures.
    const unsigned planes_mib = p.ExtraPlaneMiB();
    assert(flags.contains("texture_cache_memory_limit_soft") == (planes_mib != 0));
    if (planes_mib)
      assert(flags.at("texture_cache_memory_limit_soft") == std::to_string(384 + planes_mib) &&
             flags.at("texture_cache_memory_limit_hard") == std::to_string(768 + planes_mib));
    // The console layout is selectable only where its bands fit the engine.
    GraphicsSettings console{std::string(p.id)};
    console.single_band = false;
    const auto console_list = GraphicsFlags(console);
    flags = {console_list.begin(), console_list.end()};
    const bool fits = p.ConsoleBands() <= kEngineBandRects;
    assert(fits == (p.height <= 1080));
    assert(flags.at("fnr3_canvas_width") == (fits ? "0" : std::to_string(p.width)));
    assert(flags.at("fnr3_canvas_height") == (fits ? "0" : std::to_string(p.height)));
    assert(flags.contains("texture_cache_memory_limit_soft") == !fits);
    // Keep all eight padded planes and the original pool margin, without
    // taking whole unused 16 MiB blocks from the asset allocator.
    constexpr uint64_t mib = uint64_t{1} << 20;
    constexpr uint64_t stock_planes = uint64_t{1280} * 736 * 32;
    const uint64_t planes = uint64_t{p.width} * ((p.height + 31u) & ~31u) * 32;
    const uint64_t growth = planes > stock_planes ? planes - stock_planes : 0;
    const uint64_t reservation = uint64_t{p.ExtraPlaneMiB()} * mib;
    assert(reservation >= growth);
    assert(reservation - growth < mib);
  }
  // Exactly the four native presets, with the bands each had on the console.
  constexpr auto presets = Resolutions();
  static_assert(presets.size() == 4);
  assert(presets[0].id == "720p" && presets[0].width == 1280 && presets[0].height == 720);
  assert(presets[1].id == "1080p" && presets[1].width == 1920 && presets[1].height == 1080);
  assert(presets[2].id == "1440p" && presets[2].width == 2560 && presets[2].height == 1440);
  assert(presets[3].id == "2160p" && presets[3].width == 3840 && presets[3].height == 2160);
  assert(presets[0].ConsoleBands() == 3 && presets[1].ConsoleBands() == 5 &&
         presets[2].ConsoleBands() == 9 && presets[3].ConsoleBands() == 23);
  // Retired presets are replaced before this policy and never accepted by it.
  assert(NativePreset("900p") == "1080p" && NativePreset("1800p") == "2160p");
  for (const auto &p : presets) assert(NativePreset(p.id) == p.id);
  unsigned rejected = 0;
  for (auto bad : {GraphicsSettings{"1080p;quit", "none", "4x"},
                   GraphicsSettings{"900p", "none", "4x"},
                   GraphicsSettings{"1800p", "none", "4x"},
                   GraphicsSettings{"720p", "taa", "4x"},
                   GraphicsSettings{"720p", "none", "64x"}}) {
    try {
      (void)GraphicsFlags(bad);
    } catch (const std::invalid_argument &) {
      ++rejected;
    }
  }
  assert(rejected == 5);
  std::cout << "PASS unified resolution, bounded quality, SDK enum mapping and "
               "original-rate policy\n";
}
