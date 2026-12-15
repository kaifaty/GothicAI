cmake_minimum_required(VERSION 3.12)
if(POLICY CMP0116)
  cmake_policy(SET CMP0116 NEW)
endif()

project(GothicShaders)

set(HEADER "${PROJECT_BINARY_DIR}/sprv/shader.h")
set(CPP    "${PROJECT_BINARY_DIR}/sprv/shader.cpp")

file(GLOB_RECURSE SOURCES
  "${CMAKE_SOURCE_DIR}/shader/*.vert"
  "${CMAKE_SOURCE_DIR}/shader/*.tesc"
  "${CMAKE_SOURCE_DIR}/shader/*.tese"
  "${CMAKE_SOURCE_DIR}/shader/*.geom"
  "${CMAKE_SOURCE_DIR}/shader/*.frag"
  "${CMAKE_SOURCE_DIR}/shader/*.glsl"
  "${CMAKE_SOURCE_DIR}/shader/*.task"
  "${CMAKE_SOURCE_DIR}/shader/*.mesh"
  "${CMAKE_SOURCE_DIR}/shader/*.comp")

file(GLOB_RECURSE GLSL_SOURCES
  "${CMAKE_SOURCE_DIR}/shader/*.glsl")

# GLSL to SPIRV compiler
find_program(GLSLANGVALIDATOR glslangValidator "/opt/homebrew/bin" NO_CMAKE_FIND_ROOT_PATH)
if(NOT GLSLANGVALIDATOR)
  message(FATAL_ERROR "glslangValidator required")
endif()

option(GOTHIC_SHADER_DEBUG "Embed full GLSL source debug info (-g) in SPIR-V shaders" OFF)

# Probe exact per-shader header dependency tracking (--depfile + CMake DEPFILE).
set(GOTHIC_SHADER_DEPFILE OFF)
if(CMAKE_GENERATOR MATCHES "Ninja" OR (CMAKE_GENERATOR MATCHES "Unix Makefiles" AND CMAKE_VERSION VERSION_GREATER_EQUAL "3.20"))
  execute_process(
    COMMAND "${GLSLANGVALIDATOR}" --help
    OUTPUT_VARIABLE _glslang_help
    ERROR_VARIABLE  _glslang_help_err
    OUTPUT_STRIP_TRAILING_WHITESPACE)
  if("${_glslang_help}${_glslang_help_err}" MATCHES "--depfile")
    set(GOTHIC_SHADER_DEPFILE ON)
  endif()
endif()

function(add_shader OUTPUT SOURCE)
  set(OUTPUT_FILE "${PROJECT_BINARY_DIR}/sprv/${OUTPUT}.sprv")
  set(SOURCE_FILE "${CMAKE_SOURCE_DIR}/shader/${SOURCE}")
  set(OPENGOTHIC_SHADERS      ${OPENGOTHIC_SHADERS}      ${SOURCE_FILE} PARENT_SCOPE)
  set(OPENGOTHIC_SHADERS_SPRV ${OPENGOTHIC_SHADERS_SPRV} ${OUTPUT_FILE} PARENT_SCOPE)

  list(LENGTH ARGV ARGC)
  if(ARGC GREATER 2)
    list(SUBLIST ARGV 2 -1 VARS)
  endif()

  if("${OUTPUT}" MATCHES "\.(mesh)")
    list(APPEND VARS "--target-env" "spirv1.4")
  endif()

  if("${OUTPUT}" MATCHES "\.(task)")
    list(APPEND VARS "--target-env" "spirv1.4")
  endif()

  if("${OUTPUT}" MATCHES "\.(16).")
    list(APPEND VARS "-DWORKGROUP_SIZE=16")
  endif()

  if("${OUTPUT}" MATCHES "\.(32).")
    list(APPEND VARS "-DWORKGROUP_SIZE=32")
  endif()

  if("${OUTPUT}" MATCHES "\.(64).")
    list(APPEND VARS "-DWORKGROUP_SIZE=64")
  endif()

  # Embed OpSource/OpLine debug info only in Debug builds or when explicitly requested.
  # Without -g glslangValidator still emits OpName and OpSourceExtension needed by Tempest.
  if(GOTHIC_SHADER_DEBUG OR CMAKE_BUILD_TYPE MATCHES "Debug")
    list(APPEND VARS "-g")
  endif()

  set(GLSL_CMD ${GLSLANGVALIDATOR})
  list(APPEND GLSL_CMD "-V")
  list(APPEND GLSL_CMD ${VARS})
  list(APPEND GLSL_CMD "--P")
  list(APPEND GLSL_CMD "#extension GL_GOOGLE_include_directive:enable")
  list(APPEND GLSL_CMD "-I${CMAKE_SOURCE_DIR}/shader")
  if(GOTHIC_SHADER_DEPFILE)
    set(DEP_FILE "${OUTPUT_FILE}.d")
    list(APPEND GLSL_CMD "--depfile" "${DEP_FILE}")
  endif()
  list(APPEND GLSL_CMD ${SOURCE_FILE})
  list(APPEND GLSL_CMD "-o")
  list(APPEND GLSL_CMD ${OUTPUT_FILE})

  if(GOTHIC_SHADER_DEPFILE)
    add_custom_command(
      OUTPUT     ${OUTPUT_FILE}
      DEPENDS    ${SOURCE_FILE}
      DEPFILE    ${DEP_FILE}
      COMMAND    ${CMAKE_COMMAND} -E make_directory "${PROJECT_BINARY_DIR}/sprv/"
      COMMAND    ${GLSL_CMD}
      VERBATIM
      )
  else()
    add_custom_command(
      OUTPUT     ${OUTPUT_FILE}
      DEPENDS    ${SOURCE_FILE} ${GLSL_SOURCES}
      COMMAND    ${CMAKE_COMMAND} -E make_directory "${PROJECT_BINARY_DIR}/sprv/"
      COMMAND    ${GLSL_CMD}
      VERBATIM
      )
  endif()
endfunction(add_shader)

# Ubershader flags:
#   MESH_TYPE  - type of mesh enum{landscape, object, skinned, morph, pfx}
#   SHADOW_MAP - output is shadowmap
#   FORWARD    - compute forward lighting
#   GBUFFER    - emit gbuffer
#   ATEST      - use alpha test
#   WATER      - water material
#   GHOST      - ghost material
#   EMISSIVE   - additive blend; with MULTIPLY - multiplicative, drawn before the fog pass

function(add_geom_shader OUTPUT)
  list(SUBLIST ARGV 1 -1 VARS)

  add_shader("${OUTPUT}_slot.vert"      materials/main.vert  -S vert ${VARS})
  add_shader("${OUTPUT}_slot.mesh"      materials/main.vert  -S mesh ${VARS})
  add_shader("${OUTPUT}_bindless.vert"  materials/main.vert  -S vert ${VARS} -DBINDLESS)
  add_shader("${OUTPUT}_bindless.mesh"  materials/main.vert  -S mesh ${VARS} -DBINDLESS)

  set(OPENGOTHIC_SHADERS      ${OPENGOTHIC_SHADERS}      PARENT_SCOPE)
  set(OPENGOTHIC_SHADERS_SPRV ${OPENGOTHIC_SHADERS_SPRV} PARENT_SCOPE)
endfunction(add_geom_shader)

function(add_frag_shader OUTPUT)
  list(SUBLIST ARGV 1 -1 VARS)

  set(FRAG_SOURCE "materials/main_translucent.frag")
  if("-DDEPTH_ONLY" IN_LIST VARS)
    set(FRAG_SOURCE "materials/main_depth.frag")
  elseif("-DGBUFFER" IN_LIST VARS)
    set(FRAG_SOURCE "materials/main_gbuffer.frag")
  elseif("-DWATER" IN_LIST VARS)
    set(FRAG_SOURCE "materials/main_water.frag")
  endif()

  add_shader("${OUTPUT}_slot.frag"         ${FRAG_SOURCE}  ${VARS})
  add_shader("${OUTPUT}_bindless.frag"     ${FRAG_SOURCE}  ${VARS} -DBINDLESS)

  set(OPENGOTHIC_SHADERS      ${OPENGOTHIC_SHADERS}      PARENT_SCOPE)
  set(OPENGOTHIC_SHADERS_SPRV ${OPENGOTHIC_SHADERS_SPRV} PARENT_SCOPE)
endfunction(add_frag_shader)

function(add_history_frag_shaders OUTPUT)
  list(SUBLIST ARGV 1 -1 VARS)

  add_frag_shader("${OUTPUT}_hist"              ${VARS} -DHISTORY_PAYLOAD -DHISTORY_OWNER)
  add_frag_shader("${OUTPUT}_hist_depth"        ${VARS} -DHISTORY_PAYLOAD -DHISTORY_DEPTH)
  add_frag_shader("${OUTPUT}_hist_depth_verify" ${VARS} -DHISTORY_PAYLOAD -DHISTORY_DEPTH -DHISTORY_OWNER)

  set(OPENGOTHIC_SHADERS      ${OPENGOTHIC_SHADERS}      PARENT_SCOPE)
  set(OPENGOTHIC_SHADERS_SPRV ${OPENGOTHIC_SHADERS_SPRV} PARENT_SCOPE)
endfunction(add_history_frag_shaders)

# cluster culling
add_shader(cluster_init.comp            materials/cluster_init.comp)
add_shader(cluster_patch.comp           materials/cluster_patch.comp)
add_shader(cluster_lod_cut.comp         materials/cluster_lod_cut.comp)
add_shader(cluster_page_upload.comp     materials/cluster_page_upload.comp)
add_shader(cluster_page_cull.comp       materials/cluster_page_cull.comp)
add_shader(cluster_page_cull_hiz.comp   materials/cluster_page_cull.comp -DHIZ)
add_shader(cluster_page_cull_hiz2.comp  materials/cluster_page_cull.comp -DHIZ -DVIS_HIZ_2PASS)
add_shader(cluster_page_cull_vsm.comp   materials/cluster_page_cull.comp -DVSM)
add_shader(cluster_bvh_traverse.comp      materials/cluster_bvh_traverse.comp)
add_shader(cluster_bvh_traverse_hiz.comp  materials/cluster_bvh_traverse.comp -DHIZ)
add_shader(cluster_bvh_traverse_vsm.comp  materials/cluster_bvh_traverse.comp -DVSM)
add_shader(cluster_bvh_eval.comp          materials/cluster_bvh_eval.comp)
add_shader(cluster_bvh_eval_hiz.comp      materials/cluster_bvh_eval.comp -DHIZ)
add_shader(cluster_bvh_eval_hiz2.comp     materials/cluster_bvh_eval.comp -DHIZ -DVIS_HIZ_2PASS)
add_shader(cluster_bvh_eval_vsm.comp      materials/cluster_bvh_eval.comp -DVSM)
add_shader(cluster_bvh_eval_vsm_emit.comp materials/cluster_bvh_eval.comp -DVSM -DVSM_EMIT)
add_shader(tree_pose.comp                 materials/tree_pose.comp)
# Visibility Buffer HW/SW raster + 2-pass Hi-Z + deferred material resolve (Nanite Phase 2.1-2.3)
add_shader(vis_clear.comp                materials/vis_clear.comp)
add_shader(vis_hw_raster.vert            materials/vis_hw_raster.vert -S vert)
add_shader(vis_hw_raster.mesh            materials/vis_hw_raster.vert -S mesh)
add_shader(vis_hw_raster_att.frag        materials/vis_hw_raster.frag)
add_shader(vis_hw_raster_att_mesh.frag   materials/vis_hw_raster.frag -DMESH_SHADER --target-env spirv1.4)
add_shader(vis_hw_raster64.frag          materials/vis_hw_raster.frag -DVISBUF_64 --target-env vulkan1.2)
add_shader(vis_hw_raster64_mesh.frag     materials/vis_hw_raster.frag -DVISBUF_64 -DMESH_SHADER --target-env vulkan1.2)
add_shader(vis_hw_raster_at.vert         materials/vis_hw_raster.vert -S vert -DATEST)
add_shader(vis_hw_raster_at.mesh         materials/vis_hw_raster.vert -S mesh -DATEST)
add_shader(vis_hw_raster_at_att.frag     materials/vis_hw_raster.frag -DATEST)
add_shader(vis_hw_raster_at_att_mesh.frag materials/vis_hw_raster.frag -DATEST -DMESH_SHADER --target-env spirv1.4)
add_shader(vis_hw_raster_at64.frag       materials/vis_hw_raster.frag -DATEST -DVISBUF_64 --target-env vulkan1.2)
add_shader(vis_hw_raster_at64_mesh.frag  materials/vis_hw_raster.frag -DATEST -DVISBUF_64 -DMESH_SHADER --target-env vulkan1.2)
add_shader(vis_sw_raster64.comp          materials/vis_sw_raster.comp -DVISBUF_64 --target-env vulkan1.2)
add_shader(vis_sw_raster32_depth.comp    materials/vis_sw_raster.comp -DVISBUF_32_DEPTH)
add_shader(vis_sw_raster32_id.comp       materials/vis_sw_raster.comp -DVISBUF_32_ID)
add_shader(vis_sw_raster_at64.comp       materials/vis_sw_raster.comp -DATEST -DVISBUF_64 --target-env vulkan1.2)
add_shader(vis_sw_raster_at32_depth.comp materials/vis_sw_raster.comp -DATEST -DVISBUF_32_DEPTH)
add_shader(vis_sw_raster_at32_id.comp    materials/vis_sw_raster.comp -DATEST -DVISBUF_32_ID)
# Nanite Voxels 4x4x4 Compute Rasterizer (.clod v5, Stage V2)
add_shader(vis_voxel_raster64.comp       materials/vis_voxel_raster.comp -DVISBUF_64 --target-env vulkan1.2)
add_shader(vis_voxel_raster32_depth.comp materials/vis_voxel_raster.comp -DVISBUF_32_DEPTH)
add_shader(vis_voxel_raster32_id.comp    materials/vis_voxel_raster.comp -DVISBUF_32_ID)
# Geometric Displacement micro-tessellation (Nanite Phase 3.2)
add_shader(vis_disp_split.comp           materials/vis_disp_split.comp)
add_shader(vis_disp_hw_raster.vert       materials/vis_disp_hw_raster.vert -S vert)
add_shader(vis_disp_hw_raster.mesh       materials/vis_disp_hw_raster.vert -S mesh)
add_shader(vis_disp_hw_raster_mp4.mesh   materials/vis_disp_hw_raster.vert -S mesh -DMULTIPATCH4)
add_shader(vis_disp_sw_raster64.comp     materials/vis_disp_sw_raster.comp -DVISBUF_64 --target-env vulkan1.2)
add_shader(vis_disp_sw_raster32_depth.comp materials/vis_disp_sw_raster.comp -DVISBUF_32_DEPTH)
add_shader(vis_disp_sw_raster32_id.comp  materials/vis_disp_sw_raster.comp -DVISBUF_32_ID)
add_shader(vis_hiz_retest.comp           materials/vis_hiz_retest.comp)
add_shader(vis_tile_classify64.comp      materials/vis_tile_classify.comp)
add_shader(vis_tile_classify32.comp      materials/vis_tile_classify.comp -DVISBUF_ATT)
add_shader(vis_tile_quad.vert            materials/vis_tile_quad.vert)
add_shader(vis_resolve.frag              materials/vis_resolve.frag)
add_shader(vis_resolve_orm.frag          materials/vis_resolve.frag -DMATERIAL_MAPS)
add_shader(vis_resolve_hist.frag         materials/vis_resolve.frag -DHISTORY_OWNER)
add_shader(vis_resolve_orm_hist.frag     materials/vis_resolve.frag -DMATERIAL_MAPS -DHISTORY_OWNER)
add_shader(vis_resolve_att.frag          materials/vis_resolve.frag -DVISBUF_ATT)
add_shader(vis_resolve_att_orm.frag      materials/vis_resolve.frag -DVISBUF_ATT -DMATERIAL_MAPS)
add_shader(vis_resolve_att_hist.frag     materials/vis_resolve.frag -DVISBUF_ATT -DHISTORY_OWNER)
add_shader(vis_resolve_att_orm_hist.frag materials/vis_resolve.frag -DVISBUF_ATT -DMATERIAL_MAPS -DHISTORY_OWNER)
add_shader(vis_resolve_light.frag              materials/vis_resolve.frag -DVIS_RESOLVE_LIGHT)
add_shader(vis_resolve_light_orm.frag          materials/vis_resolve.frag -DVIS_RESOLVE_LIGHT -DMATERIAL_MAPS)
add_shader(vis_resolve_light_hist.frag         materials/vis_resolve.frag -DVIS_RESOLVE_LIGHT -DHISTORY_OWNER)
add_shader(vis_resolve_light_orm_hist.frag     materials/vis_resolve.frag -DVIS_RESOLVE_LIGHT -DMATERIAL_MAPS -DHISTORY_OWNER)
add_shader(vis_resolve_light_att.frag          materials/vis_resolve.frag -DVIS_RESOLVE_LIGHT -DVISBUF_ATT)
add_shader(vis_resolve_light_att_orm.frag      materials/vis_resolve.frag -DVIS_RESOLVE_LIGHT -DVISBUF_ATT -DMATERIAL_MAPS)
add_shader(vis_resolve_light_att_hist.frag     materials/vis_resolve.frag -DVIS_RESOLVE_LIGHT -DVISBUF_ATT -DHISTORY_OWNER)
add_shader(vis_resolve_light_att_orm_hist.frag materials/vis_resolve.frag -DVIS_RESOLVE_LIGHT -DVISBUF_ATT -DMATERIAL_MAPS -DHISTORY_OWNER)
add_shader(vis_resolve_heavy.frag              materials/vis_resolve.frag -DVIS_RESOLVE_HEAVY)
add_shader(vis_resolve_heavy_orm.frag          materials/vis_resolve.frag -DVIS_RESOLVE_HEAVY -DMATERIAL_MAPS)
add_shader(vis_resolve_heavy_hist.frag         materials/vis_resolve.frag -DVIS_RESOLVE_HEAVY -DHISTORY_OWNER)
add_shader(vis_resolve_heavy_orm_hist.frag     materials/vis_resolve.frag -DVIS_RESOLVE_HEAVY -DMATERIAL_MAPS -DHISTORY_OWNER)
add_shader(vis_resolve_heavy_att.frag          materials/vis_resolve.frag -DVIS_RESOLVE_HEAVY -DVISBUF_ATT)
add_shader(vis_resolve_heavy_att_orm.frag      materials/vis_resolve.frag -DVIS_RESOLVE_HEAVY -DVISBUF_ATT -DMATERIAL_MAPS)
add_shader(vis_resolve_heavy_att_hist.frag     materials/vis_resolve.frag -DVIS_RESOLVE_HEAVY -DVISBUF_ATT -DHISTORY_OWNER)
add_shader(vis_resolve_heavy_att_orm_hist.frag materials/vis_resolve.frag -DVIS_RESOLVE_HEAVY -DVISBUF_ATT -DMATERIAL_MAPS -DHISTORY_OWNER)
add_shader(vis_resolve_foliage.frag              materials/vis_resolve.frag -DVIS_RESOLVE_FOLIAGE)
add_shader(vis_resolve_foliage_orm.frag          materials/vis_resolve.frag -DVIS_RESOLVE_FOLIAGE -DMATERIAL_MAPS)
add_shader(vis_resolve_foliage_hist.frag         materials/vis_resolve.frag -DVIS_RESOLVE_FOLIAGE -DHISTORY_OWNER)
add_shader(vis_resolve_foliage_orm_hist.frag     materials/vis_resolve.frag -DVIS_RESOLVE_FOLIAGE -DMATERIAL_MAPS -DHISTORY_OWNER)
add_shader(vis_resolve_foliage_att.frag          materials/vis_resolve.frag -DVIS_RESOLVE_FOLIAGE -DVISBUF_ATT)
add_shader(vis_resolve_foliage_att_orm.frag      materials/vis_resolve.frag -DVIS_RESOLVE_FOLIAGE -DVISBUF_ATT -DMATERIAL_MAPS)
add_shader(vis_resolve_foliage_att_hist.frag     materials/vis_resolve.frag -DVIS_RESOLVE_FOLIAGE -DVISBUF_ATT -DHISTORY_OWNER)
add_shader(vis_resolve_foliage_att_orm_hist.frag materials/vis_resolve.frag -DVIS_RESOLVE_FOLIAGE -DVISBUF_ATT -DMATERIAL_MAPS -DHISTORY_OWNER)
add_shader(vis_resolve_lnd.frag                materials/vis_resolve.frag -DVIS_RESOLVE_LANDSCAPE)
add_shader(vis_resolve_lnd_orm.frag            materials/vis_resolve.frag -DVIS_RESOLVE_LANDSCAPE -DMATERIAL_MAPS)
add_shader(vis_resolve_lnd_hist.frag           materials/vis_resolve.frag -DVIS_RESOLVE_LANDSCAPE -DHISTORY_OWNER)
add_shader(vis_resolve_lnd_orm_hist.frag       materials/vis_resolve.frag -DVIS_RESOLVE_LANDSCAPE -DMATERIAL_MAPS -DHISTORY_OWNER)
add_shader(vis_resolve_lnd_att.frag            materials/vis_resolve.frag -DVIS_RESOLVE_LANDSCAPE -DVISBUF_ATT)
add_shader(vis_resolve_lnd_att_orm.frag        materials/vis_resolve.frag -DVIS_RESOLVE_LANDSCAPE -DVISBUF_ATT -DMATERIAL_MAPS)
add_shader(vis_resolve_lnd_att_hist.frag       materials/vis_resolve.frag -DVIS_RESOLVE_LANDSCAPE -DVISBUF_ATT -DHISTORY_OWNER)
add_shader(vis_resolve_lnd_att_orm_hist.frag   materials/vis_resolve.frag -DVIS_RESOLVE_LANDSCAPE -DVISBUF_ATT -DMATERIAL_MAPS -DHISTORY_OWNER)
add_shader(vis_resolve_surface.frag              materials/vis_resolve.frag -DVIS_RESOLVE_SURFACE)
add_shader(vis_resolve_surface_orm.frag          materials/vis_resolve.frag -DVIS_RESOLVE_SURFACE -DMATERIAL_MAPS)
add_shader(vis_resolve_surface_hist.frag         materials/vis_resolve.frag -DVIS_RESOLVE_SURFACE -DHISTORY_OWNER)
add_shader(vis_resolve_surface_orm_hist.frag     materials/vis_resolve.frag -DVIS_RESOLVE_SURFACE -DMATERIAL_MAPS -DHISTORY_OWNER)
add_shader(vis_resolve_surface_att.frag          materials/vis_resolve.frag -DVIS_RESOLVE_SURFACE -DVISBUF_ATT)
add_shader(vis_resolve_surface_att_orm.frag      materials/vis_resolve.frag -DVIS_RESOLVE_SURFACE -DVISBUF_ATT -DMATERIAL_MAPS)
add_shader(vis_resolve_surface_att_hist.frag     materials/vis_resolve.frag -DVIS_RESOLVE_SURFACE -DVISBUF_ATT -DHISTORY_OWNER)
add_shader(vis_resolve_surface_att_orm_hist.frag materials/vis_resolve.frag -DVIS_RESOLVE_SURFACE -DVISBUF_ATT -DMATERIAL_MAPS -DHISTORY_OWNER)
add_shader(visibility_pass.comp         materials/visibility_pass.comp)
add_shader(visibility_pass_hiz.comp     materials/visibility_pass.comp -DMAIN_VIEW -DHIZ)
add_shader(visibility_pass_hiz_cr.comp  materials/visibility_pass.comp -DMAIN_VIEW -DHIZ -DLARGE)
add_shader(visibility_pass_ordered.comp        materials/visibility_pass.comp -DORDERED)
add_shader(visibility_pass_hiz_ordered.comp    materials/visibility_pass.comp -DMAIN_VIEW -DHIZ -DORDERED)
add_shader(visibility_pass_hiz_cr_ordered.comp materials/visibility_pass.comp -DMAIN_VIEW -DHIZ -DLARGE -DORDERED)
add_shader(visibility_pass_hiz_probe.comp         materials/visibility_pass.comp -DMAIN_VIEW -DHIZ -DHIZ_PROBE)
add_shader(visibility_pass_hiz_probe_ordered.comp materials/visibility_pass.comp -DMAIN_VIEW -DHIZ -DHIZ_PROBE -DORDERED)
add_shader(visibility_pass_history.comp materials/visibility_pass.comp -DMAIN_VIEW -DHIZ -DHIZ_HISTORY)
add_shader(visibility_pass_history_ordered.comp materials/visibility_pass.comp -DMAIN_VIEW -DHIZ -DHIZ_HISTORY -DORDERED)
add_shader(visibility_stats.comp           materials/visibility_stats.comp)
add_shader(tree_bough_cut_test.comp        materials/tree_bough_cut_test.comp)
add_shader(tree_level_band_test.comp       materials/tree_level_band_test.comp)
add_shader(two_sided_test.comp             materials/two_sided_test.comp)
add_shader(tree_bough_expand.comp          materials/tree_bough_expand.comp)
add_shader(tree_bough_hiz_diagnostic.comp  materials/tree_bough_hiz_diagnostic.comp)
add_shader(tree_bough_coverage_expand.comp materials/tree_bough_expand.comp -DTREE_COVERAGE)
add_shader(tree_bough_coverage_count.comp  materials/tree_bough_coverage_count.comp)
add_shader(tree_bough_coverage_verify.comp materials/tree_bough_coverage_verify.comp)
add_shader(tree_bough_buffer.comp          materials/tree_bough_buffer.comp)
add_shader(visibility_bough.comp                 materials/visibility_pass.comp -DMAIN_VIEW -DHIZ -DTREE_BOUGH_LOD)
add_shader(visibility_bough_ordered.comp         materials/visibility_pass.comp -DMAIN_VIEW -DHIZ -DTREE_BOUGH_LOD -DORDERED)
add_shader(visibility_bough_cr.comp              materials/visibility_pass.comp -DMAIN_VIEW -DHIZ -DTREE_BOUGH_LOD -DLARGE)
add_shader(visibility_bough_cr_ordered.comp      materials/visibility_pass.comp -DMAIN_VIEW -DHIZ -DTREE_BOUGH_LOD -DLARGE -DORDERED)
add_shader(visibility_bough_probe.comp           materials/visibility_pass.comp -DMAIN_VIEW -DHIZ -DTREE_BOUGH_LOD -DHIZ_PROBE)
add_shader(visibility_bough_probe_ordered.comp   materials/visibility_pass.comp -DMAIN_VIEW -DHIZ -DTREE_BOUGH_LOD -DHIZ_PROBE -DORDERED)
add_shader(visibility_bough_history.comp         materials/visibility_pass.comp -DMAIN_VIEW -DHIZ -DTREE_BOUGH_LOD -DHIZ_HISTORY)
add_shader(visibility_bough_history_ordered.comp materials/visibility_pass.comp -DMAIN_VIEW -DHIZ -DTREE_BOUGH_LOD -DHIZ_HISTORY -DORDERED)
add_shader(hiz_history_bough_classify.comp       hiz/hiz_history_classify.comp -DTREE_BOUGH_LOD)

add_shader(impostor.vert     materials/impostor.vert)
add_shader(impostor.frag     materials/impostor.frag)
add_shader(impostor_orm.frag materials/impostor.frag -DMATERIAL_MAPS)
add_shader(impostor_hist.frag     materials/impostor.frag -DHISTORY_OWNER)
add_shader(impostor_orm_hist.frag materials/impostor.frag -DMATERIAL_MAPS -DHISTORY_OWNER)
add_shader(impostor_joint.frag          materials/impostor.frag -DTREE_BOUGH_JOINT)
add_shader(impostor_joint_orm.frag      materials/impostor.frag -DTREE_BOUGH_JOINT -DMATERIAL_MAPS)
add_shader(impostor_joint_hist.frag     materials/impostor.frag -DTREE_BOUGH_JOINT -DHISTORY_OWNER)
add_shader(impostor_joint_orm_hist.frag materials/impostor.frag -DTREE_BOUGH_JOINT -DMATERIAL_MAPS -DHISTORY_OWNER)

# mesh & vertex
add_geom_shader(main_lnd       "-DMESH_TYPE=0" -DFLAT_NORMAL -DLANDSCAPE_GBUFFER)
add_geom_shader(main_lnd_f     "-DMESH_TYPE=0" -DFLAT_NORMAL -DFORWARD)
add_geom_shader(main_lnd_w     "-DMESH_TYPE=0" -DFLAT_NORMAL -DFORWARD -DWATER)
add_geom_shader(main_lnd_w_orm "-DMESH_TYPE=0" -DFLAT_NORMAL -DFORWARD -DWATER -DMATERIAL_MAPS)
add_geom_shader(main_lnd_wf    "-DMESH_TYPE=0" -DFLAT_NORMAL -DFORWARD -DWATERFALL)
add_geom_shader(main_lnd_wf_orm "-DMESH_TYPE=0" -DFLAT_NORMAL -DFORWARD -DWATERFALL -DMATERIAL_MAPS)
add_geom_shader(main_lnd_d     "-DMESH_TYPE=0" -DFLAT_NORMAL -DDEPTH_ONLY -DHIZ_OCCLUDER)
add_geom_shader(main_lnd_d_at  "-DMESH_TYPE=0" -DFLAT_NORMAL -DDEPTH_ONLY -DHIZ_OCCLUDER -DATEST)
add_geom_shader(main_lnd_v     "-DMESH_TYPE=0" -DFLAT_NORMAL -DDEPTH_ONLY -DVIRTUAL_SHADOW)
add_geom_shader(main_lnd_v_at  "-DMESH_TYPE=0" -DFLAT_NORMAL -DDEPTH_ONLY -DVIRTUAL_SHADOW -DATEST)

add_geom_shader(main_obj       "-DMESH_TYPE=1")
add_geom_shader(main_obj_f     "-DMESH_TYPE=1" -DFORWARD)
add_geom_shader(main_obj_wf    "-DMESH_TYPE=1" -DFORWARD -DWATERFALL)
add_geom_shader(main_obj_wf_orm "-DMESH_TYPE=1" -DFORWARD -DWATERFALL -DMATERIAL_MAPS)
add_geom_shader(main_obj_d     "-DMESH_TYPE=1" -DDEPTH_ONLY -DHIZ_OCCLUDER)
add_geom_shader(main_obj_d_at  "-DMESH_TYPE=1" -DDEPTH_ONLY -DHIZ_OCCLUDER -DATEST)
add_geom_shader(main_obj_v     "-DMESH_TYPE=1" -DDEPTH_ONLY -DVIRTUAL_SHADOW)
add_geom_shader(main_obj_v_at  "-DMESH_TYPE=1" -DDEPTH_ONLY -DVIRTUAL_SHADOW -DATEST)

add_geom_shader(main_ani       "-DMESH_TYPE=2")
add_geom_shader(main_ani_f     "-DMESH_TYPE=2" -DFORWARD)
add_geom_shader(main_ani_d     "-DMESH_TYPE=2" -DDEPTH_ONLY)
add_geom_shader(main_ani_d_at  "-DMESH_TYPE=2" -DDEPTH_ONLY -DATEST)
add_geom_shader(main_ani_v     "-DMESH_TYPE=2" -DDEPTH_ONLY -DVIRTUAL_SHADOW)
add_geom_shader(main_ani_v_at  "-DMESH_TYPE=2" -DDEPTH_ONLY -DVIRTUAL_SHADOW -DATEST)

add_geom_shader(main_mph       "-DMESH_TYPE=3")
add_geom_shader(main_mph_f     "-DMESH_TYPE=3" -DFORWARD)
add_geom_shader(main_mph_d     "-DMESH_TYPE=3" -DDEPTH_ONLY)
add_geom_shader(main_mph_d_at  "-DMESH_TYPE=3" -DDEPTH_ONLY -DATEST)
add_geom_shader(main_mph_v     "-DMESH_TYPE=3" -DDEPTH_ONLY -DVIRTUAL_SHADOW)
add_geom_shader(main_mph_v_at  "-DMESH_TYPE=3" -DDEPTH_ONLY -DVIRTUAL_SHADOW -DATEST)

# the G-buffer pass of objects: the previous vertex for motion vectors (graphics plan 1b). The same vertex work as
# main_obj/ani/mph, which the emissive, multiply and ghost passes keep using
add_geom_shader(main_obj_g     "-DMESH_TYPE=1" -DGBUFFER_MOTION)
add_geom_shader(main_ani_g     "-DMESH_TYPE=2" -DGBUFFER_MOTION)
add_geom_shader(main_mph_g     "-DMESH_TYPE=3" -DGBUFFER_MOTION)

# The legacy variants remain in use when there is no material table. Position
# varyings for the cotangent frame are needed only on the material-map path.
add_geom_shader(main_lnd_orm      "-DMESH_TYPE=0" -DFLAT_NORMAL -DMATERIAL_MAPS -DLANDSCAPE_GBUFFER)
add_geom_shader(main_obj_g_orm    "-DMESH_TYPE=1" -DMATERIAL_MAPS -DGBUFFER_MOTION)
add_geom_shader(main_bough_g      "-DMESH_TYPE=1" -DGBUFFER_MOTION -DTREE_BOUGH_CARDS)
add_geom_shader(main_bough_g_coverage      "-DMESH_TYPE=1" -DGBUFFER_MOTION -DTREE_BOUGH_CARDS -DTREE_COVERAGE)
add_geom_shader(main_bough_g_orm  "-DMESH_TYPE=1" -DGBUFFER_MOTION -DTREE_BOUGH_CARDS -DMATERIAL_MAPS)
add_geom_shader(main_bough_g_orm_coverage  "-DMESH_TYPE=1" -DGBUFFER_MOTION -DTREE_BOUGH_CARDS -DMATERIAL_MAPS -DTREE_COVERAGE)
add_geom_shader(main_ani_g_orm    "-DMESH_TYPE=2" -DMATERIAL_MAPS -DGBUFFER_MOTION)
add_geom_shader(main_mph_g_orm    "-DMESH_TYPE=3" -DMATERIAL_MAPS -DGBUFFER_MOTION)
add_geom_shader(main_lnd_d_at_orm "-DMESH_TYPE=0" -DFLAT_NORMAL -DDEPTH_ONLY -DHIZ_OCCLUDER -DATEST -DMATERIAL_MAPS)
add_geom_shader(main_obj_d_at_orm "-DMESH_TYPE=1" -DDEPTH_ONLY -DHIZ_OCCLUDER -DATEST -DMATERIAL_MAPS)
add_geom_shader(main_ani_d_at_orm "-DMESH_TYPE=2" -DDEPTH_ONLY -DATEST -DMATERIAL_MAPS)
add_geom_shader(main_mph_d_at_orm "-DMESH_TYPE=3" -DDEPTH_ONLY -DATEST -DMATERIAL_MAPS)

# tesselation
add_shader(main_lnd_f_slot.tesc         materials/main.tesc  "-DMESH_TYPE=0" -DWATER)
add_shader(main_lnd_f_slot.tese         materials/main.tese  "-DMESH_TYPE=0" -DWATER)
add_shader(main_lnd_f_bindless.tesc     materials/main.tesc  "-DMESH_TYPE=0" -DBINDLESS -DWATER)
add_shader(main_lnd_f_bindless.tese     materials/main.tese  "-DMESH_TYPE=0" -DBINDLESS -DWATER)
add_shader(main_lnd_f_orm_slot.tesc     materials/main.tesc  "-DMESH_TYPE=0" -DWATER -DMATERIAL_MAPS)
add_shader(main_lnd_f_orm_slot.tese     materials/main.tese  "-DMESH_TYPE=0" -DWATER -DMATERIAL_MAPS)
add_shader(main_lnd_f_orm_bindless.tesc materials/main.tesc  "-DMESH_TYPE=0" -DBINDLESS -DWATER -DMATERIAL_MAPS)
add_shader(main_lnd_f_orm_bindless.tese materials/main.tese  "-DMESH_TYPE=0" -DBINDLESS -DWATER -DMATERIAL_MAPS)

# materials landscape
add_frag_shader(main_lnd_g_s   -DFLAT_NORMAL -DGBUFFER -DSIMPLE_MAT)
add_frag_shader(main_lnd_g     -DFLAT_NORMAL -DGBUFFER)
add_frag_shader(main_lnd_g_at  -DFLAT_NORMAL -DGBUFFER -DATEST)
add_frag_shader(main_lnd_g_tx  -DFLAT_NORMAL -DGBUFFER)
add_frag_shader(main_lnd_f     -DFLAT_NORMAL -DFORWARD)
add_frag_shader(main_lnd_e     -DFLAT_NORMAL -DEMISSIVE)
add_frag_shader(main_lnd_m     -DFLAT_NORMAL -DEMISSIVE -DMULTIPLY)
add_frag_shader(main_lnd_x     -DFLAT_NORMAL -DGHOST)
add_frag_shader(main_lnd_w     -DFLAT_NORMAL -DWATER)
add_frag_shader(main_lnd_wf    -DFLAT_NORMAL -DWATERFALL)
add_frag_shader(main_lnd_d     -DFLAT_NORMAL -DDEPTH_ONLY)
add_frag_shader(main_lnd_d_at  -DFLAT_NORMAL -DDEPTH_ONLY -DATEST)
add_frag_shader(main_lnd_v     -DFLAT_NORMAL -DDEPTH_ONLY -DVIRTUAL_SHADOW)
add_frag_shader(main_lnd_v_at  -DFLAT_NORMAL -DDEPTH_ONLY -DVIRTUAL_SHADOW -DATEST)

# materials objects
add_frag_shader(main_obj_g     -DGBUFFER -DGBUFFER_MOTION)
add_frag_shader(main_obj_g_at  -DGBUFFER -DGBUFFER_MOTION -DATEST)
add_frag_shader(main_obj_f     -DFORWARD)
add_frag_shader(main_obj_e     -DEMISSIVE)
add_frag_shader(main_obj_m     -DEMISSIVE -DMULTIPLY)
add_frag_shader(main_obj_w     -DWATER)
add_frag_shader(main_obj_wf    -DWATERFALL)
add_frag_shader(main_obj_x     -DGHOST)
add_frag_shader(main_obj_d     -DDEPTH_ONLY)
add_frag_shader(main_obj_d_at  -DDEPTH_ONLY -DATEST)
add_frag_shader(main_obj_v     -DDEPTH_ONLY -DVIRTUAL_SHADOW)
add_frag_shader(main_obj_v_at  -DDEPTH_ONLY -DVIRTUAL_SHADOW -DATEST)

add_frag_shader(main_lnd_g_s_orm  -DFLAT_NORMAL -DGBUFFER -DSIMPLE_MAT -DMATERIAL_MAPS)
add_frag_shader(main_lnd_g_orm    -DFLAT_NORMAL -DGBUFFER -DMATERIAL_MAPS)
add_frag_shader(main_lnd_g_at_orm -DFLAT_NORMAL -DGBUFFER -DATEST -DMATERIAL_MAPS)
add_frag_shader(main_obj_g_orm    -DGBUFFER -DGBUFFER_MOTION -DMATERIAL_MAPS)
add_frag_shader(main_obj_g_at_orm -DGBUFFER -DGBUFFER_MOTION -DATEST -DMATERIAL_MAPS)
add_frag_shader(main_bough_g_at -DGBUFFER -DGBUFFER_MOTION -DATEST -DTREE_BOUGH_CARDS)
add_frag_shader(main_bough_g_at_orm -DGBUFFER -DGBUFFER_MOTION -DATEST -DTREE_BOUGH_CARDS -DMATERIAL_MAPS)
add_frag_shader(main_bough_g_at_hist -DGBUFFER -DGBUFFER_MOTION -DATEST -DTREE_BOUGH_CARDS -DHISTORY_OWNER)
add_frag_shader(main_bough_g_at_coverage -DGBUFFER -DGBUFFER_MOTION -DATEST -DTREE_BOUGH_CARDS -DHISTORY_OWNER -DTREE_COVERAGE)
add_frag_shader(main_bough_g_at_orm_hist -DGBUFFER -DGBUFFER_MOTION -DATEST -DTREE_BOUGH_CARDS -DHISTORY_OWNER -DMATERIAL_MAPS)
add_frag_shader(main_bough_g_at_orm_coverage -DGBUFFER -DGBUFFER_MOTION -DATEST -DTREE_BOUGH_CARDS -DHISTORY_OWNER -DMATERIAL_MAPS -DTREE_COVERAGE)
add_frag_shader(main_lnd_d_at_orm -DFLAT_NORMAL -DDEPTH_ONLY -DATEST -DMATERIAL_MAPS)
add_frag_shader(main_obj_d_at_orm -DDEPTH_ONLY -DATEST -DMATERIAL_MAPS)
add_frag_shader(main_lnd_w_orm    -DFLAT_NORMAL -DWATER -DMATERIAL_MAPS)
add_frag_shader(main_obj_w_orm    -DWATER -DMATERIAL_MAPS)
add_frag_shader(main_lnd_wf_orm   -DFLAT_NORMAL -DWATERFALL -DMATERIAL_MAPS)
add_frag_shader(main_obj_wf_orm   -DWATERFALL -DMATERIAL_MAPS)

# Both history phases use the same G-buffer geometry and sample the same fragment alpha.
add_geom_shader(main_lnd_hist     "-DMESH_TYPE=0" -DFLAT_NORMAL -DHISTORY_PAYLOAD)
add_geom_shader(main_obj_g_hist   "-DMESH_TYPE=1" -DGBUFFER_MOTION -DHISTORY_PAYLOAD)
add_geom_shader(main_ani_g_hist   "-DMESH_TYPE=2" -DGBUFFER_MOTION -DHISTORY_PAYLOAD)
add_geom_shader(main_mph_g_hist   "-DMESH_TYPE=3" -DGBUFFER_MOTION -DHISTORY_PAYLOAD)
add_geom_shader(main_lnd_orm_hist   "-DMESH_TYPE=0" -DFLAT_NORMAL -DMATERIAL_MAPS -DHISTORY_PAYLOAD)
add_geom_shader(main_obj_g_orm_hist "-DMESH_TYPE=1" -DGBUFFER_MOTION -DMATERIAL_MAPS -DHISTORY_PAYLOAD)
add_geom_shader(main_ani_g_orm_hist "-DMESH_TYPE=2" -DGBUFFER_MOTION -DMATERIAL_MAPS -DHISTORY_PAYLOAD)
add_geom_shader(main_mph_g_orm_hist "-DMESH_TYPE=3" -DGBUFFER_MOTION -DMATERIAL_MAPS -DHISTORY_PAYLOAD)

add_history_frag_shaders(main_lnd_g_s  -DFLAT_NORMAL -DGBUFFER -DSIMPLE_MAT)
add_history_frag_shaders(main_lnd_g    -DFLAT_NORMAL -DGBUFFER)
add_history_frag_shaders(main_lnd_g_at -DFLAT_NORMAL -DGBUFFER -DATEST)
add_history_frag_shaders(main_obj_g    -DGBUFFER -DGBUFFER_MOTION)
add_history_frag_shaders(main_obj_g_at -DGBUFFER -DGBUFFER_MOTION -DATEST)
add_history_frag_shaders(main_lnd_g_s_orm  -DFLAT_NORMAL -DGBUFFER -DSIMPLE_MAT -DMATERIAL_MAPS)
add_history_frag_shaders(main_lnd_g_orm    -DFLAT_NORMAL -DGBUFFER -DMATERIAL_MAPS)
add_history_frag_shaders(main_lnd_g_at_orm -DFLAT_NORMAL -DGBUFFER -DATEST -DMATERIAL_MAPS)
add_history_frag_shaders(main_obj_g_orm    -DGBUFFER -DGBUFFER_MOTION -DMATERIAL_MAPS)
add_history_frag_shaders(main_obj_g_at_orm -DGBUFFER -DGBUFFER_MOTION -DATEST -DMATERIAL_MAPS)

# The 3D side of the impostor joint uses the ordinary geometry with the dissolve mask.
add_geom_shader(main_joint_g          "-DMESH_TYPE=1" -DGBUFFER_MOTION -DTREE_BOUGH_JOINT)
add_geom_shader(main_joint_g_orm      "-DMESH_TYPE=1" -DGBUFFER_MOTION -DTREE_BOUGH_JOINT -DMATERIAL_MAPS)
add_geom_shader(main_joint_g_hist     "-DMESH_TYPE=1" -DGBUFFER_MOTION -DTREE_BOUGH_JOINT -DHISTORY_PAYLOAD)
add_geom_shader(main_joint_g_orm_hist "-DMESH_TYPE=1" -DGBUFFER_MOTION -DTREE_BOUGH_JOINT -DMATERIAL_MAPS -DHISTORY_PAYLOAD)

add_frag_shader(main_joint_g        -DGBUFFER -DGBUFFER_MOTION -DTREE_BOUGH_JOINT)
add_frag_shader(main_joint_g_at     -DGBUFFER -DGBUFFER_MOTION -DTREE_BOUGH_JOINT -DATEST)
add_frag_shader(main_joint_g_orm    -DGBUFFER -DGBUFFER_MOTION -DTREE_BOUGH_JOINT -DMATERIAL_MAPS)
add_frag_shader(main_joint_g_at_orm -DGBUFFER -DGBUFFER_MOTION -DTREE_BOUGH_JOINT -DATEST -DMATERIAL_MAPS)
add_history_frag_shaders(main_joint_g        -DGBUFFER -DGBUFFER_MOTION -DTREE_BOUGH_JOINT)
add_history_frag_shaders(main_joint_g_at     -DGBUFFER -DGBUFFER_MOTION -DTREE_BOUGH_JOINT -DATEST)
add_history_frag_shaders(main_joint_g_orm    -DGBUFFER -DGBUFFER_MOTION -DTREE_BOUGH_JOINT -DMATERIAL_MAPS)
add_history_frag_shaders(main_joint_g_at_orm -DGBUFFER -DGBUFFER_MOTION -DTREE_BOUGH_JOINT -DATEST -DMATERIAL_MAPS)
# The shadows of the same meshes: the level band's mask over the light (graphics/treelevelband.h).
add_geom_shader(main_joint_d        "-DMESH_TYPE=1" -DDEPTH_ONLY -DHIZ_OCCLUDER -DTREE_BOUGH_JOINT)
add_geom_shader(main_joint_d_at     "-DMESH_TYPE=1" -DDEPTH_ONLY -DHIZ_OCCLUDER -DATEST -DTREE_BOUGH_JOINT)
add_geom_shader(main_joint_d_at_orm "-DMESH_TYPE=1" -DDEPTH_ONLY -DHIZ_OCCLUDER -DATEST -DMATERIAL_MAPS -DTREE_BOUGH_JOINT)
add_geom_shader(main_joint_v        "-DMESH_TYPE=1" -DDEPTH_ONLY -DVIRTUAL_SHADOW -DTREE_BOUGH_JOINT)
add_geom_shader(main_joint_v_at     "-DMESH_TYPE=1" -DDEPTH_ONLY -DVIRTUAL_SHADOW -DATEST -DTREE_BOUGH_JOINT)
add_frag_shader(main_joint_d        -DDEPTH_ONLY -DTREE_BOUGH_JOINT)
add_frag_shader(main_joint_d_at     -DDEPTH_ONLY -DATEST -DTREE_BOUGH_JOINT)
add_frag_shader(main_joint_d_at_orm -DDEPTH_ONLY -DATEST -DMATERIAL_MAPS -DTREE_BOUGH_JOINT)
add_frag_shader(main_joint_v        -DDEPTH_ONLY -DVIRTUAL_SHADOW -DTREE_BOUGH_JOINT)
add_frag_shader(main_joint_v_at     -DDEPTH_ONLY -DVIRTUAL_SHADOW -DATEST -DTREE_BOUGH_JOINT)

# pfx geometry
add_shader(main_pfx.vert       materials/pfx.vert   "-DMESH_TYPE=4" -DVT_COLOR)
add_shader(main_pfx_f.vert     materials/pfx.vert   "-DMESH_TYPE=4" -DFORWARD    -DVT_COLOR)
add_shader(main_pfx_d.vert     materials/pfx.vert   "-DMESH_TYPE=4" -DDEPTH_ONLY -DVT_COLOR)
add_shader(main_pfx_d_at.vert  materials/pfx.vert   "-DMESH_TYPE=4" -DDEPTH_ONLY -DVT_COLOR -DATEST)
add_shader(main_pfx_v.vert     materials/pfx.vert   "-DMESH_TYPE=4" -DDEPTH_ONLY -DVIRTUAL_SHADOW -DVT_COLOR)
add_shader(main_pfx_v_at.vert  materials/pfx.vert   "-DMESH_TYPE=4" -DDEPTH_ONLY -DVIRTUAL_SHADOW -DVT_COLOR -DATEST)
# materials pfx
add_shader(main_pfx_g.frag     materials/main_gbuffer.frag     "-DMESH_TYPE=4" -DGBUFFER    -DVT_COLOR)
add_shader(main_pfx_g_at.frag  materials/main_gbuffer.frag     "-DMESH_TYPE=4" -DGBUFFER    -DVT_COLOR -DATEST)
add_shader(main_pfx_f.frag     materials/main_translucent.frag "-DMESH_TYPE=4" -DFORWARD    -DVT_COLOR)
add_shader(main_pfx_f_orm.frag materials/main_translucent.frag "-DMESH_TYPE=4" -DFORWARD    -DVT_COLOR -DMATERIAL_MAPS)
add_shader(main_pfx_f_at.frag  materials/main_translucent.frag "-DMESH_TYPE=4" -DFORWARD    -DVT_COLOR -DATEST)
add_shader(main_pfx_e.frag     materials/main_translucent.frag "-DMESH_TYPE=4" -DEMISSIVE   -DVT_COLOR)
add_shader(main_pfx_e_at.frag  materials/main_translucent.frag "-DMESH_TYPE=4" -DEMISSIVE   -DVT_COLOR -DATEST)
add_shader(main_pfx_m.frag     materials/main_translucent.frag "-DMESH_TYPE=4" -DEMISSIVE   -DVT_COLOR -DMULTIPLY)
add_shader(main_pfx_x.frag     materials/main_translucent.frag "-DMESH_TYPE=4" -DGHOST      -DVT_COLOR)
add_shader(main_pfx_x_at.frag  materials/main_translucent.frag "-DMESH_TYPE=4" -DGHOST      -DVT_COLOR -DATEST)
add_shader(main_pfx_d.frag     materials/main_depth.frag       "-DMESH_TYPE=4" -DDEPTH_ONLY -DVT_COLOR)
add_shader(main_pfx_d_at.frag  materials/main_depth.frag       "-DMESH_TYPE=4" -DDEPTH_ONLY -DVT_COLOR -DATEST)
add_shader(main_pfx_v.frag     materials/main_depth.frag       "-DMESH_TYPE=4" -DDEPTH_ONLY -DVIRTUAL_SHADOW -DVT_COLOR)
add_shader(main_pfx_v_at.frag  materials/main_depth.frag       "-DMESH_TYPE=4" -DDEPTH_ONLY -DVIRTUAL_SHADOW -DVT_COLOR -DATEST)

add_shader(main_pfx_orm.vert       materials/pfx.vert  "-DMESH_TYPE=4" -DVT_COLOR -DMATERIAL_MAPS)
add_shader(main_pfx_d_at_orm.vert  materials/pfx.vert  "-DMESH_TYPE=4" -DVT_COLOR -DDEPTH_ONLY -DATEST -DMATERIAL_MAPS)
add_shader(main_pfx_g_orm.frag     materials/main_gbuffer.frag "-DMESH_TYPE=4" -DVT_COLOR -DGBUFFER -DMATERIAL_MAPS)
add_shader(main_pfx_g_at_orm.frag  materials/main_gbuffer.frag "-DMESH_TYPE=4" -DVT_COLOR -DGBUFFER -DATEST -DMATERIAL_MAPS)
add_shader(main_pfx_g_hist.frag        materials/main_gbuffer.frag "-DMESH_TYPE=4" -DVT_COLOR -DGBUFFER -DHISTORY_OWNER)
add_shader(main_pfx_g_at_hist.frag     materials/main_gbuffer.frag "-DMESH_TYPE=4" -DVT_COLOR -DGBUFFER -DATEST -DHISTORY_OWNER)
add_shader(main_pfx_g_orm_hist.frag    materials/main_gbuffer.frag "-DMESH_TYPE=4" -DVT_COLOR -DGBUFFER -DMATERIAL_MAPS -DHISTORY_OWNER)
add_shader(main_pfx_g_at_orm_hist.frag materials/main_gbuffer.frag "-DMESH_TYPE=4" -DVT_COLOR -DGBUFFER -DATEST -DMATERIAL_MAPS -DHISTORY_OWNER)
add_shader(main_pfx_d_at_orm.frag  materials/main_depth.frag "-DMESH_TYPE=4" -DVT_COLOR -DDEPTH_ONLY -DATEST -DMATERIAL_MAPS)


add_shader(item.vert                 inventory/item.vert)
add_shader(item.frag                 inventory/item.frag)

add_shader(stash.frag                stash.frag)
add_shader(bink.frag                 bink/bink.frag)
add_shader(downscale.frag            downscale.frag)

add_shader(direct_light.frag         lighting/direct_light.frag)
add_shader(direct_light_sh.frag      lighting/direct_light.frag -DSHADOW_MAP)
add_shader(direct_light_rq.frag      lighting/direct_light.frag -DSHADOW_MAP -DRAY_QUERY -DRAY_QUERY_AT)
add_shader(direct_light_vsm.frag     lighting/direct_light.frag -DVIRTUAL_SHADOW)

add_shader(ambient_light.frag        lighting/ambient_light.frag)
add_shader(ambient_light_ssao.frag   lighting/ambient_light.frag -DSSAO)
add_shader(ambient_light_surf.frag   lighting/ambient_light.frag -DSSAO -DSURFEL_GI)

add_shader(light.vert                lighting/light.vert)
add_shader(light.frag                lighting/light.frag)
add_shader(light_rq.frag             lighting/light.frag -DRAY_QUERY)
add_shader(light_rq_at.frag          lighting/light.frag -DRAY_QUERY -DRAY_QUERY_AT)
add_shader(light_vsm.frag            lighting/light.frag -DVIRTUAL_SHADOW)
add_shader(light_vsm_hard.frag       lighting/light.frag -DVIRTUAL_SHADOW -DVSM_LAMP_HARD)
add_shader(light_vsm_stochastic.frag lighting/light.frag -DVIRTUAL_SHADOW -DVSM_LAMP_STOCHASTIC)
add_shader(light_vsm_probe.frag      lighting/light.frag -DVIRTUAL_SHADOW -DVSM_LAMP_PROBE)

add_shader(direct_light_orm.frag       lighting/direct_light.frag -DMATERIAL_MAPS)
add_shader(direct_light_sh_orm.frag    lighting/direct_light.frag -DSHADOW_MAP -DMATERIAL_MAPS)
add_shader(direct_light_rq_orm.frag    lighting/direct_light.frag -DSHADOW_MAP -DRAY_QUERY -DRAY_QUERY_AT -DMATERIAL_MAPS)
add_shader(direct_light_vsm_orm.frag   lighting/direct_light.frag -DVIRTUAL_SHADOW -DMATERIAL_MAPS)
add_shader(ambient_light_orm.frag      lighting/ambient_light.frag -DMATERIAL_MAPS)
add_shader(ambient_light_ssao_orm.frag lighting/ambient_light.frag -DSSAO -DMATERIAL_MAPS)
add_shader(ambient_light_surf_orm.frag lighting/ambient_light.frag -DSSAO -DSURFEL_GI -DMATERIAL_MAPS)
add_shader(light_orm.frag              lighting/light.frag -DMATERIAL_MAPS)
add_shader(light_rq_orm.frag           lighting/light.frag -DRAY_QUERY -DMATERIAL_MAPS)
add_shader(light_rq_at_orm.frag        lighting/light.frag -DRAY_QUERY -DRAY_QUERY_AT -DMATERIAL_MAPS)
add_shader(light_vsm_orm.frag            lighting/light.frag -DVIRTUAL_SHADOW -DMATERIAL_MAPS)
add_shader(light_vsm_hard_orm.frag       lighting/light.frag -DVIRTUAL_SHADOW -DVSM_LAMP_HARD -DMATERIAL_MAPS)
add_shader(light_vsm_stochastic_orm.frag lighting/light.frag -DVIRTUAL_SHADOW -DVSM_LAMP_STOCHASTIC -DMATERIAL_MAPS)
add_shader(light_vsm_probe_orm.frag      lighting/light.frag -DVIRTUAL_SHADOW -DVSM_LAMP_PROBE -DMATERIAL_MAPS)

# blood decals on the GBuffer (physics stage 8, step 4c)
add_shader(blood_decal.vert          blood/blood_decal.vert)
add_shader(blood_decal.frag          blood/blood_decal.frag)
add_shader(blood_decal_orm.frag      blood/blood_decal.frag -DMATERIAL_MAPS)

# projected PBR world decals (world detail plan step D5): DBuffer box pass + G-buffer composite
add_shader(world_decal.vert          decals/world_decal.vert)
add_shader(world_decal.frag          decals/world_decal.frag)
add_shader(world_decal_apply.frag    decals/world_decal_apply.frag)

# grass round the camera (reports/engine/2026-11-14-grass-system): blades into the G-buffer with material maps
# Plain opaque blades use GRASS_PLAIN (early_fragment_tests, no discard, no inEar varying); ears & procedural flora use grass_flora.
add_shader(grass.vert                grass/grass.vert -DGRASS_PLAIN)
add_shader(grass_cull.vert           grass/grass.vert -DGRASS_PLAIN -DGRASS_GPU_CULL)
add_shader(grass.frag                grass/grass.frag -DGRASS_PLAIN)
add_shader(grass_hist.frag           grass/grass.frag -DGRASS_PLAIN -DHISTORY_OWNER)
add_shader(grass_flora.vert          grass/grass.vert)
add_shader(grass_flora_cull.vert     grass/grass.vert -DGRASS_GPU_CULL)
add_shader(grass_flora.frag          grass/grass.frag)
add_shader(grass_flora_hist.frag     grass/grass.frag -DHISTORY_OWNER)
add_shader(grass_mesh.vert           grass/grass_mesh.vert)
add_shader(grass_mesh_cull.vert      grass/grass_mesh.vert -DGRASS_GPU_CULL)
add_shader(grass_mesh.frag           grass/grass_mesh.frag)
add_shader(grass_mesh_hist.frag      grass/grass_mesh.frag -DHISTORY_OWNER)
add_shader(grass_contact_mask.comp   grass/grass_contact_mask.comp)
add_shader(grass_bend.comp           grass/grass_bend.comp)
add_shader(grass_cull.comp           grass/grass_cull.comp)
add_shader(grass_cull_stats.comp     grass/grass_cull.comp -DGRASS_CULL_STATS)
add_shader(grass_cull_finish.comp    grass/grass_cull_finish.comp)

# next-gen GRM2 vertex-pulling hair strands (reports/render-features/2026-12-01-hair-next-gen)
add_shader(hair_strand.vert          hair/hair_strand.vert)
add_shader(hair_strand.frag          hair/hair_strand.frag)
add_shader(hair_strand_hist.frag     hair/hair_strand.frag -DHISTORY_OWNER)
add_shader(hair_oit.vert             hair/hair_strand.vert -DHAIR_OIT)
add_shader(hair_oit_depth.frag       hair/hair_oit_depth.frag)
add_shader(hair_oit.frag             hair/hair_oit.frag)
add_shader(hair_oit_vsm.frag         hair/hair_oit.frag -DVIRTUAL_SHADOW)
add_shader(hair_oit_resolve.frag     hair/hair_oit_resolve.frag)
add_shader(hair_shadow.vert          hair/hair_shadow.vert)
add_shader(hair_shadow.frag          hair/hair_shadow.frag)
add_shader(hair_sim.comp             hair/hair_sim.comp)

add_shader(irradiance.comp           lighting/irradiance.comp)
add_shader(sky_exposure.comp         lighting/sky_exposure.comp)
add_shader(eye_meter.comp            lighting/eye_meter.comp)

add_shader(tonemapping.frag          lighting/tonemapping.frag)
add_shader(motion_view.frag          antialiasing/motion_view.frag)
add_shader(reactive_view.frag        antialiasing/reactive_view.frag)
add_shader(bloom_down_karis.frag     bloom/bloom_down.frag -DKARIS)
add_shader(bloom_down.frag           bloom/bloom_down.frag)
add_shader(bloom_up.frag             bloom/bloom_up.frag)
add_shader(bloom_mix.frag            bloom/bloom_mix.frag)

# Dialogue Depth of Field (graphics plan item 3)
add_shader(dof_prefilter.frag        dof/dof_prefilter.frag)
add_shader(dof_dilate.frag           dof/dof_dilate.frag)
add_shader(dof_bokeh.frag            dof/dof_bokeh.frag)
add_shader(dof_fill.frag             dof/dof_fill.frag)
add_shader(dof_composite.frag        dof/dof_composite.frag)
# Camera + per-object reconstruction-filter Motion Blur (graphics plan stage 1)
add_shader(motion_blur_velocity.frag     motionblur/motion_blur_velocity.frag)
add_shader(motion_blur_tile_max.frag     motionblur/motion_blur_tile_max.frag)
add_shader(motion_blur_neighbor_max.frag motionblur/motion_blur_neighbor_max.frag)
add_shader(motion_blur_gather.frag       motionblur/motion_blur_gather.frag)
add_shader(sss_blur.frag             sss/sss_blur.frag)

# Rain wet surfaces, puddles & roof shelter occlusion (Stage 3)
add_shader(wet_surface.frag          lighting/wet_surface.frag)
add_shader(wet_surface_rt.frag       lighting/wet_surface.frag -DRAY_QUERY --target-env spirv1.4)
# Volumetric point lights in fog (Stage 2 / item 1)
add_shader(light_vol.frag            lighting/light_vol.frag)
add_shader(light_vol_vsm.frag        lighting/light_vol.frag -DVIRTUAL_SHADOW)
add_shader(light_vol_rt.frag         lighting/light_vol.frag -DRAY_QUERY --target-env spirv1.4)
add_shader(light_vol_apply.frag      lighting/light_vol_apply.frag)
add_shader(tonemapping_up.frag       lighting/tonemapping.frag -DUPSCALE)
# temporal upscale (graphics plan 1г): camera motion vectors, tonemapping with the bloom at the output resolution
add_shader(motion_camera.frag        upscale/motion_camera.frag)
add_shader(tonemapping_bloom.frag    lighting/tonemapping.frag -DBLOOM)
# our own temporal upscale (graphics plan 1г, OPENGOTHIC_UPSCALE=taau): the resolve at the output resolution and what
# it shares between the output pixels of one input texel, the dilated motion vectors and the colour box
add_shader(taau_resolve.frag         upscale/taau_resolve.frag)
add_shader(taau_resolve_h.frag       upscale/taau_resolve.frag -DFP16)
add_shader(taau_prepare.frag         upscale/taau_prepare.frag)
# the TAA frame at the internal resolution: the sharpening and the bloom in one pass with the tonemapping
add_shader(tonemapping_taa.frag      lighting/tonemapping.frag -DBLOOM -DRCAS)

add_shader(water_reflection.mesh              water/water_reflection.mesh)
add_shader(water_reflection_half.mesh         water/water_reflection.mesh -DHALF_RES)
add_shader(water_reflection.frag              water/water_reflection.frag)
add_shader(water_reflection_half.frag         water/water_reflection.frag -DHALF_RES)
add_shader(water_reflection_ssr.frag          water/water_reflection.frag -DSSR)
add_shader(water_reflection_ssr_half.frag     water/water_reflection.frag -DSSR -DHALF_RES)
add_shader(water_reflection_rt.frag           water/water_reflection.frag -DSSR -DRAY_QUERY -DRAY_QUERY_AT -DGI_PROBES)
add_shader(water_reflection_rt_half.frag      water/water_reflection.frag -DSSR -DRAY_QUERY -DRAY_QUERY_AT -DGI_PROBES -DHALF_RES)
add_shader(water_reflection_rt_nogi.frag      water/water_reflection.frag -DSSR -DRAY_QUERY -DRAY_QUERY_AT)
add_shader(water_reflection_rt_nogi_half.frag water/water_reflection.frag -DSSR -DRAY_QUERY -DRAY_QUERY_AT -DHALF_RES)
add_shader(water_reflection_taa.frag          water/water_reflection_taa.frag)
add_shader(water_reflection_down.frag         water/water_reflection_down.frag)
add_shader(water_reflection_apply.frag        water/water_reflection_apply.frag)

add_shader(surface_reflection.mesh              lighting/rt/surface_reflection.mesh)
add_shader(surface_reflection_half.mesh         lighting/rt/surface_reflection.mesh -DHALF_RES)
add_shader(surface_reflection_ssr.frag          lighting/rt/surface_reflection_trace.frag -DSSR)
add_shader(surface_reflection_ssr_half.frag     lighting/rt/surface_reflection_trace.frag -DSSR -DHALF_RES)
add_shader(surface_reflection_rt.frag           lighting/rt/surface_reflection_trace.frag -DRAY_QUERY -DRAY_QUERY_AT -DGI_PROBES)
add_shader(surface_reflection_rt_half.frag      lighting/rt/surface_reflection_trace.frag -DRAY_QUERY -DRAY_QUERY_AT -DGI_PROBES -DHALF_RES)
add_shader(surface_reflection_rt_nogi.frag      lighting/rt/surface_reflection_trace.frag -DRAY_QUERY -DRAY_QUERY_AT)
add_shader(surface_reflection_rt_nogi_half.frag lighting/rt/surface_reflection_trace.frag -DRAY_QUERY -DRAY_QUERY_AT -DHALF_RES)
add_shader(surface_reflection_taa.frag          lighting/rt/surface_reflection_taa.frag)
add_shader(surface_reflection_apply.frag        lighting/rt/surface_reflection_apply.frag)

add_shader(underwater_t.frag         water/underwater.frag "")
add_shader(underwater_s.frag         water/underwater.frag -DSCATTERING)
add_shader(waterfall_mist.vert       water/waterfall_mist.vert)
add_shader(waterfall_mist.frag       water/waterfall_mist.frag)
add_shader(waterfall_tex_gen.comp    water/waterfall_tex_gen.comp)
add_shader(waterfall_sim.comp        water/waterfall_sim.comp)
add_shader(waterfall_sim_rt.comp     water/waterfall_sim.comp -DRAY_QUERY --target-env spirv1.4)
add_shader(waterfall_particles.vert  water/waterfall_particles.vert)
add_shader(waterfall_particles.frag  water/waterfall_particles.frag)
add_shader(river_sim.comp            water/river_sim.comp)

# Based on Scalable and Production Ready Sky and Atmosphere
# https://sebh.github.io/publications/egsr2020.pdf
# https://www.shadertoy.com/view/slSXRW
add_shader(sky_transmittance.frag    sky/sky_transmittance.frag)
add_shader(sky_multi_scattering.frag sky/sky_multi_scattering.frag)
add_shader(sky_view_lut.frag         sky/sky_view_lut.frag)
add_shader(sky_view_clouds_lut.frag  sky/sky_view_clouds_lut.frag)

add_shader(clouds_lut.comp           sky/clouds_lut.comp)
add_shader(cloud_shape_gen.comp      sky/cloud_noise_gen.comp -DGEN_SHAPE)
add_shader(cloud_detail_gen.comp     sky/cloud_noise_gen.comp -DGEN_DETAIL)
add_shader(cloud_weather_gen.comp    sky/cloud_noise_gen.comp -DGEN_WEATHER)
add_shader(cloud_cirrus_gen.comp     sky/cloud_noise_gen.comp -DGEN_CIRRUS)
add_shader(cloud_march.frag          sky/cloud_march.frag)
add_shader(cloud_resolve.frag        sky/cloud_resolve.frag)
add_shader(fog_view_lut.comp         sky/fog_view_lut.comp -DSUN_SCATTERING -DMULTI_SCATTERING)
add_shader(fog_view_lut_sep.comp     sky/fog_view_lut.comp -DSUN_SCATTERING -DMULTI_SCATTERING -DSEPARABLE)

add_shader(sky.frag                  sky/sky.frag)
add_shader(sky_sep.frag              sky/sky.frag -DSEPARABLE)
add_shader(fog3d.comp                sky/fog.frag -S comp -DVOLUMETRIC)
add_shader(fog3d_empty.comp          sky/fog.frag -S comp -DVOLUMETRIC -DSHADOW_EMPTY)
add_shader(fog3d_hq.frag             sky/fog.frag -DVOLUMETRIC)
add_shader(fog3d_hq_sky.frag         sky/fog.frag -DVOLUMETRIC -DFOG_SKY_VIS)
add_shader(fog.frag                  sky/fog.frag)
#
add_shader(fog_epipolar_vsm.comp       epipolar/fog_epipolar.comp)
add_shader(fog_epipolar_occlusion.comp epipolar/fog_epipolar_occlusion.comp)


add_shader(sun.vert                  sky/sun.vert)
add_shader(sun.frag                  sky/sun.frag)

# copy/edit
add_shader(triangle.vert             triangle.vert)
add_shader(triangle_uv.vert          triangle.vert -DHAS_UV)
add_shader(copy.frag                 copy.frag)
add_shader(copy.comp                 copy.comp)
add_shader(copy_globals.comp         copy_globals.comp)
add_shader(copy_img.comp             copy_img.comp)
add_shader(patch.comp                patch.comp)
add_shader(patch_copy.comp           patch_copy.comp)

add_shader(ssao.comp                 ssao/ssao.comp)
add_shader(ssao_blur.comp            ssao/ssao_blur.comp)
add_shader(ssao_depth.comp           ssao/ssao_depth.comp)

# GPU-driven: HiZ
if(IOS)
  add_shader(hiz_mip.comp            hiz/hiz_mip.comp -DIOS)
else()
  add_shader(hiz_mip.comp            hiz/hiz_mip.comp)
endif()
add_shader(hiz_pot.comp              hiz/hiz_pot.comp)
add_shader(hiz_pot_vis64.comp        hiz/hiz_pot.comp -DVISBUF_64)
add_shader(hiz_pot_vis32.comp        hiz/hiz_pot.comp -DVISBUF_32)
add_shader(hiz_history_pot.comp      hiz/hiz_pot.comp -DHIZ_HISTORY)
add_shader(hiz_history_pot_vis64.comp hiz/hiz_pot.comp -DHIZ_HISTORY -DVISBUF_64)
add_shader(hiz_history_pot_vis32.comp hiz/hiz_pot.comp -DHIZ_HISTORY -DVISBUF_32)
add_shader(hiz_history_mip.comp      hiz/hiz_mip.comp -DHIZ_HISTORY)
add_shader(hiz_history_classify.comp hiz/hiz_history_classify.comp)
add_shader(hiz_history_compact.comp  hiz/hiz_history_compact.comp)
add_shader(hiz_history_sample.comp   hiz/hiz_history_sample.comp)
add_shader(hiz_history_verify.comp   hiz/hiz_history_verify.comp)
add_shader(hiz_min.comp              hiz/hiz_min.comp)
add_shader(hiz_min_mip.comp          hiz/hiz_min_mip.comp)

# RayQuery
add_shader(rt_dbg.frag               lighting/rt_dbg/rt_dbg.frag -DRAY_QUERY -DRAY_QUERY_AT)
add_shader(hash_dbg.frag             lighting/rt_dbg/hash_dbg.frag)

# Global illumination
add_shader(probe_dbg.vert            lighting/rt/probe_dbg.vert)
add_shader(probe_dbg.frag            lighting/rt/probe_dbg.frag)

add_shader(probe_hit_dbg.vert        lighting/rt/probe_hit_dbg.vert)
add_shader(probe_hit_dbg.frag        lighting/rt/probe_hit_dbg.frag)

add_shader(probe_init.comp           lighting/rt/probe_aux.comp        -DINIT)
add_shader(probe_clear.comp          lighting/rt/probe_aux.comp        -DCLEAR)
add_shader(probe_clear_votes.comp    lighting/rt/probe_aux.comp        -DCLEAR_VOTES)
add_shader(probe_hit_alloc.comp      lighting/rt/probe_aux.comp        -DHIT_ALLOC)
add_shader(probe_clear_hash.comp     lighting/rt/probe_aux.comp        -DCLEAR_HASH)
add_shader(probe_make_hash.comp      lighting/rt/probe_aux.comp        -DMAKE_HASH)
add_shader(probe_make_hash_ordered.comp lighting/rt/probe_aux.comp     -DMAKE_HASH -DORDERED)
add_shader(probe_prune.comp          lighting/rt/probe_aux.comp        -DPRUNE)
add_shader(probe_stats.comp          lighting/rt/probe_aux.comp        -DSTATS)
add_shader(probe_vote.comp           lighting/rt/probe_allocation.comp -DVOTE)
add_shader(probe_allocation.comp     lighting/rt/probe_allocation.comp -DALLOC)
add_shader(probe_trace.comp          lighting/rt/probe_trace.comp      -DRAY_QUERY -DRAY_QUERY_AT)
add_shader(fog_sky_vis.comp          lighting/rt/fog_sky_vis.comp      -DRAY_QUERY -DRAY_QUERY_AT)
add_shader(probe_relight.comp        lighting/rt/probe_lighting.comp -DRELIGHT)
add_shader(probe_relight_new.comp    lighting/rt/probe_lighting.comp -DRELIGHT_NEW)
add_shader(probe_order_requests.comp lighting/rt/probe_lighting.comp -DORDER_REQUESTS)
add_shader(probe_lighting.comp       lighting/rt/probe_lighting.comp)
add_shader(probe_lighting_orm.comp   lighting/rt/probe_lighting.comp -DMATERIAL_MAPS)
add_shader(probe_relight_ordered.comp      lighting/rt/probe_lighting.comp -DRELIGHT -DORDERED)
add_shader(probe_relight_new_ordered.comp  lighting/rt/probe_lighting.comp -DRELIGHT_NEW -DORDERED)
add_shader(probe_lighting_ordered.comp     lighting/rt/probe_lighting.comp -DORDERED)
add_shader(probe_lighting_ordered_orm.comp lighting/rt/probe_lighting.comp -DMATERIAL_MAPS -DORDERED)

add_shader(probe_ambient.vert        triangle.vert)
add_shader(probe_ambient.frag        lighting/rt/probe_ambient.frag --target-env vulkan1.1)
add_shader(probe_ambient_orm.frag     lighting/rt/probe_ambient.frag -DMATERIAL_MAPS --target-env vulkan1.1)
add_shader(probe_ambient_half.comp     lighting/rt/probe_ambient_half.comp --target-env vulkan1.1)
add_shader(probe_ambient_half_orm.comp lighting/rt/probe_ambient_half.comp -DMATERIAL_MAPS --target-env vulkan1.1)
add_shader(probe_ambient_apply.frag     lighting/rt/probe_ambient_apply.frag --target-env vulkan1.1)
add_shader(probe_ambient_apply_orm.frag lighting/rt/probe_ambient_apply.frag -DMATERIAL_MAPS --target-env vulkan1.1)

# Surfels
add_shader(surf_dbg.vert             lighting/surfels/surf_dbg.vert)
add_shader(surf_dbg.frag             lighting/surfels/surf_dbg.frag)

add_shader(surf_update.comp          lighting/surfels/surf_update.comp)
add_shader(surf_culling.comp         lighting/surfels/surf_culling.comp)
add_shader(surf_decimate.comp        lighting/surfels/surf_decimate.comp)
add_shader(surf_compact.comp         lighting/surfels/surf_compact.comp)

add_shader(surf_alloc.comp           lighting/surfels/surf_alloc.comp)
add_shader(surf_apply.comp           lighting/surfels/surf_apply.comp)
add_shader(surf_freelist.comp        lighting/surfels/surf_freelist.comp)

add_shader(surf_bin_clear.comp       lighting/surfels/surf_bin_clear.comp)
add_shader(surf_bin_alloc.comp       lighting/surfels/surf_bin_alloc.comp)
add_shader(surf_bin_pass.comp        lighting/surfels/surf_bin_pass.comp)
add_shader(surf_bin_sort.comp        lighting/surfels/surf_bin_sort.comp)

add_shader(surf_pathtrace.comp       lighting/surfels/surf_pathtrace.comp)
add_shader(surf_raycast.comp         lighting/surfels/surf_raycast.comp)
add_shader(surf_lighting.comp        lighting/surfels/surf_lighting.comp)

# Pathtracing
add_shader(pathtrace.frag        lighting/pt/pathtrace.frag -DRAY_QUERY -DRAY_QUERY_AT)

add_shader(lights_morton.comp    lighting/lightstree/lights_morton.comp)
add_shader(lights_morton_shared.comp lighting/lightstree/lights_morton.comp -DSHARED_SORT)
add_shader(lights_topology.comp  lighting/lightstree/lights_topology.comp)
add_shader(lights_tree.comp      lighting/lightstree/lights_tree.comp)
add_shader(lights_bvh.comp       lighting/lightstree/lights_bvh.comp)

add_shader(lightstree_dbg.frag   lighting/lightstree/lightstree_dbg.frag)

# CMAA2
add_shader(cmaa2_edges_color2x2_quality_0.comp     antialiasing/cmaa2/edge_color2x2.comp -DCMAA2_STATIC_QUALITY_PRESET=0)
add_shader(cmaa2_edges_color2x2_quality_1.comp     antialiasing/cmaa2/edge_color2x2.comp -DCMAA2_STATIC_QUALITY_PRESET=1)

add_shader(cmaa2_process_candidates.comp           antialiasing/cmaa2/process_candidates.comp)
add_shader(cmaa2_deferred_color_apply_2x2.vert     antialiasing/cmaa2/deferred_color_apply_2x2.vert)
add_shader(cmaa2_deferred_color_apply_2x2.frag     antialiasing/cmaa2/deferred_color_apply_2x2.frag)

# temporal AA by the camera (docs/graphics-plan.md, step 1a)
add_shader(taa_resolve.frag                        antialiasing/taa_resolve.frag)
add_shader(taa_resolve_h.frag                      antialiasing/taa_resolve.frag -DFP16)
add_shader(taa_sharpen.frag                        antialiasing/taa_sharpen.frag)

# virtual shadows
add_shader(vsm_dbg.frag              virtual_shadow/vsm_direct_light.frag -DDEBUG)
add_shader(vsm_mark_pages.comp       virtual_shadow/vsm_mark_pages.comp)
add_shader(vsm_clear.comp            virtual_shadow/vsm_clear.comp)
add_shader(vsm_clear_omni.comp       virtual_shadow/vsm_clear_omni.comp)
add_shader(vsm_trim_pages.comp       virtual_shadow/vsm_trim_pages.comp)
add_shader(vsm_clump_pages.comp      virtual_shadow/vsm_clump_pages.comp)
add_shader(vsm_list_pages.comp       virtual_shadow/vsm_list_pages.comp)
add_shader(vsm_sort_pages.comp       virtual_shadow/vsm_sort_pages.comp)
add_shader(vsm_alloc_pages.comp      virtual_shadow/vsm_alloc_pages.comp)
add_shader(vsm_alloc_pages2.comp     virtual_shadow/vsm_alloc_pages2.comp)
add_shader(vsm_merge_pages.comp      virtual_shadow/vsm_merge_pages.comp)
add_shader(vsm_pack_draws0.comp      virtual_shadow/vsm_pack_draws.comp   -DPASS0)
add_shader(vsm_pack_draws1.comp      virtual_shadow/vsm_pack_draws.comp   -DPASS1)
add_shader(vsm_cull_meshlets_stats.comp virtual_shadow/vsm_cull_meshlets.comp -DGEOMETRY_STATS)
add_shader(vsm_pack_draws0_stats.comp   virtual_shadow/vsm_pack_draws.comp -DPASS0 -DGEOMETRY_STATS)
add_shader(vsm_pack_draws1_stats.comp   virtual_shadow/vsm_pack_draws.comp -DPASS1 -DGEOMETRY_STATS)
add_shader(vsm_count_primitives.comp   virtual_shadow/vsm_count_primitives.comp)
add_shader(vsm_visibility_pass.comp  virtual_shadow/vsm_visibility_pass.comp -DVIRTUAL_SHADOW)
add_shader(vsm_cull_meshlets.comp    virtual_shadow/vsm_cull_meshlets.comp)
add_shader(vsm_cache_reset.comp      virtual_shadow/vsm_cache_reset.comp)
add_shader(vsm_cache_sync.comp       virtual_shadow/vsm_cache_sync.comp)
add_shader(vsm_omni_cache_sync.comp  virtual_shadow/vsm_omni_cache_sync.comp)
add_shader(vsm_page_prepare.comp     virtual_shadow/vsm_page_prepare.comp)
add_shader(vsm_cache_clear.vert      virtual_shadow/vsm_cache_clear.vert)
add_shader(vsm_cache_clear.frag      virtual_shadow/vsm_cache_clear.frag)
add_shader(vsm_cache_copy.vert       virtual_shadow/vsm_cache_copy.vert)
add_shader(vsm_cache_copy.frag       virtual_shadow/vsm_cache_copy.frag)
add_shader(vsm_disp_split.comp       virtual_shadow/vsm_disp_split.comp)
add_shader(vsm_disp_raster.vert      virtual_shadow/vsm_disp_raster.vert)
add_shader(vsm_disp_raster.mesh      virtual_shadow/vsm_disp_raster.vert -S mesh)
add_shader(vsm_disp_raster_mp4.mesh  virtual_shadow/vsm_disp_raster.vert -S mesh -DMULTIPATCH4)
add_shader(vsm_disp_raster.frag      virtual_shadow/vsm_disp_raster.frag)
add_shader(vsm_voxel_raster.vert     virtual_shadow/vsm_voxel_raster.vert)
add_shader(vsm_voxel_raster.mesh     virtual_shadow/vsm_voxel_raster.vert -S mesh)
add_shader(vsm_voxel_raster.frag     virtual_shadow/vsm_voxel_raster.frag)
# virtual shadows: omni lights
add_shader(vsm_cull_lights.comp      virtual_shadow/vsm_cull_lights.comp)
add_shader(vsm_mark_omni_pages.comp  virtual_shadow/vsm_mark_omni_pages.comp)
add_shader(vsm_postprocess_omni.comp virtual_shadow/vsm_postprocess_omni.comp)
# virtual shadows: fog
add_shader(vsm_fog_shadow.comp       virtual_shadow/vsm_fog_shadow.comp)
add_shader(vsm_fog_mark_pages.comp   virtual_shadow/vsm_fog_shadow.comp -DPAGES)

add_shader(vsm_rendering.comp        virtual_shadow/vsm_rendering.comp)

# GPU particle pool (docs/physics-fx-architecture.md, Stage 1)
add_shader(gpu_particles_init.comp     particles/gpu_particles_init.comp)
add_shader(gpu_particles_prepare.comp  particles/gpu_particles_prepare.comp)
add_shader(gpu_particles_emit.comp     particles/gpu_particles_emit.comp)
add_shader(gpu_particles_sim.comp      particles/gpu_particles_sim.comp)
add_shader(gpu_particles_finalize.comp particles/gpu_particles_finalize.comp)
add_shader(gpu_particles.vert          particles/gpu_particles.vert)
add_shader(gpu_particles.frag          particles/gpu_particles.frag)

# GPU XPBD cloth solver & renderer (docs/physics-fx-architecture.md, Stage 2)
add_shader(cloth_gpu_sim.comp          cloth/cloth_gpu_sim.comp)
add_shader(cloth_gpu.vert              cloth/cloth_gpu.vert)
add_shader(cloth_gpu.frag              cloth/cloth_gpu.frag)
add_shader(cloth_gpu_hist.frag         cloth/cloth_gpu.frag -DHISTORY_OWNER)
add_shader(cloth_gpu_orm.frag          cloth/cloth_gpu.frag -DMATERIAL_MAPS)
add_shader(cloth_gpu_orm_hist.frag     cloth/cloth_gpu.frag -DMATERIAL_MAPS -DHISTORY_OWNER)
add_shader(cloth_gpu_shadow.vert       cloth/cloth_gpu_shadow.vert)
add_shader(cloth_gpu_shadow.frag       cloth/cloth_gpu_shadow.frag)

add_custom_command(
  OUTPUT     ${HEADER} ${CPP}
  DEPENDS    ${OPENGOTHIC_SHADERS_SPRV} "${CMAKE_SOURCE_DIR}/shader/link_shaders.cmake"
  COMMAND    ${CMAKE_COMMAND} -E make_directory "${PROJECT_BINARY_DIR}/sprv/"
  COMMAND    ${CMAKE_COMMAND} -P "${CMAKE_SOURCE_DIR}/shader/link_shaders.cmake"
  WORKING_DIRECTORY "${PROJECT_BINARY_DIR}"
  )

add_custom_target(shader
  DEPENDS ${HEADER} ${CPP}
  SOURCES ${SOURCES} "${CMAKE_SOURCE_DIR}/shader/link_shaders.cmake")

add_library(${PROJECT_NAME} STATIC ${HEADER} ${CPP})
add_dependencies(${PROJECT_NAME} shader)

target_include_directories(${PROJECT_NAME} PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/sprv")
set_target_properties(
    ${PROJECT_NAME} PROPERTIES
    PUBLIC_HEADER ${HEADER}
    )
