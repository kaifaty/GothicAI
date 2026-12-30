#include "physics/watervolumes.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace {
  struct OwnerKey final {
    std::string_view id;
    uint32_t         ownerTag = 0;
    bool operator==(const OwnerKey& o) const noexcept {
      return ownerTag == o.ownerTag && id == o.id;
      }
    };

  struct OwnerKeyHash final {
    size_t operator()(const OwnerKey& k) const noexcept {
      const size_t h1 = std::hash<std::string_view>{}(k.id);
      const size_t h2 = std::hash<uint32_t>{}(k.ownerTag);
      return h1 ^ (h2 + 0x9e3779b97f4a7c15ull + (h1 << 6) + (h1 >> 2));
      }
    };

  template <class Vec>
  size_t findIndexByOwner(const Vec& items, std::string_view id, std::optional<uint32_t> ownerTag) {
    if(ownerTag.has_value()) {
      for(size_t i = 0; i < items.size(); ++i) {
        if(items[i].id == id && items[i].ownerTag == *ownerTag)
          return i;
        }
      return size_t(-1);
      }
    size_t firstMatch = size_t(-1);
    for(size_t i = 0; i < items.size(); ++i) {
      if(items[i].id != id)
        continue;
      if(items[i].ownerTag == 0)
        return i;
      if(firstMatch == size_t(-1))
        firstMatch = i;
      }
    return firstMatch;
    }

  bool isFiniteVec3(const Tempest::Vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    }

  float sanitizeFiniteClamp(float v, float lo, float hi, float fallback) {
    if(!std::isfinite(v))
      return fallback;
    return std::clamp(v, lo, hi);
    }

  Tempest::Vec3 sanitizeFlowVec3(const Tempest::Vec3& v) {
    return Tempest::Vec3(
      sanitizeFiniteClamp(v.x, -WaterVolumes::kMaxFlowComponentCmS, WaterVolumes::kMaxFlowComponentCmS, 0.f),
      sanitizeFiniteClamp(v.y, -WaterVolumes::kMaxFlowComponentCmS, WaterVolumes::kMaxFlowComponentCmS, 0.f),
      sanitizeFiniteClamp(v.z, -WaterVolumes::kMaxFlowComponentCmS, WaterVolumes::kMaxFlowComponentCmS, 0.f));
    }

  Tempest::Vec3 sanitizeCoordVec3(const Tempest::Vec3& v) {
    return Tempest::Vec3(
      sanitizeFiniteClamp(v.x, -WaterVolumes::kMaxCoordCm, WaterVolumes::kMaxCoordCm, 0.f),
      sanitizeFiniteClamp(v.y, -WaterVolumes::kMaxCoordCm, WaterVolumes::kMaxCoordCm, 0.f),
      sanitizeFiniteClamp(v.z, -WaterVolumes::kMaxCoordCm, WaterVolumes::kMaxCoordCm, 0.f));
    }

  float sanitizeExtentCm(float v) {
    if(!std::isfinite(v) || v <= 0.f)
      return 0.f;
    return std::min(v, WaterVolumes::kMaxCoordCm);
    }

  bool horizContains(const WaterVolumes::Body& b, float xCm, float zCm, float& floorY, float& surfaceY) {
    switch(b.shape) {
      case WaterVolumes::Shape::Box: {
        if(b.halfExtents.x <= 0.f || b.halfExtents.y <= 0.f || b.halfExtents.z <= 0.f)
          return false;
        if(std::abs(xCm - b.center.x) > b.halfExtents.x || std::abs(zCm - b.center.z) > b.halfExtents.z)
          return false;
        floorY   = b.center.y - b.halfExtents.y;
        surfaceY = b.level;
        return surfaceY >= floorY;
        }
      case WaterVolumes::Shape::Cylinder: {
        if(b.radius <= 0.f || b.halfHeight <= 0.f)
          return false;
        const float dx = xCm - b.center.x;
        const float dz = zCm - b.center.z;
        if(dx * dx + dz * dz > b.radius * b.radius)
          return false;
        floorY   = b.center.y - b.halfHeight;
        surfaceY = b.level;
        return surfaceY >= floorY;
        }
      case WaterVolumes::Shape::Sphere: {
        if(b.radius <= 0.f)
          return false;
        const float dx = xCm - b.center.x;
        const float dz = zCm - b.center.z;
        const float d2 = dx * dx + dz * dz;
        const float r2 = b.radius * b.radius;
        if(d2 > r2)
          return false;
        const float verticalChord = std::sqrt(std::max(0.f, r2 - d2));
        floorY   = b.center.y - verticalChord;
        surfaceY = std::min(b.level, b.center.y + verticalChord);
        if(b.level < floorY || surfaceY < floorY)
          return false;
        return true;
        }
      }
    return false;
    }

  bool sphereContains3D(const WaterVolumes::Body& b, float xCm, float yCm, float zCm) {
    const float dx = xCm - b.center.x;
    const float dy = yCm - b.center.y;
    const float dz = zCm - b.center.z;
    return dx * dx + dy * dy + dz * dz <= b.radius * b.radius;
    }

  bool portCanFlow(const WaterVolumes::Port& port) noexcept {
    if(!port.enabled || !std::isfinite(port.radius) || port.radius <= 0.f || !isFiniteVec3(port.pos))
      return false;
    return sanitizeFlowVec3(port.flow).quadLength() > 0.f ||
           sanitizeFiniteClamp(port.rate, 0.f, WaterVolumes::kMaxPortRateCmS, 0.f) > 0.f;
    }

  bool computeBodyBounds(const WaterVolumes::Body& b, float padXZ, float padY,
                         Tempest::Vec3& outMin, Tempest::Vec3& outMax) {
    switch(b.shape) {
      case WaterVolumes::Shape::Box: {
        if(b.halfExtents.x <= 0.f || b.halfExtents.y <= 0.f || b.halfExtents.z <= 0.f)
          return false;
        outMin = {
          b.center.x - b.halfExtents.x - padXZ,
          std::min(b.center.y - b.halfExtents.y, b.minLevel) - padY,
          b.center.z - b.halfExtents.z - padXZ
          };
        outMax = {
          b.center.x + b.halfExtents.x + padXZ,
          std::max(b.center.y + b.halfExtents.y, b.maxLevel) + padY,
          b.center.z + b.halfExtents.z + padXZ
          };
        return true;
        }
      case WaterVolumes::Shape::Cylinder: {
        if(b.radius <= 0.f || b.halfHeight <= 0.f)
          return false;
        const float rPad = b.radius + padXZ;
        outMin = {
          b.center.x - rPad,
          std::min(b.center.y - b.halfHeight, b.minLevel) - padY,
          b.center.z - rPad
          };
        outMax = {
          b.center.x + rPad,
          std::max(b.center.y + b.halfHeight, b.maxLevel) + padY,
          b.center.z + rPad
          };
        return true;
        }
      case WaterVolumes::Shape::Sphere: {
        if(b.radius <= 0.f)
          return false;
        const float rPad = b.radius + padXZ;
        outMin = {
          b.center.x - rPad,
          std::min(b.center.y - b.radius, b.minLevel) - padY,
          b.center.z - rPad
          };
        outMax = {
          b.center.x + rPad,
          std::max(b.center.y + b.radius, b.maxLevel) + padY,
          b.center.z + rPad
          };
        return true;
        }
      }
    return false;
    }

  bool computePaddedBounds(const WaterVolumes::Body& b, Tempest::Vec3& outMin, Tempest::Vec3& outMax) {
    return computeBodyBounds(b, 100.f, 200.f, outMin, outMax);
    }

  struct CurrentBodyBvhInfo final {
    Tempest::Vec3 minCm{};
    Tempest::Vec3 maxCm{};
    float         minFloorY   = std::numeric_limits<float>::infinity();
    float         maxSurfaceY = -std::numeric_limits<float>::infinity();
    bool          active      = false;
    };

  CurrentBodyBvhInfo computeCurrentBodyBvhInfo(const WaterVolumes::Body& b) {
    CurrentBodyBvhInfo info;
    switch(b.shape) {
      case WaterVolumes::Shape::Box: {
        if(b.halfExtents.x <= 0.f || b.halfExtents.y <= 0.f || b.halfExtents.z <= 0.f)
          return info;
        const float floorY   = b.center.y - b.halfExtents.y;
        const float topY     = b.center.y + b.halfExtents.y;
        const float surfaceY = b.level;
        if(surfaceY < floorY)
          return info;
        info.active      = true;
        info.minFloorY   = floorY;
        info.maxSurfaceY = surfaceY;
        info.minCm       = {b.center.x - b.halfExtents.x, floorY, b.center.z - b.halfExtents.z};
        info.maxCm       = {b.center.x + b.halfExtents.x, std::max(topY, surfaceY), b.center.z + b.halfExtents.z};
        return info;
        }
      case WaterVolumes::Shape::Cylinder: {
        if(b.radius <= 0.f || b.halfHeight <= 0.f)
          return info;
        const float floorY   = b.center.y - b.halfHeight;
        const float topY     = b.center.y + b.halfHeight;
        const float surfaceY = b.level;
        if(surfaceY < floorY)
          return info;
        info.active      = true;
        info.minFloorY   = floorY;
        info.maxSurfaceY = surfaceY;
        info.minCm       = {b.center.x - b.radius, floorY, b.center.z - b.radius};
        info.maxCm       = {b.center.x + b.radius, std::max(topY, surfaceY), b.center.z + b.radius};
        return info;
        }
      case WaterVolumes::Shape::Sphere: {
        if(b.radius <= 0.f)
          return info;
        const float floorY   = b.center.y - b.radius;
        const float topY     = b.center.y + b.radius;
        const float surfaceY = std::min(b.level, topY);
        if(b.level < floorY || surfaceY < floorY)
          return info;
        info.active      = true;
        info.minFloorY   = floorY;
        info.maxSurfaceY = surfaceY;
        info.minCm       = {b.center.x - b.radius, floorY, b.center.z - b.radius};
        info.maxCm       = {b.center.x + b.radius, topY, b.center.z + b.radius};
        return info;
        }
      }
    return info;
    }

  uint64_t hashBodyRevisionTag(size_t bodyIdx, uint64_t bodyRev) noexcept {
    uint64_t x = bodyRev ^ (uint64_t(bodyIdx + 1) * 0x9e3779b97f4a7c15ull);
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    x ^= (x >> 31);
    return x;
    }

  bool bodyOverlapsAabbImpl(const WaterVolumes::Body& b, const Tempest::Vec3& minCm, const Tempest::Vec3& maxCm) {
    float floorY = 0.f;
    float surfaceY = 0.f;
    switch(b.shape) {
      case WaterVolumes::Shape::Box: {
        if(b.halfExtents.x <= 0.f || b.halfExtents.y <= 0.f || b.halfExtents.z <= 0.f)
          return false;
        if(maxCm.x < b.center.x - b.halfExtents.x || minCm.x > b.center.x + b.halfExtents.x ||
           maxCm.z < b.center.z - b.halfExtents.z || minCm.z > b.center.z + b.halfExtents.z)
          return false;
        floorY   = b.center.y - b.halfExtents.y;
        surfaceY = b.level;
        return surfaceY >= floorY && maxCm.y >= floorY && surfaceY >= minCm.y;
        }
      case WaterVolumes::Shape::Cylinder: {
        if(b.radius <= 0.f || b.halfHeight <= 0.f)
          return false;
        const float cx = std::clamp(b.center.x, minCm.x, maxCm.x) - b.center.x;
        const float cz = std::clamp(b.center.z, minCm.z, maxCm.z) - b.center.z;
        if(cx * cx + cz * cz > b.radius * b.radius)
          return false;
        floorY   = b.center.y - b.halfHeight;
        surfaceY = b.level;
        return surfaceY >= floorY && maxCm.y >= floorY && surfaceY >= minCm.y;
        }
      case WaterVolumes::Shape::Sphere: {
        if(b.radius <= 0.f)
          return false;
        floorY   = b.center.y - b.radius;
        surfaceY = std::clamp(b.level, b.center.y - b.radius, b.center.y + b.radius);
        if(maxCm.y < floorY || surfaceY < minCm.y)
          return false;
        const float cx = std::clamp(b.center.x, minCm.x, maxCm.x) - b.center.x;
        const float cy = std::clamp(b.center.y, minCm.y, std::min(maxCm.y, surfaceY)) - b.center.y;
        const float cz = std::clamp(b.center.z, minCm.z, maxCm.z) - b.center.z;
        return cx * cx + cy * cy + cz * cz <= b.radius * b.radius;
        }
      }
    return false;
    }
  }

void WaterVolumes::clear() {
  if(bodies_.empty() && sources_.empty() && sinks_.empty())
    return;
  bodies_.clear();
  bodyDefaults_.clear();
  sources_.clear();
  sinks_.clear();
  sourceBodyIndices_.clear();
  sinkBodyIndices_.clear();
  bodySourceIndices_.clear();
  bodySinkIndices_.clear();
  bodyMayFlow_.clear();
  bodyFlowIndices_.clear();
  bodyCellBounds_.clear();
  cellRevisions_.clear();
  bodyBvhNodes_.clear();
  bodyBvhOrder_.clear();
  bodyToBvhNode_.clear();
  bodyLevelHistory_.clear();
  paddedMinCm_   = {};
  paddedMaxCm_   = {};
  bodyMinCm_     = {};
  bodyMaxCm_     = {};
  bodyGridInvX_  = 0.f;
  bodyGridInvY_  = 0.f;
  bodyGridInvZ_  = 0.f;
  hasBodyBounds_ = false;
  stepNetRates_.clear();
  stepPersistentDrivers_.clear();
  ++structureRevision_;
  ++revision_;
  }

void WaterVolumes::setBodiesAndPorts(std::vector<Body> bodies, std::vector<Port> sources, std::vector<Port> sinks) {
  if(bodies_.empty() && sources_.empty() && sinks_.empty() &&
     bodies.empty() && sources.empty() && sinks.empty())
    return;

  bodies_  = std::move(bodies);
  sources_ = std::move(sources);
  sinks_   = std::move(sinks);

  bodyDefaults_.resize(bodies_.size());
  bodySourceIndices_.assign(bodies_.size(), {});
  bodySinkIndices_.assign(bodies_.size(), {});
  bodyMayFlow_.assign(bodies_.size(), uint8_t{0});
  bodyFlowIndices_.assign(bodies_.size(), BodyFlowIndex{});
  bodyLevelHistory_.assign(bodies_.size(), BodyLevelHistory{});
  stepNetRates_.assign(bodies_.size(), 0.0);
  stepPersistentDrivers_.assign(bodies_.size(), uint8_t{0});

  ++structureRevision_;
  const uint64_t initRevision = ++revision_;

  std::unordered_map<OwnerKey, size_t, OwnerKeyHash> idToIndex;
  idToIndex.reserve(bodies_.size());
  for(size_t i = 0; i < bodies_.size(); ++i) {
    auto& b = bodies_[i];
    b.center      = sanitizeCoordVec3(b.center);
    b.halfExtents = Tempest::Vec3(sanitizeExtentCm(b.halfExtents.x),
                                  sanitizeExtentCm(b.halfExtents.y),
                                  sanitizeExtentCm(b.halfExtents.z));
    b.radius      = sanitizeExtentCm(b.radius);
    b.halfHeight  = sanitizeExtentCm(b.halfHeight);
    b.minLevel    = sanitizeFiniteClamp(b.minLevel, -kMaxCoordCm, kMaxCoordCm, -kMaxCoordCm);
    b.maxLevel    = sanitizeFiniteClamp(b.maxLevel, -kMaxCoordCm, kMaxCoordCm, kMaxCoordCm);
    if(b.maxLevel < b.minLevel)
      std::swap(b.minLevel, b.maxLevel);
    b.defaultLevel = std::clamp(sanitizeFiniteClamp(b.defaultLevel, -kMaxCoordCm, kMaxCoordCm, b.minLevel),
                                b.minLevel, b.maxLevel);
    b.level        = std::clamp(sanitizeFiniteClamp(b.level, -kMaxCoordCm, kMaxCoordCm, b.defaultLevel),
                                b.minLevel, b.maxLevel);
    b.viscosity    = sanitizeFiniteClamp(b.viscosity, 0.f, kMaxViscosity, 1.f);
    b.recoveryRate = sanitizeFiniteClamp(b.recoveryRate, 0.f, kMaxPortRateCmS, 0.f);
    b.flow         = sanitizeFlowVec3(b.flow);
    b.revision     = initRevision;
    bodyDefaults_[i] = BodyDefaults{b.viscosity, b.flow};
    if(!b.id.empty())
      idToIndex.emplace(OwnerKey{b.id, b.ownerTag}, i);
    }

  sourceBodyIndices_.assign(sources_.size(), size_t(-1));
  for(size_t i = 0; i < sources_.size(); ++i) {
    auto& p = sources_[i];
    p.pos    = sanitizeCoordVec3(p.pos);
    p.radius = sanitizeExtentCm(p.radius);
    p.rate   = sanitizeFiniteClamp(p.rate, 0.f, kMaxPortRateCmS, 0.f);
    p.flow   = sanitizeFlowVec3(p.flow);
    if(const auto it = idToIndex.find(OwnerKey{p.bodyId, p.ownerTag}); it != idToIndex.end()) {
      sourceBodyIndices_[i] = it->second;
      bodySourceIndices_[it->second].push_back(i);
      }
    }

  sinkBodyIndices_.assign(sinks_.size(), size_t(-1));
  for(size_t i = 0; i < sinks_.size(); ++i) {
    auto& p = sinks_[i];
    p.pos    = sanitizeCoordVec3(p.pos);
    p.radius = sanitizeExtentCm(p.radius);
    p.rate   = sanitizeFiniteClamp(p.rate, 0.f, kMaxPortRateCmS, 0.f);
    p.flow   = sanitizeFlowVec3(p.flow);
    if(const auto it = idToIndex.find(OwnerKey{p.bodyId, p.ownerTag}); it != idToIndex.end()) {
      sinkBodyIndices_[i] = it->second;
      bodySinkIndices_[it->second].push_back(i);
      }
    }

  for(size_t i = 0; i < bodies_.size(); ++i)
    updateBodyFlowFlag(i);
  rebuildRevisionGrid();
  }

void WaterVolumes::step(float dtSec) {
  if(!(dtSec > 0.f) || !std::isfinite(dtSec) || bodies_.empty())
    return;

  std::fill(stepNetRates_.begin(), stepNetRates_.end(), 0.0);
  std::fill(stepPersistentDrivers_.begin(), stepPersistentDrivers_.end(), uint8_t{0});

  for(size_t i = 0; i < sources_.size(); ++i) {
    const size_t bodyIdx = sourceBodyIndices_[i];
    if(bodyIdx >= bodies_.size() || !sources_[i].enabled)
      continue;
    const float rate = sanitizeFiniteClamp(sources_[i].rate, 0.f, kMaxPortRateCmS, 0.f);
    stepNetRates_[bodyIdx] += double(rate);
    if(sources_[i].persistent && rate > 0.f)
      stepPersistentDrivers_[bodyIdx] = 1u;
    }

  for(size_t i = 0; i < sinks_.size(); ++i) {
    const size_t bodyIdx = sinkBodyIndices_[i];
    if(bodyIdx >= bodies_.size() || !sinks_[i].enabled)
      continue;
    const float rate = sanitizeFiniteClamp(sinks_[i].rate, 0.f, kMaxPortRateCmS, 0.f);
    stepNetRates_[bodyIdx] -= double(rate);
    if(sinks_[i].persistent && rate > 0.f)
      stepPersistentDrivers_[bodyIdx] = 1u;
    }

  bool anyBvhDirty = false;
  for(size_t bodyIdx = 0; bodyIdx < bodies_.size(); ++bodyIdx) {
    auto& b = bodies_[bodyIdx];
    const double clampedNet = std::clamp(stepNetRates_[bodyIdx], -double(kMaxPortRateCmS), double(kMaxPortRateCmS));
    const float  netRate    = std::isfinite(clampedNet) ? float(clampedNet) : 0.f;
    const bool   anyPersistentPort = stepPersistentDrivers_[bodyIdx] != 0u;

    const float oldLevel      = b.level;
    const bool  oldPersistent = b.persistent;

    if(netRate != 0.f) {
      const float nextLevel = b.level + netRate * dtSec;
      if(std::isfinite(nextLevel))
        b.level = std::clamp(nextLevel, b.minLevel, b.maxLevel);
      else
        b.level = netRate > 0.f ? b.maxLevel : b.minLevel;
      if(anyPersistentPort)
        b.persistent = true;
      } else if(!b.persistent && std::isfinite(b.recoveryRate) && b.recoveryRate > 0.f && b.level != b.defaultLevel) {
      const float rate  = std::min(b.recoveryRate, kMaxPortRateCmS);
      const float delta = rate * dtSec;
      if(std::isfinite(delta)) {
        if(b.level < b.defaultLevel)
          b.level = std::min(b.defaultLevel, b.level + delta);
        else
          b.level = std::max(b.defaultLevel, b.level - delta);
        }
      }

    if(b.level != oldLevel || b.persistent != oldPersistent) {
      const uint64_t prevRev = b.revision;
      b.revision = ++revision_;
      if(b.level != oldLevel)
        recordBodyLevelChange(bodyIdx, b.revision, oldLevel);
      updateBodyRevision(bodyIdx, prevRev, b.revision);
      anyBvhDirty = true;
      }
    }
  if(anyBvhDirty)
    refitAllBvhNodes();
  }

void WaterVolumes::updateBodyFlowFlag(size_t bodyIdx) {
  if(bodyIdx >= bodies_.size())
    return;
  if(bodyMayFlow_.size() != bodies_.size())
    bodyMayFlow_.assign(bodies_.size(), uint8_t{0});
  if(bodyFlowIndices_.size() != bodies_.size())
    bodyFlowIndices_.assign(bodies_.size(), BodyFlowIndex{});

  auto& idx = bodyFlowIndices_[bodyIdx];
  idx.ports.clear();
  idx.globalIndices.clear();
  idx.cellOffsets.clear();
  idx.cellPortIds.clear();
  idx.minCm    = {};
  idx.maxCm    = {};
  idx.invCellX = 0.f;
  idx.invCellY = 0.f;
  idx.invCellZ = 0.f;
  idx.hasGrid  = false;

  struct CoincidentPortKey final {
    uint32_t px = 0;
    uint32_t py = 0;
    uint32_t pz = 0;
    uint32_t r  = 0;
    bool operator==(const CoincidentPortKey& o) const noexcept {
      return px == o.px && py == o.py && pz == o.pz && r == o.r;
      }
    };

  struct CoincidentPortKeyHash final {
    size_t operator()(const CoincidentPortKey& k) const noexcept {
      size_t h = std::hash<uint32_t>{}(k.px);
      auto mix = [&](uint32_t v) {
        h ^= std::hash<uint32_t>{}(v) + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
        };
      mix(k.py);
      mix(k.pz);
      mix(k.r);
      return h;
      }
    };

  const auto floatBitsNormZero = [](float v) noexcept -> uint32_t {
    if(v == 0.f)
      v = 0.f;
    uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    return bits;
    };

  struct AccumFlowPort final {
    Tempest::Vec3 pos        = {};
    float         radius     = 0.f;
    double        flowX      = 0.0;
    double        flowY      = 0.0;
    double        flowZ      = 0.0;
    double        signedRate = 0.0;
    };

  std::vector<AccumFlowPort> mergedPorts;
  std::unordered_map<CoincidentPortKey, size_t, CoincidentPortKeyHash> coincidentMap;

  auto appendPort = [&](const Port& p, double sign) {
    if(!portCanFlow(p))
      return;
    const float radSq = p.radius * p.radius;
    if(!std::isfinite(radSq) || radSq <= 0.f)
      return;
    const Tempest::Vec3 portFlow = sanitizeFlowVec3(p.flow);
    const double addRate = (portFlow.quadLength() > 0.f)
        ? 0.0
        : sign * double(sanitizeFiniteClamp(p.rate, 0.f, kMaxPortRateCmS, 0.f));

    const CoincidentPortKey key{
      floatBitsNormZero(p.pos.x),
      floatBitsNormZero(p.pos.y),
      floatBitsNormZero(p.pos.z),
      floatBitsNormZero(p.radius)
      };
    const auto [it, inserted] = coincidentMap.emplace(key, mergedPorts.size());
    if(inserted) {
      AccumFlowPort ap;
      ap.pos        = p.pos;
      ap.radius     = p.radius;
      ap.flowX      = double(portFlow.x);
      ap.flowY      = double(portFlow.y);
      ap.flowZ      = double(portFlow.z);
      ap.signedRate = addRate;
      mergedPorts.push_back(ap);
      } else {
      auto& ap = mergedPorts[it->second];
      ap.flowX      += double(portFlow.x);
      ap.flowY      += double(portFlow.y);
      ap.flowZ      += double(portFlow.z);
      ap.signedRate += addRate;
      }
    };

  for(const size_t srcIdx : bodySourceIndices_[bodyIdx])
    appendPort(sources_[srcIdx], 1.0);
  for(const size_t snkIdx : bodySinkIndices_[bodyIdx])
    appendPort(sinks_[snkIdx], -1.0);

  idx.ports.reserve(mergedPorts.size());
  for(const auto& mp : mergedPorts) {
    ActiveFlowPort ap;
    ap.pos        = mp.pos;
    ap.radius     = mp.radius;
    ap.radSq      = mp.radius * mp.radius;
    ap.flow       = Tempest::Vec3(float(mp.flowX), float(mp.flowY), float(mp.flowZ));
    ap.signedRate = float(mp.signedRate);
    if(ap.flow.quadLength() > 0.f || (std::isfinite(ap.signedRate) && ap.signedRate != 0.f))
      idx.ports.push_back(ap);
    }

  const bool hasAmbient = sanitizeFlowVec3(bodies_[bodyIdx].flow).quadLength() > 0.f;
  bodyMayFlow_[bodyIdx] = (hasAmbient || !idx.ports.empty()) ? 1u : 0u;
  if(idx.ports.empty())
    return;

  idx.minCm = idx.ports[0].pos - Tempest::Vec3(idx.ports[0].radius, idx.ports[0].radius, idx.ports[0].radius);
  idx.maxCm = idx.ports[0].pos + Tempest::Vec3(idx.ports[0].radius, idx.ports[0].radius, idx.ports[0].radius);
  for(size_t i = 1; i < idx.ports.size(); ++i) {
    const auto& ap = idx.ports[i];
    idx.minCm.x = std::min(idx.minCm.x, ap.pos.x - ap.radius);
    idx.minCm.y = std::min(idx.minCm.y, ap.pos.y - ap.radius);
    idx.minCm.z = std::min(idx.minCm.z, ap.pos.z - ap.radius);
    idx.maxCm.x = std::max(idx.maxCm.x, ap.pos.x + ap.radius);
    idx.maxCm.y = std::max(idx.maxCm.y, ap.pos.y + ap.radius);
    idx.maxCm.z = std::max(idx.maxCm.z, ap.pos.z + ap.radius);
    }

  if(idx.ports.size() <= 8)
    return;

  constexpr size_t kMaxLocalCellSpanXZ = 4;
  constexpr size_t kMaxLocalCellSpanY  = 4;
  const float spanX = std::max(1.f, idx.maxCm.x - idx.minCm.x);
  const float spanY = std::max(1.f, idx.maxCm.y - idx.minCm.y);
  const float spanZ = std::max(1.f, idx.maxCm.z - idx.minCm.z);
  idx.invCellX = float(BodyFlowIndex::kGridDimXZ) / spanX;
  idx.invCellY = float(BodyFlowIndex::kGridDimY)  / spanY;
  idx.invCellZ = float(BodyFlowIndex::kGridDimXZ) / spanZ;
  if(!std::isfinite(idx.invCellX) || !std::isfinite(idx.invCellY) || !std::isfinite(idx.invCellZ))
    return;

  const size_t totalCells = BodyFlowIndex::kGridDimXZ * BodyFlowIndex::kGridDimY * BodyFlowIndex::kGridDimXZ;
  auto cellRange = [&](const ActiveFlowPort& ap,
                       size_t& cx0, size_t& cx1,
                       size_t& cy0, size_t& cy1,
                       size_t& cz0, size_t& cz1) {
    const int maxXZ = int(BodyFlowIndex::kGridDimXZ - 1);
    const int maxY  = int(BodyFlowIndex::kGridDimY - 1);
    const int x0 = std::clamp(int(std::floor((ap.pos.x - ap.radius - idx.minCm.x) * idx.invCellX)), 0, maxXZ);
    const int x1 = std::clamp(int(std::floor((ap.pos.x + ap.radius - idx.minCm.x) * idx.invCellX)), 0, maxXZ);
    const int y0 = std::clamp(int(std::floor((ap.pos.y - ap.radius - idx.minCm.y) * idx.invCellY)), 0, maxY);
    const int y1 = std::clamp(int(std::floor((ap.pos.y + ap.radius - idx.minCm.y) * idx.invCellY)), 0, maxY);
    const int z0 = std::clamp(int(std::floor((ap.pos.z - ap.radius - idx.minCm.z) * idx.invCellZ)), 0, maxXZ);
    const int z1 = std::clamp(int(std::floor((ap.pos.z + ap.radius - idx.minCm.z) * idx.invCellZ)), 0, maxXZ);
    cx0 = size_t(x0);
    cx1 = size_t(std::max(x0, x1));
    cy0 = size_t(y0);
    cy1 = size_t(std::max(y0, y1));
    cz0 = size_t(z0);
    cz1 = size_t(std::max(z0, z1));
    };

  std::vector<uint32_t> counts(totalCells, 0u);
  for(size_t pi = 0; pi < idx.ports.size(); ++pi) {
    size_t cx0 = 0, cx1 = 0, cy0 = 0, cy1 = 0, cz0 = 0, cz1 = 0;
    cellRange(idx.ports[pi], cx0, cx1, cy0, cy1, cz0, cz1);
    if((cx1 - cx0 + 1) > kMaxLocalCellSpanXZ ||
       (cy1 - cy0 + 1) > kMaxLocalCellSpanY ||
       (cz1 - cz0 + 1) > kMaxLocalCellSpanXZ) {
      idx.globalIndices.push_back(uint32_t(pi));
      continue;
      }
    for(size_t cy = cy0; cy <= cy1; ++cy) {
      const size_t slice = cy * BodyFlowIndex::kGridDimXZ * BodyFlowIndex::kGridDimXZ;
      for(size_t cz = cz0; cz <= cz1; ++cz) {
        const size_t row = slice + cz * BodyFlowIndex::kGridDimXZ;
        for(size_t cx = cx0; cx <= cx1; ++cx)
          ++counts[row + cx];
        }
      }
    }

  idx.cellOffsets.assign(totalCells + 1, 0u);
  for(size_t c = 0; c < totalCells; ++c)
    idx.cellOffsets[c + 1] = idx.cellOffsets[c] + counts[c];

  idx.cellPortIds.assign(idx.cellOffsets[totalCells], 0u);
  std::vector<uint32_t> cursors = idx.cellOffsets;
  for(size_t pi = 0; pi < idx.ports.size(); ++pi) {
    size_t cx0 = 0, cx1 = 0, cy0 = 0, cy1 = 0, cz0 = 0, cz1 = 0;
    cellRange(idx.ports[pi], cx0, cx1, cy0, cy1, cz0, cz1);
    if((cx1 - cx0 + 1) > kMaxLocalCellSpanXZ ||
       (cy1 - cy0 + 1) > kMaxLocalCellSpanY ||
       (cz1 - cz0 + 1) > kMaxLocalCellSpanXZ)
      continue;
    for(size_t cy = cy0; cy <= cy1; ++cy) {
      const size_t slice = cy * BodyFlowIndex::kGridDimXZ * BodyFlowIndex::kGridDimXZ;
      for(size_t cz = cz0; cz <= cz1; ++cz) {
        const size_t row = slice + cz * BodyFlowIndex::kGridDimXZ;
        for(size_t cx = cx0; cx <= cx1; ++cx)
          idx.cellPortIds[cursors[row + cx]++] = uint32_t(pi);
        }
      }
    }
  idx.hasGrid = true;
  }

bool WaterVolumes::bodyMayFlow(size_t bodyIdx) const noexcept {
  return bodyIdx < bodyMayFlow_.size() && bodyMayFlow_[bodyIdx] != 0u;
  }

Tempest::Vec3 WaterVolumes::computeFlowAt(size_t bodyIdx, const Tempest::Vec3& posCm) const {
  if(bodyIdx >= bodies_.size() || (bodyIdx < bodyMayFlow_.size() && bodyMayFlow_[bodyIdx] == 0u))
    return {};
  Tempest::Vec3 accum = sanitizeFlowVec3(bodies_[bodyIdx].flow);
  if(bodyIdx >= bodyFlowIndices_.size())
    return accum;
  const auto& idx = bodyFlowIndices_[bodyIdx];
  if(idx.ports.empty())
    return accum;
  if(posCm.x < idx.minCm.x || posCm.x > idx.maxCm.x ||
     posCm.y < idx.minCm.y || posCm.y > idx.maxCm.y ||
     posCm.z < idx.minCm.z || posCm.z > idx.maxCm.z)
    return accum;

  const auto evalPort = [&](const ActiveFlowPort& ap) {
    const Tempest::Vec3 delta = posCm - ap.pos;
    const float distSq = delta.quadLength();
    if(!std::isfinite(distSq) || distSq >= ap.radSq)
      return;
    const float dist   = std::sqrt(distSq);
    const float weight = 1.f - dist / ap.radius;
    if(ap.flow.quadLength() > 0.f)
      accum += ap.flow * weight;
    if(dist > 1e-4f && ap.signedRate != 0.f) {
      const Tempest::Vec3 dir = delta * (1.f / dist);
      accum += dir * (ap.signedRate * weight);
      }
    };

  if(!idx.hasGrid) {
    for(const auto& ap : idx.ports)
      evalPort(ap);
    return sanitizeFlowVec3(accum);
    }

  for(const uint32_t pi : idx.globalIndices)
    evalPort(idx.ports[pi]);

  const int maxXZ = int(BodyFlowIndex::kGridDimXZ - 1);
  const int maxY  = int(BodyFlowIndex::kGridDimY - 1);
  const size_t cx = size_t(std::clamp(int(std::floor((posCm.x - idx.minCm.x) * idx.invCellX)), 0, maxXZ));
  const size_t cy = size_t(std::clamp(int(std::floor((posCm.y - idx.minCm.y) * idx.invCellY)), 0, maxY));
  const size_t cz = size_t(std::clamp(int(std::floor((posCm.z - idx.minCm.z) * idx.invCellZ)), 0, maxXZ));
  const size_t cell = (cy * BodyFlowIndex::kGridDimXZ + cz) * BodyFlowIndex::kGridDimXZ + cx;
  const uint32_t begin = idx.cellOffsets[cell];
  const uint32_t end   = idx.cellOffsets[cell + 1];
  for(uint32_t k = begin; k < end; ++k)
    evalPort(idx.ports[idx.cellPortIds[k]]);
  return sanitizeFlowVec3(accum);
  }

WaterVolumes::Sample WaterVolumes::sample(const Tempest::Vec3& posCm) const {
  Sample out;
  if(bodies_.empty() || bodyBvhNodes_.empty() || !hasBodyBounds_ || !isFiniteVec3(posCm))
    return out;
  const auto& root = bodyBvhNodes_[0];
  if(!root.hasActive ||
     posCm.x < root.minCm.x || posCm.x > root.maxCm.x ||
     posCm.y < root.minFloorY || posCm.y > root.maxCm.y ||
     posCm.z < root.minCm.z || posCm.z > root.maxCm.z)
    return out;

  size_t bestIdx       = size_t(-1);
  float  bestFloorY    = 0.f;
  float  bestSurfaceY  = 0.f;
  bool   bestSubmerged = false;

  const auto consider = [&](size_t i) {
    const auto& b = bodies_[i];
    float floorY = 0.f;
    float surfaceY = 0.f;
    if(!horizContains(b, posCm.x, posCm.z, floorY, surfaceY))
      return;
    if(posCm.y < floorY)
      return;

    bool submerged = false;
    if(b.shape == Shape::Sphere) {
      const bool inside3D = sphereContains3D(b, posCm.x, posCm.y, posCm.z);
      if(posCm.y <= b.center.y && !inside3D)
        return;
      submerged = inside3D && posCm.y <= surfaceY;
      } else {
      submerged = posCm.y <= surfaceY;
      }

    if(bestIdx == size_t(-1) || surfaceY > bestSurfaceY) {
      bestIdx       = i;
      bestFloorY    = floorY;
      bestSurfaceY  = surfaceY;
      bestSubmerged = submerged;
      }
    };

  const auto canVisit = [&](const BodyBvhNode& node) -> bool {
    if(!node.hasActive)
      return false;
    if(posCm.x < node.minCm.x || posCm.x > node.maxCm.x ||
       posCm.y < node.minFloorY || posCm.y > node.maxCm.y ||
       posCm.z < node.minCm.z || posCm.z > node.maxCm.z)
      return false;
    if(bestIdx != size_t(-1) && node.maxSurfaceY <= bestSurfaceY)
      return false;
    return true;
    };

  uint32_t stack[64];
  uint32_t sp = 0;
  stack[sp++] = 0;
  while(sp > 0) {
    const auto& node = bodyBvhNodes_[stack[--sp]];
    if(!canVisit(node))
      continue;
    if(node.count > 0) {
      const uint32_t end = node.left + node.count;
      for(uint32_t k = node.left; k < end; ++k)
        consider(size_t(bodyBvhOrder_[k]));
      } else {
      const uint32_t li = node.left;
      const uint32_t ri = node.right;
      const bool visitL = canVisit(bodyBvhNodes_[li]);
      const bool visitR = canVisit(bodyBvhNodes_[ri]);
      if(visitL && visitR && sp + 2 <= 64) {
        if(bodyBvhNodes_[li].maxSurfaceY <= bodyBvhNodes_[ri].maxSurfaceY) {
          stack[sp++] = li;
          stack[sp++] = ri;
          } else {
          stack[sp++] = ri;
          stack[sp++] = li;
          }
        } else if(visitL && sp < 64) {
        stack[sp++] = li;
        } else if(visitR && sp < 64) {
        stack[sp++] = ri;
        }
      }
    }

  if(bestIdx == size_t(-1))
    return out;

  const auto& winner = bodies_[bestIdx];
  out.insideHoriz = true;
  out.submerged   = bestSubmerged;
  out.floorY      = bestFloorY;
  out.surfaceY    = bestSurfaceY;
  out.bodyIndex   = bestIdx;
  if(bestSubmerged) {
    out.depth     = std::max(0.f, bestSurfaceY - posCm.y);
    out.viscosity = winner.viscosity;
    out.flowCmS   = computeFlowAt(bestIdx, posCm);
    } else {
    out.depth     = 0.f;
    out.viscosity = 1.f;
    out.flowCmS   = {};
    }
  return out;
  }

WaterVolumes::Sample WaterVolumes::surfaceAt(float xCm, float yCm, float zCm, float stepHeightCm) const {
  Sample out;
  if(bodies_.empty() || bodyBvhNodes_.empty() || !hasBodyBounds_ || !std::isfinite(xCm) || !std::isfinite(yCm) || !std::isfinite(zCm) || !std::isfinite(stepHeightCm))
    return out;
  const float minSurfaceY = yCm - stepHeightCm;
  const auto& root = bodyBvhNodes_[0];
  if(!root.hasActive ||
     xCm < root.minCm.x || xCm > root.maxCm.x ||
     zCm < root.minCm.z || zCm > root.maxCm.z ||
     yCm < root.minFloorY - stepHeightCm || root.maxSurfaceY < minSurfaceY)
    return out;

  size_t bestIdx       = size_t(-1);
  float  bestFloorY    = 0.f;
  float  bestSurfaceY  = 0.f;
  bool   bestSubmerged = false;

  const auto consider = [&](size_t i) {
    const auto& b = bodies_[i];
    float floorY = 0.f;
    float surfaceY = 0.f;
    if(!horizContains(b, xCm, zCm, floorY, surfaceY))
      return;

    if(yCm < floorY - stepHeightCm || surfaceY < minSurfaceY)
      return;

    const bool submerged = b.shape == Shape::Sphere
        ? (sphereContains3D(b, xCm, yCm, zCm) && yCm <= surfaceY)
        : (yCm >= floorY && yCm <= surfaceY);

    if(bestIdx == size_t(-1) || surfaceY > bestSurfaceY) {
      bestIdx       = i;
      bestFloorY    = floorY;
      bestSurfaceY  = surfaceY;
      bestSubmerged = submerged;
      }
    };

  const auto canVisit = [&](const BodyBvhNode& node) -> bool {
    if(!node.hasActive)
      return false;
    if(xCm < node.minCm.x || xCm > node.maxCm.x ||
       zCm < node.minCm.z || zCm > node.maxCm.z ||
       yCm < node.minFloorY - stepHeightCm || node.maxSurfaceY < minSurfaceY)
      return false;
    if(bestIdx != size_t(-1) && node.maxSurfaceY <= bestSurfaceY)
      return false;
    return true;
    };

  uint32_t stack[64];
  uint32_t sp = 0;
  stack[sp++] = 0;
  while(sp > 0) {
    const auto& node = bodyBvhNodes_[stack[--sp]];
    if(!canVisit(node))
      continue;
    if(node.count > 0) {
      const uint32_t end = node.left + node.count;
      for(uint32_t k = node.left; k < end; ++k)
        consider(size_t(bodyBvhOrder_[k]));
      } else {
      const uint32_t li = node.left;
      const uint32_t ri = node.right;
      const bool visitL = canVisit(bodyBvhNodes_[li]);
      const bool visitR = canVisit(bodyBvhNodes_[ri]);
      if(visitL && visitR && sp + 2 <= 64) {
        if(bodyBvhNodes_[li].maxSurfaceY <= bodyBvhNodes_[ri].maxSurfaceY) {
          stack[sp++] = li;
          stack[sp++] = ri;
          } else {
          stack[sp++] = ri;
          stack[sp++] = li;
          }
        } else if(visitL && sp < 64) {
        stack[sp++] = li;
        } else if(visitR && sp < 64) {
        stack[sp++] = ri;
        }
      }
    }

  if(bestIdx == size_t(-1))
    return out;

  const auto& winner = bodies_[bestIdx];
  out.insideHoriz = true;
  out.submerged   = bestSubmerged;
  out.floorY      = bestFloorY;
  out.surfaceY    = bestSurfaceY;
  out.bodyIndex   = bestIdx;
  if(bestSubmerged) {
    out.depth     = std::max(0.f, bestSurfaceY - yCm);
    out.viscosity = winner.viscosity;
    out.flowCmS   = computeFlowAt(bestIdx, Tempest::Vec3(xCm, yCm, zCm));
    } else {
    out.depth     = 0.f;
    out.viscosity = 1.f;
    out.flowCmS   = {};
    }
  return out;
  }

bool WaterVolumes::mayMeet(float xCm, float zCm, float minYCm) const {
  if(bodies_.empty() || bodyBvhNodes_.empty() || !hasBodyBounds_ || !std::isfinite(xCm) || !std::isfinite(zCm) || !std::isfinite(minYCm))
    return false;
  const auto& root = bodyBvhNodes_[0];
  if(!root.hasActive ||
     xCm < root.minCm.x || xCm > root.maxCm.x ||
     zCm < root.minCm.z || zCm > root.maxCm.z ||
     root.maxSurfaceY < minYCm)
    return false;

  uint32_t stack[64];
  uint32_t sp = 0;
  stack[sp++] = 0;
  while(sp > 0) {
    const auto& node = bodyBvhNodes_[stack[--sp]];
    if(!node.hasActive ||
       xCm < node.minCm.x || xCm > node.maxCm.x ||
       zCm < node.minCm.z || zCm > node.maxCm.z ||
       node.maxSurfaceY < minYCm)
      continue;
    if(node.count > 0) {
      const uint32_t end = node.left + node.count;
      for(uint32_t k = node.left; k < end; ++k) {
        float floorY = 0.f;
        float surfaceY = 0.f;
        if(horizContains(bodies_[bodyBvhOrder_[k]], xCm, zCm, floorY, surfaceY) && surfaceY >= minYCm)
          return true;
        }
      } else if(sp + 2 <= 64) {
      stack[sp++] = node.left;
      stack[sp++] = node.right;
      }
    }
  return false;
  }

bool WaterVolumes::overlapsAabb(const Tempest::Vec3& minCm, const Tempest::Vec3& maxCm) const {
  if(bodies_.empty() || bodyBvhNodes_.empty() || !hasBodyBounds_ || !isFiniteVec3(minCm) || !isFiniteVec3(maxCm))
    return false;
  const auto& root = bodyBvhNodes_[0];
  if(!root.hasActive ||
     maxCm.x < root.minCm.x || minCm.x > root.maxCm.x ||
     maxCm.y < root.minFloorY || root.maxSurfaceY < minCm.y ||
     maxCm.z < root.minCm.z || minCm.z > root.maxCm.z)
    return false;

  uint32_t stack[64];
  uint32_t sp = 0;
  stack[sp++] = 0;
  while(sp > 0) {
    const auto& node = bodyBvhNodes_[stack[--sp]];
    if(!node.hasActive ||
       maxCm.x < node.minCm.x || minCm.x > node.maxCm.x ||
       maxCm.y < node.minFloorY || node.maxSurfaceY < minCm.y ||
       maxCm.z < node.minCm.z || minCm.z > node.maxCm.z)
      continue;
    if(node.count > 0) {
      const uint32_t end = node.left + node.count;
      for(uint32_t k = node.left; k < end; ++k) {
        if(bodyOverlapsAabbImpl(bodies_[bodyBvhOrder_[k]], minCm, maxCm))
          return true;
        }
      } else if(sp + 2 <= 64) {
      stack[sp++] = node.left;
      stack[sp++] = node.right;
      }
    }
  return false;
  }

bool WaterVolumes::overlapsChangedAabb(uint64_t sinceGlobalRevision,
                                       const Tempest::Vec3& minCm,
                                       const Tempest::Vec3& maxCm) const {
  if(bodies_.empty() || bodyBvhNodes_.empty() || !hasBodyBounds_ || !isFiniteVec3(minCm) || !isFiniteVec3(maxCm))
    return false;
  const auto& root = bodyBvhNodes_[0];
  if(!root.hasActive || root.maxRevision <= sinceGlobalRevision ||
     maxCm.x < root.minCm.x || minCm.x > root.maxCm.x ||
     maxCm.y < root.minFloorY || root.maxSurfaceY < minCm.y ||
     maxCm.z < root.minCm.z || minCm.z > root.maxCm.z)
    return false;

  uint32_t stack[64];
  uint32_t sp = 0;
  stack[sp++] = 0;
  while(sp > 0) {
    const auto& node = bodyBvhNodes_[stack[--sp]];
    if(!node.hasActive || node.maxRevision <= sinceGlobalRevision ||
       maxCm.x < node.minCm.x || minCm.x > node.maxCm.x ||
       maxCm.y < node.minFloorY || node.maxSurfaceY < minCm.y ||
       maxCm.z < node.minCm.z || minCm.z > node.maxCm.z)
      continue;
    if(node.count > 0) {
      const uint32_t end = node.left + node.count;
      for(uint32_t k = node.left; k < end; ++k) {
        const auto& b = bodies_[bodyBvhOrder_[k]];
        if(b.revision > sinceGlobalRevision && bodyOverlapsAabbImpl(b, minCm, maxCm))
          return true;
        }
      } else if(sp + 2 <= 64) {
      stack[sp++] = node.left;
      stack[sp++] = node.right;
      }
    }
  return false;
  }

void WaterVolumes::collectChangedBoundsSince(uint64_t sinceGlobalRevision, std::vector<ChangedAabb>& out) const {
  out.clear();
  if(bodies_.empty())
    return;

  auto emitBody = [&](size_t bodyIdx, const Body& b) {
    const float maxSurf = maxSurfaceSince(bodyIdx, sinceGlobalRevision);
    switch(b.shape) {
      case Shape::Box: {
        if(b.halfExtents.x <= 0.f || b.halfExtents.y <= 0.f || b.halfExtents.z <= 0.f)
          return;
        const float floorY = b.center.y - b.halfExtents.y;
        const float topY   = b.center.y + b.halfExtents.y;
        const float minY   = floorY;
        const float maxY   = std::max(topY, maxSurf);
        out.push_back({
          {b.center.x - b.halfExtents.x, minY, b.center.z - b.halfExtents.z},
          {b.center.x + b.halfExtents.x, maxY, b.center.z + b.halfExtents.z}
          });
        return;
        }
      case Shape::Cylinder: {
        if(b.radius <= 0.f || b.halfHeight <= 0.f)
          return;
        const float floorY = b.center.y - b.halfHeight;
        const float topY   = b.center.y + b.halfHeight;
        const float minY   = floorY;
        const float maxY   = std::max(topY, maxSurf);
        out.push_back({
          {b.center.x - b.radius, minY, b.center.z - b.radius},
          {b.center.x + b.radius, maxY, b.center.z + b.radius}
          });
        return;
        }
      case Shape::Sphere: {
        if(b.radius <= 0.f)
          return;
        const Tempest::Vec3 ext(b.radius, b.radius, b.radius);
        out.push_back({b.center - ext, b.center + ext});
        return;
        }
      }
    };

  if(!bodyBvhNodes_.empty()) {
    uint32_t stack[64];
    uint32_t sp = 0;
    if(bodyBvhNodes_[0].maxRevision > sinceGlobalRevision)
      stack[sp++] = 0;
    while(sp > 0) {
      const auto& node = bodyBvhNodes_[stack[--sp]];
      if(node.maxRevision <= sinceGlobalRevision)
        continue;
      if(node.count > 0) {
        const uint32_t end = node.left + node.count;
        for(uint32_t k = node.left; k < end; ++k) {
          const size_t bi = size_t(bodyBvhOrder_[k]);
          const auto& b = bodies_[bi];
          if(b.revision > sinceGlobalRevision)
            emitBody(bi, b);
          }
        } else if(sp + 2 <= 64) {
        if(bodyBvhNodes_[node.left].maxRevision > sinceGlobalRevision)
          stack[sp++] = node.left;
        if(bodyBvhNodes_[node.right].maxRevision > sinceGlobalRevision)
          stack[sp++] = node.right;
        }
      }
    return;
    }

  for(size_t i = 0; i < bodies_.size(); ++i) {
    if(bodies_[i].revision > sinceGlobalRevision)
      emitBody(i, bodies_[i]);
    }
  }

const WaterVolumes::Body* WaterVolumes::findBody(std::string_view id, std::optional<uint32_t> ownerTag) const {
  const size_t idx = findIndexByOwner(bodies_, id, ownerTag);
  return idx < bodies_.size() ? &bodies_[idx] : nullptr;
  }

WaterVolumes::Body* WaterVolumes::findBody(std::string_view id, std::optional<uint32_t> ownerTag) {
  const size_t idx = findIndexByOwner(bodies_, id, ownerTag);
  return idx < bodies_.size() ? &bodies_[idx] : nullptr;
  }

const WaterVolumes::Port* WaterVolumes::findSource(std::string_view id, std::optional<uint32_t> ownerTag) const {
  const size_t idx = findIndexByOwner(sources_, id, ownerTag);
  return idx < sources_.size() ? &sources_[idx] : nullptr;
  }

WaterVolumes::Port* WaterVolumes::findSource(std::string_view id, std::optional<uint32_t> ownerTag) {
  const size_t idx = findIndexByOwner(sources_, id, ownerTag);
  return idx < sources_.size() ? &sources_[idx] : nullptr;
  }

const WaterVolumes::Port* WaterVolumes::findSink(std::string_view id, std::optional<uint32_t> ownerTag) const {
  const size_t idx = findIndexByOwner(sinks_, id, ownerTag);
  return idx < sinks_.size() ? &sinks_[idx] : nullptr;
  }

WaterVolumes::Port* WaterVolumes::findSink(std::string_view id, std::optional<uint32_t> ownerTag) {
  const size_t idx = findIndexByOwner(sinks_, id, ownerTag);
  return idx < sinks_.size() ? &sinks_[idx] : nullptr;
  }

bool WaterVolumes::setBodyLevel(std::string_view id, float level,
                                std::optional<bool> persistent,
                                std::optional<uint32_t> ownerTag) {
  auto* b = findBody(id, ownerTag);
  if(b == nullptr || !std::isfinite(level) || level < b->minLevel || level > b->maxLevel)
    return false;
  const float oldLevel = b->level;
  bool changed = (oldLevel != level);
  b->level = level;
  if(persistent.has_value() && b->persistent != *persistent) {
    b->persistent = *persistent;
    changed = true;
    }
  if(changed) {
    const size_t idx = size_t(b - bodies_.data());
    const uint64_t prevRev = b->revision;
    b->revision = ++revision_;
    if(oldLevel != level)
      recordBodyLevelChange(idx, b->revision, oldLevel);
    updateBodyRevision(idx, prevRev, b->revision);
    refitBvhNodeAndAncestors(idx);
    }
  return true;
  }

bool WaterVolumes::setBodyFlow(std::string_view id, const Tempest::Vec3& flow,
                               std::optional<bool> persistent,
                               std::optional<uint32_t> ownerTag) {
  auto* b = findBody(id, ownerTag);
  if(b == nullptr || !isFiniteVec3(flow))
    return false;
  const Tempest::Vec3 clamped = sanitizeFlowVec3(flow);
  bool changed = (b->flow.x != clamped.x || b->flow.y != clamped.y || b->flow.z != clamped.z);
  b->flow = clamped;
  if(persistent.has_value() && b->persistent != *persistent) {
    b->persistent = *persistent;
    changed = true;
    }
  if(changed) {
    const size_t idx = size_t(b - bodies_.data());
    const uint64_t prevRev = b->revision;
    b->revision = ++revision_;
    updateBodyFlowFlag(idx);
    updateBodyRevision(idx, prevRev, b->revision);
    refitBvhNodeAndAncestors(idx);
    }
  return true;
  }

bool WaterVolumes::setBodyViscosity(std::string_view id, float viscosity,
                                    std::optional<bool> persistent,
                                    std::optional<uint32_t> ownerTag) {
  auto* b = findBody(id, ownerTag);
  if(b == nullptr || !std::isfinite(viscosity) || viscosity < 0.f)
    return false;
  const float clamped = std::min(viscosity, kMaxViscosity);
  bool changed = (b->viscosity != clamped);
  b->viscosity = clamped;
  if(persistent.has_value() && b->persistent != *persistent) {
    b->persistent = *persistent;
    changed = true;
    }
  if(changed) {
    const size_t idx = size_t(b - bodies_.data());
    const uint64_t prevRev = b->revision;
    b->revision = ++revision_;
    updateBodyRevision(idx, prevRev, b->revision);
    refitBvhNodeAndAncestors(idx);
    }
  return true;
  }

bool WaterVolumes::setPortState(bool isSink, std::string_view id,
                                std::optional<bool> enabled,
                                std::optional<float> rate,
                                std::optional<Tempest::Vec3> flow,
                                std::optional<float> radius,
                                std::optional<bool> persistent,
                                std::optional<uint32_t> ownerTag) {
  Port*  p       = nullptr;
  size_t bodyIdx = size_t(-1);
  if(isSink) {
    const size_t idx = findIndexByOwner(sinks_, id, ownerTag);
    if(idx < sinks_.size()) {
      p       = &sinks_[idx];
      bodyIdx = sinkBodyIndices_[idx];
      }
    } else {
    const size_t idx = findIndexByOwner(sources_, id, ownerTag);
    if(idx < sources_.size()) {
      p       = &sources_[idx];
      bodyIdx = sourceBodyIndices_[idx];
      }
    }
  if(p == nullptr)
    return false;
  if(rate.has_value() && (!std::isfinite(*rate) || *rate < 0.f))
    return false;
  if(radius.has_value() && (!std::isfinite(*radius) || *radius <= 0.f))
    return false;
  if(flow.has_value() && !isFiniteVec3(*flow))
    return false;

  bool changed = false;
  if(enabled.has_value() && p->enabled != *enabled) {
    p->enabled = *enabled;
    changed = true;
    }
  if(rate.has_value()) {
    const float clampedRate = std::min(*rate, kMaxPortRateCmS);
    if(p->rate != clampedRate) {
      p->rate = clampedRate;
      changed = true;
      }
    }
  if(flow.has_value()) {
    const Tempest::Vec3 clampedFlow = sanitizeFlowVec3(*flow);
    if(p->flow.x != clampedFlow.x || p->flow.y != clampedFlow.y || p->flow.z != clampedFlow.z) {
      p->flow = clampedFlow;
      changed = true;
      }
    }
  if(radius.has_value()) {
    const float clampedRadius = std::min(*radius, kMaxCoordCm);
    if(p->radius != clampedRadius) {
      p->radius = clampedRadius;
      changed = true;
      }
    }
  if(persistent.has_value() && p->persistent != *persistent) {
    p->persistent = *persistent;
    changed = true;
    }
  if(changed) {
    const uint64_t nextRev = ++revision_;
    if(bodyIdx < bodies_.size()) {
      const uint64_t prevRev = bodies_[bodyIdx].revision;
      bodies_[bodyIdx].revision = nextRev;
      updateBodyFlowFlag(bodyIdx);
      updateBodyRevision(bodyIdx, prevRev, nextRev);
      refitBvhNodeAndAncestors(bodyIdx);
      }
    }
  return true;
  }

bool WaterVolumes::setSourceState(std::string_view id,
                                  std::optional<bool> enabled,
                                  std::optional<float> rate,
                                  std::optional<Tempest::Vec3> flow,
                                  std::optional<float> radius,
                                  std::optional<bool> persistent,
                                  std::optional<uint32_t> ownerTag) {
  return setPortState(false, id, enabled, rate, flow, radius, persistent, ownerTag);
  }

bool WaterVolumes::setSinkState(std::string_view id,
                                std::optional<bool> enabled,
                                std::optional<float> rate,
                                std::optional<Tempest::Vec3> flow,
                                std::optional<float> radius,
                                std::optional<bool> persistent,
                                std::optional<uint32_t> ownerTag) {
  return setPortState(true, id, enabled, rate, flow, radius, persistent, ownerTag);
  }

bool WaterVolumes::resetBody(std::string_view id, bool immediate, std::optional<uint32_t> ownerTag) {
  const size_t i = findIndexByOwner(bodies_, id, ownerTag);
  if(i >= bodies_.size())
    return false;
  auto& b = bodies_[i];
  const auto& def = bodyDefaults_[i];
  bool changed = b.persistent ||
                 b.viscosity != def.viscosity ||
                 b.flow.x != def.flow.x || b.flow.y != def.flow.y || b.flow.z != def.flow.z;
  b.persistent = false;
  b.viscosity  = def.viscosity;
  b.flow       = def.flow;
  const float oldLevel = b.level;
  bool levelChanged = false;
  if(immediate && b.level != b.defaultLevel) {
    b.level = b.defaultLevel;
    changed = true;
    levelChanged = true;
    }
  if(changed) {
    const uint64_t prevRev = b.revision;
    b.revision = ++revision_;
    if(levelChanged)
      recordBodyLevelChange(i, b.revision, oldLevel);
    updateBodyFlowFlag(i);
    updateBodyRevision(i, prevRev, b.revision);
    refitBvhNodeAndAncestors(i);
    }
  return true;
  }

void WaterVolumes::rebuildRevisionGrid() {
  bodyCellBounds_.assign(bodies_.size(), BodyCellBounds{});
  cellRevisions_.clear();
  bodyBvhNodes_.clear();
  bodyBvhOrder_.clear();
  bodyToBvhNode_.assign(bodies_.size(), UINT32_MAX);
  paddedMinCm_   = {};
  paddedMaxCm_   = {};
  bodyMinCm_     = {};
  bodyMaxCm_     = {};
  bodyGridInvX_  = 0.f;
  bodyGridInvY_  = 0.f;
  bodyGridInvZ_  = 0.f;
  hasBodyBounds_ = false;
  if(bodies_.empty())
    return;

  std::vector<Tempest::Vec3> mins(bodies_.size());
  std::vector<Tempest::Vec3> maxs(bodies_.size());
  std::vector<Tempest::Vec3> uMins(bodies_.size());
  std::vector<Tempest::Vec3> uMaxs(bodies_.size());
  bool anyValid = false;
  for(size_t i = 0; i < bodies_.size(); ++i) {
    if(!computePaddedBounds(bodies_[i], mins[i], maxs[i]))
      continue;
    computeBodyBounds(bodies_[i], 0.f, 0.f, uMins[i], uMaxs[i]);
    bodyCellBounds_[i].valid = true;
    bodyBvhOrder_.push_back(uint32_t(i));
    if(!anyValid) {
      paddedMinCm_ = mins[i];
      paddedMaxCm_ = maxs[i];
      bodyMinCm_   = uMins[i];
      bodyMaxCm_   = uMaxs[i];
      anyValid = true;
      } else {
      paddedMinCm_.x = std::min(paddedMinCm_.x, mins[i].x);
      paddedMinCm_.y = std::min(paddedMinCm_.y, mins[i].y);
      paddedMinCm_.z = std::min(paddedMinCm_.z, mins[i].z);
      paddedMaxCm_.x = std::max(paddedMaxCm_.x, maxs[i].x);
      paddedMaxCm_.y = std::max(paddedMaxCm_.y, maxs[i].y);
      paddedMaxCm_.z = std::max(paddedMaxCm_.z, maxs[i].z);
      bodyMinCm_.x   = std::min(bodyMinCm_.x, uMins[i].x);
      bodyMinCm_.y   = std::min(bodyMinCm_.y, uMins[i].y);
      bodyMinCm_.z   = std::min(bodyMinCm_.z, uMins[i].z);
      bodyMaxCm_.x   = std::max(bodyMaxCm_.x, uMaxs[i].x);
      bodyMaxCm_.y   = std::max(bodyMaxCm_.y, uMaxs[i].y);
      bodyMaxCm_.z   = std::max(bodyMaxCm_.z, uMaxs[i].z);
      }
    }
  if(!anyValid)
    return;
  hasBodyBounds_ = true;

  bodyGridInvX_ = float(kRevGridDimXZ) / std::max(1.f, paddedMaxCm_.x - paddedMinCm_.x);
  bodyGridInvY_ = float(kRevGridDimY)  / std::max(1.f, paddedMaxCm_.y - paddedMinCm_.y);
  bodyGridInvZ_ = float(kRevGridDimXZ) / std::max(1.f, paddedMaxCm_.z - paddedMinCm_.z);

  const size_t totalCells = kRevGridDimXZ * kRevGridDimY * kRevGridDimXZ;
  cellRevisions_.assign(totalCells, structureRevision_);

  const int maxXZ = int(kRevGridDimXZ - 1);
  const int maxY  = int(kRevGridDimY - 1);
  for(size_t i = 0; i < bodies_.size(); ++i) {
    if(!bodyCellBounds_[i].valid)
      continue;
    const int x0 = std::clamp(int(std::floor((mins[i].x - paddedMinCm_.x) * bodyGridInvX_)), 0, maxXZ);
    const int x1 = std::clamp(int(std::floor((maxs[i].x - paddedMinCm_.x) * bodyGridInvX_)), 0, maxXZ);
    const int y0 = std::clamp(int(std::floor((mins[i].y - paddedMinCm_.y) * bodyGridInvY_)), 0, maxY);
    const int y1 = std::clamp(int(std::floor((maxs[i].y - paddedMinCm_.y) * bodyGridInvY_)), 0, maxY);
    const int z0 = std::clamp(int(std::floor((mins[i].z - paddedMinCm_.z) * bodyGridInvZ_)), 0, maxXZ);
    const int z1 = std::clamp(int(std::floor((maxs[i].z - paddedMinCm_.z) * bodyGridInvZ_)), 0, maxXZ);
    auto& cb = bodyCellBounds_[i];
    cb.cx0 = uint8_t(x0);
    cb.cx1 = uint8_t(std::max(x0, x1));
    cb.cy0 = uint8_t(y0);
    cb.cy1 = uint8_t(std::max(y0, y1));
    cb.cz0 = uint8_t(z0);
    cb.cz1 = uint8_t(std::max(z0, z1));
    mixBodyRevision(i, bodies_[i].revision);
    }

  bodyBvhNodes_.reserve(bodyBvhOrder_.size() * 2 + 1);
  auto buildBvh = [&](auto& self, uint32_t begin, uint32_t end, uint32_t parentIdx) -> uint32_t {
    const uint32_t nodeIdx = uint32_t(bodyBvhNodes_.size());
    bodyBvhNodes_.emplace_back();
    bodyBvhNodes_[nodeIdx].parent = parentIdx;

    Tempest::Vec3 nMin = uMins[bodyBvhOrder_[begin]];
    Tempest::Vec3 nMax = uMaxs[bodyBvhOrder_[begin]];
    Tempest::Vec3 cMin = (nMin + nMax) * 0.5f;
    Tempest::Vec3 cMax = cMin;
    for(uint32_t k = begin + 1; k < end; ++k) {
      const uint32_t bi = bodyBvhOrder_[k];
      nMin.x = std::min(nMin.x, uMins[bi].x);
      nMin.y = std::min(nMin.y, uMins[bi].y);
      nMin.z = std::min(nMin.z, uMins[bi].z);
      nMax.x = std::max(nMax.x, uMaxs[bi].x);
      nMax.y = std::max(nMax.y, uMaxs[bi].y);
      nMax.z = std::max(nMax.z, uMaxs[bi].z);
      const Tempest::Vec3 c = (uMins[bi] + uMaxs[bi]) * 0.5f;
      cMin.x = std::min(cMin.x, c.x);
      cMin.y = std::min(cMin.y, c.y);
      cMin.z = std::min(cMin.z, c.z);
      cMax.x = std::max(cMax.x, c.x);
      cMax.y = std::max(cMax.y, c.y);
      cMax.z = std::max(cMax.z, c.z);
      }

    const uint32_t count = end - begin;
    const float sx = cMax.x - cMin.x;
    const float sy = cMax.y - cMin.y;
    const float sz = cMax.z - cMin.z;
    const float maxSpread = std::max({sx, sy, sz});
    if(count <= 4 || !(maxSpread > 1e-3f)) {
      bodyBvhNodes_[nodeIdx].left  = begin;
      bodyBvhNodes_[nodeIdx].count = count;
      for(uint32_t k = begin; k < end; ++k)
        bodyToBvhNode_[bodyBvhOrder_[k]] = nodeIdx;
      return nodeIdx;
      }

    const int axis = (sx >= sy && sx >= sz) ? 0 : (sy >= sz ? 1 : 2);
    const uint32_t mid = begin + count / 2;
    auto axisVal = [&](uint32_t bi) -> float {
      if(axis == 0) return uMins[bi].x + uMaxs[bi].x;
      if(axis == 1) return uMins[bi].y + uMaxs[bi].y;
      return uMins[bi].z + uMaxs[bi].z;
      };
    using DiffT = std::vector<uint32_t>::difference_type;
    std::nth_element(bodyBvhOrder_.begin() + DiffT(begin),
                     bodyBvhOrder_.begin() + DiffT(mid),
                     bodyBvhOrder_.begin() + DiffT(end),
                     [&](uint32_t a, uint32_t b) { return axisVal(a) < axisVal(b); });

    const uint32_t lc = self(self, begin, mid, nodeIdx);
    const uint32_t rc = self(self, mid, end, nodeIdx);
    bodyBvhNodes_[nodeIdx].left  = lc;
    bodyBvhNodes_[nodeIdx].right = rc;
    bodyBvhNodes_[nodeIdx].count = 0;
    return nodeIdx;
    };
  buildBvh(buildBvh, 0u, uint32_t(bodyBvhOrder_.size()), UINT32_MAX);
  refitAllBvhNodes();
  }

void WaterVolumes::assignLeafBvhBounds(uint32_t nodeIdx) {
  auto& node = bodyBvhNodes_[nodeIdx];
  node.hasActive   = false;
  node.minFloorY   = std::numeric_limits<float>::infinity();
  node.maxSurfaceY = -std::numeric_limits<float>::infinity();
  node.maxRevision = 0;
  node.minCm       = {};
  node.maxCm       = {};

  const uint32_t end = node.left + node.count;
  for(uint32_t k = node.left; k < end; ++k) {
    const uint32_t bi = bodyBvhOrder_[k];
    const auto& b = bodies_[bi];
    node.maxRevision = std::max(node.maxRevision, b.revision);
    const auto info = computeCurrentBodyBvhInfo(b);
    if(!info.active)
      continue;
    if(!node.hasActive) {
      node.hasActive   = true;
      node.minCm       = info.minCm;
      node.maxCm       = info.maxCm;
      node.minFloorY   = info.minFloorY;
      node.maxSurfaceY = info.maxSurfaceY;
      } else {
      node.minCm.x     = std::min(node.minCm.x, info.minCm.x);
      node.minCm.y     = std::min(node.minCm.y, info.minCm.y);
      node.minCm.z     = std::min(node.minCm.z, info.minCm.z);
      node.maxCm.x     = std::max(node.maxCm.x, info.maxCm.x);
      node.maxCm.y     = std::max(node.maxCm.y, info.maxCm.y);
      node.maxCm.z     = std::max(node.maxCm.z, info.maxCm.z);
      node.minFloorY   = std::min(node.minFloorY, info.minFloorY);
      node.maxSurfaceY = std::max(node.maxSurfaceY, info.maxSurfaceY);
      }
    }
  }

void WaterVolumes::mergeInternalBvhNode(uint32_t nodeIdx) {
  auto& node = bodyBvhNodes_[nodeIdx];
  const auto& lc = bodyBvhNodes_[node.left];
  const auto& rc = bodyBvhNodes_[node.right];
  node.maxRevision = std::max(lc.maxRevision, rc.maxRevision);
  if(!lc.hasActive && !rc.hasActive) {
    node.hasActive   = false;
    node.minFloorY   = std::numeric_limits<float>::infinity();
    node.maxSurfaceY = -std::numeric_limits<float>::infinity();
    node.minCm       = {};
    node.maxCm       = {};
    return;
    }
  if(!lc.hasActive) {
    node.hasActive   = true;
    node.minCm       = rc.minCm;
    node.maxCm       = rc.maxCm;
    node.minFloorY   = rc.minFloorY;
    node.maxSurfaceY = rc.maxSurfaceY;
    return;
    }
  if(!rc.hasActive) {
    node.hasActive   = true;
    node.minCm       = lc.minCm;
    node.maxCm       = lc.maxCm;
    node.minFloorY   = lc.minFloorY;
    node.maxSurfaceY = lc.maxSurfaceY;
    return;
    }
  node.hasActive   = true;
  node.minCm.x     = std::min(lc.minCm.x, rc.minCm.x);
  node.minCm.y     = std::min(lc.minCm.y, rc.minCm.y);
  node.minCm.z     = std::min(lc.minCm.z, rc.minCm.z);
  node.maxCm.x     = std::max(lc.maxCm.x, rc.maxCm.x);
  node.maxCm.y     = std::max(lc.maxCm.y, rc.maxCm.y);
  node.maxCm.z     = std::max(lc.maxCm.z, rc.maxCm.z);
  node.minFloorY   = std::min(lc.minFloorY, rc.minFloorY);
  node.maxSurfaceY = std::max(lc.maxSurfaceY, rc.maxSurfaceY);
  }

void WaterVolumes::refitBvhNodeAndAncestors(size_t bodyIdx) {
  if(bodyIdx >= bodyToBvhNode_.size())
    return;
  const uint32_t leafIdx = bodyToBvhNode_[bodyIdx];
  if(leafIdx >= bodyBvhNodes_.size())
    return;
  assignLeafBvhBounds(leafIdx);
  uint32_t p = bodyBvhNodes_[leafIdx].parent;
  while(p != UINT32_MAX && p < bodyBvhNodes_.size()) {
    mergeInternalBvhNode(p);
    p = bodyBvhNodes_[p].parent;
    }
  }

void WaterVolumes::refitAllBvhNodes() {
  for(size_t idx = bodyBvhNodes_.size(); idx > 0; --idx) {
    const uint32_t nodeIdx = uint32_t(idx - 1);
    if(bodyBvhNodes_[nodeIdx].count > 0)
      assignLeafBvhBounds(nodeIdx);
    else
      mergeInternalBvhNode(nodeIdx);
    }
  }

void WaterVolumes::recordBodyLevelChange(size_t bodyIdx, uint64_t nextRev, float oldLevel) {
  if(bodyIdx >= bodyLevelHistory_.size())
    return;
  auto& h = bodyLevelHistory_[bodyIdx];
  if(h.count == BodyLevelHistory::kCap) {
    const size_t tail = size_t(h.head);
    h.oldestRev = std::max(h.oldestRev, h.rev[tail]);
    h.rev[tail]       = nextRev;
    h.prevLevel[tail] = oldLevel;
    h.head            = uint8_t((h.head + 1u) % BodyLevelHistory::kCap);
    } else {
    const size_t slot = size_t((h.head + h.count) % BodyLevelHistory::kCap);
    h.rev[slot]       = nextRev;
    h.prevLevel[slot] = oldLevel;
    ++h.count;
    }
  }

float WaterVolumes::maxSurfaceSince(size_t bodyIdx, uint64_t sinceGlobalRevision) const {
  if(bodyIdx >= bodies_.size())
    return 0.f;
  float maxSurf = bodies_[bodyIdx].level;
  if(bodyIdx < bodyLevelHistory_.size()) {
    const auto& h = bodyLevelHistory_[bodyIdx];
    if(h.oldestRev > sinceGlobalRevision)
      return std::max(maxSurf, bodies_[bodyIdx].maxLevel);
    for(uint8_t k = 0; k < h.count; ++k) {
      const size_t slot = size_t((h.head + k) % BodyLevelHistory::kCap);
      if(h.rev[slot] > sinceGlobalRevision)
        maxSurf = std::max(maxSurf, h.prevLevel[slot]);
      }
    }
  return maxSurf;
  }

void WaterVolumes::mixBodyRevision(size_t bodyIdx, uint64_t bodyRev) {
  if(bodyIdx >= bodyCellBounds_.size() || cellRevisions_.empty() || !bodyCellBounds_[bodyIdx].valid)
    return;
  const auto& cb = bodyCellBounds_[bodyIdx];
  const uint64_t tag = hashBodyRevisionTag(bodyIdx, bodyRev);
  for(size_t cy = cb.cy0; cy <= cb.cy1; ++cy) {
    const size_t slice = cy * kRevGridDimXZ * kRevGridDimXZ;
    for(size_t cz = cb.cz0; cz <= cb.cz1; ++cz) {
      const size_t row = slice + cz * kRevGridDimXZ;
      for(size_t cx = cb.cx0; cx <= cb.cx1; ++cx)
        cellRevisions_[row + cx] ^= tag;
      }
    }
  }

void WaterVolumes::updateBodyRevision(size_t bodyIdx, uint64_t prevRev, uint64_t nextRev) {
  if(prevRev == nextRev)
    return;
  mixBodyRevision(bodyIdx, prevRev);
  mixBodyRevision(bodyIdx, nextRev);
  }

std::string_view WaterVolumes::bodyIdAt(size_t idx) const noexcept {
  return idx < bodies_.size() ? std::string_view(bodies_[idx].id) : std::string_view{};
  }

uint64_t WaterVolumes::revisionAt(const Tempest::Vec3& posCm) const {
  if(bodies_.empty() || cellRevisions_.empty() || !isFiniteVec3(posCm))
    return structureRevision_;
  if(posCm.x < paddedMinCm_.x || posCm.x > paddedMaxCm_.x ||
     posCm.y < paddedMinCm_.y || posCm.y > paddedMaxCm_.y ||
     posCm.z < paddedMinCm_.z || posCm.z > paddedMaxCm_.z)
    return structureRevision_;
  const int maxXZ = int(kRevGridDimXZ - 1);
  const int maxY  = int(kRevGridDimY - 1);
  const size_t cx = size_t(std::clamp(int(std::floor((posCm.x - paddedMinCm_.x) * bodyGridInvX_)), 0, maxXZ));
  const size_t cy = size_t(std::clamp(int(std::floor((posCm.y - paddedMinCm_.y) * bodyGridInvY_)), 0, maxY));
  const size_t cz = size_t(std::clamp(int(std::floor((posCm.z - paddedMinCm_.z) * bodyGridInvZ_)), 0, maxXZ));
  return cellRevisions_[(cy * kRevGridDimXZ + cz) * kRevGridDimXZ + cx];
  }
