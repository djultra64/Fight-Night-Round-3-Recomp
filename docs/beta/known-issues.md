# Known issues — 1.0.9

RecompLauncher keeps its own copy and saves under `recompdata`. Back up standalone saves before [moving a profile](installation.md#recomplauncher). If an older launcher asks for Python, extract the complete current download to a new directory and update any shortcuts to use its launcher.

The game caps Vulkan presentation at the selected 30 or 60 FPS. A high-refresh display can keep its usual refresh rate. Intros retain their stock 30 FPS cadence, crowd animation uses fractional advancement, and replay updates use elapsed time to preserve slow motion. Complete game compatibility and uninterrupted play are not guaranteed.

| Area | Current limitation |
| --- | --- |
| Fights and loading | Intermittent loading stalls and crashes remain under investigation. Compatibility can vary between matchups and game modes. |
| Career / CREATE CHAMP | Full career testing is ongoing. Changing hair, color or facial hair and switching boxer previews can cause stutters even with a warm cache. |
| Audio | Silence, interrupted playback and audio-related loading problems can occur. |
| Text | Save/load text can disappear intermittently. |
| Performance | A steady 60 FPS requires enough CPU/GPU headroom. Higher resolutions increase GPU cost. Frame times can spike at profile load, ring entry and the start of the corner break. |
| Shader/pipeline compilation | Persistent caches, parallel compilation and cached complete-pipeline prewarming reduce repeat work. Previously unseen content can still compile during play and cause frame-time spikes. |
| Cuts/healing | Close-up hand movement can slow down. High-resolution crashes, knockouts and manual cut treatment still need wider testing. |
| Controllers | Automatic family identification can be ambiguous. Use manual selection and optional action bindings if prompts or controls do not match your device. |

## Graphics and timing

The 720p, 900p and 1080p presets use native game canvases. The 1440p and 2160p presets use a 720p canvas with 2× and 3× draw scaling, respectively. The 1800p preset uses a 900p canvas with 2× draw scaling. Original MSAA is read-only.

The production target uses phase-specific native timing. Earlier simple frame-rate unlocks, interpolated presentation experiments and the alternative native renderer are outside this release. Display presentation counters alone do not establish correct game timing or smooth frame pacing. Disable external frame caps and injected overlays when troubleshooting timing or rendering issues. See the [presentation measurements](../research/1.0.6-presentacion.md) for the Windows and Linux test conditions and results. The Steam Game Mode counter remains unverified.

See [troubleshooting](troubleshooting.md) for startup, settings and controller issues.
