#include "physics/watervolumes.h"

#include <algorithm>
#include <cmath>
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
        return true;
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
        return true;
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

  void addPortContribution(const WaterVolumes::Port& port, bool isSink, const Tempest::Vec3& posCm, Tempest::Vec3& accum) {
    if(!port.enabled || !std::isfinite(port.radius) || port.radius <= 0.f || !isFiniteVec3(port.pos))
      return;
    const Tempest::Vec3 delta = posCm - port.pos;
    const float distSq = delta.quadLength();
    const float radSq  = port.radius * port.radius;
    if(!std::isfinite(distSq) || !std::isfinite(radSq) || distSq >= radSq)
      return;
    const float dist   = std::sqrt(distSq);
    const float weight = 1.f - dist / port.radius;
    const Tempest::Vec3 portFlow = sanitizeFlowVec3(port.flow);
    if(portFlow.quadLength() > 0.f) {
      accum += portFlow * weight;
      return;
      }
    const float rate = sanitizeFiniteClamp(port.rate, 0.f, WaterVolumes::kMaxPortRateCmS, 0.f);
    if(dist > 1e-4f && rate > 0.f) {
      const float sign = isSink ? -1.f : 1.f;
      const Tempest::Vec3 dir = delta * (sign / dist);
      accum += dir * (rate * weight);
      }
    }

  bool portCanFlow(const WaterVolumes::Port& port) noexcept {
    if(!port.enabled || !std::isfinite(port.radius) || port.radius <= 0.f || !isFiniteVec3(port.pos))
      return false;
    return sanitizeFlowVec3(port.flow).quadLength() > 0.f ||
           sanitizeFiniteClamp(port.rate, 0.f, WaterVolumes::kMaxPortRateCmS, 0.f) > 0.f;
    }

  bool containsPadded(const WaterVolumes::Body& b, const Tempest::Vec3& posCm) {
    constexpr float padXZ = 100.f;
    constexpr float padY  = 200.f;
    float minY = 0.f;
    float maxY = 0.f;
    switch(b.shape) {
      case WaterVolumes::Shape::Box: {
        if(b.halfExtents.x <= 0.f || b.halfExtents.y <= 0.f || b.halfExtents.z <= 0.f)
          return false;
        if(std::abs(posCm.x - b.center.x) > b.halfExtents.x + padXZ ||
           std::abs(posCm.z - b.center.z) > b.halfExtents.z + padXZ)
          return false;
        minY = std::min(b.center.y - b.halfExtents.y, b.minLevel) - padY;
        maxY = std::max(b.center.y + b.halfExtents.y, b.maxLevel) + padY;
        return posCm.y >= minY && posCm.y <= maxY;
        }
      case WaterVolumes::Shape::Cylinder: {
        if(b.radius <= 0.f || b.halfHeight <= 0.f)
          return false;
        const float dx = posCm.x - b.center.x;
        const float dz = posCm.z - b.center.z;
        const float rPad = b.radius + padXZ;
        if(dx * dx + dz * dz > rPad * rPad)
          return false;
        minY = std::min(b.center.y - b.halfHeight, b.minLevel) - padY;
        maxY = std::max(b.center.y + b.halfHeight, b.maxLevel) + padY;
        return posCm.y >= minY && posCm.y <= maxY;
        }
      case WaterVolumes::Shape::Sphere: {
        if(b.radius <= 0.f)
          return false;
        const float dx = posCm.x - b.center.x;
        const float dz = posCm.z - b.center.z;
        const float rPad = b.radius + padXZ;
        if(dx * dx + dz * dz > rPad * rPad)
          return false;
        minY = std::min(b.center.y - b.radius, b.minLevel) - padY;
        maxY = std::max(b.center.y + b.radius, b.maxLevel) + padY;
        return posCm.y >= minY && posCm.y <= maxY;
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

    if(b.level != oldLevel || b.persistent != oldPersistent)
      b.revision = ++revision_;
    }
  }

void WaterVolumes::updateBodyFlowFlag(size_t bodyIdx) {
  if(bodyIdx >= bodies_.size())
    return;
  if(bodyMayFlow_.size() != bodies_.size())
    bodyMayFlow_.assign(bodies_.size(), uint8_t{0});
  uint8_t mayFlow = sanitizeFlowVec3(bodies_[bodyIdx].flow).quadLength() > 0.f ? 1u : 0u;
  if(mayFlow == 0u) {
    for(const size_t srcIdx : bodySourceIndices_[bodyIdx]) {
      if(portCanFlow(sources_[srcIdx])) {
        mayFlow = 1u;
        break;
        }
      }
    }
  if(mayFlow == 0u) {
    for(const size_t snkIdx : bodySinkIndices_[bodyIdx]) {
      if(portCanFlow(sinks_[snkIdx])) {
        mayFlow = 1u;
        break;
        }
      }
    }
  bodyMayFlow_[bodyIdx] = mayFlow;
  }

bool WaterVolumes::bodyMayFlow(size_t bodyIdx) const noexcept {
  return bodyIdx < bodyMayFlow_.size() && bodyMayFlow_[bodyIdx] != 0u;
  }

Tempest::Vec3 WaterVolumes::computeFlowAt(size_t bodyIdx, const Tempest::Vec3& posCm) const {
  if(bodyIdx >= bodies_.size() || (bodyIdx < bodyMayFlow_.size() && bodyMayFlow_[bodyIdx] == 0u))
    return {};
  Tempest::Vec3 accum = sanitizeFlowVec3(bodies_[bodyIdx].flow);
  for(const size_t srcIdx : bodySourceIndices_[bodyIdx])
    addPortContribution(sources_[srcIdx], false, posCm, accum);
  for(const size_t snkIdx : bodySinkIndices_[bodyIdx])
    addPortContribution(sinks_[snkIdx], true, posCm, accum);
  return sanitizeFlowVec3(accum);
  }

WaterVolumes::Sample WaterVolumes::sample(const Tempest::Vec3& posCm) const {
  Sample out;
  if(bodies_.empty() || !isFiniteVec3(posCm))
    return out;

  size_t bestIdx      = size_t(-1);
  float  bestFloorY   = 0.f;
  float  bestSurfaceY = 0.f;
  bool   bestSubmerged = false;

  for(size_t i = 0; i < bodies_.size(); ++i) {
    const auto& b = bodies_[i];
    float floorY = 0.f;
    float surfaceY = 0.f;
    if(!horizContains(b, posCm.x, posCm.z, floorY, surfaceY))
      continue;
    if(posCm.y < floorY)
      continue;

    bool submerged = false;
    if(b.shape == Shape::Sphere) {
      const bool inside3D = sphereContains3D(b, posCm.x, posCm.y, posCm.z);
      if(posCm.y <= b.center.y && !inside3D)
        continue;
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
  if(bodies_.empty() || !std::isfinite(xCm) || !std::isfinite(yCm) || !std::isfinite(zCm) || !std::isfinite(stepHeightCm))
    return out;

  const float minSurfaceY = yCm - stepHeightCm;
  size_t bestIdx       = size_t(-1);
  float  bestFloorY    = 0.f;
  float  bestSurfaceY  = 0.f;
  bool   bestSubmerged = false;

  for(size_t i = 0; i < bodies_.size(); ++i) {
    const auto& b = bodies_[i];
    float floorY = 0.f;
    float surfaceY = 0.f;
    if(!horizContains(b, xCm, zCm, floorY, surfaceY))
      continue;

    if(yCm < floorY - stepHeightCm || surfaceY < minSurfaceY)
      continue;

    const bool submerged = b.shape == Shape::Sphere
        ? (sphereContains3D(b, xCm, yCm, zCm) && yCm <= surfaceY)
        : (yCm >= floorY && yCm <= surfaceY);

    if(bestIdx == size_t(-1) || surfaceY > bestSurfaceY) {
      bestIdx       = i;
      bestFloorY    = floorY;
      bestSurfaceY  = surfaceY;
      bestSubmerged = submerged;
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
  if(bodies_.empty() || !std::isfinite(xCm) || !std::isfinite(zCm) || !std::isfinite(minYCm))
    return false;
  for(const auto& b : bodies_) {
    float floorY = 0.f;
    float surfaceY = 0.f;
    if(horizContains(b, xCm, zCm, floorY, surfaceY) && surfaceY >= minYCm)
      return true;
    }
  return false;
  }

bool WaterVolumes::overlapsAabb(const Tempest::Vec3& minCm, const Tempest::Vec3& maxCm) const {
  if(bodies_.empty() || !isFiniteVec3(minCm) || !isFiniteVec3(maxCm))
    return false;

  for(const auto& b : bodies_) {
    float floorY = 0.f;
    float surfaceY = 0.f;

    switch(b.shape) {
      case Shape::Box: {
        if(b.halfExtents.x <= 0.f || b.halfExtents.y <= 0.f || b.halfExtents.z <= 0.f)
          continue;
        if(maxCm.x < b.center.x - b.halfExtents.x || minCm.x > b.center.x + b.halfExtents.x ||
           maxCm.z < b.center.z - b.halfExtents.z || minCm.z > b.center.z + b.halfExtents.z)
          continue;
        floorY   = b.center.y - b.halfExtents.y;
        surfaceY = b.level;
        if(surfaceY >= floorY && maxCm.y >= floorY && surfaceY >= minCm.y)
          return true;
        break;
        }
      case Shape::Cylinder: {
        if(b.radius <= 0.f || b.halfHeight <= 0.f)
          continue;
        const float cx = std::clamp(b.center.x, minCm.x, maxCm.x) - b.center.x;
        const float cz = std::clamp(b.center.z, minCm.z, maxCm.z) - b.center.z;
        if(cx * cx + cz * cz > b.radius * b.radius)
          continue;
        floorY   = b.center.y - b.halfHeight;
        surfaceY = b.level;
        if(surfaceY >= floorY && maxCm.y >= floorY && surfaceY >= minCm.y)
          return true;
        break;
        }
      case Shape::Sphere: {
        if(b.radius <= 0.f)
          continue;
        floorY   = b.center.y - b.radius;
        surfaceY = std::clamp(b.level, b.center.y - b.radius, b.center.y + b.radius);
        if(maxCm.y < floorY || surfaceY < minCm.y)
          continue;
        const float cx = std::clamp(b.center.x, minCm.x, maxCm.x) - b.center.x;
        const float cy = std::clamp(b.center.y, minCm.y, std::min(maxCm.y, surfaceY)) - b.center.y;
        const float cz = std::clamp(b.center.z, minCm.z, maxCm.z) - b.center.z;
        if(cx * cx + cy * cy + cz * cz <= b.radius * b.radius)
          return true;
        break;
        }
      }
    }
  return false;
  }

void WaterVolumes::collectChangedBoundsSince(uint64_t sinceGlobalRevision, std::vector<ChangedAabb>& out) const {
  out.clear();
  for(const auto& b : bodies_) {
    if(b.revision <= sinceGlobalRevision)
      continue;
    switch(b.shape) {
      case Shape::Box: {
        if(b.halfExtents.x <= 0.f || b.halfExtents.y <= 0.f || b.halfExtents.z <= 0.f)
          continue;
        const float floorY = b.center.y - b.halfExtents.y;
        const float topY   = b.center.y + b.halfExtents.y;
        const float minY   = std::min(floorY, std::min(b.minLevel, b.level));
        const float maxY   = std::max(topY, std::max(b.maxLevel, b.level));
        out.push_back({
          {b.center.x - b.halfExtents.x, minY, b.center.z - b.halfExtents.z},
          {b.center.x + b.halfExtents.x, maxY, b.center.z + b.halfExtents.z}
          });
        break;
        }
      case Shape::Cylinder: {
        if(b.radius <= 0.f || b.halfHeight <= 0.f)
          continue;
        const float floorY = b.center.y - b.halfHeight;
        const float topY   = b.center.y + b.halfHeight;
        const float minY   = std::min(floorY, std::min(b.minLevel, b.level));
        const float maxY   = std::max(topY, std::max(b.maxLevel, b.level));
        out.push_back({
          {b.center.x - b.radius, minY, b.center.z - b.radius},
          {b.center.x + b.radius, maxY, b.center.z + b.radius}
          });
        break;
        }
      case Shape::Sphere: {
        if(b.radius <= 0.f)
          continue;
        const Tempest::Vec3 ext(b.radius, b.radius, b.radius);
        out.push_back({b.center - ext, b.center + ext});
        break;
        }
      }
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
  bool changed = (b->level != level);
  b->level = level;
  if(persistent.has_value() && b->persistent != *persistent) {
    b->persistent = *persistent;
    changed = true;
    }
  if(changed)
    b->revision = ++revision_;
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
    b->revision = ++revision_;
    updateBodyFlowFlag(size_t(b - bodies_.data()));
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
  if(changed)
    b->revision = ++revision_;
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
      bodies_[bodyIdx].revision = nextRev;
      updateBodyFlowFlag(bodyIdx);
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
  if(immediate && b.level != b.defaultLevel) {
    b.level = b.defaultLevel;
    changed = true;
    }
  if(changed) {
    b.revision = ++revision_;
    updateBodyFlowFlag(i);
    }
  return true;
  }

std::string_view WaterVolumes::bodyIdAt(size_t idx) const noexcept {
  return idx < bodies_.size() ? std::string_view(bodies_[idx].id) : std::string_view{};
  }

uint64_t WaterVolumes::revisionAt(const Tempest::Vec3& posCm) const {
  uint64_t rev = structureRevision_;
  if(bodies_.empty() || !isFiniteVec3(posCm))
    return rev;
  for(size_t i = 0; i < bodies_.size(); ++i) {
    const auto& b = bodies_[i];
    if(!containsPadded(b, posCm))
      continue;
    const uint64_t tag = b.revision ^ (uint64_t(i + 1) * 0x9e3779b97f4a7c15ull);
    rev ^= tag + 0x9e3779b97f4a7c15ull + (rev << 6) + (rev >> 2);
    }
  return rev;
  }
