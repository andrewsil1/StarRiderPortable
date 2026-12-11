# Installing a binary release

Choose your system's archive from the [Star Rider releases page](https://github.com/andrewsil1/StarRiderPortable/releases)
or sign in to GitHub and download its `package-*` artifact from a successful
[Release packages run](https://github.com/andrewsil1/StarRiderPortable/actions/workflows/release-packages.yml)
for the version tag. For an Actions download, unzip the outer ZIP to get the archive listed below.

| System | Archive | Runtime |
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

## Raspberry Pi 4 with Batocera

Extract `starrider-pi4-arm64.tar.gz` to persistent storage on the Pi. For example, run this from the folder containing the download.

```sh
tar -xzf starrider-pi4-arm64.tar.gz -C /userdata/system
```

The executable is then in `/userdata/system/starrider-pi4-arm64`. Batocera provides the runtime libraries. If you use EmulationStation to launch games, the frontend setup is in `docs/LINUX-INSTALL.md` in the release's `starrider-source.tar.gz`.

## Game files and first launch

Open the folder containing the executable. Inside its `assets` folder, create `roms` and `video`. Copy your extracted Star Rider ROMs into `roms` and your indexed LaserDisc MP4 into `video` under the name `StarRider_Indexed.mp4`. The archive already includes the bezel in `assets/frontal`. The full ROM filename checklist is in `GETTING-STARTED.md` in `starrider-source.tar.gz`.

From the folder containing the executable, launch the game with the command for your system.

| System | Command |
| --- | --- |
| Windows (PowerShell) | `.\starrider.exe --assets assets` |
| Ubuntu | `./starrider --assets assets` |
| Batocera (graphical session) | `./starrider --assets assets --video-driver wayland --renderer opengles2` |

To keep your settings between launches, copy `starrider.conf.example` to `starrider.conf` beside the executable and set `assets = assets`, or give the path to your existing asset folder. The Batocera sample saves scores and settings under `/userdata/saves/starrider/` and uses the standard keyboard and joystick controls. Once the config points to your assets, you can launch from that folder without arguments.
