#!/usr/bin/env bash
# Native compilation: use the deployment distro, or an explicitly verified target SDK.
set -euo pipefail
project_root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
build="$project_root/build-linux-native"
sdk=
runtime_root=/
jobs=$(nproc 2>/dev/null || printf "1\n")
jobs=$((jobs < 4 ? jobs : 4))
assets=
install_deps=false
install=false
install_root=${DESTDIR:-}
install_profile=auto
install_home=
install_roms=
install_es_config=
install_dry_run=OFF
while (($#)); do
    case "$1" in
        --install) install=true; shift;;
        --install-dry-run) install=true; install_dry_run=ON; shift;;
        --install-deps) install_deps=true; shift;;
        --sdk|--runtime-root|--build-dir|--jobs|--assets|--install-root|--install-profile|--install-home|--install-roms-dir|--install-es-config)
            (($# >= 2)) || { echo "Missing value for $1" >&2; exit 2; }
            case "$1" in
                --sdk) sdk=$(realpath -- "$2");;
                --runtime-root) runtime_root=$(realpath -- "$2");;
                --build-dir) build=$(realpath -m -- "$2");;
                --jobs) jobs=$2;;
                --assets) assets=$(realpath -- "$2");;
                --install-root) install_root=$(realpath -m -- "$2");;
                --install-profile) install_profile=$2;;
                --install-home) install_home=$2;;
                --install-roms-dir) install_roms=$2;;
                --install-es-config) install_es_config=$2;;
            esac
            shift 2;;
        --) shift; break;;
        *) echo "Usage: bash tools/build_linux.sh [--install-deps] [--install|--install-dry-run] [--install-root DIR] [--install-profile PROFILE] [--install-home HOME] [--sdk SDK --runtime-root ROOT] [--build-dir DIR] [--jobs N] [--assets DIR] [-- TARGET...]" >&2; exit 2;;
    esac
done
[[ "$jobs" =~ ^[1-9][0-9]*$ ]] || { echo "--jobs must be positive" >&2; exit 2; }
if $install && [[ "$runtime_root" != / ]]; then
    echo "Install on the deployment OS, not inside its compiler environment; use the outer Batocera wrapper --install" >&2; exit 2
fi
if $install_deps; then
    [[ -z "$sdk" && "$runtime_root" == / ]] || { echo "Install development packages on the deployment OS, not in a separate compiler environment" >&2; exit 2; }
    python3 "$project_root/tools/install_linux_build_deps.py" --install
elif [[ -z "$sdk" && "$runtime_root" == / ]] && command -v apt-get >/dev/null && command -v dpkg-query >/dev/null; then
    # Discovery is automatic; package mutation remains an explicit --install-deps action.
    python3 "$project_root/tools/install_linux_build_deps.py"
fi
if [[ -f "$build/CMakeCache.txt" ]] && grep -q '^CMAKE_TOOLCHAIN_FILE:.*=.' "$build/CMakeCache.txt"; then
    echo "Native build refuses a cross-toolchain cache; choose a fresh --build-dir" >&2; exit 1
fi
options=(-DCMAKE_BUILD_TYPE=Release -DSTARRIDER_ENABLE_IPO=ON -DCMAKE_SKIP_RPATH=ON
    "-DSTARRIDER_ASSETS=$assets" "-DFFMPEG_ROOT=$sdk" "-DSDL2_ROOT=$sdk"
    "-DSTARRIDER_INSTALL_ASSETS=$assets" "-DSTARRIDER_INSTALL_PROFILE=$install_profile"
    "-DSTARRIDER_INSTALL_HOME=$install_home" "-DSTARRIDER_INSTALL_ROMS_DIR=$install_roms"
    "-DSTARRIDER_INSTALL_ES_CONFIG=$install_es_config" "-DSTARRIDER_INSTALL_DRY_RUN=$install_dry_run")
if [[ -n "$sdk" ]]; then
    python3 "$project_root/tools/prepare_linux_target_sdk.py" --verify "$sdk" --runtime-root "$runtime_root"
    # Resolve the target's indirect shared-library dependencies during linking.
    # Do not embed compiler/chroot paths into the installed executable's RPATH.
    options+=("-DCMAKE_EXE_LINKER_FLAGS=-Wl,-rpath-link,$runtime_root/usr/lib -Wl,-rpath-link,$runtime_root/lib -Wl,-rpath-link,$runtime_root/usr/lib/$("${CXX:-c++}" -dumpmachine)")
elif [[ "$runtime_root" != / ]]; then
    echo "A separate deployment OS requires --sdk; refusing compiler-environment package fallback" >&2; exit 1
else
    options+=(-DCMAKE_EXE_LINKER_FLAGS=)
fi
# Clear dependency search results so reconfiguration cannot retain another SDK.
cmake -S "$project_root" -B "$build" -U 'FFmpeg_*' -U 'SDL2_*' "${options[@]}"
cmake --build "$build" --parallel "$jobs" --target linux_runtime_checks
if [[ "$runtime_root" == / ]]; then
    "$build/linux_runtime_checks"
else
    echo "Run $build/linux_runtime_checks on the actual deployment OS after building."
fi
if (($#)); then
    cmake --build "$build" --parallel "$jobs" --target "$@"
else
    cmake --build "$build" --parallel "$jobs"
fi
if $install; then
    cmake --build "$build" --parallel "$jobs" --target starrider
    DESTDIR="$install_root" cmake --install "$build" --config Release
fi
