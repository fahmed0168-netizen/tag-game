#include "testworld.h"

namespace tag {

using namespace course;

void buildTestWorld(TestWorld& tw){
  tw.world.clear();
  tw.verts.clear();
  tw.spawn = Vec3(0.0f, 0.05f, -6.0f);
  tw.spawnYaw = 0.0f;

  auto box=[&](float x0,float y0,float z0,float x1,float y1,float z1, Vec3 col, uint32_t surf=0, int tag=0){
    AABB b{Vec3(x0,y0,z0), Vec3(x1,y1,z1)};
    tw.world.addBox(b, surf, tag);
    pushBox(tw.verts, b, col);
    return b;
  };

  // ---- ground (one collider, tiled visuals so motion is readable) ----
  {
    AABB g{Vec3(-40,-1,-40), Vec3(40,0,40)};
    tw.world.addBox(g, SURF_NONE, 0);
    const float T = 4.0f;
    for(int ix=0; ix<20; ++ix){
      for(int iz=0; iz<20; ++iz){
        float x0 = -40.0f + (float)ix*T, z0 = -40.0f + (float)iz*T;
        float shade = ((ix+iz)&1) ? 1.0f : 0.86f;
        Vec3 col(0.34f*shade, 0.38f*shade, 0.33f*shade);
        pushQuad(tw.verts, Vec3(x0,0,z0), Vec3(x0,0,z0+T), Vec3(x0+T,0,z0+T), Vec3(x0+T,0,z0), col);
      }
    }
  }

  // ---- ramp up to the plateau ----
  {
    AABB fp{Vec3(-rampHalfW, -0.2f, rampZ0), Vec3(rampHalfW, rampH+0.3f, rampZ1)};
    Vec3 n = Vec3(0.0f, 1.0f, -(rampH/(rampZ1-rampZ0))).norm();
    tw.world.addSlope(fp, Vec3(0,0,rampZ0), n, SURF_NONE, 1);
    Vec3 col(0.50f,0.46f,0.32f);
    float x0 = -rampHalfW, x1 = rampHalfW;
    // inclined top
    pushQuad(tw.verts, Vec3(x0,0,rampZ0), Vec3(x0,rampH,rampZ1), Vec3(x1,rampH,rampZ1), Vec3(x1,0,rampZ0), col);
    // back face
    pushQuad(tw.verts, Vec3(x0,0,rampZ1), Vec3(x1,0,rampZ1), Vec3(x1,rampH,rampZ1), Vec3(x0,rampH,rampZ1), col*0.8f);
    // sides
    pushTri(tw.verts, Vec3(x0,0,rampZ0), Vec3(x0,0,rampZ1), Vec3(x0,rampH,rampZ1), col*0.7f);
    pushTri(tw.verts, Vec3(x1,0,rampZ1), Vec3(x1,0,rampZ0), Vec3(x1,rampH,rampZ1), col*0.7f);
  }
  box(-rampHalfW,0,rampZ1, rampHalfW,rampH,16.0f, Vec3(0.40f,0.38f,0.30f));   // plateau

  // ---- stairs ----
  for(int i=0;i<stairCount;i++){
    float z0 = stairZ0 + stairRun*i;
    float z1 = z0 + stairRun;
    float top = stairRise*(i+1);
    box(stairX0,0,z0, stairX1,top,z1, Vec3(0.36f,0.36f,0.40f));
  }

  // ---- wall-jump corridor ----
  box(-wjInner-0.35f,0,wjZ0, -wjInner,wjH,wjZ1, Vec3(0.34f,0.40f,0.52f), SURF_CLIMBABLE);
  box( wjInner,0,wjZ0,  wjInner+0.35f,wjH,wjZ1, Vec3(0.34f,0.40f,0.52f), SURF_CLIMBABLE);

  // ---- climbable wall with a ceiling over its right half ----
  box(-3.0f,0,cwZ0, 3.0f,cwH,cwZ1, Vec3(0.30f,0.46f,0.40f), SURF_CLIMBABLE);
  box(0.4f,cwCeilY,cwZ0-1.0f, 3.0f,cwCeilY+0.4f,cwZ1, Vec3(0.22f,0.34f,0.30f));

  // ---- grabbable ledge platform ----
  box(ledgeX0,0,ledgeZ0, ledgeX1,ledgeTop,ledgeZ1, Vec3(0.52f,0.40f,0.36f));
  // ---- ledge with a block above the lip (must refuse the grab) ----
  box(blX0,0,ledgeZ0, blX1,ledgeTop,ledgeZ1, Vec3(0.52f,0.36f,0.40f));
  box(blX0,ledgeTop,ledgeZ0, blX0+0.6f,ledgeTop+1.4f,ledgeZ1, Vec3(0.42f,0.26f,0.34f));

  // ---- vault obstacles ----
  box(-9.0f,0,vaultZ0, -5.0f,vaultLowTop,vaultZ1, Vec3(0.56f,0.50f,0.28f));
  box(-9.0f,0,vaultTallZ0, -5.0f,vaultTallTop,vaultTallZ1, Vec3(0.50f,0.28f,0.28f));

  // ---- slide tunnel ----
  box(tunnelX0,tunnelCeil,tunnelZ0, tunnelX1,tunnelCeil+0.55f,tunnelZ1, Vec3(0.30f,0.30f,0.44f));
  box(tunnelX0-0.25f,0,tunnelZ0, tunnelX0,tunnelCeil+0.55f,tunnelZ1, Vec3(0.26f,0.26f,0.38f));

  // ---- platform hops ----
  box(14,0,4, 17,1.2f,7, Vec3(0.40f,0.34f,0.46f));
  box(18,0,8, 21,2.4f,11, Vec3(0.44f,0.38f,0.50f));
  box(15,0,12, 18,3.4f,15, Vec3(0.48f,0.42f,0.54f));

  // ---- drop tower (tall ledge for coyote-time / fall tests) ----
  box(towerX0,0,towerZ0, towerX1,towerTop,towerZ1, Vec3(0.46f,0.46f,0.52f));

  // ---- reference pillars (visual landmarks only, they are solid) ----
  box(-22,0,-2, -21,3,-1, Vec3(0.62f,0.62f,0.66f));
  box(22,0,-2, 23,3,-1, Vec3(0.62f,0.62f,0.66f));
}

} // namespace tag
