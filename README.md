# Star Rider

See the grouped [command-line and config reference](docs/OPTIONS.md) for all options,
platform differences and immediate `--help` / `/?` usage.

A C++20 hardware emulator using the BSD-licensed MAME MC6809E CPU and
peripheral implementations, with accelerated graphics for Windows and Linux.

## 1. Install prerequisites

Follow the guide for your platform, then run the commands below from the
cloned repository root.

| Platform | Setup guide |
| --- | --- |
| Windows | [Build Tools, Windows SDK, CMake and FFmpeg SDK](GETTING-STARTED.md#windows) |
| Desktop Linux | [Compiler, SDL2 and FFmpeg dependencies](GETTING-STARTED.md#non-sbc-fully-featured-linux) |
| Raspberry Pi / Batocera | [Board setup and installation](GETTING-STARTED.md#sbc--raspberry-pi-linux) |

## 2. Prepare your assets

### Indexed LaserDisc media

Supply a 720×524 H.264/AAC MP4 with the embedded Star Rider field-data track.
Place it at `video/StarRider_Indexed.mp4` under your asset directory. Use
`--rf-media /path/to/disc.mp4` to select another indexed file. The track
provides the Manchester records and their publication timing. Supply the
MP4 and game ROMs separately; neither is included here.

Normal play saves NVRAM. Replay, recording and metrics require `--no-save`.
SDL playback uses OpenGL or OpenGL ES. Leave vertical sync enabled for play.
See the [asset checklist](GETTING-STARTED.md#asset-checklist) and
[media requirements](docs/PRODUCTION-VIDEO.md).

## 3. Build and launch

All hosts start in desktop fullscreen at the current display resolution. Use
`--fullscreen off` or set `fullscreen = off` in your config for a window.

Use your actual asset directory and dependency paths.

**Windows (PowerShell):**

```powershell
./Build-StarRider.ps1 -FFmpegRoot C:/tools/ffmpeg-sdk -AssetDirectory C:/games/starrider-assets
if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
./Start-StarRider.ps1 -AssetDirectory C:/games/starrider-assets
```

**Desktop Linux:**

```sh
bash tools/build_linux.sh --assets "$HOME/games/starrider-assets" &&
ctest --test-dir build-linux-native -C Release --output-on-failure &&
build-linux-native/starrider --assets "$HOME/games/starrider-assets"
```

To customize display, audio or controllers, follow the
[configuration and control mapping guide](GETTING-STARTED.md#control-mapping-reference).
For EmulationStation, use the [integration guide](GETTING-STARTED.md#emulationstation-integration).

## 4. Play

| Key | Action |
| --- | --- |
| 3 | Insert coin |
| 1 / 2 | Start |
| Left / Right | Steer |
| Up / Down | Throttle / brake |
| Z | Turbo |
| F1 | Toggle bezel |
| Escape | Exit |
| Alt+Enter | Toggle fullscreen (Windows) |

Give the game window focus. Coin requirements depend on the operator settings.
The first launch runs startup diagnostics; later launches use a cached checkpoint.
If the ROM displays **FACTORY SETTINGS RESTORED**, hold **W** (Advance) briefly
and release it to enter attract mode. Exit normally to save the new settings.

## Further reading

- [Windows options](docs/WINDOWS-HOST.md) · [Linux options](docs/LINUX-HOST.md) · [Cabinet controls](docs/CABINET-CONTROLS.md)
- [Media status](docs/PRODUCTION-VIDEO.md#media-preparation) · [Display and filtering](docs/PRODUCTION-VIDEO.md)
- [Emulation details and limitations](docs/EMULATION-OVERVIEW.md)

This remains a development emulator; original-board timing and physical
sound/video equivalence are not established.

Star Rider's original code and procedural bezel are licensed under the
[GNU General Public License version 3](COPYING) (GPL-3.0-only). The incorporated
MAME components retain their BSD-3-Clause terms. See the
[third-party notices](THIRD-PARTY-NOTICES.md).

The [binary release guide](docs/BINARY-DISTRIBUTION.md) covers Windows x64,
Ubuntu 24.04 x64, and Pi 4 ARM64 running Batocera 43.1. Install the matching
FFmpeg shared libraries separately. Ubuntu and Batocera also supply SDL2.
