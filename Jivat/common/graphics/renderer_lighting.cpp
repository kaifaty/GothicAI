#include "renderer.h"
#include "resources.h"
#include "renderer_internal.h"
#include "camera.h"
#include "frameprofile.h"
#include "utils/string_frm.h"

using namespace Tempest;

void Renderer::drawShadowMap(Encoder<CommandBuffer>& cmd, uint8_t fId, WorldView& view) {
  FrameProfile::Scope timing(FrameProfile::Zone::EncodeShadows);
  // Clear once at sunset or after recreation. No casters write these maps until sunrise.
  const bool active = view.mainLight().dir().y > Camera::minShadowY;
  if(!active && shadowMapsCleared)
    return;
  shadowMapsCleared = !active;
  for(uint8_t i=0; i<Resources::ShadowLayers; ++i) {
    if(shadowMap[i].isEmpty())
      continue;
    cmd.setDebugMarker(string_frm("ShadowMap #",i));
    cmd.setFramebuffer({}, {shadowMap[i], 0.f, Tempest::Preserve});
    if(active)
      view.drawShadow(cmd,fId,i);
    }
  }

void Renderer::drawShadowResolve(Encoder<CommandBuffer>& cmd, const WorldView& wview,
                                 bool useGrassContactMask, uint32_t grassContactStudy) {
  static bool light = true;
  if(!light)
    return;

  auto& scene = wview.sceneGlobals();
  const bool useOrm = hasActiveOrm();
  const bool wetOrm = hasSynthesizedOrm();
  cmd.setDebugMarker(settings.vsmEnabled ? "DirectSunLight-VSM" : "DirectSunLight");

  struct Push { Vec3 originLwc; float vsmMipBias; uint32_t grassContactStudy; uint32_t useGrassContactMask; };
  const Push push = {scene.originLwc, settings.vsmMipBias, grassContactStudy, useGrassContactMask ? 1u : 0u};
  cmd.setPushData(&push, sizeof(push));
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, activeGbufDiffuse(), Sampler::nearest());
  cmd.setBinding(2, activeGbufNormal(),  Sampler::nearest());
  cmd.setBinding(3, zbuffer,             Sampler::nearest());
  if(useOrm) {
    cmd.setBinding(12, activeGbufOrm(), Sampler::nearest());
    cmd.setBinding(13, (Shaders::options().doMaterialMaps && useGrassContactMask) ? grassContactMask : Resources::fallbackImage(), Sampler::nearest());
    }
  if(!sky.cloudWeather2D.isEmpty())
    cmd.setBinding(14, sky.cloudWeather2D, Sampler::bilinear());
  else
    cmd.setBinding(14, Resources::fallbackBlack(), Sampler::bilinear());
  const RenderPipeline* pso = shadow.directLightPso;
  if(shadow.directLightPso==&shaders.vsmDirectLight) {
    cmd.setBinding(4, vsm.pageTbl);
    cmd.setBinding(6, vsm.pageData);
    if(wetOrm)
      pso = &shaders.vsmDirectLightWet;
    }
  else if(shadow.directLightPso==&shaders.directLightRq) {
    for(size_t r=0; r<Resources::ShadowLayers; ++r) {
      if(shadowMap[r].isEmpty())
        continue;
      cmd.setBinding(4+r, shadowMap[r], Resources::shadowSampler());
      }
    cmd.setBinding(6, scene.rtScene.tlas);
    cmd.setBinding(7, Sampler::bilinear());
    cmd.setBinding(8, scene.rtScene.textures());
    cmd.setBinding(9, scene.rtScene.vbo);
    cmd.setBinding(10,scene.rtScene.ibo);
    cmd.setBinding(11,scene.rtScene.rtDesc);
    if(wetOrm)
      pso = &shaders.directLightRqWet;
    }
  else {
    for(size_t r=0; r<Resources::ShadowLayers; ++r) {
      if(shadowMap[r].isEmpty())
        continue;
      cmd.setBinding(4+r, shadowMap[r], Resources::shadowSampler());
      }
    if(wetOrm)
      pso = (shadow.directLightPso==&shaders.directLightSh) ? &shaders.directLightShWet : &shaders.directLightWet;
    }

  cmd.setPipeline(*pso);
  cmd.draw(nullptr, 0, 3);
  }

void Renderer::drawLights(Encoder<CommandBuffer>& cmd, const WorldView& wview) {
  static bool light = true;
  if(!light)
    return;

  auto& scene   = wview.sceneGlobals();
  const bool useOrm = hasActiveOrm();
  const bool wetOrm = hasSynthesizedOrm();
  cmd.setDebugMarker("Point lights");

  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, activeGbufDiffuse(), Sampler::nearest());
  cmd.setBinding(2, activeGbufNormal(),  Sampler::nearest());
  cmd.setBinding(3, zbuffer,             Sampler::nearest());
  cmd.setBinding(4, wview.lights().lightsSsbo());
  if(useOrm)
    cmd.setBinding(12, activeGbufOrm(), Sampler::nearest());
  for(size_t i=0; i<LightGroup::MaxCookies; ++i)
    cmd.setBinding(13+i, wview.lights().publishedCookie(i), Sampler::bilinear()); // u is the azimuth: it wraps
  const RenderPipeline* pso = lights.directLightPso;
  if(lights.directLightPso==&shaders.lightsVsm || lights.directLightPso==&shaders.lightsVsmHard ||
     lights.directLightPso==&shaders.lightsVsmStochastic || lights.directLightPso==&shaders.lightsVsmProbe) {
    cmd.setBinding(5, vsm.pageTblOmni);
    cmd.setBinding(6, vsm.pageData, Sampler::nearest(ClampMode::ClampToEdge)); // textureGather inside a face block
    if(wetOrm) {
      if(lights.directLightPso==&shaders.lightsVsmHard)
        pso = &shaders.lightsVsmHardWet;
      else if(lights.directLightPso==&shaders.lightsVsmStochastic)
        pso = &shaders.lightsVsmStochasticWet;
      else if(lights.directLightPso==&shaders.lightsVsm)
        pso = &shaders.lightsVsmWet;
      }
    }
  if(lights.directLightPso==&shaders.lightsRq) {
    cmd.setBinding(6, scene.rtScene.tlas);
    cmd.setBinding(7, Sampler::bilinear());
    cmd.setBinding(8, scene.rtScene.textures());
    cmd.setBinding(9, scene.rtScene.vbo);
    cmd.setBinding(10,scene.rtScene.ibo);
    cmd.setBinding(11,scene.rtScene.rtDesc);
    if(wetOrm)
      pso = &shaders.lightsRqWet;
    }
  if(wetOrm && lights.directLightPso==&shaders.lights)
    pso = &shaders.lightsWet;

  auto& ibo  = Resources::cubeIbo();
  struct Push {
    Vec3 originLwc; uint32_t probeMode, probeStamp; float probeNarrow;
    } push = {scene.originLwc, settings.vsmLampMode, 0, settings.vsmLampNarrow};
  if(lights.directLightPso==&shaders.lightsVsmProbe) {
    // the study variant: its counters and a stamp per pixel (light.frag, LampProbe); one frame in 5 s counts
    auto& probe = usesSsboInit(vsm.lampProbe, (16 + size_t(zbuffer.w())*size_t(zbuffer.h()))*sizeof(uint32_t));
    cmd.setBinding(7, probe);
    if(vsm.lampArmed) {
      push.probeStamp = ++vsm.lampStamp==0 ? ++vsm.lampStamp : vsm.lampStamp;
      vsm.lampArmed   = false;
      vsm.lampCounted = true;
      }
    }
  if(lights.directLightPso==&shaders.lightsVsmProbe)
    cmd.setPushData(&push, sizeof(push)); else
    cmd.setPushData(&push.originLwc, sizeof(push.originLwc));
  cmd.setPipeline(*pso);
  cmd.draw(nullptr,ibo, 0,ibo.size(), 0,wview.lights().publishedCount());
  }

void Renderer::prepareSSAO(Encoder<CommandBuffer>& cmd, WorldView& wview) {
  // a frame without SSAO breaks the history
  if(!settings.zCloudShadowScale) {
    ssao.valid = false;
    return;
    }
  // the probes of -gi 1 trace the occlusion of their light themselves: their ambient takes only the short occlusion
  // of what they do not see (graphics/contactao.h, probe_ambient.frag)
  const bool contact = settings.giMethod==GiMethod::Probes;
  if(contact && !ContactAo::enabled()) {
    ssao.valid = false;
    return;
    }
  // ssao: the projection comes from the scene (jittered, as the depth); the push carries the history's reprojection
  struct PushSsao {
    Matrix4x4 reproject;
    uint32_t  frame   = 0;
    uint32_t  reset   = 0;
    uint32_t  fullSet = 0; // the whole set this frame, no history
    uint32_t  flags   = 0; // 1 bench `ssao study 1`, 2 the short sphere over the GI probes
    } push;
  if(!camHistory.continuous)
    ssao.valid = false;
  // both ends with this frame's jitter, as the TAA does: a camera that stands still reads the same texel
  const auto jitter = taa.active ? Taa::jitterMatrix(taa.jitter, uint32_t(zbuffer.w()), uint32_t(zbuffer.h()))
                                 : Matrix4x4::mkIdentity();
  push.reproject = ssao.valid ? Taa::reprojection(camHistory.cur, camHistory.prev, jitter) : Matrix4x4::mkIdentity();
  push.frame     = ssao.frame;
  push.reset     = ssao.valid && settings.ssaoHistory ? 0 : 1;
  push.fullSet   = settings.ssaoHistory ? 0 : 1;
  push.flags     = (benchSsaoStudy & 1u) | (contact ? 2u : 0u);

  auto& device = Resources::device();
  const auto aoSize = effectResolution();
  if(ssao.ssaoBuf.size()!=aoSize || ssao.ssaoBlur.size()!=zbuffer.size() || ssao.depthHalf.size()!=aoSize) {
    Resources::recycle(std::move(ssao.ssaoBuf));
    Resources::recycle(std::move(ssao.ssaoBlur));
    Resources::recycle(std::move(ssao.depthHalf));
    Resources::recycle(std::move(ssao.history[0]));
    Resources::recycle(std::move(ssao.history[1]));
    {
      Device::AsyncComputeSharingScope asyncShared(true);
      ssao.ssaoBuf    = device.image2d(ssao.aoFormat, aoSize);
      ssao.ssaoBlur   = device.image2d(ssao.aoFormat, zbuffer.size());
      ssao.depthHalf  = device.image2d(TextureFormat::R32U, aoSize);
      ssao.history[0] = device.image2d(TextureFormat::RGBA16F, aoSize);
      ssao.history[1] = device.image2d(TextureFormat::RGBA16F, aoSize);
    }
    ssao.valid      = false;
    push.reset      = 1;
    }

  cmd.setFramebuffer({});
  // depth at the SSAO size for the samples of ssao.comp: the full buffer misses the cache under their scatter
  cmd.setDebugMarker("SSAO-depth");
  cmd.setBinding(0, zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(1, ssao.depthHalf);
  cmd.setBinding(2, gbufDiffuse, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPipeline(shaders.ssaoCache);
  cmd.dispatchThreads(ssao.depthHalf.size());

  cmd.setDebugMarker("SSAO");

  cmd.setBinding(0, ssao.ssaoBuf);
  cmd.setBinding(1, wview.sceneGlobals().uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(4, zbuffer,     Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(5, ssao.depthHalf, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(6, ssao.history[ssao.cur^1], Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(7, ssao.history[ssao.cur]);
  cmd.setBinding(8, gbufMotion, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPushData(&push, sizeof(push));
  cmd.setPipeline(shaders.ssao);
  cmd.dispatchThreads(ssao.ssaoBuf.size());
  ssao.valid = true;
  ssao.cur  ^= 1;
  ssao.frame++;

  cmd.setDebugMarker("SSAO-blur");
  cmd.setBinding(0, ssao.ssaoBlur);
  cmd.setBinding(1, wview.sceneGlobals().uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(2, ssao.ssaoBuf, Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setBinding(3, zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPipeline(shaders.ssaoBlur);
  cmd.dispatchThreads(ssao.ssaoBlur.size());
  }

void Renderer::prepareIrradiance(Encoder<CommandBuffer>& cmd, WorldView& wview) {
  auto& scene = wview.sceneGlobals();

  cmd.setDebugMarker("Irradiance");
  cmd.setFramebuffer({});
  cmd.setBinding(0, sky.irradianceLut);
  cmd.setBinding(1, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(2, sky.viewCldLut, sky.sampler);
  cmd.setPipeline(shaders.irradiance);
  cmd.dispatch(1);
  }

void Renderer::readGiStats(uint8_t fId) {
  // the counters this frame slot wrote last time: its fence has been waited for, the buffer is host-visible
  if(!FrameProfile::enabled() || !gi.statsWritten[fId] || gi.stats[fId].isEmpty())
    return;
  uint32_t v[RendererInternal::giStatsCount] = {};
  Resources::device().readBytes(gi.stats[fId], v, sizeof(v));
  FrameProfile::add(FrameProfile::Amount::GiProbesLive,     v[0]);
  FrameProfile::add(FrameProfile::Amount::GiProbesTraced,   v[1]);
  FrameProfile::add(FrameProfile::Amount::GiProbesRelit,    v[2]);
  FrameProfile::add(FrameProfile::Amount::GiProbesIntegrated, v[3]);
  FrameProfile::add(FrameProfile::Amount::GiProbesFromHits, v[4]);
  FrameProfile::add(FrameProfile::Amount::GiProbesFreed,    v[5]);
  gi.statsWritten[fId] = false;
  }
