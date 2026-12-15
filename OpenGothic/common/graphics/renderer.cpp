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

#include "graphics/clusterpagepool.h"
#include "graphics/grasscontact.h"
#include "graphics/meshlevels.h"
#include "camera.h"
#include "frameprofile.h"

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
  Log::i("render: async compute = ", (RenderGraph::asyncComputeEnabled() && device.properties().asyncCompute) ? "on" : "off",
         " (device=", device.properties().asyncCompute ? 1 : 0, ")");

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
  {
    Device::AsyncComputeSharingScope asyncShared(true);
    sky.viewCldLut  = device.attachment(Tempest::TextureFormat::RGBA32F, 512, 256);
  }
  sky.irradianceLut = device.image2d(TextureFormat::RGBA32F, 3,2);

  setupSettings();
  }

Renderer::~Renderer() {
  ::Settings::inst().onSettingsChanged.ubind(this,&Renderer::setupSettings);
  }

void Renderer::onWorldChanged() {
  sky.lutIsInitialized = false;
  taa.valid            = false;
  ssao.valid           = false;
  camHistory.hasCur    = false;
  treeHistory.valid   = false;
  boughHiZDiag.valid  = false;
  gi.resetHistory          = true;
  gi.halfPreparedThisFrame = false;
  vsm.cacheCtrl.invalidate();
  vsm.omniCtrl.invalidate();
  vsm.staticPageInit   = false;
  vsm.pageDataInit     = false;
  wet.state            = Wetness::State{};
  wet.lastTick         = 0;
  motionBlur.lastTick  = 0;
  motionBlur.lastDtSec = 0.f;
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
  waterRefl.frame   = 0;
  surfaceRefl.valid = false;
  surfaceRefl.frame = 0;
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
  wview.setIrradianceLut(sky.irradianceLut);
  wview.setWindEnabled(settings.zWindEnabled, settings.windPeriod);
  if(auto* physics = GameServices::inst().physicsWorld())
    wview.setClothWind(physics->clothEnabled(),physics->cloth().windScale());
  }

TextureFormat Renderer::hdrColorFormat() const {
  return (settings.hdr16f && Resources::device().properties().hasAttachFormat(TextureFormat::RGBA16F))
             ? TextureFormat::RGBA16F
             : TextureFormat::R11G11B10UF;
  }

TextureFormat Renderer::hdrStorageFormat() const {
  return (settings.hdr16f && Resources::device().properties().hasStorageFormat(TextureFormat::RGBA16F))
             ? TextureFormat::RGBA16F
             : TextureFormat::R11G11B10UF;
  }

void Renderer::resetViewport(Tempest::Size res, Tempest::Size fullRes) {
  auto& device = Resources::device();
  device.waitIdle();

  const uint32_t w = uint32_t(res.w);
  const uint32_t h = uint32_t(res.h);

  // the temporal upscale (graphics plan 1g): MetalFX makes the frame of the swapchain's size from the jittered one,
  // and bloom and tonemapping go on in that size
  const bool          temporalOn = useTemporalUpscale(res, fullRes);
  const uint32_t      bw         = temporalOn ? uint32_t(fullRes.w) : w;
  const uint32_t      bh         = temporalOn ? uint32_t(fullRes.h) : h;
  const TextureFormat hdrFmt     = hdrColorFormat();
  const TextureFormat hdrStorFmt = hdrStorageFormat();

  sceneLinear = device.attachment(hdrFmt,w,h);
  bloomOutput.release();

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
    temporal.output  = temporal.taau ? StorageImage() : device.image2d(hdrStorFmt, bw, bh);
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
    taa.output     = device.attachment(hdrFmt,w,h);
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

  {
    Device::AsyncComputeSharingScope asyncShared(true);
    zbuffer = device.zbuffer(zBufferFormat,w,h);
  }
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
  hiz.ssrMin    = StorageImage();
  hiz.ssrMinBuiltThisFrame = false;

  sceneOpaque   = device.attachment(hdrFmt,w,h);
  sceneDepth    = device.attachment(TextureFormat::R32F,       w,h);

  {
    Device::AsyncComputeSharingScope asyncShared(true);
    gbufDiffuse   = device.attachment(TextureFormat::RGBA8,w,h);
    gbufNormal    = device.attachment(TextureFormat::R32U, w,h);
    if(Shaders::options().doMaterialMaps)
      gbufOrm = device.attachment(TextureFormat::RGBA8, w,h);
  }
  wet.diffuse.release();
  wet.normal.release();
  wet.orm.release();
  worldDecals.resetAttachments();
  dof.output.release();
  motionBlur.output.release();
  transientPool.reset();
  sky.cloudHistory[0] = Attachment();
  sky.cloudHistory[1] = Attachment();
  sky.cloudValid      = false;
  // RG16F is a required colour attachment format in Vulkan and Metal; the wider one only where a device lacks it
  const bool rg16f = device.properties().hasAttachFormat(TextureFormat::RG16F);
  {
    Device::AsyncComputeSharingScope asyncShared(true);
    gbufMotion    = device.attachment(rg16f ? TextureFormat::RG16F : TextureFormat::RGBA16F, w,h);
  }
  // the TAA reactive mask: the translucent pipelines write it also without TAA (graphics plan 1v)
  taa.reactive  = device.attachment(TextureFormat::R8, w,h);

  ssao     = decltype(ssao)();
  epipolar = decltype(epipolar)();
  vsm      = decltype(vsm)();
  gi.halfPreparedThisFrame = false;
  Resources::recycle(std::move(gi.halfDiffSky));
  Resources::recycle(std::move(gi.halfFolCrown));
  Resources::recycle(std::move(gi.halfDepth));
  Resources::recycle(std::move(gi.halfNormal));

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
    const bool surfaceReflRt = (reflMode==Reflections::Mode::Rt || reflMode==Reflections::Mode::Hybrid) && hasRt;
    const bool surfaceReflSsr = (reflMode==Reflections::Mode::Ssr) &&
                                Reflections::isHzbEnabled(settings.reflectionsHzb) &&
                                !shaders.surfaceReflectionSSR.isEmpty();
    const bool surfaceReflOn = (surfaceReflRt || surfaceReflSsr) && hasOrm && !captureLandscapeDepth;
    wview.setReflectionsFlags(probeSpecular, surfaceReflOn);
    surfaceRefl.activeThisFrame = surfaceReflOn;
    if(!surfaceReflOn)
      surfaceRefl.valid = false;
    hiz.ssrMinBuiltThisFrame = false;
    }

  // Human skin subsurface scattering (Separable SSS + skin BRDF wrap & dual-lobe sebum specular).
  // Uses gbufDiffuse.a (GBufSkinBits) + gbufNormal + zbuffer, so it works with or without MATERIAL_MAPS.
  {
    const bool sssOn = (benchSkinSss>=0) ? (benchSkinSss!=0) : settings.skinSssEnabled;
    const bool active = sssOn && !captureLandscapeDepth && !settings.pathTraceEnabled && treeProbe==nullptr;
    wview.setSkinSss(active);
    sss.activeThisFrame = active;
    sss.widthCm         = (benchSkinSss>=0 && benchSkinSssWidthCm>0.1f) ? benchSkinSssWidthCm : SkinSss::DefaultWidthCm;
    sss.strength        = (benchSkinSss>=0) ? benchSkinSssStrength : SkinSss::DefaultStrength;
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
  const bool markersOn = EncodeBatchOpt::isProfileMarkersEnabled(settings.encodeProfileMarkers);
  using namespace RenderGraph;
  transientPool.beginFrame(&cmd);
  frameGraph.beginFrame(ResNone);
  struct FrameScope final {
    Renderer& self;
    ~FrameScope() {
      self.worldDecals.releaseOutputs();
      self.wet.diffuse.release();
      self.wet.normal.release();
      self.wet.orm.release();
      self.dof.output.release();
      self.motionBlur.output.release();
      self.bloomOutput.release();
      self.transientPool.endFrame();
      self.frameGraph.endFrame(self.transientPool.stats());
      }
    } frameScope{*this};

  const bool bloodReady = prepBloodReady;
  const bool shotNative = prepShotNative;
  if(settings.pathTraceEnabled && !captureLandscapeDepth) {
    treeHistory.valid = false;
    boughHiZDiag.valid = false;
    ssao.valid = false; // no SSAO in this frame: its history is not the frame before the next one
    drawPathtrace(cmd, wview, fId);
    frameGraph.recordPass("PathTrace", ResNone, ResSceneLinear);
    FrameProfile::Scope postTiming(FrameProfile::Zone::EncodePost);
    cmd.setDebugMarker("Tonemapping");
    drawTonemapping(result, cmd, wview);
    frameGraph.recordPass("Tonemapping", ResSceneLinear, ResFinal);
    postTiming.finish();
    wview.postFrameupdate();
    return;
    }

  const bool visAnyVisible = (((DrawCommands::hiddenTypes >> DrawCommands::Static)    & 1u)==0u ||
                              ((DrawCommands::hiddenTypes >> DrawCommands::Movable)   & 1u)==0u ||
                              ((DrawCommands::hiddenTypes >> DrawCommands::Landscape) & 1u)==0u ||
                              ((DrawCommands::hiddenTypes >> DrawCommands::Animated)  & 1u)==0u);
  const bool hasPagedVis   = wview.hasPagedVisBufferInstances(DrawCommands::hiddenTypes);
  const bool hasSkinnedVis = VisBuffer::skinVisBufferEnabled() &&
                             wview.hasSkinnedVisBufferCmds(DrawCommands::hiddenTypes);
  const bool visActive = VisBuffer::enabled() && !captureLandscapeDepth && treeProbe==nullptr &&
                         !settings.pathTraceEnabled && visAnyVisible &&
                         (hasPagedVis || hasSkinnedVis);
  const bool visTwoPass = visActive && hasPagedVis && VisBuffer::twoPassHiZEnabled() && !bool(treeHistory.request);
  visBuffer.setActiveThisFrame(visActive);
  if(!visTwoPass)
    visBuffer.setPrevHiZValid(false);

  { FrameProfile::Scope z(FrameProfile::Zone::VisibilityCpu);
    ClusterPagePool::inst().prepareFrame(cmd, fId);
    ClusterPagePool::inst().updateTreePoses(cmd, wview.sceneGlobals(), wview.visualObjects().instanceSsbo());
    if(GlobalsOpt::isProfileMarkersEnabled())
      cmd.setDebugMarker("Globals-visibility0");
    wview.visibilityPass(cmd, 0, false, false, visTwoPass);
    }
  if(!captureLandscapeDepth) {
    FrameProfile::Scope z(FrameProfile::Zone::SkyPrepare);
    prepareSky(cmd, wview);
    prepareWaterfalls(cmd, wview, wview.sceneGlobals().tickCount);
    prepareRivers(cmd, wview, wview.sceneGlobals().tickCount);
    frameGraph.recordPass("SkyPrepare", ResNone, ResSky);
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
  { FrameProfile::Scope z(FrameProfile::Zone::EncodeHiZ, markersOn);
  drawHiZ (cmd, wview);
  buildHiZ(cmd);
    }
  if(visTwoPass) {
    FrameProfile::Scope z(FrameProfile::Zone::EncodeVisBuffer, markersOn);
    visBuffer.runEarlyTwoPass(cmd, wview, zbuffer, uint32_t(hiz.hiZ.w()), uint32_t(hiz.hiZ.h()),
                              camHistory.continuous && !taa.shot,
                              [&](StorageImage* dst){ buildHiZ(cmd, dst, false); });
    }
  frameGraph.recordPass("HiZ", ResNone, ResHiZ | ResDepth);
  if(treeProbe!=nullptr)
    copyProbeDepth(treeProbe->occluderDepth);

  const auto& verify = treeHistory.request;
  const bool historyView = !taa.shot && treeProbe==nullptr && !captureLandscapeDepth;
  const bool history = historyView && DrawCommands::treeHistoryEnabled() &&
                       wview.treeHistoryCommands().prepareHistory(cmd, textureCast<const Texture2d&>(
                           usesAttachment(treeHistory.winners, TextureFormat::R32U, zbuffer.size())), fId);
  { FrameProfile::Scope z(FrameProfile::Zone::VisibilityCpu);
  wview.visibilityPass(cmd, 1, history, visActive, visTwoPass);
  ClusterPagePool::inst().recordFeedbackReadback(cmd, fId);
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
  frameGraph.recordPass("GBuffer", ResHiZ | ResDepth, ResGBuffer | ResDepth);
  if(captureLandscapeDepth) {
    // Water is a separate depth-writing landscape pass. Give it valid inputs
    // without composing sky, fog, reflections, or the rest of the scene.
    cmd.setFramebuffer({{sceneLinear, Vec4(), Tempest::Preserve}});
    stashSceneAux(cmd);
    frameGraph.recordPass("StashScene", ResGBuffer | ResDepth, ResSceneOpaque);
    drawGWater(cmd, wview);
    frameGraph.recordPass("GWater", ResSceneOpaque | ResDepth, ResWater | ResDepth);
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
  FrameProfile::Scope preShadowTiming(FrameProfile::Zone::EncodePreShadow, markersOn);
  if(bloodReady)
    blood.draw(cmd, fId, wview.sceneGlobals(), gbufDiffuse, Shaders::options().doMaterialMaps ? &gbufOrm : nullptr,
               gbufNormal, zbuffer);
  if(worldDecals.activeThisFrame()) {
    worldDecals.draw(cmd, fId, wview.sceneGlobals(), gbufDiffuse, gbufNormal,
                     Shaders::options().doMaterialMaps ? &gbufOrm : nullptr, zbuffer, &transientPool);
    frameGraph.recordPass("WorldDecals", ResGBuffer | ResDepth, ResGBuffer);
    }
  if(wet.activeThisFrame) {
    drawWetSurfaces(cmd, wview);
    if(wet.diffuse.valid())
      worldDecals.releaseOutputs();
    }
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
  // Irradiance, exposure and fog-sky visibility only read Sky LUTs / TLAS and finalize uboGlobal[V_Main];
  // run them before the async compute fork so uboGlobal[V_Main] is read-only across both queues.
  { FrameProfile::Scope timing(FrameProfile::Zone::EncodeMain), inner(FrameProfile::Zone::EncodeLightingInner, markersOn); prepareIrradiance(cmd, wview); }
  prepareExposure(cmd, wview);
  prepareFogSkyVis(cmd, wview);

  auto& device = Resources::device();
  const bool useAsyncCompute = asyncComputeEnabled() && device.properties().asyncCompute &&
                               settings.zCloudShadowScale &&
                               !captureLandscapeDepth && treeProbe==nullptr && !settings.pathTraceEnabled;
  if(useAsyncCompute) {
    auto& acmd = asyncComputeCmd[fId % Resources::MaxFramesInFlight];
    if(acmd.isEmpty())
      acmd = device.computeCommandBuffer();
    {
      auto aenc = acmd.startEncoding(device);
      prepareSSAO(aenc, wview);
      prepareGi(aenc, fId, wview);
      prepareGiAmbientHalf(aenc, wview);
    }
    cmd.setFramebuffer({});
    cmd.forkAsyncCompute(acmd);
    frameGraph.recordPass("SSAO", ResDepth | ResGBuffer, ResSSAO, QueueKind::AsyncCompute);
    frameGraph.recordPass("GI",   ResDepth | ResGBuffer | ResSky, ResGI, QueueKind::AsyncCompute);
    } else {
    // SSAO needs only the depth: ahead of the shadow maps its compute runs under their vertex work on Metal
    prepareSSAO(cmd, wview);
    frameGraph.recordPass("SSAO", ResDepth | ResGBuffer, ResSSAO, QueueKind::AsyncCompute);
    }
  preShadowTiming.finish();

  drawShadowMap(cmd, fId, wview);
  prepareEpipolar(cmd, wview);

  drawVsm(cmd, fId, wview);
  frameGraph.recordPass("Shadows", ResDepth | ResGBuffer, ResShadows, QueueKind::Graphics);

  FrameProfile::Scope lightingTiming(FrameProfile::Zone::EncodeMain);
  FrameProfile::Scope lightingInnerTiming(FrameProfile::Zone::EncodeLightingInner, markersOn);
  { FrameProfile::Scope z(FrameProfile::Zone::LightingPrep);
  prepareFog (cmd, wview);
  prepareClouds(cmd, wview);
  if(!useAsyncCompute) {
    prepareGi(cmd, fId, wview);
    prepareGiAmbientHalf(cmd, wview);
    }
  prepareSurfels(cmd, wview);
    }
  if(useAsyncCompute) {
    frameGraph.recordPass("FogAndClouds", ResGBuffer | ResSky | ResDepth | ResShadows, ResClouds, QueueKind::Graphics);
    cmd.setFramebuffer({});
    cmd.joinAsyncCompute();
    } else {
    frameGraph.recordPass("LightingPrep", ResGBuffer | ResSky | ResDepth | ResShadows, ResClouds | ResGI, QueueKind::AsyncCompute);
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
  frameGraph.recordPass("DirectAndAmbient", ResGBuffer | ResDepth | ResSSAO | ResShadows | ResSky | ResClouds | ResGI, ResSceneLinear);
  if(sss.activeThisFrame) {
    drawSkinSss(cmd, wview);
    frameGraph.recordPass("SkinSSS", ResSceneLinear | ResGBuffer | ResDepth, ResSceneLinear);
    }

  stashSceneAux(cmd);
  frameGraph.recordPass("StashScene", ResSceneLinear | ResDepth, ResSceneOpaque);
  if(surfaceRefl.activeThisFrame) {
    drawSurfaceReflections(cmd, wview);
    frameGraph.recordPass("SurfaceRefl", ResSceneLinear | ResSceneOpaque | ResGBuffer | ResDepth | ResSky, ResSurfaceRefl | ResSceneLinear);
    }
  // Wetness and WorldDecals G-Buffer outputs are never read after SurfaceRefl: release early so
  // WaterRefl/HairOit/DoF/MotionBlur/Bloom alias their heap bytes.
  wet.diffuse.release();
  wet.normal.release();
  wet.orm.release();
  worldDecals.releaseOutputs();
  lightingInnerTiming.finish();
  lightingTiming.finish();

  const bool waterVisible = prepInWater || wview.hasVisibleWater(frustrum[SceneGlobals::V_Main]);
  FrameProfile::Scope waterTiming(FrameProfile::Zone::EncodeWater);
  if(waterVisible) {
    drawGWater(cmd, wview);
    frameGraph.recordPass("GWater", ResSceneLinear | ResSceneOpaque | ResDepth, ResWater | ResSceneLinear);
    } else {
    // Keep gbufDiffuse and gbufNormal cleared identically to drawGWater so downstream passes
    // (eyeMeter, gpuParticles) observe the exact same zeroed buffers on dry frames.
    cmd.setFramebuffer({{gbufDiffuse, Vec4(0,0,0,0), Tempest::Preserve},
                        {gbufNormal,  Vec4(0,0,0,0), Tempest::Preserve}});
    cmd.setDebugMarker("GWater-clear");
    }

  cmd.setFramebuffer({{sceneLinear, Tempest::Preserve, Tempest::Preserve}}, {zbuffer, Tempest::Preserve, Tempest::Preserve});
  cmd.setDebugMarker("Sun&Moon");
  drawSunMoon(cmd, wview);
  // Multiply darkens what lies behind it, mostly a surface it is a decal on: the fog pass of that depth goes over it.
  cmd.setDebugMarker("Multiply");
  wview.drawMultiply(cmd, fId);
  waterTiming.finish();

  // Reflections and fog go under the other translucent surfaces: those don't write depth, and the fog pass
  // reads the depth of what lies behind them. They take the fog of their own depth.
  // drawReflections opens its own transient passes and finishes on sceneLinear for drawFog.
  if(waterVisible) {
    drawReflections(cmd, wview);
    frameGraph.recordPass("WaterRefl", ResSceneLinear | ResSceneOpaque | ResWater | ResGBuffer | ResDepth | ResSky, ResWaterRefl | ResSceneLinear);
    } else {
    waterRefl.valid = false;
    if(!prepInWater)
      cmd.setFramebuffer({{sceneLinear, Tempest::Preserve, Tempest::Preserve}});
    }
  if(!prepInWater) {
    FrameProfile::Scope fogTiming(FrameProfile::Zone::EncodePost);
    cmd.setDebugMarker("Fog");
    drawFog(cmd, wview);
    frameGraph.recordPass("Fog", ResSceneLinear | ResDepth | ResSky, ResFog | ResSceneLinear);
    }
  // Clear the TAA reactive mask before HairOIT and Translucent so both moving OIT hair and translucent particles
  // mark reactive pixels without walking all screen tiles in the translucent pass (mac-cost.md).
  const bool batchOpt   = EncodeBatchOpt::isBatchEnabled();
  const bool hasOitHair = wview.hasOitHair();
  if(!batchOpt) {
    cmd.setFramebuffer({{taa.reactive, Tempest::Vec4(), Tempest::Preserve}});
    cmd.setDebugMarker("Reactive-clear");
    }
  if(hasOitHair) {
    drawHairOit(cmd, wview, fId);
    frameGraph.recordPass("HairOit", ResSceneLinear | ResDepth, ResHairOit | ResSceneLinear);
    }
  // the eye's meter after the opaque surfaces and the fog, before the translucent ones, particles and water: no fire or
  // effect in the measure (renderer_eye.cpp, step-2-shade.md «Замер по правилам индустрии»)
  drawEyeMeter(cmd, fId, wview);
  if(!prepInWater) {
    FrameProfile::Scope volTiming(FrameProfile::Zone::EncodePost);
    drawLightFog(cmd, wview);
    frameGraph.recordPass("LightFog", ResSceneLinear | ResDepth, ResLightFog | ResSceneLinear);
    }
  // Post-water, post-fog scene snapshot so Translucent (mainWaterfall, T_PFX) sees the lake water surface in sceneDepth
  // and already-fogged water/background in sceneColor.
  stashSceneAux(cmd);

  FrameProfile::Scope translucentTiming(FrameProfile::Zone::EncodeWater);
  wview.simulateGpuParticles(cmd, fId);
  if(batchOpt && !hasOitHair) {
    cmd.setFramebuffer({{sceneLinear, Tempest::Preserve, Tempest::Preserve}, {taa.reactive, Tempest::Vec4(), Tempest::Preserve}},
                       {zbuffer, Tempest::Preserve, Tempest::Preserve});
    } else {
    cmd.setFramebuffer({{sceneLinear, Tempest::Preserve, Tempest::Preserve}, {taa.reactive, Tempest::Preserve, Tempest::Preserve}},
                       {zbuffer, Tempest::Preserve, Tempest::Preserve});
    }
  cmd.setDebugMarker("Translucent");
  wview.drawTranslucent(cmd, fId);
  drawWaterfallMist(cmd, wview);
  drawHaze(cmd, fId, wview);
  frameGraph.recordPass("Translucent", ResSceneLinear | ResSceneOpaque | ResDepth, ResTranslucent | ResSceneLinear);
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
    uint32_t postRes = ResTaa;
    if(temporal.taau) {
      drawTaau(cmd);
      frameGraph.recordPass("TAAU", ResSceneLinear | ResDepth | ResTranslucent, ResTaa);
      if(dof.activeThisFrame) {
        drawDof(cmd, wview, textureCast<const Texture2d&>(taa.history[taa.cur^1]), settings.taaSharpness);
        frameGraph.recordPass("DoF", postRes | ResDepth, ResDof);
        postRes = ResDof;
        }
      if(motionBlur.activeThisFrame) {
        drawMotionBlur(cmd, wview, textureCast<const Texture2d&>(dof.activeThisFrame ? dof.output.attachment() : taa.history[taa.cur^1]),
                       dof.activeThisFrame ? 0.f : settings.taaSharpness);
        dof.output.release();
        frameGraph.recordPass("MotionBlur", postRes | ResGBuffer | ResDepth, ResMotionBlur);
        postRes = ResMotionBlur;
        }
      drawBloom(cmd, true);
      frameGraph.recordPass("Bloom", postRes, ResBloom);
      cmd.setDebugMarker("Tonemapping");
      drawTonemappingTaa(result, cmd, wview);
      bloomOutput.release();
      frameGraph.recordPass("TonemappingTaa", postRes | ResBloom, ResFinal);
      } else {
      drawTemporalUpscale(cmd);
      frameGraph.recordPass("TemporalUpscale", ResSceneLinear | ResDepth | ResTranslucent, ResTaa);
      if(dof.activeThisFrame) {
        drawDof(cmd, wview, textureCast<const Texture2d&>(temporal.output), 0.f);
        frameGraph.recordPass("DoF", postRes | ResDepth, ResDof);
        postRes = ResDof;
        }
      if(motionBlur.activeThisFrame) {
        drawMotionBlur(cmd, wview,
                       dof.activeThisFrame ? textureCast<const Texture2d&>(dof.output.attachment())
                                           : textureCast<const Texture2d&>(temporal.output), 0.f);
        dof.output.release();
        frameGraph.recordPass("MotionBlur", postRes | ResGBuffer | ResDepth, ResMotionBlur);
        postRes = ResMotionBlur;
        }
      drawBloom(cmd, true);
      frameGraph.recordPass("Bloom", postRes, ResBloom);
      cmd.setDebugMarker("Tonemapping");
      drawTonemappingTemporal(result, cmd, wview);
      bloomOutput.release();
      frameGraph.recordPass("TonemappingTemporal", postRes | ResBloom, ResFinal);
      }
    drawMotionView(result, cmd);
    drawReactiveView(result, cmd);
    drawSsaoView(result, cmd);
    postTiming.finish();
    wview.postFrameupdate();
    return;
    }

  auto& tonemapTarget = (upscale.input.isEmpty() || shotNative) ? result : upscale.input;
  // Sharpening, bloom mix and tonemapping of the TAA frame are fused in one pass whenever tonemapTarget
  // matches sceneLinear size (works cleanly both with bloom on and bloom off); Lanczos upscale still takes
  // the separate tonemappingUpscale pass, keeping RCAS strictly after bloom extraction and inside DoF/MB.
  const bool fused = taa.active && !settings.aaEnabled && tonemapTarget.size()==sceneLinear.size();
  uint32_t postRes = ResSceneLinear;
  if(taa.active) {
    drawTaa(cmd, true);
    frameGraph.recordPass("TAA", ResSceneLinear | ResDepth | ResTranslucent, ResTaa);
    postRes = ResTaa;
    }
  if(dof.activeThisFrame) {
    const auto& srcHdr = taa.active ? textureCast<const Texture2d&>(taa.history[taa.cur^1])
                                    : textureCast<const Texture2d&>(sceneLinear);
    drawDof(cmd, wview, srcHdr, taa.active ? settings.taaSharpness : 0.f);
    frameGraph.recordPass("DoF", postRes | ResDepth, ResDof);
    postRes = ResDof;
    }
  if(motionBlur.activeThisFrame) {
    const auto& srcHdr = dof.activeThisFrame
                             ? textureCast<const Texture2d&>(dof.output.attachment())
                             : (taa.active ? textureCast<const Texture2d&>(taa.history[taa.cur^1])
                                           : textureCast<const Texture2d&>(sceneLinear));
    drawMotionBlur(cmd, wview, srcHdr, (taa.active && !dof.activeThisFrame) ? settings.taaSharpness : 0.f);
    dof.output.release();
    frameGraph.recordPass("MotionBlur", postRes | ResGBuffer | ResDepth, ResMotionBlur);
    postRes = ResMotionBlur;
    }
  if(fused) {
    drawBloom(cmd, true);
    frameGraph.recordPass("Bloom", postRes, ResBloom);
    cmd.setDebugMarker("Tonemapping");
    drawTonemappingTaa(tonemapTarget, cmd, wview);
    bloomOutput.release();
    frameGraph.recordPass("TonemappingTaa", postRes | ResBloom, ResFinal);
    } else {
    if(taa.active && !dof.activeThisFrame && !motionBlur.activeThisFrame) {
      // Extract bloom from the unsharpened TAA history first so RCAS never feeds ringing into bloom,
      // then sharpen into sceneLinear and mix the extracted bloom on top.
      drawBloom(cmd, true);
      frameGraph.recordPass("Bloom", postRes, ResBloom);
      drawTaaSharpen(cmd, taa.history[taa.cur^1]);
      std::swap(sceneLinear, taa.output);
      if(bloomOutput.valid()) {
        drawBloomMix(cmd, sceneLinear);
        bloomOutput.release();
        }
      } else {
      drawBloom(cmd, false);
      frameGraph.recordPass("Bloom", postRes, ResBloom);
      }
    if(settings.aaEnabled) {
      cmd.setDebugMarker("CMAA2 & Tonemapping");
      drawCMAA2(tonemapTarget, cmd, wview);
      frameGraph.recordPass("CMAA2", postRes | ResBloom, ResFinal);
      } else {
      cmd.setDebugMarker("Tonemapping");
      drawTonemapping(tonemapTarget, cmd, wview);
      frameGraph.recordPass("Tonemapping", postRes | ResBloom, ResFinal);
      }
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

void Renderer::drawTaaSharpen(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Tempest::Attachment& src) {
  // RCAS of AMD FidelityFX FSR 1 (MIT) on the resolved frame into `output` (shader/antialiasing/taa_sharpen.frag)
  struct Push {
    float sharpness = 0;
    } push;
  push.sharpness = settings.taaSharpness;
  cmd.setDebugMarker("TAA-sharpen");
  cmd.setFramebuffer({{taa.output, Tempest::Discard, Tempest::Preserve}});
  cmd.setBinding(0, src, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPushData(push);
  cmd.setPipeline(shaders.taaSharpen);
  cmd.draw(nullptr, 0, 3);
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

void Renderer::drawHiZ(Encoder<CommandBuffer>& cmd, WorldView& view) {
  cmd.setDebugMarker("HiZ-occluders");
  cmd.setFramebuffer({}, {zbuffer, 1.f, Tempest::Preserve});
  view.drawHiZ(cmd);
  }

void Renderer::buildHiZ(Tempest::Encoder<Tempest::CommandBuffer>& cmd, Tempest::StorageImage* history, bool isHistoryFormat) {
  const bool isHist = (history!=nullptr) && isHistoryFormat;
  auto& image = history!=nullptr ? *history : hiz.hiZ;
  const bool useVis = visBuffer.hasDepthForHiZ() && !(isHist ? shaders.hizHistoryPotVis.isEmpty() : shaders.hiZPotVis.isEmpty());
  const auto& potPipeline = isHist ? (useVis ? shaders.hizHistoryPotVis : shaders.hizHistoryPot)
                                   : (useVis ? shaders.hiZPotVis        : shaders.hiZPot);
  const auto& mipPipeline = isHist ? shaders.hizHistoryMip : shaders.hiZMip;
  assert(image.w()<=128 && image.h()<=128); // shader limitation

  cmd.setDebugMarker(isHist ? "HiZ-history-mip" : "HiZ-mip");
  cmd.setFramebuffer({});
  cmd.setBinding(0, zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(1, image);
  if(useVis)
    cmd.setBinding(2, visBuffer.depthSsbo());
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

void Renderer::buildSsrHzb(Tempest::Encoder<Tempest::CommandBuffer>& cmd) {
  if(hiz.ssrMinBuiltThisFrame || sceneDepth.isEmpty() ||
     shaders.ssrHzbBuild.isEmpty() || shaders.ssrHzbMip4.isEmpty())
    return;
  const auto hs = Reflections::hzbSize(uint32_t(sceneDepth.w()), uint32_t(sceneDepth.h()));
  if(hiz.ssrMin.isEmpty() || uint32_t(hiz.ssrMin.w())!=hs.w || uint32_t(hiz.ssrMin.h())!=hs.h)
    hiz.ssrMin = Resources::device().image2d(TextureFormat::R32F, hs.w, hs.h, true);

  cmd.setDebugMarker("SSR-HZB-min");
  cmd.setFramebuffer({});
  cmd.setBinding(0, sceneDepth, Sampler::nearest(ClampMode::ClampToEdge));
  for(uint32_t m=0; m<4u; ++m)
    cmd.setBinding(1 + m, hiz.ssrMin, Sampler::nearest(), m);
  cmd.setPipeline(shaders.ssrHzbBuild);
  cmd.dispatch(size_t(hs.w / 8u), size_t(hs.h / 8u));

  const uint32_t mip4W = hs.w >> 4u;
  const uint32_t mip4H = hs.h >> 4u;
  cmd.setBinding(0, hiz.ssrMin, Sampler::nearest(), 3u);
  cmd.setBinding(1, hiz.ssrMin, Sampler::nearest(), 4u);
  cmd.setPipeline(shaders.ssrHzbMip4);
  cmd.dispatch(size_t((mip4W + 7u) / 8u), size_t((mip4H + 7u) / 8u));

  hiz.ssrMinBuiltThisFrame = true;
  }

void Renderer::drawGBuffer(Encoder<CommandBuffer>& cmd, uint8_t fId, WorldView& view,
                            DrawCommands::HistoryDraw history, Attachment* winners) {
  const bool markersOn = EncodeBatchOpt::isProfileMarkersEnabled(settings.encodeProfileMarkers);
  VisBuffer::PoolSnapshotScope visPoolScope(visBuffer, ClusterPagePool::inst(),
                                            visBuffer.activeThisFrame() && EncodeBatchOpt::isBatchEnabled());
  if(visBuffer.activeThisFrame() && !visBuffer.rasterizedEarlyThisFrame()) {
    FrameProfile::Scope z(FrameProfile::Zone::EncodeVisBuffer, markersOn);
    visBuffer.rasterizeHw(cmd, view.sceneGlobals(), zbuffer,
                          view.visualObjects().instanceSsbo(), view.drawBuckets(),
                          ClusterPagePool::inst());
    visBuffer.rasterizeAlphaTest(cmd, view.sceneGlobals(), zbuffer,
                                 view.visualObjects().instanceSsbo(), view.drawBuckets(),
                                 ClusterPagePool::inst());
    }
  uint32_t skipSkinnedVisBeforeCmdId = 0u;
  const bool allowSkinVis = (history == DrawCommands::HistoryDraw::Off ||
                             history == DrawCommands::HistoryDraw::Unfiltered ||
                             history == DrawCommands::HistoryDraw::Filtered) &&
                            !bool(treeHistory.request);
  if(visBuffer.activeThisFrame() && allowSkinVis && VisBuffer::skinVisBufferEnabled()) {
    uint32_t totalMaxClusters = 0u;
    const auto& cmds = view.treeHistoryCommands();
    const uint32_t candidateSkip = cmds.collectSkinnedVisCmds(skinVisCmdsScratch, VisBuffer::MaxSkinnedClusters,
                                                              DrawCommands::hiddenTypes, totalMaxClusters);
    if(candidateSkip != 0u && !skinVisCmdsScratch.empty()) {
      FrameProfile::Scope z(FrameProfile::Zone::EncodeVisBuffer, markersOn);
      if(visBuffer.rasterizeSkinned(cmd, view.sceneGlobals(), zbuffer,
                                    view.visualObjects().instanceSsbo(), view.visualObjects().instanceSsboPrev(),
                                    view.drawBuckets(), cmds.mainIndirectSsbo(), cmds.mainPayloadSsbo(),
                                    skinVisCmdsScratch, totalMaxClusters))
        skipSkinnedVisBeforeCmdId = candidateSkip;
      }
    }
  if(visBuffer.activeThisFrame() && VisBuffer::tileBinningEnabled()) {
    FrameProfile::Scope z(FrameProfile::Zone::EncodeVisBuffer, markersOn);
    visBuffer.classifyTiles(cmd, view.sceneGlobals(), view.drawBuckets(), ClusterPagePool::inst());
    }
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
  if(visBuffer.activeThisFrame()) {
    FrameProfile::Scope z(FrameProfile::Zone::EncodeVisBuffer, markersOn);
    visBuffer.resolve(cmd, view.sceneGlobals(), view.drawBuckets(),
                      view.visualObjects().instanceSsbo(), view.visualObjects().instanceSsboPrev(),
                      ClusterPagePool::inst(), winners!=nullptr);
    }
  { FrameProfile::Scope z(FrameProfile::Zone::EncodeGBufferDraws, markersOn);
    view.drawGBuffer(cmd,fId,captureLandscapeDepth,history,skipSkinnedVisBeforeCmdId); }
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
