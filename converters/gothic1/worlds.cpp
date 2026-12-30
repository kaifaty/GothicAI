#include "catalog.h"

#include "asset/fromzenkit.h"
#include "import/worldentities.h"
#include "worldchunksruntime.h"
#include <zenkit/Archive.hh>
#include <zenkit/World.hh>
#include <zenkit/vobs/Camera.hh>
#include <zenkit/vobs/Light.hh>
#include <zenkit/vobs/Misc.hh>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <set>

namespace Gothic1 {
namespace {
constexpr auto edition=zenkit::GameVersion::GOTHIC_1;

void collect(const zenkit::VfsNode& dir, std::set<std::string>& names) {
  for(const auto& child:dir.children()) {
    if(child.type()==zenkit::VfsNodeType::DIRECTORY)
      collect(child,names);
    else if(auto name=upper(child.name());name.ends_with(".ZEN"))
      names.insert(name);
    }
  }

std::string placement(const WorldEntities::Key& key) {
  return "placement:"+upper(key.path);
  }

struct Targets {
  std::multimap<std::string,std::string> named;
  std::set<std::pair<std::string,std::string>> missing;

  void link(Catalog& catalog, const WorldEntities::Key& owner, const std::string& value,
            std::vector<std::string>& links) {
    if(value.empty()) return;
    const auto name=upper(value);
    const auto [first,last]=named.equal_range(name);
    // The scene and its component can refer to the same target.
    if(first==last && missing.emplace(owner.path,name).second)
      catalog.loss("worldTarget",placement(owner),"missing target: "+name);
    for(auto it=first;it!=last;++it)
      links.push_back(it->second);
    }
  };

std::string visualLink(Catalog& catalog, const std::string& source, std::string visual) {
  visual=upper(visual.substr(visual.find_last_of("/\\")+1));
  const auto dot=visual.rfind('.');
  const auto stem=visual.substr(0,dot);
  const auto ext=dot==std::string::npos ? "" : visual.substr(dot);
  if(ext==".TGA" || ext==".TEX") return catalog.textureLink(source,visual);
  // Particle symbols are published after worlds. The graph audit checks these links.
  if(ext==".PFX") return "script:PARTICLEFX.DAT/"+stem;
  if(ext==".3DS") visual=stem+(catalog.files.find(stem+".MRM") ? ".MRM" : ".MSH");
  if(ext==".MDS" && catalog.files.find(stem+".MSB")) visual=stem+".MSB";
  if(ext==".MMS") visual=stem+".MMB";
  if(ext==".ASC")
    for(const auto* suffix:{".MMB",".MDL",".MDM"})
      if(catalog.files.find(stem+suffix)) return "model:"+stem+suffix;
  if(catalog.files.find(visual)) {
    if(visual.ends_with(".MRM") || visual.ends_with(".MSH")) return "mesh:"+visual;
    for(const auto* suffix:{".MDL",".MDM",".MMB",".MDS",".MSB"})
      if(visual.ends_with(suffix)) return "model:"+visual;
    }
  catalog.loss("worldVisual",source,"missing or unsupported visual: "+stem+ext);
  return {};
  }

// ZenKit puts zCAICamera in the AI slot even though it derives from Visual.
// Preserve it separately from the VOB's actual visual. Shared controllers
// use the first owner's archive ID, never a process-local address.
struct Extra {
  std::string data,visual,spot;
  bool level,linkedFlare;
  };
using Extras=std::map<std::string,Extra>;
using Flares=std::map<std::string,unsigned>;

Extras sceneExtras(zenkit::World& world, const std::string& name, Catalog& catalog, const Flares& presets) {
  Extras extras;
  std::map<std::shared_ptr<const zenkit::Object>,uint32_t> controllers;
  const auto visit=[&](auto& self, zenkit::VirtualObject& v) -> void {
    std::string flare;
    if(const auto* effect=dynamic_cast<const zenkit::VLensFlare*>(&v)) flare=effect->fx;
    if(const auto* light=dynamic_cast<const zenkit::VLight*>(&v)) flare=light->lensflare_fx;
    // Reverse the reader's aliasing cast before inspecting the dynamic type.
    const auto ai=std::reinterpret_pointer_cast<const zenkit::Object>(v.ai);
    const auto* camera=dynamic_cast<const zenkit::VisualCamera*>(ai.get());
    const bool namedOnly=!v.visual_name.empty() && (!v.visual || v.visual->name.empty());
    const bool level=dynamic_cast<const zenkit::VLevel*>(&v)!=nullptr;
    const bool spot=dynamic_cast<const zenkit::VSpot*>(&v) || dynamic_cast<const zenkit::VStartPoint*>(&v);
    if(!flare.empty() || camera || namedOnly || level || spot) {
      const auto key=WorldEntities::Key::placed(name,"base_gothic",std::to_string(v.id));
      const auto preset=presets.find(upper(flare));
      rapidjson::StringBuffer buf;
      Writer out(buf);
      out.StartObject();
      if(namedOnly) {
        out.Key("visual"); out.String(v.visual_name.c_str());
        }
      if(!flare.empty()) {
        out.Key("lensFlare"); out.String(flare.c_str());
        if(preset!=presets.end()) {
          out.Key("lensFlareIndex"); out.Uint(preset->second);
          }
        else if(catalog.files.find("LENSFLARE.ZEN"))
          catalog.loss("flareBinding",placement(key),"missing flare preset: "+flare);
        }
      if(camera) {
        out.Key("cameraController"); out.StartObject();
        out.Key("id"); out.Uint(controllers.emplace(ai,v.id).first->second);
        out.Key("name"); out.String(camera->name.c_str());
        out.Key("type"); out.Uint(unsigned(camera->type));
        out.EndObject();
        v.ai.reset();
        }
      out.EndObject();
      extras.emplace(key.path,Extra{buf.GetString(),namedOnly ? v.visual_name : "",spot ? upper(v.vob_name) : "",
                                    level,preset!=presets.end()});
      }
    for(const auto& child:v.children) self(self,*child);
    };
  for(const auto& root:world.world_vobs) visit(visit,*root);
  return extras;
  }

void indexScene(Catalog& catalog, const WorldData::Data& data, const fs::path& path,
                Targets& targets, const Extras& extras, bool group) {
  const auto& name=data.source.world;
  const auto scene=path/"scene.json";
  for(const auto& row:data.scene) {
    std::vector<std::string> links;
    if(row->parent!=WorldEntities::NoParent)
      links.push_back(placement(data.scene.at(row->parent)->placement));
    const auto extra=extras.find(row->placement.path);
    if(extra!=extras.end() && extra->second.linkedFlare)
      links.push_back("zen:LENSFLARE.ZEN");
    std::string visual=row->visual ? row->visual->name : "";
    if(visual.empty() && extra!=extras.end()) visual=extra->second.visual;
    // Level components name pieces of the baked terrain, not standalone meshes.
    if(extra!=extras.end() && !extra->second.spot.empty())
      catalog.waypointKeys[extra->second.spot].push_back(placement(row->placement));
    if(extra!=extras.end() && extra->second.level)
      links.push_back(std::string(group ? "zen:" : "world:")+name);
    else if(!visual.empty()) {
      auto link=visualLink(catalog,placement(row->placement),visual);
      if(!link.empty()) links.push_back(std::move(link));
      }
    if(row->action) {
      targets.link(catalog,row->placement,row->action->target,links);
      targets.link(catalog,row->placement,row->action->failure,links);
      for(const auto& t:row->action->targets) targets.link(catalog,row->placement,t.name,links);
      for(const auto& input:row->action->inputs) targets.link(catalog,row->placement,input,links);
      }
    catalog.add("placement",placement(row->placement),name,scene,std::move(links),
                extra==extras.end() ? "{}" : extra->second.data);
    }

  if(!data.waynet) return;
  const auto net=path/"waynet.json";
  std::map<const asset::WayPoint*,std::string> points;
  std::map<std::string,size_t> occurrences;
  for(const auto& p:data.waynet->points) {
    require(p && !p->name.empty(),"invalid waypoint");
    auto label=upper(p->name);
    // Keep repeated names separately addressable, with the original name last for script lookup.
    const auto index=occurrences[label]++;
    if(index) label=std::to_string(index)+"/"+label;
    auto key="waypoint:"+name+"/"+label;
    points.emplace(p.get(),key);
    catalog.add("waypoint",key,name,net);
    }
  size_t edge=0;
  for(const auto& [a,b]:data.waynet->edges) {
    catalog.add("route","route:"+name+"/"+std::to_string(edge++),name,net,
                {points.at(a.get()),points.at(b.get())});
    }
  }

void indexComponents(Catalog& catalog, const WorldEntities::Catalogue& entities,
                     const fs::path& path, const std::string& name, Targets& targets) {
  using namespace WorldEntities;
  for(const auto& page:entities.pages())
    entities.details(page.cell);
  for(const auto& block:entities.blocks()) {
    for(const auto& entry:entities.read(block.kind,block.cell)) {
      const auto& key=entities.identities()[entry.entity].key;
      std::vector<std::string> links{placement(key)};
      std::string kind;
      if(block.kind==Kind::Collision)
        kind="collision";
      else if(const auto* use=std::get_if<Interaction>(&entry.value)) {
        kind="interaction";
        targets.link(catalog,key,use->target,links);
        }
      else if(const auto* signal=std::get_if<Signal>(&entry.value)) {
        kind="trigger";
        targets.link(catalog,key,signal->target,links);
        if(!signal->destination.empty()) {
          auto next=upper(signal->destination.substr(signal->destination.find_last_of("/\\")+1));
          if(!next.ends_with(".ZEN")) next+=".ZEN";
          if(catalog.files.find(next)) links.push_back("world:"+next);
          else catalog.loss("worldDestination",placement(key),"missing level: "+next);
          }
        }
      else continue;
      catalog.add(kind,kind+":"+upper(key.path),name,path/"entities/index.bin",std::move(links));
      }
    }
  }

// The loose dialogue preset uses the save layout for VOBs, including its
// keyframes. Only accept idle cameras here. All other save archives stay out
// of the content reader.
bool savedCameras(const WorldChunkSource& source, const std::vector<std::byte>& bytes,
                  WorldData::ZenFile& group) {
  auto input=zenkit::Read::from(&bytes);
  auto archive=zenkit::ReadArchive::from(input.get());
  if(!archive->is_save_game()) return false;
  require(archive->get_header().format==zenkit::ArchiveFormat::ASCII,"unexpected camera preset format");
  const auto idle=[](const zenkit::VirtualObject& v) {
    return !v.ai && !v.rigid_body && v.event_manager && !v.event_manager->active &&
           !v.event_manager->cleared && v.event_manager->cutscene.expired() &&
           v.next_on_timer==std::numeric_limits<float>::max();
    };
  zenkit::World world{};
  while(!input->eof()) {
    zenkit::ArchiveObject object;
    require(archive->read_object_begin(object) && object.class_name=="zCCSCamera:zCVob",
            "expected camera preset");
    auto camera=std::make_shared<zenkit::VCutsceneCamera>();
    camera->id=object.index;
    camera->type=zenkit::VirtualObjectType::zCCSCamera;
    camera->load(*archive,edition);
    // ZenKit only reads the playback suffix automatically in the Gothic II profile.
    require(!archive->read_bool() && !archive->read_bool() && !archive->read_bool() &&
            archive->read_float()==0 && archive->read_object_end(),"unsupported camera playback state");
    require(idle(*camera) && camera->sleep_mode==1,"unexpected camera state");
    for(const auto* track:{&camera->trajectory_frames,&camera->target_frames})
      for(const auto& frame:*track)
        require(frame && idle(*frame) && frame->sleep_mode==0,"unexpected camera key state");
    world.world_vobs.push_back(camera);
    }
  require(!world.world_vobs.empty(),"empty dialogue preset archive");
  const auto data=WorldData::fromWorld(world,source,edition);
  group.source=source;
  group.kind="cameras";
  std::map<const asset::VCameraTrajectoryFrame*,uint32_t> indices;
  const auto track=[&](const auto& frames, int32_t count, std::vector<uint32_t>& keys) {
    require(count>=0 && size_t(count)==frames.size(),"dialogue camera key count mismatch");
    for(const auto& frame:frames) {
      auto [it,added]=indices.emplace(frame.get(),uint32_t(group.cameraKeys.size()));
      if(added) group.cameraKeys.push_back(frame->key);
      keys.push_back(it->second);
      }
    };
  for(const auto& root:data.vobs) {
    const auto& src=dynamic_cast<const asset::VCutsceneCamera&>(*root);
    auto& camera=group.cameras.emplace_back();
    camera.name=src.vob_name;
    camera.position=src.position;
    camera.rotation=src.rotation;
    camera.settings=src.settings;
    track(src.trajectory_frames,src.position_count,camera.positions);
    track(src.target_frames,src.target_count,camera.targets);
    }
  return true;
  }

// Version zero has a single END header, typed enum labels and an optional
// rangeMax. Preserve the ordered effects as typed catalog data.
Flares flares(Catalog& catalog, const WorldChunkSource& source, const std::vector<std::byte>& bytes) {
  auto input=zenkit::Read::from(&bytes);
  const auto line=[&] {
    auto s=input->read_line(true);
    s.resize(s.find_last_not_of(" \t")+1);
    return s;
    };
  const auto expect=[&](const char* value) {
    require(line()==value,std::string("expected flare entry ")+value);
    };
  const auto field=[](const std::string& entry, std::string_view prefix) {
    require(entry.starts_with(prefix) && entry.size()>prefix.size(),"invalid flare field "+std::string(prefix));
    return entry.substr(prefix.size());
    };
  const auto parse=[](const std::string& text, auto& value) {
    const auto end=text.data()+text.size();
    const auto result=std::from_chars(text.data(),end,value);
    require(result.ec==std::errc{} && result.ptr==end && std::isfinite(value),"invalid flare number");
    };
  rapidjson::StringBuffer buffer;
  Writer out(buffer);
  const auto scalar=[&](const char* key,const std::string& entry) {
    float value;
    parse(field(entry,std::string(key)+"=float:"),value);
    out.Key(key); out.Double(value);
    };
  for(const auto* header:{"ZenGin Archive","ver 0","ASCII","saveGame 0","objects 0","END","[LensFlareFXList % 0 0]"})
    expect(header);
  Flares names;
  std::set<std::string> textures;
  out.StartObject();
  out.Key("presets"); out.StartArray();
  for(auto entry=line();entry!="[]";entry=line()) {
    require(entry=="[% zCLensFlareFX 0 0]","expected lens flare effect");
    auto name=field(line(),"name=string:");
    require(names.emplace(upper(name),unsigned(names.size())).second,"duplicate lens flare effect");
    unsigned count;
    parse(field(line(),"numFlares=int:"),count);
    out.StartObject();
    out.Key("name"); out.String(name.c_str());
    out.Key("flares"); out.StartArray();
    for(unsigned i=0;i<count;++i) {
      expect("[% % 0 0]");
      auto texture=field(line(),"texName=string:");
      textures.insert(texture);
      unsigned type;
      parse(field(line(),"type=enum;FT_CORONA;FT_GLOW;FT_FLARE:"),type);
      require(type<=2,"unknown flare type");
      out.StartObject();
      out.Key("texture"); out.String(texture.c_str());
      out.Key("type"); out.Uint(type);
      scalar("size",line());
      scalar("alpha",line());
      scalar("rangeMin",line());
      auto next=line();
      if(next.starts_with("rangeMax=")) {
        scalar("rangeMax",next);
        next=line();
        }
      scalar("posScale",next);
      out.EndObject();
      expect("[]");
      }
    out.EndArray();
    out.EndObject();
    expect("[]");
    }
  require(input->eof() && !names.empty(),"unexpected lens flare archive length");
  out.EndArray();
  out.EndObject();
  std::vector<std::string> links;
  for(const auto& texture:textures) {
    auto link=catalog.textureLink(source.world,texture);
    if(!link.empty()) links.push_back(std::move(link));
    }
  catalog.add("zen","zen:"+source.world,source.world,{},std::move(links),buffer.GetString());
  return names;
  }

void convertScene(Catalog& catalog, const WorldChunkSource& source, const std::vector<std::byte>& bytes,
                  const Flares& presets) {
  const auto& name=source.world;
  auto input=zenkit::Read::from(&bytes);
  require(!zenkit::ReadArchive::from(input.get())->is_save_game(),"save-game archive is not a content .ZEN");
  input->seek(0,zenkit::Whence::BEG);
  zenkit::World world{};
  require(world.load(input.get())==edition,"unexpected world edition");
  const bool group=world.world_mesh.vertices.empty();
  const auto path=fs::path(group ? "zen" : "worlds")/fs::path(name).stem();
  const auto dir=catalog.root/path;
  const auto extras=sceneExtras(world,name,catalog,presets);
  const auto data=WorldData::fromWorld(world,source,edition);
  WorldChunkManifest manifest;
  manifest.source=source;
  if(!group) {
    const auto mesh=asset::fromZenKit(world.world_mesh);
    writeWorldChunks(mesh,source,dir);
    manifest=readWorldChunkManifest(dir);
    const auto mismatch=compareWorldMeshes(canonicalWorldMesh(mesh),readWorldChunkMesh(dir));
    require(mismatch.empty(),mismatch);
    }
  WorldData::write(data,dir);
  // Like WORLD.ZEN, retain the whole scene even for objects without a runtime component.
  auto placements=BaseImport::importEntities(data,BaseImport::EntityScope::Supported);
  WorldEntities::Catalogue::write(dir/"entities",manifest,std::move(placements));

  const auto restored=WorldData::read(dir);
  const auto diff=WorldData::compare(data,restored);
  require(diff.empty(),diff);
  const auto entities=WorldEntities::Catalogue::open(dir/"entities",manifest);
  Targets targets;
  for(const auto& row:restored.scene)
    if(!row->name.empty())
      targets.named.emplace(upper(row->name),placement(row->placement));
  indexComponents(catalog,entities,path,name,targets);
  indexScene(catalog,restored,path,targets,extras,group);
  if(group) {
    catalog.add("zen","zen:"+name,name,path/"scene.json");
    return;
    }
  for(const auto& chunk:manifest.chunks)
    catalog.add("terrain","terrain:"+name+"/"+upper(chunk),name,path/chunk);
  std::set<std::string> textures;
  for(size_t i=0;i<manifest.materials.size();++i) {
    auto link=catalog.textureLink(name+"/"+std::to_string(i),manifest.materials[i].texture);
    if(!link.empty()) textures.insert(std::move(link));
    }
  const auto stats="{\"triangles\":"+std::to_string(manifest.triangles)+
                   ",\"vertices\":"+std::to_string(manifest.vertices)+
                   ",\"materials\":"+std::to_string(manifest.materials.size())+
                   ",\"placements\":"+std::to_string(restored.scene.size())+
                   ",\"waypoints\":"+std::to_string(restored.waynet ? restored.waynet->points.size() : 0)+
                   ",\"edges\":"+std::to_string(restored.waynet ? restored.waynet->edges.size() : 0)+"}";
  catalog.add("world","world:"+name,name,path/"world.json",{textures.begin(),textures.end()},stats);
  }
}

void worlds(Catalog& catalog) {
  std::set<std::string> names;
  collect(catalog.files.root(),names);
  fs::create_directories(catalog.root/"zen");
  // Resolve by preset name before indexing any placements, even in earlier archives.
  Flares presets;
  std::vector<std::string> ordered(names.begin(),names.end());
  const auto flare=std::find(ordered.begin(),ordered.end(),"LENSFLARE.ZEN");
  if(flare!=ordered.end()) std::rotate(ordered.begin(),flare,flare+1);
  for(const auto& name:ordered) {
    try {
      require(name.find_first_of("/\\:")==std::string::npos && !name.starts_with("."),"invalid world name");
      auto input=catalog.files.find(name)->open_read();
      input->seek(0,zenkit::Whence::END);
      std::vector<std::byte> bytes(input->tell());
      input->seek(0,zenkit::Whence::BEG);
      require(input->read(bytes.data(),bytes.size())==bytes.size(),"truncated world");
      const WorldChunkSource source{name,bytes.size(),worldChunkCrc32(bytes.data(),bytes.size())};
      if(name=="LENSFLARE.ZEN") {
        presets=flares(catalog,source,bytes);
        continue;
        }
      if(name!="LIGHTPRESETS.ZEN" && name!="DIALOGCAMS.ZEN") {
        convertScene(catalog,source,bytes,presets);
        continue;
        }
      WorldData::ZenFile group;
      if(name!="DIALOGCAMS.ZEN" || !savedCameras(source,bytes,group))
        require(WorldData::loadZen(bytes,source,group,edition),"expected a preset archive");
      const auto file=fs::path("zen")/(fs::path(name).stem().string()+".json");
      WorldData::writeZen(group,catalog.root/file);
      const auto diff=WorldData::compareZen(group,WorldData::readZen(catalog.root/file));
      require(diff.empty(),diff);
      catalog.add("zen","zen:"+name,name,file);
      }
    catch(const std::exception& e) {
      catalog.loss("world",name,e.what());
      }
    }
  }
}
