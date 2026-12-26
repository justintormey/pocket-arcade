#!/bin/bash
# Makes the test games and runs all tests. The built program goes to a temporary folder.
set -e
cd "$(dirname "$0")"
out=$(mktemp -d); trap 'rm -r "$out"' EXIT
python3 -B make_roms.py >/dev/null
clang++ -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -o "$out/test" test.cpp
"$out/test"
