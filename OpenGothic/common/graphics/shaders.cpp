#include "shaders.h"
#include "utils/workers.h"

#include <Tempest/Application>
#include <Tempest/Device>
#include <Tempest/Log>
#include <cassert>

#include "commandline.h"
#include "resources.h"
#include "loadprobe.h"
#include "settings.h"
#include "raytracingrule.h"
#include "meshlevels.h"
#include "treeboughdraw.h"

#include "shader.h"
#include "utils/string_frm.h"

using namespace Tempest;

static bool hasBindless() {
  const auto& p = Resources::device().properties();
  if(p.descriptors.nonUniformIndexing && p.descriptors.maxTexture>=65000 && p.descriptors.maxStorage>=65000)
    return true;
  return false;
  }

Shaders* Shaders::instance = nullptr;

Shaders::Shaders() {
  instance = this;
  setupOptions();
  compileKeyShaders();
  deferredCompilation = std::async(std::launch::async, [this]() {
    Workers::setThreadName("Shader compilation");
    auto time = Application::tickCount();
    compileShaders();
    time = Application::tickCount() - time;
    if(time>1000)
      Log::i("Shader compilation took: ",time/1000," seconds");
    if(LoadProbe::enabled())
      Log::i("[loadprobe-shaders] compile_ms=",time);
    });
  }

Shaders::~Shaders() {
  deferredCompilation.wait();
  instance = nullptr;
  }

void Shaders::waitCompiler() {
  // Load probe: how long a caller (the world load) actually waited for the background compilation.
  if(LoadProbe::enabled() && deferredCompilation.valid() &&
     deferredCompilation.wait_for(std::chrono::seconds(0))!=std::future_status::ready) {
    const auto start = Application::tickCount();
    deferredCompilation.wait();
    Log::i("[loadprobe-shaders] wait_ms=",Application::tickCount()-start);
    return;
    }
  deferredCompilation.wait();
  }

Shaders& Shaders::inst(bool waitCompiler) {
  if(waitCompiler)
    instance->waitCompiler();
  return *instance;
  }

const Shaders::Options& Shaders::options() {
  assert(instance!=nullptr);
  return instance->opts;
  }

bool Shaders::isHiZHistorySupported() {
  const auto& gpu = Resources::device().properties();
  const size_t attachments = options().doMaterialMaps ? 5 : 4;
  return gpu.render.maxColorAttachments >= attachments && gpu.hasAttachFormat(TextureFormat::R32U) &&
         gpu.hasSamplerFormat(TextureFormat::R32U) && gpu.hasStorageFormat(TextureFormat::R32F) &&
         gpu.hasSamplerFormat(TextureFormat::R32F);
  }

static RayTracingRule::Backend activeBackend() {
#if defined(__APPLE__)
  return RayTracingRule::Backend::Metal;
#elif defined(_MSC_VER)
  return CommandLine::inst().graphicsApi()==CommandLine::DirectX12 ? RayTracingRule::Backend::DirectX12
                                                                    : RayTracingRule::Backend::Vulkan;
#else
  return RayTracingRule::Backend::Vulkan;  // main.cpp: -dx12 falls back to Vulkan outside MSVC
#endif
  }

static bool chooseRayTracing(const Tempest::Device::Props& gpu) {
  const auto& cmd = CommandLine::inst();
  const int   ini = Settings::has("INTERNAL","rayTracing") ? (Settings::getI("INTERNAL","rayTracing")!=0 ? 1 : 0) : -1;
  const auto  dec = RayTracingRule::choose(cmd.rayTracingArg(), cmd.rayTracingEnv(), ini,
                                           {activeBackend(), gpu.type, gpu.name, gpu.raytracing.rayQuery});
  Log::i("render: ray tracing ", dec.on ? "on" : "off", " - ", dec.reason);
  return dec.on;
  }

void Shaders::setupOptions() {
  auto& gpu = Resources::device().properties();
  opts.doBindless       = hasBindless() && CommandLine::inst().isBindless();
  opts.doRtScene        = gpu.raytracing.rayQuery && chooseRayTracing(gpu);
  opts.doRayQuery       = opts.doRtScene && opts.doBindless;
  opts.doMeshShading    = gpu.meshlets.meshShader && CommandLine::inst().isMeshShading();
  opts.doVirtualShadow  = Shaders::isVsmSupported()  && CommandLine::inst().isVirtualShadow();
  opts.doMaterialMaps   = Resources::materialMapsEnabled();
  }

void Shaders::compileKeyShaders() {
  bink      = postEffect("bink");
  downscale = postEffect("downscale");
  }

void Shaders::compileShaders() noexcept {
  auto& device = Resources::device();
  const char* materialMaps = opts.doMaterialMaps ? "_orm" : "";
  const bool historySupported = isHiZHistorySupported();

  copyBuf     = computeShader("copy.comp.sprv");
  copyGlobals = computeShader("copy_globals.comp.sprv");
  copyImg   = computeShader("copy_img.comp.sprv");
  copy      = postEffect("copy");

  patch     = computeShader("patch.comp.sprv");
  patchCopy = computeShader("patch_copy.comp.sprv");

  stash     = postEffect("stash");

  clusterInit         = computeShader("cluster_init.comp.sprv");
  clusterPatch        = computeShader("cluster_patch.comp.sprv");
  clusterLodCut       = computeShader("cluster_lod_cut.comp.sprv");
  clusterPageUpload   = computeShader("cluster_page_upload.comp.sprv");
  treePose            = computeShader("tree_pose.comp.sprv");
  clusterPageCull     = computeShader("cluster_page_cull.comp.sprv");
  clusterPageCullHiZ  = computeShader("cluster_page_cull_hiz.comp.sprv");
  clusterPageCullHiZ2 = computeShader("cluster_page_cull_hiz2.comp.sprv");
  clusterPageCullVsm  = computeShader("cluster_page_cull_vsm.comp.sprv");
  clusterBvhTraverse    = computeShader("cluster_bvh_traverse.comp.sprv");
  clusterBvhTraverseHiZ = computeShader("cluster_bvh_traverse_hiz.comp.sprv");
  clusterBvhTraverseVsm = computeShader("cluster_bvh_traverse_vsm.comp.sprv");
  clusterBvhEval        = computeShader("cluster_bvh_eval.comp.sprv");
  clusterBvhEvalHiZ     = computeShader("cluster_bvh_eval_hiz.comp.sprv");
  clusterBvhEvalHiZ2    = computeShader("cluster_bvh_eval_hiz2.comp.sprv");
  clusterBvhEvalVsm     = computeShader("cluster_bvh_eval_vsm.comp.sprv");
  clusterBvhEvalVsmEmit = computeShader("cluster_bvh_eval_vsm_emit.comp.sprv");
  visibilityPassSh    = computeShader("visibility_pass.comp.sprv");
  visibilityPassHiZ   = computeShader("visibility_pass_hiz.comp.sprv");
  visibilityPassHiZCr = computeShader("visibility_pass_hiz_cr.comp.sprv");
  visibilityPassShOrd    = computeShader("visibility_pass_ordered.comp.sprv");
  visibilityPassHiZOrd   = computeShader("visibility_pass_hiz_ordered.comp.sprv");
  visibilityPassHiZCrOrd = computeShader("visibility_pass_hiz_cr_ordered.comp.sprv");
  visibilityPassHiZProbe = computeShader("visibility_pass_hiz_probe.comp.sprv");
  visibilityPassHiZProbeOrd = computeShader("visibility_pass_hiz_probe_ordered.comp.sprv");
  visibilityStats        = computeShader("visibility_stats.comp.sprv");
  if(historySupported) {
    visibilityPassHistory    = computeShader("visibility_pass_history.comp.sprv");
    visibilityPassHistoryOrd = computeShader("visibility_pass_history_ordered.comp.sprv");
    hizHistoryPot            = computeShader("hiz_history_pot.comp.sprv");
    hizHistoryMip            = computeShader("hiz_history_mip.comp.sprv");
    hizHistoryClassify       = computeShader("hiz_history_classify.comp.sprv");
    hizHistoryCompact        = computeShader("hiz_history_compact.comp.sprv");
    hizHistorySample         = computeShader("hiz_history_sample.comp.sprv");
    hizHistoryVerify         = computeShader("hiz_history_verify.comp.sprv");
    }

  ssao                = computeShader("ssao.comp.sprv");
  ssaoBlur            = computeShader("ssao_blur.comp.sprv");
  ssaoDepth           = computeShader("ssao_depth.comp.sprv");

  bloodDecal       = bloodDecalShader(opts.doMaterialMaps);
  bloodDecalAlbedo = bloodDecalShader(false);
  worldDecal       = worldDecalShader();
  worldDecalApply  = postEffect("world_decal_apply", RenderState::ZTestMode::Always);
  impostorPipeline(false, false);
  if(historySupported)
    impostorPipeline(true, false);
  if(opts.doMaterialMaps) {
    compileGrassShaders(historySupported);
    compileHairShaders(historySupported);
    }
  compileGpuParticlesShaders();
  compileClothGpuShaders(historySupported);
  compileVisBufferShaders(historySupported);

  directLight      = postEffect(string_frm("direct_light", materialMaps),    RenderState::ZTestMode::NoEqual);
  directLightSh    = postEffect(string_frm("direct_light_sh", materialMaps), RenderState::ZTestMode::NoEqual);
  if(opts.doRayQuery && device.properties().descriptors.nonUniformIndexing)
    directLightRq  = postEffect(string_frm("direct_light_rq", materialMaps), RenderState::ZTestMode::NoEqual);

  ambientLight       = ambientLightShader(string_frm("ambient_light", materialMaps));
  ambientLightSsao   = ambientLightShader(string_frm("ambient_light_ssao", materialMaps));
  ambientLightSurf   = ambientLightShader(string_frm("ambient_light_surf", materialMaps));
  if(!opts.doMaterialMaps) {
    directLightWet   = postEffect("direct_light_orm",    RenderState::ZTestMode::NoEqual);
    directLightShWet = postEffect("direct_light_sh_orm", RenderState::ZTestMode::NoEqual);
    if(opts.doRayQuery && device.properties().descriptors.nonUniformIndexing)
      directLightRqWet = postEffect("direct_light_rq_orm", RenderState::ZTestMode::NoEqual);
    ambientLightWet     = ambientLightShader("ambient_light_orm");
    ambientLightSsaoWet = ambientLightShader("ambient_light_ssao_orm");
    }

  wetSurface = postEffect("wet_surface", RenderState::ZTestMode::Always);
  if(opts.doRayQuery)
    wetSurfaceRT = postEffect("wet_surface_rt", RenderState::ZTestMode::Always);

  irradiance         = computeShader("irradiance.comp.sprv");
  cloudsLut          = computeShader("clouds_lut.comp.sprv");
  cloudShapeGen      = computeShader("cloud_shape_gen.comp.sprv");
  cloudDetailGen     = computeShader("cloud_detail_gen.comp.sprv");
  cloudWeatherGen    = computeShader("cloud_weather_gen.comp.sprv");
  cloudCirrusGen     = computeShader("cloud_cirrus_gen.comp.sprv");
  cloudMarch         = postEffect("cloud_march",   RenderState::ZTestMode::Always);
  cloudResolve       = postEffect("cloud_resolve", RenderState::ZTestMode::Always);
  skyTransmittance   = postEffect("sky_transmittance");
  skyMultiScattering = postEffect("sky_multi_scattering");
  skyViewLut         = postEffect("sky_view_lut");
  skyViewCldLut      = postEffect("sky_view_clouds_lut");

  fogViewLut3d       = computeShader("fog_view_lut.comp.sprv");
  fogViewLutSep      = computeShader("fog_view_lut_sep.comp.sprv");
  fogOcclusion       = computeShader("fog3d.comp.sprv");
  fogOcclusionEmpty  = computeShader("fog3d_empty.comp.sprv");

  skyExposure        = computeShader("sky_exposure.comp.sprv");
  eyeMeter           = computeShader("eye_meter.comp.sprv");
  sky                = postEffect("sky");
  skySep             = postEffect("sky_sep");
  fog                = fogShader ("fog");
  fog3dHQ            = fogShader ("fog3d_hq");
  fog3dHQSky         = fogShader ("fog3d_hq_sky");

  underwaterT          = inWaterShader("underwater_t", false);
  underwaterS          = inWaterShader("underwater_s", true);
  waterfallTexGen      = computeShader("waterfall_tex_gen.comp.sprv");
  waterfallSim         = computeShader("waterfall_sim.comp.sprv");
  if(opts.doRayQuery)
    waterfallSimRt     = computeShader("waterfall_sim_rt.comp.sprv");
  riverSim             = computeShader("river_sim.comp.sprv");
  {
    RenderState state;
    state.setCullFaceMode(RenderState::CullMode::NoCull);
    state.setZTestMode   (RenderState::ZTestMode::LEqual);
    state.setZWriteEnabled(false);
    state.setBlendSource  (RenderState::BlendMode::SrcAlpha);
    state.setBlendDest    (RenderState::BlendMode::OneMinusSrcAlpha);
    auto sh = GothicShader::get("waterfall_mist.vert.sprv");
    auto vs = device.shader(sh.data, sh.len);
    sh = GothicShader::get("waterfall_mist.frag.sprv");
    auto fs = device.shader(sh.data, sh.len);
    waterfallMist = device.pipeline(Triangles, state, vs, fs);

    sh = GothicShader::get("waterfall_particles.vert.sprv");
    auto pvs = device.shader(sh.data, sh.len);
    sh = GothicShader::get("waterfall_particles.frag.sprv");
    auto pfs = device.shader(sh.data, sh.len);
    waterfallParticles = device.pipeline(Triangles, state, pvs, pfs);
  }
  waterReflection      = reflectionShader("water_reflection.frag.sprv",       opts.doMeshShading, false);
  waterReflectionSSR   = reflectionShader("water_reflection_ssr.frag.sprv",   opts.doMeshShading, false);
  waterReflectionHalf    = reflectionShader("water_reflection_half.frag.sprv",     opts.doMeshShading, false, "water_reflection_half.mesh.sprv");
  waterReflectionSSRHalf = reflectionShader("water_reflection_ssr_half.frag.sprv", opts.doMeshShading, false, "water_reflection_half.mesh.sprv");
  waterReflectionTaa   = reflectionShader("water_reflection_taa.frag.sprv",   opts.doMeshShading, false);
  waterReflectionDown  = postEffect("water_reflection_down");
  waterReflectionApply = reflectionShader("water_reflection_apply.frag.sprv", opts.doMeshShading, true);
  surfaceReflectionSSR     = reflectionShader("surface_reflection_ssr.frag.sprv",      opts.doMeshShading, false, "surface_reflection.mesh.sprv");
  surfaceReflectionSSRHalf = reflectionShader("surface_reflection_ssr_half.frag.sprv", opts.doMeshShading, false, "surface_reflection_half.mesh.sprv");
  surfaceReflectionTaa     = reflectionShader("surface_reflection_taa.frag.sprv",      opts.doMeshShading, false, "surface_reflection.mesh.sprv");
  surfaceReflectionApply   = reflectionShader("surface_reflection_apply.frag.sprv",    opts.doMeshShading, true,  "surface_reflection.mesh.sprv");
  if(opts.doRayQuery) {
    waterReflectionRTNoGi     = reflectionShader("water_reflection_rt_nogi.frag.sprv",      opts.doMeshShading, false);
    waterReflectionRTNoGiHalf = reflectionShader("water_reflection_rt_nogi_half.frag.sprv", opts.doMeshShading, false, "water_reflection_half.mesh.sprv");
    if(isGi1Supported()) {
      waterReflectionRT     = reflectionShader("water_reflection_rt.frag.sprv",      opts.doMeshShading, false);
      waterReflectionRTHalf = reflectionShader("water_reflection_rt_half.frag.sprv", opts.doMeshShading, false, "water_reflection_half.mesh.sprv");
      }
    surfaceReflectionRTNoGi     = reflectionShader("surface_reflection_rt_nogi.frag.sprv",      opts.doMeshShading, false, "surface_reflection.mesh.sprv");
    surfaceReflectionRTNoGiHalf = reflectionShader("surface_reflection_rt_nogi_half.frag.sprv", opts.doMeshShading, false, "surface_reflection_half.mesh.sprv");
    if(isGi1Supported()) {
      surfaceReflectionRT     = reflectionShader("surface_reflection_rt.frag.sprv",      opts.doMeshShading, false, "surface_reflection.mesh.sprv");
      surfaceReflectionRTHalf = reflectionShader("surface_reflection_rt_half.frag.sprv", opts.doMeshShading, false, "surface_reflection_half.mesh.sprv");
      }
    }

  {
  RenderState state;
  state.setCullFaceMode (RenderState::CullMode::Front);
  state.setBlendSource  (RenderState::BlendMode::One);
  state.setBlendDest    (RenderState::BlendMode::SrcAlpha);
  state.setZTestMode    (RenderState::ZTestMode::Equal);
  state.setZWriteEnabled(false);

  auto sh      = GothicShader::get("sun.vert.sprv");
  auto vsLight = device.shader(sh.data,sh.len);
  sh           = GothicShader::get("sun.frag.sprv");
  auto fsLight = device.shader(sh.data,sh.len);
  sun          = device.pipeline(Triangles, state, vsLight, fsLight);
  }

  {
  RenderState state;
  state.setCullFaceMode (RenderState::CullMode::Front);
  state.setBlendSource  (RenderState::BlendMode::One);
  state.setBlendDest    (RenderState::BlendMode::One);
  state.setZTestMode    (RenderState::ZTestMode::Less);

  state.setZWriteEnabled(false);

  auto sh      = GothicShader::get("light.vert.sprv");
  auto vsLight = device.shader(sh.data,sh.len);
  sh           = GothicShader::get(string_frm("light", materialMaps, ".frag.sprv"));
  auto fsLight = device.shader(sh.data,sh.len);
  lights       = device.pipeline(Triangles, state, vsLight, fsLight);
  if(opts.doRtScene) {
    if(opts.doRayQuery) {
      sh      = GothicShader::get(string_frm("light_rq_at", materialMaps, ".frag.sprv"));
      fsLight = device.shader(sh.data,sh.len);
      } else {
      sh      = GothicShader::get(string_frm("light_rq", materialMaps, ".frag.sprv"));
      fsLight = device.shader(sh.data,sh.len);
      }
    lightsRq = device.pipeline(Triangles, state, vsLight, fsLight);
    }
  if(Shaders::isVsmSupported()) {
    sh      = GothicShader::get(string_frm("light_vsm", materialMaps, ".frag.sprv"));
    fsLight = device.shader(sh.data,sh.len);
    lightsVsm = device.pipeline(Triangles, state, vsLight, fsLight);
    sh      = GothicShader::get(string_frm("light_vsm_hard", materialMaps, ".frag.sprv"));
    fsLight = device.shader(sh.data,sh.len);
    lightsVsmHard = device.pipeline(Triangles, state, vsLight, fsLight);
    sh      = GothicShader::get(string_frm("light_vsm_stochastic", materialMaps, ".frag.sprv"));
    fsLight = device.shader(sh.data,sh.len);
    lightsVsmStochastic = device.pipeline(Triangles, state, vsLight, fsLight);
    sh      = GothicShader::get(string_frm("light_vsm_probe", materialMaps, ".frag.sprv"));
    fsLight = device.shader(sh.data,sh.len);
    lightsVsmProbe = device.pipeline(Triangles, state, vsLight, fsLight);
    }
  if(!opts.doMaterialMaps) {
    sh        = GothicShader::get("light_orm.frag.sprv");
    fsLight   = device.shader(sh.data,sh.len);
    lightsWet = device.pipeline(Triangles, state, vsLight, fsLight);
    if(opts.doRtScene) {
      sh          = GothicShader::get(opts.doRayQuery ? "light_rq_at_orm.frag.sprv" : "light_rq_orm.frag.sprv");
      fsLight     = device.shader(sh.data,sh.len);
      lightsRqWet = device.pipeline(Triangles, state, vsLight, fsLight);
      }
    if(Shaders::isVsmSupported()) {
      sh            = GothicShader::get("light_vsm_orm.frag.sprv");
      fsLight       = device.shader(sh.data,sh.len);
      lightsVsmWet  = device.pipeline(Triangles, state, vsLight, fsLight);
      sh            = GothicShader::get("light_vsm_hard_orm.frag.sprv");
      fsLight       = device.shader(sh.data,sh.len);
      lightsVsmHardWet = device.pipeline(Triangles, state, vsLight, fsLight);
      sh            = GothicShader::get("light_vsm_stochastic_orm.frag.sprv");
      fsLight       = device.shader(sh.data,sh.len);
      lightsVsmStochasticWet = device.pipeline(Triangles, state, vsLight, fsLight);
      }
    }

  // Volumetric point lights (half-res instanced spheres with additive blend + full-res bilateral apply)
  {
    RenderState vstate = state;
    vstate.setZTestMode(RenderState::ZTestMode::Always);
    sh       = GothicShader::get("light_vol.frag.sprv");
    fsLight  = device.shader(sh.data, sh.len);
    lightVol = device.pipeline(Triangles, vstate, vsLight, fsLight);
    if(Shaders::isVsmSupported()) {
      sh          = GothicShader::get("light_vol_vsm.frag.sprv");
      fsLight     = device.shader(sh.data, sh.len);
      lightVolVsm = device.pipeline(Triangles, vstate, vsLight, fsLight);
      }
    if(opts.doRayQuery) {
      sh         = GothicShader::get("light_vol_rt.frag.sprv");
      fsLight    = device.shader(sh.data, sh.len);
      lightVolRt = device.pipeline(Triangles, vstate, vsLight, fsLight);
      }

    RenderState astate;
    astate.setCullFaceMode (RenderState::CullMode::NoCull);
    astate.setBlendSource  (RenderState::BlendMode::One);
    astate.setBlendDest    (RenderState::BlendMode::One);
    astate.setZTestMode    (RenderState::ZTestMode::Always);
    astate.setZWriteEnabled(false);
    auto vsh      = GothicShader::get("triangle.vert.sprv");
    auto fsh      = GothicShader::get("light_vol_apply.frag.sprv");
    lightVolApply = device.pipeline(Triangles, astate,
                                    device.shader(vsh.data, vsh.len),
                                    device.shader(fsh.data, fsh.len));
    }
  }

  tonemapping        = postEffect("triangle_uv", "tonemapping",    RenderState::ZTestMode::Always);
  motionView         = postEffect("triangle_uv", "motion_view",    RenderState::ZTestMode::Always);
  reactiveView       = postEffect("triangle_uv", "reactive_view",  RenderState::ZTestMode::Always);
  tonemappingUpscale = postEffect("triangle_uv", "tonemapping_up", RenderState::ZTestMode::Always);
  bloomDownKaris     = postEffect("triangle_uv", "bloom_down_karis", RenderState::ZTestMode::Always);
  bloomDown          = postEffect("triangle_uv", "bloom_down",       RenderState::ZTestMode::Always);
  dofPrefilter       = postEffect("triangle_uv", "dof_prefilter",    RenderState::ZTestMode::Always);
  dofDilate          = postEffect("triangle_uv", "dof_dilate",       RenderState::ZTestMode::Always);
  dofBokeh           = postEffect("triangle_uv", "dof_bokeh",        RenderState::ZTestMode::Always);
  dofFill            = postEffect("triangle_uv", "dof_fill",         RenderState::ZTestMode::Always);
  dofComposite       = postEffect("triangle_uv", "dof_composite",    RenderState::ZTestMode::Always);
  motionBlurVelocity    = postEffect("motion_blur_velocity",     RenderState::ZTestMode::Always);
  motionBlurTileMax     = postEffect("motion_blur_tile_max",     RenderState::ZTestMode::Always);
  motionBlurNeighborMax = postEffect("motion_blur_neighbor_max", RenderState::ZTestMode::Always);
  motionBlurGather      = postEffect("triangle_uv", "motion_blur_gather", RenderState::ZTestMode::Always);
  sssBlur            = postEffect("triangle_uv", "sss_blur",         RenderState::ZTestMode::Always);
  {
    // up the chain onto the larger level (One, One); into the scene as scene*(1-k) + bloom*k (One, SrcAlpha)
    auto blended = [&](std::string_view fs, RenderState::BlendMode dst) {
      RenderState state;
      state.setZTestMode    (RenderState::ZTestMode::Always);
      state.setZWriteEnabled(false);
      state.setBlendSource  (RenderState::BlendMode::One);
      state.setBlendDest    (dst);
      auto sh = GothicShader::get("triangle_uv.vert.sprv");
      auto vs = device.shader(sh.data,sh.len);
      sh      = GothicShader::get(string_frm(fs,".frag.sprv"));
      auto ps = device.shader(sh.data,sh.len);
      return device.pipeline(Triangles,state,vs,ps);
      };
    bloomUp  = blended("bloom_up",  RenderState::BlendMode::One);
    bloomMix = blended("bloom_mix", RenderState::BlendMode::SrcAlpha);
  }

  cmaa2EdgeColor2x2Presets[uint32_t(AaPreset::OFF)]    = Tempest::ComputePipeline();
  cmaa2EdgeColor2x2Presets[uint32_t(AaPreset::MEDIUM)] = computeShader("cmaa2_edges_color2x2_quality_0.comp.sprv");
  cmaa2EdgeColor2x2Presets[uint32_t(AaPreset::ULTRA)]  = computeShader("cmaa2_edges_color2x2_quality_1.comp.sprv");

  cmaa2ProcessCandidates = computeShader("cmaa2_process_candidates.comp.sprv");
#if defined(__APPLE__)
  // the Mac is always Metal: half colours, -14% of the pass; Vulkan would need shaderFloat16
  taaResolve             = postEffect("triangle", "taa_resolve_h", RenderState::ZTestMode::Always);
  taauResolve            = postEffect("triangle", "taau_resolve_h", RenderState::ZTestMode::Always);
#else
  taaResolve             = postEffect("triangle", "taa_resolve", RenderState::ZTestMode::Always);
  taauResolve            = postEffect("triangle", "taau_resolve", RenderState::ZTestMode::Always);
#endif
  taauPrepare            = postEffect("triangle", "taau_prepare", RenderState::ZTestMode::Always);
  taaSharpen             = postEffect("triangle", "taa_sharpen", RenderState::ZTestMode::Always);
  motionCamera           = postEffect("triangle",    "motion_camera",     RenderState::ZTestMode::Always);
  tonemappingBloom       = postEffect("triangle_uv", "tonemapping_bloom", RenderState::ZTestMode::Always);
  tonemappingTaa         = postEffect("triangle_uv", "tonemapping_taa",   RenderState::ZTestMode::Always);
  {
    auto sh = GothicShader::get("cmaa2_deferred_color_apply_2x2.vert.sprv");
    auto vs = device.shader(sh.data,sh.len);
    sh = GothicShader::get("cmaa2_deferred_color_apply_2x2.frag.sprv");
    auto fs = device.shader(sh.data,sh.len);
    cmaa2DeferredColorApply2x2 = device.pipeline(Tempest::Points,RenderState(),vs,fs);
  }

  hiZPot      = computeShader("hiz_pot.comp.sprv");
  hiZMip      = computeShader("hiz_mip.comp.sprv");
  ssrHzbBuild = computeShader("hiz_min.comp.sprv");
  ssrHzbMip4  = computeShader("hiz_min_mip.comp.sprv");

  if(opts.doRayQuery) {
    rtDbg       = postEffect("triangle_uv", "rt_dbg", RenderState::ZTestMode::NoEqual);
    }
  hashDbg = postEffect("triangle_uv", "hash_dbg");

  if(opts.doRayQuery) {
    RenderState state;
    state.setZTestMode    (RenderState::ZTestMode::Always);
    state.setZWriteEnabled(true);
    state.setBlendSource  (RenderState::BlendMode::SrcAlpha);
    state.setBlendDest    (RenderState::BlendMode::OneMinusSrcAlpha);

    auto sh = GothicShader::get(string_frm("triangle_uv",".vert.sprv"));
    auto vs = device.shader(sh.data,sh.len);

    sh      = GothicShader::get(string_frm("pathtrace",".frag.sprv"));
    auto fs = device.shader(sh.data,sh.len);
    rtPathtrace = device.pipeline(Triangles,state,vs,fs);
    }

  if(isGi1Supported()) {
    RenderState state;
    state.setCullFaceMode(RenderState::CullMode::NoCull);
    state.setZTestMode   (RenderState::ZTestMode::Less);

    auto sh = GothicShader::get("probe_dbg.vert.sprv");
    auto vs = device.shader(sh.data,sh.len);
    sh = GothicShader::get("probe_dbg.frag.sprv");
    auto fs = device.shader(sh.data,sh.len);
    probeDbg = device.pipeline(Triangles,state,vs,fs);

    sh = GothicShader::get("probe_hit_dbg.vert.sprv");
    vs = device.shader(sh.data,sh.len);
    sh = GothicShader::get("probe_hit_dbg.frag.sprv");
    fs = device.shader(sh.data,sh.len);
    probeHitDbg = device.pipeline(Triangles,state,vs,fs);

    probeInit      = computeShader("probe_init.comp.sprv");
    probeClear     = computeShader("probe_clear.comp.sprv");
    probeClearHash = computeShader("probe_clear_hash.comp.sprv");
    probeMakeHash  = computeShader("probe_make_hash.comp.sprv");
    probeVote      = computeShader("probe_vote.comp.sprv");
    probePrune     = computeShader("probe_prune.comp.sprv");
    probeAlocation = computeShader("probe_allocation.comp.sprv");
    probeHitAlloc  = computeShader("probe_hit_alloc.comp.sprv");
    probeClearVotes= computeShader("probe_clear_votes.comp.sprv");
    probeTrace     = computeShader("probe_trace.comp.sprv");
    fogSkyVis      = computeShader("fog_sky_vis.comp.sprv");
    probeRelight   = computeShader("probe_relight.comp.sprv");
    probeRelightNew= computeShader("probe_relight_new.comp.sprv");
    probeLighting  = computeShader("probe_lighting_orm.comp.sprv");
    probeStats     = computeShader("probe_stats.comp.sprv");

    state.setBlendSource  (RenderState::BlendMode::One);
    state.setBlendDest    (RenderState::BlendMode::SrcAlpha);  // for debugging
    state.setZTestMode    (RenderState::ZTestMode::NoEqual);
    state.setZWriteEnabled(false);
    sh = GothicShader::get("probe_ambient.vert.sprv");
    vs = device.shader(sh.data,sh.len);
    sh = GothicShader::get(string_frm("probe_ambient", materialMaps, ".frag.sprv"));
    fs = device.shader(sh.data,sh.len);
    probeAmbient = device.pipeline(Triangles,state,vs,fs);
    if(!opts.doMaterialMaps) {
      sh = GothicShader::get("probe_ambient_orm.frag.sprv");
      fs = device.shader(sh.data,sh.len);
      probeAmbientWet = device.pipeline(Triangles,state,vs,fs);
      }
    probeAmbientHalf  = computeShader(string_frm("probe_ambient_half",  materialMaps, ".comp.sprv"));
    probeAmbientApply = ambientLightShader(string_frm("probe_ambient_apply", materialMaps));
    if(!opts.doMaterialMaps) {
      probeAmbientHalfWet  = computeShader("probe_ambient_half_orm.comp.sprv");
      probeAmbientApplyWet = ambientLightShader("probe_ambient_apply_orm");
      }
    }

  if(isGi2Supported()) {
    RenderState state;
    state.setCullFaceMode(RenderState::CullMode::NoCull);
    state.setZTestMode   (RenderState::ZTestMode::Less);
    state.setZWriteEnabled(false);

    auto sh = GothicShader::get("surf_dbg.vert.sprv");
    auto vs = device.shader(sh.data,sh.len);
    sh = GothicShader::get("surf_dbg.frag.sprv");
    auto fs = device.shader(sh.data,sh.len);
    surfDbg = device.pipeline(Triangles,state,vs,fs);

    surfBinPass  = computeShader("surf_bin_pass.comp.sprv");
    surfBinClear = computeShader("surf_bin_clear.comp.sprv");
    surfBinAlloc = computeShader("surf_bin_alloc.comp.sprv");
    surfBinSort  = computeShader("surf_bin_sort.comp.sprv");

    surfUpdate   = computeShader("surf_update.comp.sprv");
    surfCulling  = computeShader("surf_culling.comp.sprv");
    surfDecimate = computeShader("surf_decimate.comp.sprv");
    surfCompact  = computeShader("surf_compact.comp.sprv");

    surfAlloc    = computeShader("surf_alloc.comp.sprv");
    surfApply    = computeShader("surf_apply.comp.sprv");
    surfFList    = computeShader("surf_freelist.comp.sprv");

    surfPathtrace = computeShader("surf_pathtrace.comp.sprv");
    surfRaycast   = computeShader("surf_raycast.comp.sprv");
    surLighting   = computeShader("surf_lighting.comp.sprv");
    }

  if(Shaders::isLightsTreeSupported()) {
    // the sort in 32 KB of shared memory where a workgroup has more (Metal gives 32 KB in all)
    const bool sharedSort = Resources::device().properties().compute.maxSharedMemory>=33*1024;
    lightsMorton   = computeShader(sharedSort ? "lights_morton_shared.comp.sprv" : "lights_morton.comp.sprv");
    lightsTopology = computeShader("lights_topology.comp.sprv");
    lightsTree     = computeShader("lights_tree.comp.sprv");
    lightsBvh      = computeShader("lights_bvh.comp.sprv");

    lightsTreeDbg    = postEffect("triangle_uv", "lightstree_dbg");
    }

  if(Shaders::isVsmSupported()) {
    fogEpipolarOcclusion = computeShader("fog_epipolar_occlusion.comp.sprv");
    fogEpipolarVsm       = computeShader("fog_epipolar_vsm.comp.sprv");
    }

  if(Shaders::isVsmSupported()) {
    vsmVisibilityPass  = computeShader("vsm_visibility_pass.comp.sprv");
    vsmCullMeshlets    = computeShader("vsm_cull_meshlets.comp.sprv");
    vsmClear           = computeShader("vsm_clear.comp.sprv");
    vsmClearOmni       = computeShader("vsm_clear_omni.comp.sprv");
    vsmCullLights      = computeShader("vsm_cull_lights.comp.sprv");
    vsmMarkPages       = computeShader("vsm_mark_pages.comp.sprv");
    vsmMarkOmniPages   = computeShader("vsm_mark_omni_pages.comp.sprv");
    vsmPostprocessOmni = computeShader("vsm_postprocess_omni.comp.sprv");
    vsmTrimPages       = computeShader("vsm_trim_pages.comp.sprv");
    vsmClumpPages      = computeShader("vsm_clump_pages.comp.sprv");
    vsmListPages       = computeShader("vsm_list_pages.comp.sprv");
    vsmSortPages       = computeShader("vsm_sort_pages.comp.sprv");
    vsmAllocPages      = computeShader("vsm_alloc_pages.comp.sprv");
    vsmAlloc2Pages     = computeShader("vsm_alloc_pages2.comp.sprv");
    vsmMergePages      = computeShader("vsm_merge_pages.comp.sprv");
    vsmPackDraw0       = computeShader("vsm_pack_draws0.comp.sprv");
    vsmPackDraw1       = computeShader("vsm_pack_draws1.comp.sprv");
    if(MeshLevels::vsmFrameStatsEnabled()) {
      vsmCullMeshletsStats = computeShader("vsm_cull_meshlets_stats.comp.sprv");
      vsmPackDraw0Stats    = computeShader("vsm_pack_draws0_stats.comp.sprv");
      vsmPackDraw1Stats    = computeShader("vsm_pack_draws1_stats.comp.sprv");
      vsmCountPrimitives   = computeShader("vsm_count_primitives.comp.sprv");
      }
    vsmFogPages        = computeShader("vsm_fog_mark_pages.comp.sprv");
    vsmFogShadow       = computeShader("vsm_fog_shadow.comp.sprv");

    vsmCacheReset      = computeShader("vsm_cache_reset.comp.sprv");
    vsmCacheSync       = computeShader("vsm_cache_sync.comp.sprv");
    vsmOmniCacheSync   = computeShader("vsm_omni_cache_sync.comp.sprv");
    vsmPagePrepare     = computeShader("vsm_page_prepare.comp.sprv");
    vsmDispSplit       = computeShader("vsm_disp_split.comp.sprv");
    {
      RenderState cstate;
      cstate.setCullFaceMode(RenderState::CullMode::NoCull);
      cstate.setZTestMode(RenderState::ZTestMode::Always);
      cstate.setZWriteEnabled(true);
      auto sh = GothicShader::get("vsm_cache_clear.vert.sprv");
      auto vs = device.shader(sh.data, sh.len);
      sh      = GothicShader::get("vsm_cache_clear.frag.sprv");
      auto fs = device.shader(sh.data, sh.len);
      vsmCacheClear = device.pipeline(Triangles, cstate, vs, fs);

      sh = GothicShader::get("vsm_cache_copy.vert.sprv");
      vs = device.shader(sh.data, sh.len);
      sh = GothicShader::get("vsm_cache_copy.frag.sprv");
      fs = device.shader(sh.data, sh.len);
      vsmCacheCopy = device.pipeline(Triangles, cstate, vs, fs);
    }
    {
      RenderState dstate;
      dstate.setCullFaceMode(RenderState::CullMode::Front);
      dstate.setZTestMode(RenderState::ZTestMode::Greater);
      dstate.setZWriteEnabled(true);
      auto sh = GothicShader::get("vsm_disp_raster.frag.sprv");
      auto fs = device.shader(sh.data, sh.len);
      sh      = GothicShader::get("vsm_disp_raster.vert.sprv");
      auto vs = device.shader(sh.data, sh.len);
      vsmDispRaster = device.pipeline(Triangles, dstate, vs, fs);
      if(opts.doMeshShading) {
        sh      = GothicShader::get("vsm_disp_raster.mesh.sprv");
        auto ms = device.shader(sh.data, sh.len);
        vsmDispRasterMesh = device.pipeline(dstate, Shader(), ms, fs);

        sh        = GothicShader::get("vsm_disp_raster_mp4.mesh.sprv");
        auto mp4s = device.shader(sh.data, sh.len);
        vsmDispRasterMeshMp4 = device.pipeline(dstate, Shader(), mp4s, fs);
        }
    }
    {
      RenderState vstate;
      vstate.setCullFaceMode(RenderState::CullMode::NoCull);
      vstate.setZTestMode(RenderState::ZTestMode::Greater);
      vstate.setZWriteEnabled(true);
      auto sh = GothicShader::get("vsm_voxel_raster.frag.sprv");
      auto fs = device.shader(sh.data, sh.len);
      sh      = GothicShader::get("vsm_voxel_raster.vert.sprv");
      auto vs = device.shader(sh.data, sh.len);
      vsmVoxelRaster = device.pipeline(Triangles, vstate, vs, fs);
      if(opts.doMeshShading) {
        sh      = GothicShader::get("vsm_voxel_raster.mesh.sprv");
        auto ms = device.shader(sh.data, sh.len);
        vsmVoxelRasterMesh = device.pipeline(vstate, Shader(), ms, fs);
        }
    }

    vsmDirectLight     = postEffect(string_frm("direct_light_vsm", materialMaps), RenderState::ZTestMode::NoEqual);
    if(!opts.doMaterialMaps)
      vsmDirectLightWet = postEffect("direct_light_vsm_orm", RenderState::ZTestMode::NoEqual);
    vsmDbg             = postEffect("vsm_dbg", RenderState::ZTestMode::Always);
    vsmRendering       = computeShader("vsm_rendering.comp.sprv");
    }

  {
    RenderState state;
    state.setCullFaceMode(RenderState::CullMode::Front);
    state.setZTestMode   (RenderState::ZTestMode::LEqual);

    auto sh = GothicShader::get("item.vert.sprv");
    auto vs = device.shader(sh.data,sh.len);
    sh = GothicShader::get("item.frag.sprv");
    auto fs = device.shader(sh.data,sh.len);
    inventory = device.pipeline(Triangles,state,vs,fs);
  }
  }

void Shaders::prepareOrderedProbes() {
  if(!probeOrderRequests.isEmpty())
    return;
  probeMakeHashOrdered   = computeShader("probe_make_hash_ordered.comp.sprv");
  probeRelightOrdered    = computeShader("probe_relight_ordered.comp.sprv");
  probeRelightNewOrdered = computeShader("probe_relight_new_ordered.comp.sprv");
  probeLightingOrdered   = computeShader("probe_lighting_ordered_orm.comp.sprv");
  probeOrderRequests     = computeShader("probe_order_requests.comp.sprv");
  }

bool Shaders::isVsmSupported() {
  auto& gpu = Resources::device().properties();
  if(gpu.compute.maxInvocations>=1024 && gpu.render.maxClipCullDistances>=4 &&
     gpu.render.maxViewportSize.w>=8192 && gpu.render.maxViewportSize.h>=8192) {
    return true;
    }
  return false;
  }

bool Shaders::isLightsTreeSupported() {
  auto& gpu = Resources::device().properties();
  if(gpu.compute.maxInvocations<512 || gpu.compute.maxSharedMemory<16*1024)
    return false;
  return true;
  }

bool Shaders::isGi1Supported() {
  // Not checked: the subgroup operations of probe_ambient.frag (subgroupAllEqual, subgroupBallot, subgroupShuffle in
  // the fragment stage, SPIR-V 1.3): Tempest does not report the supported stages and operations of subgroups. Run on
  // an RTX 3080 (Vulkan) and an M1 Pro (Metal); a GPU with ray query but without them is not covered (step-2.md, «2а»).
  auto& gpu = Resources::device().properties();
  if(!gpu.raytracing.rayQuery || !isLightsTreeSupported())
    return false;
  if(!gpu.hasStorageFormat(RGBA16F) || !gpu.hasStorageFormat(R32U) || !gpu.hasStorageFormat(R16))
    return false;
  if(gpu.tex2d.maxSize<4096 || gpu.compute.maxInvocations<256 || !gpu.descriptors.nonUniformIndexing)
    return false;
  return true;
  }

bool Shaders::isGi2Supported() {
  auto& gpu = Resources::device().properties();
  if(!gpu.raytracing.rayQuery)
    return false; //TODO: splatting
  if(gpu.compute.maxInvocations<256 || !gpu.descriptors.nonUniformIndexing)
    return false;
  if(!gpu.hasStorageFormat(RGBA16F))
    return false;
  return true;
  }

const RenderPipeline& Shaders::impostorPipeline(bool history, bool joint) const {
  std::lock_guard<std::mutex> guard(pipelineSync);
  auto& pipeline = impostor[history][joint];
  if(pipeline.isEmpty()) {
    RenderState state;
    state.setCullFaceMode(RenderState::CullMode::NoCull);
    state.setZTestMode(RenderState::ZTestMode::LEqual);
    state.setZWriteEnabled(true);
    auto& device = Resources::device();
    auto sh = GothicShader::get("impostor.vert.sprv");
    auto vs = device.shader(sh.data, sh.len);
    sh = GothicShader::get(string_frm(joint ? "impostor_joint" : "impostor", opts.doMaterialMaps ? "_orm" : "",
                                     history ? "_hist.frag.sprv" : ".frag.sprv"));
    auto fs = device.shader(sh.data, sh.len);
    pipeline = device.pipeline(Triangles, state, vs, fs);
    }
  return pipeline;
  }

const RenderPipeline* Shaders::materialPipeline(const Material& mat, DrawCommands::Type t, PipelineType pt, bool bl,
                                                Bough bough) const {
  if(t==DrawCommands::Static) {
    // same shader
    t = DrawCommands::Movable;
    }

  if(pt!=PipelineType::T_Main && !mat.isSolid()) {
    return nullptr;
    }
  if(pt!=PipelineType::T_Main && (mat.alpha==Material::Water || mat.alpha==Material::Waterfall)) {
    return nullptr;
    }
  if((pt==T_HistoryDepth || pt==T_HistoryDepthVerify) && t==DrawCommands::Pfx)
    return nullptr;

  const auto alpha   = (mat.isGhost ? Material::Ghost : mat.alpha);
  const bool trivial = (!mat.hasUvAnimation() && alpha==Material::Solid && t==DrawCommands::Landscape);
  if(bough==Bough::Cards && (t!=DrawCommands::Movable || alpha!=Material::AlphaTest || (pt!=T_Main && pt!=T_HistoryGBuffer)))
    return nullptr;

  // materials.json "two_sided": static/movable objects and skinned characters without culling in every pass,
  // the same shaders. The world mesh, morphs and particles are drawn as they were
  const bool twoSided = (mat.twoSided!=Material::TwoSided::Off &&
                         (t==DrawCommands::Movable || t==DrawCommands::Animated));
  // 6-Way volumetric lightmaps + optical-flow motion vectors for own transparent PFX (normal=+XYZ/mvx, orm=-XYZ/mvy)
  const bool pfx6Way  = (t==DrawCommands::Pfx && pt==T_Main && alpha==Material::Transparent &&
                         mat.normal!=nullptr && mat.orm!=nullptr);
  // Waterfall curtains write depth (with discard outside ragged edges) so Gothic's overlapping self-intersecting
  // 2002 waterfall polygons never double-blend into diagonal shards and TAA reprojects at the waterfall's true depth.
  const bool waterfallDepth = (alpha==Material::Transparent && mat.isWaterfallBody() && pt==T_Main);

  // the whole find-or-create under the lock: a concurrent caller must not see a half-built entry
  std::lock_guard<std::mutex> guard(pipelineSync);
  for(auto& i:materials) {
    if(i.alpha==alpha && i.type==t && i.pipelineType==pt && i.bindless==bl && i.trivial==trivial &&
       i.twoSided==twoSided && i.pfx6Way==pfx6Way && i.waterfallDepth==waterfallDepth && i.bough==bough)
      return &i.pipeline;
    }

  RenderState state;
  state.setCullFaceMode(twoSided ? RenderState::CullMode::NoCull : RenderState::CullMode::Front);
  state.setZTestMode   (RenderState::ZTestMode::LEqual);
  //state.setZTestMode   (RenderState::ZTestMode::Less);

  if(pt==PipelineType::T_Shadow || pt==PipelineType::T_Vsm) {
    state.setZTestMode(RenderState::ZTestMode::Greater); //FIXME
    }
  if(pt==PipelineType::T_Vsm) {
    // state.setZTestMode(RenderState::ZTestMode::Always); //FIXME
    state.setZTestMode(RenderState::ZTestMode::Greater); //FIXME
    // the mesh shader culls by itself (main.vert, meshShader): the sun's pages as before, a lamp's faces and a
    // two-sided material not at all
    if(options().doMeshShading && t!=DrawCommands::Pfx &&
       !(mat.isTesselated() && Resources::device().properties().tesselationShader && t==DrawCommands::Landscape))
      state.setCullFaceMode(RenderState::CullMode::NoCull);
    }

  switch(alpha) {
    case Material::Solid:
    case Material::AlphaTest:
    case Material::Water:
      break;
    case Material::Ghost:
      if(t==DrawCommands::Pfx) {
        // a haze (particles.d "haze"): the frame shifted, no surface of its own. Blended for the TAA reactive mask:
        // the colour goes out with alpha 1, the mask with the haze's strength as alpha (main.frag mainGhost)
        state.setBlendSource  (RenderState::BlendMode::SrcAlpha);
        state.setBlendDest    (RenderState::BlendMode::OneMinusSrcAlpha);
        state.setZWriteEnabled(false);
        }
      break;
    case Material::Transparent:
    case Material::Waterfall:
      state.setBlendSource  (RenderState::BlendMode::SrcAlpha); // premultiply in shader
      state.setBlendDest    (RenderState::BlendMode::OneMinusSrcAlpha);
      state.setZWriteEnabled(waterfallDepth);
      break;
    case Material::AdditiveLight:
      state.setBlendSource  (RenderState::BlendMode::SrcAlpha);
      state.setBlendDest    (RenderState::BlendMode::One);
      state.setZWriteEnabled(false);
      break;
    case Material::Multiply:
    case Material::Multiply2:
      state.setBlendSource  (RenderState::BlendMode::DstColor);
      state.setBlendDest    (RenderState::BlendMode::SrcColor);
      state.setZWriteEnabled(false);
      break;
    }

  static bool overdrawDbg = false;
  if(overdrawDbg &&
      (alpha==Material::Solid || alpha==Material::AlphaTest) && t!=DrawCommands::Landscape && pt!=T_Shadow) {
    state.setBlendSource(RenderState::BlendMode::One);
    state.setBlendDest  (RenderState::BlendMode::One);
    state.setZWriteEnabled(false);
    state.setZTestMode(RenderState::ZTestMode::Always);
    }

  const char* vsTok = "";
  const char* fsTok = "";

  switch(t) {
    case DrawCommands::Landscape:
      vsTok = "lnd";
      fsTok = "lnd";
      break;
    case DrawCommands::Static:
    case DrawCommands::Movable:
      vsTok = "obj";
      fsTok = "obj";
      break;
    case DrawCommands::Animated:
      vsTok = "ani";
      fsTok = "obj";
      break;
    case DrawCommands::Pfx:
      vsTok = "pfx";
      fsTok = "pfx";
      break;
    case DrawCommands::Morph:
      vsTok = "mph";
      fsTok = "obj";
      break;
    }
  if(bough==Bough::Cards) {
    vsTok = "bough";
    fsTok = "bough";
    } else if(bough==Bough::Joint) {
    vsTok = "joint";
    fsTok = "joint";
    }

  auto& device = Resources::device();
  const char* typeVsM = nullptr;
  const char* typeVsD = nullptr;
  const char* typeVsV = nullptr;
  const char* typeFsM = nullptr;
  const char* typeFsD = nullptr;
  const char* typeFsV = nullptr;

  // the G-buffer pass of objects has vertex variants of its own: they also compute the previous vertex for motion
  // vectors (main_obj_g, main_ani_g, main_mph_g); landscape and particles write no motion of their own
  const char* gbufVs = (t==DrawCommands::Landscape || t==DrawCommands::Pfx) ? "" : "_g";
  switch(alpha) {
    case Material::Solid:
      typeVsM = gbufVs;
      typeFsM = "_g";
      typeVsD = "_d";
      typeFsD = "_d";
      typeVsV = "_v";
      typeFsV = "_v";
      if(trivial)
        typeFsM = "_g_s";
      break;
    case Material::AlphaTest:
      typeVsM = gbufVs;
      typeFsM = "_g_at";
      typeVsD = "_d_at";
      typeFsD = "_d_at";
      typeVsV = "_v_at";
      typeFsV = "_v_at";
      break;
    case Material::Transparent:
      typeVsM = "_f";
      typeFsM = "_f";
      break;
    case Material::Multiply:
    case Material::Multiply2:
      typeVsM = "";
      typeFsM = "_m";
      break;
    case Material::AdditiveLight:
      typeVsM = "";
      typeFsM = "_e";
      break;
    case Material::Water:
      typeVsM = (!device.properties().tesselationShader && t==DrawCommands::Landscape) ? "_w" : "_f";
      typeFsM = "_w";
      break;
    case Material::Waterfall:
      typeVsM = (t==DrawCommands::Landscape || t==DrawCommands::Movable) ? "_wf" : "_f";
      typeFsM = "_wf";
      break;
    case Material::Ghost:
      typeVsM = "";
      typeFsM = "_x";
      break;
    }

  const char* typeVs = "";
  const char* typeFs = "";
  switch(pt) {
    case T_Shadow:
    case T_Depth:
      typeVs = typeVsD;
      typeFs = typeFsD;
      break;
    case T_Vsm:
      typeVs = typeVsV;
      typeFs = typeFsV;
      break;
    case T_Main:
    case T_HistoryGBuffer:
    case T_HistoryDepth:
    case T_HistoryDepthVerify:
      typeVs = typeVsM;
      typeFs = typeFsM;
      break;
    }

  if(typeVs==nullptr || typeFs==nullptr)
    return nullptr;

  const char* bindless = bl ? "_bindless" : "_slot";
  const char* historyFragment = "";
  switch(pt) {
    case T_HistoryGBuffer:    historyFragment = "_hist";              break;
    case T_HistoryDepth:      historyFragment = "_hist_depth";        break;
    case T_HistoryDepthVerify: historyFragment = "_hist_depth_verify"; break;
    default: break;
    }
  const bool  history = historyFragment[0]!='\0';
  const char* historyGeometry = history && t!=DrawCommands::Pfx && bough!=Bough::Cards ? "_hist" : "";
  if(pt==T_HistoryGBuffer && bough==Bough::Cards && TreeBough::coverageEnabled())
    historyFragment = historyGeometry = "_coverage";
  const bool mapsMain      = (pt==T_Main || history) && (alpha==Material::Solid || alpha==Material::AlphaTest);
  const bool mapsDepth     = (pt==T_Depth || pt==T_Shadow) && alpha==Material::AlphaTest;
  const bool mapsWaterGeom = pt==T_Main && ((alpha==Material::Water && t==DrawCommands::Landscape) ||
                                            (alpha==Material::Waterfall && (t==DrawCommands::Landscape || t==DrawCommands::Movable)));
  const bool mapsWaterFrag = pt==T_Main && (alpha==Material::Water || alpha==Material::Waterfall);
  const char* materialMapsGeom = opts.doMaterialMaps && (mapsMain || mapsDepth || mapsWaterGeom) ? "_orm" : "";
  const char* materialMapsFrag = opts.doMaterialMaps && (mapsMain || mapsDepth || mapsWaterFrag || pfx6Way) ? "_orm" : "";

  materials.emplace_front();
  auto& b = materials.front();
  b.alpha        = alpha;
  b.type         = t;
  b.pipelineType = pt;
  b.bindless     = bl;
  b.trivial        = trivial;
  b.twoSided       = twoSided;
  b.pfx6Way        = pfx6Way;
  b.waterfallDepth = waterfallDepth;
  b.bough          = bough;

  if(mat.isTesselated() && device.properties().tesselationShader && t==DrawCommands::Landscape && true) {
    auto shVs = GothicShader::get(string_frm("main_", vsTok, typeVs, bindless, ".vert.sprv"));
    auto shTc = GothicShader::get(string_frm("main_", vsTok, typeVs, materialMapsGeom, bindless, ".tesc.sprv"));
    auto shTe = GothicShader::get(string_frm("main_", vsTok, typeVs, materialMapsGeom, bindless, ".tese.sprv"));
    auto shFs = GothicShader::get(string_frm("main_", fsTok, typeFs, materialMapsFrag, bindless, ".frag.sprv"));

    auto vs = device.shader(shVs.data,shVs.len);
    auto tc = device.shader(shTc.data,shTc.len);
    auto te = device.shader(shTe.data,shTe.len);
    auto fs = device.shader(shFs.data,shFs.len);
    b.pipeline = device.pipeline(Triangles, state, vs, tc, te, fs);
    }
  else if(options().doMeshShading && t!=DrawCommands::Pfx) {
    auto shMs = GothicShader::get(string_frm("main_", vsTok, typeVs, materialMapsGeom, historyGeometry, bindless, ".mesh.sprv"));
    auto shFs = GothicShader::get(string_frm("main_", fsTok, typeFs, materialMapsFrag, historyFragment, bindless, ".frag.sprv"));

    auto ms = device.shader(shMs.data,shMs.len);
    auto fs = device.shader(shFs.data,shFs.len);
    b.pipeline = device.pipeline(state, Shader(), ms, fs);
    }
  else if(t!=DrawCommands::Pfx) {
    auto shVs = GothicShader::get(string_frm("main_", vsTok, typeVs, materialMapsGeom, historyGeometry, bindless, ".vert.sprv"));
    auto shFs = GothicShader::get(string_frm("main_", fsTok, typeFs, materialMapsFrag, historyFragment, bindless, ".frag.sprv"));

    auto vs = device.shader(shVs.data,shVs.len);
    auto fs = device.shader(shFs.data,shFs.len);
    b.pipeline = device.pipeline(Triangles, state, vs, fs);
    }
  else {
    auto shVs = GothicShader::get(string_frm("main_", vsTok, typeVs, materialMapsGeom, ".vert.sprv"));
    auto shFs = GothicShader::get(string_frm("main_", fsTok, typeFs, materialMapsFrag, historyFragment, ".frag.sprv"));

    auto vs = device.shader(shVs.data,shVs.len);
    auto fs = device.shader(shFs.data,shFs.len);
    b.pipeline = device.pipeline(Triangles, state, vs, fs);
    }

  return &b.pipeline;
  }

void Shaders::compileVisBufferShaders(bool historySupported) {
  if(!opts.doBindless)
    return;
  auto& device = Resources::device();
  const bool use64 = device.properties().bufferInt64Atomics;
  visClear     = computeShader("vis_clear.comp.sprv");
  visHiZRetest = computeShader("vis_hiz_retest.comp.sprv");
  hiZPotVis    = computeShader(use64 ? "hiz_pot_vis64.comp.sprv" : "hiz_pot_vis32.comp.sprv");
  if(historySupported)
    hizHistoryPotVis = computeShader(use64 ? "hiz_history_pot_vis64.comp.sprv" : "hiz_history_pot_vis32.comp.sprv");
  if(use64) {
    visSwRaster    = computeShader("vis_sw_raster64.comp.sprv");
    visSwRasterAt  = computeShader("vis_sw_raster_at64.comp.sprv");
    visVoxelRaster = computeShader("vis_voxel_raster64.comp.sprv");
    visSkinSw      = computeShader("vis_skin_sw64.comp.sprv");
    } else {
    visSwRaster32Depth    = computeShader("vis_sw_raster32_depth.comp.sprv");
    visSwRaster32Id       = computeShader("vis_sw_raster32_id.comp.sprv");
    visSwRasterAt32Depth  = computeShader("vis_sw_raster_at32_depth.comp.sprv");
    visSwRasterAt32Id     = computeShader("vis_sw_raster_at32_id.comp.sprv");
    visVoxelRaster32Depth = computeShader("vis_voxel_raster32_depth.comp.sprv");
    visVoxelRaster32Id    = computeShader("vis_voxel_raster32_id.comp.sprv");
    visSkinSw32Depth      = computeShader("vis_skin_sw32_depth.comp.sprv");
    visSkinSw32Id         = computeShader("vis_skin_sw32_id.comp.sprv");
    }
  visSkinPrepare = computeShader("vis_skin_prepare.comp.sprv");
  visSkinDeform  = computeShader("vis_skin_deform.comp.sprv");
  if(opts.doMaterialMaps) {
    visDispSplit = computeShader("vis_disp_split.comp.sprv");
    if(use64) {
      visDispSwRaster = computeShader("vis_disp_sw_raster64.comp.sprv");
      } else {
      visDispSwRaster32Depth = computeShader("vis_disp_sw_raster32_depth.comp.sprv");
      visDispSwRaster32Id    = computeShader("vis_disp_sw_raster32_id.comp.sprv");
      }
    }

  {
    RenderState st;
    st.setCullFaceMode(RenderState::CullMode::Front);
    st.setZTestMode   (RenderState::ZTestMode::LEqual);
    st.setZWriteEnabled(!use64);

    auto shVs = GothicShader::get("vis_hw_raster.vert.sprv");
    auto shFs = GothicShader::get(use64 ? "vis_hw_raster64.frag.sprv" : "vis_hw_raster_att.frag.sprv");
    auto vs   = device.shader(shVs.data, shVs.len);
    auto fs   = device.shader(shFs.data, shFs.len);
    visHwRaster = device.pipeline(Triangles, st, vs, fs);
    RenderState st2 = st;
    st2.setCullFaceMode(RenderState::CullMode::NoCull);
    visHwRasterTwoSided = device.pipeline(Triangles, st2, vs, fs);

    auto shAtVs = GothicShader::get("vis_hw_raster_at.vert.sprv");
    auto shAtFs = GothicShader::get(use64 ? "vis_hw_raster_at64.frag.sprv" : "vis_hw_raster_at_att.frag.sprv");
    auto atVs   = device.shader(shAtVs.data, shAtVs.len);
    auto atFs   = device.shader(shAtFs.data, shAtFs.len);
    visHwRasterAt         = device.pipeline(Triangles, st,  atVs, atFs);
    visHwRasterAtTwoSided = device.pipeline(Triangles, st2, atVs, atFs);

    auto shSkinVs = GothicShader::get("vis_skin_hw.vert.sprv");
    auto shSkinFs = GothicShader::get(use64 ? "vis_hw_raster64.frag.sprv" : "vis_hw_raster_skin_att.frag.sprv");
    auto skinVs   = device.shader(shSkinVs.data, shSkinVs.len);
    auto skinFs   = device.shader(shSkinFs.data, shSkinFs.len);
    visSkinHw     = device.pipeline(Triangles, st, skinVs, skinFs);

    if(opts.doMaterialMaps) {
      auto shDvs = GothicShader::get("vis_disp_hw_raster.vert.sprv");
      auto dvs   = device.shader(shDvs.data, shDvs.len);
      visDispHwRaster = device.pipeline(Triangles, st, dvs, fs);
      }

    if(opts.doMeshShading) {
      auto shMs  = GothicShader::get("vis_hw_raster.mesh.sprv");
      auto shMfs = GothicShader::get(use64 ? "vis_hw_raster64_mesh.frag.sprv" : "vis_hw_raster_att_mesh.frag.sprv");
      auto ms    = device.shader(shMs.data, shMs.len);
      auto mfs   = device.shader(shMfs.data, shMfs.len);
      visHwRasterMesh         = device.pipeline(st,  Shader(), ms, mfs);
      visHwRasterMeshTwoSided = device.pipeline(st2, Shader(), ms, mfs);

      auto shAtMs  = GothicShader::get("vis_hw_raster_at.mesh.sprv");
      auto shAtMfs = GothicShader::get(use64 ? "vis_hw_raster_at64_mesh.frag.sprv" : "vis_hw_raster_at_att_mesh.frag.sprv");
      auto atMs    = device.shader(shAtMs.data, shAtMs.len);
      auto atMfs   = device.shader(shAtMfs.data, shAtMfs.len);
      visHwRasterAtMesh         = device.pipeline(st,  Shader(), atMs, atMfs);
      visHwRasterAtMeshTwoSided = device.pipeline(st2, Shader(), atMs, atMfs);

      auto shSkinMs  = GothicShader::get("vis_skin_hw.mesh.sprv");
      auto shSkinMfs = GothicShader::get(use64 ? "vis_hw_raster64_mesh.frag.sprv" : "vis_hw_raster_skin_att_mesh.frag.sprv");
      auto skinMs    = device.shader(shSkinMs.data, shSkinMs.len);
      auto skinMfs   = device.shader(shSkinMfs.data, shSkinMfs.len);
      visSkinHwMesh  = device.pipeline(st, Shader(), skinMs, skinMfs);

      if(opts.doMaterialMaps) {
        auto shDms = GothicShader::get("vis_disp_hw_raster.mesh.sprv");
        auto dms   = device.shader(shDms.data, shDms.len);
        visDispHwRasterMesh = device.pipeline(st, Shader(), dms, mfs);

        auto shDmp4 = GothicShader::get("vis_disp_hw_raster_mp4.mesh.sprv");
        auto dmp4   = device.shader(shDmp4.data, shDmp4.len);
        visDispHwRasterMeshMp4 = device.pipeline(st, Shader(), dmp4, mfs);
        }
      }
  }

  {
    RenderState st;
    st.setCullFaceMode(RenderState::CullMode::NoCull);
    st.setZTestMode   (use64 ? RenderState::ZTestMode::LEqual : RenderState::ZTestMode::Always);
    st.setZWriteEnabled(true);

    auto shVs = GothicShader::get("triangle.vert.sprv");
    auto vs   = device.shader(shVs.data, shVs.len);

    const char* modeTok = use64 ? "" : "_att";
    const char* ormTok  = opts.doMaterialMaps ? "_orm" : "";
    auto shFs = GothicShader::get(string_frm("vis_resolve", modeTok, ormTok, ".frag.sprv"));
    auto fs   = device.shader(shFs.data, shFs.len);
    visResolve = device.pipeline(Triangles, st, vs, fs);

    // Phase 5.2 + 5.4 + 6.1 + Stage 2B: hierarchical 64/32/16 tile-based material binning (LIGHT / HEAVY / LANDSCAPE / FOLIAGE / SURFACE).
    visTileClassify = computeShader(use64 ? "vis_tile_classify64.comp.sprv" : "vis_tile_classify32.comp.sprv");
    auto shTileVs   = GothicShader::get("vis_tile_quad.vert.sprv");
    auto tileVs     = device.shader(shTileVs.data, shTileVs.len);
    auto shLightFs  = GothicShader::get(string_frm("vis_resolve_light", modeTok, ormTok, ".frag.sprv"));
    auto lightFs    = device.shader(shLightFs.data, shLightFs.len);
    auto shHeavyFs  = GothicShader::get(string_frm("vis_resolve_heavy", modeTok, ormTok, ".frag.sprv"));
    auto heavyFs    = device.shader(shHeavyFs.data, shHeavyFs.len);
    auto shFolFs    = GothicShader::get(string_frm("vis_resolve_foliage", modeTok, ormTok, ".frag.sprv"));
    auto folFs      = device.shader(shFolFs.data, shFolFs.len);
    auto shLndFs    = GothicShader::get(string_frm("vis_resolve_lnd", modeTok, ormTok, ".frag.sprv"));
    auto lndFs      = device.shader(shLndFs.data, shLndFs.len);
    auto shSurfFs   = GothicShader::get(string_frm("vis_resolve_surface", modeTok, ormTok, ".frag.sprv"));
    auto surfFs     = device.shader(shSurfFs.data, shSurfFs.len);
    auto shSkinResFs = GothicShader::get(string_frm("vis_resolve_skinned", modeTok, ormTok, ".frag.sprv"));
    auto skinResFs   = device.shader(shSkinResFs.data, shSkinResFs.len);
    visResolveSkinned       = device.pipeline(Triangles, st, vs,     skinResFs);
    visResolveTileLight     = device.pipeline(Triangles, st, tileVs, lightFs);
    visResolveTileHeavy     = device.pipeline(Triangles, st, tileVs, heavyFs);
    visResolveTileFoliage   = device.pipeline(Triangles, st, tileVs, folFs);
    visResolveTileLandscape = device.pipeline(Triangles, st, tileVs, lndFs);
    visResolveTileSurface   = device.pipeline(Triangles, st, tileVs, surfFs);
    visResolveTileSkinned   = device.pipeline(Triangles, st, tileVs, skinResFs);

    if(historySupported) {
      auto shHfs = GothicShader::get(string_frm("vis_resolve", modeTok, ormTok, "_hist.frag.sprv"));
      auto hfs   = device.shader(shHfs.data, shHfs.len);
      visResolveHist = device.pipeline(Triangles, st, vs, hfs);

      auto shLightHfs = GothicShader::get(string_frm("vis_resolve_light", modeTok, ormTok, "_hist.frag.sprv"));
      auto lightHfs   = device.shader(shLightHfs.data, shLightHfs.len);
      auto shHeavyHfs = GothicShader::get(string_frm("vis_resolve_heavy", modeTok, ormTok, "_hist.frag.sprv"));
      auto heavyHfs   = device.shader(shHeavyHfs.data, shHeavyHfs.len);
      auto shFolHfs   = GothicShader::get(string_frm("vis_resolve_foliage", modeTok, ormTok, "_hist.frag.sprv"));
      auto folHfs     = device.shader(shFolHfs.data, shFolHfs.len);
      auto shLndHfs   = GothicShader::get(string_frm("vis_resolve_lnd", modeTok, ormTok, "_hist.frag.sprv"));
      auto lndHfs     = device.shader(shLndHfs.data, shLndHfs.len);
      auto shSurfHfs  = GothicShader::get(string_frm("vis_resolve_surface", modeTok, ormTok, "_hist.frag.sprv"));
      auto surfHfs    = device.shader(shSurfHfs.data, shSurfHfs.len);
      auto shSkinResHfs = GothicShader::get(string_frm("vis_resolve_skinned", modeTok, ormTok, "_hist.frag.sprv"));
      auto skinResHfs   = device.shader(shSkinResHfs.data, shSkinResHfs.len);
      visResolveSkinnedHist       = device.pipeline(Triangles, st, vs,     skinResHfs);
      visResolveTileLightHist     = device.pipeline(Triangles, st, tileVs, lightHfs);
      visResolveTileHeavyHist     = device.pipeline(Triangles, st, tileVs, heavyHfs);
      visResolveTileFoliageHist   = device.pipeline(Triangles, st, tileVs, folHfs);
      visResolveTileLandscapeHist = device.pipeline(Triangles, st, tileVs, lndHfs);
      visResolveTileSurfaceHist   = device.pipeline(Triangles, st, tileVs, surfHfs);
      visResolveTileSkinnedHist   = device.pipeline(Triangles, st, tileVs, skinResHfs);
      }
  }
  }

RenderPipeline Shaders::postEffect(std::string_view name) {
  return postEffect("triangle",name);
  }

RenderPipeline Shaders::postEffect(std::string_view name, Tempest::RenderState::ZTestMode ztest) {
  return postEffect("triangle",name,ztest);
  }

RenderPipeline Shaders::postEffect(std::string_view vsName, std::string_view fsName, Tempest::RenderState::ZTestMode ztest) {
  auto& device = Resources::device();

  RenderState stateFsq;
  stateFsq.setZTestMode    (ztest);
  stateFsq.setZWriteEnabled(false);

  auto sh = GothicShader::get(string_frm(vsName,".vert.sprv"));
  auto vs = device.shader(sh.data,sh.len);

  sh      = GothicShader::get(string_frm(fsName,".frag.sprv"));
  auto fs = device.shader(sh.data,sh.len);
  return device.pipeline(Triangles,stateFsq,vs,fs);
  }

ComputePipeline Shaders::computeShader(std::string_view name) {
  auto& device = Resources::device();
  auto  sh     = GothicShader::get(name);
  return device.pipeline(device.shader(sh.data,sh.len));
  }

RenderPipeline Shaders::fogShader(std::string_view name) {
  auto& device = Resources::device();
  const bool fogDbg = false;

  RenderState state;
  state.setZWriteEnabled(false);
  state.setBlendSource  (RenderState::BlendMode::One);
  if(!fogDbg) {
    state.setBlendDest(RenderState::BlendMode::OneMinusSrcAlpha);
    }

  auto sh = GothicShader::get("triangle.vert.sprv");
  auto vs = device.shader(sh.data,sh.len);

  sh      = GothicShader::get(string_frm(name,".frag.sprv"));
  auto fs = device.shader(sh.data,sh.len);
  return device.pipeline(Triangles,state,vs,fs);
  }

RenderPipeline Shaders::bloodDecalShader(bool materialMaps) {
  auto& device = Resources::device();

  // No depth attachment: the fragment shader projects the box onto the scene depth itself.
  // The box is drawn from inside (front faces culled) so it works with the camera in it too.
  // One multiplying blend for both targets, dst*(1-a + src): the shader writes a*multiplier, so the
  // surface shows through the blood (albedo) and the wet film scales its roughness down (ORM G).
  RenderState state;
  state.setZTestMode    (RenderState::ZTestMode::Always);
  state.setZWriteEnabled(false);
  state.setCullFaceMode (RenderState::CullMode::Back);
  state.setBlendSource  (RenderState::BlendMode::DstColor);
  state.setBlendDest    (RenderState::BlendMode::OneMinusSrcAlpha);
  state.setColorWriteMask(0, RenderState::RGB); // albedo alpha holds the material hint bits
  if(materialMaps)
    state.setColorWriteMask(1, RenderState::G);  // roughness only: occlusion, metal and the map flag stay

  auto sh = GothicShader::get("blood_decal.vert.sprv");
  auto vs = device.shader(sh.data,sh.len);

  sh      = GothicShader::get(materialMaps ? "blood_decal_orm.frag.sprv" : "blood_decal.frag.sprv");
  auto fs = device.shader(sh.data,sh.len);
  return device.pipeline(Triangles,state,vs,fs);
  }

RenderPipeline Shaders::worldDecalShader() {
  auto& device = Resources::device();

  RenderState state;
  state.setZTestMode    (RenderState::ZTestMode::Always);
  state.setZWriteEnabled(false);
  state.setCullFaceMode (RenderState::CullMode::Back);
  state.setBlendSource  (RenderState::BlendMode::One);
  state.setBlendDest    (RenderState::BlendMode::OneMinusSrcAlpha);

  auto sh = GothicShader::get("world_decal.vert.sprv");
  auto vs = device.shader(sh.data,sh.len);

  sh      = GothicShader::get("world_decal.frag.sprv");
  auto fs = device.shader(sh.data,sh.len);
  return device.pipeline(Triangles,state,vs,fs);
  }

RenderPipeline Shaders::inWaterShader(std::string_view name, bool isScattering) {
  auto& device = Resources::device();

  RenderState state;
  state.setZWriteEnabled(false);

  if(isScattering) {
    state.setBlendSource(RenderState::BlendMode::One);
    state.setBlendDest  (RenderState::BlendMode::One);
    } else {
    state.setBlendSource(RenderState::BlendMode::Zero);
    state.setBlendDest  (RenderState::BlendMode::SrcColor);
    }

  auto sh = GothicShader::get("triangle.vert.sprv");
  auto vs = device.shader(sh.data,sh.len);

  sh      = GothicShader::get(string_frm(name,".frag.sprv"));
  auto fs = device.shader(sh.data,sh.len);
  return device.pipeline(Triangles,state,vs,fs);
  }

RenderPipeline Shaders::reflectionShader(std::string_view name, bool hasMeshlets, bool additive,
                                         std::string_view meshShader) {
  auto& device = Resources::device();

  RenderState state;
  state.setZTestMode    (RenderState::ZTestMode::LEqual);
  state.setZWriteEnabled(false);
  if(additive) {
    state.setBlendSource(RenderState::BlendMode::One);
    state.setBlendDest  (RenderState::BlendMode::One);
    }

  auto sh = GothicShader::get("triangle.vert.sprv");
  auto vs = device.shader(sh.data,sh.len);
  sh      = GothicShader::get(name);
  auto fs = device.shader(sh.data,sh.len);

  if(hasMeshlets) {
    sh = GothicShader::get(meshShader);
    vs = device.shader(sh.data,sh.len);
    }

  return device.pipeline(Triangles, state, vs, fs);
  }

RenderPipeline Shaders::ambientLightShader(std::string_view name) {
  auto& device = Resources::device();

  RenderState state;
  state.setBlendSource  (RenderState::BlendMode::One);
  state.setBlendDest    (RenderState::BlendMode::SrcAlpha); // debug
  state.setZTestMode    (RenderState::ZTestMode::NoEqual);
  state.setZWriteEnabled(false);

  auto sh = GothicShader::get("triangle.vert.sprv");
  auto vs = device.shader(sh.data,sh.len);
  sh      = GothicShader::get(string_frm(name,".frag.sprv"));
  auto fs = device.shader(sh.data,sh.len);

  return device.pipeline(Triangles, state, vs, fs);
  }
