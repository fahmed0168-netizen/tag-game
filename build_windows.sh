#!/bin/sh
set -e
cd "$(dirname "$0")"
TC=${TC:-$HOME/opt/llvm-mingw-20261202-ucrt-ubuntu-22.04-x86_64/bin}
CXX="$TC/x86_64-w64-mingw32-clang++"
mkdir -p build
"$CXX" -std=c++17 -O2 -mwindows -static -I src -I third_party \
  -o build/TAG-GAME.exe \
  src/core/log.cpp src/render/gl_api.cpp src/render/renderer.cpp src/physics/world.cpp \
  src/player/movement.cpp src/player/camera.cpp src/player/hands.cpp src/player/body.cpp \
  src/game/testworld.cpp src/game/tag_rules.cpp src/game/match.cpp src/tests/selftest.cpp src/platform/platform_win32.cpp src/main.cpp \
  -luser32 -lgdi32 -lopengl32
echo "windows build ok: build/TAG-GAME.exe"
