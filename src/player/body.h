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

} // namespace tag
