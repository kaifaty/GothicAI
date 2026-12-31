#include "visualobjects.h"
#include "visualobjects_internal.h"

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <stdexcept>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <mutex>
#include <span>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

#include "asset/worldtypes.h"
#include "graphics/bounds.h"
#include "graphics/clusterpagepool.h"
#include "graphics/displacement.h"
#include "graphics/drawbuckets.h"
#include "graphics/drawclusters.h"
#include "graphics/drawcommands.h"
#include "graphics/foliagetree.h"
#include "graphics/instancestorage.h"
#include "graphics/material.h"
#include "graphics/mesh/submesh/animmesh.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/mesh/submesh/staticmesh.h"
#include "graphics/meshlevels.h"
#include "graphics/sceneglobals.h"
#include "graphics/skinwrinkle.h"
#include "resources.h"

using namespace Tempest;

void VisualObjects::Item::setObjMatrix(const Tempest::Matrix4x4& pos) {
  setObjMatrix(pos,Vec3(pos[3][0],pos[3][1],pos[3][2]));
  }

void VisualObjects::Item::setObjMatrix(const Tempest::Matrix4x4& pos, const Vec3& texturePosition) {
  if(owner!=nullptr) {
    auto& obj = owner->objects[id];
    if(obj.pos==pos) {
      if(obj.textureCategory==ResourceTypes::TextureCategory::Static) {
        std::lock_guard<std::recursive_mutex> guard(owner->textureSync);
        const auto* tex = owner->tryTextureState(obj);
        if(tex==nullptr || !tex->texturePlaced || tex->texturePosition!=texturePosition)
          setTexturePosition(texturePosition);
        }
      return;
      }
    owner->updateRtAs(id);
    ++obj.posStamp; // the level cache's selection inputs moved
    obj.lodLoSq = 1.f;
    obj.lodHiSq = 0.f;
    if(obj.levelSub!=NoLevels && !owner->levelsIdsDirty)
      owner->levelEntries[obj.levelEntry].invalidateInterval();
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
    if(obj.tree)
      owner->treeMoved(obj,pos);
    obj.pos = pos;
    if(obj.textureCategory==ResourceTypes::TextureCategory::Static)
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

// The dense GPU job list can move a surviving tree into another slot
// during a handoff. If a separate edit can change cache eligibility,
// keep immediate invalidation for this frame, including the old tail.
void VisualObjects::Item::markCrownEdit() {
  const auto& obj = owner->objects[id];
  if(obj.type!=DrawCommands::Static || obj.pagedInstanceId==uint32_t(-1))
    return;
  std::lock_guard<std::recursive_mutex> guard(owner->textureSync);
  owner->pendingVsm.crownEdit = true;
  }

void VisualObjects::Item::setFatness(float f) {
  if(owner!=nullptr) {
    if(owner->objects[id].fatness == f)
      return;
    markCrownEdit();
    owner->objects[id].fatness = f;
    owner->updateInstance(id);
    }
  }

void VisualObjects::Item::setRootSlope(uint32_t packedSlope) {
  if(owner==nullptr)
    return;
  auto& obj = owner->objects[id];
  const auto* mesh = obj.bucketId->staticMesh;
  if(obj.type!=DrawCommands::Static || !mesh || mesh->pagedAsset || mesh->impostor.px>0.f ||
     mesh->treeBough || !FoliageTree::isTree(obj.bucketId->mat.foliage))
    throw std::invalid_argument("root_slope requires a static tree without paged geometry, boughs or impostors");
  // Static trees without impostor blending have the low 30 animation bits free.
  // Reserve bit 29 and two biased 12-bit gradients. Keep the canopy normal bit.
  obj.rootSlope = 0x20000000u | packedSlope;
  owner->clustersMem[obj.clusterId].r += 250.f;
  owner->clustersMem.markClusters(obj.clusterId);
  owner->updateInstance(id);
  }

void VisualObjects::Item::updateCrownSector(std::vector<Item>& crowns, std::span<const Matrix4x4> transforms,
                                             uint32_t capacity, uint8_t amount, bool prefetch, const Vec3& center, float radius,
                                             const ClusterPageAsset* wood) {
  // Keep the proxy, shadow ownership and member lifetimes in one publication.
  std::lock_guard<std::recursive_mutex> guard(owner->textureSync);
  const auto& proxy = owner->objects[id];
  const auto* mesh = proxy.bucketId->staticMesh;
  if(!proxy.sectorCrown || mesh==nullptr || amount>64 || (prefetch && amount!=64))
    throw std::logic_error("invalid crown sector");
  const auto before = owner->vsmStaticRev();
  const bool drawMembers = amount<64;
  const bool shown = !crowns.empty() && owner->objects[crowns.front().id].visible;
  const bool switchCaster = drawMembers!=shown;
  const bool visibility = (amount!=0)!=proxy.visible;
  const bool resident = drawMembers || prefetch;
  const bool resize = resident==crowns.empty();
  if(resident && crowns.empty()) {
    const uint32_t index = wood ? 0u : 1u;
    const auto& part = mesh->sub.at(index);
    for(const auto& at:transforms) {
      auto crown = owner->get(*mesh,part.material,part.iboOffset,part.iboLength,true,index,&at,wood,capacity);
      if(crown.isEmpty())
        throw std::runtime_error("missing paged crown");
      if(prefetch)
        crown.setVisible(false);
      crowns.push_back(std::move(crown));
      }
    }
  else if(!resident)
    crowns.clear();
  else if(switchCaster)
    for(auto& crown: crowns)
      crown.setVisible(drawMembers);
  for(auto& crown: crowns)
    crown.setCrownFade(amount);
  setCrownFade(amount);
  if(visibility)
    setVisible(amount!=0);

  // Only fold the exact, known set of static revisions into the spatial
  // invalidation. An unrelated revision preserves the full-cache fallback.
  auto& pending = owner->pendingVsm;
  // Creating hidden members first registers and then hides them. Waking a
  // prepared member only changes visibility. Cancelling one only frees it.
  const unsigned edits = resize ? (prefetch ? 2u : 1u) : unsigned(switchCaster);
  const uint64_t expected = before + edits*transforms.size() + uint64_t(visibility);
  if(pending.rev!=before || owner->vsmStaticRev()!=expected || !(radius>0.f && std::isfinite(radius)))
    return;
  if(switchCaster) {
    const double pos[] = {center.x,center.y,center.z};
    for(size_t k=0;k<3;++k) {
      if(!std::isfinite(pos[k]))
        return;
      pending.lo[k] = pending.hasBounds ? std::min(pending.lo[k],pos[k]-radius) : pos[k]-radius;
      pending.hi[k] = pending.hasBounds ? std::max(pending.hi[k],pos[k]+radius) : pos[k]+radius;
      }
    pending.hasBounds = true;
    pending.sectorSwitch = true;
    }
  pending.rev = expected;
  }

void VisualObjects::Item::setCrownFade(uint8_t amount) {
  if(owner==nullptr)
    return;
  auto& obj = owner->objects[id];
  ClusterPagePool::inst().setCrownFade(obj.pagedInstanceId,amount,obj.sectorCrown);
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

  markCrownEdit();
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
      if(auto* tex = scene.tryTextureState(obj))
        tex->textureNeed={};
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
  if((count==0)!=(owner->coldPools.deformCount(obj)==0))
    markCrownEdit();
  if(count==0) {
    if(owner->coldPools.deformCount(obj)==0) {
      owner->freeDeformState(obj);
      return;
      }
    owner->freeDeformState(obj);
    obj.lodKey  = 0;
    obj.lodLoSq = 1.f;
    obj.lodHiSq = 0.f;
    if(obj.levelSub!=NoLevels && !owner->levelsIdsDirty)
      owner->levelEntries[obj.levelEntry].invalidateInterval();
    if(auto mesh=obj.bucketId->staticMesh) {
      const float dispGrow = std::max(Displacement::enabled() ? obj.bucketId->mat.displacement.maxAbsCm() : 0.f,
                                      obj.bucketId->mat.maxWaterDisplacementCm());
      owner->clustersMem[obj.clusterId].r = mesh->drawn.rConservative+obj.bucketId->mat.waveMaxAmplitude+dispGrow+
                                            FoliageTree::travel(obj.bucketId->mat.foliage,mesh->bbox.bbox[0],mesh->bbox.bbox[1]);
      obj.treeFade = FoliageTree::fadeCode(FoliageTree::Fade());
      if(obj.tree)
        owner->treeFadeLost(obj);
      owner->clustersMem.markClusters(obj.clusterId);
      }
    if(obj.wind!=asset::AnimationType::NONE)
      owner->syncWindState(id);
    if(obj.pagedInstanceId!=uint32_t(-1)) {
      const bool visEligible = VisualObjectsInternal::isVisBufferEligible(obj.type, obj.bucketId->mat, obj.isGhost, 0u);
      ClusterPagePool::inst().setInstanceVisBuffer(obj.pagedInstanceId, visEligible);
      }
    owner->updateInstance(id);
    return;
    }
  obj.lodKey  = 0;
  obj.lodLoSq = 1.f;
  obj.lodHiSq = 0.f;
  if(obj.levelSub!=NoLevels && !owner->levelsIdsDirty)
    owner->levelEntries[obj.levelEntry].invalidateInterval();
  if(obj.pagedInstanceId!=uint32_t(-1))
    ClusterPagePool::inst().setInstanceVisBuffer(obj.pagedInstanceId, false);
  auto& ds = owner->coldPools.deform.getOrAlloc(obj.deformSlot);
  const auto size = size_t(count)*2*sizeof(Tempest::Vec4);
  const bool same = ds.deformCount==count && ds.deformFirst==first;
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
  const bool changed = owner->instanceMem.realloc(ds.objDeform,size);
  if(changed)
    from = 0, to = count;
  const size_t pairSize = 2*sizeof(Tempest::Vec4);
  ds.objDeform.set(vertices+from*2,from*pairSize,(to-from)*pairSize);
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
  if(changed || ds.deformCount!=count || ds.deformFirst!=first) {
    const bool wasZero = ds.deformCount==0;
    ds.deformCount = count;
    ds.deformFirst = first;
    if(wasZero && obj.wind!=asset::AnimationType::NONE)
      owner->syncWindState(id);
    owner->updateInstance(id);
    }
  }

void VisualObjects::Item::setBodyWet(uint16_t wet) {
  if(owner==nullptr)
    return;
  auto& obj = owner->objects[id];
  if(obj.bodyWet==wet || obj.type==DrawCommands::Landscape || obj.strandMeshlets>0 || obj.tree)
    return;
  obj.bodyWet = wet;
  const float fatness = withBodyWet(obj.fatness*0.5f,wet);
  obj.objInstance.set(&fatness, offsetof(InstanceDesc,fatness), sizeof(fatness));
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
  const auto& obj = owner->objects[id];
  const auto* ms  = owner->tryMorphState(obj);
  if(ms==nullptr)
    return {};
  const auto* mesh = obj.bucketId->staticMesh;
  if(mesh==nullptr || mesh->morph.anim==nullptr)
    return {};
  for(const auto& ani:ms->morphAnim) {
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

void VisualObjects::startMMAnim(size_t i, std::string_view animName, float intensity, uint64_t timeUntil, bool freeOnly) {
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

  if(id==size_t(-1))
    return;

  const uint64_t now  = scene.tickCount;
  auto&          m    = anim[id];
  const bool     stop = timeUntil<now;  // the anim is stopped (a time of 0)
  if(obj.morphSlot==InvalidSideSlot && stop)
    return;

  auto& ms = ensureMorphState(obj);
  objectsMorph.insert(i);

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
    for(auto& a:ms.morphAnim) {
      if(a.id==id || a.timeUntil<now || a.manual || anim[a.id].layer!=m.layer)
        continue;
      fadeOut(a);
      }
    }

  // the anim is on already (or still fading out): it goes on from its weight
  for(auto& a:ms.morphAnim) {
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
  if(freeOnly && std::none_of(std::begin(ms.morphAnim),std::end(ms.morphAnim),[&](const MorphAnim& a){ return a.timeUntil<now; }))
    return;

  auto& ani = morphSlot(obj, ms);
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
  auto* ms = tryMorphState(obj);
  if(ms==nullptr)
    return 0;
  auto& anim = *obj.bucketId->staticMesh->morph.anim;
  float w    = 0;
  for(auto& a:ms->morphAnim)
    if(a.id<anim.size() && anim[a.id].name==animName)
      w = std::max(w, a.intensity*morphWeight(obj,a));
  return w;
  }

auto VisualObjects::morphSlot(Object& obj, MorphState& ms) -> MorphAnim& {
  // a free slot, else the faintest anim that is not set by its owner
  MorphAnim* slot = nullptr;
  float      best = 2;
  for(auto& a:ms.morphAnim) {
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
  return slot!=nullptr ? *slot : ms.morphAnim[0];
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

  auto& ms = ensureMorphState(obj);

  // the layer of the anim, or a free slot, or the faintest one
  auto&      m    = anim[id];
  MorphAnim* slot = nullptr;
  for(auto& a:ms.morphAnim)
    if(a.timeUntil>=scene.tickCount && anim[a.id].layer==m.layer) {
      slot = &a;
      break;
      }
  if(slot==nullptr)
    slot = &morphSlot(obj, ms);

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
