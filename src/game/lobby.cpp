#include "lobby.h"

namespace tag {

const char* modeNameForLobbyIndex(int idx){
  switch(idx){
    case 1: return "INFECTION";
    case 2: return "FREEZE TAG";
    case 3: return "LAST PLAYER STANDING";
    default: return "CLASSIC TAG";
  }
}

} // namespace tag
