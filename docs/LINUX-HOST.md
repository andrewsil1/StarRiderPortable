# Interactive Linux host

Star Rider uses SDL2 for display, audio and input, and FFmpeg for video
and audio decoding. See the [configuration reference](OPTIONS.md) for
driver and device settings.

## Build and select backends

Install a C++20 compiler, CMake 3.20 or later, Python 3 and pkg-config.
Use SDL2 2.24 or later and FFmpeg 6 or later, with development packages
that match the runtime libraries on the target system.

On Raspberry Pi OS and other Debian-based systems, run these commands
from the repository root to review and install matching development packages.
The helper stops if installation would change your runtime libraries.

```sh
python3 tools/install_linux_build_deps.py
sudo python3 tools/install_linux_build_deps.py --install
```

Build, test and run with your own asset folder.

```sh
bash tools/build_linux.sh --assets /path/to/assets
ctest --test-dir build-linux-native -C Release --output-on-failure
build-linux-native/starrider --assets /path/to/assets
```

Use `--list-drivers` and `--list-devices` to see the available backends and
controllers. For system-wide or EmulationStation setup, see
[Linux installation](LINUX-INSTALL.md).

### Native Batocera build

For a fresh board, follow [compiler provisioning](BATOCERA-BUILD-SETUP.md#native-compiler-on-batocera) first.

Run this **on the cabinet**, from its source checkout:

```sh
bash tools/build_batocera_native.sh
```

The first build downloads matching FFmpeg and SDL headers and pairs them
with the cabinet's installed libraries. The wrapper checks versions and
hashes before reusing the SDK. If it cannot match a runtime, the build stops.
Vendor-patched libraries may require headers from the same distribution.

The compiler root defaults to `/userdata/system/starrider-native-dev/rootfs`.
Set `STARRIDER_NATIVE_DEV_ROOT` to its parent if you installed it elsewhere.
Only one build can use that root at a time.

The wrapper builds `build-batocera-native/starrider` and runs the runtime
checks, `ldd` and driver listing directly on Batocera. Use `--jobs 2` to limit
parallel builds or `--assets HOST_DIRECTORY` to share assets read-only.
See [Linux installation](LINUX-INSTALL.md) to deploy the result.

For another separately provisioned compiler environment, the generic native
entry point also accepts an explicit verified SDK and a read-only view of the
deployment root:

```sh
bash tools/build_linux.sh --sdk /target-sdk --runtime-root /target-os
```

Explicit SDK paths are strict: missing headers/libraries cannot fall back to
the compiler distribution. The script verifies target OS/library fingerprints
before configuring. Run its resulting `linux_runtime_checks` on the actual
deployment OS; a successful compiler-environment build alone is insufficient.

Optimized builds enable CMake interprocedural (link-time) optimization by default
across the core, CPU and peripheral libraries. Keep those libraries
and the executable in the same Release/LTO build.
For GCC compiler paths containing spaces, the project automatically uses
serial LTO (`-flto=1`) in both the IPO capability check and generated target
rules. This avoids GCC's parallel-link makefile path-quoting issue while
retaining LTO. Propagation into the isolated check requires CMake 3.24+.
An explicitly supplied `CMAKE_USER_MAKE_RULES_OVERRIDE_CXX` is preserved;
such a custom override owns its compiler rules, including this adjustment.
Other compiler paths retain CMake's normal LTO settings. No separate deployment
linker flags are needed. This changes compiler optimization, not board clock
rates or device service boundaries.
Use `-DSTARRIDER_ENABLE_IPO=OFF` for an explicit toolchain troubleshooting build.
Existing build-directory caches retain their selection; migrate an older opt-out
with `-DSTARRIDER_ENABLE_IPO=ON`. Debug is unchanged unless separately configured.

### Cross-compilation from WSL/Linux

Follow the complete [cross compiler and target SDK setup](BATOCERA-BUILD-SETUP.md#cross-compilation-from-wsl-or-linux).
`tools/build_batocera.sh` takes explicit `--target-sdk`, optional `--compiler`,
`--sysroot`, `--cmake`, and `--build-dir` paths. It defaults to a persistent
`build-batocera/` under the checkout. No repository-local SDK directories or
temporary source aliases are required. Validate the resulting ARM executable
on the deployment OS; cross-build success alone does not prove runtime compatibility.

Backend selection is explicit or automatic. `--video-driver auto` preserves SDL's
environment/selection. `wayland` connects to the current compositor, including
Sway, through its inherited `WAYLAND_DISPLAY`/`XDG_RUNTIME_DIR`. `x11` uses the
current X display. `kmsdrm` is for a session with direct DRM access and no compositor
owning the display; `--drm-device N` selects its DRM card. Availability depends on
how the distro built SDL and on the session's permissions. See
[SDL driver selection](https://wiki.libsdl.org/SDL2/SDL_HINT_VIDEODRIVER) and
[KMS device selection](https://wiki.libsdl.org/SDL2/SDL_HINT_KMSDRM_DEVICE_INDEX).

Indexed playback uses `opengles2` by default. Select `opengl` for desktop GL.
The renderer composes the native overlay and indexed disc at the current
drawable's centered 4:3 viewport. See [display composition](DISPLAY-COMPOSITION.md).
It runs the core at 60000/1001 fields/s; blocking presentation/device behavior
can still miss deadlines. The first delivered field establishes the host pacing
epoch, so cold decoder/driver startup does not leave permanent scheduling debt.
Later deadlines retain the exact rational cadence; timing recovery rebases only
after a delay over 250 ms. Neither operation changes emulated time or sample counts.

Board execution runs on one joined worker, retaining both CPUs and their
peripherals in their existing emulated order. Image preparation and audio
decoding/mixing run on main by default. With `--prepare-ahead=on`, a second
worker owns preparation, allowing it to continue during main-thread device waits.
SDL events and device submission stay on main. Captured inputs,
bezel state, visible VGG state and sound blocks stay associated with their field.
Each worker permits one outstanding job; two output buffers recycle only after
presentation returns. Normal runs consume every field in order.

`--prepare-ahead=on` opts into the extra preparation stage. It adds
one field of guest lookahead (about 16.68 ms) relative to that path; it can add
that much input latency. It improves overlap, not emulated clock rates. With
four or more CPUs in the inherited allowed set, the host assigns one to the
board worker and lets companion threads inherit the remainder.
`--worker-affinity=off` leaves placement to the OS. Smaller allowed sets remain
shared automatically. Placement affects this process only, and the original
main-thread mask is restored on exit; priorities and governor settings are unchanged.

Shutdown joins preparation and board workers before saving NVRAM or destroying
borrowed state. Explicit cancellation may abandon up to two lookahead fields;
finite normal runs compute exactly the requested count. See
[shared ownership contracts](HOST-INTERFACES.md).

Audio supports SDL's installed ALSA/PulseAudio/PipeWire/etc. backends. Use
`--audio-driver` and an exact `--audio-device` name from `--list-devices`.
`--audio-buffer-samples` controls device buffering; `--audio-queue-ms` bounds
the producer queue. `--no-audio` keeps decoding/mixing while opening no device.
SDL's queue statistics describe its software queue, not DAC position; they cannot
prove physical-output latency or absence of hardware underruns.

## Configuration

The SDL host reads `starrider.conf` in its working directory, or the file selected
by `--config FILE`. `--no-config` skips loading. An explicitly selected missing
file is an error. Config settings are applied before CLI settings regardless of
where `--config` appears. [The default template](../starrider.conf) documents every
runtime option and binding with commented defaults. Config selection itself is
only a command-line operation; config files cannot include other files.

Use one `option-name = value` per line, without the command-line `--` prefix.
Leading/trailing whitespace is ignored. Blank lines and lines starting with `#`
are ignored. Values are literal, without quotes, escaping or inline comments;
spaces and embedded `#` are preserved for device names and occurrence selectors.
Paths resolve against the working directory, as CLI paths do.

The [foreground filter](OPTIONS.md#foreground-filter) softens riders and text
by default. Set `foreground-filter = off` in the config file or pass
`--foreground-filter off` for sharp edges. Adjust `foreground-sigma-x` and
`foreground-sigma-y` to change the horizontal and vertical spread.

Boolean switches use `on`/`off` in config. CLI switches also accept `=on`/`=off`,
so `--no-audio=off` restores audio even if config has `no-audio = on`.
`frames = 0` means unlimited. Indexed replay and field metrics also work in Release builds.
Invalid config entries report the file and line; final cross-option/calibration
validation runs after CLI overrides.

Repeated `bind` entries add alternatives for an action. A CLI `--bind` replaces
all config bindings for that action, retaining unrelated actions; subsequent CLI
occurrences add alternatives. Repeated joystick aliases use the last selector,
with CLI selectors replacing config selectors. A positional CLI asset directory
also overrides configured `assets`.

## Input and state

See [cabinet controls](CABINET-CONTROLS.md) before binding analog axes. Bind a
stable device path or GUID/name occurrence instead of relying on enumeration order:

```sh
starrider --test-inputs --joystick stick=path:/dev/input/by-id/DEVICE-event-joystick \
  --steering-axis stick:0
starrider /path/to/assets --joystick wheel=guid:GUID --steering-axis wheel:0 \
  --bind coin=button:wheel:2 --bind start1=button:wheel:3 \
  --bind quit='button:wheel:6&button:wheel:3'
```

`--bind` replaces an action's defaults on its first occurrence and adds alternatives
on subsequent occurrences. `&` combines simultaneous sources. Sources include
keys, joystick buttons/axis directions/hats, mouse buttons and relative motion;
`none` clears an action. Prefix a source with `!` to require it released;
for example, `turbo=key:Z&!key:Left Shift` and
`test=key:Z&key:Left Shift` separate ordinary and shifted actions.
Chords do not automatically consume their component inputs: add released-source
conditions when the modifier would otherwise also trigger an ordinary action. `--help` lists all actions and syntax. `--test-inputs`
uses no ROM/media files. Add `--video-driver none` for joystick inspection over
SSH without a window/compositor; this mode has no keyboard/mouse window events
or window-focus gate. It also works with `--list-devices --no-audio` for input
inventory. Focus loss in windowed mode releases controls unless `--background-input`
was explicitly selected. Device reconnection reopens the selected alias.

Combined joystick mode follows the steering alias: forward vertical travel gives
16-position throttle, center releases both, and backward travel selects all four
brake switch combinations from the configurable threshold to full brake at 90%.
Full forward throttle is also reached by 90% travel. `--drive-axis` overrides or
disables the paired axis; `--drive-calibration` sets forward/center/back stops. A separate
`--throttle-axis` disables automatic combined mode. See the calibration guide
for details and the distinction between host thresholds and original opto geometry.

Defaults retain arrow keys, Z turbo, 1/2 start, 3 coin, Q test, W advance,
E reset, Escape quit, F1 bezel toggle. First-joystick axis 0 is absolute steering;
its paired axis 1 controls throttle/brake; buttons 0, 2, 3 and 4 are turbo/start1/start2/coin. Explicit aliases are recommended
for cabinets with multiple joystick interfaces. For analog steering, configure
the joystick firmware to report continuous axis positions.

NVRAM writes to `--nvram FILE`, otherwise `$XDG_STATE_HOME/starrider/NVRAM-modern.bin`
or `$HOME/.local/state/starrider/NVRAM-modern.bin`. On first launch the supplied
asset NVRAM seeds the state; subsequent launches read the separate state file.
Exit writes a temporary file then renames it over that state file. `--no-save`
prevents writes. SIGINT/SIGTERM request ordinary shutdown. `--frames N` bounds
a run without changing emulation cadence.

## Batocera Ports

Use an ARM64 executable linked against the FFmpeg and SDL runtime supplied by
your Batocera installation. The launch
script should inherit the existing graphical session's environment; it must not
start another compositor or replace Batocera's global controller mappings.
An example is provided at [packaging/batocera/Star Rider.sh](../packaging/batocera/Star%20Rider.sh).
It expects the binary/assets under `/userdata/roms/ports/starrider/` and saves
under `/userdata/saves/starrider/`. Place the accompanying
[cabinet config](../packaging/batocera/starrider.conf) beside the binary. The
launcher explicitly selects that file and passes through CLI overrides.
The Batocera installer registers a separate Star Rider system using `packaging/batocera/es_systems_starrider.cfg`, with the launcher and `gamelist.xml` under `/userdata/roms/starrider/`. See [installation](LINUX-INSTALL.md) for paths and supported options.

The sample uses the standard SDL keyboard and joystick controls. To choose a
specific controller, run `--list-devices` and use its name, GUID or device
path in your `joystick` setting.

Compiled driver availability is not proof of functional graphics/audio/input on
a particular board. Hardware gameplay performance, display timing and physical
control acceptance must be reported separately from cross builds and virtual tests.

See [indexed LaserDisc video](PRODUCTION-VIDEO.md) for media requirements.

## WSL2 and WSLg

WSL2 graphical launches need a functioning WSLg session. Its PulseAudio server
provides audio; WSL normally has no native ALSA card. In WSL, inspect:

```sh
printf '%s\n' "$DISPLAY" "$WAYLAND_DISPLAY" "$PULSE_SERVER"
test -S /mnt/wslg/PulseServer && echo 'WSLg audio socket present'
build-linux-native/starrider --list-drivers
```

WSLg may need several seconds after distribution startup to create the socket;
wait and check again before treating its absence as a failure.
When the socket is present, select `audio-driver = pulseaudio` if automatic
selection falls through to ALSA. If the advertised socket is missing, close
WSL applications and run `wsl --shutdown` from Windows PowerShell, then reopen
WSL and check again. This stops all WSL distributions, so save their work first.
If it remains absent, inspect `/mnt/wslg/pulseaudio.log`, `/mnt/wslg/stderr.log`
and your WSLg configuration; see [Microsoft's WSLg audio/debug options](https://github.com/microsoft/wslg/wiki/WSLg-Configuration-Options-for-Debugging).
Do not change the game's assets or install an ALSA card workaround for a missing
WSLg server. `--no-audio` allows a visual launch check, but does not validate sound.
