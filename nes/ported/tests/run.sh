#!/bin/bash
# NES host tests. Give a folder to also get PNG pictures there (needs Pillow). "run.sh speed" only times it on this Mac.
# "run.sh play <game file> <folder for pictures> <script words>" plays a file in place, see playFile in test.cpp.
set -e
cd "$(dirname "$0")"
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
python3 -B make_roms.py "$tmp/roms"
flags="-g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined"
[ "$1" = speed ] && flags=-O2
clang -std=c11 -O2 -w -c ref/ref.c -o "$tmp/ref.o"
# -I: game.h is one folder up from where the core will live
clang++ -std=c++17 -Wall -Wextra $flags -I ../../../doom/src/gb test.cpp "$tmp/ref.o" -o "$tmp/test"
case "$1" in
  speed) exec "$tmp/test" "$tmp/roms" "" speed;;
  play) out=$3; "$tmp/test" "$tmp/roms" "$tmp" play "$2" "${@:4}";;
  *) out=$1; status=0; "$tmp/test" "$tmp/roms" ${1:+"$tmp"} || status=$?;;
esac
[ -z "$out" ] && exit $status
mkdir -p "$out"
python3 - "$tmp" "$out" <<'PY'
import glob, os, sys
from PIL import Image
for f in glob.glob(sys.argv[1] + "/*.ppm"):
    im = Image.open(f)
    im.resize((im.width * 3, im.height * 3), 0).save(os.path.join(sys.argv[2], os.path.basename(f)[:-4] + ".png"))
PY
exit ${status:-0}
