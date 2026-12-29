#include "entitysimulation.h"

#include "modkit/modhost.h"
#include "modkit/contentregistry.h"
#include "modkit/modcontent.h"
#include "gothicglb.h"
#include "baseidentity.h"
#include "resources.h"
#include "utils/utf8.h"
#include "game/serialize.h"
#include "worldchunkbinary.h"

#include <bit>
#include <charconv>
#include <cmath>
#include <fstream>
#include <set>
#include <stdexcept>

namespace WorldEntities {
namespace {
namespace fs=std::filesystem;
constexpr uint32_t Magic=0x53434557; // WECS, standalone simulation snapshots
constexpr uint32_t Version=7;
enum Flags : uint8_t { Created=1, Removed=2, Moved=4, LightChanged=8, SoundChanged=16, LogicChanged=32 };

void check(bool valid, const char* message) {
  if(!valid) throw std::runtime_error(std::string("world slot: ")+message);
  }

fs::path slotPath(const fs::path& profile, uint32_t slot) {
  check(!profile.empty(),"missing profile");
  return profile/SaveArchive::SlotDirectory/("slot_"+std::to_string(slot)+".wcs");
  }

struct Writer : wcb::Writer {
  void count(size_t n) {
    check(n<=UINT32_MAX,"too many records");
    u32(uint32_t(n));
    }
  void text(const std::string& value) {
    count(value.size());
    out.insert(out.end(),value.begin(),value.end());
    }
  void vec(asset::Vec3 p) { f32(p.x); f32(p.y); f32(p.z); }
  };

struct Reader {
  std::span<const uint8_t> data;
  uint64_t number(size_t size) {
    check(data.size()>=size,"truncated record");
    uint64_t value=0;
    for(size_t i=0;i<size;++i) value|=uint64_t(data[i])<<(8*i);
    data=data.subspan(size);
    return value;
    }
  bool boolean() {
    const auto value=number(1);
    check(value<=1,"invalid boolean");
    return value!=0;
    }
  std::string text() {
    const auto n=size_t(number(4));
    check(n<=data.size(),"truncated string");
    std::string result(reinterpret_cast<const char*>(data.data()),n);
    data=data.subspan(n);
    return result;
    }
  asset::Vec3 vec() {
    const auto f=[&]{ return std::bit_cast<float>(uint32_t(number(4))); };
    return {f(),f(),f()};
    }
  };

void writeFields(Writer& out,const modkit::ComponentFields& fields) {
  out.count(fields.size());
  for(const auto& [name,value]:fields) {
    out.text(name);
    out.u8(uint8_t(value.index()));
    switch(value.index()) {
      case 0: out.u64(std::bit_cast<uint64_t>(std::get<0>(value))); break;
      case 1: out.u64(std::bit_cast<uint64_t>(std::get<1>(value))); break;
      case 2: out.u8(std::get<2>(value)); break;
      case 3: out.text(std::get<3>(value)); break;
      }
    }
  }

modkit::ItemPropValue readField(Reader& in,size_t kind) {
  check(in.number(1)==kind,"component field type mismatch");
  switch(kind) {
    case 0: {
      auto n=std::bit_cast<int64_t>(in.number(8));
      check(n>=-9007199254740992ll && n<=9007199254740992ll,"invalid component integer");
      return n;
      }
    case 1: {
      auto n=std::bit_cast<double>(in.number(8));
      check(std::isfinite(n),"invalid component number");
      return n;
      }
    case 2: return in.boolean();
    default: {
      auto value=in.text();
      check(value.size()<=4096 && GothicText::valid(value),"invalid component string");
      return value;
      }
    }
  }

// A saved delta is meaningful only against the original defaults and bindings.
// Code can change without changing this schema.
std::string bindingHash(const modkit::ComponentType& type,const Key& key) {
  Writer out;
  writeFields(out,type.placements.at(key.path));
  writeFields(out,type.state);
  out.u8(type.openDoor);
  out.u8(type.schedule);
  for(const auto& event:type.events) out.text(event);
  return BaseImport::sha256({reinterpret_cast<const char*>(out.out.data()),out.out.size()});
  }

struct SavedSource {
  EntityId id;
  std::optional<bool> sound;
  uint64_t readyAt=0;
  };

std::map<Key,SavedSource> readSources(Reader& data,uint64_t& nextEvent) {
  std::map<Key,SavedSource> sources;
  check(data.number(4)==1,"unknown component state version");
  nextEvent=data.number(8);
  check(nextEvent>0,"invalid event counter");
  for(auto count=data.number(4);count>0;--count) {
    auto [it,inserted]=sources.try_emplace(Key{data.text()});
    auto& record=it->second;
    record.id=EntityId{data.number(8)};
    check(inserted && record.id && record.id.raw!=UINT64_MAX,"invalid component identity");
    if(data.boolean()) {
      record.sound=data.boolean();
      record.readyAt=data.number(8);
      }
    }
  return sources;
  }

template<class State>
void writeBindings(Writer& out,const State& w) {
  out.count(w.bindings.size());
  for(const auto& [key,types]:w.bindings) {
    out.text(key.path);
    out.count(types.size());
    for(const auto& [type,schema]:types) {
      out.text(type);
      out.u32(schema->version);
      out.text(bindingHash(*schema,key));
      }
    }
  }

template<class State>
void checkBindings(Reader& in,const State& w) {
  check(in.number(4)==w.bindings.size(),"component package mismatch");
  for(const auto& [key,types]:w.bindings) {
    check(in.text()==key.path && in.number(4)==types.size(),"component binding mismatch");
    for(const auto& [type,schema]:types)
      check(in.text()==type && in.number(4)==schema->version && in.text()==bindingHash(*schema,key),
            "component schema mismatch");
    }
  }

template<class State>
void writeChanges(Writer& out,const State& w,bool live) {
  out.count(w.fields.size());
  for(const auto& [key,fields]:w.fields) {
    out.u64(key.first.raw);
    out.text(key.second);
    writeFields(out,fields);
    }
  out.count(w.pending.size());
  for(const auto& [order,event]:w.pending) {
    out.u64(event.due);
    out.u64(event.sequence);
    out.text(event.address);
    out.text(event.emitter);
    out.u8(event.reverse);
    out.u64(event.recipient.raw);
    if(event.recipient) {
      out.text(event.component);
      out.text(event.value);
      }
    else if(live) {
      out.u8(event.type);
      out.u8(uint8_t(event.message));
      out.i32(event.key);
      }
    }
  }

template<class State>
void readChanges(Reader& in,State& w,uint64_t nextEvent,std::set<uint64_t>& queued,bool live) {
  const auto changes=in.number(4);
  for(uint64_t i=0;i<changes;++i) {
    const EntityId id{in.number(8)};
    const auto type=in.text();
    const auto& schema=w.component(id,type);
    auto [it,inserted]=w.fields.try_emplace(std::pair{id,type});
    const auto count=in.number(4);
    check(inserted && count>0 && count<=schema.state.size(),"invalid component delta");
    for(uint64_t j=0;j<count;++j) {
      auto field=in.text();
      const auto def=schema.state.find(field);
      check(def!=schema.state.end(),"unknown component field");
      auto value=readField(in,def->second.index());
      check(value!=def->second && it->second.emplace(field,std::move(value)).second,"invalid component field");
      }
    }
  const auto n=in.number(4);
  for(uint64_t i=0;i<n;++i) {
    const auto due=in.number(8), seq=in.number(8);
    Event event{in.text(),in.text(),due,seq,in.boolean()};
    event.recipient=EntityId{in.number(8)};
    if(event.recipient) {
      event.component=in.text();
      event.value=in.text();
      const auto& schema=w.component(event.recipient,event.component);
      const bool signal=live && event.address==(event.reverse ? "untrigger" : "trigger");
      check((signal || (!event.reverse && event.emitter.empty())) && schema.events.contains(event.address) &&
            event.value.size()<=4096 && GothicText::valid(event.value),"invalid named component event");
      }
    else if(live) {
      event.type=TriggerEvent::Type(in.number(1));
      event.message=asset::MoverMessageType(in.number(1));
      event.key=std::bit_cast<int32_t>(uint32_t(in.number(4)));
      check(event.type<=TriggerEvent::T_Move && uint32_t(event.message)<=3 &&
            event.reverse==(event.type==TriggerEvent::T_Untrigger),"invalid pending signal");
      }
    check(w.entered && (live || !event.address.empty()) && seq>0 && seq<nextEvent && queued.insert(seq).second,
          "invalid pending event");
    w.pending.emplace(std::pair{due,seq},std::move(event));
    }
  }

void writeLogic(Writer& out,const Mechanism& m) {
  out.u8(m.interaction ? 1 : m.motion ? 2 : 3);
  if(m.interaction) {
    const auto& u=m.use;
    out.i32(u.state);
    out.u8(u.reverseState); out.u8(u.loopState); out.u8(u.locked); out.u8(u.isLockCracked);
    out.u64(u.started); out.u64(u.waitAnim); out.u64(u.offset);
    out.u8(u.pending); out.u8(u.untrigger);
    return;
    }
  const auto& r=m.receiver;
  out.u32(r.emitCount); out.u32(r.next); out.u32(r.count);
  out.count(r.keys.size());
  for(bool key:r.keys) out.u8(key);
  out.u8(r.disabled); out.u8(r.ticksEnabled); out.u64(r.emitTimeLast); out.u64(r.repeatTimeout);
  out.u8(r.pending);
  if(r.pending) {
    const auto& e=r.delayedEvent;
    out.text(e.target); out.text(e.emitter); out.u8(e.type); out.u64(e.timeBarrier);
    out.u8(uint8_t(e.move.msg)); out.i32(e.move.key);
    }
  if(m.motion) {
    const auto& p=m.movement;
    for(int i=0;i<16;++i) out.f32(m.motion->origin.at(i/4,i%4));
    out.u8(p.state); out.u64(p.frameTime); out.u32(p.frame); out.u32(p.targetFrame);
    }
  }

void readLogic(Reader& in,Mechanism& m) {
  auto u32=[&]{ return uint32_t(in.number(4)); };
  check(in.number(1)==(m.interaction ? 1u : m.motion ? 2u : 3u),"wrong logic type");
  if(m.interaction) {
    auto& u=m.use;
    u.state=std::bit_cast<int32_t>(u32());
    u.reverseState=in.boolean(); u.loopState=in.boolean(); u.locked=in.boolean(); u.isLockCracked=in.boolean();
    u.started=in.number(8); u.waitAnim=in.number(8); u.offset=in.number(8);
    u.pending=in.boolean(); u.untrigger=in.boolean();
    check(!u.pending || (u.waitAnim>=u.started && u.offset<=UINT64_MAX-u.waitAnim),"invalid interaction phase");
    return;
    }
  auto& r=m.receiver;
  r.emitCount=u32(); r.next=u32(); r.count=u32();
  const auto count=u32();
  check(count<=in.data.size(),"invalid puzzle size");
  r.keys.resize(count);
  for(auto&& key:r.keys) key=in.boolean();
  r.disabled=in.boolean(); r.ticksEnabled=in.boolean(); r.emitTimeLast=in.number(8); r.repeatTimeout=in.number(8);
  r.pending=in.boolean();
  if(r.pending) {
    auto& e=r.delayedEvent;
    e.target=in.text(); e.emitter=in.text(); e.type=TriggerEvent::Type(in.number(1)); e.timeBarrier=in.number(8);
    e.move.msg=asset::MoverMessageType(in.number(1)); e.move.key=std::bit_cast<int32_t>(u32());
    check(e.type<=TriggerEvent::T_Move && uint32_t(e.move.msg)<=3,"invalid delayed signal");
    }
  if(m.motion) {
    auto& p=m.movement;
    for(int i=0;i<16;++i) {
      const auto value=std::bit_cast<float>(u32());
      check(std::isfinite(value),"invalid mover origin");
      m.motion->origin.set(i/4,i%4,value);
      }
    p.state=MotionState::State(in.number(1)); p.frameTime=in.number(8); p.frame=u32(); p.targetFrame=u32();
    const auto n=m.motion->frames.size();
    check(p.state<=MotionState::SingleKey && (p.frame<n || (n==0 && p.frame==0)) &&
          (p.state==MotionState::Idle || (!m.motion->durations.empty() &&
           (p.state==MotionState::Loop ? p.targetFrame==UINT32_MAX :
            p.state==MotionState::Close ? p.targetFrame<p.frame : p.frame<=p.targetFrame && p.targetFrame<n))),
          "invalid mover key");
    if(p.state!=MotionState::Idle && p.state!=MotionState::OpenTimed)
      check(p.frameTime<=m.motion->durations.at(p.state==MotionState::Close ? p.frame-1 : p.frame),"invalid mover phase");
    }
  }

template<class State>
void writeWorld(Writer& out,const State& w) {
  out.text(w.indexHash);
  out.text(w.onStart);
  out.count(w.triggers.size());
  for(const auto& t:w.triggers) {
    out.text(t.owner.path);
    out.text(t.address);
    out.u8(uint8_t(t.handler));
    out.text(t.target);
    out.text(t.event);
    }
  writeBindings(out,w);
  out.u8(w.entered);
  Writer logic,defaults;
  for(const auto& [id,obj]:w.objects) {
    if(obj.removed) {
      out.u64(id.raw);
      out.u8(Removed);
      continue;
      }
    const auto initial=w.initial(obj.prototype);
    uint8_t changes=obj.created ? Created|Moved : 0;
    if(obj.transform!=initial.transform) changes|=Moved;
    if(obj.light!=initial.light) changes|=LightChanged;
    if(obj.sound!=initial.sound || obj.soundReadyAt!=0) changes|=SoundChanged;
    if(auto it=w.mechanisms.find(id);it!=w.mechanisms.end()) {
      logic.out.clear();
      defaults.out.clear();
      writeLogic(logic,it->second);
      const auto& def=w.definitions.at(obj.prototype);
      if(def.motion) {
        auto placed=def;
        State::placeMover(placed,obj);
        writeLogic(defaults,placed);
        }
      else writeLogic(defaults,def);
      if(logic.out!=defaults.out) changes|=LogicChanged;
      }
    if(!changes) continue;
    out.u64(id.raw);
    out.u8(changes);
    if(changes&Created) {
      out.text(obj.prototype.path);
      if(obj.item) out.u64(obj.item.raw);
      }
    if(changes&Moved) {
      out.u64(obj.transform.parent.raw);
      out.text(obj.transform.socket);
      out.vec(obj.transform.local.position);
      for(const auto& col:obj.transform.local.rotation.columns) out.vec(col);
      }
    if(changes&LightChanged) out.u8(obj.light.value());
    if(changes&SoundChanged) {
      out.u8(obj.sound.value());
      out.u64(obj.soundReadyAt);
      }
    if(changes&LogicChanged) out.out.insert(out.out.end(),logic.out.begin(),logic.out.end());
    }
  out.u64(0); // End of sparse records. Entity IDs start at one.
  writeChanges(out,w,false);
  }

// A dropped pickup keeps its UID even if the new entity belongs to another world.
struct SlotValidation {
  uint64_t firstCreated,nextId,nextItem,nextEvent;
  std::set<uint64_t> assigned{},items{},queued{};

  void checkItem(modkit::ItemUid uid) {
    check(uid && uid.raw<nextItem && items.insert(uid.raw).second,"invalid or duplicate item UID");
    }
  };

template<class State>
void readWorld(Reader& in,State& w,SlotValidation& ids,const auto& importPickup) {
  check(in.text()==w.indexHash,"catalogue mismatch");
  check(in.text()==w.onStart && in.number(4)==w.triggers.size(),"world logic changed");
  for(const auto& t:w.triggers)
    check(in.text()==t.owner.path && in.text()==t.address && in.number(1)==uint8_t(t.handler) &&
          in.text()==t.target && in.text()==t.event,"trigger binding mismatch");
  checkBindings(in,w);
  w.entered=in.boolean();
  uint64_t previous=0;
  for(;;) {
    const EntityId id{in.number(8)};
    if(!id) break;
    check(previous<id.raw && id.raw<ids.nextId,"invalid or duplicate ID");
    previous=id.raw;
    const auto changes=in.number(1);
    check(changes && !(changes&~uint64_t(Created|Removed|Moved|LightChanged|SoundChanged|LogicChanged)) &&
          (!(changes&Removed) || changes==Removed) && (!(changes&Created) || (changes&Moved)),"invalid changes");
    auto it=w.objects.find(id);
    if(changes&Created) {
      check(id.raw>=ids.firstCreated && ids.assigned.insert(id.raw).second,"invalid or duplicate ID");
      const Key key{in.text()};
      importPickup(key);
      const auto source=w.sources.find(key);
      check(source!=w.sources.end(),"unknown prototype");
      auto created=w.initial(key);
      created.created=true;
      if(source->second.pickup) created.item=modkit::ItemUid{in.number(8)};
      it=w.objects.emplace(id,std::move(created)).first;
      }
    check(it!=w.objects.end(),"unknown placement");
    auto& obj=it->second;
    if(changes&Removed) {
      obj.removed=true;
      obj.item={};
      continue;
      }
    if(changes&Moved) {
      obj.transform.parent.raw=in.number(8);
      obj.transform.socket=in.text();
      obj.transform.local.position=in.vec();
      for(auto& col:obj.transform.local.rotation.columns) col=in.vec();
      }
    if(changes&LightChanged) {
      check(obj.light.has_value(),"missing light component");
      obj.light=in.boolean();
      }
    if(changes&SoundChanged) {
      check(obj.sound.has_value(),"missing sound component");
      obj.sound=in.boolean();
      obj.soundReadyAt=in.number(8);
      }
    if(changes&LogicChanged) {
      const auto def=w.definitions.find(obj.prototype);
      check(def!=w.definitions.end(),"unknown mechanism");
      readLogic(in,w.mechanisms.emplace(id,def->second).first->second);
      }
    }
  // Resolve forward references and count only surviving pickup owners.
  for(const auto& [id,obj]:w.objects) {
    if(obj.removed) continue;
    w.checkTransform(id,obj.transform);
    if(w.sources.at(obj.prototype).pickup) ids.checkItem(obj.item);
    }
  w.bind();
  readChanges(in,w,ids.nextEvent,ids.queued,false);
  check(in.data.empty(),"trailing world data");
  }

Reader header(std::span<const uint8_t> bytes, const std::string& edition) {
  check(bytes.size()>=12,"missing header");
  Reader in{bytes.first(bytes.size()-4)};
  check(in.number(4)==Magic && in.number(4)==Version,"incompatible format");
  check(Reader{bytes.last(4)}.number(4)==worldChunkCrc32(bytes.data(),bytes.size()-4),"checksum mismatch");
  check(in.text()==edition,"different game edition");
  return in;
  }

bool validDigest(std::string_view value) {
  return value.size()==64 && value.find_first_not_of("0123456789abcdef")==std::string_view::npos;
  }

std::string digest(const std::vector<uint8_t>& bytes) {
  return BaseImport::sha256({reinterpret_cast<const char*>(bytes.data()),bytes.size()});
  }

fs::path regions(fs::path slot) {
  return slot+=".regions";
  }

// Only the manifest rename commits a generation. Readers never follow a chain
// of earlier saves. Keep the staging lock until obsolete blocks are reclaimed.
struct Publication {
  fs::path stage;
  std::set<std::string> live;

  explicit Publication(fs::path path) : stage(std::move(path)) {
    stage+=".tmp";
    fs::create_directories(stage.parent_path());
    check(fs::create_directory(stage),"staging path in use");
    }

  ~Publication() {
    std::error_code ignore;
    fs::remove(stage/"pending",ignore);
    fs::remove(stage,ignore);
    }

  void write(const fs::path& path,const std::vector<uint8_t>& bytes) const {
    const auto file=stage/"pending";
    std::ofstream out;
    out.exceptions(std::ios::failbit|std::ios::badbit);
    out.open(file,std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));
    out.close();
    check(gothicglb::readFile(file)==bytes,"write verification failed");
    fs::rename(file,path);
    }

  void collect(const fs::path& directory) const noexcept {
    try {
      for(const auto& entry:fs::directory_iterator(directory)) {
        const auto name=entry.path().filename().string();
        if(validDigest(name) && !live.contains(name) && fs::is_regular_file(entry.symlink_status()))
          fs::remove(entry.path());
        }
      }
    catch(...) { /* Retry cleanup on the next save. The manifest is committed. */ }
    }
  };
}

namespace {
constexpr std::string_view CollisionEnd=" kg"; // the last word of a collision before " at <x> <y> <z> <yaw>"

// "1.x schema 2" to {"1.x",2}
std::pair<std::string_view,uint32_t> packageSchema(std::string_view value) {
  constexpr std::string_view Separator=" schema ";
  const auto at=value.find(Separator);
  uint32_t   schema=0;
  if(at!=std::string_view::npos) {
    const auto number=value.substr(at+Separator.size());
    std::from_chars(number.data(),number.data()+number.size(),schema);
    }
  return {value.substr(0,at),schema};
  }

bool migrates(const Requirements& saved,const Requirements& active,const std::string& id) {
  const auto was=saved.find("package/"+id), now=active.find("package/"+id);
  if(was==saved.end() || now==active.end()) return false;
  const auto [oldMajor,oldSchema]=packageSchema(was->second);
  const auto [newMajor,newSchema]=packageSchema(now->second);
  // ModHost runs no migration from schema 0.
  return oldMajor==newMajor && oldSchema>0 && oldSchema<newSchema;
  }
}

void saveRequirements(SaveArchive& archive,const Requirements& required) {
  archive.setEntry("mods/requirements");
  archive.write(uint32_t(required.size()));
  for(const auto& [key,value]:required) archive.write(key,value);
  }

Requirements loadRequirements(SaveArchive& archive) {
  if(!archive.setEntry("mods/requirements"))
    throw std::runtime_error("Missing component dependencies");
  Requirements required;
  uint32_t count=0;
  archive.read(count);
  if(count>1000000) throw std::runtime_error("Invalid component dependency count");
  for(uint32_t i=0;i<count;++i) {
    std::string key, value;
    archive.read(key,value);
    if(!required.emplace(key,value).second) throw std::runtime_error("Duplicate component dependency: "+key);
    }
  return required;
  }

Requirements packageRequirements(const fs::path& packages,const fs::path& root,std::set<std::string>* migrations) {
  Requirements result;
  std::map<std::string,fs::path> dirs;
  std::vector<modkit::ModManifest> ordered;
  std::string error;
  if(!modkit::discoverMods(packages,modkit::disabledModIdsFromEnv(),ordered,dirs,error,false,root))
    throw std::runtime_error(error);
  if(!ordered.empty()) {
    modkit::ContentRegistry registry;
    std::vector<std::string> warnings;
    if(!modkit::ModHost::populateRegistryFromManifests(ordered,dirs,registry,root.empty(),warnings,error))
      throw std::runtime_error(error);
    for(const auto& [id,p]:registry.placements()) {
      if(p.kind!="entity" || p.disabled || p.collision.empty()) continue;
      auto& value=result["collision/"+id];
      value=p.worldId+"/"+p.collision+" mass="+std::to_string(p.massKg)+std::string(CollisionEnd)+" at";
      for(const float v:{p.pos->x,p.pos->y,p.pos->z,p.yaw}) value+=" "+gothicglb::jsonFloat(v);
      }
    }
  std::map<std::string,fs::path> assets;
  std::set<std::string> required;
  // The local override precedes package layers and has no package manifest.
  if(!root.empty() && fs::is_regular_file(root/"base.json")) {
    const auto content=Resources::contentDir();
    if(!content.empty() && fs::is_directory(content/"worlds")) {
      for(const auto& world:fs::directory_iterator(content/"worlds")) {
        if(!world.is_directory()) continue;
        const auto layer=world.path()/"components.wclayer";
        if(fs::is_regular_file(layer))
          result["asset/"+layer.lexically_relative(content).generic_string()]=BaseImport::sha256File(layer);
        }
      }
    }
  for(const auto& mod:ordered) {
    const auto& dir=dirs.at(mod.id);
    std::string inputs;
    const auto append=[&](const fs::path& path) {
      inputs+=BaseImport::sha256File(path);
      };
    for(const auto& file:mod.dataFiles) append(dir/file);
    if(mod.game && !mod.game->rulesFile.empty()) append(dir/mod.game->rulesFile);
    for(const auto& file:mod.patchFiles) append(dir/file);
    std::vector<fs::path> scripts;
    if(!modkit::resolveModScriptPaths(dir,mod,scripts,error)) throw std::runtime_error(mod.id+": "+error);
    for(const auto& script:scripts) append(script);
    if(migrations!=nullptr && fs::is_regular_file(dir/"scripts"/"migrations.luau")) migrations->insert(mod.id);
    if(!inputs.empty() || mod.kind==modkit::ModKind::Game || dir==root) {
      required.insert(mod.id);
      result["data/"+mod.id]=BaseImport::sha256(inputs);
      }
    // Stock geometry belongs to the immutable prepared base. For overlays,
    // hash the final resource at each logical name, including unloaded worlds.
    if(mod.id=="base_gothic" && dir==root) continue;
    const auto content=dir/"content";
    for(const char* type:{"worlds","meshes","collision"}) {
      const auto tree=content/type;
      if(!fs::is_directory(tree)) continue;
      for(const auto& f:fs::recursive_directory_iterator(tree)) {
        if(!f.is_regular_file()) continue;
        auto ext=f.path().extension().string();
        std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){ return char(std::tolower(c)); });
        if(ext==".png" || ext==".dds" || ext==".jpg" || ext==".jpeg") continue;
        const auto key=f.path().lexically_relative(content).generic_string();
        // The archive is derived from the indexed data. Sparse layers, unlike
        // whole-file overrides, can all contribute blocks to the same world.
        if(f.path().filename()=="components.wca" && f.path().parent_path().filename()=="entities") continue;
        if(f.path().filename()=="components.wclayer") {
          auto& chain=result["asset/"+key];
          chain=BaseImport::sha256(chain+mod.id+"/"+BaseImport::sha256File(f.path()));
          }
        else assets[key]=f.path();
        required.insert(mod.id);
        }
      }
    }
  for(const auto& [key,file]:assets) result["asset/"+key]=BaseImport::sha256File(file);
  // A package used only by another gameplay package is still required.
  for(auto it=ordered.rbegin();it!=ordered.rend();++it) {
    if(!required.count(it->id)) continue;
    required.insert(it->dependencies.begin(),it->dependencies.end());
    result["package/"+it->id]=it->version.substr(0,it->version.find('.'))+
                             ".x schema "+std::to_string(it->stateSchema);
    }
  return result;
  }

void requireCompatible(const Requirements& written,const Requirements& active,const std::set<std::string>& migrations) {
  auto saved=written;
  bool changed=false;
  for(const auto& id:migrations) {
    if(!migrates(written,active,id)) continue;
    changed=true;
    for(const auto& key:{"package/"+id,"data/"+id}) {
      saved.erase(key);
      if(const auto it=active.find(key);it!=active.end()) saved.insert(*it);
      }
    }
  // Earlier saves name a collision without its place. The place is the same only while the data is.
  for(auto& [key,value]:saved) {
    if(changed || !key.starts_with("collision/") || !value.ends_with(CollisionEnd)) continue;
    const auto it=active.find(key);
    if(it!=active.end() && it->second.starts_with(value+" at ")) value=it->second;
    }
  std::string missing;
  for(const auto& [key,version]:saved)
    if(key.starts_with("package/") && !active.contains(key))
      missing+=(missing.empty() ? "" : "\nMissing ")+key+" ("+version+")";
  if(!missing.empty()) throw std::runtime_error("Missing gameplay packages: "+missing);
  for(const auto prefix:{"package/","collision/","asset/","world/","data/"}) {
    for(const auto& [key,value]:saved) {
      if(!key.starts_with(prefix)) continue;
      const auto it=active.find(key);
      if(it==active.end() || it->second!=value)
        throw std::runtime_error("component schema mismatch for "+key+"\nRequires "+value+
                                 "\nFound "+(it==active.end() ? "missing" : it->second));
      }
    }
  if(active!=saved) {
    for(const auto& [key,value]:active)
      if(!saved.contains(key)) throw std::runtime_error("unexpected gameplay dependency "+key);
    throw std::runtime_error("invalid gameplay dependencies");
    }
  }

Requirements sceneRequirements(std::span<const Scene> scenes,const fs::path& packages) {
  auto dependencies=packageRequirements(packages);
  for(const auto& scene:scenes) {
    const auto dir=scene.directory/"entities";
    const auto name=readWorldChunkManifest(scene.directory).source.world;
    for(const char* file:{"index.bin","collision.bin","interaction.bin","motion.bin","signal.bin","pickup.bin","damage.bin"}) {
      if(fs::is_regular_file(dir/file)) dependencies["world/"+name+"/"+file]=BaseImport::sha256File(dir/file);
      }
    }
  return dependencies;
  }

// The same payload is used for every graphics and physics residency policy.
void saveMechanisms(Serialize& out,const Mechanisms& records) {
  Writer data;
  data.u32(1);
  data.count(records.size());
  for(const auto& [key,m]:records) {
    data.text(key.path);
    writeLogic(data,m);
    }
  out.setEntry("worlds/",out.worldName(),"/mechanisms");
  out.write(data.out);
  }

void loadMechanisms(Serialize& in,Mechanisms& records) {
  check(in.setEntry("worlds/",in.worldName(),"/mechanisms"),"missing mechanism state");
  std::vector<uint8_t> bytes;
  in.read(bytes);
  Reader data{bytes};
  check(data.number(4)==1 && data.number(4)==records.size(),"incompatible mechanism set");
  for(auto& [key,m]:records) {
    check(data.text()==key.path,"mechanism key mismatch");
    readLogic(data,m);
    }
  check(data.data.empty(),"trailing mechanism data");
  }

Requirements savedComponents(SaveArchive& archive,const std::string& entry) {
  check(archive.setEntry(entry),"missing component state");
  std::vector<uint8_t> bytes;
  archive.read(bytes);
  Reader data{bytes};
  uint64_t nextEvent=0;
  readSources(data,nextEvent);
  Requirements result;
  for(auto n=data.number(4);n>0;--n) {
    const auto path=data.text();
    for(auto types=data.number(4);types>0;--types) {
      const auto type=data.text();
      const auto version=data.number(4);
      result.emplace(type+" on "+path,"version "+std::to_string(version)+" defaults "+data.text());
      }
    }
  return result;
  }

Requirements declaredComponents(const modkit::ModHost& scripts) {
  Requirements result;
  for(const auto& type:scripts.componentTypes())
    for(const auto& [path,config]:type->placements)
      result.emplace(type->id+" on "+path,"version "+std::to_string(type->version)+" defaults "+bindingHash(*type,Key{path}));
  return result;
  }

std::vector<std::pair<Key,const modkit::PlacementDef*>> packagePlacements(const modkit::ContentRegistry& data,const std::string& world) {
  std::vector<std::pair<Key,const modkit::PlacementDef*>> result;
  const auto* def=data.findWorldByFile(world);
  const auto same=[](char a,char b){ return std::toupper(uint8_t(a))==std::toupper(uint8_t(b)); };
  for(const auto& [id,row]:data.placements()) {
    if(row.disabled || row.kind!="entity" || ((!def || row.worldId!=def->id) && !std::ranges::equal(row.worldId,world,same))) continue;
    result.emplace_back(Key::placed(world,row.ownerMod,id.substr(id.find(':')+1)),&row);
    }
  return result;
  }

std::vector<std::pair<Key,const modkit::WorldMobPlacementDef*>> worldMobs(const modkit::ContentRegistry& data,const std::string& world) {
  std::vector<std::pair<Key,const modkit::WorldMobPlacementDef*>> result;
  const auto* def=data.findWorldByFile(world);
  if(!def) return result;
  std::map<std::string,size_t> occurrences;
  for(const auto& mob:def->mobs) {
    const auto* type=data.findMob(mob.mobId);
    if(!type || type->disabled) continue;
    auto key=Key::placed(world,"authored",mob.mobId);
    if(const auto n=occurrences[mob.mobId]++) key=key.child("instance",std::to_string(n));
    result.emplace_back(std::move(key),&mob);
    }
  return result;
  }

void Simulation::saveSession(Serialize& out) const {
  check(!ticking,"cannot save an unfinished tick");
  const auto& w=worlds.at(active);
  Writer data;
  data.u32(1);
  data.u64(nextEvent);
  data.count(w.sources.size());
  for(const auto& [key,source]:w.sources) {
    data.text(key.path);
    data.u64(source.id.raw);
    const auto& instance=w.objects.at(source.id);
    data.u8(instance.sound.has_value());
    if(instance.sound) {
      data.u8(*instance.sound);
      data.u64(instance.soundReadyAt);
      }
    }
  writeBindings(data,w);
  writeChanges(data,w,true);
  out.setEntry("worlds/",out.worldName(),"/components");
  out.write(data.out);
  }

void Simulation::bindSession(modkit::ModHost* scripts,Serialize* saved,
                             const std::function<EntityId(const Key&,EntityId)>& resolve,
                             std::function<bool(EntityId)> open) {
  auto& w=current();
  std::map<Key,SavedSource> previous;
  std::vector<uint8_t> bytes;
  if(saved) {
    check(saved->setEntry("worlds/",saved->worldName(),"/components"),"missing component state");
    saved->read(bytes);
    }
  Reader data{bytes};
  if(saved) {
    previous=readSources(data,nextEvent);
    for(const auto& [key,record]:previous) {
      if(!record.sound) continue;
      const auto& catalogue=w.catalogueFor(key);
      const auto* row=catalogue ? catalogue->find(key) : nullptr;
      check(row && row->has(Kind::Sound),"unknown sound placement");
      }
    // Discard events posted by scene construction before restoring the queue.
    w.pending.clear();
    }
  openDoor=std::move(open);
  if(scripts) bindTypes(*scripts,[&](const Key& key) {
    const auto it=previous.find(key);
    check(!saved || it!=previous.end(),"missing component identity");
    const auto old=saved ? it->second.id : EntityId{};
    const auto id=resolve(key,old);
    check(!old || id==old,"component identity mismatch");
    return id;
    });
  if(saved) {
    for(const auto& [key,record]:previous)
      check(record.sound || w.bindings.contains(key),"unexpected component identity");
    checkBindings(data,w);
    std::set<uint64_t> queued;
    readChanges(data,w,nextEvent,queued,true);
    check(data.data.empty(),"trailing component data");
    }
  for(auto& [key,source]:w.sources) {
    if(!source.sound) continue;
    const auto it=previous.find(key);
    if(!source.id) {
      source.id=resolve(key,it==previous.end() ? EntityId{} : it->second.id);
      check(source.id && w.objects.emplace(source.id,w.initial(key)).second,"invalid sound identity");
      }
    if(it!=previous.end() && it->second.sound) {
      auto& obj=w.objects.at(source.id);
      obj.sound=it->second.sound;
      obj.soundReadyAt=it->second.readyAt;
      }
    if(!source.soundName.empty()) w.routes[source.soundName].sounds.push_back(source.id);
    }
  }

void Simulation::save(const fs::path& profile, uint32_t slot) const {
  check(!ticking,"cannot save an unfinished tick");
  const auto path=slotPath(profile,slot);
  Publication publication(path);
  std::vector<uint8_t> previous;
  if(fs::exists(path)) {
    previous=gothicglb::readFile(path);
    header(previous,edition);
    }
  const auto directory=regions(path);
  fs::create_directories(directory);
  check(!fs::is_symlink(directory),"invalid regions directory");
  Writer out;
  out.u32(Magic);
  out.u32(Version);
  out.text(edition);
  out.count(required.size());
  for(const auto& [key,value]:required) { out.text(key); out.text(value); }
  out.text(active);
  out.u64(now);
  out.u64(ids.peekNextEntity());
  out.u64(nextEvent);
  out.u64(ids.peekNextItem());
  out.count(inventory.size());
  for(const auto& [uid,prototype]:inventory) {
    out.u64(uid.raw);
    out.text(prototype.path);
    }
  out.count(worlds.size());
  for(const auto& [name,w]:worlds) {
    out.text(name);
    if(!w.savedBlock.empty() && fs::exists(directory/w.savedBlock)) {
      const auto file=directory/w.savedBlock;
      check(BaseImport::sha256File(file)==w.savedBlock,"world block checksum mismatch");
      out.count(fs::file_size(file));
      out.text(w.savedBlock);
      publication.live.insert(w.savedBlock);
      continue;
      }
    Writer block;
    writeWorld(block,w);
    out.count(block.out.size());
    const auto hash=digest(block.out);
    out.text(hash);
    publication.live.insert(hash);
    const auto file=directory/hash;
    if(!fs::exists(file)) publication.write(file,block.out);
    else check(gothicglb::readFile(file)==block.out,"world block checksum mismatch");
    if(name!=active) w.savedBlock=hash;
    }
  out.u32(worldChunkCrc32(out.out.data(),out.out.size()));
  if(previous!=out.out) publication.write(path,out.out);
  publication.collect(directory);
  }

Simulation Simulation::load(const fs::path& profile, uint32_t slot, std::string edition,
                            std::span<const Scene> scenes, const fs::path& packages) {
  const auto bytes=gothicglb::readFile(slotPath(profile,slot));
  auto in=header(bytes,edition);
  Requirements saved;
  for(auto n=in.number(4);n>0;--n) {
    const auto key=in.text();
    check(saved.emplace(key,in.text()).second,"duplicate gameplay requirement");
    }
  requireCompatible(saved,sceneRequirements(scenes,packages));
  Simulation game(std::move(edition),scenes,packages);
  game.active=in.text();
  game.now=in.number(8);
  const auto nextId=in.number(8);
  game.nextEvent=in.number(8);
  const auto nextItem=in.number(8);
  game.seedPlacements();
  const auto firstCreated=game.ids.peekNextEntity();
  check(nextId>=firstCreated && game.nextEvent>0 && nextItem>=game.ids.peekNextItem(),"invalid counters");
  game.ids.observeItem(modkit::ItemUid{nextItem-1});
  SlotValidation slotIds{firstCreated,nextId,nextItem,game.nextEvent};
  for(auto n=in.number(4);n>0;--n) {
    const modkit::ItemUid uid{in.number(8)};
    slotIds.checkItem(uid);
    Key key{in.text()};
    bool known=false;
    for(const auto& [name,w]:game.worlds)
      if(auto it=w.sources.find(key);it!=w.sources.end() && it->second.pickup) { known=true; break; }
    check(known,"unknown inventory prototype");
    game.inventory.emplace(uid,std::move(key));
    }
  game.ids.observeEntity(EntityId{nextId-1});
  check(in.number(4)==game.worlds.size(),"world set changed");
  for(auto& [name,w]:game.worlds) {
    check(in.text()==name,"catalogue mismatch");
    const auto size=in.number(4);
    const auto hash=in.text();
    check(validDigest(hash),"invalid block digest");
    const auto file=regions(slotPath(profile,slot))/hash;
    check(fs::file_size(file)==size,"invalid world block size");
    const auto data=gothicglb::readFile(file);
    check(digest(data)==hash,"world block checksum mismatch");
    Reader block{data};
    readWorld(block,w,slotIds,[&](const Key& key){ game.importPickup(w,key); });
    if(name!=game.active) w.savedBlock=hash;
    }
  check(game.worlds.contains(game.active) && game.current().entered,"invalid active world");
  check(in.data.empty(),"trailing bytes");
  return game; // Do not call enter() or replay startup on restore.
  }

}
