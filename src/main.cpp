#include "core/log.h"
#include "core/math.h"
#include "platform/platform.h"
#include "render/gl_api.h"
#include "render/renderer.h"
#include "physics/world.h"
#include "player/movement.h"
#include "player/camera.h"
#include "player/hands.h"
#include "player/body.h"
#include "game/testworld.h"
#include "game/match.h"
#include "net/net.h"
#include "game/render_helpers.h"
#include "tests/selftest.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <functional>
#include <string>

using namespace tag;

struct AppConfig {
  int width = 1280, height = 720;
  bool demo = false;
  bool selftest = false;
  bool fullscreen = false;
  float duration = 0.0f;
  const char* shotDir = nullptr;
  const char* logPath = "tag-game-log.txt";
  const char* cfgPath = "movement.cfg";
  int modeIndex = 0;
  int botCount = 4;              // a match is never empty: four bots by default
  float smokeSeconds = 0.0f;     // headless "load with no flags" check: step, log, shoot, quit
  bool smokeThird = false;
  bool smokeCorner = false;
  bool labels = true;
  // ---- multiplayer ----
  bool netHost = false;
  bool netJoin = false;
  const char* netAddr = "127.0.0.1";
  int  netPort = 7777;
  const char* netName = "PLAYER";
  bool netTest = false;
  float netTestSeconds = 16.0f;
  bool netTestQuit = false;
  int  netBots = 2;
};

static const float FIXED_DT = 1.0f / 120.0f;
static Platform* g_glPlatform = nullptr;
static void* platformProc(const char* name){ return g_glPlatform ? g_glPlatform->glProc(name) : nullptr; }

// ---------------------------------------------------------------- app state
struct App {
  Platform* plat = nullptr;
  net::NetServer server;
  net::NetClient client;
  net::NetMode netMode = net::NetMode::Offline;
  float netClock = 0.0f;
  float nextSnapshotAt = 0.0f;
  int   myId = -1;
  int   lastTagCount = 0;
  RoundPhase lastPhase = RoundPhase::Idle;
  std::vector<std::pair<int,float>> netPhase;      // remote walk phase, advanced from movement
  std::vector<std::pair<int,Vec3>> netPrevPos;

  Renderer renderer;
  TestWorld tw;
  Mesh worldMesh;
  MovementController player;
  CameraController cam;
  HandController hands;
  RoundManager match;
  bool showDebug = true;
  bool showHelp = true;
  bool chaseCam = false;
  bool labels = true;
  std::vector<Mesh> bodyFallback;          // box figure per participant, drawn through the world path
  std::vector<Vec3> bodyFallbackColor;
  float walkPhase = 0.0f;
  double fpsTimer = 0.0;
  int frames = 0;
  float fps = 0.0f;
  double startTime = 0.0;
};

static void drawArms(App& app, std::vector<SceneVertex>& out){
  if(app.cam.mode == CameraMode::ThirdPerson) return;   // the body owns the arms in third person
  Vec3 eye = app.cam.eye;
  Vec3 f = app.cam.forward();
  Vec3 r = app.cam.right();
  Vec3 up(0.0f, 1.0f, 0.0f);
  float bob = std::sin(app.cam.yaw*0.0f);
  (void)bob;
  for(int i=0;i<2;i++){
    float side = (i==0)? 1.0f : -1.0f;
    Vec3 shoulder = eye - f*0.10f + r*(side*0.17f) + up*(-0.46f);
    Vec3 handPos = app.hands.hands[i].pos;
    Vec3 col = app.hands.hands[i].contact ? Vec3(0.85f,0.72f,0.55f) : Vec3(0.78f,0.62f,0.48f);
    pushOrientedBox(out, shoulder, handPos, 0.024f, col);
    // hand block
    AABB hb{Vec3(handPos.x-0.048f, handPos.y-0.048f, handPos.z-0.048f),
            Vec3(handPos.x+0.048f, handPos.y+0.048f, handPos.z+0.048f)};
    pushBox(out, hb, Vec3(0.88f,0.75f,0.58f));
  }
}

// ------------------------------------------------------------ remote player markers
static Vec3 stateColor(const Participant& p){
  if(p.state == PlayerState::Eliminated) return Vec3(0.58f,0.58f,0.62f);
  if(p.state == PlayerState::Frozen)     return Vec3(0.45f,0.85f,1.00f);
  if(p.isTagger)                         return Vec3(1.00f,0.20f,0.15f);
  if(p.state == PlayerState::Tagged)     return Vec3(1.00f,0.55f,0.10f);
  return Vec3(0.40f,0.95f,0.55f);
}

static void pushColTri(std::vector<SceneVertex>& out, Vec3 a, Vec3 b, Vec3 c, Vec3 col){
  Vec3 n = (b-a).cross(c-a);
  float len = n.len();
  n = (len > 1e-6f) ? n/len : Vec3(0,1,0);
  SceneVertex v; v.nx=n.x; v.ny=n.y; v.nz=n.z; v.r=col.x; v.g=col.y; v.b=col.z;
  v.px=a.x; v.py=a.y; v.pz=a.z; out.push_back(v);
  v.px=b.x; v.py=b.y; v.pz=b.z; out.push_back(v);
  v.px=c.x; v.py=c.y; v.pz=c.z; out.push_back(v);
}

// A small pyramid floating over every remote player, coloured by state. Four triangles, no
// text, no billboarding maths, so it costs almost nothing on a GT 210.
static void pushMarker(std::vector<SceneVertex>& out, Vec3 base, Vec3 col, float scale){
  Vec3 apex = base + Vec3(0.0f, 0.34f*scale, 0.0f);
  Vec3 c0 = base + Vec3( 0.15f*scale, 0.0f,  0.15f*scale);
  Vec3 c1 = base + Vec3(-0.15f*scale, 0.0f,  0.15f*scale);
  Vec3 c2 = base + Vec3(-0.15f*scale, 0.0f, -0.15f*scale);
  Vec3 c3 = base + Vec3( 0.15f*scale, 0.0f, -0.15f*scale);
  pushColTri(out, c0,c1,apex, col);
  pushColTri(out, c1,c2,apex, col);
  pushColTri(out, c2,c3,apex, col);
  pushColTri(out, c3,c0,apex, col);
}

// Your own body is drawn in third person unless the camera is genuinely inside it. A short
// boom is not a reason to hide it: the camera slides to the shoulder instead (camera.cpp).
static bool shouldDrawBody(const App& app, const Participant& p){
  if(!p.isLocal) return true;
  if(app.cam.mode == CameraMode::FirstPerson) return false;   // first person shows the arms
  Vec3 chest(p.move.pos.x, p.move.pos.y + p.move.height*0.62f, p.move.pos.z);
  return (app.cam.eye - chest).len() >= app.player.cfg.bodyHideRadius;
}

static void drawHud(App& app){
  Renderer& r = app.renderer;
  float s = r.hudScale();
  float x = 14.0f*s, y = 12.0f*s;
  float lineH = 11.0f*s;
  const MovementController& p = app.player;
  char buf[256];

  r.beginHud();
  // translucent panel behind the readout
  r.drawRect(x-8*s, y-6*s, 470*s, 150*s, Vec3(0.04f,0.05f,0.07f), 0.55f);

  Vec3 white(0.92f,0.95f,0.98f), dim(0.62f,0.68f,0.75f), accent(0.55f,0.85f,0.70f);
  RoundManager& m = app.match;
  const char* modeName = m.mode() ? m.mode()->name() : "-";
  Participant* me = m.local();
  snprintf(buf, sizeof(buf), "YOU %-11s  TAGS %d  TAGGED %d  PLAYERS %d", me ? playerStateName(me->state) : "-",
           me ? me->tagsMade : 0, me ? me->timesTagged : 0, (int)m.participants().size());
  r.drawText(x, y, s, white, 1.0f, buf); y += lineH*1.35f;
  char tb[96]; snprintf(tb, sizeof(tb), "MODE %s   TIME LEFT %5.1f", modeName, (double)m.timeLeft());
  r.drawText(x, y, s, accent, 1.0f, tb); y += lineH;
  if(app.netMode != net::NetMode::Offline){
    char nb[160];
    if(app.netMode == net::NetMode::Host)
      snprintf(nb, sizeof(nb), "HOST UDP 7777  HUMANS %d  PEERS %d  RTT %.0f ms  SNAP %d",
               app.server.playerCount(), app.server.peerCount(), (double)app.server.averageRttMs(), app.server.snapshotsSent());
    else
      snprintf(nb, sizeof(nb), "NET %s  ID %d  RTT %.0f ms  SNAP %.0f/s  %.0f B/s  ERR %.2f m",
               app.client.statusText(), app.client.myId(), (double)app.client.rttMs(),
               (double)app.client.snapshotRate(), (double)app.client.bytesPerSec(), (double)app.client.correctionAverage());
    r.drawText(x, y, s, app.netMode == net::NetMode::Host ? Vec3(0.55f,0.85f,0.70f) : Vec3(0.75f,0.80f,0.95f), 1.0f, nb);
    y += lineH;
  }
  int bots = 0; for(const Participant& p : m.participants()) if(p.isBot) ++bots;
  snprintf(buf, sizeof(buf), "BOTS %d   B +BOT   N -BOT   R RESTART", bots);
  r.drawText(x, y, s, dim, 1.0f, buf); y += lineH;
  std::string st = m.mode() ? m.mode()->statusText(m.participants()) : std::string();
  snprintf(buf, sizeof(buf), "%s", st.c_str());
  r.drawText(x, y, s, Vec3(1.0f,0.85f,0.45f), 1.0f, buf); y += lineH;
  if(m.phase() == RoundPhase::Countdown){
    r.drawText(x, y, s, accent, 1.0f, "GET READY"); y += lineH;
  } else if(m.phase() == RoundPhase::Results){
    snprintf(buf, sizeof(buf), "%s", m.results().winner.c_str());
    r.drawText(x, y, s, Vec3(1.0f,0.95f,0.55f), 1.0f, buf); y += lineH;
    snprintf(buf, sizeof(buf), "DURATION %.1fs   TAGS %d", (double)m.results().duration, m.results().tagCount);
    r.drawText(x, y, s, white, 1.0f, buf); y += lineH;
    for(const std::string& l : m.results().lines){ r.drawText(x, y, s*0.95f, white, 1.0f, l.c_str()); y += lineH*0.95f; }
  } else { y += lineH; }
  y += lineH*0.4f;

  snprintf(buf, sizeof(buf), "STATE %-9s  SPEED %4.2f m/s  HEIGHT %4.2f m", moveStateName(p.state), (double)p.tel.speed, (double)p.height);
  r.drawText(x, y, s, white, 1.0f, buf); y += lineH;

  snprintf(buf, sizeof(buf), "GROUND %-3s  COYOTE %-3s  BUFFER %-3s  AIR %4.2fs",
           p.grounded?"YES":"NO", p.tel.coyoteActive?"YES":"NO", p.tel.jumpBufferActive?"YES":"NO", (double)p.tel.airTime);
  r.drawText(x, y, s, dim, 1.0f, buf); y += lineH;

  if(p.wall.contact){
    snprintf(buf, sizeof(buf), "WALL n(%5.2f %5.2f %5.2f) dist %4.2f %s", (double)p.wall.normal.x, (double)p.wall.normal.y,
             (double)p.wall.normal.z, (double)p.wall.dist, (p.wall.surface & SURF_CLIMBABLE) ? "CLIMBABLE" : "");
  } else {
    snprintf(buf, sizeof(buf), "WALL none");
  }
  r.drawText(x, y, s, dim, 1.0f, buf); y += lineH;

  snprintf(buf, sizeof(buf), "JUMP %d  WALLJUMP %d  LEDGE %d  VAULT %d  SLIDE %d  LAND %d",
           p.tel.jumps, p.tel.wallJumps, p.tel.ledgeGrabs, p.tel.vaults, p.tel.slides, p.tel.landings);
  r.drawText(x, y, s, dim, 1.0f, buf); y += lineH;

  snprintf(buf, sizeof(buf), "POS %6.2f %6.2f   YAW %7.2f  PITCH %6.2f  INV X %s Y %s", (double)p.pos.x, (double)p.pos.z, (double)deg(app.cam.yaw), (double)deg(app.cam.pitch),
           app.player.cfg.invertMouseX?"ON":"off", app.player.cfg.invertMouseY?"ON":"off");
  r.drawText(x, y, s, dim, 1.0f, buf); y += lineH;

  snprintf(buf, sizeof(buf), "HANDS %s/%s   FPS %5.1f   %dx%d", app.hands.hands[0].contact?"CONTACT":"free",
           app.hands.hands[1].contact?"CONTACT":"free", (double)app.fps, r.width(), r.height());
  r.drawText(x, y, s, dim, 1.0f, buf); y += lineH;

  if(app.showHelp){
    snprintf(buf, sizeof(buf), "WASD move  SPACE jump  SHIFT sprint  CTRL crouch/slide  ALT wallclimb  E hand-push  R respawn");
    r.drawText(x, y + lineH*0.4f, s*0.9f, Vec3(0.55f,0.58f,0.62f), 1.0f, buf);
    snprintf(buf, sizeof(buf), "F1 debug  F2 hand propulsion  F5 reload movement.cfg  F12 screenshot  ESC quit");
    r.drawText(x, y + lineH*1.4f, s*0.9f, Vec3(0.55f,0.58f,0.62f), 1.0f, buf);
  }

  snprintf(buf, sizeof(buf), "1 CLASSIC  2 INFECTION  3 FREEZE  4 LAST STANDING   B +BOT  N -BOT  R RESTART  V CAMERA");
  r.drawText(x, (float)r.height() - 16.0f*s, s*0.9f, Vec3(0.75f,0.78f,0.82f), 1.0f, buf);
  // always on screen, whatever the debug toggle says: nobody should have to guess the controls
  snprintf(buf, sizeof(buf), "WASD MOVE   SPACE JUMP   SHIFT SPRINT   CTRL SLIDE   ALT WALLCLIMB   V CAMERA   F1 DEBUG   F5 RELOAD CFG   ESC QUIT");
  r.drawText(x, (float)r.height() - 28.0f*s, s*0.9f, Vec3(0.62f,0.66f,0.72f), 1.0f, buf);

  // crosshair
  float cx = r.width()*0.5f, cy = r.height()*0.5f;
  r.drawRect(cx-1.0f, cy-7.0f, 2.0f, 14.0f, Vec3(1,1,1), 0.75f);
  r.drawRect(cx-7.0f, cy-1.0f, 14.0f, 2.0f, Vec3(1,1,1), 0.75f);

  // ---- name and state over every remote player ----
  // Cheap: a handful of glyph quads per player, projected from the camera basis, no
  // per-frame allocation beyond the string the HUD already builds.
  if(app.labels){
    float aspect = (float)r.width() / (float)(r.height()? r.height() : 1);
    Vec3 f = app.cam.forward(), rt = app.cam.right();
    Vec3 upv = rt.cross(f).norm();
    float tf = std::tan(rad(app.cam.fov) * 0.5f);
    float W = (float)r.width(), H = (float)r.height();
    struct LabelRect { float x0,y0,x1,y1; };
    std::vector<LabelRect> placed;
    for(const Participant& p : app.match.participants()){
      if(p.isLocal) continue;
      Vec3 head(p.move.pos.x, p.move.pos.y + p.move.height + 0.95f, p.move.pos.z);
      Vec3 rel = head - app.cam.eye;
      float depth = rel.dot(f);
      if(depth < 0.8f || depth > 70.0f) continue;
      float nx = rel.dot(rt) / (depth * tf * aspect);
      float ny = rel.dot(upv) / (depth * tf);
      if(nx < -1.05f || nx > 1.05f || ny < -1.2f || ny > 1.2f) continue;
      float sx = (0.5f + 0.5f*nx) * W;
      float sy = (0.5f - 0.5f*ny) * H;
      Vec3 col = stateColor(p);
      float tw = r.textWidth(p.name.c_str(), s*1.05f);
      // skip a label that would land on top of one already drawn, so a cluster of bots stays readable
      LabelRect lr{ sx - tw*0.5f - 2.0f, sy - 2.0f, sx + tw*0.5f + 2.0f, sy + 20.0f*s };
      bool overlaps = false;
      for(const LabelRect& o : placed){
        if(lr.x0 < o.x1 && lr.x1 > o.x0 && lr.y0 < o.y1 && lr.y1 > o.y0){ overlaps = true; break; }
      }
      if(overlaps) continue;
      placed.push_back(lr);
      r.drawText(sx - tw*0.5f, sy, s*1.05f, col, 1.0f, p.name.c_str());
      const char* st = p.isTagger ? "TAGGER" : playerStateName(p.state);
      float sw = r.textWidth(st, s*0.8f);
      r.drawText(sx - sw*0.5f, sy + 9.0f*s, s*0.8f, col, 0.9f, st);
    }
  }
  r.endHud();
}

static void buildDebugLines(App& app, std::vector<SceneVertex>& out);
// The colour a character is drawn in: tagger hot red, frozen light blue, eliminated grey.
static Vec3 bodyShirt(const Participant& p){
  if(p.isTagger) return Vec3(1.00f, 0.22f, 0.16f);
  if(p.state == PlayerState::Eliminated) return Vec3(0.42f, 0.42f, 0.45f);
  if(p.state == PlayerState::Frozen) return Vec3(0.55f, 0.80f, 0.95f);
  return p.shirt;
}

static Mat4 translateRotY(Vec3 t, float yaw){
  Mat4 r; float c = std::cos(yaw), s = std::sin(yaw);
  r.m[0]=c; r.m[2]=-s; r.m[8]=s; r.m[10]=c;
  r.m[12]=t.x; r.m[13]=t.y; r.m[14]=t.z;
  return r;
}

static void ensureBodyFallback(App& app){
  const auto& ps = app.match.participants();
  if(app.bodyFallback.size() < ps.size()){
    app.bodyFallback.resize(ps.size());
    app.bodyFallbackColor.resize(ps.size(), Vec3(-1,-1,-1));
  }
  for(size_t i=0;i<ps.size();++i){
    Vec3 shirt = bodyShirt(ps[i]);
    const Vec3& have = app.bodyFallbackColor[i];
    if(app.bodyFallback[i].count == 0 || have.x != shirt.x || have.y != shirt.y || have.z != shirt.z){
      if(app.bodyFallback[i].vao) app.renderer.destroyMesh(app.bodyFallback[i]);
      std::vector<SceneVertex> v;
      buildBoxBody(v, shirt);
      app.bodyFallback[i] = app.renderer.createMesh(v);
      app.bodyFallbackColor[i] = shirt;
    }
  }
}

static void writeGlDiagnostics(App& app, const AppConfig& cfg){
  std::string dir = ".";
  if(cfg.logPath){
    std::string p(cfg.logPath);
    size_t slash = p.find_last_of("/\\");
    if(slash != std::string::npos) dir = p.substr(0, slash);
  }
  std::string path = dir + "/gl-diagnostics.txt";
  if(app.renderer.writeDiagnostics(path.c_str(), app.worldMesh))
    logLine("[GL] diagnostics written to %s", path.c_str());
  else
    logLine("[GL] could not write %s", path.c_str());
}

// ------------------------------------------------------------ multiplayer glue
// The client keeps no simulation of other players. Each snapshot rebuilds a display copy of the
// match: the host's numbers for everything except the local player, whose position comes from
// local prediction, and the other humans, whose positions are interpolated between snapshots.
static void netMirrorFromSnapshot(App& app, float dt){
  const net::Snapshot& s = app.client.latest();
  RoundManager& m = app.match;
  m.resetMirror();
  m.setDisplayMode((int)s.modeIndex);
  m.setDisplayState((RoundPhase)s.phase, s.timeLeft, s.elapsed);
  m.setDisplayTagCount((int)s.tagCount);
  std::vector<Participant>& ps = m.participants();
  for(const auto& sp : s.players){
    bool isMe = ((int)sp.id == app.client.myId());
    Participant p;
    p.id = (int)sp.id;
    p.isLocal = isMe;
    p.isBot = (sp.flags & 4) != 0;
    p.isRemote = !isMe && !p.isBot;
    p.name = sp.name;
    p.shirt = net::shirtForIndex((int)sp.shirt);
    p.state = (PlayerState)sp.state;
    p.isTagger = (sp.flags & 1) != 0;
    p.infected = (sp.flags & 2) != 0;
    p.tagsMade = (int)sp.tagsMade;
    p.timesTagged = (int)sp.timesTagged;
    Vec3 pos = sp.pos;
    float yaw = sp.yaw;
    if(isMe){
      pos = app.player.pos;                    // local prediction owns our own body
      yaw = app.cam.yaw;
    } else {
      app.client.sampleRemote((int)sp.id, pos, yaw);
    }
    p.move.spawn(pos);
    p.move.pos = pos;
    p.move.height = app.player.height;
    p.aiYaw = yaw;
    // walk animation from the distance the remote player actually covered
    float phase = 0.0f, prevSpeed = 0.0f;
    Vec3 prev = pos;
    bool had = false;
    for(auto& e : app.netPrevPos) if(e.first == (int)sp.id){ prev = e.second; had = true; break; }
    if(had && dt > 1e-5f) prevSpeed = (pos - prev).len() / dt;
    for(auto& e : app.netPhase) if(e.first == (int)sp.id){ phase = e.second; break; }
    phase += prevSpeed * dt * 2.2f;
    bool stored = false;
    for(auto& e : app.netPhase) if(e.first == (int)sp.id){ e.second = phase; stored = true; break; }
    if(!stored) app.netPhase.push_back(std::make_pair((int)sp.id, phase));
    bool storedPos = false;
    for(auto& e : app.netPrevPos) if(e.first == (int)sp.id){ e.second = pos; storedPos = true; break; }
    if(!storedPos) app.netPrevPos.push_back(std::make_pair((int)sp.id, pos));
    p.walkPhase = phase;
    ps.push_back(p);
  }
  // the local player is always first: local() and the camera read players_[0]
  for(size_t i=1;i<ps.size();++i){
    if(ps[i].isLocal){ std::swap(ps[0], ps[i]); break; }
  }
}

// Local prediction with a smoothed correction. The host owns the truth; a small difference is
// eased away over a few frames, and only a real desync snaps.
static void netPredictLocal(App& app, const InputState& in, float dt){
  app.player.step(in, app.tw.world, dt);
  const net::Snapshot& s = app.client.latest();
  for(const auto& sp : s.players){
    if((int)sp.id != app.client.myId()) continue;
    Vec3 err = sp.pos - app.player.pos;
    float d = err.len();
    app.client.noteCorrection(d);
    if(d > 2.0f){
      app.player.pos = sp.pos;
      app.player.vel = Vec3(0,0,0);
    } else if(d > 0.001f){
      app.player.pos = app.player.pos + err * 0.18f;
    }
    break;
  }
}

static void netLogStats(App& app, float now, const char* tag){
  if(app.netMode == net::NetMode::Host){
    logLine("[netstat] %s t=%.1f peers %d humans %d snapshots_sent %d rtt %.0f ms snap_bytes %.0f last '%s'",
            tag, (double)now, app.server.peerCount(), app.server.playerCount(), app.server.snapshotsSent(),
            (double)app.server.averageRttMs(), (double)app.server.lastSnapshotBytes(), app.server.lastEvent());
  } else if(app.netMode == net::NetMode::Client){
    logLine("[netstat] %s t=%.1f state %s id %d snaps %d snap_rate %.1f/s bytes %.0f/s rtt %.0f ms correction avg %.3f m max %.3f m last '%s'",
            tag, (double)now, app.client.statusText(), app.client.myId(), app.client.snapshotsReceived(),
            (double)app.client.snapshotRate(), (double)app.client.bytesPerSec(), (double)app.client.rttMs(),
            (double)app.client.correctionAverage(), (double)app.client.correctionMax(), app.client.lastEvent());
  }
}

static void renderFrame(App& app, const std::vector<SceneVertex>& arms){
  Renderer& r = app.renderer;
  float aspect = (float)r.width() / (float)(r.height()? r.height() : 1);
  Mat4 view, proj;
  if(app.chaseCam){
    // debug chase camera: shows the player capsule against the geometry
    Vec3 back(std::sin(app.cam.yaw), 0.0f, std::cos(app.cam.yaw));
    Vec3 eye = app.player.pos - back*3.6f + Vec3(0, 1.9f, 0);
    Vec3 from = app.player.pos + Vec3(0, 1.0f, 0);
    Vec3 d = eye - from;
    float dlen = d.len();
    if(dlen > 1e-4f){
      RayHit hit;
      if(app.tw.world.raycast(from, d/dlen, dlen + 0.2f, hit)) eye = hit.point + hit.normal*0.22f;
    }
    Vec3 look = app.player.pos + Vec3(0, 0.9f, 0);
    view = Mat4::lookAt(eye, look, Vec3(0,1,0));
    proj = Mat4::perspective(rad(62.0f), aspect, 0.05f, 260.0f);
    r.beginScene(view, proj, eye, Vec3(0.45f,0.82f,0.35f).norm(), Vec3(0.55f,0.66f,0.76f), 0.0032f);
  } else {
    r.beginScene(app.cam.view(), app.cam.proj(aspect), app.cam.eye,
                 Vec3(0.45f,0.82f,0.35f).norm(), Vec3(0.55f,0.66f,0.76f), 0.0032f);
  }
  Mat4 id;
  r.drawMesh(app.worldMesh, id);
  if(!app.chaseCam) r.drawDynamicTris(arms, id);
  {
    // 1. the guaranteed body: a box figure through the world path, for every player
    ensureBodyFallback(app);
    {
      const auto& ps = app.match.participants();
      for(size_t i=0;i<ps.size();++i){
        const Participant& p = ps[i];
        if(!shouldDrawBody(app, p)) continue;
        float yaw = p.isLocal ? app.cam.yaw : p.aiYaw;
        r.drawMesh(app.bodyFallback[i], translateRotY(p.move.pos, yaw));
      }
    }
    // 2. the detailed procedural body on top of it, same rules, same frame
    std::vector<SceneVertex> body;
    for(const Participant& p : app.match.participants()){
      bool isLocal = p.isLocal;
      if(!shouldDrawBody(app, p)) continue;                                 // only when the camera is inside your own chest
      const HandController* hc = isLocal ? &app.hands : nullptr;
      float yaw = isLocal ? app.cam.yaw : p.aiYaw;
      // the tagger wears a hot colour so the chaser is obvious at a glance; an eliminated
      // player keeps their body but goes grey, so the arena never silently empties
      Vec3 shirt = bodyShirt(p);
      body.clear();
      buildPlayerBody(p.move, hc, yaw, p.walkPhase, shirt, body);
      if(!isLocal) pushMarker(body, Vec3(p.move.pos.x, p.move.pos.y + p.move.height + 0.30f, p.move.pos.z), stateColor(p), 1.0f);
      r.drawDynamicTris(body, id);
    }
  }
  if(app.showDebug){
    std::vector<SceneVertex> dbg;
    buildDebugLines(app, dbg);
    r.drawLines(dbg, id);
  }
  r.endScene();
  drawHud(app);
}

static void buildDebugLines(App& app, std::vector<SceneVertex>& out){
  out.clear();
  const MovementController& p = app.player;
  Vec3 col(1.0f,0.85f,0.2f);
  // capsule outline
  AABB cap{Vec3(p.pos.x-p.cfg.collisionRadius, p.pos.y, p.pos.z-p.cfg.collisionRadius),
           Vec3(p.pos.x+p.cfg.collisionRadius, p.pos.y+p.height, p.pos.z+p.cfg.collisionRadius)};
  pushLineBox(out, cap, Vec3(0.2f,0.9f,1.0f));
  if(p.wall.contact){
    Vec3 a = p.wall.point;
    Vec3 b = a + p.wall.normal*0.6f;
    SceneVertex v; v.nx=0;v.ny=1;v.nz=0; v.r=1;v.g=0.4f;v.b=0.2f;
    v.px=a.x;v.py=a.y;v.pz=a.z; out.push_back(v);
    v.px=b.x;v.py=b.y;v.pz=b.z; out.push_back(v);
  }
  (void)col;
}

// ------------------------------------------------------------------- demo
struct DemoRunner {
  App& app;
  const char* shotDir;
  int shotIndex = 0;

  void capture(const char* name){
    char path[512];
    snprintf(path, sizeof(path), "%s/%02d-%s.ppm", shotDir ? shotDir : ".", ++shotIndex, name);
    if(app.renderer.screenshot(path)) logLine("[demo] screenshot %s", path);
    else logLine("[demo] screenshot FAILED %s", path);
  }

  void run(const char* name, Vec3 spawn, float yaw, float duration,
           const std::function<void(float, InputState&)>& program,
           const std::vector<float>& captureTimes){
    app.player.spawn(spawn);
    app.cam.reset(app.player.eyePos(), yaw);
    app.hands.propulsionEnabled = app.player.cfg.handPropulsion;
    InputState in;
    bool prevJump = false;
    float t = 0.0f;
    size_t capIdx = 0;
    std::vector<SceneVertex> arms;
    logLine("[demo] vignette '%s' start at (%.2f %.2f %.2f) yaw %.2f", name, (double)spawn.x, (double)spawn.y, (double)spawn.z, (double)yaw);
    int steps = (int)(duration / FIXED_DT);
    for(int i=0;i<steps;i++){
      in = InputState();
      in.yaw = yaw;
      program(t, in);
      in.jumpPressed = in.jumpHeld && !prevJump;
      prevJump = in.jumpHeld;
      app.player.step(in, app.tw.world, FIXED_DT);
      app.cam.update(FIXED_DT, app.player, app.tw.world);
      app.hands.update(FIXED_DT, app.player, app.cam, app.tw.world, in, t*8.0f);
      app.hands.applyPropulsion(app.player, in, FIXED_DT);
      t += FIXED_DT;
      if(capIdx < captureTimes.size() && t >= captureTimes[capIdx]){
        arms.clear();
        drawArms(app, arms);
        renderFrame(app, arms);
        capture(name);
        capIdx++;
      }
    }
    logLine("[demo] '%s' end: pos(%.2f %.2f %.2f) state %s speed %.2f jumps %d walljumps %d ledge %d vault %d slide %d",
            name, (double)app.player.pos.x, (double)app.player.pos.y, (double)app.player.pos.z,
            moveStateName(app.player.state), (double)app.player.tel.speed, app.player.tel.jumps,
            app.player.tel.wallJumps, app.player.tel.ledgeGrabs, app.player.tel.vaults, app.player.tel.slides);
  }

  void runLookTest(){
    // first-person shots so the view direction itself is the evidence
    bool chase = app.chaseCam;
    bool dbg = app.showDebug;
    app.chaseCam = false;
    app.showDebug = false;      // no capsule wireframe in first-person shots
    app.player.spawn(Vec3(0,0.05f,-6));
    app.cam.reset(app.player.eyePos(), 0.0f);
    app.cam.invertMouseX = app.player.cfg.invertMouseX;
    app.cam.invertMouseY = app.player.cfg.invertMouseY;
    InputState idle; idle.yaw = 0.0f;
    for(int i=0;i<20;i++) app.player.step(idle, app.tw.world, FIXED_DT);
    app.cam.update(FIXED_DT, app.player, app.tw.world);
    app.hands.update(FIXED_DT, app.player, app.cam, app.tw.world, idle, 0.0f);
    auto shot=[&](const char* name){
      std::vector<SceneVertex> arms;
      drawArms(app, arms);
      renderFrame(app, arms);
      capture(name);
      logLine("[demo] look test '%s': yaw %.2f deg, pitch %.2f deg", name, (double)deg(app.cam.yaw), (double)deg(app.cam.pitch));
    };
    shot("look-forward");
    app.cam.addMouse(300.0f, 0.0f);      // a mouse moving right
    app.cam.update(FIXED_DT, app.player, app.tw.world);
    app.hands.update(FIXED_DT, app.player, app.cam, app.tw.world, idle, 0.0f);
    shot("look-mouse-right");
    app.cam.addMouse(0.0f, -160.0f);     // a mouse moving up
    app.cam.update(FIXED_DT, app.player, app.tw.world);
    app.hands.update(FIXED_DT, app.player, app.cam, app.tw.world, idle, 0.0f);
    shot("look-mouse-up");
    app.chaseCam = chase;
    app.showDebug = dbg;
  }

  void runThirdPersonTest(){
    bool chase = app.chaseCam;
    bool dbg = app.showDebug;
    app.chaseCam = false;
    app.showDebug = false;
    app.cam.mode = CameraMode::ThirdPerson;
    app.player.spawn(Vec3(0,0.05f,-6.0f));
    app.cam.reset(app.player.eyePos(), 0.0f);
    app.cam.mode = CameraMode::ThirdPerson;
    app.cam.boomDistance = app.player.cfg.boomDistance;
    app.cam.boomHeight = app.player.cfg.boomHeight;
    app.cam.boomShoulder = app.player.cfg.boomShoulder;
    app.cam.boomPadding = app.player.cfg.boomPadding;
    app.cam.shoulderTrigger = app.player.cfg.shoulderTrigger;
    app.cam.shoulderKick = app.player.cfg.shoulderKick;
    app.cam.shoulderLift = app.player.cfg.shoulderLift;
    app.cam.bodyHideRadius = app.player.cfg.bodyHideRadius;
    bool prevJump = false;
    auto shot=[&](const char* name){
      std::vector<SceneVertex> arms;
      drawArms(app, arms);
      renderFrame(app, arms);
      capture(name);
      logLine("[demo] third person '%s': boom %.2f m of %.2f m, pos(%.2f %.2f %.2f)", name,
              (double)app.cam.boomActual, (double)app.cam.boomDistance,
              (double)app.player.pos.x, (double)app.player.pos.y, (double)app.player.pos.z);
    };
    // walking, seen from behind
    for(int i=0;i<(int)(0.75f*120.0f);i++){
      float t = i/120.0f;
      InputState in; in.yaw = 0.0f;
      in.forward = 1.0f;
      in.jumpHeld = (t > 0.45f && t < 0.60f);
      in.jumpPressed = in.jumpHeld && !prevJump; prevJump = in.jumpHeld;
      app.player.step(in, app.tw.world, FIXED_DT);
      app.cam.update(FIXED_DT, app.player, app.tw.world);
      app.hands.update(FIXED_DT, app.player, app.cam, app.tw.world, in, t*8.0f);
      app.walkPhase += app.player.tel.speedH * FIXED_DT * 2.2f;
    }
    shot("third-person-run");

    // back into the wall: the boom has to pull in
    app.player.spawn(Vec3(0.0f,0.05f,29.25f));
    app.cam.reset(app.player.eyePos(), PI);
    app.cam.mode = CameraMode::ThirdPerson;
    InputState idle; idle.yaw = PI;
    for(int i=0;i<90;i++){
      app.player.step(idle, app.tw.world, FIXED_DT);
      app.cam.update(FIXED_DT, app.player, app.tw.world);
      app.hands.update(FIXED_DT, app.player, app.cam, app.tw.world, idle, 0.0f);
    }
    shot("third-person-wall");
    app.cam.mode = CameraMode::FirstPerson;
    app.chaseCam = chase;
    app.showDebug = dbg;
    runChaseShot();
  }

  // The player's own view, chasing a bot down. Proves a body you can actually run at.
  void runChaseShot(){
    bool chase = app.chaseCam, dbg = app.showDebug;
    app.chaseCam = false; app.showDebug = false;
    app.match.setup(app.tw.world, 0, 7, app.tw.spawn, app.tw.spawnYaw);
    app.cam.reset(app.tw.spawn, app.tw.spawnYaw);
    app.cam.mode = CameraMode::FirstPerson;
    InputState in;
    int shot = 0;
    float firstDist = -1.0f, lastDist = -1.0f;
    for(int i=0;i<(int)(9.0f*120.0f);i++){
      float t = i/120.0f;
      // steer at the nearest bot, so this is a chase and not a straight line
      int bestId = -1; float bestD = 1e9f;
      for(const Participant& p : app.match.participants()){
        if(p.isLocal) continue;
        float d = (p.move.pos - app.player.pos).len();
        if(d < bestD){ bestD = d; bestId = p.id; }
      }
      for(const Participant& p : app.match.participants()){
        if(p.id != bestId || p.isLocal) continue;
        Vec3 d = p.move.pos - app.player.pos;
        float want = std::atan2(d.x, d.z);
        float delta = want - app.cam.yaw;
        while(delta > PI) delta -= 2.0f*PI;
        while(delta < -PI) delta += 2.0f*PI;
        app.cam.yaw += clampf(delta, -3.0f*FIXED_DT, 3.0f*FIXED_DT);
      }
      in.yaw = app.cam.yaw;
      in.forward = 1.0f;
      in.sprint = true;
      app.match.update(FIXED_DT, in);
      if(Participant* lp = app.match.local()) app.player = lp->move;
      app.cam.update(FIXED_DT, app.player, app.tw.world);
      app.hands.update(FIXED_DT, app.player, app.cam, app.tw.world, in, t*8.0f);
      app.walkPhase += app.player.tel.speedH * FIXED_DT * 2.2f;
      if(t > 2.0f && firstDist < 0.0f) firstDist = bestD;
      // shoot only when a bot is genuinely in front of the camera, so the frame proves the chase
      Vec3 fwd = app.cam.forward();
      float dotBest = -1.0f;
      for(const Participant& p : app.match.participants()){
        if(p.isLocal) continue;
        Vec3 d = p.move.pos - app.cam.eye;
        float len = d.len();
        if(len > 1e-3f && len < 9.0f) dotBest = std::max(dotBest, (d/len).dot(fwd));
      }
      bool good = bestD < 8.0f && dotBest > 0.80f;
      if((shot == 0 && good && t > 2.5f) || (shot == 1 && good && t > 6.0f) || (shot == 1 && t > 8.6f)){
        std::vector<SceneVertex> arms;
        drawArms(app, arms);
        renderFrame(app, arms);
        char name[64]; snprintf(name, sizeof(name), "chase-%d", shot+1);
        capture(name);
        logLine("[demo] chase shot %d: nearest bot %.1f m, best dot %.2f, at %.1fs", shot+1, (double)bestD, (double)dotBest, (double)t);
        lastDist = bestD;
        ++shot;
      }
    }
    logLine("[demo] chase closed from %.1f m to %.1f m", (double)firstDist, (double)lastDist);
    app.cam.mode = CameraMode::ThirdPerson;
    app.chaseCam = chase; app.showDebug = dbg;
  }

  void runModeShots(){
    bool chase = app.chaseCam;
    bool dbg = app.showDebug;
    app.chaseCam = false;
    app.showDebug = false;
    const char* names[4] = {"classic-tag", "infection", "freeze-tag", "last-standing"};
    for(int mode=0; mode<4; ++mode){
      app.match.setup(app.tw.world, mode, 7, app.tw.spawn, app.tw.spawnYaw);
      {   // make a bot the chaser so the round shows real chasing, not an idle tagger
        auto& ps = app.match.participants();
        for(auto& p : ps){ p.isTagger = false; p.infected = false; p.state = PlayerState::NotTagged; }
        if(ps.size() > 1){ ps[1].isTagger = true; ps[1].infected = true; ps[1].state = PlayerState::Tagged; }
      }
      app.cam.reset(app.tw.spawn, app.tw.spawnYaw);
      app.cam.mode = CameraMode::ThirdPerson;      // third person shows the bots and the player
      InputState in; in.yaw = 0.0f;
      int shotAt = 0;
      int bestInView = -1;
      for(int i=0;i<(int)(20.0f*120.0f);i++){
        float t = i/120.0f;
        // run at the pack, so the frame shows the other players and not an empty arena
        int bestId = -1; float bestD = 1e9f;
        for(const Participant& p : app.match.participants()){
          if(p.isLocal) continue;
          float d = (p.move.pos - app.player.pos).len();
          if(d < bestD){ bestD = d; bestId = p.id; }
        }
        for(const Participant& p : app.match.participants()){
          if(p.id != bestId || p.isLocal) continue;
          Vec3 d = p.move.pos - app.player.pos;
          float want = std::atan2(d.x, d.z);
          float delta = want - app.cam.yaw;
          while(delta > PI) delta -= 2.0f*PI;
          while(delta < -PI) delta += 2.0f*PI;
          app.cam.yaw += clampf(delta, -2.5f*FIXED_DT, 2.5f*FIXED_DT);
        }
        in.yaw = app.cam.yaw;
        in.forward = (t > 1.5f) ? 1.0f : 0.0f;
        in.strafe  = 0.0f;
        in.sprint  = (t > 1.8f);
        app.match.update(FIXED_DT, in);
        if(Participant* lp = app.match.local()) app.player = lp->move;
        app.cam.update(FIXED_DT, app.player, app.tw.world);
        app.hands.update(FIXED_DT, app.player, app.cam, app.tw.world, in, t*8.0f);
        bool tagMoment = app.match.lastTagAge() < 0.10f;
        Vec3 cf = app.cam.forward();
        int inViewNow = 0;
        for(const Participant& p : app.match.participants()){
          if(p.isLocal) continue;
          Vec3 d = p.move.pos - app.cam.eye;
          float dist = d.len();
          if(dist > 1e-3f && (d/dist).dot(cf) > 0.35f && dist < 45.0f) ++inViewNow;
        }
        // shot 1: the first busy frame. shot 2: keep re-shooting while more players come into
        // view, so the frame that ships is the one with the most of them actually on screen.
        bool wantShot = false;
        if(shotAt == 0 && inViewNow >= 4 && t > 4.0f) wantShot = true;
        else if(shotAt == 1 && t > 4.5f && inViewNow > bestInView){ wantShot = true; bestInView = inViewNow; }
        if(wantShot){
          std::vector<SceneVertex> arms;
          drawArms(app, arms);
          renderFrame(app, arms);
          char name[96];
          snprintf(name, sizeof(name), "%s-%d", names[mode], shotAt+1);
          if(shotAt == 1 && shotIndex > 0) --shotIndex;   // overwrite the previous best frame of this mode
          capture(name);
          Vec3 f = app.cam.forward();
          int inView = 0, drawn = 0;
          for(const Participant& p : app.match.participants()){
            if(!shouldDrawBody(app, p)) continue;
            ++drawn;
            if(p.isLocal) continue;
            Vec3 d = p.move.pos - app.cam.eye;
            float dist = d.len();
            if(dist > 1e-3f && (d/dist).dot(f) > 0.35f && dist < 45.0f) ++inView;
          }
          logLine("[demo] mode '%s': t %.1f phase %d, tags %d, state %s, players %d, bodies drawn %d, bots in view %d, pos %.1f %.1f",
                  names[mode], (double)t, (int)app.match.phase(), app.match.tagCount(),
                  app.match.local() ? playerStateName(app.match.local()->state) : "-",
                  (int)app.match.participants().size(), drawn, inView,
                  (double)app.player.pos.x, (double)app.player.pos.z);
          ++shotAt;
        }
      }
    }
    app.cam.mode = CameraMode::FirstPerson;
    app.chaseCam = chase;
    app.showDebug = dbg;
  }

  void runAll(){
    // 1. acceleration + friction on flat ground
    run("walk-accel", Vec3(0,0.05f,-6), 0.0f, 2.2f, [](float t, InputState& in){
      in.forward = (t < 1.4f) ? 1.0f : 0.0f;
    }, {0.20f, 0.70f, 1.30f, 2.0f});

    // 2. walking up the sloped ramp
    run("ramp-slope", Vec3(0,0.05f,3.0f), 0.0f, 2.4f, [](float t, InputState& in){
      in.forward = 1.0f; in.sprint = t > 0.4f;
    }, {0.9f, 1.5f, 2.2f});

    // 3. variable-height jump
    run("jump", Vec3(0,0.05f,-6), 0.0f, 1.6f, [](float t, InputState& in){
      in.forward = 0.7f;
      in.jumpHeld = (t > 0.4f && t < 0.9f);
    }, {0.62f, 1.3f});

    // 4. wall jump inside the corridor
    run("wall-jump", Vec3(0.5f,0.05f,22.0f), rad(90.0f), 1.6f, [](float t, InputState& in){
      in.forward = (t < 0.62f) ? 1.0f : 0.0f;   // press into the wall, then let go after the wall jump
      in.jumpHeld = (t > 0.18f && t < 0.30f) || (t > 0.50f && t < 0.62f);
    }, {0.40f, 0.72f, 1.2f});

    // 5. wall climbing (climbable surface, ceiling limits the top)
    run("wall-climb", Vec3(0.0f,0.05f,29.2f), 0.0f, 3.0f, [](float t, InputState& in){
      in.forward = 1.0f;
      in.jumpHeld = (t > 0.15f && t < 0.30f);
      in.climbHeld = (t > 0.30f);
    }, {1.0f, 2.2f, 2.9f});

    // 6. ledge grab then pull up
    run("ledge-grab", Vec3(4.3f,0.05f,28.0f), rad(90.0f), 2.2f, [](float t, InputState& in){
      in.forward = (t < 0.35f) ? 1.0f : 0.0f;
      in.jumpHeld = (t > 0.22f && t < 0.42f) || (t > 1.20f && t < 1.35f);
    }, {0.75f, 1.10f, 2.0f});

    // 7. slide under the low tunnel
    run("slide", Vec3(9.0f,0.05f,0.0f), 0.0f, 3.6f, [](float t, InputState& in){
      in.forward = 1.0f; in.sprint = (t < 0.68f);
      in.crouchHeld = (t > 0.66f && t < 1.75f);
      in.crouchPressed = (t > 0.66f && t < 0.68f);
    }, {0.95f, 1.55f, 3.2f});

    // 8. vault over the low obstacle
    run("vault", Vec3(-7.0f,0.05f,5.2f), 0.0f, 2.0f, [](float t, InputState& in){
      in.forward = 1.0f; in.sprint = true;
    }, {0.50f, 0.68f, 1.3f});

    // 9. hand contact against the climbable wall
    run("hands", Vec3(0.0f,0.05f,29.0f), 0.0f, 1.4f, [](float t, InputState& in){
      in.forward = 1.0f;
    }, {1.2f});

    // 10. strafe right in world space: two frames, position is on the HUD
    run("strafe-right", Vec3(0,0.05f,-6.0f), 0.0f, 0.40f, [](float, InputState& in){
      in.strafe = 1.0f;   // D
    }, {0.02f, 0.38f});

    // 11. look axes, first person
    runLookTest();

    // 12. third person camera, and the boom against a wall
    runThirdPersonTest();

    // 13. each game mode in play with bots
    runModeShots();
  }
};

// --------------------------------------------------------------- interactive
// ---------------------------------------------------------------- scripted net test
// Two processes, one script. The host runs the authoritative match and broadcasts; the client
// sends input and renders what it is told. Everything here is the same code the interactive game
// uses, so what this proves is what a player gets.
static int runNetTest(App& app, AppConfig& cfg){
  const bool host = (app.netMode == net::NetMode::Host);
  const char* prefix = host ? "host" : "client";
  int shot = 0;
  auto capture = [&](const char* name){
    char path[512];
    snprintf(path, sizeof(path), "%s/%s-%02d-%s.ppm", cfg.shotDir ? cfg.shotDir : ".", prefix, ++shot, name);
    if(app.renderer.screenshot(path)) logLine("[nettest] screenshot %s", path);
    else logLine("[nettest] screenshot FAILED %s", path);
  };
  float nextStats = 0.0f;
  bool startShot = false, chaseShot = false, tagShot = false, resultShot = false, endShot = false, afterShot = false;
  int lastTags = 0, tagsSeen = 0;
  bool clientSawTag = false, clientSawRound = false;
  bool clientLeft = false;
  std::vector<SceneVertex> arms;
  if(!host){ app.match.setDisplayMode(cfg.modeIndex); }

  for(float t = 0.0f; t < cfg.netTestSeconds; t += FIXED_DT){
    app.netClock = t;
    InputState in;
    // ---- script: stand, run at the other player, stand again ----
    bool chase = (t > 1.5f && t < 7.5f);
    Vec3 target(0,0,0); int targetId = -1; float targetDist = 1e9f;
    for(const Participant& p : app.match.participants()){
      if(p.isLocal) continue;
      float d = (p.move.pos - app.player.pos).len();
      if(p.isRemote) d -= 100.0f;          // always chase the other human, not a bot
      if(d < targetDist){ targetDist = d; target = p.move.pos; targetId = p.id; }
    }
    if(targetDist > 50.0f) targetDist -= 100.0f;
    if(chase && targetId >= 0){
      Vec3 d = target - app.player.pos;
      float want = std::atan2(d.x, d.z);
      float delta = want - app.cam.yaw;
      while(delta > PI) delta -= 2.0f*PI;
      while(delta < -PI) delta += 2.0f*PI;
      app.cam.yaw += clampf(delta, -3.0f*FIXED_DT, 3.0f*FIXED_DT);
      in.forward = 1.0f;
      in.sprint = true;
    }
    in.yaw = app.cam.yaw;

    if(host){
      app.server.poll(app.match, t);
      app.match.update(FIXED_DT, in);
      if(Participant* lp = app.match.local()) app.player = lp->move;
      if(app.match.tagCount() != lastTags){
        lastTags = app.match.tagCount();
        app.server.broadcastTag(app.match.lastTagFrom(), app.match.lastTagTo(), app.match.lastTagDistance());
        logLine("[nettest] host: tag %d -> %d at %.2f m, sent to %d clients",
                app.match.lastTagFrom(), app.match.lastTagTo(), (double)app.match.lastTagDistance(), app.server.playerCount());
      }
      if(app.match.phase() != app.lastPhase){
        app.lastPhase = app.match.phase();
        logLine("[nettest] host: phase -> %s", app.match.phase()==RoundPhase::Countdown?"countdown":(app.match.phase()==RoundPhase::Playing?"playing":"results"));
        if(app.match.phase() == RoundPhase::Results) app.server.broadcastRound(app.match.results(), app.match.phase());
      }
      if(t >= app.nextSnapshotAt){ app.server.broadcastSnapshot(app.match, t); app.nextSnapshotAt = t + net::kSnapshotInterval; }
      if(t > 9.0f && app.match.phase() == RoundPhase::Playing) app.match.forceEndRound();
      if(!clientLeft && app.server.leaves() > 0){
        clientLeft = true;
        logLine("[nettest] host: client left, %d players remain, match keeps running", app.match.playerCount());
      }
    } else {
      app.client.poll(t);
      if(app.client.state() == net::NetClient::Connected && app.client.hasSnapshot()){
        netMirrorFromSnapshot(app, FIXED_DT);
        netPredictLocal(app, in, FIXED_DT);
        app.client.sendInput(in, t);
      } else {
        app.player.step(in, app.tw.world, FIXED_DT);
      }
      int f = -1, to = -1; float dist = 0.0f;
      if(app.client.takeTag(f, to, dist)){
        clientSawTag = true;
        ++tagsSeen;
        logLine("[nettest] client: host tagged %d -> %d at %.2f m, my state is now %s",
                f, to, (double)dist,
                app.match.local() ? playerStateName(app.match.local()->state) : "-");
      }
      net::RoundReport rep;
      if(app.client.takeRound(rep)){
        clientSawRound = true;
        MatchResults r;
        r.winner = rep.winner;
        r.duration = rep.duration;
        r.tagCount = (int)rep.tagCount;
        r.lines = rep.lines;
        app.match.setDisplayResults(r);
        logLine("[nettest] client: round result '%s', %.1f s, %d tags, %d placement lines",
                rep.winner.c_str(), (double)rep.duration, (int)rep.tagCount, (int)rep.lines.size());
      }
      // leave early, so the host has time to see the disconnect inside the test window
      if(cfg.netTestQuit && !clientLeft && t > cfg.netTestSeconds - 4.0f){
        clientLeft = true;
        app.myId = app.client.myId();       // keep the id for the summary after we hang up
        app.client.stop();
        logLine("[nettest] client: leaving the session on purpose");
      }
    }

    app.cam.update(FIXED_DT, app.player, app.tw.world);
    app.hands.update(FIXED_DT, app.player, app.cam, app.tw.world, in, t*8.0f);
    app.walkPhase += app.player.tel.speedH * FIXED_DT * 2.2f;
    arms.clear();
    drawArms(app, arms);
    renderFrame(app, arms);

    if(t >= nextStats){ netLogStats(app, t, "tick"); nextStats = t + 1.0f; }

    if(!startShot && t > 1.0f){ capture("start"); startShot = true; }
    if(!chaseShot && t > 2.2f && targetId >= 0 && targetDist < 10.0f){ capture("chase"); chaseShot = true; }
    if(!tagShot && (host ? lastTags > 0 : clientSawTag)){ capture("tag"); tagShot = true; }
    if(!resultShot && app.match.phase() == RoundPhase::Results){ capture("results"); resultShot = true; }
    if(!endShot && t > cfg.netTestSeconds - 1.2f){ capture("end"); endShot = true; }
    if(host && !afterShot && clientLeft && t > cfg.netTestSeconds - 2.0f){ capture("after-left"); afterShot = true; }
  }

  netLogStats(app, cfg.netTestSeconds, "final");
  if(host){
    logLine("[nettest] host summary: joins %d leaves %d rejects %d snapshots_sent %d peers_left %d humans_left %d",
            app.server.joins(), app.server.leaves(), app.server.rejects(), app.server.snapshotsSent(),
            app.server.peerCount(), app.server.playerCount());
    app.server.broadcastBye("host closing");
    app.server.stop();
  } else {
    logLine("[nettest] client summary: was id %d, snapshots %d at %.1f/s, %.0f B/s, rtt %.0f ms, correction avg %.3f m max %.3f m, lost %d",
            app.myId, app.client.snapshotsReceived(), (double)app.client.snapshotRate(),
            (double)app.client.bytesPerSec(), (double)app.client.rttMs(),
            (double)app.client.correctionAverage(), (double)app.client.correctionMax(), app.client.packetsLost());
    app.client.stop();
  }
  writeGlDiagnostics(app, cfg);
  app.renderer.shutdown();
  app.plat->shutdown();
  return 0;
}

static int runInteractive(App& app, AppConfig& cfg){
  app.plat = createPlatform();
  if(!app.plat->init("TAG GAME - movement test (phase 2)", cfg.width, cfg.height, cfg.fullscreen)){
    logLine("FATAL: could not create the window / OpenGL context");
    return 2;
  }
  const char* missing = nullptr;
  g_glPlatform = app.plat;
  if(!glLoadFunctions(platformProc, &missing)){
    logLine("FATAL: missing OpenGL entry point: %s", missing ? missing : "?");
    return 3;
  }
  if(!app.renderer.init()){ logLine("FATAL: renderer init failed"); return 4; }
  app.renderer.setViewport(app.plat ? cfg.width : 1280, cfg.height);

  buildTestWorld(app.tw);
  app.worldMesh = app.renderer.createMesh(app.tw.verts);
  if(!app.player.cfg.loadFromFile(cfg.cfgPath)) app.player.cfg.saveToFile(cfg.cfgPath);  // write the defaults out once so every value is tunable from the file
  app.player.spawn(app.tw.spawn);
  app.cam.reset(app.player.eyePos(), app.tw.spawnYaw);
  app.cam.mode = app.player.cfg.thirdPerson ? CameraMode::ThirdPerson : CameraMode::FirstPerson;
  app.match.setup(app.tw.world, cfg.modeIndex, cfg.botCount, app.tw.spawn, app.tw.spawnYaw);
  if(Participant* lp = app.match.local()) app.player = lp->move;
  logLine("[app] match: %s, %d players", app.match.mode() ? app.match.mode()->name() : "?", (int)app.match.participants().size());
  logLine("[app] world: %d colliders, %d triangles", app.tw.world.count(), app.worldMesh.count/3);
  logLine("[app] GL %s | %s", app.renderer.glVersion(), app.renderer.glRenderer());

  if(cfg.smokeSeconds > 0.0f){
    // Load with nothing but the flags the user would have: default mode, default bots,
    // default camera. Step it, log what the camera can actually see, shoot, quit.
    app.chaseCam = false;      // showDebug stays at its shipped default: the smoke test must
                               // exercise what a player gets, which is how F1 hid the bodies
    if(cfg.smokeThird) app.cam.mode = CameraMode::ThirdPerson;
    app.cam.boomDistance = app.player.cfg.boomDistance;
    app.cam.boomHeight = app.player.cfg.boomHeight;
    app.cam.boomShoulder = app.player.cfg.boomShoulder;
    app.cam.boomPadding = app.player.cfg.boomPadding;
    app.cam.shoulderTrigger = app.player.cfg.shoulderTrigger;
    app.cam.shoulderKick = app.player.cfg.shoulderKick;
    app.cam.shoulderLift = app.player.cfg.shoulderLift;
    app.cam.bodyHideRadius = app.player.cfg.bodyHideRadius;

    Vec3 cornerPos = app.tw.spawn;
    float cornerYaw = app.tw.spawnYaw;
    if(cfg.smokeCorner){
      // Stand with your back to the tall wall at x = -21 (3 m high, so the 1.55 m boom ray
      // hits it) and face away from it. That is the worst case for a third person camera.
      cornerPos = Vec3(-20.55f, app.tw.spawn.y, -1.50f);
      cornerYaw = PI * 0.5f;                    // facing +x, wall behind
      RayHit h;
      bool blocked = app.tw.world.raycast(Vec3(cornerPos.x, cornerPos.y + 1.55f, cornerPos.z), Vec3(-1,0,0), 3.0f, h);
      logLine("[smoke] corner: back to the wall, boom blocked %s at %.2f m", blocked ? "yes" : "NO", blocked ? (double)h.t : 0.0);
    }
    InputState in; in.yaw = app.cam.yaw;
    int steps = (int)(cfg.smokeSeconds * 120.0f);
    std::vector<SceneVertex> arms;
    for(int i=0;i<steps;++i){
      app.match.update(FIXED_DT, in);
      if(Participant* lp = app.match.local()){
        if(cfg.smokeCorner){ lp->move.pos = cornerPos; lp->move.vel = Vec3(0,0,0); app.cam.yaw = cornerYaw; }
        app.player = lp->move;
      }
      app.cam.update(FIXED_DT, app.player, app.tw.world);
      app.hands.update(FIXED_DT, app.player, app.cam, app.tw.world, in, i*FIXED_DT*8.0f);
      app.walkPhase += app.player.tel.speedH * FIXED_DT * 2.2f;
    }
    Vec3 f = app.cam.forward();
    int visible = 0, bodies = 0;
    for(const Participant& p : app.match.participants()){
      if(!shouldDrawBody(app, p)) continue;
      ++bodies;
      if(p.isLocal) continue;
      Vec3 d = p.move.pos - app.cam.eye;
      float dist = d.len();
      float dot = dist > 1e-3f ? (d/dist).dot(f) : 0.0f;
      bool onScreen = dot > 0.30f && dist < 60.0f;
      if(onScreen) ++visible;
      logLine("[smoke] %-10s state %-10s pos %6.1f %5.1f %6.1f  dist %5.1f m  dot %5.2f  %s",
              p.name.c_str(), playerStateName(p.state), (double)p.move.pos.x, (double)p.move.pos.y, (double)p.move.pos.z,
              (double)dist, (double)dot, onScreen ? "IN VIEW" : "off-screen");
    }
    Vec3 chest(app.player.pos.x, app.player.pos.y + app.player.height*0.62f, app.player.pos.z);
    logLine("[smoke] mode %s  players %d  bodies drawn %d  bots in view %d  camera %s  boom %.2f m  camera-to-chest %.2f m",
            app.match.mode() ? app.match.mode()->name() : "?", (int)app.match.participants().size(), bodies, visible,
            app.cam.mode == CameraMode::ThirdPerson ? "third person" : "first person",
            (double)app.cam.boomActual, (double)(app.cam.eye - chest).len());
    arms.clear();
    drawArms(app, arms);
    renderFrame(app, arms);
    char file[256]; snprintf(file, sizeof(file), "%s/smoke.ppm", cfg.shotDir ? cfg.shotDir : ".");
    app.renderer.screenshot(file);
    logLine("[smoke] screenshot %s", file);
    writeGlDiagnostics(app, cfg);
    app.renderer.shutdown();
    app.plat->shutdown();
    return 0;
  }

  // ---------------------------------------------------------------- multiplayer
  if(cfg.netHost || cfg.netJoin || cfg.netTest){
    if(cfg.netHost || (cfg.netTest && !cfg.netJoin)){
      app.netMode = net::NetMode::Host;
      app.match.setup(app.tw.world, cfg.modeIndex, cfg.netBots, app.tw.spawn, app.tw.spawnYaw);
      if(Participant* lp = app.match.local()) app.player = lp->move;
      if(!app.server.start((uint16_t)cfg.netPort, net::kMaxPlayers)){
        logLine("[net] FATAL: could not host on UDP %d", cfg.netPort);
        app.renderer.shutdown(); app.plat->shutdown(); return 5;
      }
      app.myId = 0;
    } else {
      app.netMode = net::NetMode::Client;
      app.client.connectTo(cfg.netAddr, (uint16_t)cfg.netPort, cfg.netName);
      app.myId = -1;
    }
    app.netClock = 0.0f;
    app.nextSnapshotAt = 0.0f;

    if(cfg.netTest){ return runNetTest(app, cfg); }

    // interactive networked play: the loop below drives the same code
    logLine("[net] interactive %s on port %d", app.netMode == net::NetMode::Host ? "host" : "client", cfg.netPort);
  }

  if(cfg.demo){
    app.chaseCam = true;      // demo screenshots use a chase view so the player capsule is visible
    DemoRunner demo{app, cfg.shotDir};
    demo.runAll();
    writeGlDiagnostics(app, cfg);
    app.renderer.shutdown();
    app.plat->shutdown();
    logLine("[demo] finished, %d screenshots", demo.shotIndex);
    return 0;
  }

  double last = app.plat->now();
  double accum = 0.0;
  RawInput raw;
  bool prevJump=false, prevCrouch=false, prevInteract=false;
  InputState in;
  std::vector<SceneVertex> arms;
  while(true){
    if(!app.plat->pump(raw)) break;
    if(raw.resized) app.renderer.setViewport(raw.winW, raw.winH);
    if(raw.pressed[KEY_ESC]) break;
    if(raw.pressed[KEY_R]){ app.player.spawn(app.tw.spawn); app.cam.reset(app.player.eyePos(), app.tw.spawnYaw); }
    if(raw.pressed[KEY_F1]) app.showDebug = !app.showDebug;
    if(raw.pressed[KEY_1]) app.match.startRound(0);
    if(raw.pressed[KEY_2]) app.match.startRound(1);
    if(raw.pressed[KEY_3]) app.match.startRound(2);
    if(raw.pressed[KEY_4]) app.match.startRound(3);
    if(raw.pressed[KEY_B]) app.match.addBot();
    if(raw.pressed[KEY_N]) app.match.removeBot();
    if(raw.pressed[KEY_R]) app.match.restart();
    if(raw.pressed[KEY_V]){
      app.cam.mode = (app.cam.mode == CameraMode::ThirdPerson) ? CameraMode::FirstPerson : CameraMode::ThirdPerson;
      app.player.cfg.thirdPerson = (app.cam.mode == CameraMode::ThirdPerson);
      logLine("[app] camera -> %s", app.cam.mode == CameraMode::ThirdPerson ? "third person" : "first person");
    }
    if(raw.pressed[KEY_F2]){ app.player.cfg.handPropulsion = !app.player.cfg.handPropulsion; app.hands.propulsionEnabled = app.player.cfg.handPropulsion; }
    if(raw.pressed[KEY_F5]) app.player.cfg.loadFromFile(cfg.cfgPath);
    if(raw.pressed[KEY_F12]){
      char p[128]; snprintf(p,sizeof(p),"%s", cfg.shotDir? cfg.shotDir : ".");
      char file[256]; snprintf(file,sizeof(file),"%s/manual.ppm", p);
      app.renderer.screenshot(file);
      logLine("[app] screenshot %s", file);
    }
    app.cam.boomDistance = app.player.cfg.boomDistance;
    app.cam.boomHeight = app.player.cfg.boomHeight;
    app.cam.boomShoulder = app.player.cfg.boomShoulder;
    app.cam.boomPadding = app.player.cfg.boomPadding;
    app.cam.invertMouseX = app.player.cfg.invertMouseX;
    app.cam.invertMouseY = app.player.cfg.invertMouseY;
    if(raw.focus) app.cam.addMouse(raw.mouseDX, raw.mouseDY);

    double now = app.plat->now();
    double frameTime = now - last; last = now;
    if(frameTime > 0.25) frameTime = 0.25;
    accum += frameTime;

    in.forward = (raw.down[KEY_W]?1.0f:0.0f) - (raw.down[KEY_S]?1.0f:0.0f);
    in.strafe  = (raw.down[KEY_D]?1.0f:0.0f) - (raw.down[KEY_A]?1.0f:0.0f);
    in.yaw = app.cam.yaw;
    in.jumpHeld = raw.down[KEY_SPACE];
    in.jumpPressed = in.jumpHeld && !prevJump;
    in.sprint = raw.down[KEY_LSHIFT];
    in.crouchHeld = raw.down[KEY_LCTRL];
    in.crouchPressed = in.crouchHeld && !prevCrouch;
    in.climbHeld = raw.down[KEY_LALT];
    in.interactHeld = raw.down[KEY_E];
    in.interactPressed = in.interactHeld && !prevInteract;
    prevJump = in.jumpHeld; prevCrouch = in.crouchHeld; prevInteract = in.interactHeld;

    int steps = 0;
    while(accum >= FIXED_DT && steps < 12){
      if(app.netMode == net::NetMode::Client && app.client.state() == net::NetClient::Connected && app.client.hasSnapshot())
        netPredictLocal(app, in, FIXED_DT);      // the client predicts only itself
      else if(app.netMode != net::NetMode::Client)
        app.match.update(FIXED_DT, in);
      accum -= FIXED_DT; steps++;
    }
    // ---- network ----
    double netNow = app.plat->now();
    if(app.netMode == net::NetMode::Host){
      app.server.poll(app.match, (float)netNow);
      if(app.match.tagCount() != app.lastTagCount){
        app.lastTagCount = app.match.tagCount();
        app.server.broadcastTag(app.match.lastTagFrom(), app.match.lastTagTo(), app.match.lastTagDistance());
      }
      if(app.match.phase() != app.lastPhase){
        app.lastPhase = app.match.phase();
        if(app.match.phase() == RoundPhase::Results) app.server.broadcastRound(app.match.results(), app.match.phase());
      }
      if(netNow >= app.nextSnapshotAt){
        app.server.broadcastSnapshot(app.match, (float)netNow);
        app.nextSnapshotAt = (float)netNow + net::kSnapshotInterval;
      }
    } else if(app.netMode == net::NetMode::Client){
      app.client.poll((float)netNow);
      if(app.client.state() == net::NetClient::Connected && app.client.hasSnapshot()){
        netMirrorFromSnapshot(app, (float)frameTime);
        app.client.sendInput(in, (float)netNow);
        int f = -1, to = -1; float dist = 0.0f;
        if(app.client.takeTag(f, to, dist)) logLine("[net] host tagged %d -> %d at %.2f m", f, to, (double)dist);
        net::RoundReport rep;
        if(app.client.takeRound(rep)){
          MatchResults r;
          r.winner = rep.winner; r.duration = rep.duration; r.tagCount = (int)rep.tagCount; r.lines = rep.lines;
          app.match.setDisplayResults(r);
        }
      }
    }

    // the camera and the hands read the local player's controller
    if(Participant* lp = app.match.local()) app.player = lp->move;
    app.cam.update((float)frameTime, app.player, app.tw.world);
    app.hands.update((float)frameTime, app.player, app.cam, app.tw.world, in, (float)(now*8.0));
    app.hands.applyPropulsion(app.player, in, (float)frameTime);
    app.walkPhase += app.player.tel.speedH * (float)frameTime * 2.2f;
    if(app.player.pos.y < -25.0f){ app.player.spawn(app.tw.spawn); }

    arms.clear();
    drawArms(app, arms);
    renderFrame(app, arms);
    // one pass only: the scene, the bodies, the markers and the HUD are all drawn inside
    // renderFrame(). A second pass here used to re-render the world and the HUD without the
    // characters, which is why F1 (on by default) hid every player.
    app.plat->swap();

    if(app.frames == 0) writeGlDiagnostics(app, cfg);   // one line per fact, so he can send it back
    app.frames++;
    app.fpsTimer += frameTime;
    if(app.fpsTimer >= 0.5){
      app.fps = (float)(app.frames / app.fpsTimer);
      app.frames = 0; app.fpsTimer = 0.0;
      char title[128]; snprintf(title, sizeof(title), "TAG GAME - movement test | %5.1f fps | %s", (double)app.fps, moveStateName(app.player.state));
      app.plat->setTitle(title);
    }
  }
  app.renderer.shutdown();
  app.plat->shutdown();
  return 0;
}

int runApp(int argc, char** argv){
  AppConfig cfg;
  for(int i=1;i<argc;i++){
    if(!strcmp(argv[i],"--demo")) cfg.demo = true;
    else if(!strcmp(argv[i],"--selftest")) cfg.selftest = true;
    else if(!strcmp(argv[i],"--fullscreen")) cfg.fullscreen = true;
    else if(!strcmp(argv[i],"--res") && i+1<argc) sscanf(argv[++i], "%dx%d", &cfg.width, &cfg.height);
    else if(!strcmp(argv[i],"--shotdir") && i+1<argc) cfg.shotDir = argv[++i];
    else if(!strcmp(argv[i],"--log") && i+1<argc) cfg.logPath = argv[++i];
    else if(!strcmp(argv[i],"--cfg") && i+1<argc) cfg.cfgPath = argv[++i];
    else if(!strcmp(argv[i],"--seconds") && i+1<argc) cfg.duration = (float)atof(argv[++i]);
    else if(!strcmp(argv[i],"--mode") && i+1<argc) cfg.modeIndex = atoi(argv[++i]);
    else if(!strcmp(argv[i],"--bots") && i+1<argc) cfg.botCount = atoi(argv[++i]);
    else if(!strcmp(argv[i],"--smoke") && i+1<argc) cfg.smokeSeconds = (float)atof(argv[++i]);
    else if(!strcmp(argv[i],"--smoke-third")) cfg.smokeThird = true;
    else if(!strcmp(argv[i],"--smoke-corner")) cfg.smokeCorner = true;
    else if(!strcmp(argv[i],"--no-labels")) cfg.labels = false;
    else if(!strcmp(argv[i],"--host")) cfg.netHost = true;
    else if(!strcmp(argv[i],"--connect") && i+1<argc) { cfg.netJoin = true; cfg.netAddr = argv[++i]; }
    else if(!strcmp(argv[i],"--port") && i+1<argc) cfg.netPort = atoi(argv[++i]);
    else if(!strcmp(argv[i],"--name") && i+1<argc) cfg.netName = argv[++i];
    else if(!strcmp(argv[i],"--nettest")) cfg.netTest = true;
    else if(!strcmp(argv[i],"--nettest-seconds") && i+1<argc) cfg.netTestSeconds = (float)atof(argv[++i]);
    else if(!strcmp(argv[i],"--nettest-quit")) cfg.netTestQuit = true;
    else if(!strcmp(argv[i],"--netbots") && i+1<argc) cfg.netBots = atoi(argv[++i]);
  }
  logInit(cfg.logPath);
  logLine("TAG GAME build %s %s", __DATE__, __TIME__);
  if(cfg.selftest){
    int fails = runSelfTests(nullptr);
    logLine("SELFTEST RESULT: %d failed checks", fails);
    logShutdown();
    return fails;
  }
  App app;
  int rc = runInteractive(app, cfg);
  logLine("[app] exit code %d", rc);
  logShutdown();
  return rc;
}

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int){ return runApp(__argc, __argv); }
#else
int main(int argc, char** argv){ return runApp(argc, argv); }
#endif
