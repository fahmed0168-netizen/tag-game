#include "maps.h"
#include "../player/movement.h"
#include "../core/log.h"
#include <cmath>
#include <cstdio>

namespace tag {

// Drives the real MovementController along a route's waypoint list: steer toward the next
// waypoint, sprint when it is far, jump when the waypoint is above the feet or when the walk has
// stalled against something. No teleporting, no height cheats: if the geometry cannot be walked,
// this fails.
static bool walkRoute(const TestWorld& tw, const RouteDef& route, float& secondsOut, float& distOut,
                      int& jumpsOut){
  const bool verboseFail = true;
  if(route.waypoints.size() < 2){ secondsOut = 0; distOut = 0; jumpsOut = 0; return false; }
  MovementController p;
  p.cfg = MovementSettings();          // the shipped defaults, straight from the struct
  p.spawn(route.waypoints[0]);
  const float dt = 1.0f / 120.0f;
  InputState idle;
  for(int i = 0; i < 24; ++i) p.step(idle, tw.world, dt);   // let it settle onto the floor

  float t = 0.0f;
  int jumps = 0;
  for(size_t w = 1; w < route.waypoints.size(); ++w){
    const Vec3 wp = route.waypoints[w];
    float stallTimer = 0.0f;
    float jumpHold = 0.0f;          // a player holds the button; the controller cuts a tapped jump
    Vec3 lastPos = p.pos;
    bool reached = false;
    while(t < route.maxSeconds){
      Vec3 d = wp - p.pos;
      float hd = std::sqrt(d.x*d.x + d.z*d.z);
      float dy = wp.y - p.pos.y;
      if(hd < 0.60f && std::fabs(dy) < 0.70f){ reached = true; break; }

      InputState in;
      in.yaw = std::atan2(d.x, d.z);
      in.forward = hd > 0.30f ? 1.0f : 0.0f;
      in.sprint = hd > 2.0f;
      // jump for a step up, and to get over anything the walk has stalled against
      bool stepUp = (dy > 0.30f && hd < 2.6f && p.grounded);
      // a gap between two platforms at the same height: a player jumps it, so the test does too
      bool leapGap = (std::fabs(dy) < 0.60f && hd > 1.3f && hd < 3.0f && p.grounded && p.tel.speedH > 3.0f);
      bool stalled = stallTimer > 0.45f;
      in.jumpPressed = p.grounded && (stepUp || leapGap || stalled);
      if(in.jumpPressed){ ++jumps; stallTimer = 0.0f; jumpHold = 0.22f; }
      if(jumpHold > 0.0f){ in.jumpHeld = true; jumpHold -= dt; }
      // the controller can climb a wall face and grab a lip; a player uses both when the
      // waypoint is above them and their chest is against something
      if(p.wall.contact && dy > 0.20f) in.climbHeld = true;
      // a real player walks around an obstacle instead of pushing into it: slide sideways
      // along the face after half a second of no progress
      if(stallTimer > 0.50f){
        in.strafe = ((int)(t*0.8f) & 1) ? 1.0f : -1.0f;
        in.forward = 0.7f;
      }
      p.step(in, tw.world, dt);
      t += dt;

      Vec3 moved = p.pos - lastPos;
      if(std::sqrt(moved.x*moved.x + moved.z*moved.z) < 0.012f) stallTimer += dt;
      else stallTimer = 0.0f;
      lastPos = p.pos;
    }
    if(!reached){
      Vec3 d = wp - p.pos;
      secondsOut = t;
      distOut = std::sqrt(d.x*d.x + d.y*d.y + d.z*d.z);
      jumpsOut = jumps;
      if(verboseFail) (void)0;
      std::printf("[reach]   stopped at (%.2f, %.2f, %.2f) aiming at (%.2f, %.2f, %.2f)\n",
                  p.pos.x, p.pos.y, p.pos.z, wp.x, wp.y, wp.z);
      return false;
    }
  }
  secondsOut = t;
  distOut = 0.0f;
  jumpsOut = jumps;
  return true;
}

int runReachabilityTests(bool verbose){
  int fails = 0, routes = 0;
  for(int m = 0; m < mapCount(); ++m){
    const MapDef& def = mapDef(m);
    TestWorld tw;
    buildMap(tw, m);
    if(verbose){
      std::printf("[reach] map %d: %s (%d colliders)\n", m, def.name, tw.world.count());
    }
    for(const RouteDef& r : def.routes){
      float secs = 0.0f, dist = 0.0f;
      int jumps = 0;
      bool ok = walkRoute(tw, r, secs, dist, jumps);
      ++routes;
      if(!ok) ++fails;
      if(verbose){
        std::printf("[reach] %-22s | %-38s | %s | %5.2fs | %5.2fm short | %d jumps\n",
                    def.name, r.name.c_str(), ok ? "PASS" : "FAIL", secs, dist, jumps);
      }
      logLine("[reach] %s | %s | %s | %.2fs | %.2fm | %d jumps", def.name, r.name.c_str(),
              ok ? "PASS" : "FAIL", secs, dist, jumps);
    }
  }
  if(verbose) std::printf("[reach] %d routes, %d failed\n", routes, fails);
  logLine("[reach] %d routes, %d failed", routes, fails);
  return fails;
}

} // namespace tag
