# Troubleshooting

## Unsupported game edition

Use the supported USA Xbox 360 release: title ID `454107DE`, media ID `022202E5`. The manifest in `config/input-manifest.json` records exact ISO/XEX hashes. A matching title alone is insufficient. Do not bypass the hash checks or mix files from different releases.

The extracted data directory must contain `default.xex` and the game's original directory structure. Pass an absolute path with `--game-data-root`; quote paths containing spaces.

## Setup reports an existing installation or lock

Setup does not overwrite an unrelated destination. Select the existing verified extraction or use a separate installation directory. Failed extraction normally cleans its own temporary stage and lock. If a crash leaves `.install.lock`, verify that no installation is still running before removing only that stale lock and retrying. Do not delete original data or user saves to bypass an installation error.

## The game will not start

Run the launcher from a terminal and retain the error. Verify that `fnr3-launcher.exe` (Windows) or `fnr3-launcher` (Linux) is beside the launch script. If asked for Python, check that your shortcut points to the current version. Verify your game data against the installation guide. On Linux, check the Vulkan driver, X11 or Wayland, and required system libraries. On Windows, check the Vulkan graphics driver and use Windows 10 or 11 x64. The packaged Linux binary requires glibc 2.38+ and libstdc++ with GLIBCXX_3.4.32 (GCC 13.2) or newer. A missing GLIBC/GLIBCXX symbol usually means the distribution is too old for that binary; use a compatible system or build from source. The build records list runtime dependencies; the package does not replace your graphics driver.

Use `--prepare-only` to isolate original-data verification and local frontend/glyph generation from game startup. If generated overrides are stale, rerun the launcher with `--regenerate-assets`. Keep your original game data intact.

## Settings do not persist or restart

Choose **SAVE** or **SAVE AND RESTART**. Returning from the page without saving discards pending changes. Graphics changes require a restart. Start through the supplied launcher; it handles the game's restart request.

The Linux defaults are `$XDG_DATA_HOME/fnr3` (otherwise `~/.local/share/fnr3`) for user data and `$XDG_CACHE_HOME/fnr3` (otherwise `~/.cache/fnr3`) for cache. Windows defaults are `%LOCALAPPDATA%\fnr3\user` and `%LOCALAPPDATA%\fnr3\cache`. Configuration is `port-settings.toml`. Starting with 1.0.3, every launch attempt has its own `logs/<session>/attempt-XX/runtime.log` and `attempt.json` under the user-data directory; 1.0.2 and older use `runtime.log`. Custom `--user-data-root` and `--cache-root` override these defaults. Back up saves before experimenting with user files.

## Performance or timing looks wrong

Start with 720p. Version 1.0 uses native 60 FPS gameplay while keeping intros at their stock 30 FPS cadence and preserving replay slow motion. The Vulkan renderer supports Mailbox/VSync presentation when available. Disable external frame caps and injected overlays while reproducing the issue. 720p, 900p and 1080p use native canvases. 1440p and 1800p draw at 2× and 2160p at 3×, so they cost much more GPU time and memory. A steady 60 FPS needs enough CPU/GPU headroom. Persistent caches and cached complete-pipeline prewarming reduce repeat compilation work; previously unseen content can still cause frame-time spikes. Higher presentation counts alone do not establish correct gameplay speed or smooth pacing. FXAA and texture filtering are available in GRAPHICS; original MSAA is read-only.

## Wrong controller prompt

Select the appropriate controller family in GRAPHICS if automatic identification is ambiguous. Check optional action remaps and compare the physical position with the [layout table](controls.md). Report both the displayed prompt and the action actually performed.

## Reporting a bug

Include release version, OS, CPU/GPU and driver, controller/connection, graphics settings, matchup or menu sequence, expected behavior and what happened. Include whether it reproduces without overlays. Starting with 1.0.3, pass `--diagnostics` to the launcher for detailed startup logging and best-effort Windows crash dumps. A handled guest exception does not generate a dump; forced termination or a hung driver may prevent one. The launcher preserves each attempt and only restarts after an explicit SAVE AND RESTART request. `--log_level=info` remains supported, and an explicit log level takes precedence over the diagnostic default. These files remain local until you share them. Review logs for personal paths before sharing. Do not upload your ISO, XEX, assets, saves containing private information, generated PowerPC sources or game-derived diagnostic dumps.
