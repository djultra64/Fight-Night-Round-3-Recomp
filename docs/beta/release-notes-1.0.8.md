# Fight Night Round 3 Recomp v1.0.8

**You can now set up and play on Windows and Linux without installing Python.** Both downloads include a native launcher. It verifies your copy and builds the menu files and controller prompts locally. No original game data is included or downloaded.

## What changed since v1.0.7

- A native executable handles first launch, ISO verification and extraction, registration of an extracted folder, diagnostics and **Save and Restart**.
- RecompLauncher **Easy Setup** and **Play** use the same native launcher. Setup keeps a private copy under `recompdata` so you can disconnect the original source after import.
- The existing launch commands, profile folders, saves, settings and shader caches remain in place. Setup can rebuild generated menu files and button prompts on the first launch after updating.
- The downloads contain no Python scripts or Python interpreter. Building from source still uses Python.

This update covers installation and startup. It leaves gameplay timing, rendering, resolution options and the 30/60 FPS caps unchanged.

## Install or update

Use your own supported USA Xbox 360 disc image or complete extracted folder containing `default.xex`. Allow at least 5 GiB plus room for caches when importing the game. Use a current Vulkan 1.3 graphics driver.

- **RecompLauncher** — Update the game, keep the existing `recompdata` folder and choose **Play**. For a new installation, choose your ISO or folder in **Easy Setup** first.
- **Windows 10/11 x64** — Extract the complete `win-amd64.zip` into a fresh folder and open `launch.cmd`.
- **Linux x86-64** — Extract the complete `linux-amd64.tar.gz` into a fresh folder and run `./launch.sh`.

If you have a standalone shortcut, point it at the new launch script. Keep your registered game files in place. Standalone and RecompLauncher profiles are separate. Back up your saves before moving between them.

[Installation and supported data](https://github.com/djultra64/Fight-Night-Round-3-Recomp/blob/v1.0.8/docs/beta/installation.md) · [Known issues](https://github.com/djultra64/Fight-Night-Round-3-Recomp/blob/v1.0.8/docs/beta/known-issues.md) · [All changes since v1.0.7](https://github.com/djultra64/Fight-Night-Round-3-Recomp/compare/v1.0.7...v1.0.8)

Project work by [djultra64](https://github.com/djultra64).
