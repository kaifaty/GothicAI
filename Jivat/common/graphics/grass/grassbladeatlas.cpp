#include "grassbladeatlas.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace Grass {

namespace {

constexpr uint32_t AtlasW   = 1024;
constexpr uint32_t AtlasH   = 1024;
constexpr uint32_t Strips   = 4;
constexpr uint32_t StripW   = AtlasW / Strips; // 256 px per blade variety

float clamp01(float v) {
  return std::clamp(v, 0.f, 1.f);
  }

float mixF(float a, float b, float t) {
  return a + (b - a) * t;
  }

float smoothstepF(float e0, float e1, float x) {
  const float t = clamp01((x - e0) / (e1 - e0));
  return t * t * (3.f - 2.f * t);
  }

uint32_t hash2d(int ix, int iy, uint32_t seed) {
  uint32_t h = uint32_t(ix) * 0x9E3779B1u ^ uint32_t(iy) * 0x85EBCA77u ^ seed;
  h ^= h >> 15;
  h *= 0x2C1B3C6Du;
  h ^= h >> 12;
  h *= 0x297A2D39u;
  h ^= h >> 15;
  return h;
  }

float valueNoise(float x, float y, uint32_t seed) {
  const int ix = int(std::floor(x));
  const int iy = int(std::floor(y));
  const float fx = x - float(ix);
  const float fy = y - float(iy);
  const float sx = fx * fx * (3.f - 2.f * fx);
  const float sy = fy * fy * (3.f - 2.f * fy);
  auto at = [&](int dx, int dy) {
    return float((hash2d(ix + dx, iy + dy, seed) >> 8) & 0xFFFFu) * (1.f / 65535.f);
    };
  const float top = mixF(at(0, 0), at(1, 0), sx);
  const float bot = mixF(at(0, 1), at(1, 1), sx);
  return mixF(top, bot, sy);
  }

float fbm(float x, float y, uint32_t seed, int octaves = 3) {
  float sum = 0.f, amp = 0.5f, norm = 0.f;
  for(int o = 0; o < octaves; ++o) {
    sum  += amp * valueNoise(x, y, seed + uint32_t(o) * 97u);
    norm += amp;
    x    *= 2.03f;
    y    *= 2.01f;
    amp  *= 0.5f;
    }
  return sum / norm;
  }

uint8_t toU8(float v) {
  return uint8_t(std::clamp(int(std::lround(v * 255.f)), 0, 255));
  }

struct StripSpec final {
  float    veinCount;     // parallel longitudinal vascular bundles across full width
  float    keelDepth;     // central V-midrib groove strength
  float    veinRelief;    // normal relief amplitude of parallel ridges
  float    baseRough;     // cuticle roughness on healthy ridges
  float    troughRough;   // matte roughness in stomatal grooves
  float    dryTipFrom;    // normalized height v where tip parching begins
  float    dryTipAmt;     // max dry/straw blend at tip
  float    edgeDryAmt;    // weathered dry margins strength
  float    spotDensity;   // subtle organic botanical leaf speckles
  float    nodeRingV;     // >0 draws a darker stem node ring at v = nodeRingV (stalks/dry grass)
  float    warmth;        // subtle RGB warmth bias around neutral 1.0
  uint32_t seed;
  };

constexpr std::array<StripSpec, Strips> Specs = {{
  // 0: Lush meadow fescue — natural central keel + subtle organic vascular fibers (no harsh corduroy rails)
  { 6.0f, 0.54f, 0.16f, 0.48f, 0.78f, 0.88f, 0.28f, 0.12f, 0.16f, 0.00f, -0.02f, 0x1357u },
  // 1: Broad woodland sedge — pronounced central V-keel, gentle natural ribbing, micro-flecks, soft satin cuticle
  { 5.0f, 0.66f, 0.20f, 0.52f, 0.82f, 0.84f, 0.34f, 0.16f, 0.32f, 0.00f, -0.04f, 0x2468u },
  // 2: Warm mature meadow grass — sunlit olive-gold streaking, weathered edges & upper tip
  { 5.5f, 0.52f, 0.18f, 0.54f, 0.82f, 0.74f, 0.58f, 0.30f, 0.28f, 0.00f,  0.03f, 0x3579u },
  // 3: Dry senescent straw stalk — fibrous golden ridges, stem node ring, matte rough papery surface
  { 6.5f, 0.40f, 0.22f, 0.72f, 0.94f, 0.22f, 0.86f, 0.52f, 0.24f, 0.38f,  0.06f, 0x468Au },
  }};

}

BladeAtlasPixmaps buildBladeAtlas() {
  BladeAtlasPixmaps out;
  out.albedo = Tempest::Pixmap(AtlasW, AtlasH, Tempest::TextureFormat::RGBA8);
  out.normal = Tempest::Pixmap(AtlasW, AtlasH, Tempest::TextureFormat::RGBA8);
  out.orm    = Tempest::Pixmap(AtlasW, AtlasH, Tempest::TextureFormat::RGBA8);

  auto* alb = reinterpret_cast<uint8_t*>(out.albedo.data());
  auto* nrm = reinterpret_cast<uint8_t*>(out.normal.data());
  auto* orm = reinterpret_cast<uint8_t*>(out.orm.data());

  // Compute raw height & material fields per strip, then normalize each strip's average albedo modulation to ~1.0
  // so hardware mipmaps never drift distant meadow luminance or bleed dark borders across strip edges.
  // Heap buffers (World loads on a worker thread with a small 512 KB macOS stack)
  std::vector<float> heightField(StripW * AtlasH, 0.f);
  std::vector<float> rField(StripW * AtlasH, 0.f);
  std::vector<float> gField(StripW * AtlasH, 0.f);
  std::vector<float> bField(StripW * AtlasH, 0.f);
  std::vector<float> aoField(StripW * AtlasH, 0.f);
  std::vector<float> roughField(StripW * AtlasH, 0.f);
  std::vector<float> sssField(StripW * AtlasH, 0.f);
  std::vector<float> dryField(StripW * AtlasH, 0.f);

  for(uint32_t s = 0; s < Strips; ++s) {
    const auto& sp = Specs[s];
    double sumLuma = 0.0;
    size_t countActive = 0;

    for(uint32_t py = 0; py < AtlasH; ++py) {
      const float v = (float(py) + 0.5f) / float(AtlasH); // 0=root, 1=tip
      for(uint32_t px = 0; px < StripW; ++px) {
        // Active blade width maps to [0.10 .. 0.90] inside the 128 px strip; margins clamp cleanly for mip safety
        const float uRaw = (float(px) + 0.5f) / float(StripW);
        const float u    = clamp01((uRaw - 0.10f) / 0.80f);

        // Organic warp so longitudinal veins never look like synthetic machine-ruled sine bars
        const float warp   = (fbm(u * 2.5f, v * 4.5f, sp.seed + 11u, 2) - 0.5f) * 0.045f;
        const float uW     = clamp01(u + warp);
        const float sideW  = uW * 2.f - 1.f;
        const float auW    = std::abs(sideW);

        // 1. Pronounced central V-midrib groove (keel) + slightly cupped outer margins
        const float keel   = std::exp(-auW * auW * 26.f);
        const float cup    = auW * auW * 0.25f;

        // 2. Parallel botanical vascular bundles (sharpened ridges + wider troughs)
        const float phase  = sideW * sp.veinCount * 3.14159265f;
        const float rawV   = 0.5f + 0.5f * std::cos(phase);
        const float ridge  = std::pow(rawV, 1.45f);
        // Secondary finer micro-striations between major vascular ribs
        const float micro  = 0.5f + 0.5f * std::cos(phase * 2.0f + 0.7f);

        // 3. Stretched longitudinal cellular fiber noise & organic chlorophyll mottling
        const float fiber  = fbm(uW * 30.f, v * 7.5f, sp.seed + 37u, 3);
        const float mottle = fbm(uW * 4.5f, v * 9.0f, sp.seed + 71u, 3);
        const float grain  = valueNoise(uW * 58.f, v * 26.f, sp.seed + 109u);

        // 4. Subtle transverse growth ripples (breaks flat specular bands along curved blades)
        const float ripple = (fbm(uW * 3.5f, v * 28.f, sp.seed + 149u, 2) - 0.5f) * 0.14f;

        // 5. Basal fibrous sheath (v < 0.16)
        const float sheath = 1.f - smoothstepF(0.02f, 0.18f, v);

        // 6. Optional culm/stem node ring (dry stalk strip 3)
        float nodeRing = 0.f;
        if(sp.nodeRingV > 0.f) {
          const float dv = (v - sp.nodeRingV) / 0.028f;
          nodeRing = std::exp(-dv * dv);
          }

        // 7. Organic botanical micro-spots / blemishes (tiny dark/rust flecks seen on real wild grass)
        const float spotN = fbm(uW * 13.f, v * 34.f, sp.seed + 211u, 2);
        const float spot  = smoothstepF(0.76f - 0.10f * sp.spotDensity, 0.87f - 0.08f * sp.spotDensity, spotN)
                          * smoothstepF(0.18f, 0.45f, v);

        // 8. Natural dry/parched tip & weathered margins
        const float tipNoise  = (fbm(uW * 6.f, v * 12.f, sp.seed + 263u, 2) - 0.5f) * 0.12f;
        const float tipDry    = smoothstepF(sp.dryTipFrom, 1.0f, v + tipNoise) * sp.dryTipAmt;
        const float edgeDry   = smoothstepF(0.70f, 0.98f, auW + (fiber - 0.5f) * 0.18f)
                              * smoothstepF(0.25f, 0.70f, v) * sp.edgeDryAmt;
        const float dryMask   = clamp01(std::max(tipDry, edgeDry) + spot * 0.55f);

        // Surface height field (for accurate finite-difference tangent-space normal map!)
        const float h = -sp.keelDepth * keel
                      + cup
                      + sp.veinRelief * (0.78f * ridge + 0.22f * micro) * (1.f - 0.55f * keel)
                      + 0.10f * (fiber - 0.5f)
                      + ripple
                      + 0.22f * nodeRing;

        // Neutral-mean albedo modulation around 1.0 (organic leaf texture + central keel, subtle vascular veins)
        float mod = 1.0f
                  + 0.10f * (ridge - 0.46f)
                  + 0.20f * (fiber - 0.5f)
                  + 0.20f * (mottle - 0.5f)
                  + 0.10f * (grain - 0.5f)
                  - 0.20f * keel
                  + 0.08f * smoothstepF(0.65f, 0.98f, auW)
                  - 0.22f * sheath
                  - 0.28f * nodeRing
                  - 0.32f * spot;

        // Slight chlorophyll/warmth spectral shift per fiber & ridge (kept balanced around 1.0)
        const float rM = mod * (1.0f + sp.warmth + 0.06f * (mottle - 0.5f) + 0.10f * spot);
        const float gM = mod * (1.0f - 0.25f * sp.warmth + 0.02f * (ridge - 0.5f) - 0.06f * spot);
        const float bM = mod * (1.0f - 0.70f * sp.warmth - 0.08f * (mottle - 0.5f) - 0.12f * spot);

        // Micro-AO, cuticle roughness, translucency (SSS)
        const float ao    = clamp01(1.0f - 0.30f * keel - 0.06f * (1.f - ridge) - 0.30f * sheath - 0.18f * nodeRing);
        const float rough = clamp01(mixF(sp.troughRough, sp.baseRough, 0.65f * ridge + 0.35f * (1.f - keel))
                                  + 0.12f * (fiber - 0.5f) + 0.18f * sheath + 0.22f * dryMask + 0.14f * spot);
        const float sss   = clamp01(mixF(0.45f, 1.0f, smoothstepF(0.12f, 0.92f, auW))
                                  * (1.f - 0.50f * keel) * (1.f - 0.55f * sheath) * (1.f - 0.50f * dryMask));

        const size_t idx = size_t(py) * StripW + px;
        heightField[idx] = h;
        rField[idx]      = rM;
        gField[idx]      = gM;
        bField[idx]      = bM;
        aoField[idx]     = ao;
        roughField[idx]  = rough;
        sssField[idx]    = sss;
        dryField[idx]    = dryMask;

        if(uRaw >= 0.10f && uRaw <= 0.90f && v >= 0.15f && v <= 0.85f) {
          sumLuma += 0.30 * double(rM) + 0.59 * double(gM) + 0.11 * double(bM);
          ++countActive;
          }
        }
      }

    // Normalize strip albedo modulation so mid-blade average luminance is strictly 1.00 (zero far tone drift)
    const float normK = countActive > 0 ? float(double(countActive) / std::max(sumLuma, 1e-4)) : 1.0f;

    // Write final RGBA8 pixels + compute tangent-space normals from heightField gradients
    for(uint32_t py = 0; py < AtlasH; ++py) {
      const uint32_t ym = py > 0 ? py - 1 : 0;
      const uint32_t yp = py + 1 < AtlasH ? py + 1 : AtlasH - 1;
      for(uint32_t px = 0; px < StripW; ++px) {
        const uint32_t xm = px > 0 ? px - 1 : 0;
        const uint32_t xp = px + 1 < StripW ? px + 1 : StripW - 1;
        const size_t   idx = size_t(py) * StripW + px;

        // Horizontal (across blade) and vertical (along blade) finite differences (smooth botanical relief without moire)
        const float dhdx = (heightField[size_t(py) * StripW + xp] - heightField[size_t(py) * StripW + xm]) * 4.8f;
        const float dhdy = (heightField[size_t(yp) * StripW + px] - heightField[size_t(ym) * StripW + px]) * 2.4f;
        float nx = -dhdx;
        float ny = -dhdy;
        float nz = 1.0f;
        const float invL = 1.0f / std::sqrt(nx * nx + ny * ny + nz * nz);
        nx *= invL;
        ny *= invL;
        nz *= invL;

        const size_t dst = (size_t(py) * AtlasW + size_t(s) * StripW + px) * 4u;
        // Albedo stored as modulation * 0.5 (so 128 = 1.0x neutral, up to 2.0x highlight)
        alb[dst + 0] = toU8(clamp01(rField[idx] * normK * 0.5f));
        alb[dst + 1] = toU8(clamp01(gField[idx] * normK * 0.5f));
        alb[dst + 2] = toU8(clamp01(bField[idx] * normK * 0.5f));
        alb[dst + 3] = 255u;

        nrm[dst + 0] = toU8(nx * 0.5f + 0.5f);
        nrm[dst + 1] = toU8(ny * 0.5f + 0.5f);
        nrm[dst + 2] = toU8(nz * 0.5f + 0.5f);
        nrm[dst + 3] = 255u;

        orm[dst + 0] = toU8(aoField[idx]);
        orm[dst + 1] = toU8(roughField[idx]);
        orm[dst + 2] = toU8(sssField[idx]);
        orm[dst + 3] = toU8(dryField[idx]);
        }
      }
    }

  return out;
  }

}
