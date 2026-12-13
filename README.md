# Star Rider

This is a modern hardware emulator for the Williams "Star Rider" game, written in C++20 and not translated from any other known Star Rider implementation.  It does use many learnings from my PR-pending MAME driver for the same game, but optimized specifically for performance and visual enhancement rather than MAME's preferred strict hardware emulation accuracy. This port uses the BSD-licensed MAME MC6809E CPU and peripheral implementations, and provides accelerated graphics for Windows and Linux.

## Getting started

Follow [Getting Started](GETTING-STARTED.md) to download a binary for Windows,
Ubuntu, or Raspberry Pi 4 with Batocera, add your Star Rider ROMs and indexed
LaserDisc MP4, and launch the game. 

## Please note that all versions have prerequisites 
You must install FFMPEG runtimes, Star Rider ROMs, and the required MP4 file, which are not included in this distribution.
See the [Binary-Distribution](docs/BINARY-DISTRIBUTION.md) for further information as to what to download.

For a source build, see [Build from source](GETTING-STARTED.md#build-from-source-optional).

## Further reading

- [Windows options](docs/WINDOWS-HOST.md) · [Linux options](docs/LINUX-HOST.md) · [Cabinet controls](docs/CABINET-CONTROLS.md)
- [Command-line and config reference](docs/OPTIONS.md) · [Display and filtering](docs/DISPLAY-COMPOSITION.md)
- [Emulation details and limitations](docs/EMULATION-OVERVIEW.md)

This emulator uses known measured hardware values where possible, but many constants and timing behaviors remain best guesses relative to the original cabinet.

Star Rider's original code and procedural bezel are licensed under the [GNU General Public License version 3](COPYING) (GPL-3.0-only). The incorporated MAME components retain their BSD-3-Clause terms. See the
[third-party notices](THIRD-PARTY-NOTICES.md).
