#!/bin/sh
set -eu
game_dir=/userdata/roms/ports/starrider
mkdir -p /userdata/saves/starrider
exec "$game_dir/starrider" --config "$game_dir/starrider.conf" "$@"
