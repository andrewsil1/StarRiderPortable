#!/usr/bin/env bash
# Tool processes run in the compiler root; deployment libraries are selected separately.
set -euo pipefail
root=$(realpath -- "${1:?Usage: run_linux_compiler.sh ROOTFS COMMAND...}")
shift
for path in "$root/dev" "$root/dev/pts" "$root/proc"; do
    if python3 -c 'import sys; sys.exit(not any(line.split()[4] == sys.argv[1] for line in open("/proc/self/mountinfo")))' "$path"; then
        echo "Compiler environment already mounted: $path" >&2; exit 1
    fi
done
mount --bind /dev "$root/dev"
trap 'umount "$root/proc" 2>/dev/null || true; umount "$root/dev/pts" 2>/dev/null || true; umount "$root/dev"' EXIT
mount --bind /dev/pts "$root/dev/pts"
mount -t proc proc "$root/proc"
chroot "$root" "$@"
