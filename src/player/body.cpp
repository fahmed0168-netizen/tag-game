#include "body.h"
#include "../game/render_helpers.h"
#include <cmath>

namespace tag {

void buildPlayerBody(const MovementController& p, const HandController* hands, float yaw,
                     float walkPhase, Vec3 shirtIn, std::vector<SceneVertex>& out){
  float cy = std::cos(yaw), sy = std::sin(yaw);
  auto rot=[&](Vec3 l){ return Vec3(l.x*cy + l.z*sy, l.y, -l.x*sy + l.z*cy); };
  auto world=[&](Vec3 l){ Vec3 r = rot(l); return Vec3(p.pos.x + r.x, p.pos.y + r.y, p.pos.z + r.z); };

  float scale = clampf(p.height / p.cfg.standHeight, 0.35f, 1.05f);
  float swing = (p.state == MoveState::Sliding) ? 0.0f : std::sin(walkPhase);
  float swing2 = (p.state == MoveState::Sliding) ? 0.0f : std::cos(walkPhase);

  Vec3 shirt = shirtIn, pants(0.22f, 0.24f, 0.30f), skin(0.86f, 0.72f, 0.56f);
  Vec3 shoes(0.16f, 0.16f, 0.18f);

  float hipY   = 0.92f * scale;
  float chestY = 1.34f * scale;
  float headY  = 1.68f * scale;

  // torso
  pushOrientedBox(out, world(Vec3(0, hipY, 0)), world(Vec3(0, chestY, 0)), 0.20f, shirt);
  // hips
  pushOrientedBox(out, world(Vec3(0, hipY - 0.06f, 0)), world(Vec3(0, hipY + 0.02f, 0)), 0.21f, pants);
  // head
  {
    Vec3 c = world(Vec3(0, headY, 0));
    AABB hb{Vec3(c.x-0.145f, c.y-0.145f, c.z-0.145f), Vec3(c.x+0.145f, c.y+0.145f, c.z+0.145f)};
    pushBox(out, hb, skin);
    // a small nose so the facing direction is readable from behind too
    Vec3 nose = world(Vec3(0, headY - 0.02f, 0.17f));
    AABB nb{Vec3(nose.x-0.04f, nose.y-0.04f, nose.z-0.04f), Vec3(nose.x+0.04f, nose.y+0.04f, nose.z+0.04f)};
    pushBox(out, nb, Vec3(0.80f, 0.62f, 0.48f));
  }

  // legs
  for(int i=0;i<2;i++){
    float side = (i==0) ? 1.0f : -1.0f;
    float ph = swing * ((i==0) ? 1.0f : -1.0f);
    float footZ = ph * 0.34f * scale;
    float footY = 0.06f * scale + std::max(0.0f, ph) * 0.16f * scale;
    if(!p.grounded){
      footZ = -0.12f * scale * ((i==0)?1.0f:-1.0f);
      footY = 0.34f * scale;
    }
    Vec3 hipLocal(side*0.145f, hipY - 0.05f, 0.0f);
    Vec3 footLocal(side*0.145f, footY, footZ);
    pushOrientedBox(out, world(hipLocal), world(footLocal), 0.085f, pants);
    // shoe
    Vec3 sh = world(footLocal);
    AABB sb{Vec3(sh.x-0.09f, sh.y-0.05f, sh.z-0.13f), Vec3(sh.x+0.09f, sh.y+0.06f, sh.z+0.13f)};
    pushBox(out, sb, shoes);
  }

  // arms follow the real hand positions, so the hand system stays visible in third person
  for(int i=0;i<2;i++){
    float side = (i==0) ? 1.0f : -1.0f;
    Vec3 shoulder = world(Vec3(side*0.235f, chestY - 0.04f, 0.0f));
    Vec3 hand;
    if(hands){
      hand = hands->hands[i].pos;
    } else {
      // no hand system on this body (bots): swing the arms with the walk cycle
      float ph = swing * ((i==0) ? 1.0f : -1.0f);
      hand = world(Vec3(side*0.30f, chestY - 0.40f, ph*0.22f));
    }
    Vec3 dir = hand - shoulder;
    float len = dir.len();
    if(len < 0.06f){ hand = shoulder + rot(Vec3(side*0.05f, -0.35f, 0.12f)); }
    pushOrientedBox(out, shoulder, hand, 0.065f, skin);
    AABB hb{Vec3(hand.x-0.075f, hand.y-0.075f, hand.z-0.075f), Vec3(hand.x+0.075f, hand.y+0.075f, hand.z+0.075f)};
    pushBox(out, hb, Vec3(0.90f, 0.76f, 0.60f));
  }

  (void)swing2;
}

void buildBoxBody(std::vector<SceneVertex>& out, Vec3 shirt){
  out.clear();
  Vec3 pants(0.22f, 0.24f, 0.30f), skin(0.86f, 0.72f, 0.56f);
  // deliberately a little smaller than the detailed body, so it sits inside it when that
  // path works and simply becomes the body when it does not
  pushOrientedBox(out, Vec3(0, 0.94f, 0), Vec3(0, 1.32f, 0), 0.155f, shirt);   // torso
  pushOrientedBox(out, Vec3(0, 1.56f, 0), Vec3(0, 1.78f, 0), 0.120f, skin);   // head
  pushOrientedBox(out, Vec3(-0.10f, 0.06f, 0), Vec3(-0.10f, 0.90f, 0), 0.070f, pants);
  pushOrientedBox(out, Vec3( 0.10f, 0.06f, 0), Vec3( 0.10f, 0.90f, 0), 0.070f, pants);
  pushOrientedBox(out, Vec3(-0.22f, 0.96f, 0), Vec3(-0.22f, 1.32f, 0), 0.058f, shirt);
  pushOrientedBox(out, Vec3( 0.22f, 0.96f, 0), Vec3( 0.22f, 1.32f, 0), 0.058f, shirt);
}

} // namespace tag
