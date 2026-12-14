#pragma once
#include "../core/math.h"
#include <string>
#include <unordered_map>

namespace tag {

enum class PlayerState { NotTagged = 0, Tagged, Frozen, Spectating, Eliminated };
const char* playerStateName(PlayerState s);

// Everything the tag rules need to know about an attempt, with no pointers into the
// world: a network layer can build the same struct on the server and reuse the rules.
struct TagContext {
  int fromId = -1;
  int toId = -1;
  float distance = 0.0f;
  float now = 0.0f;
  bool fromIsTagger = false;      // the mode's notion of "this player may tag"
  bool fromActive = true;         // not frozen, not eliminated, not spectating
  bool toTaggable = true;         // the mode says this target can be tagged
};

struct TagDecision {
  bool accepted = false;
  const char* reason = "";
};

// The single authoritative place where a tag is allowed or refused. Modes do not
// re-implement these checks; they only describe their own states.
class TagManager {
public:
  float tagRadius = 1.70f;          // metres between capsule centres
  float perPlayerCooldown = 0.90f;  // a player cannot tag twice inside this
  float globalLockout = 0.25f;      // no two tags in the whole match inside this

  TagDecision validate(const TagContext& ctx) const;
  void commit(int fromId, int toId, float now);
  void reset();

  float lastTagAt(int id) const;

private:
  std::unordered_map<int, float> lastTagByPlayer_;
  float lastAnyTag_ = -1000.0f;
};

} // namespace tag
