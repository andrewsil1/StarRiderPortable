#!/bin/bash
set -euo pipefail
cd /tmp/starrider-core-optimization-20261022
binary=$1
XDG_RUNTIME_DIR=/var/run WAYLAND_DISPLAY=wayland-1 \
    "$binary" --no-config --assets batocera-perf-assets --video-driver wayland \
    --renderer opengles2 --audio-driver dummy --vsync off --no-save \
    > pipeline-signal-shutdown.log 2>&1 &
host=$!
echo "host_pid=$host"
# Initial sidecar hash verification covers the full MP4 before the first field.
sleep 20
kill -TERM "$host"
result=0
wait "$host" || result=$?
echo "host_exit=$result"
tail -n 4 pipeline-signal-shutdown.log
test "$result" = 0
fields=$(sed -n 's/^fields=\([0-9]*\).*/\1/p' pipeline-signal-shutdown.log)
test -n "$fields"
test "$fields" -gt 0
