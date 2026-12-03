#include "dynamicworld_internal.h"

#include "cloth.h"
#include "elementalfield.h"

#include <Jolt/Physics/Collision/Shape/BoxShape.h>

#include <chrono>
#include <unordered_set>

// Stage 4 of docs/physics-fx-architecture.md:
// 1. Temporary Jolt ice-crust colliders over frozen water cells (ice bridges).
// 2. Elemental degradation (fire) & embrittlement (frost) of FractureMesh v3 movable props.
// Zero cost when ElementalField is empty and no elemental physics state is active.
namespace {

constexpr uint32_t kWaterMask         = 1u << DynamicWorld::C_Water;
constexpr uint32_t kMaxIceSlabs       = 256u;
constexpr float    kObserverRadiusCm  = 4800.f; // 48 m active physics radius around observer
constexpr float    kIceCreateFrost    = 0.55f;
constexpr float    kIceKeepFrost      = 0.35f;  // hysteresis against flicker
constexpr float    kIceHalfExtentM    = 0.55f;  // 110 cm wide (5 cm overlap across 100 cm cells)
constexpr float    kIceHalfHeightM    = 0.08f;  // 16 cm thick slab
constexpr float    kIceTopOffsetCm    = 2.0f;   // top flush slightly above waterY -> MoveAlgo walks dry
constexpr float    kIceFriction       = 0.08f;  // slippery ice surface
constexpr float    kFireBurnThreshold = 0.30f;
constexpr float    kFireBurnDps       = 22.0f;  // wooden crate/barrel collapses in ~3.5-4.5 s of full fire
constexpr float    kFrostThreshold    = 0.35f;

} // namespace

void DynamicWorld::tickElemental(ElementalField& field, float dtSec,
                                 const Tempest::Vec3& observerPos, bool hasObserver) {
  const bool fieldEmpty = field.empty();
  if(!ElementalCfg::enabled()) {
    if(elemental != nullptr && (!elemental->iceSlabs.empty() || elemental->burningProps != 0u || elemental->frozenProps != 0u))
      clearElemental();
    return;
    }
  if(fieldEmpty) {
    if(elemental == nullptr)
      return;
    if(elemental->iceSlabs.empty() && elemental->burningProps == 0u && elemental->frozenProps == 0u) {
      elemental->lastTickUs = 0u;
      return;
      }
    }

  const auto t0 = std::chrono::steady_clock::now();
  if(elemental == nullptr)
    elemental = std::make_unique<ElementalState>();

  const float dt = std::clamp(dtSec, 0.f, 0.1f);
  const float maxDistSq = kObserverRadiusCm * kObserverRadiusCm;

  // ---------------------------------------------------------------------------
  // 1. Temporary Jolt ice-crust colliders over frozen water cells
  // ---------------------------------------------------------------------------
  std::vector<ElementalField::FrozenCell> frozenCells;
  if(!fieldEmpty)
    field.collectFrozenCells(frozenCells, kIceKeepFrost);

  std::unordered_set<uint64_t> desiredKeys;
  desiredKeys.reserve(frozenCells.size());
  for(const auto& fc : frozenCells) {
    const float cx = (float(fc.ix) + 0.5f) * ElementalCfg::CellSizeCm;
    const float cz = (float(fc.iz) + 0.5f) * ElementalCfg::CellSizeCm;
    if(hasObserver) {
      const float dx = cx - observerPos.x;
      const float dz = cz - observerPos.z;
      if(dx * dx + dz * dz > maxDistSq)
        continue;
      }
    const uint64_t key = ElementalField::packKey(fc.ix, fc.iz);
    const bool alreadyExists = elemental->iceSlabs.find(key) != elemental->iceSlabs.end();
    if(fc.frost >= (alreadyExists ? kIceKeepFrost : kIceCreateFrost))
      desiredKeys.insert(key);
    }

  // Remove melted or out-of-range ice slabs first so freed slots are available immediately.
  bool slabsChanged = false;
  for(auto it = elemental->iceSlabs.begin(); it != elemental->iceSlabs.end();) {
    if(desiredKeys.find(it->first) == desiredKeys.end()) {
      it = elemental->iceSlabs.erase(it);
      slabsChanged = true;
      } else {
      ++it;
      }
    }

  // Spawn new ice slabs over open water where frost >= kIceCreateFrost.
  if(!desiredKeys.empty() && elemental->iceSlabs.size() < kMaxIceSlabs) {
    for(const auto& fc : frozenCells) {
      if(elemental->iceSlabs.size() >= kMaxIceSlabs)
        break;
      const uint64_t key = ElementalField::packKey(fc.ix, fc.iz);
      if(desiredKeys.find(key) == desiredKeys.end() || elemental->iceSlabs.find(key) != elemental->iceSlabs.end())
        continue;

      const float cx = (float(fc.ix) + 0.5f) * ElementalCfg::CellSizeCm;
      const float cz = (float(fc.iz) + 0.5f) * ElementalCfg::CellSizeCm;

      // Cast downward across water with backfaces enabled so any water plane winding hits cleanly.
      const float yTop = fc.groundY + 600.f;
      const float yBot = fc.groundY - 600.f;
      auto waterHit = world->rayCast(Tempest::Vec3(cx, yTop, cz), Tempest::Vec3(cx, yBot, cz), kWaterMask, true);
      if(!waterHit.hasHit) {
        // Fallback wide vertical cast if frost was deposited far from water elevation.
        waterHit = world->rayCast(Tempest::Vec3(cx, worldHeight, cz), Tempest::Vec3(cx, -worldHeight, cz), kWaterMask, true);
        }
      if(!waterHit.hasHit)
        continue;

      const float waterY = waterHit.point.y;
      // Do not place an ice slab inside dry solid ground/piers above the water surface.
      const auto solidAbove = world->rayCast(Tempest::Vec3(cx, waterY + 120.f, cz),
                                             Tempest::Vec3(cx, waterY + 4.f, cz),
                                             landscapeMask, false);
      if(solidAbove.hasHit)
        continue;

      if(elemental->slabShape == nullptr)
        elemental->slabShape = new JPH::BoxShape(JPH::Vec3(kIceHalfExtentM, kIceHalfHeightM, kIceHalfExtentM));

      Tempest::Matrix4x4 mt = Tempest::Matrix4x4::mkIdentity();
      // Center slab so its top face sits at waterY + kIceTopOffsetCm.
      const float centerY = waterY + kIceTopOffsetCm - (kIceHalfHeightM * 100.f);
      mt.translate(cx, centerY, cz);

      auto body = world->addCollisionBody(elemental->slabShape, mt, kIceFriction, C_Object, false, false, nullptr);
      body->setLabel("elemental_ice_slab");
      elemental->iceSlabs.emplace(key, ElementalState::IceSlab{std::move(body), waterY});
      slabsChanged = true;
      }
    }

  if(slabsChanged)
    world->bumpGeometryEpoch();

  // ---------------------------------------------------------------------------
  // 2. Elemental destruction & frost embrittlement of FractureMesh v3 props
  // ---------------------------------------------------------------------------
  uint32_t burningProps = 0u;
  uint32_t frozenProps  = 0u;
  if(movableVobs != nullptr && movableVobs->destructionEnabled) {
    for(auto* obj : movableVobs->bodies) {
      if(obj == nullptr || obj->body == nullptr || obj->fractureRule == nullptr ||
         obj->movableShape == nullptr || obj->movableShape->fracture == nullptr ||
         obj->pose->broken || obj->pendingBreak)
        continue;

      if(fieldEmpty) {
        obj->frostBrittle = 0.f;
        continue;
        }

      const Tempest::Vec3 pos = obj->body->centerOfMass();
      if(hasObserver) {
        const float dx = pos.x - observerPos.x;
        const float dz = pos.z - observerPos.z;
        if(dx * dx + dz * dz > maxDistSq) {
          obj->frostBrittle = 0.f;
          continue;
          }
        }

      const auto s = field.sample(pos);
      if(s.frost >= kFrostThreshold) {
        obj->frostBrittle = std::clamp(s.frost, 0.f, 1.f);
        ++frozenProps;
        } else {
        obj->frostBrittle = 0.f;
        }

      if(s.temp > kFireBurnThreshold &&
         fracturePropFlammable(obj->fractureRule->className, obj->movableShape->material)) {
        ++burningProps;
        if(dt > 0.f) {
          const float heat01 = std::clamp((s.temp - kFireBurnThreshold) / (1.f - kFireBurnThreshold), 0.f, 1.f);
          const float burnDmg = kFireBurnDps * heat01 * dt;
          obj->health = std::max(0.f, obj->health - burnDmg);
          if(obj->health <= 0.001f) {
            obj->pendingBreak   = true;
            obj->burnBreak      = true;
            movableVobs->track(*obj);
            obj->traceTime      = traceTime;
            obj->traceCulprit   = "fire";
            obj->breakHit       = FractureHit::Spell;
            obj->breakPoint     = pos;
            obj->breakDirection = Tempest::Vec3(0.f, 1.f, 0.f);
            obj->breakImpulse   = 65.f;
            ++elemental->burnedBreaks;
            }
          }
        }
      }
    }

  if(clothWorld != nullptr) {
    if(!fieldEmpty)
      clothWorld->applyElementalField(field);
    else
      clothWorld->clearElementalField();
    }

  elemental->burningProps = burningProps;
  elemental->frozenProps  = frozenProps;
  elemental->lastTickUs   = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
      std::chrono::steady_clock::now() - t0).count());
  }

void DynamicWorld::clearElemental() {
  if(clothWorld != nullptr)
    clothWorld->clearElementalField();
  if(elemental != nullptr) {
    const bool hadSlabs = !elemental->iceSlabs.empty();
    elemental->iceSlabs.clear();
    elemental->burningProps = 0u;
    elemental->frozenProps  = 0u;
    elemental->lastTickUs   = 0u;
    if(hadSlabs)
      world->bumpGeometryEpoch();
    }
  if(movableVobs != nullptr) {
    for(auto* obj : movableVobs->bodies) {
      if(obj != nullptr) {
        obj->frostBrittle = 0.f;
        obj->burnBreak    = false;
        }
      }
    }
  }

DynamicWorld::ElementalStats DynamicWorld::elementalStats() const {
  ElementalStats s;
  if(elemental == nullptr)
    return s;
  s.iceSlabs     = uint32_t(elemental->iceSlabs.size());
  s.burningProps = elemental->burningProps;
  s.frozenProps  = elemental->frozenProps;
  s.burnedBreaks = elemental->burnedBreaks;
  s.frostBreaks  = elemental->frostBreaks;
  s.tickUs       = elemental->lastTickUs;
  return s;
  }

bool DynamicWorld::isOnFrozenWater(const Tempest::Vec3& pos) const {
  if(elemental == nullptr || elemental->iceSlabs.empty())
    return false;
  const int32_t ix = ElementalField::worldToCell(pos.x);
  const int32_t iz = ElementalField::worldToCell(pos.z);
  const auto it = elemental->iceSlabs.find(ElementalField::packKey(ix, iz));
  if(it == elemental->iceSlabs.end())
    return false;
  return std::abs(pos.y - (it->second.waterY + kIceTopOffsetCm)) <= 35.f;
  }
