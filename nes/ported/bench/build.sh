#!/bin/bash
# Build the bench: ./build.sh <build folder outside the project>. Flash it: ./build.sh <build folder> <serial port>
set -euo pipefail
cd "$(dirname "$0")"
build=${1:?give a build folder}
FQBN=esp32:esp32:esp32c6:CDCOnBoot=cdc,FlashSize=8M,PartitionScheme=default_8MB      # as in flash.sh
# The sketch with the core in src/nes and game.h in src, the way it will sit in the app
rm -rf "$build/bench"; mkdir -p "$build/bench/src/nes"
cp bench.ino partitions.csv "$build/bench/"
python3 -B ../tests/make_roms.py "$build/roms" "$build/bench/roms.h"
cp ../*.h ../*.cpp "$build/bench/src/nes/"
cp ../../../doom/src/game.h "$build/bench/src/"
arduino-cli compile -b $FQBN --build-path "$build/out" \
  --build-property "compiler.cpp.extra_flags=-DNES_IN_RAM" \
  --build-property upload.maximum_size=2162688 "$build/bench"
[ -z "${2:-}" ] || arduino-cli upload -b $FQBN -p "$2" --input-dir "$build/out" "$build/bench"
