#include "camera.h"
#include <cmath>

namespace tag {

void CameraController::reset(Vec3 startEye, float startYaw){
  eye = startEye; yaw = startYaw; pitch = 0; dip=0; dipVel=0; jumpKick=0; bobPhase=0;
}

void CameraController::addMouse(float dx, float dy){
  if(invertMouseX) dx = -dx;
  if(invertMouseY) dy = -dy;
  // yaw grows toward +X, and at yaw 0 the camera's right is -X, so turning right
  // means yaw decreases. Pitch: screen dy is positive downward, so -dy looks up.
  yaw   -= dx * sensitivity;
  pitch -= dy * sensitivity;
  float lim = rad(89.0f);
  if(pitch >  lim) pitch =  lim;
  if(pitch < -lim) pitch = -lim;
  // keep yaw bounded so it never loses precision over a long session
  if(yaw >  PI*2.0f) yaw -= PI*2.0f;
  if(yaw < -PI*2.0f) yaw += PI*2.0f;
}

Vec3 CameraController::forward() const {
  float cp = std::cos(pitch), sp = std::sin(pitch);
  return Vec3(std::sin(yaw)*cp, sp, std::cos(yaw)*cp);
}

Vec3 CameraController::right() const {
  return Vec3(-std::cos(yaw), 0.0f, std::sin(yaw));
}

void CameraController::update(float dt, const MovementController& player, const CollisionWorld& world){
  if(dt <= 0) return;

  // ---- landing feedback ----
  if(player.tel.landings != lastLandings){
    lastLandings = player.tel.landings;
    if(landingFeedbackEnabled){
      float impact = clampf(player.tel.lastLandingSpeed * 0.010f, 0.0f, 0.16f);
      dipVel -= impact * 8.0f;
    }
  }
  // ---- jump feedback ----
  if(player.tel.jumps != lastJumps){
    lastJumps = player.tel.jumps;
    if(fovEffectsEnabled) jumpKick = 2.5f;
  }
  // spring for the landing dip
  dipVel += (-dip * 240.0f - dipVel * 22.0f) * dt;
  dip += dipVel * dt;
  dip = clampf(dip, -0.22f, 0.08f);
  jumpKick = damp(jumpKick, 0.0f, 9.0f, dt);

  // ---- head bob ----
  float speedH = player.tel.speedH;
  float target = player.eyePos().y;
  float bobY = 0.0f, bobX = 0.0f;
  if(headBobEnabled && player.grounded && speedH > 0.6f){
    bobPhase += dt * (4.2f + speedH * 0.75f);
    float amp = clampf(speedH / player.cfg.maximumGroundSpeed, 0.0f, 1.6f);
    bobY = std::sin(bobPhase * 2.0f) * 0.028f * amp;
    bobX = std::cos(bobPhase) * 0.020f * amp;
  } else {
    bobPhase = damp(bobPhase, 0.0f, 6.0f, dt);
  }

  Vec3 targetEye(player.pos.x, target, player.pos.z);
  Vec3 r = right();
  targetEye += r * bobX;
  targetEye.y += bobY + dip;

  // ---- keep the eye out of geometry ----
  Vec3 from(player.pos.x, player.pos.y + player.height*0.45f, player.pos.z);
  Vec3 to = targetEye;
  Vec3 d = to - from;
  float len = d.len();
  if(len > 1e-4f){
    RayHit hit;
    if(world.raycast(from, d / len, len + 0.05f, hit)){
      to = hit.point + hit.normal * 0.08f;
    }
  }
  eye = Vec3(damp(eye.x, to.x, smoothing, dt), damp(eye.y, to.y, smoothing, dt), damp(eye.z, to.z, smoothing, dt));

  // ---- field of view ----
  float fovTarget = baseFov;
  if(fovEffectsEnabled){
    float sp = clampf(speedH / (player.cfg.maximumGroundSpeed * player.cfg.sprintMultiplier), 0.0f, 1.0f);
    fovTarget += sp * 6.0f;
    fovTarget += jumpKick;
  }
  fov = damp(fov, fovTarget, 7.0f, dt);
}

Mat4 CameraController::view() const {
  Vec3 f = forward();
  return Mat4::lookAt(eye, eye + f, Vec3(0,1,0));
}

Mat4 CameraController::proj(float aspect) const {
  return Mat4::perspective(rad(fov), aspect < 0.1f ? 1.0f : aspect, 0.045f, 260.0f);
}

} // namespace tag
