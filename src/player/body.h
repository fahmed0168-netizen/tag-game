#pragma once
#include "../render/renderer.h"
#include "../core/math.h"
#include "movement.h"
#include "hands.h"
#include <vector>

namespace tag {

// Procedural player body for the third-person camera: torso, head, two legs and two
// arms that follow the real hand positions. Animated from the movement state, no assets.
void buildPlayerBody(const MovementController& p, const HandController* hands, float yaw,
                     float walkPhase, Vec3 shirt, std::vector<SceneVertex>& out);

// A plain box figure in local space (origin at the feet, facing +z). Drawn through the same
// static-mesh path as the world, so a character is always on screen even if the dynamic body
// path fails on some driver.
void buildBoxBody(std::vector<SceneVertex>& out, Vec3 shirt);

} // namespace tag
