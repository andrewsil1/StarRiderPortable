#!/usr/bin/env bash
# Create a compiler-only ARM64 chroot; never install packages into Batocera itself.
set -euo pipefail
# apt drops to _apt for downloads and DNS; root's login umask must not make
# generated resolver/directories inaccessible to that unprivileged account.
umask 022
project_root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
base=${STARRIDER_NATIVE_DEV_ROOT:-/userdata/system/starrider-native-dev}
archive=
while (($#)); do
    case "$1" in
        --base) base=${2:?Missing base}; shift 2;;
        --archive) archive=$(realpath -- "${2:?Missing archive}"); shift 2;;
        --help) echo 'Usage: provision_batocera_compiler.sh [--base NEW_DIRECTORY] [--archive ubuntu-base-24.04.3-base-arm64.tar.gz]'; exit 0;;
        *) echo "Unknown option: $1" >&2; exit 2;;
    esac
done
[[ $(id -u) == 0 && $(uname -m) == aarch64 ]] || { echo 'Run as root on the ARM64 target' >&2; exit 1; }
grep -q 'ID=buildroot' /etc/os-release || { echo 'This provisions Batocera; use distro packages on ordinary Linux' >&2; exit 1; }
base=$(realpath -m -- "$base")
[[ "$base" != / && ! -e "$base/rootfs" ]] || { echo 'Choose a new base; existing compiler roots are never overwritten' >&2; exit 1; }
mkdir -p "$base"
if [[ -z "$archive" ]]; then archive="$base/ubuntu-base-24.04.3-base-arm64.tar.gz"; fi
# This immutable image pin comes from Ubuntu's published SHA256SUMS. Package
# indexes/versions can change; retain the installed package list for provenance.
python3 - "$archive" <<'PY'
import hashlib, pathlib, shutil, sys, urllib.request
path=pathlib.Path(sys.argv[1])
url='https://cdimage.ubuntu.com/ubuntu-base/releases/24.04/release/ubuntu-base-24.04.3-base-arm64.tar.gz'
expected='7b2dced6dd56ad5e4a813fa25c8de307b655fdabc6ea9213175a92c48dabb048'
if not path.exists():
    temporary=path.with_suffix(path.suffix+'.partial')
    with urllib.request.urlopen(url,timeout=120) as source, temporary.open('wb') as out:
        shutil.copyfileobj(source,out)
    with temporary.open('rb') as downloaded:
        if hashlib.file_digest(downloaded,'sha256').hexdigest()!=expected:
            raise SystemExit('Ubuntu Base download hash mismatch; retained partial file')
    temporary.rename(path)
with path.open('rb') as source:
    if hashlib.file_digest(source,'sha256').hexdigest()!=expected:
        raise SystemExit('Ubuntu Base archive hash mismatch')
print('Verified Ubuntu Base ARM64 archive:',expected,flush=True)
PY
root="$base/rootfs"
mkdir -m 755 "$root"
tar -xpf "$archive" -C "$root"
# Replace the image's resolver link, not the file to which it points.
rm -f -- "$root/etc/resolv.conf"
cp /etc/resolv.conf "$root/etc/resolv.conf"
chmod 644 "$root/etc/resolv.conf"
printf '#!/bin/sh\nexit 101\n' > "$root/usr/sbin/policy-rc.d"
chmod 755 "$root/usr/sbin/policy-rc.d"
bash "$project_root/tools/run_linux_compiler.sh" "$root" /bin/bash -c '
    set -e
    export DEBIAN_FRONTEND=noninteractive
    apt-get -o APT::Update::Error-Mode=any update
    apt-get install -y --no-install-recommends g++ cmake make pkg-config python3 ca-certificates
    dpkg-query -W > /starrider-compiler-packages.txt
    g++ --version
    cmake --version
    python3 --version
'
printf 'Ubuntu Base 24.04.3 ARM64\nSHA256 7b2dced6dd56ad5e4a813fa25c8de307b655fdabc6ea9213175a92c48dabb048\n' > "$base/compiler-source.txt"
echo "Compiler ready. Set STARRIDER_NATIVE_DEV_ROOT=$base when using build_batocera_native.sh"
