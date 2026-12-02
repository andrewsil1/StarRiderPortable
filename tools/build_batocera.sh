#!/usr/bin/env bash
# Cross-build with an ARM64 compiler and an SDK captured from the deployment OS.
set -euo pipefail
project_root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
build="$project_root/build-batocera"
compiler=aarch64-linux-gnu-g++
sysroot=
target_sdk=
cmake=cmake
install=false
install_root=${DESTDIR:-}
install_dry_run=OFF
assets=
jobs=$(nproc 2>/dev/null || printf "1\n")
jobs=$((jobs < 4 ? jobs : 4))
usage() {
    echo 'Usage: build_batocera.sh --target-sdk DIR [--compiler CXX] [--sysroot DIR] [--cmake PROGRAM] [--build-dir DIR] [--jobs N] [--assets DIR] [--install|--install-dry-run] [--install-root DIR] [-- TARGET...]'
}
while (($#)); do
    case "$1" in
        --help) usage; exit 0;;
        --install) install=true; shift;;
        --install-dry-run) install=true; install_dry_run=ON; shift;;
        --compiler|--sysroot|--target-sdk|--cmake|--build-dir|--jobs|--assets|--install-root)
            (($# >= 2)) || { usage >&2; exit 2; }
            case "$1" in
                --compiler) compiler=$2;;
                --sysroot) sysroot=$(realpath -- "$2");;
                --target-sdk) target_sdk=$(realpath -- "$2");;
                --cmake) cmake=$2;;
                --build-dir) build=$(realpath -m -- "$2");;
                --jobs) jobs=$2;;
                --assets) assets=$(realpath -- "$2");;
                --install-root) install_root=$(realpath -m -- "$2");;
            esac
            shift 2;;
        --) shift; break;;
        *) usage >&2; exit 2;;
    esac
done
[[ "$jobs" =~ ^[1-9][0-9]*$ ]] || { echo "--jobs must be positive" >&2; exit 2; }
[[ -n "$target_sdk" ]] || { echo 'A verified --target-sdk is required; see docs/BATOCERA-BUILD-SETUP.md' >&2; exit 2; }
compiler=$(command -v -- "$compiler") || { echo 'Install g++-aarch64-linux-gnu or pass --compiler' >&2; exit 2; }
[[ $("$compiler" -dumpmachine) == aarch64* ]] || { echo 'An ARM64 cross compiler is required' >&2; exit 2; }
python3 "$project_root/tools/prepare_linux_target_sdk.py" --verify-cross "$target_sdk"
# Environment survives isolated compiler/IPO probes. Each checkout owns a
# persistent build path; no checkout-local SDK links or /tmp aliases are needed.
export STARRIDER_CROSS_CXX="$compiler" STARRIDER_CROSS_SYSROOT="$sysroot" STARRIDER_TARGET_SDK="$target_sdk"
"$cmake" -S "$project_root" -B "$build" \
    -DCMAKE_TOOLCHAIN_FILE="$project_root/cmake/BatoceraArm64.cmake" \
    -DCMAKE_BUILD_TYPE=Release '-DCMAKE_CXX_FLAGS_RELEASE=-O3 -DNDEBUG -mtune=cortex-a72' \
    -DCMAKE_SKIP_RPATH=ON -DSTARRIDER_ENABLE_IPO=ON \
    -DFFMPEG_ROOT="$target_sdk" -DSDL2_ROOT="$target_sdk" \
    -DSTARRIDER_INSTALL_PROFILE=batocera "-DSTARRIDER_INSTALL_ASSETS=$assets" \
    "-DSTARRIDER_INSTALL_DRY_RUN=$install_dry_run"
if [[ $# == 0 ]]; then set -- starrider; fi
"$cmake" --build "$build" --parallel "$jobs" --target "$@"
if $install; then
    "$cmake" --build "$build" --parallel "$jobs" --target starrider
    DESTDIR="$install_root" "$cmake" --install "$build" --config Release
fi