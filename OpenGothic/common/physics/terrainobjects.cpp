#include "terrainobjects.h"
#include "physicmeshshape.h"
#include "componentqueue.h"

#include "dynamicworld_internal.h"
#include "loadprobe.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_set>

int32_t TerrainObjects::cell(double cm) {
  const auto coordinate=std::floor(cm/CellSize);
  if(!(coordinate>=INT32_MIN && coordinate<=INT32_MAX))
    throw std::invalid_argument("invalid streamed object bounds");
  return int32_t(coordinate);
  }

namespace {
template<class Fn>
void visitCells(ChunkId lo,ChunkId hi,Fn visit) {
  for(int64_t x=lo.x;x<=hi.x;++x)
    for(int64_t z=lo.z;z<=hi.z;++z)
      visit(std::pair{int32_t(x),int32_t(z)});
  }
}

TerrainObjects::~TerrainObjects() {
  for(auto* entry:entries)
    entry->index=nullptr;
  }

TerrainObjects::Entry::Entry(TerrainObjects& index,std::unique_ptr<Body>& body,JPH::ShapeRefC shape,
                             const PhysicVbo& mesh,float friction,bool kinematic,std::string_view label,
                             asset::MaterialGroup material,StaticShape* source)
  :index(&index),body(body),id(index.nextId++),shape(source ? JPH::ShapeRefC{} : std::move(shape)),
   mesh(source ? nullptr : &mesh),source(source),
   friction(friction),kinematic(kinematic),label(label),material(material) {
  index.entries.insert(this);
  }

TerrainObjects::Entry::~Entry() {
  if(index) {
    index->unlink(*this);
    index->startup.erase(this);
    index->entries.erase(this);
    }
  }

std::unique_ptr<TerrainObjects::Entry> TerrainObjects::add(std::unique_ptr<Body>& body,JPH::ShapeRefC shape,
                                                          const PhysicVbo& mesh,const Tempest::Matrix4x4& transform,
                                                          float friction,bool kinematic,std::string_view label,
                                                          asset::MaterialGroup material,StaticShape* source) {
  auto entry=std::unique_ptr<Entry>(new Entry(*this,body,std::move(shape),mesh,friction,kinematic,label,material,source));
  entry->move(transform);
  return entry;
  }

void TerrainObjects::unlink(Entry& entry) {
  if(!entry.indexed)
    return;
  visitCells(entry.lo,entry.hi,[&](auto key) {
    const auto it=cells.find(key);
    if(it!=cells.end() && std::erase(it->second,&entry) && it->second.empty())
      cells.erase(it);
    });
  entry.indexed=false;
  }

void TerrainObjects::Entry::setPayload(void* value,int type) {
  payload=value;
  payloadType=type;
  if(index)
    if(auto it=index->startup.find(this);it!=index->startup.end())
      it->second.body->setPayload(value,type);
  if(body)
    body->setPayload(value,type);
  }

void TerrainObjects::Entry::create(std::vector<JPH::BodyID>* batch) {
  const auto* triangles=source ? &source->get(label).mesh : mesh;
  const auto native=source ? triangles->shape(source->split) : shape;
  if(!native) throw std::runtime_error("missing collision shape "+label);
  if(batch) {
    body.reset(new Body(index->world,native,DynamicWorld::C_Object));
    body->mesh=triangles;
    index->world.createBody(*body,pose,friction,kinematic,false,0.f,false,false,false);
    batch->push_back(body->id);
    }
  else
    body=index->world.addCollisionBody(native,pose,friction,DynamicWorld::C_Object,kinematic,false,triangles);
  if(source) body->meshOwner=source->resident;
  body->setLabel(label);
  body->setNoiseProfile(DynamicWorldInternal::impactMaterial(material),material,"vob");
  if(payloadType)
    body->setPayload(payload,payloadType);
  }

void TerrainObjects::Entry::move(const Tempest::Matrix4x4& transform) {
  const auto bounds=transformed(transform).GetWorldSpaceBounds();
  const ChunkId first{cell(bounds.mMin.GetX()*100.),cell(bounds.mMin.GetZ()*100.)};
  const ChunkId last{cell(bounds.mMax.GetX()*100.),cell(bounds.mMax.GetZ()*100.)};
  if(!indexed || first!=lo || last!=hi) {
    index->unlink(*this);
    lo=first;
    hi=last;
    indexed=true;
    visitCells(lo,hi,[&](auto key) { index->cells[key].push_back(this); });
    }
  if(!index->installed) index->startup.erase(this);
  minY=bounds.mMin.GetY();
  maxY=bounds.mMax.GetY();
  pose=transform;
  // Never drop a platform merely because its origin or one corner left a cell.
  const bool wanted=index->installed && lo.x<=index->hi.x && lo.z<=index->hi.z &&
                    hi.x>=index->lo.x && hi.z>=index->lo.z;
  if(wanted==bool(body)) {
    if(body) body->setObjMatrix(pose);
    return;
    }
  auto change=[&] {
    if(wanted) create();
    else body.reset();
    };
  if(index->queue) index->queue->commitCollision(change);
  else change();
  }

std::vector<TerrainObjects::Preparation> TerrainObjects::prepare(ChunkId first,ChunkId last) const {
  std::vector<Preparation> result;
  std::unordered_set<StaticShape*> seen;
  visitChanges(cells,first,last,installed,lo,hi,[&](int32_t x,int32_t z,const auto& row) {
    for(const auto* entry:row) {
      auto* source=entry->source;
      if(!source || entry->body || x!=std::max(first.x,entry->lo.x) || z!=std::max(first.z,entry->lo.z)) continue;
      if(seen.insert(source).second)
        result.push_back({source,entry->label,source->split,source->resident});
      }
    });
  return result;
  }

void TerrainObjects::visitStartup(const JPH::AABox& bounds,const std::function<void(const Surface&)>& visit) {
  const ChunkId first{cell(bounds.mMin.GetX()*100.),cell(bounds.mMin.GetZ()*100.)};
  const ChunkId last{cell(bounds.mMax.GetX()*100.),cell(bounds.mMax.GetZ()*100.)};
  // Readers can run in parallel. Placement moves and publication are exclusive.
  std::lock_guard lock(startupMutex);
  visitChanges(cells,first,last,false,{},{},[&](int32_t x,int32_t z,const auto& row) {
    for(auto* entry:row) {
      if(x!=std::max(first.x,entry->lo.x) || z!=std::max(first.z,entry->lo.z))
        continue;
      if(bounds.mMax.GetY()<entry->minY || bounds.mMin.GetY()>entry->maxY)
        continue;
      auto it=startup.find(entry);
      if(it==startup.end())
        it=startup.emplace(entry,makeSurface(*entry)).first;
      if(bounds.Overlaps(it->second.shape.GetWorldSpaceBounds()))
        visit(it->second);
      }
    });
  }

void TerrainObjects::Preparation::build() {
  // Private triangles, ray metadata and native tree until the owner commits.
  StaticShape local;
  if(!local.get(name).mesh.shape(split))
    throw std::runtime_error("cannot prepare collision shape "+name);
  ready=std::move(local.resident);
  }

void TerrainObjects::Preparation::install() {
  if(!target->resident) target->resident=std::move(ready);
  }

void TerrainObjects::publish(ChunkId first,ChunkId last,const std::function<void()>& commit) {
  if(queue)
    queue->commitCollision([&]{ publishBatch(first,last,commit); });
  else
    publishBatch(first,last,commit);
  }

void TerrainObjects::publishBatch(ChunkId first,ChunkId last,const std::function<void()>& commit) {
  const auto started=LoadProbe::now();
  // Keep stable creation and removal order across the changed cells.
  std::vector<Entry*> entering,leaving;
  auto collect=[&](ChunkId a,ChunkId b,ChunkId skipLo,ChunkId skipHi,bool enteringWindow) {
    auto& out=enteringWindow ? entering : leaving;
    visitChanges(cells,a,b,installed,skipLo,skipHi,[&](int32_t x,int32_t z,const auto& row) {
      for(auto* entry:row) {
        // A wide placement may touch several changed cells. Only its first
        // overlap owns the transition, and a retained corner keeps it alive.
        if(x!=std::max(a.x,entry->lo.x) || z!=std::max(a.z,entry->lo.z))
          continue;
        if(enteringWindow ? !entry->body :
           entry->hi.x<first.x || entry->lo.x>last.x || entry->hi.z<first.z || entry->lo.z>last.z)
          out.push_back(entry);
        }
      });
    std::sort(out.begin(),out.end(),ById{});
    };
  collect(first,last,lo,hi,true);
  if(installed)
    collect(lo,hi,first,last,false);
  // Reserve both phases before committing. Retirement reuses the ID buffer.
  std::vector<Body*> retiring;
  retiring.reserve(leaving.size());
  for(auto* entry:leaving)
    if(entry->body)
      retiring.push_back(entry->body.get());
  std::vector<JPH::BodyID> ids;
  ids.reserve(std::max(entering.size(),retiring.size()));
  PublishStats stats{entering.size(),retiring.size()};
  stats.selectMs=LoadProbe::msSince(started);
  try {
    const auto selected=LoadProbe::now();
    for(auto* entry:entering)
      entry->create(&ids);
    stats.createMs=LoadProbe::msSince(selected);
    const auto created=LoadProbe::now();
    world.addPlacements(ids);
    for(auto* entry:entering)
      world.registerBody(*entry->body);
    stats.addMs=LoadProbe::msSince(created);
    const auto added=LoadProbe::now();
    commit();
    stats.commitMs=LoadProbe::msSince(added);
    }
  catch(...) {
    for(auto* entry:entering)
      entry->body.reset();
    throw;
    }
  const auto committed=LoadProbe::now();
  world.removePlacements(retiring,ids);
  for(auto* entry:leaving)
    entry->body.reset();
  lo=first;
  hi=last;
  if(!installed)
    decltype(startup){}.swap(startup);
  installed=true;
  stats.removeMs=LoadProbe::msSince(committed);
  publishStats=stats;
  }

void TerrainObjects::reset() {
  for(auto* entry:entries)
    entry->body.reset();
  installed=false;
  }

std::set<const TerrainObjects::Body*> TerrainObjects::exportShapes(
    const std::function<void(const JPH::TransformedShape&,uint8_t)>& visit,bool movers) const {
  std::set<const Body*> skip;
  for(const auto* entry:entries) {
    if(entry->body)
      skip.insert(entry->body.get());
    if(!entry->kinematic || movers)
      visit(entry->transformed(entry->pose),entry->kinematic ? 4 : 2);
    }
  return skip;
  }
