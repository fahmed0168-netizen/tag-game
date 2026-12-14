#include "camera.h"
#include <cmath>

namespace tag {

void CameraController::reset(Vec3 startEye, float startYaw){
  eye = startEye; yaw = startYaw; pitch = 0; dip=0; dipVel=0; jumpKick=0; bobPhase=0;
  boomActual = boomDistance;
  viewOrigin = startEye;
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
  float bobY = 0.0f, bobX = 0.0f;
  if(headBobEnabled && player.grounded && speedH > 0.6f){
    bobPhase += dt * (4.2f + speedH * 0.75f);
    float amp = clampf(speedH / player.cfg.maximumGroundSpeed, 0.0f, 1.6f);
    bobY = std::sin(bobPhase * 2.0f) * 0.028f * amp;
    bobX = std::cos(bobPhase) * 0.020f * amp;
  } else {
    bobPhase = damp(bobPhase, 0.0f, 6.0f, dt);
  }

  Vec3 r = right();
  Vec3 f = forward();

  if(mode == CameraMode::FirstPerson){
    Vec3 targetEye(player.pos.x, player.eyePos().y, player.pos.z);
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
    viewOrigin = eye;
    boomActual = boomDistance;
  } else {
    // ---- third person: orbit boom behind the player ----
    // The eye position is recomputed from the player position every frame, so the
    // camera never adds lag to the movement. Only the boom length is smoothed, and
    // only when it extends: a wall pulls the camera in immediately.
    Vec3 pivot(player.pos.x, player.pos.y + boomHeight, player.pos.z);
    Vec3 ideal = pivot - f * boomDistance + r * boomShoulder;
    Vec3 dir = ideal - pivot;
    float len = dir.len();
    if(len < 1e-3f){ dir = Vec3(0,0,-1); len = 0.5f; }
    dir = dir / len;

    float allowed = len;
    RayHit hit;
    if(world.raycast(pivot, dir, len + 0.05f, hit)){
      allowed = clampf(hit.t - boomPadding, 0.35f, len);
    }
    if(allowed < boomActual) boomActual = allowed;                 // pull in at once
    else boomActual = damp(boomActual, allowed, 9.0f, dt);         // extend smoothly
    eye = pivot + dir * boomActual;

    // ---- shoulder framing when the boom is short ----
    // A wall pulls the camera into the player's back. Rather than hiding the body, slide the
    // camera sideways and up to the shoulder, so the character stays in frame at the edge.
    float want = (boomActual < shoulderTrigger) ? clampf(1.0f - boomActual / (shoulderTrigger > 0.05f ? shoulderTrigger : 0.05f), 0.0f, 1.0f) : 0.0f;
    shoulderAmount = damp(shoulderAmount, want, 12.0f, dt);
    if(shoulderAmount > 0.001f){
      // Over-the-shoulder fallback. Sliding sideways alone leaves the character beside the lens,
      // so the camera also rises above the shoulder and tilts down (see view()), which puts your
      // own character in the lower part of the frame instead of hiding it.
      Vec3 anchor = pivot + Vec3(0.0f, shoulderLift + 0.42f, 0.0f) + r * (shoulderKick * 0.45f) - f * 0.30f;
      Vec3 sd = anchor - pivot;
      float slen = sd.len();
      if(slen > 1e-3f){
        Vec3 sdir = sd / slen;
        RayHit sh;
        if(world.raycast(pivot, sdir, slen + 0.05f, sh)){
          float allowedS = clampf(sh.t - boomPadding, 0.45f, slen);
          anchor = pivot + sdir * allowedS;
        }
      }
      eye = eye * (1.0f - shoulderAmount) + anchor * shoulderAmount;
    }
    viewOrigin = player.eyePos();
  }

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
  // when the camera has risen to the shoulder, tilt the view down so your own character stays
  // in frame below the centre instead of sitting under the lens
  if(mode == CameraMode::ThirdPerson && shoulderAmount > 0.001f){
    f.y -= 0.50f * shoulderAmount;
    f = f.norm();
  }
  return Mat4::lookAt(eye, eye + f, Vec3(0,1,0));
}

Mat4 CameraController::proj(float aspect) const {
  return Mat4::perspective(rad(fov), aspect < 0.1f ? 1.0f : aspect, 0.045f, 260.0f);
}

} // namespace tag
