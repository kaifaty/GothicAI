#include "worldchunksruntime.h"

#include <algorithm>
#include <map>
#include <stdexcept>

#include "worldchunkglb.h"
#include "worldchunkcatalogue.h"
#include "worldchunkcookedsource.h"

void retainWorldTriangles(asset::WorldMesh& mesh, std::span<const uint32_t> triangles, ChunkTable* chunks) {
  const auto count=mesh.polygons.material_indices.size();
  if(chunks!=nullptr && chunks->triangleChunks.size()!=count)
    throw std::runtime_error("world triangles: chunk ownership does not match polygons");
  if(chunks!=nullptr && (chunks->source || !chunks->triangleSources.empty()) && chunks->triangleSources.size()!=count)
    throw std::runtime_error("world triangles: chunk source IDs do not match polygons");
  for(size_t i=0;i<triangles.size();++i)
    if(triangles[i]>=count || (i!=0 && triangles[i]<=triangles[i-1]))
      throw std::runtime_error("world triangles: retained IDs must be increasing, unique and in range");

  asset::PolygonList retained;
  retained.material_indices.reserve(triangles.size());
  retained.lightmap_indices.reserve(triangles.size());
  retained.flags.reserve(triangles.size());
  retained.vertex_indices.reserve(triangles.size()*3);
  retained.feature_indices.reserve(triangles.size()*3);
  std::vector<uint32_t> ownership;
  std::vector<uint32_t> sources;
  if(chunks!=nullptr) {
    ownership.reserve(triangles.size());
    if(!chunks->triangleSources.empty())
      sources.reserve(triangles.size());
    for(auto& entry:chunks->entries) {
      entry.triangleCount=0;
      entry.min=entry.max={};
      }
    }
  for(const auto triangle:triangles) {
    retained.material_indices.push_back(mesh.polygons.material_indices[triangle]);
    retained.lightmap_indices.push_back(mesh.polygons.lightmap_indices[triangle]);
    retained.flags.push_back(mesh.polygons.flags[triangle]);
    for(size_t corner=0;corner<3;++corner) {
      retained.vertex_indices.push_back(mesh.polygons.vertex_indices[triangle*3+corner]);
      retained.feature_indices.push_back(mesh.polygons.feature_indices[triangle*3+corner]);
      }
    if(chunks==nullptr)
      continue;
    const auto owner=chunks->triangleChunks[triangle];
    ownership.push_back(owner);
    if(!chunks->triangleSources.empty())
      sources.push_back(chunks->triangleSources[triangle]);
    auto& entry=chunks->entries.at(owner);
    if(entry.triangleCount++==0)
      entry.min=entry.max=mesh.vertices[mesh.polygons.vertex_indices[triangle*3]];
    for(size_t corner=0;corner<3;++corner) {
      const auto& vertex=mesh.vertices[mesh.polygons.vertex_indices[triangle*3+corner]];
      for(unsigned axis=0;axis<3;++axis) {
        entry.min[axis]=std::min(entry.min[axis],vertex[axis]);
        entry.max[axis]=std::max(entry.max[axis],vertex[axis]);
        }
      }
    }
  mesh.polygons=std::move(retained);
  if(chunks!=nullptr) {
    chunks->triangleChunks=std::move(ownership);
    chunks->triangleSources=std::move(sources);
    }
  }

std::vector<std::vector<uint32_t>> chunkSourceLists(const ChunkTable& chunks) {
  if(chunks.source && chunks.source->catalogue())
    return {};
  if(chunks.triangleSources.size()!=chunks.triangleChunks.size())
    throw std::runtime_error("world triangles: chunk source IDs do not match the chunk ownership");
  std::vector<std::vector<uint32_t>> result(chunks.entries.size());
  for(size_t i=0;i<result.size();++i)
    result[i].reserve(chunks.entries[i].triangleCount);
  for(size_t t=0;t<chunks.triangleChunks.size();++t)
    result.at(chunks.triangleChunks[t]).push_back(chunks.triangleSources[t]);
  return result;
  }

std::vector<std::vector<uint32_t>> chunkTriangleLists(const asset::WorldMesh& mesh, const ChunkTable& chunks) {
  if(chunks.triangleChunks.size()!=mesh.polygons.material_indices.size())
    throw std::runtime_error("world triangles: chunk ownership does not match polygons");
  std::vector<std::vector<uint32_t>> result(chunks.entries.size());
  for(size_t triangle=0;triangle<chunks.triangleChunks.size();++triangle)
    result.at(chunks.triangleChunks[triangle]).push_back(uint32_t(triangle));
  return result;
  }

using WorldGlb::ChunkReader;
using WorldGlb::FeatureKey;
using WorldGlb::VertexKey;
using WorldGlb::fail;

CookedChunk recoverIndexedChunk(const std::filesystem::path& path, const CookedIndex& index, size_t cell,
                                std::span<const asset::Material> baseMaterials) {
  // Verify the bytes we parse, so the index still refers to these local slots and triangle ordinals.
  const auto glb = gothicglb::parseGlb(path);
  const auto& entry = index.cells()[cell];
  const auto hash = sha256Bytes(glb.bytes);
  if(glb.bytes.size()!=entry.glbSize || !std::equal(hash.begin(),hash.end(),entry.glbSha256))
    fail(path.string()+": the GLB differs from the cooked index (length or SHA-256)");
  ChunkReader reader;
  reader.read(glb);

  CookedChunkData data;
  auto& header = data.header;
  header.cell       = {entry.x,entry.z};
  header.glbSize    = glb.bytes.size();
  header.glbSha256  = hash;
  header.worldSize  = index.header().worldSize;
  header.worldCrc32 = index.header().worldCrc32;

  // The cook writes each array in GLB first-use order. Equal keys are a single local slot even
  // when the index resolves it to a split or appended ID in the complete set.
  std::map<VertexKey,uint32_t> vertices;
  std::map<FeatureKey,uint32_t> features;
  std::map<std::string,uint32_t> addedMaterials;
  std::vector<uint32_t> materials(reader.materials.size(),wcb::None);
  data.triangles.reserve(reader.triangles.size());
  for(const auto& triangle:reader.triangles) {
    auto& material = materials[triangle.material];
    if(material==wcb::None) {
      const auto& record = reader.materials[triangle.material];
      const auto next = uint32_t(data.materials.size());
      if(record.index>=0 && size_t(record.index)<baseMaterials.size() &&
         gothicglb::sameMaterial(baseMaterials[size_t(record.index)],record.material)) {
        material = next;
        data.materials.emplace_back(uint32_t(record.index),record.material);
        } else {
        const auto [it,inserted] = addedMaterials.emplace(gothicglb::materialJson(record.material,0),next);
        material = it->second;
        if(inserted)
          data.materials.emplace_back(wcb::None,record.material);
        }
      }
    wcb::Triangle cooked {};
    cooked.material = material;
    cooked.order    = triangle.order<0 ? wcb::Added : uint32_t(triangle.order);
    cooked.lightmap = triangle.lightmap;
    cooked.flags    = wcb::packFlags(triangle.flags);
    cooked.sector   = triangle.flags.sector_index;
    for(size_t c=0;c<triangle.corners.size();++c) {
      const auto& corner = triangle.corners[c];
      const auto& p = corner.position;
      const auto [v,newVertex] = vertices.emplace(corner.vertex,uint32_t(data.positions.size()));
      if(newVertex) {
        if(data.positions.empty())
          header.min = header.max = p;
        else
          for(unsigned axis=0;axis<3;++axis) {
            header.min[axis] = std::min(header.min[axis],p[axis]);
            header.max[axis] = std::max(header.max[axis],p[axis]);
            }
        data.positions.push_back({p.x,p.y,p.z,uint32_t(corner.vertex.id)});
        }
      const auto [f,newFeature] = features.emplace(corner.feature,uint32_t(data.features.size()));
      if(newFeature) {
        const auto& x = corner.value;
        data.features.push_back({x.texture.x,x.texture.y,x.light,x.normal.x,x.normal.y,x.normal.z,
                                 uint32_t(corner.feature.id)});
        }
      cooked.vertex[c]  = v->second;
      cooked.feature[c] = f->second;
      }
    data.triangles.push_back(cooked);
    }
  auto bytes = std::make_shared<const std::vector<uint8_t>>(encodeCookedChunk(data,wcb::LegacyVersion));
  return CookedChunk::open(*bytes,path.string(),bytes);
  }

struct ChunkMeshSource::Impl : WorldGlb::SourceIds {
  std::vector<WorldChunkFile> files;
  CookedChunkSource cooked; // the cells' .wcb files, when the world is cooked beside its GLBs
  std::shared_ptr<const WorldCatalogue> catalogue; // a catalogue start's; its GLB reads take the catalogue's ids
  std::filesystem::path dir, overrideDir;
  };

size_t ChunkMeshSource::memoryBytes() const {
  size_t bytes=sizeof(*this)+sizeof(Impl)+impl->files.capacity()*sizeof(WorldChunkFile)+
               impl->materials.capacity()*sizeof(asset::Material)+impl->cooked.memoryBytes()+
               (impl->catalogue ? impl->catalogue->memoryBytes() : 0);
  for(const auto& file:impl->files)
    bytes+=file.path.native().capacity()*sizeof(std::filesystem::path::value_type);
  for(const auto& material:impl->materials)
    bytes+=material.name.capacity()+material.texture.capacity()+material.detail_object.capacity();
  bytes+=impl->materialIds.size()*(sizeof(decltype(impl->materialIds)::value_type)+sizeof(void*)*4);
  for(const auto& material:impl->addedMaterials)
    bytes+=sizeof(material)+sizeof(void*)*4+material.first.capacity();
  bytes+=impl->vertices.capacity()*sizeof(impl->vertices[0]);
  bytes+=impl->features.capacity()*sizeof(impl->features[0]);
  return bytes;
  }

WorldChunkMesh ChunkMeshSource::read(size_t chunk, std::span<const uint32_t> sources, bool currentFile) const {
  return impl->cooked.read(chunk,sources,currentFile,{impl->files.at(chunk),impl->materials,impl->vertexCount,
                           impl->featureCount,impl->catalogue.get()},[&] {
    return impl->catalogue ? impl->catalogue->readGlb(chunk,&sources,currentFile) : readGlb(chunk,sources,currentFile);
    });
  }

WorldChunkMesh ChunkMeshSource::readLandscape(size_t chunk, bool currentFile) const {
  const auto* catalogue = impl->catalogue.get();
  if(catalogue==nullptr)
    fail("ChunkMeshSource::readLandscape needs a catalogue start");
  return impl->cooked.readLandscape(chunk,catalogue->exclusions(chunk),catalogue->kept(chunk),currentFile,
                                    {impl->files.at(chunk),impl->materials,impl->vertexCount,impl->featureCount,catalogue},
                                    [&] { return catalogue->readGlb(chunk,nullptr,currentFile); });
  }

const WorldCatalogue* ChunkMeshSource::catalogue() const { return impl->catalogue.get(); }

const CookedChunkSource& ChunkMeshSource::cooked() const { return impl->cooked; }

const std::filesystem::path& ChunkMeshSource::worldDir() const { return impl->dir; }

const std::filesystem::path& ChunkMeshSource::overrideDir() const { return impl->overrideDir; }

std::shared_ptr<const ChunkMeshSource> ChunkMeshSource::fromCatalogue(std::shared_ptr<const WorldCatalogue> catalogue,
                                                                      std::vector<WorldChunkFile> files,
                                                                      std::vector<asset::Material> materials,
                                                                      CookedIndex index, CookedSet set,
                                                                      const WorldCellManifest& manifest) {
  auto source = std::make_shared<Impl>();
  source->files        = std::move(files);
  source->materials    = std::move(materials);
  source->vertexCount  = index.header().vertices;
  source->featureCount = index.header().features;
  source->catalogue    = std::move(catalogue);
  source->dir          = set.dir;
  source->overrideDir  = set.overrideDir;
  source->cooked.loadCatalogue(std::move(index),std::move(set),manifest);
  return std::shared_ptr<const ChunkMeshSource>(new ChunkMeshSource(std::move(source)));
  }

WorldChunkMesh ChunkMeshSource::readGlb(size_t chunk, std::span<const uint32_t> sources, bool currentFile) const {
  auto file=impl->files.at(chunk);
  if(currentFile) {
    file.size=std::filesystem::file_size(file.path);
    file.modified=std::filesystem::last_write_time(file.path);
    }
  file.verify();
  ChunkReader reader;
  reader.read(file.path);
  file.verify();

  std::vector<uint32_t> materials;
  materials.reserve(reader.materials.size());
  for(const auto& material:reader.materials)
    materials.push_back(material.index>=0 ? impl->materialIds.at(material.index) :
                                           impl->addedMaterials.at(gothicglb::materialJson(material.material,0)));

  WorldChunkMesh out;
  out.mesh.materials=impl->materials;
  auto& q=out.mesh.polygons;
  q.material_indices.reserve(sources.size());
  q.lightmap_indices.reserve(sources.size());
  q.flags.reserve(sources.size());
  q.vertex_indices.reserve(sources.size()*3);
  q.feature_indices.reserve(sources.size()*3);
  std::map<uint32_t,uint32_t> vertices,features;
  for(const auto source:sources) {
    const auto& triangle=reader.triangles.at(source);
    q.material_indices.push_back(materials.at(triangle.material));
    q.lightmap_indices.push_back(triangle.lightmap);
    q.flags.push_back(triangle.flags);
    for(const auto& corner:triangle.corners) {
      const auto vertex=std::lower_bound(impl->vertices.begin(),impl->vertices.end(),corner.vertex,
                                         [](const auto& entry,const auto& key) { return entry.first<key; });
      const auto feature=std::lower_bound(impl->features.begin(),impl->features.end(),corner.feature,
                                          [](const auto& entry,const auto& key) { return entry.first<key; });
      const auto vertexId=vertex!=impl->vertices.end() && !(corner.vertex<vertex->first) ?
                              vertex->second : uint32_t(corner.vertex.id);
      const auto featureId=feature!=impl->features.end() && !(corner.feature<feature->first) ?
                               feature->second : uint32_t(corner.feature.id);
      if(vertexId>=impl->vertexCount || featureId>=impl->featureCount)
        fail("chunk source ID outside the loaded world: "+file.path.string());
      const auto [vi,newVertex]=vertices.emplace(vertexId,uint32_t(out.mesh.vertices.size()));
      const auto [fi,newFeature]=features.emplace(featureId,uint32_t(out.mesh.features.size()));
      if(newVertex) {
        out.mesh.vertices.push_back(corner.position);
        out.vertexIds.push_back(vertexId);
        }
      if(newFeature) {
        out.mesh.features.push_back(corner.value);
        out.featureIds.push_back(featureId);
        }
      q.vertex_indices.push_back(vi->second);
      q.feature_indices.push_back(fi->second);
      }
    }
  return out;
  }

asset::WorldMesh readWorldChunks(const std::filesystem::path& dir, const std::filesystem::path& overrideDir,
                                 ChunkTable* chunks, WorldChunkTrace* trace) {
  return ChunkMeshSource::readStitched(dir,overrideDir,chunks,trace,true);
  }

asset::WorldMesh readWorldChunksGlb(const std::filesystem::path& dir, const std::filesystem::path& overrideDir,
                                    ChunkTable& chunks) {
  return ChunkMeshSource::readStitched(dir,overrideDir,&chunks,nullptr,false);
  }

asset::WorldMesh ChunkMeshSource::readStitched(const std::filesystem::path& dir, const std::filesystem::path& overrideDir,
                                               ChunkTable* chunks, WorldChunkTrace* trace, bool cookedCells) {
  const auto manifest = readWorldChunkManifest(dir);
  ChunkTable table;
  auto source=chunks!=nullptr ? std::make_shared<ChunkMeshSource::Impl>() : nullptr;
  if(source!=nullptr) {
    source->dir         = dir;
    source->overrideDir = overrideDir;
    }
  if(chunks!=nullptr) {
    if(manifest.chunkSize!=ChunkId::Size)
      fail("runtime chunks require a 64 m grid");
    for(const auto& cell:manifest.cells)
      table.entries.push_back({cell.id,cell.drawFile(),{},{},0,cell.meshes});
    }
  ChunkReader reader;
  for(const auto& chunk:manifest.chunks) {
    const auto path=WorldGlb::chunkPath(dir,overrideDir,chunk);
    if(source!=nullptr)
      source->files.push_back({path,std::filesystem::file_size(path),std::filesystem::last_write_time(path)});
    reader.read(path);
    if(source!=nullptr)
      source->files.back().verify();
    }
  auto out=reader.stitch(dir,manifest,table,source.get(),trace);
  if(chunks!=nullptr) {
    if(cookedCells)
      source->cooked.load(dir,overrideDir,manifest,source->files,out);
    table.source=std::shared_ptr<const ChunkMeshSource>(new ChunkMeshSource(std::move(source)));
    *chunks=std::move(table);
    }
  return out;
  }
