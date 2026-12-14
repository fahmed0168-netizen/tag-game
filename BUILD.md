# Building TAG GAME

Pure C++17 and OpenGL 3.3. No engine, no CMake, no package manager.

## Windows (64-bit) - the shipped build

Needs an LLVM-MinGW toolchain (or any mingw-w64 g++) on PATH. The shipped exe is built with
LLVM-MinGW, msvcrt variant, and links nothing at runtime.

```
./build_windows.sh
```

Output: `build/TAG-GAME.exe`. Copy it next to `assets/` and `movement.cfg` - the game reads
`assets/audio/wav/` for sound and writes `movement.cfg` and `tag-profile.txt` beside itself.

## Linux

Needs g++, SDL2 headers and library, and OpenGL.

```
SDLINC=/usr/include/SDL2 SDLLIB=/usr/lib/x86_64-linux-gnu/libSDL2-2.0.so.0 ./build_linux.sh
```

Output: `build/tag-linux`.

## Third party

- ENet 1.3.18 (MIT), vendored under `third_party/enet`.
- SDL2, Linux only.
- Everything else - renderer, physics, movement, modes, bots, lobby, maps, audio mixer - written
  for this project.
- Audio recordings: see `assets/audio/LICENSES.md`.

## Tests you can run yourself

```
TAG-GAME.exe --selftest      # 109 checks, exits with the number that failed
TAG-GAME.exe --reach         # walks every map route with the real controller, prints the table
TAG-GAME.exe --audiotest     # opens the audio device, plays every sound once, reports per sound
TAG-GAME.exe --bench 240     # measures frame time, draw calls, physics cost and memory here
TAG-GAME.exe --menutest      # drives the menu with synthetic mouse events (SDL build only)
```
