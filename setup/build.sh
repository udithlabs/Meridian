#!/usr/bin/env bash
# Builds Meridian-Setup-<version>.exe (64-bit, one file) on Linux with mingw-w64.
#   ./build.sh [app-folder] [licenses-folder]
# app-folder: where Meridian.exe, README.txt and themes/ are (default: the folder above this one).  licenses-folder: default <app-folder>/licenses.
set -euo pipefail
cd "$(dirname "$0")"
APP=${1:-..}; LIC=${2:-$APP/licenses}
CXX=${CXX:-x86_64-w64-mingw32-g++-posix}
RC=${RC:-x86_64-w64-mingw32-windres}
DLLTOOL=${DLLTOOL:-x86_64-w64-mingw32-dlltool}
MAP_FLAG="-ffile-prefix-map=$PWD=."
FLAGS="-std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-delete-non-virtual-dtor -Wno-misleading-indentation -Wno-missing-field-initializers -Wno-cast-function-type -DUNICODE -D_UNICODE -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00"
if [ -n "${MERIDIAN_WERROR:-}" ]; then FLAGS="$FLAGS -Werror"; fi          # MERIDIAN_WERROR=1: any compiler warning is an error
B=build; mkdir -p "$B"
FP="$CXX $MAP_FLAG $FLAGS"
if [ "$(cat "$B/flags.txt" 2>/dev/null || true)" != "$FP" ]; then rm -f "$B"/*.o; printf '%s' "$FP" > "$B/flags.txt"; fi
echo "  PACK payload"; python3 -I pack.py "$APP" "$LIC" ../src/scene_settings.cpp "$B"
obj() { # name source
  if [ ! -f $B/$1.o ] || [ $2 -nt $B/$1.o ] || [ -n "$(find . ../src -name '*.h' -newer $B/$1.o -print -quit)" ]; then echo "  CXX $2"; "$CXX" "$MAP_FLAG" $FLAGS -c $2 -o $B/$1.o; fi
}
obj astro ../src/astro.cpp; obj weather ../src/weather.cpp; obj locate ../src/locate.cpp; obj moonsprite ../src/moonsprite.cpp; obj gfx ../src/gfx.cpp
obj install install.cpp; obj song song.cpp; obj setup_main setup_main.cpp
trap 'rm -f payload.bin notes.txt' EXIT
echo "  RC  setup.rc"; cp "$B/payload.bin" "$B/notes.txt" . ; $RC -O coff -I . -I ../src setup.rc $B/setup_rc.o ; rm -f payload.bin notes.txt
mkdir -p "$B/delay"
DLIBS=()
for d in d2d1 dwrite winhttp dwmapi ktmw32 winmm; do
  if [ ! -f "$B/delay/lib${d}_delay.a" ] || [ "../src/delay/$d.def" -nt "$B/delay/lib${d}_delay.a" ]; then
    echo "  DLY $d.def"; "$DLLTOOL" -d "../src/delay/$d.def" --output-delaylib "$B/delay/lib${d}_delay.a"
  fi
  DLIBS+=("$B/delay/lib${d}_delay.a")
done
OUT=Meridian-Setup-3.0.5.7.exe
echo "  LD  $OUT"
$CXX -static -mwindows -O2 -Wl,--no-insert-timestamp,--strip-all -o "$OUT" $B/astro.o $B/weather.o $B/locate.o $B/moonsprite.o $B/gfx.o $B/install.o $B/song.o $B/setup_main.o $B/setup_rc.o \
  "${DLIBS[@]}" -ldelayimp -lwindowscodecs -lole32 -loleaut32 -luuid -lshell32 -lgdi32 -luser32 -ladvapi32
ls -la "$OUT"
