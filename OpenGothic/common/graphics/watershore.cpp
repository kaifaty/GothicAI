#include "watershore.h"

#include <Tempest/Pixmap>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "resources.h"
#include "watermap.h"

namespace {

float closestPointOnSegment2D(float px, float pz,
                              float ax, float az, float ay,
                              float bx, float bz, float by,
                              float& outY) {
  const float abx = bx - ax;
  const float abz = bz - az;
  const float len2 = abx * abx + abz * abz;
  float t = 0.f;
  if(len2 > 1e-8f)
    t = std::clamp(((px - ax) * abx + (pz - az) * abz) / len2, 0.f, 1.f);
  const float cx = ax + abx * t;
  const float cz = az + abz * t;
  outY = ay + (by - ay) * t;
  const float dx = px - cx;
  const float dz = pz - cz;
  return dx * dx + dz * dz;
  }

} // namespace

WaterShore::~WaterShore() = default;

bool WaterShore::parseSwitch(std::string_view s, bool& out) {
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

int WaterShore::envOverride() {
  const char* env = std::getenv("OPENGOTHIC_WATER_SHORE");
  if(env==nullptr || env[0]=='\0')
    return -1;
  bool on = true;
  if(parseSwitch(env, on))
    return on ? 1 : 0;
  return -1;
  }

bool WaterShore::resolveEnabled(bool iniSetting, int benchOverride) {
  if(benchOverride>=0)
    return benchOverride!=0;
  const int env = envOverride();
  if(env>=0)
    return env!=0;
  return iniSetting;
  }

WaterShore::Tri WaterShore::makeTri(const Tempest::Vec3& a, const Tempest::Vec3& b, const Tempest::Vec3& c) {
  Tri t;
  t.x[0] = a.x; t.y[0] = a.y; t.z[0] = a.z;
  t.x[1] = b.x; t.y[1] = b.y; t.z[1] = b.z;
  t.x[2] = c.x; t.y[2] = c.y; t.z[2] = c.z;
  t.minX = std::min({a.x, b.x, c.x});
  t.maxX = std::max({a.x, b.x, c.x});
  t.minZ = std::min({a.z, b.z, c.z});
  t.maxZ = std::max({a.z, b.z, c.z});
  return t;
  }

float WaterShore::pointToTriDist2D(float px, float pz, const Tri& t, float& outY) {
  // Exact 2D barycentric containment test in XZ plane.
  const float v0x = t.x[1] - t.x[0], v0z = t.z[1] - t.z[0];
  const float v1x = t.x[2] - t.x[0], v1z = t.z[2] - t.z[0];
  const float det = v0x * v1z - v0z * v1x;
  if(std::abs(det) > 1e-6f) {
    const float vpx = px - t.x[0], vpz = pz - t.z[0];
    const float invDet = 1.f / det;
    const float u = (vpx * v1z - vpz * v1x) * invDet;
    const float v = (v0x * vpz - v0z * vpx) * invDet;
    const float w = 1.f - u - v;
    if(u >= 0.f && v >= 0.f && w >= 0.f) {
      outY = w * t.y[0] + u * t.y[1] + v * t.y[2];
      return 0.f;
      }
    }

  float y0 = 0.f, y1 = 0.f, y2 = 0.f;
  const float d0 = closestPointOnSegment2D(px, pz, t.x[0], t.z[0], t.y[0], t.x[1], t.z[1], t.y[1], y0);
  const float d1 = closestPointOnSegment2D(px, pz, t.x[1], t.z[1], t.y[1], t.x[2], t.z[2], t.y[2], y1);
  const float d2 = closestPointOnSegment2D(px, pz, t.x[2], t.z[2], t.y[2], t.x[0], t.z[0], t.y[0], y2);

  float bestD2 = d0;
  outY = y0;
  if(d1 < bestD2) { bestD2 = d1; outY = y1; }
  if(d2 < bestD2) { bestD2 = d2; outY = y2; }
  return std::sqrt(std::max(bestD2, 0.f));
  }

void WaterShore::snapOrigin(float camX, float camZ, float& outOriginX, float& outOriginZ) {
  const float half = ExtentCm * 0.5f;
  outOriginX = std::floor((camX - half) / CellSizeCm) * CellSizeCm;
  outOriginZ = std::floor((camZ - half) / CellSizeCm) * CellSizeCm;
  }

bool WaterShore::rasterize(const std::vector<Tri>& tris, float originX, float originZ,
                           std::vector<float>& outRg32f) {
  outRg32f.resize(size_t(GridSize) * size_t(GridSize) * 2u);
  for(size_t i = 0; i < size_t(GridSize) * size_t(GridSize); ++i) {
    outRg32f[i * 2u + 0u] = EmptyY;
    outRg32f[i * 2u + 1u] = EmptyDistCm;
    }

  const float maxX = originX + ExtentCm;
  const float maxZ = originZ + ExtentCm;
  bool hasAny = false;

  for(const auto& t : tris) {
    if(t.maxX + MaxDistCm < originX || t.minX - MaxDistCm > maxX ||
       t.maxZ + MaxDistCm < originZ || t.minZ - MaxDistCm > maxZ)
      continue;

    const int ix0 = std::max(0,            int(std::floor((t.minX - MaxDistCm - originX) / CellSizeCm)));
    const int ix1 = std::min(GridSize - 1, int(std::floor((t.maxX + MaxDistCm - originX) / CellSizeCm)));
    const int iz0 = std::max(0,            int(std::floor((t.minZ - MaxDistCm - originZ) / CellSizeCm)));
    const int iz1 = std::min(GridSize - 1, int(std::floor((t.maxZ + MaxDistCm - originZ) / CellSizeCm)));

    for(int iz = iz0; iz <= iz1; ++iz) {
      const float pz = originZ + (float(iz) + 0.5f) * CellSizeCm;
      for(int ix = ix0; ix <= ix1; ++ix) {
        const float px = originX + (float(ix) + 0.5f) * CellSizeCm;
        float wy = 0.f;
        const float dist = pointToTriDist2D(px, pz, t, wy);
        if(dist > MaxDistCm)
          continue;

        const size_t idx = (size_t(iz) * size_t(GridSize) + size_t(ix)) * 2u;
        const float  curY    = outRg32f[idx + 0u];
        const float  curDist = outRg32f[idx + 1u];
        // Prefer strictly closer water; on ties (overlapping water surfaces at dist==0), prefer higher water level.
        if(dist + 0.25f < curDist || (std::abs(dist - curDist) <= 0.25f && wy > curY)) {
          outRg32f[idx + 0u] = wy;
          outRg32f[idx + 1u] = dist;
          hasAny = true;
          }
        }
      }
    }

  return hasAny;
  }

void WaterShore::update(const Tempest::Vec3& camPos, bool enabled) {
  if(!enabled || map == nullptr || Resources::isHeadless()) {
    curParams.active = false;
    hasBuilt = false;
    return;
    }

  const float dx = camPos.x - lastCamX;
  const float dz = camPos.z - lastCamZ;
  if(hasBuilt && dx * dx + dz * dz < RecenterCm * RecenterCm)
    return;

  float ox = 0.f, oz = 0.f;
  snapOrigin(camPos.x, camPos.z, ox, oz);
  lastCamX = ox + ExtentCm * 0.5f;
  lastCamZ = oz + ExtentCm * 0.5f;
  hasBuilt = true;

  std::vector<float> pixels;
  curParams.active = map->shoreWindow(ox, oz, pixels);
  if(!curParams.active)
    return;

  Tempest::Pixmap pm(uint32_t(GridSize), uint32_t(GridSize), Tempest::TextureFormat::RG32F);
  std::memcpy(pm.data(),pixels.data(),pixels.size()*sizeof(float));
  texSlot = (texSlot + 1u) % 3u;
  mapTexRing[texSlot] = Resources::device().texture(pm, false);

  curParams.active    = !mapTexRing[texSlot].isEmpty();
  curParams.originX   = ox;
  curParams.originZ   = oz;
  curParams.invExtent = 1.f / ExtentCm;
  }
