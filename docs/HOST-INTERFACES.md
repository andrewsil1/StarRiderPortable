# Shared code and host adapters

The board model, CPUs, scheduler, disc-data verification, sound generation,
disc transport/audio timing, decoder, image transformation and mixing are shared
C++20 code. FFmpeg performs runtime MP4 demuxing, H.264 decoding, color conversion,
AAC decoding and conversion to stereo 48 kHz PCM. No Media Foundation codecs or
COM initialization are required by the media library.

## Boundaries and ownership

`src/shared/host.hpp` defines borrowed interfaces for controls, decoded video, field
audio, timestamped presentation and deadline waits. `src/shared/audio_output.hpp`
separately defines the PCM device interface. Device calls originate on the
owning frontend thread. Video decoding runs on its own joined worker, using a separate FFmpeg
context from audio. Backends must copy submitted pictures/PCM before returning
or otherwise own storage until the device finishes using it. No Windows handles
appear in the common interfaces.

The decoder retains the two decoded frames preceding a seek/prefetch target.
Correcting an over-predicted frame can therefore use the already decoded image
without restarting at a keyframe. AAC seeks include preroll, including the
negative-timestamp priming packet at the beginning of the prepared MP4.

| Responsibility | Shared implementation | Windows adapter |
| --- | --- | --- |
| Logical cabinet inputs | `sr::Input` | `Win32Controls`, including focus release |
| Disc decoding and frame cache | `decoder_ffmpeg.cpp`, `video_prefetch.hpp` | None |
| Disc audio intervals, varispeed, effects mixing | `media.cpp`, `timing.hpp`, `sound_mix.hpp` | None |
| PCM device queue and completion | `AudioOutput` contract | `audio_win32.cpp` (shared-mode WASAPI quad) |
| Background geometry, captured overlay and bezel calibration | `FieldRenderer`, `DisplayLayers`, CPU coverage reference | HLSL display-resolution coverage and BMP loading |
| Timestamped immutable output | `VideoOutput` contract | `Presenter` (D3D11/DXGI) |
| Board execution and captured fields | `prepare_field`, `PreparedField`, `OrderedWorker` | Win32 controls supply the next copied input |
| Presentation release schedule | `FieldPacer`; rational cadence in `timing.hpp` | Native output retains the scheduled timestamp |
| Deadline wait | `Waiter` contract | `FrameWaiter` (waitable timer) |
| Window, event loop, application startup and paths | Host responsibility | `main_win32.cpp` |

The current Windows application uses these interfaces in ordinary playback.
Diagnostics retain platform telemetry and replay controls. Core state remains
process-global and single-instance; this refactor does not provide serialization
or multiple simultaneous machines.

The Linux host uses a board worker to advance fields. Both CPUs, the PIAs, raster,
disc-data publication and DMA remain on one worker in their established order.
`prepare_field` captures the request, scanned overlay and
generated audio as one `PreparedField`. Its `OverlaySnapshot` renders without
reading live board state. Main owns `Media`, rendering and audio decoding/mixing
by default. With `--prepare-ahead=on`, a preparation worker owns that work.
Main owns SDL events,
controls, the PCM output adapter and video submission. `Media` has no output
adapter in this host; its returned mixed block transfers with the prepared image.
Windows now uses the same `FieldWorker`/`PreparedField` boundary. Its foreground
prepares each copied overlay and PCM block while the worker advances the next
field. Controls and device calls stay on the foreground; bezel state is retained
for the corresponding field. Debug timing observations are captured on the board
owner and transferred with its result. The portable headless host remains serial.
All paths use the same compositor geometry.

Normal MAME field timing captures each native overlay row when the effective
vertical counter enters it, before that edge's DMA/CPU writes. Pixels, palette
and zero-color opacity travel together in the immutable snapshot. This prevents
the ROM's erase-behind-the-beam work from appearing as a missing rival in an
end-of-field VRAM dump. Untimed and historical compatibility probes retain live
VRAM capture. This is a row-level model: DMA still commits atomically at
completion, and horizontal timing and exact interlaced cabinet scanout remain
outside this row-level model.

The shared `FieldPacer::schedule` takes prepared-output readiness and returns a
target **presentation release time**. The first picture/PCM preparation establishes
the epoch; subsequent targets follow the exact rational field rate (or the legacy
frame rate). Isolated overruns do not shift later targets. Suspension recovery
rebases host time only. The existing recovery thresholds remain explicit host
policy: 100 ms for Windows, 250 ms for SDL, strictly exceeded before recovery.

`VideoOutput::present_at` must not release a picture before that target. D3D's
worker owns DXGI availability and presentation; SDL waits on its owning thread.
Ordinary hosts also bound production with their native waiter. Preparation
readiness, intentional pacing waits, API entry and API return are distinct
observations. Neither an enqueue return nor a blocking present return establishes
physical scanout. In particular, SDL output return no longer establishes the
ordinary host's pacing epoch.
SDL metrics retain output-return minus release-target as `lateness_ms`; positive
values can include expected vsync blocking and are not, by themselves, missed
preparation deadlines. Its separate `timer_ms` is intentional host pacing.

Windows prepares PCM through `FieldAudio::audio(..., false, ...)`, then releases
it through `submit` at the scheduled boundary. This performs no second decode or
mix. Its D3D mailbox can replace/expire visual snapshots; that output policy does
not skip board fields or generated audio. Shutdown joins the board worker before
diagnostic final-state reads, NVRAM saving or sound disconnection.

`StagedWorker` composes two `OrderedWorker` handoffs. Each permits one submitted
job, whose result must be consumed before another is submitted. Preparation
consumes a board result and starts the explicitly supplied following board
request before rendering the consumed snapshot. Main can present the previous
image concurrently. There is no replacement, field drop or expanding queue.
Output storage is returned for recycling only after SDL presentation returns.
Controls, bezel visibility and the ordinal travel with each captured field.

Only the board worker accesses live emulation state. Shutdown joins preparation
before board and before NVRAM saving, sound disconnection or media destruction.
Cancellation may abandon up to two lookahead fields; normal bounded runs compute
and present exactly the requested count. Worker failures propagate to main.
`--prepare-ahead=off` is the default two-stage path with one lookahead field.

`WorkerPartition` respects the inherited allowed CPU set. With at least four
allowed CPUs, it assigns one to board and lets newly created companion threads
inherit the remaining set. Smaller sets and `--worker-affinity=off` retain shared
placement. It changes no priorities, governor or other processes, and restores
the main thread's original mask after workers/SDL have been destroyed.

The shared main-CPU scheduler uses a scoped `Cpu::Execution` guard for each
field interval. Bus bindings remain fixed for that scope. Resuming still grants
one bounded CPU state at a time, with the same zero-cycle continuations and
bus/peripheral ordering. Nested execution and reset are rejected until the
scope ends; exceptions release the guard. The ordinary guarded CPU APIs remain
available to other callers. Raster service horizons count down exact master
ticks between captured events, then refresh from the original capture model.

`Media(file, unique_ptr<AudioOutput>)` injects an owned device adapter. Null means
decode/mix only (stereo by default; pass a third argument of 4 for quad). An
injected adapter's `channels()` selects the mix layout. The convenience
`Media(file, true)` selects shared-mode WASAPI quad on Windows;
on Linux it throws because a backend must be selected explicitly. The interactive
Linux host injects SDL2 audio, independently of FFmpeg decoding and mixing.
SDL2 also owns its window/events, raw joystick axes/buttons/hats, keyboard/mouse,
streaming texture presentation, and BMP loading. See [Linux host configuration](LINUX-HOST.md)
and [cabinet encoder calibration](CABINET-CONTROLS.md).

## Build dependencies

FFmpeg 6 or newer development libraries are required: `avformat`, `avcodec`,
`avutil`, `swscale`, `swresample`. The command-line FFmpeg executable alone is
insufficient for linking the runtime decoder. The `.frames` index remains in
100 ns units and the hash-bound `.biphase` file remains required for ordinary
playback. Video is 760 x 488 and common output is 640 x 480, packed RGB on the
existing little-endian host model. PCM is interleaved signed 16-bit at 48 kHz:
stereo for SDL/decode-only, or FL/FR/BL/BR for the Windows adapter. WASAPI uses
`WAVEFORMATEXTENSIBLE`, `KSAUDIO_SPEAKER_QUAD` and `AUTOCONVERTPCM` so the Windows
engine performs speaker mapping/downmix and sample-rate conversion. No exclusive
device mode or application stereo fallback is used. Held/reverse disc audio
muting remains independent of board effects.

The Windows endpoint ring buffer requests 66.75 ms capacity and starts with the
first submitted PCM, without an extra startup reserve. Submission copies only
into frames granted by `IAudioRenderClient`; event-driven back pressure and drain
query `GetCurrentPadding`, with a two-second timeout and no recovery reset.
Explicit silence stops and resets the stream. Diagnostic queued/played/submitted
counts remain 48 kHz sample frames (not individual channels); `active_buffers`
now reports zero or one occupied endpoint ring buffer. These are engine queue
observations, not physical speaker latency.

Disc and bezel retain 640x480 calibration, with a default 640x480 window.
Interactive GPU backends compose the native VGG layer at the current output
viewport with fractional coverage and borders in other client shapes.
The native VGG bitmap remains 320x256; its visible-area mapping includes all
256 rows. Legacy 640x520 bezel artwork is converted once at load time.
The upper disc region retains its expanded, steering-dependent crop. The lower
region has a separately calibrated fixed rear-view viewport; disc pixels do
not fill the VGG score panels.
See [current display composition](DISPLAY-COMPOSITION.md) for layer ownership,
shader filtering, resize behavior and the CPU reference/fallback.

On Windows, supply a shared development SDK with `include`, `lib` and `bin`:

```powershell
.\Build-StarRider.ps1 -FFmpegRoot C:\tools\ffmpeg-sdk
```

Alternatively set `FFMPEG_ROOT` in the environment or configure CMake with
`-DFFMPEG_ROOT=...`. CMake copies the SDK's runtime DLLs beside executables.
Offline media preparation separately needs a command-line FFmpeg build with
the `libx264` encoder used by the offline media tools.
The [one-step production cleaner](VIDEO-CLEANUP.md) automatically runs the global
reference stage and final selective cleanup; Python image-processing packages
are offline requirements only.
The SDK is external to the source distribution. Distributors must include the
chosen FFmpeg build's licenses and corresponding-source information.

On Linux, CMake discovers installed libraries through pkg-config. An extracted
SDK can instead be selected with `-DFFMPEG_ROOT=/path/to/sdk/usr`, including
SDK paths containing spaces. For example, on Ubuntu 24.04 with FFmpeg 6.1:

```sh
sudo apt install g++ cmake python3 pkg-config libsdl2-dev libavformat-dev libavcodec-dev \
  libavutil-dev libswscale-dev libswresample-dev
cmake -S . -B build-linux -DCMAKE_BUILD_TYPE=Debug -DSTARRIDER_ASSETS=/path/to/assets
cmake --build build-linux -j2
cmake --build build-linux --target starrider_diagnostics -j2
ctest --test-dir build-linux -C Debug --output-on-failure
build-linux/starrider_headless /path/to/assets 64
build-linux/starrider /path/to/assets
```

`starrider_headless` exercises real board timing, verified disc data, FFmpeg
video/audio, composition and sound generation without a display/audio device or
NVRAM writes. `starrider` is the interactive SDL2 Linux player. SDL2 2.24+ is
required by default; `-DSTARRIDER_BUILD_LINUX_HOST=OFF` builds only the portable
headless host and checks. An isolated SDL SDK prefix can use `-DSDL2_ROOT=...`.

## Validation

`host_checks` covers SHA-256 known vectors, offset/multiblock file hashing,
cabinet transparency/debug masking and image/cache contracts. `decoder_checks`
covers independent decoders, repeated/backward seeks, final frame and audio seek
output. `disc_media_checks` verifies field cadence, transport muting and independent
effects against real media. These checks do not require a sound device.

`ordered_worker_checks` verifies bounded submission, move-only ownership, order,
thread affinity and error propagation. `overlay_snapshot_checks` compares every
pixel against the previous compositor across palette and transparency cases,
then changes live VRAM/palette/control state while rendering a captured field on
another thread. These are software correctness checks, not physical latency measurements.

`staged_worker_checks` covers exact 1/2/257-field limits, separate board and
preparation owners, two recycled output buffers, errors and active-stage joins.
`worker_partition_checks` covers inherited allowed CPU sets, disabled/restricted
fallback and restoration. The actual Debug SDL application's existing
replay/metrics path additionally writes `.state.csv`, `.presentation.csv` and
`.execution.csv` audit sidecars. `tools/check_field_output_audit.py` compares
them with a serial-reference run, including the last executed core field.
This audit is compiled out of Release builds; its timings are correctness
evidence, not physical cabinet performance measurements.
