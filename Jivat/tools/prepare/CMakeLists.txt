add_library(jivat-content-prepare OBJECT prepare.cpp worldcook.cpp resourcecook.cpp resourcecooktest.cpp)
target_include_directories(jivat-content-prepare PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(jivat-content-prepare PRIVATE gothic-base-runtime gothic-cluster-lod meshoptimizer)
target_include_directories(jivat-content-prepare SYSTEM PRIVATE ../../../sdk/content/native/lib/rapidjson/include ../../../sdk/content/native/lib/miniz)
if(NOT MSVC)
  target_compile_options(jivat-content-prepare PRIVATE -Wall -Wconversion)
endif()

# World diagnostics also work in standalone builds. Packing and timing of
# physics meshes require the graphics implementation from the engine build.
if(TARGET Tempest)
  target_sources(jivat-content-prepare PRIVATE
    skincook.cpp ../../common/graphics/mesh/skinarchive.cpp ../../common/graphics/mesh/morphblock.cpp
    ../../common/graphics/mesh/skinrig.cpp ../../common/graphics/mesh/skeletonprofile.cpp
    ../../common/graphics/mesh/skinblock.cpp ../../common/graphics/mesh/gltfskin.cpp
    ../../common/graphics/mesh/cookedglb.cpp
    clipcook.cpp ../../common/graphics/mesh/cliparchive.cpp
    ../../common/graphics/mesh/submesh/packedmesh.cpp
    ../../common/graphics/mesh/submesh/packedmeshcache.cpp
    ../../common/graphics/mesh/texeldensity.cpp ../../common/game/compatibility/phoenix.cpp)
  target_compile_definitions(jivat-content-prepare PRIVATE CONTENT_CONVERT_PACKED_MESH=1)
  if(JIVAT_ENABLE_FRAME_PROFILE)
    target_sources(jivat-content-prepare PRIVATE ../../common/frameprofile.cpp)
    target_compile_definitions(jivat-content-prepare PRIVATE JIVAT_ENABLE_FRAME_PROFILE=1)
  endif()
endif()
