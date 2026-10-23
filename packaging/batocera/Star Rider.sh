#!/bin/sh
set -eu
game_dir=/userdata/roms/ports/starrider
mkdir -p /userdata/saves/starrider /userdata/system/logs
# Recover analog UltraStik maps after a prior digital MAME session.
hook=/userdata/system/scripts/picade-ultrastik-qbert.py
if [ -x "$hook" ]; then
    "$hook" gameStart starrider starrider starrider '/userdata/roms/starrider/Star Rider.sh'
fi
cd "$game_dir"
exec "$game_dir/starrider" --config "$game_dir/starrider.conf" "$@" >> /userdata/system/logs/starrider.log 2>&1
