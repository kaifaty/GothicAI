#include "pfxobjects.h"

#include <Tempest/Log>
#include <algorithm>
#include <cstring>

#include "frameprofile.h"
#include "graphics/drawcommands.h"
#include "graphics/encodebatch.h"
#include "graphics/sceneglobals.h"
#include "graphics/worldview.h"
#include "physics/elementalfield.h"
#include "utils/workers.h"

#include "pfxbucket.h"
#include "particlefx.h"

using namespace Tempest;

PfxObjects::PfxObjects(WorldView& world, const SceneGlobals& scene, VisualObjects& visual)
  :world(world), scene(scene), visual(visual) {
  }

PfxObjects::~PfxObjects() {
  autoHazeSlots.clear();
  // the landings' emitters live in the buckets
  landings.clear();
  // Buckets release demand through their ParticleFx declarations.
  bucketOf.clear();
  bucket.clear();
  }

// `view hide pfx` of the test bench (DrawCommands::hidePfxObjects, debug only; not `view clean` or `nopfx`): the
// particles and sprites go through these buckets, not the draw commands; the frames without them (gi-clips.bench,
// X-bare) compare with the path tracer, whose ray scene has none
static bool hiddenByBench() {
  return DrawCommands::hidePfxObjects;
  }

void PfxObjects::setViewerPos(const Vec3& pos) {
  viewerPos = pos;
  }

void PfxObjects::setWind(const Vec3& w) {
  wind = w;
  }

void PfxObjects::setShelter(Shelter open) {
  shelter = std::move(open);
  }

void PfxObjects::setGround(std::function<bool(const Vec3&,const Vec3&,Vec3&)> ray) {
  ground = std::move(ray);
  }

void PfxObjects::resetTicks() {
  lastUpdate = size_t(-1);
  lastLiveParticles = 0;
  }

void PfxObjects::tick(uint64_t ticks) {
  if(tickEmitters(ticks))
    buildAllSsbo(false);
  }

bool PfxObjects::tickEmitters(uint64_t ticks) {
  static bool disabled = false;
  if(disabled)
    return false;

  if(lastUpdate>ticks) {
    lastUpdate = ticks;
    return false;
    }

  uint64_t dt = ticks-lastUpdate;
  if(dt==0)
    return false;
  now = ticks;

  explicitHazePos.clear();
  autoHazeCandidates.clear();

  for(auto& i:bucket) {
    if(!i.isAutoHazeBucket())
      i.tick(dt,viewerPos);
    }
  syncAutoHaze();
  for(auto& i:bucket) {
    if(i.isAutoHazeBucket())
      i.tick(dt,viewerPos);
    }
  putLandings();

  size_t live = 0;
  for(const auto& i:bucket)
    live += i.liveDynamicParticles();
  lastLiveParticles = live;

  lastUpdate = ticks;
  return true;
  }

void PfxObjects::buildAllSsbo(bool parallel) {
  if(!parallel || Workers::serialExecution()) {
    for(auto& i:bucket)
      i.buildSsbo(false);
    return;
    }
  ssboBuckets.clear();
  for(auto& i:bucket) {
    if(!i.isEmpty())
      ssboBuckets.push_back(&i);
    }
  if(ssboBuckets.size()<16) {
    for(auto* b:ssboBuckets)
      b->buildSsbo(true);
    return;
    }
  Workers::parallelTasks(ssboBuckets.size(),[&](size_t idx) {
    ssboBuckets[idx]->buildSsbo(true);
    });
  }

void PfxObjects::syncAutoHaze() {
  if(!world.elementalField().empty()) {
    world.elementalField().collectFireLights(elemFires, float(now) * 0.001f, 8u);
    for(const auto& fl : elemFires)
      autoHazeCandidates.push_back({fl.pos, FireHaze::Scale::Large});
    }
  autoHazeLastCandCount     = uint32_t(autoHazeCandidates.size());
  autoHazeLastExplicitCount = uint32_t(explicitHazePos.size());

  if(!FireHaze::enabled()) {
    for(auto& s : autoHazeSlots)
      s.slot.setActive(false);
    autoHazeActiveCount = 0u;
    return;
    }

  auto& selected = autoHazeSelected;
  selected.clear();
  FireHaze::selectClosestSources(autoHazeCandidates, explicitHazePos, viewerPos, selected, FireHaze::MaxSlots);

  if(selected.empty()) {
    for(auto& s : autoHazeSlots)
      s.slot.setActive(false);
    autoHazeActiveCount = 0u;
    return;
    }

  if(autoHazeSlots.size() < selected.size())
    autoHazeSlots.resize(selected.size());

  for(size_t i = 0; i < selected.size(); ++i) {
    auto& st = autoHazeSlots[i];
    if(st.scale != selected[i].scale || st.slot.isEmpty()) {
      const bool large = (selected[i].scale == FireHaze::Scale::Large);
      if(large && !autoHazeLargeFx)
        autoHazeLargeFx = ParticleFx::makeAutoHaze(true);
      if(!large && !autoHazeSmallFx)
        autoHazeSmallFx = ParticleFx::makeAutoHaze(false);
      st.slot  = PfxSlot(*this, large ? autoHazeLargeFx.get() : autoHazeSmallFx.get());
      st.scale = selected[i].scale;
      }
    st.slot.setPosition(selected[i].pos);
    st.slot.setLooped(true);
    st.slot.setActive(true);
    }
  for(size_t i = selected.size(); i < autoHazeSlots.size(); ++i)
    autoHazeSlots[i].slot.setActive(false);
  autoHazeActiveCount = uint32_t(selected.size());
  }

void PfxObjects::putLandings() {
  // emitters that have emitted go; their particles live out in their buckets (S_Fade)
  for(size_t i=0; i<landings.size();) {
    if(landings[i].until<=now) {
      landings[i] = std::move(landings.back());
      landings.pop_back();
      } else {
      ++i;
      }
    }
  if(landAsked.empty())
    return;
  // a burst of a hundred drops at once is a hundred effects at most: the rain of a spell, not a downpour
  static constexpr size_t MaxLandings = 256;
  std::lock_guard<std::recursive_mutex> guard(sync);
  for(auto& [decl,at]:landAsked) {
    auto put = [&](const ParticleFx* fx) {
      if(fx==nullptr || landings.size()>=MaxLandings)
        return;
      Landing l;
      l.slot  = PfxSlot(*this,fx);
      l.until = now + std::max<uint64_t>(fx->prefferedTime,100);
      l.slot.setPosition(at);
      l.slot.setLooped(false);
      l.slot.setActive(true);
      landings.push_back(std::move(l));
      };
    put(decl);
    for(auto* other:decl->with)
      put(other);
    }
  landAsked.clear();
  }

bool PfxObjects::isInPfxRange(const Vec3& pos) const {
  auto dp = viewerPos-pos;
  return dp.quadLength()<viewRage*viewRage;
  }

void PfxObjects::preFrameUpdate(uint8_t fId) {
  bool erased = false;
  for(auto i=bucket.begin(), end = bucket.end(); i!=end; ) {
    if(i->isEmpty()) {
      bucketOf.erase(&i->decl);
      i = bucket.erase(i);
      erased = true;
      } else {
      ++i;
      }
    }
  if(erased) {
    for(auto& pb : pubBucket)
      pb.b = nullptr;
    for(auto& wl : passWorklists) {
      wl.activePassMask = EncodeBatchOpt::PfxPassMask::None;
      wl.gbufDraws.clear();
      wl.shadowDraws.clear();
      wl.mulDraws.clear();
      wl.transDraws.clear();
      wl.hazeDraws.clear();
      }
    }

  for(auto& i:bucket)
    i.preFrameUpdate(scene, fId);

  // the published list of the frame: only buckets with non-empty GPU buffers for this frame.
  // Reuse slots in place so per-bucket `frames` vectors keep their heap capacity across frames.
  const auto syncTex = [](Tempest::Texture2d& dst, const Tempest::Texture2d* src) {
    if(src!=nullptr) {
      if(!dst.sharesImpl(*src))
        dst = src->shared();
      } else if(!dst.isEmpty()) {
      dst = Tempest::Texture2d();
      }
    };
  size_t idx = 0;
  for(auto& i:bucket) {
    if(i.isEmptyForFrame(fId))
      continue;
    if(idx==pubBucket.size())
      pubBucket.emplace_back();
    auto& pb = pubBucket[idx++];
    if(pb.b == &i)
      continue;
    pb.b              = &i;
    pb.d.alpha        = i.decl.visMaterial.alpha;
    pb.d.texAniFPSInv = i.decl.visMaterial.texAniFPSInv;
    syncTex(pb.d.tex, i.decl.visMaterial.tex);
    syncTex(pb.d.normal, i.decl.visMaterial.normal);
    syncTex(pb.d.orm, i.decl.visMaterial.orm);
    const auto& srcFrames = i.decl.visMaterial.frames;
    pb.d.frames.resize(srcFrames.size());
    for(size_t k=0; k<srcFrames.size(); ++k)
      syncTex(pb.d.frames[k], srcFrames[k]);
    syncTex(pb.d.trl, i.decl.trlTexture);
    pb.d.hazeShift = i.decl.hazeShift;
    }
  pubBucket.resize(idx);

  // Refresh per-fId active pass mask and compact pass worklists outside the PubDraw texture-copy skip
  // because PfxBucket::preFrameUpdate updates per-fId item/itemTrl counts and pipelines every frame.
  auto& wl = passWorklists[fId];
  wl.activePassMask = EncodeBatchOpt::PfxPassMask::None;
  wl.gbufDraws.clear();
  wl.shadowDraws.clear();
  wl.mulDraws.clear();
  wl.transDraws.clear();
  wl.hazeDraws.clear();

  for(size_t pubIdx = 0; pubIdx < pubBucket.size(); ++pubIdx) {
    const auto& pb = pubBucket[pubIdx];
    PfxBucket*  b  = pb.b;
    if(b==nullptr)
      continue;
    const auto alpha    = pb.d.alpha;
    const bool haze     = pb.d.hazeShift > 0.f;
    const bool autoHaze = b->isAutoHazeBucket();

    const auto addItem = [&](const PfxBucket::Draw& itm, bool trl) {
      if(itm.isEmpty())
        return;

      const PassDrawEntry entry {
        b,
        uint32_t(pubIdx),
        itm.pMain,
        itm.pShadow,
        itm.pHistory,
        alpha,
        trl,
        autoHaze,
        };

      if(alpha==Material::Solid || alpha==Material::AlphaTest) {
        if(itm.pMain!=nullptr || itm.pHistory!=nullptr) {
          wl.gbufDraws.push_back(entry);
          wl.activePassMask |= EncodeBatchOpt::PfxPassMask::Gbuf;
          }
        if(itm.pShadow!=nullptr) {
          wl.shadowDraws.push_back(entry);
          wl.activePassMask |= EncodeBatchOpt::PfxPassMask::Shadow;
          }
        }
      else if(alpha==Material::Multiply || alpha==Material::Multiply2) {
        if(itm.pMain!=nullptr) {
          wl.mulDraws.push_back(entry);
          wl.activePassMask |= EncodeBatchOpt::PfxPassMask::Multiply;
          }
        }
      else if(alpha==Material::Transparent || alpha==Material::AdditiveLight || alpha==Material::Ghost) {
        if(!haze && itm.pMain!=nullptr) {
          wl.transDraws.push_back(entry);
          wl.activePassMask |= EncodeBatchOpt::PfxPassMask::Translucent;
          }
        }
      };

    addItem(b->item[fId], false);
    addItem(b->itemTrl[fId], true);

    if(haze && !b->item[fId].isEmpty() && b->item[fId].pMain!=nullptr) {
      wl.hazeDraws.push_back({
        b,
        uint32_t(pubIdx),
        b->item[fId].pMain,
        b->item[fId].pShadow,
        b->item[fId].pHistory,
        alpha,
        false,
        autoHaze,
        });
      wl.activePassMask |= EncodeBatchOpt::PfxPassMask::Haze;
      }
    }

  if(wl.gbufDraws.size() > 1) {
    std::stable_sort(wl.gbufDraws.begin(), wl.gbufDraws.end(), [](const PassDrawEntry& a, const PassDrawEntry& b) {
      if(a.alpha != b.alpha)
        return a.alpha < b.alpha;
      if(a.pMain != b.pMain)
        return a.pMain < b.pMain;
      return a.pHistory < b.pHistory;
      });
    }
  if(wl.shadowDraws.size() > 1) {
    std::stable_sort(wl.shadowDraws.begin(), wl.shadowDraws.end(), [](const PassDrawEntry& a, const PassDrawEntry& b) {
      if(a.alpha != b.alpha)
        return a.alpha < b.alpha;
      return a.pShadow < b.pShadow;
      });
    }
  }

void PfxObjects::drawGBuffer(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, bool historyOwner) {
  if(hiddenByBench())
    return;
  if(!EncodeBatchOpt::isBatchEnabled()) {
    for(const auto& i:pubBucket)
      i.b->drawGBuffer(cmd, scene, fId, historyOwner, i.d);
    return;
    }
  const auto& wl = passWorklists[fId];
  if(!EncodeBatchOpt::hasPfxPass(wl.activePassMask, EncodeBatchOpt::PfxPassMask::Gbuf) || wl.gbufDraws.empty())
    return;
  bool any = false;
  for(const auto& e : wl.gbufDraws) {
    if((historyOwner ? e.pHistory : e.pMain) != nullptr) {
      any = true;
      break;
      }
    }
  if(!any)
    return;
  FrameProfile::Scope z(FrameProfile::Zone::EncodePfxDraw, EncodeBatchOpt::isProfileMarkersEnabled());
  PfxBindState st;
  for(const auto& e : wl.gbufDraws) {
    if((historyOwner ? e.pHistory : e.pMain) == nullptr)
      continue;
    e.bucket->drawCommonBatched(cmd, scene, fId, e.trl, SceneGlobals::V_Main, e.alpha, pubBucket[e.pubIndex].d, st, historyOwner);
    }
  }

void PfxObjects::drawShadow(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, int layer) {
  if(hiddenByBench())
    return;
  if(!EncodeBatchOpt::isBatchEnabled()) {
    for(const auto& i:pubBucket)
      i.b->drawShadow(cmd, scene, fId, layer, i.d);
    return;
    }
  const auto& wl = passWorklists[fId];
  if(!EncodeBatchOpt::hasPfxPass(wl.activePassMask, EncodeBatchOpt::PfxPassMask::Shadow) || wl.shadowDraws.empty())
    return;
  FrameProfile::Scope z(FrameProfile::Zone::EncodePfxDraw, EncodeBatchOpt::isProfileMarkersEnabled());
  const auto view = SceneGlobals::VisCamera(SceneGlobals::V_Shadow0 + layer);
  PfxBindState st;
  for(const auto& e : wl.shadowDraws)
    e.bucket->drawCommonBatched(cmd, scene, fId, e.trl, view, e.alpha, pubBucket[e.pubIndex].d, st);
  }

void PfxObjects::drawMultiply(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId) {
  if(hiddenByBench())
    return;
  if(!EncodeBatchOpt::isBatchEnabled()) {
    for(const auto& i:pubBucket)
      i.b->drawMultiply(cmd, scene, fId, i.d);
    return;
    }
  const auto& wl = passWorklists[fId];
  if(!EncodeBatchOpt::hasPfxPass(wl.activePassMask, EncodeBatchOpt::PfxPassMask::Multiply) || wl.mulDraws.empty())
    return;
  FrameProfile::Scope z(FrameProfile::Zone::EncodePfxDraw, EncodeBatchOpt::isProfileMarkersEnabled());
  PfxBindState st;
  for(const auto& e : wl.mulDraws)
    e.bucket->drawCommonBatched(cmd, scene, fId, e.trl, SceneGlobals::V_Main, e.alpha, pubBucket[e.pubIndex].d, st);
  }

void PfxObjects::drawTranslucent(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId) {
  if(hiddenByBench())
    return;
  if(!EncodeBatchOpt::isBatchEnabled()) {
    for(const auto& i:pubBucket)
      i.b->drawTranslucent(cmd, scene, fId, i.d);
    return;
    }
  const auto& wl = passWorklists[fId];
  if(!EncodeBatchOpt::hasPfxPass(wl.activePassMask, EncodeBatchOpt::PfxPassMask::Translucent) || wl.transDraws.empty())
    return;
  FrameProfile::Scope z(FrameProfile::Zone::EncodePfxDraw, EncodeBatchOpt::isProfileMarkersEnabled());
  PfxBindState st;
  for(const auto& e : wl.transDraws)
    e.bucket->drawCommonBatched(cmd, scene, fId, e.trl, SceneGlobals::V_Main, e.alpha, pubBucket[e.pubIndex].d, st);
  }

bool PfxObjects::hasHaze(uint8_t fId) const {
  if(hiddenByBench())
    return false;
  if(!EncodeBatchOpt::isBatchEnabled()) {
    const bool autoOn = FireHaze::enabled();
    for(const auto& i:pubBucket) {
      if(!autoOn && i.b->isAutoHazeBucket())
        continue;
      if(i.b->hasHaze(fId))
        return true;
      }
    return false;
    }
  const auto& wl = passWorklists[fId];
  if(!EncodeBatchOpt::hasPfxPass(wl.activePassMask, EncodeBatchOpt::PfxPassMask::Haze) || wl.hazeDraws.empty())
    return false;
  const bool autoOn = FireHaze::enabled();
  if(autoOn)
    return true;
  for(const auto& e : wl.hazeDraws) {
    if(!e.isAutoHaze)
      return true;
    }
  return false;
  }

void PfxObjects::drawHaze(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId) {
  if(hiddenByBench())
    return;
  if(!EncodeBatchOpt::isBatchEnabled()) {
    const bool autoOn = FireHaze::enabled();
    for(const auto& i:pubBucket) {
      if(!autoOn && FireHaze::isAutoHazeName(i.b->decl.dbgName))
        continue;
      i.b->drawHaze(cmd, scene, fId, i.d);
      }
    return;
    }
  const auto& wl = passWorklists[fId];
  if(!EncodeBatchOpt::hasPfxPass(wl.activePassMask, EncodeBatchOpt::PfxPassMask::Haze) || wl.hazeDraws.empty())
    return;
  const bool autoOn = FireHaze::enabled();
  if(!autoOn) {
    bool any = false;
    for(const auto& e : wl.hazeDraws) {
      if(!e.isAutoHaze) {
        any = true;
        break;
        }
      }
    if(!any)
      return;
    }
  FrameProfile::Scope z(FrameProfile::Zone::EncodePfxDraw, EncodeBatchOpt::isProfileMarkersEnabled());
  PfxBindState st;
  for(const auto& e : wl.hazeDraws) {
    if(!autoOn && e.isAutoHaze)
      continue;
    e.bucket->drawCommonBatched(cmd, scene, fId, false, SceneGlobals::V_Main, Material::Ghost, pubBucket[e.pubIndex].d, st);
    }
  }

FireHaze::Stats PfxObjects::fireHazeStats(uint8_t fId) const {
  FireHaze::Stats s;
  s.enabled       = FireHaze::enabled();
  s.activeSlots   = autoHazeActiveCount;
  s.candidates    = autoHazeLastCandCount;
  s.explicitHazes = autoHazeLastExplicitCount;
  s.hasHaze       = hasHaze(fId);
  return s;
  }

PfxBucket& PfxObjects::getBucket(const ParticleFx &decl) {
  if(const auto it=bucketOf.find(&decl); it!=bucketOf.end())
    return *it->second;
  bucket.emplace_back(decl,*this,scene,visual);
  bucketOf.emplace(&decl,&bucket.back());
  return bucket.back();
  }

PfxBucket& PfxObjects::getBucket(const Material& mat, const asset::VisualDecal& decal, asset::SpriteAlignment facing, int32_t bias) {
  const Tempest::Vec2 dimension{decal.dimension.x,decal.dimension.y};

  for(auto& i:spriteEmit)
    if(i.pfx->visMaterial==mat &&
       i.visualCamAlign==facing &&
       i.zBias==bias &&
       i.decalDim==dimension) {
      return getBucket(*i.pfx);
      }
  spriteEmit.emplace_back();
  auto& e = spriteEmit.back();

  e.visualCamAlign = facing;
  e.zBias          = bias;
  e.decalDim       = dimension;
  e.pfx.reset(new ParticleFx(mat,decal,facing,bias));
  return getBucket(*e.pfx);
  }

