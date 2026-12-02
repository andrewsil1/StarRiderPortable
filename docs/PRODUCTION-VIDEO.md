# Video preparation and playback filtering

## Media preparation

For indexed playback, supply a 720×524 H.264/AAC MP4 with the timed
Star Rider metadata track. The track preserves field order and contains
Manchester bytes extracted before lossy video encoding. No sidecar is
needed. The emulator does not open the corrected AVI or the MAME CHD.
See the [options reference](OPTIONS.md#indexed-laserdisc-media-both) for
launch settings. The repository does not provide the game media or a
one-command conversion from the corrected capture.

The legacy player still accepts a compatible 760×488 MP4 and its four
matching sidecars. The original Xvid conversion is retired. See the
[historical cleanup record](VIDEO-CLEANUP.md) for its scope.

## Playback filters

`--video-filter auto|cubic|bilinear|none`, or the `video-filter` config key,
selects disc filtering on Windows D3D11 and SDL OpenGL/GLES:

| Setting | Behavior |
| --- | --- |
| `auto` | Cached cubic on Windows/x86 Linux; bilinear on ARM Linux |
| `cubic` | A=-0.75 cubic, clamped to the original source's local 2x2 range |
| `bilinear` | One hardware-filtered source sample |
| `none` | CPU expansion into 640x480 and nearest-neighbor display selection |

Cubic and bilinear sample decoded textures at final viewport centers. Road and
rear-view bounds are independent so interpolation cannot fetch excluded disc-data
rows. Filter selection is independent of SDL's `scale` setting. The software and
small-viewport fallback uses CPU composition. These filters do not establish the
original hardware's analog response.

Cubic caches vertical interpolation at native source width and final viewport
height. A new decoded picture or changed viewport height invalidates the cache;
panning, horizontal expansion and split/full changes reuse it. Signed intermediate
values use RGBA16F on GL/GLES and RGBA32F on D3D. The horizontal pass applies the
original two-dimensional range clamp. GLES without the required floating-point
target support uses direct full cubic.

`none` bypasses decoded-source shader sampling and caching. It is never the
automatic default. Filtering does not change VGG coverage or bezel composition.

## Diagnostic interfaces

The process-local `STARRIDER_GPU_MODE` override selects `current` (CPU/nearest),
`split` (CPU left/GPU right), or `full` (selected GPU filter across the viewport).
An unset value uses `full`. This override does not change user configuration.

Build `disc_sampler_gpu_checks` for GL/GLES CPU-reference readback checks and
`disc_sampler_gpu_bench` for filter measurements. Pass the same backend/renderer
options as the game. On Windows Debug builds, `--presentation-check` exercises
D3D presentation; `STARRIDER_GPU_BENCH=1` enables GPU timestamp measurements.
These are software checks, not measurements of physical cabinet latency.
