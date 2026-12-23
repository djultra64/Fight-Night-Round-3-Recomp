# Known issues — 1.0.10

RecompLauncher keeps its own copy and saves under `recompdata`. Back up standalone saves before [moving a profile](installation.md#recomplauncher). If an older launcher asks for Python, extract the complete current download to a new directory and update any shortcuts to use its launcher.

The game caps Vulkan presentation at the selected 30 or 60 FPS. Version 1.0.10 was tested on a 120 Hz display on Linux with variable refresh rate off, and on a 60 Hz display on Windows; other refresh rates and variable refresh rate are untested. Intros retain their stock 30 FPS cadence, crowd animation uses fractional advancement, and replay updates use elapsed time to preserve slow motion. Complete game compatibility and uninterrupted play are not guaranteed.

| Area | Current limitation |
| --- | --- |
| Fights and loading | Intermittent loading stalls and crashes remain under investigation. Compatibility can vary between matchups and game modes. |
| Career / CREATE CHAMP | Full career testing is ongoing. Changing hair, color or facial hair and switching boxer previews can cause stutters even with a warm cache. |
| Audio | Silence, interrupted playback and audio-related loading problems can occur. |
| Text | Save/load text can disappear intermittently. |
| Performance | A steady 60 FPS requires enough CPU/GPU headroom. Higher resolutions increase GPU cost. Frame times can spike at profile load, ring entry and the start and end of the corner break. |
| 2160p on modest graphics cards | 2160p has four times the pixels of 1080p. An RTX 2060 draws about 42 images per second in fights at 2160p and 60 at 1080p. Choose a lower preset for 60 FPS. |
| Startup without Vulkan sparse residency | On a graphics card or driver without it, the game can close while it opens because it needs one large block of video memory. Choose 720p, which needs the least. See [troubleshooting](troubleshooting.md#it-stops-at-startup-after-choosing-a-high-resolution). |
| Fights below 60 FPS | The round clock and boxers keep their real speed, measured at about 42 images per second, but some images advance one step and others two, so movement looks less even. An image can carry two steps at most, so by design fights slow down below 30 images per second. |
| Shader/pipeline compilation | Persistent caches, parallel compilation and cached complete-pipeline prewarming reduce repeat work. Previously unseen content can still compile during play and cause frame-time spikes. |
| Cuts/healing | Close-up hand movement can slow down. High-resolution crashes, knockouts and manual cut treatment still need wider testing. |
| Controllers | Automatic family identification can be ambiguous. Use manual selection and optional action bindings if prompts or controls do not match your device. |

## Graphics and timing

The four presets, 720p, 1080p, 1440p and 2160p, use native game canvases without draw scaling. The 900p and 1800p presets of earlier versions are replaced by 1080p and 2160p at the first launch, with a notice; the previous settings file is kept as `port-settings.before-native-canvas.toml`. Original MSAA is read-only.

The production target uses phase-specific native timing. 60 FPS is the highest setting; there is no 120 FPS mode. Earlier simple frame-rate unlocks, interpolated presentation experiments and the alternative native renderer are outside this release. Display presentation counters alone do not establish correct game timing or smooth frame pacing. Disable external frame caps and injected overlays when troubleshooting timing or rendering issues. See the [presentation measurements](../research/1.0.6-presentacion.md) for the Windows and Linux test conditions and results. The Steam Game Mode counter remains unverified.

See [troubleshooting](troubleshooting.md) for startup, settings and controller issues.
