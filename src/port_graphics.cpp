// Unified port settings, separate from guest simulation. Work: djultra64.
#include "port_graphics.h"
#include <rex/cvar.h>
#include <rex/logging.h>
// 900p and 1800p are only accepted to be replaced by ApplyGraphicsSettings.
// Rejecting them here would silently fall back to 720p.
REXCVAR_DEFINE_STRING(fnr3_resolution, "720p", "Port/Video", "Resolution")
    .allowed({"720p", "1080p", "1440p", "2160p", "900p", "1800p"})
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_BOOL(fnr3_single_band, true, "Port/Video",
                    "Render the native canvas in one EDRAM band; false restores the console "
                    "bands at 720p and 1080p for comparisons")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_STRING(fnr3_fxaa, "none", "Port/Video", "FXAA")
    .allowed({"none", "fxaa", "fxaa_extreme"})
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_STRING(fnr3_texture_filter, "4x", "Port/Video",
                      "Texture filtering")
    .allowed({"original", "1x", "2x", "4x", "8x", "16x"})
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_BOOL(fnr3_fullscreen, false, "Port/Video", "Fullscreen")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_STRING(fnr3_frame_rate, "60", "Port/Video", "Frame rate")
    .allowed({"30", "60"})
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
namespace fnr3::port {
void ApplyGraphicsSettings() {
  const std::string requested = REXCVAR_GET(fnr3_resolution);
  if (const std::string native{NativePreset(requested)}; native != requested) {
    REXLOG_WARN("FNR3: preset {} was retired; using the native {} canvas", requested, native);
    if (!rex::cvar::SetFlagByName("fnr3_resolution", native))
      throw std::runtime_error("Cannot replace retired resolution preset");
  }
  const GraphicsSettings settings{REXCVAR_GET(fnr3_resolution),
                                  REXCVAR_GET(fnr3_fxaa),
                                  REXCVAR_GET(fnr3_texture_filter),
                                  REXCVAR_GET(fnr3_fullscreen),
                                  REXCVAR_GET(fnr3_frame_rate)=="30"?30u:60u,
                                  REXCVAR_GET(fnr3_single_band)};
  auto flags = GraphicsFlags(settings);
  if(rex::cvar::GetFlagByName("fnr3_texture_bake_readback_abi")!="1")
    throw std::runtime_error("Missing selective texture bake readback capability");
  const auto runtime_flags = StableRuntimeFlags();
  flags.insert(flags.end(),runtime_flags.begin(),runtime_flags.end());
  // Preflight before changing anything. An incompatible SDK must not silently
  // start with only half of a resolution/presentation preset applied.
  for (const auto &[name, value] : flags)
    if (!rex::cvar::GetFlagInfo(name))
      throw std::runtime_error("Missing port graphics capability: " + name);
  for (const auto &[name, value] : flags)
    if (!rex::cvar::SetFlagByName(name, value))
      throw std::runtime_error("Rejected port graphics setting: " + name);
  REXLOG_INFO("FNR3: physical window {}x{}, internal scale {}x{}, complete draws {}, blocking preload {}",
              rex::cvar::GetFlagByName("window_width"), rex::cvar::GetFlagByName("window_height"),
              rex::cvar::GetFlagByName("draw_resolution_scale_x"), rex::cvar::GetFlagByName("draw_resolution_scale_y"),
              rex::cvar::GetFlagByName("vulkan_complete_draws"), rex::cvar::GetFlagByName("shader_preload_blocking"));
  REXLOG_INFO("FNR3: single band canvas {}x{} (0x0: console bands)",
              rex::cvar::GetFlagByName("fnr3_canvas_width"),
              rex::cvar::GetFlagByName("fnr3_canvas_height"));
  const FlagList keyboard_defaults={{"keybind_a","Space"},{"keybind_b","Backspace"},
    {"keybind_start","Return"},{"keybind_dpad_up","Up"},{"keybind_dpad_down","Down"},
    {"keybind_dpad_left","Left"},{"keybind_dpad_right","Right"}};
  for(const auto& [name,value]:keyboard_defaults)
    if(rex::cvar::GetFlagSource(name)==rex::cvar::Source::kDefault)
      if(!rex::cvar::SetFlagByName(name,value))throw std::runtime_error("Missing keyboard input capability: "+name);
  REXLOG_INFO("FNR3: presentation limit {} FPS, guest vsync {}",
              rex::cvar::GetFlagByName("fnr3_present_fps"), rex::cvar::GetFlagByName("vsync"));
  REXLOG_INFO("FNR3: graphics settings, resolution {}, FXAA {}, filtering {}, gameplay {} FPS",
              settings.resolution, settings.post_effect,
              settings.texture_filter,settings.frame_rate);
}
} // namespace fnr3::port
