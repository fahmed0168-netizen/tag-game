# TAG GAME - Phase 1 + 2 report (pure C++, no engine)

Build v0.2.1: `TAG-GAME.exe`, PE32+ x86-64 GUI, statically linked (imports: KERNEL32, USER32, GDI32, OPENGL32, msvcrt). Source: `tag-game-src.zip`.

## What was built

**Phase 1, foundation.** A Win32 + WGL window with a hand-created OpenGL 3.3 core context (no GLFW, no SDL, no glad, no engine), a runtime GL loader, a batched vertex-colour renderer with directional light and distance fog, a procedural 5x7 bitmap font and HUD, a fixed 120 Hz simulation loop, a plain-text settings file, and a parkour test course.

**Phase 2, movement engine.** One centralised `MovementController` at a fixed 1/120 s: acceleration and friction based ground movement with momentum retention, variable jump height, jump buffering, coyote time, air control, wall jumping with surface normal and anti-spam, wall climbing with ceiling checks, ledge grabbing with clearance checks, sliding with height reduction and stand-up blocking, vaulting with trajectory and landing clearance, a first-person camera (smoothing, sensitivity, FOV, landing dip, jump kick, head bob, speed FOV, wall-clip pull-in) and a two-hand interaction system with real world probes.

Collision is a vertical capsule against axis-aligned boxes and inclined planes, substepped, with surface flags driving behaviour (climbable, no-vault).

## How it was verified

Everything below was executed, not assumed. The suite drives the real controller against the real course at the real timestep and asserts measured values: **50 passed, 0 failed** (full log in `selftest.log`).

| Check | Measured |
|---|---|
| Speed after one physics frame | 0.283 m/s (not an instant start) |
| Speed ramp | 1.70 m/s at 0.05 s, 3.40 at 0.10 s, 6.60 (max) at 0.25 s |
| Stop from full speed | 0.258 s, 0.81 m of slide (not an instant stop) |
| Sprint | 9.37 m/s vs 6.60 m/s walking |
| Momentum on a direction change | 6.60 m/s forward kept while strafing |
| Jump apex, held / tapped | 1.19 m / 0.34 m (variable jump height works) |
| Coyote time | accepted 80 ms after leaving ground, rejected at 300 ms |
| Jump buffer | press 0.1 s before landing fires on the landing frame |
| Wall jump | 6.20 m/s away from the wall, 6.00 m/s up, anti-spam limits mashing |
| Wall climb | 2.15 m at 3.10 m/s, stopped by the 4.00 m ceiling |
| Ledge grab | grabs the 2.60 m lip, pull-up ends standing at 2.60 m; refuses a lip with no clearance |
| Slide | 0.85 m tall, 9.37 -> 10.03 m/s, cannot stand under 0.95 m, stands when clear |
| Vault | clears a 0.70 m box and lands past it; refuses a 1.60 m box |
| Slope | 18 deg ramp, 0 of 95 frames airborne, no downhill creep when standing |
| Hands | both hands report contact, deepest hand stays 0.045 m off the wall |
| Stability | 20 s chaotic input, no NaN, 2.0 us per physics step, deterministic |

Visual verification: the demo ran twice, once as the Linux build under Xvfb with Mesa llvmpipe and once as the actual Windows exe under wine with a software GL context. Both produced the same 25 screenshots, taken from a chase view so the player capsule is visible against the course, with the live HUD.


## Input axes (v0.2.1)

Both reported defects were sign errors, and both were fixed at the source rather than by
flipping a sign at the call site.

The world is right-handed with +Y up and forward is `(sin yaw, 0, cos yaw)`, so the camera's
right vector is `forward x up = (-cos yaw, 0, sin yaw)`. The code used
`(cos yaw, 0, -sin yaw)`, which is exactly the negated vector: it was the *left* vector.
That is why D strafed left. The same wrong vector fed the wall probes, the hands and the
arm rendering, so all of them now use one corrected definition.

Yaw grows toward +X, and at yaw 0 the camera's right is -X, so increasing yaw turns left.
The mouse handler did `yaw += dx`, which turned the view left on a rightward mouse movement.
It is now `yaw -= dx`. Pitch was already correct: screen dy is positive downward, and
`pitch -= dy` looks up, so it was left alone.

New settings, in `movement.cfg`, defaulting to the correct behaviour:
`invertMouseX` and `invertMouseY`. F5 reloads them.

Proven by scripted input, not by reading the diff:

| Check | Measured |
|---|---|
| D moves along the camera right vector | moved (-1.70, 0, 0): 1.70 m along right, 0.00 m along forward |
| D moves toward -X when facing +Z | dx = -1.70 m |
| A moves the opposite way | dx = +1.70 m |
| D follows the camera when facing +X | moved (0, 0, +1.70), right of a +X facing camera is +Z |
| Mouse right turns right | yaw -37.82 deg, new forward points 0.61 along the old right vector |
| Mouse right leaves pitch alone | pitch 0.000 deg |
| Mouse up looks up | pitch +20.17 deg, forward.y +0.34 |
| invert_mouse_x flips horizontal | yaw +37.82 deg with the flag on |
| invert_mouse_y flips vertical | pitch -20.17 deg with the flag on |

Screenshots in the zip: `26/27-strafe-right.png` (position 0.00 -> -1.70 on the HUD while
facing +Z), `28-look-forward.png`, `29-look-mouse-right.png` (the ramp slides left and the
stairs come to the centre), `30-look-mouse-up.png` (the horizon drops).


## What is NOT verified

- **Real Windows hardware.** The exe was executed under wine, not on Windows, and not on the target GT 210 / Core 2 Duo. Frame rate there is unmeasured. The renderer is deliberately simple (one shader, static merged geometry, no shadows, no post), but that is a design choice, not a measurement.
- **Real mouse and keyboard.** Input was driven by the scripted demo and the harness. The Win32 input path is wired up but no human has used it.
- **Feel.** The numbers are in spec ranges and the mechanics fire, but whether it feels right is the user's call; movement.cfg exists so it can be tuned without a rebuild.
- **800x600** was not screenshotted. The HUD scale derives from window size and the layout is resolution independent, but only 1280x720 was captured.

## Known limitations

- Wall climb is bound to Left Alt and only works on surfaces flagged climbable.
- Hand propulsion is implemented but off by default (`handPropulsion` in movement.cfg).
- No audio, menus, maps, tag system or networking yet: those are phases 4 to 8 of the document and were out of scope for this build.
