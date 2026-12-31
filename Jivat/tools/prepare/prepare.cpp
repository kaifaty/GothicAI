#include "prepare.h"
#include "worldcook.h"
#include "resourcecook.h"
#include "../../common/basestore.h"

#include "gothicglb.h"
#if CONTENT_CONVERT_PACKED_MESH
#include "clipcook.h"
#include "skincook.h"
#include "graphics/mesh/cookedglb.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "worldentities.h"
#endif

#include <array>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace fs = std::filesystem;

namespace ContentPrepare {
#if CONTENT_CONVERT_PACKED_MESH
static void prepareMeshes(const fs::path& base, const std::string& key) {
  if(std::getenv("JIVAT_PACKED_MESHES")) return;
  BaseStore::preparePackedMeshes(key,PackedMesh::verifyCache,
    [&](const auto& file) {
      PackedMesh::cookCache(base/"content"/"meshes",file,true,BaseStore::cacheRoot()/"resource-cook"/"meshes");
      });
  }
#endif

void prepare(const fs::path& base) {
#if CONTENT_CONVERT_PACKED_MESH
  BaseImport::Identity identity;
  const auto selected=BaseStore::openPreparedBase(base,identity);
  const auto& root=selected.path;
  if(BaseStore::projectionVersion(root)!=0 || !fs::is_regular_file(root/"programs/programs.json"))
    throw std::runtime_error("prepare requires a full combined base, not a projection");
  const auto relative=BaseStore::cacheRoot().lexically_relative(root);
  if(!relative.empty() && *relative.begin()!="..")
    throw std::runtime_error("cache root must be outside the input base");
  bool haveMesh=false;
  for(const auto& entry:fs::directory_iterator(root/"content"/"meshes"))
    if(entry.is_regular_file() && entry.path().extension()==".glb") {
      haveMesh=true;
      break;
      }
  if(!haveMesh) throw std::runtime_error("prepare requires mesh inputs");
  std::string reason;
  if(!BaseImport::matches(root,identity,true,&reason))
    throw std::runtime_error("invalid full base: "+reason);
  if(!WorldCook::prepareWorlds(root,identity.fingerprint))
    throw std::runtime_error("prepare requires world catalogues or uncooked world inputs");
  prepareMeshes(root,identity.fingerprint);
  ClipCook::prepare(root,identity.fingerprint);
  SkinCook::prepare(root,identity.fingerprint);
#else
  (void)base;
  throw std::runtime_error("prepare requires the engine build of content-convert");
#endif
  }

void prepareResolved(const fs::path& base) {
  const auto key=BaseImport::readIdentity(base).fingerprint;
  WorldCook::prepareWorlds(base,key);
#if CONTENT_CONVERT_PACKED_MESH
  try {
    ClipCook::prepare(base,key,false);
    }
  catch(const std::exception& e) {
    std::cerr << "Animation archive: " << e.what() << ", using source assets if unavailable\n";
    }
  try {
    SkinCook::prepare(base,key,false);
    }
  catch(const std::exception& e) {
    std::cerr << "Skin archive: " << e.what() << ", using source assets if unavailable\n";
    }
  try {
    prepareMeshes(base,key);
    }
  catch(const std::exception& e) {
    std::cerr << "PackedMesh: " << e.what() << ", using source assets if unavailable\n";
    }
#endif
  }

void buildSkin(const fs::path& source,const fs::path& output) {
#if CONTENT_CONVERT_PACKED_MESH
  CookedGlb::cook(source,output);
#else
  (void)source;
  (void)output;
  throw std::runtime_error("build-skin requires the engine build of content-convert");
#endif
  }

void packMeshes(const fs::path& source,const fs::path& output,bool compress) {
#if CONTENT_CONVERT_PACKED_MESH
  PackedMesh::cookCache(source,output,compress);
#else
  (void)source;
  (void)output;
  (void)compress;
  throw std::runtime_error("pack-meshes requires the engine build of content-convert");
#endif
  }

void buildMeshes(const fs::path& source,const fs::path& output) {
#if CONTENT_CONVERT_PACKED_MESH
  const auto meshes=fs::canonical(source);
  if(fs::is_symlink(output)) throw std::runtime_error("linked mesh build directory");
  const auto root=fs::weakly_canonical(fs::absolute(output));
  const auto relative=root.lexically_relative(meshes);
  if(!relative.empty() && *relative.begin()!="..")
    throw std::runtime_error("build directory must be outside the input meshes");
  const auto cache=root/".resource-cook";
  if(fs::is_symlink(cache) || fs::is_symlink(cache/".archive.lock") || fs::is_symlink(root/"meshes.gpa"))
    throw std::runtime_error("linked mesh build output");
  fs::create_directories(cache);
  auto lock=BaseStore::exclusiveLock(cache/".archive.lock");
  const auto next=cache/"next.gpa";
  if(fs::is_symlink(next)) throw std::runtime_error("linked mesh staging file");
  if(fs::is_regular_file(next)) fs::remove(next);
  PackedMesh::cookCache(meshes,next,true,cache,true);
  PackedMesh::verifyCache(next);
  fs::rename(next,root/"meshes.gpa");
#else
  (void)source;
  (void)output;
  throw std::runtime_error("build-meshes requires the engine build of content-convert");
#endif
  }

void selfTest(const fs::path& dir) {
  ResourceCook::selfTest(dir);
#if CONTENT_CONVERT_PACKED_MESH
  const auto require=[](bool ok,const char* message) {
    if(!ok) throw std::runtime_error(message);
    };
  // Use only the temporary cache for this last check in the self-test process.
  const auto cache=dir/"base-cache";
#ifdef _WIN32
  require(_wputenv_s(L"JIVAT_BASE_CACHE",cache.c_str())==0,"set temporary cache");
#else
  require(setenv("JIVAT_BASE_CACHE",cache.c_str(),1)==0,"set temporary cache");
#endif
  ClipCook::selfTest(dir);
  SkinCook::selfTest(dir);
  const auto meshes=dir/"meshes";
  fs::create_directories(meshes);
  fs::copy_file(dir/"mesh.glb",meshes/"mesh.glb");
  const auto original=gothicglb::readFile(meshes/"mesh.glb");
  // A single 4x4 DXT1 block. The archive owns the DDS tail separately from GPM.
  fs::create_directories(dir/"textures");
  const auto texture=dir/"textures"/"BARREL.dds";
  std::array<uint32_t,34> dds{0x20534444,124,0x81007,4,4,8,0,1};
  dds[19]=32;
  dds[20]=4;
  dds[21]=0x31545844;
  dds[27]=0x1000;
  gothicglb::writeFile(texture,dds.data(),sizeof(dds));
  const auto key=BaseImport::sha256("packing fixture");
  const auto index=gothicglb::readFile(dir/"cooked"/"chunks.wci");
  WorldChunkManifest manifest;
  manifest.source={"TEST.ZEN",12,34};
  WorldEntities::Placement start{};
  start.key=WorldEntities::Key::placed(manifest.source.world,"pack","entry");
  start.components.emplace_back(WorldEntities::Start{"START"});
  const auto entities=dir/"archive-entities";
  WorldEntities::Catalogue::write(entities,manifest,{start});
  const auto verifyComponents=[&](const fs::path& file) {
    WorldEntities::Catalogue::openArchive(file,manifest,key).verify();
    };
  size_t worldCooks=0, meshCooks=0, componentCooks=0;
  auto prepare=[&] {
    BaseStore::prepareWorld(key,"TEST",
      [&](const auto& out) { require(gothicglb::readFile(out/"chunks.wci")==index,"cached world index"); },
      [&](const auto& out) {
        ++worldCooks;
        fs::copy_file(dir/"cooked"/"chunks.wci",out/"chunks.wci");
        });
    BaseStore::prepareComponentArchive(key,"TEST",verifyComponents,
      [&](const auto& file) {
        ++componentCooks;
        WorldEntities::Catalogue::open(entities,manifest).pack(file,manifest,key);
        });
    BaseStore::preparePackedMeshes(key,
      [](const auto& file) { PackedMesh::verifyCache(file); },
      [&](const auto& file) {
        ++meshCooks;
        PackedMesh::cookCache(meshes,file,true,cache/"resource-cook"/"meshes");
        });
    };
  prepare();
  prepare();
  require(worldCooks==1 && meshCooks==1 && componentCooks==1,"reuse current world, component and packing revisions");
  const auto archive=BaseStore::componentArchivePath(key,"TEST");
  const auto components=gothicglb::readFile(archive);
  bool failed=false;
  try {
    BaseStore::prepareComponentArchive(key,"TEST",
      [&](const auto& file) {
        if(file==archive) throw std::runtime_error("force replacement");
        verifyComponents(file);
        },
      [](const auto& file) { gothicglb::writeFile(file,"partial",7); });
    }
  catch(const std::runtime_error&) { failed=true; }
  require(failed && gothicglb::readFile(archive)==components,"invalid replacement must preserve the component archive");
  gothicglb::writeFile(archive,"partial",7);
  prepare();
  require(componentCooks==2 && worldCooks==1 && meshCooks==1 && gothicglb::readFile(archive)==components,
          "repair only the damaged component archive");
  const auto packed=BaseStore::packedMeshPath(key);
  const auto cooked=ResourceCook::open(cache/"resource-cook"/"meshes");
  require(cooked.records.at("mesh.glb").schema=="GPM1" && !cooked.read("mesh.glb").empty(),
          "base mesh block missing from resource manifest");
  const auto& mesh=cooked.records.at("mesh.glb");
  require(mesh.references==std::vector<std::string>{"BARREL.TGA","EMPTY.TGA"} && mesh.dependencies.empty(),
          "packed slots must reference logical materials without depending on pixels");
  const auto before=gothicglb::readFile(packed);
  dds[32]=0xf800;
  gothicglb::writeFile(texture,dds.data(),sizeof(dds));
  auto stale=before;
  // First record follows its CRC. The 12-byte footer starts with the archive tag.
  require(stale.size()>19 && stale[7]==stale[stale.size()-9],"matching GPM and GPA revisions");
  stale[stale.size()-9]='0';
  gothicglb::writeFile(packed,stale.data(),stale.size());
  prepare();
  require(worldCooks==1 && meshCooks==2 && gothicglb::readFile(meshes/"mesh.glb")==original,
          "a stale packing revision must rebuild only the derived mesh archive");
  const auto reused=ResourceCook::open(cache/"resource-cook"/"meshes").records.at("mesh.glb");
  require(gothicglb::readFile(packed)!=before && reused.key==mesh.key && reused.digest==mesh.digest &&
          reused.references==mesh.references,"new pixels must update the tail without changing the mesh block");
  auto damaged=gothicglb::readFile(packed);
  damaged[8]^=1;
  gothicglb::writeFile(packed,damaged.data(),damaged.size());
  prepare();
  require(worldCooks==1 && meshCooks==3,"repair damaged mesh data behind a valid index");
  PackedMesh::verifyCache(packed);
  const auto good=gothicglb::readFile(packed);
  bool rejected=false;
  try {
    BaseStore::preparePackedMeshes(key,
      [](const auto&) { throw std::runtime_error("force replacement"); },
      [](const auto& file) {
        gothicglb::writeFile(file,"partial",7);
        throw std::runtime_error("simulated write failure");
        });
    }
  catch(const std::runtime_error& e) { rejected=std::string_view(e.what())=="simulated write failure"; }
  require(rejected && gothicglb::readFile(packed)==good,"failed write must preserve the previous archive");
#else
  (void)dir;
#endif
  }
}
