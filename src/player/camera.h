#pragma once
#include "../core/math.h"
#include "../physics/world.h"
#include "movement.h"

namespace tag {

enum class CameraMode { FirstPerson = 0, ThirdPerson = 1 };

class CameraController {
public:
  float yaw = 0.0f;          // radians
  float pitch = 0.0f;        // radians, clamped
  float sensitivity = 0.0022f;
  bool invertMouseX = false;
  bool invertMouseY = false;
  float baseFov = 82.0f;
  float fov = 82.0f;
  float smoothing = 22.0f;
  bool headBobEnabled = true;
  bool landingFeedbackEnabled = true;
  bool fovEffectsEnabled = true;
  Vec3 eye{0,1.5f,0};
  Vec3 viewOrigin{0,1.5f,0};   // anchor for the hands: the eye in first person, the head in third person
  CameraMode mode = CameraMode::FirstPerson;
  float boomDistance = 3.6f, boomHeight = 1.55f, boomShoulder = 0.45f, boomPadding = 0.30f;
  float boomActual = 3.6f;     // current boom length after the wall pull-in
  // When a wall pulls the boom in, the camera slides to the player's shoulder instead of
  // ending up inside their back. That keeps your own body on screen in tight spaces.
  float shoulderTrigger = 1.70f, shoulderKick = 0.90f, shoulderLift = 0.22f, bodyHideRadius = 0.40f;
  float shoulderAmount = 0.0f;  // 0 = straight behind, 1 = fully at the shoulder

  void reset(Vec3 startEye, float startYaw);
  void addMouse(float dx, float dy);
  void update(float dt, const MovementController& player, const CollisionWorld& world);
  Mat4 view() const;
  Mat4 proj(float aspect) const;
  Vec3 forward() const;
  Vec3 right() const;

private:
  float bobPhase = 0.0f;
  float dip = 0.0f, dipVel = 0.0f;
  float jumpKick = 0.0f;
  int lastLandings = 0, lastJumps = 0;
};

} // namespace tag
