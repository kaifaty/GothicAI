#include "dynamicworld_internal.h"
#include "settings.h"
#include "terrainqueries.h"
#include "ocean.h"
#include "worldchunkmanifest.h"

#include "collisionworld.h"
#include "graphics/waterfallstream.h"
#include "graphics/watermap.h"
#include "physicmeshshape.h"
#include "physicvbo.h"
#include "ragdoll.h"
#include "cloth.h"
#include "worldwind.h"
#include "frameprofile.h"
#include "sha256.h"
#include <Tempest/Log>
#include "graphics/mesh/skeleton.h"
#include "graphics/bounds.h"

#include <Jolt/Core/UnorderedSet.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.h>
#include <Jolt/Geometry/ClosestPoint.h>

#include <algorithm>
#include <cmath>
#include <cassert>
#include <cstddef>
#include <iterator>
#include <set>
#include <unordered_map>
#include <chrono>
#include <stdexcept>
#include <string_view>
#include <cstdlib>

#include "graphics/mesh/submesh/packedmesh.h"
#include "physicshost.h"
#include "savearchive.h"
#include "game/physicssave.h"

const float DynamicWorld::worldHeight = 20000; //TODO: remove

namespace {
constexpr uint32_t waterMask     = 1u << DynamicWorld::C_Water;
const bool npcPairBoundsFirst = [] {
  const auto* value = std::getenv("JIVAT_NPC_PAIR_BOUNDS_FIRST");
  return value==nullptr || std::string_view(value)!="0";
  }();


DynamicWorld::RayLandResult toResult(const CollisionWorld::QueryResult& hit, const Tempest::Vec3& to) {
  DynamicWorld::RayLandResult ret = {};
  ret.hasCol      = hit.hasHit;
  ret.v           = to;
  ret.hitFraction = hit.fraction;

  if(!hit.hasHit) {
    ret.v.y = -std::numeric_limits<float>::infinity();
    return ret;
    }

  ret.v      = hit.point;
  ret.mat    = hit.material;
  ret.sector = hit.sector;
  if(hit.body==nullptr)
    return ret;

  if(hit.body->category()==DynamicWorld::C_Landscape)
    ret.n = hit.normal;
  // Object normals stay zero: the movement code relies on this for sliding.
  if(hit.body->ptrType()==DynamicWorld::P_Editor)
    ret.uptr = hit.body->payload();
  else if(hit.body->category()==DynamicWorld::C_Object && hit.body->ptrType()==DynamicWorld::P_Interactive)
    ret.vob = reinterpret_cast<Interactive*>(hit.body->payload());
  return ret;
  }
}

struct DynamicWorld::ItemTrace {
  const ::Item* item = nullptr;
  bool enabled = true;
  uint64_t firstStep = 0, lastStep = 0, index = 0;
  std::vector<ItemTraceSample> samples;

  bool sample(CollisionWorld& world, bool beforeStep) {
    const auto step=world.simulationStep();
    for(const auto& native:world.waterBodySnapshot()) {
      if(native.body==nullptr || native.body->ptrType()!=P_Item || native.body->payload()!=item)
        continue;
      ItemTraceSample result;
      result.nativeStep=step;
      result.nativeSteps=step-lastStep;
      result.index=index++;
      result.seconds=float(step-firstStep)/60.f;
      result.stepSeconds=float(result.nativeSteps)/60.f;
      result.beforeStep=beforeStep;
      result.bodyId=native.nativeId;
      result.position=native.body->position();
      result.centerOfMass=native.body->centerOfMass();
      result.velocity=native.velocity;
      result.active=!native.sleeping;
      result.sleeping=native.sleeping;
      result.bounds[0]=native.collisionBounds[0];
      result.bounds[1]=native.collisionBounds[1];
      constexpr uint32_t mask=(1u<<C_Landscape)|(1u<<C_Object)|(1u<<C_Item)|(1u<<C_Ragdoll)|
                              (1u<<C_LivingBody)|(1u<<C_ActiveBody)|(1u<<C_MovableVob)|fragmentMask;
      for(const auto& contact:world.overlaps(*native.body,2.f,mask,true)) {
        ItemTraceContact entry;
        entry.category=contact.category;
        entry.depth=contact.depth;
        entry.normal=-contact.axis;
        entry.point=contact.point1;
        entry.otherPoint=contact.point2;
        entry.triangle=contact.triangle.valid;
        entry.nativeSubShapeId=contact.triangle.nativeSubShapeId;
        entry.sourceTriangle=contact.triangle.sourceTriangle;
        entry.triangleNormal=contact.triangle.normal;
        for(size_t i=0;i<3;++i) {
          entry.triangleVertices[i]=contact.triangle.vertices[i];
          entry.triangleEdgesCm[i]=contact.triangle.edgesCm[i];
          }
        if(contact.body!=nullptr) {
          entry.bodyId=contact.body->nativeId();
          entry.visual=contact.body->label();
          if(contact.body->ptrType()==P_MovableVob && contact.body->payload()!=nullptr)
            entry.zenId=static_cast<const BodyData*>(contact.body->payload())->pose->zenId;
          }
        result.contacts.push_back(std::move(entry));
        }
      for(const auto& solver:world.takeItemSolverContacts()) {
        if(solver.itemBodyId!=native.nativeId || solver.nativeStep<firstStep)
          continue;
        const auto& contact=solver.contact;
        ItemTraceContact entry;
        entry.nativeStep=solver.nativeStep;
        entry.persisted=solver.persisted;
        entry.bodyId=solver.bodyId;
        entry.category=contact.category;
        entry.depth=contact.depth;
        entry.normal=-contact.axis;
        entry.point=contact.point1;
        entry.otherPoint=contact.point2;
        entry.triangle=contact.triangle.valid;
        entry.nativeSubShapeId=contact.triangle.nativeSubShapeId;
        entry.sourceTriangle=contact.triangle.sourceTriangle;
        entry.triangleNormal=contact.triangle.normal;
        for(size_t i=0;i<3;++i) {
          entry.triangleVertices[i]=contact.triangle.vertices[i];
          entry.triangleEdgesCm[i]=contact.triangle.edgesCm[i];
        }
        if(contact.body!=nullptr) {
          entry.visual=contact.body->label();
          if(contact.body->ptrType()==P_MovableVob && contact.body->payload()!=nullptr)
            entry.zenId=static_cast<const BodyData*>(contact.body->payload())->pose->zenId;
        }
        result.solverContacts.push_back(std::move(entry));
      }
      for(const auto& sweep:world.takeItemSweepTrace()) {
        if(sweep.itemBodyId!=native.nativeId || sweep.nativeStep<firstStep)
          continue;
        ItemTraceSweep entry;
        entry.nativeStep=sweep.nativeStep;
        entry.itemBodyId=sweep.itemBodyId;
        entry.bodyId=sweep.bodyId;
        entry.category=sweep.category;
        entry.tested=sweep.tested;
        entry.hit=sweep.hit;
        entry.triggered=sweep.triggered;
        entry.status=sweep.status;
        entry.from=sweep.from;
        entry.to=sweep.to;
        entry.point=sweep.point;
        entry.normal=sweep.normal;
        entry.fraction=sweep.fraction;
        entry.beforeCm=sweep.beforeCm;
        entry.afterCm=sweep.afterCm;
        entry.triangle=sweep.triangle.valid;
        entry.nativeSubShapeId=sweep.triangle.nativeSubShapeId;
        entry.sourceTriangle=sweep.triangle.sourceTriangle;
        entry.triangleNormal=sweep.triangle.normal;
        for(size_t i=0;i<3;++i) {
          entry.triangleVertices[i]=sweep.triangle.vertices[i];
          entry.triangleEdgesCm[i]=sweep.triangle.edgesCm[i];
          }
        result.recoverySweeps.push_back(std::move(entry));
        }
      samples.push_back(std::move(result));
      lastStep=step;
      return true;
      }
    return false;
    }
  };

struct DynamicWorld::WorldBodies {
  // These two small meshes span the gaps between streamed catalogues.
  // They must survive replacement of the window, including an empty one.
  struct Ocean {
    struct Sheet {
      std::vector<JPH::Vec3> vertices;
      PhysicVbo mesh{&vertices};
      std::unique_ptr<CollisionWorld::CollisionBody> body;
      } surface,bed;
    std::set<std::pair<int32_t,int32_t>> cells;
    float top=-std::numeric_limits<float>::infinity();

    bool covers(float x,float z,float minY) const {
      if(minY>top)
        return false;
      const auto cell=ChunkId::fromPosition(x,z);
      return cells.contains({cell.x,cell.z});
      }
    };
  std::unique_ptr<Ocean> ocean;
  std::vector<JPH::Vec3>                        clothVertices;
  std::unique_ptr<CollisionWorld::CollisionBody> landscape;
  std::unique_ptr<CollisionWorld::CollisionBody> water;
  std::unique_ptr<CollisionWorld::CollisionBody> originalCloth;
  bool                                          windSettingsDirty = true;
  uint64_t                                      windPeriodMs = 0;
  bool                                          windEnabled = false;
  void onSettingsChanged() { windSettingsDirty = true; }
  void refreshWindSettings() {
    if(!windSettingsDirty)
      return;
    const float cycle = Settings::getF("ENGINE","zWindCycleTime")+
                        Settings::getF("ENGINE","zWindCycleTimeVar");
    windPeriodMs = std::isfinite(cycle) && cycle>0.f ? uint64_t(cycle*1000.f) : 0;
    windEnabled  = Settings::getI("ENGINE","zWindEnabled")!=0;
    windSettingsDirty = false;
    }
  };

DynamicWorld::DynamicWorld(PhysicsHost* owner, const asset::WorldMesh& worldMesh, const asset::WorldMesh* originalCloth)
  :DynamicWorld(owner,[&worldMesh]() -> const asset::WorldMesh& { return worldMesh; },originalCloth,nullptr) {
  }

DynamicWorld::DynamicWorld(PhysicsHost* owner, const StaticCollision::Input& input, const asset::WorldMesh* originalCloth,
                           const StaticCollision::Cache* cache) {
  world.reset(new CollisionWorld(owner));
  world->setWaterVolumes(&waterVolumes_);
  host=owner;
  if(owner!=nullptr)
    splitStaticTriangles=Settings::getI("GAME","static_collision_split")!=0;
  clothWorld=std::make_unique<Cloth>(*world);
  bodies.reset(new WorldBodies());
  movableVobs.reset(new MovableVobs());
  itemHulls=std::make_unique<ItemHulls>();
  world->setWaterSurfaceCallback([this](const Tempest::Vec3& center,float bottom,float& surface) {
    // Start below the entire envelope: the centre of a floating barrel is
    // usually above water. Only solids can separate an underwater body from
    // the lake above a cave; the body's own movable query mesh cannot.
    constexpr uint32_t solids=(1u<<C_Landscape)|(1u<<C_Object);
    const auto water=implWaterRay(center,std::max(0.f,center.y-bottom)+.1f,solids);
    surface=water.wdepth;
    if(water.hasCol) {
      surface+=waveHeight({center.x,surface,center.z});
      askWater(center);
      }
    return water.hasCol;
    });
  world->setBodyImpactCallback([this](CollisionWorld::CollisionBody& body,float impulse,const Tempest::Vec3& point,
                                     std::string_view culprit) {
    if(body.ptrType()==P_MovableVob && body.payload()!=nullptr)
      damageMovableVob(*static_cast<BodyData*>(body.payload()),impulse,point,FractureHit::Impact,culprit);
    });

  {
  const auto started=std::chrono::steady_clock::now();
  const auto game=cache==nullptr && owner!=nullptr ? StaticCollision::gameCache(*owner,splitStaticTriangles) : StaticCollision::Cache{};
  const auto keyMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
  statics=std::make_unique<StaticCollision>(input,cache!=nullptr ? *cache : game,splitStaticTriangles);
  statics->stats.keyMs+=keyMs;
  }

  if(originalCloth!=nullptr && !originalCloth->polygons.material_indices.empty()) {
    PackedMesh pkg(*originalCloth,PackedMesh::PK_Physic);
    bodies->clothVertices.reserve(pkg.vertices.size());
    for(const auto& vertex:pkg.vertices)
      bodies->clothVertices.push_back(CollisionWorld::toMeters(Tempest::Vec3(vertex.pos[0],vertex.pos[1],vertex.pos[2])));
    originalClothMesh=std::make_unique<PhysicVbo>(&bodies->clothVertices);
    for(const auto& sub:pkg.subMeshes)
      if(!sub.material.disable_collision && sub.iboLength>0)
        originalClothMesh->addIndex(pkg.indices,sub.iboOffset,sub.iboLength,sub.material.group);
    }

  JPH::Vec3 bbox[2] = {JPH::Vec3::sZero(), JPH::Vec3::sZero()};
  Tempest::Matrix4x4 mt;
  mt.identity();
  if(statics->landShape!=nullptr) {
    bodies->landscape = world->addCollisionBody(statics->landShape,mt,materialFriction(asset::MaterialGroup::NONE),
                                               C_Landscape,false,false,statics->land.get());
    bodies->landscape->setLabel("landscape");
    JPH::Vec3 min, max;
    bodies->landscape->getAabb(min,max);
    bbox[0] = JPH::Vec3::sMin(bbox[0],min);
    bbox[1] = JPH::Vec3::sMax(bbox[1],max);
    }

  if(statics->waterShape!=nullptr) {
    bodies->water = world->addCollisionBody(statics->waterShape,mt,0,C_Water,false,true,statics->water.get());
    JPH::Vec3 min, max;
    bodies->water->getAabb(min,max);
    bbox[0] = JPH::Vec3::sMin(bbox[0],min);
    bbox[1] = JPH::Vec3::sMax(bbox[1],max);
    }

  world->setBBox(bbox[0],bbox[1]);
  npcList   .reset(new NpcBodyList(*this,npcPairBoundsFirst));
  bulletList.reset(new BulletsList(*this));
  bboxList  .reset(new BBoxList   (*this));

  if(owner!=nullptr) {
    if(Settings::exists())
      Settings::inst().onSettingsChanged.bind(bodies.get(),&WorldBodies::onSettingsChanged);
    world->setItemWakeCallback([owner](const Tempest::Vec3& min,const Tempest::Vec3& max,std::span<const ItemWakeStroke> way,size_t budget) {
      return owner->wakeItems(min,max,way,budget);
      });
    world->setItemHitCallback([owner](::Item& itm, asset::MaterialGroup mat, float impulse, float mass) {
      owner->itemHit(itm,mat,impulse,mass);
      });
    }
  }

size_t TerrainQueries::rayBytes(const PhysicVbo& mesh) {
  size_t bytes=(mesh.id.capacity()+mesh.triangleSegments.capacity())*sizeof(uint32_t)
               +mesh.segments.capacity()*sizeof(PhysicVbo::Segment)
               +mesh.vStorage.capacity()*sizeof(JPH::Vec3)
               +mesh.rayDuplicates.capacity()*sizeof(std::vector<uint32_t>)
               +mesh.duplicateGroup.size()*sizeof(std::pair<uint32_t,uint32_t>);
  for(const auto& group:mesh.rayDuplicates)
    bytes+=group.capacity()*sizeof(uint32_t);
  return bytes;
  }

void TerrainQueries::reportStartup(DynamicWorld& scene) {
  // Shared VOB shapes still own their storage after their bodies leave Jolt.
  // Count each once, before the first window changes the native body set.
  JPH::Shape::VisitedShapes visited;
  std::unordered_set<const PhysicVbo*> meshes;
  size_t objects=0;
  for(const auto* body:scene.world->bodies) {
    if(body->category()!=DynamicWorld::C_Object)
      continue;
    if(const auto* shape=body->shape())
      objects+=shape->GetStatsRecursive(visited).mSizeBytes;
    if(body->mesh && meshes.insert(body->mesh).second)
      objects+=rayBytes(*body->mesh);
    }
  const auto& data=*scene.statics;
  size_t bytes=data.vertices.capacity()*sizeof(JPH::Vec3)+rayBytes(*data.land)+rayBytes(*data.water);
  if(data.landShape)  bytes+=data.landShape->GetStatsRecursive(visited).mSizeBytes;
  if(data.waterShape) bytes+=data.waterShape->GetStatsRecursive(visited).mSizeBytes;
  Tempest::Log::i("[physics-memory] objects=",objects," resident_surface=",bytes," bodies=",scene.world->bodyCount());
  }

void TerrainQueries::releaseStartup() {
  auto& bodies=*scene->bodies;
  bodies.landscape.reset();
  bodies.water.reset();
  auto& data=*scene->statics;
  data.landShape=nullptr;
  data.waterShape=nullptr;
  data.land.reset();
  data.water.reset();
  std::vector<JPH::Vec3>().swap(data.vertices);
  std::vector<std::string>().swap(data.sectors);
  bootstrap=false;
  }

PhysicsDemand& DynamicWorld::demand() const {
  return world->demand;
  }

DynamicWorld::~DynamicWorld(){
  // The terrain worker borrows the immutable cloth input owned by this scene.
  if(auto* terrain=world->terrainQueries(); terrain && terrain->window())
    terrain->window()->stop();
  if(bodies!=nullptr && Settings::exists())
    Settings::inst().onSettingsChanged.ubind(bodies.get(),&WorldBodies::onSettingsChanged);
  for(auto* body:movableVobs->bodies)
    if(body!=nullptr) body->movableOwner = nullptr;
  for(auto* body:movableVobs->tracked)
    if(body!=nullptr) body->movableOwner = nullptr;
  for(auto* body:movableVobs->riders)
    if(body!=nullptr) body->registry = nullptr;
  for(auto* body:movableVobs->loose)
    if(body!=nullptr) body->registry = nullptr;
  for(auto& [key,body]:movableVobs->entities)
    if(body!=nullptr) body->registry=nullptr;
  for(auto& [key,body]:movableVobs->platforms)
    if(body!=nullptr) body->registry=nullptr;
  }

Cloth& DynamicWorld::cloth() { return *clothWorld; }
const Cloth& DynamicWorld::cloth() const { return *clothWorld; }
void DynamicWorld::setClothEnabled(bool value) {
  clothWorld->setEnabled(value);
  if(host!=nullptr)
    host->setOriginalClothVisible(!value);
  if(auto* terrain=world->terrainQueries(); terrain && terrain->window())
    return terrain->syncCloth();
  if(value) {
    bodies->originalCloth.reset();
    } else if(bodies->originalCloth==nullptr && originalClothMesh!=nullptr &&
              !originalClothMesh->isEmpty() && originalClothMesh->shape()!=nullptr) {
    bodies->originalCloth=world->addCollisionBody(originalClothMesh->shape(),Tempest::Matrix4x4::mkIdentity(),
                                                materialFriction(asset::MaterialGroup::NONE),
                                                C_Landscape,false,false,originalClothMesh.get());
    bodies->originalCloth->setLabel("cloth-fallback");
    }
  }
bool DynamicWorld::clothEnabled() const { return clothWorld->enabled(); }

DynamicWorld::RayLandResult DynamicWorld::landRay(const Tempest::Vec3& from, float maxDy, QuerySite site) const {
  world->updateAabbs();
  if(maxDy==0)
    maxDy = worldHeight;
  const auto to = Tempest::Vec3(from.x,from.y-maxDy,from.z);
  return toResult(world->rayCast(from,to,landscapeMask,false,nullptr,nullptr,nullptr,site),to);
  }

DynamicWorld::RayLandResult DynamicWorld::floorRay(const Tempest::Vec3& from, float maxDy, QuerySite site) const {
  world->updateAabbs();
  constexpr uint32_t floorMask = 1u << C_Landscape;
  const auto to = Tempest::Vec3(from.x,from.y-maxDy,from.z);
  return toResult(world->rayCast(from,to,floorMask,false,nullptr,nullptr,nullptr,site),to);
  }

DynamicWorld::RayLandResult DynamicWorld::landSweep(const Tempest::Vec3& from, float R, float maxDy, QuerySite site) const {
  world->updateAabbs();
  if(maxDy==0)
    maxDy = worldHeight;
  return sweep(from, Tempest::Vec3(from.x,from.y-maxDy,from.z), R,site);
  }

DynamicWorld::RayLandResult DynamicWorld::sweep(const Tempest::Vec3& from, const Tempest::Vec3& to, float R, QuerySite site) const {
  return toResult(world->raySweep(from,to,R,landscapeMask,false,site), to);
  }

DynamicWorld::RayWaterResult DynamicWorld::waterRay(const Tempest::Vec3& from, float stepHeight, QuerySite site) const {
  PhysicsDemand::Query query(demand(),"water",from,from,0,site);
  world->updateAabbs();
  return implWaterRay(from, stepHeight);
  }

bool DynamicWorld::mayMeetWater(float x, float z, float minY) const {
  const auto* terrain=world->terrainQueries();
  return waterMap==nullptr || waterMap->mayMeet(x,z,minY) || (terrain && terrain->neighbourCovers(x,z)) ||
         waterVolumes_.mayMeet(x,z,minY) ||
         (bodies->ocean && bodies->ocean->covers(x,z,minY));
  }

DynamicWorld::RayWaterResult DynamicWorld::implWaterRay(const Tempest::Vec3& from, float stepHeight, uint32_t solidMask) const {
  RayWaterResult ret;
  ret.wdepth = -std::numeric_limits<float>::infinity();
  ret.hasCol = false;
  const auto sFrom = from-Tempest::Vec3(0,stepHeight,0);
  const auto to    = Tempest::Vec3(from.x,from.y+worldHeight,from.z);
  const auto* terrain=world->terrainQueries();
  if(terrain)
    terrain->requireReady(sFrom,to);
  // The river alternates between paired triangles and single-sided water. A query from below must also see
  // the latter, even at the fork.
  bool backfaces = false;
  std::optional<float> level;
  if(waterMap!=nullptr) {
    if(liveWater) {
      const auto current = waterMap->current(from.x,from.z);
      backfaces = current.vx*current.vx+current.vz*current.vz>1e-4f;
      }
    if(const auto near = liveWater ? liveWater->at(from.x,from.z) : std::nullopt) {
      level = waterMap->above(from.x,from.z,sFrom.y-near->calm,to.y,backfaces);
      if(level && near->covers(*level))
        *level += near->calm;
      else if(level = waterMap->above(from.x,from.z,sFrom.y,to.y,backfaces); level && near->covers(*level))
        level.reset(); // it has sunk below the start
      }
    else
      level = waterMap->above(from.x,from.z,sFrom.y,to.y,backfaces);
    }
  // Only the primary region has a WaterMap. The collision surface includes translated
  // water and open sea. At the join keep the primary map's live water displacement.
  if(!waterMap || (terrain && terrain->neighbourCovers(from.x,from.z)) ||
     (!level && bodies->ocean && bodies->ocean->covers(from.x,from.z,sFrom.y))) {
    const auto hit=world->rayCast(sFrom,to,waterMask,backfaces);
    if(hit.hasHit && (!level || hit.point.y<*level))
      level = hit.point.y;
    }

  std::optional<float> staticWaterY;
  if(level) {
    const float waterY = *level;
    const auto cave=world->rayCast(from,Tempest::Vec3(to.x,std::max(waterY,from.y),to.z),
                                   solidMask!=0 ? solidMask : visualMask,false);
    // The ice floats on the water it covers: below it is water, not a cave.
    if(!cave.hasHit || cave.point.y>=waterY || (cave.body!=nullptr && cave.body->ptrType()==P_IceSlab))
      staticWaterY = waterY;
    }

  std::optional<float> volumeWaterY;
  if(!waterVolumes_.empty()) {
    const auto volHit = waterVolumes_.surfaceAt(from.x,from.y,from.z,stepHeight);
    if(volHit.insideHoriz && volHit.surfaceY>=sFrom.y) {
      bool occluded = false;
      if(from.y < volHit.floorY - stepHeight) {
        const auto cave=world->rayCast(from,Tempest::Vec3(to.x,std::max(volHit.surfaceY,from.y),to.z),
                                       solidMask!=0 ? solidMask : visualMask,false);
        occluded = cave.hasHit && cave.point.y<volHit.surfaceY &&
                   (cave.body==nullptr || cave.body->ptrType()!=P_IceSlab);
        }
      if(!occluded)
        volumeWaterY = volHit.surfaceY;
      }
    }

  if(staticWaterY && volumeWaterY) {
    ret.wdepth = std::max(*staticWaterY, *volumeWaterY);
    ret.hasCol = true;
    } else if(staticWaterY) {
    ret.wdepth = *staticWaterY;
    ret.hasCol = true;
    } else if(volumeWaterY) {
    ret.wdepth = *volumeWaterY;
    ret.hasCol = true;
    }

  return ret;
  }

DynamicWorld::RayCamResult DynamicWorld::cameraRay(const Tempest::Vec3& from, const Tempest::Vec3& to) const {
  std::vector<CollisionWorld::QueryResult> hits;
  world->rayCast(from,to,waterMask,false,&hits);
  RayCamResult ret;
  ret.waterCol = int(hits.size());
  // The camera toggles submersion on odd crossings. The same sea level can
  // have several faces on a patch edge or where it meets the authored coast.
  if(bodies->ocean && hits.size()>1) {
    const auto* sea=bodies->ocean->surface.body.get();
    for(size_t i=0;i<hits.size();) {
      bool ocean=hits[i].body==sea;
      size_t end=i+1;
      while(end<hits.size() && std::abs(hits[end].point.y-hits[i].point.y)<3.f) {
        ocean|=hits[end].body==sea;
        ++end;
        }
      if(ocean)
        ret.waterCol-=int(end-i-1);
      i=end;
      }
    }
  return ret;
  }

DynamicWorld::RayLandResult DynamicWorld::ray(const Tempest::Vec3& from, const Tempest::Vec3& to, QuerySite site) const {
  return toResult(world->rayCast(from,to,visualMask,false,nullptr,nullptr,nullptr,site), to);
  }

DynamicWorld::RayLandResult DynamicWorld::rayStatic(const Tempest::Vec3& from, const Tempest::Vec3& to, QuerySite site) const {
  constexpr uint32_t staticMask = (1u << C_Landscape) | (1u << C_Object);
  const auto hit = world->rayCast(from,to,staticMask,false,nullptr,nullptr,nullptr,site);
  auto ret = toResult(hit, to);
  if(hit.hasHit)
    ret.n = hit.normal;
  return ret;
  }

DynamicWorld::RayLandResult DynamicWorld::rayClothCamera(const Tempest::Vec3& from,const Tempest::Vec3& to,
                                                       std::string_view ownVisual,const Tempest::Vec3* bounds,
                                                       size_t& selfHits,std::string* blockedLabel) const {
  std::vector<const CollisionWorld::CollisionBody*> excluded;
  const auto inside=[&](const Tempest::Vec3& point) {
    return point.x>=bounds[0].x-25.f && point.x<=bounds[1].x+25.f &&
           point.y>=bounds[0].y-25.f && point.y<=bounds[1].y+25.f &&
           point.z>=bounds[0].z-25.f && point.z<=bounds[1].z+25.f;
    };
  for(;;) {
    const auto hit=world->rayCast(from,to,visualMask,false,nullptr,&excluded);
    if(blockedLabel)*blockedLabel=hit.body?hit.body->label():"";
    if(!hit.hasHit || !hit.body || hit.body->category()!=C_Object || ownVisual.empty() ||
       hit.body->label()!=ownVisual || !inside(hit.point) || excluded.size()>=8)
      return toResult(hit,to);
    JPH::Vec3 low,high;hit.body->getAabb(low,high);
    const auto minimum=CollisionWorld::toCentimeters(low),maximum=CollisionWorld::toCentimeters(high);
    if(maximum.x<bounds[0].x-25.f || minimum.x>bounds[1].x+25.f ||
       maximum.y<bounds[0].y-25.f || minimum.y>bounds[1].y+25.f ||
       maximum.z<bounds[0].z-25.f || minimum.z>bounds[1].z+25.f)
      return toResult(hit,to);
    // Repeat the whole segment with only this exact native body excluded. A
    // wall behind or intersecting its hull must still reject the camera.
    excluded.push_back(hit.body);++selfHits;
    }
  }

DynamicWorld::RayQueryResult DynamicWorld::rayNpc(const Tempest::Vec3& from, const Tempest::Vec3& to, const Npc* except) const {
  RayQueryResult r;
  static_cast<RayLandResult&>(r) = ray(from,to);
  if(auto ptr = npcList->rayTest(from, (r.hasCol ? r.v : to), 1, except)) {
    r.npcHit = ptr->toNpc();
    r.hasCol = true;
    }
  return r;
  }

DynamicWorld::RayQueryResult DynamicWorld::rayArrow(const Tempest::Vec3& from, const Tempest::Vec3& to,
                                                    const std::function<bool(Npc&,const Tempest::Vec3&,const Tempest::Vec3&,float&)>& hit) const {
  RayQueryResult r;
  static_cast<RayLandResult&>(r) = ray(from,to);
  const Tempest::Vec3 end = r.hasCol ? r.v : to;
  npcList->rayTestAll(from,end,0,[&](Npc& npc, float& t) { return hit(npc,from,end,t); },[&](Npc& npc, float t) {
    r.npcHit = &npc;
    r.hasCol = true;
    r.v      = from + Tempest::Vec3::normalize(end-from)*t;
    return true;
    });
  return r;
  }

float DynamicWorld::soundOclusion(const Tempest::Vec3& from, const Tempest::Vec3& to) const {
  // Do not hear through unloaded buildings. Looping sounds retry next tick.
  if(!terrainReady(from,to))
    return 1.f;
  float hits[16];
  const size_t count = world->rayCastFractions(from,to,visualMask | waterMask,true,hits);
  if(count<2)
    return 0;
  if(count>=std::size(hits))
    return 1;

  const float tlen = CollisionWorld::toMeters((from-to).length());
  float tr = 1.f;
  for(size_t i=1; i<count; i+=2)
    tr *= std::exp(-(hits[i]-hits[i-1])*tlen/3.5f);
  return std::clamp(1.f-tr, 0.f, 1.f);
  }

float DynamicWorld::soundOclusion(const Tempest::Vec3& from, const Tempest::Vec3& to, OcclusionCache& cache) const {
  // Not an answer about the world: ask again once the terrain is there.
  if(!terrainReady(from,to))
    return 1.f;
  constexpr float move = OcclusionMoveCm*OcclusionMoveCm;
  const uint64_t landscape = world->landscapeStaticEpoch(), occluders = world->occluderEpoch();
  if(cache.landscape==landscape && cache.occluders==occluders &&
     (cache.from-from).quadLength()<=move && (cache.to-to).quadLength()<=move &&
     !world->overlapsMovedLandscape(from,to,cache.moves))
    return cache.value;
  cache = {from,to,landscape,occluders,world->landscapeMoves(),soundOclusion(from,to)};
  return cache.value;
  }

DynamicWorld::NpcItem DynamicWorld::addGhostObj(const Skeleton* src,bool logical) {
  Tempest::Vec3 min={-35.f,0.f,-35.f}, max={35.f,180.f,35.f};
  if(src != nullptr) {
    min = src->bboxCol[0];
    max = src->bboxCol[1];

    min.y += src->rootTr.y;
    max.y += src->rootTr.y;
    }
  auto obj = npcList->create(min,max,logical);
  return NpcItem(this,obj);
  }

DynamicWorld::Item DynamicWorld::addStaticObj(const PhysicMeshShape* shape, const Tempest::Matrix4x4& m, std::string_view label,
                                              StaticShape* asset) {
  if(shape==nullptr)
    return Item();
  const auto native=shape->mesh.shape(splitStaticTriangles);
  if(native==nullptr)
    return Item();
  auto obj = std::make_unique<BodyData>();
  if(auto* terrain=world->terrainQueries(); terrain && terrain->objects()) {
    if(asset) asset->split=splitStaticTriangles;
    obj->placement=terrain->objects()->add(obj->body,native,shape->mesh,m,shape->friction(),false,label,shape->material,asset);
    return Item(this,obj.release());
    }
  obj->body = world->addCollisionBody(native,m,shape->friction(),C_Object,false,false,&shape->mesh);
  obj->body->setLabel(label);
  obj->body->setNoiseProfile(impactMaterial(shape->material),shape->material,"vob");
  return Item(this,obj.release());
  }

DynamicWorld::Item DynamicWorld::addMovableObj(const PhysicMeshShape* shape, const Tempest::Matrix4x4& m, std::string_view label) {
  if(shape==nullptr)
    return Item();
  const auto native=shape->mesh.shape();
  if(native==nullptr)
    return Item();
  auto obj = std::make_unique<BodyData>();
  if(auto* terrain=world->terrainQueries(); terrain && terrain->objects()) {
    obj->placement=terrain->objects()->add(obj->body,native,shape->mesh,m,shape->friction(),true,label,shape->material);
    return Item(this,obj.release());
    }
  obj->body = world->addCollisionBody(native,m,shape->friction(),C_Object,true,false,&shape->mesh);
  obj->body->setLabel(label);
  obj->body->setNoiseProfile(impactMaterial(shape->material),shape->material,"vob");
  return Item(this,obj.release());
  }

DynamicWorld::Item DynamicWorld::addDynamicObj(const Tempest::Matrix4x4& pos, const Bounds& b, asset::MaterialGroup mat) {
  auto extent = CollisionWorld::toMeters(b.bbox[1]-b.bbox[0]);
  const auto* m=pos.data();
  const double volumeScale=std::abs(double(m[0])*(double(m[5])*m[10]-double(m[9])*m[6])-
                                    double(m[4])*(double(m[1])*m[10]-double(m[9])*m[2])+
                                    double(m[8])*(double(m[1])*m[6]-double(m[5])*m[2]));
  // Use the visual bounds' volume, before the minimum collision proxy padding.
  const float mass = float(materialDensity(mat)*double(extent.GetX())*extent.GetY()*extent.GetZ()*volumeScale);
  const auto halfExtent = JPH::Vec3::sMax(extent*0.5f,JPH::Vec3::sReplicate(0.15f));
  const auto center=CollisionWorld::toMeters((b.bbox[0]+b.bbox[1])*.5f);
  JPH::ShapeRefC shape = new JPH::RotatedTranslatedShape(center,JPH::Quat::sIdentity(),new JPH::BoxShape(halfExtent));
  auto obj = std::make_unique<BodyData>();
  obj->body = world->addDynamicBody(shape,pos,materialFriction(mat),mass,C_Item,false,stream!=nullptr);
  // Collision padding keeps small items easy to touch. Water displaces the
  // actual visual envelope so padding cannot make a metal sword float.
  // The native COM is already at the visual bounds' centre; the unpadded
  // box shares that centre while the body's transform keeps the visual pivot.
  const auto waterHalfExtent=JPH::Vec3::sMax(extent*.5f,JPH::Vec3::sReplicate(.0005f));
  obj->body->setBuoyancyShape(new JPH::BoxShape(waterHalfExtent,0.f));
  obj->body->setNoiseProfile(impactMaterial(mat),mat,"item");
  if(stream) stream->changed(*obj);
  return Item(this,obj.release());
  }

void DynamicWorld::cycleBodyIds(size_t count) {
  world->cycleBodyIds(count);
  }

DynamicWorld::Item DynamicWorld::addDynamicObj(const Tempest::Matrix4x4& pos, const Bounds& bounds,
                                               asset::MaterialGroup mat, const ProtoMesh* proto,
                                               std::string_view visual, bool hulls) {
  if(!hulls || proto==nullptr)
    return addDynamicObj(pos,bounds,mat);
  const auto& hull=itemHullShape(*proto,visual);
  if(hull.shape==nullptr)
    return addDynamicObj(pos,bounds,mat);
  const float mass=std::max(.05f,float(materialDensity(mat)*hull.volume*volumeScale(pos)));
  auto obj=std::make_unique<BodyData>();
  obj->body=world->addDynamicBody(hull.shape,pos,materialFriction(mat),mass,C_Item,false,stream!=nullptr);
  // Express the original envelope in the inflated body's COM frame. Inflation
  // may shift the centroid of an asymmetric mesh, but must not move its water shape.
  obj->body->setBuoyancyShape(new JPH::OffsetCenterOfMassShape(hull.originalShape,
    hull.shape->GetCenterOfMass()-hull.originalShape->GetCenterOfMass()));
  // Dynamic bodies already use LinearCast, including the smallest items.
  obj->body->setNoiseProfile(impactMaterial(mat),mat,"item");
  if(stream) stream->changed(*obj);
  return Item(this,obj.release());
  }

void DynamicWorld::setBuoyancyEnabled(bool enabled) {
  world->setBuoyancyEnabled(enabled);
  }

float DynamicWorld::waveHeight(Tempest::Vec3 pos) const {
  const auto* streams=world->waterfall();
  float wave=streams ? streams->height(pos) : 0.f;
  if(liveWater) {
    const auto near=liveWater->at(pos.x,pos.z);
    if(near && near->covers(pos.y-near->calm))
      wave+=near->wave;
    }
  return wave;
  }

bool DynamicWorld::waveSurface(Tempest::Vec3 pos,float& level) const {
  const auto* streams=world->waterfall();
  if(!streams || !streams->nearPool(pos))
    return false;
  const auto water=waterRay(pos,150.f);
  if(!water.hasCol || std::abs(water.wdepth-pos.y)>150.f)
    return false;
  level=water.wdepth+streams->height({pos.x,water.wdepth,pos.z});
  return true;
  }

void DynamicWorld::setWaterMap(std::shared_ptr<const WaterMap> map, std::shared_ptr<LiveWater> live) {
  waterMap   = std::move(map);
  liveWater  = std::move(live);
  world->setRivers(liveWater ? waterMap : nullptr,liveWater);
  }

void DynamicWorld::setOcean(std::span<const OceanPatch> patches) {
  if(patches.empty())
    return;
  auto ocean=std::make_unique<WorldBodies::Ocean>();
  for(const auto& p:patches) {
    const auto lo=ChunkId::fromPosition(p.x0,p.z0);
    const auto hi=ChunkId::fromPosition(p.x1,p.z1);
    for(int32_t x=lo.x;x<=hi.x;++x)
      for(int32_t z=lo.z;z<=hi.z;++z)
        ocean->cells.emplace(x,z);
    ocean->top=std::max(ocean->top,p.y);
    }

  const auto install=[&](WorldBodies::Ocean::Sheet& sheet,bool wet) {
    std::vector<uint32_t> indices;
    indices.reserve(patches.size()*(wet ? 12 : 6));
    sheet.vertices.reserve(patches.size()*4);
    for(const auto& p:patches) {
      const auto v=uint32_t(sheet.vertices.size());
      const float y=wet ? p.y : p.y-OceanPatch::Depth;
      sheet.vertices.push_back(CollisionWorld::toMeters({p.x0,y,p.z0}));
      sheet.vertices.push_back(CollisionWorld::toMeters({p.x1,y,p.z0}));
      sheet.vertices.push_back(CollisionWorld::toMeters({p.x1,y,p.z1}));
      sheet.vertices.push_back(CollisionWorld::toMeters({p.x0,y,p.z1}));
      // addIndex reverses winding. The bed faces up, the water must
      // also answer upward swimming rays and camera rays from below.
      indices.insert(indices.end(),{v,v+1,v+2,v,v+2,v+3});
      if(wet)
        indices.insert(indices.end(),{v,v+2,v+1,v,v+3,v+2});
      }
    const auto material=wet ? asset::MaterialGroup::WATER : asset::MaterialGroup::EARTH;
    sheet.mesh.addIndex(indices,0,indices.size(),material);
    const auto shape=sheet.mesh.shape();
    if(!shape)
      throw std::runtime_error("Invalid ocean collision surface");
    sheet.body=world->addCollisionBody(shape,Tempest::Matrix4x4::mkIdentity(),wet ? 0.f : materialFriction(material),
                                      wet ? C_Water : C_Landscape,false,wet,&sheet.mesh);
    sheet.body->setLabel(wet ? "ocean" : "seabed");
    };
  install(ocean->surface,true);
  install(ocean->bed,false);
  bodies->ocean=std::move(ocean);
  }

void DynamicWorld::askWater(const Tempest::Vec3& pos) const {
  if(liveWater)
    liveWater->ask(pos.x,pos.z);
  }

uint32_t DynamicWorld::waterRevision(const Tempest::Vec3& pos) const {
  const uint32_t liveRev = liveWater ? liveWater->revision(pos.x,pos.z) : 0u;
  const uint64_t volRev  = waterVolumes_.revisionAt(pos);
  if(volRev == 0)
    return liveRev;
  uint64_t rev = uint64_t(liveRev);
  rev ^= volRev + 0x9e3779b97f4a7c15ull + (rev << 6) + (rev >> 2);
  uint32_t folded = uint32_t(rev ^ (rev >> 32));
  if(folded == 0)
    folded = 1u;
  return folded;
  }

std::vector<WaterImpact> DynamicWorld::takeWaterImpacts() {
  return world->takeWaterImpacts();
  }

void DynamicWorld::advanceWater(const Tempest::Vec3& camera, uint64_t tickCount, std::vector<LiveWater::Body>&& characters,
                                std::span<const WaterImpact> impacts) {
  if(!liveWater)
    return;
  constexpr float Heavy = 20.f; // kg m/s, less wakes nobody
  for(const auto& i : impacts)
    if(i.mass*i.speed.length()>Heavy)
      liveWater->splash(i.pos);
  world->displacedWater(camera,characters);
  liveWater->advance(camera,tickCount,std::move(characters));
  }

void DynamicWorld::setWaterVelocityField(std::shared_ptr<const WaterVelocityField> field) {
  world->setWaterVelocityField(std::move(field));
  }

WaterVelocityField::Sample DynamicWorld::waterVelocityAt(const Tempest::Vec3& posCm, float levelCm) const {
  return world->sampleWaterVelocity(posCm,levelCm);
  }

void DynamicWorld::setItemWakeEnabled(bool enabled) {
  world->setItemWakeEnabled(enabled);
  }

void DynamicWorld::setItemDeepestContactEnabled(bool enabled) {
  world->setItemDeepestContactEnabled(enabled);
  }

void DynamicWorld::setRagdollBirthGuardEnabled(bool enabled) {
  world->setRagdollBirthGuardEnabled(enabled);
  }

bool DynamicWorld::buoyancyEnabled() const {
  return world->buoyancyEnabled();
  }

void DynamicWorld::setPhysicsNoiseEnabled(bool enabled) {
  world->setPhysicsNoiseEnabled(enabled);
  }

bool DynamicWorld::physicsNoiseEnabled() const {
  return world->physicsNoiseEnabled();
  }

void DynamicWorld::setPhysicsNoiseCallback(std::function<void(const PhysicsNoise&)> callback) {
  world->setPhysicsNoiseCallback(std::move(callback));
  }

std::vector<DynamicWorld::WaterBodySnapshot> DynamicWorld::waterBodySnapshot() const {
  std::vector<WaterBodySnapshot> result;
  std::unordered_map<const CollisionWorld::CollisionBody*,std::pair<const BodyData*,size_t>> identity;
  for(const auto* obj:movableVobs->bodies) {
    if(obj==nullptr) continue;
    if(obj->body!=nullptr) identity.emplace(obj->body.get(),std::make_pair(obj,size_t(-1)));
    // A bond group reports its first piece.
    for(size_t i=0;i<obj->fragmentGroup.size();++i)
      if(const auto* body=obj->fragments[obj->fragmentGroup[i]].get(); body!=nullptr) identity.emplace(body,std::make_pair(obj,i));
    }
  for(const auto& native:world->waterBodySnapshot()) {
    WaterBodySnapshot entry;
    entry.id=native.nativeId;
    entry.ragdoll=native.ragdoll;
    entry.bone=native.bone;
    entry.targetFraction=native.targetFraction;
    entry.category=native.ragdoll!=nullptr ? C_Ragdoll : native.body->category();
    entry.visual=native.body!=nullptr ? native.body->label() : "ragdoll";
    if(native.ragdoll!=nullptr) {
      entry.parentId=reinterpret_cast<uintptr_t>(native.ragdoll);
      entry.piece=native.bone;
      }
    entry.transform=native.transform;
    entry.worldBounds[0]=native.worldBounds[0];
    entry.worldBounds[1]=native.worldBounds[1];
    entry.collisionBounds[0]=native.collisionBounds[0];
    entry.collisionBounds[1]=native.collisionBounds[1];
    if(native.body!=nullptr && native.body->ptrType()==P_Item)
      entry.item=static_cast<const ::Item*>(native.body->payload());
    entry.velocity=native.velocity;
    entry.mass=native.mass;
    entry.density=native.density;
    entry.waterY=native.waterY;
    entry.submergedFraction=native.submergedFraction;
    entry.sleeping=native.sleeping;
    entry.inWater=native.inWater;
    if(const auto found=identity.find(native.body);found!=identity.end()) {
      entry.zenId=found->second.first->pose->zenId;
      entry.parentId=reinterpret_cast<uintptr_t>(found->second.first);
      entry.piece=found->second.second;
      }
    result.push_back(std::move(entry));
    }
  return result;
  }

std::vector<DynamicWorld::RagdollSupport> DynamicWorld::ragdollSupports(const Ragdoll& ragdoll,float marginCm) const {
  std::vector<RagdollSupport> result;
  for(const auto& contact:world->ragdollContacts(ragdoll,marginCm)) {
    RagdollSupport entry;
    entry.bone=contact.bone;
    entry.partBodyId=contact.partBodyId;
    entry.supportBodyId=contact.supportBodyId;
    entry.category=contact.category;
    entry.sleeping=contact.sleeping;
    entry.depth=contact.depth;
    entry.axis=contact.axis;
    entry.point1=contact.point1;
    entry.point2=contact.point2;
    entry.visibleDistance=contact.sourceDistance;
    entry.visiblePoint=contact.sourcePoint;
    entry.sourceTriangle=contact.sourceTriangle;
    entry.kind=contact.category==C_Landscape ? "landscape" : "body";
    if(contact.body!=nullptr)
      entry.visual=contact.body->label();
    const auto queryPoint=CollisionWorld::toMeters(contact.point1);
    float closestSquared=std::numeric_limits<float>::infinity();
    const auto triangle=[&](const Tempest::Vec3 (&vertices)[3],const Tempest::Matrix4x4& matrix) {
      JPH::Vec3 points[3];
      for(size_t i=0;i<3;++i) {
        auto point=vertices[i];
        matrix.project(point);
        points[i]=CollisionWorld::toMeters(point)-queryPoint;
        }
      JPH::uint32 feature=0;
      const auto nearest=JPH::ClosestPoint::GetClosestPointOnTriangle(points[0],points[1],points[2],feature);
      const float distance=nearest.LengthSq();
      if(distance<closestSquared) {
        closestSquared=distance;
        entry.visiblePoint=CollisionWorld::toCentimeters(nearest+queryPoint);
        }
      };
    for(const auto* obj:movableVobs->bodies) {
      if(obj==nullptr) continue;
      size_t piece=size_t(-1);
      bool matches=obj->body.get()==contact.body;
      std::string kind=matches ? "hull" : "query";
      if(!matches)
        for(const auto& query:obj->query)
          matches|=query.get()==contact.body;
      if(!matches)
        for(size_t i=0;i<obj->fragmentGroup.size();++i)
          if(obj->fragments[obj->fragmentGroup[i]].get()==contact.body && contact.body!=nullptr) {
            matches=true;
            piece=i; // the first piece of its bond group
            kind="fragment";
            break;
            }
      if(!matches || contact.body==nullptr)
        continue;
      entry.parentId=reinterpret_cast<uintptr_t>(obj);
      entry.zenId=obj->pose->zenId;
      entry.visual=obj->visual;
      entry.kind=std::move(kind);
      entry.piece=piece;
      entry.broken=obj->pose->broken;
      entry.visible=piece!=size_t(-1) || !entry.broken;
      if(piece!=size_t(-1)) {
        const auto group=obj->fragmentGroup[piece];
        const auto matrix=obj->fragments[group]->matrix();
        for(size_t member=piece;member<obj->fragmentGroup.size();++member) {
          if(obj->fragmentGroup[member]!=group) continue;
          for(const auto& face:obj->movableShape->fracture->pieces[member].triangles) {
            const Tempest::Vec3 vertices[]={face.vertices[0].position,face.vertices[1].position,face.vertices[2].position};
            triangle(vertices,matrix);
            }
          }
        }
      else if(entry.visible) {
        for(const auto& part:obj->movableShape->parts) {
          auto matrix=obj->current;
          matrix.mul(part.local);
          for(size_t t=0;t<part.source->mesh.triangleCount();++t) {
            JPH::Vec3 points[3];
            if(!part.source->mesh.triangleVertices(uint32_t(t),points))
              continue;
            const Tempest::Vec3 vertices[]={CollisionWorld::toCentimeters(points[0]),
                                           CollisionWorld::toCentimeters(points[1]),
                                           CollisionWorld::toCentimeters(points[2])};
            triangle(vertices,matrix);
            }
          }
        }
      break;
      }
    if(std::isfinite(closestSquared))
      entry.visibleDistance=std::sqrt(closestSquared)*100.f;
    result.push_back(std::move(entry));
    }
  return result;
  }

void DynamicWorld::tick(uint64_t dt, bool deferCloth) {
  if(stream && stream->dirty) stream->refresh();
  if(auto* terrain=world->terrainQueries())
    terrain->servicePending();
  waterVolumes_.step(float(dt) * 0.001f);
  if(host!=nullptr) {
    world->setBodyImpactEnabled(Settings::physicsFlags().bodyImpactDamage);
    bodies->refreshWindSettings();
    clothWorld->setWind(WorldWind::sample(host->tickCount(),bodies->windPeriodMs,bodies->windEnabled));
    }
  npcList   ->tickAabbs();
  bulletList->tick(dt);
  if(itemTrace && itemTrace->enabled) itemTrace->sample(*world,true);
  world     ->tick(dt,deferCloth);
  if(itemTrace && itemTrace->enabled) itemTrace->sample(*world,false);
  {
    FrameProfile::Scope timing(FrameProfile::Zone::Destruction);
    if(world->activeRigidBodyCount()!=0) {
      world->visitActiveBodies([&](CollisionWorld::CollisionBody& body) {
        if(body.ptrType()==P_MovableVob && body.payload()!=nullptr) {
          auto* obj = static_cast<BodyData*>(body.payload());
          if(obj->movableOwner==movableVobs.get())
            movableVobs->track(*obj);
          }
        });
      }
    auto& tracked = movableVobs->tracked;
    if(!tracked.empty()) {
      if(tracked.size()>1) {
        std::sort(tracked.begin(),tracked.end(),[](const BodyData* a, const BodyData* b) {
          return a->movableOrderIndex < b->movableOrderIndex;
          });
        for(size_t k=0; k<tracked.size(); ++k)
          if(tracked[k]!=nullptr)
            tracked[k]->trackedSlot = uint32_t(k);
        }
      MovableVobs::SlotIterGuard trackedGuard(tracked,movableVobs->trackedIterDepth,
                                 movableVobs->trackedDirty,&BodyData::trackedSlot);
      for(size_t i=0; i<tracked.size(); ++i) {
        auto* obj = tracked[i];
        if(obj==nullptr)
          continue;
        if(movableVobs->enabled || obj->className=="fence" || obj->pose->broken) {
          if(obj->pendingBreak) breakMovableVob(*obj); else if(obj->pose->broken) breakRemnants(*obj);
          if(tracked[i]!=obj)
            continue;
          syncMovableVob(*obj);
          if(tracked[i]!=obj)
            continue;
          cleanupFragments(*obj);
          syncFragments(*obj);
          if(tracked[i]!=obj)
            continue;
          }
        if(!obj->pendingBreak && !obj->pose->broken && obj->wasSleeping && obj->fragments.empty())
          movableVobs->untrack(*obj);
        }
      }
    }
  // NPC walking runs before native body integration. Finish only the motion
  // of an already accepted moving support against the integrated world.
  // onMove may thaw a frozen entry, so collect pointers before updating them.
  if(host!=nullptr && !world->dynamicSupportCharacters().empty()) {
    auto& riders = npcList->riders;
    riders.clear();
    for(const auto* character:world->dynamicSupportCharacters())
      if(auto* body=static_cast<NpcBody*>(character->getUserPointer()); body!=nullptr)
        if(auto* npc=body->toNpc(); npc!=nullptr && !host->npcUsesSimplifiedMovement(*npc))
          riders.emplace_back(npcList->order(*body),npc);
    // Riders clip against each other, so they keep the order of the NPC lists.
    std::sort(riders.begin(),riders.end(),[](const auto& a,const auto& b) { return a.first<b.first; });
    for(const auto& rider:riders)
      host->finishNpcSupport(*rider.second,dt);
    }
  if(stream) stream->refresh();
  else if(!movableVobs->platforms.empty()) {
    {
      MovableVobs::SlotIterGuard looseGuard(movableVobs->loose,movableVobs->looseIterDepth,
                               movableVobs->looseDirty,&BodyData::looseSlot);
      for(size_t i=0;i<movableVobs->loose.size();++i)
        if(auto* body=movableVobs->loose[i]; body!=nullptr)
          updateSupport(*body);
    }
    {
      MovableVobs::SlotIterGuard bodiesGuard(movableVobs->bodies,movableVobs->bodiesIterDepth,
                                movableVobs->bodiesDirty,&BodyData::bodySlot);
      for(size_t i=0;i<movableVobs->bodies.size();++i)
        if(auto* body=movableVobs->bodies[i]; body!=nullptr)
          updateSupport(*body);
    }
    }
  }

std::unique_ptr<Ragdoll> DynamicWorld::createRagdoll(const Skeleton& skeleton, const HitZones& zones,
                                                   const Tempest::Matrix4x4* worldPose, size_t numBones,
                                                   const Tempest::Matrix4x4& objectMatrix,
                                                   const Tempest::Vec3& initialVelocity) {
  return world->createRagdoll(skeleton,zones,worldPose,numBones,objectMatrix,initialVelocity);
  }

std::unique_ptr<Ragdoll> DynamicWorld::createKinematicBody(const Skeleton& skeleton, const HitZones& zones,
                                                        const Tempest::Matrix4x4* worldPose, size_t numBones,
                                                        const Tempest::Matrix4x4& objectMatrix) {
  return world->createKinematicBody(skeleton,zones,worldPose,numBones,objectMatrix);
  }

DynamicWorld::PhysicsStats DynamicWorld::physicsStats() const {
  return {world->stepMilliseconds(),world->bodyCount(),world->rayCount()};
  }

uint64_t DynamicWorld::geometryEpoch() const {
  return world->geometryEpoch();
  }

uint64_t DynamicWorld::streamedGeometryEpoch() const {
  const auto* terrain=world->terrainQueries();
  return terrain && terrain->window() ? world->geometryEpoch() : 0;
  }

uint64_t DynamicWorld::landscapeStaticEpoch() const {
  return world->landscapeStaticEpoch();
  }

bool DynamicWorld::overlapsMovedLandscape(float x, float yTop, float yBot, float z) const {
  return world->overlapsMovedLandscape(x,yTop,yBot,z);
  }

void DynamicWorld::finishCloth() {
  if(world!=nullptr)
    world->finishCloth();
  }

uint64_t DynamicWorld::windPeriodMs() const {
  bodies->refreshWindSettings();
  return bodies->windPeriodMs;
  }

bool DynamicWorld::windEnabled() const {
  bodies->refreshWindSettings();
  return bodies->windEnabled;
  }

void DynamicWorld::setReadOnlyQueries(bool enabled, bool parallel) {
  world->setReadOnlyQueries(enabled,parallel);
  }

DynamicWorld::BodyDigest DynamicWorld::bodyDigest() const {
  auto native=world->bodyDigest();
  Sha256 owners;
  const auto u32=[&](uint32_t value) { owners.update(&value,sizeof(value)); };
  size_t movables=0;
  if(movableVobs!=nullptr)
    for(const auto* vob:movableVobs->bodies) {
      if(vob==nullptr) continue;
      ++movables;
      u32(vob->pose->zenId);
      u32(uint32_t(vob->visual.size()));
      owners.update(vob->visual.data(),vob->visual.size());
      u32(uint32_t(vob->pose->broken));
      u32(vob->body!=nullptr ? vob->body->nativeId() : uint32_t(-1));
      for(const auto& query:vob->query)
        u32(query->nativeId());
      }
  return {std::move(native.digest),owners.finish(),native.bodies,native.active,movables};
  }

DynamicWorld::StaticCollisionStats DynamicWorld::staticCollisionStats() const {
  const auto stats=world->staticCollisionStats();
  return {stats.mSizeBytes,stats.mNumTriangles};
  }

uint64_t DynamicWorld::simulationStep() const { return world->simulationStep(); }

bool DynamicWorld::startItemTrace(const ::Item& item) {
  auto trace=std::make_unique<ItemTrace>();
  trace->item=&item;
  trace->firstStep=trace->lastStep=world->simulationStep();
  if(!trace->sample(*world,false))return false;
  world->setItemTraceTarget(&item);
  itemTrace=std::move(trace);
  return true;
  }

std::vector<DynamicWorld::ItemTraceSample> DynamicWorld::takeItemTrace() {
  std::vector<ItemTraceSample> result;
  if(itemTrace)result.swap(itemTrace->samples);
  if(itemTrace && !itemTrace->enabled)itemTrace.reset();
  return result;
  }

void DynamicWorld::stopItemTrace() {
  if(itemTrace)itemTrace->enabled=false;
  world->setItemTraceTarget(nullptr);
  }

void DynamicWorld::configureMeleeBench(int substeps) { world->configureMeleeBench(substeps); }
void DynamicWorld::updateMeleeBlade(const Npc* owner,const Tempest::Matrix4x4& hand,float lengthCm) { world->updateMeleeBlade(owner,hand,lengthCm); }
void DynamicWorld::removeMeleeBlade(const Npc* owner) { world->removeMeleeBlade(owner); }
void DynamicWorld::updateShadowBody(Npc* owner,const std::vector<MeleeBodyCapsule>& capsules) { world->updateShadowBody(owner,capsules); }
void DynamicWorld::updateShadowBody(Npc* owner,const MeleeShadowBody& body,size_t* slotHint) { world->updateShadowBody(owner,body,slotHint); }
void DynamicWorld::boundShadowBody(MeleeShadowBody& body) { CollisionWorld::boundShadowBody(body); }
void DynamicWorld::removeShadowBody(const Npc* owner) { world->removeShadowBody(owner); }
bool DynamicWorld::shadowBody(const Npc* owner,MeleeShadowBody& out) const { return world->shadowBody(owner,out); }
void DynamicWorld::updateShadowBlade(const Npc* owner,uint64_t swingId,const std::vector<MeleeBladeSegment>& segments,
                                     uint64_t timeMs,double activeBeginMs,double activeEndMs,float walkableCos,
                                     Tempest::Vec3 forward, MeleeImpact::Weapon weapon) {
  world->updateShadowBlade(owner,swingId,segments,timeMs,activeBeginMs,activeEndMs,walkableCos,forward,weapon);
  }
std::vector<MeleeBladeContact> DynamicWorld::takeShadowBladeContacts(const Npc* owner) { return world->takeShadowBladeContacts(owner); }
void DynamicWorld::removeShadowBlade(const Npc* owner) { world->removeShadowBlade(owner); }
void DynamicWorld::flushShadowBlades() { world->flushShadowBlades(); }
float DynamicWorld::meleeBladeAdvance(const std::vector<MeleeBladeSegment>& blades, const std::vector<MeleeBodyCapsule>& target,
                                    const Tempest::Vec3& direction, float maxAdvanceCm) const {
  return world->meleeBladeAdvance(blades,target,direction,maxAdvanceCm);
  }
void DynamicWorld::accountMeleeReachTime(float milliseconds) { world->accountMeleeReachTime(milliseconds); }
void DynamicWorld::measureMeleeBench(std::string path) { world->measureMeleeBench(std::move(path)); }
void DynamicWorld::reportMeleeBench() { world->reportMeleeBench(); }

NavMesh::Geometry DynamicWorld::navigationGeometry() const {
  NavMesh::Geometry result;
  world->staticTriangles([&](const CollisionWorld::StaticTriangle& triangle) {
    auto& vertices = triangle.water ? result.waterVertices : result.vertices;
    auto& indices  = triangle.water ? result.waterTriangles : result.triangles;
    if(vertices.size()/3>size_t(std::numeric_limits<int>::max())-3)
      throw std::runtime_error("Static navigation geometry exceeds the index limit");
    const int first = int(vertices.size()/3);
    for(const auto& vertex:triangle.vertices) {
      vertices.push_back(vertex.x);
      vertices.push_back(vertex.y);
      vertices.push_back(vertex.z);
      }
    indices.push_back(first);
    indices.push_back(first+1);
    indices.push_back(first+2);
    });
  return result;
  }

void DynamicWorld::deleteObj(BulletBody* obj) {
  bulletList->del(obj);
  }

float DynamicWorld::materialFriction(asset::MaterialGroup mat) {
  // https://www.thoughtspike.com/friction-coefficients-for-bullet-physics/
  switch(mat) {
    case asset::MaterialGroup::UNDEFINED:
      return 0.5f;
    case asset::MaterialGroup::METAL:
      return 1.1f;
    case asset::MaterialGroup::STONE:
      return 0.65f;
    case asset::MaterialGroup::WOOD:
      return 0.4f;
    case asset::MaterialGroup::EARTH:
      return 0.4f;
    case asset::MaterialGroup::WATER:
      return 0.01f;
    case asset::MaterialGroup::SNOW:
      return 0.2f;
    case asset::MaterialGroup::NONE:
    case asset::MaterialGroup::CLAY:
      break;
    }
  return 0.75f;
  }

float DynamicWorld::materialDensity(asset::MaterialGroup mat) {
  switch (mat) {
    case asset::MaterialGroup::UNDEFINED:
    case asset::MaterialGroup::NONE:
    case asset::MaterialGroup::CLAY:
      return 2000.0f;
    case asset::MaterialGroup::METAL:
      return 7800.f;
    case asset::MaterialGroup::STONE:
      return 2200.f;
    case asset::MaterialGroup::WOOD:
      return 700.f;
    case asset::MaterialGroup::EARTH:
      return 1500.f;
    case asset::MaterialGroup::WATER:
      return 1000.f;
    case asset::MaterialGroup::SNOW:
      return 1000.f;
    }
  return 2000.f;
  }

float DynamicWorld::rayBox(const Tempest::Vec3& orig, const Tempest::Vec3& dir, const float TMax,
                           const Tempest::Matrix4x4& obj, const Tempest::Vec3& min, const Tempest::Vec3& max,
                           const float padd) {
  using namespace Tempest;

  auto tmp = obj;
  tmp.inverse();

  auto tOri = orig;
  auto tDir = dir;
  auto zero = 0.f;
  tmp.project(tOri);
  tmp.project(tDir.x, tDir.y, tDir.z, zero);

  float tHit = rayBox(tOri, Vec3(tDir.x, tDir.y, tDir.z), TMax, min, max, padd);
  if(tHit==TMax)
    return TMax;

  //NOTE: worry about non-uniform scale matrix
  tDir *= tHit; zero = 0;
  tmp.project(tDir.x, tDir.y, tDir.z, zero);
  return tDir.length();
  }

float DynamicWorld::rayBox(const Tempest::Vec3& orig, const Tempest::Vec3& dir, const float TMax,
                           const Tempest::Vec3& boxMin, const Tempest::Vec3& boxMax,
                           const float padd) {
  using namespace Tempest;

  Vec3  invDir = Vec3(1.f/dir.x, 1.f/dir.y, 1.f/dir.z);

  Vec3  tMin  = (boxMin - orig)*invDir;
  Vec3  tMax  = (boxMax - orig)*invDir;
  Vec3  t1    = Vec3{std::min(tMin.x, tMax.x), std::min(tMin.y, tMax.y), std::min(tMin.z, tMax.z)};
  Vec3  t2    = Vec3{std::max(tMin.x, tMax.x), std::max(tMin.y, tMax.y), std::max(tMin.z, tMax.z)};

  float tNear = std::max(0.f,  std::max(t1.x, std::max(t1.y, t1.z)));
  float tFar  = std::min(TMax, std::min(t2.x, std::min(t2.y, t2.z)));

  return tNear > tFar ? TMax : std::max(0.f, tNear-padd);
  }

std::string_view DynamicWorld::validateSectorName(std::string_view name) const {
  if(const auto* terrain=world->terrainQueries())
    return terrain->validateSectorName(name);
  return statics->land->validateSectorName(name);
  }

void DynamicWorld::setNpcReplaySeq(uint32_t seq) {
  npcList->replaySeq = seq;
  }

float DynamicWorld::npcMaxRadiusXZ() const {
  return npcList->maxRXZ;
  }

// Startup floor replay: NPC created after the replayed one did not exist yet at its insertion.
bool DynamicWorld::NpcBodyList::hiddenByReplay(const NpcBody& b) const {
  auto* npc = b.toNpc();
  return npc!=nullptr && wrld.host->npcCreationSeq(*npc)>replaySeq;
  }

bool DynamicWorld::NpcBodyList::hasCollision(const NpcBody& a, const NpcBody& b, Tempest::Vec3& normal, float& colDepth) const {
    if(a.walk || b.walk)
      return false; // Confirmed graph movement is excluded by graphPair below.
    const auto graphPair = [&] {
      return (a.toNpc()!=nullptr && wrld.host->npcUsesSimplifiedMovement(*a.toNpc())) ||
             (b.toNpc()!=nullptr && wrld.host->npcUsesSimplifiedMovement(*b.toNpc()));
      };
    const auto separated = [&] {
      const float objMaxRXZ = a.maxRXZ + b.maxRXZ;
      const float objMaxRY  = a.maxRY  + b.maxRY;
      return (Tempest::Vec2(a.pos.x,a.pos.z)-Tempest::Vec2(b.pos.x,b.pos.z)).quadLength() > objMaxRXZ*objMaxRXZ ||
             std::abs(a.pos.y-b.pos.y) > objMaxRY || &a==&b;
      };
    // Most pairs in the active body list are far apart. Reject them before asking the game about locomotion.
    if(npcPairBoundsFirst ? (separated() || graphPair()) : (graphPair() || separated()))
      return false;

    const float acos = std::cos(a.angle), asin = std::sin(a.angle);
    const float bcos = std::cos(b.angle), bsin = std::sin(b.angle);

    const auto  apos = a.pos + a.offsetCenter(acos, asin);
    const auto  bpos = b.pos + b.offsetCenter(bcos, bsin);
    const auto  dir  = bpos - apos;

    auto dlen = dir.length();
    auto ndir = dlen==0 ? Tempest::Vec3(1,0,0) : Tempest::Vec3::normalize(dir);
    const float rA = a.ellipsoidRadius( ndir, acos, asin);
    const float rB = b.ellipsoidRadius(-ndir, bcos, bsin);

    if(dlen < rA + rB) {
      float depth = (rA + rB - dlen)*0.5f;
      colDepth = std::max(colDepth, depth);
      normal -= ndir*depth;
      return true;
      }
    return false;
    }

bool DynamicWorld::hasCollision(const NpcItem& it, CollisionTest& out, bool worldEmpty) {
  bool ret = false;

  out.normal = Tempest::Vec3();
  if(npcList->hasCollision(it,out.normal,out.npc,out.npcCol)){
    ret = true;
    }
  CollisionWorld::CapsuleContact contact;
  if(out.trackBodyImpact) {
    contact=[&](CollisionWorld::CollisionBody* body,const Tempest::Vec3& normal,const Tempest::Vec3& point,
                const Tempest::Vec3& nativeVelocity) {
      auto velocity=nativeVelocity;
      if(body!=nullptr && body->ptrType()==P_MovableVob && body->payload()!=nullptr) {
        const auto* movable=static_cast<const BodyData*>(body->payload());
        if(movable->body!=nullptr)
          velocity=movable->body->velocity()+Tempest::Vec3::crossProduct(movable->body->angularVelocity(),
                                                                       point-movable->body->centerOfMass());
        }
      out.bodyImpactSpeed=std::max(out.bodyImpactSpeed,
          -Tempest::Vec3::dotProduct(out.bodyImpactVelocity-velocity*.001f,normal));
      };
    }
  if(!worldEmpty && it.obj->shape!=nullptr && world->hasCollision(it.obj->shape.GetPtr(),it.obj->centerPosition(),out.normal,out.vob,contact)) {
    out.landCol = true;
    ret = true;
    }

  if(!ret)
    return false;
  out.normal = Tempest::Vec3::normalize(out.normal);
  return true;
  }

uint32_t DynamicWorld::Item::nativeId() const {
  return obj!=nullptr && obj->body!=nullptr ? obj->body->nativeId() : uint32_t(-1);
  }

DynamicWorldTypes::Item::~Item() {
  delete obj;
  }

void DynamicWorld::Item::setObjMatrix(const Tempest::Matrix4x4& m) {
  if(obj==nullptr)
    return;
  if(obj->platform) owner->movePlatform(*obj,m);
  if(obj->placement)
    return obj->placement->move(m);
  if(obj->movableShape!=nullptr) {
    obj->origin = m;
    owner->rebuildMovableVob(*obj);
    }
  else if(obj->body!=nullptr) {
    if(obj->body->support()) obj->body->setSupport({});
    obj->supportChecked=false;
    obj->body->setObjMatrix(m);
    if(owner->stream) owner->stream->changed(*obj);
    }
  }

void DynamicWorld::Item::setAttachmentMatrix(const Tempest::Matrix4x4& m) {
  if(obj==nullptr || obj->movableShape==nullptr || (obj->body!=nullptr && obj->body->mass()>0.f) || obj->pose->broken)
    return;
  obj->current = m;
  obj->pose->transform = m;
  if(obj->body!=nullptr)
    obj->body->setObjMatrix(m);
  for(size_t i=0;i<obj->query.size();++i) {
    auto matrix = m;
    matrix.mul(obj->movableShape->parts[i].local);
    obj->query[i]->setObjMatrix(matrix);
    }
  if(owner->stream) owner->stream->changed(*obj);
  }

void DynamicWorld::Item::setItem(::Item* it) {
  assert(obj->body->category()==DynamicWorld::C_Item);
  obj->body->setPayload(it,DynamicWorld::P_Item);
  if(it!=nullptr) {
    const auto material=owner->host->itemMaterial(*it);
    const auto surface=material==MAT_WOOD ? asset::MaterialGroup::WOOD :
                       material==MAT_METAL ? asset::MaterialGroup::METAL : asset::MaterialGroup::STONE;
    obj->body->setNoiseProfile(material,surface,owner->host->itemVisual(*it));
    obj->body->setLabel(owner->host->itemVisual(*it));
    }
  }

void DynamicWorld::Item::setInteractive(Interactive* it) {
  if(!obj)
    return;
  if(obj->placement)
    return obj->placement->setPayload(it,DynamicWorld::P_Interactive);
  assert(obj->body->category()==DynamicWorld::C_Object);
  obj->body->setPayload(it,DynamicWorld::P_Interactive);
  }

void DynamicWorld::Item::setPayloadPtr(void* ptr) {
  if(obj && obj->placement)
    return obj->placement->setPayload(ptr,DynamicWorld::P_Editor);
  if(obj!=nullptr && obj->body!=nullptr)
    obj->body->setPayload(ptr,DynamicWorld::P_Editor);
  if(obj!=nullptr)
    for(auto& query:obj->query)
      query->setPayload(ptr,DynamicWorld::P_Editor);
  }

Tempest::Matrix4x4 DynamicWorld::Item::matrix() const {
  if(obj && obj->placement)
    return obj->placement->matrix();
  return obj!=nullptr && obj->body!=nullptr ? obj->body->matrix() : Tempest::Matrix4x4::mkIdentity();
  }

Tempest::Vec3 DynamicWorld::Item::position() const {
  if(obj && obj->placement) {
    const auto& m=obj->placement->matrix();
    return {m.at(3,0),m.at(3,1),m.at(3,2)};
    }
  return obj!=nullptr && obj->body!=nullptr ? obj->body->position() : Tempest::Vec3();
  }

void DynamicWorld::Item::restorePhysics(const Tempest::Matrix4x4& matrix, bool sleeping,
                                      const Tempest::Vec3& velocity, const Tempest::Vec3& angular) {
  if(obj==nullptr || obj->body==nullptr) return;
  if(obj->body->support()) obj->body->setSupport({});
  obj->supportChecked=false;
  obj->body->restoreTransform(matrix,sleeping);
  // A nonfinite restore recovered to rest; do not overwrite its zero velocity.
  if(!sleeping && std::isfinite(matrix.at(3,0)) && std::isfinite(matrix.at(3,1)) && std::isfinite(matrix.at(3,2)))
    obj->body->setVelocity(velocity,angular);
  if(owner->stream) owner->stream->changed(*obj);
  }

float DynamicWorld::Item::mass() const {
  return obj!=nullptr && obj->body!=nullptr ? obj->body->mass() : 0.f;
  }

Tempest::Vec3 DynamicWorld::Item::velocity() const {
  return obj!=nullptr && obj->body!=nullptr ? obj->body->velocity() : Tempest::Vec3{};
  }

Tempest::Vec3 DynamicWorld::Item::angularVelocity() const {
  return obj!=nullptr && obj->body!=nullptr ? obj->body->angularVelocity() : Tempest::Vec3{};
  }

bool DynamicWorld::Item::isSleeping() const {
  return obj==nullptr || obj->body==nullptr || obj->body->isSleeping();
  }

void DynamicWorld::Item::retainForItemWake() {
  if(obj!=nullptr && obj->body!=nullptr)
    obj->body->retainForItemWake();
  }

bool DynamicWorld::Item::touchedByNpc() const {
  return obj!=nullptr && obj->body!=nullptr && obj->body->touchedByNpc();
  }

CollisionWorld::CollisionBody::History DynamicWorld::Item::history() const {
  return obj && obj->body ? obj->body->history() : CollisionWorld::CollisionBody::History{};
  }

void DynamicWorld::Item::restoreHistory(const CollisionWorld::CollisionBody::History& state) {
  if(obj && obj->body) {
    obj->body->restoreHistory(state);
    owner->restoreSupport(*obj);
    }
  }

bool DynamicWorld::Item::addImpulse(const Tempest::Vec3& impulseNs, Npc* culprit) {
  if(obj==nullptr || obj->body==nullptr || !obj->body->addImpulse(impulseNs,culprit)) return false;
  if(obj->movableShape!=nullptr) owner->damageMovableVob(*obj,impulseNs.length(),obj->body->centerOfMass(),FractureHit::Impact,{},impulseNs);
  return true;
  }

std::shared_ptr<const FractureMesh> DynamicWorld::Item::fractureMesh() const {
  return obj!=nullptr && obj->movableShape!=nullptr ? obj->movableShape->fracture : nullptr;
  }

bool DynamicWorld::Item::isBroken() const {
  return obj!=nullptr && obj->pose->broken;
  }

void DynamicWorld::Item::setFractureCallback(std::function<void(bool,const std::vector<Tempest::Matrix4x4>&)> callback) {
  if(obj==nullptr) return;
  obj->fractureCallback=std::move(callback);
  if(obj->pose->broken) {
    obj->fragmentsWereSleeping=false;
    owner->syncFragments(*obj);
    }
  else if(obj->fractureCallback) obj->fractureCallback(false,{});
  }

void DynamicWorld::Item::setTransformCallback(std::function<void(const Tempest::Matrix4x4&)> callback) {
  if(obj==nullptr)
    return;
  obj->transformCallback = std::move(callback);
  if(obj->transformCallback && obj->movableShape!=nullptr)
    obj->transformCallback(obj->current);
  }
