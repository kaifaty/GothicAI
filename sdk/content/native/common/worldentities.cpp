#include "worldentities.h"

#include "gothicglb.h"
#include "worldbinary.h"
#include "sha256.h"
#include <cstring>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <fstream>
#include <map>
#include <stdexcept>
#include <tuple>

namespace WorldEntities {
namespace {
namespace fs = std::filesystem;
constexpr uint32_t Version = 9;
constexpr uint32_t Magic = 0x544e4557; // WENT
constexpr const char* Files[] = {"start.bin","light.bin","sound.bin","model.bin","collision.bin","animation.bin",
                                 "interaction.bin","signal.bin","motion.bin","pickup.bin",
                                 "music.bin","particle.bin","camera.bin","damage.bin"};
static_assert(std::size(Files)==std::variant_size_v<Component>);

void check(bool ok, const std::string& message) {
  if(!ok) throw std::runtime_error("entity catalogue: "+message);
  }

void fragment(std::string_view s) {
  check(!s.empty() && s.find('/')==s.npos && s.find('\0')==s.npos,"invalid key segment: "+std::string(s));
  }

uint32_t count(size_t n) {
  check(n<=UINT32_MAX,"field exceeds 32 bits");
  return uint32_t(n);
  }

// Compare canonical fields directly with the old payload. The comparison uses
// the same field list as the writer, including lengths and signed float zero.
struct CompareBytes {
  std::span<const uint8_t> bytes;
  bool equal=true;
  void u8(uint8_t v) {
    if(bytes.empty() || bytes.front()!=v) equal=false;
    if(!bytes.empty()) bytes=bytes.subspan(1);
    }
  void u32(uint32_t v) {
    if(bytes.size()<4) { equal=false; return; }
    if(wcb::le32(bytes.data())!=v) equal=false;
    bytes=bytes.subspan(4);
    }
  void i32(int32_t v) { u32(uint32_t(v)); }
  void text(const std::string& v) {
    if(bytes.size()<v.size()) { equal=false; return; }
    if(std::memcmp(bytes.data(),v.data(),v.size())!=0) equal=false;
    bytes=bytes.subspan(v.size());
    }
  };

struct OutputBytes : wcb::ByteWriter {
  void text(const std::string& v) { out.insert(out.end(),v.begin(),v.end()); }
  };

template<class Sink>
struct Fields : Sink {
  using Sink::u8;
  using Sink::u32;
  using Sink::i32;
  void field(uint32_t v) { u32(v); }
  void field(int32_t v) { i32(v); }
  void field(const SceneCamera::Frame& f) {
    field(f.position.x); field(f.position.y); field(f.position.z); field(f.time); field(f.motion);
    }
  void field(const Motion::Frame& f) {
    field(f.position.x); field(f.position.y); field(f.position.z);
    field(f.rotation.w); field(f.rotation.x); field(f.rotation.y); field(f.rotation.z);
    }
  void field(uint8_t v) { u8(v); }
  void field(bool v) { u8(uint8_t(v)); }
  void field(float v) { check(std::isfinite(v),"non-finite float"); u32(std::bit_cast<uint32_t>(v)); }
  void field(const std::string& v) {
    u32(count(v.size()));
    this->text(v);
    }
  void field(asset::Color v) { u8(v.r); u8(v.g); u8(v.b); u8(v.a); }
  template<class T> void field(const std::vector<T>& v) {
    u32(count(v.size()));
    for(auto& x:v) field(x);
    }
  };

using Output=Fields<OutputBytes>;

struct Input {
  std::span<const uint8_t> bytes;

  std::span<const uint8_t> take(size_t n) {
    check(n<=bytes.size(),"truncated record");
    auto ret=bytes.first(n);
    bytes=bytes.subspan(n);
    return ret;
    }
  uint32_t u32() {
    const auto p=take(4);
    return uint32_t(p[0]) | uint32_t(p[1])<<8 | uint32_t(p[2])<<16 | uint32_t(p[3])<<24;
    }
  uint64_t u64() {
    const auto lo=u32();
    return lo | (uint64_t(u32())<<32);
    }
  void field(uint8_t& v) { v=take(1)[0]; }
  void field(uint32_t& v) { v=u32(); }
  void field(int32_t& v) { v=std::bit_cast<int32_t>(u32()); }
  void field(SceneCamera::Frame& f) {
    field(f.position.x); field(f.position.y); field(f.position.z); field(f.time); field(f.motion);
    }
  void field(Motion::Frame& f) {
    field(f.position.x); field(f.position.y); field(f.position.z);
    field(f.rotation.w); field(f.rotation.x); field(f.rotation.y); field(f.rotation.z);
    }
  void field(bool& v) { const auto n=take(1)[0]; check(n<=1,"invalid bool"); v=n!=0; }
  void field(float& v) { v=std::bit_cast<float>(u32()); check(std::isfinite(v),"non-finite float"); }
  void field(std::string& v) {
    const auto p=take(u32());
    v.assign(reinterpret_cast<const char*>(p.data()),p.size());
    }
  void field(asset::Color& v) { field(v.r); field(v.g); field(v.b); field(v.a); }
  template<class T> void field(std::vector<T>& v) {
    const auto n=u32();
    check(n<=bytes.size()/4,"bad animation length");
    v.resize(n);
    for(auto& x:v) field(x);
    }
  };

template<class IO, class... T>
void fields(IO& io, T&... values) { (io.field(values),...); }

template<class IO>
void decal(IO& io, Model& v) {
  fields(io,v.width,v.height,v.offsetX,v.offsetY,v.fps,v.alpha,v.weight,v.twoSided,v.ignoreDaylight);
  check(v.alpha<=6,"invalid decal blend");
  }

template<class IO>
void component(IO& io, Component& value) {
  std::visit([&](auto& v) {
    using T=std::decay_t<decltype(v)>;
    if constexpr(std::is_same_v<T,Start>) {
      fields(io,v.name,v.freePoint);
      }
    else if constexpr(std::is_same_v<T,Music>) {
      fields(io,v.name,v.fallback);
      }
    else if constexpr(std::is_same_v<T,Particle>) {
      fields(io,v.name,v.visual,v.effect,v.controlled,v.running,v.killWhenDone,v.facing,v.bias);
      check(v.facing<=2 && (!v.visual.empty() || v.controlled),"invalid particle");
      if(v.facing) {
        v.sprite.asset=v.visual;
        v.sprite.decal=true;
        decal(io,v.sprite);
        }
      }
    else if constexpr(std::is_same_v<T,SceneCamera>) {
      fields(io,v.name,v.positions,v.targets,v.duration,v.delay,v.movable,v.untrigger);
      for(const auto* track:{&v.positions,&v.targets})
        for(const auto& key:*track)
          check(key.motion<=6,"invalid camera motion");
      }
    else if constexpr(std::is_same_v<T,Damage>) {
      fields(io,v.name,v.amount,v.repeat,v.barrier,v.blunt,v.edge,v.fire,v.fly,v.magic,v.point,v.fall);
      }
    else if constexpr(std::is_same_v<T,Light>) {
      fields(io,v.name,v.preset,v.flare,v.cookie,v.color,v.range,v.cone,v.type,v.quality,
             v.stationary,v.enabled,v.movable,v.rangeScale,v.colors,v.rangeFps,v.colorFps,v.smoothRange,v.smoothColor);
      check(v.type<=3 && v.quality<=2 && v.range>=0,"invalid light");
      }
    else if constexpr(std::is_same_v<T,Sound>) {
      fields(io,v.name,v.clip,v.alternate,v.radius,v.volume,v.delay,v.variation,v.cone,v.startHour,v.endHour,
             v.mode,v.volumeType,v.enabled,v.ambient,v.obstruction);
      check(!v.clip.empty() && v.mode<=2 && v.volumeType<=1 && v.radius>=0,"invalid sound");
      }
    else if constexpr(std::is_same_v<T,Interaction>) {
      fields(io,v.name,v.target,v.key,v.combination,v.states,v.type,v.locked,v.rewind);
      check(v.type<=Interaction::Ladder,"invalid interaction");
      }
    else if constexpr(std::is_same_v<T,Signal>) {
      fields(io,v.name,v.target,v.destination,v.entrance,v.order,v.limit,v.delay,v.cooldown,v.key,
             v.type,v.message,v.enabled,v.untrigger,v.activate,v.touch,v.npc,v.player,v.object);
      check(v.type<=Signal::Adapter && v.message<=3 && v.delay>=0 && v.cooldown>=0,"invalid signal");
      }
    else if constexpr(std::is_same_v<T,Pickup>) {
      io.field(v.instance);
      check(!v.instance.empty(),"missing item prototype");
      }
    else if constexpr(std::is_same_v<T,Motion>) {
      fields(io,v.frames,v.speed,v.hold,v.behavior,v.easing,v.curve,v.orient);
      check(v.behavior<=4 && v.easing<=6 && v.curve<=1 && v.speed>=0 && v.hold>=0,"invalid motion");
      }
    else {
      io.field(v.asset);
      check(!v.asset.empty(),"missing resource name");
      if constexpr(std::is_same_v<T,Collision>) {
        io.field(v.massKg);
        check(std::isfinite(v.massKg) && v.massKg>=0,"invalid mass in kilograms");
        }
      if constexpr(std::is_same_v<T,Model>) {
        io.field(v.decal);
        if(v.decal) {
          decal(io,v);
          }
        else {
          fields(io,v.wind,v.strength);
          check(v.wind<=2,"invalid wind animation");
          }
        }
      }
    },value);
  }

Component emptyComponent(Kind kind) {
  switch(kind) {
    case Kind::Start:     return Start{};
    case Kind::Light:     return Light{};
    case Kind::Sound:     return Sound{};
    case Kind::Model:     return Model{};
    case Kind::Collision: return Collision{};
    case Kind::Animation: return Animation{};
    case Kind::Interaction: return Interaction{};
    case Kind::Signal:      return Signal{};
    case Kind::Motion:      return Motion{};
    case Kind::Pickup:      return Pickup{};
    case Kind::Music:       return Music{};
    case Kind::Particle:    return Particle{};
    case Kind::SceneCamera: return SceneCamera{};
    case Kind::Damage:      return Damage{};
    }
  throw std::runtime_error("entity catalogue: unknown component");
  }

template<class IO>
void geometry(IO& io, PlacementDetail& e) {
  io.field(e.socket);
  auto vec=[&](asset::Vec3& v){ fields(io,v.x,v.y,v.z); };
  vec(e.local.position);
  for(auto& axis:e.local.rotation.columns) vec(axis);
  vec(e.bounds.min);
  vec(e.bounds.max);
  for(unsigned i=0;i<3;++i)
    check(e.bounds.min[i]<=e.bounds.max[i],"invalid placement bounds");
  }

template<class IO>
void defaults(IO& io, auto& e) {
  if(e.has(Kind::Light)) io.field(e.lightEnabled);
  if(e.has(Kind::Sound)) {
    if constexpr(std::is_same_v<IO,Output>) {
      const auto& d=*e.sound;
      fields(io,d.enabled,d.name,d.radius,d.order);
      }
    else {
      auto d=std::make_shared<SoundDefaults>();
      fields(io,d->enabled,d->name,d->radius,d->order);
      check(d->radius>=0,"invalid sound radius");
      e.sound=std::move(d);
      }
    }
  }

// Parent rotations in imported worlds can include scale. Use the actual inverse.
Pose relative(const Pose& parent, const Pose& world) {
  const auto& m=parent.rotation;
  const auto cross=[](asset::Vec3 a,asset::Vec3 b) {
    return asset::Vec3{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
    };
  const auto dot=[](asset::Vec3 a,asset::Vec3 b){ return a.x*b.x+a.y*b.y+a.z*b.z; };
  const auto x=cross(m[1],m[2]), y=cross(m[2],m[0]), z=cross(m[0],m[1]);
  const float det=dot(m[0],x);
  check(std::abs(det)>1.e-12f,"singular parent transform");
  auto inverse=[&](asset::Vec3 v){ return asset::Vec3{dot(x,v)/det,dot(y,v)/det,dot(z,v)/det}; };
  Pose ret;
  const auto a=world.position,b=parent.position;
  ret.position=inverse({a.x-b.x,a.y-b.y,a.z-b.z});
  for(unsigned i=0;i<3;++i) ret.rotation[i]=inverse(world.rotation[i]);
  return ret;
  }

using Group = std::tuple<Kind,int32_t,int32_t>;
Group group(Kind kind, ChunkId cell) { return {kind,cell.x,cell.z}; }

// Parent references and block membership are local to this immutable index.
void validate(const std::vector<Entity>& rows, const std::string& world) {
  std::vector<uint8_t> state(rows.size(),0);
  for(uint32_t i=0;i<rows.size();++i) {
    const auto& e=rows[i];
    check(i==0 || rows[i-1].key<e.key,"duplicate or unsorted key: "+e.key.path);
    const auto separators=std::count(e.key.path.begin(),e.key.path.end(),'/');
    check(e.key.path.starts_with(world+"/") && e.key.path.find("//")==std::string::npos &&
          !e.key.path.ends_with('/') && e.key.path.find('\0')==std::string::npos &&
          separators>=2 && separators%2==0,"invalid placement key: "+e.key.path);
    check(e.mask<(1u<<std::size(Files)),"invalid component mask");
    if(separators>2)
      check(e.parent<rows.size(),"invalid attachment: "+e.key.path);
    uint32_t j=i;
    while(j!=NoParent) {
      check(j<rows.size(),"invalid parent: "+e.key.path);
      if(state[j]==2) break;
      check(state[j]==0,"parent cycle: "+rows[j].key.path);
      state[j]=1;
      j=rows[j].parent;
      }
    for(j=i;j!=NoParent && state[j]==1;j=rows[j].parent) state[j]=2;
    }
  }

void checkSocket(const std::vector<Entity>& rows,const PlacementDetail& d) {
  const auto& e=rows[d.owner];
  if(d.socket.empty() && std::count(e.key.path.begin(),e.key.path.end(),'/')==2) return;
  const auto object=std::string_view(e.key.path).substr(e.key.path.rfind('/')+1);
  check(e.parent<rows.size() && rows[e.parent].key.child(d.socket,object)==e.key,
        "invalid attachment: "+e.key.path);
  }

auto cellKey(ChunkId cell) { return std::pair{cell.x,cell.z}; }

using Cells = std::map<std::pair<int32_t,int32_t>,std::vector<uint32_t>>;
using Groups = std::map<Group,std::vector<uint32_t>>;

template<class WritePage,class Detail,class WriteBlock>
Output writeDirectory(Output& index,const std::vector<Entity>& entities,const Cells& cells,
                      const Groups& grouped,WritePage page,Detail detail,WriteBlock block) {
  Output pages;
  index.u32(count(cells.size()));
  for(const auto& [cell,owners]:cells) {
    index.i32(cell.first);
    index.i32(cell.second);
    index.u32(count(owners.size()));
    const auto at=pages.out.size();
    for(auto owner:owners) index.u32(owner);
    page(pages,owners,[&](auto& sink) {
      for(auto owner:owners) {
        auto d=detail(owner);
        checkSocket(entities,d);
        geometry(sink,d);
        }
      });
    index.u32(count(pages.out.size()-at));
    index.u32(worldChunkCrc32(pages.out.data()+at,pages.out.size()-at));
    }
  index.u32(count(grouped.size()));
  for(const auto& [key,owners]:grouped) {
    const auto [kind,x,z]=key;
    index.u8(uint8_t(kind));
    index.i32(x);
    index.i32(z);
    index.u32(count(owners.size()));
    for(auto owner:owners) index.u32(owner);
    block(index,kind,owners);
    }
  return pages;
  }

// The pinned v2 base has inline WENT v8 records. Normalize just its directory
// and placement bytes. Component payloads stay in their original files.
Output projectInline(Input& in,std::vector<Entity>& rows,Output& index,const std::string& name) {
  Cells cells;
  Groups grouped;
  std::vector<PlacementDetail> details(rows.size());
  for(uint32_t i=0;i<rows.size();++i) {
    auto& e=rows[i];
    in.field(e.key.path);
    e.parent=in.u32();
    details[i].owner=i;
    geometry(in,details[i]);
    fields(in,e.cell.x,e.cell.z,e.mask);
    defaults(in,e);
    cells[cellKey(e.cell)].push_back(i);
    for(size_t t=0;t<std::size(Files);++t)
      if(e.has(Kind(t))) grouped[group(Kind(t),e.cell)].push_back(i);
    }
  validate(rows,name);
  return writeDirectory(index,rows,cells,grouped,
    [](Output& out,const auto&,auto encode){encode(out);},
    [&](uint32_t i) {return std::move(details[i]);},
    [&](Output& out,Kind,const auto&) {out.u32(in.u32());out.u32(in.u32());});
  }

// cook.bin binds the converter settings and the previous WENT directory.
// The directory supplies the per-record key (kind, cell, ordered owner keys),
// payload lengths and checksums. A hit also requires exact source field equality.
std::string cookStamp(const BuildInput& input,const WorldChunkManifest& world,std::span<const uint8_t> index) {
  Output dependencies;
  dependencies.field(world.source.world);
  dependencies.u32(Version);
  dependencies.u32(ChunkId::Size);
  dependencies.field(input.revision);
  Sha256 digest;
  digest.update("WCA1",4);
  digest.update(dependencies.out.data(),dependencies.out.size());
  digest.update(index.data(),index.size());
  return digest.finish();
  }

// Both directories are sorted by kind and cell. Keep a single file open
// across matching records and read directly into the next generation's pack.
struct PriorPack {
  fs::path directory;
  std::ifstream file;
  const char* name=nullptr;
  uint64_t position=0;

  explicit PriorPack(const fs::path& directory):directory(directory) {}

  template<class Record,class Encode>
  bool append(Output& destination,const char* pack,const Record* old,Encode encode,size_t& corrupt) {
    auto& out=destination.out;
    const auto at=out.size();
    if(old) {
      if(pack!=name) {
        name=pack;
        file=std::ifstream(directory/pack,std::ios::binary);
        position=0;
        }
      bool valid=false;
      if(file && old->size<=256u*1024*1024) {
        if(position!=old->offset)
          file.seekg(std::streamoff(old->offset));
        out.resize(at+old->size);
        file.read(reinterpret_cast<char*>(out.data()+at),old->size);
        position=old->offset+old->size;
        valid=file && worldChunkCrc32(out.data()+at,old->size)==old->checksum;
        }
      if(valid) {
        Fields<CompareBytes> match;
        match.bytes=std::span(out).subspan(at);
        encode(match);
        if(match.equal && match.bytes.empty()) return true;
        }
      else ++corrupt;
      out.resize(at);
      }
    encode(destination);
    return false;
    }
  };

fs::path createStaging(const fs::path& destination) {
  for(unsigned i=0;;++i) {
    auto staging=destination;
    staging+=".tmp."+std::to_string(i);
    if(fs::create_directories(staging)) return staging;
    }
  }

void checkGrid(const WorldChunkManifest& world) {
  fragment(world.source.world);
  check(world.chunkSize==ChunkId::Size,"world grid differs");
  }

} // namespace

Key Key::placed(std::string_view world, std::string_view provider, std::string_view object) {
  fragment(world); fragment(provider); fragment(object);
  return {std::string(world)+"/"+std::string(provider)+"/"+std::string(object)};
  }

Key Key::child(std::string_view socket, std::string_view object) const {
  fragment(socket); fragment(object);
  return {path+"/"+std::string(socket)+"/"+std::string(object)};
  }

fs::path BuildInput::newDestination(fs::path path,bool allowEmpty) const {
  if(!path.has_filename()) path=path.parent_path();
  check(!path.empty() && (!fs::exists(path) ||
        (allowEmpty && fs::is_directory(fs::symlink_status(path)) && fs::is_empty(path))),
        "destination already exists: "+path.string());
  if(!previous.empty()) {
    const auto prior=fs::weakly_canonical(fs::absolute(previous));
    auto ancestor=fs::weakly_canonical(fs::absolute(path));
    const bool present=fs::exists(prior);
    for(;;) {
      // A case-insensitive volume can give the same directory two spellings.
      check(ancestor!=prior && !(present && fs::exists(ancestor) && fs::equivalent(ancestor,prior)),
            "destination inside the previous generation");
      if(ancestor==ancestor.root_path()) break;
      ancestor=ancestor.parent_path();
      }
    }
  return path;
  }

std::string BuildStats::summary() const {
  return "entity cook: "+reason+", blocks reused="+std::to_string(reused)+" rebuilt="+std::to_string(rebuilt)+
         " new="+std::to_string(added)+" changed="+std::to_string(changed)+" corrupt="+std::to_string(corrupt)+
         " removed="+std::to_string(removed)+", pages reused="+std::to_string(pagesReused)+
         " rebuilt="+std::to_string(pagesRebuilt)+" corrupt="+std::to_string(damagedPages);
  }

BuildStats Catalogue::write(const fs::path& output, const WorldChunkManifest& world,
                            std::vector<Placement> placements, const BuildInput& input) {
  checkGrid(world);
  const auto destination=input.newDestination(output);
  std::sort(placements.begin(),placements.end(),[](auto& a,auto& b){return a.key<b.key;});
  Output index;
  index.u32(Magic);
  index.u32(Version);
  index.field(world.source.world);
  index.u64(world.source.size);
  index.u32(world.source.crc32);
  index.u32(ChunkId::Size);
  index.u32(count(placements.size()));
  std::vector<Entity> entities;
  entities.reserve(placements.size());
  Cells cells;
  Groups grouped;
  for(auto& p:placements) {
    auto& e=entities.emplace_back();
    e.key=p.key;
    if(!p.parent.path.empty()) {
      auto parent=std::lower_bound(placements.begin(),placements.end(),p.parent,[](auto& a,auto& b){return a.key<b;});
      check(parent!=placements.end() && parent->key==p.parent,"missing parent "+p.parent.path+" for "+p.key.path);
      e.parent=count(size_t(parent-placements.begin()));
      }
    const auto& pos=p.world.position;
    check(std::abs(pos.x)<1.e13f && std::abs(pos.z)<1.e13f,"invalid position: "+p.key.path);
    e.cell=ChunkId::fromPosition(pos.x,pos.z);
    for(const auto& c:p.components) {
      check(!c.valueless_by_exception() && !e.has(Kind(c.index())),"duplicate component: "+p.key.path);
      e.mask|=1u<<c.index();
      if(const auto* light=std::get_if<Light>(&c)) e.lightEnabled=light->enabled;
      if(const auto* sound=std::get_if<Sound>(&c)) {
        check(sound->radius>=0,"invalid sound radius");
        e.sound=std::make_shared<SoundDefaults>(SoundDefaults{sound->name,sound->radius,p.soundOrder,sound->enabled});
        }
      grouped[group(Kind(c.index()),e.cell)].push_back(count(entities.size()-1));
      }
    cells[cellKey(e.cell)].push_back(count(entities.size()-1));
    index.field(e.key.path);
    index.u32(e.parent);
    index.u32(e.mask);
    defaults(index,e);
    }
  validate(entities,world.source.world);
  BuildStats stats;
  Catalogue previous;
  stats.reason="clean";
  if(!input.previous.empty()) {
    stats.reason="metadata missing or invalid";
    try {
      const auto path=input.previous/"cook.bin";
      const auto file=input.previous/"index.bin";
      if(fs::file_size(path)==64 && fs::file_size(file)<=512u*1024*1024) {
        const auto stamp=gothicglb::readFile(path);
        const auto bytes=gothicglb::readFile(file);
        if(cookStamp(input,world,bytes)!=std::string(stamp.begin(),stamp.end()))
          stats.reason="converter, settings or index changed";
        else {
          // A local edit changes the whole-world CRC. Validate against the
          // old source stamp, then check each candidate range independently.
          Input header{bytes};
          check(header.u32()==Magic && header.u32()==Version,"unsupported cook directory");
          std::string name;
          header.field(name);
          check(name==world.source.world,"different world");
          WorldChunkManifest old;
          old.chunkSize=ChunkId::Size;
          old.source.world=name;
          old.source.size=header.u64();
          old.source.crc32=header.u32();
          previous=decode(input.previous,old,bytes,true);
          stats.reason="incremental";
          }
        }
      }
    catch(const std::runtime_error&) {
      stats.reason="metadata missing or invalid";
      }
    }
  auto sameOwners=[&](const auto& owners,std::span<const uint32_t> old,bool page) {
    return std::equal(owners.begin(),owners.end(),old.begin(),old.end(),[&](uint32_t a,uint32_t b) {
      const auto& left=entities[a];
      const auto& right=previous.rows[b];
      if(left.key!=right.key) return false;
      if(!page) return true;
      if(left.parent==NoParent || right.parent==NoParent) return left.parent==right.parent;
      return entities[left.parent].key==previous.rows[right.parent].key;
      });
    };
  for(const auto& part:previous.blocks())
    if(!grouped.contains(group(part.kind,part.cell))) ++stats.removed;
  PriorPack prior(input.previous);
  std::array<Output,std::size(Files)> packs;
  auto pages=writeDirectory(index,entities,cells,grouped,[&](Output& out,const auto& owners,auto encode) {
    const auto cell=entities[owners.front()].cell;
    const auto it=std::lower_bound(previous.locations.begin(),previous.locations.end(),cellKey(cell),
                                   [](const Page& p,auto key){return cellKey(p.cell)<key;});
    const bool match=it!=previous.locations.end() && it->cell==cell &&
      sameOwners(owners,std::span(previous.pageOwners).subspan(it->first,it->count),true);
    if(prior.append(out,"pages.bin",match ? &*it : nullptr,encode,stats.damagedPages))
      ++stats.pagesReused;
    else
      ++stats.pagesRebuilt;
    },[&](uint32_t owner) {
      const auto& p=placements[owner];
      const auto parent=entities[owner].parent;
      const auto pose=parent==NoParent ? p.world : relative(placements[parent].world,p.world);
      return PlacementDetail{owner,p.socket,pose,p.bounds};
      },[&](Output& out,Kind kind,const auto& owners) {
    auto& pack=packs[size_t(kind)];
    const auto at=pack.out.size();
    const auto* old=previous.block(kind,entities[owners.front()].cell);
    const auto corrupt=stats.corrupt;
    auto encode=[&](auto& sink) {
      for(auto owner:owners) {
        auto& parts=placements[owner].components;
        auto part=std::find_if(parts.begin(),parts.end(),[&](auto& c){return c.index()==size_t(kind);});
        component(sink,*part);
        }
      };
    if(prior.append(pack,Files[size_t(kind)],old && sameOwners(owners,old->owners,false) ? old : nullptr,
                    encode,stats.corrupt))
      ++stats.reused;
    else {
      ++stats.rebuilt;
      if(!old) ++stats.added;
      else if(corrupt==stats.corrupt) ++stats.changed;
      }
    out.u32(count(pack.out.size()-at));
    out.u32(worldChunkCrc32(pack.out.data()+at,pack.out.size()-at));
    });
  index.u32(worldChunkCrc32(index.out.data(),index.out.size()));

  const auto stamp=cookStamp(input,world,index.out);
  const auto staging=createStaging(destination);
  try {
    for(size_t i=0;i<packs.size();++i)
      if(!packs[i].out.empty())
        gothicglb::writeFile(staging/Files[i],packs[i].out.data(),packs[i].out.size());
    if(!pages.out.empty())
      gothicglb::writeFile(staging/"pages.bin",pages.out.data(),pages.out.size());
    gothicglb::writeFile(staging/"index.bin",index.out.data(),index.out.size());
    gothicglb::writeFile(staging/"cook.bin",stamp.data(),stamp.size());
    const auto cooked=open(staging,world);
    for(const auto& page:cooked.pages())
      for(const auto& d:cooked.details(page.cell)) {
        const auto& p=placements[d.owner];
        const auto parent=entities[d.owner].parent;
        const auto pose=parent==NoParent ? p.world : relative(placements[parent].world,p.world);
        check(d.local==pose && d.socket==p.socket && d.bounds.min==p.bounds.min &&
              d.bounds.max==p.bounds.max,"placement round trip differs");
        }
    for(const auto& block:cooked.blocks())
      for(const auto& entry:cooked.read(block.kind,block.cell)) {
        const auto& parts=placements[entry.entity].components;
        check(std::find(parts.begin(),parts.end(),entry.value)!=parts.end(),"round trip differs");
        }
    fs::rename(staging,destination);
    return stats;
    }
  catch(...) {
    std::error_code ignore;
    fs::remove_all(staging,ignore);
    throw;
    }
  }

Catalogue Catalogue::open(const fs::path& directory, const WorldChunkManifest& world) {
  return decode(directory,world,gothicglb::readFile(directory/"index.bin"),false);
  }

Catalogue Catalogue::decode(const fs::path& directory,const WorldChunkManifest& world,
                            std::span<const uint8_t> bytes,bool archived) {
  checkGrid(world);
  Input in{bytes};
  check(in.u32()==Magic,"unsupported index");
  const auto version=in.u32();
  check(version==Version || (!archived && version==8),"unsupported index");
  check(bytes.size()>=12 && Input{std::span<const uint8_t>(bytes).last(4)}.u32()==worldChunkCrc32(bytes.data(),bytes.size()-4),"corrupt index");
  in.bytes=in.bytes.first(in.bytes.size()-4);
  std::string name;
  in.field(name);
  check(name==world.source.world && in.u64()==world.source.size && in.u32()==world.source.crc32 &&
        in.u32()==ChunkId::Size,"stale world or grid: "+name);
  Catalogue result;
  result.root=directory;
  result.source=world.source;
  const auto n=in.u32();
  check(n<=in.bytes.size()/(version==8 ? 96 : 12),"invalid entity count");
  result.rows.resize(n);
  Output projection;
  if(version==8) {
    result.inlinePages=projectInline(in,result.rows,projection,name).out;
    check(in.bytes.empty(),"trailing inline index data");
    in.bytes=projection.out;
    }
  else {
    for(auto& e:result.rows) {
      in.field(e.key.path);
      e.parent=in.u32();
      e.mask=in.u32();
      defaults(in,e);
      }
    validate(result.rows,name);
    }
  const auto pageCount=in.u32();
  check(pageCount<=n && pageCount<=in.bytes.size()/24,"invalid page count");
  result.locations.reserve(pageCount);
  result.pageOwners.reserve(n);
  uint64_t end=0;
  std::vector<uint32_t> remaining(n,UINT32_MAX);
  for(uint32_t i=0;i<pageCount;++i) {
    const ChunkId cell{std::bit_cast<int32_t>(in.u32()),std::bit_cast<int32_t>(in.u32())};
    check(i==0 || cellKey(result.locations.back().cell)<cellKey(cell),"unsorted page");
    Page page;
    page.cell=cell;
    page.first=count(result.pageOwners.size());
    page.count=in.u32();
    check(page.count>0 && page.count<=n-page.first,"invalid page length");
    for(uint32_t j=0;j<page.count;++j) {
      const auto owner=in.u32();
      check(owner<n && remaining[owner]==UINT32_MAX && (!j || result.pageOwners.back()<owner),"bad page owner");
      result.pageOwners.push_back(owner);
      result.rows[owner].cell=cell;
      remaining[owner]=result.rows[owner].mask;
      }
    page.offset=end;
    page.size=in.u32();
    page.checksum=in.u32();
    check(page.count<=page.size/76,"short placement page");
    result.locations.push_back(page);
    end+=page.size;
    }
  check(result.pageOwners.size()==n,"missing page owner");
  if(end && !archived)
    check((version==8 ? result.inlinePages.size() : fs::file_size(directory/"pages.bin"))==end,"wrong file size: pages.bin");
  std::array<uint64_t,std::size(Files)> sizes{};
  const auto blocks=in.u32();
  check(blocks<=in.bytes.size()/25,"invalid block count");
  result.directory.reserve(blocks);
  for(uint32_t i=0;i<blocks;++i) {
    uint8_t tag=0;
    in.field(tag);
    check(tag<std::size(Files),"unknown block kind");
    const auto kind=Kind(tag);
    const ChunkId cell{std::bit_cast<int32_t>(in.u32()),std::bit_cast<int32_t>(in.u32())};
    if(i) {
      const auto& prev=result.directory.back();
      check(group(prev.kind,prev.cell)<group(kind,cell),"unsorted block");
      }
    auto& block=result.directory.emplace_back();
    block.kind=kind;
    block.cell=cell;
    const auto owners=in.u32();
    check(owners>0 && owners<=n && owners<=in.bytes.size()/4,"bad owner count");
    block.owners.reserve(owners);
    for(uint32_t j=0;j<owners;++j) {
      const auto owner=in.u32();
      check(owner<n && result.rows[owner].cell==cell && (remaining[owner]&(1u<<tag)) &&
            (!j || block.owners.back()<owner),"bad block owner");
      remaining[owner]&=~(1u<<tag);
      block.owners.push_back(owner);
      }
    block.size=in.u32();
    block.checksum=in.u32();
    check(block.size>=block.owners.size()*4,"invalid block size");
    auto& offset=sizes[size_t(block.kind)];
    block.offset=offset;
    offset+=block.size;
    }
  check(std::all_of(remaining.begin(),remaining.end(),[](auto mask){return mask==0;}),"missing component block");
  check(in.bytes.empty(),"trailing index data");
  for(size_t i=0;i<sizes.size();++i)
    if(!archived && sizes[i]!=0)
      check(fs::file_size(directory/Files[i])==sizes[i],std::string("wrong file size: ")+Files[i]);
  return result;
  }

const char* Catalogue::blockFile(Kind kind) {return Files[size_t(kind)];}

// WCA embeds the canonical WENT directory, including owner order and payload CRCs.
std::vector<uint8_t> Catalogue::indexBytes() const {
  Output index;
  index.u32(Magic);
  index.u32(Version);
  index.field(source.world);
  index.u64(source.size);
  index.u32(source.crc32);
  index.u32(ChunkId::Size);
  index.u32(count(rows.size()));
  for(const auto& row:rows) {
    index.field(row.key.path);
    index.u32(row.parent);
    index.u32(row.mask);
    defaults(index,row);
    }
  index.u32(count(locations.size()));
  for(const auto& page:locations) {
    index.i32(page.cell.x);
    index.i32(page.cell.z);
    index.u32(page.count);
    for(uint32_t i=0;i<page.count;++i) index.u32(pageOwners[page.first+i]);
    index.u32(page.size);
    index.u32(page.checksum);
    }
  index.u32(count(directory.size()));
  for(const auto& block:directory) {
    index.u8(uint8_t(block.kind));
    index.i32(block.cell.x);
    index.i32(block.cell.z);
    index.u32(count(block.owners.size()));
    for(auto owner:block.owners) index.u32(owner);
    index.u32(block.size);
    index.u32(block.checksum);
    }
  index.u32(worldChunkCrc32(index.out.data(),index.out.size()));
  return std::move(index.out);
  }

const Entity* Catalogue::find(const Key& key) const {
  auto it=std::lower_bound(rows.begin(),rows.end(),key,[](auto& row,auto& k){return row.key<k;});
  return it!=rows.end() && it->key==key ? &*it : nullptr;
  }

const Block* Catalogue::block(Kind kind, ChunkId cell) const {
  const auto key=group(kind,cell);
  auto it=std::lower_bound(directory.begin(),directory.end(),key,[](auto& b,auto& k){return group(b.kind,b.cell)<k;});
  return it!=directory.end() && it->kind==kind && it->cell==cell ? &*it : nullptr;
  }

std::vector<PlacementDetail> Catalogue::details(ChunkId cell) const {
  auto page=std::lower_bound(locations.begin(),locations.end(),cellKey(cell),
                             [](const Page& p,auto key){return cellKey(p.cell)<key;});
  if(page==locations.end() || page->cell!=cell) return {};
  const auto bytes=pageBytes(*page);
  Input in{bytes};
  std::vector<PlacementDetail> result(page->count);
  for(uint32_t i=0;i<page->count;++i) {
    auto& d=result[i];
    d.owner=pageOwners[page->first+i];
    geometry(in,d);
    checkSocket(rows,d);
    }
  check(in.bytes.empty(),"trailing placement data");
  return result;
  }

std::vector<Entry> Catalogue::read(Kind kind, ChunkId cell, const std::atomic_bool* cancelled) const {
  const auto* part=block(kind,cell);
  if(!part || (cancelled && cancelled->load(std::memory_order_relaxed))) return {};
  const auto bytes=blockBytes(*part,cancelled);
  return decodeBlock(*part,bytes,cancelled);
  }

std::vector<Entry> Catalogue::decodeBlock(const Block& part,std::span<const uint8_t> bytes,const std::atomic_bool* cancelled) const {
  if(cancelled && cancelled->load(std::memory_order_relaxed)) return {};
  Input in{bytes};
  std::vector<Entry> result;
  result.reserve(part.owners.size());
  for(auto owner:part.owners) {
    if(cancelled && cancelled->load(std::memory_order_relaxed)) return {};
    auto value=emptyComponent(part.kind);
    component(in,value);
    const auto& row=rows[owner];
    if(const auto* l=std::get_if<Light>(&value))
      check(row.lightEnabled==l->enabled,"light defaults differ");
    if(const auto* s=std::get_if<Sound>(&value))
      check(row.sound->enabled==s->enabled && row.sound->name==s->name && row.sound->radius==s->radius,"sound defaults differ");
    result.push_back({owner,std::move(value)});
    }
  check(in.bytes.empty(),"unexpected trailing component data");
  return result;
  }

} // namespace WorldEntities
