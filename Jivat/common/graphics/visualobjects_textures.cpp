// Texture owners of VisualObjects: the demand of each draw instance on its material's textures, by ring or by its size
// on screen (docs/world-streaming-textures.md, reports/engine/2026-11-10-texture-mips/README.md).
#include "visualobjects.h"
#include "resources.h"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <exception>
#include <limits>

#include "frameprofile.h"
#include "graphics/mesh/submesh/animmesh.h"
#include "graphics/mesh/submesh/staticmesh.h"
#include "loadprobe.h"
#include "world/chunkresidency.h"

using namespace Tempest;

namespace {
constexpr float Unbounded = std::numeric_limits<float>::infinity();

// How far, in centimetres, `position` is from the nearest edge of its chunk in x and z.
float chunkEdge(const Vec3& position) {
  const auto chunk=ChunkId::fromPosition(position.x,position.z);
  const double x=double(position.x)-double(chunk.x)*ChunkId::Size;
  const double z=double(position.z)-double(chunk.z)*ChunkId::Size;
  return float(std::max(0.0,std::min({x,double(ChunkId::Size)-x,z,double(ChunkId::Size)-z})));
  }
}

void VisualObjects::initTextureLocal(const Object& obj, TextureOwnerState& tex) {
  if(!obj.textureMeasured || tex.textureLocalInitialized)
    return;
  tex.textureLocalInitialized=true;
  if(obj.bucketId->staticMesh!=nullptr) {
    const auto& mesh=*obj.bucketId->staticMesh;
    const auto& mat=obj.bucketId->mat;
    for(const auto& sub:mesh.sub) {
      if(sub.iboOffset==obj.iboOff && sub.iboLength==obj.iboLen) {
        tex.textureLocal=sub.texel;
        const bool isMorph=mesh.morph.anim!=nullptr;
        if(obj.isGhost && mat.hasProjection() && obj.alpha!=mat.alpha) {
          Material matCopy=mat;
          matCopy.alpha=obj.alpha;
          tex.textureLocal.uvPerMetre=matCopy.textureUvPerMetre(tex.textureLocal.uvPerMetre,isMorph);
          } else {
          tex.textureLocal.uvPerMetre=mat.textureUvPerMetre(tex.textureLocal.uvPerMetre,isMorph);
          }
        break;
        }
      }
    } else if(obj.bucketId->animMesh!=nullptr) {
    const auto& mesh=*obj.bucketId->animMesh;
    const auto& mat=obj.bucketId->mat;
    for(const auto& sub:mesh.sub) {
      if(sub.iboOffset==obj.iboOff && sub.iboSize==obj.iboLen) {
        tex.textureLocal=sub.texel;
        tex.textureLocal.uvPerMetre*=std::abs(mat.uvScale); // a body is not projected by world position
        break;
        }
      }
    }
  }

VisualObjects::TextureOwnerState& VisualObjects::ensureTextureState(Object& obj, const TexelDensity* prevLocal) {
  const bool fresh=obj.textureStateSlot==InvalidSideSlot;
  auto& tex=coldPools.texture.getOrAlloc(obj.textureStateSlot);
  if(fresh || !tex.textureLocalInitialized) {
    if(prevLocal!=nullptr) {
      tex.textureLocal=*prevLocal;
      tex.textureLocalInitialized=true;
      } else {
      initTextureLocal(obj,tex);
      }
    }
  return tex;
  }

void VisualObjects::Item::setTexturePosition(const Vec3& position) {
  if(owner==nullptr)
    return;
  auto& obj=owner->objects[id];
  if(obj.textureCategory!=ResourceTypes::TextureCategory::Static)
    return;
  const auto chunk=ChunkId::fromPosition(position.x,position.z);
  std::lock_guard<std::recursive_mutex> guard(owner->textureSync);
  if(const auto* tex=owner->tryTextureState(obj)) {
    // With levels by screen size a measured owner is placed again when it moves half a metre or turns or scales by about
    // three degrees or five per cent: its bounds decide.
    const auto dx=position.x-tex->textureAnchor.x, dy=position.y-tex->textureAnchor.y, dz=position.z-tex->textureAnchor.z;
    const auto turned=[&obj,tex] {
      float diff=0, norm=0;
      for(int i=0;i<3;++i)
        for(int k=0;k<3;++k) {
          const float d=obj.pos.at(i,k)-tex->textureAxes[i][k];
          diff+=d*d;
          norm+=tex->textureAxes[i][k]*tex->textureAxes[i][k];
          }
      return diff>0.0025f*norm/3.f;
      };
    if(tex->textureChunkRegistered && tex->textureChunk==std::pair{chunk.x,chunk.z} &&
       (!obj.textureMeasured || !owner->textureScreenMode ||
        (tex->texturePlaced && dx*dx+dy*dy+dz*dz<50.f*50.f && !turned())))
      return;
    }
  FrameProfile::Scope timing(FrameProfile::Zone::TextureDemand);
  ++owner->textureCensus.placements;
  auto& tex=owner->ensureTextureState(obj);
  tex.texturePosition=position;
  owner->placeTexture(obj);
  owner->updateTextureDemand(id);
  }

float VisualObjects::Item::setTextureOwner(const Vec3& position, bool spatial) {
  if(owner==nullptr)
    return Unbounded;
  auto& obj=owner->objects[id];
  const bool same=obj.textureCategory==ResourceTypes::TextureCategory::Dynamic && obj.textureWorldOwner==spatial;
  if(same && !spatial)
    return Unbounded;
  std::lock_guard<std::recursive_mutex> guard(owner->textureSync);
  // A spatial owner still within its reach of where it was last evaluated: only this owner's own calls write
  // the anchor and the reach (below), so the pair read here is one it set itself.
  if(same) {
    if(const auto* tex=owner->tryTextureState(obj); tex!=nullptr && tex->textureChunkRegistered) {
      const float dx=position.x-tex->texturePosition.x, dy=position.y-tex->texturePosition.y, dz=position.z-tex->texturePosition.z;
      const float moved=dx*dx+dy*dy+dz*dz;
      if(moved<=tex->textureReach*tex->textureReach)
        return tex->textureReach-std::sqrt(moved);
      }
    }
  FrameProfile::Scope timing(FrameProfile::Zone::TextureDemand);
  if(same) {
    ++owner->textureCensus.moves;
    } else {
    owner->setTextureDemand(obj,false);
    owner->detachTextureChunk(obj);
    obj.textureCategory=ResourceTypes::TextureCategory::Dynamic;
    obj.textureChunkedLandscape=false;
    obj.textureWorldOwner=spatial;
    }
  if(!spatial) {
    owner->updateTextureDemand(id);
    return Unbounded;
    }
  auto& tex=owner->ensureTextureState(obj);
  tex.texturePosition=position;
  owner->placeTexture(obj);
  // The allowance is fixed here, at the owner's own evaluation, and holds until the next one; every evaluation until
  // then, the view queue's too, measures to its sphere grown by it (evaluateTexture).
  const float reach=owner->textureAllowance(obj,same);
  if(auto* cur=owner->tryTextureState(obj))
    cur->textureReach=reach;
  owner->updateTextureDemand(id);
  return reach;
  }

void VisualObjects::Item::setTextureCategory(ResourceTypes::TextureCategory category) {
  if(owner==nullptr)
    return;
  auto& obj=owner->objects[id];
  if(obj.textureCategory==category && !obj.textureWorldOwner)
    return;
  FrameProfile::Scope timing(FrameProfile::Zone::TextureDemand);
  std::lock_guard<std::recursive_mutex> guard(owner->textureSync);
  owner->setTextureDemand(obj,false);
  owner->detachTextureChunk(obj);
  if(obj.textureWorldOwner) {
    // Its sphere was placed by a position: a static owner is placed again by setTexturePosition.
    if(auto* tex=owner->tryTextureState(obj)) {
      tex->texturePlaced=false;
      tex->textureRadius=-1;
      }
    }
  obj.textureCategory=category;
  obj.textureWorldOwner=false;
  if(category!=ResourceTypes::TextureCategory::Landscape)
    obj.textureChunkedLandscape=false;
  owner->updateTextureDemand(id);
  }

void VisualObjects::placeTexture(Object& object) {
  if(!object.textureMeasured || object.textureChunkedLandscape)
    return;
  if(object.textureCategory!=ResourceTypes::TextureCategory::Static && !object.textureWorldOwner)
    return;
  if(object.retained && tryTextureState(object)==nullptr)
    return;
  auto& tex=ensureTextureState(object);
  if(object.textureWorldOwner) {
    // A sphere around the registered position with the mesh's radius from its origin, the density at the object's
    // scale: neither depends on its rotation or pose.
    const float scale=TexelDensity::scaleOf(object.pos);
    const float s=scale>0 ? scale : 1.f;
    tex.textureTexel=TexelDensity();
    tex.textureTexel.flat=tex.textureLocal.flat;
    if(tex.textureLocal.valid()) {
      tex.textureTexel.uvPerMetre=tex.textureLocal.uvPerMetre/s;
      tex.textureTexel.min=tex.texturePosition;
      tex.textureTexel.max=tex.texturePosition;
      }
    tex.textureRadius=tex.textureLocal.radius()*s;
    tex.textureScale=s;
    } else {
    tex.textureTexel=tex.textureLocal.placed(object.pos);
    tex.textureRadius=-1;
    for(int i=0;i<3;++i)
      for(int k=0;k<3;++k)
        tex.textureAxes[i][k]=object.pos.at(i,k);
    }
  tex.textureAnchor=tex.texturePosition;
  tex.texturePlaced=true;
  }

void VisualObjects::updateTextureScale(size_t id) {
  auto& object=objects[id];
  if(!object.textureWorldOwner || !object.textureMeasured || !textureScreenMode)
    return;
  std::lock_guard<std::recursive_mutex> guard(textureSync);
  const auto* tex=tryTextureState(object);
  if(tex==nullptr || !tex->texturePlaced)
    return;
  float axis=0;
  for(int i=0;i<3;++i) {
    const float x=object.pos.at(i,0), y=object.pos.at(i,1), z=object.pos.at(i,2);
    axis=std::max(axis,x*x+y*y+z*z);
    }
  // as placeTexture: no scale counts as 1
  const float now=axis>0 && std::isfinite(axis) ? axis : 1.f;
  const float was=tex->textureScale*tex->textureScale;
  if(now>0.9025f*was && now<1.1025f*was)
    return;
  FrameProfile::Scope timing(FrameProfile::Zone::TextureDemand);
  ++textureCensus.placements;
  placeTexture(object);
  updateTextureDemand(id);
  }

TextureScreenDemand::Result VisualObjects::evaluateTexture(const Object& object) const {
  const auto* tex=tryTextureState(object);
  if(tex==nullptr)
    return {};
  if(tex->textureRadius>=0) {
    // The owner may be anywhere within its reach of the anchor: the sphere grows by it, the view gets the whole margin.
    const float grown=tex->textureRadius+(std::isfinite(tex->textureReach) ? tex->textureReach : 0.f);
    return TextureScreenDemand::evaluate(textureView,tex->textureTexel,{tex->texturePosition,grown},
                                         tex->textureNeed.resolution,textureClass(object),tex->textureNeed.present);
    }
  return TextureScreenDemand::evaluate(textureView,tex->textureTexel,tex->textureNeed.resolution,textureClass(object),
                                       tex->textureNeed.present);
  }

uint32_t VisualObjects::textureClass(const Object& object) const {
  // An owner registered with an exponent holds its distance class in the ring; before that, the ring is its chunk's.
  const auto need=coldPools.textureNeed(object);
  return need.resolution!=TextureLevels::NoExponent ? need.ring : TextureScreenDemand::NoClass;
  }

float VisualObjects::textureAllowance(const Object& object, bool moved) const {
  if(!object.textureWorldOwner)
    return Unbounded;
  const auto* tex=tryTextureState(object);
  if(tex==nullptr)
    return Unbounded;
  // Within the edge of its chunk in both rules: its ring stays that of its chunk, also when the rule is switched.
  const float edge=chunkEdge(tex->texturePosition);
  if(!textureScreenOwner(object) || !tex->texturePlaced)
    return edge;
  // A newly placed owner gets none: one that never moves (an item lying, a mobsi) is evaluated exactly. One that
  // moved gets half the room its exact distance has to the nearer edge of its exponent's band, so the view keeps at
  // least the other half, and no more than MaxReach: the sphere errs sharper by at most that.
  if(!moved)
    return 0;
  const auto exact=TextureScreenDemand::evaluate(textureView,tex->textureTexel,{tex->texturePosition,tex->textureRadius},
                                                 tex->textureNeed.resolution,textureClass(object));
  if(!exact.scheduled)
    return edge;  // the whole chain or nothing to draw: no distance
  if(!(exact.margin>0))
    return 0;     // no view yet
  return std::min({float(exact.margin*50.0),TextureScreenDemand::MaxReach,edge});
  }

double VisualObjects::textureDistance(const Object& object) const {
  const auto* tex=tryTextureState(object);
  if(tex==nullptr)
    return -1;
  const auto& t=tex->textureTexel;
  if(!t.valid() || !textureView.known)
    return -1;
  if(tex->textureRadius>=0) {
    const TextureScreenDemand::Sphere sphere{tex->texturePosition,tex->textureRadius};
    return std::min(TextureScreenDemand::distance(textureView.hero,sphere),TextureScreenDemand::distance(textureView.camera,sphere));
    }
  return std::min(TextureScreenDemand::distance(textureView.hero,t),TextureScreenDemand::distance(textureView.camera,t));
  }

// Bounded by owner changes, including duplicates. A collision never merges
// different maps or mip requirements. Apply groups at their last occurrence
// so the last touch of shared textures keeps its order.
struct VisualObjects::TextureBatch {
  VisualObjects& scene;
  std::optional<bool> cellActive;
  std::array<Resources::TextureChange,128> changes;
  std::array<uint8_t,256> last{};
  size_t size=0;

  explicit TextureBatch(VisualObjects& scene):scene(scene) {}

  void add(Object& object, bool active, const ResourceTypes::TextureNeed& need) {
    const auto& mat=object.bucketId->mat;
    const auto curNeed=scene.coldPools.textureNeed(object);
    auto& next=changes[size];
    next={&mat,object.textureCategory,
          object.textureDemand ? std::optional(curNeed) : std::nullopt,
          active ? std::optional(need) : std::nullopt,1};
    const auto& key=active ? need : curNeed;
    size_t slot=((reinterpret_cast<uintptr_t>(mat.tex)>>4)+key.ring*7u+uint32_t(key.resolution))%last.size();
    while(last[slot]) {
      auto& prev=changes[last[slot]-1];
      if(prev.category==next.category && prev.from==next.from && prev.to==next.to &&
         (prev.material==&mat || *prev.material==mat)) {
        next.owners+=prev.owners;
        prev.owners=0;
        break;
        }
      slot=(slot+1)%last.size();
      }
    if(next.owners==1) ++scene.textureBatchGroups;
    last[slot]=uint8_t(++size);
    if(size==changes.size()) flush();
    }

  void flush() {
    if(!size) return;
    Resources::textureDemand(std::span(changes).first(size));
    scene.textureBatchOwners+=size;
    ++scene.textureBatchFlushes;
    size=0;
    last.fill(0);
    }
  };

// The draw instances' demand goes with them; the rest of the object is plain data.
VisualObjects::~VisualObjects() {
  std::lock_guard<std::recursive_mutex> guard(textureSync);
  if(LoadProbe::enabled() && peakRetained)
    Log::i("[static-draws] peak_retained=",peakRetained," resumed=",resumedDraws," retained=",retainedDraws,
           " batched=",toggles," ranges=",ranges);
  if(LoadProbe::enabled() && textureBatchOwners)
    Log::i("[texture-batch] owners=",textureBatchOwners," groups=",textureBatchGroups," flushes=",textureBatchFlushes);
  if(textureResidency) {
    textureResidency->unsubscribe(textureSubscription);
    textureResidency->unsubscribe(textureFocusSubscription);
    textureResidency->unsubscribe(textureViewSubscription);
    }
  for(auto& page:objects.pages)
    for(auto& object:page)
      if(!object.isEmpty())
        setTextureDemand(object,false);
  }

void VisualObjects::setTextureResidency(ChunkResidency* residency) {
  FrameProfile::Scope timing(FrameProfile::Zone::TextureDemand);
  std::lock_guard<std::recursive_mutex> guard(textureSync);
  if(textureResidency) {
    textureResidency->unsubscribe(textureSubscription);
    textureResidency->unsubscribe(textureFocusSubscription);
    textureResidency->unsubscribe(textureViewSubscription);
    }
  textureResidency=residency;
  textureScreenMode=Resources::textureScreenMips();
  textureView=TextureScreenDemand::View();
  if(textureResidency) {
    textureSubscription=textureResidency->subscribe([this](ChunkId chunk, ChunkResidency::State, ChunkResidency::State) {
      FrameProfile::Scope timing(FrameProfile::Zone::TextureDemand);
      std::lock_guard<std::recursive_mutex> guard(textureSync);
      const auto found=textureChunks.find({chunk.x,chunk.z});
      if(found==textureChunks.end())
        return;
      TextureBatch batch(*this);
      const auto* frontTex=tryTextureState(objects[found->second.ids.front()]);
      batch.cellActive=textureChunkActive(frontTex!=nullptr ? frontTex->texturePosition : Vec3());
      for(auto id:found->second.ids)
        updateTextureDemand(id,&batch);
      batch.flush();
      });
    textureFocusSubscription=textureResidency->subscribeFocus([this] { updateTextureFocus(); });
    textureViewSubscription=textureResidency->subscribeView([this] { updateTextureView(); });
    }
  for(size_t id=0;id<objects.size();++id)
    if(!objects[id].isEmpty())
      updateTextureDemand(id);
  }

bool VisualObjects::textureChunkActive(const Vec3& position) const {
  std::lock_guard<std::recursive_mutex> guard(textureSync);
  if(!textureResidency)
    return true;
  const auto chunk=ChunkId::fromPosition(position.x,position.z);
  const auto index=textureResidency->indexOf(chunk);
  if(index!=size_t(-1) && textureResidency->table().entries[index].triangleCount!=0)
    return textureResidency->desired(index)!=ChunkResidency::State::Outside;
  // Some visuals occupy cells without landscape triangles.
  return true;
  }

ChunkResidency* VisualObjects::textureResidencyManager() const {
  std::lock_guard<std::recursive_mutex> guard(textureSync);
  return textureResidency;
  }

void VisualObjects::detachTextureChunk(Object& object) {
  auto* tex=tryTextureState(object);
  if(tex==nullptr || !tex->textureChunkRegistered)
    return;
  auto it=textureChunks.find(tex->textureChunk);
  auto& ids=it->second.ids;
  assert(&objects[ids[tex->textureSlot]]==&object);
  if(tex->textureSlot+1!=ids.size()) {
    ids[tex->textureSlot]=ids.back();
    if(auto* backTex=tryTextureState(objects[ids.back()]))
      backTex->textureSlot=tex->textureSlot;
    }
  ids.pop_back();
  if(ids.empty())
    textureChunks.erase(it);
  tex->textureChunkRegistered=false;
  }

void VisualObjects::setTextureDemand(Object& object, bool active) {
  if(object.textureDemand==active)
    return;
  Resources::textureDemand(object.bucketId->mat,object.textureCategory,active,coldPools.textureNeed(object));
  object.textureDemand=active;
  }

void VisualObjects::scheduleTexture(Object& object, size_t id, double expiry) {
  unscheduleTexture(object);
  auto& tex=ensureTextureState(object);
  tex.textureScheduled=true;
  tex.textureStamp=++textureStampNext;
  ++textureScheduledCount;
  textureScreen.push(id,expiry,tex.textureStamp);
  }

void VisualObjects::unscheduleTexture(Object& object) {
  // its entry stays in the heap and is dropped when it comes up
  auto* tex=tryTextureState(object);
  if(tex!=nullptr && tex->textureScheduled) {
    --textureScheduledCount;
    tex->textureScheduled=false;
    }
  }

bool VisualObjects::textureScreenOwner(const Object& object) const {
  if(!textureScreenMode || !object.textureMeasured)
    return false;
  // Landscape packages and static objects, and since step 2 the owners placed by a position (NPCs, items, mobsi).
  return object.textureChunkedLandscape || object.textureWorldOwner ||
         object.textureCategory==ResourceTypes::TextureCategory::Static;
  }

VisualObjects::StaticBatch::StaticBatch(VisualObjects& scene, size_t count)
  :scene(scene),remaining(count) {
  assert(!scene.staticBatch);
  scene.staticBatch=this;
  }

VisualObjects::StaticBatch::~StaticBatch() {
  scene.staticBatch=nullptr;
  assert(size==0 || std::uncaught_exceptions());
  }

InstanceStorage::Id VisualObjects::StaticBatch::allocate() {
  static_assert(sizeof(InstanceDesc)==64);
  if(!available) {
    const auto count=std::min(slots.size(),std::max(size_t(1),remaining));
    available=scene.instanceMem.allocBlocks(std::span(slots).first(count));
    }
  if(remaining) --remaining;
  return std::move(slots[--available]);
  }

// Resolve materials only after all draw buckets for this cell have been
// allocated. Growing the bucket table during construction can move them.
void VisualObjects::landscapeDemand(std::span<const Item> blocks, bool add) {
  if(blocks.empty()) return;
  FrameProfile::Scope timing(FrameProfile::Zone::TextureDemand);
  std::lock_guard<std::recursive_mutex> guard(textureSync);
  TextureBatch batch(*this);
  for(auto& block:blocks) {
    if(!block.owner) continue;
    assert(block.owner==this);
    auto& object=objects[block.id];
    if(add) {
      updateTextureDemand(block.id,&batch);
      } else if(object.textureDemand) {
      batch.add(object,false,coldPools.textureNeed(object));
      object.textureDemand=false;
      }
    }
  batch.flush();
  }

void VisualObjects::StaticBatch::activate() {
  if(!size) return;
  std::lock_guard<std::recursive_mutex> guard(scene.textureSync);
  LoadProbe::Publication::Scope activation(&LoadProbe::Publication::activation);
  const size_t count=size;
  size=0;
  lookup.fill(0);
  // Returning placements already own their descriptors. Mark only adjacent
  // clusters in one operation, never the gaps belonging to unrelated draws.
  size_t first=0, length=0;
  auto flushRange=[&] {
    if(!length) return;
    scene.clustersMem.markClusters(first,length);
    ++scene.ranges;
    length=0;
    };
  for(size_t i=0;i<count;++i) {
    if(toggle[i]) {
      toggle[i]=false;
      ++scene.toggles;
      auto& obj=scene.objects[ids[i]];
      obj.visible=!obj.retained;
      scene.clustersMem[obj.clusterId].meshletCount=obj.visible ? scene.drawnMeshlets(obj).second : 0u;
      if(obj.clusterId!=first+length) flushRange();
      if(!length) first=obj.clusterId;
      ++length;
      } else {
      scene.updateInstance(ids[i]);
      }
    scene.updateRtAs(ids[i]);
    }
  flushRange();
  scene.bumpVsmStaticRev();

  FrameProfile::Scope timing(FrameProfile::Zone::TextureDemand);
  LoadProbe::Publication::Scope demand(&LoadProbe::Publication::demand);
  TextureBatch batch(scene);
  for(size_t i=0;i<count;++i) {
    auto& obj=scene.objects[ids[i]];
    if(!obj.retained) {
      scene.updateTextureDemand(ids[i],&batch);
      continue;
      }
    auto* tex=scene.tryTextureState(obj);
    if(obj.textureDemand)
      batch.add(obj,false,tex!=nullptr ? tex->textureNeed : ResourceTypes::TextureNeed{});
    obj.textureDemand=false;
    scene.unscheduleTexture(obj);
    scene.detachTextureChunk(obj);
    if(tex!=nullptr)
      tex->textureNeed={};
    }
  batch.flush();
  }

void VisualObjects::updateTextureDemand(size_t id, TextureBatch* batch, const TexelDensity* prevLocal) {
  ++textureCensus.demandCalls;
  auto& object=objects[id];
  if(object.isEmpty() || object.retained)
    return;
  unscheduleTexture(object);
  if(object.textureCategory!=ResourceTypes::TextureCategory::Static && !object.textureChunkedLandscape && !object.textureWorldOwner) {
    detachTextureChunk(object);
    if(const auto* tex=tryTextureState(object); tex!=nullptr && tex->textureNeed!=ResourceTypes::TextureNeed())
      setTextureDemand(object,false);
    freeTextureState(object);
    setTextureDemand(object,true);
    return;
    }
  const Vec3 pos=ensureTextureState(object,prevLocal).texturePosition;
  const auto chunk=ChunkId::fromPosition(pos.x,pos.z);
  const std::pair key{chunk.x,chunk.z};
  if(const auto* curTex=tryTextureState(object); !curTex->textureChunkRegistered || key!=curTex->textureChunk) {
    detachTextureChunk(object);
    auto& ids=textureChunks[key].ids;
    auto* tex=tryTextureState(object);
    tex->textureChunk=key;
    tex->textureSlot=uint32_t(ids.size());
    ids.push_back(id);
    tex->textureChunkRegistered=true;
    }
  ResourceTypes::TextureNeed need;
  need.ring=textureResidency ? std::min(4u,textureResidency->textureDistance(chunk)) : 0;
  need.resolution=TextureLevels::NoExponent;
  // Measured on screen once placed; an unplaced static one keeps the ring rule until it is. An owner placed by a
  // position is measured with its reach (textureAllowance), which only its own setTextureOwner changes.
  if(textureScreenOwner(object) && coldPools.texturePlaced(object)) {
    const auto demand=evaluateTexture(object);
    need.resolution=demand.exponent;
    need.present=demand.present;
    // measured from a distance: the stages coarsen by its distance class, not by the ring of its chunk
    if(demand.distanceClass!=TextureScreenDemand::NoClass)
      need.ring=demand.distanceClass;
    if(demand.scheduled)
      scheduleTexture(object,id,demand.expiry);
    }
  // A landscape owner exists only while its package is published.
  const bool active=object.textureWorldOwner || object.textureChunkedLandscape ||
                    (batch && batch->cellActive ? *batch->cellActive : textureChunkActive(pos));
  const auto prevNeed=coldPools.textureNeed(object);
  if(object.textureDemand!=active || (active && prevNeed!=need)) {
    if(batch)
      batch->add(object,active,need);
    else if(object.textureDemand && active)
      Resources::textureDemand(object.bucketId->mat,object.textureCategory,prevNeed,need);
    else
      Resources::textureDemand(object.bucketId->mat,object.textureCategory,active,active ? need : prevNeed);
    object.textureDemand=active;
    }
  tryTextureState(object)->textureNeed=need;
  }

void VisualObjects::updateTextureFocus() {
  FrameProfile::Scope timing(FrameProfile::Zone::TextureDemand);
  std::lock_guard<std::recursive_mutex> guard(textureSync);
  // The focus listeners run before the view ones: owners evaluated here see this update's view.
  textureView.hero     = textureResidency->viewHero();
  textureView.camera   = textureResidency->viewCamera();
  textureView.odometer = textureResidency->viewOdometer();
  textureView.known    = textureResidency->viewKnown();
  textureView.coarsest = TextureLevels::coarsest(Resources::textureMipReserve(),Resources::textureViewScaleLog2());
  textureView.heroAhead   = textureResidency->viewHeroAhead();
  textureView.cameraAhead = textureResidency->viewCameraAhead();
  const auto started=textureCensus.enabled ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
  for(auto& entry:textureChunks) {
    const ChunkId chunk{entry.first.first,entry.first.second};
    const auto distance=std::min(4u,textureResidency->textureDistance(chunk));
    if(entry.second.ring==distance)
      continue;
    entry.second.ring=distance;
    TextureBatch batch(*this);
    for(auto id:entry.second.ids) {
      const auto& object=objects[id];
      const auto* tex=tryTextureState(object);
      // A measured owner follows its distance (updateTextureView), not the ring: a focus change costs it nothing.
      if((tex!=nullptr && tex->textureNeed.ring==distance) ||
         (textureScreenOwner(object) && tex!=nullptr && tex->texturePlaced))
        continue;
      ++textureCensus.focusOwners;
      if(!batch.cellActive)
        batch.cellActive=textureChunkActive(tex!=nullptr ? tex->texturePosition : Vec3());
      updateTextureDemand(id,&batch);
      }
    batch.flush();
    }
  if(textureCensus.enabled) {
    const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
    textureCensus.focusMs+=ms;
    textureCensus.focusMaxMs=std::max(textureCensus.focusMaxMs,ms);
    }
  }

void VisualObjects::updateTextureView(bool flush) {
  std::lock_guard<std::recursive_mutex> guard(textureSync);
  if(textureResidency==nullptr)
    return;
  textureView.hero     = textureResidency->viewHero();
  textureView.camera   = textureResidency->viewCamera();
  textureView.odometer = textureResidency->viewOdometer();
  textureView.known    = textureResidency->viewKnown();
  textureView.coarsest = TextureLevels::coarsest(Resources::textureMipReserve(),Resources::textureViewScaleLog2());
  textureView.heroAhead   = textureResidency->viewHeroAhead();
  textureView.cameraAhead = textureResidency->viewCameraAhead();
  // The distance class adds its margin from stage 2 on, where the stages use it. Entering such a stage, every owner
  // is evaluated once after the due ones, within the same budget: its class may have gone stale meanwhile.
  const bool classMargin=Resources::textureStage()>=2;
  if(classMargin!=textureView.classMargin)
    textureClassSweep=classMargin ? 0 : size_t(-1);
  textureView.classMargin=classMargin;
  if(textureCensus.enabled)
    reportTextureCensus();
  const auto started=textureCensus.enabled ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
  if(textureScreenMode!=Resources::textureScreenMips()) {
    // The rule changed with the settings: every owner registers again, measured ones placed where they are.
    FrameProfile::Scope timing(FrameProfile::Zone::TextureDemand);
    textureScreenMode=Resources::textureScreenMips();
    for(size_t id=0;id<objects.size();++id) {
      auto& object=objects[id];
      if(object.isEmpty())
        continue;
      if(textureScreenMode)
        placeTexture(object);
      updateTextureDemand(id);
      }
    return;
    }
  TextureScreenDemand::Entry entry;
  const bool sweeping=textureView.known && textureClassSweep<objects.size();
  if(!textureView.known || (!textureScreen.due(textureView.odometer,entry) && !sweeping))
    return;
  // Owners due: a quarter of a millisecond a frame; a teleport catches up over a few frames (the focus change has
  // already evaluated the owners within ring 4). An unchanged exponent is only scheduled again.
  FrameProfile::Scope timing(FrameProfile::Zone::TextureDemand);
  const auto deadline=std::chrono::steady_clock::now()+std::chrono::microseconds(250);
  const auto evaluate=[&](size_t id, Object& object) {
    ++textureCensus.evaluations;
    const auto demand=evaluateTexture(object);
    if(!demand.scheduled) {
      updateTextureDemand(id);
      return;
      }
    auto* tex=tryTextureState(object);
    if(tex==nullptr)
      return;
    // Only the exponents and the distance class can have changed here; a measured owner's ring is its class.
    if(demand.exponent!=tex->textureNeed.resolution || demand.distanceClass!=tex->textureNeed.ring ||
       demand.present!=tex->textureNeed.present) {
      if(demand.exponent==tex->textureNeed.resolution && demand.present==tex->textureNeed.present)
        ++textureCensus.classes;
      auto need=tex->textureNeed;
      need.resolution=demand.exponent;
      need.present=demand.present;
      need.ring=demand.distanceClass;
      if(object.textureDemand)
        Resources::textureDemand(object.bucketId->mat,object.textureCategory,tex->textureNeed,need);
      tex->textureNeed=need;
      }
    scheduleTexture(object,id,demand.expiry);
    };
  bool late=false;
  for(size_t count=1;textureScreen.due(textureView.odometer,entry);++count) {
    textureScreen.pop();
    // free() pops the empty tail of `objects`: an entry of a released owner can be past its end
    if(entry.owner>=objects.size()) {
      ++textureDroppedPastEnd[0];
      continue;
      }
    auto& object=objects[entry.owner];
    const auto* tex=tryTextureState(object);
    if(object.isEmpty() || tex==nullptr || !tex->textureScheduled || tex->textureStamp!=entry.stamp) {
      ++textureCensus.stale;
      continue;
      }
    evaluate(entry.owner,object);
    if(!flush && count%16==0 && std::chrono::steady_clock::now()>=deadline) {
      late=true;
      ++textureCensus.late;
      if(textureScreen.due(textureView.odometer,entry))
        textureCensus.lateMetres=std::max(textureCensus.lateMetres,textureView.odometer-entry.expiry);
      break;
      }
    }
  // The sweep after a switch to a stage that uses the class: what the due owners left of the budget, also on a flush.
  for(size_t count=1;!late && textureClassSweep<objects.size();++count) {
    const size_t id=textureClassSweep++;
    auto& object=objects[id];
    const auto* tex=tryTextureState(object);
    if(!object.isEmpty() && tex!=nullptr && tex->textureScheduled) {
      ++textureCensus.sweep;
      evaluate(id,object);
      }
    if(count%16==0 && std::chrono::steady_clock::now()>=deadline)
      break;
    }
  if(textureCensus.enabled) {
    const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
    textureCensus.viewMs+=ms;
    textureCensus.viewMaxMs=std::max(textureCensus.viewMaxMs,ms);
    }
  if(textureScreen.size()>2*textureScheduledCount+4096) {
    ++textureCensus.compactions;
    textureScreen.compact([this](const TextureScreenDemand::Entry& e) {
      if(e.owner>=objects.size()) {
        ++textureDroppedPastEnd[1];
        return false;
        }
      const auto& object=objects[e.owner];
      const auto* tex=tryTextureState(object);
      return !object.isEmpty() && tex!=nullptr && tex->textureScheduled && tex->textureStamp==e.stamp;
      });
    }
  }

