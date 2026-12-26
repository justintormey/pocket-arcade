#!/bin/bash
# aim.sh <build folder> test|time game.nes...: the aimed checks (sanitizers on), or the time per frame at -O2
cd "$(dirname "$0")"; out=$1; what=$2; shift 2; mkdir -p "$out"; F="-O2"; [ $what = test ] && F="-O1 -g -fsanitize=address,undefined"
clang++ -std=c++17 $F -w -DOWN -I ../own/src -I ../../doom/src -I ../../doom/src/gb aim.cpp -o "$out/aim-own" || exit 1
clang++ -std=c++17 $F -w -I ../ported -I ../../doom/src/gb aim.cpp -o "$out/aim-ported" || exit 1
for k in own ported; do echo "== $k"; "$out/aim-$k" $what "$@" 2>&1 | head -90; done
