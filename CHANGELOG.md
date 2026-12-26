# Changelog

## 1.0.11

- Declare **Straight to Game** support in the Windows and Linux RecompLauncher manifests. Both packages use the v1.0.10 binaries. See the [release notes](docs/beta/release-notes-1.0.11.md).

## 1.0.10

- Keep even frame times in fights at 60 FPS. A slightly late frame no longer waits for another full display interval, and the frame limit keeps its rhythm after it.
- Keep fights at their real speed when a computer cannot reach 60 FPS. They used to run in slow motion. Measured at about 42 images per second.
- Draw 720p, 1080p, 1440p and 2160p on native canvases of exactly that size. Settings saved with 900p or 1800p change to 1080p or 2160p at the first launch, with a notice and a copy of the previous file.
- Use less CPU on Linux while the game waits for the graphics card and when it tracks memory writes.
- Write a short performance summary to the local log of every launch, and remove the account name and home folder from it when the game closes. See the [release notes](docs/beta/release-notes-1.0.10.md).

## 1.0.9

- Write the reason to the log before the game closes after losing the graphics device. This helps diagnose crashes and does not prevent them.
- Correct the cost of the resolution presets in the troubleshooting guide. See the [release notes](docs/beta/release-notes-1.0.9.md).

## 1.0.8

- Replace the Python runtime scripts in the Windows and Linux downloads with a native installer and launcher. First-run setup, RecompLauncher, Play, diagnostics and Save and Restart run without a Python installation.
- Verify the original game data and generate menus and controller prompts locally. Preserve existing paths for saves, preferences, caches and registered installations.
- Keep the launcher entry points, supported disc and extracted-folder inputs, 30/60 FPS options and game engine behavior from 1.0.7. See the [release notes](docs/beta/release-notes-1.0.8.md).

## 1.0.7

- Add RecompLauncher Easy Setup and Play for a verified USA Xbox 360 ISO or extracted folder in the Linux and Windows archives.
- Keep a reusable copy, generated files, settings, saves and logs under `recompdata` when launched by RecompLauncher. Standalone locations are unchanged. Existing standalone saves are not migrated automatically.
- Expose six native options, Big Picture fullscreen on a new profile, save backups and shortcuts to saves and logs. Add the official badge and [installation instructions](docs/beta/installation.md#recomplauncher).
- Keep game release tags out of the version check for the pinned SDK when building from source. See the [release notes](docs/beta/release-notes-1.0.7.md).

## 1.0.6

- Apply the selected 30 or 60 FPS limit to Vulkan output on Windows and Linux. Stop idle achievement notifications from continuously presenting an unchanged frame.
- Use the Windows high-resolution timer and register notifications by default. The previous wait path remains available.
- Include the Career preview, loading, fence and artwork fixes from the private candidate. See the [release notes](docs/beta/release-notes-1.0.6.md).

## 1.0.6-rc1

- Reduce repeated vertex searches and color conversion work in the Career editor.
- Recheck I/O completion before three waits and split large Windows Vulkan fence waits.
- Correct the placement of loading artwork and animation. Add optional Windows frame pacing.
- Private candidate for testing. [Coverage and unresolved issues](docs/beta/release-notes-1.0.6-rc1.md).

## 1.0.5

- Fix rounded collision-plane cosines overflowing local grouping arrays during the reproduced Dodge / Mickey Ward career load.
- Remove excess native-canvas memory reservation to prevent the reproduced 1080p trainer-texture allocation failure, preserving resolution and allocator margins.
- Add targeted regression coverage; preserve documented limits on career, startup and performance validation.

See the [1.0.5 release notes](docs/beta/release-notes-1.0.5.md).

## 1.0.4

- Match resolution presets to exact internal dimensions and correct fullscreen video, UI/HUD and bloom/scissor placement.
- Fix the reproduced native-1080p Windows Pause allocation failure with balanced physical-memory budgets.
- Add targeted Vulkan resource/synchronization and XMA audio-continuation fixes.
- Add the actively-maintained badge and planned-features roadmap.
- Keep career-preview stutters and incomplete validation documented.

See the [1.0.4 release notes](docs/beta/release-notes-1.0.4.md).

## 1.0.3

- Keep the selected window resolution in physical pixels across desktop scaling, display selection and window reopening.
- Preserve draws while cached Vulkan pipelines compile, publish completed pipeline/layout pairs together, and reject failed compilations without treating provisional graphics as complete.
- Prepare cached pipelines in the background, synchronize graphics task dispatch, and finish dependent compilation before clearing render targets.
- Keep separate runtime logs and exit metadata for every launcher attempt. Add `--diagnostics` for startup details and optional Windows unhandled-crash dumps.
- Thanks to **fransisigoswho** for reporting the intermittent startup, missing rendering and desktop scaling problems in 1.0.2 and helping guide these improvements.

- Fixed OPTIONS reopening as an empty TITLE TEXT screen after leaving and re-entering the menu.
- Save the active profile when a custom boxer is confirmed in CREATE CHAMP, including edits to an existing boxer. Wait for storage completion and offer Retry or Continue Without Saving if storage is cancelled or fails.

See the [1.0.3 release notes](docs/beta/release-notes-1.0.3.md).

## 1.0.2

- Fixed saved custom boxer hair colors in selection and combat, including scaled rendering up to 2160p.
- Limited hair texture readback to the original bake destinations and bounded scaled Vulkan source descriptors.
- Added native GRAPHICS frame-rate selection: 30 FPS or 60 FPS, applied with SAVE AND RESTART.

See the [1.0.2 release notes](docs/beta/release-notes-1.0.2.md).

## 1.0.1

- Fixed a diagnosed gameplay crash caused by missing indirect guest callback wrappers.
- Explicitly compile the 25 omitted original wrappers in the affected family for Linux and Windows, preserving their original virtual dispatch behavior.
- Retained the 1.0 native 60 FPS timing, Vulkan rendering and frame-pacing improvements.

See the [1.0.1 release notes](docs/beta/release-notes-1.0.1.md).

## 1.0

- Notification-driven Linux multi-object waits remove fixed polling latency while retaining abandoned-lock recovery.

- Fixed idle shader-cache flushing and moved periodic driver-cache persistence off the GPU submission thread.
- Fixed a race when retiring texture invalidation watches.
- Added native 60 FPS gameplay with original gameplay speed and stock-rate 30 FPS intros.
- Added fractional crowd animation advancement and 60 FPS replays with elapsed-time updates that preserve slow motion.
- Included Vulkan runtime packages for Windows and Linux with persistent shader/pipeline caching, parallel compilation and cached complete-pipeline prewarming. Previously unseen content can still trigger compilation stalls.
- Retained first-launch ISO import, native graphics settings, saved settings, SAVE AND RESTART, QUIT GAME and controller family prompts with optional action remapping.
- Updated release documentation for phase-specific timing, GPU headroom and remaining compatibility limitations.

See the [1.0 release notes](docs/beta/release-notes-1.0.md).

## 0.7 — public beta

- Added the native Windows Vulkan runtime package, release CRT libraries and local ISO setup.
- Removed redundant mouse-capture UI work while polling keyboard input.
- Added the native GRAPHICS page with unified resolution, fullscreen, FXAA and texture filtering settings.
- Integrated QUIT GAME, saved settings and launcher-managed SAVE AND RESTART.
- Added Xbox, PlayStation and Nintendo Switch prompt families, automatic device tracking, manual selection and 14 optional action bindings.
- Preserved the original approximately 30 FPS game clock, with Linux Vulkan Mailbox/VSync presentation and persistent shader caching.
- Added verified local asset preparation, a pinned patched SDK build and audited packages without original game data.
- Added installation, build, controls and troubleshooting documentation with current compatibility limitations.

See the [0.7 release notes](docs/beta/release-notes-0.7.md). Earlier local experiments are not supported production releases.
