#include "collisionworld.h"
#include "settings.h"
#include "collisionworld_internal.h"
#include "terrainqueries.h"
#include "physicvbo.h"
#include "physicmeshshape.h"
#include "dynamicworld.h"
#include "ragdoll.h"
#include "cloth.h"
#include "frameprofile.h"
#include "loadprobe.h"
#include "benchprobe.h"
#include "physicshost.h"
#include "sha256.h"
#include <Tempest/Log>

#include <cstdlib>
#include <optional>

#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/UnorderedSet.h>
#include <Jolt/Core/StreamOut.h>
#include <Jolt/Geometry/ClosestPoint.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/PhysicsStepListener.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/EstimateCollisionResponse.h>
#include <Jolt/Physics/Collision/InternalEdgeRemovingCollector.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/ShapeFilter.h>
#include <Jolt/Physics/Collision/TransformedShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <limits>
#include <iterator>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <unordered_map>
#ifdef __APPLE__
#include <sys/types.h>
#include <sys/sysctl.h>
#endif

namespace {
  // A detached TransformedShape reports an invalid BodyID. Only its collector
  // can supply the surface. Never reinterpret a failed lock of a real body.
  struct QueryTarget {
    QueryTarget(const JPH::BodyLockInterface& locks,JPH::BodyID id,const TerrainQueries::Surface* surface)
      :lock(locks,id),surface(id.IsInvalid() ? surface : nullptr) {}
    bool valid() const { return lock.Succeeded() || (surface && surface->body); }
    CollisionWorld::CollisionBody* object() const {
      return surface ? surface->body.get() : reinterpret_cast<CollisionWorld::CollisionBody*>(lock.GetBody().GetUserData());
      }
    int category() const { return surface ? object()->category() : logicalCategory(lock.GetBody().GetObjectLayer()); }
    const JPH::Shape* shape() const { return surface ? surface->shape.mShape.GetPtr() : lock.GetBody().GetShape(); }
    JPH::TransformedShape transformed() const { return surface ? surface->shape : lock.GetBody().GetTransformedShape(); }
    JPH::RMat44 transform() const { return surface ? surface->shape.GetWorldTransform() : lock.GetBody().GetWorldTransform(); }
    JPH::Vec3 normal(JPH::SubShapeID face,JPH::RVec3Arg point) const {
      return surface ? surface->shape.GetWorldSpaceSurfaceNormal(face,point) :
                       lock.GetBody().GetWorldSpaceSurfaceNormal(face,point);
      }
    JPH::BodyLockRead lock;
    const TerrainQueries::Surface* surface;
    };

  using Surface=TerrainQueries::Surface;

  JPH::AABox segmentBounds(JPH::Vec3Arg from,JPH::Vec3Arg to,float radius=0.f) {
    JPH::AABox box(from,from);
    box.Encapsulate(to);
    box.ExpandBy(JPH::Vec3::sReplicate(radius));
    return box;
    }

  // Hits on detached placements have no BodyID. Keep their source in the
  // same order as the appended contacts, including multi-triangle contacts.
  struct StartupContacts {
    void collect(TerrainQueries& terrain,const JPH::Shape* shape,JPH::RMat44Arg pose,
                 const JPH::CollideShapeSettings& settings,JPH::RVec3Arg base,
                 JPH::AllHitCollisionCollector<JPH::CollideShapeCollector>& hits) {
      auto bounds=shape->GetWorldSpaceBounds(pose,JPH::Vec3::sOne());
      bounds.ExpandBy(JPH::Vec3::sReplicate(settings.mMaxSeparationDistance));
      first=hits.mHits.size();
      terrain.objects()->visitStartup(bounds,[&](const Surface& surface) {
        surface.shape.CollideShape(shape,JPH::Vec3::sOne(),pose,settings,base,hits);
        sources.resize(hits.mHits.size()-first,&surface);
        });
      }
    const Surface* at(size_t index,const TerrainQueries* terrain) const {
      if(index>=first && index-first<sources.size())
        return sources[index-first];
      return terrain ? &terrain->land() : nullptr;
      }
    size_t first=size_t(-1);
    std::vector<const Surface*> sources;
    };

  struct SweepCollector final : JPH::CastShapeCollector {
    explicit SweepCollector(JPH::Vec3Arg direction):direction(direction) {}
    void AddHit(const JPH::ShapeCastResult& result) override {
      if(result.mFraction>=1.f)
        return;
      // The old conservative advancement rejected contacts whose separation grows.
      if(result.mFraction==0.f && direction.Dot(result.mPenetrationAxis)<=std::numeric_limits<float>::epsilon())
        return;
      if(!hadHit || result.mFraction<=hit.mFraction) {
        hit = result;
        selected=current;
        hadHit = true;
        UpdateEarlyOutFraction(result.mFraction);
        }
      }
    bool HadHit() const { return hadHit; }
    const JPH::Vec3 direction;
    JPH::ShapeCastResult hit;
    const Surface* current=nullptr;
    const Surface* selected=nullptr;
    bool hadHit = false;
    };

  struct Transform {
    JPH::Vec3 position;
    JPH::Quat rotation;
    JPH::Vec3 scale;
    };

  Transform toTransform(const Tempest::Matrix4x4& matrix) {
    const auto* m = matrix.data();
    auto x = JPH::Vec3(m[0],m[1],m[2]);
    auto y = JPH::Vec3(m[4],m[5],m[6]);
    auto z = JPH::Vec3(m[8],m[9],m[10]);
    auto s = JPH::Vec3(std::max(x.Length(),0.00001f), std::max(y.Length(),0.00001f), std::max(z.Length(),0.00001f));
    if(x.Cross(y).Dot(z)<0.f)
      s.SetX(-s.GetX());
    for(JPH::uint i=0;i<3;++i)
      if(std::abs(s[i]-1.f)<0.00001f)
        s.SetComponent(i,1.f);
    auto rotation = JPH::Mat44(JPH::Vec4(x/s.GetX(),0), JPH::Vec4(y/s.GetY(),0),
                              JPH::Vec4(z/s.GetZ(),0), JPH::Vec3::sZero()).GetQuaternion().Normalized();
    return {JPH::Vec3(m[12]*0.01f,m[13]*0.01f,m[14]*0.01f),rotation,s};
    }

  JPH::ShapeRefC scaledShape(const JPH::Shape* shape, JPH::Vec3Arg scale) {
    if(scale==JPH::Vec3::sOne())
      return shape;
    auto result = shape->ScaleShape(scale);
    if(result.HasError())
      throw std::runtime_error("Jolt shape scale: " + std::string(result.GetError().c_str()));
    return result.Get();
    }

  const std::string& emptyString() {
    static const std::string empty;
    return empty;
    }

  Tempest::Matrix4x4 bodyMatrix(const JPH::RMat44& transform, JPH::Vec3Arg scale) {
    Tempest::Matrix4x4 result;
    float m[16];
    for(JPH::uint c=0;c<4;++c) {
      auto column = transform.GetColumn4(c);
      const float factor = c<3 ? scale[c] : 1.f;
      m[c*4+0] = column.GetX()*factor;
      m[c*4+1] = column.GetY()*factor;
      m[c*4+2] = column.GetZ()*factor;
      m[c*4+3] = column.GetW();
      }
    m[12] *= 100.f;
    m[13] *= 100.f;
    m[14] *= 100.f;
    result.setData(m);
    return result;
    }

  void populateFloorFaceCache(const JPH::Body& body, JPH::SubShapeID subShape, JPH::Vec3Arg surfaceNormal,
                              JPH::Vec3Arg originM, CollisionWorld::FloorHitCache& cache) {
    cache.faceEdgeCount = 0;
    if(!std::isfinite(surfaceNormal.GetX()) || !std::isfinite(surfaceNormal.GetY()) ||
       !std::isfinite(surfaceNormal.GetZ()) || surfaceNormal.GetY()<=0.05f)
      return;
    JPH::Shape::SupportingFace face;
    body.GetTransformedShape().GetSupportingFace(subShape,-surfaceNormal,JPH::RVec3(originM),face);
    const JPH::uint n = face.size();
    if(n<3u || n>static_cast<JPH::uint>(CollisionWorld::FloorHitCache::MaxFaceVerts))
      return;
    for(JPH::uint i=0; i<n; ++i) {
      if(!std::isfinite(face[i].GetX()) || !std::isfinite(face[i].GetY()) || !std::isfinite(face[i].GetZ()))
        return;
      }
    const JPH::Vec3 computedNormal = (face[1]-face[0]).Cross(face[2]-face[0]);
    if(computedNormal.LengthSq()<=1.0e-10f)
      return;
    const JPH::Vec3 unitNormal = computedNormal.Normalized();
    if(unitNormal.GetY()<=0.05f || unitNormal.Dot(surfaceNormal)<=0.99f)
      return;
    for(JPH::uint i=0; i<n; ++i) {
      if(std::abs((face[i]-face[0]).Dot(unitNormal))>1.0e-3f)
        return;
      }
    float sign = 0.f;
    float nxBuf[CollisionWorld::FloorHitCache::MaxFaceVerts] = {};
    float nzBuf[CollisionWorld::FloorHitCache::MaxFaceVerts] = {};
    for(JPH::uint i=0; i<n; ++i) {
      const JPH::Vec3& a = face[i];
      const JPH::Vec3& b = face[(i+1u)%n];
      const JPH::Vec3& c = face[(i+2u)%n];
      const float ex0 = b.GetX()-a.GetX();
      const float ez0 = b.GetZ()-a.GetZ();
      const float ex1 = c.GetX()-b.GetX();
      const float ez1 = c.GetZ()-b.GetZ();
      const float lenSq = ex0*ex0+ez0*ez0;
      if(lenSq<0.015f*0.015f)
        return;
      const float cross = ex0*ez1-ez0*ex1;
      if(std::abs(cross)<=1.0e-6f)
        return;
      if(i==0u) {
        sign = cross>0.f ? 1.f : -1.f;
        } else if(cross*sign<=0.f) {
        return;
        }
      const float invLen = 1.f/std::sqrt(lenSq);
      const float nx = sign*(-ez0*invLen);
      const float nz = sign*(ex0*invLen);
      if((c.GetX()-a.GetX())*nx+(c.GetZ()-a.GetZ())*nz<=0.f)
        return;
      nxBuf[i] = nx;
      nzBuf[i] = nz;
      }
    cache.planeRef[0] = originM.GetX()+face[0].GetX();
    cache.planeRef[1] = originM.GetY()+face[0].GetY();
    cache.planeRef[2] = originM.GetZ()+face[0].GetZ();
    cache.planeNormal[0] = unitNormal.GetX();
    cache.planeNormal[1] = unitNormal.GetY();
    cache.planeNormal[2] = unitNormal.GetZ();
    for(JPH::uint i=0; i<n; ++i) {
      cache.edgeX[i] = originM.GetX()+face[i].GetX();
      cache.edgeZ[i] = originM.GetZ()+face[i].GetZ();
      cache.edgeNx[i] = nxBuf[i];
      cache.edgeNz[i] = nzBuf[i];
      }
    cache.faceEdgeCount = static_cast<uint8_t>(n);
    }

  bool matchesFloorFaceCache(const CollisionWorld::FloorHitCache& cache, JPH::Vec3Arg originM, float maxDyM) {
    if(cache.faceEdgeCount<3u || cache.faceEdgeCount>CollisionWorld::FloorHitCache::MaxFaceVerts ||
       cache.planeNormal[1]<=0.05f)
      return false;
    const float px = originM.GetX();
    const float py = originM.GetY();
    const float pz = originM.GetZ();
    for(uint8_t i=0; i<cache.faceEdgeCount; ++i) {
      const float d = (px-cache.edgeX[i])*cache.edgeNx[i]+(pz-cache.edgeZ[i])*cache.edgeNz[i];
      if(d<0.005f)
        return false;
      }
    const float hitYM = cache.planeRef[1]-
        (cache.planeNormal[0]*(px-cache.planeRef[0])+cache.planeNormal[2]*(pz-cache.planeRef[2]))/cache.planeNormal[1];
    return py>=hitYM+0.01f && (py-hitYM)<=maxDyM-0.01f;
    }

  }

JPH::TransformedShape TerrainObjects::Entry::transformed(const Tempest::Matrix4x4& matrix) const {
  const auto transform=toTransform(matrix);
  JPH::TransformedShape result;
  // Includes cold placements during navigation export and reindexing.
  result.mShape=source ? source->get(label).mesh.shape(source->split) : shape;
  if(!result.mShape) throw std::runtime_error("missing collision shape "+label);
  result.SetWorldTransform(transform.position,transform.rotation,transform.scale);
  return result;
  }

TerrainObjects::Surface TerrainObjects::makeSurface(const Entry& entry) const {
  const auto transform=toTransform(entry.pose);
  const auto* mesh=entry.source ? &entry.source->get(entry.label).mesh : entry.mesh;
  const auto shape=entry.source ? mesh->shape(entry.source->split) : entry.shape;
  if(!shape) throw std::runtime_error("missing collision shape "+entry.label);
  Surface surface;
  surface.body.reset(new Body(world,shape,DynamicWorld::C_Object));
  auto& body=*surface.body;
  body.mesh=mesh;
  if(entry.source) body.meshOwner=entry.source->resident;
  world.createBody(body,entry.pose,entry.friction,entry.kinematic,false,0.f,false,false,true);
  body.setLabel(entry.label);
  body.setPayload(entry.payload,entry.payloadType);
  surface.shape.mShape=body.scaledShape;
  surface.shape.SetWorldTransform(transform.position,transform.rotation,JPH::Vec3::sOne());
  return surface;
  }

void Physics::initialize() {
  struct Registration {
    Registration() {
      JPH::RegisterDefaultAllocator();
      JPH::Factory::sInstance = new JPH::Factory();
      JPH::RegisterTypes();
      }
    ~Registration() {
      JPH::UnregisterTypes();
      delete JPH::Factory::sInstance;
      JPH::Factory::sInstance = nullptr;
      }
    };
  static Registration registration;
  }

uint32_t Physics::triangleData(const JPH::Shape& shape, JPH::SubShapeID subShape) {
  JPH::SubShapeID remainder;
  auto* leaf = shape.GetLeafShape(subShape,remainder);
  if(leaf!=nullptr && leaf->GetSubType()==JPH::EShapeSubType::Mesh)
    return static_cast<const JPH::MeshShape*>(leaf)->GetTriangleUserData(remainder);
  return 0;
  }

CollisionWorld::CollisionWorld(PhysicsHost* host):host(host) {
  Physics::initialize();
  impl = std::make_unique<Impl>();
  // Jolt orders the dynamic body before static terrain. A sliding item needs
  // the same internal edge filtering on a resident mesh as on a compound.
  // Enabling it on the mesh itself also changes support for spinning fragments.
  impl->system.SetSimCollideBodyVsBody([](const JPH::Body& a,const JPH::Body& b,JPH::Mat44Arg ta,JPH::Mat44Arg tb,
                                          JPH::CollideShapeSettings& settings,JPH::CollideShapeCollector& hits,
                                          const JPH::ShapeFilter& filter) {
    if(a.GetObjectLayer()!=DynamicWorld::C_Item || b.GetObjectLayer()!=DynamicWorld::C_Landscape ||
       !b.IsStatic() || b.GetShape()->GetSubType()!=JPH::EShapeSubType::Mesh)
      return JPH::PhysicsSystem::sDefaultSimCollideBodyVsBody(a,b,ta,tb,settings,hits,filter);
    settings.mActiveEdgeMode=JPH::EActiveEdgeMode::CollideWithAll;
    JPH::InternalEdgeRemovingCollector::sCollideShapeVsShape(a.GetShape(),b.GetShape(),JPH::Vec3::sOne(),JPH::Vec3::sOne(),
                                                            ta,tb,{},{},settings,hits,filter);
    });
  impl->waterStep=[this](float seconds) { applyBuoyancyStep(seconds); };
  if(const auto* mode=std::getenv("JIVAT_MELEE_BENCH"); mode!=nullptr &&
     (std::string_view(mode)=="blade" || std::string_view(mode)=="blade-motors"))
    impl->meleeSubsteps=2;
  }

CollisionWorld::~CollisionWorld() {
  impl->system.SetBodyActivationListener(nullptr);
  for(const auto& blade:impl->meleeBlades) {
    impl->system.GetBodyInterface().RemoveBody(blade.body);
    impl->system.GetBodyInterface().DestroyBody(blade.body);
    }
  while(!ragdolls.empty())
    ragdolls.back()->detach();
  while(!bodies.empty()) {
    auto* body = bodies.back();
    removeBody(*body);
    body->owner = nullptr;
    }
  }

float CollisionWorld::toMeters(float v) {
  return v*0.01f;
  }

JPH::Vec3 CollisionWorld::toMeters(const Tempest::Vec3& v) {
  return JPH::Vec3(v.x*0.01f,v.y*0.01f,v.z*0.01f);
  }

Tempest::Vec3 CollisionWorld::toCentimeters(JPH::Vec3Arg v) {
  return Tempest::Vec3(v.GetX()*100.f,v.GetY()*100.f,v.GetZ()*100.f);
  }

struct CollisionWorld::CollisionBody::Stored {
  Tempest::Matrix4x4 pose;
  Tempest::Vec3 linear, angular;
  JPH::CollisionGroup group;
  History history;
  float mass=0,friction=0;
  bool sleeping=false,kinematic=false,sensor=false,reduce=true;
  };

CollisionWorld::CollisionBody::CollisionBody(CollisionWorld& owner, JPH::ShapeRefC shape, int category)
  :owner(&owner), baseShape(std::move(shape)), scaledShape(baseShape), categoryId(category) {
  }

CollisionWorld::CollisionBody::~CollisionBody() {
  if(owner!=nullptr && resident())
    owner->removeBody(*this);
  }

CollisionWorld::DynamicBody::DynamicBody(CollisionWorld& owner, JPH::ShapeRefC shape, float mass, int category)
  :CollisionBody(owner,std::move(shape),category), bodyMass(mass) {
  }

CollisionWorld::CollisionBody::DynamicsAux& CollisionWorld::CollisionBody::ensureDynamicsAux() {
  if(!aux) {
    aux = std::make_unique<DynamicsAux>();
    if(dynamicBody) {
      const auto& dyn = static_cast<const DynamicBody&>(*this);
      if(waterThing(categoryId)) {
        aux->waterInitialized = !dyn.buoyancyInitPending;
        aux->waterPreserveSleep = dyn.buoyancyPreserveSleep;
        }
      if(dyn.itemRestValid) {
        if(stored)
          aux->itemRestTransform = stored->pose;
        else if(owner!=nullptr && !id.IsInvalid()) {
          if(const auto* native = owner->impl->system.GetBodyLockInterfaceNoLock().TryGetBody(id))
            aux->itemRestTransform = bodyMatrix(native->GetWorldTransform(),scale);
          }
        }
      }
    }
  return *aux;
  }

void CollisionWorld::CollisionBody::setObjMatrix(const Tempest::Matrix4x4& matrix) {
  if(stored) {
    const auto transform=toTransform(matrix);
    if(scale!=transform.scale) {
      scale=transform.scale;
      scaledShape=::scaledShape(baseShape.GetPtr(),scale);
      if(aux && aux->buoyancyBaseShape)
        aux->buoyancyShape=::scaledShape(aux->buoyancyBaseShape.GetPtr(),scale);
      }
    if(categoryId==DynamicWorld::C_Item && dynamicBody && !aux &&
       static_cast<DynamicBody&>(*this).itemRestValid)
      ensureDynamicsAux();
    stored->pose=matrix;
    if(dynamicBody)
      static_cast<DynamicBody&>(*this).itemRestValid=false;
    return;
    }
  if(owner==nullptr || id.IsInvalid())
    return;
  const Tempest::Vec3 position(matrix.at(3,0),matrix.at(3,1),matrix.at(3,2));
  if(categoryId==DynamicWorld::C_Item &&
     (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z))) {
    if(dynamicBody && !aux && static_cast<DynamicBody&>(*this).itemRestValid)
      ensureDynamicsAux();
    owner->recoverItem(*this,position);
    return;
    }
  auto transform = toTransform(matrix);
  const bool scaleChanged = (scale-transform.scale).LengthSq()>1.0e-10f;
  bool transformChanged = false;
  if(dynamicBody) {
    transformChanged = true;
    } else if(lastTransform!=nullptr) {
    transformChanged = scaleChanged || lastTransform->position!=transform.position || lastTransform->rotation!=transform.rotation;
    } else {
    const auto* native = owner->impl->system.GetBodyLockInterfaceNoLock().TryGetBody(id);
    if(!scaleChanged && native!=nullptr && scaledShape!=nullptr) {
      transformChanged = JPH::Vec3(native->GetCenterOfMassPosition()) !=
                           (transform.position + transform.rotation * scaledShape->GetCenterOfMass()) ||
                         native->GetRotation() != transform.rotation;
      } else {
      transformChanged = true;
      }
    }
  if(!transformChanged)
    return;
  const bool trackLandscape = !scaleChanged && Impl::isLandscapeCategory(categoryId);
  const bool trackCharacter = !scaleChanged && Impl::isCharacterCategory(categoryId);
  JPH::AABox oldBounds;
  bool hasOldBounds = false;
  if(trackLandscape || trackCharacter) {
    if(const auto* native = owner->impl->system.GetBodyLockInterfaceNoLock().TryGetBody(id)) {
      oldBounds = native->GetWorldSpaceBounds();
      hasOldBounds = true;
      }
    }
  if(categoryId==DynamicWorld::C_Item && dynamicBody && !aux &&
     static_cast<DynamicBody&>(*this).itemRestValid)
    ensureDynamicsAux();
  if(scaleChanged) {
    scale = transform.scale;
    scaledShape = ::scaledShape(baseShape.GetPtr(),scale);
    if(aux && aux->buoyancyBaseShape!=nullptr)
      aux->buoyancyShape=::scaledShape(aux->buoyancyBaseShape.GetPtr(),scale);
    owner->impl->system.GetBodyInterface().SetShape(id,scaledShape.GetPtr(),false,JPH::EActivation::DontActivate);
    owner->impl->broadphaseNeedsMaintenance = true;
    }
  owner->impl->system.GetBodyInterface().SetPositionAndRotationWhenChanged(id,transform.position,transform.rotation,JPH::EActivation::DontActivate);
  if(!dynamicBody) {
    if(lastTransform!=nullptr) {
      lastTransform->position = transform.position;
      lastTransform->rotation = transform.rotation;
      } else {
      lastTransform = std::make_unique<LastTransform>(LastTransform{transform.position,transform.rotation});
      }
    }
  if(scaleChanged) {
    if(Impl::isLandscapeCategory(categoryId))
      owner->impl->bumpLandscapeStaticEpoch();
    if(Impl::isCharacterCategory(categoryId))
      owner->impl->bumpCharacterStaticEpoch();
    } else if(trackLandscape || trackCharacter) {
    const auto* native = owner->impl->system.GetBodyLockInterfaceNoLock().TryGetBody(id);
    if(hasOldBounds && native!=nullptr) {
      const auto newBounds = native->GetWorldSpaceBounds();
      if(trackLandscape)
        owner->impl->recordMovedLandscape(*this,oldBounds,newBounds);
      if(trackCharacter)
        owner->impl->recordMovedCharacterPair(oldBounds,newBounds);
      } else {
      if(trackLandscape)
        owner->impl->bumpLandscapeStaticEpoch();
      if(trackCharacter)
        owner->impl->bumpCharacterStaticEpoch();
      }
    }
  if(Impl::isOccluderOnly(categoryId))
    ++owner->impl->occluderEpoch;
  owner->bumpGeometryEpoch();
  if(categoryId==DynamicWorld::C_Item && dynamicBody) {
    auto& dyn = static_cast<DynamicBody&>(*this);
    dyn.itemRestValid = false;
    dyn.itemSyncedSleeping = false;
    owner->markItemRecoveryDirty(dyn);
    owner->markItemSyncDirty(dyn);
    }
  }

void CollisionWorld::CollisionBody::restoreTransform(const Tempest::Matrix4x4& matrix, bool sleeping) {
  if(owner==nullptr || (!stored && id.IsInvalid()))
    return;
  const Tempest::Vec3 position(matrix.at(3,0),matrix.at(3,1),matrix.at(3,2));
  if(categoryId==DynamicWorld::C_Item && !stored &&
     (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z))) {
    if(dynamicBody && !aux && static_cast<DynamicBody&>(*this).itemRestValid)
      ensureDynamicsAux();
    owner->recoverItem(*this,position);
    return;
    }
  if(dynamicBody && !aux && sleeping)
    static_cast<DynamicBody&>(*this).itemRestValid = false;
  setObjMatrix(matrix);
  if((dynamicBody && !sleeping) || aux)
    ensureDynamicsAux().itemRestTransform=matrix;
  if(stored) {
    stored->sleeping=sleeping;
    stored->linear=stored->angular={};
    if(aux) {
      aux->waterInitialized=false;
      aux->waterPreserveSleep=sleeping;
      aux->inWater=false;
      aux->waterRestTime=0;
      }
    if(dynamicBody && waterThing(categoryId)) {
      auto& dyn = static_cast<DynamicBody&>(*this);
      dyn.buoyancyInitPending = true;
      dyn.buoyancyPreserveSleep = sleeping;
      }
    if(dynamicBody && categoryId==DynamicWorld::C_Item) {
      const auto t = toTransform(matrix);
      const bool validPose = std::isfinite(t.position.GetX()) && std::isfinite(t.position.GetY()) &&
                             std::isfinite(t.position.GetZ()) && t.position.GetY()>=owner->bboxMin.GetY()-100.f;
      static_cast<DynamicBody&>(*this).itemRestValid = sleeping && validPose;
      }
    return;
    }
  // A restored sleeping float is already in equilibrium. Discovering its
  // water surface must not turn load into a fresh water entry or wake it.
  bool restoredSleep=sleeping;
  if(sleeping && !owner->buoyancy && waterThing(categoryId) && owner->waterSurface) {
    Tempest::Vec3 center;
    float bottom=0;
    {
      JPH::BodyLockRead lock(owner->impl->system.GetBodyLockInterface(),id);
      if(lock.Succeeded()) {
        const auto& body=lock.GetBody();
        const auto* shape=(aux && aux->buoyancyShape!=nullptr) ? aux->buoyancyShape.GetPtr() : body.GetShape();
        const auto bounds=shape->GetWorldSpaceBounds(body.GetCenterOfMassTransform(),JPH::Vec3::sOne());
        center=toCentimeters(body.GetCenterOfMassPosition());
        bottom=bounds.mMin.GetY()*100.f;
        }
      }
    // OFF changes a saved float, while dry sleeping props retain the previous
    // load behaviour. Query outside the native lock, just like ordinary water.
    float surface=0;
    if((!owner->terrain || !owner->terrain->window() || owner->terrain->ready(center,center)) &&
       owner->waterSurface(center,bottom,surface) && surface>bottom) restoredSleep=false;
    }
  if((dynamicBody && !restoredSleep) || aux) {
    auto& d=ensureDynamicsAux();
    if(!restoredSleep)
      d.itemRestTransform=matrix;
    d.waterInitialized=false;
    d.waterPreserveSleep=restoredSleep;
    d.inWater=false;
    d.waterRestTime=0;
    }
  if(dynamicBody) {
    auto& dyn = static_cast<DynamicBody&>(*this);
    if(waterThing(categoryId)) {
      dyn.buoyancyInitPending = true;
      dyn.buoyancyPreserveSleep = restoredSleep;
      owner->unmarkBuoyancyWet(dyn);
      owner->markBuoyancyPending(dyn);
      }
    if(categoryId==DynamicWorld::C_Item) {
      const auto t = toTransform(matrix);
      const bool validPose = std::isfinite(t.position.GetX()) && std::isfinite(t.position.GetY()) &&
                             std::isfinite(t.position.GetZ()) && t.position.GetY()>=owner->bboxMin.GetY()-100.f;
      dyn.itemRestValid = restoredSleep && validPose;
      if(dyn.itemRestValid)
        owner->unmarkItemRecoveryDirty(dyn);
      else
        owner->markItemRecoveryDirty(dyn);
      dyn.itemSyncedSleeping = false;
      owner->markItemSyncDirty(dyn);
      }
    }
  auto& bodies = owner->impl->system.GetBodyInterface();
  bodies.SetLinearAndAngularVelocity(id,JPH::Vec3::sZero(),JPH::Vec3::sZero());
  if(restoredSleep)
    bodies.DeactivateBody(id);
  else
    bodies.ActivateBody(id);
  }

void CollisionWorld::CollisionBody::setPosition(const Tempest::Vec3& position) {
  if(owner==nullptr || id.IsInvalid())
    return;
  if(categoryId==DynamicWorld::C_Item &&
     (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z))) {
    if(dynamicBody && !aux && static_cast<DynamicBody&>(*this).itemRestValid)
      ensureDynamicsAux();
    owner->recoverItem(*this,position);
    return;
    }
  if(categoryId==DynamicWorld::C_Item && dynamicBody && !aux &&
     static_cast<DynamicBody&>(*this).itemRestValid)
    ensureDynamicsAux();
  const bool trackCharacter = Impl::isCharacterCategory(categoryId);
  JPH::AABox oldBounds;
  bool hasOldBounds = false;
  if(trackCharacter) {
    if(const auto* native = owner->impl->system.GetBodyLockInterfaceNoLock().TryGetBody(id)) {
      oldBounds = native->GetWorldSpaceBounds();
      hasOldBounds = true;
      }
    }
  owner->impl->system.GetBodyInterface().SetPosition(id,toMeters(position),JPH::EActivation::DontActivate);
  if(trackCharacter) {
    const auto* native = owner->impl->system.GetBodyLockInterfaceNoLock().TryGetBody(id);
    if(hasOldBounds && native!=nullptr)
      owner->impl->recordMovedCharacterPair(oldBounds,native->GetWorldSpaceBounds());
    else
      owner->impl->bumpCharacterStaticEpoch();
    }
  if(lastTransform!=nullptr)
    lastTransform->position = toMeters(position);
  if(Impl::isOccluderOnly(categoryId) || Impl::isLandscapeCategory(categoryId))
    ++owner->impl->occluderEpoch;
  owner->bumpGeometryEpoch();
  if(categoryId==DynamicWorld::C_Item && dynamicBody) {
    auto& dyn = static_cast<DynamicBody&>(*this);
    dyn.itemRestValid = false;
    dyn.itemSyncedSleeping = false;
    owner->markItemRecoveryDirty(dyn);
    owner->markItemSyncDirty(dyn);
    }
  }

void CollisionWorld::CollisionBody::retainForItemWake() {
  // Keep an approached sleeper until a later budgeted query can visit it
  // again. This changes neither its native activation nor its velocity.
  if(owner==nullptr)
    return;
  ensureDynamicsAux().itemWakeUntilStep=owner->impl->simulationStep+8;
  }

void CollisionWorld::CollisionBody::setScale(const Tempest::Vec3& value) {
  const auto next = JPH::Vec3(value.x,value.y,value.z);
  if(scale==next)
    return;
  auto result = ::scaledShape(baseShape.GetPtr(),next);
  const bool trackCharacter = owner!=nullptr && !id.IsInvalid() && Impl::isCharacterCategory(categoryId);
  JPH::AABox oldBounds;
  bool hasOldBounds = false;
  if(trackCharacter) {
    if(const auto* native = owner->impl->system.GetBodyLockInterfaceNoLock().TryGetBody(id)) {
      oldBounds = native->GetWorldSpaceBounds();
      hasOldBounds = true;
      }
    }
  scale = next;
  scaledShape = std::move(result);
  if(aux && aux->buoyancyBaseShape!=nullptr)
    aux->buoyancyShape=::scaledShape(aux->buoyancyBaseShape.GetPtr(),scale);
  if(owner==nullptr || id.IsInvalid())
    return;
  owner->impl->system.GetBodyInterface().SetShape(id,scaledShape.GetPtr(),false,JPH::EActivation::DontActivate);
  owner->impl->broadphaseNeedsMaintenance = true;
  if(trackCharacter) {
    const auto* native = owner->impl->system.GetBodyLockInterfaceNoLock().TryGetBody(id);
    if(hasOldBounds && native!=nullptr)
      owner->impl->recordMovedCharacterPair(oldBounds,native->GetWorldSpaceBounds());
    else
      owner->impl->bumpCharacterStaticEpoch();
    }
  if(Impl::isOccluderOnly(categoryId) || Impl::isLandscapeCategory(categoryId))
    ++owner->impl->occluderEpoch;
  owner->bumpGeometryEpoch();
  }

void CollisionWorld::CollisionBody::setShape(JPH::ShapeRefC shape) {
  auto result = ::scaledShape(shape.GetPtr(),scale);
  baseShape = std::move(shape);
  scaledShape = std::move(result);
  if(owner==nullptr || id.IsInvalid())
    return;
  owner->impl->system.GetBodyInterface().SetShape(id,scaledShape.GetPtr(),false,JPH::EActivation::DontActivate);
  owner->impl->broadphaseNeedsMaintenance = true;
  if(Impl::isOccluderOnly(categoryId))
    ++owner->impl->occluderEpoch;
  if(Impl::isLandscapeCategory(categoryId))
    owner->impl->bumpLandscapeStaticEpoch();
  if(Impl::isCharacterCategory(categoryId))
    owner->impl->bumpCharacterStaticEpoch();
  owner->bumpGeometryEpoch();
  }

void CollisionWorld::CollisionBody::setPayload(void* payload, int type) {
  pointer = payload;
  pointerType = type;
  if(owner!=nullptr && dynamicBody && categoryId==DynamicWorld::C_Item &&
     pointerType==DynamicWorld::P_Item && pointer!=nullptr)
    owner->markItemSyncDirty(static_cast<DynamicBody&>(*this));
  }

void CollisionWorld::CollisionBody::setBuoyancyShape(JPH::ShapeRefC shape) {
  if(!shape && !aux)
    return;
  auto& d=ensureDynamicsAux();
  d.buoyancyBaseShape=std::move(shape);
  d.buoyancyShape=d.buoyancyBaseShape ? ::scaledShape(d.buoyancyBaseShape.GetPtr(),scale) : JPH::ShapeRefC{};
  d.waterInitialized=false;
  d.waterRestTime=0;
  if(owner!=nullptr && dynamicBody && waterThing(categoryId)) {
    auto& dyn = static_cast<DynamicBody&>(*this);
    dyn.buoyancyInitPending = true;
    owner->markBuoyancyPending(dyn);
    }
  }

void CollisionWorld::CollisionBody::setBuoyancyFraction(float fraction) {
  const float clean=std::isfinite(fraction) && fraction>0.f ? fraction : 0.f;
  if(clean==0.f && !aux)
    return;
  ensureDynamicsAux().buoyancyFraction=clean;
  }

void CollisionWorld::CollisionBody::setNoiseProfile(ItemMaterial material, asset::MaterialGroup surface, std::string_view what) {
  noiseSurface=surface;
  if(!dynamicBody && !aux)
    return;
  auto& d=ensureDynamicsAux();
  d.noiseMaterial=material;
  d.noiseWhat=what;
  }

void CollisionWorld::CollisionBody::setLabel(std::string_view value) {
  if(value.empty()) {
    debugLabel.reset();
    return;
    }
  if(debugLabel)
    *debugLabel = value;
  else
    debugLabel = std::make_unique<std::string>(value);
  }

const std::string& CollisionWorld::CollisionBody::label() const {
  return debugLabel ? *debugLabel : emptyString();
  }

void CollisionWorld::CollisionBody::setFracturePiece(const JPH::GroupFilter* filter, uint32_t group, uint32_t piece) {
  if(stored) {
    stored->group=JPH::CollisionGroup(filter,group,piece);
    stored->reduce=false;
    return;
    }
  JPH::BodyLockWrite lock(owner->impl->system.GetBodyLockInterface(),id);
  if(!lock.Succeeded()) return;
  auto& native=lock.GetBody();
  native.SetCollisionGroup(JPH::CollisionGroup(filter,group,piece));
  // Reduction merges the manifolds of a compound stave's hulls into four points,
  // and its other hulls sank 2 cm into the ground unresisted. The new body has no contacts yet.
  native.SetUseManifoldReduction(false);
  }

Tempest::Vec3 CollisionWorld::CollisionBody::position() const {
  if(stored)
    return {stored->pose.at(3,0),stored->pose.at(3,1),stored->pose.at(3,2)};
  if(id.IsInvalid())
    return {};
  return toCentimeters(owner->impl->system.GetBodyInterface().GetPosition(id));
  }

Tempest::Vec3 CollisionWorld::CollisionBody::centerOfMass() const {
  if(stored)
    return position()+toCentimeters(toTransform(stored->pose).rotation*scaledShape->GetCenterOfMass());
  if(id.IsInvalid())
    return toCentimeters(scaledShape->GetCenterOfMass());
  return toCentimeters(owner->impl->system.GetBodyInterface().GetCenterOfMassPosition(id));
  }

Tempest::Matrix4x4 CollisionWorld::CollisionBody::matrix() const {
  if(stored)
    return stored->pose;
  if(id.IsInvalid())
    return Tempest::Matrix4x4::mkIdentity();
  return bodyMatrix(owner->impl->system.GetBodyInterface().GetWorldTransform(id),scale);
  }

void CollisionWorld::CollisionBody::getAabb(JPH::Vec3& min, JPH::Vec3& max) const {
  if(stored) {
    const auto t=toTransform(stored->pose);
    const auto box=scaledShape->GetWorldSpaceBounds(
      JPH::Mat44::sRotationTranslation(t.rotation,t.position+t.rotation*scaledShape->GetCenterOfMass()),JPH::Vec3::sOne());
    min=box.mMin;
    max=box.mMax;
    return;
    }
  if(id.IsInvalid() && scaledShape) {
    const auto box=scaledShape->GetLocalBounds();
    min=box.mMin+scaledShape->GetCenterOfMass();
    max=box.mMax+scaledShape->GetCenterOfMass();
    return;
    }
  JPH::BodyLockRead lock(owner->impl->system.GetBodyLockInterface(),id);
  if(!lock.Succeeded()) {
    min = max = JPH::Vec3::sZero();
    return;
    }
  const auto& box = lock.GetBody().GetWorldSpaceBounds();
  min = box.mMin;
  max = box.mMax;
  }

Tempest::Vec3 CollisionWorld::CollisionBody::lowestPoint() const {
  JPH::BodyLockRead lock(owner->impl->system.GetBodyLockInterface(),id);
  if(!lock.Succeeded())
    throw std::runtime_error("Item lowest point requires a native body");
  auto leaf=lock.GetBody().GetTransformedShape();
  JPH::SubShapeID remainder;
  while(leaf.mShape->GetType()==JPH::EShapeType::Decorated)
    leaf=leaf.GetSubShapeTransformedShape(JPH::SubShapeID(),remainder);
  if(leaf.mShape->GetType()!=JPH::EShapeType::Convex)
    throw std::runtime_error("Item lowest point requires a convex shape");
  const auto& shape=static_cast<const JPH::ConvexShape&>(*leaf.mShape);
  const auto direction=leaf.mShapeRotation.Conjugated()*-JPH::Vec3::sAxisY();
  JPH::ConvexShape::SupportBuffer buffer;
  const auto* support=shape.GetSupportFunction(JPH::ConvexShape::ESupportMode::Default,buffer,leaf.GetShapeScale());
  auto point=leaf.mShapeRotation*support->GetSupport(direction)-JPH::Vec3::sAxisY()*support->GetConvexRadius();
  JPH::Shape::SupportingFace face;
  shape.GetSupportingFace(JPH::SubShapeID(),-direction,leaf.GetShapeScale(),
                          JPH::Mat44::sRotation(leaf.mShapeRotation),face);
  JPH::Vec3 sum=JPH::Vec3::sZero();
  size_t count=0;
  for(const auto& vertex:face)
    if(std::abs(vertex.GetY()-point.GetY())<=1.e-6f) {
      sum+=vertex;
      ++count;
      }
  // A flat support face (or edge) has no distinguished vertex. Its centroid
  // gives a deterministic point on the actual envelope, including rotation.
  if(count>1) {
    const auto center=sum/float(count);
    point.SetX(center.GetX());
    point.SetZ(center.GetZ());
    }
  return toCentimeters(leaf.mShapePositionCOM+point);
  }

float CollisionWorld::CollisionBody::mass() const {
  if(stored) return stored->mass;
  if(owner==nullptr || id.IsInvalid()) return 0.f;
  JPH::BodyLockRead lock(owner->impl->system.GetBodyLockInterface(),id);
  if(!lock.Succeeded() || !lock.GetBody().IsDynamic()) return 0.f;
  return 1.f/lock.GetBody().GetMotionProperties()->GetInverseMass();
  }

float CollisionWorld::CollisionBody::friction() const {
  if(stored) return stored->friction;
  if(owner==nullptr || id.IsInvalid()) return 0.f;
  JPH::BodyLockRead lock(owner->impl->system.GetBodyLockInterface(),id);
  return lock.Succeeded() ? lock.GetBody().GetFriction() : 0.f;
  }

bool CollisionWorld::CollisionBody::isMovable() const {
  if(stored) return stored->kinematic || stored->mass>0;
  if(owner==nullptr || id.IsInvalid()) return false;
  JPH::BodyLockRead lock(owner->impl->system.GetBodyLockInterface(),id);
  return lock.Succeeded() && !lock.GetBody().IsStatic();
  }

Tempest::Vec3 CollisionWorld::CollisionBody::velocity() const {
  if(stored) return stored->linear;
  if(owner==nullptr || id.IsInvalid()) return {};
  JPH::BodyLockRead lock(owner->impl->system.GetBodyLockInterface(),id);
  if(!lock.Succeeded() || !lock.GetBody().IsDynamic()) return {};
  return toCentimeters(lock.GetBody().GetLinearVelocity());
  }

Tempest::Vec3 CollisionWorld::CollisionBody::angularVelocity() const {
  if(stored) return stored->angular;
  if(owner==nullptr || id.IsInvalid()) return {};
  JPH::BodyLockRead lock(owner->impl->system.GetBodyLockInterface(),id);
  if(!lock.Succeeded() || !lock.GetBody().IsDynamic()) return {};
  const auto velocity=lock.GetBody().GetAngularVelocity();
  return {velocity.GetX(),velocity.GetY(),velocity.GetZ()};
  }

bool CollisionWorld::CollisionBody::isSleeping() const {
  if(stored) return stored->sleeping;
  if(owner==nullptr || id.IsInvalid()) return true;
  JPH::BodyLockRead lock(owner->impl->system.GetBodyLockInterface(),id);
  return !lock.Succeeded() || !lock.GetBody().IsDynamic() || !lock.GetBody().IsActive();
  }

Npc* noiseCulpritNpc(const CollisionWorld::CollisionBody& body, uint64_t step) {
  if(!body.aux)
    return nullptr;
  const auto culprit=step<=body.aux->noiseCulpritUntilStep ? body.aux->noiseCulprit.lock() : nullptr;
  return culprit!=nullptr ? body.owner->physicsHost()->resolveNpc(culprit) : nullptr;
  }

void CollisionWorld::CollisionBody::setTraceCulprit(Npc* culprit) {
  if(culprit==nullptr) {
    if(aux)
      aux->traceCause.clear();
    return;
    }
  if(owner==nullptr)
    return;
  ensureDynamicsAux().traceCause = owner->host->npcTraceName(*culprit);
  }

const std::string& CollisionWorld::CollisionBody::traceCulprit() const {
  return aux ? aux->traceCause : emptyString();
  }

bool CollisionWorld::CollisionBody::addImpulse(const Tempest::Vec3& impulseNs, Npc* culprit,
                                               const Tempest::Vec3* pointCm) {
  if(owner==nullptr || id.IsInvalid() || !std::isfinite(impulseNs.x) || !std::isfinite(impulseNs.y) ||
     !std::isfinite(impulseNs.z) || (impulseNs.x==0.f && impulseNs.y==0.f && impulseNs.z==0.f)) return false;
  if(pointCm!=nullptr && (!std::isfinite(pointCm->x) || !std::isfinite(pointCm->y) || !std::isfinite(pointCm->z)))
    return false;
  {
    JPH::BodyLockRead lock(owner->impl->system.GetBodyLockInterface(),id);
    if(!lock.Succeeded() || !lock.GetBody().IsDynamic()) return false;
    }
  // BodyInterface adds the impulse in SI units and activates a sleeping body.
  auto& interface=owner->impl->system.GetBodyInterface();
  if(pointCm!=nullptr)
    interface.AddImpulse(id,JPH::Vec3(impulseNs.x,impulseNs.y,impulseNs.z),JPH::RVec3(toMeters(*pointCm)));
  else
    interface.AddImpulse(id,JPH::Vec3(impulseNs.x,impulseNs.y,impulseNs.z));
  auto& d=ensureDynamicsAux();
  d.noiseCulprit=culprit!=nullptr ? owner->host->npcHandle(*culprit) : std::weak_ptr<void>();
  d.noiseCulpritUntilStep=owner->impl->simulationStep+300;
  d.noiseCulpritResolver=&noiseCulpritNpc;
  setTraceCulprit(culprit);
  if(dynamicBody) {
    auto& dyn = static_cast<DynamicBody&>(*this);
    dyn.itemRestValid = false;
    dyn.itemSyncedSleeping = false;
    if(categoryId==DynamicWorld::C_Item)
      owner->markItemSyncDirty(dyn);
    }
  return true;
  }

bool CollisionWorld::CollisionBody::addImpulseAtPoint(const Tempest::Vec3& impulseNs,
                                                      const Tempest::Vec3& pointCm, Npc* culprit) {
  return addImpulse(impulseNs,culprit,&pointCm);
  }

void CollisionWorld::CollisionBody::setVelocity(const Tempest::Vec3& linear, const Tempest::Vec3& angular) {
  if(stored) {
    stored->linear=linear;
    stored->angular=angular;
    return;
    }
  if(dynamicBody) {
    auto& dyn = static_cast<DynamicBody&>(*this);
    dyn.itemSyncedSleeping = false;
    if(categoryId==DynamicWorld::C_Item)
      owner->markItemSyncDirty(dyn);
    }
  owner->impl->system.GetBodyInterface().SetLinearAndAngularVelocity(id,toMeters(linear),JPH::Vec3(angular.x,angular.y,angular.z));
  }

void CollisionWorld::addBody(CollisionBody& body, const Tempest::Matrix4x4& matrix, float friction,
                             bool movable, bool sensor, float mass, bool startSleeping, bool removeInternalEdges, bool suspended) {
  createBody(body,matrix,friction,movable,sensor,mass,startSleeping,removeInternalEdges,suspended);
  if(suspended)
    return;
  const auto activation=mass>0 && !startSleeping ? JPH::EActivation::Activate : JPH::EActivation::DontActivate;
  impl->system.GetBodyInterface().AddBody(body.id,activation);
  registerBody(body);
  }

void CollisionWorld::createBody(CollisionBody& body, const Tempest::Matrix4x4& matrix, float friction,
                                bool movable, bool sensor, float mass, bool startSleeping, bool removeInternalEdges, bool suspended) {
  const auto transform = toTransform(matrix);
  body.scale = transform.scale;
  body.dynamicBody = (mass > 0.f);
  body.lastTransform.reset();
  if(body.dynamicBody && !startSleeping)
    body.ensureDynamicsAux().itemRestTransform = matrix;
  body.scaledShape = ::scaledShape(body.baseShape.GetPtr(),body.scale);
  if(suspended) {
    body.stored=std::make_unique<CollisionBody::Stored>();
    auto& s=*body.stored;
    s.pose=matrix;
    s.mass=mass;
    s.friction=friction;
    s.kinematic=movable;
    s.sensor=sensor;
    s.sleeping=startSleeping || mass==0;
    if(body.dynamicBody && startSleeping && body.categoryId==DynamicWorld::C_Item) {
      const bool validPose = std::isfinite(transform.position.GetX()) && std::isfinite(transform.position.GetY()) &&
                             std::isfinite(transform.position.GetZ()) && transform.position.GetY()>=bboxMin.GetY()-100.f;
      static_cast<DynamicBody&>(body).itemRestValid = validPose;
      }
    return;
    }
  const auto type = mass>0 ? JPH::EMotionType::Dynamic : movable ? JPH::EMotionType::Kinematic : JPH::EMotionType::Static;
  const JPH::ObjectLayer objectLayer = (body.categoryId==DynamicWorld::C_Object && type==JPH::EMotionType::Kinematic)
                                           ? kKinematicObjectLayer
                                           : JPH::ObjectLayer(body.categoryId);
  JPH::BodyCreationSettings settings(body.scaledShape.GetPtr(),transform.position,transform.rotation,type,objectLayer);
  settings.mFriction = friction;
  settings.mEnhancedInternalEdgeRemoval = removeInternalEdges;
  settings.mIsSensor = sensor;
  settings.mUserData = reinterpret_cast<JPH::uint64>(&body);
  if(type==JPH::EMotionType::Kinematic) {
    // Triangle meshes have no volume or inertia, but their animated bodies need motion properties.
    settings.mOverrideMassProperties = JPH::EOverrideMassProperties::MassAndInertiaProvided;
    settings.mMassPropertiesOverride.mMass = 1.f;
    settings.mMassPropertiesOverride.mInertia = JPH::Mat44::sIdentity();
    }
  if(type==JPH::EMotionType::Dynamic) {
    settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
    settings.mMassPropertiesOverride.mMass = mass;
    settings.mMotionQuality = JPH::EMotionQuality::LinearCast;
    settings.mLinearDamping = 0.f;
    settings.mAngularDamping = 0.f;
    if(body.categoryId==DynamicWorld::C_Item && body.shape()->GetSubType()==JPH::EShapeSubType::ConvexHull) {
      // Resolve the impact through stacked thin hulls before integrating
      // their positions. Linear casts alone cannot stop a pile compressing.
      settings.mNumVelocityStepsOverride=32;
      settings.mAngularDamping=0.2f;
      }
    if(body.categoryId==DynamicWorld::C_MovableVob) {
      settings.mLinearDamping = 0.1f;
      settings.mAngularDamping = 0.2f;
      }
    if(DynamicWorld::isFragment(body.categoryId)) {
      settings.mLinearDamping = 0.4f;
      settings.mAngularDamping = 0.6f;
      }
    }
  auto& interface = impl->system.GetBodyInterface();
  auto* native = interface.CreateBody(settings);
  if(native==nullptr)
    throw std::runtime_error("Jolt body capacity exhausted");
  body.id = native->GetID();
  }

void CollisionWorld::addPlacements(std::vector<JPH::BodyID>& ids) {
  if(ids.empty())
    return;
  // Jolt may reorder this scratch array. Keep creation, registration and
  // later destruction in placement order, independent of broadphase order.
  bodies.reserve(bodies.size()+ids.size());
  auto& interface=impl->system.GetBodyInterface();
  const auto count=int(ids.size());
  auto state=interface.AddBodiesPrepare(ids.data(),count);
  interface.AddBodiesFinalize(ids.data(),count,state,JPH::EActivation::DontActivate);
  }

void CollisionWorld::registerBody(CollisionBody& body) {
  impl->broadphaseNeedsMaintenance = true;
  body.bodiesSlot = bodies.size();
  bodies.push_back(&body);
  if(Impl::isOccluderOnly(body.categoryId))
    ++impl->occluderEpoch;
  if(Impl::isLandscapeCategory(body.categoryId))
    impl->bumpLandscapeStaticEpoch();
  if(body.categoryId==DynamicWorld::C_Landscape) {
    impl->bumpCharacterStaticEpoch();
    } else if(Impl::isCharacterCategory(body.categoryId)) {
    if(const auto* native = impl->system.GetBodyLockInterfaceNoLock().TryGetBody(body.id))
      impl->recordMovedCharacterBox(native->GetWorldSpaceBounds());
    else
      impl->bumpCharacterStaticEpoch();
    impl->activeCharacterGridDirty.store(true, std::memory_order_release);
    }
  bumpGeometryEpoch();
  }

std::unique_ptr<CollisionWorld::CollisionBody> CollisionWorld::addCollisionBody(JPH::ShapeRefC shape, const Tempest::Matrix4x4& matrix,
                                                                               float friction, int category, bool movable, bool sensor,
                                                                               const PhysicVbo* mesh, bool suspended) {
  LoadProbe::Vobs::Scope probe("physics_body");
  LoadProbe::Startup::Scope itemProbe(LoadProbe::Startup::PhysicsBody,false,"placed-items");
  auto result = std::unique_ptr<CollisionBody>(new CollisionBody(*this,std::move(shape),category));
  result->mesh = mesh;
  addBody(*result,matrix,friction,movable,sensor,0.f,false,false,suspended);
  return result;
  }

std::unique_ptr<CollisionWorld::CollisionBody> CollisionWorld::addChunkedLandscape(JPH::ShapeRefC shape, const PhysicVbo& mesh,
                                                                                 float friction) {
  // A MeshShape cannot see its neighbour across a child boundary. Collect
  // faces for the entire body pair so Jolt can reject internal edge hits.
  auto result=std::unique_ptr<CollisionBody>(new CollisionBody(*this,std::move(shape),DynamicWorld::C_Landscape));
  result->mesh=&mesh;
  Tempest::Matrix4x4 identity;
  identity.identity();
  addBody(*result,identity,friction,false,false,0.f,false,true);
  return result;
  }

std::unique_ptr<CollisionWorld::DynamicBody> CollisionWorld::addDynamicBody(JPH::ShapeRefC shape, const Tempest::Matrix4x4& matrix,
                                                                           float friction, float mass, int category, bool startSleeping,
                                                                           bool suspended) {
  LoadProbe::Vobs::Scope probe("physics_body");
  LoadProbe::Startup::Scope itemProbe(LoadProbe::Startup::PhysicsBody,false,"placed-items");
  mass = std::isfinite(mass) && mass>0.f ? mass : 1.f;
  auto result = std::unique_ptr<DynamicBody>(new DynamicBody(*this,std::move(shape),mass,category));
  addBody(*result,matrix,friction,false,false,mass,startSleeping,false,suspended);
  if(!suspended) registerDynamic(*result);
  return result;
  }

void CollisionWorld::markItemRecoveryDirty(DynamicBody& body) {
  if(body.id.IsInvalid() || body.dirtyItemRecoverySlot!=size_t(-1))
    return;
  body.dirtyItemRecoverySlot = dirtyItemRecovery.size();
  dirtyItemRecovery.push_back(&body);
  }

void CollisionWorld::unmarkItemRecoveryDirty(DynamicBody& body) {
  const size_t slot = body.dirtyItemRecoverySlot;
  if(slot>=dirtyItemRecovery.size() || dirtyItemRecovery[slot]!=&body)
    return;
  const size_t last = dirtyItemRecovery.size()-1;
  if(slot!=last) {
    dirtyItemRecovery[slot] = dirtyItemRecovery[last];
    dirtyItemRecovery[slot]->dirtyItemRecoverySlot = slot;
    }
  dirtyItemRecovery.pop_back();
  body.dirtyItemRecoverySlot = size_t(-1);
  }

void CollisionWorld::markItemSyncDirty(DynamicBody& body) {
  if(body.id.IsInvalid() || body.dirtyItemSyncSlot!=size_t(-1))
    return;
  body.dirtyItemSyncSlot = dirtyItemSync.size();
  dirtyItemSync.push_back(&body);
  }

void CollisionWorld::unmarkItemSyncDirty(DynamicBody& body) {
  const size_t slot = body.dirtyItemSyncSlot;
  if(slot>=dirtyItemSync.size() || dirtyItemSync[slot]!=&body)
    return;
  const size_t last = dirtyItemSync.size()-1;
  if(slot!=last) {
    dirtyItemSync[slot] = dirtyItemSync[last];
    dirtyItemSync[slot]->dirtyItemSyncSlot = slot;
    }
  dirtyItemSync.pop_back();
  body.dirtyItemSyncSlot = size_t(-1);
  }

void CollisionWorld::markBuoyancyPending(DynamicBody& body) {
  if(body.id.IsInvalid() || body.buoyancyPendingSlot!=size_t(-1))
    return;
  body.buoyancyPendingSlot = buoyancyPending.size();
  buoyancyPending.push_back(&body);
  }

void CollisionWorld::unmarkBuoyancyPending(DynamicBody& body) {
  const size_t slot = body.buoyancyPendingSlot;
  if(slot>=buoyancyPending.size() || buoyancyPending[slot]!=&body)
    return;
  const size_t last = buoyancyPending.size()-1;
  if(slot!=last) {
    buoyancyPending[slot] = buoyancyPending[last];
    buoyancyPending[slot]->buoyancyPendingSlot = slot;
    }
  buoyancyPending.pop_back();
  body.buoyancyPendingSlot = size_t(-1);
  }

void CollisionWorld::markBuoyancyWet(DynamicBody& body) {
  if(body.id.IsInvalid() || body.buoyancyWetSlot!=size_t(-1))
    return;
  body.buoyancyWetSlot = buoyancyWet.size();
  buoyancyWet.push_back(&body);
  }

void CollisionWorld::unmarkBuoyancyWet(DynamicBody& body) {
  const size_t slot = body.buoyancyWetSlot;
  if(slot>=buoyancyWet.size() || buoyancyWet[slot]!=&body)
    return;
  const size_t last = buoyancyWet.size()-1;
  if(slot!=last) {
    buoyancyWet[slot] = buoyancyWet[last];
    buoyancyWet[slot]->buoyancyWetSlot = slot;
    }
  buoyancyWet.pop_back();
  body.buoyancyWetSlot = size_t(-1);
  }

void CollisionWorld::registerDynamic(DynamicBody& body) {
  body.rigidSlot = rigid.size();
  rigid.push_back(&body);
  if(body.categoryId==DynamicWorld::C_Item) {
    body.subRigidSlot = rigidItems.size();
    rigidItems.push_back(&body);
    bool sleepingValid = false;
    if(const auto* native = impl->system.GetBodyLockInterfaceNoLock().TryGetBody(body.id)) {
      const auto p = native->GetPosition();
      sleepingValid = !native->IsActive() &&
                      std::isfinite(p.GetX()) && std::isfinite(p.GetY()) && std::isfinite(p.GetZ()) &&
                      p.GetY()>=bboxMin.GetY()-100.f;
      }
    const bool restAlreadyValid = !body.aux || body.itemRestValid;
    body.itemRestValid = sleepingValid && restAlreadyValid;
    if(!body.itemRestValid)
      markItemRecoveryDirty(body);
    body.itemSyncedSleeping = false;
    markItemSyncDirty(body);
    }
  else if(DynamicWorld::isFragment(body.categoryId)) {
    body.subRigidSlot = rigidFragments.size();
    rigidFragments.push_back(&body);
    }
  if(waterThing(body.categoryId)) {
    if(body.aux && body.aux->inWater) {
      markBuoyancyWet(body);
      } else if(!body.aux || !body.aux->waterInitialized) {
      body.buoyancyInitPending = true;
      markBuoyancyPending(body);
      }
    }
  }

// Keep the game handle, payload, shape and attribution. Native IDs, broadphase
// membership and the solver's contact caches belong to one residency only.
void CollisionWorld::CollisionBody::suspend() {
  if(stored) return;
  auto state=std::make_unique<Stored>();
  state->history=history();
  {
    // Sample all parts of the stored state under the same read lock.
    JPH::BodyLockRead lock(owner->impl->system.GetBodyLockInterface(),id);
    const auto& native=lock.GetBody();
    state->pose=bodyMatrix(native.GetWorldTransform(),scale);
    state->sleeping=!native.IsDynamic() || !native.IsActive();
    state->kinematic=native.IsKinematic();
    state->sensor=native.IsSensor();
    state->friction=native.GetFriction();
    state->group=native.GetCollisionGroup();
    state->reduce=native.GetUseManifoldReduction();
    if(native.IsDynamic()) {
      state->linear=toCentimeters(native.GetLinearVelocity());
      const auto angular=native.GetAngularVelocity();
      state->angular={angular.GetX(),angular.GetY(),angular.GetZ()};
      state->mass=static_cast<DynamicBody*>(this)->bodyMass;
      }
    }
  owner->removeBody(*this);
  lastTransform.reset();
  stored=std::move(state);
  }

void CollisionWorld::CollisionBody::resume() {
  if(!stored) return;
  const auto& s=*stored;
  const bool hadAux=aux!=nullptr;
  const Tempest::Matrix4x4 rest=hadAux ? aux->itemRestTransform : Tempest::Matrix4x4{};
  owner->addBody(*this,s.pose,s.friction,s.kinematic,s.sensor,s.mass,s.sleeping);
  if(hadAux && aux)
    aux->itemRestTransform=rest;
  if(s.mass>0) {
    owner->registerDynamic(*static_cast<DynamicBody*>(this));
    {
      JPH::BodyLockWrite lock(owner->impl->system.GetBodyLockInterface(),id);
      auto& body=lock.GetBody();
      body.SetCollisionGroup(s.group);
      body.SetUseManifoldReduction(s.reduce);
      if(aux && aux->waterSleepDisabled) body.SetAllowSleeping(false);
      }
    if(!s.sleeping)
      owner->impl->system.GetBodyInterface().SetLinearAndAngularVelocity(
          id,toMeters(s.linear),JPH::Vec3(s.angular.x,s.angular.y,s.angular.z));
    if(DynamicWorld::isFragment(categoryId))
      owner->passCharacterOverlaps(*this);
    }
  auto saved=std::move(stored);
  restoreHistory(saved->history);
  }

// An active group can straddle the edge of the prepared terrain. Its support
// is a specific live mover, so this test never asks for landscape coverage.
bool CollisionWorld::CollisionBody::restsOn(const CollisionBody& platform) const {
  if(!resident() || !platform.resident()) return false;
  const auto& bodies=owner->impl->system.GetBodyInterface();
  const auto load=bodies.GetTransformedShape(id);
  const auto deck=bodies.GetTransformedShape(platform.id);
  auto box=load.GetWorldSpaceBounds();
  const float bottom=box.mMin.GetY()+.3f*(box.mMax.GetY()-box.mMin.GetY());
  box.ExpandBy(JPH::Vec3::sReplicate(.01f));
  if(!box.Overlaps(deck.GetWorldSpaceBounds())) return false;
  const auto com=load.GetCenterOfMassTransform();
  const auto base=com.GetTranslation();
  JPH::CollideShapeSettings settings;
  settings.mActiveEdgeMode=JPH::EActiveEdgeMode::CollideOnlyWithActive;
  settings.mMaxSeparationDistance=.01f;
  JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> hits;
  deck.CollideShape(load.mShape,load.GetShapeScale(),com,settings,base,hits);
  for(const auto& hit:hits.mHits)
    if(hit.mPenetrationAxis.NormalizedOr(JPH::Vec3::sZero()).GetY()<=-.6f &&
       (base+hit.mContactPointOn1).GetY()<=bottom) return true;
  return false;
  }

const CollisionWorld::CollisionBody::Support* CollisionWorld::CollisionBody::support() const {
  return aux ? aux->riding.get() : nullptr;
  }

void CollisionWorld::CollisionBody::setSupport(const Support& link) {
  if(link.key.empty()) {
    if(aux)
      aux->riding.reset();
    } else {
    auto& d=ensureDynamicsAux();
    if(d.riding)
      *d.riding=link;
    else
      d.riding=std::make_unique<Support>(link);
    }
  if(stored) stored->history.support=link;
  }

CollisionWorld::CollisionBody::History CollisionWorld::CollisionBody::history() const {
  if(stored) return stored->history;
  if(!aux)
    return {std::string{},0,0,0,touchedByNpc(),Support{}};
  const auto now=owner->simulationStep();
  const auto left=[now](uint64_t end) { return end>now ? uint32_t(end-now) : 0u; };
  return {aux->traceCause,left(aux->itemWakeUntilStep),left(aux->nextNoiseStep),left(aux->nextSplashStep),
          touchedByNpc(),aux->riding ? *aux->riding : Support{}};
  }

void CollisionWorld::CollisionBody::restoreHistory(const History& state) {
  if(stored) stored->history=state;
  setSupport(state.support);
  npcContact.store(state.touched,std::memory_order_relaxed);
  if(!aux && state.cause.empty() && state.wake==0 && state.noise==0 && state.splash==0)
    return;
  auto& d=ensureDynamicsAux();
  const auto now=owner->simulationStep();
  d.traceCause=state.cause;
  d.itemWakeUntilStep=state.wake ? now+state.wake : 0;
  d.nextNoiseStep=now+state.noise;
  d.nextSplashStep=now+state.splash;
  }

uint32_t CollisionWorld::newFractureGroup() {
  if(nextFractureGroup==JPH::CollisionGroup::cInvalidGroup) nextFractureGroup=0x80000000u;
  return nextFractureGroup++;
  }

void CollisionWorld::cycleBodyIds(size_t count) {
  if(count==0)
    return;
  auto& interface = impl->system.GetBodyInterface();
  const JPH::ShapeRefC shape = new JPH::SphereShape(.01f);
  const JPH::BodyCreationSettings settings(shape.GetPtr(),JPH::RVec3::sZero(),JPH::Quat::sIdentity(),
                                           JPH::EMotionType::Static,JPH::ObjectLayer(DynamicWorld::C_Item));
  std::vector<JPH::BodyID> ids;
  ids.reserve(count);
  for(size_t i=0;i<count;++i) {
    auto* native = interface.CreateBody(settings);
    if(native==nullptr)
      throw std::runtime_error("Jolt body capacity exhausted");
    ids.push_back(native->GetID());
    }
  for(const auto& id:ids)
    interface.DestroyBody(id);
  }

namespace {
// Streams Jolt shape state into a digest, like placedItemCensusInputs does.
class ShapeDigest final : public JPH::StreamOut {
  public:
    explicit ShapeDigest(Sha256& digest):digest(digest) {}
    void WriteBytes(const void* data, size_t size) override { digest.update(data,size); }
    bool IsFailed() const override { return false; }
  private:
    Sha256& digest;
  };
}

CollisionWorld::BodyDigest CollisionWorld::bodyDigest() const {
  Sha256 digest;
  ShapeDigest stream(digest);
  JPH::Shape::ShapeToIDMap shapes;
  JPH::Shape::MaterialToIDMap materials;
  const auto u32=[&](uint32_t value) { digest.update(&value,sizeof(value)); };
  const auto vec=[&](JPH::Vec3Arg value) {
    const float xyz[3] = {value.GetX(),value.GetY(),value.GetZ()};
    digest.update(xyz,sizeof(xyz));
    };
  JPH::BodyIDVector ids;
  impl->system.GetBodies(ids);
  BodyDigest result;
  const auto& locks = impl->system.GetBodyLockInterfaceNoLock();
  for(const auto& id:ids) {
    JPH::BodyLockRead lock(locks,id);
    if(!lock.Succeeded())
      continue;
    const auto& body = lock.GetBody();
    ++result.bodies;
    result.active += body.IsActive() ? 1 : 0;
    u32(id.GetIndexAndSequenceNumber());
    u32(uint32_t(body.GetMotionType()));
    u32(uint32_t(logicalCategory(body.GetObjectLayer())));
    u32(uint32_t(body.IsSensor())|(uint32_t(body.IsActive())<<1));
    // Geometry, not just type and bounds: shared shapes are written once,
    // later references write only their ID.
    body.GetShape()->SaveWithChildren(stream,shapes,materials);
    if(body.GetMotionType()==JPH::EMotionType::Kinematic)
      continue;
    vec(JPH::Vec3(body.GetPosition()));
    const auto rotation = body.GetRotation();
    const float quat[4] = {rotation.GetX(),rotation.GetY(),rotation.GetZ(),rotation.GetW()};
    digest.update(quat,sizeof(quat));
    vec(body.GetWorldSpaceBounds().mMin);
    vec(body.GetWorldSpaceBounds().mMax);
    if(body.GetMotionType()==JPH::EMotionType::Dynamic) {
      vec(body.GetLinearVelocity());
      vec(body.GetAngularVelocity());
      }
    }
  result.digest = digest.finish();
  return result;
  }

void CollisionWorld::removeBody(CollisionBody& body) {
  if(body.id.IsInvalid())
    return;
  auto& interface = impl->system.GetBodyInterface();
  // A placement can fail during creation, before its batch is published.
  if(body.bodiesSlot==size_t(-1)) {
    interface.DestroyBody(body.id);
    body.id=JPH::BodyID();
    return;
    }
  if(body.categoryId==DynamicWorld::C_Landscape) {
    impl->bumpCharacterStaticEpoch();
    } else if(Impl::isCharacterCategory(body.categoryId)) {
    if(const auto* native = impl->system.GetBodyLockInterfaceNoLock().TryGetBody(body.id))
      impl->recordMovedCharacterBox(native->GetWorldSpaceBounds());
    else
      impl->bumpCharacterStaticEpoch();
    impl->activeCharacterGridDirty.store(true, std::memory_order_release);
    }
  interface.RemoveBody(body.id);
  interface.DestroyBody(body.id);
  unregisterBody(body);
  }

void CollisionWorld::removePlacements(const std::vector<CollisionBody*>& leaving, std::vector<JPH::BodyID>& scratch) {
  if(leaving.empty())
    return;
  scratch.clear();
  const auto& bodiesNoLock = impl->system.GetBodyLockInterfaceNoLock();
  for(auto* body:leaving) {
    scratch.push_back(body->id);
    if(body->categoryId==DynamicWorld::C_Landscape) {
      impl->bumpCharacterStaticEpoch();
      } else if(Impl::isCharacterCategory(body->categoryId)) {
      if(const auto* native = bodiesNoLock.TryGetBody(body->id))
        impl->recordMovedCharacterBox(native->GetWorldSpaceBounds());
      else
        impl->bumpCharacterStaticEpoch();
      impl->activeCharacterGridDirty.store(true, std::memory_order_release);
      }
    }
  auto& interface=impl->system.GetBodyInterface();
  const auto count=int(leaving.size());
  interface.RemoveBodies(scratch.data(),count);
  // RemoveBodies sorts by broadphase layer. Destroy in the original order
  // so Jolt's free list and the IDs assigned on the next visit stay stable.
  for(size_t i=0;i<leaving.size();++i)
    scratch[i]=leaving[i]->id;
  interface.DestroyBodies(scratch.data(),count);
  for(auto* body:leaving)
    unregisterBody(*body);
  }

void CollisionWorld::unregisterBody(CollisionBody& body) {
  impl->broadphaseNeedsMaintenance = true;
  body.id = JPH::BodyID();
  auto swapPop = [](auto& vec, auto getSlot, CollisionBody& target) {
    size_t& slot = getSlot(target);
    if(slot>=vec.size() || vec[slot]!=&target)
      return;
    const size_t last = vec.size()-1;
    if(slot!=last) {
      vec[slot] = vec[last];
      getSlot(*vec[slot]) = slot;
      }
    vec.pop_back();
    slot = size_t(-1);
    };
  swapPop(bodies,[](CollisionBody& b) -> size_t& { return b.bodiesSlot; },body);
  if(body.dynamicBody) {
    auto& dyn = static_cast<DynamicBody&>(body);
    swapPop(rigid,[](CollisionBody& b) -> size_t& { return static_cast<DynamicBody&>(b).rigidSlot; },dyn);
    if(dyn.categoryId==DynamicWorld::C_Item)
      swapPop(rigidItems,[](CollisionBody& b) -> size_t& { return static_cast<DynamicBody&>(b).subRigidSlot; },dyn);
    else if(DynamicWorld::isFragment(dyn.categoryId))
      swapPop(rigidFragments,[](CollisionBody& b) -> size_t& { return static_cast<DynamicBody&>(b).subRigidSlot; },dyn);
    unmarkItemRecoveryDirty(dyn);
    unmarkItemSyncDirty(dyn);
    unmarkBuoyancyPending(dyn);
    unmarkBuoyancyWet(dyn);
    }
  if(Impl::isOccluderOnly(body.categoryId))
    ++impl->occluderEpoch;
  if(Impl::isLandscapeCategory(body.categoryId))
    impl->bumpLandscapeStaticEpoch();
  bumpGeometryEpoch();
  }

std::array<size_t,4> CollisionWorld::staticTriangles(const std::function<void(const StaticTriangle&)>& output,
                                                    bool includeKinematic) const {
  PhysicsDemand::Query query(demand,"export",{},{});
  struct TriangleCollector final : JPH::TransformedShapeCollector {
    TriangleCollector(const std::function<void(const StaticTriangle&)>& output, uint8_t category)
      :output(output),category(category) {
      }

    void AddHit(const JPH::TransformedShape& leaf) override {
      // CollectTransformedShapes resolves compounds and every scale/transform
      // wrapper before GetTrianglesStart, which only accepts leaf shapes.
      JPH::Shape::GetTrianglesContext context;
      const auto bounds = leaf.GetWorldSpaceBounds();
      leaf.GetTrianglesStart(context,bounds,JPH::RVec3::sZero());
      constexpr int batchSize = 128;
      JPH::Float3 vertices[batchSize*3];
      for(;;) {
        const int count = leaf.GetTrianglesNext(context,batchSize,vertices);
        if(count==0)
          break;
        for(int triangle=0;triangle<count;++triangle) {
          StaticTriangle result;
          result.water = category==3;
          result.category = category;
          for(int i=0;i<3;++i) {
            const auto& v = vertices[triangle*3+i];
            result.vertices[i] = Tempest::Vec3(v.x,v.y,v.z);
            }
          output(result);
          }
        }
      }

    const std::function<void(const StaticTriangle&)>& output;
    uint8_t category;
    };

  std::array<size_t,4> bodyCounts = {};
  const auto emit=[&](const JPH::TransformedShape& shape,uint8_t category) {
    ++bodyCounts[category-1];
    TriangleCollector collector(output,category);
    shape.CollectTransformedShapes(shape.GetWorldSpaceBounds(),collector);
    };
  std::set<const CollisionBody*> exported;
  if(terrain) {
    terrain->exportShapes(emit);
    if(terrain->objects())
      exported=terrain->objects()->exportShapes(emit,includeKinematic);
    }
  for(const auto* object:bodies) {
    if(terrain && (terrain->local(object) || exported.count(object)))
      continue;
    if(object->categoryId!=DynamicWorld::C_Landscape &&
       object->categoryId!=DynamicWorld::C_Object &&
       object->categoryId!=DynamicWorld::C_Water)
      continue;
    JPH::TransformedShape shape;
    uint8_t category = object->categoryId==DynamicWorld::C_Landscape ? 1 :
                       object->categoryId==DynamicWorld::C_Water ? 3 : 2;
    {
      JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(),object->id);
      if(!lock.Succeeded())
        continue;
      if(!lock.GetBody().IsStatic()) {
        if(!includeKinematic || object->categoryId!=DynamicWorld::C_Object || !lock.GetBody().IsKinematic())
          continue; // no living bodies or dynamic props; kinematic objects only on request
        category = 4;
        }
      shape = lock.GetBody().GetTransformedShape();
    }
    emit(shape,category);
    }
  return bodyCounts;
  }

void CollisionWorld::fillMaterial(QueryResult& result, const JPH::Shape& shape, JPH::SubShapeID subShape) const {
  if(result.body==nullptr || result.body->mesh==nullptr)
    return;
  const auto segment = Physics::triangleData(shape,subShape);
  result.material = result.body->mesh->materialId(segment);
  result.sector = result.body->mesh->sectorName(segment);
  if(terrain && terrain->window())
    result.sourceTriangle=terrain->sourceTriangle(result.body,segment);
  }

void CollisionWorld::fillRagdoll(QueryResult& result, JPH::BodyID native) const {
  // O(1) lookup by BodyID index validated with Jolt's 8-bit sequence number.
  // Maintained across creation, ensureMotors replacement, restore, and detach.
  const auto slot = findRagdollBody(native);
  if(slot.rig!=nullptr) {
    result.ragdoll = slot.rig;
    result.bone    = slot.bone;
    }
  }

int CollisionWorld::navigationBodyCategory(JPH::BodyID native) const {
  if(native.IsInvalid())
    return 0;
  JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(),native);
  return lock.Succeeded() ? logicalCategory(lock.GetBody().GetObjectLayer()) : 0;
  }

CollisionWorld::QueryResult CollisionWorld::rayCast(const Tempest::Vec3& from, const Tempest::Vec3& to, uint32_t mask,
                                                    bool backfaces, std::vector<QueryResult>* all,
                                                    const std::vector<const CollisionBody*>* excluded,
                                                    const Ragdoll* excludedRig, PhysicsDemand::Site site, bool solid) const {
  PhysicsDemand::Query query(demand,"ray",from,to,0,site);
  const TerrainQueries::Surface* surface=nullptr;
  constexpr uint32_t landMask=1u<<DynamicWorld::C_Landscape,waterMask=1u<<DynamicWorld::C_Water;
  if(terrain && terrain->window()) {
    if(mask&(landMask|waterMask|(1u<<DynamicWorld::C_Object)))
      terrain->requireReady(from,to,0,site);
    }
  else if(terrain && (mask&(landMask|waterMask))) {
    if((mask&landMask) && (mask&waterMask)) {
      // Detached land and water have no native IDs. Keep their hits in
      // separate collectors until the material and category are resolved.
      auto land=rayCast(from,to,mask&~waterMask,backfaces,all,excluded,excludedRig,site,solid);
      std::vector<QueryResult> water;
      auto wet=rayCast(from,to,waterMask,backfaces,all ? &water : nullptr,excluded,excludedRig,site,solid);
      if(all && !water.empty()) {
        const auto count=all->size();
        all->insert(all->end(),water.begin(),water.end());
        std::inplace_merge(all->begin(),all->begin()+std::ptrdiff_t(count),all->end(),
                           [](const auto& a,const auto& b) { return a.fraction<b.fraction; });
        return all->front();
        }
      return wet.hasHit && (!land.hasHit || wet.fraction<land.fraction) ? wet : land;
      }
    terrain->requireReady(from,to,0,site);
    surface=mask&landMask ? &terrain->land() : &terrain->water();
    if(!surface->body || (excluded && std::find(excluded->begin(),excluded->end(),surface->body.get())!=excluded->end()))
      surface=nullptr;
    }
  const bool noLock = impl->readOnlyQueries;
  if(!impl->parallelReadOnlyQueries)
    impl->rayCount.fetch_add(1,std::memory_order_relaxed);
  const auto& narrow = noLock ? impl->system.GetNarrowPhaseQueryNoLock() : impl->system.GetNarrowPhaseQuery();
  const JPH::BodyLockInterface& lockIface = noLock
      ? static_cast<const JPH::BodyLockInterface&>(impl->system.GetBodyLockInterfaceNoLock())
      : static_cast<const JPH::BodyLockInterface&>(impl->system.GetBodyLockInterface());
  QueryResult result;
  if(all!=nullptr)
    all->clear();
  auto origin = toMeters(from);
  const auto end = toMeters(to);
  auto direction = end-origin;
  if(direction.IsNearZero())
    return result;
  JPH::RRayCast ray(origin,direction);
  JPH::RayCastSettings settings;
  settings.mTriangleEdgeTolerance = PhysicVbo::rayEdgeTolerance;
  settings.SetBackFaceMode(backfaces ? JPH::EBackFaceMode::CollideWithBackFaces : JPH::EBackFaceMode::IgnoreBackFaces);
  settings.mTreatConvexAsSolid = solid;
  QueryLayerFilter filter(mask);
  QueryBroadPhaseFilter broadFilter(mask);
  struct RayBodyFilter final : JPH::IgnoreMultipleBodiesFilter {
    const Ragdoll* rig = nullptr;
    const std::vector<RagdollBodySlot>* lookup = nullptr;
    bool ShouldCollide(const JPH::BodyID& id) const override {
      if(!JPH::IgnoreMultipleBodiesFilter::ShouldCollide(id))
        return false;
      if(rig==nullptr)
        return true;
      const uint32_t idx = id.GetIndex();
      if(idx<lookup->size()) {
        const auto& slot = (*lookup)[idx];
        if(slot.rig==rig && slot.sequence==id.GetSequenceNumber())
          return false;
        }
      return true;
      }
    } bodyFilter;
  bodyFilter.rig = excludedRig;
  bodyFilter.lookup = &ragdollBodyLookup;
  if(terrain)
    terrain->exclude(bodyFilter);
  if(excluded!=nullptr)
    for(auto* body:*excluded)
      if(body!=nullptr && !body->id.IsInvalid())
        bodyFilter.IgnoreBody(body->id);
  struct RayEdge {
    const PhysicVbo* mesh = nullptr;
    JPH::TransformedShape shape;
    JPH::Vec3 vertices[3];
    JPH::Vec3 from, to;
    uint32_t triangle = 0;
    bool chunked = false;
    } edge;
  auto convert = [&](const JPH::RayCastResult& hit, bool inspectEdge=false) {
    QueryResult value;
    QueryTarget body(lockIface,hit.mBodyID,surface);
    if(!body.valid())
      return value;
    value.hasHit = true;
    value.fraction = hit.mFraction;
    value.nativeBodyId = hit.mBodyID;
    value.body = body.object();
    value.point = toCentimeters(origin*(1.f-hit.mFraction)+end*hit.mFraction);
    const auto normal = body.normal(hit.mSubShapeID2,ray.GetPointOnRay(hit.mFraction));
    value.normal = Tempest::Vec3(normal.GetX(),normal.GetY(),normal.GetZ());
    if(value.body!=nullptr && value.body->mesh!=nullptr) {
      const auto* mesh = value.body->mesh;
      const auto triangle = mesh->resolveRayTriangle(Physics::triangleData(*body.shape(),hit.mSubShapeID2));
      if(inspectEdge || all==nullptr) {
        const auto inverse = body.transform().InversedRotationTranslation();
        const auto localFrom = JPH::Vec3(inverse*origin)/value.body->scale;
        const auto localTo = JPH::Vec3(inverse*end)/value.body->scale;
        const auto localPoint = localFrom*(1.f-hit.mFraction)+localTo*hit.mFraction;
        if(inspectEdge && mesh->isRayEdge(triangle,localPoint,settings.mTriangleEdgeTolerance) &&
           mesh->triangleVertices(triangle,edge.vertices)) {
          edge.mesh = mesh;
          edge.shape = body.transformed();
          edge.from = localFrom;
          edge.to = localTo;
          edge.triangle = triangle;
          edge.chunked = !body.surface && body.lock.GetBody().GetEnhancedInternalEdgeRemoval();
          }
        if(all==nullptr) {
          // Quantized floor heights change the game's slope and movement inputs.
          // Refine the selected native face from its original source plane.
          // Identity terrain also exports that plane's source normal;
          // all-hit queries retain their native normals and fraction ordering.
          const float fraction = mesh->rayTriangleFraction(triangle,localFrom,localTo,backfaces);
          if(fraction<1.f) {
            value.fraction = fraction;
            value.point = toCentimeters(origin*(1.f-fraction)+end*fraction);
            if(fraction>0.f && value.body->category()==DynamicWorld::C_Landscape &&
               value.body->scale==JPH::Vec3::sOne() && (body.surface || body.lock.GetBody().GetRotation()==JPH::Quat::sIdentity())) {
              JPH::Vec3 sourceNormal;
              if(mesh->rayTriangleNormal(triangle,sourceNormal))
                value.normal = Tempest::Vec3(sourceNormal.GetX(),sourceNormal.GetY(),sourceNormal.GetZ());
              }
            }
          }
        }
      value.material = mesh->materialId(triangle);
      value.sector = mesh->sectorName(triangle);
      if(terrain && terrain->window())
        value.sourceTriangle=terrain->sourceTriangle(value.body,triangle);
      }
    else if(value.body!=nullptr && (value.body->category()==DynamicWorld::C_Item || DynamicWorld::isFragment(value.body->category()))) {
      value.material=value.body->noiseSurface;
      }
    if(body.category()==DynamicWorld::C_Ragdoll)
      fillRagdoll(value,hit.mBodyID);
    return value;
    };
  const bool startup=terrain && terrain->starting() && (mask&(1u<<DynamicWorld::C_Object));
  auto visitObjects=[&](auto cast) {
    terrain->objects()->visitStartup(segmentBounds(origin,end),[&](const Surface& object) {
      if(!excluded || std::find(excluded->begin(),excluded->end(),object.body.get())==excluded->end())
        cast(object);
      });
    };
  if(all!=nullptr) {
    JPH::AllHitCollisionCollector<JPH::CastRayCollector> collector;
    if(surface)
      surface->shape.CastRay(ray,settings,collector);
    narrow.CastRay(ray,settings,collector,broadFilter,filter,bodyFilter);
    collector.Sort();
    for(const auto& hit:collector.mHits) {
      auto value = convert(hit);
      if(value.hasHit)
        all->push_back(value);
      }
    if(startup) {
      visitObjects([&](const Surface& object) {
        surface=&object;
        JPH::AllHitCollisionCollector<JPH::CastRayCollector> hits;
        object.shape.CastRay(ray,settings,hits);
        for(const auto& hit:hits.mHits)
          all->push_back(convert(hit));
        });
      std::stable_sort(all->begin(),all->end(),[](const auto& a,const auto& b){return a.fraction<b.fraction;});
      }
    if(!all->empty())
      result = all->front();
    }
  else {
    JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> collector;
    if(surface)
      surface->shape.CastRay(ray,settings,collector);
    narrow.CastRay(ray,settings,collector,broadFilter,filter,bodyFilter);
    if(startup)
      visitObjects([&](const Surface& object) {
        const auto before=collector.GetEarlyOutFraction();
        object.shape.CastRay(ray,settings,collector);
        if(collector.GetEarlyOutFraction()<before)
          surface=&object;
        });
    if(collector.HadHit()) {
      result = convert(collector.mHit,true);
      if(edge.mesh!=nullptr) {
        // Compressed mesh vertices can reverse the closest face at a shared edge.
        // Requery this shape after releasing its body lock, and compare only
        // adjacent native hits against the original mesh planes. All-hit queries
        // retain their native fraction ordering.
        JPH::AllHitCollisionCollector<JPH::CastRayCollector> candidates;
        edge.shape.CastRay(ray,settings,candidates);
        auto closest = collector.mHit;
        auto triangle = edge.triangle;
        float fraction = edge.mesh->rayTriangleFraction(triangle,edge.from,edge.to,backfaces);
        const auto point = edge.from*(1.f-fraction)+edge.to*fraction;
        for(const auto& hit:candidates.mHits) {
          if(hit.mBodyID!=closest.mBodyID)
            continue;
          const auto candidate = edge.mesh->resolveRayTriangle(Physics::triangleData(*edge.shape.mShape,hit.mSubShapeID2));
          JPH::Vec3 vertices[3];
          if(!edge.mesh->triangleVertices(candidate,vertices))
            continue;
          unsigned shared = 0;
          bool atVertex = false;
          for(const auto& vertex:edge.vertices)
            if(vertex==vertices[0] || vertex==vertices[1] || vertex==vertices[2]) {
              ++shared;
              // Opposite chunks at a four-way junction share just the hit vertex.
              if(edge.chunked && vertex.IsClose(point,1.e-10f))
                atVertex = true;
              }
          if(shared<2 && !atVertex)
            continue;
          const float candidateFraction = edge.mesh->rayTriangleFraction(candidate,edge.from,edge.to,backfaces);
          if(candidateFraction>=1.f || candidateFraction>fraction ||
             (candidateFraction==fraction && candidate>=triangle))
            continue;
          closest = hit;
          triangle = candidate;
          fraction = candidateFraction;
          }
        if(closest.mSubShapeID2!=collector.mHit.mSubShapeID2)
          result = convert(closest);
        }
      }
    }
  return result;
  }

size_t CollisionWorld::rayCastFractions(const Tempest::Vec3& from, const Tempest::Vec3& to, uint32_t mask, bool backfaces,
                                        std::span<float> out, PhysicsDemand::Site site) const {
  if(out.empty())
    return 0;
  if(terrain && (!terrain->window() || terrain->starting())) {
    // Detached land and water are separate queries.
    std::vector<QueryResult> hits;
    rayCast(from,to,mask,backfaces,&hits,nullptr,nullptr,site);
    const size_t count = std::min(hits.size(),out.size());
    for(size_t i=0; i<count; ++i)
      out[i] = hits[i].fraction;
    return count;
    }
  PhysicsDemand::Query query(demand,"ray",from,to,0,site);
  if(terrain)
    terrain->requireReady(from,to,0,site);
  if(!impl->parallelReadOnlyQueries)
    impl->rayCount.fetch_add(1,std::memory_order_relaxed);
  const auto origin = toMeters(from);
  const auto direction = toMeters(to)-origin;
  if(direction.IsNearZero())
    return 0;
  struct Collector final : JPH::CastRayCollector {
    explicit Collector(std::span<float> out):out(out) {}
    std::span<float> out;
    size_t           count = 0;
    void AddHit(const JPH::RayCastResult& hit) override {
      if(count<out.size())
        out[count++] = hit.mFraction;
      if(count==out.size())
        ForceEarlyOut();
      }
    } collector(out);
  JPH::RayCastSettings settings;
  settings.mTriangleEdgeTolerance = PhysicVbo::rayEdgeTolerance;
  settings.SetBackFaceMode(backfaces ? JPH::EBackFaceMode::CollideWithBackFaces : JPH::EBackFaceMode::IgnoreBackFaces);
  const auto& narrow = impl->readOnlyQueries ? impl->system.GetNarrowPhaseQueryNoLock() : impl->system.GetNarrowPhaseQuery();
  narrow.CastRay(JPH::RRayCast(origin,direction),settings,collector,QueryBroadPhaseFilter(mask),QueryLayerFilter(mask));
  std::sort(out.begin(),out.begin()+std::ptrdiff_t(collector.count));
  return collector.count;
  }

bool CollisionWorld::hasFloorBelowCached(const Tempest::Vec3& from, float maxDy, uint32_t mask, FloorHitCache& cache) const {
  return hasFloorBelowCachedWithSupport(from,maxDy,mask,cache,nullptr);
  }

bool CollisionWorld::hasFloorBelowCachedWithSupport(const Tempest::Vec3& from, float maxDy, uint32_t mask,
                                                      FloorHitCache& cache, const VirtualCharacter* support) const {
  PhysicsDemand::Query query(demand,"floor",from,from);
  if(terrain) {
    const auto to = from-Tempest::Vec3(0,maxDy,0);
    if(!terrain->window() || terrain->starting()) {
      cache.valid=false; // detached hits have no persistent BodyID
      return rayCast(from,to,mask).hasHit;
      }
    // A cached answer must not outlive the coverage it was asked under.
    terrain->requireReady(from,to);
    }
  const auto origin = toMeters(from);
  const float maxDyM = toMeters(maxDy);
  if(!std::isfinite(origin.GetX()) || !std::isfinite(origin.GetY()) || !std::isfinite(origin.GetZ()) ||
     !std::isfinite(maxDyM) || maxDyM<=0.f) {
    cache.valid = false;
    return false;
    }
  const bool noLock = impl->readOnlyQueries;
  const JPH::BodyLockInterface& lockIface = noLock
      ? static_cast<const JPH::BodyLockInterface&>(impl->system.GetBodyLockInterfaceNoLock())
      : static_cast<const JPH::BodyLockInterface&>(impl->system.GetBodyLockInterface());
  // The streamed landscape keeps its body and swaps the shape. A freed shape's
  // address may be reused, so the pointer alone cannot prove the old hit.
  if(cache.valid && cache.epoch==impl->landscapeStaticEpoch && !cache.bodyId.IsInvalid()) {
    JPH::BodyLockRead lock(lockIface,cache.bodyId);
    if(lock.SucceededAndIsInBroadPhase()) {
      const auto& body = lock.GetBody();
      const int cat = logicalCategory(body.GetObjectLayer());
      if(cat!=DynamicWorld::C_Cloth && cat>=0 && cat<32 && ((1u<<static_cast<uint32_t>(cat)) & mask)!=0 && body.GetShape()==cache.shape) {
        const auto pos = body.GetPosition();
        const auto rot = body.GetRotation();
        if(double(pos.GetX())==cache.bodyPos[0] && double(pos.GetY())==cache.bodyPos[1] && double(pos.GetZ())==cache.bodyPos[2] &&
           rot.GetX()==cache.bodyRot[0] && rot.GetY()==cache.bodyRot[1] && rot.GetZ()==cache.bodyRot[2] && rot.GetW()==cache.bodyRot[3]) {
          if((cache.from==from && cache.maxDy==maxDy) || matchesFloorFaceCache(cache,origin,maxDyM)) {
            if(!impl->parallelReadOnlyQueries)
              impl->floorBelowCacheHits.fetch_add(1,std::memory_order_relaxed);
            return true;
            }
          }
        }
      }
    }
  if(support!=nullptr) {
    JPH::BodyID groundBodyID;
    JPH::SubShapeID groundSubShapeID;
    JPH::RVec3 groundPosition;
    if(support->staticSupportContact(groundBodyID,groundSubShapeID,groundPosition)) {
      JPH::BodyLockRead lock(lockIface,groundBodyID);
      if(lock.SucceededAndIsInBroadPhase()) {
        const auto& body = lock.GetBody();
        const int cat = logicalCategory(body.GetObjectLayer());
        if(cat!=DynamicWorld::C_Cloth && cat>=0 && cat<32 && ((1u<<static_cast<uint32_t>(cat)) & mask)!=0) {
          const JPH::Vec3 surfaceNormal = body.GetWorldSpaceSurfaceNormal(groundSubShapeID,groundPosition);
          if(surfaceNormal.GetY()>0.05f) {
            FloorHitCache seeded;
            populateFloorFaceCache(body,groundSubShapeID,surfaceNormal,origin,seeded);
            if(matchesFloorFaceCache(seeded,origin,maxDyM)) {
              const auto pos = body.GetPosition();
              const auto rot = body.GetRotation();
              seeded.from = from;
              seeded.maxDy = maxDy;
              seeded.bodyId = groundBodyID;
              seeded.shape = body.GetShape();
              seeded.epoch = impl->landscapeStaticEpoch;
              seeded.bodyPos[0] = double(pos.GetX());
              seeded.bodyPos[1] = double(pos.GetY());
              seeded.bodyPos[2] = double(pos.GetZ());
              seeded.bodyRot[0] = rot.GetX();
              seeded.bodyRot[1] = rot.GetY();
              seeded.bodyRot[2] = rot.GetZ();
              seeded.bodyRot[3] = rot.GetW();
              seeded.valid = true;
              cache = seeded;
              if(!impl->parallelReadOnlyQueries)
                impl->floorBelowCacheHits.fetch_add(1,std::memory_order_relaxed);
              return true;
              }
            }
          }
        }
      }
    }
  if(!impl->parallelReadOnlyQueries) {
    impl->rayCount.fetch_add(1,std::memory_order_relaxed);
    impl->floorBelowRayCasts.fetch_add(1,std::memory_order_relaxed);
    }
  const auto end = toMeters(Tempest::Vec3(from.x,from.y-maxDy,from.z));
  const auto direction = end-origin;
  if(direction.IsNearZero()) {
    cache.valid = false;
    return false;
    }
  JPH::RRayCast ray(origin,direction);
  JPH::RayCastSettings settings;
  settings.mTriangleEdgeTolerance = PhysicVbo::rayEdgeTolerance;
  settings.SetBackFaceMode(JPH::EBackFaceMode::IgnoreBackFaces);
  QueryLayerFilter filter(mask);
  QueryBroadPhaseFilter broadFilter(mask);
  const auto& narrow = noLock ? impl->system.GetNarrowPhaseQueryNoLock() : impl->system.GetNarrowPhaseQuery();
  JPH::AnyHitCollisionCollector<JPH::CastRayCollector> collector;
  narrow.CastRay(ray,settings,collector,broadFilter,filter);
  if(!collector.HadHit()) {
    cache.valid = false;
    return false;
    }
  const auto hitId = collector.mHit.mBodyID;
  cache.from = from;
  cache.maxDy = maxDy;
  cache.bodyId = hitId;
  cache.epoch = impl->landscapeStaticEpoch;
  cache.faceEdgeCount = 0;
  cache.valid = false;
  JPH::BodyLockRead lock(lockIface,hitId);
  if(lock.SucceededAndIsInBroadPhase()) {
    const auto& body = lock.GetBody();
    const auto pos = body.GetPosition();
    const auto rot = body.GetRotation();
    cache.shape = body.GetShape();
    cache.bodyPos[0] = double(pos.GetX());
    cache.bodyPos[1] = double(pos.GetY());
    cache.bodyPos[2] = double(pos.GetZ());
    cache.bodyRot[0] = rot.GetX();
    cache.bodyRot[1] = rot.GetY();
    cache.bodyRot[2] = rot.GetZ();
    cache.bodyRot[3] = rot.GetW();
    const JPH::Vec3 surfaceNormal = body.GetWorldSpaceSurfaceNormal(collector.mHit.mSubShapeID2,ray.GetPointOnRay(collector.mHit.mFraction));
    populateFloorFaceCache(body,collector.mHit.mSubShapeID2,surfaceNormal,origin,cache);
    cache.valid = true;
    }
  return true;
  }

CollisionWorld::QueryResult CollisionWorld::raySweep(const Tempest::Vec3& from, const Tempest::Vec3& to, float radius,
                                                     uint32_t mask, bool backfaces, PhysicsDemand::Site site) const {
  if(radius<=0.f)
    return rayCast(from,to,mask,backfaces,nullptr,nullptr,nullptr,site);
  PhysicsDemand::Query query(demand,"sweep",from,to,radius,site);
  QueryResult result;
  const auto origin = toMeters(from);
  const auto end = toMeters(to);
  const auto direction = end-origin;
  if(direction.IsNearZero())
    return result;
  const auto r = toMeters(radius);
  JPH::SphereShape probe(r);
  JPH::RShapeCast cast(&probe,JPH::Vec3::sOne(),JPH::RMat44::sTranslation(origin),direction);
  JPH::ShapeCastSettings settings;
  // The previous sphere sweep was two-sided; only the ray fallback rejects backfaces.
  settings.SetBackFaceMode(JPH::EBackFaceMode::CollideWithBackFaces);
  settings.mReturnDeepestPoint = true;
  settings.mActiveEdgeMode = JPH::EActiveEdgeMode::CollideWithAll;
  settings.mUsePreciseSphereTriangleCast = true;
  SweepCollector collector(direction);
  QueryLayerFilter filter(mask);
  QueryBroadPhaseFilter broadFilter(mask);
  const bool noLock = impl->readOnlyQueries;
  const auto& narrow = noLock ? impl->system.GetNarrowPhaseQueryNoLock() : impl->system.GetNarrowPhaseQuery();
  const JPH::BodyLockInterface& lockIface = noLock
      ? static_cast<const JPH::BodyLockInterface&>(impl->system.GetBodyLockInterfaceNoLock())
      : static_cast<const JPH::BodyLockInterface&>(impl->system.GetBodyLockInterface());
  if(terrain) {
    if(!terrain->window() && (mask&(1u<<DynamicWorld::C_Water)))
      throw std::logic_error("water sweeps require resident physics");
    if(terrain->window() && (mask&((1u<<DynamicWorld::C_Water)|(1u<<DynamicWorld::C_Object))))
      terrain->requireReady(from,to,radius,site);
    JPH::IgnoreMultipleBodiesFilter omit;
    terrain->exclude(omit);
    if(mask&(1u<<DynamicWorld::C_Landscape)) {
      terrain->requireReady(from,to,radius,site);
      if(terrain->land().body)
        terrain->land().shape.CastShape(cast,settings,JPH::RVec3::sZero(),collector);
      }
    narrow.CastShape(cast,settings,JPH::RVec3::sZero(),collector,broadFilter,filter,omit);
    if(terrain->starting() && (mask&(1u<<DynamicWorld::C_Object)))
      terrain->objects()->visitStartup(segmentBounds(origin,end,r),[&](const Surface& object) {
        collector.current=&object;
        object.shape.CastShape(cast,settings,JPH::RVec3::sZero(),collector);
        });
    } else {
    narrow.CastShape(cast,settings,JPH::RVec3::sZero(),collector,broadFilter,filter);
    }
  if(!collector.HadHit())
    return result;
  const auto& hit = collector.hit;
  auto delta = end-hit.mContactPointOn2;
  delta.SetY(0.f);
  const bool fallback = delta.LengthSq()>=0.00001f;
  QueryTarget body(lockIface,hit.mBodyID2,collector.selected ? collector.selected : terrain ? &terrain->land() : nullptr);
  if(!body.valid())
    return result;
  result.hasHit = true;
  // Walking expects the bottom of the probe projected onto the original vertical ray.
  // Preserve the operation order: shallow rays can extrapolate this fraction far
  // beyond the segment, where algebraically equivalent expressions round differently.
  const float ySphere = (1.f-hit.mFraction)*origin.GetY()+hit.mFraction*end.GetY();
  const float yHit = ySphere-r;
  result.fraction = direction.GetY()!=0.f ? (yHit-origin.GetY())/direction.GetY() : hit.mFraction;
  result.point = toCentimeters(origin*(1.f-result.fraction)+end*result.fraction);
  auto normal = -hit.mPenetrationAxis.NormalizedOr(JPH::Vec3::sAxisY());
  result.normal = Tempest::Vec3(normal.GetX(),normal.GetY(),normal.GetZ());
  result.body = body.object();
  fillMaterial(result,*body.shape(),hit.mSubShapeID2);
  if(body.category()==DynamicWorld::C_Ragdoll)
    fillRagdoll(result,hit.mBodyID2);
  // A failed center ray kept the old sphere hit, while resetting only its fraction.
  if(fallback) {
    body.lock.ReleaseLock();
    auto ray = rayCast(from,to,mask,backfaces);
    if(ray.hasHit)
      return ray;
    result.fraction = 1.f;
    }
  return result;
  }

std::vector<CollisionWorld::Overlap> CollisionWorld::overlaps(const CollisionBody& body, float marginCm, uint32_t mask,
                                                            bool triangles, PhysicsDemand::Site site) const {
  std::vector<Overlap> ret;
  JPH::RMat44 com;
  JPH::ShapeRefC shape;
  {
    JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(),body.id);
    if(!lock.Succeeded())
      return ret;
    com   = lock.GetBody().GetCenterOfMassTransform();
    shape = lock.GetBody().GetShape();
  }
  std::optional<PhysicsDemand::Query> query;
  if(demand.enabled()) {
    const auto box=shape->GetWorldSpaceBounds(com,JPH::Vec3::sOne());
    query.emplace(demand,"overlap",toCentimeters(box.mMin),toCentimeters(box.mMax),marginCm,site,true);
    }
  // The simulation's own narrow phase settings: back faces and inactive edges never push.
  JPH::CollideShapeSettings settings;
  settings.mActiveEdgeMode = JPH::EActiveEdgeMode::CollideOnlyWithActive;
  settings.mMaxSeparationDistance = toMeters(marginCm);
  JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
  QueryLayerFilter filter(mask);
  QueryBroadPhaseFilter broadFilter(mask);
  JPH::IgnoreSingleBodyFilter self(body.id);
  const auto base = com.GetTranslation();
  // The item census keeps the first support at equal gap. Check placed
  // structures before the underlying terrain and loose items.
  StartupContacts startup;
  if(terrain && terrain->starting() && (mask&(1u<<DynamicWorld::C_Object)))
    startup.collect(*terrain,shape,com,settings,base,collector);
  const auto& narrow=impl->system.GetNarrowPhaseQuery();
  if(terrain) {
    if(!terrain->window() && (mask&(1u<<DynamicWorld::C_Water)))
      throw std::logic_error("water overlaps require resident physics");
    JPH::IgnoreMultipleBodiesFilter omit;
    omit.IgnoreBody(body.id);
    terrain->exclude(omit);
    if((mask&(1u<<DynamicWorld::C_Landscape)) ||
       (terrain->window() && (mask&((1u<<DynamicWorld::C_Water)|(1u<<DynamicWorld::C_Object))))) {
      const auto box=shape->GetWorldSpaceBounds(com,JPH::Vec3::sOne());
      terrain->requireReady(toCentimeters(box.mMin),toCentimeters(box.mMax),marginCm,site);
      if(terrain->land().body)
        terrain->land().shape.CollideShape(shape,JPH::Vec3::sOne(),com,settings,base,collector);
      }
    narrow.CollideShape(shape,JPH::Vec3::sOne(),com,settings,base,collector,broadFilter,filter,omit);
    } else {
    narrow.CollideShape(shape,JPH::Vec3::sOne(),com,settings,base,collector,broadFilter,filter,self);
    }
  size_t index=0;
  for(const auto& hit:collector.mHits) {
    QueryTarget native(impl->system.GetBodyLockInterface(),hit.mBodyID2,startup.at(index++,terrain.get()));
    if(!native.valid())
      continue;
    Overlap o;
    o.body     = native.object();
    o.category = native.category();
    o.depth    = hit.mPenetrationDepth*100.f;
    o.axis     = toCentimeters(hit.mPenetrationAxis.NormalizedOr(JPH::Vec3::sZero())*0.01f);
    o.point1   = toCentimeters(base+hit.mContactPointOn1);
    o.point2   = toCentimeters(base+hit.mContactPointOn2);
    if(triangles) {
      const auto normal=native.normal(hit.mSubShapeID2,base+hit.mContactPointOn2);
      o.triangle=traceTriangle(native.transformed(),hit.mSubShapeID2,normal);
      if(terrain)
        o.triangle.sourceTriangle=terrain->sourceTriangle(o.body,o.triangle.sourceTriangle);
      }
    if(o.body!=nullptr && o.body->mesh!=nullptr) {
      QueryResult info;
      info.body = o.body;
      fillMaterial(info,*native.shape(),hit.mSubShapeID2);
      o.material = info.material;
      o.sector   = info.sector;
      }
    ret.push_back(o);
    }
  return ret;
  }

std::vector<CollisionWorld::RagdollContact> CollisionWorld::ragdollContacts(const Ragdoll& rig, float marginCm) const {
  std::vector<RagdollContact> result;
  if(!std::isfinite(marginCm) || marginCm<0.f)
    return result;
  const auto partIds=rig.diagnosticBodyIds();
  struct OtherBodyFilter final : JPH::BodyFilter {
    explicit OtherBodyFilter(const std::vector<uint32_t>& ids):ids(ids) {}
    bool ShouldCollide(const JPH::BodyID& id) const override {
      return std::find(ids.begin(),ids.end(),id.GetIndexAndSequenceNumber())==ids.end();
      }
    const std::vector<uint32_t>& ids;
    } bodyFilter(partIds);
  constexpr uint32_t mask=(1u<<DynamicWorld::C_Landscape)|(1u<<DynamicWorld::C_Object)|
                          (1u<<DynamicWorld::C_Item)|(1u<<DynamicWorld::C_Ragdoll)|
                          (1u<<DynamicWorld::C_LivingBody)|(1u<<DynamicWorld::C_ActiveBody)|
                          (1u<<DynamicWorld::C_MovableVob)|DynamicWorld::fragmentMask;
  QueryLayerFilter layerFilter(mask);
  QueryBroadPhaseFilter broadFilter(mask);
  JPH::CollideShapeSettings settings;
  settings.mActiveEdgeMode=JPH::EActiveEdgeMode::CollideOnlyWithActive;
  settings.mMaxSeparationDistance=toMeters(marginCm);
  for(const auto partId:partIds) {
    JPH::RMat44 com;
    JPH::ShapeRefC shape;
    bool sleeping=false;
    {
      JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(),JPH::BodyID(partId));
      if(!lock.Succeeded()) continue;
      com=lock.GetBody().GetCenterOfMassTransform();
      shape=lock.GetBody().GetShape();
      sleeping=!lock.GetBody().IsActive();
      }
    const auto base=com.GetTranslation();
    JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
    impl->system.GetNarrowPhaseQuery().CollideShape(shape,JPH::Vec3::sOne(),com,settings,base,collector,
                                                 broadFilter,layerFilter,bodyFilter);
    for(const auto& hit:collector.mHits) {
      JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(),hit.mBodyID2);
      if(!lock.Succeeded()) continue;
      RagdollContact contact;
      contact.bone=rig.boneForBodyId(partId);
      contact.partBodyId=partId;
      contact.supportBodyId=hit.mBodyID2.GetIndexAndSequenceNumber();
      contact.category=logicalCategory(lock.GetBody().GetObjectLayer());
      contact.sleeping=sleeping;
      contact.depth=hit.mPenetrationDepth*100.f;
      contact.axis=toCentimeters(hit.mPenetrationAxis.NormalizedOr(JPH::Vec3::sZero())*.01f);
      contact.point1=toCentimeters(base+hit.mContactPointOn1);
      contact.point2=toCentimeters(base+hit.mContactPointOn2);
      // Native rigs deliberately have no CollisionBody payload. Resolve only
      // owned wrappers, rather than interpreting arbitrary body user data.
      for(auto* body:bodies)
        if(body->id==hit.mBodyID2) {contact.body=body;break;}
      if(contact.body!=nullptr && contact.body->mesh!=nullptr) {
        const auto triangle=Physics::triangleData(*lock.GetBody().GetShape(),hit.mSubShapeID2);
        JPH::Vec3 vertices[3];
        if(contact.body->mesh->triangleVertices(triangle,vertices)) {
          const auto transform=lock.GetBody().GetWorldTransform();
          const auto point=toMeters(contact.point1);
          for(auto& vertex:vertices)
            vertex=JPH::Vec3(transform*(vertex*contact.body->scale))-point;
          JPH::uint32 feature=0;
          const auto nearest=JPH::ClosestPoint::GetClosestPointOnTriangle(vertices[0],vertices[1],vertices[2],feature);
          contact.sourceDistance=nearest.Length()*100.f;
          contact.sourcePoint=toCentimeters(nearest+point);
          contact.sourceTriangle=terrain ? terrain->sourceTriangle(contact.body,triangle) : triangle;
          }
        }
      result.push_back(contact);
      }
    }
  return result;
  }

bool CollisionWorld::hasCollision(const JPH::Shape* shape, const Tempest::Vec3& center,
                                  Tempest::Vec3& normal, Interactive*& vob, const CapsuleContact& contact) const {
  if(shape==nullptr)
    return false;
  JPH::CollideShapeSettings settings;
  settings.mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces;
  settings.mActiveEdgeMode = JPH::EActiveEdgeMode::CollideWithAll;
  PhysicsDemand::Query query(demand,"capsule",center,center,shape->GetInnerRadius()*100.f);
  JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
  QueryLayerFilter filter(npcContactLayers);
  QueryBroadPhaseFilter broadFilter(npcContactLayers);
  const bool noLock = impl->readOnlyQueries;
  const auto& narrow = noLock ? impl->system.GetNarrowPhaseQueryNoLock() : impl->system.GetNarrowPhaseQuery();
  const JPH::BodyLockInterface& lockIface = noLock
      ? static_cast<const JPH::BodyLockInterface&>(impl->system.GetBodyLockInterfaceNoLock())
      : static_cast<const JPH::BodyLockInterface&>(impl->system.GetBodyLockInterface());
  const auto position = toMeters(center);
  const auto pose=JPH::RMat44::sTranslation(position);
  if(terrain) {
    const auto box=shape->GetWorldSpaceBounds(pose,JPH::Vec3::sOne());
    terrain->requireReady(toCentimeters(box.mMin),toCentimeters(box.mMax));
    JPH::IgnoreMultipleBodiesFilter omit;
    terrain->exclude(omit);
    if(terrain->land().body)
      terrain->land().shape.CollideShape(shape,JPH::Vec3::sOne(),pose,settings,position,collector);
    narrow.CollideShape(shape,JPH::Vec3::sOne(),pose,settings,position,collector,broadFilter,filter,omit);
    } else {
    narrow.CollideShape(shape,JPH::Vec3::sOne(),pose,settings,position,collector,broadFilter,filter);
    }
  auto sum = JPH::Vec3::sZero();
  size_t count = 0;
  Interactive* hitVob = nullptr;
  StartupContacts startup;
  if(terrain && terrain->starting())
    startup.collect(*terrain,shape,pose,settings,position,collector);
  size_t index=0;
  for(const auto& hit:collector.mHits) {
    const auto* surface = startup.at(index++,terrain.get());
    if(hit.mPenetrationDepth<=0.f)
      continue;
    QueryTarget native(lockIface,hit.mBodyID2,surface);
    if(!native.valid())
      continue;
    auto* body = native.object();
    const auto contactNormal = -hit.mPenetrationAxis.NormalizedOr(JPH::Vec3::sAxisY());
    if(contact && native.category()!=DynamicWorld::C_Ragdoll) {
      const auto point=position+hit.mContactPointOn2;
      contact(body,{contactNormal.GetX(),contactNormal.GetY(),contactNormal.GetZ()},toCentimeters(point),
              native.surface ? Tempest::Vec3() : toCentimeters(native.lock.GetBody().GetPointVelocity(point)));
      }
    sum += contactNormal;
    ++count;
    if(body!=nullptr && body->categoryId==DynamicWorld::C_Object)
      hitVob = body->pointerType==DynamicWorld::P_Interactive ? reinterpret_cast<Interactive*>(body->pointer) : nullptr;
    }
  if(count==0)
    return false;
  sum = sum.NormalizedOr(JPH::Vec3::sZero());
  normal = Tempest::Vec3(sum.GetX(),sum.GetY(),sum.GetZ());
  vob = hitVob;
  return true;
  }

void CollisionWorld::wakeItems() {
  if(!itemWake || !itemWakeCallback || impl->system.GetNumActiveBodies(JPH::EBodyType::RigidBody)==0)
    return;
  JPH::BodyIDVector active;
  impl->system.GetActiveBodies(JPH::EBodyType::RigidBody,active);
  if(active.empty())
    return;
  size_t visited=0;
  itemWakeCursor%=active.size();
  while(visited<active.size() && itemWakeQueries<32 && itemWakeCreated<8) {
    const auto id=active[itemWakeCursor];
    itemWakeCursor=(itemWakeCursor+1)%active.size();
    ++visited;
    Tempest::Vec3 min,max;
    {
      JPH::BodyLockRead lock(impl->system.GetBodyLockInterfaceNoLock(),id);
      if(!lock.Succeeded() || !lock.GetBody().IsDynamic())
        continue;
      const auto& native=lock.GetBody();
      const auto bounds=native.GetWorldSpaceBounds();
      min=toCentimeters(bounds.mMin)-Tempest::Vec3(50,50,50);
      max=toCentimeters(bounds.mMax)+Tempest::Vec3(50,50,50);
      }
    wakeItemsInBounds(min,max);
    }
  }

void CollisionWorld::releaseLoad(const Tempest::Vec3& min, const Tempest::Vec3& max) {
  releasedLoads.push_back({min,max});
  }

void CollisionWorld::wakeReleasedLoads() {
  // The budget of a tick, as for the Items on the way of a body: a whole bridge may melt at once.
  constexpr size_t Loads = 32, Bodies = 8;
  constexpr int    Tries = 8;
  auto&  interface = impl->system.GetBodyInterface();
  size_t done=0, created=0;
  for(size_t i=0; i<releasedLoads.size() && i<Loads && created<Bodies; ++i) {
    auto& load = releasedLoads[i];
    if(itemWake && itemWakeCallback)
      created += itemWakeCallback(load.min-Tempest::Vec3(50),load.max+Tempest::Vec3(50),{},Bodies-created);
    interface.ActivateBodiesInAABox(JPH::AABox(toMeters(load.min),toMeters(load.max)),{},{});
    if(created<Bodies || ++load.tries>=Tries)
      ++done; // otherwise more Items may lie there
    }
  releasedLoads.erase(releasedLoads.begin(),releasedLoads.begin()+std::ptrdiff_t(done));
  }

void CollisionWorld::drainItemActivationEvents(bool appendSweeps) {
  std::vector<Impl::ItemActivation> activated;
  std::vector<JPH::BodyID>          deactivated;
  {
    std::lock_guard<std::mutex> guard(impl->activationMutex);
    if(impl->activatedItems.empty() && impl->deactivatedItems.empty())
      return;
    activated.swap(impl->activatedItems);
    deactivated.swap(impl->deactivatedItems);
    }
  std::stable_sort(activated.begin(),activated.end(),[](const auto& a, const auto& b) {
    return a.id.GetIndexAndSequenceNumber()<b.id.GetIndexAndSequenceNumber();
    });
  const auto& locksNoLock = impl->system.GetBodyLockInterfaceNoLock();
  for(const auto& ev : activated) {
    const auto* native = locksNoLock.TryGetBody(ev.id);
    if(native==nullptr || native->GetID()!=ev.id || !native->IsDynamic() ||
       native->GetObjectLayer()!=DynamicWorld::C_Item)
      continue;
    auto* body = reinterpret_cast<DynamicBody*>(native->GetUserData());
    if(body==nullptr || body->id!=ev.id || !body->dynamicBody)
      continue;
    if(body->itemRestValid && !body->aux)
      body->ensureDynamicsAux().itemRestTransform = bodyMatrix(ev.worldTransform,body->scale);
    body->itemRestValid = false;
    body->itemSyncedSleeping = false;
    markItemRecoveryDirty(*body);
    markItemSyncDirty(*body);
    if(appendSweeps && body->itemSweepStep!=impl->simulationStep) {
      const bool traced = itemTraceTarget!=nullptr && body->ptrType()==DynamicWorld::P_Item && body->payload()==itemTraceTarget;
      if(itemWake || traced) {
        const auto from = toCentimeters(ev.comPosition);
        if(itemWake) {
          itemSweeps.emplace_back(body,from);
          body->itemSweepStep = impl->simulationStep;
          }
        if(traced && itemSweepTraceBody==nullptr) {
          itemSweepTraceBody = body;
          itemSweepTraceIndex = itemSweepTrace.size();
          ItemSweepTrace trace;
          trace.nativeStep = impl->simulationStep;
          trace.itemBodyId = body->nativeId();
          trace.from = trace.to = from;
          trace.status = itemWake ? "budget" : "item_wake_off";
          itemSweepTrace.push_back(std::move(trace));
          }
        }
      }
    }
  for(const auto id : deactivated) {
    const auto* native = locksNoLock.TryGetBody(id);
    if(native==nullptr || native->GetID()!=id || !native->IsDynamic() ||
       native->GetObjectLayer()!=DynamicWorld::C_Item)
      continue;
    auto* body = reinterpret_cast<DynamicBody*>(native->GetUserData());
    if(body==nullptr || body->id!=id || !body->dynamicBody)
      continue;
    body->itemSyncedSleeping = false;
    markItemRecoveryDirty(*body);
    markItemSyncDirty(*body);
    }
  }

void CollisionWorld::prepareItemSweeps() {
  drainItemActivationEvents(false);
  itemSweeps.clear();
  itemSweepTraceBody=nullptr;
  itemSweepTraceIndex=size_t(-1);
  if(rigidItems.empty() || (!itemWake && itemTraceTarget==nullptr))
    return;
  const uint32_t activeCount = impl->system.GetNumActiveBodies(JPH::EBodyType::RigidBody);
  const auto& locksNoLock = impl->system.GetBodyLockInterfaceNoLock();
  // Active C_Item bodies are recorded before Update; sleepers woken mid-step by a contact
  // or blade are appended from OnBodyActivated via drainItemActivationEvents(true).
  if(activeCount>0) {
    const JPH::BodyID* ids = impl->system.GetActiveBodiesUnsafe(JPH::EBodyType::RigidBody);
    for(uint32_t k=0; k<activeCount; ++k) {
      const auto* native = locksNoLock.TryGetBody(ids[k]);
      if(native==nullptr || native->GetObjectLayer()!=DynamicWorld::C_Item || !native->IsDynamic())
        continue;
      auto* body = reinterpret_cast<DynamicBody*>(native->GetUserData());
      if(body==nullptr || body->id!=ids[k])
        continue;
      ++impl->itemSweepVisits;
      const bool traced = itemTraceTarget!=nullptr && body->ptrType()==DynamicWorld::P_Item && body->payload()==itemTraceTarget;
      if(!itemWake && !traced)
        continue;
      const auto from = toCentimeters(native->GetCenterOfMassPosition());
      if(itemWake) {
        itemSweeps.emplace_back(body,from);
        body->itemSweepStep = impl->simulationStep;
        }
      if(traced) {
        itemSweepTraceBody = body;
        itemSweepTraceIndex = itemSweepTrace.size();
        ItemSweepTrace trace;
        trace.nativeStep = impl->simulationStep;
        trace.itemBodyId = body->nativeId();
        trace.from = trace.to = from;
        trace.status = itemWake ? "budget" : "item_wake_off";
        itemSweepTrace.push_back(std::move(trace));
        }
      }
    }
  if(itemTraceTarget!=nullptr && itemSweepTraceBody==nullptr) {
    for(auto* body : rigidItems) {
      if(body->ptrType()!=DynamicWorld::P_Item || body->payload()!=itemTraceTarget)
        continue;
      JPH::BodyLockRead lock(locksNoLock,body->id);
      if(lock.Succeeded() && lock.GetBody().IsDynamic()) {
        const auto from = toCentimeters(lock.GetBody().GetCenterOfMassPosition());
        itemSweepTraceBody = body;
        itemSweepTraceIndex = itemSweepTrace.size();
        ItemSweepTrace trace;
        trace.nativeStep = impl->simulationStep;
        trace.itemBodyId = body->nativeId();
        trace.from = trace.to = from;
        trace.status = itemWake ? "budget" : "item_wake_off";
        itemSweepTrace.push_back(std::move(trace));
        }
      break;
      }
    }
  }

void CollisionWorld::recoverTunneledItems() {
  if(itemSweepTraceBody!=nullptr)
    itemSweepTrace[itemSweepTraceIndex].to=itemSweepTraceBody->centerOfMass();
  if(itemSweeps.empty())return;
  std::sort(itemSweeps.begin(),itemSweeps.end(),[](const auto& a, const auto& b) {
    if(a.first->subRigidSlot!=b.first->subRigidSlot)
      return a.first->subRigidSlot<b.first->subRigidSlot;
    return a.first->nativeId()<b.first->nativeId();
    });
  constexpr uint32_t mask=(1u<<DynamicWorld::C_Landscape)|(1u<<DynamicWorld::C_Object);
  struct StaticBodies final : JPH::BodyFilter {
    bool ShouldCollideLocked(const JPH::Body& body) const override { return body.IsStatic(); }
    } staticBodies;
  JPH::RayCastSettings settings;
  settings.mTriangleEdgeTolerance = PhysicVbo::rayEdgeTolerance;
  settings.SetBackFaceMode(JPH::EBackFaceMode::CollideWithBackFaces);
  size_t rays=0;
  auto startIt=std::lower_bound(itemSweeps.begin(),itemSweeps.end(),itemSweepCursor,
                                [](const auto& entry, size_t slot) {
                                  return entry.first->subRigidSlot<slot;
                                  });
  size_t idx=startIt==itemSweeps.end() ? 0u : size_t(startIt-itemSweeps.begin());
  for(size_t visited=0;visited<itemSweeps.size() && rays<32;++visited) {
    const auto [body,from]=itemSweeps[idx];
    idx=(idx+1)%itemSweeps.size();
    itemSweepCursor=body->subRigidSlot+1;
    const auto to=body->centerOfMass();
    auto* trace=itemSweepTraceBody==body ? &itemSweepTrace[itemSweepTraceIndex] : nullptr;
    if(!std::isfinite(to.x) || !std::isfinite(to.y) || !std::isfinite(to.z)) {
      if(trace!=nullptr) {trace->status="nonfinite";trace->triggered=true;}
      Tempest::Log::i("[physics] item recovery trigger: body=",body->nativeId()," path=nonfinite");
      recoverItem(*body,body->position());
      continue;
      }
    const auto origin=toMeters(from),end=toMeters(to);
    if((end-origin).IsNearZero()) {
      if(trace!=nullptr)trace->status="zero_motion";
      continue;
      }
    const JPH::RRayCast ray(origin,end-origin);
    JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> hits;
    ++rays;
    impl->rayCount.fetch_add(1,std::memory_order_relaxed);
    impl->system.GetNarrowPhaseQuery().CastRay(ray,settings,hits,QueryBroadPhaseFilter(mask),QueryLayerFilter(mask),staticBodies);
    if(trace!=nullptr) {trace->tested=true;trace->hit=hits.HadHit();trace->status=trace->hit ? "ray" : "nohit";}
    if(!hits.HadHit())continue;
    JPH::Vec3 point,normal;
    {
      JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(),hits.mHit.mBodyID);
      if(!lock.Succeeded()) {
        if(trace!=nullptr)trace->status="body_removed";
        continue;
        }
      point=ray.GetPointOnRay(hits.mHit.mFraction);
      normal=lock.GetBody().GetWorldSpaceSurfaceNormal(hits.mHit.mSubShapeID2,point);
      if(trace!=nullptr) {
        trace->bodyId=hits.mHit.mBodyID.GetIndexAndSequenceNumber();
        trace->category=logicalCategory(lock.GetBody().GetObjectLayer());
        trace->point=toCentimeters(point);
        trace->normal={normal.GetX(),normal.GetY(),normal.GetZ()};
        trace->fraction=hits.mHit.mFraction;
        trace->triangle=traceTriangle(lock.GetBody(),hits.mHit.mSubShapeID2,normal);
        if(terrain) {
          const auto* body=reinterpret_cast<const CollisionBody*>(lock.GetBody().GetUserData());
          trace->triangle.sourceTriangle=terrain->sourceTriangle(body,trace->triangle.sourceTriangle);
          }
        }
      }
    const float before=(origin-point).Dot(normal),after=(end-point).Dot(normal);
    if(trace!=nullptr) {
      trace->beforeCm=before*100.f;
      trace->afterCm=after*100.f;
      trace->triggered=before>0.f && after<0.f;
      }
    if(before>0.f && after<0.f) {
      const auto face=toCentimeters(point);
      Tempest::Log::i("[physics] item recovery crossing: body=",body->nativeId(),
                     " path=ray from_center_cm=",from.x,",",from.y,",",from.z,
                     " to_center_cm=",to.x,",",to.y,",",to.z);
      Tempest::Log::i("[physics] item recovery face: body=",body->nativeId(),
                     " point_cm=",face.x,",",face.y,",",face.z,
                     " normal=",normal.GetX(),",",normal.GetY(),",",normal.GetZ(),
                     " signed_before_cm=",before*100.f," signed_after_cm=",after*100.f);
      recoverItem(*body,body->position());
      }
    }
  }

void CollisionWorld::setItemTraceTarget(const Item* item) {
  impl->solverTraceTarget.store(item,std::memory_order_relaxed);
  {
    std::lock_guard<std::mutex> guard(impl->impactMutex);
    impl->solverContacts.clear();
  }
  itemTraceTarget=item;
  itemSweepTraceBody=nullptr;
  itemSweepTraceIndex=size_t(-1);
  itemSweepTrace.clear();
  }

std::vector<CollisionWorld::ItemSweepTrace> CollisionWorld::takeItemSweepTrace() {
  std::vector<ItemSweepTrace> result;
  result.swap(itemSweepTrace);
  itemSweepTraceBody=nullptr;
  itemSweepTraceIndex=size_t(-1);
  return result;
  }

std::vector<CollisionWorld::ItemSolverContact> CollisionWorld::takeItemSolverContacts() {
  std::vector<ItemSolverContact> result;
  std::lock_guard<std::mutex> guard(impl->impactMutex);
  result.swap(impl->solverContacts);
  return result;
  }

void CollisionWorld::recoverItems() {
  drainItemActivationEvents(false);
  if(rigidItems.empty())
    return;
  const uint32_t activeCount = impl->system.GetNumActiveBodies(JPH::EBodyType::RigidBody);
  if(dirtyItemRecovery.empty() && activeCount==0)
    return;
  const uint64_t stamp = ++itemRecoveryVisitStamp;
  const auto& locksNoLock = impl->system.GetBodyLockInterfaceNoLock();
  auto checkBody = [&](DynamicBody* body) -> bool {
    if(body==nullptr || body->itemRecoveryVisitedStamp==stamp)
      return false;
    body->itemRecoveryVisitedStamp = stamp;
    ++impl->recoverItemVisits;
    bool recover = false;
    bool sleeping = false;
    Tempest::Vec3 failedPosition;
    {
      JPH::BodyLockRead lock(locksNoLock,body->id);
      if(!lock.Succeeded())
        return true;
      const auto& native = lock.GetBody();
      const auto p = native.GetPosition();
      recover = !std::isfinite(p.GetX()) || !std::isfinite(p.GetY()) || !std::isfinite(p.GetZ()) ||
                p.GetY()<bboxMin.GetY()-100.f;
      sleeping = !native.IsActive();
      failedPosition = toCentimeters(p);
      }
    if(!recover) {
      if(sleeping) {
        if(!body->itemRestValid) {
          if(body->aux)
            body->aux->itemRestTransform = body->matrix();
          body->itemRestValid = true;
          }
        return true;
        }
      body->itemRestValid = false;
      return true;
      }
    body->itemRestValid = false;
    const bool finite = std::isfinite(failedPosition.x) && std::isfinite(failedPosition.y) && std::isfinite(failedPosition.z);
    Tempest::Log::i("[physics] item recovery trigger: body=",body->nativeId(),
                   " path=",finite?"underworld":"nonfinite"," position_cm=",failedPosition.x,",",
                   failedPosition.y,",",failedPosition.z," lower_limit_cm=",(bboxMin.GetY()-100.f)*100.f);
    recoverItem(*body,failedPosition);
    return true;
    };

  if(activeCount>0) {
    const JPH::BodyID* ids = impl->system.GetActiveBodiesUnsafe(JPH::EBodyType::RigidBody);
    impl->activeItemScratch.clear();
    for(uint32_t k=0; k<activeCount; ++k) {
      const auto* native = locksNoLock.TryGetBody(ids[k]);
      if(native==nullptr || native->GetObjectLayer()!=DynamicWorld::C_Item || !native->IsDynamic())
        continue;
      auto* body = reinterpret_cast<DynamicBody*>(native->GetUserData());
      if(body!=nullptr && body->id==ids[k])
        impl->activeItemScratch.push_back(body);
      }
    for(auto* body : impl->activeItemScratch) {
      if(checkBody(body))
        unmarkItemRecoveryDirty(*body);
      }
    }

  for(size_t i=dirtyItemRecovery.size(); i-->0; ) {
    auto* body = dirtyItemRecovery[i];
    if(checkBody(body))
      unmarkItemRecoveryDirty(*body);
    }
  }

void CollisionWorld::recoverItem(CollisionBody& body, const Tempest::Vec3& failedPosition) {
  auto& native=impl->system.GetBodyInterface();
  if(!body.aux) {
    native.SetLinearAndAngularVelocity(body.id,JPH::Vec3::sZero(),JPH::Vec3::sZero());
    native.DeactivateBody(body.id);
    return;
    }
  auto& aux=*body.aux;
  const auto& restMatrix=aux.itemRestTransform;
  if(!std::isfinite(restMatrix.at(3,0)) || !std::isfinite(restMatrix.at(3,1)) || !std::isfinite(restMatrix.at(3,2))) {
    // A body created from a nonfinite pose has no place to return to;
    // setObjMatrix would send it straight back here.
    native.SetLinearAndAngularVelocity(body.id,JPH::Vec3::sZero(),JPH::Vec3::sZero());
    native.DeactivateBody(body.id);
    return;
    }
  const auto rest=toTransform(aux.itemRestTransform);
  body.setObjMatrix(aux.itemRestTransform);
  native.SetPositionAndRotation(body.id,rest.position,rest.rotation,JPH::EActivation::DontActivate);
  native.SetLinearAndAngularVelocity(body.id,JPH::Vec3::sZero(),JPH::Vec3::sZero());
  native.DeactivateBody(body.id);
  aux.waterInitialized=false;
  aux.waterPreserveSleep=true;
  aux.inWater=false;
  aux.waterRestTime=0;
  aux.itemRecovered=true;
  if(body.dynamicBody) {
    auto& dyn = static_cast<DynamicBody&>(body);
    dyn.itemRestValid = true;
    unmarkItemRecoveryDirty(dyn);
    dyn.itemSyncedSleeping = false;
    markItemSyncDirty(dyn);
    if(waterThing(dyn.categoryId)) {
      dyn.buoyancyInitPending = true;
      dyn.buoyancyPreserveSleep = true;
      unmarkBuoyancyWet(dyn);
      markBuoyancyPending(dyn);
      }
    }
  const auto* item=body.ptrType()==DynamicWorld::P_Item ? static_cast<const Item*>(body.payload()) : nullptr;
  const auto identity=item!=nullptr && host->isPlacedItem(*item) ? " zen_id="+std::to_string(host->placedItemZenId(*item)) : std::string();
  Tempest::Log::i("[physics] item recovered: body=",body.nativeId()," from=",failedPosition.x,",",
                 failedPosition.y,",",failedPosition.z," rest=",aux.itemRestTransform.at(3,0),",",
                 aux.itemRestTransform.at(3,1),",",aux.itemRestTransform.at(3,2),identity);
  }

void CollisionWorld::tick(uint64_t dt, bool deferCloth) {
  const auto started=std::chrono::steady_clock::now();
  // The installation frame can be shorter than a fixed step. Measure its
  // maintenance separately from the first update that advances simulation.
  const auto* window=terrain ? terrain->window() : nullptr;
  const auto install=LoadProbe::enabled() && window ? window->installs() : 0;
  const bool first=install!=0 && install!=impl->probedInstall;
  if(first) {
    impl->probedInstall=install;
    impl->probeFixedStep=true;
    }
  const bool probe=first || impl->probeFixedStep;
  double joltMs=0;
  int updates=0;
  uint32_t peakActive=0;
  auto update=[&](float seconds,int steps) {
    const auto begin=probe ? LoadProbe::now() : std::chrono::steady_clock::time_point{};
    if(probe)
      peakActive=std::max(peakActive,activeRigidBodyCount());
    impl->system.Update(seconds,steps,&impl->allocator,&impl->jobs);
    impl->broadphaseNeedsMaintenance=false;
    if(probe) {
      joltMs+=LoadProbe::msSince(begin);
      ++updates;
      }
    };
  // Bad coordinates must never reach Jolt's integration or water queries.
  recoverItems();
  if(impl->meleeSubsteps!=0) { impl->meleeSample={};impl->meleeDiagnosticMs=0; }
  if(cloth!=nullptr) cloth->prepareFrame(dt);
  constexpr float step = 1.f/60.f;
  bool advanced = false;
  std::vector<PhysicsNoise> splashes;
  wakeReleasedLoads();
  wakeShadowItems();
  if(!rigid.empty() || !ragdolls.empty() || impl->meleeSubsteps!=0) {
    accumulatedTime += float(dt)/1000.f;
    int wholeSteps = 0;
    if(accumulatedTime>=step) {
      wholeSteps = int(accumulatedTime/step);
      // Preserve the previous float scheduling and discard steps beyond the
      // frame budget before applying the maximum of two simulated substeps.
      accumulatedTime -= float(wholeSteps)*step;
      }
    const int count = std::min(wholeSteps,2);
    for(int i=0;i<count;++i) {
      ++impl->simulationStep;
      wakeItems();
      prepareItemSweeps();
      if(impl->meleeSubsteps!=0) {
        const float solveBefore=impl->meleeSample.solveMs,castBefore=impl->meleeSample.castMs;
        const float seconds=step/float(impl->meleeSubsteps);
        for(int sub=0;sub<impl->meleeSubsteps;++sub) {
          const auto solveStart=std::chrono::steady_clock::now();
          prepareBuoyancy(splashes);
          for(auto* body:ragdolls) body->prepareKinematicStep(seconds,1.f/float(impl->meleeSubsteps-sub));
          stepMeleeBlades(seconds,1.f/float(impl->meleeSubsteps-sub));
          if(impl->hasShadowBlades.load(std::memory_order_acquire))
            stepShadowBlades(1.f/float((count-i)*impl->meleeSubsteps-sub));
          impl->capturePreActiveCharacters();
          update(seconds,1);
          impl->commitPostActiveCharacters();
          finishBuoyancy(seconds);
          for(auto* body:ragdolls) body->finishKinematicStep();
          impl->finishRagdollBirthStep();
          if(auto* probe=BenchProbe::get(); probe!=nullptr && probe->active())
            for(auto* body:ragdolls) body->sampleBirth(seconds);
          impl->meleeSample.solveMs+=std::chrono::duration<float,std::milli>(std::chrono::steady_clock::now()-solveStart).count();
          ++impl->meleeSample.updates;
          sampleMeleeBench();
          }
        if(!impl->meleeOutput.empty())
          impl->meleeSteps.push_back({impl->simulationStep,impl->meleeSample.solveMs-solveBefore,impl->meleeSample.castMs-castBefore,impl->meleeSubsteps});
        itemWakeQueries=0;itemWakeCreated=0;
        drainItemActivationEvents(true);
        recoverTunneledItems();
        advanced=true;
        continue;
        }
      prepareBuoyancy(splashes);
      for(auto* body:ragdolls) body->prepareKinematicStep(step);
      const bool dynamicRagdolls=std::any_of(ragdolls.begin(),ragdolls.end(),[](const Ragdoll* body) { return !body->isKinematic() && !body->isSleeping(); });
      constexpr int fragmentSteps=4;
      bool activeFragments=false;
      if(!rigidFragments.empty()) {
        auto& nativeBodies=impl->system.GetBodyInterfaceNoLock();
        const float contactDistance=impl->system.GetPhysicsSettings().mSpeculativeContactDistance;
        for(const auto* body:rigidFragments) {
          if(!nativeBodies.IsActive(body->id))
            continue;
          activeFragments=true;
          const auto* shape=body->shape();
          const auto bounds=shape->GetLocalBounds();
          // Local bounds are relative to the native centre of mass. In particular,
          // a cut piece's source-visual origin is not its rotation centre.
          const float radius=JPH::Vec3::sMax(bounds.mMin.Abs(),bounds.mMax.Abs()).Length();
          const float travel=std::min(shape->GetInnerRadius()*.25f,contactDistance*.5f);
          const float maxOmega=std::isfinite(radius) && radius>0.f && std::isfinite(travel) && travel>0.f
                                 ? float(fragmentSteps)*travel/(radius*step) : 0.f;
          nativeBodies.SetMaxAngularVelocity(body->id,std::min(.25f*JPH::JPH_PI*60.f,maxOmega));
          // Limit inherited motion before the contact solve as well as impulses
          // generated during it. Jolt clamps again before integrating rotation.
          nativeBodies.SetAngularVelocity(body->id,nativeBodies.GetAngularVelocity(body->id));
          }
        }
      // A capsule stopped by CCD otherwise compresses its connected limb while
      // the rest of the rig finishes the 1/60 s step. Two native collision steps
      // keep that late-contact displacement small. The public fixed-step clock
      // and two-update frame budget stay unchanged.
      // Linear CCD rotates first, then casts translation. A fast piece can
      // rotate through a one-sided terrain seam before that cast sees it.
      // Bound the furthest rotating point to half the speculative-contact band
      // and a quarter inner radius per fragment step. A fixed step count alone
      // cannot stop long pieces rotating through a thin terrain triangle.
      // Sleeping fragments leave the previous simulation cost intact.
      // A dry neighbour may wake a sleeping float during Update. Keep water
      // support available on the remaining substeps without waking the float.
      const bool waterSteps=buoyancy && (anyBuoyancyWet || !impl->airDragBodies.empty() ||
                            (waterField!=nullptr && !impl->waterBodies.empty())) &&
                            impl->system.GetNumActiveBodies(JPH::EBodyType::RigidBody)>0;
      // The same fixed step can contain four fragment collision steps or two
      // rig steps. Support must be applied before each of them, just like
      // gravity, or still floats acquire a persistent integration velocity.
      const int collisionSteps=activeFragments ? fragmentSteps : dynamicRagdolls ? 2 : 1;
      const bool shadowSteps=impl->hasShadowBlades.load(std::memory_order_acquire);
      int shadowRemaining=(count-i)*collisionSteps;
      if(shadowSteps) {
        if(impl->system.GetNumActiveBodies(JPH::EBodyType::RigidBody)>0)
          impl->shadowStep=[this,&shadowRemaining](float) { stepShadowBlades(1.f/float(shadowRemaining--),true); };
        else
          stepShadowBlades(1.f/float(count-i));
        }
      // Record dynamic characterMask bodies that move (or sleep) during Update so
      // stationary VirtualCharacter equilibrium caches never miss a newly settled body.
      impl->capturePreActiveCharacters();
      impl->waterSteps=waterSteps;
      const bool listener=waterSteps || bool(impl->shadowStep);
      if(listener) impl->system.AddStepListener(impl.get());
      update(step,collisionSteps);
      if(listener) impl->system.RemoveStepListener(impl.get());
      impl->shadowStep={};
      impl->waterSteps=false;
      impl->commitPostActiveCharacters();
      finishBuoyancy(step);
      for(auto* body:ragdolls) body->finishKinematicStep();
      impl->finishRagdollBirthStep();
      if(auto* probe=BenchProbe::get(); probe!=nullptr && probe->active())
        for(auto* body:ragdolls) body->sampleBirth(step);
      itemWakeQueries=0;itemWakeCreated=0;
      drainItemActivationEvents(true);
      recoverTunneledItems();
      advanced = true;
      }
    }
  if(!advanced) {
    // Individually added bodies deepen Jolt's broad phase until Update maintains
    // its tree. Static worlds and frames below the fixed-step threshold need
    // this maintenance when bodies were added, removed or reshaped; untouched
    // sub-step frames keep their balanced trees without re-entering Update(0).
    if(impl->broadphaseNeedsMaintenance)
      update(0.f,1);
    // Headless worlds may have only static geometry and posed HitZones. Query
    // their animation frame without adding a native simulation update.
    if(impl->hasShadowBlades.load(std::memory_order_acquire)) stepShadowBlades(1.f);
    // A bodyless world still receives projectile and blade queries each frame.
    // Keep sub-step frames with native bodies on their existing shared budget.
    if(rigid.empty() && ragdolls.empty() && impl->meleeSubsteps==0) {
      itemWakeQueries=0;itemWakeCreated=0;
      }
    }
  if(cloth!=nullptr) {
    cloth->beginAsyncStep();
    if(!deferCloth)
      cloth->finishFrame();
    }

  for(const auto& splash:splashes) emitPhysicsNoise(splash);

  std::vector<Impl::Impact> impacts;
  std::vector<Impl::NoiseImpact> noises;
  {
    std::lock_guard<std::mutex> guard(impl->impactMutex);
    impacts.swap(impl->impacts);
    noises.swap(impl->noises);
    }
  auto rigFor=[&](JPH::BodyID id) -> Ragdoll* {
    QueryResult result;
    fillRagdoll(result,id);
    return result.ragdoll;
    };
  for(const auto& impact:impl->bodyImpacts) {
    const auto slot = findRagdollBody(impact.body);
    if(slot.rig!=nullptr && slot.rig->impactBone(slot.bone))
      slot.rig->recordImpactSpeed(impact.speed);
    }
  impl->bodyImpacts.clear();
  // Resolve identities only after all Jolt workers finish. The native sequence
  // number rejects a removed/reused body; NPC handles are weak and user_ptr is
  // cleared by NPC destruction even while the script retains the instance.
  const auto& locksNoLock = impl->system.GetBodyLockInterfaceNoLock();
  for(const auto& impact:noises) {
    Npc* culprit=nullptr;
    bool knownCulprit=false;
    {
      JPH::BodyLockRead lock(locksNoLock,impact.other);
      if(lock.Succeeded()) {
        const auto layer=lock.GetBody().GetObjectLayer();
        if(layer==DynamicWorld::C_LivingBody || layer==DynamicWorld::C_ActiveBody || layer==DynamicWorld::C_Ragdoll)
          if(auto* other=rigFor(impact.other)) {
            culprit=other->noiseCulprit();
            knownCulprit=culprit!=nullptr;
            // A stationary NPC struck by an unknown falling body is its
            // victim. Attribute an owner only when that rig moves into it.
            if(culprit==nullptr && impact.otherPushing) culprit=other->noiseNpc();
            }
        }
      }
    if(culprit==nullptr) continue;
    JPH::BodyLockRead lock(locksNoLock,impact.body);
    if(!lock.Succeeded()) continue;
    const auto layer=lock.GetBody().GetObjectLayer();
    // A body thrown by a known actor keeps that cause when it happens to
    // strike a bystander. A counterpart's known cause can still propagate.
    if(layer==DynamicWorld::C_Ragdoll || layer==DynamicWorld::C_ActiveBody || layer==DynamicWorld::C_LivingBody) {
      if(auto* rig=rigFor(impact.body))
        if(knownCulprit || rig->noiseCulprit()==nullptr) rig->setNoiseCulprit(culprit);
      }
    else if(auto* body=reinterpret_cast<CollisionBody*>(lock.GetBody().GetUserData())) {
      const auto current=(body->aux && impact.step<=body->aux->noiseCulpritUntilStep) ? body->aux->noiseCulprit.lock() : nullptr;
      if(!knownCulprit && current!=nullptr && host->resolveNpc(current)!=nullptr) continue;
      auto& aux=body->ensureDynamicsAux();
      aux.noiseCulprit=host->npcHandle(*culprit);
      aux.noiseCulpritUntilStep=impact.step+300;
      aux.noiseCulpritResolver=&noiseCulpritNpc;
      body->setTraceCulprit(culprit);
      }
    }
  std::sort(noises.begin(),noises.end(),[](const auto& a,const auto& b) {
    return std::make_tuple(a.step,a.logicalBody,-a.impulse,a.body.GetIndexAndSequenceNumber()) <
           std::make_tuple(b.step,b.logicalBody,-b.impulse,b.body.GetIndexAndSequenceNumber());
    });
  if(bodyImpact) {
    std::vector<const Impl::NoiseImpact*> structural;
    structural.reserve(noises.size());
    for(const auto& impact:noises)
      if(impact.structuralImpulse>0.f) structural.push_back(&impact);
    std::sort(structural.begin(),structural.end(),[](const auto* a,const auto* b) {
      return std::make_tuple(a->step,a->body.GetIndexAndSequenceNumber(),-a->structuralImpulse) <
             std::make_tuple(b->step,b->body.GetIndexAndSequenceNumber(),-b->structuralImpulse);
      });
    JPH::BodyID previous;
    uint64_t previousStep=uint64_t(-1);
    for(const auto* candidate:structural) {
      const auto& impact=*candidate;
      // Count the strongest collision once, rather than summing duplicate
      // terrain triangles. The audible impulse and its ordering stay unchanged.
      if(impact.body==previous && impact.step==previousStep) continue;
      CollisionBody* body=nullptr;
      std::string otherCulprit;
      {
        JPH::BodyLockRead other(locksNoLock,impact.other);
        if(!other.Succeeded()) continue;
        const auto category=other.GetBody().GetObjectLayer();
        if(category==DynamicWorld::C_LivingBody || category==DynamicWorld::C_ActiveBody) continue;
        // The impactor's recorded push/throw takes precedence over an older
        // cause on the struck prop. This is trace truth only: audible noise
        // keeps its existing short attribution window and visibility rules.
        if(category==DynamicWorld::C_Item || category==DynamicWorld::C_MovableVob)
          if(const auto* source=reinterpret_cast<const CollisionBody*>(other.GetBody().GetUserData()))
            otherCulprit=source->traceCulprit();
        }
      {
        JPH::BodyLockRead lock(locksNoLock,impact.body);
        if(!lock.Succeeded() || lock.GetBody().GetObjectLayer()!=DynamicWorld::C_MovableVob) continue;
        body=reinterpret_cast<CollisionBody*>(lock.GetBody().GetUserData());
        }
      previous=impact.body;
      previousStep=impact.step;
      if(body!=nullptr) bodyImpact(*body,impact.structuralImpulse,impact.point,otherCulprit);
      }
    }
  if(impl->noiseEnabled && physicsNoise) {
    for(const auto& impact:noises) {
      if(impact.impulse<.08f) continue;
      PhysicsNoise noise;
      {
        JPH::BodyLockRead lock(locksNoLock,impact.body);
        if(!lock.Succeeded()) continue;
        const auto layer=lock.GetBody().GetObjectLayer();
        if(layer==DynamicWorld::C_Ragdoll || layer==DynamicWorld::C_ActiveBody || layer==DynamicWorld::C_LivingBody) {
          auto* rig=rigFor(impact.body);
          if(rig==nullptr || !rig->acceptNoise(impact.step)) continue;
          noise.body=rig->noiseId();
          noise.material=MAT_LEATHER;
          noise.what="ragdoll";
          noise.culprit=rig->noiseCulprit();
          }
        else {
          auto* body=reinterpret_cast<CollisionBody*>(lock.GetBody().GetUserData());
          if(body==nullptr) continue;
          auto& aux=body->ensureDynamicsAux();
          if(impact.step<aux.nextNoiseStep) continue;
          aux.nextNoiseStep=impact.step+30;
          noise.body=impact.body.GetIndexAndSequenceNumber();
          noise.material=aux.noiseMaterial;
          noise.what=aux.noiseWhat;
          const auto culprit=impact.step<=aux.noiseCulpritUntilStep ? aux.noiseCulprit.lock() : nullptr;
          noise.culprit=culprit!=nullptr ? host->resolveNpc(culprit) : nullptr;
          }
        }
      noise.position=impact.point;
      noise.surface=impact.surface;
      noise.impulse=impact.impulse;
      const float gain=noise.material==MAT_METAL ? 1.15f : noise.material==MAT_CLAY ? .9f :
                       noise.material==MAT_LEATHER ? .55f : 1.f;
      noise.volume=std::clamp(std::sqrt(noise.impulse)*gain/18.f,.04f,1.f);
      noise.radius=100.f+1100.f*noise.volume;
      // Game callbacks may remove bodies and must run without native locks.
      physicsNoise(noise);
      }
    }
  std::sort(impacts.begin(),impacts.end(),[](const auto& a, const auto& b) {
    return std::make_tuple(a.step,a.item.GetIndexAndSequenceNumber(),a.landscape,a.subShape,a.material,a.impulse,a.mass) <
           std::make_tuple(b.step,b.item.GetIndexAndSequenceNumber(),b.landscape,b.subShape,b.material,b.impulse,b.mass);
    });
  if(hitItem) {
    for(const auto& impact:impacts) {
      Item* item = nullptr;
      {
        JPH::BodyLockRead lock(locksNoLock,impact.item);
        if(lock.Succeeded()) {
          auto* body = reinterpret_cast<CollisionBody*>(lock.GetBody().GetUserData());
          if(body!=nullptr && body->pointerType==DynamicWorld::P_Item)
            item = reinterpret_cast<Item*>(body->pointer);
          }
        }
      // Game callbacks may remove bodies and must run without Jolt locks.
      if(item!=nullptr)
        hitItem(*item,impact.material,impact.impulse,impact.mass);
      }
    }

  recoverItems();
  impl->characterPositions.clear();
  const bool placedMode = Settings::exists() && Settings::physicsFlags().placedItems;
  if(placedMode!=lastPlacedMode) {
    lastPlacedMode = placedMode;
    if(!placedMode) {
      for(auto* body : rigidItems)
        if(body->pointerType==DynamicWorld::P_Item && body->pointer!=nullptr)
          markItemSyncDirty(*body);
      }
    }
  if(!rigidItems.empty()) {
    const uint32_t activeCount = impl->system.GetNumActiveBodies(JPH::EBodyType::RigidBody);
    if(activeCount>0) {
      const JPH::BodyID* ids = impl->system.GetActiveBodiesUnsafe(JPH::EBodyType::RigidBody);
      for(uint32_t k=0; k<activeCount; ++k) {
        const auto* native = locksNoLock.TryGetBody(ids[k]);
        if(native==nullptr || native->GetObjectLayer()!=DynamicWorld::C_Item || !native->IsDynamic())
          continue;
        auto* body = reinterpret_cast<DynamicBody*>(native->GetUserData());
        if(body!=nullptr && body->id==ids[k] && body->dynamicBody)
          markItemSyncDirty(*body);
        }
      }
    if(!dirtyItemSync.empty()) {
      itemSyncIds.clear();
      itemSyncIds.reserve(dirtyItemSync.size());
      for(auto* body : dirtyItemSync) {
        body->dirtyItemSyncSlot = size_t(-1);
        itemSyncIds.push_back(body->id);
        }
      dirtyItemSync.clear();
      for(auto id : itemSyncIds) {
        Item* item = nullptr;
        Tempest::Matrix4x4 matrix;
        bool syncMatrix = false;
        bool disable = false;
        {
          JPH::BodyLockRead lock(locksNoLock,id);
          if(!lock.Succeeded())
            continue;
          const auto& native = lock.GetBody();
          auto* body = reinterpret_cast<DynamicBody*>(native.GetUserData());
          if(body==nullptr || body->id!=id || !body->dynamicBody)
            continue;
          ++impl->itemSyncVisits;
          if(body->pointerType!=DynamicWorld::P_Item || body->pointer==nullptr) {
            if(body->aux)
              body->aux->itemRecovered = false;
            continue;
            }
          item = reinterpret_cast<Item*>(body->pointer);
          const bool isActive = native.IsActive();
          const bool placed = placedMode && host->isPlacedItem(*item);
          const bool itemRecovered = body->aux && body->aux->itemRecovered;
          const bool itemSyncedSleeping = body->itemSyncedSleeping;
          // Legacy items lose their body at rest. A nearby virtual character needs
          // that sleeping body to remain queryable so a native contact can wake it.
          // A sleeping water item also retains its native body, independently of
          // characters, so save/load, pickup and a buoyancy toggle remain physical.
          disable = !isActive && !placed &&
                    !body->keepSleepingItem(toCentimeters(native.GetPosition()));
          syncMatrix = isActive || itemRecovered || !itemSyncedSleeping || disable;
          if(syncMatrix) {
            matrix = bodyMatrix(native.GetWorldTransform(),body->scale);
            body->itemSyncedSleeping = !isActive;
            }
          if(body->aux)
            body->aux->itemRecovered = false;
          if(isActive || !placed || !body->itemSyncedSleeping)
            markItemSyncDirty(*body);
          }
        if(syncMatrix)
          host->setPhysicsMatrix(*item,matrix);
        if(disable)
          host->setPhysicsDisable(*item);
        }
      }
    }
  impl->stepMilliseconds=std::chrono::duration<float,std::milli>(std::chrono::steady_clock::now()-started).count()+impl->characterMilliseconds-impl->meleeDiagnosticMs;
  if(first || (probe && advanced)) {
    Tempest::Log::i("[physics-jolt] id=",install," first=",int(first)," advanced=",int(advanced),
                    " updates=",updates," workers=",impl->jobs.GetMaxConcurrency()-1," active=",peakActive,
                    " jolt_ms=",joltMs," character_ms=",impl->characterMilliseconds,
                    " step_ms=",impl->stepMilliseconds);
    impl->probeFixedStep=!advanced;
    }
  if(!impl->meleeOutput.empty()) {
    auto& sample=impl->meleeSample;
    sample.step=impl->simulationStep;sample.milliseconds=impl->stepMilliseconds;
    sample.solveMs-=sample.castMs;
    sample.blades=impl->meleeBlades.size();
    if(impl->meleeSamples.size()==20000) throw std::runtime_error("Melee physics measurement overflow");
    impl->meleeSamples.push_back(sample);
    }
  impl->characterMilliseconds = 0;
  impl->lastRayCount=impl->rayCount.exchange(0,std::memory_order_relaxed);
  bumpGeometryEpoch();
  }

std::unique_ptr<Ragdoll> CollisionWorld::createRagdoll(const Skeleton& skeleton, const HitZones& zones,
                                                      const Tempest::Matrix4x4* worldPose, size_t numBones,
                                                      const Tempest::Matrix4x4& objectMatrix,
                                                      const Tempest::Vec3& initialVelocity) {
  std::unique_ptr<Ragdoll> result;
  try {
    result.reset(new Ragdoll(*this,skeleton,zones,worldPose,numBones,objectMatrix,initialVelocity));
    }
  catch(const std::runtime_error&) {
    return nullptr;
    }
  return result->valid() ? std::move(result) : nullptr;
  }

std::unique_ptr<Ragdoll> CollisionWorld::createKinematicBody(const Skeleton& skeleton, const HitZones& zones,
                                                            const Tempest::Matrix4x4* worldPose, size_t numBones,
                                                            const Tempest::Matrix4x4& objectMatrix) {
  std::unique_ptr<Ragdoll> result;
  try {
    result.reset(new Ragdoll(*this,skeleton,zones,worldPose,numBones,objectMatrix,{},true));
    }
  catch(const std::runtime_error&) {
    return nullptr;
    }
  return result->valid() ? std::move(result) : nullptr;
  }

JPH::PhysicsSystem& CollisionWorld::physicsSystem() { return impl->system; }
JPH::JobSystem& CollisionWorld::jobSystem() { return impl->jobs; }

uint32_t CollisionWorld::registerRagdoll(Ragdoll& body) {
  // Zero is the default group of ordinary world bodies.
  if(nextRagdollGroup==0) throw std::runtime_error("Jolt ragdoll collision group capacity exhausted");
  ragdolls.push_back(&body);
  const auto group=nextRagdollGroup++;
  if(impl->birthGuardEnabled && !body.isKinematic())
    impl->birthGuards.emplace(group,Impl::BirthGuard{&body,true,{}});
  impl->broadphaseNeedsMaintenance = true;
  bumpGeometryEpoch();
  return group;
  }

void CollisionWorld::unregisterRagdoll(Ragdoll& body) {
  for(auto it=impl->birthGuards.begin();it!=impl->birthGuards.end();++it)
    if(it->second.body==&body) { impl->birthGuards.erase(it);break; }
  ragdolls.erase(std::remove(ragdolls.begin(),ragdolls.end(),&body),ragdolls.end());
  impl->broadphaseNeedsMaintenance = true;
  bumpGeometryEpoch();
  }

void CollisionWorld::registerRagdollBodies(Ragdoll& body) {
  const auto& bones = body.boneIndices();
  const size_t count = std::min(body.partCount(),bones.size());
  const auto& bodiesNoLock = impl->system.GetBodyLockInterfaceNoLock();
  bool trackedPart = false;
  for(size_t i=0;i<count;++i) {
    const JPH::BodyID bid(body.partBodyIdRaw(i));
    if(bid.IsInvalid())
      continue;
    const uint32_t idx = bid.GetIndex();
    if(idx>=ragdollBodyLookup.size())
      ragdollBodyLookup.resize(size_t(idx)+1u);
    ragdollBodyLookup[idx] = RagdollBodySlot{&body,uint32_t(bones[i]),bid.GetSequenceNumber()};
    if(const auto* native = bodiesNoLock.TryGetBody(bid)) {
      if(Impl::isCharacterCategory(logicalCategory(native->GetObjectLayer()))) {
        impl->recordMovedCharacterBox(native->GetWorldSpaceBounds());
        trackedPart = true;
        }
      }
    }
  if(trackedPart)
    impl->activeCharacterGridDirty.store(true, std::memory_order_release);
  }

void CollisionWorld::unregisterRagdollBodies(const Ragdoll& body) {
  const size_t count = body.partCount();
  const auto& bodiesNoLock = impl->system.GetBodyLockInterfaceNoLock();
  bool trackedPart = false;
  for(size_t i=0;i<count;++i) {
    const JPH::BodyID bid(body.partBodyIdRaw(i));
    if(bid.IsInvalid())
      continue;
    if(const auto* native = bodiesNoLock.TryGetBody(bid)) {
      if(Impl::isCharacterCategory(logicalCategory(native->GetObjectLayer()))) {
        impl->recordMovedCharacterBox(native->GetWorldSpaceBounds());
        trackedPart = true;
        }
      }
    const uint32_t idx = bid.GetIndex();
    if(idx<ragdollBodyLookup.size() &&
       ragdollBodyLookup[idx].rig==&body &&
       ragdollBodyLookup[idx].sequence==bid.GetSequenceNumber()) {
      ragdollBodyLookup[idx] = {};
      }
    }
  if(trackedPart)
    impl->activeCharacterGridDirty.store(true, std::memory_order_release);
  }

CollisionWorld::RagdollBodySlot CollisionWorld::findRagdollBody(JPH::BodyID id) const {
  if(id.IsInvalid())
    return {};
  const uint32_t idx = id.GetIndex();
  if(idx<ragdollBodyLookup.size()) {
    const auto& slot = ragdollBodyLookup[idx];
    if(slot.rig!=nullptr && slot.sequence==id.GetSequenceNumber())
      return slot;
    }
  return {};
  }

std::vector<uint32_t> CollisionWorld::ragdollBirthGuardGroups(const Ragdoll& body) const {
  const auto it=impl->birthGuards.find(uint32_t(body.noiseId()));
  return it==impl->birthGuards.end() ? std::vector<uint32_t>() : it->second.livingGroups;
  }

size_t CollisionWorld::bodyCount() const { return impl->system.GetNumBodies(); }
uint32_t CollisionWorld::activeRigidBodyCount() const {
  return impl->system.GetNumActiveBodies(JPH::EBodyType::RigidBody);
  }
void CollisionWorld::visitActiveBodies(const std::function<void(CollisionBody&)>& f) const {
  const uint32_t count = impl->system.GetNumActiveBodies(JPH::EBodyType::RigidBody);
  if(count==0)
    return;
  const JPH::BodyID* ids = impl->system.GetActiveBodiesUnsafe(JPH::EBodyType::RigidBody);
  const auto& bodiesNoLock = impl->system.GetBodyLockInterfaceNoLock();
  for(uint32_t i=0; i<count; ++i) {
    const auto* native = bodiesNoLock.TryGetBody(ids[i]);
    if(native==nullptr)
      continue;
    if(auto* body = reinterpret_cast<CollisionBody*>(native->GetUserData()))
      f(*body);
    }
  }
JPH::Shape::Stats CollisionWorld::staticCollisionStats() const {
  JPH::Shape::Stats result(0,0);
  JPH::Shape::VisitedShapes visited;
  for(const auto* body:bodies) {
    if(body->categoryId!=DynamicWorld::C_Landscape && body->categoryId!=DynamicWorld::C_Object)
      continue;
    JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(),body->id);
    if(!lock.Succeeded() || !lock.GetBody().IsStatic())
      continue;
    const auto stats=lock.GetBody().GetShape()->GetStatsRecursive(visited);
    result.mSizeBytes+=stats.mSizeBytes;
    result.mNumTriangles+=stats.mNumTriangles;
    }
  return result;
  }
float CollisionWorld::stepMilliseconds() const { return impl->stepMilliseconds; }
uint64_t CollisionWorld::rayCount() const { return impl->lastRayCount; }
uint64_t CollisionWorld::simulationStep() const { return impl->simulationStep; }
uint64_t CollisionWorld::geometryEpoch() const { return impl->geometryEpoch; }
void CollisionWorld::bumpGeometryEpoch() { ++impl->geometryEpoch; }
uint64_t CollisionWorld::landscapeStaticEpoch() const { return impl->landscapeStaticEpoch; }
uint64_t CollisionWorld::occluderEpoch() const { return impl->occluderEpoch; }
bool CollisionWorld::overlapsMovedLandscape(float x, float yTop, float yBot, float z, uint64_t since) const {
  for(const auto& box : impl->movedLandscapeBoxes)
    if(box.move>since && x>=box.minX && x<=box.maxX && z>=box.minZ && z<=box.maxZ &&
       yTop>=box.minY && yBot<=box.maxY)
      return true;
  return false;
  }
uint64_t CollisionWorld::landscapeMoves() const { return impl->landscapeMoves; }

bool CollisionWorld::overlapsMovedLandscape(const Tempest::Vec3& from, const Tempest::Vec3& to, uint64_t since) const {
  const float origin[3] = {from.x,from.y,from.z}, delta[3] = {to.x-from.x,to.y-from.y,to.z-from.z};
  for(const auto& box : impl->movedLandscapeBoxes) {
    if(box.move<=since)
      continue;
    const float lo[3] = {box.minX,box.minY,box.minZ}, hi[3] = {box.maxX,box.maxY,box.maxZ};
    float enter = 0.f, leave = 1.f;
    for(int i=0; i<3 && enter<=leave; ++i) {
      if(delta[i]==0.f) {
        if(origin[i]<lo[i] || origin[i]>hi[i])
          leave = -1.f;
        continue;
        }
      const float a = (lo[i]-origin[i])/delta[i], b = (hi[i]-origin[i])/delta[i];
      enter = std::max(enter,std::min(a,b));
      leave = std::min(leave,std::max(a,b));
      }
    if(enter<=leave)
      return true;
    }
  return false;
  }
void CollisionWorld::finishCloth() {
  if(cloth!=nullptr)
    cloth->finishFrame();
  }

void CollisionWorld::setReadOnlyQueries(bool enabled, bool parallel) {
  if(enabled) {
    ++impl->readOnlyQueryDepth;
    if(parallel)
      ++impl->parallelReadOnlyDepth;
    } else {
    if(impl->readOnlyQueryDepth>0)
      --impl->readOnlyQueryDepth;
    if(parallel && impl->parallelReadOnlyDepth>0)
      --impl->parallelReadOnlyDepth;
    }
  const bool active = impl->readOnlyQueryDepth>0;
  impl->readOnlyQueries = active;
  impl->parallelReadOnlyQueries = impl->parallelReadOnlyDepth>0;
  impl->system.SetReadOnlyQueries(active);
  }

void CollisionWorld::setItemWakeEnabled(bool enabled) { itemWake=enabled; }

void CollisionWorld::setBodyImpactEnabled(bool enabled) {
  impl->emitBodyImpacts=enabled;
  if(!enabled) {
    impl->bodyImpacts.clear();
    for(auto* rig:ragdolls) rig->takeImpactSpeed();
    }
  }

void CollisionWorld::setItemDeepestContactEnabled(bool enabled) {
  auto settings=impl->system.GetPhysicsSettings();
  settings.mDeepestContactLayers=enabled ? 1u<<DynamicWorld::C_Item : 0;
  impl->system.SetPhysicsSettings(settings);
  }

void CollisionWorld::setRagdollBirthGuardEnabled(bool enabled) {
  impl->birthGuardEnabled=enabled;
  if(!enabled) {
    impl->birthGuards.clear();
    impl->birthTouches.clear();
    }
  }

void CollisionWorld::setItemWakeCallback(ItemWake callback) {
  itemWakeCallback=std::move(callback);
  }

void CollisionWorld::setBBox(JPH::Vec3Arg min, JPH::Vec3Arg) {
  const bool raisedFloor = min.GetY() > bboxMin.GetY();
  bboxMin = min;
  if(raisedFloor) {
    for(auto* body : rigidItems)
      markItemRecoveryDirty(*body);
    }
  }

void CollisionWorld::setItemHitCallback(std::function<void(Item&, asset::MaterialGroup, float, float)> callback) {
  hitItem = std::move(callback);
  impl->emitImpacts = bool(hitItem) && !impl->noiseEnabled;
  }

void CollisionWorld::setPhysicsNoiseEnabled(bool enabled) {
  impl->noiseEnabled=enabled;
  impl->emitNoise=enabled && bool(physicsNoise);
  impl->emitImpacts=!enabled && bool(hitItem);
  }

bool CollisionWorld::physicsNoiseEnabled() const {
  return impl->noiseEnabled;
  }

void CollisionWorld::setPhysicsNoiseCallback(std::function<void(const PhysicsNoise&)> callback) {
  physicsNoise=std::move(callback);
  impl->emitNoise=impl->noiseEnabled && bool(physicsNoise);
  }

void CollisionWorld::setBodyImpactCallback(std::function<void(CollisionBody&,float,const Tempest::Vec3&,std::string_view)> callback) {
  bodyImpact=std::move(callback);
  }

void CollisionWorld::emitPhysicsNoise(const PhysicsNoise& noise) {
  if(impl->noiseEnabled && physicsNoise) physicsNoise(noise);
  }

namespace CollisionWorldInternal {
  CollisionWorld::NativeTriangle traceTriangle(const JPH::Body& body, JPH::SubShapeID subShape,
                                                JPH::Vec3Arg normal) {
    return traceTriangle(body.GetTransformedShape(),subShape,normal);
    }

  CollisionWorld::NativeTriangle traceTriangle(const JPH::TransformedShape& body, JPH::SubShapeID subShape,
                                                JPH::Vec3Arg normal) {
    CollisionWorld::NativeTriangle result;
    JPH::SubShapeID remainder;
    const auto* leaf=body.mShape->GetLeafShape(subShape,remainder);
    if(leaf==nullptr || (leaf->GetSubType()!=JPH::EShapeSubType::Mesh && leaf->GetSubType()!=JPH::EShapeSubType::Triangle))
      return result;
    const auto base=body.mShapePositionCOM;
    JPH::Shape::SupportingFace face;
    body.GetSupportingFace(subShape,normal,base,face);
    if(face.size()!=3)
      return result;
    result.valid=true;
    result.nativeSubShapeId=subShape.GetValue();
    if(leaf->GetSubType()==JPH::EShapeSubType::Mesh)
      result.sourceTriangle=Physics::triangleData(*body.mShape,subShape);
    result.normal={normal.GetX(),normal.GetY(),normal.GetZ()};
    for(JPH::uint i=0;i<3;++i) {
      result.vertices[i]=CollisionWorld::toCentimeters(base+face[i]);
      result.edgesCm[i]=(face[(i+1)%3]-face[i]).Length()*100.f;
      }
    return result;
    }

  int workerCount() {
    // JIVAT_PHYSICS_THREADS: Jolt's worker threads; 0 runs every physics job on the stepping
    // thread. The headless body runner forks its loaded world and needs a single-threaded process.
    if(const char* env = std::getenv("JIVAT_PHYSICS_THREADS"); env!=nullptr && *env!='\0')
      return std::max(0,std::atoi(env));
    unsigned int cores = std::max(1u,std::thread::hardware_concurrency());
#ifdef __APPLE__
    unsigned int performanceCores = 0;
    size_t size = sizeof(performanceCores);
    if(sysctlbyname("hw.perflevel0.physicalcpu",&performanceCores,&size,nullptr,0)==0 && performanceCores>0)
      cores = performanceCores;
#endif
    return int(cores>2 ? cores-2 : 1);
    }
  }
