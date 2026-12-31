#include "visualobjects.h"
#include "visualobjects_internal.h"

#include <Tempest/Log>
#include <Tempest/Matrix4x4>
#include <Tempest/StorageBuffer>
#include <Tempest/Vec>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <span>
#include <unordered_set>
#include <utility>
#include <vector>

#include "frameprofile.h"
#include "graphics/clusterpagepool.h"
#include "graphics/drawbuckets.h"
#include "graphics/drawclusters.h"
#include "graphics/drawcommands.h"
#include "graphics/foliagebush.h"
#include "graphics/foliagetree.h"
#include "graphics/foliagewind.h"
#include "graphics/instancestorage.h"
#include "graphics/material.h"
#include "graphics/mesh/clusterpages.h"
#include "graphics/mesh/submesh/animmesh.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/mesh/submesh/staticmesh.h"
#include "graphics/mesh/texeldensity.h"
#include "graphics/meshlevels.h"
#include "graphics/rtscene.h"
#include "graphics/sceneglobals.h"
#include "graphics/shaders.h"
#include "graphics/treeboughasset.h"
#include "graphics/treelevelband.h"
#include "graphics/visbuffer.h"
#include "graphics/waterfalls.h"
#include "loadprobe.h"
#include "resources.h"

using namespace Tempest;

VisualObjects::BenchImpostors VisualObjects::benchImpostors = BenchImpostors::Auto;
VisualObjects::BenchShadowLevels VisualObjects::benchShadowLevels = BenchShadowLevels::Auto;
std::optional<float> VisualObjects::benchShadowNearPx;

bool VisualObjectsInternal::isVisBufferEligible(DrawCommands::Type type, const Material& mat,
                                                bool isGhost, uint32_t deformCount) {
  const bool movableOk = (type==DrawCommands::Movable && VisBuffer::movableVisBufferEnabled());
  const bool typeOk = (type==DrawCommands::Static) || movableOk ||
                      (type==DrawCommands::Landscape && VisBuffer::landscapeVisBufferEnabled());
  const bool alphaOk = (mat.alpha==Material::Solid) ||
                       (mat.alpha==Material::AlphaTest && (type==DrawCommands::Static || movableOk) &&
                        VisBuffer::alphaTestVisBufferEnabled() &&
                        mat.antitile==Material::Antitile::Off && !mat.hasProjection() && !mat.parallax.enabled());
  if(!typeOk || !alphaOk || isGhost || deformCount!=0u)
    return false;
  if(mat.hair || mat.strand || mat.eye || mat.skin || mat.hasWrinkle() || mat.hasDetailNormal() ||
     mat.sheen>0.f || mat.aquaticFlora!=0 || mat.waterfallKind!=Waterfalls::Kind::None)
    return false;
  if(mat.foliage.on || mat.twoSided!=Material::TwoSided::Off)
    return VisBuffer::treeVisBufferEnabled();
  return true;
  }

// Rebuild a dense sorted id cache from its membership set, only when membership changed. Sorted ids give the frame
// loops sequential access to objects[] (hardware prefetch) instead of scattered set nodes and random object slots.
void VisualObjectsInternal::refreshIds(const std::unordered_set<size_t>& set, std::vector<size_t>& ids, bool& dirty) {
  if(!dirty)
    return;
  ids.assign(set.begin(),set.end());
  std::sort(ids.begin(),ids.end());
  dirty = false;
  }

VisualObjects::VisualObjects(const SceneGlobals& scene, const std::pair<Vec3, Vec3>& bbox)
    : scene(scene), drawCmd(*this, bucketsMem, clustersMem, scene) {
  objectsMorph.reserve(1024);
  textureCensus.enabled=std::getenv("JIVAT_TEXTURE_DUMP")!=nullptr;
  }

void VisualObjects::invalidate(const StaticMesh& mesh) {
  assert(std::none_of(objects.pages.begin(),objects.pages.end(),[&](const auto& page) {
    return std::any_of(page.begin(),page.end(),[&](const Object& object) {
      return !object.isEmpty() && object.bucketId->staticMesh==&mesh;
      });
    }));
  bucketsMem.invalidate(mesh);
  }

void VisualObjects::updateInstance(size_t id, Matrix4x4* pos, bool skipClusterPos) {
  auto& obj = objects[id];
  if(obj.type==DrawCommands::Landscape)
    return;

  const auto& transform = pos==nullptr ? obj.pos : *pos;
  InstanceDesc d;
  d.setPosition(transform);
  d.animPtr = obj.animPtr | obj.rootSlope;
  // strands have no fatness: the slot holds how much wider a strand is drawn (vertex_process.glsl, BK_STRAND)
  d.fatness = obj.strandMeshlets>0 ? obj.strandWider : withBodyWet(obj.fatness*0.5f,obj.bodyWet);
  // The shader reads deformPtr + vboOffset*8 for vboOffset < deformCount: an object deformed from a later packed
  // vertex (its own range) starts that much before its storage (uint arithmetic wraps on both sides).
  const auto*    ds       = tryDeformState(obj);
  const uint32_t defCount = ds!=nullptr ? ds->deformCount : 0u;
  const uint32_t defFirst = ds!=nullptr ? ds->deformFirst : 0u;
  d.deformPtr   = ds!=nullptr ? ds->objDeform.offsetId<uint32_t>() - defFirst*8u : 0u;
  d.deformCount = defCount==0 ? 0u : defFirst+defCount;
  if(obj.type==DrawCommands::Animated && defCount==0)
    d.deformPtr = obj.wrinkleBits;
  else if(obj.sectorCrown && d.deformCount==0u && gpuWindEnabled())
    d.deformPtr = packGpuWind(asset::AnimationType::WIND_ALT,0.07f) | (1u<<24u); // sector anchored at ground level
  else if(canUseGpuWind(obj))
    d.deformPtr = packGpuWind(obj.wind, obj.windIntensity);
  auto* band = tryBandState(obj);
  if(band!=nullptr && band->bandCluster!=uint32_t(-1) && defCount==0) {
    // a static tree's level band: the deform slot, then the second instance of the coarser side
    d.deformPtr = band->bandWord;
    obj.objInstance.set(&d, 0, sizeof(d));
    d.deformPtr = band->bandWord==0 ? 0 : band->bandWord | TreeLevelBand::Coarse;
    band->bandInstance.set(&d, 0, sizeof(d));
    } else {
    obj.objInstance.set(&d, 0, sizeof(d));
    }
  if(obj.type==DrawCommands::Static && obj.bucketId->staticMesh->treeBough && TreeBough::cpuEnabled())
    drawCmd.setBoughTransform(obj.clusterId,transform);

  if(!obj.sectorCrown && obj.type==DrawCommands::Static && obj.pagedInstanceId!=uint32_t(-1) && obj.bucketId->staticMesh->pagedAsset!=nullptr) {
    const auto& asset = *obj.bucketId->staticMesh->pagedAsset;
    if(asset.hasTreeRig && asset.crownRadiusCm!=0) {
      // The offline radius encloses every page and the full wind envelope.
      const Vec3 a(transform[0][0],transform[0][1],transform[0][2]);
      const Vec3 b(transform[1][0],transform[1][1],transform[1][2]);
      const Vec3 c(transform[2][0],transform[2][1],transform[2][2]);
      const float ab = std::abs(Vec3::dotProduct(a,b));
      const float bc = std::abs(Vec3::dotProduct(b,c));
      const float ac = std::abs(Vec3::dotProduct(a,c));
      const float scale = std::sqrt(std::max({Vec3::dotProduct(a,a)+ab+ac,
                                              Vec3::dotProduct(b,b)+ab+bc,
                                              Vec3::dotProduct(c,c)+ac+bc}));
      const float r = d.deformPtr==0 && (d.animPtr & ~MeshLevels::CanopyVertexNormal)==0 && d.fatness==0.f ? scale*float(asset.crownRadiusCm)+2.f : 0.f;
      ClusterPagePool::inst().setTreeBound(obj.pagedInstanceId,Vec4(transform[3][0],transform[3][1],transform[3][2],r));
      }
    }

  if(obj.clusterLod) {
    // The same conservative scale as clusterLodScale in cluster_lod.glsl.
    const Vec3 x(transform[0][0],transform[0][1],transform[0][2]);
    const Vec3 y(transform[1][0],transform[1][1],transform[1][2]);
    const Vec3 z(transform[2][0],transform[2][1],transform[2][2]);
    const float xy = std::abs(Vec3::dotProduct(x,y));
    const float yz = std::abs(Vec3::dotProduct(y,z));
    const float zx = std::abs(Vec3::dotProduct(z,x));
    const float scale = std::sqrt(std::max({Vec3::dotProduct(x,x)+xy+zx,
                                           Vec3::dotProduct(y,y)+yz+xy,
                                           Vec3::dotProduct(z,z)+zx+yz}));
    const auto& spheres = obj.bucketId->staticMesh->meshletSpheres;
    const auto first = obj.iboOff/PackedMesh::MaxInd;
    uint32_t dirtyFirst = UINT32_MAX;
    uint32_t dirtyLast  = 0;
    for(uint32_t i=0; i<obj.clusterCount; ++i) {
      const auto& sphere = spheres[first+i];
      Vec4 point(sphere.x,sphere.y,sphere.z,1.f);
      transform.project(point);
      const Vec3 center(point.x,point.y,point.z);
      const float radius = (sphere.w+std::abs(d.fatness))*scale;
      auto& cluster = clustersMem[obj.clusterId+i];
      if(cluster.pos!=center || cluster.r!=radius) {
        cluster.pos = center;
        cluster.r   = radius;
        if(dirtyFirst == UINT32_MAX)
          dirtyFirst = i;
        dirtyLast = i;
        }
      }
    if(dirtyFirst != UINT32_MAX)
      clustersMem.markClusters(obj.clusterId + dirtyFirst, size_t(dirtyLast - dirtyFirst) + 1);
    return;
    }

  if(skipClusterPos)
    return;

  auto cId  = obj.clusterId;
  auto npos = Vec3(obj.pos[3][0], obj.pos[3][1], obj.pos[3][2]);
  if(clustersMem[cId].pos != npos) {
    clustersMem[cId].pos = npos;
    clustersMem.markClusters(cId);
    }
  if(band!=nullptr && band->bandCluster!=uint32_t(-1) && clustersMem[band->bandCluster].pos!=npos) {
    clustersMem[band->bandCluster].pos = npos;
    clustersMem.markClusters(band->bandCluster);
    }
  }

VisualObjects::MorphState& VisualObjects::ensureMorphState(Object& obj) {
  auto& ms = coldPools.morph.getOrAlloc(obj.morphSlot);
  if(ms.objMorphAnim.isEmpty()) {
    ms.objMorphAnim = instanceMem.alloc(sizeof(MorphDesc)*MaxMorphLayers);
    const uint32_t ptr = ms.objMorphAnim.offsetId<MorphDesc>();
    if(obj.animPtr!=ptr) {
      obj.animPtr = ptr;
      if(!obj.objInstance.isEmpty())
        obj.objInstance.set(&ptr, offsetof(InstanceDesc,animPtr), sizeof(ptr));
      }
    const MorphData d = {};
    ms.objMorphAnim.set(&d, 0, sizeof(d));
    }
  return ms;
  }

VisualObjects::Item VisualObjects::get(const StaticMesh& mesh, const Material& mat,
                                       size_t iboOff, size_t iboLen,
                                       bool staticDraw, uint32_t subIndex, const Matrix4x4* placement,
                                       const ClusterPageAsset* sector, uint32_t materialCapacity) {
  LoadProbe::Vobs::Scope probe("draw_instance");
  LoadProbe::Publication::Scope draw(&LoadProbe::Publication::draw);
  std::lock_guard<std::recursive_mutex> guard(textureSync);
  // return Item();
  // 64x64 meshlets
  assert(iboOff%PackedMesh::MaxInd==0);
  assert(iboLen%PackedMesh::MaxInd==0);

  if(mat.tex==nullptr) {
    Log::e("no texture?!");
    return VisualObjects::Item();
    }
  auto         type = (staticDraw ? DrawCommands::Static : DrawCommands::Movable);
  const size_t id     = implAlloc();

  Object& obj = objects[id];

  if(mesh.morph.anim!=nullptr) {
    type = DrawCommands::Morph;
    }

  obj.type      = type;
  obj.iboOff    = uint32_t(iboOff);
  obj.iboLen    = uint32_t(iboLen);
  auto* batch=placement && type==DrawCommands::Static ? staticBatch : nullptr;
  // The streamed path passes the immutable submesh material itself. Variants
  // and temporary copies still require the regular value-based lookup.
  const bool canonical=batch && subIndex<mesh.sub.size() && &mesh.sub[subIndex].material==&mat &&
                       mesh.sub[subIndex].iboOffset==iboOff && mesh.sub[subIndex].iboLength==iboLen;
  size_t slot=0;
  const Object* previous=nullptr;
  if(canonical) {
    slot=(reinterpret_cast<uintptr_t>(&mat)>>4)%batch->lookup.size();
    const auto hit=batch->lookup[slot];
    if(hit && batch->sources[hit-1]==&mat)
      previous=&objects[batch->ids[hit-1]];
    }
  if(type==DrawCommands::Movable && mat.hasProjection())
    obj.bucketId = bucketsMem.alloc(mat.forMovable(),mesh);
  else
    obj.bucketId = previous ? previous->bucketId.share() : bucketsMem.alloc(mat,mesh);
  uint32_t pagedSubIndex = uint32_t(-1);
  if(mesh.pagedAsset!=nullptr && (obj.type==DrawCommands::Static || obj.type==DrawCommands::Movable)) {
    if(subIndex < mesh.pagedAsset->submeshMaxClusters.size()) {
      pagedSubIndex = subIndex;
      } else {
      for(size_t si=0; si<mesh.sub.size() && si<mesh.pagedAsset->submeshMaxClusters.size(); ++si) {
        if(mesh.sub[si].iboOffset==iboOff && mesh.sub[si].iboLength==iboLen) {
          pagedSubIndex = uint32_t(si);
          break;
          }
        }
      }
    }
  if(type==DrawCommands::Static) {
    auto& command = obj.bucketId->staticCommand;
    if(command==uint16_t(-1))
      command = drawCmd.commandId(mat, type, obj.bucketId.toInt());
    obj.cmdId = command;
    } else {
    obj.cmdId = drawCmd.commandId(obj.bucketId->mat, type, obj.bucketId.toInt());
    }
  const bool usePaged = pagedSubIndex!=uint32_t(-1) && obj.cmdId!=uint16_t(-1);
  obj.alpha     = mat.alpha;

  if(obj.isEmpty())
    return Item(); // null command

  obj.objInstance = batch ? batch->allocate() : instanceMem.alloc(sizeof(InstanceDesc));
  const auto instanceId = obj.objInstance.offsetId<InstanceDesc>();
  if(usePaged) {
    obj.pagedMainCmdId      = obj.cmdId;
    const auto& pages = sector!=nullptr ? *sector : *mesh.pagedAsset;
    // An individually rigged member uses its own pages and wind pose.
    obj.sectorCrown = sector!=nullptr && !pages.hasTreeRig;
    if(obj.sectorCrown)
      drawCmd.setStreamingPayload();
    obj.pagedPayloadReserve = materialCapacity!=0 ? materialCapacity : pages.submeshMaxClusters[pagedSubIndex];
    // Only the sector probe opts into a bounded fallback reservation.
    if(materialCapacity!=0 || sector!=nullptr)
      obj.pagedPayloadReserve = std::min(obj.pagedPayloadReserve,128u);
    drawCmd.addClusters(obj.pagedMainCmdId, obj.pagedPayloadReserve);
    const bool visEligible = VisualObjectsInternal::isVisBufferEligible(obj.type, obj.bucketId->mat, mat.isGhost, 0u);
    obj.pagedInstanceId     = ClusterPagePool::inst().addInstance(
        this, pages, instanceId, obj.bucketId.toInt(), obj.pagedMainCmdId, pagedSubIndex, false,
        visEligible);
    }
  const auto firstMeshlet = iboOff/PackedMesh::MaxInd;
  const auto meshletCount = iboLen/PackedMesh::MaxInd;
  if(meshletCount>0 && !mesh.clusterLevels.empty()) {
    assert(firstMeshlet+meshletCount<=mesh.clusterLevels.size());
    assert(mesh.clusterLevels.size()==mesh.meshletSpheres.size());
    obj.clusterLod = true;
    obj.clusterCount = uint32_t(meshletCount);
    const auto levels = std::span(mesh.clusterLevels).subspan(firstMeshlet,meshletCount);
    obj.clusterId = clusterId(nullptr, firstMeshlet, meshletCount, obj.bucketId.toInt(), obj.cmdId, levels, instanceId);
    } else {
    obj.clusterId = clusterId(*obj.bucketId, firstMeshlet, meshletCount, obj.bucketId.toInt(), obj.cmdId);
    clustersMem[obj.clusterId].instanceId = instanceId;
    if(usePaged) {
      clustersMem[obj.clusterId].meshletCount = 0u;
      clustersMem.markClusters(obj.clusterId);
      }
    }
  if(type==DrawCommands::Static && FoliageTree::isFading(mat.foliage) &&
     (!usePaged || !VisualObjectsInternal::isVisBufferEligible(obj.type, mat, mat.isGhost, 0u))) {
    for(uint32_t i=0; i<obj.clusterCount; ++i)
      clustersMem.setHistoryStatic(obj.clusterId+i);
    }
  if(MeshLevels::vsmFrameStatsEnabled() &&
     std::ranges::any_of(mesh.sub, [](const auto& sub) { return FoliageTree::isTree(sub.material.foliage); })) {
    for(uint32_t i=0; i<obj.clusterCount; ++i) {
      auto sc = clustersMem.shadow(obj.clusterId+i);
      sc.commandId |= DrawClusters::ShadowVisual;
      clustersMem.setShadow(obj.clusterId+i, sc);
      }
    }

  obj.textureCategory=staticDraw ? ResourceTypes::TextureCategory::Static : ResourceTypes::TextureCategory::Dynamic;
  // The submesh's density, measured when the mesh was loaded; a slice that matches none keeps the whole chain.
  obj.textureMeasured=true;
  TexelDensity prevLocal;
  bool         hasPrevLocal=false;
  if(previous) {
    if(const auto* prevTex=tryTextureState(*previous); prevTex!=nullptr && prevTex->textureLocalInitialized) {
      prevLocal=prevTex->textureLocal;
      hasPrevLocal=true;
      }
    }
  {
  FrameProfile::Scope timing(FrameProfile::Zone::TextureDemand);
  // Publish a streamed static directly at its destination. Registering it at
  // the origin first would enqueue a second, transient texture request.
  if(placement) {
    assert(staticDraw);
    obj.posStamp = obj.pos==*placement ? 0u : 1u;
    obj.pos = *placement;
    auto& tex=ensureTextureState(obj, hasPrevLocal ? &prevLocal : nullptr);
    tex.texturePosition = Vec3(obj.pos[3][0],obj.pos[3][1],obj.pos[3][2]);
    ++textureCensus.placements;
    placeTexture(obj);
    }
  if(!batch) updateTextureDemand(id, nullptr, hasPrevLocal ? &prevLocal : nullptr);
  }
  if(mat.strand) {
    obj.strandMeshlets = uint32_t(iboLen/PackedMesh::MaxInd);
    obj.strandWider    = 1;
    objectsStrand.insert(id);
    }
  if(FoliageTree::isFading(mat.foliage) &&
     (FoliageWind::moves(FoliageWind::pack(mat.foliage,FoliageWind::enabled())) || FoliageBush::isBush(mat.foliage))) {
    obj.tree     = true;
    obj.treeFade = FoliageTree::fadeCode(FoliageTree::Fade());
    objectsTree.insert(id);
    treeIdsDirty = true;
    }
  // levels of detail (meshlevels.h): the cluster draws its submesh's slice of the level the main view picks,
  // or a standalone/cluster-LOD static mesh switches between its 3D geometry and its far impostor card
  const bool hasDiscreteLevels = !obj.clusterLod && !mesh.levels.empty() && type!=DrawCommands::Morph;
  const bool hasDirectImpostor = type==DrawCommands::Static && mesh.levels.empty() && mesh.impostor.px>0.f;
  if(hasDiscreteLevels || hasDirectImpostor) {
    size_t matchedSub = size_t(-1);
    if(subIndex < mesh.sub.size() && subIndex < NoLevels) {
      matchedSub = subIndex;
      } else {
      for(size_t i=0; i<mesh.sub.size() && i<NoLevels; ++i)
        if(mesh.sub[i].iboOffset==iboOff && mesh.sub[i].iboLength==iboLen) {
          matchedSub = i;
          break;
          }
      }
    if(matchedSub!=size_t(-1)) {
      obj.levelSub = uint8_t(matchedSub);
      objectsLevels.insert(id);
      levelsIdsDirty = true;
      if(type==DrawCommands::Static && mesh.impostor.px>0.f && obj.pagedInstanceId==uint32_t(-1))
        setImpostorShadow(obj, true);
      }
    }

  if(type==DrawCommands::Static && mesh.treeBough && !obj.clusterLod) {
    const auto& source = mesh.sub[mesh.treeBough->sourceSub];
    if(source.iboOffset==iboOff && source.iboLength==iboLen)
      drawCmd.addBough(mesh,obj.clusterId,obj.cmdId,obj.impostorShadowCmd,uint32_t(firstMeshlet),uint32_t(meshletCount));
    if(obj.levelSub!=NoLevels)
      allocLevelBand(obj);
    }

  if(type==DrawCommands::Morph) {
    ensureMorphState(obj);
    }

  if(obj.alpha==Material::Water) {
    objectsWater.insert(id);
    waterIdsDirty = true;
    }
  if(batch) {
    if(canonical) {
      batch->sources[batch->size]=&mat;
      batch->lookup[slot]=uint8_t(batch->size+1);
      }
    batch->ids[batch->size++]=id;
    if(batch->size==batch->ids.size()) batch->activate();
    return Item(*this,id);
    }
  updateInstance(id);
  updateRtAs(id);
  if(type==DrawCommands::Movable) {
    // Movable objects (NPC items, weapons, mugs, loot, doors) always render in DynamicOverlay so
    // frequent NPC routine item attach/detach never invalidates the static VSM sun/omni caches.
    obj.vsmDynamic = true;
    for(uint32_t i=0; i<obj.clusterCount; ++i)
      clustersMem[obj.clusterId+i].pad[0] |= 1u;
    if(obj.clusterCount>0)
      clustersMem.markClusters(obj.clusterId, obj.clusterCount);
    if(obj.pagedInstanceId!=uint32_t(-1))
      ClusterPagePool::inst().setInstanceDynamic(obj.pagedInstanceId, true);
    }
  else if(type==DrawCommands::Static) {
    bumpVsmStaticRev();
    }
  return Item(*this, id);
  }

VisualObjects::Item VisualObjects::get(const AnimMesh& mesh, const Material& mat,
                                       size_t iboOff, size_t iboLen,
                                       const InstanceStorage::Id& anim) {
  LoadProbe::Vobs::Scope probe("draw_instance");
  std::lock_guard<std::recursive_mutex> guard(textureSync);
  // return Item();
  // 64x64 meshlets
  assert(iboOff%PackedMesh::MaxInd==0);
  assert(iboLen%PackedMesh::MaxInd==0);

  if(mat.tex==nullptr) {
    Log::e("no texture?!");
    return VisualObjects::Item();
    }

  const size_t id = implAlloc();

  Object& obj = objects[id];

  obj.type      = DrawCommands::Type::Animated;
  obj.iboOff    = uint32_t(iboOff);
  obj.iboLen    = uint32_t(iboLen);
  obj.bucketId  = bucketsMem.alloc(mat, mesh);
  obj.cmdId     = drawCmd.commandId(mat, obj.type, obj.bucketId.toInt());
  obj.clusterId = clusterId(*obj.bucketId, iboOff/PackedMesh::MaxInd, iboLen/PackedMesh::MaxInd, obj.bucketId.toInt(), obj.cmdId);
  obj.alpha     = mat.alpha;

  if(obj.isEmpty())
    return Item(); // null command
  // The submesh's density in the bind pose is resolved lazily only if promoted to a spatial/static owner.
  obj.textureMeasured=true;
  { FrameProfile::Scope timing(FrameProfile::Zone::TextureDemand); updateTextureDemand(id); }
  obj.animPtr     = anim.offsetId<Matrix4x4>();
  obj.objInstance = instanceMem.alloc(sizeof(InstanceDesc));
  clustersMem[obj.clusterId].instanceId = obj.objInstance.offsetId<InstanceDesc>();

  if(obj.alpha==Material::Water) {
    objectsWater.insert(id);
    waterIdsDirty = true;
    }
  updateInstance(id);
  updateRtAs(id);
  return Item(*this, id);
  }

// Landscape::init uses world-space spheres and the identity transform. Include every level in the slice.
static bool includeVsmLandscape(VisualObjects::VsmChanges& changes, const Material& mat,
                                const PackedMesh::Cluster* clusters, size_t count) {
  if(clusters==nullptr || count==0 || mat.alpha!=Material::Solid || mat.isGhost || mat.isAlphaTestRequired() ||
     mat.hasFrameAnimation() || mat.hasUvAnimation() || mat.displacement.enabled() || mat.waveMaxAmplitude!=0.f ||
     mat.foliage.on || mat.aquaticFlora!=0 || mat.waterfallKind!=Waterfalls::Kind::None)
    return false;

  for(size_t i=0; i<count; ++i) {
    const auto& c = clusters[i];
    if(!std::isfinite(c.r) || c.r<=0.f)
      return false;
    const double p[] = {c.pos.x, c.pos.y, c.pos.z};
    for(size_t j=0; j<3; ++j) {
      if(!std::isfinite(p[j]))
        return false;
      changes.lo[j] = changes.hasBounds ? std::min(changes.lo[j], p[j]-c.r) : p[j]-c.r;
      changes.hi[j] = changes.hasBounds ? std::max(changes.hi[j], p[j]+c.r) : p[j]+c.r;
      }
    changes.hasBounds = true;
    }
  return true;
  }

VisualObjects::VsmChanges VisualObjects::takeVsmChanges() const {
  std::lock_guard<std::recursive_mutex> guard(textureSync);
  const uint64_t rev = vsmStaticRev();
  // The first read and any untracked change break the sequence, even between two landscape additions.
  const auto delta = pendingVsm.rev==rev ? pendingVsm : VsmChanges{pendingVsm.from, rev, true};
  pendingVsm = {rev, rev};
  return delta;
  }

VisualObjects::Item VisualObjects::get(const StaticMesh& mesh, const Material& mat,
                                       size_t iboOff, size_t iboLen, const PackedMesh::Cluster* cluster,
                                       DrawCommands::Type type, const Vec3* texturePosition, const TexelDensity* texel,
                                       std::span<const PackedMesh::ClusterLevel> levels, uint32_t pagedMaterial, bool deferLandscapeDemand) {
  LoadProbe::Vobs::Scope probe("draw_instance");
  std::lock_guard<std::recursive_mutex> guard(textureSync);
  // return Item();
  // 64x64 meshlets
  assert(iboOff%PackedMesh::MaxInd==0);
  assert(iboLen%PackedMesh::MaxInd==0);

  const size_t id = implAlloc();

  Object& obj = objects[id];

  obj.type      = DrawCommands::Type::Landscape;
  obj.iboOff    = uint32_t(iboOff);
  obj.iboLen    = uint32_t(iboLen);
  obj.bucketId  = bucketsMem.alloc(mat, mesh);
  obj.cmdId     = drawCmd.commandId(mat, type, obj.bucketId.toInt());
  const bool usePagedLandscape = (type==DrawCommands::Landscape && mesh.pagedAsset!=nullptr &&
                                  pagedMaterial!=uint32_t(-1) && obj.cmdId!=uint16_t(-1) &&
                                  VisualObjectsInternal::isVisBufferEligible(type, mat, mat.isGhost, 0u) &&
                                  ClusterPagePool::enabled());
  if(usePagedLandscape) {
    const uint32_t meshletCount = uint32_t(iboLen/PackedMesh::MaxInd);
    drawCmd.addClusters(obj.cmdId, meshletCount);
    const uint32_t maxPaged = pagedMaterial < mesh.pagedAsset->submeshMaxClusters.size()
                                  ? mesh.pagedAsset->submeshMaxClusters[pagedMaterial] : 0u;
    if(maxPaged > meshletCount) {
      obj.pagedMainCmdId      = obj.cmdId;
      obj.pagedPayloadReserve = maxPaged - meshletCount;
      drawCmd.addClusters(obj.pagedMainCmdId, obj.pagedPayloadReserve);
      }
    obj.clusterCount    = 0u;
    obj.clusterId       = uint32_t(-1);
    obj.pagedInstanceId = ClusterPagePool::inst().addInstance(
        this, *mesh.pagedAsset, ClusterPages::InvalidIndex, obj.bucketId.toInt(), obj.cmdId, pagedMaterial,
        /*isLandscape=*/true, /*visBufferEligible=*/true);
    } else {
    obj.clusterCount = uint32_t(iboLen/PackedMesh::MaxInd);
    obj.clusterId = clusterId(cluster, mesh.firstMeshlet()+iboOff/PackedMesh::MaxInd, obj.clusterCount,
                             obj.bucketId.toInt(), obj.cmdId, levels);
    }
  obj.alpha     = mat.alpha;

  if(obj.isEmpty())
    return Item(); // null command
  obj.textureCategory=ResourceTypes::TextureCategory::Landscape;
  obj.textureChunkedLandscape=texturePosition!=nullptr;
  if(texturePosition) {
    auto& tex=coldPools.texture.getOrAlloc(obj.textureStateSlot);
    tex.texturePosition=*texturePosition;
    if(texel) {
      obj.textureMeasured=true;
      tex.texturePlaced=true;
      tex.textureLocal=*texel;
      tex.textureLocal.uvPerMetre=mat.textureUvPerMetre(tex.textureLocal.uvPerMetre,mesh.morph.anim!=nullptr);
      tex.textureTexel=tex.textureLocal;
      tex.textureLocalInitialized=true;
      }
    }
  if(obj.alpha==Material::Water) {
    objectsWater.insert(id);
    waterIdsDirty = true;
    }
  if(!deferLandscapeDemand) {
    FrameProfile::Scope timing(FrameProfile::Zone::TextureDemand);
    updateTextureDemand(id);
    }
  updateRtAs(id);
  if(type==DrawCommands::Landscape || type==DrawCommands::Static || type==DrawCommands::Movable) {
    const uint64_t before = bumpVsmStaticRev();
    if(pendingVsm.rev==before && type==DrawCommands::Landscape && obj.textureChunkedLandscape && !usePagedLandscape) {
      const bool water = mat.alpha==Material::Water && drawCmd[obj.cmdId].pVsm==nullptr;
      if(water || (mesh.morph.anim==nullptr && iboOff%PackedMesh::MaxInd==0 && iboLen%PackedMesh::MaxInd==0 &&
                   includeVsmLandscape(pendingVsm, mat, cluster, iboLen/PackedMesh::MaxInd)))
        ++pendingVsm.rev;
      }
    }
  return Item(*this, id);
  }

size_t VisualObjects::implAlloc() {
  while(!objectsFree.empty()) {
    const size_t id = objectsFree.back();
    objectsFree.pop_back();
    if(id<objects.size() && objects[id].isEmpty())
      return id;
    }

  return objects.append();
  }

size_t VisualObjects::ObjectSlots::append() {
  if(count%PageSize==0) {
    LoadProbe::Publication::Scope grow(&LoadProbe::Publication::grow);
    std::vector<Object> page;
    page.reserve(PageSize);
    pages.push_back(std::move(page));
    }
  pages.back().emplace_back();
  return count++;
  }

void VisualObjects::ObjectSlots::trim() {
  while(count && pages.back().back().isEmpty()) {
    pages.back().pop_back();
    --count;
    if(pages.back().empty())
      pages.pop_back();
    }
  }

void VisualObjects::free(size_t id) {
  FrameProfile::Scope timing(FrameProfile::Zone::TextureDemand);
  std::lock_guard<std::recursive_mutex> guard(textureSync);
  if(staticBatch) staticBatch->activate();
  Object& obj = objects[id];
  if(obj.retained) --retainedDraws;
  setTextureDemand(obj,false);
  unscheduleTexture(obj);
  detachTextureChunk(obj);
  timing.finish();

  const uint32_t meshletCount = (obj.iboLen/PackedMesh::MaxInd);

  if(!obj.vsmDynamic &&
     (obj.type==DrawCommands::Landscape || obj.type==DrawCommands::Static || obj.type==DrawCommands::Movable))
    bumpVsmStaticRev();
  drawCmd.addClusters(obj.cmdId, -meshletCount);
  if(obj.pagedInstanceId!=uint32_t(-1))
    ClusterPagePool::inst().removeInstance(obj.pagedInstanceId);
  if(obj.pagedMainCmdId!=uint16_t(-1) && obj.pagedPayloadReserve>0)
    drawCmd.addClusters(obj.pagedMainCmdId, -obj.pagedPayloadReserve);
  if(obj.impostorShadowCmd!=uint16_t(-1))
    setImpostorShadow(obj, false);
  if(obj.clusterCount>0 && obj.clusterId!=uint32_t(-1)) {
    drawCmd.removeBough(obj.clusterId);
    freeLevelBand(obj);
    clustersMem.free(obj.clusterId, obj.clusterCount);
    }
  if(Shaders::options().doRtScene) {
    // the slot goes at the next frame; a reused id is marked again by its new object
    std::lock_guard<std::mutex> guard(rtSync);
    if(obj.rtSlot!=RtScene::NoSlot)
      rtFreed.push_back(obj.rtSlot);
    }

  if(objectsWind.erase(id) > 0)
    windEntriesDirty = true;
  if(obj.type==DrawCommands::Morph)
    objectsMorph.erase(id);
  if(obj.strandMeshlets>0)
    objectsStrand.erase(id);
  if(obj.tree) {
    objectsTree.erase(id);
    treeIdsDirty = true;
    }
  if(obj.levelSub!=NoLevels) {
    objectsLevels.erase(id);
    levelsIdsDirty = true;
    }
  if(obj.alpha==Material::Water) {
    objectsWater.erase(id);
    waterIdsDirty = true;
    }

  freeLevelBand(obj);
  freeMorphState(obj);
  freeDeformState(obj);
  freeTextureState(obj);

  obj = Object();
  objects.trim();
  if(objects.size()==0) {
    objectsFree.clear();
    coldPools.clear();
    assert(coldPools.empty());
    }
  else if(id<objects.size()) {
    objectsFree.push_back(id);
    }
  }

InstanceStorage::Id VisualObjects::alloc(size_t size) {
  return instanceMem.alloc(size);
  }

bool VisualObjects::realloc(InstanceStorage::Id& id, size_t size) {
  return instanceMem.realloc(id, size);
  }

const Tempest::StorageBuffer& VisualObjects::instanceSsbo() const {
  return instanceMem.ssbo();
  }

const Tempest::StorageBuffer& VisualObjects::instanceSsboPrev() const {
  return instanceMem.ssboPrev();
  }

void VisualObjects::setInstanceHistory(bool enabled) {
  instanceMem.setHistory(enabled);
  }

uint32_t VisualObjects::clusterId(const PackedMesh::Cluster* cx, size_t firstMeshlet, size_t meshletCount, uint32_t bucketId,
                                  uint16_t commandId, std::span<const PackedMesh::ClusterLevel> levels, uint32_t instanceId) {
  if(commandId==uint16_t(-1))
    return uint32_t(-1);

  const auto ret = clustersMem.alloc(cx, firstMeshlet, meshletCount, bucketId, commandId, levels, instanceId);
  drawCmd.addClusters(commandId, uint32_t(meshletCount));
  return uint32_t(ret);
  }

uint32_t VisualObjects::clusterId(const DrawBuckets::Bucket& bucket, size_t firstMeshlet, size_t meshletCount, uint32_t bucketId, uint16_t commandId) {
  if(commandId==uint16_t(-1))
    return uint32_t(-1);

  const auto ret = clustersMem.alloc(bucket, firstMeshlet, meshletCount, bucketId, commandId);
  drawCmd.addClusters(commandId, uint32_t(meshletCount));
  return uint32_t(ret);
  }

void VisualObjects::setAsGhost(size_t id, bool g) {
  auto& obj= objects[id];
  if(obj.isGhost==g)
    return;

  auto& bx  = *obj.bucketId;
  auto& cx  = drawCmd[obj.cmdId];
  auto  mat = bx.mat;

  const uint32_t meshletCount = (obj.iboLen/PackedMesh::MaxInd);
  if(!obj.vsmDynamic &&
     (obj.type==DrawCommands::Landscape || obj.type==DrawCommands::Static || obj.type==DrawCommands::Movable))
    bumpVsmStaticRev();
  drawCmd.addClusters(obj.cmdId, -meshletCount);
  if(obj.impostorShadowCmd!=uint16_t(-1))
    setImpostorShadow(obj, false);

  mat.alpha       = g ? Material::Ghost : obj.alpha;
  obj.isGhost     = g;
  obj.level       = {};
  obj.shadowLevel = 0;
  obj.lodKey      = 0;
  obj.lodLoSq     = 1.f;
  obj.lodHiSq     = 0.f;
  ++obj.posStamp; // the level cache's shadow path changed
  if(obj.levelSub!=NoLevels && !levelsIdsDirty)
    levelEntries[obj.levelEntry].invalidateInterval();

  if(bx.staticMesh!=nullptr)
    obj.bucketId = bucketsMem.alloc(mat, *bx.staticMesh); else
    obj.bucketId = bucketsMem.alloc(mat, *bx.animMesh);

  obj.cmdId = drawCmd.commandId(mat, cx.type, obj.bucketId.toInt());
  drawCmd.addClusters(obj.cmdId, +meshletCount);
  if(obj.pagedInstanceId!=uint32_t(-1)) {
    if(obj.pagedMainCmdId!=uint16_t(-1) && obj.pagedPayloadReserve>0)
      drawCmd.addClusters(obj.pagedMainCmdId, -obj.pagedPayloadReserve);
    obj.pagedMainCmdId = obj.cmdId;
    if(obj.pagedMainCmdId!=uint16_t(-1) && obj.pagedPayloadReserve>0)
      drawCmd.addClusters(obj.pagedMainCmdId, +obj.pagedPayloadReserve);
    ClusterPagePool::inst().updateInstanceBinding(obj.pagedInstanceId, obj.bucketId.toInt(), obj.pagedMainCmdId);
    const bool visEligible = VisualObjectsInternal::isVisBufferEligible(obj.type, mat, g, coldPools.deformCount(obj));
    ClusterPagePool::inst().setInstanceVisBuffer(obj.pagedInstanceId, visEligible);
    ClusterPagePool::inst().setInstanceShadowOnly(obj.pagedInstanceId, false);
    }
  if(!g && obj.type==DrawCommands::Static && obj.levelSub!=NoLevels &&
     obj.bucketId->staticMesh->impostor.px>0.f && obj.pagedInstanceId==uint32_t(-1))
    setImpostorShadow(obj, true);

  for(size_t i=0; i<obj.clusterCount; ++i) {
    clustersMem[obj.clusterId + i].commandId = obj.cmdId;
    clustersMem[obj.clusterId + i].bucketId  = obj.bucketId.toInt();
    if(obj.pagedInstanceId!=uint32_t(-1))
      clustersMem[obj.clusterId + i].meshletCount = 0u;
    }
  clustersMem.markClusters(obj.clusterId,obj.clusterCount);
  updateRtAs(id); // a ghost leaves the ray scene
  }

std::pair<uint32_t,uint32_t> VisualObjects::drawnMeshlets(Object& obj) {
  const uint32_t first = obj.iboOff/PackedMesh::MaxInd;
  if(obj.strandMeshlets>0)
    return {first, obj.strandMeshlets};
  if(const auto* mesh = obj.bucketId->staticMesh)
    return mesh->levelMeshlets(obj.iboOff, obj.iboLen, obj.level.glb);
  return {first, obj.iboLen/PackedMesh::MaxInd};
  }

void VisualObjects::setImpostorShadow(Object& obj, bool enable) {
  const auto& mesh = *obj.bucketId->staticMesh;
  const auto count = obj.clusterLod ? obj.clusterCount
                                    : mesh.levelMeshlets(obj.iboOff, obj.iboLen, mesh.levels.size()).second;
  if(enable) {
    obj.impostorShadowCmd = drawCmd.commandId(obj.bucketId->mat, obj.type, obj.bucketId.toInt(), true);
    if(obj.impostorShadowCmd!=uint16_t(-1))
      drawCmd.addClusters(obj.impostorShadowCmd, count);
    } else {
    drawCmd.addClusters(obj.impostorShadowCmd, -count);
    obj.impostorShadowCmd = uint16_t(-1);
    }
  }
