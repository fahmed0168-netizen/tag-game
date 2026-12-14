#pragma once
#include <string>
#include <vector>
#include "../core/math.h"
#include "testworld.h"

namespace tag {

// A route is a walk a player is meant to be able to make: the waypoints are the path, in order,
// and the reachability test drives the real controller along them. If a map cannot be walked,
// this is where it shows up.
struct RouteDef {
  std::string name;
  std::vector<Vec3> waypoints;
  float maxSeconds = 12.0f;
};

struct MapDef {
  const char* name;
  const char* blurb;
  std::vector<RouteDef> routes;
};

int mapCount();
const MapDef& mapDef(int index);
void buildMap(TestWorld& tw, int index);

// Drives the real controller along every route of every map. Returns the number of failed routes.
int runReachabilityTests(bool verbose);

} // namespace tag
