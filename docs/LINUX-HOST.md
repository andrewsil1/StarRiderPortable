# Interactive Linux host

See the grouped [command-line and config reference](OPTIONS.md) for all options,
platform differences and immediate `--help` / `/?` usage.

`starrider` uses SDL2 for the native window/event loop, keyboard/mouse and raw
joystick input, streaming ARGB8888 texture presentation, BMP loading and queued
48 kHz stereo audio. FFmpeg performs MP4 demux/decode. The shared core and image
pipeline are the same ones used by the Windows D3D11/WASAPI host.

## Build and select backends

Build scripts accept `--install` and `--install-dry-run`; CMake/Make also expose
an `install` target. See [Linux/ES installation](LINUX-INSTALL.md) for automatic
Batocera/RetroPie layouts, local assets, defaults, update preservation and staging.

Use a C++20 compiler, CMake 3.20+, Python 3, SDL2 >=2.24 and FFmpeg >=6 development
libraries **for the OS that will run the executable**. On Raspberry Pi OS and
other Debian-family systems, the dependency helper locates the installed runtime
packages and requests the development packages at those exact package versions:

```sh
python3 tools/install_linux_build_deps.py          # inspect the package plan
sudo python3 tools/install_linux_build_deps.py --install
bash tools/build_linux.sh --assets /path/to/assets
ctest --test-dir build-linux-native -C Release --output-on-failure
build-linux-native/starrider --list-drivers
build-linux-native/starrider --list-devices
build-linux-native/starrider /path/to/assets --video-driver wayland --fullscreen desktop
```

The target needs Python 3 to run the helper. It refuses package plans that change
an installed FFmpeg/SDL runtime, or repositories without the exact matching
development package version. It does not silently upgrade a target's libraries.
`build_linux.sh --install-deps` also invokes this installer when run with root
permissions. Other package managers require their own matching development
packages; no Debian packages are installed into Batocera's system root.
The native build automatically performs package discovery on Debian-family
targets; `--install-deps` additionally installs the resolved packages.

Raspberry Pi OS must still meet the minimum versions. A release with FFmpeg 5
needs an explicitly chosen OS/runtime upgrade before building this project.
The native build script clears cached dependency selections, ignores inherited
`FFMPEG_ROOT`/`SDL2_ROOT` in favor of its explicit arguments, builds a runtime
version probe, and runs it before the application build. An x86-64 executable
is not usable on ARM64.

### Native Batocera build

For a fresh board, follow [compiler provisioning](BATOCERA-BUILD-SETUP.md#native-compiler-on-batocera) first.

Run this **on the cabinet**, from its source checkout:

```sh
bash tools/build_batocera_native.sh
```

Batocera's content repository does not supply these development packages. The
script discovers the installed FFmpeg release with `av_version_info()` and the
SDL version with `SDL_GetVersion()`. It automatically downloads the exact
upstream release sources, configures only FFmpeg's public platform headers, and
creates an SDK using the cabinet's own shared libraries. It checks every FFmpeg
component's header/runtime version and SDL's version before accepting the SDK.
The SDK records header/library SHA-256 hashes, target OS identity, source URLs,
and source archive hashes. Downloads use upstream HTTPS endpoints; recorded
archive hashes are provenance, not an independent signature verification.
Unknown custom release strings, unavailable archives, and version mismatches
stop the build instead of choosing a nearby or latest release. A distro-patched
library may require its distro's development headers even when upstream has the
same version; this check does not prove arbitrary vendor ABI patches equivalent.

The provisioned ARM64 compiler environment defaults to
`/userdata/system/starrider-native-dev/rootfs`; override its parent with
`STARRIDER_NATIVE_DEV_ROOT`. It supplies compiler/CMake/Python executables, while
FFmpeg/SDL headers and libraries come from the verified target SDK. It must
already contain native build tools; this script does not create another OS or
install a compiler automatically. The wrapper binds the target OS and SDK
read-only for dependency lookup and linker resolution. It does not build or
replace FFmpeg/SDL runtimes. SDKs are keyed by target OS/library hashes and
reverified on reuse; changed runtimes select a new SDK automatically.

Output is `build-batocera-native/starrider`. No compiler-environment RPATH is
embedded. After compilation the wrapper runs `linux_runtime_checks`, `ldd`, and
the application's driver listing **directly under Batocera**, outside the
compiler environment. It does not replace the installed game. Device/proc and
target binds are removed on exit; concurrent sessions in this compiler root
are refused. Arguments pass through to `build_linux.sh`; e.g. `--jobs 2` or
`-- starrider starrider_headless sync_input_checks`. `--assets HOST_DIRECTORY`
exposes the specified existing assets read-only to the compiler environment.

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

`--renderer` chooses an enumerated SDL renderer, such as `opengles2`, `opengl` or
`software`. Explicit requests fail if unavailable. Auto requests acceleration
and falls back to software; the selected driver/renderer and actual vsync flag
are printed. The default window and disc/bezel coordinates are 640x480.
OpenGL/GLES playback composes the native overlay with fractional coverage
directly at the current drawable's centered 4:3 viewport. Integer scaling,
display selection and desktop/exclusive fullscreen remain supported. The
legacy finished-image path retains nearest/linear filtering; live GPU layers
use coverage for the overlay and `--video-filter auto|cubic|bilinear|none` for
disc video. Auto uses cached cubic on x86 and bilinear on ARM. Cubic/bilinear
sample the decoded source directly; none restores CPU expansion and nearest
selection and is never automatic. Bezel pixels retain their cached treatment.
See [display composition](DISPLAY-COMPOSITION.md) for resize behavior and
the CPU fallback for software rendering or very small windows.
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

Boolean switches use `on`/`off` in config. CLI switches also accept `=on`/`=off`,
so `--no-audio=off` restores audio even if config has `no-audio = on`.
`frames = 0` means unlimited. Debug replay/metrics options remain Debug-only.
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
for cabinets with multiple joystick interfaces. An existing programmed digital
UltraStik map cannot provide its full analog resolution; selecting an axis does
not reprogram the device's firmware map.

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

The supplied example profile uses stable by-id paths for: P1
UltraStik for absolute steering/combined drive, and both I-PAC gamepad interfaces.
Turbo uses both green buttons (RetroArch B = primary hat left; R2 = primary
button 1). Start 1/2 use primary buttons 7/6. Firmware
shift + the other start emits coin on second-interface button 0. Firmware shift
+ P2 red exits (primary button 3), + P2 blue toggles the ROM service switch
(primary button 4), and + P2 green advances (primary button 5).

These are **native firmware shifted outputs**, not a software button-6 modifier.
The profile accepts the existing exit/Tab keyboard equivalents. Adapt the
by-id device paths and native button assignments to your hardware; firmware
shifted outputs are distinct from software hotkey modifiers.

Compiled driver availability is not proof of functional graphics/audio/input on
a particular board. Hardware gameplay performance, display timing and physical
control acceptance must be reported separately from cross builds and virtual tests.

Preparation remains opt-in on all platforms, including SBCs. A future SBC-specific
default requires a separate performance and input-latency assessment.

See [standalone media status](PRODUCTION-VIDEO.md#media-preparation) for the
current conversion status. No Python image-processing packages are needed for
normal playback.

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
