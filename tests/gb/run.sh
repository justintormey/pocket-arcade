#!/bin/bash
# Game Boy host tests. Give a folder to also get PNG pictures there (needs Pillow). "run.sh speed" only times it on this Mac.
set -e
cd "$(dirname "$0")"
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
python3 -B make_roms.py "$tmp/roms" > /dev/null
# The untouched emulator reads and writes outside two of its tables. Those two lines are put right in a copy, or nothing could be compared.
# The third line makes kind 5 RAM bank numbers wrap round, as ours do on purpose.
sed -e 's/ortab\[addr - IO_ADDR\]/ortab[addr - 0xFF10]/' \
    -e 's/for (uint8_t i = number_of_sprites; i > place; --i)/for (uint8_t i = MIN(number_of_sprites, MAX_SPRITES_LINE - 1); i > place; --i)/' \
    -e 's/cart_ram_bank = (val & 0x0F);/cart_ram_bank = (val \& 0x0F) \& (gb->num_ram_banks - 1);/' peanut_upstream.h > "$tmp/peanut_upstream.h"
[ "$(diff peanut_upstream.h "$tmp/peanut_upstream.h" | grep -c '^>')" = 3 ]
cp ref.c snap.h "$tmp"
clang -std=c11 -O2 -w -c "$tmp/ref.c" -o "$tmp/ref.o"
if [ "$1" = speed ]; then
  clang++ -std=c++17 -O2 test.cpp "$tmp/ref.o" -o "$tmp/test"; "$tmp/test" "$tmp/roms" "" speed; exit
fi
clang++ -std=c++17 -Wall -Wextra -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined test.cpp "$tmp/ref.o" -o "$tmp/test"
"$tmp/test" "$tmp/roms" ${1:+"$tmp"}
[ -z "$1" ] && exit
mkdir -p "$1"
python3 - "$tmp" "$1" <<'PY'
import glob, os, sys
from PIL import Image
for f in glob.glob(sys.argv[1] + "/*.ppm"):
    im = Image.open(f)
    im.resize((570, 432), 0).save(os.path.join(sys.argv[2], os.path.basename(f)[:-4] + ".png"))   # the shape it has on the screen
PY
