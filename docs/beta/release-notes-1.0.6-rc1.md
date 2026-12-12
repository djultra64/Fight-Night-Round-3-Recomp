# Fight Night Round 3 Recomp v1.0.6-rc1

Private test candidate by djultra64. Keep the stable installation, saves and caches separate. The package includes no game assets. See [installation](installation.md) for the supported USA data and prerequisites.

## Changes since 1.0.5

- The Career editor indexes vertex membership once per mesh pass and uses guarded color conversion for compatible previews. Unsupported inputs keep the original path.
- The loader rechecks completion before waiting on three related I/O paths. This addresses a missed notification during loading.
- Windows Vulkan waits on batches of up to 64 fences before retiring submission resources.
- Loading artwork and its animation share a single fit to the game canvas.
- Windows users can test deadline and vblank waits with `launch.cmd -- --fnr3_win_pacing=true` after setup. Omit the flag to use the existing timing path.

## Scope of this candidate

Use 720p or 1080p for native 1× testing. The existing 1440p and 2160p choices use the compatibility path with integer draw scaling. Experimental native high-resolution renderers and host memory remapping remain separate. No new 4K support is claimed.

Appearance changes, character selection, transitions and the corner can still hitch. The high-resolution crashes, knockout sequence and manual cut treatment remain open. Neither the test controller nor private tracing libraries are included. Check performance and stability on the packaged build before considering publication.
