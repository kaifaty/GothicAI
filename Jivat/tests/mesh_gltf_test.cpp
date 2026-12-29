#include "world/componentstream.h"
#include "commandline.h"
#include "gothic.h"
#include "gamemusic.h"
#include "game/gamerules.h"
#include "game/constants.h"
#include "graphics/pfx/particlefx.h"
#include "graphics/visualfx.h"
#include "gltfmesh.h"
#include "meshclusterlod.h"
#include "graphics/clusterpagepool.h"
#include "graphics/shaders.h"
#include "graphics/meshlevels.h"
#include "graphics/treeboughasset.h"
#include "graphics/treeboughgroups.h"
#include "graphics/foliagetree.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/facerig.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/worldview.h"
#include "graphics/mdlvisual_internal.h"
#include "graphics/objvisual.h"
#include "world/chunkresidency.h"
#include "graphics/landscapestart.h"
#include "physics/worldcloth.h"
#include "physics/dynamicworld.h"
#include "physics/terrainqueries.h"
#include "worldchunkcatalogue.h"
#include "worldchunkcook.h"
#include "loadprobe.h"
#include "graphics/mesh/submesh/pfxemittermesh.h"
#include "physics/fracture.h"
#include "resources.h"
#include "settings.h"
#include "shader.h"
#include "asset/fromzenkit.h"
#include "baseimport.h"
#include "game/definitions/baseprogram.h"
#include "programdata.h"
#include "basemesh.h"
#include "gothicglb.h"
#include "sha256.h"
#include "utils/gthfont.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "world/world.h"
#include "world/objects/npc.h"
#include "world/objects/item.h"

#include <Tempest/Device>
#include <Tempest/Fence>
#include <Tempest/Log>
#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/VulkanApi>
#ifdef __APPLE__
#include <Tempest/MetalApi>
#include <mach-o/dyld.h>
#endif
#include <zenkit/Stream.hh>
#include <zenkit/Font.hh>
#include <zenkit/Model.hh>
#include <zenkit/Vfs.hh>
#include "daedalus/vm.h"
#include "daedalus/classes.h"
#include <miniz.h>
#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <array>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <thread>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

struct MeshGltfTest {
  static MdlVisual& visual(Npc& npc) { return npc.visual; }
  static MeshObjects::Mesh& head(Npc& npc) { return npc.visual.head.view; }
  static size_t headBone(const Npc& npc) { return npc.visual.head.boneId; }
  static const FaceRig& face(Npc& npc) {
    static const FaceRig empty;
    return npc.visual.faceState ? npc.visual.faceState->face : empty;
    }
  static void refreshBody(Npc& npc) {
    npc.setVisualBody(npc.vHead,npc.vTeeth,npc.vColor,npc.bdColor,npc.body,npc.head);
    npc.updateTransform();
    }
  static void attach(ObjVisual& visual, WorldView& view, const ProtoMesh* proto, const Tempest::Vec3& position,
                     bool worldItem = false, int32_t material = 0) {
    visual.setType(ObjVisual::M_Mesh);
    visual.mesh.proto=proto;
    visual.worldItem=worldItem;
    if(worldItem)
      visual.mesh.item=std::unique_ptr<ItemView>(new ItemView(proto,material,MeshObjects::Mesh()));
    if(!worldItem) {
      visual.windMode=asset::AnimationType::WIND;
      visual.windStrength=.5f;
      }
    auto matrix=Tempest::Matrix4x4::mkIdentity();
    matrix.translate(position);
    visual.setObjMatrix(matrix);
    view.addStreamedVisual(visual,ChunkId::fromPosition(position.x,position.z));
    }

  static const MeshObjects::Mesh& meshView(const ObjVisual& visual) {
    return (visual.worldItem && visual.mesh.item) ? visual.mesh.item->view() : visual.mesh.view;
    }
  static bool drawable(const ObjVisual& visual) { return !meshView(visual).isEmpty(); }
  static void attachCollision(ObjVisual& visual, DynamicWorld& scene) {
    visual.mesh.physic=PhysicMesh(*visual.mesh.proto,scene,false,visual.renderMatrix);
    }
  static Tempest::Matrix4x4 matrix(const ObjVisual& visual) { return meshView(visual).node(0).position(); }
  static const Material& material(const ObjVisual& visual) { return meshView(visual).node(0).material(); }

  static void attachModel(ObjVisual& visual, WorldView& view, const ProtoMesh* proto, const Tempest::Vec3& position) {
    visual.setType(ObjVisual::M_Mdl);
    visual.mdl.proto=proto;
    visual.mdl.view->setYTranslationEnable(false);
    visual.mdl.view->setVisual(proto->skeleton.get());
    auto matrix=Tempest::Matrix4x4::mkIdentity();
    matrix.translate(position);
    visual.setObjMatrix(matrix);
    visual.mdl.view->setTextureOwner(position,true);
    visual.mdl.view->clearVisualBody();
    view.addStreamedVisual(visual,ChunkId::fromPosition(position.x,position.z));
    }

  static Pose& modelPose(ObjVisual& visual) { return visual.mdl.view->pose(); }
  static bool modelDrawable(const ObjVisual& visual) { return !visual.mdl.view->view.isEmpty(); }
  static Tempest::Matrix4x4 modelMatrix(const ObjVisual& visual) { return visual.mdl.view->view.node(0).position(); }
  static bool modelSlotDrawable(const ObjVisual& visual) { return visual.mdl.view->aux && !visual.mdl.view->aux->item.empty() && !visual.mdl.view->aux->item.at(0).view.isEmpty(); }
  static Tempest::Matrix4x4 modelSlotMatrix(const ObjVisual& visual) { return visual.mdl.view->aux->item.at(0).view.view().node(0).position(); }
  static const Tempest::Texture2d* modelSlotTexture(const ObjVisual& visual) { return visual.mdl.view->aux->item.at(0).view.view().node(0).material().tex; }
  static const ProtoMesh* modelSlotProto(const ObjVisual& visual) { return visual.mdl.view->aux->item.at(0).view.protoMesh(); }
  // a slot item with no item behind it (graphics/itemview)
  static ItemView slotItem(MeshObjects::Mesh&& mesh, int32_t material) {
    const auto* proto = mesh.protoMesh();
    return ItemView(proto,material,std::move(mesh));
    }
  static bool startModelAnimation(ObjVisual& visual, const Animation::Sequence& sequence) {
    return visual.mdl.view->pose().startAnim(visual.mdl.view->solver,&sequence,0,BS_NONE,Pose::Force,0);
    }
  };

namespace {
#ifdef __APPLE__
using TestApi = Tempest::MetalApi;
#else
using TestApi = Tempest::VulkanApi;
#endif

size_t assertions = 0;

void require(bool condition, std::string_view message) {
  ++assertions;
  if(!condition)
    throw std::runtime_error(std::string(message));
  }

bool close(float a, float b) { return std::abs(a-b)<.001f; }

void textFile(const std::filesystem::path& path, std::string_view text) {
  std::ofstream out(path,std::ios::binary);
  out.write(text.data(),std::streamsize(text.size()));
  if(!out)
    throw std::runtime_error("unable to write mesh fixture");
  }

#include "mesh_gltf_color.h" // word, real; colorCases
#include "tree_bough_cut_test.h"

struct GlbOptions {
  size_t positions = 3;
  uint32_t indexType = 5123;
  bool indexed = true;
  bool normals = true;
  bool uv = true;
  bool transformed = false;
  bool mirrored = false;
  bool rotated = false;
  bool skin = false;
  bool external = false;
  bool sparse = false;
  bool morph = false;
  bool requiredExtension = false;
  bool material = true;
  bool namedMaterial = true;
  bool mixedAlpha = false;
  bool wedgeOverflow = false;
  bool splitColors = false;
  bool invalidColor = false;
  std::string alpha = "OPAQUE";
  std::string group = "WOOD";
  std::string texture = "OWN_TEST_BARREL_WOOD";
  std::vector<std::string> nodeNames;
  };

// This off-centre triangle distinguishes the X mirror, units, winding,
// accumulated node transforms and original fallback without any game assets.
void glbFile(const std::filesystem::path& path, const GlbOptions& options = {}) {
  std::vector<uint8_t> binary;
  const std::array<std::array<float,3>,3> positions = {{{1,2,3},{4,2,3},{1,6,3}}};
  for(size_t i=0;i<options.positions;++i)
    for(float component:positions[i%3])
      real(binary,component);
  const size_t normalOffset = binary.size();
  for(size_t i=0;i<options.positions;++i)
    for(float component:{0.f,0.f,1.f})
      real(binary,component);
  const size_t uvOffset = binary.size();
  const std::array<std::array<float,2>,3> uv = {{{.125f,.25f},{.875f,.25f},{.125f,.75f}}};
  for(size_t i=0;i<options.positions;++i)
    for(float component:uv[i%3])
      real(binary,component);
  const size_t indexOffset = binary.size();
  for(uint32_t i=0;i<3;++i) {
    binary.push_back(uint8_t(i));
    if(options.indexType>=5123)
      binary.push_back(0);
    if(options.indexType==5125) {
      binary.push_back(0);
      binary.push_back(0);
      }
    }
  const size_t indexLength = binary.size()-indexOffset;
  if(options.splitColors) {
    while(binary.size()%4!=0)
      binary.push_back(0);
    for(uint32_t i=3;i<6;++i)
      word(binary,i);
    }
  const size_t bufferLength = binary.size();
  while(binary.size()%4!=0)
    binary.push_back(0);

  const auto count = std::to_string(options.positions);
  std::string json = R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],)";
  if(!options.nodeNames.empty()) {
    // The foreign-named parent and the empty leaf with an attachment's name
    // are not mesh nodes. Neither participates in attachment-name matching.
    json += R"("nodes":[{"name":"IGNORED_PARENT","translation":[2,3,4],"children":[)";
    for(size_t i=0;i<=options.nodeNames.size();++i) {
      if(i!=0)
        json += ',';
      json += std::to_string(i+1);
      }
    json += "]}";
    for(size_t i=0;i<options.nodeNames.size();++i) {
      json += ",{\"name\":\""+options.nodeNames[i]+"\",\"mesh\":0";
      if(i==1)
        json += R"(,"matrix":[0,0,-1,0,0,1,0,0,1,0,0,0,1,2,3,1])";
      json += '}';
      }
    json += R"(,{"name":"BIP01 CHEST_BIG_0"}],)";
    }
  else if(options.transformed || options.mirrored) {
    json += "\"nodes\":[{\"scale\":["+std::string(options.mirrored ? "-2" : "2")+
            R"(,3,4],"children":[1]},{"translation":[1,2,3],"mesh":0)";
    }
  else
    json += R"("nodes":[{"mesh":0)";
  if(options.nodeNames.empty()) {
    if(options.rotated)
      json += R"(,"rotation":[0.3826834323650898,0,0,0.9238795325112867])";
    if(options.skin)
      json += R"(,"skin":0)";
    json += "}],";
    }
  if(options.skin)
    json += R"("skins":[{"joints":[0]}],)";
  if(options.requiredExtension)
    json += R"("extensionsRequired":["UNSUPPORTED_mesh_test"],)";
  json += "\"buffers\":[{\"byteLength\":"+std::to_string(bufferLength);
  if(options.external)
    json += R"(,"uri":"external.bin")";
  json += "}],\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":"+
          std::to_string(normalOffset)+"},{\"buffer\":0,\"byteOffset\":"+
          std::to_string(normalOffset)+",\"byteLength\":"+std::to_string(uvOffset-normalOffset)+
          "},{\"buffer\":0,\"byteOffset\":"+std::to_string(uvOffset)+",\"byteLength\":"+
          std::to_string(indexOffset-uvOffset)+"},{\"buffer\":0,\"byteOffset\":"+
          std::to_string(indexOffset)+",\"byteLength\":"+std::to_string(indexLength)+"}";
  if(options.splitColors)
    json += ",{\"buffer\":0,\"byteOffset\":"+std::to_string(bufferLength-12)+",\"byteLength\":12}";
  json += "],";
  json += "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":"+count+
          R"(,"type":"VEC3","min":[1,2,3],"max":[4,6,3])";
  if(options.sparse)
    json += R"(,"sparse":{"count":1,"indices":{"bufferView":3,"componentType":5121},"values":{"bufferView":0}})";
  json += "},{\"bufferView\":1,\"componentType\":5126,\"count\":"+count+
          ",\"type\":\"VEC3\"},{\"bufferView\":2,\"componentType\":5126,\"count\":"+count+
          ",\"type\":\"VEC2\"},{\"bufferView\":3,\"componentType\":"+
          std::to_string(options.indexType)+R"(,"count":3,"type":"SCALAR"})";
  if(options.wedgeOverflow)
    json += ",{\"bufferView\":1,\"componentType\":5126,\"count\":"+count+",\"type\":\"VEC3\"}";
  if(options.splitColors)
    json += R"(,{"bufferView":4,"componentType":5125,"count":3,"type":"SCALAR"})";
  json += R"(],"materials":[{)";
  if(options.namedMaterial)
    json += "\"name\":\""+options.texture+"\",";
  json += "\"alphaMode\":\""+options.alpha+"\",\"extras\":{\"group\":\""+options.group+"\"}}";
  if(options.mixedAlpha)
    json += R"(,{"name":"OWN_TEST_MASK.TGA","alphaMode":"MASK"})";
  json += R"(],"meshes":[{"primitives":[{"attributes":{"POSITION":0)";
  if(options.normals)
    json += R"(,"NORMAL":1)";
  if(options.uv)
    json += R"(,"TEXCOORD_0":2)";
  if(options.invalidColor)
    json += R"(,"COLOR_0":2)"; // VEC2 is not a colour.
  if(options.splitColors)
    json += R"(,"COLOR_0":1)"; // The normals double as blue RGB.
  json += "}";
  if(options.indexed)
    json += R"(,"indices":3)";
  if(options.material)
    json += R"(,"material":0)";
  if(options.morph)
    json += R"(,"targets":[{"POSITION":0}])";
  json += R"(,"mode":4})";
  if(options.mixedAlpha)
    json += R"(,{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2},"indices":3,"material":1,"mode":4})";
  if(options.wedgeOverflow)
    json += R"(,{"attributes":{"POSITION":0,"NORMAL":4,"TEXCOORD_0":2},"indices":3,"material":0,"mode":4})";
  if(options.splitColors)
    json += R"(,{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2},"indices":4,"material":0,"mode":4})";
  json += "]}]}";
  while(json.size()%4!=0)
    json.push_back(' ');
  std::vector<uint8_t> bytes;
  word(bytes,0x46546c67);
  word(bytes,2);
  word(bytes,uint32_t(12+8+json.size()+8+binary.size()));
  word(bytes,uint32_t(json.size()));
  word(bytes,0x4e4f534a);
  bytes.insert(bytes.end(),json.begin(),json.end());
  word(bytes,uint32_t(binary.size()));
  word(bytes,0x004e4942);
  bytes.insert(bytes.end(),binary.begin(),binary.end());
  std::ofstream out(path,std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));
  if(!out)
    throw std::runtime_error("unable to write GLB fixture");
  }

void originalFile(const std::filesystem::path& path) {
  zenkit::MultiResolutionMesh mesh;
  mesh.positions = {{10,20,30},{14,20,30},{10,25,30}};
  mesh.normals = {{0,0,1},{0,0,1},{0,0,1}};
  mesh.bbox = {{10,20,30},{14,25,30}};
  mesh.obbox.center = {12,22.5f,30};
  mesh.obbox.axes[0] = {1,0,0};
  mesh.obbox.axes[1] = {0,1,0};
  mesh.obbox.axes[2] = {0,0,1};
  mesh.obbox.half_width = {2,2.5f,0};
  mesh.sub_meshes.resize(1);
  auto& surface = mesh.sub_meshes[0];
  surface.mat.name = "ORIGINAL";
  surface.mat.texture = "ORIGINAL.TGA";
  surface.mat.group = zenkit::MaterialGroup::STONE;
  surface.mat.color = {255,255,255,255};
  surface.mat.alpha_func = zenkit::AlphaFunction::NONE;
  surface.wedges = {{{0,0,1},{0,0},0},{{0,0,1},{1,0},1},{{0,0,1},{0,1},2}};
  surface.triangles = {{{0,2,1}}};
  std::vector<std::byte> bytes;
  auto writer = zenkit::Write::to(&bytes);
  mesh.save(writer.get(),zenkit::GameVersion::GOTHIC_2);
  writer.reset();

  // This vendored ZenKit writer includes the size word in content_size,
  // serializes section byte lengths where its reader expects element counts,
  // and writes a 10-byte tail where the reader consumes 16. Normalize only
  // our synthetic fixture; production MRM loading and the dependency stay as-is.
  auto readWord = [&](size_t offset) {
    uint32_t value = 0;
    for(size_t i=0;i<4;++i)
      value |= uint32_t(std::to_integer<uint8_t>(bytes.at(offset+i)))<<(i*8);
    return value;
    };
  auto writeWord = [&](size_t offset, uint32_t value) {
    for(size_t i=0;i<4;++i)
      bytes.at(offset+i) = std::byte(value>>(i*8));
    };
  // Chunk header: type:u16, body_size:u32, version:u16, content_size:u32.
  const size_t table = 8+readWord(8);
  const uint32_t chunkSize = readWord(2);
  const size_t meshEnd = 6+size_t(chunkSize);
  writeWord(8,readWord(8)-4);
  // table: submesh_count:u8, four position/normal words, then section pairs.
  writeWord(table+21,uint32_t(surface.triangles.size()));
  writeWord(table+29,uint32_t(surface.wedges.size()));
  bytes.insert(bytes.begin()+std::ptrdiff_t(meshEnd),6,std::byte{});
  writeWord(2,chunkSize+6);
  {
    std::ofstream out(path,std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));
    if(!out)
      throw std::runtime_error("unable to write original MRM fixture");
    }
  auto reader = zenkit::Read::from(path);
  zenkit::MultiResolutionMesh restored;
  restored.load(reader.get());
  if(restored.positions.size()!=3 || restored.sub_meshes.size()!=1 ||
     restored.sub_meshes[0].triangles.size()!=1 || restored.sub_meshes[0].wedges.size()!=3 ||
     restored.sub_meshes[0].mat.texture!="ORIGINAL.TGA" ||
     restored.sub_meshes[0].mat.group!=zenkit::MaterialGroup::STONE)
    throw std::runtime_error("invalid original MRM fixture roundtrip");
  }

// Two rigid parts sharing a material and two target names. Only vertex 1
// moves in smile; normalOnly changes vertex 2's normal without moving it.
void headGlbFile(const std::filesystem::path& path, bool sparse = false, std::string_view invalid = {}) {
  std::vector<uint8_t> binary;
  std::vector<std::pair<size_t,size_t>> views;
  const auto floats=[&](std::initializer_list<float> values) {
    const auto start=binary.size();
    for(float v:values) real(binary,v);
    views.emplace_back(start,binary.size()-start);
    };
  floats({0,0,0, .1f,0,0, 0,.1f,0});
  floats({0,0,1, 0,0,1, 0,0,1});
  floats({0,0, 1,0, 0,1});
  if(sparse) {
    floats({.01f,.02f,.03f});
    floats({.1f,.2f,0});
    floats({0,0,0});
    floats({.3f,0,0});
    }
  else {
    floats({0,0,0, .01f,.02f,.03f, 0,0,0});
    floats({0,0,0, .1f,.2f,0, 0,0,0});
    floats({0,0,0, 0,0,0, 0,0,0});
    floats({0,0,0, 0,0,0, .3f,0,0});
    }
  const auto start=binary.size();
  binary.insert(binary.end(),{1,2,0,0});
  views.emplace_back(start,2);
  std::string json=R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0,1]}],"nodes":[{"name":")";
  json+=invalid=="node" ? "tail" : "face";
  json+=R"(","mesh":0},{"name":"beard","mesh":0,"translation":[0,0.01,0]}],"buffers":[{"byteLength":)"+
        std::to_string(binary.size())+"}],\"bufferViews\":[";
  for(size_t i=0; i<views.size(); ++i) {
    if(i!=0) json+=',';
    json+="{\"buffer\":0,\"byteOffset\":"+std::to_string(views[i].first)+
          ",\"byteLength\":"+std::to_string(views[i].second)+"}";
    }
  json+="],\"accessors\":[";
  for(size_t i=0; i<7; ++i) {
    if(i!=0) json+=',';
    json+=R"({"componentType":5126,"count":3,"type":")"+std::string(i==2 ? "VEC2" : "VEC3")+"\"";
    if(sparse && i>=3) {
      json+=R"(,"sparse":{"count":1,"indices":{"bufferView":7,"componentType":5121,"byteOffset":)"+
            std::to_string(i>=5 ? 1 : 0)+"},\"values\":{\"bufferView\":"+std::to_string(i)+"}}";
      }
    else
      json+=",\"bufferView\":"+std::to_string(i);
    json+='}';
    }
  json+=R"(],"materials":[{"name":"OWN_TEST_BARREL_WOOD"}],"meshes":[{)";
  if(invalid!="names")
    json+=R"("extras":{"targetNames":["smile","normalOnly"]},)";
  json+=R"("primitives":[{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2)";
  if(invalid=="joints") json+=R"(,"JOINTS_0":0)";
  json+=R"(},"material":0,"targets":[{"POSITION":3)";
  if(invalid!="normal") json+=R"(,"NORMAL":4)";
  json+=R"(},{"POSITION":5,"NORMAL":6}]}]}]})";
  while(json.size()%4!=0) json+=' ';
  std::vector<uint8_t> bytes;
  word(bytes,0x46546c67); word(bytes,2);
  word(bytes,uint32_t(28+json.size()+binary.size()));
  word(bytes,uint32_t(json.size())); word(bytes,0x4e4f534a);
  bytes.insert(bytes.end(),json.begin(),json.end());
  word(bytes,uint32_t(binary.size())); word(bytes,0x004e4942);
  bytes.insert(bytes.end(),binary.begin(),binary.end());
  std::ofstream out(path,std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));
  require(bool(out),"synthetic head GLB must be written");
  }

struct Fixture {
  std::filesystem::path root;
  Fixture() {
    std::string pattern = (std::filesystem::temp_directory_path()/"gothic-mesh-gltf-XXXXXX").string();
    auto* directory = mkdtemp(pattern.data());
    if(directory==nullptr)
      throw std::runtime_error("unable to create mesh fixture directory");
    root = directory;
    std::filesystem::create_directories(root/"meshes/test");
    std::filesystem::create_directories(root/"Data");
    std::filesystem::create_directories(root/"_work/Data/Scripts/_compiled");
    originalFile(root/"_work/OWN_MESH.MRM");
    glbFile(root/"meshes/test/own.glb");
    setenv("JIVAT_CONTENT",root.c_str(),1);
    setenv("JIVAT_TEXTURES","",1);
    setenv("JIVAT_CENSUS",(root/"census.json").c_str(),1);
    setenv("JIVAT_BASE",(root/"base").c_str(),1);
    // The public importer requires an installation archive; the game uses only the base.
    const std::byte marker {1};
    zenkit::Vfs vfs;
    vfs.mount(zenkit::VfsNode::file("FIXTURE.BIN",{&marker,1,false}),"/");
    auto archive=zenkit::Write::to(root/"Data/FIXTURE.VDF");
    vfs.save(archive.get(),zenkit::GameVersion::GOTHIC_2);
    }
  ~Fixture() {
    std::error_code error;
    std::filesystem::remove_all(root,error);
    }
  void index(std::string_view body = R"({"own_mesh":{"glb":"test/own.glb"}})") const {
    textFile(root/"meshes/meshes.json",body);
    }
  void indexPath(std::string_view path) const {
    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> json(buffer);
    json.StartObject(); json.Key("OWN_MESH"); json.StartObject(); json.Key("glb");
    json.String(path.data(),rapidjson::SizeType(path.size()));
    json.EndObject(); json.EndObject();
    index(std::string_view(buffer.GetString(),buffer.GetSize()));
    }
  void mount() const {
    const auto base=root/"base";
    const auto content=base/"content";
    for(const auto* kind:{"meshes","textures","zen","models"})
      std::filesystem::create_directories(content/kind);
    const auto archives="[{\"name\":\"FIXTURE.VDF\",\"size\":"+
                        std::to_string(std::filesystem::file_size(root/"Data/FIXTURE.VDF"))+"}]";
    std::string meshes="{\"format\":\"gothic-meshes\",\"version\":1,\"archives\":"+archives+",\"meshes\":{";
    bool first=true;
    for(const auto& file:std::filesystem::directory_iterator(root/"_work")) {
      if(!file.is_regular_file() || file.path().extension()!=".MRM")
        continue;
      auto reader=zenkit::Read::from(file.path());
      zenkit::MultiResolutionMesh source {};
      source.load(reader.get());
      auto name=file.path().stem().string();
      for(auto& c:name) c=char(std::toupper(static_cast<unsigned char>(c)));
      writeBaseMesh(asset::fromZenKit(source),name,content/"meshes"/(name+".glb"));
      meshes+=std::string(first ? "" : ",")+"\""+name+"\":\""+name+".glb\"";
      first=false;
      }
    textFile(content/"meshes/meshes.json",meshes+"}}");
    std::string textures="{}";
    if(std::filesystem::is_regular_file(root/"_work/ORIGINAL.FNT")) {
      std::filesystem::copy_file(root/"materials/transparent-bc1.dds",content/"textures/FONT_ATLAS.dds",
                                 std::filesystem::copy_options::overwrite_existing);
      textures=R"({"ORIGINAL":"FONT_ATLAS.dds","ORIGINAL_HI":"FONT_ATLAS.dds","VOB_DECAL":"FONT_ATLAS.dds"})";
      }
    textFile(content/"textures/textures.json","{\"format\":\"gothic-textures\",\"version\":1,\"archives\":"+archives+",\"textures\":"+textures+"}");
    textFile(content/"zen/zen.json","{\"format\":1,\"archives\":"+archives+",\"loose_files\":[],\"files\":{}}");
    require(BaseImport::convertModels(root,content/"models",false)==0,"synthetic models must import into their own base");
    require(BaseImport::convertFonts(root,content/"fonts",false)==0,"synthetic fonts must import into their own base");
    require(BaseImport::convertPrograms(root,base/"programs",false)==0,"synthetic program index must import into its own base");
    require(BaseImport::convertOutputUnits(root,base/"outputunits",false)==0,"synthetic output unit index must import into its own base");
    require(BaseImport::convertAudio(root,content/"audio",false)==0,"synthetic audio index must import into its own base");
    require(BaseImport::convertMusic(root,content/"music",false)==0,"synthetic music index must import into its own base");
    // This graphics fixture has no dialogue library. Use the supported catalog
    // layout without a selected output-unit digest.
    std::filesystem::create_directories(base/"definitions");
    textFile(base/"definitions/native-catalog.json",R"({
      "format":"gothic-native-base-catalog","version":9,"language":-1,"director_first_id":100,
      "fight_catalog":"0000000000000000000000000000000000000000000000000000000000000000",
      "npc_states":[[1,"ZS_IDLE",null,null]],"initial_session_state":[[2,"FLAG","int",[0]]],
      "npc_archetypes":[[3,"NPC"]],"item_archetypes":[[4,"ITEM"]],"dialog_infos":[[5,"INFO"]],
      "named_constants":[[6,"ZERO","int",[0]]],"routines":[[7,"RTN_IDLE"]],
      "item_callbacks":[[8,"USE"]],"npc_callbacks":[[9,"START"]],
      "npc_constructor":{"members":[["C_NPC.ID",10,1,"int"]],"calls":[["INIT",11,false,[]]]}
    })");
    // Synthetic installation without remaining-family inputs: a labelled empty manifest.
    std::filesystem::create_directories(base/"sources");
    textFile(base/"sources/sources.json","{\"format\":\"gothic-sources\",\"version\":1,\"synthetic\":\"mesh-gltf fixture without remaining-family inputs\"}\n");
    BaseImport::writeBaseMetadata(base,BaseImport::identify(root));
    Resources::loadBase();
    }
  rapidjson::Document census() const {
    require(Resources::writeCensus(),"mesh census must be writable");
    std::ifstream in(root/"census.json",std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};
    rapidjson::Document document;
    document.Parse(text.data(),text.size());
    require(!document.HasParseError() && document.IsObject(),"mesh census must contain valid JSON");
    require(document.HasMember("files") && document["files"].IsArray(),"mesh census must list original opens");
    require(document.HasMember("replacements") && document["replacements"].IsArray(),"mesh census must list replacements");
    return document;
    }
  };

void headConverterCases(const Fixture& fixture) {
  const auto path=fixture.root/"head.glb";
  headGlbFile(path);
  const auto dense=loadGltfHeadMesh(path);
  require(dense.parts.size()==2 && dense.mesh.positions.size()==6 && dense.mesh.normals.size()==6,
          "head nodes must merge into one mesh with parallel neutral positions/normals");
  require(dense.mesh.sub_meshes.size()==1 && dense.mesh.sub_meshes[0].triangles.size()==2,
          "head parts sharing a material must share a submesh");
  require(dense.parts[0].firstVertex==0 && dense.parts[0].vertexCount==3 &&
          dense.parts[1].firstVertex==3 && dense.parts[1].vertexCount==3 &&
          dense.parts[0].name=="beard" && dense.parts[1].name=="face",
          "head part ranges must describe the merged logical vertex order");
  require(close(dense.mesh.positions[1].x,-10) && close(dense.mesh.positions[0].y,1) &&
          close(dense.mesh.positions[3].y,0),"head positions must include node transforms, X mirror and centimetres");
  require(dense.targets.size()==2 && dense.targets[0].name=="smile" && dense.targets[1].name=="normalOnly",
          "target names must come from mesh.extras.targetNames and merge across parts");
  require(dense.targets[0].vertices.size()==2 && dense.targets[1].vertices.size()==2,
          "each sparse head target must retain only affected vertices from both parts");
  const auto& smile=dense.targets[0].vertices;
  require(smile[0].vertex==1 && smile[1].vertex==4 && close(smile[0].position.x,-1) &&
          close(smile[0].position.y,2) && close(smile[0].position.z,3) &&
          close(smile[0].normal.x,-.1f) && close(smile[0].normal.y,.2f),
          "morph deltas must use global IDs, mirrored axes and position units without translation");
  require(dense.targets[1].vertices[0].vertex==2 && dense.targets[1].vertices[1].vertex==5 &&
          close(dense.targets[1].vertices[0].position.x,0) && close(dense.targets[1].vertices[0].normal.x,-.3f),
          "normal-only changes must survive sparse filtering");
  headGlbFile(path,true);
  const auto sparse=loadGltfHeadMesh(path);
  for(size_t t=0; t<dense.targets.size(); ++t) {
    require(sparse.targets[t].name==dense.targets[t].name &&
            sparse.targets[t].vertices.size()==dense.targets[t].vertices.size(),"sparse and dense target identity must match");
    for(size_t i=0; i<dense.targets[t].vertices.size(); ++i) {
      const auto& a=dense.targets[t].vertices[i];
      const auto& b=sparse.targets[t].vertices[i];
      require(a.vertex==b.vertex,"sparse and dense vertex IDs must match");
      for(unsigned c=0; c<3; ++c)
        require(close(a.position[c],b.position[c]) && close(a.normal[c],b.normal[c]),
                "sparse and dense morph POSITION/NORMAL must match");
      }
    }
  for(const auto& [invalid,reason]:{std::pair{"names","targetNames"}, {"normal","morph NORMAL"},
                                  {"joints","JOINTS_0"}, {"node","unknown head mesh node: tail"}}) {
    headGlbFile(path,false,invalid);
    bool rejected=false;
    try { (void)loadGltfHeadMesh(path); }
    catch(const std::exception& error) { rejected=std::string_view(error.what()).find(reason)!=std::string_view::npos; }
    require(rejected,std::string("head must reject with reason: ")+reason);
    }
  }

void headManifestCases(const Fixture& fixture) {
  const auto root=fixture.root/"characters";
  std::filesystem::create_directories(root/"hero");
  headGlbFile(root/"hero/head.glb");
  const auto test=[&](std::string_view table, bool valid) {
    textFile(root/"characters.json",table);
    Resources resources;
    const auto* head=Resources::loadCharacterHead("pC_hErO");
    require((head!=nullptr)==valid,"characters.json must accept only valid head entries");
    require(Resources::loadCharacterHead("PC_THIEF")==nullptr,"a script instance the manifest does not list must retain its original head");
    if(head==nullptr) return;
    require(head==Resources::loadCharacterHead("PC_HERO") && head->head!=nullptr,
            "head lookup must be case insensitive and retain the parsed target data");
    require(head->morph.empty(),"custom heads must not install original MMB animations");
    const auto& data=*head->head;
    require(data.targets.size()==2 && data.targets[0].vertices.size()==2,"step 3 must be able to read target names and counts");
    std::vector<bool> seen(data.mesh.positions.size(),false);
    for(auto id:data.renderVertexIds)
      if(id!=uint32_t(-1)) {
        require(id<data.mesh.positions.size(),"render vertices must map into the merged head");
        seen[id]=true;
        }
    require(std::all_of(seen.begin(),seen.end(),[](bool v) { return v; }),
            "the deformation map must cover vertices of every part");
    };
  test(R"({"pc_hero":{"head":"hero/head.glb"},"PC_ROCKEFELLER":{"head":"hero/head.glb"}})",true);
  {
    // an npc the manifest lists gets its own head too, a head of its own (not the hero's)
    Resources resources;
    const auto* npc=Resources::loadCharacterHead("pc_rockefeller");
    require(npc!=nullptr && npc->head!=nullptr && npc!=Resources::loadCharacterHead("PC_HERO"),
            "an npc listed in characters.json must get its own head");
  }
  const auto invalidPath=[&](std::string_view path) {
    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> json(buffer);
    json.StartObject(); json.Key("PC_HERO"); json.StartObject(); json.Key("head");
    json.String(path.data(),rapidjson::SizeType(path.size())); json.EndObject(); json.EndObject();
    test({buffer.GetString(),buffer.GetSize()},false);
    };
  invalidPath((root/"hero/head.glb").string());
  for(const auto* path:{"../characters/hero/head.glb","hero/../hero/head.glb","hero/head.MRM",""})
    invalidPath(path);
  invalidPath(std::string_view("hero/head.glb\0suffix",20));
  test(R"({"PC_HERO":{}})",false);
  test(R"({"PC_HERO":{"head":"hero/head.glb"}})",true);

  // "face": the profile of the old face anim names; a bad one leaves the head without face anims
  textFile(root/"hero/head.face.json",R"({"version":1,"mouth":["smile"],"anims":{"S_FRIENDLY":{"layer":1,"blend_in_ms":1000,)"
                                      R"("blend_out_ms":1000,"duration_ms":-1,"frame_ms":1000,"frames":[{"smile":0.5}]}}})");
  textFile(root/"hero/bad.face.json",R"({"version":1,"mouth":[],"anims":{"S_FRIENDLY":{"layer":1,"blend_in_ms":1000,)"
                                     R"("blend_out_ms":1000,"duration_ms":-1,"frame_ms":1000,"frames":[{"frown":0.5}]}}})");
  const auto face=[&](std::string_view value, bool loaded) {
    textFile(root/"characters.json",std::string(R"({"PC_HERO":{"head":"hero/head.glb","face":)")+std::string(value)+"}}");
    Resources resources;
    const auto* head=Resources::loadCharacterHead("PC_HERO");
    require(head!=nullptr && head->head!=nullptr,"a bad face profile must not cost the head: "+std::string(value));
    require((head->face!=nullptr)==loaded,"characters.json face must load only a valid profile: "+std::string(value));
    if(loaded)
      require(head->face->anims.size()==1 && head->face->find("S_FRIENDLY")!=nullptr && head->face->mouth.size()==2 &&
              head->face->mouth[0]==1 && head->face->mouth[1]==0,"the face profile must name the head's targets");
    };
  face(R"("hero/head.face.json")",true);
  for(const auto* invalid:{R"("../characters/hero/head.face.json")",R"("hero/../hero/head.face.json")",R"("hero/head.glb")",
                           R"("")",R"(1)",R"("hero/missing.face.json")",R"("hero/bad.face.json")"})
    face(invalid,false);
  {
    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> json(buffer);
    const auto absolute=(root/"hero/head.face.json").string();
    json.String(absolute.data(),rapidjson::SizeType(absolute.size()));
    face({buffer.GetString(),buffer.GetSize()},false);
  }
  std::filesystem::remove(root/"characters.json");
  }

void checkCensus(const Fixture& fixture, bool own, uint64_t expectedOpens) {
  const auto document = fixture.census();
  uint64_t originalOpens = 0;
  uint64_t replacementOpens = 0;
  uint64_t baseOpens = 0;
  for(const auto& item:document["files"].GetArray()) {
    if(std::string_view(item["name"].GetString())=="OWN_MESH.MRM") {
      require(std::string_view(item["kind"].GetString())=="mesh","original MRM census kind must be mesh");
      originalOpens += item["opens"].GetUint64();
      }
    }
  for(const auto& item:document["replacements"].GetArray()) {
    require(std::string_view(item["name"].GetString())=="OWN_MESH.MRM","mesh census must use the original visual name");
    const auto kind=std::string_view(item["kind"].GetString());
    if(kind=="basemesh") {
      require(std::string_view(item["replacement"].GetString())=="base/meshes/OWN_MESH.glb",
              "base census must name the converted original mesh");
      baseOpens += item["opens"].GetUint64();
      }
    else {
      require(kind=="mesh","content replacement census kind must be mesh");
      require(std::string_view(item["replacement"].GetString())=="meshes/test/own.glb",
              "replacement census must use its content-relative mesh path");
      replacementOpens += item["opens"].GetUint64();
      }
    }
  require(originalOpens==0,"runtime geometry must never open the original MRM");
  require(baseOpens==(own ? 0 : expectedOpens),"fallback must use the original geometry from the base");
  require(replacementOpens==(own ? expectedOpens : 0),"only successful GLB loads may count as replacements");
  }

void chunk(std::vector<uint8_t>& bytes, uint16_t type, const std::vector<uint8_t>& body = {}) {
  bytes.push_back(uint8_t(type));
  bytes.push_back(uint8_t(type>>8));
  word(bytes,uint32_t(body.size()));
  bytes.insert(bytes.end(),body.begin(),body.end());
  }

void shortWord(std::vector<uint8_t>& bytes, uint16_t value) {
  bytes.push_back(uint8_t(value));
  bytes.push_back(uint8_t(value>>8));
  }

struct ModelOptions {
  bool twoAttachments = false;
  bool softSkin = false;
  bool reflected = false;
  bool scaled = false;
  };

zenkit::ModelHierarchy modelFiles(const Fixture& fixture, const ModelOptions& options = {}) {
  zenkit::ModelHierarchy hierarchy {};
  hierarchy.nodes.resize(options.twoAttachments ? 3 : 2);
  hierarchy.nodes[0] = {-1,options.twoAttachments ? "BIP01 CHEST_BIG_0" : "ZM_TEST_BENCH",zenkit::Mat4::identity()};
  hierarchy.nodes[0].transform[0][0] = options.reflected ? 1.f : -1.f;
  hierarchy.nodes[0].transform[2][2] = -1.f;
  if(options.scaled) {
    hierarchy.nodes[0].transform[0][0] *= 2.f;
    hierarchy.nodes[0].transform[1][1] *= 3.f;
    hierarchy.nodes[0].transform[2][2] *= 4.f;
    }
  hierarchy.nodes[1] = {0,"ZS_POS0",zenkit::Mat4::identity()};
  hierarchy.nodes[1].transform[3] = {7,8,9,1};
  if(options.twoAttachments) {
    hierarchy.nodes[2] = {0,"BIP01 CHEST_BIG_1",zenkit::Mat4::identity()};
    auto& lid = hierarchy.nodes[2].transform;
    lid[1] = {0,0,1,0};
    lid[2] = {0,-1,0,0};
    lid[3] = {0,50.1f,29.58f,1};
    }
  hierarchy.root_translation = {11,22,33};
  hierarchy.bbox = {{-500,-100,-500},{500,700,500}};
  hierarchy.collision_bbox = hierarchy.bbox;
  hierarchy.checksum = 42;
  std::vector<std::byte> hierarchyBytes;
  auto writer = zenkit::Write::to(&hierarchyBytes);
  hierarchy.save(writer.get());
  writer.reset();

  // Reuse the normalized synthetic MRM section. ModelMesh::save in this
  // vendored ZenKit omits the soft-skin count and joins attachment sections
  // into one chunk, so emit the tiny model container explicitly.
  std::ifstream original(fixture.root/"_work/OWN_MESH.MRM",std::ios::binary);
  std::vector<uint8_t> proto{std::istreambuf_iterator<char>(original),std::istreambuf_iterator<char>()};
  require(proto.size()>12,"synthetic model attachment must contain a proto mesh");
  proto.resize(proto.size()-6); // MRM END is not part of the attachment.
  std::vector<uint8_t> model,body;
  word(body,0x04030506);
  chunk(model,0xD000,body);
  body.clear();
  shortWord(body,options.twoAttachments ? 2 : 1);
  const std::array<const char*,2> names = {hierarchy.nodes[0].name.c_str(),"BIP01 CHEST_BIG_1"};
  for(size_t i=0;i<(options.twoAttachments ? 2u : 1u);++i) {
    const auto* name = names[i];
    body.insert(body.end(),name,name+std::strlen(name));
    body.push_back('\n');
    }
  chunk(model,0xD020,body);
  model.insert(model.end(),proto.begin(),proto.end());
  if(options.twoAttachments)
    model.insert(model.end(),proto.begin(),proto.end());
  body.clear();
  word(body,hierarchy.checksum);
  shortWord(body,options.softSkin ? 1 : 0);
  if(options.softSkin) {
    std::vector<uint8_t> version;
    word(version,4);
    chunk(body,0xE100,version);
    body.insert(body.end(),proto.begin(),proto.end());
    std::vector<uint8_t> weights,skin;
    const std::array<zenkit::Vec3,3> positions = {{{10,20,30},{14,20,30},{10,25,30}}};
    for(const auto& position:positions) {
      word(weights,1);
      real(weights,1.f);
      real(weights,position.x); real(weights,position.y); real(weights,position.z);
      weights.push_back(0);
      }
    word(skin,uint32_t(weights.size()));
    skin.insert(skin.end(),weights.begin(),weights.end());
    word(skin,0); // No separate wedge-normal table.
    shortWord(skin,1);
    word(skin,0); // All vertices follow the root.
    for(float value:{12.f,22.5f,30.f,1.f,0.f,0.f,0.f,1.f,0.f,0.f,0.f,1.f,2.f,2.5f,0.f})
      real(skin,value);
    shortWord(skin,0); // No child oriented boxes.
    chunk(body,0xB1FF,skin);
    chunk(body,0xE110);
    }
  chunk(model,0xD030,body);
  chunk(model,0xD040);

  const auto writeBytes = [](const std::filesystem::path& path, const auto& bytes) {
    std::ofstream out(path,std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));
    require(bool(out),"synthetic model fixture must be writable");
    };
  writeBytes(fixture.root/"_work/OWN_MODEL.MDH",hierarchyBytes);
  writeBytes(fixture.root/"_work/OWN_MODEL.MDM",model);
  std::vector<uint8_t> mdl;
  for(const auto value:hierarchyBytes)
    mdl.push_back(std::to_integer<uint8_t>(value));
  mdl.insert(mdl.end(),model.begin(),model.end());
  writeBytes(fixture.root/"_work/OWN_MODEL.MDL",mdl);

  auto reader = zenkit::Read::from(fixture.root/"_work/OWN_MODEL.MDL");
  zenkit::Model restored;
  restored.load(reader.get());
  require(restored.hierarchy.nodes.size()==hierarchy.nodes.size() &&
          restored.hierarchy.nodes[1].name=="ZS_POS0" &&
          restored.mesh.attachments.size()==(options.twoAttachments ? 2u : 1u) &&
          restored.mesh.meshes.size()==(options.softSkin ? 1u : 0u),
          "synthetic MDL hierarchy, attachments and soft skins must roundtrip");
  for(const auto& item:restored.mesh.attachments)
    require(item.second.positions.size()==3 && item.second.sub_meshes[0].mat.texture=="ORIGINAL.TGA",
            "synthetic model attachment must retain the original triangle");
  for(size_t node=0;node<hierarchy.nodes.size();++node)
    for(unsigned col=0;col<4;++col)
      for(unsigned row=0;row<4;++row)
        require(close(restored.hierarchy.nodes[node].transform[col][row],hierarchy.nodes[node].transform[col][row]),
                "synthetic model fixture must roundtrip every bind matrix component");
  return hierarchy;
  }

void sameMatrix(const Tempest::Matrix4x4& a, const Tempest::Matrix4x4& b, std::string_view message) {
  for(int i=0;i<4;++i)
    for(int j=0;j<4;++j)
      require(close(a.at(i,j),b.at(i,j)),message);
  }

bool samePoint(const Tempest::Vec3& a, const Tempest::Vec3& b) {
  return close(a.x,b.x) && close(a.y,b.y) && close(a.z,b.z);
  }

std::array<Tempest::Vec3,3> modelGlbPoints(bool twoAttachments, size_t node) {
  if(!twoAttachments)
    return {{{-100,200,300},{-400,200,300},{-100,600,300}}};
  // Independent expectations: parent translation (2,3,4) m; the lid also
  // has its own Y=90 degree matrix and translation (1,2,3) m. Then X mirror
  // and metres -> centimetres, without consulting either production loader.
  if(node==0)
    return {{{-300,500,700},{-600,500,700},{-300,900,700}}};
  return {{{-600,700,600},{-600,700,300},{-600,1100,600}}};
  }

void modelCensus(const Fixture& fixture, std::string_view file, bool replaced, bool hierarchyOpened) {
  const auto document = fixture.census();
  uint64_t originalOpens = 0;
  for(const auto& item:document["files"].GetArray()) {
    const auto name=std::string_view(item["name"].GetString());
    const auto ext=std::filesystem::path(name).extension();
    if(ext==".MRM" || ext==".MDH" || ext==".MDM" || ext==".MDL")
      originalOpens+=item["opens"].GetUint64();
    }
  require(originalOpens==0,"model replacement must read hierarchy and attachment names from the base");
  bool baseModel = false,baseHierarchy = false;
  size_t meshReplacements = 0;
  for(const auto& item:document["replacements"].GetArray()) {
    const auto kind=std::string_view(item["kind"].GetString());
    const auto name=std::string_view(item["name"].GetString());
    if(kind=="basemodel") {
      require(item["opens"].GetUint64()==1,"each selected model record must be loaded once");
      require(std::string_view(item["replacement"].GetString())=="base/models/"+std::string(name)+".json",
              "model base census must name the converted source record");
      if(name==file) baseModel=true;
      if(name=="OWN_MODEL.MDH") baseHierarchy=true;
      continue;
      }
    if(kind!="mesh")
      continue; // GPU fixtures also replace the named material's albedo.
    ++meshReplacements;
    require(std::string_view(item["name"].GetString())==file && item["opens"].GetUint64()==1 &&
            std::string_view(item["replacement"].GetString())=="meshes/test/own.glb",
            "model replacement census must name the MDL or MDM mesh file and content-relative GLB");
    }
  require(baseModel,"model geometry and hierarchy must load from the selected base record");
  require(baseHierarchy==hierarchyOpened,"paired MDH must load from the base only when needed for replacement");
  require(meshReplacements==(replaced ? 1u : 0u),"only successful model replacement may enter census once");
  }

void modelGeometry(const ProtoMesh& proto, const zenkit::ModelHierarchy& hierarchy,
                   bool own, const ModelOptions& options = {}, bool skeletonExpected = true) {
  require(proto.attach.size()==(options.twoAttachments ? 2u : 1u),"model must retain its attachment count");
  require(proto.skined.size()==(options.softSkin ? 1u : 0u),"model must retain its original soft skins on fallback");
  const Skeleton expected(asset::fromZenKit(hierarchy),nullptr,"OWN_MODEL.MDL");
  require((proto.skeleton!=nullptr)==skeletonExpected,"model must retain its original hierarchy-loading behavior");
  if(skeletonExpected) {
    require(proto.nodes.size()==expected.nodes.size() && proto.skeleton->nodes.size()==expected.nodes.size(),
            "replacement must preserve every original model node");
    require(samePoint(proto.skeleton->rootTr,{11,22,33}),"replacement must preserve nonzero root_translation");
    for(size_t i=0;i<proto.nodes.size();++i) {
      require(proto.skeleton->nodes[i].name==expected.nodes[i].name && proto.nodes[i].parentId==expected.nodes[i].parent,
              "replacement must preserve node names and parents");
      sameMatrix(proto.nodes[i].transform,expected.nodes[i].tr,"replacement must preserve original local node transforms");
      sameMatrix(proto.skeleton->tr[i],expected.tr[i],"replacement must preserve accumulated bind transforms");
      }
    require(proto.pos.size()==1 && proto.pos[0].name=="ZS_POS0" && proto.pos[0].node==1,
            "replacement must preserve the interactive seating node");
    sameMatrix(proto.pos[0].transform,expected.nodes[1].tr,"ZS_POS0 transform must remain the original one");
    }
  for(size_t node:{0u,2u}) {
    if(node==2 && !options.twoAttachments)
      continue;
    const auto found = std::find_if(proto.attach.begin(),proto.attach.end(),[&](const auto& item) {
      return item.name==hierarchy.nodes[node].name;
      });
    require(found!=proto.attach.end(),"model must retain each attachment name");
    const size_t attachId = size_t(found-proto.attach.begin());
    if(skeletonExpected)
      require(proto.nodes[node].attachId==attachId && found->hasNode,"each replacement must hang on the original node of its name");
    require(found->shape!=nullptr && found->sub.size()==1,"every attachment must retain its ordinary physics shape and surface");
    require(found->sub[0].texName==(own ? "OWN_TEST_BARREL_WOOD.TGA" : "ORIGINAL.TGA"),
            "every attachment must use the selected geometry's material name");
    require(proto.attachPoints.size()==proto.attach.size() && proto.attachPoints[attachId].size()==3,
            "hit-zone source must use each selected attachment's three vertices");
    const std::array<Tempest::Vec3,3> original = {{{10,20,30},{14,20,30},{10,25,30}}};
    const auto glb = modelGlbPoints(options.twoAttachments,node);
    for(auto point:proto.attachPoints[attachId]) {
      if(own)
        expected.tr[node].project(point);
      const auto& target = own ? glb : original;
      const bool matches = std::any_of(target.begin(),target.end(),[&](auto value) { return samePoint(point,value); });
      if(!matches) {
        std::cerr << "attachment " << found->name << " actual=(" << point.x << ',' << point.y << ',' << point.z << ") expected=";
        for(const auto& value:target)
          std::cerr << '(' << value.x << ',' << value.y << ',' << value.z << ')';
        std::cerr << '\n';
        }
      require(matches,
              "each attachment's global bind vertices must match its own GLB node, or unchanged fallback");
      }
    if(own) {
      require(proto.nodePoints[node].size()==3,"hit zones at each attachment node must use replacement geometry");
      for(const auto& point:proto.nodePoints[node])
        require(std::any_of(proto.attachPoints[attachId].begin(),proto.attachPoints[attachId].end(),
                           [&](auto value) { return samePoint(point,value); }),"node hit-zone points must come from its own replacement attachment");
      auto inverse = expected.tr[node];
      inverse.inverse();
      auto minimum = glb[0],maximum = glb[0];
      inverse.project(minimum);
      maximum = minimum;
      for(auto point:glb) {
        inverse.project(point);
        minimum.x = std::min(minimum.x,point.x); minimum.y = std::min(minimum.y,point.y); minimum.z = std::min(minimum.z,point.z);
        maximum.x = std::max(maximum.x,point.x); maximum.y = std::max(maximum.y,point.y); maximum.z = std::max(maximum.z,point.z);
        }
      require(samePoint(found->bbox.bbox[0],minimum) && samePoint(found->bbox.bbox[1],maximum),
              "every replacement attachment's bounds must be recomputed in its own node's local space");
      }
    }
  }

void modelCases(const Fixture& fixture) {
  glbFile(fixture.root/"meshes/test/own.glb");
  auto hierarchy = modelFiles(fixture);
  const auto load = [&](std::string_view visual, std::string_view file, bool own,
                        const ModelOptions& options = {}, bool skeletonExpected = true) {
    Resources resources;
    fixture.mount();
    const auto* proto = Resources::loadMesh(visual);
    require(proto!=nullptr,"synthetic MOB model must load through real Resources");
    modelGeometry(*proto,hierarchy,own,options,skeletonExpected);
    modelCensus(fixture,file,own,own && file=="OWN_MODEL.MDM");
    };
  std::filesystem::remove(fixture.root/"meshes/meshes.json");
  load("OWN_MODEL.MDL","OWN_MODEL.MDL",false);
  load("OWN_MODEL.MDM","OWN_MODEL.MDM",false,{},false);
  fixture.index("{}");
  load("OWN_MODEL.MDL","OWN_MODEL.MDL",false);
  load("OWN_MODEL.ASC","OWN_MODEL.MDM",false,{},false);
  fixture.index(R"({"own_model":{"glb":"test/own.glb"}})");
  load("OWN_MODEL.MDL","OWN_MODEL.MDL",true);
  // MDS itself needs Gothic::inst() before Resources can load its animation.
  // Constructing Gothic also mounts a game installation and loads settings;
  // exercise the shared model-replacement function through isolated MDH+MDM
  // fixtures instead, without making this unit test depend on installed data.
  load("OWN_MODEL.MDM","OWN_MODEL.MDM",true);
  load("OWN_MODEL.ASC","OWN_MODEL.MDM",true);
  GlbOptions badColor;
  badColor.invalidColor = true;
  glbFile(fixture.root/"meshes/test/own.glb",badColor);
  load("OWN_MODEL.MDL","OWN_MODEL.MDL",true);
  for(const auto options:{ModelOptions{true,false},ModelOptions{false,true}}) {
    hierarchy = modelFiles(fixture,options);
    load("OWN_MODEL.MDL","OWN_MODEL.MDL",false,options);
    }
  hierarchy = modelFiles(fixture);
  textFile(fixture.root/"meshes/test/own.glb","broken model replacement");
  load("OWN_MODEL.MDL","OWN_MODEL.MDL",false);

  const ModelOptions multi {true,false};
  hierarchy = modelFiles(fixture,multi);
  GlbOptions named;
  named.nodeNames = {"BIP01 CHEST_BIG_0","BIP01 CHEST_BIG_1"};
  glbFile(fixture.root/"meshes/test/own.glb",named);
  load("OWN_MODEL.MDL","OWN_MODEL.MDL",true,multi);
  load("OWN_MODEL.MDM","OWN_MODEL.MDM",true,multi);
  load("OWN_MODEL.ASC","OWN_MODEL.MDM",true,multi);
  badColor.nodeNames = named.nodeNames;
  glbFile(fixture.root/"meshes/test/own.glb",badColor);
  load("OWN_MODEL.MDL","OWN_MODEL.MDL",true,multi);
  std::filesystem::remove(fixture.root/"meshes/meshes.json");
  load("OWN_MODEL.MDL","OWN_MODEL.MDL",false,multi);
  load("OWN_MODEL.MDM","OWN_MODEL.MDM",false,multi,false);
  fixture.index("{}");
  load("OWN_MODEL.MDL","OWN_MODEL.MDL",false,multi);
  load("OWN_MODEL.MDM","OWN_MODEL.MDM",false,multi,false);
  fixture.index(R"({"own_model":{"glb":"test/own.glb"}})");

  struct RejectionLog {
    std::vector<std::string> errors;
    RejectionLog() {
      Tempest::Log::setOutputCallback([this](Tempest::Log::Mode mode, const char* text) {
        if(mode==Tempest::Log::Error)
          errors.emplace_back(text);
        });
      }
    ~RejectionLog() { Tempest::Log::setOutputCallback({}); }
    } log;
  const auto rejected = [&](const GlbOptions& glb, std::string_view reason, const ModelOptions& model = ModelOptions{true,false}) {
    hierarchy = modelFiles(fixture,model);
    glbFile(fixture.root/"meshes/test/own.glb",glb);
    for(const auto* visual:{"OWN_MODEL.MDL","OWN_MODEL.MDM"}) {
      log.errors.clear();
      load(visual,visual,false,model,std::string_view(visual)=="OWN_MODEL.MDL");
      require(std::any_of(log.errors.begin(),log.errors.end(),[&](const auto& error) {
        return error.find("meshes: unable to replace")!=std::string::npos &&
               error.find(visual)!=std::string::npos && error.find(reason)!=std::string::npos;
        }),"model rejection must log an error naming its visual and explaining the reason");
      }
    };
  auto invalid = named;
  invalid.nodeNames.pop_back();
  rejected(invalid,"missing mesh node");
  invalid = named;
  invalid.nodeNames.push_back("EXTRA_ATTACHMENT");
  rejected(invalid,"unknown mesh node");
  invalid = named;
  invalid.nodeNames[1] = "bip01 chest_big_1";
  rejected(invalid,"unknown mesh node");
  invalid = named;
  invalid.nodeNames[1] = invalid.nodeNames[0];
  rejected(invalid,"duplicate mesh node");
  invalid = named;
  invalid.nodeNames[1].clear();
  rejected(invalid,"empty attachment name");
  rejected({},"empty attachment name");
  rejected(named,"soft-skin",ModelOptions{true,true});
  glbFile(fixture.root/"meshes/test/own.glb");
  }

void modelGpuGeometry(const Fixture& fixture, Tempest::Device& device, std::string_view visual,
                      const zenkit::ModelHierarchy& hierarchy, const std::filesystem::path& glb, bool reflected, bool mask = false) {
  const auto* proto = Resources::loadMesh(visual);
  const bool multi = hierarchy.nodes.size()==3;
  require(proto!=nullptr && proto->attach.size()==(multi ? 2u : 1u) && proto->nodes.size()==hierarchy.nodes.size(),
          "GPU model replacement must retain its original hierarchy and attachment");
  const auto source = multi ? asset::StaticMesh{} : loadGltfMesh(glb);
  const Skeleton expected(asset::fromZenKit(hierarchy),nullptr,visual);
  for(size_t attachId=0;attachId<proto->attach.size();++attachId) {
    const auto& attachment = proto->attach[attachId];
    const size_t node = expected.findNode(attachment.name);
    require(node<proto->nodes.size(),"GPU attachment must have an original node of its exact name");
    require(attachment.shape!=nullptr && attachment.sub.size()==1 && attachment.hasNode && proto->nodes[node].attachId==attachId,
            "GPU model replacement must retain each shape, surface and original attachment node");
    std::vector<Resources::Vertex> vertices(attachment.vbo.size());
    std::vector<uint32_t> indices(attachment.ibo.size());
    require(!vertices.empty() && !indices.empty(),"GPU model fixture must upload real vertices and triangle indices");
    device.readBytes(attachment.vbo,vertices.data(),vertices.size()*sizeof(vertices[0]));
    device.readBytes(attachment.ibo,indices.data(),indices.size()*sizeof(indices[0]));
    const auto& global = expected.tr[node];
    const auto sourceNormal = multi ? (node==0 ? asset::Vec3{0,0,1} : asset::Vec3{-1,0,0}) :
                                     source.sub_meshes[0].wedges[0].normal;
    const auto points = modelGlbPoints(multi,node);
    Tempest::Vec3 localNormal {
      global.at(0,0)*sourceNormal.x+global.at(0,1)*sourceNormal.y+global.at(0,2)*sourceNormal.z,
      global.at(1,0)*sourceNormal.x+global.at(1,1)*sourceNormal.y+global.at(1,2)*sourceNormal.z,
      global.at(2,0)*sourceNormal.x+global.at(2,1)*sourceNormal.y+global.at(2,2)*sourceNormal.z};
    const float length = std::sqrt(localNormal.x*localNormal.x+localNormal.y*localNormal.y+localNormal.z*localNormal.z);
    localNormal *= 1.f/length;
    size_t triangles = 0;
    for(size_t i=0;i+2<indices.size();i+=3) {
      const auto& a = vertices.at(indices[i]);
      const auto& b = vertices.at(indices[i+1]);
      const auto& c = vertices.at(indices[i+2]);
      Tempest::Vec3 cross {
        (b.pos[1]-a.pos[1])*(c.pos[2]-a.pos[2])-(b.pos[2]-a.pos[2])*(c.pos[1]-a.pos[1]),
        (b.pos[2]-a.pos[2])*(c.pos[0]-a.pos[0])-(b.pos[0]-a.pos[0])*(c.pos[2]-a.pos[2]),
        (b.pos[0]-a.pos[0])*(c.pos[1]-a.pos[1])-(b.pos[1]-a.pos[1])*(c.pos[0]-a.pos[0])};
      if(cross.x==0.f && cross.y==0.f && cross.z==0.f)
        continue;
      ++triangles;
      std::array<Tempest::Vec3,3> world;
      for(size_t j=0;j<3;++j) {
        const auto& vertex = vertices.at(indices[i+j]);
        const Tempest::Vec3 normal {vertex.norm[0],vertex.norm[1],vertex.norm[2]};
        if(!samePoint(normal,localNormal))
          std::cerr << attachment.name << " normal actual=(" << normal.x << ',' << normal.y << ',' << normal.z
                    << ") expected=(" << localNormal.x << ',' << localNormal.y << ',' << localNormal.z << ")\n";
        require(samePoint(normal,localNormal),"attachment normals must use the normalized transpose of global bind linear transform");
        const float localDot = cross.x*normal.x+cross.y*normal.y+cross.z*normal.z;
        require(localDot<0.f,"attachment front face dot="+std::to_string(localDot)+", expected <0 including a negative bind determinant");
        world[j] = {vertex.pos[0],vertex.pos[1],vertex.pos[2]};
        global.project(world[j]);
        const bool matches = multi ? std::any_of(points.begin(),points.end(),[&](auto point) {
          return samePoint(world[j],point);
          }) : std::any_of(source.positions.begin(),source.positions.end(),[&](auto point) {
          return samePoint(world[j],{point.x,point.y,point.z});
          });
        if(!matches)
          std::cerr << attachment.name << " uploaded world actual=(" << world[j].x << ',' << world[j].y << ',' << world[j].z << ")\n";
        require(matches,"uploaded vertices after their own global bind transform must coincide with their own GLB node");
        }
      const auto edge1 = world[1]-world[0],edge2 = world[2]-world[0];
      const float dot = (edge1.y*edge2.z-edge1.z*edge2.y)*sourceNormal.x+
                        (edge1.z*edge2.x-edge1.x*edge2.z)*sourceNormal.y+
                        (edge1.x*edge2.y-edge1.y*edge2.x)*sourceNormal.z;
      require(reflected ? dot>0.f : dot<0.f,"global triangle winding dot="+std::to_string(dot)+", expected "+(reflected ? ">0" : "<0"));
      }
    require(triangles==1,"GPU fixture must retain exactly the original GLB triangle without meshlet padding");
    require(attachment.sub[0].material.alpha==(mask ? Material::AlphaTest : Material::Solid),
            "model replacement must retain explicit OPAQUE/MASK policy despite transparent BC1 albedo");
    require(attachment.sub[0].material.tex!=nullptr,"model attachment must resolve its named material through materials.json");
    }
  const auto census = fixture.census();
  bool replaced = false;
  for(const auto& item:census["replacements"].GetArray())
    if(std::string_view(item["name"].GetString())==visual)
      replaced = std::string_view(item["kind"].GetString())=="mesh";
  require(replaced,"GPU model replacement must be recorded as mesh in census");
  }

void multiModelGpuCases(const Fixture& fixture, Tempest::Device& device) {
  fixture.index(R"({"own_model":{"glb":"test/own.glb"}})");
  for(const auto options:{ModelOptions{true,false},ModelOptions{true,false,true,true}}) {
    const auto hierarchy = modelFiles(fixture,options);
    for(const auto* visual:{"OWN_MODEL.MDL","OWN_MODEL.MDM"}) {
      const bool paired = std::string_view(visual)=="OWN_MODEL.MDM";
      GlbOptions named;
      named.nodeNames = {"BIP01 CHEST_BIG_0","BIP01 CHEST_BIG_1"};
      named.alpha = paired ? "MASK" : "OPAQUE";
      glbFile(fixture.root/"meshes/test/own.glb",named);
      Resources resources(device);
      Shaders shaders;
      shaders.waitCompiler();
      fixture.mount();
      const auto* proto = Resources::loadMesh(visual);
      require(proto!=nullptr,"multi-attachment GPU model must load through real Resources");
      modelGeometry(*proto,hierarchy,true,options);
      modelGpuGeometry(fixture,device,visual,hierarchy,fixture.root/"meshes/test/own.glb",options.reflected,paired);
      modelCensus(fixture,visual,true,paired);
      }
    }
  }

void resourcePaths(const Fixture& fixture, bool own) {
  Resources resources;
  fixture.mount();
  const auto heightInputs=Resources::wayHeightInputs("SMALL.ZEN");
  require(!heightInputs.baseFingerprint.empty() && !heightInputs.contentFingerprint.empty(),
          "way height inputs must be available before loading replacement geometry");
  const auto* proto = Resources::loadMesh("own_mesh.3ds");
  require(proto!=nullptr,"visual mesh must load");
  const auto* bounds = proto->bbox();
  require(close(bounds[0].x,own ? -400.f : 10.f) && close(bounds[1].x,own ? -100.f : 14.f),
          "ProtoMesh X bbox must use mirrored centimetres, or the unchanged original");
  require(close(bounds[0].y,own ? 200.f : 20.f) && close(bounds[1].y,own ? 600.f : 25.f),
          "ProtoMesh Y bbox must use centimetres, or the unchanged original");
  require(close(bounds[0].z,own ? 300.f : 30.f) && close(bounds[1].z,own ? 300.f : 30.f),
          "ProtoMesh Z bbox must use centimetres, or the unchanged original");
  require(proto->attach.size()==1 && proto->attach[0].shape!=nullptr,"visual must retain its collision shape");
  require(proto->attach[0].sub.size()==1,"visual must retain its material surface");
  require(proto->attach[0].sub[0].texName==(own ? "OWN_TEST_BARREL_WOOD.TGA" : "ORIGINAL.TGA"),
          "ProtoMesh must retain the selected mesh's texture name");
  require(!proto->points.empty(),"visual must provide hit-zone and hull points");
  for(const auto& point:proto->points)
    require(own ? point.x<=-100.f : point.x>=10.f,"hit-zone points must come from the selected mesh");

  const auto* emitter = Resources::loadEmiterMesh("OWN_MESH.3DS");
  require(emitter!=nullptr,"emitter must load the same selected mesh");
  const auto point = emitter->randCoord(.1f,nullptr);
  require(close(point.z,own ? 300.f : 30.f) && (own ? point.x<=-100.f : point.x>=10.f),
          "emitter coordinates must use the GLB, or the original on fallback");

  // This is also ClothVisual::loadGeometry's source, before its cloth processing.
  bool replaced = false;
  const auto source = Resources::loadVisualMesh("OWN_MESH.MRM",&replaced);
  require(replaced==own,"shared geometry loader must report replacement only on success");
  require(source.sub_meshes.size()==1,"shared cloth geometry source must load");
  require(source.sub_meshes[0].mat.texture==(own ? "OWN_TEST_BARREL_WOOD.TGA" : "ORIGINAL.TGA"),
          "shared loader must retain the selected texture");
  require(source.sub_meshes[0].mat.group==(own ? asset::MaterialGroup::WOOD : asset::MaterialGroup::STONE),
          "shared loader must retain the selected physical material group");
  require(close(source.bbox.min.x,own ? -400.f : 10.f),"cloth source must select the same geometry");
  checkCensus(fixture,own,3);
  require(Resources::wayHeightInputs("SMALL.ZEN").contentFingerprint==heightInputs.contentFingerprint,
          "loading replacement geometry must not change the way height input fingerprint");
  if(own) {
    const auto glb=fixture.root/"meshes/test/own.glb";
    const auto modified=std::filesystem::last_write_time(glb);
    std::filesystem::last_write_time(glb,modified+std::chrono::seconds(1));
    const auto changed=Resources::wayHeightInputs("SMALL.ZEN");
    std::filesystem::last_write_time(glb,modified);
    require(changed.contentFingerprint.empty(),
            "changed GLB metadata must disable way height caching for stale Resources");
    }
  }

void frontFaces(const asset::StaticMesh& mesh) {
  size_t triangles = 0;
  // Original NW_HARBOUR_BARREL_01.MRM: 180/180 wedge normals in 60 triangles
  // have negative dot(cross(edge1,edge2), normal). PackedMesh retains winding;
  // PhysicVbo swaps indices 1/2 for Jolt. Keep glTF order after the X mirror,
  // reversing only for a negative node WORLD determinant (approved convention).
  for(const auto& surface:mesh.sub_meshes) {
    for(const auto& triangle:surface.triangles) {
      ++triangles;
      const auto& a = mesh.positions[surface.wedges[triangle.wedges[0]].index];
      const auto& b = mesh.positions[surface.wedges[triangle.wedges[1]].index];
      const auto& c = mesh.positions[surface.wedges[triangle.wedges[2]].index];
      const float nx = (b.y-a.y)*(c.z-a.z)-(b.z-a.z)*(c.y-a.y);
      const float ny = (b.z-a.z)*(c.x-a.x)-(b.x-a.x)*(c.z-a.z);
      const float nz = (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
      for(uint16_t wedge:triangle.wedges) {
        const auto& normal = surface.wedges[wedge].normal;
        require(nx*normal.x+ny*normal.y+nz*normal.z<0.f,
                "every converted triangle must match the original MRM front-face convention");
        }
      }
    }
  require(triangles>0,"front-face fixture must contain real triangles");
  PackedMesh packed(mesh,PackedMesh::PK_Visual);
  for(size_t i=0;i<packed.indices.size();i+=3) {
    const auto& a = packed.vertices[packed.indices[i]];
    const auto& b = packed.vertices[packed.indices[i+1]];
    const auto& c = packed.vertices[packed.indices[i+2]];
    const float nx = (b.pos[1]-a.pos[1])*(c.pos[2]-a.pos[2])-(b.pos[2]-a.pos[2])*(c.pos[1]-a.pos[1]);
    const float ny = (b.pos[2]-a.pos[2])*(c.pos[0]-a.pos[0])-(b.pos[0]-a.pos[0])*(c.pos[2]-a.pos[2]);
    const float nz = (b.pos[0]-a.pos[0])*(c.pos[1]-a.pos[1])-(b.pos[1]-a.pos[1])*(c.pos[0]-a.pos[0]);
    if(nx==0.f && ny==0.f && nz==0.f)
      continue; // Meshlet padding is degenerate.
    require(nx*a.norm[0]+ny*a.norm[1]+nz*a.norm[2]<0.f,"PackedMesh must preserve MRM front faces");
    }
  }

void generatedBarrel(const Fixture& fixture) {
  const auto output = fixture.root/"generated-barrel";
  const pid_t child = fork();
  require(child>=0,"generator subprocess must start");
  if(child==0) {
    execlp("python3","python3",GOTHIC_TEST_BARREL_SCRIPT,output.c_str(),static_cast<char*>(nullptr));
    _exit(127);
    }
  int status = 0;
  require(waitpid(child,&status,0)==child,"generator subprocess must finish");
  require(WIFEXITED(status) && WEXITSTATUS(status)==0,"actual test barrel generator must succeed");
  const auto mesh = loadGltfMesh(output/"meshes/test/nw_harbour_barrel_01.glb");
  frontFaces(mesh);
  require(mesh.sub_meshes.size()==1 && mesh.sub_meshes[0].mat.texture=="OWN_TEST_BARREL_WOOD.TGA" &&
          mesh.sub_meshes[0].mat.group==asset::MaterialGroup::WOOD,
          "actual generated barrel must use the shared wood material and physical group");
  }

void converterCases(const Fixture& fixture) {
  const auto path = fixture.root/"meshes/test/converter.glb";
  for(uint32_t indexType:{5121u,5123u,5125u}) {
    GlbOptions options;
    options.indexType = indexType;
    glbFile(path,options);
    const auto mesh = loadGltfMesh(path);
    require(mesh.positions.size()==3 && mesh.sub_meshes.size()==1,"all unsigned index widths must load");
    require(mesh.sub_meshes[0].triangles.size()==1,"index accessors must retain one triangle");
    frontFaces(mesh);
    const auto& wedge = mesh.sub_meshes[0].wedges[0];
    require(close(wedge.normal.z,1.f),"converted normal must point +Z");
    require(close(wedge.texture.x,.125f) && close(wedge.texture.y,.25f),"UVs must remain unchanged");
    }
  GlbOptions options;
  options.indexed = false;
  options.uv = false;
  glbFile(path,options);
  auto mesh = loadGltfMesh(path);
  require(mesh.sub_meshes[0].triangles.size()==1,"non-indexed triangles must load");
  for(const auto& wedge:mesh.sub_meshes[0].wedges)
    require(close(wedge.texture.x,0.f) && close(wedge.texture.y,0.f),"missing UVs must default to zero");
  frontFaces(mesh);

  for(bool mirrored:{false,true}) {
    options = {};
    options.transformed = true;
    options.mirrored = mirrored;
    glbFile(path,options);
    mesh = loadGltfMesh(path);
    require(close(mesh.bbox.min.x,mirrored ? 400.f : -1000.f) &&
            close(mesh.bbox.max.x,mirrored ? 1000.f : -400.f) &&
            close(mesh.bbox.min.y,1200.f) && close(mesh.bbox.max.y,2400.f) &&
            close(mesh.bbox.min.z,2400.f) && close(mesh.bbox.max.z,2400.f),
            "child translation and parent scale must compose before axis and unit conversion");
    frontFaces(mesh);
    }
  options = {};
  options.transformed = true;
  options.rotated = true;
  glbFile(path,options);
  mesh = loadGltfMesh(path);
  frontFaces(mesh);
  for(const auto& wedge:mesh.sub_meshes[0].wedges)
    require(close(wedge.normal.x,0.f) && close(wedge.normal.y,-.8f) && close(wedge.normal.z,.6f),
            "normal must use the inverse transpose of the composed rotation and nonuniform scale");
  const std::array<std::pair<const char*,asset::MaterialGroup>,6> groups = {{
      {"UNDEF",asset::MaterialGroup::UNDEFINED},{"METAL",asset::MaterialGroup::METAL},
      {"STONE",asset::MaterialGroup::STONE},{"WOOD",asset::MaterialGroup::WOOD},
      {"EARTH",asset::MaterialGroup::EARTH},
      {"SNOW",asset::MaterialGroup::SNOW}}};
  for(const auto& group:groups) {
    options = {};
    options.group = group.first;
    options.texture = "NAMED_TEXTURE.TGA";
    glbFile(path,options);
    mesh = loadGltfMesh(path);
    require(mesh.sub_meshes[0].mat.group==group.second,"extras.group values must map to Gothic groups");
    require(mesh.sub_meshes[0].mat.texture=="NAMED_TEXTURE.TGA","existing texture extension must remain unchanged");
    }
  options = {};
  options.group = "WATER";
  options.alpha = "BLEND";
  glbFile(path,options);
  mesh = loadGltfMesh(path);
  require(mesh.sub_meshes[0].mat.group==asset::MaterialGroup::WATER &&
          mesh.sub_meshes[0].mat.alpha_func==asset::AlphaFunction::BLEND,
          "WATER with BLEND must load as a water surface");
  require(mesh.sub_meshes[0].mat.disable_collision,"a water surface must not collide");
  {
    Resources resources;
    fixture.mount();
    PackedMesh packed(mesh,PackedMesh::PK_Visual,true);
    ProtoMesh proto(std::move(packed),"WATER.MRM");
    require(proto.attach[0].sub[0].material.alpha==Material::Water,"WATER with BLEND must draw as engine water");
  }

  options = {};
  options.mixedAlpha = true;
  glbFile(path,options);
  mesh = loadGltfMesh(path);
  require(mesh.sub_meshes.size()==2,"OPAQUE and MASK surfaces must remain separate");
  require(mesh.sub_meshes[1].mat.group==asset::MaterialGroup::UNDEFINED,"missing group must default to UNDEF");
  Resources resources;
  fixture.mount();
  PackedMesh packed(mesh,PackedMesh::PK_Visual,true);
  ProtoMesh proto(std::move(packed),"MIXED.MRM");
  require(proto.attach[0].sub.size()==2,"mixed alpha fixture must produce both surfaces");
  require(proto.attach[0].sub[0].material.alpha==Material::Solid,"OPAQUE must disable its surface's alpha test");
  require(proto.attach[0].sub[1].material.alpha==Material::AlphaTest,"MASK must enable its surface's alpha test");

  options = {};
  options.positions = 65535;
  glbFile(path,options);
  mesh = loadGltfMesh(path);
  require(mesh.positions.size()==65535 && mesh.sub_meshes[0].wedges.size()==65535,
          "exactly 65535 positions and wedges must remain valid");
  options.splitColors = true;
  glbFile(path,options);
  mesh = loadGltfMesh(path);
  const auto& sub = mesh.sub_meshes.at(0);
  require(mesh.hasVertexColors && sub.wedges.size()==65535 && sub.triangles.size()==2,
          "disjoint indices must share a full wedge stream across colour changes");
  for(size_t i=0;i<3;++i) {
    const auto& blue = sub.wedges.at(sub.triangles[0].wedges[i]);
    const auto& white = sub.wedges.at(sub.triangles[1].wedges[i]);
    require(blue.index==i && blue.color==0xFFFF0000u && white.index==i+3 && white.color==0xFFFFFFFFu,
            "each triangle must keep its own indices and colours");
    }
  }

void invalidGlb(const Fixture& fixture, std::string_view name, const GlbOptions& options,
                std::string_view reason = {}) {
  const auto path = fixture.root/"meshes/test/own.glb";
  glbFile(path,options);
  bool rejected = false;
  try { loadGltfMesh(path); }
  catch(const std::runtime_error& error) {
    rejected = true;
    require(std::string_view(error.what()).size()>0,"GLB rejection must explain its reason");
    if(!reason.empty())
      require(std::string_view(error.what()).find(reason)!=std::string_view::npos,
              "GLB rejection must explain the unsupported material group");
    }
  require(rejected,"converter must reject "+std::string(name));
  fixture.index();
  resourcePaths(fixture,false);
  }

void rejectionCases(const Fixture& fixture) {
  fixture.index();
  textFile(fixture.root/"meshes/test/own.glb","broken glb");
  resourcePaths(fixture,false);
  std::filesystem::remove(fixture.root/"meshes/test/own.glb");
  resourcePaths(fixture,false);
  GlbOptions options;
  for(const auto* alpha:{"OPAQUE","MASK"}) {
    options = {};
    options.group = "WATER";
    options.alpha = alpha;
    invalidGlb(fixture,"WATER static material",options,"water belongs to extras.group WATER with alphaMode BLEND");
    }
  options = {};
  options.skin = true; invalidGlb(fixture,"skin",options);
  options = {}; options.alpha = "BLEND"; invalidGlb(fixture,"BLEND",options,"BLEND only to water");
  options = {}; options.normals = false; invalidGlb(fixture,"missing NORMAL",options);
  options = {}; options.external = true; invalidGlb(fixture,"external URI",options);
  options = {}; options.positions = 65536; invalidGlb(fixture,"more than 65535 positions",options);
  options = {}; options.positions = 32768; options.wedgeOverflow = true;
  invalidGlb(fixture,"more than 65535 wedges for one material",options);
  options = {}; options.sparse = true; invalidGlb(fixture,"sparse accessor",options);
  options = {}; options.morph = true; invalidGlb(fixture,"morph targets",options);
  options = {}; options.requiredExtension = true; invalidGlb(fixture,"required extension",options);
  options = {}; options.material = false; invalidGlb(fixture,"missing material",options);
  options = {}; options.namedMaterial = false; invalidGlb(fixture,"unnamed material",options);
  options = {}; options.texture = "OWN_TEST\\u0000BARREL"; invalidGlb(fixture,"NUL material name",options);
  }

void indexCases(const Fixture& fixture) {
  glbFile(fixture.root/"meshes/test/own.glb");
  std::filesystem::remove(fixture.root/"meshes/meshes.json");
  resourcePaths(fixture,false);
  fixture.index("{}");
  resourcePaths(fixture,false);
  fixture.index();
  setenv("JIVAT_CONTENT","",1);
  resourcePaths(fixture,false);
  setenv("JIVAT_CONTENT",fixture.root.c_str(),1);

  // All forbidden paths identify a readable GLB if validation is bypassed.
  fixture.indexPath((fixture.root/"meshes/test/own.glb").string());
  resourcePaths(fixture,false);
  for(const auto* path:{"../meshes/test/own.glb","test/../test/own.glb"}) {
    fixture.indexPath(path);
    resourcePaths(fixture,false);
    }
  glbFile(fixture.root/"meshes/test/own.MRM");
  fixture.indexPath("test/own.MRM");
  resourcePaths(fixture,false);
  fixture.index(R"({"OWN_MESH":{"glb":"test/own.glb\u0000suffix"}})");
  resourcePaths(fixture,false);
  fixture.index(R"({"OWN_MESH\u0000suffix":{"glb":"test/own.glb"}})");
  resourcePaths(fixture,false);
  fixture.index(R"({"invalid":{"glb":"../escape.glb"},"oWn_MeSh":{"glb":"test/own.glb"}})");
  resourcePaths(fixture,true);
  }

void alphaDdsFile(const std::filesystem::path& path, bool transparentBc1, bool dxt5 = false,
                  uint32_t side = 4, uint32_t mips = 1);

std::string impostorLevel(int px = 49) {
  return R"({"impostor":{"albedo":"test/atlas.dds","surface":"test/atlas.dds","orm":"test/atlas.dds"},"px":)"+
         std::to_string(px)+"}";
  }

// The switches are read once, so their settings and environment cases need fresh processes.
int levelSwitchChild(std::string_view mode) {
  Fixture fixture;
  const auto root=fixture.root.string();
  const char* args[]={"gothic-mesh-gltf-test","-g",root.c_str(),"-rt","0"};
  CommandLine commandLine(5,args);
  std::unique_ptr<Settings> settings;
  if(mode.starts_with("bough-")) {
    glbFile(fixture.root/"meshes/test/lod1.glb");
    fixture.index(mode!="bough-legacy" ?
      R"({"own_mesh":{"glb":"test/own.glb","levels":[{"glb":"test/lod1.glb","px":400}],"hierarchy":"test/missing.json"}})" :
      R"({"own_mesh":{"glb":"test/own.glb","levels":[{"glb":"test/lod1.glb","px":400}]}})");
    Resources resources;
    if(mode!="bough-legacy") {
      // The game indexes the content before it loads its settings.
      textFile(fixture.root/"system.ini", "");
      textFile(fixture.root/"user.ini", "[INTERNAL]\ntreeBoughLod=1\n");
      settings = std::make_unique<Settings>();
      settings->load((fixture.root/"system.ini").u16string(),(fixture.root/"user.ini").u16string());
      }
    fixture.mount();
    const auto* proto = Resources::loadMesh("own_mesh.3ds");
    require(TreeBough::enabled()==(mode!="bough-env-off"),"tree bough switch after settings load");
    require(proto!=nullptr && proto->attach.size()==1 && proto->attach[0].sub.size()==1,"plain level mesh loads");
    const auto& mesh = proto->attach[0];
    const auto& sub = mesh.sub[0];
    require(mesh.treeBough==nullptr && mesh.levelMeshlets(sub.iboOffset,sub.iboLength,0)==std::pair(0u,1u) &&
            mesh.levelMeshlets(sub.iboOffset,sub.iboLength,1)==std::pair(1u,1u) &&
            mesh.rtSlice(sub.iboOffset,sub.iboLength)==std::pair(sub.iboOffset+sub.iboLength,sub.iboLength),
            "missing or disabled hierarchy keeps the meshlet and ray ranges");
    return 0;
    }
  if(mode.starts_with("shadow-")) {
    textFile(fixture.root/"system.ini", "");
    const char* ini = "";
    float expectedNearPx = MeshLevels::ShadowNearDefaultPx;
    if(mode=="shadow-ini") {
      ini = "[INTERNAL]\nshadowLevels=0\nshadowLevelNearPx=600\n";
      expectedNearPx = 600.f;
      }
    if(mode=="shadow-env") {
      ini = "[INTERNAL]\nshadowLevelNearPx=600\n";
      expectedNearPx = 650.f;
      }
    textFile(fixture.root/"user.ini", ini);
    settings = std::make_unique<Settings>();
    settings->load((fixture.root/"system.ini").u16string(), (fixture.root/"user.ini").u16string());
    const bool  enabled = MeshLevels::shadowLevelsEnabled();
    const float nearPx  = MeshLevels::shadowNearPx();
    require(nearPx==expectedNearPx &&
            MeshLevels::pickShadow(4, 0, false, 700.f, 0, true, nearPx)==(mode=="shadow-default" ? 3 : 0),
            "the shadow selection must honor the default, INI and environment: "+std::string(mode));
    require(enabled==(mode=="shadow-default") && MeshLevels::pickShadow(4, 0, false, 700.f, 0, enabled, nearPx)==(enabled ? 3 : 0),
            "the shadow switch must affect only the shadow level: "+std::string(mode));
    return 0;
    }
  const bool impostorOnly = mode.starts_with("impostor-");
  if(mode.ends_with("-ini") || mode=="ini") {
    textFile(fixture.root/"system.ini","");
    textFile(fixture.root/"user.ini",impostorOnly ? "[INTERNAL]\nimpostors=0\n" : "[INTERNAL]\nmeshLevels=0\n");
    settings=std::make_unique<Settings>();
    settings->load((fixture.root/"system.ini").u16string(),(fixture.root/"user.ini").u16string());
    }
  glbFile(fixture.root/"meshes/test/lod1.glb");
  alphaDdsFile(fixture.root/"meshes/test/atlas.dds",false,true,MeshLevels::ImpostorAtlasSize,MeshLevels::ImpostorMipCount);
  fixture.index(R"({"own_mesh":{"glb":"test/own.glb","levels":[{"glb":"test/lod1.glb","px":400},)"+
                impostorLevel()+"]}}");
  Resources resources;
  fixture.mount();
  const auto* proto = Resources::loadMesh("own_mesh.3ds");
  require(MeshLevels::enabled()==impostorOnly,"mesh levels switch has the wrong state: "+std::string(mode));
  if(impostorOnly)
    require(!MeshLevels::impostorsEnabled(),"the impostor switch must be off: "+std::string(mode));
  require(proto!=nullptr && proto->attach.size()==1 && proto->attach[0].sub.size()==1,"the mesh must load");
  const auto& mesh = proto->attach[0];
  const auto& sub  = mesh.sub[0];
  require(mesh.impostor.px==0.f,"the impostor must be absent when switched off");
  const auto expected = impostorOnly ? std::pair(sub.iboOffset+sub.iboLength,sub.iboLength) :
                                       std::pair(sub.iboOffset,sub.iboLength);
  require(mesh.levels.size()==size_t(impostorOnly) && mesh.rtSlice(sub.iboOffset,sub.iboLength)==expected &&
          mesh.levelMeshlets(sub.iboOffset,sub.iboLength,1)==std::pair(uint32_t(impostorOnly),1u),
          "switching off the impostor must preserve the 3D levels and their ray geometry when enabled: "+std::string(mode));
  std::cout << "mesh detail switch " << mode << " leaves " << mesh.levels.size() << " 3D levels\n";
  return 0;
  }

// Runs levelSwitchChild in this test's binary anew; fork and exec only, so a thread of this process cannot hold a lock
void levelSwitchCase(std::string_view mode) {
#ifdef __APPLE__
  uint32_t size=0;
  _NSGetExecutablePath(nullptr,&size);
  std::vector<char> binary(size);
  require(_NSGetExecutablePath(binary.data(),&size)==0,"cannot locate the mesh test binary");
  const std::filesystem::path self(binary.data());
#else
  std::error_code error;
  const auto self = std::filesystem::read_symlink("/proc/self/exe",error);
  require(!error,"the switch's case needs this test's binary (/proc/self/exe)");
#endif
  std::vector<std::string> env;
  for(char** e=environ; *e!=nullptr; ++e) {
    const std::string_view v(*e);
    if(!v.starts_with("JIVAT_MESH_LEVELS=") && !v.starts_with("JIVAT_IMPOSTORS=") &&
       !v.starts_with("JIVAT_SHADOW_LEVELS=") && !v.starts_with("JIVAT_SHADOW_LEVEL_NEAR_PX=") &&
       !v.starts_with("JIVAT_TREE_BOUGH_LOD=") &&
       !v.starts_with("GOTHIC_MESH_LEVELS_CHILD="))
      env.emplace_back(v);
    }
  env.push_back("GOTHIC_MESH_LEVELS_CHILD="+std::string(mode));
  if(mode=="env")
    env.push_back("JIVAT_MESH_LEVELS=0");
  if(mode=="impostor-env")
    env.push_back("JIVAT_IMPOSTORS=0");
  if(mode=="shadow-env") {
    env.push_back("JIVAT_SHADOW_LEVELS=0");
    env.push_back("JIVAT_SHADOW_LEVEL_NEAR_PX=650");
    }
  if(mode=="bough-env-off")
    env.push_back("JIVAT_TREE_BOUGH_LOD=0");
  if(mode=="bough-legacy")
    env.push_back("JIVAT_TREE_BOUGH_LOD=1");
  std::vector<char*> envp;
  for(auto& v:env)
    envp.push_back(v.data());
  envp.push_back(nullptr);
  const std::string path = self.string();
  char* argv[] = {const_cast<char*>(path.c_str()),nullptr};
  std::cout.flush();
  const pid_t child = fork();
  require(child>=0,"the switch's process must start");
  if(child==0) {
    execve(path.c_str(),argv,envp.data());
    _exit(127);
    }
  int status = 0;
  require(waitpid(child,&status,0)==child && WIFEXITED(status) && WEXITSTATUS(status)==0,
          "the mesh detail switch must be respected: "+std::string(mode));
  }

// Levels of detail of an own mesh (graphics/meshlevels.h): the switch, the choice by the height on screen, the field
// of meshes.json and the packing of the levels after the mesh
void levelCases(const Fixture& fixture) {
  require(MeshLevels::parse("",true) && !MeshLevels::parse("",false) && !MeshLevels::parse("0",true) &&
          MeshLevels::parse("1",false),"JIVAT_MESH_LEVELS must win over [INTERNAL] meshLevels, 0 is off");
  levelSwitchCase("env");
  levelSwitchCase("ini");
  levelSwitchCase("impostor-env");
  levelSwitchCase("impostor-ini");
  levelSwitchCase("shadow-default");
  levelSwitchCase("shadow-env");
  levelSwitchCase("shadow-ini");
  levelSwitchCase("bough-env-off");
  levelSwitchCase("bough-legacy");
  levelSwitchCase("bough-ini");

  const auto spruceShadow = [](uint8_t previous, float height) {
    return MeshLevels::pickShadow(4, previous, previous!=0, height, 0, true, MeshLevels::ShadowNearDefaultPx);
    };
  const auto separate = spruceShadow(0, 799.9f);
  require(spruceShadow(0, 800.f)==0 && separate==3 && spruceShadow(separate, 800.f)==3 &&
          spruceShadow(separate, 879.9f)==3 && spruceShadow(separate, 880.f)==0 && spruceShadow(0, 879.9f)==0,
          "the near shadow must leave the visual GLB below 800 pixels and return at 880 pixels");
  constexpr float nearPx = MeshLevels::ShadowNearDefaultPx;
  require(MeshLevels::pickShadow(4, 1, false, 850.f, 0, true, nearPx)==0 &&
          MeshLevels::pickShadow(4, 0, false, 800.f, 1, true, nearPx)==1 &&
          MeshLevels::pickShadow(4, 0, false, 390.f, 0, true, nearPx)==4 &&
          MeshLevels::pickShadow(4, 4, true, 420.f, 1, true, nearPx)==4 &&
          MeshLevels::pickShadow(4, 4, true, 450.f, 1, true, nearPx)==3 &&
          MeshLevels::pickShadow(2, 0, false, 390.f, 0, true, nearPx)==2 &&
          MeshLevels::pickShadow(4, 3, true, 850.f, 0, false, nearPx)==0,
          "shadow LOD must match the near visual GLB and use its own thresholds and hysteresis farther away");
  const auto probeShadow = [](uint8_t previous, float height) {
    return MeshLevels::pickShadow(4, previous, previous!=0, height, 0, true, 600.f);
    };
  require(MeshLevels::parseShadowNearPx("1")==MeshLevels::ShadowFarPx && !MeshLevels::parseShadowNearPx("nan") &&
          probeShadow(0, 599.9f)==3 && probeShadow(0, 600.f)==0 &&
          probeShadow(3, 659.9f)==3 && probeShadow(3, 660.f)==0 && probeShadow(0, 390.f)==4,
          "a configured near threshold must keep the return band and the far shadow step");

  // Spruce A, 18 m, at 1920x1080 and 67.5 degrees: 400, 200, 100 and 50 px at 36, 73, 145 and 291 m
  const float px[] = {400,200,100,50};
  const auto  count = std::size(px);
  const auto  at    = [](float metres) { return MeshLevels::screenHeight(1800,metres*100,1.f/std::tan(0.589f),1080); };
  require(std::abs(at(36.37f)-400)<1 && std::abs(at(291.f)-50)<1,"the height on screen must go as height/distance");
  uint8_t level = 0;
  std::vector<uint8_t> seen;
  for(float metres=10; metres<=400; metres+=.5f) {
    const auto next = MeshLevels::pick(px,count,level,at(metres));
    require(next>=level,"a farther object must never get a finer level");
    if(next!=level)
      seen.push_back(next);
    level = next;
    }
  require(seen==std::vector<uint8_t>{1,2,3,4} && level==4,"going away the levels must come one by one, in their order");
  seen.clear();
  for(float metres=400; metres>=10; metres-=.5f) {
    const auto next = MeshLevels::pick(px,count,level,at(metres));
    require(next<=level,"a nearer object must never get a coarser level");
    if(next!=level)
      seen.push_back(next);
    level = next;
    }
  require(seen==std::vector<uint8_t>{3,2,1,0} && level==0,"coming near the levels must go one by one back to the mesh");
  require(MeshLevels::pick(px,count,0,399)==1 && MeshLevels::pick(px,count,0,400)==0 && MeshLevels::pick(px,count,0,420)==0,
          "a level must come under its px, not on it");
  for(float h:{399.f,401.f,420.f,439.f,400.f,438.f})
    require(MeshLevels::pick(px,count,1,h)==1,"a height between px and 1.1 px must keep the level it has: no flicker");
  require(MeshLevels::pick(px,count,1,440)==0 && MeshLevels::pick(px,count,3,109)==3 && MeshLevels::pick(px,count,3,110)==2,
          "a level must give way to the finer one at 1.1 of its px");
  require(MeshLevels::pick(px,count,3,50)==3 && MeshLevels::pick(px,count,4,54)==4 && MeshLevels::pick(px,count,4,55)==3,
          "the fourth level must have a 50 to 55 px hysteresis band");
  require(MeshLevels::pick(px,count,0,49)==4 && MeshLevels::pick(px,count,4,1000)==0,"a jump must cross every threshold at once");
  require(MeshLevels::pick(px,0,0,1)==0 && MeshLevels::pick(px,1,0,50)==1,
          "a record without levels must draw the mesh at any height; one level must be the last");
  // the field
  const auto root = fixture.root/"meshes/test";
  glbFile(root/"own.glb");
  glbFile(root/"lod1.glb");
  GlbOptions bigger;
  bigger.transformed = true;
  glbFile(root/"lod2.glb",bigger);
  const auto record = [&](std::string_view levels) {
    fixture.index(R"({"own_mesh":{"glb":"test/own.glb","levels":)"+std::string(levels)+"}}");
    };
  const std::string firstTwo = R"([{"glb":"test/lod1.glb","px":400},{"glb":"test/lod2.glb","px":200.5})";
  const float fieldPx[] = {400,200.5f,100,50};
  for(size_t expectedLevels:{2u,4u}) {
    record(firstTwo+(expectedLevels==2 ? "]" : R"(,{"glb":"test/lod1.glb","px":100},{"glb":"test/lod1.glb","px":50}])"));
    Resources resources;
    fixture.mount();
    const auto* proto = Resources::loadMesh("own_mesh.3ds");
    require(proto!=nullptr && proto->attach.size()==1,"a mesh with levels must load");
    const auto& mesh = proto->attach[0];
    require(mesh.levels.size()==expectedLevels,"the mesh must keep exactly the declared levels");
    require(mesh.impostor.px==0.f,"a GLB-only record must not have an impostor");
    require(mesh.sub.size()==1 && mesh.sub[0].iboOffset==0,"the test mesh must begin with one submesh");
    const auto& sub = mesh.sub[0];
    // what VisualObjects gives the object's cluster at each level (drawnMeshlets)
    using Range = std::pair<uint32_t,uint32_t>;
    const auto itself = Range(uint32_t(sub.iboOffset/PackedMesh::MaxInd),uint32_t(sub.iboLength/PackedMesh::MaxInd));
    require(mesh.levelMeshlets(sub.iboOffset,sub.iboLength,0)==itself,"level 0 must draw the mesh itself");
    for(size_t undeclared=expectedLevels+1; undeclared<=MeshLevels::MaxLevels+1; ++undeclared)
      require(mesh.levelMeshlets(sub.iboOffset,sub.iboLength,undeclared)==itself,
              "an undeclared level must draw the mesh itself");
    size_t offset = sub.iboOffset+sub.iboLength;
    for(size_t i=0; i<mesh.levels.size(); ++i) {
      require(mesh.levels[i].px==fieldPx[i],"the levels must keep their order and px");
      const auto& slices = mesh.levels[i].sub;
      require(slices.size()==1 && slices[0].first==offset && slices[0].second==PackedMesh::MaxInd,
              "each level must have one meshlet packed after the previous one");
      require(mesh.levelMeshlets(sub.iboOffset,sub.iboLength,i+1)==Range(uint32_t(offset/PackedMesh::MaxInd),1),
              "a cluster must use the meshlets of its declared level");
      offset += slices[0].second;
      }
    require(mesh.rtSlice(sub.iboOffset,sub.iboLength)==mesh.levels.back().sub[0],"the ray scene must take the last declared level");
    require(close(mesh.bbox.bbox[0].x,-400.f) && close(mesh.bbox.bbox[1].y,600.f),
            "the mesh's own box (the wind's height) must not take the levels in");
    const auto& own = mesh.bbox.bbox;
    const auto& all = mesh.drawn.bbox;
    require(all[0].x<=own[0].x && all[0].y<=own[0].y && all[0].z<=own[0].z &&
            all[1].x>=own[1].x && all[1].y>=own[1].y && all[1].z>=own[1].z,"the culling box must hold the mesh");
    require(mesh.drawn.rConservative>mesh.bbox.rConservative+100.f,"the culling box must hold the larger level");
    require(mesh.shape!=nullptr && mesh.hullVertices.size()==3 && !proto->points.empty(),
            "collision and the hull must be built from the mesh alone");
    for(const auto& point:mesh.hullVertices)
      require(point.x<=-100.f && point.x>=-400.f && point.y<=600.f,"the hull must have no vertex of a level");
  }

  const std::string four = firstTwo+R"(,{"glb":"test/lod1.glb","px":100},{"glb":"test/lod1.glb","px":50})";
  const auto atlas = root/"atlas.dds";
  alphaDdsFile(atlas,false,true,MeshLevels::ImpostorAtlasSize,MeshLevels::ImpostorMipCount);
  const auto loadImpostor = [&](std::string_view entries, size_t expectedLevels, float expectedPx) {
    record(entries);
    Resources resources;
    fixture.mount();
    const auto* proto = Resources::loadMesh("own_mesh.3ds");
    require(proto!=nullptr && proto->attach.size()==1,"the impostor entry must not affect mesh loading");
    const auto& mesh = proto->attach[0];
    require(mesh.levels.size()==expectedLevels && mesh.impostor.px==expectedPx,
            "the terminal impostor must be loaded independently of the GLBs");
    if(!mesh.levels.empty()) {
      const auto& sub = mesh.sub[0];
      require(mesh.rtSlice(sub.iboOffset,sub.iboLength)==mesh.levels.back().sub[0],
              "rays must still use the last 3D level");
      }
    if(expectedPx>0.f) {
      const auto before = mesh.pickLevel(4,49.f,true);
      const auto entered = mesh.pickLevel(before.stage,48.9f,true);
      const auto held = mesh.pickLevel(entered.stage,53.8f,true);
      const auto returned = mesh.pickLevel(held.stage,49.f * MeshLevels::Hysteresis,true);
      require(before==MeshLevels::Selection{4,4} && !before.impostor() &&
              entered==MeshLevels::Selection{5,4} && entered.impostor() && held==entered && returned==before,
              "the impostor must enter below its threshold, keep level four for shadows and return after hysteresis");
      require(mesh.pickLevel(held.stage,48.9f,false)==before,
              "a disabled impostor must return to the last GLB");
      // Half the resolution under an upscale: the same tree is half the pixels high and keeps its card's distance
      const float half = MeshLevels::impostorScale(720,1440);
      require(half==0.5f && MeshLevels::impostorScale(1440,1440)==1.f && MeshLevels::impostorScale(1440,0)==1.f &&
              mesh.pickLevel(4,24.5f,true,half)==before && mesh.pickLevel(4,24.4f,true,half)==entered,
              "the impostor's threshold must count the pixels of the frame shown");
      }
    };
  const std::string tail = ","+impostorLevel()+"]";
  loadImpostor(four+tail,4,49.f);
  {
    size_t rejected = 0;
    Tempest::Log::setOutputCallback([&](Tempest::Log::Mode mode, const char* text) {
      if(mode==Tempest::Log::Error && std::string_view(text).find("px must be positive and less than the last GLB level's px")!=std::string_view::npos)
        ++rejected;
      });
    struct LogReset { ~LogReset() { Tempest::Log::setOutputCallback({}); } } reset;
    for(int px:{50,0,-1})
      loadImpostor(four+","+impostorLevel(px)+"]",4,0.f);
    require(rejected==3,"equal and nonpositive impostor thresholds must be rejected without discarding the GLBs");
  }
  loadImpostor(four+R"(,{"impostor":{"albedo":"../atlas.dds"},"px":49}])",4,0.f);
  loadImpostor("["+impostorLevel()+R"(,{"glb":"test/lod1.glb","px":50}])",1,0.f);
  loadImpostor("["+impostorLevel()+"]",0,0.f);
  alphaDdsFile(atlas,false,true); // valid DDS, incompatible atlas dimensions and mip chain
  loadImpostor(four+tail,4,0.f);
  std::filesystem::remove(atlas);

  // a wrong field: the reason in the log, the mesh drawn alone
  const auto alone = [&](std::string_view what) {
    Resources resources;
    fixture.mount();
    const auto* proto = Resources::loadMesh("own_mesh.3ds");
    require(proto!=nullptr && proto->attach.size()==1 && proto->attach[0].sub.size()==1 &&
            proto->attach[0].sub[0].texName=="OWN_TEST_BARREL_WOOD.TGA",
            "a mesh whose levels are rejected must still load: "+std::string(what));
    require(proto->attach[0].levels.empty() &&
            proto->attach[0].rtSlice(proto->attach[0].sub[0].iboOffset,proto->attach[0].sub[0].iboLength).first==0,
            "levels must be rejected: "+std::string(what));
    };
  fixture.index();
  alone("no field");
  {
    record(R"([{"glb":"test/lod1.glb","px":400},{"glb":"test/lod1.glb","px":200},)"
           R"({"glb":"test/lod1.glb","px":100},{"glb":"test/lod1.glb","px":50},{"glb":"test/lod1.glb","px":25}])");
    bool tooMany = false;
    Tempest::Log::setOutputCallback([&](Tempest::Log::Mode mode, const char* text) {
      if(mode==Tempest::Log::Error && std::string_view(text).find("5 levels, at most 4")!=std::string_view::npos)
        tooMany = true;
      });
    struct LogReset { ~LogReset() { Tempest::Log::setOutputCallback({}); } } reset;
    alone("five levels");
    require(tooMany,"a fifth level must be rejected for exceeding the level limit");
  }
  for(const auto* levels:{R"({"glb":"test/lod1.glb","px":400})",
                          R"([{"glb":"test/lod1.glb","px":200},{"glb":"test/lod2.glb","px":200}])",
                          R"([{"glb":"test/lod1.glb","px":200},{"glb":"test/lod2.glb","px":400}])",
                          R"([{"glb":"test/lod1.glb","px":0}])",
                          R"([{"glb":"test/lod1.glb","px":-1}])",
                          R"([{"glb":"test/lod1.glb","px":"400"}])",
                          R"([{"glb":"test/lod1.glb"}])",
                          R"([{"px":400}])",
                          R"([{"glb":7,"px":400}])",
                          R"(["test/lod1.glb"])",
                          R"([{"glb":"../meshes/test/lod1.glb","px":400}])",
                          R"([{"glb":"test/lod1.png","px":400}])",
                          R"([{"glb":"test/missing.glb","px":400}])"}) {
    record(levels);
    alone(levels);
    }
  record(R"([{"glb":"test/lod1.glb","px":400}])");
  GlbOptions other;
  other.texture = "OWN_TEST_OTHER";
  glbFile(root/"lod1.glb",other);
  alone("a level of another material");
  other = {};
  other.mixedAlpha = true;
  glbFile(root/"lod1.glb",other);
  alone("a level with a material the mesh has not");
  colorGlbFile(root/"lod1.glb",2);
  alone("a level with COLOR_0 of a mesh without it");
  textFile(root/"lod1.glb","broken glb");
  alone("a level that does not load");
  std::filesystem::remove(root/"lod1.glb");
  std::filesystem::remove(root/"lod2.glb");
  fixture.index();
  }

void clusterHierarchyCases(const Fixture& fixture) {
  const auto dir = fixture.root/"meshes/test";
  const auto glb = dir/"cluster.glb";
  const auto index = [&](std::string_view fields) {
    fixture.index(R"({"own_mesh":{"glb":"test/cluster.glb")"+std::string(fields)+"}}");
    };
  asset::StaticMesh grid;
  auto& surface = grid.sub_meshes.emplace_back();
  surface.mat.name = surface.mat.texture = "OWN_TEST_BARREL_WOOD.TGA";
  surface.mat.group = asset::MaterialGroup::WOOD;
  constexpr uint16_t side = 21;
  for(uint16_t y=0; y<side; ++y)
    for(uint16_t x=0; x<side; ++x) {
      const auto vertex = uint16_t(grid.positions.size());
      grid.positions.push_back({float(x)*10.f,float(y)*10.f,30.f});
      surface.wedges.push_back({{0,0,1},{float(x)/side,float(y)/side},vertex});
      if(x>0 && y>0) {
        const auto left = uint16_t(vertex-1), below = uint16_t(vertex-side), corner = uint16_t(below-1);
        surface.triangles.push_back({{corner,left,vertex}});
        surface.triangles.push_back({{corner,vertex,below}});
        }
      }
  grid.bbox = {grid.positions.front(),grid.positions.back()};
  writeBaseMesh(grid,"CLUSTER_MESH",glb);
  std::vector<uint8_t> bytes;
  const auto mesh = loadGltfMesh(glb,&bytes);
  const auto sourceCrc32 = uint32_t(mz_crc32(0,bytes.data(),bytes.size()));
  const std::array<uint8_t,1> locked = {0};
  const auto graph = MeshClusterLod::build(mesh,locked);
  require(std::ranges::any_of(graph.clusters,[](const auto& c) { return c.level==1; }),
          "cluster fixture must provide a simplifiable surface");
  MeshClusterLod::write(glb,bytes.size(),sourceCrc32,graph);
  const auto restored = MeshClusterLod::read(glb,bytes.size(),sourceCrc32,mesh,locked);
  require(restored.has_value(),"own mesh graph must read back with the GLB key");
  MeshClusterLod::write(dir/"reserialized.glb",bytes.size(),sourceCrc32,*restored);
  require(gothicglb::readFile(dir/"cluster.clod")==gothicglb::readFile(dir/"reserialized.clod"),
          "graph round trip must preserve every packed field");
  const auto graphBytes = gothicglb::readFile(dir/"cluster.clod");
  const auto staleGlb = dir/"stale.glb";
  for(const size_t offset:{4u,8u,12u}) { // Format, GLB loader and cluster builder versions.
    auto stale = graphBytes;
    stale.at(offset) ^= 1u;
    gothicglb::writeFile(dir/"stale.clod",stale.data(),stale.size());
    require(!MeshClusterLod::read(staleGlb,bytes.size(),sourceCrc32,mesh,locked) &&
            !MeshClusterLod::readPagedMetadata(staleGlb,bytes.size(),sourceCrc32),
            "a different format, loader or builder version must invalidate the graph");
    }

  // What the page pool draws the paged mesh from: the root pages alone are resident in the visual.
  const auto paged = MeshClusterLod::readPagedMetadata(glb,bytes.size(),sourceCrc32);
  require(paged.has_value() && paged->clusterCount==graph.clusters.size() && paged->pages.size()>paged->rootPageCount,
          "own mesh graph must provide streaming pages with the GLB key");
  std::vector<uint32_t> maxClusters;
  const auto rootClusters = ClusterPagePool::decodeRootProxyGraph(*paged,mesh.sub_meshes.size(),maxClusters).clusters.size();
  require(rootClusters>0 && rootClusters<graph.clusters.size(),"root pages must hold a part of the graph");

  enum class Draw { Plain, Flat, Paged }; // no graph, every cluster resident, pages of ClusterPagePool
  const auto load = [&](Draw draw, size_t levels, float impostor) {
    Resources resources;
    fixture.mount();
    const auto* proto = Resources::loadMesh("own_mesh.3ds");
    require(proto!=nullptr && proto->attach.size()==1,"cluster fixture must load through Resources");
    const auto& render = proto->attach.front();
    require(render.clusterLevels.empty()==(draw!=Draw::Flat) && (render.pagedAsset!=nullptr)==(draw==Draw::Paged) &&
            render.levels.size()==levels && render.impostor.px==impostor,
            "only rigid static replacements without discrete levels may use a current graph");
    const auto& sub = render.sub.front();
    if(draw==Draw::Flat) {
      require(render.clusterLevels.size()==graph.clusters.size() && render.clusterLevels.size()==render.meshletSpheres.size() &&
              sub.rtLength<sub.iboLength && sub.rtLength>0,
              "graphics must register every meshlet while rays reference only one cut of the graph");
      }
    if(draw==Draw::Paged) {
      const auto& asset = *render.pagedAsset;
      require(asset.clusterCount==graph.clusters.size() && asset.pageCount==paged->pages.size() &&
              asset.rootPageCount==paged->rootPageCount && asset.submeshMaxClusters.size()==render.sub.size(),
              "the page pool must register the whole graph");
      require(render.meshletSpheres.size()==rootClusters && sub.iboLength==rootClusters*PackedMesh::MaxInd &&
              sub.rtOffset==sub.iboOffset && sub.rtLength==sub.iboLength,
              "a paged visual must keep only the root pages, and rays must reference all of them");
      }
    require(render.shape!=nullptr && !render.hullVertices.empty(),"clustered visuals must retain collision geometry");
    return render.hullVertices;
    };
  index("");
  const auto clusteredHull = load(Draw::Paged,0,0);
  {
    setenv("JIVAT_CLUSTER_STREAMING","0",1);
    struct StreamingReset { ~StreamingReset() { unsetenv("JIVAT_CLUSTER_STREAMING"); } } reset;
    require(load(Draw::Flat,0,0)==clusteredHull,"paged and resident clusters must use identical hull geometry");
  }
  constexpr std::string_view name = "CLUSTER_MESH";
  const auto nameAt = std::search(bytes.begin(),bytes.end(),name.begin(),name.end());
  require(nameAt!=bytes.end(),"GLB fixture must contain its node name");
  *nameAt = 'D';
  gothicglb::writeFile(glb,bytes.data(),bytes.size());
  {
    size_t rejected = 0;
    Tempest::Log::setOutputCallback([&](Tempest::Log::Mode mode, const char* text) {
      if(mode==Tempest::Log::Error && std::string_view(text).find("cluster hierarchy for \"OWN_MESH\"")!=std::string_view::npos)
        ++rejected;
      });
    struct LogReset { ~LogReset() { Tempest::Log::setOutputCallback({}); } } reset;
    require(load(Draw::Plain,0,0)==clusteredHull,"the clustered and ordinary visuals must use identical hull geometry");
    require(rejected==1,"a stale graph must log one rejection naming its visual");
  }
  *nameAt = 'C';
  gothicglb::writeFile(glb,bytes.data(),bytes.size());

  glbFile(dir/"cluster-level.glb");
  const std::string levels = R"(,"levels":[{"glb":"test/cluster-level.glb","px":80})";
  index(levels+"]");
  load(Draw::Plain,1,0);
  const auto atlas = dir/"atlas.dds";
  alphaDdsFile(atlas,false,true,MeshLevels::ImpostorAtlasSize,MeshLevels::ImpostorMipCount);
  index(levels+","+impostorLevel()+"]");
  load(Draw::Plain,1,49.f);
  std::filesystem::remove(atlas);
  fixture.index();
  }

void fractureFile(const std::filesystem::path& path, size_t version = 1, size_t sourceSize = 0, uint32_t sourceCrc32 = 0,
                  size_t pieceCount = 8) {
  // Eight independent solid tetrahedra exercise the real cache parser and
  // Jolt convex-hull construction, with no geometry from the original game.
  std::ofstream file(path);
  file << "GOTHIC_FRACTURE " << version << '\n';
  if(version>=2)
    file << "source " << sourceSize << ' ' << std::hex << sourceCrc32 << std::dec << '\n';
  file << "pieces " << pieceCount << '\n';
  const std::array<std::array<float,3>,4> points = {{{0,0,0},{10,0,0},{0,10,0},{0,0,10}}};
  const std::array<std::array<size_t,3>,4> triangles = {{{0,2,1},{0,1,3},{0,3,2},{1,2,3}}};
  const std::array groups = {"WOOD","METAL","STONE","CLAY","EARTH","WATER","SNOW","UNDEF"};
  for(size_t piece=0;piece<pieceCount;++piece) {
    file << "piece 166.6666666667 " << float(piece)*20.f+2.5f << " 2.5 2.5 ";
    if(version==3) {
      const size_t hulls=1+piece%2;
      file << groups[piece%groups.size()] << ' ' << hulls << " 1\n";
      for(size_t hull=0;hull<hulls;++hull) {
        file << "hull 4\n";
        for(const auto& point:points)
          file << point[0]+float(piece)*20.f+float(hull)*5.f << ' ' << point[1] << ' ' << point[2] << '\n';
        }
      }
    else file << "4\n";
    const size_t triangleCount=version==3 ? 1 : triangles.size();
    for(size_t t=0;t<triangleCount;++t) {
      file << "tri " << (version>=2 ? "OWN_TEST_BARREL_WOOD.TGA" : "ORIGINAL.TGA") << '\n';
      const auto& triangle=triangles[t];
      for(const auto index:triangle) {
        const auto& point = points[index];
        file << point[0]+float(piece)*20.f << ' ' << point[1] << ' ' << point[2] << " 0 1 0 0 0\n";
        }
      }
    }
  file.close();
  require(bool(file),"temporary fracture cache must be writable");
  }

void fractureCache(const Fixture& fixture) {
  const auto root = fixture.root/"fracture";
  const auto glb = fixture.root/"meshes/test/own.glb";
  const auto sidecar = fixture.root/"meshes/test/own.fracture";
  std::filesystem::create_directories(root);
  fractureFile(root/"OWN_MESH.fracture");

  struct FractureEnvironment {
    std::string previous;
    bool hadPrevious = false;
    explicit FractureEnvironment(const std::filesystem::path& path) {
      if(const auto* old = std::getenv("JIVAT_FRACTURE")) {
        previous = old;
        hadPrevious = true;
        }
      setenv("JIVAT_FRACTURE",path.c_str(),1);
      }
    ~FractureEnvironment() {
      if(hadPrevious)
        setenv("JIVAT_FRACTURE",previous.c_str(),1);
      else
        unsetenv("JIVAT_FRACTURE");
      }
    } environment(root);
  require(!Resources::meshReplacementLoaded("OWN_MESH.MRM"),"an absent Resources instance has no loaded replacement");
  const auto original = FractureMesh::load("own_mesh.3ds");
  require(original!=nullptr && original->pieces.size()==8 && original->volume>0,
          "synthetic original fracture cache must contain eight valid solid pieces");
  require(original->version==1,"original sidecars must retain version 1");
  for(const auto& piece:original->pieces)
    require(piece.hull!=nullptr && piece.triangles.size()==4,"each original cache piece must have a real convex hull");

  const auto expectFracture = [&](bool own, bool ownPieces = false) {
    Resources resources;
    require(!Resources::meshReplacementLoaded("own_mesh.3ds"),"an index entry alone must not count as a loaded replacement");
    fixture.mount();
    // DynamicWorld::addMovableVob receives an already loaded ProtoMesh before
    // asking for its fracture cache, including when restoring saved destruction.
    const auto* proto = Resources::loadMesh("own_mesh.3ds");
    require(proto!=nullptr && close(proto->bbox()[0].x,own ? -400.f : 10.f),
            "fracture guard must follow the geometry actually selected for the visual");
    require(proto->attach.size()==1 && proto->attach[0].shape!=nullptr &&
            proto->attach[0].sub.size()==1 &&
            proto->attach[0].sub[0].texName==(own ? "OWN_TEST_BARREL_WOOD.TGA" : "ORIGINAL.TGA"),
            "selected visual must retain its collision shape and material");
    for(const auto* visual:{"own_mesh.3ds","OWN_MESH.MRM","path/Own_Mesh.3Ds","path\\own_mesh"}) {
      require(Resources::meshReplacementLoaded(visual)==own,
              "loaded replacement lookup must normalize case, paths and extension");
      const auto fracture = FractureMesh::load(visual);
      if(own && !ownPieces) {
        require(fracture==nullptr,"GLB without a matching v2 sidecar must block the original fracture cache");
        }
      else {
        require(fracture!=nullptr && fracture->pieces.size()==8 && fracture->volume==original->volume,
                "selected geometry must retain eight matched cached pieces for saved destruction");
        require(fracture->version==(own ? 2u : 1u),"legacy sidecars must retain their version");
        for(const auto& piece:fracture->pieces) {
          require(piece.hull!=nullptr && piece.triangles.size()==4,
                  "selected fracture pieces must retain their solid hulls");
          for(const auto& triangle:piece.triangles)
            require(triangle.texture==(own ? "OWN_TEST_BARREL_WOOD.TGA" : "ORIGINAL.TGA"),
                    "fracture must use only the selected mesh's materials");
          }
        }
      }
    require(!Resources::meshReplacementLoaded("OTHER.MRM"),"loaded replacement state must be specific to the visual");
    bool replaced = !own;
    const auto source = Resources::loadVisualMesh("OWN_MESH.MRM",&replaced);
    require(replaced==own && source.sub_meshes.size()==1 && close(source.bbox.min.x,own ? -400.f : 10.f),
            "shared visual loader must report the geometry selected for the visual");
    require(Resources::meshReplacementLoaded("OWN_MESH.MRM")==own,
            "shared visual loader must retain the actual replacement result");
    checkCensus(fixture,own,2);
    };
  std::filesystem::remove(fixture.root/"meshes/meshes.json");
  expectFracture(false);
  fixture.index("{}");
  expectFracture(false);
  fixture.index();
  setenv("JIVAT_CONTENT","",1);
  expectFracture(false);
  setenv("JIVAT_CONTENT",fixture.root.c_str(),1);

  struct FractureLog {
    size_t count = 0;
    FractureLog() {
      Tempest::Log::setOutputCallback([this](Tempest::Log::Mode mode, const char* text) {
        if(mode==Tempest::Log::Info && std::string_view(text).find("fracture: disabled for loaded mesh replacement")!=std::string_view::npos)
          ++count;
        });
      }
    ~FractureLog() { Tempest::Log::setOutputCallback({}); }
    } log;
  glbFile(glb);
  expectFracture(true);
  require(log.count==1,"fracture guard must log once per visual, independent of case and extension");
  expectFracture(true);
  require(log.count==1,"fracture guard must not log again after Resources is recreated");
  std::ifstream file(glb,std::ios::binary);
  const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
  require(!bytes.empty(),"GLB identity fixture must contain bytes");
  const uint32_t crc = uint32_t(mz_crc32(0,bytes.data(),bytes.size()));
  fractureFile(sidecar,2,bytes.size(),crc);
  expectFracture(true,true);
  {
    Resources resources;
    fixture.mount();
    Resources::loadVisualMesh("OWN_MESH.MRM");
    fractureFile(sidecar,3,bytes.size(),crc);
    const auto fracture=FractureMesh::load("OWN_MESH.MRM");
    require(fracture!=nullptr && fracture->version==3 && fracture->pieces.size()==8,
            "v3 sidecars must load matched GLB geometry");
    const std::array groups = {asset::MaterialGroup::WOOD,asset::MaterialGroup::METAL,asset::MaterialGroup::STONE,
                              asset::MaterialGroup::CLAY,asset::MaterialGroup::EARTH,asset::MaterialGroup::WATER,
                              asset::MaterialGroup::SNOW,asset::MaterialGroup::UNDEFINED};
    for(size_t i=0;i<groups.size();++i)
      require(fracture->pieces[i].group==groups[i],"v3 pieces must retain their material group");
    require(fracture->pieces[0].hull->GetSubType()==JPH::EShapeSubType::ConvexHull &&
            fracture->pieces[1].hull->GetSubType()==JPH::EShapeSubType::StaticCompound &&
            fracture->pieces[0].triangles.size()==1,
            "v3 collision must use independent single or compound hulls, including an open render mesh");
    fractureFile(sidecar,3,bytes.size(),crc,2);
    const auto minimum=FractureMesh::load("OWN_MESH.MRM");
    require(minimum!=nullptr && minimum->pieces.size()==2,"v3 must accept two pieces");
    fractureFile(sidecar,3,bytes.size(),crc,64);
    const auto maximum=FractureMesh::load("OWN_MESH.MRM");
    require(maximum!=nullptr && maximum->pieces.size()==64,"v3 must accept 64 pieces");
    fractureFile(sidecar,3,bytes.size(),crc,65);
    require(!FractureMesh::load("OWN_MESH.MRM"),"v3 must reject 65 pieces");
    fractureFile(sidecar,3,bytes.size(),crc^1u);
    require(!FractureMesh::load("OWN_MESH.MRM"),"v3 must reject stale source identity");
    fractureFile(sidecar,3,bytes.size(),crc);
    std::ifstream validFile(sidecar);
    const std::string valid{std::istreambuf_iterator<char>(validFile),std::istreambuf_iterator<char>()};
    const auto reject=[&](std::string_view from,std::string_view to,std::string_view message) {
      auto invalid=valid;
      const auto at=invalid.find(from);
      require(at!=std::string::npos,"v3 invalid fixture must replace an existing token");
      invalid.replace(at,from.size(),to);
      textFile(sidecar,invalid);
      require(!FractureMesh::load("OWN_MESH.MRM"),message);
      };
    reject("WOOD 1 1","WOOD 0 1","v3 must reject zero hulls");
    reject("hull 4","hull 3","v3 must reject three hull points");
    reject("WOOD 1 1","UNKNOWN 1 1","v3 must reject unknown material groups");
    textFile(sidecar,valid.substr(0,valid.size()-10));
    require(!FractureMesh::load("OWN_MESH.MRM"),"v3 must reject truncated sidecars");
    textFile(sidecar,valid+"unexpected\n");
    require(!FractureMesh::load("OWN_MESH.MRM"),"v3 must reject trailing data");
    }
  fractureFile(sidecar,2,bytes.size(),crc^1u);
  expectFracture(true);
  fractureFile(sidecar,2,bytes.size()+1,crc);
  expectFracture(true);
  fractureFile(sidecar); // v1 is never suitable for a replacement, even beside its GLB.
  expectFracture(true);
  fractureFile(sidecar,2,bytes.size(),crc);
  {
    Resources resources;
    fixture.mount();
    const auto loaded = Resources::loadVisualMesh("OWN_MESH.MRM");
    require(!loaded.positions.empty(),"identity fixture must load its replacement");
    // A sidecar must match the bytes already parsed by the engine, even when
    // the file on disk changes after that successful load.
    textFile(glb,"changed after the successful GLB load");
    const auto fracture = FractureMesh::load("OWN_MESH.MRM");
    require(fracture!=nullptr && fracture->pieces.size()==8,
            "fracture identity must use the loaded GLB bytes without reopening the file");
    }
  std::filesystem::remove(sidecar);
  textFile(glb,"broken glb");
  expectFracture(false);
  std::filesystem::remove(glb);
  expectFracture(false);
  GlbOptions unsupported;
  unsupported.alpha = "BLEND";
  glbFile(glb,unsupported);
  expectFracture(false);
  require(log.count==1,"fallback to the original must not log a disabled fracture cache");
  fixture.indexPath("../test/own.glb");
  expectFracture(false);
  fixture.index();
  glbFile(glb);
  }

void alphaDdsFile(const std::filesystem::path& path, bool transparentBc1, bool dxt5, uint32_t side, uint32_t mips) {
  std::array<uint8_t,144> bytes{};
  auto field = [&](size_t at, uint32_t value) {
    for(size_t i=0;i<4;++i)
      bytes[at*4+i] = uint8_t(value>>(i*8));
    };
  field(0,0x20534444); // DDS
  field(1,124);
  const uint32_t blockBytes = dxt5 ? 16 : 8;
  const auto levelBytes = [blockBytes](uint32_t size) { return ((size+3)/4)*((size+3)/4)*blockBytes; };
  field(2,mips>1 ? 0xa1007 : 0x81007);
  field(3,side);
  field(4,side);
  field(5,levelBytes(side));
  field(7,mips);
  field(19,32);
  field(20,4);
  field(21,dxt5 ? 0x35545844 : 0x31545844); // DXT5 / DXT1
  field(27,mips>1 ? 0x401008 : 0x1000);
  if(dxt5) {
    bytes[128] = 255; // Opaque alpha endpoint, all alpha indices zero.
    bytes[136] = 255;
    bytes[137] = 255;
    }
  else if(transparentBc1) {
    bytes[130] = 255; // c0=0 <= c1=65535 selects BC1's three-colour mode.
    bytes[131] = 255;
    bytes[132] = 3;   // Pixel 0 uses transparent palette entry 3; pixel 1 uses opaque 0.
    const uint16_t c0 = uint16_t(uint16_t(bytes[128]) | uint16_t(uint16_t(bytes[129])<<8));
    const uint16_t c1 = uint16_t(uint16_t(bytes[130]) | uint16_t(uint16_t(bytes[131])<<8));
    require(c0<=c1 && (bytes[132]&3u)==3u && ((bytes[132]>>2)&3u)==0u,
            "BC1 fixture must contain both transparent and visible texels");
    }
  else {
    bytes[128] = 255; // c0 > c1, opaque four-colour block.
    bytes[129] = 255;
    }
  std::ofstream out(path,std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()),dxt5 ? 144 : 136);
  if(side>4 || mips>1) {
    uint32_t length = 128;
    for(uint32_t mip=0; mip<mips; ++mip)
      length += levelBytes(std::max(1u,side>>mip));
    out.seekp(length-1);
    out.put('\0');
    }
  if(!out)
    throw std::runtime_error("unable to write mesh alpha DDS fixture");
  }

void landscapeLifetime(const Fixture& fixture, Tempest::Device& device) {
  const auto source=loadGltfMesh(fixture.root/"meshes/test/opaque.glb");
  asset::WorldMesh world;
  world.materials={source.sub_meshes[0].mat};
  world.vertices={{100,100,100},{100,200,100},{200,100,100}};
  world.features={{{0,0},0xffffffffu,{0,0,1}},{{0,1},0xffffffffu,{0,0,1}},{{1,0},0xffffffffu,{0,0,1}}};
  world.polygons.vertex_indices={0,1,2};
  world.polygons.feature_indices={0,1,2};
  world.polygons.material_indices={0};
  world.polygons.lightmap_indices={-1};
  world.polygons.flags.resize(1);
  PackedMesh packed(world,PackedMesh::PK_VisualLnd);
  require(!packed.indices.empty(),"landscape lifetime fixture must contain meshlets");
  for(const auto& sub:packed.subMeshes)
    Resources::loadMaterial(sub.material,true);
  Gothic gothic;
  const auto directory=fixture.root/"landscape-lifetime";
  writeWorldChunks(world,{"CONTRACT.ZEN",0,0},directory);
  ChunkTable table;
  world=readWorldChunks(directory,{},&table);
  device.waitIdle();
  for(uint8_t frame=0;frame<Resources::MaxFramesInFlight;++frame)
    Resources::resetRecycled(frame);
  Resources::resetRecycled(0);
  const auto baseline=tempestProbeGpuBufferCount();
  const auto chunkFile=directory/table.entries[0].file;
  {
  ChunkResidency residency(table);
  WorldView view(packed.bbox(),"CONTRACT.ZEN");
  view.startLandscapeStreaming(std::move(world),residency,0);
  const auto update=[&](const Tempest::Vec3& position, float range=1000) {
    view.prepareLandscapeWork();
    residency.update(position,position,range);
    view.finishLandscapeUpdate();
    };
  const auto emptyBuffers=tempestProbeGpuBufferCount();
  size_t bucketCount=0;
  size_t firstMeshlet=0,pageBytes=0,releasedBuffers=0;
  const Tempest::StorageBuffer* vertices=nullptr;
  const Tempest::StorageBuffer* indices=nullptr;
  const auto usedBytes=packed.vertices.size()*sizeof(packed.vertices[0])+packed.indices8.size();
  for(size_t cycle=0;cycle<2;++cycle) {
    update({100,100,100});
    device.waitIdle();
    require(residency.desired(size_t(0))==ChunkResidency::State::Near && residency.stats().published==cycle+1,
            "Near must publish the streaming landscape synchronously");
    require(tempestProbeGpuBufferCount()>emptyBuffers,"published landscape pages must own live GPU buffers");
    require(residency.stats().landscapePageCount==1 && residency.stats().landscapePageUsedBytes==usedBytes &&
            residency.stats().landscapePageRetiredBytes==0,"published landscape must occupy exactly its page range");
    const auto& buckets=view.drawBuckets().buckets();
    const auto bucket=std::find_if(buckets.begin(),buckets.end(),[](const auto& bucket) {
      return bucket.staticMesh!=nullptr;
      });
    require(bucket!=buckets.end(),"published landscape must register its stable mesh in draw buckets");
    const auto bucketIndex=size_t(bucket-buckets.begin());
    const auto* mesh=bucket->staticMesh;
    if(cycle==0) {
      bucketCount=buckets.size();
      vertices=&mesh->vboBuffer();
      indices=&mesh->ibo8Buffer();
      firstMeshlet=mesh->firstMeshlet();
      pageBytes=residency.stats().landscapePageUsedBytes+residency.stats().landscapePageFreeBytes;
      }
    else {
      require(buckets.size()==bucketCount,"republishing a landscape must reuse invalidated buckets");
      require(&mesh->vboBuffer()==vertices && &mesh->ibo8Buffer()==indices && mesh->firstMeshlet()==firstMeshlet,
              "republishing must reuse the completed page range and its GPU buffers");
      }
    update({100,100,100});
    require(view.drawBuckets().buckets().at(bucketIndex).staticMesh==mesh,
            "a published landscape's StaticMesh must remain stable between residency updates");
    update({1000000,0,1000000});
    require(residency.desired(size_t(0))==ChunkResidency::State::Outside && residency.stats().released==cycle+1,
            "Outside must release the streaming landscape");
    for(const auto& bucket:view.drawBuckets().buckets())
      require(bucket.staticMesh==nullptr && bucket.animMesh==nullptr,
              "Outside must not leave mesh pointers in draw buckets");
    require(residency.stats().landscapePageUsedBytes==0 && residency.stats().landscapePageRetiredBytes==usedBytes &&
            residency.stats().landscapePageFreeBytes+usedBytes==pageBytes,
            "Outside must retire its occupied range until the consuming frame completes");
    Resources::resetRecycled(1);
    view.finishLandscapeUpdate();
    require(residency.stats().landscapePageRetiredBytes==usedBytes,
            "another frame slot must not release retired landscape ranges");
    device.waitIdle();
    Resources::resetRecycled(0);
    view.finishLandscapeUpdate();
    require(residency.stats().landscapePageUsedBytes==0 && residency.stats().landscapePageRetiredBytes==0 &&
            residency.stats().landscapePageFreeBytes==pageBytes && residency.stats().landscapePageCount==1,
            "the completed recycle slot must return the full page range for reuse");
    if(cycle==0)
      releasedBuffers=tempestProbeGpuBufferCount();
    else
      require(tempestProbeGpuBufferCount()==releasedBuffers,
              "publish/release cycles must not accumulate live buffers while the view remains alive");
    }

  std::filesystem::last_write_time(chunkFile,std::filesystem::last_write_time(chunkFile)+std::chrono::seconds(1));
  const Tempest::Vec3 farPosition={25600,100,100};
  update(farPosition,100000);
  const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
  while(!view.landscapeReady() && std::chrono::steady_clock::now()<deadline) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    update(farPosition,100000);
    }
  update(farPosition,100000); // Consume the worker's error even if readiness settled first.
  require(residency.desired(size_t(0))==ChunkResidency::State::Far && view.landscapeReady() &&
          residency.stats().pending==0 && residency.stats().published==2,
          "a failed Far chunk must settle readiness without being published or queued again");
  update({100,100,100});
  require(view.landscapeReady() && residency.stats().pending==0 && residency.stats().published==3,
          "a failed Far chunk required Near must retry the current file and publish normally");
  }
  {
  // A first synchronous Near read must also recover from a changed source.
  auto reloadWorld=readWorldChunks(directory);
  ChunkResidency residency(table);
  WorldView view(packed.bbox(),"CONTRACT.ZEN");
  view.startLandscapeStreaming(std::move(reloadWorld),residency,0);
  const auto update=[&](const Tempest::Vec3& position) {
    view.prepareLandscapeWork();
    residency.update(position,position,1000);
    view.finishLandscapeUpdate();
    };
  update({100,100,100});
  require(view.landscapeReady() && residency.stats().pending==0 && residency.stats().published==1,
          "a synchronous Near packing error must retry the current file without throwing");
  update({1000000,0,1000000});
  const auto bytes=gothicglb::readFile(chunkFile);
  textFile(chunkFile,"permanently broken landscape chunk");
  size_t errors=0;
  Tempest::Log::setOutputCallback([&](Tempest::Log::Mode mode, const char* text) {
    if(mode==Tempest::Log::Error && std::string_view(text).find("Landscape chunk ")!=std::string_view::npos)
      ++errors;
    });
  try {
    update({100,100,100});
    require(view.landscapeReady() && residency.stats().pending==0 && residency.stats().published==1,
            "a corrupt Near chunk must fail without throwing or blocking readiness");
    update({100,100,100});
    update({1000000,0,1000000});
    update({100,100,100});
    gothicglb::writeFile(chunkFile,bytes.data(),bytes.size());
    update({1000000,0,1000000});
    update({100,100,100});
    }
  catch(...) {
    Tempest::Log::setOutputCallback({});
    throw;
    }
  Tempest::Log::setOutputCallback({});
  require(errors==1 && view.landscapeReady() && residency.stats().pending==0 && residency.stats().published==1,
          "an exhausted Near retry must log once and never retry on later frames or residency changes");
  }
  {
  // The catalogue start (worldchunkcatalogue.h): no stitched mesh; the Near chunk comes from its .wcb into the
  // same page range.
  cookWorldChunks(directory);
  ChunkTable catalogueTable;
  auto landscape=startWorldChunks(directory,{},readWorldChunkManifest(directory),catalogueTable,true);
  (void)WorldCloth::extract(landscape,&catalogueTable);
  require(catalogueTable.source && catalogueTable.source->catalogue() && landscape.polygons.material_indices.empty(),
          "a cooked world must take the catalogue start");
  ChunkResidency residency(catalogueTable);
  // The view as the world load makes it (graphics/landscapestart.h): the stitched landscape's bounds, as the start
  // without the catalogue gives them (packed.bbox() also holds the meshlets' padding).
  const auto made=streamingWorldView(landscape,catalogueTable,"CONTRACT.ZEN");
  auto& view=*made;
  const auto bounds=view.bbox(), expected=PackedMesh::landscapeBbox(readWorldChunks(directory));
  require(bounds.first.x==expected.first.x && bounds.first.y==expected.first.y && bounds.first.z==expected.first.z &&
          bounds.second.x==expected.second.x && bounds.second.y==expected.second.y && bounds.second.z==expected.second.z,
          "the catalogue start's view must take the stitched landscape's bounds");
  view.startLandscapeStreaming(std::move(landscape),residency,0);
  view.prepareLandscapeWork();
  residency.update({100,100,100},{100,100,100},1000);
  view.finishLandscapeUpdate();
  require(view.landscapeReady() && residency.stats().published==1 && catalogueTable.source->reads().cooked==1 &&
          residency.stats().landscapePageUsedBytes==packed.vertices.size()*sizeof(packed.vertices[0])+packed.indices8.size(),
          "the catalogue start must publish the Near chunk from its .wcb into the same page range");
  }
  {
  // Д3 task 9: non-streaming complete landscape (JIVAT_STREAMING=0) from the catalogue without a stitched WorldMesh.
  const auto* prev = std::getenv("JIVAT_STREAMING");
  const std::string prevVal = prev ? prev : "";
  setenv("JIVAT_STREAMING","0",1);
  try {
    ChunkTable nonStreamTable;
    auto landscape=startWorldChunks(directory,{},readWorldChunkManifest(directory),nonStreamTable,true);
    (void)WorldCloth::extract(landscape,&nonStreamTable);
    require(nonStreamTable.source && nonStreamTable.source->catalogue() && landscape.polygons.material_indices.empty(),
            "JIVAT_STREAMING=0 must still take the catalogue start without stitching a whole WorldMesh");
    require(ChunkResidency::create(nonStreamTable)==nullptr,
            "JIVAT_STREAMING=0 must not create ChunkResidency");
    const auto made=streamingWorldView(landscape,nonStreamTable,"CONTRACT.ZEN");
    auto& view=*made;
    view.loadCompleteLandscape(landscape,nonStreamTable);
    require(view.landscapeReady() && nonStreamTable.source->reads().cooked==1,
            "loadCompleteLandscape must publish every non-empty chunk from its .wcb");
    }
  catch(...) {
    if(prev) setenv("JIVAT_STREAMING",prevVal.c_str(),1);
    else unsetenv("JIVAT_STREAMING");
    throw;
    }
  if(prev) setenv("JIVAT_STREAMING",prevVal.c_str(),1);
  else unsetenv("JIVAT_STREAMING");
  }
  device.waitIdle();
  for(uint8_t frame=0;frame<Resources::MaxFramesInFlight;++frame)
    Resources::resetRecycled(frame);
  require(tempestProbeGpuBufferCount()==baseline,"destroying the streaming view must return live page buffers to baseline");
  if(Shaders::options().doBindless) {
    SceneGlobals scene;
    StaticMesh firstMesh(packed),secondMesh(packed);
    VisualObjects grouped(scene,packed.bbox());
    auto animated=Resources::loadMaterial(packed.subMeshes[0].material,true);
    animated.frames={animated.tex,&Resources::fallbackTexture()};
    animated.texAniFPSInv=100;
    const auto& sub=packed.subMeshes[0];
    auto first=grouped.get(firstMesh,animated,sub.iboOffset,sub.iboLength,packed.meshletBounds.data(),DrawCommands::Landscape);
    auto second=grouped.get(secondMesh,animated,sub.iboOffset,sub.iboLength,packed.meshletBounds.data(),DrawCommands::Landscape);
    require(grouped.drawCommands()[0].isBindless() && grouped.drawCommands()[0].maxPayload==2*packed.meshletBounds.size(),
            "animated landscape chunks must share one bindless draw command across mesh buckets");
    device.waitIdle();
    }
  std::cout << "landscape streaming lifetime: 2 Near/Outside cycles, live_buffers=" << baseline << '\n';
}

// -rt 1 (reports/render-features/2026-11-08-rt-revisit/step-1c.md): a chunk brings its landscape BLAS into the ray
// scene when it is published and takes them out when it goes Outside; a teleport away and back publishes it again
// into the same pages and ranges, and the live buffers and structures come back to where they were. The ray scene
// is chosen from the command line once, by Shaders, so this is the test's last case.
void landscapeRtLifetime(const Fixture& fixture) {
  TestApi api;
  Tempest::Device device(api);
  if(!device.properties().raytracing.rayQuery) {
    std::cout << "landscape ray scene lifetime: skipped, the GPU has no ray query\n";
    return;
    }
  static const std::string root=fixture.root.string();
  static const char* args[]={"gothic-mesh-gltf-test","-g",root.c_str(),"-rt","1"};
  static CommandLine rtCommandLine(5,args);
  {
  Resources resources(device);
  Shaders shaders;
  shaders.waitCompiler();
  fixture.mount();
  require(Shaders::options().doRtScene,"-rt 1 on a GPU with ray query must turn the ray scene on");
  const auto source=loadGltfMesh(fixture.root/"meshes/test/opaque.glb");
  // a triangle in each of the chunks (0,0) and (1,0)
  asset::WorldMesh world;
  world.materials={source.sub_meshes[0].mat};
  world.vertices={{100,100,100},{100,200,100},{200,100,100},{6500,100,100},{6500,200,100},{6600,100,100}};
  world.features={{{0,0},0xffffffffu,{0,0,1}},{{0,1},0xffffffffu,{0,0,1}},{{1,0},0xffffffffu,{0,0,1}}};
  world.polygons.vertex_indices={0,1,2,3,4,5};
  world.polygons.feature_indices={0,1,2,0,1,2};
  world.polygons.material_indices={0,0};
  world.polygons.lightmap_indices={-1,-1};
  world.polygons.flags.resize(2);
  PackedMesh packed(world,PackedMesh::PK_VisualLnd);
  for(const auto& sub:packed.subMeshes)
    require(Resources::loadMaterial(sub.material,true).alpha==Material::Solid,"the ray scene fixture must be solid");
  Gothic gothic;
  const auto directory=fixture.root/"landscape-rt-lifetime";
  writeWorldChunks(world,{"CONTRACT.ZEN",0,0},directory);
  ChunkTable table;
  world=readWorldChunks(directory,{},&table);
  require(table.entries.size()==2,"the ray scene fixture must span two chunks");
  device.waitIdle();
  for(uint8_t frame=0;frame<Resources::MaxFramesInFlight;++frame)
    Resources::resetRecycled(frame);
  const auto baselineBuffers=tempestProbeGpuBufferCount();
  const auto baselineStructures=tempestProbeAccelerationStructureCount();
  {
  ChunkResidency residency(table);
  WorldView view(packed.bbox(),"CONTRACT.ZEN");
  view.startLandscapeStreaming(std::move(world),residency,0);
  uint8_t frame=0;
  // a frame: residency, then the ray scene as the renderer updates it, and the frame's recycle slot once it completed
  const auto update=[&](const Tempest::Vec3& position) {
    view.prepareLandscapeWork();
    residency.update(position,position,1000);
    view.finishLandscapeUpdate();
    auto command=device.commandBuffer();
    {
    auto encoder=command.startEncoding(device);
    view.updateRtScene(encoder,frame);
    }
    device.submit(command).wait();
    frame=uint8_t((frame+1)%Resources::MaxFramesInFlight);
    Resources::resetRecycled(frame);
    };
  const auto& scene=view.sceneGlobals().rtScene;
  size_t structures=0,buffers=0;
  uint32_t entries=0;
  for(size_t cycle=0;cycle<2;++cycle) {
    update({150,100,150});
    require(residency.stats().published==2*(cycle+1) && residency.stats().landscapePageCount==1,
            "Near must publish both chunks into one page");
    const auto stats=scene.stats();
    require(stats.landscapeSlots==2 && stats.landscapeShown==2,
            "every published chunk must hold its solid BLAS as an active landscape instance");
    require(residency.stats().landscapePageUsedBytes==2*(PackedMesh::MaxVert*sizeof(Resources::Vertex)+PackedMesh::MaxPrim*4+
                                                            PackedMesh::MaxInd*sizeof(uint32_t)),
            "with the ray scene a page keeps the meshlets' 32-bit indices as well");
    if(cycle==0)
      entries=stats.entries;
    else
      require(stats.entries==entries,"chunks published again must reuse the ranges of rtDesc");
    // The second chunk of the page reads its triangles from its own range: its 32-bit indices count from the page's
    // first vertex, and its geometry starts at its first meshlet (a chunk-local index would build the first chunk's).
    {
    std::vector<const StaticMesh*> meshes;
    for(const auto& bucket:view.drawBuckets().buckets())
      if(bucket.staticMesh!=nullptr && std::find(meshes.begin(),meshes.end(),bucket.staticMesh)==meshes.end())
        meshes.push_back(bucket.staticMesh);
    require(meshes.size()==2,"both published chunks must register their meshes in draw buckets");
    std::vector<uint32_t> indices(2*PackedMesh::MaxInd);
    device.readBytes(meshes[0]->rtIbo(),indices.data(),indices.size()*sizeof(uint32_t));
    for(const auto* mesh:meshes) {
      require(&mesh->rtIbo()==&meshes[0]->rtIbo() && mesh->firstMeshlet()<2,"both chunks must share the page's indices");
      const auto first=mesh->firstMeshlet();
      require(mesh->rtFirstIndex(0)==first*PackedMesh::MaxInd,"a chunk's geometry for rays must start at its first meshlet");
      for(size_t i=first*PackedMesh::MaxInd;i<(first+1)*PackedMesh::MaxInd;++i)
        require(indices[i]>=first*PackedMesh::MaxVert && indices[i]<(first+1)*PackedMesh::MaxVert,
                "a chunk's 32-bit indices must address its own vertices in the page");
      }
    }
    // a teleport away: both chunks go Outside, their instances leave at once and their BLAS after the fence
    update({1000000,0,1000000});
    require(residency.stats().released==2*(cycle+1),"Outside must release both chunks");
    require(scene.stats().landscapeSlots==0 && scene.stats().landscapeShown==0,
            "released chunks must leave no landscape instance in the ray scene");
    // the frames in flight may still trace the released BLAS: Resources::recycle keeps them until their frame slot
    const auto released=tempestProbeAccelerationStructureCount();
    for(uint8_t i=0;i<Resources::MaxFramesInFlight;++i)
      update({1000000,0,1000000});
    device.waitIdle();
    require(released>=tempestProbeAccelerationStructureCount()+2,
            "a released chunk's BLAS must outlive the frames in flight in Resources::recycle");
    if(cycle==0) {
      structures=tempestProbeAccelerationStructureCount();
      buffers=tempestProbeGpuBufferCount();
      }
    else {
      require(tempestProbeAccelerationStructureCount()==structures && tempestProbeGpuBufferCount()==buffers,
              "publish/release cycles must not accumulate BLAS or buffers while the view remains alive");
      }
    }
  require(structures>baselineStructures,"the view must keep its TLAS while it is alive");
  }
  device.waitIdle();
  for(uint8_t frame=0;frame<Resources::MaxFramesInFlight;++frame)
    Resources::resetRecycled(frame);
  require(tempestProbeAccelerationStructureCount()==baselineStructures && tempestProbeGpuBufferCount()==baselineBuffers,
          "destroying the streaming view must return the live structures and buffers to baseline");
  std::cout << "landscape ray scene lifetime: 2 Near/Outside cycles of 2 chunks, structures=" << baselineStructures
            << " buffers=" << baselineBuffers << '\n';
  }
  device.waitIdle();
  }

void staticVisualLifetime(Tempest::Device& device) {
  setenv("JIVAT_TEXTURE_STREAMING","1",1);
  setenv("JIVAT_TEXTURE_BUDGET_MB","0",1);
  Resources::configureTextures("0","0");
  Gothic gothic;
  ChunkTable table;
  table.entries.push_back({{0,0},"",{0,0,0},{6400,1000,6400},1});
  ChunkResidency residency(table);
  WorldView view(std::pair{Tempest::Vec3{0,0,0},Tempest::Vec3{6400,1000,6400}},"CONTRACT.ZEN");
  view.setTextureResidency(&residency);
  WorldEntities::Simulation simulation("CONTRACT.ZEN");
  WorldEntities::ComponentStream stream(simulation,{8,65536,4096},{});
  view.startVisualStreaming(residency,stream);
  const auto* proto=Resources::loadMesh("OWN_OPAQUE.3DS");
  asset::VisualDecal decal;
  decal.name="VOB_DECAL.TGA";
  decal.dimension={50,50};
  const auto* decalProto=Resources::decalMesh(decal);
  require(proto!=nullptr && decalProto!=nullptr,"static vob lifetime requires mesh and decal prototypes");
  const std::array textures={proto->attach[0].sub[0].material.tex,decalProto->attach[0].sub[0].material.tex};
  require(std::all_of(textures.begin(),textures.end(),[](auto* texture) { return texture!=nullptr && texture->w()==4; }),
          "static vob lifetime must use resident mesh and decal textures");
  // Keep the physics cell fixed while graphics moves between Near, Far and Outside.
  auto physics=TerrainQueries::createMoving(std::make_shared<CollisionPages>(),{1,1});
  const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(5);
  while(!physics->terrainWindow().canAdvance({{0,0},{0,0},{0,0},{0,0}})) {
    require(std::chrono::steady_clock::now()<until,"missing VOB-only physics cell");
    std::this_thread::yield();
    }
  ObjVisual meshVisual,decalVisual;
  MeshGltfTest::attach(meshVisual,view,proto,{100,100,100});
  MeshGltfTest::attachCollision(meshVisual,*physics);
  MeshGltfTest::attach(decalVisual,view,decalProto,{200,100,100});
  require(!MeshGltfTest::drawable(meshVisual) && !MeshGltfTest::drawable(decalVisual),
          "Outside registration must retain prototypes without creating draw instances");
  require(physics->collision().bodyCount()==1,"an unpublished mesh must retain its collision");
  const auto update=[&](const Tempest::Vec3& position, float range=1000, bool publish=true) {
    const auto epoch=physics->geometryEpoch();
    view.prepareLandscapeWork();
    residency.update(position,position,range);
    if(publish) stream.pump({65536,65536,WorldEntities::ComponentQueue::Time::max(),true});
    view.finishLandscapeUpdate();
    Resources::updateTextures(&residency);
    require(physics->geometryEpoch()==epoch && physics->collision().bodyCount()==1,
            "render residency changed the static collision");
    };
  const auto textureWidth=[&](const Tempest::Vec3& position, int width, float range=1000) {
    const auto matches=[&] {
      return std::all_of(textures.begin(),textures.end(),[&](auto* texture) { return texture->w()==width; });
      };
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while(!matches() && std::chrono::steady_clock::now()<deadline) {
      update(position,range);
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
    require(matches(),width==1 ? "Outside must release all mesh/decal texture demand" :
                                "Resident Near/Far visuals must restore mesh/decal texture demand");
    };
  const Tempest::Vec3 near={100,100,100},outside={1000000,0,1000000};
  update({25600,100,100},100000,false);
  require(residency.stats().vobFar==2 && residency.stats().vobPending==2 &&
          residency.stats().vobNearMissing==0 && !view.landscapeReady(),
          "Far readiness must account for unpublished mesh and decal instances");
  size_t clusters=0;
  for(size_t cycle=0;cycle<2;++cycle) {
    update(near);
    const auto& stats=residency.stats();
    require(MeshGltfTest::drawable(meshVisual) && MeshGltfTest::drawable(decalVisual) &&
            stats.vobNear==2 && stats.vobCreated==2*(cycle+1) && stats.vobNearMissing==0 &&
            stats.vobNearMissingSeconds==0,
            "Near must synchronously publish both static visuals without a missing interval");
    textureWidth(near,4);
    if(cycle==0)
      clusters=view.clusters().size();
    else
      require(view.clusters().size()==clusters,"republishing static vobs must reuse their draw-instance slots");
    update(outside);
    require(!MeshGltfTest::drawable(meshVisual) && !MeshGltfTest::drawable(decalVisual) &&
            stats.vobOutside==2 && stats.vobReleased==2*(cycle+1) && stats.vobPending==0 &&
            meshVisual.protoMesh()==proto && decalVisual.protoMesh()==decalProto,
            "Outside must release draw instances while retaining both prototypes");
    textureWidth(outside,1);
    auto changed=Tempest::Matrix4x4::mkIdentity();
    changed.translate(300.f+float(cycle),200,100);
    meshVisual.setObjMatrix(changed);
    }
  update(near);
  textureWidth(near,4);
  const auto matrix=MeshGltfTest::matrix(meshVisual);
  require(close(matrix[3][0],301) && close(matrix[3][1],200) && close(matrix[3][2],100) &&
          view.clusters().size()==clusters && residency.stats().vobNearMissing==0,
          "returning Near must restore the latest deferred transform without accumulating instances");
  const auto epoch=physics->geometryEpoch();
  auto hidden=matrix;
  hidden.set(3,1,-1.e6f);
  meshVisual.setRenderMatrix(hidden);
  meshVisual.setRenderMatrix(matrix);
  require(physics->geometryEpoch()==epoch,"hiding a mesh moved its collision");
  // A vob-only cell has no Far landscape, but its published draw instances
  // must keep texture demand until the vob cell itself leaves Far.
  table.entries[0].triangleCount=0;
  const Tempest::Vec3 far={25600,100,100};
  const auto createdBeforeFar=residency.stats().vobCreated;
  const auto releasedBeforeFar=residency.stats().vobReleased;
  update(far,100000);
  require(MeshGltfTest::drawable(meshVisual) && MeshGltfTest::drawable(decalVisual) &&
          residency.stats().vobCreated==createdBeforeFar && residency.stats().vobReleased==releasedBeforeFar,
          "Near to Far must retain vob-only cell views without releasing or recreating instances");
  textureWidth(far,4,100000);
  for(size_t frame=0;frame<32;++frame)
    update(far,100000);
  require(residency.stats().vobFar==2 && MeshGltfTest::drawable(meshVisual) &&
          MeshGltfTest::drawable(decalVisual) && textures[0]->w()==4 && textures[1]->w()==4,
          "published Far vobs in a cell without landscape must retain their texture demand");
  update(outside);
  textureWidth(outside,1);
  {
  // Compact a queued component cell, then move the displaced owner before publication.
  const WorldEntities::Model model{"OWN_OPAQUE.3DS"};
  const WorldEntities::Key keys[]={{"first"},{"middle"},{"last"}};
  ObjVisual first,middle,last;
  auto place=[&](ObjVisual& visual,size_t index,float x) {
    auto pose=Tempest::Matrix4x4::mkIdentity();
    pose.translate(x,100,100);
    visual.setComponent(view,keys[index],model,pose,&stream);
    };
  place(first,0,100);
  place(middle,1,200);
  place(last,2,300);
  update(near,1000,false);
  middle=ObjVisual();
  ObjVisual moved(std::move(last));
  update(near);
  require(residency.stats().vobNear==4 && !residency.stats().vobPending &&
          MeshGltfTest::drawable(first) && MeshGltfTest::drawable(moved) &&
          close(MeshGltfTest::matrix(first)[3][0],100) && close(MeshGltfTest::matrix(moved)[3][0],300),
          "compaction and move must preserve both queued component owners");
  update(outside);
  require(!MeshGltfTest::drawable(first) && !MeshGltfTest::drawable(moved),
          "Outside must release both surviving components");
  place(middle,1,400);
  update(near,1000,false);
  update(outside);
  require(!MeshGltfTest::drawable(middle) && !MeshGltfTest::drawable(moved) && !residency.stats().vobPending,
          "evicting a queued cell must cancel publication after key reuse");
  update(near);
  require(residency.stats().vobNear==5 && !residency.stats().vobNearMissing &&
          MeshGltfTest::drawable(middle) && MeshGltfTest::drawable(moved) &&
          close(MeshGltfTest::matrix(middle)[3][0],400) && close(MeshGltfTest::matrix(moved)[3][0],300),
          "reactivating a removed key must not alias the displaced component");
  update(outside);
  }
  textureWidth(outside,1);
  device.waitIdle();
  unsetenv("JIVAT_TEXTURE_STREAMING");
  unsetenv("JIVAT_TEXTURE_BUDGET_MB");
  Resources::configureTextures();
  std::cout << "static vob streaming lifetime: 2 Near/Outside/Near cycles, texture demand released\n";
  }

void itemVisualLifetime(Tempest::Device& device) {
  setenv("JIVAT_TEXTURE_STREAMING","1",1);
  setenv("JIVAT_TEXTURE_BUDGET_MB","0",1);
  Resources::configureTextures("0","0");
  Gothic gothic;
  ChunkTable table;
  table.entries.push_back({{0,0},"",{0,0,0},{6400,1000,6400},1});
  ChunkResidency residency(table);
  WorldView view(std::pair{Tempest::Vec3{0,0,0},Tempest::Vec3{6400,1000,6400}},"CONTRACT.ZEN");
  view.setTextureResidency(&residency);
  WorldEntities::Simulation simulation("CONTRACT.ZEN");
  WorldEntities::ComponentStream stream(simulation,{8,65536,4096},{});
  view.startVisualStreaming(residency,stream);
  const auto* proto=Resources::loadMesh("OWN_OPAQUE.3DS");
  require(proto!=nullptr,"world item lifetime requires a mesh prototype");
  const auto* texture=proto->attach[0].sub[0].material.tex;
  require(texture!=nullptr,"world item lifetime requires a resident texture");
  auto immediate=view.addView(proto,3);
  const auto material=immediate.node(0).material();
  immediate={};
  ObjVisual visual;
  MeshGltfTest::attach(visual,view,proto,{100,100,100},true,3);
  require(!MeshGltfTest::drawable(visual),"Outside world item registration must not create a view");
  const auto update=[&](const Tempest::Vec3& position, float range=1000, bool publish=true) {
    view.prepareLandscapeWork();
    residency.update(position,position,range);
    if(publish) stream.pump({65536,65536,WorldEntities::ComponentQueue::Time::max(),true});
    view.finishLandscapeUpdate();
    Resources::updateTextures(&residency);
    };
  const auto textureWidth=[&](const Tempest::Vec3& position, int width) {
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while(texture->w()!=width && std::chrono::steady_clock::now()<deadline) {
      update(position);
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
    require(texture->w()==width,"world item view residency must control its texture demand");
    };
  const Tempest::Vec3 near={100,100,100},outside={1000000,0,1000000};
  update({25600,100,100},100000,false);
  require(residency.stats().vobFar==1 && residency.stats().vobPending==1 &&
          !MeshGltfTest::drawable(visual),"Far world item views must use the publication queue");
  size_t clusters=0;
  auto deferred=Tempest::Matrix4x4::mkIdentity();
  for(size_t cycle=0;cycle<2;++cycle) {
    update(near);
    textureWidth(near,4);
    require(MeshGltfTest::drawable(visual) && residency.stats().vobNear==1 &&
            residency.stats().vobNearMissing==0 && residency.stats().vobNearMissingSeconds==0 &&
            MeshGltfTest::material(visual)==material,
            "Near must publish the world item synchronously with its original material");
    if(cycle==0)
      clusters=view.clusters().size();
    else
      require(view.clusters().size()==clusters,"world item cycles must reuse draw-instance slots");
    update(outside);
    textureWidth(outside,1);
    require(!MeshGltfTest::drawable(visual) && visual.protoMesh()==proto &&
            residency.stats().vobReleased==cycle+1 && residency.stats().vobPending==0,
            "Outside must release only the world item view and retain its CPU prototype");
    deferred.identity();
    deferred.translate(300.f+float(cycle),200,100);
    deferred.rotateOY(35);
    visual.setObjMatrix(deferred);
    }
  ObjVisual moved(std::move(visual));
  update(near);
  textureWidth(near,4);
  const auto matrix=MeshGltfTest::matrix(moved);
  require(matrix==deferred &&
          MeshGltfTest::material(moved)==material && view.clusters().size()==clusters,
          "moving the item owner must retain registration, deferred pose and material");
  auto distant=matrix;
  distant.set(3,0,outside.x);
  distant.set(3,2,outside.z);
  moved.setObjMatrix(distant);
  update(near);
  require(!MeshGltfTest::drawable(moved) && residency.stats().vobOutside==1 && residency.stats().vobNear==0,
          "a moving world item must release its view when crossing into an Outside cell");
  textureWidth(near,1);
  moved.setObjMatrix(matrix);
  update(near);
  require(MeshGltfTest::drawable(moved) && residency.stats().vobNear==1 && residency.stats().vobNearMissing==0,
          "a moving world item must publish synchronously when crossing back into Near");
  moved=ObjVisual();
  update(near);
  textureWidth(near,1);
  require(residency.stats().vobNear==0 && residency.stats().vobOutside==0 && residency.stats().vobPending==0,
          "pickup must remove the item from residency and release its texture demand");
  MeshGltfTest::attach(moved,view,proto,near,true,3);
  update(near);
  textureWidth(near,4);
  require(MeshGltfTest::drawable(moved) && residency.stats().vobNear==1 &&
          residency.stats().vobNearMissing==0 && view.clusters().size()==clusters,
          "a dropped item must register in its current cell without leaking draw-instance slots");
  moved=ObjVisual();
  update(near);
  textureWidth(near,1);
  device.waitIdle();
  unsetenv("JIVAT_TEXTURE_STREAMING");
  unsetenv("JIVAT_TEXTURE_BUDGET_MB");
  Resources::configureTextures();
  std::cout << "world item streaming lifetime: 2 Near/Outside/Near cycles, move, pickup/drop, texture demand released\n";
  }

void mobsiVisualLifetime(Tempest::Device& device) {
  setenv("JIVAT_TEXTURE_STREAMING","1",1);
  setenv("JIVAT_TEXTURE_BUDGET_MB","0",1);
  Resources::configureTextures("0","0");
  Gothic gothic;
  ChunkTable table;
  table.entries.push_back({{0,0},"",{0,0,0},{6400,1000,6400},1});
  ChunkResidency residency(table);
  WorldView view(std::pair{Tempest::Vec3{0,0,0},Tempest::Vec3{6400,1000,6400}},"CONTRACT.ZEN");
  view.setTextureResidency(&residency);
  WorldEntities::Simulation simulation("CONTRACT.ZEN");
  WorldEntities::ComponentStream stream(simulation,{8,65536,4096},{});
  view.startVisualStreaming(residency,stream);
  const auto* proto=Resources::loadMesh("OWN_MODEL_ROTATION.MDL");
  require(proto!=nullptr && proto->skeleton!=nullptr && proto->attach.size()==1 && !proto->submeshId.empty(),
          "mobsi lifetime requires a model with a skeleton and a drawable attachment");
  const auto* skeleton=proto->skeleton.get();
  const auto root=skeleton->findNode(proto->attach[0].name),slot=skeleton->findNode("ZS_POS0");
  require(root<skeleton->nodes.size() && slot<skeleton->nodes.size(),
          "mobsi lifetime requires a body bone and a logical usage attachment point");
  const auto* texture=proto->attach[0].sub[0].material.tex;
  require(texture!=nullptr,"mobsi lifetime must use a real texture demand");
  Animation::Sequence sequence;
  sequence.name="T_MOBSI_TEST";
  sequence.data=std::make_shared<Animation::AnimData>();
  sequence.data->fpsRate=1;
  sequence.data->numFrames=2;
  sequence.data->nodeIndex={uint32_t(root)};
  sequence.data->samples={{{0,0,0},{1,0,0,0}},{{0,0,0},{.70710678f,0,.70710678f,0}}};
  ObjVisual visual;
  const Tempest::Vec3 near={100,100,100},outside={1000000,0,1000000};
  MeshGltfTest::attachModel(visual,view,proto,near);
  const auto* slotProto=Resources::loadMesh("OWN_SLOT.3DS");
  require(slotProto!=nullptr && slotProto->attach.size()==1 && slotProto->attach[0].sub.size()==1,
          "mobsi slot fixture must have a textured mesh");
  auto slotView=view.addView("OWN_SLOT.3DS",1,0,1);
  require(!slotView.isEmpty(),"mobsi slot fixture must create the requested material variant");
  const auto* slotTexture=slotView.node(0).material().tex;
  require(slotTexture==Resources::loadMaterialAlbedo("SLOT_V1.TGA") &&
          slotTexture!=slotProto->attach[0].sub[0].material.tex,
          "mobsi slot fixture must select a texture distinct from its prototype's default material");
  visual.setSlotItem(MeshGltfTest::slotItem(std::move(slotView),1),"ZS_POS0");
  const std::array textures={texture,slotTexture};
  auto* pose=&MeshGltfTest::modelPose(visual);
  require(!MeshGltfTest::modelDrawable(visual) && !MeshGltfTest::modelSlotDrawable(visual) &&
          MeshGltfTest::modelSlotProto(visual)==slotProto && pose->boneCount()==skeleton->nodes.size() &&
          MeshGltfTest::startModelAnimation(visual,sequence),
          "Outside must retain a usable skeleton, solver and slot item without creating draw instances");
  pose->update(0,true);
  const auto initialSlot=visual.bone(slot);
  const auto update=[&](const Tempest::Vec3& position) {
    view.prepareLandscapeWork();
    residency.update(position,position,1000);
    stream.pump({65536,65536,WorldEntities::ComponentQueue::Time::max(),true});
    view.finishLandscapeUpdate();
    Resources::updateTextures(&residency);
    };
  const auto textureWidth=[&](const Tempest::Vec3& position, int width) {
    const auto matches=[&] {
      return std::all_of(textures.begin(),textures.end(),[&](auto* item) { return item->w()==width; });
      };
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while(!matches() && std::chrono::steady_clock::now()<deadline) {
      update(position);
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
    require(matches(),width==1 ? "Outside mobsi must release body and slot variant texture demand" :
                                "Near mobsi must restore body and slot variant texture demand");
    };
  size_t clusters=0;
  for(size_t cycle=0;cycle<2;++cycle) {
    update(near);
    require(MeshGltfTest::modelDrawable(visual) && MeshGltfTest::modelSlotDrawable(visual) && residency.stats().vobNear==1 &&
            residency.stats().vobCreated==cycle+1 && residency.stats().vobNearMissing==0 &&
            residency.stats().vobNearMissingSeconds==0,
            "Near must synchronously publish mobsi and include it in the missing-view counters");
    sameMatrix(MeshGltfTest::modelMatrix(visual),visual.bone(root),
               "a newly published mobsi body must use its current bone pose");
    sameMatrix(MeshGltfTest::modelSlotMatrix(visual),visual.bone(slot),
               "an item inserted outside residency must appear on its current posed attachment point");
    require(MeshGltfTest::modelSlotTexture(visual)==slotTexture,
            "republishing a mobsi slot item must preserve its selected material variant");
    textureWidth(near,4);
    if(cycle==0)
      clusters=view.clusters().size();
    else
      require(view.clusters().size()==clusters,"republishing mobsi must reuse its draw-instance slots");
    update(outside);
    require(!MeshGltfTest::modelDrawable(visual) && !MeshGltfTest::modelSlotDrawable(visual) && residency.stats().vobOutside==1 &&
            residency.stats().vobReleased==cycle+1 && residency.stats().vobPending==0 &&
            visual.protoMesh()==proto && &MeshGltfTest::modelPose(visual)==pose &&
            pose->isInAnim(sequence.name) && MeshGltfTest::modelSlotProto(visual)==slotProto,
            "Outside must release mobsi and slot draw instances while retaining proto, pose and animation state");
    textureWidth(outside,1);
    require(pose->update(500*(cycle+1),true) && pose->isInAnim(sequence.name),
            "mobsi pose must continue animating while its body is absent");
    }
  const auto currentSlot=visual.bone(slot);
  require(!close(currentSlot.at(3,0),initialSlot.at(3,0)) || !close(currentSlot.at(3,2),initialSlot.at(3,2)),
          "logical usage attachment points must follow the animation outside residency");
  const auto animationState=visual.animNames();
  update(near);
  textureWidth(near,4);
  sameMatrix(MeshGltfTest::modelMatrix(visual),visual.bone(root),
             "returning Near must restore the current animated body rather than its initial frame");
  sameMatrix(MeshGltfTest::modelSlotMatrix(visual),visual.bone(slot),
             "returning Near must restore the slot item at its current animated attachment point");
  require(view.clusters().size()==clusters && residency.stats().vobNearMissing==0 &&
          &MeshGltfTest::modelPose(visual)==pose && visual.animNames()==animationState &&
          MeshGltfTest::modelSlotTexture(visual)==slotTexture,
          "recreating a mobsi body must neither accumulate instances nor reset its animation");
  update(outside);
  textureWidth(outside,1);
  device.waitIdle();
  unsetenv("JIVAT_TEXTURE_STREAMING");
  unsetenv("JIVAT_TEXTURE_BUDGET_MB");
  Resources::configureTextures();
  std::cout << "mobsi streaming lifetime: 2 Near/Outside/Near cycles, resident animated pose, texture demand released\n";
  }

void treeHiZBoundsCases() {
  using Tempest::Vec3;
  const auto spruce = [](float crownX, float barkHeight) {
    asset::StaticMesh mesh;
    mesh.positions = {{10,100,20},{25,100,22},{12,barkHeight,24},
                      {crownX,700,80},{crownX+120,600,110},{crownX+50,1000,60}};
    mesh.bbox = {{10,100,20},{crownX+120,barkHeight,110}};
    for(const auto* name : {"HIZ_TREE_BARK.TGA", "HIZ_TREE_CROWN.TGA"}) {
      const auto first = uint16_t(mesh.sub_meshes.size()*3);
      auto& part = mesh.sub_meshes.emplace_back();
      part.mat.name = part.mat.texture = name;
      part.wedges = {{{0,0,1},{0,0},first},{{0,0,1},{1,0},uint16_t(first+1)},{{0,0,1},{0,1},uint16_t(first+2)}};
      part.triangles.push_back({{0,1,2}});
      }
    return mesh;
    };

  PackedMesh packed(spruce(220,1200),PackedMesh::PK_Visual,true);
  packed.addLevel(spruce(160,1100),150);
  const StaticMesh mesh(packed);
  const auto box = [&](size_t material, uint8_t stage, float height) {
    const auto level = mesh.pickLevel(stage,height,false);
    const auto& sub = mesh.sub.at(material);
    const auto [first,count] = mesh.levelMeshlets(sub.iboOffset,sub.iboLength,level.glb);
    const auto* bounds = mesh.treeHiZBox(first,count);
    require(bounds!=nullptr,"the HiZ box must exist for the selected material and meshlet slice");
    return *bounds;
    };
  const auto bark = box(0,0,151), coarseBark = box(0,0,149);
  const auto crown = box(1,0,151), coarseCrown = box(1,0,149);
  require(bark.min==Vec3(10,100,20) && bark.max==Vec3(25,1200,24) &&
          crown.min==Vec3(220,600,60) && crown.max==Vec3(340,1000,110) &&
          coarseBark.min==bark.min && coarseBark.max==Vec3(25,1100,24) &&
          coarseCrown.min==Vec3(160,600,60) && coarseCrown.max==Vec3(280,1000,110),
          "the rest boxes must exclude the other material, the other level and meshlet padding");

  const uint32_t bits = FoliageWind::pack(mesh.sub[1].material.foliage,FoliageWind::Both);
  const float reach = mesh.bbox.bbox[1].y;
  const Vec3 axes[3] = {Vec3(1,0,0),Vec3(0,1.2f,0),Vec3(0.96f,0,0.28f)};
  const float full = FoliageTree::travel(bits,reach);
  const auto growAt = [&](float distance, float px) {
    return FoliageTree::travel(bits,reach,FoliageTree::fade(bits,reach,axes[1].length(),distance,px));
    };
  const float partial = growAt(10000,1080);
  require(growAt(1000,1080)==full && partial>0.f && partial<full && growAt(50000,1080)==0.f &&
          growAt(50000,0)==full,"the box must follow the vertex wind fade and keep full travel with the fade off");
  for(const float distance : {1000.f,10000.f,50000.f}) {
    const auto fade = FoliageTree::fade(bits,reach,axes[1].length(),distance,1080);
    for(int i=0; i<64; ++i) {
      const float phase = float(i)/64.f, angle = 2.f*float(M_PI)*phase;
      FoliageWind::Scene wind;
      wind.wind = {std::sin(angle),std::cos(angle),1,1};
      wind.phase = {phase,phase,phase,phase};
      wind.swing = {phase,0,0,0};
      const auto moved = FoliageTree::bend(crown.max,0xFFB04BFFu,bits,reach,axes,Vec3(),wind,{},false,fade);
      require((moved-crown.max).length()<=growAt(distance,1080)+0.001f,
              "the faded box must contain the wind's travel throughout the gust");
      }
    }
  }

void maskBc1Policy(const Fixture& fixture) {
  std::filesystem::create_directories(fixture.root/"materials");
  alphaDdsFile(fixture.root/"materials/transparent-bc1.dds",true);
  alphaDdsFile(fixture.root/"materials/opaque-bc1.dds",false);
  alphaDdsFile(fixture.root/"materials/opaque-bc3.dds",false,true);
  textFile(fixture.root/"materials/materials.json",R"({
    "OWN_TEST_BARREL_WOOD.TGA":{"albedo":"transparent-bc1.dds"},
    "ORIGINAL.TGA":{"albedo":"transparent-bc1.dds"},
    "SLOT_V0.TGA":{"albedo":"transparent-bc1.dds"},
    "SLOT_V1.TGA":{"albedo":"opaque-bc3.dds"},
    "OPAQUE_BC1.TGA":{"albedo":"opaque-bc1.dds"},
    "OPAQUE_BC3.TGA":{"albedo":"opaque-bc3.dds"},
    "HIZ_TREE_BARK.TGA":{"albedo":"opaque-bc1.dds","foliage":{"anchor":"tree","wind":4,"flutter":0}},
    "HIZ_TREE_CROWN.TGA":{"albedo":"opaque-bc3.dds","foliage":{"anchor":"tree","wind":4,"flutter":4}}
  })");
  for(const bool hi:{false,true}) {
    zenkit::Font font;
    font.name="METADATA_DOES_NOT_NAME_THE_ATLAS";
    font.height=hi ? 25u : 17u;
    font.glyphs.resize(256);
    for(size_t i=0;i<font.glyphs.size();++i) {
      auto& glyph=font.glyphs[i];
      glyph.width=uint8_t(hi ? 2+i%5 : 3+i%11);
      glyph.uv[0]={-.25f,0.f};
      glyph.uv[1]={.75f,1.25f};
      }
    auto output=zenkit::Write::to(fixture.root/"_work"/(hi ? "ORIGINAL_HI.FNT" : "ORIGINAL.FNT"));
    font.save(output.get());
    }
  GlbOptions options;
  options.alpha = "MASK";
  glbFile(fixture.root/"meshes/test/own.glb",options);
  glbFile(fixture.root/"meshes/test/opaque.glb");
  const auto colorPath = fixture.root/"meshes/test/vertex-color.glb";
  colorGlbFile(colorPath,2);
  options = {};
  options.texture = "SLOT_V0.TGA";
  glbFile(fixture.root/"meshes/test/slot.glb",options);
  options = {};
  options.rotated = true;
  glbFile(fixture.root/"meshes/test/oblique.glb",options);
  const auto rotation = modelFiles(fixture);
  std::filesystem::copy_file(fixture.root/"_work/OWN_MODEL.MDL",fixture.root/"_work/OWN_MODEL_ROTATION.MDL");
  std::filesystem::copy_file(fixture.root/"_work/OWN_MODEL.MDL",fixture.root/"_work/OWN_MODEL_MASK.MDL");
  const auto scaled = modelFiles(fixture,ModelOptions{false,false,false,true});
  std::filesystem::copy_file(fixture.root/"_work/OWN_MODEL.MDL",fixture.root/"_work/OWN_MODEL_SCALED.MDL");
  const auto reflected = modelFiles(fixture,ModelOptions{false,false,true,true});
  std::filesystem::copy_file(fixture.root/"_work/OWN_MODEL.MDL",fixture.root/"_work/OWN_MODEL_REFLECTED.MDL");
  originalFile(fixture.root/"_work/NATIVE.MRM");
  fixture.index(R"({
    "OWN_MESH":{"glb":"test/own.glb"},
    "OWN_OPAQUE":{"glb":"test/opaque.glb"},
    "OWN_COLOR":{"glb":"test/vertex-color.glb"},
    "OWN_SLOT":{"glb":"test/slot.glb"},
    "OWN_MODEL_ROTATION":{"glb":"test/opaque.glb"},
    "OWN_MODEL_MASK":{"glb":"test/own.glb"},
    "OWN_MODEL_SCALED":{"glb":"test/oblique.glb"},
    "OWN_MODEL_REFLECTED":{"glb":"test/oblique.glb"}
  })");

  TestApi api;
  Tempest::Device device(api);
  {
    Resources resources(device);
    Shaders shaders;
    shaders.waitCompiler();
    fixture.mount();
    treeHiZBoundsCases();
    resourceColorCase(device,colorPath);
    const auto& font=Resources::font("ORIGINAL.extra.tga",Resources::FontType::Normal,1.25f);
    require(font.pixelSize()==21 && font.textSize("A B")==Tempest::Size(35,21),
            "native font must retain scaled source advances and height");
    require(font.textSize(1,"A B")==Tempest::Size(16,42) && font.lineCount(1,"A B")==2,
            "font atlas must resolve from the requested first-dot stem, despite unrelated font metadata");
    require(&font==&Resources::font("ORIGINAL.extra.tga",Resources::FontType::Normal,1.25f),
            "an exact repeated font request must reuse its cached instance");
    const auto& red=Resources::font("ORIGINAL.extra.tga",Resources::FontType::Red,1.25f);
    const auto& unscaled=Resources::font("ORIGINAL.extra.tga",Resources::FontType::Normal,1.f);
    require(&red!=&font && red.textSize("A B")==font.textSize("A B") &&
            &unscaled!=&font && unscaled.textSize("A B")==Tempest::Size(29,17),
            "font cache keys must retain both type and exact scale");
    require(unscaled.textSize("Ł").w>0 && unscaled.textSize("Ł")!=unscaled.textSize("🙂") &&
            font.textSize("Ł")==red.textSize("Ł"),
            "a stock font must draw the embedded Polish glyph with the selected scale across tints");
    const auto& hi=Resources::font("ORIGINAL.extra.tga",Resources::FontType::Hi,1.f);
    require(hi.textSize(1,"A B")==Tempest::Size(3,50) && hi.textSize("A B")==Tempest::Size(9,25),
            "Hi requests must use their own native metrics and atlas");
    const auto& missing=Resources::font("ORIGINAL_HI.tga",Resources::FontType::Hi,3.f);
    require(missing.pixelSize()==0 && missing.textSize("A")==Tempest::Size(10,0) &&
            missing.lineCount(1,"A")==0 &&
            &missing==&Resources::font("ORIGINAL_HI.tga",Resources::FontType::Hi,3.f),
            "missing Hi font must cache the unscaled empty font without falling back to Normal");
    const auto fontCensus=fixture.census();
    size_t nativeFonts=0,missingFonts=0;
    for(const auto& item:fontCensus["files"].GetArray())
      require(std::string_view(item["kind"].GetString())!="font","Resources font loading must never open source FNTs");
    for(const auto& item:fontCensus["replacements"].GetArray()) {
      if(std::string_view(item["kind"].GetString())!="basefont") continue;
      const std::string_view name=item["name"].GetString();
      require(name=="ORIGINAL.FNT" || name=="ORIGINAL_HI.FNT","native font census request name");
      require(std::string_view(item["replacement"].GetString())=="base/fonts/"+std::string(name)+".json" &&
              item["opens"].GetUint64()==(name=="ORIGINAL.FNT" ? 3u : 1u),
              "native font census must distinguish real native reads from cached requests");
      ++nativeFonts;
      }
    for(const auto& item:fontCensus["base_misses"].GetArray()) {
      if(std::string_view(item["kind"].GetString())!="font") continue;
      require(std::string_view(item["name"].GetString())=="ORIGINAL_HI_HI.FNT" && item["count"].GetUint64()==1,
              "missing Hi lookup must be recorded once without a source fallback");
      ++missingFonts;
      }
    require(nativeFonts==2 && missingFonts==1,"font census must contain both native records and the missing Hi lookup");
    const auto* masked = Resources::loadMesh("OWN_MESH.3DS");
    require(masked!=nullptr && masked->attach.size()==1 && masked->attach[0].sub.size()==1,
            "MASK BC1 fixture must load through the ordinary ProtoMesh path");
    const auto& mask = masked->attach[0].sub[0].material;
    require(mask.tex!=nullptr && mask.tex->format()==Tempest::TextureFormat::DXT1,
            "MASK regression must use an actual uploaded BC1 texture");
    require(mask.alpha==Material::AlphaTest && mask.isTextureInShadowPass(),
            "glTF MASK must retain alpha test and texture sampling in the shadow pass for BC1");

    const auto* opaque = Resources::loadMesh("OWN_OPAQUE.3DS");
    require(opaque!=nullptr && opaque->attach.size()==1 && opaque->attach[0].sub.size()==1,
            "OPAQUE BC1 fixture must load through the ordinary ProtoMesh path");
    const auto& solid = opaque->attach[0].sub[0].material;
    require(solid.tex==mask.tex && solid.alpha==Material::Solid && !solid.isTextureInShadowPass(),
            "glTF OPAQUE must stay solid with the exact same transparent BC1 texture");

    const auto* original = Resources::loadMesh("NATIVE.3DS");
    require(original!=nullptr && original->attach.size()==1 && original->attach[0].sub.size()==1,
            "native MRM BC1 fixture must load through its unchanged path");
    const auto& native = original->attach[0].sub[0].material;
    require(native.tex==mask.tex && native.alpha==Material::Solid,
            "native MRM must preserve its historical BC1 solid classification");

    modelGpuGeometry(fixture,device,"OWN_MODEL_ROTATION.MDL",rotation,fixture.root/"meshes/test/opaque.glb",false);
    modelGpuGeometry(fixture,device,"OWN_MODEL_MASK.MDL",rotation,fixture.root/"meshes/test/own.glb",false,true);
    modelGpuGeometry(fixture,device,"OWN_MODEL_SCALED.MDL",scaled,fixture.root/"meshes/test/oblique.glb",false);
    modelGpuGeometry(fixture,device,"OWN_MODEL_REFLECTED.MDL",reflected,fixture.root/"meshes/test/oblique.glb",true);

    const auto* bc1 = Resources::loadMaterialAlbedo("OPAQUE_BC1.TGA");
    const auto* bc3 = Resources::loadMaterialAlbedo("OPAQUE_BC3.TGA");
    require(bc1!=nullptr && bc1->format()==Tempest::TextureFormat::DXT1 &&
            bc3!=nullptr && bc3->format()==Tempest::TextureFormat::DXT5,
            "albedo policy transitions must exercise real opaque BC1 and BC3 textures");
    auto changed = mask;
    for(const auto* texture:{bc1,bc3,mask.tex}) {
      changed.setAlbedo(texture);
      require(changed.tex==texture && changed.alpha==Material::AlphaTest && changed.isTextureInShadowPass(),
              "glTF MASK policy must survive albedo changes between BC1 and BC3");
      }
    for(auto mode:{Material::Solid,Material::Water,Material::Ghost,Material::Multiply,Material::Multiply2,
                   Material::Transparent,Material::AdditiveLight}) {
      auto overridden = mask;
      overridden.alpha = mode;
      overridden.setAlbedo(bc1);
      overridden.setAlbedo(bc3);
      require(overridden.alpha==mode,"forced MASK policy must retain explicit material alpha overrides");
      }

    // Both have identical source fields and current alpha after BC3 is selected;
    // only the retained glTF MASK policy differs and must keep buckets distinct.
    const auto source = Resources::loadVisualMesh("OWN_MESH.MRM");
    Material legacyPolicy(source.sub_meshes[0].mat,true);
    auto forcedPolicy = mask;
    legacyPolicy.setAlbedo(bc3);
    forcedPolicy.setAlbedo(bc3);
    require(legacyPolicy.alpha==Material::AlphaTest && forcedPolicy.alpha==Material::AlphaTest,
            "material equality fixture must have the same visible alpha classification");
    require(!(legacyPolicy==forcedPolicy),"material equality must distinguish native and forced MASK policies");
    landscapeLifetime(fixture,device);
    staticVisualLifetime(device);
    itemVisualLifetime(device);
    mobsiVisualLifetime(device);
    }
  multiModelGpuCases(fixture,device);
  device.waitIdle();
  }

// Short numeric receipt of a few derived particle and visual effects of the actual installation,
// through public Gothic, ParticleFx and VisualFx calls only, so the same code builds before and after
// the definition records change owner. Floats by raw bits, fixed order; no addresses or debug-name
// pointers. Complete raw-record coverage is the CPU oracle in basecontent, not this receipt.
std::string receiptBits(float v) {
  char text[9] = {};
  std::snprintf(text,sizeof(text),"%08x",std::bit_cast<uint32_t>(v));
  return text;
  }

std::string particleReceipt(const ParticleFx& p) {
  std::string r = p.dbgName;
  const auto f = [&r](const char* k, float v) { r += std::string(" ")+k+"="+receiptBits(v); };
  const auto n = [&r](const char* k, uint64_t v) { r += std::string(" ")+k+"="+std::to_string(v); };
  const auto s = [&r](const char* k, std::string_view v) { r += std::string(" ")+k+"="+std::to_string(v.size())+":"+std::string(v); };
  f("pps",p.ppsValue); n("ppsKeys",p.ppsScaleKeys.size());
  if(!p.ppsScaleKeys.empty()) { f("ppsKey0",p.ppsScaleKeys.front()); f("ppsKeyN",p.ppsScaleKeys.back()); }
  n("looping",p.ppsIsLooping); n("smooth",p.ppsIsSmooth); f("ppsFps",p.ppsFPS);
  s("createEm",p.ppsCreateEm!=nullptr ? std::string_view(p.ppsCreateEm->dbgName) : std::string_view("-"));
  n("createEmDelay",p.ppsCreateEmDelay);
  n("shp",uint64_t(p.shpType)); n("shpFor",uint64_t(p.shpFOR)); f("dimX",p.shpDim.x); f("dimY",p.shpDim.y); f("dimZ",p.shpDim.z);
  n("shpMesh",p.shpMesh!=nullptr); s("shpMeshName",p.shpMesh_S); n("shpKeys",p.shpScaleKeys.size());
  n("dir",uint64_t(p.dirMode)); f("head",p.dirAngleHead); f("elev",p.dirAngleElev);
  f("vel",p.velAvg); f("life",p.lspPartAvg); f("gravityY",p.flyGravity.y);
  n("alpha",uint64_t(p.visMaterial.alpha)); n("tex",p.visMaterial.tex!=nullptr);
  if(p.visMaterial.tex!=nullptr) { n("texW",uint64_t(p.visMaterial.tex->w())); n("texH",uint64_t(p.visMaterial.tex->h())); }
  n("frames",p.visMaterial.frames.size()); n("aniInv",p.visMaterial.texAniFPSInv);
  f("colorStart",p.visTexColorStart.x); f("colorEnd",p.visTexColorEnd.x);
  f("sizeX",p.visSizeStart.x); f("sizeY",p.visSizeStart.y); f("sizeEnd",p.visSizeEndScale);
  f("alphaStart",p.visAlphaStart); f("alphaEnd",p.visAlphaEnd);
  n("trails",p.hasTrails()); n("decal",p.isDecal()); n("preferred",p.prefferedTime);
  n("maxLifetime",p.maxLifetime()); n("effectPreferred",p.effectPrefferedTime());
  f("maxPps",p.maxPps()); f("ppsAt1000",p.ppsScale(1000)); f("shpAt1000",p.shpScale(1000));
  return r;
  }

std::string keyReceipt(const VisualFx::Key* k) {
  if(k==nullptr)
    return "-";
  return (k->visName!=nullptr ? k->visName->dbgName : std::string("-"))+","+receiptBits(k->pfx_ppsValue)+","+
         receiptBits(k->pfx_scTime)+","+receiptBits(k->pfx_visAlphaStart)+","+receiptBits(k->lightRange)+","+
         k->sfxID+","+std::to_string(k->emCreateFXID!=nullptr)+","+std::to_string(k->emTrjMode.has_value())+","+
         std::to_string(k->emFXLifeSpan);
  }

std::string visualReceipt(const VisualFx& v) {
  std::string r;
  const auto f = [&r](const char* k, float x) { r += std::string(" ")+k+"="+receiptBits(x); };
  const auto n = [&r](const char* k, uint64_t x) { r += std::string(" ")+k+"="+std::to_string(x); };
  const auto s = [&r](const char* k, std::string_view x) { r += std::string(" ")+k+"="+std::to_string(x.size())+":"+std::string(x); };
  s("vis",v.visName_S); n("trj",uint64_t(v.emTrjMode)); s("origin",v.emTrjOriginNode);
  r += " numKeys="+std::to_string(v.emTrjNumKeys); f("range",v.emTrjTargetRange); n("loop",uint64_t(v.emTrjLoopMode));
  n("lifespan",v.emFXLifeSpan); n("investNext",v.emInvestNextKeyDuration); n("trigger",v.emFXTriggerDelay);
  n("collDyn",uint64_t(v.emActionCollDyn)); n("collStat",uint64_t(v.emActionCollStat));
  s("create",v.emFXCreate!=nullptr ? std::string_view(v.emFXCreate->visName_S) : std::string_view("-"));
  if(v.emFXCreate!=nullptr) n("createLifespan",v.emFXCreate->emFXLifeSpan);
  n("collStatFx",v.emFXCollStat!=nullptr); n("collDynFx",v.emFXCollDyn!=nullptr);
  s("user0",v.userString[0]); s("sfx",v.sfxID); f("secsPerDamage",v.secsPerDamage);
  n("preferred",v.effectPrefferedTime());
  for(int type=0; type<int(SpellFxKey::Count); ++type)
    r += " key"+std::to_string(type)+"="+keyReceipt(v.key(SpellFxKey(type)));
  int32_t invest = 0;
  while(v.key(SpellFxKey::Invest,invest+1)!=nullptr)
    ++invest;
  r += " invest="+std::to_string(invest)+" invest1="+keyReceipt(v.key(SpellFxKey::Invest,1));
  return r;
  }

daedalus::DaedalusScript readEffectOracle(const ProgramData::Index& index, std::string_view request) {
  const auto selected = selectBaseProgram(index,request,-1);
  std::string digest;
  auto program = ProgramData::readProgram(index.path(selected.source),&digest);
  require(digest==selected.source.recordSha256,"effect oracle program identity differs from the index");
  return daedalus::DaedalusScript::from_program(std::move(program));
  }

// Run original class initializers through the offline oracle to select the receipt cases.
template<class T>
std::vector<std::pair<std::string,std::shared_ptr<T>>> originalRecords(const ProgramData::Index& index,
                                                                       std::string_view dat, std::string_view cls) {
  auto script = readEffectOracle(index,dat);
  T::register_(script);
  daedalus::DaedalusVm vm(std::move(script),daedalus::DaedalusVmExecutionFlag::ALLOW_NULL_INSTANCE_ACCESS);
  vm.register_default_external([](std::string_view) {});
  std::vector<daedalus::DaedalusSymbol*> symbols;
  vm.enumerate_instances_by_class_name(cls,[&symbols](daedalus::DaedalusSymbol& sym) { symbols.push_back(&sym); });
  std::vector<std::pair<std::string,std::shared_ptr<T>>> records;
  for(auto* sym:symbols) {
    try { records.emplace_back(sym->name(),vm.init_instance<T>(sym)); }
    catch(const daedalus::DaedalusScriptError&) {}
    }
  return records;
  }

// GOTHIC_DIR and the caller's JIVAT_BASE. Runs before the toy fixture exists, so its
// CommandLine, Resources and Gothic never overlap the fixture's. Prints "p13-effect" lines.
void effectCases(const std::string& game, const std::string& base) {
  const auto* oracleBase = std::getenv("JIVAT_CONTRACT_ORACLE_BASE");
  require(oracleBase && *oracleBase,"JIVAT_CONTRACT_ORACLE_BASE must point to the full base for the offline effect oracle");
  const auto oracle = ProgramData::readIndex(std::filesystem::path(oracleBase)/"programs");
  setenv("JIVAT_BASE",base.c_str(),1);
  setenv("JIVAT_CONTENT","",1);
  setenv("JIVAT_TEXTURES","",1);
  unsetenv("JIVAT_CENSUS");
  setenv("TEMPEST_AUDIO_LOOPBACK","48000",1);
  const char* args[]={"gothic-mesh-gltf-test","-g",game.c_str()};
  CommandLine commandLine(3,args);
  TestApi api;
  Tempest::Device device(api);
  {
    Resources resources(device);
    Shaders shaders;
    shaders.waitCompiler();
    Gothic gothic;
    gothic.isNpcInDialogFn=[](const Npc*) { return false; };
    gothic.setupGlobalScripts();

    // Cases: the first original record (symbol order) with each property.
    std::string looping, mesh, keyed, linked;
    for(const auto& [name,pfx]:originalRecords<daedalus::IParticleEffect>(oracle,"ParticleFx.dat","C_PARTICLEFX")) {
      if(looping.empty() && pfx->pps_is_looping!=0)
        looping = name;
      if(mesh.empty() && pfx->shp_type_s=="MESH" && !pfx->shp_mesh_s.empty())
        mesh = name;
      }
    auto vfxScript = readEffectOracle(oracle,"VisualFx.dat");
    const auto has = [&vfxScript](const std::string& sym) { return vfxScript.find_symbol_by_name(sym)!=nullptr; };
    std::string anyKey;
    for(const auto& [name,fx]:originalRecords<daedalus::IEffectBase>(oracle,"VisualFx.dat","CFX_BASE")) {
      const bool key = has(name+"_KEY_OPEN") || has(name+"_KEY_INIT") || has(name+"_KEY_CAST") ||
                       has(name+"_KEY_INVEST") || has(name+"_KEY_COLLIDE");
      if(anyKey.empty() && key)
        anyKey = name;
      if(keyed.empty() && key && has(name+"_KEY_INVEST_1"))
        keyed = name;
      if(linked.empty() && !fx->em_fx_create_s.empty())
        linked = name;
      }
    if(keyed.empty())
      keyed = anyKey;
    require(!looping.empty() && !keyed.empty() && !linked.empty(),
            "effect receipt needs a looping particle, a keyed and a linked visual effect");

    size_t cases = 0;
    const auto particle = [&](const char* label, const std::string& name) {
      const auto* p = gothic.loadParticleFx(name);
      require(p!=nullptr,std::string("receipt particle must load: ")+name);
      std::cout << "p13-effect pfx " << label << ' ' << name << ' ' << particleReceipt(*p) << '\n';
      ++cases;
      };
    const auto visual = [&](const char* label, const std::string& name) {
      const auto* v = gothic.loadVisualFx(name);
      require(v!=nullptr,std::string("receipt visual effect must load: ")+name);
      std::cout << "p13-effect vfx " << label << ' ' << name << visualReceipt(*v) << '\n';
      ++cases;
      };
    particle("looping",looping);
    if(!mesh.empty())
      particle("mesh",mesh);
    else
      std::cout << "p13-effect pfx mesh none\n";
    particle("pee","PFX_GAI_PEE");
    visual("keyed",keyed);
    visual("linked",linked);
    std::cout << "p13-effect summary cases=" << cases << std::endl;
    }
  device.waitIdle();
  }

// Real world, renderer instances, equipment and save loader, with a synthetic
// head only. No screenshots or original assets are written by this contract.
void heroHeadGameCases(const std::string& game, const std::string& base) {
  Fixture fixture;
  std::filesystem::create_directories(fixture.root/"characters/hero");
  std::filesystem::create_directories(fixture.root/"materials");
  headGlbFile(fixture.root/"characters/hero/head.glb",true);
  // the hero without a face profile, an npc with one (and a gesture), the control npc not listed
  textFile(fixture.root/"characters/characters.json",
           R"({"PC_HERO":{"head":"hero/head.glb"},"NONE_100_XARDAS":{"head":"hero/head.glb","face":"hero/head.face.json"}})");
  textFile(fixture.root/"characters/hero/head.face.json",
           R"({"version":1,"mouth":["smile"],"anims":{"S_FRIENDLY":{"layer":1,"blend_in_ms":1000,"blend_out_ms":1000,)"
           R"("duration_ms":-1,"frame_ms":1000,"frames":[{"smile":0.5}]}},"cues":{"flash":{"zone":"upper","parts":)"
           R"([{"weights":{"normalOnly":0.6},"delay_ms":0,"on_ms":100,"hold_ms":80,"off_ms":160}]}}})");
  alphaDdsFile(fixture.root/"materials/head.dds",false);
  textFile(fixture.root/"materials/materials.json",R"({"OWN_TEST_BARREL_WOOD.TGA":{"albedo":"head.dds"}})");
  setenv("JIVAT_BASE",base.c_str(),1);
  unsetenv("JIVAT_CENSUS");
  setenv("TEMPEST_AUDIO_LOOPBACK","48000",1);
  const char* args[]={"gothic-mesh-gltf-test","-g",game.c_str(),"-nointro"};
  CommandLine commandLine(4,args);
  TestApi api;
  Tempest::Device device(api);
  {
    Resources resources(device);
    Shaders shaders;
    shaders.waitCompiler();
    Gothic gothic;
    gothic.isNpcInDialogFn=[](const Npc*) { return false; };
    gothic.setupGlobalScripts();
    GameMusic music;
    gothic.setGame(std::make_unique<GameSession>("NEWWORLD.ZEN"));
    auto* hero=gothic.world()->player();
    require(hero!=nullptr,"head contract needs the actual PC_HERO");
    const auto* data=MeshGltfTest::visual(*hero).headMesh();
    const auto checkHead=[&](Npc& npc) {
      require(MeshGltfTest::visual(npc).headMesh()==data && data!=nullptr,
              "hero must keep the same custom head and target data");
      const auto& mesh=MeshGltfTest::head(npc);
      require(mesh.nodesCount()==1 && !mesh.isEmpty() && mesh.protoMesh()->morph.empty(),
              "merged glTF head must have a drawable rigid mesh and no MMB animations");
      const auto bone=npc.visualSkeleton()->findNode("BIP01 HEAD");
      require(MeshGltfTest::headBone(npc)==bone,"custom head must bind to BIP01 HEAD");
      npc.updateTransform();
      sameMatrix(mesh.node(0).position(),npc.renderedBone(bone),"custom head must follow the rendered head bone");
      };
    checkHead(*hero);
    require(data->parts.size()==2 && data->mesh.positions.size()==6 && data->targets.size()==2,
            "in-game head must retain all synthetic parts and targets");
    for(const auto& target:data->targets) {
      require(target.vertices.size()==2,"step 3 probe must expose both parts' affected vertices");
      std::cout << "hero-head target " << target.name << " vertices=" << target.vertices.size() << '\n';
      }

    auto& visual=MeshGltfTest::visual(*hero);
    for(const auto* name:{"R_EYESBLINK","S_ANGRY","VISEME","T_HURT"}) {
      visual.startFaceAnim(*hero,name,1,100);
      visual.startMMAnim(*hero,name,"BIP01 HEAD");
      require(visual.faceWeight(*hero,name)==0,"without a face profile original face names must leave the new head unchanged");
      }
    MeshGltfTest::head(*hero).setMMShape("VISEME",0,1,.5f,1);
    visual.updateBlink(*hero,16);
    visual.updateMouth(*hero,16);

    auto& world=*gothic.world();
    const auto npcId=world.rules().findSymbolIndex("PC_ROCKEFELLER");
    require(npcId!=size_t(-1),"original game scripts must provide the control NPC");
    auto* npc=world.addNpc(npcId,hero->position());
    require(npc!=nullptr,"control NPC must spawn");
    npc->setVisualBody(0,0,0,0,"HUM_BODY_NAKED0","Hum_Head_Pony");
    // The mesh cache keys on the name as spelled, so ask with the spelling the NPC's head got.
    const auto* original=Resources::loadMesh("Hum_Head_Pony.MMB");
    require(original!=nullptr && MeshGltfTest::head(*npc).protoMesh()==original &&
            MeshGltfTest::visual(*npc).headMesh()==nullptr,"NPC Hum_Head_Pony must remain HUM_HEAD_PONY.MMB");

    // an npc listed in characters.json: its own head and face profile, the same contract as the hero's
    const auto mageId=world.rules().findSymbolIndex("NONE_100_XARDAS");
    require(mageId!=size_t(-1),"original game scripts must provide the listed NPC");
    auto* mage=world.addNpc(mageId,hero->position());
    require(mage!=nullptr,"listed NPC must spawn");
    mage->setVisualBody(0,0,0,0,"HUM_BODY_NAKED0","Hum_Head_Pony");
    const auto* mageHead=Resources::loadCharacterHead("NONE_100_XARDAS");
    const auto checkMage=[&](Npc& n) {
      require(mageHead!=nullptr && MeshGltfTest::head(n).protoMesh()==mageHead && MeshGltfTest::visual(n).headMesh()==mageHead->head.get() &&
              mageHead->face!=nullptr && MeshGltfTest::face(n).isActive(),"a listed NPC must get its own head and face profile");
      require(MeshGltfTest::headBone(n)==n.visualSkeleton()->findNode("BIP01 HEAD"),"its head must bind to BIP01 HEAD");
      };
    checkMage(*mage);
    MeshGltfTest::refreshBody(*mage);
    checkMage(*mage);
    require(mage->startCue("flash",0) && mage->cueWeight("flash")>=0 && !hero->startCue("flash",0),
            "a gesture of the profile must start on the NPC's head, and not on a head without cues");

    const auto armorId=world.rules().findSymbolIndex("ITAR_MIL_L");
    require(armorId!=size_t(-1),"original game scripts must provide the test armor");
    auto* armor=hero->addItem(armorId,1);
    require(armor!=nullptr,"test armor must enter the hero's inventory");
    hero->useItem(armorId,Item::NSLOT,true);
    require(hero->currentArmor()==armor,"the test must actually equip a different armor");
    MeshGltfTest::refreshBody(*hero);
    checkHead(*hero);
    // the listed npc in the same armor: its own head and FaceRig stay
    auto* mageArmor=mage->addItem(armorId,1);
    require(mageArmor!=nullptr,"test armor must enter the listed NPC's inventory");
    mage->useItem(armorId,Item::NSLOT,true);
    require(mage->currentArmor()==mageArmor,"the test must actually equip the armor on the listed NPC");
    MeshGltfTest::refreshBody(*mage);
    checkMage(*mage);

    std::vector<uint8_t> bytes;
    {
      Tempest::MemWriter writer(bytes);
      Serialize out(writer);
      Tempest::Pixmap preview(1,1,Tempest::TextureFormat::RGBA8);
      std::memset(preview.data(),0,4);
      gothic.gameSession()->save(out,"synthetic hero head",preview);
    }
    gothic.clearGame().reset();
    {
      Tempest::MemReader reader(bytes);
      Serialize in(reader);
      gothic.setGame(std::make_unique<GameSession>(in));
    }
    hero=gothic.world()->player();
    require(hero!=nullptr && hero->currentArmor()!=nullptr && hero->currentArmor()->clsId()==armorId,
            "save reload must restore the equipped armor");
    checkHead(*hero);
    npc=gothic.world()->findNpcByInstance(npcId);
    require(npc!=nullptr && MeshGltfTest::head(*npc).protoMesh()==original,
            "control NPC must retain the original head across save reload");
    mage=gothic.world()->findNpcByInstance(mageId);
    require(mage!=nullptr,"listed NPC must survive save reload");
    checkMage(*mage);

    const char* offArgs[]={"gothic-mesh-gltf-test","-g",game.c_str(),"-nointro","--no-hero-head"};
    CommandLine off(5,offArgs);
    MeshGltfTest::refreshBody(*hero);
    require(MeshGltfTest::visual(*hero).headMesh()==nullptr && MeshGltfTest::head(*hero).protoMesh()==original,
            "--no-hero-head must restore the original hero head");
    MeshGltfTest::refreshBody(*mage);
    // (the reload may find the world's own Xardas: his original head, whichever it is)
    const auto* mageOriginal=MeshGltfTest::head(*mage).protoMesh();
    require(MeshGltfTest::visual(*mage).headMesh()==nullptr && mageOriginal!=nullptr && mageOriginal!=mageHead &&
            mageOriginal->head==nullptr && !mageOriginal->morph.empty() && !MeshGltfTest::face(*mage).isActive(),
            "--no-hero-head must restore the original head of a listed NPC too");
    std::cout << "hero-head game: GLB, head bone, armor, setVisualBody, save reload, original and listed NPC, flag OFF passed\n";
    gothic.clearGame().reset();
  }
  device.waitIdle();
  }
}

int main() {
  try {
    if(const char* mode=std::getenv("GOTHIC_MESH_LEVELS_CHILD")) {
      if(std::string_view(mode)!="bough-cut")
        return levelSwitchChild(mode);
      treeBoughCutCases();
      std::cout << "{\"test\":\"tree_bough_cut\",\"passed\":true,\"assertions\":" << assertions << "}\n";
      return 0;
      }
    // The effect receipt uses the caller's installation and base: read them before the fixture
    // points the environment at its own toy installation.
    const char* gameDir = std::getenv("GOTHIC_DIR");
    const char* baseDir = std::getenv("JIVAT_BASE");
    const std::string game = gameDir!=nullptr ? gameDir : "";
    const std::string base = baseDir!=nullptr ? baseDir : "";
    if(!game.empty() && !base.empty()) {
      effectCases(game,base);
      heroHeadGameCases(game,base);
      }
    Fixture fixture;
    const auto root=fixture.root.string();
    // -rt 0: the toy fixture's cases count the landscape's pages as they are without the ray scene, whose indices add
    // pages of their own; on an RTX the device rule would turn the ray scene on and break those counts. The ray scene
    // is checked by landscapeRtLifetime, which passes its own -rt 1.
    const char* args[]={"gothic-mesh-gltf-test","-g",root.c_str(),"-rt","0"};
    CommandLine commandLine(5,args);
    fixture.index();
    resourcePaths(fixture,true);
    converterCases(fixture);
    colorCases(fixture.root/"meshes/test/color.glb");
    headConverterCases(fixture);
    headManifestCases(fixture);
    generatedBarrel(fixture);
    rejectionCases(fixture);
    indexCases(fixture);
    levelCases(fixture);
    clusterHierarchyCases(fixture);
    treeBoughCutCases();
    fractureCache(fixture);
    modelCases(fixture);
    setenv("TEMPEST_AUDIO_LOOPBACK","48000",1);
    maskBc1Policy(fixture);
    landscapeRtLifetime(fixture);
    std::cout << "{\"test\":\"mesh_gltf\",\"passed\":true,\"assertions\":" << assertions << "}\n";
    return 0;
    }
  catch(const std::exception& error) {
    std::cerr << "mesh glTF test failed: " << error.what() << '\n';
    return 1;
    }
  }
