#pragma once
#include "../physics/world.h"
#include "../render/renderer.h"
#include <vector>

namespace tag {

// Named landmarks of the Phase-2 movement test course. The automated tests and
// the visual scene both use these numbers, so a test that passes here describes
// the same geometry the player walks on.
namespace course {
  // ramp / slope
  constexpr float rampZ0 = 6.0f, rampZ1 = 12.0f, rampH = 2.0f, rampHalfW = 3.0f;
  // wall-jump corridor (two facing walls)
  constexpr float wjZ0 = 20.0f, wjZ1 = 27.0f, wjInner = 1.2f, wjH = 5.0f;
  // climbable wall with a ceiling over its right half
  constexpr float cwZ0 = 30.0f, cwZ1 = 30.6f, cwH = 6.0f, cwCeilY = 4.0f;
  // grabbable ledge platform (x 6..10, z 26..30, top 2.0)
  constexpr float ledgeX0 = 6.0f, ledgeX1 = 10.0f, ledgeZ0 = 26.0f, ledgeZ1 = 30.0f, ledgeTop = 2.6f;
  // ledge with a block above the lip: grabbing must be refused
  constexpr float blX0 = 12.0f, blX1 = 16.0f;
  // drop tower for coyote-time and jump-buffer tests
  constexpr float towerX0 = -24.0f, towerX1 = -22.0f, towerZ0 = 18.0f, towerZ1 = 20.0f, towerTop = 6.0f;
  // vault obstacles
  constexpr float vaultLowTop = 0.7f, vaultTallTop = 1.6f;
  constexpr float vaultZ0 = 8.0f, vaultZ1 = 9.4f;
  constexpr float vaultTallZ0 = 13.0f, vaultTallZ1 = 14.4f;
  // slide tunnel: ceiling at 0.95 m
  constexpr float tunnelX0 = 6.0f, tunnelX1 = 12.0f, tunnelZ0 = 6.0f, tunnelZ1 = 14.0f, tunnelCeil = 0.95f;
  // stairs
  constexpr float stairX0 = -16.0f, stairX1 = -12.0f, stairZ0 = 2.0f;
  constexpr int   stairCount = 10;
  constexpr float stairRise = 0.2f, stairRun = 0.5f;
}

struct TestWorld {
  CollisionWorld world;
  std::vector<SceneVertex> verts;
  Vec3 spawn{0,0.05f,-6};
  float spawnYaw = 0.0f;
};

void buildTestWorld(TestWorld& tw);
// The social hub: a small courtyard you can walk, jump and climb around while you wait.
void buildLobbyWorld(TestWorld& tw);

} // namespace tag
