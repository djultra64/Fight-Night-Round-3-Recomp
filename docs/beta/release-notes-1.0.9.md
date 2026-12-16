# Fight Night Round 3 Recomp v1.0.9

**This update makes crash reports more useful.** If the game closes because it lost the graphics device, the log now records the reason. Earlier versions could close with code `-1073740791` (`0xC0000409`) and leave nothing in the log.

## What changed since v1.0.8

- The log records a lost graphics device before the game closes, even at the default log level.
- Vulkan submission, fence and sparse binding errors now include their result code.
- The troubleshooting guide has the correct relative cost of each resolution preset.

This update does not fix the crashes reported at 1440p and 2160p. Gameplay timing, rendering, resolution options and the 30/60 FPS caps are unchanged.

## Reporting a crash

- **Windows ZIP** — Open a terminal in the game folder, run `.\launch.cmd --diagnostics` and play until it crashes. Attach `runtime.log` and `attempt.json` from the newest folder in `%LOCALAPPDATA%\fnr3\user\logs`.
- **Linux** — Run `./launch.sh --diagnostics` and attach the same two files from the newest folder in `~/.local/share/fnr3/logs`.
- **RecompLauncher** — Choose **Open Logs** and attach the newest `.log` file, plus `attempt.json` from the matching folder.

Logs can contain your user name in file paths. Check them before posting in [Issues](https://github.com/djultra64/Fight-Night-Round-3-Recomp/issues).

## Install or update

Use your own supported USA Xbox 360 disc image or complete extracted folder containing `default.xex`, and a current Vulkan 1.3 graphics driver.

- **RecompLauncher** — Update the game, keep the existing `recompdata` folder and choose **Play**.
- **Windows 10/11 x64** — Extract the complete `win-amd64.zip` into a fresh folder and open `launch.cmd`.
- **Linux x86-64** — Extract the complete `linux-amd64.tar.gz` into a fresh folder and run `./launch.sh`.

Your saves, settings and registered game files stay in place. Back up your saves before updating.

[Installation and supported data](https://github.com/djultra64/Fight-Night-Round-3-Recomp/blob/v1.0.9/docs/beta/installation.md) · [Known issues](https://github.com/djultra64/Fight-Night-Round-3-Recomp/blob/v1.0.9/docs/beta/known-issues.md) · [All changes since v1.0.8](https://github.com/djultra64/Fight-Night-Round-3-Recomp/compare/v1.0.8...v1.0.9)

Project work by [djultra64](https://github.com/djultra64).
