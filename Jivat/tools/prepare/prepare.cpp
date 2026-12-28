#include "prepare.h"
#include "worldcook.h"

#include "basestore.h"
#include "gothicglb.h"
#if CONTENT_CONVERT_PACKED_MESH
#include "graphics/mesh/submesh/packedmesh.h"
#endif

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
    [&](const auto& file) { PackedMesh::cookCache(base/"content"/"meshes",file,true); });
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
    throw std::runtime_error("prepare requires uncooked world inputs");
  prepareMeshes(root,identity.fingerprint);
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
    prepareMeshes(base,key);
    }
  catch(const std::exception& e) {
    std::cerr << "PackedMesh: " << e.what() << ", using source assets if unavailable\n";
    }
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

void selfTest(const fs::path& dir) {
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
  const auto meshes=dir/"meshes";
  fs::create_directories(meshes);
  fs::copy_file(dir/"mesh.glb",meshes/"mesh.glb");
  const auto original=gothicglb::readFile(meshes/"mesh.glb");
  const auto key=BaseImport::sha256("packing fixture");
  const auto index=gothicglb::readFile(dir/"cooked"/"chunks.wci");
  size_t worldCooks=0, meshCooks=0;
  auto prepare=[&] {
    BaseStore::prepareWorld(key,"TEST",
      [&](const auto& out) { require(gothicglb::readFile(out/"chunks.wci")==index,"cached world index"); },
      [&](const auto& out) {
        ++worldCooks;
        fs::copy_file(dir/"cooked"/"chunks.wci",out/"chunks.wci");
        });
    BaseStore::preparePackedMeshes(key,
      [](const auto& file) { PackedMesh::verifyCache(file); },
      [&](const auto& file) { ++meshCooks; PackedMesh::cookCache(meshes,file,true); });
    };
  prepare();
  prepare();
  require(worldCooks==1 && meshCooks==1,"reuse current world and packing revision");
  const auto packed=BaseStore::packedMeshPath(key);
  auto stale=gothicglb::readFile(packed);
  // First record follows its CRC. The 12-byte footer starts with the archive tag.
  require(stale.size()>19 && stale[7]==stale[stale.size()-9],"matching GPM and GPA revisions");
  stale[stale.size()-9]='0';
  gothicglb::writeFile(packed,stale.data(),stale.size());
  prepare();
  require(worldCooks==1 && meshCooks==2 && gothicglb::readFile(meshes/"mesh.glb")==original,
          "a stale packing revision must rebuild only the derived mesh archive");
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
