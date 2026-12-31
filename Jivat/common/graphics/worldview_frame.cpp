#include "worldview.h"
#include "worldview_internal.h"

#include "asset/material.h"
#include "asset/worldtypes.h"
#include "camera.h"
#include "frameprofile.h"
#include "gameservices.h"
#include "graphics/aquaticflora.h"
#include "graphics/clusterpagepool.h"
#include "graphics/encodebatch.h"
#include "graphics/foliageauto.h"
#include "graphics/grass/grassfield.h"
#include "physics/dynamicworld.h"
#include "physics/elementalfield.h"
#include "physics/worldwind.h"
#include "resources.h"
#include "shaders.h"
#include "utils/workers.h"

#include <Tempest/Attachment>
#include <Tempest/CommandBuffer>
#include <Tempest/Encoder>
#include <Tempest/Matrix4x4>
#include <Tempest/StorageBuffer>
#include <Tempest/StorageImage>
#include <Tempest/Texture2d>
#include <Tempest/Vec>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

using namespace Tempest;

void WorldView::preFrameUpdate(const Camera& camera, uint64_t tickCount, uint8_t fId) {
  FrameProfile::Scope all(FrameProfile::Zone::WorldPreFrame);
  const auto ldir = gSky.sunLight().dir();
  Tempest::Matrix4x4 shadow   [Resources::ShadowLayers];
  Tempest::Matrix4x4 shadowLwc[Resources::ShadowLayers];
  for(size_t i=0; i<Resources::ShadowLayers; ++i) {
    shadow   [i] = camera.viewShadow(ldir,i);
    shadowLwc[i] = camera.viewShadowLwc(ldir,i);
    }

  sGlobal.setViewProject(camera.view(),camera.projective(),camera.zNear(),camera.zFar(),shadow);
  sGlobal.setViewLwc(camera.viewLwc(),camera.projective(),shadowLwc);
  // JIVAT_VSM_SUN_ANCHOR=0: the light's space turns about the world's origin
  static const bool sunAnchor = [] {
    const char* v = std::getenv("JIVAT_VSM_SUN_ANCHOR");
    return v==nullptr || std::string_view(v)!="0";
    }();
  const auto vsmSun = camera.vsmSunView(ldir, sunAnchor ? vsmSunAnchor.follow(camera.originLwc(), ldir) : VsmSunGrid::Vec3d());
  sGlobal.setViewVsm(vsmSun.view, vsmSun.viewLwc, vsmSun.pageOrigin, vsmSun.depthAnchor);
  sGlobal.originLwc = camera.originLwc();
  sGlobal.setUnderWater(camera.isInWater());
  sGlobal.setSky(gSky);
  sGlobal.setWorld(*this);
  { FrameProfile::Scope z(FrameProfile::Zone::HousesTick); houses.tick(gSky.dayHour()); }
  {
    const auto* physics = GameServices::inst().physicsWorld();
    AquaticField::BedQueryFn bedQuery;
    if(physics != nullptr) {
      bedQuery = [physics](float x, float z, float refY, float& outBedY) {
        const auto r = physics->rayStatic(Vec3(x, refY + 260.f, z), Vec3(x, refY - 420.f, z));
        if(!r.hasCol)
          return false;
        outBedY = r.v.y;
        return true;
        };
      }
    aquatic.update(water.get(), waterfallSys, objGroup, bedQuery, AquaticFlora::enabled());
    ForestField::GroundQueryFn groundQuery;
    if(physics != nullptr) {
      groundQuery = [physics](float x, float z, float refY, float& outGroundY, Vec3& outNormal) {
        // Query ONLY the terrain mesh (C_Landscape), never fallen logs, boulders, fences or props.
        const auto land = physics->floorRay(Vec3(x, refY + 140.f, z), 420.f);
        if(!land.hasCol)
          return false;
        // Reject solid rock ledges, stone paving, wooden planks/bridges and water faces.
        if(land.mat == asset::MaterialGroup::STONE ||
           land.mat == asset::MaterialGroup::WOOD  ||
           land.mat == asset::MaterialGroup::METAL ||
           land.mat == asset::MaterialGroup::WATER)
          return false;
        // Reject spots covered by a boulder, fallen log or static prop resting on the terrain.
        const auto cover = physics->rayStatic(Vec3(x, land.v.y + 95.f, z), Vec3(x, land.v.y + 8.f, z));
        if(cover.hasCol && cover.v.y > land.v.y + 8.f && cover.v.y < land.v.y + 92.f)
          return false;
        outGroundY = land.v.y;
        outNormal  = land.n;
        return true;
        };
      }
    forest.update(water.get(), objGroup, groundQuery, FoliageAuto::enabled());
  }

  pfxGroup.setViewerPos(camera.originLwc());
  // the same wind as the cloth's and the vegetation's, m/s -> cm/ms
  const auto windMs = WorldWind::sample(tickCount, sGlobal.windPeriod, sGlobal.zWindEnabled, sGlobal.windScale);
  pfxGroup.setWind(windMs*0.1f);
  // Stage 3 ElementalField CPU step + GPU EnvField clipmap + GpuParticles VFX feed (0 ms when empty)
  {
    const float elemDt = (elemLastTick > 0u && tickCount >= elemLastTick)
                           ? std::clamp(float(tickCount - elemLastTick) * 0.001f, 0.f, 0.05f) : 0.f;
    elemLastTick = tickCount;
    if(!elemField.empty()) {
      auto& vfx = elemVfx;
      vfx.clear();
      elemField.tick(elemDt, windMs, gpuPfx ? &vfx : nullptr);
      if(gpuPfx) {
        for(const auto& ev : vfx) {
          if(ev.kind == ElementalField::VfxEvent::Kind::FireSparks) {
            auto sp = GpuPfx::preset(GpuPfx::Kind::Sparks, ev.pos + Vec3(0.f, 18.f, 0.f), 6u);
            sp.radius = 42.f; sp.speedMin = 90.f; sp.speedMax = 240.f;
            gpuPfx->emit(sp);
            auto em = GpuPfx::preset(GpuPfx::Kind::Embers, ev.pos + Vec3(0.f, 12.f, 0.f), 3u);
            em.radius = 45.f;
            gpuPfx->emit(em);
            } else if(ev.kind == ElementalField::VfxEvent::Kind::Steam) {
            auto st = GpuPfx::preset(GpuPfx::Kind::Steam, ev.pos + Vec3(0.f, 16.f, 0.f), 5u);
            st.radius = 48.f; st.sizeMin = 18.f; st.sizeMax = 34.f;
            gpuPfx->emit(st);
            } else {
            auto sn = GpuPfx::preset(GpuPfx::Kind::Snow, ev.pos + Vec3(0.f, 55.f, 0.f), 4u);
            sn.radius = 55.f; sn.speedMin = 15.f; sn.speedMax = 45.f;
            gpuPfx->emit(sn);
            }
          }
        }
      }
    if(gpuPfx) {
      for(const auto& s : solver.takeSpray()) {
        const float strong = std::clamp(s.pos.w / 3.f, 0.25f, 1.f);
        auto drops = GpuPfx::preset(GpuPfx::Kind::Water, {s.pos.x, s.pos.y + 4.f, s.pos.z}, uint32_t(3.f + 6.f * strong));
        drops.dir       = {s.velocity.x * 0.45f, 1.f, s.velocity.z * 0.45f};
        drops.speedMin *= 0.6f + 0.7f * strong;
        drops.speedMax *= 0.6f + 0.7f * strong;
        gpuPfx->emit(drops);
        }
      for(const auto& p : debris.update(camera.originLwc(), tickCount, solver.active())) {
        auto piece = GpuPfx::preset(p.twig ? GpuPfx::Kind::Twig : GpuPfx::Kind::Leaf, p.pos, 1u);
        piece.lifeMin = piece.lifeMax = p.life;
        gpuPfx->emit(piece);
        }
      }
    envMap.update(elemField, camera.originLwc());
    const auto& ep = envMap.params();
    sGlobal.setEnvField(envMap.active() ? Vec4(ep.originX, ep.originZ, ep.invExtent, 1.f) : Vec4(),
                        envMap.active() ? &envMap.texture() : nullptr);

    // Pooled dynamic flickering fire lights for active ElementalField clusters (0 lights & 0 ms when idle).
    if(!ElementalCfg::enabled() || elemField.empty()) {
      if(!elemLights.empty())
        elemLights.clear();
      } else {
      auto& fireLights = elemFires;
      elemField.collectFireLights(fireLights, float(tickCount) * 0.001f, 8u);
      if(elemLights.size() > fireLights.size())
        elemLights.resize(fireLights.size());
      while(elemLights.size() < fireLights.size()) {
        asset::LightPreset preset;
        preset.preset = "ELEMENTAL_FIRE";
        preset.range  = 420.f;
        auto l = gLights.add(preset);
        l.setVolScale(1.35f);
        elemLights.push_back(std::move(l));
        }
      for(size_t i = 0; i < fireLights.size(); ++i) {
        elemLights[i].setPosition(fireLights[i].pos);
        elemLights[i].setRange(fireLights[i].rangeCm);
        elemLights[i].setColor(fireLights[i].color);
        elemLights[i].setEnabled(true);
        }
      }
  }
  if(clothGpu)
    clothGpu->tick(tickCount);

  static const bool parallelPrep = [] {
    const char* e = std::getenv("JIVAT_PARALLEL_PREP");
    return e==nullptr || e[0]!='0';
    }();
  if(parallelPrep && !Workers::serialExecution() && pfxGroup.worthParallelTick()) {
    bool pfxTicked = false;
    {
    FrameProfile::Scope z(FrameProfile::Zone::PfxTick);
    Workers::parallelTasks(2,[&](size_t taskIdx) {
      if(taskIdx==0) {
        pfxTicked = pfxGroup.tickEmitters(tickCount);
        } else {
        gLights.tick(tickCount);
        gLights.ensureSpatialGrid();
        }
      });
    if(pfxTicked)
      pfxGroup.buildAllSsbo(true);
    }
    if(gpuPfx)
      gpuPfx->tick(tickCount);
    } else {
    { FrameProfile::Scope z(FrameProfile::Zone::PfxTick);    pfxGroup.tick(tickCount); }
    if(gpuPfx)
      gpuPfx->tick(tickCount);
    { FrameProfile::Scope z(FrameProfile::Zone::LightsTick); gLights.tick(tickCount);  }
    }
  // The fixed shader budget applies to visible zones, not to the world.
  if(wetZones.size()>WetZones::MaxZones) {
    const auto eye=camera.originLwc();
    std::partial_sort(wetZones.begin(),wetZones.begin()+WetZones::MaxZones,wetZones.end(),
                      [&](const auto& a,const auto& b) {
      return (eye-a.center).quadLength()<(eye-b.center).quadLength();
      });
    sGlobal.setWetZones(wetZones);
    }
  const bool gpuStreams=!streamSys->empty() && !Shaders::inst().waterfallExpand.isEmpty();
  streamSys->prepare(camera.originLwc(),fId,gpuStreams,sGlobal.viewProject());
  sGlobal.plungeWaves = streamSys->waves();
  sGlobal.setTime(tickCount);
  if(grass) {
    FrameProfile::Scope z(FrameProfile::Zone::GrassUpdate);
    grass->update();
    grassBend.prepare(sGlobal, camera.originLwc(), tickCount, Grass::bendEnabled() && grass->hasLiveCells());
    } else {
    grassBend.prepare(sGlobal, camera.originLwc(), tickCount, false);
    }
  landscapeSeams.commit(sGlobal, !streaming || streaming->ready());
  { FrameProfile::Scope z(FrameProfile::Zone::CommitUbo); sGlobal.commitUbo(fId); }

  {
  FrameProfile::Scope pfx(FrameProfile::Zone::PfxPrepare);
  pfxGroup.preFrameUpdate(fId);
  }
  visuals .preFrameUpdate(fId);
  }

void WorldView::prepareGlobals(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId) {
  sGlobal.prepareGlobals(cmd, fId);
  gLights.prepareGlobals(cmd, fId);
  visuals.prepareGlobals(cmd, fId);
  landscapeSeams.upload(cmd, fId, sGlobal);
  }

void WorldView::updateFrustrum(const Frustrum fr[]) {
  for(uint8_t i=0; i<SceneGlobals::V_Count; ++i)
    sGlobal.frustrum[i] = fr[i];
  }

void WorldView::visibilityPass(Tempest::Encoder<Tempest::CommandBuffer>& cmd, int pass, bool history,
                               bool visBufferActive, bool skipVisEligible) {
  cmd.setDebugMarker("Visibility");
  visuals.visibilityPass(cmd, pass, history, visBufferActive, skipVisEligible);
  }

bool WorldView::hasPagedVisBufferInstances(uint32_t hiddenTypes) const {
  return ClusterPagePool::inst().hasVisBufferInstances(&visuals, hiddenTypes);
  }

bool WorldView::hasSkinnedVisBufferCmds(uint32_t hiddenTypes) const {
  return visuals.treeHistoryCommands().hasSkinnedVisCmds(hiddenTypes);
  }

void WorldView::visibilityStats(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId) {
  visuals.visibilityStats(cmd, fId);
  }

void WorldView::visibilityVsm(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Tempest::StorageBuffer* geometryStats,
                              const Tempest::StorageBuffer* vsmPageListOverride, DrawCommands::VsmPassMode mode,
                              const Tempest::StorageBuffer* vsmStaticDirtyInd) {
  visuals.visibilityVsm(cmd, geometryStats, vsmPageListOverride, mode, vsmStaticDirtyInd);
  }

uint32_t WorldView::vsmClusterCount() const {
  return visuals.vsmClusterCount();
  }

void WorldView::drawHiZ(Tempest::Encoder<Tempest::CommandBuffer>& cmd) {
  visuals.drawHiZ(cmd);
  }

void WorldView::drawShadow(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId, uint8_t layer) {
  visuals.drawShadow(cmd,layer);
  if(hair)
    hair->drawShadow(cmd,fId,layer);
  if(clothGpu)
    clothGpu->drawShadow(cmd,fId,layer);
  pfxGroup.drawShadow(cmd,fId,layer);
  }

void WorldView::drawVsm(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                        const Tempest::StorageBuffer* vsmPageListOverride) {
  visuals.drawVsm(cmd, vsmPageListOverride);
  }

void WorldView::prepareGrassCpu(uint8_t fId) {
  if(grass)
    grass->prepare(fId);
  }

void WorldView::prepareHair(uint8_t fId) {
  if(hair)
    hair->prepare(fId);
  }

void WorldView::prepareClothGpu(uint8_t fId) {
  if(clothGpu)
    clothGpu->prepare(fId);
  }

void WorldView::prepareGpuParticles(uint8_t fId) {
  if(gpuPfx)
    gpuPfx->prepare(fId);
  }

void WorldView::simulateHair(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId) {
  if(hair)
    hair->simulate(cmd, fId);
  }

void WorldView::simulateClothGpu(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId) {
  if(clothGpu)
    clothGpu->simulate(cmd, fId);
  }

void WorldView::simulateGpuParticles(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId) {
  if(gpuPfx)
    gpuPfx->simulate(cmd, fId);
  }

void WorldView::emitGpuParticles(const GpuPfx::SpawnParams& params) {
  if(gpuPfx)
    gpuPfx->emit(params);
  }

void WorldView::emitBreakDebris(const Tempest::Vec3& pos, asset::MaterialGroup surface, float impulse) {
  if(gpuPfx)
    gpuPfx->emitBreakDebris(pos, surface, impulse);
  }

void WorldView::emitFireGpuSparks(const Tempest::Vec3& pos, float rateScale, float dtSec, uint32_t emitterId, float sizeScale) {
  if(gpuPfx)
    gpuPfx->emitFireSparks(pos, rateScale, dtSec, emitterId, sizeScale);
  }

bool WorldView::hasOitHair() const {
  return hair && hair->hasOitDraws();
  }

void WorldView::drawHairOitDepth(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId) const {
  if(hair)
    hair->drawOitDepth(cmd, fId);
  }

void WorldView::drawHairOit(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId,
                            const Tempest::StorageImage& skyIrradiance,
                            const Tempest::Attachment& skyViewLut,
                            const Tempest::Sampler& skySampler,
                            const Tempest::ZBuffer& hairDepth) const {
  if(hair)
    hair->drawOitAccum(cmd, fId, skyIrradiance, skyViewLut, skySampler, hairDepth);
  }

void WorldView::setHairWeatherWetness(const Wetness::State& state, bool instantOverride, float sunY) {
  if(hair)
    hair->setWeatherWetness(state, instantOverride, sunY);
  }

void WorldView::prepareGrass(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId, const Texture2d& hiZ, float depthRoundoff) {
  grassBend.dispatch(cmd);
  if(grass) {
    grass->cull(cmd, fId, hiZ, depthRoundoff);
    }
  }

void WorldView::drawGBuffer(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId, bool landscapeOnly,
                            DrawCommands::HistoryDraw history, uint32_t skipSkinnedVisBeforeCmdId) {
  // The blades go first: the ground under them then fails the depth test before its layers are shaded
  // (reports/engine/2026-11-17-grass-cost). Their own marker gives them a row of their own in the pass timings
  if(grass && !landscapeOnly && (!EncodeBatchOpt::isBatchEnabled() || grass->hasDraws())) {
    cmd.setDebugMarker("Grass");
    { FrameProfile::Scope z(FrameProfile::Zone::EncodeGrassDraw, EncodeBatchOpt::isProfileMarkersEnabled());
      grass->draw(cmd,fId,history!=DrawCommands::HistoryDraw::Off); }
    }
  // Without grass the previous marker can still be VisBuffer-Resolve.
  cmd.setDebugMarker("GBuffer");
  visuals.drawGBuffer(cmd, fId, history, skipSkinnedVisBeforeCmdId);
  if(hair && !landscapeOnly && !hair->empty()) {
    cmd.setDebugMarker("Hair");
    hair->drawGBuffer(cmd, fId, history!=DrawCommands::HistoryDraw::Off);
    cmd.setDebugMarker("GBuffer");
    }
  if(clothGpu && !landscapeOnly && clothGpu->hasDraws()) {
    cmd.setDebugMarker("ClothGpu");
    clothGpu->drawGBuffer(cmd, fId, history!=DrawCommands::HistoryDraw::Off);
    cmd.setDebugMarker("GBuffer");
    }
  if(!landscapeOnly)
    pfxGroup.drawGBuffer(cmd, fId, history!=DrawCommands::HistoryDraw::Off);
  }

bool WorldView::hasVisibleWater(const Frustrum& fr) {
  return visuals.hasVisibleWater(fr);
  }

void WorldView::drawWater(Tempest::Encoder<Tempest::CommandBuffer>& cmd) {
  visuals.drawWater(cmd);
  }

void WorldView::drawMultiply(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId) {
  visuals.drawMultiply(cmd);
  pfxGroup.drawMultiply(cmd, fId);
  }

bool WorldView::hasHaze(uint8_t fId) const {
  return pfxGroup.hasHaze(fId);
  }

void WorldView::drawHaze(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId) {
  pfxGroup.drawHaze(cmd, fId);
  }

FireHaze::Stats WorldView::fireHazeStats(uint8_t fId) const {
  return pfxGroup.fireHazeStats(fId);
  }

void WorldView::drawTranslucent(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId) {
  visuals.drawTranslucent(cmd);
  pfxGroup.drawTranslucent(cmd, fId);
  if(gpuPfx)
    gpuPfx->drawTranslucent(cmd, fId);
  }

bool WorldView::updateLights(int64_t gameTime) {
  gSky.updateLight(gameTime);
  if(!gLights.updateLights())
    return false;
  sGlobal.lights = &gLights.lightsSsbo();
  return true;
  }

void WorldView::updateRtScene(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId) {
  if(!Shaders::options().doRtScene)
    return;
  FrameProfile::Scope profile(FrameProfile::Zone::RtScene);
  visuals.updateRtScene(sGlobal.rtScene, cmd, fId);
  sGlobal.rtScene.refreshTextures(fId);
  }

void WorldView::postFrameupdate() {
  visuals.postFrameupdate();
  }
