#pragma once
#include <string>
#include <vector>
#include "../core/math.h"

namespace tag {

struct LobbyPlayer {
  int id = 0;
  std::string name;
  bool ready = false;
  bool isHost = false;
  bool isBot = false;
  Vec3 pos{0,0,0};
  float yaw = 0.0f;
  int shirt = 0;
};

// Everything the lobby UI shows lives here, so the 3D scene and the panels cannot disagree.
struct Lobby {
  std::string roomName = "MY ROOM";
  std::string code = "----";
  std::string codeAddress = "";   // what the code actually dials, shown so a mismatch is visible
  int modeIndex = 0;
  int mapIndex = 0;
  int maxPlayers = 10;
  bool privateRoom = false;
  bool inRoom = false;
  bool hosting = false;
  bool starting = false;      // host pressed start; the countdown to the match runs
  float startCountdown = 0.0f;
  std::vector<LobbyPlayer> players;

  int playerCount() const { return (int)players.size(); }
  bool full() const { return playerCount() >= maxPlayers; }
  LobbyPlayer* find(int id){ for(auto& p : players) if(p.id == id) return &p; return nullptr; }
  bool allReady() const {
    int humans = 0;
    for(const auto& p : players){ if(p.isBot) continue; ++humans; if(!p.isHost && !p.ready) return false; }
    return humans > 0;
  }
};

const char* modeNameForLobbyIndex(int idx);
const char* mapNameForLobbyIndex(int idx);
int mapCount();

} // namespace tag
