#pragma once

#include <Tempest/Vec>

#include <array>
#include <cstdint>

// Pure parkour/traversal decision, jump buffer, Motion Warping trajectory, and Reach v2 hand
// target math (platform layer: zero game-object or script dependencies).
// Spec: reports/physics/2026-12-02-traversal-and-falls/README.md (Stage 3).
class TraversalSignal final {
  public:
    static constexpr uint64_t JumpBufferMs      = 150;   // jump input buffer window (ms)
    static constexpr float    VaultMinHeightCm  = 60.f;  // minimum obstacle height for vault
    static constexpr float    VaultMaxHeightCm  = 120.f; // maximum obstacle height for vault
    static constexpr float    VaultMaxDepthCm   = 65.f;  // maximum obstacle thickness for vault
    static constexpr float    VaultMinSpeedCmS  = 170.f; // minimum running speed for speed vault
    static constexpr float    VaultClearanceCm  = 14.f;  // hip clearance above top rail during vault
    static constexpr float    StandOffsetCm     = 55.f;  // landing offset onto ledge (matches MoveAlgo::climbMove)
    static constexpr float    BackFloorOffsetCm = 45.f;  // landing clearance past BackLedge for vault
    static constexpr float    CapsuleHeightCm   = 125.2f;// human capsule height for clearance checks
    static constexpr float    RollDistanceCm    = 210.f; // target forward travel for out-of-combat T_ROLL_FORWARD
    static constexpr float    RollDurationSec   = 0.62f; // nominal duration for T_ROLL_FORWARD

    enum class Kind : uint8_t {
      None = 0,
      Vault,
      MantleLow,
      MantleMid,
      ClimbHigh,
      RollForward
      };

    struct GuildLimits final {
      float stepHeight      = 60.f;
      float jumpLow         = 105.f;
      float jumpMid         = 205.f;
      float jumpUp          = 200.f;
      float falldownHeight  = 500.f;
      float slideAngleDeg   = 50.f;
      float climbHeadingDeg = 50.f;
      };

    // 3-point geometric probe results gathered from collision rays.
    struct Probe final {
      bool          hasFrontWall     = false;
      Tempest::Vec3 frontHit;
      Tempest::Vec3 frontNormal;
      bool          hasFrontLedge    = false;
      Tempest::Vec3 frontLedge;
      Tempest::Vec3 frontLedgeNormal = {0.f, 1.f, 0.f};
      bool          frontLedgeClear  = false;
      bool          hasBackLedge     = false;
      float         obstacleDepthCm  = 0.f;
      bool          hasBackFloor     = false;
      Tempest::Vec3 backFloor;
      Tempest::Vec3 backFloorNormal  = {0.f, 1.f, 0.f};
      bool          backFloorClear   = false;
      bool          pathClear        = false;
      };

    struct Input final {
      Tempest::Vec3 origin;
      Tempest::Vec3 facing           = {0.f, 0.f, 1.f};
      float         avgSpeedCmS      = 0.f;
      bool          running          = false;
      bool          jumpBuffered     = false;
      bool          inWater          = false;
      bool          inAir            = false;
      bool          sliding          = false;
      int           preferredHand    = -1; // 0 left, 1 right, -1 auto
      GuildLimits   guild;
      Probe         probe;
      };

    struct Plan final {
      Kind          kind             = Kind::None;
      Tempest::Vec3 startPos;
      Tempest::Vec3 frontLedge;
      Tempest::Vec3 frontLedgeNormal = {0.f, 1.f, 0.f};
      Tempest::Vec3 approachDir      = {0.f, 0.f, 1.f};
      Tempest::Vec3 endPos;
      float         obstacleHeightCm = 0.f;
      float         obstacleDepthCm  = 0.f;
      float         durationSec      = 0.f;
      float         handIn           = 0.f; // normalized phase [0..1] when hand contact begins
      float         handOut          = 0.f; // normalized phase [0..1] when hand contact ends
      uint8_t       handMask         = 0;   // bit 0 = left hand, bit 1 = right hand
      bool          exitRunning      = false;
      bool          needsJumpUp      = false;

      bool active() const { return kind != Kind::None; }
      };

    struct HandTargets final {
      bool                         active = false;
      Tempest::Vec3                toward;
      std::array<bool, 2>          has    = {};
      std::array<Tempest::Vec3, 2> point  = {};
      std::array<Tempest::Vec3, 2> normal = {};
      };

    class JumpBuffer final {
      public:
        void press(uint64_t nowMs) {
          pressed   = true;
          pressedMs = nowMs;
          }
        void consume() {
          pressed = false;
          }
        bool active(uint64_t nowMs, uint64_t windowMs = JumpBufferMs) const {
          return pressed && nowMs >= pressedMs && (nowMs - pressedMs) <= windowMs;
          }
        uint64_t ageMs(uint64_t nowMs) const {
          return (pressed && nowMs >= pressedMs) ? (nowMs - pressedMs) : 0;
          }
      private:
        bool     pressed   = false;
        uint64_t pressedMs = 0;
      };

    static const char* kindName(Kind k);
    static const char* clipName(const Plan& plan);

    // Hard reachability cap: identical to vanilla GuildLimits (jumpUp + jumpLow).
    static float maxReachableHeight(const GuildLimits& g);

    // Pure classification from 3-point probe + guild thresholds + approach state.
    static Plan select(const Input& in);

    // Pure plan for out-of-combat Action::Dodge forward roll (T_ROLL_FORWARD, stepped via swept collision).
    static Plan makeRollForward(const Tempest::Vec3& origin, const Tempest::Vec3& facing, bool running);

    // C1-smooth Motion Warping root position at normalized phase u in [0, 1].
    // Guarantees warpPosition(plan, 0) == plan.startPos and warpPosition(plan, 1) == plan.endPos.
    static Tempest::Vec3 warpPosition(const Plan& plan, float u);

    // External Reach v2 hand support points on FrontLedge during [handIn, handOut].
    static HandTargets handTargets(const Plan& plan, float u, const Tempest::Vec3& rightDir,
                                   float shoulderHalfWidthCm = 17.f);
  };
