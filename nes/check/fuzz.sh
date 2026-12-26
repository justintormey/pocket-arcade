#!/bin/bash
# fuzz.sh <build folder> [seed] [games]: breaks both cores with address and undefined-behaviour checks on
cd "$(dirname "$0")"; out=$1; mkdir -p "$out"; F="-std=c++17 -g -O1 -w -fsanitize=address,undefined -fno-sanitize-recover=undefined"
clang++ $F -DOWN -I ../own/src -I ../../doom/src -I ../../doom/src/gb fuzz.cpp -o "$out/fuzz-own" || exit 1
clang++ $F -I ../ported -I ../../doom/src/gb fuzz.cpp -o "$out/fuzz-ported" || exit 1
for k in own ported; do echo "== $k"; "$out/fuzz-$k" ${2:-1} ${3:-300} 2>&1 | head -40; done
