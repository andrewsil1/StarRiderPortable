# Linux and EmulationStation installation

Installation copies the built executable, supplied local ROM/media assets,
default runtime configuration, launcher and text game metadata. The bundled
procedural HD bezel fills a missing HD artwork file; supplied or installed HD
overrides are preserved. Standalone CMake installation installs the bundled
bezel first, then overlays any supplied assets. It registers a Star Rider system for the next EmulationStation
restart. It does not download game assets, restart ES, or reboot the machine.

## Build scripts

On Batocera, run from the cabinet checkout as root:

```sh
bash tools/build_batocera_native.sh --assets /path/to/local/assets --install
```

Use `--install-dry-run` instead of `--install` to inspect the plan. If `--assets`
is omitted, installation looks in the checkout's `assets`, then the existing installation's assets directory.
The compiler wrapper always installs through the actual Batocera namespace,
after verifying the new executable against its runtime libraries.

On RetroPie/Raspberry Pi OS, with build dependencies already installed:

```sh
sudo bash tools/build_linux.sh --assets /path/to/local/assets --install \
  --install-profile retropie --install-home /home/arcade
```

The ES user is normally detected from `SUDO_USER` or a single home containing
RetroPie/ES. `--install-home` makes the choice explicit. Files and writable state
directories use that user's ownership when the user/home is available; shared
parent directories retain their ownership. With several ES users, install for
each explicitly. Other ES installations can select `--install-profile
emulationstation`, `--install-home`, `--install-roms-dir` and optionally
`--install-es-config`. Unsupported layouts are not guessed.

After [provisioning the cross compiler and target SDK](BATOCERA-BUILD-SETUP.md#cross-compilation-from-wsl-or-linux),
the WSL/Linux cross-build script supports staging a Batocera installation:

```sh
bash tools/build_batocera.sh --target-sdk /path/to/batocera-target-sdk \
  --assets /path/to/local/assets \
  --install --install-root /tmp/starrider-package
```

This produces a target filesystem tree; it does not copy files over SSH or
install ARM binaries into WSL's live system. A live Batocera install is rejected
on a non-Batocera host. Installation always builds `starrider`, even if the
requested build targets only selected a check executable.

## CMake / Make install

On a native target, CMake's generated `install` target uses the same installer:

```sh
cmake -S . -B build-linux-native -DCMAKE_BUILD_TYPE=Release \
  -DSTARRIDER_INSTALL_PROFILE=auto -DSTARRIDER_INSTALL_ASSETS=/path/to/local/assets
cmake --build build-linux-native --parallel 2
sudo cmake --install build-linux-native --config Release
# With Unix Makefiles, make -C build-linux-native install is equivalent.
```

Deployment cache options are `STARRIDER_INSTALL_PROFILE` (`auto`, `batocera`,
`retropie`, `emulationstation`, or `standalone`), `STARRIDER_INSTALL_ASSETS`,
`STARRIDER_INSTALL_HOME`, `STARRIDER_INSTALL_ROMS_DIR`,
`STARRIDER_INSTALL_ES_CONFIG`, `STARRIDER_INSTALL_CONFIG_TEMPLATE` and
`STARRIDER_INSTALL_DRY_RUN`. `auto` detects Batocera/RetroPie; generic ES needs an
explicit profile and ROM directory. `CMAKE_INSTALL_PREFIX` applies to
`standalone`; frontend profiles use their distro locations instead.

`standalone` retains a conventional prefix install: `bin/starrider`,
`share/starrider/starrider.conf.example`, and optional
`share/starrider/assets`. It does not register ES and excludes NVRAM/dump files.
Use this for plain Linux machines without ES.

Staging uses standard `DESTDIR`, or `--install-root` with a build script:

```sh
DESTDIR=/tmp/starrider-package cmake --install build-linux-native --config Release
```

Choose the target profile/home explicitly for an empty staging tree when the
build host differs from the deployment OS. Staged configs/launchers contain
**deployment** paths, not staging paths. Staging refuses directory symlinks that
would escape `DESTDIR`. The standalone prefix install uses CMake's normal
installation semantics rather than the ES installer's update/backup policy.

For a compiler chroot, use the outer Batocera wrapper's `--install`. Running
`make install` inside the tool environment without a staging root is not a
Batocera deployment; the installer rejects a live Batocera profile on that OS.

## Layouts

| Resource | Batocera | RetroPie |
| --- | --- | --- |
| Executable and game assets | `/userdata/roms/ports/starrider/` | `/opt/retropie/ports/starrider/` |
| Active config | `…/ports/starrider/starrider.conf` | `/opt/retropie/configs/starrider/starrider.conf` |
| ES launcher, metadata and artwork | `/userdata/roms/starrider/` | `~/RetroPie/roms/starrider/` |
| ES registration | `/userdata/system/configs/emulationstation/es_systems_starrider.cfg` | `~/.emulationstation/es_systems.cfg` |
| NVRAM and install backups | `/userdata/saves/starrider/` | `~/.local/state/starrider/` |
| Log | `/userdata/system/logs/starrider.log` | `~/.local/state/starrider/starrider.log` |

RetroPie's `~/.emulationstation` normally points to
`/opt/retropie/configs/all/emulationstation`; the existing directory symlink is
honored on a live system. When making a new custom ES config, the installer
starts from the existing RetroPie custom config or `/etc/emulationstation` and
merges only the Star Rider system. Other systems are retained. As with any
RetroPie custom ES config, later distro-added systems may need merging from the
updated stock file.

Batocera uses its separate overlay file. Its existing Carbon-dependent Star
Rider theme is supplied when Carbon is present. Other installations get a
self-contained system-local theme; no global theme files are changed.

## Updates and state

- Existing `starrider.conf` is preserved. The latest generated defaults are
  written as `starrider.conf.dist`, with deployment assets/NVRAM paths and a
  fullscreen default. An explicit configuration template can be supplied to
  the Python installer or CMake.
- Existing themes are preserved; `theme.xml.dist` supplies the new default.
  Existing game metadata fields, including user labels/play counts, are kept;
  missing Star Rider metadata is added.
- Local NVRAM seeds are copied only when absent. Existing asset seeds and
  persistent NVRAM are never replaced. Dump files are excluded.
- Changed managed files are backed up under `install-backups/<UTC timestamp>`
  in the state directory. Files are published with atomic replacement; copy or
  publish errors roll already-published files back. Backups remain for review.
  An install receipt is saved as `install-manifest.json`.
- A live install checks executable library resolution before copying. Staging
  does not execute the target executable and can therefore package a cross-build.

Exit ES before updating its files when practical, then start it again normally.
The installer does not trigger a restart. This avoids an exiting frontend
writing stale in-memory metadata over an update.

Reference conventions: [Batocera custom systems](https://wiki.batocera.org/emulationstation:customize_systems),
[RetroPie custom systems](https://github.com/RetroPie/RetroPie-Docs/blob/master/docs/Add-a-New-System-in-EmulationStation.md),
and [RetroPie ES config/theme lookup](https://github.com/RetroPie/EmulationStation/blob/master/es-app/src/SystemData.cpp).

## Prepared media and filter defaults

Generate final cleaned media on a desktop from the original AVI using the
[one-step production cleaner](VIDEO-CLEANUP.md), or supply its complete verified
MP4 plus four sidecars. The cleaner generates its own global reference; manual
reference preparation is optional. Offline NumPy/OpenCV dependencies are not
runtime prerequisites. Normal auto sampling selects bilinear on ARM Linux and
cached cubic on x86 Linux. `video-filter = cubic|bilinear|none` overrides it;
none restores legacy CPU/nearest sampling and is never automatic.
