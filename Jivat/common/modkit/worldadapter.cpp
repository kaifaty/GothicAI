#include "worldadapter.h"

#include "camera.h"
#include "game/gamehost.h"
#include "game/gamesession.h"
#include "game/inventory.h"
#include "game/rpgvocabulary.h"
#include "game/serialize.h"
#include "gameservices.h"
#include "modkit/modgamerules.h"
#include "modkit/modhost.h"
#include "modkit/rpg_story_programs.h"
#include "physics/dynamicworld.h"
#include "sound/soundfx.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "world/entitysimulation.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <limits>

namespace modkit {

namespace {

bool matchesPropsFilter(const ItemInstanceProps* props,
                        std::optional<float> minQuality,
                        std::optional<float> minTemperature) {
  if(minQuality.has_value()) {
    if(props == nullptr || !props->quality.has_value() || *props->quality < *minQuality)
      return false;
    }
  if(minTemperature.has_value()) {
    if(props == nullptr || !props->temperature.has_value() || *props->temperature < *minTemperature)
      return false;
    }
  return true;
  }

std::optional<Attribute> parseAttribute(std::string_view name) {
  if(name == "hp")       return ATR_HITPOINTS;
  if(name == "hp_max")   return ATR_HITPOINTSMAX;
  if(name == "mana")     return ATR_MANA;
  if(name == "mana_max") return ATR_MANAMAX;
  if(name == "str")      return ATR_STRENGTH;
  if(name == "dex")      return ATR_DEXTERITY;
  return std::nullopt;
  }

bool isFiniteVec3(const Vec3f& v) noexcept {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
  }

WaterBodyShape toModShape(WaterVolumes::Shape s) noexcept {
  switch(s) {
    case WaterVolumes::Shape::Box:      return WaterBodyShape::Box;
    case WaterVolumes::Shape::Cylinder: return WaterBodyShape::Cylinder;
    case WaterVolumes::Shape::Sphere:   return WaterBodyShape::Sphere;
    }
  return WaterBodyShape::Box;
  }

WaterBodyState toBodyState(const WaterVolumes::Body& b) {
  WaterBodyState st;
  st.id           = b.id;
  st.shape        = toModShape(b.shape);
  st.level        = b.level;
  st.defaultLevel = b.defaultLevel;
  st.minLevel     = b.minLevel;
  st.maxLevel     = b.maxLevel;
  st.viscosity    = b.viscosity;
  st.recoveryRate = b.recoveryRate;
  st.flow         = Vec3f{b.flow.x, b.flow.y, b.flow.z};
  st.persistent   = b.persistent;
  st.ownerTag     = b.ownerTag;
  return st;
  }

WaterPortState toPortState(const WaterVolumes::Port& p) {
  WaterPortState st;
  st.id         = p.id;
  st.bodyId     = p.bodyId;
  st.pos        = Vec3f{p.pos.x, p.pos.y, p.pos.z};
  st.radius     = p.radius;
  st.rate       = p.rate;
  st.flow       = Vec3f{p.flow.x, p.flow.y, p.flow.z};
  st.enabled    = p.enabled;
  st.persistent = p.persistent;
  st.ownerTag   = p.ownerTag;
  return st;
  }

WaterOverrideState exportPersistentWaterStateFrom(const WaterVolumes& vols) {
  WaterOverrideState out;
  for(const auto& b : vols.bodies()) {
    if(!b.persistent)
      continue;
    WaterBodyOverride ov;
    ov.id           = b.id;
    ov.hasLevel     = true;
    ov.level        = b.level;
    ov.hasViscosity = true;
    ov.viscosity    = b.viscosity;
    ov.hasFlow      = true;
    ov.flow         = Vec3f{b.flow.x, b.flow.y, b.flow.z};
    ov.persistent   = true;
    ov.reset        = false;
    out.bodies.push_back(std::move(ov));
    }
  auto exportPorts = [&](const std::vector<WaterVolumes::Port>& ports, bool isSink) {
    for(const auto& p : ports) {
      if(!p.persistent)
        continue;
      WaterPortOverride ov;
      ov.id         = p.id;
      ov.isSink     = isSink;
      ov.hasEnabled = true;
      ov.enabled    = p.enabled;
      ov.hasRate    = true;
      ov.rate       = p.rate;
      ov.hasFlow    = true;
      ov.flow       = Vec3f{p.flow.x, p.flow.y, p.flow.z};
      ov.hasRadius  = true;
      ov.radius     = p.radius;
      ov.persistent = true;
      out.ports.push_back(std::move(ov));
      }
    };
  exportPorts(vols.sources(), false);
  exportPorts(vols.sinks(), true);
  return out;
  }

void applyWaterOverridesTo(WaterVolumes& vols, const WaterOverrideState& state) {
  for(const auto& ov : state.bodies) {
    if(ov.reset) {
      vols.resetBody(ov.id, /*immediate=*/true);
      if(!ov.hasLevel && !ov.hasViscosity && !ov.hasFlow)
        continue;
      }
    auto* b = vols.findBody(ov.id);
    if(b == nullptr)
      continue;
    bool appliedAny = false;
    if(ov.hasLevel && std::isfinite(ov.level)) {
      const float clamped = std::clamp(ov.level, b->minLevel, b->maxLevel);
      vols.setBodyLevel(ov.id, clamped, ov.persistent);
      appliedAny = true;
      }
    if(ov.hasViscosity && std::isfinite(ov.viscosity) && ov.viscosity >= 0.f) {
      vols.setBodyViscosity(ov.id, ov.viscosity, ov.persistent);
      appliedAny = true;
      }
    if(ov.hasFlow && isFiniteVec3(ov.flow)) {
      vols.setBodyFlow(ov.id, Tempest::Vec3(ov.flow.x, ov.flow.y, ov.flow.z), ov.persistent);
      appliedAny = true;
      }
    if(!appliedAny)
      vols.setBodyLevel(ov.id, b->level, ov.persistent);
    }
  for(const auto& ov : state.ports) {
    std::optional<bool> en = ov.hasEnabled ? std::optional<bool>(ov.enabled) : std::nullopt;
    std::optional<float> rt = (ov.hasRate && std::isfinite(ov.rate) && ov.rate >= 0.f)
        ? std::optional<float>(ov.rate) : std::nullopt;
    std::optional<Tempest::Vec3> fl = (ov.hasFlow && isFiniteVec3(ov.flow))
        ? std::optional<Tempest::Vec3>(Tempest::Vec3(ov.flow.x, ov.flow.y, ov.flow.z))
        : std::nullopt;
    std::optional<float> rad = (ov.hasRadius && std::isfinite(ov.radius) && ov.radius > 0.f)
        ? std::optional<float>(ov.radius) : std::nullopt;
    vols.setPortState(ov.isSink, ov.id, en, rt, fl, rad, ov.persistent);
    }
  }

void snapshotVolumesToRollback(const WaterVolumes& vols, WaterRollbackSnapshot& snap) {
  snap.bodies.reserve(vols.bodies().size());
  for(const auto& b : vols.bodies())
    snap.bodies.push_back(toBodyState(b));
  snap.sources.reserve(vols.sources().size());
  for(const auto& p : vols.sources())
    snap.sources.push_back(toPortState(p));
  snap.sinks.reserve(vols.sinks().size());
  for(const auto& p : vols.sinks())
    snap.sinks.push_back(toPortState(p));
  snap.valid = true;
  }

void restoreVolumesFromRollback(WaterVolumes& vols, const WaterRollbackSnapshot& snap) {
  for(const auto& b : snap.bodies) {
    vols.setBodyLevel(b.id, b.level, b.persistent, b.ownerTag);
    vols.setBodyFlow(b.id, Tempest::Vec3(b.flow.x, b.flow.y, b.flow.z), b.persistent, b.ownerTag);
    vols.setBodyViscosity(b.id, b.viscosity, b.persistent, b.ownerTag);
    }
  for(const auto& p : snap.sources) {
    vols.setPortState(false, p.id, p.enabled, p.rate,
                      Tempest::Vec3(p.flow.x, p.flow.y, p.flow.z), p.radius, p.persistent, p.ownerTag);
    }
  for(const auto& p : snap.sinks) {
    vols.setPortState(true, p.id, p.enabled, p.rate,
                      Tempest::Vec3(p.flow.x, p.flow.y, p.flow.z), p.radius, p.persistent, p.ownerTag);
    }
  }

bool isTargetingActiveWorld(const ContentRegistry& registry,
                            std::string_view activeWorldA,
                            std::string_view activeWorldB,
                            std::string_view activeWorldC,
                            const std::optional<std::string>& opWorld) {
  if(!opWorld.has_value())
    return true;
  const std::string targetKey = canonicalWorldKey(registry, *opWorld);
  const std::string keyA      = canonicalWorldKey(registry, activeWorldA);
  const std::string keyB      = canonicalWorldKey(registry, activeWorldB);
  const std::string keyC      = canonicalWorldKey(registry, activeWorldC);
  if(!targetKey.empty() &&
     ((!keyA.empty() && targetKey == keyA) ||
      (!keyB.empty() && targetKey == keyB) ||
      (!keyC.empty() && targetKey == keyC)))
    return true;
  return *opWorld == activeWorldA ||
         (!activeWorldB.empty() && *opWorld == activeWorldB) ||
         (!activeWorldC.empty() && *opWorld == activeWorldC);
  }

constexpr float kMaxWaterFlowCmS   = 1.0e5f;
constexpr float kMaxWaterRateCmS   = 1.0e5f;
constexpr float kMaxWaterViscosity = 1.0e4f;
constexpr float kMaxWaterCoordCm   = 1.0e6f;

bool validateWaterOpCommon(const WaterVolumes* activeVols,
                           const ContentRegistry& registry,
                           std::string_view activeWorldA,
                           std::string_view activeWorldB,
                           std::string_view activeWorldC,
                           std::optional<uint32_t> activeOwnerTag,
                           const TxWaterOp& op,
                           std::string& error) {
  if(op.id.empty()) {
    error = "water operation requires non-empty id";
    return false;
    }
  if(op.hasLevel) {
    if(!std::isfinite(op.level)) {
      error = "set_water_level: level must be finite";
      return false;
      }
    if(std::abs(op.level) > kMaxWaterCoordCm) {
      error = "set_water_level: level magnitude exceeds max coordinate limit (1000000 cm)";
      return false;
      }
    }
  if(op.hasFlow) {
    if(!isFiniteVec3(op.flow)) {
      error = "water flow must be a finite vec3";
      return false;
      }
    if(std::fabs(op.flow.x) > kMaxWaterFlowCmS ||
       std::fabs(op.flow.y) > kMaxWaterFlowCmS ||
       std::fabs(op.flow.z) > kMaxWaterFlowCmS) {
      error = "water flow magnitude exceeds max limit (100000 cm/s)";
      return false;
      }
    }
  if(op.hasViscosity) {
    if(!std::isfinite(op.viscosity) || op.viscosity < 0.f) {
      error = "set_water_viscosity: viscosity must be finite and >= 0";
      return false;
      }
    if(op.viscosity > kMaxWaterViscosity) {
      error = "set_water_viscosity: viscosity exceeds max limit (10000)";
      return false;
      }
    }
  if(op.hasRate) {
    if(!std::isfinite(op.rate) || op.rate < 0.f) {
      error = "water port rate must be finite and >= 0";
      return false;
      }
    if(op.rate > kMaxWaterRateCmS) {
      error = "water port rate exceeds max limit (100000 cm/s)";
      return false;
      }
    }
  if(op.hasRadius) {
    if(!std::isfinite(op.radius) || op.radius <= 0.f) {
      error = "water port radius must be finite and > 0";
      return false;
      }
    if(op.radius > kMaxWaterCoordCm) {
      error = "water port radius exceeds max coordinate limit (1000000 cm)";
      return false;
      }
    }
  if(op.world.has_value() && op.world->empty()) {
    error = "water operation world cannot be empty";
    return false;
    }

  const bool activeTarget = isTargetingActiveWorld(registry, activeWorldA, activeWorldB, activeWorldC, op.world);
  if(activeTarget) {
    if(activeVols == nullptr) {
      error = "water volumes unavailable on active world";
      return false;
      }
    switch(op.kind) {
      case TxWaterOp::Kind::SetLevel:
      case TxWaterOp::Kind::SetFlow:
      case TxWaterOp::Kind::SetViscosity:
      case TxWaterOp::Kind::ResetBody: {
        const auto* b = activeVols->findBody(op.id, activeOwnerTag);
        if(b == nullptr) {
          error = "unknown water body '" + op.id + "'";
          return false;
          }
        if(op.kind == TxWaterOp::Kind::SetLevel && (op.level < b->minLevel || op.level > b->maxLevel)) {
          error = "set_water_level: level " + std::to_string(op.level) + " outside [" +
                  std::to_string(b->minLevel) + ", " + std::to_string(b->maxLevel) + "]";
          return false;
          }
        return true;
        }
      case TxWaterOp::Kind::SetSource:
        if(activeVols->findSource(op.id, activeOwnerTag) == nullptr) {
          error = "unknown water source '" + op.id + "'";
          return false;
          }
        return true;
      case TxWaterOp::Kind::SetSink:
        if(activeVols->findSink(op.id, activeOwnerTag) == nullptr) {
          error = "unknown water sink '" + op.id + "'";
          return false;
          }
        return true;
      }
    return false;
    }

  // Inactive world target: must exist in ContentRegistry and require persistent == true (except ResetBody).
  const WorldDef* targetWorld = registry.findWorld(*op.world);
  if(targetWorld == nullptr)
    targetWorld = registry.findWorldByFile(*op.world);
  if(targetWorld == nullptr) {
    error = "unknown target world '" + *op.world + "'";
    return false;
    }
  if(op.kind != TxWaterOp::Kind::ResetBody && !(op.hasPersistent && op.persistent)) {
    error = "water mutation targeting inactive world '" + *op.world + "' requires persistent = true";
    return false;
    }

  switch(op.kind) {
    case TxWaterOp::Kind::SetLevel:
    case TxWaterOp::Kind::SetFlow:
    case TxWaterOp::Kind::SetViscosity:
    case TxWaterOp::Kind::ResetBody: {
      for(const auto& b : targetWorld->water.bodies) {
        if(b.id == op.id) {
          if(op.kind == TxWaterOp::Kind::SetLevel && (op.level < b.minLevel || op.level > b.maxLevel)) {
            error = "set_water_level: level " + std::to_string(op.level) + " outside [" +
                    std::to_string(b.minLevel) + ", " + std::to_string(b.maxLevel) + "]";
            return false;
            }
          return true;
          }
        }
      error = "unknown water body '" + op.id + "' in world '" + *op.world + "'";
      return false;
      }
    case TxWaterOp::Kind::SetSource:
      for(const auto& s : targetWorld->water.sources) {
        if(s.id == op.id)
          return true;
        }
      error = "unknown water source '" + op.id + "' in world '" + *op.world + "'";
      return false;
    case TxWaterOp::Kind::SetSink:
      for(const auto& s : targetWorld->water.sinks) {
        if(s.id == op.id)
          return true;
        }
      error = "unknown water sink '" + op.id + "' in world '" + *op.world + "'";
      return false;
    }
  return false;
  }

template<typename SetBodyFn, typename SetPortFn, typename ResetBodyFn, typename ClearBodyFn>
bool applyWaterOpCommon(WaterVolumes* activeVols,
                        const ContentRegistry& registry,
                        std::string_view activeWorldA,
                        std::string_view activeWorldB,
                        std::string_view activeWorldC,
                        std::optional<uint32_t> activeOwnerTag,
                        std::string_view activeStorageRef,
                        const TxWaterOp& op,
                        SetBodyFn&& setBodyOverride,
                        SetPortFn&& setPortOverride,
                        ResetBodyFn&& resetBodyOverride,
                        ClearBodyFn&& clearBodyOverride,
                        std::string& error) {
  if(!validateWaterOpCommon(activeVols, registry, activeWorldA, activeWorldB, activeWorldC, activeOwnerTag, op, error))
    return false;

  const bool activeTarget = isTargetingActiveWorld(registry, activeWorldA, activeWorldB, activeWorldC, op.world);
  const std::string_view targetRef = activeTarget ? activeStorageRef : std::string_view(*op.world);

  if(activeTarget) {
    if(activeVols == nullptr) {
      error = "water volumes unavailable";
      return false;
      }
    const std::optional<bool> optPersist =
        op.hasPersistent ? std::optional<bool>(op.persistent) : std::nullopt;
    switch(op.kind) {
      case TxWaterOp::Kind::SetLevel: {
        if(!activeVols->setBodyLevel(op.id, op.level, optPersist, activeOwnerTag)) {
          error = "failed to set water level for '" + op.id + "'";
          return false;
          }
        if(const auto* b = activeVols->findBody(op.id, activeOwnerTag)) {
          if(b->persistent) {
            WaterBodyOverride ov;
            ov.id         = op.id;
            ov.hasLevel   = true;
            ov.level      = op.level;
            ov.persistent = true;
            setBodyOverride(targetRef, ov);
            } else if(op.hasPersistent && !op.persistent) {
            clearBodyOverride(targetRef, op.id);
            }
          }
        return true;
        }
      case TxWaterOp::Kind::SetFlow: {
        if(!activeVols->setBodyFlow(op.id, Tempest::Vec3(op.flow.x, op.flow.y, op.flow.z), optPersist, activeOwnerTag)) {
          error = "failed to set water flow for '" + op.id + "'";
          return false;
          }
        if(const auto* b = activeVols->findBody(op.id, activeOwnerTag)) {
          if(b->persistent) {
            WaterBodyOverride ov;
            ov.id         = op.id;
            ov.hasFlow    = true;
            ov.flow       = op.flow;
            ov.persistent = true;
            setBodyOverride(targetRef, ov);
            } else if(op.hasPersistent && !op.persistent) {
            clearBodyOverride(targetRef, op.id);
            }
          }
        return true;
        }
      case TxWaterOp::Kind::SetViscosity: {
        if(!activeVols->setBodyViscosity(op.id, op.viscosity, optPersist, activeOwnerTag)) {
          error = "failed to set water viscosity for '" + op.id + "'";
          return false;
          }
        if(const auto* b = activeVols->findBody(op.id, activeOwnerTag)) {
          if(b->persistent) {
            WaterBodyOverride ov;
            ov.id           = op.id;
            ov.hasViscosity = true;
            ov.viscosity    = op.viscosity;
            ov.persistent   = true;
            setBodyOverride(targetRef, ov);
            } else if(op.hasPersistent && !op.persistent) {
            clearBodyOverride(targetRef, op.id);
            }
          }
        return true;
        }
      case TxWaterOp::Kind::SetSource:
      case TxWaterOp::Kind::SetSink: {
        const bool isSink = (op.kind == TxWaterOp::Kind::SetSink);
        const std::optional<bool> optEn =
            op.hasEnabled ? std::optional<bool>(op.enabled) : std::nullopt;
        const std::optional<float> optRate =
            op.hasRate ? std::optional<float>(op.rate) : std::nullopt;
        const std::optional<Tempest::Vec3> optFlow =
            op.hasFlow ? std::optional<Tempest::Vec3>(Tempest::Vec3(op.flow.x, op.flow.y, op.flow.z)) : std::nullopt;
        const std::optional<float> optRad =
            op.hasRadius ? std::optional<float>(op.radius) : std::nullopt;
        if(!activeVols->setPortState(isSink, op.id, optEn, optRate, optFlow, optRad, optPersist, activeOwnerTag)) {
          error = "failed to update water port '" + op.id + "'";
          return false;
          }
        const auto* p = isSink ? activeVols->findSink(op.id, activeOwnerTag)
                               : activeVols->findSource(op.id, activeOwnerTag);
        if(p != nullptr && (p->persistent || (op.hasPersistent && !op.persistent))) {
          WaterPortOverride ov;
          ov.id         = op.id;
          ov.isSink     = isSink;
          ov.hasEnabled = op.hasEnabled;
          ov.enabled    = op.enabled;
          ov.hasRate    = op.hasRate;
          ov.rate       = op.rate;
          ov.hasFlow    = op.hasFlow;
          ov.flow       = op.flow;
          ov.hasRadius  = op.hasRadius;
          ov.radius     = op.radius;
          ov.persistent = p->persistent;
          setPortOverride(targetRef, ov);
          }
        return true;
        }
      case TxWaterOp::Kind::ResetBody: {
        if(!activeVols->resetBody(op.id, /*immediate=*/false, activeOwnerTag)) {
          error = "failed to reset water body '" + op.id + "'";
          return false;
          }
        clearBodyOverride(targetRef, op.id);
        return true;
        }
      }
    return false;
    }

  // Inactive target world: update persistent override or tombstone.
  switch(op.kind) {
    case TxWaterOp::Kind::SetLevel:
    case TxWaterOp::Kind::SetFlow:
    case TxWaterOp::Kind::SetViscosity: {
      WaterBodyOverride ov;
      ov.id           = op.id;
      ov.hasLevel     = op.hasLevel;
      ov.level        = op.level;
      ov.hasFlow      = op.hasFlow;
      ov.flow         = op.flow;
      ov.hasViscosity = op.hasViscosity;
      ov.viscosity    = op.viscosity;
      ov.persistent   = true;
      setBodyOverride(targetRef, ov);
      return true;
      }
    case TxWaterOp::Kind::SetSource:
    case TxWaterOp::Kind::SetSink: {
      WaterPortOverride ov;
      ov.id         = op.id;
      ov.isSink     = (op.kind == TxWaterOp::Kind::SetSink);
      ov.hasEnabled = op.hasEnabled;
      ov.enabled    = op.enabled;
      ov.hasRate    = op.hasRate;
      ov.rate       = op.rate;
      ov.hasFlow    = op.hasFlow;
      ov.flow       = op.flow;
      ov.hasRadius  = op.hasRadius;
      ov.radius     = op.radius;
      ov.persistent = true;
      setPortOverride(targetRef, ov);
      return true;
      }
    case TxWaterOp::Kind::ResetBody:
      resetBodyOverride(targetRef, op.id);
      return true;
    }
  return false;
  }

} // namespace

// --- RealWorldAdapter ---

EntityId RealWorldAdapter::heroId() const {
  if(const auto* pl = wrld.player())
    return pl->entityId();
  return EntityId{};
  }

EntityId RealWorldAdapter::solePlayerId() const {
  if(const auto* player = wrld.solePlayer())
    return player->entityId();
  return {};
  }

bool RealWorldAdapter::entityExists(EntityId id) const {
  return wrld.findNpcByEntityId(id) != nullptr ||
         wrld.findInteractiveByEntityId(id) != nullptr ||
         wrld.findItemByEntityId(id) != nullptr;
  }

size_t RealWorldAdapter::itemCount(EntityId entity, std::string_view canonicalItemId,
                                   std::optional<float> minQuality,
                                   std::optional<float> minTemperature) const {
  const auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr)
    return 0;
  const auto rtId = wrld.contentRegistry().runtimeIdOfItem(canonicalItemId);
  if(!rtId.has_value())
    return 0;
  size_t total = 0;
  for(auto it = npc->inventory().iterator(Inventory::T_Inventory); it.isValid(); ++it) {
    if(it->clsId() != size_t(*rtId))
      continue;
    if(!matchesPropsFilter(it->props(), minQuality, minTemperature))
      continue;
    total += it.count();
    }
  return total;
  }

int64_t RealWorldAdapter::goldCount(EntityId entity) const {
  const auto* npc = wrld.findNpcByEntityId(entity);
  return npc ? int64_t(npc->inventory().goldCount()) : 0;
  }

int32_t RealWorldAdapter::attribute(EntityId entity, std::string_view attrName) const {
  auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr)
    return 0;
  if(attrName == "xp")
    return npc->handle().exp;
  if(attrName == "lp")
    return npc->handle().lp;
  if(const auto attr = parseAttribute(attrName))
    return npc->attribute(*attr);
  return 0;
  }

std::optional<ItemInstanceProps> RealWorldAdapter::itemProps(EntityId entity, ItemUid uid) const {
  const auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr)
    return std::nullopt;
  const auto* item = npc->inventory().findByUid(uid);
  if(item == nullptr || item->props() == nullptr)
    return std::nullopt;
  return *item->props();
  }

std::string RealWorldAdapter::canonicalItemIdOf(EntityId entity, ItemUid uid) const {
  const auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr)
    return {};
  const auto* item = npc->inventory().findByUid(uid);
  if(item == nullptr || item->clsId() > std::numeric_limits<uint32_t>::max())
    return {};
  if(const auto* arch = wrld.contentRegistry().findItemByRuntimeId(uint32_t(item->clsId())))
    return arch->id;
  return {};
  }

bool RealWorldAdapter::consumeItem(EntityId entity, std::string_view canonicalItemId, uint32_t count,
                                   std::optional<float> minQuality, std::optional<float> minTemperature) {
  auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr || count == 0)
    return false;
  const auto rtId = wrld.contentRegistry().runtimeIdOfItem(canonicalItemId);
  if(!rtId.has_value())
    return false;

  std::vector<std::pair<ItemUid, size_t>> matching;
  for(auto it = npc->inventory().iterator(Inventory::T_Inventory); it.isValid(); ++it) {
    if(it->clsId() != size_t(*rtId))
      continue;
    if(!matchesPropsFilter(it->props(), minQuality, minTemperature))
      continue;
    matching.emplace_back(it->uid(), it.count());
    }

  uint32_t remaining = count;
  for(const auto& [uid, avail] : matching) {
    if(remaining == 0)
      break;
    const uint32_t take = uint32_t(std::min<size_t>(remaining, avail));
    npc->delItemByUid(uid, take);
    remaining -= take;
    }
  return remaining == 0;
  }

ItemUid RealWorldAdapter::giveItem(EntityId entity, std::string_view canonicalItemId, uint32_t count,
                                   const std::optional<ItemInstanceProps>& props) {
  auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr || count == 0)
    return ItemUid{};
  const auto rtId = wrld.contentRegistry().runtimeIdOfItem(canonicalItemId);
  if(!rtId.has_value())
    return ItemUid{};
  const auto* arch = wrld.contentRegistry().findItemByRuntimeId(*rtId);
  if(arch != nullptr && arch->disabled)
    return ItemUid{};

  if(!props.has_value() || props->empty()) {
    Item* added = npc->addItem(size_t(*rtId), count);
    return added ? added->uid() : ItemUid{};
    }

  auto item = std::make_unique<Item>(wrld, size_t(*rtId), Item::T_Inventory);
  item->setCount(count);
  ItemInstanceProps merged = *props;
  if(arch != nullptr && !arch->stackable)
    merged.unique = true;
  item->setProps(std::move(merged));
  Item* added = npc->addItem(std::move(item));
  return added ? added->uid() : ItemUid{};
  }

bool RealWorldAdapter::setItemProps(EntityId entity, ItemUid uid, const ItemInstanceProps& props) {
  auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr)
    return false;
  auto* item = npc->getItemByUid(uid);
  if(item == nullptr)
    return false;
  item->setProps(props);
  return true;
  }

bool RealWorldAdapter::modifyGold(EntityId entity, int64_t delta) {
  auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr)
    return false;
  const size_t goldId = wrld.rules().goldItemId();
  if(delta > 0) {
    return npc->addItem(goldId, size_t(delta)) != nullptr;
    }
  if(delta < 0) {
    const uint64_t need = uint64_t(-delta);
    if(npc->inventory().goldCount() < need)
      return false;
    npc->delItem(goldId, uint32_t(need));
    }
  return true;
  }

bool RealWorldAdapter::addXp(EntityId entity, int32_t amount) {
  auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr || amount < 0)
    return false;
  if(amount > 0)
    npc->mutableHandle().exp += amount;
  return true;
  }

bool RealWorldAdapter::modifyAttr(EntityId entity, std::string_view attrName, int32_t delta) {
  auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr)
    return false;
  if(attrName == "lp") {
    const int32_t nextLp = std::max<int32_t>(0, npc->handle().lp + delta);
    if(nextLp != npc->handle().lp)
      npc->mutableHandle().lp = nextLp;
    return true;
    }
  const auto attr = parseAttribute(attrName);
  if(!attr.has_value())
    return false;
  npc->changeAttribute(*attr, delta, false);
  return true;
  }

void RealWorldAdapter::showToast(std::string_view message) {
  GameHost::inst().emitPrint(message);
  }

EntityId RealWorldAdapter::npcBySymbol(std::string_view symbol) const {
  if(symbol.empty())
    return EntityId{};
  if(symbol == "PLAYER" || symbol == "PC_HERO")
    return heroId();
  const size_t idx = wrld.rules().findSymbolIndex(symbol);
  if(idx == size_t(-1))
    return EntityId{};
  if(const auto* npc = wrld.findNpcByInstance(idx))
    return npc->entityId();
  return EntityId{};
  }

std::string RealWorldAdapter::npcSymbol(EntityId entity) const {
  const auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr)
    return {};
  return std::string(wrld.npcSymbolName(npc));
  }

uint64_t RealWorldAdapter::gameTimeMs() const {
  return wrld.tickCount();
  }

std::optional<ActiveWeaponInfo> RealWorldAdapter::activeWeapon(EntityId entity) const {
  auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr)
    return std::nullopt;
  const auto* w = npc->activeWeapon();
  if(w == nullptr)
    w = npc->currentMeleeWeapon();
  if(w == nullptr)
    return std::nullopt;
  ActiveWeaponInfo info;
  info.uid = w->uid();
  if(w->clsId() <= std::numeric_limits<uint32_t>::max()) {
    if(const auto* arch = wrld.contentRegistry().findItemByRuntimeId(uint32_t(w->clsId())))
      info.itemId = arch->id;
    }
  if(const auto* p = w->props())
    info.props = *p;
  return info;
  }

void RealWorldAdapter::syncQuest(const QuestRuntimeState& quest, std::string_view newEntry) {
  wrld.syncModQuest(quest, newEntry);
  }

bool RealWorldAdapter::setRoutine(EntityId entity, std::string_view routineName) {
  auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr || routineName.empty())
    return false;
  return wrld.setModNpcRoutine(*npc, routineName);
  }

void RealWorldAdapter::playDialogLines(EntityId player, EntityId npc, const std::vector<DialogLineDef>& lines) {
  Npc* plObj  = wrld.findNpcByEntityId(player);
  Npc* npcObj = wrld.findNpcByEntityId(npc);
  const std::string speakerName = npcObj ? std::string(npcObj->displayName()) : "NPC";

  static int s_dialogOrder = 0;
  if((plObj == nullptr || !plObj->haveOutput()) && (npcObj == nullptr || !npcObj->haveOutput()))
    s_dialogOrder = 0;

  for(const auto& line : lines) {
    Npc* speaker  = line.hero ? plObj : npcObj;
    Npc* listener = line.hero ? npcObj : plObj;
    if(!line.anim.empty() && speaker != nullptr)
      speaker->aiPush(AiQueue::aiPlayAnim(line.anim));
    if(!line.audio.empty() && speaker != nullptr && listener != nullptr) {
      speaker->aiPush(AiQueue::aiOutput(*listener, line.audio, s_dialogOrder++));
      if(wrld.rules().messageByName(line.audio).empty() && !line.text.empty()) {
        const std::string prefix = line.hero ? "Hero: " : (speakerName + ": ");
        GameHost::inst().emitPrint(prefix + line.text);
        }
      } else {
      if(!line.audio.empty())
        playSound(line.audio, speaker ? std::optional<Vec3f>(Vec3f{speaker->position().x, speaker->position().y, speaker->position().z}) : std::nullopt);
      if(!line.text.empty()) {
        const std::string prefix = line.hero ? "Hero: " : (speakerName + ": ");
        GameHost::inst().emitPrint(prefix + line.text);
        }
      }
    }
  }

void RealWorldAdapter::notifyModFact(const ModFact& fact) {
  GameHost::inst().emitModFact(fact);
  }

void RealWorldAdapter::notifyCatalogChanged() {
  GameHost::inst().emitModCatalogChanged();
  }

void RealWorldAdapter::showPanel(const PanelSpec& spec) {
  GameHost::inst().showModPanel(spec);
  }

void RealWorldAdapter::closePanel() {
  GameHost::inst().closeModPanel();
  }

void RealWorldAdapter::setHudWidget(const HudWidgetSpec& spec) {
  GameHost::inst().setModHud(spec);
  }

void RealWorldAdapter::removeHudWidget(std::string_view id) {
  GameHost::inst().removeModHud(id);
  }

void RealWorldAdapter::clearModHud(std::string_view modId) {
  GameHost::inst().clearModHud(modId);
  }

std::optional<EntityPose> RealWorldAdapter::entityPos(EntityId entity) const {
  if(const auto* npc = wrld.findNpcByEntityId(entity)) {
    const auto p = npc->position();
    return EntityPose{p.x, p.y, p.z, npc->rotation()};
    }
  if(const auto* it = wrld.findItemByEntityId(entity)) {
    const auto p = it->position();
    return EntityPose{p.x, p.y, p.z, 0.f};
    }
  if(const auto* mob = wrld.findInteractiveByEntityId(entity)) {
    const auto p = mob->position();
    return EntityPose{p.x, p.y, p.z, 0.f};
    }
  return std::nullopt;
  }

std::vector<EntityId> RealWorldAdapter::entitiesInRadius(Vec3f center, float radiusCm) const {
  std::vector<EntityId> out;
  if(radiusCm <= 0.f)
    return out;
  wrld.detectNpc(Tempest::Vec3{center.x, center.y, center.z}, radiusCm, [&](Npc& npc) {
    out.push_back(npc.entityId());
    });
  return out;
  }

TimeOfDay RealWorldAdapter::timeOfDay() const {
  const auto t = wrld.time();
  return TimeOfDay{int32_t(t.day()), int32_t(t.hour()), int32_t(t.minute())};
  }

std::string_view RealWorldAdapter::worldId() const {
  return wrld.storyWorld();
  }

int32_t RealWorldAdapter::levelOf(EntityId entity) const {
  const bool allowZero = wrld.contentRegistry().rules().progression.allowLevelZero;
  if(const auto* npc = wrld.findNpcByEntityId(entity))
    return allowZero ? npc->level() : std::max<int32_t>(1, npc->level());
  return allowZero ? 0 : 1;
  }

bool RealWorldAdapter::setLevel(EntityId entity, int32_t newLevel, int32_t lpDelta, int32_t hpDelta) {
  auto* npc = wrld.findNpcByEntityId(entity);
  const auto& rules = wrld.contentRegistry().rules();
  const int32_t minLevel = rules.progression.allowLevelZero ? 0 : 1;
  if(npc == nullptr || newLevel < minLevel)
    return false;
  const int32_t nextExpNext = std::max<int32_t>(1, rules.xpRequiredForLevel(newLevel + 1));
  const auto& cur = npc->handle();
  if(cur.level != newLevel || cur.exp_next != nextExpNext || lpDelta != 0) {
    auto& h = npc->mutableHandle();
    h.level    = newLevel;
    h.exp_next = nextExpNext;
    h.lp      += lpDelta;
    }
  if(hpDelta != 0) {
    npc->changeAttribute(ATR_HITPOINTSMAX, hpDelta, false);
    npc->changeAttribute(ATR_HITPOINTS, hpDelta, false);
    }
  return true;
  }

EntityId RealWorldAdapter::spawnNpc(std::string_view archetypeId, std::optional<Vec3f> pos, std::string_view waypoint) {
  const auto* npcArch = wrld.contentRegistry().findNpc(archetypeId);
  if(npcArch != nullptr && npcArch->disabled)
    return EntityId{};
  const size_t sym = wrld.rules().findSymbolIndex(archetypeId);
  if(sym == size_t(-1))
    return EntityId{};
  Npc* spawned = nullptr;
  if(pos.has_value())
    spawned = wrld.addNpc(sym, Tempest::Vec3{pos->x, pos->y, pos->z});
  else if(!waypoint.empty())
    spawned = wrld.addNpc(sym, waypoint);
  if(spawned == nullptr)
    return EntityId{};

  // ModGameRules::initializeInstanceNpc already populates equipment & inventory during World::addNpc.
  if(npcArch != nullptr && dynamic_cast<const ModGameRules*>(&wrld.rules()) == nullptr && sym < ContentRegistry::ModNpcIdBase) {
    for(const auto& itemId : npcArch->equipment) {
      if(const auto* itemArch = wrld.contentRegistry().findItem(itemId); itemArch != nullptr && !itemArch->disabled) {
        if(auto* it = spawned->addItem(itemArch->runtimeId, 1))
          spawned->useItem(it->clsId(), Item::NSLOT, true);
        }
      }
    for(const auto& inv : npcArch->inventory) {
      if(const auto* itemArch = wrld.contentRegistry().findItem(inv.itemId); itemArch != nullptr && !itemArch->disabled)
        spawned->addItem(itemArch->runtimeId, inv.count);
      }
    }
  return spawned->entityId();
  }

bool RealWorldAdapter::despawnNpc(EntityId entity) {
  auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr || npc->isPlayer())
    return false;
  wrld.removeNpc(*npc);
  return true;
  }

ItemUid RealWorldAdapter::spawnItem(std::string_view canonicalItemId, Vec3f pos, uint32_t count) {
  const auto* arch = wrld.contentRegistry().findItem(canonicalItemId);
  if(arch == nullptr || arch->disabled || count == 0)
    return ItemUid{};
  auto* item = wrld.addItem(size_t(arch->runtimeId), Tempest::Vec3{pos.x, pos.y, pos.z});
  if(item == nullptr)
    return ItemUid{};
  if(count > 1)
    item->setCount(count);
  return item->uid();
  }

ItemUid RealWorldAdapter::spawnItemAtPoint(std::string_view canonicalItemId, std::string_view waypoint, uint32_t count) {
  if(waypoint.empty() || count == 0)
    return ItemUid{};
  const auto* arch = wrld.contentRegistry().findItem(canonicalItemId);
  size_t sym = size_t(-1);
  if(arch != nullptr) {
    if(arch->disabled)
      return ItemUid{};
    sym = size_t(arch->runtimeId);
    } else {
    sym = wrld.rules().findSymbolIndex(canonicalItemId);
    }
  if(sym == size_t(-1))
    return ItemUid{};
  auto* item = wrld.addItem(sym, waypoint);
  if(item == nullptr)
    return ItemUid{};
  if(count > 1)
    item->setCount(count);
  return item->uid();
  }

bool RealWorldAdapter::playVideo(std::string_view videoName, bool skippable) {
  if(videoName.empty())
    return false;
  GameHost::inst().emitVideo(videoName, skippable);
  return true;
  }

bool RealWorldAdapter::callStoryIr(std::string_view fnName, EntityId self, EntityId other,
                                   const std::vector<int32_t>& intArgs) {
  if(fnName.empty())
    return false;
  auto* mr = dynamic_cast<ModGameRules*>(&wrld.rules());
  if(mr == nullptr)
    return false;
  auto* sp = mr->storyPrograms();
  if(sp == nullptr || !sp->isLoaded())
    return false;
  Npc* selfNpc  = self.valid() ? wrld.findNpcByEntityId(self) : wrld.player();
  Npc* otherNpc = other.valid() ? wrld.findNpcByEntityId(other) : nullptr;
  std::vector<storygraph::StoryArgument> args;
  args.reserve(intArgs.size());
  for(int32_t v : intArgs)
    args.push_back(v);
  auto run = [&] { return sp->callStoryFunction(fnName, selfNpc, otherNpc, args).ok; };
  // World entry runs before the session is attached to Gothic. Ask before the
  // stock script spawns actors and consumes its one-shot chapter flags.
  if(!sp->bindings().chapterTransition.empty() && fnName == sp->bindings().chapterTransition && intArgs.size() == 2) {
    if(auto* host = wrld.modHost()) {
      return host->enterChapter(*this, mr->storyChapterValue(), intArgs.front(), [&] {
        const bool ok = run();
        sp->finishChapterChange();
        return ok;
        });
      }
    }
  return run();
  }

bool RealWorldAdapter::killNpc(EntityId entity) {
  auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr || npc->isDead())
    return false;
  if(npc->handle().flags != NpcFlag(0))
    npc->mutableHandle().flags = NpcFlag(0);
  const int32_t hp = npc->attribute(ATR_HITPOINTS);
  if(hp > 0)
    npc->changeAttribute(ATR_HITPOINTS, -hp, false);
  if(const ScriptFn deadFn = wrld.rules().findFunction("ZS_DEAD"); deadFn.isValid())
    npc->startState(deadFn, {});
  return true;
  }

std::optional<int32_t> RealWorldAdapter::storyConst(std::string_view name) const {
  if(name.empty())
    return std::nullopt;
  if(const auto c = wrld.rules().intConstant(name))
    return c;
  if(const auto* mr = dynamic_cast<const ModGameRules*>(&wrld.rules())) {
    if(const auto* sp = mr->storyPrograms(); sp != nullptr && sp->isLoaded())
      return sp->symbolIndex(name);
    }
  return std::nullopt;
  }

bool RealWorldAdapter::canTeleport(EntityId entity, std::optional<Vec3f> pos, std::string_view waypoint) const {
  auto* npc=wrld.findNpcByEntityId(entity);
  if(!npc)
    return false;
  Tempest::Vec3 dst;
  if(pos) {
    dst={pos->x,pos->y,pos->z};
    if(!std::isfinite(dst.x) || !std::isfinite(dst.y) || !std::isfinite(dst.z))
      return false;
    }
  else {
    auto* point=wrld.findPoint(waypoint,true);
    if(!point)
      return false;
    dst=point->groundPos;
    }
  return !npc->isPlayer() || wrld.canTeleportImmediately(dst);
  }

bool RealWorldAdapter::teleportEntity(EntityId entity, std::optional<Vec3f> pos, std::string_view waypoint,
                                      std::optional<float> yaw) {
  auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr)
    return false;
  Tempest::Vec3 dst{};
  if(pos.has_value()) {
    dst = Tempest::Vec3{pos->x, pos->y, pos->z};
    } else if(!waypoint.empty()) {
    const auto* wp = wrld.findPoint(waypoint, true);
    if(wp == nullptr)
      return false;
    dst = wp->groundPos;
    } else {
    return false;
    }
  npc->setPosition(dst);
  if(yaw.has_value())
    npc->setDirection(*yaw);
  npc->updateTransform();
  return true;
  }

bool RealWorldAdapter::setTime(int32_t hour, int32_t minute) {
  wrld.setDayTime(hour, minute);
  return true;
  }

bool RealWorldAdapter::setWeather(std::string_view weather) {
  // Weather state is stored and accepted by the runtime (visual sky/precipitation hooks read it in R4).
  return weather == "clear" || weather == "rain" || weather == "snow";
  }

bool RealWorldAdapter::setCameraMode(std::string_view mode) {
  auto* cam = GameServices::inst().camera();
  if(cam == nullptr)
    return true; // Headless world has no active camera; accept cleanly.
  if(mode == "normal") {
    cam->setMarvinMode(Camera::M_Normal);
    cam->setFirstPerson(false);
    cam->setMode(Camera::Normal);
    return true;
    }
  if(mode == "first_person") {
    cam->setMarvinMode(Camera::M_Normal);
    cam->setFirstPerson(true);
    cam->setMode(Camera::FirstPerson);
    return true;
    }
  if(mode == "dialog") {
    cam->setMarvinMode(Camera::M_Normal);
    cam->setMode(Camera::Dialog);
    return true;
    }
  if(mode == "free") {
    cam->setMarvinMode(Camera::M_Free);
    return true;
    }
  return false;
  }

bool RealWorldAdapter::playSound(std::string_view soundName, std::optional<Vec3f> /*pos*/) {
  if(soundName.empty())
    return false;
  if(auto* sfx = GameHost::inst().loadSoundFx(soundName)) {
    const auto sample = sfx->selectSample();
    if(sample.sound != nullptr)
      GameHost::inst().emitGlobalSound(*sample.sound);
    }
  return true;
  }

int32_t RealWorldAdapter::guild(EntityId entity) const {
  const auto* npc = wrld.findNpcByEntityId(entity);
  return npc != nullptr ? int32_t(npc->guild()) : 0;
  }

bool RealWorldAdapter::isPlayer(EntityId entity) const {
  const auto* npc = wrld.findNpcByEntityId(entity);
  return npc != nullptr && npc->isPlayer();
  }

bool RealWorldAdapter::isDead(EntityId entity) const {
  const auto* npc = wrld.findNpcByEntityId(entity);
  return npc != nullptr && npc->isDead();
  }

bool RealWorldAdapter::isUnconscious(EntityId entity) const {
  const auto* npc = wrld.findNpcByEntityId(entity);
  return npc != nullptr && npc->isUnconscious();
  }

int32_t RealWorldAdapter::talent(EntityId entity, int32_t talentId) const {
  const auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr || talentId < 0 || talentId >= TALENT_MAX_G2)
    return 0;
  const auto t = static_cast<Talent>(talentId);
  if(t == TALENT_1H || t == TALENT_2H || t == TALENT_BOW || t == TALENT_CROSSBOW)
    return npc->hitChance(t);
  return npc->talentSkill(t);
  }

int32_t RealWorldAdapter::npcFlag(EntityId entity) const {
  const auto* npc = wrld.findNpcByEntityId(entity);
  return npc != nullptr ? int32_t(npc->handle().flags) : 0;
  }

bool RealWorldAdapter::hasTransform(EntityId entity) const {
  const auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr)
    return false;
  return transformedEntities.find(entity.raw) != transformedEntities.end() ||
         npc->hasStateFlag(BS_MOD_TRANSFORMED) || npc->isTransformed();
  }

bool RealWorldAdapter::modifyTalent(EntityId entity, int32_t talentId, int32_t delta) {
  auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr || talentId < 0 || talentId >= TALENT_MAX_G2)
    return false;
  const auto t = static_cast<Talent>(talentId);
  if((t == TALENT_1H || t == TALENT_2H || t == TALENT_BOW || t == TALENT_CROSSBOW) &&
     size_t(t) < NpcRecord::hitchance_count) {
    const int32_t cur = npc->handle().hitchance[t];
    const int32_t hc  = std::max<int32_t>(0, cur + delta);
    if(hc != cur)
      npc->mutableHandle().hitchance[t] = hc;
    const int32_t skill = (hc >= 60) ? 2 : (hc >= 30 ? 1 : 0);
    npc->setTalentSkill(t, skill);
    return true;
    }
  const int32_t next = std::max<int32_t>(0, npc->talentSkill(t) + delta);
  npc->setTalentSkill(t, next);
  return true;
  }

bool RealWorldAdapter::playVfx(std::string_view fxName, EntityId origin, EntityId target,
                               int32_t /*level*/, int32_t /*damage*/, int32_t /*damageType*/,
                               bool /*isProjectile*/) {
  if(fxName.empty())
    return false;
  const VisualFx* vfx = GameServices::inst().loadVisualFx(fxName);
  if(vfx == nullptr)
    return false;
  auto* src = wrld.findNpcByEntityId(origin.valid() ? origin : heroId());
  auto* dst = wrld.findNpcByEntityId(target.valid() ? target : (origin.valid() ? origin : heroId()));
  if(src == nullptr || dst == nullptr)
    return false;
  src->startEffect(*dst, *vfx);
  return true;
  }

bool RealWorldAdapter::playAnim(EntityId entity, std::string_view animName) {
  auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr || animName.empty())
    return false;
  npc->playAnimByName(animName, BS_NONE, false);
  return true;
  }

bool RealWorldAdapter::standup(EntityId entity, bool forceQuick) {
  auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr)
    return false;
  npc->aiPush(forceQuick ? AiQueue::aiStandupQuick() : AiQueue::aiStandup());
  return true;
  }

bool RealWorldAdapter::printScreen(std::string_view msg, int32_t posX, int32_t posY,
                                   std::string_view font, int32_t timeSec) {
  if(screenHandler && screenHandler(msg, posX, posY, font, timeSec))
    return true;
  GameHost::inst().emitPrint(msg);
  return true;
  }

bool RealWorldAdapter::showDocument(const DocumentOpenSpec& spec) {
  if(docHandler)
    return docHandler(spec);
  if(Npc* pl = wrld.player())
    return wrld.rules().openModDocument(*pl, spec);
  return false;
  }

bool RealWorldAdapter::transformNpc(EntityId entity, std::string_view npcSymbol) {
  auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr || npcSymbol.empty())
    return false;
  const size_t sym = wrld.rules().findSymbolIndex(npcSymbol);
  if(sym == size_t(-1))
    return false;
  if(npc->transformInto(sym)) {
    transformedEntities.insert(entity.raw);
    return true;
    }
  return false;
  }

bool RealWorldAdapter::transformBack(EntityId entity) {
  auto* npc = wrld.findNpcByEntityId(entity);
  if(npc == nullptr)
    return false;
  npc->transformBack();
  transformedEntities.erase(entity.raw);
  return true;
  }

std::optional<int32_t> RealWorldAdapter::currentChapter() const {
  return wrld.rules().storyChapterValue();
  }

bool RealWorldAdapter::knowsStockDialog(std::string_view dialogId) const {
  return wrld.rules().hasKnownDialog(dialogId);
  }

void RealWorldAdapter::onChapterChanged(int32_t chapter, const ChapterDef* def) {
  if(auto* mr = dynamic_cast<ModGameRules*>(&wrld.rules())) {
    if(auto* sp = mr->storyPrograms())
      sp->commitChapter(chapter);
    }
  if(def != nullptr && !def->disabled)
    GameHost::inst().introduceChapter(def->title, def->subtitle, def->image, def->sound, def->durationMs);
  else
    GameHost::inst().introduceChapter("Chapter " + std::to_string(chapter), "", "", "", 6000);
  }

bool RealWorldAdapter::fireTrigger(std::string_view triggerFn) {
  if(triggerFn.empty())
    return false;
  if(triggerHandler)
    return triggerHandler(triggerFn);
  wrld.rules().invokeWorldTrigger(triggerFn);
  return true;
  }

std::string_view RealWorldAdapter::resolveString(std::string_view id) const {
  if(id.empty())
    return {};
  if(auto msg = wrld.rules().messageByName(id); !msg.empty())
    return msg;
  if(auto sym = wrld.rules().stringSymbol(id); !sym.empty())
    return sym;
  return {};
  }

bool RealWorldAdapter::reloadModData(std::string& report) {
  if(reloadDataHandler)
    return reloadDataHandler(report);
  return GameHost::inst().reloadModData(report);
  }

WaterQuerySample RealWorldAdapter::waterAt(float xCm, float yCm, float zCm) const {
  WaterQuerySample out;
  const DynamicWorld* phys = wrld.physic();
  if(phys == nullptr || !std::isfinite(xCm) || !std::isfinite(yCm) || !std::isfinite(zCm))
    return out;
  const Tempest::Vec3 pos(xCm, yCm, zCm);
  const auto vol = phys->waterVolumes().sample(pos);
  const auto ray = phys->waterRay(pos, 0.f);
  if(vol.insideHoriz) {
    if(ray.hasCol && std::isfinite(ray.wdepth) && ray.wdepth > vol.surfaceY + 1e-3f) {
      out.submerged   = (ray.wdepth >= yCm);
      out.hasSurfaceY = true;
      out.surfaceY    = ray.wdepth;
      out.depth       = out.submerged ? std::max(0.f, ray.wdepth - yCm) : 0.f;
      if(out.submerged) {
        const auto vel = phys->waterVelocityAt(pos, out.surfaceY);
        out.flow       = Vec3f{vel.velocityMs.x * 100.f, vel.velocityMs.y * 100.f, vel.velocityMs.z * 100.f};
        out.viscosity  = vel.viscosity;
        }
      out.bodyId = vol.submerged ? std::string(phys->waterVolumes().bodyIdAt(vol.bodyIndex)) : std::string{};
      return out;
      }
    out.submerged   = vol.submerged;
    out.hasSurfaceY = true;
    out.surfaceY    = vol.surfaceY;
    out.depth       = vol.depth;
    if(out.submerged) {
      const auto vel = phys->waterVelocityAt(pos, out.surfaceY);
      out.flow       = Vec3f{vel.velocityMs.x * 100.f, vel.velocityMs.y * 100.f, vel.velocityMs.z * 100.f};
      out.viscosity  = vel.viscosity;
      } else {
      out.flow       = Vec3f{vol.flowCmS.x, vol.flowCmS.y, vol.flowCmS.z};
      out.viscosity  = vol.viscosity;
      }
    out.bodyId = std::string(phys->waterVolumes().bodyIdAt(vol.bodyIndex));
    return out;
    }
  if(!ray.hasCol || !std::isfinite(ray.wdepth))
    return out;
  out.submerged   = (ray.wdepth >= yCm);
  out.hasSurfaceY = true;
  out.surfaceY    = ray.wdepth;
  out.depth       = out.submerged ? std::max(0.f, ray.wdepth - yCm) : 0.f;
  if(out.submerged) {
    const auto vel = phys->waterVelocityAt(pos, out.surfaceY);
    out.flow       = Vec3f{vel.velocityMs.x * 100.f, vel.velocityMs.y * 100.f, vel.velocityMs.z * 100.f};
    out.viscosity  = vel.viscosity;
    }
  return out;
  }

std::optional<WaterBodyState> RealWorldAdapter::waterBody(std::string_view bodyId) const {
  const DynamicWorld* phys = wrld.physic();
  if(phys == nullptr)
    return std::nullopt;
  const auto& vols = phys->waterVolumes();
  const uint32_t pref = wrld.hasJoinedPass() ? wrld.activeRegionOwnerTag() : 0u;
  if(const auto* b = vols.findBody(bodyId, pref))
    return toBodyState(*b);
  if(wrld.hasJoinedPass()) {
    if(const auto* b = vols.findBody(bodyId, pref == 1u ? 0u : 1u))
      return toBodyState(*b);
    }
  return std::nullopt;
  }

std::optional<WaterPortState> RealWorldAdapter::waterSource(std::string_view sourceId) const {
  const DynamicWorld* phys = wrld.physic();
  if(phys == nullptr)
    return std::nullopt;
  const auto& vols = phys->waterVolumes();
  const uint32_t pref = wrld.hasJoinedPass() ? wrld.activeRegionOwnerTag() : 0u;
  if(const auto* p = vols.findSource(sourceId, pref))
    return toPortState(*p);
  if(wrld.hasJoinedPass()) {
    if(const auto* p = vols.findSource(sourceId, pref == 1u ? 0u : 1u))
      return toPortState(*p);
    }
  return std::nullopt;
  }

std::optional<WaterPortState> RealWorldAdapter::waterSink(std::string_view sinkId) const {
  const DynamicWorld* phys = wrld.physic();
  if(phys == nullptr)
    return std::nullopt;
  const auto& vols = phys->waterVolumes();
  const uint32_t pref = wrld.hasJoinedPass() ? wrld.activeRegionOwnerTag() : 0u;
  if(const auto* p = vols.findSink(sinkId, pref))
    return toPortState(*p);
  if(wrld.hasJoinedPass()) {
    if(const auto* p = vols.findSink(sinkId, pref == 1u ? 0u : 1u))
      return toPortState(*p);
    }
  return std::nullopt;
  }

namespace {

void resolveRealWorldTarget(const World& wrld,
                            const ContentRegistry& registry,
                            const TxWaterOp& op,
                            std::optional<uint32_t>& outOwnerTag,
                            std::string_view& outStorageRef,
                            bool& outIsNeighbour,
                            bool& outActiveTarget) {
  const std::string_view nbWorld =
      (wrld.hasJoinedPass() && !wrld.pairedNeighbourWorld().empty()) ? wrld.pairedNeighbourWorld() : std::string_view{};
  outActiveTarget = isTargetingActiveWorld(registry, wrld.name(), wrld.storyWorld(), nbWorld, op.world);
  if(!outActiveTarget) {
    outOwnerTag    = std::nullopt;
    outStorageRef  = op.world.has_value() ? std::string_view(*op.world) : wrld.name();
    outIsNeighbour = false;
    return;
    }

  const bool isSink = (op.kind == TxWaterOp::Kind::SetSink);
  const bool isPort = (op.kind == TxWaterOp::Kind::SetSource || isSink);

  if(op.world.has_value() && !nbWorld.empty()) {
    const std::string targetKey = canonicalWorldKey(registry, *op.world);
    const std::string homeKey   = canonicalWorldKey(registry, wrld.name());
    const std::string nbKey     = canonicalWorldKey(registry, nbWorld);
    if(!targetKey.empty() && targetKey == nbKey && targetKey != homeKey) {
      outOwnerTag    = 1u;
      outStorageRef  = nbWorld;
      outIsNeighbour = true;
      return;
      }
    if(!targetKey.empty() && targetKey == homeKey && targetKey != nbKey) {
      outOwnerTag    = 0u;
      outStorageRef  = wrld.name();
      outIsNeighbour = false;
      return;
      }
    }

  uint32_t resolvedTag = wrld.hasJoinedPass() ? wrld.activeRegionOwnerTag() : 0u;
  auto hasInTag = [&](uint32_t tag) {
    return isPort ? wrld.hasPortForOwner(op.id, isSink, tag) : wrld.hasBodyForOwner(op.id, tag);
    };
  if(wrld.hasJoinedPass() && !nbWorld.empty() && !hasInTag(resolvedTag)) {
    const uint32_t otherTag = (resolvedTag == 1u) ? 0u : 1u;
    if(hasInTag(otherTag))
      resolvedTag = otherTag;
    }
  outOwnerTag    = resolvedTag;
  outIsNeighbour = (resolvedTag == 1u && !nbWorld.empty());
  outStorageRef  = outIsNeighbour ? nbWorld : wrld.name();
  }

} // namespace

bool RealWorldAdapter::validateWaterOp(const TxWaterOp& op, const ContentRegistry& registry,
                                       std::string& error) const {
  const DynamicWorld* phys = wrld.physic();
  const WaterVolumes* vols = phys != nullptr ? &phys->waterVolumes() : nullptr;
  const std::string_view nbWorld =
      (wrld.hasJoinedPass() && !wrld.pairedNeighbourWorld().empty()) ? wrld.pairedNeighbourWorld() : std::string_view{};
  std::optional<uint32_t> ownerTag;
  std::string_view        storageRef;
  bool                    isNb = false;
  bool                    activeTarget = false;
  resolveRealWorldTarget(wrld, registry, op, ownerTag, storageRef, isNb, activeTarget);
  return validateWaterOpCommon(vols, registry, wrld.name(), wrld.storyWorld(), nbWorld, ownerTag, op, error);
  }

bool RealWorldAdapter::applyWaterOp(const TxWaterOp& op, const ContentRegistry& registry,
                                    std::string& error) {
  DynamicWorld* phys = wrld.physic();
  WaterVolumes* vols = phys != nullptr ? &phys->waterVolumes() : nullptr;
  auto& session = wrld.gameSession();
  const std::string_view nbWorld =
      (wrld.hasJoinedPass() && !wrld.pairedNeighbourWorld().empty()) ? wrld.pairedNeighbourWorld() : std::string_view{};
  std::optional<uint32_t> ownerTag;
  std::string_view        activeRef;
  bool                    isNb = false;
  bool                    activeTarget = false;
  resolveRealWorldTarget(wrld, registry, op, ownerTag, activeRef, isNb, activeTarget);
  const float nbShiftY = isNb ? wrld.pairedNeighbourShift().y : 0.f;
  return applyWaterOpCommon(
      vols, registry, wrld.name(), wrld.storyWorld(), nbWorld, ownerTag, activeRef, op,
      [&](std::string_view w, const WaterBodyOverride& ov) {
        if(activeTarget && isNb && ov.hasLevel) {
          WaterBodyOverride unshifted = ov;
          unshifted.level -= nbShiftY;
          session.setWaterBodyOverride(w, unshifted);
          } else {
          session.setWaterBodyOverride(w, ov);
          }
        },
      [&](std::string_view w, const WaterPortOverride& ov) { session.setWaterPortOverride(w, ov); },
      [&](std::string_view w, std::string_view id) { session.resetWaterBodyOverride(w, id); },
      [&](std::string_view w, std::string_view id) { session.clearWaterBodyOverride(w, id); },
      error);
  }

WaterRollbackSnapshot RealWorldAdapter::snapshotWaterState() const {
  WaterRollbackSnapshot snap;
  if(const DynamicWorld* phys = wrld.physic())
    snapshotVolumesToRollback(phys->waterVolumes(), snap);
  else
    snap.valid = true;
  snap.overrides = wrld.gameSession().allWaterOverrides();
  return snap;
  }

void RealWorldAdapter::restoreWaterState(const WaterRollbackSnapshot& snapshot) {
  if(!snapshot.valid)
    return;
  if(DynamicWorld* phys = wrld.physic())
    restoreVolumesFromRollback(phys->waterVolumes(), snapshot);
  wrld.gameSession().setAllWaterOverrides(snapshot.overrides);
  }

// --- HeadlessWorldAdapter ---

HeadlessWorldAdapter::HeadlessWorldAdapter(const ContentRegistry& reg) : registry(reg) {
  initStatusRuntime();
  if(!registry.worlds().empty()) {
    const WorldDef* chosen = nullptr;
    for(const auto& [id, w] : registry.worlds()) {
      (void)id;
      if(w.disabled)
        continue;
      if(chosen == nullptr)
        chosen = &w;
      if(!w.water.bodies.empty() || !w.water.sources.empty() || !w.water.sinks.empty()) {
        chosen = &w;
        break;
        }
      }
    if(chosen != nullptr)
      setActiveWorld(!chosen->worldFile.empty() ? chosen->worldFile : chosen->id);
    }
  }

void HeadlessWorldAdapter::setGameTimeMs(uint64_t ms) noexcept {
  currentTimeMs   = ms;
  lastWaterStepMs_ = ms;
  if(waterStepTask_ && simScheduler.active(waterStepTask_))
    simScheduler.reschedule(waterStepTask_, currentTimeMs + 1);
  }

void HeadlessWorldAdapter::setWorldId(std::string id) {
  if(registry.findWorld(id) != nullptr || registry.findWorldByFile(id) != nullptr) {
    setActiveWorld(id);
    currentWorldId = std::move(id);
    } else {
    currentWorldId = std::move(id);
    activeWorldKey_ = canonicalWorldKey(registry, currentWorldId);
    }
  }

void HeadlessWorldAdapter::hydrateWaterFromDef(const WorldWaterDef& def) {
  std::vector<WaterVolumes::Body> bodies;
  bodies.reserve(def.bodies.size());
  for(const auto& src : def.bodies) {
    WaterVolumes::Body dst;
    dst.id = src.id;
    switch(src.shape) {
      case WaterBodyShape::Box:      dst.shape = WaterVolumes::Shape::Box; break;
      case WaterBodyShape::Cylinder: dst.shape = WaterVolumes::Shape::Cylinder; break;
      case WaterBodyShape::Sphere:   dst.shape = WaterVolumes::Shape::Sphere; break;
      }
    dst.center       = Tempest::Vec3(src.center.x, src.center.y, src.center.z);
    dst.halfExtents  = Tempest::Vec3(src.halfExtents.x, src.halfExtents.y, src.halfExtents.z);
    dst.radius       = src.radius;
    dst.halfHeight   = src.halfHeight;
    dst.level        = src.level;
    dst.defaultLevel = src.defaultLevel;
    dst.minLevel     = src.minLevel;
    dst.maxLevel     = src.maxLevel;
    dst.viscosity    = src.viscosity;
    dst.recoveryRate = src.recoveryRate;
    dst.flow         = Tempest::Vec3(src.flow.x, src.flow.y, src.flow.z);
    dst.persistent   = src.persistent;
    bodies.push_back(std::move(dst));
    }
  auto convertPorts = [](const std::vector<WaterPortDef>& in) {
    std::vector<WaterVolumes::Port> out;
    out.reserve(in.size());
    for(const auto& src : in) {
      WaterVolumes::Port dst;
      dst.id         = src.id;
      dst.bodyId     = src.bodyId;
      dst.pos        = Tempest::Vec3(src.pos.x, src.pos.y, src.pos.z);
      dst.radius     = src.radius;
      dst.rate       = src.rate;
      dst.flow       = Tempest::Vec3(src.flow.x, src.flow.y, src.flow.z);
      dst.enabled    = src.enabled;
      dst.persistent = src.persistent;
      out.push_back(std::move(dst));
      }
    return out;
    };
  waterVolumes_.setBodiesAndPorts(std::move(bodies), convertPorts(def.sources), convertPorts(def.sinks));
  lastWaterStepMs_ = currentTimeMs;
  ensureWaterStepScheduled();
  }

void HeadlessWorldAdapter::ensureWaterStepScheduled() {
  if(waterVolumes_.empty())
    return;
  if(!simScheduler.active(waterStepTask_))
    waterStepTask_ = simScheduler.scheduleAtFast(currentTimeMs + 1, &HeadlessWorldAdapter::onWaterStepTask,
                                                 this, nullptr, 0, 0);
  }

void HeadlessWorldAdapter::syncWaterToCurrentTime() const {
  if(currentTimeMs > lastWaterStepMs_) {
    const float dtSec = float(double(currentTimeMs - lastWaterStepMs_) * 0.001);
    waterVolumes_.step(dtSec);
    lastWaterStepMs_ = currentTimeMs;
    }
  }

void HeadlessWorldAdapter::onWaterStepTask(void* ctx, void* /*arg0*/, uint64_t /*arg1*/) {
  auto* self = static_cast<HeadlessWorldAdapter*>(ctx);
  if(self == nullptr)
    return;
  self->syncWaterToCurrentTime();
  if(!self->waterVolumes_.empty())
    self->waterStepTask_ = self->simScheduler.scheduleAtFast(self->currentTimeMs + 1,
                                                             &HeadlessWorldAdapter::onWaterStepTask,
                                                             self, nullptr, 0, 0);
  }

bool HeadlessWorldAdapter::setWaterBodyOverrideLocal(std::string_view worldRef, const WaterBodyOverride& ov) {
  const std::string key = canonicalWorldKey(registry, worldRef);
  if(key.empty() || ov.id.empty())
    return false;
  if(ov.reset)
    return resetWaterBodyOverrideLocal(key, ov.id);
  if(!ov.persistent)
    return clearWaterBodyOverrideLocal(key, ov.id);
  auto& state = waterOverrides_[key];
  for(auto& existing : state.bodies) {
    if(existing.id == ov.id) {
      existing.persistent = true;
      if(ov.hasLevel)     { existing.hasLevel = true; existing.level = ov.level; }
      if(ov.hasViscosity) { existing.hasViscosity = true; existing.viscosity = ov.viscosity; }
      if(ov.hasFlow)      { existing.hasFlow = true; existing.flow = ov.flow; }
      return true;
      }
    }
  WaterBodyOverride copy = ov;
  copy.reset      = false;
  copy.persistent = true;
  state.bodies.push_back(std::move(copy));
  return true;
  }

bool HeadlessWorldAdapter::setWaterPortOverrideLocal(std::string_view worldRef, const WaterPortOverride& ov) {
  const std::string key = canonicalWorldKey(registry, worldRef);
  if(key.empty() || ov.id.empty())
    return false;
  if(!ov.persistent) {
    auto it = waterOverrides_.find(key);
    if(it == waterOverrides_.end())
      return true;
    auto& ports = it->second.ports;
    ports.erase(std::remove_if(ports.begin(), ports.end(), [&](const WaterPortOverride& p) {
      return p.id == ov.id && p.isSink == ov.isSink;
      }), ports.end());
    if(it->second.empty())
      waterOverrides_.erase(it);
    return true;
    }
  auto& state = waterOverrides_[key];
  for(auto& existing : state.ports) {
    if(existing.id == ov.id && existing.isSink == ov.isSink) {
      existing.persistent = true;
      if(ov.hasEnabled) { existing.hasEnabled = true; existing.enabled = ov.enabled; }
      if(ov.hasRate)    { existing.hasRate = true; existing.rate = ov.rate; }
      if(ov.hasFlow)    { existing.hasFlow = true; existing.flow = ov.flow; }
      if(ov.hasRadius)  { existing.hasRadius = true; existing.radius = ov.radius; }
      return true;
      }
    }
  WaterPortOverride copy = ov;
  copy.persistent = true;
  state.ports.push_back(std::move(copy));
  return true;
  }

bool HeadlessWorldAdapter::resetWaterBodyOverrideLocal(std::string_view worldRef, std::string_view bodyId) {
  const std::string key = canonicalWorldKey(registry, worldRef);
  if(key.empty() || bodyId.empty())
    return false;
  auto& state = waterOverrides_[key];
  for(auto& existing : state.bodies) {
    if(existing.id == bodyId) {
      existing.hasLevel     = false;
      existing.level        = 0.f;
      existing.hasViscosity = false;
      existing.viscosity    = 1.f;
      existing.hasFlow      = false;
      existing.flow         = Vec3f{};
      existing.persistent   = false;
      existing.reset        = true;
      return true;
      }
    }
  WaterBodyOverride tombstone;
  tombstone.id    = std::string(bodyId);
  tombstone.reset = true;
  state.bodies.push_back(std::move(tombstone));
  return true;
  }

bool HeadlessWorldAdapter::clearWaterBodyOverrideLocal(std::string_view worldRef, std::string_view bodyId) {
  const std::string key = canonicalWorldKey(registry, worldRef);
  if(key.empty() || bodyId.empty())
    return false;
  auto it = waterOverrides_.find(key);
  if(it == waterOverrides_.end())
    return true;
  auto& bodies = it->second.bodies;
  bodies.erase(std::remove_if(bodies.begin(), bodies.end(), [&](const WaterBodyOverride& b) {
    return b.id == bodyId;
    }), bodies.end());
  if(it->second.empty())
    waterOverrides_.erase(it);
  return true;
  }

bool HeadlessWorldAdapter::setActiveWorld(std::string_view worldRef) {
  const WorldDef* wdef = registry.findWorld(worldRef);
  if(wdef == nullptr)
    wdef = registry.findWorldByFile(worldRef);
  if(wdef == nullptr)
    return false;

  const std::string nextWorldId = !wdef->worldFile.empty() ? wdef->worldFile : wdef->id;
  const std::string nextKey     = canonicalWorldKey(registry, nextWorldId);
  if(!activeWorldKey_.empty() && nextKey == activeWorldKey_) {
    currentWorldId = nextWorldId;
    return true;
    }

  syncWaterToCurrentTime();
  if(!activeWorldKey_.empty()) {
    auto outgoing = exportPersistentWaterStateFrom(waterVolumes_);
    if(outgoing.empty()) {
      parkedWorldWater_.erase(activeWorldKey_);
      waterOverrides_.erase(activeWorldKey_);
      } else {
      parkedWorldWater_[activeWorldKey_] = std::make_pair(currentWorldId, outgoing);
      waterOverrides_[activeWorldKey_]   = std::move(outgoing);
      }
    }

  currentWorldId  = nextWorldId;
  activeWorldKey_ = nextKey;

  hydrateWaterFromDef(wdef->water);
  if(auto parkedIt = parkedWorldWater_.find(activeWorldKey_); parkedIt != parkedWorldWater_.end()) {
    applyWaterOverridesTo(waterVolumes_, parkedIt->second.second);
    parkedWorldWater_.erase(parkedIt);
    }
  if(auto ovIt = waterOverrides_.find(activeWorldKey_); ovIt != waterOverrides_.end()) {
    applyWaterOverridesTo(waterVolumes_, ovIt->second);
    auto synced = exportPersistentWaterStateFrom(waterVolumes_);
    if(synced.empty())
      waterOverrides_.erase(ovIt);
    else
      ovIt->second = std::move(synced);
    }
  return true;
  }

void HeadlessWorldAdapter::saveWaterSnapshot(Serialize& fout) const {
  syncWaterToCurrentTime();

  auto writeWorldState = [&](std::string_view wName, const WaterOverrideState& st) {
    if(st.empty())
      return;
    fout.setEntry("worlds/", wName, "/water-state");
    fout.write(uint32_t(0x31545757u), uint16_t(1u), std::string(wName));
    fout.write(uint32_t(st.bodies.size()));
    for(const auto& b : st.bodies) {
      fout.write(b.id, b.level, b.viscosity,
                 Tempest::Vec3(b.flow.x, b.flow.y, b.flow.z), b.persistent);
      }
    fout.write(uint32_t(st.ports.size()));
    for(const auto& p : st.ports) {
      fout.write(p.id, uint8_t(p.isSink ? 1 : 0), p.enabled, p.rate,
                 Tempest::Vec3(p.flow.x, p.flow.y, p.flow.z), p.radius, p.persistent);
      }
    };

  const auto activeState = exportPersistentWaterStateFrom(waterVolumes_);
  writeWorldState(currentWorldId, activeState);

  for(const auto& [key, entry] : parkedWorldWater_) {
    if(key != activeWorldKey_ && !entry.first.empty() && !entry.second.empty())
      writeWorldState(entry.first, entry.second);
    }

  auto mergedOverrides = waterOverrides_;
  if(!activeWorldKey_.empty()) {
    if(activeState.empty())
      mergedOverrides.erase(activeWorldKey_);
    else
      mergedOverrides[activeWorldKey_] = activeState;
    }
  if(!mergedOverrides.empty()) {
    fout.setEntry("game/water-overrides");
    fout.write(uint32_t(0x314F5747u), uint16_t(1u), uint32_t(mergedOverrides.size()));
    for(const auto& [worldKey, state] : mergedOverrides) {
      fout.write(worldKey, uint32_t(state.bodies.size()));
      for(const auto& b : state.bodies) {
        fout.write(b.id, b.hasLevel, b.level, b.hasViscosity, b.viscosity,
                   b.hasFlow, Tempest::Vec3(b.flow.x, b.flow.y, b.flow.z),
                   b.persistent, b.reset);
        }
      fout.write(uint32_t(state.ports.size()));
      for(const auto& p : state.ports) {
        fout.write(p.id, p.isSink, p.hasEnabled, p.enabled, p.hasRate, p.rate,
                   p.hasFlow, Tempest::Vec3(p.flow.x, p.flow.y, p.flow.z),
                   p.hasRadius, p.radius, p.persistent);
        }
      }
    }
  }

bool HeadlessWorldAdapter::loadWaterSnapshot(Serialize& fin) {
  waterOverrides_.clear();
  parkedWorldWater_.clear();

  if(const WorldDef* wdef = registry.findWorld(currentWorldId); wdef != nullptr)
    hydrateWaterFromDef(wdef->water);
  else if(const WorldDef* wdefFile = registry.findWorldByFile(currentWorldId); wdefFile != nullptr)
    hydrateWaterFromDef(wdefFile->water);

  constexpr size_t   kMaxWaterPortsPerWorld = kMaxWaterSourcesPerWorld + kMaxWaterSinksPerWorld;
  constexpr size_t   kMaxAggWaterBodies     = 4096u;
  constexpr size_t   kMaxAggWaterPorts      = 8192u;
  constexpr size_t   kMaxWaterIdLen         = 256u;
  constexpr uint64_t kMaxWaterEntryBytes    = 4ull * 1024ull * 1024ull;

  auto readBoundedStr = [&](std::string& out, size_t maxLen) -> bool {
    uint32_t sz = 0;
    fin.read(sz);
    if(size_t(sz) > maxLen || uint64_t(sz) > fin.remainingBytes())
      return false;
    out.resize(sz);
    if(sz > 0)
      fin.readBytes(&out[0], sz);
    return true;
    };

  std::map<std::string, const WorldDef*, std::less<>> knownWorlds;
  for(const auto& [wid, wdef] : registry.worlds()) {
    (void)wid;
    if(wdef.water.bodies.empty() && wdef.water.sources.empty() && wdef.water.sinks.empty())
      continue;
    if(const std::string k = canonicalWorldKey(registry, wdef.id); !k.empty())
      knownWorlds.emplace(k, &wdef);
    }

  size_t totalStateBodies = 0;
  size_t totalStatePorts  = 0;
  std::map<std::string, bool, std::less<>> seenStateWorlds;

  auto readWorldStateEntry = [&](std::string_view entryName, std::string_view entryWorld,
                                 std::string& outWorld, std::string& outKey, WaterOverrideState& outState) -> bool {
    if(!fin.setEntry(entryName))
      return true;
    try {
      if(fin.remainingBytes() > kMaxWaterEntryBytes)
        return false;
      uint32_t magic = 0;
      uint16_t schema = 0;
      fin.read(magic, schema);
      if(magic != 0x31545757u || schema != 1u)
        return false;
      if(!readBoundedStr(outWorld, kMaxWaterIdLen))
        return false;
      const std::string_view worldRef = outWorld.empty() ? entryWorld : std::string_view(outWorld);
      outKey = canonicalWorldKey(registry, worldRef);
      const auto knownIt = knownWorlds.find(outKey);
      if(outKey.empty() || knownIt == knownWorlds.end() || !seenStateWorlds.emplace(outKey, true).second)
        return false;
      const WorldWaterDef& wwater = knownIt->second->water;
      const size_t maxWorldBodies = std::min(kMaxWaterBodiesPerWorld, wwater.bodies.size());
      const size_t maxWorldPorts  = std::min(kMaxWaterPortsPerWorld, wwater.sources.size() + wwater.sinks.size());

      uint32_t bodyCount = 0;
      fin.read(bodyCount);
      if(size_t(bodyCount) > maxWorldBodies ||
         size_t(bodyCount) > kMaxAggWaterBodies - totalStateBodies ||
         uint64_t(bodyCount) * 25ull > fin.remainingBytes())
        return false;
      outState.bodies.reserve(bodyCount);
      for(uint32_t i = 0; i < bodyCount; ++i) {
        WaterBodyOverride b;
        Tempest::Vec3 fl{};
        if(!readBoundedStr(b.id, kMaxWaterIdLen) || b.id.empty())
          return false;
        fin.read(b.level, b.viscosity, fl, b.persistent);
        b.hasLevel     = true;
        b.hasViscosity = true;
        b.hasFlow      = true;
        b.flow         = Vec3f{fl.x, fl.y, fl.z};
        outState.bodies.push_back(std::move(b));
        }
      totalStateBodies += bodyCount;

      uint32_t portCount = 0;
      fin.read(portCount);
      if(size_t(portCount) > maxWorldPorts ||
         size_t(portCount) > kMaxAggWaterPorts - totalStatePorts ||
         uint64_t(portCount) * 27ull > fin.remainingBytes())
        return false;
      outState.ports.reserve(portCount);
      for(uint32_t i = 0; i < portCount; ++i) {
        WaterPortOverride p;
        uint8_t sinkFlag = 0;
        Tempest::Vec3 fl{};
        if(!readBoundedStr(p.id, kMaxWaterIdLen) || p.id.empty())
          return false;
        fin.read(sinkFlag, p.enabled, p.rate, fl, p.radius, p.persistent);
        p.isSink     = (sinkFlag != 0);
        p.hasEnabled = true;
        p.hasRate    = true;
        p.hasFlow    = true;
        p.hasRadius  = true;
        p.flow       = Vec3f{fl.x, fl.y, fl.z};
        outState.ports.push_back(std::move(p));
        }
      totalStatePorts += portCount;
      return true;
      }
    catch(...) {
      return false;
      }
    };

  const std::string activeKey = !activeWorldKey_.empty()
      ? activeWorldKey_
      : canonicalWorldKey(registry, currentWorldId);

  for(const auto& entry : fin.entryNames()) {
    constexpr std::string_view prefix = "worlds/";
    constexpr std::string_view suffix = "/water-state";
    if(entry.size() <= prefix.size() + suffix.size() ||
       entry.compare(0, prefix.size(), prefix) != 0 ||
       entry.compare(entry.size() - suffix.size(), suffix.size(), suffix) != 0)
      continue;
    const std::string_view entryWorld =
        std::string_view(entry).substr(prefix.size(), entry.size() - prefix.size() - suffix.size());
    std::string savedWorld;
    std::string k;
    WaterOverrideState st;
    if(!readWorldStateEntry(entry, entryWorld, savedWorld, k, st))
      return false;
    if(savedWorld.empty())
      savedWorld.assign(entryWorld);
    if((!activeKey.empty() && k == activeKey) || savedWorld == currentWorldId) {
      applyWaterOverridesTo(waterVolumes_, st);
      } else if(!k.empty() && !st.empty()) {
      parkedWorldWater_[k] = std::make_pair(std::move(savedWorld), std::move(st));
      }
    }

  if(fin.setEntry("game/water-overrides")) {
    try {
      if(fin.remainingBytes() > kMaxWaterEntryBytes) {
        waterOverrides_.clear();
        return false;
        }
      uint32_t magic = 0;
      uint16_t schema = 0;
      uint32_t worldCount = 0;
      fin.read(magic, schema, worldCount);
      if(magic != 0x314F5747u || schema != 1u)
        return false;
      if(size_t(worldCount) > knownWorlds.size() ||
         uint64_t(worldCount) * 12ull > fin.remainingBytes())
        return false;
      size_t totalOverrideBodies = 0;
      size_t totalOverridePorts  = 0;
      for(uint32_t wi = 0; wi < worldCount; ++wi) {
        std::string worldKey;
        if(!readBoundedStr(worldKey, kMaxWaterIdLen) || worldKey.empty()) {
          waterOverrides_.clear();
          return false;
          }
        const auto knownIt = knownWorlds.find(worldKey);
        if(knownIt == knownWorlds.end() || waterOverrides_.find(worldKey) != waterOverrides_.end()) {
          waterOverrides_.clear();
          return false;
          }
        const WorldWaterDef& wwater = knownIt->second->water;
        const size_t maxWorldBodies = std::min(kMaxWaterBodiesPerWorld, wwater.bodies.size());
        const size_t maxWorldPorts  = std::min(kMaxWaterPortsPerWorld, wwater.sources.size() + wwater.sinks.size());

        uint32_t bodyCount = 0;
        fin.read(bodyCount);
        if(size_t(bodyCount) > maxWorldBodies ||
           size_t(bodyCount) > kMaxAggWaterBodies - totalOverrideBodies ||
           uint64_t(bodyCount) * 29ull > fin.remainingBytes()) {
          waterOverrides_.clear();
          return false;
          }
        WaterOverrideState state;
        state.bodies.reserve(bodyCount);
        for(uint32_t bi = 0; bi < bodyCount; ++bi) {
          WaterBodyOverride b;
          Tempest::Vec3 fl{};
          if(!readBoundedStr(b.id, kMaxWaterIdLen) || b.id.empty()) {
            waterOverrides_.clear();
            return false;
            }
          fin.read(b.hasLevel, b.level, b.hasViscosity, b.viscosity,
                   b.hasFlow, fl, b.persistent, b.reset);
          b.flow = Vec3f{fl.x, fl.y, fl.z};
          state.bodies.push_back(std::move(b));
          }
        totalOverrideBodies += bodyCount;

        uint32_t portCount = 0;
        fin.read(portCount);
        if(size_t(portCount) > maxWorldPorts ||
           size_t(portCount) > kMaxAggWaterPorts - totalOverridePorts ||
           uint64_t(portCount) * 31ull > fin.remainingBytes()) {
          waterOverrides_.clear();
          return false;
          }
        state.ports.reserve(portCount);
        for(uint32_t pi = 0; pi < portCount; ++pi) {
          WaterPortOverride p;
          Tempest::Vec3 fl{};
          if(!readBoundedStr(p.id, kMaxWaterIdLen) || p.id.empty()) {
            waterOverrides_.clear();
            return false;
            }
          fin.read(p.isSink, p.hasEnabled, p.enabled, p.hasRate, p.rate,
                   p.hasFlow, fl, p.hasRadius, p.radius, p.persistent);
          p.flow = Vec3f{fl.x, fl.y, fl.z};
          state.ports.push_back(std::move(p));
          }
        totalOverridePorts += portCount;

        if(!state.empty())
          waterOverrides_.emplace(std::move(worldKey), std::move(state));
        }
      }
    catch(...) {
      waterOverrides_.clear();
      return false;
      }
    }

  if(!activeKey.empty()) {
    if(auto ovIt = waterOverrides_.find(activeKey); ovIt != waterOverrides_.end()) {
      applyWaterOverridesTo(waterVolumes_, ovIt->second);
      auto synced = exportPersistentWaterStateFrom(waterVolumes_);
      if(synced.empty())
        waterOverrides_.erase(ovIt);
      else
        ovIt->second = std::move(synced);
      }
    }
  return true;
  }

WaterQuerySample HeadlessWorldAdapter::waterAt(float xCm, float yCm, float zCm) const {
  syncWaterToCurrentTime();
  WaterQuerySample out;
  if(!std::isfinite(xCm) || !std::isfinite(yCm) || !std::isfinite(zCm))
    return out;
  const auto vol = waterVolumes_.sample(Tempest::Vec3(xCm, yCm, zCm));
  if(!vol.insideHoriz)
    return out;
  out.submerged   = vol.submerged;
  out.hasSurfaceY = true;
  out.surfaceY    = vol.surfaceY;
  out.depth       = vol.depth;
  out.flow        = Vec3f{vol.flowCmS.x, vol.flowCmS.y, vol.flowCmS.z};
  out.viscosity   = vol.viscosity;
  out.bodyId      = std::string(waterVolumes_.bodyIdAt(vol.bodyIndex));
  return out;
  }

std::optional<WaterBodyState> HeadlessWorldAdapter::waterBody(std::string_view bodyId) const {
  syncWaterToCurrentTime();
  if(const auto* b = waterVolumes_.findBody(bodyId))
    return toBodyState(*b);
  return std::nullopt;
  }

std::optional<WaterPortState> HeadlessWorldAdapter::waterSource(std::string_view sourceId) const {
  syncWaterToCurrentTime();
  if(const auto* p = waterVolumes_.findSource(sourceId))
    return toPortState(*p);
  return std::nullopt;
  }

std::optional<WaterPortState> HeadlessWorldAdapter::waterSink(std::string_view sinkId) const {
  syncWaterToCurrentTime();
  if(const auto* p = waterVolumes_.findSink(sinkId))
    return toPortState(*p);
  return std::nullopt;
  }

bool HeadlessWorldAdapter::validateWaterOp(const TxWaterOp& op, const ContentRegistry& reg,
                                           std::string& error) const {
  syncWaterToCurrentTime();
  return validateWaterOpCommon(&waterVolumes_, reg, currentWorldId, activeWorldKey_, {}, std::nullopt, op, error);
  }

bool HeadlessWorldAdapter::applyWaterOp(const TxWaterOp& op, const ContentRegistry& reg,
                                        std::string& error) {
  syncWaterToCurrentTime();
  const bool ok = applyWaterOpCommon(
      &waterVolumes_, reg, currentWorldId, activeWorldKey_, {}, std::nullopt, currentWorldId, op,
      [&](std::string_view w, const WaterBodyOverride& ov) { setWaterBodyOverrideLocal(w, ov); },
      [&](std::string_view w, const WaterPortOverride& ov) { setWaterPortOverrideLocal(w, ov); },
      [&](std::string_view w, std::string_view id) { resetWaterBodyOverrideLocal(w, id); },
      [&](std::string_view w, std::string_view id) { clearWaterBodyOverrideLocal(w, id); },
      error);
  if(ok)
    ensureWaterStepScheduled();
  return ok;
  }

WaterRollbackSnapshot HeadlessWorldAdapter::snapshotWaterState() const {
  syncWaterToCurrentTime();
  WaterRollbackSnapshot snap;
  snapshotVolumesToRollback(waterVolumes_, snap);
  snap.overrides = waterOverrides_;
  for(const auto& [k, entry] : parkedWorldWater_) {
    if(!entry.second.empty())
      snap.parked[k] = entry.second;
    }
  return snap;
  }

void HeadlessWorldAdapter::restoreWaterState(const WaterRollbackSnapshot& snapshot) {
  if(!snapshot.valid)
    return;
  restoreVolumesFromRollback(waterVolumes_, snapshot);
  waterOverrides_ = snapshot.overrides;
  for(auto it = parkedWorldWater_.begin(); it != parkedWorldWater_.end(); ) {
    auto sIt = snapshot.parked.find(it->first);
    if(sIt == snapshot.parked.end())
      it = parkedWorldWater_.erase(it);
    else {
      it->second.second = sIt->second;
      ++it;
      }
    }
  }

EntityId HeadlessWorldAdapter::addActor(std::string name, bool isHero) {
  Actor a;
  a.id   = ids.allocEntity();
  a.name = std::move(name);
  if(isHero)
    heroEnt = a.id;
  const EntityId res = a.id;
  auto [it, inserted] = actors.emplace(res.raw, std::move(a));
  if(inserted)
    npcPtrToEntity.emplace(reinterpret_cast<const Npc*>(&it->second), res);
  return res;
  }

EntityId HeadlessWorldAdapter::addStation(std::string scheme) {
  const EntityId id = ids.allocEntity();
  stations.emplace(id.raw, std::move(scheme));
  return id;
  }

const HeadlessWorldAdapter::Actor* HeadlessWorldAdapter::findActor(EntityId id) const {
  auto it = actors.find(id.raw);
  return it == actors.end() ? nullptr : &it->second;
  }

HeadlessWorldAdapter::Actor* HeadlessWorldAdapter::findActor(EntityId id) {
  auto it = actors.find(id.raw);
  return it == actors.end() ? nullptr : &it->second;
  }

bool HeadlessWorldAdapter::entityExists(EntityId id) const {
  return actors.find(id.raw) != actors.end() || stations.find(id.raw) != stations.end();
  }

size_t HeadlessWorldAdapter::itemCount(EntityId entity, std::string_view canonicalItemId,
                                       std::optional<float> minQuality,
                                       std::optional<float> minTemperature) const {
  const auto* a = findActor(entity);
  if(!a)
    return 0;
  size_t total = 0;
  for(const auto& st : a->inventory) {
    if(st.canonicalId != canonicalItemId)
      continue;
    const ItemInstanceProps* p = st.props.has_value() ? &(*st.props) : nullptr;
    if(!matchesPropsFilter(p, minQuality, minTemperature))
      continue;
    total += st.count;
    }
  return total;
  }

int64_t HeadlessWorldAdapter::goldCount(EntityId entity) const {
  const auto* a = findActor(entity);
  return a ? a->gold : 0;
  }

int32_t HeadlessWorldAdapter::attribute(EntityId entity, std::string_view attrName) const {
  const auto* a = findActor(entity);
  if(!a)
    return 0;
  if(attrName == "xp")
    return a->xp;
  if(attrName == "lp")
    return a->lp;
  auto it = a->attrs.find(std::string(attrName));
  return it == a->attrs.end() ? 0 : it->second;
  }

std::optional<ItemInstanceProps> HeadlessWorldAdapter::itemProps(EntityId entity, ItemUid uid) const {
  const auto* a = findActor(entity);
  if(!a)
    return std::nullopt;
  for(const auto& st : a->inventory) {
    if(st.uid == uid)
      return st.props;
    }
  return std::nullopt;
  }

std::string HeadlessWorldAdapter::canonicalItemIdOf(EntityId entity, ItemUid uid) const {
  const auto* a = findActor(entity);
  if(!a)
    return {};
  for(const auto& st : a->inventory) {
    if(st.uid == uid)
      return st.canonicalId;
    }
  return {};
  }

bool HeadlessWorldAdapter::consumeItem(EntityId entity, std::string_view canonicalItemId, uint32_t count,
                                       std::optional<float> minQuality, std::optional<float> minTemperature) {
  auto* a = findActor(entity);
  if(!a || count == 0)
    return false;
  uint32_t remaining = count;
  for(auto it = a->inventory.begin(); it != a->inventory.end() && remaining > 0; ) {
    if(it->canonicalId != canonicalItemId) {
      ++it;
      continue;
      }
    const ItemInstanceProps* p = it->props.has_value() ? &(*it->props) : nullptr;
    if(!matchesPropsFilter(p, minQuality, minTemperature)) {
      ++it;
      continue;
      }
    const uint32_t take = std::min(remaining, it->count);
    it->count -= take;
    remaining -= take;
    if(it->count == 0)
      it = a->inventory.erase(it); else
      ++it;
    }
  return remaining == 0;
  }

ItemUid HeadlessWorldAdapter::giveItem(EntityId entity, std::string_view canonicalItemId, uint32_t count,
                                       const std::optional<ItemInstanceProps>& props) {
  auto* a = findActor(entity);
  if(!a || count == 0)
    return ItemUid{};
  const auto* arch = registry.findItem(canonicalItemId);
  if(arch != nullptr && arch->disabled)
    return ItemUid{};

  std::optional<ItemInstanceProps> finalProps = props;
  if(!finalProps.has_value() && arch != nullptr && arch->defaultProps.has_value())
    finalProps = arch->defaultProps;
  if(arch != nullptr && !arch->stackable) {
    if(!finalProps.has_value())
      finalProps = ItemInstanceProps{};
    finalProps->unique = true;
    }

  const ItemInstanceProps* pPtr = (finalProps.has_value() && !finalProps->empty()) ? &(*finalProps) : nullptr;
  for(auto& st : a->inventory) {
    if(st.canonicalId == canonicalItemId) {
      const ItemInstanceProps* ePtr = (st.props.has_value() && !st.props->empty()) ? &(*st.props) : nullptr;
      if(ItemInstanceProps::canStack(ePtr, pPtr)) {
        st.count += count;
        return st.uid;
        }
      }
    }

  Stack st;
  st.uid         = ids.allocItem();
  st.canonicalId = std::string(canonicalItemId);
  st.count       = count;
  if(pPtr != nullptr)
    st.props = *pPtr;
  a->inventory.push_back(std::move(st));
  return a->inventory.back().uid;
  }

bool HeadlessWorldAdapter::setItemProps(EntityId entity, ItemUid uid, const ItemInstanceProps& props) {
  auto* a = findActor(entity);
  if(!a)
    return false;
  for(auto& st : a->inventory) {
    if(st.uid == uid) {
      st.props = props;
      return true;
      }
    }
  return false;
  }

bool HeadlessWorldAdapter::modifyGold(EntityId entity, int64_t delta) {
  auto* a = findActor(entity);
  if(!a)
    return false;
  if(a->gold + delta < 0)
    return false;
  a->gold += delta;
  return true;
  }

bool HeadlessWorldAdapter::addXp(EntityId entity, int32_t amount) {
  auto* a = findActor(entity);
  if(!a || amount < 0)
    return false;
  a->xp += amount;
  return true;
  }

bool HeadlessWorldAdapter::modifyAttr(EntityId entity, std::string_view attrName, int32_t delta) {
  auto* a = findActor(entity);
  if(!a)
    return false;
  if(attrName == "lp") {
    a->lp = std::max<int32_t>(0, a->lp + delta);
    return true;
    }
  a->attrs[std::string(attrName)] += delta;
  return true;
  }

void HeadlessWorldAdapter::showToast(std::string_view message) {
  toastLog.emplace_back(message);
  }

EntityId HeadlessWorldAdapter::npcBySymbol(std::string_view symbol) const {
  if(symbol.empty())
    return EntityId{};
  auto eqIgnoreCase = [](std::string_view a, std::string_view b) {
    if(a.size() != b.size())
      return false;
    for(size_t i = 0; i < a.size(); ++i)
      if(std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
        return false;
    return true;
    };
  if(eqIgnoreCase(symbol, "PLAYER") || eqIgnoreCase(symbol, "PC_HERO"))
    return heroEnt;
  for(const auto& [raw, actor] : actors) {
    if(eqIgnoreCase(actor.name, symbol))
      return actor.id;
    }
  return EntityId{};
  }

std::string HeadlessWorldAdapter::npcSymbol(EntityId entity) const {
  if(const auto* a = findActor(entity))
    return a->name;
  return {};
  }

void HeadlessWorldAdapter::syncQuest(const QuestRuntimeState& /*quest*/, std::string_view /*newEntry*/) {}

bool HeadlessWorldAdapter::setRoutine(EntityId entity, std::string_view routineName) {
  auto* a = findActor(entity);
  if(!a || routineName.empty())
    return false;
  a->routine = std::string(routineName);
  return true;
  }

void HeadlessWorldAdapter::playDialogLines(EntityId /*player*/, EntityId /*npc*/, const std::vector<DialogLineDef>& lines) {
  for(const auto& l : lines)
    spokenLines.push_back(l);
  }

void HeadlessWorldAdapter::notifyModFact(const ModFact& fact) {
  factLog.push_back(fact);
  }

void HeadlessWorldAdapter::notifyCatalogChanged() {
  ++catalogChanges;
  }

bool HeadlessWorldAdapter::equipWeapon(EntityId entity, ItemUid uid) {
  auto* a = findActor(entity);
  if(!a)
    return false;
  if(!uid.valid()) {
    a->equippedWeaponUid = ItemUid{};
    return true;
    }
  for(const auto& st : a->inventory) {
    if(st.uid == uid) {
      a->equippedWeaponUid = uid;
      return true;
      }
    }
  return false;
  }

std::optional<ActiveWeaponInfo> HeadlessWorldAdapter::activeWeapon(EntityId entity) const {
  const auto* a = findActor(entity);
  if(!a || !a->equippedWeaponUid.valid())
    return std::nullopt;
  for(const auto& st : a->inventory) {
    if(st.uid == a->equippedWeaponUid) {
      ActiveWeaponInfo info;
      info.itemId = st.canonicalId;
      info.uid    = st.uid;
      info.props  = st.props;
      return info;
      }
    }
  return std::nullopt;
  }

void HeadlessWorldAdapter::showPanel(const PanelSpec& spec) {
  currentPanel = spec;
  }

void HeadlessWorldAdapter::closePanel() {
  currentPanel.reset();
  ++panelCloses;
  }

void HeadlessWorldAdapter::setHudWidget(const HudWidgetSpec& spec) {
  if(!spec.visible) {
    hudWidgets.erase(spec.id);
    return;
    }
  const bool exists = hudWidgets.find(spec.id) != hudWidgets.end();
  if(!exists) {
    if(hudWidgets.size() >= UiLimits::MaxHudTotal)
      return;
    size_t perMod = 0;
    for(const auto& [k, v] : hudWidgets) {
      (void)k;
      if(v.ownerMod == spec.ownerMod)
        ++perMod;
      }
    if(perMod >= UiLimits::MaxHudPerMod)
      return;
    }
  hudWidgets[spec.id] = spec;
  }

void HeadlessWorldAdapter::removeHudWidget(std::string_view id) {
  hudWidgets.erase(std::string(id));
  }

void HeadlessWorldAdapter::clearModHud(std::string_view modId) {
  if(modId.empty()) {
    hudWidgets.clear();
    return;
    }
  for(auto it = hudWidgets.begin(); it != hudWidgets.end(); ) {
    if(it->second.ownerMod == modId)
      it = hudWidgets.erase(it);
    else
      ++it;
    }
  }

std::optional<EntityPose> HeadlessWorldAdapter::entityPos(EntityId entity) const {
  if(const auto* a = findActor(entity))
    return a->pose;
  return std::nullopt;
  }

std::vector<EntityId> HeadlessWorldAdapter::entitiesInRadius(Vec3f center, float radiusCm) const {
  std::vector<EntityId> out;
  if(radiusCm <= 0.f)
    return out;
  const float r2 = radiusCm * radiusCm;
  for(const auto& [raw, a] : actors) {
    (void)raw;
    const float dx = a.pose.x - center.x;
    const float dy = a.pose.y - center.y;
    const float dz = a.pose.z - center.z;
    if(dx * dx + dy * dy + dz * dz <= r2)
      out.push_back(a.id);
    }
  return out;
  }

int32_t HeadlessWorldAdapter::levelOf(EntityId entity) const {
  const bool allowZero = registry.rules().progression.allowLevelZero;
  if(const auto* a = findActor(entity))
    return allowZero ? a->level : std::max<int32_t>(1, a->level);
  return allowZero ? 0 : 1;
  }

bool HeadlessWorldAdapter::setLevel(EntityId entity, int32_t newLevel, int32_t lpDelta, int32_t hpDelta) {
  auto* a = findActor(entity);
  const int32_t minLevel = registry.rules().progression.allowLevelZero ? 0 : 1;
  if(a == nullptr || newLevel < minLevel)
    return false;
  a->level = newLevel;
  a->lp   += lpDelta;
  if(hpDelta != 0) {
    a->attrs["hp_max"] += hpDelta;
    a->attrs["hp"]     += hpDelta;
    }
  return true;
  }

EntityId HeadlessWorldAdapter::spawnNpc(std::string_view archetypeId, std::optional<Vec3f> pos, std::string_view waypoint) {
  const auto* arch = registry.findNpc(archetypeId);
  if(arch != nullptr && arch->disabled)
    return EntityId{};
  Vec3f p{};
  if(pos.has_value()) {
    p = *pos;
    } else if(!waypoint.empty()) {
    auto it = waypoints.find(std::string(waypoint));
    if(it != waypoints.end())
      p = it->second;
    }
  const EntityId id = addActor(std::string(archetypeId), false);
  auto* a = findActor(id);
  a->pose = EntityPose{p.x, p.y, p.z, 0.f};
  if(arch != nullptr) {
    a->level = arch->level;
    for(const auto& [k, v] : arch->attrs)
      a->attrs[k] = v;
    for(const auto& eq : arch->equipment) {
      if(registry.findItem(eq) != nullptr) {
        const ItemUid uid = giveItem(id, eq, 1, std::nullopt);
        if(uid.valid() && !a->equippedWeaponUid.valid())
          a->equippedWeaponUid = uid;
        }
      }
    for(const auto& inv : arch->inventory) {
      if(registry.findItem(inv.itemId) != nullptr)
        giveItem(id, inv.itemId, inv.count, std::nullopt);
      }
    }
  return id;
  }

bool HeadlessWorldAdapter::despawnNpc(EntityId entity) {
  if(entity == heroEnt)
    return false;
  auto it = actors.find(entity.raw);
  if(it == actors.end())
    return false;
  forgetActorStatus(&it->second);
  actors.erase(it);
  return true;
  }

ItemUid HeadlessWorldAdapter::spawnItem(std::string_view canonicalItemId, Vec3f pos, uint32_t count) {
  const auto* arch = registry.findItem(canonicalItemId);
  if(arch == nullptr || arch->disabled || count == 0)
    return ItemUid{};
  const ItemUid uid = ids.allocItem();
  spawnedItems.push_back(GroundItem{uid, std::string(canonicalItemId), pos, count});
  return uid;
  }

ItemUid HeadlessWorldAdapter::spawnItemAtPoint(std::string_view canonicalItemId, std::string_view waypoint, uint32_t count) {
  if(waypoint.empty() || count == 0)
    return ItemUid{};
  Vec3f p{};
  if(auto it = waypoints.find(std::string(waypoint)); it != waypoints.end())
    p = it->second;
  const ItemUid uid = ids.allocItem();
  spawnedItems.push_back(GroundItem{uid, std::string(canonicalItemId), p, count});
  return uid;
  }

bool HeadlessWorldAdapter::playVideo(std::string_view videoName, bool) {
  if(videoName.empty())
    return false;
  playedVideos.emplace_back(videoName);
  return true;
  }

bool HeadlessWorldAdapter::callStoryIr(std::string_view fnName, EntityId, EntityId,
                                       const std::vector<int32_t>&) {
  if(fnName.empty())
    return false;
  storyIrCalls.emplace_back(fnName);
  return true;
  }

bool HeadlessWorldAdapter::killNpc(EntityId entity) {
  auto* a = findActor(entity);
  if(a == nullptr || a->dead)
    return false;
  a->dead = true;
  a->attrs["hp"] = 0;
  return true;
  }

std::optional<int32_t> HeadlessWorldAdapter::storyConst(std::string_view name) const {
  if(auto it = storyConsts.find(std::string(name)); it != storyConsts.end())
    return it->second;
  return std::nullopt;
  }

bool HeadlessWorldAdapter::teleportEntity(EntityId entity, std::optional<Vec3f> pos, std::string_view waypoint,
                                          std::optional<float> yaw) {
  auto* a = findActor(entity);
  if(a == nullptr)
    return false;
  if(pos.has_value()) {
    a->pose.x = pos->x;
    a->pose.y = pos->y;
    a->pose.z = pos->z;
    } else if(!waypoint.empty()) {
    auto it = waypoints.find(std::string(waypoint));
    if(it == waypoints.end())
      return false;
    a->pose.x = it->second.x;
    a->pose.y = it->second.y;
    a->pose.z = it->second.z;
    } else {
    return false;
    }
  if(yaw.has_value())
    a->pose.yaw = *yaw;
  return true;
  }

bool HeadlessWorldAdapter::setTime(int32_t hour, int32_t minute) {
  currentTime.hour   = std::clamp(hour, 0, 23);
  currentTime.minute = std::clamp(minute, 0, 59);
  return true;
  }

bool HeadlessWorldAdapter::setWeather(std::string_view weather) {
  currentWeather = std::string(weather);
  return true;
  }

bool HeadlessWorldAdapter::setCameraMode(std::string_view mode) {
  currentCameraMode = std::string(mode);
  return true;
  }

bool HeadlessWorldAdapter::playSound(std::string_view soundName, std::optional<Vec3f> /*pos*/) {
  playedSounds.emplace_back(soundName);
  return true;
  }

int32_t HeadlessWorldAdapter::guild(EntityId entity) const {
  const auto* a = findActor(entity);
  return a != nullptr ? a->guild : 0;
  }

bool HeadlessWorldAdapter::isPlayer(EntityId entity) const {
  return entity.valid() && entity == heroEnt;
  }

bool HeadlessWorldAdapter::isDead(EntityId entity) const {
  const auto* a = findActor(entity);
  return a != nullptr && a->dead;
  }

bool HeadlessWorldAdapter::isUnconscious(EntityId entity) const {
  const auto* a = findActor(entity);
  return a != nullptr && a->unconscious;
  }

int32_t HeadlessWorldAdapter::talent(EntityId entity, int32_t talentId) const {
  const auto* a = findActor(entity);
  if(a == nullptr)
    return 0;
  if(const auto it = a->talents.find(talentId); it != a->talents.end())
    return it->second;
  return 0;
  }

int32_t HeadlessWorldAdapter::npcFlag(EntityId entity) const {
  const auto* a = findActor(entity);
  return a != nullptr ? a->flags : 0;
  }

bool HeadlessWorldAdapter::hasTransform(EntityId entity) const {
  const auto* a = findActor(entity);
  return a != nullptr && !a->transformedInto.empty();
  }

bool HeadlessWorldAdapter::modifyTalent(EntityId entity, int32_t talentId, int32_t delta) {
  const auto it = actors.find(entity.raw);
  if(it == actors.end() || talentId < 0)
    return false;
  int32_t& val = it->second.talents[talentId];
  val = std::max<int32_t>(0, val + delta);
  return true;
  }

bool HeadlessWorldAdapter::playVfx(std::string_view fxName, EntityId /*origin*/, EntityId /*target*/,
                                   int32_t /*level*/, int32_t /*damage*/, int32_t /*damageType*/,
                                   bool /*isProjectile*/) {
  if(fxName.empty())
    return false;
  playedVfx.emplace_back(fxName);
  return true;
  }

bool HeadlessWorldAdapter::playAnim(EntityId entity, std::string_view animName) {
  if(!entityExists(entity) || animName.empty())
    return false;
  playedAnims.emplace_back(animName);
  return true;
  }

bool HeadlessWorldAdapter::standup(EntityId entity, bool /*forceQuick*/) {
  return entityExists(entity);
  }

bool HeadlessWorldAdapter::printScreen(std::string_view msg, int32_t /*posX*/, int32_t /*posY*/,
                                       std::string_view /*font*/, int32_t /*timeSec*/) {
  screenPrints.emplace_back(msg);
  toastLog.emplace_back(msg);
  return true;
  }

bool HeadlessWorldAdapter::showDocument(const DocumentOpenSpec& spec) {
  openedDocuments.push_back(spec);
  return true;
  }

bool HeadlessWorldAdapter::transformNpc(EntityId entity, std::string_view npcSymbol) {
  const auto it = actors.find(entity.raw);
  if(it == actors.end() || npcSymbol.empty())
    return false;
  it->second.transformedInto = std::string(npcSymbol);
  return true;
  }

bool HeadlessWorldAdapter::transformBack(EntityId entity) {
  const auto it = actors.find(entity.raw);
  if(it == actors.end())
    return false;
  it->second.transformedInto.clear();
  return true;
  }

void HeadlessWorldAdapter::onChapterChanged(int32_t chapter, const ChapterDef* /*def*/) {
  chapterChanges.push_back(chapter);
  }

bool HeadlessWorldAdapter::fireTrigger(std::string_view triggerFn) {
  if(triggerFn.empty())
    return false;
  firedTriggers.emplace_back(triggerFn);
  return true;
  }

std::string_view HeadlessWorldAdapter::resolveString(std::string_view id) const {
  if(id.empty())
    return {};
  if(const auto* s = registry.findString(id)) {
    if(auto it = s->text.find("default"); it != s->text.end())
      return it->second;
    if(!s->text.empty())
      return s->text.begin()->second;
    }
  return {};
  }

size_t spawnStandaloneWorldMobs(World& world, bool startup) {
  const auto& reg = world.contentRegistry();

  auto toVisual3ds = [](std::string vis) -> std::string {
    if(vis.size() > 4) {
      std::string ext = vis.substr(vis.size() - 4);
      for(auto& c : ext) c = char(std::tolower(uint8_t(c)));
      if(ext == ".glb")
        vis = vis.substr(0, vis.size() - 4) + ".3DS";
      }
    return vis;
    };

  size_t count = 0;
  uint32_t nextHandle = 0x72000000u;
  for(auto& [key, placed] : WorldEntities::worldMobs(reg, world.components().activeWorld())) {
    const auto& mp   = *placed;
    const auto* mdef = reg.findMob(mp.mobId);

    const bool isChest = (mdef->scheme == "CHEST" || !mdef->loot.empty());
    auto vob=std::make_shared<WorldEntities::SceneEntry>();
    vob->role=isChest ? WorldEntities::Role::Container : WorldEntities::Role::Use;
    vob->use=std::make_shared<WorldEntities::UseDetails>();
    vob->placement=std::move(key);
    auto& interaction=world.mechanism(*vob)->interaction.emplace();
    interaction.name=mdef->id;
    interaction.states=1;
    if(isChest) {
      interaction.type=WorldEntities::Interaction::Container;
      interaction.locked=mdef->locked;
      interaction.key=mdef->keyItem;
      interaction.combination=mdef->pickLockCombo;
      std::string contents;
      for(const auto& l : mdef->loot) {
        if(l.itemId.empty() || l.count == 0)
          continue;
        if(const auto* itArch = reg.findItem(l.itemId); itArch != nullptr && itArch->disabled)
          continue;
        if(!contents.empty())
          contents.push_back(',');
        contents += l.itemId;
        if(l.count > 1)
          contents += ":" + std::to_string(l.count);
        }
      vob->use->contents=std::move(contents);
      }
    vob->handle=nextHandle++;
    vob->name=mdef->id;
    vob->use->focus=mdef->name;
    vob->position    = asset::Vec3{mp.pos.x, mp.pos.y, mp.pos.z};
    const float rad  = mp.yaw * (3.14159265358979323846f / 180.f);
    const float cs   = std::cos(rad);
    const float sn   = std::sin(rad);
    vob->rotation    = asset::Mat3{cs, 0.f, sn, 0.f, 1.f, 0.f, -sn, 0.f, cs};
    vob->visible = true;
    vob->fixed   = false;
    vob->solid  = false;
    vob->bounds = asset::Aabb{
      asset::Vec3{mp.pos.x - 80.f, mp.pos.y,         mp.pos.z - 80.f},
      asset::Vec3{mp.pos.x + 80.f, mp.pos.y + 140.f, mp.pos.z + 80.f}
      };
    vob->visual = std::make_shared<asset::Visual>();
    vob->visual->name = toVisual3ds(mdef->visual);
    vob->visual->type = asset::VisualType::MESH;

    world.addPlacement(vob, startup);
    ++count;
    }
  return count;
  }

} // namespace modkit
