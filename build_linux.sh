#!/bin/sh
set -e
cd "$(dirname "$0")"
SDLINC=${SDLINC:-$HOME/opt/sdl/SDL2-2.28.5/include}
SDLLIB=${SDLLIB:-/usr/lib/x86_64-linux-gnu/libSDL2-2.0.so.0}
mkdir -p build
g++ -std=c++17 -O2 -Wall -Wno-unused-parameter -I src -I third_party -I "$SDLINC" \
  -o build/tag-linux \
  src/core/log.cpp src/render/gl_api.cpp src/render/renderer.cpp src/physics/world.cpp \
  src/player/movement.cpp src/player/camera.cpp src/player/hands.cpp src/player/body.cpp \
  src/game/testworld.cpp src/game/tag_rules.cpp src/game/match.cpp src/tests/selftest.cpp src/platform/platform_sdl.cpp src/main.cpp \
  "$SDLLIB"
echo "linux build ok: build/tag-linux"
