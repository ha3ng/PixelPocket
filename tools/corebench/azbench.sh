#!/bin/bash
# azbench.sh <app.3dsx> <rom file name in Azahar's sdmc:/roms/gb> [frames]
# Runs the app's hidden benchmark mode in Azahar and prints bench.txt.
SD="$HOME/Library/Application Support/Azahar/sdmc"
CFG="$SD/3ds/PixelPocket/config.ini"
AZ="$(cd "$(dirname "$0")/../../.." && pwd)/tools/azahar/azahar-macos-arm64-2127.1/Azahar.app"
sed -i '' '/^bench=/d; s#^lastPath=.*#lastPath=sdmc:/roms/gb/'"$2"'#' "$CFG"
echo "bench=${3:-600}" >> "$CFG"
rm -f "$SD/3ds/PixelPocket/bench.txt"
pkill -9 -f "MacOS/azahar"; sleep 1
open -n "$AZ" --args -w "$1"
for i in $(seq 1 90); do
  [ -s "$SD/3ds/PixelPocket/bench.txt" ] && break
  sleep 1
done
sleep 1; pkill -9 -f "MacOS/azahar"
printf "%-24s %-18s " "$(basename "$1")" "$2"; cat "$SD/3ds/PixelPocket/bench.txt" 2>/dev/null || echo "no result"
