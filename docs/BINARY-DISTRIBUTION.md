# Installing a binary release

Download the archive for your system from [Star Rider releases](https://github.com/andrewsil1/StarRiderPortable/releases).

If you're downloading from [GitHub Actions](https://github.com/andrewsil1/StarRiderPortable/actions/workflows/release-packages.yml),
sign in, open the successful run for your version tag and download the matching
`package-*` artifact. Unzip it to find the archive listed below.

| System | Archive | Runtime dependencies |
| --- | --- | --- |
| Windows x64 with hardware Direct3D 11 | `starrider-windows-x64.zip` | FFmpeg 8.1 shared DLLs |
| Ubuntu 24.04 x64 | `starrider-linux-x64.tar.gz` | SDL2 and FFmpeg 6.1 from Ubuntu |
| Raspberry Pi 4 running 64-bit Batocera 43.1 | `starrider-pi4-arm64.tar.gz` | Batocera includes SDL2 and FFmpeg 7.1.1 |

## Windows x64

1. Extract `starrider-windows-x64.zip` to a folder where you can save your settings.
2. Download `ffmpeg-n8.1-latest-win64-lgpl-shared-8.1.zip` from the [FFmpeg Builds releases page](https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases).
3. Open the FFmpeg archive's `bin` folder and copy these five files into the folder containing `starrider.exe`.

   ```text
   avcodec-62.dll
   avformat-62.dll
   avutil-60.dll
   swresample-6.dll
   swscale-9.dll
   ```

## Ubuntu 24.04 x64

Install the runtime libraries from Ubuntu's package repositories, then extract the Star Rider archive.

```sh
sudo apt install libsdl2-2.0-0 libavcodec60 libavformat60 libavutil58 libswresample4 libswscale7
tar -xzf starrider-linux-x64.tar.gz
```

The executable is in the extracted `starrider-linux-x64` folder.

## Raspberry Pi 4 with Batocera (likely other 64-bit Pi Linux OSes as well)

From the download folder on the Pi, extract the archive to persistent storage.

```sh
tar -xzf starrider-pi4-arm64.tar.gz -C /userdata/system
```

The executable is in `/userdata/system/starrider-pi4-arm64`.

## Game files and first launch

In the folder containing the executable, create these two folders and add your files.

- `assets/roms/` — extracted Star Rider ROMs
- `assets/video/` — your indexed LaserDisc MP4, named `StarRider_Indexed.mp4`

The bezel is included. For the full ROM checklist and EmulationStation setup,
see `GETTING-STARTED.md` in the release's `starrider-source.tar.gz`.

Run the command for your system from the folder containing the executable.

| System | Command |
| --- | --- |
| Windows (PowerShell) | `.\starrider.exe --assets assets` |
| Ubuntu | `./starrider --assets assets` |
| Batocera (graphical session) | `./starrider --assets assets --video-driver wayland --renderer opengles2` |

To launch without arguments, copy `starrider.conf.example` to `starrider.conf`
beside the executable. Set `assets = assets` or enter the path to your existing
asset folder. The Batocera sample saves scores and settings in `/userdata/saves/starrider/`.
