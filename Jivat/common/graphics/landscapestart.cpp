#include "landscapestart.h"

#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/worldview.h"
#include "loadprobe.h"
#include "resources.h"
#include "worldchunkcatalogue.h"

#include <Tempest/Log>
#include <numeric>
#include <stdexcept>

LandscapeStart landscapeStart(const asset::WorldMesh& landscape, const ChunkTable& chunks) {
  const auto map=PackedMesh::landscapeMaterialMap(landscape);
  const auto* catalogue=chunks.source ? chunks.source->catalogue() : nullptr;
  LandscapeStart out;
  std::vector<bool> listed(landscape.materials.size());
  const auto add=[&](uint32_t id) {
    id=map[id];
    if(!listed[id]) {
      out.materials.push_back(id);
      listed[id]=true;
      }
    };
  if(catalogue!=nullptr) {
    for(const auto id:catalogue->landscapeMaterials())
      add(id);
    const auto [min,max]=catalogue->landscapeBounds();
    out.bounds={Tempest::Vec3(min.x,min.y,min.z),Tempest::Vec3(max.x,max.y,max.z)};
    }
  else {
    for(const auto id:landscape.polygons.material_indices)
      add(id);
    out.bounds=PackedMesh::landscapeBbox(landscape);
    }
  return out;
  }

std::unique_ptr<WorldView> streamingWorldView(const asset::WorldMesh& landscape, const ChunkTable& chunks,
                                              std::string_view skyPreset,const ChunkTable* neighbour,Tempest::Vec3 shift,
                                              const ChunkTable* addon,Tempest::Vec3 addonShift) {
  auto start=landscapeStart(landscape,chunks);
  const auto extend=[&](const ChunkTable* region,Tempest::Vec3 offset) {
    if(!region)
      return;
    const auto [lo,hi]=region->source->catalogue()->landscapeBounds();
    auto& [a,b]=start.bounds;
    a={std::min(a.x,lo.x+offset.x),std::min(a.y,lo.y+offset.y),std::min(a.z,lo.z+offset.z)};
    b={std::max(b.x,hi.x+offset.x),std::max(b.y,hi.y+offset.y),std::max(b.z,hi.z+offset.z)};
    };
  extend(neighbour,shift);
  extend(addon,addonShift);
  {
  Resources::TextureLoadScope textureLoadScope(true);
  for(const auto id:start.materials)
    Resources::loadMaterial(landscape.materials[id],true);
  }
  return std::make_unique<WorldView>(start.bounds,skyPreset);
  }

std::unique_ptr<PackedMesh> packLandscapeChunkMesh(const WorldChunkMesh& chunk,
                                                   const std::vector<uint32_t>& materials,
                                                   std::string_view cellFile) {
  const auto packLegacy = [&]() {
    std::vector<uint32_t> selected(chunk.mesh.polygons.material_indices.size());
    std::iota(selected.begin(),selected.end(),uint32_t(0));
    return std::make_unique<PackedMesh>(chunk.mesh,selected,materials,chunk.vertexIds,chunk.featureIds);
    };
  if(chunk.clusterHierarchy) {
    try {
      auto packed = std::make_unique<PackedMesh>(chunk,materials);
      if(LoadProbe::enabled())
        packed->legacyLandscapeMeshlets = packLegacy()->meshletBounds.size();
      return packed;
      }
    catch(const std::runtime_error& e) {
      Tempest::Log::e("[cluster-lod] ",std::string(cellFile)," uses ordinary meshlets: ",e.what());
      return packLegacy();
      }
    }
  return packLegacy();
  }
