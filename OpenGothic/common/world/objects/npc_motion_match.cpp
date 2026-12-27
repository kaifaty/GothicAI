#include "npc.h"

#include <Tempest/Log>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <string>

#include "graphics/mesh/motionmatch.h"
#include "graphics/mesh/xsoma_pose.h"
#include "physics/physics_handoff.h"
#include "settings.h"
#include "world/benchhooks.h"
#include "world/world.h"

using namespace Tempest;

namespace {

constexpr float Pi = 3.14159265358979323846f;
constexpr float kWalkSpeedCmS   = 150.f;
constexpr float kSneakSpeedCmS  = 135.f;
constexpr float kRunSpeedCmS    = 355.f;
constexpr float kSprintSpeedCmS = 440.f;
constexpr float kBackSpeedCmS   = 180.f;
constexpr float kStrafeWalkCmS  = 135.f;
constexpr float kStrafeRunCmS   = 230.f;

bool isMotionMatchFlagEnabled() {
  if(const char* env = std::getenv("OPENGOTHIC_MOTION_MATCHING"); env != nullptr && env[0] != '\0')
    return env[0] != '0';
  return Settings::physicsFlags().motionMatching;
  }

std::filesystem::path resolveLocoMatchPath() {
#if defined(_WIN32)
  if(const auto* configured = _wgetenv(L"OPENGOTHIC_PARKOUR_DIR"); configured != nullptr && configured[0] != L'\0')
    return std::filesystem::path(configured) / L"locomatch.parkourclips";
  if(const auto* home = _wgetenv(L"USERPROFILE"); home != nullptr && home[0] != L'\0')
    return std::filesystem::path(home) / L".local" / L"share" / L"gothic-ai" / L"parkour" / L"locomatch.parkourclips";
  return {};
#else
  if(const auto* configured = std::getenv("OPENGOTHIC_PARKOUR_DIR"); configured != nullptr && configured[0] != '\0')
    return std::filesystem::path(configured) / "locomatch.parkourclips";
  if(const auto* home = std::getenv("HOME"); home != nullptr && home[0] != '\0')
    return std::filesystem::path(home) / ".local" / "share" / "gothic-ai" / "parkour" / "locomatch.parkourclips";
  return {};
#endif
  }

const MotionMatchBank* acquireLocoMatchBank() {
  static std::mutex mutex;
  static bool attempted = false;
  static MotionMatchBank bank;

  std::lock_guard<std::mutex> lock(mutex);
  if(attempted)
    return bank.isLoaded() ? &bank : nullptr;
  attempted = true;

  const auto path = resolveLocoMatchPath();
  if(path.empty()) {
    Log::i("[motionmatch] disabled: could not resolve locomatch.parkourclips path");
    return nullptr;
    }

  std::error_code ec;
  if(!std::filesystem::is_regular_file(path, ec)) {
    Log::i("[motionmatch] bank missing, falling back to Layer 2B: ", path.string());
    return nullptr;
    }

  if(!bank.load(path)) {
    Log::e("[motionmatch] failed to load bank (falling back to Layer 2B): ", path.string());
    bank.clear();
    return nullptr;
    }

  Log::i("[motionmatch] loaded ", bank.clipCount(), " clips (", bank.frameCount(),
         " frames @ ", int(std::round(bank.fps())), " fps) from ", path.string());
  return &bank;
  }

} // namespace

struct Npc::MotionMatchState final {
  MotionMatcher                matcher;
  MotionMatcher::StepResult    lastStep;
  bool                         active             = false;
  bool                         bankUnavailable    = false;

  float                        wishFwd            = 0.f;
  float                        wishStrafe         = 0.f;
  bool                         wishWalk           = false;
  bool                         wishSneak          = false;
  bool                         wishSprint         = false;
  bool                         wishMoving         = false;
  bool                         prevMoving         = false;
  bool                         prevStrafing       = false;
  bool                         prevWalkOrSneak    = false;
  float                        wishYawRateRadS    = 0.f;
  float                        smoothVelXCmS      = 0.f;
  float                        smoothVelZCmS      = 0.f;
  float                        smoothYawRateRadS  = 0.f;
  float                        moveEndedSinceS    = 1.f;
  Tempest::Vec3                currentLocalVelCmS{};

  uint64_t                     lastStepTick       = 0;
  uint64_t                     lastQueryTick      = 0;
  uint64_t                     nextLogTick        = 0;

  uint64_t                     queryCount         = 0;
  double                       querySumUs         = 0.0;
  double                       queryMaxUs         = 0.0;
  std::array<double, 256>      recentUs{};
  size_t                       recentCount        = 0;
  size_t                       recentHead         = 0;

  void recordStats(double us, uint64_t nowTick, const char* clipName) {
    if(!(us > 0.0) || !std::isfinite(us))
      return;
    ++queryCount;
    querySumUs += us;
    queryMaxUs = std::max(queryMaxUs, us);
    recentUs[recentHead] = us;
    recentHead = (recentHead + 1) % recentUs.size();
    recentCount = std::min(recentCount + 1, recentUs.size());

    if(nextLogTick == 0)
      nextLogTick = nowTick + 2000;
    if(nowTick >= nextLogTick && queryCount > 0) {
      logSummary("periodic", clipName);
      nextLogTick = nowTick + 3000;
      }
    }

  void logSummary(const char* tag, const char* clipName) const {
    if(queryCount == 0)
      return;
    std::array<double, 256> sorted{};
    std::copy_n(recentUs.data(), recentCount, sorted.data());
    std::sort(sorted.data(), sorted.data() + recentCount);
    const size_t p95Idx = recentCount > 0 ? std::min(recentCount - 1, (recentCount * 95) / 100) : 0;
    const double avgUs = querySumUs / double(queryCount);
    const double p95Us = recentCount > 0 ? sorted[p95Idx] : avgUs;
    Log::i("[motionmatch] ", tag, " queries=", queryCount,
           " avg_us=", int(std::round(avgUs)),
           " p95_us=", int(std::round(p95Us)),
           " max_us=", int(std::round(queryMaxUs)),
           " clip=", (clipName != nullptr ? clipName : "none"));
    }

  MotionMatchQuery buildQuery(float dtSec) {
    MotionMatchQuery q;
    const float len = std::hypot(wishStrafe, wishFwd);
    const bool strafing = (std::abs(wishStrafe) > 0.35f && std::abs(wishFwd) < 0.35f);

    float targetSpeed = 0.f;
    if(len > 0.05f) {
      if(strafing)
        targetSpeed = (wishWalk || wishSneak) ? kStrafeWalkCmS : kStrafeRunCmS;
      else if(wishFwd < -0.2f && !wishSprint)
        targetSpeed = wishWalk ? kWalkSpeedCmS : kBackSpeedCmS;
      else if(wishSneak)
        targetSpeed = kSneakSpeedCmS;
      else if(wishWalk)
        targetSpeed = kWalkSpeedCmS;
      else if(wishSprint)
        targetSpeed = kSprintSpeedCmS;
      else
        targetSpeed = kRunSpeedCmS;
      moveEndedSinceS = 0.f;
      } else {
      moveEndedSinceS = std::min(moveEndedSinceS + std::max(dtSec, 0.f), 5.f);
      }

    const float targetVx = (len > 0.05f) ? (wishStrafe / len) * targetSpeed : 0.f;
    const float targetVz = (len > 0.05f) ? (wishFwd    / len) * targetSpeed : 0.f;
    const float velAlpha = (dtSec > 0.f) ? (1.f - std::exp(-dtSec / 0.06f)) : 1.f;
    const float yawAlpha = (dtSec > 0.f) ? (1.f - std::exp(-dtSec / 0.07f)) : 1.f;
    smoothVelXCmS     += (targetVx - smoothVelXCmS) * velAlpha;
    smoothVelZCmS     += (targetVz - smoothVelZCmS) * velAlpha;
    smoothYawRateRadS += (wishYawRateRadS - smoothYawRateRadS) * yawAlpha;

    const bool moving  = (len > 0.05f);
    const bool turning = (std::abs(smoothYawRateRadS) > 0.25f);

    q.desiredVelCmS      = Vec2(targetVx, targetVz);
    q.desiredYawRateRadS = smoothYawRateRadS;
    q.searchIntervalS    = 0.10f;
    q.sameClipBonus      = 0.25f;
    q.trajPosWeight      = 2.2f;
    q.trajDirWeight      = 1.6f;
    q.velWeight          = 1.5f;
    q.footPosWeight      = 0.85f;
    q.footVelWeight      = 0.65f;
    q.forbiddenFlags     = MotionMatchBank::Recover | MotionMatchBank::Traversal;

    if(!moving && !turning) {
      q.forbiddenFlags |= MotionMatchBank::Turn;
      if(moveEndedSinceS < 0.35f)
        q.requiredAnyFlags = MotionMatchBank::Idle | MotionMatchBank::Stop;
      else
        q.requiredAnyFlags = MotionMatchBank::Idle;
      }
    else {
      if(moving)
        q.forbiddenFlags |= MotionMatchBank::Idle;
      if(strafing && !turning)
        q.requiredAnyFlags = MotionMatchBank::Strafe;
      if(wishWalk || wishSneak)
        q.forbiddenFlags |= MotionMatchBank::Run;
      }

    static constexpr float kHorizons[3] = {0.20f, 0.40f, 0.60f};
    const float w = (strafing || !moving) ? 0.f : smoothYawRateRadS;
    for(size_t i = 0; i < 3; ++i) {
      const float t = kHorizons[i];
      const float ang = std::clamp((turning && !strafing ? smoothYawRateRadS : w) * t, -Pi, Pi);
      const float s = std::sin(ang);
      const float c = std::cos(ang);
      q.futureDir[i] = Vec2(s, c);

      if(std::abs(w) < 0.05f) {
        q.futurePosCm[i] = Vec2(targetVx * t, targetVz * t);
        } else {
        // Constant-turn-rate circular arc trajectory for local velocity (targetVx, targetVz).
        const float midAng = 0.5f * ang;
        const float ms = std::sin(midAng);
        const float mc = std::cos(midAng);
        const float speed = std::hypot(targetVx, targetVz);
        const float fwdArc = (moving ? speed : 0.f) * t;
        q.futurePosCm[i] = Vec2(ms * fwdArc, mc * fwdArc);
        }
      }
    return q;
    }

  const char* currentClipName() const {
    if(lastStep.clipIndex >= 0 && matcher.bank() != nullptr)
      return matcher.bank()->clip(size_t(lastStep.clipIndex)).name.c_str();
    return nullptr;
    }
  };

void Npc::MotionMatchDeleter::operator()(MotionMatchState* p) const {
  if(p != nullptr && p->queryCount > 0)
    p->logSummary("exit", p->currentClipName());
  delete p;
  }

bool Npc::isMotionMatchEnabled() const {
  return isPlayer() && isMotionMatchFlagEnabled();
  }

bool Npc::isMotionMatchActive() const {
  return motionMatch && motionMatch->active &&
         visual.xsomaPose() != nullptr && visual.xsomaPose()->isActive();
  }

bool Npc::isFreeLocomotionForMotionMatch() const {
  if(!isPlayer() || !isMotionMatchFlagEnabled())
    return false;
  if(isDown() || ragdoll != nullptr || isParkourSkillpacksActive())
    return false;
  if(mvAlgo.isTraversalActive() || interactive() != nullptr)
    return false;
  if(weaponState() != WeaponState::NoWeapon || isAttackAnim() || isTalk() || isUsingTorch())
    return false;
  if(visual.pose().isUsingItemInHand() || isCasting() || isMeleeDodging() || isMeleeCharging())
    return false;
  if(mvAlgo.isSwim() || mvAlgo.isDive() || mvAlgo.isInAir() || mvAlgo.isFalling() ||
     mvAlgo.isSlide() || mvAlgo.isClimb() || isJump() || isJumpUp())
    return false;
  if(motionMatch && motionMatch->bankUnavailable)
    return false;

  const auto bs = bodyStateMasked() & BS_MAX;
  return bs == BS_NONE ||
         bs == (BS_WALK   & BS_MAX) ||
         bs == (BS_SNEAK  & BS_MAX) ||
         bs == BS_RUN ||
         bs == BS_SPRINT;
  }

void Npc::deactivateMotionMatch(bool immediate) {
  if(!motionMatch || !motionMatch->active) {
    if(immediate && visual.xsomaPose() != nullptr && visual.xsomaPose()->isActive())
      visual.xsomaPose()->beginReturnToLayer2B(owner.tickCount(), true);
    return;
    }
  motionMatch->logSummary("deactivate", motionMatch->currentClipName());
  motionMatch->active = false;
  motionMatch->currentLocalVelCmS = {};
  motionMatch->wishFwd = 0.f;
  motionMatch->wishStrafe = 0.f;
  motionMatch->wishMoving = false;
  motionMatch->wishYawRateRadS = 0.f;
  motionMatch->lastStep = {};
  if(auto* xp = visual.xsomaPose()) {
    if(immediate || !mvAlgo.isTraversalActive())
      xp->beginReturnToLayer2B(owner.tickCount(), immediate);
    }
  }

void Npc::applyMotionMatchControl(uint64_t dt, float forwardInput, float strafeInput,
                                  bool walkModeFlag, bool sneakModeFlag, bool sprintModeFlag,
                                  float turnYawDeltaRad) {
  if(!isFreeLocomotionForMotionMatch()) {
    deactivateMotionMatch(ragdoll != nullptr || isDown());
    return;
    }

  const Skeleton* xsomaSkel = visual.xsomaSkeleton();
  if(xsomaSkel == nullptr)
    return;

  if(!motionMatch)
    motionMatch.reset(new MotionMatchState());

  if(!motionMatch->matcher.isBound()) {
    const auto* bank = acquireLocoMatchBank();
    if(bank == nullptr || !motionMatch->matcher.bind(bank, *xsomaSkel)) {
      motionMatch->bankUnavailable = true;
      return;
      }
    }

  auto* xp = visual.ensureXsomaPose();
  if(xp == nullptr)
    return;

  const uint64_t nowTick = owner.tickCount();
  const float dtSec = float(dt) * 0.001f;

  motionMatch->wishFwd    = forwardInput;
  motionMatch->wishStrafe = strafeInput;
  motionMatch->wishWalk   = walkModeFlag;
  motionMatch->wishSneak  = sneakModeFlag;
  motionMatch->wishSprint = sprintModeFlag;
  const bool moving = (std::hypot(forwardInput, strafeInput) > 0.05f);
  const bool strafing = (std::abs(strafeInput) > 0.35f && std::abs(forwardInput) < 0.35f);
  const bool walkOrSneak = walkModeFlag || sneakModeFlag;
  const bool stateChanged = (moving != motionMatch->prevMoving) ||
                            (strafing != motionMatch->prevStrafing) ||
                            (walkOrSneak != motionMatch->prevWalkOrSneak);
  motionMatch->wishMoving      = moving;
  motionMatch->prevMoving      = moving;
  motionMatch->prevStrafing    = strafing;
  motionMatch->prevWalkOrSneak = walkOrSneak;
  motionMatch->wishYawRateRadS = (dtSec > 1e-4f) ? std::clamp(turnYawDeltaRad / dtSec, -4.5f, 4.5f) : 0.f;

  const bool activating = !motionMatch->active;
  if(activating) {
    size_t palCount = 0;
    const Matrix4x4* pal = visual.skinPalette(palCount);
    xp->beginFromWorldPalette(visual.transform(), pal, palCount, nowTick);
    motionMatch->matcher.reset();
    motionMatch->active = true;
    motionMatch->smoothVelXCmS = 0.f;
    motionMatch->smoothVelZCmS = 0.f;
    motionMatch->smoothYawRateRadS = 0.f;
    }

  if(motionMatch->lastStepTick != nowTick || activating || stateChanged) {
    const MotionMatchQuery query = motionMatch->buildQuery(dtSec);
    motionMatch->lastStep = motionMatch->matcher.step(dtSec, query, activating || stateChanged);
    motionMatch->lastStepTick = nowTick;

    if(motionMatch->lastStep.lastQueryUs > 0.0) {
      motionMatch->lastQueryTick = nowTick;
      motionMatch->recordStats(motionMatch->lastStep.lastQueryUs, nowTick, motionMatch->currentClipName());
      }

    if(motionMatch->lastStep.valid && dtSec > 1e-4f) {
      Vec3 vel = motionMatch->lastStep.rootDeltaCm * (1.f / dtSec);
      if(!motionMatch->wishMoving && vel.length() < 10.f)
        vel = {};
      motionMatch->currentLocalVelCmS = vel;
      } else {
      motionMatch->currentLocalVelCmS = {};
      }
    }
  }

bool Npc::updateMotionMatchVisual(uint64_t dt, bool force) {
  (void)force;
  if(updateTraversalXsomaVisual(owner.tickCount()))
    return true;
  if(!isFreeLocomotionForMotionMatch()) {
    if(motionMatch && motionMatch->active)
      deactivateMotionMatch(ragdoll != nullptr || isDown());
    return false;
    }

  const Skeleton* xsomaSkel = visual.xsomaSkeleton();
  if(xsomaSkel == nullptr)
    return false;

  if(!motionMatch)
    motionMatch.reset(new MotionMatchState());

  if(!motionMatch->matcher.isBound()) {
    const auto* bank = acquireLocoMatchBank();
    if(bank == nullptr || !motionMatch->matcher.bind(bank, *xsomaSkel)) {
      motionMatch->bankUnavailable = true;
      return false;
      }
    }

  auto* xp = visual.ensureXsomaPose();
  if(xp == nullptr)
    return false;

  const uint64_t nowTick = owner.tickCount();
  const float dtSec = float(dt) * 0.001f;
  const bool activating = !motionMatch->active;
  if(activating) {
    size_t palCount = 0;
    const Matrix4x4* pal = visual.skinPalette(palCount);
    xp->beginFromWorldPalette(visual.transform(), pal, palCount, nowTick);
    motionMatch->matcher.reset();
    motionMatch->active = true;
    }

  if(motionMatch->lastStepTick != nowTick || activating) {
    const MotionMatchQuery query = motionMatch->buildQuery(dtSec);
    motionMatch->lastStep = motionMatch->matcher.step(dtSec, query, activating);
    motionMatch->lastStepTick = nowTick;
    if(motionMatch->lastStep.lastQueryUs > 0.0)
      motionMatch->recordStats(motionMatch->lastStep.lastQueryUs, nowTick, motionMatch->currentClipName());
    if(motionMatch->lastStep.valid && dtSec > 1e-4f) {
      Vec3 vel = motionMatch->lastStep.rootDeltaCm * (1.f / dtSec);
      if(!motionMatch->wishMoving && vel.length() < 10.f)
        vel = {};
      motionMatch->currentLocalVelCmS = vel;
      } else {
      motionMatch->currentLocalVelCmS = {};
      }
    }

  if(!motionMatch->lastStep.valid) {
    deactivateMotionMatch(true);
    return false;
    }

  xp->evaluateMotionMatch(motionMatch->matcher, motionMatch->lastStep, nowTick, visual.transform());
  return true;
  }

Tempest::Vec3 Npc::motionMatchMoveDelta(uint64_t dt) const {
  if(!isMotionMatchActive() || dt == 0)
    return {};
  const float sec = float(dt) * 0.001f;
  return motionMatch->currentLocalVelCmS * sec;
  }

bool Npc::canHandoffPhysicsToMotionMatch() const {
  if(!isPlayer() || !isMotionMatchFlagEnabled())
    return false;
  if(motionMatch && motionMatch->bankUnavailable)
    return false;
  if(visual.xsomaSkeleton() == nullptr)
    return false;
  return acquireLocoMatchBank() != nullptr;
  }

bool Npc::handoffPhysicsToMotionMatch(const PhysicsHandoffState& handoff, float groundYCm) {
  if(!handoff.valid || !canHandoffPhysicsToMotionMatch())
    return false;
  const Skeleton* xsomaSkel = visual.xsomaSkeleton();
  if(xsomaSkel == nullptr)
    return false;

  if(!motionMatch)
    motionMatch.reset(new MotionMatchState());
  if(!motionMatch->matcher.isBound()) {
    const auto* bank = acquireLocoMatchBank();
    if(bank == nullptr || !motionMatch->matcher.bind(bank, *xsomaSkel)) {
      motionMatch->bankUnavailable = true;
      return false;
      }
    }

  auto* xp = visual.ensureXsomaPose();
  if(xp == nullptr)
    return false;

  const uint64_t nowTick = owner.tickCount();
  size_t palCount = 0;
  const Matrix4x4* pal = visual.skinPalette(palCount);
  xp->beginFromWorldPalette(visual.transform(), pal, palCount, nowTick);

  const auto loc = handoff.toActorLocal(groundYCm);
  const float pSpeed = std::hypot(loc.pelvisVelXZCmS.x, loc.pelvisVelXZCmS.y);

  MotionMatchQuery q;
  q.hasHandoffOverride  = true;
  q.handoffPelvisVelCmS = loc.pelvisVelXZCmS;
  q.handoffYawRateRadS  = 0.f;
  q.handoffFootPosCm[0] = loc.leftFootPosCm;
  q.handoffFootPosCm[1] = loc.rightFootPosCm;
  q.handoffFootVelCmS[0] = loc.leftFootVelCmS;
  q.handoffFootVelCmS[1] = loc.rightFootVelCmS;
  q.desiredVelCmS       = loc.pelvisVelXZCmS;
  q.desiredYawRateRadS  = 0.f;
  q.searchIntervalS     = 0.10f;
  q.sameClipBonus       = 0.f;
  q.trajPosWeight       = handoff.fromLying ? 1.0f : 2.0f;
  q.trajDirWeight       = 1.2f;
  q.velWeight           = 1.6f;
  q.footPosWeight       = 1.25f;
  q.footVelWeight       = 0.90f;
  q.forbiddenFlags      = MotionMatchBank::Traversal;

  static constexpr float kHorizons[3] = {0.20f, 0.40f, 0.60f};
  for(size_t i = 0; i < 3; ++i) {
    q.futurePosCm[i] = loc.pelvisVelXZCmS * kHorizons[i];
    q.futureDir[i]   = Vec2(0.f, 1.f);
    }

  if(handoff.fromLying) {
    q.requiredAnyFlags = MotionMatchBank::Recover | MotionMatchBank::Idle;
    xp->setPelvisFloorClamp(groundYCm + 42.f, groundYCm + 78.f, 0.18f, nowTick);
    } else {
    q.forbiddenFlags |= MotionMatchBank::Recover;
    if(pSpeed < 35.f)
      q.requiredAnyFlags = MotionMatchBank::Idle | MotionMatchBank::Stop;
    else
      q.forbiddenFlags |= MotionMatchBank::Idle;
    xp->clearPelvisFloorClamp();
    }

  motionMatch->matcher.reset();
  motionMatch->active            = true;
  motionMatch->smoothVelXCmS     = loc.pelvisVelXZCmS.x;
  motionMatch->smoothVelZCmS     = loc.pelvisVelXZCmS.y;
  motionMatch->smoothYawRateRadS = 0.f;
  motionMatch->lastStep          = motionMatch->matcher.step(1.f / 60.f, q, true);
  motionMatch->lastStepTick      = nowTick;

  if(!motionMatch->lastStep.valid) {
    deactivateMotionMatch(true);
    return false;
    }

  if(motionMatch->lastStep.lastQueryUs > 0.0)
    motionMatch->recordStats(motionMatch->lastStep.lastQueryUs, nowTick, motionMatch->currentClipName());

  motionMatch->currentLocalVelCmS = Vec3(loc.pelvisVelXZCmS.x, 0.f, loc.pelvisVelXZCmS.y);
  xp->evaluateMotionMatch(motionMatch->matcher, motionMatch->lastStep, nowTick, visual.transform());
  xp->flushSkeleton();

  const char* clipName = motionMatch->currentClipName();
  Log::i("[motionmatch] physics_handoff src=", (handoff.fromLying ? "pre_getup" : "push_recovery"),
         " vel_cm_s=", int(std::round(pSpeed)),
         " feet_grounded=", int(handoff.leftFootGrounded), "/", int(handoff.rightFootGrounded),
         " clip=", (clipName != nullptr ? clipName : "none"),
         " query_us=", int(std::round(motionMatch->lastStep.lastQueryUs)));
  if(Bench::isActive()) {
    const auto who = Bench::who(this);
    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "physics_handoff %.*s: src %s vel_cm_s %.1f clip %s query_us %.1f clamp %d",
                  int(who.size()), who.data(),
                  handoff.fromLying ? "pre_getup" : "push_recovery",
                  double(pSpeed),
                  clipName != nullptr ? clipName : "none",
                  motionMatch->lastStep.lastQueryUs,
                  int(xp->isPelvisFloorClampActive()));
    Bench::note(buf);
    }
  return true;
  }
