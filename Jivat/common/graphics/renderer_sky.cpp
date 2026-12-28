#include "renderer.h"
#include "resources.h"
#include <Tempest/Log>

#include "camera.h"
#include "frameprofile.h"

using namespace Tempest;

static float smoothstep(float edge0, float edge1, float x) {
  float t = std::min(std::max((x - edge0) / (edge1 - edge0), 0.f), 1.f);
  return t * t * (3.f - 2.f * t);
  };

static float linearstep(float edge0, float edge1, float x) {
  float t = std::min(std::max((x - edge0) / (edge1 - edge0), 0.f), 1.f);
  return t;
  };

void Renderer::resetSkyFog() {
  auto& device = Resources::device();

  const auto q = settings.zFogRadial ? Quality::VolumetricHQ : Quality::VolumetricLQ;
  const unsigned w = VolumetricLights::gridWidth(Shaders::options().doFogGrid && settings.vsmEnabled && settings.zFogRadial);
  // Toggling VSM changes the volume layout even when fog quality stays HQ.
  if(sky.quality==q && (sky.fogLamps.isEmpty() ? 0u : unsigned(sky.fogLamps.w()))==w)
    return;
  sky.quality = q;

  Resources::recycle(std::move(sky.fogLut3D));
  Resources::recycle(std::move(sky.fogLut3DMs));
  Resources::recycle(std::move(sky.fogLamps));
  Resources::recycle(std::move(sky.fogHistory));
  sky.fogScale = 0.f;

  sky.lutIsInitialized = false;

  switch(sky.quality) {
    case None:
    case VolumetricLQ:
      sky.fogLut3D   = device.image3d(sky.lutRGBAFormat, 160, 90, 64);
      break;
    case VolumetricHQ:
      if(w!=0) {
        const unsigned h = w*9/16;
        sky.fogLut3D   = device.image3d(sky.lutRGBFormat, w,h,128);
        sky.fogLut3DMs = device.image3d(sky.lutRGBAFormat,w,h,128);
        sky.fogLamps   = device.image3d(TextureFormat::RGBA16F,w,h,128);
        sky.fogHistory = device.image3d(TextureFormat::RGBA16F,w,h,128);
        Log::i("render: shared fog grid ",w,"x",h,"x128");
        break;
        }
      // fogLut and oclussion are decupled
      sky.fogLut3D   = device.image3d(sky.lutRGBFormat,  128,64,32);
      sky.fogLut3DMs = device.image3d(sky.lutRGBAFormat, 128,64,32);
      break;
    }
  }

void Renderer::prepareSky(Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview) {
  auto& scene   = wview.sceneGlobals();

  cmd.setDebugMarker("Sky LUT");
  if(!sky.cloudNoiseInitialized && !shaders.cloudShapeGen.isEmpty()) {
    sky.cloudNoiseInitialized = true;
    auto& device = Resources::device();
    sky.cloudShape3D   = device.image3d(TextureFormat::RGBA8, 128, 128, 128);
    sky.cloudDetail3D  = device.image3d(TextureFormat::RGBA8, 32,  32,  32);
    sky.cloudWeather2D = device.image2d(TextureFormat::RGBA8, 256, 256);
    sky.cloudCirrus2D  = device.image2d(TextureFormat::R8,   1024, 1024);

    cmd.setDebugMarker("Cloud-noise-gen");
    cmd.setFramebuffer({});
    cmd.setBinding(0, sky.cloudShape3D);
    cmd.setPipeline(shaders.cloudShapeGen);
    cmd.dispatchThreads(128, 128, 128);

    cmd.setBinding(0, sky.cloudDetail3D);
    cmd.setPipeline(shaders.cloudDetailGen);
    cmd.dispatchThreads(32, 32, 32);

    cmd.setBinding(0, sky.cloudWeather2D);
    cmd.setPipeline(shaders.cloudWeatherGen);
    cmd.dispatchThreads(256, 256);

    cmd.setBinding(0, sky.cloudCirrus2D);
    cmd.setPipeline(shaders.cloudCirrusGen);
    cmd.dispatchThreads(1024, 1024);
    }

  if(!sky.lutIsInitialized) {
    sky.lutIsInitialized = true;

    cmd.setFramebuffer({});
    cmd.setBinding(0, sky.cloudsLut);
    cmd.setBinding(5, *wview.sky().cloudsDay()  .lay[0], Sampler::trillinear());
    cmd.setBinding(6, *wview.sky().cloudsDay()  .lay[1], Sampler::trillinear());
    cmd.setBinding(7, *wview.sky().cloudsNight().lay[0], Sampler::trillinear());
    cmd.setBinding(8, *wview.sky().cloudsNight().lay[1], Sampler::trillinear());
    cmd.setPipeline(shaders.cloudsLut);
    cmd.dispatchThreads(size_t(sky.cloudsLut.w()), size_t(sky.cloudsLut.h()));

    auto sz = Vec2(float(sky.transLut.w()), float(sky.transLut.h()));
    cmd.setFramebuffer({{sky.transLut, Tempest::Discard, Tempest::Preserve}});
    cmd.setBinding(5, *wview.sky().cloudsDay()  .lay[0], Sampler::trillinear());
    cmd.setBinding(6, *wview.sky().cloudsDay()  .lay[1], Sampler::trillinear());
    cmd.setBinding(7, *wview.sky().cloudsNight().lay[0], Sampler::trillinear());
    cmd.setBinding(8, *wview.sky().cloudsNight().lay[1], Sampler::trillinear());
    cmd.setPushData(&sz, sizeof(sz));
    cmd.setPipeline(shaders.skyTransmittance);
    cmd.draw(nullptr, 0, 3);

    sz = Vec2(float(sky.multiScatLut.w()), float(sky.multiScatLut.h()));
    cmd.setFramebuffer({{sky.multiScatLut, Tempest::Discard, Tempest::Preserve}});
    cmd.setBinding(0, sky.transLut, sky.sampler);
    cmd.setPushData(&sz, sizeof(sz));
    cmd.setPipeline(shaders.skyMultiScattering);
    cmd.draw(nullptr, 0, 3);
    }

  auto sz = Vec2(float(sky.viewLut.w()), float(sky.viewLut.h()));
  cmd.setFramebuffer({{sky.viewLut, Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, sky.transLut,     sky.sampler);
  cmd.setBinding(2, sky.multiScatLut, sky.sampler);
  cmd.setBinding(3, sky.cloudsLut,    Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setPushData(&sz, sizeof(sz));
  cmd.setPipeline(shaders.skyViewLut);
  cmd.draw(nullptr, 0, 3);

  sz = Vec2(float(sky.viewCldLut.w()), float(sky.viewCldLut.h()));
  cmd.setFramebuffer({{sky.viewCldLut, Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, sky.viewLut, sky.sampler);
  cmd.setBinding(2, *wview.sky().cloudsDay()  .lay[0], Sampler::trillinear());
  cmd.setBinding(3, *wview.sky().cloudsDay()  .lay[1], Sampler::trillinear());
  cmd.setBinding(4, *wview.sky().cloudsNight().lay[0], Sampler::trillinear());
  cmd.setBinding(5, *wview.sky().cloudsNight().lay[1], Sampler::trillinear());
  cmd.setBinding(6, sky.transLut, sky.sampler);
  if(sky.cloudNoiseInitialized) {
    cmd.setBinding(7,  sky.cloudWeather2D, Sampler::bilinear());
    cmd.setBinding(8,  sky.cloudShape3D,   Sampler::bilinear());
    cmd.setBinding(9,  sky.cloudDetail3D,  Sampler::bilinear());
    cmd.setBinding(10, sky.cloudCirrus2D,  Sampler::bilinear());
    } else {
    cmd.setBinding(7,  Resources::fallbackBlack(),   Sampler::bilinear());
    cmd.setBinding(8,  Resources::fallbackImage3d(), Sampler::bilinear());
    cmd.setBinding(9,  Resources::fallbackImage3d(), Sampler::bilinear());
    cmd.setBinding(10, Resources::fallbackBlack(),   Sampler::bilinear());
    }
  cmd.setPushData(&sz, sizeof(sz));
  cmd.setPipeline(shaders.skyViewCldLut);
  cmd.draw(nullptr, 0, 3);
  }

void Renderer::prepareClouds(Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview) {
  if(!sky.cloudsActiveThisFrame || !sky.cloudNoiseInitialized ||
     shaders.cloudMarch.isEmpty() || shaders.cloudResolve.isEmpty()) {
    sky.cloudValid = false;
    return;
    }

  auto& scene = wview.sceneGlobals();
  const uint32_t hw = std::max(1u, uint32_t(zbuffer.w() + 1) / 2u);
  const uint32_t hh = std::max(1u, uint32_t(zbuffer.h() + 1) / 2u);

  const bool resized = sky.cloudHistory[0].w()!=int(hw) || sky.cloudHistory[0].h()!=int(hh) ||
                       sky.cloudHistory[1].w()!=int(hw) || sky.cloudHistory[1].h()!=int(hh);
  auto  raw   = transientPool.acquire(TextureFormat::RGBA16F, hw, hh, "sky.cloudRaw");
  auto& hist0 = usesAttachment(sky.cloudHistory[0], TextureFormat::RGBA16F, hw, hh);
  auto& hist1 = usesAttachment(sky.cloudHistory[1], TextureFormat::RGBA16F, hw, hh);
  (void)hist0; (void)hist1;

  struct CloudPush {
    int32_t  halfW = 1;
    int32_t  halfH = 1;
    uint32_t frame = 0;
    uint32_t reset = 0;
    };
  const bool resetHist = !sky.cloudValid || resized || !camHistory.continuous;
  const CloudPush push = {int32_t(hw), int32_t(hh), sky.cloudFrame, resetHist ? 1u : 0u};

  // Pass 1: direct half-res volumetric cloud raymarch (early-skips geometry-occluded 2x2 depth blocks).
  cmd.setFramebuffer({{raw.attachment(), Tempest::Discard, Tempest::Preserve}});
  cmd.setDebugMarker("Clouds-march");
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, sky.transLut,       sky.sampler);
  cmd.setBinding(2, sky.viewLut,        sky.sampler);
  cmd.setBinding(3, zbuffer,            Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(4, sky.cloudWeather2D, Sampler::bilinear());
  cmd.setBinding(5, sky.cloudShape3D,   Sampler::bilinear());
  cmd.setBinding(6, sky.cloudDetail3D,  Sampler::bilinear());
  cmd.setBinding(7, sky.cloudCirrus2D,  Sampler::bilinear());
  cmd.setPushData(&push, sizeof(push));
  cmd.setPipeline(shaders.cloudMarch);
  cmd.draw(nullptr, 0, 3);

  // Pass 2: half-res temporal reprojection & valid-sky neighborhood clamp into ping-pong history.
  auto& nextHist = sky.cloudHistory[sky.cloudCur];
  auto& prevHist = sky.cloudHistory[sky.cloudCur^1];
  cmd.setFramebuffer({{nextHist, Tempest::Discard, Tempest::Preserve}});
  cmd.setDebugMarker("Clouds-resolve");
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, raw.attachment(), Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(2, prevHist, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(3, zbuffer,  Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPushData(&push, sizeof(push));
  cmd.setPipeline(shaders.cloudResolve);
  cmd.draw(nullptr, 0, 3);

  sky.cloudCur   ^= 1;
  sky.cloudFrame += 1;
  sky.cloudValid  = true;
  }

void Renderer::drawFog(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview) {
  auto& scene = wview.sceneGlobals();

  const bool hasCloud = sky.cloudsActiveThisFrame && sky.cloudValid && !sky.cloudHistory[sky.cloudCur^1].isEmpty();
  switch(sky.quality) {
    case None:
    case VolumetricLQ: {
      cmd.setBinding(0, sky.fogLut3D, Sampler::bilinear(ClampMode::ClampToEdge));
      cmd.setBinding(1, sky.fogLut3D, Sampler::bilinear(ClampMode::ClampToEdge));
      cmd.setBinding(2, zbuffer, Sampler::nearest()); // NOTE: wanna here depthFetch from gles2
      cmd.setBinding(3, scene.uboGlobal[SceneGlobals::V_Main]);
      if(hasCloud) {
        cmd.setBinding(6, sky.cloudHistory[sky.cloudCur^1], Sampler::nearest(ClampMode::ClampToEdge));
        cmd.setBinding(7, sky.cloudWeather2D,               Sampler::bilinear());
        } else {
        cmd.setBinding(6, Resources::fallbackBlack(), Sampler::nearest(ClampMode::ClampToEdge));
        cmd.setBinding(7, Resources::fallbackBlack(), Sampler::bilinear());
        }
      cmd.setPipeline(shaders.fog);
      break;
      }
    case VolumetricHQ: {
      cmd.setBinding(0, sky.fogLut3D,   Sampler::bilinear(ClampMode::ClampToEdge));
      cmd.setBinding(1, sky.fogLut3DMs, Sampler::bilinear(ClampMode::ClampToEdge));
      cmd.setBinding(2, zbuffer,        Sampler::nearest());
      cmd.setBinding(3, scene.uboGlobal[SceneGlobals::V_Main]);
      cmd.setBinding(4, sky.occlusionLut);
      if(hasCloud) {
        cmd.setBinding(6, sky.cloudHistory[sky.cloudCur^1], Sampler::nearest(ClampMode::ClampToEdge));
        cmd.setBinding(7, sky.cloudWeather2D,               Sampler::bilinear());
        } else {
        cmd.setBinding(6, Resources::fallbackBlack(), Sampler::nearest(ClampMode::ClampToEdge));
        cmd.setBinding(7, Resources::fallbackBlack(), Sampler::bilinear());
        }
      // under GI with the sky seen from the camera (renderer_fogsky.cpp); the pipeline as before elsewhere
      const bool skyVis = fogSkyActive() && !scene.rtScene.tlas.isEmpty();
      cmd.setPipeline(skyVis ? shaders.fog3dHQSky : shaders.fog3dHQ);
      break;
      }
    }
  cmd.draw(nullptr, 0, 3);
  }

void Renderer::drawSunMoon(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview) {
  drawSunMoon(cmd, wview, false);
  drawSunMoon(cmd, wview, true);
  }

void Renderer::drawSunMoon(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview, bool isSun) {
  auto& scene = wview.sceneGlobals();
  auto& sun   = wview.sky().sunLight();
  auto  m     = scene.viewProject();
  auto  d     = sun.dir();

  if(!isSun) {
    // fixed pos for now
    d = Vec3::normalize({-1,1,0});
    }

  auto  dx = d;
  float w  = 0;
  m.project(dx.x, dx.y, dx.z, w);

  if(dx.z<=0)
    return;

  struct Push {
    Tempest::Vec2      pos;
    Tempest::Vec2      size;
    Tempest::Vec3      sunDir;
    float              GSunIntensity = 0;
    Tempest::Matrix4x4 viewProjectInv;
    uint32_t           isSun = 0;
    } push;
  push.pos     = Vec2(dx.x,dx.y)/dx.z;
  push.size.x  = 2.f/float(zbuffer.w());
  push.size.y  = 2.f/float(zbuffer.h());

  const float GSunIntensity  = wview.sky().sunIntensity();
  const float GMoonIntensity = wview.sky().moonIntensity();

  const float scale          = internalResolutionScale();
  const float sunSize        = settings.sunSize  * scale;
  const float moonSize       = settings.moonSize * scale;
  const float intencity      = isSun ? 0.07f : 0.4f;

  push.size          *= isSun ? sunSize : (moonSize*0.25f);
  push.GSunIntensity  = isSun ? (GSunIntensity*intencity) : (GMoonIntensity*intencity);
  push.isSun          = isSun ? 1 : 0;
  push.sunDir         = d;
  push.viewProjectInv = scene.viewProjectLwcInv();

  // HACK
  if(isSun) {
    float day = sun.dir().y;
    float stp = linearstep(-0.07f, 0.03f, day);
    push.GSunIntensity *= stp*stp*4.f;
    } else {
    push.GSunIntensity *= wview.sky().isNight();
    }
  // push.GSunIntensity *= exposure;

  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, isSun ? wview.sky().sunImage() : wview.sky().moonImage());
  cmd.setBinding(2, sky.transLut, sky.sampler);
  cmd.setBinding(3, sky.viewCldLut, sky.sampler);
  cmd.setPushData(push);
  cmd.setPipeline(shaders.sun);
  cmd.draw(nullptr, 0, 6);
  }

void Renderer::drawSky(Encoder<CommandBuffer>& cmd, const WorldView& wview) {
  auto& scene = wview.sceneGlobals();

  cmd.setDebugMarker("Sky");
  auto& skyShader = sky.quality==VolumetricLQ ? shaders.sky : shaders.skySep;
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, sky.transLut,     sky.sampler);
  cmd.setBinding(2, sky.multiScatLut, sky.sampler);
  cmd.setBinding(3, sky.viewLut,      sky.sampler);
  cmd.setBinding(4, sky.fogLut3D,     Sampler::bilinear(ClampMode::ClampToEdge));
  if(sky.quality!=VolumetricLQ)
    cmd.setBinding(5, sky.fogLut3DMs, Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setBinding(6, *wview.sky().cloudsDay()  .lay[0], Sampler::trillinear());
  cmd.setBinding(7, *wview.sky().cloudsDay()  .lay[1], Sampler::trillinear());
  cmd.setBinding(8, *wview.sky().cloudsNight().lay[0], Sampler::trillinear());
  cmd.setBinding(9, *wview.sky().cloudsNight().lay[1], Sampler::trillinear());
  if(sky.cloudsActiveThisFrame && sky.cloudValid && !sky.cloudHistory[sky.cloudCur^1].isEmpty())
    cmd.setBinding(10, sky.cloudHistory[sky.cloudCur^1], Sampler::nearest(ClampMode::ClampToEdge));
  else
    cmd.setBinding(10, Resources::fallbackBlack(), Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPipeline(skyShader);
  cmd.draw(nullptr, 0, 3);
  }

Size Renderer::fogMaskResolution() const {
  auto size = effectResolution();
  if(!sky.fogLamps.isEmpty())
    size.h *= 2; // Two stacked R32U planes, one bit per solar interval.
  return size;
  }

// Shared by the atmospheric volume and local lamps. Zero scale disables the map.
static Vec4 bindFogShore(Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview, bool grid) {
  auto& shore = wview.waterShore();
  const bool active = grid && shore.active();
  cmd.setBinding(7, active ? shore.texture() : Resources::fallbackBlack(), Sampler::nearest(ClampMode::ClampToEdge));
  const auto& p = shore.params();
  return Vec4(p.originX,p.originZ,active ? p.invExtent : 0.f,0.f);
  }

void Renderer::prepareFog(Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview) {
  auto& scene  = wview.sceneGlobals();

  cmd.setDebugMarker("Fog-LUTs");
  {
    auto& shader = sky.quality==VolumetricLQ ? shaders.fogViewLut3d : shaders.fogViewLutSep;
    cmd.setFramebuffer({});
    cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
    cmd.setBinding(1, sky.transLut,     sky.sampler);
    cmd.setBinding(2, sky.multiScatLut, sky.sampler);
    cmd.setBinding(3, sky.cloudsLut,    Sampler::bilinear(ClampMode::ClampToEdge));
    cmd.setBinding(4, sky.fogLut3D,     Sampler::bilinear(ClampMode::ClampToEdge));
    if(sky.quality==VolumetricHQ)
      cmd.setBinding(5, sky.fogLut3DMs);
    auto density = bindFogShore(cmd, wview, !sky.fogLamps.isEmpty());
    density.w = std::max(0.f, benchVolumetricScale-1.f)*VolumetricLights::DefaultDensity;
    cmd.setPushData(density);
    cmd.setPipeline(shader);
    cmd.dispatchThreads(uint32_t(sky.fogLut3D.w()), uint32_t(sky.fogLut3D.h()));
    }

  const bool sunActive = wview.mainLight().dir().y > Camera::minShadowY;
  if(settings.vsmEnabled && !settings.pathTraceEnabled && sky.quality==VolumetricHQ && sunActive) {
    cmd.setFramebuffer({});
    cmd.setDebugMarker("VSM-epipolar-fog");
    cmd.setBinding(0, epipolar.epTrace);
    cmd.setBinding(1, wview.sceneGlobals().uboGlobal[SceneGlobals::V_Main]);
    cmd.setBinding(2, epipolar.epipoles);
    cmd.setBinding(3, vsm.pageTbl);
    cmd.setBinding(4, vsm.pageData);
    cmd.setPipeline(shaders.vsmFogShadow);
    cmd.dispatchThreads(epipolar.epTrace.size());
    }

  // the fog of translucent surfaces under GI reads the same bits (main.frag, fogOwnDepth)
  wview.setFogOcclusion(sky.quality==VolumetricHQ ? &usesImage2d(sky.occlusionLut, TextureFormat::R32U, fogMaskResolution()) : nullptr);

  switch(sky.quality) {
    case None:
    case VolumetricLQ:
      break;
    case VolumetricHQ: {
      auto& occlusionLut = usesImage2d(sky.occlusionLut, TextureFormat::R32U, fogMaskResolution());
      cmd.setDebugMarker("Fog-occlusion");
      const uint32_t words = sky.fogLamps.isEmpty() ? 1u : 2u;
      if(settings.vsmEnabled && !settings.pathTraceEnabled && sunActive) {
        cmd.setFramebuffer({});
        cmd.setBinding(0, occlusionLut);
        cmd.setBinding(1, epipolar.epTrace);
        cmd.setBinding(2, wview.sceneGlobals().uboGlobal[SceneGlobals::V_Main]);
        cmd.setBinding(3, epipolar.epipoles);
        cmd.setBinding(4, zbuffer);
        cmd.setPushData(words);
        cmd.setPipeline(shaders.fogEpipolarOcclusion);
        cmd.dispatchThreads(effectResolution());
        } else {
        // drawShadowMap cleared the map and drew nothing: the mask follows from the clear value alone
        const bool emptyMap = !sunActive;
        cmd.setFramebuffer({});
        cmd.setBinding(2, zbuffer, Sampler::nearest());
        cmd.setBinding(3, scene.uboGlobal[SceneGlobals::V_Main]);
        cmd.setBinding(4, occlusionLut);
        if(!emptyMap)
          cmd.setBinding(5, shadowMap[1], Resources::shadowSampler());
        cmd.setPushData(words);
        cmd.setPipeline(emptyMap ? shaders.fogOcclusionEmpty : shaders.fogOcclusion);
        cmd.dispatchThreads(effectResolution());
        }
      break;
      }
    }
  }

void Renderer::prepareEpipolar(Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview) {
  const bool doVolumetricFog = sky.quality!=VolumetricLQ;
  if(!doVolumetricFog || !settings.vsmEnabled || !(wview.mainLight().dir().y > Camera::minShadowY))
    return;

  auto& scene  = wview.sceneGlobals();

  auto& epTrace      = usesImage2d(epipolar.epTrace,  TextureFormat::R16,  1024, 2*1024);
  auto& epipoles     = usesSsbo   (epipolar.epipoles, shaders.fogEpipolarVsm.sizeofBuffer(3, size_t(epipolar.epTrace.h())));
  auto& occlusionLut = usesImage2d(sky.occlusionLut, TextureFormat::R32U, fogMaskResolution());

  cmd.setDebugMarker("Fog-epipolar");
  cmd.setFramebuffer({});
  cmd.setBinding(0, occlusionLut);
  cmd.setBinding(1, epTrace);
  cmd.setBinding(2, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(3, epipoles);
  cmd.setBinding(4, zbuffer);
  cmd.setPipeline(shaders.fogEpipolarVsm);
  cmd.dispatch(uint32_t(epTrace.h()));
  }

void Renderer::prepareExposure(Encoder<CommandBuffer>& cmd, WorldView& wview) {
  FrameProfile::Scope timing(FrameProfile::Zone::EncodePost);
  auto& scene = wview.sceneGlobals();

  auto sunDir = wview.sky().sunLight().dir();
  struct Push {
    float baseL        = 0.0;
    float sunOcclusion = 1.0;
    };
  Push push;
  push.sunOcclusion = smoothstep(0.0f, 0.01f, sunDir.y);

  static float override = 0;
  static float add      = 1.5f;
  if(override>0)
    push.baseL = override;
  push.baseL += add;

  cmd.setDebugMarker("Exposure");
  cmd.setFramebuffer({});
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, sky.viewCldLut, sky.sampler);
  cmd.setBinding(2, sky.transLut,   Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setBinding(3, sky.cloudsLut,  Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setBinding(4, sky.irradianceLut);
  cmd.setPushData(&push, sizeof(push));
  cmd.setPipeline(shaders.skyExposure);
  cmd.dispatch(1);
  }

void Renderer::drawLightFog(Encoder<CommandBuffer>& cmd, const WorldView& wview) {
  const float previousScale = sky.fogScale;
  sky.fogScale = 0.f; // Any skipped pass breaks temporal continuity.
  const bool enabled = (benchVolumetricLights >= 0) ? (benchVolumetricLights != 0) : settings.volumetricLightsEnabled;
  if(!enabled || captureLandscapeDepth || settings.pathTraceEnabled)
    return;

  const size_t lightCount = wview.lights().publishedCount();
  if(lightCount == 0 || shaders.lightVolApply.isEmpty())
    return;

  const float scaleMul = (benchVolumetricLights >= 0) ? benchVolumetricScale : 1.f;
  if(scaleMul <= 1e-4f)
    return;

  auto& scene = wview.sceneGlobals();
  // Prefer VSM omni shadow maps when active (L2-cached 1-tap lookup + instant hidden-room culling via pageTblOmni);
  // fall back to hardware ray query when VSM is off, or depth-only fallback on Metal/non-RT.
  const bool useVsm = settings.vsmEnabled && !shaders.lightVolVsm.isEmpty();
  const bool useRt  = !useVsm && Shaders::options().doRayQuery && !scene.rtScene.tlas.isEmpty() && !shaders.lightVolRt.isEmpty();

  const RenderPipeline* marchPso = useVsm ? &shaders.lightVolVsm
                                 : useRt  ? &shaders.lightVolRt
                                          : &shaders.lightVol;
  if(marchPso->isEmpty())
    return;

  const float sunY     = wview.sky().sunLight().dir().y;
  const float nightMix = 1.f - VolumetricLights::smoothstep(-0.04f, 0.24f, sunY);
  const float wetAir   = std::clamp(std::max(wet.state.rainIntensity, wet.state.wetness * 0.65f), 0.f, 1.f);

  VolumetricLights::MarchPush mpush;
  mpush.originLwc = scene.originLwc;
  mpush.baseScale = VolumetricLights::DefaultDensity * scaleMul;
  mpush.mieG      = VolumetricLights::DefaultMieG;
  mpush.nightMix  = nightMix;
  mpush.wetAir    = wetAir;
  mpush.flags     = (useRt ? VolumetricLights::FlagHasRt : 0u) |
                    (useVsm ? VolumetricLights::FlagHasVsm : 0u);

  // Both paths composite after eye metering with the same energy knee.
  VolumetricLights::ApplyPush apush;
  apush.knee   = VolumetricLights::DefaultKnee;
  apush.maxLum = VolumetricLights::DefaultMaxLum;
  apush.gain   = 1.f;
  auto apply = [&](const auto& volume, const RenderPipeline& pipeline, const Sampler& sampler) {
    cmd.setFramebuffer({{sceneLinear, Tempest::Preserve, Tempest::Preserve}});
    cmd.setDebugMarker("LightFog-apply");
    cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
    cmd.setBinding(1, volume, sampler);
    cmd.setBinding(2, zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
    cmd.setPushData(&apush, sizeof(apush));
    cmd.setPipeline(pipeline);
    cmd.draw(nullptr, 0, 3);
    };

  if(!sky.fogLamps.isEmpty()) {
    mpush.flags = uint32_t(lightCount);
    cmd.setFramebuffer({});
    cmd.setDebugMarker("LightFog-grid");
    cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
    cmd.setBinding(1, sky.fogLut3DMs, Sampler::nearest(ClampMode::ClampToEdge));
    cmd.setBinding(2, sky.fogLamps);
    cmd.setBinding(3, sky.fogHistory, Sampler::nearest(ClampMode::ClampToEdge));
    cmd.setBinding(4, wview.lights().lightsSsbo());
    cmd.setBinding(5, vsm.pageTblOmni);
    cmd.setBinding(6, vsm.pageData, Sampler::nearest(ClampMode::ClampToEdge));
    for(size_t i=0; i<LightGroup::MaxCookies; ++i)
      cmd.setBinding(13+i, wview.lights().publishedCookie(i), Sampler::bilinear());
    struct GridPush {
      VolumetricLights::MarchPush march;
      Vec4 shore;
      } gridPush = {mpush, bindFogShore(cmd, wview, true)};
    // Compare the unjittered cameras. A moving view uses full current samples.
    const auto& c = camHistory.cur;
    const auto& p = camHistory.prev;
    if(previousScale==scaleMul && camHistory.continuous && c.origin==p.origin &&
       c.proj==p.proj && c.viewLwc==p.viewLwc)
      gridPush.shore.w = 1.f + float(sky.fogFrame & 1u);
    cmd.setPushData(gridPush);
    cmd.setPipeline(shaders.lightGrid);
    cmd.dispatchThreads(uint32_t(sky.fogLamps.w()), uint32_t(sky.fogLamps.h()));
    apply(sky.fogLamps, shaders.lightGridApply, Sampler::bilinear(ClampMode::ClampToEdge));
    std::swap(sky.fogLamps, sky.fogHistory);
    sky.fogScale = scaleMul;
    ++sky.fogFrame;
    return;
    }

  // Quarter-res volumetric scattering buffer (e.g. 640x360 at 1440p) paired with full-res depth-guided
  // joint-bilateral upsample in light_vol_apply.frag: 4x faster march with razor-sharp full-res silhouettes.
  const uint32_t vw = std::max(1u, uint32_t(zbuffer.w() + 3) / 4u);
  const uint32_t vh = std::max(1u, uint32_t(zbuffer.h() + 3) / 4u);
  auto volLight = transientPool.acquire(TextureFormat::RGBA16F, vw, vh, "sky.volLight");

  // Pass 1: Quarter-res additive equi-angular raymarch over frustum-culled point-light volumes.
  cmd.setFramebuffer({{volLight.attachment(), Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve}});
  cmd.setDebugMarker("LightFog-march");
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(3, zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(4, wview.lights().lightsSsbo());
  if(useRt) {
    cmd.setBinding(6, scene.rtScene.tlas);
    } else if(useVsm) {
    cmd.setBinding(5, vsm.pageTblOmni);
    cmd.setBinding(6, vsm.pageData, Sampler::nearest(ClampMode::ClampToEdge));
    }
  for(size_t i = 0; i < LightGroup::MaxCookies; ++i)
    cmd.setBinding(13 + i, wview.lights().publishedCookie(i), Sampler::bilinear());
  cmd.setPushData(&mpush, sizeof(mpush));
  cmd.setPipeline(*marchPso);
  auto& ibo = Resources::cubeIbo();
  cmd.draw(nullptr, ibo, 0, ibo.size(), 0, lightCount);

  apply(volLight.attachment(), shaders.lightVolApply, Sampler::nearest(ClampMode::ClampToEdge));
  }
