cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
project(gothic_content_convert LANGUAGES C CXX)
if(MSVC)
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /utf-8")
  add_compile_definitions(_USE_MATH_DEFINES NOMINMAX) # M_PI and std::min, as OpenGothic/CMakeLists.txt does
endif()
set(CMAKE_CXX_STANDARD 20)
set(ZK_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ZK_ENABLE_ASAN OFF CACHE BOOL "" FORCE)
set(ZK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(ZK_ENABLE_DEPRECATION OFF CACHE BOOL "" FORCE)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64)$")
  set(BUILD_SQUISH_WITH_SSE2 OFF CACHE BOOL "" FORCE)
endif()
add_subdirectory(../../OpenGothic/lib/ZenKit zenkit EXCLUDE_FROM_ALL)
add_library(miniz STATIC ../../OpenGothic/lib/miniz/miniz.c)
set(DM_BUILD_STATIC ON CACHE INTERNAL "")
set(DM_ENABLE_ASAN OFF CACHE INTERNAL "")
add_subdirectory(../../OpenGothic/lib/dmusic dmusic EXCLUDE_FROM_ALL)
include(../../OpenGothic/cmake/BaseImport.cmake)
# runtime manifest reading, cooked chunks, world cloth and the MSVC flag (one list with the game)
include(../../OpenGothic/cmake/BaseRuntime.cmake)
include(../../OpenGothic/cmake/VideoImport.cmake)
add_subdirectory(../../OpenGothic/common/daedalus daedalus)
add_subdirectory(../../OpenGothic/ai_bridge/storygraph storygraph EXCLUDE_FROM_ALL)
endif()
add_executable(content-convert convert.cpp stressbase.cpp stressmeshes.cpp worldcook.cpp clusterlodcensus.cpp ../../OpenGothic/common/basestore.cpp
  treenanitecook.cpp ../../OpenGothic/tools/treenaniteasset.cpp
  ../../OpenGothic/tools/runtimebindingroots.cpp ../../OpenGothic/tools/nativebasecatalogimport.cpp
  ../../OpenGothic/common/game/definitions/nativebasecatalog.cpp
  ../../OpenGothic/common/world/voblayer.cpp ../../OpenGothic/common/world/movablevobs.cpp
  ../../OpenGothic/common/game/definitions/particlecontent.cpp)
if(WIN32)
  target_link_libraries(content-convert PRIVATE shell32)
endif()
if(MSVC)
  target_sources(content-convert PRIVATE ../../OpenGothic/cmake/utf8.manifest)
endif()
set_property(SOURCE treenanitecook.cpp APPEND PROPERTY COMPILE_DEFINITIONS squish=gothic_import_squish)
set_property(SOURCE treenanitecook.cpp APPEND PROPERTY COMPILE_OPTIONS
  "$<IF:$<CXX_COMPILER_ID:MSVC>,/fp:precise,-ffp-contract=off>")
get_filename_component(VOB_LAYER_MOVABLE_CSV "${CMAKE_CURRENT_SOURCE_DIR}/../../OpenGothic/data/movable-vobs.csv" ABSOLUTE)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${VOB_LAYER_MOVABLE_CSV}")
endif()
file(READ "${VOB_LAYER_MOVABLE_CSV}" MOVABLE_VOBS_CSV)
configure_file(../../OpenGothic/common/world/movablevobsdata.h.in vob-layer-generated/movablevobsdata.h @ONLY)
target_include_directories(content-convert PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/vob-layer-generated"
  "${CMAKE_BINARY_DIR}/baseimport-generated" "${RUNTIME_BINDING_GENERATED_DIR}")
target_include_directories(content-convert PRIVATE ../../OpenGothic/common ../../OpenGothic/tools)
# time-world packs static collision's two inputs with the game's PackedMesh PK_Physic. It needs Tempest's graphics
# library, so only the build with the game (OpenGothic/CMakeLists.txt) has it; the converter alone skips those rows.
if(TARGET Tempest)
  target_sources(content-convert PRIVATE ../../OpenGothic/common/graphics/mesh/submesh/packedmesh.cpp
    ../../OpenGothic/common/graphics/mesh/submesh/packedmeshcache.cpp
    ../../OpenGothic/common/graphics/mesh/texeldensity.cpp ../../OpenGothic/common/game/compatibility/phoenix.cpp)
  target_compile_definitions(content-convert PRIVATE CONTENT_CONVERT_PACKED_MESH=1)
  # A frame-profile build compiles Tempest with the recorder's hooks (OPENGOTHIC_ENABLE_FRAME_PROFILE); the game
  # links the recorder from OpenGothic, the converter needs its own copy of the standalone file.
  if(OPENGOTHIC_ENABLE_FRAME_PROFILE)
    target_sources(content-convert PRIVATE ../../OpenGothic/common/frameprofile.cpp)
    target_compile_definitions(content-convert PRIVATE OPENGOTHIC_ENABLE_FRAME_PROFILE=1)
  endif()
endif()
target_include_directories(content-convert SYSTEM PRIVATE ../../OpenGothic/lib/rapidjson/include ../../OpenGothic/lib/miniz)
if(NOT MSVC)
  target_compile_options(content-convert PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wconversion>)
endif()
# Offline particle checks (check-particles) use the game's particlecontent loader and VM adapter without writing base data.
target_sources(content-convert PRIVATE ../../OpenGothic/common/import/particlecontent_vm.cpp)
# Definitions import executes item constructors through the shared snapshot library.
target_link_libraries(content-convert PRIVATE gothic-base-import gothic-video-import gothic-daedalus gothic-offline-bindings)
target_link_libraries(content-convert PRIVATE gothic-cluster-lod meshoptimizer)

target_link_libraries(content-convert PRIVATE gothic-npc-snapshot StoryGraph)
set(native_definition_readers
  ../../OpenGothic/common/game/itemdefinitionruntime.cpp
  ../../OpenGothic/common/game/npcdefinitionruntime.cpp
  ../../OpenGothic/common/game/npchelperruntime.cpp
  ../../OpenGothic/common/game/routinedefinitionruntime.cpp
  ../../OpenGothic/common/import/npcdefinitionruntime_vm.cpp
  ../../OpenGothic/common/import/npchelperruntime_vm.cpp
  ../../OpenGothic/common/import/routinedefinitionruntime_vm.cpp)
target_sources(content-convert PRIVATE ${native_definition_readers}
  ../../OpenGothic/common/game/definitions/nativeworldplacement.cpp)
target_include_directories(content-convert PRIVATE "${NPC_SNAPSHOT_GENERATED_DIR}")
add_executable(gothic-npc-snapshot-contract EXCLUDE_FROM_ALL ../../OpenGothic/tests/npc_snapshot_contract.cpp
  ${native_definition_readers}
  ../../OpenGothic/tools/itemdefinitionimport.cpp
  ../../OpenGothic/common/game/definitions/nativebasecatalog.cpp
  ../../OpenGothic/common/game/placementdefinitionruntime.cpp
  ../../OpenGothic/common/world/objects/npcroutinetable.cpp
  ../../OpenGothic/common/world/waypoint.cpp)
target_include_directories(gothic-npc-snapshot-contract PRIVATE "${NPC_SNAPSHOT_GENERATED_DIR}")
target_include_directories(gothic-npc-snapshot-contract SYSTEM PRIVATE ../../OpenGothic/lib/rapidjson/include)
target_link_libraries(gothic-npc-snapshot-contract PRIVATE gothic-npc-snapshot)
if(NOT MSVC)
  target_compile_options(gothic-npc-snapshot PRIVATE -Wall -Wextra -Wconversion)
  target_compile_options(gothic-npc-snapshot-contract PRIVATE -Wall -Wextra -Wconversion)
endif()
