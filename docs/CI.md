# Source-only CI

`.github/workflows/source-ci.yml` builds and tests pull requests, pushes to
`main`, and manual dispatches on Ubuntu 24.04 and Windows Server 2022 x64.
Each platform covers Debug and Release, with IPO enabled for Release. Debug
also builds `starrider_diagnostics`, which is excluded from the default build.

## Actions and runner requirements

The workflow pins the following official releases to full commit SHAs:

| Action | Release | Commit |
| --- | --- | --- |
| `actions/checkout` | [v7.0.1](https://github.com/actions/checkout/releases/tag/v7.0.1) | `3d3c42e5aac5ba805825da76410c181273ba90b1` |
| `actions/setup-python` | [v7.1.0](https://github.com/actions/setup-python/releases/tag/v7.1.0) | `6d4fd22b20465ccc0f7354476588e8df7c9ca0e0` |

Both releases declare the Node.js 24 action runtime. They require Actions Runner
2.327.1 or later; see the upstream [checkout](https://github.com/actions/checkout/tree/v7.0.1)
and [setup-python](https://github.com/actions/setup-python/tree/v7.1.0) requirements.
Checkout additionally requires runner 2.329.0 or later when using its persisted
Git credentials from a Docker container action. This workflow uses hosted
runners, no container actions, and `persist-credentials: false`.

Checkout retains `lfs: false` and `submodules: false`. Its v7 restriction on
unsafe fork checkout in `pull_request_target` or `workflow_run` contexts does
not affect this workflow's push, ordinary pull-request and manual triggers.
Keep those distinctions in mind before adding new events or container steps.

Node.js here runs the actions themselves. The workflow still selects Python
3.12, and changing action pins does not upgrade local Python, compilers,
FFmpeg SDKs or Batocera installations. Verify release metadata, runner support
and the inputs in use when updating a pin, then check all four matrix jobs and
their logs/annotations for runtime deprecation warnings.

## Asset isolation

Both asset cache paths are explicitly empty. The runners use repository test
fixtures and build dependencies. Game ROMs, LaserDisc captures and player saves
are supplied separately for local integration tests.
The workflow does not upload artifacts, cache the workspace, package, install,
publish releases or request repository write permissions. Keep game assets
outside the repository as described in [the layout guide](DIRECTORY-LAYOUT.md).
This configuration prevents asset-backed tests from being registered; it is
not a content scanner and does not prevent someone from committing game data.

`sync_inputs`, `master_scheduler`, `sync_fields` and `disc_sync_default`
register only when `STARRIDER_ASSETS` is nonempty. The latter three run in
Debug only. A nonempty nonexistent directory is a configuration error. An
existing directory still registers the tests, so missing or invalid ROMs fail
instead of silently dropping integration coverage. Empty assets intentionally
omit the complete `sync_inputs` test, including its initial pure policy assertions.
`startup_policy` remains registered and checks policy without assets.
`disc_data_publication` checks the indexed Manchester receiver’s pending writes
and checkpoint restore without assets in both configurations.
`synthetic_disc_decode` expands a repository fixture in a temporary directory
and runs the production H.264 and AAC decoders. It checks seeking, the final
picture, field chroma, stereo tones, and frame prefetch. Each source CI job
runs it in a dedicated step that fails if CTest cannot find the test.
Release-package jobs exercise the fixture through their regular CTest suite.
The fixture ships in the source archive only. See the [fixture recipe](../tests/fixtures/README.md#synthetic-indexed-disc).

## Coverage and limits

The current source-only test selections are:

| Platform | Debug | Release |
| --- | ---: | ---: |
| Windows Server 2022 x64 | 24 | 20 |
| Ubuntu 24.04 x64 | 25 | 22 |

These counts describe the current workflow and CTest registration, not a fixed
coverage target. They include the synthetic `pia_fifo` checks in every job;
Debug also runs the sound-device checks. Counts can change as tests are added
or selected differently. Inspect CTest output for actual passes and runtime
skips rather than treating a successful job alone as proof every test ran.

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
