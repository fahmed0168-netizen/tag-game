# TAG GAME

A multiplayer parkour tag game written in **pure C++17 + OpenGL 3.3, with no engine**.
Windows 64-bit. Built for low-end hardware (NVIDIA GT 210, Core 2 Duo, 8 GB RAM).

This repository contains **phases 1 to 10** of the design: a hand-made platform
layer and renderer, a complete movement system, the tag gameplay layer (player states,
server-authoritative tag detection, cooldowns, four game modes, a round manager with a results
screen, an in-round HUD, and bots), LAN multiplayer with a room-code join, the menu and 3D
lobby, and the **four maps** from the design document: Forest Playground, Abandoned Industrial,
Urban Rooftops and Cavern Network.

Every map is checked by a reachability test that drives the real movement controller along each
intended route - no teleports, no height cheats - and the result is in `REPORT.md`:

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

**Audio** is in as of v0.8.0, from real CC0 recordings only - no generated sound anywhere. Menu
clicks, footsteps, one ambience bed per map and a menu loop. `assets/audio/LICENSES.md` credits
every file with author, source URL and licence. Run `TAG-GAME.exe --audiotest` to open the audio
device, play every sound once and print a line per sound.

**Customize** is real as of v0.7.1: eight shirt colours, saved in `tag-profile.txt` next to the
exe, worn on your own body and sent to the room so other players see it. Progression, stats,
audio and the rest of the UI pass are still open in phase 8; profiling is phase 9; packaging and
the honest status table are phase 10.

## Download

Grab `TAG-GAME-v0.7.1-win64.zip` from the [latest release](../../releases/latest),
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
| V | switch first / third person camera |
| 1 2 3 4 | pick mode: classic tag, infection, freeze tag, last standing |
| P | pick a map (in the lobby: the host changes it for the room) |
| Alt+Enter | windowed / fullscreen (also a FULLSCREEN row in Settings, saved for next run) |

In SETTINGS, mouse sensitivity and camera distance are sliders: drag the handle with the mouse,
the value follows, and APPLY (or releasing the handle) writes `movement.cfg`.
| B | add a bot (up to 7) |
| N | remove a bot |
| R | restart the round |
| F1 | debug drawing (collision capsule, wall normals). The players are visible either way |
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

## Main menu and the 3D lobby

The game opens on a menu in front of the lobby itself, and Play puts you inside a walkable social
hub: a courtyard with a raised stage, four spawn pads, climbable pillars, planters and a portal
frame. You can run, jump and slide around it while you wait, and every other player in the room
is there with you, animated from the same replicated movement the match uses.

- **Play** hosts a LAN room and walks you into the hub.
- **Quick Match** scans the LAN and joins the first room that answers; if nothing answers it
  hosts one and tells you so.
- **Browse Rooms** lists what the scan actually found, with each room's address, player count and
  room code. Click a room to join.
- **Private Room** hosts without advertising on the LAN.
- **Join by Code** takes the 12 character code and dials the address it carries.
- **Customize** is listed and labelled as not in this build: there are no cosmetics until that
  phase, and a dead button is worse than an honest one.
- **Settings** edits the real values: camera, invert X and Y, mouse sensitivity, max players.
- **Credits**, and **Exit Game**.

In the room: `M` mode, `P` map, `R` ready, `F` start (host only), `ESC` leave. The room panel
shows the name, the code, the mode, the map and the player count; the player list shows who is
host and who is ready.

**LAN only.** There is no matchmaking, relay or lobby service, and the browser is a UDP beacon
on port 7778 that hosts answer. The room code the host shows encodes its LAN address and port,
and the panel prints the address the code dials next to it, so a mismatch is visible instead of
silent. Four maps from the design document are listed in the map field
and marked as not in this build until the maps phase; one map is playable.

## Multiplayer

Two players on the same network, one hosting and one joining. Host-authoritative: the host runs
the match, validates every tag, and broadcasts the result; a client sends its input and is told
what happened. The tag rules are the same single authority the offline game uses.

    TAG-GAME.exe --host --port 7777 --bots 2      # on one machine
    TAG-GAME.exe --connect 192.168.1.20           # on the other (default port 7777)

Up to 10 players in a session. ENet over UDP, port 7777. Remote players are interpolated
100 ms behind the newest snapshot; your own player is predicted locally and eased back toward
the host's position. The HUD shows the session state, your id, RTT, snapshot rate and the
current prediction error.

There is **no matchmaking, no relay and no lobby**: LAN by IP is the baseline, and that is all
this build does.

## Tag gameplay

Four modes, each with its own rules:

- **Classic tag** - one tagger, tag a runner and they become the tagger. Most tags wins on time out.
- **Infection** - the tagger infects runners; infected runners help hunt the rest. Tagger wins when everyone is infected.
- **Freeze tag** - tagged runners freeze in place. Tagger wins when everyone is frozen; a round timer caps it.
- **Last standing** - tagged runners are eliminated. Tagger wins when nobody is left.

Every round runs a 3 second countdown, then play, then a results screen with the winner,
round duration, your placement, the tags you made and how many times you were tagged.
Tagging is decided in one place (`TagManager::validate` / `commit`), so a network layer
can sit behind the same authority later.

A match starts with **four bots** and you can go up to seven with B (N removes one). They use
the same movement controller as you: they chase when they are the tagger, run and weave when
they are not, and they can tag and be tagged. They decide 15 times a second and stay around the
middle of the arena so you can always find them.

## Seeing other players

- Every player is drawn with the same procedural character, in a different shirt colour, so a
  full match of eight is readable.
- The tagger wears hot red.
- A floating pyramid over every other player is coloured by state: red for the tagger, amber for
  tagged, light blue for frozen, grey for eliminated. Their name and state are printed above
  them as well.
- The game starts in third person (V switches) and your own character is never hidden: when a
  wall pulls the camera in, it slides up to your shoulder and tilts down instead of dropping the
  body.
