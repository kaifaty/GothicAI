#include "terrainqueries.h"

#include "collisionworld_internal.h"
#include "gothicglb.h"
#include "resources.h"
#include "settings.h"
#include "worldchunkcookedsource.h"
#include "worldchunksruntime.h"
#include "worldcollisionbundle.h"
#include "worldcollisionmesh.h"

#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Tempest/Log>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <numeric>
#include <stdexcept>

namespace {
// A moving window has few active bodies compared with the resident world.
// Bound dispatch overhead once at setup, before any simulation or cloth jobs.
void configureWindowJobs(JPH::JobSystemThreadPool& jobs) {
  if(const auto* threads=std::getenv("JIVAT_PHYSICS_THREADS"); threads && *threads)
    return;
  constexpr int workers=4;
  if(jobs.GetMaxConcurrency()-1>workers)
    jobs.SetNumThreads(workers);
  }

JPH::TransformedShape detached(const JPH::Shape* shape) {
  return {shape->GetCenterOfMass(),JPH::Quat::sIdentity(),shape,JPH::BodyID()};
  }

std::vector<uint32_t> allBlocks(const CollisionPages& pages) {
  std::vector<uint32_t> ids(pages.blocks().size());
  std::iota(ids.begin(),ids.end(),0u);
  return ids;
  }
}

TerrainQueries::TerrainQueries(CollisionWorld& owner,std::shared_ptr<const CollisionPages> source,bool split,
                               StaticCollision::Cache cache)
  :owner(owner),pages(std::move(source)),cache(std::move(cache)),split(split) {
  for(const auto& m:pages->sectorMaterials())
    if(!m.disable_collision && m.group!=asset::MaterialGroup::WATER && !m.name.empty())
      sectors.insert(m.name);
  }

std::unique_ptr<DynamicWorld> TerrainQueries::createBench(PhysicsHost& host,const ChunkTable& chunks,bool clothBundle,
                                                          const asset::WorldMesh& cloth,const char* cell,std::string& probeInput) {
  const auto* set=chunks.source ? chunks.source->cooked().cookedSet() : nullptr;
  if(!Resources::isHeadless() || !set || !clothBundle || !collisionMeshEnabled())
    throw std::runtime_error("terrain query bench requires a headless, cooked D4 world");
  const std::string_view value(cell);
  const auto end=cell+value.size();
  ChunkId center;
  const auto x=std::from_chars(cell,end,center.x);
  if(x.ec!=std::errc{} || x.ptr==end || *x.ptr!=',')
    throw std::runtime_error("expected JIVAT_TERRAIN_QUERY_CELL=x,z");
  const auto z=std::from_chars(x.ptr+1,end,center.z);
  if(z.ec!=std::errc{} || z.ptr!=end || center.x==INT32_MIN || center.x==INT32_MAX ||
     center.z==INT32_MIN || center.z==INT32_MAX)
    throw std::runtime_error("expected JIVAT_TERRAIN_QUERY_CELL=x,z");
  std::vector<ChunkId> active;
  for(int dx=-1;dx<=1;++dx)
    for(int dz=-1;dz<=1;++dz)
      active.push_back({center.x+dx,center.z+dz});
  auto pages=std::make_shared<CollisionPages>(CollisionPages::open(*set));
  const auto count=pages->select(active).size();
  if(count==0)
    throw std::runtime_error("terrain query bench has no active geometry");
  auto cache=StaticCollision::gameCache(host,Settings::getI("GAME","static_collision_split")!=0);
  probeInput=" input=terrain-pages active_blocks="+std::to_string(count)+
             " total_blocks="+std::to_string(pages->blocks().size());
  auto result=create(&host,std::move(pages),active,&cloth,std::move(cache));
  result->collision().terrainQueries()->benchCenter=center;
  return result;
  }

void TerrainQueries::startGame(DynamicWorld& scene,const ChunkTable& chunks,bool clothBundle,bool required,std::string& probeInput,
                               const ChunkTable* neighbour,Tempest::Vec3 shift,const ChunkTable* second,Tempest::Vec3 secondShift) {
  // Two collision cooks can share a chunk index but use different geometry.
  // Check before changing any ownership in the resident world, also on cache hits.
  const auto open=[](const ChunkTable& table,bool cloth) {
    const auto* set=table.source ? table.source->cooked().cookedSet() : nullptr;
    if(!set || !cloth || !collisionMeshEnabled())
      throw std::runtime_error("physics streaming needs cooked D4 collision and cloth");
    const auto path=set->index.parent_path()/wcol::FileName;
    const auto bytes=gothicglb::readFile(path);
    checkCollisionBundle(CollisionBundle::open(bytes,path.string()),*set);
    const auto source=sha256Bytes(bytes);
    auto result=CollisionPages::open(*set,&source);
    if(result.blocks().empty())
      throw std::runtime_error("empty collision page catalogue");
    return result;
    };
  std::shared_ptr<CollisionPages> pages;
  try {
    pages=std::make_shared<CollisionPages>(open(chunks,clothBundle));
    const auto attach=[&](const ChunkTable* table,Tempest::Vec3 offset) {
      if(table)
        pages->attach(open(*table,table->source && table->source->catalogue()),{offset.x,offset.y,offset.z});
      };
    attach(neighbour,shift);
    attach(second,secondShift);
    }
  catch(const std::runtime_error& error) {
    if(required || neighbour || second)
      throw;
    Tempest::Log::i("[physics-stream] keeping resident collision: ",error.what());
    probeInput+=" physics_streaming=0";
    return;
    }
  const auto count=pages->blocks().size();
  auto& world=scene.collision();
  auto& q=world.terrain;
  q.reset(new TerrainQueries(world,pages,scene.staticCollisionSplit(),{}));
  if(neighbour || second) {
    // The startup bodies only cover the primary region. Item recovery needs the lowest valley.
    const auto& box=pages->bounds();
    world.setBBox(JPH::Vec3::sMin(JPH::Vec3::sZero(),CollisionWorld::toMeters({box.min.x,box.min.y,box.min.z})),
                  CollisionWorld::toMeters({box.max.x,box.max.y,box.max.z}));
    }
  q->scene=&scene;
  q->bootstrap=true;
  // Sector names can be held by MoveAlgo across the first publication.
  for(auto& segment:scene.statics->land->segments)
    if(segment.sector)
      segment.sector=q->sectors.emplace(segment.sector).first->c_str();
  scene.enableStreaming();
  configureWindowJobs(world.impl->jobs);
  q->placements=std::make_unique<TerrainObjects>(world);
  // Index placements for support queries. Only the first terrain commit
  // establishes their residency.
  if(scene.originalClothMesh)
    scene.originalClothMesh->prepareTriangleData();
  const TerrainWindow::Limits budget{count,16ull*1024*1024};
  q->moving=std::make_unique<TerrainWindow>(*q,std::move(pages),budget,TerrainWindow::Read{},scene.originalClothMesh.get());
  probeInput+=" physics_streaming=1 blocks="+std::to_string(count);
  Tempest::Log::i("[physics-stream] catalogue blocks=",count," metadata_bytes=",q->pages->catalogueBytes());
  }

void TerrainQueries::finishBench() {
  if(moving)
    return;
  // Synchronous script, movement and placement queries cover the whole map.
  // The solver only needs intersecting leaves. Reuse them without requantizing
  // their vertices: CharacterVirtual reads the native shape directly.
  prepareAll();
  const auto* shape=ground.shape.mShape.GetPtr();
  if(!localLand || !shape || shape->GetSubType()!=JPH::EShapeSubType::StaticCompound)
    return;
  const auto& compound=static_cast<const JPH::StaticCompoundShape&>(*shape);
  const auto size=ChunkId::Size*.01f;
  const auto intersects=[size](float low,float high,int32_t cell) {
    return high>=(float(cell)-1)*size && low<=(float(cell)+2)*size;
    };
  JPH::StaticCompoundShapeSettings local;
  for(const auto& part:compound.GetSubShapes()) {
    const auto rot=part.GetRotation();
    const auto center=shape->GetCenterOfMass()+part.GetPositionCOM();
    const auto box=part.mShape->GetWorldSpaceBounds(JPH::Mat44::sRotationTranslation(rot,center),JPH::Vec3::sOne());
    if(intersects(box.mMin.GetX(),box.mMax.GetX(),benchCenter.x) &&
       intersects(box.mMin.GetZ(),box.mMax.GetZ(),benchCenter.z))
      local.AddShape(center-rot*part.mShape->GetCenterOfMass(),rot,part.mShape,part.mUserData);
    }
  if(local.mSubShapes.empty() || local.mSubShapes.size()==compound.GetNumSubShapes())
    throw std::runtime_error("terrain query bench requires a partial native landscape");
  const auto result=local.Create();
  if(result.HasError())
    throw std::runtime_error(result.GetError().c_str());
  localLand->setShape(result.Get());
  localLand->mesh=ground.body->mesh;
  Tempest::Log::i("terrain queries: active landscape leaves=",local.mSubShapes.size(),
                  " total=",compound.GetNumSubShapes()," prepared blocks=",loaded.size());
  }

std::unique_ptr<DynamicWorld> TerrainQueries::create(PhysicsHost* host,std::shared_ptr<const CollisionPages> pages,
                                                      std::span<const ChunkId> active,const asset::WorldMesh* cloth,
                                                      StaticCollision::Cache cache) {
  if(!pages)
    throw std::invalid_argument("missing collision catalogue");
  auto ids=pages->select(active);
  const bool split=!host || Settings::getI("GAME","static_collision_split")!=0;
  StaticCollision::Cache local{cache.root,CollisionCache::forPages(cache.key,pages->identity(),ids,split)};
  CollisionPages::Region region;
  auto result=std::make_unique<DynamicWorld>(host,[&]() -> const asset::WorldMesh& {
    region=pages->read(ids);
    return region.mesh;
    },cloth,&local);
  auto& world=*result->world;
  auto& q=world.terrain;
  q.reset(new TerrainQueries(world,std::move(pages),split,std::move(cache)));
  q->loaded=std::move(ids);
  for(auto* body:world.bodies) {
    if(body->mesh==result->statics->land.get())
      q->localLand=body;
    if(body->mesh==result->statics->water.get())
      q->localWater=body;
    }
  q->publish(*result->statics);
  const auto& box=q->pages->bounds();
  world.setBBox(JPH::Vec3::sMin(JPH::Vec3::sZero(),CollisionWorld::toMeters({box.min.x,box.min.y,box.min.z})),
                CollisionWorld::toMeters({box.max.x,box.max.y,box.max.z}));
  return result;
  }

std::unique_ptr<DynamicWorld> TerrainQueries::createMoving(std::shared_ptr<const CollisionPages> pages,
                                                          TerrainWindow::Limits limits,TerrainWindow::Read read,
                                                          const asset::WorldMesh* cloth,PhysicsHost* host) {
  auto result=create(host,pages,{},cloth);
  result->enableStreaming();
  configureWindowJobs(result->collision().impl->jobs);
  auto& q=*result->collision().terrainQueries();
  q.scene=result.get();
  q.placements=std::make_unique<TerrainObjects>(q.owner);
  if(result->originalClothMesh)
    result->originalClothMesh->prepareTriangleData();
  q.moving=std::make_unique<TerrainWindow>(q,std::move(pages),limits,std::move(read),result->originalClothMesh.get());
  return result;
  }

void TerrainQueries::publishObjects(std::span<const TerrainRange> ranges,const std::function<void()>& commit) {
  if(moving && !bootstrap)
    scene->prepareProjectilesForTerrainChange();
  placements->publish(ranges,[&] { scene->publishDynamics(ranges,commit); });
  if(bootstrap && moving)
    releaseStartup();
  }

TerrainWindow& DynamicWorld::terrainWindow() {
  auto* q=world->terrainQueries();
  if(!q || !q->window())
    throw std::logic_error("world has no moving terrain");
  return *q->window();
  }

bool TerrainQueries::publishingAllowed() const {
  return !owner.impl->readOnlyQueries;
  }

void TerrainQueries::replaceSurfaces(JPH::ShapeRefC land,const PhysicVbo* mesh,JPH::ShapeRefC water,const PhysicVbo* wet,
                                      const PhysicVbo* cloth) {
  // Allocate missing bodies first. A failed allocation drops the new bodies
  // without touching the old surface or the live query bindings.
  std::unique_ptr<Body> newLand,newWater;
  if(land && !streamedLand) {
    newLand=owner.addChunkedLandscape(land,*mesh,DynamicWorld::materialFriction(asset::MaterialGroup::NONE));
    newLand->setLabel("landscape");
    }
  if(water && !streamedWater) {
    newWater=owner.addCollisionBody(water,Tempest::Matrix4x4::mkIdentity(),0,DynamicWorld::C_Water,false,true,wet);
    newWater->setLabel("water");
    }
  const auto* previous=fallback;
  fallback=cloth;
  try { syncCloth(); }
  catch(...) {
    fallback=previous;
    throw;
    }
  if(land && streamedLand) {
    streamedLand->setShape(land);
    streamedLand->mesh=mesh;
    }
  else
    streamedLand=std::move(newLand);
  if(water && streamedWater) {
    streamedWater->setShape(water);
    streamedWater->mesh=wet;
    }
  else
    streamedWater=std::move(newWater);
  localLand=streamedLand.get();
  localWater=streamedWater.get();
  }

void TerrainQueries::syncCloth() {
  if(scene->clothEnabled() || !fallback || fallback->isEmpty()) {
    streamedCloth.reset();
    return;
    }
  if(!streamedCloth) {
    streamedCloth=owner.addCollisionBody(fallback->shape(),Tempest::Matrix4x4::mkIdentity(),
                                         DynamicWorld::materialFriction(asset::MaterialGroup::NONE),
                                         DynamicWorld::C_Landscape,false,false,fallback);
    streamedCloth->setLabel("cloth-fallback");
    }
  else if(streamedCloth->mesh!=fallback) {
    streamedCloth->setShape(fallback->shape());
    streamedCloth->mesh=fallback;
    }
  }

void TerrainQueries::refreshObstacles(bool reset) {
  if(reset) {
    scene->resetDynamics();
    scene->clearElemental();
    }
  else
    scene->refreshTerrainObstacles();
  }

bool DynamicWorld::terrainReady(const Tempest::Vec3& a,const Tempest::Vec3& b,float margin) const {
  const auto* query=world->terrainQueries();
  return !query || query->ready(a,b,margin);
  }

bool TerrainQueries::ready(const Tempest::Vec3& a,const Tempest::Vec3& b,float margin) const {
  if(bootstrap || (!moving && complete()))
    return true;
  if(moving) {
    const ChunkId lo{TerrainObjects::cell(std::min(a.x,b.x)-margin),TerrainObjects::cell(std::min(a.z,b.z)-margin)};
    const ChunkId hi{TerrainObjects::cell(std::max(a.x,b.x)+margin),TerrainObjects::cell(std::max(a.z,b.z)+margin)};
    return moving->coversObjects(lo,hi);
    }
  const auto coord=[](double v) {
    const auto cell=std::floor(v/ChunkId::Size);
    if(!(cell>=INT32_MIN && cell<=INT32_MAX))
      throw std::invalid_argument("invalid terrain query bounds");
    return int32_t(cell);
    };
  const ChunkId lo{coord(std::min(a.x,b.x)-margin),coord(std::min(a.z,b.z)-margin)};
  const ChunkId hi{coord(std::max(a.x,b.x)+margin),coord(std::max(a.z,b.z)+margin)};
  const auto ids=pages->select(lo,hi);
  if(std::includes(loaded.begin(),loaded.end(),ids.begin(),ids.end()))
    return true;
  std::lock_guard lock(requests);
  std::set_difference(ids.begin(),ids.end(),loaded.begin(),loaded.end(),std::inserter(missing,missing.end()));
  return false;
  }

void TerrainQueries::requireReady(const Tempest::Vec3& a,const Tempest::Vec3& b,float margin,PhysicsDemand::Site site) const {
  if(ready(a,b,margin))
    return;
  const std::string_view path=site.file_name();
  const auto file=path.substr(path.find_last_of("/\\")+1);
  throw std::runtime_error("synchronous terrain query outside prepared coverage at XZ " +
                           std::to_string(a.x) + "," + std::to_string(a.z) + " to " +
                           std::to_string(b.x) + "," + std::to_string(b.z) + " at " +
                           std::string(file) + ":" + std::to_string(site.line()));
  }

void TerrainQueries::requestBounds(const Body& body,float margin) const {
  JPH::Vec3 lo,hi;
  body.getAabb(lo,hi);
  ready(CollisionWorld::toCentimeters(lo),CollisionWorld::toCentimeters(hi),margin);
  }

std::unique_ptr<StaticCollision> TerrainQueries::build(const std::vector<uint32_t>& ids) const {
  StaticCollision::Cache selected{cache.root,CollisionCache::forPages(cache.key,pages->identity(),ids,split)};
  CollisionPages::Region region;
  return std::make_unique<StaticCollision>([&]() -> const asset::WorldMesh& {
    region=ids.size()==pages->blocks().size() ? pages->readAll() : pages->read(ids);
    return region.mesh;
    },selected,split);
  }

std::vector<uint32_t> TerrainQueries::pending() const {
  std::vector<uint32_t> ids;
  std::lock_guard lock(requests);
  if(!missing.empty())
    std::set_union(loaded.begin(),loaded.end(),missing.begin(),missing.end(),std::back_inserter(ids));
  return ids;
  }

void TerrainQueries::preparePending() {
  if(bootstrap)
    return;
  if(moving)
    throw std::logic_error("moving terrain requires a window update");
  if(job.valid())
    throw std::logic_error("terrain preparation during a running query batch");
  auto ids=pending();
  if(!ids.empty()) {
    auto next=build(ids);
    install(std::move(ids),std::move(next));
    }
  }

void TerrainQueries::prepareAll() {
  if(bootstrap)
    return;
  if(moving)
    throw std::logic_error("cannot retain full geometry in a moving window");
  if(job.valid())
    throw std::logic_error("terrain preparation during a running query batch");
  if(!complete()) {
    auto ids=allBlocks(*pages);
    auto next=build(ids);
    install(std::move(ids),std::move(next));
    }
  }

void TerrainQueries::servicePending() {
  if(moving)
    return;
  if(job.valid()) {
    if(job.wait_for(std::chrono::seconds(0))!=std::future_status::ready)
      return;
    auto next=job.get();
    install(std::move(inFlight),std::move(next));
    }
  if(complete())
    return;
  inFlight=pending();
  if(!inFlight.empty())
    job=std::async(std::launch::async,[this] { return build(inFlight); });
  }

void TerrainQueries::install(std::vector<uint32_t> ids,std::unique_ptr<StaticCollision> next) {
  publish(*next);
  prepared=std::move(next);
  loaded=std::move(ids);
  std::lock_guard lock(requests);
  std::erase_if(missing,[&](uint32_t id) { return std::binary_search(loaded.begin(),loaded.end(),id); });
  owner.impl->bumpLandscapeStaticEpoch();
  owner.impl->bumpCharacterStaticEpoch();
  owner.bumpGeometryEpoch();
  }

void TerrainQueries::publish(const StaticCollision& view) {
  // Both portal strings in MoveAlgo survive replacement of the query mesh.
  for(auto& segment:view.land->segments)
    if(segment.sector)
      segment.sector=sectors.emplace(segment.sector).first->c_str();
  const auto make=[&](JPH::ShapeRefC shape,const PhysicVbo* mesh,int category) {
    Surface s;
    if(shape) {
      // Logical identity for material, support and exclusion tests only. Never
      // allocate a BodyID or add this descriptor to the physics system.
      s.body.reset(new Body(owner,shape,category));
      s.body->mesh=mesh;
      s.body->setLabel(category==DynamicWorld::C_Landscape ? "landscape" : "water");
      s.shape=detached(shape);
      }
    return s;
    };
  auto landSurface=make(view.landShape,view.land.get(),DynamicWorld::C_Landscape);
  auto waterSurface=make(view.waterShape,view.water.get(),DynamicWorld::C_Water);
  ground=std::move(landSurface);
  liquid=std::move(waterSurface);
  }

std::string_view TerrainQueries::validateSectorName(std::string_view name) const {
  const auto it=sectors.find(name);
  return it==sectors.end() ? std::string_view{} : std::string_view(*it);
  }

bool TerrainQueries::local(const Body* body) const {
  return body!=nullptr && (body==localLand || body==localWater || body==streamedCloth.get());
  }

uint32_t TerrainQueries::sourceTriangle(const Body* body,uint32_t localFace) const {
  return moving && body && (body==localLand || body==localWater) ?
         moving->sourceTriangle(localFace,body==localWater) : localFace;
  }

void TerrainQueries::exclude(JPH::IgnoreMultipleBodiesFilter& filter) const {
  if(moving)
    return; // the solver and all local queries share the installed body
  if(localLand)
    filter.IgnoreBody(localLand->id);
  if(localWater)
    filter.IgnoreBody(localWater->id);
  }

void TerrainQueries::exportShapes(const std::function<void(const JPH::TransformedShape&,uint8_t)>& visit) const {
  // Preserve native BVH enumeration and the resident land/water/object order.
  // This is an explicit export, never a gameplay query or a navmesh build.
  if(!moving && complete()) {
    if(ground.body) visit(ground.shape,1);
    if(liquid.body) visit(liquid.shape,3);
    return;
    }
  const auto full=build(allBlocks(*pages));
  if(full->landShape) visit(detached(full->landShape),1);
  if(full->waterShape) visit(detached(full->waterShape),3);
  if(scene && !scene->clothEnabled() && scene->originalClothMesh && !scene->originalClothMesh->isEmpty())
    visit(detached(scene->originalClothMesh->shape()),1);
  }
