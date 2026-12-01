#pragma once

#include "hairformat.h"
#include "graphics/mesh/skeletonprofile.h"

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <cstdint>
#include <functional>

// Phase H2 GPU Physics for Guide Strands (XPBD/FTL in BoneRole::Head local space).
// Specification: reports/render-features/2026-12-01-hair-next-gen/README.md (section 4.4).

// Analytical collision capsule in BoneRole::Head local space (32 bytes, std430-aligned).
struct HairCapsuleGpu final {
  Tempest::Vec4 aRadius; // xyz = endpoint A (cm), w = radius (cm)
  Tempest::Vec4 bPad;    // xyz = endpoint B (cm), w = 0
  };
static_assert(sizeof(HairCapsuleGpu) == 32, "HairCapsuleGpu must be 32 bytes for SSBO layout");

// Per-instance simulation uniform/SSBO block passed to shader/hair/hair_sim.comp (288 bytes).
struct HairSimParamsGpu final {
  static constexpr uint32_t MaxCapsules = 6u;
  static constexpr uint32_t FlagReset   = 1u << 0u;

  Tempest::Vec4  gravityAndDt;   // xyz = gravityLocal (cm/s^2), w = subDt (s)
  Tempest::Vec4  windAndTime;    // xyz = windAccelLocal (cm/s^2), w = simTimeSec (s)
  Tempest::Vec4  inertiaAndWet;  // xyz = linearInertiaLocal (cm/s^2), w = wetness [0..1]
  Tempest::Vec4  angVelAndDamp;  // xyz = angVelLocal (rad/s), w = baseDamping [0..1]
  uint32_t       guideCount      = 0;
  uint32_t       totalGuidePts   = 0;
  uint32_t       substeps        = 4;
  uint32_t       flags           = 0;
  uint32_t       capsuleCount    = 0;
  uint32_t       pad0            = 0;
  uint32_t       pad1            = 0;
  uint32_t       pad2            = 0;
  HairCapsuleGpu capsules[MaxCapsules];
  };
static_assert(sizeof(HairSimParamsGpu) == 288, "HairSimParamsGpu must match HairSimParamsGpu in hair_sim.comp");

// Persistent CPU motion state per simulated hair instance (tracks velocity, teleport reset, and tier wake).
struct HairMotionState final {
  bool               initialized = false;
  uint32_t           lastTier    = 2u;
  Tempest::Matrix4x4 prevHeadMat = Tempest::Matrix4x4::mkIdentity();
  Tempest::Vec3      prevLinVel  = Tempest::Vec3(0.f);
  float              simTimeSec  = 0.f;
  };

class HairPhysics final {
  public:
    static constexpr uint32_t Tier0           = 0u; // < 6 m: 4 substeps
    static constexpr uint32_t Tier1           = 1u; // 6..15 m: 2 substeps
    static constexpr uint32_t Tier2           = 2u; // > 15 m: sleep (0 dispatches)
    static constexpr float    Tier0MaxDistM   = 6.0f;
    static constexpr float    Tier1MaxDistM   = 15.0f;
    static constexpr float    MaxFrameDtSec   = 1.f / 30.f;
    static constexpr float    TeleportDistCm  = 150.f;
    static constexpr float    TeleportAngleRd = 1.5707963f; // 90 deg
    static constexpr float    MaxAccelCmS2    = 1500.f;
    static constexpr float    MaxAngVelRadS   = 10.f;
    static constexpr float    InertiaLinear   = 0.55f;
    static constexpr float    InertiaAngular  = 0.45f;
    static constexpr float    GravityCmS2     = 981.f;
    static constexpr float    BaseDamping     = 0.08f;

    static uint32_t evaluateTier(float distM);
    static uint32_t substepsForTier(uint32_t tier);

    // Generates guide strands and per-strand (guide0, guide1, guideWeight, clumpRadius) weights for
    // HairDynamic groups (or groups already marked GuideSimulated without baked guides).
    // Returns total number of generated guide strands.
    static uint32_t generateGuides(HairAssetCpu& asset,
                                   uint32_t      maxGuidesPerGroup = 64u,
                                   float         tipStiffness      = 0.08f);

    // Builds up to 6 analytical capsules (Head, Neck, Chest, Left/Right Shoulder, Collar) in BoneRole::Head local space.
    static uint32_t buildCapsules(const SkeletonProfile&                                profile,
                                  const std::function<Tempest::Matrix4x4(size_t)>&      boneWorldMatrix,
                                  const Tempest::Matrix4x4&                             headWorldMat,
                                  const Tempest::Vec3&                                  headBboxCenter,
                                  float                                                 collarPadCm,
                                  float                                                 shoulderPadCm,
                                  HairCapsuleGpu                                        out[HairSimParamsGpu::MaxCapsules]);

    // Fallback head-only capsule when no skeleton is attached.
    static HairCapsuleGpu defaultHeadCapsule(const Tempest::Vec3& headBboxCenter);

    // Computes per-frame local-space gravity, wind drag, clamped linear/angular inertia, teleport/wake reset,
    // and fills HairSimParamsGpu. Returns true if a compute dispatch is required (Tier 0 or Tier 1).
    static bool buildFrameParams(HairMotionState&          state,
                                 const Tempest::Matrix4x4& currHeadMat,
                                 float                     frameDtSec,
                                 float                     distM,
                                 float                     wetness,
                                 const Tempest::Vec3&      worldWindMs,
                                 uint32_t                  guideCount,
                                 uint32_t                  totalGuidePts,
                                 const HairCapsuleGpu*     capsules,
                                 uint32_t                  capsuleCount,
                                 bool                      forceReset,
                                 HairSimParamsGpu&         outParams,
                                 uint32_t&                 outTier);
  };
