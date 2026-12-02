#!/usr/bin/env bash
# Run on Batocera: discover its runtimes, acquire matching headers, then compile natively.
set -euo pipefail
project_root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
base=${STARRIDER_NATIVE_DEV_ROOT:-/userdata/system/starrider-native-dev}
root=$base/rootfs
assets=
jobs=$(nproc 2>/dev/null || printf "1\n")
jobs=$((jobs < 4 ? jobs : 4))
install=false
install_root=${DESTDIR:-/}
install_dry_run=false
forward=(--install-profile batocera)
while (($#)); do
    case "$1" in
        --install) install=true; shift;;
        --install-dry-run) install=true; install_dry_run=true; shift;;
        --install-root) (($# >= 2)) || exit 2; install_root=$(realpath -m -- "$2"); shift 2;;
        --jobs) (($# >= 2)) || exit 2; jobs=$2; shift 2;;
        --assets) (($# >= 2)) || exit 2; assets=$(realpath -- "$2"); forward+=(--assets /target-assets); shift 2;;
        --) forward+=("$@"); break;;
        *) echo "Usage: bash tools/build_batocera_native.sh [--install|--install-dry-run] [--install-root DIR] [--jobs N] [--assets HOST_DIRECTORY] [-- TARGET...]" >&2; exit 2;;
    esac
done
[[ "$jobs" =~ ^[1-9][0-9]*$ ]] || { echo "--jobs must be positive" >&2; exit 2; }
[[ $(id -u) == 0 ]] || { echo "Run this on the cabinet as root" >&2; exit 1; }
grep -q 'ID=buildroot' /etc/os-release || { echo "For Raspberry Pi OS/Linux use tools/build_linux.sh" >&2; exit 1; }
[[ -x "$root/usr/bin/g++" && -x "$root/usr/bin/cmake" ]] || {
    echo "Native compiler tools are required under $root; set STARRIDER_NATIVE_DEV_ROOT to the provisioned compiler environment" >&2; exit 1;
}
runner=(bash "$project_root/tools/run_linux_compiler.sh" "$root")
# A changed OS/runtime automatically selects a new SDK rather than reusing stale files.
sdk_id=$(PYTHONPATH="$project_root/tools" python3 -c '
import hashlib
from pathlib import Path
from prepare_linux_target_sdk import library, digest, COMPONENTS
text=Path("/etc/os-release").read_text()+"".join(digest(library("lib"+name+".so")) for name in [*COMPONENTS,"SDL2"])
print(hashlib.sha256(text.encode()).hexdigest()[:16])')
sdk=$base/target-sdks/$sdk_id
sources=$root/work/target-sources-$sdk_id
if [[ ! -f "$sdk/target-sdk.json" ]]; then
    if [[ -e "$sdk" ]]; then mv -- "$sdk" "$sdk.incomplete.$(date +%s)"; fi
    if [[ -d "$sources" && ! -f "$sources/sources.json" ]]; then
        mv -- "$sources" "$sources.incomplete.$(date +%s)"
    fi
    if [[ ! -f "$sources/sources.json" ]]; then
        python3 "$project_root/tools/prepare_linux_target_sdk.py" --download-sources "$sources"
    fi
    # Configure only, to generate FFmpeg's public platform headers for this native CPU.
    # No FFmpeg or SDL runtime is compiled or installed.
    "${runner[@]}" /bin/bash -c 'cd "$1"; ./configure --disable-all --disable-programs --disable-doc --disable-asm' -- "/work/target-sources-$sdk_id/ffmpeg"
    python3 - "$sources" <<'PY'
from pathlib import Path
import shutil, sys
sources=Path(sys.argv[1])
for component in ("libavformat","libavcodec","libavutil","libswscale","libswresample"):
    for header in (sources/"ffmpeg"/component).glob("*.h"):
        dest=sources/"include"/component/header.name
        dest.parent.mkdir(parents=True,exist_ok=True)
        shutil.copyfile(header,dest)
for header in (sources/"sdl/include").glob("*.h"):
    dest=sources/"include/SDL2"/header.name
    dest.parent.mkdir(parents=True,exist_ok=True)
    shutil.copyfile(header,dest)
PY
    python3 "$project_root/tools/prepare_linux_target_sdk.py" --headers "$sources/include" --output "$sdk"
    cp "$sources/sources.json" "$sdk/sources.json"
fi
python3 "$project_root/tools/prepare_linux_target_sdk.py" --verify "$sdk"
for name in target-os target-sdk target-assets work/starrider-native; do mkdir -p "$root/$name"; done
for name in target-os target-sdk target-assets work/starrider-native; do
    if python3 -c 'import sys; sys.exit(not any(line.split()[4] == sys.argv[1] for line in open("/proc/self/mountinfo")))' "$root/$name"; then
        echo "Target build already mounted: $name" >&2; exit 1
    fi
done
mount --bind / "$root/target-os"
trap 'umount "$root/work/starrider-native" 2>/dev/null || true; umount "$root/target-assets" 2>/dev/null || true; umount "$root/target-sdk" 2>/dev/null || true; umount "$root/target-os"' EXIT
mount -o remount,bind,ro "$root/target-os"
mount --bind "$sdk" "$root/target-sdk"
mount -o remount,bind,ro "$root/target-sdk"
mount --bind "$project_root" "$root/work/starrider-native"
if [[ -n "$assets" ]]; then
    mount --bind "$assets" "$root/target-assets"
    mount -o remount,bind,ro "$root/target-assets"
fi
"${runner[@]}" /bin/bash /work/starrider-native/tools/build_linux.sh \
    --sdk /target-sdk --runtime-root /target-os --build-dir /work/starrider-native/build-batocera-native --jobs "$jobs" "${forward[@]}"
if $install; then
    "${runner[@]}" /usr/bin/cmake --build /work/starrider-native/build-batocera-native --parallel "$jobs" --target starrider
fi
# Verify on Batocera itself, using its loader and libraries, with no chroot LD_LIBRARY_PATH.
unset LD_LIBRARY_PATH LD_PRELOAD
"$project_root/build-batocera-native/linux_runtime_checks"
if [[ -x "$project_root/build-batocera-native/starrider" ]]; then
    ldd "$project_root/build-batocera-native/starrider"
    "$project_root/build-batocera-native/starrider" --list-drivers
fi
if $install; then
    # Deployment must use the target OS namespace, never the compiler root.
    install_options=(--source "$project_root" --executable "$project_root/build-batocera-native/starrider" --profile batocera --root "$install_root")
    if [[ -n "$assets" ]]; then install_options+=(--assets "$assets"); fi
    if $install_dry_run; then install_options+=(--dry-run); fi
    python3 "$project_root/tools/install_linux.py" "${install_options[@]}"
fi
