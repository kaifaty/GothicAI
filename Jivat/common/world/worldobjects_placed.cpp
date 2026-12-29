#include "worldobjects.h"

#include "basestore.h"
#include "game/physicssave.h"
#include "game/serialize.h"
#include "loadprobe.h"
#include "physics/dynamicworld.h"
#include "physics/collisionworld.h"
#include "physics/placedcensuscache.h"
#include "resources.h"
#include "settings.h"
#include "sha256.h"
#include "world.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"

#include <Tempest/Log>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

void WorldObjects::saveItemPhysics(Serialize& fout) const {
  uint32_t count=0;
  for(const auto& item:itemArr)
    count+=item->isDynamic();
  // An empty roster still distinguishes a valid slot from a missing component.
  fout.setEntry("worlds/",fout.worldName(),"/item-physics");
  fout.write(uint32_t(0x31505449),uint16_t(3),fout.worldName(),uint32_t(itemArr.size()),count);
  for(size_t i=0;i<itemArr.size();++i) {
    if(!itemArr[i]->isDynamic())
      continue;
    fout.write(itemArr[i]->entityId().raw);
    itemArr[i]->savePhysics(fout);
    PhysicsSave::writeHistory(fout,itemArr[i]->physic.history());
    }
  }

void WorldObjects::loadItemPhysics(Serialize& fin) {
  if(!fin.setEntry("worlds/",fin.worldName(),"/item-physics"))
    throw std::runtime_error("Missing item physics");
  uint32_t magic=0,total=0,count=0;
  uint16_t schema=0;
  std::string worldName;
  fin.read(magic,schema,worldName,total,count);
  if(magic!=0x31505449 || schema!=3 || worldName!=fin.worldName() || total!=itemArr.size() || count>total)
    throw std::runtime_error("Invalid item physics header");
  struct State {
    Item* item=nullptr;
    Tempest::Matrix4x4 matrix;
    Tempest::Vec3 velocity,angular;
    bool sleeping=false;
    CollisionWorld::CollisionBody::History history;
    };
  std::unordered_set<uint64_t> seen;
  std::vector<State> states(count);
  for(auto& state:states) {
    modkit::EntityId id;
    uint32_t symbol=0;
    std::string visual;
    fin.read(id.raw,symbol,visual,state.matrix,state.velocity,state.angular,state.sleeping);
    state.item=findItemByEntityId(id);
    if(!state.item || !seen.insert(id.raw).second || symbol!=state.item->clsId() ||
       visual!=state.item->handle().visual || !PhysicsSave::validTransform(state.matrix) ||
       !PhysicsSave::sameTransform(state.matrix,state.item->localTransform()) ||
       !PhysicsSave::validVelocity(state.velocity) || !PhysicsSave::validVelocity(state.angular) ||
       !PhysicsSave::readHistory(fin,state.history))
      throw std::runtime_error("Invalid item physics component");
    }
  for(const auto& state:states) {
    auto& item=*state.item;
    if(Settings::physicsFlags().placedItems && item.isPlacedItem() && !item.placedAllowed)
      continue;
    item.restorePhysics(state.matrix,state.velocity,state.angular,state.sleeping);
    item.physic.restoreHistory(state.history);
    }
  }

void WorldObjects::linkPlacedItem(PlacedItem& source, Item& item) {
  source.item=&item;
  item.placement.path=source.placement;
  item.placedZenId=source.zenId;
  item.placedItemIdx=uint32_t(&source-placedItems.data());
  item.placedAllowed=source.validation.enabled;
  if(Settings::physicsFlags().placedItems)
    item.setPhysicsDisable();
  }

std::vector<DynamicWorld::PlacedItemCensusEntry> WorldObjects::placedCensusVerdicts(
    const std::vector<DynamicWorld::PlacedItemCandidate>& candidates, bool& bodies) {
  using Clock=std::chrono::steady_clock;
  auto& stats=placedCensus;
  stats={};
  stats.items=candidates.size();
  auto& physic=*owner.physic();
  auto started=Clock::now();
  const auto elapsed=[&]() {
    const auto now=Clock::now();
    const double ms=std::chrono::duration<double,std::milli>(now-started).count();
    started=now;
    return ms;
    };
  // Build all authored shapes before querying any of them. The same Item path
  // selects item_hulls and applies scale for both the census and live bodies.
  bodies=false;
  const auto createBodies=[&]() {
    for(auto& source:placedItems) {
      LoadProbe::Startup::Scope prepareProbe(LoadProbe::Startup::PhysicsPrepare,false,"placed-items");
      source.item->setPhysicsEnable(owner);
      }
    bodies=true;
    elapsed(); // body preparation is reported by the load probe, not as census time
    };
  std::vector<DynamicWorld::PlacedItemCensusEntry> verdicts;
  std::optional<PlacedCensusCache> cache;
  auto status=PlacedCensusCache::Status::Disabled;
  if(!Resources::isStandaloneMode() && PlacedCensusCache::enabled()) {
    std::filesystem::path cacheRoot;
    try {
      cacheRoot=BaseStore::cacheRoot();
      }
    catch(const std::exception&) {
      // Without a derived root the census is simply computed live.
      }
    const auto inputs=Resources::wayHeightInputs(owner.name(),owner.hasJoinedPass());
    const auto& flags=Settings::physicsFlags();
    const uint32_t bits=uint32_t(flags.cloth)|(uint32_t(flags.movableVobs)<<1)|(uint32_t(physic.staticCollisionSplit())<<2)|
                        (uint32_t(flags.furnitureParts)<<3)|(uint32_t(flags.itemHulls)<<4)|(uint32_t(flags.placedItems)<<5)|
                        (uint32_t(flags.destruction)<<6);
    if(!cacheRoot.empty() && !inputs.baseFingerprint.empty()) {
      cache.emplace(cacheRoot,PlacedCensusCache::Key{inputs.baseFingerprint,
          std::filesystem::path(owner.name()).stem().string(),inputs.contentFingerprint,bits,
          physic.placedItemCensusInputs(candidates)});
      stats.keyMs=elapsed();
      status=cache->read(candidates.size(),verdicts);
      stats.readMs=elapsed();
      }
    }
  stats.status=PlacedCensusCache::statusName(status);
  if(status!=PlacedCensusCache::Status::Hit) {
    createBodies();
    verdicts=physic.placedItemCensus(candidates);
    stats.censusMs=elapsed();
    if(cache && !cache->path().empty()) {
      cache->save(verdicts);
      stats.writeMs=elapsed();
      }
    if(status!=PlacedCensusCache::Status::Disabled)
      Tempest::Log::i("placed item census cache: miss (",stats.status,"), recomputed ",candidates.size()," items");
    return verdicts;
    }
  Tempest::Log::i("placed item census cache: hit, ",candidates.size()," items");
  if(PlacedCensusCache::checkMode()) {
    // Equivalence check: the live census must match the stored one bit for bit.
    createBodies();
    const auto live=physic.placedItemCensus(candidates);
    stats.checkMs=elapsed();
    stats.checked=true;
    size_t differing=0;
    for(size_t i=0;i<live.size();++i) {
      const auto fields=PlacedCensusCache::differences(verdicts[i],live[i]);
      if(fields.empty())
        continue;
      ++differing;
      // One short line per field: Tempest truncates a log line at 255 bytes.
      Tempest::Log::e("placed item census check: index=",i," zen=",placedItems[i].zenId," visual=",placedItems[i].visual,
                      " differing_fields=",fields.size());
      for(const auto& field:fields)
        Tempest::Log::e("placed item census check: index=",i," ",field.field," cached=",field.a," live=",field.b);
      }
    if(differing>0) {
      Tempest::Log::e("placed item census check: FAILED, ",differing," of ",live.size()," items differ");
      std::abort();
      }
    Tempest::Log::i("placed item census check: passed, ",live.size()," items identical");
    }
  return verdicts;
  }

void WorldObjects::finalizePlacedItems() {
  LoadProbe::Startup::Scope probe(LoadProbe::Startup::Other,true,"placed-items");
  const auto started=std::chrono::steady_clock::now();
  std::vector<DynamicWorld::PlacedItemCandidate> candidates;
  candidates.reserve(placedItems.size());
  // Candidates carry the inputs of their bodies; the bodies themselves are
  // created only if the census runs live (see placedCensusVerdicts).
  for(auto& source:placedItems) {
    LoadProbe::Startup::Scope prepareProbe(LoadProbe::Startup::PhysicsPrepare,false,"placed-items");
    auto& item=*source.item;
    candidates.push_back({&item.physic,item.isMission(),source.visual,source.zenId,source.instance,
                          item.physicsProto(),item.transform(),uint32_t(item.handle().material)});
    }
  bool bodies=false;
  const auto verdicts=placedCensusVerdicts(candidates,bodies);
  size_t allowed=0;
  for(size_t i=0;i<placedItems.size();++i) {
    auto& source=placedItems[i];
    source.validation=verdicts[i];
    source.item->placedAllowed=source.validation.enabled;
    allowed+=source.validation.enabled;
    if(bodies) {
      LoadProbe::Startup::Scope removeProbe(LoadProbe::Startup::PhysicsRemove,false,"placed-items");
      source.item->setPhysicsDisable();
      }
    }
  if(!bodies) {
    // Cache hit: no temporary body ever existed. Jolt still hands out the
    // body IDs the live path would leave behind (one per candidate with a
    // mesh), so later bodies and their contact order stay the same.
    // Admitted items get their bodies near the hero later; build their hulls
    // now, as the live path does, so proximity creation never builds one in a frame.
    {
    LoadProbe::Startup::Scope removeProbe(LoadProbe::Startup::PhysicsRemove,false,"placed-items");
    owner.physic()->cycleBodyIds(size_t(std::count_if(candidates.begin(),candidates.end(),
                                 [](const DynamicWorld::PlacedItemCandidate& c) { return c.proto!=nullptr; })));
    }
    if(Settings::physicsFlags().itemHulls)
      for(size_t i=0;i<placedItems.size();++i)
        if(placedItems[i].validation.enabled && candidates[i].proto!=nullptr) {
          LoadProbe::Startup::Scope prepareProbe(LoadProbe::Startup::PhysicsPrepare,false,"placed-items");
          owner.physic()->itemHullShape(*candidates[i].proto,placedItems[i].visual);
          }
    owner.invalidateVobIndex();
    }
  placedItemCellsDirty=true;
  placedValidationMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
  Tempest::Log::i("placed item geometry: ",placedItems.size()," candidates, ",allowed,
                 " allowed, ",placedValidationMs," ms");
  }

WorldObjects::PhysicsDigest WorldObjects::physicsDigest() const {
  PhysicsDigest result;
  result.native=owner.physic()->bodyDigest();
  Sha256 items;
  for(size_t i=0;i<itemArr.size();++i) {
    const auto& item=*itemArr[i];
    if(!item.isDynamic())
      continue;
    ++result.itemBodies;
    const uint32_t head[5]={uint32_t(i),uint32_t(item.clsId()),item.placedItemZenId(),item.physicsBodyId(),
                            uint32_t(item.physicsSleeping())};
    items.update(head,sizeof(head));
    items.update(item.transform().data(),16*sizeof(float));
    }
  result.items=items.finish();
  return result;
  }

static int64_t packPlacedCell(int32_t cx, int32_t cz) {
  return (int64_t(cx)<<32) | uint32_t(cz);
  }

WorldObjects::PlacedItem* WorldObjects::placedSource(const Item& item) {
  const size_t idx=item.placedItemIdx;
  return idx<placedItems.size() && placedItems[idx].item==&item ? &placedItems[idx] : nullptr;
  }

void WorldObjects::insertPlacedCell(PlacedItem& source) {
  constexpr float cellSize = 2200.f;
  const auto pos = source.item->position();
  const int32_t cx = int32_t(std::floor(pos.x/cellSize));
  const int32_t cz = int32_t(std::floor(pos.z/cellSize));
  const int64_t key = packPlacedCell(cx,cz);
  if(source.cellSlot!=uint32_t(-1)) {
    if(source.cellKey==key) {
      placedItemCells[key][source.cellSlot].pos = pos;
      return;
      }
    erasePlacedCell(source);
    }
  auto& cell = placedItemCells[key];
  source.cellKey  = key;
  source.cellSlot = uint32_t(cell.size());
  cell.push_back({source.item,pos,uint32_t(&source-placedItems.data())});
  }

void WorldObjects::erasePlacedCell(PlacedItem& source) {
  if(source.cellSlot==uint32_t(-1))
    return;
  auto& cell = placedItemCells[source.cellKey];
  cell[source.cellSlot] = cell.back();
  placedItems[cell[source.cellSlot].order].cellSlot = source.cellSlot;
  cell.pop_back();
  source.cellSlot = uint32_t(-1);
  }

void WorldObjects::erasePlacedDynamic(PlacedItem& source) {
  if(source.dynamicSlot==uint32_t(-1))
    return;
  auto* last = placedDynamicItems.back();
  placedDynamicItems[source.dynamicSlot] = last;
  placedItems[last->placedItemIdx].dynamicSlot = source.dynamicSlot;
  placedDynamicItems.pop_back();
  source.dynamicSlot = uint32_t(-1);
  }

void WorldObjects::unlinkPlacedItem(Item& item) {
  if(auto* source=placedSource(item)) {
    erasePlacedCell(*source);
    erasePlacedDynamic(*source);
    source->item=nullptr;
    }
  item.placedItemIdx=uint32_t(-1);
  }

void WorldObjects::onPlacedItemPhysicsEnabled(Item& item) {
  auto* source=placedSource(item);
  if(source==nullptr || item.inPlacedDynamic)
    return;
  item.inPlacedDynamic = true;
  source->dynamicSlot  = uint32_t(placedDynamicItems.size());
  placedDynamicItems.push_back(&item);
  }

void WorldObjects::onPlacedItemPhysicsDisabled(Item& item) {
  if(!item.inPlacedDynamic)
    return;
  item.inPlacedDynamic = false;
  if(auto* source=placedSource(item))
    erasePlacedDynamic(*source);
  onPlacedItemMoved(item);
  }

// The item rests at a new place: only its own entry changes. A pending full rebuild reads the place itself.
void WorldObjects::onPlacedItemMoved(Item& item) {
  auto* source=placedSource(item);
  if(placedItemCellsDirty || source==nullptr)
    return;
  if(source->validation.enabled)
    insertPlacedCell(*source); else
    erasePlacedCell(*source);
  }

void WorldObjects::trackUnenabledNonPlacedItem(Item& item) {
  if(item.unenabledSlot != uint32_t(-1) || !item.inWorldItems || item.isPlacedItem() || item.isDynamic())
    return;
  assert(unenabledNonPlacedItems.size() < size_t(uint32_t(-1)));
  item.unenabledSlot = uint32_t(unenabledNonPlacedItems.size());
  unenabledNonPlacedItems.push_back(&item);
  }

void WorldObjects::untrackUnenabledNonPlacedItem(Item& item) {
  const uint32_t slot = item.unenabledSlot;
  if(slot == uint32_t(-1))
    return;
  item.unenabledSlot = uint32_t(-1);
  if(size_t(slot) >= unenabledNonPlacedItems.size() || unenabledNonPlacedItems[slot] != &item) {
    assert(false);
    return;
    }
  const size_t last = unenabledNonPlacedItems.size() - 1;
  if(size_t(slot) != last) {
    Item* moved = unenabledNonPlacedItems[last];
    unenabledNonPlacedItems[slot] = moved;
    moved->unenabledSlot = slot;
    }
  unenabledNonPlacedItems.pop_back();
  }

void WorldObjects::onItemPhysicsEnabled(Item& item) {
  if(item.unenabledSlot != uint32_t(-1) && (!item.inWorldItems || item.isPlacedItem() || item.isDynamic()))
    untrackUnenabledNonPlacedItem(item);
  }

void WorldObjects::onItemPhysicsDisabled(Item& item) {
  if(item.inWorldItems && !item.isPlacedItem() && !item.isDynamic())
    trackUnenabledNonPlacedItem(item);
  }

void WorldObjects::rebuildPlacedItemCells() {
  placedItemCells.clear();
  for(auto& source:placedItems) {
    source.cellSlot = uint32_t(-1);
    auto* item = source.item;
    if(item==nullptr)
      continue;
    if(!source.validation.enabled) {
      if(item->isDynamic())
        item->setPhysicsDisable();
      continue;
      }
    insertPlacedCell(source);
    }
  placedItemCellsDirty = false;
  }

void WorldObjects::tickPlacedItems() {
  placedCreatedThisFrame=0;
  if(!Settings::physicsFlags().placedItems)
    return;
  if(!owner.hasPlayers() && placedDynamicItems.empty())
    return;
  if(placedItemCellsDirty)
    rebuildPlacedItemCells();
  constexpr float cellSize=2200.f;
  constexpr float enterSquared=2000.f*2000.f, leaveSquared=2200.f*2200.f;
  constexpr size_t creationBudget=4;
  const auto local=owner.player() ? owner.physicsFocus() : Tempest::Vec3{};
  const auto eachCenter=[&](auto visit) {
    if(owner.player())
      visit(local);
    for(const auto& entry:owner.otherPlayers)
      visit(entry.second->position());
    };
  for(size_t i=placedDynamicItems.size(); i-->0;) {
    auto* item=placedDynamicItems[i];
    if(!item->isDynamic()) {
      onPlacedItemPhysicsDisabled(*item);
      continue;
      }
    if(!item->placedAllowed) {
      item->setPhysicsDisable();
      continue;
      }
    bool near=false;
    eachCenter([&](const auto& pos) {
      near |= (item->position()-pos).quadLength()<=leaveSquared;
      });
    // The proximity pass retires native sleepers. A suspended placement
    // already has no native body and still owns the state for its return.
    if(!near && item->physicsBodyId()!=uint32_t(-1) && item->physicsSleeping())
      item->setPhysicsDisable();
    }
  placedWakeScratch.clear();
  eachCenter([&](const auto& heroPos) {
    const int32_t hcx=int32_t(std::floor(heroPos.x/cellSize));
    const int32_t hcz=int32_t(std::floor(heroPos.z/cellSize));
    for(int32_t dx=-1; dx<=1; ++dx)
      for(int32_t dz=-1; dz<=1; ++dz) {
        const auto it=placedItemCells.find(packPlacedCell(hcx+dx,hcz+dz));
        if(it==placedItemCells.end())
          continue;
        for(const auto& entry:it->second) {
          if((entry.pos-heroPos).quadLength()<enterSquared && !entry.item->isDynamic())
            placedWakeScratch.emplace_back(entry.order,entry.item);
          }
        }
    });
  if(placedWakeScratch.size()>1) {
    std::sort(placedWakeScratch.begin(),placedWakeScratch.end(),
              [](const auto& a, const auto& b) { return a.first<b.first; });
    if(!owner.otherPlayers.empty())
      placedWakeScratch.erase(std::unique(placedWakeScratch.begin(),placedWakeScratch.end()),placedWakeScratch.end());
    }
  for(const auto& [order,item]:placedWakeScratch) {
    (void)order;
    if(placedCreatedThisFrame>=creationBudget)
      break;
    placedCreatedThisFrame+=item->wakePhysics() ? 1 : 0;
    }
  }

void WorldObjects::savePlacedItems(Serialize& fout) const {
  uint32_t count=0;
  for(const auto& item:itemArr)
    count+=item->isPlacedItem();
  // An empty entry records that all items were dropped.
  fout.setEntry("worlds/",fout.worldName(),"/placed-items");
  fout.write(uint32_t(0x314c4950),uint16_t(2),fout.worldName(),uint32_t(itemArr.size()),count);
  for(size_t i=0;i<itemArr.size();++i)
    if(itemArr[i]->isPlacedItem())
      fout.write(uint32_t(i),itemArr[i]->placement.path);
  }

// The ordinal addresses only the adjacent item roster in this archive.
// Runtime identity comes from entity-ids. The inventory UID never joins a placement.
void WorldObjects::loadPlacedItems(Serialize& fin) {
  if(!fin.setEntry("worlds/",fin.worldName(),"/placed-items"))
    throw std::runtime_error("Missing placed item state");
  uint32_t magic=0,total=0,count=0;
  uint16_t schema=0;
  std::string worldName;
  fin.read(magic,schema,worldName,total,count);
  if(magic!=0x314c4950 || schema!=2 || worldName!=fin.worldName() || total!=itemArr.size() || count>total)
    throw std::runtime_error("Invalid placed item save header");
  auto* probe=placedItemsLoadProbe;
  using Clock=std::chrono::steady_clock;
  const auto start=probe ? Clock::now() : Clock::time_point{};
  std::unordered_map<std::string,PlacedItem*> index;
  std::unordered_set<std::string> linked;
  if(count && !placedItems.empty() && !placedItemsLoadBypass) {
    index.reserve(placedItems.size());
    for(auto& source:placedItems)
      index.try_emplace(source.placement,&source);
    if(probe) {
      ++probe->indexBuilds;
      probe->indexCap=index.bucket_count();
      probe->indexBytes=index.bucket_count()*sizeof(void*)+index.size()*sizeof(decltype(index)::value_type);
      probe->buildSteps=placedItems.size();
      probe->searchSteps=probe->buildSteps;
      probe->buildNs=uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count());
      }
    }
  uint32_t previous=0;
  for(uint32_t i=0;i<count;++i) {
    uint32_t slot=0;
    std::string key;
    fin.read(slot,key);
    if(slot>=total || (i && slot<=previous))
      throw std::runtime_error("Invalid placed item save identity");
    previous=slot;
    PlacedItem* source=nullptr;
    if(placedItemsLoadBypass) {
      if(!linked.insert(key).second) throw std::runtime_error("Invalid placed item save identity");
      for(auto& entry:placedItems) {
        if(probe) ++probe->searchSteps;
        if(entry.placement==key) { source=&entry; break; }
        }
      }
    else {
      if(probe) { ++probe->searchSteps; ++probe->lookupSteps; }
      if(auto it=index.find(key);it!=index.end()) {
        source=std::exchange(it->second,nullptr);
        if(!source) throw std::runtime_error("Invalid placed item save identity");
        }
      }
    if(!source || source->instance!=itemArr[slot]->clsId())
      throw std::runtime_error("Unknown placed item save identity");
    linkPlacedItem(*source,*itemArr[slot]);
    }
  placedItemCellsDirty=true;
  if(probe) {
    probe->linkedNodes=linked.size();
    if(placedItemsLoadBypass) {
      probe->linkedBuckets=linked.bucket_count();
      probe->linkedBytes=linked.bucket_count()*sizeof(void*)+linked.size()*sizeof(std::string);
      }
    probe->elapsedNs=uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count());
    }
  }

void WorldObjects::enableCharacterItems(const Tempest::Vec3& center, float r, bool skipPlaced) {
  const float maxDist = r*r;
  if(skipPlaced) {
    if(unenabledNonPlacedItems.empty())
      return;
    characterItemsScratch.clear();
    size_t write = 0;
    for(size_t i=0; i<unenabledNonPlacedItems.size(); ++i) {
      auto* item = unenabledNonPlacedItems[i];
      if(!item->inWorldItems || item->isDynamic() || item->isPlacedItem()) {
        item->unenabledSlot = uint32_t(-1);
        continue;
        }
      item->unenabledSlot = uint32_t(write);
      unenabledNonPlacedItems[write++] = item;
      if((item->position()-center).quadLength()<maxDist)
        characterItemsScratch.push_back(item);
      }
    unenabledNonPlacedItems.resize(write);
    for(auto* item:characterItemsScratch)
      item->setPhysicsEnable(owner);
    return;
    }
  characterItemsScratch.clear();
  items.findStatic(center,r,[&](Item& item) {
    if(!item.isDynamic() && (item.position()-center).quadLength()<maxDist)
      characterItemsScratch.push_back(&item);
    });
  for(auto* item:characterItemsScratch)
    item->setPhysicsEnable(owner);
  }
