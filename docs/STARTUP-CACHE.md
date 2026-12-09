# Cached startup

Normal launches reuse a checkpoint at the complete **ALL SYSTEMS GO** page.
The first launch without a usable cache runs the existing accelerated ROM
startup and records the checkpoint automatically. Warm launches display that
page as their first emulated output, then run at normal speed.

The cache is the active NVRAM filename with `.startup-cache` appended. It is
disposable; deleting it causes one complete startup. There is one cache file,
with no history of cache generations.

## NVRAM and first-run initialization

The selected production ROM reaches the checkpoint before it accesses CMOS.
The recorded boundary is field 4,998, PC `$F3D7`, inside the display delay.
CMOS validation at `$F1B5 -> $89B9` and settings/credit initialization at `$F1BB`
execute afterward. CPU CMOS reads and writes before the checkpoint are counted;
cache creation is refused if that count is nonzero.

NVRAM is excluded from the checkpoint. Restore leaves the current launch's
NVRAM untouched; scores, credits, accounting, operator settings, and operator
messages do not force a cache rebuild. The ROM validates and applies them after
resuming. Blank or erased CMOS takes the original first-run initialization path.
Normal NVRAM saving remains independent. The startup cache is not rewritten on
exit because it contains no persistent data to update.

## Compatibility and overrides

The cache is bound to the exact running executable, loaded ROM/PROM content,
compiled clock schedule, and the disc data that drives emulation. Legacy
playback also binds its verified video identity. Indexed playback binds its
picture index, timed receiver records and relevant timing options. The
indexed checkpoint stores receiver SRAM, any publication in flight,
transport state and recent scan geometry.
It is a native, same-build checkpoint, not a portable general save-state format.
Rebuilding/updating the executable, changing ROMs, or changing disc data causes
a cache miss. Truncated, corrupt, or incompatible caches fall back to ordinary
ROM startup. Restore failures roll the board back to its pristine boot state.

- `--startup-cache=off` / `startup-cache = off`: run the accelerated ROM startup
  each time, without reading or writing the milestone cache.
- `--real-time-startup` / `real-time-startup = on`: run the original paced boot;
  bypass the cache.
- `--no-save`: bypass the cache as well as NVRAM saving.
Held controls do not bypass restoration or prevent cache creation.

Windows diagnostic playback and SDL replay/metrics/warmup modes bypass the
cache to preserve their established field numbering and workloads. Host audio,
video decoders, windows, and input devices are initialized normally and are not
serialized. Callback bindings and owning pointers are retained by freshly
constructed devices; CPU register pointers are restored through register IDs.

## Validation

The integration check compares 4,000 post-restore fields through attract mode
and active gameplay: all video-request values, overlay pixels, and PCM match,
with 40 exact CPU/device/RAM checkpoint comparisons. Coverage assertions require
at least 600 gameplay fields, the complete 200-field steering interval during
gameplay, and at least 300 gameplay fields after steering release. Updated persistent data is
also compared against a complete fresh boot and 800 subsequent fields.

Zero-filled and `0xFF`-filled NVRAM are tested independently. For each, a cache
is created before initialization, then restored with the original uninitialized
NVRAM. After 800 subsequent fields, CPU/device/RAM state and all CMOS bytes match
the corresponding fresh boot. Separate checks confirm that changing only NVRAM
does not change checkpoint bytes and that restore preserves all current CMOS.

Tests also cover missing/disabled/incompatible caches, file corruption, a
checksum-valid truncated device checkpoint, transactional restore rollback,
and independent preservation of current NVRAM.

The test validates the media once and owns its immutable packet bytes and bound
identity in a `VerifiedDiscData` object. Every test arm still resets the board
and constructs a fresh sound board. Reattachment uses the verified bytes, not a
pathname-based validation cache. Ordinary file loads still validate their media;
file tests exercise corrupt payloads, mismatched video, and source-file changes.

The field-comparison helper is optimized independently of the Debug core and
test driver. It reuses pixel/serialization buffers and hashes a read-only view
of the serialized data. `startup_cache_comparison` checks its digests against
the original comparison implementation, including every request member, PCM
bit patterns and scanned overlay pixels. Replay durations and assertions are
the same in Debug and Release; `--smoke` remains an explicit shorter check.
