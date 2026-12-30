#!/usr/bin/env bash
# 試作の game/ とテストを Debug で作り、テストを流す(先に本体の build/Debug が要る)
set -eu
HERE="$(cd "$(dirname "$0")" && pwd -W)"; ROOT="$(cd "$(dirname "$0")/../.." && pwd -W)"
CM="/c/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
one() { # 名前 ソース 追加の引数
  [ -f "$HERE/$1/CMakeCache.txt" ] || "$CM" -S "$2" -B "$HERE/$1" -G "Visual Studio 17 2022" -A x64 ${3:-} > "$HERE/build/configure-${1//\//-}.log" 2>&1 || { tail -20 "$HERE/build/configure-${1//\//-}.log"; return 1; }
  "$CM" --build "$HERE/$1" --config Debug > "$HERE/$1/log.txt" 2>&1 || { grep -E "error|エラー" "$HERE/$1/log.txt" | sort -u | head -20; return 1; }
}
mkdir -p "$HERE/build/test"
one build "$ROOT/build/Debug/sdk/game" "-DGOMI_PROJECT=$HERE" & A=$!
one build/test "$HERE/tests" & B=$!
wait $A; wait $B
PATH="$(cd "$ROOT/build/Debug" && pwd):$PATH" "$HERE/build/test/Debug/MotionTrialTest.exe" "$HERE"
