#pragma once
#include "../core/math.h"
#include "../physics/world.h"
#include "movement.h"
#include "camera.h"

namespace tag {

struct HandState {
  Vec3 pos{0,0,0};          // world position of the hand
  Vec3 target{0,0,0};       // where the hand would be with no obstruction
  Vec3 normal{0,1,0};       // surface normal at the contact
  Vec3 contactPoint{0,0,0};
  bool contact=false;
  int collider=-1;
  uint32_t surface=SURF_NONE;
  float probeDist=0.0f;
};

// Physics-inspired hand interaction: each hand carries a probe that is swept
// against the world every step. Hands cannot pass through walls or floors; the
// contact position and normal are recorded so the hands can push, grab or be
// used for optional hand-based propulsion.
class HandController {
public:
  HandState hands[2];      // 0 = right, 1 = left
  bool propulsionEnabled = false;
  float reach = 0.52f;

  void update(float dt, const MovementController& player, const CameraController& cam,
              const CollisionWorld& world, const InputState& in, float bobPhase);
  // Optional, separately configurable movement mode (off unless enabled).
  void applyPropulsion(MovementController& player, const InputState& in, float dt) const;
  bool bothContact() const { return hands[0].contact && hands[1].contact; }
};

} // namespace tag
