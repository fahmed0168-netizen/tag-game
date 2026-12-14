#include "maps.h"
#include "render_helpers.h"
#include <cmath>
#include <cstdio>

namespace tag {

// The four maps from the design document. Geometry and the routes that are meant to be walkable
// are produced by the same code: a route's waypoints are laid down as the ramps, stairs, ledges
// and gaps that make it possible are built, so the route table cannot drift away from the map.
// src/game/reachtest.cpp then drives the real movement controller along every route.
namespace {

struct MapBuild {
  TestWorld* tw = nullptr;              // null while only the route table is being collected
  std::vector<RouteDef> routes;

  void box(float x0,float y0,float z0,float x1,float y1,float z1, Vec3 col, uint32_t surf=0){
    if(!tw) return;
    AABB b{Vec3(x0,y0,z0), Vec3(x1,y1,z1)};
    tw->world.addBox(b, surf, 0);
    pushBox(tw->verts, b, col);
  }
  void ground(float half, Vec3 col){
    if(!tw) return;
    AABB g{Vec3(-half,-1,-half), Vec3(half,0,half)};
    tw->world.addBox(g, SURF_NONE, 0);
    const float T = 4.0f;
    int n = (int)(half*2.0f/T);
    for(int ix=0; ix<n; ++ix){
      for(int iz=0; iz<n; ++iz){
        float x0 = -half + (float)ix*T, z0 = -half + (float)iz*T;
        float shade = ((ix+iz)&1) ? 1.0f : 0.88f;
        pushQuad(tw->verts, Vec3(x0,0,z0), Vec3(x0,0,z0+T), Vec3(x0+T,0,z0+T), Vec3(x0+T,0,z0),
                 Vec3(col.x*shade, col.y*shade, col.z*shade));
      }
    }
  }
  void spawn(Vec3 p, float yaw){ if(tw){ tw->spawn = p; tw->spawnYaw = yaw; } }

  // ---- route recording ----
  RouteDef* cur = nullptr;
  void begin(const char* name, float secs){ routes.push_back(RouteDef{name, {}, secs}); cur = &routes.back(); }
  void end(){ cur = nullptr; }
  void wp(Vec3 p){ if(cur) cur->waypoints.push_back(p); }

  // An exact-fit flight of steps from `from` to `to`: it spans the whole horizontal distance and
  // ends level with the platform the player is climbing to, so the last step is never inside the
  // thing it is climbing. Steps stay low enough for the controller to walk up without a jump.
  Vec3 stairsTo(Vec3 from, Vec3 to, float width, Vec3 col, uint32_t surf=0, bool record=true){
    float dx = to.x-from.x, dz = to.z-from.z;
    float L = std::sqrt(dx*dx + dz*dz);
    if(L < 0.2f) return to;
    int n = (int)(L/0.75f); if(n < 2) n = 2;
    float run = L/(float)n;
    float rise = to.y - from.y;
    Vec3 u(dx/L, 0.0f, dz/L), side(-u.z, 0.0f, u.x);
    if(record) wp(from);
    for(int i = 0; i < n; ++i){
      float top = from.y + rise*(float)(i+1)/(float)n;
      Vec3 c(from.x + u.x*(run*(float)(i+1) - run*0.5f), top, from.z + u.z*(run*(float)(i+1) - run*0.5f));
      float hw = width*0.5f, hr = run*0.5f + 0.03f;
      float x0 = std::fmin(c.x - side.x*hw - u.x*hr, c.x + side.x*hw + u.x*hr);
      float x1 = std::fmax(c.x - side.x*hw - u.x*hr, c.x + side.x*hw + u.x*hr);
      float z0 = std::fmin(c.z - side.z*hw - u.z*hr, c.z + side.z*hw + u.z*hr);
      float z1 = std::fmax(c.z - side.z*hw - u.z*hr, c.z + side.z*hw + u.z*hr);
      box(x0, 0.0f, z0, x1, top, z1, col, surf);
      if(record) wp(Vec3(c.x, top + 0.02f, c.z));
    }
    return Vec3(to.x, from.y + rise, to.z);
  }

  // A flight of steps: each step is low enough (0.34 m) for the controller to walk up without a
  // jump, which is what makes a climb a route and not a cheat. Returns the top centre.
  Vec3 stairs(Vec3 from, Vec3 dir, float rise, float width, Vec3 col, uint32_t surf=0, bool record=true){
    float len = std::sqrt(dir.x*dir.x + dir.z*dir.z);
    if(len < 1e-4f) return from;
    Vec3 u(dir.x/len, 0.0f, dir.z/len);
    Vec3 side(-u.z, 0.0f, u.x);
    int n = (int)std::ceil(rise / 0.34f); if(n < 1) n = 1;
    const float run = 0.75f;
    if(record) wp(from);
    for(int i = 0; i < n; ++i){
      float top = from.y + rise * (float)(i+1) / (float)n;
      Vec3 c(from.x + u.x*(run*(float)(i+1) - run*0.5f), top, from.z + u.z*(run*(float)(i+1) - run*0.5f));
      float hw = width*0.5f, hr = run*0.5f + 0.03f;
      float x0 = std::fmin(c.x - side.x*hw - u.x*hr, c.x + side.x*hw + u.x*hr);
      float x1 = std::fmax(c.x - side.x*hw - u.x*hr, c.x + side.x*hw + u.x*hr);
      float z0 = std::fmin(c.z - side.z*hw - u.z*hr, c.z + side.z*hw + u.z*hr);
      float z1 = std::fmax(c.z - side.z*hw - u.z*hr, c.z + side.z*hw + u.z*hr);
      box(x0, 0.0f, z0, x1, top, z1, col, surf);
      if(record) wp(Vec3(c.x, top + 0.02f, c.z));
    }
    return Vec3(from.x + u.x*(run*(float)n), from.y + rise, from.z + u.z*(run*(float)n));
  }

  // A tunnel with a real doorway at the front: side walls, a back wall and a roof, open at -Z.
  // The route walks in through the opening.
  void tunnel(float x0, float x1, float z0, float z1, float height, Vec3 wall, Vec3 roofCol){
    const float T = 0.6f;
    box(x0, 0, z0, x0+T, height, z1, wall);
    box(x1-T, 0, z0, x1, height, z1, wall);
    box(x0, 0, z1-T, x1, height, z1, wall);
    box(x0, height, z0, x1, height+0.4f, z1, roofCol);
  }
};

// ------------------------------------------------------------------ 1. forest playground
void buildForest(MapBuild& b){
  Vec3 grass(0.26f,0.42f,0.24f), bark(0.34f,0.24f,0.16f), leaf(0.20f,0.46f,0.22f),
       wood(0.52f,0.38f,0.22f), rock(0.42f,0.42f,0.44f);
  b.ground(34.0f, grass);
  b.spawn(Vec3(0,0.05f,-24), 0.0f);

  // clearing: a ring of logs to hide behind
  for(int i=0;i<8;++i){
    float a = (float)i * (PI/4.0f);
    float x = std::sin(a)*7.0f, z = std::cos(a)*7.0f;
    b.box(x-1.1f,0,z-0.4f, x+1.1f,0.45f,z+0.4f, wood);
  }

  // tree platform A, bridge A-B, and a gap from B to C
  b.box(-16,0,-16, -10,4.35f,-10, leaf);          // platform A on a stump
  b.box(-13.5f,0,-13.5f, -12.5f,4.0f,-12.5f, bark);
  b.box(-10,4.0f,-13.6f, 10,4.35f,-12.4f, wood);  // bridge A -> B
  b.box(10,0,-16, 16,4.35f,-10, leaf);            // platform B
  b.box(18,0,-16, 24,4.35f,-10, leaf);            // platform C, a 2 m gap away
  b.box(-16,0,10, -10,3.0f,16, leaf);             // low platform for the escape route

  b.begin("spawn -> clearing", 9.0f);
  b.wp(Vec3(0,0.05f,-24)); b.wp(Vec3(0,0.05f,-16)); b.wp(Vec3(0,0.05f,-8)); b.end();

  b.begin("clearing -> stairs -> tree platform A", 20.0f);
  b.wp(Vec3(0,0.05f,-8)); b.wp(Vec3(-4,0.05f,-4));
  Vec3 topA = b.stairsTo(Vec3(-4,0.05f,-4), Vec3(-9.6f,4.35f,-9.6f), 2.6f, wood);
  b.wp(Vec3(-13, 4.40f, -12)); b.end();

  b.begin("bridge A -> B", 12.0f);
  b.wp(Vec3(-13,4.40f,-13)); b.wp(Vec3(0,4.40f,-13)); b.wp(Vec3(13,4.40f,-13)); b.end();

  b.begin("gap jump B -> C", 10.0f);
  b.wp(Vec3(13,4.40f,-13)); b.wp(Vec3(15.6f,4.40f,-13)); b.wp(Vec3(18.6f,4.40f,-13));
  b.wp(Vec3(21,4.40f,-13)); b.end();

  // a climbable trunk: straight up, the way a tree in a parkour game should be
  b.box(-5.0f,0,-21.0f, -3.0f,10.0f,-19.0f, bark, SURF_CLIMBABLE);
  b.box(-9.4f,9.7f,-22.4f, -5.2f,10.15f,-17.6f, leaf);     // the branch beside the trunk top
  b.begin("trunk climb to the top branch", 18.0f);
  b.wp(Vec3(-4,0.05f,-24)); b.wp(Vec3(-4,0.05f,-22.2f)); b.wp(Vec3(-4,10.05f,-20.0f));
  b.wp(Vec3(-7,10.20f,-20.0f)); b.end();

  // the cave: a doorway at the front, a roof you can walk on
  b.tunnel(10, 18, 20, 27, 3.0f, rock, rock);
  // steps up onto the cave roof, kept clear of the doorway
  b.stairsTo(Vec3(26,0.05f,23.0f), Vec3(18.4f,3.40f,23.0f), 2.4f, rock);
  b.begin("clearing -> cave doorway", 12.0f);
  b.wp(Vec3(0,0.05f,-8)); b.wp(Vec3(6,0.05f,4)); b.wp(Vec3(14,0.05f,15)); b.wp(Vec3(14,0.05f,24)); b.end();

  // rock stack: three tiers, each a stair flight
  b.box(-24,0,6, -18,1.6f,12, rock);
  b.box(-20,0,8, -15,2.9f,13, rock);
  b.begin("clearing -> rock stack top", 16.0f);
  b.wp(Vec3(0,0.05f,-8)); b.wp(Vec3(-14,0.05f,4));
  Vec3 r1 = b.stairs(Vec3(-14,0.05f,6), Vec3(-1,0,0), 1.60f, 2.2f, rock);
  b.wp(Vec3(-20, r1.y+0.05f, 9));
  Vec3 r2 = b.stairs(Vec3(-20, r1.y+0.05f, 10), Vec3(0,0,1), 1.30f, 2.2f, rock);
  b.wp(Vec3(-18, r2.y+0.05f, 12)); b.end();

  // escape route: drop from the low platform back to the clearing
  b.begin("low platform -> clearing escape", 10.0f);
  b.wp(Vec3(-13,3.05f,13)); b.wp(Vec3(-13,0.05f,18)); b.wp(Vec3(-4,0.05f,12)); b.end();
}

// ------------------------------------------------------------------ 2. abandoned industrial
void buildIndustrial(MapBuild& b){
  Vec3 steel(0.40f,0.42f,0.48f), rust(0.52f,0.34f,0.24f), metal(0.46f,0.48f,0.52f), pipe(0.34f,0.44f,0.40f);
  b.ground(34.0f, Vec3(0.30f,0.31f,0.33f));
  b.spawn(Vec3(0,0.05f,-26), 0.0f);

  // factory block with a doorway you can walk through
  b.box(-24,0,4, -20,7,18, steel);
  b.box(-14,0,4, -10,7,18, steel);
  b.box(-20,4.0f,4, -14,7,18, steel);              // the wall above the doorway
  b.box(-20,0,17, -14,7,18, steel);                // the back wall, inside
  b.box(-20,7,4, -14,7.4f,18, metal);              // the roof

  // catwalk at 4 m, reached by a flight that lands on its south edge
  b.box(12,0,-10, 20,0.8f,-4, rust);                // crates off the main walking lines
  b.box(14,0.8f,-9, 20,1.6f,-4, rust);
  b.box(-8,4.0f,2, 8,4.35f,4, metal);              // the catwalk itself
  b.box(10,4.0f,2, 20,4.35f,6, metal);             // the east platform, a 2 m gap away

  // shaft: three walls and a roof, open on the south side so it is a room you can walk into
  b.box(24,0,-1.4f, 30,4.4f,0, steel);            // back wall
  b.box(24,0,-6, 25.4f,4.4f,-1.4f, steel);         // west wall
  b.box(28.6f,0,-6, 30,4.4f,-1.4f, steel);         // east wall
  b.box(24,4.4f,-6, 30,4.8f,0, metal);             // roof over the shaft


  // ventilation tunnel with a doorway, and a ramp onto its roof
  b.tunnel(-4, 4, 16, 26, 2.2f, steel, metal);
  b.stairsTo(Vec3(-9,0.05f,20.0f), Vec3(-4.6f,2.60f,20.0f), 2.4f, rust);

  // pipes you can run along, reached by a flight on open ground
  b.box(-24,3.0f,-20, 24,3.5f,-18.6f, pipe);
  b.stairsTo(Vec3(-33,0.05f,-19.4f), Vec3(-24.2f,3.55f,-19.4f), 2.4f, rust);

  b.begin("spawn -> factory doorway", 14.0f);
  b.wp(Vec3(0,0.05f,-26)); b.wp(Vec3(-17,0.05f,-6)); b.wp(Vec3(-17,0.05f,2)); b.wp(Vec3(-17,0.05f,10)); b.end();

  b.begin("spawn -> stairs -> catwalk", 22.0f);
  b.wp(Vec3(0,0.05f,-26)); b.wp(Vec3(4,0.05f,-8));
  Vec3 ct = b.stairsTo(Vec3(4,0.05f,-8), Vec3(4,4.35f,1.6f), 2.4f, rust);
  b.wp(Vec3(ct.x, ct.y+0.02f, ct.z)); b.wp(Vec3(4,4.40f,3)); b.end();

  b.begin("catwalk -> east platform (gap)", 12.0f);
  b.wp(Vec3(4,4.40f,3)); b.wp(Vec3(7.4f,4.40f,3)); b.wp(Vec3(10.6f,4.40f,3)); b.wp(Vec3(16,4.40f,4)); b.end();

  b.begin("spawn -> shaft interior -> shaft roof", 26.0f);
  b.wp(Vec3(0,0.05f,-26)); b.wp(Vec3(18,0.05f,-14)); b.wp(Vec3(27,0.05f,-8));
  b.wp(Vec3(27,0.05f,-4)); b.wp(Vec3(27,0.05f,-8)); b.wp(Vec3(12,0.05f,-14));
  b.wp(Vec3(10,0.05f,-3));
  Vec3 sh = b.stairsTo(Vec3(12,0.05f,-3.0f), Vec3(23.4f,4.85f,-3.0f), 2.2f, metal);
  b.wp(Vec3(sh.x, sh.y+0.02f, sh.z)); b.wp(Vec3(27,4.90f,-3)); b.end();

  b.begin("spawn -> ventilation tunnel", 14.0f);
  b.wp(Vec3(0,0.05f,-26)); b.wp(Vec3(0,0.05f,6)); b.wp(Vec3(0,0.05f,14)); b.wp(Vec3(0,0.05f,22)); b.end();

  b.begin("spawn -> pipes", 22.0f);
  b.wp(Vec3(0,0.05f,-26)); b.wp(Vec3(-33,0.05f,-19.4f));
  Vec3 pp = b.stairsTo(Vec3(-33,0.05f,-19.4f), Vec3(-24.2f,3.55f,-19.4f), 2.4f, rust);
  b.wp(Vec3(pp.x, pp.y+0.02f, pp.z)); b.wp(Vec3(-10,3.55f,-19.4f)); b.end();
}

// ------------------------------------------------------------------ 3. urban rooftops
void buildRooftops(MapBuild& b){
  Vec3 tar(0.30f,0.30f,0.33f), brick(0.44f,0.28f,0.24f), conc(0.50f,0.50f,0.52f), metal(0.46f,0.48f,0.52f);
  b.ground(34.0f, Vec3(0.20f,0.20f,0.23f));            // the street far below
  b.spawn(Vec3(-24,4.05f,6), 0.0f);                     // you start on roof A

  b.box(-30,0,0, -18,4.0f,14, brick);                   // roof A
  b.box(-16,0,0, -6,4.0f,12, brick);                    // roof B, a 2 m gap from A
  b.box(-4,0,-2, 8,5.6f,12, conc);                      // roof C, 1.6 m higher
  b.box(10,0,10, 22,5.0f,20, brick);                    // roof D, across the alley
  b.box(24,0,-14, 32,3.0f,-4, conc);                    // low roof E on the other side

  // fire escape from roof C down into the alley
  Vec3 fe = b.stairsTo(Vec3(6,5.60f,13), Vec3(7,0.05f,23), 2.2f, metal);

  // pipe run along the top of roof C and over to roof A
  b.box(-18,7.0f,10.0f, 6,7.4f,11.2f, metal);

  // stairs from the street up to roof A, so the ground is not a trap
  b.stairsTo(Vec3(-24,0.05f,26.0f), Vec3(-24,4.05f,14.4f), 2.4f, conc);

  b.begin("roof A -> gap -> roof B", 12.0f);
  b.wp(Vec3(-24,4.05f,6)); b.wp(Vec3(-19,4.05f,6)); b.wp(Vec3(-17.4f,4.05f,6));
  b.wp(Vec3(-14.6f,4.05f,6)); b.wp(Vec3(-9,4.05f,6)); b.end();

  b.begin("roof B -> stairs -> roof C", 16.0f);
  b.wp(Vec3(-9,4.05f,6));
  Vec3 c = b.stairs(Vec3(-8,4.05f,8), Vec3(1,0,-0.3f), 1.55f, 2.2f, metal);
  b.wp(Vec3(c.x, c.y+0.05f, c.z)); b.wp(Vec3(4,5.65f,6)); b.end();

  b.begin("roof C -> fire escape -> alley", 22.0f);
  b.wp(Vec3(4,5.65f,10)); b.wp(Vec3(6,5.65f,13));
  b.wp(Vec3(fe.x, fe.y+0.02f, fe.z)); b.wp(Vec3(12,0.05f,22)); b.end();

  b.begin("alley -> roof D", 22.0f);
  b.wp(Vec3(12,0.05f,22)); b.wp(Vec3(24,0.05f,24)); b.wp(Vec3(33,0.05f,15));
  Vec3 d = b.stairsTo(Vec3(33,0.05f,15.0f), Vec3(22.4f,5.05f,15.0f), 2.2f, conc);
  b.wp(Vec3(d.x, d.y+0.02f, d.z)); b.wp(Vec3(18,5.05f,15)); b.end();

  b.begin("pipe run C -> A", 20.0f);
  b.wp(Vec3(2,7.45f,10.6f)); b.wp(Vec3(-8,7.45f,10.6f)); b.wp(Vec3(-17,7.45f,10.6f)); b.end();

  b.begin("street -> stairs -> roof A", 24.0f);
  b.wp(Vec3(-24,0.05f,30)); b.wp(Vec3(-24,0.05f,27));
  Vec3 sa = b.stairsTo(Vec3(-24,0.05f,26.0f), Vec3(-24,4.05f,14.4f), 2.4f, conc);
  b.wp(Vec3(sa.x, sa.y+0.02f, sa.z)); b.wp(Vec3(-24,4.05f,10)); b.end();
}

// ------------------------------------------------------------------ 4. cavern network
// The flights up the formations sit on the far sides of the cave, so the corridors through the
// middle stay clear: every route in the table below walks open floor.
void buildCavern(MapBuild& b){
  Vec3 rock(0.34f,0.33f,0.36f), wet(0.26f,0.30f,0.33f), ledge(0.42f,0.40f,0.38f),
       glow(0.20f,0.55f,0.50f);
  b.ground(34.0f, Vec3(0.20f,0.21f,0.23f));
  b.spawn(Vec3(0,0.05f,-24), 0.0f);

  // stepping stones east, each a jump from the last
  b.box(16,0,-21, 20,0.30f,-18.6f, ledge);
  b.box(21.2f,0,-18.2f, 25.2f,0.45f,-15.8f, ledge);
  b.box(16,0,-15.4f, 20,0.60f,-13.0f, ledge);

  // the two formations
  b.box(-18,0,-8, -10,5.0f,0, rock);
  b.box(4,0,-8, 12,6.4f,-1, rock);
  b.box(-9,0,-4, -6,2.4f,-1.5f, wet);              // a wet shelf, out of the walking lines

  // hanging platform and the crawl tunnel
  b.box(-4,4.2f,10, 4,4.55f,16, ledge);
  b.tunnel(-10, -2, 8, 16, 2.0f, rock, rock);
  b.box(-2,0.02f,18, 6,0.06f,24, glow);            // the glow pool

  b.begin("spawn -> stepping stones -> north passage", 20.0f);
  b.wp(Vec3(0,0.05f,-24)); b.wp(Vec3(18,0.05f,-22.5f)); b.wp(Vec3(18,0.35f,-19.8f));
  b.wp(Vec3(23.2f,0.50f,-17.0f)); b.wp(Vec3(18,0.65f,-14.2f)); b.wp(Vec3(14,0.05f,-9)); b.end();

  b.begin("spawn -> stairs -> first formation top", 26.0f);
  b.wp(Vec3(0,0.05f,-24)); b.wp(Vec3(-26,0.05f,-10));
  Vec3 f1 = b.stairsTo(Vec3(-30,0.05f,-4.0f), Vec3(-19.6f,5.05f,-4.0f), 2.4f, rock);
  b.wp(Vec3(f1.x, f1.y+0.02f, f1.z)); b.wp(Vec3(-14,5.05f,-4)); b.end();

  b.begin("first formation -> second formation top", 28.0f);
  b.wp(Vec3(-14,5.05f,-4)); b.wp(Vec3(-13,0.05f,-13)); b.wp(Vec3(14,0.05f,-13));
  Vec3 f2 = b.stairsTo(Vec3(26,0.05f,-4.0f), Vec3(12.4f,6.45f,-4.0f), 2.4f, rock);
  b.wp(Vec3(f2.x, f2.y+0.02f, f2.z)); b.wp(Vec3(8,6.45f,-4)); b.end();

  b.begin("spawn -> stairs -> hanging platform", 24.0f);
  b.wp(Vec3(0,0.05f,-24)); b.wp(Vec3(-6,0.05f,-12)); b.wp(Vec3(2,0.05f,-4));
  Vec3 h = b.stairsTo(Vec3(2,0.05f,0.0f), Vec3(2,4.60f,9.4f), 2.4f, ledge);
  b.wp(Vec3(h.x, h.y+0.02f, h.z)); b.wp(Vec3(0,4.60f,13)); b.end();

  b.begin("spawn -> glow pool", 14.0f);
  b.wp(Vec3(0,0.05f,-24)); b.wp(Vec3(-4,0.05f,-12)); b.wp(Vec3(-4,0.05f,2)); b.wp(Vec3(2,0.05f,20)); b.end();

  b.begin("spawn -> crawl tunnel", 18.0f);
  b.wp(Vec3(0,0.05f,-24)); b.wp(Vec3(-2,0.05f,-12)); b.wp(Vec3(-6,0.05f,1)); b.wp(Vec3(-6,0.05f,12)); b.end();
}

const char* kNames[4] = { "FOREST PLAYGROUND", "ABANDONED INDUSTRIAL", "URBAN ROOFTOPS", "CAVERN NETWORK" };
const char* kBlurbs[4] = { "trees, bridges and a cave", "catwalks, a shaft and a crawl",
                           "gaps, ledges and a fire escape", "climbable rock, ledges and a crawl" };

void buildIndex(MapBuild& b, int index){
  switch(index){
    case 1: buildIndustrial(b); break;
    case 2: buildRooftops(b); break;
    case 3: buildCavern(b); break;
    default: buildForest(b); break;
  }
}

} // namespace

int mapCount(){ return 4; }

const char* mapNameForLobbyIndex(int idx){ return mapDef(idx).name; }

const MapDef& mapDef(int index){
  static MapDef kMaps[4];
  static bool built = false;
  if(!built){
    for(int i = 0; i < 4; ++i){
      MapBuild b;                       // no world: just collect the route table
      buildIndex(b, i);
      kMaps[i].name = kNames[i];
      kMaps[i].blurb = kBlurbs[i];
      kMaps[i].routes = b.routes;
    }
    built = true;
  }
  if(index < 0 || index >= 4) index = 0;
  return kMaps[index];
}

void buildMap(TestWorld& tw, int index){
  tw.verts.clear();
  tw.world.clear();
  MapBuild b;
  b.tw = &tw;
  buildIndex(b, index);
}

} // namespace tag
