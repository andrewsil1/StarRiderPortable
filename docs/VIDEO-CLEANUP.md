# Production video cleanup

> **Historical record.** This procedure describes the retired Xvid capture
> pipeline. Its commands, hashes and validation results are kept as historical
> evidence; do not use them on the corrected RF-derived AVI. See the
> [current standalone media status](PRODUCTION-VIDEO.md#media-preparation).


Run this offline while the game is closed. Only the original supported AVI is
needed as a media input; the command generates its own global-cleanup reference.
Do not convert into an installed asset directory. Use a fresh staged output,
then copy its complete five-file bundle into a fresh test asset directory after
structural verification. Review motion there before replacing an installed
bundle, retaining the previous complete bundle for rollback. Never mix old and
new sidecars, and keep the game closed while replacing files.
The startup checkpoint cache is bound to disc data and may be invalidated by a
new media bundle. The next normal launch regenerates it; subsequent launches
restore the cached ALL SYSTEMS GO milestone. Active NVRAM remains independent.

## Environment and one-step conversion

Install Python 3.11+ and FFmpeg/ffprobe on PATH. On Linux, create and activate
a virtual environment first:

```sh
python3 -m venv .venv-media
. .venv-media/bin/activate
```

Then install the offline requirements and convert:

```sh
python -m pip install -r tools/requirements-video-cleanup.txt
python tools/prepare_pattern_video.py /captures/StarRider_Xvid.avi /staging/video/StarRider_H264.mp4 --work-dir /staging/cleanup-work
```

The same arguments work in PowerShell (quote Windows paths containing spaces).
The original capture is 760x488, 31,961 frames at 30000/1001, SHA256
`1f2d3803977579d77ba71523af1e8b4b9b2dd1722ad7194a8a1d599f6f0bb439`.
Unexpected capture hashes are rejected rather than assuming a different capture
has the same frame/barcode mapping.

The pinned Python packages are NumPy 2.4.4 and opencv-python-headless 5.0.0.93.
The reviewed recipe used FFmpeg 8.1.2 with libx264, AAC, median, bilateral,
dedot, hqdn3d, scale, format, lutrgb, eq, geq and maskedmerge. No AI model or
GPU is required for offline cleaning. A desktop is recommended; `--workers 1`
reduces memory/concurrency on smaller machines. Default workers=8, chunk-size=128.

## What the single command does

1. **Generate and freeze the global reference.** The existing regional global
   treatment supplies accepted correction samples, rearview treatment and AAC.
   `prepare_media.py --cleaned` and `prepare_disc_data.py` are invoked internally.
   This stage performs the one AAC encode; the final stage copies its packets.
2. **Tone-match the original 760x336 road.** Use the reviewed RGB gain 1.08 and
   gamma 1.04, gamma weight 0.7, retaining the limited-range BT.601 interpretation.
3. **Find bounded checker patterns.** Native Y uses amplitude threshold 1.0,
   a 13-sample window and lags 1–2. Native U/V use threshold 0.25, a 17-sample
   window and lags 1–4. Mixed xy differences require repeated alternating
   structure rather than selecting entire horizontal edge bands.
4. **Stabilize selection, then correct locally.** Preserve paired Y/YUV masks,
   seed above 0.25, align masks to adjacent-frame motion, select at 0.20,
   dilate 3x3 and feather 3x3 at sigma 0.5. Weights below 0.05 become zero;
   above 0.90 become one. Blend frozen-reference YUV only into selected road
   patches; zero-weight pixels retain the tone-matched original. Picture frames
   are never motion-interpolated or blended. Everything below the road split
   retains reference samples before encoding, including the rearview.
   The eight cosmodrome approaches have source-frame-specific road polygons
   defined in `tools/road_protection.py`. Both mask seeds are suppressed inside
   these polygons, and correction weights are forced to zero after stabilization,
   dilation and feathering. Protection expands to complete native 2x2 chroma
   footprints. Painted road checks retain the tone-matched original in all three
   planes before compression; source noise inside the polygons is retained too.
   Ranges use zero-based decoded frame ordinals with an exclusive end and include
   entry/exit margins. This geometry is bound to the supported capture hash.
5. **Encode the final MP4.** 760x488 YUV420P, H.264 CRF16, preset medium, GOP15,
   no scene-cut keyframes or B frames, canonical PTS `N*1001` at 1/30000,
   limited BT.601/smpte170m, and fast-start. Copy reference AAC without another
   encode. Compression can still change pixels protected before encoding.
6. **Regenerate original-disc sidecars and verify.** Use the original capture
   for barcode extraction, verify frame ordinals/PTS, frame index, AAC packet
   payloads/timestamps, original payload hash and binding to the final MP4.
   Copy the complete bundle to the fresh destination only after validation.

The output consists of the MP4 plus `.frames`, `.json`, `.biphase` and
`.biphase.json`. The work directory retains `validation.json`, source/code/
dependency provenance and the frozen global reference for reproducibility and
future verification. After every published bundle file passes copy/hash
verification, the tool automatically deletes the FFV1 chunks and chunk metadata,
concat list, partial encodes and duplicate staged bundle. It removes empty chunk
and staging directories, preserves unrelated files, and retains intermediate
work on failure for diagnosis and resuming. Cleanup never runs in verify-only
mode.

## Resume and verification

Rerun the same command with the same workspace after interruption. Completed
chunks are reused only after their hashes, counts and source/code/dependency
identity match. An interrupted first-stage reference encode restarts that
stage; a completed validated reference is cached. Run one conversion per work
directory. A changed recipe or dependency set needs a fresh work directory.
Existing final outputs are never overwritten.

The conversion identity includes the protection geometry and its code hash, so
chunks from the earlier recipe cannot be resumed as protected output. The full
build checks every protected pre-encode Y/U/V sample and records protected frame
and sample counts in `validation.json`.

To check the finished output using its retained reference cache:

```sh
python tools/prepare_pattern_video.py /captures/StarRider_Xvid.avi /staging/video/StarRider_H264.mp4 --work-dir /staging/cleanup-work --verify-only --report /staging/verification.json
```

Verification never generates missing reference inputs or changes media/sidecars.
It prints JSON; `--report` optionally writes a separate report. It checks the
entire output structure/audio, not every pixel's subjective quality.

`--reference /archive/global-reference.mp4` optionally skips generation when
reusing the reviewed reference and its four sidecars. Its default required SHA256
is `f8bd74b8f7cea7a73e3540989a9bb2286969f7e796e63c1ab30e859d30173739`.
For a separately reviewed regenerated reference, explicitly pin its actual hash
with `--reference-sha256 HASH`. Never use a final selective-cleanup output as
its own correction reference. Generated references are bound to source hashes,
helper code and FFmpeg version; new compressed bytes across versions are not
promised to match the archived reference or final MP4.

## Validation and runtime presentation

`python tests/video_cleanup_checks.py` checks synthetic invariants without ROMs
or captures after installing the offline requirements. Ordinary C++ builds do
not require NumPy/OpenCV or run this offline test.

Playback resampling is separate: `--video-filter auto|cubic|bilinear|none`.
Auto selects cached full cubic on Windows/x86 Linux and bilinear on ARM Linux.
None is explicit-only and restores the original CPU expansion and nearest
selection. See [production sampling](PRODUCTION-VIDEO.md).

## Optional: generate only the global-cleanup reference

The one-step command at the start of this guide generates this stage automatically. The optional
commands below generate the **archived global-cleanup reference**, not
the final selective-cleanup MP4. Choose a separate reference destination;
do not overwrite an installed final production bundle.

Supply the original **760x488, 30000/1001-fps `StarRider_Xvid.avi` capture** separately. Run these commands from this repository's root (the directory containing `CMakeLists.txt` and `tools/`). The command generates its reference from the original capture.

For offline conversion, install **Python 3.11+**, NumPy, and the `ffmpeg` and `ffprobe` command-line programs on PATH. The runtime FFmpeg shared SDK alone is not sufficient for these commands. Use an FFmpeg build with `libx264`, AAC encoding, `median`, `bilateral`, `dedot`, `hqdn3d`, `scale`, `format`, `lutrgb`, `eq`, `geq`, and `maskedmerge`. The reference workflow was validated with FFmpeg 8.1.2; other versions can produce different compressed bytes. Python 3.11+ is needed by the sidecar tool's hashing implementation.

On Windows PowerShell, choose your external asset directory and original capture location:

```powershell
python -m pip install numpy
$assetDirectory = 'C:\games\starrider-reference-assets'
$sourceCapture = 'D:\captures\StarRider_Xvid.avi'
New-Item -ItemType Directory -Force -Path "$assetDirectory/video" | Out-Null

python ./tools/prepare_media.py "$sourceCapture" "$assetDirectory/video/StarRider_H264.mp4" --cleaned
if ($LASTEXITCODE -ne 0) { throw 'MP4 preparation failed; do not continue.' }

python ./tools/prepare_disc_data.py "$sourceCapture" "$assetDirectory/video/StarRider_H264.mp4"
if ($LASTEXITCODE -ne 0) { throw 'Disc-data preparation failed; do not launch with this bundle.' }
```

On Linux, the equivalent commands are:

```sh
python3 -m venv .venv-media
. .venv-media/bin/activate
python -m pip install numpy
asset_directory="$HOME/games/starrider-reference-assets"
source_capture="/path/to/StarRider_Xvid.avi"
mkdir -p "$asset_directory/video"
python tools/prepare_media.py "$source_capture" "$asset_directory/video/StarRider_H264.mp4" --cleaned &&
python tools/prepare_disc_data.py "$source_capture" "$asset_directory/video/StarRider_H264.mp4"
```

Stop if either tool fails. The first command refuses to overwrite an existing MP4 or partial encode; use a new destination when regenerating and keep the previous bundle for rollback. Run conversion while the game is closed. The supported full capture contains **31,961 decoded frames**. The tool checks that the output retains the source frame count and every canonical frame timestamp at `30000/1001`; it does not resize, interpolate, deinterlace, or change frame order. It encodes H.264 at CRF18 with a 15-frame GOP and no B frames, and stereo AAC at 192 kbit/s. Video starts at decoded frame zero, and audio is trimmed by the same source origin to preserve alignment.

`--cleaned` applies the archived global reference treatment in this order:

1. Luma-only 3x3 median (`median=radius=1:planes=1`).
2. Bilateral luma and chroma smoothing (`bilateral=sigmaS=2:sigmaR=0.08:planes=7`).
3. Moderate dot-crawl reduction (`dedot=m=dotcrawl:lt=0.05:tl=0.10`), with rainbow removal disabled.
4. General denoising (`hqdn3d=2.0:3.0:2.5:4.0`).
5. Equal RGB gain of 1.08, followed by luma gamma 1.04 with `gamma_weight=0.7`. No sharpening is applied.

The conversion assumes limited-range BT.601 SD input, converts to full-range RGB for the gain, then returns to limited-range YUV. That is an explicit interpretation of this capture, whose metadata does not independently establish the color matrix/range. A native-plane mask limits the resulting enhancements to the **760x336 gameplay image at (0,0)** and the **301x119 rearview at (219,336)**. Credits, numbers, and the bottom data strip retain the original decoded samples before lossy compression. Shared 4:2:0 chroma samples touching the excluded area also remain original. H.264 compression can still introduce small decoded differences outside the windows.

To generate the unenhanced conversion instead, omit `--cleaned`; the sidecar command is the same. The preparation manifest records the chosen mode and, for cleanup, the complete filter graph. This stage encodes AAC directly from the capture. Identical compressed hashes across FFmpeg versions are not promised.

The one-step production command creates this final bundle (the optional
reference-only commands use the same sidecar suffixes in a separate directory):

```text
starrider-assets/
  video/
    StarRider_H264.mp4               # Video and disc audio
    StarRider_H264.mp4.frames        # Required frame timestamp index
    StarRider_H264.mp4.json          # Conversion settings, provenance, hashes
    StarRider_H264.mp4.biphase       # Required hash-bound disc-data packets
    StarRider_H264.mp4.biphase.json  # Packet extraction and mapping report
```

`prepare_disc_data.py` extracts packets from the **original AVI**, not the enhanced image. It retains both sampled source row parities and invalid packets, verifies the decoded playback frame count, frame index and even-row packet mapping, and binds the sidecar to the final MP4's SHA-256. Odd-row differences are reported separately; they are not repaired. Ordinary playback requires the `.frames` index and matching `.biphase` file. Keep both JSON reports for provenance.

Always rerun `prepare_disc_data.py` after re-encoding or otherwise changing the MP4, even if its dimensions and frame count are unchanged. Do not reuse a sidecar from a different MP4 or manually replace its hash. A packet-mapping failure requires investigation rather than bypassing verification. The command verifies packet extraction and mapping against the original capture.
