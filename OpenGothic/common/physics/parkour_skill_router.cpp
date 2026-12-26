#include "parkour_skill_router.h"

#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/GroupFilterTable.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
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

inline float wrapAngleRad(float a) {
  while(a >  Pi) a -= 2.f * Pi;
  while(a < -Pi) a += 2.f * Pi;
  return a;
  }

inline QuatWxyz eulerXYZToQuat(float rx, float ry, float rz) {
  const QuatWxyz qx{std::cos(0.5f * rx), std::sin(0.5f * rx), 0.f, 0.f};
  const QuatWxyz qy{std::cos(0.5f * ry), 0.f, std::sin(0.5f * ry), 0.f};
  const QuatWxyz qz{std::cos(0.5f * rz), 0.f, 0.f, std::sin(0.5f * rz)};
  return quatNorm(quatMul(quatMul(qx, qy), qz));
  }

// Exact inverse of intrinsic XYZ Euler q = qx(rx) * qy(ry) * qz(rz) (matching MuJoCo humanoid.xml).
inline void quatToEulerXYZ(QuatWxyz q, float& rx, float& ry, float& rz) {
  q = quatNorm(q);
  const float r00 = 1.f - 2.f * (q.y * q.y + q.z * q.z);
  const float r01 = 2.f * (q.x * q.y - q.w * q.z);
  const float r02 = 2.f * (q.x * q.z + q.w * q.y);
  const float r12 = 2.f * (q.y * q.z - q.w * q.x);
  const float r22 = 1.f - 2.f * (q.x * q.x + q.y * q.y);

  ry = std::asin(std::clamp(r02, -1.f, 1.f));
  if(std::abs(r02) < 0.9999f) {
    rx = std::atan2(-r12, r22);
    rz = std::atan2(-r01, r00);
    } else {
    const float r10 = 2.f * (q.x * q.y + q.w * q.z);
    const float r11 = 1.f - 2.f * (q.x * q.x + q.z * q.z);
    rx = std::atan2(r10, r11);
    rz = 0.f;
    }
  }

// Shortest-arc unit quaternion rotating unit vector `from` onto unit vector `to`.
inline QuatWxyz shortestArcQuat(Vec3f from, Vec3f to) {
  const float fn = std::sqrt(from.x * from.x + from.y * from.y + from.z * from.z);
  const float tn = std::sqrt(to.x * to.x + to.y * to.y + to.z * to.z);
  if(fn < 1.e-5f || tn < 1.e-5f)
    return {1.f, 0.f, 0.f, 0.f};
  from = {from.x / fn, from.y / fn, from.z / fn};
  to   = {to.x / tn,   to.y / tn,   to.z / tn};
  const float d = std::clamp(from.x * to.x + from.y * to.y + from.z * to.z, -1.f, 1.f);
  if(d > 0.99999f)
    return {1.f, 0.f, 0.f, 0.f};
  if(d < -0.99999f)
    return {0.f, 1.f, 0.f, 0.f};
  const Vec3f c{
    from.y * to.z - from.z * to.y,
    from.z * to.x - from.x * to.z,
    from.x * to.y - from.y * to.x,
    };
  return quatNorm({1.f + d, c.x, c.y, c.z});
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
  int32_t cid = parkourBank->selectParkourClip(skillMaskBits, uint8_t(kind), obstacleHeightM);
  if(cid < 0)
    return false;

  int32_t startFrame = 0;
  float clipOffX = 0.f;
  float clipOffY = 0.f;

  // For obstacle maneuvers (Fence / Table78 / Crate105), evaluate all matching clips at the closest
  // obstacle height and pick the (clip, startFrame) pair that best matches Hero's distance AND approach
  // speed to the obstacle front face (x = 0 in clip space), so fast sprints pick fast-entry clips!
  if(parkourBank->parkourClip(size_t(cid)).scenario != 0 && hasLastObs) {
    const float bestH = parkourBank->parkourClip(size_t(cid)).obstacleH;
    const float dx = lastObsPos.x - anchorPosPolicy.x;
    const float dy = lastObsPos.y - anchorPosPolicy.y;
    const float heroLocalX = std::cos(anchorYawRad) * dx + std::sin(anchorYawRad) * dy;
    const float heroFwdV   = std::cos(anchorYawRad) * lastObsVel.x + std::sin(anchorYawRad) * lastObsVel.y;
    float bestCost = std::numeric_limits<float>::infinity();
    int32_t bestCid = cid;
    int32_t bestT = 0;
    for(size_t i = 0; i < parkourBank->clipCount(); ++i) {
      const auto& cm = parkourBank->parkourClip(i);
      if(cm.maneuverKind != uint8_t(kind) || cm.skillBit >= MaxSkills ||
         ((skillMaskBits >> cm.skillBit) & 1ull) == 0ull || !hasPack(cm.skillBit))
        continue;
      if(std::abs(cm.obstacleH - bestH) > 0.08f)
        continue;
      const int32_t maxSearch = std::max(1, int32_t(cm.length) - 12);
      for(int32_t t = 0; t < maxSearch; ++t) {
        const auto ft = parkourBank->sampleFrame(i, t);
        if(ft.rootPos[0] > -0.22f)
          break; // don't skip past hand-plant / launch before obstacle front face
        const float cost = std::abs(ft.rootPos[0] - heroLocalX) + 0.18f * std::abs(ft.linVel[0] - heroFwdV);
        if(cost < bestCost) {
          bestCost = cost;
          bestCid  = int32_t(i);
          bestT    = t;
          }
        }
      }
    cid = bestCid;
    startFrame = bestT;
    const auto fStart = parkourBank->sampleFrame(size_t(cid), startFrame);
    clipOffX = 0.f;
    clipOffY = fStart.rootPos[1];
    }

  const auto& meta = parkourBank->parkourClip(size_t(cid));
  if(!hasPack(meta.skillBit))
    return false;

  if(meta.scenario == 0) {
    // Open-ground maneuver (e.g. RollForward): anchorPosPolicy is Hero's current XY + floor Z.
    // Frames 6..10 are the upright-to-lean push-off (t>=14 is already airborne at vz=+1.39 m/s!).
    if(hasLastObs) {
      const float fwdSpd = std::cos(anchorYawRad) * lastObsVel.x + std::sin(anchorYawRad) * lastObsVel.y;
      if(fwdSpd >= 2.0f && meta.length > 16)
        startFrame = 8;
      else if(fwdSpd >= 1.0f && meta.length > 12)
        startFrame = 6;
      }
    const auto fStart = parkourBank->sampleFrame(size_t(cid), startFrame);
    clipOffX = fStart.rootPos[0];
    clipOffY = fStart.rootPos[1];
    }

  maneuverActive      = true;
  maneuverClipId      = uint32_t(cid);
  curManeuverFrame    = startFrame;
  maneuverAnchorPos   = anchorPosPolicy;
  maneuverAnchorYaw   = anchorYawRad;
  maneuverClipOffsetX = clipOffX;
  maneuverClipOffsetY = clipOffY;
  curSkillBit         = meta.skillBit;
  crossfadeLeft       = 0; // crisp launch into roll/vault/mantle (5-frame crossfade is for parkour -> loco handoff)
  inertializeLeft     = 0;
  return true;
  }

void SkillRouter::resetToLoco(const BodyObservationInput& state) {
  maneuverActive  = false;
  curSkillBit     = uint8_t(SkillBit::Loco);
  inertializeLeft = 0;
  crossfadeLeft   = 0;
  hasPrevTarget   = false;
  locoSinceMatch  = 0;
  lastObsPos      = state.rootPos;
  lastObsVel      = state.rootLinVel;
  hasLastObs      = true;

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
      const float gz = groundZ ? groundZ(wx, wy, rootPos.z) : 0.f;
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
  const float lx = f.rootPos[0] - maneuverClipOffsetX;
  const float ly = f.rootPos[1] - maneuverClipOffsetY;
  out.rootPos[0] = maneuverAnchorPos.x + c * lx - s * ly;
  out.rootPos[1] = maneuverAnchorPos.y + s * lx + c * ly;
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
  lastObsPos = state.rootPos;
  lastObsVel = state.rootLinVel;
  hasLastObs = true;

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

  // Locomotion Motion Matching with stationary stand lock & DReCon virtual-root coupling.
  if(!maneuverActive && locoBank && locoBank->clipCount() > 0) {
    ++locoSinceMatch;
    locoAnchorPos.z = state.groundZ;

    const auto& cm = locoBank->locoClip(locoClipId);
    const float desSpd = std::hypot(cmd.desiredVelX, cmd.desiredVelY);
    const float curSpd = std::hypot(state.rootLinVel.x, state.rootLinVel.y);
    const bool nearEnd = (locoFrame + 32 >= int32_t(cm.length));

    if(desSpd < 0.15f && cm.kind == 0 && curSpd < 0.70f) {
      // Stationary stand: ALWAYS stay in stand clip (never jump into stop_walk/stop_run on sway!)
      // and keep locoAnchorPos.xy LOCKED so the policy's restoring force holds upright balance.
      if(nearEnd) {
        locoFrame = std::min(5, std::max(0, int32_t(cm.length) - 33));
        const auto fWrap = locoBank->sampleFrame(locoClipId, locoFrame);
        locoAnchorClipX   = fWrap.rootPos[0];
        locoAnchorClipY   = fWrap.rootPos[1];
        locoAnchorClipYaw = calcHeadingYaw({fWrap.rootRotWxyz[0], fWrap.rootRotWxyz[1], fWrap.rootRotWxyz[2], fWrap.rootRotWxyz[3]});
        }
      const bool bothFeetDown = (state.eeContact[2] > 0.5f && state.eeContact[3] > 0.5f);
      const float driftXY = std::hypot(state.rootPos.x - locoAnchorPos.x, state.rootPos.y - locoAnchorPos.y);
      if(!bothFeetDown || driftXY > 0.65f) {
        locoAnchorPos.x = state.rootPos.x;
        locoAnchorPos.y = state.rootPos.y;
        }
      if(cmd.hasDesiredYaw) {
        // Never corkscrew a standing character 180 deg on planted feet: stay within +-12.5 deg of physical yaw.
        const float curYaw    = calcHeadingYaw(quatNorm(state.rootRotWxyz));
        const float targetYaw = wrapAngleRad(curYaw + std::clamp(wrapAngleRad(cmd.desiredYaw - curYaw), -0.22f, 0.22f));
        const float dYaw      = std::clamp(wrapAngleRad(targetYaw - locoAnchorYaw), -0.05f, 0.05f);
        locoAnchorYaw = wrapAngleRad(locoAnchorYaw + dYaw);
        }
      locoSinceMatch = 0;
      } else {
      const bool wantStand      = (desSpd < 0.15f);
      const bool wantRun        = (desSpd >= 2.2f);
      const bool startMovingNow = (!wantStand && cm.kind == 0);
      const bool stopNow        = (wantStand && cm.kind != 0 && curSpd < 0.18f);
      const bool brakeNow       = (wantStand && cm.kind != 0 && cm.kind != 3 && cm.kind != 6 && curSpd >= 0.18f);
      const bool promoteWalk    = (!wantStand && !wantRun && cm.kind == 1 && curSpd >= 0.55f && locoSinceMatch >= 16);
      const bool promoteRun     = (wantRun && cm.kind != 5 && curSpd >= 0.85f && locoSinceMatch >= 16);
      const bool modeChanged    = startMovingNow || stopNow || brakeNow || promoteWalk || promoteRun;
      // Match Phase 1 DReConMotionMatcher dwell (36 frames = 1.2 s) so full natural human strides
      // complete without mid-step clip thrashing!
      const int32_t dwellSteps  = (cm.kind == 3 || cm.kind == 6) ? 90 : 36;
      if(locoSinceMatch >= dwellSteps || nearEnd || modeChanged) {
        const float yaw = calcHeadingYaw(quatNorm(state.rootRotWxyz));
        const float wantYaw = cmd.hasDesiredYaw ? wrapAngleRad(cmd.desiredYaw) : yaw;
        const float qYaw = wantStand ? locoAnchorYaw : wantYaw;
        const float cy = std::cos(-qYaw);
        const float sy = std::sin(-qYaw);
        const float desLocX = cy * cmd.desiredVelX - sy * cmd.desiredVelY;
        const float desLocY = sy * cmd.desiredVelX + cy * cmd.desiredVelY;
        const float curLocX = cy * state.rootLinVel.x - sy * state.rootLinVel.y;
        const float curLocY = sy * state.rootLinVel.x + cy * state.rootLinVel.y;

        // Critically-damped velocity spring (halflife=0.25s, matching Phase 1 motion_matcher.py)
        auto predictTraj = [](float cvx, float cvy, float dvx, float dvy,
                              float& d6x, float& d6y, float& d12x, float& d12y, float& v6x, float& v6y) {
          constexpr float dt = 1.f / 30.f;
          const float y = (4.f * 0.69314718f) / 0.25f;
          const float eydt = std::exp(-y * dt);
          float px = 0.f, py = 0.f;
          float vx = cvx, vy = cvy;
          float ax = 0.f, ay = 0.f;
          for(int st = 1; st <= 12; ++st) {
            const float j0x = vx - dvx, j0y = vy - dvy;
            const float j1x = ax + j0x * y, j1y = ay + j0y * y;
            vx = eydt * (j0x + j1x * dt) + dvx;
            vy = eydt * (j0y + j1y * dt) + dvy;
            ax = eydt * (ax - j1x * y * dt);
            ay = eydt * (ay - j1y * y * dt);
            px += vx * dt;
            py += vy * dt;
            if(st == 6) { d6x = px; d6y = py; v6x = vx; v6y = vy; }
            }
          d12x = px; d12y = py;
          };

        std::array<float, SmallNet::ParkourClipBank::FeatDim> qf{};
        predictTraj(curLocX, curLocY, desLocX, desLocY, qf[0], qf[1], qf[2], qf[3], qf[4], qf[5]);
        qf[6] = curLocX;         qf[7] = curLocY;
        const QuatWxyz rootQNorm = quatNorm(state.rootRotWxyz);
        const QuatWxyz qHeadInv = headingQuat(-yaw);
        const Vec3f rfLoc = quatRotate(qHeadInv, vecSub(state.bodyPosW[11], state.rootPos));
        const Vec3f lfLoc = quatRotate(qHeadInv, vecSub(state.bodyPosW[14], state.rootPos));
        qf[12] = rfLoc.x; qf[13] = rfLoc.y; qf[14] = rfLoc.z;
        qf[15] = lfLoc.x; qf[16] = lfLoc.y; qf[17] = lfLoc.z;
        const float sinP = std::clamp(2.f * (rootQNorm.w * rootQNorm.y - rootQNorm.z * rootQNorm.x), -1.f, 1.f);
        qf[22] = std::asin(sinP);
        qf[23] = std::atan2(2.f * (rootQNorm.w * rootQNorm.x + rootQNorm.y * rootQNorm.z),
                            1.f - 2.f * (rootQNorm.x * rootQNorm.x + rootQNorm.y * rootQNorm.y));
        qf[24] = state.dofPos[15]; qf[25] = state.dofPos[17];
        qf[26] = state.dofPos[22]; qf[27] = state.dofPos[24];

        // Exact Phase 1 motion_matcher.py mode-gated candidate pools + speed brackets.
        SmallNet::ParkourClipBank::LocoQueryFilter flt;
        flt.curClip    = int32_t(locoClipId);
        flt.curFrame   = locoFrame;
        flt.hysteresis = (nearEnd || modeChanged) ? 0.f : 6.f;
        if(wantStand) {
          if(curSpd < 0.18f) {
            flt.allowedKindMask = (1u << 0);
            } else {
            flt.allowedKindMask = (curSpd > 1.75f) ? (1u << 6) : (1u << 3);
            flt.minV0 = std::max(0.f, curSpd - 0.55f);
            flt.maxV0 = curSpd + 0.45f;
            }
          } else if(!wantRun) {
          if(curSpd < 0.42f) {
            flt.allowedKindMask = (1u << 1);
            flt.minV0 = 0.15f;
            flt.maxV0 = curSpd + 0.45f;
            } else {
            flt.allowedKindMask = (1u << 2);
            flt.minV0 = std::max(0.65f, std::min(desSpd - 0.35f, curSpd - 0.50f));
            flt.maxV0 = std::min(desSpd + 0.15f, curSpd + 0.45f);
            }
          } else {
          if(curSpd < 0.85f) {
            flt.allowedKindMask = (1u << 1) | (1u << 2);
            flt.minV0 = std::max(0.35f, curSpd);
            } else {
            flt.allowedKindMask = (1u << 5);
            flt.minV0 = std::max(1.40f, curSpd - 0.60f);
            }
          }

        const auto match = locoBank->queryLoco(qf, flt);
        if(match.valid && (nearEnd || modeChanged || match.clipId != locoClipId || std::abs(int32_t(match.frame) - locoFrame) > 5)) {
          const auto prevRef = evaluateLocoRef(0, state);
          locoClipId = match.clipId;
          locoFrame  = int32_t(match.frame);
          const uint8_t newKind = locoBank->locoClip(locoClipId).kind;
          if(newKind == 0) {
            locoAnchorPos = {state.rootPos.x, state.rootPos.y, state.groundZ};
            } else if(cm.kind == 0) {
            // Leaving calm stand (move start or push-recovery): re-center near physical pelvis.
            locoAnchorPos = {
              0.75f * state.rootPos.x + 0.25f * prevRef.rootPos[0],
              0.75f * state.rootPos.y + 0.25f * prevRef.rootPos[1],
              state.groundZ,
              };
            } else {
            // Continuous stride loop: NEVER drag virtual root backward during active walking/running
            // (matches drecon_planner.py / motion_matcher.py); only cap drift <= 0.55 m against walls.
            float ax = prevRef.rootPos[0];
            float ay = prevRef.rootPos[1];
            const float dx = ax - state.rootPos.x;
            const float dy = ay - state.rootPos.y;
            const float dist = std::hypot(dx, dy);
            if(dist > 0.55f) {
              const float sc = 0.55f / dist;
              ax = state.rootPos.x + dx * sc;
              ay = state.rootPos.y + dy * sc;
              }
            locoAnchorPos = {ax, ay, state.groundZ};
            }
          locoAnchorYaw = qYaw;
          const auto f0 = locoBank->sampleFrame(locoClipId, locoFrame);
          locoAnchorClipX   = f0.rootPos[0];
          locoAnchorClipY   = f0.rootPos[1];
          locoAnchorClipYaw = calcHeadingYaw({f0.rootRotWxyz[0], f0.rootRotWxyz[1], f0.rootRotWxyz[2], f0.rootRotWxyz[3]});

          // Smooth quadratic inertialization across EVERY loco clip switch (eliminates jerky stride snaps!).
          inertializeLeft   = (newKind == 0) ? InertializeFrames : ((newKind == 3 || newKind == 6) ? 6 : 8);
          inertializeDeltaZ = prevRef.rootPos[2] - (locoAnchorPos.z + f0.rootPos[2]);
          for(size_t i = 0; i < DofCount; ++i)
            inertializeDeltaDp[i] = prevRef.dofPos[i] - f0.dofPos[i];
          }
        locoSinceMatch = 0;
        }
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

void JoltActiveDriver::bind(const std::vector<BoneRole>& partRoles,
                            const std::vector<JPH::Quat>& bindWorldRotJolt,
                            const std::vector<JPH::Vec3>& bindWorldPosJolt) {
  auto bindPol = [&](size_t pi) -> QuatWxyz {
    if(pi < bindWorldRotJolt.size())
      return quatNorm(joltToPolicyQuat(bindWorldRotJolt[pi].Normalized()));
    return {1.f, 0.f, 0.f, 0.f};
    };

  boundCount = 0;
  spinePart = {-1, BoneRole::Spine, {1.f, 0.f, 0.f, 0.f}};
  neckPart  = {-1, BoneRole::Neck,  {1.f, 0.f, 0.f, 0.f}};

  for(size_t ci = 0; ci < BodyCount; ++ci) {
    bindings[ci] = {-1, CanonicalRoles[ci], {1.f, 0.f, 0.f, 0.f}};
    for(size_t pi = 0; pi < partRoles.size(); ++pi) {
      if(partRoles[pi] == CanonicalRoles[ci]) {
        bindings[ci].joltPartIndex = int32_t(pi);
        bindings[ci].bindRotPolicy = bindPol(pi);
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
        bindings[1].bindRotPolicy = bindPol(pi);
        ++boundCount;
        break;
        }
      }
    }
  // Record distinct intermediate Spine / Neck parts for 17-part humanoid rigs (X-SOMA / Active Ragdoll v2).
  for(size_t pi = 0; pi < partRoles.size(); ++pi) {
    if(partRoles[pi] == BoneRole::Spine && int32_t(pi) != bindings[1].joltPartIndex) {
      spinePart = {int32_t(pi), BoneRole::Spine, bindPol(pi)};
      break;
      }
    }
  for(size_t pi = 0; pi < partRoles.size(); ++pi) {
    if(partRoles[pi] == BoneRole::Neck && int32_t(pi) != bindings[2].joltPartIndex) {
      neckPart = {int32_t(pi), BoneRole::Neck, bindPol(pi)};
      break;
      }
    }

  // T-pose limb alignment: if a rig's bind pose is A-pose (arms angled down, e.g. legacy BIP01),
  // rotate each arm's bind reference frame to horizontal T-pose (+Y left / -Y right) via shortest arc.
  // Propagate forearm alignment onto hands as well so neutral wrist hold never twists the wrists!
  // On X-SOMA (already horizontal T-pose), shortestArcQuat is identity (0 deg correction).
  if(bindWorldPosJolt.size() == partRoles.size()) {
    auto alignLimbToTPose = [&](size_t parentCi, size_t childCi, Vec3f canonicalDir, int32_t extraChildCi = -1) {
      const int32_t pIdx = bindings[parentCi].joltPartIndex;
      const int32_t cIdx = bindings[childCi].joltPartIndex;
      if(pIdx < 0 || cIdx < 0 || size_t(pIdx) >= bindWorldPosJolt.size() || size_t(cIdx) >= bindWorldPosJolt.size())
        return;
      const Vec3f pPos = joltToPolicyVec(bindWorldPosJolt[size_t(pIdx)]);
      const Vec3f cPos = joltToPolicyVec(bindWorldPosJolt[size_t(cIdx)]);
      const Vec3f dir  = vecSub(cPos, pPos);
      // Policy expects q_world_in_Tpose = q_align * q_world_in_bind => q_bind_Tpose = q_align * q_bind_raw.
      const QuatWxyz qAlign = shortestArcQuat(dir, canonicalDir);
      bindings[parentCi].bindRotPolicy = quatNorm(quatMul(qAlign, bindings[parentCi].bindRotPolicy));
      if(extraChildCi >= 0 && bindings[size_t(extraChildCi)].joltPartIndex >= 0)
        bindings[size_t(extraChildCi)].bindRotPolicy = quatNorm(quatMul(qAlign, bindings[size_t(extraChildCi)].bindRotPolicy));
      };
    alignLimbToTPose(3, 4, {0.f, -1.f, 0.f});     // RightUpperArm -> RightLowerArm (-Y in Policy T-pose)
    alignLimbToTPose(4, 5, {0.f, -1.f, 0.f}, 5);  // RightLowerArm + RightHand
    alignLimbToTPose(6, 7, {0.f,  1.f, 0.f});     // LeftUpperArm  -> LeftLowerArm  (+Y in Policy T-pose)
    alignLimbToTPose(7, 8, {0.f,  1.f, 0.f}, 8);  // LeftLowerArm  + LeftHand
    // Align legs to vertical -Z in Policy T-pose so rigs with sloped bind-pose legs (e.g. legacy BIP01,
    // whose ankles sit ~8 cm behind hips in bind pose) place ankles directly under the pelvis at q=0.
    // On X-SOMA and humanoid.xml (already vertical), shortestArcQuat is identity (0 deg).
    alignLimbToTPose(9,  10, {0.f, 0.f, -1.f});   // RightThigh -> RightCalf
    alignLimbToTPose(10, 11, {0.f, 0.f, -1.f});   // RightCalf  -> RightFoot
    alignLimbToTPose(12, 13, {0.f, 0.f, -1.f});   // LeftThigh  -> LeftCalf
    alignLimbToTPose(13, 14, {0.f, 0.f, -1.f});   // LeftCalf   -> LeftFoot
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

  // Compute automatic anatomical height normalization factor (1.0 on 1.75 m humanoid.xml / headless rig;
  // ~0.90 on 1.90 m Khorinis Hero) directly from bind pose so tall/short characters share exact policy space.
  const auto* settings = ragdoll.GetRagdollSettings();
  float heightScale = 1.f;
  if(settings != nullptr && bindings[0].joltPartIndex >= 0 && bindings[11].joltPartIndex >= 0 &&
     size_t(bindings[0].joltPartIndex) < settings->mParts.size() &&
     size_t(bindings[11].joltPartIndex) < settings->mParts.size()) {
    const auto& pPelv = settings->mParts[size_t(bindings[0].joltPartIndex)];
    const auto& pFoot = settings->mParts[size_t(bindings[11].joltPartIndex)];
    const float pelvY = float(pPelv.mPosition.GetY());
    float footBottomY = float(pFoot.mPosition.GetY()) - 0.05f;
    const JPH::BodyID rFootId = bodyOf(11);
    const JPH::ShapeRefC footShape = !rFootId.IsInvalid() ? bi.GetShape(rFootId) : JPH::ShapeRefC(pFoot.GetShape());
    if(footShape != nullptr) {
      const JPH::Vec3 footComWorld = JPH::Vec3(pFoot.mPosition) + pFoot.mRotation * footShape->GetCenterOfMass();
      const auto wb = footShape->GetWorldSpaceBounds(
        JPH::Mat44::sRotationTranslation(pFoot.mRotation, footComWorld),
        JPH::Vec3::sReplicate(1.f));
      footBottomY = wb.mMin.GetY();
      }
    const float standH = pelvY - footBottomY;
    if(standH > 0.55f && standH < 1.45f)
      heightScale = std::clamp(0.8789f / standH, 0.72f, 1.25f);
    }

  // Calibrated pelvis world rotation in Policy T-pose space: q_pol = q_world * conj(q_bind_world).
  const Vec3f rawRootPos = joltToPolicyVec(JPH::Vec3(pPos));
  outObs.groundZ     = groundHeightPolicyZ ? groundHeightPolicyZ(rawRootPos.x, rawRootPos.y, rawRootPos.z) : 0.f;
  outObs.rootPos     = {rawRootPos.x, rawRootPos.y, outObs.groundZ + (rawRootPos.z - outObs.groundZ) * heightScale};
  outObs.rootRotWxyz = quatNorm(quatMul(joltToPolicyQuat(pRot), quatConj(bindings[0].bindRotPolicy)));
  outObs.rootLinVel  = joltToPolicyVec(pLin);
  outObs.rootAngVelW = joltToPolicyAngVel(pAng);

  // Store calibrated Policy-space world rotation & exact joint-origin world position (matching MuJoCo d.xpos)
  // for every canonical body: q_pol[ci] = q_world[ci] * conj(q_bind[ci]).
  auto jointOriginWorld = [&](int32_t pi, const JPH::BodyID& id, const JPH::RVec3& fallback) -> JPH::RVec3 {
    if(settings != nullptr && pi > 0) {
      const auto& map = settings->GetBodyIndexToConstraintIndex();
      const int cIdx = (size_t(pi) < map.size()) ? map[size_t(pi)] : (pi - 1);
      if(cIdx >= 0 && size_t(cIdx) < ragdoll.GetConstraintCount()) {
        const auto* base = ragdoll.GetConstraint(cIdx);
        if(base != nullptr && base->GetSubType() == JPH::EConstraintSubType::SwingTwist) {
          const auto* st = static_cast<const JPH::SwingTwistConstraint*>(base);
          return bi.GetCenterOfMassTransform(id) * st->GetLocalSpacePosition2();
          }
        }
      }
    return fallback;
    };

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
    JPH::RVec3 originW = bp;
    if(ci == 2 && neckPart.joltPartIndex > 0 && size_t(neckPart.joltPartIndex) < ragdoll.GetBodyCount()) {
      // On 17-part rigs (X-SOMA / OpenGothic Hero), humanoid.xml's `head` body origin is the neck base!
      const JPH::BodyID neckId = ragdoll.GetBodyID(neckPart.joltPartIndex);
      originW = jointOriginWorld(neckPart.joltPartIndex, neckId, bp);
      } else if(ci > 0) {
      originW = jointOriginWorld(bindings[ci].joltPartIndex, id, bp);
      }
    const Vec3f rawBodyPol = joltToPolicyVec(JPH::Vec3(originW));
    outObs.bodyPosW[ci] = {
      outObs.rootPos.x + (rawBodyPol.x - rawRootPos.x) * heightScale,
      outObs.rootPos.y + (rawBodyPol.y - rawRootPos.y) * heightScale,
      outObs.rootPos.z + (rawBodyPol.z - rawRootPos.z) * heightScale,
      };
    bodyRotPolicy[ci]    = quatNorm(quatMul(joltToPolicyQuat(br), quatConj(bindings[ci].bindRotPolicy)));
    bodyAngVelPolicy[ci] = joltToPolicyAngVel(bi.GetAngularVelocity(id));
    }

  // Relative joint Euler angles & angular velocities for the 12 actuated joints (28 DoF).
  // For 3-DoF ball joints, intrinsic XYZ has two exact solutions: principal (|ry| <= pi/2) and
  // supplementary (rx+pi, pi-ry, rz+pi). Picking the solution with smaller anatomical limit violation
  // accurately recovers deep athletic hip tucks (ry in [-135 deg, -90 deg]) without +-180 deg gimbal flip!
  const auto& dofLimits = anatomicalLimitsRad();
  auto read3Dof = [&](size_t parentCi, size_t childCi, size_t dofOffset) {
    const QuatWxyz relQ = quatNorm(quatMul(quatConj(bodyRotPolicy[parentCi]), bodyRotPolicy[childCi]));
    float rx1 = 0.f, ry1 = 0.f, rz1 = 0.f;
    quatToEulerXYZ(relQ, rx1, ry1, rz1);
    const float rx2 = wrapAngleRad(rx1 + Pi);
    const float ry2 = wrapAngleRad(Pi - ry1);
    const float rz2 = wrapAngleRad(rz1 + Pi);
    auto viol = [&](float v, size_t idx) -> float {
      const float lo = dofLimits[idx].minRad;
      const float hi = dofLimits[idx].maxRad;
      if(v < lo) return lo - v;
      if(v > hi) return v - hi;
      return 0.f;
      };
    const float cost1 = viol(rx1, dofOffset) + viol(ry1, dofOffset + 1) + viol(rz1, dofOffset + 2);
    const float cost2 = viol(rx2, dofOffset) + viol(ry2, dofOffset + 1) + viol(rz2, dofOffset + 2);
    const bool useAlt = (cost2 + 1.e-3f < cost1);
    outObs.dofPos[dofOffset + 0] = useAlt ? rx2 : rx1;
    outObs.dofPos[dofOffset + 1] = useAlt ? ry2 : ry1;
    outObs.dofPos[dofOffset + 2] = useAlt ? rz2 : rz1;

    const Vec3f relW = quatRotateInv(bodyRotPolicy[parentCi],
                                     vecSub(bodyAngVelPolicy[childCi], bodyAngVelPolicy[parentCi]));
    outObs.dofVel[dofOffset + 0] = relW.x;
    outObs.dofVel[dofOffset + 1] = relW.y;
    outObs.dofVel[dofOffset + 2] = relW.z;
    };
  // Exact 1-DoF hinge twist extraction around +Y (knees, 0..150 deg) and +Z (elbows, -145..+145 deg):
  // never folds at +-90 deg like asin() in quatToEulerXYZ!
  auto read1DofY = [&](size_t parentCi, size_t childCi, size_t dofIdx) {
    QuatWxyz relQ = quatNorm(quatMul(quatConj(bodyRotPolicy[parentCi]), bodyRotPolicy[childCi]));
    if(relQ.w < 0.f) relQ = {-relQ.w, -relQ.x, -relQ.y, -relQ.z};
    outObs.dofPos[dofIdx] = wrapAngleRad(2.f * std::atan2(relQ.y, relQ.w));
    const Vec3f relW = quatRotateInv(bodyRotPolicy[parentCi],
                                     vecSub(bodyAngVelPolicy[childCi], bodyAngVelPolicy[parentCi]));
    outObs.dofVel[dofIdx] = relW.y;
    };
  auto read1DofZ = [&](size_t parentCi, size_t childCi, size_t dofIdx) {
    QuatWxyz relQ = quatNorm(quatMul(quatConj(bodyRotPolicy[parentCi]), bodyRotPolicy[childCi]));
    if(relQ.w < 0.f) relQ = {-relQ.w, -relQ.x, -relQ.y, -relQ.z};
    outObs.dofPos[dofIdx] = wrapAngleRad(2.f * std::atan2(relQ.z, relQ.w));
    const Vec3f relW = quatRotateInv(bodyRotPolicy[parentCi],
                                     vecSub(bodyAngVelPolicy[childCi], bodyAngVelPolicy[parentCi]));
    outObs.dofVel[dofIdx] = relW.z;
    };

  read3Dof(0, 1, 0);   // abdomen (pelvis -> chest)
  read3Dof(1, 2, 3);   // neck (chest -> head)
  read3Dof(1, 3, 6);   // right shoulder
  read1DofZ(3, 4, 9);  // right elbow (PARC humanoid.xml: axis="0 0 1")
  read3Dof(1, 6, 10);  // left shoulder
  read1DofZ(6, 7, 13); // left elbow  (PARC humanoid.xml: axis="0 0 1")
  read3Dof(0, 9, 14);  // right hip
  read1DofY(9, 10, 17); // right knee (PARC humanoid.xml: axis="0 1 0")
  read3Dof(10, 11, 18); // right ankle
  read3Dof(0, 12, 21);  // left hip
  read1DofY(12, 13, 24); // left knee (PARC humanoid.xml: axis="0 1 0")
  read3Dof(13, 14, 25); // left ankle

  // 4 end-effector ground contacts (RHand, LHand, RFoot, LFoot): check lowest point of collider AABB
  // above local surface (< 3.8 cm) so contact works across any shoe sole thickness or ankle height!
  for(size_t i = 0; i < 4; ++i) {
    const size_t ci = EndEffectorIndices[i];
    const JPH::BodyID eid = bodyOf(ci);
    const Vec3f ep = outObs.bodyPosW[ci];
    const float egz = groundHeightPolicyZ ? groundHeightPolicyZ(ep.x, ep.y, rawRootPos.z) : 0.f;
    float lowestZ = ep.z;
    if(!eid.IsInvalid()) {
      const auto wb = bi.GetTransformedShape(eid).GetWorldSpaceBounds();
      lowestZ = wb.mMin.GetY();
      }
    outObs.eeContact[i] = ((lowestZ - egz) < 0.038f) ? 1.f : 0.f;
    }

  const float yaw = calcHeadingYaw(outObs.rootRotWxyz);
  SkillRouter::sampleHeightmap(rawRootPos, yaw, groundHeightPolicyZ, outObs.heightmap);
  if(std::abs(heightScale - 1.f) > 1.e-3f) {
    for(float& h : outObs.heightmap)
      h = sanitize(h * heightScale, -2.0f, 2.5f);
    }
  return true;
  }

JoltActiveDriver::DriveStats JoltActiveDriver::applyMotorTargets(const StepOutput& stepOut,
                                                                 JPH::Ragdoll& ragdoll,
                                                                 JPH::PhysicsSystem& system) const {
  DriveStats stats;
  stats.boundParts = boundCount;
  if(!stepOut.valid)
    return stats;

  const auto* settings = ragdoll.GetRagdollSettings();
  if(settings == nullptr)
    return stats;

  auto& bi = system.GetBodyInterfaceNoLock();
  const auto& q = stepOut.targetDofPos;

  // Drive one Jolt SwingTwistConstraint in Body Space:
  //   q_target_BS_policy = conj(bindParent) * q_cmd_policy * bindChild.
  // Identity on X-SOMA (world-aligned T-pose bind), exact calibrated rotation on any other rig!
  auto driveJoint = [&](int32_t childPartIdx, const QuatWxyz& parentBindPol, const QuatWxyz& childBindPol,
                        float rx, float ry, float rz, const JointPdParams& pd) {
    if(childPartIdx <= 0)
      return;
    const auto& map = settings->GetBodyIndexToConstraintIndex();
    const int cIdx = (size_t(childPartIdx) < map.size())
                       ? map[size_t(childPartIdx)]
                       : (childPartIdx - 1);
    if(cIdx < 0 || size_t(cIdx) >= ragdoll.GetConstraintCount())
      return;
    auto* base = ragdoll.GetConstraint(cIdx);
    if(base == nullptr || base->GetSubType() != JPH::EConstraintSubType::SwingTwist)
      return;
    auto* st = static_cast<JPH::SwingTwistConstraint*>(base);

    if(!std::isfinite(rx) || !std::isfinite(ry) || !std::isfinite(rz)) {
      stats.allFinite = false;
      return;
      }
    stats.maxTargetRad = std::max({stats.maxTargetRad, std::abs(rx), std::abs(ry), std::abs(rz)});

    const QuatWxyz qCmdPol  = eulerXYZToQuat(rx, ry, rz);
    const QuatWxyz qBsPol   = quatNorm(quatMul(quatMul(quatConj(parentBindPol), qCmdPol), childBindPol));
    const JPH::Quat qBsJolt = policyToJoltQuat(qBsPol).Normalized();

    st->SetSwingMotorState(JPH::EMotorState::Position);
    st->SetTwistMotorState(JPH::EMotorState::Position);
    st->SetMaxFrictionTorque(0.f);
    for(auto* motor : {&st->GetSwingMotorSettings(), &st->GetTwistMotorSettings()}) {
      motor->mSpringSettings.mMode      = JPH::ESpringMode::StiffnessAndDamping;
      motor->mSpringSettings.mStiffness = pd.kp * 1.45f;
      motor->mSpringSettings.mDamping   = pd.kv * 1.08f;
      motor->SetTorqueLimit(pd.maxTorqueNm * 1.20f);
      }
    st->SetTargetOrientationBS(qBsJolt);

    const JPH::BodyID bid = ragdoll.GetBodyID(childPartIdx);
    if(!bid.IsInvalid())
      bi.ActivateBody(bid);
    ++stats.drivenMotors;
    };

  // Abdomen: split 50/50 across Spine + Chest on 17-part rigs (2x per-joint kp/kv so two series
  // springs match 15-part humanoid.xml effective stiffness!), or 100% Pelvis->Chest on 15-part rigs.
  if(spinePart.joltPartIndex > 0) {
    auto pd = jointPdForRole(BoneRole::Spine);
    pd.kp *= 2.f;
    pd.kv *= 2.f;
    pd.maxTorqueNm *= 1.5f;
    driveJoint(spinePart.joltPartIndex, bindings[0].bindRotPolicy, spinePart.bindRotPolicy,
               0.5f * q[0], 0.5f * q[1], 0.5f * q[2], pd);
    driveJoint(bindings[1].joltPartIndex, spinePart.bindRotPolicy, bindings[1].bindRotPolicy,
               0.5f * q[0], 0.5f * q[1], 0.5f * q[2], pd);
    } else {
    driveJoint(bindings[1].joltPartIndex, bindings[0].bindRotPolicy, bindings[1].bindRotPolicy,
               q[0], q[1], q[2], jointPdForRole(BoneRole::Chest));
    }

  // Neck: split 50/50 across Neck + Head on 17-part rigs (2x per-joint kp/kv to prevent head droop!).
  if(neckPart.joltPartIndex > 0) {
    auto pd = jointPdForRole(BoneRole::Neck);
    pd.kp *= 2.f;
    pd.kv *= 2.f;
    pd.maxTorqueNm *= 1.5f;
    driveJoint(neckPart.joltPartIndex, bindings[1].bindRotPolicy, neckPart.bindRotPolicy,
               0.5f * q[3], 0.5f * q[4], 0.5f * q[5], pd);
    driveJoint(bindings[2].joltPartIndex, neckPart.bindRotPolicy, bindings[2].bindRotPolicy,
               0.5f * q[3], 0.5f * q[4], 0.5f * q[5], pd);
    } else {
    driveJoint(bindings[2].joltPartIndex, bindings[1].bindRotPolicy, bindings[2].bindRotPolicy,
               q[3], q[4], q[5], jointPdForRole(BoneRole::Head));
    }

  // Arms & legs (exact 10 remaining actuated joints; elbows = +Z, knees = +Y per PARC humanoid.xml).
  driveJoint(bindings[3].joltPartIndex,  bindings[1].bindRotPolicy,  bindings[3].bindRotPolicy,  q[6],  q[7],  q[8],  jointPdForRole(BoneRole::RightUpperArm));
  driveJoint(bindings[4].joltPartIndex,  bindings[3].bindRotPolicy,  bindings[4].bindRotPolicy,  0.f,   0.f,   q[9],  jointPdForRole(BoneRole::RightLowerArm));
  driveJoint(bindings[6].joltPartIndex,  bindings[1].bindRotPolicy,  bindings[6].bindRotPolicy,  q[10], q[11], q[12], jointPdForRole(BoneRole::LeftUpperArm));
  driveJoint(bindings[7].joltPartIndex,  bindings[6].bindRotPolicy,  bindings[7].bindRotPolicy,  0.f,   0.f,   q[13], jointPdForRole(BoneRole::LeftLowerArm));
  driveJoint(bindings[9].joltPartIndex,  bindings[0].bindRotPolicy,  bindings[9].bindRotPolicy,  q[14], q[15], q[16], jointPdForRole(BoneRole::RightThigh));
  driveJoint(bindings[10].joltPartIndex, bindings[9].bindRotPolicy,  bindings[10].bindRotPolicy, 0.f,   q[17], 0.f,   jointPdForRole(BoneRole::RightCalf));
  driveJoint(bindings[11].joltPartIndex, bindings[10].bindRotPolicy, bindings[11].bindRotPolicy, q[18], q[19], q[20], jointPdForRole(BoneRole::RightFoot));
  driveJoint(bindings[12].joltPartIndex, bindings[0].bindRotPolicy,  bindings[12].bindRotPolicy, q[21], q[22], q[23], jointPdForRole(BoneRole::LeftThigh));
  driveJoint(bindings[13].joltPartIndex, bindings[12].bindRotPolicy, bindings[13].bindRotPolicy, 0.f,   q[24], 0.f,   jointPdForRole(BoneRole::LeftCalf));
  driveJoint(bindings[14].joltPartIndex, bindings[13].bindRotPolicy, bindings[14].bindRotPolicy, q[25], q[26], q[27], jointPdForRole(BoneRole::LeftFoot));

  // Neutral wrist stabilization (hands are passive in the 28-DoF policy, hold soft bind alignment).
  const JointPdParams wristPd{120.f, 12.f, 45.f};
  if(bindings[5].joltPartIndex > 0)
    driveJoint(bindings[5].joltPartIndex, bindings[4].bindRotPolicy, bindings[5].bindRotPolicy, 0.f, 0.f, 0.f, wristPd);
  if(bindings[8].joltPartIndex > 0)
    driveJoint(bindings[8].joltPartIndex, bindings[7].bindRotPolicy, bindings[8].bindRotPolicy, 0.f, 0.f, 0.f, wristPd);

  return stats;
  }

RagdollController::RagdollController(std::unique_ptr<SkillRouter> inRouter,
                                     SkillRouter::GroundHeightFn groundZ,
                                     const std::vector<BoneRole>& partRoles,
                                     const std::vector<JPH::Quat>& bindWorldRotJolt,
                                     const std::vector<JPH::Vec3>& bindWorldPosJolt)
  : router(std::move(inRouter)), groundHeightFn(std::move(groundZ)) {
  driver.bind(partRoles, bindWorldRotJolt, bindWorldPosJolt);
  }

bool RagdollController::requestManeuver(ManeuverKind kind, float obstacleHeightM,
                                        const Vec3f& anchorPosPolicy, float anchorYawRad) {
  if(!router || !router->requestManeuver(kind, obstacleHeightM, anchorPosPolicy, anchorYawRad))
    return false;
  settledUprightSec = 0.f;
  accumSec          = ControlPeriodSec; // evaluate maneuver policy on the very next physics step
  return true;
  }

void RagdollController::setSkillEnabled(SkillBit bit, bool enabled) {
  if(router)
    router->setSkillEnabled(bit, enabled);
  }

bool RagdollController::isSkillEnabled(SkillBit bit) const {
  return router && router->isSkillEnabled(bit);
  }

uint8_t RagdollController::activeSkillBit() const {
  return router ? router->activeSkillBit() : uint8_t(SkillBit::Loco);
  }

bool RagdollController::inManeuver() const {
  return router && router->inManeuver();
  }

void JoltActiveDriver::preparePhysicsBodies(JPH::Ragdoll& ragdoll, JPH::PhysicsSystem& system) const {
  auto& bi = system.GetBodyInterfaceNoLock();
  // Match Phase 1 humanoid_model.py (contype=2, conaffinity=1, friction=1.0 on all limbs):
  // disable intra-ragdoll self-collisions so deep parkour tucks (knees to chest, arms across torso)
  // never jam against own limbs, while every part still collides cleanly with floor & world obstacles.
  const uint32_t nBodies = uint32_t(ragdoll.GetBodyCount());
  JPH::Ref<JPH::GroupFilterTable> noSelfFilter = new JPH::GroupFilterTable(nBodies);
  // Jolt's GroupFilterTable stores only distinct unordered pairs (N*(N-1)/2 bits).
  for(uint32_t a = 0; a < nBodies; ++a)
    for(uint32_t b = a + 1; b < nBodies; ++b)
      noSelfFilter->DisableCollision(a, b);
  for(size_t i = 0; i < ragdoll.GetBodyCount(); ++i) {
    const JPH::BodyID bid = ragdoll.GetBodyID(int(i));
    if(bid.IsInvalid())
      continue;
    bi.SetFriction(bid, 1.0f);
    bi.SetRestitution(bid, 0.f);
    JPH::BodyLockWrite lock(system.GetBodyLockInterfaceNoLock(), bid);
    if(lock.Succeeded() && lock.GetBody().IsDynamic()) {
      auto& body = lock.GetBody();
      const auto gid = body.GetCollisionGroup().GetGroupID();
      const uint32_t useGid = (gid != JPH::CollisionGroup::cInvalidGroup) ? gid : 1u;
      body.SetCollisionGroup(JPH::CollisionGroup(noSelfFilter.GetPtr(), useGid, uint32_t(i)));
      auto* mp = body.GetMotionProperties();
      mp->SetLinearDamping(0.02f);
      mp->SetAngularDamping(0.05f);
      // Match MuJoCo humanoid_model.py joint armature (0.02 kg*m^2) on rotational inertia axes:
      // without armature, light distal limbs (hands I=0.0005, feet I=0.0033) have invI=300..2000,
      // starving Jolt PGS joint motor torque propagation during jumps, hand-plants, and rolls!
      const JPH::Vec3 invI = mp->GetInverseInertiaDiagonal();
      auto addArmature = [](float invAxis) -> float {
        return (invAxis > 0.f) ? (1.f / (1.f / invAxis + 0.025f)) : 0.f;
        };
      mp->SetInverseInertia(JPH::Vec3(addArmature(invI.GetX()), addArmature(invI.GetY()), addArmature(invI.GetZ())),
                            mp->GetInertiaRotation());
      }
    }
  // Replace round capsule feet with flat shoe-box soles (9.6 cm wide x 5.5 cm tall x 19.0 cm long)
  // anchored directly under the ankle joint (5.0 cm heel behind ankle, 14.0 cm forefoot ahead, matching
  // humanoid.xml support polygon), with sole BOTTOM flush with the bind ground plane (Y=0) and
  // CenterOfMass preserved identically via OffsetCenterOfMassShape (zero deltaCOM on ankle constraint!).
  const auto* settings = ragdoll.GetRagdollSettings();
  for(size_t footCi : {size_t(11), size_t(14)}) {
    const int32_t pi = bindings[footCi].joltPartIndex;
    if(pi < 0 || size_t(pi) >= ragdoll.GetBodyCount())
      continue;
    const JPH::BodyID bid = ragdoll.GetBodyID(pi);
    if(bid.IsInvalid())
      continue;
    const JPH::ShapeRefC oldShape = bi.GetShape(bid);
    const JPH::Quat bindRotJolt   = policyToJoltQuat(bindings[footCi].bindRotPolicy).Normalized();
    const JPH::Quat soleRot       = bindRotJolt.Conjugated().Normalized();
    const JPH::Vec3 comOld        = oldShape ? oldShape->GetCenterOfMass() : JPH::Vec3::sZero();
    constexpr float soleHalfY     = 0.0275f;
    float soleBottomCh            = -0.055f;
    if(oldShape) {
      const JPH::Mat44 comBindXf = JPH::Mat44::sRotationTranslation(bindRotJolt, bindRotJolt * comOld);
      const auto charBounds      = oldShape->GetWorldSpaceBounds(comBindXf, JPH::Vec3::sReplicate(1.f));
      soleBottomCh               = charBounds.mMin.GetY();
      if(settings != nullptr && size_t(pi) < settings->mParts.size()) {
        const float bindAnkleY = float(settings->mParts[size_t(pi)].mPosition.GetY());
        // Clamp against bind-pose ground plane (Y=0) so HitZones toe-sphere padding below the boot
        // sole cannot push the collider below the visual boot bottom!
        if(bindAnkleY > 0.04f && bindAnkleY < 0.25f)
          soleBottomCh = std::max(soleBottomCh, -bindAnkleY);
        }
      }
    // Match humanoid.xml foot support polygon (9.0 x 5.5 x 17.7 cm at +4.5 cm forward of ankle),
    // scaled proportionally to character height (1.0x on 1.75 m X-SOMA/humanoid.xml, ~1.10x on 1.90 m Hero).
    float footScale = 1.f;
    if(settings != nullptr && bindings[0].joltPartIndex >= 0 &&
       size_t(bindings[0].joltPartIndex) < settings->mParts.size()) {
      const float pelvY = float(settings->mParts[size_t(bindings[0].joltPartIndex)].mPosition.GetY());
      if(pelvY > 0.65f && pelvY < 1.35f)
        footScale = std::clamp(pelvY / 0.88f, 0.85f, 1.18f);
      }
    // Anchor shoe-box directly relative to the actual ankle joint pivot (GetLocalSpacePosition2),
    // which handles both rigs where body origin == ankle (OpenGothic / X-SOMA) and rigs where body
    // origin == foot COM (headless humanoid.xml contract test)!
    JPH::Vec3 ankleCh = JPH::Vec3::sZero();
    if(settings != nullptr && pi > 0) {
      const auto& map = settings->GetBodyIndexToConstraintIndex();
      const int cIdx = (size_t(pi) < map.size()) ? map[size_t(pi)] : (pi - 1);
      if(cIdx >= 0 && size_t(cIdx) < ragdoll.GetConstraintCount()) {
        const auto* base = ragdoll.GetConstraint(cIdx);
        if(base != nullptr && base->GetSubType() == JPH::EConstraintSubType::SwingTwist) {
          const auto* st = static_cast<const JPH::SwingTwistConstraint*>(base);
          ankleCh = bindRotJolt * (comOld + st->GetLocalSpacePosition2());
          }
        }
      }
    const JPH::Vec3 boxCtrCh(ankleCh.GetX(), soleBottomCh + soleHalfY, ankleCh.GetZ() + 0.045f * footScale);
    const JPH::Vec3 soleCenterLocal = soleRot * boxCtrCh;
    JPH::ShapeRefC box  = new JPH::BoxShape(JPH::Vec3(0.045f * footScale, soleHalfY, 0.0885f * footScale));
    JPH::ShapeRefC sole = new JPH::RotatedTranslatedShape(soleCenterLocal, soleRot, box);
    const JPH::Vec3 comDelta = comOld - sole->GetCenterOfMass();
    JPH::ShapeRefC finalSole = (comDelta.LengthSq() > 1.e-8f)
      ? JPH::ShapeRefC(new JPH::OffsetCenterOfMassShape(sole, comDelta))
      : sole;
    bi.SetShape(bid, finalSole, false, JPH::EActivation::Activate);
    }
  // Raise PGS solver iterations on the active parkour hero's articulated chain (28 vel / 12 pos)
  // so coupled leg/torso springs converge tightly without multi-frame lag. Preserve exact anatomical
  // 1-DoF hinge limits on knees/elbows and tight ankle limits built by Ragdoll; only ensure ball
  // joints (torso, shoulders, hips) allow full athletic ROM (2.6 rad) for rolls and mantles.
  auto isBallRomPart = [&](int32_t pi) -> bool {
    if(pi == spinePart.joltPartIndex)
      return true;
    for(size_t ci : {size_t(1), size_t(3), size_t(6), size_t(9), size_t(12)}) {
      if(bindings[ci].joltPartIndex == pi)
        return true;
      }
    return false;
    };
  for(size_t i = 0; i < ragdoll.GetConstraintCount(); ++i) {
    auto* base = ragdoll.GetConstraint(int(i));
    if(base == nullptr)
      continue;
    base->SetNumVelocityStepsOverride(24);
    base->SetNumPositionStepsOverride(12);
    }
  if(settings != nullptr) {
    const auto& map = settings->GetBodyIndexToConstraintIndex();
    auto widenConstraint = [&](int32_t pi, float normCone, float planeCone, float twistLim) {
      if(pi <= 0 || size_t(pi) >= ragdoll.GetBodyCount())
        return;
      const int cIdx = (size_t(pi) < map.size()) ? map[size_t(pi)] : int(pi - 1);
      if(cIdx < 0 || size_t(cIdx) >= ragdoll.GetConstraintCount())
        return;
      auto* base = ragdoll.GetConstraint(cIdx);
      if(base != nullptr && base->GetSubType() == JPH::EConstraintSubType::SwingTwist) {
        auto* st = static_cast<JPH::SwingTwistConstraint*>(base);
        st->SetNormalHalfConeAngle(std::max(st->GetNormalHalfConeAngle(), normCone));
        st->SetPlaneHalfConeAngle(std::max(st->GetPlaneHalfConeAngle(), planeCone));
        st->SetTwistMinAngle(std::min(st->GetTwistMinAngle(), -twistLim));
        st->SetTwistMaxAngle(std::max(st->GetTwistMaxAngle(),  twistLim));
        }
      };
    // Ball joints (torso, shoulders, hips): full athletic ROM for rolls and mantles.
    for(size_t pi = 1; pi < ragdoll.GetBodyCount(); ++pi) {
      if(isBallRomPart(int32_t(pi)))
        widenConstraint(int32_t(pi), 2.6f, 2.6f, 2.6f);
      }
    // Ankles: allow full -45..+50 deg dorsiflexion/plantarflexion (ragdoll_rig caps dorsiflexion at +18 deg)
    // while keeping tight lateral/twist limits (~26 deg) so ankles never collapse sideways onto tiptoes!
    for(size_t footCi : {size_t(11), size_t(14)})
      widenConstraint(bindings[footCi].joltPartIndex, 0.95f, 0.45f, 0.45f);
    // Neck & head: allow full athletic chin-tuck (~49 deg) during shoulder rolls.
    widenConstraint(neckPart.joltPartIndex, 0.85f, 0.65f, 0.80f);
    widenConstraint(bindings[2].joltPartIndex, 0.85f, 0.65f, 0.80f);
    }
  }

void RagdollController::fixedStep(float deltaSeconds, JPH::Ragdoll& ragdoll, JPH::PhysicsSystem& system) {
  if(!router || driver.boundPartCount() < 12)
    return;
  if(!initialized)
    driver.preparePhysicsBodies(ragdoll, system);
  const float dt = std::max(deltaSeconds, 0.f);
  activeSec += dt;
  accumSec  += dt;
  if(!initialized || accumSec >= ControlPeriodSec - 1.e-4f) {
    BodyObservationInput obs;
    if(driver.extractObservation(ragdoll, system, groundHeightFn, obs)) {
      if(!initialized) {
        router->resetToLoco(obs);
        initialized = true;
        }
      lastStepOut = router->step(obs, command);
      const QuatWxyz rq = quatNorm(obs.rootRotWxyz);
      const float upZ   = 1.f - 2.f * (rq.x * rq.x + rq.y * rq.y);
      const float relZ  = obs.rootPos.z - obs.groundZ;
      const float spdXY      = std::hypot(obs.rootLinVel.x, obs.rootLinVel.y);
      const float angXY      = std::hypot(obs.rootAngVelW.x, obs.rootAngVelW.y);
      const float desSpd     = std::hypot(command.desiredVelX, command.desiredVelY);
      const float maxExitSpd = std::max(0.85f, desSpd + 0.85f);
      uprightNow = (upZ >= 0.88f && relZ >= 0.68f);
      if(!router->inManeuver() && uprightNow && spdXY <= maxExitSpd && angXY <= 2.2f)
        settledUprightSec += ControlPeriodSec;
      else
        settledUprightSec = 0.f;
      }
    accumSec = std::fmod(accumSec, ControlPeriodSec);
    }
  if(lastStepOut.valid)
    lastStats = driver.applyMotorTargets(lastStepOut, ragdoll, system);
  }

} // namespace Parkour
