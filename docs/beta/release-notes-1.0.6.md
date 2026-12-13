# Version 1.0.6 — Frame pacing, Career and loading fixes

The **30 or 60 FPS** setting now caps Vulkan output on Windows and Linux. Previously, an idle achievement notification could present the same frame repeatedly. That could make an FPS counter follow a 120 Hz display even while the round clock ran at normal speed.

Choose **OPTIONS → GRAPHICS → FRAME RATE**, then **SAVE AND RESTART**. The default is **60 FPS**. You can leave your display at its usual refresh rate. The game leaves Steam settings unchanged.

## Changes since v1.0.5

### Frame rate and timing

- The presenter schedules updates on the UI thread. While waiting for the next frame, it keeps the newest image available and combines pending redraw requests. After a long pause it restarts the schedule without a burst of catch-up frames.
- An empty achievement notification stops requesting redraws. It stays ready for the next unlock. Visible notifications and interactive dialogs can still animate, and the window can repaint immediately after a resize or restore.
- At 30 FPS, menus that update internally at 60 can show the latest frame from each pair. Combat keeps the selected timing. Intros, videos and breaks between rounds can run at a lower rate.
- Windows now uses high-resolution timers for vertical blanking. A signal at each vertical blank lets the graphics command processor recheck common register waits sooner. To compare with the previous Windows wait behavior, run `launch.cmd -- --fnr3_win_pacing=false` after setup.

### Career and boxer editing

- Opening **Edit Boxer** does less repeated work. The editor builds an index once per mesh pass to identify the vertices affected by each edit.
- Compatible 32 × 32 × 32 color previews use faster conversion, clamping and packing. Unsupported layouts and values keep the original routines.

### Loading, graphics and stability

- Three loading paths now recheck whether a read has finished just before waiting. This closes a race that could leave the loader waiting for a notification it had already missed.
- The loading screen fits the background and animated icon to the same canvas. The game applies this adjustment only once, so reusing the finished background keeps the artwork in frame.
- Windows waits for Vulkan fences in batches of up to 64 before releasing resources. This works around a driver behavior that could signal success while GPU work was still in progress.

### Builds, tests and documentation

- CMake refreshes the list of generated source files when the code transformation script changes. Both packages use the same ReXGlue revision and patch set.
- New regression tests cover presentation timing, Windows waits and fence batches, editor geometry and color conversion, loading, canvas placement and package versions. The settings tests exercise saving, restarting and cancelling edits with all 14 action bindings.
- Updated the installation and build guides, corrected the resolution descriptions, and documented how to distinguish new game frames from repeated presentations. The validation guide now covers Bazzite and Windows, frame times, native canvas checks and graphics memory use. The repository also records the results of experiments that stayed out of this release.

## What we verified

- **Windows** — On an RTX 2060 at 1080p and 60 Hz, both settings completed two rounds and the corner. No repeated frame submissions were recorded in either 450-second test window. The round clock advanced 354 seconds in about 354 seconds of real time.
- **Linux** — On Bazzite with KDE Wayland and a 120 Hz display, the 2160p compatibility preset delivered 29.99 presentations per second at 30 and 59.76–59.80 at 60 during the measured combat segments. No repeated submissions were recorded in the measured menu or combat windows.

These checks tracked frames submitted to Vulkan. The Steam Game Mode counter and the physical panel refresh were not measured directly. The [measurement report](https://github.com/djultra64/Fight-Night-Round-3-Recomp/blob/v1.0.6/docs/research/1.0.6-presentacion.md) and [earlier test findings](https://github.com/djultra64/Fight-Night-Round-3-Recomp/blob/v1.0.6/docs/research/1.0.6-rc1-aprendizajes.md) are in Spanish.

## Known limits

- 30 and 60 FPS are upper limits. Frame drops remain possible. There is no unlocked mode in this release.
- You may still see hitches when changing appearance, switching boxers, loading a profile, entering the ring or going to the corner. Intermittent loading failures, high-resolution crashes, knockouts and manual cut treatment need more testing.
- 720p, 900p and 1080p use native game canvases. 1440p uses 720p at 2×, 1800p uses 900p at 2× and 2160p uses 720p at 3×. The experimental native high-resolution and memory changes are excluded. See [known issues](https://github.com/djultra64/Fight-Night-Round-3-Recomp/blob/v1.0.6/docs/beta/known-issues.md).

## Install or update

Download the **Windows ZIP** or **Linux tar.gz** below. Verify it with `SHA256SUMS`, extract it into a new folder and run `launch.cmd` on Windows or `./launch.sh` on Linux. Back up your saves and keep your existing user-data paths to reuse your profile and settings.

You need your own supported USA Xbox 360 game data, Python 3.12+ and a Vulkan 1.3 driver. The downloads contain no original game assets, test controllers or private diagnostic probes.

[Installation guide](https://github.com/djultra64/Fight-Night-Round-3-Recomp/blob/v1.0.6/docs/beta/installation.md) · [Full changes from v1.0.5 to v1.0.6](https://github.com/djultra64/Fight-Night-Round-3-Recomp/compare/v1.0.5...v1.0.6)

Project work by **[djultra64](https://github.com/djultra64)**.
