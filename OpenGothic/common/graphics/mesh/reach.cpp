#include "reach.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <string_view>

#include "skeleton.h"
#include "skeletonprofile.h"

using namespace Tempest;
using namespace IkMath;

Reach::Probe Reach::playerProbe;
const void*  Reach::probeNpc = nullptr;
Reach::Probe Reach::subjectProbe;

namespace {

constexpr float Pi  = 3.14159265358979323846f;
constexpr float Deg = Pi / 180.f;

float smooth(float k) {
  k = std::clamp(k, 0.f, 1.f);
  return k * k * (3.f - 2.f * k);
  }

Vec3 flat(const Vec3& v) {
  return normalize(Vec3(v.x, 0, v.z));
  }

float angleDeg(const Vec3& a, const Vec3& b) {
  return std::acos(std::clamp(dot(normalize(a), normalize(b)), -1.f, 1.f)) / Deg;
  }

bool containsCaseInsensitive(std::string_view hay, std::string_view needle) {
  if(needle.empty() || hay.size() < needle.size())
    return false;
  for(size_t i = 0; i + needle.size() <= hay.size(); ++i) {
    bool match = true;
    for(size_t j = 0; j < needle.size(); ++j) {
      if(std::tolower(static_cast<unsigned char>(hay[i + j])) !=
         std::tolower(static_cast<unsigned char>(needle[j]))) {
        match = false;
        break;
        }
      }
    if(match)
      return true;
    }
  return false;
  }

// Extracts the signed axial twist angle (radians) of a world-space rotation matrix about unit axis.
float twistAngleAboutAxis(const Mat3& rot, const Vec3& unitAxis) {
  Quat q = toQuat(rot);
  if(q.w < 0.f)
    q = {-q.w, -q.x, -q.y, -q.z};
  const float proj = q.x * unitAxis.x + q.y * unitAxis.y + q.z * unitAxis.z;
  return 2.f * std::atan2(proj, q.w);
  }

} // namespace

Reach::Form& Reach::form() {
  static Form f;
  return f;
  }

float Reach::warnRayLength(float avgSpeed, float radius, float armLength, bool v2) {
  if(!v2)
    return 260.f;
  const float lo = std::max(armLength * 0.70f, 35.f);
  const float hi = std::max(armLength * 1.35f, lo);
  return std::clamp(avgSpeed * 0.22f + radius, lo, hi);
  }

void Reach::setSkeleton(const Skeleton* sk) {
  *this = Reach();
  if(sk == nullptr || sk->tr.size() != sk->nodes.size())
    return;
  const auto& nodes = sk->nodes;
  auto findName = [&](std::string_view name) {
    for(size_t i = 0; i < nodes.size(); ++i)
      if(nodes[i].name == name)
        return i;
    return size_t(-1);
    };
  auto findBone = [&](BoneRole role, std::string_view fallback) {
    const size_t byRole = sk->findRole(role);
    if(byRole < nodes.size())
      return byRole;
    return fallback.empty() ? size_t(-1) : findName(fallback);
    };
  auto isUnder = [&](size_t id, size_t root) {
    for(size_t i = id; i < nodes.size(); i = nodes[i].parent)
      if(i == root)
        return true;
    return false;
    };
  auto tree = [&](size_t root, std::vector<size_t>& out) {
    for(size_t i = 0; i < nodes.size(); ++i)
      if(isUnder(i, root))
        out.push_back(i);
    };

  pelvis = findBone(BoneRole::Pelvis, "BIP01 PELVIS");
  if(pelvis < nodes.size())
    tree(pelvis, pelvisTree);

  chest = findBone(BoneRole::Chest, "BIP01 SPINE2");
  if(chest == size_t(-1))
    chest = findBone(BoneRole::UpperChest, "");
  if(chest == size_t(-1))
    chest = findBone(BoneRole::Spine1, "BIP01 SPINE1");
  if(chest == size_t(-1))
    chest = findBone(BoneRole::Spine, "BIP01 SPINE");
  if(chest < nodes.size())
    tree(chest, chestTree);

  spine = findBone(BoneRole::Spine, "BIP01 SPINE");
  if(spine == size_t(-1))
    spine = findBone(BoneRole::Spine1, "BIP01 SPINE1");
  if(spine == size_t(-1))
    spine = chest;
  if(spine < nodes.size())
    tree(spine, spineTree);

  feet[0] = findBone(BoneRole::LeftFoot,  "BIP01 L FOOT");
  feet[1] = findBone(BoneRole::RightFoot, "BIP01 R FOOT");

  struct LegRoles final {
    BoneRole         thigh, calf, foot;
    std::string_view fThigh, fCalf, fFoot;
    };
  static constexpr LegRoles legSpec[2] = {
    {BoneRole::LeftThigh,  BoneRole::LeftCalf,  BoneRole::LeftFoot,  "BIP01 L THIGH", "BIP01 L CALF", "BIP01 L FOOT"},
    {BoneRole::RightThigh, BoneRole::RightCalf, BoneRole::RightFoot, "BIP01 R THIGH", "BIP01 R CALF", "BIP01 R FOOT"},
    };
  for(size_t s = 0; s < 2; ++s) {
    auto& leg = legs[s];
    leg.thigh = findBone(legSpec[s].thigh, legSpec[s].fThigh);
    leg.calf  = findBone(legSpec[s].calf,  legSpec[s].fCalf);
    leg.foot  = findBone(legSpec[s].foot,  legSpec[s].fFoot);
    if(pelvis < nodes.size() && leg.thigh < nodes.size() && leg.calf < nodes.size() && leg.foot < nodes.size() &&
       isUnder(leg.thigh, pelvis) && isUnder(leg.calf, leg.thigh) && isUnder(leg.foot, leg.calf)) {
      tree(leg.thigh, leg.thighTree);
      tree(leg.calf,  leg.calfTree);
      tree(leg.foot,  leg.footTree);
      leg.length = length(position(sk->tr[leg.calf]) - position(sk->tr[leg.thigh])) +
                   length(position(sk->tr[leg.foot]) - position(sk->tr[leg.calf]));
      leg.valid  = leg.length > 10.f;
      }
    }

  struct ArmRoles final {
    BoneRole         clavicle, upper, fore, hand, finger;
    std::string_view fClav, fUpper, fFore, fHand, fFinger;
    };
  static constexpr ArmRoles roleSpec[2] = {
    {BoneRole::LeftClavicle,  BoneRole::LeftUpperArm,  BoneRole::LeftLowerArm,  BoneRole::LeftHand,  BoneRole::LeftFinger,
     "BIP01 L CLAVICLE", "BIP01 L UPPERARM", "BIP01 L FOREARM", "BIP01 L HAND", "BIP01 L FINGER0"},
    {BoneRole::RightClavicle, BoneRole::RightUpperArm, BoneRole::RightLowerArm, BoneRole::RightHand, BoneRole::RightFinger,
     "BIP01 R CLAVICLE", "BIP01 R UPPERARM", "BIP01 R FOREARM", "BIP01 R HAND", "BIP01 R FINGER0"},
    };

  for(size_t i = 0; i < 2; ++i) {
    auto& a = arms[i];
    const auto& spec = roleSpec[i];
    a.clavicle = findBone(spec.clavicle, spec.fClav);
    a.upper    = findBone(spec.upper,    spec.fUpper);
    a.fore     = findBone(spec.fore,     spec.fFore);
    a.hand     = findBone(spec.hand,     spec.fHand);
    a.finger   = findBone(spec.finger,   spec.fFinger);
    if(a.upper == size_t(-1) || a.fore == size_t(-1) || a.hand == size_t(-1))
      return;
    if(!isUnder(a.fore, a.upper) || !isUnder(a.hand, a.fore))
      return;
    if(a.clavicle != size_t(-1) && !isUnder(a.upper, a.clavicle))
      a.clavicle = size_t(-1);

    // Optional native forearm twist bone (glTF/MPFB/UE) directly under forearm and not an ancestor of hand.
    for(size_t n = 0; n < nodes.size(); ++n) {
      if(nodes[n].parent == a.fore && n != a.hand && !isUnder(a.hand, n) &&
         containsCaseInsensitive(nodes[n].name, "twist")) {
        a.foreTwist = n;
        break;
        }
      }

    if(a.clavicle != size_t(-1))
      tree(a.clavicle, a.clavicleTree);
    tree(a.upper, a.upperTree);
    tree(a.fore, a.foreTree);
    if(a.foreTwist != size_t(-1))
      tree(a.foreTwist, a.foreTwistTree);
    tree(a.hand, a.handTree);
    if(a.finger != size_t(-1))
      tree(a.finger, a.fingerTree);

    a.length = length(position(sk->tr[a.fore]) - position(sk->tr[a.upper])) +
               length(position(sk->tr[a.hand]) - position(sk->tr[a.fore]));
    if(a.length < 1.f)
      return;
    }

  for(size_t i = 0; i < 2; ++i) {
    // where the fingers and the palm are in the hand bone's frame: the hand has one finger bone, the palm is what
    // the bind pose says - arms spread have it down, arms that hang have it at the thigh
    auto&      a     = arms[i];
    const Mat3 bind  = rotationOf(sk->tr[a.hand]);
    const Vec3 wrist = position(sk->tr[a.hand]);
    Vec3 fingers = a.finger != size_t(-1) ? position(sk->tr[a.finger]) - wrist : wrist - position(sk->tr[a.fore]);
    if(length(fingers) < Eps)
      fingers = wrist - position(sk->tr[a.fore]);
    fingers = normalize(fingers);
    Vec3 palm = Vec3(0, -1, 0);
    if(std::abs(fingers.y) > 0.7f)
      palm = flat(position(sk->tr[arms[1 - i].hand]) - wrist);
    palm = normalize(palm - fingers * dot(palm, fingers));
    if(length(palm) < Eps)
      return;
    a.fingersLocal = mul(transpose(bind), fingers);
    a.palmLocal    = mul(transpose(bind), palm);
    if(a.finger != size_t(-1))
      a.fingerBind = mul(transpose(bind), rotationOf(sk->tr[a.finger]));
    }
  valid = true;
  }

float Reach::armLength() const {
  return valid ? std::min(arms[0].length, arms[1].length) + Palm : 0.f;
  }

float Reach::brakeAbsorbFactor() const {
  if(!v2Mode || brakeMs < 0.f || brakeStrength <= 0.f)
    return 0.f;
  // Phase 1 (0..160 ms): smooth center-of-mass absorption into flexed knees and pelvis cushion.
  if(brakeMs <= 160.f)
    return brakeStrength * std::sin(0.5f * Pi * (brakeMs / 160.f));
  // Phase 2 (160..440 ms): smooth elastic return back into calm standing Idle.
  if(brakeMs < 440.f) {
    const float u = (brakeMs - 160.f) / 280.f;
    return brakeStrength * (1.f - smooth(u));
    }
  return 0.f;
  }

float Reach::brakePitchDeg() const {
  if(!v2Mode || brakeMs < 0.f || brakeStrength <= 0.f)
    return 0.f;
  // Phase 1 (0..160 ms): forward momentum absorption into chest/hands (up to +9.5 deg).
  if(brakeMs <= 160.f) {
    const float t = brakeMs / 160.f;
    return 9.5f * brakeStrength * std::sin(0.5f * Pi * t);
    }
  // Phase 2 (160..440 ms): smooth rebound with subtle elastic settle (-1.5 deg dip) back to 0 deg Idle.
  if(brakeMs < 440.f) {
    const float u    = (brakeMs - 160.f) / 280.f;
    const float drop = 9.5f * (1.f - smooth(u));
    const float dip  = -1.5f * std::sin(Pi * u);
    return brakeStrength * (drop + dip);
    }
  return 0.f;
  }

bool Reach::update(const Input& in) {
  if(!valid)
    return false;
  const Form& f = form();
  const bool wasAny = isActive();
  const float wasCombatPull = combatPullW;
  v2Mode = in.v2;
  toward = in.toward;
  facing = in.facing;

  // Combat-stance wall clearance (1H/2H/Bow/CBow): smooth pull-back near wall, 0 ms instant drop on attack/parade/dodge.
  if(in.v2 && in.combatStance != CombatStance::None && !in.combatBusy) {
    combatStance = in.combatStance;
    const float goal = std::clamp(in.combatWall, 0.f, 1.f);
    const float step = float(in.dt) / (goal > combatPullW ? V2CombatPullInMs : V2CombatPullOutMs);
    combatPullW = std::clamp(combatPullW + std::clamp(goal - combatPullW, -step, step), 0.f, 1.f);
    } else {
    combatStance = in.combatStance;
    combatPullW  = 0.f;
    arms[0].combatPullDeg = 0.f;
    arms[1].combatPullDeg = 0.f;
    }
  const bool combatChanged = (wasCombatPull > 0.f) || (combatPullW > 0.f);

  std::array<bool, 2> want = {
    in.active && in.free[0] && in.target[0].found,
    in.active && in.free[1] && in.target[1].found,
    };
  if(in.active && in.external)
    externalMode = true;
  else if(!in.active && arms[0].w <= 0.f && arms[1].w <= 0.f)
    externalMode = false;

  if(in.v2 && in.active && in.waist && !in.external)
    waistMode = true;
  else if((!in.active || in.external) && arms[0].w <= 0.f && arms[1].w <= 0.f)
    waistMode = false;
  else if(!in.v2)
    waistMode = false;

  if(in.v2 && !in.external) {
    // Reset one-shot release lock only once the player backs away / leaves the obstacle.
    if(!in.active && !in.stopping) {
      brakeReleased = false;
      brakeMs       = -1.f;
      brakeStrength = 0.f;
      }

    // Track entry speed while approaching (before stop decelerates the capsule).
    if(in.active || in.stopping) {
      if(!wasAny && !wasStopping) {
        entrySpeed    = in.approachSpeed;
        leadElapsedMs = 0.f;
        } else if(!in.stopping) {
        entrySpeed = std::max(entrySpeed, in.approachSpeed);
        }
      }

    // Trigger one-shot AAA wall-stop absorb + rebound cycle when stopping from a run.
    if(in.stopping && !wasStopping && !brakeReleased) {
      const float spd = std::max(entrySpeed, in.approachSpeed);
      if(spd >= V2RunMinSpeed) {
        brakeMs       = 0.f;
        brakeStrength = std::clamp((spd - 160.f) / 180.f, 0.35f, 1.f);
        } else {
        // Calm walk-up stop: stay in Idle without raising hands.
        brakeReleased = true;
        }
      }
    if(brakeMs >= 0.f) {
      brakeMs += float(in.dt);
      // After brief impact cushion (200 ms), release hands naturally back into calm Idle even if W stays held.
      if(brakeMs >= V2ReleaseMs)
        brakeReleased = true;
      }
    wasStopping = in.stopping;

    if(brakeReleased || entrySpeed < V2RunMinSpeed) {
      // Never glue hands to a wall on slow walks or after the brief stop cushion completes.
      want = {false, false};
      } else if(want[0] || want[1]) {
      const Vec3 fz = flat(in.facing);
      const Vec3 tz = flat(in.toward);
      const float approachDeg = (length(fz) > Eps && length(tz) > Eps) ? angleDeg(fz, tz) : 0.f;

      if(approachDeg > 15.f) {
        // Angled brush (> 15 deg): only the wall-side arm cushions briefly, then releases cleanly.
        if(!in.stopping && leadElapsedMs >= V2BrushMaxMs) {
          brakeReleased = true;
          want = {false, false};
          } else {
          int nearIdx = (in.nearArm == 0 || in.nearArm == 1) ? in.nearArm : -1;
          if(nearIdx < 0)
            nearIdx = want[0] && !want[1] ? 0 : (want[1] && !want[0] ? 1 : (leadArm >= 0 ? leadArm : 0));
          leadArm = nearIdx;
          want[size_t(1 - nearIdx)] = false;
          }
        } else {
        // Head-on run (<= 15 deg): lock leading hand on entry (from step phase hint if provided).
        if(leadArm < 0 || !want[size_t(leadArm)]) {
          if((in.leadArmHint == 0 || in.leadArmHint == 1) && want[size_t(in.leadArmHint)])
            leadArm = in.leadArmHint;
          else if(want[0] && !want[1])
            leadArm = 0;
          else if(want[1] && !want[0])
            leadArm = 1;
          else
            leadArm = 1;
          }
        const size_t trail = size_t(1 - leadArm);
        if(entrySpeed < V2TwoHandSpeed) {
          // Moderate run: single leading hand cushion.
          want[trail] = false;
          } else if(want[trail] && !arms[trail].has && arms[trail].w <= 0.f && leadElapsedMs < V2LeadDelay) {
          // Full head-on sprint: stagger trailing hand by 70 ms so arms don't shoot out like mirrored robots.
          want[trail] = false;
          }
        }
      leadElapsedMs += float(in.dt);
      }
    } else {
    leadArm       = -1;
    leadElapsedMs = 0.f;
    entrySpeed    = 0.f;
    wasStopping   = false;
    brakeReleased = false;
    brakeMs       = -1.f;
    brakeStrength = 0.f;
    pelvisDropCm  = 0.f;
    pelvisBackCm  = 0.f;
    torsoYawDeg   = 0.f;
    torsoPitchDeg = 0.f;
    }

  bool any = false;
  for(size_t i = 0; i < 2; ++i) {
    auto&       a   = arms[i];
    const auto& t   = in.target[i];
    const bool  was = a.w > 0.f;
    if(want[i]) {
      if(!a.has) {
        a.point   = t.point;
        a.normal  = t.normal;
        a.planted = false;
        } else if(!a.planted || !t.fixed) {
        // not on it yet, or it moves: follow, softly
        const float k = 1.f - std::exp(-float(in.dt) / std::max(f.follow, 1.f));
        a.point  += (t.point - a.point) * k;
        a.normal  = normalize(a.normal + (t.normal - a.normal) * k);
        if(!t.fixed)
          a.planted = false;
        }
      a.fixed = t.fixed;
      a.has   = true;
      }
    const float inMs  = externalMode ? V2ExternalInMs  : f.in;
    const float outMs = externalMode ? V2ExternalOutMs : f.out;
    const float step = float(in.dt) / std::max(want[i] ? inMs : outMs, 1.f);
    a.w = std::clamp(a.w + std::clamp((want[i] ? 1.f : 0.f) - a.w, -step, step), 0.f, 1.f);
    if(!(a.w > 0.f)) {
      a.has             = false;
      a.planted         = false;
      a.gap             = 0;
      a.slip            = 0;
      a.forearmTwistDeg = 0;
      a.clavicleDeg     = 0;
      }
    any |= was || a.w > 0.f;
    }

  const bool brakeActive = in.v2 && !externalMode && brakeMs >= 0.f && brakeMs <= V2BrakeTotalMs;
  if(!isActive()) {
    leadArm       = -1;
    leadElapsedMs = 0.f;
    waistMode     = false;
    externalMode  = false;
    if(!in.stopping && !in.active)
      entrySpeed = 0.f;
    pelvisDropCm  = 0.f;
    pelvisBackCm  = 0.f;
    torsoYawDeg   = 0.f;
    torsoPitchDeg = 0.f;
    }
  return any || brakeActive || combatChanged;
  }

void Reach::applyPelvisBrakeV2(Matrix4x4* tr, size_t numBones) {
  pelvisDropCm = 0.f;
  pelvisBackCm = 0.f;
  if(!v2Mode || externalMode || pelvis >= numBones || !legs[0].valid || !legs[1].valid)
    return;
  const float absorb = brakeAbsorbFactor();
  const float w0 = arms[0].has ? smooth(arms[0].w) : 0.f;
  const float w1 = arms[1].has ? smooth(arms[1].w) : 0.f;
  const float wMax = std::max(w0, w1);

  float waistDrop = 0.f;
  if(waistMode && wMax > Eps) {
    // Compute exact gentle knee-flex drop needed so shoulders reach 75..85 cm tabletops cleanly (gap <= 1 cm).
    for(size_t i = 0; i < 2; ++i) {
      const auto& a = arms[i];
      if(!a.has || a.w <= 0.f || a.normal.y < 0.7f || a.upper >= numBones)
        continue;
      const float wi = smooth(a.w);
      const Vec3 sh = position(tr[a.upper]);
      const Vec3 tz = flat(toward);
      const Vec3 wristGuess = a.point + a.normal * PalmThick - (length(tz) > Eps ? tz * Palm : Vec3());
      const float horiz = std::max(0.f, std::hypot(wristGuess.x - sh.x, wristGuess.z - sh.z) - 9.f * wi);
      const float reachLim = a.length * 0.94f;
      const float maxDy = std::sqrt(std::max(0.f, reachLim * reachLim - horiz * horiz));
      // Account for ~1.2 cm spine-lean drop + ~2.5 cm clavicle depression before arm IK.
      const float curDy = (sh.y - wristGuess.y) - 3.5f * wi;
      if(curDy > maxDy)
        waistDrop = std::max(waistDrop, (curDy - maxDy) * wi);
      }
    waistDrop = std::clamp(waistDrop, 0.f, V2WaistDropMaxCm);
    }

  if(absorb <= 1.e-3f && waistDrop <= 0.05f)
    return;
  const Vec3 tz = flat(toward);
  if(length(tz) < Eps)
    return;
  for(size_t s = 0; s < 2; ++s)
    if(legs[s].thigh >= numBones || legs[s].calf >= numBones || legs[s].foot >= numBones)
      return;

  float dropY  = std::max(4.5f * absorb, waistDrop);
  float backCm = waistMode ? 0.f : (5.5f * absorb);

  // Record exact FootIk-planted foot positions, orientations, and knee forward poles before shifting pelvis.
  Vec3 footPos[2];
  Mat3 footRot[2];
  Vec3 kneePole[2];
  const Vec3 fwdFallback = length(flat(facing)) > Eps ? flat(facing) : tz;
  for(size_t s = 0; s < 2; ++s) {
    const auto& leg = legs[s];
    const Vec3  hip = position(tr[leg.thigh]);
    const Vec3  kn  = position(tr[leg.calf]);
    footPos[s]      = position(tr[leg.foot]);
    footRot[s]      = rotationOf(tr[leg.foot]);
    const Vec3 legLine = normalize(footPos[s] - hip);
    const Vec3 knOff   = (kn - hip) - legLine * dot(kn - hip, legLine);
    kneePole[s] = length(knOff) > 1.5f ? normalize(knOff) : fwdFallback;
    }

  // Clamp backward cushion shift if either leg would overstretch beyond 99.5% length.
  for(size_t s = 0; s < 2; ++s) {
    const Vec3 hipNow   = position(tr[legs[s].thigh]);
    const Vec3 hipAfter = hipNow + Vec3(0.f, -dropY, 0.f) - tz * backCm;
    const float maxDist = legs[s].length * 0.995f;
    if(length(footPos[s] - hipAfter) > maxDist) {
      backCm *= 0.5f;
      const Vec3 hipHalf = hipNow + Vec3(0.f, -dropY, 0.f) - tz * backCm;
      if(length(footPos[s] - hipHalf) > maxDist)
        backCm = 0.f;
      }
    }

  const Vec3 delta = Vec3(0.f, -dropY, 0.f) - tz * backCm;
  for(size_t b : pelvisTree) {
    if(b < numBones) {
      tr[b].set(3, 0, tr[b].at(3, 0) + delta.x);
      tr[b].set(3, 1, tr[b].at(3, 1) + delta.y);
      tr[b].set(3, 2, tr[b].at(3, 2) + delta.z);
      }
    }

  // Re-pin both feet to their exact floor positions and orientations via 2-bone leg IK.
  for(size_t s = 0; s < 2; ++s) {
    const auto& leg = legs[s];
    TwoBone tb;
    if(twoBone(tr, leg.thigh, leg.calf, leg.foot, leg.thighTree, leg.calfTree,
               footPos[s], kneePole[s], 0.999f, 0.f, tb)) {
      const Mat3 curFoot = rotationOf(tr[leg.foot]);
      rotateAbout(tr, leg.footTree, mul(footRot[s], transpose(curFoot)), position(tr[leg.foot]));
      }
    }
  pelvisDropCm = dropY;
  pelvisBackCm = backCm;
  }

void Reach::applyTorsoV2(Matrix4x4* tr, size_t numBones) {
  torsoYawDeg   = 0.f;
  torsoPitchDeg = 0.f;
  if(!v2Mode || externalMode || chest >= numBones)
    return;
  const float w0 = arms[0].has ? smooth(arms[0].w) : 0.f;
  const float w1 = arms[1].has ? smooth(arms[1].w) : 0.f;
  const float wMax = std::max(w0, w1);
  const float bPitch = brakePitchDeg();
  const float cPull  = smooth(combatPullW);
  if(wMax <= Eps && std::abs(bPitch) <= 0.05f && cPull <= Eps)
    return;

  Vec3 tz = flat(toward);
  if(length(tz) < Eps)
    tz = flat(facing);
  if(length(tz) < Eps)
    return;

  // Yaw: gently turn upper torso toward the active/leading hand (up to 7.5 deg for 1-hand, ~3.4 deg contrapposto).
  float yawDeg = 0.f;
  if(wMax > Eps) {
    const Vec3 sh0 = position(tr[arms[0].upper]);
    const Vec3 sh1 = position(tr[arms[1].upper]);
    const Vec3 leftDir = flat(sh0 - sh1);
    const Vec3 fwdDir  = normalize(cross(leftDir, Up));
    if(length(leftDir) > Eps && length(fwdDir) > Eps) {
      const float bias = (w0 - w1);
      float leadBias = 0.f;
      if(leadArm == 0) leadBias = 0.45f;
      else if(leadArm == 1) leadBias = -0.45f;
      yawDeg = std::clamp(-(bias * 7.5f + (1.f - std::abs(bias)) * leadBias * 7.5f) * wMax, -8.f, 8.f);
      }
    }
  if(cPull > Eps && combatStance == CombatStance::W1H && wMax <= Eps) {
    // Open the right weapon shoulder slightly away from the wall in 1H stance.
    yawDeg = std::clamp(yawDeg + 4.5f * cPull, -8.f, 8.f);
    }

  // Pitch:
  // - Waist obstacle (tabletop): 12..16 deg forward lean from lower spine so palms rest cleanly on 75..85 cm tops.
  // - Combat stance near wall: upright correction (cancels S_1HRUN forward lean so head doesn't enter wall).
  // - Standard vertical wall: gentle braced lean + Wall-Stop v2 momentum brake.
  float pitchDeg = 0.f;
  const bool useWaistSpine = waistMode && wMax > Eps && spine < numBones;
  if(useWaistSpine) {
    const float waistPitch = V2WaistPitchDeg * wMax + std::max(0.f, bPitch) * 0.20f;
    pitchDeg = std::clamp(waistPitch, 0.f, V2WaistPitchMax);
    } else {
    float combatPitch = 0.f;
    if(cPull > Eps) {
      if(combatStance == CombatStance::W1H)
        combatPitch = V2Combat1HUpright * cPull;
      else if(combatStance == CombatStance::W2H)
        combatPitch = -6.f * cPull;
      else if(combatStance == CombatStance::Bow || combatStance == CombatStance::CBow)
        combatPitch = -5.f * cPull;
      }
    const float fwdScale  = 1.f - cPull;
    const float basePitch = 2.5f * wMax * fwdScale;
    const float brakeAdd  = bPitch * fwdScale;
    pitchDeg = std::clamp(basePitch + brakeAdd + combatPitch, -12.f, 12.f);
    }

  const size_t pivotBone = useWaistSpine ? spine : chest;
  const auto&  pivotTree = useWaistSpine ? spineTree : chestTree;
  const Vec3   pivot     = position(tr[pivotBone]);
  const Vec3   pitchAxis = normalize(cross(Up, tz));
  Mat3 rot = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
  if(std::abs(yawDeg) > 0.05f)
    rot = mul(axisAngle(Up, yawDeg * Deg), rot);
  if(std::abs(pitchDeg) > 0.05f && length(pitchAxis) > Eps)
    rot = mul(axisAngle(pitchAxis, pitchDeg * Deg), rot);

  rotateAbout(tr, pivotTree, rot, pivot);
  torsoYawDeg   = yawDeg;
  torsoPitchDeg = pitchDeg;
  }

void Reach::applyCombatPullbackV2(Matrix4x4* tr, size_t numBones) {
  arms[0].combatPullDeg = 0.f;
  arms[1].combatPullDeg = 0.f;
  if(!v2Mode || combatStance == CombatStance::None)
    return;
  const float k = smooth(combatPullW);
  if(k <= Eps)
    return;
  Vec3 tz = flat(toward);
  if(length(tz) < Eps)
    tz = flat(facing);
  if(length(tz) < Eps)
    return;

  std::array<bool, 2> pullArm = {false, false};
  if(combatStance == CombatStance::W1H)
    pullArm = {false, true};
  else if(combatStance == CombatStance::W2H || combatStance == CombatStance::Bow || combatStance == CombatStance::CBow)
    pullArm = {true, true};

  for(size_t i = 0; i < 2; ++i) {
    if(!pullArm[i])
      continue;
    auto& a = arms[i];
    if((a.w > 0.f && a.has) || a.upper >= numBones || a.fore >= numBones || a.hand >= numBones)
      continue;

    const Vec3 shPos  = position(tr[a.upper]);
    const Vec3 elbPos = position(tr[a.fore]);
    const Vec3 uDir   = normalize(elbPos - shPos);
    const Vec3 uWant  = normalize(uDir - tz * 0.65f);
    const Vec3 uAxis  = cross(uDir, uWant);
    const float uLen  = length(uAxis);
    float appliedDeg  = 0.f;
    if(length(uDir) > Eps && uLen > Eps) {
      const float deg = std::min(angleDeg(uDir, uWant), V2CombatPullDeg) * k;
      if(deg > 0.05f) {
        rotateAbout(tr, a.upperTree, axisAngle(uAxis * (1.f / uLen), deg * Deg), shPos);
        appliedDeg = deg;
        }
      }

    // Fold forearm up & inward toward chest so blades/bows stay behind the wall plane.
    const Vec3 elbNow  = position(tr[a.fore]);
    const Vec3 handNow = position(tr[a.hand]);
    const Vec3 fDir    = normalize(handNow - elbNow);
    Vec3 inward;
    if(chest < numBones)
      inward = flat(position(tr[chest]) - elbNow);
    const Vec3 fWant = normalize(fDir - tz * 0.55f + Up * 0.45f + inward * 0.35f);
    const Vec3 fAxis = cross(fDir, fWant);
    const float fLen = length(fAxis);
    if(length(fDir) > Eps && fLen > Eps) {
      const float fDeg = std::min(angleDeg(fDir, fWant), V2CombatFoldDeg) * k;
      if(fDeg > 0.05f)
        rotateAbout(tr, a.foreTree, axisAngle(fAxis * (1.f / fLen), fDeg * Deg), elbNow);
      }
    a.combatPullDeg = appliedDeg;
    }
  }

void Reach::apply(Matrix4x4* tr, size_t numBones) {
  if(!valid)
    return;
  if(v2Mode) {
    applyPelvisBrakeV2(tr, numBones);
    applyTorsoV2(tr, numBones);
    applyCombatPullbackV2(tr, numBones);
    }
  for(size_t i = 0; i < 2; ++i)
    if(arms[i].w > 0.f && arms[i].has)
      applyArm(i, arms[i], arms[1 - i], tr, numBones);
  }

void Reach::applyArm(size_t idx, Arm& a, const Arm& other, Matrix4x4* tr, size_t numBones) {
  (void)idx;
  if(a.upper >= numBones || a.fore >= numBones || a.hand >= numBones || other.upper >= numBones)
    return;
  const Form& f        = form();
  const float k        = smooth(a.w);
  const Vec3  n        = a.normal;
  const float guardLim = (v2Mode && (externalMode || (waistMode && n.y >= 0.7f))) ? V2WaistGuard : (v2Mode ? V2Guard : f.guard);
  const float wristLim = v2Mode ? V2WristMax : f.wrist;

  a.clavicleDeg     = 0.f;
  a.forearmTwistDeg = 0.f;

  // Clavicle coupling (v2): protract/elevate clavicle 25% toward the target (clamped to +-12 deg) before 2-bone IK.
  if(v2Mode && a.clavicle < numBones) {
    const Vec3 clavPos = position(tr[a.clavicle]);
    const Vec3 shPos   = position(tr[a.upper]);
    const Vec3 v0      = normalize(shPos - clavPos);
    const Vec3 aimPt   = a.point + n * PalmThick;
    const Vec3 v1      = normalize(aimPt - clavPos);
    const Vec3 axis    = cross(v0, v1);
    const float axLen  = length(axis);
    if(length(v0) > Eps && length(v1) > Eps && axLen > Eps) {
      const float fullDeg  = angleDeg(v0, v1);
      const float shareDeg = std::clamp(fullDeg * 0.25f, 0.f, 12.f) * k;
      if(shareDeg > 0.05f) {
        const Mat3 clavRot = axisAngle(axis * (1.f / axLen), shareDeg * Deg);
        rotateAbout(tr, a.clavicleTree, clavRot, clavPos);
        a.clavicleDeg = shareDeg;
        }
      }
    }

  const Vec3 s  = position(tr[a.upper]);
  const Vec3 h0 = position(tr[a.hand]);
  Vec3 outward = flat(s - position(tr[other.upper]));
  if(length(outward) < Eps)
    outward = Vec3(1, 0, 0);

  // the fingers on the surface: up a wall, leaning inwards; along the move on a top
  const float top    = std::clamp(n.y, 0.f, 1.f);
  const Vec3  prefer = Up * (1.f - top) + toward * top - outward * std::tan(f.lean * Deg) * (1.f - top);
  Vec3        fingers = normalize(prefer - n * dot(prefer, n));
  if(length(fingers) < Eps)
    fingers = normalize(Up - n * dot(Up, n));

  // the wrist so that the palm's middle is on the point; solved twice: a hand that cannot bend back as far as the
  // surface asks leans its fingers off it, and the wrist moves so that the palm still is where the point is
  Vec3 fw = fingers, pw = n * -1.f, at, forearm;
  const Vec3 pole = normalize(Vec3(0, -1, 0) + outward * f.elbow);
  const std::vector<Matrix4x4> before(tr, tr + numBones);
  for(int pass = 0; pass < 2; ++pass) {
    if(pass > 0)
      for(auto i : a.upperTree)
        tr[i] = before[i];
    Vec3        wrist = a.point + n * PalmThick - fw * Palm;
    const Vec3  d     = wrist - s;
    const float dist  = length(d);
    if(pass == 0) {
      if(!a.planted && a.fixed && dist <= guardLim * a.length) {
        a.planted   = true;
        a.plantedAt = a.point;
        }
      if(a.planted && dist > MaxReach * a.length * 1.05f)
        a.planted = false; // the body went away from it: the point follows the rays again
      }
    if(!a.planted && dist > guardLim * a.length && dist > Eps)
      wrist = s + d * (guardLim * a.length / dist); // on its way: out, the elbow kept bent

    const Vec3 to = h0 + (wrist - h0) * k;
    // the arm laid along the way to the wrist first: the solver bends it in the plane of its own line and the
    // elbow's way, and an arm that hangs has its line where the elbow should go
    const Vec3 line = normalize(to - s);
    const Vec3 own0 = normalize(position(tr[a.fore]) - (s + h0) * 0.5f);
    const Mat3 lay  = rotationBetween(normalize(h0 - s), line);
    rotateAbout(tr, a.upperTree, lay, s);
    // the elbow: as the animation has it, then down and out
    const Vec3 bend = normalize(mul(lay, own0) * (1.f - k) + pole * k);
    TwoBone tb;
    if(!twoBone(tr, a.upper, a.fore, a.hand, a.upperTree, a.foreTree, to, bend, MaxReach, 0.f, tb)) {
      for(auto i : a.upperTree)
        tr[i] = before[i];
      return;
      }
    at      = position(tr[a.hand]);
    forearm = normalize(at - position(tr[a.fore]));
    fw      = fingers;
    pw      = n * -1.f;
    const float off = angleDeg(forearm, fw);
    if(off > wristLim) {
      const Mat3 back = axisAngle(normalize(cross(fw, forearm)), (off - wristLim) * Deg);
      fw = mul(back, fw);
      pw = mul(back, pw);
      } else
      break;
    }

  const Vec3 pl   = f.palmFlip > 0.5f ? a.palmLocal * -1.f : a.palmLocal;
  const Mat3 want = mul(fromColumns(fw, pw, cross(fw, pw)),
                        transpose(fromColumns(a.fingersLocal, pl, cross(a.fingersLocal, pl))));

  // Forearm axial twist distribution (v2): share 50% of pronation/supination onto forearm (or native twist bone)
  // so the wrist never develops a candy-wrapper pinch. Rotating about the forearm axis leaves wrist position exact.
  if(v2Mode && length(forearm) > Eps) {
    const Mat3 curBeforeTwist = rotationOf(tr[a.hand]);
    const Mat3 delta          = mul(want, transpose(curBeforeTwist));
    const float twistRad      = twistAngleAboutAxis(delta, forearm);
    const float shareRad      = 0.5f * twistRad * k;
    if(std::abs(shareRad) > 1.e-4f) {
      const Mat3 halfTwist = axisAngle(forearm, shareRad);
      if(a.foreTwist < numBones)
        rotateAbout(tr, a.foreTwistTree, halfTwist, position(tr[a.foreTwist]));
      else
        rotateAbout(tr, a.foreTree, halfTwist, position(tr[a.fore]));
      a.forearmTwistDeg = std::abs(shareRad) / Deg;
      }
    }

  const Mat3 cur = rotationOf(tr[a.hand]);
  const Mat3 now = toMat3(slerp(toQuat(cur), toQuat(want), k));
  rotateAbout(tr, a.handTree, mul(now, transpose(cur)), at);

  // the fingers open (in v2 keep a natural 18 deg palmward bend instead of flattening into a stiff shovel)
  if(a.finger < numBones) {
    auto curl = [&]() {
      const Mat3 bend = mul(mul(transpose(rotationOf(tr[a.hand])), rotationOf(tr[a.finger])), transpose(a.fingerBind));
      return std::acos(std::clamp((bend.m[0][0] + bend.m[1][1] + bend.m[2][2] - 1.f) * 0.5f, -1.f, 1.f)) / Deg;
      };
    a.curlWas = curl();
    const Mat3 fc = rotationOf(tr[a.finger]);
    Mat3 targetBind = a.fingerBind;
    if(v2Mode) {
      const Vec3 curlAxis = normalize(cross(a.fingersLocal, pl));
      if(length(curlAxis) > Eps)
        targetBind = mul(axisAngle(curlAxis, V2FingerCurl * Deg), a.fingerBind);
      }
    const Mat3 ft = mul(rotationOf(tr[a.hand]), targetBind);
    const Mat3 fn = toMat3(slerp(toQuat(fc), toQuat(ft), k));
    rotateAbout(tr, a.fingerTree, mul(fn, transpose(fc)), position(tr[a.finger]));
    a.curlNow = curl();
    }

  // the bench
  const Vec3 fingersNow = mul(rotationOf(tr[a.hand]), a.fingersLocal);
  const Vec3 palm       = at + fingersNow * Palm;
  a.gap   = dot(palm - a.point, n) - PalmThick;
  a.slip  = a.planted ? length(palm - n * dot(palm - a.plantedAt, n) - a.plantedAt) : 0.f;
  a.elbow = angleDeg(position(tr[a.upper]) - position(tr[a.fore]), at - position(tr[a.fore]));
  a.wrist = angleDeg(forearm, fingersNow);
  }

float Reach::weight() const {
  return valid ? smooth(std::max(arms[0].w, arms[1].w)) : 0.f;
  }

float Reach::weight(size_t arm) const {
  return valid && arms[arm].has ? smooth(arms[arm].w) : 0.f;
  }

float Reach::openHandWeight(size_t arm) const {
  const float w = weight(arm);
  return v2Mode ? 0.65f * w : w;
  }

void Reach::probe(Probe& p) const {
  p = Probe();
  p.valid         = valid;
  p.armLength     = armLength();
  p.curl          = {arms[0].curlWas, arms[0].curlNow};
  p.torsoYawDeg   = torsoYawDeg;
  p.torsoPitchDeg = torsoPitchDeg;
  p.pelvisDropCm  = pelvisDropCm;
  p.pelvisBackCm  = pelvisBackCm;
  p.leadArm       = leadArm;
  p.waistActive   = waistMode && (arms[0].w > 0.f || arms[1].w > 0.f);
  p.combatPullW   = combatPullW;
  for(size_t i = 0; i < 2; ++i) {
    const auto& a = arms[i];
    p.weight[i]          = a.w;
    p.planted[i]         = a.planted;
    p.gap[i]             = a.w > 0.f ? a.gap : 0.f;
    p.slip[i]            = a.slip;
    p.elbow[i]           = a.w > 0.f ? a.elbow : 0.f;
    p.wrist[i]           = a.w > 0.f ? a.wrist : 0.f;
    p.forearmTwistDeg[i] = a.w > 0.f ? a.forearmTwistDeg : 0.f;
    p.clavicleDeg[i]     = a.w > 0.f ? a.clavicleDeg : 0.f;
    p.combatPullDeg[i]   = combatPullW > 0.f ? a.combatPullDeg : 0.f;
    }
  }
