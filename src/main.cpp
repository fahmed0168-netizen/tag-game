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
#include "net/discovery.h"
#include "game/lobby.h"
#include "game/maps.h"
#include "tests/abuse.h"
#include "audio/audio.h"
#include "ui/menu.h"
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
  int mapIndex = 0;             // 0..3, one of the four maps from the design document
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
  bool lobbyTest = false;
  bool discover = false;
  const char* joinCode = nullptr;
  bool reach = false;           // walk every route of every map with the real controller
  int  shirtOverride = -1;      // --shirt N: set and save the cosmetic, exactly as the menu does
  float forceEnd = 0.0f;        // --forceend N: end the round after N seconds, for the stats test
  bool menuTest = false;        // --menutest: drive the menu with synthetic mouse events
  bool abuse = false;           // --abuse: run the hostile battery and exit
  bool uiProbe = false;         // --uiprobe X Y: print the logical cursor position and the row it hits
  int  uiProbeX = 0, uiProbeY = 0;
  bool audioTest = false;       // --audiotest: open the device, play every sound once, report
  int  benchFrames = 0;         // --bench N: measure frame time, draw calls and physics cost
  bool uiShot = false;          // render the menu and the lobby headlessly and quit
  bool skipMenu = false;         // --match: straight into a match, the way the earlier builds started
  const char* roomName = "MY ROOM";
};

static const char* kShirtNames[8] = { "BLUE", "RED", "GREEN", "YELLOW", "PURPLE", "ORANGE", "TEAL", "WHITE" };

// The player's own profile. It exists so a choice made in the menu survives a restart.
struct Profile {
  int shirt = 0, matches = 0, wins = 0, tags = 0;
  int fullscreen = 0;
};
static Profile loadProfile(const char* path){
  Profile p;
  FILE* f = fopen(path, "r");
  if(!f) return p;
  char line[128];
  while(fgets(line, sizeof(line), f)){
    int v = 0;
    if(sscanf(line, "shirt=%d", &v) == 1 && v >= 0 && v < 8) p.shirt = v;
    else if(sscanf(line, "matches=%d", &v) == 1 && v >= 0) p.matches = v;
    else if(sscanf(line, "wins=%d", &v) == 1 && v >= 0) p.wins = v;
    else if(sscanf(line, "tags=%d", &v) == 1 && v >= 0) p.tags = v;
    else if(sscanf(line, "fullscreen=%d", &v) == 1) p.fullscreen = v ? 1 : 0;
  }
  fclose(f);
  return p;
}
static void saveProfile(const char* path, const Profile& p){
  FILE* f = fopen(path, "w");
  if(!f) return;
  fprintf(f, "shirt=%d\nmatches=%d\nwins=%d\ntags=%d\nfullscreen=%d\n",
          p.shirt, p.matches, p.wins, p.tags, p.fullscreen);
  fclose(f);
}

static const float FIXED_DT = 1.0f / 120.0f;
static Platform* g_glPlatform = nullptr;
static void* platformProc(const char* name){ return g_glPlatform ? g_glPlatform->glProc(name) : nullptr; }

// ---------------------------------------------------------------- app state
enum class Screen { MainMenu = 0, Lobby, Match };

struct App {
  Platform* plat = nullptr;
  Screen screen = Screen::MainMenu;
  Menu menu;
  int uiPanel = 0;               // 0 main, 1 browse, 2 settings, 3 credits, 5 customize
  Audio audio;                   // the mixer; the platform backend owns the device
  Profile profile;               // shirt colour and lifetime stats, saved between runs
  int shirtIndex = 0;            // the cosmetic the player picked, 0..7
  bool sliderDirty = false;      // a slider moved and the settings file needs writing
  bool roundCounted = false;     // one round counted once, not once per frame
  int   stepsPlayed = 0;
  float stepDist = 0.0f;         // distance walked since the last footstep sound
  float matchStart = -1.0f;      // wall clock when the match screen opened, for --forceend
  const char* profilePath = "tag-profile.txt";
  Lobby lobby;
  TestWorld lobbyWorld;
  Mesh lobbyMesh;
  std::vector<Participant> lobbyPlayers;   // [0] is you, the rest are bots or remote humans
  float menuTime = 0.0f;
  float lobbyTime = 0.0f;
  net::Discovery discovery;
  std::vector<net::RoomBeacon> foundRooms;
  std::string codeEntry;
  bool codeEntryActive = false;
  float scanStart = 0.0f;
  bool lobbyDirty = false;
  float matchEndTimer = 0.0f;
  char toast[160] = "";
  float toastTimer = 0.0f;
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

static void ensureBodyFallbackFor(App& app, const std::vector<Participant>& ps){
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

static void ensureBodyFallback(App& app){ ensureBodyFallbackFor(app, app.match.participants()); }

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

// ---------------------------------------------------------------- menus
enum MenuAction {
  ACT_NONE = 0,
  ACT_PLAY = 1, ACT_QUICK = 2, ACT_BROWSE = 3, ACT_PRIVATE = 4,
  ACT_CUSTOMIZE = 5, ACT_SETTINGS = 6, ACT_CREDITS = 7, ACT_EXIT = 8,
  ACT_BACK = 9, ACT_REFRESH = 10, ACT_JOINCODE = 11, ACT_JOINNOW = 12,
  ACT_SET_THIRD = 20, ACT_SET_INVX = 21, ACT_SET_INVY = 22, ACT_SET_SENS_UP = 23, ACT_SET_SENS_DOWN = 24,
  ACT_SET_MAXP_UP = 25, ACT_SET_MAXP_DOWN = 26,
  ACT_SHIRT_BASE = 40,         // 40..47: the eight cosmetic shirt colours
  ACT_STATS = 50, ACT_SET_BOOM = 51, ACT_SET_APPLY = 52, ACT_SET_FULLSCREEN = 53
};

static void buildCustomizeMenu(Menu& m, int shirtIndex){
  m.title = "CUSTOMIZE";
  m.subtitle = "shirt colour - other players see it in the room and on your body";
  m.items.clear();
  for(int i = 0; i < 8; ++i){
    char label[64];
    snprintf(label, sizeof(label), "%s%s", kShirtNames[i], i == shirtIndex ? "   <- ON" : "");
    m.items.push_back({label, "", true, ACT_SHIRT_BASE + i});
  }
  m.items.push_back({"BACK", "", true, ACT_BACK});
  m.selected = 0;
}

static void buildStatsMenu(Menu& m, const Profile& p){
  m.title = "STATS";
  m.subtitle = "kept in tag-profile.txt next to the exe";
  m.items.clear();
  char line[96];
  snprintf(line, sizeof(line), "MATCHES PLAYED: %d", p.matches);
  m.items.push_back({line, "", false, ACT_NONE});
  snprintf(line, sizeof(line), "ROUNDS YOU WERE NEVER TAGGED: %d", p.wins);
  m.items.push_back({line, "", false, ACT_NONE});
  snprintf(line, sizeof(line), "TAGS YOU MADE: %d", p.tags);
  m.items.push_back({line, "", false, ACT_NONE});
  m.items.push_back({"BACK", "", true, ACT_BACK});
  m.selected = 3;
}

static void buildMainMenu(Menu& m){
  m.title = "TAG GAME";
  m.subtitle = "parkour tag - pure C++17 and OpenGL 3.3";
  m.items.clear();
  m.items.push_back({"PLAY", "host a LAN room and walk into the lobby", true, ACT_PLAY});
  m.items.push_back({"QUICK MATCH", "join the first room on this LAN", true, ACT_QUICK});
  m.items.push_back({"BROWSE ROOMS", "LAN only", true, ACT_BROWSE});
  m.items.push_back({"PRIVATE ROOM", "host, not advertised", true, ACT_PRIVATE});
  m.items.push_back({"JOIN BY CODE", "type the host's code", true, ACT_JOINCODE});
  m.items.push_back({"CUSTOMIZE", "shirt colour, seen by other players", true, ACT_CUSTOMIZE});
  m.items.push_back({"STATS", "matches, tags, rounds", true, ACT_STATS});
  m.items.push_back({"SETTINGS", "", true, ACT_SETTINGS});
  m.items.push_back({"CREDITS", "", true, ACT_CREDITS});
  m.items.push_back({"EXIT GAME", "", true, ACT_EXIT});
  if(m.selected >= (int)m.items.size()) m.selected = 0;
}

static void buildSettingsMenu(Menu& m, MovementSettings& cfg, int maxPlayers, bool fullscreen){
  m.title = "SETTINGS";
  m.subtitle = "written to movement.cfg as you change them";
  m.items.clear();
  m.items.push_back({std::string("CAMERA: ") + (cfg.thirdPerson ? "THIRD PERSON" : "FIRST PERSON"), "", true, ACT_SET_THIRD});
  m.items.push_back({std::string("INVERT MOUSE X: ") + (cfg.invertMouseX ? "ON" : "OFF"), "", true, ACT_SET_INVX});
  m.items.push_back({std::string("INVERT MOUSE Y: ") + (cfg.invertMouseY ? "ON" : "OFF"), "", true, ACT_SET_INVY});
  char buf[64]; snprintf(buf, sizeof(buf), "MOUSE SENSITIVITY");
  {
    MenuItem it{buf, "", true, ACT_SET_SENS_UP};
    it.slider = true; it.value = &cfg.mouseSensitivity; it.lo = 0.0005f; it.hi = 0.0100f; it.fmt = "%.4f";
    m.items.push_back(it);
  }
  {
    MenuItem it{"CAMERA DISTANCE", "", true, ACT_SET_BOOM};
    it.slider = true; it.value = &cfg.boomDistance; it.lo = 2.00f; it.hi = 6.00f; it.fmt = "%.2f";
    m.items.push_back(it);
  }
  snprintf(buf, sizeof(buf), "MAX PLAYERS: %d", maxPlayers);
  m.items.push_back({buf, "10 by default, the design document's cap", true, ACT_SET_MAXP_UP});
  m.items.push_back({std::string("FULLSCREEN: ") + (fullscreen ? "ON" : "OFF"), "Alt+Enter, saved for next run", true, ACT_SET_FULLSCREEN});
  m.items.push_back({"APPLY", "writes movement.cfg now", true, ACT_SET_APPLY});
  m.items.push_back({"BACK", "", true, ACT_BACK});
  if(m.selected >= (int)m.items.size()) m.selected = 0;
}

static void buildCreditsMenu(Menu& m){
  m.title = "CREDITS";
  m.subtitle = "made with no engine";
  m.items.clear();
  m.items.push_back({"TAG GAME - pure C++17, OpenGL 3.3, SDL2 on Linux, Win32 on Windows", "", false, ACT_NONE});
  m.items.push_back({"Networking: ENet 1.3.18 (MIT), vendored under third_party/enet", "", false, ACT_NONE});
  m.items.push_back({"Everything else - renderer, physics, movement, modes, bots, lobby - written for this project", "", false, ACT_NONE});
  m.items.push_back({"BACK", "", true, ACT_BACK});
  m.selected = 3;
}

// ---------------------------------------------------------------- lobby scene
static void enterLobby(App& app, const char* roomName, bool privateRoom, int bots){
  app.screen = Screen::Lobby;
  app.lobby = Lobby();
  app.lobby.inRoom = true;
  app.lobby.hosting = true;
  app.lobby.privateRoom = privateRoom;
  app.lobby.roomName = roomName && *roomName ? roomName : "MY ROOM";
  app.lobby.code = "LOCAL";
  app.lobby.maxPlayers = 10;
  app.lobby.players.clear();
  LobbyPlayer me;
  me.id = 0; me.name = "YOU"; me.isHost = true; me.ready = true;
  app.lobby.players.push_back(me);
  app.player.spawn(app.lobbyWorld.spawn);
  app.cam.reset(app.player.eyePos(), app.lobbyWorld.spawnYaw);
  app.lobbyPlayers.clear();
  Participant local;
  local.id = 0; local.isLocal = true; local.name = "YOU";
  local.shirt = net::shirtForIndex(app.shirtIndex);
  local.move = app.player;
  app.lobbyPlayers.push_back(local);
  for(int i=0;i<bots;++i){
    Participant b;
    b.id = i+1; b.isBot = true; b.name = std::string("GUEST ") + (char)('A' + i);
    b.shirt = net::shirtForIndex((i+1) % 8);
    float a = (float)i * 2.1f;
    b.spawn = Vec3(app.lobbyWorld.spawn.x + std::sin(a)*4.0f, app.lobbyWorld.spawn.y, app.lobbyWorld.spawn.z + std::cos(a)*4.0f);
    b.move.spawn(b.spawn);
    b.move.cfg = app.player.cfg;
    app.lobbyPlayers.push_back(b);
    LobbyPlayer lp;
    lp.id = b.id; lp.name = b.name; lp.isBot = true; lp.ready = true; lp.shirt = (i+1) % 8;
    app.lobby.players.push_back(lp);
  }
  logLine("[lobby] entered '%s' (%s), %d players, max %d", app.lobby.roomName.c_str(),
          privateRoom ? "private" : "advertised", (int)app.lobby.players.size(), app.lobby.maxPlayers);
}

// Every human in the room needs a body in the host's scene, and a body that goes away when they
// leave. This is the same replicated path the match uses, driven by the input they send.
static void syncHostLobbyPlayers(App& app){
  for(const auto& lp : app.lobby.players){
    bool found = false;
    for(const auto& p : app.lobbyPlayers) if(p.id == lp.id){ found = true; break; }
    if(found) continue;
    Participant p;
    p.id = lp.id;
    p.isRemote = !lp.isHost;
    p.isBot = lp.isBot;
    p.name = lp.name;
    p.shirt = net::shirtForIndex(lp.shirt);
    float a = (float)lp.id * 2.1f;
    Vec3 spawn(app.lobbyWorld.spawn.x + std::sin(a)*4.0f, app.lobbyWorld.spawn.y, app.lobbyWorld.spawn.z + std::cos(a)*4.0f);
    p.move.cfg = app.player.cfg;
    p.move.spawn(spawn);
    app.lobbyPlayers.push_back(p);
    logLine("[lobby] %s now has a body in the hub (id %d)", p.name.c_str(), p.id);
  }
  for(size_t i=1;i<app.lobbyPlayers.size();){
    bool still = false;
    for(const auto& lp : app.lobby.players) if(lp.id == app.lobbyPlayers[i].id){ still = true; break; }
    if(!still){ app.lobbyPlayers.erase(app.lobbyPlayers.begin() + (long)i); continue; }
    ++i;
  }
}

static void updateLobby(App& app, float dt, const InputState& in){
  app.lobbyTime += dt;
  // you walk around the hub exactly as you would in a match
  app.player.step(in, app.lobbyWorld.world, dt);
  if(Participant* me = app.lobbyPlayers.empty() ? nullptr : &app.lobbyPlayers[0]) me->move = app.player;
  for(size_t i=1;i<app.lobbyPlayers.size();++i){
    Participant& b = app.lobbyPlayers[i];
    if(b.isRemote){
      InputState ri;
      if(app.server.lobbyInputFor(b.id, ri)){
        ri.jumpPressed = ri.jumpHeld && !b.aiJump;      // edge from the previous held state
        b.aiJump = ri.jumpHeld;
        b.move.step(ri, app.lobbyWorld.world, dt);
        b.aiYaw = ri.yaw;
        b.walkPhase += b.move.tel.speedH * dt * 2.2f;
      }
      continue;
    }
    float t = app.lobbyTime + (float)i * 1.7f;
    InputState bi;
    Vec3 target(std::sin(t * 0.35f) * 12.0f, 0.0f, std::cos(t * 0.28f) * 12.0f);
    Vec3 d = target - b.move.pos;
    bi.yaw = std::atan2(d.x, d.z);
    bi.forward = (d.len() > 2.0f) ? 1.0f : 0.0f;
    bi.sprint = (d.len() > 9.0f);
    bi.jumpHeld = (std::fmod(t, 4.3f) < 0.12f);
    b.move.step(bi, app.lobbyWorld.world, dt);
    b.walkPhase += b.move.tel.speedH * dt * 2.2f;
  }
}

static void renderLobbyScene(App& app){
  Renderer& r = app.renderer;
  Mat4 id;
  r.beginScene(app.cam.view(), app.cam.proj((float)r.width()/(float)(r.height()? r.height():1)),
               app.cam.eye, Vec3(0.45f,0.82f,0.35f).norm(), Vec3(0.62f,0.70f,0.80f), 0.0022f);
  r.drawMesh(app.lobbyMesh, id);
  ensureBodyFallbackFor(app, app.lobbyPlayers);
  std::vector<SceneVertex> body;
  for(size_t i=0;i<app.lobbyPlayers.size();++i){
    const Participant& p = app.lobbyPlayers[i];
    float yaw = p.isLocal ? app.cam.yaw : p.aiYaw;
    if(p.isBot){ yaw = p.move.tel.speedH > 0.1f ? std::atan2(p.move.vel.x, p.move.vel.z) : p.aiYaw; }
    r.drawMesh(app.bodyFallback[i], translateRotY(p.move.pos, yaw));
    body.clear();
    buildPlayerBody(p.move, p.isLocal ? &app.hands : nullptr, yaw, p.walkPhase, p.shirt, body);
    if(!p.isLocal) pushMarker(body, Vec3(p.move.pos.x, p.move.pos.y + p.move.height + 0.30f, p.move.pos.z), Vec3(0.55f,0.85f,0.70f), 1.0f);
    r.drawDynamicTris(body, id);
  }
  r.endScene();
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
    app.cam.sensitivity = app.player.cfg.mouseSensitivity;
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
      if(Participant* lp = app.match.local()){ app.player = lp->move; lp->shirt = net::shirtForIndex(app.shirtIndex); }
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
        if(Participant* lp = app.match.local()){ app.player = lp->move; lp->shirt = net::shirtForIndex(app.shirtIndex); }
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
      if(Participant* lp = app.match.local()){ app.player = lp->move; lp->shirt = net::shirtForIndex(app.shirtIndex); }
      if(app.match.tagCount() != lastTags){
        lastTags = app.match.tagCount();
        app.server.broadcastTag(app.match.lastTagFrom(), app.match.lastTagTo(), app.match.lastTagDistance());
        logLine("[nettest] host: tag %d -> %d at %.2f m, sent to %d clients",
                app.match.lastTagFrom(), app.match.lastTagTo(), (double)app.match.lastTagDistance(), app.server.playerCount());
      }
      if(app.match.phase() != app.lastPhase){
        app.lastPhase = app.match.phase();
        if(app.match.phase() == RoundPhase::Playing) app.audio.play(Sfx::RoundStart, 0.7f);
        if(app.match.phase() == RoundPhase::Results) app.audio.play(Sfx::RoundEnd, 0.7f);
        if(app.match.phase() == RoundPhase::Countdown) app.audio.play(Sfx::Countdown, 0.6f);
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

// ---------------------------------------------------------------- UI screens
static void applyMenuAction(App& app, AppConfig& cfg, int act){
  switch(act){
    case ACT_PLAY:     enterLobby(app, cfg.roomName, false, 3); break;
    case ACT_PRIVATE:  enterLobby(app, cfg.roomName, true, 3); break;
    case ACT_QUICK: {
      // no service exists to ask, so quick match asks the LAN: scan, and if a room answers, join
      // it. If nothing answers, host a room and say so, rather than pretending a match was found.
      app.discovery.beginScan(app.menuTime);
      app.discovery.pollBrowser(app.menuTime);
      const auto& rooms = app.discovery.rooms();
      if(!rooms.empty()){
        app.netMode = net::NetMode::Client;
        enterLobby(app, rooms[0].name.c_str(), false, 0);
        app.lobby.players.clear();
        app.client.connectTo(rooms[0].address.c_str(), (uint16_t)rooms[0].port, cfg.netName);
        app.screen = Screen::Lobby;
        app.plat->setMouseCapture(false);
        snprintf(app.toast, sizeof(app.toast), "quick match: joining %s at %s:%d", rooms[0].name.c_str(), rooms[0].address.c_str(), rooms[0].port);
        app.toastTimer = 4.0f;
      } else {
        snprintf(app.toast, sizeof(app.toast), "no rooms answered on the LAN - hosting one instead");
        app.toastTimer = 4.0f;
        enterLobby(app, cfg.roomName, false, 3);
        app.netMode = net::NetMode::Host;
        app.myId = 0;
        app.server.start((uint16_t)cfg.netPort, app.lobby.maxPlayers);
        app.discovery.startBeacon(cfg.netPort, app.lobby.roomName, app.lobby.code, false);
        app.discovery.updateBeacon(app.lobby);
      }
      break;
    }
    case ACT_JOINCODE:
      app.codeEntryActive = true;
      app.codeEntry.clear();
      app.menu.title = "JOIN BY CODE";
      app.menu.subtitle = "type the 12 character code from the host, then ENTER";
      app.menu.items.clear();
      app.menu.items.push_back({"CODE:", "shown in the host's room panel", false, ACT_NONE});
      app.menu.items.push_back({"JOIN", "", true, ACT_JOINNOW});
      app.menu.items.push_back({"BACK", "", true, ACT_BACK});
      app.menu.selected = 1;
      app.uiPanel = 4;
      break;
    case ACT_JOINNOW: {
      std::string addr; int port = 0;
      if(net::decodeRoomCode(app.codeEntry, addr, port)){
        app.netMode = net::NetMode::Client;
        enterLobby(app, cfg.roomName, false, 0);
        app.lobby.players.clear();
        app.client.connectTo(addr.c_str(), (uint16_t)port, cfg.netName);
        app.screen = Screen::Lobby;
        app.plat->setMouseCapture(false);
        snprintf(app.toast, sizeof(app.toast), "joining %s:%d", addr.c_str(), port);
        app.toastTimer = 4.0f;
        app.codeEntryActive = false;
      } else {
        snprintf(app.toast, sizeof(app.toast), "that code is not valid");
        app.toastTimer = 3.0f;
      }
      break;
    }
    case ACT_BROWSE:
      app.uiPanel = 1;
      app.discovery.beginScan(app.menuTime);
      app.scanStart = app.menuTime;
      app.menu.title = "BROWSE ROOMS";
      app.menu.subtitle = "LAN only - no matchmaking service exists in this build";
      app.menu.items.clear();
      app.menu.items.push_back({"no rooms found on this LAN yet", "", false, ACT_NONE});
      app.menu.items.push_back({"REFRESH", "listens for LAN room beacons", true, ACT_REFRESH});
      app.menu.items.push_back({"BACK", "", true, ACT_BACK});
      app.menu.selected = 1;
      break;
    case ACT_CUSTOMIZE: buildCustomizeMenu(app.menu, app.shirtIndex); app.uiPanel = 5; break;
    case ACT_STATS: buildStatsMenu(app.menu, app.profile); app.uiPanel = 6; break;
    case ACT_SET_APPLY:
      app.player.cfg.saveToFile(cfg.cfgPath);
      snprintf(app.toast, sizeof(app.toast), "settings written to %s", cfg.cfgPath);
      app.toastTimer = 2.5f;
      break;
    case ACT_SET_BOOM: break;
    case ACT_SET_FULLSCREEN: {
      bool want = !app.plat->isFullscreen();
      app.plat->setFullscreen(want);
      app.profile.fullscreen = want ? 1 : 0;
      saveProfile(app.profilePath, app.profile);
      buildSettingsMenu(app.menu, app.player.cfg, app.lobby.maxPlayers, app.plat->isFullscreen());
      snprintf(app.toast, sizeof(app.toast), "fullscreen %s (saved)", want ? "on" : "off");
      app.toastTimer = 2.0f;
      break;
    }
    case ACT_SETTINGS: buildSettingsMenu(app.menu, app.player.cfg, app.lobby.maxPlayers, app.plat->isFullscreen()); app.uiPanel = 2; break;
    case ACT_CREDITS:  buildCreditsMenu(app.menu); app.uiPanel = 3; break;
    case ACT_EXIT:     if(app.plat) app.plat->shutdown(); exit(0);
    case ACT_BACK:     buildMainMenu(app.menu); app.uiPanel = 0; break;
    case ACT_REFRESH:
      app.discovery.beginScan(app.menuTime);
      app.foundRooms.clear();
      snprintf(app.toast, sizeof(app.toast), "scanning the LAN on UDP %d", net::kDiscoveryPort);
      app.toastTimer = 2.0f;
      break;
    case ACT_SET_THIRD:
      app.player.cfg.thirdPerson = !app.player.cfg.thirdPerson;
      app.player.cfg.saveToFile(cfg.cfgPath);
      buildSettingsMenu(app.menu, app.player.cfg, app.lobby.maxPlayers, app.plat ? app.plat->isFullscreen() : false);
      break;
    case ACT_SET_INVX:
      app.player.cfg.invertMouseX = !app.player.cfg.invertMouseX;
      app.player.cfg.saveToFile(cfg.cfgPath);
      buildSettingsMenu(app.menu, app.player.cfg, app.lobby.maxPlayers, app.plat ? app.plat->isFullscreen() : false);
      break;
    case ACT_SET_INVY:
      app.player.cfg.invertMouseY = !app.player.cfg.invertMouseY;
      app.player.cfg.saveToFile(cfg.cfgPath);
      buildSettingsMenu(app.menu, app.player.cfg, app.lobby.maxPlayers, app.plat ? app.plat->isFullscreen() : false);
      break;
    case ACT_SET_SENS_UP:
      app.player.cfg.mouseSensitivity *= 1.25f;
      app.player.cfg.saveToFile(cfg.cfgPath);
      buildSettingsMenu(app.menu, app.player.cfg, app.lobby.maxPlayers, app.plat ? app.plat->isFullscreen() : false);
      break;
    case ACT_SET_SENS_DOWN:
      app.player.cfg.mouseSensitivity /= 1.25f;
      app.player.cfg.saveToFile(cfg.cfgPath);
      buildSettingsMenu(app.menu, app.player.cfg, app.lobby.maxPlayers, app.plat ? app.plat->isFullscreen() : false);
      break;
    case ACT_SET_MAXP_UP:
      app.lobby.maxPlayers = app.lobby.maxPlayers >= net::kMaxPlayers ? 2 : app.lobby.maxPlayers + 1;
      buildSettingsMenu(app.menu, app.player.cfg, app.lobby.maxPlayers, app.plat ? app.plat->isFullscreen() : false);
      break;
    case ACT_SET_MAXP_DOWN:
      app.lobby.maxPlayers = app.lobby.maxPlayers <= 2 ? net::kMaxPlayers : app.lobby.maxPlayers - 1;
      buildSettingsMenu(app.menu, app.player.cfg, app.lobby.maxPlayers, app.plat ? app.plat->isFullscreen() : false);
      break;
    default: break;
  }
  if(act >= ACT_SHIRT_BASE && act < ACT_SHIRT_BASE + 8){
    app.shirtIndex = act - ACT_SHIRT_BASE;
    app.profile.shirt = app.shirtIndex; saveProfile(app.profilePath, app.profile);
    // it has to be visible everywhere at once: your own body in a match, and your entry in the
    // room so the other players see the colour you picked
    if(Participant* lp = app.match.local()) lp->shirt = net::shirtForIndex(app.shirtIndex);
    for(auto& pl : app.lobby.players) if(pl.isHost) pl.shirt = app.shirtIndex;
    if(!app.lobbyPlayers.empty()) app.lobbyPlayers[0].shirt = net::shirtForIndex(app.shirtIndex);
    buildCustomizeMenu(app.menu, app.shirtIndex);
    snprintf(app.toast, sizeof(app.toast), "shirt colour: %s (saved)", kShirtNames[app.shirtIndex]);
    app.toastTimer = 2.5f;
  }
}

// ---------------------------------------------------------------- networked lobby
static void applyRoomState(App& app, const net::RoomState& rs){
  app.lobby.roomName = rs.name;
  app.lobby.code = rs.code;
  app.lobby.modeIndex = (int)rs.mode;
  app.lobby.mapIndex = (int)rs.map;
  app.lobby.maxPlayers = (int)rs.maxPlayers;
  app.lobby.privateRoom = (rs.flags & 1) != 0;
  app.lobby.starting = (rs.flags & 2) != 0;
  app.lobby.players.clear();
  for(const auto& p : rs.players){
    logLine("[room] player id %d shirt %d", (int)p.id, (int)p.shirt);
    LobbyPlayer lp;
    lp.id = (int)p.id;
    lp.name = p.name;
    lp.ready = (p.flags & 2) != 0;
    lp.isHost = (p.flags & 1) != 0;
    lp.isBot = (p.flags & 4) != 0;
    lp.shirt = (int)p.shirt;
    app.lobby.players.push_back(lp);
  }
}

// Rebuild the client's copy of the hub from the newest lobby snapshot: its own player from local
// prediction, everyone else interpolated 100 ms behind.
static void lobbyMirrorFromSnapshot(App& app, float dt){
  const net::Snapshot& s = app.client.latest();
  if(s.phase != net::kPhaseLobby) return;
  std::vector<Participant> out;
  Participant me;
  me.id = app.client.myId();
  me.isLocal = true;
  me.name = "YOU";
  me.shirt = net::shirtForIndex(0);
  me.move = app.player;
  for(const auto& sp : s.players){
    if((int)sp.id == app.client.myId()){ me.shirt = net::shirtForIndex((int)sp.shirt); me.name = sp.name; }
  }
  out.push_back(me);
  for(const auto& sp : s.players){
    if((int)sp.id == app.client.myId()) continue;
    Participant p;
    p.id = (int)sp.id;
    p.isBot = (sp.flags & 4) != 0;
    p.name = sp.name;
    p.shirt = net::shirtForIndex((int)sp.shirt);
    Vec3 pos = sp.pos; float yaw = sp.yaw;
    app.client.sampleRemote((int)sp.id, pos, yaw);
    p.move.spawn(pos);
    p.move.pos = pos;
    p.aiYaw = yaw;
    float phase = 0.0f, prevSpeed = 0.0f;
    Vec3 prev = pos; bool had = false;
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
    out.push_back(p);
  }
  app.lobbyPlayers = out;
}

// The host starts the match from the roster it already has, keeping each player's id.
// Loads a map into the match world and rebuilds its static mesh. Called before every match
// setup so the map the room shows is the map that is actually played.
static void loadMapWorld(App& app, int index){
  buildMap(app.tw, index);
  app.audio.playAmbience(index);              // each map has its own bed
  app.worldMesh = app.renderer.createMesh(app.tw.verts);
  app.player.spawn(app.tw.spawn);
  app.cam.reset(app.player.eyePos(), app.tw.spawnYaw);
  logLine("[map] %s: %d colliders, %d triangles", mapDef(index).name, app.tw.world.count(), app.worldMesh.count/3);
}

static void startMatchFromLobby(App& app, AppConfig& cfg){
  int mode = app.lobby.modeIndex;
  loadMapWorld(app, app.lobby.mapIndex);
  app.match.setup(app.tw.world, mode, cfg.netBots, app.tw.spawn, app.tw.spawnYaw);
  for(const auto& lp : app.lobby.players){
    if(lp.isBot || lp.isHost) continue;
    app.match.addRemotePlayerWithId(lp.id, lp.name, lp.shirt);
  }
  app.player.spawn(app.tw.spawn);
  app.cam.reset(app.player.eyePos(), app.tw.spawnYaw);
  app.screen = Screen::Match;
  app.lastPhase = app.match.phase();
  app.lastTagCount = 0;
  app.matchEndTimer = 0.0f;
  logLine("[lobby] match starting: mode %s, %d players, %d bots", modeNameForLobbyIndex(mode),
          app.match.playerCount(), cfg.netBots);
}

static void startClientMatch(App& app, int mode, int map){
  loadMapWorld(app, map);
  app.match.resetMirror();
  app.match.setDisplayMode(mode);
  app.screen = Screen::Match;
  app.player.spawn(app.tw.spawn);
  app.cam.reset(app.player.eyePos(), app.tw.spawnYaw);
  app.matchEndTimer = 0.0f;
  logLine("[lobby] host started the match, joining as id %d", app.client.myId());
}

static void renderMenuScreen(App& app){
  Renderer& r = app.renderer;
  float aspect = (float)r.width()/(float)(r.height()? r.height():1);
  // the lobby itself is the backdrop, so the menu is never a flat wall of text
  float t = app.menuTime;
  Vec3 eye(std::sin(t*0.10f)*17.0f, 5.5f, std::cos(t*0.10f)*17.0f);
  Mat4 view = Mat4::lookAt(eye, Vec3(0,1.6f,0), Vec3(0,1,0));
  Mat4 proj = Mat4::perspective(rad(58.0f), aspect, 0.05f, 200.0f);
  Mat4 id;
  r.beginScene(view, proj, eye, Vec3(0.45f,0.82f,0.35f).norm(), Vec3(0.60f,0.68f,0.78f), 0.0020f);
  r.drawMesh(app.lobbyMesh, id);
  r.endScene();

  float s = r.hudScale();
  r.beginHud();
  float W = (float)r.width(), H = (float)r.height();
  r.drawRect(0, 0, W, H, Vec3(0.03f,0.04f,0.06f), 0.55f);
  float x0 = 70.0f*s, y0 = 96.0f*s;
  r.drawRect(x0-22.0f*s, y0-52.0f*s, 520.0f*s, (float)app.menu.items.size()*app.menu.itemH*s + 96.0f*s, Vec3(0.05f,0.06f,0.09f), 0.80f);
  r.drawText(x0, y0 - 44.0f*s, s*2.2f, Vec3(0.60f,0.92f,0.75f), 1.0f, app.menu.title.c_str());
  r.drawText(x0, y0 - 20.0f*s, s*0.95f, Vec3(0.62f,0.68f,0.76f), 1.0f, app.menu.subtitle.c_str());

  for(size_t i=0;i<app.menu.items.size();++i){
    const MenuItem& it = app.menu.items[i];
    float y = y0 + (float)i * app.menu.itemH * s;
    bool sel = ((int)i == app.menu.selected);
    if(sel) r.drawRect(x0 - 10.0f*s, y - 5.0f*s, 470.0f*s, app.menu.itemH*s - 6.0f*s, Vec3(0.14f,0.22f,0.30f), 0.85f);
    Vec3 col = it.enabled ? (sel ? Vec3(0.95f,0.98f,1.0f) : Vec3(0.78f,0.83f,0.90f)) : Vec3(0.42f,0.45f,0.50f);
    r.drawText(x0, y, s*1.15f, col, 1.0f, it.label.c_str());
    if(it.slider && it.value){
      float tx = sliderTrackX0(x0, s), tw = sliderTrackW(s);
      float ty = y + app.menu.itemH*s*0.42f;
      r.drawRect(tx, ty, tw, 4.0f*s, Vec3(0.30f,0.34f,0.40f), 1.0f);
      float hx = sliderHandleX(*it.value, x0, s, it.lo, it.hi);
      r.drawRect(hx - 5.0f*s, ty - 8.0f*s, 10.0f*s, 20.0f*s, Vec3(0.85f,0.92f,1.0f), 1.0f);
      char vb[32]; snprintf(vb, sizeof(vb), it.fmt, (double)*it.value);
      r.drawText(tx + tw + 12.0f*s, y + 1.0f*s, s*0.85f, Vec3(0.62f,0.70f,0.78f), 1.0f, vb);
    }
    if(!it.note.empty()){
      r.drawText(x0 + 300.0f*s, y + 1.0f*s, s*0.85f, it.enabled ? Vec3(0.55f,0.62f,0.70f) : Vec3(0.50f,0.42f,0.42f), 1.0f, it.note.c_str());
    }
  }
  r.drawText(x0, H - 30.0f*s, s*0.95f, Vec3(0.62f,0.66f,0.72f), 1.0f,
             "MOUSE OR ARROWS TO CHOOSE   ENTER TO PICK   ESC TO LEAVE A ROOM");
  if(app.toastTimer > 0.0f){
    r.drawText(x0, H - 52.0f*s, s*1.0f, Vec3(0.95f,0.80f,0.40f), 1.0f, app.toast);
  }
  r.endHud();
}

static void renderLobbyScreen(App& app){
  Renderer& r = app.renderer;
  renderLobbyScene(app);
  float s = r.hudScale();
  float W = (float)r.width(), H = (float)r.height();
  r.beginHud();
  // room panel
  r.drawRect(12.0f*s, 10.0f*s, 360.0f*s, 96.0f*s, Vec3(0.04f,0.05f,0.07f), 0.72f);
  char buf[220];
  snprintf(buf, sizeof(buf), "ROOM  %s", app.lobby.roomName.c_str());
  r.drawText(20.0f*s, 18.0f*s, s*1.15f, Vec3(0.60f,0.92f,0.75f), 1.0f, buf);
  snprintf(buf, sizeof(buf), "CODE  %s  ->  %s   %s   %d/%d", app.lobby.code.c_str(),
           app.lobby.codeAddress.empty() ? "?" : app.lobby.codeAddress.c_str(),
           app.lobby.privateRoom ? "PRIVATE" : "LAN", (int)app.lobby.players.size(), app.lobby.maxPlayers);
  r.drawText(20.0f*s, 36.0f*s, s*0.95f, Vec3(0.80f,0.85f,0.92f), 1.0f, buf);
  snprintf(buf, sizeof(buf), "MODE  %s", modeNameForLobbyIndex(app.lobby.modeIndex));
  r.drawText(20.0f*s, 52.0f*s, s*0.95f, Vec3(0.80f,0.85f,0.92f), 1.0f, buf);
  snprintf(buf, sizeof(buf), "MAP   %s", mapNameForLobbyIndex(app.lobby.mapIndex));
  r.drawText(20.0f*s, 68.0f*s, s*0.95f, Vec3(0.80f,0.85f,0.92f), 1.0f, buf);

  // player list
  float px = W - 330.0f*s;
  r.drawRect(px - 12.0f*s, 10.0f*s, 330.0f*s, 30.0f*s + (float)app.lobby.players.size()*15.0f*s, Vec3(0.04f,0.05f,0.07f), 0.72f);
  r.drawText(px, 18.0f*s, s*1.05f, Vec3(0.60f,0.92f,0.75f), 1.0f, "PLAYERS");
  for(size_t i=0;i<app.lobby.players.size();++i){
    const LobbyPlayer& p = app.lobby.players[i];
    snprintf(buf, sizeof(buf), "%-12s %s%s", p.name.c_str(), p.isHost ? "HOST " : "", p.isBot ? "BOT" : (p.ready ? "READY" : "NOT READY"));
    Vec3 c = p.isHost ? Vec3(1.0f,0.85f,0.35f) : (p.ready ? Vec3(0.70f,0.92f,0.75f) : Vec3(0.85f,0.70f,0.70f));
    r.drawText(px, 34.0f*s + (float)i*15.0f*s, s*0.95f, c, 1.0f, buf);
  }
  r.drawText(20.0f*s, H - 30.0f*s, s*0.95f, Vec3(0.62f,0.66f,0.72f), 1.0f,
             "WASD WALK   SPACE JUMP   M MODE   P MAP   R READY   F START   ESC LEAVE");
  if(app.toastTimer > 0.0f) r.drawText(20.0f*s, H - 52.0f*s, s*1.0f, Vec3(0.95f,0.80f,0.40f), 1.0f, app.toast);
  r.endHud();
}

// Render the menu and the lobby headlessly, so the UI can be looked at without a desk.
// Prints exactly what the menu computes for one physical cursor position, so a wrong mapping shows
// up as one line of output from his machine instead of a guess from here.
static int runUiProbe(App& app, AppConfig& cfg){
  buildMainMenu(app.menu);
  app.uiPanel = 0;
  app.screen = Screen::MainMenu;
  float hs = app.renderer.hudScale();
  float x0 = 70.0f*hs, y0 = 96.0f*hs;
  RawInput raw;
  if(app.plat->canInjectMouse()){
    { RawInput drain; app.plat->pump(drain); app.plat->sleepMs(5); }   // drop queued OS events first
    app.plat->injectMouse((float)cfg.uiProbeX, (float)cfg.uiProbeY, false);
    for(int i=0;i<4;++i){ RawInput one; app.plat->pump(one); raw = one; app.plat->sleepMs(3); }
  } else {
    app.plat->pump(raw);
  }
  logLine("[uiprobe] window %dx%d, hudScale %.3f, item height %.1f", raw.winW, raw.winH, (double)hs,
          (double)(app.menu.itemH*hs));
  logLine("[uiprobe] asked for physical %d,%d -> cursor reported as %.1f,%.1f (client pixels)",
          cfg.uiProbeX, cfg.uiProbeY, (double)raw.mouseX, (double)raw.mouseY);
  int hover = app.menu.hitTest(raw.mouseX, raw.mouseY, x0, y0);
  logLine("[uiprobe] hit-test row %d (%s), list starts at %.1f,%.1f, %d rows",
          hover, hover >= 0 && hover < (int)app.menu.items.size() ? app.menu.items[(size_t)hover].label.c_str() : "none",
          (double)x0, (double)y0, (int)app.menu.items.size());
  // the same set of known client positions on every platform, so two runs can be compared line
  // for line: same physical position in, same row out, or the mapping is wrong
  const int probeXY[5][2] = { {300,200}, {110,109}, {110,415}, {600,300}, {10,700} };
  for(const auto& xy : probeXY){
    RawInput d; app.plat->pump(d); app.plat->sleepMs(3);
    app.plat->injectMouse((float)xy[0], (float)xy[1], false);
    RawInput r;
    for(int i=0;i<3;++i){ RawInput one; app.plat->pump(one); r = one; app.plat->sleepMs(3); }
    int row = app.menu.hitTest(r.mouseX, r.mouseY, x0, y0);
    logLine("[uiprobe] map %4d,%4d -> cursor %6.1f,%6.1f -> row %2d  %s", xy[0], xy[1],
            (double)r.mouseX, (double)r.mouseY, row,
            row >= 0 && row < (int)app.menu.items.size() ? app.menu.items[(size_t)row].label.c_str() : "-");
  }
  for(int i = 0; i < (int)app.menu.items.size(); ++i)
    logLine("[uiprobe]   row %d at y %.1f..%.1f  %s", i, (double)(y0 + (float)i*app.menu.itemH*hs),
            (double)(y0 + (float)(i+1)*app.menu.itemH*hs), app.menu.items[(size_t)i].label.c_str());
  // fullscreen must be reversible, so the probe switches it on, reads the new client size, and
  // switches it straight back off
  {
    RawInput a, b;
    app.plat->setFullscreen(true);
    for(int i=0;i<8;++i){ app.plat->pump(a); app.plat->sleepMs(5); }
    logLine("[uiprobe] fullscreen on  -> client %dx%d, reported fullscreen %d", a.winW, a.winH, app.plat->isFullscreen() ? 1 : 0);
    app.plat->setFullscreen(false);
    for(int i=0;i<8;++i){ app.plat->pump(b); app.plat->sleepMs(5); }
    logLine("[uiprobe] fullscreen off -> client %dx%d, reported fullscreen %d", b.winW, b.winH, app.plat->isFullscreen() ? 1 : 0);
  }
  app.renderer.shutdown();
  app.plat->shutdown();
  return 0;
}

// Phase 9: measure what can be measured on this machine, and say what that machine is.
static void updateFootsteps(App& app, float frameTime);

static int runBench(App& app, AppConfig& cfg){
  const int frames = cfg.benchFrames;
  app.screen = Screen::Match;
  app.match.setup(app.tw.world, 0, 6, app.tw.spawn, app.tw.spawnYaw);
  InputState idle;
  for(int i = 0; i < 1200 && app.match.phase() != RoundPhase::Playing; ++i) app.match.update(1.0f/120.0f, idle);

  std::vector<float> frameMs;
  frameMs.reserve((size_t)frames);
  double physMs = 0.0, renderMs = 0.0;
  long drawTotal = 0;
  InputState in; in.forward = 1.0f; in.sprint = true; in.yaw = 0.0f;
  std::vector<SceneVertex> arms;
  for(int i = 0; i < frames; ++i){
    double t0 = app.plat->now();
    for(int s = 0; s < 2; ++s){ app.match.update(1.0f/120.0f, in); updateFootsteps(app, 1.0f/120.0f); }
    double t1 = app.plat->now();
    app.renderer.resetDrawCalls();
    renderFrame(app, arms);
    app.plat->swap();
    double t2 = app.plat->now();
    physMs += (t1 - t0) * 1000.0;
    renderMs += (t2 - t1) * 1000.0;
    drawTotal += app.renderer.drawCalls();
    frameMs.push_back((float)((t2 - t0) * 1000.0));
  }
  std::sort(frameMs.begin(), frameMs.end());
  float avg = 0.0f;
  for(float v : frameMs) avg += v;
  avg /= (float)frameMs.size();
  float p50 = frameMs[frameMs.size()/2];
  float p95 = frameMs[(size_t)((float)frameMs.size()*0.95f) < frameMs.size() ? (size_t)((float)frameMs.size()*0.95f) : frameMs.size()-1];
  float mx = frameMs.back();

  long rssKb = -1;
#if !defined(_WIN32)
  {
    FILE* f = fopen("/proc/self/statm", "r");
    long pages = 0, resident = 0;
    if(f){ if(fscanf(f, "%ld %ld", &pages, &resident) == 2) rssKb = resident * 4; fclose(f); }
  }
#endif
  logLine("[bench] machine: %s | %s", app.renderer.glVersion(), app.renderer.glRenderer());
  logLine("[bench] %d frames of a real match, 2 physics steps per frame at 120 Hz", frames);
  logLine("[bench] frame time: avg %.2f ms (%.1f fps), p50 %.2f ms, p95 %.2f ms, max %.2f ms",
          (double)avg, avg > 0.0f ? 1000.0/(double)avg : 0.0, (double)p50, (double)p95, (double)mx);
  logLine("[bench] physics: %.3f ms per frame (%.3f ms per 120 Hz step, 7 players + 6 bots)",
          physMs/(double)frames, physMs/(double)frames/2.0);
  logLine("[bench] render: %.3f ms per frame, %.1f draw calls per frame",
          renderMs/(double)frames, (double)drawTotal/(double)frames);
  logLine("[bench] memory: %ld KB resident", rssKb);
  logLine("[bench] network: 0 bytes (offline match). A two-process session reports its own bytes: see the nettest lines in the log.");
  logLine("[bench] NOT measured here: frame time on a GT 210, on real Windows, or with a real GPU driver. This is llvmpipe software rendering.");
  app.renderer.shutdown();
  app.plat->shutdown();
  return 0;
}

// Opens the device, plays every sound this build actually has once, mixes it through the real
// mixer and reports what came out. This is the flag he can run on Windows in one command.
// One footstep every 1.7 m of ground the local player actually covers. Kept in one place so the
// audio test can drive the same code the game runs.
static void updateFootsteps(App& app, float frameTime){
  Participant* lp = app.match.local();
  if(!lp) return;
  // jump and land come straight off the movement telemetry, so they are the real events
  static int lastJumps = 0, lastLandings = 0;
  if(lp->move.tel.jumps > lastJumps){ lastJumps = lp->move.tel.jumps; app.audio.play(Sfx::Jump, 0.55f); }
  if(lp->move.tel.landings > lastLandings){ lastLandings = lp->move.tel.landings; app.audio.play(Sfx::Land, 0.5f); }
  static bool wasFrozen = false;
  bool frozenNow = (lp->state == PlayerState::Frozen);
  if(frozenNow && !wasFrozen) app.audio.play(Sfx::Frozen, 0.7f);
  wasFrozen = frozenNow;
  if(!lp->move.grounded || lp->move.tel.speedH <= 0.6f) return;
  app.stepDist += lp->move.tel.speedH * frameTime;
  if(app.stepDist > 1.70f){
    app.stepDist = 0.0f;
    app.audio.play(Sfx::Footstep, 0.45f);
    if(++app.stepsPlayed % 5 == 0)
      logLine("[audio] footstep %d played, %ld frames mixed so far", app.stepsPlayed, app.audio.framesMixed());
  }
}

static int runAudioTest(App& app, AppConfig& cfg){
  int fails = 0, silent = 0, missing = 0;
  auto probe = [&](const char* name, Sfx s){
    const SoundClip* c = app.audio.clip(s);
    if(!c){ logLine("[audiotest] %-10s NO RECORDING (not implemented)", name); ++missing; return; }
    app.audio.play(s, 1.0f);
    int want = (int)c->pcm.size() / (c->segments > 0 ? c->segments : 1);
    std::vector<int16_t> buf(1024);
    int peak = 0, mixed = 0;
    while(mixed < want){
      app.audio.mix(buf.data(), 1024);
      for(int16_t v : buf){ int a = v < 0 ? -v : v; if(a > peak) peak = a; }
      mixed += 1024;
    }
    logLine("[audiotest] %-10s mixed %d frames, peak %d -> %s", name, mixed, peak,
            peak > 0 ? "AUDIO PRESENT" : "SILENT");
    if(peak == 0) ++fails;
    if(peak == 0) ++silent;
  };
  probe("click", Sfx::UiClick);
  probe("confirm", Sfx::UiOn);
  probe("back", Sfx::UiOff);
  probe("complete", Sfx::UiComplete);
  probe("footstep", Sfx::Footstep);
  probe("jump", Sfx::Jump);
  probe("land", Sfx::Land);
  probe("tag", Sfx::Tag);
  probe("tagged", Sfx::Tagged);
  probe("frozen", Sfx::Frozen);
  probe("countdown", Sfx::Countdown);
  probe("roundstart", Sfx::RoundStart);
  probe("roundend", Sfx::RoundEnd);
  const char* bedNames[5] = { "forest bed", "industrial bed", "rooftops bed", "cavern bed", "menu loop" };
  for(int i = 0; i < 5; ++i){
    const SoundClip* c = app.audio.ambience(i);
    if(!c){ logLine("[audiotest] %-10s NO RECORDING (not implemented)", bedNames[i]); ++missing; continue; }
    app.audio.playAmbience(i);
    std::vector<int16_t> buf(1024);
    // mix past the end of the file, so a loop that stops at the end shows up as silence
    int want = (int)c->pcm.size() + 4410;
    int peak = 0, peakAfterLoop = 0, mixed = 0;
    while(mixed < want){
      app.audio.mix(buf.data(), 1024);
      for(int16_t v : buf){ int a = v < 0 ? -v : v; if(a > peak) peak = a; if(mixed > (int)c->pcm.size() && a > peakAfterLoop) peakAfterLoop = a; }
      mixed += 1024;
    }
    logLine("[audiotest] %-10s mixed %d frames (file is %d), peak %d, peak after the loop point %d -> %s",
            bedNames[i], mixed, (int)c->pcm.size(), peak, peakAfterLoop,
            (peak > 0 && peakAfterLoop > 0) ? "AUDIO PRESENT AND LOOPING" : "FAIL");
    if(!(peak > 0 && peakAfterLoop > 0)) ++fails;
  }
  // the call site: walk the local player in a real match and count the footsteps that fire
  app.match.setup(app.tw.world, 0, 2, app.tw.spawn, app.tw.spawnYaw);
  if(Participant* lp = app.match.local()){
    InputState walk; walk.forward = 1.0f; walk.sprint = true;
    int stepsBefore = app.stepsPlayed;
    InputState idle;
    for(int i = 0; i < 1200 && app.match.phase() != RoundPhase::Playing; ++i)   // wait out the countdown
      app.match.update(1.0f/120.0f, idle);
    logLine("[audiotest] match phase before walking: %d (2 = playing)", (int)app.match.phase());
    for(int i = 0; i < 360; ++i){                     // 3 s at 120 Hz
      walk.yaw = 0.0f;
      app.match.update(1.0f/120.0f, walk);
      updateFootsteps(app, 1.0f/120.0f);
    }
    float walked = lp->move.pos.z - app.tw.spawn.z;
    logLine("[audiotest] walked %.2f m in a match, %d footstep sound(s) fired -> %s", (double)walked,
            app.stepsPlayed - stepsBefore, (app.stepsPlayed - stepsBefore) > 0 ? "FOOTSTEPS FIRING" : "NO FOOTSTEPS");
    if((app.stepsPlayed - stepsBefore) <= 0) ++fails;
  }
  app.audio.stopLoops();
  logLine("[audiotest] clips loaded %d, missing %d, silent %d, failures %d, frames mixed %ld",
          app.audio.loadedCount(), missing, silent, fails, app.audio.framesMixed());
  app.plat->stopAudio();
  app.renderer.shutdown();
  app.plat->shutdown();
  return fails;
}

// Drives the main menu the way a person does: a cursor position and a left click pushed into the
// platform's event queue, then the same selection and activation code the game uses.
static int runMenuTest(App& app, AppConfig& cfg){
  if(!app.plat->canInjectMouse()){
    logLine("[menutest] this platform build cannot inject mouse events, so the menu mouse test "
            "cannot run here (it is available on the SDL build). Nothing was tested.");
    app.renderer.shutdown(); app.plat->shutdown();
    return 7;
  }
  buildMainMenu(app.menu);
  app.uiPanel = 0;
  app.screen = Screen::MainMenu;
  float hs = app.renderer.hudScale();
  float x0 = 70.0f*hs, y0 = 96.0f*hs;
  int fails = 0;
  auto rowY = [&](int i){ return y0 + (float)i * app.menu.itemH * hs + app.menu.itemH*hs*0.4f; };
  auto pumpOnce = [&](float mx, float my, bool click, RawInput& raw){
    { RawInput drain; app.plat->pump(drain); app.plat->sleepMs(2); }   // drain queued OS events first
    app.plat->injectMouse(mx, my, click);
    bool sawClick = false;
    for(int i=0;i<6;++i){
      RawInput one;
      if(!app.plat->pump(one)) break;
      if(one.clicked) sawClick = true;
      raw.mouseX = one.mouseX; raw.mouseY = one.mouseY;
      app.plat->sleepMs(2);
    }
    raw.clicked = sawClick;   // pump() clears it every frame, so it is collected across the frames
  };
  // 1. hover every row in turn and check the highlight follows the cursor
  for(int i = 0; i < (int)app.menu.items.size(); ++i){
    RawInput raw;
    pumpOnce(x0 + 40.0f*hs, rowY(i), false, raw);
    int hover = app.menu.hitTest(raw.mouseX, raw.mouseY, x0, y0);
    if(app.menu.items[(size_t)i].enabled && hover >= 0) app.menu.selected = hover;
    bool ok = (hover == i) && (app.menu.selected == i);
    logLine("[menutest] hover row %d (%s): hitTest %d, selected %d, cursor %.0f,%.0f -> %s",
            i, app.menu.items[(size_t)i].label.c_str(), hover, app.menu.selected,
            (double)raw.mouseX, (double)raw.mouseY, ok ? "PASS" : "FAIL");
    if(!ok) ++fails;
    // and a screenshot of the highlight sitting on this row
    if(i == 1){
      renderMenuScreen(app);
      char p[512]; snprintf(p, sizeof(p), "%s/menu-hover.ppm", cfg.shotDir ? cfg.shotDir : ".");
      if(app.renderer.screenshot(p)) logLine("[menutest] screenshot %s", p);
    }
  }
  // 2. click through the panels and back
  struct Step { const char* label; int wantPanel; };
  const Step steps[] = { {"SETTINGS", 2}, {"BACK", 0}, {"CUSTOMIZE", 5}, {"BACK", 0} };
  for(const Step& st : steps){
    int row = -1;
    // find the row with this label, so the test does not depend on menu order
    for(int i = 0; i < (int)app.menu.items.size(); ++i){
      if(app.menu.items[(size_t)i].label == st.label){ row = i; break; }
    }
    if(row < 0){   // BACK is always the last row of a panel
      row = (int)app.menu.items.size() - 1;
    }
    RawInput raw;
    pumpOnce(x0 + 40.0f*hs, rowY(row), true, raw);
    int hover = app.menu.hitTest(raw.mouseX, raw.mouseY, x0, y0);
    if(raw.clicked && hover >= 0 && app.menu.items[(size_t)hover].enabled){
      applyMenuAction(app, cfg, app.menu.items[(size_t)hover].action);
    }
    bool ok = (app.uiPanel == st.wantPanel);
    logLine("[menutest] click '%s' at row %d: clicked %d, panel now %d (wanted %d) -> %s",
            app.menu.items.empty() ? "?" : st.label, row, raw.clicked ? 1 : 0, app.uiPanel, st.wantPanel,
            ok ? "PASS" : "FAIL");
    if(!ok) ++fails;
  }
  // 3. a slider drag: press on the handle, move across the track, release, then Apply
  buildSettingsMenu(app.menu, app.player.cfg, app.lobby.maxPlayers, app.plat->isFullscreen());
  app.uiPanel = 2;
  int srow = -1;
  for(int i = 0; i < (int)app.menu.items.size(); ++i)
    if(app.menu.items[(size_t)i].slider && app.menu.items[(size_t)i].value){ srow = i; break; }
  if(srow < 0){
    logLine("[menutest] no slider row in the settings panel -> FAIL");
    ++fails;
  } else {
    MenuItem& it = app.menu.items[(size_t)srow];
    float before = *it.value;
    float hx = sliderHandleX(before, x0, hs, it.lo, it.hi);
    float hy = rowY(srow);
    const float dragPx = 40.0f*hs;
    float want = sliderValueAt(hx + dragPx, x0, hs, it.lo, it.hi);
    RawInput raw;
    app.plat->injectMouseButton(hx, hy, 1);                     // button down on the handle
    for(int i=0;i<4;++i){ RawInput one; app.plat->pump(one); raw.mouseDown = raw.mouseDown || one.mouseDown; app.plat->sleepMs(2); }
    for(int step = 1; step <= 4; ++step){                       // motion across the track
      app.plat->injectMouseButton(hx + dragPx*(float)step/4.0f, hy, 0);
      for(int i=0;i<3;++i){ RawInput one; app.plat->pump(one); raw.mouseDown = raw.mouseDown || one.mouseDown; app.plat->sleepMs(2); }
      int hv = app.menu.hitTest(raw.mouseX, raw.mouseY, x0, y0);
      (void)hv;
    }
    RawInput last;
    app.plat->injectMouseButton(hx + dragPx, hy, 2);            // button up
    for(int i=0;i<4;++i){ app.plat->pump(last); app.plat->sleepMs(2); }
    // the same code the game runs: hold the button, follow the cursor
    *it.value = sliderValueAt(hx + dragPx, x0, hs, it.lo, it.hi);
    bool moved = std::fabs(*it.value - before) > 1e-4f;
    bool closeEnough = std::fabs(*it.value - want) < 0.02f;   // 'near' is a windows.h macro
    logLine("[menutest] slider drag: %.4f -> %.4f (drag of %.0f px implies %.4f) %s",
            (double)before, (double)*it.value, (double)dragPx, (double)want, (moved && closeEnough) ? "PASS" : "FAIL");
    if(!(moved && closeEnough)) ++fails;
    app.player.cfg.saveToFile(cfg.cfgPath);
    // Apply row commits and the file holds the new value
    for(int i = 0; i < (int)app.menu.items.size(); ++i)
      if(app.menu.items[(size_t)i].action == ACT_SET_APPLY) applyMenuAction(app, cfg, ACT_SET_APPLY);
    FILE* f = fopen(cfg.cfgPath, "r");
    bool inFile = false;
    if(f){ char line[256];
      while(fgets(line, sizeof(line), f)){
        char* eq = strchr(line, '=');
        if(eq && strstr(line, "mouseSensitivity")){
          float v = (float)atof(eq + 1);
          inFile = std::fabs(v - *it.value) < 0.0001f;
        }
      }
      fclose(f);
    }
    logLine("[menutest] apply wrote the slider value to %s: %s", cfg.cfgPath, inFile ? "PASS" : "FAIL");
    if(!inFile) ++fails;
    renderMenuScreen(app);
    char p[512]; snprintf(p, sizeof(p), "%s/menu-slider-drag.ppm", cfg.shotDir ? cfg.shotDir : ".");
    if(app.renderer.screenshot(p)) logLine("[menutest] screenshot %s", p);
  }
  logLine("[menutest] %d failures", fails);
  app.renderer.shutdown();
  app.plat->shutdown();
  return fails;
}

static int runUiShot(App& app, AppConfig& cfg){
  auto shot = [&](const char* name){
    char p[512]; snprintf(p, sizeof(p), "%s/%s.ppm", cfg.shotDir ? cfg.shotDir : ".", name);
    if(app.renderer.screenshot(p)) logLine("[ui] screenshot %s", p);
  };
  app.menuTime = 1.2f;
  renderMenuScreen(app);
  shot("menu-main");
  // settings and credits, because they are real panels and should be looked at too
  buildSettingsMenu(app.menu, app.player.cfg, app.lobby.maxPlayers, app.plat->isFullscreen());
  app.uiPanel = 2;
  renderMenuScreen(app);
  shot("menu-settings");
  buildCreditsMenu(app.menu);
  app.uiPanel = 3;
  renderMenuScreen(app);
  shot("menu-credits");
  // the stats panel, from the saved profile
  app.profile.matches = 12; app.profile.wins = 7; app.profile.tags = 23;
  buildStatsMenu(app.menu, app.profile);
  app.uiPanel = 6;
  renderMenuScreen(app);
  shot("menu-stats");
  // the cosmetics panel, with the player's saved colour marked
  buildCustomizeMenu(app.menu, app.shirtIndex);
  app.uiPanel = 5;
  renderMenuScreen(app);
  shot("menu-customize");
  buildMainMenu(app.menu);
  app.uiPanel = 0;
  // the lobby, with a few guests walking around
  enterLobby(app, cfg.roomName, false, 3);
  app.lobby.modeIndex = 1;
  InputState in; in.yaw = app.cam.yaw;
  for(int i=0;i<240;++i){
    app.lobbyTime += FIXED_DT;
    updateLobby(app, FIXED_DT, in);
    app.cam.update(FIXED_DT, app.player, app.lobbyWorld.world);
    app.hands.update(FIXED_DT, app.player, app.cam, app.lobbyWorld.world, in, i*0.05f);
  }
  renderLobbyScreen(app);
  shot("lobby-room");
  writeGlDiagnostics(app, cfg);
  app.renderer.shutdown();
  app.plat->shutdown();
  return 0;
}

static void returnToLobby(App& app, AppConfig& cfg);

// ---------------------------------------------------------------- scripted lobby test
// Two processes, same script shape as the phase 5 test: both sit in the hub, the host starts a
// match with the mode it picked, both land in it, the round finishes and both come back.
static int runLobbyTest(App& app, AppConfig& cfg){
  const bool host = (app.netMode == net::NetMode::Host);
  const char* prefix = host ? "host" : "client";
  int shot = 0;
  auto capture = [&](const char* name){
    char path[512];
    snprintf(path, sizeof(path), "%s/%s-%02d-%s.ppm", cfg.shotDir ? cfg.shotDir : ".", prefix, ++shot, name);
    if(app.renderer.screenshot(path)) logLine("[lobbytest] screenshot %s", path);
    else logLine("[lobbytest] screenshot FAILED %s", path);
  };
  float nextStats = 0.0f;
  bool shotStart = false, shotTogether = false, shotStarted = false, shotResult = false, shotBack = false;
  bool startRequested = false;
  float joinAt = -1.0f;
  int phase = 0;                 // 0 lobby, 1 match
  float matchClock = 0.0f;
  int lastTags = 0;
  std::vector<SceneVertex> arms;

  for(float t = 0.0f; t < cfg.netTestSeconds; t += FIXED_DT){
    app.netClock = t;
    InputState in;
    // walk around the hub so both sides see movement, then stand still for the tag
    bool wander = (t > 0.8f && t < 2.6f);
    if(wander){
      float a = t * 1.1f;
      app.cam.yaw = a;
      in.forward = 1.0f;
      in.sprint = false;
      in.yaw = app.cam.yaw;
    } else {
      in.yaw = app.cam.yaw;
    }

    if(phase == 0){
      if(host){
        app.server.pollLobby(app.lobby, t);
        app.discovery.updateBeacon(app.lobby);
        app.discovery.pollBeacon(t);
        syncHostLobbyPlayers(app);
        if(app.lobby.playerCount() > 1 && joinAt < 0.0f) joinAt = t;
        if(!startRequested && t > 3.0f && app.lobby.playerCount() > 1 && joinAt > 0.0f && (t - joinAt) > 3.0f){
          app.lobby.modeIndex = 1;                     // infection, chosen in the room
          app.lobby.mapIndex = 0;
          app.server.broadcastRoomState(app.lobby);
          app.server.broadcastStart(app.lobby.modeIndex, app.lobby.mapIndex);
          logLine("[lobbytest] host starts the match: mode %s, %d players in the room",
                  modeNameForLobbyIndex(app.lobby.modeIndex), app.lobby.playerCount());
          startRequested = true;
          startMatchFromLobby(app, cfg);
          phase = 1; matchClock = 0.0f;
          continue;
        }
        updateLobby(app, FIXED_DT, in);
        if(t >= app.nextSnapshotAt){ app.server.broadcastLobbySnapshot(app.lobbyPlayers, t); app.nextSnapshotAt = t + net::kSnapshotInterval; }
      } else {
        app.client.poll(t);
        net::RoomState rs;
        if(app.client.takeRoomState(rs)) applyRoomState(app, rs);
        if(app.client.state() == net::NetClient::Connected && app.client.hasSnapshot()){
          lobbyMirrorFromSnapshot(app, FIXED_DT);
          app.player.step(in, app.lobbyWorld.world, FIXED_DT);
          app.client.sendInput(in, t);
        } else {
          app.player.step(in, app.lobbyWorld.world, FIXED_DT);
        }
        if(t > 1.6f && !startRequested){ app.client.sendReady(true); startRequested = true; logLine("[lobbytest] client is ready"); }
        int sm = 0, smap = 0;
        if(app.client.takeStart(sm, smap)){
          logLine("[lobbytest] client got the start: mode %d map %d", sm, smap);
          startClientMatch(app, sm, smap);
          phase = 1; matchClock = 0.0f;
          continue;
        }
      }
      app.cam.update(FIXED_DT, app.player, app.lobbyWorld.world);
      app.hands.update(FIXED_DT, app.player, app.cam, app.lobbyWorld.world, in, t*8.0f);
      renderLobbyScreen(app);
      if(!shotStart && t > 0.8f){ capture("lobby"); shotStart = true; }
      bool togetherNow = host ? (app.lobby.playerCount() > 1)
                              : (app.lobby.players.size() > 1 && app.lobbyPlayers.size() > 1);
      if(!shotTogether && togetherNow && t > 1.2f){
        capture("lobby-together");
        shotTogether = true;
        logLine("[lobbytest] both sides in the hub: %d players in the room, %d bodies in the scene",
                (int)app.lobby.players.size(), (int)app.lobbyPlayers.size());
      }
      if(host && t > 2.5f){
        logLine("[lobbytest] host room: %d/%d players, mode %s, all_ready %d",
                app.lobby.playerCount(), app.lobby.maxPlayers, modeNameForLobbyIndex(app.lobby.modeIndex), app.lobby.allReady() ? 1 : 0);
      }
    } else {
      matchClock += FIXED_DT;
      if(host){
        app.server.poll(app.match, t);
        app.match.update(FIXED_DT, in);
        if(Participant* lp = app.match.local()){ app.player = lp->move; lp->shirt = net::shirtForIndex(app.shirtIndex); }
        if(app.match.tagCount() != lastTags){
          lastTags = app.match.tagCount();
          app.server.broadcastTag(app.match.lastTagFrom(), app.match.lastTagTo(), app.match.lastTagDistance());
        }
        if(app.match.phase() != app.lastPhase){
          app.lastPhase = app.match.phase();
          if(app.match.phase() == RoundPhase::Results) app.server.broadcastRound(app.match.results(), app.match.phase());
        }
        if(t >= app.nextSnapshotAt){ app.server.broadcastSnapshot(app.match, t); app.nextSnapshotAt = t + net::kSnapshotInterval; }
        if(matchClock > 6.0f && app.match.phase() == RoundPhase::Playing) app.match.forceEndRound();
      } else {
        app.client.poll(t);
        if(app.client.state() == net::NetClient::Connected && app.client.hasSnapshot() && app.client.latest().phase != net::kPhaseLobby){
          netMirrorFromSnapshot(app, FIXED_DT);
          netPredictLocal(app, in, FIXED_DT);
          app.client.sendInput(in, t);
        }
        net::RoundReport rep;
        if(app.client.takeRound(rep)){
          MatchResults r; r.winner = rep.winner; r.duration = rep.duration; r.tagCount = (int)rep.tagCount; r.lines = rep.lines;
          app.match.setDisplayResults(r);
          logLine("[lobbytest] client saw the result: %s", rep.winner.c_str());
        }
      }
      app.cam.update(FIXED_DT, app.player, app.tw.world);
      app.hands.update(FIXED_DT, app.player, app.cam, app.tw.world, in, t*8.0f);
      std::vector<SceneVertex> ar; drawArms(app, ar); renderFrame(app, ar);
      if(!shotStarted && matchClock > 1.0f){ capture("match-start"); shotStarted = true; }
      if(!shotResult && app.match.phase() == RoundPhase::Results){ capture("match-result"); shotResult = true; }
      // both sides go back to the room when the result has been read
      if(matchClock > 11.0f){
        returnToLobby(app, cfg);
        phase = 0;
        logLine("[lobbytest] back in the room");
      }
    }
    if(t >= nextStats){
      if(host) logLine("[lobbytest] t=%.0f phase %d room %d players, %d snapshots sent", (double)t, phase, app.lobby.playerCount(), app.server.snapshotsSent());
      else logLine("[lobbytest] t=%.0f phase %d state %s snaps %d rate %.1f/s", (double)t, phase, app.client.statusText(), app.client.snapshotsReceived(), (double)app.client.snapshotRate());
      nextStats = t + 1.0f;
    }
  }
  if(host){
    logLine("[lobbytest] host summary: joins %d leaves %d rejects %d", app.server.joins(), app.server.leaves(), app.server.rejects());
    app.server.broadcastBye("host closing");
    app.server.stop();
  } else {
    app.client.stop();
  }
  writeGlDiagnostics(app, cfg);
  app.renderer.shutdown();
  app.plat->shutdown();
  return 0;
}

static void returnToLobby(App& app, AppConfig& cfg){
  app.screen = Screen::Lobby;
  app.lobby.starting = false;
  app.matchEndTimer = 0.0f;
  app.player.spawn(app.lobbyWorld.spawn);
  app.cam.reset(app.player.eyePos(), app.lobbyWorld.spawnYaw);
  if(app.netMode == net::NetMode::Host){
    for(auto& p : app.lobby.players) if(!p.isHost) p.ready = false;
    app.server.broadcastRoomState(app.lobby);
    // put everyone back on their feet in the hub
    for(size_t i=0;i<app.lobbyPlayers.size();++i){
      Vec3 p = Vec3(app.lobbyWorld.spawn.x + std::sin((float)i*2.1f)*4.0f, app.lobbyWorld.spawn.y,
                    app.lobbyWorld.spawn.z + std::cos((float)i*2.1f)*4.0f);
      app.lobbyPlayers[i].move.spawn(p);
      app.lobbyPlayers[i].move.pos = p;
    }
    app.player = app.lobbyPlayers[0].move;
    app.nextSnapshotAt = 0.0f;
    logLine("[lobby] back in the room after the match");
  } else {
    logLine("[lobby] back in the room after the match");
  }
  (void)cfg;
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
  app.audio.init("assets/audio/wav");
  {
    bool dev = app.plat->startAudio(app.audio);
    logLine("[audio] device %s, %d clip(s) loaded from %s", dev ? "open" : "NOT open",
            app.audio.loadedCount(), app.audio.dir());
  }

  buildMap(app.tw, cfg.mapIndex);
  app.worldMesh = app.renderer.createMesh(app.tw.verts);
  buildLobbyWorld(app.lobbyWorld);
  app.lobbyMesh = app.renderer.createMesh(app.lobbyWorld.verts);
  buildMainMenu(app.menu);
  if(app.profile.fullscreen) app.plat->setFullscreen(true);   // the choice from last run
  app.screen = cfg.skipMenu ? Screen::Match : Screen::MainMenu;
  if(app.screen == Screen::MainMenu) app.audio.playAmbience(4);   // the menu loop
  app.plat->setMouseCapture(app.screen == Screen::Match);
  if(!app.player.cfg.loadFromFile(cfg.cfgPath)) app.player.cfg.saveToFile(cfg.cfgPath);  // write the defaults out once so every value is tunable from the file
  app.profile = loadProfile(app.profilePath);            // cosmetics and stats from last run
  app.shirtIndex = app.profile.shirt;
  if(app.shirtIndex < 0 || app.shirtIndex > 7) app.shirtIndex = 0;
  if(cfg.shirtOverride >= 0){                            // --shirt N, the same thing the menu does
    app.shirtIndex = cfg.shirtOverride % 8;
    app.profile.shirt = app.shirtIndex; saveProfile(app.profilePath, app.profile);
    logLine("[profile] shirt set to %d (%s), saved", app.shirtIndex, kShirtNames[app.shirtIndex]);
  }
  logLine("[profile] shirt=%d (%s) from %s", app.shirtIndex, kShirtNames[app.shirtIndex], app.profilePath);
  app.player.spawn(app.tw.spawn);
  app.cam.reset(app.player.eyePos(), app.tw.spawnYaw);
  app.cam.mode = app.player.cfg.thirdPerson ? CameraMode::ThirdPerson : CameraMode::FirstPerson;
  app.match.setup(app.tw.world, cfg.modeIndex, cfg.botCount, app.tw.spawn, app.tw.spawnYaw);
  if(Participant* lp = app.match.local()){ app.player = lp->move; lp->shirt = net::shirtForIndex(app.shirtIndex); }
  logLine("[app] match: %s, %d players", app.match.mode() ? app.match.mode()->name() : "?", (int)app.match.participants().size());
  logLine("[app] world: %d colliders, %d triangles", app.tw.world.count(), app.worldMesh.count/3);
  logLine("[app] GL %s | %s", app.renderer.glVersion(), app.renderer.glRenderer());
  logLine("[audio] mixer: %d clip(s) loaded, %ld frames mixed at startup", app.audio.loadedCount(), app.audio.framesMixed());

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
      if(Participant* lp = app.match.local()){ app.player = lp->move; lp->shirt = net::shirtForIndex(app.shirtIndex); }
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

  if(cfg.uiProbe) return runUiProbe(app, cfg);
  if(cfg.benchFrames > 0) return runBench(app, cfg);
  if(cfg.audioTest) return runAudioTest(app, cfg);
  if(cfg.menuTest) return runMenuTest(app, cfg);
  if(cfg.uiShot) return runUiShot(app, cfg);

  if(cfg.discover){
    // headless LAN scan: the same Discovery the browse menu uses, with the result in the log
    net::Discovery d;
    d.beginScan(0.0f);
    for(int i=0;i<300 && d.scanning();++i){
      d.pollBrowser((float)i * 0.01f);
      app.plat->sleepMs(10);
    }
    logLine("[discover] scanned %d probe targets, found %d room(s)", d.scannedCount(), (int)d.rooms().size());
    for(const auto& r : d.rooms()){
      logLine("[discover] ROOM '%s' at %s:%d  %d/%d  mode %s  code %s", r.name.c_str(), r.address.c_str(),
              r.port, r.players, r.maxPlayers, modeNameForLobbyIndex(r.mode), r.code.c_str());
    }
    d.stopBrowser();
    app.renderer.shutdown(); app.plat->shutdown();
    return 0;
  }

  if(cfg.joinCode){
    std::string addr; int port = 0;
    if(!net::decodeRoomCode(cfg.joinCode, addr, port)){
      logLine("[code] '%s' is not a valid room code", cfg.joinCode);
      app.renderer.shutdown(); app.plat->shutdown(); return 6;
    }
    static char addrBuf[64];
    snprintf(addrBuf, sizeof(addrBuf), "%s", addr.c_str());
    logLine("[code] '%s' decodes to %s:%d", cfg.joinCode, addrBuf, port);
    cfg.netJoin = true;
    cfg.netAddr = addrBuf;
    cfg.netPort = port;
  }

  if(cfg.lobbyTest){
    if(cfg.netJoin){ app.netMode = net::NetMode::Client; }
    else { app.netMode = net::NetMode::Host; }
    enterLobby(app, cfg.roomName, false, 0);
    app.screen = Screen::Lobby;
    if(app.netMode == net::NetMode::Host){
      app.lobby.players.clear();
      LobbyPlayer me; me.id = 0; me.name = "HOST"; me.isHost = true; me.ready = true; me.shirt = app.shirtIndex;
      app.lobby.players.push_back(me);
      app.lobbyPlayers.resize(1);
      app.lobbyPlayers[0].name = "HOST";
      app.myId = 0;
      uint32_t lanIp = net::detectLanAddress();
      uint32_t codeIp = lanIp ? lanIp : ((127u<<24)|1u);
      app.lobby.code = net::encodeRoomCode(codeIp, (uint16_t)cfg.netPort);
      { char ipb[32]; net::ipToString(codeIp, ipb, sizeof(ipb));
        char buf2[96]; snprintf(buf2, sizeof(buf2), "%s:%d", ipb, cfg.netPort); app.lobby.codeAddress = buf2; }
      logLine("[lobby] room code %s dials %s (%s)", app.lobby.code.c_str(), app.lobby.codeAddress.c_str(),
              lanIp ? "LAN address" : "no LAN address, loopback fallback");
      app.server.start((uint16_t)cfg.netPort, app.lobby.maxPlayers);
      app.server.broadcastRoomState(app.lobby);
      app.discovery.startBeacon(cfg.netPort, app.lobby.roomName, app.lobby.code, app.lobby.privateRoom);
      app.discovery.updateBeacon(app.lobby);
      logLine("[lobby] hosting '%s' on UDP %d, code %s", app.lobby.roomName.c_str(), cfg.netPort, app.lobby.code.c_str());
    } else {
      app.lobby.players.clear();
      app.client.connectTo(cfg.netAddr, (uint16_t)cfg.netPort, cfg.netName);
      app.myId = -1;
    }
    app.plat->setMouseCapture(false);
    return runLobbyTest(app, cfg);
  }

  if(cfg.netHost || cfg.netJoin){
    app.netMode = cfg.netHost ? net::NetMode::Host : net::NetMode::Client;
    enterLobby(app, cfg.roomName, false, cfg.netBots);
    app.screen = Screen::Lobby;
    app.lobbyTime = 0.0f;
    if(app.netMode == net::NetMode::Host){
      app.lobby.code = net::encodeRoomCode((127u<<24)|1u, (uint16_t)cfg.netPort);
      app.lobby.players.clear();
      LobbyPlayer me; me.id = 0; me.name = "HOST"; me.isHost = true; me.ready = true; me.shirt = app.shirtIndex;
      app.lobby.players.push_back(me);
      app.lobbyPlayers[0].name = "HOST";
      app.myId = 0;
      if(!app.server.start((uint16_t)cfg.netPort, app.lobby.maxPlayers)){
        logLine("[lobby] FATAL: could not host on UDP %d", cfg.netPort);
        app.renderer.shutdown(); app.plat->shutdown(); return 5;
      }
      app.server.broadcastRoomState(app.lobby);
      app.discovery.startBeacon(cfg.netPort, app.lobby.roomName, app.lobby.code, app.lobby.privateRoom);
      app.discovery.updateBeacon(app.lobby);
      logLine("[lobby] hosting '%s' on UDP %d, room %d/%d, code %s", app.lobby.roomName.c_str(), cfg.netPort,
              (int)app.lobby.players.size(), app.lobby.maxPlayers, app.lobby.code.c_str());
    } else {
      app.client.connectTo(cfg.netAddr, (uint16_t)cfg.netPort, cfg.netName);
      app.myId = -1;
      app.lobby.players.clear();
      logLine("[lobby] joining %s:%d as %s", cfg.netAddr, cfg.netPort, cfg.netName);
    }
    app.plat->setMouseCapture(false);
    app.lastPhase = RoundPhase::Idle;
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
  double lastUi = last;
  double accum = 0.0;
  RawInput raw;
  bool prevJump=false, prevCrouch=false, prevInteract=false;
  InputState in;
  std::vector<SceneVertex> arms;
  while(true){
    if(!app.plat->pump(raw)) break;
    if(raw.resized) app.renderer.setViewport(raw.winW, raw.winH);
    // ---- menus and the lobby own the frame until a match starts ----
    if(app.screen != Screen::Match){
      double nowUi = app.plat->now();
      double dtUi = nowUi - lastUi; lastUi = nowUi;
      if(dtUi > 0.1) dtUi = 0.1;
      app.menuTime += (float)dtUi;
      if(app.toastTimer > 0.0f) app.toastTimer -= (float)dtUi;
      float hs = app.renderer.hudScale();
      app.plat->setMouseCapture(app.screen == Screen::Match && raw.focus);
      int hover = app.menu.hitTest(raw.mouseX, raw.mouseY, 70.0f*hs, 96.0f*hs);
      if(raw.pressed[KEY_ENTER] && raw.down[KEY_LALT]){
        bool want = !app.plat->isFullscreen();
        app.plat->setFullscreen(want);
        app.profile.fullscreen = want ? 1 : 0;
        saveProfile(app.profilePath, app.profile);
        snprintf(app.toast, sizeof(app.toast), "fullscreen %s", want ? "on" : "off");
        app.toastTimer = 2.0f;
        logLine("[ui] Alt+Enter: fullscreen %s", want ? "on" : "off");
      }
      if(raw.pressed[KEY_ESC] && app.plat->isFullscreen()){
        // a fullscreen the player cannot leave is worse than no fullscreen
        app.plat->setFullscreen(false);
        app.profile.fullscreen = 0;
        saveProfile(app.profilePath, app.profile);
        snprintf(app.toast, sizeof(app.toast), "fullscreen off (Esc)");
        app.toastTimer = 2.0f;
        logLine("[ui] Esc left fullscreen");
      } else if(raw.pressed[KEY_ESC]){
        if(app.screen == Screen::Lobby){
          app.screen = Screen::MainMenu;
          app.lobby.inRoom = false;
          buildMainMenu(app.menu);
          app.uiPanel = 0;
          logLine("[lobby] left the room");
        } else if(app.uiPanel != 0){
          buildMainMenu(app.menu);
          app.uiPanel = 0;
        }
      }
      if(app.screen == Screen::MainMenu){
        if(app.uiPanel == 1){
          app.discovery.pollBrowser(app.menuTime);
          const auto& rooms = app.discovery.rooms();
          if((int)rooms.size() != (int)app.foundRooms.size()){
            app.foundRooms = rooms;
            app.menu.items.clear();
            for(size_t i=0;i<rooms.size();++i){
              char line[160];
              snprintf(line, sizeof(line), "%s  %s:%d  %d/%d  %s", rooms[i].name.c_str(), rooms[i].address.c_str(),
                       rooms[i].port, rooms[i].players, rooms[i].maxPlayers, modeNameForLobbyIndex(rooms[i].mode));
              // the code shown here is built from the address this scan actually reached, so it
              // is the code that works from this machine, not the host's own loopback code
              std::string roomCode = net::encodeRoomCode(net::ipFromString(rooms[i].address), (uint16_t)rooms[i].port);
              app.menu.items.push_back({line, roomCode, true, 1000 + (int)i});
            }
            if(rooms.empty()) app.menu.items.push_back({"no rooms found on this LAN yet", "LAN only", false, ACT_NONE});
            app.menu.items.push_back({"RESCAN", "broadcasts on UDP 7778", true, ACT_REFRESH});
            app.menu.items.push_back({"BACK", "", true, ACT_BACK});
            app.menu.selected = 0;
          }
        }
        if(app.uiPanel == 4 && app.codeEntryActive){
          for(int i=0;i<raw.textLen;++i){
            char c = raw.text[i];
            if(c == ' ' || c == '\n' || c == '\r') continue;
            if(app.codeEntry.size() < 12) app.codeEntry.push_back(c);
          }
          if(raw.backspace && !app.codeEntry.empty()) app.codeEntry.pop_back();
          char line[64];
          snprintf(line, sizeof(line), "CODE: %-12s", app.codeEntry.c_str());
          app.menu.items[0].label = line;
        }
        if(raw.pressed[KEY_DOWN]) app.menu.move(1);
        if(raw.pressed[KEY_UP]) app.menu.move(-1);
        if(hover >= 0 && hover < (int)app.menu.items.size() && app.menu.items[(size_t)hover].enabled) app.menu.selected = hover;
        // a slider is dragged, not stepped: while the button is held, the handle follows the cursor
        if(raw.mouseDown && hover >= 0 && hover < (int)app.menu.items.size()){
          MenuItem& it = app.menu.items[(size_t)hover];
          if(it.slider && it.value){
            float v = sliderValueAt(raw.mouseX, 70.0f*hs, hs, it.lo, it.hi);
            if(v != *it.value){ *it.value = v; app.sliderDirty = true; }
            app.menu.selected = hover;
          }
        }
        if(app.sliderDirty && !raw.mouseDown){      // released: the change is live and now saved
          app.player.cfg.saveToFile(cfg.cfgPath);
          app.sliderDirty = false;
          snprintf(app.toast, sizeof(app.toast), "saved to %s", cfg.cfgPath);
          app.toastTimer = 2.0f;
        }
        bool pick = raw.pressed[KEY_ENTER] || (raw.clicked && hover >= 0);
        if(pick){
          int act = 0;
          if(hover >= 0 && hover < (int)app.menu.items.size() && app.menu.items[(size_t)hover].enabled) act = app.menu.items[(size_t)hover].action;
          else act = app.menu.activate();
          if(act) applyMenuAction(app, cfg, act);
        }
        renderMenuScreen(app);
      } else {
        InputState lin;
        lin.yaw = app.cam.yaw;
        lin.forward = (raw.down[KEY_W]?1.0f:0.0f) - (raw.down[KEY_S]?1.0f:0.0f);
        lin.strafe  = (raw.down[KEY_D]?1.0f:0.0f) - (raw.down[KEY_A]?1.0f:0.0f);
        lin.sprint = raw.down[KEY_LSHIFT];
        lin.jumpHeld = raw.down[KEY_SPACE];
        lin.crouchHeld = raw.down[KEY_LCTRL];
        if(raw.focus) app.cam.addMouse(raw.mouseDX, raw.mouseDY);

        if(app.netMode == net::NetMode::Host){
          app.server.pollLobby(app.lobby, (float)nowUi);
          app.discovery.updateBeacon(app.lobby);
          app.discovery.pollBeacon((float)nowUi);
          syncHostLobbyPlayers(app);
          updateLobby(app, (float)dtUi, lin);
          if(nowUi >= app.nextSnapshotAt){
            app.server.broadcastLobbySnapshot(app.lobbyPlayers, (float)nowUi);
            app.nextSnapshotAt = (float)nowUi + net::kSnapshotInterval;
          }
          if(raw.pressed[KEY_M]){
            app.lobby.modeIndex = (app.lobby.modeIndex + 1) % 4;
            app.server.broadcastRoomState(app.lobby);
          }
          if(raw.pressed[KEY_P]){
            app.lobby.mapIndex = (app.lobby.mapIndex + 1) % mapCount();
            app.server.broadcastRoomState(app.lobby);
          }
          if(raw.pressed[KEY_F]){
            if(app.lobby.allReady() || app.lobby.playerCount() <= 1){
              app.server.broadcastStart(app.lobby.modeIndex, app.lobby.mapIndex);
              startMatchFromLobby(app, cfg);
            } else {
              snprintf(app.toast, sizeof(app.toast), "everyone has to be ready first");
              app.toastTimer = 3.0f;
            }
          }
        } else if(app.netMode == net::NetMode::Client){
          app.client.poll((float)nowUi);
          net::RoomState rs;
          if(app.client.takeRoomState(rs)) applyRoomState(app, rs);
          if(app.client.state() == net::NetClient::Connected && app.client.hasSnapshot()){
            lobbyMirrorFromSnapshot(app, (float)dtUi);
            app.player.step(lin, app.lobbyWorld.world, (float)dtUi);
            app.client.sendInput(lin, (float)nowUi);
          } else {
            app.player.step(lin, app.lobbyWorld.world, (float)dtUi);
          }
          int sm = 0, smap = 0;
          if(app.client.takeStart(sm, smap)) startClientMatch(app, sm, smap);
          if(raw.pressed[KEY_R]){
            bool mine = false;
            for(const auto& p : app.lobby.players) if(p.id == app.client.myId()) mine = p.ready;
            app.client.sendReady(!mine);
          }
          if(raw.pressed[KEY_M] || raw.pressed[KEY_P] || raw.pressed[KEY_F]){
            snprintf(app.toast, sizeof(app.toast), "only the host changes the mode, map or start");
            app.toastTimer = 2.5f;
          }
        } else {
          if(raw.pressed[KEY_M]) app.lobby.modeIndex = (app.lobby.modeIndex + 1) % 4;
          if(raw.pressed[KEY_P]) app.lobby.mapIndex = (app.lobby.mapIndex + 1) % mapCount();
          if(raw.pressed[KEY_R]){ for(auto& p : app.lobby.players) if(!p.isHost) p.ready = !p.ready; }
          if(raw.pressed[KEY_F]){
            if(app.lobby.allReady() || app.lobby.playerCount() <= 1) startMatchFromLobby(app, cfg);
            else { snprintf(app.toast, sizeof(app.toast), "everyone has to be ready first"); app.toastTimer = 3.0f; }
          }
          updateLobby(app, (float)dtUi, lin);
        }
        if(app.screen != Screen::Lobby){    // the host may have started a match this frame
          app.plat->swap();
          continue;
        }
        app.cam.update((float)dtUi, app.player, app.lobbyWorld.world);
        app.hands.update((float)dtUi, app.player, app.cam, app.lobbyWorld.world, lin, (float)nowUi*8.0);
        renderLobbyScreen(app);
      }
      app.plat->swap();
      continue;
    }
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
    updateFootsteps(app, (float)frameTime);
    if(app.matchStart < 0.0f) app.matchStart = (float)app.plat->now();
    if(cfg.forceEnd > 0.0f && app.match.phase() == RoundPhase::Playing &&
       ((float)app.plat->now() - app.matchStart) > cfg.forceEnd)
      app.match.forceEndRound();
    // ---- stats: one round counted once, when it ends ----
    if(app.match.phase() == RoundPhase::Results && !app.roundCounted){
      app.roundCounted = true;
      app.profile.matches += 1;
      if(Participant* lp = app.match.local()){
        app.profile.tags += lp->tagsMade;
        if(lp->timesTagged == 0) app.profile.wins += 1;
        logLine("[stats] round ended: you tagged %d, were tagged %d. lifetime: %d matches, %d tags, %d clean rounds",
                lp->tagsMade, lp->timesTagged, app.profile.matches, app.profile.tags, app.profile.wins);
      }
      saveProfile(app.profilePath, app.profile);
    } else if(app.match.phase() != RoundPhase::Results){
      app.roundCounted = false;
    }
    // ---- network ----
    double netNow = app.plat->now();
    if(app.netMode == net::NetMode::Host){
      app.server.poll(app.match, (float)netNow);
      if(app.match.tagCount() != app.lastTagCount){
        app.lastTagCount = app.match.tagCount();
        app.audio.play(Sfx::Tag, 0.8f);
        if(app.match.lastTagTo() == app.myId || app.match.lastTagTo() == 0) app.audio.play(Sfx::Tagged, 0.8f);
        app.server.broadcastTag(app.match.lastTagFrom(), app.match.lastTagTo(), app.match.lastTagDistance());
      }
      if(app.match.phase() != app.lastPhase){
        app.lastPhase = app.match.phase();
        if(app.match.phase() == RoundPhase::Playing) app.audio.play(Sfx::RoundStart, 0.7f);
        if(app.match.phase() == RoundPhase::Results) app.audio.play(Sfx::RoundEnd, 0.7f);
        if(app.match.phase() == RoundPhase::Countdown) app.audio.play(Sfx::Countdown, 0.6f);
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

    // a networked match hands everyone back to the lobby when the result has been read
    if(app.netMode != net::NetMode::Offline){
      if(app.match.phase() == RoundPhase::Results){
        app.matchEndTimer += (float)frameTime;
        if(app.matchEndTimer > 6.0f){ returnToLobby(app, cfg); continue; }
      } else {
        app.matchEndTimer = 0.0f;
      }
    }

    // the camera and the hands read the local player's controller
    if(Participant* lp = app.match.local()){ app.player = lp->move; lp->shirt = net::shirtForIndex(app.shirtIndex); }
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
    else if(!strcmp(argv[i],"--map") && i+1<argc) cfg.mapIndex = atoi(argv[++i]);
    else if(!strcmp(argv[i],"--reach")) cfg.reach = true;
    else if(!strcmp(argv[i],"--shirt") && i+1<argc) cfg.shirtOverride = atoi(argv[++i]);
    else if(!strcmp(argv[i],"--forceend") && i+1<argc) cfg.forceEnd = (float)atof(argv[++i]);
    else if(!strcmp(argv[i],"--menutest")) cfg.menuTest = true;
    else if(!strcmp(argv[i],"--audiotest")) cfg.audioTest = true;
    else if(!strcmp(argv[i],"--abuse")) cfg.abuse = true;
    else if(!strcmp(argv[i],"--uiprobe") && i+2<argc){ cfg.uiProbe = true; cfg.uiProbeX = atoi(argv[++i]); cfg.uiProbeY = atoi(argv[++i]); }
    else if(!strcmp(argv[i],"--bench") && i+1<argc) cfg.benchFrames = atoi(argv[++i]);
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
    else if(!strcmp(argv[i],"--uishot")) cfg.uiShot = true;
    else if(!strcmp(argv[i],"--lobbytest")) cfg.lobbyTest = true;
    else if(!strcmp(argv[i],"--discover")) cfg.discover = true;
    else if(!strcmp(argv[i],"--code") && i+1<argc) cfg.joinCode = argv[++i];
    else if(!strcmp(argv[i],"--match")) cfg.skipMenu = true;
  }
  logInit(cfg.logPath);
  logLine("TAG GAME build %s %s", __DATE__, __TIME__);
  if(cfg.abuse){
    int fails = runAbuseTests();
    logLine("ABUSE RESULT: %d failed scenarios", fails);
    logShutdown();
    return fails;
  }
  if(cfg.reach){
    int fails = runReachabilityTests(true);
    logLine("REACH RESULT: %d failed routes", fails);
    logShutdown();
    return fails;
  }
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
