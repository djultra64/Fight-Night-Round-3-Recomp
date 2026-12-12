# Fight Night Round 3 Recomp v1.0.6

Project work by djultra64. Use your own supported USA game data and keep saves and caches outside the package. See [installation](installation.md) for prerequisites.

## Frame rate

Choose **OPTIONS → GRAPHICS → FRAME RATE** and use **SAVE AND RESTART**. The 30 and 60 FPS options now limit the game's Vulkan output as well as selecting the combat timing. The default is 60 FPS. The game leaves the desktop refresh rate and Steam settings alone.

On high-refresh displays, the inactive achievement notification could keep sending old frames to Vulkan. The notification now waits for game updates while idle. Visible notifications and interactive dialogs can still redraw. A display can stay at 120 Hz while receiving at most 60 new frames per second. Videos, introductions and between-round scenes can run more slowly. A cap cannot guarantee a minimum frame rate.

## Other changes since 1.0.5

- The Career editor indexes matching vertices once per mesh pass and uses a faster color conversion for compatible previews.
- The loader checks for completion again before three related waits to avoid missing a wake-up.
- Windows checks Vulkan fences in batches of at most 64 before retiring resources.
- Loading artwork and animation use the same fit to the game canvas.

On Windows, the high-resolution timing path is enabled by default. If you need the previous Windows wait behavior for comparison, run `launch.cmd -- --fnr3_win_pacing=false` after setup.

## Known limits

Use 720p or 1080p for a native internal canvas. The 1440p and 2160p choices still use the existing integer draw-scaling path. Some appearance changes, boxer selection and corner transitions can hitch. High-resolution crashes, knockout sequences and manual treatment in the corner still need wider testing. Windows and Linux packages include no game assets, test controllers or private presentation probes.
