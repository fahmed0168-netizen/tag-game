#pragma once
#include <cstdint>
#include <cstring>
#include <vector>
#include <string>
#include "../core/math.h"
#include "../game/tag_rules.h"

// Wire protocol for the multiplayer layer.
//
// Everything is written field by field into a byte buffer. No structs go on the wire, so
// padding and endianness assumptions cannot bite: a float is four little-endian bytes and an
// integer is its little-endian width. Both ends run the same build, and the version byte makes
// a mismatch a clean rejection instead of a desync.
namespace tag {
namespace net {

constexpr int   kProtocolVersion = 1;
constexpr int   kMaxPlayers      = 10;    // the design document's cap
constexpr int   kDefaultPort     = 7777;  // the design document's port
constexpr int   kSnapshotHz      = 25;    // snapshot rate, inside the document's 20-30 Hz
constexpr int   kInputHz         = 30;    // client input rate
constexpr float kSnapshotInterval= 1.0f / (float)kSnapshotHz;
constexpr float kInputInterval   = 1.0f / (float)kInputHz;
constexpr float kConnectTimeout  = 5.0f;  // no traffic for this long = gone
constexpr float kInterpDelayMs   = 100.0f; // remote players are drawn this far in the past

enum MsgType : uint8_t {
  MsgHello    = 1,
  MsgWelcome  = 2,
  MsgReject   = 3,
  MsgInput    = 4,
  MsgSnapshot = 5,
  MsgTag      = 6,
  MsgRound    = 7,
  MsgBye      = 8,
  MsgPing     = 9,
  MsgPong     = 10,
  MsgRoomState= 11,
  MsgReady    = 12,
  MsgStart    = 13
};

struct Writer {
  std::vector<unsigned char> buf;
  void u8(uint8_t v){ buf.push_back(v); }
  void u16(uint16_t v){ buf.push_back((unsigned char)(v & 0xFF)); buf.push_back((unsigned char)(v >> 8)); }
  void u32(uint32_t v){ for(int i=0;i<4;++i) buf.push_back((unsigned char)((v >> (8*i)) & 0xFF)); }
  void f32(float v){ uint32_t u; std::memcpy(&u,&v,4); u32(u); }
  void vec3(Vec3 v){ f32(v.x); f32(v.y); f32(v.z); }
  void str(const std::string& s, int maxLen){
    int n = (int)s.size(); if(n > maxLen) n = maxLen;
    u8((uint8_t)n);
    for(int i=0;i<n;++i) buf.push_back((unsigned char)s[(size_t)i]);
  }
};

struct Reader {
  const unsigned char* p = nullptr;
  size_t n = 0, i = 0;
  bool ok = true;
  Reader() {}
  Reader(const unsigned char* data, size_t size) : p(data), n(size) {}
  bool need(size_t k){ if(!ok || i + k > n){ ok = false; return false; } return true; }
  uint8_t u8(){ if(!need(1)) return 0; return p[i++]; }
  uint16_t u16(){ if(!need(2)) return 0; uint16_t v = (uint16_t)(p[i] | (p[i+1] << 8)); i += 2; return v; }
  uint32_t u32(){ if(!need(4)) return 0; uint32_t v = 0; for(int k=0;k<4;++k) v |= ((uint32_t)p[i+k]) << (8*k); i += 4; return v; }
  float f32(){ uint32_t u = u32(); float v; std::memcpy(&v,&u,4); return v; }
  Vec3 vec3(){ float x = f32(), y = f32(), z = f32(); return Vec3(x,y,z); }
  std::string str(int maxLen){
    int len = (int)u8(); if(len > maxLen) len = maxLen;
    if(!need((size_t)len)) return std::string();
    std::string s((const char*)p + i, (size_t)len);
    i += (size_t)len;
    return s;
  }
};

// ---- input, the same fields the local controller uses ----
struct NetInput {
  float forward = 0, strafe = 0, yaw = 0;
  bool sprint = false, jumpHeld = false, crouchHeld = false, climbHeld = false, interactHeld = false;
};

// ---- one player in a snapshot ----
struct SnapPlayer {
  uint8_t id = 0;
  Vec3 pos{0,0,0};
  float yaw = 0;
  uint8_t state = 0;      // PlayerState
  uint8_t flags = 0;      // bit0 tagger, bit1 infected, bit2 bot, bit3 local-owner
  uint8_t tagsMade = 0, timesTagged = 0;
  uint8_t shirt = 0;      // index into the shirt table, keeps the wire small
  std::string name;
};

struct Snapshot {
  uint8_t protocol = kProtocolVersion;
  float serverTime = 0;
  uint8_t phase = 0;       // RoundPhase
  uint8_t modeIndex = 0;
  float timeLeft = 0;
  float elapsed = 0;
  uint8_t taggerId = 255;
  uint16_t tagCount = 0;
  std::vector<SnapPlayer> players;
};

struct RoundReport {
  uint8_t phase = 0;
  std::string winner;
  float duration = 0;
  uint16_t tagCount = 0;
  std::vector<std::string> lines;
};

inline void writeHeader(Writer& w, MsgType t){ w.u8((uint8_t)t); w.u8((uint8_t)kProtocolVersion); }

inline void writeSnapshot(Writer& w, const Snapshot& s){
  writeHeader(w, MsgSnapshot);
  w.f32(s.serverTime);
  w.u8(s.phase);
  w.u8(s.modeIndex);
  w.f32(s.timeLeft);
  w.f32(s.elapsed);
  w.u8(s.taggerId);
  w.u16(s.tagCount);
  int count = (int)s.players.size(); if(count > kMaxPlayers) count = kMaxPlayers;
  w.u8((uint8_t)count);
  for(int i=0;i<count;++i){
    const SnapPlayer& p = s.players[(size_t)i];
    w.u8(p.id);
    w.vec3(p.pos);
    w.f32(p.yaw);
    w.u8(p.state);
    w.u8(p.flags);
    w.u8(p.tagsMade);
    w.u8(p.timesTagged);
    w.u8(p.shirt);
    w.str(p.name, 14);
  }
}

inline bool readSnapshot(Reader& r, Snapshot& s){
  s.serverTime = r.f32();
  s.phase = r.u8();
  s.modeIndex = r.u8();
  s.timeLeft = r.f32();
  s.elapsed = r.f32();
  s.taggerId = r.u8();
  s.tagCount = r.u16();
  int count = (int)r.u8();
  if(count > kMaxPlayers) return false;
  s.players.clear();
  for(int i=0;i<count;++i){
    SnapPlayer p;
    p.id = r.u8();
    p.pos = r.vec3();
    p.yaw = r.f32();
    p.state = r.u8();
    p.flags = r.u8();
    p.tagsMade = r.u8();
    p.timesTagged = r.u8();
    p.shirt = r.u8();
    p.name = r.str(14);
    s.players.push_back(p);
  }
  return r.ok;
}

// A snapshot with this phase is a lobby snapshot: positions in the social hub, no match rules.
constexpr uint8_t kPhaseLobby = 255;

struct RoomPlayerWire {
  uint8_t id = 0;
  std::string name;
  uint8_t flags = 0;   // bit0 host, bit1 ready, bit2 bot
  uint8_t shirt = 0;
};

struct RoomState {
  std::string name = "ROOM";
  std::string code = "----";
  uint8_t mode = 0;
  uint8_t map = 0;
  uint8_t maxPlayers = 10;
  uint8_t flags = 0;   // bit0 private, bit1 starting
  std::vector<RoomPlayerWire> players;
};

inline void writeRoomState(Writer& w, const RoomState& r){
  writeHeader(w, MsgRoomState);
  w.str(r.name, 20);
  w.str(r.code, 12);
  w.u8(r.mode);
  w.u8(r.map);
  w.u8(r.maxPlayers);
  w.u8(r.flags);
  int n = (int)r.players.size(); if(n > kMaxPlayers) n = kMaxPlayers;
  w.u8((uint8_t)n);
  for(int i=0;i<n;++i){
    w.u8(r.players[(size_t)i].id);
    w.str(r.players[(size_t)i].name, 14);
    w.u8(r.players[(size_t)i].flags);
    w.u8(r.players[(size_t)i].shirt);
  }
}

inline bool readRoomState(Reader& r, RoomState& out){
  out.name = r.str(20);
  out.code = r.str(12);
  out.mode = r.u8();
  out.map = r.u8();
  out.maxPlayers = r.u8();
  out.flags = r.u8();
  int n = (int)r.u8();
  if(n > kMaxPlayers) return false;
  out.players.clear();
  for(int i=0;i<n;++i){
    RoomPlayerWire p;
    p.id = r.u8();
    p.name = r.str(14);
    p.flags = r.u8();
    p.shirt = r.u8();
    out.players.push_back(p);
  }
  return r.ok;
}

enum RejectReason : uint8_t { RejectFull = 1, RejectVersion = 2 };

// shirt colours, shared so both ends paint a player the same
inline Vec3 shirtForIndex(int idx){
  static const Vec3 kShirts[8] = {
    {0.18f,0.42f,0.90f},{0.95f,0.55f,0.15f},{0.25f,0.75f,0.35f},{0.95f,0.85f,0.20f},
    {0.65f,0.30f,0.80f},{0.15f,0.80f,0.85f},{0.95f,0.40f,0.65f},{0.88f,0.88f,0.90f}
  };
  if(idx < 0 || idx > 7) idx = 0;
  return kShirts[idx];
}

} // namespace net
} // namespace tag
