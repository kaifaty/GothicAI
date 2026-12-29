#include "worldentities.h"
#include "baseidentity.h"
#include "definitionjson.h"

#include <chrono>
#include <cmath>
#include <set>

namespace WorldEntities {
namespace {
using namespace DefinitionJson;

void checkFields(const Json& object, std::initializer_list<std::string_view> allowed) {
  require(object.IsObject(),"expected an object");
  std::set<std::string_view> seen;
  for(const auto& field:object.GetObject()) {
    const std::string_view name(field.name.GetString(),field.name.GetStringLength());
    require(std::find(allowed.begin(),allowed.end(),name)!=allowed.end(),"unsupported field "+std::string(name));
    require(seen.insert(name).second,"duplicate field "+std::string(name));
    }
  }

asset::Vec3 position(const Json& p) {
  require(p.IsArray() && p.Size()==3 && p[0].IsNumber() && p[1].IsNumber() && p[2].IsNumber(),
          "expected [x,y,z] position");
  return {p[0].GetFloat(),p[1].GetFloat(),p[2].GetFloat()};
  }

float radius(const Json& item, const char* field) {
  const auto& value=at(item,field);
  require(value.IsNumber() && std::isfinite(value.GetFloat()) && value.GetFloat()>0,"invalid radius");
  return value.GetFloat();
  }

asset::Color rgb(const Json& c) {
  require(c.IsArray() && c.Size()==3,"expected RGB color");
  auto channel=[](const Json& v) {
    require(v.IsUint() && v.GetUint()<=255,"invalid RGB channel");
    return uint8_t(v.GetUint());
    };
  return {channel(c[0]),channel(c[1]),channel(c[2]),255};
  }
}

std::vector<Placement> readStandalone(const std::filesystem::path& worldDir, std::string_view provider) {
  using namespace DefinitionJson;
  const auto manifest=readWorldChunkManifest(worldDir);
  const auto path=worldDir/"world.json";
  const auto doc=DefinitionJson::read(path);
  const auto key=[&](std::string_view id){ return Key::placed(manifest.source.world,provider,id); };
  std::vector<Placement> placements;
  std::string source=manifest.source.world;
  try {
    if(doc.HasMember("provider"))
      require(string(doc["provider"])==provider,"world provider mismatch");
    else if(doc.HasMember("mobs")) throw std::runtime_error("unsupported field mobs");
    checkFields(doc,{"provider","navmesh","spawns","mobs","zones","format","version","source","chunk_size_cm","triangles","vertices","features",
                     "unreferenced","materials","chunks","chunk_size","waypoints","start_point","start_waypoint","lights","sounds","objects"});
    source="start_point";
    auto& start=placements.emplace_back();
    start.key=key("start");
    start.world.position=position(at(doc,"start_point"));
    start.bounds={start.world.position,start.world.position};
    start.components.emplace_back(Start{doc.HasMember("start_waypoint") ? string(doc["start_waypoint"]) : "START"});
    for(const char* list:{"lights","sounds","objects"}) {
      if(!doc.HasMember(list)) continue;
      source=list;
      const auto& items=doc[list];
      require(items.IsArray(),"expected an array");
      for(rapidjson::SizeType i=0;i<items.Size();++i) {
        source=std::string(list)+"["+std::to_string(i)+"]";
        const auto& item=items[i];
        const auto id=string(at(item,"key"));
        auto& p=placements.emplace_back();
        if(item.HasMember("parent")) p.parent=key(string(item["parent"]));
        if(item.HasMember("socket")) {
          require(!p.parent.path.empty(),"socket requires a parent");
          p.socket=string(item["socket"]);
          p.key=p.parent.child(p.socket,id);
          }
        else p.key=key(id);
        source=p.key.path;
        const auto pos=position(at(item,"pos"));
        p.world.position=pos;
        const auto name=item.HasMember("name") ? string(item["name"]) : std::string{};
        float r;
        if(std::string_view(list)=="objects") {
          checkFields(item,{"key","parent","socket","pos","yaw_deg","model","collision","item","mass_kg"});
          require(item.HasMember("model") || item.HasMember("collision"),"missing model or collision");
          if(item.HasMember("item")) p.components.emplace_back(Pickup{string(item["item"])});
          if(item.HasMember("model")) p.components.emplace_back(Model{string(item["model"])});
          if(item.HasMember("mass_kg")) require(item.HasMember("collision"),"mass_kg requires collision");
          if(item.HasMember("collision"))
            p.components.emplace_back(Collision{string(item["collision"]),item.HasMember("mass_kg") ? radius(item,"mass_kg") : 0.f});
          if(item.HasMember("yaw_deg")) {
            require(item["yaw_deg"].IsNumber(),"expected numeric yaw");
            const auto yaw=item["yaw_deg"].GetDouble()*3.14159265358979323846/180.;
            auto& m=p.world.rotation;
            m[0][0]=m[2][2]=float(std::cos(yaw));
            m[2][0]=float(std::sin(yaw));
            m[0][2]=-m[2][0];
            }
          r=0; // the physical index uses the transformed shape's bounds
          }
        else if(std::string_view(list)=="lights") {
          checkFields(item,{"key","parent","socket","name","pos","color","range"});
          Light light;
          light.name=name;
          if(item.HasMember("color")) light.color=rgb(item["color"]);
          if(item.HasMember("range")) light.range=std::max(100.f,radius(item,"range"));
          r=light.range;
          p.components.emplace_back(std::move(light));
          }
        else {
          checkFields(item,{"key","parent","socket","name","pos","clip","radius","enabled","mode","volume",
                            "delay","variation","alternate","startHour","endHour","ambient","obstruction","volumeType","cone"});
          p.soundOrder=i;
          Sound sound;
          sound.name=name;
          sound.clip=string(at(item,"clip"));
          r=sound.radius=radius(item,"radius");
          auto number=[&](const char* field,float& value,float max) {
            if(!item.HasMember(field)) return;
            const auto& n=item[field];
            require(n.IsNumber() && n.GetDouble()>=0 && n.GetDouble()<=max,std::string("invalid ")+field);
            value=n.GetFloat();
            };
          auto flag=[&](const char* field,bool& value) {
            if(!item.HasMember(field)) return;
            require(item[field].IsBool(),std::string("invalid ")+field);
            value=item[field].GetBool();
            };
          flag("enabled",sound.enabled);
          flag("ambient",sound.ambient);
          flag("obstruction",sound.obstruction);
          number("volume",sound.volume,100);
          number("delay",sound.delay,86400);
          number("variation",sound.variation,86400);
          number("cone",sound.cone,360);
          if(item.HasMember("mode")) {
            const auto mode=string(item["mode"]);
            require(mode=="loop" || mode=="once" || mode=="random","invalid sound mode");
            sound.mode=mode=="loop" ? 0 : mode=="once" ? 1 : 2;
            }
          if(item.HasMember("volumeType")) {
            const auto type=integer(item["volumeType"]);
            require(type==0 || type==1,"invalid sound volume type");
            sound.volumeType=uint8_t(type);
            }
          if(item.HasMember("alternate") || item.HasMember("startHour") || item.HasMember("endHour")) {
            sound.alternate=string(at(item,"alternate"));
            require(!sound.alternate.empty() && item.HasMember("startHour") && item.HasMember("endHour"),
                    "daytime sound requires alternate, startHour and endHour");
            number("startHour",sound.startHour,24);
            number("endHour",sound.endHour,24);
            }
          p.components.emplace_back(std::move(sound));
          }
        p.bounds={{pos.x-r,pos.y-r,pos.z-r},{pos.x+r,pos.y+r,pos.z+r}};
        }
      }
    }
  catch(const std::exception& e) {
    throw std::runtime_error(path.string()+": "+source+": "+e.what());
    }
  return placements;
  }

BuildStats writeStandalone(const std::filesystem::path& worldDir, std::string_view provider,
                           const std::filesystem::path& output, const BuildInput& input) {
  namespace fs=std::filesystem;
  const auto manifest=readWorldChunkManifest(worldDir);
  const auto destination=input.newDestination(output);
  auto staging=destination;
  staging+=".standalone-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
  if(!fs::create_directories(staging))
    throw std::runtime_error("entity catalogue destination already exists");
  BuildStats stats;
  try {
    const auto dir=staging/"entities";
    auto build=input;
    if(build.revision.empty()) build.revision="authored-v1:"+std::string(provider);
    stats=Catalogue::write(dir,manifest,readStandalone(worldDir,provider),build);
    Catalogue::open(dir,manifest).pack(dir/"components.wca",manifest,BaseImport::sha256File(dir/"index.bin"));
    fs::rename(dir,destination);
    }
  catch(...) {
    std::error_code ec;
    fs::remove_all(staging,ec);
    throw;
    }
  std::error_code ec;
  fs::remove(staging,ec);
  return stats;
  }
}
