#include "worldchunksruntime.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>

#include "gothicglb.h"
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

namespace {

using namespace gothicglb;

[[noreturn]] void fail(const std::string& reason) {
  throw std::runtime_error("world chunks: " + reason);
  }

// Float attributes carry source indices; floats are exact up to 2^24.
constexpr uint32_t    exactIndexLimit = 1u << 24;
constexpr float       baseScale = 0.01f;

asset::PolygonFlagSet unpackFlags(uint16_t lo, uint16_t hi) {
  asset::PolygonFlagSet f {};
  f.is_portal          = uint8_t(lo&3u);
  f.is_occluder        = uint8_t((lo>>2)&1u);
  f.is_sector          = uint8_t((lo>>3)&1u);
  f.should_relight     = uint8_t((lo>>4)&1u);
  f.is_outdoor         = uint8_t((lo>>5)&1u);
  f.is_ghost_occluder  = uint8_t((lo>>6)&1u);
  f.is_dynamically_lit = uint8_t((lo>>7)&1u);
  f.is_lod             = uint8_t((lo>>8)&1u);
  f.normal_axis        = uint8_t((lo>>9)&3u);
  f.sector_index       = int16_t(hi);
  return f;
  }

uint32_t rgbaToLight(const uint8_t* c) {
  return (uint32_t(c[3])<<24) | (uint32_t(c[0])<<16) | (uint32_t(c[1])<<8) | uint32_t(c[2]);
  }

void checkPolygons(const asset::WorldMesh& mesh) {
  const auto& p = mesh.polygons;
  const size_t n = p.material_indices.size();
  if(p.vertex_indices.size()!=n*3 || p.feature_indices.size()!=n*3 ||
     p.lightmap_indices.size()!=n || p.flags.size()!=n)
    fail("polygon arrays disagree in length");
  for(size_t i=0; i<n; ++i) {
    if(p.material_indices[i]>=mesh.materials.size())
      fail("material index out of range");
    for(unsigned c=0; c<3; ++c) {
      if(p.vertex_indices[i*3+c]>=mesh.vertices.size())
        fail("vertex index out of range");
      if(p.feature_indices[i*3+c]>=mesh.features.size())
        fail("feature index out of range");
      }
    }
  }

// Vertex and feature identity across chunks: the source index carried in
// _VERTEX/_FEATURE plus the exact values, so an edit that moves one copy of
// a shared vertex splits it instead of moving the other chunk's copy.
struct VertexKey {
  int64_t  id;
  uint32_t x,y,z;
  bool operator<(const VertexKey& o) const { return std::tie(id,x,y,z)<std::tie(o.id,o.x,o.y,o.z); }
  };

struct FeatureKey {
  int64_t  id;
  uint32_t u,v,light,nx,ny,nz;
  bool operator<(const FeatureKey& o) const {
    return std::tie(id,u,v,light,nx,ny,nz)<std::tie(o.id,o.u,o.v,o.light,o.nx,o.ny,o.nz);
    }
  };

struct Corner {
  VertexKey         vertex;
  asset::Vec3      position;
  FeatureKey        feature;
  asset::VertexFeature value;
  };

struct Triangle {
  int64_t                 order;     // source triangle index, or -1 for edited geometry
  size_t                  material;  // index into the reader's material list
  std::array<Corner,3>    corners;
  int32_t                 lightmap;
  asset::PolygonFlagSet  flags;
  uint32_t                chunk;     // manifest index, retained through source-order stitching
  uint32_t                source;    // triangle ordinal in this chunk's GLB traversal
  };

struct ReadMaterial {
  int64_t          index; // source material index, or -1
  asset::Material material;
  };

class ChunkReader {
  public:
    std::vector<ReadMaterial> materials;
    std::vector<Triangle>     triangles;

    void read(const std::filesystem::path& path) {
      read(parseGlb(path));
      }

    void read(const ParsedGlb& glb) {
      triangleStart=triangles.size();
      const auto& d = *glb.data;
      std::vector<const cgltf_node*> pending;
      for(size_t i=0; i<d.scene->nodes_count; ++i)
        pending.push_back(d.scene->nodes[i]);
      while(!pending.empty()) {
        const auto* node = pending.back();
        pending.pop_back();
        if(node->mesh!=nullptr)
          readNode(d,*node);
        for(size_t i=0; i<node->children_count; ++i)
          pending.push_back(node->children[i]);
        }
      ++chunk;
      }

  private:
    size_t  chunk = 0;
    size_t  triangleStart = 0;
    std::map<int64_t,size_t>     byIndex;
    std::map<std::string,size_t> byRecord;

    size_t material(const cgltf_data& d, const cgltf_material* m) {
      if(m==nullptr)
        fail("primitive without material");
      const auto extras = parseExtras(d,m->extras);
      if(extras==nullptr)
        fail(std::string("material ") + (m->name ? m->name : "?") + " has no extras.gothic");
      const auto& g = (*extras)["gothic"];
      auto rec = materialFromJson(g);
      if(g.HasMember("index")) {
        const auto index = jsonToInt(g["index"],"index");
        auto found = byIndex.find(index);
        if(found!=byIndex.end()) {
          if(!sameMaterial(materials[found->second].material,rec))
            fail("material index " + std::to_string(index) + " differs between chunks");
          return found->second;
          }
        materials.push_back({index,std::move(rec)});
        byIndex.emplace(index,materials.size()-1);
        return materials.size()-1;
        }
      const auto key = materialJson(rec,0);
      auto found = byRecord.find(key);
      if(found!=byRecord.end())
        return found->second;
      materials.push_back({-1,std::move(rec)});
      byRecord.emplace(key,materials.size()-1);
      return materials.size()-1;
      }

    void readNode(const cgltf_data& d, const cgltf_node& node) {
      float m[16];
      cgltf_node_transform_world(&node,m);
      // The converter writes centimetres under a 0.01 node scale: read them
      // without arithmetic so the round trip is exact. Anything else (an edit
      // exported from Blender) goes through the full transform.
      const bool raw = m[0]==baseScale && m[5]==baseScale && m[10]==baseScale && m[15]==1.f &&
                       m[1]==0 && m[2]==0 && m[3]==0 && m[4]==0 && m[6]==0 && m[7]==0 &&
                       m[8]==0 && m[9]==0 && m[11]==0 && m[12]==0 && m[13]==0 && m[14]==0;
      double cof[9];
      const double a=m[0], b=m[4], c=m[8], dd=m[1], e=m[5], f=m[9], g=m[2], h=m[6], k=m[10];
      cof[0]=e*k-f*h; cof[1]=f*g-dd*k; cof[2]=dd*h-e*g;
      cof[3]=c*h-b*k; cof[4]=a*k-c*g;  cof[5]=b*g-a*h;
      cof[6]=b*f-c*e; cof[7]=c*dd-a*f; cof[8]=a*e-b*dd;
      const double det = a*cof[0]+b*cof[1]+c*cof[2];
      if(!std::isfinite(det) || det==0)
        fail("singular node transform");

      const auto& mesh = *node.mesh;
      for(size_t pi=0; pi<mesh.primitives_count; ++pi) {
        const auto& p = mesh.primitives[pi];
        if(p.type!=cgltf_primitive_type_triangles)
          fail("only triangle primitives are supported");
        const auto* pos = findAttribute(p,cgltf_attribute_type_position);
        const auto* nrm = findAttribute(p,cgltf_attribute_type_normal);
        if(pos==nullptr || nrm==nullptr)
          fail("POSITION and NORMAL are required");
        const auto* uv    = findAttribute(p,cgltf_attribute_type_texcoord);
        const auto* col   = findAttribute(p,cgltf_attribute_type_color);
        const auto* vid   = findAttribute(p,cgltf_attribute_type_custom,"_VERTEX");
        const auto* fid   = findAttribute(p,cgltf_attribute_type_custom,"_FEATURE");
        const size_t count = p.indices!=nullptr ? p.indices->count : pos->count;
        if(count%3!=0)
          fail("triangle index count is not a multiple of 3");
        const size_t tris = count/3;
        const size_t mat  = material(d,p.material);
        const auto extras = parseExtras(d,p.extras);
        const auto* order = extrasAccessor(d,extras.get(),"order",tris);
        const auto* flags = extrasAccessor(d,extras.get(),"flags",tris);
        const auto* light = extrasAccessor(d,extras.get(),"lightmap",tris);

        auto corner = [&](size_t i) {
          Corner r {};
          float v[3], n[3], t[2] = {0,0};
          if(!cgltf_accessor_read_float(pos,i,v,3) || !cgltf_accessor_read_float(nrm,i,n,3))
            fail("cannot read POSITION or NORMAL");
          if(uv!=nullptr && !cgltf_accessor_read_float(uv,i,t,2))
            fail("cannot read TEXCOORD_0");
          if(raw) {
            r.position = {-v[0],v[1],v[2]};
            r.value.normal = {-n[0],n[1],n[2]};
            } else {
            for(unsigned ax=0; ax<3; ++ax) {
              const double w = double(m[ax])*v[0] + double(m[ax+4])*v[1] + double(m[ax+8])*v[2] + m[ax+12];
              r.position[ax] = float(w * (ax==0 ? -100.0 : 100.0));
              }
            double tn[3];
            for(unsigned ax=0; ax<3; ++ax)
              tn[ax] = (cof[ax*3]*n[0] + cof[ax*3+1]*n[1] + cof[ax*3+2]*n[2])/det;
            // Not std::hypot: the standard libraries round it differently, and .wcb files must match across compilers.
            const double len = std::sqrt(tn[0]*tn[0]+tn[1]*tn[1]+tn[2]*tn[2]);
            if(!std::isfinite(len) || len==0)
              fail("NORMAL must be finite and non-zero");
            r.value.normal = {float(-tn[0]/len),float(tn[1]/len),float(tn[2]/len)};
            }
          r.value.texture = {t[0],t[1]};
          r.value.light = 0xFFFFFFFFu;
          if(col!=nullptr) {
            if(col->component_type==cgltf_component_type_r_8u && col->type==cgltf_type_vec4 && col->normalized) {
              uint8_t rgba[4];
              cgltf_uint u[4];
              if(!cgltf_accessor_read_uint(col,i,u,4))
                fail("cannot read COLOR_0");
              for(unsigned ch=0; ch<4; ++ch)
                rgba[ch] = uint8_t(u[ch]);
              r.value.light = rgbaToLight(rgba);
              } else {
              float cf[4] = {1,1,1,1};
              const size_t comps = col->type==cgltf_type_vec3 ? 3 : 4;
              if(!cgltf_accessor_read_float(col,i,cf,comps))
                fail("cannot read COLOR_0");
              uint8_t rgba[4];
              for(unsigned ch=0; ch<4; ++ch)
                rgba[ch] = uint8_t(std::lround(std::clamp(double(cf[ch]),0.0,1.0)*255.0));
              r.value.light = rgbaToLight(rgba);
              }
            }
          auto sourceId = [&](const cgltf_accessor* a) -> int64_t {
            if(a==nullptr)
              return -1;
            float id;
            if(!cgltf_accessor_read_float(a,i,&id,1) || !std::isfinite(id) || id>=float(exactIndexLimit) || id!=std::floor(id))
              fail("invalid _VERTEX/_FEATURE value");
            // A negative id marks geometry an edit added (Blender scripts write -1).
            if(id<0)
              return -1;
            return int64_t(id);
            };
          // Edited geometry has no source id (-1): it never merges with a source
          // vertex, and copies the exporter split by normal or UV merge again
          // by their exact values.
          r.vertex  = {sourceId(vid),bits(r.position.x),bits(r.position.y),bits(r.position.z)};
          r.feature = {sourceId(fid),bits(r.value.texture.x),bits(r.value.texture.y),r.value.light,
                       bits(r.value.normal.x),bits(r.value.normal.y),bits(r.value.normal.z)};
          return r;
          };

        for(size_t t=0; t<tris; ++t) {
          Triangle tri {};
          tri.material = mat;
          tri.order    = -1;
          tri.lightmap = -1;
          for(unsigned c=0; c<3; ++c) {
            const size_t i = p.indices!=nullptr ? cgltf_accessor_read_index(p.indices,t*3+c) : t*3+c;
            if(i>=pos->count)
              fail("triangle index outside POSITION");
            tri.corners[c] = corner(i);
            }
          if(!raw && det<0)
            std::swap(tri.corners[1],tri.corners[2]);
          if(order!=nullptr) {
            float o;
            if(!cgltf_accessor_read_float(order,t,&o,1) || !(o>=0) || o>=float(exactIndexLimit) || o!=std::floor(o))
              fail("invalid order value");
            tri.order = int64_t(o);
            }
          if(flags!=nullptr) {
            cgltf_uint f[2];
            if(!cgltf_accessor_read_uint(flags,t,f,2))
              fail("cannot read flags");
            tri.flags = unpackFlags(uint16_t(f[0]),uint16_t(f[1]));
            }
          if(light!=nullptr) {
            float l;
            if(!cgltf_accessor_read_float(light,t,&l,1) || l!=std::floor(l))
              fail("invalid lightmap value");
            tri.lightmap = int32_t(l);
            }
          tri.chunk=uint32_t(chunk);
          tri.source=uint32_t(triangles.size()-triangleStart);
          triangles.push_back(tri);
          }
        }
      }
  };

}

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

struct ChunkMeshSource::Impl {
  std::vector<WorldChunkFile> files;
  std::vector<asset::Material> materials;
  std::map<int64_t,uint32_t> materialIds;
  std::map<std::string,uint32_t> addedMaterials;
  // Only added/split keys need storage; unchanged source keys keep their ID.
  // Keep immutable keys contiguous instead of retaining reader tree nodes.
  std::vector<std::pair<VertexKey,uint32_t>> vertices;
  std::vector<std::pair<FeatureKey,uint32_t>> features;
  size_t vertexCount = 0;
  size_t featureCount = 0;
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
                                           impl->addedMaterials.at(materialJson(material.material,0)));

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

asset::WorldMesh canonicalWorldMesh(const asset::WorldMesh& mesh) {
  checkPolygons(mesh);
  asset::WorldMesh out;
  out.materials = mesh.materials;
  out.vertices  = mesh.vertices;
  out.features  = mesh.features;
  out.polygons  = mesh.polygons;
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
    auto path = dir/chunk;
    if(!overrideDir.empty() && std::filesystem::exists(overrideDir/chunk))
      path = overrideDir/chunk;
    if(source!=nullptr)
      source->files.push_back({path,std::filesystem::file_size(path),std::filesystem::last_write_time(path)});
    reader.read(path);
    if(source!=nullptr)
      source->files.back().verify();
    }
  if(trace!=nullptr)
    trace->parsed=WorldChunkTrace::Clock::now();

  // Source triangles in source order, then edited ones in chunk order.
  std::vector<size_t> ordered, edited;
  std::set<int64_t> seen;
  for(size_t i=0; i<reader.triangles.size(); ++i) {
    const auto o = reader.triangles[i].order;
    if(o<0) {
      edited.push_back(i);
      continue;
      }
    if(!seen.insert(o).second)
      fail("triangle order " + std::to_string(o) + " appears twice");
    ordered.push_back(i);
    }
  std::stable_sort(ordered.begin(),ordered.end(),[&](size_t a, size_t b) {
    return reader.triangles[a].order<reader.triangles[b].order;
    });
  ordered.insert(ordered.end(),edited.begin(),edited.end());
  if(trace!=nullptr)
    trace->ordered=WorldChunkTrace::Clock::now();

  asset::WorldMesh out;
  out.materials = manifest.materials;
  out.vertices.resize(manifest.vertices);
  out.features.resize(manifest.features);
  std::vector<char> vertexSet(out.vertices.size(),0), featureSet(out.features.size(),0);

  // Vertices and features no triangle uses come from unreferenced.bin.
  readWorldUnreferenced(dir,out.vertices,out.features,vertexSet,featureSet);

  // A source material comes back at its index when the chunk still carries
  // the same record; a changed or new one is appended.
  std::vector<uint32_t> matMap(reader.materials.size());
  std::map<std::string,uint32_t> added;
  for(size_t i=0; i<reader.materials.size(); ++i) {
    const auto& rm = reader.materials[i];
    if(rm.index>=0 && size_t(rm.index)<out.materials.size() && sameMaterial(out.materials[size_t(rm.index)],rm.material)) {
      matMap[i] = uint32_t(rm.index);
      continue;
      }
    const auto key = materialJson(rm.material,0);
    auto [it,inserted] = added.emplace(key,uint32_t(out.materials.size()));
    if(inserted)
      out.materials.push_back(manifest.withLandscapeHints(rm.material));
    matMap[i] = it->second;
    }
  if(source!=nullptr) {
    source->materials=out.materials;
    for(size_t i=0;i<reader.materials.size();++i) {
      const auto& material=reader.materials[i];
      if(material.index>=0)
        source->materialIds.emplace(material.index,matMap[i]);
      else
        source->addedMaterials.emplace(materialJson(material.material,0),matMap[i]);
      }
    }

  std::map<VertexKey,uint32_t>  newVertices;
  std::map<FeatureKey,uint32_t> newFeatures;
  auto vertexIndex = [&](const Corner& c) {
    const auto id = c.vertex.id;
    if(id>=0 && size_t(id)<out.vertices.size()) {
      auto& v = out.vertices[size_t(id)];
      if(!vertexSet[size_t(id)]) {
        v = c.position;
        vertexSet[size_t(id)] = 1;
        return uint32_t(id);
        }
      if(bits(v.x)==c.vertex.x && bits(v.y)==c.vertex.y && bits(v.z)==c.vertex.z)
        return uint32_t(id);
      }
    auto [it,inserted] = newVertices.emplace(c.vertex,uint32_t(out.vertices.size()));
    if(inserted)
      out.vertices.push_back(c.position);
    return it->second;
    };
  auto featureIndex = [&](const Corner& c) {
    const auto id = c.feature.id;
    if(id>=0 && size_t(id)<out.features.size()) {
      auto& f = out.features[size_t(id)];
      if(!featureSet[size_t(id)]) {
        f = c.value;
        featureSet[size_t(id)] = 1;
        return uint32_t(id);
        }
      if(bits(f.texture.x)==c.feature.u && bits(f.texture.y)==c.feature.v && f.light==c.feature.light &&
         bits(f.normal.x)==c.feature.nx && bits(f.normal.y)==c.feature.ny && bits(f.normal.z)==c.feature.nz)
        return uint32_t(id);
      }
    auto [it,inserted] = newFeatures.emplace(c.feature,uint32_t(out.features.size()));
    if(inserted)
      out.features.push_back(c.value);
    return it->second;
    };

  auto& q = out.polygons;
  q.material_indices.reserve(ordered.size());
  q.lightmap_indices.reserve(ordered.size());
  q.flags.reserve(ordered.size());
  q.vertex_indices.reserve(ordered.size()*3);
  q.feature_indices.reserve(ordered.size()*3);
  if(chunks!=nullptr) {
    table.triangleChunks.reserve(ordered.size());
    table.triangleSources.reserve(ordered.size());
    }
  for(const auto t:ordered) {
    const auto& tri = reader.triangles[t];
    q.material_indices.push_back(matMap[tri.material]);
    q.lightmap_indices.push_back(tri.lightmap);
    q.flags.push_back(tri.flags);
    for(const auto& c:tri.corners) {
      q.vertex_indices.push_back(vertexIndex(c));
      q.feature_indices.push_back(featureIndex(c));
      }
    if(chunks!=nullptr) {
      table.triangleChunks.push_back(tri.chunk);
      table.triangleSources.push_back(tri.source);
      auto& entry=table.entries[tri.chunk];
      if(entry.triangleCount==0)
        entry.min=entry.max=tri.corners.front().position;
      for(const auto& c:tri.corners) {
        for(unsigned axis=0;axis<3;++axis) {
          entry.min[axis]=std::min(entry.min[axis],c.position[axis]);
          entry.max[axis]=std::max(entry.max[axis],c.position[axis]);
          }
        }
      ++entry.triangleCount;
      }
    }
  if(chunks!=nullptr) {
    source->vertices.assign(newVertices.begin(),newVertices.end());
    source->features.assign(newFeatures.begin(),newFeatures.end());
    source->vertexCount=out.vertices.size();
    source->featureCount=out.features.size();
    if(cookedCells)
      source->cooked.load(dir,overrideDir,manifest,source->files,out);
    table.source=std::shared_ptr<const ChunkMeshSource>(new ChunkMeshSource(std::move(source)));
    *chunks=std::move(table);
    }
  if(trace!=nullptr) {
    trace->stitched=WorldChunkTrace::Clock::now();
    trace->orders.clear();
    trace->corners.clear();
    for(const auto t:ordered) {
      trace->orders.push_back(reader.triangles[t].order);
      for(const auto& c:reader.triangles[t].corners)
        trace->corners.emplace_back(uint32_t(c.vertex.id),uint32_t(c.feature.id));
      }
    }
  return out;
  }
