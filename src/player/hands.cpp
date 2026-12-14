#include "hands.h"
#include <cmath>

namespace tag {

void HandController::update(float dt, const MovementController& player, const CameraController& cam,
                            const CollisionWorld& world, const InputState& in, float bobPhase){
  (void)player; (void)in;
  Vec3 eye = cam.viewOrigin;
  Vec3 f = cam.forward();
  Vec3 r = cam.right();
  Vec3 up(0.0f, 1.0f, 0.0f);

  float sway = std::sin(bobPhase) * 0.012f;
  float bob  = std::cos(bobPhase * 2.0f) * 0.010f;

  for(int i=0;i<2;i++){
    float side = (i==0) ? 1.0f : -1.0f;
    Vec3 target = eye + f*reach + r*(side*0.24f) + up*(-0.36f + bob) + r*(sway*side);
    Vec3 dir = target - eye;
    float dist = dir.len();
    HandState& h = hands[i];
    h.target = target;
    h.contact = false;
    h.collider = -1;
    h.surface = SURF_NONE;
    h.probeDist = dist;
    if(dist < 1e-4f){ h.pos = target; continue; }
    RayHit hit;
    if(world.raycast(eye, dir/dist, dist + 0.10f, hit)){
      h.contact = true;
      h.normal = hit.normal;
      h.contactPoint = hit.point;
      h.collider = hit.collider;
      h.surface = hit.surface;
      // park the hand just off the surface so it never intersects it
      h.pos = hit.point + hit.normal * 0.045f;
    } else {
      h.pos = target;
    }
  }
}

void HandController::applyPropulsion(MovementController& player, const InputState& in, float dt) const {
  if(!propulsionEnabled) return;
  if(!bothContact()) return;
  if(!in.interactHeld) return;
  Vec3 n = (hands[0].normal + hands[1].normal).norm();
  if(n.y > -0.2f) return;                       // only push off surfaces you can press against
  player.vel += n * (-9.0f) * dt;
}

} // namespace tag
