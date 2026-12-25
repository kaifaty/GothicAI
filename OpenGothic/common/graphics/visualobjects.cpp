#include "visualobjects.h"
#include "gameservices.h"
#include "camera.h"

#include <Tempest/Log>
#include <Tempest/Painter>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cassert>
#include <cstdlib>

#include "graphics/mesh/submesh/animmesh.h"
#include "graphics/clusterpagepool.h"
#include "graphics/globalsopt.h"
#include "graphics/visbuffer.h"
#include "frameprofile.h"
#include "graphics/foliagefadeinterval.h"
#include "graphics/foliagebush.h"
#include "graphics/meshlevels.h"
#include "graphics/treeboughasset.h"
#include "graphics/treelevelband.h"
#include "graphics/hizoccluders.h"
#include <ostream>
#include "loadprobe.h"
#include "physics/worldwind.h"
#include "shaders.h"
#include "utils/workers.h"
#include <atomic>

using namespace Tempest;

VisualObjects::BenchImpostors VisualObjects::benchImpostors = BenchImpostors::Auto;
VisualObjects::BenchShadowLevels VisualObjects::benchShadowLevels = BenchShadowLevels::Auto;
std::optional<float> VisualObjects::benchShadowNearPx;

static RtScene::Category toRtCategory(DrawCommands::Type t) {
  switch (t) {
    case DrawCommands::Landscape: return RtScene::Landscape;
    case DrawCommands::Static:    return RtScene::Static;
    case DrawCommands::Movable:   return RtScene::Movable;
    case DrawCommands::Animated:  return RtScene::None;
    case DrawCommands::Pfx:       return RtScene::None;
    case DrawCommands::Morph:     return RtScene::None;
    }
  return RtScene::None;
  }

static bool isVisBufferEligible(DrawCommands::Type type, const Material& mat, bool isGhost, uint32_t deformCount) {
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
     mat.sheen>0.f || mat.isStreamBed || mat.aquaticFlora!=0 || mat.waterfallKind!=Waterfalls::Kind::None)
    return false;
  if(mat.foliage.on || mat.twoSided!=Material::TwoSided::Off)
    return VisBuffer::treeVisBufferEnabled();
  return true;
  }


struct VisualObjects::MorphDesc final {
  uint32_t indexOffset = 0;
  uint32_t sample0     = 0;
  uint32_t sample1     = 0;
  uint16_t alpha       = 0;
  uint16_t intensity   = 0;
  };

struct VisualObjects::MorphData {
  MorphDesc morph[Resources::MAX_MORPH_LAYERS];
  };

// Rebuild a dense sorted id cache from its membership set, only when membership changed. Sorted ids give the frame
// loops sequential access to objects[] (hardware prefetch) instead of scattered set nodes and random object slots.
static void refreshIds(const std::unordered_set<size_t>& set, std::vector<size_t>& ids, bool& dirty) {
  if(!dirty)
    return;
  ids.assign(set.begin(),set.end());
  std::sort(ids.begin(),ids.end());
  dirty = false;
  }


void VisualObjects::Item::setObjMatrix(const Tempest::Matrix4x4& pos) {
  setObjMatrix(pos,Vec3(pos[3][0],pos[3][1],pos[3][2]));
  }

void VisualObjects::Item::setObjMatrix(const Tempest::Matrix4x4& pos, const Vec3& texturePosition) {
  if(owner!=nullptr) {
    auto& obj = owner->objects[id];
    if(obj.pos==pos) {
      if(obj.textureCategory==Resources::TextureCategory::Static &&
         (!obj.texturePlaced || obj.texturePosition!=texturePosition))
        setTexturePosition(texturePosition);
      return;
      }
    owner->updateRtAs(id);
    ++obj.posStamp; // the level cache's selection inputs moved
    if(obj.type==DrawCommands::Static) {
      if(obj.posStamp==1u) {
        owner->bumpVsmStaticRev();
        }
      else if(!obj.vsmDynamic) {
        obj.vsmDynamic = true;
        for(uint32_t i=0; i<obj.clusterCount; ++i)
          owner->clustersMem[obj.clusterId+i].pad[0] |= 1u;
        if(obj.clusterCount>0)
          owner->clustersMem.markClusters(obj.clusterId, obj.clusterCount);
        if(obj.pagedInstanceId!=uint32_t(-1))
          ClusterPagePool::inst().setInstanceDynamic(obj.pagedInstanceId, true);
        owner->bumpVsmStaticRev();
        }
      }
    if(obj.wind!=asset::AnimationType::NONE && !owner->canUseGpuWind(obj))
      owner->windEntriesDirty = true;
    obj.pos = pos;
    if(obj.textureCategory==Resources::TextureCategory::Static)
      setTexturePosition(texturePosition);
    else if(obj.textureWorldOwner)
      owner->updateTextureScale(id);
    owner->updateInstance(id);
    }
  }

void VisualObjects::Item::setAsGhost(bool g) {
  if(owner!=nullptr) {
    owner->setAsGhost(id, g);
    }
  }

void VisualObjects::Item::setFatness(float f) {
  if(owner!=nullptr) {
    if(owner->objects[id].fatness == f)
      return;
    owner->objects[id].fatness = f;
    owner->updateInstance(id);
    }
  }

void VisualObjects::Item::setWind(asset::AnimationType m, float intensity) {
  if(owner==nullptr)
    return;

  if(intensity!=0 && m==asset::AnimationType::NONE)
    m = asset::AnimationType::WIND_ALT;

  if(intensity==0)
    m = asset::AnimationType::NONE;

  auto& obj = owner->objects[id];
  if(obj.isEmpty())
    return;

  if(obj.wind==m && obj.windIntensity==intensity)
    return;

  obj.wind          = m;
  obj.windIntensity = intensity;

  owner->syncWindState(id);
  owner->updateInstance(id);
  }

bool VisualObjects::setStaticActive(std::span<Item> parts,bool active) {
  if(parts.empty()) return false;
  auto& scene=*parts.front().owner;
  std::lock_guard<std::recursive_mutex> guard(scene.textureSync);
  // One instance descriptor and one cluster per slot. Never retain extra
  // shadow ranges, paged geometry or animated draws under this budget.
  constexpr size_t limit=8192;
  if(!active && parts.size()>limit-scene.retainedDraws) return false;
  for(auto& part:parts) {
    assert(part.owner==&scene);
    auto& obj=scene.objects[part.id];
    if(obj.retained!=active || obj.type!=DrawCommands::Static || obj.clusterCount!=1 ||
       obj.levelSub!=NoLevels || obj.clusterLod || obj.pagedInstanceId!=uint32_t(-1) ||
       obj.bucketId->staticMesh->treeBough || obj.wind!=asset::AnimationType::NONE)
      return false;
    }
  for(auto& part:parts) {
    auto& obj=scene.objects[part.id];
    obj.retained=!active;
    scene.clustersMem.bumpHistory(obj.clusterId);

    if(active) {
      --scene.retainedDraws;
      ++scene.resumedDraws;
      } else {
      ++scene.retainedDraws;
      }
    if(auto* batch=scene.staticBatch) {
      batch->toggle[batch->size]=true;
      batch->ids[batch->size++]=part.id;
      if(batch->size==batch->ids.size()) batch->activate();
      continue;
      }
    part.setVisible(active);
    if(active) {
      scene.updateTextureDemand(part.id);
      } else {
      scene.setTextureDemand(obj,false);
      scene.unscheduleTexture(obj);
      scene.detachTextureChunk(obj);
      obj.textureNeed={};
      }
    }
  scene.peakRetained=std::max(scene.peakRetained,scene.retainedDraws);
  return true;
  }

void VisualObjects::Item::setVisible(bool visible) {
  if(owner==nullptr)
    return;
  auto& obj = owner->objects[id];
  if(obj.visible==visible || obj.isEmpty())
    return;
  obj.visible = visible;
  const bool perMeshlet = obj.type==DrawCommands::Landscape || obj.clusterLod;
  const uint32_t meshletCount = (visible && obj.pagedInstanceId==uint32_t(-1))
                                    ? (perMeshlet ? 1u : owner->drawnMeshlets(obj).second)
                                    : 0u;
  for(uint32_t i=0;i<obj.clusterCount;++i)
    owner->clustersMem[obj.clusterId+i].meshletCount = meshletCount;
  owner->clustersMem.markClusters(obj.clusterId,obj.clusterCount);
  if(obj.pagedInstanceId!=uint32_t(-1)) {
    ClusterPagePool::inst().setInstanceActive(obj.pagedInstanceId, visible);
    ClusterPagePool::inst().setInstanceShadowOnly(obj.pagedInstanceId, obj.level.impostor());
    }
  if(!obj.vsmDynamic &&
     (obj.type==DrawCommands::Landscape || obj.type==DrawCommands::Static || obj.type==DrawCommands::Movable))
    owner->bumpVsmStaticRev();
  owner->updateRtAs(id);
  }

void VisualObjects::Item::startMMAnim(std::string_view anim, float intensity, uint64_t timeUntil, bool freeOnly) {
  if(owner!=nullptr)
    owner->startMMAnim(id, anim, intensity, timeUntil, freeOnly);
  }

void VisualObjects::Item::setDeformation(const std::vector<Tempest::Vec4>& vertices) {
  setDeformation(vertices.data(),vertices.size()/2,0,0,uint32_t(-1));
  }

std::pair<uint32_t,uint32_t> VisualObjects::Item::vertexRange() const {
  if(owner==nullptr)
    return {0,0};
  const auto& obj = owner->objects[id];
  return {obj.iboOff/PackedMesh::MaxInd*PackedMesh::MaxVert, (obj.iboOff+obj.iboLen)/PackedMesh::MaxInd*PackedMesh::MaxVert};
  }

void VisualObjects::Item::setDeformation(const Tempest::Vec4* vertices, size_t pairs, uint32_t first,
                                         uint32_t changedFirst, uint32_t changedEnd) {
  if(owner==nullptr)
    return;
  auto& obj = owner->objects[id];
  const auto count = uint32_t(pairs);
  if(count==0) {
    if(obj.deformCount==0)
      return;
    obj.objDeform = InstanceStorage::Id();
    obj.deformCount = 0;
    obj.deformFirst = 0;
    if(auto mesh=obj.bucketId->staticMesh) {
      const float dispGrow = std::max(Displacement::enabled() ? obj.bucketId->mat.displacement.maxAbsCm() : 0.f,
                                      obj.bucketId->mat.maxWaterDisplacementCm());
      owner->clustersMem[obj.clusterId].r = mesh->drawn.rConservative+obj.bucketId->mat.waveMaxAmplitude+dispGrow+
                                            FoliageTree::travel(obj.bucketId->mat.foliage,mesh->bbox.bbox[0],mesh->bbox.bbox[1]);
      obj.treeFade = FoliageTree::fadeCode(FoliageTree::Fade());
      owner->clustersMem.markClusters(obj.clusterId);
      }
    if(obj.wind!=asset::AnimationType::NONE)
      owner->syncWindState(id);
    if(obj.pagedInstanceId!=uint32_t(-1)) {
      const bool visEligible = isVisBufferEligible(obj.type, obj.bucketId->mat, obj.isGhost, 0u);
      ClusterPagePool::inst().setInstanceVisBuffer(obj.pagedInstanceId, visEligible);
      }
    owner->updateInstance(id);
    return;
    }
  if(obj.pagedInstanceId!=uint32_t(-1))
    ClusterPagePool::inst().setInstanceVisBuffer(obj.pagedInstanceId, false);
  const auto size = size_t(count)*2*sizeof(Tempest::Vec4);
  const bool same = obj.deformCount==count && obj.deformFirst==first;
  // the same range as before: only the vertices that changed are written
  size_t from = 0, to = count;
  if(same) {
    from = std::clamp<size_t>(changedFirst,first,size_t(first)+count)-first;
    to   = std::clamp<size_t>(changedEnd,  first,size_t(first)+count)-first;
    if(from>=to)
      return;
    // from a 64-byte block of InstanceStorage (two vertices): an unaligned write goes byte by byte
    from -= from % 2;
    }
  const bool changed = owner->instanceMem.realloc(obj.objDeform,size);
  if(changed)
    from = 0, to = count;
  const size_t pairSize = 2*sizeof(Tempest::Vec4);
  obj.objDeform.set(vertices+from*2,from*pairSize,(to-from)*pairSize);
  // The authored bounds are shared by every instance. Grow this instance's
  // sphere to retain cloth that folds beyond the original flat mesh bounds.
  float radius = 0;
  for(size_t i=from*2;i<to*2;i+=2) {
    const auto& p = vertices[i];
    Vec3 point(p.x,p.y,p.z);
    float zero = 0;
    obj.pos.project(point.x,point.y,point.z,zero);
    radius = std::max(radius,point.length());
    }
  if(owner->clustersMem[obj.clusterId].r<radius) {
    owner->clustersMem[obj.clusterId].r = radius;
    owner->clustersMem.markClusters(obj.clusterId);
    }
  if(changed || obj.deformCount!=count || obj.deformFirst!=first) {
    const bool wasZero = obj.deformCount==0;
    obj.deformCount = count;
    obj.deformFirst = first;
    if(wasZero && obj.wind!=asset::AnimationType::NONE)
      owner->syncWindState(id);
    owner->updateInstance(id);
    }
  }

void VisualObjects::Item::setWrinkles(const Tempest::Vec4& weights) {
  if(owner==nullptr)
    return;
  auto& obj = owner->objects[id];
  if(!obj.bucketId->mat.hasWrinkle())
    return;
  if(obj.type==DrawCommands::Landscape || obj.type==DrawCommands::Morph || obj.tree || obj.levelSub!=NoLevels)
    return;
  const uint32_t bits = SkinWrinkle::enabled() ? SkinWrinkle::packWeights(weights) : 0u;
  if(obj.wrinkleBits==bits)
    return;
  obj.wrinkleBits = bits;
  if(obj.type==DrawCommands::Animated) {
    obj.objInstance.set(&bits, offsetof(InstanceDesc,deformPtr), sizeof(bits));
    } else {
    obj.animPtr = bits;
    obj.objInstance.set(&bits, offsetof(InstanceDesc,animPtr), sizeof(bits));
    }
  }

void VisualObjects::Item::setMMShape(std::string_view anim, uint32_t frame0, uint32_t frame1, float alpha, float intensity) {
  if(owner!=nullptr)
    owner->setMMShape(id, anim, frame0, frame1, alpha, intensity);
  }

float VisualObjects::Item::morphWeight(std::string_view anim) {
  return owner!=nullptr ? owner->morphWeight(id, anim) : 0.f;
  }

VisualObjects::MorphSample VisualObjects::Item::morphSample(std::string_view name, uint64_t tick) const {
  if(owner==nullptr)
    return {};
  auto& obj = owner->objects[id];
  const auto* mesh = obj.bucketId->staticMesh;
  if(mesh==nullptr || mesh->morph.anim==nullptr)
    return {};
  for(const auto& ani:obj.morphAnim) {
    if(ani.id>=mesh->morph.anim->size() || ani.timeUntil<tick)
      continue;
    const auto& anim = (*mesh->morph.anim)[ani.id];
    if(anim.name!=name || anim.numFrames==0 || ani.intensity<=0.f)
      continue;
    const auto time = tick-ani.timeStart;
    float weight = 1.f;
    if(!ani.manual) {
      if(anim.blendIn>0.f)
        weight = std::min(weight,float(time)*anim.blendIn);
      if(anim.blendOut>0.f && ani.timeUntil!=uint64_t(-1))
        weight = std::min(weight,float(ani.timeUntil-tick)*anim.blendOut);
      }
    const auto quantize = [](float x) { return float(uint16_t(std::clamp(x,0.f,1.f)*uint16_t(-1)))/float(uint16_t(-1)); };
    MorphSample sample;
    sample.frame0 = ani.manual ? ani.frame0 : uint32_t((time/anim.tickPerFrame+0)%anim.numFrames);
    sample.frame1 = ani.manual ? ani.frame1 : uint32_t((time/anim.tickPerFrame+1)%anim.numFrames);
    sample.alpha = quantize(ani.manual ? ani.alpha : float(time%anim.tickPerFrame)/float(anim.tickPerFrame));
    sample.intensity = quantize(ani.intensity*std::clamp(weight,0.f,1.f));
    return sample;
    }
  return {};
  }

const Material& VisualObjects::Item::material() const {
  if(owner==nullptr) {
    static Material m;
    return m;
    }
  auto& bx = *owner->objects[id].bucketId;
  return bx.mat;
  }

const Bounds& VisualObjects::Item::bounds() const {
  static Bounds dummy;
  if(owner==nullptr)
    return dummy;
  auto& bx = *owner->objects[id].bucketId;
  if(bx.staticMesh!=nullptr)
    return bx.staticMesh->bbox;
  if(bx.animMesh!=nullptr)
    return bx.animMesh->bbox;
  return dummy;
  }

Matrix4x4 VisualObjects::Item::position() const {
  if(owner!=nullptr)
    return owner->objects[id].pos;
  return Matrix4x4();
  }

const StaticMesh* VisualObjects::Item::mesh() const {
  if(owner==nullptr)
    return nullptr;
  auto& bx = *owner->objects[id].bucketId;
  return bx.staticMesh;
  }

std::pair<uint32_t, uint32_t> VisualObjects::Item::meshSlice() const {
  if(owner==nullptr)
    return std::pair<uint32_t, uint32_t>(0,0);
  auto& obj = owner->objects[id];
  if(obj.clusterLod) {
    const auto [offset,length] = obj.bucketId->staticMesh->rtSlice(obj.iboOff,obj.iboLen);
    return {uint32_t(offset),uint32_t(length)};
    }
  return std::make_pair(obj.iboOff, obj.iboLen);
  }

uint32_t VisualObjects::Item::bucketId() const {
  if(owner==nullptr)
    return UINT32_MAX;
  return owner->objects[id].bucketId.toInt();
  }


VisualObjects::VisualObjects(const SceneGlobals& scene, const std::pair<Vec3, Vec3>& bbox)
    : scene(scene), drawCmd(*this, bucketsMem, clustersMem, scene) {
  objectsMorph.reserve(1024);
  textureCensus.enabled=std::getenv("OPENGOTHIC_TEXTURE_DUMP")!=nullptr;
  }

void VisualObjects::invalidate(const StaticMesh& mesh) {
  assert(std::none_of(objects.pages.begin(),objects.pages.end(),[&](const auto& page) {
    return std::any_of(page.begin(),page.end(),[&](const Object& object) {
      return !object.isEmpty() && object.bucketId->staticMesh==&mesh;
      });
    }));
  bucketsMem.invalidate(mesh);
  }

bool VisualObjects::gpuWindEnabled() {
  static const bool enabled = []{
    const char* e = std::getenv("OPENGOTHIC_WIND_GPU");
    return e==nullptr || e[0]!='0';
    }();
  return enabled;
  }

uint32_t VisualObjects::packGpuWind(asset::AnimationType mode, float intensity) {
  constexpr uint32_t GpuWindTag   = 0x40000000u;
  constexpr uint32_t GpuWindValue = 0x00FFFFFFu;
  float magnitude = 0.f;
  if(mode==asset::AnimationType::WIND && intensity>0.f)
    magnitude = .03f;
  else if(mode==asset::AnimationType::WIND_ALT && intensity>0.f && intensity<=1.f)
    magnitude = intensity*.1f;
  if(magnitude<=0.f)
    return 0u;
  const uint32_t q = uint32_t(std::lround(std::clamp(magnitude/0.1f, 0.f, 1.f)*float(GpuWindValue)));
  return GpuWindTag | (q & GpuWindValue);
  }

bool VisualObjects::canUseGpuWind(Object& obj) const {
  if(!gpuWindEnabled() || obj.isEmpty())
    return false;
  if(obj.wind==asset::AnimationType::NONE)
    return false;
  if(obj.type!=DrawCommands::Static && obj.type!=DrawCommands::Movable)
    return false;
  if(obj.deformCount!=0 || obj.bandCluster!=uint32_t(-1) || obj.clusterLod)
    return false;
  if(obj.type==DrawCommands::Static && obj.bucketId->staticMesh!=nullptr &&
     obj.bucketId->staticMesh->treeBough && TreeBough::cpuEnabled())
    return false;
  return true;
  }

void VisualObjects::syncWindState(size_t id) {
  auto& obj = objects[id];
  const bool wantCpu = obj.wind!=asset::AnimationType::NONE && !canUseGpuWind(obj);
  if(wantCpu) {
    if(objectsWind.insert(id).second)
      windEntriesDirty = true;
    } else {
    if(objectsWind.erase(id) > 0)
      windEntriesDirty = true;
    }
  }

void VisualObjects::updateInstance(size_t id, Matrix4x4* pos, bool skipClusterPos) {
  auto& obj = objects[id];
  if(obj.type==DrawCommands::Landscape)
    return;

  const auto& transform = pos==nullptr ? obj.pos : *pos;
  InstanceDesc d;
  d.setPosition(transform);
  d.animPtr = obj.animPtr;
  // strands have no fatness: the slot holds how much wider a strand is drawn (vertex_process.glsl, BK_STRAND)
  d.fatness = obj.strandMeshlets>0 ? obj.strandWider : obj.fatness*0.5f;
  // The shader reads deformPtr + vboOffset*8 for vboOffset < deformCount: an object deformed from a later packed
  // vertex (its own range) starts that much before its storage (uint arithmetic wraps on both sides).
  d.deformPtr = obj.objDeform.offsetId<uint32_t>() - obj.deformFirst*8u;
  d.deformCount = obj.deformCount==0 ? 0 : obj.deformFirst+obj.deformCount;
  if(obj.type==DrawCommands::Animated && obj.deformCount==0)
    d.deformPtr = obj.wrinkleBits;
  else if(canUseGpuWind(obj))
    d.deformPtr = packGpuWind(obj.wind, obj.windIntensity);
  if(obj.bandCluster!=uint32_t(-1) && obj.deformCount==0) {
    // a static tree's level band: the deform slot, then the second instance of the coarser side
    d.deformPtr = obj.bandWord;
    obj.objInstance.set(&d, 0, sizeof(d));
    d.deformPtr = obj.bandWord==0 ? 0 : obj.bandWord | TreeLevelBand::Coarse;
    obj.bandInstance.set(&d, 0, sizeof(d));
    } else {
    obj.objInstance.set(&d, 0, sizeof(d));
    }
  if(obj.type==DrawCommands::Static && obj.bucketId->staticMesh->treeBough && TreeBough::cpuEnabled())
    drawCmd.setBoughTransform(obj.clusterId,transform);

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
  if(obj.bandCluster!=uint32_t(-1) && clustersMem[obj.bandCluster].pos!=npos) {
    clustersMem[obj.bandCluster].pos = npos;
    clustersMem.markClusters(obj.bandCluster);
    }
  }

void VisualObjects::updateRtAs(size_t id) {
  auto& obj = objects[id];
  const auto cat = toRtCategory(obj.type);
  if(cat!=RtScene::Landscape && cat!=RtScene::Static)
    return; // never in the scene: NPC, movable vob, pfx, morph
  if(!Shaders::options().doRtScene)
    return;
  std::lock_guard<std::mutex> guard(rtSync);
  if(obj.rtDirty)
    return;
  obj.rtDirty = true;
  rtDirty.push_back(id);
  }

void VisualObjects::updateRtSlot(RtScene& out, Object& obj) {
  // What the frame-time walk of the old scene took: visible objects with a BLAS of a supported category and material.
  // The solid and alpha-tested landscape is in the BLAS of its Landscape (addRtLandscape) instead.
  const AccelerationStructure* blas = nullptr;
  const StaticMesh*            mesh = nullptr;
  const auto                   cat  = toRtCategory(obj.type);
  bool inScene = !obj.isEmpty();
  if(inScene) {
    mesh    = obj.bucketId->staticMesh;
    blas    = mesh!=nullptr ? mesh->blas(obj.iboOff, obj.iboLen) : nullptr;
    inScene = blas!=nullptr && RtScene::isSupported(obj.bucketId->mat, cat) &&
              !RtScene::isMergedLandscape(obj.bucketId->mat, cat);
    }
  if(!inScene) {
    if(obj.rtSlot!=RtScene::NoSlot)
      out.freeSlot(obj.rtSlot);
    obj.rtSlot = RtScene::NoSlot;
    return;
    }
  if(obj.rtSlot==RtScene::NoSlot)
    obj.rtSlot = out.allocSlot();
  // the triangles of the BLAS: of the coarsest level of detail when the mesh has levels (meshlevels.h)
  const auto slice = mesh->rtSlice(obj.iboOff, obj.iboLen);
  out.setSlot(obj.rtSlot, obj.pos, *blas, obj.bucketId->mat, *mesh, slice.first, slice.second, obj.visible);
  }

VisualObjects::Item VisualObjects::get(const StaticMesh& mesh, const Material& mat,
                                       size_t iboOff, size_t iboLen,
                                       bool staticDraw, uint32_t subIndex, const Matrix4x4* placement) {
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
    obj.cmdId = drawCmd.commandId(mat, type, obj.bucketId.toInt());
    }
  const bool usePaged = pagedSubIndex!=uint32_t(-1) && obj.cmdId!=uint16_t(-1);
  obj.alpha     = mat.alpha;
  obj.timeShift = -scene.tickCount;

  if(obj.isEmpty())
    return Item(); // null command

  obj.objInstance = batch ? batch->allocate() : instanceMem.alloc(sizeof(InstanceDesc));
  const auto instanceId = obj.objInstance.offsetId<InstanceDesc>();
  if(usePaged) {
    obj.pagedMainCmdId      = obj.cmdId;
    obj.pagedPayloadReserve = mesh.pagedAsset->submeshMaxClusters[pagedSubIndex];
    drawCmd.addClusters(obj.pagedMainCmdId, obj.pagedPayloadReserve);
    const bool visEligible = isVisBufferEligible(obj.type, mat, mat.isGhost, 0u);
    obj.pagedInstanceId     = ClusterPagePool::inst().addInstance(
        this, *mesh.pagedAsset, instanceId, obj.bucketId.toInt(), obj.pagedMainCmdId, pagedSubIndex, false,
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
     (!usePaged || !isVisBufferEligible(obj.type, mat, mat.isGhost, 0u))) {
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

  obj.textureCategory=staticDraw ? Resources::TextureCategory::Static : Resources::TextureCategory::Dynamic;
  // The submesh's density, measured when the mesh was loaded; a slice that matches none keeps the whole chain.
  obj.textureMeasured=true;
  if(previous) {
    obj.textureLocal=previous->textureLocal;
    } else {
    for(const auto& sub:mesh.sub)
      if(sub.iboOffset==iboOff && sub.iboLength==iboLen) {
        obj.textureLocal=sub.texel;
        obj.textureLocal.uvPerMetre=mat.textureUvPerMetre(obj.textureLocal.uvPerMetre,mesh.morph.anim!=nullptr);
        break;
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
    obj.texturePosition = Vec3(obj.pos[3][0],obj.pos[3][1],obj.pos[3][2]);
    ++textureCensus.placements;
    placeTexture(obj);
    }
  if(!batch) updateTextureDemand(id);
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
    obj.objMorphAnim = instanceMem.alloc(sizeof(MorphDesc)*Resources::MAX_MORPH_LAYERS);
    obj.animPtr      = obj.objMorphAnim.offsetId<MorphDesc>();
    const MorphData d = {};
    obj.objMorphAnim.set(&d, 0, sizeof(d));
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
  obj.timeShift = -scene.tickCount;

  if(obj.isEmpty())
    return Item(); // null command
  // The submesh's density in the bind pose, measured when the mesh was loaded.
  obj.textureMeasured=true;
  for(const auto& sub:mesh.sub)
    if(sub.iboOffset==iboOff && sub.iboSize==iboLen) {
      obj.textureLocal=sub.texel;
      obj.textureLocal.uvPerMetre*=std::abs(mat.uvScale); // a body is not projected by world position
      break;
      }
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
                                  isVisBufferEligible(type, mat, mat.isGhost, 0u) &&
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
  obj.timeShift = -scene.tickCount;

  if(obj.isEmpty())
    return Item(); // null command
  obj.textureCategory=Resources::TextureCategory::Landscape;
  obj.textureChunkedLandscape=texturePosition!=nullptr;
  if(texturePosition)
    obj.texturePosition=*texturePosition;
  if(texturePosition && texel) {
    obj.textureMeasured=true;
    obj.texturePlaced=true;
    obj.textureLocal=*texel;
    obj.textureLocal.uvPerMetre=mat.textureUvPerMetre(obj.textureLocal.uvPerMetre,mesh.morph.anim!=nullptr);
    obj.textureTexel=obj.textureLocal;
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

  obj = Object();
  objects.trim();
  if(objects.size()==0)
    objectsFree.clear();
  else if(id<objects.size())
    objectsFree.push_back(id);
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

void VisualObjects::startMMAnim(size_t i, std::string_view animName, float intensity, uint64_t timeUntil, bool freeOnly) {
  auto& obj        = objects[i];
  auto  staticMesh = obj.bucketId->staticMesh;
  if(staticMesh==nullptr || staticMesh->morph.anim==nullptr)
    return;

  auto&  anim = *staticMesh->morph.anim;
  size_t id   = size_t(-1);
  for(size_t i=0; i<anim.size(); ++i)
    if(anim[i].name==animName) {
      id = i;
      break;
      }

  if(id==size_t(-1))
    return;

  objectsMorph.insert(i);

  const uint64_t now  = scene.tickCount;
  auto&          m    = anim[id];
  const bool     stop = timeUntil<now;  // the anim is stopped (a time of 0)
  if(timeUntil==uint64_t(-1) && m.duration>0)
    timeUntil = now + m.duration;
  // held for its time, then fades out
  if(!stop && timeUntil!=uint64_t(-1) && m.blendOut>0)
    timeUntil += uint64_t(1.f/m.blendOut);

  // fades out from where it is now
  auto fadeOut = [&](MorphAnim& a) {
    const auto& am = anim[a.id];
    if(a.manual || am.blendOut<=0) {
      a.timeUntil = 0;
      return;
      }
    a.timeUntil = std::min(a.timeUntil, now + uint64_t(morphWeight(obj,a)/am.blendOut));
    };

  // another anim of the layer gives way: S_ANGRY replaces S_FRIENDLY
  if(!stop) {
    for(auto& a:obj.morphAnim) {
      if(a.id==id || a.timeUntil<now || a.manual || anim[a.id].layer!=m.layer)
        continue;
      fadeOut(a);
      }
    }

  // the anim is on already (or still fading out): it goes on from its weight
  for(auto& a:obj.morphAnim) {
    if(a.id!=id || a.timeUntil<now)
      continue;
    if(stop) {
      fadeOut(a);
      return;
      }
    if(m.blendIn>0) {
      const float w = a.manual ? 1.f : morphWeight(obj,a);
      a.timeStart = now - std::min(now, uint64_t(std::ceil(w/m.blendIn)));
      }
    a.timeUntil = timeUntil;
    a.intensity = intensity;
    a.manual    = false;
    return;
    }
  if(stop)
    return;
  if(freeOnly && std::none_of(std::begin(obj.morphAnim),std::end(obj.morphAnim),[&](const MorphAnim& a){ return a.timeUntil<now; }))
    return;

  auto& ani = morphSlot(obj);
  ani.id        = id;
  ani.timeStart = now;
  ani.timeUntil = timeUntil;
  ani.intensity = intensity;
  ani.manual    = false;
  }

float VisualObjects::morphWeight(Object& obj, const MorphAnim& a) {
  const uint64_t now = scene.tickCount;
  if(a.timeUntil<now)
    return 0;
  if(a.manual)
    return 1;
  const auto& m = (*obj.bucketId->staticMesh->morph.anim)[a.id];
  float w = 1;
  if(m.blendIn>0)
    w = std::min(w, float(now-a.timeStart)*m.blendIn);
  if(m.blendOut>0 && a.timeUntil!=uint64_t(-1))
    w = std::min(w, float(a.timeUntil-now)*m.blendOut);
  return std::clamp(w, 0.f, 1.f);
  }

float VisualObjects::morphWeight(size_t i, std::string_view animName) {
  auto& obj = objects[i];
  if(obj.isEmpty() || obj.bucketId->staticMesh==nullptr || obj.bucketId->staticMesh->morph.anim==nullptr)
    return 0;
  auto& anim = *obj.bucketId->staticMesh->morph.anim;
  float w    = 0;
  for(auto& a:obj.morphAnim)
    if(a.id<anim.size() && anim[a.id].name==animName)
      w = std::max(w, a.intensity*morphWeight(obj,a));
  return w;
  }

auto VisualObjects::morphSlot(Object& obj) -> MorphAnim& {
  // a free slot, else the faintest anim that is not set by its owner
  MorphAnim* slot = nullptr;
  float      best = 2;
  for(auto& a:obj.morphAnim) {
    if(a.timeUntil<scene.tickCount)
      return a;
    if(a.manual)
      continue;
    const float w = morphWeight(obj,a)*a.intensity;
    if(w<best) {
      best = w;
      slot = &a;
      }
    }
  return slot!=nullptr ? *slot : obj.morphAnim[0];
  }

void VisualObjects::setMMShape(size_t i, std::string_view animName, uint32_t frame0, uint32_t frame1, float alpha, float intensity) {
  auto& obj        = objects[i];
  auto  staticMesh = obj.bucketId->staticMesh;
  if(staticMesh==nullptr || staticMesh->morph.anim==nullptr)
    return;

  auto&  anim = *staticMesh->morph.anim;
  size_t id   = size_t(-1);
  for(size_t r=0; r<anim.size(); ++r)
    if(anim[r].name==animName) {
      id = r;
      break;
      }
  if(id==size_t(-1) || anim[id].numFrames==0)
    return;

  // the layer of the anim, or a free slot, or the faintest one
  auto&      m    = anim[id];
  MorphAnim* slot = nullptr;
  for(auto& a:obj.morphAnim)
    if(a.timeUntil>=scene.tickCount && anim[a.id].layer==m.layer) {
      slot = &a;
      break;
      }
  if(slot==nullptr)
    slot = &morphSlot(obj);

  const uint32_t last = uint32_t(m.numFrames-1);
  if(slot->id!=id || slot->timeUntil<scene.tickCount)
    slot->timeStart = scene.tickCount;
  slot->id        = id;
  slot->timeUntil = scene.tickCount + 250;  // the owner sets the shape every frame; if it stops, the shape goes
  slot->intensity = std::clamp(intensity, 0.f, 1.f);
  slot->manual    = true;
  slot->frame0    = std::min(frame0, last);
  slot->frame1    = std::min(frame1, last);
  slot->alpha     = std::clamp(alpha, 0.f, 1.f);
  objectsMorph.insert(i);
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
  ++obj.posStamp; // the level cache's shadow path changed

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
    const bool visEligible = isVisBufferEligible(obj.type, mat, g, obj.deformCount);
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

void VisualObjects::prepareGlobals(Encoder<CommandBuffer>& enc, uint8_t fId) {
  const bool markers = GlobalsOpt::isProfileMarkersEnabled();
  // Commit small synchronous cluster patches before waking InstanceStorage's async
  // direct-mapped upload thread, avoiding concurrent PCIe WC write contention.
  if(markers) enc.setDebugMarker("Globals-clusters");
  clustersMem.commit(enc, fId);
  if(markers) enc.setDebugMarker("Globals-instances");
  instanceMem.commit(enc, fId);
  if(markers) enc.setDebugMarker("Globals-drawcmd");
  drawCmd.commit(enc);
  if(markers) enc.setDebugMarker("Globals-buckets");
  bucketsMem.commit(enc, fId);
  }

void VisualObjects::preFrameUpdate(uint8_t fId) {
  FrameProfile::Scope all(FrameProfile::Zone::VisualsPrepare);
  { FrameProfile::Scope z(FrameProfile::Zone::WindPrepare);    preFrameUpdateWind();    }
  { FrameProfile::Scope z(FrameProfile::Zone::MorphPrepare);   preFrameUpdateMorph();   }
  { FrameProfile::Scope z(FrameProfile::Zone::StrandsPrepare); preFrameUpdateStrands(); }
  { FrameProfile::Scope z(FrameProfile::Zone::TreesPrepare);   preFrameUpdateTrees();   }
  { FrameProfile::Scope z(FrameProfile::Zone::LevelsPrepare);  preFrameUpdateLevels();  }
  prepareImpostors(fId);
  }

// The wind of a tree fades with the distance (FoliageTree::fade; tree-wind.md, section 4), and a tree with less
// wind needs less room for it. The sphere of a cluster is the instance's own, so it is set by the fade the tree
// has in this frame: the frustum test of every view and the pages of the virtual shadow map go by it. The camera
// and the scale are those the shaders of this frame get (SceneGlobals::commitUbo is ahead of this), the fade is
// taken with a margin and in steps (fadeBound), so the sphere is never less than the motion. The box of the
// bucket is one for all the instances of a mesh and keeps the whole of the travel
// Each tree holds the distance interval where its quantized fade code stands (foliagefadeinterval.h) and fadeBound is
// re-evaluated only when the distance leaves the interval or reach/scale/px change. A still camera evaluates nothing.
// OPENGOTHIC_LOD_CACHE_VERIFY=1 re-evaluates the fade on every skip and counts the mismatches (0 is parity).
void VisualObjects::preFrameUpdateTrees() {
  if(objectsTree.empty())
    return;
  static const bool verify = []{
    const char* e = std::getenv("OPENGOTHIC_LOD_CACHE_VERIFY");
    return e!=nullptr && e[0]=='1';
    }();
  FrameProfile::add(FrameProfile::Amount::ObjectsTreeN, objectsTree.size());
  refreshIds(objectsTree,treeIds,treeIdsDirty);

  const Vec3  camera = scene.camPos();
  const float px     = scene.foliageFade();
  const auto  wind   = FoliageWind::enabled();
  const bool  profiled = FrameProfile::enabled();

  auto processRange = [&](size_t begin, size_t end, uint64_t& outSkipped, uint64_t& outComputed, uint64_t& outMismatch) {
    uint64_t skipped = 0, computed = 0, mismatch = 0;
    for(size_t idx = begin; idx < end; ++idx) {
      const size_t id  = treeIds[idx];
      auto&       obj  = objects[id];
      const auto* mesh = obj.bucketId->staticMesh;
      if(mesh==nullptr || obj.deformCount>0)
        continue; // a deformed mesh sets its sphere by its points
      const auto& mat = obj.bucketId->mat;
      assert(FoliageTree::isFading(mat.foliage));
      const Vec3 at(obj.pos.at(3,0), obj.pos.at(3,1), obj.pos.at(3,2));
      const Vec3 up(obj.pos.at(1,0), obj.pos.at(1,1), obj.pos.at(1,2));
      const float    scale      = up.length();
      const float    distance   = (at-camera).length();
      const float    reach      = FoliageTree::reach(mat.foliage, mesh->bbox.bbox[0], mesh->bbox.bbox[1]);
      const uint32_t anchorBits = uint32_t(mat.foliage.anchor) << 24;
      if(obj.fadeReach==reach && obj.fadeScale==scale && obj.fadePx==px &&
         distance>=obj.fadeLo && distance<obj.fadeHi) {
        if(verify) {
          const auto fade = FoliageTree::fadeBound(anchorBits, reach, scale, distance, px);
          if(FoliageTree::fadeCode(fade)!=obj.treeFade)
            ++mismatch;
          }
        ++skipped;
        continue;
        }
      const auto fade = FoliageTree::fadeBound(anchorBits, reach, scale, distance, px);
      const auto code = FoliageTree::fadeCode(fade);
      const auto iv   = FoliageFadeInterval::of(anchorBits, reach, scale, px, distance);
      obj.fadeReach = reach;
      obj.fadeScale = scale;
      obj.fadePx    = px;
      obj.fadeLo    = iv.lo;
      obj.fadeHi    = iv.hi;
      ++computed;
      if(code==obj.treeFade)
        continue;
      // Keep the material's own bend, flutter and radius growth for its cluster.
      const auto bits = FoliageWind::pack(mat.foliage, wind);
      obj.treeFade = code;
      const float dispGrow = std::max(Displacement::enabled() ? mat.displacement.maxAbsCm() : 0.f,
                                      mat.maxWaterDisplacementCm());
      clustersMem[obj.clusterId].r = mesh->drawn.rConservative + mat.waveMaxAmplitude + dispGrow +
                                     FoliageTree::travel(bits, reach, fade);
      clustersMem.markClusters(obj.clusterId);
      }
    outSkipped  = skipped;
    outComputed = computed;
    outMismatch = mismatch;
    };

  static const bool par = []{
    const char* e = std::getenv("OPENGOTHIC_PARALLEL_PREP");
    return e==nullptr || e[0]!='0';
    }();
  uint64_t totalSkipped = 0, totalComputed = 0, totalMismatch = 0;
  if(par && !verify && treeIds.size()>=256 && !Workers::serialExecution()) {
    constexpr size_t Chunk = 64;
    const size_t nChunks = (treeIds.size() + Chunk - 1) / Chunk;
    std::atomic<uint64_t> skipAcc{0}, compAcc{0};
    Workers::parallelTasks(nChunks, [&](size_t c) {
      const size_t b = c * Chunk;
      const size_t e = std::min(b + Chunk, treeIds.size());
      uint64_t ls = 0, lc = 0, lm = 0;
      processRange(b, e, ls, lc, lm);
      if(profiled) {
        skipAcc.fetch_add(ls, std::memory_order_relaxed);
        compAcc.fetch_add(lc, std::memory_order_relaxed);
        }
      });
    totalSkipped  = skipAcc.load(std::memory_order_relaxed);
    totalComputed = compAcc.load(std::memory_order_relaxed);
    } else {
    processRange(0, treeIds.size(), totalSkipped, totalComputed, totalMismatch);
    }
  if(profiled) {
    if(totalSkipped!=0)
      FrameProfile::add(FrameProfile::Amount::TreeFadeSkipped, totalSkipped);
    if(totalComputed!=0)
      FrameProfile::add(FrameProfile::Amount::TreeFadeComputed, totalComputed);
    if(totalMismatch!=0)
      FrameProfile::add(FrameProfile::Amount::LodCacheMismatch, totalMismatch);
    }
  }

void VisualObjects::writeTreeOcclusionProbe(std::ostream& out, std::ostream& decisions) {
  drawCmd.writeTreeOcclusionDecisions(decisions);
  refreshIds(objectsLevels,levelsIds,levelsIdsDirty);
  for(auto id : levelsIds) {
    auto& obj = objects[id];
    const auto& bucket = *obj.bucketId;
    const auto& mat = bucket.mat;
    if(!FoliageTree::isTree(mat.foliage))
      continue;
    const auto& mesh = *bucket.staticMesh;
    const auto& cluster = clustersMem[obj.clusterId];
    const bool canopy = HiZOccluders::canopy(mat.foliage, mat.alpha==Material::AlphaTest);
    const float grow = mat.hasMaterialMaps() ? FoliageTree::travel(mat.foliage, mesh.bbox.bbox[0], mesh.bbox.bbox[1]) : 0.f;
    const float currentGrow = cluster.r - mesh.drawn.rConservative - mat.waveMaxAmplitude;
    out << cluster.instanceId << ' ' << unsigned(obj.level.stage) << ' ' << cluster.meshletCount << ' ' << canopy
        << ' ' << cluster.pos.x << ' ' << cluster.pos.y << ' ' << cluster.pos.z << ' ' << cluster.r;
    for(size_t i=0; i<16; ++i)
      out << ' ' << obj.pos.data()[i];
    for(const auto& v : mesh.drawn.bbox)
      out << ' ' << v.x << ' ' << v.y << ' ' << v.z;
    auto lo = mesh.drawn.bbox[0] - Vec3(grow);
    auto hi = mesh.drawn.bbox[1] + Vec3(grow);
    if(const auto* box = mesh.treeHiZBox(cluster.firstMeshlet, cluster.meshletCount)) {
      const auto bits = mat.hasMaterialMaps() ? FoliageWind::pack(mat.foliage, FoliageWind::enabled()) : 0u;
      const float reach = FoliageTree::reach(mat.foliage, mesh.bbox.bbox[0], mesh.bbox.bbox[1]);
      const Vec3 up(obj.pos.at(1,0), obj.pos.at(1,1), obj.pos.at(1,2));
      const Vec3 root(obj.pos.at(3,0), obj.pos.at(3,1), obj.pos.at(3,2));
      const auto fade = FoliageTree::fade(bits, reach, up.length(), (root-scene.camPos()).length(), scene.foliageFade());
      const float margin = FoliageTree::travel(bits, reach, fade);
      lo = Vec3(std::max(lo.x, box->min.x-margin), std::max(lo.y, box->min.y-margin), std::max(lo.z, box->min.z-margin));
      hi = Vec3(std::min(hi.x, box->max.x+margin), std::min(hi.y, box->max.y+margin), std::min(hi.z, box->max.z+margin));
      }
    out << ' ' << grow << ' ' << currentGrow << ' ' << obj.clusterId
        << ' ' << lo.x << ' ' << lo.y << ' ' << lo.z << ' ' << hi.x << ' ' << hi.y << ' ' << hi.z << '\n';
    }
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

// Levels of detail of own meshes (meshlevels.h): once a frame each object of a mesh with levels is measured on the
// main view — the height of its mesh's box times its scale, at the distance of the box's middle, by the projection
// the shaders of this frame get. An impostor keeps the last 3D level as its fallback caster. Trees can send a
// different 3D slice to both types of shadow views. A deformed object keeps the mesh itself.
void VisualObjects::preFrameUpdateLevels() {
  uint64_t count[1+MeshLevels::MaxLevels] = {};
  impostorDraws.clear();
  const float py   = scene.proj.at(1,1);
  const int   resY = scene.screenRes().y;
  const float cardScale = MeshLevels::impostorScale(resY, scene.outputHeight());
  const bool  shadowLevels = benchShadowLevels==BenchShadowLevels::On ||
                            (benchShadowLevels==BenchShadowLevels::Auto && MeshLevels::shadowLevelsEnabled());
  const bool  fullShadows = benchShadowLevels==BenchShadowLevels::Full;
  const float nearPx = benchShadowNearPx.value_or(MeshLevels::shadowNearPx());
  const bool vsmStats = MeshLevels::vsmFrameStatsEnabled();
  const auto probePx = vsmStats ? MeshLevels::shadowProbePx() : std::nullopt;
  if(probePx)
    shadowProbe = {};
  const bool drawStatic = (DrawCommands::hiddenTypes & (1u << DrawCommands::Static))==0;
  const bool materialMaps = Shaders::options().doMaterialMaps;
  // An object whose scene key (camera position, projection scale, resolutions, shadow/impostor/material flags)
  // and transform stamp are unchanged
  // keeps its last selection: the pick is a piecewise constant function of the screen height with hysteresis, so
  // the same inputs give the same result. The band replay and the visibility-driven outputs (impostor list, probe
  // counters, the cluster record's compare) still run every frame. The forced bench impostor and the shadow probe
  // select by visibility or keep their own state: they take the full path. OPENGOTHIC_LOD_CACHE_VERIFY=1 predicts
  // from the cache, selects fully and counts the mismatches (0 is parity).
  static const bool levelsVerify = []{
    const char* e = std::getenv("OPENGOTHIC_LOD_CACHE_VERIFY");
    return e!=nullptr && e[0]=='1';
    }();
  LodSceneInputs in;
  in.cam     = scene.originLwc; // camera.view() uses this origin; inverting the view adds rotation-dependent roundoff
  in.py      = py;
  in.resY    = resY;
  in.cardScale = cardScale;
  in.nearPx  = nearPx;
  in.probePx = probePx ? *probePx : 0.f;
  in.flags   = (shadowLevels ? 1u : 0u) | (fullShadows ? 2u : 0u) | (drawStatic ? 4u : 0u) |
               (materialMaps ? 8u : 0u) | (vsmStats ? 16u : 0u) | (probePx ? 32u : 0u) |
               (uint32_t(benchImpostors) << 6) | (uint32_t(benchShadowLevels) << 8);
  if(!(in==lodScenePrev)) {
    ++lodSceneKey;
    lodScenePrev = in;
    }
  FrameProfile::add(FrameProfile::Amount::ObjectsLevelsN, objectsLevels.size());
  refreshIds(objectsLevels,levelsIds,levelsIdsDirty);
  for(auto id:levelsIds) {
    auto&       obj  = objects[id];
    const auto* mesh = obj.bucketId->staticMesh;
    if(mesh==nullptr)
      continue;
    const bool staticInstance = obj.type==DrawCommands::Static || obj.type==DrawCommands::Movable;
    const bool pagedImpostor = obj.pagedInstanceId!=uint32_t(-1) && obj.type==DrawCommands::Static &&
                               !obj.isGhost && mesh->impostor.px>0.f;
    const bool canImpostor = (obj.impostorShadowCmd!=uint16_t(-1) || pagedImpostor) &&
                             benchImpostors!=BenchImpostors::Off;
    const uint64_t key = (uint64_t(lodSceneKey)<<32) | obj.posStamp;
    const bool cacheable = staticInstance && obj.deformCount==0 && py!=0.f && resY>0 &&
                           benchImpostors!=BenchImpostors::Force && !probePx;
    const bool hit = cacheable && obj.lodKey==key && obj.lodDeform==obj.deformCount;
    MeshLevels::Selection level;
    uint8_t shadowLevel = 0;
    bool shadowCoarse = false;
    uint32_t sunFlags = 0;
    bool probeChanged = false;
    uint32_t joint = 0;
    // Selection depends on distance, but an impostor can enter or leave the view on a turn in place.
    auto drawImpostor = [&](MeshLevels::Selection lv, uint32_t j) {
      if((!lv.impostor() && (j & ~MeshLevels::CanopyVertexNormal)==0) || obj.levelSub!=0 || !obj.visible || !drawStatic)
        return false;
      const auto& box = mesh->bbox.bbox;
      Vec3 middle = (box[0]+box[1])*0.5f;
      obj.pos.project(middle);
      const Vec3 x(obj.pos.at(0,0), obj.pos.at(0,1), obj.pos.at(0,2));
      const Vec3 y(obj.pos.at(1,0), obj.pos.at(1,1), obj.pos.at(1,2));
      const Vec3 z(obj.pos.at(2,0), obj.pos.at(2,1), obj.pos.at(2,2));
      const float scaleBound = std::sqrt(Vec3::dotProduct(x,x) + Vec3::dotProduct(y,y) + Vec3::dotProduct(z,z));
      const float radius = (box[1]-box[0]).length()*0.5f*scaleBound;
      return scene.frustrum[SceneGlobals::V_Main].testPoint(middle,radius);
      };
    // the cached selection: the band replay takes the stored heights and the fresh visibility
    auto cached = [&](MeshLevels::Selection& lv, uint8_t& sh, uint32_t& j, uint32_t& sun, bool& coarse) {
      lv = obj.level;
      sh = obj.shadowLevel;
      j  = obj.animPtr;
      if(obj.bandCluster!=uint32_t(-1))
        sun = updateLevelBand(obj, obj.lodHeight, obj.lodShadowHeight, shadowLevels, fullShadows, lv, sh, coarse);
      return drawImpostor(lv,j);
      };
    if(hit && !levelsVerify) {
      if(cached(level, shadowLevel, joint, sunFlags, shadowCoarse))
        impostorDraws.push_back(id);
      if(obj.levelSub==0 && !level.impostor() && !obj.clusterLod)
        ++count[level.glb];
      FrameProfile::add(FrameProfile::Amount::LevelsSkipped,1);
      }
    else {
      MeshLevels::Selection pLevel;
      uint8_t pShadow = 0;
      uint32_t pJoint = 0, pSun = 0;
      bool pCoarse = false;
      const bool pushCache = hit && cached(pLevel, pShadow, pJoint, pSun, pCoarse);
      float height = 0, bandShadowHeight = 0;
      if(obj.deformCount==0 && py!=0.f && resY>0) {
        const auto& box    = mesh->bbox.bbox;
        Vec3        middle = (box[0]+box[1])*0.5f;
        obj.pos.project(middle);
        const float scale  = Vec3(obj.pos.at(1,0), obj.pos.at(1,1), obj.pos.at(1,2)).length();
        const float distance = (middle-in.cam).length();
        const float worldHeight = (box[1].y-box[0].y)*scale;
        height = MeshLevels::screenHeight(worldHeight, distance, py, resY);
        const bool forceImpostor = canImpostor && benchImpostors==BenchImpostors::Force && obj.visible;
        if(canImpostor && mesh->treeBough && benchImpostors==BenchImpostors::Auto) {
          const float weight = TreeBough::impostorJointWeight(mesh->impostor.px*cardScale,height);
          joint = TreeBough::impostorJointFade(weight);
          level = mesh->pickLevel(obj.level.stage, weight==1.f ? 0.f : height, weight==1.f, cardScale);
          } else {
          // The forced bench view selects below every threshold.
          level = mesh->pickLevel(obj.level.stage, forceImpostor ? 0.f : height, canImpostor, cardScale);
          }
        shadowLevel = level.glb;
        if(!obj.isGhost && FoliageTree::isTree(obj.bucketId->mat.foliage)) {
          const float shadowHeight = MeshLevels::screenHeight(worldHeight, distance, py, 1080);
          const bool boughCrown = obj.type==DrawCommands::Static && mesh->treeBough && obj.levelSub==mesh->treeBough->sourceSub;
          const uint8_t shadowNear = boughCrown && shadowLevels ? 0 : level.glb;
          const uint8_t previousNear = boughCrown && shadowLevels ? 0 : obj.level.glb;
          const bool wasSeparate = obj.shadowLevel!=previousNear;
          shadowLevel = fullShadows ? 0 : MeshLevels::pickShadow(mesh->levels.size(), obj.shadowLevel, wasSeparate,
                                                               shadowHeight, shadowNear, shadowLevels, nearPx);
          if(vsmStats)
            shadowCoarse = shadowLevels && !MeshLevels::shadowUsesVisual(shadowHeight, wasSeparate, nearPx);
          if(probePx && obj.bandCluster==uint32_t(-1)) {
            const bool probeWasSeparate = obj.shadowProbeLevel!=previousNear;
            const uint8_t probeLevel = fullShadows ? 0 : MeshLevels::pickShadow(mesh->levels.size(), obj.shadowProbeLevel,
                                                                              probeWasSeparate, shadowHeight, shadowNear,
                                                                              shadowLevels, *probePx);
            obj.shadowProbeLevel = probeLevel;
            probeChanged = probeLevel!=shadowLevel;
            if(obj.visible && drawStatic) {
              const auto [first, meshlets] = mesh->levelMeshlets(obj.iboOff, obj.iboLen, probeLevel);
              const auto triangles = mesh->shadowProbeTriangles(first, meshlets);
              if(shadowLevels && !MeshLevels::shadowUsesVisual(shadowHeight, probeWasSeparate, *probePx)) {
                shadowProbe.coarseTrees += obj.levelSub==0;
                shadowProbe.coarseMeshlets += meshlets;
                shadowProbe.coarseTriangles += triangles;
                }
              if(probeChanged) {
                const auto [oldFirst, oldMeshlets] = mesh->levelMeshlets(obj.iboOff, obj.iboLen, shadowLevel);
                shadowProbe.changedTrees += obj.levelSub==0;
                shadowProbe.oldMeshlets += oldMeshlets;
                shadowProbe.oldTriangles += mesh->shadowProbeTriangles(oldFirst, oldMeshlets);
                shadowProbe.newMeshlets += meshlets;
                shadowProbe.newTriangles += triangles;
                }
              }
            }
          }
        if(obj.bandCluster!=uint32_t(-1)) {
          bandShadowHeight = height*1080.f/float(resY);
          sunFlags = updateLevelBand(obj, height, bandShadowHeight, shadowLevels, fullShadows, level, shadowLevel, shadowCoarse);
          }
        if(staticInstance && materialMaps && !level.impostor() &&
           HiZOccluders::canopy(obj.bucketId->mat.foliage, obj.alpha==Material::AlphaTest)) {
          const bool cut = obj.type==DrawCommands::Static && mesh->treeBough && obj.levelSub==mesh->treeBough->sourceSub;
          const float cutL2Px = cut && mesh->levels.size()>1 ? mesh->levels[1].px : 0.f;
          if((cut || obj.bucketId->mat.normal!=nullptr) && MeshLevels::canopyUsesVertexNormal(level.glb, height, cutL2Px))
            joint |= MeshLevels::CanopyVertexNormal;
          }
        }
      if(staticInstance && obj.animPtr!=joint) {
        // The otherwise idle animation slot holds the impostor joint and the crown's normal-map choice.
        obj.animPtr = joint;
        obj.objInstance.set(&joint, offsetof(InstanceDesc,animPtr), sizeof(joint));
        if(!obj.bandInstance.isEmpty())
          obj.bandInstance.set(&joint, offsetof(InstanceDesc,animPtr), sizeof(joint));
        }
      if(obj.levelSub==0 && !level.impostor() && !obj.clusterLod)
        ++count[level.glb];
      const bool pushFull = drawImpostor(level,joint);
      if(pushFull)
        impostorDraws.push_back(id);
      if(cacheable) {
        obj.lodKey          = key;
        obj.lodDeform       = obj.deformCount;
        obj.lodHeight       = height;
        obj.lodShadowHeight = bandShadowHeight;
        }
      if(obj.deformCount>0)
        obj.lodKey = 0; // a deformed object selects nothing; its return must select anew
      if(hit) {
        FrameProfile::add(FrameProfile::Amount::LevelsVerified,1);
        if(!(level==pLevel && shadowLevel==pShadow && joint==pJoint && sunFlags==pSun && pushFull==pushCache))
          FrameProfile::add(FrameProfile::Amount::LodCacheMismatch,1);
        }
      FrameProfile::add(FrameProfile::Amount::LevelsComputed,1);
    }
    if(obj.pagedInstanceId!=uint32_t(-1)) {
      if(level==obj.level && shadowLevel==obj.shadowLevel)
        continue;
      if(level.impostor()!=obj.level.impostor())
        ClusterPagePool::inst().setInstanceShadowOnly(obj.pagedInstanceId, level.impostor());
      obj.level = level;
      obj.shadowLevel = shadowLevel;
      continue;
      }
    auto& c = clustersMem[obj.clusterId];
    const auto command = level.impostor() ? obj.impostorShadowCmd : obj.cmdId;
    if(obj.clusterLod) {
      if(level==obj.level && c.commandId==command)
        continue;
      obj.level = level;
      obj.shadowLevel = shadowLevel;
      if(c.commandId!=command) {
        for(uint32_t k=0; k<obj.clusterCount; ++k) {
          clustersMem.bumpHistory(obj.clusterId+k);
          clustersMem[obj.clusterId+k].commandId = command;
          }
        clustersMem.markClusters(obj.clusterId, obj.clusterCount);
        }
      continue;
      }
    auto  sc = clustersMem.shadow(obj.clusterId);
    const bool separateShadow = shadowLevel!=level.glb;
    uint32_t shadowCommand = separateShadow ? obj.cmdId : (sc.commandId & 0xFFFFu);
    shadowCommand |= sunFlags;
    if(vsmStats && (sc.commandId & (DrawClusters::ShadowVisual | DrawClusters::ShadowCoarse))!=0) {
      shadowCommand |= shadowCoarse ? DrawClusters::ShadowCoarse : DrawClusters::ShadowVisual;
      if(probeChanged)
        shadowCommand |= DrawClusters::ShadowProbeChanged;
      }
    if(level==obj.level && c.commandId==command && shadowLevel==obj.shadowLevel &&
       sc.commandId==shadowCommand)
      continue;
    obj.level = level;
    obj.shadowLevel = shadowLevel;
    const auto range = drawnMeshlets(obj);
    if(c.commandId!=command || c.firstMeshlet!=range.first || c.meshletCount!=(obj.visible ? range.second : 0u)) {
      clustersMem.bumpHistory(obj.clusterId);
      c.commandId    = command;
      c.firstMeshlet = range.first;
      c.meshletCount = obj.visible ? range.second : 0u;
      clustersMem.markClusters(obj.clusterId);
      }
    sc.commandId = shadowCommand;
    if(separateShadow) {
      const auto shadow = mesh->levelMeshlets(obj.iboOff, obj.iboLen, shadowLevel);
      sc.firstMeshlet = shadow.first;
      sc.meshletCount = shadow.second;
      // The regular command has room for the full GLB, even when the impostor command only reserves the last one.
      } else {
      sc.firstMeshlet = 0;
      sc.meshletCount = 0;
      }
    clustersMem.setShadow(obj.clusterId, sc);
    }
  // the objects of the first submesh of their meshes: one an object with levels, a spruce of bark and boughs once
  FrameProfile::add(FrameProfile::Amount::MeshLevel0, count[0]);
  FrameProfile::add(FrameProfile::Amount::MeshLevel1, count[1]);
  FrameProfile::add(FrameProfile::Amount::MeshLevel2, count[2]);
  FrameProfile::add(FrameProfile::Amount::MeshLevel3, count[3]);
  FrameProfile::add(FrameProfile::Amount::MeshLevel4, count[4]);
  FrameProfile::add(FrameProfile::Amount::MeshImpostors, impostorDraws.size());
  }

void VisualObjects::logVsmShadowProbe(uint64_t frameNo) const {
  if(const auto px = MeshLevels::shadowProbePx()) {
    const auto& p = shadowProbe;
    Log::i("vsm shadow probe ", frameNo, " px=", *px, " coarse=", p.coarseTrees, "/", p.coarseMeshlets, "/", p.coarseTriangles,
           " changed=", p.changedTrees, " old=", p.oldMeshlets, "/", p.oldTriangles, " new=", p.newMeshlets, "/", p.newTriangles);
    }
  }

// Legacy wind (the original's WIND/WIND_ALT vegetation): the matrix is a pure function of the world clock and the
// placement, so an object outside every view keeps its last matrix until a view reaches it again — there is no debt
// to catch up. The test is the animation LOD's conservative one (world/animationlod.h): the main frustum, both
// shadow cascades and a camera radius, the sphere grown by the wave amplitude and a margin. A cleared shadow
// frustum rejects everything. OPENGOTHIC_WIND_LOD=0 computes every object every frame, as before.
// OPENGOTHIC_WIND_PARALLEL=0 keeps the loop on the caller; by default the objects are dealt to the worker pool:
// the matrix is pure, and the writes of updateInstance are disjoint per object (instance slots, cluster spheres)
// or atomic (the dirty bits, the bough transforms), so the result does not depend on the order; the join orders
// the writes before the storage commit.
void VisualObjects::preFrameUpdateWind() {
  if(objectsWind.empty())
    return;
  static const bool lod = []{
    const char* e = std::getenv("OPENGOTHIC_WIND_LOD");
    return e==nullptr || e[0]!='0';
    }();
  static const bool par = []{
    const char* e = std::getenv("OPENGOTHIC_WIND_PARALLEL");
    return e==nullptr || e[0]!='0';
    }();
  constexpr float Margin       = 100.f;   // cm, on top of the wave amplitude
  constexpr float CameraRadius = 3000.f;  // cm, the animation LOD's shadow reach
  constexpr float CameraRadiusSq = CameraRadius*CameraRadius;

  if(windEntriesDirty) {
    windEntries.clear();
    windEntries.reserve(objectsWind.size());
    for(size_t id : objectsWind)
      windEntries.push_back(WindEntry{uint32_t(id), {}, 0.f, false});
    std::sort(windEntries.begin(), windEntries.end(), [](const WindEntry& a, const WindEntry& b){
      return a.id < b.id;
      });
    for(auto& e : windEntries) {
      auto& object = objects[e.id];
      const auto* mesh   = object.bucketId->staticMesh;
      if(mesh!=nullptr) {
        const auto& box = mesh->bbox.bbox;
        Vec3 middle = (box[0]+box[1])*0.5f;
        object.pos.project(middle);
        const Vec3 x(object.pos.at(0,0),object.pos.at(0,1),object.pos.at(0,2));
        const Vec3 y(object.pos.at(1,0),object.pos.at(1,1),object.pos.at(1,2));
        const Vec3 z(object.pos.at(2,0),object.pos.at(2,1),object.pos.at(2,2));
        const float scale = std::sqrt(Vec3::dotProduct(x,x)+Vec3::dotProduct(y,y)+Vec3::dotProduct(z,z));
        e.center    = middle;
        const float dispGrow = std::max(Displacement::enabled() ? object.bucketId->mat.displacement.maxAbsCm() : 0.f,
                                        object.bucketId->mat.maxWaterDisplacementCm());
        e.radius    = mesh->bbox.rConservative*scale + object.bucketId->mat.waveMaxAmplitude + dispGrow + Margin;
        e.hasBounds = true;
        }
      }
    windEntriesDirty = false;
    }

  const auto& main = scene.frustrum[SceneGlobals::V_Main];
  const auto& sh0  = scene.frustrum[SceneGlobals::V_Shadow0];
  const auto& sh1  = scene.frustrum[SceneGlobals::V_Shadow1];
  const Vec3  cam  = scene.camPos();
  const auto  windFrame = WorldWind::frameParams(scene.tickCount, scene.windPeriod,
                                                 scene.zWindEnabled, scene.windScale, scene.legacyWind);
  const bool  profiled  = FrameProfile::enabled();

  auto processRange = [&](size_t begin, size_t end, uint64_t& outComp, uint64_t& outSkip) {
    uint64_t comp = 0, skip = 0;
    for(size_t i = begin; i < end; ++i) {
      const auto& e = windEntries[i];
      if(lod && e.hasBounds) {
        const bool near = (e.center-cam).quadLength() < CameraRadiusSq;
        if(!near && !main.testPoint(e.center,e.radius) &&
           !sh0.testPoint(e.center,e.radius) && !sh1.testPoint(e.center,e.radius)) {
          ++skip;
          continue;
          }
        }
      const auto& object = objects[e.id];
      auto position = WorldWind::shaderMatrix(object.pos, windFrame, object.wind, object.windIntensity);
      updateInstance(e.id, &position, true);
      ++comp;
      }
    outComp = comp;
    outSkip = skip;
    };

  uint64_t totalComputed = 0, totalSkipped = 0;
  if(par && windEntries.size() > 4096) {
    constexpr size_t Chunk = 512;
    const size_t nChunks = (windEntries.size() + Chunk - 1) / Chunk;
    std::atomic<uint64_t> compAcc{0}, skipAcc{0};
    Workers::parallelTasks(nChunks, [&](size_t c) {
      const size_t b = c * Chunk;
      const size_t e = std::min(b + Chunk, windEntries.size());
      uint64_t lc = 0, ls = 0;
      processRange(b, e, lc, ls);
      if(profiled) {
        compAcc.fetch_add(lc, std::memory_order_relaxed);
        skipAcc.fetch_add(ls, std::memory_order_relaxed);
        }
      });
    totalComputed = compAcc.load(std::memory_order_relaxed);
    totalSkipped  = skipAcc.load(std::memory_order_relaxed);
    } else {
    processRange(0, windEntries.size(), totalComputed, totalSkipped);
    }
  if(profiled) {
    FrameProfile::add(FrameProfile::Amount::WindComputed, totalComputed);
    FrameProfile::add(FrameProfile::Amount::WindSkipped,  totalSkipped);
    }
  }

// Levels of detail of strands (reports/content/2026-11-npc-hair/lod.md). A hair is thinner than a pixel, so the
// ribbon is drawn a pixel wide with the hair's share of it as its cover (strandRibbon, vertex_process.glsl). As
// long as it stays under a pixel, a few hairs can be drawn as one that is as wide as all of them: the cover of the
// hair on screen is the same, and the work of culling, vertices and pixels falls with the count. The meshlets of
// strands are dealt out evenly (groommesh.cpp), so a level is the start of the list: the cluster draws that many
// meshlets and the instance tells the vertex shader how much wider a strand is.
//   OPENGOTHIC_GROOM_LOD=<pixels>  hairs are merged until one is this wide on screen (0.5 by default); 0: no levels
void VisualObjects::preFrameUpdateStrands() {
  if(objectsStrand.empty())
    return;
  static const float merged = []{
    const char* e = std::getenv("OPENGOTHIC_GROOM_LOD");
    return e!=nullptr ? std::max(0.f,float(std::atof(e))) : 0.5f;
    }();
  static const int   Steps    = 8;                 // levels per halving of the count
  static const float ShareMin = 0.02f;             // a far head keeps this much: a few hundred hairs
  const float py   = std::abs(scene.proj.at(1,1));
  const float resY = float(scene.screenRes().y);
  if(py<=0 || resY<=0)
    return;

  for(auto id:objectsStrand) {
    auto&          obj      = objects[id];
    const uint32_t meshlets = obj.iboLen/PackedMesh::MaxInd;
    const auto*    mesh     = obj.bucketId->staticMesh;
    float          share    = 1;
    if(merged>0 && mesh!=nullptr && mesh->strandWidth>0) {
      const Vec3  at    = Vec3(obj.pos.at(3,0), obj.pos.at(3,1), obj.pos.at(3,2));
      const float scale = Vec3(obj.pos.at(0,0), obj.pos.at(0,1), obj.pos.at(0,2)).length();
      const float depth = std::max((at-scene.camPos()).length(), 1.f);
      const float pixel = 2.f*depth/(py*resY);     // a pixel at the head, in the world's units
      share = std::clamp(mesh->strandWidth*scale/(merged*pixel), ShareMin, 1.f);
      }
    // the level moves only when the wanted one is a whole step away: no flicker between two counts
    const float want  = -float(Steps)*std::log2(share);
    int         level = obj.strandLevel;
    if(std::abs(want-float(level))>=1.f)
      level = int(std::lround(want));
    level = std::clamp(level, 0, 255);
    const uint32_t count = std::clamp(uint32_t(std::ceil(float(meshlets)*std::exp2(-float(level)/float(Steps)))), 1u, meshlets);
    obj.strandLevel = uint8_t(level);
    if(count==obj.strandMeshlets)
      continue;
    obj.strandMeshlets = count;
    obj.strandWider    = float(meshlets)/float(count);
    if(obj.visible) {
      clustersMem[obj.clusterId].meshletCount = count;
      clustersMem.markClusters(obj.clusterId);
      }
    updateInstance(id);
    }
  }

void VisualObjects::preFrameUpdateMorph() {
  for(auto it=objectsMorph.begin(); it!=objectsMorph.end(); ) {
    auto& obj = objects[*it];

    bool reschedule = false;
    MorphData data = {};
    for(size_t i=0; i<Resources::MAX_MORPH_LAYERS; ++i) {
      auto&    ani  = obj.morphAnim[i];
      auto&    bk   = *obj.bucketId;
      auto&    anim = (*bk.staticMesh->morph.anim)[ani.id];
      uint64_t time = (scene.tickCount-ani.timeStart);

      float    alpha     = float(time%anim.tickPerFrame)/float(anim.tickPerFrame);
      float    intensity = ani.intensity*morphWeight(obj,ani);

      if(scene.tickCount>ani.timeUntil) {
        data.morph[i].intensity = 0;
        continue;
        }

      // a still face (S_ANGRY) is watched too while it fades in, or has an end time to go at
      const bool fadingIn = !ani.manual && anim.blendIn>0 && float(time)*anim.blendIn<1;
      if(anim.numFrames>1 || ani.manual || ani.timeUntil!=uint64_t(-1) || fadingIn)
        reschedule = true;

      const uint32_t samplesPerFrame = uint32_t(anim.samplesPerFrame);
      if(ani.manual) {
        data.morph[i].indexOffset = uint32_t(anim.index);
        data.morph[i].sample0     = ani.frame0*samplesPerFrame;
        data.morph[i].sample1     = ani.frame1*samplesPerFrame;
        data.morph[i].alpha       = uint16_t(ani.alpha*uint16_t(-1));
        data.morph[i].intensity   = uint16_t(intensity*uint16_t(-1));
        continue;
        }
      data.morph[i].indexOffset = uint32_t(anim.index);
      data.morph[i].sample0     = uint32_t((time/anim.tickPerFrame+0)%anim.numFrames)*samplesPerFrame;
      data.morph[i].sample1     = uint32_t((time/anim.tickPerFrame+1)%anim.numFrames)*samplesPerFrame;
      data.morph[i].alpha       = uint16_t(alpha*uint16_t(-1));
      data.morph[i].intensity   = uint16_t(intensity*uint16_t(-1));
      }

    obj.objMorphAnim.set(&data, 0, sizeof(data));
    if(!reschedule)
      it = objectsMorph.erase(it); else
      it++;
    }
  }

void VisualObjects::visibilityPass(Tempest::Encoder<Tempest::CommandBuffer> &cmd, int pass, bool history,
                                   bool visBufferActive, bool skipVisEligible) {
  drawCmd.visibilityPass(cmd, pass, history, visBufferActive, skipVisEligible);
  }

void VisualObjects::visibilityStats(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId) {
  drawCmd.visibilityStats(cmd, fId);
  }

void VisualObjects::visibilityVsm(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Tempest::StorageBuffer* geometryStats,
                                  const Tempest::StorageBuffer* vsmPageListOverride, DrawCommands::VsmPassMode mode,
                                  const Tempest::StorageBuffer* vsmStaticDirtyInd) {
  drawCmd.visibilityVsm(cmd, geometryStats, vsmPageListOverride, mode, vsmStaticDirtyInd);
  }

void VisualObjects::drawMultiply(Tempest::Encoder<Tempest::CommandBuffer>& cmd) {
  drawCmd.drawCommon(cmd, SceneGlobals::V_Main, Material::Multiply);
  drawCmd.drawCommon(cmd, SceneGlobals::V_Main, Material::Multiply2);
  }

void VisualObjects::drawTranslucent(Tempest::Encoder<Tempest::CommandBuffer>& cmd) {
  // return;
  drawCmd.drawCommon(cmd, SceneGlobals::V_Main, Material::Ghost);
  drawCmd.drawCommon(cmd, SceneGlobals::V_Main, Material::AdditiveLight);
  drawCmd.drawCommon(cmd, SceneGlobals::V_Main, Material::Waterfall);
  drawCmd.drawCommon(cmd, SceneGlobals::V_Main, Material::Transparent);
  }

bool VisualObjects::hasVisibleWater(const Frustrum& fr) {
  refreshIds(objectsWater, waterIds, waterIdsDirty);
  for(auto id : waterIds) {
    const auto& obj = objects[id];
    if(!obj.visible || obj.isEmpty())
      continue;
    for(uint32_t i=0; i<obj.clusterCount; ++i) {
      const auto& c = clustersMem[obj.clusterId + i];
      if(c.r<=0.f || c.meshletCount==0)
        continue;
      if(fr.testPoint(c.pos, c.r + 200.f))
        return true;
      }
    }
  return false;
  }

void VisualObjects::drawWater(Tempest::Encoder<Tempest::CommandBuffer>& cmd) {
  // return;
  drawCmd.drawCommon(cmd, SceneGlobals::V_Main, Material::Water);
  }

void VisualObjects::drawGBuffer(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId, DrawCommands::HistoryDraw history,
                                uint32_t skipSkinnedVisBeforeCmdId) {
  drawCmd.drawCommon(cmd, SceneGlobals::V_Main, Material::Solid, history, skipSkinnedVisBeforeCmdId);
  drawCmd.drawCommon(cmd, SceneGlobals::V_Main, Material::AlphaTest, history);
  drawImpostors(cmd, fId, history!=DrawCommands::HistoryDraw::Off);
  }

void VisualObjects::prepareImpostors(uint8_t fId) {
  auto& pub = impostorPub[fId];
  pub.clear();
  if(impostorDraws.empty())
    return;

  const auto meshOf = [this](size_t id) { return objects[id].bucketId->staticMesh; };
  std::sort(impostorDraws.begin(), impostorDraws.end(), [&](size_t a, size_t b) {
    return std::less<const StaticMesh*>()(meshOf(a), meshOf(b));
    });
  impostorInstances.resize(impostorDraws.size());
  const uint32_t lightFlags = (CrownLight::enabled() ? 0u : 1u) |
                              ((FoliageWind::enabled() & FoliageWind::Light)!=0 ? 0u : 2u);
  for(size_t i=0; i<impostorDraws.size(); ++i) {
    const auto& obj = objects[impostorDraws[i]];
    auto& instance  = impostorInstances[i];
    std::copy_n(obj.pos.data(), 16, instance.transform);
    instance.info[0] = clustersMem[obj.clusterId].instanceId;
    instance.info[1] = lightFlags;
    instance.info[2] = obj.animPtr & ~MeshLevels::CanopyVertexNormal;
    instance.info[3] = 0u;
    const auto* mesh = meshOf(impostorDraws[i]);
    if(mesh->crownRays())
      instance.info[1] |= 4u;
    if(mesh->pagedAsset && mesh->pagedAsset->hasVoxels) {
      // The impostor draws the whole tree, even when the submitting submesh is bark.
      for(const auto& sub : mesh->sub)
        if(sub.material.foliage.translucency>0.f)
          instance.info[3] = FoliageBush::packOpt(sub.material.foliage);
      }
    }

  auto& buffer = impostorBuffer[fId];
  const size_t bytes = impostorInstances.size()*sizeof(ImpostorInstance);
  if(buffer.byteSize()<bytes) {
    Resources::recycle(std::move(buffer));
    buffer = Resources::device().ssbo(Tempest::BufferHeap::Upload, Tempest::Uninitialized, std::max<size_t>(4096,bytes+bytes/2));
    }
  buffer.update(impostorInstances.data(), 0, bytes);

  for(size_t first=0; first<impostorDraws.size();) {
    const auto* mesh = meshOf(impostorDraws[first]);
    size_t end = first+1;
    while(end<impostorDraws.size() && meshOf(impostorDraws[end])==mesh)
      ++end;
    ImpostorPub run;
    run.joint = mesh->treeBough!=nullptr;
    const Vec3 lo = mesh->bbox.bbox[0], hi = mesh->bbox.bbox[1];
    const Vec3 center = (lo+hi)*0.5f;
    run.push  = Vec4(center.x, center.y, center.z, (hi-lo).length()*0.5f);
    for(size_t t=0; t<3; ++t)
      run.tex[t] = mesh->impostor.textures[t].shared();
    run.first = first;
    run.count = end-first;
    pub.push_back(std::move(run));
    first = end;
    }
  }

void VisualObjects::drawImpostors(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId, bool history) {
  const auto& pub = impostorPub[fId];
  if(pub.empty() || (DrawCommands::hiddenTypes & (1u << DrawCommands::Static))!=0)
    return;

  const auto sampler = Sampler::trillinear(ClampMode::ClampToEdge);
  const auto& shaders = Shaders::inst();
  bool joint = pub.front().joint;
  cmd.setPipeline(shaders.impostorPipeline(history, joint));
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, impostorBuffer[fId]);
  for(const auto& run:pub) {
    if(joint!=run.joint) {
      joint = run.joint;
      cmd.setPipeline(shaders.impostorPipeline(history, joint));
      }
    cmd.setPushData(run.push);
    cmd.setBinding(2, run.tex[0], sampler);
    cmd.setBinding(3, run.tex[1], sampler);
    if(Shaders::options().doMaterialMaps)
      cmd.setBinding(4, run.tex[2], sampler);
    cmd.draw(nullptr, 0, 6, run.first, run.count);
    }
  }

void VisualObjects::drawShadow(Tempest::Encoder<Tempest::CommandBuffer>& cmd, int layer) {
  // return;
  auto view = SceneGlobals::VisCamera(SceneGlobals::V_Shadow0 + layer);
  drawCmd.drawCommon(cmd, view, Material::Solid);
  drawCmd.drawCommon(cmd, view, Material::AlphaTest);
  }

void VisualObjects::drawVsm(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                            const Tempest::StorageBuffer* vsmPageListOverride) {
  drawCmd.drawVsm(cmd, vsmPageListOverride);
  }

void VisualObjects::drawHiZ(Tempest::Encoder<Tempest::CommandBuffer>& cmd) {
  drawCmd.drawHiZ(cmd);
  }

void VisualObjects::postFrameupdate() {
  instanceMem.join();
  }

void VisualObjects::updateRtScene(RtScene& out, Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId) {
  {
    std::lock_guard<std::mutex> guard(rtSync);
    std::swap(rtDirty, rtDirtyFrame);
    std::swap(rtFreed, rtFreedFrame);
    for(auto id:rtDirtyFrame)
      if(id<objects.size())
        objects[id].rtDirty = false;
  }
  for(auto slot:rtFreedFrame)
    out.freeSlot(slot);
  for(auto id:rtDirtyFrame)
    if(id<objects.size())
      updateRtSlot(out, objects[id]);
  rtFreedFrame.clear();
  rtDirtyFrame.clear();

  {
    // the BLAS of Landscapes: a chunk comes with its publication and goes when it is released
    std::lock_guard<std::mutex> guard(rtSync);
    std::swap(rtLandscapeDirty, rtLandscapeDirtyFrame);
    for(auto id:rtLandscapeDirtyFrame) {
      auto& l = rtLandscapes[id];
      l.dirty = false;
      if(!l.used)
        continue;
      if(l.slot==RtScene::NoSlot)
        l.slot = out.allocSlot();
      out.setLandscapeSlot(l.slot, *l.blas, l.alpha, l.geom.data(), l.geom.size(), l.visible);
      }
    rtLandscapeDirtyFrame.clear();
  }
  out.commit(cmd, fId);
  }

size_t VisualObjects::addRtLandscape(const AccelerationStructure& blas, Material::AlphaFunc alpha,
                                     std::vector<RtScene::Geometry> geom) {
  std::lock_guard<std::mutex> guard(rtSync);
  size_t id = rtLandscapes.size();
  if(!rtLandscapesFree.empty()) {
    id = rtLandscapesFree.back();
    rtLandscapesFree.pop_back();
    } else {
    rtLandscapes.emplace_back();
    }
  auto& l = rtLandscapes[id];
  l.blas    = &blas;
  l.geom    = std::move(geom);
  l.alpha   = alpha;
  l.slot    = RtScene::NoSlot;
  l.used    = true;
  l.visible = true;
  if(!l.dirty) {
    l.dirty = true;
    rtLandscapeDirty.push_back(id);
    }
  return id;
  }

void VisualObjects::setRtLandscapeVisible(size_t id, bool visible) {
  std::lock_guard<std::mutex> guard(rtSync);
  auto& l = rtLandscapes[id];
  if(l.visible==visible)
    return;
  l.visible = visible;
  if(!l.dirty) {
    l.dirty = true;
    rtLandscapeDirty.push_back(id);
    }
  }

void VisualObjects::freeRtLandscape(size_t id) {
  std::lock_guard<std::mutex> guard(rtSync);
  auto& l = rtLandscapes[id];
  // the slot goes at the next frame, as an object's; a dirty mark left behind finds the record unused or reused
  if(l.slot!=RtScene::NoSlot)
    rtFreed.push_back(l.slot);
  l.blas = nullptr;
  l.geom.clear();
  l.slot = RtScene::NoSlot;
  l.used = false;
  rtLandscapesFree.push_back(id);
  }

void VisualObjects::dbgClusters(Tempest::Painter& p, Vec2 wsz) {
  auto cam = GameServices::inst().camera();
  if(cam==nullptr)
    return;
  /*
  for(auto& c:clusters) {
    dbgDraw(p, wsz, *cam, c);
    }
  */

  /*
  if(auto pl = GameServices::inst().player()) {
    Cluster cx;
    cx.pos = pl->position();
    cx.r   = 100;
    dbgDraw(p, wsz, *cam, cx);
    }
  */
  }

void VisualObjects::dbgDraw(Tempest::Painter& p, Vec2 wsz, const Camera& cam, const DrawClusters::Cluster& cx) {
  auto  c       = cx.pos;
  auto  project = cam.projective();

  cam.view().project(c);
  //const vec3  c     = (scene.view * vec4(sphere.xyz, 1)).xyz;
  const float R     = cx.r;
  const float znear = cam.zNear();
  if(c.z - R < znear)
    ;//return;

  // depthMin = znear / (c.z + r);
  // float z = c.z + R;
  // depthMin  = scene.project[3][2]/z + scene.project[2][2];

  float P00 = project[0][0];
  float P11 = project[1][1];

  Vec3  cr   = c * R;
  float czr2 = c.z * c.z - R * R;

  float vx   = std::sqrt(c.x * c.x + czr2);
  float minx = (vx * c.x - cr.z) / (vx * c.z + cr.x);
  float maxx = (vx * c.x + cr.z) / (vx * c.z - cr.x);

  float vy   = std::sqrt(c.y * c.y + czr2);
  float miny = (vy * c.y - cr.z) / (vy * c.z + cr.y);
  float maxy = (vy * c.y + cr.z) / (vy * c.z - cr.y);

  Vec4 aabb;
  aabb = Vec4(minx * P00, miny * P11, maxx * P00, maxy * P11);
  aabb = aabb*0.5 + Vec4(0.5);

  aabb.x = aabb.x * wsz.x;
  aabb.z = aabb.z * wsz.x;

  aabb.y = aabb.y * wsz.y;
  aabb.w = aabb.w * wsz.y;

  if(aabb.x>=aabb.z)
    Log::d("");
  if(aabb.y>=aabb.w)
    Log::d("");

  p.setBrush(Color(0,0,1,0.1f));
  p.drawRect(int(aabb.x), int(aabb.y), int(aabb.z-aabb.x), int(aabb.w-aabb.y));
  }

void VisualObjects::dbgDrawBBox(Tempest::Painter& p, Tempest::Vec2 wsz, const Camera& cam, const DrawClusters::Cluster& c) {
  /*
  auto& b       = buckets[c.bucketId];
  auto  project = cam.viewProj();

  Vec4  aabb     = Vec4(1, 1, -1, -1);
  float depthMin = 1;
  for(uint32_t i=0; i<8; ++i) {
    float x = b[i&0x1 ? 1 : 0].x;
    float y = b[i&0x2 ? 1 : 0].y;
    float z = b[i&0x4 ? 1 : 0].z;

    const Vec3 pos = Vec3(x, y, z);
    Vec4 trPos = Vec4(pos,1.0);
    trPos = Vec4(obj.mat*trPos, 1.0);
    trPos = scene.viewProject*trPos;
    if(trPos.w<znear || false) {
      depthMin = 0;
      aabb     = vec4(0,0,1,1);
      return true;
      }

    vec3 bp = trPos.xyz/trPos.w;

    aabb.xy  = min(aabb.xy,  bp.xy);
    aabb.zw  = max(aabb.zw,  bp.xy);
    depthMin = min(depthMin, bp.z);
    }
  aabb = aabb*0.5 + Vec4(0.5);

  aabb.x = aabb.x * wsz.x;
  aabb.z = aabb.z * wsz.x;

  aabb.y = aabb.y * wsz.y;
  aabb.w = aabb.w * wsz.y;

  if(aabb.x>=aabb.z)
    Log::d("");
  if(aabb.y>=aabb.w)
    Log::d("");

  p.setBrush(Color(0,0,1,0.1f));
  p.drawRect(int(aabb.x), int(aabb.y), int(aabb.z-aabb.x), int(aabb.w-aabb.y));
  */
  }

