#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "../game/lobby.h"
#include "protocol.h"

struct _ENetHost;
struct _ENetPeer;
typedef struct _ENetHost ENetHost;
typedef struct _ENetPeer ENetPeer;

namespace tag {
namespace net {

// There is no matchmaking service, so "browse rooms" and "quick match" run on what a LAN
// actually provides: a host that answers a query on a well-known port, and a browser that
// broadcasts for it. Everything here is limited to the local network on purpose.
constexpr int kDiscoveryPort = 7778;

struct RoomBeacon {
  std::string name;
  std::string code;
  std::string address;      // dotted IPv4 of the host
  int port = kDefaultPort;
  int players = 0;
  int maxPlayers = 10;
  int mode = 0;
  int map = 0;
  float lastSeen = 0.0f;
};

// room code: IPv4 + port packed into 10 characters of base32, so a code is a real address
std::string encodeRoomCode(uint32_t ipHostOrder, uint16_t port);
bool decodeRoomCode(const std::string& code, std::string& address, int& port);
uint32_t ipFromString(const std::string& address);
void ipToString(uint32_t ipHostOrder, char* out, size_t outLen);
// The address this machine would use on the LAN: a UDP socket is connected to a public address
// (nothing is sent) and the local end of it is read back. 0 when there is no LAN address.
uint32_t detectLanAddress();

class Discovery {
public:
  // ---- host side: answer queries on kDiscoveryPort ----
  bool startBeacon(int roomPort, const std::string& roomName, const std::string& code, bool privateRoom);
  void updateBeacon(const Lobby& lobby);
  void pollBeacon(float now);
  void stopBeacon();

  // ---- browser side: ask the LAN who is out there ----
  bool startBrowser();
  void pollBrowser(float now);
  void stopBrowser();
  void beginScan(float now);        // opens a fresh scan window
  bool scanning() const { return scanning_; }
  const std::vector<RoomBeacon>& rooms() const { return rooms_; }
  int scannedCount() const { return scanned_; }
  float scanAge(float now) const { return now - scanStart_; }

private:
  ENetHost* beaconHost_ = nullptr;
  int beaconRoomPort_ = 0;
  std::string beaconName_, beaconCode_;
  bool beaconPrivate_ = false;
  Lobby beaconLobby_;
  bool beaconHasLobby_ = false;

  ENetHost* browserHost_ = nullptr;
  std::vector<ENetPeer*> probes_;
  std::vector<RoomBeacon> rooms_;
  bool scanning_ = false;
  float scanStart_ = 0.0f;
  int scanned_ = 0;
};

} // namespace net
} // namespace tag
