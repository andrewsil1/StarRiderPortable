# Star Rider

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

Supply the original game ROMs and `StarRider_Xvid.avi` capture separately.
Keep game data outside the clone using the [asset checklist](GETTING-STARTED.md#asset-checklist).
The project supplies an original procedural bezel in `artwork/frontal-hd.bmp`.
Copy it to your asset directory's `frontal/` folder. Windows builds and Linux
installation supply it when no HD bezel is already present. See its
[provenance](artwork/PROVENANCE.md).

If you already have the prepared MP4 and all four matching sidecars, copy
that complete bundle into your asset directory's `video/` folder and skip conversion.
Otherwise, install **Python 3.11+** and **ffmpeg/ffprobe** on PATH, then run
this one-time conversion to a fresh destination (adjust paths):

```sh
python -m pip install -r tools/requirements-video-cleanup.txt
python tools/prepare_pattern_video.py /path/to/StarRider_Xvid.avi /path/to/staging/video/StarRider_H264.mp4
```

Continue only if conversion succeeds. Copy all five generated files into your
asset directory's `video/` folder. The tool removes disposable intermediates
after success. For Linux Python environment setup, verification or rebuilding,
see [media preparation](docs/VIDEO-CLEANUP.md).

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
- [Media preparation](docs/VIDEO-CLEANUP.md) · [Display and filtering](docs/PRODUCTION-VIDEO.md)
- [Emulation details and limitations](docs/EMULATION-OVERVIEW.md)

This remains a development emulator; original-board timing and physical
sound/video equivalence are not established.

Historical project inspiration: Joseba Epalza and SynaMax. The executable uses
the MAME backend exclusively. MAME sources and adaptations retain their BSD
license notices and attribution; see [third-party notices](THIRD-PARTY-NOTICES.md).
