#include "regionalnpcs.h"
#include "asset/fromzenkit.h"
#include "baseimport.h"
#include "baseidentity.h"
#include "import/worldentities.h"
#include <zenkit/World.hh>
#include "commandline.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "physics/collisionworld.h"
#include "physics/dynamicworld.h"
#include "physics/navmesh.h"
#include "physics/physicvbo.h"
#include "physics/worldcloth.h"
#include "resources.h"
#include "worldbase.h"
#include "worldchunksruntime.h"
#include "worlddata.h"
#include "world/chunkresidency.h"
#include "world/npcsimtier.h"
#include "world/portalrooms.h"
#include "worldchunk_fixtures.h"

#include <zenkit/Stream.hh>
#include <zenkit/Vfs.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <string>

namespace WorldBasePhysicsContract {

inline void require(bool condition, const std::string& message) {
  if(!condition)
    throw std::runtime_error(message);
  }

inline std::array<float,9> packedTriangle(const PackedMesh& mesh, size_t triangle) {
  std::array<float,9> result;
  for(size_t vertex=0;vertex<3;++vertex) {
    const auto& point=mesh.vertices.at(mesh.indices.at(triangle*3+vertex));
    for(size_t axis=0;axis<3;++axis)
      result[vertex*3+axis]=point.pos[axis];
    }
  return result;
  }

inline void comparePacked(const PackedMesh& zen, const PackedMesh& base) {
  require(zen.subMeshes.size()==base.subMeshes.size(),"packPhysics submesh count differs");
  for(size_t sub=0;sub<zen.subMeshes.size();++sub) {
    const auto& a=zen.subMeshes[sub];
    const auto& b=base.subMeshes[sub];
    const auto where="packPhysics submesh "+std::to_string(sub)+" material '"+a.material.name+"': ";
    require(a.material.name==b.material.name && a.material.group==b.material.group &&
            a.material.disable_collision==b.material.disable_collision,where+"material differs");
    require(a.iboOffset==b.iboOffset && a.iboLength==b.iboLength,where+"index range differs");
    }
  require(zen.indices.size()==base.indices.size(),"packPhysics index count differs");
  // Compare the positions addressed by each packed triangle, preserving its
  // order and winding in the stream passed to Jolt.
  for(size_t triangle=0;triangle<zen.indices.size()/3;++triangle)
    require(packedTriangle(zen,triangle)==packedTriangle(base,triangle),
            "packPhysics dereferenced triangle "+std::to_string(triangle)+" differs");
  }

struct SplitPhysics {
  std::vector<JPH::Vec3> vertices;
  std::vector<std::string> sectors;
  PhysicVbo land{&vertices};
  PhysicVbo water{&vertices};

  explicit SplitPhysics(const PackedMesh& packed) {
    vertices.reserve(packed.vertices.size());
    for(const auto& vertex:packed.vertices)
      vertices.push_back(CollisionWorld::toMeters(Tempest::Vec3(vertex.pos[0],vertex.pos[1],vertex.pos[2])));
    sectors.reserve(packed.subMeshes.size());
    for(const auto& sub:packed.subMeshes)
      sectors.push_back(sub.material.name);
    // Keep the same collision filter, water split and sector lifetime as
    // DynamicWorld's landscape construction.
    for(size_t sub=0;sub<packed.subMeshes.size();++sub) {
      const auto& mesh=packed.subMeshes[sub];
      if(mesh.material.disable_collision || mesh.iboLength==0)
        continue;
      if(mesh.material.group==asset::MaterialGroup::WATER)
        water.addIndex(packed.indices,mesh.iboOffset,mesh.iboLength,mesh.material.group);
      else
        land.addIndex(packed.indices,mesh.iboOffset,mesh.iboLength,mesh.material.group,sectors[sub].c_str());
      }
    }
  };

inline void compareInput(const PhysicVbo& zen, const PhysicVbo& base, const std::string& kind) {
  require(zen.triangleCount()==base.triangleCount(),kind+" Jolt input triangle count differs");
  for(size_t triangle=0;triangle<zen.triangleCount();++triangle) {
    const auto sector=[](const PhysicVbo& mesh, size_t index) {
      const auto* name=mesh.sectorName(index);
      return std::string(name==nullptr ? "" : name);
      };
    const auto material=zen.materialId(triangle);
    const auto name=sector(zen,triangle);
    const auto where=kind+" Jolt input triangle "+std::to_string(triangle)+
                     " material "+std::to_string(static_cast<unsigned int>(material))+" sector '"+name+"': ";
    require(material==base.materialId(triangle),where+"material differs");
    require(name==sector(base,triangle),where+"sector differs");
    JPH::Vec3 a[3], b[3];
    require(zen.triangleVertices(static_cast<uint32_t>(triangle),a) &&
            base.triangleVertices(static_cast<uint32_t>(triangle),b),where+"invalid source triangle");
    for(size_t vertex=0;vertex<3;++vertex)
      require(a[vertex]==b[vertex],where+"vertex "+std::to_string(vertex)+" differs");
    }
  }

inline NavMesh::Geometry nativeGeometry(const SplitPhysics& mesh) {
  CollisionWorld world;
  Tempest::Matrix4x4 identity;
  identity.identity();
  std::unique_ptr<CollisionWorld::CollisionBody> land, water;
  if(!mesh.land.isEmpty())
    land=world.addCollisionBody(mesh.land.shape(),identity,0.f,DynamicWorld::C_Landscape,false,false,&mesh.land);
  if(!mesh.water.isEmpty())
    water=world.addCollisionBody(mesh.water.shape(),identity,0.f,DynamicWorld::C_Water,false,true,&mesh.water);
  NavMesh::Geometry result;
  // This is the exact native, quantized triangle stream consumed by
  // DynamicWorld::navigationGeometry(), including compound child transforms.
  world.staticTriangles([&](const CollisionWorld::StaticTriangle& triangle) {
    auto& vertices=triangle.water ? result.waterVertices : result.vertices;
    auto& indices=triangle.water ? result.waterTriangles : result.triangles;
    const auto first=static_cast<int>(vertices.size()/3);
    for(const auto& vertex:triangle.vertices) {
      vertices.push_back(vertex.x);
      vertices.push_back(vertex.y);
      vertices.push_back(vertex.z);
      }
    indices.insert(indices.end(),{first,first+1,first+2});
    });
  return result;
  }

inline void compareNative(const std::vector<float>& zen, const std::vector<float>& base, const std::string& kind) {
  require(zen.size()==base.size(),kind+" native Jolt triangle coordinate count differs: "+
          std::to_string(zen.size())+" vs "+std::to_string(base.size()));
  for(size_t coordinate=0;coordinate<zen.size();++coordinate)
    require(zen[coordinate]==base[coordinate],kind+" native Jolt triangle "+std::to_string(coordinate/9)+
            " vertex "+std::to_string(coordinate%9/3)+" axis "+std::to_string(coordinate%3)+" differs");
  }

inline void compare(const asset::WorldMesh& zen, const asset::WorldMesh& base) {
  Physics::initialize();
  PackedMesh zenPacked(zen,PackedMesh::PK_Physic), basePacked(base,PackedMesh::PK_Physic);
  comparePacked(zenPacked,basePacked);
  SplitPhysics zenInput(zenPacked), baseInput(basePacked);
  compareInput(zenInput.land,baseInput.land,"land");
  compareInput(zenInput.water,baseInput.water,"water");
  const auto zenNative=nativeGeometry(zenInput);
  const auto baseNative=nativeGeometry(baseInput);
  compareNative(zenNative.vertices,baseNative.vertices,"land");
  compareNative(zenNative.waterVertices,baseNative.waterVertices,"water");
  require(zenNative.triangles==baseNative.triangles && zenNative.waterTriangles==baseNative.waterTriangles,
          "native Jolt navigation triangle indices differ");
  require(!zenNative.triangles.empty(),"native Jolt navigation geometry is empty");
  const NavMesh::Params params;
  const auto zenKey=NavMesh::cacheKey(zenNative,params,"NEWWORLD.ZEN");
  const auto baseKey=NavMesh::cacheKey(baseNative,params,"NEWWORLD.ZEN");
  require(zenKey==baseKey,"native Jolt navigation cache key differs: "+
          std::to_string(zenKey)+" vs "+std::to_string(baseKey));
  std::printf("world base physics contract: packed=%zu land=%zu water=%zu native_land=%zu native_water=%zu nav_key=%llu\n",
              zenPacked.indices.size()/3,zenInput.land.triangleCount(),zenInput.water.triangleCount(),
              zenNative.triangles.size()/3,zenNative.waterTriangles.size()/3,
              static_cast<unsigned long long>(zenKey));
  }

} // namespace WorldBasePhysicsContract

inline void worldbasePhysicsContract(const asset::WorldMesh& zen, const asset::WorldMesh& base) {
  WorldBasePhysicsContract::compare(zen,base);
  }

namespace {
namespace fs = std::filesystem;
using WorldChunkFixtures::chunkFixtureMesh;
using WorldChunkFixtures::readText;
using WorldChunkFixtures::selectionMesh;
using WorldChunkFixtures::withChunks;
using WorldChunkFixtures::writeText;

void require(bool condition, const std::string& message) {
  if(!condition)
    throw std::runtime_error(message);
  }

struct TemporaryDirectory {
  fs::path path = fs::temp_directory_path()/
    ("gothic-worldbase-contract-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  ~TemporaryDirectory() {
    std::error_code error;
    fs::remove_all(path,error);
    }
  };

bool sameFloat(float a, float b) {
  return std::bit_cast<uint32_t>(a)==std::bit_cast<uint32_t>(b);
  }

bool sameVector(const Tempest::Vec3& a, const Tempest::Vec3& b) {
  return sameFloat(a.x,b.x) && sameFloat(a.y,b.y) && sameFloat(a.z,b.z);
  }

bool sameVertex(const Resources::Vertex& a, const Resources::Vertex& b) {
  for(size_t axis=0;axis<3;++axis)
    if(!sameFloat(a.pos[axis],b.pos[axis]) || !sameFloat(a.norm[axis],b.norm[axis]))
      return false;
  return sameFloat(a.uv[0],b.uv[0]) && sameFloat(a.uv[1],b.uv[1]) && a.color==b.color;
  }

bool sameMaterial(const asset::Material& a, const asset::Material& b) {
  asset::WorldMesh left,right;
  left.materials.push_back(a);
  right.materials.push_back(b);
  return compareWorldMeshes(left,right).empty();
  }

void visualContract(const asset::WorldMesh& zen, const asset::WorldMesh& base, const std::string& label) {
  const PackedMesh expected(zen,PackedMesh::PK_VisualLnd),actual(base,PackedMesh::PK_VisualLnd);
  require(expected.subMeshes.size()==actual.subMeshes.size(),label+": GPU submesh count "+
          std::to_string(expected.subMeshes.size())+" vs "+std::to_string(actual.subMeshes.size()));
  for(size_t i=0;i<expected.subMeshes.size();++i) {
    const auto& a=expected.subMeshes[i];
    const auto& b=actual.subMeshes[i];
    const auto where=label+": GPU submesh "+std::to_string(i)+" ("+a.material.name+")";
    require(sameMaterial(a.material,b.material),where+" material differs");
    require(a.iboOffset==b.iboOffset && a.iboLength==b.iboLength,where+" ranges "+
            std::to_string(a.iboOffset)+"/"+std::to_string(a.iboLength)+" vs "+
            std::to_string(b.iboOffset)+"/"+std::to_string(b.iboLength)+
            "; meshlets "+std::to_string(a.iboLength/PackedMesh::MaxInd)+" vs "+
            std::to_string(b.iboLength/PackedMesh::MaxInd)+"; actual material '"+b.material.name+"'");
    require(a.alphaTest==b.alphaTest && a.alphaTestRequired==b.alphaTestRequired,where+" alpha flags differ");
    }
  require(expected.meshletBounds.size()==actual.meshletBounds.size(),label+": GPU meshlet count differs");
  for(size_t i=0;i<expected.meshletBounds.size();++i) {
    const auto& a=expected.meshletBounds[i];
    const auto& b=actual.meshletBounds[i];
    require(sameVector(a.pos,b.pos) && sameFloat(a.r,b.r),label+": GPU meshlet "+std::to_string(i)+" bounds differ");
    }
  require(expected.vertices.size()==actual.vertices.size(),label+": GPU vertex count "+
          std::to_string(expected.vertices.size())+" vs "+std::to_string(actual.vertices.size()));
  require(expected.indices.size()==actual.indices.size(),label+": GPU index count differs");
  require(expected.indices8.size()==actual.indices8.size(),label+": GPU byte index count differs");
  const auto meshlets=expected.meshletBounds.size();
  require(expected.vertices.size()==meshlets*PackedMesh::MaxVert &&
          expected.indices.size()==meshlets*PackedMesh::MaxInd &&
          expected.indices8.size()==meshlets*PackedMesh::MaxPrim*4,label+": incomplete GPU meshlet arrays");
  for(size_t i=0;i<expected.vertices.size();++i)
    require(sameVertex(expected.vertices[i],actual.vertices[i]),label+": GPU meshlet "+
            std::to_string(i/PackedMesh::MaxVert)+" vertex "+std::to_string(i%PackedMesh::MaxVert)+" differs");
  for(size_t i=0;i<expected.indices.size();++i)
    require(expected.indices[i]==actual.indices[i],label+": GPU meshlet "+std::to_string(i/PackedMesh::MaxInd)+
            " triangle "+std::to_string(i%PackedMesh::MaxInd/3)+" corner "+std::to_string(i%3)+
            " index "+std::to_string(expected.indices[i])+" vs "+std::to_string(actual.indices[i]));
  for(size_t i=0;i<expected.indices8.size();++i)
    require(expected.indices8[i]==actual.indices8[i],label+": GPU meshlet "+std::to_string(i/(PackedMesh::MaxPrim*4))+
            " triangle slot "+std::to_string(i%(PackedMesh::MaxPrim*4)/4)+" byte "+std::to_string(i%4)+
            " index or count "+std::to_string(expected.indices8[i])+" vs "+std::to_string(actual.indices8[i]));
  const auto a=expected.bbox(),b=actual.bbox();
  require(sameVector(a.first,b.first) && sameVector(a.second,b.second),label+": GPU bounding box differs");
  std::printf("%s GPU: %zu submeshes, %zu vertices, %zu indices, %zu meshlets equal\n",label.c_str(),
              expected.subMeshes.size(),expected.vertices.size(),expected.indices.size(),expected.meshletBounds.size());
  }

void clothContract(const WorldCloth::Extracted& zen, const WorldCloth::Extracted& base) {
  require(zen.surfaces.size()==base.surfaces.size(),"cloth surface count differs");
  for(size_t i=0;i<zen.surfaces.size();++i) {
    const auto& a=zen.surfaces[i];
    const auto& b=base.surfaces[i];
    const auto where="cloth surface "+std::to_string(i)+" ("+a.visual+")";
    require(a.id==b.id && a.visual==b.visual,where+" id or name differs");
    require(a.pins==b.pins && sameFloat(a.stiffness,b.stiffness) && sameFloat(a.linearDamping,b.linearDamping),
            where+" attachment or physics parameters differ");
    const auto difference=compareWorldMeshes(canonicalWorldMesh(a.mesh),canonicalWorldMesh(b.mesh));
    require(difference.empty(),where+": "+difference);
    }
  const auto difference=compareWorldMeshes(canonicalWorldMesh(zen.original),canonicalWorldMesh(base.original));
  require(difference.empty(),"original cloth triangles: "+difference);
  std::printf("Cloth: %zu surfaces with identical id, names, pins and triangles\n",zen.surfaces.size());
  }

asset::WorldMesh expandChunkMesh(const WorldChunkMesh& compact, const asset::WorldMesh& source) {
  require(compact.mesh.vertices.size()==compact.vertexIds.size() && compact.mesh.features.size()==compact.featureIds.size(),
          "compact chunk values must have matching source IDs");
  auto expanded=canonicalWorldMesh(source);
  expanded.materials=compact.mesh.materials;
  expanded.polygons=compact.mesh.polygons;
  for(size_t i=0;i<compact.vertexIds.size();++i)
    expanded.vertices.at(compact.vertexIds[i])=compact.mesh.vertices[i];
  for(size_t i=0;i<compact.featureIds.size();++i)
    expanded.features.at(compact.featureIds[i])=compact.mesh.features[i];
  for(auto& vertex:expanded.polygons.vertex_indices)
    vertex=compact.vertexIds.at(vertex);
  for(auto& feature:expanded.polygons.feature_indices)
    feature=compact.featureIds.at(feature);
  return expanded;
  }

// The writer appends each new file once and publishes by renaming it.
// Logical output bytes therefore also bound the staging high-water mark.
template<class Cook>
void compareCook(const char* label,const fs::path& prior,const fs::path& root,Cook cook) {
  const auto clean=root/"clean",edit=root/"edit";
  auto run=[&](const fs::path& dir,const fs::path& previous) {
    const auto start=std::chrono::steady_clock::now();
    const auto stats=cook(dir,previous);
    const auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    uintmax_t bytes=0;
    for(const auto& file:fs::directory_iterator(dir)) bytes+=file.file_size();
    std::printf("%s %s %.3f ms staged_bytes=%ju %s\n",label,previous.empty()?"clean":"edit",ms,bytes,stats.summary().c_str());
    return stats;
    };
  const auto all=run(clean,{});
  const auto one=run(edit,prior);
  require(one.rebuilt==1 && one.reused+1==all.rebuilt && one.pagesReused==all.pagesRebuilt &&
          !one.pagesRebuilt && !one.corrupt,"unexpected incremental edit");
  for(const auto& entry:fs::directory_iterator(clean))
    require(readText(entry.path())==readText(edit/entry.path().filename()),"incremental output differs from clean");
  }

void entityImportContract(WorldData::Source& original, const fs::path& root) {
  using namespace WorldEntities;
  const auto world=Resources::worldBaseDir(original.source.world);
  const auto manifest=readWorldChunkManifest(world);
  const auto prepared=Catalogue::open(world/"entities",manifest);
  const auto indexDigest=BaseImport::sha256File(world/"entities/index.bin");
  const auto file=root/"roundtrip.wca";
  prepared.pack(file,manifest,indexDigest);
  const auto packed=Catalogue::openArchive(file,manifest,indexDigest);
  require(prepared.identities().size()==packed.identities().size() && prepared.pages().size()==packed.pages().size() &&
          prepared.blocks().size()==packed.blocks().size(),"archive membership differs");
  for(size_t i=0;i<prepared.identities().size();++i)
    require(prepared.identities()[i].key==packed.identities()[i].key,"archive identity differs");
  for(const auto& block:prepared.blocks()) {
    const auto a=prepared.read(block.kind,block.cell), b=packed.read(block.kind,block.cell);
    require(a.size()==b.size(),"archive block length differs");
    for(size_t i=0;i<a.size();++i)
      require(a[i].entity==b[i].entity && a[i].value==b[i].value,"archive component differs");
    }
  for(const auto& page:prepared.pages()) {
    const auto a=prepared.details(page.cell), b=packed.details(page.cell);
    require(a.size()==b.size(),"archive page length differs");
    for(size_t i=0;i<a.size();++i)
      require(a[i].owner==b[i].owner && a[i].socket==b[i].socket && a[i].local==b[i].local &&
              a[i].bounds.min==b[i].bounds.min && a[i].bounds.max==b[i].bounds.max,"archive placement differs");
    }
  uintmax_t loose=0;
  for(const auto& entry:fs::directory_iterator(world/"entities"))
    if(entry.path().extension()==".bin") loose+=entry.file_size();
  std::printf("NEWWORLD entities loose=%ju archive=%ju blocks=%zu pages=%zu\n",
              loose,fs::file_size(file),prepared.blocks().size(),prepared.pages().size());
  std::reverse(original.vobs.begin(),original.vobs.end());
  auto placements=BaseImport::importEntities(original,BaseImport::EntityScope::Supported);
  std::reverse(original.vobs.begin(),original.vobs.end());
  Catalogue::write(root/"rebuilt",manifest,placements);
  bool changed=false;
  for(auto& placement:placements) {
    for(auto& part:placement.components)
      if(auto* sound=std::get_if<Sound>(&part)) {
        sound->enabled=!sound->enabled;
        changed=true;
        break;
        }
    if(changed) break;
    }
  require(changed,"missing NEWWORLD sound");
  compareCook("NEWWORLD",root/"rebuilt",root/"stock-edit",[&](const auto& dir,const auto& previous) {
    return Catalogue::write(dir,manifest,placements,{previous,{}});
    });
  if(fs::exists(world/"entities/pages.bin")) {
    for(const char* file:{"index.bin","pages.bin"})
      require(readText(root/"rebuilt"/file)==readText(world/"entities"/file),
              std::string("non-deterministic NEWWORLD import: ")+file);
    }
  else {
    const auto paged=Catalogue::open(root/"rebuilt",manifest);
    require(prepared.pages().size()==paged.pages().size() && prepared.identities().size()==paged.identities().size(),
            "inline index membership differs");
    for(const auto& page:paged.pages()) {
      const auto a=prepared.details(page.cell), b=paged.details(page.cell);
      require(a.size()==b.size(),"inline page length differs");
      for(size_t i=0;i<a.size();++i)
        require(a[i].owner==b[i].owner && a[i].socket==b[i].socket && a[i].local==b[i].local &&
                a[i].bounds.min==b[i].bounds.min && a[i].bounds.max==b[i].bounds.max &&
                prepared.identities()[a[i].owner].key==paged.identities()[b[i].owner].key,
                "inline placement differs");
      }
    }
  for(const char* file:{"start.bin","light.bin","sound.bin","model.bin","collision.bin","interaction.bin","signal.bin","motion.bin",
                        "pickup.bin","music.bin","particle.bin","camera.bin","damage.bin"})
    require(readText(root/"rebuilt"/file)==readText(world/"entities"/file),
            std::string("non-deterministic NEWWORLD import: ")+file);
  size_t starts=0,lights=0,sounds=0,models=0,collisions=0,interactions=0,signals=0,movers=0;
  for(const auto& row:prepared.identities()) {
    starts+=row.has(Kind::Start);
    lights+=row.has(Kind::Light);
    sounds+=row.has(Kind::Sound);
    models+=row.has(Kind::Model);
    collisions+=row.has(Kind::Collision);
    interactions+=row.has(Kind::Interaction);
    signals+=row.has(Kind::Signal);
    movers+=row.has(Kind::Motion);
    }
  require(interactions>0 && signals>movers && movers>0,"missing NEWWORLD mechanisms");
  std::printf("Mechanisms: %zu interactions, %zu signals, %zu movers\n",interactions,signals,movers);
  require(starts>0 && lights>0 && sounds>0 && models>collisions && collisions>0,"missing NEWWORLD component kind");
  std::printf("NEWWORLD: %zu entities, %zu starts, %zu lights, %zu sounds, %zu models, %zu collisions, identical reversed import\n",
              prepared.identities().size(),starts,lights,sounds,models,collisions);

  WorldData::Source scene;
  scene.source={"SCENE.ZEN",12,34};
  auto lamp=std::make_shared<asset::VLight>();
  lamp->type=asset::VirtualObjectType::zCVobLight;
  lamp->id=12;
  lamp->position={4,0,0};
  lamp->rotation=asset::Mat3::identity();
  auto day=std::make_shared<asset::VSoundDaytime>();
  day->type=asset::VirtualObjectType::zCVobSoundDaytime;
  day->id=9;
  day->position={4,5,0};
  day->rotation=lamp->rotation;
  day->sound_name="day";
  day->sound_name2="night";
  day->start_time=6;
  day->end_time=22;
  lamp->children.push_back(day);
  scene.vobs.push_back(lamp);
  const auto imported=BaseImport::importEntities(scene);
  const auto& sound=std::get<Sound>(imported.front().components.at(0));
  require(imported.size()==2 && imported.front().key==Key::placed("SCENE.ZEN","base_gothic","9") &&
          imported.front().parent==Key::placed("SCENE.ZEN","base_gothic","12") &&
          sound.clip=="day" && sound.alternate=="night" && sound.startHour==6 && sound.endHour==22,
          "source ID, parent or daytime sound lost");
  auto extra=std::make_shared<asset::VirtualObject>();
  extra->id=45;
  scene.vobs.push_back(extra);
  std::string error;
  try { BaseImport::importEntities(scene); }
  catch(const std::exception& e) { error=e.what(); }
  require(error.find("SCENE.ZEN/base_gothic/45: unknown")!=std::string::npos,"missing unsupported source ID");

  const auto dir=root/"authored";
  const auto grid=writeWorldChunks(selectionMesh(),scene.source,dir);
  auto json=readText(dir/"world.json");
  json.insert(json.find('{')+1,R"(
    "start_point":[0,0,0],
    "lights":[{"key":"lamp","pos":[4,0,0],"name":"same","range":300,"color":[12,34,56]}],
    "sounds":[{"key":"flame","parent":"lamp","socket":"top","pos":[-1,5,0],"name":"same","clip":"fire","radius":200}],
  )");
  writeText(dir/"world.json",json);
  writeStandalone(dir,"island",dir/"entities");
  const auto authored=Catalogue::open(dir/"entities",grid);
  const auto key=Key::placed("SCENE.ZEN","island","lamp");
  const auto* child=authored.find(key.child("top","flame"));
  require(authored.identities().size()==3 && child && child->parent!=NoParent &&
          authored.identities()[child->parent].key==key && child->cell==ChunkId{-1,0} &&
          std::get<Sound>(authored.read(Kind::Sound,child->cell).at(0).value).clip=="fire" &&
          std::get<Light>(authored.read(Kind::Light,{0,0}).at(0).value).color==asset::Color{12,34,56,255} &&
          std::get<Start>(authored.read(Kind::Start,{0,0}).at(0).value).name=="START" && !fs::exists(dir/"vobs.json"),
          "direct standalone catalogue differs");
  for(int visit=0;visit<2;++visit) {
    const auto home=authored.details({0,0});
    const auto adjacent=authored.details(child->cell);
    require(home.size()==2 && adjacent.size()==1 && &authored.identities()[adjacent[0].owner]==child &&
            adjacent[0].local.position==asset::Vec3{-5,5,0} && adjacent[0].socket=="top" &&
            std::any_of(home.begin(),home.end(),[&](const auto& d){return d.owner==child->parent;}),
            "standalone attachment lost across page release");
    }
  json.replace(json.find(R"("fire")"),6,R"("wind")");
  writeText(dir/"world.json",json);
  compareCook("SCENE",dir/"entities",root/"authored-edit",[&](const auto& out,const auto& previous) {
    return writeStandalone(dir,"island",out,{previous,{}});
    });
  json.insert(json.find('{')+1,R"("mobs":[{"key":"door"}],)");
  writeText(dir/"world.json",json);
  error.clear();
  try { writeStandalone(dir,"island",dir/"invalid"); }
  catch(const std::exception& e) { error=e.what(); }
  require(error.find("SCENE.ZEN: unsupported field mobs")!=std::string::npos && !fs::exists(dir/"invalid"),
          "standalone import must report unconverted placements");
  }

void worldDataContract(const zenkit::World& world, const WorldChunkSource& source, const fs::path& dir) {
  auto original=WorldData::fromWorld(world,source,zenkit::GameVersion::GOTHIC_2);
  entityImportContract(original,dir);
  WorldData::write(original,dir);
  const auto restored=WorldData::read(dir);
  const auto diff=WorldData::compare(original,restored);
  require(diff.empty(),"world data: "+diff);
  PortalRooms::Volumes rooms;
  rooms.reset(static_cast<asset::BspTreeType>(world.world_bsp_tree.mode),asset::roomVolumesFromZenKit(world.world_mesh,world.world_bsp_tree));
  const auto& bounds=world.world_bsp_tree.nodes.empty() ? world.world_mesh.bbox : world.world_bsp_tree.nodes.front().bbox;
  const auto nx=uint64_t(std::ceil(double(bounds.max.x-bounds.min.x)/400.));
  const auto nz=uint64_t(std::ceil(double(bounds.max.z-bounds.min.z)/400.));
  size_t samples=0, indoor=0;
  for(uint64_t x=0;x<=nx;++x) for(uint64_t z=0;z<=nz;++z) for(unsigned h=0;h<3;++h) {
    const asset::Vec3 p{bounds.min.x+(bounds.max.x-bounds.min.x)*float(double(x)/double(std::max(uint64_t(1),nx))),
                         bounds.min.y+(bounds.max.y-bounds.min.y)*float(h+1)/4.f,
                         bounds.min.z+(bounds.max.z-bounds.min.z)*float(double(z)/double(std::max(uint64_t(1),nz)))};
    const auto expected=rooms.isIndoor({p.x,p.y,p.z});
    const auto actual=WorldData::isIndoor(restored.bsp.mode,restored.rooms,p);
    require(expected==actual,"PortalRooms isIndoor differs at "+std::to_string(p.x)+","+
            std::to_string(p.y)+","+std::to_string(p.z));
    ++samples; indoor+=expected;
    }
  std::printf("World data: %zu vobs, %zu sectors; PortalRooms %zu grid samples (%zu indoor) equal\n",
              restored.scene.size(),restored.bsp.sectors.size(),samples,indoor);
  }

void regionContract(const WorldData::Data& khorinis, const asset::WorldMesh& landscape) {
  using Tempest::Vec3;
  const WorldRegions layout(stockRegionalNpcs,stockRegionalRoutes);
  const auto* nw=layout.find(khorinis.source.world);
  const auto* ow=layout.find("Oldworld\\OldWorld.ZEN");
  require(nw && nw->origin==Vec3(0,0,0) && ow && ow->world=="OLDWORLD.ZEN" &&
          !layout.find("ADDONWORLD.ZEN"),"unexpected regional frames");
  require(layout.storyAt({30650,0,-45535},nw->world)==nw->world &&
          layout.storyAt({30650,0,-45601},nw->world)==ow->world &&
          layout.entryAt({30650,0,-45601},ow->world,false)=="START_OW_ORETRAIL" &&
          layout.entryAt({27830,0,-45399},nw->world,false).empty() &&
          layout.entryAt({27830,0,-45399},nw->world,true)=="START_NW_ABANDONEDMINE_OW",
          "unexpected package story transition");
  WorldData::Data valley;
  asset::WorldMesh valleyMesh;
  loadWorld(valley,valleyMesh,ow->world);

  const auto check=[&](const WorldData::Data& data,const asset::WorldMesh& mesh,std::string_view anchor) {
    const auto* frame=layout.find(data.source.world);
    require(frame!=nullptr,"no regional frame for "+data.source.world);
    const auto& region=*frame;
    const auto point=[&](const asset::Vec3& p) {
      const Vec3 local(p.x,p.y,p.z);
      const Vec3 global=region.toGlobal(local);
      if(!((region.toLocal(global)-local).length()<0.02f))
        throw std::runtime_error("regional round trip drift in "+data.source.world);
      return global;
      };
    for(auto& vertex:mesh.vertices)
      point(vertex);
    for(auto& wp:data.waynet->points)
      point(wp->position);
    Vec3 pass={};
    size_t matches=0;
    for(const auto& v:data.scene) {
      const auto pos=point(v->position);
      if(v->name==anchor) {
        pass=pos;
        ++matches;
        }
      }
    require(matches==1,"missing or duplicate pass anchor "+std::string(anchor));

    const auto manifest=readWorldChunkManifest(Resources::worldBaseDir(region.world));
    for(size_t i=0;i<manifest.cells.size();++i) {
      const auto id=manifest.cells[i].id;
      // Include the lower edge and stop one centimetre short of the upper edge.
      constexpr float last=float(ChunkId::Size)-1.f;
      for(float x:{0.f,last}) for(float z:{0.f,last}) {
        const auto pos=region.toGlobal(Vec3(float(id.x)*ChunkId::Size+x,0,float(id.z)*ChunkId::Size+z));
        const auto* hit=layout.sourceAt(region,pos);
        require(hit && hit->index==i && hit->local==id,"wrong tile at a regional boundary");
        const auto candidates=layout.sources(ChunkId::fromPosition(pos.x,pos.z));
        require(std::count_if(candidates.begin(),candidates.end(),[&](const auto& source) {
          return source.region==&region && source.index==i && source.local==id;
          })==1,"lost or duplicated source tile in "+data.source.world);
        }
      }
    std::printf("Shared frame %s: %zu cells, %zu vertices, %zu waypoints, %zu VOBs, pass %.3f %.3f %.3f cm\n",
                data.source.world.c_str(),manifest.cells.size(),mesh.vertices.size(),data.waynet->points.size(),
                data.scene.size(),double(pass.x),double(pass.y),double(pass.z));
    return pass;
    };
  const auto gate=check(khorinis,landscape,"NW_2_OW_ORETRAIL");
  const auto start=check(valley,valleyMesh,"START_OW_ORETRAIL");
  require((gate-start).length()<0.02f,"pass anchors disagree in the shared frame");
  const auto shared=layout.sources(ChunkId::fromPosition(gate.x,gate.z));
  require(shared.size()==5 && layout.sources({0,0}).size()==1,"incorrect fractional tile coverage");
  require(layout.sourceAt(*nw,gate) && layout.sourceAt(*ow,gate) && !layout.sourceAt(*ow,Vec3(0,0,0)),
          "shared point must resolve independently in each region");

  const auto objects=[&](const WorldRegions::Region& active,const WorldData::Data& local,const WorldData::Data& source) {
    using namespace WorldEntities;
    const auto& other=layout.neighbour(active);
    WorldData::Data joined;
    joined.scene=local.scene;
    joined.waynet=std::make_shared<asset::WayNet>(*local.waynet);
    const auto dir=Resources::worldBaseDir(other.world);
    const auto manifest=readWorldChunkManifest(dir);
    const auto catalogue=Catalogue::open(dir/"entities",manifest);
    const auto originalDefinitions=readMechanisms(catalogue,manifest);
    Mechanisms definitions;
    const auto tree=layout.neighbourObjects(active,joined,{true,true},catalogue,definitions);
    std::map<Key,const SceneEntry*> byId;
    std::set<Key> freePoints;
    for(const auto& block:catalogue.blocks())
      if(block.kind==Kind::Start)
        for(const auto& point:catalogue.read(Kind::Start,block.cell))
          if(std::get<Start>(point.value).freePoint)
            freePoints.insert(catalogue.identities()[point.entity].key);
    for(size_t i=0;i<tree.size();++i) {
      const auto& node=*tree[i];
      require(node.parent==NoParent || node.parent<i,"invalid regional parent");
      require(node.role!=Role::Point || freePoints.contains(node.placement),"imported the neighbouring hero start");
      if(node.role==Role::Level) {
        const auto& portal=*originalDefinitions.at(node.placement).signal;
        require(!layout.replacesPortal(portal.destination,portal.name,portal.entrance,true),"imported a stitched level change");
        }
      require(byId.emplace(node.placement,&node).second,"duplicate regional object ID");
      }
    const auto same=[&](const asset::Vec3& a,const asset::Vec3& b) {
      require((active.toGlobal({a.x,a.y,a.z})-other.toGlobal({b.x,b.y,b.z})).length()<0.02f,
              "regional object translation differs");
      };
    const auto offset=local.waynet->points.size();
    require(joined.waynet->points.size()==offset+source.waynet->points.size()+27 &&
            joined.waynet->edges.size()==local.waynet->edges.size()+source.waynet->edges.size()+29,
            "missing regional waypoints or crossing links");
    for(size_t i=0;i<source.waynet->points.size();++i) {
      const auto& original=*source.waynet->points[i];
      const auto& copy=*joined.waynet->points[offset+i];
      same(copy.position,original.position);
      const bool reserved=original.name=="START" || original.name=="TOT";
      require(copy.name==(reserved ? std::string(other.world)+"/"+original.name : original.name),
              "ambiguous regional waypoint");
      }
    const auto scoped=[&](const std::string& n) { return n.empty() ? n : std::string(other.world)+"/"+n; };
    for(const auto& node:source.scene) {
      const auto it=byId.find(node->placement);
      if(it==byId.end()) {
        require(node->role!=Role::Pickup && node->role!=Role::Platform && !freePoints.contains(node->placement) &&
                !(node->role>=Role::Control && node->role<=Role::Script) && !node->interactive(),
                "lost a placed item, mover, spot, interactive or event");
        if(node->role==Role::Level) {
          const auto& portal=*originalDefinitions.at(node->placement).signal;
          require(layout.replacesPortal(portal.destination,portal.name,portal.entrance,true),"lost a level change");
          }
        continue;
        }
      const auto& copy=*it->second;
      require(copy.role==node->role,"regional object type differs");
      same(copy.position,node->position);
      same(copy.bounds.min,node->bounds.min);
      same(copy.bounds.max,node->bounds.max);
      if(node->action) {
        require(copy.action && copy.action->function==node->action->function &&
                copy.action->target==scoped(node->action->target),"regional script name or target changed");
        const auto& targets=copy.action->targets;
        require(targets.size()==node->action->targets.size(),"regional event list changed");
        for(size_t i=0;i<targets.size();++i)
          require(targets[i].name==scoped(node->action->targets[i].name) &&
                  targets[i].delay==node->action->targets[i].delay,"regional event target changed");
        }
      if(const auto def=originalDefinitions.find(node->placement);def!=originalDefinitions.end()) {
        const auto& m=definitions.at(node->placement);
        if(const auto& signal=def->second.signal)
          require(m.signal && m.signal->name==scoped(signal->name) && m.signal->target==scoped(signal->target),
                  "regional trigger lost its scope");
        if(const auto& mover=def->second.motion) {
          require(m.motion && m.motion->frames.size()==mover->frames.size(),"regional mover track differs");
          for(size_t i=0;i<mover->frames.size();++i)
            same(m.motion->frames[i].position,mover->frames[i].position);
          }
        }
      byId.erase(it);
      }
    require(byId.empty(),"unmatched regional objects");
    std::printf("Regional objects %s: %zu records verified\n",source.source.world.c_str(),tree.size());
    };
  objects(*nw,khorinis,valley);
  objects(*ow,valley,khorinis);
  }

void selectionContract(const fs::path& root) {
  const std::vector<std::byte> bytes={std::byte{1},std::byte{2},std::byte{3}};
  const WorldChunkSource source={"NEWWORLD.ZEN",bytes.size(),worldChunkCrc32(bytes.data(),bytes.size())};
  const auto original=selectionMesh();
  const auto dir=root/"selection";
  const auto manifest=writeWorldChunks(original,source,dir);
  auto changed=original;
  changed.vertices[0].x+=1.f;
  const auto replacement=root/"replacement";
  const auto replacementManifest=writeWorldChunks(changed,source,replacement);
  require(manifest.chunks.size()==1 && replacementManifest.chunks==manifest.chunks,"override fixture must occupy one unchanged chunk");
  const auto overrideDir=root/"override";
  const auto chunk=fs::path(manifest.chunks.front());
  fs::create_directories((overrideDir/chunk).parent_path());
  fs::copy_file(replacement/chunk,overrideDir/chunk);
  const auto mesh=readWorldChunks(dir,overrideDir);
  const auto difference=compareWorldMeshes(canonicalWorldMesh(changed),mesh);
  require(difference.empty(),"override must replace base chunk: "+difference);
  require(!compareWorldMeshes(canonicalWorldMesh(original),mesh).empty(),"override fixture must change a vertex");
  auto moved=original;
  for(auto& vertex:moved.vertices)
    vertex.x+=4.f*ChunkId::Size;
  const auto movedDir=root/"moved";
  const auto movedManifest=writeWorldChunks(moved,source,movedDir);
  fs::copy_file(movedDir/movedManifest.chunks.front(),overrideDir/chunk,fs::copy_options::overwrite_existing);
  ChunkTable chunks;
  const auto movedMesh=readWorldChunks(dir,overrideDir,&chunks);
  require(compareWorldMeshes(canonicalWorldMesh(moved),movedMesh).empty(),"moved override geometry differs");
  require(chunks.entries.size()==1 && chunks.entries[0].id==ChunkId{0,0} &&
          chunks.entries[0].file==manifest.chunks.front() && chunks.entries[0].min.x>4.f*ChunkId::Size &&
          chunks.triangleChunks==std::vector<uint32_t>{0},"moved override must retain source chunk ownership and exact bounds");
  require(chunks.source!=nullptr && chunks.triangleSources.size()==1,"edited chunks must retain a file-backed source");
  const auto compact=chunks.source->read(0,chunks.triangleSources);
  require(compareWorldMeshes(canonicalWorldMesh(movedMesh),expandChunkMesh(compact,movedMesh)).empty(),
          "compact reads must use the selected override with the stitched vertex, feature and material IDs");
  std::puts("Selection: matching override chunk replaces base");
  }

// The fields world.json carries; the unreferenced counts are the writer's only.
void sameManifest(const WorldChunkManifest& a, const WorldChunkManifest& b, const std::string& label) {
  require(a.source.world==b.source.world && a.source.size==b.source.size && a.source.crc32==b.source.crc32 &&
          a.chunkSize==b.chunkSize && a.chunks==b.chunks && a.triangles==b.triangles && a.vertices==b.vertices &&
          a.features==b.features && a.materials.size()==b.materials.size(),label+": manifest fields differ");
  for(size_t i=0;i<a.materials.size();++i)
    require(sameMaterial(a.materials[i],b.materials[i]),label+": material "+std::to_string(i)+" differs");
  }

void expectRejected(const fs::path& dir, const std::string& json, const std::string& list, const std::string& reason) {
  writeText(dir/"world.json",withChunks(json,list));
  try {
    (void)readWorldChunkManifest(dir);
    }
  catch(const std::runtime_error& error) {
    const std::string message=error.what();
    require(message.find(reason)!=std::string::npos,"manifest error must say '"+reason+"', got: "+message);
    return;
    }
  throw std::runtime_error("manifest must be rejected with '"+reason+"': "+list);
  }

// world.json entries: strings as the writer writes them, the same world as
// objects with extra meshes that are never opened, and every rejected form.
void manifestContract(const fs::path& root, const fs::path& directory, const WorldChunkManifest& written,
                      const asset::WorldMesh& restored, const ChunkTable& table) {
  const auto strings=readWorldChunkManifest(directory);
  sameManifest(written,strings,"string entries");
  require(strings.cells.size()==written.chunks.size() && table.entries.size()==written.chunks.size(),
          "string entries must give one cell and one table entry each");
  for(size_t i=0;i<strings.cells.size();++i) {
    const auto& cell=strings.cells[i];
    const std::vector<ChunkMeshRef> single={{written.chunks[i],ChunkMeshRole::Draw,0}};
    require(fs::path(written.chunks[i]).stem().string()==std::to_string(cell.id.x)+"_"+std::to_string(cell.id.z) &&
            cell.meshes==single &&
            table.entries[i].id==cell.id && table.entries[i].meshes==cell.meshes,
            "a string entry must be one draw level 0 mesh in the cell of its file stem");
    }

  const auto objects=root/"chunk-objects";
  fs::copy(directory,objects,fs::copy_options::recursive);
  std::string list;
  std::vector<ChunkCell> expected;
  size_t extra=0;
  for(size_t i=0;i<strings.cells.size();++i) {
    auto cell=strings.cells[i];
    std::string meshes="{\"file\":\""+cell.meshes[0].file+"\",\"role\":\"draw\",\"level\":0}";
    if(i%2==0) {
      // Listed before the draw level 0 mesh, with no files on disk.
      const auto name="chunks/"+std::to_string(cell.id.x)+"_"+std::to_string(cell.id.z);
      require(!fs::exists(objects/(name+"_collision.glb")) && !fs::exists(objects/(name+"_lod1.glb")),
              "extra meshes of the fixture must have no files");
      cell.meshes.insert(cell.meshes.begin(),{{name+"_collision.glb",ChunkMeshRole::Collision,0},
                                              {name+"_lod1.glb",ChunkMeshRole::Draw,1}});
      meshes="{\"file\":\""+name+"_collision.glb\",\"role\":\"collision\"},"
             "{\"file\":\""+name+"_lod1.glb\",\"role\":\"draw\",\"level\":1},"+meshes;
      extra+=2;
      }
    list+=std::string(i==0 ? "" : ",")+"{\"cell\":["+std::to_string(cell.id.x)+","+std::to_string(cell.id.z)+
          "],\"meshes\":["+meshes+"]}";
    expected.push_back(std::move(cell));
    }
  require(extra>0,"the object fixture must carry extra meshes");
  const auto json=readText(directory/"world.json");
  writeText(objects/"world.json",withChunks(json,list));
  const auto read=readWorldChunkManifest(objects);
  sameManifest(strings,read,"object entries");
  require(read.cells==expected,"object entries must carry every mesh descriptor in manifest order");
  ChunkTable objectTable;
  const auto objectMesh=readWorldChunks(objects,{},&objectTable);
  const auto difference=compareWorldMeshes(restored,objectMesh);
  require(difference.empty(),"object entries must read the same world mesh: "+difference);
  require(objectTable.entries.size()==table.entries.size() && objectTable.triangleChunks==table.triangleChunks &&
          objectTable.triangleSources==table.triangleSources && objectTable.source!=nullptr,
          "object entries must give the same triangle ownership");
  for(size_t i=0;i<table.entries.size();++i) {
    const auto& a=table.entries[i];
    const auto& b=objectTable.entries[i];
    require(a.id==b.id && a.file==b.file && a.min==b.min && a.max==b.max && a.triangleCount==b.triangleCount &&
            b.meshes==expected[i].meshes,"object entries must give the same table entry apart from its meshes");
    }

  const auto rejected=root/"chunk-rejected";
  fs::create_directories(rejected);
  const auto draw=[](const std::string& file, const std::string& level="0") {
    return "{\"file\":\""+file+"\",\"role\":\"draw\",\"level\":"+level+"}";
    };
  const auto cell=[](const std::string& id, const std::string& meshes) {
    return "{\"cell\":"+id+",\"meshes\":["+meshes+"]}";
    };
  const auto zero=draw("chunks/0_0.glb");
  const std::vector<std::pair<std::string,std::string>> cases={
    {"\"chunks/0_0.glb\",\"other/0_0.glb\"","cell 0,0 is listed twice"},
    {"\"chunks/0_0.glb\","+cell("[0,0]",zero),"cell 0,0 is listed twice"},
    {cell("[0,0]",zero)+","+cell("[0,0]",draw("chunks/0_0_b.glb")),"cell 0,0 is listed twice"},
    {cell("[0,0]",draw("chunks/0_0_lod1.glb","1")+",{\"file\":\"chunks/0_0_c.glb\",\"role\":\"collision\"}"),
     "cell 0,0 has no draw level 0 mesh"},
    {cell("[0,0]",zero+","+draw("chunks/0_0_b.glb")),"two draw level 0 meshes"},
    {cell("[0,0]",zero+",{\"file\":\"chunks/0_0_c.glb\",\"role\":\"collision\"},"
                       "{\"file\":\"chunks/0_0_d.glb\",\"role\":\"collision\"}"),"two collision meshes"},
    {cell("[0,0]",zero+",{\"file\":\"chunks/0_0_s.glb\",\"role\":\"shadow\"}"),"unknown role 'shadow'"},
    {cell("[0,0]",zero+","+draw("chunks/0_0_lod.glb","-1")),"level of chunks/0_0_lod.glb must be a non-negative integer"},
    {cell("[0,0]",zero+","+draw("chunks/0_0_lod.glb","1.5")),"level of chunks/0_0_lod.glb must be a non-negative integer"},
    {cell("[0,0]",zero+",{\"file\":\"chunks/0_0_c.glb\",\"role\":\"collision\",\"level\":0}"),
     "collision mesh chunks/0_0_c.glb has a level"},
    {"\"../0_0.glb\"","chunk path must stay inside the world directory: ../0_0.glb"},
    {"\"/tmp/0_0.glb\"","chunk path must be relative: /tmp/0_0.glb"},
    {"\"chunks/zero.glb\"","chunk file name is not <x>_<z>: chunks/zero.glb"},
    {cell("[0,0]",draw("../0_0.glb")),"chunk path must stay inside the world directory: ../0_0.glb"},
    {cell("[0]",zero),"chunks entry 0: cell must be two integers"},
    {cell("[0,0.5]",zero),"chunks entry 0: cell must be two integers"},
    {cell("\"0_0\"",zero),"chunks entry 0: cell must be two integers"},
    {"{\"meshes\":["+zero+"]}","chunks entry 0: cell must be two integers"},
  };
  for(const auto& [entries,reason]:cases)
    expectRejected(rejected,json,entries,reason);
  std::printf("Chunk manifest: %zu string cells equal; object cells with %zu extra meshes read the same mesh and table; "
              "%zu invalid manifests rejected\n",strings.cells.size(),extra,cases.size());
  }

using SourceTriangle = std::array<uint32_t,7>;

std::multiset<SourceTriangle> unpackLandscape(const PackedMesh& packed, const asset::WorldMesh& source) {
  std::multiset<SourceTriangle> result;
  for(const auto& sub:packed.subMeshes) {
    const auto material=std::find_if(source.materials.begin(),source.materials.end(),[&](const auto& candidate) {
      return sameMaterial(sub.material,candidate);
      });
    require(material!=source.materials.end(),"packed landscape material must retain its whole-mesh representative");
    for(size_t at=sub.iboOffset;at<sub.iboOffset+sub.iboLength;at+=3) {
      if(packed.indices[at]==packed.indices[at+1] && packed.indices[at]==packed.indices[at+2])
        continue;
      SourceTriangle triangle {};
      triangle[6]=uint32_t(material-source.materials.begin());
      for(size_t corner=0;corner<3;++corner) {
        const auto& vertex=packed.vertices[packed.indices[at+corner]];
        bool found=false;
        for(size_t id=0;id<source.vertices.size() && !found;++id) {
          const auto& position=source.vertices[id];
          if(position.x!=vertex.pos[0] || position.y!=vertex.pos[1] || position.z!=vertex.pos[2])
            continue;
          for(size_t feature=0;feature<source.features.size();++feature) {
            const auto& value=source.features[feature];
            if(value.texture.x!=vertex.uv[0] || value.texture.y!=vertex.uv[1] ||
               value.normal.x!=vertex.norm[0] || value.normal.y!=vertex.norm[1] || value.normal.z!=vertex.norm[2])
              continue;
            triangle[corner*2]=uint32_t(id);
            triangle[corner*2+1]=uint32_t(feature);
            found=true;
            break;
            }
          }
        require(found,"packed landscape corner must retain the source vertex/feature pair");
        }
      result.insert(triangle);
      }
    }
  return result;
  }

void chunkContract(const fs::path& root) {
  for(const auto& sample:std::array<std::pair<float,int32_t>,6>{{
      {-0.01f,-1},{0.f,0},{6399.99f,0},{6400.f,1},{-6400.f,-1},{-6400.01f,-2}}}) {
    require(ChunkId::fromPosition(sample.first,sample.first)==ChunkId{sample.second,sample.second},
            "chunk coordinate must floor at positive and negative boundaries");
    }

  const auto mesh=chunkFixtureMesh();
  const auto directory=root/"chunks";
  const auto manifest=writeWorldChunks(mesh,{"CONTRACT.ZEN",0,0},directory);
  ChunkTable table;
  auto restored=readWorldChunks(directory,{},&table);
  require(compareWorldMeshes(canonicalWorldMesh(mesh),restored).empty(),"chunk metadata must not reorder the stitched mesh");
  require(table.entries.size()==manifest.chunks.size() && table.triangleChunks.size()==8 && table.triangleSources.size()==8 &&
          table.source!=nullptr,"chunk table must cover the manifest and stitched/file-backed triangles");
  for(size_t i=0;i<table.entries.size();++i) {
    const auto& chunk=table.entries[i];
    require(chunk.file==manifest.chunks[i],"chunk table file must match manifest order");
    uint32_t count=0;
    asset::Vec3 minimum {},maximum {};
    for(size_t t=0;t<table.triangleChunks.size();++t) {
      const auto& a=mesh.vertices[mesh.polygons.vertex_indices[t*3]];
      const auto& b=mesh.vertices[mesh.polygons.vertex_indices[t*3+1]];
      const auto& c=mesh.vertices[mesh.polygons.vertex_indices[t*3+2]];
      const auto id=ChunkId::fromPosition(float((double(a.x)+b.x+c.x)/3.),float((double(a.z)+b.z+c.z)/3.));
      require(table.entries.at(table.triangleChunks[t]).id==id,"stitched triangle ownership must match the converter's centroid grid");
      if(table.triangleChunks[t]!=i)
        continue;
      if(count==0)
        minimum=maximum=a;
      for(size_t corner=0;corner<3;++corner) {
        const auto& vertex=mesh.vertices[mesh.polygons.vertex_indices[t*3+corner]];
        for(unsigned axis=0;axis<3;++axis) {
          minimum[axis]=std::min(minimum[axis],vertex[axis]);
          maximum[axis]=std::max(maximum[axis],vertex[axis]);
          }
        }
      ++count;
      }
    require(chunk.triangleCount==count && chunk.min==minimum && chunk.max==maximum,
            "chunk bounds and counts must use their actual triangles, including overhangs");
    }
  manifestContract(root,directory,manifest,restored,table);

  const auto beforeCloth=table.triangleChunks;
  const auto sourcesBeforeCloth=table.triangleSources;
  const auto extracted=WorldCloth::extract(restored,&table);
  require(extracted.surfaces.size()==1 && extracted.original.polygons.material_indices.size()==4 &&
          restored.polygons.material_indices.size()==4,"small chunk fixture must extract the four cloth triangles");
  require(table.triangleChunks==std::vector<uint32_t>(beforeCloth.begin(),beforeCloth.begin()+4),
          "cloth extraction must filter ownership alongside the exact retained source triangles");
  require(table.source!=nullptr && table.triangleSources==
          std::vector<uint32_t>(sourcesBeforeCloth.begin(),sourcesBeforeCloth.begin()+4),
          "cloth extraction must filter file-backed triangle IDs alongside ownership");
  require(restored.vertices==mesh.vertices && restored.polygons.vertex_indices==
          std::vector<uint32_t>(mesh.polygons.vertex_indices.begin(),mesh.polygons.vertex_indices.begin()+12) &&
          restored.polygons.feature_indices==std::vector<uint32_t>(mesh.polygons.feature_indices.begin(),mesh.polygons.feature_indices.begin()+12),
          "cloth extraction must preserve all source vertex and feature IDs");
  const auto lists=chunkTriangleLists(restored,table);
  const auto representatives=PackedMesh::landscapeMaterialMap(restored);
  const PackedMesh whole(restored,PackedMesh::PK_VisualLnd);
  std::multiset<SourceTriangle> expected,combined;
  for(size_t triangle=0;triangle<restored.polygons.material_indices.size();++triangle) {
    SourceTriangle value {};
    for(size_t corner=0;corner<3;++corner) {
      value[corner*2]=restored.polygons.vertex_indices[triangle*3+corner];
      value[corner*2+1]=restored.polygons.feature_indices[triangle*3+corner];
      }
    value[6]=representatives[restored.polygons.material_indices[triangle]];
    expected.insert(value);
    }
  for(size_t chunk=0;chunk<lists.size();++chunk) {
    require(lists[chunk].size()==table.entries[chunk].triangleCount,"filtered per-chunk count must match its source triangle list");
    const PackedMesh packed(restored,lists[chunk],representatives);
    const auto triangles=unpackLandscape(packed,restored);
    combined.insert(triangles.begin(),triangles.end());
    std::vector<uint32_t> sources;
    for(const auto triangle:lists[chunk])
      sources.push_back(table.triangleSources[triangle]);
    const auto compact=table.source->read(chunk,sources);
    auto expectedChunk=restored;
    retainWorldTriangles(expectedChunk,lists[chunk]);
    require(compareWorldMeshes(expectedChunk,expandChunkMesh(compact,restored)).empty(),
            "compact chunk reads must retain exact source values, polygon IDs and material records after cloth filtering");
    std::vector<uint32_t> localTriangles(sources.size());
    for(size_t i=0;i<localTriangles.size();++i)
      localTriangles[i]=uint32_t(i);
    const PackedMesh compactPacked(compact.mesh,localTriangles,representatives,compact.vertexIds,compact.featureIds);
    require(unpackLandscape(compactPacked,restored)==triangles,
            "file-backed chunk packing must match in-memory packing with global source IDs and whole-world material representatives");
    }
  require(unpackLandscape(whole,restored)==expected && combined==expected,
          "whole and chunk landscapes must contain the same triangles, original vertex/feature IDs and representative materials");
  auto sparse=restored;
  auto sparseTable=table;
  retainWorldTriangles(sparse,std::array<uint32_t,2>{1,3},&sparseTable);
  require(sparseTable.triangleChunks==std::vector<uint32_t>{table.triangleChunks[1],table.triangleChunks[3]} &&
          sparseTable.triangleSources==std::vector<uint32_t>{table.triangleSources[1],table.triangleSources[3]} &&
          sparse.polygons.vertex_indices==std::vector<uint32_t>{3,4,5,9,10,11},
          "the reusable filter must preserve source IDs and ownership for a noncontiguous subset");
  std::printf("Chunk landscape contract: %zu chunks, %zu triangles, 4 cloth triangles; disk/in-memory source IDs/materials equal\n",lists.size(),expected.size());

  ChunkTable grid;
  for(int32_t x=-4;x<=14;++x) for(int32_t z=-4;z<=4;++z)
    grid.entries.push_back({{x,z},{},{float(x*ChunkId::Size),0,float(z*ChunkId::Size)},
                           {float((x+1)*ChunkId::Size),100,float((z+1)*ChunkId::Size)},1});
  grid.entries.push_back({{20,20},{},{},{},0});
  const Tempest::Vec3 origin(100,0,100), distant(64100,0,100);
  ChunkResidency coincident(grid), split(grid);
  coincident.update(origin,origin,100000);
  split.update(origin,distant,100000);
  require(coincident.stats().near==25 && split.stats().near==50,"Near must be the union of hero and camera squares");
  require(coincident.desired(grid.entries.size()-1)==ChunkResidency::State::Outside,
          "empty chunk geometry must not use default origin bounds for Far residency");
  for(size_t i=0;i<grid.entries.size();++i)
    require(split.actualLoaded(i),"all chunks must remain actually loaded");

  ChunkTable single;
  single.entries.push_back({{0,0},{},{0,0,0},{6400,100,6400},1});
  using State=ChunkResidency::State;
  ChunkResidency near(single);
  size_t nearEvents=0;
  const auto subscription=near.subscribe([&, count=size_t(0)](ChunkId id,State,State) mutable {
    require(id==ChunkId{0,0},"state transition must identify the changed chunk");
    ++nearEvents;
    require(++count==nearEvents,"chunk listener must retain its mutable captured state between transitions");
    });
  auto nearAt=[&](float x) { near.update({x,0,100},{x,0,100},100000); };
  nearAt(2.f*ChunkId::Size+100);
  for(unsigned i=0;i<10;++i) {
    nearAt(3.f*ChunkId::Size-1);
    nearAt(3.f*ChunkId::Size+1);
    }
  require(near.desired(ChunkId{0,0})==State::Near && nearEvents==1,"Near boundary jitter must not emit transitions");
  nearAt(4.f*ChunkId::Size+1);
  nearAt(3.f*ChunkId::Size+1);
  require(near.desired(size_t(0))==State::Far && nearEvents==2,"Near must leave at radius four and stay out at radius three");
  nearAt(3.f*ChunkId::Size-1);
  require(near.desired(size_t(0))==State::Near && nearEvents==3,"Near must re-enter only at radius two");
  near.unsubscribe(subscription);
  nearAt(4.f*ChunkId::Size+1);
  require(nearEvents==3,"unsubscribed chunk listeners must not receive transitions");

  ChunkResidency far(single);
  auto farAt=[&](float x) { far.update({1000000,0,1000000},{x,0,100},100000); };
  farAt(106401);
  require(far.desired(size_t(0))==State::Outside,"Far must enter only within zFar of the actual AABB");
  farAt(106399);
  for(unsigned i=0;i<10;++i) { farAt(106401); farAt(106399); }
  require(far.desired(size_t(0))==State::Far && far.stats().totalTransitions==1,"Far boundary jitter must not emit transitions");
  farAt(112801);
  farAt(106401);
  require(far.desired(size_t(0))==State::Outside && far.stats().totalTransitions==2,"Far must leave beyond zFar plus one chunk and re-enter at zFar");

  const auto* previous=std::getenv("JIVAT_STREAMING");
  const std::string previousValue=previous==nullptr ? "" : previous;
  const auto setStreaming=[](const char* value) {
#ifdef _WIN32
    _putenv_s("JIVAT_STREAMING",value ? value : "");
#else
    if(value) setenv("JIVAT_STREAMING",value,1);
    else unsetenv("JIVAT_STREAMING");
#endif
    };
  setStreaming("0");
  require(ChunkResidency::create(single)==nullptr,"JIVAT_STREAMING=0 must not create the manager");
  setStreaming(previous ? previousValue.c_str() : nullptr);
  std::puts("Chunks: negative boundaries, converter ownership/AABBs, independent rings, hysteresis and disabled manager passed");

  using Mode=NpcSimTiers::Mode;
  bool valid=false;
  require(NpcSimTiers::parseMode(nullptr,nullptr,&valid)==Mode::Auto && valid &&
          NpcSimTiers::parseMode("auto",nullptr)==Mode::Auto && NpcSimTiers::parseMode("full",nullptr)==Mode::Full &&
          NpcSimTiers::parseMode("simplified","1")==Mode::Simplified &&
          NpcSimTiers::parseMode("physics","1")==Mode::Physics,
          "JIVAT_NPC_SIM_TIER must parse auto, full, simplified and physics");
  require(NpcSimTiers::parseMode("physics","0")==Mode::Full &&
          NpcSimTiers::inPhysicsRange({-6400,0,-1},{6400,900,-1}) &&
          !NpcSimTiers::inPhysicsRange({-6400,0,-1},{6401,0,-1}) &&
          !NpcSimTiers::inPhysicsRange({0,0,0},{10000,0,10000}),
          "physics follows the inclusive player disk and the streaming override");
  require(NpcSimTiers::parseMode("bogus",nullptr,&valid)==Mode::Auto && !valid,
          "an unknown NPC tier must fall back to auto and be reported");
  require(NpcSimTiers::parseMode("simplified","0")==Mode::Full && NpcSimTiers::parseMode(nullptr,"0")==Mode::Full,
          "JIVAT_STREAMING=0 must keep every NPC Full");
  ChunkResidency tiers(single);
  tiers.update({100,0,100},{100,0,100},100000);
  const auto tier=[&](Mode mode, bool hero, bool keep, const ChunkResidency* residency, ChunkId cell, NpcSimTier previous) {
    return NpcSimTiers::desired(mode,hero,keep,residency,cell,previous);
    };
  for(const auto mode:{Mode::Auto,Mode::Full,Mode::Simplified})
    require(tier(mode,true,false,&tiers,ChunkId{50,50},NpcSimTier::Simplified)==NpcSimTier::Full,
            "the hero must be Full in every mode");
  require(tier(Mode::Full,false,false,&tiers,ChunkId{50,50},NpcSimTier::Simplified)==NpcSimTier::Full &&
          tier(Mode::Simplified,false,false,&tiers,ChunkId{0,0},NpcSimTier::Full)==NpcSimTier::Simplified,
          "full and simplified modes must override residency for ordinary NPCs");
  require(tier(Mode::Auto,false,false,nullptr,ChunkId{50,50},NpcSimTier::Simplified)==NpcSimTier::Full,
          "auto without a residency manager must keep every NPC Full");
  for(const auto mode:{Mode::Auto,Mode::Full,Mode::Simplified})
    require(tier(mode,false,true,&tiers,ChunkId{50,50},NpcSimTier::Simplified)==NpcSimTier::Full,
            "training and arena actors must stay Full in every mode");
  require(tier(Mode::Auto,false,false,&tiers,ChunkId{0,0},NpcSimTier::Simplified)==NpcSimTier::Full &&
          tier(Mode::Auto,false,false,&tiers,ChunkId{2,-2},NpcSimTier::Simplified)==NpcSimTier::Full,
          "an NPC in a Near chunk or cell must be Full");
  require(tier(Mode::Auto,false,false,&tiers,ChunkId{3,0},NpcSimTier::Full)==NpcSimTier::Full &&
          tier(Mode::Auto,false,false,&tiers,ChunkId{3,0},NpcSimTier::Simplified)==NpcSimTier::Simplified &&
          tier(Mode::Auto,false,false,&tiers,ChunkId{4,0},NpcSimTier::Full)==NpcSimTier::Simplified,
          "the NPC tier must use the Near enter radius 2 and exit radius 3");
  std::puts("NPC simulation tiers: modes, hero, streaming switch, Near ring and exit hysteresis passed");
  }
}

int main() {
  TemporaryDirectory temporary;
  try {
    const auto* gothic=std::getenv("GOTHIC_DIR");
    require(gothic!=nullptr && *gothic!='\0',"GOTHIC_DIR must point to a Gothic II installation");
    const char* args[]={"gothic-worldbase-contract","-g",gothic};
    CommandLine commandLine(3,args);
    Resources resources;
    Resources::loadBase(WorldChunkFixtures::worldBaseProfile());
    zenkit::Vfs sourceVfs;
    fs::path work;
    BaseImport::mountRuntime(sourceVfs,gothic,work);
    const auto* entry=sourceVfs.find("NEWWORLD.ZEN");
    require(entry!=nullptr,"NEWWORLD.ZEN is missing from the import reference VFS");
    auto input=entry->open_read();
    input->seek(0,zenkit::Whence::END);
    std::vector<std::byte> bytes(input->tell()); input->seek(0,zenkit::Whence::BEG);
    require(input->read(bytes.data(),bytes.size())==bytes.size(),"incomplete archive world");
    auto buffer=zenkit::Read::from(&bytes);
    zenkit::World world;
    world.load(buffer.get(),zenkit::GameVersion::GOTHIC_2);
    const WorldChunkSource source={"NEWWORLD.ZEN",bytes.size(),worldChunkCrc32(bytes.data(),bytes.size())};
    worldDataContract(world,source,temporary.path/"world-data");
    const auto rawPolygons=world.world_mesh.geometry.size();
    const auto rawVertices=world.world_mesh.polygon_vertex_indices;
    const auto rawFeatures=world.world_mesh.polygon_feature_indices;
    auto zen=asset::fromZenKit(world.world_mesh);
    const auto dir=temporary.path/"NEWWORLD";
    const auto manifest=writeWorldChunks(zen,source,dir);
    auto base=readWorldChunks(dir);
    const auto difference=compareWorldMeshes(canonicalWorldMesh(zen),base);
    require(difference.empty(),"canonical round trip: "+difference);
    const auto cells=readWorldChunkManifest(dir);
    sameManifest(manifest,cells,"NEWWORLD string entries");
    require(cells.cells.size()==manifest.chunks.size(),"NEWWORLD must give one cell per chunk");
    std::printf("NEWWORLD.ZEN: %zu bytes, CRC32 %08x, %zu triangles, %zu chunks; canonical round trip equal\n",
                bytes.size(),source.crc32,zen.polygons.material_indices.size(),manifest.chunks.size());
    WorldData::Data loaded;
    loadWorld(loaded,base,"NEWWORLD.ZEN");
    require(base.name==zen.name && base.bbox.min==zen.bbox.min && base.bbox.max==zen.bbox.max,"base load must preserve source name and bounds");
    require(world.world_mesh.geometry.size()==rawPolygons && world.world_mesh.polygon_vertex_indices==rawVertices &&
            world.world_mesh.polygon_feature_indices==rawFeatures,"mesh conversion must preserve raw BSP geometry");
    regionContract(loaded,base);
    const auto zenCloth=WorldCloth::extract(zen);
    const auto baseCloth=WorldCloth::extract(base);
    clothContract(zenCloth,baseCloth);
    selectionContract(temporary.path);
    chunkContract(temporary.path);
    worldbasePhysicsContract(zen,base);
    if(!zenCloth.original.polygons.material_indices.empty())
      visualContract(zenCloth.original,baseCloth.original,"Original cloth");
    visualContract(zen,base,"Landscape");
    std::puts("World base contract passed");
    return EXIT_SUCCESS;
    }
  catch(const std::exception& error) {
    std::fprintf(stderr,"FAIL: %s\n",error.what());
    return EXIT_FAILURE;
    }
  }
