cmake_minimum_required(VERSION 3.20)

project(Jivat LANGUAGES C CXX)

# Whole-program link-time optimization. GCC -flto / Clang ThinLTO; off by default so
# untested platforms and fast Debug iteration are unaffected. The perf stand and the
# Linux release build enable it. OpenAL Soft is excluded (its SIMD mixer miscompiles
# under GCC LTO — heap corruption in MixHrtfBlend/Voice::mix at startup).
option(JIVAT_ENABLE_LTO "Link-time optimization for Release/RelWithDebInfo" OFF)
if(JIVAT_ENABLE_LTO)
  include(CheckIPOSupported)
  check_ipo_supported(RESULT JIVAT_IPO_SUPPORTED OUTPUT JIVAT_IPO_ERROR)
  if(JIVAT_IPO_SUPPORTED)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO ON)
  else()
    message(WARNING "LTO requested but not supported: ${JIVAT_IPO_ERROR}")
  endif()
endif()
# CMake's RelWithDebInfo asks MSVC for /Ob1: only functions marked inline are inlined, and the linker keeps the
# incremental thunks. Build with the code of Release and keep the debug information.
if(MSVC)
  foreach(lang C CXX)
    string(REPLACE "/Ob1" "/Ob2" CMAKE_${lang}_FLAGS_RELWITHDEBINFO "${CMAKE_${lang}_FLAGS_RELWITHDEBINFO}")
  endforeach()
  set(CMAKE_EXE_LINKER_FLAGS_RELWITHDEBINFO "/debug /INCREMENTAL:NO")
endif()
include(cmake/CompilerCache.cmake)
set(CMAKE_CXX_STANDARD 20)
set(BUILD_SHARED_LIBS OFF)

option(JIVAT_ENABLE_FRAME_PROFILE "Compile opt-in frame profiling diagnostics" OFF)
option(JIVAT_ENABLE_APP_CADENCE "Compile the normal-game death cadence benchmark" OFF)
if(JIVAT_LEGACY_DAEDALUS)
  message(FATAL_ERROR "The game no longer supports the Daedalus runtime. Clear JIVAT_LEGACY_DAEDALUS and use a prepared game base.")
endif()

set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/jivat)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/jivat)
set(CMAKE_DEBUG_POSTFIX "")
set(CMAKE_RELWITHDEBINFO_POSTFIX "")
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_SKIP_RPATH ON)

add_library(${PROJECT_NAME} STATIC)
if(JIVAT_ENABLE_FRAME_PROFILE)
  target_compile_definitions(${PROJECT_NAME} PUBLIC JIVAT_ENABLE_FRAME_PROFILE=1)
endif()
if(JIVAT_ENABLE_APP_CADENCE)
  target_compile_definitions(${PROJECT_NAME} PUBLIC JIVAT_ENABLE_APP_CADENCE=1)
endif()
add_executable(Gothic2Notr)
target_compile_definitions(${PROJECT_NAME} PRIVATE GOTHIC_NATIVE_V3=1)
target_compile_definitions(Gothic2Notr PRIVATE GOTHIC_NATIVE_V3=1)

get_filename_component(nativeCatalogHeader "${PROJECT_SOURCE_DIR}/../sdk/content/native/common/game/definitions/nativebasecatalog.h" ABSOLUTE)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${nativeCatalogHeader}")
file(STRINGS "${nativeCatalogHeader}" nativeCatalogVersion REGEX "^inline constexpr int catalogVersion = [1-9][0-9]*;")
if(NOT nativeCatalogVersion MATCHES "catalogVersion = ([1-9][0-9]*)")
  message(FATAL_ERROR "The native catalog version is missing")
endif()
set(nativeCatalogCurrent "${CMAKE_MATCH_1}")
file(STRINGS "${nativeCatalogHeader}" oldestCatalogVersion REGEX "^inline constexpr int oldestCatalogVersion = [1-9][0-9]*;")
if(NOT oldestCatalogVersion MATCHES "oldestCatalogVersion = ([1-9][0-9]*)")
  message(FATAL_ERROR "The oldest supported native catalog version is missing")
endif()
file(GENERATE OUTPUT "$<TARGET_FILE_DIR:Gothic2Notr>/native-catalog-version.txt" CONTENT "${nativeCatalogCurrent}\n${CMAKE_MATCH_1}\n")

if(MSVC)
  add_definitions(-D_USE_MATH_DEFINES)
  add_definitions(-D_CRT_SECURE_NO_WARNINGS)
  add_definitions(-D_CRT_NONSTDC_NO_DEPRECATE)
  add_definitions(-D_ITERATOR_DEBUG_LEVEL=0)
  # std::stable_sort of Jolt's 16-byte aligned contacts (physics/collisionworld.cpp) needs the conforming
  # aligned_storage; without this MSVC stops with C2338 instead of choosing a layout silently
  add_definitions(-D_ENABLE_EXTENDED_ALIGNED_STORAGE)
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /utf-8 /wd4800")
endif()

if(NOT MSVC)
  target_compile_options(${PROJECT_NAME} PRIVATE -Wall -Wconversion -Wno-strict-aliasing -Werror)
  if(CMAKE_COMPILER_IS_GNUCC AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL "8.0")
    target_compile_options(${PROJECT_NAME} PRIVATE -Wno-class-memaccess)
  endif()
  if(CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL "7.1" AND NOT APPLE AND NOT ${CMAKE_CXX_COMPILER_ID} MATCHES "Clang")
    target_compile_options(${PROJECT_NAME} PRIVATE -Wno-format-truncation)
  endif()
  if(UNIX)
    # -rdynamic is needed to allow obtaining meaningful backtraces
    target_link_options(${PROJECT_NAME} PRIVATE -rdynamic)
  endif()
  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU") # gcc
    # required by pthread_setname_np()
    add_definitions(-D_GNU_SOURCE)
  endif()
endif()

if(WIN32)
  add_definitions(-DNOMINMAX)
  if(MSVC)
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup" )
  elseif(${CMAKE_CXX_COMPILER_ID} MATCHES "Clang")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -mwindows -lpthread")
  else()
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -mwindows -lstdc++fs")
  endif()
elseif(APPLE)
  enable_language(OBJCXX)
endif()

if(APPLE)
  target_link_libraries(${PROJECT_NAME} "-framework AppKit")
  file(GLOB_RECURSE ObjCSOURCES "common/*.mm")
endif()

## Jivat

# sources
file(GLOB_RECURSE JIVAT_SOURCES "common/*.h" "common/*.cpp")
list(APPEND JIVAT_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/../sdk/content/native/common/game/definitions/nativebasecatalog.cpp")
foreach(source worldregionlayout worldchunksruntime worldchunkbinary worldchunkindex worldchunkcook worldchunkassemble
               worldchunkcookedsource worldchunkcatalogue worldfartilebundle worldfartilebuild
               physics/worldcloth physics/worldclothbundle physics/worldcollisionmesh physics/worldcollisionbundle
               physics/worldcollisionbuild worldentitiesauthored dmusic/dxmusicsource)
  list(REMOVE_ITEM JIVAT_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/common/${source}.cpp")
endforeach()
list(REMOVE_ITEM JIVAT_SOURCES
  "${CMAKE_CURRENT_SOURCE_DIR}/common/physics/worldcollisionpages.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/graphics/mesh/clusterlod.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/graphics/mesh/clusterpages.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/graphics/mesh/clustervoxels.cpp")
list(REMOVE_ITEM JIVAT_SOURCES
  "${CMAKE_CURRENT_SOURCE_DIR}/common/game/definitions/baseprogram.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/game/placementdefinitionruntime.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/import/npcdefinitionruntime_vm.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/import/npchelperruntime_vm.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/import/particlecontent_vm.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/import/routinedefinitionruntime_vm.cpp")
list(REMOVE_ITEM JIVAT_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/common/meshclusterlod.cpp")
if(NOT JIVAT_ENABLE_FRAME_PROFILE)
  list(REMOVE_ITEM JIVAT_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/common/frameprofile.cpp")
endif()
if(NOT JIVAT_ENABLE_APP_CADENCE)
  list(REMOVE_ITEM JIVAT_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/common/appcadence.cpp")
endif()
# The runner and the game use the same independent simulation library.
list(FILTER JIVAT_SOURCES EXCLUDE REGEX "/common/society/")
add_subdirectory(common/society)

# The society world export is read by the bench command `society export` (engine library) and by the
# runner's --society-export; compile it once into the library.
list(APPEND JIVAT_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/game/societyexport.cpp")
target_sources(${PROJECT_NAME} PRIVATE ${JIVAT_SOURCES} ${ObjCSOURCES})
# The rivers of a whole world take seconds of several cores: let their loops become vector ones.
if(NOT MSVC)
  set_source_files_properties(common/graphics/riverstate.cpp PROPERTIES COMPILE_OPTIONS "-O3;-fno-math-errno;-fno-trapping-math")
endif()

# Ship the stock game's regional identities with the executable for existing terrain pairs.
set(regional_npcs "${CMAKE_CURRENT_SOURCE_DIR}/data/base_gothic/regional-npcs.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${regional_npcs}")
file(READ "${regional_npcs}" REGIONAL_NPCS)
set(regional_routes "${CMAKE_CURRENT_SOURCE_DIR}/data/base_gothic/regional-routes.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${regional_routes}")
file(READ "${regional_routes}" REGIONAL_ROUTES)
configure_file(common/game/regionalnpcs.h.in generated/regionalnpcs.h @ONLY)

# The movable-vob allowlist is data, embedded so installed builds do not depend
# on their working directory. Editing the CSV also triggers reconfiguration.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/data/movable-vobs.csv")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/data/movable-vobs.csv" MOVABLE_VOBS_CSV)
configure_file(common/world/movablevobsdata.h.in generated/movablevobsdata.h @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/data/destructible-vobs.csv")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/data/destructible-vobs.csv" DESTRUCTIBLE_VOBS_CSV)
configure_file(common/physics/fracturedata.h.in generated/fracturedata.h @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/data/cloth-vobs.csv")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/data/cloth-vobs.csv" CLOTH_VOBS_DATA)
configure_file(common/graphics/clothdata.h.in generated/clothdata.h @ONLY)
target_include_directories(${PROJECT_NAME} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")

# Gothic's bitmap fonts have empty Unicode slots. Embed the open atlas with the executable so
# a game launched from a save directory or an installed binary can render the missing glyphs.
set(engine_font_dir "${CMAKE_CURRENT_SOURCE_DIR}/../assets/engine-core/fonts")
foreach(extension json png)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${engine_font_dir}/engine_font.${extension}")
  file(READ "${engine_font_dir}/engine_font.${extension}" bytes HEX)
  string(REGEX REPLACE "(..)" "0x\\1,\n" "font_${extension}" "${bytes}")
endforeach()
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/enginefontdata.h" CONTENT
  "constexpr unsigned char engineFontJson[] = {@font_json@};\nconstexpr unsigned char engineFontPng[] = {@font_png@};\n" @ONLY)

# The census builder digest is generated at build time, without reconfiguring
# after an implementation edit. Only placedcensuscache.cpp includes the header.
include(cmake/PlacedCensusBuilder.cmake)
set(PLACED_CENSUS_BUILDER_DEPENDS ${PLACED_CENSUS_BUILDER_INPUTS})
list(TRANSFORM PLACED_CENSUS_BUILDER_DEPENDS PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
set(PLACED_CENSUS_BUILDER_HEADER "${CMAKE_CURRENT_BINARY_DIR}/generated/placedcensusbuilder.h")
add_custom_command(OUTPUT "${PLACED_CENSUS_BUILDER_HEADER}"
  COMMAND "${CMAKE_COMMAND}" "-DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}" "-DOUTPUT=${PLACED_CENSUS_BUILDER_HEADER}"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/PlacedCensusBuilder.cmake"
  DEPENDS ${PLACED_CENSUS_BUILDER_DEPENDS}
  VERBATIM)
target_sources(${PROJECT_NAME} PRIVATE "${PLACED_CENSUS_BUILDER_HEADER}")

# shaders
add_subdirectory(shader)
target_link_libraries(${PROJECT_NAME} GothicShaders)

option(JIVAT_ENABLE_NETWORK "Build the multiplayer transport and its contract" OFF)
if(JIVAT_ENABLE_NETWORK)
  add_subdirectory(network)
endif()

include_directories("common")

## submodule dependencies

# edd-dbg
if(WIN32)
  add_subdirectory(lib/edd-dbg)
  include_directories(lib/edd-dbg/include)
  target_link_libraries(${PROJECT_NAME} edd_dbg)
endif()

if(WIN32)
  # ws2_32: the hand motion receiver's socket (common/input/handmotion.cpp)
  target_link_libraries(${PROJECT_NAME} shlwapi DbgHelp ws2_32)
elseif(UNIX)
  target_link_libraries(${PROJECT_NAME} -lpthread -ldl)
endif()

option(JIVAT_BUILD_TOOLS "Build offline content tools and enable import contracts" OFF)
if(JIVAT_BUILD_TOOLS)
  set(BASE_READER_ONLY OFF)
  set(BUILD_SQUISH_WITH_SSE2 OFF CACHE INTERNAL "")
  set(ZK_ENABLE_ASAN OFF CACHE INTERNAL "")
  set(ZK_ENABLE_DEPRECATION OFF CACHE INTERNAL "")
  set(ZK_BUILD_TESTS OFF CACHE INTERNAL "")
  set(ZK_ENABLE_INSTALL OFF CACHE INTERNAL "")
  add_subdirectory(../converters/zengin/vendor/ZenKit zenkit EXCLUDE_FROM_ALL)
  set(DM_BUILD_STATIC ON CACHE INTERNAL "")
  set(DM_ENABLE_ASAN OFF CACHE INTERNAL "")
  add_subdirectory(../sdk/content/native/lib/dmusic dmusic EXCLUDE_FROM_ALL)
else()
  set(BASE_READER_ONLY ON)
endif()

# Rapidjson
include_directories(../sdk/content/native/lib/rapidjson/include)
target_include_directories(${PROJECT_NAME} SYSTEM PRIVATE ../sdk/content/native/lib/rapidjson/include)

# Tempest
if(WIN32 AND NOT JIVAT_ENABLE_FRAME_PROFILE)
  set(TEMPEST_BUILD_SHARED ON  CACHE INTERNAL "")
else()
  set(TEMPEST_BUILD_SHARED OFF CACHE INTERNAL "")
endif()
add_subdirectory(lib/Tempest/Engine)
if(JIVAT_ENABLE_FRAME_PROFILE)
  target_compile_definitions(Tempest PRIVATE JIVAT_ENABLE_FRAME_PROFILE=1)
  target_include_directories(Tempest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/common)
endif()
include_directories(lib/Tempest/Engine/include)
target_link_libraries(${PROJECT_NAME} Tempest)
if(TEMPEST_BUILD_AUDIO)
  target_compile_definitions(${PROJECT_NAME} PRIVATE TEMPEST_BUILD_AUDIO)
endif()
target_include_directories(${PROJECT_NAME} SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/lib/Tempest/Engine/thirdparty/minivorbis")
if(WIN32)
  target_link_libraries(${PROJECT_NAME} minivorbis)
endif()

# zip
include_directories(../sdk/content/native/lib/miniz)
add_definitions(-DMINIZ_NO_STDIO)
add_library(miniz STATIC EXCLUDE_FROM_ALL "../sdk/content/native/lib/miniz/miniz.h" "../sdk/content/native/lib/miniz/miniz.c")
target_link_libraries(${PROJECT_NAME} miniz)
include(cmake/BaseImport.cmake)
# Runtime manifest reading, cooked chunks, world cloth and the MSVC flag: one list for every build with the base.
include(cmake/BaseRuntime.cmake)
include(cmake/VideoImport.cmake)
# The wind fade's distance intervals and the entries of still objects against the full computation, without a game,
# base or GPU.
add_executable(gothic-fade-interval-test EXCLUDE_FROM_ALL tests/fade_interval_test.cpp)
target_include_directories(gothic-fade-interval-test PRIVATE common)
target_link_libraries(gothic-fade-interval-test PRIVATE Tempest)
if(NOT MSVC)
  target_compile_options(gothic-fade-interval-test PRIVATE -Wall -Wconversion -Werror -ffp-contract=off)
endif()
# Analytical distance intervals for VisualObjects::preFrameUpdateLevels against full StaticMesh::pickLevel /
# MeshLevels::pickShadow / canopyUsesVertexNormal / TreeBough::impostorJointWeight / TreeLevelBand; CPU only.
add_executable(gothic-meshlevel-interval-test EXCLUDE_FROM_ALL tests/meshlevel_interval_test.cpp)
target_include_directories(gothic-meshlevel-interval-test PRIVATE common)
target_link_libraries(gothic-meshlevel-interval-test PRIVATE Jivat)
if(NOT MSVC)
  target_compile_options(gothic-meshlevel-interval-test PRIVATE -Wall -Wconversion -Werror -ffp-contract=off)
endif()
# Compile the builder with a replaceable simplifier call in the CPU test only.
add_executable(gothic-cluster-lod-test EXCLUDE_FROM_ALL
  tests/cluster_lod_test.cpp
  common/graphics/mesh/clusterlod.cpp
  common/graphics/mesh/clusterpages.cpp
  common/graphics/mesh/clustervoxels.cpp)
target_include_directories(gothic-cluster-lod-test PRIVATE common)
target_link_libraries(gothic-cluster-lod-test PRIVATE meshoptimizer)
target_compile_definitions(gothic-cluster-lod-test PRIVATE
  meshopt_simplifyWithAbsoluteAttributes=clusterLodTestSimplifyWithAbsoluteAttributes)
if(NOT MSVC)
  target_compile_options(gothic-cluster-lod-test PRIVATE -Wall -Wconversion -Werror -ffp-contract=off)
endif()
add_executable(gothic-cluster-voxels-test EXCLUDE_FROM_ALL
  tests/cluster_voxels_test.cpp)
target_include_directories(gothic-cluster-voxels-test PRIVATE common)
target_link_libraries(gothic-cluster-voxels-test PRIVATE gothic-cluster-lod gothic-base-runtime)
if(NOT MSVC)
  target_compile_options(gothic-cluster-voxels-test PRIVATE -Wall -Wconversion -Werror -ffp-contract=off)
endif()
target_link_libraries(${PROJECT_NAME} gothic-base-runtime gothic-video-runtime)
if(JIVAT_BUILD_TOOLS)
  add_subdirectory(../scripts/convert content-convert EXCLUDE_FROM_ALL)
endif()
target_link_libraries(${PROJECT_NAME} zlibstatic)
target_include_directories(${PROJECT_NAME} PRIVATE
  lib/Tempest/Engine/thirdparty/zlib ${CMAKE_BINARY_DIR}/lib/Tempest/thirdparty/zlib)

# Recast/Detour are used only by the opt-in body-runner navmesh commands.
add_subdirectory(lib/recastnavigation)
target_link_libraries(${PROJECT_NAME} Recast Detour)

# Jolt Physics: single precision, static library, portable instruction sets by default.
# x86-64-v3 adds AVX2, F16C, LZCNT and TZCNT (never FMA) for hosts that have them, such as the
# headless body runner on the Ryzen: there Jolt's SSE2 fallbacks (half floats, popcount, shuffles)
# cost ~2 ms of a 25 ms tick, mostly in foot IK rays. CROSS_PLATFORM_DETERMINISTIC keeps the
# results identical across both sets.
set(JIVAT_JOLT_X86 "portable" CACHE STRING "Jolt x86 instruction sets: portable or x86-64-v3")
set_property(CACHE JIVAT_JOLT_X86 PROPERTY STRINGS portable x86-64-v3)
if(JIVAT_JOLT_X86 STREQUAL "x86-64-v3")
  set(JOLT_X86_ENABLED SSE4_1 SSE4_2 AVX AVX2 LZCNT TZCNT F16C)
elseif(JIVAT_JOLT_X86 STREQUAL "portable")
  set(JOLT_X86_ENABLED "")
else()
  message(FATAL_ERROR "JIVAT_JOLT_X86 must be portable or x86-64-v3")
endif()
set(JPH_BUILD_SHARED_LIBS                OFF CACHE INTERNAL "")
set(DOUBLE_PRECISION                     OFF CACHE INTERNAL "")
set(CROSS_PLATFORM_DETERMINISTIC          ON CACHE INTERNAL "")
set(OVERRIDE_CXX_FLAGS                    OFF CACHE INTERNAL "")
set(INTERPROCEDURAL_OPTIMIZATION          OFF CACHE INTERNAL "")
set(USE_STATIC_MSVC_RUNTIME_LIBRARY       OFF CACHE INTERNAL "")
set(ENABLE_ALL_WARNINGS                   OFF CACHE INTERNAL "")
set(ENABLE_INSTALL                       OFF CACHE INTERNAL "")
set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE   OFF CACHE INTERNAL "")
set(DEBUG_RENDERER_IN_DISTRIBUTION        OFF CACHE INTERNAL "")
set(PROFILER_IN_DEBUG_AND_RELEASE         OFF CACHE INTERNAL "")
set(PROFILER_IN_DISTRIBUTION              OFF CACHE INTERNAL "")
set(ENABLE_OBJECT_STREAM                 OFF CACHE INTERNAL "")
set(JPH_USE_DX12                         OFF CACHE INTERNAL "")
set(JPH_USE_VK                           OFF CACHE INTERNAL "")
set(JPH_USE_MTL                          OFF CACHE INTERNAL "")
set(JPH_USE_CPU_COMPUTE                  OFF CACHE INTERNAL "")
foreach(JOLT_X86_FEATURE SSE4_1 SSE4_2 AVX AVX2 AVX512 LZCNT TZCNT F16C FMADD)
  if(JOLT_X86_FEATURE IN_LIST JOLT_X86_ENABLED)
    set(USE_${JOLT_X86_FEATURE} ON CACHE INTERNAL "")
  else()
    set(USE_${JOLT_X86_FEATURE} OFF CACHE INTERNAL "")
  endif()
endforeach()
add_subdirectory(lib/JoltPhysics/Build)

# Jolt's inline headers inherit the same floating point behavior as its library.
# Treat the upstream headers as system headers under the engine's -Werror policy.
get_target_property(JOLT_INCLUDE_DIRECTORIES Jolt INTERFACE_INCLUDE_DIRECTORIES)
set_property(TARGET Jolt PROPERTY INTERFACE_SYSTEM_INCLUDE_DIRECTORIES
  "${JOLT_INCLUDE_DIRECTORIES}")
if(XCODE AND JIVAT_JOLT_X86 STREQUAL "portable")
  # Upstream adds SSE4.2 for Xcode unconditionally; retain the portable x86 baseline.
  set_property(TARGET Jolt PROPERTY XCODE_ATTRIBUTE_OTHER_CPLUSPLUSFLAGS[arch=x86_64]
    "$(inherited) -msse2")
endif()
if(MSVC)
  target_compile_options(Jolt PUBLIC /fp:precise)
else()
  target_compile_options(Jolt PUBLIC -ffp-contract=off)
endif()
target_link_libraries(${PROJECT_NAME} Jolt)

# script for launching in binary directory
if(WIN32)
    add_custom_command(
        TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy
        ${CMAKE_SOURCE_DIR}/scripts/Gothic2Notr.bat
        ${CMAKE_CURRENT_BINARY_DIR}/jivat/Gothic2Notr.bat)
endif()

# in debug mode, enable sanitizers
if(${CMAKE_BUILD_TYPE} MATCHES "Debug")
  add_compile_options(-fsanitize=address)
  add_compile_options(-fsanitize=leak)
  add_link_options   (-fsanitize=address)
  add_link_options   (-fsanitize=leak)
endif()

# the game
target_sources(Gothic2Notr PRIVATE game/main.cpp)
if(WIN32)
  target_sources(Gothic2Notr PRIVATE icon.rc)
  target_link_libraries(Gothic2Notr PRIVATE shell32)
endif()
if(MSVC)
  target_sources(Gothic2Notr PRIVATE cmake/utf8.manifest)
endif()
target_link_libraries(Gothic2Notr PRIVATE Jivat)

# The authored game runs StoryGraph even when the networking bridge is disabled.
set(STORYGRAPH_TOOL OFF CACHE BOOL "" FORCE)
add_subdirectory(ai_bridge/storygraph)
target_link_libraries(${PROJECT_NAME} StoryGraphRuntime)

# external AI control bridge (fork-specific, see ai_bridge/)
add_subdirectory(ai_bridge)
target_link_libraries(Gothic2Notr PRIVATE AiBridge)

# Bench clock contract: refused simulation attempts must not advance the accepted 30 Hz grid,
# explicit frame queue, fixed dt or slow remainder. Uses the real TestBench/SimulationStep code.
add_executable(gothic-combat-clock-test EXCLUDE_FROM_ALL tests/combat_clock_test.cpp)
target_link_libraries(gothic-combat-clock-test PRIVATE Jivat AiBridge)
if(NOT MSVC)
  target_compile_options(gothic-combat-clock-test PRIVATE -Wall -Wconversion -Werror)
endif()

# The society world export (game/societyexport.cpp, in the library for the bench command `society export`
# and the runner's --society-export) names the engine's commit: refreshed on every build, the header is
# rewritten only when the commit changes ("unknown" in a copy without .git).
add_custom_target(gothic-engine-commit
  COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}
          -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/engine-commit/enginecommit.h
          -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EngineCommit.cmake
  BYPRODUCTS ${CMAKE_CURRENT_BINARY_DIR}/engine-commit/enginecommit.h)
add_dependencies(${PROJECT_NAME} gothic-engine-commit)
target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/engine-commit)

# Nanite Voxels GPU VisBuffer + VSM-Voxel + RT Proxy-BLAS contract (Metal / Vulkan, cross-platform, no Gothic base).
add_executable(gothic-vis-voxel-gpu-test EXCLUDE_FROM_ALL tests/vis_voxel_gpu_test.cpp)
target_link_libraries(gothic-vis-voxel-gpu-test PRIVATE Jivat)
target_include_directories(gothic-vis-voxel-gpu-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
if(NOT MSVC)
  target_compile_options(gothic-vis-voxel-gpu-test PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-vis-voxel-gpu
  COMMAND $<TARGET_FILE:gothic-vis-voxel-gpu-test>
  COMMAND $<TARGET_FILE:gothic-vis-voxel-gpu-test> --check-switch voxels-off
  COMMAND $<TARGET_FILE:gothic-vis-voxel-gpu-test> --check-switch sw-off
  DEPENDS gothic-vis-voxel-gpu-test USES_TERMINAL)

# The shallow water solver over synthetic basins (Metal / Vulkan, no Gothic base).
if(UNIX)
  add_executable(gothic-water-solver-gpu-test EXCLUDE_FROM_ALL tests/water_solver_gpu_test.cpp)
  target_link_libraries(gothic-water-solver-gpu-test PRIVATE Jivat)
  target_include_directories(gothic-water-solver-gpu-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  target_compile_options(gothic-water-solver-gpu-test PRIVATE -Wall -Wconversion -Werror)
  add_custom_target(check-water-solver-gpu
    COMMAND $<TARGET_FILE:gothic-water-solver-gpu-test>
    DEPENDS gothic-water-solver-gpu-test USES_TERMINAL)
endif()

# Uses the shared engine/CPU simulation without constructing a window or graphics/audio device.
if(UNIX)
  add_executable(gothic-body-runner game/bodyrunner.cpp)
  target_compile_definitions(gothic-body-runner PRIVATE GOTHIC_NATIVE_V3=1)
  target_link_libraries(gothic-body-runner PRIVATE Jivat AiBridge)
  # Pure production resolver/command gates: no assets, simulation or rendering device.
  add_executable(gothic-body-resolver-test tests/body_resolver_test.cpp)
  target_link_libraries(gothic-body-resolver-test PRIVATE Jivat AiBridge)
  # Real NPC/world fixture for growing and shrinking the live observation subscription.
  add_executable(gothic-body-watch-test tests/body_watch_test.cpp)
  target_link_libraries(gothic-body-watch-test PRIVATE Jivat AiBridge)
  target_include_directories(gothic-body-watch-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  target_compile_options(gothic-body-watch-test PRIVATE -Wall -Wconversion -Werror)
  # The worker pool (utils/workers): JIVAT_WORKERS_GRAIN, short arrays on the caller, the serial mode; a process
  # per grain. No engine or game data.
  add_executable(gothic-workers-test EXCLUDE_FROM_ALL tests/workers_test.cpp common/utils/workers.cpp)
  target_include_directories(gothic-workers-test PRIVATE common)
  target_link_libraries(gothic-workers-test PRIVATE Tempest)
  set_source_files_properties(tests/workers_test.cpp PROPERTIES COMPILE_OPTIONS "-Wall;-Wconversion;-Werror")
  # The loops after the animation pass (world/animationtail) against the full loops they replace; stand-in items.
  add_executable(gothic-anim-tail-test EXCLUDE_FROM_ALL tests/anim_tail_test.cpp common/world/animationtail.cpp)
  target_include_directories(gothic-anim-tail-test PRIVATE common)
  target_compile_options(gothic-anim-tail-test PRIVATE -Wall -Wconversion -Werror)
  # IndexedDeadlineHeap + WorldScheduler parity & 100k/1M scale benchmark; no game data.
  add_executable(gothic-scheduler-contract EXCLUDE_FROM_ALL tests/scheduler_contract.cpp common/world/simscheduler.cpp)
  target_include_directories(gothic-scheduler-contract PRIVATE common)
  target_compile_options(gothic-scheduler-contract PRIVATE -Wall -Wconversion -Werror)
  # SimEventBus + sparse StatusEffectSystem contract & 100k-NPC scale test; no game data.
  add_executable(gothic-mechanics-contract EXCLUDE_FROM_ALL tests/mechanics_contract.cpp)
  target_link_libraries(gothic-mechanics-contract PRIVATE Jivat AiBridge)
  target_compile_options(gothic-mechanics-contract PRIVATE -Wall -Wconversion -Werror)
  # The journeys of a resident district between its regions: refused and changed orders, over a save too. No game files.
  add_executable(gothic-district-travel-contract EXCLUDE_FROM_ALL tests/district_travel_contract.cpp)
  target_link_libraries(gothic-district-travel-contract PRIVATE Jivat AiBridge)
  target_compile_options(gothic-district-travel-contract PRIVATE -Wall -Wconversion -Werror)
  # Lazy ring-buffer AiQueue contract; no game data.
  add_executable(gothic-aiqueue-contract EXCLUDE_FROM_ALL tests/aiqueue_contract.cpp)
  target_link_libraries(gothic-aiqueue-contract PRIVATE Jivat AiBridge)
  target_compile_options(gothic-aiqueue-contract PRIVATE -Wall -Wconversion -Werror)
  # Contiguous bone-slab Pose footprint, copy/move, lazy RagdollState & archive contract; no game data.
  add_executable(gothic-pose-contract EXCLUDE_FROM_ALL tests/pose_contract.cpp)
  target_link_libraries(gothic-pose-contract PRIVATE Jivat AiBridge)
  target_compile_options(gothic-pose-contract PRIVATE -Wall -Wconversion -Werror)
  # Shared immutable Reach::Rig on Skeleton: footprint, sharing, concurrency, lifetime & v1/v2 parity; no game data.
  add_executable(gothic-reach-rig-contract EXCLUDE_FROM_ALL tests/reach_rig_contract.cpp)
  target_link_libraries(gothic-reach-rig-contract PRIVATE Jivat AiBridge)
  target_compile_options(gothic-reach-rig-contract PRIVATE -Wall -Wconversion -Werror)
  # Shared immutable FootIk::Rig on Skeleton: footprint, zero-alloc warm bind/copy, concurrency, mask/capture/apply parity & paired latency; no game data.
  add_executable(gothic-footik-rig-contract EXCLUDE_FROM_ALL tests/footik_rig_contract.cpp)
  target_link_libraries(gothic-footik-rig-contract PRIVATE Jivat AiBridge)
  target_compile_options(gothic-footik-rig-contract PRIVATE -Wall -Wconversion -Werror)
  # Shared immutable AimWalk::Rig on Skeleton: footprint, zero-alloc warm bind/copy, concurrency, subtree/stop/FootIk parity & paired latency; no game data.
  add_executable(gothic-aimwalk-rig-contract EXCLUDE_FROM_ALL tests/aimwalk_rig_contract.cpp)
  target_link_libraries(gothic-aimwalk-rig-contract PRIVATE Jivat AiBridge)
  target_compile_options(gothic-aimwalk-rig-contract PRIVATE -Wall -Wconversion -Werror)
  # Flat Society::PlaceIndex parity fuzz & farm-chair stress benchmark; no game data.
  add_executable(gothic-placeindex-contract EXCLUDE_FROM_ALL tests/placeindex_contract.cpp)
  target_link_libraries(gothic-placeindex-contract PRIVATE society-core)
  target_compile_options(gothic-placeindex-contract PRIVATE -Wall -Wconversion -Werror)
  if(JIVAT_ENABLE_FRAME_PROFILE)
    # Standalone recorder capacity and late-callback checks; no engine or game data.
    add_executable(gothic-frame-profile-test EXCLUDE_FROM_ALL tests/frame_profile_test.cpp common/frameprofile.cpp)
    target_include_directories(gothic-frame-profile-test PRIVATE common)
    target_compile_definitions(gothic-frame-profile-test PRIVATE JIVAT_ENABLE_FRAME_PROFILE=1)
    target_compile_options(gothic-frame-profile-test PRIVATE -Wall -Wconversion -Werror)
  endif()
  # Real Resources/material loading with temporary DDS files; no game assets or window.
  add_custom_command(OUTPUT projected_height_spv.h
    COMMAND "${GLSLANGVALIDATOR}" -V "-I${PROJECT_SOURCE_DIR}/shader" --vn projectedHeightSpv
            -o projected_height_spv.h "${PROJECT_SOURCE_DIR}/tests/projected_height.comp"
    DEPENDS tests/projected_height.comp shader/common.glsl shader/scene.glsl shader/materials/vis_displacement.glsl
    VERBATIM)
  add_executable(gothic-material-texture-test EXCLUDE_FROM_ALL tests/material_texture_test.cpp projected_height_spv.h)
  target_include_directories(gothic-material-texture-test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
  target_link_libraries(gothic-material-texture-test PRIVATE Jivat AiBridge)
  target_include_directories(gothic-material-texture-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  target_compile_options(gothic-material-texture-test PRIVATE -Wall -Wconversion -Werror)
  # Skinned normals that follow the bones (graphics/mesh/submesh/packedmesh): rest frames fitted from a synthetic skin.
  add_executable(gothic-skin-normal-test EXCLUDE_FROM_ALL tests/skin_normal_test.cpp)
  target_link_libraries(gothic-skin-normal-test PRIVATE Jivat AiBridge)
  target_compile_options(gothic-skin-normal-test PRIVATE -Wall -Wconversion -Werror)
  # TAA by the camera (graphics/taa): jitter, reprojection of the history, the camera jump rule; CPU only.
  add_executable(gothic-taa-test EXCLUDE_FROM_ALL tests/taa_test.cpp)
  target_link_libraries(gothic-taa-test PRIVATE Jivat AiBridge)
  target_compile_options(gothic-taa-test PRIVATE -Wall -Wconversion -Werror)
  # World-grid page-snapped sun VSM (graphics/vsmgrid.h): LWC parity, page stillness, per-mip invariance; CPU only.
  add_executable(gothic-vsm-grid-test EXCLUDE_FROM_ALL tests/vsm_grid_test.cpp)
  target_link_libraries(gothic-vsm-grid-test PRIVATE Jivat AiBridge)
  target_compile_options(gothic-vsm-grid-test PRIVATE -Wall -Wconversion -Werror)
  # The renderer's CPU lookups (graphics/lightgrid.h, grass/grassbend.h, pfx/pfxslots.h) against the plain code they
  # replaced, and no allocations; CPU only.
  add_executable(gothic-render-lookup-contract EXCLUDE_FROM_ALL tests/render_lookup_contract.cpp)
  target_link_libraries(gothic-render-lookup-contract PRIVATE Jivat AiBridge)
  target_compile_options(gothic-render-lookup-contract PRIVATE -Wall -Wconversion -Werror)
  # PfxBucket::ParState (<= 32 B) and on-demand PfxTrailPool ring/active-slot parity & zero steady-state allocs; CPU only.
  add_executable(gothic-pfx-perf-contract EXCLUDE_FROM_ALL tests/pfx_perf_contract.cpp)
  target_link_libraries(gothic-pfx-perf-contract PRIVATE Jivat AiBridge)
  target_compile_options(gothic-pfx-perf-contract PRIVATE -Wall -Wconversion -Werror)
  # Who gets ray tracing by default (graphics/raytracingrule): the device table and who decides over it; CPU only.
  add_executable(gothic-raytracing-rule-test EXCLUDE_FROM_ALL tests/raytracing_rule_test.cpp)
  target_link_libraries(gothic-raytracing-rule-test PRIVATE Jivat AiBridge)
  target_compile_options(gothic-raytracing-rule-test PRIVATE -Wall -Wconversion -Werror)
  # The grass system (graphics/grass, graphics/foliagefront.h): the record, the placement on synthetic ground, the
  # wind's travelling front; CPU only, no device or game data.
  add_executable(gothic-grass-test EXCLUDE_FROM_ALL tests/grass_test.cpp tests/grass_cover_test.cpp)
  target_link_libraries(gothic-grass-test PRIVATE Jivat AiBridge)
  target_include_directories(gothic-grass-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include ${PROJECT_SOURCE_DIR}/shader)
  target_compile_options(gothic-grass-test PRIVATE -Wall -Wconversion -Werror)
  # Stage 1 GPU particle pool contract (graphics/pfx/gpuparticles.h): layouts, quota planner, presets, fire/debris classifiers, switches; CPU only.
  add_executable(gothic-gpuparticles-test EXCLUDE_FROM_ALL tests/gpu_particles_test.cpp)
  target_link_libraries(gothic-gpuparticles-test PRIVATE Jivat AiBridge)
  target_compile_options(gothic-gpuparticles-test PRIVATE -Wall -Wconversion -Werror)
  # Stage 2 GPU XPBD cloth contract (graphics/clothgpu.h): GPU struct layout, rest mesh, pin modes, fade curve, teleport guard, capsule projection, switches, who gets a cape in a crowd (graphics/clothgpu_capes.h); CPU only.
  add_executable(gothic-clothgpu-test EXCLUDE_FROM_ALL tests/cloth_gpu_test.cpp)
  target_link_libraries(gothic-clothgpu-test PRIVATE Jivat AiBridge)
  target_compile_options(gothic-clothgpu-test PRIVATE -Wall -Wconversion -Werror)
  # Stage 3 ElementalField + EnvField contract (physics/elementalfield.h, graphics/envfield.h): wind-driven fire spread, ice melt/steam, wet-boosted freeze, water extinguish, zero idle cost, clipmap rasterize, switches; CPU only.
  add_executable(gothic-elemental-test EXCLUDE_FROM_ALL tests/elemental_field_test.cpp)
  target_link_libraries(gothic-elemental-test PRIVATE Jivat AiBridge)
  target_compile_options(gothic-elemental-test PRIVATE -Wall -Wconversion -Werror)
  # ElementalField flat open-addressed storage, persistent scratch buffers, fast radius reject, zero-alloc invariants, 1-to-1 baseline parity & paired A/B/B/A microbenchmarks; CPU only.
  add_executable(gothic-elemental-perf-contract EXCLUDE_FROM_ALL tests/elemental_field_perf_contract.cpp)
  target_link_libraries(gothic-elemental-perf-contract PRIVATE Jivat AiBridge)
  target_compile_options(gothic-elemental-perf-contract PRIVATE -Wall -Wconversion -Werror)
  add_custom_target(check-elemental-perf
    COMMAND $<TARGET_FILE:gothic-elemental-perf-contract>
    DEPENDS gothic-elemental-perf-contract USES_TERMINAL)
  # NpcContactGrid flat open-addressed spatial hash + intrusive SlotNode lists & O(1) NpcBodyList::del contract, baseline parity & paired A/B/B/A microbenchmarks; CPU only.
  add_executable(gothic-npccontactgrid-contract EXCLUDE_FROM_ALL tests/npccontactgrid_contract.cpp)
  target_link_libraries(gothic-npccontactgrid-contract PRIVATE Jivat AiBridge)
  if(NOT MSVC)
    target_compile_options(gothic-npccontactgrid-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-npccontactgrid
    COMMAND $<TARGET_FILE:gothic-npccontactgrid-contract>
    DEPENDS gothic-npccontactgrid-contract USES_TERMINAL)
  # Windows that glow at night (graphics/windowglow.h) and the house they go out with (graphics/houselights.h); CPU only.
  add_executable(gothic-window-glow-test EXCLUDE_FROM_ALL tests/window_glow_test.cpp)
  target_link_libraries(gothic-window-glow-test PRIVATE Jivat AiBridge)
  target_include_directories(gothic-window-glow-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  target_compile_options(gothic-window-glow-test PRIVATE -Wall -Wconversion -Werror)
  # Water and waterfall v2 material contract (graphics/watermaterial.h, Material::Waterfall); CPU only.
  add_executable(gothic-water-material-test EXCLUDE_FROM_ALL tests/water_material_test.cpp)
  target_link_libraries(gothic-water-material-test PRIVATE Jivat AiBridge)
  target_include_directories(gothic-water-material-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include ${PROJECT_SOURCE_DIR}/shader)
  target_compile_options(gothic-water-material-test PRIVATE -Wall -Wconversion -Werror)
  # The own head's face (graphics/mesh/facerig): a synthetic head and profile, the bridge's say cues; CPU only, no device or game data.
  add_executable(gothic-facerig-test EXCLUDE_FROM_ALL tests/facerig_test.cpp)
  target_link_libraries(gothic-facerig-test PRIVATE Jivat AiBridge)
  target_include_directories(gothic-facerig-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  target_compile_options(gothic-facerig-test PRIVATE -Wall -Wconversion -Werror)
  # Our render skeleton under a Gothic one (graphics/mesh/renderrig): synthetic skeletons and rig table; CPU only.
  add_executable(gothic-render-rig-test EXCLUDE_FROM_ALL tests/render_rig_test.cpp)
  target_link_libraries(gothic-render-rig-test PRIVATE Jivat AiBridge)
  target_compile_options(gothic-render-rig-test PRIVATE -Wall -Wconversion -Werror)
  # The platform draws a glTF mesh into a frame without a window, Gothic, its base or sound (engine layers 8.4).
  add_executable(gothic-platform-draw-test EXCLUDE_FROM_ALL tests/platform_draw_test.cpp)
  target_link_libraries(gothic-platform-draw-test PRIVATE Jivat)
  target_include_directories(gothic-platform-draw-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  target_compile_options(gothic-platform-draw-test PRIVATE -Wall -Wconversion -Werror)
  # Dynamic facial wrinkle maps GPU contract (Metal / Vulkan, no Gothic base).
  add_executable(gothic-skin-wrinkle-test EXCLUDE_FROM_ALL tests/skin_wrinkle_test.cpp)
  target_link_libraries(gothic-skin-wrinkle-test PRIVATE Jivat)
  target_include_directories(gothic-skin-wrinkle-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  target_compile_options(gothic-skin-wrinkle-test PRIVATE -Wall -Wconversion -Werror)
  add_custom_target(check-skin-wrinkle
    COMMAND $<TARGET_FILE:gothic-skin-wrinkle-test>
    DEPENDS gothic-skin-wrinkle-test USES_TERMINAL)
  # Projected PBR world decals (Step D5) CPU + GPU contract (Metal / Vulkan, no Gothic base).
  add_executable(gothic-world-decals-test EXCLUDE_FROM_ALL tests/world_decals_test.cpp)
  target_link_libraries(gothic-world-decals-test PRIVATE Jivat)
  target_include_directories(gothic-world-decals-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  target_compile_options(gothic-world-decals-test PRIVATE -Wall -Wconversion -Werror)
  add_custom_target(check-world-decals
    COMMAND $<TARGET_FILE:gothic-world-decals-test>
    DEPENDS gothic-world-decals-test USES_TERMINAL)
  # Standalone GLB & Cluster-LOD (.clod) mesh impostor CPU + optional GPU contract (Step D6, task 6).
  add_executable(gothic-mesh-impostor-test EXCLUDE_FROM_ALL
    tests/mesh_impostor_test.cpp
    tests/mesh_impostor_fixture.cpp
    tests/mesh_impostor_cpu_test.cpp
    tests/mesh_impostor_gpu_visbuf_test.cpp
    tests/mesh_impostor_gpu_atest_test.cpp
    tests/mesh_impostor_gpu_gi_ambient_test.cpp
    tests/mesh_impostor_gpu_gi_alloc_test.cpp
    tests/mesh_impostor_gpu_refl_vsm_test.cpp
    tests/mesh_impostor_gpu_batch_test.cpp
    tests/mesh_impostor_gpu_bvh_test.cpp)
  target_link_libraries(gothic-mesh-impostor-test PRIVATE Jivat)
  target_include_directories(gothic-mesh-impostor-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  target_compile_options(gothic-mesh-impostor-test PRIVATE -Wall -Wconversion -Werror)
  add_custom_target(check-mesh-impostor
    COMMAND $<TARGET_FILE:gothic-mesh-impostor-test>
    COMMAND $<TARGET_FILE:gothic-mesh-impostor-test> --check-switch impostors-off
    COMMAND $<TARGET_FILE:gothic-mesh-impostor-test> --check-switch levels-off
    DEPENDS gothic-mesh-impostor-test USES_TERMINAL)
  # Next-gen GRM2 hair CPU format/LOD/skin/physics contract and live GPU contracts (Metal / Vulkan, no Gothic base).
  add_executable(gothic-groom-test EXCLUDE_FROM_ALL
    tests/groom_test.cpp
    common/graphics/hair/hairformat.cpp
    common/graphics/hair/hairskin.cpp
    common/graphics/hair/hairphysics.cpp
    common/graphics/mesh/skeletonprofile.cpp)
  target_link_libraries(gothic-groom-test PRIVATE Tempest)
  target_include_directories(gothic-groom-test PRIVATE common lib/Tempest/Engine/include lib/Tempest/Engine)
  target_compile_options(gothic-groom-test PRIVATE -Wall -Wconversion -Werror)
  add_custom_target(check-groom
    COMMAND $<TARGET_FILE:gothic-groom-test>
    DEPENDS gothic-groom-test USES_TERMINAL)
  add_executable(gothic-hair-render-test EXCLUDE_FROM_ALL tests/hair_render_test.cpp)
  target_link_libraries(gothic-hair-render-test PRIVATE Jivat)
  target_include_directories(gothic-hair-render-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  target_compile_options(gothic-hair-render-test PRIVATE -Wall -Wconversion -Werror)
  add_custom_target(check-hair-render
    COMMAND $<TARGET_FILE:gothic-hair-render-test>
    DEPENDS gothic-hair-render-test USES_TERMINAL)
  add_executable(gothic-hair-physics-test EXCLUDE_FROM_ALL tests/hair_physics_test.cpp)
  target_link_libraries(gothic-hair-physics-test PRIVATE Jivat)
  target_include_directories(gothic-hair-physics-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  target_compile_options(gothic-hair-physics-test PRIVATE -Wall -Wconversion -Werror)
  add_custom_target(check-hair-physics
    COMMAND $<TARGET_FILE:gothic-hair-physics-test>
    DEPENDS gothic-hair-physics-test USES_TERMINAL)
endif()

  # Plays N days of an export by the routine: the journal, the 5-minute marks and the time.
  add_executable(gothic-society-day game/societyday.cpp)
  target_link_libraries(gothic-society-day PRIVATE society-core)
  if(NOT MSVC)
    target_compile_options(gothic-society-day PRIVATE -Wall -Wconversion -Werror)
  endif()

  add_executable(gothic-society-social-contract EXCLUDE_FROM_ALL tests/society_social_contract.cpp)
  target_link_libraries(gothic-society-social-contract PRIVATE society-core)
  if(NOT MSVC)
    target_compile_options(gothic-society-social-contract PRIVATE -Wall -Wconversion -Werror)
  endif()

  # Hierarchical timing wheel Society::EventQueue contract: white-box fuzz, multi-day parity, 0-alloc & 50k/250k A/B/B/A; no game data.
  add_executable(gothic-society-queue-contract EXCLUDE_FROM_ALL tests/society_queue_contract.cpp)
  target_link_libraries(gothic-society-queue-contract PRIVATE society-core)
  if(NOT MSVC)
    target_compile_options(gothic-society-queue-contract PRIVATE -Wall -Wconversion -Werror -ffp-contract=off)
  endif()
  add_custom_target(check-society-queue
    COMMAND $<TARGET_FILE:gothic-society-queue-contract>
    DEPENDS gothic-society-queue-contract USES_TERMINAL)

  # Society::Paths & SharedCaches contract: admissible A* + 4-ary heap, 64-shard flat caches, RouteSlab, prefixCm binary search & paired Release A/B/B/A; no game data.
  add_executable(gothic-society-paths-contract EXCLUDE_FROM_ALL tests/society_paths_contract.cpp)
  target_link_libraries(gothic-society-paths-contract PRIVATE society-core)
  if(NOT MSVC)
    target_compile_options(gothic-society-paths-contract PRIVATE -Wall -Wconversion -Werror -ffp-contract=off)
  endif()
  add_custom_target(check-society-paths
    COMMAND $<TARGET_FILE:gothic-society-paths-contract>
    DEPENDS gothic-society-paths-contract USES_TERMINAL)

  # FiLM-SetPointer + minGRU SocNet (.socnet v2) parity, C2/C4 observation & privacy contracts, 0-alloc & single-core benchmark; no game data.
  add_executable(gothic-society-policy-contract EXCLUDE_FROM_ALL
    tests/society_policy_contract.cpp
    common/nets/smallnet.cpp
    common/nets/socnet.cpp)
  target_include_directories(gothic-society-policy-contract PRIVATE common)
  target_include_directories(gothic-society-policy-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  target_link_libraries(gothic-society-policy-contract PRIVATE society-core)
  if(NOT MSVC)
    target_compile_options(gothic-society-policy-contract PRIVATE -Wall -Wconversion -Werror -ffp-contract=off)
  endif()

# Asset-free contracts; run explicitly with their check-* targets.
  add_executable(gothic-navpolicy-contract EXCLUDE_FROM_ALL
    tests/navpolicy_contract.cpp common/navpolicy.cpp common/game/navigationmemory.cpp)
  target_include_directories(gothic-navpolicy-contract PRIVATE
    common lib/Tempest/Engine/include lib/Tempest/Engine
    lib/Tempest/Engine/thirdparty/zlib ${CMAKE_BINARY_DIR}/lib/Tempest/thirdparty/zlib)
  target_link_libraries(gothic-navpolicy-contract PRIVATE zlibstatic)
  add_executable(gothic-navsim-memory-bench EXCLUDE_FROM_ALL
    tests/navsim_memory_bench.cpp common/navpolicy.cpp common/game/navigationmemory.cpp)
  target_include_directories(gothic-navsim-memory-bench PRIVATE
    common lib/Tempest/Engine/include lib/Tempest/Engine)
  # Engine reference for scripts/navsim/gpumem (loaded through ctypes).
  add_library(gothic-navsim-memory-ref MODULE EXCLUDE_FROM_ALL
    tests/navsim_memory_ref.cpp common/navpolicy.cpp common/game/navigationmemory.cpp)
  target_include_directories(gothic-navsim-memory-ref PRIVATE
    common lib/Tempest/Engine/include lib/Tempest/Engine)
  find_package(Python3 COMPONENTS Interpreter QUIET)
  add_executable(gothic-bodypolicy-contract EXCLUDE_FROM_ALL
    tests/bodypolicy_contract.cpp common/game/bodypolicy.cpp common/nets/smallnet.cpp)
  target_include_directories(gothic-bodypolicy-contract PRIVATE
    common lib/Tempest/Engine/thirdparty/zlib ${CMAKE_BINARY_DIR}/lib/Tempest/thirdparty/zlib)
  target_include_directories(gothic-bodypolicy-contract SYSTEM BEFORE PRIVATE ../sdk/content/native/lib/rapidjson/include)
  target_link_libraries(gothic-bodypolicy-contract PRIVATE zlibstatic)
  find_program(BODY_POLICY_UV_EXECUTABLE NAMES uv HINTS "$ENV{HOME}/.local/bin")
  if(BODY_POLICY_UV_EXECUTABLE)
    set(BODY_POLICY_PYTHON ${BODY_POLICY_UV_EXECUTABLE} run --no-project --with numpy python)
  elseif(Python3_Interpreter_FOUND)
    set(BODY_POLICY_PYTHON ${Python3_EXECUTABLE})
  endif()
  if(BODY_POLICY_PYTHON)
    add_custom_command(OUTPUT
        ${CMAKE_CURRENT_BINARY_DIR}/body-engine-fixture/fixture.bodynet
        ${CMAKE_CURRENT_BINARY_DIR}/body-engine-fixture/golden.jsonl.gz
      COMMAND ${CMAKE_COMMAND} -E env
        OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 VECLIB_MAXIMUM_THREADS=1
        ${BODY_POLICY_PYTHON} -I ${CMAKE_CURRENT_SOURCE_DIR}/../scripts/body_net.py
        fixture ${CMAKE_CURRENT_BINARY_DIR}/body-engine-fixture
      DEPENDS ../scripts/body_net.py ../scripts/body_net_numpy.py
        ../scripts/body_policy_net_check.py ../scripts/body_trajectory_dataset.py
      VERBATIM)
    add_custom_target(gothic-body-engine-fixture DEPENDS
      ${CMAKE_CURRENT_BINARY_DIR}/body-engine-fixture/fixture.bodynet
      ${CMAKE_CURRENT_BINARY_DIR}/body-engine-fixture/golden.jsonl.gz)
    if(UNIX)
    add_executable(gothic-body-engine-test EXCLUDE_FROM_ALL tests/body_engine_test.cpp)
    target_link_libraries(gothic-body-engine-test PRIVATE Jivat AiBridge zlibstatic)
    target_include_directories(gothic-body-engine-test SYSTEM BEFORE PRIVATE ../sdk/content/native/lib/rapidjson/include)
    target_include_directories(gothic-body-engine-test PRIVATE lib/Tempest/Engine/thirdparty/zlib
      ${CMAKE_BINARY_DIR}/lib/Tempest/thirdparty/zlib)
    target_compile_options(gothic-body-engine-test PRIVATE -Wall -Wconversion -Werror)
    target_compile_definitions(gothic-body-engine-test PRIVATE
      GOTHIC_BODY_ENGINE_NET="${CMAKE_CURRENT_BINARY_DIR}/body-engine-fixture/fixture.bodynet"
      GOTHIC_BODY_ENGINE_GOLDEN="${CMAKE_CURRENT_BINARY_DIR}/body-engine-fixture/golden.jsonl.gz")
    add_dependencies(gothic-body-engine-test gothic-body-engine-fixture)
    endif()
    if(TARGET gothic-body-watch-test)
      target_compile_definitions(gothic-body-watch-test PRIVATE
        GOTHIC_BODY_ENGINE_NET="${CMAKE_CURRENT_BINARY_DIR}/body-engine-fixture/fixture.bodynet")
      add_dependencies(gothic-body-watch-test gothic-body-engine-fixture)
    endif()
    add_custom_target(check-bodypolicy
      COMMAND ${CMAKE_COMMAND} -E env
        OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 VECLIB_MAXIMUM_THREADS=1
        ${BODY_POLICY_PYTHON} -I ${CMAKE_CURRENT_SOURCE_DIR}/../scripts/body_net.py
        fixture ${CMAKE_CURRENT_BINARY_DIR}/bodypolicy-fixture
      COMMAND $<TARGET_FILE:gothic-bodypolicy-contract>
        ${CMAKE_CURRENT_BINARY_DIR}/bodypolicy-fixture/fixture.bodynet
        ${CMAKE_CURRENT_BINARY_DIR}/bodypolicy-fixture/golden.jsonl.gz
      DEPENDS gothic-bodypolicy-contract USES_TERMINAL)
    add_custom_target(check-society-policy
      COMMAND ${CMAKE_COMMAND} -E env
        OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 VECLIB_MAXIMUM_THREADS=1
        ${BODY_POLICY_PYTHON} -I ${CMAKE_CURRENT_SOURCE_DIR}/../scripts/society_policy_numpy.py
        fixture ${CMAKE_CURRENT_BINARY_DIR}/society-policy-fixture
      COMMAND $<TARGET_FILE:gothic-society-policy-contract>
        ${CMAKE_CURRENT_BINARY_DIR}/society-policy-fixture --benchmark
      DEPENDS gothic-society-policy-contract USES_TERMINAL)
  endif()
  if(Python3_Interpreter_FOUND)
    add_custom_target(check-navpolicy
      COMMAND ${CMAKE_COMMAND} -E env
        OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 VECLIB_MAXIMUM_THREADS=1
        ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/../scripts/check_nav_policy.py
        --output ${CMAKE_CURRENT_BINARY_DIR}/navpolicy-fixture --steps 1000
      COMMAND $<TARGET_FILE:gothic-navpolicy-contract>
        ${CMAKE_CURRENT_BINARY_DIR}/navpolicy-fixture/fixture.navbc
        ${CMAKE_CURRENT_BINARY_DIR}/navpolicy-fixture/parity.bin.gz
      DEPENDS gothic-navpolicy-contract USES_TERMINAL)
  endif()
  add_executable(gothic-navreward-contract EXCLUDE_FROM_ALL
    tests/navreward_contract.cpp common/navreward.cpp)
  target_include_directories(gothic-navreward-contract PRIVATE
    common lib/Tempest/Engine/include lib/Tempest/Engine)
  if(NOT MSVC)
    target_compile_options(gothic-navreward-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-navreward
    COMMAND $<TARGET_FILE:gothic-navreward-contract>
    DEPENDS gothic-navreward-contract USES_TERMINAL)
  add_executable(gothic-navkeyteacher-contract EXCLUDE_FROM_ALL
    tests/navkeyteacher_contract.cpp common/navkeyteacher.cpp)
  target_include_directories(gothic-navkeyteacher-contract PRIVATE
    common lib/Tempest/Engine/include lib/Tempest/Engine)
  add_custom_target(check-navkeyteacher
    COMMAND $<TARGET_FILE:gothic-navkeyteacher-contract>
    DEPENDS gothic-navkeyteacher-contract USES_TERMINAL)
  add_executable(gothic-navmemoryteacher-contract EXCLUDE_FROM_ALL
    tests/navmemoryteacher_contract.cpp common/navmemoryteacher.cpp)
  target_include_directories(gothic-navmemoryteacher-contract PRIVATE
    common lib/Tempest/Engine/include lib/Tempest/Engine
    lib/Tempest/Engine/thirdparty/zlib ${CMAKE_BINARY_DIR}/lib/Tempest/thirdparty/zlib)
  target_link_libraries(gothic-navmemoryteacher-contract PRIVATE zlibstatic)
  if(NOT MSVC)
    target_compile_options(gothic-navmemoryteacher-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-navmemoryteacher
    COMMAND $<TARGET_FILE:gothic-navmemoryteacher-contract> --self-test
    DEPENDS gothic-navmemoryteacher-contract USES_TERMINAL)
  add_executable(gothic-navmemoryteacher-diagnostics EXCLUDE_FROM_ALL
    tests/navmemoryteacher_diagnostics.cpp common/navmemoryteacher.cpp)
  target_include_directories(gothic-navmemoryteacher-diagnostics PRIVATE
    common lib/Tempest/Engine/include lib/Tempest/Engine
    lib/Tempest/Engine/thirdparty/zlib ${CMAKE_BINARY_DIR}/lib/Tempest/thirdparty/zlib)
  target_link_libraries(gothic-navmemoryteacher-diagnostics PRIVATE zlibstatic)
  if(NOT MSVC)
    target_compile_options(gothic-navmemoryteacher-diagnostics PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-navmemoryteacher-diagnostics
    COMMAND $<TARGET_FILE:gothic-navmemoryteacher-diagnostics> --self-test
    DEPENDS gothic-navmemoryteacher-diagnostics USES_TERMINAL)
  add_executable(gothic-navmesh-contract EXCLUDE_FROM_ALL
    tests/navmesh_contract.cpp common/physics/navmesh.cpp)
  target_link_libraries(gothic-navmesh-contract PRIVATE Recast Detour)
  if(NOT MSVC)
    target_compile_options(gothic-navmesh-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-navmesh
    COMMAND $<TARGET_FILE:gothic-navmesh-contract>
    DEPENDS gothic-navmesh-contract USES_TERMINAL)
  add_executable(gothic-navoracle-contract EXCLUDE_FROM_ALL
    tests/navoracle_contract.cpp common/physics/navmesh.cpp)
  target_link_libraries(gothic-navoracle-contract PRIVATE Recast Detour)
  if(NOT MSVC)
    target_compile_options(gothic-navoracle-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-navoracle
    COMMAND $<TARGET_FILE:gothic-navoracle-contract>
    DEPENDS gothic-navoracle-contract USES_TERMINAL)
  add_executable(gothic-archery-contract EXCLUDE_FROM_ALL tests/archery_contract.cpp)
  target_link_libraries(gothic-archery-contract PRIVATE Jivat AiBridge)
  add_custom_target(check-archery
    COMMAND $<TARGET_FILE:gothic-archery-contract>
    DEPENDS gothic-archery-contract USES_TERMINAL)
  # The society stand's world (docs/society-sim.md): runs gothic-body-runner --society-export twice on the
  # game's data (GOTHIC_DIR) and checks it against evals/npc-decisions/day_people.json and places.json.
  # Only where the runner exists (UNIX, see above).
  if(TARGET gothic-body-runner)
    add_executable(gothic-society-export-contract EXCLUDE_FROM_ALL tests/society_export_contract.cpp)
    add_dependencies(gothic-society-export-contract gothic-body-runner)
    target_include_directories(gothic-society-export-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
    target_compile_definitions(gothic-society-export-contract PRIVATE
      SOCIETY_RUNNER="$<TARGET_FILE:gothic-body-runner>"
      SOCIETY_REPO="${CMAKE_CURRENT_SOURCE_DIR}/..")
    target_compile_options(gothic-society-export-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  # The society stand's core over that export (docs/society-sim.md, «Интерфейсы → 2»): loads it, plays a day by
  # the routine and checks the 5-minute marks, the journal's repeat and snapshot, the speed and gothic-society-day;
  # then the same with the needs of data/society/config.json.
  if(TARGET gothic-body-runner)
    add_executable(gothic-society-core-contract EXCLUDE_FROM_ALL
      tests/society_core_contract.cpp
      tests/society_travel_contract.cpp)
    add_dependencies(gothic-society-core-contract gothic-body-runner gothic-society-day)
    target_link_libraries(gothic-society-core-contract PRIVATE society-core)
    get_filename_component(SOCIETY_CONFIG_FILE "${CMAKE_CURRENT_SOURCE_DIR}/../data/society/config.json" ABSOLUTE)
    target_compile_definitions(gothic-society-core-contract PRIVATE
      SOCIETY_RUNNER="$<TARGET_FILE:gothic-body-runner>"
      SOCIETY_DAY="$<TARGET_FILE:gothic-society-day>"
      SOCIETY_CONFIG="${SOCIETY_CONFIG_FILE}")
    target_compile_options(gothic-society-core-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_executable(gothic-bodyimpact-contract EXCLUDE_FROM_ALL tests/bodyimpact_contract.cpp)
  target_include_directories(gothic-bodyimpact-contract PRIVATE common)
  if(NOT MSVC)
    target_compile_options(gothic-bodyimpact-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-bodyimpact
    COMMAND $<TARGET_FILE:gothic-bodyimpact-contract>
    DEPENDS gothic-bodyimpact-contract USES_TERMINAL)
  add_executable(gothic-meleestamina-contract EXCLUDE_FROM_ALL
    tests/meleestamina_contract.cpp common/game/meleestamina.cpp)
  target_include_directories(gothic-meleestamina-contract PRIVATE common)
  add_custom_target(check-meleestamina
    COMMAND $<TARGET_FILE:gothic-meleestamina-contract>
    DEPENDS gothic-meleestamina-contract USES_TERMINAL)
  add_executable(gothic-healing-contract EXCLUDE_FROM_ALL
    tests/healing_contract.cpp common/game/healing.cpp)
  target_include_directories(gothic-healing-contract PRIVATE common)
  if(NOT MSVC)
    target_compile_options(gothic-healing-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-healing
    COMMAND $<TARGET_FILE:gothic-healing-contract>
    DEPENDS gothic-healing-contract USES_TERMINAL)
  add_executable(gothic-meleefighter-contract EXCLUDE_FROM_ALL
    tests/meleefighter_contract.cpp common/game/meleefighter.cpp)
  target_include_directories(gothic-meleefighter-contract PRIVATE common)
  if(NOT MSVC)
    target_compile_options(gothic-meleefighter-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-meleefighter
    COMMAND $<TARGET_FILE:gothic-meleefighter-contract>
    DEPENDS gothic-meleefighter-contract USES_TERMINAL)
  add_executable(gothic-meleeparry-contract EXCLUDE_FROM_ALL
    tests/meleeparry_contract.cpp common/game/meleeparry.cpp)
  target_include_directories(gothic-meleeparry-contract PRIVATE common)
  add_custom_target(check-meleeparry
    COMMAND $<TARGET_FILE:gothic-meleeparry-contract>
    DEPENDS gothic-meleeparry-contract USES_TERMINAL)
  add_executable(gothic-meleeai-contract EXCLUDE_FROM_ALL
    tests/meleeai_contract.cpp common/game/meleeai.cpp)
  target_include_directories(gothic-meleeai-contract PRIVATE common)
  if(NOT MSVC)
    target_compile_options(gothic-meleeai-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-meleeai
    COMMAND $<TARGET_FILE:gothic-meleeai-contract>
    DEPENDS gothic-meleeai-contract USES_TERMINAL)
  add_executable(gothic-meleedodge-contract EXCLUDE_FROM_ALL
    tests/meleedodge_contract.cpp common/game/meleedodge.cpp common/game/meleestamina.cpp common/game/meleeimpact.cpp)
  target_include_directories(gothic-meleedodge-contract PRIVATE common)
  if(NOT MSVC)
    target_compile_options(gothic-meleedodge-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-meleedodge
    COMMAND $<TARGET_FILE:gothic-meleedodge-contract>
    DEPENDS gothic-meleedodge-contract USES_TERMINAL)
  add_executable(gothic-stopfoot-contract EXCLUDE_FROM_ALL
    tests/stopfoot_contract.cpp common/graphics/mesh/stopfoot.cpp)
  target_include_directories(gothic-stopfoot-contract PRIVATE common)
  if(NOT MSVC)
    target_compile_options(gothic-stopfoot-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-stopfoot
    COMMAND $<TARGET_FILE:gothic-stopfoot-contract>
    DEPENDS gothic-stopfoot-contract USES_TERMINAL)
  add_executable(gothic-animsample-contract EXCLUDE_FROM_ALL
    tests/animsample_contract.cpp common/graphics/mesh/animsample.cpp)
  target_include_directories(gothic-animsample-contract PRIVATE common)
  if(NOT MSVC)
    target_compile_options(gothic-animsample-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-animsample
    COMMAND $<TARGET_FILE:gothic-animsample-contract>
    DEPENDS gothic-animsample-contract USES_TERMINAL)
  add_executable(gothic-leanaccel-contract EXCLUDE_FROM_ALL
    tests/leanaccel_contract.cpp common/graphics/mesh/leanaccel.cpp)
  target_include_directories(gothic-leanaccel-contract PRIVATE common)
  if(NOT MSVC)
    target_compile_options(gothic-leanaccel-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-leanaccel
    COMMAND $<TARGET_FILE:gothic-leanaccel-contract>
    DEPENDS gothic-leanaccel-contract USES_TERMINAL)
  add_executable(gothic-meleecharge-contract EXCLUDE_FROM_ALL
    tests/meleecharge_contract.cpp common/game/meleecharge.cpp common/game/meleestamina.cpp)
  target_include_directories(gothic-meleecharge-contract PRIVATE common)
  if(NOT MSVC)
    target_compile_options(gothic-meleecharge-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-meleecharge
    COMMAND $<TARGET_FILE:gothic-meleecharge-contract>
    DEPENDS gothic-meleecharge-contract USES_TERMINAL)
  add_executable(gothic-furniture-parts-contract EXCLUDE_FROM_ALL tests/furniture_parts_contract.cpp)
  target_link_libraries(gothic-furniture-parts-contract PRIVATE Jivat AiBridge)
  # ShadowBodyGrid 2D XZ spatial hash, O(1) removeShadowBody & bit-identical stepShadowBlades parity contract; platform layer, CPU only.
  add_executable(gothic-melee-shadow-contract EXCLUDE_FROM_ALL tests/melee_shadow_contract.cpp)
  target_link_libraries(gothic-melee-shadow-contract PRIVATE engine-platform)
  target_include_directories(gothic-melee-shadow-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  if(NOT MSVC)
    target_compile_options(gothic-melee-shadow-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-melee-shadow
    COMMAND $<TARGET_FILE:gothic-melee-shadow-contract>
    DEPENDS gothic-melee-shadow-contract USES_TERMINAL)
  # Lazy-boxed CollisionBody::DynamicsAux, debugLabel & lastTransform contract (footprint, 0-alloc static ops, buoyancy, noise, item-wake & concurrency); platform layer, CPU only.
  add_executable(gothic-collisionbody-lazy-contract EXCLUDE_FROM_ALL tests/collisionbody_lazy_contract.cpp)
  target_link_libraries(gothic-collisionbody-lazy-contract PRIVATE engine-platform)
  target_include_directories(gothic-collisionbody-lazy-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  if(NOT MSVC)
    target_compile_options(gothic-collisionbody-lazy-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-collisionbody-lazy
    COMMAND $<TARGET_FILE:gothic-collisionbody-lazy-contract>
    DEPENDS gothic-collisionbody-lazy-contract USES_TERMINAL)
  # Local 2D XZ spatial VirtualCharacter rest tracking (ActiveCharacterGrid/MovedCellGrid) & face-polygon FloorHitCache walking raycast elimination; platform layer, CPU only.
  add_executable(gothic-virtualcharacter-spatial-contract EXCLUDE_FROM_ALL tests/virtualcharacter_spatial_contract.cpp)
  target_link_libraries(gothic-virtualcharacter-spatial-contract PRIVATE engine-platform)
  target_include_directories(gothic-virtualcharacter-spatial-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  if(NOT MSVC)
    target_compile_options(gothic-virtualcharacter-spatial-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-virtualcharacter-spatial
    COMMAND $<TARGET_FILE:gothic-virtualcharacter-spatial-contract>
    DEPENDS gothic-virtualcharacter-spatial-contract USES_TERMINAL)
  add_executable(gothic-clothgeometry-contract EXCLUDE_FROM_ALL
    tests/clothgeometry_contract.cpp common/physics/clothgeometry.cpp)
  target_include_directories(gothic-clothgeometry-contract PRIVATE common)
  add_executable(gothic-worldcloth-contract EXCLUDE_FROM_ALL tests/worldcloth_contract.cpp)
  target_link_libraries(gothic-worldcloth-contract PRIVATE Jivat AiBridge)
  add_executable(gothic-wcb-contract EXCLUDE_FROM_ALL tests/wcb_contract.cpp)
  target_link_libraries(gothic-wcb-contract PRIVATE Jivat AiBridge)
  target_include_directories(gothic-wcb-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  add_executable(gothic-wcb-source-contract EXCLUDE_FROM_ALL tests/wcb_source_contract.cpp)
  target_link_libraries(gothic-wcb-source-contract PRIVATE Jivat AiBridge)
  target_include_directories(gothic-wcb-source-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  # The catalogue start (worldchunkcatalogue.h): the same table, materials, bounds, cloth, collision and cells.
  add_executable(gothic-world-catalogue-contract EXCLUDE_FROM_ALL tests/world_catalogue_contract.cpp)
  target_link_libraries(gothic-world-catalogue-contract PRIVATE Jivat AiBridge)
  target_include_directories(gothic-world-catalogue-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  if(NOT MSVC)
    target_compile_options(gothic-world-catalogue-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  # The sleepers by chunk (world/interestcells.h) and the regions around the hero (world/nearregions.h) against plain
  # code, and no allocations; CPU only.
  add_executable(gothic-interest-cells-contract EXCLUDE_FROM_ALL tests/interest_cells_contract.cpp)
  target_link_libraries(gothic-interest-cells-contract PRIVATE engine-platform)
  if(NOT MSVC)
    target_compile_options(gothic-interest-cells-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  # ChunkResidency flat open-addressed ChunkIndex, 32B ChunkGeom + 1-Lipschitz O(1) fast path, zero-alloc re-entrant ListenerList & RingBuffer contract + paired A/B/B/A microbenchmarks; platform layer, CPU only.
  add_executable(gothic-chunkresidency-contract EXCLUDE_FROM_ALL tests/chunkresidency_contract.cpp)
  target_link_libraries(gothic-chunkresidency-contract PRIVATE engine-platform)
  if(NOT MSVC)
    target_compile_options(gothic-chunkresidency-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-chunkresidency
    COMMAND $<TARGET_FILE:gothic-chunkresidency-contract>
    DEPENDS gothic-chunkresidency-contract USES_TERMINAL)
  if(TARGET content-convert)
    add_executable(gothic-worldcloth-cooked-contract EXCLUDE_FROM_ALL tests/worldcloth_cooked_contract.cpp)
    target_link_libraries(gothic-worldcloth-cooked-contract PRIVATE Jivat AiBridge)
    target_include_directories(gothic-worldcloth-cooked-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
    target_compile_definitions(gothic-worldcloth-cooked-contract PRIVATE GOTHIC_CONTENT_CONVERT="$<TARGET_FILE:content-convert>")
    add_dependencies(gothic-worldcloth-cooked-contract content-convert)
    if(NOT MSVC)
      target_compile_options(gothic-worldcloth-cooked-contract PRIVATE -Wall -Wconversion -Werror)
    endif()
  endif()
  add_executable(gothic-fartiles-contract EXCLUDE_FROM_ALL tests/fartiles_contract.cpp)
  target_link_libraries(gothic-fartiles-contract PRIVATE Jivat AiBridge)
  target_include_directories(gothic-fartiles-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  if(NOT MSVC)
    target_compile_options(gothic-fartiles-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_executable(gothic-worldcollision-chunks-contract EXCLUDE_FROM_ALL tests/worldcollision_chunks_contract.cpp)
  target_link_libraries(gothic-worldcollision-chunks-contract PRIVATE Jivat AiBridge)
  target_include_directories(gothic-worldcollision-chunks-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  add_executable(gothic-collisioncache-cpu-contract EXCLUDE_FROM_ALL tests/collisioncache_cpu_contract.cpp)
  target_link_libraries(gothic-collisioncache-cpu-contract PRIVATE Jivat AiBridge)
  target_include_directories(gothic-collisioncache-cpu-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  # Asset-free WorldData::read / parseZen & gothicglb::utf8ToBytes parity, error-parity, allocation & A/B/B/A benchmark contract.
  add_executable(gothic-worlddata-read-contract EXCLUDE_FROM_ALL ../sdk/content/native/tests/worlddata_read_contract.cpp)
  target_link_libraries(gothic-worlddata-read-contract PRIVATE gothic-content-codecs)
  target_include_directories(gothic-worlddata-read-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  if(NOT MSVC)
    target_compile_options(gothic-worlddata-read-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-worlddata-read
    COMMAND $<TARGET_FILE:gothic-worlddata-read-contract>
    DEPENDS gothic-worlddata-read-contract USES_TERMINAL)
  add_executable(gothic-wayheights-contract EXCLUDE_FROM_ALL tests/wayheights_contract.cpp)
  target_link_libraries(gothic-wayheights-contract PRIVATE Jivat AiBridge)
  add_executable(gothic-settings-test EXCLUDE_FROM_ALL tests/settings_test.cpp)
  target_link_libraries(gothic-settings-test PRIVATE Jivat AiBridge)
  if(NOT MSVC)
    target_compile_options(gothic-settings-test PRIVATE -Wall -Wconversion -Werror)
  endif()
  if(UNIX)
    # The hand motion receiver (docs/hand-motion.md) over a real loopback socket; the test's sender is POSIX.
    add_executable(gothic-hand-motion-test EXCLUDE_FROM_ALL tests/hand_motion_test.cpp)
    target_link_libraries(gothic-hand-motion-test PRIVATE Jivat AiBridge)
    target_compile_options(gothic-hand-motion-test PRIVATE -Wall -Wconversion -Werror)
  endif()
  if(TARGET content-convert)
    add_executable(gothic-vob-layer-test EXCLUDE_FROM_ALL tests/vob_layer_test.cpp)
    target_link_libraries(gothic-vob-layer-test PRIVATE Jivat AiBridge)
    target_include_directories(gothic-vob-layer-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
    target_compile_definitions(gothic-vob-layer-test PRIVATE
      GOTHIC_VOB_FIXTURE_SCRIPT="${PROJECT_SOURCE_DIR}/../scripts/vob_layer_fixture.py"
      GOTHIC_CONTENT_CONVERT="$<TARGET_FILE:content-convert>"
      GOTHIC_BASE_FORMAT_SHA256="${BASE_FORMAT_SHA256}")
    add_dependencies(gothic-vob-layer-test content-convert)
    if(NOT MSVC)
      target_compile_options(gothic-vob-layer-test PRIVATE -Wall -Wconversion -Werror)
    endif()
  endif()
  if(NOT MSVC)
    target_compile_options(gothic-wayheights-contract PRIVATE -Wall -Wconversion -Werror)
    target_compile_options(gothic-wcb-contract PRIVATE -Wall -Wconversion -Werror)
    target_compile_options(gothic-wcb-source-contract PRIVATE -Wall -Wconversion -Werror)
    target_compile_options(gothic-worldcollision-chunks-contract PRIVATE -Wall -Wconversion -Werror)
    target_compile_options(gothic-collisioncache-cpu-contract PRIVATE -Wall -Wconversion -Werror)
  endif()

# These contracts use the offline VM, ZenKit fixtures or the original installation.
if(JIVAT_BUILD_TOOLS)
  if(UNIX)
    add_executable(gothic-npc-day-contract tests/npc_day_contract.cpp common/game/gamescript_daystats.cpp)
    target_link_libraries(gothic-npc-day-contract PRIVATE Jivat AiBridge StoryGraph gothic-daedalus)
    target_include_directories(gothic-npc-day-contract SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
    # Indexed GLB replacement and fallback, generated assets only; no game or window.
    add_executable(gothic-mesh-gltf-test EXCLUDE_FROM_ALL tests/mesh_gltf_test.cpp common/game/definitions/baseprogram.cpp)
    target_link_libraries(gothic-mesh-gltf-test PRIVATE Jivat AiBridge gothic-base-import)
    target_include_directories(gothic-mesh-gltf-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
    target_compile_definitions(gothic-mesh-gltf-test PRIVATE
      GOTHIC_TEST_BARREL_SCRIPT="${PROJECT_SOURCE_DIR}/../scripts/meshes/make_test_barrel.py")
    target_compile_options(gothic-mesh-gltf-test PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_executable(gothic-aim-contract EXCLUDE_FROM_ALL tests/aim_contract.cpp)
  target_link_libraries(gothic-aim-contract PRIVATE Jivat AiBridge gothic-base-import)
  add_custom_target(check-aim
    COMMAND $<TARGET_FILE:gothic-aim-contract>
    DEPENDS gothic-aim-contract USES_TERMINAL)
  add_executable(gothic-aimwalk-contract EXCLUDE_FROM_ALL tests/aimwalk_contract.cpp)
  target_link_libraries(gothic-aimwalk-contract PRIVATE Jivat AiBridge gothic-base-import)
  add_custom_target(check-aimwalk
    COMMAND $<TARGET_FILE:gothic-aimwalk-contract>
    DEPENDS gothic-aimwalk-contract USES_TERMINAL)
  add_executable(gothic-melee-network-contract EXCLUDE_FROM_ALL tests/melee_network_contract.cpp)
  target_link_libraries(gothic-melee-network-contract PRIVATE Jivat AiBridge gothic-base-import)
  if(JIVAT_ENABLE_NETWORK)
    target_link_libraries(gothic-melee-network-contract PRIVATE jivat-network)
    target_compile_definitions(gothic-melee-network-contract PRIVATE MELEE_NETWORK_UDP)
  endif()
  add_custom_target(check-melee-network
    COMMAND $<TARGET_FILE:gothic-melee-network-contract>
    DEPENDS gothic-melee-network-contract USES_TERMINAL)
  add_executable(gothic-physics-contract EXCLUDE_FROM_ALL
    tests/physics_contract.cpp
    tests/physics_contract_common.cpp
    tests/physics_contract_rays.cpp
    tests/physics_contract_npc.cpp
    tests/physics_contract_getup.cpp
    tests/physics_contract_items.cpp
    tests/physics_contract_movables.cpp
    tests/physics_contract_noise.cpp
    tests/physics_bonds_contract.cpp)
  target_link_libraries(gothic-physics-contract PRIVATE Jivat AiBridge gothic-base-import)
  add_custom_target(check-physics
    COMMAND $<TARGET_FILE:gothic-physics-contract>
    DEPENDS gothic-physics-contract
    USES_TERMINAL)
  add_executable(gothic-cloth-contract EXCLUDE_FROM_ALL tests/cloth_contract.cpp)
  target_link_libraries(gothic-cloth-contract PRIVATE Jivat AiBridge gothic-base-import)
  add_executable(gothic-worldbase-contract EXCLUDE_FROM_ALL tests/worldbase_contract.cpp)
  target_include_directories(gothic-worldbase-contract PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
  target_link_libraries(gothic-worldbase-contract PRIVATE Jivat AiBridge gothic-base-import)
  add_executable(gothic-asset-digest EXCLUDE_FROM_ALL tests/asset_digest.cpp)
  target_link_libraries(gothic-asset-digest PRIVATE Jivat AiBridge gothic-base-import)
  target_include_directories(gothic-asset-digest SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  add_executable(gothic-worlddata-contract EXCLUDE_FROM_ALL tests/worlddata_contract.cpp)
  target_link_libraries(gothic-worlddata-contract PRIVATE Jivat AiBridge gothic-base-import)
  target_include_directories(gothic-worlddata-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  add_executable(gothic-basecontent-contract EXCLUDE_FROM_ALL tests/basecontent_contract.cpp common/game/definitions/baseprogram.cpp)
  target_link_libraries(gothic-basecontent-contract PRIVATE Jivat AiBridge gothic-base-import gothic-offline-bindings)
  target_include_directories(gothic-basecontent-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  if(UNIX)
    add_executable(gothic-video-contract EXCLUDE_FROM_ALL tests/video_contract.cpp)
    target_link_libraries(gothic-video-contract PRIVATE Jivat AiBridge gothic-base-import gothic-video-import)
    target_compile_options(gothic-video-contract PRIVATE -Wall -Wconversion -Werror)
    add_executable(gothic-base-store-contract EXCLUDE_FROM_ALL tests/basestore_contract.cpp ../converters/zengin/zenkitlog.cpp)
    target_link_libraries(gothic-base-store-contract PRIVATE Jivat AiBridge gothic-base-import gothic-video-import)
    target_include_directories(gothic-base-store-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
    target_compile_options(gothic-base-store-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  if(NOT MSVC)
    target_compile_options(gothic-worlddata-contract PRIVATE -Wall -Wconversion -Werror)
    target_compile_options(gothic-basecontent-contract PRIVATE -Wall -Wconversion -Werror)
    target_compile_options(gothic-worldbase-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-cloth
    COMMAND $<TARGET_FILE:gothic-cloth-contract>
    COMMAND $<TARGET_FILE:gothic-clothgeometry-contract>
    COMMAND $<TARGET_FILE:gothic-worldcloth-contract>
    DEPENDS gothic-cloth-contract gothic-clothgeometry-contract gothic-worldcloth-contract USES_TERMINAL)
  add_executable(gothic-ragdoll-contract EXCLUDE_FROM_ALL tests/physics_ragdoll_contract.cpp tests/physics_ragdoll_brace_contract.cpp)
  target_link_libraries(gothic-ragdoll-contract PRIVATE Jivat AiBridge gothic-base-import)
  add_executable(gothic-ragdoll-v2-contract EXCLUDE_FROM_ALL tests/physics_ragdoll_v2_contract.cpp)
  target_link_libraries(gothic-ragdoll-v2-contract PRIVATE Jivat AiBridge gothic-base-import)
  add_custom_target(check-ragdoll-v2
    COMMAND $<TARGET_FILE:gothic-ragdoll-v2-contract>
    DEPENDS gothic-ragdoll-v2-contract USES_TERMINAL)
  add_executable(gothic-ragdoll-save-contract EXCLUDE_FROM_ALL tests/ragdoll_save_contract.cpp)
  target_link_libraries(gothic-ragdoll-save-contract PRIVATE Jivat AiBridge gothic-base-import)
  add_custom_target(check-ragdoll-save
    COMMAND $<TARGET_FILE:gothic-ragdoll-save-contract>
    DEPENDS gothic-ragdoll-save-contract USES_TERMINAL)
  add_custom_target(check-ragdoll
    COMMAND $<TARGET_FILE:gothic-ragdoll-contract>
    COMMAND $<TARGET_FILE:gothic-ragdoll-save-contract>
    DEPENDS gothic-ragdoll-contract gothic-ragdoll-save-contract USES_TERMINAL)
  add_executable(gothic-navigation-eye-contract EXCLUDE_FROM_ALL tests/navigation_eye_contract.cpp)
  target_link_libraries(gothic-navigation-eye-contract PRIVATE Jivat AiBridge gothic-base-import)
  add_custom_target(check-navigation-eye
    COMMAND $<TARGET_FILE:gothic-navigation-eye-contract>
    DEPENDS gothic-navigation-eye-contract USES_TERMINAL)
endif()

  add_executable(gothic-bump-contract EXCLUDE_FROM_ALL tests/bump_contract.cpp common/game/bumpsignal.cpp)
  target_include_directories(gothic-bump-contract PRIVATE
    common lib/Tempest/Engine/include lib/Tempest/Engine)
  if(NOT MSVC)
    target_compile_options(gothic-bump-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_executable(gothic-reach-contract EXCLUDE_FROM_ALL tests/reach_contract.cpp common/game/reachsignal.cpp)
  target_include_directories(gothic-reach-contract PRIVATE
    common lib/Tempest/Engine/include lib/Tempest/Engine)
  if(NOT MSVC)
    target_compile_options(gothic-reach-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_executable(gothic-traversal-contract EXCLUDE_FROM_ALL tests/traversal_contract.cpp common/game/traversalsignal.cpp)
  target_include_directories(gothic-traversal-contract PRIVATE
    common lib/Tempest/Engine/include lib/Tempest/Engine)
  if(NOT MSVC)
    target_compile_options(gothic-traversal-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-traversal
    COMMAND $<TARGET_FILE:gothic-traversal-contract>
    DEPENDS gothic-traversal-contract USES_TERMINAL)
  add_executable(gothic-parkour-contract EXCLUDE_FROM_ALL
    tests/parkour_skillpacks_contract.cpp
    common/nets/smallnet.cpp
    common/nets/parkournet.cpp
    common/physics/parkour_skill_router.cpp
    common/graphics/mesh/skeletonprofile.cpp)
  target_include_directories(gothic-parkour-contract PRIVATE common)
  target_include_directories(gothic-parkour-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  target_link_libraries(gothic-parkour-contract PRIVATE Jolt)
  if(NOT MSVC)
    target_compile_options(gothic-parkour-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  if(Python3_Interpreter_FOUND)
    add_custom_target(check-parkour
      COMMAND ${CMAKE_COMMAND} -E env
        OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 VECLIB_MAXIMUM_THREADS=1
        ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/../scripts/parkour_net.py
        fixture ${CMAKE_CURRENT_BINARY_DIR}/parkour-fixture
      COMMAND $<TARGET_FILE:gothic-parkour-contract>
        ${CMAKE_CURRENT_BINARY_DIR}/parkour-fixture
      DEPENDS gothic-parkour-contract USES_TERMINAL)
  endif()
  add_executable(gothic-motionmatch-contract EXCLUDE_FROM_ALL tests/motionmatch_contract.cpp)
  target_link_libraries(gothic-motionmatch-contract PRIVATE engine-platform)
  target_include_directories(gothic-motionmatch-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  if(NOT MSVC)
    target_compile_options(gothic-motionmatch-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  if(Python3_Interpreter_FOUND)
    add_custom_target(check-motionmatch
      COMMAND ${CMAKE_COMMAND} -E env
        OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 VECLIB_MAXIMUM_THREADS=1
        ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/../scripts/locomatch_db.py
        fixture ${CMAKE_CURRENT_BINARY_DIR}/motionmatch-fixture/locomatch.parkourclips
      COMMAND $<TARGET_FILE:gothic-motionmatch-contract>
        ${CMAKE_CURRENT_BINARY_DIR}/motionmatch-fixture/locomatch.parkourclips
      DEPENDS gothic-motionmatch-contract USES_TERMINAL)
  endif()
  # Shared MotionMatchBank::SkeletonMap cache on Skeleton + O((N + J) log N) cold binding: footprint, 0-alloc invariants, sharing, ABA-safety, LRU eviction, concurrency, parity & 1k/10k benchmarks; no game data.
  add_executable(gothic-motionmatch-cache-contract EXCLUDE_FROM_ALL tests/motionmatch_cache_contract.cpp)
  target_link_libraries(gothic-motionmatch-cache-contract PRIVATE engine-platform)
  target_include_directories(gothic-motionmatch-cache-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  if(NOT MSVC)
    target_compile_options(gothic-motionmatch-cache-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-motionmatch-cache
    COMMAND $<TARGET_FILE:gothic-motionmatch-cache-contract>
    DEPENDS gothic-motionmatch-cache-contract USES_TERMINAL)
  # MotionMatcher 2-stage SIMD AABB/frame search, 64-frame super-blocks, search-only timing & sampleFramePair contract + paired A/B/B/A microbenchmarks; CPU only.
  add_executable(gothic-motionmatch-perf-contract EXCLUDE_FROM_ALL tests/motionmatch_perf_contract.cpp)
  target_link_libraries(gothic-motionmatch-perf-contract PRIVATE engine-platform)
  target_include_directories(gothic-motionmatch-perf-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  if(NOT MSVC)
    target_compile_options(gothic-motionmatch-perf-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-motionmatch-perf
    COMMAND $<TARGET_FILE:gothic-motionmatch-perf-contract>
    DEPENDS gothic-motionmatch-perf-contract USES_TERMINAL)
  add_executable(gothic-physics-handoff-contract EXCLUDE_FROM_ALL tests/physics_handoff_contract.cpp)
  target_link_libraries(gothic-physics-handoff-contract PRIVATE engine-platform)
  target_include_directories(gothic-physics-handoff-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  if(NOT MSVC)
    target_compile_options(gothic-physics-handoff-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  if(Python3_Interpreter_FOUND)
    add_custom_target(check-physics-handoff
      COMMAND ${CMAKE_COMMAND} -E env
        OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 VECLIB_MAXIMUM_THREADS=1
        ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/../scripts/locomatch_db.py
        fixture ${CMAKE_CURRENT_BINARY_DIR}/motionmatch-fixture/locomatch.parkourclips
      COMMAND $<TARGET_FILE:gothic-physics-handoff-contract>
        ${CMAKE_CURRENT_BINARY_DIR}/motionmatch-fixture/locomatch.parkourclips
      DEPENDS gothic-physics-handoff-contract USES_TERMINAL)
  endif()
  # Lazy BowDraw matrix buffer contract, copy/rebind parity & paired bind/hold/reload CI benchmark; no game data.
  add_executable(gothic-bowdraw-contract EXCLUDE_FROM_ALL tests/bowdraw_contract.cpp)
  target_link_libraries(gothic-bowdraw-contract PRIVATE Jivat AiBridge)
  if(NOT MSVC)
    target_compile_options(gothic-bowdraw-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-bowdraw
    COMMAND $<TARGET_FILE:gothic-bowdraw-contract>
    DEPENDS gothic-bowdraw-contract USES_TERMINAL)
  # Shared immutable BowDraw::Rig on Skeleton: footprint, zero-alloc warm bind/copy, lazy heldRel/ownRel, concurrency, subtree/archery parity & paired latency; no game data.
  add_executable(gothic-bowdraw-rig-contract EXCLUDE_FROM_ALL tests/bowdraw_rig_contract.cpp)
  target_link_libraries(gothic-bowdraw-rig-contract PRIVATE Jivat AiBridge)
  if(NOT MSVC)
    target_compile_options(gothic-bowdraw-rig-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-bowdraw-rig
    COMMAND $<TARGET_FILE:gothic-bowdraw-rig-contract>
    DEPENDS gothic-bowdraw-rig-contract USES_TERMINAL)
  # Shared immutable HitZones BaseModel & bounded FittedRadii caches on Skeleton + on-demand coverage: footprint, zero-alloc invariants, ABA-safety, eviction, concurrency, parity & 1k/10k NPC benchmarks; no game data.
  add_executable(gothic-hitzones-shared-cache-contract EXCLUDE_FROM_ALL tests/hitzones_shared_cache_contract.cpp)
  target_link_libraries(gothic-hitzones-shared-cache-contract PRIVATE Jivat AiBridge)
  if(NOT MSVC)
    target_compile_options(gothic-hitzones-shared-cache-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-hitzones-shared-cache
    COMMAND $<TARGET_FILE:gothic-hitzones-shared-cache-contract>
    DEPENDS gothic-hitzones-shared-cache-contract USES_TERMINAL)
  # Lazy MdlVisual::AuxVisualState footprint, zero-alloc cold invariants, lifecycle/pruning, dropAmmo bone retention, physical-pose rollback & APR1 header parity (zero Gothic II files).
  add_executable(gothic-mdlvisual-aux-lazy-contract EXCLUDE_FROM_ALL tests/mdlvisual_aux_lazy_contract.cpp)
  target_link_libraries(gothic-mdlvisual-aux-lazy-contract PRIVATE Jivat AiBridge)
  target_compile_definitions(gothic-mdlvisual-aux-lazy-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
  if(NOT MSVC)
    target_compile_options(gothic-mdlvisual-aux-lazy-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-mdlvisual-aux-lazy
    COMMAND $<TARGET_FILE:gothic-mdlvisual-aux-lazy-contract>
    DEPENDS gothic-mdlvisual-aux-lazy-contract USES_TERMINAL)
  # Shared immutable FaceRig PreparedHead/PreparedLids & HeadSkin SharedTable caches + zero-alloc mix/updatePose/setRelativePose: pointer sharing, CSR delta bit-parity, memory accounting, ABA-safety & concurrency; no game data.
  add_executable(gothic-facerig-shared-cache-contract EXCLUDE_FROM_ALL tests/facerig_shared_cache_contract.cpp)
  target_link_libraries(gothic-facerig-shared-cache-contract PRIVATE Jivat AiBridge)
  if(NOT MSVC)
    target_compile_options(gothic-facerig-shared-cache-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-facerig-shared-cache
    COMMAND $<TARGET_FILE:gothic-facerig-shared-cache-contract>
    DEPENDS gothic-facerig-shared-cache-contract USES_TERMINAL)
  # ProtoMesh VertIdIndex morph remap, move-based shapeOfAttach, uint8_t occupancy & O(N+A) bindAttachIds contract + paired A/B/B/A microbenchmarks; no game data.
  add_executable(gothic-protomesh-contract EXCLUDE_FROM_ALL tests/protomesh_contract.cpp)
  target_link_libraries(gothic-protomesh-contract PRIVATE Jivat AiBridge)
  if(NOT MSVC)
    target_compile_options(gothic-protomesh-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-protomesh
    COMMAND $<TARGET_FILE:gothic-protomesh-contract>
    DEPENDS gothic-protomesh-contract USES_TERMINAL)
  # Shared immutable Gaze::Rig, Flinch::Rig, Lean::Rig, Aim::Rig & QuiverHand::Rig on Skeleton: footprint, zero-alloc warm bind/copy/Pose rebind, concurrency, parity & paired latency; no game data.
  add_executable(gothic-small-rigs-contract EXCLUDE_FROM_ALL tests/small_rigs_contract.cpp)
  target_link_libraries(gothic-small-rigs-contract PRIVATE Jivat AiBridge)
  if(NOT MSVC)
    target_compile_options(gothic-small-rigs-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-small-rigs
    COMMAND $<TARGET_FILE:gothic-small-rigs-contract>
    DEPENDS gothic-small-rigs-contract USES_TERMINAL)
  # Lazy Pose::ArcheryIkState (Aim + AimWalk + BowDraw + QuiverHand): footprint, 0-alloc idle/non-archer invariants, first-use/reuse, #2274 preservation, rebind/copy/save parity & paired before/after benchmark; no game data.
  add_executable(gothic-pose-archery-lazy-contract EXCLUDE_FROM_ALL tests/pose_archery_lazy_contract.cpp)
  target_link_libraries(gothic-pose-archery-lazy-contract PRIVATE Jivat AiBridge)
  if(NOT MSVC)
    target_compile_options(gothic-pose-archery-lazy-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-pose-archery-lazy
    COMMAND $<TARGET_FILE:gothic-pose-archery-lazy-contract>
    DEPENDS gothic-pose-archery-lazy-contract USES_TERMINAL)
  # Lazy FootIk::DebugState (probing/logging): footprint, 0-alloc normal gameplay across FootIk/Pose/XsomaPose/OriginReplay, first-use/reuse, reset, copy/move isolation, 1-to-1 parity & paired before/after benchmark; no game data.
  add_executable(gothic-footik-debug-lazy-contract EXCLUDE_FROM_ALL tests/footik_debug_lazy_contract.cpp)
  target_link_libraries(gothic-footik-debug-lazy-contract PRIVATE Jivat AiBridge)
  if(NOT MSVC)
    target_compile_options(gothic-footik-debug-lazy-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-footik-debug-lazy
    COMMAND $<TARGET_FILE:gothic-footik-debug-lazy-contract>
    DEPENDS gothic-footik-debug-lazy-contract USES_TERMINAL)
  # Lazy XsomaPose::OverlayState (overlaySlots + customMasks): footprint, 0-alloc idle/locomotion invariants, cold first-overlay & steady/repeated reuse, rebind/copy/move safety, 1-to-1 parity vs BaselineInlineXsomaPose & paired before/after benchmark; no game data.
  add_executable(gothic-xsoma-overlay-lazy-contract EXCLUDE_FROM_ALL tests/xsoma_overlay_lazy_contract.cpp)
  target_link_libraries(gothic-xsoma-overlay-lazy-contract PRIVATE Jivat AiBridge)
  if(NOT MSVC)
    target_compile_options(gothic-xsoma-overlay-lazy-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-xsoma-overlay-lazy
    COMMAND $<TARGET_FILE:gothic-xsoma-overlay-lazy-contract>
    DEPENDS gothic-xsoma-overlay-lazy-contract USES_TERMINAL)
  # Compact XsomaPose::BoneSlab & lazy ReturnState/physicalTr/AnimBlend: footprint, 0-alloc unbound/idle/warm-rebind, first-use & repeat reuse, copy/move isolation, 1-to-1 parity vs BaselineInlineXsomaPose & paired before/after benchmark; no game data.
  add_executable(gothic-xsoma-pose-slab-contract EXCLUDE_FROM_ALL tests/xsoma_pose_slab_contract.cpp)
  target_link_libraries(gothic-xsoma-pose-slab-contract PRIVATE Jivat AiBridge)
  if(NOT MSVC)
    target_compile_options(gothic-xsoma-pose-slab-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-xsoma-pose-slab
    COMMAND $<TARGET_FILE:gothic-xsoma-pose-slab-contract>
    DEPENDS gothic-xsoma-pose-slab-contract USES_TERMINAL)
  # XsomaPose hot-path pipeline (lazy prevPostIk decomposition, BoneSlab trim, redundant rebuildPreIk skip, evaluateXsomaClip root-cancel cache & steady single-layer, decomposeWorldToLocal parent-inverse cache); no game data.
  add_executable(gothic-xsoma-pose-perf-contract EXCLUDE_FROM_ALL tests/xsoma_pose_perf_contract.cpp)
  target_link_libraries(gothic-xsoma-pose-perf-contract PRIVATE Jivat AiBridge)
  if(NOT MSVC)
    target_compile_options(gothic-xsoma-pose-perf-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-xsoma-pose-perf
    COMMAND $<TARGET_FILE:gothic-xsoma-pose-perf-contract>
    DEPENDS gothic-xsoma-pose-perf-contract USES_TERMINAL)
  # Lazy Pose::blend (BlendPtr + deferred reset) & compact AnimBlend (BlendSlab + lazy Offset table): footprint, 0-alloc idle/non-switching/deferred-reset invariants, lazy off reuse/reset(0)/clear, 1-to-1 parity vs BaselineInlineAnimBlend & paired before/after benchmark; no game data.
  add_executable(gothic-pose-animblend-lazy-contract EXCLUDE_FROM_ALL tests/pose_animblend_lazy_contract.cpp)
  target_link_libraries(gothic-pose-animblend-lazy-contract PRIVATE Jivat AiBridge)
  if(NOT MSVC)
    target_compile_options(gothic-pose-animblend-lazy-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-pose-animblend-lazy
    COMMAND $<TARGET_FILE:gothic-pose-animblend-lazy-contract>
    DEPENDS gothic-pose-animblend-lazy-contract USES_TERMINAL)
  # Zero-allocation Pose::combatLayerCount() / Pose::combatLayer(): bit-for-bit parity vs combatLayers(), caller equivalence, 0-alloc assertions & paired before/after benchmark; no game data.
  add_executable(gothic-pose-combat-layers-contract EXCLUDE_FROM_ALL tests/pose_combat_layers_contract.cpp)
  target_link_libraries(gothic-pose-combat-layers-contract PRIVATE Jivat AiBridge)
  if(NOT MSVC)
    target_compile_options(gothic-pose-combat-layers-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-pose-combat-layers
    COMMAND $<TARGET_FILE:gothic-pose-combat-layers-contract>
    DEPENDS gothic-pose-combat-layers-contract USES_TERMINAL)
  # Pose 1-layer SBO, lazy speeds/logicalInputQueue, MeshObjects::Mesh 1-Item SBO, lazy cpuSub & empty-submeshId bindMesh guard; no game data.
  add_executable(gothic-pose-mesh-sbo-contract EXCLUDE_FROM_ALL tests/pose_mesh_sbo_contract.cpp)
  target_link_libraries(gothic-pose-mesh-sbo-contract PRIVATE Jivat AiBridge)
  if(NOT MSVC)
    target_compile_options(gothic-pose-mesh-sbo-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-pose-mesh-sbo
    COMMAND $<TARGET_FILE:gothic-pose-mesh-sbo-contract>
    DEPENDS gothic-pose-mesh-sbo-contract USES_TERMINAL)
  # Thread-safe O(1) Animation lookup indices (seqIndex/askIndex/aliasTargets) & zero-alloc AnimationSolver formatting; no game data.
  add_executable(gothic-animation-lookup-contract EXCLUDE_FROM_ALL tests/animation_lookup_contract.cpp)
  target_link_libraries(gothic-animation-lookup-contract PRIVATE engine-platform)
  if(NOT MSVC)
    target_compile_options(gothic-animation-lookup-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-animation-lookup
    COMMAND $<TARGET_FILE:gothic-animation-lookup-contract>
    DEPENDS gothic-animation-lookup-contract USES_TERMINAL)
  # Skeleton::findNode O(1) nodeNameIndex & linear-time Skeleton::mkSkeleton contract (zero game assets).
  add_executable(gothic-skeleton-lookup-contract EXCLUDE_FROM_ALL tests/skeleton_lookup_contract.cpp)
  target_link_libraries(gothic-skeleton-lookup-contract PRIVATE Jivat AiBridge)
  if(NOT MSVC)
    target_compile_options(gothic-skeleton-lookup-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-skeleton-lookup
    COMMAND $<TARGET_FILE:gothic-skeleton-lookup-contract>
    DEPENDS gothic-skeleton-lookup-contract USES_TERMINAL)
  add_executable(gothic-instance-storage-contract EXCLUDE_FROM_ALL tests/instance_storage_contract.cpp)
  target_link_libraries(gothic-instance-storage-contract PRIVATE Jivat AiBridge)
  add_custom_target(check-instance-storage
    COMMAND $<TARGET_FILE:gothic-instance-storage-contract>
    DEPENDS gothic-instance-storage-contract USES_TERMINAL)
  # Best-fit coalescing ranges (graphics/rangeallocator.h) and the cluster ids DrawClusters takes from them; CPU only.
  add_executable(gothic-drawclusters-contract EXCLUDE_FROM_ALL tests/drawclusters_contract.cpp)
  target_link_libraries(gothic-drawclusters-contract PRIVATE Jivat AiBridge)
  if(NOT MSVC)
    target_compile_options(gothic-drawclusters-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-drawclusters
    COMMAND $<TARGET_FILE:gothic-drawclusters-contract>
    DEPENDS gothic-drawclusters-contract USES_TERMINAL)
  # The bindless texture slots of DrawBuckets kept across publications (graphics/buckettextures.h) against a full rebuild; CPU only.
  add_executable(gothic-bucket-textures-contract EXCLUDE_FROM_ALL tests/bucket_textures_contract.cpp common/graphics/buckettextures.cpp)
  target_include_directories(gothic-bucket-textures-contract PRIVATE common)
  if(NOT MSVC)
    target_compile_options(gothic-bucket-textures-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-bucket-textures
    COMMAND $<TARGET_FILE:gothic-bucket-textures-contract>
    DEPENDS gothic-bucket-textures-contract USES_TERMINAL)
  # Compact VisualObjects::Object (<= 320 B) and cold side-pool layout (MorphState, DeformState, LevelBandState, TextureOwnerState); platform layer, CPU only.
  add_executable(gothic-visualobject-layout-contract EXCLUDE_FROM_ALL tests/visualobject_layout_contract.cpp)
  target_link_libraries(gothic-visualobject-layout-contract PRIVATE engine-platform)
  target_include_directories(gothic-visualobject-layout-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  if(NOT MSVC)
    target_compile_options(gothic-visualobject-layout-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-visualobject-layout
    COMMAND $<TARGET_FILE:gothic-visualobject-layout-contract>
    DEPENDS gothic-visualobject-layout-contract USES_TERMINAL)

# editor

  add_executable(gothic-npc-deeds-contract EXCLUDE_FROM_ALL tests/npc_deeds_contract.cpp)
  target_include_directories(gothic-npc-deeds-contract PRIVATE common)
  add_custom_target(check-npc-deeds
    COMMAND $<TARGET_FILE:gothic-npc-deeds-contract>
    DEPENDS gothic-npc-deeds-contract USES_TERMINAL)

  add_executable(gothic-navigation-memory-contract EXCLUDE_FROM_ALL tests/navigation_memory_contract.cpp)
  target_link_libraries(gothic-navigation-memory-contract PRIVATE Jivat AiBridge)
  add_custom_target(check-navigation-memory
    COMMAND $<TARGET_FILE:gothic-navigation-memory-contract>
    DEPENDS gothic-navigation-memory-contract USES_TERMINAL)
  add_executable(gothic-navigation-roads-contract EXCLUDE_FROM_ALL
    tests/navigation_roads_contract.cpp common/game/knownroads.cpp)
  target_include_directories(gothic-navigation-roads-contract PRIVATE
    common lib/Tempest/Engine/include lib/Tempest/Engine)
  add_custom_target(check-navigation-roads
    COMMAND $<TARGET_FILE:gothic-navigation-roads-contract>
    DEPENDS gothic-navigation-roads-contract USES_TERMINAL)
  # KnownRoads SegmentCache, SearchScratch, bounded startCandidates & zero-alloc steady-state guidance contract, baseline parity & paired A/B/B/A microbenchmarks; no game data.
  add_executable(gothic-knownroads-perf-contract EXCLUDE_FROM_ALL
    tests/knownroads_perf_contract.cpp common/game/knownroads.cpp)
  target_include_directories(gothic-knownroads-perf-contract PRIVATE
    common lib/Tempest/Engine/include lib/Tempest/Engine)
  if(NOT MSVC)
    target_compile_options(gothic-knownroads-perf-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-knownroads-perf
    COMMAND $<TARGET_FILE:gothic-knownroads-perf-contract>
    DEPENDS gothic-knownroads-perf-contract USES_TERMINAL)
  add_executable(gothic-followtrail-contract EXCLUDE_FROM_ALL
    tests/followtrail_contract.cpp common/game/followtrail.cpp common/game/navigationpassage.cpp)
  target_include_directories(gothic-followtrail-contract PRIVATE
    common lib/Tempest/Engine/include lib/Tempest/Engine)
  if(NOT MSVC)
    target_compile_options(gothic-followtrail-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-followtrail
    COMMAND $<TARGET_FILE:gothic-followtrail-contract>
    DEPENDS gothic-followtrail-contract USES_TERMINAL)

# Modkit Luau runtime (upstream Luau Common, Ast, Bytecode, Compiler, VM) and standalone microbenchmark.
add_subdirectory(lib/luau EXCLUDE_FROM_ALL)
add_executable(gothic-mod-bench EXCLUDE_FROM_ALL tests/mod_bench.cpp)
target_link_libraries(gothic-mod-bench PRIVATE Luau.VM Luau.Compiler)
if(NOT MSVC)
  target_compile_options(gothic-mod-bench PRIVATE -Wall -Wconversion -Werror)
endif()

# Phase 1 modkit foundation contract tests (EntityId, ItemInstanceProps, ContentRegistry, Save v58).
add_executable(gothic-modkit-phase1-contract EXCLUDE_FROM_ALL tests/modkit_phase1_contract.cpp)
target_link_libraries(gothic-modkit-phase1-contract PRIVATE Jivat AiBridge)
if(NOT MSVC)
  target_compile_options(gothic-modkit-phase1-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-phase1
  COMMAND $<TARGET_FILE:gothic-modkit-phase1-contract>
  DEPENDS gothic-modkit-phase1-contract USES_TERMINAL)

# Phase 2/R2 modkit headless runner (SDK export, manifest/data/Luau validator, vertical-slice runner, build-world).
add_executable(gothic-mod-runner EXCLUDE_FROM_ALL tools/mod_runner.cpp tools/mod_upgrade.cpp tools/mod_worldbuilder.cpp)
target_link_libraries(gothic-mod-runner PRIVATE Jivat AiBridge)
target_include_directories(gothic-mod-runner SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
if(NOT MSVC)
  target_compile_options(gothic-mod-runner PRIVATE -Wall -Wconversion -Werror)
endif()

# Phase 2 modkit contract tests (Luau ModHost, 3-mod vertical slice, migrations, hot reload, OOM, live NEWWORLD.ZEN).
add_executable(gothic-modkit-phase2-contract EXCLUDE_FROM_ALL tests/modkit_phase2_contract.cpp)
target_link_libraries(gothic-modkit-phase2-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-modkit-phase2-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-phase2-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-phase2
  COMMAND $<TARGET_FILE:gothic-modkit-phase2-contract>
  DEPENDS gothic-modkit-phase2-contract USES_TERMINAL)

# Phase 3 modkit contract tests (quests, native dialogs at GOTHIC_AI=0, reputation, routines, AI-bridge mod_catalog/mod_fact).
add_executable(gothic-modkit-phase3-contract EXCLUDE_FROM_ALL tests/modkit_phase3_contract.cpp)
target_link_libraries(gothic-modkit-phase3-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-modkit-phase3-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-phase3-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-phase3
  COMMAND $<TARGET_FILE:gothic-modkit-phase3-contract>
  DEPENDS gothic-modkit-phase3-contract USES_TERMINAL)

# Phase 4 modkit contract tests (synchronous <=0.25 ms combat/spell/tooltip hooks, loot.roll, declarative UI panels).
add_executable(gothic-modkit-phase4-contract EXCLUDE_FROM_ALL tests/modkit_phase4_contract.cpp)
target_link_libraries(gothic-modkit-phase4-contract PRIVATE Jivat)
if(JIVAT_ENABLE_NETWORK)
  target_link_libraries(gothic-modkit-phase4-contract PRIVATE jivat-network)
  target_compile_definitions(gothic-modkit-phase4-contract PRIVATE INVENTORY_NETWORK)
endif()
target_compile_definitions(gothic-modkit-phase4-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-phase4-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-phase4
  COMMAND $<TARGET_FILE:gothic-modkit-phase4-contract>
  DEPENDS gothic-modkit-phase4-contract USES_TERMINAL)

# Phase 5A modkit contract tests (JIVAT_MODS_DISABLED, multi-root mod content stack, ParticleContent stack).
add_executable(gothic-modkit-phase5-contract EXCLUDE_FROM_ALL tests/modkit_phase5_contract.cpp)
target_link_libraries(gothic-modkit-phase5-contract PRIVATE Jivat)
if(NOT MSVC)
  target_compile_options(gothic-modkit-phase5-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-phase5
  COMMAND $<TARGET_FILE:gothic-modkit-phase5-contract>
  DEPENDS gothic-modkit-phase5-contract USES_TERMINAL)

# Phase R1 standalone RPG contract (UTF-8 GthFont, kind="game", ModGameRules, --game session & v58 save without Gothic II).
add_executable(gothic-standalone-game-contract EXCLUDE_FROM_ALL tests/standalone_game_contract.cpp)
target_link_libraries(gothic-standalone-game-contract PRIVATE Jivat AiBridge)
target_include_directories(gothic-standalone-game-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
target_compile_definitions(gothic-standalone-game-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-standalone-game-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-standalone-game
  COMMAND $<TARGET_FILE:gothic-standalone-game-contract>
  DEPENDS gothic-standalone-game-contract USES_TERMINAL)

if(JIVAT_ENABLE_NETWORK)
  add_library(jivat-coop-runtime STATIC network/coopruntime.cpp network/coopworld.cpp)
  target_link_libraries(jivat-coop-runtime PRIVATE Jivat AiBridge jivat-network)
  add_executable(jivat-coop network/coopmain.cpp)
  target_link_libraries(jivat-coop PRIVATE jivat-coop-runtime)
  add_executable(jivat-server network/servermain.cpp)
  target_link_libraries(jivat-server PRIVATE jivat-coop-runtime)
  target_include_directories(jivat-server PRIVATE ${PROJECT_SOURCE_DIR}/common)
  if(WIN32)
    target_link_libraries(jivat-coop-runtime PUBLIC shell32)
  endif()
  target_include_directories(jivat-coop-runtime SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  # Reuse the standalone package builder. Its output belongs to this build, never a user save.
  file(GLOB_RECURSE coopInputs CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/../mods/examples/empty_game/*")
  set(coopDir "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
  if(CMAKE_CONFIGURATION_TYPES)
    string(APPEND coopDir "/$<CONFIG>")
  endif()
  add_custom_command(OUTPUT "${coopDir}/coop-game/mod.json"
    COMMAND $<TARGET_FILE:gothic-standalone-game-contract> --write-world "${coopDir}/coop-game"
    COMMAND ${CMAKE_COMMAND} -E touch_nocreate "${coopDir}/coop-game/mod.json"
    DEPENDS gothic-standalone-game-contract ${coopInputs}
    VERBATIM)
  add_custom_target(coop-game-data DEPENDS "${coopDir}/coop-game/mod.json")
  add_dependencies(jivat-coop coop-game-data)
endif()

if(UNIX)
  # Post-load glibc malloc_trim(0) policy, env switches, [loadprobe-malloc] & Gothic::finishLoading contract (zero Gothic II files).
  add_executable(gothic-postload-trim-contract EXCLUDE_FROM_ALL tests/postload_trim_contract.cpp)
  target_link_libraries(gothic-postload-trim-contract PRIVATE Jivat AiBridge)
  target_include_directories(gothic-postload-trim-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  target_compile_definitions(gothic-postload-trim-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
  target_compile_options(gothic-postload-trim-contract PRIVATE -Wall -Wconversion -Werror)
  add_custom_target(check-postload-trim
    COMMAND $<TARGET_FILE:gothic-postload-trim-contract>
    DEPENDS gothic-postload-trim-contract USES_TERMINAL)
endif()

# Npc::ServerDeedState lifecycle, simulation-loss latching & save-invariance contract (zero Gothic II files).
add_executable(gothic-npc-server-deed-contract EXCLUDE_FROM_ALL tests/npc_server_deed_contract.cpp)
target_link_libraries(gothic-npc-server-deed-contract PRIVATE Jivat)
target_compile_definitions(gothic-npc-server-deed-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-npc-server-deed-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-npc-server-deed
  COMMAND $<TARGET_FILE:gothic-npc-server-deed-contract>
  DEPENDS gothic-npc-server-deed-contract USES_TERMINAL)

# WorldObjects::syncDeferredAnimation O(K)/O(1)-empty contract & 10k+ visit-count/timing comparison (zero Gothic II files).
add_executable(gothic-world-deferred-anim-contract EXCLUDE_FROM_ALL tests/world_deferred_anim_contract.cpp)
target_link_libraries(gothic-world-deferred-anim-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-world-deferred-anim-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-world-deferred-anim-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-world-deferred-anim
  COMMAND $<TARGET_FILE:gothic-world-deferred-anim-contract>
  DEPENDS gothic-world-deferred-anim-contract USES_TERMINAL)

# Flat NpcCellMap, intrusive DenseNpcSet tracking sets, updateSimTiers npcBodyCandidates gating & detectNpc scratch reuse (zero Gothic II files).
add_executable(gothic-world-npccells-contract EXCLUDE_FROM_ALL tests/world_npccells_contract.cpp)
target_link_libraries(gothic-world-npccells-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-world-npccells-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-world-npccells-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-world-npccells
  COMMAND $<TARGET_FILE:gothic-world-npccells-contract>
  DEPENDS gothic-world-npccells-contract USES_TERMINAL)

# WorldSound::tick() / execTriggerEvent() / Sound::Sound() active-slot & zero-alloc contract + 4k benchmarks (zero Gothic II files).
add_executable(gothic-world-sound-contract EXCLUDE_FROM_ALL tests/world_sound_contract.cpp)
target_link_libraries(gothic-world-sound-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-world-sound-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-world-sound-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-world-sound
  COMMAND $<TARGET_FILE:gothic-world-sound-contract>
  DEPENDS gothic-world-sound-contract USES_TERMINAL)

# WorldObjects::npcId save-only index contract, equivalence check & small/1k/10k benchmarks (zero Gothic II files).
add_executable(gothic-world-npcid-contract EXCLUDE_FROM_ALL tests/world_npcid_contract.cpp)
target_link_libraries(gothic-world-npcid-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-world-npcid-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-world-npcid-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-world-npcid
  COMMAND $<TARGET_FILE:gothic-world-npcid-contract>
  DEPENDS gothic-world-npcid-contract USES_TERMINAL)

# The world's list of dead NPCs against a scan of every NPC: deaths, sweeps of bodies and blood, save and load (zero Gothic II files).
add_executable(gothic-world-dead-npcs-contract EXCLUDE_FROM_ALL tests/world_dead_npcs_contract.cpp)
target_link_libraries(gothic-world-dead-npcs-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-world-dead-npcs-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-world-dead-npcs-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-world-dead-npcs
  COMMAND $<TARGET_FILE:gothic-world-dead-npcs-contract>
  DEPENDS gothic-world-dead-npcs-contract USES_TERMINAL)

# WorldObjects::mobsiId save-only index & nullptr fast-path contract, parity check & 64/1k/10k benchmarks (zero Gothic II files).
add_executable(gothic-world-mobsiid-contract EXCLUDE_FROM_ALL tests/world_mobsiid_contract.cpp)
target_link_libraries(gothic-world-mobsiid-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-world-mobsiid-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-world-mobsiid-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-world-mobsiid
  COMMAND $<TARGET_FILE:gothic-world-mobsiid-contract>
  DEPENDS gothic-world-mobsiid-contract USES_TERMINAL)

# WorldObjects::itmId, SaveItemRecordIndex, InteractivesByTagIndex (hasItems), and O(1) untrackUnenabledNonPlacedItem contract, parity & 5k/2k benchmarks (zero Gothic II files).
add_executable(gothic-world-itmid-contract EXCLUDE_FROM_ALL tests/world_itmid_contract.cpp)
target_link_libraries(gothic-world-itmid-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-world-itmid-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-world-itmid-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-world-itmid
  COMMAND $<TARGET_FILE:gothic-world-itmid-contract>
  DEPENDS gothic-world-itmid-contract USES_TERMINAL)

# WorldObjects::setMobState / resetPositionToTA indexed dispatch & Interactive::schemeName cache contract (zero Gothic II files).
add_executable(gothic-world-mobstate-contract EXCLUDE_FROM_ALL tests/world_mobstate_contract.cpp)
target_link_libraries(gothic-world-mobstate-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-world-mobstate-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-world-mobstate-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-world-mobstate
  COMMAND $<TARGET_FILE:gothic-world-mobstate-contract>
  DEPENDS gothic-world-mobstate-contract USES_TERMINAL)

# ContentRegistry::findMobPlacement / isFieldPatched & WorldObjects::ChestPlacementIndex contract (zero Gothic II files).
add_executable(gothic-interactive-load-contract EXCLUDE_FROM_ALL tests/interactive_load_contract.cpp)
target_link_libraries(gothic-interactive-load-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-interactive-load-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-interactive-load-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-interactive-load
  COMMAND $<TARGET_FILE:gothic-interactive-load-contract>
  DEPENDS gothic-interactive-load-contract USES_TERMINAL)

# MobReservations O(1) lookup/waiter index & single-pass Interactive::isAvailable() contract (zero Gothic II files).
add_executable(gothic-world-mobreservations-contract EXCLUDE_FROM_ALL tests/world_mobreservations_contract.cpp)
target_link_libraries(gothic-world-mobreservations-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-world-mobreservations-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-world-mobreservations-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-world-mobreservations
  COMMAND $<TARGET_FILE:gothic-world-mobreservations-contract>
  DEPENDS gothic-world-mobreservations-contract USES_TERMINAL)

# WorldObjects::onItemRemoved O(K)/O(1)-empty tracked-NPC contract & small/10k+ CI benchmark (zero Gothic II files).
add_executable(gothic-world-item-removed-contract EXCLUDE_FROM_ALL tests/world_item_removed_contract.cpp)
target_link_libraries(gothic-world-item-removed-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-world-item-removed-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-world-item-removed-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-world-item-removed
  COMMAND $<TARGET_FILE:gothic-world-item-removed-contract>
  DEPENDS gothic-world-item-removed-contract USES_TERMINAL)

# WorldObjects::loadPlacedItems temporary index contract, error-preservation & paired benchmarks (zero Gothic II files).
add_executable(gothic-world-placed-items-load-contract EXCLUDE_FROM_ALL tests/world_placed_items_load_contract.cpp)
target_link_libraries(gothic-world-placed-items-load-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-world-placed-items-load-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-world-placed-items-load-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-world-placed-items-load
  COMMAND $<TARGET_FILE:gothic-world-placed-items-load-contract>
  DEPENDS gothic-world-placed-items-load-contract USES_TERMINAL)

# WorldObjects::takeItem slot-indexed itemArr lookup contract & 1k/10k paired CI benchmarks (zero Gothic II files).
add_executable(gothic-world-take-item-contract EXCLUDE_FROM_ALL tests/world_take_item_contract.cpp)
target_link_libraries(gothic-world-take-item-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-world-take-item-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-world-take-item-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-world-take-item
  COMMAND $<TARGET_FILE:gothic-world-take-item-contract>
  DEPENDS gothic-world-take-item-contract USES_TERMINAL)

# BaseSpaceIndex::buildIndex() nth_element KD-tree contract, consumer audit & 1k/10k paired CI benchmarks (zero Gothic II files).
add_executable(gothic-world-spaceindex-contract EXCLUDE_FROM_ALL tests/world_spaceindex_contract.cpp)
target_link_libraries(gothic-world-spaceindex-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-world-spaceindex-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-world-spaceindex-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-world-spaceindex
  COMMAND $<TARGET_FILE:gothic-world-spaceindex-contract>
  DEPENDS gothic-world-spaceindex-contract USES_TERMINAL)

# Lazy Inventory::EquipState & ExtraSlots: footprint, 0-alloc empty/container/unequipped/monster invariants, move safety, save parity & 1k/10k benchmarks; no Gothic II data.
add_executable(gothic-inventory-lazy-contract EXCLUDE_FROM_ALL tests/inventory_lazy_contract.cpp)
target_link_libraries(gothic-inventory-lazy-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-inventory-lazy-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-inventory-lazy-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-inventory-lazy
  COMMAND $<TARGET_FILE:gothic-inventory-lazy-contract>
  DEPENDS gothic-inventory-lazy-contract USES_TERMINAL)

# Lazy MoveAlgo::TraversalState & unified BumpReachState footprint, zero-alloc, save/load & paired A/B/B/A benchmark contract (zero Gothic II files).
add_executable(gothic-movealgo-lazy-contract EXCLUDE_FROM_ALL tests/movealgo_lazy_contract.cpp)
target_link_libraries(gothic-movealgo-lazy-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-movealgo-lazy-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-movealgo-lazy-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-movealgo-lazy
  COMMAND $<TARGET_FILE:gothic-movealgo-lazy-contract>
  DEPENDS gothic-movealgo-lazy-contract USES_TERMINAL)

# A climb of the player when its support or its landing changes on the way (zero Gothic II files).
add_executable(gothic-traversal-interrupt-contract EXCLUDE_FROM_ALL tests/traversal_interrupt_contract.cpp)
target_link_libraries(gothic-traversal-interrupt-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-traversal-interrupt-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-traversal-interrupt-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-traversal-interrupt
  COMMAND $<TARGET_FILE:gothic-traversal-interrupt-contract>
  DEPENDS gothic-traversal-interrupt-contract USES_TERMINAL)

# WayMatrix & WayPath indexing, query parity, single-alloc path reconstruction & 1k/5k/10k paired CI benchmarks (zero Gothic II files).
add_executable(gothic-world-waymatrix-contract EXCLUDE_FROM_ALL tests/world_waymatrix_contract.cpp)
target_link_libraries(gothic-world-waymatrix-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-world-waymatrix-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-world-waymatrix-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-world-waymatrix
  COMMAND $<TARGET_FILE:gothic-world-waymatrix-contract>
  DEPENDS gothic-world-waymatrix-contract USES_TERMINAL)

# NpcLogicalState compact layout, SpeedMap, admit() fast-path, settled() ordering, single-pass scheduleLayer() parity & 1k/10k benchmarks (zero Gothic II files).
add_executable(gothic-npc-logical-state-contract EXCLUDE_FROM_ALL tests/npc_logical_state_contract.cpp)
target_link_libraries(gothic-npc-logical-state-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-npc-logical-state-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-npc-logical-state-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-npc-logical-state
  COMMAND $<TARGET_FILE:gothic-npc-logical-state-contract>
  DEPENDS gothic-npc-logical-state-contract USES_TERMINAL)

# Copy-on-Write NpcInstance templates & shared Npc::routines tables: pointer reuse, non-detaching hot paths, isolation, save/load parity, resetPositionToTA & 1k footprint proof (zero Gothic II files).
add_executable(gothic-npc-instance-cow-contract EXCLUDE_FROM_ALL tests/npc_instance_cow_contract.cpp)
target_link_libraries(gothic-npc-instance-cow-contract PRIVATE Jivat AiBridge)
target_include_directories(gothic-npc-instance-cow-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
target_compile_definitions(gothic-npc-instance-cow-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-npc-instance-cow-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-npc-instance-cow
  COMMAND $<TARGET_FILE:gothic-npc-instance-cow-contract>
  DEPENDS gothic-npc-instance-cow-contract USES_TERMINAL)

# The meaning of NPC states by id, and no search by name or getenv in the NPC tick and pose update (zero Gothic II files).
add_executable(gothic-hot-path-contract EXCLUDE_FROM_ALL tests/hot_path_contract.cpp)
target_link_libraries(gothic-hot-path-contract PRIVATE Jivat AiBridge)
target_compile_definitions(gothic-hot-path-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-hot-path-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-hot-path
  COMMAND $<TARGET_FILE:gothic-hot-path-contract>
  DEPENDS gothic-hot-path-contract USES_TERMINAL)

# Phase R2 SDK v2.0 & build-world contract (5 schemas, v2 queries/tx/events/hooks, GLB->chunks/Jolt/Recast navmesh.bin, live --game).
add_executable(gothic-modkit-v2-contract EXCLUDE_FROM_ALL tests/modkit_v2_contract.cpp tools/mod_worldbuilder.cpp)
target_link_libraries(gothic-modkit-v2-contract PRIVATE Jivat)
target_include_directories(gothic-modkit-v2-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gothic-modkit-v2-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
target_compile_definitions(gothic-modkit-v2-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-v2-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-v2
  COMMAND $<TARGET_FILE:gothic-modkit-v2-contract>
  DEPENDS gothic-modkit-v2-contract USES_TERMINAL)

# Track 3C Luau status.* API + SimEventBus bridge contract (0 Gothic II files).
add_executable(gothic-modkit-status-contract EXCLUDE_FROM_ALL tests/modkit_status_contract.cpp)
target_link_libraries(gothic-modkit-status-contract PRIVATE Jivat)
target_include_directories(gothic-modkit-status-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
if(NOT MSVC)
  target_compile_options(gothic-modkit-status-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-status
  COMMAND $<TARGET_FILE:gothic-modkit-status-contract>
  DEPENDS gothic-modkit-status-contract USES_TERMINAL)

# Phase R4 playable standalone vertical-slice contract (ashvale_demo: 0 Gothic II files, navmesh, both endings, v58 save).
add_executable(gothic-ashvale-demo-contract EXCLUDE_FROM_ALL tests/ashvale_demo_contract.cpp tools/mod_worldbuilder.cpp)
target_link_libraries(gothic-ashvale-demo-contract PRIVATE Jivat)
target_include_directories(gothic-ashvale-demo-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gothic-ashvale-demo-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
target_compile_definitions(gothic-ashvale-demo-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-ashvale-demo-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-ashvale-demo
  COMMAND $<TARGET_FILE:gothic-ashvale-demo-contract>
  DEPENDS gothic-ashvale-demo-contract USES_TERMINAL)

# Native glTF 2.0 skins + animations & BoneRole / SkeletonProfile unit tests.
add_executable(gothic-gltf-skin-test EXCLUDE_FROM_ALL tests/gltf_skin_test.cpp)
target_link_libraries(gothic-gltf-skin-test PRIVATE engine-platform)
target_include_directories(gothic-gltf-skin-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
target_compile_definitions(gothic-gltf-skin-test PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-gltf-skin-test PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-gltf-skin
  COMMAND $<TARGET_FILE:gothic-gltf-skin-test>
  DEPENDS gothic-gltf-skin-test USES_TERMINAL)

# Native X-SOMA animation sidecar migration contract (M0: V1-V7, synthetic assets only, no Gothic base).
add_executable(gothic-xsoma-anim-migration-test EXCLUDE_FROM_ALL tests/xsoma_anim_migration_test.cpp)
target_link_libraries(gothic-xsoma-anim-migration-test PRIVATE Jivat AiBridge)
target_include_directories(gothic-xsoma-anim-migration-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
target_compile_definitions(gothic-xsoma-anim-migration-test PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-xsoma-anim-migration-test PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-xsoma-anim-migration
  COMMAND $<TARGET_FILE:gothic-xsoma-anim-migration-test>
  DEPENDS gothic-xsoma-anim-migration-test USES_TERMINAL)

# Phase M1 modkit asset independence contract (sounds, music, VFX, particles, cameras, FightAi, fonts, video, anim overrides).
add_executable(gothic-modkit-assets-contract EXCLUDE_FROM_ALL tests/modkit_assets_contract.cpp)
target_link_libraries(gothic-modkit-assets-contract PRIVATE Jivat)
target_include_directories(gothic-modkit-assets-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gothic-modkit-assets-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
target_compile_definitions(gothic-modkit-assets-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-assets-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-assets
  COMMAND $<TARGET_FILE:gothic-modkit-assets-contract>
  DEPENDS gothic-modkit-assets-contract USES_TERMINAL)

# Phase M2 universal patches/*.json, base_gothic root package & v57-v59 save compatibility contract.
add_executable(gothic-modkit-patches-contract EXCLUDE_FROM_ALL tests/modkit_patches_contract.cpp tests/modkit_patches_relocation_contract.cpp)
target_link_libraries(gothic-modkit-patches-contract PRIVATE Jivat AiBridge)
target_include_directories(gothic-modkit-patches-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gothic-modkit-patches-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
target_compile_definitions(gothic-modkit-patches-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-patches-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-patches
  COMMAND $<TARGET_FILE:gothic-modkit-patches-contract>
  DEPENDS gothic-modkit-patches-contract USES_TERMINAL)

# Phase M3 declarative UI, theming & MENU.DAT removal contract.
add_executable(gothic-modkit-ui-contract EXCLUDE_FROM_ALL tests/modkit_ui_contract.cpp)
target_link_libraries(gothic-modkit-ui-contract PRIVATE Jivat AiBridge)
target_include_directories(gothic-modkit-ui-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(gothic-modkit-ui-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-ui-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-ui
  COMMAND $<TARGET_FILE:gothic-modkit-ui-contract>
  DEPENDS gothic-modkit-ui-contract USES_TERMINAL)

# Phase M4 decoupled ai_bridge <-> rpg contract (bridge -> gothic = 0, ModBridge, IStoryScriptHost, AiBridge lifecycle).
add_executable(gothic-ai-bridge-contract EXCLUDE_FROM_ALL tests/ai_bridge_contract.cpp tools/mod_worldbuilder.cpp)
target_link_libraries(gothic-ai-bridge-contract PRIVATE Jivat AiBridge)
target_include_directories(gothic-ai-bridge-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gothic-ai-bridge-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
target_compile_definitions(gothic-ai-bridge-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-ai-bridge-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-ai-bridge
  COMMAND $<TARGET_FILE:gothic-ai-bridge-contract>
  DEPENDS gothic-ai-bridge-contract USES_TERMINAL)

# Standalone pure-C++ ai_bridge logic contracts (no game data, no GPU).
add_executable(gothic-ai-chesttake-contract EXCLUDE_FROM_ALL ai_bridge/tests/chesttake_contract.cpp)
target_include_directories(gothic-ai-chesttake-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/ai_bridge)
add_executable(gothic-ai-knockout-contract EXCLUDE_FROM_ALL ai_bridge/tests/knockout_contract.cpp)
target_include_directories(gothic-ai-knockout-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/ai_bridge)
add_executable(gothic-ai-stuckprogress-contract EXCLUDE_FROM_ALL ai_bridge/tests/stuckprogress_contract.cpp)
add_executable(gothic-ai-chronicle-contract EXCLUDE_FROM_ALL
  ai_bridge/tests/chronicle_contract.cpp
  ai_bridge/chronicledata.cpp)
target_include_directories(gothic-ai-chronicle-contract PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/ai_bridge
  ${CMAKE_CURRENT_SOURCE_DIR}/common)
target_include_directories(gothic-ai-chronicle-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
if(NOT MSVC)
  foreach(ai_unit_target
      gothic-ai-chesttake-contract
      gothic-ai-knockout-contract
      gothic-ai-stuckprogress-contract
      gothic-ai-chronicle-contract)
    target_compile_options(${ai_unit_target} PRIVATE -Wall -Wconversion -Werror)
  endforeach()
endif()

# installation
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ModkitM5aTests.cmake")
  include(cmake/ModkitM5aTests.cmake)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ModkitM5bTests.cmake")
  include(cmake/ModkitM5bTests.cmake)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ModkitM5cTests.cmake")
  include(cmake/ModkitM5cTests.cmake)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ModkitM5dTests.cmake")
  include(cmake/ModkitM5dTests.cmake)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ModkitM6aTests.cmake")
  include(cmake/ModkitM6aTests.cmake)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ModkitM6cTests.cmake")
  include(cmake/ModkitM6cTests.cmake)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ModkitM6eTests.cmake")
  include(cmake/ModkitM6eTests.cmake)
endif()
include(cmake/ModkitUpgradeTests.cmake)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ModkitM7Tests.cmake")
  include(cmake/ModkitM7Tests.cmake)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ModkitM8Tests.cmake")
  include(cmake/ModkitM8Tests.cmake)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ModkitWaterTests.cmake")
  include(cmake/ModkitWaterTests.cmake)
endif()

install(TARGETS Gothic2Notr DESTINATION bin)
install(FILES LICENSE THIRD_PARTY_NOTICES.md DESTINATION share/licenses/Jivat)
if(JIVAT_BUILD_TOOLS)
  install(FILES ../converters/zengin/vendor/ZenKit/license.md
    DESTINATION share/licenses/converters/zengin/vendor/ZenKit)
  install(FILES ../converters/zengin/vendor/ZenKit/vendor/libsquish/LICENSE.txt
    DESTINATION share/licenses/converters/zengin/vendor/ZenKit/vendor/libsquish)
endif()
install(FILES "${engine_font_dir}/OFL.txt" DESTINATION share/licenses/Jivat/ptserif)
install(FILES common/utils/Unicode-LICENSE.txt DESTINATION share/licenses/Jivat/unicode)
install(FILES "$<TARGET_FILE_DIR:Gothic2Notr>/native-catalog-version.txt" DESTINATION bin)

include(cmake/ZenKitGuard.cmake)
include(cmake/EngineLayerGuard.cmake)
include(cmake/EnginePlatform.cmake)
# Society and Modkit Luau runtime belong to the RPG layer and the platform must not inherit them.
include(cmake/EngineRpg.cmake)
if(TEMPEST_BUILD_AUDIO)
  add_subdirectory(lib/opus)
  if(TARGET engine-rpg)
    target_link_libraries(engine-rpg PRIVATE music-opus)
  else()
    target_link_libraries(Jivat music-opus)
  endif()
endif()
include(cmake/Island.cmake)
