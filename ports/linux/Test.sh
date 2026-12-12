#!/bin/sh
set -eu

port_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
mkdir -p "$port_dir/userdata"
log="$port_dir/userdata/test-$(date +%Y%m%d-%H%M%S)-$$.log"
export OPENSWIV3D_FRAME_STATS=1
echo "Writing $log"
set -C
exec sh "$port_dir/Play.sh" "$@" > "$log" 2>&1
