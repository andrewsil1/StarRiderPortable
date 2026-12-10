# Binary distribution

Star Rider's original code and procedural bezel are distributed under the
[GNU General Public License version 3](../COPYING) (GPL-3.0-only). The incorporated
MAME components retain their BSD-3-Clause terms and copyright notices.
Each release includes the [third-party notices](../THIRD-PARTY-NOTICES.md),
the corresponding source archive for the release tag, and SHA-256 checksums.

Choose the archive for your platform, extract it, and supply your own game
ROMs and indexed LaserDisc MP4. See the tagged source's
[getting-started guide](../GETTING-STARTED.md) for the asset layout and preparation.
The release archives contain the emulator, an example configuration, the
procedural bezel, and licensing and setup documents. If you want to customize
settings, copy `starrider.conf.example` to `starrider.conf` and edit the copy.

## FFmpeg runtime

Star Rider uses shared libraries from the FFmpeg project. The release build
links to shared FFmpeg built with `libzvbi`, GPL components, and nonfree
components disabled. Install your FFmpeg runtime separately. The emulator and
its source release contain no FFmpeg or SDL2 binaries. Your runtime provider
supplies the corresponding licenses and source. [FFmpeg licensing checklist](https://ffmpeg.org/legal.html)

### Windows x64

Download the x64 FFmpeg 8.1 shared build from BtbN. The tested BtbN build was
`n8.1.3-23-g5c4f5744cd-20261022`, from the
`ffmpeg-n8.1-latest-win64-lgpl-shared-8.1.zip` series. Copy these five DLLs
from one build's `bin` folder into the directory containing `starrider.exe`.

- `avcodec-62.dll`
- `avformat-62.dll`
- `avutil-60.dll`
- `swresample-6.dll`
- `swscale-9.dll`

Run `.\starrider.exe --help` to verify the DLLs load. Run
`.\starrider.exe --assets .\assets` after preparing the game assets.
[FFmpeg downloads](https://ffmpeg.org/download.html) · [BtbN FFmpeg builds](https://github.com/BtbN/FFmpeg-Builds/releases)

### Linux x64

The Linux x64 build targets Ubuntu 24.04. Ubuntu's package manager supplies SDL2
and the required FFmpeg 6.1 shared library ABI.

```sh
sudo apt install libsdl2-2.0-0 libavcodec60 libavformat60 libavutil58 libswresample4 libswscale7
./starrider --help
./starrider --assets "$PWD/assets"
```

The stock Ubuntu 24.04 libraries passed indexed playback and replay testing.
Their optional DVB teletext support pulls in `libzvbi.so.0`, which includes
GPLv2-only code in Ubuntu's package. That runtime test establishes technical
compatibility. Use the build below if you need a runtime with `libzvbi` disabled.
[Ubuntu ZVBI package](https://packages.ubuntu.com/source/noble/zvbi) ·
[ZVBI source license notice](https://github.com/zapping-vbi/zvbi/blob/v0.2.42/src/packet-830.c)

From the corresponding Star Rider source archive, build the same FFmpeg
configuration used for linking. Pick a new directory for the SDK.

```sh
sudo apt install build-essential curl nasm xz-utils libsdl2-2.0-0
bash packaging/release/build-ffmpeg.sh linux-x64 "$HOME/starrider-ffmpeg-6.1"
```

From the extracted binary archive, use that runtime for Star Rider only.

```sh
LD_LIBRARY_PATH="$HOME/starrider-ffmpeg-6.1/sdk/lib" ./starrider --help
LD_LIBRARY_PATH="$HOME/starrider-ffmpeg-6.1/sdk/lib" ./starrider --assets "$PWD/assets"
```

### Raspberry Pi 4 ARM64

Use the Pi 4 archive with 64-bit Batocera 43.1. Its built-in SDL2 and
FFmpeg 7.1.1 libraries supply the tested runtime
(`libavcodec.so.61`, `libavformat.so.61`, `libavutil.so.59`,
`libswresample.so.5` and `libswscale.so.8`). This package targets the
Batocera userspace on Pi 4.

For a standalone launch from the extracted archive:

```sh
./starrider --help
./starrider --assets "$PWD/assets"
```

For an existing Batocera installation, back up the installed `starrider`
before replacing it and use the example configuration as a reference.
The example points at Batocera's standard Star Rider paths. See the
[Linux installation guide](LINUX-INSTALL.md) in the tagged source for
EmulationStation setup.

## How releases are built

The [Release packages workflow](../.github/workflows/release-packages.yml)
runs on demand for validation. A pushed version tag such as `v0.1.0` builds
the three archives and creates a draft GitHub Release with the exact tagged
source and `SHA256SUMS` alongside them. Review and publish the draft in GitHub
after checking the archives. The FFmpeg build script pins the upstream source
versions and hashes and checks that `libzvbi` is disabled before compiling.

A compatible runtime must supply the expected filenames and ABI, and support
indexed MP4 playback using MOV demuxing, H.264 and AAC decoding. The emulator
reports the loaded FFmpeg licenses in `--help`. The license strings describe
the loaded FFmpeg libraries and do not audit their transitive dependencies.
