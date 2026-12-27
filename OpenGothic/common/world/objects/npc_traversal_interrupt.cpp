#include "npc.h"

#include <Tempest/Log>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>

#include "graphics/mesh/motionmatch.h"
#include "graphics/mesh/xsoma_pose.h"
#include "physics/ragdoll.h"
#include "settings.h"
#include "world/benchhooks.h"
#include "world/bullet.h"
#include "world/world.h"

using namespace Tempest;

namespace {

std::filesystem::path resolveTraversalBankPath() {
#if defined(_WIN32)
  if(const auto* configured = _wgetenv(L"OPENGOTHIC_PARKOUR_DIR"); configured != nullptr && configured[0] != L'\0')
    return std::filesystem::path(configured) / L"traversal_xsoma.parkourclips";
  if(const auto* home = _wgetenv(L"USERPROFILE"); home != nullptr && home[0] != L'\0')
    return std::filesystem::path(home) / L".local" / L"share" / L"gothic-ai" / L"parkour" / L"traversal_xsoma.parkourclips";
  return {};
#else
  if(const auto* configured = std::getenv("OPENGOTHIC_PARKOUR_DIR"); configured != nullptr && configured[0] != '\0')
    return std::filesystem::path(configured) / "traversal_xsoma.parkourclips";
  if(const auto* home = std::getenv("HOME"); home != nullptr && home[0] != '\0')
    return std::filesystem::path(home) / ".local" / "share" / "gothic-ai" / "parkour" / "traversal_xsoma.parkourclips";
  return {};
#endif
  }

const MotionMatchBank* acquireTraversalBank() {
  static std::mutex mutex;
  static bool attempted = false;
  static MotionMatchBank bank;

  std::lock_guard<std::mutex> lock(mutex);
  if(attempted)
    return bank.isLoaded() ? &bank : nullptr;
  attempted = true;

  const auto path = resolveTraversalBankPath();
  if(path.empty()) {
    Log::i("[traversal-xsoma] disabled: could not resolve traversal_xsoma.parkourclips path");
    return nullptr;
    }

  std::error_code ec;
  if(!std::filesystem::is_regular_file(path, ec)) {
    Log::i("[traversal-xsoma] bank missing, using AnimationSolver fallback: ", path.string());
    return nullptr;
    }

  if(!bank.load(path)) {
    Log::e("[traversal-xsoma] failed to load bank (using fallback): ", path.string());
    bank.clear();
    return nullptr;
    }

  Log::i("[traversal-xsoma] loaded ", bank.clipCount(), " clips (", bank.frameCount(),
         " frames @ ", int(std::round(bank.fps())), " fps) from ", path.string());
  return &bank;
  }

Vec3 flatUnitOrFallback(Vec3 v, Vec3 fallback) {
  v.y = 0.f;
  const float len = v.length();
  if(!std::isfinite(len) || len < 1.e-4f)
    return fallback;
  return v / len;
  }

} // namespace

struct Npc::TraversalXsomaState final {
  const MotionMatchBank*                              bank            = nullptr;
  uint64_t                                            bankCacheId     = 0;
  std::shared_ptr<const MotionMatchBank::SkeletonMap> skelMap;
  bool                                                bankUnavailable = false;
  bool                                                active          = false;
  bool                                                justStarted     = false;
  int32_t                                             clipIndex       = -1;
  std::string                                         clipName;
  std::array<asset::AnimationSample, XsomaPose::MaxBones> sampleBuf{};
  };

void Npc::TraversalXsomaDeleter::operator()(TraversalXsomaState* p) const {
  delete p;
  }

bool Npc::isInParkourTraversal() const {
  return mvAlgo.isTraversalActive() || bodyStateMasked() == BS_CLIMB;
  }

bool Npc::startTraversalXsomaClip(const char* clipName) {
  if(clipName == nullptr || clipName[0] == '\0')
    return false;
  const Skeleton* xsomaSkel = visual.xsomaSkeleton();
  if(xsomaSkel == nullptr)
    return false;

  if(!traversalXsoma)
    traversalXsoma.reset(new TraversalXsomaState());
  auto& st = *traversalXsoma;
  if(st.bankUnavailable)
    return false;

  if(st.bank == nullptr) {
    const auto* bank = acquireTraversalBank();
    if(bank == nullptr || !bank->isLoaded()) {
      st.bankUnavailable = true;
      return false;
      }
    const uint64_t bid = bank->cacheId();
    auto map = bank->bindSkeletonShared(*xsomaSkel);
    if(!map || !map->valid || !bank->isLoaded() || bank->cacheId() != bid) {
      st.bankUnavailable = true;
      return false;
      }
    st.bank        = bank;
    st.bankCacheId = bid;
    st.skelMap     = std::move(map);
    } else if(!st.bank->isLoaded() || st.bank->cacheId() != st.bankCacheId || !st.skelMap || !st.skelMap->valid) {
    st.bank            = nullptr;
    st.bankCacheId     = 0;
    st.skelMap.reset();
    st.bankUnavailable = true;
    return false;
    }

  const int32_t ci = st.bank->findClipByName(clipName);
  if(ci < 0)
    return false;

  auto* xp = visual.ensureXsomaPose();
  if(xp == nullptr)
    return false;

  const uint64_t nowTick = owner.tickCount();
  if(!xp->isActive()) {
    size_t palCount = 0;
    const Matrix4x4* pal = visual.skinPalette(palCount);
    xp->beginFromWorldPalette(visual.transform(), pal, palCount, nowTick);
    }

  // Pause Layer 2A MotionMatch cursor without tearing down XsomaPose so 2A -> 2C -> 2A stays
  // continuously on the 110-node X-SOMA skeleton via AnimBlend inertialization.
  if(motionMatch && isMotionMatchActive())
    deactivateMotionMatch(false);

  st.active      = true;
  st.justStarted = true;
  st.clipIndex   = ci;
  st.clipName    = clipName;
  Log::i("[traversal-xsoma] start clip=", clipName, " kind=", TraversalSignal::kindName(mvAlgo.traversalPlan().kind));
  return true;
  }

void Npc::stopTraversalXsomaClip(bool immediate) {
  if(!traversalXsoma || !traversalXsoma->active)
    return;
  traversalXsoma->active      = false;
  traversalXsoma->justStarted = false;
  traversalXsoma->clipIndex   = -1;
  traversalXsoma->clipName.clear();

  if(auto* xp = visual.xsomaPose(); xp != nullptr && xp->isActive()) {
    if(immediate) {
      xp->flushSkeleton();
      xp->syncShadowBasePose();
      xp->beginReturnToLayer2B(owner.tickCount(), true);
      } else if(!isMotionMatchEnabled()) {
      xp->beginReturnToLayer2B(owner.tickCount(), false);
      }
    // When motion_matching=1 and not immediate (normal traversal exit), leave XsomaPose active
    // so Layer 2A picks up on the next frame with quintic inertialization across all 110 joints.
    }
  }

bool Npc::updateTraversalXsomaVisual(uint64_t nowTick) {
  if(!traversalXsoma || !traversalXsoma->active)
    return false;
  if(!mvAlgo.isTraversalActive() || isDown() || ragdoll != nullptr) {
    stopTraversalXsomaClip(ragdoll != nullptr || isDown());
    return false;
    }

  auto* xp = visual.xsomaPose();
  auto& st = *traversalXsoma;
  if(xp == nullptr || !xp->isBound() || st.bank == nullptr || st.clipIndex < 0 ||
     !st.skelMap || !st.skelMap->valid || !st.bank->isLoaded() || st.bank->cacheId() != st.bankCacheId) {
    stopTraversalXsomaClip(true);
    return false;
    }

  const size_t n = std::min(xp->boneCount(), st.sampleBuf.size());
  const float u = std::clamp(mvAlgo.traversalPhase(), 0.f, 1.f);
  if(!st.bank->sampleClipAt(*st.skelMap, st.clipIndex, u, st.sampleBuf.data(), n)) {
    stopTraversalXsomaClip(true);
    return false;
    }

  const auto& c = st.bank->clip(size_t(st.clipIndex));
  const uint32_t lf = c.frameCount > 1 ? uint32_t(std::round(u * float(c.frameCount - 1))) : 0u;
  const size_t gf = size_t(c.startFrame) + std::min<size_t>(lf, c.frameCount > 0 ? c.frameCount - 1 : 0);
  const auto contacts = st.bank->footContacts(gf);

  xp->evaluateClipSamples(st.sampleBuf.data(), n, st.justStarted, nowTick, visual.transform(), contacts);
  st.justStarted = false;
  return true;
  }

bool Npc::interruptTraversalToRagdoll(Npc* attacker, const Bullet* b, int32_t splId,
                                      const Vec3* contactVelCmS, const Vec3* impulseNs) {
  if(!isHuman() || !Settings::physicsFlags().ragdoll ||
     isDead() || isDown() || isUnconscious() ||
     ragdoll != nullptr || isLiveRagdollFall() ||
     usesSimplifiedMovement())
    return false;
  if(!isInParkourTraversal())
    return false;

  const auto planKind = mvAlgo.isTraversalActive() ? mvAlgo.traversalPlan().kind : TraversalSignal::Kind::ClimbHigh;
  const float yaw = rotationRad();
  const Vec3 fwd(std::cos(yaw), 0.f, std::sin(yaw));

  // Derive knockback throw velocity from spell impulse, projectile velocity, melee contact, or attacker direction.
  Vec3 throwVelCmS = fwd * 120.f;
  if(impulseNs != nullptr && impulseNs->quadLength() > 1.e-4f) {
    const float massKg = std::max(30.f, physicsMass());
    throwVelCmS = (*impulseNs) * (100.f / massKg); // N*s / kg = m/s -> cm/s
    } else if(b != nullptr) {
    const Vec3 bDir = flatUnitOrFallback(b->direction(), fwd * -1.f);
    throwVelCmS = bDir * 310.f + Vec3(0.f, 80.f, 0.f);
    } else if(contactVelCmS != nullptr && contactVelCmS->quadLength() > 100.f) {
    const Vec3 cDir = flatUnitOrFallback(*contactVelCmS, fwd * -1.f);
    throwVelCmS = cDir * 290.f + Vec3(0.f, 75.f, 0.f);
    } else if(attacker != nullptr && attacker != this) {
    const Vec3 away = flatUnitOrFallback(position() - attacker->position(), fwd * -1.f);
    throwVelCmS = away * 280.f + Vec3(0.f, 75.f, 0.f);
    } else {
    throwVelCmS = fwd * -220.f + Vec3(0.f, 75.f, 0.f);
    }

  const float spd = throwVelCmS.length();
  if(!std::isfinite(spd) || spd < 150.f)
    throwVelCmS = flatUnitOrFallback(throwVelCmS, fwd * -1.f) * 240.f + Vec3(0.f, 70.f, 0.f);
  else if(spd > 650.f)
    throwVelCmS *= (650.f / spd);

  // Sync X-SOMA shadow pose to HUMANS.MDH BEFORE cancelling traversal so createRagdoll spawns
  // in the frame-exact mid-vault / mid-mantle / mid-roll body posture with zero pop.
  if(auto* xp = visual.xsomaPose(); xp != nullptr && xp->isActive()) {
    xp->flushSkeleton();
    xp->syncShadowBasePose();
    }

  const Vec3 entryPos = position();
  mvAlgo.cancelTraversal();
  stopTraversalXsomaClip(true);
  deactivateMotionMatch(true);
  living.reset();
  finishMeleeShadowSwing(true);
  endMeleeStun("traversal_interrupt");
  if(meleeCombat)
    meleeCombat->paradeOrigin.reset();

  if(!createRagdoll(&throwVelCmS))
    return false;

  const uint64_t now = owner.tickCount();
  auto& rs = ensureRagdollState();
  auto& hf = rs.highFall;
  hf              = {};
  hf.entrySpeed   = throwVelCmS * 0.001f; // cm/ms
  hf.entryY       = entryPos.y;
  hf.entryPelvisY = ragdoll->pelvisTransform().at(3, 1);
  hf.savePosition = entryPos;
  hf.startTick    = now;
  hf.landed       = false;
  highFallRagdoll = true;
  rs.recovering   = false;

  // Keep a valid live idle animation underneath so a save mid-fall loads cleanly.
  visual.pose().stopAllAnim();
  setAnim(Anim::Idle);

  const Vec3 braceDir = flatUnitOrFallback(throwVelCmS, fwd);
  startRagdollBrace(braceDir);

  if(Bench::isActive()) {
    const auto who = Bench::who(this);
    const char* src = impulseNs != nullptr ? "spell_impulse"
                    : (b != nullptr ? (b->isSpell() ? "spell" : "arrow")
                                    : (splId >= 0 ? "spell" : "melee"));
    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "traversal_interrupt %.*s: kind %s src %s vel_cm_s %.0f",
                  int(who.size()), who.data(), TraversalSignal::kindName(planKind),
                  src, double(throwVelCmS.length()));
    Bench::note(buf);
    }
  Log::i("[traversal] mid-maneuver interrupt to RagdollFall kind=", TraversalSignal::kindName(planKind),
         " vel_cm_s=", int(std::round(throwVelCmS.length())));
  return true;
  }
