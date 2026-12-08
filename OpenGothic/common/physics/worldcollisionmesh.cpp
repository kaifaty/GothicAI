#include "worldcollisionmesh.h"

#include "worldchunkcatalogue.h"
#include "worldchunkcook.h"
#include "worldchunkcookedsource.h"
#include "worldclothbundle.h"
#include "worldcollisionbuild.h"
#include "worldcollisionbundle.h"

#include <Tempest/Log>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string_view>
#include <system_error>

namespace fs = std::filesystem;

namespace {

using Clock = std::chrono::steady_clock;

[[noreturn]] void fail(const std::string& reason) {
  throw std::runtime_error(reason);
  }

std::string cellName(ChunkId id) {
  return std::to_string(id.x)+","+std::to_string(id.z);
  }

// The cooked world of the load: world.json read again, the index the load read, every cell's .wcb beside the GLB
// the load read, each checked as readCookedWorld checks it. file names what is being read, for the log line.
CookedWorld readLoaded(const CookedSet& set, const CookedIndex& index, const WorldCatalogue* catalogue, std::string& file) {
  CookedWorld world;
  world.dir = set.dir;
  file = (set.dir/"world.json").string();
  world.manifest = readWorldChunkManifest(set.dir);
  const auto& source = world.manifest.source;
  if(source.world!=set.source.world || source.size!=set.source.size || source.crc32!=set.source.crc32)
    fail("world.json names another source world than at load");
  world.index = index;
  checkCookedIndex(world.index,world.manifest);
  world.cells.reserve(world.manifest.cells.size());
  for(size_t i=0;i<world.manifest.cells.size();++i) {
    const auto& name = world.manifest.cells[i].drawFile();
    const auto glb = chunkGlbPath(set.dir,set.overrideDir,name);
    auto path = glb;
    path.replace_extension(".wcb");
    file = path.string();
    try {
      std::error_code error;
      if(!fs::is_regular_file(path,error))
        fail("the cell's .wcb is missing");
      auto chunk = CookedChunk::read(path);
      checkCookedCell(chunk,i,world.manifest,world.index,glb);
      world.cells.push_back(std::move(chunk));
      }
    catch(const std::exception&) {
      if(catalogue==nullptr || !catalogue->canRecoverIndexedChunk())
        throw;
      auto chunk = recoverIndexedChunk(glb,world.index,i,world.manifest.materials);
      checkCookedCell(chunk,i,world.manifest,world.index,glb);
      world.cells.push_back(std::move(chunk));
      Tempest::Log::i("[world-collision] ",file," not used, recovered the cell from its GLB");
      }
    }
  return world;
  }

}

asset::WorldMesh assembleCollisionMesh(const CookedWorld& world, const ClothBundle& cloth) {
  if(cloth.cells()!=world.cells.size())
    fail(cloth.name()+" lists "+std::to_string(cloth.cells())+" cells, the cooked world "+
         std::to_string(world.cells.size()));
  CookedParts parts;
  parts.collision = true;
  size_t named = 0;
  for(size_t c=0;c<cloth.cells();++c) {
    parts.exclusions.push_back(cloth.exclusions(c));
    named += parts.exclusions.back().size();
    }
  if(named!=cloth.originalTriangles())
    fail(cloth.name()+": its exclusions name "+std::to_string(named)+" triangles, its original mesh has "+
         std::to_string(cloth.originalTriangles()));
  return assembleCookedWorld(world,nullptr,parts);
  }

bool collisionMeshEnabled() {
  const auto* env = std::getenv("OPENGOTHIC_COLLISION_MESH");
  return env==nullptr || std::string_view(env)!="0";
  }

std::string WorldCollisionInput::probe() const {
  const char* tag = "landscape";
  switch(source) {
    case Source::Landscape:       tag = "landscape";        break;
    case Source::Chunks:          tag = "chunks";           break;
    case Source::CollisionBundle: tag = "collision-bundle"; break;
    case Source::CollisionGlb:    tag = "collision-glb";    break;
    }
  return std::string(" input=")+tag+" input_ms="+std::to_string(ms);
  }

WorldCollisionInput worldCollisionInput(const ChunkTable& table, bool clothBundle) {
  const auto started = Clock::now();
  WorldCollisionInput out;
  const auto* set   = table.source ? table.source->cooked().cookedSet() : nullptr;
  const auto* index = table.source ? table.source->cooked().cookedIndex() : nullptr;

  if(collisionMeshEnabled()) {
    // 1. Cooked collision bundle (collision.wcol) beside chunks.wci (Д4).
    if(set!=nullptr && index!=nullptr && set->stale.empty() && clothBundle) {
      const auto colPath = set->index.parent_path()/wcol::FileName;
      std::error_code ec;
      if(fs::is_regular_file(colPath,ec)) {
        try {
          const auto bundle = CollisionBundle::read(colPath);
          checkCollisionBundle(bundle,*set);
          out.mesh   = bundle.toWorldMesh();
          out.source = WorldCollisionInput::Source::CollisionBundle;
          out.ms     = std::chrono::duration<double,std::milli>(Clock::now()-started).count();
          char ms[32], err[32];
          std::snprintf(ms,sizeof(ms),"%.1f",out.ms);
          std::snprintf(err,sizeof(err),"%.2f",double(bundle.header().maxErrorCm));
          Tempest::Log::i("[world-collision] bundle ",colPath.string(),": ",
                          uint64_t(out.mesh->polygons.material_indices.size())," triangles, ",
                          uint64_t(out.mesh->vertices.size())," vertices, err<=",err," cm, ",ms," ms");
          return out;
          }
        catch(const std::exception& e) {
          Tempest::Log::e("[world-collision] ",colPath.string(),": ",e.what(),"; falling back to chunk records");
          }
        catch(...) {
          Tempest::Log::e("[world-collision] ",colPath.string(),": unknown error; falling back to chunk records");
          }
        }
      }

    // 2. Explicit role="collision" GLBs declared in world.json when present on disk (Д4).
    if(table.source && !table.source->worldDir().empty()) {
      bool anyDeclared = false;
      for(const auto& entry:table.entries) {
        for(const auto& ref:entry.meshes)
          if(ref.role==ChunkMeshRole::Collision) {
            anyDeclared = true;
            break;
            }
        if(anyDeclared)
          break;
        }
      if(anyDeclared) {
        const auto& dir = table.source->worldDir();
        const auto& over = table.source->overrideDir();
        try {
          const auto manifest = readWorldChunkManifest(dir);
          std::vector<std::vector<uint32_t>> sourceLists;
          bool builtSourceLists = false;
          const auto fallbackCell = [&](size_t cell) -> asset::WorldMesh {
            if(table.source->catalogue()!=nullptr)
              return table.source->readLandscape(cell).mesh;
            if(!builtSourceLists) {
              sourceLists = chunkSourceLists(table);
              builtSourceLists = true;
              }
            if(cell>=sourceLists.size() || sourceLists[cell].empty())
              return {};
            return table.source->read(cell,sourceLists[cell]).mesh;
            };
          auto glbRes = readRoleCollisionMeshes(dir,over,manifest,fallbackCell);
          if(glbRes.mesh) {
            out.mesh   = std::move(glbRes.mesh);
            out.source = WorldCollisionInput::Source::CollisionGlb;
            out.ms     = std::chrono::duration<double,std::milli>(Clock::now()-started).count();
            char ms[32];
            std::snprintf(ms,sizeof(ms),"%.1f",out.ms);
            Tempest::Log::i("[world-collision] role=collision (",glbRes.collisionCells," cells, ",
                            glbRes.fallbackCells," fallback): ",
                            uint64_t(out.mesh->polygons.material_indices.size())," triangles, ",
                            uint64_t(out.mesh->vertices.size())," vertices, ",ms," ms");
            return out;
            }
          }
        catch(const std::exception& e) {
          Tempest::Log::e("[world-collision] role=collision: ",e.what(),"; falling back to draw chunks");
          }
        }
      }
    }

  if(set==nullptr || index==nullptr)
    return out;
  std::string file = set->index.string();
  try {
    if(!set->stale.empty())
      fail(set->stale);
    const auto bundlePath = set->index.parent_path()/wcl::FileName;
    file = bundlePath.string();
    std::error_code error;
    if(!fs::is_regular_file(bundlePath,error))
      fail("the world cloth bundle is missing");
    const auto bundle = ClothBundle::read(bundlePath);
    checkClothBundle(bundle,*set);
    if(!clothBundle)
      fail("WorldCloth::extract did not take the bundle for this load");
    const auto world = readLoaded(*set,*index,table.source->catalogue(),file);
    file = set->index.string();
    // What extract left of each cell in the loaded table is what the bundle leaves of its .wcb.
    if(table.entries.size()!=world.cells.size())
      fail("the loaded chunk table has "+std::to_string(table.entries.size())+" cells, the cooked world "+
           std::to_string(world.cells.size()));
    for(size_t c=0;c<world.cells.size();++c) {
      const auto kept = world.cells[c].triangles().size()-std::min(world.cells[c].triangles().size(),
                                                                  bundle.exclusions(c).size());
      if(kept!=table.entries[c].triangleCount)
        fail("cell "+cellName(world.manifest.cells[c].id)+": the bundle leaves "+std::to_string(kept)+
             " triangles, the loaded chunk table "+std::to_string(table.entries[c].triangleCount));
      }
    out.mesh   = assembleCollisionMesh(world,bundle);
    out.source = WorldCollisionInput::Source::Chunks;
    }
  catch(const std::exception& e) {
    out.mesh.reset();
    out.source = WorldCollisionInput::Source::Landscape;
    Tempest::Log::e("[world-collision] ",file,": ",e.what(),"; the collision comes from the stitched landscape");
    }
  catch(...) {
    out.mesh.reset();
    out.source = WorldCollisionInput::Source::Landscape;
    Tempest::Log::e("[world-collision] ",file,": unknown error; the collision comes from the stitched landscape");
    }
  out.ms = std::chrono::duration<double,std::milli>(Clock::now()-started).count();
  if(out.mesh) {
    char ms[32];
    std::snprintf(ms,sizeof(ms),"%.1f",out.ms);
    Tempest::Log::i("[world-collision] chunks ",set->index.string(),": ",
                    uint64_t(out.mesh->polygons.material_indices.size())," triangles, ",
                    uint64_t(out.mesh->vertices.size())," vertices, ",ms," ms");
    }
  return out;
  }

const asset::WorldMesh& WorldCollisionSource::operator()() {
  ++count;
  if(!built)
    built = worldCollisionInput(table,clothBundle);
  // A catalogue start has no stitched landscape: the world is read and stitched now, as the old start had it.
  if(!built->mesh && table.source && table.source->catalogue()) {
    if(!stitched)
      stitched = table.source->catalogue()->stitchedLandscape();
    return *stitched;
    }
  return built->select(landscape);
  }

std::string WorldCollisionSource::probe() const {
  return built ? built->probe() : " input=cache input_ms=0";
  }
