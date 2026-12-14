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

const char* mapNameForLobbyIndex(int idx){
  switch(idx){
    case 0: return "PARKOUR TEST COURSE";
    case 1: return "FOREST PLAYGROUND (NOT IN THIS BUILD)";
    case 2: return "INDUSTRIAL COMPLEX (NOT IN THIS BUILD)";
    case 3: return "URBAN ROOFTOPS (NOT IN THIS BUILD)";
    case 4: return "CAVERN NETWORK (NOT IN THIS BUILD)";
    default: return "?";
  }
}

int mapCount(){ return 5; }   // one playable, four named in the design document

} // namespace tag
