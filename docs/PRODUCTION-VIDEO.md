# Video preparation and playback filtering

## Media preparation

`tools/prepare_pattern_video.py` prepares playback media from the original AVI.
It generates a global-cleanup reference, applies bounded pattern-specific YUV
correction, encodes the result and creates/verifies the matching sidecars.
See [media preparation](VIDEO-CLEANUP.md) for dependencies, commands and settings.

Native luma and 4:2:0 chroma use separate checker-detection thresholds and periods.
Motion-aligned selection masks limit correction to short patches; unselected
road samples keep the tone-matched original. Painted checks in all eight
cosmodrome approaches are protected by source-frame-specific road polygons,
including complete shared chroma footprints; their correction weights remain
zero. The rear-view uses the global-reference treatment. Limited-range BT.601
is an explicit interpretation of the capture, not independently established
source metadata.

The reviewed production MP4 with painted-road protection has SHA256
`29f2993c4f3b8355212689787cf42f23a41b5a4aec6644237c739ad5cd407d24`.
Its full bundle retains all 31,961 frames and the original disc-data mapping.
Rebuilding with a different FFmpeg version can produce different compressed bytes.

`tools/prepare_media.py --cleaned` generates only the global-reference stage.
Calling it alone does not produce the final selective-cleanup recipe.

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
