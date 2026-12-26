#!/bin/bash
# run.sh <build folder> [flags]: builds both cores as libs, with a tap on the full line, and the compare program. Reads own/ and ported/, changes nothing there.
set -e
cd "$(dirname "$0")"; out=$1; flags=${2:--O2}; mkdir -p "$out/own" "$out/ported"
cp ../../doom/src/game.h "$out/"; cp ../own/src/nes/* "$out/own/"; cp ../ported/*.{cpp,h} "$out/ported/"
perl -pi -e 's/^  line -= FIRST_LINE;/  TAP(n, line, full);\n$&/' "$out/own/ppu.h"; grep -q TAP "$out/own/ppu.h"
perl -pi -e 's/^  if \(n\.px\) showLine\(n, y\);/  if (n.px) TAP(n, y);\n$&/' "$out/ported/ppu.cpp"; grep -q TAP "$out/ported/ppu.cpp"
I=../../doom/src; clang++ -std=c++17 $flags -w -shared -fPIC -I "$out/own" -I ../own/src -I $I own_lib.cpp -o "$out/own.so"
clang++ -std=c++17 $flags -w -shared -fPIC -I "$out/ported" -I $I/gb -I $I ported_lib.cpp -o "$out/ported.so"
# agnes has no mapper 3: teach a copy of it (its mapper 0 with a picture bank)
mkdir -p "$out/ref"; cp ../ported/tests/ref/* "$out/ref/"; a="$out/ref/agnes.c"
perl -0pi -e 's/bool use_chr_ram;\n/bool use_chr_ram; unsigned bank;\n/; s/case 0:( return)? mapper0_/case 3: case 0:$1 mapper0_/g; s/(gamepack\.chr_rom_offset \+ addr)\]/$1 + mapper->bank * 8192]/; s/(void mapper0_write\(mapper0_t \*mapper, uint16_t addr, uint8_t val\) \{)\n/$1\n    if (mapper->agnes->gamepack.mapper == 3 && addr >= 0x8000) mapper->bank = val % mapper->agnes->gamepack.chr_rom_banks_count;\n/' "$a"
[ "$(grep -c "case 3: case 0:" "$a")" = 3 ]; grep -q "mapper->bank \* 8192" "$a"; grep -q "mapper->bank = val" "$a"
clang -std=c11 -O2 -w -c "$out/ref/ref.c" -o "$out/ref.o"
clang++ -std=c++17 -O2 -w -I ../ported/tests compare.cpp "$out/ref.o" -o "$out/compare"
clang++ -std=c++17 -O2 -w -I ../ported/tests sync.cpp "$out/ref.o" -o "$out/sync"
