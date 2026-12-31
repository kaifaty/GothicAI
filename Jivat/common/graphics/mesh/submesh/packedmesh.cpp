#include "packedmesh.h"
#include "resources.h"
#include "loadprobe.h"

#include <Tempest/Application>
#include <Tempest/Log>
#include <array>
#include <bit>
#include <cassert>
#include <fstream>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <stdexcept>

#include "game/compatibility/phoenix.h"
#include "graphics/mesh/clusterlod.h"
#ifndef RT_PROXY_BLAS_NO_SETTINGS
#define RT_PROXY_BLAS_NO_SETTINGS
#endif
#include "graphics/rtproxyblas.h"
#include "worldchunkbinary.h"
#include "worldchunksruntime.h"

using namespace Tempest;

static uint64_t mkUInt64(uint32_t a, uint32_t b) {
  return (uint64_t(a)<<32) | uint64_t(b);
  };

// A unit vector as octahedral snorm16x2, x in the low half; the shader decodes it with octNormal (vertex_process.glsl)
static uint32_t packOctNormal(float x, float y, float z) {
  const float s = std::abs(x)+std::abs(y)+std::abs(z);
  if(s<=0.f)
    return 0;
  x /= s; y /= s; z /= s;
  if(z<0.f) {
    const float ox = (1.f-std::abs(y))*(x>=0.f ? 1.f : -1.f);
    const float oy = (1.f-std::abs(x))*(y>=0.f ? 1.f : -1.f);
    x = ox; y = oy;
    }
  auto q = [](float v) {
    return uint32_t(uint16_t(int16_t(std::lround(std::clamp(v,-1.f,1.f)*32767.f))));
    };
  return q(x) | (q(y)<<16);
  }

static bool isVisuallySame(const asset::Material& a, const asset::Material& b) {
  return
          // a.name                         == b.name && // mat name
    a.group                        == b.group &&
    a.color                        == b.color &&
    a.smooth_angle                 == b.smooth_angle &&
    a.texture                      == b.texture &&
    a.texture_scale                == b.texture_scale &&
    a.texture_anim_fps             == b.texture_anim_fps &&
    a.texture_anim_map_mode        == b.texture_anim_map_mode &&
    a.texture_anim_map_dir         == b.texture_anim_map_dir &&
    // a.disable_collision            == b.disable_collision &&
    // a.disable_lightmap             == b.disable_lightmap &&
    // a.dont_collapse                == b.dont_collapse &&
    a.detail_object                == b.detail_object &&
    a.detail_object_scale          == b.detail_object_scale &&
    a.force_occluder               == b.force_occluder &&
    a.environment_mapping          == b.environment_mapping &&
    a.environment_mapping_strength == b.environment_mapping_strength &&
    a.wave_mode                    == b.wave_mode &&
    a.wave_speed                   == b.wave_speed &&
    a.wave_max_amplitude           == b.wave_max_amplitude &&
    a.wave_grid_size               == b.wave_grid_size &&
    a.ignore_sun                   == b.ignore_sun &&
    // a.alpha_func                   == b.alpha_func &&
    a.default_mapping              == b.default_mapping;
  }

struct PackedMesh::PrimitiveHeap {
  using value_type = std::pair<uint64_t,uint32_t>;
  using iterator   = std::vector<value_type>::iterator;

  std::vector<std::pair<uint64_t,uint32_t>>  data;

  void   reserve(size_t n) { data.reserve(n*3); }

  void   clear() { data.clear();        }
  size_t size()  { return data.size();  }
  bool   empty() { return data.empty(); }

  void   push_back(const value_type& v) { data.push_back(v); }

  void   sort() {
    std::sort(data.begin(), data.end(), [](const value_type& l, const value_type& r){
      return l.first<r.first;
      });
    }

  iterator begin() { return data.begin(); }
  iterator end()   { return data.end();   }

  iterator erase(iterator& i) {
    return data.erase(i);
    }

  std::pair<iterator,iterator> equal_range(uint64_t v) {
    auto l = std::lower_bound(data.begin(), data.end(), v, [](const value_type& x, uint64_t v){
      return x.first<v;
      });
    auto r = l; ++r;
    while(r!=data.end()) {
      if(r->first>v)
        break;
      ++r;
      }
    return std::make_pair(l,r);
    }
  };

void PackedMesh::Meshlet::flush(std::vector<Vertex>& vertices,
                                std::vector<uint32_t>& indices,
                                std::vector<uint8_t>& indices8,
                                std::vector<Cluster>& instances,
                                const asset::WorldMesh& mesh) {
  if(indSz==0)
    return;

  if(!validate())
    return;

  instances.push_back(bounds);

  auto& vbo = mesh.vertices;  // xyz
  auto& uv  = mesh.features;  // uv, normal

  size_t vboSz = vertices.size();
  vertices.resize(vboSz + MaxVert);
  for(size_t i=0; i<vertSz; ++i) {
    Vertex vx = {};
    auto& v     = uv [vert[i].second];

    vx.pos[0]  = vbo[vert[i].first].x;
    vx.pos[1]  = vbo[vert[i].first].y;
    vx.pos[2]  = vbo[vert[i].first].z;
    vx.norm[0] = v.normal.x;
    vx.norm[1] = v.normal.y;
    vx.norm[2] = v.normal.z;
    vx.uv[0]   = v.texture.x;
    vx.uv[1]   = v.texture.y;
    vx.color   = 0xFFFFFFFF;
    vertices[vboSz+i] = vx;
    }
  for(size_t i=vertSz; i<MaxVert; ++i) {
    Vertex vx = {};
    vertices[vboSz+i] = vx;
    }

  size_t iboSz  = indices.size();
  indices.resize(iboSz + MaxInd);
  for(size_t i=0; i<indSz; ++i) {
    indices[iboSz+i] = uint32_t(vboSz)+indexes[i];
    }
  for(size_t i=indSz; i<MaxInd; ++i) {
    // padd with degenerated triangles
    indices[iboSz+i] = uint32_t(vboSz+indSz/3);
    }

  {
    size_t iboSz8 = indices8.size();
    indices8.resize(iboSz8 + MaxPrim*4);
    for(size_t i=0; i<indSz; i+=3) {
      size_t at = iboSz8 + (i/3)*4;
      indices8[at+0] = indexes[i+0];
      indices8[at+1] = indexes[i+1];
      indices8[at+2] = indexes[i+2];
      indices8[at+3] = 0;
      }
    if(indSz+1<MaxInd) {
      size_t at = iboSz8 + MaxPrim*4 - 4;
      indices8[at+0] = indexes[0];
      indices8[at+1] = indexes[0];
      indices8[at+2] = indSz/3;
      indices8[at+3] = vertSz;
      }
    }
  }

void PackedMesh::Meshlet::flush(std::vector<Vertex>& vertices, std::vector<VertexA>& verticesA,
                                std::vector<uint32_t>& indices, std::vector<uint8_t>& indices8,
                                std::vector<uint32_t>* verticesId,
                                const std::vector<asset::Vec3>& vboList,
                                const std::vector<asset::MeshWedge>& wedgeList,
                                const std::vector<SkeletalData>* skeletal,
                                const std::vector<SkinRest>* rest, float soleY) {
  if(indSz==0)
    return;

  auto& vbo = vboList;    // xyz
  auto& uv  = wedgeList;  // uv, normal

  size_t vboSz  = 0;
  size_t iboSz  = indices.size();

  if(skeletal==nullptr) {
    vboSz = vertices.size();
    vertices.resize(vboSz+MaxVert);
    } else {
    vboSz = verticesA.size();
    verticesA.resize(vboSz+MaxVert);
    }

  indices.resize(iboSz + MaxInd);

  if(verticesId!=nullptr) {
    verticesId->resize(vboSz+MaxVert,UINT32_MAX);
    for(size_t i=0; i<vertSz; ++i)
      (*verticesId)[vboSz+i] = vert[i].first;
    }

  if(skeletal==nullptr) {
    for(size_t i=0; i<vertSz; ++i) {
      Vertex vx = {};
      auto& v     = uv [vert[i].second];
      vx.pos[0]   = vbo[vert[i].first].x;
      vx.pos[1]   = vbo[vert[i].first].y;
      vx.pos[2]   = vbo[vert[i].first].z;
      vx.norm[0] = v.normal.x;
      vx.norm[1] = v.normal.y;
      vx.norm[2] = v.normal.z;
      vx.uv[0]   = v.texture.x;
      vx.uv[1]   = v.texture.y;
      vx.color    = v.color;
      vertices[vboSz+i]   = vx;
      }
    for(size_t i=vertSz; i<MaxVert; ++i) {
      Vertex vx = {};
      vertices[vboSz+i] = vx;
      }
    } else {
    auto& sk = *skeletal;
    for(size_t i=0; i<vertSz; ++i) {
      VertexA vx = {};
      auto& v    = uv [vert[i].second];
      vx.norm[0] = v.normal.x;
      vx.norm[1] = v.normal.y;
      vx.norm[2] = v.normal.z;
      vx.uv[0]   = v.texture.x;
      vx.uv[1]   = v.texture.y;
      vx.color   = 0xFFFFFFFF;
      for(int r=0; r<4; ++r) {
        vx.pos    [r][0] = sk[vert[i].first].localPositions[r].x;
        vx.pos    [r][1] = sk[vert[i].first].localPositions[r].y;
        vx.pos    [r][2] = sk[vert[i].first].localPositions[r].z;
        vx.boneId [r]    = sk[vert[i].first].boneIndices[r];
        vx.weights[r]    = sk[vert[i].first].weights[r];
        }
      // the bones turn the normal like the position: store it in each bone's rest frame, n_r = R_r^T n
      bool posed = rest!=nullptr;
      for(int r=0; r<4 && posed; ++r)
        if(vx.weights[r]>0.f && (vx.boneId[r]>=rest->size() || !(*rest)[vx.boneId[r]].valid))
          posed = false;
      if(posed) {
        for(int r=0; r<4; ++r) {
          if(vx.weights[r]<=0.f)
            continue;
          auto& R = (*rest)[vx.boneId[r]].rot;
          const float n[3] = {v.normal.x, v.normal.y, v.normal.z};
          float l[3];
          for(int c=0; c<3; ++c)
            l[c] = R[0][c]*n[0] + R[1][c]*n[1] + R[2][c]*n[2];
          vx.normalLocal[r] = packOctNormal(l[0],l[1],l[2]);
          }
        vx.color = uint32_t(std::lround(std::clamp((vbo[vert[i].first].y-soleY)*100.f,0.f,65535.f)));
        }
      verticesA[vboSz+i]  = vx;
      }
    for(size_t i=vertSz; i<MaxVert; ++i) {
      VertexA vx = {};
      verticesA[vboSz+i] = vx;
      }
    }

  for(size_t i=0; i<indSz; ++i) {
    indices[iboSz+i] = uint32_t(vboSz)+indexes[i];
    }
  for(size_t i=indSz; i<MaxInd; ++i) {
    // padd with degenerated triangles
    indices[iboSz+i] = uint32_t(vboSz+indSz/3);
    }

  {
    size_t iboSz8 = indices8.size();
    indices8.resize(iboSz8 + MaxPrim*4);
    for(size_t i=0; i<indSz; i+=3) {
      size_t at = iboSz8 + (i/3)*4;
      indices8[at+0] = indexes[i+0];
      indices8[at+1] = indexes[i+1];
      indices8[at+2] = indexes[i+2];
      indices8[at+3] = 0;
      }
    if(indSz+1<MaxInd) {
      size_t at = iboSz8 + MaxPrim*4 - 4;
      indices8[at+0] = indexes[0];
      indices8[at+1] = indexes[0];
      indices8[at+2] = indSz/3;
      indices8[at+3] = vertSz;
      }
    }
  }

bool PackedMesh::Meshlet::validate() const {
  return true;
  /*
  // debug code
  for(int i=0; i<indSz; ++i) {
    for(int r=i+1; r<indSz; ++r) {
      if(indexes[i]==indexes[r])
        return true;
      }
    }
  return false;
  */
  }

bool PackedMesh::Meshlet::insert(const Vert& a, const Vert& b, const Vert& c) {
  if(indSz+3>MaxInd)
    return false;

  uint8_t ea = MaxVert, eb = MaxVert, ec = MaxVert;
  for(uint8_t i=0; i<vertSz; ++i) {
    if(vert[i]==a)
      ea = i;
    if(vert[i]==b)
      eb = i;
    if(vert[i]==c)
      ec = i;
    }

  uint8_t vSz = vertSz;
  if(ea==MaxVert) {
    ea = vSz;
    ++vSz;
    }
  if(eb==MaxVert) {
    eb = vSz;
    ++vSz;
    }
  if(ec==MaxVert) {
    ec = vSz;
    ++vSz;
    }

  if(vSz>MaxVert)
    return false;

  if(vSz==vertSz) {
    for(size_t i=0; i<indSz; i+=3) {
      if(indexes[i+0]==ea && indexes[i+1]==eb && indexes[i+2]==ec) {
        // duplicant?
        return true;
        }
      }
    }

  indexes[indSz+0] = ea;
  indexes[indSz+1] = eb;
  indexes[indSz+2] = ec;
  indSz            = uint8_t(indSz+3u);

  vert[ea] = a;
  vert[eb] = b;
  vert[ec] = c;
  vertSz   = vSz;

  return true;
  }

void PackedMesh::Meshlet::clear() {
  vertSz = 0;
  indSz  = 0;
  }

void PackedMesh::Meshlet::updateBounds(const asset::WorldMesh& mesh) {
  updateBounds(mesh.vertices);
  }

void PackedMesh::Meshlet::updateBounds(const asset::StaticMesh& mesh) {
  updateBounds(mesh.positions);
  }

void PackedMesh::Meshlet::updateBounds(const std::vector<asset::Vec3>& vbo) {
  float dim = 0;
  for(size_t i=0; i<vertSz; ++i)
    for(size_t r=i+1; r<vertSz; ++r) {
      auto a = vbo[vert[i].first];
      auto b = vbo[vert[r].first];
      a.x -= b.x;
      a.y -= b.y;
      a.z -= b.z;
      float d = a.x*a.x + a.y*a.y + a.z*a.z;
      if(dim<d) {
        bounds.pos = Vec3(b.x,b.y,b.z)+Vec3(a.x,a.y,a.z)*0.5f;
        dim = d;
        }
      }
  bounds.r = 0;
  for(size_t i=0; i<vertSz; ++i) {
    auto a = vbo[vert[i].first];
    a.x -= bounds.pos.x;
    a.y -= bounds.pos.y;
    a.z -= bounds.pos.z;
    float d = (a.x*a.x + a.y*a.y + a.z*a.z);
    if(bounds.r<d)
      bounds.r = d;
    }
  bounds.r = std::sqrt(bounds.r);
  }

bool PackedMesh::Meshlet::canMerge(const Meshlet& other) const {
  if(vertSz+other.vertSz>MaxVert)
    return false;
  if(indSz+other.indSz>MaxInd)
    return false;
  return true;
  }

bool PackedMesh::Meshlet::hasIntersection(const Meshlet& other) const {
  return (bounds.pos-other.bounds.pos).quadLength() < std::pow(bounds.r+other.bounds.r,2.f);
  }

float PackedMesh::Meshlet::qDistance(const Meshlet& other) const {
  return (bounds.pos-other.bounds.pos).quadLength();
  }

void PackedMesh::Meshlet::merge(const Meshlet& other) {
  for(uint8_t i=0; i<other.indSz; ++i) {
    uint8_t index  = uint8_t(vertSz+other.indexes[i]);
    indexes[indSz] = index;
    vert[index]    = other.vert[other.indexes[i]];
    ++indSz;
    }
  vertSz = uint8_t(vertSz+other.vertSz);
  }


PackedMesh::PackedMesh(const asset::WorldMesh& mesh, PkgType type) {
  if(type==PK_VisualLnd) {
    // dbgMesh(mesh);
    }

  if(type==PK_VisualLnd || type==PK_Visual) {
    packMeshletsLnd(mesh);
    computeBbox();
    return;
    }

  if(type==PK_Physic) {
    packPhysics(mesh,type);
    return;
    }
  }

PackedMesh::PackedMesh(const asset::WorldMesh& mesh, std::span<const uint32_t> triangles,
                       std::span<const uint32_t> materialMap,
                       std::span<const uint32_t> vertexIds, std::span<const uint32_t> featureIds) {
  const auto materials=materialMap.empty() ? landscapeMaterialMap(mesh) : std::vector<uint32_t>();
  packMeshletsLnd(mesh,triangles,materialMap.empty() ? std::span<const uint32_t>(materials) : materialMap,vertexIds,featureIds);
  computeBbox();
  // A chunk package: one texture owner per material, measured here on the packing thread.
  measureTexels();
  }

namespace {

// The hierarchy can merge two local position/feature pairs with identical values.
using CornerKey = std::array<uint32_t,9>;
using TriangleKey = std::pair<uint32_t,std::array<CornerKey,3>>;

CornerKey cornerKey(const CookedChunk& chunk, uint32_t position, uint32_t feature) {
  const auto& p = chunk.positions()[position];
  const auto& f = chunk.features()[feature];
  std::array<float,8> values = {p.x,p.y,p.z,f.nx,f.ny,f.nz,f.u,f.v};
  CornerKey key;
  for(size_t i=0; i<values.size(); ++i)
    key[i] = std::bit_cast<uint32_t>(values[i]);
  key.back() = f.light;
  return key;
  }

TriangleKey triangleKey(uint32_t material, std::array<CornerKey,3> corners) {
  // A cyclic rotation has the same assembled triangle, including winding.
  const std::array<CornerKey,3> next = {corners[1],corners[2],corners[0]};
  const std::array<CornerKey,3> last = {corners[2],corners[0],corners[1]};
  return {material,std::min({corners,next,last})};
  }

}

PackedMesh::PackedMesh(const WorldChunkMesh& source, std::span<const uint32_t> materialMap) {
  static_assert(MaxVert==ClusterLod::MaxVertices && MaxPrim==ClusterLod::MaxTriangles);
  const auto& chunk = *source.clusterHierarchy;
  const auto hierarchy = chunk.hierarchy();
  const auto ref = [&](const auto& cluster, uint8_t index) -> const wcb::VertexRef& {
    return hierarchy.vertices[hierarchy.vertexIndices[cluster.vertexOffset+index]];
    };

  std::vector<uint64_t> excluded;
  std::vector<uint8_t> blocked(hierarchy.groups.size(), 0);
#ifndef CONTENT_CONVERT_PACKED_MESH
  // The base's texture classification is baked. A replacement texture or
  // material map can still turn an opaque surface into a card at runtime.
  std::vector<int8_t> rigidMaterial(chunk.materials().size(), -1);
  Resources::TextureLoadScope textureLoadScope(true);
  for(const auto& c : hierarchy.clusters) {
    if(c.level!=0 || std::isinf(hierarchy.groups[c.parentGroup].errorCm))
      continue;
    auto& rigid = rigidMaterial[c.material];
    if(rigid<0) {
      const auto id = materialMap[source.clusterMaterialIds[c.material]];
      const auto material = Resources::loadMaterial(source.mesh.materials[id], true);
      rigid = int8_t(material.alpha==Material::AlphaTest || material.twoSided!=Material::TwoSided::Off);
      }
    if(rigid!=0)
      blocked[c.parentGroup] = 1;
    }
#endif

  if(source.mesh.polygons.material_indices.size()!=chunk.triangles().size()) {
    excluded.resize(hierarchy.clusters.size());
    std::vector<bool> present(chunk.triangles().size());
    for(const auto i:source.clusterTriangleSources)
      present[i] = true;
    std::map<TriangleKey,size_t> missing;
    for(size_t i=0; i<present.size(); ++i) {
      if(present[i])
        continue;
      const auto& triangle = chunk.triangles()[i];
      std::array<CornerKey,3> corners;
      for(size_t c=0; c<corners.size(); ++c)
        corners[c] = cornerKey(chunk,triangle.vertex[c],triangle.feature[c]);
      ++missing[triangleKey(triangle.material,corners)];
      }
    for(size_t i=0; i<hierarchy.clusters.size() && !missing.empty(); ++i) {
      const auto& c = hierarchy.clusters[i];
      if(c.level!=0)
        continue;
      for(size_t t=0; t<c.triangleCount; ++t) {
        std::array<CornerKey,3> corners;
        for(size_t k=0; k<corners.size(); ++k) {
          const auto& v = ref(c,hierarchy.indices[c.indexOffset+t*3+k]);
          corners[k] = cornerKey(chunk,v.position,v.feature);
          }
        auto found = missing.find(triangleKey(c.material,corners));
        if(found==missing.end())
          continue;
        excluded[i] |= uint64_t(1)<<t;
        blocked[c.parentGroup] = 1;
        if(--found->second==0)
          missing.erase(found);
        }
      }
    if(!missing.empty())
      throw std::runtime_error("LOD 0 does not contain every triangle extracted into cloth");
    }

  // A replacement of an excluded or rigid face would undo the level-0
  // decision. Walk the transitions from children to parents.
  if(std::ranges::any_of(blocked, [](uint8_t value) { return value!=0; })) {
    std::vector<std::pair<uint32_t,uint32_t>> parents;
    for(const auto& c:hierarchy.clusters)
      if(c.level!=0)
        parents.emplace_back(c.refinedGroup,c.parentGroup);
    std::sort(parents.begin(),parents.end());
    for(const auto& [child,parent]:parents)
      if(blocked[child])
        blocked[parent] = 1;
    }

  const auto proxyCut = ClusterLod::selectProxyCut(hierarchy.clusters, hierarchy.groups,
                                                   RtProxyBlas::defaultBudget(), blocked);
  std::vector<uint8_t> inProxy(hierarchy.clusters.size(), 0);
  for(const uint32_t ci : proxyCut.clusters)
    inProxy[ci] = 1;

  // Reuse the landscape packer's vertex layout, winding and both index encodings.
  asset::WorldMesh geometry;
  geometry.vertices.reserve(chunk.positions().size());
  for(const auto& p:chunk.positions())
    geometry.vertices.push_back({p.x,p.y,p.z});
  geometry.features.reserve(chunk.features().size());
  for(const auto& f:chunk.features())
    geometry.features.push_back({{f.u,f.v},f.light,{f.nx,f.ny,f.nz}});

  std::vector<uint8_t> localMatBlocked;
  if(chunk.hasClusterPages()) {
    localMatBlocked.assign(chunk.materials().size(), 0u);
    for(size_t i=0; i<hierarchy.clusters.size(); ++i) {
      const auto& c = hierarchy.clusters[i];
      if(c.material >= localMatBlocked.size())
        continue;
      if((!excluded.empty() && excluded[i]!=0u) ||
         blocked[c.parentGroup]!=0u ||
         (c.level!=0 && blocked[c.refinedGroup]!=0u))
        localMatBlocked[c.material] = 1u;
      }
    }

  std::map<uint32_t,std::vector<size_t>> byMaterial;
  std::map<uint32_t,uint32_t>            byMaterialLocal; // unique local material id or 0xFFFFFFFEu if multiple
  for(size_t i=0; i<hierarchy.clusters.size(); ++i) {
    const auto& c = hierarchy.clusters[i];
    if(c.level!=0 && blocked[c.refinedGroup])
      continue;
    const uint32_t worldMat = materialMap[source.clusterMaterialIds[c.material]];
    byMaterial[worldMat].push_back(i);
    if(!localMatBlocked.empty()) {
      auto [it, ins] = byMaterialLocal.emplace(worldMat, uint32_t(c.material));
      if(!ins && it->second != uint32_t(c.material))
        it->second = 0xFFFFFFFEu;
      }
    }
  const auto toVec = [](const ClusterLod::Sphere& s) {
    return Vec4(s.center[0],s.center[1],s.center[2],s.radius);
    };
  const auto append = [&](size_t i) {
    const auto& c = hierarchy.clusters[i];
    Meshlet meshlet;
    meshlet.vertSz = uint8_t(c.vertexCount);
    meshlet.bounds.pos = {c.bounds.center[0],c.bounds.center[1],c.bounds.center[2]};
    meshlet.bounds.r = c.bounds.radius;
    for(uint8_t j=0; j<meshlet.vertSz; ++j) {
      const auto& v = ref(c,j);
      meshlet.vert[j] = {v.position,v.feature};
      }
    const uint64_t skip = excluded.empty() ? 0 : excluded[i];
    for(size_t t=0; t<c.triangleCount; ++t) {
      if((skip & (uint64_t(1)<<t))!=0)
        continue;
      std::copy_n(hierarchy.indices.data()+c.indexOffset+t*3,3,meshlet.indexes+meshlet.indSz);
      meshlet.indSz += 3;
      }
    if(meshlet.indSz==0)
      return;
    meshlet.flush(vertices,indices,indices8,meshletBounds,geometry);
    ClusterLevel level;
    level.level = c.level;
    level.flags = 1;
    if(c.level!=0) {
      const auto& own = hierarchy.groups[c.refinedGroup];
      level.bounds = toVec(own.bounds);
      level.errorCm = own.errorCm;
      }
    const auto& parent = hierarchy.groups[c.parentGroup];
    level.parentBounds = toVec(parent.bounds);
    level.parentErrorCm = blocked[c.parentGroup] ? std::numeric_limits<float>::infinity() : parent.errorCm;
    clusterLevels.push_back(level);
    };

  // Four-bucket contiguous layout per submesh:
  //   [L0 && !proxy] [L0 && proxy] [!L0 && proxy] [!L0 && !proxy]
  // Keeps BOTH L0 ([iboOffset, +clusterL0Length)) and the RT proxy cut ([rtProxyOffset, +rtProxyLength))
  // contiguous with zero duplicated vertices or indices.
  for(const auto& [material,ids]:byMaterial) {
    SubMesh sub;
    sub.iboOffset = indices.size();
    for(const auto i:ids)
      if(hierarchy.clusters[i].level==0 && !inProxy[i])
        append(i);
    sub.rtProxyOffset = indices.size();
    for(const auto i:ids)
      if(hierarchy.clusters[i].level==0 && inProxy[i])
        append(i);
    sub.clusterL0Length = indices.size()-sub.iboOffset;
    for(const auto i:ids)
      if(hierarchy.clusters[i].level!=0 && inProxy[i])
        append(i);
    sub.rtProxyLength = indices.size()-sub.rtProxyOffset;
    for(const auto i:ids)
      if(hierarchy.clusters[i].level!=0 && !inProxy[i])
        append(i);
    sub.iboLength = indices.size()-sub.iboOffset;
    if(sub.iboLength==0)
      continue;
    sub.material = source.mesh.materials[material];
    sub.texel = TexelDensity::measure(vertices.data(),vertices.size(),indices.data(),sub.iboOffset,sub.clusterL0Length);
    if(!localMatBlocked.empty()) {
      const auto it = byMaterialLocal.find(material);
      if(it!=byMaterialLocal.end() && it->second < localMatBlocked.size() && localMatBlocked[it->second]==0u) {
        sub.pagedMaterial = it->second;
        if(!cookedChunk)
          cookedChunk = source.clusterHierarchy;
        }
      }
    subMeshes.push_back(std::move(sub));
    }
  computeBbox();
  }

PackedMesh::PackedMesh(const asset::StaticMesh& mesh, PkgType type, bool explicitAlphaTest) {
  LoadProbe::Vobs::Scope probe("mesh_pack");
  subMeshes.resize(mesh.sub_meshes.size());
  /* NOTE: some mods do have corrupted content description,
   * using alpha_test==0, for some of vegetation
   */
  isUsingAlphaTest = true || mesh.alpha_test;
  {
  auto bbox = mesh.bbox;
  mBbox[0] = Vec3(bbox.min.x,bbox.min.y,bbox.min.z);
  mBbox[1] = Vec3(bbox.max.x,bbox.max.y,bbox.max.z);
  }

  packMeshletsObj(mesh,type==PK_VisualMorph,nullptr,nullptr);
  measureTexels();
  // Native MRM keeps its historical alpha heuristics. GLB declares OPAQUE or
  // MASK explicitly, including when both occur in one mesh.
  if(explicitAlphaTest) {
    for(auto& sub:subMeshes) {
      sub.alphaTest = sub.material.alpha_func!=asset::AlphaFunction::NONE;
      sub.alphaTestRequired = sub.alphaTest;
      }
    }
  }

PackedMesh::PackedMesh(const asset::StaticMesh& mesh, const ClusterLod::Graph& graph) {
  static_assert(MaxVert==ClusterLod::MaxVertices && MaxPrim==ClusterLod::MaxTriangles);
  LoadProbe::Vobs::Scope probe("mesh_pack");
  mBbox[0] = {mesh.bbox.min.x,mesh.bbox.min.y,mesh.bbox.min.z};
  mBbox[1] = {mesh.bbox.max.x,mesh.bbox.max.y,mesh.bbox.max.z};

  std::vector<asset::Vec3> positions;
  std::vector<asset::MeshWedge> wedges;
  positions.reserve(graph.vertices.size());
  wedges.reserve(graph.vertices.size());
  for(const auto& v:graph.vertices) {
    positions.push_back({v.position[0],v.position[1],v.position[2]});
    wedges.push_back({{v.normal[0],v.normal[1],v.normal[2]},{v.uv[0],v.uv[1]},0,v.color});
    }

  const auto proxyCut = ClusterLod::selectProxyCut(graph, RtProxyBlas::defaultBudget());
  std::vector<uint8_t> inProxy(graph.clusters.size(), 0);
  for(const uint32_t ci : proxyCut.clusters)
    inProxy[ci] = 1;

  std::vector<std::vector<uint32_t>> byMaterial(mesh.sub_meshes.size());
  for(uint32_t ci=0; ci<graph.clusters.size(); ++ci)
    byMaterial[graph.clusters[ci].material].push_back(ci);
  const auto sphere = [](const ClusterLod::Sphere& s) {
    return Vec4(s.center[0],s.center[1],s.center[2],s.radius);
    };
  const auto append = [&](const ClusterLod::Cluster& c) {
    Meshlet meshlet;
    meshlet.vertSz = uint8_t(c.vertexCount);
    meshlet.indSz  = uint8_t(c.triangleCount*3);
    for(uint8_t i=0; i<meshlet.vertSz; ++i) {
      const auto vertex = graph.vertexIndices[c.vertexOffset+i];
      meshlet.vert[i] = {vertex,vertex};
      }
    std::copy_n(graph.indices.data()+c.indexOffset,meshlet.indSz,meshlet.indexes);
    meshlet.flush(vertices,verticesA,indices,indices8,nullptr,positions,wedges,nullptr,nullptr,0.f);
    meshletBounds.push_back({{c.bounds.center[0],c.bounds.center[1],c.bounds.center[2]},c.bounds.radius});

    ClusterLevel level;
    level.level = c.level;
    level.flags = 1;
    if(c.level!=0) {
      const auto& own = graph.groups[c.refinedGroup];
      level.bounds = sphere(own.bounds);
      level.errorCm = own.errorCm;
      }
    const auto& parent = graph.groups[c.parentGroup];
    level.parentBounds = sphere(parent.bounds);
    level.parentErrorCm = parent.errorCm;
    clusterLevels.push_back(level);
    };

  subMeshes.resize(mesh.sub_meshes.size());
  for(size_t i=0; i<subMeshes.size(); ++i) {
    auto& sub = subMeshes[i];
    sub.material = mesh.sub_meshes[i].mat;
    sub.alphaTest = sub.material.alpha_func!=asset::AlphaFunction::NONE;
    sub.alphaTestRequired = sub.alphaTest;
    sub.iboOffset = indices.size();
    for(const uint32_t ci:byMaterial[i])
      if(graph.clusters[ci].level==0 && !inProxy[ci])
        append(graph.clusters[ci]);
    sub.rtProxyOffset = indices.size();
    for(const uint32_t ci:byMaterial[i])
      if(graph.clusters[ci].level==0 && inProxy[ci])
        append(graph.clusters[ci]);
    sub.clusterL0Length = indices.size()-sub.iboOffset;
    for(const uint32_t ci:byMaterial[i])
      if(graph.clusters[ci].level!=0 && inProxy[ci])
        append(graph.clusters[ci]);
    sub.rtProxyLength = indices.size()-sub.rtProxyOffset;
    for(const uint32_t ci:byMaterial[i])
      if(graph.clusters[ci].level!=0 && !inProxy[ci])
        append(graph.clusters[ci]);
    sub.iboLength = indices.size()-sub.iboOffset;
    sub.texel = TexelDensity::measure(vertices.data(),vertices.size(),indices.data(),sub.iboOffset,sub.clusterL0Length);
    }
  }

void PackedMesh::addLevel(const asset::StaticMesh& level, float px) {
  if(level.sub_meshes.size()!=subMeshes.size())
    throw std::runtime_error("a level of detail must have the mesh's materials");
  if(levels.empty()) {
    mainEnd[0] = vertices.size();
    mainEnd[1] = indices.size();
    mainEnd[2] = indices8.size();
    mainEnd[3] = meshletBounds.size();
    }
  // a meshlet is MaxVert vertices, MaxInd indices of them and its 8-bit list: the level's go after, its indices
  // counted from its first vertex
  const PackedMesh packed(level,PK_Visual,true);
  const auto firstVertex = uint32_t(vertices.size());
  const auto firstIndex  = indices.size();
  vertices.insert(vertices.end(),packed.vertices.begin(),packed.vertices.end());
  indices.reserve(indices.size()+packed.indices.size());
  for(auto i:packed.indices)
    indices.push_back(firstVertex+i);
  indices8.insert(indices8.end(),packed.indices8.begin(),packed.indices8.end());
  meshletBounds.insert(meshletBounds.end(),packed.meshletBounds.begin(),packed.meshletBounds.end());

  Level lv;
  lv.px = px;
  for(auto& sub:packed.subMeshes)
    lv.sub.emplace_back(firstIndex+sub.iboOffset,sub.iboLength);
  lv.bbox[0] = Vec3(level.bbox.min.x,level.bbox.min.y,level.bbox.min.z);
  lv.bbox[1] = Vec3(level.bbox.max.x,level.bbox.max.y,level.bbox.max.z);
  levels.push_back(std::move(lv));
  }

void PackedMesh::dropLevels() {
  if(levels.empty())
    return;
  vertices.resize(mainEnd[0]);
  indices.resize(mainEnd[1]);
  indices8.resize(mainEnd[2]);
  meshletBounds.resize(mainEnd[3]);
  levels.clear();
  }

PackedMesh::PackedMesh(const asset::SoftSkinMesh& skinned, bool keepVertexIds) {
  LoadProbe::Vobs::Scope probe("mesh_pack");
  auto& mesh = skinned.mesh;
  subMeshes.resize(mesh.sub_meshes.size());
  {
    auto bbox = phoenix_compat::get_total_aabb(skinned);
    mBbox[0] = Vec3(bbox.min.x,bbox.min.y,bbox.min.z);
    mBbox[1] = Vec3(bbox.max.x,bbox.max.y,bbox.max.z);
  }

  std::vector<SkeletalData> vertices(mesh.positions.size());
  // Extract weights and local positions
  auto& stream = skinned.weights;
  for(size_t i=0; i<stream.size() && i<vertices.size(); ++i) {
    auto& vert = vertices[i];
    auto& wx   = stream[i];

    if(wx.size()>4)
      throw std::runtime_error("soft skin vertex has more than four influences");
    for(size_t j=0; j<wx.size(); j++) {
      auto& weight = wx[j];
      vert.boneIndices[j]    = weight.node_index;
      vert.localPositions[j] = {weight.position.x, weight.position.y, weight.position.z};
      vert.weights[j]        = weight.weight;
      }
    // MODS: renormalize weights. Found issue with not 1.0 summ in gold-remaster mod.
    const float sum = (vert.weights[0] + vert.weights[1] + vert.weights[2] + vert.weights[3]);
    if(sum>std::numeric_limits<float>::min()) {
      vert.weights[0] /= sum;
      vert.weights[1] /= sum;
      vert.weights[2] /= sum;
      vert.weights[3] /= sum;
      }
    }

  const auto rest = fitSkinRest(skinned);
  packMeshletsObj(mesh,keepVertexIds,&vertices,&rest);
  measureBindTexels(mesh);
  }

// The packed vertices of a soft skin hold positions in their bones' frames: the UV density comes from the bind pose
// (the source positions in model space), measured per submesh as for a static mesh. Animation and morphs are ignored.
void PackedMesh::measureBindTexels(const asset::StaticMesh& mesh) {
  std::vector<Vertex>   bind;
  std::vector<uint32_t> ibo;
  for(size_t mId=0; mId<mesh.sub_meshes.size() && mId<subMeshes.size(); ++mId) {
    auto& sm = mesh.sub_meshes[mId];
    bind.clear();
    ibo.clear();
    bind.reserve(sm.wedges.size());
    for(auto& w:sm.wedges) {
      Vertex v = {};
      if(w.index<mesh.positions.size()) {
        v.pos[0] = mesh.positions[w.index].x;
        v.pos[1] = mesh.positions[w.index].y;
        v.pos[2] = mesh.positions[w.index].z;
        }
      v.uv[0] = w.texture.x;
      v.uv[1] = w.texture.y;
      bind.push_back(v);
      }
    ibo.reserve(sm.triangles.size()*3);
    for(auto& t:sm.triangles)
      for(int x=0; x<3; ++x)
        ibo.push_back(t.wedges[x]);
    subMeshes[mId].texel = TexelDensity::measure(bind.data(),bind.size(),ibo.data(),0,ibo.size());
    }
  }

// Symmetric 4x4 eigen-decomposition by Jacobi rotations: a ends diagonal, the columns of v are the eigenvectors.
static void jacobi4(double a[4][4], double v[4][4]) {
  for(int i=0; i<4; ++i)
    for(int j=0; j<4; ++j)
      v[i][j] = (i==j) ? 1.0 : 0.0;
  for(int sweep=0; sweep<64; ++sweep) {
    double off = 0;
    for(int p=0; p<4; ++p)
      for(int q=p+1; q<4; ++q)
        off += a[p][q]*a[p][q];
    if(off<1e-24)
      break;
    for(int p=0; p<4; ++p)
      for(int q=p+1; q<4; ++q) {
        if(std::abs(a[p][q])<1e-300)
          continue;
        const double theta = (a[q][q]-a[p][p])/(2.0*a[p][q]);
        const double t     = (theta>=0 ? 1.0 : -1.0)/(std::abs(theta)+std::sqrt(theta*theta+1.0));
        const double c     = 1.0/std::sqrt(t*t+1.0), s = t*c;
        for(int k=0; k<4; ++k) {
          const double kp = a[k][p], kq = a[k][q];
          a[k][p] = c*kp - s*kq;
          a[k][q] = s*kp + c*kq;
          }
        for(int k=0; k<4; ++k) {
          const double pk = a[p][k], qk = a[q][k];
          a[p][k] = c*pk - s*qk;
          a[q][k] = s*pk + c*qk;
          }
        for(int k=0; k<4; ++k) {
          const double kp = v[k][p], kq = v[k][q];
          v[k][p] = c*kp - s*kq;
          v[k][q] = s*kp + c*kq;
          }
        }
    }
  }

// Every weight of a soft skin holds the vertex in its node's rest frame, so the local and the model positions of
// the vertices a node carries differ by that node's rest transform, P = R*p + t. Horn's quaternion fit recovers R
// per node; a node whose points are too few, collinear, or do not fit one rigid transform stays invalid, and its
// vertices keep the rest normal. The fit takes the vertices a node dominates, its weight within 90% of its own
// maximum, when it has enough of them: a blended vertex's model position may be the blend of its nodes' rest
// positions rather than each one's (our MDM writer), and a clavicle may carry no vertex alone.
std::vector<PackedMesh::SkinRest> PackedMesh::fitSkinRest(const asset::SoftSkinMesh& skinned) {
  static constexpr double Tolerance = 0.5;  // RMS of the fit, model units (cm)
  static constexpr size_t MinRigid  = 6;
  auto& positions = skinned.mesh.positions;
  const size_t count = std::min(skinned.weights.size(),positions.size());
  std::vector<float> top;
  for(size_t i=0; i<count; ++i)
    for(auto& w:skinned.weights[i]) {
      if(w.node_index>=top.size())
        top.resize(w.node_index+1u,0.f);
      top[w.node_index] = std::max(top[w.node_index],w.weight);
      }
  std::vector<std::vector<std::pair<asset::Vec3,asset::Vec3>>> pairs(top.size()), rigid(top.size()); // (local, model)
  for(size_t i=0; i<count; ++i)
    for(auto& w:skinned.weights[i]) {
      pairs[w.node_index].emplace_back(w.position,positions[i]);
      if(w.weight>=0.9f*top[w.node_index])
        rigid[w.node_index].emplace_back(w.position,positions[i]);
      }

  std::vector<SkinRest> ret(pairs.size());
  size_t failed = 0;
  double worst  = 0;
  for(size_t node=0; node<pairs.size(); ++node) {
    auto& pr = rigid[node].size()>=MinRigid ? rigid[node] : pairs[node];
    if(pr.size()<3)
      continue;
    double cq[3] = {}, cp[3] = {};
    for(auto& [q,p]:pr) {
      cq[0] += q.x; cq[1] += q.y; cq[2] += q.z;
      cp[0] += p.x; cp[1] += p.y; cp[2] += p.z;
      }
    for(int k=0; k<3; ++k) {
      cq[k] /= double(pr.size());
      cp[k] /= double(pr.size());
      }
    double S[3][3] = {};
    for(auto& [q,p]:pr) {
      const double a[3] = {q.x-cq[0], q.y-cq[1], q.z-cq[2]};
      const double b[3] = {p.x-cp[0], p.y-cp[1], p.z-cp[2]};
      for(int i=0; i<3; ++i)
        for(int j=0; j<3; ++j)
          S[i][j] += a[i]*b[j];
      }
    double N[4][4] = {
      {S[0][0]+S[1][1]+S[2][2], S[1][2]-S[2][1],          S[2][0]-S[0][2],          S[0][1]-S[1][0]},
      {S[1][2]-S[2][1],         S[0][0]-S[1][1]-S[2][2],  S[0][1]+S[1][0],          S[2][0]+S[0][2]},
      {S[2][0]-S[0][2],         S[0][1]+S[1][0],         -S[0][0]+S[1][1]-S[2][2],  S[1][2]+S[2][1]},
      {S[0][1]-S[1][0],         S[2][0]+S[0][2],          S[1][2]+S[2][1],         -S[0][0]-S[1][1]+S[2][2]},
      };
    double V[4][4];
    jacobi4(N,V);
    int best = 0;
    for(int k=1; k<4; ++k)
      if(N[k][k]>N[best][best])
        best = k;
    double second = -1e300;
    for(int k=0; k<4; ++k)
      if(k!=best)
        second = std::max(second,N[k][k]);
    if(N[best][best]-second <= 1e-6*std::max(1.0,std::abs(N[best][best])))
      continue; // collinear points: the turn about their line is unknown
    double w = V[0][best], x = V[1][best], y = V[2][best], z = V[3][best];
    const double len = std::sqrt(w*w+x*x+y*y+z*z);
    w /= len; x /= len; y /= len; z /= len;
    const double R[3][3] = {
      {1-2*(y*y+z*z), 2*(x*y-w*z),   2*(x*z+w*y)},
      {2*(x*y+w*z),   1-2*(x*x+z*z), 2*(y*z-w*x)},
      {2*(x*z-w*y),   2*(y*z+w*x),   1-2*(x*x+y*y)},
      };
    double err = 0;
    for(auto& [q,p]:pr) {
      const double a[3] = {q.x-cq[0], q.y-cq[1], q.z-cq[2]};
      const double b[3] = {p.x-cp[0], p.y-cp[1], p.z-cp[2]};
      for(int i=0; i<3; ++i) {
        const double d = R[i][0]*a[0] + R[i][1]*a[1] + R[i][2]*a[2] - b[i];
        err += d*d;
        }
      }
    const double rms = std::sqrt(err/double(pr.size()));
    if(rms>Tolerance) {
      failed++;
      worst = std::max(worst,rms);
      continue;
      }
    for(int i=0; i<3; ++i)
      for(int j=0; j<3; ++j)
        ret[node].rot[i][j] = float(R[i][j]);
    ret[node].valid = true;
    }
  if(failed>0)
    Log::i("skin rest: ",failed," node(s) do not fit one rigid frame (worst rms ",float(worst),"), rest normals kept");
  return ret;
  }

void PackedMesh::packPhysics(const asset::WorldMesh& mesh, PkgType type) {
  auto& vbo = mesh.vertices;
  auto& ibo = mesh.polygons.vertex_indices;
  vertices.reserve(vbo.size());

  auto& mid = mesh.polygons.material_indices;
  auto& mat = mesh.materials;

  std::vector<Prim> prim;
  prim.reserve(mid.size());
  for(size_t i=0; i<mid.size(); ++i) {
    auto& m = mat[mid[i]];
    if(m.disable_collision)
      continue;
    Prim p;
    p.primId = uint32_t(i*3);
    if(m.name.find(':')==std::string::npos) {
      // unnamed materials - can merge them
      p.mat   = uint8_t(m.group);
      } else {
      // offset named materials
      p.mat   = uint32_t(asset::MaterialGroup::NONE) + mid[i];
      }
    prim.push_back(p);
    }

  std::sort(prim.begin(), prim.end(), [](const Prim& a, const Prim& b){
    return std::tie(a.mat) < std::tie(b.mat);
    });

  std::unordered_map<uint32_t,size_t> icache;
  icache.rehash(size_t(std::sqrt(ibo.size())));

  indices.reserve(ibo.size());
  for(size_t i=0; i<prim.size();) {
    const auto mId = prim[i].mat;

    SubMesh sub;
    sub.iboOffset = indices.size();

    if(mId < size_t(asset::MaterialGroup::NONE)) {
      sub.material.name  = "";
      sub.material.group = asset::MaterialGroup(mId);
      } else {
      auto& m = mat[mId-size_t(asset::MaterialGroup::NONE)];
      sub.material.name  = m.name;
      sub.material.group = m.group;
      }

    for(; i<prim.size() && prim[i].mat==mId; ++i) {
      auto pr = prim[i].primId;
      for(size_t r=0; r<3; ++r) {
        uint32_t index = ibo[pr+r];
        auto     rx    = icache.find(index);
        if(rx!=icache.end()) {
          indices.push_back(uint32_t(rx->second));
          } else {
          Vertex vx = {};
          vx.pos[0] = vbo[index].x;
          vx.pos[1] = vbo[index].y;
          vx.pos[2] = vbo[index].z;

          size_t val = vertices.size();
          vertices.emplace_back(vx);
          indices.push_back(uint32_t(val));
          icache[index] = uint32_t(val);
          }
        }
      }

    sub.iboLength = indices.size()-sub.iboOffset;
    if(sub.iboLength>0)
      subMeshes.emplace_back(std::move(sub));
    }
  }

std::pair<Vec3,Vec3> PackedMesh::landscapeBbox(const asset::WorldMesh& mesh) {
  auto& vbo = mesh.vertices;
  auto& ibo = mesh.polygons.vertex_indices;
  if(ibo.empty())
    return {};
  Vec3 lo(vbo[ibo[0]].x,vbo[ibo[0]].y,vbo[ibo[0]].z);
  Vec3 hi = lo;
  for(const auto i:ibo) {
    const auto& p = vbo[i];
    lo.x = std::min(lo.x,p.x); lo.y = std::min(lo.y,p.y); lo.z = std::min(lo.z,p.z);
    hi.x = std::max(hi.x,p.x); hi.y = std::max(hi.y,p.y); hi.z = std::max(hi.z,p.z);
    }
  return {lo,hi};
  }

std::vector<uint32_t> PackedMesh::landscapeMaterialMap(const asset::WorldMesh& mesh) {
  std::vector<uint32_t> mat(mesh.materials.size());
  for(size_t i=0; i<mesh.materials.size(); ++i)
    mat[i] = uint32_t(i);

  for(size_t i=0; i<mesh.materials.size(); ++i) {
    for(size_t r=i+1; r<mesh.materials.size(); ++r) {
      if(mat[i]==mat[r])
        continue;
      auto& a = mesh.materials[i];
      auto& b = mesh.materials[r];
      if(isVisuallySame(a,b))
        mat[r] = mat[i];
      }
    }

  return mat;
  }

void PackedMesh::packMeshletsLnd(const asset::WorldMesh& mesh) {
  std::vector<uint32_t> triangles(mesh.polygons.material_indices.size());
  std::iota(triangles.begin(),triangles.end(),uint32_t(0));
  packMeshletsLnd(mesh,triangles,landscapeMaterialMap(mesh));
  }

void PackedMesh::packMeshletsLnd(const asset::WorldMesh& mesh, std::span<const uint32_t> triangles,
                                std::span<const uint32_t> mat,
                                std::span<const uint32_t> vertexIds, std::span<const uint32_t> featureIds) {
  auto& ibo  = mesh.polygons.vertex_indices;
  auto& feat = mesh.polygons.feature_indices;
  auto& mid  = mesh.polygons.material_indices;
  const auto key=[&](uint32_t vertex, uint32_t feature) {
    return mkUInt64(vertexIds.empty() ? vertex : vertexIds[vertex],featureIds.empty() ? feature : featureIds[feature]);
    };

  std::vector<Prim> prim;
  prim.reserve(triangles.size());
  for(const auto i:triangles) {
    Prim p;
    p.primId = uint32_t(i*3);
    p.mat    = mat[mid[i]];
    prim.push_back(p);
    }
  std::sort(prim.begin(), prim.end(), [](const Prim& a, const Prim& b){
    return std::tie(a.mat) < std::tie(b.mat);
    });

  PrimitiveHeap heap;
  heap.reserve(triangles.size());
  std::vector<bool> used(mid.size(),false);

  vertices.reserve(std::min(mesh.vertices.size(),triangles.size()*3));
  indices .reserve(triangles.size()*3);
  indices8.reserve(triangles.size()*4);
  meshletBounds.reserve(prim.size()/MaxPrim);
  for(size_t i=0; i<prim.size();) {
    const auto mId = prim[i].mat;

    heap.clear();
    for(; i<prim.size() && prim[i].mat==mId; ++i) {
      const uint32_t id = prim[i].primId;

      auto a = key(ibo[id+0],feat[id+0]);
      auto b = key(ibo[id+1],feat[id+1]);
      auto c = key(ibo[id+2],feat[id+2]);

      heap.push_back(std::make_pair(a, id));
      heap.push_back(std::make_pair(b, id));
      heap.push_back(std::make_pair(c, id));
      }

    if(heap.size()==0)
      continue;

    std::vector<Meshlet> meshlets = buildMeshlets(&mesh,nullptr,heap,used,vertexIds,featureIds);
    for(size_t i=0; i<meshlets.size(); ++i)
      meshlets[i].updateBounds(mesh);

    SubMesh pack;
    pack.material  = mesh.materials[mId];
    pack.iboOffset = indices.size();
    for(auto& i:meshlets)
      i.flush(vertices,indices,indices8,meshletBounds,mesh);
    pack.iboLength = indices.size() - pack.iboOffset;
    if(pack.iboLength>0)
      subMeshes.push_back(std::move(pack));

    //dbgUtilization(meshlets);
    }
  }

void PackedMesh::packMeshletsObj(const asset::StaticMesh& mesh, bool keepVertexIds,
                                 const std::vector<SkeletalData>* skeletal,
                                 const std::vector<SkinRest>* rest) {
  auto* vId = keepVertexIds ? &verticesId : nullptr;

  size_t maxTri = 0;
  for(auto& sm:mesh.sub_meshes)
    maxTri = std::max(maxTri, sm.triangles.size());
  PrimitiveHeap heap;
  heap.reserve(maxTri);
  float soleY = mesh.positions.empty() ? 0.f : mesh.positions[0].y;
  if(skeletal!=nullptr)
    for(const auto& p:mesh.positions)
      soleY = std::min(soleY,p.y);
  std::vector<bool> used(maxTri);

  for(size_t mId=0; mId<mesh.sub_meshes.size(); ++mId) {
    auto& sm      = mesh.sub_meshes[mId];
    auto& pack    = subMeshes[mId];
    pack.material = sm.mat;

    heap.clear();
    for(size_t i=0; i<sm.triangles.size(); ++i) {
      const uint16_t* ibo = sm.triangles[i].wedges;
      for(int x=0; x<3; ++x) {
        auto& wedge = sm.wedges[ibo[x]];
        auto vert = mkUInt64(wedge.index,ibo[x]);
        heap.push_back(std::make_pair(vert,uint32_t(i*3)));
        }
      }

    std::vector<Meshlet> meshlets = buildMeshlets(nullptr,&sm,heap,used);
    for(size_t i=0; i<meshlets.size(); ++i)
      meshlets[i].updateBounds(mesh);

    pack.iboOffset = indices.size();
    for(auto& i:meshlets) {
      // a sphere for each meshlet flushed, by its index (the shadow pages' test of an object's meshlets)
      if(i.indSz!=0)
        meshletBounds.push_back(i.bounds);
      i.flush(vertices,verticesA,indices,indices8,vId,mesh.positions,sm.wedges,skeletal,rest,soleY);
      }
    pack.iboLength = indices.size() - pack.iboOffset;

    //dbgUtilization(meshlets);
    }
  }

std::vector<PackedMesh::Meshlet> PackedMesh::buildMeshlets(const asset::WorldMesh* mesh,
                                                           const asset::SubMesh* proto_mesh,
                                                           PrimitiveHeap& heap, std::vector<bool>& used,
                                                           std::span<const uint32_t> vertexIds,
                                                           std::span<const uint32_t> featureIds) {
  heap.sort();
  std::fill(used.begin(), used.end(), false);

  const bool tightPacking = true;

  size_t  firstUnused = 0;
  size_t  firstVert   = 0;
  Meshlet active;

  std::vector<Meshlet> meshlets;
  while(true) {
    size_t triId = size_t(-1);

    for(size_t r=firstVert; r<active.vertSz; ++r) {
      auto i = active.vert[r];
      auto e = heap.equal_range(mkUInt64(vertexIds.empty() ? i.first : vertexIds[i.first],
                                        featureIds.empty() ? i.second : featureIds[i.second]));
      for(auto it = e.first; it!=e.second; ++it) {
        auto id = it->second/3;
        if(used[id])
          continue;
        if(addTriangle(active,mesh,proto_mesh,id)) {
          used[id] = true;
          continue;
          }
        triId = id;
        break;
        }
      firstVert = r+1;
      }

    if(triId==size_t(-1) && active.indSz!=0 && !tightPacking) {
      // active.validate();
      meshlets.push_back(std::move(active));
      active.clear();
      firstVert = 0;
      continue;
      }

    if(triId==size_t(-1)) {
      for(auto i=heap.begin()+ptrdiff_t(firstUnused); i!=heap.end();) {
        if(used[i->second/3]) {
          ++i;
          continue;
          }
        firstUnused = size_t(std::distance(heap.begin(),i+1));
        triId       = i->second/3;
        break;
        }
      }

    if(triId!=size_t(-1) && addTriangle(active,mesh,proto_mesh,triId)) {
      used[triId] = true;
      continue;
      }

    if(active.indSz!=0) {
      // active.validate();
      meshlets.push_back(std::move(active));
      active.clear();
      firstVert = 0;
      }

    if(triId==size_t(-1))
      break;
    }

  return meshlets;
  }

bool PackedMesh::addTriangle(Meshlet& dest, const asset::WorldMesh* mesh, const asset::SubMesh* sm, size_t id) {
  if(mesh!=nullptr) {
    size_t id3  = id*3;
    auto&  ibo  = mesh->polygons.vertex_indices;
    auto&  feat = mesh->polygons.feature_indices;

    auto a = std::make_pair(ibo[id3+0],feat[id3+0]);
    auto b = std::make_pair(ibo[id3+1],feat[id3+1]);
    auto c = std::make_pair(ibo[id3+2],feat[id3+2]);
    return dest.insert(a,b,c);
    }

  const uint16_t* feat = sm->triangles[id].wedges;
  auto a = std::make_pair(sm->wedges[feat[0]].index, feat[0]);
  auto b = std::make_pair(sm->wedges[feat[1]].index, feat[1]);
  auto c = std::make_pair(sm->wedges[feat[2]].index, feat[2]);
  return dest.insert(a,b,c);
  }

void PackedMesh::debug(std::ostream &out) const {
  for(auto& i:vertices) {
    out << "v  " << i.pos[0]  << " " << i.pos[1]  << " " << i.pos[2]  << std::endl;
    out << "vn " << i.norm[0] << " " << i.norm[1] << " " << i.norm[2] << std::endl;
    out << "vt " << i.uv[0]   << " " << i.uv[1]  << std::endl;
    }

  for(auto& s:subMeshes) {
    out << "o " << s.material.name << std::endl;
    for(size_t i=0; i<s.iboLength; i+=3) {
      const uint32_t* tri = &indices[s.iboOffset+i];
      out << "f " << 1+tri[0] << " " << 1+tri[1] << " " << 1+tri[2] << std::endl;
      }
    }
  }

std::pair<Vec3, Vec3> PackedMesh::bbox() const {
  return std::make_pair(mBbox[0],mBbox[1]);
  }

void PackedMesh::translateLandscape(const Vec3& shift) {
  // File-backed cluster pages still contain positions in the source frame.
  // Keep the hierarchy packed with this tile, including its ray proxy.
  cookedChunk.reset();
  for(auto& sub:subMeshes) {
    sub.pagedMaterial=UINT32_MAX;
    sub.texel.min+=shift;
    sub.texel.max+=shift;
    }
  for(auto& v:vertices) {
    v.pos[0]+=shift.x;
    v.pos[1]+=shift.y;
    v.pos[2]+=shift.z;
    }
  for(auto& sphere:meshletBounds)
    sphere.pos+=shift;
  for(auto& level:clusterLevels) {
    level.bounds+=Vec4(shift.x,shift.y,shift.z,0.f);
    level.parentBounds+=Vec4(shift.x,shift.y,shift.z,0.f);
    }
  for(auto& corner:mBbox)
    corner+=shift;
  }

void PackedMesh::measureTexels() {
  if(vertices.empty())
    return;
  for(auto& sub:subMeshes)
    sub.texel = TexelDensity::measure(vertices.data(),vertices.size(),indices.data(),sub.iboOffset,sub.iboLength);
  }

void PackedMesh::computeBbox() {
  if(vertices.size()==0) {
    mBbox[0] = Vec3();
    mBbox[1] = Vec3();
    return;
    }

  mBbox[0].x = vertices[0].pos[0];
  mBbox[0].y = vertices[0].pos[1];
  mBbox[0].z = vertices[0].pos[2];
  mBbox[1] = mBbox[0];

  for(size_t i=1; i<vertices.size(); ++i) {
    mBbox[0].x = std::min(mBbox[0].x, vertices[i].pos[0]);
    mBbox[0].y = std::min(mBbox[0].y, vertices[i].pos[1]);
    mBbox[0].z = std::min(mBbox[0].z, vertices[i].pos[2]);

    mBbox[1].x = std::max(mBbox[1].x, vertices[i].pos[0]);
    mBbox[1].y = std::max(mBbox[1].y, vertices[i].pos[1]);
    mBbox[1].z = std::max(mBbox[1].z, vertices[i].pos[2]);
    }
  }

void PackedMesh::dbgUtilization(const std::vector<Meshlet>& meshlets) {
  size_t usedV = 0, allocatedV = 0;
  size_t usedP = 0, allocatedP = 0;
  for(auto i:meshlets) {
    usedV      += i.vertSz;
    allocatedV += MaxVert;

    usedP      += i.indSz;
    allocatedP += MaxInd;
    }

  float procentV = (float(usedV*100)/float(allocatedV));
  float procentP = (float(usedP*100)/float(allocatedP));
  procentV = float(procentV*100)/100.f;

  char buf[256] = {};
  std::snprintf(buf,sizeof(buf),"Meshlet usage: prim = %02.02f%%, vert = %02.02f%%, count = %d", procentP, procentV, int(meshlets.size()));
  Log::d(buf);
  if(procentV<25)
    Log::d("");
  if(usedV<usedP)
    Log::d("");
  }

void PackedMesh::dbgMeshlets(const asset::WorldMesh& mesh, const std::vector<Meshlet*>& meshlets) {
  std::ofstream out("dbg.obj");

  size_t off = 1;
  auto&  vbo = mesh.vertices;
  for(auto i:meshlets) {
    out << "o meshlet" << off <<" " << i->bounds.r << std::endl;
    for(size_t r=0; r<i->vertSz; ++r) {
      auto& v = vbo[i->vert[r].first];
      out << "v " << v.x << " " << v.y << " " << v.z << std::endl;
      }
    for(size_t r=0; r<i->indSz; r+=3) {
      auto tri = &i->indexes[r];
      out << "f " << off+tri[0] << " " << off+tri[1] << " " << off+tri[2] << std::endl;
      }
    off += i->vertSz;
    }
  }
