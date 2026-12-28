#include "ragdoll_live_pd.h"

#include "dynamicworld.h"

#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Body/MotionProperties.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Ragdoll/Ragdoll.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace {

constexpr float Pi                  = 3.14159265358979323846f;
constexpr float RadToDeg            = 180.f / Pi;
constexpr float MaxTargetOmegaRadS  = 12.f;
constexpr float MaxTargetStepDistSq = 0.5f * 0.5f;      // 50 cm teleport cutoff
constexpr float MaxTargetStepAngle  = 0.5f * Pi;        // 90 deg animation snap cutoff
constexpr float ConvergeErrorDeg    = 1.5f;
constexpr float ConvergeOmegaRadS   = 0.4f;
constexpr float SafetyTimeoutSec    = 1.0f;
constexpr float SettleRampSec       = 0.08f;
constexpr float MinConvergeAfterHold = 0.12f;

bool isFiniteVec(JPH::Vec3Arg v) {
  return std::isfinite(v.GetX()) && std::isfinite(v.GetY()) && std::isfinite(v.GetZ());
  }

float smoothstep01(float t) {
  const float u = std::clamp(t, 0.f, 1.f);
  return u * u * (3.f - 2.f * u);
  }

float gravityFactorForTone(float t) {
  // Follow (1 - 0.85 * tone) throughout impact and recovery; finish compensating the
  // residual 15% as tone approaches 1.0 so outstretched arms don't keep permanent static sag.
  const float base   = 1.f - 0.85f * t;
  const float finish = smoothstep01((t - 0.85f) / 0.15f);
  return std::clamp(base * (1.f - finish), 0.f, 1.f);
  }

} // namespace

JPH::Vec3 RagdollLivePd::clampLength(JPH::Vec3Arg v, float maxLen) {
  if(!isFiniteVec(v) || maxLen <= 0.f)
    return JPH::Vec3::sZero();
  const float lenSq = v.LengthSq();
  if(lenSq <= maxLen * maxLen)
    return v;
  return v * (maxLen / std::sqrt(lenSq));
  }

JPH::Vec3 RagdollLivePd::rotationVector(JPH::QuatArg from, JPH::QuatArg to) {
  // World-space rotation vector omega*dt such that exp(0.5 * v) * from == to.
  JPH::Quat dq = to * from.Conjugated();
  if(dq.GetW() < 0.f)
    dq = -dq;
  const JPH::Vec3 imag = dq.GetXYZ();
  const float sinHalf = imag.Length();
  if(sinHalf < 1.e-6f)
    return imag * 2.f;
  const float angle = 2.f * std::atan2(sinHalf, std::clamp(dq.GetW(), 0.f, 1.f));
  return imag * (angle / sinHalf);
  }

float RagdollLivePd::initialToneForDistance(int distance, float strength, BoneRole role, float stiffness) {
  const float s = std::clamp(strength, 0.05f, 1.f);
  float tone = 1.f - 0.25f * s;
  if(distance <= 0)
    tone = 1.f - 0.80f * s;
  else if(distance == 1)
    tone = 1.f - 0.50f * s;
  // Risk #1 mitigation (spec §7): keep moderate tone on weapon/arms during fast melee swings
  // so armed hands don't collapse wildly across the torso.
  const float minTone = (RagdollRig::isArmRole(role) && stiffness > 1.2f) ? 0.25f : 0.15f;
  return std::clamp(tone, minTone, 1.f);
  }

bool RagdollLivePd::isUpperBodyRole(BoneRole role) {
  if(role == BoneRole::Pelvis || RagdollRig::isLegRole(role))
    return false;
  return RagdollRig::isSpineRole(role) || RagdollRig::isHeadRole(role) ||
         RagdollRig::isArmRole(role) || role == BoneRole::Jaw;
  }

bool RagdollLivePd::isWorldStabilizedRole(BoneRole role, bool hasChest,
                                          float& outFreqHz, float& outDamping, float& outMaxTorqueFrac) {
  if(role == BoneRole::Chest || role == BoneRole::UpperChest ||
     (!hasChest && (role == BoneRole::Spine1 || role == BoneRole::Spine))) {
    outFreqHz        = 3.5f;
    outDamping       = 1.05f;
    outMaxTorqueFrac = 0.40f;
    return true;
    }
  if(role == BoneRole::Head) {
    outFreqHz        = 3.0f;
    outDamping       = 1.05f;
    outMaxTorqueFrac = 0.35f;
    return true;
    }
  return false;
  }

void RagdollLivePd::init(std::vector<PartInfo> partInfo, const std::vector<JPH::Mat44>& initialTargets) {
  parts = std::move(partInfo);
  const size_t n = parts.size();
  hasChest = false;
  for(const auto& p : parts)
    if(p.role == BoneRole::Chest || p.role == BoneRole::UpperChest)
      hasChest = true;

  prevTargetPos.resize(n, JPH::Vec3::sZero());
  prevTargetRot.resize(n, JPH::Quat::sIdentity());
  targetOmegaWorld.assign(n, JPH::Vec3::sZero());
  targetOmegaBS.assign(n, JPH::Vec3::sZero());
  baseTone.assign(n, 1.f);
  tone.assign(n, 1.f);
  hasPrevTargets = (initialTargets.size() == n);
  if(hasPrevTargets) {
    for(size_t i = 0; i < n; ++i) {
      prevTargetPos[i] = initialTargets[i].GetTranslation();
      prevTargetRot[i] = initialTargets[i].GetQuaternion().Normalized();
      }
    }
  targetVelocityAge = 0.f;
  resetReaction();
  }

void RagdollLivePd::updateTargets(const std::vector<JPH::Mat44>& targets, float deltaSeconds) {
  const size_t n = parts.size();
  if(n == 0 || targets.size() != n || !std::isfinite(deltaSeconds) || deltaSeconds <= 1.e-5f)
    return;

  if(!hasPrevTargets) {
    for(size_t i = 0; i < n; ++i) {
      prevTargetPos[i] = targets[i].GetTranslation();
      prevTargetRot[i] = targets[i].GetQuaternion().Normalized();
      targetOmegaWorld[i] = JPH::Vec3::sZero();
      targetOmegaBS[i]    = JPH::Vec3::sZero();
      }
    hasPrevTargets = true;
    targetVelocityAge = 0.f;
    return;
    }

  const float invDt = 1.f / std::max(deltaSeconds, 1.f / 240.f);
  std::vector<bool> teleported(n, false);
  for(size_t i = 0; i < n; ++i) {
    const JPH::Vec3 curPos = targets[i].GetTranslation();
    const JPH::Quat curRot = targets[i].GetQuaternion().Normalized();
    const float posJumpSq = (curPos - prevTargetPos[i]).LengthSq();
    const JPH::Vec3 dWorld = rotationVector(prevTargetRot[i], curRot);
    if(posJumpSq > MaxTargetStepDistSq || dWorld.LengthSq() > MaxTargetStepAngle * MaxTargetStepAngle) {
      teleported[i] = true;
      targetOmegaWorld[i] = JPH::Vec3::sZero();
      } else {
      targetOmegaWorld[i] = clampLength(dWorld * invDt, MaxTargetOmegaRadS);
      }
    }

  for(size_t i = 1; i < n; ++i) {
    const int p = parts[i].parent;
    if(p < 0 || size_t(p) >= n || teleported[i] || teleported[size_t(p)]) {
      targetOmegaBS[i] = JPH::Vec3::sZero();
      continue;
      }
    const JPH::Quat curParentRot = targets[size_t(p)].GetQuaternion().Normalized();
    const JPH::Quat curChildRot  = targets[i].GetQuaternion().Normalized();
    const JPH::Quat qRelPrev = prevTargetRot[size_t(p)].Conjugated() * prevTargetRot[i];
    const JPH::Quat qRelCur  = curParentRot.Conjugated() * curChildRot;
    // qRelCur = qRelPrev * exp(0.5 * dt * omegaBS) => body-2-local relative angular velocity.
    JPH::Quat dq = qRelPrev.Conjugated() * qRelCur;
    if(dq.GetW() < 0.f)
      dq = -dq;
    const JPH::Vec3 imag = dq.GetXYZ();
    const float sinHalf = imag.Length();
    JPH::Vec3 dAngle = JPH::Vec3::sZero();
    if(sinHalf < 1.e-6f)
      dAngle = imag * 2.f;
    else
      dAngle = imag * (2.f * std::atan2(sinHalf, std::clamp(dq.GetW(), 0.f, 1.f)) / sinHalf);
    targetOmegaBS[i] = clampLength(dAngle * invDt, MaxTargetOmegaRadS);
    }

  for(size_t i = 0; i < n; ++i) {
    prevTargetPos[i] = targets[i].GetTranslation();
    prevTargetRot[i] = targets[i].GetQuaternion().Normalized();
    }
  targetVelocityAge = 0.f;
  }

void RagdollLivePd::computeGraphDistances(size_t source, const std::vector<bool>& activeParts,
                                          std::vector<int>& outDist) const {
  const size_t n = parts.size();
  outDist.assign(n, std::numeric_limits<int>::max());
  if(source >= n)
    return;
  std::queue<size_t> q;
  outDist[source] = 0;
  q.push(source);
  while(!q.empty()) {
    const size_t u = q.front();
    q.pop();
    const int nextDist = outDist[u] + 1;
    const int p = parts[u].parent;
    if(p >= 0 && size_t(p) < n && outDist[size_t(p)] > nextDist && (p == 0 || activeParts[size_t(p)])) {
      outDist[size_t(p)] = nextDist;
      q.push(size_t(p));
      }
    for(size_t c = 1; c < n; ++c) {
      if(parts[c].parent == int(u) && activeParts[c] && outDist[c] > nextDist) {
        outDist[c] = nextDist;
        q.push(c);
        }
      }
    }
  }

size_t RagdollLivePd::startHit(size_t hitPart,
                               JPH::Vec3Arg pointMeters,
                               float strength,
                               float inStiffness,
                               JPH::Ragdoll& native,
                               std::vector<bool>& activeParts,
                               std::vector<size_t>& reactionBones,
                               JPH::PhysicsSystem& system) {
  const size_t n = parts.size();
  if(n <= 1)
    return size_t(-1);

  auto& interface = system.GetBodyInterface();
  if(hitPart == 0) {
    // Living pelvis redirects to the closest spine part so root stays kinematic.
    float bestDistSq = std::numeric_limits<float>::max();
    for(size_t i = 1; i < n; ++i) {
      if(!RagdollRig::isSpineRole(parts[i].role))
        continue;
      const float dSq = (JPH::Vec3(interface.GetPosition(native.GetBodyID(int(i)))) - pointMeters).LengthSq();
      if(dSq < bestDistSq) {
        bestDistSq = dSq;
        hitPart = i;
        }
      }
    if(hitPart == 0)
      hitPart = 1;
    }
  if(hitPart >= n)
    return size_t(-1);

  const bool legHit = RagdollRig::isLegRole(parts[hitPart].role);
  std::vector<bool> activateMask(n, false);
  if(legHit) {
    // Preserve leg-hit reactivity on the struck leg subtree (pelvis and other leg stay kinematic).
    size_t legRoot = hitPart;
    while(parts[legRoot].parent > 0 && RagdollRig::isLegRole(parts[size_t(parts[legRoot].parent)].role))
      legRoot = size_t(parts[legRoot].parent);
    for(size_t i = 1; i < n; ++i) {
      size_t anc = i;
      while(anc > legRoot && parts[anc].parent >= 0)
        anc = size_t(parts[anc].parent);
      if(anc == legRoot)
        activateMask[i] = true;
      }
    } else {
    // Connected upper-body activation group: Spine, Chest, Neck, Head, both arms.
    for(size_t i = 1; i < n; ++i)
      if(isUpperBodyRole(parts[i].role) || i == hitPart)
        activateMask[i] = true;
    }

  std::vector<bool> newlyActivated(n, false);
  for(size_t i = 1; i < n; ++i) {
    if(!activateMask[i] || activeParts[i])
      continue;
    activeParts[i]    = true;
    newlyActivated[i] = true;
    const auto id = native.GetBodyID(int(i));
    interface.SetObjectLayer(id, DynamicWorld::C_ActiveBody);
    interface.SetMotionType(id, JPH::EMotionType::Dynamic, JPH::EActivation::Activate);
    interface.SetMotionQuality(id, JPH::EMotionQuality::LinearCast);
    if(hasPrevTargets && isFiniteVec(targetOmegaWorld[i]))
      interface.SetAngularVelocity(id, targetOmegaWorld[i]);
    }

  reactionBones.clear();
  for(size_t i = 1; i < n; ++i)
    if(activeParts[i])
      reactionBones.push_back(parts[i].bone);

  for(size_t i = 1; i < n; ++i) {
    const int idx = native.GetRagdollSettings()->GetConstraintIndexForBodyIndex(int(i));
    if(idx >= 0)
      native.GetConstraint(idx)->SetEnabled(activeParts[i]);
    }

  std::vector<int> dist;
  computeGraphDistances(hitPart, activeParts, dist);

  const float s = std::clamp(strength, 0.05f, 1.f);
  const float nextStiffness = active ? std::max(stiffness, inStiffness) : inStiffness;
  for(size_t i = 1; i < n; ++i) {
    if(!activeParts[i])
      continue;
    const float hitTone = initialToneForDistance(dist[i], s, parts[i].role, nextStiffness);
    if(newlyActivated[i]) {
      baseTone[i] = hitTone;
      tone[i]     = hitTone;
      } else if(activateMask[i]) {
      // Combo hit: dip smoothly from current tone without stiffening an already-soft limb.
      baseTone[i] = std::min(tone[i], hitTone);
      tone[i]     = baseTone[i];
      } else {
      baseTone[i] = tone[i];
      }
    interface.SetGravityFactor(native.GetBodyID(int(i)), gravityFactorForTone(tone[i]));
    }

  native.ResetWarmStart();
  stiffness       = nextStiffness;
  hold            = 0.08f + 0.06f * s;
  rampDuration    = 0.28f + 0.18f * s;
  age             = 0.f;
  settleAge       = -1.f;
  converged       = false;
  active          = true;
  weight          = 1.f;
  lastMaxErrorDeg = 0.f;
  lastMaxOmegaErr = 0.f;
  return hitPart;
  }

void RagdollLivePd::driveStep(float deltaSeconds,
                              float objTorqueScale,
                              const std::vector<JPH::Mat44>& targets,
                              const std::vector<bool>& activeParts,
                              JPH::Ragdoll& native,
                              JPH::PhysicsSystem& system) {
  const size_t n = parts.size();
  if(!active || n <= 1 || targets.size() != n)
    return;

  // Decay stale target angular velocity if animation has paused between physics substeps.
  if(targetVelocityAge > 0.05f) {
    const float decay = std::exp(-std::max(deltaSeconds, 0.f) / 0.05f);
    for(size_t i = 0; i < n; ++i) {
      targetOmegaWorld[i] *= decay;
      targetOmegaBS[i]    *= decay;
      }
    }
  targetVelocityAge += std::max(deltaSeconds, 0.f);

  const float recovery    = smoothstep01((age - hold) / std::max(rampDuration, 1.e-3f));
  // Velocity feedforward tracks fast swings without over-stiffening the initial impact;
  // apply extra melee stiffness progressively during recovery so blows still read with weight.
  const float freqScale   = 1.f + 0.25f * std::clamp(stiffness - 1.f, 0.f, 2.f) * recovery;
  const float torqueBoost = 1.f + std::clamp(stiffness - 1.f, 0.f, 1.f) * recovery;
  const float dtSafe      = std::max(deltaSeconds, 1.f / 240.f);
  const auto* settings    = native.GetRagdollSettings();
  auto&       interface   = system.GetBodyInterface();

  for(size_t i = 1; i < n; ++i) {
    if(!activeParts[i])
      continue;
    tone[i] = std::clamp(baseTone[i] + (1.f - baseTone[i]) * recovery, 0.15f, 1.f);
    const auto id = native.GetBodyID(int(i));
    interface.SetGravityFactor(id, gravityFactorForTone(tone[i]));

    const int idx    = settings->GetConstraintIndexForBodyIndex(int(i));
    const int parent = parts[i].parent;
    if(idx >= 0 && parent >= 0 && size_t(parent) < n) {
      auto* joint = static_cast<JPH::SwingTwistConstraint*>(native.GetConstraint(idx));
      // Scale up effective spring/damping for heavy subtrees during recovery without stiffening impact.
      const float tSq         = tone[i] * tone[i];
      const float chain       = 1.f + (std::clamp(parts[i].chainScale, 1.f, 1.8f) - 1.f) * recovery;
      const float freq        = std::min((2.5f + 8.5f * tSq) * freqScale * chain, 18.f);
      const float damping     = std::min((0.75f + 0.25f * recovery) * chain, 1.6f);
      const float torqueLimit = parts[i].nominalTorque * objTorqueScale * (0.15f + 1.25f * tSq) * torqueBoost;
      for(auto* motor : {&joint->GetSwingMotorSettings(), &joint->GetTwistMotorSettings()}) {
        motor->mSpringSettings = JPH::SpringSettings(JPH::ESpringMode::FrequencyAndDamping, freq, damping);
        motor->SetTorqueLimit(torqueLimit);
        }
      joint->SetSwingMotorState(JPH::EMotorState::PositionAndVelocity);
      joint->SetTwistMotorState(JPH::EMotorState::PositionAndVelocity);
      const JPH::Quat qTargetBS = targets[size_t(parent)].GetQuaternion().Conjugated() * targets[i].GetQuaternion();
      joint->SetTargetOrientationBS(qTargetBS);
      const float ffScale = 0.4f + 0.6f * tone[i];
      joint->SetTargetAngularVelocityBS(targetOmegaBS[i] * ffScale);
      }

    // World-Space PD stabilization for Chest and Head (soft, critically/over-damped, clamped).
    float freqW = 0.f, dampW = 1.f, maxFrac = 0.f;
    if(!isWorldStabilizedRole(parts[i].role, hasChest, freqW, dampW, maxFrac))
      continue;
    JPH::Vec3 torqueWorld = JPH::Vec3::sZero();
    {
      JPH::BodyLockRead lock(system.GetBodyLockInterface(), id);
      if(!lock.Succeeded())
        continue;
      const auto& body = lock.GetBody();
      if(!body.IsDynamic())
        continue;
      const auto* mp = body.GetMotionProperties();
      const JPH::Quat qCur = body.GetRotation();
      const JPH::Vec3 wCur = body.GetAngularVelocity();
      const JPH::Quat qTgt = targets[i].GetQuaternion().Normalized();
      const JPH::Vec3 thetaErr = rotationVector(qCur, qTgt);
      const float ffScale = 0.4f + 0.6f * tone[i];
      const JPH::Vec3 wErr = targetOmegaWorld[i] * ffScale - wCur;

      const float wn = 2.f * Pi * freqW;
      const float tW = tone[i] * tone[i];
      // Unconditional explicit-Euler stability cap for arbitrary dt (including 1/30 s).
      const float kp = std::min(wn * wn * tW, 0.35f / (dtSafe * dtSafe));
      const float kd = std::min(2.f * dampW * wn * tone[i], 0.70f / dtSafe);
      const JPH::Vec3 alphaWorld = thetaErr * kp + wErr * kd;

      const JPH::Vec3 invI = mp->GetInverseInertiaDiagonal();
      const JPH::Vec3 localI(invI.GetX() > 1.e-6f ? 1.f / invI.GetX() : 0.f,
                             invI.GetY() > 1.e-6f ? 1.f / invI.GetY() : 0.f,
                             invI.GetZ() > 1.e-6f ? 1.f / invI.GetZ() : 0.f);
      const JPH::Quat qI = qCur * mp->GetInertiaRotation();
      const JPH::Vec3 alphaLocal = qI.InverseRotate(alphaWorld);
      torqueWorld = qI * (localI * alphaLocal);
    }
    const float maxTorque = maxFrac * parts[i].nominalTorque * objTorqueScale * tone[i];
    torqueWorld = clampLength(torqueWorld, maxTorque);
    if(torqueWorld.LengthSq() > 1.e-8f)
      interface.AddTorque(id, torqueWorld);
    }
  }

bool RagdollLivePd::afterStep(float deltaSeconds,
                              const std::vector<JPH::Mat44>& targets,
                              const std::vector<bool>& activeParts,
                              const JPH::Ragdoll& native,
                              const JPH::PhysicsSystem& system) {
  if(!active)
    return false;
  const size_t n = parts.size();
  age += std::max(deltaSeconds, 0.f);

  float maxErrDeg   = 0.f;
  float maxOmegaErr = 0.f;
  for(size_t i = 1; i < n; ++i) {
    if(!activeParts[i])
      continue;
    JPH::BodyLockRead lock(system.GetBodyLockInterface(), native.GetBodyID(int(i)));
    if(!lock.Succeeded())
      continue;
    const auto& body = lock.GetBody();
    const JPH::Quat qCur = body.GetRotation().Normalized();
    const JPH::Quat qTgt = targets[i].GetQuaternion().Normalized();
    const float dot = std::clamp(std::abs(qCur.Dot(qTgt)), 0.f, 1.f);
    const float errDeg = 2.f * std::acos(dot) * RadToDeg;
    const float wErr = (body.GetAngularVelocity() - targetOmegaWorld[i]).Length();
    if(std::isfinite(errDeg))
      maxErrDeg = std::max(maxErrDeg, errDeg);
    if(std::isfinite(wErr))
      maxOmegaErr = std::max(maxOmegaErr, wErr);
    }
  lastMaxErrorDeg = maxErrDeg;
  lastMaxOmegaErr = maxOmegaErr;

  if(settleAge >= 0.f) {
    settleAge += std::max(deltaSeconds, 0.f);
    weight = 1.f - smoothstep01(settleAge / SettleRampSec);
    if(settleAge >= SettleRampSec) {
      weight = 0.f;
      return true;
      }
    return false;
    }

  if(age >= hold + MinConvergeAfterHold &&
     maxErrDeg < ConvergeErrorDeg &&
     maxOmegaErr < ConvergeOmegaRadS) {
    converged = true;
    weight    = 0.f;
    return true;
    }

  if(age >= SafetyTimeoutSec) {
    settleAge = 0.f;
    weight    = 1.f;
    return false;
    }

  weight = 1.f;
  return false;
  }

void RagdollLivePd::resetReaction() {
  active    = false;
  age       = 0.f;
  settleAge = -1.f;
  weight    = 0.f;
  stiffness = 1.f;
  std::fill(baseTone.begin(), baseTone.end(), 1.f);
  std::fill(tone.begin(), tone.end(), 1.f);
  }

RagdollLivePd::Probe RagdollLivePd::probe(const std::vector<bool>& activeParts,
                                          const JPH::Ragdoll* native,
                                          const JPH::PhysicsSystem* system) const {
  Probe out;
  out.active          = active;
  out.converged       = converged;
  out.age             = age;
  out.maxBoneErrorDeg = lastMaxErrorDeg;
  out.maxOmegaErrRadS = lastMaxOmegaErr;
  out.tones           = tone;
  out.gravityFactors.assign(parts.size(), 0.f);
  if(native != nullptr && system != nullptr) {
    const auto& iface = system->GetBodyInterface();
    for(size_t i = 0; i < parts.size(); ++i)
      if(i < activeParts.size() && activeParts[i])
        out.gravityFactors[i] = iface.GetGravityFactor(native->GetBodyID(int(i)));
    }
  return out;
  }
