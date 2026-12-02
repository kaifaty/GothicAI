#include "ragdoll_rig.h"

#include "graphics/mesh/skeleton.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <numeric>

namespace RagdollRig {

namespace {

constexpr float Pi = 3.14159265358979323846f;
constexpr float Gravity = 9.81f;

std::atomic<int> v2Override{-1};

bool hasSubstr(std::string_view name, std::string_view part) {
  return name.find(part) != std::string_view::npos;
  }

JPH::Vec3 perpendicular(JPH::Vec3Arg axis, JPH::Vec3Arg preferred) {
  auto result = preferred - axis * preferred.Dot(axis);
  if(result.IsNearZero())
    result = axis.GetNormalizedPerpendicular();
  return result.Normalized();
  }

JPH::Vec3 bindPositionMeters(const Skeleton& sk, size_t bone) {
  const auto* m = sk.tr[bone].data();
  return JPH::Vec3(m[12] * .01f, m[13] * .01f, m[14] * .01f);
  }

struct JointRange final {
  float flexMin, flexMax, sideMin, sideMax, twistMin, twistMax;
  };

void anatomicalCone(JPH::SwingTwistConstraintSettings& joint,
                    JPH::Vec3Arg bone, JPH::Vec3Arg neutral,
                    JPH::Vec3Arg front, JPH::Vec3Arg side, JPH::Vec3Arg medial,
                    const JointRange& r) {
  constexpr float rad = Pi / 180.f;
  const auto f = perpendicular(neutral, front);
  const auto s = perpendicular(f, perpendicular(neutral, side));
  const auto offset = f * ((r.flexMin + r.flexMax) * .5f * rad) +
                      s * ((r.sideMin + r.sideMax) * .5f * rad);
  auto centre = JPH::Quat::sIdentity();
  if(offset.LengthSq() > 1.e-8f)
    centre = JPH::Quat::sRotation(neutral.Cross(offset).Normalized(), offset.Length());
  const auto c  = (centre * neutral).Normalized();
  const auto cf = (centre * f).Normalized();
  joint.mTwistAxis1 = c;
  joint.mPlaneAxis1 = cf;
  joint.mTwistAxis2 = bone;
  joint.mPlaneAxis2 = perpendicular(bone, JPH::Quat::sFromTo(c, bone) * cf);
  joint.mPlaneHalfConeAngle  = (r.flexMax - r.flexMin) * .5f * rad;
  joint.mNormalHalfConeAngle = (r.sideMax - r.sideMin) * .5f * rad;
  const bool positive = c.Cross(cf).Dot(medial) >= 0.f;
  joint.mTwistMinAngle = (positive ? r.twistMin : -r.twistMax) * rad;
  joint.mTwistMaxAngle = (positive ? r.twistMax : -r.twistMin) * rad;
  }

bool isDescendantOf(const Skeleton& sk, size_t bone, size_t ancestor) {
  if(ancestor >= sk.nodes.size() || bone >= sk.nodes.size() || bone == ancestor)
    return false;
  size_t cur = sk.nodes[bone].parent;
  for(size_t limit = 0; cur < sk.nodes.size() && limit < sk.nodes.size(); ++limit) {
    if(cur == ancestor)
      return true;
    cur = sk.nodes[cur].parent;
    }
  return false;
  }

float roleTorqueGain(BoneRole role) {
  switch(role) {
    case BoneRole::Spine:
    case BoneRole::Spine1:
    case BoneRole::Chest:
    case BoneRole::UpperChest:
      return 1.6f;
    case BoneRole::LeftThigh:
    case BoneRole::RightThigh:
      return 1.6f;
    case BoneRole::LeftCalf:
    case BoneRole::RightCalf:
      return 1.4f;
    case BoneRole::LeftUpperArm:
    case BoneRole::RightUpperArm:
      return 1.35f;
    case BoneRole::Neck:
    case BoneRole::Head:
      return 1.3f;
    case BoneRole::LeftLowerArm:
    case BoneRole::RightLowerArm:
      return 1.2f;
    case BoneRole::LeftHand:
    case BoneRole::RightHand:
    case BoneRole::LeftFoot:
    case BoneRole::RightFoot:
      return 1.0f;
    default:
      return 1.2f;
    }
  }

} // namespace

bool activeRagdollV2() {
  int val = v2Override.load(std::memory_order_relaxed);
  if(val >= 0)
    return val != 0;
  const char* env = std::getenv("OPENGOTHIC_ACTIVE_RAGDOLL_V2");
  const bool enabled = env == nullptr || env[0] == 0 || std::string_view(env) != "0";
  int expected = -1;
  v2Override.compare_exchange_strong(expected, enabled ? 1 : 0, std::memory_order_relaxed);
  return v2Override.load(std::memory_order_relaxed) != 0;
  }

void setActiveRagdollV2(bool enabled) {
  v2Override.store(enabled ? 1 : 0, std::memory_order_relaxed);
  }

std::vector<BoneRole> classifyBones(const Skeleton& sk) {
  std::vector<BoneRole> roles(sk.nodes.size(), BoneRole::Count);
  const auto& profile = sk.skeletonProfile();

  // Priority order: canonical humanoid roles before quadruped/alias fallbacks.
  // Chest is assigned before Spine1/Spine so 2-spine rigs mark their upper torso as Chest.
  static constexpr BoneRole Priority[] = {
    BoneRole::Pelvis,
    BoneRole::Chest,
    BoneRole::Spine,
    BoneRole::Spine1,
    BoneRole::UpperChest,
    BoneRole::Neck,
    BoneRole::Head,
    BoneRole::Jaw,
    BoneRole::LeftEye,
    BoneRole::RightEye,
    BoneRole::LeftClavicle,
    BoneRole::LeftUpperArm,
    BoneRole::LeftLowerArm,
    BoneRole::LeftHand,
    BoneRole::LeftFinger,
    BoneRole::RightClavicle,
    BoneRole::RightUpperArm,
    BoneRole::RightLowerArm,
    BoneRole::RightHand,
    BoneRole::RightFinger,
    BoneRole::LeftThigh,
    BoneRole::LeftCalf,
    BoneRole::LeftFoot,
    BoneRole::LeftToe,
    BoneRole::RightThigh,
    BoneRole::RightCalf,
    BoneRole::RightFoot,
    BoneRole::RightToe,
    BoneRole::Tail,
    BoneRole::Root,
    };

  for(BoneRole role : Priority) {
    const size_t idx = profile.find(role);
    if(idx < roles.size() && roles[idx] == BoneRole::Count)
      roles[idx] = role;
    }
  return roles;
  }

bool isHumanoidRig(const Skeleton& sk) {
  const auto& profile = sk.skeletonProfile();
  if(!profile.isHumanoid())
    return false;
  // Gothic quadrupeds (Wolf, Molerat, Warg, etc.) reuse BIP01 arm/leg names on a horizontal
  // spine with a tail. Require no tail and an upright biped torso in bind pose.
  if(profile.find(BoneRole::Tail) != SkeletonProfile::Invalid)
    return false;
  const size_t pelvis = profile.find(BoneRole::Pelvis);
  const size_t head   = profile.find(BoneRole::Head);
  const size_t lFoot  = profile.find(BoneRole::LeftFoot);
  const size_t rFoot  = profile.find(BoneRole::RightFoot);
  if(pelvis >= sk.tr.size() || head >= sk.tr.size() ||
     lFoot >= sk.tr.size()  || rFoot >= sk.tr.size())
    return false;
  const auto pPelvis = bindPositionMeters(sk, pelvis);
  const auto pHead   = bindPositionMeters(sk, head);
  const float footY  = 0.5f * (bindPositionMeters(sk, lFoot).GetY() + bindPositionMeters(sk, rFoot).GetY());
  const float dy     = pHead.GetY() - pPelvis.GetY();
  const float horiz  = std::hypot(pHead.GetX() - pPelvis.GetX(), pHead.GetZ() - pPelvis.GetZ());
  const float height = pHead.GetY() - footY;
  return dy > 0.25f && height > 0.5f && dy > horiz && dy > 0.28f * height;
  }

bool shouldMergeBoneV2(const Skeleton& sk, const std::vector<BoneRole>& roles,
                       size_t bone, size_t& targetBone) {
  if(bone >= sk.nodes.size() || bone >= roles.size())
    return false;
  const auto& profile = sk.skeletonProfile();
  const BoneRole role = roles[bone];

  // 1. Clavicles merge into Chest (shoulder girdle moves with ribcage, not neck).
  if(role == BoneRole::LeftClavicle || role == BoneRole::RightClavicle) {
    size_t host = profile.find(BoneRole::Chest);
    if(host == SkeletonProfile::Invalid) host = profile.find(BoneRole::Spine1);
    if(host == SkeletonProfile::Invalid) host = profile.find(BoneRole::Spine);
    if(host < sk.nodes.size() && host != bone) {
      targetBone = host;
      return true;
      }
    }

  // 2. Intermediate Spine1 merges into Spine (3-segment torso: Pelvis -> Spine -> Chest).
  if(role == BoneRole::Spine1) {
    const size_t spine = profile.find(BoneRole::Spine);
    const size_t chest = profile.find(BoneRole::Chest);
    if(spine < sk.nodes.size() && chest < sk.nodes.size() && spine != bone && chest != bone) {
      targetBone = spine;
      return true;
      }
    }

  // 3. Distinct UpperChest merges into Chest.
  if(role == BoneRole::UpperChest) {
    const size_t chest = profile.find(BoneRole::Chest);
    if(chest < sk.nodes.size() && chest != bone) {
      targetBone = chest;
      return true;
      }
    }

  // 4. All finger bones / descendants of LeftHand/RightHand merge into Hand.
  const size_t lHand = profile.find(BoneRole::LeftHand);
  if(lHand < sk.nodes.size() && (role == BoneRole::LeftFinger || isDescendantOf(sk, bone, lHand))) {
    targetBone = lHand;
    return true;
    }
  const size_t rHand = profile.find(BoneRole::RightHand);
  if(rHand < sk.nodes.size() && (role == BoneRole::RightFinger || isDescendantOf(sk, bone, rHand))) {
    targetBone = rHand;
    return true;
    }

  // 5. All toe bones / descendants of LeftFoot/RightFoot merge into Foot.
  const size_t lFoot = profile.find(BoneRole::LeftFoot);
  if(lFoot < sk.nodes.size() && (role == BoneRole::LeftToe || isDescendantOf(sk, bone, lFoot))) {
    targetBone = lFoot;
    return true;
    }
  const size_t rFoot = profile.find(BoneRole::RightFoot);
  if(rFoot < sk.nodes.size() && (role == BoneRole::RightToe || isDescendantOf(sk, bone, rFoot))) {
    targetBone = rFoot;
    return true;
    }

  // 6. Jaw, eyes and any descendants of Head merge into Head.
  const size_t head = profile.find(BoneRole::Head);
  if(head < sk.nodes.size() &&
     (role == BoneRole::Jaw || role == BoneRole::LeftEye || role == BoneRole::RightEye ||
      isDescendantOf(sk, bone, head))) {
    targetBone = head;
    return true;
    }

  return false;
  }

float anatomicalMassWeight(BoneRole role, bool hasNeck) {
  // de Leva (1996) / Winter human body-segment percentages (sum = 100% for 17-part rig):
  //   Pelvis 14.0, Spine 13.5, Chest 19.0, Neck 2.5, Head 6.2,
  //   UpperArm 3.0x2, LowerArm 1.8x2, Hand 1.0x2,
  //   Thigh 10.5x2, Calf 4.6x2, Foot 1.5x2 -> Total = 100.0%.
  // Max adjacent parent/child mass ratio: Chest/Neck = 7.6:1, Chest/UpperArm = 6.33:1 (all <= 10:1).
  switch(role) {
    case BoneRole::Pelvis:        return 14.0f;
    case BoneRole::Spine:         return 13.5f;
    case BoneRole::Spine1:        return 8.0f;
    case BoneRole::Chest:         return 19.0f;
    case BoneRole::UpperChest:    return 10.0f;
    case BoneRole::Neck:          return 2.5f;
    case BoneRole::Head:          return hasNeck ? 6.2f : 8.7f;
    case BoneRole::LeftUpperArm:
    case BoneRole::RightUpperArm: return 3.0f;
    case BoneRole::LeftLowerArm:
    case BoneRole::RightLowerArm: return 1.8f;
    case BoneRole::LeftHand:
    case BoneRole::RightHand:     return 1.0f;
    case BoneRole::LeftThigh:
    case BoneRole::RightThigh:    return 10.5f;
    case BoneRole::LeftCalf:
    case BoneRole::RightCalf:     return 4.6f;
    case BoneRole::LeftFoot:
    case BoneRole::RightFoot:     return 1.5f;
    case BoneRole::LeftClavicle:
    case BoneRole::RightClavicle: return 1.2f;
    case BoneRole::LeftFinger:
    case BoneRole::RightFinger:   return 0.4f;
    case BoneRole::LeftToe:
    case BoneRole::RightToe:      return 0.5f;
    default:                      return 0.f;
    }
  }

BodyAxes computeBodyAxes(const Skeleton& sk, const std::vector<BoneRole>&) {
  BodyAxes result;
  if(!isHumanoidRig(sk))
    return result;
  const auto& profile = sk.skeletonProfile();
  const size_t lt     = profile.find(BoneRole::LeftThigh);
  const size_t rt     = profile.find(BoneRole::RightThigh);
  const size_t head   = profile.find(BoneRole::Head);
  const size_t pelvis = profile.find(BoneRole::Pelvis);
  const size_t lu     = profile.find(BoneRole::LeftUpperArm);
  const size_t ru     = profile.find(BoneRole::RightUpperArm);
  if(lt >= sk.tr.size() || rt >= sk.tr.size() || head >= sk.tr.size() ||
     pelvis >= sk.tr.size() || lu >= sk.tr.size() || ru >= sk.tr.size())
    return result;

  const auto pLt   = bindPositionMeters(sk, lt);
  const auto pRt   = bindPositionMeters(sk, rt);
  const auto pHead = bindPositionMeters(sk, head);
  const auto left  = pLt - pRt;
  if(left.LengthSq() < 1.e-6f || pHead.GetY() <= pLt.GetY())
    return result;

  result.left    = left.Normalized();
  result.up      = perpendicular(result.left, JPH::Vec3::sAxisY());
  result.forward = result.left.Cross(result.up).Normalized();

  // Orient forward using foot -> toe vectors when present in the skeleton.
  const size_t lf   = profile.find(BoneRole::LeftFoot);
  const size_t rf   = profile.find(BoneRole::RightFoot);
  const size_t ltoe = profile.find(BoneRole::LeftToe);
  const size_t rtoe = profile.find(BoneRole::RightToe);
  JPH::Vec3 frontHint = JPH::Vec3::sZero();
  if(lf < sk.tr.size() && ltoe < sk.tr.size())
    frontHint += bindPositionMeters(sk, ltoe) - bindPositionMeters(sk, lf);
  if(rf < sk.tr.size() && rtoe < sk.tr.size())
    frontHint += bindPositionMeters(sk, rtoe) - bindPositionMeters(sk, rf);

  if(frontHint.LengthSq() > 1.e-6f) {
    if(result.forward.Dot(frontHint) < 0.f)
      result.forward = -result.forward;
    } else if(result.forward.Dot(JPH::Vec3::sAxisZ()) < 0.f) {
    // Fallback for rigs without toe bones: standard model-forward (+Z).
    result.forward = -result.forward;
    }
  result.valid = true;
  return result;
  }

bool isHingeRole(BoneRole role, bool& isKnee) {
  switch(role) {
    case BoneRole::LeftCalf:
    case BoneRole::RightCalf:
      isKnee = true;
      return true;
    case BoneRole::LeftLowerArm:
    case BoneRole::RightLowerArm:
      isKnee = false;
      return true;
    default:
      isKnee = false;
      return false;
    }
  }

bool buildHumanoidJoint(JPH::SwingTwistConstraintSettings& joint,
                        size_t partIndex,
                        const std::vector<PartMeta>& parts,
                        const BodyAxes& axes) {
  if(partIndex >= parts.size() || parts[partIndex].parent < 0)
    return false;
  const auto& src  = parts[partIndex];
  const auto  here = src.bind.GetTranslation();
  const auto& par  = parts[size_t(src.parent)];

  // The bone runs to the child that continues its chain; an end part continues its parent.
  JPH::Vec3 bone = (here - par.bind.GetTranslation()).NormalizedOr(axes.up);
  bool hasChainChild = false;
  for(const auto& child : parts) {
    if(child.parent == int(partIndex) &&
       child.role != BoneRole::LeftClavicle && child.role != BoneRole::RightClavicle &&
       child.role != BoneRole::LeftThigh    && child.role != BoneRole::RightThigh &&
       child.role != BoneRole::LeftUpperArm && child.role != BoneRole::RightUpperArm) {
      const auto d = child.bind.GetTranslation() - here;
      if(d.LengthSq() > 1.e-8f) {
        bone = d.Normalized();
        hasChainChild = true;
        break;
        }
      }
    }

  const float side = isRightRole(src.role) ? -1.f : 1.f;
  const auto  lateral = axes.left * side;

  switch(src.role) {
    case BoneRole::LeftThigh:
    case BoneRole::RightThigh:
      anatomicalCone(joint, bone, -axes.up, axes.forward, lateral, -lateral, {-12, 105, -15, 38, -30, 25});
      return true;
    case BoneRole::LeftFoot:
    case BoneRole::RightFoot: {
      // When Toe is merged into Foot (v2 17-part rig), Foot has no child in `parts`, so
      // `here - par` points straight down (-axes.up) and would be collinear with `axes.up`!
      // Always orient the foot axis along forward whenever no toe child exists or it is vertical.
      const JPH::Vec3 footBone = (!hasChainChild || std::abs(bone.Dot(axes.up)) > 0.85f) ? axes.forward : bone;
      anatomicalCone(joint, footBone, footBone, axes.up, lateral, lateral, {-38, 18, -12, 12, -10, 10});
      return true;
      }
    case BoneRole::LeftToe:
    case BoneRole::RightToe:
      anatomicalCone(joint, bone, bone, axes.up, lateral, lateral, {-20, 35, -10, 10, -5, 5});
      return true;
    case BoneRole::Spine:
    case BoneRole::Spine1:
    case BoneRole::Chest:
    case BoneRole::UpperChest:
      anatomicalCone(joint, bone, bone, axes.forward, axes.left, axes.left, {-8, 22, -10, 10, -12, 12});
      return true;
    case BoneRole::Neck:
      anatomicalCone(joint, bone, bone, axes.forward, axes.left, axes.left, {-18, 28, -14, 14, -22, 22});
      return true;
    case BoneRole::Head:
      anatomicalCone(joint, bone, bone, axes.forward, axes.left, axes.left, {-18, 28, -12, 12, -26, 26});
      return true;
    case BoneRole::LeftClavicle:
    case BoneRole::RightClavicle:
      anatomicalCone(joint, bone, bone, axes.forward, axes.up, axes.up, {-12, 12, -8, 15, -10, 10});
      return true;
    case BoneRole::LeftUpperArm:
    case BoneRole::RightUpperArm:
      anatomicalCone(joint, bone, -axes.up, axes.forward, lateral, -lateral, {-45, 130, -25, 115, -60, 60});
      return true;
    case BoneRole::LeftHand:
    case BoneRole::RightHand: {
      // Wrist flexion/deviation only; pronation/supination lives in the forearm, not an +-80 deg wrist twist.
      const JPH::Vec3 handSide = std::abs(bone.Dot(axes.up)) > 0.85f ? lateral : axes.up;
      anatomicalCone(joint, bone, bone, axes.forward, handSide, handSide, {-50, 50, -20, 25, -15, 15});
      return true;
      }
    case BoneRole::LeftFinger:
    case BoneRole::RightFinger:
      anatomicalCone(joint, bone, bone, axes.forward, axes.up, axes.up, {-30, 30, -20, 20, -10, 10});
      return true;
    default:
      return false;
    }
  }

float jointFriction(BoneRole role, std::string_view fallbackName, float massKg) {
  if(role != BoneRole::Count) {
    if(isHeadRole(role)) return .3f * massKg;
    if(isLegRole(role))  return .2f * massKg;
    if(isArmRole(role))  return .4f * massKg;
    return .6f * massKg;
    }
  if(hasSubstr(fallbackName, "NECK") || hasSubstr(fallbackName, "HEAD")) return .3f * massKg;
  if(hasSubstr(fallbackName, "THIGH") || hasSubstr(fallbackName, "CALF") ||
     hasSubstr(fallbackName, "FOOT")  || hasSubstr(fallbackName, "TOE")) return .2f * massKg;
  if(hasSubstr(fallbackName, "CLAVICLE") || hasSubstr(fallbackName, "ARM") ||
     hasSubstr(fallbackName, "HAND")     || hasSubstr(fallbackName, "FINGER")) return .4f * massKg;
  return .6f * massKg;
  }

float buoyancyFraction(BoneRole role, std::string_view fallbackName) {
  if(role != BoneRole::Count) {
    if(isHeadRole(role) || role == BoneRole::Jaw) return .95f;
    if(isArmRole(role) || isLegRole(role) || role == BoneRole::Tail) return 1.f;
    return .9f;
    }
  if(hasSubstr(fallbackName, "HEAD") || hasSubstr(fallbackName, "NECK") ||
     hasSubstr(fallbackName, "JAW")  || hasSubstr(fallbackName, "KIEFER")) return .95f;
  if(hasSubstr(fallbackName, "CLAVICLE") || hasSubstr(fallbackName, "ARM") ||
     hasSubstr(fallbackName, "HAND")     || hasSubstr(fallbackName, "FINGER") ||
     hasSubstr(fallbackName, "THIGH")    || hasSubstr(fallbackName, "CALF") ||
     hasSubstr(fallbackName, "HORSELINK")|| hasSubstr(fallbackName, "FOOT") ||
     hasSubstr(fallbackName, "TOE")      || hasSubstr(fallbackName, "LEG") ||
     hasSubstr(fallbackName, "TAIL")     || hasSubstr(fallbackName, "CLAW") ||
     hasSubstr(fallbackName, "ZANGE")    || hasSubstr(fallbackName, "PINCER") ||
     hasSubstr(fallbackName, "FUEHLER")  || hasSubstr(fallbackName, "WING")) return 1.f;
  return .9f;
  }

void assignAnatomicalMassShares(std::vector<PartMeta>& parts) {
  bool hasNeck = false;
  for(const auto& p : parts)
    if(p.role == BoneRole::Neck) {
      hasNeck = true;
      break;
      }

  float sum = 0.f;
  for(auto& p : parts) {
    const float w = anatomicalMassWeight(p.role, hasNeck);
    p.massShare = w > 0.f ? w : 1.0f;
    sum += p.massShare;
    }
  if(sum > 0.f) {
    for(auto& p : parts)
      p.massShare /= sum;
    }
  }

void computeSubtreeTorques(std::vector<PartMeta>& parts,
                           const std::vector<JPH::Vec3>& partComLocal,
                           const std::vector<float>& partRadius,
                           float totalMassKg,
                           bool useAnatomicalMass) {
  const size_t n = parts.size();
  if(n == 0)
    return;

  float totalVolume = 0.f;
  for(const auto& p : parts)
    totalVolume += p.volume;

  std::vector<float> mass(n, 0.f);
  std::vector<JPH::Vec3> comWorld(n, JPH::Vec3::sZero());
  for(size_t i = 0; i < n; ++i) {
    if(useAnatomicalMass && parts[i].massShare > 0.f)
      mass[i] = totalMassKg * parts[i].massShare;
    else
      mass[i] = totalVolume > 0.f ? totalMassKg * parts[i].volume / totalVolume : totalMassKg / float(n);
    const JPH::Vec3 local = i < partComLocal.size() ? partComLocal[i] : JPH::Vec3::sZero();
    comWorld[i] = parts[i].bind * local;
    }

  // Bottom-up subtree accumulation (parts are ordered shallowest-first).
  std::vector<float> subMass = mass;
  std::vector<JPH::Vec3> subMassCom(n, JPH::Vec3::sZero());
  for(size_t i = 0; i < n; ++i)
    subMassCom[i] = comWorld[i] * mass[i];

  for(size_t i = n; i-- > 0;) {
    const int p = parts[i].parent;
    if(p >= 0 && size_t(p) < n) {
      subMass[size_t(p)]    += subMass[i];
      subMassCom[size_t(p)] += subMassCom[i];
      }
    }

  // Build subtree membership and parallel-axis rotational inertia around each part's joint anchor.
  for(size_t i = 0; i < n; ++i) {
    const JPH::Vec3 jointPos = parts[i].bind.GetTranslation();
    const float mSub = std::max(0.05f, subMass[i]);
    const JPH::Vec3 subCom = subMassCom[i] / mSub;
    const float lever = std::max(0.05f, (subCom - jointPos).Length());

    float subInertia = 0.f;
    for(size_t k = i; k < n; ++k) {
      // Check whether k is in subtree(i).
      size_t cur = k;
      bool inSubtree = (cur == i);
      for(size_t limit = 0; !inSubtree && cur < n && parts[cur].parent >= 0 && limit < n; ++limit) {
        cur = size_t(parts[cur].parent);
        if(cur == i)
          inSubtree = true;
        }
      if(!inSubtree)
        continue;
      const float r = k < partRadius.size() ? partRadius[k] : 0.05f;
      const float distSq = (comWorld[k] - jointPos).LengthSq();
      subInertia += mass[k] * (distSq + 0.4f * r * r);
      }

    // tau_max = k_role * (m_sub * g * L_sub + c_dyn * I_sub)
    constexpr float cDyn = 18.f; // rad/s^2 reference peak angular acceleration
    const float tauGrav = mSub * Gravity * lever;
    const float tauDyn  = cDyn * subInertia;
    const float gain    = roleTorqueGain(parts[i].role);

    parts[i].subtreeMass   = mSub;
    parts[i].subtreeLever  = lever;
    parts[i].nominalTorque = std::clamp(gain * (tauGrav + tauDyn), 1.5f, 450.f);
    }
  }

float recoveryYawDeg(const Tempest::Vec3& bodyAxisXZ, const Tempest::Vec3& clipAxisXZ) {
  // Tempest::Matrix4x4::rotateOY(theta) maps (mx, 0, mz) -> (c*mx + s*mz, 0, -s*mx + c*mz),
  // so phi_world = phi_model + theta where phi = atan2(x, z).
  // Npc::recoverRagdoll builds rotateOY(90 - angle), hence angle = 90 - theta_deg.
  const float phiBody = std::atan2(bodyAxisXZ.x, bodyAxisXZ.z);
  const float phiClip = std::atan2(clipAxisXZ.x, clipAxisXZ.z);
  float theta = phiBody - phiClip;
  while(theta >  Pi) theta -= 2.f * Pi;
  while(theta < -Pi) theta += 2.f * Pi;
  return 90.f - theta * (180.f / Pi);
  }

bool isRightRole(BoneRole role) {
  switch(role) {
    case BoneRole::RightClavicle:
    case BoneRole::RightUpperArm:
    case BoneRole::RightLowerArm:
    case BoneRole::RightHand:
    case BoneRole::RightFinger:
    case BoneRole::RightThigh:
    case BoneRole::RightCalf:
    case BoneRole::RightFoot:
    case BoneRole::RightToe:
      return true;
    default:
      return false;
    }
  }

bool isLeftRole(BoneRole role) {
  switch(role) {
    case BoneRole::LeftClavicle:
    case BoneRole::LeftUpperArm:
    case BoneRole::LeftLowerArm:
    case BoneRole::LeftHand:
    case BoneRole::LeftFinger:
    case BoneRole::LeftThigh:
    case BoneRole::LeftCalf:
    case BoneRole::LeftFoot:
    case BoneRole::LeftToe:
      return true;
    default:
      return false;
    }
  }

bool isArmRole(BoneRole role) {
  switch(role) {
    case BoneRole::LeftClavicle:
    case BoneRole::LeftUpperArm:
    case BoneRole::LeftLowerArm:
    case BoneRole::LeftHand:
    case BoneRole::LeftFinger:
    case BoneRole::RightClavicle:
    case BoneRole::RightUpperArm:
    case BoneRole::RightLowerArm:
    case BoneRole::RightHand:
    case BoneRole::RightFinger:
      return true;
    default:
      return false;
    }
  }

bool isLegRole(BoneRole role) {
  switch(role) {
    case BoneRole::LeftThigh:
    case BoneRole::LeftCalf:
    case BoneRole::LeftFoot:
    case BoneRole::LeftToe:
    case BoneRole::RightThigh:
    case BoneRole::RightCalf:
    case BoneRole::RightFoot:
    case BoneRole::RightToe:
      return true;
    default:
      return false;
    }
  }

bool isFootRole(BoneRole role) {
  switch(role) {
    case BoneRole::LeftFoot:
    case BoneRole::LeftToe:
    case BoneRole::RightFoot:
    case BoneRole::RightToe:
      return true;
    default:
      return false;
    }
  }

bool isHeadRole(BoneRole role) {
  return role == BoneRole::Neck || role == BoneRole::Head;
  }

bool isSpineRole(BoneRole role) {
  return role == BoneRole::Spine || role == BoneRole::Spine1 ||
         role == BoneRole::Chest || role == BoneRole::UpperChest;
  }

bool isTorsoRole(BoneRole role) {
  return role == BoneRole::Pelvis || isSpineRole(role);
  }

bool isImpactRole(BoneRole role) {
  return role == BoneRole::Pelvis || isSpineRole(role) || role == BoneRole::Head;
  }

} // namespace RagdollRig
