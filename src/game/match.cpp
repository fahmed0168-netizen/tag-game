#include "match.h"
#include "../core/log.h"
#include <cmath>
#include <cstdio>
#include <algorithm>

namespace tag {

// ---------------------------------------------------------------- helpers
static int pickFirstActive(const std::vector<Participant>& ps){
  for(size_t i=0;i<ps.size();++i) if(ps[i].active()) return ps[i].id;
  return ps.empty() ? -1 : ps[0].id;
}

static Participant* byId(std::vector<Participant>& ps, int id){
  for(auto& p : ps) if(p.id == id) return &p;
  return nullptr;
}

static void clearRoles(std::vector<Participant>& ps){
  for(auto& p : ps){
    p.isTagger = false;
    p.infected = false;
    p.state = PlayerState::NotTagged;
    p.frozenTimer = 0.0f;
    p.rescueProgress = 0.0f;
    p.tagsMade = 0;
    p.timesTagged = 0;
    p.rescues = 0;
  }
}

// ---------------------------------------------------------------- Classic
void ClassicTagMode::start(std::vector<Participant>& ps, float now){
  (void)now;
  clearRoles(ps);
  int t = pickFirstActive(ps);
  for(auto& p : ps) if(p.id == t){ p.isTagger = true; p.state = PlayerState::Tagged; }
}
void ClassicTagMode::onTag(std::vector<Participant>& ps, int fromId, int toId, float now){
  (void)now;
  Participant* from = byId(ps, fromId);
  Participant* to = byId(ps, toId);
  if(!from || !to) return;
  from->isTagger = false;
  from->state = PlayerState::NotTagged;
  to->isTagger = true;
  to->state = PlayerState::Tagged;
}
std::string ClassicTagMode::winnerText(const std::vector<Participant>& ps) const {
  std::string out = "TIME UP - ";
  for(const auto& p : ps) if(p.active() && !p.isTagger) { out += p.name + " survived"; return out; }
  out += "nobody survived";
  return out;
}
std::string ClassicTagMode::statusText(const std::vector<Participant>& ps) const {
  for(const auto& p : ps) if(p.isTagger) return std::string("TAGGER: ") + p.name;
  return "TAGGER: none";
}

// ---------------------------------------------------------------- Infection
void InfectionMode::start(std::vector<Participant>& ps, float now){
  (void)now;
  clearRoles(ps);
  int t = pickFirstActive(ps);
  for(auto& p : ps) if(p.id == t){ p.infected = true; p.isTagger = true; p.state = PlayerState::Tagged; }
}
void InfectionMode::onTag(std::vector<Participant>& ps, int fromId, int toId, float now){
  (void)fromId; (void)now;
  Participant* to = byId(ps, toId);
  if(!to) return;
  to->infected = true;
  to->isTagger = true;
  to->state = PlayerState::Tagged;
}
bool InfectionMode::isOver(const std::vector<Participant>& ps, float elapsed) const {
  int survivors = 0;
  for(const auto& p : ps) if(p.active() && !p.infected) ++survivors;
  return survivors == 0 || elapsed >= roundSeconds();
}
std::string InfectionMode::winnerText(const std::vector<Participant>& ps) const {
  int survivors = 0;
  for(const auto& p : ps) if(p.active() && !p.infected) ++survivors;
  if(survivors == 0) return "INFECTED WIN - everyone was caught";
  char buf[128];
  snprintf(buf, sizeof(buf), "SURVIVORS WIN - %d got away", survivors);
  return buf;
}
std::string InfectionMode::statusText(const std::vector<Participant>& ps) const {
  int infected = 0, survivors = 0;
  for(const auto& p : ps){
    if(!p.active()) continue;
    if(p.infected) ++infected; else ++survivors;
  }
  char buf[128];
  snprintf(buf, sizeof(buf), "INFECTED %d   SURVIVORS %d", infected, survivors);
  return buf;
}

// ---------------------------------------------------------------- Freeze tag
void FreezeTagMode::start(std::vector<Participant>& ps, float now){
  (void)now;
  clearRoles(ps);
  int t = pickFirstActive(ps);
  for(auto& p : ps) if(p.id == t){ p.isTagger = true; p.state = PlayerState::Tagged; }
}
void FreezeTagMode::onTag(std::vector<Participant>& ps, int fromId, int toId, float now){
  (void)fromId; (void)now;
  Participant* to = byId(ps, toId);
  if(!to) return;
  to->state = PlayerState::Frozen;
  to->frozenTimer = 0.0f;
  to->rescueProgress = 0.0f;
}
void FreezeTagMode::update(std::vector<Participant>& ps, float now, float dt, const CollisionWorld& world){
  (void)now; (void)world;
  for(auto& frozen : ps){
    if(frozen.state != PlayerState::Frozen) continue;
    frozen.frozenTimer += dt;
    // a team mate standing next to them thaws them
    bool helped = false;
    for(auto& helper : ps){
      if(helper.id == frozen.id) continue;
      if(!helper.active() || helper.state != PlayerState::NotTagged) continue;
      if(helper.isTagger) continue;
      float d = (helper.move.pos - frozen.move.pos).len();
      if(d <= rescueRadius){ helped = true; break; }
    }
    if(helped){
      frozen.rescueProgress += dt;
      if(frozen.rescueProgress >= rescueSeconds){
        frozen.state = PlayerState::NotTagged;
        frozen.rescueProgress = 0.0f;
        frozen.frozenTimer = 0.0f;
        frozen.rescues++;          // counted on the thawed player for the scoreboard
      }
    } else {
      frozen.rescueProgress = std::max(0.0f, frozen.rescueProgress - dt*0.5f);
    }
  }
}
bool FreezeTagMode::isOver(const std::vector<Participant>& ps, float elapsed) const {
  int runners = 0, frozenRunners = 0;
  for(const auto& p : ps){
    if(!p.active() || p.isTagger) continue;
    ++runners;
    if(p.state == PlayerState::Frozen) ++frozenRunners;
  }
  return (runners > 0 && frozenRunners == runners) || elapsed >= roundSeconds();
}
std::string FreezeTagMode::winnerText(const std::vector<Participant>& ps) const {
  int runners = 0, frozenRunners = 0;
  for(const auto& p : ps){
    if(!p.active() || p.isTagger) continue;
    ++runners;
    if(p.state == PlayerState::Frozen) ++frozenRunners;
  }
  if(runners > 0 && frozenRunners == runners) return "TAGGER WINS - everyone is frozen";
  return "RUNNERS WIN - somebody stayed thawed";
}
std::string FreezeTagMode::statusText(const std::vector<Participant>& ps) const {
  int frozen = 0, thawed = 0;
  for(const auto& p : ps){
    if(!p.active() || p.isTagger) continue;
    if(p.state == PlayerState::Frozen) ++frozen; else ++thawed;
  }
  char buf[128];
  snprintf(buf, sizeof(buf), "FROZEN %d   THAWED %d", frozen, thawed);
  return buf;
}

// ---------------------------------------------------------------- Last standing
void LastStandingMode::start(std::vector<Participant>& ps, float now){
  (void)now;
  clearRoles(ps);
  int t = pickFirstActive(ps);
  for(auto& p : ps) if(p.id == t){ p.isTagger = true; p.state = PlayerState::Tagged; }
}
void LastStandingMode::onTag(std::vector<Participant>& ps, int fromId, int toId, float now){
  (void)fromId; (void)now;
  Participant* to = byId(ps, toId);
  if(!to) return;
  to->state = PlayerState::Eliminated;
}
bool LastStandingMode::isOver(const std::vector<Participant>& ps, float elapsed) const {
  int survivors = 0;
  for(const auto& p : ps) if(p.active() && !p.isTagger) ++survivors;
  return survivors <= 1 || elapsed >= roundSeconds();
}
std::string LastStandingMode::winnerText(const std::vector<Participant>& ps) const {
  int survivors = 0; std::string who;
  for(const auto& p : ps) if(p.active() && !p.isTagger){ ++survivors; who = p.name; }
  if(survivors == 1) return "WINNER: " + who + " is the last one standing";
  if(survivors == 0) return "TAGGER WINS - everyone was eliminated";
  return "TIME UP - survivors win";
}
std::string LastStandingMode::statusText(const std::vector<Participant>& ps) const {
  int alive = 0, out = 0;
  for(const auto& p : ps){
    if(!p.active()) { ++out; continue; }
    if(!p.isTagger) ++alive;
  }
  char buf[128];
  snprintf(buf, sizeof(buf), "SURVIVORS %d   ELIMINATED %d", alive, out);
  return buf;
}

// ---------------------------------------------------------------- RoundManager
static const char* kBotNames[] = {"BOT ONE","BOT TWO","BOT THREE","BOT FOUR","BOT FIVE","BOT SIX","BOT SEVEN"};
static const Vec3 kBotColors[] = {
  {0.95f,0.55f,0.15f},{0.25f,0.75f,0.35f},{0.95f,0.85f,0.20f},
  {0.65f,0.30f,0.80f},{0.15f,0.80f,0.85f},{0.95f,0.40f,0.65f},{0.88f,0.88f,0.90f}
};

Vec3 findFreeSpot(const CollisionWorld& world, Vec3 want, float radius, float height){
  if(!world.capsuleOverlaps(want, radius, height)) return want;
  for(float lift = 0.1f; lift <= 24.0f; lift += 0.1f){
    Vec3 p(want.x, want.y + lift, want.z);
    if(!world.capsuleOverlaps(p, radius, height)) return p;
  }
  // deep inside a large block: look outward in a ring as well as up
  for(float r = 1.0f; r <= 12.0f; r += 1.0f){
    for(int a = 0; a < 8; ++a){
      float ang = (float)a * (PI/4.0f);
      for(float lift = 0.2f; lift <= 6.0f; lift += 0.4f){
        Vec3 p(want.x + std::sin(ang)*r, want.y + lift, want.z + std::cos(ang)*r);
        if(!world.capsuleOverlaps(p, radius, height)) return p;
      }
    }
  }
  return want;
}

void RoundManager::setup(const CollisionWorld& world, int modeIndex, int botCount, Vec3 spawn, float spawnYaw){
  this->world = &world;
  cfg_.modeIndex = modeIndex;
  cfg_.botCount = std::min(botCount, cfg_.maxBots);
  spawn_ = spawn;
  spawnYaw_ = spawnYaw;
  buildParticipants(spawn, spawnYaw);
  startRound(modeIndex);
}

std::string RoundManager::nameFor(int id) const {
  for(const auto& p : players_) if(p.id == id) return p.name;
  return "?";
}

void RoundManager::buildParticipants(Vec3 spawn, float spawnYaw){
  players_.clear();
  Participant local;
  local.id = 0; local.isBot = false; local.isLocal = true;
  local.name = "YOU"; local.shirt = Vec3(0.18f, 0.42f, 0.90f);
  local.spawn = world ? findFreeSpot(*world, spawn, 0.34f, 1.80f) : spawn; local.spawnYaw = spawnYaw;
  players_.push_back(local);

  const Vec3 ring[] = {
    {3.0f,0,-3.0f},{-3.0f,0,-3.0f},{3.0f,0,3.0f},{-3.0f,0,3.0f},
    {6.0f,0,0.0f},{-6.0f,0,0.0f},{0.0f,0,5.5f}
  };
  nextId_ = 1;
  for(int i=0;i<cfg_.botCount;++i){
    Participant b;
    b.id = nextId_++; b.isBot = true; b.isLocal = false;
    b.name = kBotNames[i % 7];
    b.shirt = kBotColors[i % 7];
    Vec3 off = ring[i % 7];
    Vec3 want(spawn.x + off.x, spawn.y, spawn.z + off.z);
    b.spawn = world ? findFreeSpot(*world, want, 0.34f, 1.80f) : want;
    b.spawnYaw = spawnYaw;
    players_.push_back(b);
  }
}

void RoundManager::startRound(int modeIndex){
  cfg_.modeIndex = modeIndex;
  switch(modeIndex){
    case 1: mode_.reset(new InfectionMode()); break;
    case 2: mode_.reset(new FreezeTagMode()); break;
    case 3: mode_.reset(new LastStandingMode()); break;
    default: mode_.reset(new ClassicTagMode()); break;
  }
  tags_.reset();
  tagCount_ = 0;
  lastTagFrom_ = lastTagTo_ = -1;
  lastTagAge_ = 100.0f;
  lastTagReason_ = "";
  elapsed_ = 0.0f;
  clock_ = 0.0f;
  results_ = MatchResults();
  for(auto& p : players_){
    p.move.spawn(p.spawn);
    p.move.cfg = players_[0].move.cfg;   // same tuning for everyone
    p.move.spawn(p.spawn);
    p.walkPhase = 0.0f;
    p.baseGroundSpeed = p.move.cfg.maximumGroundSpeed;
    p.baseAirSpeed = p.move.cfg.maximumAirSpeed;
    p.aiTimer = 0.0f;
    p.aiTarget = -1;
    p.aiJump = false;
  }
  mode_->start(players_, 0.0f);
  phase_ = RoundPhase::Countdown;
  countdown_ = 3.0f;
  logLine("[match] round start: %s with %d players", mode_->name(), (int)players_.size());
}

void RoundManager::restart(){ startRound(cfg_.modeIndex); }

void RoundManager::forceEndRound(){ if(phase_ == RoundPhase::Playing) finishRound(); }

void RoundManager::addBot(){
  if((int)players_.size() > cfg_.maxBots) return;
  Participant b;
  b.id = nextId_++;
  b.isBot = true;
  b.name = kBotNames[(b.id-1) % 7];
  b.shirt = kBotColors[(b.id-1) % 7];
  Vec3 off(2.5f * (float)((b.id % 5) - 2), 0, 2.5f * (float)((b.id % 3) - 1));
  Vec3 want(spawn_.x + off.x, spawn_.y, spawn_.z + off.z);
  b.spawn = world ? findFreeSpot(*world, want, 0.34f, 1.80f) : want;
  b.spawnYaw = spawnYaw_;
  b.move.cfg = players_[0].move.cfg;
  b.move.spawn(b.spawn);
  players_.push_back(b);
  logLine("[match] bot added: %s (%d players)", b.name.c_str(), (int)players_.size());
}

void RoundManager::removeBot(){
  if(players_.size() <= 2) return;
  players_.pop_back();
  logLine("[match] bot removed (%d players)", (int)players_.size());
}

float RoundManager::timeLeft() const {
  if(displayTimeLeft_ >= 0.0f) return displayTimeLeft_;
  if(!mode_) return 0.0f;
  return std::max(0.0f, mode_->roundSeconds() - elapsed_);
}

void RoundManager::updateBot(Participant& b, float dt){
  if(!world) return;
  const CollisionWorld& w = *world;
  b.aiTimer -= dt;
  if(b.aiTimer <= 0.0f){
    b.aiTimer = 1.0f/15.0f;      // decisions at 15 Hz: cheap on a Core 2 Duo
    // choose a target
    int best = -1; float bestD = 1e9f;
    bool hunter = mode_->canTagFrom(b);
    for(auto& o : players_){
      if(o.id == b.id || !o.active()) continue;
      float d = (o.move.pos - b.move.pos).len();
      bool want = false;
      if(hunter) want = mode_->canBeTagged(o);
      else if(o.state == PlayerState::Frozen && b.state == PlayerState::NotTagged && !b.isTagger) want = true;  // rescue
      else want = o.isTagger || (o.infected && b.state == PlayerState::NotTagged);
      if(want && d < bestD){ bestD = d; best = o.id; }
    }
    b.aiTarget = best;
    // Sprinting whenever the target was far away is what scattered the bots to the edge of the
    // course, out of sight. A hunter sprints to close a gap. A runner only runs when the tagger
    // is actually near, and then a little slower than a sprinting player so a chase can close;
    // the rest of the time it drifts around the middle of the arena where it can be seen.
    bool near = bestD < 12.0f;
    b.aiFlee = !hunter && best >= 0 && near;
    b.aiSprint = hunter ? (bestD > 6.0f) : (near && best >= 0);
    b.speedScale = hunter ? 1.0f : (near ? 0.88f : 0.72f);
    // jump when something blocks the way
    b.aiJump = false;
    Vec3 fwd(std::sin(b.aiYaw),0,std::cos(b.aiYaw));
    RayHit hit;
    if(b.move.grounded && w.raycast(Vec3(b.move.pos.x, b.move.pos.y+0.5f, b.move.pos.z), fwd, 1.1f, hit)){
      if(hit.normal.y < 0.6f) b.aiJump = true;
    }
  }
  float desiredYaw = b.aiYaw;
  if(b.aiTarget >= 0){
    for(auto& o : players_){
      if(o.id != b.aiTarget) continue;
      Vec3 d = o.move.pos - b.move.pos;
      bool hunter = mode_->canTagFrom(b);
      if(hunter) desiredYaw = std::atan2(d.x, d.z);
      else if(b.aiFlee) desiredYaw = std::atan2(-d.x, -d.z) + std::sin(clock_*1.7f + (float)b.id)*0.55f;   // weave while fleeing
      else {
        // drift around the middle of the course, in view, waiting to be chased
        float a = clock_ * 0.25f + (float)b.id * 1.7f;
        Vec3 goal(std::sin(a) * 7.0f, 0.0f, std::cos(a) * 7.0f);
        Vec3 g = goal - b.move.pos;
        desiredYaw = std::atan2(g.x, g.z);
      }
      break;
    }
  }
  // keep bots inside the course
  float r = std::sqrt(b.move.pos.x*b.move.pos.x + b.move.pos.z*b.move.pos.z);
  if(r > 18.0f) desiredYaw = std::atan2(-b.move.pos.x, -b.move.pos.z);   // stay in the arena, in view
  // turn toward it at a limited rate
  float delta = desiredYaw - b.aiYaw;
  while(delta > PI) delta -= 2.0f*PI;
  while(delta < -PI) delta += 2.0f*PI;
  float maxTurn = 6.0f * dt;
  if(delta > maxTurn) delta = maxTurn;
  if(delta < -maxTurn) delta = -maxTurn;
  b.aiYaw += delta;
}

void RoundManager::runTagPass(float now){
  for(auto& from : players_){
    if(!from.active()) continue;
    if(!mode_->canTagFrom(from)) continue;
    // nearest valid target inside the tag radius
    int bestId = -1; float bestD = 1e9f;
    for(auto& to : players_){
      if(to.id == from.id || !to.active()) continue;
      if(!mode_->canBeTagged(to)) continue;
      float d = (from.move.pos - to.move.pos).len();
      if(d < bestD){ bestD = d; bestId = to.id; }
    }
    if(bestId < 0) continue;
    Participant* to = byId(players_, bestId);
    if(!to) continue;
    TagContext ctx;
    ctx.fromId = from.id;
    ctx.toId = to->id;
    ctx.distance = bestD;
    ctx.now = now;
    ctx.fromIsTagger = mode_->canTagFrom(from);
    ctx.fromActive = from.active() && from.state != PlayerState::Frozen;
    ctx.toTaggable = mode_->canBeTagged(*to);
    TagDecision d = tags_.validate(ctx);
    lastTagReason_ = d.reason;
    if(!d.accepted) continue;
    tags_.commit(from.id, to->id, now);
    mode_->onTag(players_, from.id, to->id, now);
    from.tagsMade++;
    to->timesTagged++;
    tagCount_++;
    lastTagFrom_ = from.id;
    lastTagTo_ = to->id;
    lastTagAge_ = 0.0f;
    lastTagDistance_ = bestD;
    logLine("[tag] %s -> %s at %.2f m (%.1fs)", from.name.c_str(), to->name.c_str(), (double)bestD, (double)now);
  }
}

void RoundManager::finishRound(){
  phase_ = RoundPhase::Results;
  resultsTimer_ = 0.0f;
  results_ = MatchResults();
  results_.winner = mode_->winnerText(players_);
  results_.duration = elapsed_;
  results_.tagCount = tagCount_;

  // placement: survivors first by state, then by tags made
  std::vector<const Participant*> order;
  for(const auto& p : players_) order.push_back(&p);
  std::sort(order.begin(), order.end(), [](const Participant* a, const Participant* b){
    auto rank=[&](const Participant* p){
      switch(p->state){
        case PlayerState::NotTagged: return 0;
        case PlayerState::Tagged: return 1;
        case PlayerState::Frozen: return 2;
        case PlayerState::Spectating: return 3;
        case PlayerState::Eliminated: return 4;
      }
      return 5;
    };
    if(rank(a) != rank(b)) return rank(a) < rank(b);
    if(a->tagsMade != b->tagsMade) return a->tagsMade > b->tagsMade;
    return a->timesTagged < b->timesTagged;
  });
  int place = 1;
  char line[256];
  for(const Participant* p : order){
    snprintf(line, sizeof(line), "%d. %-12s tags %d   tagged %d   %s",
             place, p->name.c_str(), p->tagsMade, p->timesTagged, playerStateName(p->state));
    results_.lines.push_back(line);
    ++place;
  }
  logLine("[match] round over: %s", results_.winner.c_str());
}

void RoundManager::update(float dt, const InputState& localInput){
  if(players_.empty() || !mode_) return;
  clock_ += dt;
  lastTagAge_ += dt;

  if(phase_ == RoundPhase::Countdown){
    countdown_ -= dt;
    if(countdown_ <= 0.0f){ phase_ = RoundPhase::Playing; elapsed_ = 0.0f; }
    return;
  }
  if(phase_ == RoundPhase::Results){
    resultsTimer_ += dt;
    return;
  }
  if(phase_ != RoundPhase::Playing) return;

  elapsed_ += dt;

  // ---- inputs and movement ----
  for(auto& p : players_){
    if(!p.active()) continue;
    // the chaser gets a small speed edge: with identical speeds a runner can never be caught
    float boost = (mode_->canTagFrom(p) ? 1.12f : 1.0f) * p.speedScale;
    p.move.cfg.maximumGroundSpeed = p.baseGroundSpeed * boost;
    p.move.cfg.maximumAirSpeed = p.baseAirSpeed * boost;
    InputState in;
    if(p.isLocal){
      in = localInput;
    } else if(p.isRemote){
      in = remoteInputFor(p.id);      // the client's latest input, with edges derived here
    } else {
      updateBot(p, dt);
      in.yaw = p.aiYaw;
      in.forward = 1.0f;
      in.sprint = p.aiSprint;
      in.jumpHeld = p.aiJump;
      if(p.state == PlayerState::Frozen){ in.forward = 0.0f; in.sprint = false; in.jumpHeld = false; }
    }
    if(p.state == PlayerState::Frozen){
      // frozen players cannot move
      p.move.vel = Vec3(0, p.move.vel.y, 0);
      p.move.step(in, *world, dt);
      continue;
    }
    p.move.step(in, *world, dt);
    p.walkPhase += p.move.tel.speedH * dt * 2.2f;
  }

  // ---- mode rules (rescue, timers) ----
  mode_->update(players_, clock_, dt, *world);

  // ---- tags ----
  runTagPass(clock_);

  // ---- round end ----
  if(mode_->isOver(players_, elapsed_)) finishRound();
}


// ---------------------------------------------------------------- multiplayer
Participant* RoundManager::findParticipant(int id){
  for(auto& p : players_) if(p.id == id) return &p;
  return nullptr;
}

int RoundManager::addRemotePlayer(const std::string& name, int shirtIndex){
  if((int)players_.size() >= 10) return -1;
  Participant p;
  p.id = nextId_++;
  p.isBot = false;
  p.isLocal = false;
  p.isRemote = true;
  p.name = name.empty() ? std::string("PLAYER") : name;
  p.shirt = net::shirtForIndex(shirtIndex);
  const Vec3 ring[] = {{3.0f,0,-3.0f},{-3.0f,0,-3.0f},{3.0f,0,3.0f},{-3.0f,0,3.0f},
                       {6.0f,0,0.0f},{-6.0f,0,0.0f},{0.0f,0,5.5f},{0.0f,0,-5.5f},{7.0f,0,7.0f},{-7.0f,0,-7.0f}};
  Vec3 off = ring[(int)(p.id) % 10];
  p.spawn = Vec3(spawn_.x + off.x, spawn_.y, spawn_.z + off.z);
  p.spawnYaw = spawnYaw_;
  p.move.cfg = players_.empty() ? p.move.cfg : players_[0].move.cfg;
  p.move.spawn(p.spawn);
  p.baseGroundSpeed = p.move.cfg.maximumGroundSpeed;
  p.baseAirSpeed = p.move.cfg.maximumAirSpeed;
  // a late joiner starts where the mode puts everyone else, not as the tagger
  if(mode_) mode_->start(players_, clock_);
  players_.push_back(p);
  logLine("[match] remote player %s joined as id %d (%d players)", p.name.c_str(), p.id, (int)players_.size());
  return p.id;
}

// Same as addRemotePlayer but keeps the id the lobby gave this player, so the id a client was
// told at join time is the id it owns in the match.
int RoundManager::addRemotePlayerWithId(int id, const std::string& name, int shirtIndex){
  if((int)players_.size() >= 10) return -1;
  Participant p;
  p.id = id;
  p.isRemote = true;
  p.name = name.empty() ? std::string("PLAYER") : name;
  p.shirt = net::shirtForIndex(shirtIndex);
  const Vec3 ring[] = {{3.0f,0,-3.0f},{-3.0f,0,-3.0f},{3.0f,0,3.0f},{-3.0f,0,3.0f},
                       {6.0f,0,0.0f},{-6.0f,0,0.0f},{0.0f,0,5.5f},{0.0f,0,-5.5f},{7.0f,0,7.0f},{-7.0f,0,-7.0f}};
  Vec3 off = ring[id % 10];
  p.spawn = Vec3(spawn_.x + off.x, spawn_.y, spawn_.z + off.z);
  p.spawnYaw = spawnYaw_;
  if(!players_.empty()) p.move.cfg = players_[0].move.cfg;
  p.move.spawn(p.spawn);
  p.baseGroundSpeed = p.move.cfg.maximumGroundSpeed;
  p.baseAirSpeed = p.move.cfg.maximumAirSpeed;
  if(mode_) mode_->start(players_, clock_);
  players_.push_back(p);
  if(id >= nextId_) nextId_ = id + 1;
  logLine("[match] remote player %s joined as id %d (%d players)", p.name.c_str(), p.id, (int)players_.size());
  return p.id;
}

void RoundManager::removeRemotePlayer(int id){
  for(size_t i=0;i<players_.size();++i){
    if(players_[i].id == id && players_[i].isRemote){
      logLine("[match] remote player %s left (%d players)", players_[i].name.c_str(), (int)players_.size()-1);
      players_.erase(players_.begin() + (long)i);
      break;
    }
  }
  for(size_t i=0;i<remoteIn_.size();++i) if(remoteIn_[i].first == id){ remoteIn_.erase(remoteIn_.begin()+(long)i); break; }
  for(size_t i=0;i<remotePrev_.size();++i) if(remotePrev_[i].first == id){ remotePrev_.erase(remotePrev_.begin()+(long)i); break; }
}

void RoundManager::setRemoteInput(int id, const InputState& in){
  for(auto& e : remoteIn_) if(e.first == id){ e.second = in; return; }
  remoteIn_.push_back(std::make_pair(id, in));
}

InputState RoundManager::remoteInputFor(int id){
  InputState prev;
  bool havePrev = false;
  for(const auto& e : remotePrev_) if(e.first == id){ prev = e.second; havePrev = true; break; }
  InputState cur;
  bool have = false;
  for(const auto& e : remoteIn_) if(e.first == id){ cur = e.second; have = true; break; }
  if(!have) return prev;                 // no input yet: hold still
  // the client sends held flags; the edges are derived here so a dropped packet cannot
  // turn into a double jump
  cur.jumpPressed   = cur.jumpHeld && (!havePrev || !prev.jumpHeld);
  cur.crouchPressed = cur.crouchHeld && (!havePrev || !prev.crouchHeld);
  cur.interactPressed = cur.interactHeld && (!havePrev || !prev.interactHeld);
  bool stored = false;
  for(auto& e : remotePrev_) if(e.first == id){ e.second = cur; stored = true; break; }
  if(!stored) remotePrev_.push_back(std::make_pair(id, cur));
  return cur;
}

void RoundManager::setDisplayMode(int modeIndex){
  switch(modeIndex){
    case 1: mode_.reset(new InfectionMode()); break;
    case 2: mode_.reset(new FreezeTagMode()); break;
    case 3: mode_.reset(new LastStandingMode()); break;
    default: mode_.reset(new ClassicTagMode()); break;
  }
  cfg_.modeIndex = modeIndex;
}

void RoundManager::setDisplayState(RoundPhase phase, float timeLeft, float elapsed){
  phase_ = phase;
  displayTimeLeft_ = timeLeft;
  elapsed_ = elapsed;
  if(mode_) countdown_ = (phase == RoundPhase::Countdown) ? timeLeft : countdown_;
}

void RoundManager::setDisplayResults(const MatchResults& r){
  results_ = r;
  phase_ = RoundPhase::Results;
}

void RoundManager::resetMirror(){
  players_.clear();
  mode_.reset();
  phase_ = RoundPhase::Idle;
  elapsed_ = 0.0f;
  tagCount_ = 0;
  results_ = MatchResults();
}

} // namespace tag
