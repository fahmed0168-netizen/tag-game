# TAG GAME

A multiplayer parkour tag game written in **pure C++17 + OpenGL 3.3, with no engine**.
Windows 64-bit. Built for low-end hardware (NVIDIA GT 210, Core 2 Duo, 8 GB RAM).

This repository currently contains **Phase 1 (project foundation)** and
**Phase 2 (movement engine)** of the design: a hand-made platform layer, renderer and
a complete movement system in a parkour test course. Menus, maps, lobby, tag rules,
cosmetics, audio and networking come later.

## Download

Grab `TAG-GAME-v0.3.0-win64.zip` from the [latest release](../../releases/latest),
unzip it anywhere and run `TAG-GAME.exe`. No installer, no runtime, no .NET, no
Visual C++ redistributable.

## Controls

| Key | Action |
|---|---|
| W A S D | move |
| Mouse | look |
| Space | jump (hold for a higher jump) |
| Left Shift | sprint |
| Left Ctrl | crouch / slide (press while sprinting) |
| Left Alt | wall climb (hold against a climbable wall, in the air) |
| E | hand push (when hand propulsion is enabled) |
| R | respawn |
| F1 | debug drawing |
| F2 | toggle hand propulsion |
| F5 | reload `movement.cfg` |
| F12 | screenshot |
| Esc | quit |

## Camera

V switches between first and third person. The third person boom collides with the world and
pulls in rather than clipping; boom distance, height, shoulder offset and padding are in
`movement.cfg`. In third person the player body is visible and animated from behind, and the
hands stay attached to it.

## Input

Strafe and horizontal look were fixed in v0.2.1 (D strafed left and the mouse turned left).
Either mouse axis can be flipped in `movement.cfg` with `invertMouseX` / `invertMouseY`;
press F5 in game to reload.

## Movement

- acceleration and friction based ground movement, momentum retained through direction changes
- variable jump height, jump buffering, coyote time, air control
- wall jumping using the surface normal, with anti-spam on the same wall
- wall climbing on climbable surfaces, blocked by ceilings
- ledge grabbing with clearance checks, pull up or drop
- sliding with height reduction, momentum preserved, stand-up blocked under low ceilings
- vaulting with a trajectory and landing clearance check
- first-person camera with smoothing, FOV effects, landing dip, head bob and wall pull-in
- two-hand interaction system with real world probes (hands cannot pass through walls)

Every value lives in `movement.cfg` and can be changed without rebuilding.

## Build

Windows (cross-compiling from Linux with llvm-mingw):

```
TC=/path/to/llvm-mingw/bin ./build_windows.sh
```

Linux (for development, SDL2 for the window):

```
./build_linux.sh
```

The game itself only uses the platform layer: `src/platform/platform_win32.cpp` (Win32 + WGL)
or `src/platform/platform_sdl.cpp` (SDL2, development only).

## Tests

The movement engine has a deterministic test suite that drives the real controller against
the real test course at the fixed 120 Hz timestep:

```
TAG-GAME.exe --selftest
```

63 checks, covering acceleration, friction, jumping, coyote time, jump buffering, air
control, wall jumping, wall climbing, ledge grabbing, sliding, vaulting, slopes and the hand
system. See [REPORT.md](REPORT.md) for the measured numbers and for what is not verified.

## Screenshots

![walking the course](screenshots/03-walk-accel.png)
![ledge grab](screenshots/17-ledge-grab.png)
![vaulting](screenshots/23-vault.png)
![looking right](screenshots/29-look-mouse-right.png)
![third person](screenshots/31-third-person-run.png)
