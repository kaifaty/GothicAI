#include "worlddata.h"
#include "world/voblayer.h"
#include "basemesh.h"
#include "commandline.h"
#include "resources.h"
#include "worldbase.h"
#include "graphics/mesh/protomesh.h"
#include "gothic.h"
#include "gamemusic.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "game/definitions/effectdefinitiondata.h"
#include "game/definitions/particlecontent.h"
#include "game/definitions/particlesdefinitions.h"
#include "graphics/pfx/particlefx.h"
#include "graphics/pfx/pfxmotion.h"
#include "graphics/lightsource.h"
#include "graphics/visualfx.h"
#include "world/scenecomponents.h"
#include "world/componentstream.h"
#include "world/world.h"
#include "world/worldsound.h"
#include "world/worldobjects.h"
#include "world/movablevobs.h"
#include "world/objects/attachmentgroup.h"
#include "world/objects/fireplace.h"
#include "utils/workers.h"

#include <Tempest/Log>
#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <sys/wait.h>
#include <unistd.h>

namespace fs=std::filesystem;
namespace {
size_t assertions=0;

void require(bool value, const std::string& message) {
  ++assertions;
  if(!value) throw std::runtime_error(message);
  }

void textFile(const fs::path& path, const std::string& text) {
  fs::create_directories(path.parent_path());
  std::ofstream out(path); out << text;
  require(bool(out),"write "+path.string());
  }

int subprocess(const std::vector<std::string>& args) {
  const auto pid=fork();
  require(pid>=0,"subprocess must start");
  if(pid==0) {
    std::vector<char*> argv;
    for(const auto& arg:args) argv.push_back(const_cast<char*>(arg.c_str()));
    argv.push_back(nullptr);
    execvp(argv.front(),argv.data());
    _exit(127);
    }
  int status=0;
  require(waitpid(pid,&status,0)==pid,"subprocess must finish");
  return WIFEXITED(status) ? WEXITSTATUS(status) : 128;
  }

struct Fixture {
  fs::path root,base,content,world,layers;
  Fixture() {
    std::string pattern=(fs::temp_directory_path()/"gothic-vob-layer-XXXXXX").string();
    const auto* dir=mkdtemp(pattern.data());
    require(dir!=nullptr,"temporary fixture directory");
    root=dir; base=root/"base"; content=root/"content";
    world=base/"content/worlds/TEST"; layers=content/"worlds/TEST/vobs.d";
    auto data=original();
    WorldData::write(data,world);
    fs::create_directories(base/"content/meshes");
    asset::StaticMesh mesh;
    mesh.positions={{0,0,0},{100,0,0},{0,100,0}};
    mesh.bbox.min={0,0,0}; mesh.bbox.max={100,100,0};
    mesh.sub_meshes.resize(1);
    auto& sub=mesh.sub_meshes[0];
    sub.mat.name="BASE"; sub.mat.group=asset::MaterialGroup::STONE;
    sub.wedges={{{0,0,1},{0,0},0},{{0,0,1},{1,0},1},{{0,0,1},{0,1},2}};
    sub.triangles={{{0,1,2}}};
    writeBaseMesh(mesh,"BASE",base/"content/meshes/BASE.glb");
    textFile(base/"content/meshes/meshes.json",R"({"format":"gothic-meshes","version":1,"archives":[],"meshes":{"BASE":"BASE.glb"}})");
    }
  ~Fixture() { std::error_code error; fs::remove_all(root,error); }
  static WorldData::Data original() {
    WorldData::Data data;
    data.source={"TEST.ZEN",1234,42}; data.name="TEST";
    data.waynet=std::make_shared<asset::WayNet>();
    for(uint32_t id:{7u,43u,19u,31u}) {
      auto v=std::make_shared<WorldEntities::SceneEntry>();
      v->placement.path="TEST.ZEN/base_gothic/"+std::to_string(id);
      v->handle=id;
      if(id==43) v->parent=0;
      v->position={float(id),10,20}; v->visible=true;
      v->visual=std::make_shared<asset::VisualMesh>();
      v->visual->type=asset::VisualType::MESH; v->visual->name="BASE.3DS";
      data.scene.push_back(v);
      }
    return data;
    }
  void clearLayers() const {
    fs::remove_all(layers); fs::create_directories(layers);
    }
  WorldData::Data read() const {
    auto data=WorldData::read(world,content/"worlds/TEST");
    VobLayer::apply(data,world,content/"worlds/TEST",ParticleContent::nameChecker());
    return data;
    }
  };

std::string mesh(const std::string& key, const std::string& visual="BASE.3DS", const std::string& collision="none") {
  return "{\"key\":\""+key+"\",\"kind\":\"mesh\",\"visual\":\""+visual+
         "\",\"collision\":\""+collision+"\",\"position\":[100,200,300],\"yaw_deg\":90}";
  }

std::string emitter(const std::string& key, const std::string& pfx) {
  return "{\"key\":\""+key+"\",\"kind\":\"emitter\",\"pfx\":\""+pfx+
         "\",\"position\":[100,200,300],\"yaw_deg\":90}";
  }

const WorldEntities::SceneEntry* find(const WorldData::Data& data, uint32_t id) {
  const auto key="TEST.ZEN/base_gothic/"+std::to_string(id);
  for(const auto& row:data.scene)
    if(data.source.world=="TEST.ZEN" ? row->placement.path==key : row->handle==id)
      return row.get();
  return nullptr;
  }

void noLayers(const Fixture& f) {
  const auto expected=Fixture::original();
  require(WorldData::compare(expected,f.read()).empty(),"no layers must retain every base field, order and id");
  require(WorldData::compare(expected,WorldData::read(f.world)).empty(),"empty content path must retain base");
  setenv("OPENGOTHIC_CONTENT","",1);
  require(Resources::worldOverrideDir("TEST.ZEN").empty(),"empty content disables layers");
  setenv("OPENGOTHIC_CONTENT",f.content.c_str(),1);
  }

void validLayers(const Fixture& f) {
  f.clearLayers();
  textFile(f.layers/"basket.json",R"({"format":1,"add":[{"key":"life-fish-basket-1","kind":"entity",
    "position":[-8185,-189.5,-5665],"yaw_deg":20,"components":{"model":"BASE.3DS","collision":"BASE.3DS"}}]})");
  const auto layer=f.read();
  require(layer.authored.size()==1 && layer.authored.front().key.path=="TEST.ZEN/layer/life-fish-basket-1" &&
          layer.authored.front().world.position.y==-189.5f &&
          std::get<WorldEntities::Collision>(layer.authored.front().components.at(1)).asset=="BASE.3DS",
          "headless layer lost entity key, transform or collision");
  f.clearLayers();
  textFile(f.layers/"10-add.json","{\"format\":1,\"add\":["+mesh("base-solid","BASE.3DS","mesh")+","+
           mesh("own-ghost","VOB_LAYER_TEST_CUBE","none")+
           R"(,{"key":"lamp","kind":"light","position":[1,2,3],"rotation":[[0,0,1],[0,1,0],[-1,0,0]],"range":450,"color":[255,128,0],"color_ani":[[255,128,0],[200,90,10],[240,120,30]],"range_ani":[1,0.85],"ani_fps":12,"cookie":"own_lamp_cookie.tga","source_cm":1.5,"near":12}],"remove":["TEST.ZEN/base_gothic/19"],"move":[{"key":"TEST.ZEN/base_gothic/7","position":[11,22,33],"yaw_deg":0}]})");
  textFile(f.layers/"20-move.json",R"({"format":1,"move":[{"key":"TEST.ZEN/base_gothic/7","position":[44,55,66],"rotation":[[0,0,1],[0,1,0],[-1,0,0]]},{"key":"TEST.ZEN/base_gothic/43","position":[10,20,30],"yaw_deg":90}]})");
  const auto checked=VobLayer::check(f.world,f.layers/"10-add.json",ParticleContent::nameChecker(),f.content);
  require(checked.errors.empty() && checked.added==3 && checked.removed==1 && checked.moved==1,"offline checker valid layer counts");
  const auto data=f.read();
  require(data.scene.size()==6,"add three placements and remove one");
  require(data.scene[0].get()==find(data,7) && data.scene[2].get()==find(data,31),"base order and keys");
  require(find(data,19)==nullptr,"remove must erase base id");
  require(find(data,7)->position.x==44 && find(data,7)->position.y==55,"filename order must determine the last move");
  require(find(data,43)->position.x==10,"move can target nested base id");
  require(data.scene[3]->fixed && data.scene[3]->solid &&
          !data.scene[4]->fixed && !data.scene[4]->solid,"mesh/none world and player collision flags");
  require(data.scene[3]->visual->name=="BASE.3DS" && data.scene[4]->visual->name=="VOB_LAYER_TEST_CUBE.3DS","base and own visuals use runtime loadable names");
  data.scene[3]->visual->name="NW_HARBOUR_BARREL_01.3DS";
  require(MovableVobs::classifyVisual(data.scene[3]->visual->name)!=nullptr &&
          MovableVobs::classify(*data.scene[3])==nullptr,"layer props never become dynamic movable vobs");
  require(std::abs(data.scene[3]->rotation.columns[0].x)<.0001f &&
          std::abs(std::abs(data.scene[3]->rotation.columns[0].z)-1.f)<.0001f,"yaw rotates about the vertical axis");
  const auto* light=dynamic_cast<VobLayer::Light*>(data.scene[5].get());
  require(light!=nullptr && light->lamp->is_static && light->lamp->range==450 && light->lamp->color.r==255 && light->lamp->color.g==128 && light->lamp->color.b==0,"static light properties");
  require(light->lamp->color_animation_list.size()==3 && light->lamp->color_animation_list[1].r==200 && light->lamp->color_animation_list[1].b==10 &&
          light->lamp->color_animation_fps==12 && light->lamp->range_animation_scale.size()==2 && light->lamp->range_animation_scale[1]==0.85f &&
          light->lamp->range_animation_fps==12,"light flicker keys");
  require(light->lamp->cookie=="OWN_LAMP_COOKIE.TGA","light mask name, upper case");
  require(VobLayer::lightSourceCm(*light)==1.5f,"light source size");
  require(VobLayer::lightNear(*light)==12.f && VobLayer::lightNear(*data.scene[3])==0.f,"a lamp's own limit of the light near it");
  require(VobLayer::lightSourceCm(*data.scene[0])==VobLayer::DefaultLightSourceCm &&
          VobLayer::lightSourceCm(*data.scene[3])==VobLayer::DefaultLightSourceCm,"base vobs and layer props keep the default source size");
  require(VobLayer::flicker(*data.scene[0])==nullptr && VobLayer::flicker(*data.scene[3])==nullptr &&
          VobLayer::flicker(*light)==nullptr,"base vobs, layer props and a light without flicker_from carry no flame signal");
  const float rotationRows[3][3]={{0,0,1},{0,1,0},{-1,0,0}};
  for(unsigned row=0;row<3;++row) for(unsigned column=0;column<3;++column)
    require(light->rotation[column][row]==rotationRows[row][column] &&
            find(data,7)->rotation[column][row]==rotationRows[row][column],"add and move preserve scene.json matrix rows without transposing");
  setenv("OPENGOTHIC_VOB_LAYERS","0",1);
  require(WorldData::compare(Fixture::original(),f.read()).empty(),"OPENGOTHIC_VOB_LAYERS=0 skips all files");
  unsetenv("OPENGOTHIC_VOB_LAYERS");
  require(subprocess({GOTHIC_CONTENT_CONVERT,"check-vob-layer",f.world.string(),(f.layers/"10-add.json").string(),f.content.string()})==0,"converter CLI accepts a valid layer");
  }

void rejectedLayers(const Fixture& f) {
  const std::vector<std::pair<std::string,std::string>> bad={
    {"missing-id",R"({"format":1,"remove":["TEST.ZEN/base_gothic/98765"]})"},
    {"missing-move-id",R"({"format":1,"move":[{"key":"TEST.ZEN/base_gothic/98765","position":[0,0,0],"yaw_deg":0}]})"},
    {"duplicate-key","{\"format\":1,\"add\":["+mesh("existing")+"]}"},
    {"duplicate-in-file","{\"format\":1,\"add\":["+mesh("same")+","+mesh("same")+"]}"},
    {"duplicate-remove",R"({"format":1,"remove":["TEST.ZEN/base_gothic/19","TEST.ZEN/base_gothic/19"]})"},
    {"unknown-visual","{\"format\":1,\"add\":["+mesh("missing","NO_SUCH_VISUAL")+"]}"},
    {"schema",R"({"format":1,"add":[{"key":"bad-schema","kind":"mesh","position":[0,0],"yaw_deg":0,"visual":"BASE","collision":"none"}]})"},
    {"light-ani-fps",R"({"format":1,"add":[{"key":"bad-flicker","kind":"light","position":[0,0,0],"yaw_deg":0,"range":100,"color":[1,2,3],"color_ani":[[1,2,3],[4,5,6]]}]})"},
    {"light-ani-scale",R"({"format":1,"add":[{"key":"bad-flicker","kind":"light","position":[0,0,0],"yaw_deg":0,"range":100,"color":[1,2,3],"range_ani":[1,5],"ani_fps":10}]})"},
    {"light-cookie",R"({"format":1,"add":[{"key":"bad-cookie","kind":"light","position":[0,0,0],"yaw_deg":0,"range":100,"color":[1,2,3],"cookie":"masks/LAMP.TGA"}]})"},
    {"light-source",R"({"format":1,"add":[{"key":"bad-source","kind":"light","position":[0,0,0],"yaw_deg":0,"range":100,"color":[1,2,3],"source_cm":0}]})"},
    {"light-near",R"({"format":1,"add":[{"key":"bad-near","kind":"light","position":[0,0,0],"yaw_deg":0,"range":100,"color":[1,2,3],"near":0}]})"},
    {"light-ani-alone",R"({"format":1,"add":[{"key":"bad-flicker","kind":"light","position":[0,0,0],"yaw_deg":0,"range":100,"color":[1,2,3],"ani_fps":10}]})"},
    {"light-flicker-from",R"({"format":1,"add":[{"key":"bad-flicker","kind":"light","position":[0,0,0],"yaw_deg":0,"range":100,"color":[1,2,3],"flicker_from":"no-such-flame"}]})"},
    {"light-jitter-alone",R"({"format":1,"add":[{"key":"bad-flicker","kind":"light","position":[0,0,0],"yaw_deg":0,"range":100,"color":[1,2,3],"jitter_cm":1}]})"},
    {"light-flicker-ani",R"({"format":1,"add":[{"key":"bad-flicker","kind":"light","position":[0,0,0],"yaw_deg":0,"range":100,"color":[1,2,3],"flicker_from":"x","color_ani":[[1,2,3],[4,5,6]],"ani_fps":10}]})"},
    {"format",R"({"format":2})"}
    };
  for(const auto& [name,text]:bad) {
    f.clearLayers();
    textFile(f.layers/"00-valid.json","{\"format\":1,\"add\":["+mesh("existing")+"]}");
    // A valid mutation preceding the error must also be rolled back.
    auto transaction=text;
    transaction.insert(1,"\"move\":[{\"key\":\"TEST.ZEN/base_gothic/31\",\"position\":[999,0,0],\"yaw_deg\":0}],");
    if(name=="missing-move-id") transaction=text; // avoid duplicate JSON fields.
    const auto file=f.layers/("10-"+name+".json");
    textFile(file,transaction);
    textFile(f.layers/"20-valid.json","{\"format\":1,\"add\":["+mesh("after-error")+"]}");
    const auto checked=VobLayer::check(f.world,file,ParticleContent::nameChecker(),f.content);
    require(!checked.errors.empty(),name+": offline validation must reject");
    require(checked.errors.front().find(file.string())!=std::string::npos,name+": error must identify file");
    if(name=="missing-id" || name=="missing-move-id")
      require(checked.errors.front().find("98765")!=std::string::npos,name+": error must identify id");
    if(name=="unknown-visual")
      require(checked.errors.front().find("missing")!=std::string::npos,name+": error must identify key");
    size_t errors=0;
    Tempest::Log::setOutputCallback([&](Tempest::Log::Mode mode,const char* line) {
      if(mode==Tempest::Log::Error && std::string_view(line).find(file.filename().string())!=std::string::npos) ++errors;
      });
    const auto data=f.read();
    Tempest::Log::setOutputCallback({});
    require(errors==1,name+": exactly one error log per rejected file");
    require(data.scene.size()==6 && find(data,31)->position.x==31,name+": rejected file is atomic and subsequent files still apply");
    if(name=="schema")
      require(subprocess({GOTHIC_CONTENT_CONVERT,"check-vob-layer",f.world.string(),file.string(),f.content.string()})!=0,"converter CLI rejects schema errors");
    }
  }

// The fixture's world with a base lamp under vob 31: a torch's lamp with colour and range keys and a vob of its own
WorldData::Data lampWorld() {
  auto data=Fixture::original();
  auto lamp=std::make_shared<WorldEntities::SceneEntry>();
  lamp->placement.path="TEST.ZEN/base_gothic/950";
  lamp->role=WorldEntities::Role::Light; lamp->handle=950; lamp->position={5,6,7};
  lamp->parent=3;
  lamp->lamp=std::make_shared<asset::LightPreset>();
  auto& preset=*lamp->lamp;
  preset.preset="FIRESMALL"; preset.light_type=asset::LightType::POINT; preset.range=400; preset.on=true;
  preset.color={184,122,107,255};
  preset.color_animation_list={{184,122,107,255},{152,54,54,255}}; preset.color_animation_fps=2;
  preset.range_animation_scale={1.f,0.9f}; preset.range_animation_fps=4;
  auto child=std::make_shared<WorldEntities::SceneEntry>(*data.scene[3]);
  child->placement.path="TEST.ZEN/base_gothic/951";
  child->handle=951; child->parent=4;
  data.scene.push_back(lamp);
  data.scene.push_back(child);
  return data;
  }

// A base lamp edited in place ("light"): its colour, range, limit of the light near it and flame's size change under
// the same id, class, place and tree, which the saved state of the base is bound to
void baseLamps(const Fixture& f) {
  {
    const auto data=lampWorld();
    const auto* lamp=find(data,950);
    require(VobLayer::lightNear(*lamp)==0.f && VobLayer::lightSourceCm(*lamp)==VobLayer::DefaultLightSourceCm &&
            VobLayer::flicker(*lamp)==nullptr && VobLayer::lightOffset(*lamp)==std::array<float,3>{},
            "a base lamp has nothing of the layer's until it is edited");
  }
  f.clearLayers();
  textFile(f.layers/"10-lamp.json",R"({"format":1,"light":[{"key":"TEST.ZEN/base_gothic/950","color":[230,84,15],"near":8}],"remove":["TEST.ZEN/base_gothic/951"]})");
  textFile(f.layers/"20-lamp.json",R"({"format":1,"light":[{"key":"TEST.ZEN/base_gothic/950","range":350,"source_cm":9,"offset_cm":[1.5,-2,30]}]})");
  auto data=lampWorld();
  const auto result=VobLayer::apply(data,f.world,f.content/"worlds/TEST",ParticleContent::nameChecker());
  require(result.errors.empty() && result.lit==2 && result.removed==1 && result.added==0 && result.moved==0,
          "two files edit one base lamp");
  const auto* lamp=dynamic_cast<const VobLayer::BaseLight*>(find(data,950));
  require(lamp!=nullptr && !VobLayer::isAdded(*lamp) && lamp->role==WorldEntities::Role::Light &&
          lamp->lamp->preset=="FIRESMALL" && lamp->position.x==5 && lamp->position.y==6 && lamp->position.z==7 && lamp->lamp->on,
          "an edited base lamp keeps its id, class, preset and place");
  require(data.scene.size()==5 && lamp->parent==3 && data.scene[4].get()==lamp,
          "an edited base lamp stays where it was in the tree");
  require(lamp->lamp->color==asset::Color(230,84,15,255) && lamp->lamp->color_animation_list.empty(),
          "the colour replaces the base's colour and its colour keys");
  require(lamp->lamp->range==350 && lamp->lamp->range_animation_scale.size()==2 && lamp->lamp->range_animation_fps==4,
          "the range changes, the base's range keys stay");
  require(VobLayer::lightNear(*lamp)==8.f && VobLayer::lightSourceCm(*lamp)==9.f,
          "a later file keeps what an earlier one gave the lamp");
  require(VobLayer::lightOffset(*lamp)==(std::array<float,3>{1.5f,-2.f,30.f}),
          "the light's place moves off the lamp, whose own place stays");
  require(find(data,951)==nullptr,"a vob under the lamp removed by the same file is gone");
  setenv("OPENGOTHIC_VOB_LAYERS","0",1);
  auto plain=lampWorld();
  require(VobLayer::apply(plain,f.world,f.content/"worlds/TEST",ParticleContent::nameChecker()).lit==0 &&
          WorldData::compare(lampWorld(),plain).empty(),"OPENGOTHIC_VOB_LAYERS=0 leaves the base lamp as it is");
  unsetenv("OPENGOTHIC_VOB_LAYERS");

  struct Bad { std::string name, entry, id, reason; };
  const std::vector<Bad> bad={
    {"unknown-id",R"({"key":"TEST.ZEN/base_gothic/98765","near":8})","98765","unknown placement key"},
    {"not-a-lamp",R"({"key":"TEST.ZEN/base_gothic/31","near":8})","31","is not a lamp"},
    {"added-lamp",R"({"key":"own-lamp","near":8})","own-lamp","unknown placement key"},
    {"nothing",R"({"key":"TEST.ZEN/base_gothic/950"})","950","nothing to change"},
    {"place",R"({"key":"TEST.ZEN/base_gothic/950","position":[1,2,3]})","950","unknown field position"},
    {"color",R"({"key":"TEST.ZEN/base_gothic/950","color":[256,0,0]})","950","color must contain"},
    {"range",R"({"key":"TEST.ZEN/base_gothic/950","range":0})","950","range must be positive"},
    {"near",R"({"key":"TEST.ZEN/base_gothic/950","near":0})","950","near must be"},
    {"offset",R"({"key":"TEST.ZEN/base_gothic/950","offset_cm":[0,101,0]})","950","offset_cm must be"},
    {"source",R"({"key":"TEST.ZEN/base_gothic/950","source_cm":501})","950","source_cm must be"},
    {"jitter-alone",R"({"key":"TEST.ZEN/base_gothic/950","jitter_cm":1})","950","jitter_cm without flicker_from"},
    {"flicker-from",R"({"key":"TEST.ZEN/base_gothic/950","flicker_from":"no-such-flame"})","950","no emitter"},
    {"twice",R"({"key":"TEST.ZEN/base_gothic/950","near":8},{"key":"TEST.ZEN/base_gothic/950","range":300})","950","duplicate light id"}
    };
  Tempest::Log::setOutputCallback([](Tempest::Log::Mode,const char*) {});
  for(const auto& c:bad) {
    f.clearLayers();
    const auto file=f.layers/"10-bad.json";
    // the addition before the error is rolled back with it
    textFile(file,"{\"format\":1,\"add\":["+mesh("rolled-back")+"],\"light\":["+c.entry+"]}");
    textFile(f.layers/"20-valid.json",R"({"format":1,"light":[{"key":"TEST.ZEN/base_gothic/950","near":4}]})");
    auto rejected=lampWorld();
    const auto failed=VobLayer::apply(rejected,f.world,f.content/"worlds/TEST",ParticleContent::nameChecker());
    std::string errors;
    for(const auto& error:failed.errors) errors+=error;
    require(failed.errors.size()==1 && errors.find(file.string())!=std::string::npos &&
            errors.find(c.id)!=std::string::npos && errors.find(c.reason)!=std::string::npos,
            "lamp "+c.name+": the file is rejected with its name, the id and the reason");
    const auto* kept=dynamic_cast<const VobLayer::BaseLight*>(find(rejected,950));
    require(rejected.scene.size()==6 && failed.added==0 && kept!=nullptr && kept->lamp->color==asset::Color(184,122,107,255) &&
            kept->lamp->color_animation_list.size()==2 && kept->lamp->range==400 && find(rejected,951)->parent==4,
            "lamp "+c.name+": the rejected file changes nothing");
    require(failed.lit==1 && VobLayer::lightNear(*kept)==4.f,"lamp "+c.name+": the following file still applies");
    }
  Tempest::Log::setOutputCallback({});
  f.clearLayers();
  }

// A base mesh vob given another visual in place ("visual"): a vob with a lamp under it cannot be removed, so its
// model changes under the same id, class, place and tree
void baseVisuals(const Fixture& f) {
  f.clearLayers();
  textFile(f.layers/"10-visual.json",R"({"format":1,"visual":[{"key":"TEST.ZEN/base_gothic/31","visual":"vob_layer_test_cube"}],"light":[{"key":"TEST.ZEN/base_gothic/950","near":8}]})");
  auto data=lampWorld();
  const auto result=VobLayer::apply(data,f.world,f.content/"worlds/TEST",ParticleContent::nameChecker());
  require(result.errors.empty() && result.swapped==1 && result.lit==1 && result.removed==0 && result.added==0 && result.moved==0,
          "a base mesh vob takes a content model in place");
  const auto* vob=find(data,31);
  require(vob!=nullptr && !VobLayer::isAdded(*vob) && vob->role==WorldEntities::Role::Model && vob->position.x==31 &&
          vob->visual!=nullptr && vob->visual->type==asset::VisualType::MESH && vob->visual->name=="VOB_LAYER_TEST_CUBE.3DS","the vob keeps its id, class and place and shows the content model");
  require(find(data,950)->parent==3,"the lamp under the vob stays in the tree");
  require(find(data,7)->visual->name=="BASE.3DS" && find(data,19)->visual->name=="BASE.3DS",
          "other vobs with the same base visual keep it");
  struct Case { std::string name,json,id,message; };
  Tempest::Log::setOutputCallback([](Tempest::Log::Mode,const char*) {});
  for(const auto& c:std::initializer_list<Case>{
    {"unknown-id",R"({"key":"TEST.ZEN/base_gothic/98765","visual":"VOB_LAYER_TEST_CUBE"})","98765","unknown placement key"},
    {"not-a-mesh",R"({"key":"TEST.ZEN/base_gothic/950","visual":"VOB_LAYER_TEST_CUBE"})","950","is not a static mesh vob"},
    {"unknown-visual",R"({"key":"TEST.ZEN/base_gothic/31","visual":"MISSING"})","31","unknown visual"},
    {"twice",R"({"key":"TEST.ZEN/base_gothic/31","visual":"BASE"},{"key":"TEST.ZEN/base_gothic/31","visual":"VOB_LAYER_TEST_CUBE"})","31","duplicate visual id"},
    {"field",R"({"key":"TEST.ZEN/base_gothic/31","visual":"BASE","collision":"none"})","31","collision"}
    }) {
    f.clearLayers();
    textFile(f.layers/"10-bad.json","{\"format\":1,\"visual\":["+c.json+"]}");
    auto world=lampWorld();
    const auto failed=VobLayer::apply(world,f.world,f.content/"worlds/TEST",ParticleContent::nameChecker());
    require(failed.errors.size()==1 && failed.swapped==0 && failed.errors.front().find(c.id)!=std::string::npos &&
            failed.errors.front().find(c.message)!=std::string::npos,"visual "+c.name+": the file is rejected with the id and the cause");
    require(find(world,31)->visual->name=="BASE.3DS","visual "+c.name+": a rejected file leaves the vob its model");
    }
  f.clearLayers();
  textFile(f.layers/"10-both.json",R"({"format":1,"visual":[{"key":"TEST.ZEN/base_gothic/7","visual":"VOB_LAYER_TEST_CUBE"}],"remove":["TEST.ZEN/base_gothic/7"]})");
  auto world=lampWorld();
  require(!VobLayer::apply(world,f.world,f.content/"worlds/TEST",ParticleContent::nameChecker()).errors.empty() && find(world,7)!=nullptr &&
          find(world,7)->visual->name=="BASE.3DS","one file cannot give a vob a model and remove it");
  Tempest::Log::setOutputCallback({});
  }

// A base vob that shows a particle effect given another effect in place ("effect"): a trigger with an effect and an
// effect with a lamp under it cannot be removed, so their effect changes under the same id, class, place and tree
WorldData::Data effectWorld() {
  auto data=lampWorld();
  auto pfx=[](WorldEntities::Role type,uint32_t id) {
    auto vob=std::make_shared<WorldEntities::SceneEntry>();
    vob->role=type; vob->handle=id; vob->placement.path="TEST.ZEN/base_gothic/"+std::to_string(id); vob->position={float(id),0,0};
    auto visual=std::make_shared<asset::VisualParticleEffect>();
    visual->type=asset::VisualType::PARTICLE_EFFECT; visual->name="FIRE_SMOKE.PFX";
    vob->visual=visual;
    return vob;
    };
  auto fire=pfx(WorldEntities::Role::Effect,960);
  auto lamp=std::make_shared<WorldEntities::SceneEntry>();
  lamp->role=WorldEntities::Role::Light; lamp->handle=961; lamp->parent=4;
  lamp->placement.path="TEST.ZEN/base_gothic/961";
  lamp->lamp=std::make_shared<asset::LightPreset>();
  lamp->lamp->range=300; lamp->lamp->on=true;
  data.scene.push_back(fire);
  data.scene.push_back(lamp);
  data.scene.push_back(pfx(WorldEntities::Role::Emitter,962));
  return data;
  }

void baseEffects(const Fixture& f) {
  f.clearLayers();
  // the fixture's base has no script data: the names of two base effects stand in for the content's checker
  const GameHost::ParticleNameCheck names=[](std::string_view name,const fs::path&,const fs::path&,std::vector<std::string>&) {
    return name=="FIRE_SPARKS" || name=="FIRE_SMOKE";
    };
  textFile(f.layers/"10-effect.json",R"({"format":1,"effect":[{"key":"TEST.ZEN/base_gothic/960","pfx":"fire_sparks"},{"key":"TEST.ZEN/base_gothic/962","pfx":"FIRE_SPARKS.PFX"}]})");
  auto data=effectWorld();
  const auto result=VobLayer::apply(data,f.world,f.content/"worlds/TEST",names);
  require(result.errors.empty() && result.swapped==2 && result.removed==0 && result.added==0,
          "a base effect vob and a base effect trigger take a content effect in place");
  for(uint32_t id:{960u,962u}) {
    const auto* vob=find(data,id);
    require(vob!=nullptr && !VobLayer::isAdded(*vob) && vob->position.x==float(id) && vob->visual!=nullptr &&
            vob->visual->type==asset::VisualType::PARTICLE_EFFECT &&
            vob->visual->name=="FIRE_SPARKS.PFX","the vob keeps its id and place and burns the content effect");
    }
  require(find(data,960)->role==WorldEntities::Role::Effect && find(data,961)->parent==4,"lamp parent retained");
  require(find(data,962)->role==WorldEntities::Role::Emitter,"the trigger keeps its class");
  struct Case { std::string name,json,id,message; };
  Tempest::Log::setOutputCallback([](Tempest::Log::Mode,const char*) {});
  for(const auto& c:std::initializer_list<Case>{
    {"unknown-id",R"({"key":"TEST.ZEN/base_gothic/98765","pfx":"FIRE_SPARKS"})","98765","unknown placement key"},
    {"not-an-effect",R"({"key":"TEST.ZEN/base_gothic/31","pfx":"FIRE_SPARKS"})","31","is not a vob with a particle effect"},
    {"unknown-pfx",R"({"key":"TEST.ZEN/base_gothic/960","pfx":"MISSING"})","960","unknown PFX"},
    {"twice",R"({"key":"TEST.ZEN/base_gothic/960","pfx":"FIRE_SPARKS"},{"key":"TEST.ZEN/base_gothic/960","pfx":"FIRE_SPARKS"})","960","duplicate effect id"},
    {"field",R"({"key":"TEST.ZEN/base_gothic/960","pfx":"FIRE_SMOKE","yaw_deg":0})","960","yaw_deg"}
    }) {
    f.clearLayers();
      textFile(f.layers/"10-bad.json","{\"format\":1,\"effect\":["+c.json+"]}");
    auto world=effectWorld();
    const auto failed=VobLayer::apply(world,f.world,f.content/"worlds/TEST",names);
    require(failed.errors.size()==1 && failed.swapped==0 && failed.errors.front().find(c.id)!=std::string::npos &&
            failed.errors.front().find(c.message)!=std::string::npos,"effect "+c.name+": the file is rejected with the id and the cause");
    require(find(world,960)->visual->name=="FIRE_SMOKE.PFX","effect "+c.name+": a rejected file leaves the vob its effect");
    }
  f.clearLayers();
  textFile(f.layers/"10-both.json",R"({"format":1,"effect":[{"key":"TEST.ZEN/base_gothic/962","pfx":"FIRE_SPARKS"}],"remove":["TEST.ZEN/base_gothic/962"]})");
  auto world=effectWorld();
  require(!VobLayer::apply(world,f.world,f.content/"worlds/TEST",names).errors.empty() &&
          find(world,962)!=nullptr && find(world,962)->visual->name=="FIRE_SMOKE.PFX","one file cannot give a vob an effect and remove it");
  Tempest::Log::setOutputCallback({});
  f.clearLayers();
  }

void removedReferences(const Fixture& f) {
  for(bool move:{false,true}) {
    f.clearLayers();
    textFile(f.layers/"00-remove.json",R"({"format":1,"remove":["TEST.ZEN/base_gothic/19"]})");
    const auto file=f.layers/"10-removed-id.json";
    const auto operation=move ? R"("move":[{"key":"TEST.ZEN/base_gothic/19","position":[999,0,0],"yaw_deg":0}])" : R"("remove":["TEST.ZEN/base_gothic/19"])";
    textFile(file,"{\"format\":1,\"add\":["+mesh("rolled-back")+"],"+operation+"}");
    textFile(f.layers/"20-valid.json","{\"format\":1,\"add\":["+mesh("after-removed-error")+"]}");
    const auto checked=VobLayer::check(f.world,file,ParticleContent::nameChecker(),f.content);
    require(!checked.errors.empty() && checked.errors.front().find("19")!=std::string::npos &&
            checked.errors.front().find(file.string())!=std::string::npos,"offline checker rejects an already removed id with file and id");
    size_t errors=0;
    Tempest::Log::setOutputCallback([&](Tempest::Log::Mode mode,const char* line) {
      if(mode==Tempest::Log::Error && std::string_view(line).find(file.filename().string())!=std::string::npos) ++errors;
      });
    const auto data=f.read();
    Tempest::Log::setOutputCallback({});
    require(errors==1 && data.scene.size()==4 && find(data,19)==nullptr &&
            data.scene.back()->name=="after-removed-error","removed-id file is skipped atomically and the following file applies");
    }
  }

void unreadableLayers(const Fixture& f) {
  f.clearLayers();
  textFile(f.layers/"add.json","{\"format\":1,\"add\":["+mesh("inaccessible")+"]}");
  auto data=WorldData::read(f.world);
  const auto permissions=fs::status(f.layers).permissions();
  fs::permissions(f.layers,fs::perms::none);
  size_t errors=0;
  Tempest::Log::setOutputCallback([&](Tempest::Log::Mode mode,const char* line) {
    if(mode==Tempest::Log::Error && std::string_view(line).find(f.layers.string())!=std::string::npos) ++errors;
    });
  VobLayer::Result result;
  try { result=VobLayer::apply(data,f.world,f.content/"worlds/TEST",ParticleContent::nameChecker()); }
  catch(...) {
    fs::permissions(f.layers,permissions);
    Tempest::Log::setOutputCallback({});
    throw;
    }
  fs::permissions(f.layers,permissions);
  Tempest::Log::setOutputCallback({});
  require(result.errors.size()==1 && errors==1 && result.errors.front().find(f.layers.string())!=std::string::npos,
          "unreadable vobs.d returns one named error and log without throwing");
  require(WorldData::compare(Fixture::original(),data).empty(),"unreadable vobs.d preserves the base world");
  }

void saveBoundPolicy(const Fixture& f) {
  using WorldEntities::Role;
  Tempest::Log::setOutputCallback([](Tempest::Log::Mode,const char*) {});
  size_t cases=0;
  for(int tag=0;tag<=int(Role::Platform);++tag) {
    if(Role(tag)==Role::Effect) continue;
    const auto className=std::to_string(tag);
    for(bool descendant:{false,true}) for(bool move:{false,true}) {
      f.clearLayers();
      auto data=Fixture::original();
      auto target=std::make_shared<WorldEntities::SceneEntry>(*data.scene[2]);
      target->handle=900; target->placement.path="TEST.ZEN/base_gothic/900";
      auto bound=target;
      if(descendant) {
        bound=std::make_shared<WorldEntities::SceneEntry>(*target);
        bound->handle=901; bound->placement.path="TEST.ZEN/base_gothic/901"; bound->parent=4;
        }
      bound->role=Role(tag);
      if(bound->role==Role::Model) {
        bound->visual=std::make_shared<asset::VisualMesh>();
        bound->visual->type=asset::VisualType::MESH;
        bound->visual->name="NW_HARBOUR_BARREL_01.3DS";
        require(MovableVobs::classify(*bound)!=nullptr,"policy fixture must match movable physics");
        }
      data.scene.push_back(target);
      if(descendant) data.scene.push_back(bound);
      const auto file=f.layers/"10-protected.json";
      const auto operation=move ? R"("move":[{"key":"TEST.ZEN/base_gothic/900","position":[999,0,0],"yaw_deg":0}])" : R"("remove":["TEST.ZEN/base_gothic/900"])";
      textFile(file,"{\"format\":1,\"add\":["+mesh("rolled-back")+"],"+operation+"}");
      textFile(f.layers/"20-valid.json","{\"format\":1,\"add\":["+mesh("after-policy-error")+"]}");
      const auto result=VobLayer::apply(data,f.world,f.content/"worlds/TEST",ParticleContent::nameChecker());
      require(!result.errors.empty(),className+": remove/move must reject save-bound objects");
      std::string errors;
      for(const auto& error:result.errors) errors+=error;
      require(errors.find(file.string())!=std::string::npos && errors.find(bound->placement.path)!=std::string::npos,
              className+": policy error identifies filename and protected key");
      require(data.scene.size()==6u+descendant && find(data,900)==target.get() && target->position.x==19 &&
              result.added==1,className+": rejected file rolls back additions and mutation; following file applies");
      ++cases;
      }
    }
  Tempest::Log::setOutputCallback({});
  require(cases==4*int(Role::Platform),"both operations and descendants checked for every protected role");
  }

void particleFields(const Def::ParticleEffect& actual, const Def::ParticleEffect& expected) {
  size_t compared=0;
#define COMPARE_PARTICLE_FIELD(type, fieldName, extent, symbol) \
  require(actual.fieldName==expected.fieldName,"inherited/set source particle field C_PARTICLEFX." symbol); \
  ++compared;
  DEF_PARTICLE_EFFECT_FIELDS(COMPARE_PARTICLE_FIELD)
#undef COMPARE_PARTICLE_FIELD
  require(compared==57,"every prepared C_PARTICLEFX field was compared");
  }

void particleSettings(const ParticleFx& actual, const ParticleFx& expected) {
#define SAME_PARTICLE_FIELD(field) require(actual.field==expected.field,"derived particle setting " #field)
  SAME_PARTICLE_FIELD(ppsValue); SAME_PARTICLE_FIELD(ppsScaleKeys);
  SAME_PARTICLE_FIELD(ppsIsLooping); SAME_PARTICLE_FIELD(ppsIsSmooth); SAME_PARTICLE_FIELD(ppsFPS);
  SAME_PARTICLE_FIELD(ppsCreateEm); SAME_PARTICLE_FIELD(ppsCreateEmDelay);
  SAME_PARTICLE_FIELD(shpType); SAME_PARTICLE_FIELD(shpFOR); SAME_PARTICLE_FIELD(shpOffsetVec);
  SAME_PARTICLE_FIELD(shpDistribType); SAME_PARTICLE_FIELD(shpDistribWalkSpeed); SAME_PARTICLE_FIELD(shpIsVolume);
  SAME_PARTICLE_FIELD(shpDim); SAME_PARTICLE_FIELD(shpMesh); SAME_PARTICLE_FIELD(shpMesh_S); SAME_PARTICLE_FIELD(shpMeshRender);
  SAME_PARTICLE_FIELD(shpScaleKeys); SAME_PARTICLE_FIELD(shpScaleIsLooping); SAME_PARTICLE_FIELD(shpScaleIsSmooth);
  SAME_PARTICLE_FIELD(shpScaleFPS); SAME_PARTICLE_FIELD(dirMode); SAME_PARTICLE_FIELD(dirFOR);
  SAME_PARTICLE_FIELD(dirModeTargetFOR); SAME_PARTICLE_FIELD(dirModeTargetPos);
  SAME_PARTICLE_FIELD(dirAngleHead); SAME_PARTICLE_FIELD(dirAngleHeadVar); SAME_PARTICLE_FIELD(dirAngleElev);
  SAME_PARTICLE_FIELD(dirAngleElevVar); SAME_PARTICLE_FIELD(velAvg); SAME_PARTICLE_FIELD(velVar);
  SAME_PARTICLE_FIELD(lspPartAvg); SAME_PARTICLE_FIELD(lspPartVar); SAME_PARTICLE_FIELD(flyGravity); SAME_PARTICLE_FIELD(flyCollDet);
  SAME_PARTICLE_FIELD(visMaterial); SAME_PARTICLE_FIELD(visOrientation); SAME_PARTICLE_FIELD(visTexIsQuadPoly);
  SAME_PARTICLE_FIELD(visTexAniFPS); SAME_PARTICLE_FIELD(visTexAniIsLooping); SAME_PARTICLE_FIELD(visTexColorStart);
  SAME_PARTICLE_FIELD(visTexColorEnd); SAME_PARTICLE_FIELD(visSizeStart); SAME_PARTICLE_FIELD(visSizeEndScale);
  SAME_PARTICLE_FIELD(visAlphaStart); SAME_PARTICLE_FIELD(visAlphaEnd); SAME_PARTICLE_FIELD(visYawAlign); SAME_PARTICLE_FIELD(visZBias);
  SAME_PARTICLE_FIELD(trlTexture); SAME_PARTICLE_FIELD(trlFadeSpeed); SAME_PARTICLE_FIELD(trlWidth);
  SAME_PARTICLE_FIELD(mrkTexture); SAME_PARTICLE_FIELD(mrkFadeSpeed); SAME_PARTICLE_FIELD(mrkSize);
  SAME_PARTICLE_FIELD(flockMode); SAME_PARTICLE_FIELD(flockStrength); SAME_PARTICLE_FIELD(useEmittersFOR);
  SAME_PARTICLE_FIELD(timeStartEnd_S); SAME_PARTICLE_FIELD(m_bIsAmbientPFX); SAME_PARTICLE_FIELD(prefferedTime);
  SAME_PARTICLE_FIELD(softDepth);
#undef SAME_PARTICLE_FIELD
  require(actual.maxLifetime()==expected.maxLifetime() && actual.maxPps()==expected.maxPps() &&
          actual.effectPrefferedTime()==expected.effectPrefferedTime(),"derived lifetime and emission limits");
  }

void preparedParticleToolChecks(const fs::path& contentRoot, const fs::path& baseRoot) {
  const Fixture native;
  constexpr auto stock=EffectDefinitionData::stockParticleProgram;
  const auto source=EffectDefinitionData::particleSection(baseRoot,stock);
  const auto target=EffectDefinitionData::particleSection(native.base,stock);
  fs::create_directories(target.parent_path());
  fs::copy_file(source,target);
  require(!fs::exists(native.base/"programs"),"offline base has a particle catalog without a program index");

  const auto file=native.content/"emitters.json";
  textFile(file,"{\"format\":1,\"add\":["+emitter("base-flame","fire_medium.PfX")+","+
           emitter("own-flame","own_test_smoke.pfx")+"]}");
  require(subprocess({GOTHIC_CONTENT_CONVERT,"check-particles",native.base.string(),contentRoot.string()})==0,
          "converter CLI checks own particle definitions against a catalog without packed bytecode");
  require(subprocess({GOTHIC_CONTENT_CONVERT,"check-vob-layer",native.world.string(),file.string(),contentRoot.string()})==0,
          "converter CLI checks a layer's base and own particle names without packed bytecode");
  require(subprocess({GOTHIC_CONTENT_CONVERT,"check-vob-tree",native.base.string(),file.string(),contentRoot.string()})==0,
          "converter CLI checks a tree's base and own particle names without packed bytecode");
  }

void particleDefinitions(const Fixture& f, const fs::path& baseRoot) {
  const auto catalog=ParticleContent::openStockCatalog(baseRoot);
  require(catalog.has_value(),"particle fixture requires the prepared stock catalog");
  const auto directory=f.content/"particles.d";
  textFile(directory/"10-smoke.json",R"({"format":1,"effects":[
    {"name":"OWN_TEST_COPY","base":"fire_smoke.pfx","set":{}},
    {"name":"OWN_TEST_SMOKE","base":"FIRE_SMOKE","set":{"visTexColorStart_S":"80 80 80","visAlphaStart":200,"lspPartAvg":12000,"ppsIsSmooth":1}},
    {"name":"OWN_TEST_CHAIN","base":"own_test_smoke.pfx","set":{"velAvg":0.23}}]})");
  textFile(directory/"20-chain.json",R"({"format":1,"effects":[{"name":"OWN_TEST_NEXT","base":"own_test_chain.PfX","set":{}}]})");
  textFile(directory/"30-flip.json",R"({"format":1,"effects":[
    {"name":"OWN_TEST_FLIP","base":"FIRE_SMOKE","set":{},"flipbook":{"cols":8,"rows":4,"frames":30,"fps":24,"yaw":true,"steady":true}},
    {"name":"OWN_TEST_FLIP_CHILD","base":"OWN_TEST_FLIP","set":{"velAvg":0.1}}]})");
  textFile(directory/"40-motion.json",R"({"format":1,"effects":[
    {"name":"OWN_TEST_SPARKS","base":"FIRE_SPARKS","set":{"visOrientation_S":"VELO","visAlphaFunc_S":"ADD"},"curl":{"strength":1.5,"frequency":4,"speed":0.3},"drag":2,"stretch":0.025,"minPixels":1.5,"softDepth":35,"hdr":{"from":1,"to":9,"edge":0.25}},
    {"name":"OWN_TEST_SPARKS_CHILD","base":"OWN_TEST_SPARKS","set":{},"drag":3},
    {"name":"OWN_TEST_SOFT","base":"FIRE_SMOKE","set":{},"softDepth":120}]})");
  textFile(directory/"50-haze.json",R"({"format":1,"effects":[
    {"name":"OWN_TEST_HAZE","base":"FIRE_SMOKE","set":{"visAlphaFunc_S":"BLEND"},"haze":{"shift":3,"cell":5}},
    {"name":"OWN_TEST_LEAN","base":"OWN_TEST_FLIP","set":{},"lean":{"rise":1.8,"max_deg":45,"along":0.3,"grow":0.25,"grow_from":0.16},"wind":0.5},
    {"name":"OWN_TEST_TAIL","base":"FIRE_SMOKE","set":{},"inherit":0.75,"drag":1,"wind":1,"plume":{"height":42,"rise":2.2,"wind":0.5},"light":{"range":450,"color":[255,150,60],"keys":[0.5,1,0],"colors":[[255,120,40],[255,200,120]],"fps":6,"at":[-8,77,1],"loop":true},"node":"bip01 fplace"}]})");
  textFile(directory/"60-replace.json",R"({"format":1,"effects":[
    {"name":"OWN_TEST_PUFF","base":"FIRE_SMOKE","set":{},"flipbook":{"cols":8,"rows":8,"frames":64,"fps":10,"once":true}},
    {"name":"FIRE_SPARKS","base":"OWN_TEST_SPARKS","replaces":true,"set":{"ppsValue":7.0},"with":["OWN_TEST_PUFF","OWN_TEST_TAIL"]},
    {"name":"OWN_TEST_DROP","base":"FIRE_SMOKE","set":{"useEmittersFOR":0},"land":"own_test_puff.pfx"}]})");
  textFile(directory/"70-pee.json",R"({"format":1,"effects":[{"name":"PEE","base":"PEE","replaces":true,"set":{"flyGravity_S":"0 -1 0"}}]})");
  const auto original=catalog->materialize("FIRE_SMOKE");
  require(original!=nullptr,"base FIRE_SMOKE definition");
  const auto loaded=ParticleContent::load(*catalog,f.content);
  require(loaded.errors.empty() && loaded.effects.size()==16,"own definitions load in filename and declaration order");
  const auto& sparks=loaded.motions.at("OWN_TEST_SPARKS_CHILD");
  require(sparks.curlStrength==1.5f && sparks.curlFrequency==4.f && sparks.curlSpeed==0.3f && sparks.drag==3.f &&
          sparks.stretch==0.025f && sparks.minPixels==1.5f && sparks.softDepth==35.f &&
          loaded.motions.at("OWN_TEST_SPARKS").drag==2.f && loaded.motions.at("OWN_TEST_SOFT").softDepth==120.f &&
          sparks.hdrFrom==1.f && sparks.hdrTo==9.f && sparks.hdrEdge==0.25f,
          "curl, drag, stretch, minPixels, softDepth and hdr are read and inherited field by field from an own base");
  require(loaded.motions.at("OWN_TEST_HAZE").hazeShift==3.f && loaded.motions.at("OWN_TEST_HAZE").hazeCell==5.f,"haze is read");
  {
  const auto& lean=loaded.motions.at("OWN_TEST_LEAN");
  require(lean.leanRise==1.8f && lean.leanMaxDeg==45.f && lean.leanResponse==0.12f && lean.leanAlong==0.3f && lean.leanGrow==0.25f && lean.leanGrowFrom==0.16f && lean.inherit==0 &&
          loaded.motions.at("OWN_TEST_TAIL").inherit==0.75f && lean.wind==0.5f &&
          loaded.motions.at("OWN_TEST_TAIL").wind==1.f && loaded.motions.at("OWN_TEST_TAIL").plumeHeight==42.f &&
          loaded.motions.at("OWN_TEST_TAIL").plumeRise==2.2f,"lean, inherit, wind and plume are read");
  const auto& lit=loaded.motions.at("OWN_TEST_TAIL");
  require(lit.lightRange==450.f && lit.lightColor[0]==255.f && lit.lightColor[1]==150.f && lit.lightColor[2]==60.f &&
          lit.lightKeys==std::vector<float>({0.5f,1.f,0.f}) && lit.lightFps==6.f && lean.lightRange==0.f,"light is read");
  require(lit.lightAt[0]==-8.f && lit.lightAt[1]==77.f && lit.lightAt[2]==1.f && lit.lightLoop &&
          lit.lightColors==std::vector<std::array<float,3>>({{255.f,120.f,40.f},{255.f,200.f,120.f}}) &&
          lean.lightAt[1]==0.f && !lean.lightLoop && lean.lightColors.empty(),"light at, loop and colors are read");
  require(loaded.nodes.size()==1 && loaded.nodes.at("OWN_TEST_TAIL")=="BIP01 FPLACE","node is read in upper case");
  }
  require(loaded.flipbooks.at("OWN_TEST_PUFF").once && !loaded.flipbooks.at("OWN_TEST_FLIP").once &&
          loaded.effects.at("FIRE_SPARKS")->pps_value==7.f && loaded.motions.at("FIRE_SPARKS").drag==2.f &&
          loaded.with.at("FIRE_SPARKS")==std::vector<std::string>{"OWN_TEST_PUFF","OWN_TEST_TAIL"} && loaded.with.size()==1,
          "once, replaces and with are read");
  require(loaded.land.size()==1 && loaded.land.at("OWN_TEST_DROP")=="OWN_TEST_PUFF" && loaded.with.count("OWN_TEST_DROP")==0,
          "land is read and names its effect canonically");
  require(loaded.motions.count("OWN_TEST_SMOKE")==0 && loaded.motions.count("OWN_TEST_FLIP")==0,"effects without them have no motion");
  const auto flip=loaded.flipbooks.find("OWN_TEST_FLIP");
  require(flip!=loaded.flipbooks.end() && flip->second.cols==8 && flip->second.rows==4 && flip->second.frames==30 &&
          flip->second.fps==24.f && flip->second.yaw && flip->second.steady,"flipbook fields are read");
  require(loaded.flipbooks.count("OWN_TEST_FLIP_CHILD")==1 && loaded.flipbooks.at("OWN_TEST_FLIP_CHILD").frames==30 &&
          loaded.flipbooks.count("OWN_TEST_SMOKE")==0,"a flipbook is inherited from an own base only");
  particleFields(*loaded.effects.at("OWN_TEST_COPY"),*original);
  auto expected=*original;
  expected.vis_tex_color_start_s="80 80 80"; expected.vis_alpha_start=200;
  expected.lsp_part_avg=12000; expected.pps_is_smooth=1;
  particleFields(*loaded.effects.at("OWN_TEST_SMOKE"),expected);
  expected.vel_avg=0.23f;
  particleFields(*loaded.effects.at("OWN_TEST_CHAIN"),expected);
  particleFields(*loaded.effects.at("OWN_TEST_NEXT"),expected);
  require(subprocess({GOTHIC_CONTENT_CONVERT,"check-particles",baseRoot.string(),f.content.string()})==0,
          "converter CLI accepts own definitions and chains");
  preparedParticleToolChecks(f.content,baseRoot);

  const std::vector<std::pair<std::string,std::string>> invalid={
    {"unknown-field",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{"unknownField":1}})"},
    {"float-type",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{"visAlphaStart":"opaque"}})"},
    {"int-type",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{"ppsIsSmooth":0.5}})"},
    {"string-type",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{"visTexColorStart_S":80}})"},
    {"unknown-base",R"({"name":"OWN_BAD","base":"NO_SUCH_BASE","set":{}})"},
    {"base-conflict",R"({"name":"FIRE_SMOKE","base":"LIGHTSMOKE","set":{}})"},
    {"duplicate",R"({"name":"OWN_PREVIOUS","base":"FIRE_SMOKE","set":{}})"},
    {"format",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{}})"},
    {"name",R"({"name":"own-smoke","base":"FIRE_SMOKE","set":{}})"},
    {"flip-frames",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"flipbook":{"cols":2,"rows":2,"frames":5,"fps":24}})"},
    {"flip-grid",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"flipbook":{"cols":9,"rows":1,"frames":4,"fps":24}})"},
    {"flip-field",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"flipbook":{"cols":2,"rows":2,"frames":4,"fps":24,"loop":1}})"},
    {"flip-yaw",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"flipbook":{"cols":2,"rows":2,"frames":4,"fps":24,"yaw":1}})"},
    {"flip-steady",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"flipbook":{"cols":2,"rows":2,"frames":4,"fps":24,"steady":1}})"},
    {"lean-no-steady",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"lean":{"rise":1.8}})"},
    {"lean-along",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"flipbook":{"cols":2,"rows":2,"frames":4,"fps":24,"steady":true},"lean":{"rise":1.8,"along":0}})"},
    {"lean-grow",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"flipbook":{"cols":2,"rows":2,"frames":4,"fps":24,"steady":true},"lean":{"rise":1.8,"grow":3}})"},
    {"light-range",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"light":{"range":5,"color":[255,150,60]}})"},
    {"light-color",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"light":{"range":450,"color":[255,150]}})"},
    {"light-fps",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"light":{"range":450,"color":[255,150,60],"fps":6}})"},
    {"light-at-size",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"light":{"range":450,"color":[255,150,60],"at":[0,77]}})"},
    {"light-at-range",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"light":{"range":450,"color":[255,150,60],"at":[0,201,0]}})"},
    {"light-colors-one",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"light":{"range":450,"color":[255,150,60],"colors":[[255,150,60]],"fps":6}})"},
    {"light-colors-many",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"light":{"range":450,"color":[255,150,60],"colors":[[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3],[1,2,3]],"fps":6}})"},
    {"light-colors-value",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"light":{"range":450,"color":[255,150,60],"colors":[[255,150,60],[256,0,0]],"fps":6}})"},
    {"node-type",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"node":3})"},
    {"node-empty",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"node":""})"},
    {"light-colors-fps",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"light":{"range":450,"color":[255,150,60],"colors":[[255,150,60],[255,0,0]]}})"},
    {"lean-no-rise",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"flipbook":{"cols":2,"rows":2,"frames":4,"fps":24,"steady":true},"lean":{"max_deg":45}})"},
    {"inherit-steady",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"flipbook":{"cols":2,"rows":2,"frames":4,"fps":24,"steady":true},"inherit":0.5})"},
    {"replaces-none",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"replaces":true})"},
    {"replaces-missing",R"({"name":"FIRE_SMOKE","base":"FIRE_SPARKS","set":{}})"},
    {"with-unknown",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"with":["OWN_NONE"]})"},
    {"with-base",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"with":["FIRE_SMOKE"]})"},
    {"with-nested",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"with":["FIRE_SPARKS"]})"},
    {"with-empty",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"with":[]})"},
    {"land-unknown",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{"useEmittersFOR":0},"land":"OWN_NONE"})"},
    {"land-base",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{"useEmittersFOR":0},"land":"FIRE_SMOKE"})"},
    {"land-emitter",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{"useEmittersFOR":1},"land":"OWN_PREVIOUS"})"},
    {"land-steady",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{"useEmittersFOR":0},"flipbook":{"cols":2,"rows":2,"frames":4,"fps":24,"steady":true},"land":"OWN_PREVIOUS"})"},
    {"land-type",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{"useEmittersFOR":0},"land":["OWN_PREVIOUS"]})"},
    {"land-nested",R"({"name":"OWN_BAD_DROP","base":"FIRE_SMOKE","set":{"useEmittersFOR":0},"land":"OWN_PREVIOUS"},{"name":"OWN_BAD","base":"FIRE_SMOKE","set":{"useEmittersFOR":0},"land":"OWN_BAD_DROP"})"},
    {"once-steady",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"flipbook":{"cols":2,"rows":2,"frames":4,"fps":24,"steady":true,"once":true}})"},
    {"plume-no-wind",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"drag":1,"plume":{"height":42,"rise":2.2,"wind":0.5}})"},
    {"plume-no-rise",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"drag":1,"wind":1,"plume":{"height":42,"wind":0.5}})"},
    {"wind-no-drag",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"wind":1})"},
    {"wind-range",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"drag":1,"wind":3})"},
    {"inherit-range",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"inherit":1.5})"},
    {"curl-frequency",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"curl":{"strength":1,"frequency":0}})"},
    {"curl-field",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"curl":{"strength":1,"frequency":2,"octaves":3}})"},
    {"drag-range",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"drag":60})"},
    {"stretch-orientation",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{"visOrientation_S":"NONE"},"stretch":0.02})"},
    {"min-pixels-flipbook",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"minPixels":1.5,"flipbook":{"cols":2,"rows":2,"frames":4,"fps":24}})"},
    {"hdr-blend",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{"visAlphaFunc_S":"BLEND"},"hdr":{"from":1,"to":9,"edge":0.25}})"},
    {"hdr-range",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{"visAlphaFunc_S":"ADD"},"hdr":{"from":4,"to":4,"edge":0.25}})"},
    {"hdr-field",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{"visAlphaFunc_S":"ADD"},"hdr":{"from":1,"to":9}})"},
    {"haze-field",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"haze":{"shift":3}})"},
    {"haze-range",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"haze":{"shift":30,"cell":5}})"},
    {"haze-flipbook",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"haze":{"shift":3,"cell":5},"flipbook":{"cols":2,"rows":2,"frames":4,"fps":24}})"},
    {"soft-depth-negative",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"softDepth":-1})"},
    {"soft-depth-range",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"softDepth":2001})"},
    {"soft-depth-type",R"({"name":"OWN_BAD","base":"FIRE_SMOKE","set":{},"softDepth":"deep"})"}
    };
  const auto errorsRoot=f.root/"particle-errors";
  for(const auto& [kind,entry]:invalid) {
    fs::remove_all(errorsRoot);
    textFile(errorsRoot/"particles.d/00-valid.json",R"({"format":1,"effects":[{"name":"OWN_PREVIOUS","base":"FIRE_SMOKE","set":{}}]})");
    const auto file=errorsRoot/"particles.d"/("10-"+kind+".json");
    textFile(file,"{\"format\":"+std::string(kind=="format" ? "2" : "1")+
             R"(,"effects":[{"name":"OWN_ROLLED_BACK","base":"OWN_PREVIOUS","set":{}},)"+entry+"]}");
    textFile(errorsRoot/"particles.d/20-valid.json",R"({"format":1,"effects":[{"name":"OWN_AFTER_ERROR","base":"OWN_PREVIOUS","set":{}}]})");
    const auto checked=ParticleContent::load(*catalog,errorsRoot);
    require(checked.errors.size()==1 && checked.errors.front().find(file.string())!=std::string::npos,
            kind+": error identifies the rejected particle file");
    require(checked.effects.size()==2 && checked.effects.count("OWN_PREVIOUS")==1 &&
            checked.effects.count("OWN_AFTER_ERROR")==1 && checked.effects.count("OWN_ROLLED_BACK")==0,
            kind+": rejected file is atomic and subsequent files still load");
    if(kind=="unknown-field")
      require(checked.errors.front().find("unknownField")!=std::string::npos &&
              subprocess({GOTHIC_CONTENT_CONVERT,"check-particles",baseRoot.string(),errorsRoot.string()})!=0,
              "converter CLI names and rejects an unknown particle field");
    }
  }

void runtimeParticles(Gothic& gothic, const Fixture& f, const fs::path& baseRoot) {
  const auto* original=gothic.loadParticleFx("FIRE_SMOKE");
  const auto* copy=gothic.loadParticleFx("own_test_copy.pfx");
  const auto* custom=gothic.loadParticleFx("own_test_smoke.PfX");
  require(original && copy && custom,"Gothic resolves base and custom names case-insensitively with suffix");
  require(custom==gothic.loadParticleFx("OWN_TEST_SMOKE"),"custom aliases reuse one cached ParticleFx");
  particleSettings(*copy,*original);
  const auto catalog=ParticleContent::openStockCatalog(baseRoot);
  require(catalog.has_value(),"runtime particle fixture requires the prepared stock catalog");
  const auto definitions=ParticleContent::load(*catalog,f.content);
  ParticleFx expected(*definitions.effects.at("OWN_TEST_SMOKE"),"expected");
  particleSettings(*custom,expected);
  require(custom->visTexColorStart==Tempest::Vec3(80,80,80) && custom->visAlphaStart==200.f/255.f &&
          custom->lspPartAvg==12000 && custom->ppsIsSmooth,"custom settings reach the derived native effect");
  {
  // a looped emitter with a fractional key period (3 keys at 7/s = 3000/7 ms) keeps the beat of its
  // light and its object's animation: keySpan counts the phase in exact key ticks, not in the ceil of
  // the period in ms, which drifts each cycle and loses the beat over an hour (issue #1701)
  auto frac=*definitions.effects.at("OWN_TEST_SMOKE");
  frac.pps_scale_keys_s="0.25 0.5 1"; frac.pps_fps=7.f; frac.pps_is_looping=1; frac.pps_is_smooth=0;
  const ParticleFx pulse(frac,"fractional pulse");
  require(pulse.ppsScaleKeys.size()==3 && pulse.ppsFPS==7.f && pulse.ppsIsLooping && pulse.prefferedTime==429,
          "a fractional period is 3 keys at 7/s, its ceil in ms 429");
  const auto key=[](uint64_t t) { return size_t(uint64_t(7.f*float(t))/1000)%3; };
  const auto beats=[&](uint64_t now,uint64_t dt) {
    const auto span=pulse.keySpan(true,0,now,dt,0);
    const uint64_t to=now, from=now>dt ? now-dt : 0;
    return key(span.first)==key(from) && key(span.second)==key(to);
    };
  // an hour of the world's clock: 3'600'000 ms is 8400 whole cycles of 3 keys, the phase is 0 again
  const uint64_t hour=3'600'000;
  const auto beat=pulse.keySpan(true,0,hour,16,0);
  require(beats(hour,16) && key(beat.second)==key(hour) && key(hour)==0,
          "after an hour a fractional pulse is on the same key as ppsScale at the exact time, not drifted");
  require(beats(100'050,16) && beats(12'345,16) && beats(999'999,16),
          "a fractional pulse keeps the key of its absolute time within a cycle too");
  require(pulse.keySpan(true,0,10,16,0)==std::pair<uint64_t,uint64_t>(0,10),
          "born within the step: a fractional pulse counts its keys from 0");
  require(pulse.keySpan(false,0,hour,16,40)==std::pair<uint64_t,uint64_t>(40,56),
          "a burst counts its keys from its block, not from its birth");
  }
  const auto* chain=gothic.loadParticleFx("OWN_TEST_NEXT");
  require(chain && chain->velAvg==0.23f && chain->lspPartAvg==12000 &&
          chain->visTexColorStart==custom->visTexColorStart,"runtime resolves chains across particle files");
  const auto* flip=gothic.loadParticleFx("OWN_TEST_FLIP_CHILD");
  require(flip && flip->flipCols==8 && flip->flipRows==4 && flip->flipFrames==30 && flip->flipFps==24.f &&
          flip->visYawAlign && flip->flipSteady && flip->velAvg==0.1f,"an inherited flipbook reaches the native effect, upright cards");
  require(custom->flipFrames==0 && !custom->visYawAlign && !custom->flipSteady,"effects without a flipbook keep the sprite");
  const auto* sparks=gothic.loadParticleFx("OWN_TEST_SPARKS_CHILD");
  const auto* soft=gothic.loadParticleFx("OWN_TEST_SOFT");
  require(sparks && std::abs(sparks->motion.curlStrength-1.5e-4f)<1e-9f && std::abs(sparks->motion.curlWave-0.04f*6.2831853f)<1e-6f &&
          std::abs(sparks->motion.curlDrift-0.03f)<1e-7f && std::abs(sparks->motion.drag-3e-3f)<1e-8f &&
          std::abs(sparks->stretchMs-25.f)<1e-4f && sparks->minPixels==1.5f && sparks->softDepth==35.f &&
          soft && soft->softDepth==120.f &&
          sparks->hdrFrom==1.f && sparks->hdrTo==9.f && sparks->hdrEdge==0.25f &&
          sparks->visOrientation==ParticleFx::Orientation::Velocity,"own motion, softDepth and hdr reach the native effect in cm and ms");
  {
  const auto* lean=gothic.loadParticleFx("OWN_TEST_LEAN");
  const auto* tail=gothic.loadParticleFx("OWN_TEST_TAIL");
  require(lean && std::abs(lean->leanRise-0.18f)<1e-5f && std::abs(lean->leanMaxTan-1.f)<1e-4f &&
          std::abs(lean->leanResponseMs-120.f)<1e-3f && tail && tail->inherit==0.75f && tail->leanRise==0 &&
          lean->wind==0.5f && tail->wind==1.f && tail->plumeCm==42.f && std::abs(tail->plumeRise-0.22f)<1e-5f && tail->plumeWind==0.5f &&
          lean->plumeCm==0,
          "lean and inherit reach the particle declaration in engine units");
  require(tail->lightAt==Tempest::Vec3(-8,77,1) && tail->lightLoop &&
          tail->lightColors==std::vector<Tempest::Vec3>({{255,120,40},{255,200,120}}) && lean->lightColors.empty(),
          "light at, loop and colors reach the particle declaration");
  require(tail->node=="BIP01 FPLACE" && lean->node.empty(),"node reaches the particle declaration");
  }
  {
  const auto* replaced=gothic.loadParticleFx("FIRE_SPARKS");
  const auto* puff=gothic.loadParticleFx("OWN_TEST_PUFF");
  require(replaced && puff && replaced->ppsValue==7.f && replaced->with.size()==2 && replaced->with[0]==puff &&
          puff->flipOnce && puff->with.empty() && !replaced->flipOnce,
          "an own effect replaces the game's by name and brings its effects along");
  const auto* drop=gothic.loadParticleFx("OWN_TEST_DROP");
  require(drop && drop->land==puff && replaced->land==nullptr && puff->land==nullptr,
          "a landing effect reaches the native effect");
  }
  const auto* haze=gothic.loadParticleFx("OWN_TEST_HAZE");
  require(haze && haze->hazeShift==3.f && haze->hazeCell==5.f && haze->visMaterial.alpha==Material::Ghost,
          "a haze reaches the native effect as a ghost material");
  require(custom->hazeShift==0 && custom->visMaterial.alpha!=Material::Ghost,"effects without a haze keep their material");
  require(!custom->motion.active() && custom->stretchMs==0 && custom->minPixels==0 && custom->softDepth==0 && custom->hdrTo==0 &&
          custom->hdrEdge==1.f && !original->motion.active() && original->softDepth==0,"base effects and effects without own motion keep the native path");
  {
    require(definitions.effects.contains("PEE"),"the PEE overlay loads from prepared data");
    const auto raw=catalog->materialize("PEE");
    require(raw!=nullptr,"stock PEE is available as a raw definition");
    const ParticleFx baseline(*raw,"expected raw PEE");
    const auto* replaced=gothic.loadParticleFx("PEE");
    const auto* aimed=gothic.loadParticleFx("PFX_GAI_PEE");
    require(replaced && replaced->flyGravity==Tempest::Vec3(0,-1,0),"the PEE overlay reaches ordinary PEE lookups");
    require(aimed && aimed->flyGravity==baseline.flyGravity && aimed->flyGravity!=replaced->flyGravity &&
            aimed->ppsValue==PeeStream::pps && aimed->velAvg==PeeStream::vel,
            "the aimed stream derives its gravity from raw PEE and retains the native aim and emission overrides");
    }
  }

void runtimeVisualKeys(Gothic& gothic) {
  const auto* firebolt=gothic.loadVisualFx("spellfx_firebolt");
  require(firebolt && firebolt->key(SpellFxKey::Open) && firebolt->key(SpellFxKey::Init) &&
          firebolt->key(SpellFxKey::Collide) && !firebolt->key(SpellFxKey::Invest),
          "Firebolt resolves its fixed phases case-insensitively");
  const auto* cast=firebolt->key(SpellFxKey::Cast);
  const auto* castParticle=gothic.loadParticleFx("mfx_firebolt_cast");
  require(cast && castParticle && cast->visName==castParticle && firebolt->emFXCollStat && firebolt->emFXCollDyn,
          "Firebolt resolves the cast particle and linked collision effects");

  const auto* fireball=gothic.loadVisualFx("SPELLFX_CHARGEFIREBALL");
  require(fireball!=nullptr,"Charge Fireball is available");
  for(int32_t level=1; level<=4; ++level)
    require(fireball->key(SpellFxKey::Invest,level)!=nullptr,"Charge Fireball resolves invest level "+std::to_string(level));
  require(fireball->key(SpellFxKey::Invest,5)==nullptr,"Charge Fireball stops at the first missing invest level");

  const auto* transform=gothic.loadVisualFx("SPELLFX_TRANSFORM");
  require(transform && transform->key(SpellFxKey::Invest,0)==nullptr && transform->key(SpellFxKey::Invest,1)!=nullptr,
          "Transform ignores the stock _KEY_INVEST_0 record and uses numbered keys from one");
  }


// Own curl and drag (pfxmotion.h): the mean path of a cloud of sparks does not depend on the frame rate from 15 to
// 144 fps by more than 5 % of its length; the cost of 2000 particles a frame at 60 fps goes to the log
void particleMotion() {
  PfxMotion::Params p;
  p.curlStrength=1.5e-4f;                  // 1.5 m/s^2
  p.curlWave=4.f*6.2831853f/100.f;         // 4 periods a metre
  p.curlDrift=0.03f;                       // 0.3 m/s
  p.drag=2e-3f;                            // 2 /s
  const Tempest::Vec3 gravity(0,-1e-4f,0); // 1 m/s^2
  const Tempest::Vec3 origin(420,94,-3086);
  struct Particle { Tempest::Vec3 pos, vel; };
  auto start=[](size_t n) {
    std::vector<Particle> ps(n);
    uint32_t r=1;
    auto rnd=[&] { r=r*1664525u+1013904223u; return float(r>>8)/float(1u<<24)*2.f-1.f; };
    for(auto& q:ps) {
      q.pos=Tempest::Vec3(rnd()*5,rnd()*5,rnd()*5);
      q.vel=Tempest::Vec3(rnd()*0.05f,0.15f+rnd()*0.05f,rnd()*0.05f); // 1.5 m/s up
      }
    return ps;
    };
  auto run=[&](double fps, uint64_t until, size_t n) {
    auto ps=start(n);
    uint64_t last=0;
    for(int frame=1; last<until; ++frame) {
      const uint64_t now=std::min(until,uint64_t(double(frame)*1000.0/fps));
      for(auto& q:ps) PfxMotion::step(p,gravity,q.pos,q.vel,origin,float(last),float(now-last));
      last=now;
      }
    return ps;
    };
  auto mean=[](const std::vector<Particle>& ps) {
    Tempest::Vec3 m;
    for(auto& q:ps) m+=q.pos;
    return m/float(ps.size());
    };
  const auto m0=mean(start(500));
  for(uint64_t until:{300u,600u,1000u}) {
    const auto reference=mean(run(1000,until,500));
    for(double fps:{15.0,30.0,60.0,144.0}) {
      const auto m=mean(run(fps,until,500));
      const float error=(m-reference).length()/(reference-m0).length();
      require(error<0.05f,"curl and drag: the mean path at "+std::to_string(int(fps))+" fps, "+std::to_string(until)+
              " ms differs from 1 ms steps by "+std::to_string(error*100.f)+" %");
      }
    }
  {
  // wind: a particle with drag ends at the wind's velocity and is carried by it; without wind nothing changes
  PfxMotion::Params still;
  still.drag=0.002f;
  const Tempest::Vec3 wind(0.1f,0,0.2f);
  Tempest::Vec3 pos, vel(0,0.1f,0), pos0, vel0(0,0.1f,0);
  for(int i=0;i<300;++i) {
    PfxMotion::step(still,Tempest::Vec3(),pos,vel,Tempest::Vec3(),float(i*17),17.f,wind);
    PfxMotion::step(still,Tempest::Vec3(),pos0,vel0,Tempest::Vec3(),float(i*17),17.f);
    }
  const Tempest::Vec3 lag=wind*(1.f/still.drag);  // the way lost while the particle takes the wind's speed
  require((vel-wind).length()<1e-3f && (pos-(wind*5100.f-lag+pos0)).length()<1.f && std::abs(pos0.x)<1e-4f,
          "wind carries a particle with drag: it takes the wind's velocity");
  }
  p.drag=0;
  require((run(15,1000,1)[0].pos-run(1000,1000,1)[0].pos).length()<
          0.05f*(run(1000,1000,1)[0].pos-start(1)[0].pos).length(),"curl without drag keeps the path at 15 fps");
  // a divergence-free field: the flux through a small cube is zero
  const float h=0.5f;
  const Tempest::Vec3 c(37,-12,105);
  const float flux=(PfxMotion::curl(p,c+Tempest::Vec3(h,0,0),0).x-PfxMotion::curl(p,c-Tempest::Vec3(h,0,0),0).x)+
                   (PfxMotion::curl(p,c+Tempest::Vec3(0,h,0),0).y-PfxMotion::curl(p,c-Tempest::Vec3(0,h,0),0).y)+
                   (PfxMotion::curl(p,c+Tempest::Vec3(0,0,h),0).z-PfxMotion::curl(p,c-Tempest::Vec3(0,0,h),0).z);
  require(std::abs(flux)<1e-3f*p.curlStrength,"the curl field is divergence-free");

  p.drag=2e-3f;
  auto ps=start(2000);
  double best=1e9;
  for(int round=0;round<20;++round) {
    const auto t0=std::chrono::steady_clock::now();
    for(auto& q:ps) PfxMotion::step(p,gravity,q.pos,q.vel,origin,float(round*17),17.f);
    best=std::min(best,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count());
    }
  std::cout << "{\"test\":\"pfx_motion\",\"particles\":2000,\"frame_ms\":17,\"cpu_ms\":" << best << "}\n";

  // the flame's signal drives a lamp: its brightness is the emitter's signal at the same world tick, without the
  // light's own time offset, and its position trembles within jitter_cm
  PfxMotion::Flicker flicker{6.f,12.f,0.2f,7u};
  LightSource light;
  light.setColor(Tempest::Vec3(1.f,0.5f,0.2f));
  light.setPosition(Tempest::Vec3(10,20,30));
  light.setTimeOffset(1234);
  light.setFlicker(flicker,2.f);
  require(light.isDynamic(),"a flickering light animates");
  float lo=2, hi=0;
  for(uint64_t t=0;t<5000;t+=7) {
    light.update(t);
    const float s=PfxMotion::flicker(flicker,t);
    lo=std::min(lo,s); hi=std::max(hi,s);
    require(light.currentColor()==Tempest::Vec3(1.f,0.5f,0.2f)*s,"the light's brightness is the flame's signal");
    const auto d=light.currentPosition()-Tempest::Vec3(10,20,30);
    require(std::abs(d.x)<=2.f && std::abs(d.y)<=2.f && std::abs(d.z)<=2.f,"the light trembles within jitter_cm");
    }
  require(lo>=0.8f && hi<=1.2f && hi-lo>0.2f,"the signal swings within 1 +- amount");
  // the trembling's own frequency ("sway_hz"): at 1.5 Hz the light moves several times less in a frame than at the
  // signal's 12 Hz, and stays within jitter_cm
  const auto step=[&](float swayHz) {
    light.setFlicker(flicker,2.f,swayHz);
    double sum=0; Tempest::Vec3 last;
    for(uint64_t t=0;t<5000;t+=17) {
      light.update(t);
      const auto d=light.currentPosition()-Tempest::Vec3(10,20,30);
      require(std::abs(d.x)<=2.f && std::abs(d.y)<=2.f && std::abs(d.z)<=2.f,"the light sways within jitter_cm");
      if(t>0) sum+=(light.currentPosition()-last).length();
      last=light.currentPosition();
      }
    return sum;
    };
  const double fast=step(0.f), slow=step(1.5f);
  require(slow>0 && slow*4<fast,"sway_hz slows the light's trembling");

  // the colour keys of an own effect's light (particles.d "light" colors), 100 ms a key: played once they hold the
  // last colour past it, with "loop" they go round and blend
  LightSource keyed;
  keyed.setColor(std::vector<Tempest::Vec3>{{1,0,0},{0,1,0},{0,0,1}},10.f,true);
  keyed.setKeysOnce(true);
  keyed.update(450);
  require((keyed.currentColor()-Tempest::Vec3(0,0,1)).length()<1e-5f,"colour keys played once hold the last one");
  keyed.setKeysOnce(false);
  keyed.update(450);
  require((keyed.currentColor()-Tempest::Vec3(0,0.5f,0.5f)).length()<1e-5f,"looped colour keys go round");
  }

// A layer emitter's flame signal ("flicker") and the light that takes it ("flicker_from", "jitter_cm")
void flameLayer(const Fixture& f, const fs::path& baseRoot) {
  const auto file=f.root/"flame/00-flame.json";
  const std::string flame=R"({"key":"flame","kind":"emitter","pfx":"own_test_sparks","position":[420,94,-3086],"yaw_deg":0,)"
                          R"("flicker":{"pulse_hz":6,"jitter_hz":12,"amount":0.2,"seed":7}})";
  textFile(file,"{\"format\":1,\"add\":["+flame+R"(,{"key":"flame-light","kind":"light","position":[420,110,-3070],"yaw_deg":0,)"
                R"("range":400,"color":[255,150,60],"flicker_from":"flame","jitter_cm":2}]})");
  WorldData::AttachmentGroup tree;
  const auto checked=VobLayer::readGroup(tree,baseRoot,file,ParticleContent::nameChecker(),f.content);
  require(checked.errors.empty() && tree.nodes.size()==2,"an emitter with flicker and a light with flicker_from are accepted");
  const auto& emitterSignal=tree.nodes[0].lamp.flicker;
  const auto& lightSignal=tree.nodes[1].lamp.flicker;
  require(emitterSignal.pulseHz==6.f && emitterSignal.jitterHz==12.f &&
          emitterSignal.amount==0.2f && emitterSignal.seed==7 && lightSignal.seed==7 && lightSignal.amount==0.2f &&
          tree.nodes[1].lamp.jitterCm==2.f,"the light takes its emitter's signal and its own trembling");
  require(tree.nodes[0].lamp.jitterCm==0.f,"an emitter does not tremble its own light");
  const std::vector<std::pair<std::string,std::string>> bad={
    {"amount",R"({"key":"flame","kind":"emitter","pfx":"FIRE_SMOKE","position":[0,0,0],"yaw_deg":0,"flicker":{"pulse_hz":6,"jitter_hz":12,"amount":0,"seed":7}})"},
    {"field",R"({"key":"flame","kind":"emitter","pfx":"FIRE_SMOKE","position":[0,0,0],"yaw_deg":0,"flicker":{"pulse_hz":6,"jitter_hz":12,"amount":0.2,"seed":7,"phase":1}})"},
    {"quiet",R"({"key":"flame","kind":"emitter","pfx":"FIRE_SMOKE","position":[0,0,0],"yaw_deg":0})"}
    };
  for(const auto& [reason,entry]:bad) {
    textFile(file,"{\"format\":1,\"add\":["+entry+R"(,{"key":"flame-light","kind":"light","position":[0,0,0],"yaw_deg":0,)"
                  R"("range":400,"color":[255,150,60],"flicker_from":"flame"}]})");
    WorldData::AttachmentGroup rejected;
    const auto result=VobLayer::readGroup(rejected,baseRoot,file,ParticleContent::nameChecker(),f.content);
    require(!result.errors.empty() && rejected.nodes.empty(),"flicker "+reason+": the file is rejected");
    }
  // a tree entry up the world's vertical from its place in the slot ("up_cm"): the fire of a torch in a hand
  textFile(file,R"({"format":1,"add":[{"key":"up","kind":"emitter","pfx":"FIRE_SMOKE","position":[-40,0,3],"yaw_deg":0,"up_cm":18},)"
                R"({"key":"flat","kind":"emitter","pfx":"FIRE_SMOKE","position":[0,0,0],"yaw_deg":0}]})");
  WorldData::AttachmentGroup lifted;
  require(VobLayer::readGroup(lifted,baseRoot,file,ParticleContent::nameChecker(),f.content).errors.empty() && lifted.nodes.size()==2 &&
          lifted.nodes[0].up==18.f && lifted.nodes[1].up==0.f,"a tree entry keeps its up_cm");
  textFile(file,R"({"format":1,"add":[{"key":"up","kind":"emitter","pfx":"FIRE_SMOKE","position":[0,0,0],"yaw_deg":0,"up_cm":201}]})");
  WorldData::AttachmentGroup tooFar;
  require(!VobLayer::readGroup(tooFar,baseRoot,file,ParticleContent::nameChecker(),f.content).errors.empty() && tooFar.nodes.empty(),
          "up_cm over 200 is rejected");
  fs::remove_all(file.parent_path());

  // a base lamp edited in place takes the signal as well: its own colour and range keys go
  const auto lampLayers=f.content/"worlds/LAMPTEST/vobs.d";
  textFile(lampLayers/"00-flame.json","{\"format\":1,\"add\":["+flame+"]}");
  textFile(lampLayers/"10-lamp.json",R"({"format":1,"light":[{"key":"TEST.ZEN/base_gothic/950","color":[230,84,15],"flicker_from":"flame","jitter_cm":1.5}]})");
  auto data=lampWorld();
  const auto relit=VobLayer::apply(data,baseRoot/"worlds/LAMPTEST",f.content/"worlds/LAMPTEST",ParticleContent::nameChecker());
  const auto* lamp=dynamic_cast<const VobLayer::BaseLight*>(find(data,950));
  float lampJitter=-1;
  const auto* lampSignal=lamp!=nullptr ? VobLayer::flicker(*lamp,&lampJitter) : nullptr;
  require(relit.errors.empty() && relit.added==1 && relit.lit==1 && lampSignal!=nullptr && lampSignal->seed==7 &&
          lampSignal->pulseHz==6.f && lampSignal->amount==0.2f && lampJitter==1.5f,
          "a base lamp takes the signal of an emitter an earlier file added");
  require(lamp->lamp->color==asset::Color(230,84,15,255) && lamp->lamp->color_animation_list.empty() &&
          lamp->lamp->range_animation_scale.empty() && lamp->lamp->range==400 && !VobLayer::isAdded(*lamp),
          "the signal replaces the base lamp's colour and range keys");
  fs::remove_all(f.content/"worlds/LAMPTEST");
  }

void runtimeMesh(const Fixture& f) {
  setenv("OPENGOTHIC_CONTENT",f.content.c_str(),1);
  setenv("OPENGOTHIC_CENSUS","",1);
  const auto game=f.root.string();
  const char* args[]={"gothic-vob-layer-test","-g",game.c_str()};
  CommandLine commandLine(3,args);
  Resources resources;
  const auto* proto=Resources::loadMesh("VOB_LAYER_TEST_CUBE.3DS");
  require(proto!=nullptr && !proto->attach.empty() && proto->attach[0].shape!=nullptr,"own visual without a base counterpart loads through meshes.json and builds collision geometry");
  require(Resources::meshReplacementLoaded("VOB_LAYER_TEST_CUBE.3DS"),"own mesh must be loaded from content");
  }
}

struct WorldDataContract {
  static FirePlace& lampFire(World& world) {
    for(auto& obj:world.wobj().placedObjects)
      if(auto* fire=dynamic_cast<FirePlace*>(obj.get())) return *fire;
    throw std::runtime_error("missing stock lamp hearth");
    }

  static void stockGroups(World& world) {
    using Stream=WorldEntities::ComponentStream;
    using Kind=WorldEntities::Kind;
    require(world.componentStream!=nullptr,"headless world needs a queue without an audio owner");
    auto& queue=*world.componentStream;
    auto pump=[&]{ queue.pump({0,0,Stream::Time::max()}); };
    pump();
    const auto count=world.attachments.size();
    const auto sources=world.wsound->sourceSnapshot();
    const auto listener=world.wsound->plPos;
    const auto origin=Tempest::Matrix4x4::mkIdentity();
    {
    AttachmentGroup lamp(world,"FIRETREE_LAMP.ZEN",false);
    lamp.setObjMatrix(origin);
    require(lamp.nodes.size()==2 && lamp.definition->nodes[0].sprite && lamp.definition->nodes[1].light &&
            std::abs(lamp.nodes[1].position().y+84.918f)<.01f,"stock lamp keeps light offset below the flame");
    AttachmentGroup torch(world,"ITLSTORCHBURNING.ZEN",false);
    torch.setObjMatrix(origin);
    require(!torch.nodes[1].particles,"torch was published before the frame boundary");
    pump();
    require(torch.nodes.size()==3 && !torch.definition->nodes[0].mesh.empty() &&
            torch.nodes[1].particles && torch.definition->nodes[2].light &&
            torch.nodes[1].position()==torch.nodes[2].position(),"torch shares the wick between fire and light");
    if(auto* chunks=world.chunkResidency()) {
      if(!chunks->viewKnown())
        chunks->update({0,0,0},{0,0,0},20000.f);
      auto nearby=origin;
      nearby.translate(chunks->viewHero());
      torch.setObjMatrix(nearby);
      torch.tick();
      pump();
      require(torch.nodes[0].model && torch.nodes[2].light,"loaded torch owns its model and light");
      auto far=nearby;
      far.translate(1000000,0,0);
      torch.setObjMatrix(far);
      torch.tick();
      pump();
      require(!torch.nodes[0].model && !torch.nodes[2].light && torch.nodes[1].particles,
              "unloading the chunk releases model and light independently of the particle viewer");
      torch.setObjMatrix(nearby);
      torch.tick();
      pump();
      require(torch.nodes[0].model && torch.nodes[2].light,"torch model and light resume on return");
      }
    AttachmentGroup hearth(world,"FIRETREE_MEDIUM.ZEN",false);
    world.wsound->plPos={0,0,0};
    hearth.setObjMatrix(origin);
    pump();
    require(hearth.nodes.size()==4 && hearth.nodes[0].hasFire && !hearth.nodes[1].voice.isEmpty() &&
            hearth.nodes[2].particles && hearth.nodes[3].particles,"hearth owns a voice and two emitters");
    auto moved=origin;
    moved.set(3,0,150);
    hearth.setObjMatrix(moved);
    hearth.tick();
    pump();
    require(std::abs(hearth.nodes[1].voice.position().x-150.f)<.01f,"voice follows the socket");
    world.wsound->plPos={5000,0,0};
    hearth.tick();
    pump();
    require(hearth.nodes[1].voice.isEmpty() && hearth.nodes[2].particles,"leaving earshot only releases audio");
    world.setHeadlessViewer({5000,0,0});
    hearth.tick();
    pump();
    require(!hearth.nodes[2].particles && !hearth.nodes[3].particles,"distant emitters released");
    world.hasHeadlessViewer=false;
    world.wsound->plPos={0,0,0};
    hearth.tick();
    pump();
    require(!hearth.nodes[1].voice.isEmpty() && hearth.nodes[2].particles && hearth.nodes[3].particles,
            "hearth resumes each component on return");
    world.wsound->plPos={5000,0,0};
    hearth.tick();
    world.wsound->plPos={0,0,0};
    hearth.tick();
    require(!queue.stats().pending && !hearth.nodes[1].voice.isEmpty(),"return did not cancel voice eviction");
    world.setHeadlessViewer({5000,0,0});
    hearth.tick();
    require(queue.stats().pending>=2,"missing deferred particle evictions");
    world.hasHeadlessViewer=false;
    }
    const auto stats=queue.stats();
    require(!stats.pending && stats.kinds[size_t(Kind::Particle)].cancelled>=2 &&
            stats.kinds[size_t(Kind::Model)].published && stats.kinds[size_t(Kind::Light)].published &&
            stats.kinds[size_t(Kind::Sound)].published,"attachment teardown left work or bypassed the queue");
    pump();
    world.wsound->plPos=listener;
    require(world.attachments.size()==count && world.wsound->sourceSnapshot()==sources,
            "destroying all groups leaves no attached instances or persistent audio sources");
    }

  static void vobTrees(const Fixture& fixture, Resources& resources, World& world) {
    const auto baseRoot=Resources::baseDir();
    const auto file=fixture.content/"vobtrees.d/fIrEtReE_lAmP.json";
    WorldData::ZenFile base;
    require(Resources::loadBaseZen("FIRETREE_LAMP.ZEN","attachments",base) && base.group.nodes.size()==2,
            "real base contains the lamp fire group");
    const auto fallback=[&](const std::string& context) {
      auto actual=base;
      auto group=loadAttachments("FIRETREE_LAMP.ZEN");
      require(group && !group->slotLocal,context+": stock attachments available");
      actual.group=*group;
      require(WorldData::compareZen(base,actual).empty(),context+": every base attachment field is preserved");
      return group;
      };
    const auto missing=fallback("missing layer");
    require(loadAttachments("FIRETREE_LAMP.ZEN")==missing,"base group is cached");
    stockGroups(world);
    const auto valid="{\"format\":1,\"add\":["+emitter("own-flame","own_test_smoke.pfx")+","+
                     emitter("base-flame","Fire_Medium.PfX")+","+mesh("slot-mesh","VOB_LAYER_TEST_CUBE")+
                     R"(,{"key":"slot-light","kind":"light","position":[1,2,3],"rotation":[[0,0,1],[0,1,0],[-1,0,0]],"range":450,"color":[255,128,0],"color_ani":[[255,128,0],[200,90,10]],"range_ani":[1,0.85],"ani_fps":12},)"
                     R"({"key":"fire-loop","kind":"sound","position":[0,0,0],"yaw_deg":0,"clip":"FIRE_MEDIUM","radius":600}]})";
    textFile(file,valid);
    WorldData::AttachmentGroup checkedTree;
    const auto checked=VobLayer::readGroup(checkedTree,baseRoot,file,ParticleContent::nameChecker(),fixture.content);
    require(checked.errors.empty() && checked.added==5 && checkedTree.nodes.size()==5,
            "offline tree validation accepts the shared emitter, mesh and light entries");
    require(subprocess({GOTHIC_CONTENT_CONVERT,"check-vob-tree",baseRoot.string(),file.string(),fixture.content.string()})==0,
            "converter CLI accepts a valid tree with own and base PFX names");
    resources.attachmentCache.clear();
    const auto tree=loadAttachments("firetree_lamp.ZeN");
    require(tree && tree->slotLocal && tree->nodes.size()==5 && tree->nodes[4].sound && tree->nodes[4].sound->clip=="FIRE_MEDIUM" &&
            tree->nodes[0].particle=="OWN_TEST_SMOKE.PFX" &&
            tree->nodes[1].particle=="FIRE_MEDIUM.PFX" && tree->nodes[2].mesh=="VOB_LAYER_TEST_CUBE.3DS",
            "a case-insensitive bundle name loads the complete own tree with canonical resource names");
    const auto& flame=tree->nodes[0].pose;
    require(flame.position.x==100 && flame.position.y==200 && flame.position.z==300 &&
            std::abs(flame.rotation[0][0])<.0001f && std::abs(std::abs(flame.rotation[0][2])-1.f)<.0001f,
            "tree emitter preserves its slot-local centimetres and yaw");
    const auto& light=tree->nodes[3].light;
    const auto& pose=tree->nodes[3].pose;
    require(light && light->range==450 && light->color.r==255 && light->color.g==128 && light->color.b==0 &&
            pose.position.x==1 && pose.position.y==2 && pose.position.z==3 &&
            pose.rotation[2][0]==1 && pose.rotation[0][2]==-1,
            "tree light preserves its range, color and slot-local position and rotation");
    require(light->color_animation_list.size()==2 && light->color_animation_list[1].r==200 &&
            light->color_animation_list[1].g==90 && light->color_animation_list[1].b==10 &&
            light->color_animation_fps==12 && light->range_animation_scale.size()==2 &&
            light->range_animation_scale[1]==0.85f && light->range_animation_fps==12,
            "tree light preserves color and range animation keys and fps");
    {
      AttachmentGroup bundle(world,"FIRETREE_LAMP.ZEN",false);
      require(bundle.nodes.size()==5,"the layer creates every attachment");
      bundle.setObjMatrix(Tempest::Matrix4x4(0,0,1,1000, 0,1,0,2000, -1,0,0,3000, 0,0,0,1));
      require(bundle.nodes[0].position()==Tempest::Vec3(1300,2200,2900) &&
              bundle.nodes[3].position()==Tempest::Vec3(1003,2002,2999) &&
              std::abs(bundle.nodes[0].transform.at(0,0)+1)<.0001f &&
              std::abs(bundle.nodes[3].transform.at(2,2)+1)<.0001f,
              "runtime slot rotation and translation compose with authored root transforms");
      bundle.setObjMatrix(Tempest::Matrix4x4(1,0,0,-10, 0,1,0,-20, 0,0,1,-30, 0,0,0,1));
      require(bundle.nodes[0].position()==Tempest::Vec3(90,180,270) &&
              bundle.nodes[3].position()==Tempest::Vec3(-9,-18,-27) &&
              std::abs(bundle.nodes[0].transform.at(2,0)-1)<.0001f &&
              bundle.nodes[3].transform.at(0,2)==-1,
              "updating the slot reuses authored transforms without accumulating the previous slot");
      }
    fs::remove(file);
    require(loadAttachments("firetree_lamp.ZeN")==tree,"own bundle is cached after its file disappears");
    textFile(file,valid);
    for(const char* flag:{"OPENGOTHIC_VOB_LAYERS","OPENGOTHIC_CONTENT"}) {
      setenv(flag,std::string_view(flag)=="OPENGOTHIC_CONTENT" ? "" : "0",1);
      resources.attachmentCache.clear();
      fallback(flag);
      if(std::string_view(flag)=="OPENGOTHIC_CONTENT") setenv(flag,fixture.content.c_str(),1);
      else unsetenv(flag);
      }
    const std::vector<std::pair<std::string,std::string>> bad={
      {"kind",R"({"format":1,"add":[{"key":"unknown","kind":"npc"}]})"},
      {"remove",R"({"format":1,"add":[],"remove":[]})"},
      {"NO_SUCH_PFX","{\"format\":1,\"add\":["+emitter("valid-first","FIRE_SMOKE")+","+
                        emitter("unknown","NO_SUCH_PFX")+"]}"},
      {"format",R"({"format":2,"add":[]})"}
      };
    for(const auto& [reason,json]:bad) {
      textFile(file,json);
      resources.attachmentCache.clear();
      checkedTree={};
      const auto rejected=VobLayer::readGroup(checkedTree,baseRoot,file,ParticleContent::nameChecker(),fixture.content);
      require(!rejected.errors.empty() && checkedTree.nodes.empty() &&
              rejected.errors.front().find(file.string())!=std::string::npos &&
              rejected.errors.front().find(reason)!=std::string::npos,
              reason+": offline tree validation rejects the complete file with its name and reason");
      if(reason=="NO_SUCH_PFX")
        require(subprocess({GOTHIC_CONTENT_CONVERT,"check-vob-tree",baseRoot.string(),file.string(),fixture.content.string()})!=0,
                "converter tree validation rejects an unknown PFX");
      size_t errors=0;
      std::string logged;
      Tempest::Log::setOutputCallback([&](Tempest::Log::Mode mode,const char* line) {
        if(mode==Tempest::Log::Error) { ++errors; logged=line; }
        });
      const auto rejectedTree=fallback(reason);
      require(loadAttachments("FIRETREE_LAMP.ZEN")==rejectedTree,reason+": rejected tree fallback is cached");
      Tempest::Log::setOutputCallback({});
      require(errors==1 && logged.find(file.string())!=std::string::npos && logged.find(reason)!=std::string::npos,
              reason+": one runtime error names the rejected tree file and reason");
      require(subprocess({GOTHIC_CONTENT_CONVERT,"check-vob-tree",baseRoot.string(),file.string(),fixture.content.string()})!=0,
              reason+": converter CLI rejects an invalid tree");
      }
    fs::remove(file);
    resources.attachmentCache.clear();
    }
  static void meshRegistry(const Fixture& fixture) {
    fixture.clearLayers();
    writeWorldChunks(asset::WorldMesh{},Fixture::original().source,fixture.world);
    const auto manifest=fixture.world/"world.json";
    std::ifstream input(manifest);
    std::string json{std::istreambuf_iterator<char>(input),std::istreambuf_iterator<char>()};
    require(!json.empty() && json.front()=='{',"synthetic world manifest");
    json.insert(1,"\"archives\":[],");
    textFile(manifest,json);
    const auto index=fixture.content/"meshes/meshes.json";
    std::ifstream meshes(index);
    const std::string originalIndex{std::istreambuf_iterator<char>(meshes),std::istreambuf_iterator<char>()};
    require(!originalIndex.empty(),"cube mesh registry fixture");
    textFile(index,"{}");
    const auto game=fixture.root.string();
    const char* args[]={"gothic-vob-layer-test","-g",game.c_str()};
    CommandLine commandLine(3,args);
    setenv("OPENGOTHIC_CENSUS","",1);
    const auto file=fixture.layers/"late-mesh.json";
    {
      Resources resources;
      resources.automaticBase.path=fixture.base;
      textFile(index,originalIndex);
      textFile(file,"{\"format\":1,\"add\":["+mesh("late-mesh","VOB_LAYER_TEST_CUBE")+"]}");
      require(VobLayer::check(fixture.world,file,ParticleContent::nameChecker(),fixture.content).errors.empty(),"offline checker sees the current on-disk mesh registry");
      size_t errors=0;
      Tempest::Log::setOutputCallback([&](Tempest::Log::Mode mode,const char* line) {
        if(mode==Tempest::Log::Error && std::string_view(line).find(file.filename().string())!=std::string::npos) ++errors;
        });
      WorldData::Data data;
      asset::WorldMesh worldMesh;
      loadWorld(data,worldMesh,"TEST.ZEN");
      Tempest::Log::setOutputCallback({});
      require(errors==1 && WorldData::compare(Fixture::original(),data).empty(),
              "running Resources rejects a late mesh entry atomically using its startup registry");
      }
    {
      Resources resources;
      resources.automaticBase.path=fixture.base;
      WorldData::Data data;
      asset::WorldMesh worldMesh;
      loadWorld(data,worldMesh,"TEST.ZEN");
      require(data.scene.size()==5 && data.scene.back()->name=="late-mesh" && VobLayer::isAdded(*data.scene.back()),
              "fresh Resources accepts the mesh entry and applies the layer");
      resources.baseFingerprint=std::string(64,'0');
      const auto originalFingerprint=Resources::wayHeightInputs("TEST.ZEN").contentFingerprint;
      require(!originalFingerprint.empty(),"height fingerprint is available for the fixture content");
      const auto particles=fixture.content/"particles.d/height-input.json";
      textFile(particles,R"({"format":1,"effects":[]})");
      const auto addedFingerprint=Resources::wayHeightInputs("TEST.ZEN").contentFingerprint;
      require(!addedFingerprint.empty() && addedFingerprint!=originalFingerprint,
              "adding a particle file invalidates the height fingerprint of an atomic mixed layer");
      textFile(particles,R"({"format":1,"effects":[]} )");
      const auto changedFingerprint=Resources::wayHeightInputs("TEST.ZEN").contentFingerprint;
      require(!changedFingerprint.empty() && changedFingerprint!=addedFingerprint,
              "editing a particle file invalidates the height fingerprint");
      fs::remove(particles);
      require(Resources::wayHeightInputs("TEST.ZEN").contentFingerprint==originalFingerprint,
              "removing the particle file restores the original height fingerprint");
      }
    }
  static const PlacedObject* runtimeObject(const World& world,uint32_t id) {
    for(const auto& obj:world.wobj().placedObjects)
      if(obj->handle()==id) return obj.get();
    return nullptr;
    }
  static Tempest::Vec3 effectPosition(const World& world,uint32_t id,bool isLight) {
    require(!runtimeObject(world,id),"component also has a runtime object");
    for(const auto& effect:world.wobj().scene->effects)
      if(effect.id==id) {
        require(isLight ? std::holds_alternative<LightGroup::Light>(effect.handle) :
                          std::holds_alternative<std::unique_ptr<PfxEmitter>>(effect.handle),
                "incorrect effect handle");
        const auto& m=effect.transform;
        return {m.at(3,0),m.at(3,1),m.at(3,2)};
        }
    throw std::runtime_error("missing scene effect "+std::to_string(id));
    }
  static size_t layerCount(const World& world) {
    size_t count=0;
    for(const auto& effect:world.wobj().scene->effects)
      if(effect.key.path.find("/layer/")!=std::string::npos) ++count;
    for(const auto& root:world.wobj().placedObjects) count+=root->layerObject ? 1u : 0u;
    return count;
    }
  static std::vector<uint8_t> save(World& world) {
    std::vector<uint8_t> bytes;
    Tempest::MemWriter writer(bytes);
    { Serialize output(writer); world.save(output); }
    return bytes;
    }
  static void load(World& world,const std::vector<uint8_t>& bytes) {
    Tempest::MemReader reader(bytes);
    Serialize input(reader);
    world.load(input);
    }
  static void saves(const Fixture& fixture) {
    const auto* gameDir=std::getenv("GOTHIC_DIR");
    require(gameDir && *gameDir,"save interchange needs prepared GOTHIC_DIR");
    const char* args[]={"gothic-vob-layer-test","-g",gameDir};
    CommandLine commandLine(3,args);
    setenv("OPENGOTHIC_FRACTURE","",1);
    setenv("OPENGOTHIC_TEXTURES","",1);
    setenv("OPENGOTHIC_PHYSICS_THREADS","0",1);
    Workers::setSerialExecution(true);
    const auto layer=fixture.content/"worlds/NEWWORLD/vobs.d/save-test.json";
    std::vector<uint8_t> baseline,layered;
    uint32_t removed=0,moved=0,lamp=0;
    Tempest::Vec3 originalPosition,lampPosition;
    bool foundLamp=false;
    // the base lamp the layer edits in place stands where the base has it, whichever save is loaded
    const auto lampInPlace=[&](const World& w) {
      return (effectPosition(w,lamp,true)-lampPosition).quadLength()<1.f;
      };
    std::string removedKey,movedKey,lampKey;
    size_t baseObjects=0;
    for(int phase=0;phase<4;++phase) {
      if(phase==2) setenv("OPENGOTHIC_VOB_LAYERS","0",1);
      if(phase==3) {
        fs::remove(layer);
        unsetenv("OPENGOTHIC_VOB_LAYERS");
        }
      if(phase==3) setenv("OPENGOTHIC_CONTENT","",1);
      Resources resources;
      Gothic gothic;
      if(phase==0) particleDefinitions(fixture,Resources::baseDir());
      if(phase==0) flameLayer(fixture,Resources::baseDir());
      gothic.isNpcInDialogFn=[](const Npc*) { return false; };
      gothic.setupGlobalScripts();
      if(phase==0) {
        runtimeParticles(gothic,fixture,Resources::baseDir());
        runtimeVisualKeys(gothic);
        }
      if(phase==2)
        require(gothic.loadParticleFx("OWN_TEST_SMOKE")!=nullptr,"disabling vob layers retains custom particle definitions");
      if(phase==3)
        require(gothic.loadParticleFx("OWN_TEST_SMOKE",true)==nullptr,"empty content exposes no custom particle names");
      GameMusic music;
      if(phase==0) {
        const auto data=WorldData::read(Resources::worldBaseDir("NEWWORLD.ZEN"));
        bool foundRemoved=false,foundMoved=false;
        std::set<uint32_t> parents;
        for(const auto& row:data.scene) parents.insert(row->parent);
        for(const auto& row:data.scene) {
          if(!foundLamp && row->role==WorldEntities::Role::Light) {
            lamp=row->handle; lampKey=row->placement.path;
            lampPosition={row->position.x,row->position.y,row->position.z}; foundLamp=true;
            }
          if(parents.contains(row->handle) || MovableVobs::classify(*row)) continue;
          if(!foundRemoved && row->role==WorldEntities::Role::Model && row->visible && row->visual) {
            removed=row->handle; removedKey=row->placement.path; foundRemoved=true;
            }
          if(!foundMoved && row->role==WorldEntities::Role::Effect) {
            moved=row->handle; movedKey=row->placement.path;
            originalPosition={row->position.x,row->position.y,row->position.z}; foundMoved=true;
            }
          }
        require(foundRemoved && foundMoved,"real base lacks a static model or effect leaf");
        require(foundLamp,"real base must contain a lamp");
        }
      gothic.setGame(std::make_unique<GameSession>("NEWWORLD.ZEN"));
      auto& world=*gothic.world();
      if(phase==0) {
        vobTrees(fixture,resources,world);
        auto& fixtureLamp=lampFire(world);
        fixtureLamp.setMobState(fixtureLamp.schemeName(),0);
        const auto unlit=world.attachments.size();
        for(int i=0;i<2;++i) {
          fixtureLamp.setMobState(fixtureLamp.schemeName(),1);
          require(fixtureLamp.stateId()==1 && world.attachments.size()==unlit+1,"lamp ignited once");
          fixtureLamp.setMobState(fixtureLamp.schemeName(),0);
          require(world.attachments.size()==unlit,"lamp removed all components on extinguish");
          }
        fixtureLamp.setMobState(fixtureLamp.schemeName(),1);
        baseObjects=world.wobj().placedObjects.size();
        baseline=save(world);
        require(!baseline.empty() && lampInPlace(world),"save without layer writes an archive");
        textFile(layer,"{\"format\":1,\"light\":[{\"key\":\""+lampKey+"\",\"color\":[230,84,15],\"near\":8}],"+
                 "\"remove\":[\""+removedKey+"\"],\"move\":[{\"key\":\""+movedKey+"\",\"position\":[111,222,333],\"yaw_deg\":0}],\"add\":["+
                 mesh("save-cube","VOB_LAYER_TEST_CUBE","mesh")+","+
                 emitter("save-smoke","own_test_smoke.pfx")+","+
                 emitter("save-fire","fire_medium")+","+
                 emitter("save-sparks","Fire_Sparks.PfX")+
                 R"(,{"key":"save-flies","kind":"emitter","pfx":"FLIES","position":[10,20,30],"rotation":[[0,0,1],[0,1,0],[-1,0,0]]},{"key":"save-light","kind":"light","position":[10,20,30],"yaw_deg":0,"range":400,"color":[255,100,20]}]})");
        const auto baseWorld=Resources::worldBaseDir("NEWWORLD.ZEN");
        const auto checked=VobLayer::check(baseWorld,layer,ParticleContent::nameChecker(),fixture.content);
        require(checked.errors.empty() && checked.added==6 && checked.lit==1,"offline checker accepts base and custom PFX names in different cases with optional suffix");
        require(subprocess({GOTHIC_CONTENT_CONVERT,"check-vob-layer",baseWorld.string(),layer.string(),fixture.content.string()})==0,
                "converter CLI resolves emitters from base programs and particles.d");
        const auto invalid=layer.parent_path()/"zz-unknown.json";
        textFile(invalid,"{\"format\":1,\"move\":[{\"key\":\""+movedKey+"\",\"position\":[999,0,0],\"yaw_deg\":0}],\"add\":["+
                 emitter("rolled-back","FIRE_SMOKE")+","+emitter("missing-pfx","NO_SUCH_PFX")+"]}");
        const auto rejected=VobLayer::check(baseWorld,invalid,ParticleContent::nameChecker(),fixture.content);
        require(!rejected.errors.empty() && rejected.errors.front().find("missing-pfx")!=std::string::npos &&
                rejected.errors.front().find(invalid.string())!=std::string::npos,"unknown PFX error names its file and key");
        require(subprocess({GOTHIC_CONTENT_CONVERT,"check-vob-layer",baseWorld.string(),invalid.string(),fixture.content.string()})!=0,
                "converter layer validation rejects an unknown PFX");
        auto data=WorldData::read(baseWorld);
        const auto applied=VobLayer::apply(data,baseWorld,layer.parent_path().parent_path(),GameHost::inst().particleNameCheck());
        require(applied.errors.size()==1 && applied.added==6 && find(data,moved)->position.x==111,
                "unknown PFX skips the entire file including its valid emitter and move");
        const auto* relit=dynamic_cast<const VobLayer::BaseLight*>(find(data,lamp));
        require(applied.lit==1 && relit!=nullptr && relit->lamp->color==asset::Color(230,84,15,255) &&
                VobLayer::lightNear(*relit)==8.f && !VobLayer::isAdded(*relit),"the real base lamp is edited in place");
        size_t emitters=0;
        for(const auto& vob:data.scene) {
          if(!VobLayer::isAdded(*vob) || vob->role!=WorldEntities::Role::Effect) continue;
          ++emitters;
          require(vob->visible && !vob->fixed && !vob->solid &&
                  vob->visual && vob->visual->type==asset::VisualType::PARTICLE_EFFECT &&
                  (vob->visual->name=="OWN_TEST_SMOKE.PFX" || vob->visual->name=="FIRE_MEDIUM.PFX" ||
                   vob->visual->name=="FIRE_SPARKS.PFX" || vob->visual->name=="FLIES.PFX"),
                  "layer emitter is a visible, noncolliding native PFX zCVob with a canonical name");
          }
        require(emitters==4,"all four base and custom particle effects use the native emitter visual path");
        fs::remove(invalid);
        }
      else if(phase==1) {
        auto& fixtureLamp=lampFire(world);
        fixtureLamp.setMobState(fixtureLamp.schemeName(),0);
        load(world,baseline);
        require(fixtureLamp.stateId()==1,"saved lamp did not light on load");
        const auto lit=world.attachments.size();
        fixtureLamp.setMobState(fixtureLamp.schemeName(),0);
        require(world.attachments.size()+1==lit,"loaded lamp has one removable group");
        fixtureLamp.setMobState(fixtureLamp.schemeName(),1);
        require(world.wobj().placedObjects.size()==baseObjects && layerCount(world)==6,"old save loads current mesh/light/emitters exactly once");
        require(runtimeObject(world,removed)==nullptr,"old save cannot resurrect a removed base vob");
        require(effectPosition(world,moved,false)==Tempest::Vec3(111,222,333),"old save cannot undo an authored layer move");
        require(lampInPlace(world),"a save made before the lamp's edit fits the edited lamp");
        layered=save(world);
        load(world,layered);
        require(world.attachments.size()==lit,"reloading a lit lamp does not duplicate its group");
        require(lampInPlace(world),"a save made with the edited lamp loads onto it");
        require(layerCount(world)==6 && runtimeObject(world,removed)==nullptr,"layered save reload keeps additions once and removal active");
        require(effectPosition(world,moved,false)==Tempest::Vec3(111,222,333),"layered save reload keeps current layer move");
        gothic.clearGame().reset();
        gothic.setGame(std::make_unique<GameSession>("NEWWORLD.ZEN"));
        auto& reloaded=*gothic.world();
        require(reloaded.wobj().placedObjects.size()==baseObjects && layerCount(reloaded)==6,
                "recreating the world destroys the previous layer and creates its emitters once");
        load(reloaded,layered);
        require(layerCount(reloaded)==6,"loading a layered save into a recreated world does not duplicate emitters");
        gothic.clearGame().reset();
        gothic.setGame(std::make_unique<GameSession>("OLDWORLD.ZEN"));
        require(layerCount(*gothic.world())==0,"loading a different world leaves no emitters from the previous world");
        require(gothic.loadParticleFx("OWN_TEST_SMOKE")==gothic.loadParticleFx("own_test_smoke.pfx"),
                "custom definitions are shared once across worlds");
        gothic.clearGame().reset();
        gothic.setGame(std::make_unique<GameSession>("NEWWORLD.ZEN"));
        require(layerCount(*gothic.world())==6,"returning to the layered world creates its additions exactly once");
        require(gothic.loadParticleFx("OWN_TEST_SMOKE")->lspPartAvg==12000,
                "returning to the original world retains its custom definition");
        }
      else {
        load(world,layered);
        require(world.wobj().placedObjects.size()==baseObjects && layerCount(world)==0,"layered save loads without the layer or extra objects");
        require(effectPosition(world,moved,false)==originalPosition,"layer move is not baked into a layer-free save load");
        require(lampInPlace(world),"a save made with the edited lamp fits the base lamp without the layer");
        require(runtimeObject(world,removed)!=nullptr,"disabled layer restores the base tree when reading a layered save");
        }
      gothic.clearGame().reset();
      }
    setenv("OPENGOTHIC_CONTENT",fixture.content.c_str(),1);
    }
  };

int main() {
  try {
    Fixture fixture;
    setenv("OPENGOTHIC_CONTENT",fixture.content.c_str(),1);
    unsetenv("OPENGOTHIC_VOB_LAYERS");
    require(subprocess({"python3",GOTHIC_VOB_FIXTURE_SCRIPT,"--content",fixture.content.string()})==0,"cube fixture generator");
    fs::create_directories(fixture.layers);
    noLayers(fixture);
    validLayers(fixture);
    rejectedLayers(fixture);
    removedReferences(fixture);
    baseLamps(fixture);
    baseVisuals(fixture);
    baseEffects(fixture);
    unreadableLayers(fixture);
    saveBoundPolicy(fixture);
    particleMotion();
    WorldDataContract::meshRegistry(fixture);
    WorldDataContract::saves(fixture);
    runtimeMesh(fixture);
    std::cout << "{\"test\":\"vob_layer\",\"passed\":true,\"assertions\":" << assertions << "}\n";
    return 0;
    }
  catch(const std::exception& error) {
    Tempest::Log::setOutputCallback({});
    std::cerr << "vob layer test failed: " << error.what() << '\n';
    return 1;
    }
  }
