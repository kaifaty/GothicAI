#include "dynamicworld_internal.h"

#include "cloth.h"
#include "elementalfield.h"

#include <Jolt/Physics/Collision/Shape/BoxShape.h>

#include <algorithm>
#include <chrono>
#include <climits>
#include <cmath>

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

// By the pose kept for drawing, without asking Jolt. It may be a frame old.
bool outsideField(const Tempest::Matrix4x4& m, const Tempest::Vec3 (&bounds)[2], const Tempest::Vec2& lo, const Tempest::Vec2& hi) {
  constexpr float slack = ElementalCfg::CellSizeCm + 300.f;
  const auto  half  = (bounds[1] - bounds[0]) * 0.5f;
  auto        c     = bounds[0] + half;
  float       scale = 0.f;
  for(int i = 0; i < 3; ++i)
    scale = std::max(scale, Tempest::Vec3(m.at(i,0), m.at(i,1), m.at(i,2)).quadLength());
  m.project(c);
  const float r = half.length() * std::sqrt(scale) + slack;
  return c.x < lo.x - r || c.x > hi.x + r || c.z < lo.y - r || c.z > hi.y + r;
  }

} // namespace

void DynamicWorld::tickElemental(ElementalField& field, float dtSec,
                                 const Tempest::Vec3& observerPos, bool hasObserver) {
  const bool fieldEmpty = field.empty();
  if(elemental != nullptr) {
    elemental->observer    = observerPos;
    elemental->hasObserver = hasObserver;
    if(fieldEmpty)
      elemental->frozen.clear();
    }
  if(!ElementalCfg::enabled()) {
    if(elemental != nullptr &&
       (!elemental->iceSlabs.empty() || elemental->burningProps != 0u ||
        elemental->frozenProps != 0u || !elemental->activeProps.empty()))
      clearElemental();
    if(elemental != nullptr)
      elemental->lastInspectedProps = 0u;
    releaseIceLoads();
    return;
    }
  if(fieldEmpty) {
    if(elemental == nullptr)
      return;
    const bool propsActive =
        (movableVobs != nullptr && movableVobs->destructionEnabled && !elemental->activeProps.empty());
    if(elemental->iceSlabs.empty() && elemental->burningProps == 0u &&
       elemental->frozenProps == 0u && !propsActive) {
      elemental->lastTickUs = 0u;
      elemental->lastInspectedProps = 0u;
      releaseIceLoads();
      return;
      }
    }

  const auto t0 = std::chrono::steady_clock::now();
  if(elemental == nullptr)
    elemental = std::make_unique<ElementalState>();

  const float dt = std::clamp(dtSec, 0.f, 0.1f);
  const float maxDistSq=kObserverRadiusCm*kObserverRadiusCm;
  elemental->observer=observerPos;
  elemental->hasObserver=hasObserver;
  elemental->frozen.clear();
  if(!fieldEmpty)
    field.collectFrozenCells(elemental->frozen,kIceKeepFrost);
  updateIceSlabs();

  // ---------------------------------------------------------------------------
  // 2. Elemental destruction & frost embrittlement of FractureMesh v3 props
  // ---------------------------------------------------------------------------
  uint32_t burningProps   = 0u;
  uint32_t frozenProps    = 0u;
  uint32_t inspectedProps = 0u;
  if(movableVobs != nullptr && movableVobs->destructionEnabled) {
    Tempest::Vec2 lo, hi;
    const bool hasBounds = !fieldEmpty && field.boundsXZ(lo, hi);

    const auto processProp = [&](BodyData* obj, bool allowInField) {
      if(obj == nullptr || obj->body == nullptr || !obj->body->resident() || obj->fractureRule == nullptr ||
         obj->movableShape == nullptr || obj->movableShape->fracture == nullptr ||
         obj->pose->broken || obj->pendingBreak) {
        if(obj != nullptr && obj->elementalOwner == elemental.get())
          elemental->eraseProp(*obj);
        return;
        }

      ++inspectedProps;

      if(!allowInField || !hasBounds || outsideField(obj->current, obj->localBounds, lo, hi)) {
        obj->frostBrittle = 0.f;
        if(obj->elementalOwner == elemental.get())
          elemental->eraseProp(*obj);
        return;
        }

      const Tempest::Vec3 pos = obj->body->centerOfMass();
      if(hasObserver) {
        const float dx = pos.x - observerPos.x;
        const float dz = pos.z - observerPos.z;
        if(dx * dx + dz * dz > maxDistSq) {
          obj->frostBrittle = 0.f;
          if(obj->elementalOwner == elemental.get())
            elemental->eraseProp(*obj);
          return;
          }
        }

      bool keepActive = false;
      const auto s = field.sample(pos);
      if(s.frost >= kFrostThreshold) {
        obj->frostBrittle = std::clamp(s.frost, 0.f, 1.f);
        ++frozenProps;
        keepActive = true;
        } else {
        obj->frostBrittle = 0.f;
        }

      if(s.temp > kFireBurnThreshold &&
         fracturePropFlammable(obj->fractureRule->className, obj->movableShape->material)) {
        ++burningProps;
        keepActive = true;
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
            keepActive = false;
            }
          }
        }

      if(keepActive)
        elemental->activateProp(*obj);
      else if(obj->elementalOwner == elemental.get())
        elemental->eraseProp(*obj);
      };

    if(!hasBounds) {
      if(!elemental->activeProps.empty()) {
        MovableVobs::SlotIterGuard activeGuard(elemental->activeProps, elemental->activeIterDepth,
                                  elemental->activeDirty, &BodyData::elementalSlot);
        for(size_t i = 0; i < elemental->activeProps.size(); ++i)
          processProp(elemental->activeProps[i], false);
        }
      } else {
      if(++elemental->visitStamp == 0u)
        ++elemental->visitStamp;
      const uint64_t stamp = elemental->visitStamp;

      if(stream != nullptr && stream->installed) {
        constexpr double kSamplePadCm = double(ElementalCfg::CellSizeCm);
        double qMinX = double(lo.x) - kSamplePadCm;
        double qMaxX = double(hi.x) + kSamplePadCm;
        double qMinZ = double(lo.y) - kSamplePadCm;
        double qMaxZ = double(hi.y) + kSamplePadCm;
        if(hasObserver) {
          qMinX = std::max(qMinX, double(observerPos.x) - double(kObserverRadiusCm));
          qMaxX = std::min(qMaxX, double(observerPos.x) + double(kObserverRadiusCm));
          qMinZ = std::max(qMinZ, double(observerPos.z) - double(kObserverRadiusCm));
          qMaxZ = std::min(qMaxZ, double(observerPos.z) + double(kObserverRadiusCm));
          }
        if(std::isfinite(qMinX) && std::isfinite(qMaxX) && std::isfinite(qMinZ) && std::isfinite(qMaxZ) &&
           qMinX <= qMaxX && qMinZ <= qMaxZ) {
          const auto clampCell = [](double cm) -> int32_t {
            const double c = std::floor(cm / double(TerrainObjects::CellSize));
            if(c <= double(INT32_MIN))
              return INT32_MIN;
            if(c >= double(INT32_MAX))
              return INT32_MAX;
            return int32_t(c);
            };
          const ChunkId qLo{clampCell(qMinX), clampCell(qMinZ)};
          const ChunkId qHi{clampCell(qMaxX), clampCell(qMaxZ)};
          TerrainObjects::visitChanges(stream->cells, qLo, qHi, false, {}, {},
            [&](int32_t, int32_t, const std::vector<Stream::Entry*>& row) {
              for(auto* entry : row) {
                if(entry == nullptr || entry->obj.movableOwner != movableVobs.get())
                  continue;
                auto* obj = &entry->obj;
                if(obj->elementalVisitStamp == stamp)
                  continue;
                obj->elementalVisitStamp = stamp;
                processProp(obj, true);
                }
              });
          }

        if(!movableVobs->tracked.empty()) {
          MovableVobs::SlotIterGuard trackedGuard(movableVobs->tracked, movableVobs->trackedIterDepth,
                                     movableVobs->trackedDirty, &BodyData::trackedSlot);
          for(size_t i = 0; i < movableVobs->tracked.size(); ++i) {
            auto* obj = movableVobs->tracked[i];
            if(obj == nullptr || obj->elementalVisitStamp == stamp)
              continue;
            obj->elementalVisitStamp = stamp;
            processProp(obj, true);
            }
          }
        } else {
        for(size_t i = 0; i < movableVobs->bodies.size(); ++i) {
          auto* obj = movableVobs->bodies[i];
          if(obj == nullptr || obj->elementalVisitStamp == stamp)
            continue;
          obj->elementalVisitStamp = stamp;
          processProp(obj, true);
          }
        }

      if(!elemental->activeProps.empty()) {
        MovableVobs::SlotIterGuard activeGuard(elemental->activeProps, elemental->activeIterDepth,
                                  elemental->activeDirty, &BodyData::elementalSlot);
        for(size_t i = 0; i < elemental->activeProps.size(); ++i) {
          auto* obj = elemental->activeProps[i];
          if(obj == nullptr || obj->elementalVisitStamp == stamp)
            continue;
          obj->elementalVisitStamp = stamp;
          processProp(obj, false);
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

  elemental->burningProps       = burningProps;
  elemental->frozenProps        = frozenProps;
  elemental->lastInspectedProps = inspectedProps;
  elemental->lastTickUs         = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
      std::chrono::steady_clock::now() - t0).count());
  }

// Reconcile the last logical frost snapshot after publication without
// advancing the elemental simulation or applying a second damage tick.
void DynamicWorld::refreshTerrainObstacles() {
  if(!elemental)
    return;
  elemental->noSlab.clear(); // the water may be new under an old landscape
  updateIceSlabs();
  }

void DynamicWorld::updateIceSlabs() {
  if(!ElementalCfg::enabled())
    elemental->frozen.clear();
  const auto& frozenCells=elemental->frozen;
  const auto& observerPos=elemental->observer;
  const bool hasObserver=elemental->hasObserver;
  const float maxDistSq=kObserverRadiusCm*kObserverRadiusCm;
  auto& desired=elemental->desired;
  desired.clear();
  for(const auto& fc : frozenCells) {
    const float cx = (float(fc.ix) + 0.5f) * ElementalCfg::CellSizeCm;
    const float cz = (float(fc.iz) + 0.5f) * ElementalCfg::CellSizeCm;
    if(!terrainReady({cx,fc.groundY,cz},{cx,fc.groundY,cz}))
      continue;
    if(hasObserver) {
      const float dx = cx - observerPos.x;
      const float dz = cz - observerPos.z;
      if(dx * dx + dz * dz > maxDistSq)
        continue;
      }
    const uint64_t key = ElementalField::packKey(fc.ix, fc.iz);
    const bool alreadyExists = elemental->iceSlabs.find(key) != elemental->iceSlabs.end();
    if(fc.frost >= (alreadyExists ? kIceKeepFrost : kIceCreateFrost))
      desired.push_back(key);
    }
  std::sort(desired.begin(), desired.end());
  const auto isDesired = [&](uint64_t key) { return std::binary_search(desired.begin(), desired.end(), key); };

  // Remove melted or out-of-range ice slabs first so freed slots are available immediately.
  bool slabsChanged = false;
  for(auto it = elemental->iceSlabs.begin(); it != elemental->iceSlabs.end();) {
    if(!isDesired(it->first)) {
      elemental->iceLoads.emplace(it->first, it->second.body->position());
      it = elemental->iceSlabs.erase(it);
      slabsChanged = true;
      } else {
      ++it;
      }
    }

  // Spawn new ice slabs over open water where frost >= kIceCreateFrost.
  auto& noSlab = elemental->noSlab;
  if(desired.empty())
    noSlab.clear();
  if(!desired.empty() && elemental->iceSlabs.size() < kMaxIceSlabs) {
    for(const auto& fc : frozenCells) {
      if(elemental->iceSlabs.size() >= kMaxIceSlabs)
        break;
      const uint64_t key = ElementalField::packKey(fc.ix, fc.iz);
      if(!isDesired(key) || elemental->iceSlabs.find(key) != elemental->iceSlabs.end())
        continue;

      const float cx = (float(fc.ix) + 0.5f) * ElementalCfg::CellSizeCm;
      const float cz = (float(fc.iz) + 0.5f) * ElementalCfg::CellSizeCm;

      // A slab made in this very loop starts a new epoch and drops the moved boxes too.
      if(elemental->noSlabEpoch != world->landscapeStaticEpoch()) {
        noSlab.clear();
        elemental->noSlabEpoch = world->landscapeStaticEpoch();
        }
      const auto known = noSlab.find(key);
      if(known != noSlab.end() &&
         (known->second.dry ||
          (known->second.groundY == fc.groundY &&
           !world->overlapsMovedLandscape(cx, known->second.waterY + 120.f, known->second.waterY + 4.f, cz,
                                          known->second.moves))))
        continue;
      if(!mayMeetWater(cx, cz, -worldHeight))
        continue;

      // Cast downward across water with backfaces enabled so any water plane winding hits cleanly.
      const float yTop = fc.groundY + 600.f;
      const float yBot = fc.groundY - 600.f;
      auto waterHit = world->rayCast(Tempest::Vec3(cx, yTop, cz), Tempest::Vec3(cx, yBot, cz), kWaterMask, true);
      if(!waterHit.hasHit) {
        // Fallback wide vertical cast if frost was deposited far from water elevation.
        waterHit = world->rayCast(Tempest::Vec3(cx, worldHeight, cz), Tempest::Vec3(cx, -worldHeight, cz), kWaterMask, true);
        }
      if(!waterHit.hasHit) {
        noSlab[key] = {fc.groundY, 0.f, true, world->landscapeMoves()};
        continue;
        }

      const float waterY = waterHit.point.y;
      // Do not place an ice slab inside dry solid ground/piers above the water surface.
      const auto solidAbove = world->rayCast(Tempest::Vec3(cx, waterY + 120.f, cz),
                                             Tempest::Vec3(cx, waterY + 4.f, cz),
                                             landscapeMask, false);
      if(solidAbove.hasHit) {
        noSlab[key] = {fc.groundY, waterY, false, world->landscapeMoves()};
        continue;
        }

      // Nor through someone who swims or wades there: it closes when they have left.
      if(npcList->throughSurface(Tempest::Vec3(cx, waterY, cz), kIceHalfExtentM * 100.f, 35.f))
        continue;

      if(elemental->slabShape == nullptr)
        elemental->slabShape = new JPH::BoxShape(JPH::Vec3(kIceHalfExtentM, kIceHalfHeightM, kIceHalfExtentM));

      Tempest::Matrix4x4 mt = Tempest::Matrix4x4::mkIdentity();
      // Center slab so its top face sits at waterY + kIceTopOffsetCm.
      const float centerY = waterY + kIceTopOffsetCm - (kIceHalfHeightM * 100.f);
      mt.translate(cx, centerY, cz);

      auto body = world->addCollisionBody(elemental->slabShape, mt, kIceFriction, C_Object, false, false, nullptr);
      body->setLabel("elemental_ice_slab");
      body->setPayload(nullptr, P_IceSlab);
      elemental->iceSlabs.emplace(key, ElementalState::IceSlab{std::move(body), waterY});
      elemental->iceLoads.erase(key);
      slabsChanged = true;
      }
    }

  if(slabsChanged)
    world->bumpGeometryEpoch();
  releaseIceLoads();
  }

void DynamicWorld::releaseIceLoads() {
  if(elemental == nullptr)
    return;
  constexpr float half = kIceHalfExtentM * 100.f, height = kIceHalfHeightM * 100.f;
  // A cell less than the slabs have: one that is to come back is there before its load is asked.
  constexpr float reach = kObserverRadiusCm - ElementalCfg::CellSizeCm;
  for(auto it = elemental->iceLoads.begin(); it != elemental->iceLoads.end();) {
    const auto at   = it->second;
    const auto away = at - elemental->observer;
    if((elemental->hasObserver && away.x * away.x + away.z * away.z > reach * reach) || !terrainReady(at, at)) {
      ++it;
      continue;
      }
    world->releaseLoad(at - Tempest::Vec3(half, 0.f, half), at + Tempest::Vec3(half, height + 5.f, half));
    it = elemental->iceLoads.erase(it);
    }
  }

void DynamicWorld::clearElemental() {
  if(clothWorld != nullptr)
    clothWorld->clearElementalField();
  if(elemental != nullptr) {
    const bool hadSlabs = !elemental->iceSlabs.empty();
    elemental->frozen.clear();
    for(const auto& slab : elemental->iceSlabs)
      elemental->iceLoads.emplace(slab.first, slab.second.body->position());
    elemental->iceSlabs.clear();
    elemental->noSlab.clear();
    elemental->clearActiveProps();
    elemental->burningProps       = 0u;
    elemental->frozenProps        = 0u;
    elemental->lastTickUs         = 0u;
    elemental->lastInspectedProps = 0u;
    if(hadSlabs)
      world->bumpGeometryEpoch();
    }
  if(movableVobs != nullptr) {
    for(auto* obj : movableVobs->bodies) {
      if(obj != nullptr && !obj->pendingBreak) {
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
