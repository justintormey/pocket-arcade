#!/bin/bash
# Sleigh Run host tests. Give a folder to also get PNG pictures there (needs python3 with Pillow).
set -e
cd "$(dirname "$0")"
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
clang++ -std=c++17 -Wall -Wextra -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined test.cpp -o "$tmp/test"
"$tmp/test" ${1:+"$tmp"}
[ -z "$1" ] && exit
mkdir -p "$1"
python3 - "$tmp" "$1" <<'PY'
import glob, os, sys
from PIL import Image
for f in glob.glob(sys.argv[1] + "/*.ppm"):
    im = Image.open(f)
    im.resize((im.width * 3, im.height * 3), 0).save(os.path.join(sys.argv[2], os.path.basename(f)[:-4] + ".png"))
PY
