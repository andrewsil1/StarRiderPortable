#!/bin/sh
set -eu
game_dir=/userdata/roms/ports/starrider
mkdir -p /userdata/saves/starrider /userdata/system/logs
cd "$game_dir"
exec "$game_dir/starrider" --config "$game_dir/starrider.conf" "$@" >> /userdata/system/logs/starrider.log 2>&1
