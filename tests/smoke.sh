#!/bin/sh
# usage: tests/smoke.sh PATH-TO-PROGRAM
# Plays tests/smoke.txt headless, checks that the game saved, then
# starts it again and checks that the save loads.
set -e
prog="$1"
here=$(cd "$(dirname "$0")" && pwd)
out="$PWD/smoke-out"
rm -rf "$out"; mkdir -p "$out/home"
cd "$out"
# on Windows (MSYS2) the program wants Windows-style paths
if command -v cygpath >/dev/null 2>&1; then
  here=$(cygpath -m "$here"); out=$(cygpath -m "$out")
fi
SDL_VIDEODRIVER=dummy MACMORIA_SCRIPT="$here/smoke.txt" \
  MACMORIA_HOME="$out/home" "$prog" -n
test -s "$out/home/moria-save" || { echo "FAIL: no save file"; exit 1; }
test -s "$out/shot-2-town.pgm" || { echo "FAIL: no screenshot"; exit 1; }
# start again without -n: the saved character must load
SDL_VIDEODRIVER=dummy MACMORIA_SCRIPT="$here/reload.txt" \
  MACMORIA_HOME="$out/home" "$prog"
test -s "$out/shot-5-reload.pgm" || { echo "FAIL: saved game did not load"; exit 1; }
echo "smoke test passed: $(ls "$out"/*.pgm | wc -l) screenshots, save file written"
