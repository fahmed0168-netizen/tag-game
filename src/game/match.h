#pragma once
#include "../core/math.h"
#include "../physics/world.h"
#include "../player/movement.h"
#include "../player/hands.h"
#include "tag_rules.h"
#include "../net/protocol.h"
#include <string>
#include <memory>
#include <vector>

namespace tag {

struct Participant {
  int id = 0;
  bool isBot = false;
  bool isLocal = false;
  bool isRemote = false;      // a human on another machine: its input arrives over the network
  std::string name = "PLAYER";
  Vec3 shirt{0.30f, 0.55f, 0.78f};
  MovementController move;
  PlayerState state = PlayerState::NotTagged;
  bool isTagger = false;
  bool infected = false;
  int tagsMade = 0;
  int timesTagged = 0;
  int rescues = 0;
  float frozenTimer = 0.0f;
  float rescueProgress = 0.0f;
  Vec3 spawn{0,0,0};
  float spawnYaw = 0.0f;
  float walkPhase = 0.0f;
  float baseGroundSpeed = 7.0f, baseAirSpeed = 8.5f;
  // bot AI (cheap: decisions at ~15 Hz)
  float aiTimer = 0.0f;
  float aiYaw = 0.0f;
  int aiTarget = -1;
  bool aiJump = false;
  bool aiSprint = false;

  float speedScale = 1.0f;
  bool aiFlee = false;     // AI speed trim: a fleeing runner is a little slower than a sprinting player
  bool active() const { return state != PlayerState::Spectating && state != PlayerState::Eliminated; }
  bool taggable() const { return state == PlayerState::NotTagged; }
};

enum class RoundPhase { Idle = 0, Countdown, Playing, Results };

class GameModeBase {
public:
  virtual ~GameModeBase() {}
  virtual const char* name() const = 0;
  virtual const char* blurb() const = 0;
  virtual float roundSeconds() const = 0;

  virtual void start(std::vector<Participant>& ps, float now) = 0;
  virtual void update(std::vector<Participant>& ps, float now, float dt, const CollisionWorld& world) = 0;
  // what the mode says about who may tag and who may be tagged
  virtual bool canTagFrom(const Participant& p) const = 0;
  virtual bool canBeTagged(const Participant& p) const = 0;
  virtual void onTag(std::vector<Participant>& ps, int fromId, int toId, float now) = 0;
  virtual bool isOver(const std::vector<Participant>& ps, float elapsed) const = 0;
  virtual std::string winnerText(const std::vector<Participant>& ps) const = 0;
  virtual std::string statusText(const std::vector<Participant>& ps) const = 0;
};

class ClassicTagMode : public GameModeBase {
public:
  const char* name() const override { return "CLASSIC TAG"; }
  const char* blurb() const override { return "one tagger, tag to pass it on, survive the clock"; }
  float roundSeconds() const override { return 90.0f; }
  void start(std::vector<Participant>& ps, float now) override;
  void update(std::vector<Participant>&, float, float, const CollisionWorld&) override {}
  bool canTagFrom(const Participant& p) const override { return p.isTagger && p.active(); }
  bool canBeTagged(const Participant& p) const override { return !p.isTagger && p.taggable(); }
  void onTag(std::vector<Participant>& ps, int fromId, int toId, float now) override;
  bool isOver(const std::vector<Participant>&, float elapsed) const override { return elapsed >= roundSeconds(); }
  std::string winnerText(const std::vector<Participant>& ps) const override;
  std::string statusText(const std::vector<Participant>& ps) const override;
};

class InfectionMode : public GameModeBase {
public:
  const char* name() const override { return "INFECTION"; }
  const char* blurb() const override { return "one infected, every tag spreads it, survivors win on the clock"; }
  float roundSeconds() const override { return 90.0f; }
  void start(std::vector<Participant>& ps, float now) override;
  void update(std::vector<Participant>&, float, float, const CollisionWorld&) override {}
  bool canTagFrom(const Participant& p) const override { return p.infected && p.active(); }
  bool canBeTagged(const Participant& p) const override { return !p.infected && p.taggable(); }
  void onTag(std::vector<Participant>& ps, int fromId, int toId, float now) override;
  bool isOver(const std::vector<Participant>& ps, float elapsed) const override;
  std::string winnerText(const std::vector<Participant>& ps) const override;
  std::string statusText(const std::vector<Participant>& ps) const override;
};

class FreezeTagMode : public GameModeBase {
public:
  const char* name() const override { return "FREEZE TAG"; }
  const char* blurb() const override { return "tagged players freeze, team mates thaw them by touching"; }
  float roundSeconds() const override { return 90.0f; }
  void start(std::vector<Participant>& ps, float now) override;
  void update(std::vector<Participant>& ps, float now, float dt, const CollisionWorld& world) override;
  bool canTagFrom(const Participant& p) const override { return p.isTagger && p.active(); }
  bool canBeTagged(const Participant& p) const override { return !p.isTagger && p.taggable(); }
  void onTag(std::vector<Participant>& ps, int fromId, int toId, float now) override;
  bool isOver(const std::vector<Participant>& ps, float elapsed) const override;
  std::string winnerText(const std::vector<Participant>& ps) const override;
  std::string statusText(const std::vector<Participant>& ps) const override;
  float rescueRadius = 1.6f;
  float rescueSeconds = 0.7f;
};

class LastStandingMode : public GameModeBase {
public:
  const char* name() const override { return "LAST PLAYER STANDING"; }
  const char* blurb() const override { return "the tagger hunts, each tag eliminates, the last survivor wins"; }
  float roundSeconds() const override { return 120.0f; }
  void start(std::vector<Participant>& ps, float now) override;
  void update(std::vector<Participant>&, float, float, const CollisionWorld&) override {}
  bool canTagFrom(const Participant& p) const override { return p.isTagger && p.active(); }
  bool canBeTagged(const Participant& p) const override { return !p.isTagger && p.taggable(); }
  void onTag(std::vector<Participant>& ps, int fromId, int toId, float now) override;
  bool isOver(const std::vector<Participant>& ps, float elapsed) const override;
  std::string winnerText(const std::vector<Participant>& ps) const override;
  std::string statusText(const std::vector<Participant>& ps) const override;
};

struct MatchConfig {
  int modeIndex = 0;
  int botCount = 5;
  int maxBots = 7;
};

struct MatchResults {
  std::string winner;
  float duration = 0.0f;
  int tagCount = 0;
  std::vector<std::string> lines;   // one per player, already ordered by placement
};

// Finds a spot near `want` where a standing body of this size fits: raises the point until the
// capsule is free, then returns it. A spawn point inside geometry is a player who cannot move.
Vec3 findFreeSpot(const CollisionWorld& world, Vec3 want, float radius, float height);

class RoundManager {
public:
  void setup(const CollisionWorld& world, int modeIndex, int botCount, Vec3 spawn, float spawnYaw);
  void startRound(int modeIndex);
  void restart();
  void update(float dt, const InputState& localInput);

  std::vector<Participant>& participants() { return players_; }
  const std::vector<Participant>& participants() const { return players_; }
  Participant* local() { return players_.empty() ? nullptr : &players_[0]; }
  GameModeBase* mode() { return mode_.get(); }
  RoundPhase phase() const { return phase_; }
  float timeLeft() const;
  float elapsed() const { return elapsed_; }
  const MatchResults& results() const { return results_; }
  const MatchConfig& config() const { return cfg_; }
  void addBot();
  void forceEndRound();   // test hook: finish the round now

  // ---- multiplayer ----
  // Remote humans are ordinary participants: the host simulates them from the input their
  // client sends, and every rule in phase 4 (tag radius, cooldowns, mode rules) applies to them
  // unchanged. That is what makes the tag authority server-side without a second copy of it.
  int addRemotePlayer(const std::string& name, int shirtIndex);
  int addRemotePlayerWithId(int id, const std::string& name, int shirtIndex);
  void removeRemotePlayer(int id);
  void setRemoteInput(int id, const InputState& in);
  Participant* findParticipant(int id);
  int playerCount() const { return (int)players_.size(); }

  // ---- display hooks (client mirror) ----
  void setDisplayState(RoundPhase phase, float timeLeft, float elapsed);
  void setDisplayMode(int modeIndex);
  void setDisplayResults(const MatchResults& r);
  void setDisplayTagCount(int n){ tagCount_ = n; }
  void resetMirror();
  void removeBot();
  int tagCount() const { return tagCount_; }
  int lastTagFrom() const { return lastTagFrom_; }
  int lastTagTo() const { return lastTagTo_; }
  float lastTagAge() const { return lastTagAge_; }
  float lastTagDistance() const { return lastTagDistance_; }
  const char* lastTagReason() const { return lastTagReason_; }
  const CollisionWorld* world = nullptr;

private:
  void buildParticipants(Vec3 spawn, float spawnYaw);
  void updateBot(Participant& b, float dt);
  InputState remoteInputFor(int id);
  void runTagPass(float now);
  void finishRound();
  std::string nameFor(int id) const;

  std::vector<Participant> players_;
  std::unique_ptr<GameModeBase> mode_;
  TagManager tags_;
  MatchConfig cfg_;
  RoundPhase phase_ = RoundPhase::Idle;
  float elapsed_ = 0.0f;
  float countdown_ = 0.0f;
  float resultsTimer_ = 0.0f;
  float clock_ = 0.0f;
  int tagCount_ = 0;
  int lastTagFrom_ = -1, lastTagTo_ = -1;
  float lastTagAge_ = 100.0f;
  float lastTagDistance_ = 0.0f;
  const char* lastTagReason_ = "";
  MatchResults results_;
  float displayTimeLeft_ = -1.0f;   // client mirror: the host's clock, not a local guess
  Vec3 spawn_{0,0.05f,-6};
  float spawnYaw_ = 0.0f;
  int nextId_ = 1;
  std::vector<std::pair<int, InputState>> remoteIn_;
  std::vector<std::pair<int, InputState>> remotePrev_;
};

} // namespace tag
