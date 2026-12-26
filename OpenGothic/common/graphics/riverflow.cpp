#include "riverflow.h"

#include <Tempest/Pixmap>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "asset/worldmesh.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "resources.h"
#include "physics/watervelocityfield.h"
#include "waterfalls.h"

namespace {

bool containsIcase(std::string_view haystack, std::string_view needle) {
  if(needle.empty() || haystack.size() < needle.size())
    return false;
  for(size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
    bool ok = true;
    for(size_t j = 0; j < needle.size(); ++j) {
      const unsigned char a = static_cast<unsigned char>(haystack[i + j]);
      const unsigned char b = static_cast<unsigned char>(needle[j]);
      if(std::toupper(a) != std::toupper(b)) {
        ok = false;
        break;
        }
      }
    if(ok)
      return true;
    }
  return false;
  }

float smoothstepf(float e0, float e1, float x) {
  const float t = std::clamp((x - e0) / std::max(e1 - e0, 1e-6f), 0.f, 1.f);
  return t * t * (3.f - 2.f * t);
  }

bool pointInTriXZ(float px, float pz, const float tx[3], const float tz[3], float& outU, float& outV, float& outW) {
  const float v0x = tx[1] - tx[0], v0z = tz[1] - tz[0];
  const float v1x = tx[2] - tx[0], v1z = tz[2] - tz[0];
  const float v2x = px    - tx[0], v2z = pz    - tz[0];
  const float denom = v0x * v1z - v1x * v0z;
  if(std::abs(denom) < 1e-6f)
    return false;
  const float inv = 1.f / denom;
  const float v = (v2x * v1z - v1x * v2z) * inv;
  const float w = (v0x * v2z - v2x * v0z) * inv;
  const float u = 1.f - v - w;
  // Tiny tolerance prevents cracks along shared triangle edges.
  constexpr float eps = -0.02f;
  if(u < eps || v < eps || w < eps)
    return false;
  outU = std::clamp(u, 0.f, 1.f);
  outV = std::clamp(v, 0.f, 1.f);
  outW = std::clamp(w, 0.f, 1.f);
  const float s = outU + outV + outW;
  if(s > 1e-6f) {
    outU /= s;
    outV /= s;
    outW /= s;
    }
  return true;
  }

} // namespace

namespace RiverFlow {

bool parseSwitch(std::string_view s, bool& out) {
  if(s=="0" || s=="off" || s=="false" || s=="no") {
    out = false;
    return true;
    }
  if(s=="1" || s=="on" || s=="true" || s=="yes") {
    out = true;
    return true;
    }
  return false;
  }

int envOverride() {
  const char* env = std::getenv("OPENGOTHIC_RIVER_FLOW");
  if(env==nullptr || env[0]=='\0')
    return -1;
  bool on = true;
  if(parseSwitch(env, on))
    return on ? 1 : 0;
  return -1;
  }

bool resolveEnabled(bool iniSetting, int benchOverride) {
  if(benchOverride>=0)
    return benchOverride!=0;
  const int env = envOverride();
  if(env>=0)
    return env!=0;
  return iniSetting;
  }

bool isOceanWater(std::string_view matName, std::string_view texName, uint8_t waveMode) {
  if(waveMode != 0u)
    return true;
  return containsIcase(matName, "OCEAN") || containsIcase(texName, "OCEAN");
  }

bool isStreamBed(std::string_view matName, std::string_view texName) {
  if(containsIcase(matName, "COLLISION"))
    return false;
  return containsIcase(matName, "SMALL_STREAM") || containsIcase(texName, "SMALL_STREAM") ||
         containsIcase(matName, "RIVERBED") || containsIcase(texName, "RIVERBED");
  }

uint8_t encodeVel(float vMs) {
  const float scaled = 128.f + std::clamp(vMs, -MaxFlowSpeedMs, MaxFlowSpeedMs) * (127.f / MaxFlowSpeedMs);
  return uint8_t(std::clamp(int(std::lround(scaled)), 1, 255));
  }

float decodeVel(uint8_t encoded) {
  return (float(int(encoded) - 128)) * (MaxFlowSpeedMs / 127.f);
  }

float cflNumber(float waveSpeedCms, float dtSec, float cellSizeCm) {
  if(cellSizeCm <= 1e-6f)
    return 0.f;
  return (waveSpeedCms * dtSec) / cellSizeCm;
  }

void snapFlowOrigin(float camX, float camZ, float& outOriginX, float& outOriginZ) {
  const float half = 0.5f * FlowExtentCm;
  outOriginX = std::floor((camX - half) / FlowCellSizeCm) * FlowCellSizeCm;
  outOriginZ = std::floor((camZ - half) / FlowCellSizeCm) * FlowCellSizeCm;
  }

void snapSimOrigin(float camX, float camZ, float& outOriginX, float& outOriginZ) {
  const float half = 0.5f * SimExtentCm;
  outOriginX = std::floor((camX - half) / SimCellSizeCm) * SimCellSizeCm;
  outOriginZ = std::floor((camZ - half) / SimCellSizeCm) * SimCellSizeCm;
  }

bool isActorInWaterBand(float actorY, float waterY) {
  if(waterY <= EmptyWaterY + 100.f)
    return false;
  // Feet on river bed up to 1.9 m deep, or stepping into shallow water up to 35 cm above surface.
  // Rejects actors walking on bridges >= 1 m above the river.
  return (actorY >= waterY - 190.f) && (actorY <= waterY + 35.f);
  }

Tri makeWaterTri(const Tempest::Vec3& a, const Tempest::Vec3& b, const Tempest::Vec3& c,
                 const Tempest::Vec2& uvA, const Tempest::Vec2& uvB, const Tempest::Vec2& uvC,
                 const Tempest::Vec2& aniDir, bool isOcean, bool isWaterfall) {
  Tri t;
  t.x[0] = a.x; t.y[0] = a.y; t.z[0] = a.z;
  t.x[1] = b.x; t.y[1] = b.y; t.z[1] = b.z;
  t.x[2] = c.x; t.y[2] = c.y; t.z[2] = c.z;
  t.minX = std::min({a.x, b.x, c.x}); t.maxX = std::max({a.x, b.x, c.x});
  t.minY = std::min({a.y, b.y, c.y}); t.maxY = std::max({a.y, b.y, c.y});
  t.minZ = std::min({a.z, b.z, c.z}); t.maxZ = std::max({a.z, b.z, c.z});
  t.isOcean     = isOcean;
  t.isWaterfall = isWaterfall;

  if(isOcean)
    return t;

  Tempest::Vec3 n = Tempest::Vec3::crossProduct(b - a, c - a);
  const float len = n.length();
  if(len < 1e-4f)
    return t;
  n /= len;
  if(n.y < 0.f)
    n = -n;

  // For y(x,z) sloping down along +d, upward normal is proportional to (+d, 1),
  // so (n.x, n.z) points strictly downhill in XZ.
  const float horiz = std::hypot(n.x, n.z);
  const float slope = horiz / std::max(n.y, 0.18f);

  float vx = 0.f;
  float vz = 0.f;
  if(horiz > 0.008f) {
    const float invH = 1.f / horiz;
    // Calibrated to real Khorinis mountain river slopes (3.6% median -> ~1.2 m/s, 10-33% rapids -> 2.5-4.6 m/s).
    const float speedSlope = std::clamp(6.20f * std::sqrt(std::max(slope - 0.004f, 0.f)) + 3.20f * slope, 0.f, 4.8f);
    vx = n.x * invH * speedSlope;
    vz = n.z * invH * speedSlope;
    }

  // Optional authored UV scroll (e.g. Old World / Jharkendar streams) when geometry is nearly flat.
  const float aniLen = std::hypot(aniDir.x, aniDir.y);
  if(aniLen > 1e-6f && slope < 0.08f) {
    const float du1 = uvB.x - uvA.x, dv1 = uvB.y - uvA.y;
    const float du2 = uvC.x - uvA.x, dv2 = uvC.y - uvA.y;
    const float det = du1 * dv2 - du2 * dv1;
    if(std::abs(det) > 1e-5f) {
      const float invDet = 1.f / det;
      const Tempest::Vec3 e1 = b - a;
      const Tempest::Vec3 e2 = c - a;
      const Tempest::Vec3 dPdU = (e1 * dv2 - e2 * dv1) * invDet;
      const Tempest::Vec3 dPdV = (e2 * du1 - e1 * du2) * invDet;
      // Negative aniDir shifts texture coordinates opposite to apparent visual motion.
      const float ax = -(dPdU.x * aniDir.x + dPdV.x * aniDir.y);
      const float az = -(dPdU.z * aniDir.x + dPdV.z * aniDir.y);
      const float aLen = std::hypot(ax, az);
      if(aLen > 1e-4f) {
        const float uvSpeed = 1.15f;
        const float blend   = 1.f - smoothstepf(0.02f, 0.08f, slope);
        vx = vx * (1.f - blend) + (ax / aLen) * uvSpeed * blend;
        vz = vz * (1.f - blend) + (az / aLen) * uvSpeed * blend;
        }
      }
    }

  t.flowVx = vx;
  t.flowVz = vz;
  // Calibrated to Khorinis mountain rivers (3.5-4.5% gradient -> subtle rapids ribbons, >12% -> whitewater chutes).
  t.rapids = isWaterfall ? 1.0f : smoothstepf(0.025f, 0.20f, slope);
  return t;
  }

bool rasterizeFlowField(const std::vector<Tri>& waterTris,
                        const std::vector<ObstacleTri>& obstacleTris,
                        float originX, float originZ,
                        std::vector<uint8_t>& outRgba8,
                        std::vector<float>& outWaterY,
                        const WaterVelocityField* currents) {
  constexpr size_t N = size_t(FlowGridSize) * size_t(FlowGridSize);
  outRgba8.assign(N * 4u, 0u);
  outWaterY.assign(N, EmptyWaterY);

  std::vector<uint8_t> waterMask(N, 0u);
  std::vector<uint8_t> oceanMask(N, 0u);
  std::vector<uint8_t> obstacleMask(N, 0u);
  std::vector<float>   srcVx(N, 0.f);
  std::vector<float>   srcVz(N, 0.f);
  std::vector<float>   srcWeight(N, 0.f);
  std::vector<float>   rapids(N, 0.f);

  const float maxX = originX + FlowExtentCm;
  const float maxZ = originZ + FlowExtentCm;
  bool hasAny = false;

  // 1. Rasterize WATER triangles onto 128x128 0.75 m grid.
  for(const auto& t : waterTris) {
    if(t.maxX < originX || t.minX > maxX || t.maxZ < originZ || t.minZ > maxZ)
      continue;
    const int ix0 = std::max(0,               int(std::floor((t.minX - originX) / FlowCellSizeCm)));
    const int ix1 = std::min(FlowGridSize - 1, int(std::floor((t.maxX - originX) / FlowCellSizeCm)));
    const int iz0 = std::max(0,               int(std::floor((t.minZ - originZ) / FlowCellSizeCm)));
    const int iz1 = std::min(FlowGridSize - 1, int(std::floor((t.maxZ - originZ) / FlowCellSizeCm)));

    for(int iz = iz0; iz <= iz1; ++iz) {
      const float pz = originZ + (float(iz) + 0.5f) * FlowCellSizeCm;
      for(int ix = ix0; ix <= ix1; ++ix) {
        const float px = originX + (float(ix) + 0.5f) * FlowCellSizeCm;
        float u = 0.f, v = 0.f, w = 0.f;
        if(!pointInTriXZ(px, pz, t.x, t.z, u, v, w))
          continue;
        const size_t idx = size_t(iz) * size_t(FlowGridSize) + size_t(ix);
        const float wy = u * t.y[0] + v * t.y[1] + w * t.y[2];
        if(waterMask[idx] == 0u || wy > outWaterY[idx])
          outWaterY[idx] = wy;
        waterMask[idx] = 1u;
        hasAny = true;

        if(t.isOcean) {
          oceanMask[idx] = 1u;
          continue;
          }
        const float spd = std::hypot(t.flowVx, t.flowVz);
        if(spd > 0.02f) {
          const float wt = t.isWaterfall ? 2.5f : 1.0f;
          srcVx[idx]     += t.flowVx * wt;
          srcVz[idx]     += t.flowVz * wt;
          srcWeight[idx] += wt;
          }
        rapids[idx] = std::max(rapids[idx], t.rapids);
        }
      }
    }

  if(!hasAny) {
    for(size_t i = 0; i < N; ++i) {
      outRgba8[i * 4u + 0u] = 128u;
      outRgba8[i * 4u + 1u] = 128u;
      outRgba8[i * 4u + 2u] = 0u;
      outRgba8[i * 4u + 3u] = 0u;
      }
    return false;
    }

  // Normalize accumulated source flow velocities.
  std::vector<float> curVx(N, 0.f);
  std::vector<float> curVz(N, 0.f);
  for(size_t i = 0; i < N; ++i) {
    if(currents && waterMask[i] && !oceanMask[i]) {
      const auto v=currents->surfaceCurrent({originX+(float(i%FlowGridSize)+.5f)*FlowCellSizeCm,
                                             outWaterY[i],
                                             originZ+(float(i/FlowGridSize)+.5f)*FlowCellSizeCm});
      if(v.x*v.x+v.z*v.z>1e-4f) {
        srcVx[i]=v.x;
        srcVz[i]=v.z;
        srcWeight[i]=1.f;
        }
      }
    if(srcWeight[i] > 0.f && oceanMask[i] == 0u) {
      srcVx[i] /= srcWeight[i];
      srcVz[i] /= srcWeight[i];
      curVx[i]  = srcVx[i];
      curVz[i]  = srcVz[i];
      }
    }

  // 2. Rasterize protruding boulders, bridge piers & rock banks into obstacleMask.
  for(const auto& o : obstacleTris) {
    if(o.maxX < originX || o.minX > maxX || o.maxZ < originZ || o.minZ > maxZ)
      continue;
    const int ix0 = std::max(0,               int(std::floor((o.minX - originX) / FlowCellSizeCm)));
    const int ix1 = std::min(FlowGridSize - 1, int(std::floor((o.maxX - originX) / FlowCellSizeCm)));
    const int iz0 = std::max(0,               int(std::floor((o.minZ - originZ) / FlowCellSizeCm)));
    const int iz1 = std::min(FlowGridSize - 1, int(std::floor((o.maxZ - originZ) / FlowCellSizeCm)));
    for(int iz = iz0; iz <= iz1; ++iz) {
      const float pz = originZ + (float(iz) + 0.5f) * FlowCellSizeCm;
      for(int ix = ix0; ix <= ix1; ++ix) {
        const size_t idx = size_t(iz) * size_t(FlowGridSize) + size_t(ix);
        if(waterMask[idx] == 0u)
          continue;
        const float px = originX + (float(ix) + 0.5f) * FlowCellSizeCm;
        float u = 0.f, v = 0.f, w = 0.f;
        if(!pointInTriXZ(px, pz, o.x, o.z, u, v, w))
          continue;
        const float oy = u * o.y[0] + v * o.y[1] + w * o.y[2];
        const float wy = outWaterY[idx];
        // Rock/bank protruding clearly above water surface (+35 cm, below bridge decks +240 cm).
        if(oy > wy + 35.f && oy < wy + 240.f)
          obstacleMask[idx] = 1u;
        }
      }
    }

  // Prevent narrow mountain gullies (1.5-2.5 m wide) from self-blocking when steep bank triangles overhang
  // every water texel: only clear obstacle cells that border dry land (waterMask==0) and leave no clear water
  // channel neighbor, while preserving protruding boulders surrounded by river water.
  {
    std::vector<uint8_t> cleanObs = obstacleMask;
    for(int iz = 1; iz < FlowGridSize - 1; ++iz) {
      for(int ix = 1; ix < FlowGridSize - 1; ++ix) {
        const size_t idx = size_t(iz) * size_t(FlowGridSize) + size_t(ix);
        if(obstacleMask[idx] == 0u)
          continue;
        bool hasClearWaterNbr = false;
        bool hasDryLandNbr    = false;
        const size_t nbrs[4] = {
          idx - 1u, idx + 1u,
          idx - size_t(FlowGridSize), idx + size_t(FlowGridSize)
          };
        for(size_t nb : nbrs) {
          if(waterMask[nb] == 0u)
            hasDryLandNbr = true;
          else if(obstacleMask[nb] == 0u)
            hasClearWaterNbr = true;
          }
        if(!hasClearWaterNbr && hasDryLandNbr && srcWeight[idx] > 0.f)
          cleanObs[idx] = 0u;
        }
      }
    obstacleMask.swap(cleanObs);
  }

  // 3. Compute open-water distance field [0..1] (0 on land/boulder, 1 at >= 3 m from solid).
  std::vector<float> openWater(N, 0.f);
  for(size_t i = 0; i < N; ++i)
    openWater[i] = (waterMask[i] != 0u && obstacleMask[i] == 0u) ? 1.f : 0.f;

  // 3-step distance-like erosion from banks/boulders.
  std::vector<float> distSteps(N, 0.f);
  for(size_t i = 0; i < N; ++i)
    distSteps[i] = openWater[i] > 0.5f ? 3.f : 0.f;

  for(int pass = 0; pass < 3; ++pass) {
    std::vector<float> next = distSteps;
    for(int iz = 1; iz < FlowGridSize - 1; ++iz) {
      for(int ix = 1; ix < FlowGridSize - 1; ++ix) {
        const size_t idx = size_t(iz) * size_t(FlowGridSize) + size_t(ix);
        if(openWater[idx] < 0.5f)
          continue;
        const float m = std::min({
          distSteps[idx - 1u],
          distSteps[idx + 1u],
          distSteps[idx - size_t(FlowGridSize)],
          distSteps[idx + size_t(FlowGridSize)]
          });
        next[idx] = std::min(distSteps[idx], m + 1.f);
        }
      }
    distSteps.swap(next);
    }
  for(size_t i = 0; i < N; ++i)
    openWater[i] = (openWater[i] > 0.5f) ? std::clamp(distSteps[i] / 3.f, 0.18f, 1.f) : 0.f;

  // 4. Flow diffusion + tangential deflection around banks and protruding rocks (10 iterations).
  std::vector<float> nextVx(N, 0.f);
  std::vector<float> nextVz(N, 0.f);
  for(int iter = 0; iter < 10; ++iter) {
    for(int iz = 1; iz < FlowGridSize - 1; ++iz) {
      for(int ix = 1; ix < FlowGridSize - 1; ++ix) {
        const size_t idx = size_t(iz) * size_t(FlowGridSize) + size_t(ix);
        if(openWater[idx] < 0.05f || oceanMask[idx] != 0u) {
          nextVx[idx] = 0.f;
          nextVz[idx] = 0.f;
          continue;
          }
        float sumX = curVx[idx] * 2.f;
        float sumZ = curVz[idx] * 2.f;
        float wSum = 2.f;
        const size_t nbrs[4] = {
          idx - 1u,
          idx + 1u,
          idx - size_t(FlowGridSize),
          idx + size_t(FlowGridSize)
          };
        for(size_t nb : nbrs) {
          if(openWater[nb] >= 0.05f && oceanMask[nb] == 0u) {
            sumX += curVx[nb];
            sumZ += curVz[nb];
            wSum += 1.f;
            }
          }
        float vx = sumX / wSum;
        float vz = sumZ / wSum;

        if(srcWeight[idx] > 0.f) {
          // Sloped river cell: anchor towards physical gravity flow.
          vx = vx * 0.45f + srcVx[idx] * 0.55f;
          vz = vz * 0.45f + srcVz[idx] * 0.55f;
          } else {
          // Flat pool connected to rapids/waterfall: gently decay downstream jet.
          vx *= 0.93f;
          vz *= 0.93f;
          }

        // Deflect flow tangentially around nearby solid banks & boulders.
        if(openWater[idx] < 0.95f) {
          const float gx = openWater[idx + 1u] - openWater[idx - 1u];
          const float gz = openWater[idx + size_t(FlowGridSize)] - openWater[idx - size_t(FlowGridSize)];
          const float gLen = std::hypot(gx, gz);
          if(gLen > 0.05f) {
            const float nx = gx / gLen; // points from obstacle into open water
            const float nz = gz / gLen;
            const float vn = vx * nx + vz * nz;
            if(vn < 0.f) {
              // Remove normal component directed into rock & speed up tangential bypass slightly.
              vx = (vx - nx * vn) * 1.12f;
              vz = (vz - nz * vn) * 1.12f;
              if(iter == 9 && (-vn) > 0.30f)
                rapids[idx] = std::min(1.f, rapids[idx] + std::clamp((-vn) * 0.45f, 0.f, 0.60f));
              }
            }
          }

        const float spd = std::hypot(vx, vz);
        if(spd > MaxFlowSpeedMs) {
          const float s = MaxFlowSpeedMs / spd;
          vx *= s;
          vz *= s;
          }
        nextVx[idx] = vx;
        nextVz[idx] = vz;
        }
      }
    curVx.swap(nextVx);
    curVz.swap(nextVz);
    }

  // 5. Pack RGBA8: R=vx, G=vz, B=rapids, A=openWater.
  for(size_t i = 0; i < N; ++i) {
    outRgba8[i * 4u + 0u] = encodeVel(curVx[i]);
    outRgba8[i * 4u + 1u] = encodeVel(curVz[i]);
    outRgba8[i * 4u + 2u] = uint8_t(std::clamp(int(std::lround(rapids[i] * 255.f)), 0, 255));
    outRgba8[i * 4u + 3u] = uint8_t(std::clamp(int(std::lround(openWater[i] * 255.f)), 0, 255));
    }

  return true;
  }

} // namespace RiverFlow

RiverSystem::~RiverSystem() = default;

uint64_t RiverSystem::chunkKey(ChunkId id) {
  return (uint64_t(uint32_t(id.x)) << 32u) | uint64_t(uint32_t(id.z));
  }

void RiverSystem::addChunk(ChunkId id, const asset::WorldMesh& mesh) {
  using namespace RiverFlow;
  const auto& p = mesh.polygons;

  enum class MatKind : uint8_t { Other, Water, StreamBed, Waterfall };
  std::vector<MatKind> matKind(mesh.materials.size(), MatKind::Other);
  std::vector<bool>    matOcean(mesh.materials.size(), false);
  bool anyWater = false;

  for(size_t i = 0; i < mesh.materials.size(); ++i) {
    const auto& mat = mesh.materials[i];
    if(Waterfalls::classify(mat.name, mat.texture) == Waterfalls::Kind::Body) {
      matKind[i] = MatKind::Waterfall;
      anyWater   = true;
      }
    else if(mat.group == asset::MaterialGroup::WATER) {
      matKind[i]  = MatKind::Water;
      matOcean[i] = isOceanWater(mat.name, mat.texture, uint8_t(mat.wave_mode));
      anyWater    = true;
      }
    // Note: solid stream-bed banks (NW_NATURE_SMALL_STREAM_01) are shaded directly in GBuffer via BK2_STREAM_BED;
    // keeping them out of the WATER flow-field mesh prevents V-shaped opposing bank normals from cancelling
    // longitudinal river flow along the creek centerline.
    }

  ChunkData data;
  if(anyWater) {
    float wMinX =  1e9f, wMaxX = -1e9f;
    float wMinY =  1e9f, wMaxY = -1e9f;
    float wMinZ =  1e9f, wMaxZ = -1e9f;

    for(size_t i = 0; i < p.material_indices.size(); ++i) {
      const uint32_t m = p.material_indices[i];
      if(m >= matKind.size() || matKind[m] == MatKind::Other)
        continue;
      if(i < p.flags.size()) {
        const auto& f = p.flags[i];
        if(f.is_portal!=0 || f.is_sector!=0 || f.is_lod!=0 || f.is_ghost_occluder!=0)
          continue;
        }
      const auto& v0 = mesh.vertices[p.vertex_indices[i * 3u + 0u]];
      const auto& v1 = mesh.vertices[p.vertex_indices[i * 3u + 1u]];
      const auto& v2 = mesh.vertices[p.vertex_indices[i * 3u + 2u]];
      const Tempest::Vec3 a(v0.x, v0.y, v0.z);
      const Tempest::Vec3 b(v1.x, v1.y, v1.z);
      const Tempest::Vec3 c(v2.x, v2.y, v2.z);

      Tempest::Vec2 uvA, uvB, uvC;
      if(i * 3u + 2u < p.feature_indices.size()) {
        const uint32_t f0 = p.feature_indices[i * 3u + 0u];
        const uint32_t f1 = p.feature_indices[i * 3u + 1u];
        const uint32_t f2 = p.feature_indices[i * 3u + 2u];
        if(f0 < mesh.features.size() && f1 < mesh.features.size() && f2 < mesh.features.size()) {
          uvA = Tempest::Vec2(mesh.features[f0].texture.x, mesh.features[f0].texture.y);
          uvB = Tempest::Vec2(mesh.features[f1].texture.x, mesh.features[f1].texture.y);
          uvC = Tempest::Vec2(mesh.features[f2].texture.x, mesh.features[f2].texture.y);
          }
        }

      const auto& mat = mesh.materials[m];
      const Tempest::Vec2 ani(mat.texture_anim_map_dir.x, mat.texture_anim_map_dir.y);
      const bool isWf = (matKind[m] == MatKind::Waterfall);
      const Tri t = makeWaterTri(a, b, c, uvA, uvB, uvC, ani, matOcean[m], isWf);
      wMinX = std::min(wMinX, t.minX); wMaxX = std::max(wMaxX, t.maxX);
      wMinY = std::min(wMinY, t.minY); wMaxY = std::max(wMaxY, t.maxY);
      wMinZ = std::min(wMinZ, t.minZ); wMaxZ = std::max(wMaxZ, t.maxZ);
      data.water.push_back(t);
      }

    // Collect protruding solid obstacles (rocks, bridge piers, steep banks) intersecting the water Y band.
    if(!data.water.empty()) {
      for(size_t i = 0; i < p.material_indices.size(); ++i) {
        const uint32_t m = p.material_indices[i];
        if(m >= matKind.size() || matKind[m] != MatKind::Other)
          continue;
        if(i < p.flags.size()) {
          const auto& f = p.flags[i];
          if(f.is_portal!=0 || f.is_sector!=0 || f.is_lod!=0 || f.is_ghost_occluder!=0)
            continue;
          }
        const auto& v0 = mesh.vertices[p.vertex_indices[i * 3u + 0u]];
        const auto& v1 = mesh.vertices[p.vertex_indices[i * 3u + 1u]];
        const auto& v2 = mesh.vertices[p.vertex_indices[i * 3u + 2u]];
        const float minX = std::min({v0.x, v1.x, v2.x}), maxX = std::max({v0.x, v1.x, v2.x});
        const float minZ = std::min({v0.z, v1.z, v2.z}), maxZ = std::max({v0.z, v1.z, v2.z});
        if(maxX < wMinX || minX > wMaxX || maxZ < wMinZ || minZ > wMaxZ)
          continue;
        const float minY = std::min({v0.y, v1.y, v2.y}), maxY = std::max({v0.y, v1.y, v2.y});
        if(maxY < wMinY + 10.f || minY > wMaxY + 240.f)
          continue;
        ObstacleTri o;
        o.x[0] = v0.x; o.y[0] = v0.y; o.z[0] = v0.z;
        o.x[1] = v1.x; o.y[1] = v1.y; o.z[1] = v1.z;
        o.x[2] = v2.x; o.y[2] = v2.y; o.z[2] = v2.z;
        o.minX = minX; o.maxX = maxX;
        o.minY = minY; o.maxY = maxY;
        o.minZ = minZ; o.maxZ = maxZ;
        data.obstacles.push_back(o);
        }
      }
    }

  std::lock_guard<std::mutex> guard(sync);
  const uint64_t k = chunkKey(id);
  if(data.water.empty()) {
    if(chunkData.erase(k) > 0)
      ++dataEpoch;
    } else {
    chunkData[k] = std::move(data);
    ++dataEpoch;
    }
  }

void RiverSystem::dropChunk(ChunkId id) {
  std::lock_guard<std::mutex> guard(sync);
  if(chunkData.erase(chunkKey(id)) > 0)
    ++dataEpoch;
  }

void RiverSystem::addPackedMesh(const PackedMesh& mesh) {
  using namespace RiverFlow;
  std::vector<Tri> tris;
  for(const auto& sm : mesh.subMeshes) {
    const bool isWf     = Waterfalls::classify(sm.material.name, sm.material.texture) == Waterfalls::Kind::Body;
    const bool isWater  = (sm.material.group == asset::MaterialGroup::WATER);
    if(!isWf && !isWater)
      continue;
    const bool isOcean = isWater && !isWf &&
                         isOceanWater(sm.material.name, sm.material.texture, uint8_t(sm.material.wave_mode));
    const Tempest::Vec2 ani(sm.material.texture_anim_map_dir.x, sm.material.texture_anim_map_dir.y);
    const size_t begin = sm.iboOffset;
    const size_t end   = std::min(begin + sm.iboLength, mesh.indices.size());
    for(size_t i = begin; i + 2u < end; i += 3u) {
      const uint32_t i0 = mesh.indices[i + 0u];
      const uint32_t i1 = mesh.indices[i + 1u];
      const uint32_t i2 = mesh.indices[i + 2u];
      if(i0 >= mesh.vertices.size() || i1 >= mesh.vertices.size() || i2 >= mesh.vertices.size())
        continue;
      const auto& v0 = mesh.vertices[i0];
      const auto& v1 = mesh.vertices[i1];
      const auto& v2 = mesh.vertices[i2];
      const Tempest::Vec3 a(v0.pos[0], v0.pos[1], v0.pos[2]);
      const Tempest::Vec3 b(v1.pos[0], v1.pos[1], v1.pos[2]);
      const Tempest::Vec3 c(v2.pos[0], v2.pos[1], v2.pos[2]);
      const Tempest::Vec2 uvA(v0.uv[0], v0.uv[1]);
      const Tempest::Vec2 uvB(v1.uv[0], v1.uv[1]);
      const Tempest::Vec2 uvC(v2.uv[0], v2.uv[1]);
      tris.push_back(makeWaterTri(a, b, c, uvA, uvB, uvC, ani, isOcean, isWf));
      }
    }

  if(tris.empty())
    return;
  std::lock_guard<std::mutex> guard(sync);
  staticData.water.insert(staticData.water.end(), tris.begin(), tris.end());
  ++dataEpoch;
  }

void RiverSystem::clear() {
  std::lock_guard<std::mutex> guard(sync);
  chunkData.clear();
  staticData.water.clear();
  staticData.obstacles.clear();
  ++dataEpoch;
  }

void RiverSystem::setActors(const RiverFlow::ActorInput* actors, size_t count) {
  pendingActors.clear();
  if(actors == nullptr || count == 0)
    return;
  const size_t n = std::min(count, size_t(RiverFlow::MaxActors));
  pendingActors.assign(actors, actors + n);
  }

void RiverSystem::setPlunges(const Tempest::Vec4* plungePosRad, const Tempest::Vec4* plungeDirWeight) {
  for(uint32_t i = 0; i < RiverFlow::MaxPlunges; ++i) {
    pendingPlungePos[i] = (plungePosRad != nullptr)    ? plungePosRad[i]    : Tempest::Vec4{};
    pendingPlungeDir[i] = (plungeDirWeight != nullptr) ? plungeDirWeight[i] : Tempest::Vec4{};
    }
  }

float RiverSystem::sampleWaterY(float worldX, float worldZ) const {
  if(!curFlow.active || waterYGrid.size() != size_t(RiverFlow::FlowGridSize) * size_t(RiverFlow::FlowGridSize))
    return RiverFlow::EmptyWaterY;
  const int ix = int(std::floor((worldX - curFlow.originX) / RiverFlow::FlowCellSizeCm));
  const int iz = int(std::floor((worldZ - curFlow.originZ) / RiverFlow::FlowCellSizeCm));
  if(ix < 0 || ix >= RiverFlow::FlowGridSize || iz < 0 || iz >= RiverFlow::FlowGridSize)
    return RiverFlow::EmptyWaterY;
  return waterYGrid[size_t(iz) * size_t(RiverFlow::FlowGridSize) + size_t(ix)];
  }

void RiverSystem::ensureSimResources() {
  if(!simImg[0].isEmpty() && !simImg[1].isEmpty() && !actorSsbo.isEmpty())
    return;
  auto& device = Resources::device();
  simImg[0] = device.image2d(Tempest::TextureFormat::RGBA16F,
                             uint32_t(RiverFlow::SimGridSize), uint32_t(RiverFlow::SimGridSize));
  simImg[1] = device.image2d(Tempest::TextureFormat::RGBA16F,
                             uint32_t(RiverFlow::SimGridSize), uint32_t(RiverFlow::SimGridSize));
  actorSsbo = device.ssbo(Tempest::BufferHeap::Upload, gpuActors.data(),
                          gpuActors.size() * sizeof(RiverFlow::ActorGpu));
  simCur = 0;
  simHasOrigin = false;
  curSim.pendingReset = true;
  }

void RiverSystem::releaseSimResources() {
  if(!simImg[0].isEmpty())
    Resources::recycle(std::move(simImg[0]));
  if(!simImg[1].isEmpty())
    Resources::recycle(std::move(simImg[1]));
  if(!actorSsbo.isEmpty())
    Resources::recycle(std::move(actorSsbo));
  simCur = 0;
  simHasOrigin = false;
  curSim.active = false;
  curSim.actorCount = 0;
  curSim.pendingReset = false;
  curSim.pendingShiftX = 0;
  curSim.pendingShiftZ = 0;
  }

void RiverSystem::flipSimBuffer() {
  simCur ^= 1u;
  }

void RiverSystem::consumeSimStepFlags() {
  curSim.pendingReset  = false;
  curSim.pendingShiftX = 0;
  curSim.pendingShiftZ = 0;
  }

void RiverSystem::update(const Tempest::Vec3& camPos, uint64_t tickCount, bool enabled) {
  using namespace RiverFlow;
  if(!enabled || Resources::isHeadless()) {
    curFlow.active = false;
    hasBuilt       = false;
    releaseSimResources();
    lastTick = tickCount;
    return;
    }

  uint64_t curEpoch = 0;
  bool     hasAnyRegistered = false;
  {
    std::lock_guard<std::mutex> guard(sync);
    curEpoch = dataEpoch;
    hasAnyRegistered = !staticData.water.empty() || !chunkData.empty();
  }

  if(!hasAnyRegistered) {
    curFlow.active = false;
    releaseSimResources();
    builtEpoch = curEpoch;
    hasBuilt   = false;
    lastTick   = tickCount;
    return;
    }

  // 1. Update LOD 1 128x128 flow field when camera moved >= 9 m or chunks changed.
  const float dx = camPos.x - lastFlowCamX;
  const float dz = camPos.z - lastFlowCamZ;
  const bool moved = !hasBuilt || (dx * dx + dz * dz >= FlowRecenterCm * FlowRecenterCm);
  const bool ready=pending.valid() && pending.wait_for(std::chrono::seconds(0))==std::future_status::ready;
  if(ready || (!pending.valid() && (moved || builtEpoch!=curEpoch))) {
    const bool completed=pending.valid();
    FlowMap result;
    if(completed)
      result=pending.get();
    float ox = 0.f, oz = 0.f;
    snapFlowOrigin(camPos.x, camPos.z, ox, oz);
    // Accept a finished tile within its normal recenter radius while moving.
    if(completed && std::hypot(ox-result.ox,oz-result.oz)<FlowRecenterCm) {
      ox=result.ox;
      oz=result.oz;
      }

    std::vector<Tri>         localWater;
    std::vector<ObstacleTri> localObs;
    // The worker already owns the exact clipped geometry for this tile.
    // Recollect only if streaming changed the inputs or the camera left it.
    const bool current=completed && result.epoch==curEpoch && result.ox==ox && result.oz==oz;
    if(!current) {
      std::lock_guard<std::mutex> guard(sync);
      const float maxX = ox + FlowExtentCm;
      const float maxZ = oz + FlowExtentCm;
      auto collect = [&](const ChunkData& src) {
        for(const auto& t : src.water) {
          if(t.maxX < ox || t.minX > maxX || t.maxZ < oz || t.minZ > maxZ)
            continue;
          localWater.push_back(t);
          }
        for(const auto& o : src.obstacles) {
          if(o.maxX < ox || o.minX > maxX || o.maxZ < oz || o.minZ > maxZ)
            continue;
          localObs.push_back(o);
          }
        };
      collect(staticData);
      for(const auto& kv : chunkData)
        collect(kv.second);
      curEpoch = dataEpoch;
    }

    auto matches=[&](const FlowMap& map) {
      return map.ox==ox && map.oz==oz && map.geometry.water==localWater && map.geometry.obstacles==localObs;
      };
    const bool reuse=!current && hasBuilt && matches(built);
    if(!current && !localWater.empty() && !reuse && !matches(result)) {
      FlowMap next;
      next.epoch=curEpoch;
      next.ox=ox;
      next.oz=oz;
      next.geometry.water=std::move(localWater);
      next.geometry.obstacles=std::move(localObs);
      pending=std::async(std::launch::async,[map=std::move(next),field=currents]() mutable {
        map.active=rasterizeFlowField(map.geometry.water,map.geometry.obstacles,map.ox,map.oz,map.pixels,map.heights,field.get());
        return std::move(map);
        });
      } else {
      lastFlowCamX = ox + FlowExtentCm * 0.5f;
      lastFlowCamZ = oz + FlowExtentCm * 0.5f;
      builtEpoch   = curEpoch;
      hasBuilt     = true;
      if(!reuse) {
        built=(!current && localWater.empty()) ? FlowMap{} : std::move(result);
        curFlow.active=false;
        waterYGrid=std::move(built.heights);
        if(built.active) {
          Tempest::Pixmap pm(uint32_t(FlowGridSize),uint32_t(FlowGridSize),Tempest::TextureFormat::RGBA8);
          std::memcpy(pm.data(),built.pixels.data(),built.pixels.size());
          const uint32_t nextSlot=(flowTexSlot+1u)%3u;
          flowTexRing[nextSlot]=Resources::device().texture(pm,false);
          flowTexSlot=nextSlot;
          curFlow.active=!flowTexRing[flowTexSlot].isEmpty();
          curFlow.originX=ox;
          curFlow.originZ=oz;
          curFlow.invExtent=1.f/FlowExtentCm;
          }
        }
      }
    }

  // 2. Check whether any water exists within 40 m of the camera (0 ms / 0 B VRAM away from water).
  bool nearWater = false;
  if(curFlow.active && waterYGrid.size() == size_t(FlowGridSize) * size_t(FlowGridSize)) {
    const int radCells = int(std::ceil(SimActiveRadiusCm / FlowCellSizeCm));
    const int cx = int(std::floor((camPos.x - curFlow.originX) / FlowCellSizeCm));
    const int cz = int(std::floor((camPos.z - curFlow.originZ) / FlowCellSizeCm));
    const int x0 = std::max(0, cx - radCells);
    const int x1 = std::min(FlowGridSize - 1, cx + radCells);
    const int z0 = std::max(0, cz - radCells);
    const int z1 = std::min(FlowGridSize - 1, cz + radCells);
    for(int iz = z0; iz <= z1 && !nearWater; ++iz) {
      for(int ix = x0; ix <= x1; ++ix) {
        if(waterYGrid[size_t(iz) * size_t(FlowGridSize) + size_t(ix)] > EmptyWaterY + 100.f) {
          nearWater = true;
          break;
          }
        }
      }
    }

  if(!nearWater) {
    releaseSimResources();
    lastTick = tickCount;
    return;
    }

  // 3. Activate/update LOD 0 256x256 world-snapped clipmap around the player/camera.
  ensureSimResources();

  float simOx = 0.f, simOz = 0.f;
  snapSimOrigin(camPos.x, camPos.z, simOx, simOz);
  if(!simHasOrigin) {
    simPrevOriginX       = simOx;
    simPrevOriginZ       = simOz;
    simHasOrigin         = true;
    curSim.pendingReset  = true;
    curSim.pendingShiftX = 0;
    curSim.pendingShiftZ = 0;
    } else {
    const int32_t sx = int32_t(std::lround((simOx - simPrevOriginX) / SimCellSizeCm));
    const int32_t sz = int32_t(std::lround((simOz - simPrevOriginZ) / SimCellSizeCm));
    if(std::abs(sx) >= SimGridSize / 2 || std::abs(sz) >= SimGridSize / 2) {
      curSim.pendingReset  = true;
      curSim.pendingShiftX = 0;
      curSim.pendingShiftZ = 0;
      } else {
      curSim.pendingShiftX += sx;
      curSim.pendingShiftZ += sz;
      }
    simPrevOriginX = simOx;
    simPrevOriginZ = simOz;
    }

  curSim.originX   = simOx;
  curSim.originZ   = simOz;
  curSim.invExtent = 1.f / SimExtentCm;
  curSim.active    = true;

  // 4. Update live water-wading actor impulses (Hero + nearby NPCs).
  const float dtSec = (lastTick > 0u && tickCount > lastTick)
                        ? std::clamp(float(tickCount - lastTick) * 0.001f, 0.001f, 0.1f)
                        : 0.016f;
  lastTick = tickCount;
  ++actorFrame;

  uint32_t outCount = 0u;
  for(const auto& a : pendingActors) {
    if(outCount >= MaxActors)
      break;
    const float wy = sampleWaterY(a.pos.x, a.pos.z);
    const bool  inWater = isActorInWaterBand(a.pos.y, wy);

    auto& prev = prevActors[a.id];
    float vx = 0.f, vz = 0.f, spd = 0.f, splash = 0.f;
    if(prev.lastSeenFrame + 1u == actorFrame) {
      vx = (a.pos.x - prev.pos.x) / dtSec;
      vz = (a.pos.z - prev.pos.z) / dtSec;
      spd = std::hypot(vx, vz);
      // Reject teleports (> 15 m/s) from creating a giant tsunami spike.
      if(spd > 1500.f) {
        vx = vz = spd = 0.f;
        }
      // Entry splash when an actor steps or jumps into water from dry ground/air.
      if(inWater && !prev.inWater)
        splash = 1.0f;
      }
    prev.pos           = a.pos;
    prev.inWater       = inWater;
    prev.lastSeenFrame = actorFrame;

    if(!inWater)
      continue;

    auto& dst = gpuActors[outCount++];
    dst.posX     = a.pos.x;
    dst.posZ     = a.pos.z;
    dst.radiusCm = std::clamp(a.radiusCm, 20.f, 120.f);
    dst.splash   = splash;
    dst.velX     = vx;
    dst.velZ     = vz;
    dst.speedCms = spd;
    dst.active   = 1.f;
    }

  // Prune stale actor entries occasionally.
  if((actorFrame & 63u) == 0u && prevActors.size() > 64u) {
    for(auto it = prevActors.begin(); it != prevActors.end(); ) {
      if(actorFrame - it->second.lastSeenFrame > 120u)
        it = prevActors.erase(it);
      else
        ++it;
      }
    }

  // 5. Append active waterfall plunge pools (active = 2.0) so river_sim.comp drives real 2.5D radiating
  //    impact waves and radial outflow currents across plunge-pool lakes.
  for(uint32_t i = 0; i < MaxPlunges && outCount < MaxSimSources; ++i) {
    const auto& p = pendingPlungePos[i];
    const auto& d = pendingPlungeDir[i];
    if(p.w <= 1.f || d.w <= 0.01f)
      continue;
    auto& dst    = gpuActors[outCount++];
    dst.posX     = p.x;
    dst.posZ     = p.z;
    dst.radiusCm = std::clamp(p.w, 90.f, 750.f);
    dst.splash   = std::clamp((d.y - p.y) / 1200.f, 0.65f, 1.45f);
    dst.velX     = d.x;
    dst.velZ     = d.z;
    dst.speedCms = std::clamp(d.w, 0.f, 1.f);
    dst.active   = 2.f;
    }

  curSim.actorCount = outCount;
  if(outCount > 0u && !actorSsbo.isEmpty())
    actorSsbo.update(gpuActors.data(), 0, size_t(outCount) * sizeof(ActorGpu));
  }
