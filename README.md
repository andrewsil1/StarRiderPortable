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

The emulator can read a 720×524 H.264/AAC MP4 with a Star Rider field-data
track. That track supplies the pre-decoded Manchester game data and its
timing, so no separate sidecar is needed in this mode. A generic MP4 without
that track will not work. Supply the MP4 and game ROMs separately; neither
is included in this repository.

For the indexed path, start the native executable with
`--assets /path/to/assets --rf-media /path/to/disc.mp4`.
Normal play saves NVRAM; replay, recording and metrics require `--no-save`.
On Linux, use `--renderer opengles2` or `--renderer opengl`.
To select the tested transport and rendering paths, set
`SR_EXPERIMENT_RF_V10`, `SR_EXPERIMENT_RF_SEARCH_ACK`,
`SR_EXPERIMENT_RF_PAIR_STEPS`, `SR_EXPERIMENT_RF_FAST_RECEIVER`,
`SR_EXPERIMENT_FAST_PTM` and `SR_EXPERIMENT_RF_GPU` to `1`
before launch. Leave vertical sync enabled for normal play.

### Legacy sidecar media

Supply the original game ROMs and a complete verified standalone video bundle
separately. Keep game data outside the clone using the [asset checklist](GETTING-STARTED.md#asset-checklist).
The project supplies an original procedural bezel in `artwork/frontal-hd.bmp`.
Copy it to your asset directory's `frontal/` folder. Windows builds and Linux
installation supply it when no HD bezel is already present. See its
[provenance](artwork/PROVENANCE.md).

Use a matched MP4 and all four sidecars. The retired capture conversion is not
an installation step. For newer material, use the indexed MP4 path above; see [media status](docs/PRODUCTION-VIDEO.md#media-preparation)
before attempting a new conversion. The MAME CHD is not a standalone bundle.

## 3. Build and launch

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

Historical project inspiration: Joseba Epalza and SynaMax. The executable uses
the MAME backend exclusively. MAME sources and adaptations retain their BSD
license notices and attribution; see [third-party notices](THIRD-PARTY-NOTICES.md).
