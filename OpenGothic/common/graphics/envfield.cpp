#include "envfield.h"

#include <Tempest/Pixmap>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#include "resources.h"

namespace {

uint8_t packUnorm8(float v) {
  return uint8_t(std::lround(std::clamp(v, 0.f, 1.f) * 255.f));
  }

} // namespace

EnvField::~EnvField() = default;

void EnvField::snapOrigin(float camX, float camZ, float& outOriginX, float& outOriginZ) {
  const float half = ExtentCm * 0.5f;
  outOriginX = std::floor((camX - half) / CellSizeCm) * CellSizeCm;
  outOriginZ = std::floor((camZ - half) / CellSizeCm) * CellSizeCm;
  }

bool EnvField::rasterize(const std::vector<ElementalField::CellSnapshot>& cells,
                         float originX, float originZ,
                         std::vector<uint8_t>& outRgba8) {
  outRgba8.assign(size_t(GridSize) * size_t(GridSize) * 4u, 0u);
  if(cells.empty())
    return false;

  const int32_t baseIx = int32_t(std::floor(originX / CellSizeCm));
  const int32_t baseIz = int32_t(std::floor(originZ / CellSizeCm));
  bool hasAny = false;

  for(const auto& c : cells) {
    const int32_t lx = c.ix - baseIx;
    const int32_t lz = c.iz - baseIz;
    if(lx < 0 || lx >= GridSize || lz < 0 || lz >= GridSize)
      continue;

    const uint8_t r = packUnorm8(c.heat);
    const uint8_t g = packUnorm8(c.burn);
    const uint8_t b = packUnorm8(c.frost);
    const uint8_t a = packUnorm8(c.updraft);
    if((r | g | b | a) == 0u)
      continue;

    const size_t idx = (size_t(lz) * size_t(GridSize) + size_t(lx)) * 4u;
    outRgba8[idx + 0u] = std::max(outRgba8[idx + 0u], r);
    outRgba8[idx + 1u] = std::max(outRgba8[idx + 1u], g);
    outRgba8[idx + 2u] = std::max(outRgba8[idx + 2u], b);
    outRgba8[idx + 3u] = std::max(outRgba8[idx + 3u], a);
    hasAny = true;
    }
  return hasAny;
  }

void EnvField::clear() {
  curParams.active = false;
  lastStats.active = false;
  builtEpoch       = 0u;
  hasBuilt         = false;
  }

void EnvField::update(const ElementalField& field, const Tempest::Vec3& camPos) {
  if(!ElementalCfg::enabled() || field.empty()) {
    curParams.active   = false;
    lastStats.active   = false;
    lastStats.uploadUs = 0u;
    return;
    }

  const uint64_t curEpoch = field.epoch();
  const float    dx       = camPos.x - lastCamX;
  const float    dz       = camPos.z - lastCamZ;
  const bool     moved    = !hasBuilt || (dx * dx + dz * dz >= RecenterCm * RecenterCm);
  if(!moved && builtEpoch == curEpoch)
    return;

  const auto t0 = std::chrono::steady_clock::now();
  float ox = 0.f, oz = 0.f;
  snapOrigin(camPos.x, camPos.z, ox, oz);

  field.collectSnapshot(snap);
  lastCamX   = camPos.x;
  lastCamZ   = camPos.z;
  builtEpoch = curEpoch;
  hasBuilt   = true;

  if(!rasterize(snap, ox, oz, stagingRgba)) {
    curParams.active   = false;
    lastStats.active   = false;
    lastStats.uploadUs = 0u;
    return;
    }

  Tempest::Pixmap pm(uint32_t(GridSize), uint32_t(GridSize), Tempest::TextureFormat::RGBA8);
  std::memcpy(pm.data(), stagingRgba.data(), stagingRgba.size());
  const uint32_t nextSlot = (texSlot + 1u) % 3u;
  mapTexRing[nextSlot] = Resources::device().texture(pm, false);
  texSlot = nextSlot;

  curParams.active    = !mapTexRing[texSlot].isEmpty();
  curParams.originX   = ox;
  curParams.originZ   = oz;
  curParams.invExtent = 1.f / ExtentCm;

  lastStats.active    = curParams.active;
  lastStats.allocated = lastStats.allocated || curParams.active;
  lastStats.vramBytes = lastStats.allocated ? (size_t(GridSize) * size_t(GridSize) * 4u * 3u) : 0u;
  ++lastStats.uploads;
  lastStats.uploadUs  = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
      std::chrono::steady_clock::now() - t0).count());
  }
