#include "parkour_skill_router.h"

#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Ragdoll/Ragdoll.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace Parkour {
namespace {

constexpr float Pi     = 3.14159265358979323846f;
constexpr float Deg2Rad = Pi / 180.f;

inline QuatWxyz quatNorm(QuatWxyz q) {
  const float n = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
  if(!std::isfinite(n) || n < 1.e-8f)
    return {1.f, 0.f, 0.f, 0.f};
  const float inv = 1.f / n;
  return {q.w * inv, q.x * inv, q.y * inv, q.z * inv};
  }

inline QuatWxyz quatConj(QuatWxyz q) {
  return {q.w, -q.x, -q.y, -q.z};
  }

inline QuatWxyz quatMul(QuatWxyz a, QuatWxyz b) {
  return {
    a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
    a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
    a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
    };
  }

inline Vec3f quatRotate(QuatWxyz q, Vec3f v) {
  const float tx = 2.f * (q.y * v.z - q.z * v.y);
  const float ty = 2.f * (q.z * v.x - q.x * v.z);
  const float tz = 2.f * (q.x * v.y - q.y * v.x);
  return {
    v.x + q.w * tx + (q.y * tz - q.z * ty),
    v.y + q.w * ty + (q.z * tx - q.x * tz),
    v.z + q.w * tz + (q.x * ty - q.y * tx),
    };
  }

inline Vec3f quatRotateInv(QuatWxyz q, Vec3f v) {
  return quatRotate(quatConj(q), v);
  }

inline float calcHeadingYaw(QuatWxyz q) {
  const float fx = 1.f - 2.f * (q.y * q.y + q.z * q.z);
  const float fy = 2.f * (q.x * q.y + q.w * q.z);
  return std::atan2(fy, fx);
  }

inline QuatWxyz headingQuat(float yaw) {
  return {std::cos(0.5f * yaw), 0.f, 0.f, std::sin(0.5f * yaw)};
  }

// Smooth 6D rotation representation matching Phase 1 train_parc_tracker._quat_to_rot6 (first 2 columns of R).
inline void quatToRot6(QuatWxyz q, float out[6]) {
  out[0] = 1.f - 2.f * (q.y * q.y + q.z * q.z);
  out[1] = 2.f * (q.x * q.y + q.w * q.z);
  out[2] = 2.f * (q.x * q.z - q.w * q.y);
  out[3] = 2.f * (q.x * q.y - q.w * q.z);
  out[4] = 1.f - 2.f * (q.x * q.x + q.z * q.z);
  out[5] = 2.f * (q.y * q.z + q.w * q.x);
  }

inline float sanitize(float v, float lo, float hi) {
  if(!std::isfinite(v))
    return 0.f;
  return std::clamp(v, lo, hi);
  }

inline Vec3f vecSub(Vec3f a, Vec3f b) {
  return {a.x - b.x, a.y - b.y, a.z - b.z};
  }

inline QuatWxyz eulerXYZToQuat(float rx, float ry, float rz) {
  const QuatWxyz qx{std::cos(0.5f * rx), std::sin(0.5f * rx), 0.f, 0.f};
  const QuatWxyz qy{std::cos(0.5f * ry), 0.f, std::sin(0.5f * ry), 0.f};
  const QuatWxyz qz{std::cos(0.5f * rz), 0.f, 0.f, std::sin(0.5f * rz)};
  return quatNorm(quatMul(quatMul(qx, qy), qz));
  }

inline void quatToEulerXYZ(QuatWxyz q, float& rx, float& ry, float& rz) {
  q = quatNorm(q);
  const float sinr = 2.f * (q.w * q.x + q.y * q.z);
  const float cosr = 1.f - 2.f * (q.x * q.x + q.y * q.y);
  rx = std::atan2(sinr, cosr);

  const float sinp = std::clamp(2.f * (q.w * q.y - q.z * q.x), -1.f, 1.f);
  ry = std::asin(sinp);

  const float siny = 2.f * (q.w * q.z + q.x * q.y);
  const float cosy = 1.f - 2.f * (q.y * q.y + q.z * q.z);
  rz = std::atan2(siny, cosy);
  }

} // namespace

const std::array<DofLimit, DofCount>& anatomicalLimitsRad() {
  static const std::array<DofLimit, DofCount> Limits = {{
    {-28.f * Deg2Rad,   28.f * Deg2Rad}, // 0:  abdomen_x
    {-18.f * Deg2Rad,   82.f * Deg2Rad}, // 1:  abdomen_y
    {-35.f * Deg2Rad,   35.f * Deg2Rad}, // 2:  abdomen_z
    {-32.f * Deg2Rad,   32.f * Deg2Rad}, // 3:  neck_x
    {-38.f * Deg2Rad,   48.f * Deg2Rad}, // 4:  neck_y
    {-45.f * Deg2Rad,   45.f * Deg2Rad}, // 5:  neck_z
    {-110.f * Deg2Rad, 100.f * Deg2Rad}, // 6:  right_shoulder_x
    {-75.f * Deg2Rad,   85.f * Deg2Rad}, // 7:  right_shoulder_y
    {-50.f * Deg2Rad,  145.f * Deg2Rad}, // 8:  right_shoulder_z
    {0.f * Deg2Rad,    145.f * Deg2Rad}, // 9:  right_elbow
    {-100.f * Deg2Rad, 110.f * Deg2Rad}, // 10: left_shoulder_x
    {-75.f * Deg2Rad,   85.f * Deg2Rad}, // 11: left_shoulder_y
    {-145.f * Deg2Rad,  50.f * Deg2Rad}, // 12: left_shoulder_z
    {-145.f * Deg2Rad,   0.f * Deg2Rad}, // 13: left_elbow
    {-50.f * Deg2Rad,   20.f * Deg2Rad}, // 14: right_hip_x
    {-135.f * Deg2Rad,  25.f * Deg2Rad}, // 15: right_hip_y
    {-40.f * Deg2Rad,   40.f * Deg2Rad}, // 16: right_hip_z
    {0.f * Deg2Rad,    150.f * Deg2Rad}, // 17: right_knee
    {-25.f * Deg2Rad,   25.f * Deg2Rad}, // 18: right_ankle_x
    {-45.f * Deg2Rad,   50.f * Deg2Rad}, // 19: right_ankle_y
    {-22.f * Deg2Rad,   22.f * Deg2Rad}, // 20: right_ankle_z
    {-20.f * Deg2Rad,   50.f * Deg2Rad}, // 21: left_hip_x
    {-135.f * Deg2Rad,  25.f * Deg2Rad}, // 22: left_hip_y
    {-40.f * Deg2Rad,   40.f * Deg2Rad}, // 23: left_hip_z
    {0.f * Deg2Rad,    150.f * Deg2Rad}, // 24: left_knee
    {-25.f * Deg2Rad,   25.f * Deg2Rad}, // 25: left_ankle_x
    {-45.f * Deg2Rad,   50.f * Deg2Rad}, // 26: left_ankle_y
    {-22.f * Deg2Rad,   22.f * Deg2Rad}, // 27: left_ankle_z
    }};
  return Limits;
  }

const std::array<float, DofCount>& standPoseQ() {
  static const std::array<float, DofCount> Pose = {{
    0.f, 0.02f, 0.f,
    0.f, 0.f, 0.f,
    1.35f, 0.f, 0.08f, 0.22f,
    -1.35f, 0.f, -0.08f, -0.22f,
    -0.05f, -0.06f, 0.f, 0.12f,
    0.05f, -0.06f, 0.f,
    0.05f, -0.06f, 0.f, 0.12f,
    -0.05f, -0.06f, 0.f,
    }};
  return Pose;
  }

const std::array<JointPdParams, DofCount>& jointPdTable() {
  static const JointPdParams Abdomen  = {1000.f, 100.f, 340.f};
  static const JointPdParams Neck     = { 100.f,  10.f,  70.f};
  static const JointPdParams Shoulder = { 400.f,  40.f, 240.f};
  static const JointPdParams Elbow    = { 300.f,  30.f, 180.f};
  static const JointPdParams Hip      = { 500.f,  50.f, 360.f};
  static const JointPdParams Knee     = { 500.f,  50.f, 320.f};
  static const JointPdParams Ankle    = { 400.f,  40.f, 220.f};
  static const std::array<JointPdParams, DofCount> Table = {{
    Abdomen, Abdomen, Abdomen,
    Neck, Neck, Neck,
    Shoulder, Shoulder, Shoulder, Elbow,
    Shoulder, Shoulder, Shoulder, Elbow,
    Hip, Hip, Hip, Knee, Ankle, Ankle, Ankle,
    Hip, Hip, Hip, Knee, Ankle, Ankle, Ankle,
    }};
  return Table;
  }

JointPdParams jointPdForRole(BoneRole role) {
  switch(role) {
    case BoneRole::Spine:
    case BoneRole::Spine1:
    case BoneRole::Chest:
    case BoneRole::UpperChest:
      return {1000.f, 100.f, 340.f};
    case BoneRole::Neck:
    case BoneRole::Head:
      return {100.f, 10.f, 70.f};
    case BoneRole::RightUpperArm:
    case BoneRole::LeftUpperArm:
      return {400.f, 40.f, 240.f};
    case BoneRole::RightLowerArm:
    case BoneRole::LeftLowerArm:
      return {300.f, 30.f, 180.f};
    case BoneRole::RightThigh:
    case BoneRole::LeftThigh:
      return {500.f, 50.f, 360.f};
    case BoneRole::RightCalf:
    case BoneRole::LeftCalf:
      return {500.f, 50.f, 320.f};
    case BoneRole::RightFoot:
    case BoneRole::LeftFoot:
      return {400.f, 40.f, 220.f};
    default:
      return {150.f, 15.f, 120.f};
    }
  }

void SkillRouter::registerPack(std::shared_ptr<const SmallNet::ParkourNet> pack) {
  if(!pack)
    return;
  const uint8_t bit = pack->skillBit();
  if(bit < MaxSkills)
    packs[bit] = std::move(pack);
  }

void SkillRouter::setLocoClips(std::shared_ptr<const SmallNet::ParkourClipBank> bank) {
  if(bank && bank->isLoco())
    locoBank = std::move(bank);
  }

void SkillRouter::setParkourClips(std::shared_ptr<const SmallNet::ParkourClipBank> bank) {
  if(bank && bank->isParkour())
    parkourBank = std::move(bank);
  }

bool SkillRouter::hasPack(uint8_t skillBit) const {
  return skillBit < MaxSkills && packs[skillBit] != nullptr;
  }

size_t SkillRouter::registeredPackCount() const {
  size_t count = 0;
  for(const auto& p : packs)
    if(p)
      ++count;
  return count;
  }

void SkillRouter::setSkillEnabled(SkillBit bit, bool enabled) {
  if(bit == SkillBit::Loco)
    return; // Base locomotion is always available.
  const uint64_t mask = skillMask(bit);
  if(enabled)
    skillMaskBits |= mask;
  else
    skillMaskBits &= ~mask;
  }

bool SkillRouter::requestManeuver(ManeuverKind kind, float obstacleHeightM,
                                  const Vec3f& anchorPosPolicy, float anchorYawRad) {
  if(maneuverActive || !parkourBank)
    return false;
  const int32_t cid = parkourBank->selectParkourClip(skillMaskBits, uint8_t(kind), obstacleHeightM);
  if(cid < 0)
    return false;
  const auto& meta = parkourBank->parkourClip(size_t(cid));
  if(!hasPack(meta.skillBit))
    return false;

  maneuverActive    = true;
  maneuverClipId    = uint32_t(cid);
  curManeuverFrame  = 0;
  maneuverAnchorPos = anchorPosPolicy;
  maneuverAnchorYaw = anchorYawRad;
  curSkillBit       = meta.skillBit;
  crossfadeLeft     = CrossfadeFrames;
  inertializeLeft   = 0;
  return true;
  }

void SkillRouter::resetToLoco(const BodyObservationInput& state) {
  maneuverActive  = false;
  curSkillBit     = uint8_t(SkillBit::Loco);
  inertializeLeft = 0;
  crossfadeLeft   = 0;
  hasPrevTarget   = false;
  locoSinceMatch  = 999;

  locoAnchorPos = {state.rootPos.x, state.rootPos.y, state.groundZ};
  locoAnchorYaw = calcHeadingYaw(quatNorm(state.rootRotWxyz));

  locoClipId = 0;
  locoFrame  = 0;
  if(locoBank && locoBank->clipCount() > 0) {
    for(size_t i = 0; i < locoBank->clipCount(); ++i) {
      if(locoBank->locoClip(i).kind == 0) {
        locoClipId = uint32_t(i);
        break;
        }
      }
    const auto f0 = locoBank->sampleFrame(locoClipId, 0);
    locoAnchorClipX   = f0.rootPos[0];
    locoAnchorClipY   = f0.rootPos[1];
    locoAnchorClipYaw = calcHeadingYaw({f0.rootRotWxyz[0], f0.rootRotWxyz[1], f0.rootRotWxyz[2], f0.rootRotWxyz[3]});
    }
  }

void SkillRouter::sampleHeightmap(const Vec3f& rootPos, float yawRad, const GroundHeightFn& groundZ,
                                  std::array<float, HfSize * HfSize>& outHf) {
  const float cy = std::cos(yawRad);
  const float sy = std::sin(yawRad);
  for(size_t ix = 0; ix < HfSize; ++ix) {
    const float lx = -0.6f + 0.1f * float(ix); // [-0.6, 1.4] step 0.10 m
    for(size_t iy = 0; iy < HfSize; ++iy) {
      const float ly = -1.0f + 0.1f * float(iy); // [-1.0, 1.0] step 0.10 m
      const float wx = rootPos.x + cy * lx - sy * ly;
      const float wy = rootPos.y + sy * lx + cy * ly;
      const float gz = groundZ ? groundZ(wx, wy) : 0.f;
      outHf[ix * HfSize + iy] = sanitize(gz - rootPos.z, -2.0f, 2.5f);
      }
    }
  }

void SkillRouter::buildObservation(const BodyObservationInput& state,
                                   const std::array<SmallNet::ParkourClipBank::Frame, 6>& futureRefs,
                                   std::array<float, SmallNet::ParkourNet::VecDim>& outVecObs) {
  size_t cursor = 0;
  auto push = [&](float v) {
    outVecObs[cursor++] = sanitize(v, -10.f, 10.f);
    };

  const QuatWxyz rootQ = quatNorm(state.rootRotWxyz);
  const float yaw = calcHeadingYaw(rootQ);
  const QuatWxyz qHeadInv = headingQuat(-yaw);

  // [0] h_rel
  push(sanitize(state.rootPos.z - state.groundZ, -1.0f, 2.5f));
  // [1..3] up_loc = quat_rotate_inv(rootQ, (0, 0, 1))
  const Vec3f upLoc = quatRotateInv(rootQ, {0.f, 0.f, 1.f});
  push(upLoc.x); push(upLoc.y); push(upLoc.z);
  // [4..6] linvel_loc
  const Vec3f lvLoc = quatRotate(qHeadInv, state.rootLinVel);
  push(sanitize(lvLoc.x, -8.f, 8.f));
  push(sanitize(lvLoc.y, -8.f, 8.f));
  push(sanitize(lvLoc.z, -8.f, 8.f));
  // [7..9] angvel_loc
  const Vec3f avLoc = quatRotate(qHeadInv, state.rootAngVelW);
  push(sanitize(avLoc.x, -15.f, 15.f));
  push(sanitize(avLoc.y, -15.f, 15.f));
  push(sanitize(avLoc.z, -15.f, 15.f));
  // [10..37] dof_pos
  for(size_t i = 0; i < DofCount; ++i)
    push(state.dofPos[i]);
  // [38..65] dof_vel * 0.1
  for(size_t i = 0; i < DofCount; ++i)
    push(state.dofVel[i] * 0.1f);
  // [66..83] key_loc (6 key bodies in heading-local frame)
  std::array<float, 18> keyLoc{};
  for(size_t k = 0; k < KeyCount; ++k) {
    const Vec3f rel = vecSub(state.bodyPosW[KeyBodyIndices[k]], state.rootPos);
    const Vec3f loc = quatRotate(qHeadInv, rel);
    keyLoc[k * 3 + 0] = loc.x;
    keyLoc[k * 3 + 1] = loc.y;
    keyLoc[k * 3 + 2] = loc.z;
    push(loc.x); push(loc.y); push(loc.z);
    }
  // [84..87] 4 end-effector contact flags
  for(size_t i = 0; i < 4; ++i)
    push(state.eeContact[i] > 0.5f ? 1.f : 0.f);

  // [88..435] 6 future reference steps x 58 dims = 348 dims
  const QuatWxyz rootQConj = quatConj(rootQ);
  for(size_t s = 0; s < 6; ++s) {
    const auto& rf = futureRefs[s];
    const Vec3f rpT{rf.rootPos[0], rf.rootPos[1], rf.rootPos[2]};
    const QuatWxyz rrT = quatNorm({rf.rootRotWxyz[0], rf.rootRotWxyz[1], rf.rootRotWxyz[2], rf.rootRotWxyz[3]});
    const Vec3f lvT{rf.linVel[0], rf.linVel[1], rf.linVel[2]};

    const Vec3f relRp = quatRotate(qHeadInv, vecSub(rpT, state.rootPos));
    push(sanitize(relRp.x, -4.f, 4.f));
    push(sanitize(relRp.y, -4.f, 4.f));
    push(sanitize(relRp.z, -4.f, 4.f));

    const QuatWxyz relQ = quatMul(rootQConj, rrT);
    float rot6[6];
    quatToRot6(relQ, rot6);
    for(float r : rot6)
      push(r);

    const Vec3f relLv = quatRotate(qHeadInv, lvT);
    push(sanitize(relLv.x, -6.f, 6.f));
    push(sanitize(relLv.y, -6.f, 6.f));
    push(sanitize(relLv.z, -6.f, 6.f));

    for(size_t i = 0; i < DofCount; ++i)
      push(sanitize(rf.dofPos[i] - state.dofPos[i], -3.5f, 3.5f));

    const float refYaw = calcHeadingYaw(rrT);
    const QuatWxyz qRefToHead = headingQuat(refYaw - yaw);
    for(size_t k = 0; k < KeyCount; ++k) {
      const Vec3f kl{rf.keyLocal[k * 3 + 0], rf.keyLocal[k * 3 + 1], rf.keyLocal[k * 3 + 2]};
      const Vec3f klH = quatRotate(qRefToHead, kl);
      push(sanitize(klH.x - keyLoc[k * 3 + 0], -2.5f, 2.5f));
      push(sanitize(klH.y - keyLoc[k * 3 + 1], -2.5f, 2.5f));
      push(sanitize(klH.z - keyLoc[k * 3 + 2], -2.5f, 2.5f));
      }
    }
  }

SmallNet::ParkourClipBank::Frame SkillRouter::evaluateLocoRef(int32_t stepOffset,
                                                              const BodyObservationInput& state) const {
  SmallNet::ParkourClipBank::Frame out;
  if(!locoBank || locoBank->clipCount() == 0) {
    out.rootPos = {state.rootPos.x, state.rootPos.y, state.groundZ + 0.8789f};
    const QuatWxyz hq = headingQuat(locoAnchorYaw);
    out.rootRotWxyz = {hq.w, hq.x, hq.y, hq.z};
    out.dofPos = standPoseQ();
    return out;
    }

  const auto f = locoBank->sampleFrame(locoClipId, locoFrame + stepOffset);
  const float dYaw = locoAnchorYaw - locoAnchorClipYaw;
  const float c = std::cos(dYaw);
  const float s = std::sin(dYaw);
  const float dx = f.rootPos[0] - locoAnchorClipX;
  const float dy = f.rootPos[1] - locoAnchorClipY;

  out.rootPos[0] = locoAnchorPos.x + c * dx - s * dy;
  out.rootPos[1] = locoAnchorPos.y + s * dx + c * dy;
  out.rootPos[2] = locoAnchorPos.z + f.rootPos[2];

  const QuatWxyz fq = quatNorm({f.rootRotWxyz[0], f.rootRotWxyz[1], f.rootRotWxyz[2], f.rootRotWxyz[3]});
  const QuatWxyz rq = quatMul(headingQuat(dYaw), fq);
  out.rootRotWxyz = {rq.w, rq.x, rq.y, rq.z};

  out.linVel[0] = c * f.linVel[0] - s * f.linVel[1];
  out.linVel[1] = s * f.linVel[0] + c * f.linVel[1];
  out.linVel[2] = f.linVel[2];
  out.dofPos    = f.dofPos;
  out.keyLocal  = f.keyLocal;

  // Apply 10-frame quadratic inertialization decay right after a parkour -> loco handoff.
  if(inertializeLeft > 0) {
    const int32_t rem = std::max(0, inertializeLeft - stepOffset);
    if(rem > 0) {
      const float u = float(rem) / float(InertializeFrames);
      const float w = u * u;
      out.rootPos[2] += w * inertializeDeltaZ;
      for(size_t i = 0; i < DofCount; ++i)
        out.dofPos[i] += w * inertializeDeltaDp[i];
      }
    }
  return out;
  }

SmallNet::ParkourClipBank::Frame SkillRouter::evaluateManeuverRef(int32_t stepOffset) const {
  const auto& meta = parkourBank->parkourClip(maneuverClipId);
  const int32_t idx = curManeuverFrame + stepOffset;
  auto f = parkourBank->sampleFrame(maneuverClipId, idx);
  const int32_t clen = int32_t(meta.length);

  if(idx >= clen) {
    const float a = std::min(1.f, float(idx - clen) / 10.f);
    const auto& standQ = standPoseQ();
    for(size_t i = 0; i < DofCount; ++i)
      f.dofPos[i] = (1.f - a) * f.dofPos[i] + a * standQ[i];
    f.linVel[0] *= (1.f - a);
    f.linVel[1] *= (1.f - a);
    f.linVel[2] *= (1.f - a);
    const float targetZ = (meta.scenario >= 2 ? meta.obstacleH : 0.f) + parkourBank->standPelvisZ();
    f.rootPos[2] = (1.f - a) * f.rootPos[2] + a * targetZ;
    const QuatWxyz hq = headingQuat(calcHeadingYaw({f.rootRotWxyz[0], f.rootRotWxyz[1], f.rootRotWxyz[2], f.rootRotWxyz[3]}));
    f.rootRotWxyz = {hq.w, hq.x, hq.y, hq.z};
    }

  const float c = std::cos(maneuverAnchorYaw);
  const float s = std::sin(maneuverAnchorYaw);
  const QuatWxyz qYaw = headingQuat(maneuverAnchorYaw);

  SmallNet::ParkourClipBank::Frame out;
  out.rootPos[0] = maneuverAnchorPos.x + c * f.rootPos[0] - s * f.rootPos[1];
  out.rootPos[1] = maneuverAnchorPos.y + s * f.rootPos[0] + c * f.rootPos[1];
  out.rootPos[2] = maneuverAnchorPos.z + f.rootPos[2];

  const QuatWxyz rq = quatMul(qYaw, quatNorm({f.rootRotWxyz[0], f.rootRotWxyz[1], f.rootRotWxyz[2], f.rootRotWxyz[3]}));
  out.rootRotWxyz = {rq.w, rq.x, rq.y, rq.z};
  out.linVel[0]   = c * f.linVel[0] - s * f.linVel[1];
  out.linVel[1]   = s * f.linVel[0] + c * f.linVel[1];
  out.linVel[2]   = f.linVel[2];
  out.dofPos      = f.dofPos;
  out.keyLocal    = f.keyLocal;
  return out;
  }

void SkillRouter::beginImmediateLocoHandoff(const BodyObservationInput& state, const StepCommand& cmd) {
  maneuverActive = false;
  curSkillBit    = uint8_t(SkillBit::Loco);
  crossfadeLeft  = CrossfadeFrames;

  const QuatWxyz rootQ = quatNorm(state.rootRotWxyz);
  const float yaw = calcHeadingYaw(rootQ);
  locoAnchorPos = {state.rootPos.x, state.rootPos.y, state.groundZ};
  locoAnchorYaw = cmd.hasDesiredYaw ? cmd.desiredYaw : yaw;
  locoSinceMatch = 0;

  if(locoBank && locoBank->clipCount() > 0) {
    const float desSpd = std::hypot(cmd.desiredVelX, cmd.desiredVelY);
    const float cy = std::cos(-yaw);
    const float sy = std::sin(-yaw);
    const float desLocX = cy * cmd.desiredVelX - sy * cmd.desiredVelY;
    const float desLocY = sy * cmd.desiredVelX + cy * cmd.desiredVelY;
    const float curLocX = cy * state.rootLinVel.x - sy * state.rootLinVel.y;
    const float curLocY = sy * state.rootLinVel.x + cy * state.rootLinVel.y;

    std::array<float, SmallNet::ParkourClipBank::FeatDim> qf{};
    qf[0] = desLocX * 0.20f; qf[1] = desLocY * 0.20f;
    qf[2] = desLocX * 0.40f; qf[3] = desLocY * 0.40f;
    qf[4] = desLocX;         qf[5] = desLocY;
    qf[6] = curLocX;         qf[7] = curLocY;

    const QuatWxyz qHeadInv = headingQuat(-yaw);
    const Vec3f rfLoc = quatRotate(qHeadInv, vecSub(state.bodyPosW[11], state.rootPos));
    const Vec3f lfLoc = quatRotate(qHeadInv, vecSub(state.bodyPosW[14], state.rootPos));
    qf[12] = rfLoc.x; qf[13] = rfLoc.y; qf[14] = rfLoc.z;
    qf[15] = lfLoc.x; qf[16] = lfLoc.y; qf[17] = lfLoc.z;
    qf[24] = state.dofPos[15]; qf[25] = state.dofPos[17];
    qf[26] = state.dofPos[22]; qf[27] = state.dofPos[24];

    SmallNet::ParkourClipBank::LocoQueryFilter flt;
    if(desSpd < 0.20f)
      flt.allowedKindMask = (1u << 0); // calm stand immediately
    else if(desSpd < 2.2f)
      flt.allowedKindMask = (1u << 1) | (1u << 2); // start_walk / walk
    else
      flt.allowedKindMask = (1u << 4) | (1u << 5); // start_run / run

    const auto match = locoBank->queryLoco(qf, flt);
    if(match.valid) {
      locoClipId = match.clipId;
      locoFrame  = int32_t(match.frame);
      } else {
      locoClipId = 0;
      locoFrame  = 0;
      }
    const auto f0 = locoBank->sampleFrame(locoClipId, locoFrame);
    locoAnchorClipX   = f0.rootPos[0];
    locoAnchorClipY   = f0.rootPos[1];
    locoAnchorClipYaw = calcHeadingYaw({f0.rootRotWxyz[0], f0.rootRotWxyz[1], f0.rootRotWxyz[2], f0.rootRotWxyz[3]});

    // Seed 10-frame quadratic inertialization from physical pose into matched loco pose.
    inertializeLeft   = InertializeFrames;
    inertializeDeltaZ = state.rootPos.z - (state.groundZ + f0.rootPos[2]);
    for(size_t i = 0; i < DofCount; ++i)
      inertializeDeltaDp[i] = state.dofPos[i] - f0.dofPos[i];
    }
  }

StepOutput SkillRouter::step(const BodyObservationInput& state, const StepCommand& cmd) {
  StepOutput out;

  // 1-stage immediate upright handoff from maneuver -> loco (eliminates the 35-frame 2-stage pause!).
  if(maneuverActive && parkourBank) {
    const auto& meta = parkourBank->parkourClip(maneuverClipId);
    const int32_t clen = int32_t(meta.length);
    const Vec3f upLoc = quatRotateInv(quatNorm(state.rootRotWxyz), {0.f, 0.f, 1.f});
    const float hRel  = state.rootPos.z - state.groundZ;
    const bool uprightDone = (curManeuverFrame >= clen && upLoc.z >= 0.85f && hRel >= 0.72f);
    const bool timedOut    = (curManeuverFrame >= clen + MaxOvertimeFrames);
    if(uprightDone || timedOut) {
      beginImmediateLocoHandoff(state, cmd);
      out.handoffJustOccurred = true;
      }
    }

  // Periodic Motion Matching refresh while in locomotion.
  if(!maneuverActive && locoBank && locoBank->clipCount() > 0) {
    ++locoSinceMatch;
    const auto& cm = locoBank->locoClip(locoClipId);
    const bool nearEnd = (locoFrame + 32 >= int32_t(cm.length));
    if(locoSinceMatch >= 6 || nearEnd) {
      const float yaw = calcHeadingYaw(quatNorm(state.rootRotWxyz));
      const float desSpd = std::hypot(cmd.desiredVelX, cmd.desiredVelY);
      const float cy = std::cos(-yaw);
      const float sy = std::sin(-yaw);
      const float desLocX = cy * cmd.desiredVelX - sy * cmd.desiredVelY;
      const float desLocY = sy * cmd.desiredVelX + cy * cmd.desiredVelY;
      const float curLocX = cy * state.rootLinVel.x - sy * state.rootLinVel.y;
      const float curLocY = sy * state.rootLinVel.x + cy * state.rootLinVel.y;

      std::array<float, SmallNet::ParkourClipBank::FeatDim> qf{};
      qf[0] = desLocX * 0.20f; qf[1] = desLocY * 0.20f;
      qf[2] = desLocX * 0.40f; qf[3] = desLocY * 0.40f;
      qf[4] = desLocX;         qf[5] = desLocY;
      qf[6] = curLocX;         qf[7] = curLocY;

      SmallNet::ParkourClipBank::LocoQueryFilter flt;
      flt.curClip  = int32_t(locoClipId);
      flt.curFrame = locoFrame;
      if(desSpd < 0.15f)
        flt.allowedKindMask = (1u << 0) | (1u << 3) | (1u << 6);
      else if(desSpd < 2.2f)
        flt.allowedKindMask = (1u << 1) | (1u << 2);
      else
        flt.allowedKindMask = (1u << 4) | (1u << 5);

      const auto match = locoBank->queryLoco(qf, flt);
      if(match.valid && (match.clipId != locoClipId || std::abs(int32_t(match.frame) - locoFrame) > 3)) {
        locoClipId = match.clipId;
        locoFrame  = int32_t(match.frame);
        locoAnchorPos = {state.rootPos.x, state.rootPos.y, state.groundZ};
        locoAnchorYaw = cmd.hasDesiredYaw ? cmd.desiredYaw : yaw;
        const auto f0 = locoBank->sampleFrame(locoClipId, locoFrame);
        locoAnchorClipX   = f0.rootPos[0];
        locoAnchorClipY   = f0.rootPos[1];
        locoAnchorClipYaw = calcHeadingYaw({f0.rootRotWxyz[0], f0.rootRotWxyz[1], f0.rootRotWxyz[2], f0.rootRotWxyz[3]});
        }
      locoSinceMatch = 0;
      }
    }

  const auto& activePack = packs[curSkillBit];
  if(!activePack)
    return out;

  // Gather 6 future reference frames (1-second lookahead).
  std::array<SmallNet::ParkourClipBank::Frame, 6> futureRefs{};
  for(size_t i = 0; i < 6; ++i) {
    futureRefs[i] = maneuverActive
      ? evaluateManeuverRef(TargetObsSteps[i])
      : evaluateLocoRef(TargetObsSteps[i], state);
    }

  std::array<float, SmallNet::ParkourNet::VecDim> vecObs{};
  buildObservation(state, futureRefs, vecObs);

  // Locomotion uses flat relative heightmap (matching Phase 1 M1120 training); parkour uses real 21x21 grid.
  std::array<float, HfSize * HfSize> hf{};
  if(!maneuverActive) {
    const float flatVal = sanitize(-(state.rootPos.z - state.groundZ), -2.0f, 2.5f);
    hf.fill(flatVal);
    } else {
    hf = state.heightmap;
    }

  // Evaluate ONLY the 1 active skill pack!
  activePack->evaluate(vecObs.data(), hf.data(), out.rawAction.data(), ws);

  // Compute clamped target_q = dp_next + action_scale * action.
  const auto& limits = anatomicalLimitsRad();
  const float scale  = activePack->actionScale();
  const auto& nextRef = futureRefs[0]; // step +1
  for(size_t i = 0; i < DofCount; ++i) {
    const float raw = nextRef.dofPos[i] + scale * out.rawAction[i];
    out.targetDofPos[i] = std::clamp(raw, limits[i].minRad, limits[i].maxRad);
    }

  // Smooth 5-frame target_q crossfade across domain switches.
  if(crossfadeLeft > 0 && hasPrevTarget) {
    const float alpha = float(CrossfadeFrames - crossfadeLeft + 1) / float(CrossfadeFrames);
    for(size_t i = 0; i < DofCount; ++i)
      out.targetDofPos[i] = (1.f - alpha) * prevTargetQ[i] + alpha * out.targetDofPos[i];
    --crossfadeLeft;
    }

  prevTargetQ   = out.targetDofPos;
  hasPrevTarget = true;

  if(maneuverActive) {
    ++curManeuverFrame;
    } else {
    ++locoFrame;
    if(inertializeLeft > 0)
      --inertializeLeft;
    }

  out.activeSkillBit = curSkillBit;
  out.inManeuver     = maneuverActive;
  out.valid          = true;
  return out;
  }

void JoltActiveDriver::bind(const std::vector<BoneRole>& partRoles) {
  boundCount = 0;
  for(size_t ci = 0; ci < BodyCount; ++ci) {
    bindings[ci] = {-1, CanonicalRoles[ci]};
    for(size_t pi = 0; pi < partRoles.size(); ++pi) {
      if(partRoles[pi] == CanonicalRoles[ci]) {
        bindings[ci].joltPartIndex = int32_t(pi);
        ++boundCount;
        break;
        }
      }
    }
  // Fallback: map Spine to Chest slot if a simplified rig lacks Chest.
  if(bindings[1].joltPartIndex < 0) {
    for(size_t pi = 0; pi < partRoles.size(); ++pi) {
      if(partRoles[pi] == BoneRole::Spine || partRoles[pi] == BoneRole::Spine1) {
        bindings[1].joltPartIndex = int32_t(pi);
        ++boundCount;
        break;
        }
      }
    }
  }

bool JoltActiveDriver::extractObservation(const JPH::Ragdoll& ragdoll,
                                          const JPH::PhysicsSystem& system,
                                          const SkillRouter::GroundHeightFn& groundHeightPolicyZ,
                                          BodyObservationInput& outObs) const {
  if(bindings[0].joltPartIndex < 0)
    return false;

  const auto& bi = system.GetBodyInterfaceNoLock();
  const auto bodyOf = [&](size_t ci) -> JPH::BodyID {
    const int32_t pi = bindings[ci].joltPartIndex;
    if(pi < 0 || size_t(pi) >= ragdoll.GetBodyCount())
      return JPH::BodyID();
    return ragdoll.GetBodyID(pi);
    };

  const JPH::BodyID pelvisId = bodyOf(0);
  if(pelvisId.IsInvalid())
    return false;

  JPH::RVec3 pPos;
  JPH::Quat  pRot;
  bi.GetPositionAndRotation(pelvisId, pPos, pRot);
  const JPH::Vec3 pLin = bi.GetLinearVelocity(pelvisId);
  const JPH::Vec3 pAng = bi.GetAngularVelocity(pelvisId);

  outObs.rootPos     = joltToPolicyVec(JPH::Vec3(pPos));
  outObs.rootRotWxyz = joltToPolicyQuat(pRot);
  outObs.rootLinVel  = joltToPolicyVec(pLin);
  outObs.rootAngVelW = joltToPolicyVec(pAng);
  outObs.groundZ     = groundHeightPolicyZ ? groundHeightPolicyZ(outObs.rootPos.x, outObs.rootPos.y) : 0.f;

  std::array<QuatWxyz, BodyCount> bodyRotPolicy{};
  std::array<Vec3f, BodyCount>    bodyAngVelPolicy{};
  for(size_t ci = 0; ci < BodyCount; ++ci) {
    const JPH::BodyID id = bodyOf(ci);
    if(id.IsInvalid()) {
      outObs.bodyPosW[ci] = outObs.rootPos;
      bodyRotPolicy[ci]   = outObs.rootRotWxyz;
      continue;
      }
    JPH::RVec3 bp;
    JPH::Quat  br;
    bi.GetPositionAndRotation(id, bp, br);
    outObs.bodyPosW[ci]  = joltToPolicyVec(JPH::Vec3(bp));
    bodyRotPolicy[ci]    = joltToPolicyQuat(br);
    bodyAngVelPolicy[ci] = joltToPolicyVec(bi.GetAngularVelocity(id));
    }

  // Relative joint Euler angles & angular velocities for the 12 actuated joints (28 DoF).
  auto read3Dof = [&](size_t parentCi, size_t childCi, size_t dofOffset) {
    const QuatWxyz relQ = quatMul(quatConj(bodyRotPolicy[parentCi]), bodyRotPolicy[childCi]);
    float rx = 0.f, ry = 0.f, rz = 0.f;
    quatToEulerXYZ(relQ, rx, ry, rz);
    outObs.dofPos[dofOffset + 0] = rx;
    outObs.dofPos[dofOffset + 1] = ry;
    outObs.dofPos[dofOffset + 2] = rz;

    const Vec3f relW = quatRotateInv(bodyRotPolicy[parentCi],
                                     vecSub(bodyAngVelPolicy[childCi], bodyAngVelPolicy[parentCi]));
    outObs.dofVel[dofOffset + 0] = relW.x;
    outObs.dofVel[dofOffset + 1] = relW.y;
    outObs.dofVel[dofOffset + 2] = relW.z;
    };
  auto read1DofY = [&](size_t parentCi, size_t childCi, size_t dofIdx) {
    const QuatWxyz relQ = quatMul(quatConj(bodyRotPolicy[parentCi]), bodyRotPolicy[childCi]);
    float rx = 0.f, ry = 0.f, rz = 0.f;
    quatToEulerXYZ(relQ, rx, ry, rz);
    outObs.dofPos[dofIdx] = ry;
    const Vec3f relW = quatRotateInv(bodyRotPolicy[parentCi],
                                     vecSub(bodyAngVelPolicy[childCi], bodyAngVelPolicy[parentCi]));
    outObs.dofVel[dofIdx] = relW.y;
    };

  read3Dof(0, 1, 0);   // abdomen (pelvis -> chest)
  read3Dof(1, 2, 3);   // neck (chest -> head)
  read3Dof(1, 3, 6);   // right shoulder
  read1DofY(3, 4, 9);  // right elbow
  read3Dof(1, 6, 10);  // left shoulder
  read1DofY(6, 7, 13); // left elbow
  read3Dof(0, 9, 14);  // right hip
  read1DofY(9, 10, 17); // right knee
  read3Dof(10, 11, 18); // right ankle
  read3Dof(0, 12, 21);  // left hip
  read1DofY(12, 13, 24); // left knee
  read3Dof(13, 14, 25); // left ankle

  // 4 end-effector ground contacts (RHand, LHand, RFoot, LFoot < 6.2 cm above surface).
  for(size_t i = 0; i < 4; ++i) {
    const Vec3f ep = outObs.bodyPosW[EndEffectorIndices[i]];
    const float egz = groundHeightPolicyZ ? groundHeightPolicyZ(ep.x, ep.y) : 0.f;
    outObs.eeContact[i] = ((ep.z - egz) < 0.062f) ? 1.f : 0.f;
    }

  const float yaw = calcHeadingYaw(outObs.rootRotWxyz);
  SkillRouter::sampleHeightmap(outObs.rootPos, yaw, groundHeightPolicyZ, outObs.heightmap);
  return true;
  }

JoltActiveDriver::DriveStats JoltActiveDriver::applyMotorTargets(const StepOutput& stepOut,
                                                                 JPH::Ragdoll& ragdoll,
                                                                 JPH::PhysicsSystem& system) const {
  DriveStats stats;
  stats.boundParts = boundCount;
  if(!stepOut.valid)
    return stats;

  auto& bi = system.GetBodyInterfaceNoLock();
  const auto& q = stepOut.targetDofPos;

  // Map canonical policy bodies (1..14) to their corresponding target relative orientation in policy frame.
  struct JointMap final {
    size_t bodyCi;
    float  rx, ry, rz;
    };
  const JointMap maps[] = {
    {1,  q[0],  q[1],  q[2]},  // abdomen
    {2,  q[3],  q[4],  q[5]},  // neck
    {3,  q[6],  q[7],  q[8]},  // right shoulder
    {4,  0.f,   q[9],  0.f},   // right elbow
    {6,  q[10], q[11], q[12]}, // left shoulder
    {7,  0.f,   q[13], 0.f},   // left elbow
    {9,  q[14], q[15], q[16]}, // right hip
    {10, 0.f,   q[17], 0.f},   // right knee
    {11, q[18], q[19], q[20]}, // right ankle
    {12, q[21], q[22], q[23]}, // left hip
    {13, 0.f,   q[24], 0.f},   // left knee
    {14, q[25], q[26], q[27]}, // left ankle
    };

  for(const auto& m : maps) {
    const int32_t pi = bindings[m.bodyCi].joltPartIndex;
    if(pi <= 0 || size_t(pi - 1) >= ragdoll.GetConstraintCount())
      continue;
    auto* base = ragdoll.GetConstraint(pi - 1);
    if(base == nullptr || base->GetSubType() != JPH::EConstraintSubType::SwingTwist)
      continue;
    auto* st = static_cast<JPH::SwingTwistConstraint*>(base);

    const QuatWxyz targetPol  = eulerXYZToQuat(m.rx, m.ry, m.rz);
    const JPH::Quat targetJolt = policyToJoltQuat(targetPol).Normalized();
    const JointPdParams pd = jointPdForRole(bindings[m.bodyCi].role);

    if(!std::isfinite(m.rx) || !std::isfinite(m.ry) || !std::isfinite(m.rz)) {
      stats.allFinite = false;
      continue;
      }
    stats.maxTargetRad = std::max({stats.maxTargetRad, std::abs(m.rx), std::abs(m.ry), std::abs(m.rz)});

    st->SetSwingMotorState(JPH::EMotorState::Position);
    st->SetTwistMotorState(JPH::EMotorState::Position);
    st->SetMaxFrictionTorque(0.f);
    auto& swingM = st->GetSwingMotorSettings();
    auto& twistM = st->GetTwistMotorSettings();
    swingM.mSpringSettings.mMode      = JPH::ESpringMode::StiffnessAndDamping;
    swingM.mSpringSettings.mStiffness = pd.kp;
    swingM.mSpringSettings.mDamping   = pd.kv;
    swingM.SetTorqueLimit(pd.maxTorqueNm);
    twistM.mSpringSettings.mMode      = JPH::ESpringMode::StiffnessAndDamping;
    twistM.mSpringSettings.mStiffness = pd.kp;
    twistM.mSpringSettings.mDamping   = pd.kv;
    twistM.SetTorqueLimit(pd.maxTorqueNm);
    st->SetTargetOrientationCS(targetJolt);

    const JPH::BodyID bid = ragdoll.GetBodyID(pi);
    if(!bid.IsInvalid())
      bi.ActivateBody(bid);
    ++stats.drivenMotors;
    }
  return stats;
  }

} // namespace Parkour
