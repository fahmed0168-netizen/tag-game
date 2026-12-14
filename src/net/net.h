#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "protocol.h"
#include "../game/match.h"
#include "../game/lobby.h"

struct _ENetHost;
struct _ENetPeer;
typedef struct _ENetHost ENetHost;
typedef struct _ENetPeer ENetPeer;

namespace tag {
namespace net {

enum class NetMode { Offline = 0, Host, Client };

struct PeerInfo {
  ENetPeer* peer = nullptr;
  int playerId = -1;
  std::string name;
  float lastHeard = 0.0f;
  float rttMs = 0.0f;
  bool welcomed = false;
};

// Host side. It owns the authoritative match: clients send input, the host simulates, the host
// decides every tag, and the host broadcasts the result. There is no client-side tag decision
// anywhere in the codebase.
class NetServer {
public:
  bool start(uint16_t port, int maxPlayers);
  void stop();
  bool running() const { return host_ != nullptr; }

  void poll(RoundManager& match, float now);          // joins, inputs, leaves, timeouts
  // lobby mode: joins go into a Lobby instead of a match, and positions are broadcast as a
  // lobby snapshot. The host stays authoritative for who is in the room and what it is set to.
  void pollLobby(Lobby& lobby, float now);
  void broadcastRoomState(const Lobby& lobby);
  void broadcastLobbySnapshot(const std::vector<Participant>& players, float now);
  void broadcastStart(int mode, int map);
  int  lobbyJoins() const { return lobbyJoins_; }
  bool lobbyInputFor(int id, InputState& out) const;
  const std::vector<int>& readyToggles() const { return readyToggles_; }
  void clearReadyToggles(){ readyToggles_.clear(); }
  void broadcastSnapshot(const RoundManager& match, float now);
  void broadcastTag(int from, int to, float distance);
  void broadcastRound(const MatchResults& r, RoundPhase phase);
  void broadcastBye(const char* reason);

  int  peerCount() const { return (int)peers_.size(); }
  int  playerCount() const { int n = 0; for(const auto& p : peers_) if(p.welcomed) ++n; return n; }
  int  snapshotsSent() const { return snapshotsSent_; }
  int  joins() const { return joins_; }
  int  leaves() const { return leaves_; }
  int  rejects() const { return rejects_; }
  float lastSnapshotBytes() const { return lastSnapshotBytes_; }
  float averageRttMs() const;
  const char* lastEvent() const { return lastEvent_; }
  const std::vector<PeerInfo>& peers() const { return peers_; }

private:
  ENetHost* host_ = nullptr;
  std::vector<PeerInfo> peers_;
  int nextPlayerId_ = 1;
  int maxPlayers_ = kMaxPlayers;
  int lobbyJoins_ = 0;
  std::vector<int> readyToggles_;
  std::vector<std::pair<int, InputState>> lobbyInputs_;
  int snapshotsSent_ = 0, joins_ = 0, leaves_ = 0, rejects_ = 0;
  float lastSnapshotBytes_ = 0.0f;
  char lastEvent_[160] = "no events yet";
};

// Client side. It sends input, receives snapshots, predicts its own player locally and draws
// everyone else interpolated a fixed delay behind the newest snapshot.
class NetClient {
public:
  enum State { Idle = 0, Connecting, Connected, Failed, Lost };

  bool connectTo(const char* host, uint16_t port, const std::string& name);
  void stop();
  void poll(float now);
  void sendInput(const InputState& in, float now);

  State state() const { return state_; }
  const char* statusText() const;
  int   myId() const { return myId_; }
  float rttMs() const { return rttMs_; }
  int   snapshotsReceived() const { return snaps_; }
  float snapshotRate() const { return snapRate_; }
  float bytesPerSec() const { return bps_; }
  float correctionLast() const { return correctionLast_; }
  int   corrections() const { return corrections_; }
  void  noteCorrection(float d){
    correctionLast_ = d;
    correctionSum_ += d; ++correctionFrames_;
    if(d > correctionMax_) correctionMax_ = d;
    if(d > 0.02f) ++corrections_;
  }
  float correctionAverage() const { return correctionFrames_ ? correctionSum_ / (float)correctionFrames_ : 0.0f; }
  float correctionMax() const { return correctionMax_; }
  int   inputsSent() const { return inputsSent_; }
  bool  hasSnapshot() const { return haveSnap_; }
  const Snapshot& latest() const { return latest_; }
  float serverTime() const { return latest_.serverTime; }
  float renderTime() const { return latest_.serverTime - kInterpDelayMs * 0.001f; }
  bool  sampleRemote(int id, Vec3& pos, float& yaw) const;
  const char* lastEvent() const { return lastEvent_; }
  bool  takeTag(int& from, int& to, float& distance);
  bool  takeRound(RoundReport& out);
  bool  takeRoomState(RoomState& out);
  bool  takeStart(int& mode, int& map);
  void  sendReady(bool ready);
  void  sendHello(float now);
  int   packetsLost() const { return lost_; }

private:
  struct Sample { Snapshot snap; };
  ENetHost* host_ = nullptr;
  ENetPeer* peer_ = nullptr;
  State state_ = Idle;
  int myId_ = -1;
  float connectStart_ = 0.0f;
  float lastRecv_ = 0.0f;
  float lastInputSent_ = -10.0f;
  float rttMs_ = 0.0f;
  int snaps_ = 0, inputsSent_ = 0, corrections_ = 0, lost_ = 0;
  float snapRate_ = 0.0f, bps_ = 0.0f, correctionLast_ = 0.0f;
  float correctionSum_ = 0.0f, correctionMax_ = 0.0f;
  int   correctionFrames_ = 0;
  float lastRateTime_ = 0.0f;
  float rateTimer_ = 0.0f; int rateSnaps_ = 0; size_t rateBytes_ = 0;
  bool haveSnap_ = false;
  Snapshot latest_;
  std::vector<Snapshot> history_;    // newest last
  bool haveTag_ = false; int tagFrom_ = -1, tagTo_ = -1; float tagDist_ = 0.0f;
  bool haveRound_ = false; RoundReport round_;
  bool haveRoom_ = false; RoomState room_;
  bool haveStart_ = false; int startMode_ = 0, startMap_ = 0;
  std::string name_ = "PLAYER";
  float lastHelloSent_ = -1.0f;
  char lastEvent_[160] = "not connected";
};

const char* modeNameForIndex(int idx);
int shirtIndexOf(const Vec3& c);

} // namespace net
} // namespace tag
