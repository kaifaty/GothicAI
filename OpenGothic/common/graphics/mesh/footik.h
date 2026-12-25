#pragma once

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

class Skeleton;
class DynamicWorld;

// Foot IK: keeps the feet of humanoids and four-legged creatures on uneven ground.
// Runs as a post-pass over the world-space bone matrices that Pose builds from animation:
// the body drops to the lower planted foot, each leg is bent by a two-bone solver and the
// planted feet are tilted to the ground normal. Four-legged creatures (front paws near the
// ground in the bind pose) also pitch the body to the height of the front paws; they are not
// tilted to the ground normal as a whole (surface_align) while IK is on.
class FootIk final {
  public:
    FootIk();
    ~FootIk();
    FootIk(const FootIk&);
    FootIk& operator=(const FootIk&);
    FootIk(FootIk&&) noexcept;
    FootIk& operator=(FootIk&&) noexcept;

    // legs: hind (or the only) pair first, then the front pair; left before right
    enum Leg : uint8_t {
      Left       = 0,
      Right      = 1,
      FrontLeft  = 2,
      FrontRight = 3,
      MaxLegs    = 4,
      };

    struct Ground final {
      bool          hasCol = false;
      float         y      = 0;
      Tempest::Vec3 n      = {0,1,0};
      bool          toeCol = false; // ground under the toes: a swinging foot clears a step edge early
      float         toeY   = 0;
      float         contactHint = -1.f; // optional <0..1> stance weight hint from MotionMatcher; <0 uses ankle height
      };

    struct Input final {
      bool     enable  = false;
      bool     hardOff = false; // jump, fall, swim: switch off at once instead of fading out
      float    floorY  = 0;     // height that the animation treats as ground (object origin)
      float    crouch  = 0;     // cm the body is lowered on purpose (crouched to aim a bow), the legs bend
      bool     hasStanceFloor = false;
      float    stanceFloor = 0; // retain the ordinary aim stance's body height while its feet settle
      Ground   ground[MaxLegs];
      uint64_t dt      = 0;
      };

    // State of the legs for the test bench: positions before and after IK, the ground, metrics
    struct Probe final {
      struct Leg final {
        Tempest::Vec3 anim [4] = {};  // thigh, calf, foot, toe from the animation
        Tempest::Vec3 final[4] = {};  // the same after IK
        bool          hasCol   = false;
        float         groundY  = 0;   // ground under the ankle (ray)
        Tempest::Vec3 n        = {0,1,0};
        bool          toeCol   = false;
        float         toeY     = 0;   // ground under the toes (ray)
        float         smoothY  = 0;   // smoothed ground height that IK aims at
        float         plant    = 0;
        float         slack    = 0;
        float         err      = 0;   // contact error, see debugLog
        float         kneeDev  = 0;
        float         tilt     = 0;
        float         roll     = 0;
        float         yaw      = 0;
        float         outward  = 0;
        };
      const Skeleton* skeleton = nullptr;
      uint8_t numLegs = 0;
      uint32_t badBones = 0; // bones with NaN or infinite numbers after IK
      bool  valid   = false;
      bool  enable  = false;
      bool  hardOff = false;
      float weight  = 0;
      float pelvis  = 0;
      float chest   = 0;   // four legs: how far the shoulders are lowered
      float target  = 0;   // where the pelvis goes
      float crouch  = 0;   // cm of it on purpose (crouched)
      float limit   = 0;   // how high it may be for the planted feet to reach the ground
      float floorY  = 0;
      Leg   leg[MaxLegs];
      };

    static bool    isEnabled();
    static void    setEnabled(bool e);
    static bool    setParam(std::string_view name, float value);
    // cm the body goes down crouched to aim (a human)
    static float   aimCrouchDepth();
    static auto    paramList() -> std::string;
    static void    setProbing(bool p);
    static bool    isProbing();
    static bool    isDebugLogging();
    static Probe   playerProbe; // filled every frame while probing

    static bool    isValidFor(const Skeleton* sk);
    static bool    isQuadrupedFor(const Skeleton* sk);
    static void    probeDefault(const Skeleton* sk, Probe& p, const Input& in);
    static void    applyBodyOffsetOnly(const Skeleton* sk, Tempest::Matrix4x4* tr, size_t numBones,
                                       float floorY, const Tempest::Vec3& bodyOffset, class AimWalk* walk);

    void           setSkeleton(const Skeleton* sk);
    bool           isValid() const { return rig != nullptr; }
    bool           isQuadruped() const;
    void           setCaptureAnkles(bool v) { captureAnkles = v; }
    // Bitmask of skeleton bone indices on the ancestor paths of the leg chains (empty if >64 bones or invalid)
    uint64_t                    legAncestorMask() const;
    std::array<uint64_t, 2>     legAncestorMask128() const;
    bool                        hasLegAncestor(size_t bone) const;

    float          legScale() const;
    auto           mkGroundInput(Input in, const DynamicWorld& physics, const Tempest::Matrix4x4& obj,
                                  bool alignedToGround, const class AimWalk* walk) const -> Input;
    // Moves the smoothed state toward the input; true if the pose has to be rebuilt
    bool           update(const Input& in);
    // Records the animated ankle/hip/toe positions and leg metrics from pre-IK world-space bone matrices
    void           capture(const Tempest::Matrix4x4* tr, size_t numBones);
    // Applies IK to world-space bone matrices and records the animated ankle positions
    void           apply(Tempest::Matrix4x4* tr, size_t numBones, float floorY,
                         const Tempest::Vec3& bodyOffset = {}, class AimWalk* walk = nullptr);

    void           debugLog(std::string_view name, const Input& in, bool verbose);
    void           probe(Probe& p, const Input& in) const;
    bool           hasDebugStateAllocated() const noexcept { return bool(debug); }

  private:
    friend struct FootIkRigContract;
    friend struct FootIkDebugLazyContract;
    struct Rig;
    static std::shared_ptr<const Rig> buildRig(const Skeleton* sk);
    static std::shared_ptr<const Rig> cachedRig(const Skeleton* sk);
    static int setLogLevelForContract(int level);

    struct LegState final {
      Tempest::Vec3       animAnkle  = {};
      Tempest::Vec3       animHip    = {};
      Tempest::Vec3       animToe    = {};
      Tempest::Vec3       finalAnkle = {};
      float               groundY    = 0;  // world height of the ground under the foot, smoothed
      float               plant      = 1;  // 1: the foot stands on the ground, 0: it swings
      float               slack      = 0;  // how much lower the animated leg could still reach
      float               behind     = 0;  // 0..1: how far the foot is behind the hip (toes stay on the ground)
      float               reach      = 0;  // four legs: extra height range of a paw far from the middle of the body
      Tempest::Vec3       normal     = {0,1,0};  // the foot is tilted to it, smoothed
      Tempest::Vec3       heading    = {1,0,0};  // horizontal direction of the toes in the animation
      Tempest::Vec3       outDir     = {0,0,0};  // horizontal direction away from the other leg
      float               outward    = 0;        // radians the leg turns outward on a slope, smoothed
      };

    struct DebugState;
    struct DebugPtr final {
      std::unique_ptr<DebugState> ptr;

      DebugPtr();
      ~DebugPtr();
      DebugPtr(const DebugPtr& other);
      DebugPtr& operator=(const DebugPtr& other);
      DebugPtr(DebugPtr&& other) noexcept;
      DebugPtr& operator=(DebugPtr&& other) noexcept;

      explicit operator bool() const noexcept { return ptr!=nullptr; }
      DebugState* get() const noexcept { return ptr.get(); }
      DebugState* operator->() const noexcept { return ptr.get(); }
      DebugState& operator*() const noexcept { return *ptr; }
      void reset() noexcept;
      DebugState& ensure();
      };

    float offset(const LegState& c, float floorY) const;
    float swingOffset(const LegState& c, float floorY, float lowAnkle, float body) const;
    void  solve(Tempest::Matrix4x4* tr, size_t legIdx, const Tempest::Vec3& target,
                const Tempest::Vec3& normal, float outward, float toeOff) const;
    void  applyImpl(Tempest::Matrix4x4* tr, size_t numBones, float floorY,
                    const Tempest::Vec3& bodyOffset, class AimWalk* walk, bool allowDebug);

    const Skeleton*            skeleton = nullptr;
    std::shared_ptr<const Rig> rig;
    LegState                   legs[MaxLegs];
    Tempest::Vec3              forward = {};  // four legs: horizontal direction from the hips to the shoulders
    float                      pelvis     = 0;  // how far the body is lowered, relative to the floor, smoothed
    float                      crouch     = 0;  // cm of the target on purpose (crouched to aim)
    float                      chest      = 0;  // four legs: how far the shoulders are lowered
    float                      roll       = 0;  // four legs: radians the body leans to its left side (+) across a slope, smoothed
    float                      pairWidth[2] = {}; // four legs: distance between the hips and between the shoulders
    float                      lastFloor  = 0;
    float                      lastDFloor = 0;  // how much the floor moved in the last frame
    float                      weight     = 0;
    bool                       captureAnkles = true;
    DebugPtr                   debug;
  };
