![Actively maintained](https://img.shields.io/badge/status-actively%20maintained-brightgreen)

# Fight Night Round 3 Recomp

<a href="https://recomplauncher.com/game/fight-night-round-3-recomp"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

**Version 1.0.11 · Project work by [djultra64](https://github.com/djultra64)**

This project was created with AI assistance. If that's not your cup of tea, feel free to move along.

![Arturo Gatti and Micky Ward in the ring in Fight Night Round 3 Recomp](docs/images/gameplay.jpg)

## How to play

1. Bring your own **USA Xbox 360 ISO** or the complete extracted folder containing `default.xex`. Use a current Vulkan 1.3 graphics driver. The Windows and Linux downloads run without Python.
2. [Open the game in RecompLauncher](https://recomplauncher.com/game/fight-night-round-3-recomp), install it and select your copy in **Easy Setup**.
3. Choose **Play**. You can adjust graphics and controller prompts on the game page.

Prefer a standalone download? [Get the Windows ZIP or Linux tar.gz](https://github.com/djultra64/Fight-Night-Round-3-Recomp/releases/latest) and follow the [standalone instructions](#get-started). RecompLauncher uses separate saves. [Moving a profile](docs/beta/installation.md#recomplauncher) · [Release notes](docs/beta/release-notes-1.0.11.md)

An unofficial PC recompilation of Fight Night Round 3 for Xbox 360, built with ReXGlue and the Xenos renderer: Vulkan on Linux and Windows. Version 1.0 brings native 60 FPS gameplay while preserving the original gameplay speed, with configurable resolution and a native settings interface.

You must supply your own supported USA game data. No disc images, XEX executables, generated PowerPC source files, or extracted/game-derived asset files are included in the public distribution. The runtime binary contains compiled translated game code. This project is not affiliated with or endorsed by the game's original publishers or developers.

## Release status

The Windows and Linux packages use Vulkan. Some loading, text and audio issues remain. See [known issues](docs/beta/known-issues.md) for details.

Read the [known issues](docs/beta/known-issues.md) before installing. Downloads are available through [GitHub Releases](https://github.com/djultra64/Fight-Night-Round-3-Recomp/releases).

## Planned features / next steps

1. Native launcher window with an **Add to Steam** button.
2. Full career testing.
3. Online play feasibility research.
4. In-depth investigation of reported crashes that I have not been able to reproduce on my Windows PC or Linux machine.

These are planned areas of work; online play is not currently supported.

## New in 1.0.11

Both downloads now declare **Straight to Game** support in RecompLauncher. After Easy Setup, **Play** opens the game directly. The game and launcher binaries are unchanged from v1.0.10.

## Previous improvements in 1.0.10

- **Smoother fights at 60 FPS.** A slightly late frame no longer turns into a longer hitch.
- **Real fight speed below 60 FPS.** Fights no longer run in slow motion when a computer cannot reach 60. We measured this at about 42 images per second.
- **Four native resolutions:** 720p, 1080p, 1440p and 2160p, each drawn at exactly that size. Settings saved with 900p or 1800p change to 1080p or 2160p.
- **Less CPU use on Linux**, and a short performance summary in the local log of every launch.

See the [release notes](docs/beta/release-notes-1.0.10.md) for the measurements and known limits.

## Previous improvements in 1.0.9

- If the game closes because it lost the graphics device, the log now says so and includes the Vulkan error code. This makes crash reports easier to diagnose. It does not prevent the crash.

## Previous improvements in 1.0.8

- **No Python installation required.** Both downloads include a native launcher for setup, Play and **SAVE AND RESTART**.
- Keep your existing installation paths, settings and saves. Extract the new download to a fresh folder and use `launch.cmd` on Windows or `./launch.sh` on Linux.
- RecompLauncher still accepts your own USA disc image or extracted folder. You can keep your existing `recompdata` directory.

## Previous improvements in 1.0.7

- Easy Setup and Play in RecompLauncher on Windows and Linux, with local verification of your own copy.
- Six settings on the game page, initial fullscreen in Big Picture and shortcuts to saves and logs.
- Portable data under `recompdata` with reusable game files and separate backups for saves and settings.

## Previous improvements in 1.0.6

- **OPTIONS → GRAPHICS → FRAME RATE** limits output to 30 or 60 FPS. Select **SAVE AND RESTART** to apply a change. Empty achievement notifications no longer redraw the same frame continuously.
- Windows uses high-resolution waits by default. The game keeps its own timing when the monitor refreshes faster.
- Career preview work, loading waits, artwork placement and Windows Vulkan fence handling have also been updated.

## Previous improvements in 1.0.5

- Repair collision-plane roundoff that could overflow the guest stack while loading the Dodge / Mickey Ward career fight ([issue #2](https://github.com/djultra64/Fight-Night-Round-3-Recomp/issues/2)).
- Return 13 MiB of unused native-1080p canvas reservation to the asset heap, preventing the reproduced trainer-texture allocation failure without reducing internal resolution.
- Add native regression coverage for both causes. The artificial Windows fixture passed loading, combat, pause/settings, results, return to career and save.

See [validation and its limits](docs/issue-2-validation.md). Full career testing, intermittent loading issues and sustained 60 FPS validation remain ongoing.

## Previous improvements in 1.0.4

- Resolution presets now match their internal rendering dimensions, including native 900p and 1080p.
- Corrected intro-video sizing, menu text, HUD bars, demo-mode text and bloom/scissor alignment for native canvases.
- Rebalanced the physical-memory budget to fix a reproduced Windows pause-menu freeze at native 1080p.
- Added targeted Vulkan synchronization, resource-lifetime and audio continuation fixes.

Full career coverage and sustained-performance validation remain ongoing. Repeated opponent previews can still stutter; see the [known issues](docs/beta/known-issues.md).

## Previous improvements in 1.0.3

Window resolution now uses physical pixels across desktop scaling and monitor changes. Draws wait for the Vulkan pipeline they need, while cached pipelines prepare in the background.

OPTIONS reopens correctly after leaving the menu, and confirming a custom boxer saves the active profile. Each launch keeps its own local log with a performance summary; `--diagnostics` adds startup details and optional Windows crash dumps.

Thanks to **fransisigoswho** for reporting the startup, missing rendering and desktop scaling issues that helped guide these improvements.

## Features

- Native **OPTIONS → GRAPHICS** page with resolution, fullscreen, FXAA, texture filtering and 30/60 FPS selection.
- A single resolution selector: 720p, 1080p, 1440p and 2160p. The default is 720p.
- Native 60 FPS gameplay with original gameplay speed, stock-rate 30 FPS intros, and 60 FPS replays with elapsed-time updates that preserve slow motion.
- Vulkan presentation and persistent shader/pipeline caching, with parallel compilation and prewarming of cached complete pipelines to reduce repeat compilation stalls.
- **SAVE**, **SAVE AND RESTART**, and **QUIT GAME** integrated into the game's menus.
- Automatic prompts for the last active device, Xbox/PlayStation/Nintendo Switch families, manual family selection, and 14 optional action bindings.
- Local preparation of the native frontend and controller glyphs from verified user-owned assets.

Every preset uses a native game canvas of its own size: 1280×720, 1920×1080, 2560×1440 or 3840×2160, without draw scaling. 2160p has four times the pixels of 1080p and needs a powerful graphics card. Original MSAA is read-only.

Gameplay advances at the selected 30 or 60 FPS cadence with phase-specific timing. If a computer cannot reach 60 FPS, fights keep their real speed; we measured this at about 42 images per second. Intros retain their stock 30 FPS cadence. Crowd animation uses fractional advancement, and replays use elapsed time to preserve their slow-motion behavior.

A steady 60 FPS requires enough CPU/GPU headroom. Cached pipeline prewarming reduces repeat compilation work, but previously unseen content can still trigger compilation and frame-time spikes.

## Get started

[Download the latest release](https://github.com/djultra64/Fight-Night-Round-3-Recomp/releases/latest). Choose the Linux archive or Windows ZIP, extract it into a new folder, then run the supplied launcher.

Linux:

```sh
./launch.sh
```

Windows (PowerShell):

```powershell
.\launch.cmd
```

Both packages require an x86-64-v2 CPU. Linux requires a Vulkan 1.3 capable GPU/driver; Windows requires Windows 10 or 11 x64 and a Vulkan 1.3 capable GPU/driver. First-run setup prompts for your own supported USA ISO, verifies it and prepares a private installation before starting the game. Allow at least 5 GiB of free space plus room for caches. Follow [installation and first launch](docs/beta/installation.md) for requirements and exact supported input hashes. To build from source, use the [build guide](docs/beta/building.md).

For an existing supported extraction, pass its location instead:

```sh
./launch.sh --game-data-root "/absolute/path/to/game-data"
```

```powershell
.\launch.cmd --game-data-root "C:\Games\FNR3-data"
```

Use the supplied launcher so that local asset preparation and **SAVE AND RESTART** work correctly. Saves, settings, logs and caches are stored outside the package.

## Help Wanted: frame pacing and higher FPS

Early attempts to remove the frame limiter or simply increase the native frame rate accelerated intros and gameplay and caused audio desynchronization. Keeping simulation at 30 Hz while drawing interpolated frames at 60 Hz made backgrounds and camera movement look smoother, but fighters remained choppy, animation could appear interrupted or slow, and flickering occurred.

Version 1.0 uses a deeper phase-specific cadence approach: native 60 FPS gameplay with original gameplay speed, stock-rate intros, fractional crowd animation advancement, and elapsed-time replay updates that preserve slow motion. This replaces the simple unlock and interpolation approaches above. Smooth pacing still depends on rendering cost, pipeline compilation and the ownership of resources used by each frame.

PRs and forks improving frame pacing, performance or correct higher frame rates are welcome. Preserve natural gameplay speed, phase timing and synchronized audio; a higher presentation counter alone does not establish success. Describe how a change affects gameplay, intros, crowds and replays, and keep further timing experiments optional until their behavior is understood.

## Documentation

- [Installation](docs/beta/installation.md)
- [Building](docs/beta/building.md)
- [Controls and controller prompts](docs/beta/controls.md)
- [Known issues](docs/beta/known-issues.md)
- [Troubleshooting](docs/beta/troubleshooting.md)
- [Version 1.0.11 release notes](docs/beta/release-notes-1.0.11.md)
- [Version 1.0.10 release notes](docs/beta/release-notes-1.0.10.md)
- [Version 1.0.9 release notes](docs/beta/release-notes-1.0.9.md)
- [Version 1.0.7 release notes](docs/beta/release-notes-1.0.7.md)
- [Version 1.0.6 release notes](docs/beta/release-notes-1.0.6.md)
- [Version 1.0.5 release notes](docs/beta/release-notes-1.0.5.md)
- [Version 1.0.3 release notes](docs/beta/release-notes-1.0.3.md)
- [Version 1.0.2 release notes](docs/beta/release-notes-1.0.2.md)
- [Version 1.0.1 release notes](docs/beta/release-notes-1.0.1.md)
- [Version 1.0 release notes](docs/beta/release-notes-1.0.md)
- [Historical beta 0.7 release notes](docs/beta/release-notes-0.7.md)
- [Changelog](CHANGELOG.md), [contributing](CONTRIBUTING.md), [security](SECURITY.md)

## AI Disclosure

I use **AI coding assistants** to help with research, reverse-engineering analysis, code implementation, debugging, tests, builds, packaging, and documentation. I direct that work, contribute code reviews and ideas for implementation, evaluate the game's behavior through hands-on testing, and decide which changes and releases to accept. Validation claims remain limited to the recorded builds and scenarios.

The original game and upstream tools remain the work of their respective creators. See [third-party notices](THIRD_PARTY_NOTICES.md).

## Credits and licensing

Original project code is licensed under [BSD-3-Clause](LICENSE). This covers the project’s own work, not the original game or third-party components.

Project work: **djultra64**. ReXGlue, Xenia and all other dependencies retain their authentic authorship and license notices. See [third-party notices](THIRD_PARTY_NOTICES.md). The original game and its assets remain the property of their respective rights holders. No license for original game content is granted by this repository.

This product includes software developed by in <in@fishtank.com>.

This product includes software developed by the Apache Software Foundation (http://www.apache.org/).
