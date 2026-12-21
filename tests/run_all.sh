#!/usr/bin/env bash
# Builds and runs all 21 portable unit tests (g++ on Linux, macOS, MSYS2, or Windows MinGW-w64).
# Run from the source folder:  bash tests/run_all.sh
set -euo pipefail
cd "$(dirname "$0")/.."

WIN_HOST=0
case "$(uname -s 2>/dev/null || echo "")" in
    MINGW*|MSYS*|CYGWIN*|Windows_NT*) WIN_HOST=1 ;;
esac
if [ -n "${WINDIR:-}" ] || [ "${OS:-}" = "Windows_NT" ]; then WIN_HOST=1; fi

if [ "$WIN_HOST" = "1" ]; then
    OUT="${TEMP:-${TMPDIR:-build-tests}}/meridian-tests"
    SAN="-static"
    WIN_LIBS="-lwinhttp -lole32 -loleaut32 -luuid"
    EXE=".exe"
    LOCATE_EXTRA="src/weather.cpp src/astro.cpp"
    WIN_WX_EXTRA="src/weather.cpp"
else
    OUT="${TMPDIR:-/tmp}/meridian-tests"
    SAN="-fsanitize=address,undefined"
    WIN_LIBS=""
    EXE=""
    LOCATE_EXTRA=""
    WIN_WX_EXTRA=""
fi
mkdir -p "$OUT"
CXX=${CXX:-g++}
FLAGS="-std=c++17 -Wall -Wextra -Wno-unused-parameter -pthread -I src $SAN"
run() { name=$1; shift; echo "== $name"; $CXX $FLAGS "$@" $WIN_LIBS -o "$OUT/$name$EXE" && "$OUT/$name$EXE"; }

run expr_test      tests/expr_test.cpp src/expr.cpp
run minijson_test  tests/minijson_test.cpp
"$OUT/minijson_test$EXE" tests/sample_*.json
run textesc_test   tests/textesc_test.cpp
run textedit_test  tests/textedit_test.cpp
run dates_test     tests/dates_test.cpp src/astro.cpp
run alarm_test     tests/alarm_test.cpp src/astro.cpp
run clockguard_test tests/clockguard_test.cpp
run locate_test    tests/locate_test.cpp src/locate.cpp $LOCATE_EXTRA
run holidays_test  tests/holidays_test.cpp src/holidays.cpp src/astro.cpp
run holidays_regions_test tests/holidays_regions_test.cpp src/holidays.cpp src/astro.cpp
run reveal_test    tests/reveal_test.cpp
run daily_test     tests/daily_test.cpp
run ufo_audio_test tests/ufo_audio_test.cpp
run regression_292_test tests/regression_292_test.cpp src/astro.cpp src/expr.cpp src/holidays.cpp src/skyevents.cpp src/storms.cpp src/today.cpp src/weather.cpp
run regression_295_test tests/regression_295_test.cpp src/astro.cpp src/storms.cpp src/weather.cpp
run regression_297_test tests/regression_297_test.cpp src/astro.cpp src/holidays.cpp src/skyevents.cpp src/today.cpp src/weather.cpp
run regression_298_test tests/regression_298_test.cpp
run regression_300_test tests/regression_300_test.cpp src/spacewx.cpp src/astro.cpp $WIN_WX_EXTRA
run quakes_test    tests/quakes_test.cpp src/quakes.cpp src/astro.cpp $WIN_WX_EXTRA
# the setup's install-folder check (header only, no Windows needed)
run pathcheck_test -I setup tests/pathcheck_test.cpp
run song_test      -I setup tests/song_test.cpp
echo "all test programs passed"
