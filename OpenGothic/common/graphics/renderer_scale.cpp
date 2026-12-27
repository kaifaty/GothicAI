#include "renderer.h"
#include "renderer_internal.h"

#include <Tempest/Log>
#include <algorithm>

#include "resources.h"

using namespace Tempest;

// The internal resolution: the targets of its size and its change from frame to frame by the GPU time
// (dynamicscale.h, reports/render-features/2026-12-22-dynamic-scale)

void Renderer::resetInternalTargets(Tempest::Size res) {
  // Old targets go to the recycle bin of this frame's slot, not to the destructor: with a change of the scale alone
  // the previous frame may still draw with them (rescaleViewport does not wait for the GPU).
  auto&          device = Resources::device();
  const uint32_t w      = uint32_t(res.w);
  const uint32_t h      = uint32_t(res.h);
  const auto     hdrFmt = hdrColorFormat();
  const auto     renew  = [&](Attachment& a, bool used, TextureFormat frm) {
    Resources::recycle(std::move(a));
    a = used ? device.attachment(frm,w,h) : Attachment();
    };

  renew(sceneLinear, true, hdrFmt);
  renew(sceneOpaque, true, hdrFmt);
  renew(sceneDepth,  true, TextureFormat::R32F);

  // the temporal upscale (graphics plan 1g): resetViewport has set `taau` and `outSize`
  const bool     temporalOn = temporal.outSize.w>0;
  const bool     taau       = temporalOn && temporal.taau;
  renew(temporal.motion, temporalOn && !taau, TextureFormat::RG16F);
  for(auto& b : temporal.boxMid)
    renew(b, taau, TextureFormat::RGBA16F);
  for(auto& b : temporal.boxExt)
    renew(b, taau, TextureFormat::RGBA16F);
  for(auto& d : temporal.depth)
    renew(d, taau, TextureFormat::RGBA16F);
  renew(temporal.flags,   taau, TextureFormat::RG8);
  renew(temporal.foliage, taau, TextureFormat::R8);
  if(temporalOn) {
    const uint32_t bw = uint32_t(temporal.outSize.w), bh = uint32_t(temporal.outSize.h);
    temporal.phases  = Taa::upscalePhases(w, h, bw, bh);
    // MetalFX and DLSS take log2(in/out) - 1; our own resolve half a level less sharp, as TAA's -0.5 at 100 %
    temporal.mipBias = settings.upscaleMipBiasSet ? settings.upscaleMipBias
                                                  : Taa::upscaleMipBias(w, bw) + (taau ? 0.5f : 0.f);
    Log::i("render: temporal upscale (", taau ? "taau" : device.properties().temporalUpscaleName, ") ", w, "x", h, " -> ", bw, "x", bh,
           ", phases = ", temporal.phases, ", mip bias = ", temporal.mipBias);
    }

  // RG16F is a required colour attachment format in Vulkan and Metal; the wider one only where a device lacks it
  const bool rg16f = device.properties().hasAttachFormat(TextureFormat::RG16F);
  {
    Device::AsyncComputeSharingScope asyncShared(true);
    Resources::recycle(std::move(zbuffer));
    zbuffer = device.zbuffer(zBufferFormat,w,h);
    renew(gbufDiffuse, true, TextureFormat::RGBA8);
    renew(gbufNormal,  true, TextureFormat::R32U);
    renew(gbufOrm,     Shaders::options().doMaterialMaps, TextureFormat::RGBA8);
    renew(gbufMotion,  true, rg16f ? TextureFormat::RG16F : TextureFormat::RGBA16F);
  }
  // the TAA reactive mask: the translucent pipelines write it also without TAA (graphics plan 1v)
  renew(taa.reactive, true, TextureFormat::R8);

  uint32_t hw = RendererInternal::nextPot(w);
  uint32_t hh = RendererInternal::nextPot(h);
  while(hw>64 || hh>64) {
    hw = std::max(1u, (hw+1)/2u);
    hh = std::max(1u, (hh+1)/2u);
    }
  usesImage2d(hiz.hiZ, TextureFormat::R16, hw, hh, true);
  Resources::recycle(std::move(hiz.ssrMin));
  hiz.ssrMinBuiltThisFrame = false;
  // the last frame's pyramid has cells of another size
  visBuffer.setPrevHiZValid(false);

  bloomOutput.release();
  wet.diffuse.release();
  wet.normal.release();
  wet.orm.release();
  worldDecals.resetAttachments();
  dof.output.release();
  motionBlur.output.release();
  transientPool.reset();

  // The effects that keep a history of the internal size: SSAO and the reflections compare it with the frame and
  // start over on their own.
  treeHistory.valid  = false;
  boughHiZDiag.valid = false;
  sky.cloudValid     = false;
  gi.halfPreparedThisFrame = false;
  Resources::recycle(std::move(gi.halfDiffSky));
  Resources::recycle(std::move(gi.halfFolCrown));
  Resources::recycle(std::move(gi.halfDepth));
  Resources::recycle(std::move(gi.halfNormal));
  }

bool Renderer::canRescaleViewport(Tempest::Size res, Tempest::Size fullRes) const {
  // Between two shares of the same frame, both under one upscale: our own has a history of the frame's size, DLSS
  // holds its own over the change, and the shadow atlas, the fog and the UI's depth do not know the internal size.
  const bool history = temporal.taau ? !taa.history[0].isEmpty()
                                     : (!temporal.output.isEmpty() && Resources::device().properties().temporalUpscaleDynamic);
  return temporal.taau==settings.taau && temporal.outSize==fullRes && useTemporalUpscale(res, fullRes) &&
         history && !zbuffer.isEmpty() && zbufferUi.size()==fullRes &&
         textureCast<const Texture2d&>(sceneLinear).format()==hdrColorFormat();
  }

void Renderer::rescaleViewport(Tempest::Size res) {
  resetInternalTargets(res);
  temporal.rescaled = true;
  }

void Renderer::configureUpscale(Tempest::Size output) {
  if(settings.upscaleMode==Tempest::TemporalMode::Auto || output==dynScale.configuredOutput)
    return;
  auto& r = dynScale.range;
  r = Resources::device().temporalRange(output,settings.upscaleMode);
  if(r.optimal.w<=0 || r.optimal.h<=0) {
    Tempest::Log::e("render: unsupported DLSS mode at ",output.w,"x",output.h,", using TAAU");
    settings.temporalUpscale = false;
    settings.taau = true;
    settings.upscaleMode = Tempest::TemporalMode::Auto;
    dynScale.ctl.configure(settings.dynamicScaleCfg);
    return;
    }
  dynScale.configuredOutput = output;
  if(!settings.dynamicScale)
    return;

  // Keep the entire ladder inside one feature. An empty intersection uses the fixed SDK optimum.
  auto cfg = settings.dynamicScaleCfg;
  const auto fits = [&](float scale) {
    const int w = int(float(output.w)*scale), h = int(float(output.h)*scale);
    return scale>=cfg.minScale-1e-3f && scale<=cfg.maxScale+1e-3f &&
           w>=r.minimum.w && h>=r.minimum.h && w<=r.maximum.w && h<=r.maximum.h;
    };
  const auto& levels = DynamicScale::Ladder;
  auto first = std::find_if(levels.begin(),levels.end(),fits);
  if(first==levels.end()) {
    Tempest::Log::i("render: no dynamic level in DLSS range, using fixed optimum");
    settings.dynamicScale = false;
    return;
    }
  auto last = std::find_if(levels.rbegin(),levels.rend(),fits);
  cfg.minScale = *first;
  cfg.maxScale = *last;
  r.maximum = {int(float(output.w)*cfg.maxScale),int(float(output.h)*cfg.maxScale)};
  dynScale.ctl.configure(cfg);
  Tempest::Log::i("render: DLSS scale range ",cfg.minScale,"..",cfg.maxScale);
  }

void Renderer::updateRenderScale(Encoder<CommandBuffer>& cmd) {
  // A capture can consume the first view after a cut without sampling GPU time.
  if(settings.dynamicScale && !camHistory.continuous) {
    dynScale.ctl.dropSamples();
    dynScale.lastTime = {};
    }
  if(!settings.dynamicScale || settings.pathTraceEnabled || taa.shot || captureLandscapeDepth || treeProbe!=nullptr) {
    dynScale.lastTime = {};
    return;
    }
  cmd.measureGpuTime();

  const auto gpu = Resources::device().lastGpuTime();
  if(gpu.serial==dynScale.serial)
    return;
  const auto  now = std::chrono::steady_clock::now();
  const float dt  = dynScale.lastTime==std::chrono::steady_clock::time_point()
                        ? 0.f : std::chrono::duration<float,std::milli>(now-dynScale.lastTime).count();
  dynScale.serial   = gpu.serial;
  dynScale.lastTime = now;
  const float was = dynScale.ctl.scale();
  if(dynScale.ctl.addSample(float(double(gpu.ns)*1e-6), dt)) {
    const auto mem = Resources::device().keptImageMemory();
    Log::i("render: dynamic scale ", was, " -> ", dynScale.ctl.scale(), ", gpu = ", dynScale.ctl.medianMs(),
           " ms, target = ", settings.dynamicScaleCfg.targetMs, " ms, kept image memory = ", mem.used>>20, " of ",
           mem.held>>20, " MB");
    }
  }
