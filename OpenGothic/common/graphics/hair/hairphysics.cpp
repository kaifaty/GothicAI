#include "hairphysics.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace {

Tempest::Vec3 matCol(const Tempest::Matrix4x4& m, int col) {
  return Tempest::Vec3(m.at(col, 0), m.at(col, 1), m.at(col, 2));
  }

float dot3(const Tempest::Vec3& a, const Tempest::Vec3& b) {
  return Tempest::Vec3::dotProduct(a, b);
  }

struct HeadFrame {
  Tempest::Vec3 origin;
  Tempest::Vec3 u0, u1, u2; // orthonormal basis columns of headWorldMat
  float         invScale = 1.f;

  static HeadFrame fromMatrix(const Tempest::Matrix4x4& m) {
    HeadFrame f;
    f.origin = matCol(m, 3);
    Tempest::Vec3 c0 = matCol(m, 0);
    Tempest::Vec3 c1 = matCol(m, 1);
    Tempest::Vec3 c2 = matCol(m, 2);
    const float   l0 = std::max(c0.length(), 1e-5f);
    const float   l1 = std::max(c1.length(), 1e-5f);
    const float   l2 = std::max(c2.length(), 1e-5f);
    f.u0       = c0 / l0;
    f.u1       = c1 / l1;
    f.u2       = c2 / l2;
    f.invScale = 1.f / l0;
    return f;
    }

  Tempest::Vec3 worldToLocalPoint(const Tempest::Vec3& p) const {
    const Tempest::Vec3 d = p - origin;
    return Tempest::Vec3(dot3(d, u0) * invScale,
                         dot3(d, u1) * invScale,
                         dot3(d, u2) * invScale);
    }

  Tempest::Vec3 worldToLocalDir(const Tempest::Vec3& v) const {
    return Tempest::Vec3(dot3(v, u0), dot3(v, u1), dot3(v, u2));
    }
  };

Tempest::Vec3 clampLength(const Tempest::Vec3& v, float maxLen) {
  const float len2 = v.quadLength();
  if(len2 <= maxLen * maxLen || len2 <= 1e-12f)
    return v;
  return v * (maxLen / std::sqrt(len2));
  }

Tempest::Vec3 unpackPointLocal(const HairAssetCpu& asset, size_t idx) {
  const auto&         pt = asset.points[idx];
  const Tempest::Vec2 xy = HairAssetCpu::unpackHalf2x16(pt.posXY);
  const Tempest::Vec2 zw = HairAssetCpu::unpackHalf2x16(pt.posZW);
  return asset.bboxCenter + Tempest::Vec3(xy.x, xy.y, zw.x);
  }

} // namespace

uint32_t HairPhysics::evaluateTier(float distM) {
  if(distM < Tier0MaxDistM)
    return Tier0;
  if(distM < Tier1MaxDistM)
    return Tier1;
  return Tier2;
  }

uint32_t HairPhysics::substepsForTier(uint32_t tier) {
  if(tier == Tier0)
    return 4u;
  if(tier == Tier1)
    return 2u;
  return 0u;
  }

uint32_t HairPhysics::generateGuides(HairAssetCpu& asset, uint32_t maxGuidesPerGroup, float tipStiffness) {
  if(asset.groups.empty() || maxGuidesPerGroup == 0)
    return 0;

  asset.guides.clear();
  asset.guidePoints.clear();
  tipStiffness = std::clamp(tipStiffness, 0.01f, 0.95f);

  for(uint32_t gi = 0; gi < uint32_t(asset.groups.size()); ++gi) {
    auto& grp = asset.groups[gi];
    const bool eligible = (grp.attach == HairAttachMode::GuideSimulated) ||
                          (grp.attach == HairAttachMode::Rigid && grp.kind == HairGroupKind::HairDynamic);
    if(!eligible || grp.strandCount == 0 || grp.pointsPerStrand < 2)
      continue;

    const uint32_t kGuide    = std::min(grp.pointsPerStrand, HairAssetCpu::MaxGuidePoints);
    const uint32_t remaining = asset.guides.size() < HairAssetCpu::MaxGuides
                                   ? uint32_t(HairAssetCpu::MaxGuides - asset.guides.size())
                                   : 0u;
    const uint32_t numGuides = std::min({grp.strandCount, maxGuidesPerGroup, remaining});
    if(numGuides == 0)
      continue;

    // Collect strand roots for farthest-point sampling.
    std::vector<Tempest::Vec3> roots(grp.strandCount);
    for(uint32_t s = 0; s < grp.strandCount; ++s)
      roots[s] = unpackPointLocal(asset, size_t(grp.firstPoint) + size_t(s) * grp.pointsPerStrand);

    std::vector<uint32_t> picked;
    picked.reserve(numGuides);
    std::vector<float> minDist2(grp.strandCount, std::numeric_limits<float>::max());
    uint32_t nextPick = 0;
    for(uint32_t g = 0; g < numGuides; ++g) {
      picked.push_back(nextPick);
      const Tempest::Vec3 ref     = roots[nextPick];
      float               bestD2  = -1.f;
      uint32_t            bestIdx = 0;
      for(uint32_t s = 0; s < grp.strandCount; ++s) {
        const float d2 = (roots[s] - ref).quadLength();
        if(d2 < minDist2[s])
          minDist2[s] = d2;
        if(minDist2[s] > bestD2) {
          bestD2  = minDist2[s];
          bestIdx = s;
          }
        }
      nextPick = bestIdx;
      }

    const uint32_t baseGuideIdx = uint32_t(asset.guides.size());
    std::vector<Tempest::Vec3> guideRoots(numGuides);
    for(uint32_t g = 0; g < numGuides; ++g) {
      const uint32_t srcStrand = picked[g];
      guideRoots[g]            = roots[srcStrand];

      HairGuideDesc gd;
      gd.firstPoint     = uint32_t(asset.guidePoints.size());
      gd.pointCount     = uint16_t(kGuide);
      gd.groupIndex     = uint16_t(gi);
      gd.stiffnessScale = 1.f;
      gd.dampingScale   = 1.f;
      asset.guides.push_back(gd);

      for(uint32_t j = 0; j < kGuide; ++j) {
        const float    t     = float(j) / float(kGuide - 1u);
        const uint32_t srcPt = std::min(uint32_t(std::lround(t * float(grp.pointsPerStrand - 1u))),
                                        grp.pointsPerStrand - 1u);
        const Tempest::Vec3 lp = unpackPointLocal(asset, size_t(grp.firstPoint) + size_t(srcStrand) * grp.pointsPerStrand + srcPt);
        const float         st = (j == 0u) ? 1.f : (tipStiffness + (1.f - tipStiffness) * std::pow(1.f - t, 2.5f));
        asset.guidePoints.push_back(HairGuideRestPoint{lp.x, lp.y, lp.z, st});
        }
      }

    // Bind every render strand in the group to its 2 nearest guides.
    for(uint32_t s = 0; s < grp.strandCount; ++s) {
      const Tempest::Vec3 r = roots[s];
      float    d0 = std::numeric_limits<float>::max();
      float    d1 = std::numeric_limits<float>::max();
      uint32_t i0 = 0;
      uint32_t i1 = 0;
      for(uint32_t g = 0; g < numGuides; ++g) {
        const float d2 = (guideRoots[g] - r).quadLength();
        if(d2 < d0) {
          d1 = d0; i1 = i0;
          d0 = d2; i0 = g;
          } else if(d2 < d1) {
          d1 = d2; i1 = g;
          }
        }
      const float dist0 = std::sqrt(d0);
      const float dist1 = std::sqrt(d1);
      float       w1    = 0.f;
      if(numGuides > 1u && dist0 > 1e-4f && (dist0 + dist1) > 1e-4f)
        w1 = std::clamp(dist0 / (dist0 + dist1), 0.f, 0.5f);

      auto& meta       = asset.strands[grp.firstStrand + s];
      meta.guide0      = uint16_t(baseGuideIdx + i0);
      meta.guide1      = uint16_t(baseGuideIdx + (numGuides > 1u ? i1 : i0));
      meta.guideWeight = uint8_t(std::clamp(std::lround(w1 * 255.f), 0l, 255l));
      meta.clumpRadius = uint8_t(std::clamp(std::lround(dist0 * 100.f), 0l, 255l)); // tenths of mm (cm * 100)
      }

    grp.attach = HairAttachMode::GuideSimulated;
    }

  return uint32_t(asset.guides.size());
  }

HairCapsuleGpu HairPhysics::defaultHeadCapsule(const Tempest::Vec3& headBboxCenter) {
  HairCapsuleGpu c;
  c.aRadius = Tempest::Vec4(headBboxCenter.x, headBboxCenter.y, headBboxCenter.z, 9.5f);
  c.bPad    = Tempest::Vec4(headBboxCenter.x, headBboxCenter.y, headBboxCenter.z, 0.f);
  return c;
  }

uint32_t HairPhysics::buildCapsules(const SkeletonProfile&                           profile,
                                    const std::function<Tempest::Matrix4x4(size_t)>& boneWorldMatrix,
                                    const Tempest::Matrix4x4&                        headWorldMat,
                                    const Tempest::Vec3&                             headBboxCenter,
                                    float                                            collarPadCm,
                                    float                                            shoulderPadCm,
                                    HairCapsuleGpu                                   out[HairSimParamsGpu::MaxCapsules]) {
  const HeadFrame hf = HeadFrame::fromMatrix(headWorldMat);
  uint32_t count = 0;

  auto pushCap = [&](const Tempest::Vec3& a, const Tempest::Vec3& b, float radius) {
    if(count >= HairSimParamsGpu::MaxCapsules || radius <= 0.1f)
      return;
    out[count].aRadius = Tempest::Vec4(a.x, a.y, a.z, radius);
    out[count].bPad    = Tempest::Vec4(b.x, b.y, b.z, 0.f);
    ++count;
    };

  auto rolePos = [&](BoneRole role, Tempest::Vec3& posLocal) -> bool {
    const size_t id = profile.find(role);
    if(id == SkeletonProfile::Invalid)
      return false;
    const Tempest::Matrix4x4 m = boneWorldMatrix(id);
    posLocal = hf.worldToLocalPoint(matCol(m, 3));
    return true;
    };

  Tempest::Vec3 pHead(0.f), pNeck(0.f), pUpperChest(0.f), pSpine(0.f);
  const bool hasHead  = rolePos(BoneRole::Head, pHead);
  const bool hasNeck  = rolePos(BoneRole::Neck, pNeck);
  const bool hasChest = rolePos(BoneRole::UpperChest, pUpperChest) || rolePos(BoneRole::Chest, pUpperChest);
  const bool hasSpine = rolePos(BoneRole::Spine1, pSpine) || rolePos(BoneRole::Spine, pSpine);

  // 1. Skull sphere (always present, protects face/cranium; keep centered on cranium even if a long ponytail pulls bbox down).
  const Tempest::Vec3 skullCenter =
      hasHead ? Tempest::Vec3(pHead.x, std::max(headBboxCenter.y, pHead.y + 2.f), pHead.z) : headBboxCenter;
  pushCap(skullCenter, skullCenter, 9.5f);

  // 2. Neck capsule.
  if(hasNeck)
    pushCap(pNeck, hasHead ? pHead : headBboxCenter, 6.0f);

  // 3. Chest / upper back capsule.
  if(hasChest)
    pushCap(hasSpine ? pSpine : (pUpperChest + Tempest::Vec3(0.f, -16.f, 0.f)),
            pUpperChest, 14.0f + std::max(0.f, collarPadCm));

  // 4. Left shoulder/clavicle capsule.
  Tempest::Vec3 pLClav(0.f), pLArm(0.f);
  if(rolePos(BoneRole::LeftClavicle, pLClav) && rolePos(BoneRole::LeftUpperArm, pLArm))
    pushCap(pLClav, pLArm, 8.5f + std::max(0.f, shoulderPadCm));

  // 5. Right shoulder/clavicle capsule.
  Tempest::Vec3 pRClav(0.f), pRArm(0.f);
  if(rolePos(BoneRole::RightClavicle, pRClav) && rolePos(BoneRole::RightUpperArm, pRArm))
    pushCap(pRClav, pRArm, 8.5f + std::max(0.f, shoulderPadCm));

  // 6. Collar / nape bridge capsule.
  if(hasNeck && hasChest)
    pushCap(pUpperChest, pNeck, 10.5f + std::max(0.f, collarPadCm));

  return count;
  }

bool HairPhysics::buildFrameParams(HairMotionState&          state,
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
                                   uint32_t&                 outTier) {
  outParams = HairSimParamsGpu{};
  outTier   = evaluateTier(distM);
  if(guideCount == 0 || totalGuidePts == 0)
    return false;

  if(outTier >= Tier2) {
    state.lastTier = Tier2;
    return false;
    }

  const float    dt       = std::clamp(frameDtSec > 0.f ? frameDtSec : (1.f / 60.f), 1e-4f, MaxFrameDtSec);
  const uint32_t substeps = substepsForTier(outTier);
  const float    wet      = std::clamp(wetness, 0.f, 1.f);

  const HeadFrame currF = HeadFrame::fromMatrix(currHeadMat);
  const HeadFrame prevF = HeadFrame::fromMatrix(state.prevHeadMat);

  bool          doReset  = forceReset || !state.initialized || (state.lastTier >= Tier2);
  Tempest::Vec3 linInert(0.f);
  Tempest::Vec3 angVel(0.f);

  if(!doReset) {
    const Tempest::Vec3 deltaPos = currF.origin - prevF.origin;
    const float         jumpDist = deltaPos.length();

    // Relative rotation R_local = R_prev^T * R_curr.
    const float r00 = dot3(prevF.u0, currF.u0), r01 = dot3(prevF.u0, currF.u1), r02 = dot3(prevF.u0, currF.u2);
    const float r10 = dot3(prevF.u1, currF.u0), r11 = dot3(prevF.u1, currF.u1), r12 = dot3(prevF.u1, currF.u2);
    const float r20 = dot3(prevF.u2, currF.u0), r21 = dot3(prevF.u2, currF.u1), r22 = dot3(prevF.u2, currF.u2);
    const float cosAng = std::clamp((r00 + r11 + r22 - 1.f) * 0.5f, -1.f, 1.f);
    const float angle  = std::acos(cosAng);

    if(jumpDist > TeleportDistCm || angle > TeleportAngleRd) {
      doReset = true;
      } else {
      const Tempest::Vec3 currVel   = deltaPos / dt;
      const Tempest::Vec3 linAccelW = (currVel - state.prevLinVel) / dt;
      linInert = clampLength(currF.worldToLocalDir(linAccelW * -1.f), MaxAccelCmS2) * InertiaLinear;

      const Tempest::Vec3 skew((r21 - r12) * 0.5f, (r02 - r20) * 0.5f, (r10 - r01) * 0.5f);
      const float         sLen = skew.length();
      if(sLen > 1e-5f && angle > 1e-5f)
        angVel = clampLength(skew * (angle / (sLen * dt)), MaxAngVelRadS) * InertiaAngular;

      state.prevLinVel = currVel;
      }
    }

  if(doReset)
    state.prevLinVel = Tempest::Vec3(0.f);

  state.initialized = true;
  state.lastTier    = outTier;
  state.prevHeadMat = currHeadMat;
  state.simTimeSec += dt;

  // World gravity (down = -Y in OpenGothic) in head local space; wet hair is ~35% heavier.
  const float         gMag      = GravityCmS2 * (1.f + 0.35f * wet);
  const Tempest::Vec3 gravLocal = currF.worldToLocalDir(Tempest::Vec3(0.f, -gMag, 0.f));

  // WorldWind (m/s) -> head-local air velocity (cm/s); hair_sim.comp applies relative aerodynamic drag k*(v_air - v_hair).
  Tempest::Vec3 windLocal(0.f);
  const float   wSpeed = worldWindMs.length();
  if(wSpeed > 1e-4f)
    windLocal = currF.worldToLocalDir(worldWindMs * (100.f * (1.f - 0.20f * wet)));

  outParams.gravityAndDt  = Tempest::Vec4(gravLocal.x, gravLocal.y, gravLocal.z, dt / float(substeps));
  outParams.windAndTime   = Tempest::Vec4(windLocal.x, windLocal.y, windLocal.z, state.simTimeSec);
  outParams.inertiaAndWet = Tempest::Vec4(linInert.x, linInert.y, linInert.z, wet);
  outParams.angVelAndDamp = Tempest::Vec4(angVel.x, angVel.y, angVel.z, BaseDamping);
  outParams.guideCount    = guideCount;
  outParams.totalGuidePts = totalGuidePts;
  outParams.substeps      = substeps;
  outParams.flags         = doReset ? HairSimParamsGpu::FlagReset : 0u;

  const uint32_t caps = std::min(capsuleCount, HairSimParamsGpu::MaxCapsules);
  outParams.capsuleCount = caps;
  for(uint32_t i = 0; i < caps; ++i)
    outParams.capsules[i] = capsules[i];
  return true;
  }
