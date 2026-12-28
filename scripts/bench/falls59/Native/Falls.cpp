// Fixed-camera offscreen benchmark using only island services and engine-platform.
#include "islandservices.h"
#include "camera.h"
#include "asset/worldmesh.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/renderer.h"
#include "graphics/shaders.h"
#include "graphics/worldview.h"
#include "physics/dynamicworld.h"
#include "physics/watervelocityfield.h"
#include "resources.h"
#include <Tempest/Application>
#include <Tempest/CommandBuffer>
#include <Tempest/Device>
#include <Tempest/Fence>
#include <Tempest/Log>
#include <Tempest/Pixmap>
#include <Tempest/VulkanApi>
#include <chrono>
#include <fstream>
#include <iostream>
#include <iomanip>

using namespace Tempest;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

struct FallsView {
  std::string name;
  Vec3 eye, target;
  };

static Vec3 readPoint(std::istream& f) {
  float x,y,z;
  if(!(f>>x>>y>>z))
    throw std::runtime_error("invalid camera");
  return Vec3(x,z,-y);
  }

static void loadMesh(asset::WorldMesh& m,const fs::path& path,bool water) {
  std::ifstream in(path,std::ios::binary);
  in.exceptions(std::ios::badbit|std::ios::failbit);
  uint32_t count[2];
  in.read(reinterpret_cast<char*>(count),sizeof(count));
  if(!count[0] || !count[1] || count[0]>65535 || fs::file_size(path)!=8+32ull*count[0]+12ull*count[1])
    throw std::runtime_error("invalid mesh");
  asset::Material mat;
  mat.name = water ? "ISLAND_SEA" : "ISLAND_ROCK";
  mat.texture = mat.name+".TGA";
  mat.color = {255,255,255,255};
  mat.group = water ? asset::MaterialGroup::WATER : asset::MaterialGroup::STONE;
  mat.alpha_func = water ? asset::AlphaFunction::BLEND : asset::AlphaFunction::NONE;
  const auto base = uint32_t(m.vertices.size());
  for(uint32_t i=0;i<count[0];++i) {
    float x[8];
    in.read(reinterpret_cast<char*>(x),sizeof(x));
    m.vertices.push_back({x[0],x[2],-x[1]});
    asset::VertexFeature feature;
    feature.normal = {x[3],x[5],-x[4]};
    feature.texture = {x[6],x[7]};
    feature.light = 0xffffffff;
    m.features.push_back(feature);
    }
  for(uint32_t i=0;i<count[1];++i) {
    uint32_t ids[3];
    in.read(reinterpret_cast<char*>(ids),sizeof(ids));
    for(auto id:ids) {
      if(id>=count[0])
        throw std::runtime_error("invalid index");
      m.polygons.vertex_indices.push_back(base+id);
      m.polygons.feature_indices.push_back(base+id);
      }
    m.polygons.material_indices.push_back(uint32_t(m.materials.size()));
    m.polygons.lightmap_indices.push_back(-1);
    m.polygons.flags.push_back({});
    }
  m.materials.push_back(std::move(mat));
  }

int main(int argc,const char** argv) try {
  if(argc!=4)
    throw std::runtime_error("usage: FallsProbe empty|falls capture|timing output");
  const bool falls=std::string_view(argv[1])=="falls", capture=std::string_view(argv[2])=="capture";
  if((!falls && std::string_view(argv[1])!="empty") || (!capture && std::string_view(argv[2])!="timing"))
    throw std::runtime_error("invalid mode");
  const auto dir=fs::current_path(), out=fs::absolute(argv[3]);
  const auto inputs=dir.parent_path()/"Falls59"/"Content"/"Bench";
  std::array<FallsView,3> poses;
  std::ifstream file(inputs/"views.txt");
  for(auto& p:poses) {
    file>>p.name;
    p.eye=readPoint(file);
    p.target=readPoint(file);
    }
  _putenv_s("JIVAT_CONTENT",(dir/"island"/"content").string().c_str());
  _putenv_s("JIVAT_TEXTURES",(dir/"island"/"textures").string().c_str());
  _putenv_s("JIVAT_WATER_V2","1");
  _putenv_s("JIVAT_RT","0");
  _putenv_s("JIVAT_GI","0");
  _putenv_s("JIVAT_MOTION_BLUR","off");
  _putenv_s("JIVAT_REFLECTIONS","sky");
  _putenv_s("JIVAT_TAA","0");
  _putenv_s("JIVAT_MS","1");
  _putenv_s("JIVAT_VSM","1");
  _putenv_s("JIVAT_BLOOM","0");
  _putenv_s("JIVAT_BLOOM_GLARE","0");
  Log::setOutputCallback([](Log::Mode,const char* msg){ std::fprintf(stderr,"%s\n",msg); });
  const auto root=dir.string();
  std::array<const char*,5> args{"FallsProbe","-g",root.c_str(),"-aa","0"};
  CommandLine arguments(int(args.size()),args.data());
  Device::setPipelineCacheDirectory(dir/"cache"/"pipelines");
  VulkanApi api;
  Device device(api);
  Application app;
  Resources resources(device,Resources::Audio::Off);
  island::Options options(dir);
  Settings::setI("ENGINE","zCloudShadowScale",0);
  Settings::setI("RENDERER_D3D","zFogRadial",0);
  island::Services services;
  services.setClock(43200000,0);
  Shaders shaders;
  asset::WorldMesh mesh;
  loadMesh(mesh,inputs/"Rock.bin",false);
  loadMesh(mesh,inputs/"Lake.bin",true);
  PackedMesh packed(mesh,PackedMesh::PK_VisualLnd);
  WorldView world(packed,"ISLAND.ZEN");
  services.view=&world;
  Camera cam;
  services.cam=&cam;
  cam.setViewport(1920,1080);
  cam.reset();
  if(std::abs(cam.fovY()-67.5f)>.001f)
    throw std::runtime_error("FOV mismatch");
  DynamicWorld physics(nullptr,mesh);
  auto stream=std::make_shared<WaterfallStream>();
  if(falls) {
    auto field=WaterVelocityField::load(dir/"streams");
    if(!field) throw std::runtime_error("missing flow");
    physics.setWaterVelocityField(field);
    stream->load(dir/"streams");
    if(stream->empty()) throw std::runtime_error("missing waterfall");
    world.setStreams(stream);
    }
  Renderer renderer;
  renderer.onWorldChanged();
  auto output=device.attachment(TextureFormat::RGBA8,1920,1080);
  Fence fences[Resources::MaxFramesInFlight];
  CommandBuffer cmds[Resources::MaxFramesInFlight];
  uint8_t slot=0;
  uint64_t frame=0;
  std::ofstream csv(out/"cadence.csv");
  csv.exceptions(std::ios::failbit | std::ios::badbit);
  csv<<"view,frame,elapsed_ms\n"<<std::fixed<<std::setprecision(6);
  for(auto& p:poses) {
    const auto d=p.target-p.eye;
    const PointF a(-57.29578f*std::atan2(d.y,std::hypot(d.x,d.z)),57.29578f*std::atan2(d.z,d.x));
    cam.setMarvinMode(Camera::M_Freeze);
    cam.setPosition(p.eye);
    cam.setSpin(a);
    cam.setAngles(a);
    cam.markCut();
    std::array<Clock::time_point,961> start;
    for(int i=frame==0 ? -360 : -120;i<=(capture ? 30 : 960);++i) {
      if(i>=0) start[size_t(i)]=Clock::now();
      fences[slot].wait();
      const uint64_t ms=(frame+1)*1000/60;
      services.tick(ms-frame*1000/60);
      ++frame;
      if(falls) stream->advance(&physics,ms);
      Resources::updateTextures(nullptr);
      Resources::resetRecycled(slot);
      {
        auto enc=cmds[slot].startEncoding(device);
        renderer.draw(output,enc,slot,world,cam);
      }
      fences[slot]=device.submit(cmds[slot]);
      slot=uint8_t((slot+1)%Resources::MaxFramesInFlight);
      if(falls && i==0 && stream->skins().empty()) throw std::runtime_error("inactive skin");
      if(capture && (i==0 || i==25)) {
        device.waitIdle();
        device.readPixels(output).save((out/(p.name+std::to_string(i)+".png")).string().c_str());
        }
      }
    if(!capture)
      for(size_t k=1;k<start.size();++k)
        csv<<p.name<<','<<k<<','<<std::chrono::duration<double,std::milli>(start[k]-start[k-1]).count()<<'\n';
    }
  device.waitIdle();
  for(auto& fence:fences) fence.wait();
  return 0;
  } catch(const std::exception& e) {
  std::cerr<<e.what()<<std::endl;
  return 1;
  }
