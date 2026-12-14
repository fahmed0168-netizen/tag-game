# Multiplayer setup

LAN only, on purpose: there is no matchmaking service and no relay. Two machines on the same
network, or two copies on one machine.

## Host

1. Run `TAG-GAME.exe`.
2. `PLAY` hosts a room and puts you in the 3D lobby, or `PRIVATE ROOM` hosts without advertising.
3. The room panel shows the code, and beside it the address that code dials, for example
   `LXHLZMSCNFC7 dials 192.168.1.24:7777`. If the address shown is `127.0.0.1` the machine has no
   LAN address and nobody else will be able to join - the panel says so instead of hiding it.
4. `P` changes the map, `M` the mode. `F` starts the match when everyone is ready.

## Join

- `BROWSE ROOMS` lists rooms that answered the LAN broadcast on UDP 7778.
- `JOIN BY CODE` takes the code the host is showing. The code carries the host's LAN address and
  port, so nothing else has to be typed.

## Ports

- Game traffic: UDP 7777 by default (`--port N` to change it).
- LAN discovery: UDP 7778.

Both must be allowed through the host's firewall. If browse finds nothing, join by code - the
beacon is best-effort, the direct connection is not.

## What is not proven

- Two real machines have never been tested: everything here ran as two processes on one machine
  (loopback plus the host's own LAN address).
- Only two real clients have ever been in a room. The cap is 10 and ten-peer behaviour is untested.
