#!/usr/bin/env bash
# Build against the local GCC 13 ARM64 SDK and Batocera SDL2/FFmpeg runtime SDK.
set -euo pipefail
project_root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
install=false
install_root=${DESTDIR:-}
install_dry_run=OFF
assets=
while (($#)); do
    case "$1" in
        --install) install=true; shift;;
        --install-dry-run) install=true; install_dry_run=ON; shift;;
        --install-root|--assets)
            (($# >= 2)) || { echo "Missing value for $1" >&2; exit 2; }
            if [[ "$1" == --assets ]]; then assets=$(realpath -- "$2"); else install_root=$(realpath -m -- "$2"); fi
            shift 2;;
        --) shift; break;;
        *) break;;
    esac
done
# CMake resolves compiler names to absolute paths. Give it a stable no-space
# alias so GCC's parallel LTO wrapper never sees the physical spaced path.
project_id=$(printf '%s' "$project_root" | sha256sum | cut -c1-16)
alias_root="/tmp/starrider-build-$UID-$project_id"
if [[ -L "$alias_root" ]]; then
    [[ $(readlink -- "$alias_root") == "$project_root" ]] || { echo "Unexpected build alias: $alias_root" >&2; exit 1; }
elif [[ -e "$alias_root" ]]; then
    echo "Build alias is occupied: $alias_root" >&2; exit 1
else
    ln -s -- "$project_root" "$alias_root"
fi
sdk="$alias_root/local/linux-sdk/root/usr"
export LD_LIBRARY_PATH="$sdk/lib/x86_64-linux-gnu:$alias_root/local/arm64-sdk/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
# Use a fresh external build tree; migrated build caches retain historical paths.
build="$alias_root/../experiments/cpp/builds/batocera"
"$sdk/bin/cmake" -S "$alias_root" -B "$build" \
    -DCMAKE_TOOLCHAIN_FILE="$alias_root/cmake/BatoceraArm64.cmake" \
    -DCMAKE_BUILD_TYPE=Release '-DCMAKE_CXX_FLAGS_RELEASE=-O3 -DNDEBUG -mtune=cortex-a72' \
    -DCMAKE_SKIP_RPATH=ON \
    -DSTARRIDER_ENABLE_IPO=ON -DFFMPEG_ROOT="$alias_root/local/arm64-runtime" \
    -DSDL2_ROOT="$alias_root/local/arm64-runtime" \
    -DSTARRIDER_INSTALL_PROFILE=batocera "-DSTARRIDER_INSTALL_ASSETS=$assets" \
    "-DSTARRIDER_INSTALL_DRY_RUN=$install_dry_run"
if [[ $# == 0 ]]; then set -- starrider; fi
"$sdk/bin/cmake" --build "$build" --parallel 2 --target "$@"
if $install; then
    "$sdk/bin/cmake" --build "$build" --parallel 2 --target starrider
    DESTDIR="$install_root" "$sdk/bin/cmake" --install "$build" --config Release
fi
