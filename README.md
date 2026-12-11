# Star Rider

Star Rider is a C++20 hardware emulator using the BSD-licensed MAME MC6809E CPU and
peripheral implementations, with accelerated graphics for Windows and Linux.

## Install a binary package

Sign in to GitHub and open the [v0.2.0 package build](https://github.com/andrewsil1/StarRiderPortable/actions/runs/48725960802).
Under **Artifacts**, download the package for your system. Unzip the Actions
download, then extract the Star Rider archive inside it. For published
releases, download the archive directly from [Releases](https://github.com/andrewsil1/StarRiderPortable/releases).

| System | Actions artifact | Runtime setup |
| --- | --- | --- |
| Windows x64 with Direct3D 11 | `package-windows-x64` | [Copy the five FFmpeg 8.1 DLLs beside the executable](docs/BINARY-DISTRIBUTION.md#windows-x64) |
| Ubuntu 24.04 x64 | `package-linux-x64` | [Install the SDL2 and FFmpeg runtime packages](docs/BINARY-DISTRIBUTION.md#ubuntu-2404-x64) |
| Raspberry Pi 4 with 64-bit Batocera 43.1 | `package-pi4-arm64` | [Extract to persistent storage](docs/BINARY-DISTRIBUTION.md#raspberry-pi-4-with-batocera). Batocera supplies the libraries. |

### Add your game files and launch

In the extracted package, put your [Star Rider ROM files](GETTING-STARTED.md#asset-checklist)
in `assets/roms/` and your indexed LaserDisc MP4 in `assets/video/StarRider_Indexed.mp4`.
The bezel is included in `assets/frontal/`. From the folder containing the executable, run:

| System | Launch command |
| --- | --- |
| Windows PowerShell | `.\starrider.exe --assets assets` |
| Ubuntu | `./starrider --assets assets` |
| Batocera graphical session | `./starrider --assets assets --video-driver wayland --renderer opengles2` |

### Indexed LaserDisc media

Supply a 720×524 H.264/AAC MP4 with the embedded Star Rider field-data track.
All three platforms accept 4:2:0 and 4:2:2. Use `--rf-media /path/to/disc.mp4`
if you keep the file elsewhere. The embedded track provides the Manchester
records and their publication timing. See the [media requirements](docs/PRODUCTION-VIDEO.md).

## Build from source (optional)

Run these commands from the source tree's root. Replace the example paths with
your asset directory and SDK location.

**Windows (PowerShell).** Install Python 3.11 or newer, the x64 MSVC C++ tools,
Windows SDK, CMake 3.20+ with support for your Visual Studio generator,
and an x64 FFmpeg 6+ shared development SDK with matching headers, import
libraries and DLLs. The script builds Release and runs its configured tests.
[Windows build setup](GETTING-STARTED.md#windows)

```powershell
./Build-StarRider.ps1 -FFmpegRoot C:/tools/ffmpeg-sdk -AssetDirectory C:/games/starrider-assets
if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
./Start-StarRider.ps1 -AssetDirectory C:/games/starrider-assets
```

**Desktop Linux.** Install a C++20 compiler, CMake 3.20 or newer, Python 3,
pkg-config and the SDL2 2.24+ and FFmpeg 6+ development packages.
[Linux build setup](GETTING-STARTED.md#non-sbc-fully-featured-linux)

```sh
bash tools/build_linux.sh --assets "$HOME/games/starrider-assets" &&
ctest --test-dir build-linux-native -C Release --output-on-failure &&
build-linux-native/starrider --assets "$HOME/games/starrider-assets"
```

**Raspberry Pi.** Pi OS uses the native Linux build. Batocera uses its
[board-specific compiler setup and build wrapper](GETTING-STARTED.md#sbc--raspberry-pi-linux).

## Play

All hosts start in desktop fullscreen at the current display resolution. Use
`--fullscreen off` or set `fullscreen = off` in your config for a window.
Normal play saves NVRAM. Replay, recording and metrics require `--no-save`.
Leave vertical sync enabled for play.

To customize display, audio or controllers, follow the
[configuration and control mapping guide](GETTING-STARTED.md#control-mapping-reference).
For EmulationStation, use the [integration guide](GETTING-STARTED.md#emulationstation-integration).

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
- [Command-line and config reference](docs/OPTIONS.md) · [Display and filtering](docs/DISPLAY-COMPOSITION.md)
- [Emulation details and limitations](docs/EMULATION-OVERVIEW.md)

This remains a development emulator; original-board timing and physical
sound/video equivalence are not established.

Star Rider's original code and procedural bezel are licensed under the
[GNU General Public License version 3](COPYING) (GPL-3.0-only). The incorporated
MAME components retain their BSD-3-Clause terms. See the
[third-party notices](THIRD-PARTY-NOTICES.md).
