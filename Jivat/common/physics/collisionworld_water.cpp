#include "collisionworld_internal.h"
#include "terrainqueries.h"
#include "frameprofile.h"
#include "graphics/waterfallstream.h"
#include "graphics/watermap.h"
#include "physics/watervolumes.h"

#include <Jolt/Geometry/Plane.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseQuery.h>
#include <Jolt/Physics/Collision/Shape/ConvexShape.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_set>

namespace CollisionWorldInternal {
  bool waterThing(int category) {
    return category==DynamicWorld::C_Item || category==DynamicWorld::C_MovableVob || DynamicWorld::isFragment(category);
    }

  }

namespace {
  JPH::AABox itemCollisionBounds(const JPH::Body& body) {
    auto leaf=body.GetTransformedShape();
    JPH::SubShapeID remainder;
    while(leaf.mShape->GetType()==JPH::EShapeType::Decorated)
      leaf=leaf.GetSubShapeTransformedShape(JPH::SubShapeID(),remainder);
    if(leaf.mShape->GetType()!=JPH::EShapeType::Convex)
      throw std::runtime_error("Item collision bounds require a convex shape");
    const auto& shape=static_cast<const JPH::ConvexShape&>(*leaf.mShape);
    JPH::ConvexShape::SupportBuffer buffer;
    const auto* support=shape.GetSupportFunction(JPH::ConvexShape::ESupportMode::Default,buffer,leaf.GetShapeScale());
    const float radius=support->GetConvexRadius();
    JPH::AABox bounds;
    for(JPH::uint axis=0;axis<3;++axis) {
      JPH::Vec3 worldDirection=JPH::Vec3::sZero();
      worldDirection.SetComponent(axis,1.f);
      const auto localDirection=leaf.mShapeRotation.Conjugated()*worldDirection;
      const auto min=leaf.mShapePositionCOM+leaf.mShapeRotation*support->GetSupport(-localDirection);
      const auto max=leaf.mShapePositionCOM+leaf.mShapeRotation*support->GetSupport(localDirection);
      bounds.mMin.SetComponent(axis,float(min[axis])-radius);
      bounds.mMax.SetComponent(axis,float(max[axis])+radius);
      }
    return bounds;
    }

  void submergedVolume(const JPH::Body& body, const JPH::Shape& shape, float waterY,
                       float& total, float& submerged, JPH::Vec3& center) {
    const auto relative=JPH::RVec3(0,waterY,0)-body.GetCenterOfMassPosition();
    const auto plane=JPH::Plane::sFromPointAndNormal(JPH::Vec3(relative),JPH::Vec3::sAxisY());
    shape.GetSubmergedVolume(JPH::Mat44::sRotation(body.GetRotation()),JPH::Vec3::sOne(),
                             plane,total,submerged,center JPH_IF_DEBUG_RENDERER(,body.GetCenterOfMassPosition()));
    }

  }

void CollisionWorld::setWaterSurfaceCallback(std::function<bool(const Tempest::Vec3&,float,float&)> callback) {
  waterSurface=std::move(callback);
  }

void CollisionWorld::setWaterVelocityField(std::shared_ptr<const WaterVelocityField> field) {
  waterField=std::move(field);
  }

void CollisionWorld::setWaterVolumes(const WaterVolumes* volumes) {
  if(waterVolumes!=volumes) {
    waterVolumes=volumes;
    impl->lastWaterVolumesRevision=0;
    impl->lastWaterVolumesStructureRevision=0;
    }
  }

bool CollisionWorld::queryWaterSurface(const Tempest::Vec3& centerCm, float bottomCm, float& surfaceCm) const {
  bool  has=false;
  float best=-std::numeric_limits<float>::infinity();
  if(waterSurface) {
    float s=0.f;
    if(waterSurface(centerCm,bottomCm,s)) {
      best=s;
      has=true;
      }
    }
  if(waterVolumes!=nullptr && !waterVolumes->empty()) {
    const float stepHeight=std::max(0.f,centerCm.y-bottomCm)+0.1f;
    const auto  volHit=waterVolumes->surfaceAt(centerCm.x,centerCm.y,centerCm.z,stepHeight);
    if(volHit.insideHoriz && volHit.surfaceY>=bottomCm-0.1f && (!has || volHit.surfaceY>best)) {
      best=volHit.surfaceY;
      has=true;
      }
    }
  if(has)
    surfaceCm=best;
  return has;
  }

void CollisionWorld::setRivers(std::shared_ptr<const WaterMap> map, std::shared_ptr<const LiveWater> live) {
  rivers=std::move(map);
  liveWater=std::move(live);
  }

void CollisionWorld::displacedWater(const Tempest::Vec3& camera, std::vector<LiveWater::Body>& out) const {
  if(!liveWater)
    return;
  constexpr float Least=.005f; // m3, less makes no wave worth a solver cell
  const auto& bodies=impl->system.GetBodyInterfaceNoLock(); // between the steps
  for(const auto* body : buoyancyWet) {
    if(!body->aux || !body->aux->inWater)
      continue;
    const auto center=toCentimeters(bodies.GetCenterOfMassPosition(body->id));
    if(std::max(std::abs(center.x-camera.x),std::abs(center.z-camera.z))>LiveWater::ReachCm)
      continue;
    liveWater->ask(center.x,center.z); // a sleeper too: it wakes in the water that is there
    body->aux->waterHeld=LiveWater::held(body->aux->waterHeld,body->aux->waterVolume);
    if(body->aux->waterHeld<Least)
      continue;
    const auto extent=toCentimeters(bodies.GetTransformedShape(body->id).GetWorldSpaceBounds().GetExtent());
    const auto speed=bodies.GetLinearVelocity(body->id);
    out.push_back(LiveWater::body(center,body->aux->waterY,std::sqrt(extent.x*extent.z),body->aux->waterHeld,{speed.GetX(),0.f,speed.GetZ()}));
    }
  for(auto* rig : ragdolls) {
    float volume=0,level=0;
    Tempest::Vec3 center,velocity;
    for(auto& p : rig->buoyancyParts()) {
      if(!p.inWater || p.volume<=0.f)
        continue;
      const float share=p.waterHeld=LiveWater::held(p.waterHeld,p.volume);
      const JPH::BodyID id(p.body);
      const auto speed=bodies.GetLinearVelocity(id);
      volume+=share;
      level+=p.waterY*share;
      center+=toCentimeters(bodies.GetCenterOfMassPosition(id))*share;
      velocity+=Tempest::Vec3(speed.GetX(),0.f,speed.GetZ())*share;
      }
    if(volume>=Least)
      out.push_back(LiveWater::body(center/volume,level/volume,45.f,volume,velocity/volume));
    }
  }

WaterVelocityField::Sample CollisionWorld::sampleWaterVelocity(const Tempest::Vec3& posCm, float levelCm) const {
  auto flow=waterField ? waterField->sample(posCm) : WaterVelocityField::Sample{};
  Tempest::Vec3 river;
  const auto near=liveWater ? liveWater->at(posCm.x,posCm.z) : std::nullopt;
  if(near && near->flows && near->covers(levelCm-near->calm))
    river=near->speed;
  else if(rivers && std::abs(rivers->height(posCm.x,posCm.z)-levelCm)<LiveWater::SheetCm) {
    const auto current=rivers->current(posCm.x,posCm.z);
    river={current.vx,0.f,current.vz};
    }
  // A waterfall's own flow takes over from the river that feeds it.
  river*=std::max(0.f,1.f-flow.velocityMs.length()/1.5f);
  if(river.quadLength()>1e-4f) {
    flow.velocityMs+=river;
    flow.npcScale=std::max(flow.npcScale,.65f);
    }
  if(waterVolumes!=nullptr && !waterVolumes->empty()) {
    const Tempest::Vec3 volPos=std::isfinite(levelCm)
        ? Tempest::Vec3(posCm.x,std::min(posCm.y,levelCm),posCm.z)
        : posCm;
    const auto vol=waterVolumes->sample(volPos);
    if(vol.submerged) {
      const Tempest::Vec3 volVel=vol.flowCmS*0.01f;
      flow.velocityMs+=volVel;
      flow.viscosity=vol.viscosity;
      if(volVel.quadLength()>0.f && flow.npcScale==0.f)
        flow.npcScale=1.f;
      }
    }
  return flow;
  }

void CollisionWorld::restoreRagdollBuoyancy(Ragdoll& rig) {
  for(auto& part:rig.buoyancyParts()) {
    part.initialized=false;
    part.inWater=false;
    part.volume=0;
    part.sleepDisabled=false;
    part.restTime=0;
    part.flowProbeRev=0;
    const JPH::BodyID id(part.body);
    Tempest::Vec3 center;
    float bottom=0;
    {
      JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(),id);
      if(!lock.Succeeded()) continue;
      const auto& body=lock.GetBody();
      part.preserveSleep=!body.IsActive();
      center=toCentimeters(body.GetCenterOfMassPosition());
      bottom=body.GetWorldSpaceBounds().mMin.GetY()*100.f;
      }
    float surface=0;
    if(!buoyancy && part.preserveSleep && queryWaterSurface(center,bottom,surface) && surface>bottom) {
      part.preserveSleep=false;
      impl->system.GetBodyInterface().ActivateBody(id);
      }
    }
  }

void CollisionWorld::setBuoyancyEnabled(bool enabled) {
  if(buoyancy==enabled) return;
  buoyancy=enabled;
  for(auto* body : rigid) {
    if(!waterThing(body->category())) continue;
    float surface=0;
    JPH::Vec3 min;
    Tempest::Vec3 center;
    const JPH::Shape* customShape = body->aux ? body->aux->buoyancyShape.GetPtr() : nullptr;
    {
      JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(),body->id);
      if(!lock.Succeeded()) continue;
      const auto& native=lock.GetBody();
      const auto* shape=customShape!=nullptr ? customShape : native.GetShape();
      const auto bounds=shape->GetWorldSpaceBounds(native.GetCenterOfMassTransform(),JPH::Vec3::sOne());
      min=bounds.mMin;
      center=toCentimeters(native.GetCenterOfMassPosition());
      }
    if(terrain && terrain->window() && !terrain->ready(center,center)) continue;
    const bool wet=queryWaterSurface(center,min.GetY()*100.f,surface) &&
                   surface>min.GetY()*100.f;
    const bool wasInWater = body->aux && body->aux->inWater;
    if(body->aux) {
      if(body->aux->waterSleepDisabled) {
        JPH::BodyLockWrite lock(impl->system.GetBodyLockInterface(),body->id);
        if(lock.Succeeded()) lock.GetBody().SetAllowSleeping(true);
        }
      body->aux->waterSleepDisabled=false;
      body->aux->waterRestTime=0;
      }
    // Both switching off a sleeping float and switching on a sunken wooden
    // object must take effect immediately. Unrelated dry props stay asleep.
    if(wet || wasInWater) {
      impl->system.GetBodyInterface().ActivateBody(body->id);
      if(!body->aux || !body->aux->waterInitialized) {
        body->buoyancyInitPending = true;
        markBuoyancyPending(*body);
        }
      }
    }
  for(auto* rig : ragdolls) {
    auto& parts=rig->buoyancyParts();
    for(size_t i=0;i<parts.size();++i) {
      auto& p=parts[i];
      const JPH::BodyID id(p.body);
      float surface=0;
      JPH::Vec3 min;
      Tempest::Vec3 center;
      {
        JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(),id);
        if(!lock.Succeeded()) continue;
        const auto& native=lock.GetBody();
        const auto bounds=native.GetShape()->GetWorldSpaceBounds(native.GetCenterOfMassTransform(),JPH::Vec3::sOne());
        min=bounds.mMin;
        center=toCentimeters(native.GetCenterOfMassPosition());
        }
      if(terrain && terrain->window() && !terrain->ready(center,center)) continue;
      const bool wet=queryWaterSurface(center,min.GetY()*100.f,surface) &&
                     surface>min.GetY()*100.f;
      {
        JPH::BodyLockWrite lock(impl->system.GetBodyLockInterface(),id);
        if(lock.Succeeded()) lock.GetBody().SetAllowSleeping(true);
        }
      p.sleepDisabled=false;
      p.restTime=0;
      if(wet || p.inWater) impl->system.GetBodyInterface().ActivateBody(id);
      }
    }
  }

bool CollisionWorld::buoyancyEnabled() const { return buoyancy; }

void CollisionWorld::prepareBuoyancy(std::vector<PhysicsNoise>& splashes) {
  flowContacts.clear();
  anyBuoyancyWet = false;
  auto& waterBodies = impl->waterBodies;
  waterBodies.clear();
  impl->airDragBodies.clear();
  const bool hasVolumes = waterVolumes!=nullptr && !waterVolumes->empty();
  const bool volumesDirty = waterVolumes!=nullptr && waterVolumes->revision()!=impl->lastWaterVolumesRevision;
  const bool structureDirty = waterVolumes!=nullptr && waterVolumes->structureRevision()!=impl->lastWaterVolumesStructureRevision;
  if(!buoyancy || (!waterSurface && waterField==nullptr && !hasVolumes && !volumesDirty)) return;
  FrameProfile::Scope timing(FrameProfile::Zone::Water);
  std::vector<WaterVolumes::ChangedAabb> changedBoxes;
  if(volumesDirty && hasVolumes) {
    waterVolumes->collectChangedBoundsSince(impl->lastWaterVolumesRevision, changedBoxes);
    for(size_t i = 0; i < changedBoxes.size(); ++i) {
      for(size_t j = i + 1; j < changedBoxes.size(); ) {
        const auto& a = changedBoxes[i];
        const auto& b = changedBoxes[j];
        const bool aContainsB = a.minCm.x <= b.minCm.x && b.maxCm.x <= a.maxCm.x &&
                                a.minCm.y <= b.minCm.y && b.maxCm.y <= a.maxCm.y &&
                                a.minCm.z <= b.minCm.z && b.maxCm.z <= a.maxCm.z;
        const bool bContainsA = b.minCm.x <= a.minCm.x && a.maxCm.x <= b.maxCm.x &&
                                b.minCm.y <= a.minCm.y && a.maxCm.y <= b.maxCm.y &&
                                b.minCm.z <= a.minCm.z && a.maxCm.z <= b.maxCm.z;
        if(aContainsB) {
          changedBoxes[j] = changedBoxes.back();
          changedBoxes.pop_back();
          } else if(bContainsA) {
          changedBoxes[i] = b;
          changedBoxes[j] = changedBoxes.back();
          changedBoxes.pop_back();
          } else {
          ++j;
          }
        }
      }
    if(!changedBoxes.empty()) {
      struct DynamicLayerFilter final : JPH::BroadPhaseLayerFilter {
        bool ShouldCollide(JPH::BroadPhaseLayer layer) const override {
          return layer == CollisionWorldInternal::dynamicLayer;
          }
        } dynamicBroadFilter;
      struct WaterWakeObjectFilter final : JPH::ObjectLayerFilter {
        bool ShouldCollide(JPH::ObjectLayer rawLayer) const override {
          const int cat = CollisionWorldInternal::logicalCategory(rawLayer);
          return CollisionWorldInternal::waterThing(cat) || cat == DynamicWorld::C_Ragdoll;
          }
        } waterWakeObjectFilter;
      struct UniqueBodyCollector final : JPH::CollideShapeBodyCollector {
        std::unordered_set<uint32_t> seen;
        std::vector<JPH::BodyID>     hits;
        void AddHit(const JPH::BodyID& inResult) override {
          if(seen.insert(inResult.GetIndexAndSequenceNumber()).second)
            hits.push_back(inResult);
          }
        } collector;

      const auto& broadQuery = impl->system.GetBroadPhaseQuery();
      for(const auto& box : changedBoxes) {
        const JPH::AABox boxM(toMeters(box.minCm), toMeters(box.maxCm));
        broadQuery.CollideAABox(boxM, collector, dynamicBroadFilter, waterWakeObjectFilter);
        }

      if(!collector.hits.empty()) {
        std::vector<JPH::BodyID> toActivate;
        std::vector<JPH::BodyID> ragdollHits;
        for(const auto& id : collector.hits) {
          JPH::Vec3 minB, maxB;
          bool isSleepingDynamic = false;
          int cat = 0;
          DynamicBody* dynBody = nullptr;
          {
            JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(), id);
            if(!lock.Succeeded())
              continue;
            const auto& native = lock.GetBody();
            if(!native.IsDynamic() || native.IsActive())
              continue;
            cat = CollisionWorldInternal::logicalCategory(native.GetObjectLayer());
            isSleepingDynamic = true;
            if(cat != DynamicWorld::C_Ragdoll) {
              dynBody = reinterpret_cast<DynamicBody*>(native.GetUserData());
              if(dynBody == nullptr || dynBody->id != id || !dynBody->dynamicBody ||
                 (dynBody->aux && dynBody->aux->inWater))
                continue;
              const JPH::Shape* customShape = dynBody->aux ? dynBody->aux->buoyancyShape.GetPtr() : nullptr;
              const auto* shape = customShape != nullptr ? customShape : native.GetShape();
              const auto bounds = shape->GetWorldSpaceBounds(native.GetCenterOfMassTransform(), JPH::Vec3::sOne());
              minB = bounds.mMin;
              maxB = bounds.mMax;
              }
            }
          if(!isSleepingDynamic)
            continue;
          if(cat == DynamicWorld::C_Ragdoll) {
            ragdollHits.push_back(id);
            continue;
            }
          if(!waterVolumes->overlapsChangedAabb(impl->lastWaterVolumesRevision, toCentimeters(minB), toCentimeters(maxB)))
            continue;
          dynBody->buoyancyPreserveSleep = false;
          dynBody->buoyancyInitPending = true;
          if(dynBody->aux) {
            dynBody->aux->waterPreserveSleep = false;
            dynBody->aux->waterInitialized = false;
            dynBody->aux->waterFlowProbeRev = 0;
            }
          markBuoyancyPending(*dynBody);
          toActivate.push_back(id);
          }

        if(!ragdollHits.empty()) {
          std::sort(ragdollHits.begin(), ragdollHits.end(),
                    [](const JPH::BodyID& a, const JPH::BodyID& b) {
                      return a.GetIndexAndSequenceNumber() < b.GetIndexAndSequenceNumber();
                      });
          for(auto* rig : ragdolls) {
            if(impl->meleeSubsteps == 0 && rig->isKinematic())
              continue;
            auto& parts = rig->buoyancyParts();
            if(parts.empty() || !rig->isSleeping())
              continue;
            for(auto& p : parts) {
              if(p.inWater)
                continue;
              const JPH::BodyID id(p.body);
              if(!std::binary_search(ragdollHits.begin(), ragdollHits.end(), id,
                                     [](const JPH::BodyID& a, const JPH::BodyID& b) {
                                       return a.GetIndexAndSequenceNumber() < b.GetIndexAndSequenceNumber();
                                       }))
                continue;
              JPH::Vec3 minB, maxB;
              {
                JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(), id);
                if(!lock.Succeeded()) continue;
                const auto& native = lock.GetBody();
                if(!native.IsDynamic()) continue;
                const auto bounds = native.GetShape()->GetWorldSpaceBounds(native.GetCenterOfMassTransform(), JPH::Vec3::sOne());
                minB = bounds.mMin;
                maxB = bounds.mMax;
                }
              if(!waterVolumes->overlapsChangedAabb(impl->lastWaterVolumesRevision, toCentimeters(minB), toCentimeters(maxB)))
                continue;
              p.preserveSleep = false;
              p.initialized = false;
              p.flowProbeRev = 0;
              toActivate.push_back(id);
              }
            }
          }

        if(!toActivate.empty())
          impl->system.GetBodyInterface().ActivateBodies(toActivate.data(), int(toActivate.size()));
        }
      }
    }
  const uint32_t activeCount = impl->system.GetNumActiveBodies(JPH::EBodyType::RigidBody);
  const bool anyActive = activeCount>0;
  const auto& bodyNoLock = impl->system.GetBodyInterfaceNoLock();
  const auto& locksNoLock = impl->system.GetBodyLockInterfaceNoLock();
  const auto sample = [&](BuoyancyBody& target) {
    bool waveWake=false;
    const bool isActive=bodyNoLock.IsActive(target.id);
    if(target.initialized && !isActive) {
      const auto pos=toCentimeters(bodyNoLock.GetCenterOfMassPosition(target.id));
      if(target.inWater && liveWater)
        waveWake=liveWater->stirred(pos);
      // Under a fall the water never rests, but only what moves it reaches a body.
      if(!waveWake && target.inWater && liveWater && streams && streams->nearPool(pos)) {
        const auto near=liveWater->at(pos.x,pos.z);
        waveWake=near && near->flows && near->covers(target.waterY-near->calm) && near->speed.quadLength()>.0025f;
        }
      if(!waveWake && volumesDirty) {
        if(structureDirty || !hasVolumes) {
          waveWake=true;
          } else {
          constexpr float wakePadCm=500.f;
          for(const auto& box : changedBoxes) {
            const float boxMinY = target.inWater ? std::min(box.minCm.y, target.waterY) : box.minCm.y;
            const float boxMaxY = target.inWater ? std::max(box.maxCm.y, target.waterY) : box.maxCm.y;
            if(pos.x>=box.minCm.x-wakePadCm && pos.x<=box.maxCm.x+wakePadCm &&
               pos.y>=boxMinY-wakePadCm && pos.y<=boxMaxY+wakePadCm &&
               pos.z>=box.minCm.z-wakePadCm && pos.z<=box.maxCm.z+wakePadCm) {
              waveWake=true;
              break;
              }
            }
          }
        }
      if(!waveWake && target.inWater && hasVolumes) {
        const uint64_t rev=waterVolumes->revision();
        if(target.flowProbeRev!=rev) {
          const Tempest::Vec3 volPos(pos.x,std::min(pos.y,target.waterY),pos.z);
          const auto vol=waterVolumes->sample(volPos);
          waveWake=vol.submerged && vol.flowCmS.quadLength()>1.f;
          if(!waveWake)
            target.flowProbeRev=rev;
          }
        }
      }
    if(target.initialized && !waveWake && (!anyActive || !isActive))
      return;
    if(isActive || waveWake)
      target.flowProbeRev=0;
    // Never hold a native body lock while querying the world: rayCast obtains
    // its own locks, including for overlapping sensors.
    Tempest::Vec3 center;
    float bottom=0;
    {
      JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(),target.id);
      if(!lock.Succeeded()) return;
      const auto& body=lock.GetBody();
      if(!body.IsDynamic()) return;
      const auto* shape=target.shape!=nullptr ? target.shape : body.GetShape();
      const auto bounds=shape->GetWorldSpaceBounds(body.GetCenterOfMassTransform(),JPH::Vec3::sOne());
      bottom=bounds.mMin.GetY()*100.f;
      center=toCentimeters(body.GetCenterOfMassPosition());
      if(streams && (streams->nearPool(center) || (waterField && waterField->sample(center).velocityMs.quadLength()>0.f)))
        flowContacts.push_back({uint64_t(target.id.GetIndexAndSequenceNumber())+1,
                                toCentimeters(bounds.GetCenter()),toCentimeters(bounds.GetExtent()),
                                toCentimeters(body.GetLinearVelocity())});
      }
    // A group retained across a seam can have its COM beyond the prepared
    // water grid. Defer the sample, preserving its last wet state.
    if(terrain && terrain->window() && !terrain->ready(center,center))
      return;
    float surface=0;
    const bool hasWater=queryWaterSurface(center,bottom,surface);
    bool activate=false;
    {
      JPH::BodyLockWrite lock(impl->system.GetBodyLockInterface(),target.id);
      if(!lock.Succeeded()) return;
      auto& body=lock.GetBody();
      if(!body.IsDynamic()) return;
      const auto* shape=target.shape!=nullptr ? target.shape : body.GetShape();
      float total=0,submerged=0;
      JPH::Vec3 buoyancyCenter=JPH::Vec3::sZero();
      if(hasWater) submergedVolume(body,*shape,surface*.01f,total,submerged,buoyancyCenter);
      const bool wasWet=target.inWater;
      const bool wet=hasWater && submerged>0.f && total>0.f;
      const bool entering=target.initialized && !wasWet && wet;
      activate=(wet && (waveWake || (!target.initialized && !target.preserveSleep && !body.IsActive()))) ||
               (!wet && wasWet && !body.IsActive());
      target.preserveSleep=false;
      target.initialized=true;
      target.waterY=surface;
      target.inWater=wet;
      target.volume=wet ? submerged : 0.f;
      if(!wet) {
        target.restTime=0;
        if(target.sleepDisabled) body.SetAllowSleeping(true);
        target.sleepDisabled=false;
        }
      else {
        if(entering && body.IsActive() && impl->simulationStep>=target.nextSplashStep) {
          const float speed=body.GetLinearVelocity().Length();
          const float mass=target.rig!=nullptr ? target.rig->mass() : 1.f/body.GetMotionProperties()->GetInverseMass();
          const float momentum=speed*mass;
          if(speed>.2f && momentum>.02f) {
            if(waterImpacts.size()<64) {
              const auto v=body.GetLinearVelocity();
              const auto extent=body.GetWorldSpaceBounds().GetExtent();
              const float radius=target.rig!=nullptr ? WaterImpact::ActorRadius : 100.f*std::sqrt(extent.GetX()*extent.GetZ());
              waterImpacts.push_back({{center.x,surface,center.z},{v.GetX(),v.GetY(),v.GetZ()},radius,mass});
              }
            PhysicsNoise noise;
            noise.position={center.x,surface,center.z};
            noise.surface=asset::MaterialGroup::WATER;
            noise.impulse=momentum;
            noise.volume=std::clamp(std::sqrt(momentum)/12.f,.015f,1.f);
            noise.radius=100.f+1500.f*noise.volume;
            if(target.wrapper!=nullptr) {
              if(const auto* aux=target.wrapper->aux.get()) {
                noise.material=aux->noiseMaterial;
                noise.what=aux->noiseWhat+" splash";
                if(aux->noiseCulpritResolver!=nullptr)
                  noise.culprit=aux->noiseCulpritResolver(*target.wrapper,impl->simulationStep);
                }
              else {
                noise.material=MAT_WOOD;
                noise.what="item splash";
                }
              noise.body=target.wrapper->nativeId();
              }
            else {
              // One splash per connected body, using its total native mass.
              // Keep water-entry cooldown separate from solid contact noises.
              for(auto& part:target.rig->buoyancyParts()) part.nextSplashStep=impl->simulationStep+45;
              noise.material=MAT_LEATHER;
              noise.what="body splash";
              noise.body=target.rig->noiseId();
              noise.culprit=target.rig->noiseCulprit();
              }
            splashes.push_back(std::move(noise));
            target.nextSplashStep=impl->simulationStep+45;
            }
          }
        // BodyInterface::ApplyBuoyancyImpulse activates on every call. Calling
        // Body directly lets settled and restored sleeping things stay asleep.
        if(body.IsActive() || activate) {
          if(target.restTime<2.f && !target.sleepDisabled) {
            body.SetAllowSleeping(false);
            target.sleepDisabled=true;
            }
          }
        }
      }
    if(activate) impl->system.GetBodyInterface().ActivateBody(target.id);
    };

  const uint64_t stamp = ++buoyancyVisitStamp;
  // Snapshot active water-eligible dynamic bodies before sample() can call ActivateBody.
  impl->activeBuoyancyScratch.clear();
  if(activeCount>0) {
    const JPH::BodyID* ids = impl->system.GetActiveBodiesUnsafe(JPH::EBodyType::RigidBody);
    for(uint32_t k=0; k<activeCount; ++k) {
      const auto* native = locksNoLock.TryGetBody(ids[k]);
      if(native==nullptr || !native->IsDynamic() || !waterThing(logicalCategory(native->GetObjectLayer())))
        continue;
      auto* body = reinterpret_cast<DynamicBody*>(native->GetUserData());
      if(body!=nullptr && body->id==ids[k] && body->dynamicBody)
        impl->activeBuoyancyScratch.push_back(body);
      }
    }

  auto visitDynamic = [&](DynamicBody* body) {
    if(body==nullptr || body->buoyancyVisitedStamp==stamp)
      return;
    body->buoyancyVisitedStamp = stamp;
    ++impl->buoyancyBodyVisits;
    if(!waterSurface && !hasVolumes && !volumesDirty) {
      if(waterField!=nullptr && bodyNoLock.IsActive(body->id))
        impl->airDragBodies.push_back(body->id);
      return;
      }
    if(!body->aux) {
      if(!body->buoyancyInitPending && (!anyActive || !bodyNoLock.IsActive(body->id)))
        return;
      Tempest::Vec3 center;
      JPH::AABox bounds;
      JPH::Vec3 linVel = JPH::Vec3::sZero();
      float bottom = 0;
      bool isActive = false;
      {
        JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(),body->id);
        if(!lock.Succeeded()) return;
        const auto& native = lock.GetBody();
        if(!native.IsDynamic()) return;
        isActive = native.IsActive();
        const auto* shape = native.GetShape();
        bounds = shape->GetWorldSpaceBounds(native.GetCenterOfMassTransform(),JPH::Vec3::sOne());
        bottom = bounds.mMin.GetY()*100.f;
        center = toCentimeters(native.GetCenterOfMassPosition());
        linVel = native.GetLinearVelocity();
        }
      if(terrain && terrain->window() && !terrain->ready(center,center))
        return;
      float surface = 0;
      const bool hasWater = queryWaterSurface(center,bottom,surface);
      bool wet = false;
      if(hasWater && surface>bottom) {
        JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(),body->id);
        if(!lock.Succeeded()) return;
        const auto& native = lock.GetBody();
        if(!native.IsDynamic()) return;
        float total = 0, submerged = 0;
        JPH::Vec3 buoyancyCenter = JPH::Vec3::sZero();
        submergedVolume(native,*native.GetShape(),surface*.01f,total,submerged,buoyancyCenter);
        wet = submerged>0.f && total>0.f;
        }
      if(!wet) {
        if(streams && (streams->nearPool(center) || (waterField && waterField->sample(center).velocityMs.quadLength()>0.f)))
          flowContacts.push_back({uint64_t(body->id.GetIndexAndSequenceNumber())+1,
                                  toCentimeters(bounds.GetCenter()),toCentimeters(bounds.GetExtent()),
                                  toCentimeters(linVel)});
        body->buoyancyInitPending = false;
        body->buoyancyPreserveSleep = false;
        unmarkBuoyancyPending(*body);
        unmarkBuoyancyWet(*body);
        if(waterField!=nullptr && isActive)
          impl->airDragBodies.push_back(body->id);
        return;
        }
      (void)body->ensureDynamicsAux();
      body->buoyancyInitPending = false;
      body->buoyancyPreserveSleep = false;
      unmarkBuoyancyPending(*body);
      }
    auto& aux = *body->aux;
    BuoyancyBody target {body->id,aux.buoyancyShape.GetPtr(),aux.buoyancyFraction,
      aux.waterInitialized,aux.inWater,aux.waterSleepDisabled,aux.waterPreserveSleep,
      aux.waterRestTime,aux.waterY,aux.waterVolume,aux.nextSplashStep,aux.waterFlowProbeRev,body,nullptr,0};
    sample(target);
    if(aux.waterInitialized) {
      body->buoyancyInitPending = false;
      body->buoyancyPreserveSleep = false;
      unmarkBuoyancyPending(*body);
      }
    if(aux.inWater) {
      markBuoyancyWet(*body);
      anyBuoyancyWet = true;
      waterBodies.push_back(target);
      } else {
      unmarkBuoyancyWet(*body);
      if(waterField!=nullptr && bodyNoLock.IsActive(body->id))
        impl->airDragBodies.push_back(body->id);
      }
    };

  if(waterSurface || hasVolumes || volumesDirty) {
    for(size_t i=buoyancyPending.size(); i-->0; )
      visitDynamic(buoyancyPending[i]);
    }
  for(size_t i=buoyancyWet.size(); i-->0; )
    visitDynamic(buoyancyWet[i]);
  for(auto* body : impl->activeBuoyancyScratch)
    visitDynamic(body);

  for(auto* rig : ragdolls) {
    if(impl->meleeSubsteps==0 && rig->isKinematic())
      continue;
    auto& parts = rig->buoyancyParts();
    if(parts.empty())
      continue;
    const bool sleeping = rig->isSleeping();
    if(sleeping) {
      bool anyNeed = false;
      for(const auto& p : parts) {
        if(!p.initialized || p.inWater) {
          anyNeed = true;
          break;
          }
        }
      if(!anyNeed)
        continue;
      }
    const auto& bones = rig->boneIndices();
    for(size_t i=0; i<parts.size(); ++i) {
      auto& p = parts[i];
      BuoyancyBody target {JPH::BodyID(p.body),nullptr,p.fraction,p.initialized,p.inWater,
        p.sleepDisabled,p.preserveSleep,p.restTime,p.waterY,p.volume,p.nextSplashStep,p.flowProbeRev,nullptr,rig,uint32_t(bones[i])};
      if(waterSurface || hasVolumes || volumesDirty) {
        sample(target);
        anyBuoyancyWet |= target.inWater;
        }
      if(target.inWater || (waterField!=nullptr && !sleeping))
        waterBodies.push_back(target);
      }
    }
  if(waterVolumes!=nullptr) {
    impl->lastWaterVolumesRevision = waterVolumes->revision();
    impl->lastWaterVolumesStructureRevision = waterVolumes->structureRevision();
    }
  }

void CollisionWorld::applyBuoyancyStep(float seconds) {
  FrameProfile::Scope timing(FrameProfile::Zone::Water);
  // Jolt invokes step listeners while all body mutexes are held. Water rays
  // ran before Update; this callback only touches our cached wet rigid bodies
  // through the NoLock interface and never invokes game callbacks.
  if(waterField!=nullptr) {
    for(const auto id : impl->airDragBodies) {
      JPH::BodyLockWrite lock(impl->system.GetBodyLockInterfaceNoLock(),id);
      if(!lock.Succeeded()) continue;
      auto& body=lock.GetBody();
      if(!body.IsDynamic() || !body.IsActive()) continue;
      const auto flow=waterField->sample(toCentimeters(body.GetCenterOfMassPosition()));
      if(flow.airDrag<=0.f || flow.velocityMs.quadLength()<=1.0f) continue;
      const JPH::Vec3 fluidVel(flow.velocityMs.x,flow.velocityMs.y,flow.velocityMs.z);
      const float k=std::clamp(flow.airDrag*seconds*1.6f,0.f,0.35f);
      body.SetLinearVelocity(body.GetLinearVelocity()+(fluidVel-body.GetLinearVelocity())*k);
      }
    }
  for(auto& target:impl->waterBodies) {
    if(!target.inWater) {
      if(waterField==nullptr) continue;
      JPH::BodyLockWrite lock(impl->system.GetBodyLockInterfaceNoLock(),target.id);
      if(!lock.Succeeded()) continue;
      auto& body=lock.GetBody();
      if(!body.IsDynamic() || !body.IsActive()) continue;
      const auto flow=waterField->sample(toCentimeters(body.GetCenterOfMassPosition()));
      if(flow.airDrag<=0.f || flow.velocityMs.quadLength()<=1.0f) continue;
      const JPH::Vec3 fluidVel(flow.velocityMs.x,flow.velocityMs.y,flow.velocityMs.z);
      const float k=std::clamp(flow.airDrag*seconds*1.6f,0.f,0.35f);
      body.SetLinearVelocity(body.GetLinearVelocity()+(fluidVel-body.GetLinearVelocity())*k);
      continue;
      }
    JPH::BodyLockWrite lock(impl->system.GetBodyLockInterfaceNoLock(),target.id);
    if(!lock.Succeeded()) continue;
    auto& body=lock.GetBody();
    if(!body.IsActive()) continue;
    const auto* shape=target.shape!=nullptr ? target.shape : body.GetShape();
    float total=0,submerged=0;
    JPH::Vec3 buoyancyCenter=JPH::Vec3::sZero();
    submergedVolume(body,*shape,target.waterY*.01f,total,submerged,buoyancyCenter);
    target.volume=submerged;
    if(total<=0.f || submerged<=0.f) continue;
    const float inverseMass=body.GetMotionProperties()->GetInverseMass();
    const float factor=target.fraction>0.f ? 1.f/target.fraction : 1000.f*total*inverseMass;
    float viscosity=1.f;
    JPH::Vec3 fluidVel=JPH::Vec3::sZero();
    if(waterField || streams || rivers || liveWater || (waterVolumes!=nullptr && !waterVolumes->empty())) {
      const auto flow=sampleWaterVelocity(toCentimeters(body.GetCenterOfMassPosition()),target.waterY);
      viscosity=std::max(0.f,flow.viscosity);
      fluidVel=JPH::Vec3(flow.velocityMs.x,flow.velocityMs.y,flow.velocityMs.z);
      }
    // Dampen velocity relative to the local fluid current (exact identity when viscosity == 1.f and fluidVel == 0).
    const float supportedMass=std::clamp((submerged/total)*factor,0.f,1.f);
    if(viscosity==1.f) {
      const float damping=std::exp(-2.f*supportedMass*seconds);
      body.SetLinearVelocity(fluidVel+(body.GetLinearVelocity()-fluidVel)*damping);
      body.SetAngularVelocity(body.GetAngularVelocity()*damping);
      body.ApplyBuoyancyImpulse(total,submerged,buoyancyCenter,factor,.8f,.15f,
                                fluidVel,impl->system.GetGravity(),seconds);
      } else {
      const float linearExp=0.5f+1.5f*viscosity;
      const float linearDamping=std::exp(-linearExp*supportedMass*seconds);
      const float flowScale=std::clamp(0.5f+0.5f*viscosity,0.25f,2.f);
      const JPH::Vec3 coupledFluidVel=fluidVel*flowScale;
      const float angularScale=std::max(0.25f,viscosity);
      const float angularDamping=std::exp(-2.f*angularScale*supportedMass*seconds);
      body.SetLinearVelocity(coupledFluidVel+(body.GetLinearVelocity()-coupledFluidVel)*linearDamping);
      body.SetAngularVelocity(body.GetAngularVelocity()*angularDamping);
      body.ApplyBuoyancyImpulse(total,submerged,buoyancyCenter,factor,
                                0.8f*std::max(0.25f,viscosity),
                                0.15f*angularScale,
                                coupledFluidVel,impl->system.GetGravity(),seconds);
      }
    }
  }

void CollisionWorld::finishBuoyancy(float seconds) {
  if(!buoyancy || !anyBuoyancyWet || impl->system.GetNumActiveBodies(JPH::EBodyType::RigidBody)==0) return;
  FrameProfile::Scope timing(FrameProfile::Zone::Water);
  for(auto& target:impl->waterBodies) {
    if(!target.inWater) continue;
    {
      JPH::BodyLockWrite lock(impl->system.GetBodyLockInterface(),target.id);
      if(!lock.Succeeded()) continue;
      auto& body=lock.GetBody();
      if(!body.IsActive()) continue;
      const auto* shape=target.shape!=nullptr ? target.shape : body.GetShape();
      const float radius=shape->GetLocalBounds().GetExtent().Length();
      const float pointSpeed=body.GetLinearVelocity().Length()+radius*body.GetAngularVelocity().Length();
      float fluidSpeed=0.f;
      if(waterField || streams || rivers || liveWater || (waterVolumes!=nullptr && !waterVolumes->empty()))
        fluidSpeed=sampleWaterVelocity(toCentimeters(body.GetCenterOfMassPosition()),target.waterY).velocityMs.length();
      target.restTime=(pointSpeed<.01f && fluidSpeed<.15f) ? target.restTime+seconds : 0.f;
      // Let Jolt sleep the whole contact island together. Deactivating one
      // float by itself can freeze a support while its neighbour still moves,
      // immediately waking it and dropping its water support mid-update.
      if(target.restTime>=2.f && target.sleepDisabled) {
        body.SetAllowSleeping(true);
        target.sleepDisabled=false;
        }
      else if(target.restTime==0.f && !target.sleepDisabled) {
        body.SetAllowSleeping(false);
        target.sleepDisabled=true;
        }
      }
    }
  }

std::vector<CollisionWorld::WaterBodySnapshot> CollisionWorld::waterBodySnapshot() const {
  std::vector<WaterBodySnapshot> result;
  auto emitSnapshot = [&](JPH::BodyID id, const JPH::Shape* customShape, float targetFraction,
                          CollisionBody* wrapper, Ragdoll* rig, uint32_t bone) {
    WaterBodySnapshot entry;
    entry.body=wrapper;
    entry.ragdoll=rig;
    entry.bone=bone;
    entry.nativeId=id.GetIndexAndSequenceNumber();
    entry.targetFraction=targetFraction;
    Tempest::Vec3 center;
    {
      JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(),id);
      if(!lock.Succeeded()) return;
      const auto& body=lock.GetBody();
      const auto transform=body.GetWorldTransform();
      float matrix[16];
      for(JPH::uint c=0;c<4;++c) {
        const auto column=transform.GetColumn4(c);
        const float scale=wrapper!=nullptr && c<3 ? wrapper->scale[c] : 1.f;
        for(JPH::uint r=0;r<4;++r) matrix[c*4+r]=column[r]*scale;
        }
      matrix[12]*=100.f; matrix[13]*=100.f; matrix[14]*=100.f;
      entry.transform.setData(matrix);
      const auto* shape=customShape!=nullptr ? customShape : body.GetShape();
      const auto bounds=shape->GetWorldSpaceBounds(body.GetCenterOfMassTransform(),JPH::Vec3::sOne());
      entry.worldBounds[0]=toCentimeters(bounds.mMin);
      entry.worldBounds[1]=toCentimeters(bounds.mMax);
      // The broad-phase box can include empty corners of a rotated hull.
      const auto collisionBounds=body.GetObjectLayer()==DynamicWorld::C_Item ? itemCollisionBounds(body) : body.GetWorldSpaceBounds();
      entry.collisionBounds[0]=toCentimeters(collisionBounds.mMin);
      entry.collisionBounds[1]=toCentimeters(collisionBounds.mMax);
      entry.mass=1.f/body.GetMotionProperties()->GetInverseMass();
      entry.density=entry.mass/shape->GetVolume();
      entry.sleeping=!body.IsActive();
      entry.velocity=toCentimeters(body.GetLinearVelocity());
      center=toCentimeters(body.GetCenterOfMassPosition());
      }
    if((waterSurface || (waterVolumes!=nullptr && !waterVolumes->empty())) &&
       (!terrain || !terrain->window() || terrain->ready(center,center)) &&
       queryWaterSurface(center,entry.worldBounds[0].y,entry.waterY)) {
      JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(),id);
      if(lock.Succeeded()) {
        const auto& body=lock.GetBody();
        const auto* shape=customShape!=nullptr ? customShape : body.GetShape();
        float total=0,submerged=0;
        JPH::Vec3 centerOfBuoyancy;
        submergedVolume(body,*shape,entry.waterY*.01f,total,submerged,centerOfBuoyancy);
        entry.submergedFraction=total>0.f ? submerged/total : 0.f;
        entry.inWater=submerged>0.f;
        }
      }
    else entry.waterY=0.f;
    result.push_back(std::move(entry));
    };
  for(auto* body : rigid) {
    if(!waterThing(body->category())) continue;
    emitSnapshot(body->id, body->aux ? body->aux->buoyancyShape.GetPtr() : nullptr,
                 body->aux ? body->aux->buoyancyFraction : 0.f, body, nullptr, 0);
    }
  for(auto* rig : ragdolls) {
    const auto& bones = rig->boneIndices();
    const auto& parts = rig->buoyancyParts();
    for(size_t i=0; i<parts.size(); ++i)
      emitSnapshot(JPH::BodyID(parts[i].body), nullptr, parts[i].fraction, nullptr, rig, uint32_t(bones[i]));
    }
  return result;
  }
