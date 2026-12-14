#include "net.h"
#include "../core/log.h"
#include <enet/enet.h>
#include <cmath>
#include <cstring>

namespace tag {
namespace net {

static bool g_enetReady = false;
static bool ensureEnet(){
  if(g_enetReady) return true;
  if(enet_initialize() != 0){ logLine("[net] enet_initialize failed"); return false; }
  g_enetReady = true;
  return true;
}

const char* modeNameForIndex(int idx){
  switch(idx){
    case 1: return "INFECTION";
    case 2: return "FREEZE TAG";
    case 3: return "LAST PLAYER STANDING";
    default: return "CLASSIC TAG";
  }
}

int shirtIndexOf(const Vec3& c){
  for(int i=0;i<8;++i){
    Vec3 s = shirtForIndex(i);
    if(std::fabs(s.x-c.x) < 0.02f && std::fabs(s.y-c.y) < 0.02f && std::fabs(s.z-c.z) < 0.02f) return i;
  }
  return 0;
}

// ------------------------------------------------------------------ server
bool NetServer::start(uint16_t port, int maxPlayers){
  if(!ensureEnet()) return false;
  if(host_) return true;
  ENetAddress addr;
  addr.host = ENET_HOST_ANY;
  addr.port = port;
  // the transport always gets the full peer table; the session cap is enforced in game logic so
  // a player who is turned away is told why instead of being dropped by the transport
  maxPlayers_ = maxPlayers < 1 ? 1 : (maxPlayers > kMaxPlayers ? kMaxPlayers : maxPlayers);
  host_ = enet_host_create(&addr, (size_t)kMaxPlayers, 2, 0, 0);
  if(!host_){
    snprintf(lastEvent_, sizeof(lastEvent_), "could not listen on UDP %u", (unsigned)port);
    logLine("[net] %s", lastEvent_);
    return false;
  }
  snprintf(lastEvent_, sizeof(lastEvent_), "listening on UDP %u, up to %d players", (unsigned)port, maxPlayers);
  logLine("[net] host %s", lastEvent_);
  return true;
}

void NetServer::stop(){
  if(!host_) return;
  enet_host_destroy(host_);
  host_ = nullptr;
  peers_.clear();
  logLine("[net] host stopped");
}

float NetServer::averageRttMs() const {
  float sum = 0.0f; int n = 0;
  for(const auto& p : peers_) if(p.welcomed){ sum += p.rttMs; ++n; }
  return n ? sum / (float)n : 0.0f;
}

void NetServer::poll(RoundManager& match, float now){
  if(!host_) return;
  ENetEvent ev;
  while(enet_host_service(host_, &ev, 0) > 0){
    if(ev.type == ENET_EVENT_TYPE_CONNECT){
      PeerInfo info;
      info.peer = ev.peer;
      info.lastHeard = now;
      peers_.push_back(info);
      snprintf(lastEvent_, sizeof(lastEvent_), "peer connected from port %u, waiting for hello", (unsigned)ev.peer->address.port);
      logLine("[net] %s", lastEvent_);
    } else if(ev.type == ENET_EVENT_TYPE_DISCONNECT){
      for(size_t i=0;i<peers_.size();++i){
        if(peers_[i].peer != ev.peer) continue;
        if(peers_[i].welcomed){
          match.removeRemotePlayer(peers_[i].playerId);
          ++leaves_;
          snprintf(lastEvent_, sizeof(lastEvent_), "%s disconnected", peers_[i].name.c_str());
        } else {
          snprintf(lastEvent_, sizeof(lastEvent_), "a peer disconnected before joining");
        }
        logLine("[net] %s", lastEvent_);
        peers_.erase(peers_.begin() + (long)i);
        break;
      }
    } else if(ev.type == ENET_EVENT_TYPE_RECEIVE){
      Reader r(ev.packet->data, ev.packet->dataLength);
      uint8_t type = r.u8();
      uint8_t ver = r.u8();
      PeerInfo* info = nullptr;
      for(auto& p : peers_) if(p.peer == ev.peer){ info = &p; break; }
      if(info) info->lastHeard = now;
      if(ver != kProtocolVersion){
        Writer w; writeHeader(w, MsgReject); w.u8(RejectVersion);
        ENetPacket* pk = enet_packet_create(w.buf.data(), w.buf.size(), ENET_PACKET_FLAG_RELIABLE);
        enet_peer_send(ev.peer, 1, pk);
        ++rejects_;
        snprintf(lastEvent_, sizeof(lastEvent_), "rejected a peer on protocol %u (this build speaks %d)", (unsigned)ver, kProtocolVersion);
        logLine("[net] %s", lastEvent_);
      } else if(type == MsgHello && info && !info->welcomed){
        info->name = r.str(14);
        if(info->name.empty()) info->name = "PLAYER";
        if(match.playerCount() >= maxPlayers_){
          Writer w; writeHeader(w, MsgReject); w.u8(RejectFull);
          ENetPacket* pk = enet_packet_create(w.buf.data(), w.buf.size(), ENET_PACKET_FLAG_RELIABLE);
          enet_peer_send(ev.peer, 1, pk);
          ++rejects_;
          snprintf(lastEvent_, sizeof(lastEvent_), "rejected %s: session full", info->name.c_str());
          logLine("[net] %s", lastEvent_);
        } else {
          int id = match.addRemotePlayer(info->name, nextPlayerId_ % 8);
          if(id < 0){
            Writer w; writeHeader(w, MsgReject); w.u8(RejectFull);
            ENetPacket* pk = enet_packet_create(w.buf.data(), w.buf.size(), ENET_PACKET_FLAG_RELIABLE);
            enet_peer_send(ev.peer, 1, pk);
            ++rejects_;
          } else {
            info->playerId = id;
            info->welcomed = true;
            ++nextPlayerId_;
            ++joins_;
            Writer w; writeHeader(w, MsgWelcome);
            w.u8((uint8_t)id);
            w.u8((uint8_t)match.config().modeIndex);
            w.f32(match.timeLeft());
            ENetPacket* pk = enet_packet_create(w.buf.data(), w.buf.size(), ENET_PACKET_FLAG_RELIABLE);
            enet_peer_send(ev.peer, 1, pk);
            snprintf(lastEvent_, sizeof(lastEvent_), "%s joined as id %d", info->name.c_str(), id);
            logLine("[net] %s (session now %d humans)", lastEvent_, playerCount());
            // a late joiner gets the current state at once, not on the next tick
            broadcastSnapshot(match, now);
          }
        }
      } else if(type == MsgInput && info && info->welcomed){
        InputState in;
        in.forward = r.f32();
        in.strafe = r.f32();
        in.yaw = r.f32();
        uint8_t flags = r.u8();
        in.sprint = (flags & 1) != 0;
        in.jumpHeld = (flags & 2) != 0;
        in.crouchHeld = (flags & 4) != 0;
        in.climbHeld = (flags & 8) != 0;
        in.interactHeld = (flags & 16) != 0;
        match.setRemoteInput(info->playerId, in);
      } else if(type == MsgPing && info){
        Writer w; writeHeader(w, MsgPong); w.u32(r.u32());
        ENetPacket* pk = enet_packet_create(w.buf.data(), w.buf.size(), 0);
        enet_peer_send(ev.peer, 0, pk);
      } else if(type == MsgInput && info && info->welcomed){
        // the hub replicates movement too: the host applies each client's input to its body
        InputState in;
        in.forward = r.f32();
        in.strafe = r.f32();
        in.yaw = r.f32();
        uint8_t flags = r.u8();
        in.sprint = (flags & 1) != 0;
        in.jumpHeld = (flags & 2) != 0;
        in.crouchHeld = (flags & 4) != 0;
        in.climbHeld = (flags & 8) != 0;
        bool stored = false;
        for(auto& e : lobbyInputs_) if(e.first == info->playerId){ e.second = in; stored = true; break; }
        if(!stored) lobbyInputs_.push_back(std::make_pair(info->playerId, in));
      } else if(type == MsgBye && info && info->welcomed){
        match.removeRemotePlayer(info->playerId);
        info->welcomed = false;
        ++leaves_;
        snprintf(lastEvent_, sizeof(lastEvent_), "%s left the session", info->name.c_str());
        logLine("[net] %s", lastEvent_);
      }
      enet_packet_destroy(ev.packet);
    }
  }
  for(auto& p : peers_) p.rttMs = (float)p.peer->roundTripTime;
  // a peer that goes quiet is dropped rather than left as a frozen body on the field
  for(size_t i=0;i<peers_.size();){
    if(now - peers_[i].lastHeard > kConnectTimeout){
      snprintf(lastEvent_, sizeof(lastEvent_), "%s timed out after %.0f s", peers_[i].name.empty()? "a peer" : peers_[i].name.c_str(), (double)kConnectTimeout);
      logLine("[net] %s", lastEvent_);
      if(peers_[i].welcomed){ match.removeRemotePlayer(peers_[i].playerId); ++leaves_; }
      enet_peer_reset(peers_[i].peer);
      peers_.erase(peers_.begin() + (long)i);
      continue;
    }
    ++i;
  }
}

void NetServer::broadcastSnapshot(const RoundManager& match, float now){
  if(!host_) return;
  Snapshot s;
  s.serverTime = now;
  s.phase = (uint8_t)match.phase();
  s.modeIndex = (uint8_t)match.config().modeIndex;
  s.timeLeft = match.timeLeft();
  s.elapsed = match.elapsed();
  s.taggerId = 255;
  s.tagCount = (uint16_t)match.tagCount();
  const auto& ps = match.participants();
  for(const auto& p : ps){
    SnapPlayer sp;
    sp.id = (uint8_t)p.id;
    sp.pos = p.move.pos;
    sp.yaw = p.isLocal ? 0.0f : p.aiYaw;
    sp.state = (uint8_t)p.state;
    sp.flags = (uint8_t)((p.isTagger?1:0) | (p.infected?2:0) | (p.isBot?4:0) | (p.isLocal?8:0));
    sp.tagsMade = (uint8_t)std::min(p.tagsMade, 255);
    sp.timesTagged = (uint8_t)std::min(p.timesTagged, 255);
    sp.shirt = (uint8_t)shirtIndexOf(p.shirt);
    sp.name = p.name;
    if(p.isTagger) s.taggerId = sp.id;
    s.players.push_back(sp);
  }
  Writer w;
  writeSnapshot(w, s);
  ENetPacket* pk = enet_packet_create(w.buf.data(), w.buf.size(), ENET_PACKET_FLAG_UNSEQUENCED);
  enet_host_broadcast(host_, 0, pk);
  lastSnapshotBytes_ = (float)w.buf.size();
  ++snapshotsSent_;
}

void NetServer::broadcastTag(int from, int to, float distance){
  if(!host_) return;
  Writer w; writeHeader(w, MsgTag); w.u8((uint8_t)from); w.u8((uint8_t)to); w.f32(distance);
  ENetPacket* pk = enet_packet_create(w.buf.data(), w.buf.size(), ENET_PACKET_FLAG_RELIABLE);
  enet_host_broadcast(host_, 1, pk);
}

void NetServer::broadcastRound(const MatchResults& r, RoundPhase phase){
  if(!host_) return;
  Writer w; writeHeader(w, MsgRound);
  w.u8((uint8_t)phase);
  w.str(r.winner, 60);
  w.f32(r.duration);
  w.u16((uint16_t)r.tagCount);
  int n = (int)r.lines.size(); if(n > kMaxPlayers) n = kMaxPlayers;
  w.u8((uint8_t)n);
  for(int i=0;i<n;++i) w.str(r.lines[(size_t)i], 70);
  ENetPacket* pk = enet_packet_create(w.buf.data(), w.buf.size(), ENET_PACKET_FLAG_RELIABLE);
  enet_host_broadcast(host_, 1, pk);
  logLine("[net] round result sent to %d peers", playerCount());
}

void NetServer::broadcastBye(const char* reason){
  if(!host_) return;
  Writer w; writeHeader(w, MsgBye); w.str(reason ? reason : "host closed", 40);
  ENetPacket* pk = enet_packet_create(w.buf.data(), w.buf.size(), ENET_PACKET_FLAG_RELIABLE);
  enet_host_broadcast(host_, 1, pk);
  enet_host_flush(host_);
}


// ------------------------------------------------------------------ lobby server
void NetServer::pollLobby(Lobby& lobby, float now){
  if(!host_) return;
  ENetEvent ev;
  while(enet_host_service(host_, &ev, 0) > 0){
    if(ev.type == ENET_EVENT_TYPE_CONNECT){
      PeerInfo info;
      info.peer = ev.peer;
      info.lastHeard = now;
      peers_.push_back(info);
      snprintf(lastEvent_, sizeof(lastEvent_), "peer connected, waiting for hello");
      logLine("[lobby] %s", lastEvent_);
    } else if(ev.type == ENET_EVENT_TYPE_DISCONNECT){
      for(size_t i=0;i<peers_.size();++i){
        if(peers_[i].peer != ev.peer) continue;
        if(peers_[i].welcomed){
          for(size_t j=0;j<lobby.players.size();++j){
            if(lobby.players[j].id != peers_[i].playerId) continue;
            snprintf(lastEvent_, sizeof(lastEvent_), "%s left the room", lobby.players[j].name.c_str());
            logLine("[lobby] %s", lastEvent_);
            lobby.players.erase(lobby.players.begin() + (long)j);
            break;
          }
          ++leaves_;
        }
        peers_.erase(peers_.begin() + (long)i);
        broadcastRoomState(lobby);
        break;
      }
    } else if(ev.type == ENET_EVENT_TYPE_RECEIVE){
      Reader r(ev.packet->data, ev.packet->dataLength);
      uint8_t type = r.u8();
      uint8_t ver = r.u8();
      PeerInfo* info = nullptr;
      for(auto& p : peers_) if(p.peer == ev.peer){ info = &p; break; }
      if(info) info->lastHeard = now;
      if(ver != kProtocolVersion){
        Writer w; writeHeader(w, MsgReject); w.u8(RejectVersion);
        ENetPacket* pk = enet_packet_create(w.buf.data(), w.buf.size(), ENET_PACKET_FLAG_RELIABLE);
        enet_peer_send(ev.peer, 1, pk);
        ++rejects_;
      } else if(type == MsgHello && info && !info->welcomed){
        std::string who = r.str(14);
        if(who.empty()) who = "PLAYER";
        if((int)lobby.players.size() >= lobby.maxPlayers){
          Writer w; writeHeader(w, MsgReject); w.u8(RejectFull);
          ENetPacket* pk = enet_packet_create(w.buf.data(), w.buf.size(), ENET_PACKET_FLAG_RELIABLE);
          enet_peer_send(ev.peer, 1, pk);
          ++rejects_;
          snprintf(lastEvent_, sizeof(lastEvent_), "rejected %s: room full (%d/%d)", who.c_str(), (int)lobby.players.size(), lobby.maxPlayers);
          logLine("[lobby] %s", lastEvent_);
        } else {
          int id = 1;
          for(const auto& p : lobby.players) if(p.id >= id) id = p.id + 1;
          LobbyPlayer lp;
          lp.id = id; lp.name = who; lp.ready = false; lp.isHost = false;
          lp.shirt = id % 8;
          lp.pos = Vec3(std::sin((float)id) * 4.0f, 0.05f, std::cos((float)id) * 4.0f);
          lobby.players.push_back(lp);
          info->playerId = id;
          info->welcomed = true;
          info->name = who;
          ++joins_; ++lobbyJoins_;
          Writer w; writeHeader(w, MsgWelcome); w.u8((uint8_t)id); w.u8((uint8_t)lobby.modeIndex); w.f32(0.0f);
          ENetPacket* pk = enet_packet_create(w.buf.data(), w.buf.size(), ENET_PACKET_FLAG_RELIABLE);
          enet_peer_send(ev.peer, 1, pk);
          snprintf(lastEvent_, sizeof(lastEvent_), "%s joined the room (%d/%d)", who.c_str(), (int)lobby.players.size(), lobby.maxPlayers);
          logLine("[lobby] %s", lastEvent_);
          broadcastRoomState(lobby);
        }
      } else if(type == MsgReady && info && info->welcomed){
        bool ready = r.u8() != 0;
        for(auto& p : lobby.players){
          if(p.id != info->playerId) continue;
          p.ready = ready;
          snprintf(lastEvent_, sizeof(lastEvent_), "%s is %s", p.name.c_str(), ready ? "ready" : "not ready");
          logLine("[lobby] %s", lastEvent_);
          break;
        }
        readyToggles_.push_back(info->playerId);
        broadcastRoomState(lobby);
      } else if(type == MsgBye && info && info->welcomed){
        for(size_t j=0;j<lobby.players.size();++j){
          if(lobby.players[j].id != info->playerId) continue;
          snprintf(lastEvent_, sizeof(lastEvent_), "%s left the room", lobby.players[j].name.c_str());
          logLine("[lobby] %s", lastEvent_);
          lobby.players.erase(lobby.players.begin() + (long)j);
          break;
        }
        info->welcomed = false;
        ++leaves_;
        broadcastRoomState(lobby);
      }
      enet_packet_destroy(ev.packet);
    }
  }
  for(auto& p : peers_) p.rttMs = (float)p.peer->roundTripTime;
  for(size_t i=0;i<peers_.size();){
    if(now - peers_[i].lastHeard > kConnectTimeout){
      snprintf(lastEvent_, sizeof(lastEvent_), "%s timed out", peers_[i].name.empty() ? "a peer" : peers_[i].name.c_str());
      logLine("[lobby] %s", lastEvent_);
      if(peers_[i].welcomed){
        for(size_t j=0;j<lobby.players.size();++j) if(lobby.players[j].id == peers_[i].playerId){ lobby.players.erase(lobby.players.begin() + (long)j); break; }
        ++leaves_;
      }
      enet_peer_reset(peers_[i].peer);
      peers_.erase(peers_.begin() + (long)i);
      broadcastRoomState(lobby);
      continue;
    }
    ++i;
  }
}

bool NetServer::lobbyInputFor(int id, InputState& out) const {
  for(const auto& e : lobbyInputs_) if(e.first == id){ out = e.second; return true; }
  return false;
}

void NetServer::broadcastRoomState(const Lobby& lobby){
  if(!host_) return;
  RoomState rs;
  rs.name = lobby.roomName;
  rs.code = lobby.code;
  rs.mode = (uint8_t)lobby.modeIndex;
  rs.map = (uint8_t)lobby.mapIndex;
  rs.maxPlayers = (uint8_t)lobby.maxPlayers;
  rs.flags = (uint8_t)((lobby.privateRoom ? 1 : 0) | (lobby.starting ? 2 : 0));
  for(const auto& p : lobby.players){
    RoomPlayerWire w;
    w.id = (uint8_t)p.id;
    w.name = p.name;
    w.flags = (uint8_t)((p.isHost ? 1 : 0) | (p.ready ? 2 : 0) | (p.isBot ? 4 : 0));
    w.shirt = (uint8_t)p.shirt;
    rs.players.push_back(w);
  }
  Writer w;
  writeRoomState(w, rs);
  ENetPacket* pk = enet_packet_create(w.buf.data(), w.buf.size(), ENET_PACKET_FLAG_RELIABLE);
  enet_host_broadcast(host_, 1, pk);
}

void NetServer::broadcastLobbySnapshot(const std::vector<Participant>& players, float now){
  if(!host_) return;
  Snapshot s;
  s.serverTime = now;
  s.phase = kPhaseLobby;
  s.modeIndex = 0;
  for(const auto& p : players){
    SnapPlayer sp;
    sp.id = (uint8_t)p.id;
    sp.pos = p.move.pos;
    sp.yaw = p.isLocal ? p.aiYaw : (p.move.tel.speedH > 0.1f ? std::atan2(p.move.vel.x, p.move.vel.z) : p.aiYaw);
    sp.state = 0;
    sp.flags = (uint8_t)((p.isBot ? 4 : 0) | (p.isLocal ? 8 : 0));
    sp.shirt = (uint8_t)shirtIndexOf(p.shirt);
    sp.name = p.name;
    s.players.push_back(sp);
  }
  Writer w;
  writeSnapshot(w, s);
  ENetPacket* pk = enet_packet_create(w.buf.data(), w.buf.size(), ENET_PACKET_FLAG_UNSEQUENCED);
  enet_host_broadcast(host_, 0, pk);
  lastSnapshotBytes_ = (float)w.buf.size();
  ++snapshotsSent_;
}

void NetServer::broadcastStart(int mode, int map){
  if(!host_) return;
  Writer w; writeHeader(w, MsgStart); w.u8((uint8_t)mode); w.u8((uint8_t)map);
  ENetPacket* pk = enet_packet_create(w.buf.data(), w.buf.size(), ENET_PACKET_FLAG_RELIABLE);
  enet_host_broadcast(host_, 1, pk);
  logLine("[lobby] start sent: mode %d map %d", mode, map);
}

// ------------------------------------------------------------------ lobby client
bool NetClient::takeRoomState(RoomState& out){
  if(!haveRoom_) return false;
  out = room_;
  haveRoom_ = false;
  return true;
}

bool NetClient::takeStart(int& mode, int& map){
  if(!haveStart_) return false;
  mode = startMode_; map = startMap_;
  haveStart_ = false;
  return true;
}

void NetClient::sendReady(bool ready){
  if(!host_ || state_ != Connected || !peer_) return;
  Writer w; writeHeader(w, MsgReady); w.u8(ready ? 1 : 0);
  ENetPacket* pk = enet_packet_create(w.buf.data(), w.buf.size(), ENET_PACKET_FLAG_RELIABLE);
  enet_peer_send(peer_, 1, pk);
}

// ------------------------------------------------------------------ client
bool NetClient::connectTo(const char* hostName, uint16_t port, const std::string& name){
  if(!ensureEnet()) return false;
  stop();
  host_ = enet_host_create(nullptr, 1, 2, 0, 0);
  if(!host_){ state_ = Failed; snprintf(lastEvent_, sizeof(lastEvent_), "could not create a client host"); return false; }
  ENetAddress addr;
  if(enet_address_set_host(&addr, hostName) != 0){
    state_ = Failed;
    snprintf(lastEvent_, sizeof(lastEvent_), "could not resolve %s", hostName);
    logLine("[net] %s", lastEvent_);
    return false;
  }
  addr.port = port;
  peer_ = enet_host_connect(host_, &addr, 2, 0);
  if(!peer_){ state_ = Failed; snprintf(lastEvent_, sizeof(lastEvent_), "could not start a connection"); return false; }
  state_ = Connecting;
  connectStart_ = 0.0f;
  name_ = name;
  lastHelloSent_ = -1.0f;
  snprintf(lastEvent_, sizeof(lastEvent_), "connecting to %s:%u", hostName, (unsigned)port);
  logLine("[net] %s", lastEvent_);
  // the hello goes out once the transport reports CONNECT: a packet queued on a peer that is
  // still handshaking is dropped, which is exactly the bug this test found
  return true;
}

void NetClient::stop(){
  if(peer_ && host_ && state_ == Connected){
    // leave politely: a reset would look like a timeout to the host
    Writer w; writeHeader(w, MsgBye); w.str("leaving", 40);
    ENetPacket* pk = enet_packet_create(w.buf.data(), w.buf.size(), ENET_PACKET_FLAG_RELIABLE);
    enet_peer_send(peer_, 1, pk);
    enet_peer_disconnect(peer_, 0);
    enet_host_flush(host_);
  }
  if(peer_){ enet_peer_reset(peer_); peer_ = nullptr; }
  if(host_){ enet_host_destroy(host_); host_ = nullptr; }
  if(state_ != Failed) state_ = Idle;
  myId_ = -1;
  haveSnap_ = false;
  history_.clear();
}

const char* NetClient::statusText() const {
  switch(state_){
    case Connecting: return "CONNECTING";
    case Connected:  return "CONNECTED";
    case Failed:     return "CONNECTION FAILED";
    case Lost:       return "CONNECTION LOST";
    default:         return "OFFLINE";
  }
}

void NetClient::poll(float now){
  if(!host_) return;
  if(state_ == Connecting && connectStart_ == 0.0f) connectStart_ = now;
  ENetEvent ev;
  while(enet_host_service(host_, &ev, 0) > 0){
    if(ev.type == ENET_EVENT_TYPE_CONNECT){
      lastRecv_ = now;
      snprintf(lastEvent_, sizeof(lastEvent_), "transport connected, waiting for welcome");
      logLine("[net] %s", lastEvent_);
      sendHello(now);
    } else if(ev.type == ENET_EVENT_TYPE_DISCONNECT){
      if(state_ == Connected){
        state_ = Lost;
        snprintf(lastEvent_, sizeof(lastEvent_), "host disconnected");
      } else if(state_ == Connecting){
        state_ = Failed;
        snprintf(lastEvent_, sizeof(lastEvent_), "could not connect");
      }
      logLine("[net] %s", lastEvent_);
    } else if(ev.type == ENET_EVENT_TYPE_RECEIVE){
      lastRecv_ = now;
      rateBytes_ += ev.packet->dataLength;
      Reader r(ev.packet->data, ev.packet->dataLength);
      uint8_t type = r.u8();
      uint8_t ver = r.u8();
      if(ver != kProtocolVersion){
        state_ = Failed;
        snprintf(lastEvent_, sizeof(lastEvent_), "host speaks protocol %u, this build speaks %d", (unsigned)ver, kProtocolVersion);
        logLine("[net] %s", lastEvent_);
      } else if(type == MsgWelcome){
        myId_ = (int)r.u8();
        state_ = Connected;
        snprintf(lastEvent_, sizeof(lastEvent_), "joined as id %d", myId_);
        logLine("[net] %s", lastEvent_);
      } else if(type == MsgReject){
        uint8_t reason = r.u8();
        state_ = Failed;
        snprintf(lastEvent_, sizeof(lastEvent_), "%s", reason == RejectFull ? "session full" : "rejected: protocol mismatch");
        logLine("[net] %s", lastEvent_);
      } else if(type == MsgSnapshot){
        Snapshot s;
        if(readSnapshot(r, s)){
          latest_ = s;
          haveSnap_ = true;
          ++snaps_; ++rateSnaps_;
          history_.push_back(s);
          if(history_.size() > 16) history_.erase(history_.begin());
        }
      } else if(type == MsgRoomState){
        RoomState rs;
        if(readRoomState(r, rs)){ room_ = rs; haveRoom_ = true; }
      } else if(type == MsgStart){
        startMode_ = (int)r.u8();
        startMap_ = (int)r.u8();
        haveStart_ = true;
        logLine("[lobby] host started: mode %d map %d", startMode_, startMap_);
      } else if(type == MsgTag){
        tagFrom_ = (int)r.u8();
        tagTo_ = (int)r.u8();
        tagDist_ = r.f32();
        haveTag_ = true;
        logLine("[net] tag from the host: %d -> %d at %.2f m", tagFrom_, tagTo_, (double)tagDist_);
      } else if(type == MsgRound){
        RoundReport rep;
        rep.phase = r.u8();
        rep.winner = r.str(60);
        rep.duration = r.f32();
        rep.tagCount = r.u16();
        int n = (int)r.u8();
        for(int i=0;i<n;++i) rep.lines.push_back(r.str(70));
        round_ = rep;
        haveRound_ = true;
        logLine("[net] round result from the host: %s (%.1fs)", rep.winner.c_str(), (double)rep.duration);
      } else if(type == MsgBye){
        std::string why = r.str(40);
        state_ = Lost;
        snprintf(lastEvent_, sizeof(lastEvent_), "host left: %s", why.c_str());
        logLine("[net] %s", lastEvent_);
      } else if(type == MsgPong){
        uint32_t sent = r.u32();
        (void)sent;
      }
      enet_packet_destroy(ev.packet);
    }
  }
  if(state_ == Connecting && lastHelloSent_ > 0.0f && now - lastHelloSent_ > 1.0f && now - connectStart_ < kConnectTimeout){
    sendHello(now);      // a lost hello should not cost the whole session
  }
  if(state_ == Connecting && connectStart_ > 0.0f && now - connectStart_ > kConnectTimeout){
    state_ = Failed;
    snprintf(lastEvent_, sizeof(lastEvent_), "no answer within %.0f s", (double)kConnectTimeout);
    logLine("[net] %s", lastEvent_);
  }
  if(state_ == Connected && now - lastRecv_ > kConnectTimeout){
    state_ = Lost;
    snprintf(lastEvent_, sizeof(lastEvent_), "no traffic from the host for %.0f s", (double)kConnectTimeout);
    logLine("[net] %s", lastEvent_);
  }
  if(peer_) rttMs_ = (float)peer_->roundTripTime;

  if(lastRateTime_ <= 0.0f) lastRateTime_ = now;
  rateTimer_ = now - lastRateTime_;
  if(rateTimer_ >= 1.0f){
    snapRate_ = (float)rateSnaps_ / rateTimer_;
    bps_ = (float)rateBytes_ / rateTimer_;
    rateSnaps_ = 0; rateBytes_ = 0; rateTimer_ = 0.0f; lastRateTime_ = now;
  }
}

void NetClient::sendHello(float now){
  if(!host_ || !peer_) return;
  Writer w; writeHeader(w, MsgHello); w.str(name_, 14);
  ENetPacket* pk = enet_packet_create(w.buf.data(), w.buf.size(), ENET_PACKET_FLAG_RELIABLE);
  enet_peer_send(peer_, 1, pk);
  lastHelloSent_ = now;
  logLine("[net] hello sent (%s)", name_.c_str());
}

void NetClient::sendInput(const InputState& in, float now){
  if(!host_ || state_ != Connected || !peer_) return;
  if(now - lastInputSent_ < kInputInterval) return;
  lastInputSent_ = now;
  Writer w; writeHeader(w, MsgInput);
  w.f32(in.forward);
  w.f32(in.strafe);
  w.f32(in.yaw);
  uint8_t flags = 0;
  if(in.sprint) flags |= 1;
  if(in.jumpHeld) flags |= 2;
  if(in.crouchHeld) flags |= 4;
  if(in.climbHeld) flags |= 8;
  if(in.interactHeld) flags |= 16;
  w.u8(flags);
  ENetPacket* pk = enet_packet_create(w.buf.data(), w.buf.size(), 0);
  enet_peer_send(peer_, 0, pk);
  ++inputsSent_;
}

bool NetClient::sampleRemote(int id, Vec3& pos, float& yaw) const {
  if(history_.size() < 2) return false;
  float t = renderTime();
  const Snapshot* a = nullptr;
  const Snapshot* b = nullptr;
  for(size_t i=1;i<history_.size();++i){
    if(history_[i-1].serverTime <= t && history_[i].serverTime >= t){ a = &history_[i-1]; b = &history_[i]; break; }
  }
  if(!a || !b){ a = &history_[history_.size()-2]; b = &history_[history_.size()-1]; }
  float span = b->serverTime - a->serverTime;
  float alpha = span > 1e-5f ? (t - a->serverTime) / span : 1.0f;
  if(alpha < 0.0f) alpha = 0.0f;
  if(alpha > 1.0f) alpha = 1.0f;
  const SnapPlayer* pa = nullptr;
  const SnapPlayer* pb = nullptr;
  for(const auto& p : a->players) if((int)p.id == id) pa = &p;
  for(const auto& p : b->players) if((int)p.id == id) pb = &p;
  if(!pa && !pb) return false;
  if(!pa){ pos = pb->pos; yaw = pb->yaw; return true; }
  if(!pb){ pos = pa->pos; yaw = pa->yaw; return true; }
  pos = pa->pos + (pb->pos - pa->pos) * alpha;
  // shortest arc for the yaw, so a player turning through +-PI does not spin the wrong way
  float d = pb->yaw - pa->yaw;
  while(d > PI) d -= 2.0f*PI;
  while(d < -PI) d += 2.0f*PI;
  yaw = pa->yaw + d * alpha;
  return true;
}

bool NetClient::takeTag(int& from, int& to, float& distance){
  if(!haveTag_) return false;
  from = tagFrom_; to = tagTo_; distance = tagDist_;
  haveTag_ = false;
  return true;
}

bool NetClient::takeRound(RoundReport& out){
  if(!haveRound_) return false;
  out = round_;
  haveRound_ = false;
  return true;
}

} // namespace net
} // namespace tag
