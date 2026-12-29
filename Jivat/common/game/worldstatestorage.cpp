#include "worldstatestorage.h"
#include "utils/ascii.h"

#include <Tempest/MemWriter>
#include <Tempest/MemReader>

#include <stdexcept>

#include "world/world.h"
#include "serialize.h"

namespace {
constexpr uint8_t RegionalVersion = 1;
constexpr size_t RegionalBytes = 4+2*32;

std::string storyEntry(const WorldRegions::Region& frame) {
  return "worlds/"+std::string(frame.world)+"/regional-story";
  }

}

void RegionalSave::save(Serialize& fout) const {
  if(!frame)
    return;
  fout.setEntry(storyEntry(*frame));
  // Keep the stage 7 prefix. The two hashes are always in Khorinis, Valley order.
  fout.write(other,visited,RegionalVersion,pair.mine);
  for(auto& digest:pair.indexes)
    fout.writeBytes(digest.data(),digest.size());
  }

RegionalSave RegionalSave::read(Serialize& fin,const WorldRegions::Region& frame) {
  const auto path=storyEntry(frame);
  const auto size=fin.entrySize(path.c_str());
  const auto root="worlds/"+std::string(frame.world);
  const bool snapshot=fin.entrySize((root+"/world").c_str()).has_value();
  uint8_t layout=0;
  if(snapshot && fin.setEntry(root,"/regional-vobs")) {
    fin.read(layout);
    if(layout!=1 && !size)
      throw std::runtime_error("Missing regional visit state");
    }
  if(!size)
    return {};
  if((*size!=2 && *size!=RegionalBytes) || !fin.setEntry(path))
    throw std::runtime_error("Invalid regional save record");
  uint8_t other=0,visited=0;
  fin.read(other,visited);
  if(other>visited || visited>1)
    throw std::runtime_error("Invalid regional visit state");
  const auto pair=WorldRegions::installedPassages();
  if(!pair.oreTrail)
    throw std::runtime_error("Regional save requires the cooked ore trail");
  if(*size==RegionalBytes) {
    uint8_t version=0,mine=0;
    fin.read(version,mine);
    if(version!=RegionalVersion)
      throw std::runtime_error("Unsupported regional save version");
    if(mine!=uint8_t(pair.mine))
      throw std::runtime_error("Regional save requires the same mine layout");
    for(auto& digest:pair.indexes) {
      std::array<uint8_t,32> saved{};
      fin.readBytes(saved.data(),saved.size());
      if(saved!=digest)
        throw std::runtime_error("Regional save requires the same terrain catalogues");
      }
    }
  RegionalSave saved{&frame,pair,other!=0,visited!=0};
  if(snapshot && layout!=saved.layout())
    throw std::runtime_error("Regional save requires the same navigation, NPC and story layout");
  return saved;
  }

RegionalSave RegionalSave::checkSlot(Serialize& fin) {
  // The slot browser must not inflate a parked world's zip to check compatibility.
  for(auto& frame:WorldRegions::all()) {
    auto saved=read(fin,frame);
    if(!saved.frame)
      continue;
    const auto root="worlds/"+std::string(frame.world);
    const auto& other=WorldRegions::neighbour(frame);
    const auto second="worlds/"+std::string(other.world);
    const bool parked=fin.entrySize((root+".zip").c_str()).has_value();
    if(parked==fin.entrySize((root+"/world").c_str()).has_value() ||
       fin.entrySize((second+".zip").c_str()) || fin.entrySize((second+"/world").c_str()) ||
       fin.entrySize(storyEntry(other).c_str()))
      throw std::runtime_error("Regional save must have one world snapshot");
    if(!fin.setEntry("game/session"))
      throw std::runtime_error("Missing saved game session");
    uint64_t ticks=0,part=0;
    gtime time;
    std::string name;
    fin.read(ticks,time,part,name);
    const auto* active=WorldRegions::find(name);
    if(parked ? active!=nullptr : active!=saved.frame)
      throw std::runtime_error("Regional save has the wrong coordinate frame");
    return parked ? RegionalSave{} : saved;
    }
  return {};
  }

WorldStateStorage::WorldStateStorage(World &w)
  :name(w.name()),region(w.regionalSave()){
  std::vector<uint8_t> snapshot;
  {
  Tempest::MemWriter writer{snapshot};
  Serialize inner{writer};
  w.save(inner);
  }
  Tempest::MemWriter writer{storage};
  SaveArchive packed{writer};
  packed.setEntry(entry());
  packed.write(snapshot);
  }

void WorldStateStorage::save(Serialize &fout) const {
  region.save(fout);
  Tempest::MemReader reader{storage};
  SaveArchive packed{reader};
  fout.copyEntryFrom(packed,entry());
  }

void WorldStateStorage::load(Serialize& fin) {
  std::vector<uint8_t> next;
  {
  Tempest::MemWriter writer{next};
  SaveArchive packed{writer};
  packed.copyEntryFrom(fin,entry());
  }
  Tempest::MemReader reader{next};
  SaveArchive packed{reader};
  const auto snapshot=packed.readBlob(entry());
  Tempest::MemReader rd{snapshot.data(),snapshot.size()};
  Serialize inner{rd};
  if(!inner.setEntry("worlds/",name,"/world"))
    throw std::runtime_error("Missing visited world state: "+name);
  RegionalSave saved;
  if(const auto* frame=WorldRegions::find(name)) {
    saved=RegionalSave::read(inner,*frame);
    const auto outer=RegionalSave::read(fin,*frame);
    if(saved!=outer && (outer.frame || inner.entrySize(storyEntry(*frame).c_str())!=2))
      throw std::runtime_error("Conflicting regional save records");
    }
  region=saved;
  storage=std::move(next);
  }

void WorldStateStorage::restore(World& world) const {
  Tempest::MemReader reader{storage};
  SaveArchive packed{reader};
  const auto snapshot=packed.readBlob(entry());
  Tempest::MemReader rd{snapshot.data(),snapshot.size()};
  Serialize inner{rd};
  world.load(inner);
  }

bool WorldStateStorage::owns(std::string_view world) const {
  return compareName(world) || (region.frame && WorldRegions::find(world)!=nullptr);
  }

bool WorldStateStorage::compareName(std::string_view n) const {
  if(n.size()!=name.size())
    return false;
  for(size_t i=0; i<n.size(); ++i) {
    auto a = GothicText::asciiLower(n[i]);
    auto b = GothicText::asciiLower(name[i]);
    if(a!=b)
      return false;
    }
  return true;
  }
