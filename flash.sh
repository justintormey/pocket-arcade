#!/bin/bash
# Build and flash Pocket Arcade. "./flash.sh wad" also writes the Doom data (needed once, or after another app used that space).
# "./flash.sh build" only compiles.
set -euo pipefail
cd "$(dirname "$0")"
FQBN=esp32:esp32:esp32c6:CDCOnBoot=cdc,FlashSize=8M,PartitionScheme=default_8MB
SKETCH="${SKETCH:-doom}" BUILD="${BUILD:-build}"     # tests can build another copy

# id Software's art and levels are not in this repo. They come from the Doom port this engine is based on, at one fixed commit.
DOOM_FROM=https://raw.githubusercontent.com/Spritetm/esp32c3-doom-bauble/b7a005313dc0a1fa20b334efd4237a9fd7780413/esp32c3-doom
get() {   # get <path there> <path here> <sha256>
  if [ ! -f "$2" ]; then
    echo "Getting $(basename "$2") from Spritetm/esp32c3-doom-bauble"
    mkdir -p "$(dirname "$2")"
    curl -fsSL --retry 3 -o "$2.part" "$DOOM_FROM/$1"
    mv "$2.part" "$2"
  fi
  echo "$3  $2" | shasum -a 256 -c - > /dev/null || { echo "$2 is not the expected file. Delete it and try again."; exit 1; }
}
get main/gfx/stbar.h doom/src/engine/gfx/stbar.h b10e4ed154fc5e0b426a584fd1e4f9fe7f31b150517c4ef02eb4e105efa5eb17
if [ "${1:-}" = wad ]; then
  get doom1gba.wad gamedata/doom1gba.wad f7c65ab6d385de97a22c799f4754c7337058f4603bb946308a7fd619f59daec2
fi

arduino-cli compile -b $FQBN --build-path "$BUILD" \
  --build-property "compiler.c.extra_flags=-O2 -w -fpermissive -DHAVE_CONFIG_H -DHAVE_UNISTD_H" \
  --build-property upload.maximum_size=2162688 "$SKETCH"
[ "${1:-}" = build ] && exit
PORT="$(python3 tools/port.py)"   # the C6 among other boards on USB; PORT=/dev/cu.x picks one by hand
echo "Board on $PORT"
if [ "${1:-}" = wad ]; then
  "$(ls -d ~/Library/Arduino15/packages/esp32/tools/esptool_py/*/esptool | tail -1)" --chip esp32c6 -p "$PORT" -b 921600 \
    write-flash 0x230000 gamedata/doom1gba.wad
fi
arduino-cli upload -b $FQBN -p "$PORT" --input-dir "$BUILD" "$SKETCH"
