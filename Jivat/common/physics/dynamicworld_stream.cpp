#include "dynamicworld_internal.h"
#include "physicshost.h"
#include "terrainqueries.h"
#include "game/physicssave.h"

#include <algorithm>
#include <stdexcept>

namespace {
template<class Fn>
void visitBodies(auto& obj,Fn visit) {
  if(obj.body) visit(*obj.body);
  for(auto& part:obj.query) visit(*part);
  for(auto& part:obj.fragments)
    if(part) visit(*part);
  }

template<class Fn>
void visitCells(ChunkId lo,ChunkId hi,Fn visit) {
  for(int64_t x=lo.x;x<=hi.x;++x)
    for(int64_t z=lo.z;z<=hi.z;++z)
      visit(std::pair{int32_t(x),int32_t(z)});
  }

// A group spanning several ranges can touch a gap. Keep it in the boundary walk.
bool insideOneRange(std::span<const TerrainRange> ranges,ChunkId a,ChunkId b) {
  for(const auto& r:ranges)
    if(a.x>=r.lo.x && a.z>=r.lo.z && b.x<=r.hi.x && b.z<=r.hi.z)
      return true;
  return false;
  }
}

// Bind once, before publication. Test shapes without an authored or runtime
// entity use the insertion ordinal. Neither key depends on a Jolt body ID.
bool DynamicWorld::Stream::ByOrder::operator()(const Entry* a,const Entry* b) const {
  if(a->obj.key!=b->obj.key) return a->obj.key<b->obj.key;
  return a->order<b->order;
  }

void DynamicWorld::bindGroup(BodyData& obj,std::string key,bool platform) {
  if(obj.registry && obj.key==key && obj.platform==platform) return;
  auto& registry=platform ? movableVobs->platforms : movableVobs->entities;
  if(obj.registry || key.empty() || !registry.emplace(key,&obj).second)
    throw std::invalid_argument("duplicate or invalid physics entity: "+key);
  // A dropped item gets its world ID after the native handle is constructed.
  Stream::Entries::node_type node;
  if(obj.streamed) node=stream->active.extract(obj.streamed.get());
  obj.registry=movableVobs.get();
  obj.key=std::move(key);
  obj.platform=platform;
  if(node) stream->active.insert(std::move(node));
  if(!platform && !obj.movableOwner) movableVobs->insertLoose(obj);
  }

void DynamicWorld::Item::bindEntity(std::string key) {
  if(obj) owner->bindGroup(*obj,std::move(key),false);
  }

void DynamicWorld::Item::bindPlatform(std::string key,const Tempest::Matrix4x4& pose) {
  if(!obj) return;
  owner->bindGroup(*obj,std::move(key),true);
  obj->current=pose;
  }

namespace {
void visitLoads(auto& obj,auto visit) {
  if(obj.body && obj.body->mass()>0.f) visit(*obj.body);
  for(auto& fragment:obj.fragments)
    if(fragment) visit(*fragment);
  }
}

void DynamicWorld::restoreSupport(BodyData& obj) {
  bool attached=false;
  visitLoads(obj,[&](auto& body) {
    if(const auto* link=body.support()) {
      if(!movableVobs->platforms.contains(link->key))
        throw std::runtime_error("missing physics support: "+link->key);
      attached=true;
      }
    });
  if(attached) movableVobs->insertRider(obj);
  else movableVobs->eraseRider(obj);
  obj.supportChecked=attached;
  }

void DynamicWorld::updateSupport(BodyData& obj) {
  if(!obj.registry || movableVobs->platforms.empty()) return;
  bool asleep=true,attached=false;
  visitLoads(obj,[&](auto& body) {
    if(!body.resident()) {
      attached|=body.support()!=nullptr;
      return;
      }
    if(!body.isSleeping()) {
      asleep=false;
      if(body.support()) body.setSupport({});
      return;
      }
    if(!obj.supportChecked) {
      // Only a new sleeper needs a contact query. Resolve against the live
      // platform parts because terrain residency replaces their native handles.
      body.setSupport({});
      for(const auto& [key,platform]:movableVobs->platforms) {
        if(!platform->body || !body.restsOn(*platform->body)) continue;
        auto inv=platform->current;
        inv.inverse();
        body.setSupport({key,inv*body.matrix()});
        break;
        }
      }
    attached|=body.support()!=nullptr;
    });
  obj.supportChecked=asleep;
  if(attached) movableVobs->insertRider(obj);
  else movableVobs->eraseRider(obj);
  }

void DynamicWorld::movePlatform(BodyData& platform,const Tempest::Matrix4x4& pose) {
  if(PhysicsSave::sameTransform(platform.current,pose)) return;
  platform.current=pose;
  MovableVobs::SlotIterGuard ridersGuard(movableVobs->riders,movableVobs->ridersIterDepth,
                            movableVobs->ridersDirty,&BodyData::riderSlot);
  for(size_t i=0;i<movableVobs->riders.size();++i) {
    auto* obj=movableVobs->riders[i];
    if(obj==nullptr) continue;
    bool moved=false;
    auto stepBody=[&](auto& body) -> bool {
      auto* link=body.support();
      if(!link || link->key!=platform.key || !body.isSleeping()) return true;
      const auto matrix=pose*link->local;
      body.restoreTransform(matrix,true);
      if(host && body.ptrType()==P_Item && body.payload())
        host->setPhysicsMatrix(*static_cast<::Item*>(body.payload()),matrix);
      moved=true;
      return movableVobs->riders[i]==obj;
      };
    bool alive=true;
    if(obj->body && obj->body->mass()>0.f)
      alive=stepBody(*obj->body);
    if(alive) {
      for(size_t f=0;f<obj->fragments.size();++f) {
        if(auto& fragment=obj->fragments[f]; fragment) {
          if(!stepBody(*fragment)) {
            alive=false;
            break;
            }
          }
        }
      }
    if(!alive || !moved || movableVobs->riders[i]!=obj) continue;
    if(obj->movableOwner) {
      obj->wasSleeping=obj->fragmentsWereSleeping=false;
      if(obj->pose->broken) syncFragments(*obj);
      else syncMovableVob(*obj);
      }
    if(movableVobs->riders[i]!=obj) continue;
    if(stream) stream->changed(*obj);
    }
  }

void DynamicWorld::enableStreaming() {
  stream=std::make_unique<Stream>(*this);
  }

void DynamicWorld::prepareProjectilesForTerrainChange() {
  for(auto& shot:bulletList->body)
    if(shot.cb && !shot.worldStopped)
      shot.cb->beforeTerrainChange();
  }

void DynamicWorld::publishDynamics(std::span<const TerrainRange> ranges,const std::function<void()>& commit) {
  stream->publish(ranges,commit);
  }

void DynamicWorld::resetDynamics() {
  stream->reset();
  }

DynamicWorld::Stream::~Stream() {
  for(auto& [key,entries]:cells)
    for(auto* entry:entries)
      entry->owner=nullptr;
  }

DynamicWorld::Stream::Entry::~Entry() {
  if(!owner || !indexed) return;
  unlink();
  owner->active.erase(this);
  owner->dirty=true;
  }

void DynamicWorld::Stream::Entry::unlink() {
  if(!indexed) return;
  visitCells(lo,hi,[&](auto key) {
    auto it=owner->cells.find(key);
    if(it!=owner->cells.end() && std::erase(it->second,this) && it->second.empty())
      owner->cells.erase(it);
    });
  indexed=false;
  }

// One placement owns the hull, exact queries and every surviving bond group.
// Bounds include the contact margin so a stack straddling a seam stays together.
bool DynamicWorld::Stream::Entry::update() {
  JPH::AABox box;
  visitBodies(obj,[&](auto& body) {
    JPH::Vec3 min,max;
    body.getAabb(min,max);
    box.Encapsulate(min);
    box.Encapsulate(max);
    });
  if(!box.IsValid()) {
    unlink();
    return true;
    }
  box.ExpandBy(JPH::Vec3::sReplicate(.01f));
  if(indexed && bounds.mMin==box.mMin && bounds.mMax==box.mMax)
    return false;
  // Motion wholly inside the published area never changes its membership.
  const bool wasOutside=!indexed || !insideOneRange(owner->ranges,lo,hi);
  bounds=box;
  const auto cell=[](JPH::Vec3Arg p) {
    if(!(std::abs(p.GetX())<=1.e6f && std::abs(p.GetZ())<=1.e6f))
      throw std::invalid_argument("invalid streamed dynamic bounds");
    return ChunkId{TerrainObjects::cell(p.GetX()*100.),TerrainObjects::cell(p.GetZ()*100.)};
    };
  const auto first=cell(box.mMin),last=cell(box.mMax);
  if(!indexed || first!=lo || last!=hi) {
    unlink();
    lo=first;
    hi=last;
    indexed=true;
    visitCells(lo,hi,[&](auto key) { owner->cells[key].push_back(this); });
    }
  return wasOutside || !insideOneRange(owner->ranges,lo,hi);
  }

void DynamicWorld::Stream::Entry::suspend() {
  if(obj.movableOwner) obj.movableOwner->untrack(obj);
  visitBodies(obj,[](auto& body) { body.suspend(); });
  }

void DynamicWorld::Stream::Entry::resume() {
  visitBodies(obj,[](auto& body) { body.resume(); });
  refreshBounds=true;
  if(obj.movableOwner && (obj.pose->broken || obj.pendingBreak || (obj.body && !obj.body->isSleeping())))
    obj.movableOwner->track(obj);
  if(owner!=nullptr && obj.movableOwner!=nullptr && !obj.pose->broken && !obj.pendingBreak &&
     obj.body!=nullptr && obj.body->resident() && (obj.frostBrittle>0.f || obj.burnBreak)) {
    if(owner->scene.elemental==nullptr && obj.frostBrittle>0.f)
      owner->scene.elemental=std::make_unique<DynamicWorld::ElementalState>();
    if(owner->scene.elemental!=nullptr)
      owner->scene.elemental->activateProp(obj);
    }
  }

void DynamicWorld::Stream::changed(BodyData& obj) {
  if(!obj.streamed)
    obj.streamed.reset(new Entry{this,obj,nextOrder++,{},{},{}});
  auto& entry=*obj.streamed;
  entry.update();
  dirty=true;
  if(!entry.indexed) {
    active.erase(&entry);
    if(obj.movableOwner) obj.movableOwner->untrack(obj);
    return;
    }
  // The initial furniture and item census needs native hulls for pair
  // contacts and lowestPoint(). The first publish retires distant groups.
  const bool census=!installed && scene.collision().terrainQueries()->starting();
  if(census || (installed && TerrainRange::overlapsAny(ranges,entry.lo,entry.hi))) {
    if(obj.pose->broken)
      scene.cleanupFragments(obj);
    try {
      entry.resume();
      active.insert(&entry);
      }
    catch(...) {
      entry.suspend();
      active.erase(&entry);
      throw;
      }
    if(obj.pose->broken)
      scene.syncFragments(obj);
    }
  else {
    entry.suspend();
    active.erase(&entry);
    }
  }

// Called after impact delivery, fracture and rider motion. No pass over the
// distant world. Reindex moving groups even when the terrain window stands still.
void DynamicWorld::Stream::refresh() {
  if(!installed) return;
  for(auto* entry:active) {
    if(entry->refreshBounds) scene.updateSupport(entry->obj);
    if(!entry->refreshBounds)
      continue;
    dirty|=entry->update();
    // Sample the final pose once after a group falls asleep. MovableVobs
    // marks it again on wake. Loose items have no such tracking pass.
    entry->refreshBounds=!entry->obj.movableOwner || entry->obj.isTracked();
    }
  if(dirty)
    publish(ranges,[] {});
  }

void DynamicWorld::Stream::publish(std::span<const TerrainRange> next,const std::function<void()>& commit) {
  ranges.reserve(next.size());
  // Mark the connected component for this attempt. A failed commit leaves
  // active intact and a retry gets a fresh mark, including for edge groups.
  ++selection;
  Entries entering;
  std::vector<Entry*> edge;
  auto mark=[&](Entry* entry) {
    entry->selection=selection;
    if(!insideOneRange(next,entry->lo,entry->hi))
      edge.push_back(entry);
    };
  // Retained groups are already unique and ordered. Seed the boundary walk
  // from them too, even when their cells did not change.
  for(auto* entry:active)
    if(entry->indexed && TerrainRange::overlapsAny(next,entry->lo,entry->hi))
      mark(entry);
  std::span<const TerrainRange> skip;
  if(installed && !dirty)
    skip=ranges;
  TerrainObjects::visitChanges(cells,next,skip,[&](const TerrainRange&,int32_t,int32_t,const auto& row) {
    for(auto* entry:row)
      if(entry->selection!=selection) {
        mark(entry);
        entering.insert(entry);
        }
    });
  while(!edge.empty()) {
    auto* entry=edge.back();
    edge.pop_back();
    visitCells(entry->lo,entry->hi,[&](auto key) {
      for(auto* other:cells.at(key))
        if(other->selection!=selection && entry->bounds.Overlaps(other->bounds)) {
          mark(other);
          // A connected part outside both windows may already be resident.
          if(!active.count(other))
            entering.insert(other);
          }
      });
    }
  try {
    for(auto* entry:entering)
      entry->resume();
    commit();
    }
  catch(...) {
    for(auto* entry:entering)
      entry->suspend();
    throw;
    }
  for(auto it=active.begin();it!=active.end();) {
    if((*it)->selection==selection) {
      ++it;
      continue;
      }
    (*it)->suspend();
    it=active.erase(it);
    }
  // Retire expired debris before the first ray, without applying distance
  // culling against the observer of the preceding window.
  for(auto* entry:entering)
    if(entry->obj.pose->broken) {
      scene.cleanupFragments(entry->obj);
      scene.syncFragments(entry->obj);
      }
  active.merge(entering);
  if(next.data()!=ranges.data())
    ranges.assign(next.begin(),next.end());
  installed=true;
  dirty=false;
  }

void DynamicWorld::Stream::reset() {
  for(auto* entry:active)
    entry->suspend();
  active.clear();
  ranges.clear();
  installed=false;
  }
