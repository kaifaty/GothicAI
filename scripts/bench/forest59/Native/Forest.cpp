// Standalone render probe. It links the same engine-platform and shaders as engine-island.
#include "islandservices.h"
#include "frameprofile.h"
#include <iomanip>
#include "camera.h"
#include "asset/staticmesh.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include <Tempest/Log>
#include "graphics/renderer.h"
#include "graphics/shaders.h"
#include "graphics/worldview.h"
#include "resources.h"
#include <Tempest/Application>
#include <Tempest/Device>
#include <Tempest/Fence>
#include <Tempest/CommandBuffer>
#include <Tempest/Pixmap>
#include <Tempest/VulkanApi>
#include <rapidjson/document.h>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <filesystem>
#include <string>
#include <stdexcept>

using namespace Tempest;
namespace fs = std::filesystem;
using Clock=std::chrono::steady_clock;

static Vec3 gothic(const rapidjson::Value& p) {
  return Vec3(p[0].GetFloat(),p[2].GetFloat(),-p[1].GetFloat());
}

static void look(Camera& cam, const rapidjson::Value& v, bool cut) {
  const auto eye=gothic(v["eye"]);
  const auto d=gothic(v["target"])-eye;
  constexpr float rad=57.2957795131f;
  const PointF a(-rad*std::atan2(d.y,std::hypot(d.x,d.z)),rad*std::atan2(d.z,d.x));
  cam.setPosition(eye);
  // The sun's page grid is centred on the camera's target, which only the free mode moves to the camera. Without this
  // the target stays at the world's origin, 540 m away, and the trees nearby cast no shadow.
  cam.setMarvinMode(Camera::M_Free);
  cam.setMarvinMode(Camera::M_Freeze);
  cam.setSpin(a);
  cam.setAngles(a);
  if(cut) cam.markCut();
}

static std::unique_ptr<ProtoMesh> groundAsset(const fs::path& path) {
  std::ifstream f(path,std::ios::binary);
  f.exceptions(std::ios::badbit|std::ios::failbit);
  uint32_t n[2];
  f.read((char*)n,sizeof(n));
  if(n[0]!=1122 || n[1]!=2238) throw std::runtime_error("unexpected ground");
  asset::StaticMesh surface;
  asset::SubMesh part;
  part.mat.name="FOREST_GROUND";
  part.mat.color=asset::Color(99,91,74,255);
  part.mat.group=asset::MaterialGroup::NONE;
  for(uint32_t k=0;k<n[0];++k) {
    float x[8]; f.read((char*)x,sizeof(x));
    const asset::Vec3 pos(x[0],x[2],-x[1]);
    const asset::Vec3 normal(x[3],x[5],-x[4]);
    asset::MeshWedge wedge;
    wedge.index=uint16_t(k);
    wedge.texture=asset::Vec2(x[6],x[7]);
    wedge.normal=normal;
    surface.positions.push_back(pos);
    surface.normals.push_back(normal);
    part.wedges.push_back(wedge);
  }
  for(uint32_t k=0;k<n[1];++k) {
    uint32_t ids[3]; f.read((char*)ids,sizeof(ids));
    for(auto i:ids) if(i>=n[0]) throw std::runtime_error("ground index out of bounds");
    part.triangles.push_back({{uint16_t(ids[0]),uint16_t(ids[1]),uint16_t(ids[2])}});
  }
  surface.materials.push_back(part.mat);
  surface.sub_meshes.push_back(std::move(part));
  surface.bbox={{-100000,0,-150000},{200000,6000,150000}};
  PackedMesh packed(surface,PackedMesh::PK_Visual);
  return std::make_unique<ProtoMesh>(std::move(packed),"FOREST_GROUND.3DS",false);
}

int main(int argc,const char** argv) try {
  if(argc!=4) throw std::runtime_error("usage: Forest [empty|forest] [check|run] output");
  const bool trees=std::string_view(argv[1])=="forest", check=std::string_view(argv[2])=="check";
  if((!trees && std::string_view(argv[1])!="empty") || (!check && std::string_view(argv[2])!="run"))
    throw std::runtime_error("invalid probe");
  const auto dir=fs::current_path(), out=fs::absolute(argv[3]);
  const auto data=dir.parent_path()/"Forest59"/"SourceData";
  // FOREST_SCENE: another camera path. FOREST_FRAMES=1: every pose of the flight is saved. FOREST_TAA=1: the game's TAA.
  // FOREST_WIND=1: the spruces sway in the game's own wind. The clock advances 33 ms a frame, whatever the frame costs.
  const char* sceneEnv=std::getenv("FOREST_SCENE");
  const auto sceneFile=sceneEnv ? fs::path(sceneEnv) : data/"forest.json";
  const bool everyFrame=std::getenv("FOREST_FRAMES")!=nullptr, taa=std::getenv("FOREST_TAA")!=nullptr;
  const char* windEnv=std::getenv("FOREST_WIND");
  const bool wind=windEnv!=nullptr && std::string_view(windEnv)!="0";
  std::ifstream in(sceneFile,std::ios::binary);
  std::string bytes((std::istreambuf_iterator<char>(in)),{});
  rapidjson::Document scene;
  if(scene.Parse(bytes.c_str()).HasParseError() || !scene.HasMember("trees") || scene["trees"].Size()!=1024 ||
     scene["static_views"].Size()!=5 || scene["run"].Size()!=121) throw std::runtime_error("invalid forest.json");
  if(!fs::create_directory(out)) throw std::runtime_error("use a fresh output path");
  std::array<std::array<Clock::time_point,180>,6> starts{};
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  if(!check) _putenv_s("OPENGOTHIC_FRAME_PROFILE",(out/"gpu.csv").string().c_str());
#endif
  _putenv_s("OPENGOTHIC_CONTENT",(dir/"content").string().c_str());
  _putenv_s("OPENGOTHIC_TEXTURES",(dir/"textures").string().c_str());
  _putenv_s("OPENGOTHIC_RT","0");
  _putenv_s("OPENGOTHIC_GI","0");
  _putenv_s("OPENGOTHIC_MOTION_BLUR","off");
  _putenv_s("OPENGOTHIC_REFLECTIONS","sky");
  _putenv_s("OPENGOTHIC_TAA",taa ? "1" : "0");
  _putenv_s("OPENGOTHIC_UPSCALE","off");
  _putenv_s("OPENGOTHIC_MS","1");
  _putenv_s("OPENGOTHIC_VSM","1");
  _putenv_s("OPENGOTHIC_CLUSTER_STREAMING","1");
  _putenv_s("OPENGOTHIC_CLUSTER_BVH","1");
  if(!std::getenv("OPENGOTHIC_CLUSTER_POOL_MB"))
    _putenv_s("OPENGOTHIC_CLUSTER_POOL_MB","384");
  if(!std::getenv("OPENGOTHIC_CLUSTER_LOD_PX"))
    _putenv_s("OPENGOTHIC_CLUSTER_LOD_PX","1");
  _putenv_s("OPENGOTHIC_TREE_SHOOTS","1");
  _putenv_s("OPENGOTHIC_NANITE_VOXELS","1");
  _putenv_s("OPENGOTHIC_HIZ_HISTORY","1");
  Log::setOutputCallback([](Log::Mode,const char* msg) { std::fprintf(stderr,"%s\n",msg); });
  _putenv_s("OPENGOTHIC_BLOOM","0");
  _putenv_s("OPENGOTHIC_BLOOM_GLARE","0");
  const auto nativeRoot=dir.string();
  std::array<const char*,5> args{"Forest","-g",nativeRoot.c_str(),"-aa","0"};
  CommandLine arguments(int(args.size()),args.data());
  Device::setPipelineCacheDirectory(dir/"cache"/"pipelines");
  VulkanApi api;
  Device device(api);
  Application app;
  Resources resources(device, Resources::Audio::Off);
  island::Options options(dir);
  Settings::setI("ENGINE","zWindEnabled",wind ? 1 : 0);
  Settings::setI("ENGINE","zCloudShadowScale",0); // SSAO
  Settings::setI("RENDERER_D3D","zFogRadial",0); // Sun shafts
  island::Services services;
  services.setClock(43200000,0);
  Shaders shaders;
  WorldView world(std::pair{Vec3(15000,0,-20000),Vec3(78000,14000,10000)},"ISLAND.ZEN");
  // The game takes this from its cloth physics, which the bench has none of. Without it the wind stays the legacy one,
  // which does not pose the crowns.
  world.setClothWind(wind,1.f);
  services.view=&world;
  Camera cam;
  services.cam=&cam;
  cam.setViewport(2560,1440);
  cam.reset();
  if(std::abs(cam.fovY()-scene["vertical_fov"].GetFloat())>0.001f) throw std::runtime_error("FOV mismatch");
  auto terrain=groundAsset(data/"Ground.bin");
  auto floor=world.addStaticView(terrain.get(),true);
  if(!floor.nodesCount()) throw std::runtime_error("missing floor");
  floor.setObjMatrix(Matrix4x4::mkIdentity());
  std::vector<MeshObjects::Mesh> props;
  if(trees) {
    props.reserve(1024);
    for(const auto& item:scene["trees"].GetArray()) {
      auto mesh=world.addStaticView("OWN_TREE_FIR_A.3DS");
      if(mesh.nodesCount()==0) throw std::runtime_error("spruce missing");
      auto at=Matrix4x4::mkIdentity();
      at.translate(gothic(item[1]));
      at.rotateOY(item[2].GetFloat());
      mesh.setObjMatrix(at);
      props.push_back(std::move(mesh));
    }
  }
  std::cout<<"Forest: count="<<props.size()<<" fov="<<cam.fovY()<<" wind="<<Settings::getI("ENGINE","zWindEnabled")
           <<" ssao="<<Settings::getI("ENGINE","zCloudShadowScale")
           <<" shafts="<<Settings::getI("RENDERER_D3D","zFogRadial")
           <<" source="<<scene["instance_sha256"].GetString()<<std::endl;
  Renderer renderer;
  renderer.onWorldChanged();
  auto output=device.attachment(TextureFormat::RGBA8,2560,1440);
  Fence fences[Resources::MaxFramesInFlight];
  CommandBuffer cmds[Resources::MaxFramesInFlight];
  uint8_t slot=0;
  auto draw=[&](const rapidjson::Value& v,bool cut) {
    auto& sync=fences[slot];
    sync.wait();
    look(cam,v,cut);
    services.tick(33);
    Resources::updateTextures(nullptr);
    Resources::resetRecycled(slot);
    {
      auto enc=cmds[slot].startEncoding(device);
      renderer.draw(output,enc,slot,world,cam);
    }
    sync=device.submit(cmds[slot]);
    slot=uint8_t((slot+1)%Resources::MaxFramesInFlight);
  };
  auto shot=[&](const std::string& name){
    device.waitIdle();
    auto p=device.readPixels(output);
    auto path=out/(name+".png");
    p.save(path.string().c_str());
    if(!fs::is_regular_file(path)) throw std::runtime_error("capture failed");
    std::cout<<"captured "<<name<<std::endl;
  };
  for(int j=0;j<6;++j) {
    bool moving=j==5;
    auto& v=moving?scene["run"][0]:scene["static_views"][j];
    const std::string label=moving?"pass":v["name"].GetString();
    const auto deadline=Clock::now()+std::chrono::seconds(!check && j==0 ? 12 : 0);
    for(int i=0;i<(j==0?95:check?30:64) || Clock::now()<deadline;++i) draw(v,i==0);
    if(!check)
      std::cout<<"View "<<label<<" start_ms="<<std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::system_clock::now().time_since_epoch()).count()<<std::endl;
    if(check) device.waitIdle();
    const int count=moving?121:(check?6:180);
    for(int i=0;i<count;++i) {
      starts[j][i]=Clock::now();
      FrameProfile::Attempt sample(slot);
      FrameProfile::sample(label,uint64_t(i));
      draw(moving?scene["run"][i]:v,false);
      sample.flag(FrameProfile::Flag::SubmitCompleted);
      sample.outcome(FrameProfile::Outcome::Submitted);
      if(check && moving && (everyFrame || i==0 || i==60)) shot("pass"+std::to_string(i));
    }
    if(check) shot(label);
  }
  device.waitIdle();
  for(auto& fence:fences) fence.wait();
  FrameProfile::flush();
  std::ofstream csv(out/"cadence.csv");
  csv<<"view,frame,elapsed_ms\n"<<std::fixed<<std::setprecision(6);
  for(int j=0;j<6;++j) {
    const auto* label=j==5?"pass":scene["static_views"][j]["name"].GetString();
    const int count=j==5?121:(check?6:180);
    for(int i=0;i<count;++i)
      csv<<label<<','<<i<<','<<std::chrono::duration<double,std::milli>(starts[j][i]-starts[j][0]).count()<<'\n';
  }
  csv.close();
  if(!csv) throw std::runtime_error("cannot save frame timestamps");
  services.cam=nullptr;
  services.view=nullptr;
  std::cout<<"Forest complete"<<std::endl;
  return 0;
} catch(const std::exception& e) {
  std::cerr<<"Forest error: "<<e.what()<<std::endl;
  return 1;
}
