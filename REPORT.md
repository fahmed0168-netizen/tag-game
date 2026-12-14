# TAG GAME - Phase 1 + 2 report (pure C++, no engine)

Build v0.3.0: `TAG-GAME.exe`, PE32+ x86-64 GUI, statically linked (imports: KERNEL32, USER32, GDI32, OPENGL32, msvcrt). Source: `tag-game-src.zip`.

## What was built

**Phase 1, foundation.** A Win32 + WGL window with a hand-created OpenGL 3.3 core context (no GLFW, no SDL, no glad, no engine), a runtime GL loader, a batched vertex-colour renderer with directional light and distance fog, a procedural 5x7 bitmap font and HUD, a fixed 120 Hz simulation loop, a plain-text settings file, and a parkour test course.

**Phase 2, movement engine.** One centralised `MovementController` at a fixed 1/120 s: acceleration and friction based ground movement with momentum retention, variable jump height, jump buffering, coyote time, air control, wall jumping with surface normal and anti-spam, wall climbing with ceiling checks, ledge grabbing with clearance checks, sliding with height reduction and stand-up blocking, vaulting with trajectory and landing clearance, a first-person camera (smoothing, sensitivity, FOV, landing dip, jump kick, head bob, speed FOV, wall-clip pull-in) and a two-hand interaction system with real world probes.

Collision is a vertical capsule against axis-aligned boxes and inclined planes, substepped, with surface flags driving behaviour (climbable, no-vault).

## How it was verified

Everything below was executed, not assumed. The suite drives the real controller against the real course at the real timestep and asserts measured values: **63 passed, 0 failed** (50 movement and input checks, 6 camera checks, 7 feel measurements) (full log in `selftest.log`).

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



## Movement controller rebuild (v0.3.0)

The previous controller accelerated and braked like a Quake-style shooter: velocity was
pushed toward the wish speed by an acceleration value, and friction pulled it down when the
keys were released. It was correct and it measured fine, and it still felt like the game was
fighting the player. So the horizontal control was replaced rather than re-tuned.

The new model blends the horizontal velocity *vector* toward the wish velocity with short
time constants, instead of accumulating acceleration:

- **Ground**: one fast blend. Direction changes and speed changes land in a couple of frames.
- **Letting go**: a hard settle, not a slide. Sliding is a move of its own now.
- **Above the cap**: speed that arrives from a jump or a wall jump bleeds slowly, so momentum
  survives between contacts instead of being clipped off on landing.
- **Air**: the same blend with a softer constant, which gives real authority to correct a jump.
- **Vector blending** is what makes a 180 degree reversal work at all: a direction-only blend
  approaches zero asymptotically and never actually reverses. That was measured and fixed.

Detection got more generous and then commits: the wall probe reaches 0.60 m, a wall jump is
still accepted 120 ms after the wall leaves the probe, the ledge window widened to 0.30-1.25
body heights and accepts grabs while still rising, and the vault accepts obstacles from 3 m/s.

### Before and after, measured

`tuningPreset = 0` is the new default; `1` is the softer v0.2.1 feel, kept in the file so
nothing is lost. Both columns come from the same 63-check suite.

| Measure | Before (v0.2.1 feel, preset 1) | After (v0.3.0 default) |
|---|---|---|
| Time to 95% of full speed | 250 ms | **100 ms** |
| Time to stop from full speed | 425 ms | **167 ms** |
| Distance to stop | 0.63 m | **0.23 m** |
| 180 degree reversal | 75 ms | **33 ms** |
| Air authority vs ground | 68% | **85%** |
| Mid-air correction of a jump | 1.77 m | **2.50 m** |
| Wall jump window at sprint | 64 ms + 120 ms coyote | 64 ms + 120 ms coyote |
| Vault window at sprint | 84 ms | 84 ms |
| Ledge grab window at sprint | 182 ms | 182 ms |

Speed after a single physics frame is 1.46 m/s, so the control is immediate without being a
teleport to full speed. The suite passes 63 of 63 on the default preset. Preset 1 fails the
four responsive targets by design, which is what makes the two columns meaningful.

## Third person camera (v0.3.0)

V toggles between first and third person; `thirdPerson = 1` in `movement.cfg` starts in
third. It is an orbit boom behind the player: the eye is recomputed from the player position
every frame, so it adds no lag and cannot fight the controller, and only the boom *length* is
smoothed, and only when it extends. A wall pulls it in at once.

| Check | Measured |
|---|---|
| First person eye at the head | 0.042 m from the head position |
| Third person boom behind the player | 3.63 m behind, boom 3.63 m of 3.60 m |
| Boom pulls in against a wall | shortened to 0.46 m of 3.60 m |
| Camera never inside geometry | eye 0.30 m in front of the wall face, line from the player clear |
| Look direction identical in both modes | forward (0.00 0.00 1.00) at yaw 0 |
| Player path identical in both modes | delta 0.000000000 m over a scripted 2 s run |

The body is procedural (torso, head, legs, shoes, arms that follow the real hand positions),
animated from the movement state: leg swing from speed, tucked legs in the air, lowered body
when sliding, arms reaching where the hand probes are. It is hidden when the boom is shorter
than 1.15 m, so the camera never sits inside the player's own chest.

Boom distance, height, shoulder offset and collision padding are in `movement.cfg` with
everything else, and F5 reloads them.


## What is NOT verified

- **Real Windows hardware.** The exe was executed under wine, not on Windows, and not on the target GT 210 / Core 2 Duo. Frame rate there is unmeasured. The renderer is deliberately simple (one shader, static merged geometry, no shadows, no post), but that is a design choice, not a measurement.
- **Real mouse and keyboard.** Input was driven by the scripted demo and the harness. The Win32 input path is wired up but no human has used it.
- **Feel.** The numbers are in spec ranges and the mechanics fire, but whether it feels right is the user's call; movement.cfg exists so it can be tuned without a rebuild.
- **800x600** was not screenshotted. The HUD scale derives from window size and the layout is resolution independent, but only 1280x720 was captured.

## Known limitations

- Wall climb is bound to Left Alt and only works on surfaces flagged climbable.
- Hand propulsion is implemented but off by default (`handPropulsion` in movement.cfg).
- No audio, menus, maps, cosmetics or networking yet: those are later phases of the document and were out of scope for this build.


# Phase 4 - tag gameplay

## What was built

- **Player states.** `NotTagged`, `Tagged`, `Frozen`, `Eliminated`, plus a per-player
  "safe until" timestamp for the tag cooldown.
- **Tag detection.** One authority, `TagManager`, with a single `validate()` / `commit()`
  pair. Tag radius 1.70 m, 0.90 s per-player cooldown after a tag, 0.25 s global lockout so
  two tags cannot land on the same frame. Nothing else in the game changes a player's state,
  so a network layer can replace the caller without touching the rules.
- **Four modes.** Classic tag, infection, freeze tag, last standing. Each is a `GameModeBase`
  subclass that owns its own tag handling, win condition and status line.
- **Round manager.** Countdown (3 s) -> Playing -> Results, with restart, forced end and a
  results object carrying winner, duration, tag count and one line per player (placement,
  tags made, times tagged).
- **HUD.** Mode name, time left, your state, tags made, times tagged, player count, current
  tagger, the mode's status line, and the full results block on the results screen.
- **Mode and bot selection.** Keys 1-4 pick the mode, B and N add and remove bots, R restarts.
  `--mode` and `--bots` on the command line do the same.
- **Bots.** The same movement controller with a 15 Hz decision tick: chase when tagger, flee
  and weave when not. Taggable and able to tag.

## Checks

`./build/tag-linux --selftest` -> **84 passed, 0 failed**. That is the 63 movement and camera
checks from phases 2 and 3 plus 21 new ones: tag radius and cooldown, tagger transfer, no
self-tag, no tag through a cooldown, infection spreading, freeze tag freezing, last standing
eliminating, each mode's win condition, results content, and bots moving and tagging.

## What I actually observed

Ran the built Windows exe under wine with 5 bots in each of the four modes, scripted input,
1280x720, and captured screenshots at 6.5 s and just after a tag in each mode:

- Classic tag: 5 tag events in 7 s, local player left `NOT_TAGGED`, HUD tagger `BOT FIVE`.
- Infection: local player `TAGGED` after 3 events, time left counting down.
- Freeze tag: local player `FROZEN`.
- Last standing: local player `ELIMINATED`.
- 36 tag events logged across the four modes; every event printed the two players and the
  distance the tag landed at (1.68 m, 1.19 m, 0.21 m and so on, all inside the 1.70 m radius).

## What is NOT verified

- **Bots versus a human.** No human has played a round. Bot difficulty, how fun the chase is
  and whether the modes are balanced is unmeasured; it is tuned for "simple and cheap".
- **Bots get a 1.12x speed multiplier when they are the tagger.** An equal-speed chaser never
  closes the gap on an equal-speed runner, so rounds produced no tags. This is an AI aid, not
  a rule change: the tag rules, radius and cooldowns are identical for everyone.
- **Server authority is architectural, not networked.** "Server-authoritative tagging" here
  means one `validate()`/`commit()` authority that a network layer can sit behind. There is no
  server and no networking yet.
- **Real Windows, real hardware, real mouse and keyboard** - same as before: wine under
  Xvfb with scripted input, not a GT 210 and not a human at a desk.
- **800x600** still not screenshotted.


# v0.4.1 - the "I can see no body" fix

He played v0.4.0 with 8 players, the tag system running and himself getting tagged, and could
see no other player at all. Three separate causes, all three fixed.

## 1. The bots ran out of sight (the main one)

The bot decision tick set `sprint = target further than 5 m`. A runner therefore sprinted
flat out away from the tagger from the first second of the round, forever, until it hit the
course boundary. Measured on a still player, 7 s after loading, default settings:

| | before | after |
|---|---|---|
| bot 1 | 25.8 m away, behind | 10.8 m away |
| bot 2 | 27.8 m away | 16.8 m away |
| bot 3 | 34.5 m away, in view but a speck | 15.4 m away, in view |
| bot 4 | 32.2 m away, in view but a speck | 14.5 m away, in view |
| bots in view | 2 of 4 | 3 of 4 |
| bots in view, 8-player match | 4 of 7 | 6 of 7 |

Now a runner sprints only while the tagger is within 12 m, and then at 0.88x speed so a chase
can actually close; otherwise it drifts around the middle of the arena at 0.72x, in sight. The
arena bound dropped from 30 m to 18 m.

## 2. The default camera was first person

`thirdPerson` defaulted to off, so a new player saw hands and nothing else: no character at
all, which reads exactly as "no models". The game now starts in third person. V still switches.

## 3. The third person body was hidden outright

The old rule skipped your own body whenever the boom was shorter than 1.15 m, which happens
against any wall. Now the body is drawn unless the camera is genuinely inside it (within
0.40 m of the chest), and a short boom slides the camera up to your shoulder and tilts the view
down, so you see your arm, shoulder and hands instead of nothing. Measured in the worst case,
standing with your back 0.55 m from a 3 m wall: boom 0.35 m, camera-to-chest 1.05 m, body
drawn. In the open, boom 3.63 m, body fully in frame.

## Also added, because "which one is the tagger" was unreadable at distance

- Distinct shirt colours for all eight players.
- The tagger wears hot red.
- A floating pyramid over every other player, coloured by state: red tagger, amber tagged,
  light blue frozen, grey eliminated. Four triangles each, no text, no billboards to compute.
- Name and state printed over every other player, projected from the camera basis, with
  overlap suppression so a cluster stays readable.
- Eliminated players keep a grey body instead of vanishing.
- The HUD now shows the bot count and the keys: `BOTS 4  B +BOT  N -BOT  R RESTART`.

## How this was checked

A `--smoke` harness loads the game exactly as a player would, with no flags, steps it, logs what
the camera can actually see and writes a frame:

- Default load: third person, 5 players (4 bots), 5 bodies drawn, 3 bots in view, own body
  visible.
- 8-player match: 8 bodies drawn, 6 bots in view.
- Back to the wall: boom 0.35 m, body still drawn.
- Per mode, 8 players: 8 bodies drawn in every mode; 7 bots in view in classic tag and last
  standing, 4 to 6 in infection and freeze tag.
- First person chase: 4 bots in frame at 10.50 m/s while running one down.

Self-test: **84 passed, 0 failed** (unchanged; the movement and camera checks still pass).

## Still not verified

- No human has played this build either. The numbers above are from scripted input under wine.
- Not run on real Windows or the GT 210.
- The marker and label passes are cheap but their cost on a GT 210 is unmeasured.


# v0.4.2 - F1 was hiding every character

He found it himself: pressing F1 made the players appear. The cause was not a driver difference
and not the character mesh. The interactive loop rendered the frame twice:

    renderFrame()                       // scene, bodies, markers, labels, HUD
    if(showDebug){ beginScene(); drawMesh(world); drawDynamicTris(arms); drawLines(); drawHud(); }

The second pass re-rendered the world and the HUD over the first one, and it never submitted the
character bodies or the state markers. `showDebug` defaults to on, so the shipped build started
in the state where every character was painted over: names (HUD) stayed, bodies (scene) went.
That is exactly what he reported.

Fixed by deleting the second pass. The debug lines are drawn inside the single scene pass in
`renderFrame()`, so F1 now only adds or removes the capsule and wall-normal overlay.

Why my own captures did not catch it: the screenshot harness forced `showDebug = false` before
rendering, which skipped the second pass entirely. The harness now runs with the shipped default,
so this class of bug cannot hide behind it again.

Also added: an always-visible controls line at the bottom of the HUD
(`WASD MOVE  SPACE JUMP  SHIFT SPRINT  CTRL SLIDE  ALT WALLCLIMB  V CAMERA  F1 DEBUG  F5 RELOAD CFG  ESC QUIT`),
so the keys are readable without pressing anything.

Two things I changed while chasing the wrong suspect, kept because they are cheap and they help
the next report: character bodies now have their own vertex buffer instead of sharing the debug
line buffer, and a one-page `gl-diagnostics.txt` is written next to the exe on startup (GL
version, renderer, GLSL version, program link status, uniform locations, mesh and buffer sizes,
body draw counts, GL error). Zero-area triangles now get a safe normal instead of a NaN one.

Checks: 88 passed, 0 failed (84 previous plus four on the character body geometry: no NaN
vertices, no degenerate triangles, fits the buffer, the box fallback figure has geometry).


# Phase 5 - multiplayer

## What was built

- **ENet 1.3.18, vendored** under `third_party/enet` and compiled into both builds. UDP port
  7777, up to 10 players in a session, as the design document specifies.
- **Host authority.** The host runs the match and owns every decision: spawning, tag attempts,
  state changes, round start, round end, mode transitions. Clients send input and nothing else.
  The tag decision is the phase 4 `TagManager::validate/commit` authority, unchanged and not
  duplicated: `RoundManager::update` runs it on the host, and the result is broadcast. A client
  cannot announce a tag; it has no code path that produces one.
- **Replication.** Client input at 30 Hz, snapshots at 25 Hz. A snapshot carries every player's
  position, yaw, state, tagger/infected flags, tag counts and name, plus the phase, the clock,
  the tagger and the tag count. A snapshot is 74 to 134 bytes in the tests.
- **Interpolation.** Remote players are drawn 100 ms behind the newest snapshot, interpolated
  between the two snapshots that bracket that time, with a shortest-arc yaw blend.
- **Prediction and correction.** The client simulates its own player locally with the same
  controller and eases 18% of the position error away per frame; anything over 2 m snaps.
- **Sessions.** Hello/welcome handshake with a protocol version byte, rejection when the session
  is full or the protocol differs, a 5 s timeout on both sides, a clean bye on leaving, a host
  that keeps running when a client disappears, and a late joiner that gets a welcome plus an
  immediate snapshot.

## Proof: two separate processes on loopback

`--nettest --host` and `--nettest --connect 127.0.0.1` run the same net code with a scripted
input, so both sides can be compared frame for frame. Observed in the run shipped in the
screenshots:

| | host | client |
|---|---|---|
| join | `AHMED joined as id 1 (session now 1 humans)` | `joined as id 1` |
| snapshots | 482 sent | 349 received at 18.8/s, 1394 B/s |
| tag by the host | `tag 0 -> 1 at 1.62 m, sent to 1 clients` | `host tagged 0 -> 1 at 1.62 m`, own state TAGGED |
| tag back | `tag 1 -> 0 at 1.38 m` | seen, own state back to NOT_TAGGED |
| round start | `phase -> countdown`, then `phase -> playing` | countdown and clock on the HUD from the first snapshot |
| round result | `round result sent to 1 peers`, results screen | same results screen, both placement lines |
| disconnect | `AHMED disconnected`, `client left, 1 players remain, match keeps running` | left on purpose, session closed |
| prediction error | - | average 0.161 m, max 4.243 m |

The same pair was then run with the Windows build under wine: host `WINE joined as id 1`, client
207 snapshots at 22.8/s and 1665 B/s, then `host left: host closing` handled on the client.
Screenshots `wine-host-*` and `wine-client-*` are from that run.

Late join was tested separately: a client started 4 s into a running round joined mid-play
(`MIDROUND joined as id 1`), was tagged by the host at 1.64 m (`my state is now TAGGED`),
received the round result and left cleanly. A second client joining a full session is refused
with a REJECT, which is a self-test check.

The screenshots in `screenshots/` are from both processes: `host-*` and `client-*`, including
the tag moment on each side, the results screen on each side, and the host after the client left.

## Checks

**97 passed, 0 failed**: the 88 from phases 2 to 4 plus nine network checks - snapshot
round-trip byte for byte, a truncated packet refused, a real loopback session where a client
joins and receives snapshots, the host seeing exactly one human, remote interpolation returning
a sample, a full session refusing a second client, and the host noticing a client leaving.

## What is NOT verified, plainly

- **Loopback only.** No test crossed a real network. There is no matchmaking, relay or lobby
  service, and I did not build one.
- **The RTT numbers are not representative.** They read 165 to 450 ms on loopback because the
  software renderer runs the frame loop slowly and ENet's RTT is sampled from that loop. On real
  hardware this number should be far lower; I cannot measure it here.
- **Prediction error of 0.161 m average and 4.243 m maximum.** The maximum happens at a spawn or
  a round transition, where the host moves everyone at once; the snap rule covers it, but a
  smoother reconciliation (rewinding and replaying input) is not implemented.
- **Remote players are interpolated, never re-simulated.** No lag compensation: a tag is judged
  on the host's positions, so a client with high latency is judged on where the host thinks it is.
- **Bots in a networked session run on the host only.** They are replicated like any other
  player, which is fine, but nothing stops a host from filling the session with them.
- **Still not on real Windows or the GT 210.** The Windows exe (ENet on ws2_32 and winmm) was
  exercised under wine: a Windows host and a Windows client, two processes, joined on loopback,
  207 snapshots at 22.8/s, 1665 B/s, and the client handled the host closing. That is wine, not
  Windows, and not the GT 210, so the Windows path is exercised but not on real hardware.
- **Scripted input.** Both sides were driven by the test script, not by two people with keyboards.


# Phase 6 - main menu and the 3D social lobby

## What was built

- **Main menu in front of the lobby.** Play, Quick Match, Browse Rooms, Private Room, Join by
  Code, Customize, Settings, Credits, Exit Game. The menu is drawn over the lobby itself, which
  orbits slowly behind it, so it is never a flat wall of text. Every entry does something real
  except Customize, which is greyed and labelled "cosmetics are a later phase", and the four
  future maps, which are named in the map field and marked not in this build.
- **A 3D lobby you walk around.** A 52x52 courtyard: raised central stage with two ramps, four
  spawn pads, a ring of eight climbable pillars, planters to hop between, a portal frame marking
  where a match starts, and a low outer wall with gaps. Plain boxes merged into one static mesh,
  built for the same hardware floor as the rest of the game.
- **Players in the hub are the replicated path from phase 5.** The host applies each client's
  input to that client's body in the lobby and broadcasts lobby snapshots at 25 Hz; clients
  predict their own body and interpolate everyone else 100 ms behind. The tag rules do not run
  in the hub, but the movement, animation and replication are the same code.
- **Room management.** Create (Play, Private Room), join by IP (`--connect`), join by room code
  (menu screen or `--code`), browse (LAN scan), quick match (scan then join, or host and say so),
  leave (ESC), player list with host indicator and ready state, ready toggle, max players
  configurable in Settings (10 by default, never hardcoded), and the host starting the match
  with the mode and map chosen in the room.
- **Room codes without a service.** A code packs the host's IPv4 and port into 12 base32
  characters with two check characters, so a mistyped code is refused instead of dialling the
  wrong machine. Two self-test checks cover the round trip and the rejection.
- **Browse and quick match on what a LAN actually has.** A beacon on UDP 7778 that hosts answer,
  and a browser that probes the loopback and the broadcast address.

## Proof: two real processes

Run on the final build. The host printed its room code, and the client joined with nothing but
that code:

- host: `hosting 'MY ROOM' on UDP 7845, code FXHCAAAA9DNH`
- client: `'FXHCAAAA9DNH' decodes to 127.0.0.1:7845`, then `joined the room (2/10)`
- both sides: `both sides in the hub: 2 players in the room, 2 bodies in the scene`
- host: `start sent: mode 1 map 0`, `match starting: mode INFECTION, 2 players`
- both sides: the match, then `back in the room after the match`

Screenshots from both processes are in `screenshots/`: `host-02-lobby-together` and
`client-02-lobby-together` (both players standing in the hub, seen from each side),
`host-03-match-start` / `client-03-match-start`, `host-04-match-result` /
`client-04-match-result`, plus the menu, settings, credits and lobby screens from `--uishot`.

Discovery, run against a live host: the scan found the same room twice, once on the loopback and
once on the LAN address, with its player count, mode and code -
`ROOM 'MY ROOM' at 172.20.23.117:7841  1/10  mode CLASSIC TAG  code BXHCAAAA9DVQ`.

## Checks

**99 passed, 0 failed**: the 97 from before plus a room-code round trip and a mistyped-code
rejection.

## What is NOT verified, plainly

- **LAN only, and only two machines in practice.** Discovery was proven on one machine (loopback
  and the host's own LAN address). Nothing crossed between two physical machines.
- **No service exists for browse or matchmaking**, by design: the browser is a beacon on the LAN
  and the UI says "LAN only" where that matters.
- **The host's code now encodes its LAN address** (fixed in v0.6.1). It is read from a UDP
  socket that is connected to a public address so the local end is known, with 127.0.0.1 only as
  a fallback when there is no LAN route. The room panel prints the address the code dials beside
  it. Proven: the host printed `LXHLZMSCNFC7 dials 172.20.23.117:7850 (LAN address)` and a second
  process decoded that code to the same LAN address and joined.
- **The code-entry screen was not driven by a human or by scripted keystrokes.** The join path it
  calls (decode, then connect) is the one proven above with `--code`, and the text field itself
  only appends typed characters.
- **Map routes are proven for one scripted player, not for humans.** The reachability test is a
  deterministic driver of the real controller; it does not prove a person finds the route fun or
  even obvious. It proves the route is physically walkable with the shipped movement values.
- **Route difficulty is not tuned.** Some routes took a long scripted run with many jumps.
- **Max players is configurable and defaults to 10, but only two real clients were ever in a
  room.** Ten-peer behaviour is untested.
- **Wine, Xvfb and llvmpipe**, not real Windows and not the GT 210. Scripted input on both sides.


## Phase 7 - the four maps, and how they were checked

The four maps named in the design document are in the build: **Forest Playground**, **Abandoned
Industrial**, **Urban Rooftops** and **Cavern Network**. Each has multiple connected routes,
vertical movement, escape routes, chase routes, climbable areas, jump gaps, safe collision and
its own spawn point.

The important part is the check. A map that looks right in a screenshot but cannot be climbed is
a fail, so `src/game/reachtest.cpp` drives the **real movement controller** along every intended
route: it steers at the next waypoint, sprints when it is far, jumps gaps, holds jump for full
height, wall-climbs a climbable face when the waypoint is above it, and gives up at a per-route
time limit. There is no teleporting and no height assist. Arrival is 0.60 m horizontally and
0.70 m vertically, and the tolerance was not widened to make anything pass.

Geometry and routes are generated by the same code (`src/game/maps.cpp`): a route's waypoints are
laid down as the stairs, ramps and ledges that make it possible are built, so the table cannot
drift away from the map. This is also why the first run failed: 6 of 24 routes passed when the
waypoints were written by hand from intent rather than from the geometry.

### Route table (v0.7.0, every route walked with the real controller)

| map | route | result | time | distance short | jumps |
|---|---|---|---|---|---|
| FOREST PLAYGROUND | spawn -> clearing | PASS | 3.33 | 0.00 | 4 |
| FOREST PLAYGROUND | clearing -> stairs -> tree platform A | PASS | 5.10 | 0.00 | 10 |
| FOREST PLAYGROUND | bridge A -> B | PASS | 4.43 | 0.00 | 4 |
| FOREST PLAYGROUND | gap jump B -> C | PASS | 1.22 | 0.00 | 2 |
| FOREST PLAYGROUND | trunk climb to the top branch | PASS | 3.21 | 0.00 | 2 |
| FOREST PLAYGROUND | clearing -> cave doorway | PASS | 6.52 | 0.00 | 6 |
| FOREST PLAYGROUND | clearing -> rock stack top | PASS | 5.88 | 0.00 | 8 |
| FOREST PLAYGROUND | low platform -> clearing escape | PASS | 2.93 | 0.00 | 2 |
| ABANDONED INDUSTRIAL | spawn -> factory doorway | PASS | 7.02 | 0.00 | 6 |
| ABANDONED INDUSTRIAL | spawn -> stairs -> catwalk | PASS | 3.86 | 0.00 | 7 |
| ABANDONED INDUSTRIAL | catwalk -> east platform (gap) | PASS | 2.78 | 0.00 | 4 |
| ABANDONED INDUSTRIAL | spawn -> shaft interior -> shaft roof | PASS | 15.62 | 0.00 | 22 |
| ABANDONED INDUSTRIAL | spawn -> ventilation tunnel | PASS | 6.69 | 0.00 | 4 |
| ABANDONED INDUSTRIAL | spawn -> pipes | PASS | 7.62 | 0.00 | 9 |
| URBAN ROOFTOPS | roof A -> gap -> roof B | PASS | 2.79 | 0.00 | 3 |
| URBAN ROOFTOPS | roof B -> stairs -> roof C | PASS | 2.69 | 0.00 | 4 |
| URBAN ROOFTOPS | roof C -> fire escape -> alley | PASS | 2.69 | 0.00 | 2 |
| URBAN ROOFTOPS | alley -> roof D | PASS | 6.74 | 0.00 | 12 |
| URBAN ROOFTOPS | pipe run C -> A | PASS | 3.34 | 0.00 | 3 |
| URBAN ROOFTOPS | street -> stairs -> roof A | PASS | 6.42 | 0.00 | 11 |
| CAVERN NETWORK | spawn -> stepping stones -> north passage | PASS | 6.26 | 0.00 | 40 |
| CAVERN NETWORK | spawn -> stairs -> first formation top | PASS | 7.94 | 0.00 | 11 |
| CAVERN NETWORK | first formation -> second formation top | PASS | 10.58 | 0.00 | 15 |
| CAVERN NETWORK | spawn -> stairs -> hanging platform | PASS | 7.72 | 0.00 | 13 |
| CAVERN NETWORK | spawn -> glow pool | PASS | 7.46 | 0.00 | 6 |
| CAVERN NETWORK | spawn -> crawl tunnel | PASS | 5.63 | 0.00 | 20 |

Run it yourself: `tag-linux --reach` (or `TAG-GAME.exe --reach`) prints the same table and exits
with the number of failed routes.

### What is still true about the maps

- Every route above was walked on the Linux build under Wine-less native X11/Xvfb with llvmpipe.
  The Windows exe is built from the same sources but was not walked here.
- The reachability driver is not a pathfinder. It walks the route it is given; it does not prove
  a player can find the way, only that the way exists.
- Four maps, no map-specific art, no textures: merged static boxes, one shader, built to stay
  cheap for a GT 210. Frame time on that card was not measured (see phase 9).


## Phase 8 - in progress (v0.7.1)

### Done and verified

- **CUSTOMIZE is no longer a placeholder.** The main menu entry was disabled with "cosmetics are
  a later phase"; it now opens a panel with eight shirt colours, the current one marked `<- ON`,
  and picking one saves it to `tag-profile.txt` next to the exe.
- **It is visible to other players.** The colour goes into your own body in a match and into your
  entry in the room. Verified with two processes: host started with `--shirt 5` (ORANGE), the
  joining client logged `[room] player id 0 shirt 5` for the host's entry.
- **It survives a restart.** Verified: `--shirt 5` wrote `shirt=5`, and the next run logged
  `[profile] shirt=5 (ORANGE) from tag-profile.txt`.
- **Settings save and reload.** The movement and camera settings already write `movement.cfg` on
  every change and load it at startup, and F5 reloads it in place. That is the same path the
  settings panel uses.

### Not done yet in phase 8

- **Audio: none at all.** There is no sound in this build. Ahmed's standing preference is real
  recorded sounds over synthesised ones, so rather than ship a generated audio bed this stays
  **not implemented** until real recordings are in.
- **Progression and stats**: not implemented.
- **Animation**: player bodies already animate legs and arms from the distance covered and the
  movement state; nothing beyond that has been added in this phase.
- **Menu mouse input is now driven by synthetic cursor events (v0.7.3).** `--menutest` pushes a
  cursor move and a left click into the platform's own event queue (`SDL_WarpMouseInWindow` plus
  `SDL_PushEvent` of motion, button down and button up) and then runs the same selection and
  activation code the game runs. Result: hover checked on all ten main-menu rows and the
  highlight followed the cursor every time, and four clicks passed (Settings opens, Back returns
  to the main menu, Customize opens, Back returns). `screenshots/menu-hover.png` is the highlight
  sitting on QUICK MATCH with the cursor at that row.
- **--menutest is honest about where it can run (v0.7.4).** The mouse injection hook exists on the
  SDL build only; the Win32 build cannot push synthetic cursor events, so on Windows `--menutest`
  now prints that it cannot run there and exits 7 instead of reporting failures that are really a
  missing test hook. It reported 12 failures under Wine before this fix.
- **Sliders are real as of v0.7.5.** Mouse sensitivity and camera distance draw a track and a
  handle; holding the left button over the row makes the handle follow the cursor, releasing
  writes `movement.cfg`, and an APPLY row commits on demand. `--menutest` performs the whole drag
  through the platform event queue (button down on the handle, motion across the track, button
  up) and asserts the value: 0.0022 -> 0.0049 for a 40 px drag on a 140 px track over
  0.0005..0.0100, which is exactly what the drag implies. It then clicks APPLY and reads the
  value back out of `movement.cfg`. Both PASS.
- **The other settings rows are still click-to-step** (invert axes, camera side, max players).
  They are switches and a count, not continuous values, so they are buttons; if he wants those as
  sliders too they should be, and that is not done.


## Phase 8 - audio (v0.8.0)

### What is in

- **Real recordings only, no synthesised sound anywhere.** Eleven CC0 files were sourced from
  OpenGameArt, each licence block read on its page before download, and every one is credited with
  author, source URL and licence in `assets/audio/LICENSES.md`.
- **A software mixer** (`src/audio/`) with 16 voices, per-voice gain, looping beds and a bank of
  12 footstep one-shots cut out of a single footsteps recording. Two platform backends own the
  device and pull samples from it: SDL on Linux, `waveOut` on Windows (winmm, no COM).
- **Call sites that fire:** menu clicks, a footstep every 1.7 m of ground actually covered, one
  ambience bed per map, and the menu loop.
- **`--audiotest`** opens the device, plays every sound once, prints a line per sound with the
  number of frames mixed and the peak sample, mixes each bed past its end to prove the loop wraps,
  and then walks the local player in a real match to prove the footstep call site fires. It exits
  non-zero on any failure.

### What the numbers actually say

SDL build, dummy audio driver (there is no sound card on this machine):
`clips loaded 10, missing 0, silent 0, failures 0`; click 75,776 frames peak 11,528; confirm
37,888 peak 7,434; back 75,776 peak 7,913; complete 151,552 peak 24,670; footstep 16,384 peak
28,554; all four map beds and the menu loop `AUDIO PRESENT AND LOOPING` (peak after the loop point
non-zero for each); then `walked 29.04 m in a match, 16 footstep sound(s) fired`.

Windows exe under Wine: `waveOutOpen -> 2 (FAILED), waveOutGetNumDevs = 0`. Wine has no waveOut
device here, so nothing is audible, but the same mixer ran on the Windows build and produced the
same numbers, including `walked 29.04 m ... 16 footstep sound(s) fired`.

### What is NOT true about audio

- **Nothing has been heard.** No sound has been listened to on any platform. This machine has no
  audio device: ALSA fails to open, and Wine exposes no waveOut device. What is proven is that the
  mixer produces non-silent, correctly-looped sample data and that the call sites fire.
- **Windows audible output is unverified.** The waveOut path is compiled and its open failure is
  logged with a real return code, but it has never produced sound anywhere.
- **The eight gameplay sounds are in as of v0.8.1**, cut from the CC0 "25 sounds from Avalanche
  minigame" pack: jump, land, tag, tagged, frozen, countdown, round start, round end. All 18 clips
  load and mix non-silent, on both builds. `sfx-frozen` is that pack's "spell0" recording used as
  the freeze sound, and it is named that way rather than passed off as a bespoke freeze sound.
- **amb-industrial now has a 20 ms crossfade at the loop seam**: 0.029 of peak before, 0.0234
  after. Better, still not seamless, and it is the one bed that may still tick.
- **Loop seams are measured, not fixed by ear.** Two files had trailing silence and were trimmed
  (`amb-rooftops-trimmed.wav` 115.30 s, `menu-loop-trimmed.wav` 118.28 s); `amb-industrial` still
  has a 0.029-of-peak seam step and would benefit from a short crossfade before it is used as a bed.
- The release zip carries the WAVs uncompressed, so it is about 63 MB. That is size for quality,
  which matches how he has asked for builds before, but it is big and it is worth knowing.


## Phase 9 - what was measured, on what machine

`TAG-GAME.exe --bench 240` runs 240 frames of a real match (7 players, 6 bots, 2 physics steps per
frame at 120 Hz) and prints frame time, draw calls, physics cost, memory and network bytes. These
are the numbers from this machine:

```
machine: OpenGL 4.5 (Core Profile) Mesa 23.2.1 | llvmpipe (LLVM 15.0.7, 256 bits)
frame time: avg 10.65 ms (93.9 fps), p50 10.00 ms, p95 13.00 ms, max 28.00 ms
physics:    0.083 ms per frame (0.042 ms per 120 Hz step, 7 players + 6 bots)
render:     10.563 ms per frame, 8.0 draw calls per frame
memory:     153,896 KB resident
network:    0 bytes in an offline match
```

Network, from a two-process session (`--host --nettest` against a second process):
client received 95 snapshots at 20.0/s, 2,700 B/s, 135 bytes per snapshot, RTT 312 ms, prediction
correction average 0.266 m with a 6.485 m worst case, 0 packets lost. Host sent 194 snapshots in 8 s.

**These numbers are this box and not his GT 210.** The renderer here is llvmpipe, a software
rasteriser on a modern CPU, so 93.9 fps says nothing about a GT 210 except that the frame is
8 draw calls and the physics step is 0.042 ms. No frame rate on his hardware has been measured,
claimed or guessed.

He can measure his own machine two ways: the debug overlay (F1) shows a live frame rate, and
`TAG-GAME.exe --bench 240` prints the same block of numbers for his machine.

## Phase 10 - the honest status table

His four statuses, applied to what is actually in the build:

| area | status | what that means |
|---|---|---|
| Platform layer and renderer (OpenGL 3.3, merged static geometry, one shader) | complete and tested | 8 draw calls a frame, 109 selftest checks; tested on llvmpipe only, never on a GT 210 |
| Movement (acceleration, friction, jump, wall climb, ledge grab, vault, slide, camera) | complete and tested | 100 ms to 95% speed, 167 ms to stop, 0.23 m stop distance, all tunable in movement.cfg with F5 |
| Tag gameplay (states, tag detection, cooldowns, four modes, rounds, results) | complete and tested | server-authoritative single authority in `TagManager::validate/commit`, bots and humans in the same rules |
| Bots | complete and tested | 15 Hz decisions, up to 7; bots get a 1.12x speed boost while tagger, which is an AI aid and is stated here rather than hidden |
| Four maps | complete and tested | 26 of 26 routes walked with the real controller on both builds, `--reach` ships |
| Menus, lobby, mouse UI, sliders, settings persistence | complete and tested | hover and click proven with synthetic cursor events through the platform queue; a slider drag proven to move the value by exactly what the drag implies and to write movement.cfg |
| Cosmetics | complete and tested | eight shirt colours, saved to tag-profile.txt, proven visible to a second process in the room |
| LAN multiplayer, room codes, discovery | implemented but not fully tested | two processes on one machine, never two physical machines; two clients maximum ever in a room; ten-peer untested |
| Audio | implemented but not fully tested | 18 real CC0 recordings, mixer, SDL and waveOut backends, call sites fire; nothing has been heard on any platform because this machine has no audio device |
| Stats and progression | partially implemented | three lifetime counters (matches, clean rounds, tags) saved in the profile; no XP, levels, unlocks or challenges |
| Animation | partially implemented | procedural walk and arm swing driven by real movement; no skeletal or imported animation |
| Performance tooling | implemented but not fully tested | `--bench`, draw-call counter and the F1 overlay exist; the numbers are this machine's, not his |
| Internet play, matchmaking, relay | not implemented | LAN only, on purpose, and the UI says LAN only where it matters |
| Windows packaging | complete and tested | exe built with LLVM-MinGW, selftest/`--reach`/`--audiotest`/`--menutest` all run under Wine; never run on real Windows |

### How to check any of this yourself

```
TAG-GAME.exe --selftest     # 109 checks, exit code is the number that failed
TAG-GAME.exe --reach        # 26 routes, exit code is the number that failed
TAG-GAME.exe --audiotest    # per-sound frames mixed and peak; tells us if his audio device works
TAG-GAME.exe --bench 240    # frame time, draw calls, physics cost, memory on his machine
```


## v1.0.1 - the Windows window and mouse fixes

He ran v1.0.0 on real Windows and reported two things: the window could not be moved and would not
go fullscreen, and some buttons did not work with the cursor lock broken. Both were real, and both
came from the Win32 layer never being exercised - `--menutest` could only run on the SDL build,
so the mouse-driven menu had been proven on Linux and shipped untested on the only platform he
uses. Wine could not have shown either bug.

### What was actually wrong

1. **The window grabbed the mouse and hid the cursor at startup**, before any game state existed:
   `SetCapture(hwnd)` plus `ShowCursor(FALSE)` in `init()`. With the OS capture held from the first
   frame, the window cannot be dragged by its title bar and the menus have no usable pointer. That
   is "I can't move the window" and "the cursor lock is broken" in one line of code.
2. **Mouse positions were being overwritten.** `WM_MOUSEMOVE` was read only while captured, and
   every frame the position was re-read with `GetCursorPos` + `ScreenToClient`. Under DPI scaling
   or after a resize those do not agree with the client pixels the UI is laid out in, so hit-tests
   landed on the wrong row or nowhere - "some of the buttons are not working". The Win32 build was
   also not DPI aware at all.
3. **Focus loss left the mouse captured.** `WM_KILLFOCUS` cleared the keys but never released the
   capture or the hidden cursor, so an alt-tab left the game with no pointer.
4. **No fullscreen at all**: `init()` ignored its `fullscreen` argument and nothing ever changed
   the window style.

### What changed

- The window is created as a normal window (`WS_OVERLAPPEDWINDOW`: caption, resizable, minimise
  box, system menu - logged at startup) and starts with a visible cursor and no capture.
- Capture follows game state: captured only on the match screen and only while the window has
  focus, released everywhere else, and released on `WM_KILLFOCUS` and `WM_ACTIVATE(WA_INACTIVE)`
  with the cursor restored.
- Mouse position comes from `WM_MOUSEMOVE` in client pixels, the same space the UI draws in, with
  `GetCursorPos` only as a seed before the first mouse message. The process is DPI aware.
- Fullscreen: a FULLSCREEN row in Settings, Alt+Enter anywhere, and Esc leaves fullscreen before it
  does anything else, so it can always be undone without knowing a shortcut. The choice is saved in
  `tag-profile.txt` and restored at startup. The SDL build got the same switch.

### How it was proven here

- `--menutest` now runs on the **Windows** build too, because the Win32 platform can post the same
  mouse messages a real mouse produces. On the exe under Wine: 0 failures - hover on all ten rows,
  four clicks through Settings, Back, Customize, Back, a slider drag of 40 px moving the value
  0.0022 -> 0.0049, and APPLY writing it to `movement.cfg`. `screenshots/menu-hover-windows.png` is
  that run.
- `--uiprobe X Y` maps a physical position through the platform to a logical position and the row
  it hits. Five known positions give identical results on the SDL and Win32 builds:
  `300,200 -> row 3 PRIVATE ROOM`, `110,109 -> row 0 PLAY`, `110,415 -> row 9 EXIT GAME`,
  `600,300 -> no row`, `10,700 -> no row`.
- `--uiprobe` also switches fullscreen on and off and prints the client size either way
  (Win32: 1280x720 -> 1280x720 -> 1272x686 windowed).

### What is still not proven

- **Still not run on real Windows.** All of the above is Wine. Wine reproduces message handling and
  style bits faithfully enough to have caught these bugs, but the DPI behaviour on his display
  scale, dragging the window with a real mouse, and real fullscreen switching are his to confirm.
- If the mapping is still wrong on his machine, `TAG-GAME.exe --uiprobe 300 200` prints the
  position it received, the logical position it computed and the row it hit, and that one line
  says which part is off.


## v1.0.2 - the bug hunt

He asked for a bug hunt rather than a test run, on the grounds that everything passed while he found
two real bugs in an hour. That was the right call: the suite covered the paths I thought of. This
pass attacks the build instead - `--abuse` runs sixteen hostile scenarios through the real code.

### Found and fixed

| # | what it was | how to reproduce | fixed | how the fix was verified |
|---|---|---|---|---|
| 1 | **Fall out of the world and you fall forever.** Sprint off any map edge and keep falling: y = -455 after 10 s, no way back without restarting. | `--abuse`, or sprint off the edge of any map | yes: a kill plane at y = -25 puts the player back at their last spawn with velocity cleared | the fall and edge scenarios pass on both builds |
| 2 | **Spawn inside geometry leaves a stuck player.** 9 of 85 sampled spawn points stayed inside a collider and 26 fell out of the world. | place a body at the centre of a map collider | yes: `findFreeSpot()` lifts and then rings outward to a free spot; the local player, every bot and every late joiner spawn through it | 85 spawn points, 0 overlapping, 0 fell out |
| 3 | **A hand-edited or corrupt `movement.cfg` makes an unplayable body.** `gravity=nan`, `collisionRadius=0`, `standHeight=-1`, `jumpImpulse=-40`, `maximumGroundSpeed=9999` all loaded as written, and the position went NaN within 5 s. | write those values into `movement.cfg` and launch | yes: `MovementSettings::validate()` clamps every tunable into a range the game can run, with a minimum jump so the body can still jump | hostile config scenario passes; the file still loads and plays |
| 4 | **`setViewport(0,0)` crashed the renderer** - a real case, because a minimised window reports 0x0. | minimise the window, or call it before GL is loaded | yes: `glViewport` is guarded and the UI scale falls back to 1280x720 | six sizes including 0x0 and 1x1 keep `hudScale` finite |

### Found, investigated, not a bug

- **Freeze tag did not thaw.** My first scenario put the frozen player next to the tagger. The rule
  is that a team mate thaws you, not the tagger; the test was wrong. Corrected, the rescue works:
  0.7 s inside the radius and the player is back in.

### Known, not fixed, and not hidden

- **Network abuse is untested.** Oversized or garbage packets, a client that stops responding
  without closing its socket, and injected packet loss or delay have not been tried. ENet has its
  own limits but our handlers have not been fuzzed.
- **Two clients with the same name** is untested; the name is display-only.
- **Host closing mid-round while a client is mid-tag** is untested beyond the existing two-process
  test, which closes cleanly.
- **Alt-tab and minimise during a match and during fullscreen** are handled in code
  (`WM_KILLFOCUS`, `WM_ACTIVATE`, 0x0 sizes) but untested on real Windows.
- **A corrupt `tag-profile.txt` and a read-only folder** are tolerated by the code - bad lines are
  ignored, failed saves return false - but neither has been exercised by a test.
- **Long sessions are tested to 50 s**, not hours: no growth in the player list and no NaN over
  3000 frames with rounds restarting. Memory and sound-voice growth over an hour is unmeasured.
- **Two players tagged in the same frame in last-standing** is still untested: a 30 s run eliminated
  nobody because the bots are slow, so the case never happened.

### Left alone on purpose

- **Players pass through each other.** There is no player-player collision, so a bot cannot push
  you into a wall. That is a design choice for a fast tag game, not a defect, and it is why "bot
  pushes you into a wall" is not in the list above.
- **Bots get a 1.12x speed boost while tagger.** An AI aid, stated in the status table, unchanged.
