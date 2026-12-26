#!/bin/bash
# Host tests for the board's own code. DOOM=folder tests another copy of doom/.
set -e
cd "$(dirname "$0")"
DOOM="${DOOM:-../../doom}"
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
sed -n -e '/^const uint32_t PHONE_GONE_MS/p' -e '/^const int BY_USB/,/^esp_err_t wsText/p' "$DOOM/phone.h" | grep -v '^esp_err_t' > "$tmp/phone_cut.h"
sed -n -e '/^uint32_t keys/p' -e '/^void keysSet/,/^}/p' -e '/^void bootButton/,/^}/p' "$DOOM/doom.ino" > "$tmp/keys_cut.h"
sed "s#\"../../doom/rom.h\"#\"$(cd "$DOOM" && pwd)/rom.h\"#" test.cpp > "$tmp/test.cpp"
clang++ -std=c++17 -Wall -Wextra -Wno-sign-compare -Wno-missing-field-initializers -Wno-deprecated-volatile -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined \
  -I fake -I "$tmp" "$tmp/test.cpp" -o "$tmp/test"
"$tmp/test"
if command -v node > /dev/null; then node page.js "$DOOM/phone.h"; else echo "page: skipped, no node"; fi
