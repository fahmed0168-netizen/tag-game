#pragma once
#include "../render/renderer.h"
#include "../core/math.h"
#include <vector>

namespace tag {

inline void pushOrientedBox(std::vector<SceneVertex>& out, Vec3 a, Vec3 b, float half, Vec3 col){
  Vec3 dir = (b-a);
  float len = dir.len();
  if(len < 1e-4f) return;
  dir = dir / len;
  Vec3 up(0,1,0);
  if(std::fabs(dir.dot(up)) > 0.98f) up = Vec3(1,0,0);
  Vec3 side = dir.cross(up).norm();
  Vec3 up2 = side.cross(dir).norm();
  Vec3 c[8];
  int i=0;
  for(int e=0;e<2;e++){
    Vec3 base = (e==0)? a : b;
    for(int s=0;s<4;s++){
      Vec3 off = side*((s&1)?half:-half) + up2*((s&2)?half:-half);
      c[i++] = base + off;
    }
  }
  pushQuad(out, c[0],c[1],c[3],c[2], col);            // end A
  pushQuad(out, c[4],c[6],c[7],c[5], col);            // end B
  pushQuad(out, c[0],c[2],c[6],c[4], col);
  pushQuad(out, c[1],c[5],c[7],c[3], col);
  pushQuad(out, c[0],c[4],c[5],c[1], col);
  pushQuad(out, c[2],c[3],c[7],c[6], col);
}

} // namespace tag
