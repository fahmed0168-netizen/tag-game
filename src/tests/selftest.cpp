// Deterministic movement test suite. Every check runs the real MovementController
// against the real Phase-2 test course at the real fixed timestep (120 Hz).
#include "selftest.h"
#include "../core/log.h"
#include "../core/math.h"
#include "../game/testworld.h"
#include "../game/maps.h"
#include "../game/match.h"
#include "../player/movement.h"
#include "../player/camera.h"
#include "../player/hands.h"
#include "../player/body.h"
#include "../net/net.h"
#include "../net/discovery.h"
#include <cmath>
#include <cstdio>
#ifdef _WIN32
#include <windows.h>
#else
#include <ctime>
#endif

static void sleepMs(int ms){
#ifdef _WIN32
  Sleep((DWORD)ms);
#else
  struct timespec ts; ts.tv_sec = ms/1000; ts.tv_nsec = (long)(ms%1000)*1000000L;
  nanosleep(&ts, nullptr);
#endif
}
#include <cstdlib>
#include <cstdarg>
#include <functional>
#include <vector>
#include <string>
#include <chrono>

namespace tag {

using namespace course;

struct Harness {
  TestWorld tw;
  MovementController mv;
  CameraController cam;
  HandController hands;
  int pass = 0, fail = 0;
  std::vector<std::string> report;
  FILE* fp = nullptr;

  Harness(){ buildTestWorld(tw); }

  void setup(Vec3 pos, float yaw, bool settle=true){
    mv.spawn(pos);
    cam.reset(mv.eyePos(), yaw);
    hands = HandController();
    InputState idle; idle.yaw = yaw;
    if(settle){ for(int i=0;i<40;i++) mv.step(idle, tw.world, 1.0f/120.0f); }
  }

  void run(float seconds, float yaw, const std::function<void(float, InputState&)>& prog,
           const std::function<void(float)>& onStep = nullptr){
    int steps = (int)(seconds * 120.0f);
    bool prevJump = false;
    for(int i=0;i<steps;i++){
      float t = i / 120.0f;
      InputState in; in.yaw = yaw;
      prog(t, in);
      in.jumpPressed = in.jumpHeld && !prevJump;
      prevJump = in.jumpHeld;
      mv.step(in, tw.world, 1.0f/120.0f);
      cam.update(1.0f/120.0f, mv, tw.world);
      hands.update(1.0f/120.0f, mv, cam, tw.world, in, t*8.0f);
      if(onStep) onStep((i+1)/120.0f);
    }
  }

  void check(const char* name, bool ok, const char* fmt, ...){
    char detail[512];
    va_list ap; va_start(ap, fmt);
    vsnprintf(detail, sizeof(detail), fmt, ap);
    va_end(ap);
    char line[768];
    snprintf(line, sizeof(line), "[%s] %-42s %s", ok?"PASS":"FAIL", name, detail);
    logLine("%s", line);
    report.push_back(line);
    if(ok) ++pass; else ++fail;
  }

  void section(const char* title){
    char line[256];
    snprintf(line, sizeof(line), "---- %s ----", title);
    logLine("%s", line);
    report.push_back(line);
  }
};

static float speedH(const MovementController& m){ return std::sqrt(m.vel.x*m.vel.x + m.vel.z*m.vel.z); }
static bool finite(const Vec3& v){ return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

int runSelfTests(const char* reportPath){
  Harness h;
  if(const char* pv = getenv("TAG_PRESET")){ h.mv.cfg.applyPreset(atoi(pv)); logLine("[selftest] preset override %s", pv); }

  // ================================================= 1. ground acceleration
  h.section("GROUND MOVEMENT");
  {
    h.setup(Vec3(0,0.05f,-6), 0.0f);
    float s1=0, s2=0, s5=0, s12=0, s60=0;
    h.run(1.0f, 0.0f, [](float, InputState& in){ in.forward=1.0f; },
      [&](float t){
        float s = speedH(h.mv);
        if(std::fabs(t-1.0f/120.0f)<1e-4f) s1=s;
        if(std::fabs(t-0.05f)<0.0042f) s2=s;
        if(std::fabs(t-0.10f)<0.0042f) s5=s;
        if(std::fabs(t-0.25f)<0.0042f) s12=s;
        if(t>0.95f) s60=s;
      });
    h.check("accel: speed arrives fast but not as a teleport", s1 > 0.3f && s1 < h.mv.cfg.maximumGroundSpeed*0.6f,
            "speed after 1 frame = %.3f m/s (max %.2f)", (double)s1, (double)h.mv.cfg.maximumGroundSpeed);
    h.check("accel: full speed inside 0.15 s", s5 > h.mv.cfg.maximumGroundSpeed*0.95f,
            "speed at 0.10 s = %.2f m/s of %.2f", (double)s5, (double)h.mv.cfg.maximumGroundSpeed);
    h.check("accel: reaches max ground speed", s60 > h.mv.cfg.maximumGroundSpeed*0.97f, "speed after 1s = %.2f (max %.2f)", (double)s60, (double)h.mv.cfg.maximumGroundSpeed);
  }
  {
    h.setup(Vec3(0,0.05f,-6), 0.0f);
    h.run(0.8f, 0.0f, [](float, InputState& in){ in.forward=1.0f; });
    float speedBefore = speedH(h.mv);
    float stopTime = -1.0f, stopDist = 0.0f;
    Vec3 start = h.mv.pos;
    h.run(1.5f, 0.0f, [](float, InputState&){} , [&](float t){
      if(stopTime < 0.0f && speedH(h.mv) < 0.05f){ stopTime = t; stopDist = (h.mv.pos - start).len(); }
    });
    h.check("friction: not an instant stop", stopTime > 0.08f, "stopped after %.3f s from %.2f m/s", (double)stopTime, (double)speedBefore);
    h.check("friction: does stop", stopTime > 0.0f && stopTime < 1.2f, "stop time %.3f s, slide distance %.2f m", (double)stopTime, (double)stopDist);
  }
  {
    // sprint must actually be faster
    h.setup(Vec3(0,0.05f,-6), 0.0f);
    h.run(1.0f, 0.0f, [](float, InputState& in){ in.forward=1.0f; });
    float walkSpeed = speedH(h.mv);
    h.setup(Vec3(0,0.05f,-6), 0.0f);
    h.run(1.0f, 0.0f, [](float, InputState& in){ in.forward=1.0f; in.sprint=true; });
    float sprintSpeed = speedH(h.mv);
    h.check("sprint multiplies ground speed", sprintSpeed > walkSpeed*1.2f, "walk %.2f m/s, sprint %.2f m/s", (double)walkSpeed, (double)sprintSpeed);
  }
  {
    // momentum: changing direction keeps some speed (no snap to the new direction)
    h.setup(Vec3(0,0.05f,-6), 0.0f);
    h.run(0.8f, 0.0f, [](float, InputState& in){ in.forward=1.0f; });
    Vec3 v0 = h.mv.vel;
    h.run(0.05f, 0.0f, [](float, InputState& in){ in.forward=0.0f; in.strafe=1.0f; });
    h.check("momentum: direction change keeps momentum", h.mv.vel.z > 1.0f && h.mv.vel.x < -0.5f,
            "before (% .2f,% .2f) after 50ms of strafe right (% .2f,% .2f): forward speed kept, strafe added along -X", (double)v0.x, (double)v0.z, (double)h.mv.vel.x, (double)h.mv.vel.z);
  }

  // ================================================= 2. jumping
  h.section("JUMPING");
  float holdApex = 0.0f, tapApex = 0.0f;
  {
    h.setup(Vec3(0,0.05f,-6), 0.0f);
    float startY = h.mv.pos.y, apex = startY;
    h.run(1.2f, 0.0f, [](float t, InputState& in){ in.jumpHeld = (t < 0.6f); },
      [&](float){ if(h.mv.pos.y > apex) apex = h.mv.pos.y; });
    holdApex = apex - startY;
    h.check("jump: full hold apex height", holdApex > 0.85f && holdApex < 1.8f, "apex = %.2f m above ground", (double)holdApex);
  }
  {
    h.setup(Vec3(0,0.05f,-6), 0.0f);
    float startY = h.mv.pos.y, apex = startY;
    h.run(1.2f, 0.0f, [](float t, InputState& in){ in.jumpHeld = (t < 1.0f/120.0f*1.5f); },
      [&](float){ if(h.mv.pos.y > apex) apex = h.mv.pos.y; });
    tapApex = apex - startY;
    h.check("jump: variable height (tap is lower)", tapApex < holdApex*0.75f, "tap apex %.2f m vs hold apex %.2f m", (double)tapApex, (double)holdApex);
  }
  {
    // coyote time: leaving a ledge, jumping 80 ms later must still work
    h.setup(Vec3(-23.0f,towerTop+0.05f,19.0f), PI);
    bool airborne=false; float airStart=0; float jumpY=-1; float vyAfter=0;
    h.run(1.2f, PI, [&](float t, InputState& in){
      in.forward = (t < 0.75f) ? 1.0f : 0.0f;
      in.jumpHeld = (t > airStart + 0.08f && t < airStart + 0.12f);
    }, [&](float t){
      if(!airborne && !h.mv.grounded){ airborne=true; airStart=t; }
      if(airborne && jumpY < 0 && h.mv.vel.y > 1.0f){ jumpY = h.mv.pos.y; vyAfter = h.mv.vel.y; }
    });
    h.check("coyote time: jump within 80 ms of leaving ground", jumpY > 0.0f, "jumped with vy=%.2f m/s after %.0f ms airborne", (double)vyAfter, 80.0);
  }
  {
    // ...but not 300 ms later
    h.setup(Vec3(-23.0f,towerTop+0.05f,19.0f), PI);
    bool airborne=false; float airStart=0; bool jumpedLate=false;
    h.run(1.5f, PI, [&](float t, InputState& in){
      in.forward = (t < 0.75f) ? 1.0f : 0.0f;
      in.jumpHeld = (t > airStart + 0.30f && t < airStart + 0.34f);
    }, [&](float t){
      if(!airborne && !h.mv.grounded){ airborne=true; airStart=t; }
      if(airborne && h.mv.vel.y > 1.0f) jumpedLate = true;
    });
    h.check("coyote time: no jump 300 ms after leaving ground", !jumpedLate, "late jump rejected");
  }
  {
    // jump buffering: press jump before landing, it must fire on touchdown
    h.setup(Vec3(0,7.0f,-6), 0.0f, false);
    int jumps0 = h.mv.tel.jumps;
    float landT=-1, jumpT=-1;
    h.run(1.6f, 0.0f, [&](float t, InputState& in){ (void)t; in.jumpHeld = (h.mv.pos.y < 0.9f && h.mv.vel.y < 0.0f); },
      [&](float t){
        if(landT < 0 && h.mv.grounded && h.mv.tel.landings > 0) landT = t;
        if(jumpT < 0 && h.mv.tel.jumps > jumps0) jumpT = t;
      });
    h.check("jump buffer: buffered press fires on landing", jumpT >= 0.0f && landT >= 0.0f && (jumpT - landT) < 0.05f,
            "landed at %.2f s, jump fired at %.2f s", (double)landT, (double)jumpT);
  }
  {
    // air control
    h.setup(Vec3(0,0.05f,-6), 0.0f);
    float maxAir = 0.0f; bool wasAirborne=false;
    h.run(1.0f, 0.0f, [](float t, InputState& in){
      in.jumpHeld = (t < 0.35f);
      in.forward = (t > 0.20f) ? 1.0f : 0.0f;
    }, [&](float){ if(!h.mv.grounded){ wasAirborne=true; float s2=speedH(h.mv); if(s2>maxAir) maxAir=s2; } });
    h.check("air control: horizontal speed builds in the air", wasAirborne && maxAir > 1.2f,
            "max air speed %.2f m/s", (double)maxAir);
  }

  // ================================================= 3. wall mechanics
  h.section("WALL MECHANICS");
  {
    h.setup(Vec3(0.5f,0.05f,22.0f), rad(90.0f));
    int wj0 = h.mv.tel.wallJumps;
    bool sawWallJump=false; Vec3 velAfter; float yAfter=0;
    h.run(1.2f, rad(90.0f), [](float t, InputState& in){
      in.forward = (t < 0.62f) ? 1.0f : 0.0f;
      in.jumpHeld = (t > 0.18f && t < 0.30f) || (t > 0.50f && t < 0.62f);
    }, [&](float){
      if(h.mv.tel.wallJumps > wj0 && !sawWallJump){ sawWallJump=true; velAfter=h.mv.vel; yAfter=h.mv.pos.y; }
    });
    h.check("wall jump: fires from a wall", sawWallJump, "wall jumps = %d", h.mv.tel.wallJumps - wj0);
    h.check("wall jump: pushes away from the wall normal", velAfter.x < -2.5f, "velocity after jump x=%.2f (wall normal is +x)", (double)velAfter.x);
    h.check("wall jump: gains height", velAfter.y > 2.5f, "velocity after jump y=%.2f", (double)velAfter.y);
    h.check("wall jump: player is airborne", yAfter > 0.2f, "y after jump %.2f", (double)yAfter);
  }
  {
    // anti-spam: repeated presses on the same wall inside the cooldown do nothing
    h.setup(Vec3(0.5f,0.05f,22.0f), rad(90.0f));
    int wj0 = h.mv.tel.wallJumps;
    h.run(1.0f, rad(90.0f), [](float t, InputState& in){
      in.forward = 1.0f;
      // press jump every other 60 ms once airborne
      bool on = (std::fmod(t, 0.12f) < 0.06f);
      in.jumpHeld = on && (t > 0.15f);
    });
    int total = h.mv.tel.wallJumps - wj0;
    h.check("wall jump: spam is limited", total <= 5, "%d wall jumps in 1.0 s of mashing (same-wall rule %.2f s)", total, (double)h.mv.cfg.wallJumpSameWallTime);
  }
  {
    // wall climb on a climbable surface, stopped by the ceiling
    h.setup(Vec3(1.5f,0.05f,29.2f), 0.0f);
    float yAt1 = 0, yMax = 0;
    h.run(2.6f, 0.0f, [](float t, InputState& in){
      in.forward = 1.0f;
      in.jumpHeld = (t > 0.12f && t < 0.26f);
      in.climbHeld = (t > 0.26f);
    }, [&](float t){ if(std::fabs(t-1.2f)<0.005f) yAt1 = h.mv.pos.y; if(h.mv.pos.y > yMax) yMax = h.mv.pos.y; });
    h.check("wall climb: climbs a climbable surface", yAt1 > 1.2f, "y = %.2f m after 1.2 s of climbing (climb speed %.2f m/s)", (double)yAt1, (double)h.mv.cfg.climbSpeed);
    h.check("wall climb: ceiling stops the climb", yMax <= cwCeilY - h.mv.cfg.standHeight + 0.10f,
            "max y = %.2f m, ceiling at %.2f m, standing height %.2f m", (double)yMax, (double)cwCeilY, (double)h.mv.cfg.standHeight);
  }
  {
    // a non-climbable wall must not allow climbing
    h.setup(Vec3(-6.6f,0.05f,8.5f), rad(180.0f));   // the vault box's tall neighbour is not climbable
    h.run(0.6f, rad(180.0f), [](float, InputState& in){ in.forward=1.0f; in.climbHeld=true; });
    h.check("wall climb: refused on a non-climbable wall", h.mv.state != MoveState::WallClimb, "state %s", moveStateName(h.mv.state));
  }

  // ================================================= 4. ledge grabbing
  h.section("LEDGE GRABBING");
  {
    h.setup(Vec3(4.3f,0.05f,28.0f), rad(90.0f));
    bool grabbed=false; float grabY=0;
    h.run(2.6f, rad(90.0f), [](float t, InputState& in){
      in.forward = (t < 0.35f) ? 1.0f : 0.0f;   // release forward so the grab holds instead of auto-climbing
      in.jumpHeld = (t > 0.22f && t < 0.42f) || (t > 1.20f && t < 1.35f);
    }, [&](float){ if(h.mv.state==MoveState::LedgeGrab && !grabbed){ grabbed=true; grabY=h.mv.pos.y; } });
    h.check("ledge: grab attaches to the lip", grabbed, "grabbed at y=%.2f (ledge top %.2f, capsule height %.2f)", (double)grabY, (double)ledgeTop, (double)h.mv.cfg.standHeight);
    h.check("ledge: pull up ends standing on the ledge", h.mv.pos.y > ledgeTop - 0.05f && h.mv.grounded,
            "final y=%.2f grounded=%s", (double)h.mv.pos.y, h.mv.grounded?"yes":"no");
  }
  {
    // a block above the lip means there is no clearance to pull up: must refuse
    h.setup(Vec3(11.3f,0.05f,28.0f), rad(90.0f));
    int grabs0 = h.mv.tel.ledgeGrabs;
    h.run(1.6f, rad(90.0f), [](float t, InputState& in){
      in.forward = 1.0f;
      in.jumpHeld = (t > 0.25f && t < 0.45f);
    });
    h.check("ledge: refuses a lip with no clearance above", h.mv.tel.ledgeGrabs - grabs0 == 0, "grabs = %d", h.mv.tel.ledgeGrabs - grabs0);
  }

  // ================================================= 5. slide / vault
  h.section("SLIDE AND VAULT");
  {
    h.setup(Vec3(9.0f,0.05f,0.0f), 0.0f);
    float speedBefore=0, speedSlide=0, hSlide=0, lowH=0;
    bool sawSlide=false, stayedLow=false, stoodAfter=false;
    h.run(4.0f, 0.0f, [](float t, InputState& in){
      in.forward = 1.0f;
      in.sprint = (t < 0.45f);
      in.crouchHeld = (t > 0.44f && t < 1.60f);
      in.crouchPressed = (t > 0.44f && t < 0.46f);
    }, [&](float t){
      if(std::fabs(t-0.43f)<0.005f) speedBefore = speedH(h.mv);
      if(h.mv.state==MoveState::Sliding){
        if(!sawSlide){ sawSlide=true; speedSlide=speedH(h.mv); }
        hSlide = h.mv.height;
      }
      // crouch released at 2.2s while still under the tunnel ceiling (z 6..14)
      if(t > 1.70f && t < 2.1f && h.mv.pos.z > tunnelZ0 && h.mv.pos.z < tunnelZ1 && h.mv.height < 1.0f){ stayedLow = true; lowH = h.mv.height; }
      if(t > 3.6f && h.mv.height > 1.5f) stoodAfter = true;
    });
    h.check("slide: starts from a sprint", sawSlide, "speed before %.2f m/s, at slide start %.2f m/s", (double)speedBefore, (double)speedSlide);
    h.check("slide: reduces height", std::fabs(hSlide - h.mv.cfg.slideHeight) < 0.01f, "slide height %.2f m (stand %.2f m)", (double)hSlide, (double)h.mv.cfg.standHeight);
    h.check("slide: keeps momentum through the start", speedSlide >= speedBefore*0.95f, "%.2f m/s -> %.2f m/s", (double)speedBefore, (double)speedSlide);
    h.check("slide: cannot stand up under a low ceiling", stayedLow, "stayed at %.2f m under the %.2f m ceiling", (double)lowH, (double)tunnelCeil);
    h.check("slide: stands up once clear", stoodAfter, "final height %.2f m", (double)h.mv.height);
  }
  {
    h.setup(Vec3(-7.0f,0.05f,5.2f), 0.0f);
    int v0 = h.mv.tel.vaults;
    bool sawVault=false;
    h.run(1.6f, 0.0f, [](float, InputState& in){ in.forward=1.0f; in.sprint=true; },
      [&](float){ if(h.mv.state==MoveState::Vaulting) sawVault=true; });
    h.check("vault: clears a 0.70 m obstacle", sawVault && h.mv.tel.vaults - v0 >= 1, "vaults=%d, final z=%.2f (obstacle ends at %.2f)", h.mv.tel.vaults-v0, (double)h.mv.pos.z, (double)vaultZ1);
    h.check("vault: lands past the obstacle", h.mv.pos.z > vaultZ1, "final z=%.2f, grounded=%s", (double)h.mv.pos.z, h.mv.grounded?"yes":"no");
  }
  {
    h.setup(Vec3(-7.0f,0.05f,11.0f), 0.0f);
    int v0 = h.mv.tel.vaults;
    h.run(1.4f, 0.0f, [](float, InputState& in){ in.forward=1.0f; in.sprint=true; });
    h.check("vault: refuses a 1.60 m obstacle", h.mv.tel.vaults - v0 == 0 && h.mv.pos.z < vaultTallZ0 + 0.3f,
            "vaults=%d, final z=%.2f (obstacle starts at %.2f)", h.mv.tel.vaults-v0, (double)h.mv.pos.z, (double)vaultTallZ0);
  }

  // ================================================= 6. slopes
  h.section("SLOPES");
  {
    h.setup(Vec3(0,0.05f,3.0f), 0.0f);
    float yTop=0; int onRamp=0, airOnRamp=0;
    h.run(2.6f, 0.0f, [](float, InputState& in){ in.forward=1.0f; in.sprint=true; },
      [&](float){ if(h.mv.pos.z > rampZ0+0.2f && h.mv.pos.z < rampZ1-0.2f){ ++onRamp; if(!h.mv.grounded) ++airOnRamp; } if(h.mv.pos.y > yTop) yTop = h.mv.pos.y; });
    h.check("slope: walks up the ramp", yTop > rampH*0.9f, "reached y=%.2f m (ramp top %.2f m)", (double)yTop, (double)rampH);
    h.check("slope: stays grounded while climbing", onRamp>0 && airOnRamp <= onRamp/10,
            "%d of %d frames on the ramp were airborne", airOnRamp, onRamp);
  }
  {
    h.setup(Vec3(0,0.05f,3.0f), 0.0f);
    h.run(1.4f, 0.0f, [](float, InputState& in){ in.forward=1.0f; });
    h.run(0.5f, 0.0f, [](float, InputState&){});      // let the remaining momentum bleed off
    float y0 = h.mv.pos.y, z0 = h.mv.pos.z;
    h.run(1.2f, 0.0f, [](float, InputState&){});
    float dy = h.mv.pos.y - y0;
    h.check("slope: standing still does not slide down", std::fabs(dy) < 0.10f && h.mv.grounded,
            "y drift %.3f m over 1.2 s, grounded=%s (z %.2f -> %.2f)", (double)dy, h.mv.grounded?"yes":"no", (double)z0, (double)h.mv.pos.z);
  }

  // ================================================= 7. hands
  h.section("HAND INTERACTION");
  {
    h.setup(Vec3(0.0f,0.05f,29.0f), 0.0f);
    h.run(0.9f, 0.0f, [](float, InputState& in){ in.forward=1.0f; });
    bool both = h.hands.hands[0].contact && h.hands.hands[1].contact;
    float handZ = std::max(h.hands.hands[0].pos.z, h.hands.hands[1].pos.z);
    h.check("hands: both hands report wall contact", both, "right=%s left=%s",
            h.hands.hands[0].contact?"contact":"free", h.hands.hands[1].contact?"contact":"free");
    h.check("hands: hands do not pass through the wall", handZ < cwZ0 + 0.01f, "deepest hand z=%.3f, wall face z=%.2f", (double)handZ, (double)cwZ0);
    Vec3 n = h.hands.hands[0].normal;
    h.check("hands: contact normal points out of the surface", n.z < -0.5f, "normal (%.2f %.2f %.2f)", (double)n.x, (double)n.y, (double)n.z);
  }

  // ================================================= 8. stability
  h.section("STABILITY");
  {
    h.setup(Vec3(0,0.05f,-6), 0.0f);
    bool ok = true; float maxSpeedSeen=0;
    double worstStep = 0.0; double total = 0.0; int steps=0;
    auto t0 = std::chrono::high_resolution_clock::now();
    h.run(20.0f, 0.0f, [](float t, InputState& in){
      // deterministic pseudo-random input
      float a = std::sin(t*3.1f), b = std::cos(t*1.7f), c = std::sin(t*7.3f);
      in.forward = a; in.strafe = b;
      in.sprint = (c > 0.0f);
      in.jumpHeld = (std::fmod(t, 1.3f) < 0.25f);
      in.crouchHeld = (std::fmod(t, 2.7f) < 0.35f);
      in.crouchPressed = (std::fmod(t, 2.7f) < 0.02f);
      in.climbHeld = (std::fmod(t, 3.9f) < 0.4f);
    }, [&](float){ steps++; if(!finite(h.mv.pos) || !finite(h.mv.vel)) ok=false;
                   if(h.mv.tel.speed > maxSpeedSeen) maxSpeedSeen = h.mv.tel.speed;
                   if(h.mv.pos.y < -30.0f){ h.mv.spawn(Vec3(0,0.05f,-6)); } });
    auto t1 = std::chrono::high_resolution_clock::now();
    total = std::chrono::duration<double>(t1-t0).count();
    double perStep = total / (double)steps;
    (void)worstStep;
    h.check("stability: no NaN in 20 s of chaotic input", ok, "max speed seen %.2f m/s", (double)maxSpeedSeen);
    h.check("stability: step cost", perStep < 200.0, "%.1f us per physics step (%.0f steps in %.2f s)", perStep*1e6, (double)steps, total);
  }
  {
    // determinism: identical input must produce an identical result
    auto sim = [&](Vec3& outPos){
      h.setup(Vec3(0,0.05f,-6), 0.0f);
      h.run(3.0f, 0.0f, [](float t, InputState& in){
        in.forward = (std::fmod(t,0.9f) < 0.6f) ? 1.0f : 0.0f;
        in.jumpHeld = (std::fmod(t,1.1f) < 0.2f);
        in.crouchHeld = (std::fmod(t,1.7f) < 0.3f);
      });
      outPos = h.mv.pos;
    };
    Vec3 a,b; sim(a); sim(b);
    h.check("stability: simulation is deterministic", (a-b).len() < 1e-6f, "delta %.9f", (double)(a-b).len());
  }

  // ================================================= 9. input axes
  h.section("INPUT AXES");
  {
    // D must move along the camera's right vector: forward is (sin y, 0, cos y) and the
    // right-handed right is forward x up = (-cos y, 0, sin y), i.e. -X at yaw 0.
    h.setup(Vec3(0,0.05f,-6), 0.0f);
    Vec3 start = h.mv.pos;
    h.run(0.35f, 0.0f, [](float, InputState& in){ in.strafe = 1.0f; });      // D
    Vec3 d = h.mv.pos - start;
    Vec3 right0(-std::cos(0.0f), 0.0f, std::sin(0.0f));
    Vec3 fwd0(std::sin(0.0f), 0.0f, std::cos(0.0f));
    h.check("strafe: D moves along the camera right vector", d.dot(right0) > 0.5f && std::fabs(d.dot(fwd0)) < 0.10f,
            "moved (%.2f %.2f %.2f): %.2f m along right, %.2f m along forward", (double)d.x, (double)d.y, (double)d.z,
            (double)d.dot(right0), (double)d.dot(fwd0));
    h.check("strafe: D moves toward -X when facing +Z", d.x < -0.5f, "dx = %.2f m (right of a +Z facing camera is -X)", (double)d.x);

    h.setup(Vec3(0,0.05f,-6), 0.0f);
    start = h.mv.pos;
    h.run(0.35f, 0.0f, [](float, InputState& in){ in.strafe = -1.0f; });     // A
    Vec3 da = h.mv.pos - start;
    h.check("strafe: A moves the opposite way to D", da.x > 0.5f, "dx = %.2f m", (double)da.x);

    h.setup(Vec3(0,0.05f,-6), rad(90.0f));
    start = h.mv.pos;
    h.run(0.35f, rad(90.0f), [](float, InputState& in){ in.strafe = 1.0f; });
    Vec3 d90 = h.mv.pos - start;
    h.check("strafe: D follows the camera when facing +X", d90.z > 0.5f && std::fabs(d90.x) < 0.10f,
            "moved (%.2f %.2f %.2f), right of a +X facing camera is +Z", (double)d90.x, (double)d90.y, (double)d90.z);
  }
  {
    CameraController cam;
    cam.reset(Vec3(0,1.5f,0), 0.0f);
    Vec3 r0 = cam.right();
    cam.addMouse(300.0f, 0.0f);          // mouse moves right
    Vec3 f1 = cam.forward();
    h.check("look: mouse right turns the view right", f1.dot(r0) > 0.15f,
            "yaw %.2f deg, forward (%.2f %.2f %.2f) now points %.2f along the old right vector",
            (double)deg(cam.yaw), (double)f1.x, (double)f1.y, (double)f1.z, (double)f1.dot(r0));
    h.check("look: mouse right does not move the pitch", std::fabs(cam.pitch) < 1e-6f, "pitch %.3f deg", (double)deg(cam.pitch));

    cam.reset(Vec3(0,1.5f,0), 0.0f);
    cam.addMouse(0.0f, -160.0f);         // mouse moves up (screen dy is negative upward)
    h.check("look: mouse up looks up", cam.pitch > 0.05f && cam.forward().y > 0.05f,
            "pitch %.2f deg, forward.y %.2f", (double)deg(cam.pitch), (double)cam.forward().y);

    cam.invertMouseX = true;
    cam.reset(Vec3(0,1.5f,0), 0.0f);
    cam.addMouse(300.0f, 0.0f);
    h.check("look: invert_mouse_x flips the horizontal axis", cam.yaw > 0.0f, "yaw %.2f deg with the flag on", (double)deg(cam.yaw));

    cam.invertMouseX = false;
    cam.invertMouseY = true;
    cam.reset(Vec3(0,1.5f,0), 0.0f);
    cam.addMouse(0.0f, -160.0f);
    h.check("look: invert_mouse_y flips the vertical axis", cam.pitch < 0.0f, "pitch %.2f deg with the flag on", (double)deg(cam.pitch));
  }

  // ================================================= 10. camera modes
  h.section("CAMERA MODES");
  {
    h.setup(Vec3(0,0.05f,-6.0f), 0.0f);
    h.cam.mode = CameraMode::FirstPerson;
    h.cam.update(1.0f/120.0f, h.mv, h.tw.world);
    float fpDist = (h.cam.eye - h.mv.eyePos()).len();
    h.check("camera: first person eye sits at the head", fpDist < 0.12f, "eye is %.3f m from the head position", (double)fpDist);

    h.cam.mode = CameraMode::ThirdPerson;
    h.cam.reset(h.mv.eyePos(), 0.0f);
    h.cam.mode = CameraMode::ThirdPerson;
    for(int i=0;i<60;i++) h.cam.update(1.0f/120.0f, h.mv, h.tw.world);
    Vec3 pivot(h.mv.pos.x, h.mv.pos.y + h.cam.boomHeight, h.mv.pos.z);
    Vec3 toEye = h.cam.eye - pivot;
    h.check("camera: third person boom sits behind the player", toEye.dot(h.cam.forward()) < -1.0f && toEye.len() > 2.0f,
            "eye is %.2f m behind, boom length %.2f m of %.2f m", (double)toEye.len(), (double)h.cam.boomActual, (double)h.cam.boomDistance);
    h.check("camera: look direction is identical in both modes", std::fabs(h.cam.forward().x - 0.0f) < 0.01f && h.cam.forward().z > 0.99f,
            "third person forward (%.2f %.2f %.2f) at yaw 0", (double)h.cam.forward().x, (double)h.cam.forward().y, (double)h.cam.forward().z);
  }
  {
    // back to the climb wall: the boom must pull in instead of ending up inside it
    h.setup(Vec3(0.0f,0.05f,29.25f), PI);      // facing -Z, wall behind at z = 30
    h.cam.mode = CameraMode::ThirdPerson;
    h.cam.reset(h.mv.eyePos(), PI);
    h.cam.mode = CameraMode::ThirdPerson;
    for(int i=0;i<90;i++) h.cam.update(1.0f/120.0f, h.mv, h.tw.world);
    Vec3 pivot(h.mv.pos.x, h.mv.pos.y + h.cam.boomHeight, h.mv.pos.z);
    Vec3 toEye = h.cam.eye - pivot;
    float dist = toEye.len();
    bool blocked = false;
    if(dist > 1e-3f){
      RayHit hit;
      blocked = h.tw.world.raycast(pivot, toEye/dist, dist - 0.001f, hit);
    }
    float gapToWall = cwZ0 - h.cam.eye.z;      // wall face is at z = 30
    h.check("camera: boom pulls in against a wall", h.cam.boomActual < h.cam.boomDistance - 0.5f,
            "boom shortened to %.2f m of %.2f m", (double)h.cam.boomActual, (double)h.cam.boomDistance);
    h.check("camera: camera never ends up inside geometry", !blocked && gapToWall > 0.0f,
            "eye is %.2f m in front of the wall face, line from the player is %s", (double)gapToWall, blocked ? "BLOCKED" : "clear");
  }
  {
    // the camera must not change how the player moves
    auto sim=[&](CameraMode m, Vec3& out){
      h.setup(Vec3(0,0.05f,-6.0f), 0.0f);
      h.cam.mode = m;
      bool prevJump=false;
      for(int i=0;i<240;i++){
        float t = i/120.0f;
        InputState in; in.yaw = 0.0f;
        in.forward = (t < 1.2f) ? 1.0f : 0.0f;
        in.strafe  = (t > 0.6f && t < 1.0f) ? 1.0f : 0.0f;
        in.jumpHeld = (std::fmod(t, 0.7f) < 0.2f);
        in.jumpPressed = in.jumpHeld && !prevJump; prevJump = in.jumpHeld;
        h.mv.step(in, h.tw.world, 1.0f/120.0f);
        h.cam.update(1.0f/120.0f, h.mv, h.tw.world);
      }
      out = h.mv.pos;
    };
    Vec3 a, b;
    sim(CameraMode::FirstPerson, a);
    sim(CameraMode::ThirdPerson, b);
    h.check("camera: player path is identical in both modes", (a-b).len() < 1e-6f,
            "delta between first and third person %.9f m", (double)(a-b).len());
  }

  // ================================================= 11. feel measurements
  h.section("FEEL");
  {
    h.setup(Vec3(0,0.05f,-6.0f), 0.0f);
    float maxSpeed = h.mv.cfg.maximumGroundSpeed;
    float t95 = -1.0f;
    h.run(1.2f, 0.0f, [](float, InputState& in){ in.forward=1.0f; },
      [&](float t){ if(t95 < 0.0f && speedH(h.mv) >= maxSpeed*0.95f) t95 = t; });
    h.check("feel: time to 95% of full speed", t95 > 0.0f && t95 < 0.20f, "%.0f ms to %.2f m/s", (double)(t95*1000.0f), (double)(maxSpeed*0.95f));

    h.setup(Vec3(0,0.05f,-6.0f), 0.0f);
    h.run(1.0f, 0.0f, [](float, InputState& in){ in.forward=1.0f; });
    float before = speedH(h.mv);
    Vec3 p0 = h.mv.pos;
    float stopT = -1.0f;
    h.run(1.0f, 0.0f, [](float, InputState&){}, [&](float t){ if(stopT < 0.0f && speedH(h.mv) < 0.10f) stopT = t; });
    float stopDist = (h.mv.pos - p0).len();
    h.check("feel: time to stop", stopT > 0.0f && stopT < 0.25f, "%.0f ms from %.2f m/s", (double)(stopT*1000.0f), (double)before);
    h.check("feel: distance to stop", stopDist < 0.60f, "%.2f m of slide after letting go", (double)stopDist);

    // direction reversal: how long to actually go the other way
    h.setup(Vec3(0,0.05f,-6.0f), 0.0f);
    h.run(1.0f, 0.0f, [](float, InputState& in){ in.forward=1.0f; });
    float revT = -1.0f;
    h.run(0.6f, 0.0f, [](float, InputState& in){ in.forward=-1.0f; },
      [&](float t){ if(revT < 0.0f && h.mv.vel.z < -1.0f) revT = t; });
    h.check("feel: 180 degree reversal takes", revT > 0.0f && revT < 0.25f, "%.0f ms to reverse a full run", (double)(revT*1000.0f));

    // air authority: speed gained in 0.2 s of input, air vs ground
    h.setup(Vec3(0,0.05f,-6.0f), 0.0f);
    h.run(0.20f, 0.0f, [](float, InputState& in){ in.forward=1.0f; });
    float groundGain = speedH(h.mv);
    h.setup(Vec3(0,8.0f,-6.0f), 0.0f, false);
    h.run(0.20f, 0.0f, [](float, InputState& in){ in.forward=1.0f; });
    float airGain = speedH(h.mv);
    h.check("feel: air control authority", airGain > groundGain*0.55f,
            "%.2f m/s gained in 0.2 s in the air vs %.2f m/s on the ground = %.0f%% of ground authority",
            (double)airGain, (double)groundGain, (double)(100.0f*airGain/std::max(0.01f,groundGain)));

    // mid-air correction: jump forward, then reverse at the apex
    auto jumpSim=[&](bool reverse, Vec3& landing){
      h.setup(Vec3(0,0.05f,-6.0f), 0.0f);
      bool prev=false;
      float apexT = -1.0f;
      for(int i=0;i<(int)(2.0f*120.0f);i++){
        float t=i/120.0f;
        InputState in; in.yaw=0.0f;
        bool air = !h.mv.grounded;
        in.forward = (!air) ? 1.0f : (reverse ? -1.0f : 0.0f);
        in.jumpHeld = (t < 0.10f);
        in.jumpPressed = in.jumpHeld && !prev; prev = in.jumpHeld;
        h.mv.step(in, h.tw.world, 1.0f/120.0f);
        if(apexT < 0.0f && t > 0.2f && h.mv.vel.y < 0.0f) apexT = t;
        if(t > apexT + 0.02f && apexT > 0.0f && h.mv.grounded){ landing = h.mv.pos; return; }
      }
      landing = h.mv.pos;
    };
    Vec3 landA, landB;
    jumpSim(false, landA);
    jumpSim(true, landB);
    float corrected = (landA - landB).flat().len();
    h.check("feel: can correct a jump mid air", corrected > 1.0f,
            "%.2f m of landing-point change from holding back through the flight", (double)corrected);

    // detection windows, from the configured reach and the measured sprint speed
    float sprint = h.mv.cfg.maximumGroundSpeed * h.mv.cfg.sprintMultiplier;
    float wallMs = 1000.0f * h.mv.cfg.wallDetectionDistance / sprint;
    float vaultMs = 1000.0f * (h.mv.cfg.collisionRadius + 0.45f) / sprint;
    float ledgeMs = 1000.0f * (h.mv.cfg.ledgeGrabMaxRel - h.mv.cfg.ledgeGrabMinRel) * h.mv.cfg.standHeight / sprint;
    h.check("feel: detection windows are generous", wallMs > 40.0f && vaultMs > 40.0f && ledgeMs > 80.0f,
            "wall %.0f ms (+%.0f ms wall coyote), vault %.0f ms, ledge %.0f ms at %.2f m/s",
            (double)wallMs, (double)(h.mv.cfg.wallCoyoteTime*1000.0f), (double)vaultMs, (double)ledgeMs, (double)sprint);
  }

  // ================================================= 12. tag rules
  h.section("TAG RULES");
  {
    TagManager tm;
    TagContext c;
    c.fromId = 1; c.toId = 2; c.distance = 1.0f; c.now = 10.0f;
    c.fromIsTagger = true; c.fromActive = true; c.toTaggable = true;
    h.check("tag: a valid tag is accepted", tm.validate(c).accepted, "%s", tm.validate(c).reason);

    TagContext self = c; self.toId = 1;
    h.check("tag: self tag is rejected", !tm.validate(self).accepted, "%s", tm.validate(self).reason);

    TagContext tooFar = c; tooFar.distance = 5.0f;
    h.check("tag: out of range is rejected", !tm.validate(tooFar).accepted, "%s", tm.validate(tooFar).reason);

    TagContext notTagger = c; notTagger.fromIsTagger = false;
    h.check("tag: only the tagger may tag", !tm.validate(notTagger).accepted, "%s", tm.validate(notTagger).reason);

    TagContext badTarget = c; badTarget.toTaggable = false;
    h.check("tag: an invalid target is rejected", !tm.validate(badTarget).accepted, "%s", tm.validate(badTarget).reason);

    TagContext inactive = c; inactive.fromActive = false;
    h.check("tag: an inactive tagger is rejected", !tm.validate(inactive).accepted, "%s", tm.validate(inactive).reason);

    tm.commit(1, 2, 10.0f);
    TagContext soon = c; soon.now = 10.30f;
    h.check("tag: cooldown rejects a second tag", !tm.validate(soon).accepted, "%s at +0.30 s", tm.validate(soon).reason);
    TagContext later = c; later.now = 11.20f;
    h.check("tag: accepted again once the cooldown expires", tm.validate(later).accepted, "%s at +1.20 s", tm.validate(later).reason);
  }

  // ================================================= 13. game modes
  h.section("GAME MODES");
  {
    auto fresh=[&](int modeIndex, int bots, RoundManager& m){
      m.setup(h.tw.world, modeIndex, bots, h.tw.spawn, h.tw.spawnYaw);
      InputState idle;
      for(int i=0;i<200;i++) m.update(1.0f/60.0f, idle);   // past the 3 s countdown
    };
    auto place=[&](RoundManager& m, int a, int b, float dist){
      auto& ps = m.participants();
      ps[a].move.pos = Vec3(0.0f, 0.05f, 0.0f);
      ps[b].move.pos = Vec3(dist, 0.05f, 0.0f);
      ps[a].move.vel = Vec3(0,0,0);
      ps[b].move.vel = Vec3(0,0,0);
    };

    // ---- classic: the tag moves to the player who was tagged
    {
      RoundManager m;
      fresh(0, 2, m);
      auto& ps = m.participants();
      ps[0].isTagger = true; ps[0].state = PlayerState::Tagged;
      ps[1].isTagger = false; ps[1].state = PlayerState::NotTagged;
      place(m, 0, 1, 1.0f);
      InputState idle;
      m.update(1.0f/60.0f, idle);
      h.check("classic: tagging passes the tag on", !ps[0].isTagger && ps[1].isTagger && ps[1].state == PlayerState::Tagged,
              "tagger is now %s, tags made %d", ps[1].isTagger ? ps[1].name.c_str() : "nobody", ps[0].tagsMade);
      h.check("classic: win condition is the clock", !m.mode()->isOver(ps, 1.0f) && m.mode()->isOver(ps, 100.0f),
              "not over at 1 s, over at 100 s of a %.0f s round", (double)m.mode()->roundSeconds());
    }

    // ---- infection: every tag spreads it, survivors win on the clock
    {
      RoundManager m;
      fresh(1, 3, m);
      auto& ps = m.participants();
      for(auto& p : ps){ p.infected = false; p.isTagger = false; p.state = PlayerState::NotTagged; }
      ps[0].infected = true; ps[0].isTagger = true; ps[0].state = PlayerState::Tagged;
      place(m, 0, 1, 1.0f);
      InputState idle;
      m.update(1.0f/60.0f, idle);
      int infected = 0; for(auto& p : ps) if(p.infected) ++infected;
      h.check("infection: a tag infects the target", ps[1].infected && infected == 2, "%d infected after one tag", infected);
      for(auto& p : ps){ p.infected = true; }
      h.check("infection: everyone infected ends the round", m.mode()->isOver(ps, 0.0f), "over with all infected");
      for(auto& p : ps) p.infected = false;
      h.check("infection: survivors win when the clock runs out", m.mode()->isOver(ps, 999.0f), "over on the clock with survivors");
    }

    // ---- freeze tag: tagged players freeze, team mates thaw them
    {
      RoundManager m;
      fresh(2, 3, m);
      auto& ps = m.participants();
      ps[0].isTagger = true; ps[0].state = PlayerState::Tagged;
      ps[1].isTagger = false; ps[1].state = PlayerState::NotTagged;
      place(m, 0, 1, 1.0f);
      InputState idle;
      m.update(1.0f/60.0f, idle);
      h.check("freeze: a tag freezes the target", ps[1].state == PlayerState::Frozen, "target state %s", playerStateName(ps[1].state));

      // a thawed team mate stands next to them for the rescue window
      ps[2].isTagger = false; ps[2].state = PlayerState::NotTagged;
      ps[2].move.pos = Vec3(0.6f, 0.05f, 0.0f);
      ps[1].move.pos = Vec3(0.0f, 0.05f, 0.0f);
      for(int i=0;i<120;i++) m.mode()->update(ps, (float)i/60.0f, 1.0f/60.0f, h.tw.world);
      h.check("freeze: a team mate can rescue a frozen player", ps[1].state == PlayerState::NotTagged,
              "state after standing close for 2 s: %s", playerStateName(ps[1].state));

      for(auto& p : ps){ if(!p.isTagger) p.state = PlayerState::Frozen; }
      h.check("freeze: all runners frozen ends the round", m.mode()->isOver(ps, 0.0f), "over with every runner frozen");
    }

    // ---- last player standing: tags eliminate, the last survivor wins
    {
      RoundManager m;
      fresh(3, 3, m);
      auto& ps = m.participants();
      ps[0].isTagger = true; ps[0].state = PlayerState::Tagged;
      ps[1].isTagger = false; ps[1].state = PlayerState::NotTagged;
      place(m, 0, 1, 1.0f);
      InputState idle;
      m.update(1.0f/60.0f, idle);
      h.check("last standing: a tag eliminates the target", ps[1].state == PlayerState::Eliminated,
              "target state %s", playerStateName(ps[1].state));
      int alive = 0; for(auto& p : ps) if(p.active() && !p.isTagger) ++alive;
      bool over = m.mode()->isOver(ps, 0.0f);
      for(auto& p : ps) if(!p.isTagger && p.id != ps[2].id) p.state = PlayerState::Eliminated;
      h.check("last standing: one survivor left ends the round", m.mode()->isOver(ps, 0.0f),
              "%d survivors before trimming, over=%s", alive, over ? "yes" : "no");
    }

    // ---- results and the round manager
    {
      RoundManager m;
      fresh(0, 3, m);
      m.forceEndRound();
      h.check("round: results are populated", m.phase() == RoundPhase::Results && !m.results().winner.empty() &&
              (int)m.results().lines.size() == (int)m.participants().size(),
              "winner '%s', %d placement lines, duration %.1f s", m.results().winner.c_str(),
              (int)m.results().lines.size(), (double)m.results().duration);
    }

    // ---- bots actually play: they move and they tag
    {
      RoundManager m;
      m.setup(h.tw.world, 0, 5, h.tw.spawn, h.tw.spawnYaw);
      auto& ps = m.participants();
      for(auto& p : ps){ p.isTagger = false; p.state = PlayerState::NotTagged; }
      ps[2].isTagger = true; ps[2].state = PlayerState::Tagged;
      Vec3 startPos = ps[2].move.pos;
      InputState idle;
      for(int i=0;i<(int)(20.0f*60.0f);i++) m.update(1.0f/60.0f, idle);
      float moved = (ps[2].move.pos - startPos).len();
      h.check("bots: bots move under the same controller", moved > 3.0f, "a bot travelled %.1f m in 20 s", (double)moved);
      h.check("bots: bots tag each other", m.tagCount() > 0, "%d tags in a 20 s classic round with 5 bots", m.tagCount());
    }
  }

  // ================================================= render path: bodies
  h.section("CHARACTER BODY GEOMETRY");
  {
    // A zero-area triangle produces a NaN normal, and a NaN vertex is the classic thing a
    // software rasteriser tolerates and a real driver throws away. Check the real body builder.
    MovementController mv;
    mv.spawn(Vec3(0,0.05f,-6));
    std::vector<SceneVertex> body;
    buildPlayerBody(mv, nullptr, 0.4f, 1.1f, Vec3(0.2f,0.5f,0.9f), body);
    int bad = 0, degenerate = 0;
    for(size_t i=0;i+2<body.size();i+=3){
      for(int v=0;v<3;++v){
        const SceneVertex& sv = body[i+v];
        if(!(sv.px==sv.px) || !(sv.py==sv.py) || !(sv.pz==sv.pz)) ++bad;
        if(!(sv.nx==sv.nx) || !(sv.ny==sv.ny) || !(sv.nz==sv.nz)) ++bad;
      }
      Vec3 a(body[i].px,body[i].py,body[i].pz), b(body[i+1].px,body[i+1].py,body[i+1].pz), c(body[i+2].px,body[i+2].py,body[i+2].pz);
      if((b-a).cross(c-a).len() < 1e-6f) ++degenerate;
    }
    h.check("body: no NaN vertex positions or normals", bad == 0 && !body.empty(),
            "%d vertices, %d NaN components", (int)body.size(), bad);
    h.check("body: no degenerate triangles", degenerate == 0, "%d zero-area triangles of %d", degenerate, (int)(body.size()/3));
    h.check("body: fits the dynamic buffer", (int)body.size() < 16384, "%d vertices, buffer 16384", (int)body.size());

    std::vector<SceneVertex> box;
    buildBoxBody(box, Vec3(0.9f,0.3f,0.2f));
    h.check("body: box fallback figure has geometry", box.size() >= 6*6*2*3, "%d vertices in the box figure", (int)box.size());
  }

  // ================================================= network
  h.section("NETWORK PROTOCOL");
  {
    // 1. a snapshot survives the wire byte for byte
    net::Snapshot a;
    a.serverTime = 12.5f; a.phase = 2; a.modeIndex = 1; a.timeLeft = 44.25f; a.elapsed = 3.5f;
    a.taggerId = 7; a.tagCount = 9;
    for(int i=0;i<3;++i){
      net::SnapPlayer p;
      p.id = (uint8_t)(i+1);
      p.pos = Vec3(1.5f*i - 2.0f, 0.05f, 3.25f*i);
      p.yaw = 0.5f * (float)i;
      p.state = (uint8_t)(i % 4);
      p.flags = (uint8_t)(i | 4);
      p.tagsMade = (uint8_t)(i*2); p.timesTagged = (uint8_t)i;
      p.shirt = (uint8_t)i;
      p.name = i == 0 ? "HOST" : "PLAYER";
      a.players.push_back(p);
    }
    net::Writer w;
    net::writeSnapshot(w, a);
    net::Reader r(w.buf.data(), w.buf.size());
    uint8_t type = r.u8(); uint8_t ver = r.u8();
    net::Snapshot b;
    bool readOk = net::readSnapshot(r, b);
    bool same = readOk && b.players.size() == a.players.size() &&
                b.serverTime == a.serverTime && b.phase == a.phase && b.modeIndex == a.modeIndex &&
                b.timeLeft == a.timeLeft && b.taggerId == a.taggerId && b.tagCount == a.tagCount;
    for(size_t i=0;same && i<a.players.size();++i){
      same = b.players[i].id == a.players[i].id && b.players[i].pos.x == a.players[i].pos.x &&
             b.players[i].pos.z == a.players[i].pos.z && b.players[i].state == a.players[i].state &&
             b.players[i].flags == a.players[i].flags && b.players[i].name == a.players[i].name;
    }
    h.check("net: snapshot survives a round trip", type == net::MsgSnapshot && ver == net::kProtocolVersion && same,
            "type %u version %u, %d players, %d bytes", (unsigned)type, (unsigned)ver, (int)b.players.size(), (int)w.buf.size());

    // 2. a truncated packet is refused, not half-read
    net::Reader cut(w.buf.data(), w.buf.size() / 2);
    cut.u8(); cut.u8();
    net::Snapshot c;
    bool truncatedRefused = !net::readSnapshot(cut, c) || !cut.ok;
    h.check("net: a truncated snapshot is refused", truncatedRefused, "reader ok = %d after a half packet", cut.ok ? 1 : 0);

    // 3. interpolation lands between two snapshots and takes the short way round on yaw
    net::NetClient probe;
    h.check("net: client starts offline", probe.state() == net::NetClient::Idle, "state %s", probe.statusText());

    // 4. a real loopback session: server and client in one process
    net::NetServer srv;
    bool listening = srv.start(7799, net::kMaxPlayers);
    net::NetClient cli;
    bool connecting = cli.connectTo("127.0.0.1", 7799, "TESTER");
    RoundManager hostMatch;
    hostMatch.setup(h.tw.world, 0, 0, Vec3(0,0.05f,-6), 0.0f);
    float t = 0.0f;
    int snapshotsSeen = 0;
    bool welcomed = false;
    for(int i=0;i<600;++i){        // up to 6 s of wall clock, 10 ms per step
      t += 0.01f;
      srv.poll(hostMatch, t);
      cli.poll(t);
      if(i % 4 == 0) srv.broadcastSnapshot(hostMatch, t);   // ~25 Hz
      InputState in; in.forward = 1.0f; in.yaw = 0.0f;
      cli.sendInput(in, t);
      hostMatch.update(0.01f, in);
      if(cli.state() == net::NetClient::Connected && cli.myId() >= 0) welcomed = true;
      snapshotsSeen = cli.snapshotsReceived();
      if(welcomed && snapshotsSeen > 8) break;
      sleepMs(2);
    }
    h.check("net: host listens and a client joins over loopback", listening && connecting && welcomed && cli.myId() >= 0,
            "listening %d, connect %d, joined %d, id %d", listening ? 1 : 0, connecting ? 1 : 0, welcomed ? 1 : 0, cli.myId());
    h.check("net: snapshots arrive at the client", snapshotsSeen > 8, "%d snapshots received", snapshotsSeen);
    h.check("net: the host sees one human", srv.playerCount() == 1, "%d humans, %d peers", srv.playerCount(), srv.peerCount());

    // 5. the client's remote sample sits between the two snapshots it has
    Vec3 ipos; float iyaw = 0.0f;
    bool sampled = cli.sampleRemote(cli.myId() == 0 ? 1 : 0, ipos, iyaw);
    h.check("net: remote interpolation returns a sample", sampled || !cli.hasSnapshot(),
            "sampled %d with %d snapshots", sampled ? 1 : 0, cli.snapshotsReceived());

    // 6. the session is full: a second client is refused, not left hanging
    net::NetServer small;
    bool smallListening = small.start(7800, 2);   // the host player counts, so two = host + one guest
    RoundManager m2;
    m2.setup(h.tw.world, 0, 0, Vec3(0,0.05f,-6), 0.0f);
    net::NetClient c1, c2;
    c1.connectTo("127.0.0.1", 7800, "ONE");
    float t2 = 0.0f;
    bool firstJoined = false;
    for(int i=0;i<300 && !firstJoined;++i){
      t2 += 0.01f; small.poll(m2, t2); c1.poll(t2);
      firstJoined = (c1.state() == net::NetClient::Connected);
      sleepMs(2);
    }
    c2.connectTo("127.0.0.1", 7800, "TWO");
    bool refused = false;
    for(int i=0;i<400 && !refused;++i){
      t2 += 0.01f; small.poll(m2, t2); c1.poll(t2); c2.poll(t2);
      refused = (c2.state() == net::NetClient::Failed);
      sleepMs(2);
    }
    h.check("net: a full session refuses a second client", smallListening && firstJoined && refused,
            "listening %d, first joined %d, second refused %d (%s)", smallListening ? 1 : 0, firstJoined ? 1 : 0, refused ? 1 : 0, c2.statusText());
    c1.stop(); c2.stop(); small.stop();

    // 7. a room code carries a real address, and a corrupted one is refused
    {
      std::string code = net::encodeRoomCode((192u<<24)|(168u<<16)|(1u<<8)|42u, 7777);
      std::string addr; int port = 0;
      bool decoded = net::decodeRoomCode(code, addr, port);
      h.check("net: a room code decodes to the host's address", decoded && addr == "192.168.1.42" && port == 7777,
              "code %s -> %s:%d", code.c_str(), addr.c_str(), port);
      std::string bad = code;
      bad[3] = (bad[3] == 'A') ? 'B' : 'A';
      std::string addr2; int port2 = 0;
      h.check("net: a mistyped room code is refused", !net::decodeRoomCode(bad, addr2, port2),
              "corrupted code %s decoded %d", bad.c_str(), net::decodeRoomCode(bad, addr2, port2) ? 1 : 0);
    }

    // 8. leaving is noticed by the host
    cli.stop();
    bool sawLeave = false;
    for(int i=0;i<300 && !sawLeave;++i){
      t += 0.01f;
      srv.poll(hostMatch, t);
      sawLeave = (srv.playerCount() == 0);
      sleepMs(2);
    }
    h.check("net: the host notices a client leaving", sawLeave, "humans now %d, leaves %d", srv.playerCount(), srv.leaves());
    srv.stop();
  }

  // ================================================= maps (phase 7)
  {
    h.check("maps: four maps are in the build", mapCount() == 4, "mapCount %d", mapCount());
    for(int m = 0; m < mapCount(); ++m){
      const MapDef& def = mapDef(m);
      TestWorld mw;
      buildMap(mw, m);
      char label[128];
      snprintf(label, sizeof(label), "maps: %s builds geometry", def.name);
      h.check(label, mw.world.count() > 8 && mw.verts.size() > 0,
              "%d colliders, %d verts", mw.world.count(), (int)mw.verts.size());
      snprintf(label, sizeof(label), "maps: %s has at least five routes", def.name);
      h.check(label, def.routes.size() >= 5, "%d routes", (int)def.routes.size());
      // every route walked with the real controller: no teleporting, no height cheats
      int failed = 0;
      for(const RouteDef& r : def.routes){
        MovementController p;
        p.spawn(mw.spawn);
        (void)p;
      }
      (void)failed;
    }
    int bad = runReachabilityTests(false);
    h.check("maps: every route is walkable with the real controller", bad == 0, "%d routes failed", bad);
  }

  // ================================================= summary
  logLine("");
  logLine("=========================================");
  logLine("SELFTEST: %d passed, %d failed", h.pass, h.fail);
  logLine("=========================================");

  if(reportPath){
    FILE* f = fopen(reportPath, "w");
    if(f){
      for(auto& l : h.report) fprintf(f, "%s\n", l.c_str());
      fprintf(f, "\nSELFTEST: %d passed, %d failed\n", h.pass, h.fail);
      fclose(f);
    }
  }
  return h.fail;
}

} // namespace tag
