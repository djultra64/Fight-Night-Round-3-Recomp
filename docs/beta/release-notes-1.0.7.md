# Version 1.0.7 — RecompLauncher support for Windows and Linux

You can now [install Fight Night Round 3 through RecompLauncher](https://recomplauncher.com/game/fight-night-round-3-recomp), select your own USA Xbox 360 copy in **Easy Setup** and press **Play**. The standalone launchers still work.

## Changes since v1.0.6

- Both release archives include the launcher profile and setup helper. The [README](https://github.com/djultra64/Fight-Night-Round-3-Recomp#readme) links to the official game page in light and dark themes.
- Choose a USA ISO or the complete extracted folder containing `default.xex`. Setup checks the disc image or extracted files, shows progress and prepares menu artwork and controller prompts locally. It keeps a private copy for later updates.
- Setup can reuse a completed build, recover after an interrupted import and rebuild missing generated files. You can repair an incomplete import by selecting the original again.
- Choose the resolution, fullscreen mode, 30 or 60 FPS cap, anti-aliasing, texture filtering and controller prompts on the game's RecompLauncher page. Big Picture starts in fullscreen when there is no saved settings file.
- **Open Saves and Settings** and **Open Logs** take you to your files. RecompLauncher backs up profiles, saves and settings separately from the game data, generated files and shader caches.
- Source builds use the pinned ReXGlue export’s own version even when the project checkout has game release tags. This fixes a CMake configuration failure.

## Before you play

You need Python 3.12 or newer, a Vulkan 1.3 driver, at least 5 GiB of free space plus cache space and your own supported USA Xbox 360 copy. The downloads contain no original game assets. [Check the supported edition and system requirements](https://github.com/djultra64/Fight-Night-Round-3-Recomp/blob/v1.0.7/docs/beta/installation.md).

**Existing players** should back up their saves first. RecompLauncher keeps its own `recompdata/user` folder. The standalone launcher continues to use the same per-user locations as v1.0.6. Switching to RecompLauncher does not automatically import your standalone saves or settings. [How to bring over a profile](https://github.com/djultra64/Fight-Night-Round-3-Recomp/blob/v1.0.7/docs/beta/installation.md#recomplauncher).

For a standalone update, verify your archive with `SHA256SUMS`, extract it into a new folder and run `launch.cmd` on Windows or `./launch.sh` on Linux.

## Compatibility

This release keeps v1.0.6 gameplay, rendering and save formats. The 30 and 60 FPS settings are caps. Frame drops and some loading and Career hitches remain possible. 720p, 900p and 1080p use native canvases. The higher presets still use integer scaling. [Known issues](https://github.com/djultra64/Fight-Night-Round-3-Recomp/blob/v1.0.7/docs/beta/known-issues.md) · [All changes since v1.0.6](https://github.com/djultra64/Fight-Night-Round-3-Recomp/compare/v1.0.6...v1.0.7)

Project work by **[djultra64](https://github.com/djultra64)**.
