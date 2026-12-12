# Display-resolution overlay composition

Interactive Windows and SDL playback submit separate immutable layers: the
captured 320x256 VGG field, the bezel, and an immutable decoded 720×524 disc picture.
The native overlay texture is 320x260: four transparent rows preserve the
existing framing margin. CPU execution, raster timing, VRAM addressing, per-row
palette/opacity capture and disc-region geometry are unchanged.

The device owner queries the current output size on every draw and calculates
a centered 4:3 viewport. D3D11 reads the current client rectangle; SDL reads
the renderer's drawable pixel size, including high-DPI and fullscreen changes.
SDL's explicit integer-scale option still selects an integral 640x480 viewport
when one fits. No destination resolution is built into either shader.
The Windows process requests per-monitor-v2 DPI awareness and handles
`WM_DPICHANGED`, preventing desktop DPI bitmap enlargement after composition.

## Disc video sampling

The GPU samples the native 720×524 indexed picture at the selected line and
parity. Matched pictures share one road transform across both fields. The
rearview uses its fixed aperture. See [production video](PRODUCTION-VIDEO.md).

## Coverage and filtering

The [foreground filter](OPTIONS.md#foreground-filter) is on by default.
It gives the foreground a softer, CRT-like edge by spreading premultiplied
color and opacity together before compositing. The horizontal and vertical
Gaussian standard deviations default to 0.32 and 0.16 native foreground pixels.
The disc and bezel are sampled separately.

For each axis, the renderer integrates a Gaussian over the output pixel's
footprint and the nearby foreground cells. A small table caches the weights
for the current viewport and settings. The kernel spans up to four cells per
axis. Pairing adjacent samples lets the shader use four bilinear texture reads.
The main view and lower panels have separate vertical limits so the filter
cannot blend across the change in horizontal alignment. Very small Windows
viewports below 312 pixels wide or 240 high keep the nearest-cell fallback.

With the filter off, each native pixel occupies one cell. For magnification, the
HLSL/GLES shaders calculate the portion of the output-pixel footprint covered
by neighboring cells. They warp the native texture coordinates so bilinear
sampling blends only at cell boundaries. This is area coverage, rather than
ordinary bilinear enlargement of the whole cell or another blur after scaling.

For a source extent N and viewport extent D, let p be the output-pixel center
in source coordinates, f=fract(p), and r=D/N. The texture coordinate in source
units is:

```
floor(p) + min(f*r, 0.5) + max((f-1)*r + 0.5, 0)
```

Apply the expression independently to x/y, then divide by the source extent.
All destination-dependent factors come from the current viewport. Transparent
source texels are premultiplied zero; captured opaque color zero remains opaque.
The shader combines the overlay with the disc and then applies the keyed bezel.
The bezel cache converts the exact magenta key into zero coverage before
filtering, so magenta never contributes to edge colors.

## High-resolution bezel

Both hosts prefer `ASSETS/frontal/frontal-hd.bmp` when it exists, otherwise
they load `frontal.bmp`. The repository supplies the default HD bitmap in
`artwork/frontal-hd.bmp`; copy it into the asset directory to replace an existing
bezel. Windows builds and Linux installation fill a missing HD file with this
default. Existing user-supplied HD artwork is preserved. An invalid HD file produces a load error
rather than silently selecting different artwork.

Uncompressed BMP artwork may use any 4:3 size up to 4096 pixels per side,
including 1440x1080. Legacy 640x520 artwork still uses the established one-time
conversion to 640x480. The input key remains exact RGB `(255,0,255)`. The cache
integrates source texel area into each destination pixel, storing premultiplied
RGB and coverage alpha. Opaque input pixels ignore BMP alpha for compatibility.
Transparent texels contribute neither RGB nor coverage; CPU, HLSL and GLES
blend partial edge coverage over the composed game image. This filters fine
texture during reduction and antialiases openings without magenta fringes.

Each presentation owner maintains a `BezelCache` keyed by immutable artwork
identity, source dimensions and destination viewport dimensions. Its first
visible draw builds an exact-size premultiplied pixel image and spans with
nonzero coverage. A different
viewport size or replacement artwork rebuilds it; ordinary frames, visibility
toggles and moving a same-size viewport do not. A resize while hidden is handled
on the next visible draw. A window change that leaves its fitted viewport size
unchanged needs no rebuild. The cache retains only the most recent size.

D3D11 and SDL GL/GLES upload that image only when the cache revision changes;
their shaders read it 1:1, alongside the independently rendered game layers.
CPU composition copies fully opaque pixels and blends partially covered pixels
in the cached spans. There is still per-frame drawing
and composition, but no per-frame bezel resizing or texture upload at a fixed
viewport size. Resizing incurs the allocation, sampling and upload cost once
per new size actually drawn. Continuous dragging can therefore rebuild more
than once, while the window passes through different dimensions.

SDL's GL adapter resets tightly packed upload state and restores SDL's previous
unpack alignment/row stride afterward. This matters when native, HD and cached
textures have different row lengths. Readback checks temporarily use the full
drawable viewport so software-driver captures include letterboxing as well.

The prior overlapping 3x3 pixel rectangles and the second nearest-neighbor
enlargement are bypassed in interactive playback. The old low-level compositor
is retained as a diagnostic/hash baseline, not the live overlay renderer.
Canonical 640x480 diagnostic images can use the shared CPU coverage reference.

## Backends and ownership

Windows uses an HLSL pixel shader in its D3D11 presentation worker. The bounded
mailbox retains copied background/overlay state and shared immutable artwork.
A queued field is sampled at the viewport size current when it is drawn,
including a resize that occurred after submission.

SDL's OpenGL and GLES2 renderers use an equivalent shader on the SDL owner
thread. Native BGRA uploads are used when the driver supports them; other
drivers receive converted RGBA. GL bindings and modified state are restored
before control returns to SDL. The installed Pi backend is GLES2.

Indexed SDL playback requires OpenGL or GLES and a viewport of at least
320×260. The headless compositor uses the same foreground weights on the CPU.
The older diagnostic layers use CPU area integration on software renderers
and in small windows.

## Validation

`host_checks` compares the default filter with an independently integrated
Gaussian edge and checks transparent colors, individual axes, the boundary
between the main view and score panels, and the unfiltered setting.

`coverage_overlay_checks` verifies independent continuous integrals, every
source-row phase at four output heights, fractional horizontal edges,
transparent palette RGB, per-row palettes, opaque zero, bottom-row preservation,
framing and bezel masking.

`bezel_cache_checks` compares every destination pixel with an independent
sampling oracle at native, fractional and small sizes, checks exact keying,
legacy normalization, artwork replacement and visibility, and verifies zero
rebuilds across 100,000 unchanged-size cache lookups. `bezel_sdl_checks` covers
HD/legacy BMP loading, file preference/fallback, software readback, resizing
and cache reuse. Both GPU readback checks exercise a patterned 1440x1080 bezel,
letterboxed targets and repeated draws at each unchanged viewport size.

Debug `--presentation-check` compares D3D11 readback against the CPU reference
at native, enlarged, wide and tall target shapes. `coverage_gpu_checks` is an
explicit Linux GPU check, including alternate target sizes without changing
the physical display mode. GPU interpolation and framebuffer quantization
allow small channel errors: up to 2/255 in the D3D checks and 3/255 in GLES.
No binary-threshold conversion is applied to partially covered edge pixels.

## Supplied bezel artwork

The supplied 1440x1080 bitmap is a procedural molded-plastic design with four
mirror-symmetric openings. Its main viewport is rectangular, with a small rise
above the central lower opening. The lower opaque margin is intentional.
Construction and reproduction details are in [the provenance record](../artwork/PROVENANCE.md).
Custom artwork can replace `ASSETS/frontal/frontal-hd.bmp`. The renderer uses
RGB `(255,0,255)` as transparent pixels and caches scaling at the current viewport.
