#!/usr/bin/env bash
# Smoke test of an assembled SDK package (CI and the SDK release): vt new + vt build, the build cache, a
# compile error, a refused source, and the CMake route. Needs Emscripten (EMSDK set, emsdk_env sourced).
#   sdk/smoke.sh <package dir>
set -euo pipefail
sdk=$(cd "$1" && pwd)
vt="$sdk/bin/vt"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"

expect_wasm() {
    test "$(head -c 4 "$1" | od -An -tx1 | tr -d ' ')" = "0061736d" || { echo "not a wasm module: $1"; exit 1; }
}

"$vt" version
"$vt" new game
test -f game/src/game.cpp && test -f game/scenes/main.vtscene && test -f game/CMakeLists.txt && test -f game/.gitignore
test -f game/assets/curves/Path.vtcurve
"$vt" build game | tee build.log
grep -q "1 compiled, 0 cached" build.log
expect_wasm game/build/game.wasm
"$vt" check game/build/game.wasm

echo "--- rebuild uses the cache"
"$vt" build game | tee build.log
grep -q "0 compiled, 1 cached" build.log

echo "--- a compile error is reported with its location"
cp game/src/game.cpp game.cpp.orig
echo "int broken() { return missing_name; }" >> game/src/game.cpp
if "$vt" build game 2> error.log; then echo "a broken build succeeded"; exit 1; fi
grep -q "game/src/game.cpp:[0-9]*:[0-9]*: error: use of undeclared identifier 'missing_name'" error.log

echo "--- the server's source rules apply"
cp game.cpp.orig game/src/game.cpp
printf '#include <fstream>\n' > game/src/io.cpp
if "$vt" build game 2> policy.log; then echo "a refused source built"; exit 1; fi
grep -q "src/io.cpp" policy.log
rm game/src/io.cpp

echo "--- vt export (when the package has the player)"
if [ -d "$sdk/player" ]; then
    "$vt" export game --name "Smoke Test" | tee export.log
    for f in index.html index.js index.wasm game.pak HOSTING.md serve.py brand/verteron-icon.svg; do test -f "game/build/export/$f"; done
    head -c 8 game/build/export/game.pak | grep -q VTPAK001
    grep -q '<meta name="verteron-package" content="game.pak">' game/build/export/index.html
    grep -q '<title>Smoke Test</title>' game/build/export/index.html
    "$vt" export game > /dev/null # replaces its own earlier export
    mkdir other && touch other/keep
    if "$vt" export game --out other 2> out.log; then echo "vt export overwrote a foreign folder"; exit 1; fi
    test -f other/keep
else
    echo "(no player in this package: skipped)"
fi

echo "--- vt new does not overwrite sources"
if "$vt" new game; then echo "vt new overwrote a project"; exit 1; fi

echo "--- the CMake route"
rm game/build/game.wasm
emcmake cmake -S game -B game/build/cmake -DVerteronSDK_DIR="$sdk/cmake" > cmake.log
cmake --build game/build/cmake
expect_wasm game/build/game.wasm
test -f game/build/cmake/compile_commands.json

echo "SDK smoke test passed"
