# Installation and first launch

Download the Linux archive or Windows ZIP from [GitHub Releases](https://github.com/djultra64/Fight-Night-Round-3-Recomp/releases/latest). See the [build guide](building.md) for Linux and Windows source builds.

## What you need

- Your own supported **USA Xbox 360** edition of Fight Night Round 3.
- A recent Linux x86-64 system with **glibc 2.38+** and libstdc++ providing **GLIBCXX_3.4.32** or newer (GCC 13.2). These are the packaged binary ABI requirements; older distributions may need a source build.
- An x86-64-v2 CPU. Linux requires a GPU/driver supporting Vulkan 1.3, X11 or Wayland, and the system libraries listed below.
- For the Windows ZIP, Windows 10 or 11 x64 with a Vulkan 1.3 capable GPU and graphics driver.
- At least 4 GiB of free space for extracted data; 5 GiB recommended, with additional room for caches.
- A compatible controller; Xbox, PlayStation and Nintendo Switch prompt layouts are available. See [controls](controls.md).

The Linux runtime directly requires `libX11.so.6`, `libX11-xcb.so.1`, `libxcb.so.1` and `libwayland-client.so.0`, alongside glibc, libstdc++ and libgcc. Install both the listed X11 and Wayland client libraries even if your desktop uses only one protocol. A working system Vulkan loader and GPU driver are also required. The release’s `build-record.json` records the actual binary dependencies.

Both downloads include a native launcher and a local ISO extraction helper. Setup and Play work without installing Python. The Windows ZIP also includes the required Microsoft release CRT libraries. Install the Vulkan graphics driver for your GPU.

No universal minimum hardware specification has been established. Start at 720p and move up while fights stay at 60 FPS. 1440p has 1.8 times and 2160p four times the pixels of 1080p. An RTX 2060 held 60 FPS at 1080p in our tests and about 42 images per second at 2160p.

## Supported data

The supported title ID is `454107DE`, media ID `022202E5`, XEX version `0.0.0.2`. Exact expected SHA-256 values are:

| Input | SHA-256 |
| --- | --- |
| USA disc image | `dc8ae0c22f3b95efc8b54cb5ff04e7682f9dc2785f54ecb6f489af7019dd0623` |
| `default.xex` | `5d583bc4c6a3a13085508a823eff4ebe676a0131ed7f2d5ccf2f14eb0e47332f` |

The verified USA image is 7,834,892,288 bytes with CRC32 `88c9f9de`. The launcher uses these values to recognize the image. The importer checks the full SHA-256 above.

The authoritative record is `config/input-manifest.json` in the source, or `support/input-manifest.json` in a runtime package. Other editions are unsupported.

## RecompLauncher

1. Install a Vulkan 1.3 driver. In [RecompLauncher](https://recomplauncher.com/game/fight-night-round-3-recomp), install the game and open **Easy Setup**.
2. Choose the verified USA ISO or a complete, unmodified extraction containing `default.xex`. Keep the source separate from the installation. Allow 5 GiB plus cache space for the imported files.
3. Choose **Play** to open the game directly. Setup keeps its own copy for updates. If the application closes during setup, run Easy Setup again. If a file is missing from the imported copy, select the original again. Back up any incomplete copies before removing them.
4. Change graphics or button prompts on the game page with the game closed. The in-game menu also supports action remapping. A new Big Picture profile defaults to fullscreen.

RecompLauncher supplies the path to `recompdata`. The game uses the same layout on both systems.

| Location under `recompdata` | Contents |
| --- | --- |
| `user` | Profiles, saves, local achievements and `port-settings.toml`. This is the save backup folder. |
| `game-data` | The private game files used for Play and later setup runs. |
| `cache` | Shader caches, menu artwork and controller glyphs. |
| `logs` | Runtime logs and launch records. |

**Moving a standalone profile.** Close the game and back up both user folders. The standalone defaults are `%LOCALAPPDATA%\fnr3\user` on Windows and `~/.local/share/fnr3` on Linux. Use your custom path if you changed it. In RecompLauncher choose **Open Saves and Settings**. Copy the profile directory containing `454107DE` to that folder, preserving its name and contents. Keep both backups if a profile with that name already exists. You may also copy `port-settings.toml` and your `achievements` folder. Leave `installation.json`, game files, logs and caches where they are. Setup never imports your standalone profile automatically.

## First launch on Linux

Keep your original disc image separate from the package. From the Linux package directory, run:

```sh
./install.sh
```

Setup uses Zenity or KDialog if available. From a terminal, you can type the path or pass it explicitly. Setup extracts your own ISO locally and runs without administrator access.

```sh
./install.sh --iso "/absolute/path/to/Fight Night Round 3 (USA).iso"
./launch.sh
```

Launching `./launch.sh` without a configured installation starts first-run setup, then opens the game. After setup, the launcher remembers the local data path. Extraction needs at least 4 GiB free; 5 GiB is recommended before allowing for caches.

## First launch on Windows

Extract the complete ZIP into a new folder. Double-click `launch.cmd` or run these commands in PowerShell.

```powershell
.\install.cmd --iso "C:\Games\Fight Night Round 3 (USA).iso"
.\launch.cmd
```

You can also open `launch.cmd` directly; first launch offers setup when no installation is configured. Keep your original disc image separate from the package. The package does not download game data.

## Use an existing extraction

The data root must contain `default.xex` and the game's original directory structure. To select it explicitly:

```sh
./install.sh --game-data-root "/absolute/path/to/game-data"
./launch.sh --game-data-root "/absolute/path/to/game-data" --prepare-only
./launch.sh --game-data-root "/absolute/path/to/game-data"
```

On Windows, use the same options with the supplied command files:

```powershell
.\install.cmd --game-data-root "C:\Games\FNR3-data"
.\launch.cmd --game-data-root "C:\Games\FNR3-data"
```

`--prepare-only` verifies data and generates private frontend/glyph overrides without opening the game. It requires an explicit or remembered valid data path and does not start interactive setup. A normal launch also prepares overrides automatically and refreshes them when their inputs change. Do not rename an ISO to `default.xex`.

The default extracted-data directory is `${XDG_DATA_HOME:-~/.local/share}/fnr3/game-data`. The selected absolute path is remembered in `installation.json` under the user-data directory. An unrelated existing destination is not overwritten.

On Windows, the default extracted-data directory is `%LOCALAPPDATA%\fnr3\user\game-data`.

## Standalone settings and updates

Open **OPTIONS → GRAPHICS**. Choose resolution, fullscreen, FXAA, texture filtering, frame rate, controller family and action bindings. Select **FRAME RATE** to cap Vulkan output at 30 or 60 FPS. **SAVE** stores your choices. **SAVE AND RESTART** applies them through the launcher. The game limits its own output, so the display can run at a different refresh rate; 1.0.10 was tested at 120 Hz on Linux and 60 Hz on Windows. Returning without saving discards pending edits. Use the native footer's return action; there is no separate Back row.

Linux user data defaults to `~/.local/share/fnr3` and cache to `~/.cache/fnr3`, honoring `XDG_DATA_HOME` and `XDG_CACHE_HOME`. Windows defaults to `%LOCALAPPDATA%\fnr3\user` and `%LOCALAPPDATA%\fnr3\cache`. `--user-data-root` and `--cache-root` allow custom locations. Saves and settings live outside the package; back them up before an update.

Settings saved with the 900p or 1800p presets of earlier versions change to 1080p or 2160p at the first launch. A notice appears and the previous file stays beside it as `port-settings.before-native-canvas.toml`.

Use a new directory for each package version, retain the same user-data paths, and launch through its supplied launcher. Do not copy old game-derived overrides into the release directory. See [troubleshooting](troubleshooting.md) and [known issues](known-issues.md) if loading, audio, text or controls misbehave.
