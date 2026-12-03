#include "renderer.h"
#include "settings.h"
#include "gameservices.h"
#include "renderer_internal.h"
#include "physics/cloth.h"
#include "physics/dynamicworld.h"

#include <Tempest/Application>
#include <Tempest/Color>
#include <Tempest/Fence>
#include <Tempest/Log>
#include <Tempest/Painter>
#include <Tempest/StorageImage>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <limits>

#include "graphics/foliagewind.h"
#include "graphics/grasscontact.h"
#include "graphics/grass/grassauto.h"
#include "graphics/grass/grassparams.h"
#include "graphics/clothgpu.h"
#include "graphics/pfx/firehaze.h"
#include "graphics/pfx/gpuparticles.h"
#include "graphics/meshlevels.h"
#include "camera.h"
#include "frameprofile.h"
#include "utils/string_frm.h"

using namespace Tempest;
using RendererInternal::nextPot;

uint32_t RendererInternal::nextPot(uint32_t x) {
  x--;
  x |= x >> 1;
  x |= x >> 2;
  x |= x >> 4;
  x |= x >> 8;
  x |= x >> 16;
  x++;
  return x;
  }

uint32_t Renderer::benchVsmLampSides = 0;
uint32_t Renderer::benchVsmStudy     = 0;
uint32_t Renderer::benchSsaoStudy    = 0;
bool     Renderer::benchClusterLodMask = false;
int32_t  Renderer::benchTonemapMode     = -1;
int32_t  Renderer::benchReflectionsMode = -1;
int32_t  Renderer::benchGradingMode     = -1;
int32_t  Renderer::benchDofMode         = -1;
float    Renderer::benchDofFocusCm      = 0.f;
float    Renderer::benchDofStrength     = 1.f;
int32_t  Renderer::benchSkinSss         = -1;
float    Renderer::benchSkinSssWidthCm  = 2.6f;
float    Renderer::benchSkinSssStrength = 1.f;
float    Renderer::benchRain            = -1.f;
float    Renderer::benchWetness         = -1.f;
int32_t  Renderer::benchParallax        = -1;
float    Renderer::benchParallaxScaleMul = 1.f;
int32_t  Renderer::benchVolumetricLights = -1;
float    Renderer::benchVolumetricScale  = 1.f;
int32_t  Renderer::benchVolumetricClouds = -1;
float    Renderer::benchCloudCoverage    = -1.f;
int32_t  Renderer::benchWaterShore       = -1;
int32_t  Renderer::benchWaterfalls       = -1;
int32_t  Renderer::benchWaterfallFlipbook = -1;
int32_t  Renderer::benchRiverFlow        = -1;

Renderer::Renderer() {
  auto& device = Resources::device();

  static const TextureFormat sfrm[] = {
    TextureFormat::Depth16,
    TextureFormat::Depth24x8,
    TextureFormat::Depth32F,
    };

  for(auto& i:sfrm) {
    if(device.properties().hasDepthFormat(i) && device.properties().hasSamplerFormat(i)) {
      shadowFormat = i;
      break;
      }
    }

  static const TextureFormat zfrm[] = {
    TextureFormat::Depth32F,
    TextureFormat::Depth24x8,
    TextureFormat::Depth16,
    };
  for(auto& i:zfrm) {
    if(device.properties().hasDepthFormat(i) && device.properties().hasSamplerFormat(i)){
      zBufferFormat = i;
      break;
      }
    }

  // crappy rasbery-pi like hardware
  if(!device.properties().hasStorageFormat(sky.lutRGBAFormat))
    sky.lutRGBAFormat = Tempest::TextureFormat::RGBA8;
  if(!device.properties().hasStorageFormat(sky.lutRGBFormat))
    sky.lutRGBFormat = Tempest::TextureFormat::RGBA8;

  Log::i("GPU = ",device.properties().name);
  Log::i("Depth format = ", Tempest::formatName(zBufferFormat), " Shadow format = ", Tempest::formatName(shadowFormat));

  ::Settings::inst().onSettingsChanged.bind(this,&Renderer::setupSettings);
  GameServices::inst().toggleGi  .bind(this, &Renderer::toggleGi);
  GameServices::inst().toggleVsm .bind(this, &Renderer::toggleVsm);

  GameServices::inst().togglePathtrace.bind(this, &Renderer::togglePathtrace);

  settings.giMethod         = ::Settings::options().doGi;
  settings.vsmEnabled       = Shaders::options().doVirtualShadow;
  // OPENGOTHIC_VSM_STATS=frames: a line a frame of the bins of meshlet-page pairs (Renderer::logVsmFrame), without
  // waiting for the GPU and without the lamp study the 5 s counters switch on, so the selection runs as without it
  if(const char* stats = std::getenv("OPENGOTHIC_VSM_STATS"))
    settings.vsmStats = std::string_view(stats)=="1";
  settings.vsmStatsFrames = MeshLevels::vsmFrameStatsEnabled();
  // OPENGOTHIC_VSM_LAMP=hard|flat: the lamp shadow filter for a study of its cost
  // (reports/render-features/2026-11-04-lamp-pcss/step-2c.md): one gather at the centre, or the same taps against
  // the receiver's depth without its plane; unset or pcss: the PCSS ([INTERNAL] vsmLampSoft does not change the study)
  if(const char* mode = std::getenv("OPENGOTHIC_VSM_LAMP")) {
    const std::string_view m = mode;
    settings.vsmLampMode = m=="hard" ? 1 : (m=="flat" ? 2 : (m=="truth" ? 3 : 0));
    if(settings.vsmLampMode!=0)
      Log::i("vsm: lamp filter study mode = ", m);
    }
  // OPENGOTHIC_VSM_LAMP_NARROW=<texels>: the widest penumbra filtered by four taps (light.frag, OmniNarrow); 0 always twelve
  if(const char* narrow = std::getenv("OPENGOTHIC_VSM_LAMP_NARROW")) {
    settings.vsmLampNarrow = std::max(0.f, float(std::atof(narrow)));
    Log::i("vsm: lamp filter study narrow penumbra = ", settings.vsmLampNarrow, " texels");
    }
  // OPENGOTHIC_VSM_LAMP_TAA=1: under TAA the lamp taps turn from frame to frame, fewer of them. Only for the study: the
  // pattern lets light into contact shadows and its grain outlives TAA (reports/render-features/2026-11-04-lamp-pcss/
  // step-2d-why.md). The switches below imply it: OPENGOTHIC_VSM_LAMP_TAPS=<search 1>,<search 2>,<narrow>,<wide>;
  // OPENGOTHIC_VSM_LAMP_FLOOR=1 the search stops after its first tap when that one puts a shadow's edge at the
  // penumbra's floor; OPENGOTHIC_VSM_LAMP_CENTRE=1 the narrow penumbra's threshold in texels of the face's centre, not
  // where they are smallest
  if(const char* e = std::getenv("OPENGOTHIC_VSM_LAMP_TAA"); e!=nullptr && std::string_view(e)=="1")
    settings.vsmLampTaa = true;
  if(const char* taps = std::getenv("OPENGOTHIC_VSM_LAMP_TAPS")) {
    unsigned t[4] = {};
    if(std::sscanf(taps, "%u,%u,%u,%u", &t[0], &t[1], &t[2], &t[3])==4 && t[0]>=1 && t[2]>=1 && t[3]>=1) {
      for(int i=0; i<4; ++i)
        settings.vsmLampTaps[i] = std::min(t[i], 16u);
      settings.vsmLampStudy = true;
      Log::i("vsm: lamp filter study taps under taa = ", t[0], ",", t[1], ",", t[2], ",", t[3]);
      } else {
      Log::e("vsm: OPENGOTHIC_VSM_LAMP_TAPS wants <search 1>,<search 2>,<narrow>,<wide>, got ", taps);
      }
    }
  if(const char* e = std::getenv("OPENGOTHIC_VSM_LAMP_FLOOR"); e!=nullptr && std::string_view(e)=="1") {
    settings.vsmLampFlags |= 1;
    settings.vsmLampStudy  = true;
    Log::i("vsm: lamp filter study: the search stops at the penumbra's floor");
    }
  if(const char* e = std::getenv("OPENGOTHIC_VSM_LAMP_CENTRE"); e!=nullptr && std::string_view(e)=="1") {
    settings.vsmLampFlags |= 2;
    settings.vsmLampStudy  = true;
    Log::i("vsm: lamp filter study: the narrow penumbra in texels of the face's centre");
    }
  // OPENGOTHIC_VSM_LAMP_EXP=still,inner,litall,radial,expect,paths: the experiments of step-2d-why.md (light.frag, probeExp)
  if(const char* e = std::getenv("OPENGOTHIC_VSM_LAMP_EXP")) {
    const std::string_view s = e;
    const char* names[] = {"still", "inner", "litall", "radial", "expect", "paths"};
    for(uint32_t i=0; i<6; ++i)
      if(s.find(names[i])!=std::string_view::npos)
        settings.vsmLampExp |= 1u << i;
    settings.vsmLampStudy = true;
    Log::i("vsm: lamp filter study experiments = ", e, " (", settings.vsmLampExp, ")");
    }
  settings.vsmLampTaa   |= settings.vsmLampStudy;
  if(settings.vsmLampTaa)
    Log::i("vsm: lamp filter study: taps turned per frame under taa");
  settings.vsmLampStudy |= settings.vsmLampMode!=0 || settings.vsmStats || settings.vsmLampNarrow>=0;

  sky.sampler = Tempest::Sampler::bilinear();
  sky.sampler.vClamp = ClampMode::ClampToEdge;

  sky.cloudsLut     = device.image2d   (sky.lutRGBAFormat,  2,  1);
  sky.transLut      = device.attachment(sky.lutRGBFormat, 256, 64);
  sky.multiScatLut  = device.attachment(sky.lutRGBFormat,  32, 32);
  sky.viewLut       = device.attachment(Tempest::TextureFormat::RGBA32F, 128, 64);
  sky.viewCldLut    = device.attachment(Tempest::TextureFormat::RGBA32F, 512, 256);
  sky.irradianceLut = device.image2d(TextureFormat::RGBA32F, 3,2);

  setupSettings();
  }

Renderer::~Renderer() {
  ::Settings::inst().onSettingsChanged.ubind(this,&Renderer::setupSettings);
  }

void Renderer::setupSettings() {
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

  // VSM lamps: the soft PCSS, or hard shadows in one gather (light.frag, VSM_LAMP_HARD). On Metal hard by default:
  // the PCSS costs ~11 ms GPU indoors on an M1 Pro (reports/render-features/2026-11-05-vsm-mac-hard/README.md).
  // OPENGOTHIC_VSM_LAMP_SOFT=0|1 (test benches) wins over the ini; the study switches (OPENGOTHIC_VSM_LAMP*,
  // OPENGOTHIC_VSM_STATS, read in the constructor) take the study shader and its PCSS whatever this says
  {
    const char* env = std::getenv("OPENGOTHIC_VSM_LAMP_SOFT");
    settings.vsmLampSoft = env!=nullptr ? std::string_view(env)!="0" : ::Settings::getI("INTERNAL","vsmLampSoft")!=0;
    static int logged = -1;
    if(settings.vsmEnabled && logged!=int(settings.vsmLampSoft)) {
      logged = int(settings.vsmLampSoft);
      Log::i("vsm: lamp shadows = ", settings.vsmLampSoft ? "soft (pcss)" : "hard (one gather)",
             env!=nullptr ? " by OPENGOTHIC_VSM_LAMP_SOFT" : " by [INTERNAL] vsmLampSoft");
      }
  }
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
  // The temporal upscale (graphics plan 1g, reports/render-features/2026-11-05-upscale). Our own resolve stands in
  // place of the TAA resolve when the scene is drawn smaller than the frame, on any backend, with TAA:
  // [INTERNAL] temporalUpscale, on by default where the game draws so by default (Settings::load).
  // Test benches: OPENGOTHIC_UPSCALE=taau turns it on, =temporal puts MetalFX Temporal there (Metal), any other
  // value (=off) leaves TAA and the spatial upscale; OPENGOTHIC_RENDER_SCALE=0.5..1 draws the scene at that share of
  // the frame over vidResIndex; OPENGOTHIC_UPSCALE_MIP_BIAS overrides the mip bias, log2(in/out) - 1;
  // OPENGOTHIC_TAAU_ALPHA, _KERNEL, _CLIP_TRUST, _GAMMA, _BOX_STATIC, _BOX_MOTION, _MOVE_SHARE, _MOVE_SPEED and
  // _HIST_SHARP are our resolve's knobs (taau_resolve.frag)
  {
    settings.renderScale = 0;
    if(const char* e = std::getenv("OPENGOTHIC_RENDER_SCALE"))
      settings.renderScale = std::clamp(std::strtof(e, nullptr), 0.5f, 1.f);
    settings.temporalUpscale = false;
    settings.taau            = settings.taaEnabled && ::Settings::getI("INTERNAL","temporalUpscale")!=0;
    if(const char* e = std::getenv("OPENGOTHIC_UPSCALE")) {
      settings.temporalUpscale = std::string_view(e)=="temporal" && settings.taaEnabled &&
                                 Resources::device().properties().temporalUpscale;
      settings.taau            = std::string_view(e)=="taau" && settings.taaEnabled;
      }
    settings.taauAlpha     = 0.2f;
    settings.taauKernel    = 6.f;
    settings.taauClipTrust = 4.f;
    settings.taauGamma   = 1.f;
    settings.taauBoxStatic = 3.f;
    settings.taauBoxMotion = 20.f;
    settings.taauHistSharp = 0.75f;
    settings.taauMoveShare = 0.2f;
    settings.taauMoveSpeed = 1.f;
    settings.taauDepthTol  = 0.01f;
    settings.taauMoveWeight = 1.f;
    if(const char* e = std::getenv("OPENGOTHIC_TAAU_MOVE_WEIGHT"))
      settings.taauMoveWeight = std::clamp(std::strtof(e, nullptr), 0.05f, 100.f);
    settings.taauDepthClip   = 1.f;
    settings.taauEdgeBox     = 1.f;
    settings.taauAntiFlicker = std::clamp(::Settings::getF("INTERNAL","taauAntiFlicker"), 0.f, 4.f);
    if(const char* e = std::getenv("OPENGOTHIC_TAAU_ANTI_FLICKER"))
      settings.taauAntiFlicker = std::clamp(std::strtof(e, nullptr), 0.f, 4.f);
    if(const char* e = std::getenv("OPENGOTHIC_TAAU_DEPTH_TOL"))
      settings.taauDepthTol = std::clamp(std::strtof(e, nullptr), 0.f, 1.f);
    if(const char* e = std::getenv("OPENGOTHIC_TAAU_DEPTH_CLIP"))
      settings.taauDepthClip = std::clamp(std::strtof(e, nullptr), 0.f, 1.f);
    if(const char* e = std::getenv("OPENGOTHIC_TAAU_EDGE_BOX"))
      settings.taauEdgeBox = std::clamp(std::strtof(e, nullptr), 0.f, 1.f);
    if(const char* e = std::getenv("OPENGOTHIC_TAAU_MOVE_SPEED"))
      settings.taauMoveSpeed = std::clamp(std::strtof(e, nullptr), 0.01f, 64.f);
    if(const char* e = std::getenv("OPENGOTHIC_TAAU_HIST_SHARP"))
      settings.taauHistSharp = std::clamp(std::strtof(e, nullptr), 0.f, 2.f);
    if(const char* e = std::getenv("OPENGOTHIC_TAAU_MOVE_SHARE"))
      settings.taauMoveShare = std::clamp(std::strtof(e, nullptr), 0.f, 1.f);
    if(const char* e = std::getenv("OPENGOTHIC_TAAU_BOX_STATIC"))
      settings.taauBoxStatic = std::clamp(std::strtof(e, nullptr), 1.f, 1000.f);
    if(const char* e = std::getenv("OPENGOTHIC_TAAU_BOX_MOTION"))
      settings.taauBoxMotion = std::clamp(std::strtof(e, nullptr), 0.01f, 64.f);
    if(const char* e = std::getenv("OPENGOTHIC_TAAU_ALPHA"))
      settings.taauAlpha = std::clamp(std::strtof(e, nullptr), 0.01f, 1.f);
    if(const char* e = std::getenv("OPENGOTHIC_TAAU_KERNEL"))
      settings.taauKernel = std::clamp(std::strtof(e, nullptr), 0.f, 16.f);
    if(const char* e = std::getenv("OPENGOTHIC_TAAU_CLIP_TRUST"))
      settings.taauClipTrust = std::clamp(std::strtof(e, nullptr), 0.f, 64.f);
    if(const char* e = std::getenv("OPENGOTHIC_TAAU_GAMMA"))
      settings.taauGamma = std::clamp(std::strtof(e, nullptr), 0.25f, 4.f);
    settings.upscaleMipBiasSet = false;
    if(const char* e = std::getenv("OPENGOTHIC_UPSCALE_MIP_BIAS")) {
      settings.upscaleMipBiasSet = true;
      settings.upscaleMipBias    = std::clamp(std::strtof(e, nullptr), -3.f, 0.f);
      }
    static bool logged = false;
    if(!logged && (settings.renderScale>0 || settings.taau || std::getenv("OPENGOTHIC_UPSCALE")!=nullptr)) {
      logged = true;
      Log::i("render: upscale = ", settings.temporalUpscale ? "temporal" : (settings.taau ? "taau" : "off"),
             ", render scale = ",
             settings.renderScale, settings.upscaleMipBiasSet ? ", mip bias set = " : "",
             settings.upscaleMipBiasSet ? std::to_string(settings.upscaleMipBias) : std::string());
      if(settings.taau)
        Log::i("render: taau alpha = ", settings.taauAlpha, ", kernel = ", settings.taauKernel,
               ", clip trust = ", settings.taauClipTrust, ", gamma = ", settings.taauGamma,
               ", box static = ", settings.taauBoxStatic, ", box motion = ", settings.taauBoxMotion,
               ", move share = ", settings.taauMoveShare, ", move speed = ", settings.taauMoveSpeed,
               ", hist sharp = ", settings.taauHistSharp, ", move weight = ", settings.taauMoveWeight, ", depth tol = ", settings.taauDepthTol,
               ", depth clip = ", settings.taauDepthClip, ", edge box = ", settings.taauEdgeBox,
               ", anti flicker = ", settings.taauAntiFlicker);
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
  else if(settings.vsmEnabled && !settings.vsmLampSoft)
    lights.directLightPso = &shaders.lightsVsmHard;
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

  settings.vsmEnabled = !settings.vsmEnabled;

  auto& device = Resources::device();
  device.waitIdle();

  setupSettings();
  }

void Renderer::togglePathtrace() {
  settings.pathTraceEnabled = !settings.pathTraceEnabled;
  pt.numFrames = 0;
  setupSettings();
  }

void Renderer::onWorldChanged() {
  sky.lutIsInitialized = false;
  taa.valid            = false;
  ssao.valid           = false;
  camHistory.hasCur    = false;
  treeHistory.valid   = false;
  boughHiZDiag.valid  = false;
  gi.resetHistory      = true;
  wet.state            = Wetness::State{};
  wet.lastTick         = 0;
  motionBlur.lastTick  = 0;
  resetSkyFog();
  }

void Renderer::resetTemporal() {
  resetViewHistory();
  if(settings.giMethod==GiMethod::Probes && settings.zCloudShadowScale) {
    // GI still updates while streaming holds the world clock. Start its history at the first fixed step.
    gi.resetHistory = true;
    gi.frame        = 0;
    gi.frameTime    = 0;
    fogSky.hasLast  = false;
    fogSky.frame    = 0;
    eye.off();
    }
  }

void Renderer::resetViewHistory() {
  taa.valid  = false;
  ssao.valid = false;
  waterRefl.valid   = false;
  surfaceRefl.valid = false;
  sky.cloudValid    = false;
  sky.cloudFrame    = 0;
  sky.cloudCur      = 0;
  camHistory.hasCur = false;
  treeHistory.valid = false;
  boughHiZDiag.valid = false;
  taa.frame = 0;
  taa.cur   = 0;
  // the phase of the SSAO cycle picks each texel's quarter of the sample set: a history that starts at another
  // phase accumulates another picture, and the count of frames before the reset depends on the loading's wall time
  ssao.frame = 0;
  ssao.cur   = 0;
  }

void Renderer::updateCamera(const WorldView& wview, const Camera& camera) {
  proj        = camera.projective();
  viewProj    = camera.viewProj();
  viewProjLwc = camera.viewProjLwc();

  // without jitter: TAA, the SSAO history (also with the TAA off) and the motion vectors reproject by this pair
  Taa::View view;
  view.proj    = proj;
  view.viewLwc = camera.viewLwc();
  view.origin  = camera.originLwc();
  camHistory.continuous = camHistory.hasCur && camera.cuts()==camHistory.cuts &&
                          !Taa::isCameraJump(view, camHistory.cur);
  camHistory.prev   = camHistory.cur;
  camHistory.cur    = view;
  camHistory.cuts   = camera.cuts();
  camHistory.hasCur = true;

  for(size_t i=0; i<Resources::ShadowLayers; ++i)
    shadowMatrix[i] = camera.viewShadow(wview.mainLight().dir(),i);
  shadowMatrixVsm = camera.viewShadowVsm(wview.mainLight().dir());

  auto zNear = camera.zNear();
  auto zFar  = camera.zFar();
  clipInfo.x = zNear*zFar;
  clipInfo.y = zNear-zFar;
  clipInfo.z = zFar;
  }

bool Renderer::requiresRtScene() const {
  if(!Shaders::options().doRtScene)
    return false;

  if(settings.giMethod!=GiMethod::None || settings.pathTraceEnabled)
    return true;
  if(!settings.vsmEnabled)
    return true;
  if(Shaders::options().doRayQuery) {
    const auto requested = benchReflectionsMode>=0 ? Reflections::Mode(benchReflectionsMode) : settings.reflectionsMode;
    const auto resolved  = Reflections::resolveMode(requested, true, settings.zEnvMappingEnabled);
    if(resolved==Reflections::Mode::Rt || resolved==Reflections::Mode::Hybrid)
      return true;
    }
  return false;
  }

bool Renderer::requiresLightsTree() const {
  if(!Shaders::isLightsTreeSupported())
    return false;
  if(settings.giMethod==GiMethod::IrrC || settings.giMethod==GiMethod::Probes || settings.pathTraceEnabled)
    return true;
  return false;
  }

StorageImage& Renderer::usesImage3d(Tempest::StorageImage& ret, Tempest::TextureFormat frm, uint32_t w, uint32_t h, uint32_t d, bool mips) {
  if(ret.format()==frm && uint32_t(ret.w())==w && uint32_t(ret.h())==h && uint32_t(ret.d())==d && bool(ret.mipCount()>1)==mips)
    return ret;
  Resources::recycle(std::move(ret));
  ret = Resources::device().image3d(frm, w, h, d, mips);
  return ret;
  }

StorageImage& Renderer::usesImage2d(Tempest::StorageImage& ret, Tempest::TextureFormat frm, uint32_t w, uint32_t h, bool mips) {
  if(ret.format()==frm && uint32_t(ret.w())==w && uint32_t(ret.h())==h && ret.d()==1 && bool(ret.mipCount()>1)==mips)
    return ret;
  Resources::recycle(std::move(ret));
  ret = Resources::device().image2d(frm, w, h, mips);
  return ret;
  }

StorageImage& Renderer::usesImage2d(Tempest::StorageImage& ret, Tempest::TextureFormat frm, Tempest::Size size, bool mips) {
  if(ret.format()==frm && ret.size()==size && ret.d()==1 && (ret.mipCount()>1)==mips)
    return ret;
  Resources::recycle(std::move(ret));
  ret = Resources::device().image2d(frm, size, mips);
  return ret;
  }

ZBuffer& Renderer::usesZBuffer(Tempest::ZBuffer& ret, Tempest::TextureFormat frm, uint32_t w, uint32_t h) {
  if(textureCast<Texture2d&>(ret).format()==frm && uint32_t(ret.w())==w && uint32_t(ret.h())==h)
    return ret;
  Resources::recycle(std::move(ret));
  ret = Resources::device().zbuffer(frm, w, h);
  return ret;
  }

Attachment& Renderer::usesAttachment(Tempest::Attachment& ret, Tempest::TextureFormat frm, Tempest::Size size) {
  if(textureCast<Texture2d&>(ret).format()==frm && ret.size()==size)
    return ret;
  Resources::recycle(std::move(ret));
  ret = Resources::device().attachment(frm, size);
  return ret;
  }

Attachment& Renderer::usesAttachment(Tempest::Attachment& ret, Tempest::TextureFormat frm, uint32_t w, uint32_t h) {
  if(textureCast<Texture2d&>(ret).format()==frm && uint32_t(ret.w())==w && uint32_t(ret.h())==h)
    return ret;
  Resources::recycle(std::move(ret));
  ret = Resources::device().attachment(frm, w, h);
  return ret;
  }

StorageBuffer& Renderer::usesSsbo(Tempest::StorageBuffer& ret, size_t size) {
  if(ret.byteSize()==size)
    return ret;
  Resources::recycle(std::move(ret));
  ret = Resources::device().ssbo(Uninitialized, size);
  return ret;
  }

StorageBuffer& Renderer::usesSsboInit(Tempest::StorageBuffer& ret, size_t size) {
  if(ret.byteSize()==size)
    return ret;
  Resources::recycle(std::move(ret));
  ret = Resources::device().ssbo(nullptr, size);
  return ret;
  }

void Renderer::prepareUniforms(WorldView& wview) {
  const Texture2d* sh[Resources::ShadowLayers] = {};
  for(size_t i=0; i<Resources::ShadowLayers; ++i)
    if(!shadowMap[i].isEmpty()) {
      sh[i] = &textureCast<const Texture2d&>(shadowMap[i]);
      }
  wview.setShadowMaps(sh);
  wview.setVirtualShadowMap(settings.vsmEnabled, vsm.pageData, vsm.pageTbl, vsm.pageHiZ, vsm.pageList);

  wview.setHiZ(textureCast<const Texture2d&>(hiz.hiZ));
  wview.setGbuffer(textureCast<const Texture2d&>(gbufDiffuse), textureCast<const Texture2d&>(gbufNormal));
  wview.setSceneImages(textureCast<const Texture2d&>(sceneOpaque), textureCast<const Texture2d&>(sceneDepth), zbuffer);
  wview.setFog(sky.fogLut3D, sky.fogLut3DMs);
  wview.setWindEnabled(settings.zWindEnabled, settings.windPeriod);
  if(auto* physics = GameServices::inst().physicsWorld())
    wview.setClothWind(physics->clothEnabled(),physics->cloth().windScale());
  }

void Renderer::resetViewport(Tempest::Size res, Tempest::Size fullRes) {
  auto& device = Resources::device();
  device.waitIdle();

  const uint32_t w = uint32_t(res.w);
  const uint32_t h = uint32_t(res.h);

  // the temporal upscale (graphics plan 1g): MetalFX makes the frame of the swapchain's size from the jittered one,
  // and bloom and tonemapping go on in that size
  const bool     temporalOn = useTemporalUpscale(res, fullRes);
  const uint32_t bw         = temporalOn ? uint32_t(fullRes.w) : w;
  const uint32_t bh         = temporalOn ? uint32_t(fullRes.h) : h;

  sceneLinear = device.attachment(TextureFormat::R11G11B10UF,w,h);
  for(size_t i=0; i<bloomChain.size(); ++i)
    bloomChain[i] = settings.bloomEnabled ? device.attachment(TextureFormat::R11G11B10UF,
                                                              std::max(bw>>(i+1),1u), std::max(bh>>(i+1),1u)) : Attachment();

  if(temporalOn) {
    temporal.taau    = settings.taau;
    temporal.outSize = Size(int(bw), int(bh));
    temporal.motion  = temporal.taau ? Attachment() : device.attachment(TextureFormat::RG16F, w, h);
    for(auto& b : temporal.boxMid)
      b = temporal.taau ? device.attachment(TextureFormat::RGBA16F, w, h) : Attachment();
    for(auto& b : temporal.boxExt)
      b = temporal.taau ? device.attachment(TextureFormat::RGBA16F, w, h) : Attachment();
    for(auto& d : temporal.depth)
      d = temporal.taau ? device.attachment(TextureFormat::RGBA16F, w, h) : Attachment();
    temporal.flags   = temporal.taau ? device.attachment(TextureFormat::RG8, w, h) : Attachment();
    temporal.output  = temporal.taau ? StorageImage() : device.image2d(TextureFormat::R11G11B10UF, bw, bh);
    temporal.phases  = Taa::upscalePhases(w, h, bw, bh);
    // MetalFX takes Apple's log2(in/out) - 1; our own resolve half a level less sharp, as TAA's -0.5 at 100 %
    temporal.mipBias = settings.upscaleMipBiasSet ? settings.upscaleMipBias
                                                  : Taa::upscaleMipBias(w, bw) + (temporal.taau ? 0.5f : 0.f);
    Log::i("render: temporal upscale ", temporal.taau ? "(taau) " : "", w, "x", h, " -> ", bw, "x", bh,
           ", phases = ", temporal.phases, ", mip bias = ", temporal.mipBias);
    } else {
    temporal.taau    = false;
    temporal.outSize = Size(0, 0);
    temporal.motion  = Attachment();
    temporal.boxMid[0] = Attachment();
    temporal.boxMid[1] = Attachment();
    temporal.boxExt[0] = Attachment();
    temporal.boxExt[1] = Attachment();
    temporal.depth[0] = Attachment();
    temporal.depth[1] = Attachment();
    temporal.flags    = Attachment();
    temporal.output  = StorageImage();
    }

  // TAA: the frame resolved with the history is written into `output`, which then swaps with sceneLinear
  if(settings.taaEnabled && temporalOn && temporal.taau) {
    // our own upscale: the history is the frame, at the swapchain's size; the tonemapping sharpens it on the way out
    taa.output     = Attachment();
    taa.history[0] = device.attachment(TextureFormat::RGBA16F,bw,bh);
    taa.history[1] = device.attachment(TextureFormat::RGBA16F,bw,bh);
    }
  else if(settings.taaEnabled && !temporalOn) {
    taa.output     = device.attachment(TextureFormat::R11G11B10UF,w,h);
    taa.history[0] = device.attachment(TextureFormat::RGBA16F,w,h);
    taa.history[1] = device.attachment(TextureFormat::RGBA16F,w,h);
    } else {
    taa.output     = Attachment();
    taa.history[0] = Attachment();
    taa.history[1] = Attachment();
    }
  taa.valid = false;
  waterRefl.valid   = false;
  surfaceRefl.valid = false;

  if(settings.aaEnabled) {
    cmaa2.workingEdges               = device.image2d(TextureFormat::R8, (w + 1) / 2, h);
    cmaa2.shapeCandidates            = device.ssbo(Tempest::Uninitialized, w * h / 4 * sizeof(uint32_t));
    cmaa2.deferredBlendLocationList  = device.ssbo(Tempest::Uninitialized, (w * h + 3) / 6 * sizeof(uint32_t));
    cmaa2.deferredBlendItemList      = device.ssbo(Tempest::Uninitialized, w * h * sizeof(uint32_t));
    cmaa2.deferredBlendItemListHeads = device.image2d(TextureFormat::R32U, (w + 1) / 2, (h + 1) / 2);
    cmaa2.controlBuffer              = device.ssbo(nullptr, 5 * sizeof(uint32_t));
    cmaa2.indirectBuffer             = device.ssbo(nullptr, sizeof(DispatchIndirectCommand) + sizeof(DrawIndirectCommand));
    }

  if(settings.spatialUpscale && res!=fullRes && !temporalOn) {
    upscale.input  = device.attachment(TextureFormat::RGBA8, w, h);
    upscale.output = device.image2d(TextureFormat::RGBA8, uint32_t(fullRes.w), uint32_t(fullRes.h));
    } else {
    upscale.input  = Attachment();
    upscale.output = StorageImage();
    }

  zbuffer = device.zbuffer(zBufferFormat,w,h);
  treeHistory.valid = false;
  boughHiZDiag.valid = false;
  if(res!=fullRes)
    zbufferUi = device.zbuffer(zBufferFormat, fullRes); else
    zbufferUi = ZBuffer();

  uint32_t pw = nextPot(w);
  uint32_t ph = nextPot(h);

  uint32_t hw = pw;
  uint32_t hh = ph;
  while(hw>64 || hh>64) {
    hw = std::max(1u, (hw+1)/2u);
    hh = std::max(1u, (hh+1)/2u);
    }

  hiz.hiZ       = device.image2d(TextureFormat::R16,  hw, hh, true);

  sceneOpaque   = device.attachment(TextureFormat::R11G11B10UF,w,h);
  sceneHaze     = Attachment();
  sceneDepth    = device.attachment(TextureFormat::R32F,       w,h);

  gbufDiffuse   = device.attachment(TextureFormat::RGBA8,w,h);
  gbufNormal    = device.attachment(TextureFormat::R32U, w,h);
  if(Shaders::options().doMaterialMaps)
    gbufOrm = device.attachment(TextureFormat::RGBA8, w,h);
  wet.diffuse = Attachment();
  wet.normal  = Attachment();
  wet.orm     = Attachment();
  sky.volLight = Attachment();
  worldDecals.resetAttachments();
  sky.cloudRaw        = Attachment();
  sky.cloudHistory[0] = Attachment();
  sky.cloudHistory[1] = Attachment();
  sky.cloudValid      = false;
  // RG16F is a required colour attachment format in Vulkan and Metal; the wider one only where a device lacks it
  const bool rg16f = device.properties().hasAttachFormat(TextureFormat::RG16F);
  gbufMotion    = device.attachment(rg16f ? TextureFormat::RG16F : TextureFormat::RGBA16F, w,h);
  // the TAA reactive mask: the translucent pipelines write it also without TAA (graphics plan 1v)
  taa.reactive  = device.attachment(TextureFormat::R8, w,h);

  ssao     = decltype(ssao)();
  epipolar = decltype(epipolar)();
  vsm      = decltype(vsm)();

  // volumetric sky
  sky.occlusionLut = StorageImage();

  resetSkyFog();
  }

void Renderer::resetShadowmap() {
  auto& device = Resources::device();

  for(int i=0; i<Resources::ShadowLayers; ++i)
    Resources::recycle(std::move(shadowMap[i]));

  // the probes of -gi 1 light their hits with a shadow ray (probe_lighting.comp): no cascade for them under VSM
  const bool forceSm1 = (settings.giMethod==GiMethod::IrrC || settings.pathTraceEnabled);
  for(int i=0; i<Resources::ShadowLayers; ++i) {
    if(!(i==1 && forceSm1)) {
      if(settings.vsmEnabled)
        continue; //TODO: support vsm in gi code
      }
    shadowMap[i] = device.zbuffer(shadowFormat, settings.shadowResolution, settings.shadowResolution);
    }
  }

void Renderer::drawScene(Attachment& result, Encoder<CommandBuffer>& cmd, uint8_t fId, bool sceneActive) {
  prepareScene(result,cmd,fId,sceneActive);
  recordScene(result,cmd,fId,sceneActive);
  }

void Renderer::prepareScene(Attachment& result, Encoder<CommandBuffer>& cmd, uint8_t fId, bool sceneActive) {
  readBoughHiZDepth(fId);
  auto wview  = GameServices::inst().worldView();
  auto camera = GameServices::inst().camera();

  if(sceneActive && wview!=nullptr && camera!=nullptr) {
    prepareFrame(result, cmd, fId, *wview, *camera);
    } else {
    taa.valid = false;
  waterRefl.valid   = false;
  surfaceRefl.valid = false; // a video or no world: the next world frame starts over
    sky.cloudValid    = false;
    boughHiZDiag.valid = false;
    }
  }

void Renderer::recordScene(Attachment& result, Encoder<CommandBuffer>& cmd, uint8_t fId, bool sceneActive) {
  auto wview  = GameServices::inst().worldView();
  auto camera = GameServices::inst().camera();

  if(sceneActive && wview!=nullptr && camera!=nullptr) {
    recordFrame(result, cmd, fId, *wview, *camera);
    cmd.setFramebuffer({{result, Tempest::Preserve, Tempest::Preserve}});
    } else {
    cmd.setFramebuffer({{result, Vec4(), Tempest::Preserve}});
    }
  }

Tempest::ZBuffer& Renderer::uiDepthBuffer() {
  return (zbufferUi.isEmpty() ? zbuffer : zbufferUi);
  }

void Renderer::dbgDraw(Tempest::Painter& p) {
  static bool dbg = false;
  if(!dbg)
    return;

  std::vector<const Texture2d*> tex;
  //tex.push_back(&textureCast(hiz.hiZ));
  //tex.push_back(&textureCast(hiz.smProj));
  //tex.push_back(&textureCast(hiz.hiZSm1));
  //tex.push_back(&textureCast(shadowMap[1]));
  //tex.push_back(&textureCast<const Texture2d&>(shadowMap[0]));
  //tex.push_back(&textureCast<const Texture2d&>(vsm.pageData));
  tex.push_back(&textureCast<const Texture2d&>(surf.irrImage));

  static int size = 400;
  int left = 10;
  for(auto& t:tex) {
    p.setBrush(Brush(*t,Painter::NoBlend,ClampMode::ClampToBorder));
    auto sz = Size(p.brush().w(),p.brush().h());
    if(sz.isEmpty())
      continue;
    while(sz.w<size && sz.h<size) {
      sz.w *= 2;
      sz.h *= 2;
      }
    while(sz.w>size*2 || sz.h>size*2) {
      sz.w = (sz.w+1)/2;
      sz.h = (sz.h+1)/2;
      }
    p.drawRect(left,50,sz.w,sz.h,
               0,0,p.brush().w(),p.brush().h());
    left += (sz.w+10);
    }
  }

void Renderer::draw(Tempest::Attachment& result, Encoder<CommandBuffer>& cmd, uint8_t fId, WorldView& wview, const Camera& camera) {
  prepareFrame(result,cmd,fId,wview,camera);
  recordFrame(result,cmd,fId,wview,camera);
  }

void Renderer::prepareFrame(Tempest::Attachment& result, Encoder<CommandBuffer>& cmd, uint8_t fId, WorldView& wview, const Camera& camera) {
  FrameProfile::Scope mainTiming(FrameProfile::Zone::EncodeMain);
  const auto gameTime  = GameServices::inst().worldTime();
  const auto tickCount = GameServices::inst().worldTickCount();

  shaders.waitCompiler();

  auto res = internalResolution(result.size());
  // With TAA a screenshot (bench `shot`, every frame of `rec`) is drawn at the internal resolution it is the size of:
  // otherwise its smaller internal size would rebuild the viewport, and the history with it, at every capture
  const bool shotNative = taa.shot && settings.taaEnabled && result.size()==zbuffer.size();
  if(shotNative)
    res = zbuffer.size();
  // a switch between TAA and CMAA2 (settings) needs their buffers; the temporal upscale its own, of the frame's size
  const bool aaReady  = !settings.aaEnabled  || !cmaa2.workingEdges.isEmpty();
  const bool taaReady = !settings.taaEnabled ||
                        (useTemporalUpscale(res, result.size()) ? temporal.outSize==result.size()
                                                                : !taa.output.isEmpty());
  if(res!=zbuffer.size() || !aaReady || !taaReady) {
    resetViewport(res, result.size());
    }

  if(requiresRtScene())
    wview.updateRtScene(cmd, fId);
  wview.updateLights(gameTime);
  gi.dayTime = gameTime;

  if(requiresLightsTree())
    prepareLightsBvh(cmd, wview);

  updateCamera(wview, camera);
  updateEye(fId, camera);
  updateFogSky(camera);
  wview.setLandscapeMask(captureLandscapeDepth);
  if(captureLandscapeDepth) {
    wview.setJitter(nullptr);
    wview.setMipBias(0);
    wview.setTaaFrame(false, false, 0);
    } else {
    prepareTaa(wview, camera);
    }
  if(treeProbe!=nullptr)
    wview.setTreeOcclusionProbe(treeProbe->verify);
  prepareMotion(wview);
  wview.setTaaReactiveLref(settings.taaReactiveLref);
  wview.setVsmLampNear(settings.vsmLampNearCm);
  wview.setLampNearKnee(settings.lampNearKnee);
  // the faces are two-sided only where the mesh shader draws them (main.vert); the vertex path culls as before
  wview.setVsmLampSides(!Shaders::options().doMeshShading ? 1u : (benchVsmLampSides!=0 ? benchVsmLampSides : settings.vsmLampSides));

  wview.setVsmStudy(benchVsmStudy);
  // Rain wetness & puddle state (0.000 ms GPU when dry; runs deferred WetSurfaces pass when wetness > 0.001).
  {
    const bool allowWet = settings.rainWetnessEnabled && !captureLandscapeDepth && !settings.pathTraceEnabled &&
                          treeProbe==nullptr;
    if(!allowWet) {
      wet.state           = Wetness::State{};
      wet.activeThisFrame = false;
      } else if(benchRain>=0.f || benchWetness>=0.f) {
      const float r = benchRain>=0.f ? benchRain : GameServices::inst().worldRainIntensity();
      wet.state           = Wetness::makeInstant(r, benchWetness);
      wet.activeThisFrame = wet.state.wetness > 0.001f;
      } else {
      const float targetRain = GameServices::inst().worldRainIntensity();
      const float dtSec      = (wet.lastTick==0 || tickCount<wet.lastTick)
                                   ? 0.f
                                   : std::min(float(tickCount - wet.lastTick) * 0.001f, 1.f);
      Wetness::step(wet.state, dtSec, targetRain, wview.mainLight().dir().y);
      wet.activeThisFrame = wet.state.wetness > 0.001f;
      }
    wet.lastTick = tickCount;
    wet.timeMs   = tickCount;
    wview.setHairWeatherWetness(wet.state, allowWet && (benchRain>=0.f || benchWetness>=0.f),
                                wview.mainLight().dir().y);
    }

  // Projected PBR world decals (step D5): prepared before SurfaceRefl so hasActiveOrm() sees decal ORM.
  if(!captureLandscapeDepth && !settings.pathTraceEnabled && treeProbe==nullptr)
    worldDecals.prepare(fId, wview.worldDecals(), camera.listenerPosition().pos);
  else
    worldDecals.setInactive();

  // Water shoreline foam, caustics & wet shore band (Stage 6 / B8): before SurfaceRefl so hasActiveOrm() sees shore ORM.
  {
    const bool allowShore = WaterShore::resolveEnabled(settings.waterShoreEnabled, benchWaterShore) &&
                            !captureLandscapeDepth && !settings.pathTraceEnabled && treeProbe==nullptr;
    wview.sceneGlobals().setWaterShore(allowShore);
    wview.waterShore().update(camera.listenerPosition().pos, allowShore);
    if(wview.waterShore().active())
      wet.activeThisFrame = true;

    const bool allowWf = Waterfalls::resolveEnabled(settings.waterfallsEnabled, benchWaterfalls) &&
                         !captureLandscapeDepth && !settings.pathTraceEnabled && treeProbe==nullptr;
    wview.waterfalls().update(fId, camera.listenerPosition().pos, allowWf);
    wview.sceneGlobals().setWaterfalls(allowWf, wview.waterfalls().plungeZones(), wview.waterfalls().plungeDirs());
    if(wview.waterfalls().hasSpray())
      wet.activeThisFrame = true;

    const bool allowRiver = RiverFlow::resolveEnabled(settings.riverFlowEnabled, benchRiverFlow) &&
                            !captureLandscapeDepth && !settings.pathTraceEnabled && treeProbe==nullptr;
    wview.rivers().setPlunges(allowWf ? wview.waterfalls().plungeZones().data() : nullptr,
                              allowWf ? wview.waterfalls().plungeDirs().data()  : nullptr);
    wview.rivers().update(camera.listenerPosition().pos, tickCount, allowRiver);
    const auto& rfp = wview.rivers().flowParams();
    const auto& rsp = wview.rivers().simParams();
    wview.sceneGlobals().setRiverFlow(
        allowRiver,
        wview.rivers().flowActive() ? Vec4(rfp.originX, rfp.originZ, rfp.invExtent, 1.f) : Vec4(),
        wview.rivers().flowActive() ? &wview.rivers().flowTexture() : nullptr,
        wview.rivers().simActive()  ? Vec4(rsp.originX, rsp.originZ, rsp.invExtent, 1.f) : Vec4(),
        wview.rivers().simActive()  ? &wview.rivers().simReadImage() : nullptr);

    wview.elementalField().setGlobalRain(wet.state.wetness);
    if(wview.envField().active())
      wet.activeThisFrame = true;
    }
  prepareLandscapeBlend(wview);

  // Height-map Parallax Occlusion Mapping (step D4): toggled live via VF2_PARALLAX & pomParams.x.
  {
    const bool  pomOn    = (benchParallax>=0) ? (benchParallax!=0) : settings.parallaxEnabled;
    const float pomScale = (benchParallax>=0) ? benchParallaxScaleMul : 1.f;
    wview.setParallax(pomOn && !captureLandscapeDepth, pomScale);
    }

  // Volumetric 3D clouds, ground cloud shadows & rain/storm sky (Stage 6 / B8).
  {
    const bool  cloudsOn  = (benchVolumetricClouds>=0) ? (benchVolumetricClouds!=0) : settings.volumetricCloudsEnabled;
    const bool  allowCld  = cloudsOn && !captureLandscapeDepth && !settings.pathTraceEnabled && treeProbe==nullptr;
    const float rainLevel = benchRain>=0.f ? benchRain : GameServices::inst().worldRainIntensity();
    const float covOver   = (benchVolumetricClouds>=0) ? benchCloudCoverage : -1.f;
    const auto  cp        = VolumetricClouds::evaluate(allowCld, rainLevel, wet.state.wetness, covOver, tickCount);
    wview.setClouds(cp.cloudParams, cp.cloudWind);
    if(allowCld) {
      if(sky.lastCloudCoverage>=0.f &&
         (std::abs(cp.cloudParams.x - sky.lastCloudCoverage) > 0.04f ||
          std::abs(cp.cloudParams.z - sky.lastCloudStorm)    > 0.04f)) {
        sky.cloudValid = false;
        }
      sky.lastCloudCoverage = cp.cloudParams.x;
      sky.lastCloudStorm    = cp.cloudParams.z;
      } else {
      sky.cloudValid        = false;
      sky.lastCloudCoverage = -1.f;
      sky.lastCloudStorm    = -1.f;
      }
    sky.cloudsActiveThisFrame = allowCld;
    }

  {
    const auto requestedRefl = (benchReflectionsMode>=0 && benchReflectionsMode<=int32_t(Reflections::Mode::Hybrid))
                                 ? Reflections::Mode(benchReflectionsMode)
                                 : settings.reflectionsMode;
    const bool hasRt         = Shaders::options().doRayQuery && !wview.sceneGlobals().rtScene.tlas.isEmpty();
    const bool hasOrm        = hasActiveOrm();
    const auto reflMode      = Reflections::resolveMode(requestedRefl, hasRt, settings.zEnvMappingEnabled);
    const bool probeSpecular = (reflMode!=Reflections::Mode::Sky) && settings.giMethod==GiMethod::Probes && hasOrm;
    const bool surfaceReflOn = (reflMode==Reflections::Mode::Rt || reflMode==Reflections::Mode::Hybrid) &&
                               hasRt && hasOrm && !captureLandscapeDepth;
    wview.setReflectionsFlags(probeSpecular, surfaceReflOn);
    surfaceRefl.activeThisFrame = surfaceReflOn;
    if(!surfaceReflOn)
      surfaceRefl.valid = false;
    }

  // Human skin subsurface scattering (Separable SSS + skin BRDF wrap & dual-lobe sebum specular).
  // Uses gbufDiffuse.a (GBufSkinBits) + gbufNormal + zbuffer, so it works with or without MATERIAL_MAPS.
  {
    const bool sssOn = (benchSkinSss>=0) ? (benchSkinSss!=0) : settings.skinSssEnabled;
    const bool active = sssOn && !captureLandscapeDepth && !settings.pathTraceEnabled && treeProbe==nullptr;
    wview.setSkinSss(active);
    sss.activeThisFrame = active;
    sss.widthCm         = (benchSkinSss>=0 && benchSkinSssWidthCm>0.1f) ? benchSkinSssWidthCm : 2.6f;
    sss.strength        = (benchSkinSss>=0) ? benchSkinSssStrength : 1.f;
    }

  static bool updFr = true;
  if(updFr){
    if(wview.mainLight().dir().y>Camera::minShadowY) {
      frustrum[SceneGlobals::V_Shadow0].make(shadowMatrix[0],shadowMap[0].w(),shadowMap[0].h());
      frustrum[SceneGlobals::V_Shadow1].make(shadowMatrix[1],shadowMap[1].w(),shadowMap[1].h());
      } else {
      frustrum[SceneGlobals::V_Shadow0].clear();
      frustrum[SceneGlobals::V_Shadow1].clear();
      }
    frustrum[SceneGlobals::V_Main].make(viewProj,zbuffer.w(),zbuffer.h());
    frustrum[SceneGlobals::V_HiZ] = frustrum[SceneGlobals::V_Main];
    frustrum[SceneGlobals::V_Vsm] = frustrum[SceneGlobals::V_Shadow1]; //TODO: remove
    wview.updateFrustrum(frustrum);
    }

  if(auto* physics = GameServices::inst().physicsWorld()) {
    // Keep a margin around the camera view so a turning camera resumes cloth
    // before it becomes visible. The physics tick owns a copy of these planes.
    physics->cloth().setVisibilityTest([view = frustrum[SceneGlobals::V_Main]](const Vec3& center, float radius) {
      return view.testPoint(center,radius+200.f);
      });
    }

  { FrameProfile::Scope z(FrameProfile::Zone::PrepareUniforms); prepareUniforms(wview); }
  wview.preFrameUpdate(camera, tickCount, fId);
  wview.prepareGlobals(cmd,fId);

  // Prep, ahead of the recording: the blood and grass CPU lists are built here, so recording only reads them
  // (BloodDecals::draw, GrassField::draw). The guards keep the frames that never drew them (path trace, landscape
  // depth capture, tree probe) from preparing them.
  if(!captureLandscapeDepth && !settings.pathTraceEnabled) {
    wview.prepareGrassCpu(fId);
    wview.prepareHair(fId);
    }
  const auto* bloodWorld = GameServices::inst().bloodDecalSource();
  const bool bloodReady = !captureLandscapeDepth && !settings.pathTraceEnabled && treeProbe==nullptr &&
                          bloodWorld!=nullptr &&
                          blood.prepare(fId, *bloodWorld, wview.sceneGlobals(), camera.listenerPosition().pos);
  prepBloodReady = bloodReady;
  prepShotNative = shotNative;
  prepInWater    = camera.isInWater();

  // Dialogue Depth of Field state (0.000 ms during normal gameplay; smooth 0.25 s fade on enter/exit).
  {
    const auto dofMode = (benchDofMode>=0 && benchDofMode<=int32_t(Dof::Mode::On))
                             ? Dof::Mode(benchDofMode)
                             : settings.dofMode;
    const bool wantDof = !prepInWater && !captureLandscapeDepth && !settings.pathTraceEnabled && treeProbe==nullptr &&
                         (dofMode==Dof::Mode::On || (dofMode==Dof::Mode::Dialog && camera.isDialog()));
    const float targetBlend = wantDof ? 1.f : 0.f;
    if(benchDofMode>=0 || dof.lastTick==0 || tickCount<dof.lastTick) {
      dof.blend = targetBlend;
      } else {
      const float dtSec = std::min(float(tickCount - dof.lastTick) * 0.001f, 0.1f);
      const float step  = dtSec / 0.25f;
      if(dof.blend < targetBlend)
        dof.blend = std::min(targetBlend, dof.blend + step);
      else if(dof.blend > targetBlend)
        dof.blend = std::max(targetBlend, dof.blend - step);
      }
    dof.lastTick        = tickCount;
    dof.focusDistCm     = (benchDofMode>=0 && benchDofFocusCm > 10.f) ? benchDofFocusCm : camera.dialogFocusDist();
    dof.strength        = (benchDofMode>=0) ? benchDofStrength : 1.f;
    dof.activeThisFrame = (dof.blend > 0.002f);
    }
  prepareMotionBlur(tickCount);

  // Color grading evaluated on CPU from sun elevation + underwater + dialogue blend; GPU tonemapping.frag
  // blends smoothly toward warm indoor balance via live scene.fogSkyVis.
  {
    const auto gMode = (benchGradingMode>=0 && benchGradingMode<=int32_t(Grading::Mode::Vivid))
                           ? Grading::Mode(benchGradingMode)
                           : settings.gradingMode;
    const float sunY = wview.mainLight().dir().y;
    prepGrading = Grading::evaluate(gMode, sunY, 1.f, prepInWater, dof.blend);
    if(gMode==Grading::Mode::Off || prepInWater)
      prepIndoorWarmth = 0.f;
    else if(gMode==Grading::Mode::Gothic)
      prepIndoorWarmth = 0.06f;
    else if(gMode==Grading::Mode::Vivid)
      prepIndoorWarmth = 0.05f;
    else
      prepIndoorWarmth = 0.04f;
    }

  prepareHistoryVerify();
  }

void Renderer::recordFrame(Tempest::Attachment& result, Encoder<CommandBuffer>& cmd, uint8_t fId, WorldView& wview, const Camera& camera) {
  FrameProfile::Scope recTiming(FrameProfile::Zone::EncodeRecord);
  const bool bloodReady = prepBloodReady;
  const bool shotNative = prepShotNative;
  if(settings.pathTraceEnabled && !captureLandscapeDepth) {
    treeHistory.valid = false;
    boughHiZDiag.valid = false;
    ssao.valid = false; // no SSAO in this frame: its history is not the frame before the next one
    drawPathtrace(cmd, wview, fId);
    FrameProfile::Scope postTiming(FrameProfile::Zone::EncodePost);
    cmd.setDebugMarker("Tonemapping");
    drawTonemapping(result, cmd, wview);
    postTiming.finish();
    wview.postFrameupdate();
    return;
    }

  { FrameProfile::Scope z(FrameProfile::Zone::VisibilityCpu); wview.visibilityPass(cmd, 0); }
  if(!captureLandscapeDepth) {
    FrameProfile::Scope z(FrameProfile::Zone::SkyPrepare);
    prepareSky(cmd, wview);
    prepareWaterfalls(cmd, wview, wview.sceneGlobals().tickCount);
    prepareRivers(cmd, wview, wview.sceneGlobals().tickCount);
    }

  // The SSAO depth sampler copies every texel when its output is full size.
  const auto copyProbeDepth = [&](StorageImage& dst) {
    cmd.setFramebuffer({});
    cmd.setBinding(0, zbuffer, Sampler::nearest());
    cmd.setBinding(1, usesImage2d(dst, TextureFormat::R32F, zbuffer.size()));
    cmd.setPipeline(shaders.ssaoDepth);
    cmd.dispatchThreads(dst.size());
    };

  const auto hiddenTypes = DrawCommands::hiddenTypes;
  if(captureLandscapeDepth)
    DrawCommands::hiddenTypes = ~(1u << DrawCommands::Landscape);
  drawHiZ (cmd, wview);
  buildHiZ(cmd);
  if(treeProbe!=nullptr)
    copyProbeDepth(treeProbe->occluderDepth);

  const auto& verify = treeHistory.request;
  const bool historyView = !taa.shot && treeProbe==nullptr && !captureLandscapeDepth;
  const bool history = historyView && DrawCommands::treeHistoryEnabled() &&
                       wview.treeHistoryCommands().prepareHistory(cmd, textureCast<const Texture2d&>(
                           usesAttachment(treeHistory.winners, TextureFormat::R32U, zbuffer.size())), fId);
  { FrameProfile::Scope z(FrameProfile::Zone::VisibilityCpu);
  wview.visibilityPass(cmd, 1, history);
  if(treeProbe==nullptr && !captureLandscapeDepth)
    wview.visibilityStats(cmd, fId);
    }
  if(!captureLandscapeDepth) {
    wview.simulateHair(cmd, fId);
    wview.simulateClothGpu(cmd, fId);
    }
  if(history) {
    FrameProfile::Scope z(FrameProfile::Zone::GBufferRecord);
    const bool rebuiltTextureBank = wview.drawBuckets().textureBankRebuilt();
    if(rebuiltTextureBank)
      cmd.setGraphicsDescriptorArrayReuse(true);
    drawTreeHistory(cmd, fId, wview, verify);
    if(rebuiltTextureBank)
      cmd.setGraphicsDescriptorArrayReuse(false);
    } else {
    if(historyView) {
      treeHistory.valid = false;
      boughHiZDiag.valid = false;
      }
    treeHistory.verifyFailed = bool(verify);
    { FrameProfile::Scope z(FrameProfile::Zone::GBufferRecord);
    if(!captureLandscapeDepth)
      wview.prepareGrass(cmd, fId, textureCast<const Texture2d&>(hiz.hiZ));
    drawGBuffer(cmd, fId, wview);
      }
    }
  if(captureLandscapeDepth) {
    // Water is a separate depth-writing landscape pass. Give it valid inputs
    // without composing sky, fog, reflections, or the rest of the scene.
    cmd.setFramebuffer({{sceneLinear, Vec4(), Tempest::Preserve}});
    stashSceneAux(cmd);
    drawGWater(cmd, wview);
    DrawCommands::hiddenTypes = hiddenTypes;
    copyProbeDepth(landscapeDepth);
    wview.postFrameupdate();
    return;
    }
  if(treeProbe!=nullptr) {
    copyProbeDepth(treeProbe->mainDepth);
    wview.postFrameupdate();
    return;
    }
  if(bloodReady)
    blood.draw(cmd, fId, wview.sceneGlobals(), gbufDiffuse, Shaders::options().doMaterialMaps ? &gbufOrm : nullptr,
               gbufNormal, zbuffer);
  if(worldDecals.activeThisFrame())
    worldDecals.draw(cmd, fId, wview.sceneGlobals(), gbufDiffuse, gbufNormal,
                     Shaders::options().doMaterialMaps ? &gbufOrm : nullptr, zbuffer);
  if(wet.activeThisFrame)
    drawWetSurfaces(cmd, wview);
  const auto grassStudy = taa.shot && Shaders::options().doMaterialMaps ? GrassContact::study() : GrassContact::None;
  const bool grassRay = Shaders::options().doMaterialMaps && wview.sceneGlobals().grassContactActive();
  const bool useGrassMask = grassRay && GrassContact::maskEnabled();
  const bool buildGrassMask = useGrassMask || (grassRay && grassStudy==GrassContact::Compare);
  if(buildGrassMask) {
    constexpr uint32_t tile = GrassContact::MaskTilePixels;
    const uint32_t w = (uint32_t(gbufDiffuse.w()) + tile - 1) / tile;
    const uint32_t h = (uint32_t(gbufDiffuse.h()) + tile - 1) / tile;
    auto& mask = usesImage2d(grassContactMask, TextureFormat::R32U, w, h);
    cmd.setFramebuffer({});
    cmd.setDebugMarker("GrassContactMask");
    cmd.setBinding(0, gbufDiffuse, Sampler::nearest(ClampMode::ClampToEdge));
    cmd.setBinding(1, mask);
    cmd.setPipeline(shaders.grassContactMask);
    cmd.dispatch(w, h);
    }
  // SSAO needs only the depth: ahead of the shadow maps its compute runs under their vertex work on Metal
  prepareSSAO(cmd, wview);

  drawShadowMap(cmd, fId, wview);
  prepareEpipolar(cmd, wview);

  drawVsm(cmd, fId, wview);

  { FrameProfile::Scope timing(FrameProfile::Zone::EncodeMain); prepareIrradiance(cmd, wview); }
  prepareExposure(cmd, wview);
  FrameProfile::Scope lightingTiming(FrameProfile::Zone::EncodeMain);
  { FrameProfile::Scope z(FrameProfile::Zone::LightingPrep);
  prepareFogSkyVis(cmd, wview);
  prepareFog (cmd, wview);
  prepareClouds(cmd, wview);
  prepareGi  (cmd, fId, wview);
  prepareSurfels(cmd, wview);
    }

  if(grassStudy!=GrassContact::None) {
    // Capture the shader's classes directly, before any exposure, fog or antialiasing.
    grassContactDiagnostic = Resources::device().attachment(TextureFormat::RGBA8, uint32_t(zbuffer.w()), uint32_t(zbuffer.h()));
    cmd.setFramebuffer({{grassContactDiagnostic, Vec4(), Tempest::Preserve}}, {zbuffer, Tempest::Readonly});
    drawShadowResolve(cmd, wview, buildGrassMask, grassStudy);
    }

  // Below Camera::minShadowY (< 0), sky_exposure sets sunOcclusion=0 so direct_light writes vec4(0) everywhere.
  const bool sunActive = wview.mainLight().dir().y > Camera::minShadowY;
  if(sunActive) {
    cmd.setFramebuffer({{sceneLinear, Tempest::Discard, Tempest::Preserve}}, {zbuffer, Tempest::Readonly});
    drawShadowResolve(cmd, wview, useGrassMask, GrassContact::None);
    } else {
    cmd.setFramebuffer({{sceneLinear, Vec4(), Tempest::Preserve}}, {zbuffer, Tempest::Readonly});
    }
  drawAmbient(cmd, wview);
  drawLights(cmd, wview);
  drawSky(cmd, wview);
  drawLightTreeDbg(sceneLinear, cmd, wview);
  if(sss.activeThisFrame)
    drawSkinSss(cmd, wview);

  stashSceneAux(cmd);
  if(surfaceRefl.activeThisFrame)
    drawSurfaceReflections(cmd, wview);
  lightingTiming.finish();

  FrameProfile::Scope waterTiming(FrameProfile::Zone::EncodeWater);
  drawGWater(cmd, wview);

  cmd.setFramebuffer({{sceneLinear, Tempest::Preserve, Tempest::Preserve}}, {zbuffer, Tempest::Preserve, Tempest::Preserve});
  cmd.setDebugMarker("Sun&Moon");
  drawSunMoon(cmd, wview);
  // Multiply darkens what lies behind it, mostly a surface it is a decal on: the fog pass of that depth goes over it.
  cmd.setDebugMarker("Multiply");
  wview.drawMultiply(cmd, fId);
  waterTiming.finish();

  // Reflections and fog go under the other translucent surfaces: those don't write depth, and the fog pass
  // reads the depth of what lies behind them. They take the fog of their own depth.
  cmd.setFramebuffer({{sceneLinear, Tempest::Preserve, Tempest::Preserve}});
  drawReflections(cmd, wview);
  if(!prepInWater) {
    FrameProfile::Scope fogTiming(FrameProfile::Zone::EncodePost);
    cmd.setDebugMarker("Fog");
    drawFog(cmd, wview);
    }
  if(wview.hasOitHair())
    drawHairOit(cmd, wview, fId);
  // the eye's meter after the opaque surfaces and the fog, before the translucent ones, particles and water: no fire or
  // effect in the measure (renderer_eye.cpp, step-2-shade.md «Замер по правилам индустрии»)
  drawEyeMeter(cmd, fId, wview);
  if(!prepInWater) {
    FrameProfile::Scope volTiming(FrameProfile::Zone::EncodePost);
    drawLightFog(cmd, wview);
    }

  FrameProfile::Scope translucentTiming(FrameProfile::Zone::EncodeWater);
  wview.simulateGpuParticles(cmd, fId);
  // the TAA reactive mask is the second attachment: each translucent pipeline writes it under its own blend
  // (main.frag, graphics plan 1v), the TAA resolve reads it. An empty pass of its own clears it, and the translucent
  // pass loads and stores it as the scene colour: cleared by the translucent pass itself, it made a tiled GPU (Apple)
  // walk every tile of the screen instead of the tiles with translucent geometry, +0.2 ms of fragments on M1 Pro
  // (reports/render-features/2026-11-10-taa-reactive/mac-cost.md)
  cmd.setFramebuffer({{taa.reactive, Tempest::Vec4(), Tempest::Preserve}});
  cmd.setDebugMarker("Reactive-clear");
  cmd.setFramebuffer({{sceneLinear, Tempest::Preserve, Tempest::Preserve}, {taa.reactive, Tempest::Preserve, Tempest::Preserve}},
                     {zbuffer, Tempest::Preserve, Tempest::Preserve});
  cmd.setDebugMarker("Translucent");
  wview.drawTranslucent(cmd, fId);
  drawWaterfallMist(cmd, wview);
  drawHaze(cmd, fId, wview);
  translucentTiming.finish();

  //drawHashDbg(sceneLinear, cmd, wview);
  drawProbesDbg(cmd, wview);
  drawProbesHitDbg(cmd);
  drawSurfelsDbg(cmd, wview);
  drawVsmDbg(cmd, wview);
  drawRayQueryDbg(cmd, wview);
  //

  FrameProfile::Scope postTiming(FrameProfile::Zone::EncodePost);
  if(prepInWater) {
    cmd.setFramebuffer({{sceneLinear, Tempest::Preserve, Tempest::Preserve}});
    cmd.setDebugMarker("Underwater");
    drawUnderwater(cmd, wview);
    }

  if(temporal.active) {
    // the frame of the swapchain's size from here on: bloom and tonemapping read temporal.output, or the history
    // of our own resolve (or dof.output when dialogue DoF is active)
    if(temporal.taau) {
      drawTaau(cmd);
      if(dof.activeThisFrame)
        drawDof(cmd, wview, textureCast<const Texture2d&>(taa.history[taa.cur^1]), settings.taaSharpness);
      if(motionBlur.activeThisFrame)
        drawMotionBlur(cmd, wview, textureCast<const Texture2d&>(dof.activeThisFrame ? dof.output : taa.history[taa.cur^1]),
                       dof.activeThisFrame ? 0.f : settings.taaSharpness);
      drawBloom(cmd, true);
      cmd.setDebugMarker("Tonemapping");
      drawTonemappingTaa(result, cmd, wview);
      } else {
      drawTemporalUpscale(cmd);
      if(dof.activeThisFrame)
        drawDof(cmd, wview, textureCast<const Texture2d&>(temporal.output), 0.f);
      if(motionBlur.activeThisFrame)
        drawMotionBlur(cmd, wview,
                       dof.activeThisFrame ? textureCast<const Texture2d&>(dof.output)
                                           : textureCast<const Texture2d&>(temporal.output), 0.f);
      drawBloom(cmd);
      cmd.setDebugMarker("Tonemapping");
      drawTonemappingTemporal(result, cmd, wview);
      }
    drawMotionView(result, cmd);
    drawReactiveView(result, cmd);
    drawSsaoView(result, cmd);
    postTiming.finish();
    wview.postFrameupdate();
    return;
    }

  auto& tonemapTarget = (upscale.input.isEmpty() || shotNative) ? result : upscale.input;
  // sharpening, bloom and tonemapping of the TAA frame are one pass; Lanczos at a smaller size still goes the long way
  const bool fused = taa.active && settings.bloomEnabled && !bloomChain[0].isEmpty() &&
                     tonemapTarget.size()==sceneLinear.size();
  if(taa.active)
    drawTaa(cmd, fused);
  if(dof.activeThisFrame) {
    const auto& srcHdr = fused ? textureCast<const Texture2d&>(taa.history[taa.cur^1])
                               : textureCast<const Texture2d&>(sceneLinear);
    drawDof(cmd, wview, srcHdr, fused ? settings.taaSharpness : 0.f);
    }
  if(motionBlur.activeThisFrame) {
    const auto& srcHdr = dof.activeThisFrame
                             ? textureCast<const Texture2d&>(dof.output)
                             : (fused ? textureCast<const Texture2d&>(taa.history[taa.cur^1])
                                      : textureCast<const Texture2d&>(sceneLinear));
    drawMotionBlur(cmd, wview, srcHdr, (fused && !dof.activeThisFrame) ? settings.taaSharpness : 0.f);
    }
  drawBloom(cmd, fused);

  if(fused) {
    cmd.setDebugMarker("Tonemapping");
    drawTonemappingTaa(tonemapTarget, cmd, wview);
    }
  else if(settings.aaEnabled) {
    cmd.setDebugMarker("CMAA2 & Tonemapping");
    drawCMAA2(tonemapTarget, cmd, wview);
    } else {
    cmd.setDebugMarker("Tonemapping");
    drawTonemapping(tonemapTarget, cmd, wview);
    }
  if(!upscale.input.isEmpty() && !shotNative)
    drawUpscale(result, cmd);
  drawMotionView(result, cmd);
  drawReactiveView(result, cmd);
  drawSsaoView(result, cmd);
  postTiming.finish();

  //drawRayQueryDbg(cmd, wview);
  //drawHashDbg(result, cmd, wview);

  wview.postFrameupdate();
  }

void Renderer::drawTaaSharpen(Tempest::Encoder<Tempest::CommandBuffer>& cmd) {
  // RCAS of AMD FidelityFX FSR 1 (MIT) on the resolved frame into `output` (shader/antialiasing/taa_sharpen.frag)
  struct Push {
    float sharpness = 0;
    } push;
  push.sharpness = settings.taaSharpness;
  cmd.setDebugMarker("TAA-sharpen");
  cmd.setFramebuffer({{taa.output, Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, taa.history[taa.cur], Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPushData(push);
  cmd.setPipeline(shaders.taaSharpen);
  cmd.draw(nullptr, 0, 3);
  }

bool Renderer::useTemporalUpscale(Tempest::Size res, Tempest::Size fullRes) const {
  return (settings.temporalUpscale || settings.taau) && settings.taaEnabled && res.w<fullRes.w && res.h<fullRes.h;
  }

void Renderer::drawUpscale(Tempest::Attachment& result, Tempest::Encoder<Tempest::CommandBuffer>& cmd) {
  cmd.setFramebuffer({});
  cmd.setDebugMarker("Upscale");
  cmd.upscale(upscale.input, upscale.output);

  cmd.setFramebuffer({{result, Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, upscale.output, Sampler::nearest());
  cmd.setPipeline(shaders.copy);
  cmd.draw(nullptr, 0, 3);
  }

// The shimmer of hot air (particles.d "haze", main.frag mainHaze): its sprites shift the finished frame, with water,
// fog, flames and smoke in it, so they are drawn after everything translucent and read a copy of the frame. No haze
// in view: no copy and no pass
void Renderer::drawHaze(Encoder<CommandBuffer>& cmd, uint8_t fId, WorldView& wview) {
  if(!wview.hasHaze(fId))
    return;
  auto& device = Resources::device();
  if(!device.properties().hasSamplerFormat(zBufferFormat))
    return; // no sceneDepth to keep the shift off what stands in front (stashSceneAux)
  if(sceneHaze.isEmpty())
    sceneHaze = device.attachment(TextureFormat::R11G11B10UF, uint32_t(sceneLinear.w()), uint32_t(sceneLinear.h()));
  wview.setHazeImage(textureCast<const Texture2d&>(sceneHaze));

  cmd.setFramebuffer({{sceneHaze, Tempest::Discard, Tempest::Preserve}});
  cmd.setDebugMarker("Haze-copy");
  cmd.setBinding(0, sceneLinear, Sampler::nearest());
  cmd.setPipeline(shaders.copy);
  cmd.draw(nullptr, 0, 3);

  cmd.setFramebuffer({{sceneLinear, Tempest::Preserve, Tempest::Preserve}, {taa.reactive, Tempest::Preserve, Tempest::Preserve}},
                     {zbuffer, Tempest::Preserve, Tempest::Preserve});
  cmd.setDebugMarker("Haze");
  wview.drawHaze(cmd, fId);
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

void Renderer::drawHiZ(Encoder<CommandBuffer>& cmd, WorldView& view) {
  cmd.setDebugMarker("HiZ-occluders");
  cmd.setFramebuffer({}, {zbuffer, 1.f, Tempest::Preserve});
  view.drawHiZ(cmd);
  }

void Renderer::buildHiZ(Tempest::Encoder<Tempest::CommandBuffer>& cmd, Tempest::StorageImage* history) {
  auto& image = history!=nullptr ? *history : hiz.hiZ;
  const auto& potPipeline = history!=nullptr ? shaders.hizHistoryPot : shaders.hiZPot;
  const auto& mipPipeline = history!=nullptr ? shaders.hizHistoryMip : shaders.hiZMip;
  assert(image.w()<=128 && image.h()<=128); // shader limitation

  cmd.setDebugMarker(history!=nullptr ? "HiZ-history-mip" : "HiZ-mip");
  cmd.setFramebuffer({});
  cmd.setBinding(0, zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(1, image);
  cmd.setPipeline(potPipeline);
  cmd.dispatch(size_t(image.w()), size_t(image.h()));

  const uint32_t maxBind = 8, mip = image.mipCount();
  const auto     wgSz = mipPipeline.workGroupSize();
  const int      wgW  = std::max(std::max(image.w()/2, 1) / wgSz.x, 1);
  const int      wgH  = std::max(std::max(image.h()/2, 1) / wgSz.y, 1);
  struct Push {
    uint32_t baseMip;
    uint32_t mip;
    } push = {};
  push.baseMip = 0;
  push.mip     = mip;

  for(uint32_t i=0; i<maxBind; ++i)
    cmd.setBinding(1+i, image, Sampler::nearest(), std::min(i, mip-1));
  cmd.setPushData(push);
  cmd.setPipeline(mipPipeline);
  cmd.dispatch(size_t(wgW), size_t(wgH));

  if(mip>5) {
    // the mips past 4 read mip 4 of all workgroups above: a dispatch of their own (see hiz_mip.comp)
    push.baseMip = 4;
    cmd.setPushData(push);
    cmd.dispatch(1, 1);
    }
  }

void Renderer::drawGBuffer(Encoder<CommandBuffer>& cmd, uint8_t fId, WorldView& view,
                            DrawCommands::HistoryDraw history, Attachment* winners) {
  cmd.setDebugMarker("GBuffer");
  if(winners!=nullptr && Shaders::options().doMaterialMaps) {
    cmd.setFramebuffer({{gbufDiffuse, Vec4(), Preserve}, {gbufNormal, Vec4(), Preserve},
                        {gbufOrm, Vec4(1,1,0,0), Preserve}, {gbufMotion, Vec4(), Preserve},
                        {*winners, Vec4(), Preserve}}, {zbuffer, Preserve, Preserve});
    } else if(winners!=nullptr) {
    cmd.setFramebuffer({{gbufDiffuse, Vec4(), Preserve}, {gbufNormal, Vec4(), Preserve},
                        {gbufMotion, Vec4(), Preserve}, {*winners, Vec4(), Preserve}},
                       {zbuffer, Preserve, Preserve});
    } else if(Shaders::options().doMaterialMaps) {
    cmd.setFramebuffer({{gbufDiffuse, Tempest::Vec4(), Tempest::Preserve},
                        {gbufNormal, Tempest::Vec4(), Tempest::Preserve},
                        {gbufOrm, Tempest::Vec4(1,1,0,0), Tempest::Preserve},
                        {gbufMotion, Tempest::Vec4(), Tempest::Preserve}},
                       {zbuffer, Tempest::Preserve, Tempest::Preserve});
    } else {
    cmd.setFramebuffer({{gbufDiffuse, Tempest::Vec4(), Tempest::Preserve},
                        {gbufNormal, Tempest::Vec4(), Tempest::Preserve},
                        {gbufMotion, Tempest::Vec4(), Tempest::Preserve}},
                       {zbuffer, Tempest::Preserve, Tempest::Preserve});
    }
  view.drawGBuffer(cmd,fId,captureLandscapeDepth,history);
  }

void Renderer::drawGWater(Encoder<CommandBuffer>& cmd, WorldView& view) {
  static bool water = true;
  if(!water)
    return;

  cmd.setFramebuffer({{sceneLinear, Tempest::Preserve, Tempest::Preserve},
                      {gbufDiffuse, Vec4(0,0,0,0),     Tempest::Preserve},
                      {gbufNormal,  Vec4(0,0,0,0),     Tempest::Preserve}},
                     {zbuffer, Tempest::Preserve, Tempest::Preserve});
  // cmd.setFramebuffer({{sceneLinear, Tempest::Preserve, Tempest::Preserve}},
  //                    {zbuffer, Tempest::Preserve, Tempest::Preserve});
  cmd.setDebugMarker("GWater");
  view.drawWater(cmd);
  }

void Renderer::drawSurfaceReflections(Encoder<CommandBuffer>& cmd, const WorldView& wview) {
  const auto  requested = (benchReflectionsMode>=0 && benchReflectionsMode<=int32_t(Reflections::Mode::Hybrid))
                              ? Reflections::Mode(benchReflectionsMode)
                              : settings.reflectionsMode;
  const auto& scene     = wview.sceneGlobals();
  const bool  hasRt     = Shaders::options().doRayQuery && !scene.rtScene.tlas.isEmpty();
  const auto  mode      = Reflections::resolveMode(requested, hasRt, settings.zEnvMappingEnabled);
  if(!hasRt || !hasActiveOrm() ||
     (mode!=Reflections::Mode::Rt && mode!=Reflections::Mode::Hybrid)) {
    surfaceRefl.valid = false;
    return;
    }

  const bool useGi = settings.giMethod==GiMethod::Probes && Shaders::isGi1Supported() &&
                     !lightsTree.bvh.isEmpty() && !gi.hashTable.isEmpty() &&
                     !gi.probes.isEmpty() && !gi.probesLighting.isEmpty();
  const RenderPipeline& tracePso = useGi ? shaders.surfaceReflectionRT : shaders.surfaceReflectionRTNoGi;

  const auto& gDiff  = activeGbufDiffuse();
  const auto& gNorm  = activeGbufNormal();
  const auto& gOrm   = activeGbufOrm();
  const Size  sz     = gDiff.size();
  const bool resized = surfaceRefl.history[0].size()!=sz || surfaceRefl.history[1].size()!=sz;
  // Reuse waterRefl.raw as transient Pass-1 target: drawReflections clears it later after drawGWater.
  auto& raw   = usesAttachment(waterRefl.raw,          TextureFormat::RGBA16F, sz);
  auto& hist0 = usesAttachment(surfaceRefl.history[0], TextureFormat::RGBA16F, sz);
  auto& hist1 = usesAttachment(surfaceRefl.history[1], TextureFormat::RGBA16F, sz);
  (void)hist0; (void)hist1;

  // Pass 1: tiled 1-spp GGX VNDF reflection trace -> vec4(radiancePostExp, rayT_cm).
  Reflections::Push push = {};
  push.flags = (mode==Reflections::Mode::Hybrid) ? Reflections::FlagUseSsr : 0u;
  cmd.setFramebuffer({{raw, Vec4(0,0,0,0), Tempest::Preserve}});
  cmd.setDebugMarker("SurfaceRefl-trace");
  cmd.setPushData(push);
  cmd.setBinding(0,  scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1,  sceneOpaque, Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setBinding(2,  gDiff,       Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(3,  gOrm,        Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(4,  gNorm,       Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(5,  zbuffer,     Sampler::nearest (ClampMode::ClampToEdge));
  cmd.setBinding(6,  scene.rtScene.tlas);
  cmd.setBinding(7,  Sampler::bilinear());
  cmd.setBinding(8,  scene.rtScene.textures());
  cmd.setBinding(9,  scene.rtScene.vbo);
  cmd.setBinding(10, scene.rtScene.ibo);
  cmd.setBinding(11, scene.rtScene.rtDesc);
  cmd.setBinding(12, sky.viewCldLut, sky.sampler);
  cmd.setBinding(13, sky.irradianceLut);
  if(useGi) {
    cmd.setBinding(14, lightsTree.bvh);
    cmd.setBinding(15, gi.hashTable);
    cmd.setBinding(16, gi.probes);
    cmd.setBinding(17, gi.probesLighting, Sampler::nearest());
    }
  cmd.setBinding(18, sceneDepth, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPipeline(tracePso);
  if(Shaders::options().doMeshShading)
    cmd.dispatchMeshThreads(sz);
  else
    cmd.draw(nullptr, 0, 3);

  // Pass 2: virtual-motion + gbufMotion temporal accumulation with normal/depth-guided YCoCg clamp.
  struct TaaPush {
    Matrix4x4 reproject;
    uint32_t  reset     = 0;
    float     maxWeight = 16.f;
    } taaPush;
  const bool resetHist = !surfaceRefl.valid || resized || !camHistory.continuous || surfaceRefl.lastMode!=int32_t(mode);
  if(resetHist) {
    taaPush.reproject = Matrix4x4::mkIdentity();
    taaPush.reset     = 1;
    } else {
    taaPush.reproject = taa.active
        ? (taa.valid ? taa.reproject : Matrix4x4::mkIdentity())
        : Taa::reprojection(camHistory.cur, camHistory.prev, Matrix4x4::mkIdentity());
    taaPush.reset     = (taa.active && !taa.valid) ? 1u : 0u;
    }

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

  surfaceRefl.cur     ^= 1;
  surfaceRefl.valid    = true;
  surfaceRefl.lastMode = int32_t(mode);
  }

void Renderer::drawReflections(Encoder<CommandBuffer>& cmd, const WorldView& wview) {
  FrameProfile::Scope timing(FrameProfile::Zone::EncodeWater);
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

  const RenderPipeline* pso = &shaders.waterReflection;
  if(useGi)
    pso = &shaders.waterReflectionRT;
  else if(useRt)
    pso = &shaders.waterReflectionRTNoGi;
  else if(mode==Reflections::Mode::Ssr || wantRt)
    pso = &shaders.waterReflectionSSR;

  const Size sz = gbufDiffuse.size();
  const bool resized = waterRefl.history[0].size()!=sz || waterRefl.history[1].size()!=sz;
  auto& raw   = usesAttachment(waterRefl.raw,        TextureFormat::RGBA16F, sz);
  auto& hist0 = usesAttachment(waterRefl.history[0], TextureFormat::RGBA16F, sz);
  auto& hist1 = usesAttachment(waterRefl.history[1], TextureFormat::RGBA16F, sz);
  auto& mip1  = usesAttachment(waterRefl.mip[0],     TextureFormat::RGBA16F, Size(std::max(sz.w/2, 1), std::max(sz.h/2, 1)));
  auto& mip2  = usesAttachment(waterRefl.mip[1],     TextureFormat::RGBA16F, Size(std::max(sz.w/4, 1), std::max(sz.h/4, 1)));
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
  if(useRt) {
    Reflections::Push push = {};
    push.flags = (mode==Reflections::Mode::Hybrid) ? Reflections::FlagUseSsr : 0u;
    cmd.setPushData(push);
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
    cmd.dispatchMeshThreads(sz);
    } else {
    cmd.draw(nullptr, 0, 3);
    }

  // Pass 2: virtual-motion temporal accumulation on the smooth reflection plane.
  struct TaaPush {
    Matrix4x4 reproject;
    uint32_t  reset     = 0;
    float     maxWeight = 16.f;
    } taaPush;
  const bool resetHist = !waterRefl.valid || resized || !camHistory.continuous || waterRefl.lastMode!=int32_t(mode);
  if(resetHist) {
    taaPush.reproject = Matrix4x4::mkIdentity();
    taaPush.reset     = 1;
    } else {
    taaPush.reproject = taa.active
        ? (taa.valid ? taa.reproject : Matrix4x4::mkIdentity())
        : Taa::reprojection(camHistory.cur, camHistory.prev, Matrix4x4::mkIdentity());
    taaPush.reset     = (taa.active && !taa.valid) ? 1u : 0u;
    }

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
  cmd.setPipeline(shaders.waterReflectionTaa);
  if(Shaders::options().doMeshShading) {
    cmd.dispatchMeshThreads(sz);
    } else {
    cmd.draw(nullptr, 0, 3);
    }

  // Pass 3: water-masked 2-level mip pyramid (half and quarter res, zero dark-shoreline bleed).
  cmd.setDebugMarker("Reflections-mip");
  cmd.setFramebuffer({{mip1, Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, nextHist, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPipeline(shaders.waterReflectionDown);
  cmd.draw(nullptr, 0, 3);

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
    cmd.dispatchMeshThreads(sz);
    } else {
    cmd.draw(nullptr, 0, 3);
    }

  waterRefl.cur     ^= 1;
  waterRefl.valid    = true;
  waterRefl.lastMode = int32_t(mode);
  }

void Renderer::drawUnderwater(Encoder<CommandBuffer>& cmd, const WorldView& wview) {
  cmd.setBinding(0, wview.sceneGlobals().uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, zbuffer);

  cmd.setPipeline(shaders.underwaterT);
  cmd.draw(nullptr, 0, 3);
  cmd.setPipeline(shaders.underwaterS);
  cmd.draw(nullptr, 0, 3);
  }

void Renderer::drawShadowMap(Encoder<CommandBuffer>& cmd, uint8_t fId, WorldView& view) {
  FrameProfile::Scope timing(FrameProfile::Zone::EncodeShadows);
  for(uint8_t i=0; i<Resources::ShadowLayers; ++i) {
    if(shadowMap[i].isEmpty())
      continue;
    cmd.setDebugMarker(string_frm("ShadowMap #",i));
    cmd.setFramebuffer({}, {shadowMap[i], 0.f, Tempest::Preserve});
    if(view.mainLight().dir().y > Camera::minShadowY)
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
     lights.directLightPso==&shaders.lightsVsmProbe) {
    cmd.setBinding(5, vsm.pageTblOmni);
    cmd.setBinding(6, vsm.pageData, Sampler::nearest(ClampMode::ClampToEdge)); // textureGather inside a face block
    if(wetOrm) {
      if(lights.directLightPso==&shaders.lightsVsmHard)
        pso = &shaders.lightsVsmHardWet;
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
    Vec3 originLwc; uint32_t probeMode, probeStamp; float probeNarrow; uint32_t probeTaps[4], probeFlags;
    uint32_t probeExp;
    } push = {scene.originLwc, settings.vsmLampMode, 0, settings.vsmLampNarrow,
              {settings.vsmLampTaps[0], settings.vsmLampTaps[1], settings.vsmLampTaps[2], settings.vsmLampTaps[3]},
              settings.vsmLampFlags, settings.vsmLampExp};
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
    ssao.ssaoBuf    = device.image2d(ssao.aoFormat, aoSize);
    ssao.ssaoBlur   = device.image2d(ssao.aoFormat, zbuffer.size());
    ssao.depthHalf  = device.image2d(TextureFormat::R32F, aoSize);
    ssao.history[0] = device.image2d(TextureFormat::RGBA16F, aoSize);
    ssao.history[1] = device.image2d(TextureFormat::RGBA16F, aoSize);
    ssao.valid      = false;
    push.reset      = 1;
    }

  cmd.setFramebuffer({});
  // depth at the SSAO size for the samples of ssao.comp: the full buffer misses the cache under their scatter
  cmd.setDebugMarker("SSAO-depth");
  cmd.setBinding(0, zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(1, ssao.depthHalf);
  cmd.setPipeline(shaders.ssaoDepth);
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
  FrameProfile::add(FrameProfile::Amount::GiProbesFromHits, v[4]);
  FrameProfile::add(FrameProfile::Amount::GiProbesFreed,    v[5]);
  gi.statsWritten[fId] = false;
  }

void Renderer::captureTreeOcclusion(Attachment& result, uint8_t fId, WorldView& view, const Camera& camera, bool verify) {
  const char* dir = std::getenv("OPENGOTHIC_BENCH_OUT");
  if(dir==nullptr || *dir=='\0' || settings.pathTraceEnabled)
    return;

  auto& device = Resources::device();
  const auto previousVP = view.sceneGlobals().viewProject();
  const auto prefix = std::string(dir) + "/tree-hidden-" + std::to_string(++treeProbeIndex);
  const auto savePixmap = [](std::ostream& out, const Pixmap& pix) {
    out.write(static_cast<const char*>(pix.data()), std::streamsize(pix.dataSize()));
    };
  const auto matrix = [](std::ostream& out, const Matrix4x4& vp) {
    out << std::setprecision(std::numeric_limits<float>::max_digits10);
    for(size_t i=0; i<16; ++i)
      out << vp.data()[i] << ' ';
    out << '\n';
    };

  // The ordinary shot is the preceding submitted frame. Its stashed opaque depth still belongs to it.
  std::ofstream previous(prefix + ".previous.f32", std::ios::binary);
  savePixmap(previous, device.readPixels(sceneDepth));
  std::ofstream previousMeta(prefix + ".previous.txt");
  matrix(previousMeta, previousVP);

  TreeOcclusionProbe capture;
  capture.verify = verify;
  CommandBuffer cmd;
  {
    auto enc = cmd.startEncoding(device);
    taa.shot = true;
    treeProbe = &capture;
    draw(result,enc,fId,view,camera);
    treeProbe = nullptr;
    taa.shot = false;
    }
  auto sync = device.submit(cmd);
  sync.wait();

  std::ofstream info(prefix + ".txt");
  info << std::setprecision(std::numeric_limits<float>::max_digits10)
       << zbuffer.w() << ' ' << zbuffer.h() << ' ' << hiz.hiZ.w() << ' ' << hiz.hiZ.h()
       << ' ' << view.sceneGlobals().znear << ' ' << (verify ? "verify" : "probe") << '\n';
  matrix(info, view.sceneGlobals().viewProject());
  for(const auto& p : frustrum[SceneGlobals::V_Main].f)
    info << p[0] << ' ' << p[1] << ' ' << p[2] << ' ' << p[3] << '\n';
  std::ofstream decisions(prefix + ".decisions.u32", std::ios::binary);
  view.writeTreeOcclusionProbe(info, decisions);

  std::ofstream pre(prefix + ".pre.f32", std::ios::binary);
  std::ofstream main(prefix + ".main.f32", std::ios::binary);
  std::ofstream ids(prefix + ".id.u32", std::ios::binary);
  std::ofstream levels(prefix + ".hiz.u16", std::ios::binary);
  savePixmap(pre, device.readPixels(capture.occluderDepth));
  savePixmap(main, device.readPixels(capture.mainDepth));
  savePixmap(ids, device.readPixels(gbufNormal));
  for(uint32_t mip=0; mip<hiz.hiZ.mipCount(); ++mip)
    savePixmap(levels, device.readPixels(hiz.hiZ,mip));
  if(info && pre && main && ids && levels && previous && previousMeta && decisions)
    Log::i("render: tree occlusion probe ",prefix);
  else
    Log::e("render: failed to write tree occlusion probe ",prefix);
  }

Tempest::Attachment Renderer::screenshoot(uint8_t frameId, Tempest::Attachment&& reuse, bool benchShot,
                                         Tempest::Pixmap* landscapeCoverage) {
  auto& device = Resources::device();
  device.waitIdle();

  uint32_t w    = uint32_t(zbuffer.w());
  uint32_t h    = uint32_t(zbuffer.h());
  if(temporal.outSize.w>0) {
    // the temporal upscale makes the frame of the swapchain's size; a smaller one would start it over
    w = uint32_t(temporal.outSize.w);
    h = uint32_t(temporal.outSize.h);
    }
  auto     img  = std::move(reuse);
  if(img.isEmpty() || uint32_t(img.w())!=w || uint32_t(img.h())!=h)
    img = device.attachment(Tempest::TextureFormat::RGBA8,w,h);

  auto wview  = GameServices::inst().worldView();
  auto camera = GameServices::inst().camera();
  if(wview==nullptr || camera==nullptr)
    return Attachment();

  CommandBuffer cmd;
  {
  auto enc = cmd.startEncoding(device);
  taa.shot = true;
  captureLandscapeDepth = landscapeCoverage!=nullptr;
  draw(img,enc,frameId,*wview,*camera);
  captureLandscapeDepth = false;
  taa.shot = false;
  }

  auto sync = device.submit(cmd);
  sync.wait();
  if(landscapeCoverage!=nullptr) {
    const auto depth = device.readPixels(landscapeDepth);
    *landscapeCoverage = Pixmap(depth.w(),depth.h(),TextureFormat::RGBA8);
    const auto* values = static_cast<const float*>(depth.data());
    auto* rgba = static_cast<uint8_t*>(landscapeCoverage->data());
    for(size_t i=0, end=size_t(depth.w())*depth.h(); i<end; ++i) {
      // Encode depth coverage before sky, fog, postprocessing and UI can change a pixel.
      rgba[4*i+0] = 255;
      rgba[4*i+1] = values[i]<1.f ? 255 : 0;
      rgba[4*i+2] = 255;
      rgba[4*i+3] = 255;
      }
    resetViewHistory();
    return img;
    }
  if(benchShot) {
    const char* env = std::getenv("OPENGOTHIC_TREE_OCCLUSION_PROBE");
    const int mode = env!=nullptr ? (std::string_view(env)=="2" ? 2 : int(std::string_view(env)=="1")) :
                                    ::Settings::getI("INTERNAL","treeOcclusionProbe");
    if(mode!=0)
      captureTreeOcclusion(img,frameId,*wview,*camera,mode==2);
    }
  // The tree probe stops after the G-buffer, leaving the first draw's grass diagnostic intact.
  if(!grassContactDiagnostic.isEmpty())
    return std::move(grassContactDiagnostic);
  return img;

  // debug
  auto d16     = device.attachment(TextureFormat::R16,    w, h);
  auto normals = device.attachment(TextureFormat::RGBA16, w, h);

  {
  auto enc = cmd.startEncoding(device);
  enc.setFramebuffer({{normals,Tempest::Discard,Tempest::Preserve}});
  enc.setBinding(0, gbufNormal, Sampler::nearest());
  enc.setPipeline(shaders.copy);
  enc.draw(nullptr, 0, 3);

  enc.setFramebuffer({{d16,Tempest::Discard,Tempest::Preserve}});
  enc.setBinding(0,zbuffer,Sampler::nearest());
  enc.setPipeline(shaders.copy);
  enc.draw(nullptr, 0, 3);
  }
  sync = device.submit(cmd);
  sync.wait();

  auto pm  = device.readPixels(textureCast<const Texture2d&>(normals));
  pm.save("gbufNormal.png");

  pm  = device.readPixels(textureCast<const Texture2d&>(d16));
  pm.save("zbuffer.hdr");

  return img;
  }

float Renderer::internalResolutionScale() const {
  if(settings.renderScale>0)
    return settings.renderScale;
  return Taa::internalScale(settings.vidResIndex, settings.taau);
  }

Size Renderer::effectResolution() const {
  if(!settings.halfResAoFog)
    return zbuffer.size();
  return Size((zbuffer.w()+1)/2, (zbuffer.h()+1)/2);
  }

Size Renderer::internalResolution(Tempest::Size src) const {
  if(settings.renderScale>0)
    return Size(std::max(1, int(float(src.w)*settings.renderScale)), std::max(1, int(float(src.h)*settings.renderScale)));
  if(settings.vidResIndex==0)
     return src;
  if(settings.vidResIndex==1)
    return settings.taau ? Size(2*src.w/3, 2*src.h/3) : Size(3*src.w/4, 3*src.h/4);
  return Size(src.w/2, src.h/2);
  }
