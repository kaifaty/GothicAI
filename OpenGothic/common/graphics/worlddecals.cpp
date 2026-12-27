#include "worlddecals.h"
#include "resources.h"

#include <Tempest/Device>
#include <Tempest/Pixmap>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string_view>

#include "graphics/sceneglobals.h"
#include "graphics/shaders.h"
#include "settings.h"

using namespace Tempest;

namespace {

constexpr uint32_t FlagStain        = 1u << 0;
constexpr uint32_t FlagCustomNormal = 1u << 1;
constexpr uint32_t FlagNormalDxt5nm = 1u << 2;
constexpr uint32_t FlagCustomOrm    = 1u << 3;
constexpr uint32_t ApplyFlagHasOrm  = 1u << 0;

std::atomic<int> gEnabledOverride{-1};

float hash2d(int x, int y, uint32_t seed) {
  uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + seed * 2246822519u;
  h = (h ^ (h >> 13)) * 1274126177u;
  return float((h ^ (h >> 16)) & 0xFFFFu) / 65535.f;
  }

float valueNoise(float x, float y, uint32_t seed) {
  const int ix = int(std::floor(x));
  const int iy = int(std::floor(y));
  float fx = x - float(ix);
  float fy = y - float(iy);
  fx = fx * fx * (3.f - 2.f * fx);
  fy = fy * fy * (3.f - 2.f * fy);
  const float a = hash2d(ix,     iy,     seed);
  const float b = hash2d(ix + 1, iy,     seed);
  const float c = hash2d(ix,     iy + 1, seed);
  const float d = hash2d(ix + 1, iy + 1, seed);
  return (a * (1.f - fx) + b * fx) * (1.f - fy) + (c * (1.f - fx) + d * fx) * fy;
  }

float fbm(float u, float v, uint32_t seed, int octaves, float freq) {
  float sum = 0.f, amp = 1.f, norm = 0.f, f = freq;
  for(int i=0; i<octaves; ++i) {
    sum  += amp * valueNoise(u * f, v * f, seed + uint32_t(i) * 7919u);
    norm += amp;
    amp  *= 0.5f;
    f    *= 2.02f;
    }
  return norm > 0.f ? (sum / norm) : 0.f;
  }

float smooth01(float x) {
  x = std::clamp(x, 0.f, 1.f);
  return x * x * (3.f - 2.f * x);
  }

float smoothstepf(float e0, float e1, float x) {
  if(std::abs(e1 - e0) < 1e-6f)
    return x >= e1 ? 1.f : 0.f;
  return smooth01((x - e0) / (e1 - e0));
  }

uint8_t toU8(float v) {
  return uint8_t(std::lround(std::clamp(v, 0.f, 1.f) * 255.f));
  }

int presetToTile(WorldDecalData::Preset preset) {
  switch(preset) {
    case WorldDecalData::Preset::Damp:   return 0;
    case WorldDecalData::Preset::Grime:  return 1;
    case WorldDecalData::Preset::Soot:   return 2;
    case WorldDecalData::Preset::Moss:   return 3;
    case WorldDecalData::Preset::Mud:    return 4;
    case WorldDecalData::Preset::Wear:   return 5;
    case WorldDecalData::Preset::Puddle: return 6;
    case WorldDecalData::Preset::Custom: return 7;
    }
  return 7;
  }

void buildProceduralAtlas(Pixmap& albPm, Pixmap& normPm, Pixmap& ormPm) {
  constexpr uint32_t Tile = 128;
  constexpr uint32_t Cols = 4;
  constexpr uint32_t Rows = 2;
  constexpr uint32_t W    = Tile * Cols;
  constexpr uint32_t H    = Tile * Rows;

  albPm  = Pixmap(W, H, TextureFormat::RGBA8);
  normPm = Pixmap(W, H, TextureFormat::RGBA8);
  ormPm  = Pixmap(W, H, TextureFormat::RGBA8);

  auto* albPx  = reinterpret_cast<uint8_t*>(albPm.data());
  auto* normPx = reinterpret_cast<uint8_t*>(normPm.data());
  auto* ormPx  = reinterpret_cast<uint8_t*>(ormPm.data());

  std::vector<float> height(size_t(Tile) * Tile, 0.f);
  std::vector<float> alpha(size_t(Tile) * Tile, 0.f);
  std::vector<Vec3>  color(size_t(Tile) * Tile, Vec3(1.f, 1.f, 1.f));
  std::vector<float> aoBuf(size_t(Tile) * Tile, 1.f);
  std::vector<float> roughBuf(size_t(Tile) * Tile, 0.5f);

  for(uint32_t tile=0; tile<Cols * Rows; ++tile) {
    const uint32_t ox = (tile % Cols) * Tile;
    const uint32_t oy = (tile / Cols) * Tile;

    for(uint32_t iy=0; iy<Tile; ++iy) {
      for(uint32_t ix=0; ix<Tile; ++ix) {
        const float u  = (float(ix) + 0.5f) / float(Tile);
        const float v  = (float(iy) + 0.5f) / float(Tile);
        const float cx = u * 2.f - 1.f;
        const float cy = v * 2.f - 1.f;
        const float r  = std::hypot(cx, cy);
        const size_t idx = size_t(iy) * Tile + ix;

        // Safe border margin so linear filtering never clips hard against the tile edge.
        const float edgeMask = smoothstepf(0.02f, 0.14f, u) * smoothstepf(0.02f, 0.14f, 1.f - u)
                             * smoothstepf(0.02f, 0.14f, v) * smoothstepf(0.02f, 0.14f, 1.f - v);

        float a = 0.f, h = 0.5f, ao = 1.f, rg = 0.5f;
        Vec3  c(1.f, 1.f, 1.f);

        if(tile==0) {
          // Damp: vertical capillary moisture streaks with dark wet core & soft feathery drip tips.
          const float streak = fbm(u * 1.4f, v * 0.35f, 101u, 4, 5.f);
          const float detail = fbm(u, v, 137u, 4, 8.f);
          const float dripLen = 0.55f + 0.38f * streak;
          const float yFade = smoothstepf(0.04f, 0.22f, v) * (1.f - smoothstepf(dripLen - 0.28f, dripLen, v));
          const float xFade = 1.f - smoothstepf(0.55f, 0.96f, std::abs(cx) + (detail - 0.5f) * 0.32f);
          a  = std::clamp(yFade * xFade * (0.70f + 0.35f * detail) * edgeMask, 0.f, 1.f);
          const float shade = 0.85f + 0.15f * detail;
          c  = Vec3(shade, shade, shade);
          h  = 0.5f + 0.18f * (detail - 0.5f) + 0.12f * streak;
          ao = 0.88f + 0.12f * detail;
          rg = 0.42f + 0.16f * (1.f - a);
          }
        else if(tile==1) {
          // Grime: organic irregular urban grime patch.
          const float n1 = fbm(u, v, 211u, 5, 4.5f);
          const float n2 = fbm(u, v, 251u, 3, 12.f);
          const float rad = r + (n1 - 0.5f) * 0.55f;
          a  = std::clamp((1.f - smoothstepf(0.45f, 0.92f, rad)) * (0.65f + 0.40f * n2) * edgeMask, 0.f, 1.f);
          const float s = 0.78f + 0.22f * n2;
          c  = Vec3(s, s * 0.97f, s * 0.92f);
          h  = 0.35f + 0.35f * n1 + 0.20f * n2;
          ao = 0.75f + 0.25f * n2;
          rg = 0.50f + 0.20f * (n1 - 0.5f);
          }
        else if(tile==2) {
          // Soot: charcoal/smoke scorch around hearths, forges & torches.
          const float n1 = fbm(u, v, 307u, 5, 4.0f);
          const float n2 = fbm(u, v, 353u, 4, 10.f);
          const float rad = r + (n1 - 0.5f) * 0.48f;
          a  = std::clamp(std::pow(1.f - smoothstepf(0.18f, 0.95f, rad), 1.25f) * (0.78f + 0.28f * n2) * edgeMask, 0.f, 1.f);
          const float s = 0.72f + 0.28f * n2;
          c  = Vec3(s, s, s);
          h  = 0.45f + 0.18f * n2;
          ao = 0.62f + 0.35f * (1.f - a);
          rg = 0.55f + 0.15f * n1;
          }
        else if(tile==3) {
          // Moss: clumped velvety moss tufts with rich micro-relief height field.
          const float clump = fbm(u, v, 409u, 5, 5.5f);
          const float micro = fbm(u, v, 461u, 4, 18.f);
          const float rad = r + (clump - 0.5f) * 0.65f;
          a  = std::clamp((1.f - smoothstepf(0.42f, 0.88f, rad)) * smoothstepf(0.26f, 0.58f, clump) * 1.35f * edgeMask, 0.f, 1.f);
          c  = Vec3(0.72f + 0.28f * micro, 0.82f + 0.18f * clump, 0.62f + 0.24f * micro);
          h  = 0.15f + 0.55f * clump + 0.30f * micro;
          ao = 0.58f + 0.42f * clump;
          rg = 0.52f + 0.24f * (micro - 0.5f);
          }
        else if(tile==4) {
          // Mud: damp earthen clay/mud patch with lumps and wet crevices.
          const float base = fbm(u, v, 521u, 5, 4.5f);
          const float lump = fbm(u, v, 577u, 4, 14.f);
          const float rad  = r + (base - 0.5f) * 0.55f;
          a  = std::clamp((1.f - smoothstepf(0.48f, 0.90f, rad)) * edgeMask, 0.f, 1.f);
          c  = Vec3(0.80f + 0.20f * lump, 0.76f + 0.22f * base, 0.70f + 0.20f * lump);
          h  = 0.20f + 0.45f * base + 0.35f * lump;
          ao = 0.70f + 0.30f * lump;
          rg = 0.35f + 0.35f * lump; // hollows glossier, ridges rougher
          }
        else if(tile==5) {
          // Wear: elongated footpath dust/earth wear streak.
          const float streak = fbm(u * 0.65f, v * 2.2f, 617u, 4, 5.f);
          const float grit   = fbm(u, v, 659u, 3, 14.f);
          const float ell    = std::hypot(cx * 0.88f, cy * 1.18f) + (streak - 0.5f) * 0.38f;
          a  = std::clamp((1.f - smoothstepf(0.40f, 0.92f, ell)) * (0.70f + 0.30f * grit) * edgeMask, 0.f, 1.f);
          c  = Vec3(0.86f + 0.14f * grit, 0.82f + 0.14f * streak, 0.76f + 0.14f * grit);
          h  = 0.40f + 0.30f * streak + 0.20f * grit;
          ao = 0.82f + 0.18f * grit;
          rg = 0.55f + 0.18f * (grit - 0.5f);
          }
        else if(tile==6) {
          // Puddle: crisp organic meniscus water pool with flat normal.
          const float shape = fbm(u, v, 733u, 4, 3.2f);
          const float rad   = r + (shape - 0.5f) * 0.46f;
          a  = std::clamp((1.f - smoothstepf(0.58f, 0.82f, rad)) * edgeMask, 0.f, 1.f);
          c  = Vec3(0.95f, 0.97f, 1.0f);
          h  = 0.5f;
          ao = 0.92f;
          rg = 0.5f;
          }
        else {
          // Tile 7: clean soft radial mask.
          a  = std::clamp((1.f - smoothstepf(0.45f, 0.95f, r)) * edgeMask, 0.f, 1.f);
          c  = Vec3(1.f, 1.f, 1.f);
          h  = 0.5f;
          ao = 1.f;
          rg = 0.5f;
          }

        alpha[idx]    = a;
        height[idx]   = h;
        color[idx]    = c;
        aoBuf[idx]    = ao;
        roughBuf[idx] = rg;
        }
      }

    // Sobel tangent normal derivation from height field (flat for puddle/fallback).
    const float bumpScale = (tile==3) ? 4.5f : (tile==4 ? 3.5f : (tile==6 || tile==7 ? 0.f : 1.8f));
    for(uint32_t iy=0; iy<Tile; ++iy) {
      for(uint32_t ix=0; ix<Tile; ++ix) {
        const auto hAt = [&](int x, int y) {
          const int cx2 = std::clamp(x, 0, int(Tile) - 1);
          const int cy2 = std::clamp(y, 0, int(Tile) - 1);
          return height[size_t(cy2) * Tile + size_t(cx2)];
          };
        const float dx = (hAt(int(ix)+1, int(iy)) - hAt(int(ix)-1, int(iy))) * bumpScale;
        const float dy = (hAt(int(ix), int(iy)+1) - hAt(int(ix), int(iy)-1)) * bumpScale;
        Vec3 n(-dx, -dy, 1.f);
        const float nl = n.length();
        if(nl > 1e-4f)
          n = n / nl;

        const size_t idx = size_t(iy) * Tile + ix;
        const size_t dst = (size_t(oy + iy) * W + size_t(ox + ix)) * 4u;

        albPx[dst + 0]  = toU8(color[idx].x);
        albPx[dst + 1]  = toU8(color[idx].y);
        albPx[dst + 2]  = toU8(color[idx].z);
        albPx[dst + 3]  = toU8(alpha[idx]);

        normPx[dst + 0] = toU8(n.x * 0.5f + 0.5f);
        normPx[dst + 1] = toU8(n.y * 0.5f + 0.5f);
        normPx[dst + 2] = toU8(n.z * 0.5f + 0.5f);
        normPx[dst + 3] = 255u;

        ormPx[dst + 0]  = toU8(aoBuf[idx]);
        ormPx[dst + 1]  = toU8(roughBuf[idx]);
        ormPx[dst + 2]  = 0u;
        ormPx[dst + 3]  = 255u;
        }
      }
    }
  }

float packFlags(uint32_t bits) {
  float f = 0.f;
  std::memcpy(&f, &bits, sizeof(f));
  return f;
  }

} // namespace

bool WorldDecals::enabled() {
  const int ov = gEnabledOverride.load(std::memory_order_relaxed);
  if(ov >= 0)
    return ov != 0;
  if(const char* env = std::getenv("OPENGOTHIC_WORLD_DECALS"); env!=nullptr && env[0]!='\0')
    return std::string_view(env) != "0";
  if(Settings::exists() && Settings::has("INTERNAL", "worldDecals"))
    return Settings::getI("INTERNAL", "worldDecals") != 0;
  return true;
  }

void WorldDecals::setEnabled(bool on) {
  gEnabledOverride.store(on ? 1 : 0, std::memory_order_relaxed);
  }

void WorldDecals::clearEnabledOverride() {
  gEnabledOverride.store(-1, std::memory_order_relaxed);
  }

void WorldDecals::ensureAtlas() {
  if(atlasReady)
    return;
  Pixmap albPm, normPm, ormPm;
  buildProceduralAtlas(albPm, normPm, ormPm);
  auto& dev = Resources::device();
  atlasAlbedo = dev.texture(albPm,  true);
  atlasNormal = dev.texture(normPm, true);
  atlasOrm    = dev.texture(ormPm,  true);
  atlasReady  = true;
  }

void WorldDecals::ensureTargets(Size sz) {
  auto ensure = [&](Attachment& att, TextureFormat fmt) {
    if(att.size()!=sz) {
      Resources::recycle(std::move(att));
      att = Resources::device().attachment(fmt, uint32_t(sz.w), uint32_t(sz.h));
      }
    };
  ensure(dbufColor,  TextureFormat::RGBA8);
  ensure(dbufStain,  TextureFormat::RGBA8);
  ensure(dbufOrm,    TextureFormat::RGBA8);
  ensure(dbufNormal, TextureFormat::RGBA8);
  {
    Device::AsyncComputeSharingScope asyncShared(true);
    ensure(outDiff,    TextureFormat::RGBA8);
    ensure(outNorm,    TextureFormat::R32U);
    ensure(outOrmImg,  TextureFormat::RGBA8);
  }
  }

void WorldDecals::releaseOutputs() {
  pooledOutDiff.release();
  pooledOutNorm.release();
  pooledOutOrm.release();
  }

void WorldDecals::resetAttachments() {
  releaseOutputs();
  Resources::recycle(std::move(dbufColor));
  Resources::recycle(std::move(dbufStain));
  Resources::recycle(std::move(dbufOrm));
  Resources::recycle(std::move(dbufNormal));
  Resources::recycle(std::move(outDiff));
  Resources::recycle(std::move(outNorm));
  Resources::recycle(std::move(outOrmImg));
  active     = false;
  }

bool WorldDecals::prepare(uint8_t fId,
                          const std::vector<WorldDecalData::Decal>& decals,
                          const Vec3& camPos) {
  gpuData.clear();
  batches.clear();
  active = false;

  if(!enabled() || decals.empty())
    return false;

  ensureAtlas();

  for(const auto& d : decals) {
    if(gpuData.size() >= DrawLimit)
      break;
    if(d.opacity <= 0.002f)
      continue;

    const float boxRad = d.halfSize.length();
    const float maxDist = d.fadeDistCm + boxRad;
    const float dist = (d.pos - camPos).length();
    if(dist > maxDist)
      continue;

    const float fadeStart = d.fadeDistCm * 0.80f;
    const float distFade  = dist <= fadeStart
                          ? 1.f
                          : (1.f - smoothstepf(fadeStart, maxDist, dist));
    const float effOpacity = d.opacity * distFade;
    if(effOpacity <= 0.002f)
      continue;

    const Texture2d* albTex  = &atlasAlbedo;
    const Texture2d* normTex = &atlasNormal;
    const Texture2d* ormTex  = &atlasOrm;
    bool customNorm = false;
    bool normDxt5nm = false;
    bool customOrm  = false;
    float tileIdx   = float(presetToTile(d.preset));

    if(!d.albedoPath.empty()) {
      bool dummy = false;
      const Texture2d* customAlb = Resources::loadDecalTexture(d.albedoPath, false, false, dummy);
      if(customAlb==nullptr)
        continue; // skip broken custom decal cleanly
      albTex  = customAlb;
      tileIdx = -1.f;
      }
    if(!d.normalPath.empty()) {
      bool isDxt5 = false;
      const Texture2d* customN = Resources::loadDecalTexture(d.normalPath, true, false, isDxt5);
      if(customN!=nullptr) {
        normTex    = customN;
        customNorm = true;
        normDxt5nm = isDxt5;
        }
      }
    if(!d.ormPath.empty()) {
      bool dummy = false;
      const Texture2d* customO = Resources::loadDecalTexture(d.ormPath, false, true, dummy);
      if(customO!=nullptr) {
        ormTex    = customO;
        customOrm = true;
        }
      }

    Vec3 axisU, axisV, axisW;
    WorldDecalData::buildBasis(d, axisU, axisV, axisW);

    uint32_t flags = 0u;
    if(d.mode==WorldDecalData::BlendMode::Stain)
      flags |= FlagStain;
    if(customNorm)
      flags |= FlagCustomNormal;
    if(normDxt5nm)
      flags |= FlagNormalDxt5nm;
    if(customOrm)
      flags |= FlagCustomOrm;

    GpuDecal g = {};
    g.centerFade   = Vec4(d.pos.x, d.pos.y, d.pos.z, effOpacity);
    g.axisU        = Vec4(axisU.x, axisU.y, axisU.z, tileIdx);
    g.axisV        = Vec4(axisV.x, axisV.y, axisV.z, packFlags(flags));
    g.axisW        = Vec4(axisW.x, axisW.y, axisW.z, d.angleFade);
    g.tintSeed     = Vec4(d.tint.x, d.tint.y, d.tint.z, float(d.seed & 0xFFFFu) / 65535.f);
    g.pbrParams    = Vec4(d.roughness, d.ao, d.metallic, d.ormWeight);
    // Custom decals keep authored UV orientation; procedural presets get deterministic seed flip.
    const float uvFlip = tileIdx >= 0.f ? float(d.seed & 3u) : 0.f;
    g.normalParams = Vec4(d.normalStrength, d.flattenNormal, uvFlip, 0.f);

    const uint32_t idx = uint32_t(gpuData.size());
    gpuData.push_back(g);

    if(!batches.empty() &&
       batches.back().albedo==albTex &&
       batches.back().normal==normTex &&
       batches.back().orm==ormTex) {
      ++batches.back().count;
      } else {
      batches.push_back(Batch{idx, 1u, albTex, normTex, ormTex});
      }
    }

  if(gpuData.empty())
    return false;

  auto& buf = ssbo[fId];
  const size_t bytes = gpuData.size() * sizeof(GpuDecal);
  if(buf.byteSize() < bytes) {
    Resources::recycle(std::move(buf));
    buf = Resources::device().ssbo(BufferHeap::Upload, Uninitialized, std::max<size_t>(bytes, 32 * sizeof(GpuDecal)));
    }
  buf.update(gpuData.data(), 0, bytes);

  active = true;
  return true;
  }

void WorldDecals::draw(Encoder<CommandBuffer>& cmd,
                       uint8_t fId,
                       const SceneGlobals& scene,
                       const Attachment& gbufDiffuse,
                       const Attachment& gbufNormal,
                       const Attachment* gbufOrm,
                       const ZBuffer& zbuffer,
                       RenderGraph::TransientPool* pool) {
  if(!active || batches.empty())
    return;

  const Size sz = gbufDiffuse.size();
  if(sz.w<=0 || sz.h<=0) {
    active = false;
    return;
    }

  releaseOutputs();
  RenderGraph::TransientPool::ScopedAttachment tDbufColor;
  RenderGraph::TransientPool::ScopedAttachment tDbufStain;
  RenderGraph::TransientPool::ScopedAttachment tDbufOrm;
  RenderGraph::TransientPool::ScopedAttachment tDbufNormal;

  if(pool!=nullptr) {
    tDbufColor    = pool->acquire(TextureFormat::RGBA8, sz, "decals.dbufColor");
    tDbufStain    = pool->acquire(TextureFormat::RGBA8, sz, "decals.dbufStain");
    tDbufOrm      = pool->acquire(TextureFormat::RGBA8, sz, "decals.dbufOrm");
    tDbufNormal   = pool->acquire(TextureFormat::RGBA8, sz, "decals.dbufNormal");
    pooledOutDiff = pool->acquire(TextureFormat::RGBA8, sz, "decals.outDiff", true);
    pooledOutNorm = pool->acquire(TextureFormat::R32U,  sz, "decals.outNorm", true);
    pooledOutOrm  = pool->acquire(TextureFormat::RGBA8, sz, "decals.outOrm",  true);
    } else {
    ensureTargets(sz);
    }

  auto& curDbufColor  = pool!=nullptr ? tDbufColor.attachment()    : dbufColor;
  auto& curDbufStain  = pool!=nullptr ? tDbufStain.attachment()    : dbufStain;
  auto& curDbufOrm    = pool!=nullptr ? tDbufOrm.attachment()      : dbufOrm;
  auto& curDbufNormal = pool!=nullptr ? tDbufNormal.attachment()   : dbufNormal;
  auto& curOutDiff    = pool!=nullptr ? pooledOutDiff.attachment() : outDiff;
  auto& curOutNorm    = pool!=nullptr ? pooledOutNorm.attachment() : outNorm;
  auto& curOutOrm     = pool!=nullptr ? pooledOutOrm.attachment()  : outOrmImg;

  auto& shaders = Shaders::inst();

  // Pass 1: Project oriented decal boxes into unified premultiplied DBuffer (RGBA8 x 4).
  cmd.setDebugMarker("WorldDecals-DBuffer");
  cmd.setFramebuffer({{curDbufColor,  Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve},
                      {curDbufStain,  Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve},
                      {curDbufOrm,    Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve},
                      {curDbufNormal, Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve}});
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, ssbo[fId]);
  cmd.setBinding(2, gbufDiffuse, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(3, gbufNormal,  Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(4, zbuffer,     Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPipeline(shaders.worldDecal);

  struct BoxPush {
    Vec3     originLwc;
    uint32_t baseIndex;
    };
  const Sampler linClamp = Sampler::bilinear(ClampMode::ClampToEdge);
  for(const auto& batch : batches) {
    const BoxPush push{scene.originLwc, batch.first};
    cmd.setPushData(push);
    cmd.setBinding(5, *batch.albedo, linClamp);
    cmd.setBinding(6, *batch.normal, linClamp);
    cmd.setBinding(7, *batch.orm,    linClamp);
    cmd.draw(nullptr, 0, 36, 0, batch.count);
    }

  // Pass 2: Composite DBuffer onto G-Buffer (respects hint-bit exclusions, writes integer normal + ORM).
  const bool hasOrm = gbufOrm!=nullptr && !gbufOrm->isEmpty();
  struct ApplyPush {
    uint32_t flags;
    };
  const ApplyPush applyPush{hasOrm ? ApplyFlagHasOrm : 0u};

  cmd.setDebugMarker("WorldDecals-Apply");
  cmd.setFramebuffer({{curOutDiff, Tempest::Discard, Tempest::Preserve},
                      {curOutNorm, Tempest::Discard, Tempest::Preserve},
                      {curOutOrm,  Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, gbufDiffuse, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(1, gbufNormal,  Sampler::nearest(ClampMode::ClampToEdge));
  if(hasOrm)
    cmd.setBinding(2, *gbufOrm, Sampler::nearest(ClampMode::ClampToEdge));
  else
    cmd.setBinding(2, Resources::fallbackBlack(), Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(3, zbuffer,       Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(4, curDbufColor,  Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(5, curDbufStain,  Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(6, curDbufOrm,    Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(7, curDbufNormal, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPushData(applyPush);
  cmd.setPipeline(shaders.worldDecalApply);
  cmd.draw(nullptr, 0, 3);
  }
