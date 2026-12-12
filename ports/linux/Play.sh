#!/bin/sh
set -eu

port_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
game_dir=${1:-"$port_dir/game"}
game_dir=$(CDPATH= cd -- "$game_dir" && pwd)
cue_file=${2:-}
case "$cue_file" in
    ""|/*) ;;
    *) cue_file="$(pwd)/$cue_file" ;;
esac
user_dir="$port_dir/userdata"
mkdir -p "$user_dir"

if [ ! -f "$user_dir/settings.ini" ]; then
    cp "$port_dir/h700.ini" "$user_dir/settings.ini"
fi

export LD_LIBRARY_PATH="$port_dir${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
cd "$port_dir"
if [ "$#" -ge 2 ]; then
    exec ./swiv3d_player "$game_dir" --frontend \
        --profile "$user_dir/SWIV.CFG" --native-settings "$user_dir/settings.ini" --cd-cue "$cue_file"
fi
exec ./swiv3d_player "$game_dir" --frontend \
    --profile "$user_dir/SWIV.CFG" --native-settings "$user_dir/settings.ini"
