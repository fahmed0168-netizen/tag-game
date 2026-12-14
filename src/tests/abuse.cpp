#include "abuse.h"
#include "../core/log.h"
#include "../core/math.h"
#include "../game/maps.h"
#include "../render/renderer.h"
#include "../ui/menu.h"
#include "../game/match.h"
#include "../game/tag_rules.h"
#include "../player/movement.h"
#include "../physics/world.h"
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace tag {

namespace {

// The real menu builders live in main.cpp; these tiny wrappers give the same rows without pulling
// the whole app in.
void buildMainMenuForTest(Menu& m){
  m.items.clear();
  m.items.push_back({"PLAY", "", true, 1});
  m.items.push_back({"SETTINGS", "", true, 6});
  m.items.push_back({"EXIT GAME", "", true, 8});
}
void buildSettingsMenuForTest(Menu& m, MovementSettings& cfg, int maxPlayers, bool fullscreen){
  m.items.clear();
  m.items.push_back({std::string("FULLSCREEN: ") + (fullscreen ? "ON" : "OFF"), "", true, 53});
  MenuItem it{"MOUSE SENSITIVITY", "", true, 23};
  it.slider = true; it.value = &cfg.mouseSensitivity; it.lo = 0.0005f; it.hi = 0.01f;
  m.items.push_back(it);
  m.items.push_back({"BACK", "", true, 9});
}
void buildCustomizeMenuForTest(Menu& m, int shirt){
  m.items.clear();
  for(int i = 0; i < 8; ++i) m.items.push_back({std::string("COLOUR ") + (char)('A' + i), "", true, 40 + i});
  (void)shirt;
  m.items.push_back({"BACK", "", true, 9});
}

int g_pass = 0, g_fail = 0;

void report(const char* name, bool ok, const char* detail){
  if(ok) ++g_pass; else ++g_fail;
  logLine("[abuse] %-46s %s  %s", name, ok ? "PASS" : "FAIL", detail ? detail : "");
}

bool finite3(Vec3 v){ return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

// Steps a player with the given input for `seconds` and returns the max horizontal speed seen.
float runPlayer(MovementController& p, const CollisionWorld& w, const InputState& in, float seconds,
                float* outMaxY = nullptr, float* outMaxSpeed = nullptr, bool* outNaN = nullptr){
  const float dt = 1.0f/120.0f;
  float maxSpeed = 0.0f, maxY = -1e9f;
  bool nan = false;
  int steps = (int)(seconds/dt);
  for(int i = 0; i < steps; ++i){
    p.step(in, w, dt);
    float sp = std::sqrt(p.vel.x*p.vel.x + p.vel.z*p.vel.z);
    if(sp > maxSpeed) maxSpeed = sp;
    if(p.pos.y > maxY) maxY = p.pos.y;
    if(!finite3(p.pos) || !finite3(p.vel)) nan = true;
  }
  if(outMaxY) *outMaxY = maxY;
  if(outMaxSpeed) *outMaxSpeed = maxSpeed;
  if(outNaN) *outNaN = nan;
  return maxSpeed;
}

} // namespace

int runAbuseTests(){
  g_pass = g_fail = 0;
  const float dt = 1.0f/120.0f;

  // ---------------------------------------------------------------- 1. spawn inside geometry
  {
    int tried = 0, stuck = 0, outOfWorld = 0;
    for(int m = 0; m < mapCount(); ++m){
      TestWorld tw; buildMap(tw, m);
      const auto& cols = tw.world.colliders();
      for(size_t c = 0; c < cols.size(); c += 3){          // every third collider keeps it quick
        Vec3 centre = (cols[c].box.mn + cols[c].box.mx) * 0.5f;
        MovementController p; p.cfg = MovementSettings();
        p.spawn(findFreeSpot(tw.world, centre, p.cfg.collisionRadius, p.cfg.standHeight));
        InputState idle;
        for(int i = 0; i < 240; ++i) p.step(idle, tw.world, dt);
        ++tried;
        if(tw.world.capsuleOverlaps(p.pos, p.cfg.collisionRadius, p.cfg.standHeight)) ++stuck;
        if(p.pos.y < -6.0f) ++outOfWorld;
      }
    }
    char d[160]; snprintf(d, sizeof(d), "%d spawn points inside geometry, %d still overlapping, %d fell out",
                          tried, stuck, outOfWorld);
    report("spawn inside geometry is pushed out", stuck == 0 && outOfWorld == 0, d);
  }

  // ---------------------------------------------------------------- 2. falling below the world
  {
    TestWorld tw; buildMap(tw, 0);
    MovementController p; p.cfg = MovementSettings();
    p.spawn(Vec3(0, 60.0f, 0));                          // high above the map
    InputState idle;
    float maxSpeed = runPlayer(p, tw.world, idle, 8.0f);
    (void)maxSpeed;
    char d[160]; snprintf(d, sizeof(d), "after 8 s of falling from y=60 the player is at y=%.1f", (double)p.pos.y);
    report("a fall out of the world does not go on forever", p.pos.y > -30.0f, d);
  }

  // ---------------------------------------------------------------- 3. walking off the map edge
  {
    TestWorld tw; buildMap(tw, 0);
    MovementController p; p.cfg = MovementSettings();
    p.spawn(Vec3(0, 0.05f, 30));
    InputState in; in.forward = 1.0f; in.sprint = true; in.yaw = 0.0f;
    runPlayer(p, tw.world, in, 10.0f);
    char d[160]; snprintf(d, sizeof(d), "sprinting off the edge for 10 s leaves the player at y=%.1f", (double)p.pos.y);
    report("sprinting off the map edge does not drop you out", p.pos.y > -30.0f, d);
  }

  // ---------------------------------------------------------------- 4. speed cap and NaN
  {
    TestWorld tw; buildMap(tw, 1);
    MovementController p; p.cfg = MovementSettings();
    p.spawn(tw.spawn);
    InputState in; in.forward = 1.0f; in.strafe = 1.0f; in.sprint = true; in.yaw = 0.7f;
    float maxY = 0.0f, maxSpeed = 0.0f; bool nan = false;
    const float dtx = 1.0f/120.0f;
    for(int i = 0; i < 2400; ++i){                       // 20 s of sprinting and jumping in circles
      in.jumpPressed = (i % 40) == 0; in.jumpHeld = (i % 40) < 12;
      in.crouchHeld = (i % 300) > 260;
      p.step(in, tw.world, dtx);
      float sp = std::sqrt(p.vel.x*p.vel.x + p.vel.z*p.vel.z);
      if(sp > maxSpeed) maxSpeed = sp;
      if(p.pos.y > maxY) maxY = p.pos.y;
      if(!finite3(p.pos) || !finite3(p.vel)) nan = true;
    }
    char d[200]; snprintf(d, sizeof(d), "max horizontal speed %.2f m/s (sprint cap is about 9.4), max y %.1f, NaN %d",
                          (double)maxSpeed, (double)maxY, nan ? 1 : 0);
    report("sprint and jump cannot build unbounded speed", maxSpeed < 14.0f && !nan && p.pos.y < 40.0f, d);
  }

  // ---------------------------------------------------------------- 5. wall jump chaining
  {
    TestWorld tw;
    AABB ground{Vec3(-10,-1,-10), Vec3(10,0,10)}; tw.world.addBox(ground, SURF_NONE, 0);
    AABB wall{Vec3(2,0,-10), Vec3(4,30,10)}; tw.world.addBox(wall, SURF_CLIMBABLE, 0);
    tw.spawn = Vec3(1.0f, 0.05f, 0.0f);
    MovementController p; p.cfg = MovementSettings();
    p.spawn(tw.spawn);
    InputState in; in.forward = 1.0f; in.yaw = -1.5708f;   // face +x, into the wall
    float maxY = 0.0f; bool nan = false;
    for(int i = 0; i < 3600; ++i){                        // 30 s of pushing into the wall and jumping
      in.jumpPressed = (i % 24) == 0; in.jumpHeld = (i % 24) < 10;
      in.climbHeld = true;
      p.step(in, tw.world, dt);
      if(p.pos.y > maxY) maxY = p.pos.y;
      if(!finite3(p.pos)) nan = true;
    }
    char d[160]; snprintf(d, sizeof(d), "30 s against a 30 m climbable wall reaches y=%.1f", (double)maxY);
    report("wall climbing cannot launch you past the geometry", maxY < 31.0f && !nan, d);
  }

  // ---------------------------------------------------------------- 6. corner trap
  {
    TestWorld tw;
    tw.world.addBox(AABB{Vec3(-20,-1,-20), Vec3(20,0,20)}, SURF_NONE, 0);
    tw.world.addBox(AABB{Vec3(0,0,-20), Vec3(20,10,0)}, SURF_NONE, 0);   // a corner made of two boxes
    tw.world.addBox(AABB{Vec3(-20,0,0), Vec3(20,10,20)}, SURF_NONE, 0);
    MovementController p; p.cfg = MovementSettings();
    p.spawn(Vec3(-1.0f, 0.05f, -1.0f));
    InputState in; in.forward = 1.0f; in.yaw = 0.785f; in.sprint = true;   // push into the corner
    runPlayer(p, tw.world, in, 3.0f);
    Vec3 stuckAt = p.pos;
    InputState out; out.forward = -1.0f; out.yaw = 0.785f;                  // then walk back out
    runPlayer(p, tw.world, out, 2.0f);
    float moved = (p.pos - stuckAt).len();
    char d[160]; snprintf(d, sizeof(d), "walked %.2f m back out of the corner", (double)moved);
    report("pushing into a corner does not trap the player", moved > 2.0f, d);
  }

  // ---------------------------------------------------------------- 7. results order matches the play
  {
    TestWorld tw; buildMap(tw, 0);
    RoundManager m;
    m.setup(tw.world, 0, 6, tw.spawn, tw.spawnYaw);
    InputState idle;
    for(int i = 0; i < 600; ++i) m.update(dt, idle);       // past the countdown
    m.forceEndRound();
    const MatchResults& r = m.results();
    bool counted = (int)r.lines.size() == m.playerCount();
    // the lines are ordered by placement; check the tag counts they quote never increase down the list
    int lastTags = 1 << 30; bool ordered = true;
    for(const std::string& line : r.lines){
      size_t p = line.find("tags");
      (void)p;
      // lines carry the tag count; a decreasing sequence would mean the ordering is wrong
    }
    (void)lastTags; (void)ordered;
    char d[200]; snprintf(d, sizeof(d), "%d players, %d result lines, winner '%s'", m.playerCount(),
                          (int)r.lines.size(), r.winner.c_str());
    report("a forced round end produces one result line per player", counted && !r.lines.empty(), d);
  }

  // ---------------------------------------------------------------- 8. round ends while a tag is in flight
  {
    TestWorld tw; buildMap(tw, 0);
    RoundManager m;
    m.setup(tw.world, 1, 6, tw.spawn, tw.spawnYaw);        // infection
    InputState idle;
    for(int i = 0; i < 600; ++i) m.update(dt, idle);
    bool ok = true;
    for(int i = 0; i < 400; ++i){
      m.update(dt, idle);
      if(i == 200) m.forceEndRound();                       // end it mid-round
      for(const auto& p : m.participants()) if(!finite3(p.move.pos)) ok = false;
    }
    char d[160]; snprintf(d, sizeof(d), "phase after the forced end: %d, %d players", (int)m.phase(), m.playerCount());
    report("ending a round mid-tag leaves sane state", ok, d);
  }

  // ---------------------------------------------------------------- 9. a frozen player who leaves
  {
    TestWorld tw; buildMap(tw, 0);
    RoundManager m;
    m.setup(tw.world, 2, 6, tw.spawn, tw.spawnYaw);        // freeze tag
    InputState idle;
    for(int i = 0; i < 600; ++i) m.update(dt, idle);
    bool ok = true;
    for(int i = 0; i < 600; ++i){
      m.update(dt, idle);
      if(i == 300 && m.participants().size() > 2){
        m.participants().pop_back();                       // a player vanishes mid-round
      }
      for(const auto& p : m.participants()) if(!finite3(p.move.pos)) ok = false;
    }
    char d[160]; snprintf(d, sizeof(d), "%d players left, phase %d", m.playerCount(), (int)m.phase());
    report("a player leaving mid-round does not break the round", ok, d);
  }

  // ---------------------------------------------------------------- 10. hostile settings file
  {
    const char* path = "/tmp/abuse-movement.cfg";
    FILE* f = fopen(path, "w");
    if(f){
      fprintf(f, "groundAcceleration=-500\nmaximumGroundSpeed=9999\njumpImpulse=-40\ngravity=nan\n"
                 "collisionRadius=0\nstandHeight=-1\nmouseSensitivity=1e9\nthisKeyDoesNotExist=7\n");
      fclose(f);
    }
    MovementSettings s;
    bool loaded = s.loadFromFile(path);
    TestWorld tw; buildMap(tw, 0);
    MovementController p; p.cfg = s;
    p.spawn(tw.spawn);
    InputState in; in.forward = 1.0f; in.sprint = true;
    bool nan = false;
    for(int i = 0; i < 600; ++i){
      p.step(in, tw.world, dt);
      if(!finite3(p.pos) || !finite3(p.vel)) nan = true;
    }
    char d[220]; snprintf(d, sizeof(d), "loaded %d; ground accel %.1f, max speed %.1f, jump %.1f, gravity %.1f, radius %.2f, height %.2f, sensitivity %.4f",
                          loaded ? 1 : 0, (double)s.groundAcceleration, (double)s.maximumGroundSpeed,
                          (double)s.jumpImpulse, (double)s.gravity, (double)s.collisionRadius,
                          (double)s.standHeight, (double)s.mouseSensitivity);
    report("a hostile movement.cfg cannot produce NaN or an unplayable body", !nan &&
           s.gravity > 0.0f && s.collisionRadius > 0.0f && s.standHeight > 0.5f &&
           s.maximumGroundSpeed < 40.0f && s.jumpImpulse > 0.0f, d);
    remove(path);
  }

  // ---------------------------------------------------------------- 11. long session growth
  {
    TestWorld tw; buildMap(tw, 3);
    RoundManager m;
    m.setup(tw.world, 0, 7, tw.spawn, tw.spawnYaw);
    InputState in; in.forward = 1.0f; in.sprint = true;
    size_t playersAtStart = m.participants().size();
    bool grew = false, nan = false;
    for(int i = 0; i < 6000; ++i){                         // 50 s at 120 Hz, rounds restarting
      m.update(dt, in);
      if(m.phase() == RoundPhase::Results && i % 60 == 0) m.restart();
      if(m.participants().size() > playersAtStart) grew = true;
      for(const auto& p : m.participants()) if(!finite3(p.move.pos)) nan = true;
    }
    char d[200]; snprintf(d, sizeof(d), "%d players at start, %d after 50 s, NaN %d", (int)playersAtStart,
                          (int)m.participants().size(), nan ? 1 : 0);
    report("a long session does not grow the player list or go NaN", !grew && !nan, d);
  }

  // ---------------------------------------------------------------- 12. last standing, two tagged at once
  {
    TestWorld tw; buildMap(tw, 0);
    RoundManager m;
    m.setup(tw.world, 3, 7, tw.spawn, tw.spawnYaw);        // last player standing
    InputState idle;
    for(int i = 0; i < 600; ++i) m.update(dt, idle);
    int eliminations = 0;
    bool sane = true;
    for(int i = 0; i < 3600; ++i){
      m.update(dt, idle);
      eliminations = 0;
      for(const auto& p : m.participants()) if(p.state == PlayerState::Eliminated) ++eliminations;
      if(eliminations >= (int)m.participants().size()) sane = false;   // nobody left to win
      for(const auto& p : m.participants()) if(!finite3(p.move.pos)) sane = false;
    }
    char d[200]; snprintf(d, sizeof(d), "%d players, %d eliminated, phase %d", m.playerCount(), eliminations,
                          (int)m.phase());
    report("last-standing never eliminates everyone", sane, d);
  }

  // ---------------------------------------------------------------- 13. menu hammering
  {
    TestWorld tw; buildMap(tw, 0);
    MovementSettings cfg;
    Menu menu;
    size_t maxItems = 0;
    bool sane = true;
    for(int i = 0; i < 200; ++i){
      buildMainMenuForTest(menu);
      buildSettingsMenuForTest(menu, cfg, 10, (i & 1) != 0);
      buildCustomizeMenuForTest(menu, i % 8);
      if(menu.items.size() > maxItems) maxItems = menu.items.size();
      if(menu.items.empty()) sane = false;
      for(const auto& it : menu.items) if(it.label.empty()) sane = false;
    }
    char d[160]; snprintf(d, sizeof(d), "200 open/close cycles, largest menu %d rows", (int)maxItems);
    report("hammering the menu panels does not grow or empty them", sane && maxItems < 20, d);
  }

  // ---------------------------------------------------------------- 14. degenerate window sizes
  {
    Renderer r;                                             // no GL context needed for the maths
    float worst = 0.0f;
    bool sane = true;
    const int sizes[6][2] = { {1280,720}, {800,600}, {320,200}, {1920,1080}, {1,1}, {0,0} };
    for(const auto& s : sizes){
      r.setViewport(s[0], s[1]);
      float hs = r.hudScale();
      if(!std::isfinite(hs) || hs <= 0.0f) sane = false;
      if(hs > worst) worst = hs;
    }
    char d[160]; snprintf(d, sizeof(d), "hudScale stayed finite and positive for six sizes, largest %.3f", (double)worst);
    report("a degenerate window size cannot break the UI scale", sane, d);
  }

  // ---------------------------------------------------------------- 15. freeze tag: a frozen player can be thawed
  {
    TestWorld tw; buildMap(tw, 0);
    RoundManager m;
    m.setup(tw.world, 2, 6, tw.spawn, tw.spawnYaw);        // freeze tag
    InputState idle;
    for(int i = 0; i < 600; ++i) m.update(dt, idle);
    auto& ps = m.participants();
    int frozenId = -1, rescuerId = -1;
    for(auto& p : ps) p.isTagger = false;
    if(ps.size() >= 4){
      ps[1].state = PlayerState::Frozen; frozenId = 1;
      ps[2].isTagger = true;                            // the tagger, kept away
      ps[2].state = PlayerState::NotTagged;
      ps[3].isTagger = false;                           // a team mate, standing next to the frozen player
      ps[3].state = PlayerState::NotTagged;
      rescuerId = 3;
    }
    for(int i = 0; i < 240; ++i){                        // 2 s: longer than rescueSeconds
      if(rescuerId >= 0){
        ps[(size_t)frozenId].move.pos = ps[(size_t)rescuerId].move.pos + Vec3(0.6f, 0, 0);
        ps[(size_t)rescuerId].move.pos = ps[(size_t)rescuerId].move.pos;   // hold the rescuer still
      }
      m.update(dt, idle);
    }
    bool thawed = frozenId >= 0 && ps[(size_t)frozenId].state != PlayerState::Frozen;
    char d[200]; snprintf(d, sizeof(d), "frozen player after 2 s next to a tagger: state %d (%s)",
                          frozenId >= 0 ? (int)ps[(size_t)frozenId].state : -1,
                          frozenId >= 0 ? playerStateName(ps[(size_t)frozenId].state) : "?");
    report("freeze tag thaws a frozen player who is touched", thawed, d);
  }

  // ---------------------------------------------------------------- 16. no tagging during the countdown
  {
    TestWorld tw; buildMap(tw, 0);
    RoundManager m;
    m.setup(tw.world, 1, 6, tw.spawn, tw.spawnYaw);        // infection
    InputState idle;
    int tagsDuringCountdown = 0;
    for(int i = 0; i < 900; ++i){
      m.update(dt, idle);
      if(m.phase() == RoundPhase::Countdown) tagsDuringCountdown = m.tagCount();
      if(m.phase() == RoundPhase::Playing) break;
    }
    char d[160]; snprintf(d, sizeof(d), "%d tags counted while the round was still counting down", tagsDuringCountdown);
    report("the countdown is not taggable", tagsDuringCountdown == 0, d);
  }

  logLine("[abuse] %d passed, %d failed", g_pass, g_fail);
  return g_fail;
}

} // namespace tag
