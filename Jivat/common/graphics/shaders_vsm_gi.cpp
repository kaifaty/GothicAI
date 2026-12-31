#include "shaders.h"

#include <Tempest/Device>
#include <Tempest/RenderState>
#include <Tempest/Shader>

#include "resources.h"
#include "meshlevels.h"
#include "shader.h"
#include "utils/string_frm.h"

using namespace Tempest;

void Shaders::compileGiAndLightsTreeShaders() {
  auto& device = Resources::device();
  const char* materialMaps = opts.doMaterialMaps ? "_orm" : "";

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
  }

void Shaders::compileVsmAndEpipolarShaders() {
  auto& device = Resources::device();
  const char* materialMaps = opts.doMaterialMaps ? "_orm" : "";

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
      vsmPageStats         = computeShader("vsm_page_stats.comp.sprv");
      }
    vsmFogPages        = computeShader("vsm_fog_mark_pages.comp.sprv");
    vsmFogShadow       = computeShader("vsm_fog_shadow.comp.sprv");

    vsmCacheReset      = computeShader("vsm_cache_reset.comp.sprv");
    vsmCacheSync       = computeShader(MeshLevels::vsmFrameStatsEnabled() ? "vsm_cache_sync_stats.comp.sprv" : "vsm_cache_sync.comp.sprv");
    vsmCacheCrowns     = computeShader("vsm_cache_crowns.comp.sprv");
    vsmCacheSyncNear   = computeShader(MeshLevels::vsmFrameStatsEnabled() ? "vsm_cache_sync_near_stats.comp.sprv" : "vsm_cache_sync_near.comp.sprv");
    vsmCacheRetry      = computeShader("vsm_cache_retry.comp.sprv");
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
      auto sh = GothicShader::get(opts.voxelStats ? "vsm_voxel_stats.frag.sprv" : "vsm_voxel_raster.frag.sprv");
      auto fs = device.shader(sh.data, sh.len);
      sh      = GothicShader::get(opts.voxelStats ? "vsm_voxel_stats.vert.sprv" : "vsm_voxel_raster.vert.sprv");
      auto vs = device.shader(sh.data, sh.len);
      vsmVoxelRaster = device.pipeline(Triangles, vstate, vs, fs);
      if(opts.doMeshShading) {
        sh      = GothicShader::get(opts.voxelStats ? "vsm_voxel_stats.mesh.sprv" : "vsm_voxel_raster.mesh.sprv");
        auto ms = device.shader(sh.data, sh.len);
        vsmVoxelRasterMesh = device.pipeline(vstate, Shader(), ms, fs);
        if(isVulkanBackend()) {
          const auto dual = GothicShader::get("shoot_sun_dual.mesh.sprv");
          const auto depth = GothicShader::get("main_obj_v_slot.frag.sprv");
          shootSunDual = device.pipeline(vstate, Shader(), device.shader(dual.data,dual.len), device.shader(depth.data,depth.len));
          }
        }
    }

    vsmDirectLight     = postEffect(string_frm("direct_light_vsm", materialMaps), RenderState::ZTestMode::NoEqual);
    if(!opts.doMaterialMaps)
      vsmDirectLightWet = postEffect("direct_light_vsm_orm", RenderState::ZTestMode::NoEqual);
    vsmDbg             = postEffect("vsm_dbg", RenderState::ZTestMode::Always);
    vsmRendering       = computeShader("vsm_rendering.comp.sprv");
    }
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
    visVoxelRaster = computeShader(opts.voxelStats ? "vis_voxel_stats.comp.sprv" : "vis_voxel_raster64.comp.sprv");
    visVoxelFine   = computeShader(opts.voxelStats ? "vis_voxel_fine_stats.comp.sprv" : "vis_voxel_fine64.comp.sprv");
    visVoxelFineBricks = computeShader(opts.voxelStats ? "vis_voxel_fine_bricks_stats.comp.sprv" : "vis_voxel_fine_bricks.comp.sprv");
    visVoxelLarge   = computeShader(opts.voxelStats ? "vis_voxel_large_stats.comp.sprv" : "vis_voxel_large.comp.sprv");
    visVoxelTiles   = computeShader(opts.voxelStats ? "vis_voxel_tiles_stats.comp.sprv" : "vis_voxel_tiles.comp.sprv");
    visVoxelSlices  = computeShader("vis_voxel_slices.comp.sprv");
    visPyramid      = computeShader("vis_pyramid.comp.sprv");
    visPyramidUpper = computeShader("vis_pyramid_upper.comp.sprv");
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
    if(opts.doMaterialMaps) {
      auto shRelFs = GothicShader::get(string_frm("vis_resolve_relief", modeTok, "_orm.frag.sprv"));
      auto relFs   = device.shader(shRelFs.data, shRelFs.len);
      visResolveTileRelief = device.pipeline(Triangles, st, tileVs, relFs);
      }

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
      if(opts.doMaterialMaps) {
        auto shRelHfs = GothicShader::get(string_frm("vis_resolve_relief", modeTok, "_orm_hist.frag.sprv"));
        auto relHfs   = device.shader(shRelHfs.data, shRelHfs.len);
        visResolveTileReliefHist = device.pipeline(Triangles, st, tileVs, relHfs);
        }
      }
  }
  }
