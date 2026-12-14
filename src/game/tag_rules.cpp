#include "tag_rules.h"

namespace tag {

const char* playerStateName(PlayerState s){
  switch(s){
    case PlayerState::NotTagged: return "NOT_TAGGED";
    case PlayerState::Tagged:    return "TAGGED";
    case PlayerState::Frozen:    return "FROZEN";
    case PlayerState::Spectating:return "SPECTATING";
    case PlayerState::Eliminated:return "ELIMINATED";
  }
  return "?";
}

TagDecision TagManager::validate(const TagContext& ctx) const {
  TagDecision d;
  if(ctx.fromId == ctx.toId){ d.reason = "self tag"; return d; }
  if(ctx.fromId < 0 || ctx.toId < 0){ d.reason = "invalid player"; return d; }
  if(!ctx.fromActive){ d.reason = "tagger is inactive"; return d; }
  if(!ctx.fromIsTagger){ d.reason = "only the tagger can tag"; return d; }
  if(!ctx.toTaggable){ d.reason = "target is not taggable"; return d; }
  if(ctx.distance > tagRadius){ d.reason = "out of range"; return d; }
  auto it = lastTagByPlayer_.find(ctx.fromId);
  if(it != lastTagByPlayer_.end() && ctx.now - it->second < perPlayerCooldown){ d.reason = "cooldown"; return d; }
  if(ctx.now - lastAnyTag_ < globalLockout){ d.reason = "tag lockout"; return d; }
  d.accepted = true;
  d.reason = "ok";
  return d;
}

void TagManager::commit(int fromId, int toId, float now){
  lastTagByPlayer_[fromId] = now;
  lastAnyTag_ = now;
  (void)toId;
}

void TagManager::reset(){
  lastTagByPlayer_.clear();
  lastAnyTag_ = -1000.0f;
}

float TagManager::lastTagAt(int id) const {
  auto it = lastTagByPlayer_.find(id);
  return (it == lastTagByPlayer_.end()) ? -1000.0f : it->second;
}

} // namespace tag
