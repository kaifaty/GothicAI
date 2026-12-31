#include "worldstatestorage.h"
#include "slotpublication.h"
#include "regionalnpcs.h"
#include "basestore.h"
#include "gothicglb.h"
#include <fstream>
#include "utils/ascii.h"

#include <Tempest/MemWriter>
#include <Tempest/MemReader>
#include <Tempest/File>

#include <filesystem>
#include <stdexcept>

#include "resources.h"
#include "world/world.h"
#include "serialize.h"

namespace fs=std::filesystem;
namespace {
bool validDigest(std::string_view value) {
  return value.size()==64 && value.find_first_not_of("0123456789abcdef")==std::string_view::npos;
  }
}

fs::path SlotPublication::regions(fs::path slot) {
  return slot+=".regions";
  }

fs::path SlotPublication::block(const fs::path& slot,const std::string& hash) {
  if(slot.empty() || !validDigest(hash))
    throw std::runtime_error("Invalid regional save reference");
  const auto directory=regions(slot);
  const auto file=directory/hash;
  if(fs::is_symlink(directory) || fs::is_symlink(file))
    throw std::runtime_error("Invalid regional save path");
  return file;
  }

std::string SlotPublication::digest(const std::vector<uint8_t>& bytes) {
  return BaseImport::sha256({reinterpret_cast<const char*>(bytes.data()),bytes.size()});
  }

SlotPublication::SlotPublication(const fs::path& path) : slot(path),stage(path),directory(regions(path)) {
  stage+=".tmp";
  if(path.has_parent_path()) fs::create_directories(path.parent_path());
  auto lockPath=path;
  lockPath+=".lock";
  if(fs::is_symlink(lockPath) || !(lock=BaseStore::tryExclusiveLock(lockPath)))
    throw std::runtime_error("world slot: staging path in use");
  // A killed writer releases the OS lock but may leave a partial staging file.
  if(!fs::create_directory(stage)) {
    if(fs::is_symlink(stage)) throw std::runtime_error("Invalid slot staging path");
    for(const auto& file:{stage/"pending",temporary()}) {
      if(fs::is_symlink(file)) throw std::runtime_error("Invalid slot staging file");
      if(fs::is_regular_file(file)) fs::remove(file);
      }
    }
  }

SlotPublication::~SlotPublication() {
  std::error_code ignore;
  fs::remove(stage/"pending",ignore);
  fs::remove(temporary(),ignore);
  fs::remove(stage,ignore);
  }

void SlotPublication::write(const fs::path& path,const std::vector<uint8_t>& bytes) const {
  const auto file=stage/"pending";
  std::ofstream out;
  out.exceptions(std::ios::failbit|std::ios::badbit);
  out.open(file,std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));
  out.close();
  if(gothicglb::readFile(file)!=bytes) throw std::runtime_error("world slot: write verification failed");
  fs::rename(file,path);
  }

bool SlotPublication::reuse(const std::string& hash) {
  const auto file=block(slot,hash);
  if(!fs::exists(file)) return false;
  if(!fs::is_regular_file(file) || BaseImport::sha256File(file)!=hash)
    throw std::runtime_error("world slot: world block checksum mismatch");
  live.insert(hash);
  return true;
  }

std::string SlotPublication::put(const std::vector<uint8_t>& bytes) {
  const auto hash=digest(bytes);
  if(!reuse(hash)) {
    fs::create_directories(directory);
    write(directory/hash,bytes);
    live.insert(hash);
    }
  return hash;
  }

void SlotPublication::commit() {
  fs::rename(temporary(),slot);
  collect();
  }

void SlotPublication::commit(const std::vector<uint8_t>& bytes) {
  write(temporary(),bytes);
  commit();
  }

void SlotPublication::collect() const noexcept {
  try {
    if(fs::is_symlink(directory) || !fs::is_directory(directory)) return;
    for(const auto& entry:fs::directory_iterator(directory)) {
      const auto name=entry.path().filename().string();
      if(validDigest(name) && !live.contains(name) && fs::is_regular_file(entry.symlink_status()))
        fs::remove(entry.path());
      }
    }
  catch(...) { /* Retry cleanup on the next save. The manifest is committed. */ }
  }

namespace {
constexpr uint8_t RegionalVersion = 4;
constexpr size_t RegionalBytes = 8+2*32;

std::string reference(Serialize& fin,const std::string& ref) {
  if(fin.entrySize(ref.c_str())!=64 || !fin.setEntry(ref))
    throw std::runtime_error("Invalid regional save reference: "+ref);
  std::string hash(64,' ');
  fin.readBytes(hash.data(),hash.size());
  return hash;
  }

fs::path location(Serialize& fin,const std::string& hash) {
  return SlotPublication::block(std::u8string(fin.sourceSlot.begin(),fin.sourceSlot.end()),hash);
  }

bool parkedWorld(Serialize& fin,const std::string& root) {
  const bool embedded=fin.entrySize((root+".zip").c_str()).has_value();
  const bool external=fin.entrySize((root+".zip.ref").c_str()).has_value();
  if(embedded && external) throw std::runtime_error("Duplicate visited world snapshot");
  return embedded || external;
  }

std::string storyEntry(const WorldRegions::Region& frame) {
  return "worlds/"+std::string(frame.world)+"/regional-story";
  }

}

void RegionalSave::save(Serialize& fout) const {
  if(!frame)
    return;
  if((other && !visited) || (inAddon && (other || !visitedAddon)) || ((visitedAddon || ocean) && !addon))
    throw std::runtime_error("Invalid regional visit state");
  fout.setEntry(storyEntry(*frame));
  fout.write(RegionalVersion,pair.mine,addon,ocean,other,visited,inAddon,visitedAddon);
  for(const auto& digest:pair.indexes)
    fout.writeBytes(digest.data(),digest.size());
  }

RegionalSave RegionalSave::read(Serialize& fin,const WorldRegions::Region& frame) {
  const auto path=storyEntry(frame);
  const auto size=fin.entrySize(path.c_str());
  const auto root="worlds/"+std::string(frame.world);
  const bool snapshot=fin.entrySize((root+"/world").c_str()).has_value();
  if(!size) {
    if(snapshot && fin.entrySize((root+"/regional-vobs").c_str()))
      throw std::runtime_error("Missing regional visit state");
    return {};
    }
  if(*size!=RegionalBytes || !fin.setEntry(path))
    throw std::runtime_error("Unsupported regional save record");
  uint8_t version=0,mine=0,addon=0,ocean=0,other=0,visited=0,inAddon=0,visitedAddon=0;
  fin.read(version,mine,addon,ocean,other,visited,inAddon,visitedAddon);
  if(version!=RegionalVersion)
    throw std::runtime_error("Unsupported regional save version");
  if(addon>1 || ocean>addon || other>visited || visited>1 ||
     inAddon>visitedAddon || visitedAddon>addon || (inAddon && other))
    throw std::runtime_error("Invalid regional visit state");
  const auto pair=WorldRegions::installedPassages();
  if(!pair.oreTrail || mine!=uint8_t(pair.mine))
    throw std::runtime_error("Regional save requires the same ore trail and mine layout");
  for(const auto& digest:pair.indexes) {
    std::array<uint8_t,32> expected{};
    fin.readBytes(expected.data(),expected.size());
    if(expected!=digest)
      throw std::runtime_error("Regional save requires the same terrain catalogues");
    }
  if(addon) {
    const auto dir=Resources::worldBaseDir(WorldRegions::addon().world);
    if(dir.empty() || !std::filesystem::is_regular_file(dir/"world.json"))
      throw std::runtime_error("Regional save requires the addon world");
    }
  RegionalSave saved{&frame,pair,other!=0,visited!=0,addon!=0,inAddon!=0,visitedAddon!=0,ocean!=0};
  if(!snapshot)
    return saved;
  if(!fin.setEntry(root,"/regional-vobs") || !fin.entrySize((root+"/regional-rooms").c_str()) ||
     !fin.entrySize((root+"/regional-routines").c_str()))
    throw std::runtime_error("Incomplete regional snapshot");
  uint8_t layout=0;
  fin.read(layout);
  if(layout!=saved.layout())
    throw std::runtime_error("Regional save requires the same navigation, NPC and story layout");
  return saved;
  }

void RegionalSave::checkBlocks(Serialize& fin,bool verify) {
  // Full preflight starts immediately after SaveGameHeader, before any
  // package query switches entries or the current game is released.
  std::set<std::string> expected;
  if(verify) {
    uint16_t count=0;
    fin.read(count);
    for(uint16_t i=0;i<count;++i) {
      std::string world;
      fin.read(world);
      const auto root="worlds/"+world;
      if(!parkedWorld(fin,root) || !expected.insert(root+".zip").second)
        throw std::runtime_error("Missing or duplicate visited world: "+world);
      }
    }
  std::set<std::string> seen;
  for(const auto& name:fin.entryNames()) {
    if(!name.starts_with("worlds/")) continue;
    if(verify && (name.ends_with(".zip") || name.ends_with(".zip.ref"))) {
      const auto key=name.ends_with(".ref") ? name.substr(0,name.size()-4) : name;
      if(!expected.erase(key)) throw std::runtime_error("Unexpected parked world: "+name);
      }
    if(!name.ends_with(".zip.ref")) continue;
    if(!seen.insert(name).second || fin.entrySize(name.substr(0,name.size()-4).c_str()))
      throw std::runtime_error("Duplicate regional save reference: "+name);
    const auto hash=reference(fin,name);
    const auto path=location(fin,hash);
    if(!fs::is_regular_file(path)) throw std::runtime_error("Missing regional save block: "+name);
    if(verify) {
      if(BaseImport::sha256File(path)!=hash)
        throw std::runtime_error("Regional save checksum mismatch: "+name);
      // A valid digest alone cannot detect two exchanged world references.
      Tempest::RFile file(path.u16string());
      SaveArchive block(file);
      if(!block.entrySize(name.substr(0,name.size()-4).c_str()))
        throw std::runtime_error("Regional save block belongs to another world: "+name);
      }
    }
  if(!expected.empty()) throw std::runtime_error("Missing parked world");
  // Validate active and parked island frames before releasing the running game.
  // Listing slots must not read the terrain catalogues.
  if(verify) {
    for(const auto& frame:WorldRegions::all()) {
      if(!fin.entrySize(storyEntry(frame).c_str())) continue;
      const auto saved=read(fin,frame);
      if(!saved.addon) continue;
      const WorldRegions layout(stockRegionalNpcs,stockRegionalRoutes);
      if(!layout.addonFits() || saved.ocean!=layout.hasOcean())
        throw std::runtime_error("Regional save requires matching portal terrain");
      }
    }
  }

RegionalSave RegionalSave::checkSlot(Serialize& fin) {
  // The slot browser must not inflate a parked world's zip to check compatibility.
  for(auto& frame:WorldRegions::all()) {
    auto saved=read(fin,frame);
    if(!saved.frame)
      continue;
    const auto root="worlds/"+std::string(frame.world);
    const auto duplicate=[&](const WorldRegions::Region& region) {
      const auto path="worlds/"+std::string(region.world);
      return parkedWorld(fin,path) || fin.entrySize((path+"/world").c_str()) ||
             fin.entrySize(storyEntry(region).c_str());
      };
    const bool parked=parkedWorld(fin,root);
    if(parked==fin.entrySize((root+"/world").c_str()).has_value() ||
       duplicate(WorldRegions::neighbour(frame)) || (saved.addon && duplicate(WorldRegions::addon())))
      throw std::runtime_error("Regional save must have one world snapshot");
    if(!fin.setEntry("game/session"))
      throw std::runtime_error("Missing saved game session");
    uint64_t ticks=0,part=0;
    gtime time;
    std::string name;
    fin.read(ticks,time,part,name);
    const auto* active=WorldRegions::find(name);
    if(parked ? (active!=nullptr || (saved.addon && WorldRegions::isAddon(name))) : active!=saved.frame)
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
  if(fout.publication) {
    const auto hash=fout.publication->put(storage);
    fout.setEntry(entry(),".ref");
    fout.writeBytes(hash.data(),hash.size());
    return;
    }
  Tempest::MemReader reader{storage};
  SaveArchive packed{reader};
  fout.copyEntryFrom(packed,entry());
  }

void WorldStateStorage::load(Serialize& fin) {
  std::vector<uint8_t> next;
  const auto ref=entry()+".ref";
  if(fin.entrySize(ref.c_str())) {
    if(fin.entrySize(entry().c_str())) throw std::runtime_error("Duplicate visited world snapshot");
    const auto hash=reference(fin,ref);
    next=gothicglb::readFile(location(fin,hash));
    if(SlotPublication::digest(next)!=hash) throw std::runtime_error("Regional save checksum mismatch: "+name);
    }
  else {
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
    if(saved!=outer)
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
  // An older standalone addon may have been parked under a directory-qualified name.
  return compareName(world) || (region.frame && WorldRegions::find(world)) ||
         (WorldRegions::isAddon(world) && (region.addon || WorldRegions::isAddon(name)));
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
