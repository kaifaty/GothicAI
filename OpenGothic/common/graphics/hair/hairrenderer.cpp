#include "hairrenderer.h"

#include "graphics/mesh/protomesh.h"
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
    const auto vsBlob = GothicShader::get("hair_shadow.vert.sprv");
    const auto fsBlob = GothicShader::get("hair_shadow.frag.sprv");
    const auto vs     = device.shader(vsBlob.data, vsBlob.len);
    const auto fs     = device.shader(fsBlob.data, fsBlob.len);
    hairShadow        = device.pipeline(Tempest::Triangles, state, vs, fs);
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

void HairRenderer::Item::setAsGhost(bool ghost) {
  if(owner != nullptr)
    owner->setSlotGhost(id, ghost);
  }

void HairRenderer::Item::setWetness(float wetness) {
  if(owner != nullptr)
    owner->setSlotWetness(id, wetness);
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

bool HairRenderer::Item::capVisible() const {
  return owner != nullptr && owner->isSlotCapVisible(id);
  }

HairRenderer::HairRenderer(const SceneGlobals& scene, VisualObjects& visuals)
  : scene(scene), visuals(visuals) {
  }

HairRenderer::~HairRenderer() = default;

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
  s.ghost          = false;
  s.hasPrevMat     = false;
  s.capActive      = false;
  s.skinCurrActive = false;
  s.skinPrevActive = false;
  s.skinChanged    = false;
  s.asset          = asset;
  s.rampOverride   = rampOverride;
  s.currMat        = Tempest::Matrix4x4::mkIdentity();
  s.prevMat        = Tempest::Matrix4x4::mkIdentity();
  s.wetness        = 0.f;
  s.capItems.clear();
  s.skinCurr.clear();
  s.skinPrev.clear();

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
  slots[id].wetness = std::clamp(wetness, 0.f, 1.f);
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

bool HairRenderer::isSlotCapVisible(uint32_t id) const {
  if(id >= slots.size() || !slots[id].alive)
    return false;
  return slots[id].capActive;
  }

void HairRenderer::prepare(uint8_t fId) {
  instCpu.clear();
  skinCpu.clear();
  gbufDraws.clear();
  shadowDraws.clear();
  lastStats = Stats{};

  if(activeCount == 0)
    return;

#if defined(__APPLE__)
  const bool isMetal = true;
#else
  const bool isMetal = false;
#endif
  const HairLodParams lodParams = HairLodParams::defaults(isMetal);
  const bool          skinOn    = HairLodParams::skinAttachEnabled();
  const float         py        = std::abs(scene.proj.at(1, 1));
  const float         resY      = float(scene.screenRes().y);
  const Tempest::Vec3 camPos    = scene.camPos();
  const int           dbgMode   = hairDebugMode();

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

    const bool showCap = !s.capItems.empty() && HairLod::capAlpha(distM) > 0.01f;
    if(showCap != s.capActive) {
      s.capActive = showCap;
      for(auto& c : s.capItems)
        c.setVisible(showCap);
      }
    if(showCap)
      ++lastStats.capActiveCount;

    const uint32_t gpuInstId = uint32_t(instCpu.size());
    bool           emitted   = false;

    for(const HairGroupDesc& grp : asset.groups()) {
      const HairGroupLod lod = HairLod::evaluateGroup(grp, distM, scale, pixelAtHeadCm, lodParams);
      if(lod.activeStrands == 0)
        continue;

      const uint32_t attachBits = (skinOn && asset.hasSkinAttach() && grp.attach == HairAttachMode::SkinAttached)
                                      ? (uint32_t(HairAttachMode::SkinAttached) << 24u)
                                      : 0u;
      emitted = true;
      DrawCall dc;
      dc.asset                = &asset;
      dc.ramp                 = s.rampOverride != nullptr ? s.rampOverride : &asset.rampTexture();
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
      ig.params        = Tempest::Vec4(float(dbgMode), HairLod::BaseRoughness, 0.f, 0.f);
      ig.skinCurrOff   = InvalidSkinOffset;
      ig.skinPrevOff   = InvalidSkinOffset;
      ig.skinTriCount  = uint32_t(asset.skinTris().size());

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

  if(!instCpu.empty()) {
    auto&        device = Resources::device();
    auto&        buf    = instSsbo[fId];
    const size_t bytes  = instCpu.size() * sizeof(InstanceGpu);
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

void HairRenderer::drawGBuffer(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, bool historyOwner) {
  if(gbufDraws.empty() || !Shaders::options().doMaterialMaps)
    return;

  const auto& shaders = Shaders::inst();
  const auto& pso     = shaders.hairStrand[historyOwner ? 1 : 0];
  if(pso.isEmpty())
    return;

  cmd.setPipeline(pso);
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(3, instSsbo[fId]);
  cmd.setBinding(5, skinSsbo[fId]);

  const HairAsset*          boundAsset = nullptr;
  const Tempest::Texture2d* boundRamp  = nullptr;
  for(const DrawCall& dc : gbufDraws) {
    if(boundAsset != dc.asset) {
      cmd.setBinding(1, dc.asset->pointsBuffer());
      cmd.setBinding(2, dc.asset->strandsBuffer());
      boundAsset = dc.asset;
      }
    if(boundRamp != dc.ramp) {
      cmd.setBinding(4, *dc.ramp, Tempest::Sampler::bilinear(Tempest::ClampMode::ClampToEdge));
      boundRamp = dc.ramp;
      }
    cmd.setPushData(dc.push);
    cmd.draw(nullptr, 0, dc.vertexCount);
    }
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

  const HairAsset* boundAsset = nullptr;
  for(const DrawCall& dc : shadowDraws) {
    if(boundAsset != dc.asset) {
      cmd.setBinding(1, dc.asset->pointsBuffer());
      cmd.setBinding(2, dc.asset->strandsBuffer());
      boundAsset = dc.asset;
      }
    cmd.setPushData(dc.push);
    cmd.draw(nullptr, 0, dc.vertexCount);
    }
  }
