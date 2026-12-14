#include "discovery.h"
#include "protocol.h"
#include "../core/log.h"
#include <enet/enet.h>
#include <cstdio>
#include <cstring>

namespace tag {
namespace net {

// base32 alphabet without the letters that get mistyped as digits
static const char* kB32 = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

std::string encodeRoomCode(uint32_t ipHostOrder, uint16_t port){
  uint64_t v = ((uint64_t)(ipHostOrder & 0xFFFFFFFFu) << 16) | (uint64_t)port;
  std::string out;
  for(int i=0;i<10;++i){ out.push_back(kB32[(int)(v & 31u)]); v >>= 5; }
  // two check characters, so a mistyped code fails instead of dialling the wrong machine
  uint32_t sum = 0;
  for(char c : out) sum = sum * 33u + (uint32_t)(unsigned char)c;
  out.push_back(kB32[(int)(sum % 31u)]);
  out.push_back(kB32[(int)((sum / 31u) % 31u)]);
  return out;
}

bool decodeRoomCode(const std::string& codeIn, std::string& address, int& port){
  std::string code;
  for(char c : codeIn){
    if(c == ' ' || c == '-' || c == '\t') continue;
    char u = (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
    code.push_back(u);
  }
  if(code.size() != 12) return false;
  auto val=[&](char c)->int{
    const char* p = std::strchr(kB32, c);
    return p ? (int)(p - kB32) : -1;
  };
  uint64_t v = 0;
  for(int i=9;i>=0;--i){
    int d = val(code[(size_t)i]);
    if(d < 0) return false;
    v = (v << 5) | (uint64_t)d;
  }
  uint32_t sum = 0;
  for(int i=0;i<10;++i) sum = sum * 33u + (uint32_t)(unsigned char)code[(size_t)i];
  int c0 = val(code[10]), c1 = val(code[11]);
  if(c0 < 0 || c1 < 0) return false;
  if((uint32_t)c0 != (sum % 31u) || (uint32_t)c1 != ((sum / 31u) % 31u)) return false;
  uint32_t ip = (uint32_t)(v >> 16);
  port = (int)(v & 0xFFFF);
  char buf[32];
  snprintf(buf, sizeof(buf), "%u.%u.%u.%u", (ip >> 24) & 0xFF, (ip >> 16) & 0xFF, (ip >> 8) & 0xFF, ip & 0xFF);
  address = buf;
  return port > 0;
}

uint32_t ipFromString(const std::string& a){
  unsigned p1=0,p2=0,p3=0,p4=0;
  if(sscanf(a.c_str(), "%u.%u.%u.%u", &p1,&p2,&p3,&p4) != 4) return 0;
  return (p1<<24)|(p2<<16)|(p3<<8)|p4;
}

void ipToString(uint32_t ip, char* out, size_t outLen){
  snprintf(out, outLen, "%u.%u.%u.%u", (ip>>24)&0xFF, (ip>>16)&0xFF, (ip>>8)&0xFF, ip&0xFF);
}

uint32_t detectLanAddress(){
  ENetSocket s = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
  if(s == ENET_SOCKET_NULL) return 0;
  ENetAddress probe;
  uint32_t ip = 0;
  if(enet_address_set_host(&probe, "8.8.8.8") == 0){
    probe.port = 53;
    // a UDP connect sends nothing; it only fixes the route, so the socket knows its own address
    if(enet_socket_connect(s, &probe) == 0){
      ENetAddress local;
      char buf[64] = {0};
      if(enet_socket_get_address(s, &local) == 0 && enet_address_get_host_ip(&local, buf, sizeof(buf)) == 0){
        uint32_t v = ipFromString(buf);
        // a loopback answer means there is no LAN route, which is the fallback case
        if((v >> 24) != 127 && v != 0) ip = v;
      }
    }
  }
  enet_socket_destroy(s);
  return ip;
}

// ------------------------------------------------------------------ beacon
bool Discovery::startBeacon(int roomPort, const std::string& roomName, const std::string& code, bool privateRoom){
  if(beaconHost_) return true;
  ENetAddress addr;
  addr.host = ENET_HOST_ANY;
  addr.port = kDiscoveryPort;
  beaconHost_ = enet_host_create(&addr, 16, 2, 0, 0);
  if(!beaconHost_){
    logLine("[discovery] could not listen for room queries on UDP %d", kDiscoveryPort);
    return false;
  }
  beaconRoomPort_ = roomPort;
  beaconName_ = roomName;
  beaconCode_ = code;
  beaconPrivate_ = privateRoom;
  logLine("[discovery] beacon up on UDP %d for room '%s' port %d%s", kDiscoveryPort, roomName.c_str(), roomPort,
          privateRoom ? " (private: not advertised)" : "");
  return true;
}

void Discovery::updateBeacon(const Lobby& lobby){
  beaconLobby_ = lobby;
  beaconHasLobby_ = true;
}

void Discovery::stopBeacon(){
  if(!beaconHost_) return;
  enet_host_destroy(beaconHost_);
  beaconHost_ = nullptr;
  logLine("[discovery] beacon down");
}

void Discovery::pollBeacon(float now){
  if(!beaconHost_) return;
  ENetEvent ev;
  while(enet_host_service(beaconHost_, &ev, 0) > 0){
    if(ev.type == ENET_EVENT_TYPE_RECEIVE){
      Reader r(ev.packet->data, ev.packet->dataLength);
      uint8_t type = r.u8();
      if(type == 200){      // a query: answer with what this room is, unless it is private
        if(!beaconPrivate_){
          Writer w;
          w.u8(201);
          w.str(beaconName_, 20);
          w.str(beaconCode_, 12);
          w.u16((uint16_t)beaconRoomPort_);
          int players = beaconHasLobby_ ? (int)beaconLobby_.players.size() : 1;
          int maxp = beaconHasLobby_ ? beaconLobby_.maxPlayers : 10;
          w.u8((uint8_t)players);
          w.u8((uint8_t)maxp);
          w.u8((uint8_t)(beaconHasLobby_ ? beaconLobby_.modeIndex : 0));
          w.u8((uint8_t)(beaconHasLobby_ ? beaconLobby_.mapIndex : 0));
          ENetPacket* pk = enet_packet_create(w.buf.data(), w.buf.size(), ENET_PACKET_FLAG_RELIABLE);
          enet_peer_send(ev.peer, 1, pk);
          enet_host_flush(beaconHost_);
          logLine("[discovery] answered a room query from port %u", (unsigned)ev.peer->address.port);
        }
      }
      enet_packet_destroy(ev.packet);
    } else if(ev.type == ENET_EVENT_TYPE_DISCONNECT){
      // browsers come and go; nothing to clean up
    }
  }
  (void)now;
}

// ------------------------------------------------------------------ browser
bool Discovery::startBrowser(){
  if(browserHost_) return true;
  browserHost_ = enet_host_create(nullptr, 8, 2, 0, 0);
  if(!browserHost_){ logLine("[discovery] could not open a browser socket"); return false; }
  return true;
}

void Discovery::stopBrowser(){
  if(!browserHost_) return;
  enet_host_destroy(browserHost_);
  browserHost_ = nullptr;
  probes_.clear();
  scanning_ = false;
}

void Discovery::beginScan(float now){
  if(!startBrowser()) return;
  rooms_.clear();
  probes_.clear();
  scanning_ = true;
  scanStart_ = now;
  scanned_ = 0;
  // ask the loopback first, then the broadcast address: on one machine and on a LAN
  const char* targets[2] = {"127.0.0.1", "255.255.255.255"};
  for(const char* t : targets){
    ENetAddress addr;
    if(enet_address_set_host(&addr, t) != 0) continue;
    addr.port = kDiscoveryPort;
    ENetPeer* p = enet_host_connect(browserHost_, &addr, 2, 0);
    if(p) probes_.push_back(p);
    ++scanned_;
  }
  logLine("[discovery] scan started, %d probes", scanned_);
}

void Discovery::pollBrowser(float now){
  if(!browserHost_ || !scanning_) return;
  ENetEvent ev;
  while(enet_host_service(browserHost_, &ev, 0) > 0){
    if(ev.type == ENET_EVENT_TYPE_CONNECT){
      Writer w; w.u8(200);
      ENetPacket* pk = enet_packet_create(w.buf.data(), w.buf.size(), ENET_PACKET_FLAG_RELIABLE);
      enet_peer_send(ev.peer, 1, pk);
      enet_host_flush(browserHost_);
    } else if(ev.type == ENET_EVENT_TYPE_RECEIVE){
      Reader r(ev.packet->data, ev.packet->dataLength);
      if(r.u8() == 201){
        RoomBeacon b;
        b.name = r.str(20);
        b.code = r.str(12);
        b.port = (int)r.u16();
        b.players = (int)r.u8();
        b.maxPlayers = (int)r.u8();
        b.mode = (int)r.u8();
        b.map = (int)r.u8();
        ENetAddress a = ev.peer->address;
        char ip[64] = "?";
        enet_address_get_host_ip(&a, ip, sizeof(ip));
        b.address = ip;
        b.lastSeen = now;
        bool dup = false;
        for(const auto& e : rooms_) if(e.address == b.address && e.port == b.port) dup = true;
        if(!dup){
          rooms_.push_back(b);
          logLine("[discovery] found room '%s' at %s:%d (%d/%d) code %s",
                  b.name.c_str(), b.address.c_str(), b.port, b.players, b.maxPlayers, b.code.c_str());
        }
      }
      enet_packet_destroy(ev.packet);
    } else if(ev.type == ENET_EVENT_TYPE_DISCONNECT){
      // a probe that answered or timed out
    }
  }
  if(now - scanStart_ > 1.5f) scanning_ = false;
}

} // namespace net
} // namespace tag
