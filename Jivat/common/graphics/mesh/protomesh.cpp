#include "protomesh.h"
#include "resources.h"
#include "loadprobe.h"
#include "gltfmesh.h"
#include "facerig.h"
#include "skinblock.h"
#include "morphblock.h"

#include <Tempest/Log>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <utility>

#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/treeboughasset.h"
#include "physics/physicmeshshape.h"

using namespace Tempest;

ProtoMesh::Attach::~Attach() {
  }

// points of a mesh for the hit zones, MaxPoints at most (evenly picked); the empty vertices the meshlets
// are padded with (at the origin) are not
static constexpr size_t MaxPoints = 400;

static void thin(std::vector<Tempest::Vec3>& pt, size_t maxN) {
  if(pt.size()<=maxN)
    return;
  std::vector<Tempest::Vec3> out(maxN);
  for(size_t i=0; i<maxN; ++i)
    out[i] = pt[i*pt.size()/maxN];
  pt = std::move(out);
  }

static std::vector<Tempest::Vec3> pointsOf(const PackedMesh& pm) {
  std::vector<Tempest::Vec3> pt;
  for(auto& v:pm.vertices)
    if(v.pos[0]!=0.f || v.pos[1]!=0.f || v.pos[2]!=0.f)
      pt.emplace_back(v.pos[0],v.pos[1],v.pos[2]);
  thin(pt,MaxPoints);
  return pt;
  }

// Keep collision-disabled faces too: Item bodies follow the rendered mesh.
static std::vector<Tempest::Vec3> hullVerticesOf(const PackedMesh& pm) {
  std::vector<Tempest::Vec3> vertices;
  std::vector<uint8_t> used(pm.vertices.size(),0);
  for(size_t i=0;i+2<pm.indices.size();i+=3) {
    // Meshlet padding is encoded as degenerate triangles that may refer to
    // unused zero vertices. They are not part of the rendered surface.
    if(pm.indices[i]==pm.indices[i+1] || pm.indices[i+1]==pm.indices[i+2] || pm.indices[i]==pm.indices[i+2])
      continue;
    for(size_t j=0;j<3;++j) {
      const auto index=pm.indices[i+j];
      if(index>=pm.vertices.size() || used[index]!=0)
        continue;
      used[index]=1;
      const auto& point=pm.vertices[index];
      vertices.emplace_back(point.pos[0],point.pos[1],point.pos[2]);
      }
    }
  return vertices;
  }

ProtoMesh::ProtoMesh(PackedMesh&& pm, std::string_view fname, bool collision, const PackedMesh* visual)
  :fname(fname) {
  LoadProbe::Vobs::Scope probe("mesh_proto_cpu");
  attach.emplace_back(visual==nullptr ? pm : *visual);
  submeshId.resize(attach[0].sub.size());
  auto&  att   = attach[0];
  // the levels of detail are drawn only (meshlevels.h): the shape, the hull and the hit zones are the mesh's own
  pm.dropLevels();
  if(collision) {
    points = pointsOf(pm);
    att.hullVertices = hullVerticesOf(pm);
    att.shape.reset(PhysicMeshShape::load(std::move(pm)));
    }

  size_t count = 0;
  for(size_t r=0;r<att.sub.size();++r) {
    if(att.sub[r].material.tex==nullptr && !Resources::isHeadless()) {
      if(!att.sub[r].texName.empty())
        Tempest::Log::e("no texture: ",att.sub[r].texName);
      continue;
      }
    submeshId[count].id    = 0;
    submeshId[count].subId = r;
    count++;
    }
  submeshId.resize(count);

  nodes.emplace_back();
  nodes.back().attachId   = 0;
  nodes.back().submeshIdB = 0;
  nodes.back().submeshIdE = submeshId.size();
  nodes.back().transform.identity();

  bboxMesh[0] = pm.bbox().first;
  bboxMesh[1] = pm.bbox().second;
  setupScheme(fname);
  }

ProtoMesh::ProtoMesh(PackedMesh&& pm, const std::vector<asset::MorphAnimation>& aniList, std::string_view fname)
  : ProtoMesh(std::move(pm),fname) {
  LoadProbe::Vobs::Scope probe("mesh_proto_cpu");
  if(attach.size()!=1) {
    Log::d("skip animations for: ",fname);
    return;
    }

  const size_t indexSz    = sizeof(int32_t[4])*((pm.verticesId.size()+3)/4);
  size_t       samplesCnt = 0;
  size_t       maxSamples = 0;

  for(auto& i:aniList) {
    samplesCnt += i.samples.size();
    maxSamples  = std::max(maxSamples, i.samples.size());
    }

  if(Resources::hasGraphicsDevice()) {
    LoadProbe::Vobs::Scope gpuProbe("mesh_gpu");
    morphIndex   = Resources::ssbo(Tempest::Uninitialized, indexSz*aniList.size());
    morphSamples = Resources::ssbo(Tempest::Uninitialized, samplesCnt*sizeof(Vec4));
    }

  std::vector<int32_t> remapId;
  std::vector<Vec4>    samples;
  if(!aniList.empty()) {
    const VertIdIndex vertIndex(pm.verticesId);
    remapId.reserve(((pm.verticesId.size()+3u)/4u)*4u);
    samples.reserve(maxSamples);

    samplesCnt = 0;
    morph.resize(aniList.size());
    for(size_t i=0; i<aniList.size(); ++i) {
      remap(aniList[i],pm.verticesId,vertIndex,remapId,samples,samplesCnt);

      if(Resources::hasGraphicsDevice()) {
        LoadProbe::Vobs::Scope gpuProbe("mesh_gpu");
        morphIndex  .update(remapId.data(), i*indexSz,               remapId.size()*sizeof(remapId[0]));
        morphSamples.update(samples.data(), samplesCnt*sizeof(Vec4), samples.size()*sizeof(Vec4)      );
        }

      morph[i] = mkAnimation(aniList[i]);
      morph[i].index = (i*indexSz)/sizeof(int32_t);

      samplesCnt += samples.size();
      }
    }

  bindMorph();
  }

ProtoMesh::ProtoMesh(MorphBlock::Data&& data, std::string_view fname)
  : ProtoMesh(std::move(data.mesh),fname) {
  morph=std::move(data.channels);
  if(!morph.empty() && Resources::hasGraphicsDevice()) {
    LoadProbe::Vobs::Scope gpuProbe("mesh_gpu");
    morphIndex=Resources::ssbo(data.indices.data(),data.indices.size()*sizeof(int32_t));
    // When every channel is empty all indices are -1. The shader still needs a bound buffer.
    if(data.samples.empty()) data.samples.emplace_back(0.f,0.f,0.f,0.f);
    morphSamples=Resources::ssbo(data.samples.data(),data.samples.size()*sizeof(Vec4));
    }
  bindMorph();
  }

void ProtoMesh::bindMorph() {
  if(!morph.empty()) {
    for(auto& a:attach) {
      a.morph.anim    = &morph;
      a.morph.index   = &morphIndex;
      a.morph.samples = &morphSamples;
      }
    }
  }

ProtoMesh::ProtoMesh(const asset::ModelHierarchy&, const asset::ModelMesh& library, std::unique_ptr<Skeleton>&& sk, std::string_view fname, bool explicitAlphaTest)
  :ProtoMesh(library,std::move(sk),fname,explicitAlphaTest) {
  }

ProtoMesh::ProtoMesh(const asset::ModelHierarchy& library, std::unique_ptr<Skeleton>&& sk, std::string_view fname)
      :skeleton(std::move(sk)), fname(fname) {
  (void)library;
  LoadProbe::Vobs::Scope probe("mesh_proto_cpu");
  initNodesAndSubmeshes();
  setupScheme(fname);
  }

ProtoMesh::ProtoMesh(const asset::ModelMesh& library, std::unique_ptr<Skeleton>&& sk, std::string_view fname, bool explicitAlphaTest)
  :skeleton(std::move(sk)), fname(fname){
  initModel(library.attachments,library.meshes,explicitAlphaTest);
  }

ProtoMesh::ProtoMesh(SkinBlock::Mesh&& library, std::unique_ptr<Skeleton>&& sk, std::string_view fname)
  :skeleton(std::move(sk)), fname(fname) {
  if(skeleton && !library.rig.empty() && library.rig!=skeleton->rigFingerprint())
    throw std::runtime_error(this->fname+": incompatible skin rig");
  initModel(library.attachments,library.skins,false);
  for(auto& skin:skined) skin.rigFingerprint=library.rig;
  }

ProtoMesh::ProtoMesh(const Material& mat, std::vector<Resources::Vertex> vbo, std::vector<uint32_t> ibo) {
  LoadProbe::Vobs::Scope probe("mesh_proto_cpu");
  attach.emplace_back(mat,std::move(vbo),std::move(ibo));
  submeshId.resize(attach[0].sub.size());
  auto& att = attach[0];

  size_t count = 0;
  for(size_t r=0;r<att.sub.size();++r) {
    if(att.sub[r].material.tex==nullptr && !Resources::isHeadless()) {
      if(!att.sub[r].texName.empty())
        Tempest::Log::e("no texture: ",att.sub[r].texName);
      continue;
      }
    submeshId[count].id    = 0;
    submeshId[count].subId = r;
    count++;
    }
  submeshId.resize(count);

  nodes.emplace_back();
  nodes.back().attachId   = 0;
  nodes.back().submeshIdB = 0;
  nodes.back().submeshIdE = submeshId.size();
  nodes.back().transform.identity();

  setupScheme("");
  }

ProtoMesh::~ProtoMesh() {
  }

uint64_t ProtoMesh::nextCacheId() noexcept {
  static std::atomic<uint64_t> counter{1};
  return counter.fetch_add(1, std::memory_order_relaxed);
  }

void ProtoMesh::appendItemVertices(std::vector<Tempest::Vec3>& vertices) const {
  for(size_t i=0;i<attach.size();++i) {
    auto local=Tempest::Matrix4x4::mkIdentity();
    for(size_t node=0;node<nodes.size();++node) {
      if(nodes[node].attachId!=i)
        continue;
      if(skeleton!=nullptr && node<skeleton->tr.size()) {
        local=skeleton->tr[node];
        }
      else {
        local=nodes[node].transform;
        size_t parent=nodes[node].parentId;
        for(size_t depth=0;parent<nodes.size() && depth<nodes.size();++depth) {
          auto transform=nodes[parent].transform;
          transform.mul(local);
          local=transform;
          parent=nodes[parent].parentId;
          }
        }
      break;
      }
    for(auto point:attach[i].hullVertices) {
      local.project(point);
      vertices.push_back(point);
      }
    }
  for(const auto& vertex:skinVertices) {
    Tempest::Vec3 point;
    float weight=0.f;
    for(size_t i=0;i<4;++i) {
      if(vertex.weights[i]<=0.f)
        continue;
      Tempest::Vec3 part(vertex.pos[i][0],vertex.pos[i][1],vertex.pos[i][2]);
      if(skeleton!=nullptr && vertex.boneId[i]<skeleton->tr.size())
        skeleton->tr[vertex.boneId[i]].project(part);
      point+=part*vertex.weights[i];
      weight+=vertex.weights[i];
      }
    if(weight>0.f)
      vertices.push_back(point);
    }
  }

template<class Attachments, class Skins>
void ProtoMesh::initModel(Attachments& attachments, const Skins& skins, bool explicitAlphaTest) {
  LoadProbe::Vobs::Scope probe("mesh_proto_cpu");
  constexpr bool prepared = std::is_same_v<typename Skins::value_type,PackedMesh>;
  std::vector<std::vector<Vec3>> pts;
  pts.reserve(attachments.size());
  attach.reserve(attachments.size());
  for(auto& [name,mesh]:attachments) {
    auto add = [&](PackedMesh&& pack) {
      pts.push_back(pointsOf(pack));
      attach.emplace_back(pack);
      auto& att = attach.back();
      att.name = name;
      att.hullVertices = hullVerticesOf(pack);
      att.shape.reset(PhysicMeshShape::load(std::move(pack)));
      };
    if constexpr(prepared)
      add(std::move(mesh));
    else
      add(PackedMesh(mesh,PackedMesh::PK_Visual,explicitAlphaTest));
    }
  initNodesAndSubmeshes();
  shapeOfAttach(std::move(pts));

  skined.reserve(skins.size());
  for(const auto& mesh:skins) {
    auto add = [&](const PackedMesh& pack) {
      shapeOfSkin(pack);
      skined.emplace_back(pack);
      };
    if constexpr(prepared)
      add(mesh);
    else {
      if(mesh.weights.size()<mesh.mesh.positions.size())
        Log::e("Vertex stream for skin-mesh \"", fname, "\" is too small");
      add(PackedMesh(mesh));
      }
    }
  for(auto& n:nodePoints)
    thin(n,MaxPoints);

  setupScheme(fname);
  }

void ProtoMesh::bindAttachIds(std::vector<Node>& nodes, const std::vector<Attach>& attach, const Skeleton* skeleton) {
  if(skeleton==nullptr || nodes.empty() || attach.empty())
    return;

  const size_t nCount = std::min(nodes.size(), skeleton->nodes.size());
  if(attach.size()<=8u || nodes.size()<=4u) {
    for(size_t i=0; i<nCount; ++i) {
      const std::string_view nodeName = skeleton->nodes[i].name;
      for(size_t r=0; r<attach.size(); ++r) {
        if(attach[r].name==nodeName) {
          nodes[i].attachId = r;
          break;
          }
        }
      }
    return;
    }

  struct Slot final {
    std::string_view name;
    size_t           attachId = size_t(-1);
    };

  size_t cap = 16u;
  const size_t minCap = attach.size()*2u;
  while(cap<minCap)
    cap <<= 1u;

  std::vector<Slot> table(cap);
  const size_t mask = cap-1u;
  const std::hash<std::string_view> hasher;

  for(size_t r=0; r<attach.size(); ++r) {
    const std::string_view key = attach[r].name;
    size_t idx = hasher(key)&mask;
    while(table[idx].attachId!=size_t(-1)) {
      if(table[idx].name==key)
        break;
      idx = (idx+1u)&mask;
      }
    if(table[idx].attachId==size_t(-1)) {
      table[idx].name     = key;
      table[idx].attachId = r;
      }
    }

  for(size_t i=0; i<nCount; ++i) {
    const std::string_view key = skeleton->nodes[i].name;
    size_t idx = hasher(key)&mask;
    while(table[idx].attachId!=size_t(-1)) {
      if(table[idx].name==key) {
        nodes[i].attachId = table[idx].attachId;
        break;
        }
      idx = (idx+1u)&mask;
      }
    }
  }

void ProtoMesh::initNodesAndSubmeshes() {
  nodes.resize(skeleton==nullptr ? 0 : skeleton->nodes.size());
  for(size_t i=0; i<nodes.size(); ++i) {
    Node& n   = nodes[i];
    auto& src = skeleton->nodes[i];
    n.parentId  = src.parent;
    n.transform = src.tr;
    }

  bindAttachIds(nodes, attach, skeleton.get());

  for(auto& i:nodes)
    if(i.parentId<nodes.size())
      nodes[i.parentId].hasChild=true;

  size_t subCount=0;
  for(auto& i:nodes)
    if(i.attachId<attach.size()) {
      attach[i.attachId].hasNode = true;
      subCount+=attach[i.attachId].sub.size();
      }
  for(auto& a:attach)
    if(!a.hasNode)
      subCount+=a.sub.size();
  submeshId.resize(subCount);

  subCount=0;
  for(auto& i:nodes) {
    i.submeshIdB = subCount;
    if(i.attachId<attach.size()) {
      auto& att = attach[i.attachId];
      for(size_t r=0; r<att.sub.size(); ++r) {
        if(att.sub[r].material.tex==nullptr && !Resources::isHeadless()) {
          if(!att.sub[r].texName.empty())
            Tempest::Log::e("no texture: ",att.sub[r].texName);
          continue;
          }
        submeshId[subCount].id    = i.attachId;
        submeshId[subCount].subId = r;
        subCount++;
        }
      }
    i.submeshIdE = subCount;
    }
  submeshId.resize(subCount);

  if(skeleton!=nullptr) {
    for(size_t i=0; i<skeleton->nodes.size(); ++i) {
      auto& n=skeleton->nodes[i];
      if(n.name.find("ZS_POS")==0) {
        Pos p;
        p.name      = n.name;
        p.node      = i;
        p.transform = n.tr;
        pos.push_back(p);
        }
      }
    }
  }

void ProtoMesh::shapeOfAttach(std::vector<std::vector<Tempest::Vec3>>&& pt) {
  // the shape for the hit zones: a rigid part at its bone...
  if(&pt!=&attachPoints)
    attachPoints = std::move(pt);
  nodePoints.resize(nodes.size());
  for(size_t i=0; i<nodes.size(); ++i)
    if(nodes[i].attachId<attachPoints.size())
      nodePoints[i] = attachPoints[nodes[i].attachId];
  }

void ProtoMesh::shapeOfSkin(const PackedMesh& pkg) {
  // Meshlet buffers contain padding. Retain only vertices referenced by the
  // actual index buffer, including seam normals used by the fatness shader.
  std::vector<uint8_t> used(pkg.verticesA.size(),0);
  for(const auto index:pkg.indices)
    if(index<pkg.verticesA.size() && used[index]==0) {
      used[index]=1;
      skinVertices.push_back(pkg.verticesA[index]);
      }
  // ...a skinned vertex at the bone it follows the most, in that bone's frame
  for(auto& v:pkg.verticesA) {
    int best = -1;
    for(int r=0; r<4; ++r)
      if(v.weights[r]>0.f && (best<0 || v.weights[r]>v.weights[best]))
        best = r;
    if(best<0)
      continue;
    // the bones of the skeleton it is put on (a body mesh comes without its own)
    if(v.boneId[best]>=nodePoints.size())
      nodePoints.resize(v.boneId[best]+1u);
    nodePoints[v.boneId[best]].emplace_back(v.pos[best][0],v.pos[best][1],v.pos[best][2]);
    }
  }

bool ProtoMesh::minSkinnedVertex(const Matrix4x4* worldBones,size_t count,const Matrix4x4& object,
                                float fatness,Vec3& point) const {
  if(worldBones==nullptr || count==0 || skinVertices.empty() || !std::isfinite(fatness))
    return false;
  Vec3 minimum;
  bool found=false;
  for(const auto& vertex:skinVertices) {
    Vec3 posed;
    float weight=0.f;
    for(size_t r=0;r<4;++r) {
      if(!std::isfinite(vertex.weights[r]) || vertex.weights[r]<0.f)
        return false;
      if(vertex.weights[r]==0.f)
        continue;
      if(vertex.boneId[r]>=count)
        return false;
      Vec3 part(vertex.pos[r][0],vertex.pos[r][1],vertex.pos[r][2]);
      worldBones[vertex.boneId[r]].project(part);
      posed+=part*vertex.weights[r];
      weight+=vertex.weights[r];
      }
    if(weight<=0.f)
      continue;
    Vec3 normal;
    normal.x=object.at(0,0)*vertex.norm[0]+object.at(1,0)*vertex.norm[1]+object.at(2,0)*vertex.norm[2];
    normal.y=object.at(0,1)*vertex.norm[0]+object.at(1,1)*vertex.norm[1]+object.at(2,1)*vertex.norm[2];
    normal.z=object.at(0,2)*vertex.norm[0]+object.at(1,2)*vertex.norm[1]+object.at(2,2)*vertex.norm[2];
    posed+=normal*(fatness*.5f);
    if(!std::isfinite(posed.x) || !std::isfinite(posed.y) || !std::isfinite(posed.z))
      return false;
    if(!found || posed.y<minimum.y) {
      minimum=posed;
      found=true;
      }
    }
  if(found)
    point=minimum;
  return found;
  }

bool ProtoMesh::fitsSkin(const Skeleton& target) const {
  for(const auto& skin:skined) {
    if(skin.bonesCount>target.nodes.size()) return false;
    if(!skin.rigFingerprint.empty() && skin.rigFingerprint!=target.rigFingerprint()) return false;
    }
  return true;
  }

size_t ProtoMesh::skinedNodesCount() const {
  size_t ret=0;
  for(auto& i:skined)
    ret+=i.sub.size();
  return ret;
  }

size_t ProtoMesh::findNode(std::string_view name, size_t def) const {
  if(skeleton==nullptr)
    return def;
  return skeleton->findNode(name,def);
  }

const Vec3* ProtoMesh::bbox() const {
  if(skeleton==nullptr)
    return bboxMesh;
  return skeleton->bbox;
  }

void ProtoMesh::setupScheme(std::string_view s) {
  auto sep = s.find("_");
  if(sep!=std::string::npos) {
    scheme = s.substr(0,sep);
    return;
    }
  sep = s.rfind(".");
  if(sep!=std::string::npos) {
    scheme = s.substr(0,sep);
    return;
    }
  scheme = s;
  }

size_t ProtoMesh::probeCpuBytes() const {
  size_t bytes=sizeof(*this)+skined.capacity()*sizeof(skined[0])+morph.capacity()*sizeof(morph[0])+
               attach.capacity()*sizeof(attach[0])+nodes.capacity()*sizeof(nodes[0])+submeshId.capacity()*sizeof(submeshId[0])+
               pos.capacity()*sizeof(pos[0])+points.capacity()*sizeof(points[0])+skinVertices.capacity()*sizeof(skinVertices[0]);
  for(const auto& m:morph) bytes+=m.name.size()+m.strength.capacity()*sizeof(float);
  for(const auto& skin:skined) bytes+=skin.sub.capacity()*sizeof(skin.sub[0])+skin.rigFingerprint.size();
  for(const auto& part:attach) bytes+=part.hullVertices.capacity()*sizeof(part.hullVertices[0]);
  for(const auto* lists:{&nodePoints,&attachPoints}) {
    bytes+=lists->capacity()*sizeof((*lists)[0]);
    for(const auto& list:*lists) bytes+=list.capacity()*sizeof(list[0]);
    }
  if(head!=nullptr)
    bytes+=head->cachedBytes();
  if(face!=nullptr)
    bytes+=face->cachedBytes();
  return bytes;
  }
