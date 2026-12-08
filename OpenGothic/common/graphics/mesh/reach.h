#pragma once

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "ikmath.h"

class Skeleton;

// The free hands to an obstacle (reports/physics/2026-11-15-reach-wall,
// Active Ragdoll v2 Stage 3: reports/physics/2026-12-02-active-ragdoll-v2):
// a body about to run into a wall puts them out, the palms come to stand on it,
// the elbows fold as the body arrives; pressed into it, the body stays propped on them.
// Over the animation, after every other pass: BoneRole-driven torso/clavicle coupling,
// two-bone arm IK, 50/50 forearm-wrist twist split (v2), physiological wrist limit and natural fingers.
class Reach final {
  public:
    static constexpr float Palm           = 8.f;   // cm from the wrist along the fingers to the palm's middle
    static constexpr float PalmThick      = 2.5f;  // cm from the surface to the wrist's bone
    static constexpr float MaxReach       = 0.98f; // of the arm's length at most
    static constexpr float V2Guard        = 0.78f; // ~102 deg pre-contact elbow bend (spec 95-120 deg)
    static constexpr float V2WristMax     = 55.f;  // degrees max wrist extension in v2
    static constexpr float V2Rise         = -14.f; // cm below shoulder (chest level)
    static constexpr float V2Side         = 4.f;   // cm outward from shoulder
    static constexpr float V2LeadDelay    = 70.f;  // ms trailing hand delay on head-on sprint
    static constexpr float V2FingerCurl   = 18.f;  // degrees natural finger bend (not a flat shovel)
    static constexpr float V2RunMinSpeed  = 170.f; // cm/s: slower walk stops cleanly in Idle without raising hands
    static constexpr float V2TwoHandSpeed = 240.f; // cm/s: two-hand absorb only on full head-on sprint
    static constexpr float V2ReleaseMs    = 200.f; // ms after wall-stop impact when hands release back to Idle
    static constexpr float V2BrakeTotalMs = 460.f; // ms full pelvis/torso absorb + rebound cycle
    static constexpr float V2BrushMaxMs   = 420.f; // ms max duration of an angled sliding brush touch
    static constexpr float V2WaistPitchDeg   = 14.f;  // degrees forward torso lean on waist obstacles (spec 12-16 deg)
    static constexpr float V2WaistPitchMax   = 16.f;  // degrees upper bound for waist lean
    static constexpr float V2WaistGuard      = MaxReach; // allow full downward reach onto 75-85 cm tabletops
    static constexpr float V2WaistDropMaxCm  = 14.f;  // cm max knee-flex pelvis drop so palms reach 75-85 cm tables
    static constexpr float V2CombatPullInMs  = 140.f; // ms smooth pull-back when approaching wall in combat stance
    static constexpr float V2CombatPullOutMs = 180.f; // ms smooth release when leaving wall
    static constexpr float V2CombatPullDeg   = 20.f;  // degrees upper-arm pull-back toward chest (spec 15-25 deg)
    static constexpr float V2CombatFoldDeg   = 22.f;  // degrees forearm fold toward chest
    static constexpr float V2Combat1HUpright = -9.f;  // degrees upright torso correction in 1H near wall
    static constexpr float V2ExternalInMs    = 70.f;  // ms fast hand contact ramp for traversal ledge support
    static constexpr float V2ExternalOutMs   = 100.f; // ms fast release ramp after traversal hand push-off

    enum class CombatStance : uint8_t { None = 0, W1H, W2H, Bow, CBow };

    // What the look is tuned by (the bench's reach-form)
    struct Form final {
      float guard    = 0.90f; // of the arm's length: how far the hand goes out before the palm is on the surface
      float in       = 180.f; // ms the hands come in
      float out      = 220.f; // ms they go back to the animation
      float follow   = 60.f;  // ms: a surface that moves is followed this softly
      float wrist    = 75.f;  // degrees the hand bends back against the forearm at most
      float lean     = 20.f;  // degrees the fingers lean inwards off straight up
      float elbow    = 0.6f;  // how far the elbow goes out beside down (0: straight down)
      float side     = 12.f;  // cm the palm's point is out of the shoulder, sideways
      float rise     = 4.f;   // cm it is above the shoulder
      float palmFlip = 0.f;   // 1: the palm is the other side of the hand (the bone's frame is not what the bind says)
      };
    static Form& form();

    // Warning ray length from shoulder to obstacle: bounded in v2 (~60-95 cm) vs 260 cm in v1.
    static float warnRayLength(float avgSpeed, float radius, float armLength, bool v2);

    struct Target final {
      bool          found = false;
      bool          fixed = true;   // a surface that stands: the point is kept in the world
      Tempest::Vec3 point, normal;
      };

    struct Input final {
      uint64_t              dt            = 0;
      bool                  active        = false; // the hands are wanted
      bool                  v2            = false; // Active Ragdoll v2 Stage 3 (asymmetry, clavicle/chest, 50/50 twist, brake)
      Tempest::Vec3         toward;                // along the ground, into the obstacle
      Tempest::Vec3         facing;                // horizontal unit character facing (v2 approach-angle asymmetry)
      float                 approachSpeed = 0.f;   // cm/s forward speed (v2 slow-walk 1-hand vs run momentum brake)
      bool                  stopping      = false; // wall_stop / press engaged (v2 phased torso momentum brake)
      bool                  waist         = false; // waist-high obstacle (60..105 cm table/rail)
      float                 waistHeight   = 0.f;   // cm tabletop height above feet
      bool                  external      = false; // caller-driven world hand targets (traversal FrontLedge)
      CombatStance          combatStance  = CombatStance::None;
      bool                  combatBusy    = false; // attack/parade/dodge active: 0 ms instant release
      float                 combatWall    = 0.f;   // 0..1 wall proximity/press weight for combat pull-back
      int                   nearArm       = -1;    // 0 left, 1 right closer to wall (-1 auto)
      int                   leadArmHint   = -1;    // 0 left, 1 right leading hand (-1 auto)
      std::array<bool,2>    free          = {};    // left, right
      std::array<Target,2>  target        = {};
      };

    // State for the test bench and contracts
    struct Probe final {
      bool                 valid           = false;
      std::array<float,2>  weight          = {};    // 0..1
      std::array<bool,2>   planted         = {};    // the palm stands on its point
      std::array<float,2>  gap             = {};    // cm from the surface to the palm's skin: 0 on it, < 0 in it
      std::array<float,2>  slip            = {};    // cm the palm's middle is off the point it was planted on
      std::array<float,2>  elbow           = {};    // degrees between the upper arm and the forearm (180: straight)
      std::array<float,2>  wrist           = {};    // degrees the fingers are off the forearm's line
      float                armLength       = 0;     // cm, shoulder to the palm's middle
      std::array<float,2>  curl            = {};    // degrees the finger bone is bent off the bind pose: before, after (left)
      std::array<float,2>  forearmTwistDeg = {};    // degrees of axial pronation/supination distributed to forearm (v2)
      std::array<float,2>  clavicleDeg     = {};    // degrees clavicle protracted/elevated (v2)
      float                torsoYawDeg     = 0.f;   // degrees upper torso turned toward wall (v2)
      float                torsoPitchDeg   = 0.f;   // degrees upper torso pitched by weight/momentum brake (v2)
      float                pelvisDropCm    = 0.f;   // cm center-of-mass drop during wall-stop absorb (v2)
      float                pelvisBackCm    = 0.f;   // cm pelvis cushion shift away from wall (v2)
      int                  leadArm         = -1;    // active leading arm in v2 (0 left, 1 right)
      bool                 waistActive     = false; // waist/tabletop reach mode active
      float                combatPullW     = 0.f;   // 0..1 active combat weapon pull-back weight
      std::array<float,2>  combatPullDeg   = {};    // degrees applied to weapon-holding arm(s)
      };
    static Probe        playerProbe;
    static const void*  probeNpc;
    static Probe        subjectProbe;

    void   setSkeleton(const Skeleton* sk);
    bool   isValid() const { return valid; }
    bool   isActive() const {
      return arms[0].w>0.f || arms[1].w>0.f || arms[0].has || arms[1].has ||
             combatPullW>0.f || (v2Mode && brakeMs>=0.f && brakeMs<=V2BrakeTotalMs);
      }
    bool   needsApply() const {
      return valid && (isActive() || pelvisDropCm!=0.f || pelvisBackCm!=0.f ||
                       torsoYawDeg!=0.f || torsoPitchDeg!=0.f ||
                       arms[0].combatPullDeg!=0.f || arms[1].combatPullDeg!=0.f);
      }
    // the shoulder joint of an arm (0 left, 1 right) in a pose
    size_t upperBone(size_t arm) const { return arms[arm].upper; }
    size_t clavicleBone(size_t arm) const { return arms[arm].clavicle; }
    size_t foreTwistBone(size_t arm) const { return arms[arm].foreTwist; }
    size_t chestBone() const { return chest; }
    size_t footBone(size_t side) const { return feet[side]; }
    int    activeLeadArm() const { return leadArm; }
    // the arm is on its way to a surface or on it
    bool   isOut(size_t arm) const { return arms[arm].has; }
    // cm, shoulder to the palm's middle (the bind pose)
    float  armLength() const;

    // false: nothing changed (no new skeleton needed)
    bool   update(const Input& in);
    void   apply(Tempest::Matrix4x4* tr, size_t numBones);

    // the stronger arm's, eased: the render rig's wrists go onto Gothic's by it
    float  weight() const;
    // one arm's (0 left, 1 right): the render rig opens that hand by it
    float  weight(size_t arm) const;
    // RenderRig hand-opening weight: in v2 leaves slight natural finger curl instead of a stiff flat shovel.
    float  openHandWeight(size_t arm) const;
    void   probe(Probe& p) const;

  private:
    struct Arm final {
      size_t              clavicle = size_t(-1), upper = size_t(-1), fore = size_t(-1),
                          foreTwist = size_t(-1), hand = size_t(-1), finger = size_t(-1);
      std::vector<size_t> clavicleTree, upperTree, foreTree, foreTwistTree, handTree, fingerTree;
      Tempest::Vec3       fingersLocal, palmLocal;   // in the hand bone's frame
      IkMath::Mat3        fingerBind = {};           // R_hand_bind^T * R_finger_bind
      float               length = 0;                // shoulder to wrist, the bind pose

      float               w       = 0;
      bool                has     = false;
      bool                fixed   = true;
      bool                planted = false;
      Tempest::Vec3       point, normal, plantedAt;

      float               gap = 0, slip = 0, elbow = 0, wrist = 0, curlWas = 0, curlNow = 0;
      float               forearmTwistDeg = 0, clavicleDeg = 0, combatPullDeg = 0;
      };

    struct Leg final {
      size_t              thigh = size_t(-1), calf = size_t(-1), foot = size_t(-1);
      std::vector<size_t> thighTree, calfTree, footTree;
      float               length = 0.f;
      bool                valid  = false;
      };

    void  applyPelvisBrakeV2(Tempest::Matrix4x4* tr, size_t numBones);
    void  applyTorsoV2(Tempest::Matrix4x4* tr, size_t numBones);
    void  applyCombatPullbackV2(Tempest::Matrix4x4* tr, size_t numBones);
    void  applyArm(size_t idx, Arm& a, const Arm& other, Tempest::Matrix4x4* tr, size_t numBones);
    float brakePitchDeg() const;
    float brakeAbsorbFactor() const;

    bool                 valid = false;
    bool                 v2Mode = false;
    bool                 waistMode = false;
    bool                 externalMode = false;
    size_t               pelvis = size_t(-1);
    std::vector<size_t>  pelvisTree;
    std::array<Leg,2>    legs;
    size_t               spine = size_t(-1);
    std::vector<size_t>  spineTree;
    size_t               chest = size_t(-1);
    std::vector<size_t>  chestTree;
    std::array<size_t,2> feet = {size_t(-1), size_t(-1)};
    std::array<Arm,2>    arms;
    Tempest::Vec3        toward;
    Tempest::Vec3        facing;
    int                  leadArm       = -1;
    float                leadElapsedMs = 0.f;
    float                entrySpeed    = 0.f;
    bool                 wasStopping   = false;
    bool                 brakeReleased = false;
    float                brakeMs       = -1.f;
    float                brakeStrength = 0.f;
    float                pelvisDropCm  = 0.f;
    float                pelvisBackCm  = 0.f;
    float                torsoYawDeg   = 0.f;
    float                torsoPitchDeg = 0.f;
    CombatStance         combatStance  = CombatStance::None;
    float                combatPullW   = 0.f;
  };
