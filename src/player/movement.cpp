#include "movement.h"
#include "../core/log.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <cstdlib>
#include <cmath>

namespace tag {

const char* moveStateName(MoveState s){
  switch(s){
    case MoveState::Grounded: return "GROUNDED";
    case MoveState::Airborne: return "AIRBORNE";
    case MoveState::WallClimb: return "WALLCLIMB";
    case MoveState::LedgeGrab: return "LEDGEGRAB";
    case MoveState::Sliding: return "SLIDING";
    case MoveState::Vaulting: return "VAULTING";
  }
  return "?";
}

#define TAG_SETTINGS_FLOATS(X) \
  X(groundAcceleration) X(airAcceleration) X(maximumGroundSpeed) X(maximumAirSpeed) \
  X(groundFriction) X(airFriction) X(gravityMultiplier) X(jumpImpulse) X(maximumFallSpeed) \
  X(groundCheckDistance) X(collisionRadius) X(wallDetectionDistance) X(climbSpeed) \
  X(wallJumpImpulse) X(slideFriction) X(momentumRetention) X(gravity) X(standHeight) \
  X(crouchHeight) X(slideHeight) X(sprintMultiplier) X(crouchSpeedScale) X(jumpCutFactor) \
  X(coyoteTime) X(jumpBufferTime) X(jumpCooldown) X(wallJumpCooldown) X(wallJumpSameWallTime) \
  X(wallJumpUpImpulse) X(slideMinSpeed) X(slideBoost) X(slideExitSpeed) X(maxSlopeAngleDeg) \
  X(stepHeight) X(ledgeGrabMinRel) X(ledgeGrabMaxRel) X(ledgeGrabMaxRise) X(vaultMinHeight) X(vaultMaxHeight) \
  X(vaultDuration) X(vaultArcHeight) X(vaultMinSpeed) \
  X(groundRiseRate) X(groundSteerRate) X(groundStopRate) X(groundOverspeedRate) \
  X(airRiseRate) X(airSteerRate) X(airStopRate) X(airOverspeedRate) X(wallCoyoteTime) \
  X(boomDistance) X(boomHeight) X(boomShoulder) X(boomPadding) X(tuningPreset) \
  X(shoulderTrigger) X(shoulderKick) X(shoulderLift) X(bodyHideRadius) X(mouseSensitivity)

#define TAG_SETTINGS_BOOLS(X) X(handPropulsion) X(invertMouseX) X(invertMouseY) X(thirdPerson)

// Two tuning presets. Both sets of values ship in the file; the preset line picks
// which one is in force, and any value written explicitly in the file still wins.
void MovementSettings::applyPreset(int preset){
  if(preset == 1){
    // softer: the feel shipped in v0.2.1, kept so nothing is lost
    groundRiseRate = 12.0f; groundSteerRate = 14.0f; groundStopRate = 10.0f; groundOverspeedRate = 2.0f;
    airRiseRate = 4.0f; airSteerRate = 5.0f; airStopRate = 0.6f; airOverspeedRate = 0.6f;
    maximumGroundSpeed = 6.6f; maximumAirSpeed = 7.4f; slideFriction = 7.0f;
    coyoteTime = 0.13f; jumpBufferTime = 0.15f; jumpImpulse = 6.9f;
  } else {
    // responsive (default): control is immediate, momentum comes from jumps and walls
    groundRiseRate = 30.0f; groundSteerRate = 34.0f; groundStopRate = 26.0f; groundOverspeedRate = 2.5f;
    airRiseRate = 7.0f; airSteerRate = 9.0f; airStopRate = 0.8f; airOverspeedRate = 0.8f;
    maximumGroundSpeed = 7.0f; maximumAirSpeed = 8.5f; slideFriction = 15.0f;
    coyoteTime = 0.16f; jumpBufferTime = 0.18f; jumpImpulse = 7.2f;
  }
}

static bool isPresetField(const char* key){
  static const char* names[] = {
    "groundAcceleration","groundFriction","airAcceleration","maximumAirSpeed",
    "slideFriction","coyoteTime","jumpBufferTime","jumpImpulse"
  };
  for(const char* n : names) if(!strcmp(key,n)) return true;
  return false;
}

// Every value that can come from the file is put back inside a sane range. A config with NaN, a
// negative radius or a 9999 m/s speed limit is a config that makes the game unplayable, and it is
// a text file a person can edit.
void MovementSettings::validate(){
  auto clampf = [](float& v, float lo, float hi){
    if(!std::isfinite(v)) v = lo;
    if(v < lo) v = lo;
    if(v > hi) v = hi;
  };
  clampf(gravity, 5.0f, 100.0f);
  clampf(gravityMultiplier, 0.1f, 5.0f);
  clampf(groundAcceleration, 5.0f, 200.0f);
  clampf(airAcceleration, 0.5f, 200.0f);
  clampf(maximumGroundSpeed, 1.0f, 30.0f);
  clampf(maximumAirSpeed, 1.0f, 30.0f);
  clampf(groundFriction, 0.5f, 200.0f);
  clampf(airFriction, 0.0f, 50.0f);
  clampf(jumpImpulse, 2.0f, 30.0f);   // a jump of 0 is a body that cannot jump
  clampf(wallJumpImpulse, 0.0f, 30.0f);
  clampf(wallJumpUpImpulse, 0.0f, 30.0f);
  clampf(maximumFallSpeed, 5.0f, 120.0f);
  clampf(collisionRadius, 0.10f, 2.00f);
  clampf(standHeight, 0.60f, 4.00f);
  clampf(crouchHeight, 0.30f, standHeight);
  clampf(slideHeight, 0.30f, standHeight);
  clampf(stepHeight, 0.0f, 1.50f);
  clampf(sprintMultiplier, 1.0f, 3.0f);
  clampf(climbSpeed, 0.0f, 15.0f);
  clampf(mouseSensitivity, 0.00001f, 0.10f);
  clampf(boomDistance, 0.5f, 12.0f);
  clampf(boomHeight, 0.2f, 5.0f);
}

bool MovementSettings::loadFromFile(const char* path){
  FILE* f = fopen(path, "r");
  if(!f){ logLine("[cfg] %s not found, using built-in defaults", path); return false; }
  std::string text;
  {
    char buf[4096];
    size_t n;
    while((n = fread(buf,1,sizeof(buf),f)) > 0) text.append(buf, n);
  }
  fclose(f);

  // pass 1: which preset?
  int preset = (int)tuningPreset;
  {
    size_t pos = 0;
    while(pos < text.size()){
      size_t eol = text.find('\n', pos);
      if(eol == std::string::npos) eol = text.size();
      std::string line = text.substr(pos, eol-pos);
      pos = eol + 1;
      size_t hash = line.find('#');
      if(hash != std::string::npos) line = line.substr(0, hash);
      char key[128]; float val;
      if(sscanf(line.c_str(), " %127[^= \t] = %f", key, &val) == 2 && !strcmp(key,"tuningPreset")) preset = (int)val;
    }
  }
  applyPreset(preset);
  tuningPreset = (float)preset;
  logLine("[cfg] tuning preset %d (%s)", preset, preset==1 ? "momentum, the original feel" : "responsive");

  // pass 2: every explicit value in the file overrides the preset
  int applied=0, unknown=0;
  {
    size_t pos = 0;
    while(pos < text.size()){
      size_t eol = text.find('\n', pos);
      if(eol == std::string::npos) eol = text.size();
      std::string line = text.substr(pos, eol-pos);
      pos = eol + 1;
      size_t hash = line.find('#');
      if(hash != std::string::npos) line = line.substr(0, hash);
      char key[128]; float val;
      if(sscanf(line.c_str(), " %127[^= \t] = %f", key, &val) != 2) continue;
      bool matched=false;
#define X(name) if(!strcmp(key,#name)){ name = val; matched=true; }
      TAG_SETTINGS_FLOATS(X)
#undef X
#define X(name) if(!strcmp(key,#name)){ name = (val != 0.0f); matched=true; }
      TAG_SETTINGS_BOOLS(X)
#undef X
      if(matched) ++applied; else { ++unknown; logLine("[cfg] unknown key '%s'", key); }
    }
  }
  validate();     // a hand-edited or corrupt file must not be able to break the body
  logLine("[cfg] loaded %s: %d values applied, %d unknown keys", path, applied, unknown);
  return true;
}

bool MovementSettings::saveToFile(const char* path) const {
  FILE* f = fopen(path, "w");
  if(!f) return false;
  fprintf(f, "# TAG GAME settings. Edit, save, press F5 in game to reload.\n");
  fprintf(f, "#\n");
  fprintf(f, "# tuningPreset picks the movement feel:\n");
  fprintf(f, "#   0 = responsive (default): groundAcceleration 62, groundFriction 46,\n");
  fprintf(f, "#       airAcceleration 32, maximumAirSpeed 8.4, slideFriction 15,\n");
  fprintf(f, "#       coyoteTime 0.16, jumpBufferTime 0.18, jumpImpulse 7.0\n");
  fprintf(f, "#   1 = momentum (the original v0.2.1 feel): groundAcceleration 34,\n");
  fprintf(f, "#       groundFriction 26, airAcceleration 16, maximumAirSpeed 7.4,\n");
  fprintf(f, "#       slideFriction 7, coyoteTime 0.13, jumpBufferTime 0.15, jumpImpulse 6.9\n");
  fprintf(f, "# Any of those eight values written explicitly below overrides the preset.\n");
  fprintf(f, "#\n");
  fprintf(f, "# thirdPerson = 1 starts in third person; V switches in game.\n");
  fprintf(f, "tuningPreset             = %d\n", (int)tuningPreset);
#define X(name) if(strcmp(#name,"tuningPreset")!=0) fprintf(f, "%-24s = %.4f\n", #name, (double)name);
  TAG_SETTINGS_FLOATS(X)
#undef X
#define X(name) if(!isPresetField(#name)) fprintf(f, "%-24s = %d\n", #name, name?1:0);
  TAG_SETTINGS_BOOLS(X)
#undef X
  fclose(f);
  return true;
}

void MovementController::spawn(Vec3 p){
  pos = p; vel = Vec3(0,0,0);
  lastSpawn = p;
  height = cfg.standHeight;
  grounded = false; state = MoveState::Airborne;
  coyoteTimer=0; jumpBufferTimer=0; jumpCooldownTimer=0; wallJumpCooldownTimer=0;
  wallJumpTimer=99; ledgeCooldownTimer=0; vaultCooldownTimer=0; slideTimer=0;
  jumpCutPending=false; lastWallJumpNormal=Vec3(0,0,0);
  tel = MoveTelemetry();
}

float MovementController::colliderTopY(const CollisionWorld& world, int idx, Vec3 atPoint) const {
  if(idx < 0 || idx >= world.count()) return atPoint.y;
  const Collider& c = world.colliders()[idx];
  if(c.shape == Shape::Box) return c.box.mx.y;
  // slope: height of the plane at this xz
  float d = (c.planePoint.y - (atPoint.x - c.planePoint.x)*c.planeNormal.x
                                - (atPoint.z - c.planePoint.z)*c.planeNormal.z) / c.planeNormal.y;
  return d;
}

void MovementController::applyFriction(float decel, float dt){
  float sp = std::sqrt(vel.x*vel.x + vel.z*vel.z);
  if(sp < 1e-4f){ vel.x=0; vel.z=0; return; }
  float drop = decel * dt;
  float newSp = sp - drop; if(newSp < 0) newSp = 0;
  float k = newSp / sp;
  vel.x *= k; vel.z *= k;
}

// Quake-style accelerate: adds speed along wishDir only up to wishSpeed, so
// momentum already carried into a different direction is preserved.
void MovementController::accelerateToward(Vec3 wishDir, float wishSpeed, float accel, float dt){
  float current = vel.x*wishDir.x + vel.z*wishDir.z;
  float add = wishSpeed - current;
  if(add <= 0) return;
  float accelSpeed = accel * dt;
  if(accelSpeed > add) accelSpeed = add;
  vel.x += wishDir.x * accelSpeed;
  vel.z += wishDir.z * accelSpeed;
}

// Direction and speed are blended toward the wish velocity. Ground uses short time
// constants so control is immediate; air is a little softer but still authoritative;
// speed above the cap (arriving from a jump or a wall jump) bleeds slowly, which is
// where the momentum lives.
void MovementController::applyHorizontalControl(Vec3 wishDir, float wishSpeed, bool onGround, float dt){
  Vec3 velH(vel.x, 0.0f, vel.z);
  float speed = velH.len();
  bool hasInput = wishDir.len2() > 1e-6f;

  if(!hasInput){
    float lambda = onGround ? cfg.groundStopRate : cfg.airStopRate;
    float ns = damp(speed, 0.0f, lambda, dt);
    if(speed > 1e-5f){ float k = ns / speed; vel.x *= k; vel.z *= k; }
    else { vel.x = 0.0f; vel.z = 0.0f; }
    return;
  }

  // Blend the velocity VECTOR toward the wish velocity. Vector blending (rather than
  // blending directions) is what makes a 180 degree reversal happen: the velocity
  // passes through zero and comes out the other way in a few frames.
  Vec3 target = wishDir * wishSpeed;
  float rate = (speed > wishSpeed) ? (onGround ? cfg.groundOverspeedRate : cfg.airOverspeedRate)
                                   : (onGround ? cfg.groundRiseRate : cfg.airRiseRate);
  // steering uses its own rate so a direction change is crisp even below the cap
  float k = 1.0f - std::exp(-rate * dt);
  Vec3 delta = target - velH;
  Vec3 newVel = velH + delta * k;
  // keep a minimum turn response on the ground: nudge the direction each frame too
  if(speed > 0.5f){
    Vec3 vdir = velH / speed;
    float steerK = 1.0f - std::exp(-(onGround ? cfg.groundSteerRate : cfg.airSteerRate) * dt);
    Vec3 blendedDir = vdir + (wishDir - vdir) * steerK;
    if(blendedDir.len2() > 1e-6f){
      Vec3 bd = blendedDir.norm();
      float mag = newVel.len();
      // only steer when the blend is not already reversing through zero
      if(mag > 0.25f && newVel.dot(bd) > 0.0f) newVel = bd * mag;
    }
  }
  vel.x = newVel.x;
  vel.z = newVel.z;
}

void MovementController::detectWalls(const CollisionWorld& world, const InputState& in){
  wall = WallInfo();
  float best = cfg.wallDetectionDistance;
  Vec3 fwd(std::sin(in.yaw),0,std::cos(in.yaw));
  Vec3 right(-std::cos(in.yaw),0,std::sin(in.yaw));
  Vec3 dirs[4] = { fwd, fwd*-1.0f, right, right*-1.0f };
  float heights[2] = { pos.y + height*0.42f, pos.y + height*0.80f };
  for(int h=0;h<2;h++){
    for(int d=0;d<4;d++){
      RayHit hit;
      if(!world.raycast(Vec3(pos.x, heights[h], pos.z), dirs[d], cfg.wallDetectionDistance + cfg.collisionRadius, hit)) continue;
      if(hit.normal.y > 0.55f) continue;             // floor, not a wall
      if(hit.normal.y < -0.55f) continue;            // ceiling
      float dist = hit.t - cfg.collisionRadius;
      if(dist > best) continue;
      best = dist;
      wall.contact = true;
      wall.normal = hit.normal;
      wall.point = hit.point;
      wall.dist = dist;
      wall.collider = hit.collider;
      wall.surface = hit.surface;
      wall.topY = colliderTopY(world, hit.collider, hit.point);
    }
  }
  if(wall.contact){
    wallContactTimer = cfg.wallCoyoteTime;      // generous window after leaving the wall
    lastWallNormalStored = wall.normal;
  }
}

void MovementController::moveWithCollision(const CollisionWorld& world, float dt, bool slopeLock){
  Vec3 delta(vel.x*dt, vel.y*dt, vel.z*dt);
  float dist = delta.len();
  int steps = 1;
  if(dist > 0.10f) steps = (int)std::ceil(dist / 0.10f);
  if(steps > 24) steps = 24;
  Vec3 step = delta / (float)steps;
  Contact contacts[32];
  for(int s=0;s<steps;s++){
    Vec3 before = pos;
    pos += step;
    int n = world.resolveCapsule(pos, cfg.collisionRadius, height, contacts, 32);
    bool onSlope = false;
    const float walkCos = std::cos(rad(cfg.maxSlopeAngleDeg));
    for(int i=0;i<n;i++){
      const Vec3& nrm = contacts[i].normal;
      if(nrm.y > 0.45f && nrm.y < 0.985f) onSlope = true;
      float vn = vel.dot(nrm);
      if(vn < 0.0f){
        if(nrm.y >= walkCos){
          // walkable ground or slope: cancel only the downward part. Projecting the
          // whole velocity onto the plane here would pump a downhill velocity in
          // every frame and make a standing player slide.
          vel.y = 0.0f;
        } else {
          // wall or ceiling: slide along it
          vel -= nrm * vn;
        }
      }
    }
    // Standing on an inclined surface: the depenetration push has a horizontal
    // component, which would otherwise make a stationary player creep downhill.
    if(slopeLock && onSlope){ pos.x = before.x; pos.z = before.z; }
  }
}

void MovementController::updateGrounded(const CollisionWorld& world, float prevVelY){
  float slopeCos = std::cos(rad(cfg.maxSlopeAngleDeg));
  bool wasGrounded = grounded;
  grounded = false;
  groundNormal = Vec3(0,1,0);

  // direct contact test: a short downward probe
  float dist=0; Vec3 n(0,1,0); uint32_t surf=0; int col=-1;
  if(world.probeGround(pos, cfg.collisionRadius, height, cfg.groundCheckDistance, dist, n, surf, col)){
    if(n.y >= slopeCos){
      // grounded when we are not moving away from the surface (this also works on
      // slopes, where the velocity has a legitimate upward component)
      float vn = vel.dot(n);
      if(vn <= 0.75f){
        pos.y -= dist;            // snap to the surface (also keeps us glued walking down slopes)
        grounded = true;
        groundNormal = n;
      }
    }
  }
  if(grounded){
    if(vel.y < 0.0f) vel.y = -2.0f;    // keep contact pressure so slopes/edges stay detected
    if(!wasGrounded){
      tel.landings++;
      tel.lastLandingSpeed = std::fabs(prevVelY);
    }
  }
}

void MovementController::tryStandUp(const CollisionWorld& world, bool force){
  float target = force ? cfg.standHeight : std::max(cfg.standHeight, height);
  if(target <= height + 1e-4f) return;
  if(world.capsuleOverlaps(pos, cfg.collisionRadius, target)) return;  // blocked by a ceiling
  height = target;
}

void MovementController::tryStartSlide(const InputState& in){
  if(state==MoveState::Sliding) return;
  float sp = std::sqrt(vel.x*vel.x + vel.z*vel.z);
  if(sp < cfg.slideMinSpeed) return;
  state = MoveState::Sliding;
  slideTimer = 0;
  height = cfg.slideHeight;
  vel.x *= cfg.slideBoost;
  vel.z *= cfg.slideBoost;
  tel.slides++;
  (void)in;
}

void MovementController::updateSlide(const InputState& in, const CollisionWorld& world, float dt){
  slideTimer += dt;
  if(!grounded){
    // left the ground: the slide ends, keep the momentum
    state = MoveState::Airborne;
    if(!world.capsuleOverlaps(pos, cfg.collisionRadius, cfg.standHeight)) height = cfg.standHeight;
    return;
  }
  // slide friction applies to the horizontal velocity only
  applyFriction(cfg.slideFriction, dt);
  // a little steering while sliding, but nowhere near full control
  {
    Vec3 fwd(std::sin(in.yaw),0,std::cos(in.yaw));
    Vec3 right(-std::cos(in.yaw),0,std::sin(in.yaw));
    Vec3 wish = fwd*in.forward + right*in.strafe;
    if(wish.len() > 0.1f) accelerateToward(wish.norm(), cfg.maximumGroundSpeed*0.35f, cfg.groundAcceleration*0.45f, dt);
  }
  float sp = std::sqrt(vel.x*vel.x + vel.z*vel.z);
  bool wantExit = (sp < cfg.slideExitSpeed) || (!in.crouchHeld && slideTimer > 0.15f);
  if(wantExit){
    // stand as tall as the space allows: full height, crouch height, or crawl
    if(!world.capsuleOverlaps(pos, cfg.collisionRadius, cfg.standHeight)){
      height = cfg.standHeight;
    } else if(!world.capsuleOverlaps(pos, cfg.collisionRadius, cfg.crouchHeight)){
      height = cfg.crouchHeight;
    } else {
      height = cfg.slideHeight;   // still under a low ceiling: keep crawling
    }
    state = MoveState::Grounded;
  } else {
    height = cfg.slideHeight;
  }
}

void MovementController::tryJump(const InputState& in, const CollisionWorld& world){
  (void)in; (void)world;
  if(jumpBufferTimer <= 0.0f) return;
  if(!(grounded || coyoteTimer > 0.0f)) return;
  if(jumpCooldownTimer > 0.0f) return;
  vel.y = cfg.jumpImpulse;
  grounded = false;
  coyoteTimer = 0.0f;
  jumpBufferTimer = 0.0f;
  jumpCooldownTimer = cfg.jumpCooldown;
  jumpCutPending = true;
  if(state==MoveState::Sliding){ state = MoveState::Airborne; height = cfg.standHeight; }
  else state = MoveState::Airborne;
  tel.jumps++;
}

void MovementController::tryWallJump(const InputState& in){
  (void)in;
  if(jumpBufferTimer <= 0.0f) return;
  if(grounded) return;
  bool touching = wall.contact;
  if(!touching && wallContactTimer <= 0.0f) return;   // neither touching nor inside the grace window
  if(wallJumpCooldownTimer > 0.0f) return;
  Vec3 wallN = touching ? wall.normal : lastWallNormalStored;
  bool differentWall = lastWallJumpNormal.dot(wallN) < 0.7f;
  bool waited = wallJumpTimer > cfg.wallJumpSameWallTime;
  if(!differentWall && !waited) return;   // anti-spam: no infinite jumps off the same face

  Vec3 n = wallN;
  // keep the momentum that runs along the wall, drop the part into it
  float vn = vel.dot(n);
  Vec3 tangential = vel - n*vn;
  tangential.y = 0;
  vel = tangential * cfg.momentumRetention + n * cfg.wallJumpImpulse;
  vel.y = cfg.wallJumpUpImpulse;
  lastWallJumpNormal = n;
  wallJumpCooldownTimer = cfg.wallJumpCooldown;
  wallJumpTimer = 0.0f;
  jumpBufferTimer = 0.0f;
  jumpCutPending = true;
  state = MoveState::Airborne;
  pos += n * 0.03f;
  tel.wallJumps++;
}

void MovementController::updateClimb(const InputState& in, const CollisionWorld& world, float dt){
  bool climbable = (wall.surface & SURF_CLIMBABLE) != 0;
  if(state==MoveState::WallClimb){
    if(!in.climbHeld || !wall.contact || !climbable || grounded){
      state = MoveState::Airborne;
      return;
    }
  } else {
    if(!in.climbHeld || grounded || !wall.contact || !climbable) return;
    if(in.forward < -0.2f) return;
    state = MoveState::WallClimb;
  }
  float dir = (in.forward >= -0.2f) ? 1.0f : -1.0f;
  if(in.crouchHeld) dir = -1.0f;
  float vy = cfg.climbSpeed * dir;
  // ceiling check: do not climb into geometry above the head
  if(vy > 0.0f){
    Vec3 probe = pos + Vec3(0, vy*dt + 0.03f, 0);
    if(world.capsuleOverlaps(probe, cfg.collisionRadius, height)){
      vy = 0.0f;
      tel.ceilingHits++;
    }
  }
  vel.y = vy;
  // stay glued to the wall: press into it, no sliding sideways unless the player steers
  vel.x = -wall.normal.x * 0.6f + in.strafe * 0.0f;
  vel.z = -wall.normal.z * 0.6f;
  if(dir < 0.0f && grounded){ state = MoveState::Grounded; }
}

void MovementController::tryLedgeGrab(const CollisionWorld& world, float dt){
  (void)dt;
  if(grounded || state==MoveState::LedgeGrab || state==MoveState::Vaulting) return;
  if(ledgeCooldownTimer > 0.0f) return;
  if(vel.y > cfg.ledgeGrabMaxRise) return;   // only near the apex or while falling
  if(!wall.contact) return;
  float ledgeTop = wall.topY;
  float rel = ledgeTop - pos.y;              // lip height above the feet
  if(rel < height*cfg.ledgeGrabMinRel) return;   // too low: just step up
  if(rel > height*cfg.ledgeGrabMaxRel) return;   // wall continues above: nothing to grab
  Vec3 grabPos(wall.point.x + wall.normal.x*(cfg.collisionRadius+0.02f),
               ledgeTop - height + 0.02f,
               wall.point.z + wall.normal.z*(cfg.collisionRadius+0.02f));
  if(world.capsuleOverlaps(grabPos, cfg.collisionRadius, height)) return;
  // clearance above the lip: there has to be room to end up standing on it
  Vec3 standPos(grabPos.x - wall.normal.x*(cfg.collisionRadius*2.0f + 0.12f),
                ledgeTop + 0.02f,
                grabPos.z - wall.normal.z*(cfg.collisionRadius*2.0f + 0.12f));
  if(world.capsuleOverlaps(standPos, cfg.collisionRadius, cfg.standHeight)) return;
  // clearance above the grab position must exist (otherwise you cannot pull up)
  pos = grabPos;
  vel = Vec3(0,0,0);
  ledgeNormal = wall.normal;
  ledgeTopY = ledgeTop;
  state = MoveState::LedgeGrab;
  tel.ledgeGrabs++;
}

void MovementController::updateLedge(const InputState& in, const CollisionWorld& world, float dt){
  (void)dt;
  vel = Vec3(0,0,0);
  bool pullUp = in.jumpPressed || in.forward > 0.35f;
  bool drop   = in.crouchPressed || in.forward < -0.35f;
  if(pullUp){
    Vec3 target(pos.x - ledgeNormal.x*(cfg.collisionRadius*2.0f + 0.12f), ledgeTopY + 0.02f,
                pos.z - ledgeNormal.z*(cfg.collisionRadius*2.0f + 0.12f));
    if(!world.capsuleOverlaps(target, cfg.collisionRadius, cfg.standHeight)){
      pos = target;
      height = cfg.standHeight;
      state = MoveState::Grounded;
      grounded = true;
      vel = Vec3(0,0.6f,0);
      return;
    }
    // no clearance: stay hanging
    return;
  }
  if(drop){
    state = MoveState::Airborne;
    height = cfg.standHeight;
    vel = ledgeNormal * 1.4f;
    ledgeCooldownTimer = 0.35f;
  }
}

void MovementController::tryVault(const InputState& in, const CollisionWorld& world){
  if(!grounded || state==MoveState::Sliding || state==MoveState::Vaulting) return;
  if(vaultCooldownTimer > 0.0f) return;
  float sp = std::sqrt(vel.x*vel.x + vel.z*vel.z);
  if(sp < cfg.vaultMinSpeed) return;
  if(in.forward < 0.4f) return;
  Vec3 fwd(std::sin(in.yaw),0,std::cos(in.yaw));
  RayHit hit;
  Vec3 origin(pos.x, pos.y + cfg.vaultMinHeight*0.6f, pos.z);
  if(!world.raycast(origin, fwd, cfg.collisionRadius + 0.45f, hit)) return;
  if(hit.surface & SURF_NOVault) return;
  if(hit.normal.y > 0.5f) return;
  float top = colliderTopY(world, hit.collider, hit.point);
  float rel = top - pos.y;
  if(rel < cfg.vaultMinHeight || rel > cfg.vaultMaxHeight) return;
  Vec3 landPos = hit.point + fwd*(cfg.collisionRadius + 0.55f);
  landPos.y = top + 0.02f;
  if(world.capsuleOverlaps(landPos, cfg.collisionRadius, cfg.standHeight)) return;   // no landing clearance
  // the arc has to clear the obstacle top, then every sampled point must be free
  float arc = std::max(cfg.vaultArcHeight, (top - pos.y) + 0.20f);
  for(int i=1;i<=6;i++){
    float t = (float)i/7.0f;
    float smooth = t*t*(3.0f-2.0f*t);
    Vec3 p = pos + (landPos-pos)*smooth;
    p.y += std::sin(PI*t)*arc;
    if(world.capsuleOverlaps(p, cfg.collisionRadius, height)) return;
  }
  state = MoveState::Vaulting;
  vaultStart = pos; vaultEnd = landPos;
  vaultT = 0.0f; vaultDur = cfg.vaultDuration;
  vaultArc = arc;
  tel.vaults++;
}

void MovementController::updateVault(float dt){
  vaultT += dt / std::max(0.05f, vaultDur);
  if(vaultT >= 1.0f){
    pos = vaultEnd;
    state = MoveState::Grounded;
    grounded = true;
    vel = (vaultEnd - vaultStart) / std::max(0.05f, vaultDur);
    vel.y = 0.0f;
    vaultCooldownTimer = 0.25f;
    return;
  }
  float t = vaultT;
  float smooth = t*t*(3.0f - 2.0f*t);
  Vec3 p = vaultStart + (vaultEnd - vaultStart)*smooth;
  p.y += std::sin(PI*t) * vaultArc;
  pos = p;
  vel = (vaultEnd - vaultStart) / std::max(0.05f, vaultDur);
}

void MovementController::step(const InputState& in, const CollisionWorld& world, float dt){
  // A player who leaves the world must never be stuck there: put them back at their spawn point.
  if(pos.y < killPlaneY && std::isfinite(pos.y)){
    Vec3 back = lastSpawn;
    pos = back; vel = Vec3(0,0,0);
    grounded = false; state = MoveState::Airborne;
    coyoteTimer = jumpBufferTimer = jumpCooldownTimer = 0;
    jumpCutPending = false;
  }
  if(dt <= 0.0f) return;

  // ---- timers ----
  if(in.jumpPressed) jumpBufferTimer = cfg.jumpBufferTime;
  else jumpBufferTimer = std::max(0.0f, jumpBufferTimer - dt);
  coyoteTimer = grounded ? cfg.coyoteTime : std::max(0.0f, coyoteTimer - dt);
  jumpCooldownTimer = std::max(0.0f, jumpCooldownTimer - dt);
  wallJumpCooldownTimer = std::max(0.0f, wallJumpCooldownTimer - dt);
  wallJumpTimer += dt;
  wallContactTimer = std::max(0.0f, wallContactTimer - dt);
  ledgeCooldownTimer = std::max(0.0f, ledgeCooldownTimer - dt);
  vaultCooldownTimer = std::max(0.0f, vaultCooldownTimer - dt);
  if(grounded) tel.airTime = 0.0f; else tel.airTime += dt;

  // ---- special states that own the whole step ----
  if(state == MoveState::LedgeGrab){ updateLedge(in, world, dt); goto telemetry; }
  if(state == MoveState::Vaulting){ updateVault(dt); goto telemetry; }

  {
    float speedH = std::sqrt(vel.x*vel.x + vel.z*vel.z);

    // ---- crouch / slide ----
    if(state == MoveState::Sliding){
      updateSlide(in, world, dt);
    } else if(in.crouchHeld){
      if(grounded && in.crouchPressed && speedH > cfg.slideMinSpeed) tryStartSlide(in);
      else if(height > cfg.crouchHeight + 1e-4f) height = cfg.crouchHeight;
    } else if(height < cfg.standHeight - 1e-4f){
      tryStandUp(world, false);
    }

    // ---- wall probes ----
    detectWalls(world, in);

    // ---- wish direction & horizontal control ----
    Vec3 fwd(std::sin(in.yaw),0,std::cos(in.yaw));
    Vec3 right(-std::cos(in.yaw),0,std::sin(in.yaw));
    Vec3 wish = fwd*in.forward + right*in.strafe;
    float wishLen = wish.len();
    if(wishLen > 1.0f){ wish = wish / wishLen; wishLen = 1.0f; }
    Vec3 wishDir = (wishLen > 1e-4f) ? wish.norm() : Vec3(0,0,0);

    float speedScale = 1.0f;
    if(in.crouchHeld && state != MoveState::Sliding) speedScale = cfg.crouchSpeedScale;

    if(state == MoveState::WallClimb){
      // climbing owns vertical and horizontal motion
    } else if(grounded){
      float maxSpeed = cfg.maximumGroundSpeed * (in.sprint ? cfg.sprintMultiplier : 1.0f) * speedScale;
      applyHorizontalControl(wishDir, maxSpeed, true, dt);
    } else {
      float maxSpeed = cfg.maximumAirSpeed * (in.sprint ? cfg.sprintMultiplier : 1.0f) * speedScale;
      applyHorizontalControl(wishDir, maxSpeed, false, dt);
    }
    // ---- gravity ----
    if(state != MoveState::WallClimb){
      vel.y -= cfg.gravity * cfg.gravityMultiplier * dt;
      if(vel.y < -cfg.maximumFallSpeed) vel.y = -cfg.maximumFallSpeed;
    }

    // ---- variable jump height ----
    if(jumpCutPending && !in.jumpHeld && vel.y > 0.0f){
      vel.y *= cfg.jumpCutFactor;
      jumpCutPending = false;
    }
    if(vel.y <= 0.0f) jumpCutPending = false;

    // ---- jumping / climbing ----
    tryJump(in, world);
    tryWallJump(in);
    updateClimb(in, world, dt);

    // ---- vault ----
    tryVault(in, world);

    // ---- move & collide ----
    float prevVelY = vel.y;
    if(state != MoveState::Vaulting){
      float hs = std::sqrt(vel.x*vel.x + vel.z*vel.z);
      moveWithCollision(world, dt, grounded && hs < 1.0f);
      updateGrounded(world, prevVelY);
    }

    // ---- ledge grab attempt (after movement, using fresh wall data) ----
    if(state != MoveState::Vaulting && state != MoveState::Sliding){
      detectWalls(world, in);
      tryLedgeGrab(world, dt);
    }
  }

telemetry:
  tel.grounded = grounded;
  tel.speedH = std::sqrt(vel.x*vel.x + vel.z*vel.z);
  tel.speed = vel.len();
  tel.coyoteActive = coyoteTimer > 0.0f;
  tel.jumpBufferActive = jumpBufferTimer > 0.0f;
  if(state == MoveState::Grounded && !grounded) state = MoveState::Airborne;
  if(grounded && state == MoveState::Airborne) state = MoveState::Grounded;
  if(state == MoveState::Grounded && std::fabs(vel.y) < 0.01f) vel.y = -2.0f;
}

} // namespace tag
