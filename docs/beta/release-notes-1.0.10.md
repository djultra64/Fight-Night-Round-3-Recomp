# Fight Night Round 3 Recomp v1.0.10

**Smoother fights at 60 FPS, and real fight speed when a computer cannot reach 60.** Every resolution preset now draws at exactly its own size, and the Linux version uses less CPU.

## What changed since v1.0.9

### Even frame times in fights

- A frame that finishes slightly late no longer waits for another full display interval. Before, a small delay became a 33 ms hitch.
- The 60 FPS limit keeps its rhythm after a late frame instead of delaying the next ones.
- The renderer draws each image in one pass at every preset and repeats less work per draw.

### Fights keep their real speed

Fights used to advance one step per image, so a computer that drew 42 images per second played them in slow motion. An image now carries two steps when time was lost. We measured real speed at about 42 images per second, on an RTX 2060 at 2160p. An image can carry two steps at most, so by design fights slow down again below 30 images per second.

### Four native resolutions

| Preset | The game draws | Pixels compared with 1080p |
| --- | --- | ---: |
| 720p | 1280 × 720 | 0.4 × |
| 1080p | 1920 × 1080 | 1 × |
| 1440p | 2560 × 1440 | 1.8 × |
| 2160p | 3840 × 2160 | 4 × |

- 1440p and 2160p used to be a 720p canvas scaled 2× and 3×. Fights, menus and videos now use the preset's own size.
- 900p and 1800p are gone. If you used one of them, the first launch changes it to 1080p or 2160p and tells you. Your previous file is kept beside it as `port-settings.before-native-canvas.toml`.
- 2160p needs a powerful graphics card. If fights drop below 60 FPS, choose a lower preset in **OPTIONS → GRAPHICS** or on the RecompLauncher game page.
- On a graphics card or driver without Vulkan sparse residency, the game can close while it opens, before the first image. Choose 720p, which reserves the least video memory. See [troubleshooting](https://github.com/djultra64/Fight-Night-Round-3-Recomp/blob/v1.0.10/docs/beta/troubleshooting.md#it-stops-at-startup-after-choosing-a-high-resolution).

### Less CPU use on Linux

The game sleeps while it waits for the graphics card instead of checking continuously, and tracking memory writes costs less.

### A performance summary in your log

Each launch leaves a short summary in `runtime.log`: system, graphics card, displays, options, and the frame times of every round. It stays on your computer unless you share it. When the game closes, the launcher replaces your account name and home folder in the log. See [troubleshooting](https://github.com/djultra64/Fight-Night-Round-3-Recomp/blob/v1.0.10/docs/beta/troubleshooting.md#reporting-a-bug).

## What we measured

These figures come from this release: one session per row, two complete rounds each.

| Computer | Preset | FPS in fights | 1% low | Frames over 25 ms |
| --- | --- | ---: | ---: | ---: |
| Linux, Ryzen 7 7800X3D, RX 9070 XT, 120 Hz | 720p, windowed | 59.97 | 59.0 | 0 |
| Same | 720p, fullscreen | 59.97 | 59.0 | 0 |
| Same | 1080p, fullscreen | 59.97 | 59.0 | 0 |
| Same | 1440p, fullscreen | 59.97 | 59.0 | 0 |
| Same | 2160p, fullscreen | 59.97 | 59.0 | 0 |
| Windows, Ryzen 5 5600X, RTX 2060, 60 Hz | 1080p, fullscreen | 60.00 | 59.3 | 0 |

- On that Windows computer, v1.0.9 already held 60 FPS at 1080p (59.95 to 60.00). We found no FPS gain there at that preset.
- On the Linux computer at 1080p, v1.0.9 averaged 58.5 FPS, with about 167 frames over 25 ms in less than two minutes of the first round.
- In an earlier test build of this release, the RTX 2060 drew about 42 images per second at 2160p. The fight clock ran at its real speed there, up from 70–71% before the change.
- During fights the game used 0.70 cores at 1080p on the Linux test computer, down from 1.56 in an earlier test build of this release. We did not measure the CPU use of v1.0.9.

Frame times were taken inside the game. They do not measure when the panel showed each image.

## Known limits

- 60 FPS is the highest setting. There is no 120 FPS mode. We tested a 120 Hz display on Linux with variable refresh rate off, and a 60 Hz display on Windows. Other refresh rates and variable refresh rate are untested.
- Below 60 images per second, some images advance one step and others two. The speed is right, but movement looks less even.
- Expect short hitches when loading a profile, entering the ring and starting or leaving the corner break.
- Full Career play, knockouts and long sessions need more testing. Intermittent loading, text and audio problems remain. See [known issues](https://github.com/djultra64/Fight-Night-Round-3-Recomp/blob/v1.0.10/docs/beta/known-issues.md).

If something looks worse than in v1.0.9, you can turn each timing change off to compare. [Troubleshooting](https://github.com/djultra64/Fight-Night-Round-3-Recomp/blob/v1.0.10/docs/beta/troubleshooting.md#turn-off-a-timing-change) lists the options.

## Install or update

Use your own supported USA Xbox 360 disc image or complete extracted folder containing `default.xex`, and a current Vulkan 1.3 graphics driver.

- **RecompLauncher** — Update the game, keep the existing `recompdata` folder and choose **Play**.
- **Windows 10/11 x64** — Extract the complete `win-amd64.zip` into a fresh folder and open `launch.cmd`.
- **Linux x86-64** — Extract the complete `linux-amd64.tar.gz` into a fresh folder and run `./launch.sh`.

Your saves, settings and registered game files stay in place. Back up your saves before updating.

[Installation and supported data](https://github.com/djultra64/Fight-Night-Round-3-Recomp/blob/v1.0.10/docs/beta/installation.md) · [Known issues](https://github.com/djultra64/Fight-Night-Round-3-Recomp/blob/v1.0.10/docs/beta/known-issues.md) · [All changes since v1.0.9](https://github.com/djultra64/Fight-Night-Round-3-Recomp/compare/v1.0.9...v1.0.10)

Project work by [djultra64](https://github.com/djultra64).
