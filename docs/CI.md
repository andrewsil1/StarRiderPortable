# Source-only CI

`.github/workflows/source-ci.yml` builds and tests pull requests, pushes to
`main`, and manual dispatches on Ubuntu 24.04 and Windows Server 2022 x64.
Each platform covers Debug and Release, with IPO enabled for Release. Debug
also builds `starrider_diagnostics`, which is excluded from the default build.

Both asset cache paths are explicitly empty. ROMs, laserdisc captures, MP4s,
sidecars, bezel artwork and player saves are neither downloaded nor required.
The workflow does not upload artifacts, cache the workspace, package, install,
publish releases or request repository write permissions. Keep game assets
outside the repository as described in [the layout guide](DIRECTORY-LAYOUT.md).
This configuration prevents asset-backed tests from being registered; it is
not a content scanner and does not prevent someone from committing game data.

`sync_inputs`, `master_scheduler`, `sync_fields`, `disc_sync_default` and
`manchester_bus` now follow the other integration tests: they register only
when `STARRIDER_ASSETS` is nonempty. The latter four retain their Debug-only
selection. A nonempty nonexistent directory is a configuration error; an
existing directory still registers the tests, so missing or invalid ROMs fail
instead of silently dropping integration coverage. Empty assets intentionally
omit the complete `sync_inputs` test, including its initial pure policy assertions.
`startup_policy` remains registered and checks policy without assets.

## Coverage and limits

- Linux builds the SDL frontend and runs the registered source-only CTest suite.
  Installation checks create disposable synthetic ROM/media-named fixtures,
  not actual copyrighted game data, under temporary test directories.
  SDL tests use their existing dummy drivers; tests with return code 77 can
  report skipped when the host lacks a required capability.
- Windows builds the Win32/D3D11/WASAPI frontend and runs source-only CTest,
  excluding exactly `gpu_presentation` and `windows_shared_audio`. These need
  a hardware D3D11 device or audio endpoint, which hosted runners do not promise.
  Their executables are still built. Run those tests locally on suitable hardware.
- Neither job proves gameplay, ROM startup, media decoding against the real
  capture, physical controls, audiovisual equivalence, or ARM/Batocera behavior.
- Python is used by CPU source generation and the registered Python checks.
  Optional video-cleanup tests/dependencies are not part of this CTest workflow.

Windows downloads the same rolling BtbN FFmpeg 8.1 LGPL shared SDK family
documented in [Windows setup](WINDOWS-HOST.md). It verifies SHA-256 using the
release asset's digest, validates the SDK layout and logs its asset ID/hash.
The SDK is not byte-pinned: upstream can replace or remove it. A digest mismatch
fails closed (including an upstream update during download); rerun after checking
the release. Review version/name changes rather than disabling verification.
Linux development packages and hosted runner images also receive updates.
Action code is pinned to commits; update those pins deliberately.

To reproduce the selections, configure a fresh build directory with
`-DSTARRIDER_ASSETS= -DSTARRIDER_INSTALL_ASSETS=` and your platform dependencies,
build the selected configuration, build `starrider_diagnostics` for Debug, then
run the platform's CTest command from the workflow. Do not point hosted CI at a
personal asset directory or upload full build/workspace folders for debugging.
