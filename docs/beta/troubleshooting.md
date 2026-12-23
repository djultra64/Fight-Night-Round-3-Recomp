# Troubleshooting

## Unsupported game edition

Use the supported USA Xbox 360 release: title ID `454107DE`, media ID `022202E5`. The manifest in `config/input-manifest.json` records exact ISO/XEX hashes. A matching title alone is insufficient. Do not bypass the hash checks or mix files from different releases.

The extracted data directory must contain `default.xex` and the game's original directory structure. Pass an absolute path with `--game-data-root`; quote paths containing spaces.

## Setup reports an existing installation or lock

Setup does not overwrite an unrelated destination. Select the existing verified extraction or use a separate installation directory. Failed extraction normally cleans its own temporary stage and lock. If a crash leaves `.install.lock`, verify that no installation is still running before removing only that stale lock and retrying. Do not delete original data or user saves to bypass an installation error.

## The game will not start

Run the launcher from a terminal and retain the error. Verify that `fnr3-launcher.exe` (Windows) or `fnr3-launcher` (Linux) is beside the launch script. If asked for Python, check that your shortcut points to the current version. Verify your game data against the installation guide. On Linux, check the Vulkan driver, X11 or Wayland, and required system libraries. On Windows, check the Vulkan graphics driver and use Windows 10 or 11 x64. The packaged Linux binary requires glibc 2.38+ and libstdc++ with GLIBCXX_3.4.32 (GCC 13.2) or newer. A missing GLIBC/GLIBCXX symbol usually means the distribution is too old for that binary; use a compatible system or build from source. The build records list runtime dependencies; the package does not replace your graphics driver.

Use `--prepare-only` to isolate original-data verification and local frontend/glyph generation from game startup. If generated overrides are stale, rerun the launcher with `--regenerate-assets`. Keep your original game data intact.

### It stops at startup after choosing a high resolution

The game normally reserves video memory only for the parts it uses. This needs Vulkan sparse memory (`sparseResidencyBuffer`). A graphics card or driver without it must provide one block for the whole range at startup: 560 MiB at 720p, 608 MiB at 1080p, 692 MiB at 1440p and 896 MiB at 2160p. If that block is not available, the game closes before the first image and does not switch to another preset by itself. It is more likely at 2160p, also when an update replaced a saved 1800p with 2160p. `runtime.log` then contains `Failed to initialize shared memory` after one of these lines:

- `Shared memory: Failed to create the 896 MB Vulkan buffer`
- `Shared memory: Failed to allocate 896 MB of memory for the Vulkan buffer`

Choose 720p, which needs the smallest block, on the game's RecompLauncher page. Without RecompLauncher, close the game, open `port-settings.toml` in the user-data folder below and set `fnr3_resolution = "720p"`. If 720p opens, you can try 1080p. Close other programs that use video memory if 720p fails too. `vulkaninfo` lists `sparseResidencyBuffer` among the device features. Leave `vulkan_sparse_shared_memory` at its default, `true`.

The same early exit happens with `render_target_path_vulkan` set to `fsi`, which cannot draw a native canvas. Remove that option.

## Settings do not persist or restart

Choose **SAVE** or **SAVE AND RESTART**. Returning from the page without saving discards pending changes. Graphics changes require a restart. Start through the supplied launcher; it handles the game's restart request.

The Linux defaults are `$XDG_DATA_HOME/fnr3` (otherwise `~/.local/share/fnr3`) for user data and `$XDG_CACHE_HOME/fnr3` (otherwise `~/.cache/fnr3`) for cache. Windows defaults are `%LOCALAPPDATA%\fnr3\user` and `%LOCALAPPDATA%\fnr3\cache`. Configuration is `port-settings.toml`. Starting with 1.0.3, every launch attempt has its own `logs/<session>/attempt-XX/runtime.log` and `attempt.json` under the user-data directory; 1.0.2 and older use `runtime.log`. Custom `--user-data-root` and `--cache-root` override these defaults. Back up saves before experimenting with user files.

## Performance or timing looks wrong

Start with 720p. The game uses native 60 FPS gameplay while keeping intros at their stock 30 FPS cadence and preserving replay slow motion. The Vulkan renderer supports Mailbox/VSync presentation when available. Disable external frame caps and injected overlays while reproducing the issue. Every preset uses a native canvas. 1440p has 1.8 times and 2160p four times the pixels of 1080p, so they cost much more GPU time and memory. If a preset is too heavy after an update replaced 900p or 1800p, choose a lower one in GRAPHICS. Below 60 images per second, fights keep their real speed but movement looks less even. We measured this at about 42 images per second. If fights run in slow motion, choose a lower preset: an image can carry two steps at most, so by design speed drops below 30 images per second. The `Play` lines of `runtime.log` give the FPS and speed of every round. A steady 60 FPS needs enough CPU/GPU headroom. Persistent caches and cached complete-pipeline prewarming reduce repeat compilation work; previously unseen content can still cause frame-time spikes. Higher presentation counts alone do not establish correct gameplay speed or smooth pacing. FXAA and texture filtering are available in GRAPHICS; original MSAA is read-only.

### Turn off a timing change

Version 1.0.10 turns on four timing changes. Turn one off only to compare, or if we ask you to for a bug report.

| Option | What it does | To turn it off |
| --- | --- | --- |
| `fnr3_late_frame_release` | Shows a late frame at once instead of waiting for the next display interval. Without it, a computer that cannot reach 60 FPS drops to 30. | `false` |
| `fnr3_real_time_steps` | Keeps fights at their real speed below 60 FPS. | `false` |
| `fnr3_guest_queue_frames` | How many images can wait for the graphics card. | `3` (the default is `2`) |
| `fnr3_fence_wait` (Linux only) | Sleeps while waiting for the graphics card. | `false` |

For one launch, add the option after two separate dashes:

```sh
./launch.sh -- --fnr3_late_frame_release=false
```

```powershell
.\launch.cmd -- --fnr3_late_frame_release=false
```

To keep it, close the game and add a line such as `fnr3_late_frame_release = false` at the top of `port-settings.toml`. Saving in the game's GRAPHICS page removes the line. The `Pacing` line of `runtime.log` shows the four values that the game used.

## Wrong controller prompt

Select the appropriate controller family in GRAPHICS if automatic identification is ambiguous. Check optional action remaps and compare the physical position with the [layout table](controls.md). Report both the displayed prompt and the action actually performed.

## Reporting a bug

Include release version, OS, CPU/GPU and driver, controller/connection, graphics settings, matchup or menu sequence, expected behavior and what happened. Include whether it reproduces without overlays. Every launch leaves a short `runtime.log` without extra options: version and package digest, system, graphics card and driver, presentation mode, displays, options, timing options, the pace of each stretch of play (FPS, slowest 1%, frame time percentiles and late frames), how the game ended and its first error. Attach that file and the `attempt.json` beside it when reporting slow gameplay or a crash. Starting with 1.0.3, pass `--diagnostics` to the launcher for detailed startup logging and best-effort Windows crash dumps. A handled guest exception does not generate a dump; forced termination or a hung driver may prevent one. The launcher preserves each attempt and only restarts after an explicit SAVE AND RESTART request. `--log_level=info` remains supported, and an explicit log level takes precedence over the diagnostic default. These files remain local until you share them. When the game closes, the launcher replaces your home folder and account name in both files; review them anyway before sharing, especially after a power loss or if the launcher itself was closed. Do not upload your ISO, XEX, assets, saves containing private information, generated PowerPC sources or game-derived diagnostic dumps.
