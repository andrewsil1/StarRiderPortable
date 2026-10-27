# Repository layout

Paths are relative to the cloned repository root.

| Path | Contents |
| --- | --- |
| `src/shared/` | Portable board core, media, timing and host contracts |
| `src/windows/` | Win32, D3D11 and WASAPI adapters |
| `src/sdl/` | SDL host and Linux options |
| `cmake/` | Build dependency and target configuration |
| `tests/` | Regression checks and source fixtures |
| `third_party/` | Pinned MAME sources, manifests and license notices |
| `tools/` | Build, installation, media preparation and diagnostic tools |
| `packaging/` | Platform installation and EmulationStation integration |
| `docs/` | Runtime architecture, configuration and tool guides |

## Build and assets

Follow the [getting-started guide](../GETTING-STARTED.md). ROMs, laserdisc capture
and runtime data are supplied separately. Select your own asset directory:

```powershell
./Build-StarRider.ps1 -FFmpegRoot C:/tools/ffmpeg-sdk -AssetDirectory C:/games/starrider-assets
./Start-StarRider.ps1 -AssetDirectory C:/games/starrider-assets
```

Use `-AssetDirectory ''` for source-only checks. Hosted Windows/Linux Debug and Release checks are described in [source-only CI](CI.md).
The C++ build uses checked-in
sources and vendored MAME files.
`tests/fixtures/occlusion-inputs.bin` contains input actions, not game ROMs or media.

Production media preparation uses `tools/prepare_pattern_video.py` and
`tools/video_cleanup.py`, with capture-specific painted-road geometry in
`tools/road_protection.py`. See [media preparation](VIDEO-CLEANUP.md) and
[playback filtering](PRODUCTION-VIDEO.md).

Keep the copyright notices, license files and pinned-source manifests supplied
under `third_party/`. See [third-party notices](../THIRD-PARTY-NOTICES.md) for retained adaptations.
