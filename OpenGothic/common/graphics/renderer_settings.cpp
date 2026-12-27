#include "renderer.h"
#include "resources.h"
#include "settings.h"
#include "gameservices.h"

#include <Tempest/Log>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

#include "graphics/foliagewind.h"
#include "graphics/watermaterial.h"
#include "graphics/grass/grassauto.h"
#include "graphics/grass/grassparams.h"
#include "graphics/clothgpu.h"
#include "graphics/pfx/firehaze.h"
#include "graphics/pfx/gpuparticles.h"
#include "graphics/clusterpagepool.h"
#include "graphics/visbuffer.h"

using namespace Tempest;

uint32_t Renderer::benchVsmLampSides      = 0;
uint32_t Renderer::benchVsmStudy          = 0;
uint32_t Renderer::benchSsaoStudy         = 0;
bool     Renderer::benchClusterLodMask    = false;
int32_t  Renderer::benchTonemapMode       = -1;
int32_t  Renderer::benchReflectionsMode   = -1;
int32_t  Renderer::benchGradingMode       = -1;
int32_t  Renderer::benchDofMode           = -1;
float    Renderer::benchDofFocusCm        = 0.f;
float    Renderer::benchDofStrength       = 1.f;
int32_t  Renderer::benchSkinSss           = -1;
float    Renderer::benchSkinSssWidthCm    = SkinSss::DefaultWidthCm;
float    Renderer::benchSkinSssStrength   = SkinSss::DefaultStrength;
float    Renderer::benchRain              = -1.f;
float    Renderer::benchWetness           = -1.f;
int32_t  Renderer::benchParallax          = -1;
float    Renderer::benchParallaxScaleMul  = 1.f;
int32_t  Renderer::benchVolumetricLights  = -1;
float    Renderer::benchVolumetricScale   = 1.f;
int32_t  Renderer::benchVolumetricClouds  = -1;
float    Renderer::benchCloudCoverage     = -1.f;
int32_t  Renderer::benchWaterShore        = -1;
int32_t  Renderer::benchWaterfalls        = -1;
int32_t  Renderer::benchWaterfallFlipbook = -1;
int32_t  Renderer::benchRiverFlow         = -1;
int32_t  Renderer::benchWaterSolver       = -1;

void Renderer::setupCoreAndWindSettings() {
  settings.zEnvMappingEnabled = ::Settings::getI("ENGINE","zEnvMappingEnabled")!=0;
  settings.zCloudShadowScale  = ::Settings::getI("ENGINE","zCloudShadowScale") !=0;
  // SSAO and the fog shadow mask cost ~15 ms a frame at 3456x1918 on an M1 Pro (docs/performance.md):
  // both are traced at half resolution, the depth-aware blur brings SSAO back to full size
  settings.halfResAoFog       = ::Settings::getI("INTERNAL","halfResAoFog")!=0;
  settings.zFogRadial         = ::Settings::getI("RENDERER_D3D","zFogRadial")!=0;
  {
    // wind
    settings.zWindEnabled = ::Settings::getI("ENGINE","zWindEnabled")!=0;

    const float period  = ::Settings::getF("ENGINE","zWindCycleTime");
    const float periodV = ::Settings::getF("ENGINE","zWindCycleTimeVar");
    settings.windPeriod = uint64_t((period+periodV)*1000.f);
    if(settings.windPeriod<=0) {
      settings.windPeriod   = 1;
      settings.zWindEnabled = false;
      }
  }
  }

void Renderer::setupVsmLampSettings() {
  // VSM lamps: objects nearer than this to the light along its cube face's axis (its own basket, lantern frame or
  // candle holder) cast no shadow: they are clipped away from the lamp's faces (main.vert), so a wall behind them still
  // shadows; the world mesh keeps the projection's near plane alone. 0 or unset: 30 cm. With the light in its flame a
  // brazier's basket is within it; a man by a torch or a candle on a table still casts a shadow (80 cm took that away)
  settings.vsmLampNearCm      = ::Settings::getF("INTERNAL","vsmLampNearCm");
  if(settings.vsmLampNearCm<=0)
    settings.vsmLampNearCm = 30;
  // The light near a lamp (light.frag), in units of the lamp's light at its range: as it was up to 0.4 of this limit,
  // then it bends over and never passes it, so a wall 40 cm from a torch keeps its texture and the flame reads on it.
  // OPENGOTHIC_LAMP_KNEE=0 gives the bare inverse square back (100 times the light at the range there, a white spot)
  if(const char* env = std::getenv("OPENGOTHIC_LAMP_KNEE"))
    settings.lampNearKnee = std::max(0.f, float(std::atof(env)));
  // VSM lamps: which sides of a surface go into a lamp's cube faces (main.vert, meshShader): 1 the side away from the
  // light alone (before 2026-11-10: a one-sided floor or wall lit by the lamp let its light through), 2 both sides of
  // the world mesh alone (2026-11-10), 3 both sides of objects too (0 or unset; since 2026-11-11: a one-sided object
  // lit by the lamp, a carpet, a fireplace's hood, a net, let its light through).
  // OPENGOTHIC_VSM_LAMP_SIDES=1|2|3 (test benches) wins over the ini; without mesh shaders always 1
  // (reports/render-features/2026-11-10-lamp-one-sided, reports/render-features/2026-11-11-lamp-objects-two-sided)
  {
    const char* env = std::getenv("OPENGOTHIC_VSM_LAMP_SIDES");
    const int   v   = env!=nullptr ? std::atoi(env) : ::Settings::getI("INTERNAL","vsmLampSides");
    settings.vsmLampSides = uint32_t(v>=1 && v<=3 ? v : 3);
  }
  // OPENGOTHIC_VSM_STUDY=<bits>: the bench command `vsm study` from the environment, so one binary measures what the
  // shadow test on a mesh's facets costs (reports/render-features/2026-11-11-facet-shards): 1 the sun reads the
  // facet's plane over one pixel and 2 the lamps keep it on facets edge-on to them, both as before 2026-11-11; 16 the
  // lamps' first search without the point's own texels, as before 2026-11-14. The command wins while a scenario runs.
  if(const char* env = std::getenv("OPENGOTHIC_VSM_STUDY")) {
    const int v = std::atoi(env);
    benchVsmStudy = uint32_t(v<0 ? 0 : (v>63 ? 63 : v));
    Log::i("vsm: study bits = ", benchVsmStudy, " by OPENGOTHIC_VSM_STUDY");
    }
  // OPENGOTHIC_SSAO_STUDY=<bits>: the bench command `ssao study` from the environment, for a whole run (one binary
  // measures both sides, reports/engine/2026-11-13-ssao-behind-camera). The command wins while a scenario runs.
  if(const char* env = std::getenv("OPENGOTHIC_SSAO_STUDY")) {
    const int v = std::atoi(env);
    benchSsaoStudy = uint32_t(v<0 ? 0 : (v>3 ? 3 : v));
    Log::i("ssao: study bits = ", benchSsaoStudy, " by OPENGOTHIC_SSAO_STUDY");
    }

  // VSM lamps: 0 hard (one gather), 1 soft PCSS, 2 MegaLights stochastic soft (2-4 gathers under TAA).
  // OPENGOTHIC_VSM_LAMP_STOCHASTIC=0|1 and OPENGOTHIC_VSM_LAMP_SOFT=0|1|2 win over [INTERNAL] vsmLampSoft;
  // study switches (OPENGOTHIC_VSM_LAMP*, OPENGOTHIC_VSM_STATS) take the study shader whatever this says.
  {
#if defined(__APPLE__)
    constexpr bool appleDefault = true;
    VsmLampShadow::Mode iniMode = VsmLampShadow::Mode::Stochastic;
#else
    constexpr bool appleDefault = false;
    VsmLampShadow::Mode iniMode = VsmLampShadow::Mode::Pcss;
#endif
    const auto iniStr = ::Settings::getS("INTERNAL", "vsmLampSoft");
    if(!iniStr.empty())
      VsmLampShadow::parseMode(iniStr, iniMode);
    const char* src = nullptr;
    settings.vsmLampSoft = VsmLampShadow::resolveMode(iniMode,
                                                      std::getenv("OPENGOTHIC_VSM_LAMP_SOFT"),
                                                      std::getenv("OPENGOTHIC_VSM_LAMP_STOCHASTIC"),
                                                      appleDefault, &src);
    static int logged = -1;
    if(settings.vsmEnabled && logged!=int(settings.vsmLampSoft)) {
      logged = int(settings.vsmLampSoft);
      Log::i("vsm: lamp shadows = ", VsmLampShadow::modeName(settings.vsmLampSoft), src);
      }
  }
  }

void Renderer::setupDisplayAndSkySizeSettings() {
  settings.zVidBrightness     = ::Settings::getF("VIDEO","zVidBrightness");
  settings.zVidContrast       = ::Settings::getF("VIDEO","zVidContrast");
  settings.zVidGamma          = ::Settings::getF("VIDEO","zVidGamma");

  settings.sunSize            = ::Settings::getF("SKY_OUTDOOR","zSunSize");
  settings.moonSize           = ::Settings::getF("SKY_OUTDOOR","zMoonSize");
  if(settings.sunSize<=1)
    settings.sunSize = 200;
  if(settings.moonSize<=1)
    settings.moonSize = 400;

  settings.vidResIndex    = ::Settings::getF("INTERNAL","vidResIndex");
  // MetalFX spatial upscaling of reduced internal resolution; Lanczos in the tonemapping pass otherwise
  settings.spatialUpscale = ::Settings::getI("INTERNAL","spatialUpscale")!=0 &&
                            Resources::device().properties().spatialUpscale;
  }

void Renderer::setupTaaAndMotionSettings() {
  // temporal AA by the camera (docs/graphics-plan.md, step 1a), on by default: -taa 0 or [INTERNAL] taa=0 turn it
  // off and bring back CMAA2; OPENGOTHIC_TAA=0|1 (test benches) overrides both
  {
    bool taa = ::Settings::options().taa && ::Settings::getI("INTERNAL","taa")!=0;
    if(const char* e = std::getenv("OPENGOTHIC_TAA"))
      taa = std::string_view(e)!="0";
    settings.taaEnabled = taa && Resources::device().properties().hasAttachFormat(TextureFormat::RGBA16F);
    // the sharpening after the resolve (RCAS) and the mip bias of the main view's material textures:
    // the history averages the jittered samples, which softens; OPENGOTHIC_TAA_SHARPNESS, OPENGOTHIC_TAA_MIP_BIAS
    // (test benches) override
    settings.taaSharpness = ::Settings::getF("INTERNAL","taaSharpness");
    if(const char* e = std::getenv("OPENGOTHIC_TAA_SHARPNESS"))
      settings.taaSharpness = std::strtof(e, nullptr);
    settings.taaSharpness = std::clamp(settings.taaSharpness, 0.f, 1.f);
    settings.taaMipBias   = -0.5f;
    if(const char* e = std::getenv("OPENGOTHIC_TAA_MIP_BIAS"))
      settings.taaMipBias = std::clamp(std::strtof(e, nullptr), -2.f, 0.f);
    static int logged = -1;
    if(logged!=int(settings.taaEnabled)) {
      logged = int(settings.taaEnabled);
      Log::i("render: taa = ", logged, ", sharpness = ", settings.taaSharpness, ", mip bias = ", settings.taaMipBias);
      }
  }
  // motion vectors of objects (graphics plan 1b, reports/render-features/2026-11-10-motion-vectors), on by default:
  // -mv 0 or [INTERNAL] motionVectors=0 turn them off, OPENGOTHIC_MOTION_VECTORS=0|1 (test benches) overrides
  // both. OPENGOTHIC_MOTION_VIEW=1 shows the vectors in place of the frame
  {
    bool mv = ::Settings::options().motionVectors>=0 ? ::Settings::options().motionVectors!=0
                                                 : ::Settings::getI("INTERNAL","motionVectors")!=0;
    if(const char* e = std::getenv("OPENGOTHIC_MOTION_VECTORS"))
      mv = std::string_view(e)!="0";
    settings.motionVectors = mv;
    settings.motionView    = false;
    if(const char* e = std::getenv("OPENGOTHIC_MOTION_VIEW"))
      settings.motionView = std::string_view(e)!="0";
    settings.motionViewPx = 2;
    if(const char* e = std::getenv("OPENGOTHIC_MOTION_VIEW_PX"))
      settings.motionViewPx = std::max(std::strtof(e, nullptr), 1e-6f);
    static int logged = -1;
    if(logged!=int(settings.motionVectors)) {
      logged = int(settings.motionVectors);
      Log::i("render: motion vectors = ", logged, settings.motionView ? ", view = 1" : "");
      }
  }
  // the TAA reactive mask (graphics plan 1v, reports/render-features/2026-11-10-taa-reactive), on by default:
  // [INTERNAL] taaReactive=0 turns it off, OPENGOTHIC_TAA_REACTIVE=0|1 (test benches) overrides it.
  // OPENGOTHIC_TAA_REACTIVE_VIEW=1 shows the mask in place of the frame; _MAX and _LREF tune it on a stand
  {
    bool on = ::Settings::getI("INTERNAL","taaReactive")!=0;
    if(const char* e = std::getenv("OPENGOTHIC_TAA_REACTIVE"))
      on = std::string_view(e)!="0";
    settings.taaReactive     = on;
    settings.taaReactiveView = false;
    if(const char* e = std::getenv("OPENGOTHIC_TAA_REACTIVE_VIEW"))
      settings.taaReactiveView = std::string_view(e)!="0";
    settings.taaReactiveMax = 0.9f;
    if(const char* e = std::getenv("OPENGOTHIC_TAA_REACTIVE_MAX"))
      settings.taaReactiveMax = std::clamp(std::strtof(e, nullptr), 0.f, 1.f);
    settings.taaReactiveLref = 0.25f;
    if(const char* e = std::getenv("OPENGOTHIC_TAA_REACTIVE_LREF"))
      settings.taaReactiveLref = std::max(std::strtof(e, nullptr), 1e-4f);
    static int logged = -1;
    if(logged!=int(settings.taaReactive)) {
      logged = int(settings.taaReactive);
      Log::i("render: taa reactive = ", logged, ", max = ", settings.taaReactiveMax, ", lref = ",
             settings.taaReactiveLref, settings.taaReactiveView ? ", view = 1" : "");
      }
  }
  }

void Renderer::setupWorldFxSwitches() {
  // Living foliage (reports/engine/2026-11-14-living-foliage), on by default: [INTERNAL] foliage=0 turns it off,
  // OPENGOTHIC_FOLIAGE=0|wind|light|1 (test benches) overrides it. Read where the buckets are filled (DrawBuckets)
  {
    FoliageWind::setSwitch(::Settings::getI("INTERNAL","foliage")!=0);
    static int logged = -1;
    if(logged!=int(FoliageWind::enabled())) {
      logged = int(FoliageWind::enabled());
      Log::i("render: foliage = ", logged, " (1 wind, 2 light, 3 both)");
      }
  }
  // Water & waterfall v2 (reports/engine/2026-12-waterfall-st-flip): [INTERNAL] waterV2=0 or OPENGOTHIC_WATER_V2=0
  // restores legacy water/waterfall classification and rendering.
  {
    WaterMaterial::syncSetting(::Settings::getI("INTERNAL","waterV2")!=0);
    static int logged = -1;
    if(logged!=int(WaterMaterial::enabled())) {
      logged = int(WaterMaterial::enabled());
      Log::i("render: waterV2 = ", logged);
      }
  }
  // The grass round the camera (reports/engine/2026-11-14-grass-system): [INTERNAL] grass=0|1|2, 2 by default;
  // OPENGOTHIC_GRASS=0|1|2|ground (test benches) overrides it. Read where the buckets are filled and by WorldView
  {
    Grass::setSwitch(::Settings::getI("INTERNAL","grass"));
    Grass::setAutoSwitch(::Settings::getI("INTERNAL","grassAuto")!=0,
                         ::Settings::getI("INTERNAL","grassBend")!=0);
    static int logged = -1;
    const auto sw = Grass::enabled();
    const int  code = int(sw.mode)*8 + int(sw.blades)*4 + int(Grass::autoEnabled())*2 + int(Grass::bendEnabled());
    if(logged!=code) {
      logged = code;
      Log::i("render: grass = ", int(sw.mode), (sw.blades || sw.mode==Grass::Off) ? "" : " (the ground only)",
             ", auto = ", int(Grass::autoEnabled()), ", bend = ", int(Grass::bendEnabled()));
      }
    GpuPfx::setSwitch(::Settings::getI("INTERNAL","gpuParticles")!=0);
    ClothGpuCfg::setSwitch(::Settings::getI("INTERNAL","clothGpu")!=0);
    ElementalCfg::setSwitch(::Settings::getI("INTERNAL","elementalField")!=0);
    FireHaze::setSwitch(::Settings::getI("INTERNAL","fireHaze")!=0);
  }
  // SSAO over frames (reports/engine/2026-11-08-ssao-temporal), on by default: OPENGOTHIC_SSAO_HISTORY=0 traces the
  // whole set of 32 every frame and keeps no history (the same look, at the former cost)
  {
    settings.ssaoHistory = true;
    if(const char* e = std::getenv("OPENGOTHIC_SSAO_HISTORY"))
      settings.ssaoHistory = std::string_view(e)!="0";
    static int logged = -1;
    if(logged!=int(settings.ssaoHistory)) {
      logged = int(settings.ssaoHistory);
      Log::i("render: ssao history = ", logged);
      }
  }
  }

void Renderer::setupUpscaleAndPostAaSettings() {
  // The temporal upscale (graphics plan 1g, reports/render-features/2026-11-05-upscale). Our own resolve stands in
  // place of the TAA resolve when the scene is drawn smaller than the frame, on any backend, with TAA:
  // [INTERNAL] temporalUpscale, on by default where the game draws so by default (Settings::load).
  // [INTERNAL] dlss puts NVIDIA DLSS in its place where the build and the card have it; otherwise ours draws.
  // Test benches: OPENGOTHIC_UPSCALE=taau turns it on, =dlss is [INTERNAL] dlss, =temporal takes the backend's own
  // upscale whatever it is (MetalFX Temporal on Metal), any other value (=off) leaves TAA and the spatial upscale; OPENGOTHIC_RENDER_SCALE=0.5..1 draws the scene at that share of
  // the frame over vidResIndex; OPENGOTHIC_UPSCALE_MIP_BIAS overrides the mip bias, log2(in/out) - 1.
  {
    settings.renderScale = 0;
    if(const char* e = std::getenv("OPENGOTHIC_RENDER_SCALE"))
      settings.renderScale = std::clamp(std::strtof(e, nullptr), 0.5f, 1.f);
    const auto& gpu          = Resources::device().properties();
    const char* upscaleEnv   = std::getenv("OPENGOTHIC_UPSCALE");
    const auto  upscale      = std::string_view(upscaleEnv!=nullptr ? upscaleEnv : "");
    // Keep dlss=1 compatible with the original switch. The output size is known in prepareFrame.
    auto mode = TemporalMode::Auto;
    if(upscaleEnv==nullptr) {
      const int requested = ::Settings::getI("INTERNAL","dlss");
      if(requested>=1 && requested<=int(TemporalMode::Native))
        mode = TemporalMode(requested);
      else if(requested!=0)
        Log::e("render: invalid DLSS mode ",requested);
      }
    else if(upscale=="dlss" || (upscale=="temporal" && std::string_view(gpu.temporalUpscaleName)=="dlss"))
      mode = TemporalMode::Quality;
    else if(upscale=="dlss-balanced")
      mode = TemporalMode::Balanced;
    else if(upscale=="dlss-performance")
      mode = TemporalMode::Performance;
    else if(upscale=="dlss-ultra")
      mode = TemporalMode::UltraPerformance;
    else if(upscale=="dlaa")
      mode = TemporalMode::Native;
    const bool wantDlss = settings.taaEnabled && mode!=TemporalMode::Auto;
    const bool  dlss         = wantDlss && gpu.temporalUpscale && std::string_view(gpu.temporalUpscaleName)=="dlss";
    // A numeric scale is a bench override for plain dlss. Named modes always use the SDK size.
    if(wantDlss && mode!=TemporalMode::Quality)
      settings.renderScale = 0;
    settings.upscaleMode = dlss && settings.renderScale==0 ? mode : TemporalMode::Auto;
    dynScale.configuredOutput = Size();
    dynScale.range = {};
    settings.temporalUpscale = dlss || (upscale=="temporal" && settings.taaEnabled && gpu.temporalUpscale);
    settings.taau            = settings.taaEnabled && !dlss &&
                               (wantDlss || (upscaleEnv!=nullptr ? upscale=="taau"
                                                                 : ::Settings::getI("INTERNAL","temporalUpscale")!=0));
    if(wantDlss && !dlss) {
      static bool told = false;
      if(!told)
        Log::i("render: no DLSS in this build or on this device, our own temporal upscale instead");
      told = true;
      }
    // The scale by the GPU time (dynamicscale.h): our own upscale at a share between the two ends, over vidResIndex,
    // or DLSS, which keeps its history over a change too. A fixed OPENGOTHIC_RENDER_SCALE, another upscale or no TAA
    // leave it off.
    bool dynamicScale = ::Settings::getI("INTERNAL","dynamicScale")!=0;
    if(const char* e = std::getenv("OPENGOTHIC_DYNAMIC_SCALE"); e!=nullptr && *e!='\0')
      dynamicScale = std::string_view(e)!="0";
    dynamicScale = dynamicScale && settings.upscaleMode!=TemporalMode::Native && settings.taaEnabled && settings.renderScale==0 &&
                   (settings.taau || upscaleEnv==nullptr || settings.temporalUpscale) &&
                   (!settings.temporalUpscale || gpu.temporalUpscaleDynamic);
    settings.dynamicScaleCfg.targetMs = ::Settings::getF("INTERNAL","dynamicScaleMs");
    if(const char* e = std::getenv("OPENGOTHIC_DYNAMIC_SCALE_MS"))
      settings.dynamicScaleCfg.targetMs = std::strtof(e, nullptr);
    settings.dynamicScaleCfg.targetMs = std::clamp(settings.dynamicScaleCfg.targetMs, 1.f, 100.f);
    settings.dynamicScaleCfg.minScale = std::clamp(::Settings::getF("INTERNAL","dynamicScaleMin"), 0.5f, 1.f);
    settings.dynamicScaleCfg.maxScale = std::clamp(::Settings::getF("INTERNAL","dynamicScaleMax"),
                                                   settings.dynamicScaleCfg.minScale, 1.f);
    if(dynamicScale) {
      settings.taau = !settings.temporalUpscale;
      if(settings.upscaleMode==TemporalMode::Auto)
        dynScale.ctl.configure(settings.dynamicScaleCfg);
      if(!settings.dynamicScale)
        Log::i("render: dynamic scale = 1, target = ", settings.dynamicScaleCfg.targetMs, " ms, from ",
               settings.dynamicScaleCfg.minScale, " to ", settings.dynamicScaleCfg.maxScale);
      }
    settings.dynamicScale = dynamicScale;
    // A change of the scale makes some 45 images anew: their memory comes from pages kept for it, not from the driver.
    const char* keepEnv = std::getenv("OPENGOTHIC_DYNAMIC_SCALE_KEEP_MEMORY");
    Resources::device().keepImageMemory(dynamicScale && (keepEnv==nullptr || std::string_view(keepEnv)!="0"));
    settings.taauAntiFlicker = std::clamp(::Settings::getF("INTERNAL","taauAntiFlicker"), 0.f, 4.f);
    if(const char* e = std::getenv("OPENGOTHIC_TAAU_ANTI_FLICKER"))
      settings.taauAntiFlicker = std::clamp(std::strtof(e, nullptr), 0.f, 4.f);
    settings.upscaleMipBiasSet = false;
    if(const char* e = std::getenv("OPENGOTHIC_UPSCALE_MIP_BIAS")) {
      settings.upscaleMipBiasSet = true;
      settings.upscaleMipBias    = std::clamp(std::strtof(e, nullptr), -3.f, 0.f);
      }
    static bool logged = false;
    if(!logged && (settings.renderScale>0 || settings.taau || settings.temporalUpscale || upscaleEnv!=nullptr)) {
      logged = true;
      Log::i("render: upscale = ", settings.temporalUpscale ? gpu.temporalUpscaleName : (settings.taau ? "taau" : "off"),
             ", render scale = ",
             settings.renderScale, settings.upscaleMipBiasSet ? ", mip bias set = " : "",
             settings.upscaleMipBiasSet ? std::to_string(settings.upscaleMipBias) : std::string());
      if(settings.taau)
        Log::i("render: taau anti flicker = ", settings.taauAntiFlicker);
      }
  }
  // CMAA2 runs at internal resolution, so it needs a same-size target: native or the upscaler input
  const bool nativeRes    = settings.vidResIndex==0 && (settings.renderScale==0 || settings.renderScale==1);
  settings.aaEnabled      = !settings.taaEnabled && (::Settings::options().aaPreset>0) &&
                            (nativeRes || settings.spatialUpscale);
  // bloom from the HDR scene before tonemapping; OPENGOTHIC_BLOOM=0 turns it off
  if(const char* bloom = std::getenv("OPENGOTHIC_BLOOM"))
    settings.bloomEnabled = std::string_view(bloom)!="0";
  if(const char* glare = std::getenv("OPENGOTHIC_BLOOM_GLARE")) {
    float boost = settings.bloomGlare, from = settings.bloomGlareFrom, to = settings.bloomGlareTo;
    const int n = std::sscanf(glare, "%f,%f,%f", &boost, &from, &to);
    if(n>=1 && std::isfinite(boost))
      settings.bloomGlare = std::clamp(boost, 0.f, 100.f);
    if(n==3 && std::isfinite(from) && std::isfinite(to) && from>=0 && to>from) {
      settings.bloomGlareFrom = from;
      settings.bloomGlareTo   = to;
      }
    }
  }

void Renderer::setupLightingAndGiSettings() {
  // direct lighting
  if(settings.vsmEnabled)
    shadow.directLightPso = &shaders.vsmDirectLight;
  else if(Shaders::options().doRayQuery && settings.shadowResolution>0)
    shadow.directLightPso = &shaders.directLightRq;
  else if(settings.shadowResolution>0)
    shadow.directLightPso = &shaders.directLightSh;
  else
    shadow.directLightPso = &shaders.directLight;

  // point-lights
  if(settings.vsmEnabled && settings.vsmLampStudy)
    lights.directLightPso = &shaders.lightsVsmProbe;
  else if(settings.vsmEnabled && settings.vsmLampSoft==VsmLampShadow::Mode::Hard)
    lights.directLightPso = &shaders.lightsVsmHard;
  else if(settings.vsmEnabled && settings.vsmLampSoft==VsmLampShadow::Mode::Stochastic)
    lights.directLightPso = &shaders.lightsVsmStochastic;
  else if(settings.vsmEnabled)
    lights.directLightPso = &shaders.lightsVsm;
  else if(Shaders::options().doRayQuery)
    lights.directLightPso = &shaders.lightsRq;
  else
    lights.directLightPso = &shaders.lights;

  const auto gi = settings.giMethod;
  if(gi==GiMethod::Probes && Shaders::isGi1Supported() && Shaders::options().doRtScene) {
    settings.giMethod = GiMethod::Probes;
    }
  else if(gi==GiMethod::IrrC && Shaders::isGi2Supported() && Shaders::options().doRtScene) {
    settings.giMethod = GiMethod::IrrC;
    }
  else {
    settings.giMethod = GiMethod::None;
    }

  {
    bool fromEnv = false;
    settings.giAmbientHalfRes = GiAmbientHalfRes::envOrIniEnabled(fromEnv);
    static int logged = -1;
    if(logged!=int(settings.giAmbientHalfRes)) {
      logged = int(settings.giAmbientHalfRes);
      Log::i("render: gi ambient half res = ", logged ? "on" : "off",
             fromEnv ? " by OPENGOTHIC_GI_AMBIENT_HALF_RES" : " by [INTERNAL] giAmbientHalfRes");
      }
  }
  {
    bool fromEnv = false;
    settings.giAllocStride = GiOpt::envOrIniAllocStride(fromEnv);
    static int logged = -1;
    if(logged!=int(settings.giAllocStride)) {
      logged = int(settings.giAllocStride);
      Log::i("render: gi alloc stride = ", logged,
             fromEnv ? " by OPENGOTHIC_GI_ALLOC_STRIDE" : " by [INTERNAL] giAllocStride");
      }
  }
  {
    bool fromEnv = false;
    settings.giActiveDispatch = GiOpt::envOrIniActiveDispatch(fromEnv);
    static int logged = -1;
    if(logged!=int(settings.giActiveDispatch)) {
      logged = int(settings.giActiveDispatch);
      Log::i("render: gi active dispatch = ", logged ? "on" : "off",
             fromEnv ? " by OPENGOTHIC_GI_ACTIVE_DISPATCH" : " by [INTERNAL] giActiveDispatch");
      }
  }
  {
    bool fromEnv = false;
    settings.giStableRelit = GiOpt::envOrIniStableRelit(fromEnv);
    static int logged = -1;
    if(logged!=int(settings.giStableRelit)) {
      logged = int(settings.giStableRelit);
      Log::i("render: gi stable relit = ", logged ? "on" : "off",
             fromEnv ? " by OPENGOTHIC_GI_STABLE_RELIT" : " by [INTERNAL] giStableRelit");
      }
  }
  }

void Renderer::setupPostAndMaterialEffectSettings() {
  // display tonemapper (graphics/tonemapping.h): [INTERNAL] tonemap=agx|aces|agx-base|neutral, OPENGOTHIC_TONEMAP wins
  settings.tonemapMode   = Tonemap::Mode::Agx;
  settings.agxLookCustom = false;
  {
    const auto iniTm = ::Settings::getS("INTERNAL", "tonemap");
    Tonemap::parseMode(iniTm, settings.tonemapMode);
    const char* envTm = std::getenv("OPENGOTHIC_TONEMAP");
    const bool  fromEnv = envTm!=nullptr && *envTm!='\0' && Tonemap::parseMode(envTm, settings.tonemapMode);
    settings.agxLook = Tonemap::defaultLook(settings.tonemapMode);
    if(const char* envLook = std::getenv("OPENGOTHIC_AGX_LOOK"))
      settings.agxLookCustom = Tonemap::parseLook(envLook, settings.agxLook);
    Log::i("render: tonemap = ", Tonemap::modeName(settings.tonemapMode),
           fromEnv ? " by OPENGOTHIC_TONEMAP" : " by [INTERNAL] tonemap",
           settings.agxLookCustom ? " (custom look)" : "");
  }
  {
    const char* envHdr  = std::getenv("OPENGOTHIC_HDR16F");
    const bool  fromEnv = (envHdr != nullptr && *envHdr != '\0');
    const bool  iniVal  = (!::Settings::exists() || !::Settings::has("INTERNAL", "hdr16f") ||
                           ::Settings::getI("INTERNAL", "hdr16f") != 0);
    settings.hdr16f = fromEnv ? (std::string_view(envHdr) != "0") : iniVal;
    static int logged = -1;
    if(logged != int(settings.hdr16f)) {
      logged = int(settings.hdr16f);
      Log::i("render: hdr16f = ", logged ? "on (RGBA16F)" : "off (R11G11B10UF)",
             fromEnv ? " by OPENGOTHIC_HDR16F" : " by [INTERNAL] hdr16f");
      }
  }

  // water reflections (graphics/reflections.h): [INTERNAL] reflections=auto|rt|rt-only|ssr|sky, OPENGOTHIC_REFLECTIONS wins
  settings.reflectionsMode = Reflections::Mode::Auto;
  {
    const auto iniRefl = ::Settings::getS("INTERNAL", "reflections");
    Reflections::parseMode(iniRefl, settings.reflectionsMode);
    const char* envRefl = std::getenv("OPENGOTHIC_REFLECTIONS");
    const bool  fromEnv = envRefl!=nullptr && *envRefl!='\0' && Reflections::parseMode(envRefl, settings.reflectionsMode);
    const auto  resolved = Reflections::resolveMode(settings.reflectionsMode, Shaders::options().doRayQuery,
                                                    settings.zEnvMappingEnabled);
    Log::i("render: reflections = ", Reflections::modeName(resolved),
           " (requested ", Reflections::modeName(settings.reflectionsMode),
           fromEnv ? " by OPENGOTHIC_REFLECTIONS)" : " by [INTERNAL] reflections)");
  }
  {
    bool fromEnv = false;
    settings.reflectionsHalfRes = Reflections::envOrIniHalfRes(fromEnv);
    static int logged = -1;
    if(logged!=int(settings.reflectionsHalfRes)) {
      logged = int(settings.reflectionsHalfRes);
      Log::i("render: reflections half res = ", logged ? "on" : "off",
             fromEnv ? " by OPENGOTHIC_REFL_HALF_RES" : " by [INTERNAL] reflectionsHalfRes");
      }
  }
  {
    bool fromEnv = false;
    settings.reflectionsHzb = Reflections::envOrIniHzb(fromEnv);
    static int logged = -1;
    if(logged!=int(settings.reflectionsHzb)) {
      logged = int(settings.reflectionsHzb);
      Log::i("render: reflections hzb = ", logged ? "on" : "off",
             fromEnv ? " by OPENGOTHIC_REFL_HZB" : " by [INTERNAL] reflectionsHzb");
      }
  }

  // color grading (graphics/grading.h): [INTERNAL] grading=natural|gothic|vivid|off, OPENGOTHIC_GRADING wins
  settings.gradingMode = Grading::Mode::Natural;
  {
    const auto iniGr = ::Settings::getS("INTERNAL", "grading");
    Grading::parseMode(iniGr, settings.gradingMode);
    const char* envGr = std::getenv("OPENGOTHIC_GRADING");
    const bool  fromEnv = envGr!=nullptr && *envGr!='\0' && Grading::parseMode(envGr, settings.gradingMode);
    Log::i("render: grading = ", Grading::modeName(settings.gradingMode),
           fromEnv ? " by OPENGOTHIC_GRADING" : " by [INTERNAL] grading");
  }

  // dialogue depth of field (graphics/dof.h): [INTERNAL] dof=dialog|off|on, OPENGOTHIC_DOF wins
  settings.dofMode = Dof::Mode::Dialog;
  {
    const auto iniDof = ::Settings::getS("INTERNAL", "dof");
    Dof::parseMode(iniDof, settings.dofMode);
    const char* envDof = std::getenv("OPENGOTHIC_DOF");
    const bool  fromEnv = envDof!=nullptr && *envDof!='\0' && Dof::parseMode(envDof, settings.dofMode);
    Log::i("render: dof = ", Dof::modeName(settings.dofMode),
           fromEnv ? " by OPENGOTHIC_DOF" : " by [INTERNAL] dof");
  }

  // human skin subsurface scattering (graphics/skinsss.h): [INTERNAL] skinSss=1 (0 turns off), OPENGOTHIC_SKIN_SSS wins
  settings.skinSssEnabled = true;
  {
    const auto iniSss = ::Settings::getS("INTERNAL", "skinSss");
    if(!iniSss.empty())
      SkinSss::parseSwitch(iniSss, settings.skinSssEnabled);
    const char* envSss = std::getenv("OPENGOTHIC_SKIN_SSS");
    const bool  fromEnv = envSss!=nullptr && *envSss!='\0' && SkinSss::parseSwitch(envSss, settings.skinSssEnabled);
    Log::i("render: skin sss = ", settings.skinSssEnabled ? "on" : "off",
           fromEnv ? " by OPENGOTHIC_SKIN_SSS" : " by [INTERNAL] skinSss");
  }

  // rain wet surfaces & puddles (graphics/wetness.h): [INTERNAL] rainWetness=1 (0 turns off), OPENGOTHIC_RAIN_WETNESS wins
  settings.rainWetnessEnabled = true;
  {
    const auto iniWet = ::Settings::getS("INTERNAL", "rainWetness");
    if(!iniWet.empty())
      Wetness::parseSwitch(iniWet, settings.rainWetnessEnabled);
    const char* envWet = std::getenv("OPENGOTHIC_RAIN_WETNESS");
    const bool  fromEnv = envWet!=nullptr && *envWet!='\0' && Wetness::parseSwitch(envWet, settings.rainWetnessEnabled);
    Log::i("render: rain wetness = ", settings.rainWetnessEnabled ? "on" : "off",
           fromEnv ? " by OPENGOTHIC_RAIN_WETNESS" : " by [INTERNAL] rainWetness");
  }

  // height-map parallax occlusion mapping (graphics/parallax.h, step D4): [INTERNAL] parallax=1, OPENGOTHIC_PARALLAX wins
  settings.parallaxEnabled = true;
  {
    const auto iniPom = ::Settings::getS("INTERNAL", "parallax");
    if(!iniPom.empty())
      Parallax::parseSwitch(iniPom, settings.parallaxEnabled);
    const char* envPom = std::getenv("OPENGOTHIC_PARALLAX");
    const bool  fromEnv = envPom!=nullptr && *envPom!='\0' && Parallax::parseSwitch(envPom, settings.parallaxEnabled);
    Log::i("render: parallax = ", settings.parallaxEnabled ? "on" : "off",
           fromEnv ? " by OPENGOTHIC_PARALLAX" : " by [INTERNAL] parallax");
  }

  // Nanite geometric displacement (graphics/displacement.h, Phase 3): [INTERNAL] displacement=0|1, OPENGOTHIC_DISPLACEMENT wins
  {
    bool dispOn = false;
    const auto iniDisp = ::Settings::getS("INTERNAL", "displacement");
    if(!iniDisp.empty())
      Displacement::parseSwitch(iniDisp, dispOn);
    const char* envDisp = std::getenv("OPENGOTHIC_DISPLACEMENT");
    const bool  fromEnv = envDisp!=nullptr && *envDisp!='\0' && Displacement::parseSwitch(envDisp, dispOn);
    Displacement::setEnabled(dispOn);
    float dispPx = Displacement::DefaultTargetPx;
    if(::Settings::has("INTERNAL", "displacementPx"))
      dispPx = ::Settings::getF("INTERNAL", "displacementPx");
    if(const char* envPx = std::getenv("OPENGOTHIC_DISPLACEMENT_PX"); envPx!=nullptr && *envPx!='\0') {
      char* end = nullptr;
      const float parsed = std::strtof(envPx, &end);
      if(end!=envPx && *end=='\0')
        dispPx = parsed;
      }
    Displacement::setTargetPx(dispPx);
    Log::i("render: displacement = ", dispOn ? "on" : "off",
           fromEnv ? " by OPENGOTHIC_DISPLACEMENT" : " by [INTERNAL] displacement",
           " (targetPx=", Displacement::targetPx(), ")");
  }
  }

void Renderer::setupVsmCacheAndBatchSettings() {
  // VSM static sun & omni page cache (Nanite Phase 3.3 + 5.1b, graphics/vsmcache.h): on by default,
  // [INTERNAL] vsmCache=0|1, OPENGOTHIC_VSM_CACHE=0|1 wins; OPENGOTHIC_VSM_CACHE_SUN_DEG overrides angle threshold.
  // [INTERNAL] vsmOmniCache=0|1, OPENGOTHIC_VSM_OMNI_CACHE=0|1 toggles static omni-lamp face caching.
  {
    bool vsmCacheOn = true;
    const auto iniCache = ::Settings::getS("INTERNAL", "vsmCache");
    if(!iniCache.empty())
      VsmCache::parseSwitch(iniCache, vsmCacheOn);
    const char* envCache = std::getenv("OPENGOTHIC_VSM_CACHE");
    const bool  fromEnv  = envCache!=nullptr && *envCache!='\0' && VsmCache::parseSwitch(envCache, vsmCacheOn);
    VsmCache::setEnabled(vsmCacheOn);
    Log::i("render: vsm cache = ", vsmCacheOn ? "on" : "off",
           fromEnv ? " by OPENGOTHIC_VSM_CACHE" : " by [INTERNAL] vsmCache");

    bool vsmOmniOn = true;
    const auto iniOmni = ::Settings::getS("INTERNAL", "vsmOmniCache");
    if(!iniOmni.empty())
      VsmCache::parseSwitch(iniOmni, vsmOmniOn);
    const char* envOmni = std::getenv("OPENGOTHIC_VSM_OMNI_CACHE");
    const bool  omniEnv = envOmni!=nullptr && *envOmni!='\0' && VsmCache::parseSwitch(envOmni, vsmOmniOn);
    VsmCache::setOmniCacheEnabled(vsmOmniOn);
    Log::i("render: vsm omni cache = ", vsmOmniOn ? "on" : "off",
           omniEnv ? " by OPENGOTHIC_VSM_OMNI_CACHE" : " by [INTERNAL] vsmOmniCache");
  }
  {
    bool fromEnv = false;
    settings.vsmEmptySkip = VsmCache::envOrIniEmptySkip(fromEnv);
    static int logged = -1;
    if(logged!=int(settings.vsmEmptySkip)) {
      logged = int(settings.vsmEmptySkip);
      Log::i("render: vsm empty skip = ", logged ? "on" : "off",
             fromEnv ? " by OPENGOTHIC_VSM_EMPTY_SKIP" : " by [INTERNAL] vsmEmptySkip");
      }
  }
  {
    bool fromEnv = false;
    settings.globalsBatch = GlobalsOpt::envOrIniBatch(fromEnv);
    static int logged = -1;
    if(logged!=int(settings.globalsBatch)) {
      logged = int(settings.globalsBatch);
      Log::i("render: globals batch = ", logged ? "on" : "off",
             fromEnv ? " by OPENGOTHIC_GLOBALS_BATCH" : " by [INTERNAL] globalsBatch");
      }
  }
  {
    bool fromEnv = false;
    settings.globalsProfileMarkers = GlobalsOpt::envOrIniProfileMarkers(fromEnv);
    static int logged = -1;
    if(logged!=int(settings.globalsProfileMarkers)) {
      logged = int(settings.globalsProfileMarkers);
      Log::i("render: globals profile markers = ", logged ? "on" : "off",
             fromEnv ? " by OPENGOTHIC_GLOBALS_PROFILE_MARKERS" : " by [INTERNAL] globalsProfileMarkers");
      }
  }
  {
    bool fromEnv = false;
    settings.encodeBatch = EncodeBatchOpt::envOrIniBatch(fromEnv);
    EncodeBatchOpt::setBatchEnabled(settings.encodeBatch);
    static int logged = -1;
    if(logged!=int(settings.encodeBatch)) {
      logged = int(settings.encodeBatch);
      Log::i("render: encode batch = ", logged ? "on" : "off",
             fromEnv ? " by OPENGOTHIC_ENCODE_BATCH" : " by [INTERNAL] encodeBatch");
      }
  }
  {
    bool fromEnv = false;
    settings.encodeProfileMarkers = EncodeBatchOpt::envOrIniProfileMarkers(fromEnv);
    EncodeBatchOpt::setProfileMarkersEnabled(settings.encodeProfileMarkers);
    static int logged = -1;
    if(logged!=int(settings.encodeProfileMarkers)) {
      logged = int(settings.encodeProfileMarkers);
      Log::i("render: encode profile markers = ", logged ? "on" : "off",
             fromEnv ? " by OPENGOTHIC_ENCODE_PROFILE_MARKERS" : " by [INTERNAL] encodeProfileMarkers");
      }
  }
  }

void Renderer::logVisBufferSettings() {
  {
    const char* envLsVis = std::getenv("OPENGOTHIC_LANDSCAPE_VISBUFFER");
    const bool  lsVisOn  = VisBuffer::landscapeVisBufferEnabled();
    Log::i("render: landscape visbuffer = ", lsVisOn ? "on" : "off",
           (envLsVis!=nullptr && *envLsVis!='\0') ? " by OPENGOTHIC_LANDSCAPE_VISBUFFER" : " by [INTERNAL] landscapeVisBuffer");
  }
  {
    const char* envMovVis = std::getenv("OPENGOTHIC_MOVABLE_VISBUFFER");
    const bool  movVisOn  = VisBuffer::movableVisBufferEnabled();
    Log::i("render: movable visbuffer = ", movVisOn ? "on" : "off",
           (envMovVis!=nullptr && *envMovVis!='\0') ? " by OPENGOTHIC_MOVABLE_VISBUFFER" : " by [INTERNAL] movableVisBuffer");
  }
  {
    const char* envSkinVis = std::getenv("OPENGOTHIC_SKIN_VISBUFFER");
    const bool  skinVisOn  = VisBuffer::skinVisBufferEnabled();
    Log::i("render: skin visbuffer = ", skinVisOn ? "on" : "off",
           (envSkinVis!=nullptr && *envSkinVis!='\0') ? " by OPENGOTHIC_SKIN_VISBUFFER" : " by [INTERNAL] skinVisBuffer");
  }
  {
    const char* envPoseOpt = std::getenv("OPENGOTHIC_TREE_POSE_OPT");
    const bool  poseOptOn  = ClusterPagePool::treePoseOptEnabled();
    Log::i("render: tree pose opt = ", poseOptOn ? "on" : "off",
           (envPoseOpt!=nullptr && *envPoseOpt!='\0') ? " by OPENGOTHIC_TREE_POSE_OPT" : " by [INTERNAL] treePoseOpt");
  }
  {
    const char* envTile = std::getenv("OPENGOTHIC_VIS_TILE_BINNING");
    const bool  tileOn  = VisBuffer::tileBinningEnabled();
    Log::i("render: visbuffer tile binning = ", tileOn ? "on" : "off",
           (envTile!=nullptr && *envTile!='\0') ? " by OPENGOTHIC_VIS_TILE_BINNING" : " by [INTERNAL] visTileBinning");
  }
  {
    const char* envAt = std::getenv("OPENGOTHIC_VISBUFFER_ATEST");
    const bool  atOn  = VisBuffer::alphaTestVisBufferEnabled();
    Log::i("render: visbuffer alpha test = ", atOn ? "on" : "off",
           (envAt!=nullptr && *envAt!='\0') ? " by OPENGOTHIC_VISBUFFER_ATEST" : " by [INTERNAL] visBufferAlphaTest");
  }
  {
    const char* envEr = std::getenv("OPENGOTHIC_VISBUFFER_ATEST_EARLY_REJECT");
    const bool  erOn  = VisBuffer::alphaTestEarlyRejectEnabled();
    Log::i("render: visbuffer alpha test early reject = ", erOn ? "on" : "off",
           (envEr!=nullptr && *envEr!='\0') ? " by OPENGOTHIC_VISBUFFER_ATEST_EARLY_REJECT" : " by [INTERNAL] visBufferAlphaTestEarlyReject");
  }
  {
    const char* envSw   = std::getenv("OPENGOTHIC_VISBUFFER_ATEST_SW");
    const char* envSwPx = std::getenv("OPENGOTHIC_VISBUFFER_ATEST_SW_PX");
    const bool  swOn    = VisBuffer::alphaTestSwEnabled();
    const float swPx    = VisBuffer::effectiveAlphaTestSwThresholdPx();
    Log::i("render: visbuffer alpha test sw = ", swOn ? "on" : "off",
           (envSw!=nullptr && *envSw!='\0') ? " by OPENGOTHIC_VISBUFFER_ATEST_SW" : " by [INTERNAL] visBufferAlphaTestSw",
           " (thresholdPx=", swPx,
           (envSwPx!=nullptr && *envSwPx!='\0') ? " by OPENGOTHIC_VISBUFFER_ATEST_SW_PX)" : " by [INTERNAL] visBufferAlphaTestSwPx)");
  }
  {
    const char* envFol = std::getenv("OPENGOTHIC_VIS_FOLIAGE_BIN");
    const bool  folOn  = VisBuffer::foliageBinEnabled();
    Log::i("render: visbuffer foliage bin = ", folOn ? "on" : "off",
           (envFol!=nullptr && *envFol!='\0') ? " by OPENGOTHIC_VIS_FOLIAGE_BIN" : " by [INTERNAL] visFoliageBin");
  }
  {
    const char* envSurf = std::getenv("OPENGOTHIC_VIS_SURFACE_BIN");
    const bool  surfOn  = VisBuffer::surfaceBinEnabled();
    Log::i("render: visbuffer surface bin = ", surfOn ? "on" : "off",
           (envSurf!=nullptr && *envSurf!='\0') ? " by OPENGOTHIC_VIS_SURFACE_BIN" : " by [INTERNAL] visSurfaceBin");
  }
  {
    const char* envVox = std::getenv("OPENGOTHIC_NANITE_VOXELS");
    const bool  voxOn  = VisBuffer::naniteVoxelsEnabled();
    Log::i("render: nanite voxels = ", voxOn ? "on" : "off",
           (envVox!=nullptr && *envVox!='\0') ? " by OPENGOTHIC_NANITE_VOXELS" : " by [INTERNAL] naniteVoxels");
  }
  }

void Renderer::setupVolumetricAndWaterSettings() {
  // volumetric point lights in fog (graphics/volumetriclights.h): [INTERNAL] volumetricLights=1, OPENGOTHIC_VOLUMETRIC_LIGHTS wins
  settings.volumetricLightsEnabled = true;
  {
    const auto iniVol = ::Settings::getS("INTERNAL", "volumetricLights");
    if(!iniVol.empty())
      VolumetricLights::parseSwitch(iniVol, settings.volumetricLightsEnabled);
    const char* envVol = std::getenv("OPENGOTHIC_VOLUMETRIC_LIGHTS");
    const bool  fromEnv = envVol!=nullptr && *envVol!='\0' && VolumetricLights::parseSwitch(envVol, settings.volumetricLightsEnabled);
    Log::i("render: volumetric lights = ", settings.volumetricLightsEnabled ? "on" : "off",
           fromEnv ? " by OPENGOTHIC_VOLUMETRIC_LIGHTS" : " by [INTERNAL] volumetricLights");
  }

  // volumetric 3D clouds, ground shadows & storm sky (graphics/volumetricclouds.h): [INTERNAL] volumetricClouds=1
  settings.volumetricCloudsEnabled = true;
  {
    const auto iniCld = ::Settings::getS("INTERNAL", "volumetricClouds");
    if(!iniCld.empty())
      VolumetricClouds::parseSwitch(iniCld, settings.volumetricCloudsEnabled);
    const char* envCld = std::getenv("OPENGOTHIC_VOLUMETRIC_CLOUDS");
    const bool  fromEnv = envCld!=nullptr && *envCld!='\0' && VolumetricClouds::parseSwitch(envCld, settings.volumetricCloudsEnabled);
    Log::i("render: volumetric clouds = ", settings.volumetricCloudsEnabled ? "on" : "off",
           fromEnv ? " by OPENGOTHIC_VOLUMETRIC_CLOUDS" : " by [INTERNAL] volumetricClouds");
  }

  // water shoreline foam, caustics & wet shore band (graphics/watershore.h): [INTERNAL] waterShore=1
  settings.waterShoreEnabled = true;
  {
    const auto iniShore = ::Settings::getS("INTERNAL", "waterShore");
    if(!iniShore.empty())
      WaterShore::parseSwitch(iniShore, settings.waterShoreEnabled);
    const int envShore = WaterShore::envOverride();
    if(envShore>=0)
      settings.waterShoreEnabled = envShore!=0;
    Log::i("render: water shore = ", settings.waterShoreEnabled ? "on" : "off",
           envShore>=0 ? " by OPENGOTHIC_WATER_SHORE" : " by [INTERNAL] waterShore");
  }
  }

void Renderer::setupSettings() {
  Resources::waitRecord();
  setupCoreAndWindSettings();
  setupVsmLampSettings();
  setupDisplayAndSkySizeSettings();
  setupTaaAndMotionSettings();
  setupWorldFxSwitches();
  setupUpscaleAndPostAaSettings();
  setupLightingAndGiSettings();
  setupPostAndMaterialEffectSettings();
  setupVsmCacheAndBatchSettings();
  logVisBufferSettings();
  setupVolumetricAndWaterSettings();
  setupMotionBlurSettings();
  setupWaterfallsSettings();
  setupRiverFlowSettings();

  Log::i("render: ray query = ", int(Shaders::options().doRayQuery), ", meshlets = ", int(Shaders::options().doMeshShading),
         ", gi = ", int(settings.giMethod), ", aa = ", settings.aaEnabled ? int(::Settings::options().aaPreset) : 0,
         ", bloom = ", int(settings.bloomEnabled), ", glare = ", settings.bloomGlare, " from ", settings.bloomGlareFrom,
         " to ", settings.bloomGlareTo);
  Log::i("render: vsm = ", int(settings.vsmEnabled));

  if(settings.giMethod!=GiMethod::None) {
    // need a projective shadow, for gi
    resetShadowmap();
    }

  resetSkyFog();
  resetShadowmap();
  }

void Renderer::toggleVsm() {
  if(!Shaders::isVsmSupported())
    return;

  Resources::waitIdle();
  settings.vsmEnabled = !settings.vsmEnabled;

  setupSettings();
  }

void Renderer::togglePathtrace() {
  Resources::waitRecord();
  settings.pathTraceEnabled = !settings.pathTraceEnabled;
  pt.numFrames = 0;
  setupSettings();
  }

bool Renderer::useTemporalUpscale(Tempest::Size res, Tempest::Size fullRes) const {
  if(!settings.taaEnabled)
    return false;
  if(res==fullRes)
    return settings.temporalUpscale && std::string_view(Resources::device().properties().temporalUpscaleName)=="dlss";
  return (settings.temporalUpscale || settings.taau) && res.w<fullRes.w && res.h<fullRes.h;
  }

float Renderer::internalResolutionScale() const {
  if(settings.upscaleMode!=TemporalMode::Auto && dynScale.configuredOutput.w>0)
    return float(internalResolution(dynScale.configuredOutput).w)/float(dynScale.configuredOutput.w);
  if(settings.renderScale>0)
    return settings.renderScale;
  if(settings.dynamicScale)
    return dynScale.ctl.scale();
  return Taa::internalScale(settings.vidResIndex, settings.taau || settings.temporalUpscale);
  }

Size Renderer::effectResolution() const {
  if(!settings.halfResAoFog)
    return zbuffer.size();
  return Size((zbuffer.w()+1)/2, (zbuffer.h()+1)/2);
  }

Size Renderer::internalResolution(Tempest::Size src) const {
  if(settings.upscaleMode!=TemporalMode::Auto && src==dynScale.configuredOutput) {
    const auto& range = dynScale.range;
    if(!settings.dynamicScale)
      return range.optimal;
    const float s = dynScale.ctl.scale();
    return {std::clamp(int(float(src.w)*s), range.minimum.w, range.maximum.w),
            std::clamp(int(float(src.h)*s), range.minimum.h, range.maximum.h)};
    }
  if(settings.renderScale>0 || settings.dynamicScale) {
    const float s = internalResolutionScale();
    return Size(std::max(1, int(float(src.w)*s)), std::max(1, int(float(src.h)*s)));
    }
  if(settings.vidResIndex==0)
     return src;
  if(settings.vidResIndex==1)
    return (settings.taau || settings.temporalUpscale) ? Size(2*src.w/3, 2*src.h/3) : Size(3*src.w/4, 3*src.h/4);
  return Size(src.w/2, src.h/2);
  }
