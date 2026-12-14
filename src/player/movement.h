#pragma once
#include "../core/math.h"
#include "../physics/world.h"
#include <string>

namespace tag {

enum class MoveState : int { Grounded=0, Airborne, WallClimb, LedgeGrab, Sliding, Vaulting };
const char* moveStateName(MoveState s);

// Every tunable lives here. Loaded from a plain-text cfg file at startup so the
// movement can be re-tuned without editing or rebuilding code (F5 reloads it).
struct MovementSettings {
  // --- required by the design document ---
  float groundAcceleration   = 34.0f;   // m/s^2
  float airAcceleration      = 16.0f;   // m/s^2
  float maximumGroundSpeed   = 6.6f;    // m/s
  float maximumAirSpeed      = 7.4f;    // m/s
  float groundFriction       = 26.0f;   // m/s^2 deceleration with no input
  float airFriction          = 2.2f;    // m/s^2
  float gravityMultiplier    = 1.0f;
  float jumpImpulse          = 6.9f;    // m/s
  float maximumFallSpeed     = 55.0f;   // m/s
  float groundCheckDistance  = 0.22f;   // m
  float collisionRadius      = 0.34f;   // m
  float wallDetectionDistance= 0.60f;   // m
  float climbSpeed           = 3.1f;    // m/s
  float wallJumpImpulse      = 6.2f;    // m/s away from the wall
  float slideFriction        = 7.0f;    // m/s^2
  float momentumRetention    = 0.94f;   // 0..1
  // control rates (1/s time constants): higher is snappier
  float groundRiseRate       = 30.0f;
  float groundSteerRate      = 34.0f;
  float groundStopRate       = 26.0f;
  float groundOverspeedRate  = 2.5f;
  float airRiseRate          = 7.0f;
  float airSteerRate         = 9.0f;
  float airStopRate          = 0.8f;
  float airOverspeedRate     = 0.8f;
  float wallCoyoteTime       = 0.12f;   // grace after leaving a wall, for the wall jump

  // --- supporting values ---
  float gravity              = 20.5f;   // m/s^2 base
  float standHeight          = 1.80f;
  float crouchHeight         = 1.10f;
  float slideHeight          = 0.85f;
  float sprintMultiplier     = 1.42f;
  float crouchSpeedScale     = 0.5f;
  float jumpCutFactor        = 0.45f;
  float coyoteTime           = 0.13f;
  float jumpBufferTime       = 0.15f;
  float jumpCooldown         = 0.10f;
  float wallJumpCooldown     = 0.20f;
  float wallJumpSameWallTime = 0.40f;
  float wallJumpUpImpulse    = 6.0f;
  float slideMinSpeed        = 5.0f;
  float slideBoost           = 1.07f;
  float slideExitSpeed       = 2.2f;
  float maxSlopeAngleDeg     = 50.0f;
  float stepHeight           = 0.42f;
  float ledgeGrabMinRel      = 0.30f;   // lip must be at least this * height above the feet
  float ledgeGrabMaxRel      = 1.25f;   // ...and at most this * height
  float ledgeGrabMaxRise     = 4.00f;   // do not grab while shooting up past a lip
  float vaultMinHeight       = 0.35f;
  float vaultMaxHeight       = 1.15f;
  float vaultDuration        = 0.32f;
  float vaultArcHeight       = 0.30f;
  float vaultMinSpeed        = 3.0f;
  bool  handPropulsion       = false;
  bool  invertMouseX         = false;  // flip horizontal look
  bool  invertMouseY         = false;  // flip vertical look

  // --- camera ---
  bool  thirdPerson          = true;   // start in third person so you can always see your character
  float boomDistance         = 3.60f;  // how far behind the player the boom reaches
  float boomHeight           = 1.55f;  // pivot height above the feet
  float boomShoulder         = 0.45f;  // sideways offset of the boom
  float boomPadding          = 0.30f;  // gap kept between the camera and a wall
  float shoulderTrigger      = 1.70f;  // boom shorter than this slides the camera to the shoulder
  float shoulderKick         = 0.90f;  // how far sideways the camera slides at the shortest boom
  float shoulderLift         = 0.22f;  // and how far up
  float bodyHideRadius       = 0.40f;
  float mouseSensitivity     = 0.0022f;  // radians per mouse count  // your own body is only skipped when the camera is this close to its chest

  // 0 = responsive (default), 1 = the original looser momentum tuning
  float tuningPreset         = 0.0f;

  void applyPreset(int preset);
  bool loadFromFile(const char* path);
  bool saveToFile(const char* path) const;
  void validate();      // clamp every tunable into a range the game can actually run with
};

struct InputState {
  float forward = 0.0f;   // -1..1
  float strafe  = 0.0f;   // -1..1
  float yaw     = 0.0f;   // radians, camera yaw used to build the wish direction
  bool jumpHeld=false, jumpPressed=false;
  bool sprint=false;
  bool crouchHeld=false, crouchPressed=false;
  bool climbHeld=false;
  bool interactHeld=false, interactPressed=false;
};

struct WallInfo {
  bool contact=false;
  Vec3 normal{0,0,0};
  Vec3 point{0,0,0};
  float dist=0;
  int collider=-1;
  uint32_t surface=SURF_NONE;
  float topY=0;   // world height of the top of the collider we are touching
};

struct MoveTelemetry {
  float speed=0, speedH=0;
  bool grounded=false;
  bool coyoteActive=false, jumpBufferActive=false;
  float lastLandingSpeed=0;
  int jumps=0, wallJumps=0, ledgeGrabs=0, vaults=0, slides=0, landings=0, ceilingHits=0;
  float airTime=0;
};

class MovementController {
public:
  MovementSettings cfg;
  Vec3 pos{0,0,0};
  Vec3 vel{0,0,0};
  float height = 1.8f;
  bool grounded=false;
  Vec3 groundNormal{0,1,0};
  MoveState state = MoveState::Airborne;
  WallInfo wall;
  MoveTelemetry tel;

  void spawn(Vec3 p);
  // Below this the player is considered out of the world and is put back at the last spawn point.
  float killPlaneY = -25.0f;
  Vec3 lastSpawn{0,0,0};
  void step(const InputState& in, const CollisionWorld& world, float dt);

  // helpers used by camera / hands / tests
  Vec3 eyePos() const { return Vec3(pos.x, pos.y + height*0.86f, pos.z); }
  Vec3 forwardDir(float yaw) const { return Vec3(std::sin(yaw), 0.0f, std::cos(yaw)); }
  // Right-handed world with +Y up: forward is (sin y, 0, cos y), so the camera's
  // right is forward x up = (-cos y, 0, sin y).
  Vec3 rightDir(float yaw) const { return Vec3(-std::cos(yaw), 0.0f, std::sin(yaw)); }
  bool sliding() const { return state==MoveState::Sliding; }
  bool grabbed() const { return state==MoveState::LedgeGrab; }

  // Exposed so tests can drive individual pieces.
  void applyFriction(float decel, float dt);
  void accelerateToward(Vec3 wishDir, float wishSpeed, float accel, float dt);
  // The movement feel lives here: direction and speed are blended toward the wish
  // velocity with short time constants, so control is immediate but momentum that
  // arrives from jumps and wall contacts is not thrown away.
  void applyHorizontalControl(Vec3 wishDir, float wishSpeed, bool onGround, float dt);

private:
  float coyoteTimer=0, jumpBufferTimer=0, jumpCooldownTimer=0, wallJumpCooldownTimer=0;
  float wallContactTimer=0;              // grace window after leaving a wall
  Vec3  lastWallNormalStored{0,0,0};
  float wallJumpTimer=99, ledgeCooldownTimer=0, vaultCooldownTimer=0, slideTimer=0;
  bool jumpCutPending=false;
  Vec3 lastWallJumpNormal{0,0,0};
  Vec3 vaultStart, vaultEnd;
  float vaultT=0, vaultDur=0, vaultArc=0.3f;
  Vec3 ledgeNormal{0,0,0};
  float ledgeTopY=0;
  float standHeightTarget=1.8f;

  void detectWalls(const CollisionWorld& world, const InputState& in);
  void moveWithCollision(const CollisionWorld& world, float dt, bool slopeLock);
  void updateGrounded(const CollisionWorld& world, float prevVelY);
  void tryStartSlide(const InputState& in);
  void updateSlide(const InputState& in, const CollisionWorld& world, float dt);
  void tryLedgeGrab(const CollisionWorld& world, float dt);
  void updateLedge(const InputState& in, const CollisionWorld& world, float dt);
  void tryVault(const InputState& in, const CollisionWorld& world);
  void updateVault(float dt);
  void tryStandUp(const CollisionWorld& world, bool force);
  void tryJump(const InputState& in, const CollisionWorld& world);
  void tryWallJump(const InputState& in);
  void updateClimb(const InputState& in, const CollisionWorld& world, float dt);
  float colliderTopY(const CollisionWorld& world, int idx, Vec3 atPoint) const;
};

} // namespace tag
