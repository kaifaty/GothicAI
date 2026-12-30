#include "renderer.h"
#include "resources.h"
#include "settings.h"
#include "graphics/waterfalls.h"

#include <Tempest/Log>
#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "camera.h"
#include "graphics/aquaticflora.h"
#include "graphics/encodebatch.h"
#include "graphics/foliageauto.h"
#include "graphics/grass/grassflora.h"
#include "graphics/hearthfire.h"
#include "graphics/windowauto.h"

using namespace Tempest;

int32_t Renderer::benchMotionBlur         = -1;
float   Renderer::benchMotionBlurStrength = 1.f;
int32_t Renderer::benchLandscapeBlend     = -1;

void Renderer::prepareTaa(WorldView& wview, const Camera& camera) {
  // the path tracer accumulates its own frames, with a camera that stands still
  // the temporal upscale (graphics plan 1g) takes the jitter and the history of the TAA in its own way
  temporal.active = settings.taaEnabled && !settings.pathTraceEnabled && temporal.outSize.w>0;
  taa.active      = settings.taaEnabled && !settings.pathTraceEnabled && (!taa.output.isEmpty() || temporal.active);
  if(!taa.active) {
    taa.valid = false;
    wview.setJitter(nullptr);
    wview.setMipBias(0);
    wview.setTaaFrame(false, false, 0);
    return;
    }
  wview.setMipBias(temporal.active ? temporal.mipBias : settings.taaMipBias);

  // the camera pair without jitter (updateCamera); the shadows (Camera::viewShadow*) are made from it too
  if(!camHistory.continuous)
    taa.valid = false;

  const bool lampTaa = settings.vsmLampSoft==VsmLampShadow::Mode::Stochastic;
  wview.setTaaFrame(true, lampTaa, taa.frame);
  const Vec2 px = temporal.active ? Taa::jitterPx(taa.frame++, temporal.phases) : Taa::jitterPx(taa.frame++);
  const auto j  = Taa::jitterMatrix(px, uint32_t(zbuffer.w()), uint32_t(zbuffer.h()));
  taa.jitter    = px;
  if(taa.valid)
    taa.reproject = Taa::reprojection(camHistory.cur, camHistory.prev, j);

  // the main view only: the frustum, SSAO and everything in SceneGlobals; not the shadows, UI or inventory
  auto m = j; m.mul(proj);        proj        = m;
  m      = j; m.mul(viewProj);    viewProj    = m;
  m      = j; m.mul(viewProjLwc); viewProjLwc = m;
  wview.setJitter(&j);
  }

void Renderer::prepareMotion(WorldView& wview) {
  // Motion vectors of objects (graphics plan 1b): the camera's part of the residual, with this frame's jitter on both
  // sides so that the difference has none. On a cut, a jump or the first frame no reprojection and the previous
  // camera is this one: the residual of a moving object then comes from its own move only
  const auto jitter = taa.active ? Taa::jitterMatrix(taa.jitter, uint32_t(zbuffer.w()), uint32_t(zbuffer.h()))
                                 : Matrix4x4::mkIdentity();
  const auto mc = Taa::motionCamera(camHistory.cur, camHistory.prev, camHistory.continuous, jitter);
  motionBlur.reproject = mc.reprojectClip;
  wview.setMotionVectors(settings.motionVectors, mc.reprojectClip, mc.viewProjectPrev);
  }

void Renderer::setupMotionBlurSettings() {
  // camera + per-object motion blur (graphics/motionblur.h): [INTERNAL] motionBlur=off|object|on|<strength>, JIVAT_MOTION_BLUR wins
  settings.motionBlurMode     = MotionBlur::Mode::Full;
  settings.motionBlurStrength = 1.f;
  const auto iniMb = ::Settings::getS("INTERNAL", "motionBlur");
  if(!iniMb.empty())
    MotionBlur::parseSwitch(iniMb, settings.motionBlurMode, settings.motionBlurStrength);
  const char* envMb   = std::getenv("JIVAT_MOTION_BLUR");
  const bool  fromEnv = envMb!=nullptr && *envMb!='\0' &&
                        MotionBlur::parseSwitch(envMb, settings.motionBlurMode, settings.motionBlurStrength);
  Log::i("render: motion blur = ", MotionBlur::modeName(settings.motionBlurMode),
         " (strength ", settings.motionBlurStrength, ")",
         fromEnv ? " by JIVAT_MOTION_BLUR" : " by [INTERNAL] motionBlur");

  // landscape seam height-blending & steep-cliff biplanar projection (graphics/landscapeblend.h)
  settings.landscapeBlendMode = LandscapeBlend::Mode::Full;
  const auto iniLb = ::Settings::getS("INTERNAL", "landscapeBlend");
  if(!iniLb.empty())
    LandscapeBlend::parseMode(iniLb, settings.landscapeBlendMode);
  const int envLb = LandscapeBlend::envOverride();
  if(envLb>=0)
    settings.landscapeBlendMode = static_cast<LandscapeBlend::Mode>(envLb);
  static const char* const lbNames[] = {"off","cliff","seam","on"};
  Log::i("render: landscape blend = ", lbNames[uint8_t(settings.landscapeBlendMode) & 3u],
         envLb>=0 ? " by JIVAT_LANDSCAPE_BLEND" : " by [INTERNAL] landscapeBlend");
  FoliageAuto::setSwitch(::Settings::getI("INTERNAL", "foliageAuto")!=0);
  Log::i("render: foliage auto = ", FoliageAuto::enabled() ? "on" : "off",
         " by [INTERNAL] foliageAuto");
  WindowAuto::setSwitch(::Settings::getI("INTERNAL", "windowAuto")!=0);
  Log::i("render: window auto = ", WindowAuto::enabled() ? "on" : "off",
         " by [INTERNAL] windowAuto");
  HearthFire::setSwitch(::Settings::getI("INTERNAL", "hearthFire")!=0);
  Log::i("render: hearth fire = ", HearthFire::enabled() ? "on" : "off",
         " by [INTERNAL] hearthFire");
  Grass::setFloraSwitch(::Settings::getI("INTERNAL", "grassFlora")!=0);
  Log::i("render: grass flora = ", Grass::floraEnabled() ? "on" : "off",
         " by [INTERNAL] grassFlora");
  AquaticFlora::setSwitch(::Settings::getI("INTERNAL", "aquaticFlora")!=0);
  Log::i("render: aquatic flora = ", AquaticFlora::enabled() ? "on" : "off",
         " by [INTERNAL] aquaticFlora");
  }

void Renderer::prepareLandscapeBlend(WorldView& wview) {
  const auto mode = LandscapeBlend::resolveMode(settings.landscapeBlendMode, benchLandscapeBlend);
  const bool allow = !captureLandscapeDepth && !settings.pathTraceEnabled && treeProbe==nullptr;
  wview.sceneGlobals().setLandscapeBlend(allow && LandscapeBlend::seamEnabled(mode),
                                         allow && LandscapeBlend::cliffEnabled(mode));
  wview.sceneGlobals().setFoliageAuto(allow && FoliageAuto::enabled());
  wview.sceneGlobals().setWindowAuto(allow && WindowAuto::enabled());
  wview.sceneGlobals().setHearthFire(allow && HearthFire::enabled());
  wview.sceneGlobals().setAquaticFlora(allow && AquaticFlora::enabled());
  }

void Renderer::prepareMotionBlur(uint64_t tickCount) {
  const auto  mbMode     = (benchMotionBlur>=0) ? MotionBlur::Mode(benchMotionBlur) : settings.motionBlurMode;
  const float mbStrength = (benchMotionBlur>=0) ? benchMotionBlurStrength : settings.motionBlurStrength;
  // Skip cleanly on cuts, teleports, first frame, and probe/pathtrace passes (0.000 ms GPU, 0 B lazy VRAM).
  const bool  allowMb    = mbMode!=MotionBlur::Mode::Off && mbStrength>0.001f && camHistory.continuous &&
                           !captureLandscapeDepth && !settings.pathTraceEnabled && treeProbe==nullptr &&
                           !zbuffer.isEmpty() && !gbufMotion.isEmpty();
  float dtSec = MotionBlur::TargetFrameTimeSec;
  if(motionBlur.lastTick!=0 && tickCount>motionBlur.lastTick)
    dtSec = std::min(float(tickCount - motionBlur.lastTick) * 0.001f, 0.1f);
  motionBlur.lastTick         = tickCount;
  motionBlur.lastDtSec        = dtSec;
  motionBlur.halfShutterScale = allowMb ? MotionBlur::evaluateHalfShutterScale(dtSec, mbStrength) : 0.f;
  motionBlur.cameraWeight     = MotionBlur::cameraWeight(mbMode);
  motionBlur.activeThisFrame  = allowMb && motionBlur.halfShutterScale>0.0001f;
  }

void Renderer::drawMotionView(Attachment& result, Encoder<CommandBuffer>& cmd) {
  if(!settings.motionView || gbufMotion.isEmpty())
    return;
  // debug: the frame is the residual, direction as hue, length as brightness (motion_view.frag)
  struct Push {
    float pxPerUnitX = 0; // pixels of the internal resolution per texture coordinate
    float pxPerUnitY = 0;
    float fullPx     = 2; // px/frame of full brightness
    } push;
  push.pxPerUnitX = float(gbufMotion.w());
  push.pxPerUnitY = float(gbufMotion.h());
  push.fullPx     = settings.motionViewPx;
  cmd.setDebugMarker("Motion-view");
  cmd.setFramebuffer({{result, Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, gbufMotion, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPushData(push);
  cmd.setPipeline(shaders.motionView);
  cmd.draw(nullptr, 0, 3);
  }

void Renderer::drawReactiveView(Attachment& result, Encoder<CommandBuffer>& cmd) {
  if(!settings.taaReactiveView || taa.reactive.isEmpty())
    return;
  // debug: the frame is the TAA reactive mask as it was written, before the ceiling (reactive_view.frag)
  cmd.setDebugMarker("Reactive-view");
  cmd.setFramebuffer({{result, Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, taa.reactive, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPipeline(shaders.reactiveView);
  cmd.draw(nullptr, 0, 3);
  }

void Renderer::drawSsaoView(Attachment& result, Encoder<CommandBuffer>& cmd) {
  if((benchSsaoStudy & 2u)==0 || !ssao.valid || ssao.ssaoBlur.isEmpty() || ssao.ssaoBlur.size()!=result.size())
    return;
  // debug: the frame is the blurred occlusion as the ambient light takes it, in the red channel (1 open)
  cmd.setDebugMarker("SSAO-view");
  cmd.setFramebuffer({{result, Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, ssao.ssaoBlur, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPipeline(shaders.copy);
  cmd.draw(nullptr, 0, 3);
  }

void Renderer::drawWetSurfaces(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview) {
  const Size sz = gbufDiffuse.size();
  const bool shoreOn = wview.waterShore().active();
  const bool sprayOn = wview.waterfalls().hasSpray();
  const bool envOn   = wview.envField().active();
  // prepareFrame already selected the ORM lighting path. EnvField can become
  // empty in preFrameUpdate, but this frame still needs the three outputs.
  if(sz.w<=0 || sz.h<=0)
    return;

  wet.diffuse = transientPool.acquire(TextureFormat::RGBA8, sz, "wet.diffuse", true);
  wet.normal  = transientPool.acquire(TextureFormat::R32U,  sz, "wet.normal",  true);
  wet.orm     = transientPool.acquire(TextureFormat::RGBA8, sz, "wet.orm",     true);
  auto& outDiff = wet.diffuse.attachment();
  auto& outNorm = wet.normal.attachment();
  auto& outOrm  = wet.orm.attachment();

  const auto& scene    = wview.sceneGlobals();
  const bool  decOn    = worldDecals.activeThisFrame();
  const auto& srcDiff  = decOn ? worldDecals.outDiffuse() : gbufDiffuse;
  const auto& srcNorm  = decOn ? worldDecals.outNormal()  : gbufNormal;
  const bool  hasOrm   = decOn || (Shaders::options().doMaterialMaps && !gbufOrm.isEmpty());
  const bool  hasRt    = Shaders::options().doRayQuery && !scene.rtScene.tlas.isEmpty();
  const auto& sp       = wview.waterShore().params();
  const auto& sc       = wview.waterfalls().sprayCapsule();
  const auto& solver   = wview.waterSolver();
  auto        push     = Wetness::makePush(wet.state, wet.timeMs, hasOrm, hasRt,
                                           shoreOn, sp.originX, sp.originZ, sp.invExtent,
                                           sprayOn ? sc.bottom : nullptr,
                                           sprayOn ? sc.top    : nullptr);
  if(solver.active()) {
    push.flags   |= Wetness::FlagHasTrace;
    push.trace[0] = solver.now();
    }
  else if(wet.noTrace.isEmpty()) {
    const float never[2] = {};
    wet.noTrace = Resources::device().ssbo(never, sizeof(never));
    }

  cmd.setDebugMarker("WetSurfaces");
  cmd.setFramebuffer({{outDiff, Tempest::Discard, Tempest::Preserve},
                      {outNorm, Tempest::Discard, Tempest::Preserve},
                      {outOrm,  Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, srcDiff, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(2, srcNorm, Sampler::nearest(ClampMode::ClampToEdge));
  if(hasOrm)
    cmd.setBinding(3, decOn ? worldDecals.outOrm() : gbufOrm, Sampler::nearest(ClampMode::ClampToEdge));
  else
    cmd.setBinding(3, Resources::fallbackBlack(), Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(4, zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
  if(shoreOn)
    cmd.setBinding(5, wview.waterShore().texture(), Sampler::nearest(ClampMode::ClampToEdge));
  else
    cmd.setBinding(5, Resources::fallbackBlack(), Sampler::nearest(ClampMode::ClampToEdge));
  if(envOn)
    cmd.setBinding(12, wview.envField().texture(), Sampler::bilinear(ClampMode::ClampToEdge));
  else
    cmd.setBinding(12, Resources::fallbackBlack(), Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setBinding(13, solver.active() ? solver.trace() : wet.noTrace);
  if(hasRt) {
    cmd.setBinding(6, scene.rtScene.tlas);
    cmd.setPipeline(shaders.wetSurfaceRT);
    } else {
    cmd.setPipeline(shaders.wetSurface);
    }
  cmd.setPushData(push);
  cmd.draw(nullptr, 0, 3);
  }

void Renderer::setupWaterfallsSettings() {
  settings.waterfallsEnabled = true;
  const auto iniWf = ::Settings::getS("INTERNAL", "waterfalls");
  if(!iniWf.empty())
    Waterfalls::parseSwitch(iniWf, settings.waterfallsEnabled);
  const int envWf = Waterfalls::envOverride();
  if(envWf>=0)
    settings.waterfallsEnabled = envWf!=0;
  Log::i("render: waterfalls = ", settings.waterfallsEnabled ? "on" : "off",
         envWf>=0 ? " by JIVAT_WATERFALLS" : " by [INTERNAL] waterfalls");

  settings.waterfallFlipbook = true;
  const auto iniFb = ::Settings::getS("INTERNAL", "waterfallFlipbook");
  if(!iniFb.empty())
    Waterfalls::parseSwitch(iniFb, settings.waterfallFlipbook);
  const int envFb = Waterfalls::flipbookEnvOverride();
  if(envFb>=0)
    settings.waterfallFlipbook = envFb!=0;
  Log::i("render: waterfallFlipbook = ", settings.waterfallFlipbook ? "on" : "off",
         envFb>=0 ? " by JIVAT_WATERFALL_FLIPBOOK" : " by [INTERNAL] waterfallFlipbook");
  }

void Renderer::setupRiverFlowSettings() {
  settings.riverFlowEnabled = true;
  const auto iniRiver = ::Settings::getS("INTERNAL", "riverFlow");
  if(!iniRiver.empty())
    RiverFlow::parseSwitch(iniRiver, settings.riverFlowEnabled);
  const int envRiver = RiverFlow::envOverride();
  if(envRiver>=0)
    settings.riverFlowEnabled = envRiver!=0;
  Log::i("render: river flow = ", settings.riverFlowEnabled ? "on" : "off",
         envRiver>=0 ? " by JIVAT_RIVER_FLOW" : " by [INTERNAL] riverFlow");
  }

void Renderer::prepareRivers(Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview, uint64_t tickCount) {
  auto& rivers = wview.rivers();
  if(!rivers.simActive() || shaders.riverSim.isEmpty()) {
    riverRes.lastSimTick = tickCount;
    return;
    }

  const auto& fp = rivers.flowParams();
  const auto& sp = rivers.simParams();
  const bool  forceReset = sp.pendingReset || riverRes.lastSimTick == 0u ||
                           tickCount < riverRes.lastSimTick || (tickCount - riverRes.lastSimTick) > 2500u;
  const float dtTotal    = forceReset ? RiverFlow::SimMaxSubstepSec
                                      : std::clamp(float(tickCount - riverRes.lastSimTick) * 0.001f, 0.f, 0.024f);
  riverRes.lastSimTick   = tickCount;

  if(dtTotal <= 1e-5f && !forceReset && sp.pendingShiftX == 0 && sp.pendingShiftZ == 0)
    return;

  const uint32_t substeps = forceReset ? 1u
                                       : std::clamp(uint32_t(std::ceil(dtTotal / RiverFlow::SimMaxSubstepSec)), 1u, 3u);
  const float    dtSub    = forceReset ? RiverFlow::SimMaxSubstepSec : (dtTotal / float(substeps));
  const float    timeSec  = float(tickCount % 3600000u) * 0.001f;
  const auto     clampLin = Sampler::bilinear(ClampMode::ClampToEdge);

  const auto& solver = wview.waterSolver();
  cmd.setDebugMarker("RiverSim");
  cmd.setFramebuffer({});
  for(uint32_t step = 0; step < substeps; ++step) {
    RiverFlow::SimPush push;
    push.dt            = dtSub;
    push.timeSec       = timeSec + float(step) * dtSub;
    push.simOriginX    = sp.originX;
    push.simOriginZ    = sp.originZ;
    push.shiftX        = (step == 0u) ? sp.pendingShiftX : 0;
    push.shiftZ        = (step == 0u) ? sp.pendingShiftZ : 0;
    push.flowOriginX   = fp.originX;
    push.flowOriginZ   = fp.originZ;
    push.flowInvExtent = fp.invExtent;
    push.actorCount    = sp.actorCount;
    push.reset         = (step == 0u && forceReset) ? 1u : 0u;
    push.hasFlow       = rivers.flowActive() ? 1u : 0u;
    if(solver.active()) {
      push.surface[0] = solver.shownX();
      push.surface[1] = solver.shownZ();
      push.surface[2] = WaterSolver::ShownCm;
      push.surface[3] = 1.f;
      }

    cmd.setBinding(0, rivers.simReadImage(), clampLin);
    cmd.setBinding(1, rivers.simWriteImage());
    cmd.setBinding(2, rivers.flowActive() ? rivers.flowTexture() : Resources::fallbackBlack(), clampLin);
    cmd.setBinding(3, rivers.actorBuffer());
    if(solver.active()) {
      cmd.setBinding(4, solver.surface(), Sampler::nearest());
      cmd.setBinding(5, solver.flow(),    Sampler::nearest());
      } else {
      cmd.setBinding(4, Resources::fallbackBlack(), Sampler::nearest());
      cmd.setBinding(5, Resources::fallbackBlack(), Sampler::nearest());
      }
    cmd.setPushData(&push, sizeof(push));
    cmd.setPipeline(shaders.riverSim);
    cmd.dispatchThreads(RiverFlow::SimGridSize, RiverFlow::SimGridSize);

    rivers.flipSimBuffer();
    if(step == 0u)
      rivers.consumeSimStepFlags();
    }

  wview.sceneGlobals().riverSimTex = &rivers.simReadImage();
  }

void Renderer::drawWaterSolver(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview) {
  const auto& solver = wview.waterSolver();
  if(!solver.active())
    return;
  const auto& scene = wview.sceneGlobals();
  struct Push {
    int32_t  originX, originZ;
    uint32_t mode;
    float    time;
    } push = {solver.originX(), solver.originZ(), uint32_t(benchWaterSolver-1), float(scene.tickCount%3600000u)*0.001f};
  const auto nearest = Sampler::nearest();
  cmd.setDebugMarker("WaterSolver-view");
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, solver.depth(),    nearest);
  cmd.setBinding(2, solver.velocity(), nearest);
  cmd.setBinding(3, solver.bed(),      nearest);
  cmd.setBinding(4, solver.rest(),     nearest);
  cmd.setPushData(push);
  cmd.setPipeline(shaders.waterSolverView);
  cmd.draw(nullptr, 0, size_t(WaterSolver::GridSize-1)*size_t(WaterSolver::GridSize-1)*6u);
  }

void Renderer::prepareWaterfalls(Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview, uint64_t tickCount) {
  auto& scene = wview.sceneGlobals();
  const auto& stream=wview.streams();
  if(stream.indirect()) {
    const auto& batch=stream.visual();
    cmd.setFramebuffer({});
    cmd.setDebugMarker("Waterfall expand");
    cmd.setBinding(0,batch.input);
    cmd.setBinding(1,stream.profiles());
    cmd.setBinding(2,*stream.waves());
    cmd.setBinding(3,batch.scratch);
    cmd.setBinding(4,batch.scan);
    cmd.setBinding(7,scene.uboGlobal[SceneGlobals::V_Main]);
    cmd.setPushData(batch.push);
    cmd.setPipeline(shaders.waterfallExpand);
    cmd.dispatch(batch.push.groups);
    cmd.setDebugMarker("Waterfall prefix");
    cmd.setBinding(5,batch.commands);
    cmd.setPipeline(shaders.waterfallPrefix);
    cmd.dispatch(1);
    cmd.setDebugMarker("Waterfall scatter");
    cmd.setBinding(6,stream.buffer());
    cmd.setPipeline(shaders.waterfallScatter);
    cmd.dispatch(batch.push.groups);
    }
  // One-shot GPU generation of tileable 1024x1024 curl-fluid & lacy spider-web foam maps (<1 ms, 0 bytes in git).
  if(!wfRes.texReady && !shaders.waterfallTexGen.isEmpty()) {
    wfRes.texReady = true;
    auto& device = Resources::device();
    wfRes.fluidTex = device.image2d(TextureFormat::RGBA8, 1024, 1024);
    wfRes.foamTex  = device.image2d(TextureFormat::RGBA8, 1024, 1024);

    cmd.setDebugMarker("Waterfall-tex-gen");
    cmd.setFramebuffer({});
    uint32_t mode = 0u;
    cmd.setBinding(0, wfRes.fluidTex);
    cmd.setPushData(&mode, sizeof(mode));
    cmd.setPipeline(shaders.waterfallTexGen);
    cmd.dispatchThreads(1024, 1024);

    mode = 1u;
    cmd.setBinding(0, wfRes.foamTex);
    cmd.setPushData(&mode, sizeof(mode));
    cmd.setPipeline(shaders.waterfallTexGen);
    cmd.dispatchThreads(1024, 1024);
    }

  if(!wfRes.flipbookLoaded) {
    wfRes.flipbookLoaded = true;
    wfRes.surgePos = Resources::loadOptionalLinearTexture("own-waterfall/wf_surge_pos.dds");
    wfRes.surgeNeg = Resources::loadOptionalLinearTexture("own-waterfall/wf_surge_neg.dds");
    wfRes.surgeMv  = Resources::loadOptionalLinearTexture("own-waterfall/wf_surge_mv.dds");
    wfRes.boilPos  = Resources::loadOptionalLinearTexture("own-waterfall/wf_boil_pos.dds");
    wfRes.boilNeg  = Resources::loadOptionalLinearTexture("own-waterfall/wf_boil_neg.dds");
    wfRes.boilMv   = Resources::loadOptionalLinearTexture("own-waterfall/wf_boil_mv.dds");
    wfRes.flipbookReady = (wfRes.surgePos!=nullptr && wfRes.surgeNeg!=nullptr && wfRes.surgeMv!=nullptr &&
                           wfRes.boilPos!=nullptr  && wfRes.boilNeg!=nullptr  && wfRes.boilMv!=nullptr);
    Log::i("render: waterfall 6-way FLIP atlases = ",
           wfRes.flipbookReady ? "loaded (own-waterfall/wf_{surge,boil}_{pos,neg,mv}.dds)"
                               : "absent (procedural v3.1 fallback)");
    }

  if(wfRes.texReady) {
    scene.waterfallFluid = &wfRes.fluidTex;
    scene.waterfallFoam  = &wfRes.foamTex;
    }

  auto& wf = wview.waterfalls();
  if(!wf.hasSim() || shaders.waterfallSim.isEmpty()) {
    wfRes.lastSimTick = tickCount;
    return;
    }

  const bool flipbookActive = wfRes.flipbookReady &&
                              Waterfalls::resolveFlipbookEnabled(settings.waterfallFlipbook, benchWaterfallFlipbook);
  const bool modeFlipped    = (flipbookActive != wfRes.lastFlipbookActive);
  wfRes.lastFlipbookActive  = flipbookActive;
  const uint32_t simCount   = flipbookActive ? WaterfallSystem::FlipbookParticles : wf.particleCount();

  const bool  forceReset = wf.consumeSimReset() || modeFlipped || wfRes.lastSimTick == 0 ||
                           tickCount < wfRes.lastSimTick || (tickCount - wfRes.lastSimTick) > 2500u;
  const float dtSec      = forceReset ? 0.f : std::clamp(float(tickCount - wfRes.lastSimTick) * 0.001f, 0.f, 0.04f);
  wfRes.lastSimTick      = tickCount;
  ++wfRes.frameIdx;

  Waterfalls::SimPush push;
  push.dt            = dtSec;
  push.timeSec       = float(tickCount % 3600000u) * 0.001f;
  push.emitterCount  = wf.emitterCount();
  push.particleCount = simCount;
  push.reset         = forceReset ? 1u : 0u;
  push.frameIndex    = wfRes.frameIdx;

  const bool useRt = Shaders::options().doRayQuery && !scene.rtScene.tlas.isEmpty() && !shaders.waterfallSimRt.isEmpty();
  cmd.setDebugMarker("WaterfallSim");
  cmd.setFramebuffer({});
  cmd.setBinding(0, wf.emitterBuffer());
  cmd.setBinding(1, wf.particleBuffer());
  if(useRt) {
    cmd.setBinding(2, scene.rtScene.tlas);
    cmd.setPushData(&push, sizeof(push));
    cmd.setPipeline(shaders.waterfallSimRt);
    } else {
    cmd.setPushData(&push, sizeof(push));
    cmd.setPipeline(shaders.waterfallSim);
    }
  cmd.dispatchThreads(simCount);
  }

void Renderer::drawWaterfallMist(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview) {
  const auto& wf = wview.waterfalls();
  const auto& streams = wview.streams();
  const bool indirect = streams.indirect();
  const bool hasStreams = indirect || streams.count()!=0 || !streams.skins().empty();
  if((!wf.hasSim() && !hasStreams) || shaders.waterfallParticles.isEmpty() || !wfRes.texReady)
    return;
  const auto& scene = wview.sceneGlobals();
  if(scene.sceneDepth==nullptr || scene.fogLut==nullptr || scene.fogLutMs==nullptr ||
     scene.shadowMap[0]==nullptr || scene.shadowMap[1]==nullptr)
    return;

  const bool flipbookActive = wfRes.flipbookReady &&
                              Waterfalls::resolveFlipbookEnabled(settings.waterfallFlipbook, benchWaterfallFlipbook);
  const uint32_t drawCount  = flipbookActive ? WaterfallSystem::FlipbookParticles : wf.particleCount();
  Waterfalls::FlipbookPush fpush;
  fpush.enabled = flipbookActive ? 1u : 0u;
  fpush.mvScale = 24.f / 256.f;
  fpush.cols    = 8u;
  fpush.rows    = 8u;

  const auto& fb = Resources::fallbackBlack();
  const auto  clampLin = Sampler::bilinear(ClampMode::ClampToEdge);

  cmd.setDebugMarker("WaterfallMist");
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(2, *scene.sceneDepth,  Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(3, *scene.shadowMap[0], Resources::shadowSampler());
  cmd.setBinding(4, *scene.shadowMap[1], Resources::shadowSampler());
  DrawCommands::bindSunVsm(cmd, scene, 5, 6);
  cmd.setBinding(7, *scene.fogLut,      clampLin);
  cmd.setBinding(8, *scene.fogLutMs,    clampLin);
  cmd.setBinding(9, wfRes.fluidTex,     Sampler::bilinear());
  cmd.setBinding(10, wfRes.foamTex,     Sampler::bilinear());
  cmd.setBinding(11, wfRes.surgePos ? *wfRes.surgePos : fb, clampLin);
  cmd.setBinding(12, wfRes.surgeNeg ? *wfRes.surgeNeg : fb, clampLin);
  cmd.setBinding(13, wfRes.surgeMv  ? *wfRes.surgeMv  : fb, clampLin);
  cmd.setBinding(14, wfRes.boilPos  ? *wfRes.boilPos  : fb, clampLin);
  cmd.setBinding(15, wfRes.boilNeg  ? *wfRes.boilNeg  : fb, clampLin);
  cmd.setBinding(16, wfRes.boilMv   ? *wfRes.boilMv   : fb, clampLin);
  if(wf.hasSim()) {
    cmd.setBinding(1, wf.particleBuffer());
    cmd.setPushData(&fpush, sizeof(fpush));
    cmd.setPipeline(shaders.waterfallParticles);
    cmd.draw(nullptr, 0, 6, 0, drawCount);
    }
  if(!hasStreams || scene.sceneColor==nullptr)
    return;

  const auto rect = streams.screenBounds(scene.viewProject());
  if(rect.x>=rect.z || rect.y>=rect.w)
    return;
  const auto sz = sceneLinear.size();
  auto pixel = [](float v,int extent) { return int(std::clamp(v*.5f+.5f,0.f,1.f)*float(extent)); };
  const int left = std::max(0,pixel(rect.x,sz.w)-1);
  const int top  = std::max(0,pixel(rect.y,sz.h)-1);
  const int right = std::min(int(sz.w),pixel(rect.z,sz.w)+2);
  const int bottom = std::min(int(sz.h),pixel(rect.w,sz.h)+2);

  // Refracting water shares illumination across 3x3 pixels, mist across
  // 5x5. Non-refracting fine particles use the scene targets directly.
  const Size sharp((sz.w+2)/3,(sz.h+2)/3);
  auto radiance = transientPool.acquire(TextureFormat::RGBA16F,sharp,"waterfall.radiance");
  auto optics   = transientPool.acquire(TextureFormat::RGBA16F,sharp,"waterfall.optics");
  cmd.setDebugMarker("Waterfall spray");
  fpush.enabled = 2u;
  fpush.cols = 0;
  if(indirect || streams.count()!=0)
    cmd.setBinding(1, streams.buffer());
  cmd.setBinding(17, gbufDiffuse, Sampler::nearest());
  cmd.setBinding(27, *streams.waves());
  // Streams reuse the flipbook slots for diffuse and directional sky light.
  cmd.setBinding(11, sky.irradianceLut, Sampler::nearest());
  cmd.setBinding(12, sky.viewLut, sky.sampler);
  const auto soft = streams.diffuseCount();
  const Size low = (indirect || soft) ? Size((sz.w+4)/5,(sz.h+4)/5) : Size(1,1);
  auto mist = transientPool.acquire(TextureFormat::RGBA16F,low,"waterfall.mistLight");
  auto bend = transientPool.acquire(TextureFormat::RGBA16F,low,"waterfall.mistOptics");
  cmd.setFramebuffer({{mist.attachment(),Vec4(),Preserve},{bend.attachment(),Vec4(),Preserve}});
  if(indirect || soft) {
    cmd.setScissor(left/5,top/5,(right+4)/5-left/5,(bottom+4)/5-top/5);
    fpush.mvScale=5.f;
    cmd.setPushData(&fpush,sizeof(fpush));
    cmd.setPipeline(shaders.waterfallAccum);
    if(indirect)
      cmd.drawIndirect(streams.visual().commands,0);
    else
      cmd.draw(nullptr,0,6,0,soft);
    }
  cmd.setDebugMarker("Waterfall streams");
  cmd.setFramebuffer({{radiance.attachment(),Vec4(),Preserve},{optics.attachment(),Vec4(),Preserve}});
  cmd.setScissor(left/3,top/3,(right+2)/3-left/3,(bottom+2)/3-top/3);
  const auto fine = streams.detailCount();
  const auto middle = streams.count()-soft-fine;
  if(indirect || middle>0) {
    fpush.mvScale=3.f;
    cmd.setPushData(&fpush,sizeof(fpush));
    cmd.setPipeline(shaders.waterfallAccum);
    if(indirect)
      cmd.drawIndirect(streams.visual().commands,16);
    else
      cmd.draw(nullptr,0,6,soft,middle);
    }
  if(!streams.skins().empty()) {
    cmd.setDebugMarker("Waterfall skin");
    cmd.setPipeline(shaders.waterfallSurface);
    for(const auto& skin:streams.skins()) {
      cmd.setBinding(1,skin.lanes);
      for(const auto& frame:skin.frames) {
        if(!frame.geometry)
          continue;
        const auto bounds=frame.geometry->screenBounds(scene.viewProject());
        if(bounds.x>=bounds.z || bounds.y>=bounds.w)
          continue;
        // The surface uses the flipbook scale slot for its frame weight.
        fpush.mvScale=frame.weight;
        cmd.setPushData(&fpush,sizeof(fpush));
        const auto& g=*frame.geometry;
        cmd.draw(g.vertices,g.indices,0,g.count);
        }
      }
    }

  cmd.setDebugMarker("Waterfall transition");
  cmd.setFramebuffer({{sceneLinear,Preserve,Preserve},{taa.reactive,Preserve,Preserve}});
  // Keep the foam and the spray under the sheet and mist. Blend into
  // the existing scene without a full-resolution pair of optical targets.
  cmd.setDebugMarker("Waterfall detail");
  if(indirect || fine>0) {
    cmd.setScissor(left,top,right-left,bottom-top);
    cmd.setBinding(1,streams.buffer());
    fpush.mvScale=1.f;
    cmd.setPushData(&fpush,sizeof(fpush));
    cmd.setPipeline(shaders.waterfallDetail);
    if(indirect)
      cmd.drawIndirect(streams.visual().commands,32);
    else
      cmd.draw(nullptr,0,6,soft+middle,fine);
    }
  cmd.setDebugMarker("Waterfall resolve");
  cmd.setViewport(left,top,right-left,bottom-top);
  const bool tiles=indirect && !shaders.waterfallResolveTiles.isEmpty();
  cmd.setPipeline(tiles ? shaders.waterfallResolveTiles : shaders.waterfallResolve);
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, radiance.attachment(), clampLin);
  cmd.setBinding(2, optics.attachment(), clampLin);
  cmd.setBinding(3, *scene.sceneColor, clampLin);
  cmd.setBinding(4, *scene.sceneDepth, Sampler::nearest());
  cmd.setBinding(5, mist.attachment(), clampLin);
  cmd.setBinding(6, bend.attachment(), clampLin);
  if(tiles) {
    // One 8x8 workgroup tests the full filter footprint of a 32x32 tile.
    cmd.dispatchMeshThreads(Size((sz.w+3)/4,(sz.h+3)/4));
    } else {
    cmd.draw(nullptr,0,3);
    }
  cmd.setDebugMarker("Waterfall finish");
  cmd.setViewport(0,0,sz.w,sz.h);
  }

void Renderer::drawSkinSss(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview) {
  const Size sz = sceneLinear.size();
  if(sz.w<=0 || sz.h<=0 || sss.strength<=0.001f)
    return;

  auto tmp = transientPool.acquire(hdrColorFormat(), sz, "sss.temp");
  const auto& ubo = wview.sceneGlobals().uboGlobal[SceneGlobals::V_Main];
  const float projY = wview.sceneGlobals().verticalProjection();

  // Pass 0 (Horizontal): demodulate skin albedo & blur irradiance horizontally into transient temp (non-skin copies in 1 fetch).
  const auto pH = SkinSss::makePush(0u, uint32_t(sz.w), uint32_t(sz.h), projY, sss.widthCm, sss.strength);
  cmd.setDebugMarker("SkinSSS-H");
  cmd.setFramebuffer({{tmp.attachment(), Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, ubo);
  cmd.setBinding(1, sceneLinear,         Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(2, activeGbufDiffuse(), Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(3, activeGbufNormal(),  Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(4, zbuffer,             Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPushData(pH);
  cmd.setPipeline(shaders.sssBlur);
  cmd.draw(nullptr, 0, 3);

  // Pass 1 (Vertical): blur demodulated irradiance vertically & remodulate crisp native-res albedo back into sceneLinear.
  const auto pV = SkinSss::makePush(1u, uint32_t(sz.w), uint32_t(sz.h), projY, sss.widthCm, sss.strength);
  cmd.setDebugMarker("SkinSSS-V");
  cmd.setFramebuffer({{sceneLinear, Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, ubo);
  cmd.setBinding(1, tmp.attachment(),    Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(2, activeGbufDiffuse(), Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(3, activeGbufNormal(),  Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(4, zbuffer,             Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPushData(pV);
  cmd.setPipeline(shaders.sssBlur);
  cmd.draw(nullptr, 0, 3);
  }

void Renderer::drawHairOit(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview, uint8_t fId) {
  const Size sz = sceneLinear.size();
  if(sz.w <= 0 || sz.h <= 0 || !wview.hasOitHair())
    return;

  auto  accum     = transientPool.acquire(TextureFormat::RGBA16F, sz, "hairOit.accum");
  auto  tau       = transientPool.acquire(TextureFormat::RG16F,   sz, "hairOit.tau");
  auto& hairDepth = usesZBuffer(hairOit.depth, zBufferFormat, uint32_t(sz.w), uint32_t(sz.h));

  // Pass 0a: Front hair-core depth prepass so Pass 0b weights strands by distance behind the frontmost visible hair.
  cmd.setDebugMarker("HairOIT-Depth");
  cmd.setFramebuffer({}, {hairDepth, 1.f, Tempest::Preserve});
  wview.drawHairOitDepth(cmd, fId);

  // Pass 0b: Forward Log-Transmittance WBOIT accumulation (hardware depth test vs head/world, zero discard stipple).
  cmd.setDebugMarker("HairOIT-Accum");
  cmd.setFramebuffer({{accum.attachment(), Vec4(0.f), Tempest::Preserve}, {tau.attachment(), Vec4(0.f), Tempest::Preserve}},
                     {zbuffer, Tempest::Readonly});
  wview.drawHairOit(cmd, fId, sky.irradianceLut, sky.viewLut, sky.sampler, hairDepth);

  // Pass 1: Fullscreen premultiplied composite (exact T = exp(-sum(tau)) = prod(1 - alpha_i)) over sceneLinear,
  // plus velocity-gated TAA reactive mask so moving/swinging OIT hair never smears into stale background history.
  cmd.setDebugMarker("HairOIT-Resolve");
  if(EncodeBatchOpt::isBatchEnabled()) {
    cmd.setFramebuffer({{sceneLinear, Tempest::Preserve, Tempest::Preserve},
                        {taa.reactive, Tempest::Vec4(), Tempest::Preserve}});
    } else {
    cmd.setFramebuffer({{sceneLinear, Tempest::Preserve, Tempest::Preserve},
                        {taa.reactive, Tempest::Preserve, Tempest::Preserve}});
    }
  HairRenderer::drawOitResolve(cmd, accum.attachment(), tau.attachment());
  }

void Renderer::drawDof(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview,
                       const Tempest::Texture2d& srcHdr, float rcasSharpness) {
  const Size fullSz = srcHdr.size();
  const Size halfSz = Size(std::max(fullSz.w/2, 1), std::max(fullSz.h/2, 1));
  if(fullSz.w<=0 || fullSz.h<=0)
    return;

  auto halfColor = transientPool.acquire(TextureFormat::RGBA16F, halfSz, "dof.halfColor");
  auto halfCoc   = transientPool.acquire(TextureFormat::RG16F,   halfSz, "dof.halfCoc");

  const auto& ubo = wview.sceneGlobals().uboGlobal[SceneGlobals::V_Main];
  const auto  p   = Dof::makeParams(dof.focusDistCm, uint32_t(fullSz.h), dof.blend, rcasSharpness, dof.strength);

  // Pass 1: half-res 2x2 CoC & far-weighted HDR prefilter (blocks in-focus head bleed into backdrop).
  cmd.setDebugMarker("DoF-prefilter");
  cmd.setFramebuffer({{halfColor.attachment(), Tempest::Discard, Tempest::Preserve},
                      {halfCoc.attachment(),   Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, ubo);
  cmd.setBinding(1, srcHdr,  Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(2, zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPushData(p);
  cmd.setPipeline(shaders.dofPrefilter);
  cmd.draw(nullptr, 0, 3);

  // Pass 2: separable near-CoC dilation (allows out-of-focus foreground shoulders to feather over sharp focus).
  struct DilatePush {
    int32_t dx = 0, dy = 0, radius = 3, pad0 = 0;
    } dp;
  dp.radius = std::clamp(int32_t(std::ceil(p.maxNearPx * 0.5f)), 1, 6);

  auto dilA = transientPool.acquire(TextureFormat::RG16F, halfSz, "dof.dilA");
  cmd.setDebugMarker("DoF-dilate-H");
  dp.dx = 1; dp.dy = 0;
  cmd.setFramebuffer({{dilA.attachment(), Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, halfCoc.attachment(), Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPushData(dp);
  cmd.setPipeline(shaders.dofDilate);
  cmd.draw(nullptr, 0, 3);

  auto dilB = transientPool.acquire(TextureFormat::RG16F, halfSz, "dof.dilB");
  cmd.setDebugMarker("DoF-dilate-V");
  dp.dx = 0; dp.dy = 1;
  cmd.setFramebuffer({{dilB.attachment(), Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, dilA.attachment(), Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPushData(dp);
  cmd.setPipeline(shaders.dofDilate);
  cmd.draw(nullptr, 0, 3);
  dilA.release();

  // Pass 3: 37-tap 3-ring concentric bokeh gather (far & near separated).
  auto farRaw  = transientPool.acquire(TextureFormat::RGBA16F, halfSz, "dof.farRaw");
  auto nearRaw = transientPool.acquire(TextureFormat::RGBA16F, halfSz, "dof.nearRaw");
  cmd.setDebugMarker("DoF-bokeh");
  cmd.setFramebuffer({{farRaw.attachment(),  Tempest::Discard, Tempest::Preserve},
                      {nearRaw.attachment(), Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, halfColor.attachment(), Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setBinding(1, halfCoc.attachment(),   Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setBinding(2, dilB.attachment(),      Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setPushData(p);
  cmd.setPipeline(shaders.dofBokeh);
  cmd.draw(nullptr, 0, 3);
  // halfColor, halfCoc, dilB are no longer needed: release immediately so farFill aliases halfColor.
  halfColor.release();
  halfCoc.release();
  dilB.release();

  // Pass 4: 3x3 tent flood-fill smoothing (eliminates any ring stepping on bright HDR bokeh highlights).
  auto farFill  = transientPool.acquire(TextureFormat::RGBA16F, halfSz, "dof.farFill");
  auto nearFill = transientPool.acquire(TextureFormat::RGBA16F, halfSz, "dof.nearFill");
  cmd.setDebugMarker("DoF-fill");
  cmd.setFramebuffer({{farFill.attachment(),  Tempest::Discard, Tempest::Preserve},
                      {nearFill.attachment(), Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, farRaw.attachment(),  Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setBinding(1, nearRaw.attachment(), Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setPipeline(shaders.dofFill);
  cmd.draw(nullptr, 0, 3);
  farRaw.release();
  nearRaw.release();

  // Pass 5: full-res depth-exact composite with RCAS restricted strictly to the sharp in-focus region.
  dof.output = transientPool.acquire(hdrColorFormat(), fullSz, "dof.output");
  cmd.setDebugMarker("DoF-composite");
  cmd.setFramebuffer({{dof.output.attachment(), Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, ubo);
  cmd.setBinding(1, srcHdr,                Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(2, zbuffer,               Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(3, farFill.attachment(),  Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setBinding(4, nearFill.attachment(), Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setPushData(p);
  cmd.setPipeline(shaders.dofComposite);
  cmd.draw(nullptr, 0, 3);
  }

void Renderer::drawMotionBlur(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview,
                              const Tempest::Texture2d& srcHdr, float rcasSharpness) {
  const Size fullSz = srcHdr.size();
  const Size velSz  = zbuffer.size();
  if(fullSz.w<=0 || fullSz.h<=0 || velSz.w<=0 || velSz.h<=0)
    return;

  const auto     velFmt  = Resources::device().properties().hasAttachFormat(TextureFormat::RG16F)
                               ? TextureFormat::RG16F
                               : TextureFormat::RGBA16F;
  const uint32_t tilePx  = MotionBlur::tileSizePx(uint32_t(velSz.h), uint32_t(fullSz.h));
  const auto     grid    = MotionBlur::tileGridSize(uint32_t(velSz.w), uint32_t(velSz.h), tilePx);
  const float    maxRad  = MotionBlur::maxRadiusPx(uint32_t(fullSz.h));

  auto velTex = transientPool.acquire(velFmt, velSz, "motionBlur.velocity");

  // Pass 1: combined camera + per-object velocity (half-blur vector in output pixels, clamped to maxRad).
  {
    MotionBlur::VelocityPush vp;
    vp.reproject        = motionBlur.reproject;
    vp.outW             = float(fullSz.w);
    vp.outH             = float(fullSz.h);
    vp.halfShutterScale = motionBlur.halfShutterScale;
    vp.maxRadiusPx      = maxRad;
    vp.cameraWeight     = motionBlur.cameraWeight;
    cmd.setDebugMarker("MotionBlur-velocity");
    cmd.setFramebuffer({{velTex.attachment(), Tempest::Discard, Tempest::Preserve}});
    cmd.setBinding(0, zbuffer,    Sampler::nearest(ClampMode::ClampToEdge));
    cmd.setBinding(1, gbufMotion, Sampler::nearest(ClampMode::ClampToEdge));
    cmd.setPushData(vp);
    cmd.setPipeline(shaders.motionBlurVelocity);
    cmd.draw(nullptr, 0, 3);
  }

  // Pass 2a & 2b: separable 1D Tile-Max (H -> V) for exact 2D dominant velocity per tile.
  auto tileMax = transientPool.acquire(velFmt, grid.w, grid.h, "motionBlur.tileMax");
  {
    auto tileH = transientPool.acquire(velFmt, grid.w, uint32_t(velSz.h), "motionBlur.tileMaxH");
    MotionBlur::TileMaxPush tp;
    tp.dirX   = 1;
    tp.dirY   = 0;
    tp.tilePx = int32_t(tilePx);
    cmd.setDebugMarker("MotionBlur-tileMaxH");
    cmd.setFramebuffer({{tileH.attachment(), Tempest::Discard, Tempest::Preserve}});
    cmd.setBinding(0, velTex.attachment(), Sampler::nearest(ClampMode::ClampToEdge));
    cmd.setPushData(tp);
    cmd.setPipeline(shaders.motionBlurTileMax);
    cmd.draw(nullptr, 0, 3);

    tp.dirX = 0;
    tp.dirY = 1;
    cmd.setDebugMarker("MotionBlur-tileMaxV");
    cmd.setFramebuffer({{tileMax.attachment(), Tempest::Discard, Tempest::Preserve}});
    cmd.setBinding(0, tileH.attachment(), Sampler::nearest(ClampMode::ClampToEdge));
    cmd.setPushData(tp);
    cmd.setPipeline(shaders.motionBlurTileMax);
    cmd.draw(nullptr, 0, 3);
  }

  // Pass 3: 3x3 Neighbor-Max so fast foreground motion spills cleanly across tile boundaries.
  auto neighMax = transientPool.acquire(velFmt, grid.w, grid.h, "motionBlur.neighborMax");
  {
    cmd.setDebugMarker("MotionBlur-neighborMax");
    cmd.setFramebuffer({{neighMax.attachment(), Tempest::Discard, Tempest::Preserve}});
    cmd.setBinding(0, tileMax.attachment(), Sampler::nearest(ClampMode::ClampToEdge));
    cmd.setPipeline(shaders.motionBlurNeighborMax);
    cmd.draw(nullptr, 0, 3);
    tileMax.release();
  }

  // Pass 4: depth-aware dual-axis reconstruction gather in HDR linear space (with still-pixel RCAS).
  motionBlur.output = transientPool.acquire(TextureFormat::RGBA16F, fullSz, "motionBlur.output");
  {
    MotionBlur::GatherPush gp;
    gp.invOutW       = 1.f / float(fullSz.w);
    gp.invOutH       = 1.f / float(fullSz.h);
    gp.rcasSharpness = std::max(rcasSharpness, 0.f);
    gp.maxRadiusPx   = maxRad;
    gp.tilePx        = int32_t(tilePx);
    cmd.setDebugMarker("MotionBlur-gather");
    cmd.setFramebuffer({{motionBlur.output.attachment(), Tempest::Discard, Tempest::Preserve}});
    cmd.setBinding(0, wview.sceneGlobals().uboGlobal[SceneGlobals::V_Main]);
    cmd.setBinding(1, srcHdr,                Sampler::bilinear(ClampMode::ClampToEdge));
    cmd.setBinding(2, velTex.attachment(),   Sampler::nearest (ClampMode::ClampToEdge));
    cmd.setBinding(3, neighMax.attachment(), Sampler::nearest (ClampMode::ClampToEdge));
    cmd.setBinding(4, zbuffer,               Sampler::nearest (ClampMode::ClampToEdge));
    cmd.setPushData(gp);
    cmd.setPipeline(shaders.motionBlurGather);
    cmd.draw(nullptr, 0, 3);
  }
  }

void Renderer::drawBloom(Encoder<CommandBuffer>& cmd, bool fused) {
  bloomOutput.release();
  if(!settings.bloomEnabled)
    return;

  const Texture2d& src0 =
      motionBlur.activeThisFrame ? textureCast<const Texture2d&>(motionBlur.output.attachment())
    : (dof.activeThisFrame       ? textureCast<const Texture2d&>(dof.output.attachment())
    : ((temporal.active && !temporal.taau) ? textureCast<const Texture2d&>(temporal.output)
    : (fused                     ? textureCast<const Texture2d&>(taa.history[taa.cur^1])
                                 : textureCast<const Texture2d&>(sceneLinear))));
  const uint32_t bw = uint32_t(src0.w());
  const uint32_t bh = uint32_t(src0.h());
  if(bw==0u || bh==0u)
    return;

  static constexpr const char* kBloomTags[BloomLevels] = {
    "bloom.mip0", "bloom.mip1", "bloom.mip2", "bloom.mip3", "bloom.mip4", "bloom.mip5"
    };
  const TextureFormat hdrFmt = hdrColorFormat();
  std::array<RenderGraph::TransientPool::ScopedAttachment, BloomLevels> chain;
  for(size_t i=0; i<BloomLevels; ++i)
    chain[i] = transientPool.acquire(hdrFmt, std::max(bw>>(i+1), 1u), std::max(bh>>(i+1), 1u), kBloomTags[i]);

  cmd.setDebugMarker("Bloom");
  // down: the scene to half resolution (Karis-weighted), then each level to the next
  for(size_t i=0; i<BloomLevels; ++i) {
    cmd.setFramebuffer({{chain[i].attachment(), Tempest::Discard, Tempest::Preserve}});
    cmd.setBinding(0, i==0 ? src0 : textureCast<const Texture2d&>(chain[i-1].attachment()),
                   Sampler::bilinear(ClampMode::ClampToEdge));
    if(i==0) {
      // the glare (bloom_down.frag): thresholds in the white of the frame as the tone mapping shows it
      struct Glare {
        float from     = 0;
        float invRange = 0;
        float boost    = 0;
        } glare;
      const float mul = std::max(eye.mul(), 1e-3f);
      glare.from      = settings.bloomGlareFrom/mul;
      glare.invRange  = mul/std::max(settings.bloomGlareTo-settings.bloomGlareFrom, 1e-3f);
      glare.boost     = settings.bloomGlare;
      cmd.setPushData(glare);
      }
    cmd.setPipeline(i==0 ? shaders.bloomDownKaris : shaders.bloomDown);
    cmd.draw(nullptr, 0, 3);
    }
  // up: each level adds its tent-filtered smaller one, so the half level ends up with all of them
  for(size_t i=BloomLevels-1; i>0; --i) {
    cmd.setFramebuffer({{chain[i-1].attachment(), Tempest::Preserve, Tempest::Preserve}});
    cmd.setBinding(0, chain[i].attachment(), Sampler::bilinear(ClampMode::ClampToEdge));
    cmd.setPipeline(shaders.bloomUp);
    cmd.draw(nullptr, 0, 3);
    }
  bloomOutput = std::move(chain[0]);
  if(temporal.active || fused)
    return; // tonemapping or deferred bloomMix consumes bloomOutput; levels 1..5 release on return
  auto& bloomTarget = motionBlur.activeThisFrame ? motionBlur.output.attachment()
                                                 : (dof.activeThisFrame ? dof.output.attachment() : sceneLinear);
  drawBloomMix(cmd, bloomTarget);
  bloomOutput.release();
  }

void Renderer::drawBloomMix(Encoder<CommandBuffer>& cmd, Attachment& target) {
  if(!bloomOutput.valid())
    return;
  struct Push {
    float strength = 0.05f;  // the share of the scene's light a lens scatters into the glow
    float levels   = float(BloomLevels);
    } push;
  cmd.setFramebuffer({{target, Tempest::Preserve, Tempest::Preserve}});
  cmd.setBinding(0, bloomOutput.attachment(), Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setPushData(push);
  cmd.setPipeline(shaders.bloomMix);
  cmd.draw(nullptr, 0, 3);
  }

Tonemap::VideoSettings Renderer::tonemapSettings(Tempest::Size targetSize) const {
  Tonemap::VideoSettings p;
  p.brightness = (settings.zVidBrightness - 0.5f)*0.1f;
  p.contrast   = std::max(1.5f - settings.zVidContrast, 0.01f);
  p.gamma      = (1.f/2.2f)/std::max(2.0f*settings.zVidGamma, 0.01f);
  p.mulExposure = eye.mul(); // 1 without GI (renderer_eye.cpp)

  const auto mode = (benchTonemapMode>=0 && benchTonemapMode<=int32_t(Tonemap::Mode::PbrNeutral))
                        ? Tonemap::Mode(benchTonemapMode)
                        : settings.tonemapMode;
  const auto look = settings.agxLookCustom ? settings.agxLook : Tonemap::defaultLook(mode);
  p.tonemapMode     = uint32_t(mode);
  p.agxExposure     = look.exposure;
  p.agxPower        = look.power;
  p.agxSaturation   = look.saturation;
  p.gradeBalance    = prepGrading.balance;
  p.gradeShadows    = prepGrading.shadows;
  p.gradeHighlights = prepGrading.highlights;
  p.gradeScreen     = {
    targetSize.w > 0 ? 1.f / float(targetSize.w) : 0.f,
    targetSize.h > 0 ? 1.f / float(targetSize.h) : 0.f,
    prepIndoorWarmth,
    dof.blend,
    };
  return p;
  }

void Renderer::drawTonemapping(Attachment& result, Encoder<CommandBuffer>& cmd, const WorldView& wview) {
  const auto p = tonemapSettings(result.size());
  const auto& srcHdr = motionBlur.activeThisFrame ? motionBlur.output.attachment()
                                                  : (dof.activeThisFrame ? dof.output.attachment() : sceneLinear);

  const bool native = (result.size()==srcHdr.size());
  auto& pso = native ? shaders.tonemapping : shaders.tonemappingUpscale;
  cmd.setFramebuffer({ {result, Tempest::Discard, Tempest::Preserve} });
  cmd.setBinding(0, wview.sceneGlobals().uboGlobal[SceneGlobals::V_Main]);
  // This Lanczos implementation pairs adjacent weights using bilinear sampling.
  // Keep nearest sampling at native resolution.
  const auto sampler = native ? Sampler::nearest(ClampMode::ClampToEdge) :
                                Sampler::bilinear(ClampMode::ClampToEdge);
  cmd.setBinding(1, srcHdr, sampler);
  cmd.setPushData(p);
  cmd.setPipeline(pso);
  cmd.draw(nullptr, 0, 3);
  }

void Renderer::drawCMAA2(Tempest::Attachment& result, Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview) {
  const auto&    srcHdr          = motionBlur.activeThisFrame ? motionBlur.output.attachment()
                                                              : (dof.activeThisFrame ? dof.output.attachment() : sceneLinear);
  auto&          pso             = shaders.cmaa2EdgeColor2x2Presets[::Settings::options().aaPreset];
  const IVec3    inputGroupSize  = pso.workGroupSize();
  const IVec3    outputGroupSize = inputGroupSize - IVec3(2, 2, 0);
  const uint32_t groupCountX     = uint32_t((srcHdr.w() + outputGroupSize.x * 2 - 1) / (outputGroupSize.x * 2));
  const uint32_t groupCountY     = uint32_t((srcHdr.h() + outputGroupSize.y * 2 - 1) / (outputGroupSize.y * 2));

  cmd.setFramebuffer({});
  cmd.setBinding(0, srcHdr, Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setBinding(1, cmaa2.workingEdges);
  cmd.setBinding(2, cmaa2.shapeCandidates);
  cmd.setBinding(3, cmaa2.deferredBlendLocationList);
  cmd.setBinding(4, cmaa2.deferredBlendItemList);
  cmd.setBinding(5, cmaa2.deferredBlendItemListHeads);
  cmd.setBinding(6, cmaa2.controlBuffer);
  cmd.setBinding(7, cmaa2.indirectBuffer);

  // detect edges
  cmd.setPipeline(pso);
  cmd.dispatch(groupCountX, groupCountY, 1);

  // process candidates pass
  cmd.setPipeline(shaders.cmaa2ProcessCandidates);
  cmd.dispatchIndirect(cmaa2.indirectBuffer, 0);

  // deferred color apply
  const auto p = tonemapSettings(result.size());

  // CMAA2 writes pixels in sceneLinear coordinates: result must have the same size
  auto& psoTone = shaders.tonemapping;
  cmd.setFramebuffer({{result, Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, wview.sceneGlobals().uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, srcHdr, Sampler::nearest());
  cmd.setPushData(&p, sizeof(p));
  cmd.setPipeline(psoTone);
  cmd.draw(nullptr, 0, 3);

  cmd.setBinding(0, srcHdr);
  cmd.setBinding(1, cmaa2.workingEdges);
  cmd.setBinding(2, cmaa2.shapeCandidates);
  cmd.setBinding(3, cmaa2.deferredBlendLocationList);
  cmd.setBinding(4, cmaa2.deferredBlendItemList);
  cmd.setBinding(5, cmaa2.deferredBlendItemListHeads);
  cmd.setBinding(6, cmaa2.controlBuffer);
  cmd.setPushData(&p, sizeof(p));
  cmd.setPipeline(shaders.cmaa2DeferredColorApply2x2);
  cmd.drawIndirect(cmaa2.indirectBuffer, 3*sizeof(uint32_t));
  }

void Renderer::drawTaa(Tempest::Encoder<Tempest::CommandBuffer>& cmd, bool fused) {
  // In linear HDR after the translucent and underwater passes, before bloom (shader/antialiasing/temporal_resolve.glsl)
  constexpr float NativeWMax = 9.f; // 1/(1 + 9) = 0.1 share at full history on smooth areas
  struct Push {
    Matrix4x4 reproject;
    float     wMax          = NativeWMax;
    uint32_t  reset         = 0;    // no history: the frame as it is
    float     reactiveMax   = 0.9f; // the reactive mask (graphics plan 1v): its ceiling, and 0 when it is off
    uint32_t  reactive      = 0;
    float     wBoost        = 0.f;  // extra static history weight cap on high-contrast sub-pixel edges
    float     clipTrust     = 4.f;
    float     moveWeight    = NativeWMax;
    float     moveSpeed     = 1.f;
    float     antiFlickerLo = Taa::AntiFlickerLo;
    float     antiFlickerHi = Taa::AntiFlickerHi;
    float     staticClip    = 1.f;
    float     staticDecay   = 0.f;
    } push;
  push.reproject   = taa.reproject;
  push.wMax        = NativeWMax;
  push.reset       = taa.valid ? 0 : 1;
  push.reactiveMax = settings.taaReactiveMax;
  push.reactive    = settings.taaReactive ? 1 : 0;
  push.wBoost      = Taa::upscaleAntiFlickerBoost(push.wMax, Taa::Phases, settings.taauAntiFlicker);
  push.moveWeight  = NativeWMax;
  push.staticClip  = Taa::temporalStaticClip(settings.taauAntiFlicker);
  push.staticDecay = Taa::temporalStaticDecay(settings.taauAntiFlicker);

  auto& next = taa.history[taa.cur];
  auto& prev = taa.history[taa.cur^1];
  cmd.setDebugMarker("TAA");
  cmd.setFramebuffer({{next, Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, sceneLinear, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(1, zbuffer,     Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(2, prev,        Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setBinding(3, gbufMotion,  Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(4, taa.reactive,Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPushData(push);
  cmd.setPipeline(shaders.taaResolve);
  cmd.draw(nullptr, 0, 3);
  taa.valid = true;

  if(fused) {
    taa.cur ^= 1; // the frame stays in the history: drawTonemappingTaa sharpens it on the way out
    return;
    }

  // the history stays unsharpened: sharpening fed back would build up from frame to frame
  drawTaaSharpen(cmd, taa.history[taa.cur]);

  // bloom and tonemapping go on from the resolved frame
  std::swap(sceneLinear, taa.output);
  taa.cur ^= 1;
  }

void Renderer::drawMotionCamera(Tempest::Encoder<Tempest::CommandBuffer>& cmd) {
  // The camera's motion of each pixel: from its depth to where it was a frame ago, plus the object's own move
  // (motion_camera.frag)
  struct Push {
    Matrix4x4 reproject;
    } push;
  push.reproject = taa.valid ? taa.reproject : Matrix4x4::mkIdentity();
  cmd.setDebugMarker("Upscale-motion");
  cmd.setFramebuffer({{temporal.motion, Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, zbuffer,    Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(1, gbufMotion, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPushData(push);
  cmd.setPipeline(shaders.motionCamera);
  cmd.draw(nullptr, 0, 3);
  }

void Renderer::drawTaauFoliage(Tempest::Encoder<Tempest::CommandBuffer>& cmd) {
  cmd.setDebugMarker("TAAU-foliage");
  cmd.setFramebuffer({{temporal.foliage, Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, gbufDiffuse, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPipeline(Shaders::inst().taauFoliage);
  cmd.draw(nullptr, 0, 3);
  }

void Renderer::drawTaau(Tempest::Encoder<Tempest::CommandBuffer>& cmd) {
  // Our own temporal upscale (graphics plan 1g): in linear HDR where the TAA resolve would be.
  // First, at the input's size, what the output pixels of one input texel share (taau_prepare.frag): the motion of
  // the nearest point and the colour box the history is clipped to
  struct Prepare {
    Matrix4x4 reproject;
    float     gamma     = 1;
    float     depthOff  = 0;
    float     depthTol  = 0;
    float     boxDecay  = 0;
    float     boxMotion = 1;
    float     pad0      = 0;
    Vec2      jitter;
    } prep;
  prep.jitter    = taa.jitter;
  prep.reproject = taa.valid ? taa.reproject : Matrix4x4::mkIdentity();
  prep.depthOff  = Taa::upscaleDepthOffset(camHistory.cur.proj);
  // The depths and the boxes of the last frame are of the input's size: after a change of the scale there are none
  // for one frame, while the history itself, of the output's size, goes on.
  const bool prevInput = taa.valid && !temporal.rescaled;
  temporal.rescaled = false;
  prep.depthTol  = prevInput ? 0.01f : 0.f;
  prep.boxDecay  = prevInput ? Taa::temporalBoxDecay(settings.taauAntiFlicker) : 0.f;
  prep.boxMotion = Taa::AntiFlickerStillSpeed*float(sceneLinear.w())/float(std::max(temporal.outSize.w, 1));
  // this frame's colour box, depth and motion; the previous frame's are the other one, as the history
  auto& boxMidNow = temporal.boxMid[taa.cur];
  auto& boxExtNow = temporal.boxExt[taa.cur];
  auto& depthNow  = temporal.depth[taa.cur];
  cmd.setDebugMarker("TAAU-prepare");
  cmd.setFramebuffer({{boxMidNow,      Tempest::Discard, Tempest::Preserve},
                      {boxExtNow,      Tempest::Discard, Tempest::Preserve},
                      {depthNow,       Tempest::Discard, Tempest::Preserve},
                      {temporal.flags, Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, zbuffer,                    Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(1, gbufMotion,                 Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(2, sceneLinear,                Sampler::nearest(ClampMode::ClampToEdge));
  const auto prevOf = [&](const Attachment& t) -> const Texture2d& {
    return prevInput ? textureCast<const Texture2d&>(t) : Resources::fallbackBlack(); // never written: not even bound
    };
  cmd.setBinding(3, prevOf(temporal.depth[taa.cur^1]),  Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(4, prevOf(temporal.boxMid[taa.cur^1]), Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(5, prevOf(temporal.boxExt[taa.cur^1]), Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(6, temporal.foliage,                   Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(7, prevOf(taa.history[taa.cur^1]),     Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setPushData(prep);
  cmd.setPipeline(shaders.taauPrepare);
  cmd.draw(nullptr, 0, 3);

  // Then the resolve at the swapchain's size (taau_resolve.frag). The history stays unsharpened:
  // drawTonemappingTaa sharpens it on the way out
  struct Push {
    Vec2      jitter;             // this frame's offset, input pixels (Taa::jitterPx)
    float     wMax        = 4; // 20% current sample at full history
    uint32_t  reset       = 0;
    float     reactiveMax = 0.9f;
    uint32_t  reactive    = 0;
    float     kernel      = 6;
    float     clipTrust   = 4;
    float     boxStatic   = 3;
    float     boxMotion   = 20;
    float     histSharp   = 0.5f;
    float     moveConf    = 1;
    float     moveSpeed   = 1;
    float     depthClip     = 1;
    float     edgeBox       = 1;
    float     moveWeight    = 1;
    float     wBoost        = 0;
    float     antiFlickerLo = Taa::AntiFlickerLo;
    float     antiFlickerHi = Taa::AntiFlickerHi;
    float     staticClip    = 1;
    float     staticDecay   = 0;
    } push;
  push.jitter      = taa.jitter;
  push.reset       = taa.valid ? 0 : 1;
  push.reactiveMax = settings.taaReactiveMax;
  push.reactive    = settings.taaReactive ? 1 : 0;
  push.histSharp   = Taa::upscaleHistSharp(0.75f, uint32_t(sceneLinear.w()), uint32_t(temporal.outSize.w));
  push.moveConf    = Taa::upscaleMoveConf(0.2f, push.moveWeight);
  push.wBoost      = Taa::upscaleAntiFlickerBoost(push.wMax, temporal.phases, settings.taauAntiFlicker);
  push.staticClip  = Taa::temporalStaticClip(settings.taauAntiFlicker);
  push.staticDecay = Taa::temporalStaticDecay(settings.taauAntiFlicker);

  auto& next = taa.history[taa.cur];
  auto& prev = taa.history[taa.cur^1];
  cmd.setDebugMarker("TAAU");
  cmd.setFramebuffer({{next, Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, sceneLinear,     Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setBinding(1, boxMidNow,       Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(2, boxExtNow,       Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(3, prev,            Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setBinding(4, taa.reactive,    Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(5, temporal.flags,  Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPushData(push);
  cmd.setPipeline(shaders.taauResolve);
  cmd.draw(nullptr, 0, 3);
  taa.valid = true;
  taa.cur  ^= 1; // the frame stays in the history, as drawTaa's fused way
  }

void Renderer::drawTemporalUpscale(Tempest::Encoder<Tempest::CommandBuffer>& cmd) {
  // In linear HDR after the translucent and underwater passes, where the TAA resolve would be (graphics plan 1g).
  drawMotionCamera(cmd);

  // Apple's conventions, and NVIDIA's are the same: the jitter is the pixel's centre minus where it was sampled, in input pixels: the picture
  // moved by +jitter (Taa::jitterMatrix), so the centre shows the point at centre - jitter. The vectors are in the
  // input's texture coordinates, the scale makes pixels of them. The depth is not reversed: the sky is 1.
  // JIVAT_UPSCALE_JITTER_SIGN=<x>,<y> (a study of the convention): multipliers of the jitter given to it
  static const Vec2 sign = [] {
    Vec2 s(1, 1);
    if(const char* e = std::getenv("JIVAT_UPSCALE_JITTER_SIGN"))
      if(std::sscanf(e, "%f,%f", &s.x, &s.y)==2)
        Log::i("render: temporal upscale jitter sign = ", s.x, ",", s.y);
    return s;
    }();
  TemporalUpscaleDesc desc;
  desc.mode          = settings.upscaleMode;
  desc.jitterX       = taa.jitter.x*sign.x;
  desc.jitterY       = taa.jitter.y*sign.y;
  desc.motionScaleX  = float(temporal.motion.w());
  desc.motionScaleY  = float(temporal.motion.h());
  desc.inputW        = uint32_t(sceneLinear.w());
  desc.inputH        = uint32_t(sceneLinear.h());
  if(settings.dynamicScale) {
    const auto maxIn = dynScale.range.maximum;
    desc.maxInputW   = uint32_t(maxIn.w);
    desc.maxInputH   = uint32_t(maxIn.h);
    }
  desc.reset         = !taa.valid;
  desc.depthReversed = false;
  desc.farPlane      = clipInfo.z;
  desc.nearPlane     = clipInfo.z + clipInfo.y;
  const float p11    = std::abs(proj.at(1, 1));
  desc.fovY          = p11 > 1e-6f ? (2.f * std::atan(1.f / p11)) : 0.f;
  desc.deltaTimeSec  = motionBlur.lastDtSec;
  desc.preExposure   = 1.f;
  desc.sharpness     = settings.taaSharpness;
  desc.frameIndex    = taa.frame;
  cmd.setFramebuffer({});
  cmd.setDebugMarker("Upscale-temporal");
  const Attachment* reactive = (settings.taaReactive && !taa.reactive.isEmpty()) ? &taa.reactive : nullptr;
  cmd.upscaleTemporal(sceneLinear, zbuffer, temporal.motion, temporal.output, desc, reactive);
  temporal.rescaled = false;
  taa.valid = true;
  }

void Renderer::drawTonemappingTaa(Attachment& result, Encoder<CommandBuffer>& cmd, const WorldView& wview) {
  // drawTaaSharpen, the mix of drawBloom and drawTonemapping in one pass (tonemapping.frag BLOOM, RCAS)
  struct Push {
    Tonemap::VideoSettings settings;
    float                  bloomStrength = 0.05f; // as drawBloom's mix
    float                  bloomLevels   = 1;
    float                  sharpness     = 0;
    } p;
  p.settings    = tonemapSettings(result.size());
  p.bloomLevels = float(BloomLevels);
  // When dialogue DoF or Motion Blur ran, their pass already applied RCAS strictly to sharp/still pixels.
  p.sharpness   = (dof.activeThisFrame || motionBlur.activeThisFrame) ? 0.f : settings.taaSharpness;
  // our own upscale comes here with the bloom off too: the frame itself stands in for it, with no share
  const bool bloom = settings.bloomEnabled && bloomOutput.valid();
  if(!bloom)
    p.bloomStrength = 0;

  const auto& srcHdr = motionBlur.activeThisFrame ? motionBlur.output.attachment()
                                                  : (dof.activeThisFrame ? dof.output.attachment() : taa.history[taa.cur^1]);
  cmd.setFramebuffer({ {result, Tempest::Discard, Tempest::Preserve} });
  cmd.setBinding(0, wview.sceneGlobals().uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, srcHdr, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(2, bloom ? bloomOutput.attachment() : srcHdr, Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setPushData(p);
  cmd.setPipeline(shaders.tonemappingTaa);
  cmd.draw(nullptr, 0, 3);
  }

void Renderer::drawTonemappingTemporal(Attachment& result, Encoder<CommandBuffer>& cmd, const WorldView& wview) {
  // drawTonemapping at the output resolution, from the upscaled frame; the bloom goes in here (tonemapping.frag BLOOM)
  struct Push {
    Tonemap::VideoSettings settings;
    float                  bloomStrength = 0.05f; // as drawBloom's mix
    float                  bloomLevels   = 1;
    } p;
  p.settings = tonemapSettings(result.size());

  const bool bloom = settings.bloomEnabled && bloomOutput.valid();
  cmd.setFramebuffer({ {result, Tempest::Discard, Tempest::Preserve} });
  cmd.setBinding(0, wview.sceneGlobals().uboGlobal[SceneGlobals::V_Main]);
  if(motionBlur.activeThisFrame)
    cmd.setBinding(1, motionBlur.output.attachment(), Sampler::nearest(ClampMode::ClampToEdge));
  else if(dof.activeThisFrame)
    cmd.setBinding(1, dof.output.attachment(), Sampler::nearest(ClampMode::ClampToEdge));
  else
    cmd.setBinding(1, temporal.output, Sampler::nearest(ClampMode::ClampToEdge));
  if(bloom) {
    p.bloomLevels = float(BloomLevels);
    cmd.setBinding(2, bloomOutput.attachment(), Sampler::bilinear(ClampMode::ClampToEdge));
    cmd.setPushData(p);
    cmd.setPipeline(shaders.tonemappingBloom);
    } else {
    cmd.setPushData(&p.settings, sizeof(p.settings));
    cmd.setPipeline(shaders.tonemapping);
    }
  cmd.draw(nullptr, 0, 3);
  }
