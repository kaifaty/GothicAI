#include "worldentities.h"

#include "gothicglb.h"
#include "worldchunkbinary.h"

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
constexpr uint32_t Version = 8;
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

struct Output : wcb::Writer {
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
  void field(float v) { check(std::isfinite(v),"non-finite float"); f32(v); }
  void field(const std::string& v) {
    u32(count(v.size()));
    out.insert(out.end(),v.begin(),v.end());
    }
  void field(asset::Color v) { u8(v.r); u8(v.g); u8(v.b); u8(v.a); }
  template<class T> void field(const std::vector<T>& v) {
    u32(count(v.size()));
    for(auto& x:v) field(x);
    }
  };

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
void geometry(IO& io, Entity& e) {
  auto vec=[&](asset::Vec3& v){ fields(io,v.x,v.y,v.z); };
  vec(e.local.position);
  for(auto& axis:e.local.rotation.columns) vec(axis);
  vec(e.bounds.min);
  vec(e.bounds.max);
  for(unsigned i=0;i<3;++i)
    check(e.bounds.min[i]<=e.bounds.max[i],"invalid bounds: "+e.key.path);
  }

template<class IO>
void defaults(IO& io, Entity& e) {
  if(e.has(Kind::Light)) io.field(e.lightEnabled);
  if(e.has(Kind::Sound)) {
    fields(io,e.soundEnabled,e.soundName,e.soundRadius);
    if constexpr(std::is_same_v<IO,Output>) io.u32(e.soundOrder);
    else e.soundOrder=io.u32();
    check(e.soundRadius>=0,"invalid sound radius");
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
std::vector<Block> layout(const std::vector<Entity>& rows, const std::string& world) {
  std::map<Group,std::vector<uint32_t>> grouped;
  std::vector<uint8_t> state(rows.size(),0);
  for(uint32_t i=0;i<rows.size();++i) {
    const auto& e=rows[i];
    check(i==0 || rows[i-1].key<e.key,"duplicate or unsorted key: "+e.key.path);
    const auto separators=std::count(e.key.path.begin(),e.key.path.end(),'/');
    check(e.key.path.starts_with(world+"/") && e.key.path.find("//")==std::string::npos &&
          !e.key.path.ends_with('/') && e.key.path.find('\0')==std::string::npos &&
          separators>=2 && separators%2==0,"invalid placement key: "+e.key.path);
    check(e.mask<(1u<<std::size(Files)),"invalid component mask");
    if(!e.socket.empty() || separators>2) {
      const auto object=std::string_view(e.key.path).substr(e.key.path.rfind('/')+1);
      check(e.parent<rows.size() && rows[e.parent].key.child(e.socket,object)==e.key,
            "invalid attachment: "+e.key.path);
      }
    uint32_t j=i;
    while(j!=NoParent) {
      check(j<rows.size(),"invalid parent: "+e.key.path);
      if(state[j]==2) break;
      check(state[j]==0,"parent cycle: "+rows[j].key.path);
      state[j]=1;
      j=rows[j].parent;
      }
    for(j=i;j!=NoParent && state[j]==1;j=rows[j].parent) state[j]=2;
    for(unsigned k=0;k<std::size(Files);++k)
      if(e.has(Kind(k))) grouped[group(Kind(k),e.cell)].push_back(i);
    }
  std::vector<Block> blocks;
  for(auto& [key,owners]:grouped) {
    auto [kind,x,z]=key;
    blocks.push_back({kind,{x,z},0,0,0,std::move(owners)});
    }
  return blocks;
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

void Catalogue::write(const fs::path& destination, const WorldChunkManifest& world, std::vector<Placement> placements) {
  checkGrid(world);
  check(!fs::exists(destination),"destination already exists: "+destination.string());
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
  for(auto& p:placements) {
    auto& e=entities.emplace_back();
    e.key=p.key;
    e.socket=p.socket;
    e.local=p.world;
    if(!p.parent.path.empty()) {
      auto parent=std::lower_bound(placements.begin(),placements.end(),p.parent,[](auto& a,auto& b){return a.key<b;});
      check(parent!=placements.end() && parent->key==p.parent,"missing parent "+p.parent.path+" for "+p.key.path);
      e.parent=count(size_t(parent-placements.begin()));
      e.local=relative(parent->world,p.world);
      }
    e.bounds=p.bounds;
    const auto& pos=p.world.position;
    check(std::abs(pos.x)<1.e13f && std::abs(pos.z)<1.e13f,"invalid position: "+p.key.path);
    e.cell=ChunkId::fromPosition(pos.x,pos.z);
    for(const auto& c:p.components) {
      check(!c.valueless_by_exception() && !e.has(Kind(c.index())),"duplicate component: "+p.key.path);
      e.mask|=1u<<c.index();
      if(const auto* light=std::get_if<Light>(&c)) e.lightEnabled=light->enabled;
      if(const auto* sound=std::get_if<Sound>(&c)) {
        e.soundEnabled=sound->enabled;
        e.soundName=sound->name;
        e.soundRadius=sound->radius;
        e.soundOrder=p.soundOrder;
        }
      }
    index.field(e.key.path);
    index.u32(e.parent);
    index.field(e.socket);
    geometry(index,e);
    index.i32(e.cell.x); index.i32(e.cell.z);
    index.u32(e.mask);
    defaults(index,e);
    }
  const auto blocks=layout(entities,world.source.world);
  std::array<Output,std::size(Files)> packs;
  for(const auto& block:blocks) {
    auto& pack=packs[size_t(block.kind)];
    const auto at=pack.out.size();
    for(auto owner:block.owners) {
      auto& parts=placements[owner].components;
      auto part=std::find_if(parts.begin(),parts.end(),[&](auto& c){return c.index()==size_t(block.kind);});
      component(pack,*part);
      }
    index.u32(count(pack.out.size()-at));
    index.u32(worldChunkCrc32(pack.out.data()+at,pack.out.size()-at));
    }
  index.u32(worldChunkCrc32(index.out.data(),index.out.size()));

  auto staging=destination;
  staging+=".tmp";
  check(fs::create_directories(staging),"staging directory exists: "+staging.string());
  try {
    for(size_t i=0;i<packs.size();++i)
      if(!packs[i].out.empty())
        gothicglb::writeFile(staging/Files[i],packs[i].out.data(),packs[i].out.size());
    gothicglb::writeFile(staging/"index.bin",index.out.data(),index.out.size());
    const auto cooked=open(staging,world);
    for(const auto& block:cooked.blocks())
      for(const auto& entry:cooked.read(block.kind,block.cell)) {
        const auto& parts=placements[entry.entity].components;
        check(std::find(parts.begin(),parts.end(),entry.value)!=parts.end(),"round trip differs");
        }
    fs::rename(staging,destination);
    }
  catch(...) {
    std::error_code ignore;
    fs::remove_all(staging,ignore);
    throw;
    }
  }

Catalogue Catalogue::open(const fs::path& directory, const WorldChunkManifest& world) {
  checkGrid(world);
  const auto bytes=gothicglb::readFile(directory/"index.bin");
  Input in{bytes};
  check(in.u32()==Magic && in.u32()==Version,"unsupported index");
  std::string name;
  in.field(name);
  check(name==world.source.world && in.u64()==world.source.size && in.u32()==world.source.crc32 &&
        in.u32()==ChunkId::Size,"stale world or grid: "+name);
  Catalogue result;
  result.root=directory;
  const auto n=in.u32();
  check(n<=in.bytes.size()/96,"invalid entity count");
  result.rows.resize(n);
  for(auto& e:result.rows) {
    in.field(e.key.path);
    e.parent=in.u32();
    in.field(e.socket);
    geometry(in,e);
    e.cell={std::bit_cast<int32_t>(in.u32()),std::bit_cast<int32_t>(in.u32())};
    e.mask=in.u32();
    defaults(in,e);
    }
  result.directory=layout(result.rows,name);
  std::array<uint64_t,std::size(Files)> sizes{};
  for(auto& block:result.directory) {
    block.size=in.u32();
    block.checksum=in.u32();
    check(block.size>=block.owners.size()*4,"invalid block size");
    auto& offset=sizes[size_t(block.kind)];
    block.offset=offset;
    offset+=block.size;
    }
  check(in.bytes.size()==4 && in.u32()==worldChunkCrc32(bytes.data(),bytes.size()-4),"corrupt index");
  for(size_t i=0;i<sizes.size();++i)
    if(sizes[i]!=0)
      check(fs::file_size(directory/Files[i])==sizes[i],std::string("wrong file size: ")+Files[i]);
  return result;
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

std::vector<Entry> Catalogue::read(Kind kind, ChunkId cell, const std::atomic_bool* cancelled) const {
  const auto* part=block(kind,cell);
  const auto stopped=[&]{ return cancelled && cancelled->load(std::memory_order_relaxed); };
  if(!part || stopped()) return {};
  const auto path=root/Files[size_t(kind)];
  std::ifstream file(path,std::ios::binary);
  file.seekg(std::streamoff(part->offset));
  std::vector<uint8_t> bytes(part->size);
  uint32_t crc=0;
  for(size_t offset=0;offset<bytes.size();) {
    if(stopped()) return {};
    const size_t size=std::min<size_t>(64*1024,bytes.size()-offset);
    file.read(reinterpret_cast<char*>(bytes.data()+offset),std::streamsize(size));
    check(bool(file),"bad block: "+path.string());
    crc=worldChunkCrc32(bytes.data()+offset,size,crc);
    offset+=size;
    }
  check(crc==part->checksum,"bad block: "+path.string());
  Input in{bytes};
  std::vector<Entry> result;
  result.reserve(part->owners.size());
  for(auto owner:part->owners) {
    if(stopped()) return {};
    auto value=emptyComponent(kind);
    component(in,value);
    const auto& row=rows[owner];
    if(const auto* l=std::get_if<Light>(&value))
      check(row.lightEnabled==l->enabled,"light defaults differ");
    if(const auto* s=std::get_if<Sound>(&value))
      check(row.soundEnabled==s->enabled && row.soundName==s->name && row.soundRadius==s->radius,"sound defaults differ");
    result.push_back({owner,std::move(value)});
    }
  check(in.bytes.empty(),"unexpected trailing data: "+path.string());
  return result;
  }

} // namespace WorldEntities
