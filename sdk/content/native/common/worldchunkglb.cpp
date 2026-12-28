#include "worldchunkglb.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>
#include <stdexcept>

namespace WorldGlb {
using namespace gothicglb;

[[noreturn]] void fail(const std::string& reason) {
  throw std::runtime_error("world chunks: " + reason);
  }

std::filesystem::path chunkPath(const std::filesystem::path& dir, const std::filesystem::path& overrideDir,
                                const std::string& chunk) {
  if(!overrideDir.empty() && std::filesystem::exists(overrideDir/chunk))
    return overrideDir/chunk;
  return dir/chunk;
  }

namespace {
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

}

void ChunkReader::read(const ParsedGlb& glb) {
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

size_t ChunkReader::material(const cgltf_data& d, const cgltf_material* m) {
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

void ChunkReader::readNode(const cgltf_data& d, const cgltf_node& node) {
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

asset::WorldMesh ChunkReader::stitch(const std::filesystem::path& dir, const WorldCellManifest& manifest,
                                     ChunkTable& table, SourceIds* source, WorldChunkTrace* trace) const {
  if(trace!=nullptr)
    trace->parsed=WorldChunkTrace::Clock::now();

  // Source triangles in source order, then edited ones in chunk order.
  std::vector<size_t> ordered, edited;
  std::set<int64_t> seen;
  for(size_t i=0; i<triangles.size(); ++i) {
    const auto o = triangles[i].order;
    if(o<0) {
      edited.push_back(i);
      continue;
      }
    if(!seen.insert(o).second)
      fail("triangle order " + std::to_string(o) + " appears twice");
    ordered.push_back(i);
    }
  std::stable_sort(ordered.begin(),ordered.end(),[&](size_t a, size_t b) {
    return triangles[a].order<triangles[b].order;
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
  std::vector<uint32_t> matMap(materials.size());
  std::map<std::string,uint32_t> added;
  for(size_t i=0; i<materials.size(); ++i) {
    const auto& rm = materials[i];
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
    for(size_t i=0;i<materials.size();++i) {
      const auto& material=materials[i];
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
  if(source!=nullptr) {
    table.triangleChunks.reserve(ordered.size());
    table.triangleSources.reserve(ordered.size());
    }
  for(const auto t:ordered) {
    const auto& tri = triangles[t];
    q.material_indices.push_back(matMap[tri.material]);
    q.lightmap_indices.push_back(tri.lightmap);
    q.flags.push_back(tri.flags);
    for(const auto& c:tri.corners) {
      q.vertex_indices.push_back(vertexIndex(c));
      q.feature_indices.push_back(featureIndex(c));
      }
    if(source!=nullptr) {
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
  if(source!=nullptr) {
    source->vertices.assign(newVertices.begin(),newVertices.end());
    source->features.assign(newFeatures.begin(),newFeatures.end());
    source->vertexCount=out.vertices.size();
    source->featureCount=out.features.size();
    }
  if(trace!=nullptr) {
    trace->stitched=WorldChunkTrace::Clock::now();
    trace->orders.clear();
    trace->corners.clear();
    for(const auto t:ordered) {
      trace->orders.push_back(triangles[t].order);
      for(const auto& c:triangles[t].corners)
        trace->corners.emplace_back(uint32_t(c.vertex.id),uint32_t(c.feature.id));
      }
    }
  return out;
  }

} // namespace WorldGlb

asset::WorldMesh readWorldChunkMesh(const std::filesystem::path& dir, const std::filesystem::path& overrideDir) {
  const auto manifest=readWorldChunkManifest(dir);
  WorldGlb::ChunkReader reader;
  for(const auto& chunk:manifest.chunks)
    reader.read(WorldGlb::chunkPath(dir,overrideDir,chunk));
  ChunkTable table;
  return reader.stitch(dir,manifest,table,nullptr,nullptr);
  }

asset::WorldMesh canonicalWorldMesh(const asset::WorldMesh& mesh) {
  WorldGlb::checkPolygons(mesh);
  asset::WorldMesh out;
  out.materials = mesh.materials;
  out.vertices  = mesh.vertices;
  out.features  = mesh.features;
  out.polygons  = mesh.polygons;
  return out;
  }
