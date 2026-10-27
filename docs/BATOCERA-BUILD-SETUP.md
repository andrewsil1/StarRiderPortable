# Batocera compiler and SDK setup

These instructions target ARM64 Batocera with SDL2 2.24+ and FFmpeg 6+ already
installed by the OS. They do not install replacement multimedia runtimes.
Use a Linux filesystem for compiler roots (Batocera's `/userdata`), not FAT/exFAT.
Allow approximately 2 GB for compiler packages, headers and build outputs.

## Native compiler on Batocera

The board needs network access, root, Bash, Python 3.11+ with SSL, tar, mount,
and chroot. Run from a source checkout on the board. The normal source-clone
method is `git clone https://github.com/andrewsil1/StarRiderPortable.git` on a
machine with Git. If the board has no Git, create `git archive --format=tar
-o starrider-source.tar HEAD` on that machine, transfer it, and extract it into
a new directory on the board. Use your board's hostname and normal verified
SSH/SCP setup; this repository does not supply credentials.

```sh
# As root on Batocera, from the extracted source/clone root:
bash tools/provision_batocera_compiler.sh --base /userdata/system/starrider-native-dev
export STARRIDER_NATIVE_DEV_ROOT=/userdata/system/starrider-native-dev
bash tools/build_batocera_native.sh --jobs 2
```

The provisioner downloads Ubuntu Base 24.04.3 ARM64 from
[Ubuntu's release directory](https://cdimage.ubuntu.com/ubuntu-base/releases/24.04/release/)
and verifies the pinned SHA256 published in its
[SHA256SUMS](https://cdimage.ubuntu.com/ubuntu-base/releases/24.04/release/SHA256SUMS).
It extracts only into a **new** `BASE/rootfs`, copies DNS configuration into
that root, and installs g++, CMake, Make, pkg-config, Python and CA certificates
inside it. Package versions are recorded in `rootfs/starrider-compiler-packages.txt`;
the base-image pin is recorded in `compiler-source.txt`. Package repository
updates mean installed compiler package versions are not frozen by the image pin.
The root is a build environment, not a new board OS, and no service is started.
Downloads use HTTPS; the image checksum is pinned in the repository rather than
silently accepting a new release. If downloading elsewhere, pass the same
archive with `--archive /path/to/ubuntu-base-24.04.3-base-arm64.tar.gz`.

Existing compiler roots are refused. To reuse an established environment, skip
provisioning and set `STARRIDER_NATIVE_DEV_ROOT` to its parent. If provisioning
fails, retain its log and partial root for diagnosis; choose a fresh base for
a retry rather than extracting over a half-installed root. No existing root is
removed or migrated automatically. The native wrapper creates and verifies
matching FFmpeg/SDL headers separately, using the board's own runtime libraries.

The build prints `SDK headers and library hashes match the deployment OS`,
checks component header/runtime versions, runs `ldd` and lists actual drivers
under Batocera. For installation, continue with [Linux installation](LINUX-INSTALL.md).
A build without `--install` does not replace the installed game.

## Cross-compilation from WSL or Linux

Native building is the simplest route. For an x86-64 Debian/Ubuntu cross host:

```sh
sudo apt-get update
sudo apt-get install g++-aarch64-linux-gnu cmake make python3
```

Use the native steps above once to obtain headers verified against the target.
On the board, identify the SDK printed/used by the native build under
`$STARRIDER_NATIVE_DEV_ROOT/target-sdks/`. Each directory's `target-sdk.json`
records the board OS, architecture and library hashes. Verify the chosen SDK
on the board, then archive it (replace `SDK_ID` with that actual directory name):

```sh
python3 tools/prepare_linux_target_sdk.py --verify /userdata/system/starrider-native-dev/target-sdks/SDK_ID
tar -C /userdata/system/starrider-native-dev/target-sdks/SDK_ID -czf /userdata/batocera-target-sdk.tar.gz .
```

Copy that archive to the cross host using your normal verified transfer method.
Extract it outside the source clone and build:

```sh
mkdir -p "$HOME/sdk/batocera-target"
tar -xf /path/to/batocera-target-sdk.tar.gz -C "$HOME/sdk/batocera-target"
bash tools/build_batocera.sh --target-sdk "$HOME/sdk/batocera-target" \
  --build-dir "$HOME/builds/starrider-arm64"
```

The script validates every transferred SDK header/library hash without trying
to execute ARM code on x86. The compiler's standard C/C++ target libraries come
from the cross toolchain; SDL/FFmpeg come strictly from the target snapshot.
A separately installed toolchain can be selected using `--compiler /path/to/aarch64-linux-gnu-g++`,
`--sysroot /path/to/compiler-sysroot`, and `--cmake /path/to/cmake` as needed.
Set any host loader environment required by that toolchain before invoking it;
ordinary distro-installed cross tools need no such override. CMake 3.24+ is
required when GCC paths contain spaces, to propagate the serial-LTO path rule.
Keep the same compiler/sysroot for a build tree; select a new build directory
when changing toolchains. Output defaults to the clone's `build-batocera/`,
is persistent, and does not share a `/tmp` build cache between clones.

Transfer the new executable to an isolated directory on the target and run:

```sh
ldd /path/to/new/starrider
/path/to/new/starrider --list-drivers
```

No dependency may show `not found`. Repeat the native SDK verifier against the
current board OS after runtime updates; snapshot integrity alone cannot detect
a later remote OS change. Finally test a normal graphical launch on the target.
Do not infer physical gameplay acceptance from the cross-build. For package
staging, pass `--assets`, `--install` and `--install-root` as described in
[Linux installation](LINUX-INSTALL.md); staging does not deploy over SSH.
