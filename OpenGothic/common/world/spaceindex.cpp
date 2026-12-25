#include "spaceindex.h"

#include "world/objects/placedobject.h"

namespace {

inline float axisCoord(const Tempest::Vec3& pos, uint8_t axis) {
  switch(axis) {
    case 0: return pos.x;
    case 1: return pos.y;
    default: return pos.z;
    }
  }

} // namespace

size_t BaseSpaceIndex::hashPtr(const PlacedObject* p) noexcept {
  uint64_t x = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(p)) >> 3;
  x ^= x >> 30;
  x *= 0xbf58476d1ce4e5b9ull;
  x ^= x >> 27;
  x *= 0x94d049bb133111ebull;
  x ^= x >> 31;
  return static_cast<size_t>(x);
  }

BaseSpaceIndex::PtrSlot* BaseSpaceIndex::findPtrSlot(const PlacedObject* p) const noexcept {
  if(p==nullptr || p==ptrTombstoneKey() || !ptrTable || ptrTable->slots.empty())
    return nullptr;
  auto& slots = ptrTable->slots;
  const size_t mask = slots.size()-1u;
  size_t s = hashPtr(p)&mask;
  for(;;) {
    const PlacedObject* cur = slots[s].key;
    if(cur==p)
      return &slots[s];
    if(cur==nullptr)
      return nullptr;
    s = (s+1u)&mask;
    }
  }

void BaseSpaceIndex::rebuildPtrTable() const {
  if(arr.size()<=PtrTableSmallThreshold) {
    if(ptrTable) {
      ptrTable->slots.clear();
      ptrTable->live = 0;
      ptrTable->tombstones = 0;
      ptrTable->valid = false;
      }
    return;
    }
  if(!ptrTable)
    ptrTable = std::make_unique<PtrTable>();
  auto& tbl = *ptrTable;
  size_t cap = 128;
  while(cap*2u < arr.size()*3u)
    cap <<= 1;
  tbl.slots.assign(cap,PtrSlot{});
  tbl.live = 0;
  tbl.tombstones = 0;
  const size_t mask = cap-1u;
  for(size_t i=0; i<arr.size(); ++i) {
    const PlacedObject* p = arr[i];
    if(p==nullptr || p==ptrTombstoneKey())
      continue;
    size_t s = hashPtr(p)&mask;
    while(tbl.slots[s].key!=nullptr && tbl.slots[s].key!=p)
      s = (s+1u)&mask;
    if(tbl.slots[s].key==nullptr) {
      tbl.slots[s].key   = p;
      tbl.slots[s].slot  = uint32_t(i);
      tbl.slots[s].count = 1u;
      ++tbl.live;
      } else {
      ++tbl.slots[s].count;
      }
    }
  tbl.valid = true;
  }

void BaseSpaceIndex::clear() {
  arr.clear();
  index.clear();
  indexSplits.clear();
  dynamic.clear();
  if(ptrTable) {
    ptrTable->slots.clear();
    ptrTable->live = 0;
    ptrTable->tombstones = 0;
    ptrTable->valid = false;
    }
  tombstones = 0;
  dirty = false;
  ++ver;
  }

void BaseSpaceIndex::invalidate() {
  index.clear();
  indexSplits.clear();
  dynamic.clear();
  tombstones = 0;
  dirty = !arr.empty();
  ++ver;
  }

void BaseSpaceIndex::add(PlacedObject* v) {
  const size_t newIdx = arr.size();
  arr.push_back(v);
  if(ptrTable && ptrTable->valid && v!=nullptr && v!=ptrTombstoneKey()) {
    auto& tbl = *ptrTable;
    if((tbl.live+tbl.tombstones+1u)*3u > tbl.slots.size()*2u) {
      rebuildPtrTable();
      } else {
      const size_t mask = tbl.slots.size()-1u;
      size_t s = hashPtr(v)&mask;
      size_t firstTomb = size_t(-1);
      for(;;) {
        const PlacedObject* cur = tbl.slots[s].key;
        if(cur==v) {
          ++tbl.slots[s].count;
          break;
          }
        if(cur==nullptr) {
          const size_t dst = (firstTomb!=size_t(-1)) ? firstTomb : s;
          if(firstTomb!=size_t(-1))
            --tbl.tombstones;
          tbl.slots[dst].key   = v;
          tbl.slots[dst].slot  = uint32_t(newIdx);
          tbl.slots[dst].count = 1u;
          ++tbl.live;
          break;
          }
        if(cur==ptrTombstoneKey() && firstTomb==size_t(-1))
          firstTomb = s;
        s = (s+1u)&mask;
        }
      }
    }
  index.clear();
  indexSplits.clear();
  dynamic.clear();
  tombstones = 0;
  dirty = true;
  ++ver;
  }

void BaseSpaceIndex::del(PlacedObject* v) {
  if(v==nullptr || v==ptrTombstoneKey())
    return;

  bool found = false;
  if(ptrTable && ptrTable->valid && arr.size()>PtrTableSmallThreshold) {
    auto& tbl = *ptrTable;
    PtrSlot* entry = findPtrSlot(v);
    if(entry==nullptr)
      return;
    if(entry->count==1u && entry->slot<arr.size() && arr[entry->slot]==v) {
      const size_t i    = entry->slot;
      const size_t last = arr.size()-1u;
      entry->key   = ptrTombstoneKey();
      entry->slot  = 0;
      entry->count = 0;
      --tbl.live;
      ++tbl.tombstones;
      if(i!=last) {
        PlacedObject* moved = arr[last];
        arr[i] = moved;
        if(moved!=nullptr) {
          PtrSlot* movedEntry = findPtrSlot(moved);
          if(movedEntry!=nullptr && movedEntry->count==1u)
            movedEntry->slot = uint32_t(i);
          else
            tbl.valid = false;
          }
        }
      arr.pop_back();
      ++ver;
      found = true;
      if(arr.size()<=PtrTableSmallThreshold) {
        tbl.slots.clear();
        tbl.live = 0;
        tbl.tombstones = 0;
        tbl.valid = false;
        } else if(tbl.valid && tbl.tombstones*4u >= tbl.slots.size()) {
        rebuildPtrTable();
        }
      } else {
      for(size_t i=0; i<arr.size(); ++i) {
        if(arr[i]==v) {
          arr[i] = arr.back();
          arr.pop_back();
          ++ver;
          found = true;
          break;
          }
        }
      tbl.valid = false;
      if(arr.size()<=PtrTableSmallThreshold) {
        tbl.slots.clear();
        tbl.live = 0;
        tbl.tombstones = 0;
        }
      }
    } else {
    for(size_t i=0; i<arr.size(); ++i) {
      if(arr[i]==v) {
        arr[i] = arr.back();
        arr.pop_back();
        ++ver;
        found = true;
        break;
        }
      }
    if(found && ptrTable && ptrTable->valid) {
      ptrTable->slots.clear();
      ptrTable->live = 0;
      ptrTable->tombstones = 0;
      ptrTable->valid = false;
      }
    }
  if(!found)
    return;

  if(arr.empty()) {
    index.clear();
    indexSplits.clear();
    dynamic.clear();
    tombstones = 0;
    dirty = false;
    return;
    }

  if(dirty)
    return;

  for(size_t i=0; i<dynamic.size(); ++i) {
    if(dynamic[i]==v) {
      dynamic[i] = dynamic.back();
      dynamic.pop_back();
      return;
      }
    }

  size_t slot = findIndexSlot(0,index.size(),0,v,v->position());
  if(slot==size_t(-1)) {
    for(size_t i=0; i<index.size(); ++i) {
      if(index[i]==v) {
        slot = i;
        break;
        }
      }
    }
  if(slot==size_t(-1)) {
    index.clear();
    indexSplits.clear();
    dynamic.clear();
    tombstones = 0;
    dirty = true;
    return;
    }

  index[slot] = nullptr;
  ++tombstones;
  if(tombstones*TombstoneCompactionDivisor>=index.size()) {
    index.clear();
    indexSplits.clear();
    dynamic.clear();
    tombstones = 0;
    dirty = true;
    }
  }

bool BaseSpaceIndex::hasObject(const PlacedObject* v) const {
  if(v==nullptr || v==ptrTombstoneKey())
    return false;
  if(arr.size()<=PtrTableSmallThreshold) {
    for(size_t i=0;i<arr.size();++i)
      if(arr[i]==v)
        return true;
    return false;
    }
  if(!ptrTable || !ptrTable->valid)
    rebuildPtrTable();
  return findPtrSlot(v)!=nullptr;
  }

void BaseSpaceIndex::find(const Tempest::Vec3& p, float R, const void* ctx, void (*func)(const void*, PlacedObject*)) {
  if(dirty)
    buildIndex();
  for(auto& i:dynamic)
    (*func)(ctx,i);
  implFind(index.data(),indexSplits.data(),index.size(),0,p,R,ctx,func);
  }

void BaseSpaceIndex::findStatic(const Tempest::Vec3& p, float R, const void* ctx, void (*func)(const void*, PlacedObject*)) {
  if(dirty)
    buildIndex();
  implFind(index.data(),indexSplits.data(),index.size(),0,p,R,ctx,func);
  }

void BaseSpaceIndex::buildIndex() {
  if(buildProbe!=nullptr)
    ++buildProbe->rebuilds;
  dynamic.clear();
  std::vector<BuildEntry> entries;
  for(size_t i=0; i<arr.size(); ++i) {
    PlacedObject* const v = arr[i];
    if(v->isDynamic()) {
      dynamic.push_back(v);
      } else {
      if(entries.empty())
        entries.reserve(arr.size()-i);
      const Tempest::Vec3 pos = v->position();
      entries.push_back(BuildEntry{pos.x,pos.y,pos.z,v});
      }
    }
  const size_t cnt = entries.size();
  index.resize(cnt);
  indexSplits.resize(cnt);
  if(cnt>0) {
    buildEntriesImpl(entries.data(),indexSplits.data(),cnt,0);
    for(size_t i=0; i<cnt; ++i)
      index[i] = entries[i].vob;
    }
  tombstones = 0;
  dirty = false;
  }

void BaseSpaceIndex::buildEntriesImpl(BuildEntry* e, float* splits, size_t cnt, uint8_t depth) {
  if(cnt==0)
    return;
  depth = uint8_t(depth%3u);
  if(cnt==1) {
    switch(depth) {
      case 0:  splits[0] = e[0].x; break;
      case 1:  splits[0] = e[0].y; break;
      default: splits[0] = e[0].z; break;
      }
    return;
    }
  const size_t mid = cnt/2;
  switch(depth) {
    case 0:
      std::nth_element(e,e+mid,e+cnt,[](const BuildEntry& a, const BuildEntry& b){ return a.x < b.x; });
      splits[mid] = e[mid].x;
      break;
    case 1:
      std::nth_element(e,e+mid,e+cnt,[](const BuildEntry& a, const BuildEntry& b){ return a.y < b.y; });
      splits[mid] = e[mid].y;
      break;
    default:
      std::nth_element(e,e+mid,e+cnt,[](const BuildEntry& a, const BuildEntry& b){ return a.z < b.z; });
      splits[mid] = e[mid].z;
      break;
    }
  if(mid>0) {
    // [0..mid)
    buildEntriesImpl(e,splits,mid,uint8_t(depth+1u));
    }
  if(mid+1<cnt) {
    // (mid..cnt)
    buildEntriesImpl(e+mid+1,splits+mid+1,cnt-mid-1,uint8_t(depth+1u));
    }
  }

void BaseSpaceIndex::buildIndex(PlacedObject** v, size_t cnt, uint8_t depth) {
  buildIndexImpl(v,nullptr,cnt,depth);
  }

void BaseSpaceIndex::buildIndexImpl(PlacedObject** v, float* splits, size_t cnt, uint8_t depth) {
  if(cnt==0)
    return;
  depth = uint8_t(depth%3u);
  if(cnt==1) {
    if(splits!=nullptr)
      splits[0] = axisCoord(v[0]->position(),depth);
    return;
    }
  const size_t mid = cnt/2;
  partition(v,mid,cnt,depth);
  if(splits!=nullptr)
    splits[mid] = axisCoord(v[mid]->position(),depth);
  if(mid>0) {
    // [0..mid)
    buildIndexImpl(v,splits,mid,uint8_t(depth+1u));
    }
  if(mid+1<cnt) {
    // (mid..cnt)
    buildIndexImpl(v+mid+1,splits!=nullptr ? splits+mid+1 : nullptr,cnt-mid-1,uint8_t(depth+1u));
    }
  }

void BaseSpaceIndex::partition(PlacedObject** v, size_t mid, size_t cnt, uint8_t component) {
  switch(component) {
    case 0:
      std::nth_element(v,v+mid,v+cnt,[](const PlacedObject* a, const PlacedObject* b){ return a->position().x < b->position().x; });
      break;
    case 1:
      std::nth_element(v,v+mid,v+cnt,[](const PlacedObject* a, const PlacedObject* b){ return a->position().y < b->position().y; });
      break;
    case 2:
      std::nth_element(v,v+mid,v+cnt,[](const PlacedObject* a, const PlacedObject* b){ return a->position().z < b->position().z; });
      break;
    }
  }

size_t BaseSpaceIndex::findIndexSlot(size_t lo, size_t cnt, uint8_t depth,
                                     const PlacedObject* target, const Tempest::Vec3& targetPos) const {
  if(cnt==0)
    return size_t(-1);
  const size_t mid = cnt/2;
  const size_t idx = lo+mid;
  if(index[idx]==target)
    return idx;
  if(cnt==1)
    return size_t(-1);

  const uint8_t axis = uint8_t(depth%3u);
  const float splitCoord = (index[idx]!=nullptr)
                           ? axisCoord(index[idx]->position(),axis)
                           : indexSplits[idx];
  const float targetCoord = axisCoord(targetPos,axis);
  const uint8_t nextDepth = uint8_t(axis+1u);

  if(targetCoord<=splitCoord && mid>0) {
    const size_t found = findIndexSlot(lo,mid,nextDepth,target,targetPos);
    if(found!=size_t(-1))
      return found;
    }
  if(targetCoord>=splitCoord && mid+1<cnt) {
    const size_t found = findIndexSlot(idx+1,cnt-mid-1,nextDepth,target,targetPos);
    if(found!=size_t(-1))
      return found;
    }
  return size_t(-1);
  }

void BaseSpaceIndex::implFind(PlacedObject** v, size_t cnt, uint8_t depth,
                              const Tempest::Vec3& p, float R, const void* ctx, void (*func)(const void*, PlacedObject*)) {
  implFind(v,nullptr,cnt,depth,p,R,ctx,func);
  }

void BaseSpaceIndex::implFind(PlacedObject** v, const float* splits, size_t cnt, uint8_t depth,
                              const Tempest::Vec3& p, float R, const void* ctx, void (*func)(const void*, PlacedObject*)) {
  if(cnt==0)
    return;

  const size_t mid = cnt/2;
  const double qR  = double(R)+675.0;//v[mid]->extendedSearchRadius());
  PlacedObject* const   obj = v[mid];

  depth = uint8_t(depth%3u);

  float splitPos = 0.0f;
  if(obj!=nullptr) {
    const Tempest::Vec3 pos = obj->position();
    if(double((pos-p).quadLength())<=qR*qR)
      func(ctx,obj);
    splitPos = axisCoord(pos,depth);
    } else {
    if(splits==nullptr)
      return;
    splitPos = splits[mid];
    }

  const float        pCoord      = axisCoord(p,depth);
  const float* const leftSplits  = splits;
  const float* const rightSplits = splits!=nullptr ? splits+mid+1 : nullptr;
  const uint8_t      nextDepth   = uint8_t(depth+1u);

  if(mid>0 && double(pCoord)-qR<=double(splitPos))
    implFind(v,leftSplits,mid,nextDepth,p,R,ctx,func);
  if(mid+1<cnt && double(pCoord)+qR>=double(splitPos))
    implFind(v+mid+1,rightSplits,cnt-mid-1,nextDepth,p,R,ctx,func);
  }

static float coordinate(const Tempest::Vec3& v,unsigned axis) {
  return axis==0 ? v.x : axis==1 ? v.y : v.z;
  }

void InteractionIndex::rebuild(std::vector<Bounds> entries) {
  tree=std::move(entries);
  extent=0;
  for(const auto& entry:tree) extent=std::max(extent,entry.radius);
  split(tree,0);
  ready=true;
  }

void InteractionIndex::split(std::span<Bounds> entries,unsigned axis) {
  if(entries.size()<2) return;
  const auto mid=entries.size()/2;
  std::nth_element(entries.begin(),entries.begin()+ptrdiff_t(mid),entries.end(),[axis](const Bounds& a,const Bounds& b) {
    return coordinate(a.center,axis)<coordinate(b.center,axis);
    });
  split(entries.first(mid),(axis+1)%3);
  split(entries.subspan(mid+1),(axis+1)%3);
  }

void InteractionIndex::find(const Tempest::Vec3& p,float radius,const std::function<void(modkit::EntityId)>& visit) const {
  if(ready) query(tree,0,p,radius,visit);
  }

void InteractionIndex::query(std::span<const Bounds> entries,unsigned axis,const Tempest::Vec3& p,float radius,
                             const std::function<void(modkit::EntityId)>& visit) const {
  if(entries.empty()) return;
  const auto mid=entries.size()/2;
  const auto& node=entries[mid];
  const float reach=radius+node.radius;
  if((p-node.center).quadLength()<=reach*reach) visit(node.id);
  const float delta=coordinate(p,axis)-coordinate(node.center,axis);
  if(delta<=radius+extent) query(entries.first(mid),(axis+1)%3,p,radius,visit);
  if(delta>=-radius-extent) query(entries.subspan(mid+1),(axis+1)%3,p,radius,visit);
  }
