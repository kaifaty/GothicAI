#include "voblayer.h"
#include "resources.h"
#include "movablevobs.h"
#include "gothicglb.h"

#include <Tempest/Log>
#include <rapidjson/document.h>
#include <rapidjson/error/en.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <unordered_map>

namespace VobLayer {
namespace fs=std::filesystem;
using namespace asset;
using Json=rapidjson::Value;
using gothicglb::jsonString;
namespace {
using Row = std::shared_ptr<WorldEntities::SceneEntry>;
struct LayerModel final : WorldEntities::SceneEntry, Added { Tempest::Vec2 slope = {}; };
struct Context {
  std::vector<Row> removed;
  const std::map<std::string,fs::path>* ownMeshes = nullptr;
  GameHost::ParticleNameCheck particleNames;
  std::vector<std::string> particleErrors;
  };

[[noreturn]] void fail(const std::string& reason) { throw std::runtime_error(reason); }
void require(bool condition,const std::string& reason) { if(!condition) fail(reason); }
const Json& member(const Json& obj,const char* name) {
  require(obj.IsObject() && obj.HasMember(name),std::string("missing field ")+name);
  return obj[name];
  }
void array(const Json& obj) { require(obj.IsArray(),"expected array"); }
void array(const Json& obj,size_t size) {
  array(obj); require(obj.Size()==size,"expected array of "+std::to_string(size)+" elements");
  }
rapidjson::Document document(const fs::path& file) {
  const auto bytes=gothicglb::readFile(file);
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseFullPrecisionFlag|rapidjson::kParseValidateEncodingFlag>(
      reinterpret_cast<const char*>(bytes.data()),bytes.size());
  require(!doc.HasParseError(),"JSON error at "+std::to_string(doc.GetErrorOffset())+": "+
          rapidjson::GetParseError_En(doc.GetParseError()));
  require(doc.IsObject(),"expected object");
  const auto& format=member(doc,"format");
  require(format.IsInt() && format.GetInt()==1,"unsupported format");
  return doc;
  }

void visitRows(const std::vector<Row>& tree, const std::function<void(const Row&)>& fn) {
  for(const auto& v:tree) {
    fn(v);
    }
  }
std::string meshKey(std::string name) {
  require(!name.empty() && name.find_first_of("/\\") == std::string::npos &&
          name.find('\0') == std::string::npos,"invalid visual name");
  for(auto& c:name) c=char(std::toupper(uint8_t(c)));
  const auto extension=fs::path(name).extension().string();
  require(extension.empty() || extension==".3DS" || extension==".MRM","expected static mesh visual");
  return extension.empty() ? name : name.substr(0,name.size()-extension.size());
  }
std::string particleName(std::string name, Context& context, const fs::path& baseRoot,
                         const fs::path& contentRoot) {
  require(!name.empty() && name.find_first_of("/\\")==std::string::npos &&
          name.find('\0')==std::string::npos,"invalid PFX name");
  for(auto& c:name) c=char(std::toupper(uint8_t(c)));
  const auto extension=fs::path(name).extension().string();
  require(extension.empty() || extension==".PFX","expected PFX name");
  if(!extension.empty()) name.resize(name.size()-extension.size());
  require(context.particleNames && context.particleNames(name,baseRoot,contentRoot,context.particleErrors),
          "unknown PFX "+name);
  return name+".PFX";
  }
void layerFields(const Json& obj, std::initializer_list<const char*> allowed) {
  require(obj.IsObject(),"expected object");
  std::set<std::string> names;
  for(const auto& field:obj.GetObject()) {
    const std::string name(field.name.GetString(),field.name.GetStringLength());
    require(names.insert(name).second,"duplicate field "+name);
    require(std::any_of(allowed.begin(),allowed.end(),[&](const char* item) { return name==item; }),
            "unknown field "+name);
    }
  }
std::string layerString(const Json& value) {
  require(value.IsString(),"expected string");
  std::string result(value.GetString(),value.GetStringLength());
  require(!result.empty() && result.find('\0')==std::string::npos,"expected nonempty string without NUL");
  return result;
  }
float layerFloat(const Json& value) {
  require(value.IsNumber(),"expected number");
  const auto number=value.GetDouble();
  require(std::isfinite(number) && std::abs(number)<=std::numeric_limits<float>::max(),"number out of range");
  return float(number);
  }
Vec3 layerPosition(const Json& obj) {
  const auto& value=member(obj,"position"); array(value,3);
  return {layerFloat(value[0]),layerFloat(value[1]),layerFloat(value[2])};
  }
Mat3 layerRotation(const Json& obj) {
  require(obj.HasMember("rotation")!=obj.HasMember("yaw_deg"),"expected rotation or yaw_deg, exclusively");
  auto rotation=Mat3::identity();
  if(obj.HasMember("yaw_deg")) {
    const double yaw=double(layerFloat(obj["yaw_deg"]))*3.14159265358979323846/180.;
    rotation[0][0]=float(std::cos(yaw)); rotation[2][0]=float(std::sin(yaw));
    rotation[0][2]=-rotation[2][0]; rotation[2][2]=rotation[0][0];
    } else {
    const auto& value=obj["rotation"]; array(value,3);
    for(unsigned r=0;r<3;++r) {
      array(value[r],3);
      for(unsigned c=0;c<3;++c) rotation[c][r]=layerFloat(value[r][c]);
      }
    for(unsigned a=0;a<3;++a) for(unsigned b=0;b<3;++b) {
      double dot=0;
      for(unsigned r=0;r<3;++r) dot+=double(rotation[a][r])*rotation[b][r];
      require(std::abs(dot-(a==b ? 1. : 0.))<0.001,"rotation must be orthonormal (no scale)");
      }
    const auto& a=rotation[0]; const auto& b=rotation[1]; const auto& c=rotation[2];
    const double determinant=double(a.x)*(double(b.y)*c.z-double(b.z)*c.y)-
                             double(b.x)*(double(a.y)*c.z-double(a.z)*c.y)+
                             double(c.x)*(double(a.y)*b.z-double(a.z)*b.y);
    require(std::abs(determinant-1.)<0.001,"rotation must have determinant 1");
    }
  return rotation;
  }
asset::Color layerColor(const Json& value, const char* name) {
  array(value,3);
  for(unsigned i=0;i<3;++i)
    require(value[i].IsUint() && value[i].GetUint()<=255,std::string(name)+" must contain integers from 0 to 255");
  return {uint8_t(value[0].GetUint()),uint8_t(value[1].GetUint()),uint8_t(value[2].GetUint()),255};
  }
// the fields a lamp added by the layer and a base lamp edited in place share; animated: the entry gives it colour or
// range keys of its own
void layerLamp(const Json& entry, LampExtra& lamp, bool animated) {
  // the flame's size (cm): the soft edge of the light's shadow, 6 by default (a torch)
  if(entry.HasMember("source_cm")) {
    lamp.sourceCm=layerFloat(entry["source_cm"]);
    require(lamp.sourceCm>0 && lamp.sourceCm<=500,"source_cm must be in 0..500");
    }
  // the lamp's own limit of the light near it, in its light at the range, in place of the common one (light.frag):
  // a torch on a plastered wall
  if(entry.HasMember("near")) {
    lamp.nearLimit=layerFloat(entry["near"]);
    require(lamp.nearLimit>0 && lamp.nearLimit<=1000,"near must be in 0..1000");
    }
  // the brightness follows an emitter's flame signal, the position trembles by jitter_cm
  if(entry.HasMember("flicker_from")) {
    require(!animated,"flicker_from replaces color_ani and range_ani");
    lamp.flickerFrom=layerString(entry["flicker_from"]);
    if(entry.HasMember("jitter_cm")) {
      lamp.jitterCm=layerFloat(entry["jitter_cm"]);
      require(lamp.jitterCm>=0 && lamp.jitterCm<=10,"jitter_cm must be in 0..10");
      }
    } else require(!entry.HasMember("jitter_cm"),"jitter_cm without flicker_from");
  // the trembling's own frequency, slower than the flame's tips: a lamp close over a thing sways its shadow
  if(entry.HasMember("sway_hz")) {
    require(lamp.jitterCm>0,"sway_hz without jitter_cm");
    lamp.swayHz=layerFloat(entry["sway_hz"]);
    require(lamp.swayHz>0 && lamp.swayHz<=30,"sway_hz must be in 0..30");
    }
  }
rapidjson::Document layerIndex(const fs::path& file) {
  const auto bytes=gothicglb::readFile(file);
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseValidateEncodingFlag>(reinterpret_cast<const char*>(bytes.data()),bytes.size());
  require(!doc.HasParseError() && doc.IsObject(),"invalid mesh index "+file.string());
  return doc;
  }
std::map<std::string,std::shared_ptr<Visual>> layerVisuals(const WorldData::Data& data, const Context& context,
                                                        const fs::path& base, const fs::path& contentRoot) {
  std::map<std::string,std::shared_ptr<Visual>> result;
  const auto staticVisual=[&](const std::string& key) {
    auto visual=std::make_shared<VisualMesh>();
    visual->type=VisualType::MESH; visual->name=key+".3DS";
    for(const auto& alias:{key,key+".3DS",key+".MRM"}) result[alias]=visual;
    };
  const auto baseVisual=[&](const Row& v) {
    if(isAdded(*v) || !v->visual) return;
    switch(v->visual->type) {
      case VisualType::MESH:
      case VisualType::MULTI_RESOLUTION_MESH:
        try { staticVisual(meshKey(v->visual->name)); } catch(const std::exception&) {}
        break;
      case VisualType::MODEL:
      case VisualType::MORPH_MESH: {
        auto name=v->visual->name;
        for(auto& c:name) c=char(std::toupper(uint8_t(c)));
        result[name]=v->visual;
        break;
        }
      default: break;
      }
    };
  visitRows(data.scene,baseVisual);
  visitRows(context.removed,baseVisual);
  const fs::path baseAssets = (!fs::exists(base/"meshes/meshes.json") &&
                               !fs::exists(base/"models/models.json") &&
                               (fs::exists(base/"content/meshes/meshes.json") ||
                                fs::exists(base/"content/models/models.json")))
                                ? (base/"content") : base;
  if(fs::exists(baseAssets/"meshes/meshes.json")) {
    auto index=layerIndex(baseAssets/"meshes/meshes.json");
    if(index.HasMember("meshes") && index["meshes"].IsObject())
      for(const auto& entry:index["meshes"].GetObject())
        if(entry.value.IsString() && fs::is_regular_file(baseAssets/"meshes"/entry.value.GetString()))
          staticVisual(meshKey(entry.name.GetString()));
    }
  if(fs::exists(baseAssets/"models/models.json")) {
    auto index=layerIndex(baseAssets/"models/models.json");
    if(index.HasMember("files") && index["files"].IsObject())
      for(const auto& entry:index["files"].GetObject()) {
        if(!entry.value.IsString() || !fs::is_regular_file(baseAssets/"models"/entry.value.GetString())) continue;
        std::string name(entry.name.GetString(),entry.name.GetStringLength());
        for(auto& c:name) c=char(std::toupper(uint8_t(c)));
        const auto ext=fs::path(name).extension().string();
        std::shared_ptr<Visual> visual;
        if(ext==".MDL" || ext==".MDM" || ext==".MDS" || ext==".MSB") {
          visual=std::make_shared<VisualModel>(); visual->type=VisualType::MODEL;
          if(ext==".MSB") name=fs::path(name).replace_extension(".MDS").string();
          } else if(ext==".MMB") {
          visual=std::make_shared<VisualMorphMesh>(); visual->type=VisualType::MORPH_MESH;
          } else continue;
        visual->name=name; result[name]=visual;
        if(ext==".MDL") result[fs::path(name).replace_extension(".ASC").string()]=visual;
        if(ext==".MMB") result[fs::path(name).replace_extension(".MMS").string()]=visual;
        }
    }
  if(context.ownMeshes!=nullptr) {
    for(const auto& [name,file]:*context.ownMeshes)
      if(fs::is_regular_file(file)) staticVisual(name);
    return result;
    }
  if(!contentRoot.empty() && fs::exists(contentRoot/"meshes/meshes.json")) {
    const auto root=contentRoot/"meshes";
    rapidjson::Document index;
    try { index=layerIndex(root/"meshes.json"); }
    catch(const std::exception&) { return result; }
    for(const auto& entry:index.GetObject()) {
      try {
        const std::string key(entry.name.GetString(),entry.name.GetStringLength());
        require(fs::path(key).extension().empty(),"mesh key must not have an extension");
        const auto name=meshKey(key);
        const fs::path path=layerString(member(entry.value,"glb"));
        auto extension=path.extension().string();
        for(auto& c:extension) c=char(std::toupper(uint8_t(c)));
        require(!path.is_absolute() && !path.has_root_name() && extension==".GLB","invalid GLB path");
        for(const auto& part:path) require(part!="..","invalid GLB path");
        require(fs::is_regular_file(root/path),"missing GLB");
        staticVisual(name);
        }
      catch(const std::exception&) { /* Invalid entries are unavailable visuals, as in Resources. */ }
      }
    }
  return result;
  }
std::vector<fs::path> layerFiles(const fs::path& worldDir) {
  std::vector<fs::path> result;
  if(!worldDir.empty() && fs::is_directory(worldDir/"vobs.d"))
    for(const auto& entry:fs::directory_iterator(worldDir/"vobs.d"))
      if(entry.is_regular_file() && entry.path().extension()==".json") result.push_back(entry.path());
  std::sort(result.begin(),result.end());
  return result;
  }
using Role=WorldEntities::Role;

const WorldEntities::SceneEntry* saveBound(const std::vector<Row>& rows,const WorldEntities::SceneEntry& target) {
  std::set<uint32_t> subtree;
  for(uint32_t i=0;i<rows.size();++i) {
    auto& row=*rows[i];
    if(&row!=&target && !subtree.contains(row.parent)) continue;
    if((row.role!=Role::Model && row.role!=Role::Effect) || MovableVobs::classify(row)) return &row;
    subtree.insert(i);
    }
  return nullptr;
  }

Result applyFile(WorldData::Data& data, Context& context, const fs::path& baseRoot, const fs::path& file,
                 const fs::path& contentRoot, WorldData::AttachmentGroup* group = nullptr) {
  Result result;
  auto error=[&](const std::string& context,const std::exception& e) {
    auto text=file.string()+": "+context+e.what();
    std::replace(text.begin(),text.end(),'\n',' '); std::replace(text.begin(),text.end(),'\r',' ');
    result.errors.push_back(std::move(text));
    };
  try {
    auto doc=document(file);
    if(group) {
      layerFields(doc,{"format","add"});
      array(member(doc,"add"));
      } else {
      layerFields(doc,{"format","add","remove","move","light","visual","effect"});
      }
    std::unordered_map<std::string,Row> base;
    std::set<uint32_t> ids;
    std::set<std::string> keys;
    auto collect=[&](const Row& v) {
      ids.insert(v->handle);
      if(!isAdded(*v)) base.emplace(v->placement.path,v); else keys.insert(key(*v));
      };
    visitRows(data.scene,collect);
    visitRows(context.removed,[&](const Row& v) { ids.insert(v->handle); });
    const auto visuals=layerVisuals(data,context,baseRoot,contentRoot);
    std::vector<Row> additions;
    std::vector<WorldEntities::Placement> placements;
    for(const auto& placed:data.authored)
      keys.insert(placed.key.path.substr(placed.key.path.rfind('/')+1));
    std::set<std::string> removals;
    struct Move { Row target; Vec3 position; Mat3 rotation; };
    std::vector<Move> moves;
    if(doc.HasMember("add")) {
      array(doc["add"]);
      for(const auto& entry:doc["add"].GetArray()) {
        std::string entryContext="add: ";
        try {
          const auto key=layerString(member(entry,"key")); entryContext="key "+jsonString(key)+": ";
          require(keys.insert(key).second,"duplicate key");
          const auto kind=layerString(member(entry,"kind"));
          WorldData::Attachment node;
          std::shared_ptr<Visual> meshVisual;
          float rootSlopeX=0, rootSlopeZ=0;
          node.key=key;
          if(kind=="entity" && !group) {
            layerFields(entry,{"key","kind","position","rotation","yaw_deg","components"});
            const auto& parts=member(entry,"components");
            layerFields(parts,{"model","collision"});
            require(parts.HasMember("model") || parts.HasMember("collision"),"empty components");
            auto& p=placements.emplace_back();
            p.key=WorldEntities::Key::placed(data.source.world,"layer",key);
            p.world={layerPosition(entry),layerRotation(entry)};
            auto assetFor=[&](const char* field) {
              auto name=layerString(member(parts,field));
              for(auto& c:name) c=char(std::toupper(uint8_t(c)));
              require(visuals.count(name)!=0,"unknown visual "+name);
              return visuals.at(name)->name;
              };
            if(parts.HasMember("model")) p.components.emplace_back(WorldEntities::Model{assetFor("model")});
            if(parts.HasMember("collision")) p.components.emplace_back(WorldEntities::Collision{assetFor("collision")});
            continue;
            }
          if(kind=="mesh") {
            layerFields(entry,{"key","kind","position","rotation","yaw_deg","visual","collision","root_slope"});
            auto name=layerString(member(entry,"visual"));
            require(name.find_first_of("/\\")==std::string::npos,"invalid visual name");
            for(auto& c:name) c=char(std::toupper(uint8_t(c)));
            require(visuals.count(name)!=0,"unknown visual "+name);
            const auto collision=layerString(member(entry,"collision"));
            require(collision=="none" || collision=="mesh","expected collision none or mesh");
            meshVisual=visuals.at(name);
            node.mesh=meshVisual->name;
            node.collision=collision=="mesh";
            if(entry.HasMember("root_slope")) {
              require(!group && !node.collision && entry.HasMember("yaw_deg"),
                      "root_slope requires a non-colliding yaw-only mesh placement");
              const auto& slope=entry["root_slope"];
              array(slope,2);
              rootSlopeX=layerFloat(slope[0]);
              rootSlopeZ=layerFloat(slope[1]);
              require(std::hypot(rootSlopeX,rootSlopeZ)<=1.f,"root_slope exceeds 45 degrees");
              }
            } else if(kind=="emitter") {
            layerFields(entry,{"key","kind","position","rotation","yaw_deg","pfx","flicker","up_cm"});
            node.particle=particleName(layerString(member(entry,"pfx")),context,baseRoot,contentRoot);
            // the flame's signal: smooth noise at pulse_hz plus trembling at jitter_hz, 1 +- amount (pfxmotion.h)
            if(entry.HasMember("flicker")) {
              const auto& f=entry["flicker"];
              layerFields(f,{"pulse_hz","jitter_hz","amount","seed"});
              auto& fl=node.lamp.flicker;
              fl.pulseHz=layerFloat(member(f,"pulse_hz"));
              require(fl.pulseHz>0 && fl.pulseHz<=30,"flicker.pulse_hz must be in 0..30");
              fl.jitterHz=layerFloat(member(f,"jitter_hz"));
              require(fl.jitterHz>=0 && fl.jitterHz<=60,"flicker.jitter_hz must be in 0..60");
              fl.amount=layerFloat(member(f,"amount"));
              require(fl.amount>0 && fl.amount<=1,"flicker.amount must be in 0..1");
              const auto& seed=member(f,"seed");
              require(seed.IsUint(),"flicker.seed must be an unsigned integer");
              fl.seed=seed.GetUint();
              }
            } else if(kind=="light") {
            layerFields(entry,{"key","kind","position","rotation","yaw_deg","range","color","color_ani","range_ani","ani_fps","cookie","source_cm","near","flicker_from","jitter_cm","sway_hz","up_cm"});
            auto* light=&node.light.emplace();
            light->light_type=LightType::POINT;
            light->range=layerFloat(member(entry,"range")); require(light->range>0,"range must be positive");
            light->color=layerColor(member(entry,"color"),"color");
            // flicker as the original's lights have it: colour and range keys looped at ani_fps, blended smoothly
            if(entry.HasMember("color_ani") || entry.HasMember("range_ani")) {
              const float fps=layerFloat(member(entry,"ani_fps"));
              require(fps>0 && fps<=60,"ani_fps must be in 0..60");
              if(entry.HasMember("color_ani")) {
                const auto& keys=entry["color_ani"];
                require(keys.IsArray() && keys.Size()>=2 && keys.Size()<=256,"color_ani must be an array of 2..256 colors");
                for(const auto& key:keys.GetArray())
                  light->color_animation_list.push_back(layerColor(key,"color_ani"));
                light->color_animation_fps=fps;
                }
              if(entry.HasMember("range_ani")) {
                const auto& keys=entry["range_ani"];
                require(keys.IsArray() && keys.Size()>=2 && keys.Size()<=256,"range_ani must be an array of 2..256 scales");
                for(const auto& key:keys.GetArray()) {
                  const float scale=layerFloat(key);
                  require(scale>0 && scale<=4,"range_ani scales must be in 0..4");
                  light->range_animation_scale.push_back(scale);
                  }
                light->range_animation_fps=fps;
                }
              } else require(!entry.HasMember("ani_fps"),"ani_fps without color_ani or range_ani");
            // a light mask (materials.json texture key, LightGroup): a lantern's cage on the light
            if(entry.HasMember("cookie")) {
              auto cookie=layerString(entry["cookie"]);
              for(auto& c:cookie) c=char(std::toupper(uint8_t(c)));
              require(!cookie.empty() && cookie.find_first_of("/\\")==std::string::npos &&
                      cookie.size()>4 && cookie.substr(cookie.size()-4)==".TGA","cookie: expected a texture name NAME.TGA");
              light->cookie=std::move(cookie);
              }
            layerLamp(entry,node.lamp,entry.HasMember("color_ani") || entry.HasMember("range_ani"));
            light->is_static=true; light->on=true; light->can_move=false;
            } else if(group && kind=="sound") {
            layerFields(entry,{"key","kind","position","rotation","yaw_deg","clip","radius"});
            auto& sound=node.sound.emplace();
            sound.name=key;
            sound.clip=layerString(member(entry,"clip"));
            sound.radius=layerFloat(member(entry,"radius"));
            require(sound.radius>0,"sound radius must be positive");
            sound.mode=uint8_t(SoundMode::LOOP);
            sound.enabled=true;
            sound.obstruction=false;
            } else fail(group ? "expected kind mesh, light, emitter or sound" : "expected kind mesh, light or emitter");
          node.pose={layerPosition(entry),layerRotation(entry)};
          // a tree's fire over a wick that turns with a hand: the entry stands this far up the world's vertical from
          // its place in the slot, whatever the slot's tilt (the burning torch)
          if(entry.HasMember("up_cm")) {
            require(group!=nullptr,"up_cm belongs to a vob tree");
            const float up=layerFloat(entry["up_cm"]);
            require(up>=-200 && up<=200,"up_cm must be in -200..200");
            node.up=up;
            }
          if(group) {
            group->nodes.push_back(std::move(node));
            continue;
            }

          // Stage layer records until all changes are validated.
          Row v;
          if(node.light) {
            auto light=std::make_shared<Light>();
            light->lamp=std::make_shared<LightPreset>(std::move(*node.light));
            static_cast<LampExtra&>(*light)=std::move(node.lamp);
            light->role=Role::Light;
            v=std::move(light);
            } else {
            if(!node.particle.empty()) {
              auto emitter=std::make_shared<Emitter>();
              emitter->flicker=node.lamp.flicker;
              v=std::move(emitter);
              v->visual=std::make_shared<VisualParticleEffect>();
              v->visual->type=VisualType::PARTICLE_EFFECT;
              v->visual->name=std::move(node.particle);
              } else {
              auto model=std::make_shared<LayerModel>();
              model->visual=std::move(meshVisual);
              model->slope={rootSlopeX,rootSlopeZ};
              v=std::move(model);
              }
            v->role=v->visual->type==VisualType::PARTICLE_EFFECT ? Role::Effect : Role::Model;
            v->visible=true;
            }
          v->position=node.pose.position; v->rotation=node.pose.rotation;
          v->fixed=node.collision;
          v->placement=WorldEntities::Key::placed(data.source.world,"layer",key);
          dynamic_cast<Added&>(*v).key=key; v->name=key; v->solid=node.collision;
          uint32_t hash=2166136261u;
          for(const char c:key) hash=(hash^uint8_t(c))*16777619u;
          v->handle=0x80000000u|(hash&0x7ffffffeu);
          require(ids.insert(v->handle).second,"layer ID collision");
          additions.push_back(std::move(v));
          }
        catch(const std::exception& e) { error(entryContext,e); }
        }
      }
    if(group) {
      for(auto& node:group->nodes) {
        const auto& from=node.lamp.flickerFrom;
        if(from.empty()) continue;
        const auto it=std::find_if(group->nodes.begin(),group->nodes.end(),[&](const auto& n){ return n.key==from; });
        require(it!=group->nodes.end() && !it->particle.empty() && it->lamp.flicker.active(),
                node.key+": flicker_from: no emitter "+jsonString(from)+" with flicker");
        node.lamp.flicker=it->lamp.flicker;
        }
      result.added=group->nodes.size();
      return result;
      }
    // A base lamp edited in place, by its id: the colour (its own colour keys go), the range, and what the layer
    // gives its own lamps: "near", "source_cm", "flicker_from" (the base's colour and range keys go), "jitter_cm".
    // The id, the place and the tree stay, so a save made before or after the edit fits the lamp as it did
    std::vector<std::pair<std::string,std::shared_ptr<BaseLight>>> relit;
    if(doc.HasMember("light")) {
      array(doc["light"]);
      for(const auto& entry:doc["light"].GetArray()) {
        std::string entryContext="light: ";
        try {
          const auto& value=member(entry,"key");
          const auto id=layerString(value);
          entryContext="key "+id+": ";
          require(base.count(id)!=0,"unknown placement key");
          const auto& target=*base.at(id);
          const auto* lamp=target.lamp ? &target : nullptr;
          require(lamp!=nullptr,"class "+target.placement.path+" is not a lamp");
          require(std::none_of(relit.begin(),relit.end(),[&](const auto& r) { return r.first==id; }),"duplicate light id");
          layerFields(entry,{"key","color","range","near","source_cm","flicker_from","jitter_cm","sway_hz","offset_cm"});
          require(entry.MemberCount()>1,"nothing to change");
          auto edited=std::make_shared<BaseLight>(*lamp);
          if(entry.HasMember("color")) {
            edited->lamp->color=layerColor(entry["color"],"color");
            edited->lamp->color_animation_list.clear();
            }
          if(entry.HasMember("range")) {
            edited->lamp->range=layerFloat(entry["range"]);
            require(edited->lamp->range>0,"range must be positive");
            }
          layerLamp(entry,*edited,false);
          if(entry.HasMember("offset_cm")) {
            // the light leaves the lamp's place for the flame of a model the layer put there; the lamp itself stays
            const auto& value=entry["offset_cm"]; array(value,3);
            for(unsigned i=0;i<3;++i) {
              edited->offsetCm[i]=layerFloat(value[i]);
              require(std::abs(edited->offsetCm[i])<=100,"offset_cm must be within 100 cm");
              }
            }
          if(entry.HasMember("flicker_from")) {
            edited->lamp->color_animation_list.clear();
            edited->lamp->range_animation_scale.clear();
            }
          relit.emplace_back(id,std::move(edited));
          }
        catch(const std::exception& e) { error(entryContext,e); }
        }
      }
    // a lamp's flicker_from names an emitter with "flicker" added by this or an earlier file
    const auto signal=[&](LampExtra& lamp, const std::string& label) {
      if(lamp.flickerFrom.empty()) return;
      const Emitter* source=nullptr;
      auto look=[&](const Row& o) {
        if(auto* e=dynamic_cast<const Emitter*>(o.get()); e!=nullptr && e->key==lamp.flickerFrom) source=e;
        };
      for(const auto& o:additions) look(o);
      if(source==nullptr) visitRows(data.scene,look);
      if(source==nullptr || !source->flicker.active())
        result.errors.push_back(file.string()+": "+label+": flicker_from: no emitter "+
                                jsonString(lamp.flickerFrom)+" with flicker");
      else
        lamp.flicker=source->flicker;
      };
    for(auto& v:additions)
      if(auto* light=dynamic_cast<Light*>(v.get())) signal(*light,"key "+jsonString(light->key));
    for(auto& [id,lamp]:relit) signal(*lamp,"id "+id);
    // A base mesh vob given another visual in place, by its id ("visual"): a model of the content takes the place
    // of the base's where the vob cannot be removed, because a lamp or a MOB under it holds saved state (a wall
    // torch's lamp hangs under its mesh). The id, the place, the tree and the collision flags stay, so a save fits
    struct Swap { Row target; std::shared_ptr<Visual> visual; };
    std::vector<Swap> swaps;
    if(doc.HasMember("visual")) {
      array(doc["visual"]);
      for(const auto& entry:doc["visual"].GetArray()) {
        std::string entryContext="visual: ";
        try {
          const auto& value=member(entry,"key");
          const auto id=layerString(value);
          entryContext="key "+id+": ";
          require(base.count(id)!=0,"unknown placement key");
          const auto& target=base.at(id);
          layerFields(entry,{"key","visual"});
          require(target->role==Role::Model && target->visual!=nullptr &&
                  (target->visual->type==VisualType::MESH || target->visual->type==VisualType::MULTI_RESOLUTION_MESH),
                  "class "+target->placement.path+" is not a static mesh vob");
          require(MovableVobs::classify(*target)==nullptr,"the vob's physics is bound to its base ID");
          require(std::none_of(swaps.begin(),swaps.end(),[&](const Swap& s) { return s.target->placement.path==id; }),"duplicate visual id");
          auto name=layerString(member(entry,"visual"));
          require(name.find_first_of("/\\")==std::string::npos,"invalid visual name");
          for(auto& c:name) c=char(std::toupper(uint8_t(c)));
          require(visuals.count(name)!=0,"unknown visual "+name);
          require(visuals.at(name)->type==VisualType::MESH,"visual "+name+" is not a static mesh");
          swaps.push_back({target,visuals.at(name)});
          }
        catch(const std::exception& e) { error(entryContext,e); }
        }
      }
    // A base vob that shows a particle effect given another effect in place, by its id ("effect"): a fire that
    // cannot be removed, because it is a trigger (zCPFXController) or a lamp hangs under it, burns an effect of the
    // content. The id, the class, the place and the tree stay, so a save fits
    if(doc.HasMember("effect")) {
      array(doc["effect"]);
      for(const auto& entry:doc["effect"].GetArray()) {
        std::string entryContext="effect: ";
        try {
          const auto& value=member(entry,"key");
          const auto id=layerString(value);
          entryContext="key "+id+": ";
          require(base.count(id)!=0,"unknown placement key");
          const auto& target=base.at(id);
          layerFields(entry,{"key","pfx"});
          require((target->role==Role::Effect || target->role==Role::Emitter) &&
                  target->visual!=nullptr && target->visual->type==VisualType::PARTICLE_EFFECT,
                  "class "+target->placement.path+" is not a vob with a particle effect");
          require(std::none_of(swaps.begin(),swaps.end(),[&](const Swap& s) { return s.target->placement.path==id; }),"duplicate effect id");
          auto visual=std::make_shared<asset::VisualParticleEffect>();
          visual->type=VisualType::PARTICLE_EFFECT;
          visual->name=particleName(layerString(member(entry,"pfx")),context,baseRoot,contentRoot);
          swaps.push_back({target,visual});
          }
        catch(const std::exception& e) { error(entryContext,e); }
        }
      }
    for(const char* operation:{"remove","move"}) if(doc.HasMember(operation)) {
      array(doc[operation]);
      for(const auto& entry:doc[operation].GetArray()) {
        std::string context=std::string(operation)+": ";
        try {
          const bool moving=std::string_view(operation)=="move";
          const auto& value=moving ? member(entry,"key") : entry;
          const auto id=layerString(value);
          context="key "+id+": ";
          require(base.count(id)!=0,"unknown placement key");
          const auto& target=*base.at(id);
          if(const auto* bound=saveBound(data.scene,target)) {
            const auto kind=target.placement.path;
            const auto& affected=bound->placement.path;
            fail("class "+kind+" cannot "+operation+": "+affected+" has saved state");
            }
          require(moving || std::none_of(swaps.begin(),swaps.end(),[&](const Swap& s) { return s.target->placement.path==id; }),
                  "visual or effect and remove of one id");
          if(moving) {
            layerFields(entry,{"key","position","rotation","yaw_deg"});
            moves.push_back({base.at(id),layerPosition(entry),layerRotation(entry)});
            } else {
            removals.insert(id);
            base.erase(id);
            }
          }
        catch(const std::exception& e) { error(context,e); }
        }
      }
    if(!result.errors.empty()) return result;
    for(const auto& [id,lamp]:relit)
      for(auto& row:data.scene)
        if(row->placement.path==id) {
          row=lamp;
          ++result.lit;
          break;
          }
    for(auto& swap:swaps) {
      swap.target->visual=swap.visual;
      ++result.swapped;
      }
    if(!removals.empty()) {
      // A removed transform forwards its children to its surviving parent.
      std::vector<uint32_t> remap(data.scene.size());
      size_t n=0;
      for(size_t i=0;i<data.scene.size();++i) {
        auto row=data.scene[i];
        if(row->parent!=WorldEntities::NoParent) row->parent=remap[row->parent];
        if(removals.contains(row->placement.path)) {
          remap[i]=row->parent;
          context.removed.push_back(row);
          ++result.removed;
          continue;
          }
        remap[i]=uint32_t(n);
        data.scene[n++]=std::move(row);
        }
      data.scene.resize(n);
      }
    for(auto& move:moves) {
      move.target->position=move.position; move.target->rotation=move.rotation;
      ++result.moved;
      }
    result.added=additions.size()+placements.size();
    for(auto& p:placements) data.authored.push_back(std::move(p));
    data.scene.insert(data.scene.end(),additions.begin(),additions.end());
    }
  catch(const std::exception& e) { error({},e); }
  return result;
  }
fs::path baseRootFromWorldDir(const fs::path& baseWorldDir) {
  auto clean = baseWorldDir.lexically_normal();
  if(clean.filename().empty() && clean.has_parent_path())
    clean = clean.parent_path();
  const auto worldsDir = clean.parent_path();
  const auto contentOrBase = worldsDir.parent_path();
  if(worldsDir.filename()=="worlds" && contentOrBase.filename()=="content")
    return contentOrBase.parent_path();
  return contentOrBase;
  }
} // namespace

Tempest::Vec2 rootSlope(const WorldEntities::SceneEntry& vob) {
  if(const auto* model=dynamic_cast<const LayerModel*>(&vob)) return model->slope;
  return {};
  }

bool isAdded(const WorldEntities::SceneEntry& vob) {
  return dynamic_cast<const Added*>(&vob)!=nullptr;
  }

const std::string& key(const WorldEntities::SceneEntry& vob) {
  if(const auto* added=dynamic_cast<const Added*>(&vob)) return added->key;
  static const std::string empty;
  return empty;
  }

Result apply(WorldData::Data& data,const fs::path& baseWorldDir,const fs::path& worldContentDir, GameHost::ParticleNameCheck particleNames,
             const std::map<std::string,fs::path>* ownMeshes) {
  Result total;
  if(const char* flag=std::getenv("OPENGOTHIC_VOB_LAYERS"); flag!=nullptr && std::string_view(flag)=="0")
    return total;
  std::vector<fs::path> files;
  try {
    files=layerFiles(worldContentDir);
    }
  catch(const fs::filesystem_error& error) {
    total.errors.push_back((worldContentDir/"vobs.d").string()+": "+error.what());
    Tempest::Log::e("vob layer: skipped ",total.errors.back());
    return total;
    }
  Context context;
  context.particleNames=std::move(particleNames);
  context.ownMeshes = ownMeshes;
  for(const auto& file:files) {
    const auto result=applyFile(data,context,baseRootFromWorldDir(baseWorldDir),file,worldContentDir.parent_path().parent_path());
    if(result.errors.empty())
      Tempest::Log::i("vob layer: ",file.string(),": applied added=",result.added," removed=",result.removed," moved=",result.moved," lit=",result.lit," visual=",result.swapped);
    else
      for(const auto& error:result.errors) Tempest::Log::e("vob layer: skipped ",error);
    total.added+=result.added; total.removed+=result.removed; total.moved+=result.moved; total.lit+=result.lit; total.swapped+=result.swapped;
    total.errors.insert(total.errors.end(),result.errors.begin(),result.errors.end());
    }
  total.errors.insert(total.errors.end(),context.particleErrors.begin(),context.particleErrors.end());
  return total;
  }

Result check(const fs::path& baseWorldDir,const fs::path& file,GameHost::ParticleNameCheck particleNames,
             const fs::path& contentRoot) {
  const auto world=contentRoot.empty() ? fs::path{} : contentRoot/"worlds"/baseWorldDir.filename();
  auto data=WorldData::read(baseWorldDir,world);
  Context context;
  context.particleNames=std::move(particleNames);
  for(const auto& previous:layerFiles(world)) {
    if(previous.filename()>=file.filename()) break;
    applyFile(data,context,baseRootFromWorldDir(baseWorldDir),previous,contentRoot);
    }
  auto result=applyFile(data,context,baseRootFromWorldDir(baseWorldDir),file,contentRoot);
  result.errors.insert(result.errors.end(),context.particleErrors.begin(),context.particleErrors.end());
  return result;
  }

Result readGroup(WorldData::AttachmentGroup& group, const fs::path& baseRoot, const fs::path& file, GameHost::ParticleNameCheck particleNames,
                const fs::path& contentRoot, const std::map<std::string,fs::path>* ownMeshes) {
  WorldData::Data data;
  Context context;
  context.particleNames=std::move(particleNames);
  context.ownMeshes=ownMeshes;
  WorldData::AttachmentGroup parsed;
  parsed.slotLocal=true;
  auto result=applyFile(data,context,baseRoot,file,contentRoot,&parsed);
  if(result.errors.empty()) group=std::move(parsed);
  return result;
  }

fs::path baseRootFromWorldDir(const fs::path& baseWorldDir) {
  auto clean = baseWorldDir.lexically_normal();
  if(clean.filename().empty() && clean.has_parent_path())
    clean = clean.parent_path();
  const auto worldsDir = clean.parent_path();
  const auto contentOrBase = worldsDir.parent_path();
  if(worldsDir.filename()=="worlds" && contentOrBase.filename()=="content")
    return contentOrBase.parent_path();
  return contentOrBase;
  }
} // namespace VobLayer
