#include "ragdoll_fall.h"

#include "collisionworld.h"
#include "dynamicworld.h"
#include "ragdoll.h"
#include "ragdoll_rig.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

constexpr float Pi      = 3.14159265358979323846f;
constexpr float DegToRad = Pi / 180.f;
constexpr float RadToDeg = 180.f / Pi;
constexpr float Gravity  = 9.81f;

float smoothStep(float x) {
  x = std::clamp(x, 0.f, 1.f);
  return x * x * (3.f - 2.f * x);
  }

int sideOfRole(BoneRole r) {
  switch(r) {
    case BoneRole::LeftClavicle: case BoneRole::LeftUpperArm: case BoneRole::LeftLowerArm:
    case BoneRole::LeftHand:     case BoneRole::LeftFinger:
    case BoneRole::LeftThigh:    case BoneRole::LeftCalf:     case BoneRole::LeftFoot:
    case BoneRole::LeftToe:
      return 0;
    case BoneRole::RightClavicle: case BoneRole::RightUpperArm: case BoneRole::RightLowerArm:
    case BoneRole::RightHand:     case BoneRole::RightFinger:
    case BoneRole::RightThigh:    case BoneRole::RightCalf:     case BoneRole::RightFoot:
    case BoneRole::RightToe:
      return 1;
    default:
      return -1;
    }
  }

} // namespace

float RagdollFall::knockOffShare(BoneRole role) {
  // Smooth height-graded knockdown impulse (Active Ragdoll v2 spec 4.4):
  // removes "felled tree" snap by giving upper torso full throw while legs lag behind.
  switch(role) {
    case BoneRole::Chest:
    case BoneRole::UpperChest:
    case BoneRole::Neck:
    case BoneRole::Head:
    case BoneRole::LeftClavicle:
    case BoneRole::RightClavicle:
    case BoneRole::LeftUpperArm:
    case BoneRole::RightUpperArm:
    case BoneRole::LeftLowerArm:
    case BoneRole::RightLowerArm:
    case BoneRole::LeftHand:
    case BoneRole::RightHand:
    case BoneRole::LeftFinger:
    case BoneRole::RightFinger:
      return 1.00f;
    case BoneRole::Spine:
    case BoneRole::Spine1:
      return 0.85f;
    case BoneRole::Pelvis:
      return 0.55f;
    case BoneRole::LeftThigh:
    case BoneRole::RightThigh:
      return 0.25f;
    case BoneRole::LeftCalf:
    case BoneRole::RightCalf:
    case BoneRole::LeftFoot:
    case BoneRole::RightFoot:
    case BoneRole::LeftToe:
    case BoneRole::RightToe:
      return 0.00f;
    default:
      return 0.85f;
    }
  }

void RagdollFall::deathFadeParams(BoneRole role, float& outDuration, float& outTorqueScale,
                                  float& outHz, float& outDamping) {
  // Natural staggered death / unconscious tone decay (Active Ragdoll v2 spec 4.4):
  // legs 0.12 s, arms 0.25 s, torso 0.35 s, neck/head 0.40 s; 0.5 * nominalTorque, 4 Hz, zeta = 1.0.
  outTorqueScale = 0.50f;
  outHz          = 4.0f;
  outDamping     = 1.0f;
  switch(role) {
    case BoneRole::LeftThigh: case BoneRole::RightThigh:
    case BoneRole::LeftCalf:  case BoneRole::RightCalf:
    case BoneRole::LeftFoot:  case BoneRole::RightFoot:
    case BoneRole::LeftToe:   case BoneRole::RightToe:
      outDuration = 0.12f;
      return;
    case BoneRole::LeftClavicle: case BoneRole::RightClavicle:
    case BoneRole::LeftUpperArm: case BoneRole::RightUpperArm:
    case BoneRole::LeftLowerArm: case BoneRole::RightLowerArm:
    case BoneRole::LeftHand:     case BoneRole::RightHand:
    case BoneRole::LeftFinger:   case BoneRole::RightFinger:
      outDuration = 0.25f;
      return;
    case BoneRole::Spine:
    case BoneRole::Spine1:
    case BoneRole::Chest:
    case BoneRole::UpperChest:
    case BoneRole::Pelvis:
      outDuration = 0.35f;
      return;
    case BoneRole::Neck:
    case BoneRole::Head:
      outDuration = 0.40f;
      return;
    default:
      outDuration = 0.25f;
      return;
    }
  }

JPH::Vec3 RagdollFall::parabolaPoint(JPH::Vec3Arg p0, JPH::Vec3Arg v, float t) {
  return p0 + v * t + JPH::Vec3(0.f, -0.5f * Gravity * t * t, 0.f);
  }

JPH::Quat RagdollFall::swingRotation(JPH::Vec3Arg fromUnit, JPH::Vec3Arg toUnit) {
  const float d = std::clamp(fromUnit.Dot(toUnit), -1.f, 1.f);
  if(d > 0.9999f)
    return JPH::Quat::sIdentity();
  if(d < -0.9999f) {
    JPH::Vec3 ortho = std::abs(fromUnit.GetY()) < 0.9f ? JPH::Vec3::sAxisY() : JPH::Vec3::sAxisX();
    JPH::Vec3 axis  = fromUnit.Cross(ortho).Normalized();
    return JPH::Quat::sRotation(axis, Pi);
    }
  JPH::Vec3 c = fromUnit.Cross(toUnit);
  const float s = std::sqrt((1.f + d) * 2.f);
  return JPH::Quat(c.GetX() / s, c.GetY() / s, c.GetZ() / s, s * 0.5f).Normalized();
  }

std::unique_ptr<RagdollFall> RagdollFall::create(RagdollBrace::Kind kind,
                                                 JPH::Ragdoll& native,
                                                 const JPH::BodyInterface& bodies,
                                                 const std::vector<PartInfo>& partInfos,
                                                 JPH::Vec3Arg birthForward,
                                                 JPH::Vec3Arg birthUp,
                                                 float age) {
  const size_t count = native.GetBodyCount();
  if(count == 0 || count > 64 || partInfos.size() != count)
    return nullptr;

  std::unique_ptr<RagdollFall> ctrl(new RagdollFall());
  ctrl->braceKind     = kind;
  ctrl->age           = age;
  ctrl->measures.kind = kind;
  ctrl->parts.resize(count);

  const JPH::Vec3 up   = birthUp.NormalizedOr(JPH::Vec3::sAxisY());
  JPH::Vec3       fwd  = birthForward - up * birthForward.Dot(up);
  fwd                  = fwd.NormalizedOr(JPH::Vec3::sAxisZ());
  const JPH::Vec3 left = up.Cross(fwd).NormalizedOr(JPH::Vec3::sAxisX());

  std::vector<JPH::Vec3> birthPos(count);
  std::vector<JPH::Quat> birthRot(count);
  for(size_t i = 0; i < count; ++i) {
    const auto id = native.GetBodyID(int(i));
    birthPos[i]   = JPH::Vec3(bodies.GetPosition(id));
    birthRot[i]   = bodies.GetRotation(id).Normalized();
    }

  for(size_t i = 0; i < count; ++i) {
    auto& p         = ctrl->parts[i];
    p.role          = partInfos[i].role;
    p.parent        = partInfos[i].parent;
    p.side          = sideOfRole(p.role);
    p.nominalTorque = partInfos[i].nominalTorque;
    if(p.parent >= 0 && size_t(p.parent) < count)
      p.birthRel = (birthRot[size_t(p.parent)].Conjugated() * birthRot[i]).Normalized();
    p.targetRel = p.birthRel;

    const uint64_t bit = uint64_t(1) << i;
    switch(p.role) {
      case BoneRole::Pelvis:
        ctrl->pelvisIdx = int(i);
        ctrl->torsoMask |= bit;
        break;
      case BoneRole::Spine:
      case BoneRole::Spine1:
        p.group = Group::Spine;
        if(ctrl->spineIdx < 0)
          ctrl->spineIdx = int(i);
        ctrl->torsoMask |= bit;
        break;
      case BoneRole::Chest:
      case BoneRole::UpperChest:
        p.group = Group::Spine;
        ctrl->chestIdx = int(i);
        ctrl->torsoMask |= bit;
        break;
      case BoneRole::Neck:
        p.group = Group::Neck;
        if(ctrl->neckIdx < 0)
          ctrl->neckIdx = int(i);
        break;
      case BoneRole::Head:
        p.group = Group::Neck;
        ctrl->headIdx = int(i);
        ctrl->headMask |= bit;
        break;
      case BoneRole::LeftUpperArm:
      case BoneRole::RightUpperArm:
        p.group = Group::Arms;
        if(p.side >= 0 && ctrl->upperArm[p.side] < 0)
          ctrl->upperArm[p.side] = int(i);
        break;
      case BoneRole::LeftLowerArm:
      case BoneRole::RightLowerArm:
        p.group = Group::Arms;
        if(p.side >= 0) {
          if(ctrl->forearm[p.side] < 0)
            ctrl->forearm[p.side] = int(i);
          ctrl->armMask[p.side] |= bit;
          }
        break;
      case BoneRole::LeftHand:
      case BoneRole::RightHand:
      case BoneRole::LeftFinger:
      case BoneRole::RightFinger:
        p.group = Group::Arms;
        if(p.side >= 0) {
          if((p.role == BoneRole::LeftHand || p.role == BoneRole::RightHand) && ctrl->hand[p.side] < 0)
            ctrl->hand[p.side] = int(i);
          ctrl->armMask[p.side]  |= bit;
          ctrl->handMask[p.side] |= bit;
          }
        break;
      case BoneRole::LeftThigh:
      case BoneRole::RightThigh:
        p.group = Group::Legs;
        if(p.side >= 0 && ctrl->thigh[p.side] < 0)
          ctrl->thigh[p.side] = int(i);
        break;
      case BoneRole::LeftCalf:
      case BoneRole::RightCalf:
        p.group = Group::Legs;
        if(p.side >= 0 && ctrl->calf[p.side] < 0)
          ctrl->calf[p.side] = int(i);
        break;
      case BoneRole::LeftFoot:
      case BoneRole::RightFoot:
      case BoneRole::LeftToe:
      case BoneRole::RightToe:
        p.group = Group::Legs;
        break;
      default:
        break;
      }
    }

  if(ctrl->chestIdx < 0)
    ctrl->chestIdx = ctrl->spineIdx >= 0 ? ctrl->spineIdx : ctrl->pelvisIdx;
  if(ctrl->pelvisIdx < 0)
    ctrl->pelvisIdx = 0;

  for(size_t s = 0; s < 2; ++s)
    if(ctrl->upperArm[s] < 0 || ctrl->forearm[s] < 0 || ctrl->hand[s] < 0)
      return nullptr;

  // Measure skeleton-agnostic local anatomical axes at birth.
  const JPH::Quat chestInv = birthRot[size_t(ctrl->chestIdx)].Conjugated();
  ctrl->chestFwdLocal  = (chestInv * fwd).Normalized();
  ctrl->chestLeftLocal = (chestInv * left).Normalized();
  ctrl->chestUpLocal   = (chestInv * up).Normalized();

  if(ctrl->spineIdx >= 0 && ctrl->parts[size_t(ctrl->spineIdx)].parent >= 0) {
    const auto pIdx = size_t(ctrl->parts[size_t(ctrl->spineIdx)].parent);
    ctrl->spineLeftLocal = (birthRot[pIdx].Conjugated() * left).Normalized();
    }
  if(ctrl->chestIdx >= 0 && ctrl->chestIdx != ctrl->spineIdx && ctrl->parts[size_t(ctrl->chestIdx)].parent >= 0) {
    const auto pIdx = size_t(ctrl->parts[size_t(ctrl->chestIdx)].parent);
    ctrl->chestParentLeft = (birthRot[pIdx].Conjugated() * left).Normalized();
    }
  if(ctrl->neckIdx >= 0 && ctrl->parts[size_t(ctrl->neckIdx)].parent >= 0) {
    const auto pIdx = size_t(ctrl->parts[size_t(ctrl->neckIdx)].parent);
    ctrl->neckLeftLocal = (birthRot[pIdx].Conjugated() * left).Normalized();
    ctrl->neckUpLocal   = (birthRot[pIdx].Conjugated() * up).Normalized();
    }
  if(ctrl->headIdx >= 0 && ctrl->parts[size_t(ctrl->headIdx)].parent >= 0) {
    const auto pIdx = size_t(ctrl->parts[size_t(ctrl->headIdx)].parent);
    ctrl->headLeftLocal = (birthRot[pIdx].Conjugated() * left).Normalized();
    ctrl->headUpLocal   = (birthRot[pIdx].Conjugated() * up).Normalized();
    }

  for(size_t s = 0; s < 2; ++s) {
    const auto uIdx = size_t(ctrl->upperArm[s]);
    const auto fIdx = size_t(ctrl->forearm[s]);
    const auto hIdx = size_t(ctrl->hand[s]);
    const JPH::Vec3 uVec = birthPos[fIdx] - birthPos[uIdx];
    const JPH::Vec3 fVec = birthPos[hIdx] - birthPos[fIdx];
    ctrl->upperLen[s] = std::max(uVec.Length(), 0.18f);
    ctrl->foreLen[s]  = std::max(fVec.Length(), 0.18f);
    const JPH::Vec3 uDir = uVec.NormalizedOr(s == 0 ? left : -left);
    const JPH::Vec3 fDir = fVec.NormalizedOr(uDir);
    ctrl->upperAxisLocal[s] = (birthRot[uIdx].Conjugated() * uDir).Normalized();
    ctrl->foreAxisLocal[s]  = (birthRot[fIdx].Conjugated() * fDir).Normalized();

    if(ctrl->thigh[s] >= 0 && ctrl->parts[size_t(ctrl->thigh[s])].parent >= 0) {
      const auto tp = size_t(ctrl->parts[size_t(ctrl->thigh[s])].parent);
      ctrl->thighLeftLocal[s] = (birthRot[tp].Conjugated() * left).Normalized();
      }
    if(ctrl->calf[s] >= 0 && ctrl->parts[size_t(ctrl->calf[s])].parent >= 0) {
      const auto cp = size_t(ctrl->parts[size_t(ctrl->calf[s])].parent);
      ctrl->calfLeftLocal[s] = (birthRot[cp].Conjugated() * left).Normalized();
      }
    }

  ctrl->touch.watched = ctrl->armMask[0] | ctrl->armMask[1] | ctrl->torsoMask | ctrl->headMask;
  ctrl->touch.deep    = ctrl->handMask[0] | ctrl->handMask[1];
  ctrl->touch.fast    = ctrl->headMask;

  const auto* settings = native.GetRagdollSettings();
  ctrl->measures.upperArmKg = settings->mParts[size_t(ctrl->upperArm[0])].mMassPropertiesOverride.mMass;
  ctrl->measures.forearmKg  = settings->mParts[size_t(ctrl->forearm[0])].mMassPropertiesOverride.mMass;
  ctrl->measures.handKg     = settings->mParts[size_t(ctrl->hand[0])].mMassPropertiesOverride.mMass;

  // Compute Jolt single-pair spring frequency compensation: an arm catching ~20 kg of torso mass
  // (or a neck carrying the 5.5 kg head) needs frequency scaled by sqrt(supportedLoad / partMass)
  // so an overdamped 5 Hz shock absorber exerts real eccentric braking torque instead of collapsing.
  float totalMass = 0.f;
  for(size_t i = 0; i < count; ++i)
    totalMass += settings->mParts[i].mMassPropertiesOverride.mMass;
  const float armLoadKg = std::max(totalMass * 0.28f, 12.f); // ~21 kg per arm during fall arrest
  for(size_t i = 0; i < count; ++i) {
    auto& p = ctrl->parts[i];
    const float m = std::max(settings->mParts[i].mMassPropertiesOverride.mMass, 0.25f);
    if(p.group == Group::Arms)
      p.loadFreqScale = std::clamp(std::sqrt(armLoadKg / m), 1.0f, 3.2f);
    else if(p.group == Group::Neck)
      p.loadFreqScale = std::clamp(std::sqrt((totalMass * 0.09f) / m), 1.0f, 2.4f);
    else if(p.group == Group::Spine)
      p.loadFreqScale = std::clamp(std::sqrt((totalMass * 0.45f) / m), 1.0f, 2.2f);
    else
      p.loadFreqScale = 1.0f;
    }
  return ctrl;
  }

void RagdollFall::predictContact(float deltaSeconds,
                                 const CollisionWorld& world,
                                 const Ragdoll& owner,
                                 const JPH::Ragdoll& native,
                                 const JPH::BodyInterface& bodies) {
  const uint32_t solidMask = (1u << DynamicWorld::C_Landscape) |
                             (1u << DynamicWorld::C_Object) |
                             (1u << DynamicWorld::C_MovableVob);

  auto castSegment = [&](JPH::Vec3Arg aM, JPH::Vec3Arg bM, float tStart, float tEnd, Prediction& best) {
    if((bM - aM).LengthSq() < 1.e-6f)
      return;
    const auto hit = world.rayCast(CollisionWorld::toCentimeters(aM),
                                   CollisionWorld::toCentimeters(bM),
                                   solidMask, false, nullptr, nullptr, &owner);
    if(!hit.hasHit)
      return;
    const float tHit = tStart + (tEnd - tStart) * std::clamp(hit.fraction, 0.f, 1.f);
    if(!best.hit || tHit < best.timeToHit) {
      best.hit       = true;
      best.pointM    = CollisionWorld::toMeters(hit.point);
      best.normal    = JPH::Vec3(hit.normal.x, hit.normal.y, hit.normal.z).NormalizedOr(JPH::Vec3::sAxisY());
      best.timeToHit = tHit;
      }
    };

  Prediction raw;
  // Two-segment ballistic parabola from Chest (0 -> 0.15 s -> 0.35 s, extended to 0.55 s if airborne).
  const auto chestId = native.GetBodyID(chestIdx);
  const JPH::Vec3 cp0 = JPH::Vec3(bodies.GetCenterOfMassPosition(chestId));
  const JPH::Vec3 cv  = bodies.GetLinearVelocity(chestId);
  const JPH::Vec3 cp1 = parabolaPoint(cp0, cv, 0.15f);
  const JPH::Vec3 cp2 = parabolaPoint(cp0, cv, 0.35f);
  castSegment(cp0, cp1, 0.f, 0.15f, raw);
  if(!raw.hit) {
    castSegment(cp1, cp2, 0.15f, 0.35f, raw);
    if(!raw.hit) {
      const JPH::Vec3 cp3 = parabolaPoint(cp0, cv, 0.55f);
      castSegment(cp2, cp3, 0.35f, 0.55f, raw);
      }
    }

  // Secondary short parabola from Pelvis (catches low steps/slopes under the hips).
  if(pelvisIdx >= 0 && pelvisIdx != chestIdx) {
    const auto pelvId = native.GetBodyID(pelvisIdx);
    const JPH::Vec3 pp0 = JPH::Vec3(bodies.GetCenterOfMassPosition(pelvId));
    const JPH::Vec3 pv  = bodies.GetLinearVelocity(pelvId);
    const JPH::Vec3 pp1 = parabolaPoint(pp0, pv, 0.30f);
    castSegment(pp0, pp1, 0.f, 0.30f, raw);
    }

  // Smooth predicted hit point (tau = 45 ms) to prevent target flicker on stairs/edges (spec Risk #4).
  if(raw.hit) {
    if(!hasSmoothHit) {
      smoothHitPointM = raw.pointM;
      smoothHitNormal = raw.normal;
      hasSmoothHit    = true;
      } else {
      const float alpha = deltaSeconds > 0.f ? (1.f - std::exp(-deltaSeconds / 0.045f)) : 1.f;
      smoothHitPointM   = smoothHitPointM + (raw.pointM - smoothHitPointM) * alpha;
      smoothHitNormal   = (smoothHitNormal + (raw.normal - smoothHitNormal) * alpha).NormalizedOr(raw.normal);
      }
    pred.hit       = true;
    pred.pointM    = smoothHitPointM;
    pred.normal    = smoothHitNormal;
    pred.timeToHit = raw.timeToHit;
    } else if(hasSmoothHit && age < 0.70f) {
    // Brief hysteresis while airborne above a newly crossed ledge.
    pred.hit       = true;
    pred.pointM    = smoothHitPointM;
    pred.normal    = smoothHitNormal;
    pred.timeToHit = 0.55f;
    } else {
    pred = {};
    }
  }

void RagdollFall::solveArmTargets(const JPH::Ragdoll& native, const JPH::BodyInterface& bodies) {
  if(braceKind == RagdollBrace::Kind::None || !pred.hit || pred.timeToHit > 0.65f)
    return;

  const auto chestId  = native.GetBodyID(chestIdx);
  const JPH::Vec3 cPos = JPH::Vec3(bodies.GetCenterOfMassPosition(chestId));
  const JPH::Quat cRot = bodies.GetRotation(chestId).Normalized();
  const JPH::Vec3 cVel = bodies.GetLinearVelocity(chestId);
  const JPH::Vec3 cFwd  = (cRot * chestFwdLocal).Normalized();
  const JPH::Vec3 cLeft = (cRot * chestLeftLocal).Normalized();
  const JPH::Vec3 cUp   = (cRot * chestUpLocal).Normalized();

  const JPH::Vec3 toHit    = (pred.pointM - cPos).NormalizedOr(-JPH::Vec3::sAxisY());
  const float     frontDot = toHit.Dot(cFwd);
  const JPH::Vec3 nHit     = pred.normal;
  const JPH::Vec3 vTang    = cVel - nHit * cVel.Dot(nHit);
  const bool      backFall = (braceKind == RagdollBrace::Kind::Back) ||
                             (frontDot < -0.25f) ||
                             (cVel.Dot(cFwd) < -0.35f && frontDot < 0.20f);

  for(size_t s = 0; s < 2; ++s) {
    const int uIdx = upperArm[s];
    const int fIdx = forearm[s];
    const int uParent = parts[size_t(uIdx)].parent;
    if(uParent < 0)
      continue;

    // Post-contact shock absorber: hold the touchdown arm geometry and yield the elbow +35 deg
    // smoothly over 0.22 s instead of re-solving IK to chase the falling chest downward.
    if(armAt[s] >= 0.f) {
      if(!touchFrozen[s]) {
        const JPH::Quat pW = bodies.GetRotation(native.GetBodyID(uParent)).Normalized();
        const JPH::Quat uW = bodies.GetRotation(native.GetBodyID(uIdx)).Normalized();
        const JPH::Quat fW = bodies.GetRotation(native.GetBodyID(fIdx)).Normalized();
        touchUpperRel[s] = parts[size_t(uIdx)].hasTarget ? parts[size_t(uIdx)].targetRel : (pW.Conjugated() * uW).Normalized();
        touchForeRel[s]  = parts[size_t(fIdx)].hasTarget ? parts[size_t(fIdx)].targetRel : (uW.Conjugated() * fW).Normalized();
        const JPH::Vec3 uDirW = (uW * upperAxisLocal[s]).Normalized();
        const JPH::Vec3 fDirW = (fW * foreAxisLocal[s]).Normalized();
        const JPH::Vec3 flexW = fDirW.Cross(-uDirW);
        touchFlexAxisLocal[s] = flexW.LengthSq() > 1.e-6f ? (uW.Conjugated() * flexW.Normalized()).Normalized() : JPH::Vec3::sAxisY();
        touchFrozen[s] = true;
        }
      const float yieldT = smoothStep((age - armAt[s]) / 0.22f);
      const JPH::Quat bendQ = JPH::Quat::sRotation(touchFlexAxisLocal[s], 35.f * DegToRad * yieldT);
      parts[size_t(uIdx)].targetRel = touchUpperRel[s];
      parts[size_t(uIdx)].hasTarget = true;
      parts[size_t(fIdx)].targetRel = (bendQ * touchForeRel[s]).Normalized();
      parts[size_t(fIdx)].hasTarget = true;
      continue;
      }

    const float sideSign = (s == 0 ? 1.f : -1.f);
    const JPH::Vec3 shPos = JPH::Vec3(bodies.GetPosition(native.GetBodyID(uIdx)));
    const float L1 = upperLen[s];
    const float L2 = foreLen[s];
    const float armLen = L1 + L2;

    JPH::Vec3 palmTarget;
    if(!backFall) {
      // Front or side hemisphere: intersect a forward-and-down reach ray from the shoulder with
      // the predicted support plane so hands meet the ground early in front of the chest (50-60 cm
      // clearance), giving full eccentric push-up braking distance instead of tucking toward knees.
      const JPH::Vec3 vUnit = vTang.LengthSq() > 0.04f ? vTang.Normalized() : JPH::Vec3::sZero();
      JPH::Vec3 reachDir = (cFwd * 0.65f - nHit * 0.75f + vUnit * 0.25f).Normalized();
      if(frontDot < 0.25f && braceKind != RagdollBrace::Kind::Front) {
        // Side fall: bias reach toward the falling side facing the surface.
        reachDir = (toHit * 0.75f - nHit * 0.55f + cFwd * 0.25f).Normalized();
        }
      const float distToPlane = std::max((shPos - pred.pointM).Dot(nHit), 0.15f);
      const float denom       = std::max(reachDir.Dot(-nHit), 0.45f);
      const float rayDist     = std::clamp(distToPlane / denom, 0.25f, armLen * 1.05f);
      JPH::Vec3 lat = cLeft - nHit * cLeft.Dot(nHit);
      lat = lat.NormalizedOr(cLeft);
      palmTarget = shPos + reachDir * rayDist + lat * (sideSign * 0.15f) + nHit * 0.04f;
      } else {
      // Backward fall (ukemi / breakfall): reach downward, behind the hips and slightly outward
      // to meet the predicted ground plane as the pelvis lands and brake the upper back roll.
      const JPH::Vec3 breakDir = (-nHit * 0.78f + cLeft * (sideSign * 0.38f) - cFwd * 0.50f).Normalized();
      const float distToPlane = std::max((shPos - pred.pointM).Dot(nHit), 0.15f);
      const float denom       = std::max(breakDir.Dot(-nHit), 0.45f);
      const float rayDist     = std::clamp(distToPlane / denom, 0.25f, armLen * 1.05f);
      palmTarget = shPos + breakDir * rayDist + nHit * 0.04f;
      }

    // 2-bone analytical IK clamped to 0.88 * armLength (keeps elbow bent 25-40 deg pre-contact).
    JPH::Vec3 d = palmTarget - shPos;
    float dist = d.Length();
    if(dist < 1.e-4f)
      continue;
    const float minDist = std::max(std::abs(L1 - L2) + 0.04f, armLen * 0.35f);
    const float maxDist = armLen * 0.88f;
    dist = std::clamp(dist, minDist, maxDist);
    const JPH::Vec3 dir = d.Normalized();

    // Elbow pole: naturally outward & slightly down/back in chest frame.
    JPH::Vec3 poleHint = (-cUp * 0.55f + cLeft * (sideSign * 0.70f) - cFwd * 0.35f).Normalized();
    JPH::Vec3 pole     = poleHint - dir * poleHint.Dot(dir);
    if(pole.LengthSq() < 1.e-4f)
      pole = cLeft * sideSign - dir * (cLeft * sideSign).Dot(dir);
    pole = pole.NormalizedOr(JPH::Vec3::sAxisY());

    const float cosA = std::clamp((L1 * L1 + dist * dist - L2 * L2) / (2.f * L1 * dist), -1.f, 1.f);
    const float sinA = std::sqrt(std::max(0.f, 1.f - cosA * cosA));
    const JPH::Vec3 elbowPos = shPos + dir * (L1 * cosA) + pole * (L1 * sinA);
    const JPH::Vec3 palmPos  = shPos + dir * dist;

    const JPH::Vec3 wantUpperDir = (elbowPos - shPos).Normalized();
    const JPH::Vec3 wantForeDir  = (palmPos - elbowPos).Normalized();

    const JPH::Quat parentWorld   = bodies.GetRotation(native.GetBodyID(uParent)).Normalized();
    const JPH::Quat refUpperWorld = (parentWorld * parts[size_t(uIdx)].birthRel).Normalized();
    const JPH::Vec3 curUpperAxis  = (refUpperWorld * upperAxisLocal[s]).Normalized();
    const JPH::Quat wantUpperW    = (swingRotation(curUpperAxis, wantUpperDir) * refUpperWorld).Normalized();

    const JPH::Quat refForeWorld  = (wantUpperW * parts[size_t(fIdx)].birthRel).Normalized();
    const JPH::Vec3 curForeAxis   = (refForeWorld * foreAxisLocal[s]).Normalized();
    const JPH::Quat wantForeW     = (swingRotation(curForeAxis, wantForeDir) * refForeWorld).Normalized();

    parts[size_t(uIdx)].targetRel = (parentWorld.Conjugated() * wantUpperW).Normalized();
    parts[size_t(uIdx)].hasTarget = true;
    parts[size_t(fIdx)].targetRel = (wantUpperW.Conjugated() * wantForeW).Normalized();
    parts[size_t(fIdx)].hasTarget = true;
    }
  }

void RagdollFall::solveNeckAndSpineTargets(const JPH::Ragdoll& native, const JPH::BodyInterface& bodies) {
  chinTuckOn = false;
  if(braceKind == RagdollBrace::Kind::None)
    return;

  const auto chestId   = native.GetBodyID(chestIdx);
  const JPH::Quat cRot = bodies.GetRotation(chestId).Normalized();
  const JPH::Vec3 cFwd  = (cRot * chestFwdLocal).Normalized();
  const JPH::Vec3 cLeft = (cRot * chestLeftLocal).Normalized();
  const JPH::Vec3 nHit  = pred.hit ? pred.normal : JPH::Vec3::sAxisY();

  const float backFaceDot = cFwd.Dot(nHit);   // > 0: chest faces sky (back fall)
  const float sideFaceDot = cLeft.Dot(nHit);  // > 0: left side faces sky (right side fall)

  // Chin Tuck & Look-Away: actively protect head from direct ground whip until torso settles.
  float neckPitchRad = 0.f;
  float neckYawRad   = 0.f;
  float spineCurlRad = 0.f;
  if(backFaceDot > 0.20f || braceKind == RagdollBrace::Kind::Back) {
    // Falling onto back (ukemi): tuck chin tightly toward chest (+52 deg across neck+head,
    // staying inside Neck +28 deg / Head +28 deg flexion cones) and round Spine + Chest.
    neckPitchRad = 52.f * DegToRad;
    spineCurlRad = 18.f * DegToRad;
    chinTuckOn   = neckTorqueFactor() > 0.05f;
    } else if(backFaceDot < -0.20f || braceKind == RagdollBrace::Kind::Front) {
    // Falling face-down: lift head cleanly away from ground (-28 deg extension) + 28 deg look-away yaw.
    neckPitchRad = -28.f * DegToRad;
    neckYawRad   = (sideFaceDot >= 0.f ? 28.f : -28.f) * DegToRad;
    spineCurlRad = -8.f * DegToRad;
    chinTuckOn   = neckTorqueFactor() > 0.05f;
    } else {
    // Side fall: slight chin tuck (+20 deg) and look-away yaw (22 deg) away from ground.
    neckPitchRad = 20.f * DegToRad;
    neckYawRad   = (sideFaceDot >= 0.f ? 22.f : -22.f) * DegToRad;
    chinTuckOn   = neckTorqueFactor() > 0.05f;
    }

  const float ramp = smoothStep(age / 0.14f);
  if(neckIdx >= 0) {
    const float share = headIdx >= 0 ? 0.48f : 1.0f;
    const JPH::Quat pitchQ = JPH::Quat::sRotation(neckLeftLocal, neckPitchRad * share * ramp);
    const JPH::Quat yawQ   = JPH::Quat::sRotation(neckUpLocal,   neckYawRad   * share * ramp);
    parts[size_t(neckIdx)].targetRel = (yawQ * pitchQ * parts[size_t(neckIdx)].birthRel).Normalized();
    parts[size_t(neckIdx)].hasTarget = true;
    }
  if(headIdx >= 0) {
    const float share = neckIdx >= 0 ? 0.52f : 1.0f;
    const JPH::Quat pitchQ = JPH::Quat::sRotation(headLeftLocal, neckPitchRad * share * ramp);
    const JPH::Quat yawQ   = JPH::Quat::sRotation(headUpLocal,   neckYawRad   * share * ramp);
    parts[size_t(headIdx)].targetRel = (yawQ * pitchQ * parts[size_t(headIdx)].birthRel).Normalized();
    parts[size_t(headIdx)].hasTarget = true;
    }
  if(spineIdx >= 0 && std::abs(spineCurlRad) > 1.e-3f) {
    const JPH::Quat curlQ = JPH::Quat::sRotation(spineLeftLocal, spineCurlRad * ramp);
    parts[size_t(spineIdx)].targetRel = (curlQ * parts[size_t(spineIdx)].birthRel).Normalized();
    parts[size_t(spineIdx)].hasTarget = true;
    }
  if(chestIdx >= 0 && chestIdx != spineIdx && std::abs(spineCurlRad) > 1.e-3f) {
    const JPH::Quat curlQ = JPH::Quat::sRotation(chestParentLeft, spineCurlRad * 1.1f * ramp);
    parts[size_t(chestIdx)].targetRel = (curlQ * parts[size_t(chestIdx)].birthRel).Normalized();
    parts[size_t(chestIdx)].hasTarget = true;
    }
  }

void RagdollFall::solveLegTargets() {
  if(braceKind == RagdollBrace::Kind::None)
    return;
  // Natural defensive knee tuck (25 deg hip flexion + 40 deg knee bend) instead of 4x stiff straight legs.
  const float ramp = smoothStep(age / 0.15f);
  for(size_t s = 0; s < 2; ++s) {
    if(thigh[s] >= 0) {
      const JPH::Quat hipFlex = JPH::Quat::sRotation(thighLeftLocal[s], -25.f * DegToRad * ramp);
      parts[size_t(thigh[s])].targetRel = (hipFlex * parts[size_t(thigh[s])].birthRel).Normalized();
      parts[size_t(thigh[s])].hasTarget = true;
      }
    if(calf[s] >= 0) {
      const JPH::Quat kneeFlex = JPH::Quat::sRotation(calfLeftLocal[s], 40.f * DegToRad * ramp);
      parts[size_t(calf[s])].targetRel = (kneeFlex * parts[size_t(calf[s])].birthRel).Normalized();
      parts[size_t(calf[s])].hasTarget = true;
      }
    }
  }

float RagdollFall::armTorqueFactor(size_t s) const {
  const float rampIn = smoothStep(age / 0.10f);
  if(armAt[s] >= 0.f) {
    // Smooth 0.35 s yield after hand/forearm contact (no abrupt cliff!).
    const float u = std::clamp((age - armAt[s]) / 0.35f, 0.f, 1.f);
    return rampIn * (1.f - smoothStep(u));
    }
  // Keep arms actively reaching during sustained mid-air free-fall (e.g. 15 m cliff),
  // only timing out once no-touch grounded/slow time exceeds 0.75 s (or 4 s void cap).
  if(inFreeFall)
    return rampIn;
  if(noTouchTime > 0.75f) {
    const float u = std::clamp((noTouchTime - 0.75f) / 0.35f, 0.f, 1.f);
    return rampIn * (1.f - smoothStep(u));
    }
  return rampIn;
  }

float RagdollFall::neckTorqueFactor() const {
  const float rampIn = smoothStep(age / 0.08f);
  // Hold chin tuck through the full pelvis->upper-back roll (+0.35 s after first torso touch),
  // and throughout mid-air high-fall free-fall until landing.
  if(torsoAt >= 0.f) {
    const float releaseStart = torsoAt + 0.35f;
    if(age <= releaseStart)
      return rampIn;
    const float u = std::clamp((age - releaseStart) / 0.35f, 0.f, 1.f);
    return rampIn * (1.f - smoothStep(u));
    }
  if(inFreeFall)
    return rampIn;
  if(noTouchTime <= 1.00f)
    return rampIn;
  const float u = std::clamp((noTouchTime - 1.00f) / 0.35f, 0.f, 1.f);
  return rampIn * (1.f - smoothStep(u));
  }

float RagdollFall::legTorqueFactor() const {
  // Tuck smoothly during first 0.12 s, then release over 0.25 s (spec 4.4).
  if(age <= 0.12f)
    return smoothStep(age / 0.08f);
  const float u = std::clamp((age - 0.12f) / 0.25f, 0.f, 1.f);
  return 1.f - smoothStep(u);
  }

float RagdollFall::spineTorqueFactor() const {
  if(torsoAt >= 0.f) {
    const float releaseStart = torsoAt + 0.30f;
    if(age <= releaseStart)
      return 1.f;
    const float u = std::clamp((age - releaseStart) / 0.35f, 0.f, 1.f);
    return 1.f - smoothStep(u);
    }
  if(inFreeFall)
    return 1.f;
  if(noTouchTime <= 0.85f)
    return 1.f;
  const float u = std::clamp((noTouchTime - 0.85f) / 0.35f, 0.f, 1.f);
  return 1.f - smoothStep(u);
  }

void RagdollFall::update(float deltaSeconds,
                         const CollisionWorld& world,
                         const Ragdoll& owner,
                         const JPH::Ragdoll& native,
                         const JPH::BodyInterface& bodies) {
  age += deltaSeconds;
  const JPH::Vec3 pv = bodies.GetLinearVelocity(native.GetBodyID(pelvisIdx));
  // Only sustained high-fall free-fall (> ~2 m drop, v_y < -6 m/s; standing falls stay > -4.5 m/s).
  inFreeFall = (torsoAt < 0.f && armAt[0] < 0.f && armAt[1] < 0.f && pv.GetY() < -6.0f && age < 4.0f);
  if(!inFreeFall)
    noTouchTime += deltaSeconds;
  predictContact(deltaSeconds, world, owner, native, bodies);
  solveArmTargets(native, bodies);
  solveNeckAndSpineTargets(native, bodies);
  solveLegTargets();
  }

void RagdollFall::drive(size_t part,
                        float objTorqueScale,
                        JPH::Quat& target,
                        float& torque,
                        float& hz,
                        float& damping) {
  if(braceKind == RagdollBrace::Kind::None || part >= parts.size())
    return;
  const auto& p = parts[part];
  const float nom = p.nominalTorque * objTorqueScale;
  if(p.hasTarget)
    target = p.targetRel;

  switch(p.group) {
    case Group::Arms: {
      if(p.side < 0)
        return;
      const size_t s = size_t(p.side);
      const float  w = armTorqueFactor(s);
      const bool   touched = armAt[s] >= 0.f;
      // Spec 4.4: pre-contact Reach-for-Ground (7 Hz, zeta 0.9);
      // post-contact eccentric Overdamped Shock Absorber (5 Hz logical, zeta 1.3, scaled by
      // loadFreqScale for Jolt's single-pair spring so elbows actually arrest torso momentum).
      const float logicalHz = touched ? 5.0f : 7.0f;
      hz      = touched ? (logicalHz * p.loadFreqScale) : logicalHz;
      damping = touched ? 1.3f : 0.9f;
      const bool isFore = (p.role == BoneRole::LeftLowerArm || p.role == BoneRole::RightLowerArm);
      const float mult  = touched ? (isFore ? 5.5f : 4.2f) : 1.8f;
      torque  = nom * mult * w;
      if(int(part) == upperArm[s]) {
        lastArmHz[s]     = logicalHz;
        lastArmDamp[s]   = damping;
        lastArmTorque[s] = torque;
        }
      break;
      }
    case Group::Neck: {
      const float w = neckTorqueFactor();
      hz      = 9.0f * p.loadFreqScale;
      damping = 1.25f;
      // Isometric chin-tuck bracing resists ~8-9g chest-stop whip (~45-55 N*m human peak neck flexion).
      torque  = std::max(nom * 5.0f, 38.f * objTorqueScale) * w;
      break;
      }
    case Group::Spine: {
      const float w = spineTorqueFactor();
      hz      = 7.0f * p.loadFreqScale;
      damping = 1.15f;
      torque  = nom * 2.2f * w;
      break;
      }
    case Group::Legs: {
      const float w = legTorqueFactor();
      hz      = 6.0f;
      damping = 1.0f;
      torque  = nom * 0.9f * w;
      break;
      }
    case Group::None:
      break;
    }
  }

float RagdollFall::elbowAngleDeg(const JPH::Ragdoll& native, const JPH::BodyInterface& bodies, size_t s) const {
  const auto at = [&](int idx) { return JPH::Vec3(bodies.GetPosition(native.GetBodyID(idx))); };
  const JPH::Vec3 upper = at(forearm[s]) - at(upperArm[s]);
  const JPH::Vec3 lower = at(hand[s]) - at(forearm[s]);
  if(upper.LengthSq() < 1.e-8f || lower.LengthSq() < 1.e-8f)
    return -1.f;
  return std::acos(std::clamp(upper.Normalized().Dot(lower.Normalized()), -1.f, 1.f)) * RadToDeg;
  }

void RagdollFall::afterStep(const JPH::Ragdoll& native, const JPH::BodyInterface& bodies) {
  const uint64_t touched = touch.touched.exchange(0, std::memory_order_relaxed);
  const uint32_t speed   = touch.speedMmS.exchange(0, std::memory_order_relaxed);
  if(touched == 0)
    return;
  for(size_t s = 0; s < 2; ++s) {
    if(armAt[s] < 0.f && (touched & armMask[s]) != 0)
      armAt[s] = age;
    if(handAt[s] < 0.f && (touched & handMask[s]) != 0) {
      handAt[s]               = age;
      measures.elbowDeg[s]    = elbowAngleDeg(native, bodies, s);
      }
    }
  if(torsoAt < 0.f && (touched & torsoMask) != 0)
    torsoAt = age;
  if(headAt < 0.f && (touched & headMask) != 0) {
    headAt              = age;
    measures.headImpact = float(speed) * 0.001f;
    }
  }

RagdollBrace::Report RagdollFall::report() const {
  RagdollBrace::Report r = measures;
  const auto ms = [](float s) { return s >= 0.f ? s * 1000.f : -1.f; };
  for(size_t s = 0; s < 2; ++s) {
    r.handMs[s] = ms(handAt[s]);
    r.armMs[s]  = ms(armAt[s]);
    }
  r.torsoMs     = ms(torsoAt);
  r.handDepthCm = float(touch.depthUm.load(std::memory_order_relaxed)) * 1.e-4f;
  return r;
  }

RagdollFall::Probe RagdollFall::probe() const {
  Probe p;
  p.active         = braceKind != RagdollBrace::Kind::None;
  p.predictedHit   = pred.hit;
  p.timeToHit      = pred.timeToHit;
  p.hitPointM      = pred.pointM;
  p.hitNormal      = pred.normal;
  p.age            = age;
  p.chinTuckActive = chinTuckOn;
  p.headImpactMS   = measures.headImpact;
  for(size_t s = 0; s < 2; ++s) {
    p.armTouched[s]  = armAt[s] >= 0.f;
    p.armHz[s]       = lastArmHz[s];
    p.armDamping[s]  = lastArmDamp[s];
    p.armTorqueNm[s] = lastArmTorque[s];
    }
  return p;
  }
