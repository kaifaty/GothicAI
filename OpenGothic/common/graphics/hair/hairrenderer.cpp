#include "hairrenderer.h"
#include "resources.h"
#include "hairhelmet.h"

#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/renderrig.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/sceneglobals.h"
#include "graphics/shaders.h"

#include <Tempest/Device>
#include <Tempest/RenderState>
#include <Tempest/Shader>
#include <shader.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace {

int hairDebugMode() {
  static const int mode = [] {
    const char* e = std::getenv("OPENGOTHIC_HAIR_DEBUG");
    return e != nullptr ? std::atoi(e) : 0;
    }();
  return mode;
  }

} // namespace

void Shaders::compileHairShaders(bool historySupported) {
  auto& device = Resources::device();
  Tempest::RenderState state;
  state.setCullFaceMode(Tempest::RenderState::CullMode::NoCull);
  state.setZTestMode(Tempest::RenderState::ZTestMode::LEqual);
  state.setZWriteEnabled(true);

  {
    const auto vsBlob = GothicShader::get("hair_strand.vert.sprv");
    const auto fsBlob = GothicShader::get("hair_strand.frag.sprv");
    const auto vs     = device.shader(vsBlob.data, vsBlob.len);
    const auto fs     = device.shader(fsBlob.data, fsBlob.len);
    hairStrand[0]     = device.pipeline(Tempest::Triangles, state, vs, fs);
    if(historySupported) {
      const auto fsHistBlob = GothicShader::get("hair_strand_hist.frag.sprv");
      const auto fsHist     = device.shader(fsHistBlob.data, fsHistBlob.len);
      hairStrand[1]         = device.pipeline(Tempest::Triangles, state, vs, fsHist);
      }
  }
  {
    const auto vsBlob    = GothicShader::get("hair_oit.vert.sprv");
    const auto fsDepBlob = GothicShader::get("hair_oit_depth.frag.sprv");
    const auto fsBlob    = GothicShader::get("hair_oit.frag.sprv");
    const auto vs        = device.shader(vsBlob.data, vsBlob.len);
    const auto fsDep     = device.shader(fsDepBlob.data, fsDepBlob.len);
    const auto fs        = device.shader(fsBlob.data, fsBlob.len);
    Tempest::RenderState depState;
    depState.setCullFaceMode(Tempest::RenderState::CullMode::NoCull);
    depState.setZTestMode(Tempest::RenderState::ZTestMode::LEqual);
    depState.setZWriteEnabled(true);
    hairOitDepth = device.pipeline(Tempest::Triangles, depState, vs, fsDep);

    Tempest::RenderState oitState;
    oitState.setCullFaceMode(Tempest::RenderState::CullMode::NoCull);
    oitState.setZTestMode(Tempest::RenderState::ZTestMode::LEqual);
    oitState.setZWriteEnabled(false);
    oitState.setBlendSource(Tempest::RenderState::BlendMode::One);
    oitState.setBlendDest  (Tempest::RenderState::BlendMode::One);
    hairOitAccum[0] = device.pipeline(Tempest::Triangles, oitState, vs, fs);
    const auto fsVsmBlob = GothicShader::get("hair_oit_vsm.frag.sprv");
    const auto fsVsm     = device.shader(fsVsmBlob.data, fsVsmBlob.len);
    hairOitAccum[1] = device.pipeline(Tempest::Triangles, oitState, vs, fsVsm);

    const auto vsTriBlob = GothicShader::get("triangle.vert.sprv");
    const auto fsResBlob = GothicShader::get("hair_oit_resolve.frag.sprv");
    const auto vsTri     = device.shader(vsTriBlob.data, vsTriBlob.len);
    const auto fsRes     = device.shader(fsResBlob.data, fsResBlob.len);
    Tempest::RenderState resState;
    resState.setCullFaceMode(Tempest::RenderState::CullMode::NoCull);
    resState.setZTestMode(Tempest::RenderState::ZTestMode::Always);
    resState.setZWriteEnabled(false);
    resState.setBlendSource(Tempest::RenderState::BlendMode::One);
    resState.setBlendDest  (Tempest::RenderState::BlendMode::OneMinusSrcAlpha);
    hairOitResolve = device.pipeline(Tempest::Triangles, resState, vsTri, fsRes);
  }
  {
    const auto vsBlob = GothicShader::get("hair_shadow.vert.sprv");
    const auto fsBlob = GothicShader::get("hair_shadow.frag.sprv");
    const auto vs     = device.shader(vsBlob.data, vsBlob.len);
    const auto fs     = device.shader(fsBlob.data, fsBlob.len);
    hairShadow        = device.pipeline(Tempest::Triangles, state, vs, fs);
  }
  {
    const auto csBlob = GothicShader::get("hair_sim.comp.sprv");
    const auto cs     = device.shader(csBlob.data, csBlob.len);
    hairSim           = device.pipeline(cs);
  }
  }

void HairRenderer::Item::reset() {
  if(owner != nullptr) {
    owner->freeSlot(id);
    owner = nullptr;
    id    = 0;
    }
  }

void HairRenderer::Item::setObjMatrix(const Tempest::Matrix4x4& mat) {
  if(owner != nullptr)
    owner->setSlotMatrix(id, mat);
  }

void HairRenderer::Item::setVisible(bool visible) {
  if(owner != nullptr)
    owner->setSlotVisible(id, visible);
  }

void HairRenderer::Item::setScalpHidden(bool hidden) {
  if(owner != nullptr)
    owner->setSlotScalpHidden(id, hidden);
  }

void HairRenderer::Item::setAsGhost(bool ghost) {
  if(owner != nullptr)
    owner->setSlotGhost(id, ghost);
  }

void HairRenderer::Item::setWetness(float wetness) {
  if(owner != nullptr)
    owner->setSlotWetness(id, wetness);
  }

void HairRenderer::Item::clearWetnessOverride() {
  if(owner != nullptr)
    owner->clearSlotWetnessOverride(id);
  }

void HairRenderer::Item::setWaterImmersion(float immersion) {
  if(owner != nullptr)
    owner->setSlotWaterImmersion(id, immersion);
  }

float HairRenderer::Item::effectiveWetness() const {
  return owner != nullptr ? owner->slotEffectiveWetness(id) : 0.f;
  }

void HairRenderer::Item::setRampOverride(const Tempest::Texture2d* ramp) {
  if(owner != nullptr)
    owner->setSlotRamp(id, ramp);
  }

void HairRenderer::Item::setSkinDeformation(const std::vector<Tempest::Vec3>& restPositions,
                                            const std::vector<Tempest::Vec3>& currPositions) {
  if(owner != nullptr)
    owner->setSlotSkinDeformation(id, restPositions, currPositions);
  }

void HairRenderer::Item::clearSkinDeformation() {
  if(owner != nullptr)
    owner->clearSlotSkinDeformation(id);
  }

bool HairRenderer::Item::hasGuides() const {
  return owner != nullptr && owner->isSlotHasGuides(id);
  }

void HairRenderer::Item::setPhysicsCapsules(const HairCapsuleGpu* caps, uint32_t count) {
  if(owner != nullptr)
    owner->setSlotCapsules(id, caps, count);
  }

void HairRenderer::Item::resetPhysics() {
  if(owner != nullptr)
    owner->resetSlotPhysics(id);
  }

const Tempest::StorageBuffer* HairRenderer::Item::guideStateBuffer() const {
  return owner != nullptr ? owner->slotGuideState(id) : nullptr;
  }

bool HairRenderer::Item::capVisible() const {
  return owner != nullptr && owner->isSlotCapVisible(id);
  }

HairRenderer::HairRenderer(const SceneGlobals& scene, VisualObjects& visuals, const LightGroup* lights)
  : scene(scene), visuals(visuals), lights(lights) {
  const Tempest::Vec4 zero(0.f);
  dummyGuideStateSsbo = Resources::device().ssbo(&zero, sizeof(zero));
  }

HairRenderer::~HairRenderer() = default;

bool HairRenderer::oitEnabled() {
  const char* e = std::getenv("OPENGOTHIC_HAIR_OIT");
  return e == nullptr || std::atoi(e) != 0;
  }

bool HairRenderer::hasOitDraws() const {
  return oitEnabled() && !gbufDraws.empty() && Shaders::options().doMaterialMaps;
  }

void HairRenderer::setWindOverride(const Tempest::Vec3& windMs) {
  windOverrideActive = true;
  windOverrideMs     = windMs;
  }

void HairRenderer::clearWindOverride() {
  windOverrideActive = false;
  windOverrideMs     = Tempest::Vec3(0.f);
  }

void HairRenderer::setShelter(std::function<float(const Tempest::Vec3& headPos)> open) {
  shelter = std::move(open);
  }

void HairRenderer::setWeatherWetness(const Wetness::State& state, bool instantOverride, float sunY) {
  weatherWet     = state;
  weatherInstant = instantOverride;
  weatherSunY    = sunY;
  }

HairRenderer::Item HairRenderer::add(const HairAsset* asset, const Tempest::Texture2d* rampOverride) {
  if(asset == nullptr)
    return Item();

  uint32_t id = 0;
  if(!freeIds.empty()) {
    id = freeIds.back();
    freeIds.pop_back();
    } else {
    id = uint32_t(slots.size());
    slots.emplace_back();
    }

  Slot& s          = slots[id];
  s.alive          = true;
  s.visible        = true;
  s.scalpHidden    = false;
  s.ghost          = false;
  s.hasPrevMat     = false;
  s.capActive      = false;
  s.skinCurrActive = false;
  s.skinPrevActive = false;
  s.skinChanged    = false;
  s.forceSimReset  = true;
  s.asset          = asset;
  s.rampOverride   = rampOverride;
  s.currMat        = Tempest::Matrix4x4::mkIdentity();
  s.prevMat        = Tempest::Matrix4x4::mkIdentity();
  s.wetness        = 0.f;
  s.manualWetness  = false;
  s.waterImmersion = 0.f;
  s.wetState       = HairWetness::State{};
  s.capItems.clear();
  s.skinCurr.clear();
  s.skinPrev.clear();
  s.motion         = HairMotionState{};
  s.capsuleCount   = 0;
  s.simTier        = HairPhysics::Tier2;
  if(asset->hasGuides()) {
    const size_t stateBytes = size_t(asset->guidePointCount()) * 3u * sizeof(Tempest::Vec4);
    if(s.guideStateSsbo.byteSize() < stateBytes) {
      Resources::recycle(std::move(s.guideStateSsbo));
      s.guideStateSsbo = Resources::device().ssbo(Tempest::BufferHeap::Device, Tempest::Uninitialized, stateBytes);
      }
    }

  if(const ProtoMesh* cap = asset->capMesh()) {
    for(const auto& att : cap->attach) {
      for(const auto& sub : att.sub) {
        auto item = visuals.get(att, sub.material, sub.iboOffset, sub.iboLength, false);
        item.setVisible(false);
        s.capItems.push_back(std::move(item));
        }
      }
    }

  ++activeCount;
  return Item(*this, id);
  }

void HairRenderer::freeSlot(uint32_t id) {
  if(id >= slots.size() || !slots[id].alive)
    return;
  slots[id].alive          = false;
  slots[id].asset          = nullptr;
  slots[id].skinCurrActive = false;
  slots[id].skinPrevActive = false;
  slots[id].skinChanged    = false;
  slots[id].capItems.clear();
  slots[id].skinCurr.clear();
  slots[id].skinPrev.clear();
  if(!slots[id].guideStateSsbo.isEmpty())
    Resources::recycle(std::move(slots[id].guideStateSsbo));
  slots[id].capsuleCount = 0;
  slots[id].motion       = HairMotionState{};
  freeIds.push_back(id);
  if(activeCount > 0)
    --activeCount;
  }

void HairRenderer::setSlotMatrix(uint32_t id, const Tempest::Matrix4x4& mat) {
  if(id >= slots.size() || !slots[id].alive)
    return;
  Slot& s = slots[id];
  if(!s.hasPrevMat) {
    s.prevMat    = mat;
    s.hasPrevMat = true;
    }
  s.currMat = mat;
  for(auto& c : s.capItems)
    c.setObjMatrix(mat);
  }

void HairRenderer::setSlotVisible(uint32_t id, bool visible) {
  if(id >= slots.size() || !slots[id].alive)
    return;
  slots[id].visible = visible;
  if(!visible) {
    slots[id].capActive = false;
    for(auto& c : slots[id].capItems)
      c.setVisible(false);
    }
  }

void HairRenderer::setSlotScalpHidden(uint32_t id, bool hidden) {
  if(id >= slots.size() || !slots[id].alive)
    return;
  Slot& s = slots[id];
  if(s.scalpHidden == hidden)
    return;
  s.scalpHidden = hidden;
  if(hidden) {
    s.capActive = false;
    for(auto& c : s.capItems)
      c.setVisible(false);
    } else {
    s.forceSimReset = true;
    }
  }

void HairRenderer::setSlotGhost(uint32_t id, bool ghost) {
  if(id >= slots.size() || !slots[id].alive)
    return;
  slots[id].ghost = ghost;
  for(auto& c : slots[id].capItems)
    c.setAsGhost(ghost);
  }

void HairRenderer::setSlotWetness(uint32_t id, float wetness) {
  if(id >= slots.size() || !slots[id].alive)
    return;
  slots[id].manualWetness = true;
  slots[id].wetness       = std::clamp(wetness, 0.f, 1.f);
  }

void HairRenderer::clearSlotWetnessOverride(uint32_t id) {
  if(id >= slots.size() || !slots[id].alive)
    return;
  slots[id].manualWetness = false;
  }

void HairRenderer::setSlotWaterImmersion(uint32_t id, float immersion) {
  if(id >= slots.size() || !slots[id].alive)
    return;
  slots[id].waterImmersion = std::clamp(immersion, 0.f, 1.f);
  }

float HairRenderer::slotEffectiveWetness(uint32_t id) const {
  if(id >= slots.size() || !slots[id].alive)
    return 0.f;
  return slots[id].wetness;
  }

void HairRenderer::setSlotRamp(uint32_t id, const Tempest::Texture2d* ramp) {
  if(id >= slots.size() || !slots[id].alive)
    return;
  slots[id].rampOverride = ramp;
  }

void HairRenderer::setSlotSkinDeformation(uint32_t id,
                                          const std::vector<Tempest::Vec3>& restPositions,
                                          const std::vector<Tempest::Vec3>& currPositions) {
  if(id >= slots.size() || !slots[id].alive)
    return;
  Slot& s = slots[id];
  if(s.asset == nullptr || !s.asset->hasSkinAttach() || !HairLodParams::skinAttachEnabled())
    return;
  HairSkin::evaluate(s.asset->skinTris(), restPositions, currPositions, s.skinCurr);
  s.skinCurrActive = !s.skinCurr.empty();
  s.skinChanged    = true;
  }

void HairRenderer::clearSlotSkinDeformation(uint32_t id) {
  if(id >= slots.size() || !slots[id].alive)
    return;
  Slot& s = slots[id];
  if(!s.skinCurrActive)
    return;
  s.skinCurrActive = false;
  s.skinCurr.clear();
  s.skinChanged    = true;
  }

bool HairRenderer::isSlotHasGuides(uint32_t id) const {
  if(id >= slots.size() || !slots[id].alive || slots[id].asset == nullptr)
    return false;
  return slots[id].asset->hasGuides();
  }

void HairRenderer::setSlotCapsules(uint32_t id, const HairCapsuleGpu* caps, uint32_t count) {
  if(id >= slots.size() || !slots[id].alive)
    return;
  Slot& s = slots[id];
  const uint32_t n = (caps != nullptr) ? std::min(count, HairSimParamsGpu::MaxCapsules) : 0u;
  s.capsuleCount = n;
  for(uint32_t i = 0; i < n; ++i)
    s.capsules[i] = caps[i];
  }

void HairRenderer::resetSlotPhysics(uint32_t id) {
  if(id >= slots.size() || !slots[id].alive)
    return;
  slots[id].forceSimReset = true;
  }

const Tempest::StorageBuffer* HairRenderer::slotGuideState(uint32_t id) const {
  if(id >= slots.size() || !slots[id].alive || slots[id].guideStateSsbo.isEmpty())
    return nullptr;
  return &slots[id].guideStateSsbo;
  }

bool HairRenderer::isSlotCapVisible(uint32_t id) const {
  if(id >= slots.size() || !slots[id].alive)
    return false;
  return slots[id].capActive;
  }

void HairRenderer::prepare(uint8_t fId) {
  instCpu.clear();
  skinCpu.clear();
  simParamsCpu.clear();
  simDispatches.clear();
  gbufDraws.clear();
  shadowDraws.clear();
  lastStats = Stats{};

  const uint64_t nowTick    = scene.tickCount;
  const bool     tickPaused = hasLastTick && (nowTick == lastTickMs);
  const bool     tickRewind = hasLastTick && (nowTick < lastTickMs);
  const float    frameDtSec = (hasLastTick && nowTick > lastTickMs)
                                  ? float(nowTick - lastTickMs) * 0.001f
                                  : (1.f / 60.f);
  hasLastTick = true;
  lastTickMs  = nowTick;

  if(activeCount == 0)
    return;

#if defined(__APPLE__)
  const bool isMetal = true;
#else
  const bool isMetal = false;
#endif
  const HairLodParams lodParams   = HairLodParams::defaults(isMetal);
  const bool          skinOn      = HairLodParams::skinAttachEnabled();
  const bool          physOn      = HairLodParams::physicsEnabled();
  const Tempest::Vec3 worldWindMs = windOverrideActive ? windOverrideMs : scene.worldWindVelocity();
  const float         py          = std::abs(scene.proj.at(1, 1));
  const float         resY        = float(scene.screenRes().y);
  const Tempest::Vec3 camPos      = scene.camPos();
  const int           dbgMode     = hairDebugMode();

  if(lights != nullptr)
    lights->ensureSpatialGrid(); // nobody moves a light until the frame is prepared: nearLightsReadOnly below
  for(Slot& s : slots) {
    if(!s.alive || !s.visible || s.ghost || s.asset == nullptr)
      continue;

    const HairAsset&    asset  = *s.asset;
    const Tempest::Vec3 at     = Tempest::Vec3(s.currMat.at(3, 0), s.currMat.at(3, 1), s.currMat.at(3, 2));
    const Tempest::Vec3 cWorld = at + Tempest::Vec3(
        s.currMat.at(0, 0) * asset.bboxCenter().x + s.currMat.at(1, 0) * asset.bboxCenter().y + s.currMat.at(2, 0) * asset.bboxCenter().z,
        s.currMat.at(0, 1) * asset.bboxCenter().x + s.currMat.at(1, 1) * asset.bboxCenter().y + s.currMat.at(2, 1) * asset.bboxCenter().z,
        s.currMat.at(0, 2) * asset.bboxCenter().x + s.currMat.at(1, 2) * asset.bboxCenter().y + s.currMat.at(2, 2) * asset.bboxCenter().z);
    const float scale = std::max(
        Tempest::Vec3(s.currMat.at(0, 0), s.currMat.at(0, 1), s.currMat.at(0, 2)).length(),
        1e-4f);
    const float distCm        = std::max((cWorld - camPos).length(), 1.f);
    const float distM         = distCm * 0.01f;
    const float pixelAtHeadCm = (py > 1e-5f && resY > 0.f) ? (2.f * distCm / (py * resY)) : 0.05f;

    const bool showCap = !s.scalpHidden && !s.capItems.empty() && HairLod::capAlpha(distM) > 0.01f;
    if(showCap != s.capActive) {
      s.capActive = showCap;
      for(auto& c : s.capItems)
        c.setVisible(showCap);
      }
    if(showCap)
      ++lastStats.capActiveCount;

    // Phase H3: per-NPC wetness from global rain + overhead roof shelter + water immersion.
    // Strictly 0 raycasts and fast exit in dry weather.
    if(!s.manualWetness) {
      if(!HairWetness::enabled()) {
        s.wetness = 0.f;
        } else {
        if(HairWetness::needsShelterQuery(s.wetState, weatherWet, weatherInstant, cWorld)) {
          const float exp = shelter ? std::clamp(shelter(cWorld), 0.f, 1.f) : 1.f;
          HairWetness::recordShelter(s.wetState, exp, cWorld);
          ++lastStats.shelterQueries;
          }
        const float wetDt = tickRewind ? 0.f : frameDtSec;
        s.wetness = HairWetness::step(s.wetState, wetDt, weatherWet, weatherInstant, s.waterImmersion, weatherSunY);
        }
      }
    if(s.wetness > 0.001f)
      ++lastStats.wetInstances;

    // Phase H2: evaluate GPU guide physics tier, capsules, inertia, and WorldWind.
    s.simTier = HairPhysics::Tier2;
    if(!s.scalpHidden && physOn && asset.hasGuides() && !s.guideStateSsbo.isEmpty()) {
      const bool mustReset = s.forceSimReset || tickRewind || !s.motion.initialized;
      if(tickPaused && !mustReset) {
        s.simTier = HairPhysics::evaluateTier(distM);
        } else {
        HairCapsuleGpu        fallbackCap = HairPhysics::defaultHeadCapsule(asset.bboxCenter());
        const HairCapsuleGpu* caps        = s.capsuleCount > 0 ? s.capsules : &fallbackCap;
        const uint32_t        capCount    = s.capsuleCount > 0 ? s.capsuleCount : 1u;
        HairSimParamsGpu      simP;
        uint32_t              tier        = HairPhysics::Tier2;
        if(HairPhysics::buildFrameParams(s.motion, s.currMat, frameDtSec, distM, s.wetness, worldWindMs,
                                         asset.guideCount(), asset.guidePointCount(), caps, capCount,
                                         mustReset, simP, tier)) {
          const uint32_t pIdx = uint32_t(simParamsCpu.size());
          simParamsCpu.push_back(simP);
          simDispatches.push_back(SimDispatch{&asset, s.guideStateSsbo, asset.guideCount(), pIdx});
          ++lastStats.simInstances;
          lastStats.simGuides += asset.guideCount();
          }
        s.simTier       = tier;
        s.forceSimReset = false;
        }
      if(s.simTier == HairPhysics::Tier0)
        ++lastStats.simTier0;
      else if(s.simTier == HairPhysics::Tier1)
        ++lastStats.simTier1;
      else
        ++lastStats.simTier2;
      }

    const uint32_t gpuInstId = uint32_t(instCpu.size());
    bool           emitted   = false;
    const Tempest::StorageBuffer& slotGuideBuf = !s.guideStateSsbo.isEmpty() ? s.guideStateSsbo : dummyGuideStateSsbo;
    const uint32_t                slotGuideKey = !s.guideStateSsbo.isEmpty() ? uint32_t(&s-slots.data())+2u : 1u;

    for(const HairGroupDesc& grp : asset.groups()) {
      if(s.scalpHidden && (grp.kind == HairGroupKind::HairCrown ||
                           grp.kind == HairGroupKind::HairDynamic ||
                           grp.kind == HairGroupKind::HairShort))
        continue;
      const HairGroupLod lod = HairLod::evaluateGroup(grp, distM, scale, pixelAtHeadCm, lodParams);
      if(lod.activeStrands == 0)
        continue;

      uint32_t attachBits = 0u;
      if(skinOn && asset.hasSkinAttach() && grp.attach == HairAttachMode::SkinAttached)
        attachBits = uint32_t(HairAttachMode::SkinAttached) << 24u;
      else if(physOn && asset.hasGuides() && s.simTier < HairPhysics::Tier2 &&
              grp.attach == HairAttachMode::GuideSimulated)
        attachBits = uint32_t(HairAttachMode::GuideSimulated) << 24u;

      emitted = true;
      DrawCall dc;
      dc.asset                = &asset;
      dc.ramp                 = s.rampOverride != nullptr ? s.rampOverride : &asset.rampTexture();
      dc.guideState           = slotGuideBuf;
      dc.guideKey             = slotGuideKey;
      dc.push.instanceId      = gpuInstId;
      dc.push.firstStrand     = grp.firstStrand;
      dc.push.firstPoint      = grp.firstPoint;
      dc.push.pointsPerStrand = grp.pointsPerStrand;
      dc.push.strideAndEffK   = (lod.stride & 0xFFu) | ((lod.effectivePoints & 0xFFu) << 8u) |
                                ((uint32_t(grp.kind) & 0xFFu) << 16u) | attachBits;
      dc.push.wider           = lod.wider;
      dc.push.fadeAlpha       = lod.fadeAlpha;
      dc.push.shadowWidthCm   = 0.f;
      dc.vertexCount          = lod.activeStrands * (lod.effectivePoints - 1u) * 6u;
      gbufDraws.push_back(dc);

      ++lastStats.drawnGroups;
      lastStats.drawnStrands   += lod.activeStrands;
      lastStats.drawnTriangles += size_t(lod.activeStrands) * (lod.effectivePoints - 1u) * 2u;

      if(lod.shadowStrands > 0) {
        DrawCall sc = dc;
        sc.push.strideAndEffK = (lod.shadowStride & 0xFFu) | ((lod.shadowPoints & 0xFFu) << 8u) |
                                ((uint32_t(grp.kind) & 0xFFu) << 16u) | attachBits;
        sc.push.wider         = float(grp.strandCount) / float(lod.shadowStrands);
        sc.push.shadowWidthCm = 0.20f;
        sc.vertexCount        = lod.shadowStrands * (lod.shadowPoints - 1u) * 6u;
        shadowDraws.push_back(sc);
        lastStats.shadowTriangles += size_t(lod.shadowStrands) * (lod.shadowPoints - 1u) * 2u;
        }
      }

    if(emitted) {
      InstanceGpu ig;
      ig.currMat       = s.currMat;
      ig.prevMat       = s.hasPrevMat ? s.prevMat : s.currMat;
      ig.bboxCenterWet = Tempest::Vec4(asset.bboxCenter().x, asset.bboxCenter().y, asset.bboxCenter().z, s.wetness);
      uint32_t localLightCount = 0;
      if(lights != nullptr) {
        lights->nearLightsReadOnly(cWorld, 1200.f, nearLightsBuf);
        if(nearLightsBuf.size() > 4) {
          std::partial_sort(nearLightsBuf.begin(), nearLightsBuf.begin() + 4, nearLightsBuf.end(),
                            [&](const LightGroup::Near& a, const LightGroup::Near& b) {
                              const float da = (a.pos - cWorld).quadLength();
                              const float db = (b.pos - cWorld).quadLength();
                              const float sa = (a.color.x + a.color.y + a.color.z) / std::max(da, 100.f);
                              const float sb = (b.color.x + b.color.y + b.color.z) / std::max(db, 100.f);
                              return sa > sb;
                              });
          }
        localLightCount = uint32_t(std::min<size_t>(nearLightsBuf.size(), 4u));
        for(uint32_t li = 0; li < localLightCount; ++li) {
          const auto& nl   = nearLightsBuf[li];
          ig.lightPosR[li] = Tempest::Vec4(nl.pos.x, nl.pos.y, nl.pos.z, nl.range);
          ig.lightCol[li]  = Tempest::Vec4(nl.color.x, nl.color.y, nl.color.z, 0.f);
          }
        }
      ig.params        = Tempest::Vec4(float(dbgMode), HairLod::BaseRoughness, distM, float(localLightCount));
      ig.skinCurrOff   = InvalidSkinOffset;
      ig.skinPrevOff   = InvalidSkinOffset;
      ig.skinTriCount  = uint32_t(asset.skinTris().size());
      ig.guideCount    = asset.guideCount();
      ig.totalGuidePts = asset.guidePointCount();
      ig.simTier       = s.simTier;
      ig.guideFlags    = 0u;

      if(skinOn && asset.hasSkinAttach()) {
        if(s.skinCurrActive && s.skinPrevActive && !s.skinChanged && !s.skinCurr.empty()) {
          const uint32_t off = uint32_t(skinCpu.size());
          skinCpu.insert(skinCpu.end(), s.skinCurr.begin(), s.skinCurr.end());
          ig.skinCurrOff = off;
          ig.skinPrevOff = off;
          ++lastStats.skinActiveCount;
          lastStats.skinTriangles += s.skinCurr.size();
          } else {
          if(s.skinCurrActive && !s.skinCurr.empty()) {
            ig.skinCurrOff = uint32_t(skinCpu.size());
            skinCpu.insert(skinCpu.end(), s.skinCurr.begin(), s.skinCurr.end());
            ++lastStats.skinActiveCount;
            lastStats.skinTriangles += s.skinCurr.size();
            }
          if(s.skinPrevActive && !s.skinPrev.empty()) {
            ig.skinPrevOff = uint32_t(skinCpu.size());
            skinCpu.insert(skinCpu.end(), s.skinPrev.begin(), s.skinPrev.end());
            }
          }
        }

      instCpu.push_back(ig);
      ++lastStats.activeInstances;
      }

    if(s.skinChanged) {
      if(s.skinCurrActive) {
        s.skinPrev       = s.skinCurr;
        s.skinPrevActive = true;
        } else {
        s.skinPrev.clear();
        s.skinPrevActive = false;
        }
      s.skinChanged = false;
      }

    s.prevMat    = s.currMat;
    s.hasPrevMat = true;
    }

  auto& device = Resources::device();
  if(!simParamsCpu.empty()) {
    auto&        pbuf   = simParamsSsbo[fId];
    const size_t pbytes = simParamsCpu.size() * sizeof(HairSimParamsGpu);
    if(pbuf.byteSize() < pbytes) {
      Resources::recycle(std::move(pbuf));
      pbuf = device.ssbo(Tempest::BufferHeap::Upload, Tempest::Uninitialized, std::max<size_t>(pbytes * 2, 4096));
      }
    pbuf.update(simParamsCpu.data(), 0, pbytes);
    }

  if(!instCpu.empty()) {
    auto&        buf   = instSsbo[fId];
    const size_t bytes = instCpu.size() * sizeof(InstanceGpu);
    if(buf.byteSize() < bytes) {
      Resources::recycle(std::move(buf));
      buf = device.ssbo(Tempest::BufferHeap::Upload, Tempest::Uninitialized, std::max<size_t>(bytes * 2, 4096));
      }
    buf.update(instCpu.data(), 0, bytes);

    if(skinCpu.empty())
      skinCpu.push_back(HairSkinTriGpu{});
    auto&        sbuf   = skinSsbo[fId];
    const size_t sbytes = skinCpu.size() * sizeof(HairSkinTriGpu);
    if(sbuf.byteSize() < sbytes) {
      Resources::recycle(std::move(sbuf));
      sbuf = device.ssbo(Tempest::BufferHeap::Upload, Tempest::Uninitialized, std::max<size_t>(sbytes * 2, 4096));
      }
    sbuf.update(skinCpu.data(), 0, sbytes);
    }
  }

void HairRenderer::simulate(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId) {
  if(simDispatches.empty())
    return;

  const auto& shaders = Shaders::inst();
  if(shaders.hairSim.isEmpty())
    return;

  struct SimPush {
    uint32_t paramIdx = 0;
    };

  cmd.setFramebuffer({});
  cmd.setPipeline(shaders.hairSim);
  cmd.setBinding(3, simParamsSsbo[fId]);
  for(SimDispatch& sd : simDispatches) {
    cmd.setBinding(0, sd.asset->guideDescsBuffer());
    cmd.setBinding(1, sd.asset->guideRestBuffer());
    cmd.setBinding(2, sd.guideState);
    SimPush push{sd.paramIdx};
    cmd.setPushData(push);
    cmd.dispatch((sd.guideCount + 63u) / 64u, 1u, 1u);
    }
  }

void HairRenderer::drawGBuffer(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, bool historyOwner) {
  if(oitEnabled() || gbufDraws.empty() || !Shaders::options().doMaterialMaps)
    return;

  const auto& shaders = Shaders::inst();
  const auto& pso     = shaders.hairStrand[historyOwner ? 1 : 0];
  if(pso.isEmpty())
    return;

  cmd.setPipeline(pso);
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(3, instSsbo[fId]);
  cmd.setBinding(5, skinSsbo[fId]);

  const HairAsset*              boundAsset = nullptr;
  const Tempest::Texture2d*     boundRamp  = nullptr;
  uint32_t                      boundGuide = 0;
  for(const DrawCall& dc : gbufDraws) {
    if(boundAsset != dc.asset) {
      cmd.setBinding(1, dc.asset->pointsBuffer());
      cmd.setBinding(2, dc.asset->strandsBuffer());
      cmd.setBinding(6, dc.asset->guideDescsBuffer());
      cmd.setBinding(7, dc.asset->guideRestBuffer());
      boundAsset = dc.asset;
      }
    if(boundRamp != dc.ramp) {
      cmd.setBinding(4, *dc.ramp, Tempest::Sampler::bilinear(Tempest::ClampMode::ClampToEdge));
      boundRamp = dc.ramp;
      }
    if(boundGuide != dc.guideKey) {
      cmd.setBinding(8, dc.guideState);
      boundGuide = dc.guideKey;
      }
    cmd.setPushData(dc.push);
    cmd.draw(nullptr, 0, dc.vertexCount);
    }
  }

void HairRenderer::drawOitDepth(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId) {
  if(!hasOitDraws())
    return;

  const auto& shaders = Shaders::inst();
  if(shaders.hairOitDepth.isEmpty())
    return;

  cmd.setPipeline(shaders.hairOitDepth);
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(3, instSsbo[fId]);
  cmd.setBinding(5, skinSsbo[fId]);

  const HairAsset*              boundAsset = nullptr;
  uint32_t                      boundGuide = 0;
  for(const DrawCall& dc : gbufDraws) {
    if(boundAsset != dc.asset) {
      cmd.setBinding(1, dc.asset->pointsBuffer());
      cmd.setBinding(2, dc.asset->strandsBuffer());
      cmd.setBinding(6, dc.asset->guideDescsBuffer());
      cmd.setBinding(7, dc.asset->guideRestBuffer());
      boundAsset = dc.asset;
      }
    if(boundGuide != dc.guideKey) {
      cmd.setBinding(8, dc.guideState);
      boundGuide = dc.guideKey;
      }
    cmd.setPushData(dc.push);
    cmd.draw(nullptr, 0, dc.vertexCount);
    }
  }

void HairRenderer::drawOitAccum(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId,
                                const Tempest::StorageImage& skyIrradiance,
                                const Tempest::Attachment& skyViewLut,
                                const Tempest::Sampler& skySampler,
                                const Tempest::ZBuffer& hairDepth) {
  if(!hasOitDraws())
    return;

  const auto& shaders = Shaders::inst();
  const bool  useVsm  = scene.vsmEnabled && scene.vsmPageTbl != nullptr && scene.vsmPageData != nullptr;
  const auto& pso     = shaders.hairOitAccum[useVsm ? 1 : 0];
  if(pso.isEmpty())
    return;

  const auto& sm0 = scene.shadowMap[0] != nullptr ? *scene.shadowMap[0] : Resources::fallbackBlack();
  const auto& sm1 = scene.shadowMap[1] != nullptr ? *scene.shadowMap[1] : Resources::fallbackBlack();

  cmd.setPipeline(pso);
  cmd.setBinding(0,  scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(3,  instSsbo[fId]);
  cmd.setBinding(5,  skinSsbo[fId]);
  cmd.setBinding(9,  skyIrradiance);
  cmd.setBinding(10, skyViewLut, skySampler);
  cmd.setBinding(11, sm0, Resources::shadowSampler());
  cmd.setBinding(12, sm1, Resources::shadowSampler());
  if(useVsm) {
    cmd.setBinding(13, *scene.vsmPageTbl);
    cmd.setBinding(14, *scene.vsmPageData);
    }
  cmd.setBinding(15, hairDepth, Tempest::Sampler::nearest(Tempest::ClampMode::ClampToEdge));

  const HairAsset*              boundAsset = nullptr;
  const Tempest::Texture2d*     boundRamp  = nullptr;
  uint32_t                      boundGuide = 0;
  for(const DrawCall& dc : gbufDraws) {
    if(boundAsset != dc.asset) {
      cmd.setBinding(1, dc.asset->pointsBuffer());
      cmd.setBinding(2, dc.asset->strandsBuffer());
      cmd.setBinding(6, dc.asset->guideDescsBuffer());
      cmd.setBinding(7, dc.asset->guideRestBuffer());
      boundAsset = dc.asset;
      }
    if(boundRamp != dc.ramp) {
      cmd.setBinding(4, *dc.ramp, Tempest::Sampler::bilinear(Tempest::ClampMode::ClampToEdge));
      boundRamp = dc.ramp;
      }
    if(boundGuide != dc.guideKey) {
      cmd.setBinding(8, dc.guideState);
      boundGuide = dc.guideKey;
      }
    cmd.setPushData(dc.push);
    cmd.draw(nullptr, 0, dc.vertexCount);
    }
  }

void HairRenderer::drawOitResolve(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                                  const Tempest::Attachment& accum,
                                  const Tempest::Attachment& tau) {
  const auto& shaders = Shaders::inst();
  if(shaders.hairOitResolve.isEmpty())
    return;
  cmd.setPipeline(shaders.hairOitResolve);
  cmd.setBinding(0, accum, Tempest::Sampler::nearest(Tempest::ClampMode::ClampToEdge));
  cmd.setBinding(1, tau,   Tempest::Sampler::nearest(Tempest::ClampMode::ClampToEdge));
  cmd.draw(nullptr, 0, 3);
  }

void HairRenderer::drawShadow(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, uint8_t layer) {
  if(shadowDraws.empty())
    return;

  const auto& shaders = Shaders::inst();
  if(shaders.hairShadow.isEmpty())
    return;

  const auto view = SceneGlobals::VisCamera(SceneGlobals::V_Shadow0 + layer);
  cmd.setPipeline(shaders.hairShadow);
  cmd.setBinding(0, scene.uboGlobal[view]);
  cmd.setBinding(3, instSsbo[fId]);
  cmd.setBinding(5, skinSsbo[fId]);

  const HairAsset*              boundAsset = nullptr;
  uint32_t                      boundGuide = 0;
  for(const DrawCall& dc : shadowDraws) {
    if(boundAsset != dc.asset) {
      cmd.setBinding(1, dc.asset->pointsBuffer());
      cmd.setBinding(2, dc.asset->strandsBuffer());
      cmd.setBinding(6, dc.asset->guideDescsBuffer());
      cmd.setBinding(7, dc.asset->guideRestBuffer());
      boundAsset = dc.asset;
      }
    if(boundGuide != dc.guideKey) {
      cmd.setBinding(8, dc.guideState);
      boundGuide = dc.guideKey;
      }
    cmd.setPushData(dc.push);
    cmd.draw(nullptr, 0, dc.vertexCount);
    }
  }

namespace HairHelmet {

bool bodyCoversHead(const ProtoMesh*          body,
                    const Skeleton*           sk,
                    const RenderRig*          rig,
                    const Tempest::Matrix4x4* rigBind,
                    size_t                    rigCount) {
  if(body == nullptr || sk == nullptr || sk->BIP01_HEAD >= sk->nodes.size())
    return false;

  // Check skinned geometry weighted to BIP01 HEAD reaching into a full helmet/hood/wig crown
  // (>= 26.5 cm in BIP01 HEAD local +X). Note: rigid body->attach entries on BIP01 HEAD are NOT
  // used because several open-head armors (ARMOR_DJG_L, ARMOR_PIR_L/M_ADDON) carry dummy head
  // attachments that are replaced by the character's head, and ARMOR_PIR_H_ADDON's open tricorn
  // hat (25.8 cm) sits naturally over the hero's hair and ponytail.
  if(rig != nullptr && rigBind != nullptr) {
    auto invHead = sk->tr[sk->BIP01_HEAD];
    invHead.inverse();
    for(size_t r = 0; r < body->nodePoints.size() && r < rigCount; ++r) {
      if(rig->sourceOf(r) != sk->BIP01_HEAD || body->nodePoints[r].empty())
        continue;
      auto toHead = invHead;
      toHead.mul(rigBind[r]);
      for(auto pt : body->nodePoints[r]) {
        toHead.project(pt);
        if(pt.x >= HeadCrownThresholdCm)
          return true;
        }
      }
    return false;
    }

  if(sk->BIP01_HEAD < body->nodePoints.size())
    return pointsCoverHead(body->nodePoints[sk->BIP01_HEAD]);
  return false;
  }

} // namespace HairHelmet
