#pragma once
#include "../core/math.h"
#include <vector>
#include <cstdint>

namespace tag {

enum SurfaceFlags : uint32_t {
  SURF_NONE      = 0,
  SURF_CLIMBABLE = 1u<<0,
  SURF_SLIPPERY  = 1u<<1,
  SURF_NOVault   = 1u<<2,
};

enum class Shape : uint8_t { Box, Slope };

struct Collider {
  Shape shape = Shape::Box;
  AABB box;               // Box: full extents. Slope: footprint (xz) and vertical bounds.
  Vec3 planePoint{0,0,0}; // Slope only: a point on the inclined plane
  Vec3 planeNormal{0,1,0};// Slope only: unit normal of the inclined plane
  uint32_t surface = SURF_NONE;
  int tag = 0;            // scene label for debug output
};

struct RayHit {
  bool hit=false;
  float t=0;
  Vec3 point;
  Vec3 normal;
  int collider=-1;
  uint32_t surface=0;
};

struct Contact {
  Vec3 point;
  Vec3 normal;    // points away from the surface, toward the player
  float depth=0;
  int collider=-1;
  uint32_t surface=0;
};

class CollisionWorld {
public:
  void clear();
  int  addBox(const AABB& b, uint32_t surface=SURF_NONE, int tag=0);
  int  addSlope(const AABB& footprint, Vec3 planePoint, Vec3 planeNormal, uint32_t surface=SURF_NONE, int tag=0);

  // Pushes a vertical capsule out of every overlapping collider.
  // pos is the capsule's FEET centre; the capsule spans [pos.y, pos.y+height].
  // Returns the number of contacts written (up to maxContacts).
  int resolveCapsule(Vec3& pos, float radius, float height, Contact* contacts, int maxContacts) const;
  bool capsuleOverlaps(const Vec3& pos, float radius, float height) const;

  // Downward probe used for ground snapping and ground normal detection.
  bool probeGround(const Vec3& pos, float radius, float height, float maxDist, float& outDist, Vec3& outNormal, uint32_t& outSurface, int& outCollider) const;

  bool raycast(const Vec3& origin, const Vec3& dir, float maxDist, RayHit& hit) const;

  // Signed distance from a point to a collider's surface (negative = inside).
  float distanceTo(const Collider& c, const Vec3& p, Vec3& closestPoint) const;

  const std::vector<Collider>& colliders() const { return cols_; }
  int count() const { return (int)cols_.size(); }

private:
  std::vector<Collider> cols_;
  bool segmentVsBox(const AABB& b, const Vec3& p0, const Vec3& p1, Vec3& closestOnBox, Vec3& closestOnSeg) const;
};

} // namespace tag
