# Binary distribution

Star Rider's original code and procedural bezel are distributed under the
[GNU General Public License version 3](../COPYING) (GPL-3.0-only). The incorporated
MAME components retain their BSD-3-Clause terms and copyright notices.
Each release includes the [third-party notices](../THIRD-PARTY-NOTICES.md),
the corresponding source archive for the release tag, and SHA-256 checksums.

Download the platform archive and `SHA256SUMS` from the same release.
Extract the archive into a new directory. It includes the procedural bezel
in `assets/frontal/frontal-hd.bmp`. Put your extracted game ROMs in
`assets/roms/` and your indexed LaserDisc MP4 at `assets/video/StarRider_Indexed.mp4`.
You can also point `--assets` at an existing complete asset directory or use
`--rf-media` to select the indexed MP4 separately. The full asset checklist
is in `GETTING-STARTED.md` inside `starrider-source.tar.gz`.

Run the emulator from the directory containing the executable. For custom
settings, copy `starrider.conf.example` to `starrider.conf` and edit the copy.
The smoke tests below use `--no-config` and `--no-save` to run independently
of your configuration and preserve scores and operator settings.

## FFmpeg runtime

Star Rider uses shared libraries from the FFmpeg project. The release build
links to shared FFmpeg built with `libzvbi`, GPL components, and nonfree
components disabled. Install your FFmpeg runtime separately. The emulator and
its source release contain no FFmpeg or SDL2 binaries. Your runtime provider
supplies the corresponding licenses and source. [FFmpeg licensing checklist](https://ffmpeg.org/legal.html)

### Windows x64

Download the x64 FFmpeg 8.1 shared build from BtbN. The tested BtbN build was
`n8.1.3-23-g5c4f5744cd-20261022`, from the
`ffmpeg-n8.1-latest-win64-lgpl-shared-8.1.zip` series. Use all five DLLs
from the same build.
[FFmpeg downloads](https://ffmpeg.org/download.html) · [BtbN FFmpeg builds](https://github.com/BtbN/FFmpeg-Builds/releases)

From the download directory in PowerShell, verify the ZIP and extract it to
a fresh folder. Set `$ffmpegBin` to the extracted shared build's `bin` folder.

```powershell
$archive = 'starrider-windows-x64.zip'
$entry = @(Select-String -LiteralPath SHA256SUMS -Pattern '^([0-9a-f]{64})  starrider-windows-x64\.zip$')
if ($entry.Count -ne 1 -or (Get-FileHash $archive).Hash -ne $entry[0].Matches[0].Groups[1].Value) {
    throw 'Windows archive checksum missing or incorrect'
}
$install = Join-Path $PWD 'starrider-smoke'
if (Test-Path $install) { throw 'Choose a new installation folder' }
Expand-Archive -LiteralPath $archive -DestinationPath $install -ErrorAction Stop
Set-Location (Join-Path $install 'starrider-windows-x64')
$ffmpegBin = 'C:\tools\ffmpeg\bin'
foreach ($dll in 'avcodec-62.dll','avformat-62.dll','avutil-60.dll','swresample-6.dll','swscale-9.dll') {
    Copy-Item -LiteralPath (Join-Path $ffmpegBin $dll) -Destination . -ErrorAction Stop
}
.\starrider.exe --no-config --help
if ($LASTEXITCODE -ne 0) { throw 'FFmpeg loader check failed' }
```

Help should print five FFmpeg library license lines. With your prepared
assets, run the following bounded test on a Windows desktop with a hardware
D3D11 adapter and an active playback endpoint. Set the path to your asset
directory. The emulator opens a window and initializes shared audio.

```powershell
.\starrider.exe --no-config --assets 'C:\games\starrider-assets' --no-save --fullscreen off --real-time-startup --frames 180
if ($LASTEXITCODE -ne 0) { throw 'Windowed playback failed' }
```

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

From the download directory on the Pi, verify the archive, extract it to
persistent storage in a fresh directory, and inspect the runtime dependencies.

```sh
set -e
awk '$2 == "starrider-pi4-arm64.tar.gz"' SHA256SUMS | sha256sum -c -
install_dir=$(mktemp -d /userdata/system/starrider-smoke-XXXXXX)
tar -xzf starrider-pi4-arm64.tar.gz -C "$install_dir"
cd "$install_dir/starrider-pi4-arm64"
linkage=$(ldd -r ./starrider 2>&1)
printf '%s\n' "$linkage"
if printf '%s\n' "$linkage" | grep -E 'not found|undefined symbol'; then exit 1; fi
./starrider --no-config --help
```

Help should print five FFmpeg library license lines. In the active graphical
session, run a bounded playback test with your prepared asset directory.
When launching over SSH, use the running compositor's `XDG_RUNTIME_DIR`
and `WAYLAND_DISPLAY` values.

```sh
./starrider --no-config --assets /userdata/roms/ports/starrider/assets \
  --video-driver wayland --renderer opengles2 --no-save --real-time-startup --frames 180
```

For an existing Batocera installation, back up the installed `starrider`
before replacing it and use the example configuration as a reference.
The example uses cabinet-specific joystick selectors and Batocera paths.
For EmulationStation setup, see `docs/LINUX-INSTALL.md` in the source archive.

## How releases are built

The Release packages workflow (`.github/workflows/release-packages.yml` in
the source tree) runs on demand for validation. A pushed version tag builds
the three archives and creates a draft GitHub Release with the exact tagged
source and `SHA256SUMS` alongside them. Review and publish the draft in GitHub
after checking the archives. The FFmpeg build script pins the upstream source
versions and hashes and checks that `libzvbi` is disabled before compiling.
A manual run with a release tag checks out that tag for the SDK, emulator
and source archive. GitHub reports the revision containing the dispatched
workflow separately from the tag checked out by those jobs.

A compatible runtime must supply the expected filenames and ABI, and support
indexed MP4 playback using MOV demuxing, H.264 and AAC decoding. The emulator
reports the loaded FFmpeg licenses in `--help`. The license strings describe
the loaded FFmpeg libraries and do not audit their transitive dependencies.
