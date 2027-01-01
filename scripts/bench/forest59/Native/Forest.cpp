// Standalone render probe. It links the same engine-platform and shaders as engine-island.
#include "islandservices.h"
#include "frameprofile.h"
#include "graphics/clusterpagepool.h"
#include "meshclusterlod.h"
#include <cstdio>
#include <limits>
#include <meshoptimizer.h>
#include <miniz.h>
#include <array>
#include <algorithm>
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
#include <string_view>
#include <stdexcept>
#include <vector>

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
  if(n[0]<3 || n[0]>65000 || n[1]==0 || n[1]>2*n[0]) throw std::runtime_error("unexpected ground");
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

struct SectorInput {
  std::ifstream cache;
  void read(void* ptr,size_t n) {
    if(!cache.read(reinterpret_cast<char*>(ptr),std::streamsize(n))) throw std::runtime_error("short tile file");
  }
  uint32_t u32() { uint32_t v=0; read(&v,4); return v; }
  static constexpr uint32_t pitch=40;
  std::array<size_t,65> firstSector{};
  std::array<uint32_t,2> capacity{};

  void open(const fs::path& file,const fs::path& sceneFile) {
    cache.open(file,std::ios::binary);
    if(u32()!=0x32504746u || u32()!=pitch) throw std::runtime_error("unexpected tile set");
    const uint32_t groups=u32();
    if(groups!=64 && groups!=175) throw std::runtime_error("unexpected sector count");
    rapidjson::Document split;
    if(groups==175) {
      std::ifstream flags(sceneFile.parent_path()/"split.json",std::ios::binary);
      std::string text((std::istreambuf_iterator<char>(flags)),{});
      if(split.Parse(text.c_str()).HasParseError() || !split.IsArray() || split.Size()!=64)
        throw std::runtime_error("expected 64 sector split flags");
    }
    for(unsigned i=0;i<64;++i) {
      if(groups==175 && (!split[i].IsUint() || split[i].GetUint()>1))
        throw std::runtime_error("expected sector split flag 0 or 1");
      firstSector[i+1]=firstSector[i]+(groups==175 && split[i].GetUint()==1 ? 4u : 1u);
    }
    if(firstSector.back()!=groups) throw std::runtime_error("sector map size mismatch");

    capacity={u32(),u32()};
    if(!capacity[0] || !capacity[1]) throw std::runtime_error("invalid cluster capacities");
  }

  ClusterPages::Asset readTile(size_t i,float (&origin)[4]) {
    ClusterPages::Asset asset;
    read(origin,sizeof(origin));
    asset.positionStep=0.125f;
    asset.clusterCount=u32();
    uint32_t nc=u32(),pc=u32(),sz=u32();
    if(nc>50000 || pc>128 || pc==0 || sz>65536*pc) throw std::runtime_error("tile size out of range");
    asset.rootPageCount=pc;
    auto load=[&](auto& vec,size_t count){ vec.resize(count); read(vec.data(),sizeof(vec[0])*count); };
    load(asset.groups,pc);
    load(asset.bvhNodes,nc);
    load(asset.pages,pc);
    load(asset.pageBlob,sz);
    asset.groupChildPage.assign(pc,ClusterPages::InvalidIndex);
    if(!asset.hasVoxels() || !ClusterPages::validate(asset)) throw std::runtime_error("invalid tile hierarchy "+std::to_string(i));
    return asset;
  }
};

static void placeTrees(const rapidjson::Value& trees,unsigned tiles,const std::array<size_t,65>& firstSector,
                       auto&& place) {
  const unsigned side=32u*tiles;
  if(!trees.IsArray() || trees.Size()!=side*side) throw std::runtime_error("unexpected tree count");
  std::vector<bool> planted(side*side);
  for(const auto& item:trees.GetArray()) {
    if(!item.IsArray() || item.Size()<3 || !item[0].IsString() ||
       !item[1].IsArray() || item[1].Size()!=3 || !item[2].IsNumber() ||
       !item[1][0].IsNumber() || !item[1][1].IsNumber() || !item[1][2].IsNumber())
      throw std::runtime_error("invalid tree record");
    const std::string_view key(item[0].GetString(),item[0].GetStringLength());
    unsigned x=0,y=0;
    if(std::sscanf(key.data(),"tree-cost-%3u-%3u",&x,&y)!=2 || x>=side || y>=side ||
       key!="tree-cost-"+std::to_string(x)+"-"+std::to_string(y))
      throw std::runtime_error("unexpected tree key");
    if(planted[side*x+y]) throw std::runtime_error("duplicate tree key");
    planted[side*x+y]=true;
    auto at=Matrix4x4::mkIdentity();
    at.translate(gothic(item[1]));
    at.rotateOY(item[2].GetFloat());
    if(firstSector.back()) {
      const auto tile=(x/32)*tiles+y/32;
      const auto parent=8*((x%32)/4)+(y%32)/4;
      const bool split=firstSector[parent+1]-firstSector[parent]==4;
      const auto child=split ? 2*((x%4)/2)+(y%4)/2 : 0u;
      place(tile*firstSector.back()+firstSector[parent]+child,at);
    } else {
      place(0,at);
    }
  }
}

// Each replacement covers the entire tree so
// adjacent branches cannot pick different cuts at a shared junction.
struct WoodCooker {
  using Graph=ClusterLod::Graph;
  using Indices=std::vector<uint32_t>;
  std::vector<ClusterLod::Vertex> vertices;
  Indices coarse;
  static Graph clusterize(const std::vector<ClusterLod::Vertex>& verts,const Indices& indices) {
    std::vector<ClusterLod::Triangle> faces;
    faces.reserve(indices.size()/3);
    for(size_t i=0;i<indices.size();i+=3)
      faces.push_back({{indices[i],indices[i+1],indices[i+2]},0,true});
    auto g=ClusterLod::build(verts,faces,std::vector<uint8_t>(verts.size()));
    if(g.groups.size()!=1) throw std::runtime_error("expected one terminal wood group");
    return g;
  }

  ClusterPages::Asset build(const Resources::MeshReplacementSource& src,uint32_t expected) {
    auto file=MeshClusterLod::readPaged(src.file,src.size,src.crc32);
    if(!file || !file->asset.hasTreeRig()) throw std::runtime_error("missing wood rig");
    const auto& asset=file->asset;
    Graph g;
    Indices full;
    for(const auto& page:asset.pages) {
      auto bytes=std::span(asset.pageBlob).subspan(size_t(page.blobOffset),page.byteSize);
      for(uint32_t i=0;i<page.clusterCount;++i) {
        ClusterPages::DecodedCluster part;
        if(!ClusterPages::decodeCluster(bytes,i,part)) throw std::runtime_error("invalid tree cluster");
        if(part.meta.material!=0) continue;
        if(part.isVoxel || part.meta.level!=0) throw std::runtime_error("expected terminal wood");
        const auto base=uint32_t(g.vertices.size());
        for(uint8_t idx:part.indices) full.push_back(base+idx);
        part.meta.vertexOffset=base;
        part.meta.indexOffset=uint32_t(g.indices.size());
        part.meta.parentGroup=0;
        part.meta.refinedGroup=ClusterLod::NoGroup;
        for(size_t v=0;v<part.vertices.size();++v) {
          g.vertexIndices.push_back(uint32_t(g.vertices.size()));
          g.vertices.push_back(part.vertices[v]);
          g.skin.push_back(part.skin.empty()?ClusterLod::Skin{0,0,255}:part.skin[v]);
        }
        g.indices.insert(g.indices.end(),part.indices.begin(),part.indices.end());
        g.clusters.push_back(part.meta);
      }
    }
    if(full.empty() || g.clusters.size()!=expected) throw std::runtime_error("wood cluster count mismatch");
    const auto bounds=clusterize(g.vertices,full).groups.front().bounds;
    auto reduce=[&](size_t target) {
      Indices result(full.size());
      const auto opts=meshopt_SimplifyPermissive|meshopt_SimplifyPrune;
      result.resize(meshopt_simplify(result.data(),full.data(),full.size(),g.vertices.front().position.data(),
                                     g.vertices.size(),sizeof(ClusterLod::Vertex),3*target,1.f,opts,nullptr));
      if(result.empty() || result.size()>=full.size()) throw std::runtime_error("wood simplification failed");
      return result;
    };
    std::cout<<"Wood triangles="<<full.size()/3;
    // At 1440p the one-pixel cut changes about 27, 75 and 146 m
    // beyond the nearest point of the wood's bounding sphere.
    for(const auto [target,error]:std::array<std::pair<size_t,float>,3>{{{2200,2.5f},{650,7.f},{240,13.5f}}}) {
      auto indices=reduce(target);
      auto next=clusterize(g.vertices,indices);
      std::cout<<"/"<<indices.size()/3;
      const uint32_t level=uint32_t(g.groups.size()+1);
      g.groups.push_back({bounds,error});
      for(auto c:next.clusters) {
        c.level=level;
        c.parentGroup=level;
        c.refinedGroup=level-1;
        c.vertexOffset+=uint32_t(g.vertexIndices.size());
        c.indexOffset+=uint32_t(g.indices.size());
        g.clusters.push_back(c);
      }
      g.vertexIndices.insert(g.vertexIndices.end(),next.vertexIndices.begin(),next.vertexIndices.end());
      g.indices.insert(g.indices.end(),next.indices.begin(),next.indices.end());
    }
    g.groups.push_back({bounds,std::numeric_limits<float>::infinity()});
    auto far=reduce(128);
    std::vector<uint32_t> remap(g.vertices.size(),ClusterLod::NoGroup);
    for(auto i:far) {
      if(remap[i]==ClusterLod::NoGroup) {
        remap[i]=uint32_t(vertices.size());
        vertices.push_back(g.vertices[i]);
      }
      coarse.push_back(remap[i]);
    }
    std::cout<<" sectorPerTree="<<far.size()/3<<" clusters="<<g.clusters.size()<<std::endl;
    ClusterPages::BuildOptions options;
    options.minPositionStep=asset.positionStep;
    options.rigBones=asset.rigBones;
    options.rigHeightCm=asset.rigHeightCm;
    options.rigMaxWindTravelCm=asset.rigMaxWindTravelCm;
    return ClusterPages::build(g,options);
  }

  ClusterPages::Asset sector(const std::vector<Matrix4x4>& trees,const Vec3& anchor) const {
    std::vector<ClusterLod::Vertex> merged;
    Indices faces;
    for(const auto& m:trees) {
      const auto base=uint32_t(merged.size());
      for(auto v:vertices) {
        Vec4 p(v.position[0],v.position[1],v.position[2],1.f);
        Vec4 n(v.normal[0],v.normal[1],v.normal[2],0.f);
        m.project(p);
        m.project(n);
        v.position={p.x-anchor.x,p.y-anchor.y,p.z-anchor.z};
        v.normal={n.x,n.y,n.z};
        merged.push_back(v);
      }
      for(auto i:coarse) faces.push_back(base+i);
    }
    auto graph=clusterize(merged,faces);
    const auto count=uint32_t(graph.clusters.size());
    if(count>128) throw std::runtime_error("wood sector exceeds payload reservation");
    return ClusterPages::build(graph);
  }
};

// CLOD already checks the payload CRC. Bind each file to the recipe, source
// and layout as well. The source CLOD header includes its own payload CRC,
// so recooking the same GLB with a different rig also invalidates the cuts.
struct WoodFiles {
  fs::path dir;
  size_t size=0;
  uint32_t key=0;

  WoodFiles(const fs::path& sectors,const Resources::MeshReplacementSource& src)
    :dir(sectors),size(src.size) {
    dir+=".wood";
    auto clod=src.file;
    std::ifstream source(clod.replace_extension(".clod"),std::ios::binary);
    unsigned char header[64];
    if(!source.read(reinterpret_cast<char*>(header),sizeof(header))) throw std::runtime_error("missing source CLOD");
    constexpr uint32_t recipe=1;
    key=uint32_t(mz_crc32(src.crc32^recipe,header,sizeof(header)));
  }

  uint32_t sectorKey(const std::vector<Matrix4x4>& trees,const Vec3& anchor) const {
    if(trees.size()!=4 && trees.size()!=16) throw std::runtime_error("unexpected sector size");
    const float xyz[]={anchor.x,anchor.y,anchor.z};
    auto crc=mz_crc32(key,reinterpret_cast<const unsigned char*>(xyz),sizeof(xyz));
    for(auto& at:trees)
      crc=mz_crc32(crc,reinterpret_cast<const unsigned char*>(at.data()),16*sizeof(float));
    return uint32_t(crc);
  }

  fs::path sector(size_t i) const { return dir/(std::to_string(i)+".clod"); }
};

static int cookWood(const fs::path& glb,const fs::path& sceneFile,const fs::path& sectors) {
  std::ifstream input(glb,std::ios::binary);
  std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(input)),{});
  if(bytes.empty()) throw std::runtime_error("missing spruce GLB");
  Resources::MeshReplacementSource src{glb,bytes.size(),uint32_t(mz_crc32(0,bytes.data(),bytes.size()))};
  std::ifstream json(sceneFile,std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(json)),{});
  rapidjson::Document scene;
  if(scene.Parse(text.c_str()).HasParseError() || !scene.IsObject() || !scene.HasMember("trees"))
    throw std::runtime_error("invalid placement file");
  SectorInput layout;
  layout.open(sectors,sceneFile);
  std::vector<std::vector<Matrix4x4>> cells(layout.firstSector.back());
  placeTrees(scene["trees"],1,layout.firstSector,[&](size_t i,const Matrix4x4& at){cells[i].push_back(at);});
  WoodFiles files(sectors,src);
  WoodCooker cooker;
  auto individual=cooker.build(src,layout.capacity[0]);
  if(!fs::create_directory(files.dir)) throw std::runtime_error("use a fresh wood directory");
  for(size_t i=0;i<cells.size();++i) {
    float origin[4];
    layout.readTile(i,origin);
    const Vec3 anchor(origin[0],origin[1],origin[2]);
    auto key=files.sectorKey(cells[i],anchor);
    MeshClusterLod::writePagedAsset(files.sector(i),files.size,key,cooker.sector(cells[i],anchor));
  }
  if(layout.cache.peek()!=EOF) throw std::runtime_error("trailing sector data");
  MeshClusterLod::writePagedAsset(files.dir/"individual.clod",files.size,files.key,individual);
  std::cout<<"Cooked wood sectors="<<cells.size()<<std::endl;
  return 0;
}

struct Wood {
  using Model=std::shared_ptr<ClusterPagePool::Asset>;
  Model individual;
  uint32_t capacity=0;

  static Model load(const fs::path& path,size_t size,uint32_t key,uint32_t reserve=0) {
    auto data=MeshClusterLod::readPaged(path,size,key);
    if(!data || data->asset.hasVoxels() || data->asset.hasTreeRig()!=(reserve!=0))
      throw std::runtime_error("missing or stale wood, run cook-wood: "+path.string());
    if(!reserve) {
      reserve=data->asset.clusterCount;
      if(reserve>128) throw std::runtime_error("wood sector exceeds payload reservation");
    }
    return upload(std::move(data->asset),reserve);
  }

  static Model upload(ClusterPages::Asset asset,uint32_t reserve) {
    if(!ClusterPages::validate(asset) || asset.empty())
      throw std::runtime_error("invalid wood hierarchy");
    // All cuts of the shared model stay resident.
    MeshClusterLod::PagedMetadata meta;
    meta.positionStep=asset.positionStep;
    meta.clusterCount=asset.clusterCount;
    meta.groups=std::move(asset.groups);
    meta.groupChildPage=std::move(asset.groupChildPage);
    meta.bvhNodes=std::move(asset.bvhNodes);
    meta.pages=std::move(asset.pages);
    meta.pageDeps=std::move(asset.pageDeps);
    meta.rootPageCount=uint32_t(meta.pages.size());
    meta.rootPagesBlob=std::move(asset.pageBlob);
    meta.rigBones=std::move(asset.rigBones);
    meta.rigHeightCm=asset.rigHeightCm;
    meta.rigMaxWindTravelCm=asset.rigMaxWindTravelCm;
    auto model=ClusterPagePool::inst().registerAsset(std::move(meta),{reserve,0});
    if(!model) throw std::runtime_error("wood pages not resident");
    return model;
  }

};

int main(int argc,const char** argv) try {
  if(argc==5 && std::string_view(argv[1])=="cook-wood")
    return cookWood(argv[2],argv[3],argv[4]);
  if(argc!=4) throw std::runtime_error("usage: Forest [empty|forest] [check|run] output or Forest cook-wood spruce.glb scene1024.json sectors.gpu");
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
  const char* level=std::getenv("FOREST_WIND_LOD");
  if(level && (level[0]<'0' || level[0]>'3' || level[1]!=0))
    throw std::runtime_error("FOREST_WIND_LOD must be 0, 1, 2 or 3");
  const int windLod=level ? level[0]-'0' : 0;
  const bool motion=check && std::getenv("FOREST_WIND_MOTION")!=nullptr;
  std::cout<<"Wind LOD="<<windLod<<" motion="<<motion<<" taa="<<taa<<std::endl;
  std::ifstream in(sceneFile,std::ios::binary);
  std::string bytes((std::istreambuf_iterator<char>(in)),{});
  rapidjson::Document scene;
  if(scene.Parse(bytes.c_str()).HasParseError() || !scene.IsObject() ||
     !scene.HasMember("trees") || !scene["trees"].IsArray() ||
     !scene.HasMember("static_views") || !scene["static_views"].IsArray() || scene["static_views"].Size()!=5 ||
     !scene.HasMember("run") || !scene["run"].IsArray() || scene["run"].Size()!=121 ||
     !scene.HasMember("instance_sha256") || !scene["instance_sha256"].IsString() ||
     !scene.HasMember("vertical_fov") || !scene["vertical_fov"].IsNumber())
    throw std::runtime_error("invalid forest.json");
  const unsigned treeCount=scene["trees"].Size();
  const unsigned tiles=treeCount==1024 ? 1u : treeCount==4096 ? 2u : treeCount==16384 ? 4u : 0u;
  if(!tiles) throw std::runtime_error("expected 1024, 4096 or 16384 trees");
  constexpr float tileStep=21120.f;
  if(!fs::create_directory(out)) throw std::runtime_error("use a fresh output path");
  rapidjson::Document jumps;
  const auto suffix=std::to_string(treeCount);
  const bool scaled=sceneEnv && sceneFile.filename()==("scene"+suffix+".json");
  if(!scaled && tiles!=1) throw std::runtime_error("expected sceneN.json for scaled forest");
  const int views=scaled ? 7 : 6;
  const int staticCount=check ? 6 : scaled ? 72 : 180;
  if(scaled) {
    std::ifstream cuts(sceneFile.parent_path()/("cut"+suffix+".json"),std::ios::binary);
    std::string cutText((std::istreambuf_iterator<char>(cuts)),{});
    if(jumps.Parse(cutText.c_str()).HasParseError() || !jumps.IsObject() ||
       !jumps.HasMember("run") || !jumps["run"].IsArray() || jumps["run"].Size()!=121 ||
       !jumps.HasMember("trees") || jumps["trees"]!=scene["trees"])
      throw std::runtime_error("invalid camera cuts");
  }
  std::array<std::array<Clock::time_point,180>,7> starts{};
#if defined(JIVAT_ENABLE_FRAME_PROFILE) && JIVAT_ENABLE_FRAME_PROFILE
  if(!check) _putenv_s("JIVAT_FRAME_PROFILE",(out/"gpu.csv").string().c_str());
#endif
  _putenv_s("JIVAT_CONTENT",(dir/"content").string().c_str());
  _putenv_s("JIVAT_TEXTURES",(dir/"textures").string().c_str());
  _putenv_s("JIVAT_RT","0");
  _putenv_s("JIVAT_GI","0");
  _putenv_s("JIVAT_MOTION_BLUR","off");
  _putenv_s("JIVAT_REFLECTIONS","sky");
  _putenv_s("JIVAT_TAA",taa ? "1" : "0");
  _putenv_s("JIVAT_UPSCALE","off");
  _putenv_s("JIVAT_MS","1");
  _putenv_s("JIVAT_VSM","1");
  _putenv_s("JIVAT_CLUSTER_STREAMING","1");
  _putenv_s("JIVAT_CLUSTER_BVH","1");
  if(!std::getenv("JIVAT_CLUSTER_POOL_MB"))
    _putenv_s("JIVAT_CLUSTER_POOL_MB","384");
  if(!std::getenv("JIVAT_CLUSTER_LOD_PX"))
    _putenv_s("JIVAT_CLUSTER_LOD_PX","1");
  _putenv_s("JIVAT_TREE_SHOOTS","1");
  _putenv_s("JIVAT_NANITE_VOXELS","1");
  _putenv_s("JIVAT_HIZ_HISTORY","1");
  Log::setOutputCallback([](Log::Mode,const char* msg) { std::fprintf(stderr,"%s\n",msg); });
  _putenv_s("JIVAT_BLOOM","0");
  _putenv_s("JIVAT_BLOOM_GLARE","0");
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
  Settings::setI("INTERNAL","forestWindLod",windLod);
  Settings::setI("ENGINE","zCloudShadowScale",0); // SSAO
  Settings::setI("RENDERER_D3D","zFogRadial",0); // Sun shafts
  island::Services services;
  services.setClock(43200000,0);
  Shaders shaders;
  const float extra=tileStep*float(tiles-1);
  WorldView world(std::pair{Vec3(15000,0,-20000),Vec3(78000+extra,14000,10000+extra)},"ISLAND.ZEN");
  // The game takes this from its cloth physics, which the bench has none of. Without it the wind stays the legacy one,
  // which does not pose the crowns.
  world.setClothWind(wind,1.f);
  services.view=&world;
  Camera cam;
  services.cam=&cam;
  cam.setViewport(2560,1440);
  cam.reset();
  if(std::abs(cam.fovY()-scene["vertical_fov"].GetFloat())>0.001f) throw std::runtime_error("FOV mismatch");
  auto terrain=groundAsset(scaled ? sceneFile.parent_path()/("ground"+suffix+".bin") : data/"Ground.bin");
  auto floor=world.addStaticView(terrain.get(),true);
  if(!floor.nodesCount()) throw std::runtime_error("missing floor");
  floor.setObjMatrix(Matrix4x4::mkIdentity());
  using Pool=ClusterPagePool;
  Wood wood;
  struct Sector {
    std::shared_ptr<Pool::Asset> model;
    Vec3 center;
    float radius=0;
    std::vector<Matrix4x4> trees;
    std::vector<VisualObjects::Item> crowns;
    Wood::Model woodModel;
    std::vector<VisualObjects::Item> stems;
    VisualObjects::Item proxy,woodProxy;
    int amount=-1;
    uint64_t preparedAt=0;
  };
  std::vector<Sector> sectors;
  SectorInput layout;
  const auto& firstSector=layout.firstSector;
  const auto& capacity=layout.capacity;
  constexpr auto pitch=SectorInput::pitch;
  auto& pool=Pool::inst();
  const bool share=std::getenv("FIR_SHARE")!=nullptr;
  const bool plan=std::getenv("FIR_PLAN")!=nullptr;
  const auto file=trees ? std::getenv("FIR_SECTORS") : nullptr;
  const ProtoMesh* fir=trees ? Resources::loadMesh("OWN_TREE_FIR_A.3DS") : nullptr;
  const StaticMesh* source=nullptr;
  std::vector<MeshObjects::Mesh> props;
  if(file) {
    layout.open(file,sceneFile);
    sectors.resize(firstSector.back()*tiles*tiles);
    if(!fir || fir->submeshId.size()!=2 || fir->submeshId[0].id!=fir->submeshId[1].id)
      throw std::runtime_error("expected a single two-part fir");
    source=&fir->attach.at(fir->submeshId[0].id);
    if(!source->pagedAsset || !source->pagedAsset->hasTreeRig || source->sub.size()!=2)
      throw std::runtime_error("expected a paged spruce rig");
  }
  if(trees) {
    if(!file) props.reserve(treeCount);
    placeTrees(scene["trees"],tiles,firstSector,[&](size_t i,const Matrix4x4& at) {
      if(file) {
        sectors[i].trees.push_back(at);
      } else {
        auto mesh=world.addStaticView(fir,true);
        if(mesh.nodesCount()==0) throw std::runtime_error("spruce missing");
        mesh.setObjMatrix(at);
        props.push_back(std::move(mesh));
      }
    });
  }
  std::cout<<"Forest: count="<<(trees ? scene["trees"].Size() : 0u)<<" fov="<<cam.fovY()<<" wind="<<Settings::getI("ENGINE","zWindEnabled")
           <<" ssao="<<Settings::getI("ENGINE","zCloudShadowScale")
           <<" shafts="<<Settings::getI("RENDERER_D3D","zFogRadial")
           <<" source="<<scene["instance_sha256"].GetString()<<std::endl;
  float sectorThreshold=0;
  if(file) {
    auto begin=Clock::now();
    if(uint64_t(capacity[0])+capacity[1]!=source->pagedAsset->submeshMaxClusters.at(0))
      throw std::runtime_error("unexpected count of wood and crown clusters");
    sectorThreshold=(720.f/std::tan(cam.fovY()*0.00872664626f))*float(pitch)/2.5f;
    uint32_t pages=0,nodes=0,clusters=0;
    Resources::MeshReplacementSource src;
    if(!Resources::meshReplacementLoaded("OWN_TREE_FIR_A.3DS",&src))
      throw std::runtime_error("missing wood source");
    WoodFiles files(file,src);
    wood.capacity=capacity[0];
    wood.individual=Wood::load(files.dir/"individual.clod",files.size,files.key,wood.capacity);
    size_t stemCount=0;
    for(size_t i=0;i<firstSector.back();++i) {
      auto& sec=sectors[i];
      float origin[4];
      auto asset=layout.readTile(i,origin);
      const Vec3 anchor(origin[0],origin[1],origin[2]);
      const auto pc=asset.rootPageCount;
      for(auto& g:asset.groups) {
        auto& c=g.bounds.center;
        sec.radius=std::max(sec.radius,float(std::hypot(c[0],c[1]-origin[3],c[2]))+g.bounds.radius);
        }
      pages+=pc;
      clusters+=asset.clusterCount;
      nodes+=uint32_t(asset.bvhNodes.size());
      MeshClusterLod::PagedMetadata meta;
      meta.headerFlags=MeshClusterLod::PagedFlagVoxels;
      meta.positionStep=asset.positionStep;
      meta.clusterCount=asset.clusterCount;
      meta.groups=std::move(asset.groups);
      meta.groupChildPage=std::move(asset.groupChildPage);
      meta.bvhNodes=std::move(asset.bvhNodes);
      meta.pages=std::move(asset.pages);
      meta.rootPageCount=pc;
      meta.rootPagesBlob=std::move(asset.pageBlob);
      auto registerTile=[&]() {
        auto copy=meta;
        return pool.registerAsset(std::move(copy),{0,asset.clusterCount});
      };
      const auto key=files.sectorKey(sec.trees,anchor);
      auto loadWood=[&](){return Wood::load(files.sector(i),files.size,key);};
      sec.woodModel=loadWood();
      sec.model=registerTile();
      if(!sec.model) throw std::runtime_error("tile asset not resident");
      // FGP2 stores a single tile. Each placement has its own fade state.
      for(unsigned tile=0;tile<tiles*tiles;++tile) {
        auto& dst=sectors[tile*firstSector.back()+i];
        if((dst.trees.size()!=4 && dst.trees.size()!=16) || dst.trees.size()!=sec.trees.size())
          throw std::runtime_error("unexpected sector size");
        if(tile!=0) {
          dst.woodModel=share ? sec.woodModel : loadWood();
          dst.model=share ? sec.model : registerTile();
          if(!dst.model) throw std::runtime_error("missing repeated sector");
          dst.radius=sec.radius;
        }
        const Vec3 offset(float(tile/tiles)*tileStep,0,float(tile%tiles)*tileStep);
        dst.center=anchor+offset+Vec3(0,origin[3],0);
        dst.crowns.reserve(dst.trees.size());
        dst.stems.reserve(dst.trees.size());
        stemCount+=dst.trees.size();
        auto at=Matrix4x4::mkIdentity();
        at.translate(anchor+offset);
        dst.woodProxy=world.addPagedPart(*source,0,at,0,dst.woodModel.get());
        if(dst.woodProxy.isEmpty()) throw std::runtime_error("missing sector wood");
        dst.proxy=world.addPagedPart(*source,1,at,0,dst.model.get());
        if(dst.proxy.isEmpty()) throw std::runtime_error("missing proxy");
      }
    }
    if(layout.cache.peek()!=EOF || stemCount!=treeCount) throw std::runtime_error("tile or instance count mismatch");
    std::cout<<"Loaded wood sectors="<<firstSector.back()<<std::endl;
    std::cout<<"Sectors step="<<pitch<<" pages="<<pages<<" clusters="<<clusters<<" nodes="<<nodes
             <<" ms="<<std::chrono::duration<double,std::milli>(Clock::now()-begin).count()<<" groups="<<sectors.size()<<std::endl;
  }
  Renderer renderer;
  renderer.onWorldChanged();
  auto output=device.attachment(TextureFormat::RGBA8,2560,1440);
  Fence fences[Resources::MaxFramesInFlight];
  CommandBuffer cmds[Resources::MaxFramesInFlight];
  uint8_t slot=0;
  Vec3 previousEye{};
  size_t plannedCrowns=0;
  uint64_t sectorFrame=0;
  struct Request {
    Sector* sector;
    float distance;
    int fade;
    bool predict;
    int priority;
  };
  std::vector<Request> requests;
  requests.reserve(sectors.size());
  auto crownFade=[&](float distance) {
    const float u=std::clamp((distance-sectorThreshold)/3200.f+0.5f,0.f,1.f);
    return int(std::lround(64.f*u*u*(3.f-2.f*u)));
  };
  auto draw=[&](const rapidjson::Value& v,bool cut) {
    auto& sync=fences[slot];
    sync.wait();
    look(cam,v,cut);
    ++sectorFrame;
    if(file) {
      const auto eye=gothic(v["eye"]);
      const auto begin=Clock::now();
      const auto step=cut ? Vec3{} : eye-previousEye;
      previousEye=eye;
      // Predict three 33 ms updates ahead. Clamp the lookahead to 18 m
      // so a camera jump cannot reserve a second forest.
      const float speed=float(std::hypot(step.x,step.y,step.z));
      const auto ahead=step*(1800.f/std::max(600.f,speed));
      int active=0,overlap=0,created=0,released=0,live=0;
      int prepared=0,used=0,cancelled=0,cold=0,hidden=0;
      uint64_t lead=0;
      double prepareUs=0;
      // Rebuild the priority order from this frame's view. No request from
      // before a cut or a reversal can displace a newly visible group.
      const auto direction=gothic(v["target"])-eye;
      const float length=float(std::hypot(direction.x,direction.y,direction.z));
      requests.clear();
      for(size_t i=0;i<sectors.size();++i) {
        auto& sec=sectors[i];
        const auto d=eye-sec.center;
        const float range=float(std::hypot(d.x,d.y,d.z));
        const int fade=crownFade(range-sec.radius);
        const auto projected=d+ahead;
        const bool predict=fade==64 && speed>0.f &&
            crownFade(float(std::hypot(projected.x,projected.y,projected.z))-sec.radius)<64;
        // A settled distant proxy already draws exactly the requested representation.
        // Keep it out of the CPU sort so the queue can drain on the largest map.
        if(fade==64 && !predict && sec.amount==64 && sec.crowns.empty() && sec.preparedAt==0) {
          ++active;
          continue;
        }
        // Conservative cone around the 16:9 view diagonal. This only ranks
        // work. A group outside the cone still becomes resident in order.
        const float forward=-(d.x*direction.x+d.y*direction.y+d.z*direction.z);
        const bool inView=forward>=length*(range*0.59f-sec.radius);
        const int priority=!sec.crowns.empty() ? 0 : fade<64 ? (inView ? 1 : 2) : predict ? 3 : 4;
        requests.push_back({&sec,range-sec.radius,fade,predict,priority});
      }
      std::sort(requests.begin(),requests.end(),[](const Request& a,const Request& b) {
        if(a.priority!=b.priority) return a.priority<b.priority;
        if(a.distance!=b.distance) return a.distance<b.distance;
        return a.sector<b.sector;
      });

      int waiting=0,retiring=0,unbacked=0,expectedLive=0;
      double createUs=0,publishUs=0,freeUs=0;
      // Leave headroom for the last indivisible operation (4 or 16 crowns).
      // Hide surplus groups immediately if their release has to wait.
      const auto releaseUntil=begin+std::chrono::microseconds(250);
      const auto createUntil=begin+std::chrono::microseconds(520);
      for(const auto& req:requests) {
        auto& sec=*req.sector;
        int fade=req.fade;
        bool reserve=req.predict;
        const int prior=int(sec.crowns.size());
        const bool pending=sec.preparedAt!=0;
        if(!prior && (fade<64 || reserve) && Clock::now()>=createUntil) {
          if(fade<64) {
            ++waiting;
            unbacked+=int(sec.trees.size());
          }
          fade=64;
          reserve=false;
        }
        if(prior && fade==64 && !reserve && Clock::now()>=releaseUntil) {
          reserve=true;
          ++retiring;
          unbacked-=prior;
        }
        if(pending && fade<64) {
          ++used;
          lead+=sectorFrame-sec.preparedAt;
        }
        if(pending && !req.predict && fade==64)
          ++cancelled;
        if(!req.predict)
          sec.preparedAt=0;
        if(fade!=sec.amount || (fade==64 && reserve!=(prior!=0))) {
          const auto start=check ? Clock::now() : Clock::time_point{};
          if(!prior && fade<64)
            ++cold;
          const float shadowRadius=sec.radius+source->pagedAsset->rigMaxWindTravelCm+80.f;
          sec.proxy.updateCrownSector(sec.crowns,sec.trees,capacity[1],uint8_t(fade),reserve,sec.center,shadowRadius);
          // Opaque wood has no voxel coverage mask. Hand it off at the far
          // endpoint, including delayed creation and hidden prefetch.
          if(sec.amount<0 || (fade==64)!=(sec.amount==64) || (fade==64 && reserve!=(prior!=0)))
            sec.woodProxy.updateCrownSector(sec.stems,sec.trees,wood.capacity,fade==64?64:0,reserve,
                                            sec.center,shadowRadius,wood.individual.get());
          if(check && sec.stems.size()!=sec.crowns.size())
            throw std::logic_error("inconsistent wood residency");
          if(check) {
            const double us=std::chrono::duration<double,std::micro>(Clock::now()-start).count();
            if(!prior && !sec.crowns.empty()) {
              createUs+=us;
              if(reserve) prepareUs+=us;
            } else if(prior && sec.crowns.empty()) {
              freeUs+=us;
            } else {
              publishUs+=us;
            }
          }
          created+=std::max(0,int(sec.crowns.size())-prior);
          released+=std::max(0,prior-int(sec.crowns.size()));
          sec.amount=fade;
        }
        if(req.predict && reserve && !pending) {
          ++prepared;
          sec.preparedAt=sectorFrame;
        }
        active+=int(fade>0);
        overlap+=int(fade>0 && fade<64);
        hidden+=int(reserve);
        live+=int(sec.crowns.size());
        if(fade<64 || reserve)
          expectedLive+=int(sec.trees.size());
      }
      // Count pending demand in crowns because groups can have different sizes.
      // Retiring members still contribute to the current draw capacity.
      const size_t missing=size_t(std::max(0,unbacked));
      const auto perCrown=128u+std::min(wood.capacity,128u)+
                          (source->sub[0].iboLength+source->sub[1].iboLength)/PackedMesh::MaxInd;
      // Do not resize through several smaller buffers while the queue drains.
      // Once the last release completes, drop the high-water mark immediately.
      const size_t target=size_t(live)+missing;
      plannedCrowns=retiring>0 ? std::max(plannedCrowns,target) : target;
      world.treeHistoryCommands().setPendingPayload(plan ? (plannedCrowns-size_t(live))*perCrown : 0);

      if(check) {
        const double elapsed=std::chrono::duration<double,std::micro>(Clock::now()-begin).count();
        if(live!=expectedLive)
          throw std::logic_error("inconsistent crown residency");
        std::cout<<"Sectors active="<<active<<" overlap="<<overlap<<" live="<<live
                 <<" created="<<created<<" released="<<released<<" us="<<elapsed
                 <<" frame="<<sectorFrame<<" cut="<<cut<<" hidden="<<hidden<<" prepared="<<prepared
                 <<" used="<<used<<" cancelled="<<cancelled<<" cold="<<cold
                 <<" lead="<<lead<<" prepareUs="<<prepareUs
                 <<" waiting="<<waiting<<" retiring="<<retiring<<" createUs="<<createUs
                 <<" publishUs="<<publishUs<<" freeUs="<<freeUs<<'\n';
      }
    }
    services.tick(33);
    Resources::updateTextures(nullptr);
    Resources::resetRecycled(slot);
    {
      auto enc=cmds[slot].startEncoding(device);
      renderer.draw(output,enc,slot,world,cam);
    }
    sync=device.submit(cmds[slot]);
    if(check) sync.wait();
    if(check && trees && (scaled || file)) {
      uint32_t first[56]{},second[56]{},bones[2]{};
      if(pool.visDrawIndirectSsbo().byteSize()<sizeof(first) || pool.visDrawIndirectPass2Ssbo().byteSize()<sizeof(second))
        throw std::runtime_error("visibility queue missing");
      device.readBytes(pool.visDrawIndirectSsbo(),first,sizeof(first));
      device.readBytes(pool.visDrawIndirectPass2Ssbo(),second,sizeof(second));
      if(pool.allocatedBones().byteSize()>=sizeof(bones))
        device.readBytes(pool.allocatedBones(),bones,sizeof(bones));
      std::cout<<"Counters "<<sectorFrame<<" overflow="<<first[7]
               <<" total="<<first[12]<<" deferred="<<first[13]<<" vox1="<<first[55]<<" vox2="<<second[55]
               <<" bones="<<bones[0]<<" prev="<<bones[1]<<" limit="<<pool.poseLimit()<<'\n';
      const auto p=pool.stats();
      std::cout<<"Pages "<<sectorFrame<<" resident="<<p.residentPages<<" roots="<<p.rootPages
               <<" activeInstances="<<p.activeInstances<<" capacity="<<p.poolCapacityBytes
               <<" uploads="<<p.totalUploads<<" evictions="<<p.totalEvictions<<" reloads="<<p.totalReloads
               <<" pending="<<p.pendingIoRequests<<'\n';
    }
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
  for(int j=0;j<views;++j) {
    bool moving=j>=5;
    auto& track=j==6 ? jumps["run"] : scene["run"];
    auto& v=moving?track[0]:scene["static_views"][j];
    const std::string label=j==6?"cut":moving?"pass":v["name"].GetString();
    const int warmup=scaled ? (j==0?240:60) : (j==0?95:check?30:64);
    const auto deadline=Clock::now()+std::chrono::seconds(!scaled && !check && j==0 ? 12 : 0);
    for(int i=0;i<warmup || Clock::now()<deadline;++i) draw(v,i==0);
    if(!check)
      std::cout<<"View "<<label<<" start_ms="<<std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::system_clock::now().time_since_epoch()).count()<<std::endl;
    if(check) device.waitIdle();
    const int count=moving?121:staticCount;
    for(int i=0;i<count;++i) {
      starts[j][i]=Clock::now();
      FrameProfile::Attempt sample(slot);
      FrameProfile::sample(label,uint64_t(i));
      const auto& pose=moving?track[i]:v;
      draw(pose,scaled && moving && i>0 && pose.HasMember("cut") && pose["cut"].GetBool());
      sample.flag(FrameProfile::Flag::SubmitCompleted);
      sample.outcome(FrameProfile::Outcome::Submitted);
      if(check && moving) {
        const bool capture=!scaled ? (everyFrame || i==0 || i==60) :
                           j==6 ? (i==20 || i==21 || i==40 || i==60 || i==65) :
                           i==0 || i==40 || i==51 || i==60 || i==80 ||
                           (everyFrame && (i==20 || i==39 || i==41 || i==50 || i==52 || i==59 || i==61 || i==100));
        if(capture) shot(label+std::to_string(i));
      }
    }
    if(check) shot(label);
  }
  // Do not change the normal diagnostic or timing trajectories. Sample at
  // 15 Hz from the same 33 ms simulation, including the end of the gust.
  if(motion) {
    for(int view:{0,2,3,4,5}) {
      const bool fly=view==5;
      const auto& start=fly ? scene["run"][0] : scene["static_views"][view];
      const std::string label=fly ? "pass" : start["name"].GetString();
      world.setClothWind(wind,fly ? 1.f : 0.f);
      for(int i=0;i<64;++i) draw(start,i==0);
      for(int i=0;i<=120;++i) {
        if(!fly) {
          const float t=std::clamp(float(std::min(i,120-i)-12)/32.f,0.f,1.f);
          world.setClothWind(wind,t*t*(3.f-2.f*t));
        }
        draw(fly ? scene["run"][i] : start,false);
        if(i%2==0) shot("motion-"+label+"-"+std::to_string(i));
      }
    }
  }
  device.waitIdle();
  for(auto& fence:fences) fence.wait();
  FrameProfile::flush();
  std::ofstream csv(out/"cadence.csv");
  csv<<"view,frame,elapsed_ms\n"<<std::fixed<<std::setprecision(6);
  for(int j=0;j<views;++j) {
    const auto* label=j==6?"cut":j==5?"pass":scene["static_views"][j]["name"].GetString();
    const int count=j>=5?121:staticCount;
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
