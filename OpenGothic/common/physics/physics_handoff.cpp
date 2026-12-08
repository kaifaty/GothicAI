#include "physics_handoff.h"

#include <algorithm>
#include <cmath>

#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/skeletonprofile.h"

using namespace Tempest;

namespace {

bool isFiniteVec(const Vec3& v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
  }

Vec3 clampVel(Vec3 v, float maxSpeedCmS = 900.f) {
  if(!isFiniteVec(v))
    return {};
  const float len = v.length();
  if(len > maxSpeedCmS)
    v *= (maxSpeedCmS / len);
  return v;
  }

const Ragdoll::PartState* findPartForBone(const Ragdoll::State& st, size_t boneIdx) {
  if(boneIdx == SkeletonProfile::Invalid)
    return nullptr;
  for(const auto& p : st.parts) {
    if(size_t(p.bone) == boneIdx)
      return &p;
    }
  return nullptr;
  }

Vec3 partPositionCm(const Ragdoll::PartState& p) {
  const Vec3 t(p.transform.at(3, 0), p.transform.at(3, 1), p.transform.at(3, 2));
  if(isFiniteVec(t))
    return t;
  return p.centerOfMassMeters * 100.f;
  }

Vec3 partVelocityCmS(const Ragdoll::PartState& p) {
  if(isFiniteVec(p.linearVelocity) && p.linearVelocity.quadLength() > 1.e-6f)
    return clampVel(p.linearVelocity);
  if(isFiniteVec(p.linearVelocityMeters))
    return clampVel(p.linearVelocityMeters * 100.f);
  return {};
  }

} // namespace

PhysicsHandoffState::LocalKinematics PhysicsHandoffState::toActorLocal(float groundYCm) const {
  LocalKinematics out;
  if(!valid || !std::isfinite(facingYawRad) || !std::isfinite(groundYCm))
    return out;

  // OpenGothic LH Y-up facing convention:
  //   fwd   = (cos(yaw), 0, sin(yaw))  -> actor +Z
  //   right = (sin(yaw), 0, -cos(yaw)) -> actor +X
  // At yaw = pi/2 (angle = 90 deg, identity object matrix): fwd=(0,0,1), right=(1,0,0).
  const float cy = std::cos(facingYawRad);
  const float sy = std::sin(facingYawRad);
  const auto worldToLocal = [&](const Vec3& w) -> Vec3 {
    const float lx =  sy * w.x - cy * w.z;
    const float lz =  cy * w.x + sy * w.z;
    return Vec3(lx, w.y, lz);
    };

  const Vec3 pVelLoc = worldToLocal(clampVel(pelvisWorldVelCmS));
  out.pelvisVelXZCmS = Vec2(pVelLoc.x, pVelLoc.z);

  const Vec3 origin(pelvisWorldPosCm.x, groundYCm, pelvisWorldPosCm.z);
  out.leftFootPosCm  = worldToLocal(leftFootWorldPosCm  - origin);
  out.rightFootPosCm = worldToLocal(rightFootWorldPosCm - origin);
  out.leftFootVelCmS  = worldToLocal(clampVel(leftFootWorldVelCmS));
  out.rightFootVelCmS = worldToLocal(clampVel(rightFootWorldVelCmS));
  return out;
  }

PhysicsHandoffState PhysicsHandoffState::captureFromState(const Ragdoll::State& st, const Skeleton& skel,
                                                          float groundYCm, float facingYawRad, bool fromLying) {
  PhysicsHandoffState out;
  if(st.parts.empty() || !std::isfinite(groundYCm) || !std::isfinite(facingYawRad))
    return out;

  const size_t pelvisBone = skel.findRole(BoneRole::Pelvis);
  const Ragdoll::PartState* pelvis = findPartForBone(st, pelvisBone);
  if(pelvis == nullptr)
    pelvis = &st.parts[0];

  out.pelvisWorldPosCm  = partPositionCm(*pelvis);
  out.pelvisWorldVelCmS = partVelocityCmS(*pelvis);
  if(!isFiniteVec(out.pelvisWorldPosCm))
    return out;

  out.facingYawRad = facingYawRad;
  out.fromLying    = fromLying;

  const float sy = std::sin(facingYawRad);
  const float cy = std::cos(facingYawRad);
  const Vec3 right(sy, 0.f, -cy);

  auto fillFoot = [&](BoneRole footRole, BoneRole shinRole, float sideSign,
                      Vec3& outPos, Vec3& outVel, bool& outGrounded) {
    const Ragdoll::PartState* part = findPartForBone(st, skel.findRole(footRole));
    if(part == nullptr)
      part = findPartForBone(st, skel.findRole(shinRole));
    if(part != nullptr) {
      outPos = partPositionCm(*part);
      outVel = partVelocityCmS(*part);
      } else {
      // Fallback: nominal stance foot under pelvis.
      outPos = Vec3(out.pelvisWorldPosCm.x, groundYCm + 8.f, out.pelvisWorldPosCm.z) + right * (sideSign * 12.f);
      outVel = out.pelvisWorldVelCmS;
      }
    const float footAboveGround = outPos.y - groundYCm;
    const float footSpeed = outVel.length();
    outGrounded = (footAboveGround <= 18.f && footSpeed <= 90.f);
    };

  fillFoot(BoneRole::LeftFoot,  BoneRole::LeftCalf,  -1.f,
           out.leftFootWorldPosCm,  out.leftFootWorldVelCmS,  out.leftFootGrounded);
  fillFoot(BoneRole::RightFoot, BoneRole::RightCalf, +1.f,
           out.rightFootWorldPosCm, out.rightFootWorldVelCmS, out.rightFootGrounded);

  out.valid = true;
  return out;
  }

PhysicsHandoffState PhysicsHandoffState::captureFromRagdoll(const Ragdoll& body, const Skeleton& skel,
                                                            float groundYCm, float facingYawRad, bool fromLying) {
  if(!body.valid())
    return {};
  return captureFromState(body.state(), skel, groundYCm, facingYawRad, fromLying);
  }
