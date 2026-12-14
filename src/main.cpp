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
  int botCount = 5;
};

static const float FIXED_DT = 1.0f / 120.0f;
static Platform* g_glPlatform = nullptr;
static void* platformProc(const char* name){ return g_glPlatform ? g_glPlatform->glProc(name) : nullptr; }

// ---------------------------------------------------------------- app state
struct App {
  Platform* plat = nullptr;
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

  // crosshair
  float cx = r.width()*0.5f, cy = r.height()*0.5f;
  r.drawRect(cx-1.0f, cy-7.0f, 2.0f, 14.0f, Vec3(1,1,1), 0.75f);
  r.drawRect(cx-7.0f, cy-1.0f, 14.0f, 2.0f, Vec3(1,1,1), 0.75f);
  r.endHud();
}

static void buildDebugLines(App& app, std::vector<SceneVertex>& out);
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
    std::vector<SceneVertex> body;
    for(const Participant& p : app.match.participants()){
      if(!p.active()) continue;
      bool isLocal = p.isLocal;
      if(isLocal && app.cam.mode == CameraMode::FirstPerson) continue;      // your own body in first person is the arms
      if(isLocal && app.cam.boomActual <= 1.15f) continue;                  // camera too close to your own chest
      const HandController* hc = isLocal ? &app.hands : nullptr;
      float yaw = isLocal ? app.cam.yaw : p.aiYaw;
      body.clear();
      buildPlayerBody(p.move, hc, yaw, p.walkPhase, p.shirt, body);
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
  }

  void runModeShots(){
    bool chase = app.chaseCam;
    bool dbg = app.showDebug;
    app.chaseCam = false;
    app.showDebug = false;
    const char* names[4] = {"classic-tag", "infection", "freeze-tag", "last-standing"};
    for(int mode=0; mode<4; ++mode){
      app.match.setup(app.tw.world, mode, 5, app.tw.spawn, app.tw.spawnYaw);
      {   // make a bot the chaser so the round shows real chasing, not an idle tagger
        auto& ps = app.match.participants();
        for(auto& p : ps){ p.isTagger = false; p.infected = false; p.state = PlayerState::NotTagged; }
        if(ps.size() > 1){ ps[1].isTagger = true; ps[1].infected = true; ps[1].state = PlayerState::Tagged; }
      }
      app.cam.reset(app.tw.spawn, app.tw.spawnYaw);
      app.cam.mode = CameraMode::ThirdPerson;      // third person shows the bots and the player
      InputState in; in.yaw = 0.0f;
      int shotAt = 0;
      for(int i=0;i<(int)(20.0f*120.0f);i++){
        float t = i/120.0f;
        in.forward = (t > 1.5f && t < 4.0f) ? 1.0f : 0.0f;
        in.strafe  = 0.0f;
        in.sprint  = false;
        app.match.update(FIXED_DT, in);
        if(Participant* lp = app.match.local()) app.player = lp->move;
        app.cam.update(FIXED_DT, app.player, app.tw.world);
        app.hands.update(FIXED_DT, app.player, app.cam, app.tw.world, in, t*8.0f);
        bool tagMoment = app.match.lastTagAge() < 0.10f;
        if((shotAt == 0 && t > 6.5f) || (shotAt == 1 && (tagMoment || t > 13.0f))){
          std::vector<SceneVertex> arms;
          drawArms(app, arms);
          renderFrame(app, arms);
          char name[96];
          snprintf(name, sizeof(name), "%s-%d", names[mode], shotAt+1);
          capture(name);
          logLine("[demo] mode '%s': t %.1f phase %d, tags %d, state %s, pos %.1f %.1f", names[mode], (double)t, (int)app.match.phase(),
                  app.match.tagCount(), app.match.local() ? playerStateName(app.match.local()->state) : "-",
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

  if(cfg.demo){
    app.chaseCam = true;      // demo screenshots use a chase view so the player capsule is visible
    DemoRunner demo{app, cfg.shotDir};
    demo.runAll();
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
      app.match.update(FIXED_DT, in);
      accum -= FIXED_DT; steps++;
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
    if(app.showDebug){
      std::vector<SceneVertex> dbg;
      buildDebugLines(app, dbg);
      Mat4 id;
      // debug lines are drawn as a second pass over the scene
      app.renderer.beginScene(app.cam.view(), app.cam.proj((float)app.renderer.width()/(float)app.renderer.height()),
                              app.cam.eye, Vec3(0.45f,0.82f,0.35f).norm(), Vec3(0.55f,0.62f,0.70f), 0.0035f);
      app.renderer.drawMesh(app.worldMesh, id);
      app.renderer.drawDynamicTris(arms, id);
      app.renderer.drawLines(dbg, id);
      drawHud(app);
    }
    app.plat->swap();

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
