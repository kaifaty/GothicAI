#pragma once

#include "hairformat.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>

// Pure 2D-LOD (strand count x segment stride + per-group fade + Cap Mesh cross-fade) and
// G-buffer ORM.a roughness encoding for next-gen hair (Phase H0).
// Header-only and GPU-free so CPU contracts can verify every formula directly.

struct HairLodParams final {
  float targetMergePx  = 0.5f;  // 0.5 Vulkan default, 0.8 Metal default; 0 = no strand count LOD
  float minShare       = 0.02f;
  float shadowShare    = 0.125f;
  float shadowMaxDistM = 8.0f;
  bool  metalProfile   = false;
  bool  castStrandShadow = true;

  static HairLodParams defaults(bool isMetal) {
    HairLodParams p;
    p.metalProfile  = isMetal;
    p.targetMergePx = isMetal ? 0.65f : 0.5f;
    if(const char* e = std::getenv("OPENGOTHIC_GROOM_LOD"))
      p.targetMergePx = std::max(0.f, float(std::atof(e)));
    return p;
    }

  static bool v2Enabled() {
    static const bool on = [] {
      const char* e = std::getenv("OPENGOTHIC_HAIR_V2");
      return e == nullptr || std::atoi(e) != 0;
      }();
    return on;
    }

  static bool skinAttachEnabled() {
    static const bool on = [] {
      const char* e = std::getenv("OPENGOTHIC_HAIR_SKIN_ATTACH");
      return e == nullptr || std::atoi(e) != 0;
      }();
    return on;
    }

  static bool physicsEnabled() {
    static const bool on = [] {
      const char* e = std::getenv("OPENGOTHIC_HAIR_PHYSICS");
      return e == nullptr || std::atoi(e) != 0;
      }();
    return on;
    }
  };

struct HairGroupLod final {
  uint32_t activeStrands   = 0;
  float    wider           = 1.f;
  uint32_t stride          = 1;
  uint32_t effectivePoints = 2;
  float    fadeAlpha       = 1.f;
  uint32_t shadowStrands   = 0;
  uint32_t shadowStride    = 2;
  uint32_t shadowPoints    = 2;
  };

class HairLod final {
  public:
    static constexpr float BaseRoughness = 0.40f;
    static constexpr float WetRoughness  = 0.22f;
    static constexpr float MinRoughness  = 0.20f;
    static constexpr float MaxRoughness  = 0.72f;
    static constexpr float OrmAlphaMin   = 0.55f;
    static constexpr float OrmAlphaMax   = 0.99f;

    static uint32_t effectivePointCount(uint32_t k, uint32_t stride) {
      if(k <= 2 || stride <= 1)
        return std::max(k, 2u);
      // Sample 0, stride, 2*stride, ... and always keep the exact tip (k - 1).
      const uint32_t intervals = (k - 1u + stride - 1u) / stride;
      return std::max(intervals + 1u, 2u);
      }

    static uint32_t chooseStride(uint32_t k, float strandPxLen) {
      if(k <= 4)
        return 1u;
      if(strandPxLen < 18.f && k >= 8)
        return 4u;
      if(strandPxLen < 48.f && k >= 6)
        return 2u;
      return 1u;
      }

    // Quantizes share in 1/8-halving steps to avoid per-frame popping between adjacent counts.
    static float quantizeShare(float share, float minShare) {
      constexpr int Steps = 8;
      share = std::clamp(share, minShare, 1.f);
      const float level = std::floor(std::log2(1.f / share) * float(Steps) + 0.5f);
      return std::clamp(std::exp2(-level / float(Steps)), minShare, 1.f);
      }

    static HairGroupLod evaluateGroup(const HairGroupDesc& g, float distM, float worldScale,
                                      float pixelAtHeadCm, const HairLodParams& params) {
      HairGroupLod out;
      if(g.strandCount == 0 || g.pointsPerStrand < 2)
        return out;

      // Early group fade-out (Stubble at 1.6 m, Beard at 4.5 m, Hair -> Cap Mesh at 8..11 m).
      if(g.lodFadeEndM > 0.f && distM >= g.lodFadeEndM)
        return out;

      if(g.lodFadeEndM > g.lodFadeStartM && distM > g.lodFadeStartM)
        out.fadeAlpha = std::clamp((g.lodFadeEndM - distM) / (g.lodFadeEndM - g.lodFadeStartM), 0.f, 1.f);
      else
        out.fadeAlpha = 1.f;

      float share = 1.f;
      if(params.targetMergePx > 0.f && pixelAtHeadCm > 1e-6f && g.meanWidthCm > 0.f) {
        // Close-up portrait quality floor (< 1.8 m): keep individual hairs fine & dense near the face
        // instead of merging into thick noodles, while preserving full crowd LOD past 1.8 m.
        const float nearBlend  = std::clamp((distM - 0.5f) / 1.3f, 0.f, 1.f);
        float       effMergePx = params.targetMergePx * (0.30f + 0.70f * nearBlend);
        // Facial hair (beard, stubble, brows) has finer width and few points per strand; preserve density up close.
        if(g.kind == HairGroupKind::Beard || g.kind == HairGroupKind::Stubble || g.kind == HairGroupKind::Brows)
          effMergePx *= 0.55f;
        const float raw = (g.meanWidthCm * worldScale) / (std::max(effMergePx, 1e-4f) * pixelAtHeadCm);
        share = quantizeShare(raw, params.minShare);
        }

      out.activeStrands = std::clamp(uint32_t(std::ceil(float(g.strandCount) * share)), 1u, g.strandCount);
      out.wider         = float(g.strandCount) / float(out.activeStrands);

      const float strandPxLen = pixelAtHeadCm > 1e-6f ? (g.meanLengthCm * worldScale) / pixelAtHeadCm : 1000.f;
      out.stride              = chooseStride(g.pointsPerStrand, strandPxLen);
      out.effectivePoints     = effectivePointCount(g.pointsPerStrand, out.stride);

      // Shadows: only for near heads (< shadowMaxDistM), sparse 1/8 of full strand list, stride >= 2.
      if(params.castStrandShadow && distM < params.shadowMaxDistM && g.kind != HairGroupKind::Stubble) {
        const float rawShadow = float(out.activeStrands) * std::max(out.wider, 1.f) * params.shadowShare;
        out.shadowStrands     = std::min(out.activeStrands, std::max(1u, uint32_t(std::ceil(rawShadow))));
        out.shadowStride      = g.pointsPerStrand >= 6 ? std::max(out.stride, 2u) : 1u;
        out.shadowPoints      = effectivePointCount(g.pointsPerStrand, out.shadowStride);
        }
      return out;
      }

    // Dithered Cap Mesh cross-fade factor: 0 near (< startM), 0..1 on [startM, endM], 1 far (>= endM).
    static float capAlpha(float distM, float fadeStartM = 8.0f, float fadeEndM = 11.0f) {
      if(distM <= fadeStartM)
        return 0.f;
      if(distM >= fadeEndM || fadeEndM <= fadeStartM)
        return 1.f;
      return (distM - fadeStartM) / (fadeEndM - fadeStartM);
      }

    // LOD + sub-pixel AA roughness filtering (matches hair_common.glsl / hair_brdf.glsl):
    // keeps close-up (<0.7 m, aliasRatio <= 1.5) crisp, then smoothly widens highlights as ribbons
    // merge or become sub-pixel (1.2..4 m), eliminating straw streaks and 3 m braid aliasing.
    static float roughnessLod(float aliasRatio, float wetness = 0.f, float baseRoughness = BaseRoughness) {
      const float wet    = std::clamp(wetness, 0.f, 1.f);
      const float r      = baseRoughness + (WetRoughness - baseRoughness) * wet;
      const float excess = std::max(aliasRatio / 1.5f, 1.f);
      const float slope  = 0.09f - 0.025f * wet;
      return std::clamp(r + slope * std::log2(excess), MinRoughness, MaxRoughness);
      }

    // Distance attenuation of per-strand cuticle shift variance (orm.g -> 0.5) to prevent 3 m zebra/braid aliasing.
    static float strandIdFilter(float randId, float aliasRatio) {
      const float t = std::clamp((aliasRatio - 2.f) / 8.f, 0.f, 1.f);
      return randId + (0.5f - randId) * (t * 0.85f);
      }

    // Smooth wet-film hint [0..1] derived from decoded roughness (matches common.glsl hairWetHint).
    static float wetHintFromRoughness(float roughness) {
      return std::clamp((0.38f - roughness) / (0.38f - WetRoughness), 0.f, 1.f);
      }

    // Encodes effective hair roughness into G-buffer ORM.a in [0.55, 0.99], preserving orm.a > 0.5 and
    // keeping orm.a == 1.0 mapped cleanly to legacy BaseRoughness (0.40) for hair cards & GRM1.
    static float encodeOrmAlpha(float roughness) {
      const float t = std::clamp((roughness - MinRoughness) / (MaxRoughness - MinRoughness), 0.f, 1.f);
      return OrmAlphaMin + (OrmAlphaMax - OrmAlphaMin) * t;
      }

    static float decodeOrmAlpha(float ormA) {
      if(ormA >= 0.995f)
        return BaseRoughness;
      const float t = std::clamp((ormA - OrmAlphaMin) / (OrmAlphaMax - OrmAlphaMin), 0.f, 1.f);
      return MinRoughness + (MaxRoughness - MinRoughness) * t;
      }
  };
