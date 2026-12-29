#include "renderer.h"
#include "resources.h"
#include "renderer_internal.h"
#include "frameprofile.h"

#include <algorithm>

using namespace Tempest;

// The shimmer of hot air (particles.d "haze", main.frag mainHaze): its sprites shift the finished frame, with water,
// fog, flames and smoke in it, so they are drawn after everything translucent and read a copy of the frame. No haze
// in view: no copy and no pass
void Renderer::drawHaze(Encoder<CommandBuffer>& cmd, uint8_t fId, WorldView& wview) {
  if(!wview.hasHaze(fId))
    return;
  auto& device = Resources::device();
  if(!device.properties().hasSamplerFormat(zBufferFormat))
    return; // no sceneDepth to keep the shift off what stands in front (stashSceneAux)
  auto sceneHaze = transientPool.acquire(hdrColorFormat(), sceneLinear.size(), "sceneHaze");
  wview.setHazeImage(textureCast<const Texture2d&>(sceneHaze.attachment()));

  cmd.setFramebuffer({{sceneHaze.attachment(), Tempest::Discard, Tempest::Preserve}});
  cmd.setDebugMarker("Haze-copy");
  cmd.setBinding(0, sceneLinear, Sampler::nearest());
  cmd.setPipeline(shaders.copy);
  cmd.draw(nullptr, 0, 3);

  cmd.setFramebuffer({{sceneLinear, Tempest::Preserve, Tempest::Preserve}, {taa.reactive, Tempest::Preserve, Tempest::Preserve}},
                     {zbuffer, Tempest::Preserve, Tempest::Preserve});
  cmd.setDebugMarker("Haze");
  wview.drawHaze(cmd, fId);
  wview.setHazeImage(Resources::fallbackBlack());
  }

void Renderer::stashSceneAux(Encoder<CommandBuffer>& cmd) {
  auto& device = Resources::device();
  if(!device.properties().hasSamplerFormat(zBufferFormat))
    return;
  cmd.setFramebuffer({{sceneOpaque, Tempest::Discard, Tempest::Preserve}, {sceneDepth, Tempest::Discard, Tempest::Preserve}});
  cmd.setDebugMarker("Stash scene");
  cmd.setBinding(0, sceneLinear,Sampler::nearest());
  cmd.setBinding(1, zbuffer,    Sampler::nearest());
  cmd.setPipeline(shaders.stash);
  cmd.draw(nullptr, 0, 3);
  }

void Renderer::drawGWater(Encoder<CommandBuffer>& cmd, WorldView& view) {
  static bool water = true;
  if(!water)
    return;

  cmd.setFramebuffer({{sceneLinear, Tempest::Preserve, Tempest::Preserve},
                      {gbufDiffuse, Vec4(0,0,0,0),     Tempest::Preserve},
                      {gbufNormal,  Vec4(0,0,0,0),     Tempest::Preserve}},
                     {zbuffer, Tempest::Preserve, Tempest::Preserve});
  cmd.setDebugMarker("GWater");
  if(benchWaterSolver>1) // the solver's own view stands in for it
    return;
  // First, so that it hides the sheets it stands for.
  const auto& solver = view.waterSolver();
  const auto& rivers = view.farRiver();
  if(solver.active() || rivers.active()) {
    DrawCommands::bindWaterSurface(cmd, view.sceneGlobals());
    solver.drawSurface(cmd, shaders);
    rivers.draw(cmd, shaders, view.sceneGlobals().frustrum[SceneGlobals::V_Main], solver.active(),
                solver.originX() + WaterSolver::EdgeCells, solver.originZ() + WaterSolver::EdgeCells);
    }
  view.drawWater(cmd);
  }

void Renderer::drawSurfaceReflections(Encoder<CommandBuffer>& cmd, const WorldView& wview) {
  const auto  requested = (benchReflectionsMode>=0 && benchReflectionsMode<=int32_t(Reflections::Mode::Hybrid))
                              ? Reflections::Mode(benchReflectionsMode)
                              : settings.reflectionsMode;
  const auto& scene     = wview.sceneGlobals();
  const bool  hasRt     = Shaders::options().doRayQuery && !scene.rtScene.tlas.isEmpty();
  const auto  mode      = Reflections::resolveMode(requested, hasRt, settings.zEnvMappingEnabled);
  const bool  useRt     = hasRt && (mode==Reflections::Mode::Rt || mode==Reflections::Mode::Hybrid);
  const bool  hzbOn     = Reflections::isHzbEnabled(settings.reflectionsHzb) &&
                          !shaders.ssrHzbBuild.isEmpty() && !shaders.ssrHzbMip4.isEmpty();
  const bool  useSsrOnly = !useRt && (mode==Reflections::Mode::Ssr) && hzbOn && !shaders.surfaceReflectionSSR.isEmpty();
  if((!useRt && !useSsrOnly) || !hasActiveOrm()) {
    surfaceRefl.valid = false;
    surfaceRefl.frame = 0;
    return;
    }

  const bool useGi = useRt && settings.giMethod==GiMethod::Probes && Shaders::isGi1Supported() &&
                     !lightsTree.bvh.isEmpty() && !gi.hashTable.isEmpty() &&
                     !gi.probes.isEmpty() && !gi.probesLighting.isEmpty();
  const RenderPipeline& fullTracePso = useSsrOnly ? shaders.surfaceReflectionSSR
                                                  : (useGi ? shaders.surfaceReflectionRT : shaders.surfaceReflectionRTNoGi);
  const RenderPipeline& halfTracePso = useSsrOnly ? shaders.surfaceReflectionSSRHalf
                                                  : (useGi ? shaders.surfaceReflectionRTHalf : shaders.surfaceReflectionRTNoGiHalf);
  const bool            halfRes      = Reflections::isHalfResEnabled(settings.reflectionsHalfRes) && !halfTracePso.isEmpty();
  const RenderPipeline& tracePso     = halfRes ? halfTracePso : fullTracePso;
  const bool            wantSsr      = useSsrOnly || (useRt && mode==Reflections::Mode::Hybrid);
  const bool            useHzb       = wantSsr && hzbOn;
  if(useHzb)
    buildSsrHzb(cmd);

  const auto& gDiff  = activeGbufDiffuse();
  const auto& gNorm  = activeGbufNormal();
  const auto& gOrm   = activeGbufOrm();
  const Size  sz     = gDiff.size();
  const auto  hs     = Reflections::halfResolution(uint32_t(sz.w), uint32_t(sz.h));
  const Size  rawSz  = halfRes ? Size(int(hs.w), int(hs.h)) : sz;
  const bool  resized = surfaceRefl.history[0].size()!=sz || surfaceRefl.history[1].size()!=sz;
  const bool  resetHist = !surfaceRefl.valid || resized || !camHistory.continuous ||
                          surfaceRefl.lastMode!=int32_t(mode) || surfaceRefl.lastHalfRes!=halfRes;
  if(resetHist)
    surfaceRefl.frame = 0;
  const uint32_t phase = surfaceRefl.frame & 3u;

  auto  rawSlot = transientPool.acquire(TextureFormat::RGBA16F, rawSz, "surfaceRefl.raw");
  auto& raw     = rawSlot.attachment();
  auto& hist0   = usesAttachment(surfaceRefl.history[0], TextureFormat::RGBA16F, sz);
  auto& hist1   = usesAttachment(surfaceRefl.history[1], TextureFormat::RGBA16F, sz);
  (void)hist0; (void)hist1;

  // Pass 1: tiled 1-spp GGX VNDF reflection trace -> vec4(radiancePostExp, rayT_cm).
  Reflections::Push push = {};
  push.flags = (wantSsr ? Reflections::FlagUseSsr : 0u)
             | (useHzb  ? Reflections::FlagUseHzb : 0u)
             | (halfRes ? ((phase & 3u) << Reflections::FlagHalfResPhaseShift) : 0u);
  cmd.setFramebuffer({{raw, Vec4(0,0,0,0), Tempest::Preserve}});
  cmd.setDebugMarker("SurfaceRefl-trace");
  cmd.setPushData(push);
  cmd.setBinding(0,  scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1,  sceneOpaque, Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setBinding(2,  gDiff,       Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(3,  gOrm,        Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(4,  gNorm,       Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(5,  zbuffer,     Sampler::nearest (ClampMode::ClampToEdge));
  if(useRt) {
    cmd.setBinding(6,  scene.rtScene.tlas);
    cmd.setBinding(7,  Sampler::bilinear());
    cmd.setBinding(8,  scene.rtScene.textures());
    cmd.setBinding(9,  scene.rtScene.vbo);
    cmd.setBinding(10, scene.rtScene.ibo);
    cmd.setBinding(11, scene.rtScene.rtDesc);
    }
  cmd.setBinding(12, sky.viewCldLut, sky.sampler);
  cmd.setBinding(13, sky.irradianceLut);
  if(useGi) {
    cmd.setBinding(14, lightsTree.bvh);
    cmd.setBinding(15, gi.hashTable);
    cmd.setBinding(16, gi.probes);
    cmd.setBinding(17, gi.probesLighting, Sampler::nearest());
    }
  cmd.setBinding(18, sceneDepth, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(19, useHzb ? textureCast<const Texture2d&>(hiz.ssrMin) : Resources::fallbackBlack(),
                 Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPipeline(tracePso);
  if(Shaders::options().doMeshShading)
    cmd.dispatchMeshThreads(rawSz);
  else
    cmd.draw(nullptr, 0, 3);

  // Pass 2: virtual-motion + gbufMotion temporal accumulation with normal/depth-guided YCoCg clamp.
  struct TaaPush {
    Matrix4x4 reproject;
    uint32_t  reset     = 0;
    float     maxWeight = 16.f;
    } taaPush;
  if(resetHist) {
    taaPush.reproject = Matrix4x4::mkIdentity();
    taaPush.reset     = 1u;
    } else {
    taaPush.reproject = taa.active
        ? (taa.valid ? taa.reproject : Matrix4x4::mkIdentity())
        : Taa::reprojection(camHistory.cur, camHistory.prev, Matrix4x4::mkIdentity());
    taaPush.reset     = (taa.active && !taa.valid) ? 1u : 0u;
    }
  if(halfRes)
    taaPush.reset |= 2u | ((phase & 3u) << 2u);

  auto& nextHist = surfaceRefl.history[surfaceRefl.cur];
  auto& prevHist = surfaceRefl.history[surfaceRefl.cur^1];
  cmd.setFramebuffer({{nextHist, Vec4(0,0,0,0), Tempest::Preserve}});
  cmd.setDebugMarker("SurfaceRefl-taa");
  cmd.setPushData(taaPush);
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, raw,         Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(2, gDiff,       Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(3, gOrm,        Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(4, gNorm,       Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(5, zbuffer,     Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(6, prevHist,    Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setBinding(7, gbufMotion,  Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setPipeline(shaders.surfaceReflectionTaa);
  if(Shaders::options().doMeshShading)
    cmd.dispatchMeshThreads(sz);
  else
    cmd.draw(nullptr, 0, 3);
  rawSlot.release();

  // Pass 3: roughness-scaled edge-aware bilateral filter + EnvBRDF additive composite into sceneLinear.
  cmd.setFramebuffer({{sceneLinear, Tempest::Preserve, Tempest::Preserve}});
  cmd.setDebugMarker("SurfaceRefl-apply");
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, nextHist,    Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(2, gDiff,       Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(3, gOrm,        Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(4, gNorm,       Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(5, zbuffer,     Sampler::nearest(ClampMode::ClampToEdge));
  if(ContactAo::enabled() && !ssao.ssaoBlur.isEmpty())
    cmd.setBinding(6, ssao.ssaoBlur, Sampler::nearest(ClampMode::ClampToEdge));
  else
    cmd.setBinding(6, Resources::fallbackBlack(), Sampler::nearest());
  cmd.setPipeline(shaders.surfaceReflectionApply);
  if(Shaders::options().doMeshShading)
    cmd.dispatchMeshThreads(sz);
  else
    cmd.draw(nullptr, 0, 3);

  surfaceRefl.cur         ^= 1;
  surfaceRefl.valid        = true;
  surfaceRefl.lastMode     = int32_t(mode);
  surfaceRefl.lastHalfRes  = halfRes;
  surfaceRefl.frame++;
  }

void Renderer::drawReflections(Encoder<CommandBuffer>& cmd, const WorldView& wview) {
  FrameProfile::Scope timing(FrameProfile::Zone::EncodeWater);
  FrameProfile::Scope waterRecord(FrameProfile::Zone::WaterRecord);
  const auto  requested = (benchReflectionsMode>=0 && benchReflectionsMode<=int32_t(Reflections::Mode::Hybrid))
                              ? Reflections::Mode(benchReflectionsMode)
                              : settings.reflectionsMode;
  const auto& scene     = wview.sceneGlobals();
  const bool  hasRt     = Shaders::options().doRayQuery && !scene.rtScene.tlas.isEmpty();
  const auto  mode      = Reflections::resolveMode(requested, hasRt, settings.zEnvMappingEnabled);

  const bool  wantRt    = (mode==Reflections::Mode::Rt || mode==Reflections::Mode::Hybrid);
  const bool  useGi     = wantRt && settings.giMethod==GiMethod::Probes && Shaders::isGi1Supported() &&
                          !lightsTree.bvh.isEmpty() && !gi.hashTable.isEmpty() &&
                          !gi.probes.isEmpty() && !gi.probesLighting.isEmpty();
  const bool  useRt     = wantRt && hasRt;
  const bool  useSsr    = (!useRt && (mode==Reflections::Mode::Ssr || wantRt)) ||
                          (useRt  && mode==Reflections::Mode::Hybrid);
  const bool  useHzb    = useSsr && Reflections::isHzbEnabled(settings.reflectionsHzb) &&
                          !shaders.ssrHzbBuild.isEmpty() && !shaders.ssrHzbMip4.isEmpty();
  if(useHzb)
    buildSsrHzb(cmd);

  const RenderPipeline* fullPso = &shaders.waterReflection;
  const RenderPipeline* halfPso = &shaders.waterReflectionHalf;
  if(useGi) {
    fullPso = &shaders.waterReflectionRT;
    halfPso = &shaders.waterReflectionRTHalf;
    }
  else if(useRt) {
    fullPso = &shaders.waterReflectionRTNoGi;
    halfPso = &shaders.waterReflectionRTNoGiHalf;
    }
  else if(mode==Reflections::Mode::Ssr || wantRt) {
    fullPso = &shaders.waterReflectionSSR;
    halfPso = &shaders.waterReflectionSSRHalf;
    }

  const bool            halfRes = Reflections::isHalfResEnabled(settings.reflectionsHalfRes) && !halfPso->isEmpty();
  const RenderPipeline* pso     = halfRes ? halfPso : fullPso;

  const Size sz      = gbufDiffuse.size();
  const auto hs      = Reflections::halfResolution(uint32_t(sz.w), uint32_t(sz.h));
  // The mesh shader tests four full-resolution mask texels per thread.
  const Size maskBlocks(int(hs.w),int(hs.h));
  const Size rawSz   = halfRes ? maskBlocks : sz;
  const bool resized = waterRefl.history[0].size()!=rawSz || waterRefl.history[1].size()!=rawSz;
  const bool resetHist = !waterRefl.valid || resized || !camHistory.continuous ||
                         waterRefl.lastMode!=int32_t(mode) || waterRefl.lastHalfRes!=halfRes;
  if(resetHist)
    waterRefl.frame = 0;
  const uint32_t phase = waterRefl.frame & 3u;

  auto  rawSlot  = transientPool.acquire(TextureFormat::RGBA16F, rawSz, "waterRefl.raw");
  auto  mip1Slot = transientPool.acquire(TextureFormat::RGBA16F, Size(std::max(rawSz.w/2, 1), std::max(rawSz.h/2, 1)), "waterRefl.mip1");
  auto  mip2Slot = transientPool.acquire(TextureFormat::RGBA16F, Size(std::max(rawSz.w/4, 1), std::max(rawSz.h/4, 1)), "waterRefl.mip2");
  auto& raw   = rawSlot.attachment();
  auto& mip1  = mip1Slot.attachment();
  auto& mip2  = mip2Slot.attachment();
  auto& hist0 = usesAttachment(waterRefl.history[0], TextureFormat::RGBA16F, rawSz);
  auto& hist1 = usesAttachment(waterRefl.history[1], TextureFormat::RGBA16F, rawSz);
  (void)hist0; (void)hist1;

  // Pass 1: coherent smooth-plane water reflection trace (1 ray/px + Halton jitter -> radiance.rgb, rayT).
  cmd.setFramebuffer({{raw, Vec4(0,0,0,0), Tempest::Preserve}});
  cmd.setDebugMarker("Reflections-trace");
  cmd.setBinding(0,  scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1,  sceneOpaque, Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setBinding(2,  gbufDiffuse, Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(3,  gbufNormal,  Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(4,  zbuffer,     Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(5,  sceneDepth,  Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(12, sky.viewCldLut, sky.sampler);
  if(useRt || useSsr || halfRes) {
    Reflections::Push push = {};
    push.flags = ((useRt && mode==Reflections::Mode::Hybrid) ? Reflections::FlagUseSsr : 0u)
               | (useHzb ? Reflections::FlagUseHzb : 0u)
               | (halfRes ? ((phase & 3u) << Reflections::FlagHalfResPhaseShift) : 0u);
    cmd.setPushData(push);
    }
  if(useRt || useSsr) {
    cmd.setBinding(19, useHzb ? textureCast<const Texture2d&>(hiz.ssrMin) : Resources::fallbackBlack(),
                   Sampler::nearest(ClampMode::ClampToEdge));
    }
  if(useRt) {
    cmd.setBinding(6,  scene.rtScene.tlas);
    cmd.setBinding(7,  Sampler::bilinear());
    cmd.setBinding(8,  scene.rtScene.textures());
    cmd.setBinding(9,  scene.rtScene.vbo);
    cmd.setBinding(10, scene.rtScene.ibo);
    cmd.setBinding(11, scene.rtScene.rtDesc);
    cmd.setBinding(13, sky.irradianceLut);
    if(useGi) {
      cmd.setBinding(14, lightsTree.bvh);
      cmd.setBinding(15, gi.hashTable);
      cmd.setBinding(16, gi.probes);
      cmd.setBinding(17, gi.probesLighting, Sampler::nearest());
      }
    }
  cmd.setPipeline(*pso);
  if(Shaders::options().doMeshShading) {
    cmd.dispatchMeshThreads(maskBlocks);
    } else {
    cmd.draw(nullptr, 0, 3);
    }

  // Pass 2: virtual-motion temporal accumulation on the smooth reflection plane.
  struct TaaPush {
    Matrix4x4 reproject;
    uint32_t  reset     = 0;
    float     maxWeight = 16.f;
    } taaPush;
  if(resetHist) {
    taaPush.reproject = Matrix4x4::mkIdentity();
    taaPush.reset     = 1u;
    } else {
    taaPush.reproject = taa.active
        ? (taa.valid ? taa.reproject : Matrix4x4::mkIdentity())
        : Taa::reprojection(camHistory.cur, camHistory.prev, Matrix4x4::mkIdentity());
    taaPush.reset     = (taa.active && !taa.valid) ? 1u : 0u;
    }
  if(halfRes)
    taaPush.reset |= 2u | ((phase & 3u) << 2u);

  auto& nextHist = waterRefl.history[waterRefl.cur];
  auto& prevHist = waterRefl.history[waterRefl.cur^1];
  cmd.setFramebuffer({{nextHist, Vec4(0,0,0,0), Tempest::Preserve}});
  cmd.setDebugMarker("Reflections-taa");
  cmd.setPushData(taaPush);
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, raw,         Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(2, gbufDiffuse, Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(3, prevHist,    Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setBinding(4, zbuffer,     Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setPipeline(halfRes ? shaders.waterReflectionTaaHalf : shaders.waterReflectionTaa);
  if(Shaders::options().doMeshShading) {
    cmd.dispatchMeshThreads(maskBlocks);
    } else {
    cmd.draw(nullptr, 0, 3);
    }

  // Pass 3: downsample the masked history at the trace resolution.
  cmd.setDebugMarker("Reflections-mip");
  cmd.setFramebuffer({{mip1, Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, nextHist, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPipeline(shaders.waterReflectionDown);
  cmd.draw(nullptr, 0, 3);

  cmd.setDebugMarker("Reflections-mip2");
  cmd.setFramebuffer({{mip2, Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, mip1, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPipeline(shaders.waterReflectionDown);
  cmd.draw(nullptr, 0, 3);

  // Pass 4: Gerstner wave perturbation + contact-lock + mip blend + Fresnel composite into sceneLinear.
  cmd.setFramebuffer({{sceneLinear, Tempest::Preserve, Tempest::Preserve}});
  cmd.setDebugMarker("Reflections-apply");
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, nextHist,    Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setBinding(2, gbufDiffuse, Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(3, gbufNormal,  Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(4, zbuffer,     Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(5, raw,         Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(6, mip1,        Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setBinding(7, mip2,        Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setPipeline(shaders.waterReflectionApply);
  if(Shaders::options().doMeshShading) {
    cmd.dispatchMeshThreads(maskBlocks);
    } else {
    cmd.draw(nullptr, 0, 3);
    }

  waterRefl.cur         ^= 1;
  waterRefl.valid        = true;
  waterRefl.lastMode     = int32_t(mode);
  waterRefl.lastHalfRes  = halfRes;
  waterRefl.frame++;
  }

void Renderer::drawUnderwater(Encoder<CommandBuffer>& cmd, const WorldView& wview) {
  cmd.setBinding(0, wview.sceneGlobals().uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, zbuffer);
  cmd.setBinding(2, wview.sceneGlobals().waterOptics);
  cmd.setBinding(3, sky.irradianceLut);

  cmd.setPipeline(shaders.underwaterT);
  cmd.draw(nullptr, 0, 3);
  cmd.setPushData(wview.cameraDepth());
  cmd.setPipeline(shaders.underwaterS);
  cmd.draw(nullptr, 0, 3);
  }
