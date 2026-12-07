#!/usr/bin/env bash
# Builds the simulator and regenerates docs/images. Needs CMake, a C++17 compiler and ImageMagick (`magick`).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SIM="$ROOT/tools/simulator"
OUT="$ROOT/docs/images"
FRAMES="$SIM/frames"

cmake -S "$SIM" -B "$SIM/build" > /dev/null
cmake --build "$SIM/build" --config Release > /dev/null

EXE="$SIM/build/liquids_sim"
[ -f "$SIM/build/Release/liquids_sim.exe" ] && EXE="$SIM/build/Release/liquids_sim.exe"
rm -rf "$FRAMES"
mkdir -p "$FRAMES" "$OUT"
"$EXE" "$FRAMES" "$OUT"

# 20 fps GIFs. Each frame gets its own palette (the liquid changes colour). No extra dithering: the
# image is already dithered for the RGB565 screen, and a stable image lets -layers Optimize store
# only the pixels that change.
for gif in demo liquids; do
  magick -delay 5 -loop 0 "$FRAMES/$gif"-*.png -dither None -colors 160 -layers Optimize "$OUT/$gif.gif"
done
for png in "$OUT"/liquids.png "$OUT"/markers.png; do
  magick "$png" -define png:compression-level=9 "$png"   # the simulator writes PNGs uncompressed
done
ls -la "$OUT"
