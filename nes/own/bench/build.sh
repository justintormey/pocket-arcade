#!/bin/bash
# Builds the bench. Puts the result in the folder given (default: a new temporary one). Does not flash; it prints how to.
set -euo pipefail
cd "$(dirname "$0")"
FQBN=esp32:esp32:esp32c6:CDCOnBoot=cdc,FlashSize=8M,PartitionScheme=default_8MB
OUT="${1:-$(mktemp -d)}"; mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"
S="$OUT/bench"
mkdir -p "$S/src/nes"
cp bench.ino ../../../doom/partitions.csv "$S/"
cp ../src/nes/* "$S/src/nes/"
cp ../../../doom/src/game.h "$S/src/"
python3 -B ../test/make_roms.py >/dev/null
python3 - ../test/roms "$S/roms.h" <<'P'
import sys
with open(sys.argv[2], 'w') as f:
    for n in 'light', 'heavy':
        f.write('const uint8_t %s[] = {%s};\n' % (n.upper(), ','.join(map(str, open(f'{sys.argv[1]}/{n}.nes', 'rb').read()))))
P
arduino-cli compile -b $FQBN --build-path "$OUT/build" \
  --build-property "compiler.c.extra_flags=-O2 -w -fpermissive -DHAVE_CONFIG_H -DHAVE_UNISTD_H" \
  --build-property upload.maximum_size=2162688 "$S"
echo "To flash: arduino-cli upload -b $FQBN -p PORT --input-dir $OUT/build $S"
