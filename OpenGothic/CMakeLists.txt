cmake_minimum_required(VERSION 3.20)

project(OpenGothic LANGUAGES C CXX)

# Whole-program link-time optimization. GCC -flto / Clang ThinLTO; off by default so
# untested platforms and fast Debug iteration are unaffected. The perf stand and the
# Linux release build enable it. OpenAL Soft is excluded (its SIMD mixer miscompiles
# under GCC LTO — heap corruption in MixHrtfBlend/Voice::mix at startup).
option(OPENGOTHIC_ENABLE_LTO "Link-time optimization for Release/RelWithDebInfo" OFF)
if(OPENGOTHIC_ENABLE_LTO)
  include(CheckIPOSupported)
  check_ipo_supported(RESULT OPENGOTHIC_IPO_SUPPORTED OUTPUT OPENGOTHIC_IPO_ERROR)
  if(OPENGOTHIC_IPO_SUPPORTED)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO ON)
  else()
    message(WARNING "LTO requested but not supported: ${OPENGOTHIC_IPO_ERROR}")
  endif()
endif()
include(cmake/CompilerCache.cmake)
set(CMAKE_CXX_STANDARD 20)
set(BUILD_SHARED_LIBS OFF)

option(OPENGOTHIC_ENABLE_FRAME_PROFILE "Compile opt-in frame profiling diagnostics" OFF)
option(OPENGOTHIC_ENABLE_APP_CADENCE "Compile the normal-game death cadence benchmark" OFF)
if(OPENGOTHIC_LEGACY_DAEDALUS)
  message(FATAL_ERROR "The game no longer supports the Daedalus runtime. Clear OPENGOTHIC_LEGACY_DAEDALUS and use a prepared game base.")
endif()

set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/opengothic)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/opengothic)
set(CMAKE_DEBUG_POSTFIX "")
set(CMAKE_RELWITHDEBINFO_POSTFIX "")
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_SKIP_RPATH ON)

add_library(${PROJECT_NAME} STATIC)
if(OPENGOTHIC_ENABLE_FRAME_PROFILE)
  target_compile_definitions(${PROJECT_NAME} PUBLIC OPENGOTHIC_ENABLE_FRAME_PROFILE=1)
endif()
if(OPENGOTHIC_ENABLE_APP_CADENCE)
  target_compile_definitions(${PROJECT_NAME} PUBLIC OPENGOTHIC_ENABLE_APP_CADENCE=1)
endif()
add_executable(Gothic2Notr)
target_compile_definitions(${PROJECT_NAME} PRIVATE GOTHIC_NATIVE_V3=1)
target_compile_definitions(Gothic2Notr PRIVATE GOTHIC_NATIVE_V3=1)

set(nativeCatalogHeader "${PROJECT_SOURCE_DIR}/common/game/definitions/nativebasecatalog.h")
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

## OpenGothic

# sources
file(GLOB_RECURSE OPENGOTHIC_SOURCES "common/*.h" "common/*.cpp")
foreach(source zenkitlog daedalus/vm daedalus/vm_bytecode daedalus/script daedalus/classes baseidentity basestoreimport sha256 baseimport basesources import/npcsnapshot import/itemdefinitions itemdefinitions import/routinedefinitions routinedefinitions import/npcdefinitions npcdefinitions import/placementdefinitions placementdefinitions import/activitydefinitions activitydefinitions worldchunks worldchunksruntime worldchunkmanifest worldchunkbinary worldchunkindex worldchunkcook worldchunkassemble worldchunkcookedsource worldchunkcatalogue worldfartilebundle worldfartilebuild physics/worldcloth physics/worldclothbundle physics/worldcollisionmesh physics/worldcollisionbundle physics/worldcollisionbuild worlddata modeldata fontdata programdata import/programcodec outputunits audiodata basemesh gothicglb gltfmesh asset/fromzenkit asset/worldfromzenkit asset/modelfromzenkit asset/programfromzenkit
               utils/fileutil dmusic/sourcefile dmusic/riff dmusic/segment dmusic/track dmusic/style dmusic/band
               dmusic/reference dmusic/info dmusic/pattern musicdata dmusic/musicrecord dmusic/dlscollection dmusic/wave dmusic/soundfont
               dmusic/hydra dmusic/directmusic dmusic/directmusicimport dmusic/dlsruntime dmusic/dxmusicsource dmusic/mixer dmusic/music dmusic/patternlist dmusic/styleruntime dmusic/waveruntime
               import/musicrender import/basegothicexport import/basegothic_ui import/basegothic_ai import/basegothic_effects import/basegothic_rules import/basegothic_routines import/basegothic_story
               videodata videoimport bink/video bink/frame)
  list(REMOVE_ITEM OPENGOTHIC_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/common/${source}.cpp")
endforeach()
list(REMOVE_ITEM OPENGOTHIC_SOURCES
  "${CMAKE_CURRENT_SOURCE_DIR}/common/graphics/mesh/clusterlod.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/graphics/mesh/clusterpages.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/graphics/mesh/clustervoxels.cpp")
list(REMOVE_ITEM OPENGOTHIC_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/common/npchelperdefinitions.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/asset/npchelperdefinitions.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/common/import/npchelperdefinitions.cpp")
list(REMOVE_ITEM OPENGOTHIC_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/common/game/definitions/fightdefinitiondata.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/import/fightdefinitions.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/import/gameplaydefinitions.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/game/definitions/dialoginfodata.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/game/definitions/questclosuredata.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/import/questclosuredata.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/import/dialoginfodata.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/game/definitions/npcworlddata.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/import/npcworlddata.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/game/definitions/tradeinventorydata.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/import/tradeinventorydata.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/game/definitions/menudefinitions.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/import/menudefinitions.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/game/definitions/cameradefinitiondata.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/import/cameradefinitions.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/game/definitions/sfxdefinitiondata.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/import/sfxdefinitions.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/game/definitions/musicdefinitiondata.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/import/musicthemedefinitions.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/game/definitions/effectdefinitiondata.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/import/effectdefinitions.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/game/definitions/stockstoryprograms.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/game/definitions/deathtrophydefinitions.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/import/deathtrophydefinitions.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/game/definitions/symbolcatalog.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/game/definitions/runtimebindings.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/game/definitions/baseprogram.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/game/definitions/definitiontypes.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/game/placementdefinitionruntime.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/import/stockstoryprograms.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/import/storygraph.cpp")
list(REMOVE_ITEM OPENGOTHIC_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/common/meshclusterlod.cpp")
if(NOT OPENGOTHIC_ENABLE_FRAME_PROFILE)
  list(REMOVE_ITEM OPENGOTHIC_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/common/frameprofile.cpp")
endif()
if(NOT OPENGOTHIC_ENABLE_APP_CADENCE)
  list(REMOVE_ITEM OPENGOTHIC_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/common/appcadence.cpp")
endif()
# The runner and the game use the same independent simulation library.
list(FILTER OPENGOTHIC_SOURCES EXCLUDE REGEX "/common/society/")
add_subdirectory(common/society)

# The society world export is read by the bench command `society export` (engine library) and by the
# runner's --society-export; compile it once into the library.
list(APPEND OPENGOTHIC_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/game/societyexport.cpp")
target_sources(${PROJECT_NAME} PRIVATE ${OPENGOTHIC_SOURCES} ${ObjCSOURCES})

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

# ZenKit
set(BUILD_SQUISH_WITH_SSE2     OFF CACHE INTERNAL "")
set(ZK_ENABLE_ASAN             OFF CACHE INTERNAL "")
set(ZK_ENABLE_DEPRECATION      OFF CACHE INTERNAL "")

add_subdirectory(lib/ZenKit)

# dmusic (import-only: excluded from game runtime)
set(DM_BUILD_STATIC            ON  CACHE INTERNAL "")
set(DM_ENABLE_ASAN             OFF CACHE INTERNAL "")

add_subdirectory(lib/dmusic EXCLUDE_FROM_ALL)

# Rapidjson
include_directories(lib/rapidjson/include)
target_include_directories(${PROJECT_NAME} SYSTEM PRIVATE lib/rapidjson/include)

# Tempest
if(WIN32 AND NOT OPENGOTHIC_ENABLE_FRAME_PROFILE)
  set(TEMPEST_BUILD_SHARED ON  CACHE INTERNAL "")
else()
  set(TEMPEST_BUILD_SHARED OFF CACHE INTERNAL "")
endif()
add_subdirectory(lib/Tempest/Engine)
if(OPENGOTHIC_ENABLE_FRAME_PROFILE)
  target_compile_definitions(Tempest PRIVATE OPENGOTHIC_ENABLE_FRAME_PROFILE=1)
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
include_directories(lib/miniz)
add_definitions(-DMINIZ_NO_STDIO)
add_library(miniz STATIC EXCLUDE_FROM_ALL "lib/miniz/miniz.h" "lib/miniz/miniz.c")
target_link_libraries(${PROJECT_NAME} miniz)
include(cmake/BaseImport.cmake)
# Generate typed StoryGraph access from the field names already bound for imported content.
set(STORY_CLASSES_FILE "${CMAKE_CURRENT_SOURCE_DIR}/common/daedalus/classes.cpp")
set(STORY_FOCUS_FILE "${CMAKE_CURRENT_SOURCE_DIR}/common/world/records/focusrecord.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${STORY_CLASSES_FILE}" "${STORY_FOCUS_FILE}")
file(READ "${STORY_CLASSES_FILE}" STORY_CLASS_BINDINGS)
file(READ "${STORY_FOCUS_FILE}" STORY_FOCUS_BINDINGS)
set(STORY_RECORD_FIELDS "")
function(story_record_fields record class binding_type)
  string(REGEX MATCHALL "member(<${binding_type}>)?\\(\"${class}\\.[^\"]+\", &${binding_type}::[A-Za-z0-9_]+\\)"
    STORY_FIELDS "${STORY_CLASS_BINDINGS}${STORY_FOCUS_BINDINGS}")
  if(NOT STORY_FIELDS)
    message(FATAL_ERROR "StoryGraph: no generated fields for ${class}")
  endif()
  string(APPEND STORY_RECORD_FIELDS "constexpr std::string_view recordPrefix(${record}*) { return \"${class}.\"; }\n")
  string(APPEND STORY_RECORD_FIELDS "template<class F> void recordFields(${record}*, F visit) {\n")
  foreach(STORY_FIELD IN LISTS STORY_FIELDS)
    string(REGEX MATCH "\"${class}\\.([^\"]+)\", &${binding_type}::([A-Za-z0-9_]+)" STORY_BINDING "${STORY_FIELD}")
    string(APPEND STORY_RECORD_FIELDS "  visit.template operator()<&${record}::${CMAKE_MATCH_2}>(\"${CMAKE_MATCH_1}\");\n")
  endforeach()
  string(APPEND STORY_RECORD_FIELDS "}\n")
  set(STORY_RECORD_FIELDS "${STORY_RECORD_FIELDS}" PARENT_SCOPE)
endfunction()
story_record_fields(NpcRecord C_NPC INpc)
story_record_fields(ItemRecord C_ITEM IItem)
story_record_fields(daedalus::IInfo C_INFO IInfo)
story_record_fields(FocusRecord C_FOCUS FocusRecord)
story_record_fields(MenuDefinitions::MenuItem C_MENU_ITEM IMenuItem)
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/storyrecordfields.h" CONTENT "@STORY_RECORD_FIELDS@" @ONLY)
# Runtime manifest reading, cooked chunks, world cloth and the MSVC flag: one list for every build with the base.
include(cmake/BaseRuntime.cmake)
include(cmake/VideoImport.cmake)
# The wind fade's distance intervals against the full fadeBound, without a game, base or GPU.
add_executable(gothic-fade-interval-test EXCLUDE_FROM_ALL tests/fade_interval_test.cpp)
target_include_directories(gothic-fade-interval-test PRIVATE common)
if(NOT MSVC)
  target_compile_options(gothic-fade-interval-test PRIVATE -Wall -Wconversion -Werror -ffp-contract=off)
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
# Only import tools and explicit comparison contracts link Daedalus.
add_subdirectory(common/daedalus EXCLUDE_FROM_ALL)
target_link_libraries(${PROJECT_NAME} gothic-base-runtime gothic-video-runtime)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/convert/CMakeLists.txt")
  add_subdirectory(../scripts/convert content-convert)
  add_dependencies(Gothic2Notr content-convert)
else()
  message(STATUS "content-convert is not built: scripts/convert is not available")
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
set(OPENGOTHIC_JOLT_X86 "portable" CACHE STRING "Jolt x86 instruction sets: portable or x86-64-v3")
set_property(CACHE OPENGOTHIC_JOLT_X86 PROPERTY STRINGS portable x86-64-v3)
if(OPENGOTHIC_JOLT_X86 STREQUAL "x86-64-v3")
  set(JOLT_X86_ENABLED SSE4_1 SSE4_2 AVX AVX2 LZCNT TZCNT F16C)
elseif(OPENGOTHIC_JOLT_X86 STREQUAL "portable")
  set(JOLT_X86_ENABLED "")
else()
  message(FATAL_ERROR "OPENGOTHIC_JOLT_X86 must be portable or x86-64-v3")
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
if(XCODE AND OPENGOTHIC_JOLT_X86 STREQUAL "portable")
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
        ${CMAKE_CURRENT_BINARY_DIR}/opengothic/Gothic2Notr.bat)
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
target_link_libraries(Gothic2Notr PRIVATE OpenGothic)

# The authored game runs StoryGraph even when the networking bridge is disabled.
set(STORYGRAPH_TOOL OFF CACHE BOOL "" FORCE)
add_subdirectory(ai_bridge/storygraph)
target_link_libraries(${PROJECT_NAME} StoryGraphRuntime)

# external AI control bridge (fork-specific, see ai_bridge/)
add_subdirectory(ai_bridge)
target_link_libraries(Gothic2Notr PRIVATE AiBridge)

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
target_link_libraries(gothic-vis-voxel-gpu-test PRIVATE OpenGothic)
target_include_directories(gothic-vis-voxel-gpu-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
if(NOT MSVC)
  target_compile_options(gothic-vis-voxel-gpu-test PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-vis-voxel-gpu
  COMMAND $<TARGET_FILE:gothic-vis-voxel-gpu-test>
  COMMAND $<TARGET_FILE:gothic-vis-voxel-gpu-test> --check-switch voxels-off
  COMMAND $<TARGET_FILE:gothic-vis-voxel-gpu-test> --check-switch sw-off
  DEPENDS gothic-vis-voxel-gpu-test USES_TERMINAL)

# Uses the shared engine/CPU simulation without constructing a window or graphics/audio device.
if(UNIX)
  add_executable(gothic-body-runner game/bodyrunner.cpp)
  target_compile_definitions(gothic-body-runner PRIVATE GOTHIC_NATIVE_V3=1)
  target_link_libraries(gothic-body-runner PRIVATE OpenGothic AiBridge)
  # Pure production resolver/command gates: no assets, simulation or rendering device.
  add_executable(gothic-body-resolver-test tests/body_resolver_test.cpp)
  target_link_libraries(gothic-body-resolver-test PRIVATE OpenGothic AiBridge)
  add_executable(gothic-npc-day-contract tests/npc_day_contract.cpp common/game/gamescript_daystats.cpp)
  target_link_libraries(gothic-npc-day-contract PRIVATE OpenGothic AiBridge StoryGraph gothic-daedalus)
  target_include_directories(gothic-npc-day-contract SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
  # Real NPC/world fixture for growing and shrinking the live observation subscription.
  add_executable(gothic-body-watch-test tests/body_watch_test.cpp)
  target_link_libraries(gothic-body-watch-test PRIVATE OpenGothic AiBridge)
  target_include_directories(gothic-body-watch-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
  target_compile_options(gothic-body-watch-test PRIVATE -Wall -Wconversion -Werror)
  # The worker pool (utils/workers): OPENGOTHIC_WORKERS_GRAIN, short arrays on the caller, the serial mode; a process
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
  add_executable(gothic-mechanics-contract EXCLUDE_FROM_ALL tests/mechanics_contract.cpp
    common/world/simscheduler.cpp common/world/simeventbus.cpp common/world/statuseffects.cpp)
  target_include_directories(gothic-mechanics-contract PRIVATE common)
  target_compile_options(gothic-mechanics-contract PRIVATE -Wall -Wconversion -Werror)
  # Flat Society::PlaceIndex parity fuzz & farm-chair stress benchmark; no game data.
  add_executable(gothic-placeindex-contract EXCLUDE_FROM_ALL tests/placeindex_contract.cpp)
  target_link_libraries(gothic-placeindex-contract PRIVATE society-core)
  target_compile_options(gothic-placeindex-contract PRIVATE -Wall -Wconversion -Werror)
  if(OPENGOTHIC_ENABLE_FRAME_PROFILE)
    # Standalone recorder capacity and late-callback checks; no engine or game data.
    add_executable(gothic-frame-profile-test EXCLUDE_FROM_ALL tests/frame_profile_test.cpp common/frameprofile.cpp)
    target_include_directories(gothic-frame-profile-test PRIVATE common)
    target_compile_definitions(gothic-frame-profile-test PRIVATE OPENGOTHIC_ENABLE_FRAME_PROFILE=1)
    target_compile_options(gothic-frame-profile-test PRIVATE -Wall -Wconversion -Werror)
  endif()
  # Real Resources/material loading with temporary DDS files; no game assets or window.
  add_executable(gothic-material-texture-test EXCLUDE_FROM_ALL tests/material_texture_test.cpp)
  target_link_libraries(gothic-material-texture-test PRIVATE OpenGothic AiBridge)
  target_include_directories(gothic-material-texture-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
  target_compile_options(gothic-material-texture-test PRIVATE -Wall -Wconversion -Werror)
  # Skinned normals that follow the bones (graphics/mesh/submesh/packedmesh): rest frames fitted from a synthetic skin.
  add_executable(gothic-skin-normal-test EXCLUDE_FROM_ALL tests/skin_normal_test.cpp)
  target_link_libraries(gothic-skin-normal-test PRIVATE OpenGothic AiBridge)
  target_compile_options(gothic-skin-normal-test PRIVATE -Wall -Wconversion -Werror)
  # TAA by the camera (graphics/taa): jitter, reprojection of the history, the camera jump rule; CPU only.
  add_executable(gothic-taa-test EXCLUDE_FROM_ALL tests/taa_test.cpp)
  target_link_libraries(gothic-taa-test PRIVATE OpenGothic AiBridge)
  target_compile_options(gothic-taa-test PRIVATE -Wall -Wconversion -Werror)
  # World-grid page-snapped sun VSM (graphics/vsmgrid.h): LWC parity, page stillness, per-mip invariance; CPU only.
  add_executable(gothic-vsm-grid-test EXCLUDE_FROM_ALL tests/vsm_grid_test.cpp)
  target_link_libraries(gothic-vsm-grid-test PRIVATE OpenGothic AiBridge)
  target_compile_options(gothic-vsm-grid-test PRIVATE -Wall -Wconversion -Werror)
  # Who gets ray tracing by default (graphics/raytracingrule): the device table and who decides over it; CPU only.
  add_executable(gothic-raytracing-rule-test EXCLUDE_FROM_ALL tests/raytracing_rule_test.cpp)
  target_link_libraries(gothic-raytracing-rule-test PRIVATE OpenGothic AiBridge)
  target_compile_options(gothic-raytracing-rule-test PRIVATE -Wall -Wconversion -Werror)
  # The grass system (graphics/grass, graphics/foliagefront.h): the record, the placement on synthetic ground, the
  # wind's travelling front; CPU only, no device or game data.
  add_executable(gothic-grass-test EXCLUDE_FROM_ALL tests/grass_test.cpp tests/grass_cover_test.cpp)
  target_link_libraries(gothic-grass-test PRIVATE OpenGothic AiBridge)
  target_include_directories(gothic-grass-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include ${PROJECT_SOURCE_DIR}/shader)
  target_compile_options(gothic-grass-test PRIVATE -Wall -Wconversion -Werror)
  # Stage 1 GPU particle pool contract (graphics/pfx/gpuparticles.h): layouts, quota planner, presets, fire/debris classifiers, switches; CPU only.
  add_executable(gothic-gpuparticles-test EXCLUDE_FROM_ALL tests/gpu_particles_test.cpp)
  target_link_libraries(gothic-gpuparticles-test PRIVATE OpenGothic AiBridge)
  target_compile_options(gothic-gpuparticles-test PRIVATE -Wall -Wconversion -Werror)
  # Stage 2 GPU XPBD cloth contract (graphics/clothgpu.h): GPU struct layout, rest mesh, pin modes, fade curve, teleport guard, capsule projection, switches; CPU only.
  add_executable(gothic-clothgpu-test EXCLUDE_FROM_ALL tests/cloth_gpu_test.cpp)
  target_link_libraries(gothic-clothgpu-test PRIVATE OpenGothic AiBridge)
  target_compile_options(gothic-clothgpu-test PRIVATE -Wall -Wconversion -Werror)
  # Stage 3 ElementalField + EnvField contract (physics/elementalfield.h, graphics/envfield.h): wind-driven fire spread, ice melt/steam, wet-boosted freeze, water extinguish, zero idle cost, clipmap rasterize, switches; CPU only.
  add_executable(gothic-elemental-test EXCLUDE_FROM_ALL tests/elemental_field_test.cpp)
  target_link_libraries(gothic-elemental-test PRIVATE OpenGothic AiBridge)
  target_compile_options(gothic-elemental-test PRIVATE -Wall -Wconversion -Werror)
  # Windows that glow at night (graphics/windowglow.h) and the house they go out with (graphics/houselights.h); CPU only.
  add_executable(gothic-window-glow-test EXCLUDE_FROM_ALL tests/window_glow_test.cpp)
  target_link_libraries(gothic-window-glow-test PRIVATE OpenGothic AiBridge)
  target_include_directories(gothic-window-glow-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
  target_compile_options(gothic-window-glow-test PRIVATE -Wall -Wconversion -Werror)
  # The own head's face (graphics/mesh/facerig): a synthetic head and profile, the bridge's say cues; CPU only, no device or game data.
  add_executable(gothic-facerig-test EXCLUDE_FROM_ALL tests/facerig_test.cpp)
  target_link_libraries(gothic-facerig-test PRIVATE OpenGothic AiBridge)
  target_include_directories(gothic-facerig-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
  target_compile_options(gothic-facerig-test PRIVATE -Wall -Wconversion -Werror)
  # Our render skeleton under a Gothic one (graphics/mesh/renderrig): synthetic skeletons and rig table; CPU only.
  add_executable(gothic-render-rig-test EXCLUDE_FROM_ALL tests/render_rig_test.cpp)
  target_link_libraries(gothic-render-rig-test PRIVATE OpenGothic AiBridge)
  target_compile_options(gothic-render-rig-test PRIVATE -Wall -Wconversion -Werror)
  # Indexed GLB replacement and fallback, generated assets only; no game or window.
  add_executable(gothic-mesh-gltf-test EXCLUDE_FROM_ALL tests/mesh_gltf_test.cpp common/game/definitions/baseprogram.cpp)
  target_link_libraries(gothic-mesh-gltf-test PRIVATE OpenGothic AiBridge gothic-base-import)
  target_include_directories(gothic-mesh-gltf-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
  target_compile_definitions(gothic-mesh-gltf-test PRIVATE
    GOTHIC_TEST_BARREL_SCRIPT="${PROJECT_SOURCE_DIR}/../scripts/meshes/make_test_barrel.py")
  target_compile_options(gothic-mesh-gltf-test PRIVATE -Wall -Wconversion -Werror)
  # The platform draws a glTF mesh into a frame without a window, Gothic, its base or sound (engine layers 8.4).
  add_executable(gothic-platform-draw-test EXCLUDE_FROM_ALL tests/platform_draw_test.cpp)
  target_link_libraries(gothic-platform-draw-test PRIVATE OpenGothic)
  target_include_directories(gothic-platform-draw-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
  target_compile_options(gothic-platform-draw-test PRIVATE -Wall -Wconversion -Werror)
  # Dynamic facial wrinkle maps GPU contract (Metal / Vulkan, no Gothic base).
  add_executable(gothic-skin-wrinkle-test EXCLUDE_FROM_ALL tests/skin_wrinkle_test.cpp)
  target_link_libraries(gothic-skin-wrinkle-test PRIVATE OpenGothic)
  target_include_directories(gothic-skin-wrinkle-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
  target_compile_options(gothic-skin-wrinkle-test PRIVATE -Wall -Wconversion -Werror)
  add_custom_target(check-skin-wrinkle
    COMMAND $<TARGET_FILE:gothic-skin-wrinkle-test>
    DEPENDS gothic-skin-wrinkle-test USES_TERMINAL)
  # Projected PBR world decals (Step D5) CPU + GPU contract (Metal / Vulkan, no Gothic base).
  add_executable(gothic-world-decals-test EXCLUDE_FROM_ALL tests/world_decals_test.cpp)
  target_link_libraries(gothic-world-decals-test PRIVATE OpenGothic)
  target_include_directories(gothic-world-decals-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
  target_compile_options(gothic-world-decals-test PRIVATE -Wall -Wconversion -Werror)
  add_custom_target(check-world-decals
    COMMAND $<TARGET_FILE:gothic-world-decals-test>
    DEPENDS gothic-world-decals-test USES_TERMINAL)
  # Standalone GLB & Cluster-LOD (.clod) mesh impostor CPU + optional GPU contract (Step D6, task 6).
  add_executable(gothic-mesh-impostor-test EXCLUDE_FROM_ALL tests/mesh_impostor_test.cpp)
  target_link_libraries(gothic-mesh-impostor-test PRIVATE OpenGothic)
  target_include_directories(gothic-mesh-impostor-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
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
  target_link_libraries(gothic-hair-render-test PRIVATE OpenGothic)
  target_include_directories(gothic-hair-render-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
  target_compile_options(gothic-hair-render-test PRIVATE -Wall -Wconversion -Werror)
  add_custom_target(check-hair-render
    COMMAND $<TARGET_FILE:gothic-hair-render-test>
    DEPENDS gothic-hair-render-test USES_TERMINAL)
  add_executable(gothic-hair-physics-test EXCLUDE_FROM_ALL tests/hair_physics_test.cpp)
  target_link_libraries(gothic-hair-physics-test PRIVATE OpenGothic)
  target_include_directories(gothic-hair-physics-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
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
  target_include_directories(gothic-bodypolicy-contract SYSTEM BEFORE PRIVATE lib/rapidjson/include)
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
    target_link_libraries(gothic-body-engine-test PRIVATE OpenGothic AiBridge zlibstatic)
    target_include_directories(gothic-body-engine-test SYSTEM BEFORE PRIVATE lib/rapidjson/include)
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
  add_executable(gothic-aim-contract EXCLUDE_FROM_ALL tests/aim_contract.cpp)
  target_link_libraries(gothic-aim-contract PRIVATE OpenGothic AiBridge gothic-base-import)
  add_custom_target(check-aim
    COMMAND $<TARGET_FILE:gothic-aim-contract>
    DEPENDS gothic-aim-contract USES_TERMINAL)
  add_executable(gothic-archery-contract EXCLUDE_FROM_ALL tests/archery_contract.cpp)
  target_link_libraries(gothic-archery-contract PRIVATE OpenGothic AiBridge gothic-base-import)
  add_custom_target(check-archery
    COMMAND $<TARGET_FILE:gothic-archery-contract>
    DEPENDS gothic-archery-contract USES_TERMINAL)
  add_executable(gothic-aimwalk-contract EXCLUDE_FROM_ALL tests/aimwalk_contract.cpp)
  target_link_libraries(gothic-aimwalk-contract PRIVATE OpenGothic AiBridge gothic-base-import)
  add_custom_target(check-aimwalk
    COMMAND $<TARGET_FILE:gothic-aimwalk-contract>
    DEPENDS gothic-aimwalk-contract USES_TERMINAL)
  add_executable(gothic-physics-contract EXCLUDE_FROM_ALL
    tests/physics_contract.cpp
    tests/physics_contract_common.cpp
    tests/physics_contract_rays.cpp
    tests/physics_contract_npc.cpp
    tests/physics_contract_items.cpp
    tests/physics_contract_movables.cpp
    tests/physics_contract_noise.cpp
    tests/physics_bonds_contract.cpp)
  target_link_libraries(gothic-physics-contract PRIVATE OpenGothic AiBridge gothic-base-import)
  add_executable(gothic-placed-items-contract EXCLUDE_FROM_ALL tests/placed_items_contract.cpp)
  target_link_libraries(gothic-placed-items-contract PRIVATE OpenGothic AiBridge)
  add_executable(gothic-native-story-contract EXCLUDE_FROM_ALL tests/native_story_contract.cpp)
  target_link_libraries(gothic-native-story-contract PRIVATE OpenGothic AiBridge)
  # The society stand's world (docs/society-sim.md): runs gothic-body-runner --society-export twice on the
  # game's data (GOTHIC_DIR) and checks it against evals/npc-decisions/day_people.json and places.json.
  # Only where the runner exists (UNIX, see above).
  if(TARGET gothic-body-runner)
    add_executable(gothic-society-export-contract EXCLUDE_FROM_ALL tests/society_export_contract.cpp)
    add_dependencies(gothic-society-export-contract gothic-body-runner)
    target_include_directories(gothic-society-export-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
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
  target_link_libraries(gothic-furniture-parts-contract PRIVATE OpenGothic AiBridge gothic-base-import)
  add_custom_target(check-physics
    COMMAND $<TARGET_FILE:gothic-physics-contract>
    DEPENDS gothic-physics-contract
    USES_TERMINAL)
  add_executable(gothic-cloth-contract EXCLUDE_FROM_ALL tests/cloth_contract.cpp)
  target_link_libraries(gothic-cloth-contract PRIVATE OpenGothic AiBridge gothic-base-import)
  add_executable(gothic-clothgeometry-contract EXCLUDE_FROM_ALL
    tests/clothgeometry_contract.cpp common/physics/clothgeometry.cpp)
  target_include_directories(gothic-clothgeometry-contract PRIVATE common)
  add_executable(gothic-worldcloth-contract EXCLUDE_FROM_ALL tests/worldcloth_contract.cpp)
  target_link_libraries(gothic-worldcloth-contract PRIVATE OpenGothic AiBridge)
  add_executable(gothic-worldbase-contract EXCLUDE_FROM_ALL tests/worldbase_contract.cpp)
  target_link_libraries(gothic-worldbase-contract PRIVATE OpenGothic AiBridge gothic-base-import gothic-video-import)
  add_executable(gothic-wcb-contract EXCLUDE_FROM_ALL tests/wcb_contract.cpp)
  target_link_libraries(gothic-wcb-contract PRIVATE OpenGothic AiBridge gothic-base-import gothic-video-import)
  target_include_directories(gothic-wcb-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
  add_executable(gothic-wcb-source-contract EXCLUDE_FROM_ALL tests/wcb_source_contract.cpp)
  target_link_libraries(gothic-wcb-source-contract PRIVATE OpenGothic AiBridge gothic-base-import gothic-video-import)
  target_include_directories(gothic-wcb-source-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
  # The catalogue start (worldchunkcatalogue.h): the same table, materials, bounds, cloth, collision and cells.
  add_executable(gothic-world-catalogue-contract EXCLUDE_FROM_ALL tests/world_catalogue_contract.cpp)
  target_link_libraries(gothic-world-catalogue-contract PRIVATE OpenGothic AiBridge gothic-base-import gothic-video-import)
  target_include_directories(gothic-world-catalogue-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
  if(NOT MSVC)
    target_compile_options(gothic-world-catalogue-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  if(TARGET content-convert)
    add_executable(gothic-worldcloth-cooked-contract EXCLUDE_FROM_ALL tests/worldcloth_cooked_contract.cpp)
    target_link_libraries(gothic-worldcloth-cooked-contract PRIVATE OpenGothic AiBridge gothic-base-import gothic-video-import)
    target_include_directories(gothic-worldcloth-cooked-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
    target_compile_definitions(gothic-worldcloth-cooked-contract PRIVATE GOTHIC_CONTENT_CONVERT="$<TARGET_FILE:content-convert>")
    add_dependencies(gothic-worldcloth-cooked-contract content-convert)
    if(NOT MSVC)
      target_compile_options(gothic-worldcloth-cooked-contract PRIVATE -Wall -Wconversion -Werror)
    endif()
  endif()
  add_executable(gothic-fartiles-contract EXCLUDE_FROM_ALL tests/fartiles_contract.cpp)
  target_link_libraries(gothic-fartiles-contract PRIVATE OpenGothic AiBridge gothic-base-import gothic-video-import)
  target_include_directories(gothic-fartiles-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
  if(NOT MSVC)
    target_compile_options(gothic-fartiles-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_executable(gothic-worldcollision-chunks-contract EXCLUDE_FROM_ALL tests/worldcollision_chunks_contract.cpp)
  target_link_libraries(gothic-worldcollision-chunks-contract PRIVATE OpenGothic AiBridge gothic-base-import gothic-video-import)
  target_include_directories(gothic-worldcollision-chunks-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
  add_executable(gothic-collisioncache-cpu-contract EXCLUDE_FROM_ALL tests/collisioncache_cpu_contract.cpp)
  target_link_libraries(gothic-collisioncache-cpu-contract PRIVATE OpenGothic AiBridge gothic-base-import gothic-video-import)
  target_include_directories(gothic-collisioncache-cpu-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
  add_executable(gothic-asset-digest EXCLUDE_FROM_ALL tests/asset_digest.cpp)
  target_link_libraries(gothic-asset-digest PRIVATE OpenGothic AiBridge gothic-base-import gothic-video-import)
  target_include_directories(gothic-asset-digest SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
  add_executable(gothic-worlddata-contract EXCLUDE_FROM_ALL tests/worlddata_contract.cpp)
  target_link_libraries(gothic-worlddata-contract PRIVATE OpenGothic AiBridge gothic-base-import gothic-video-import)
  target_include_directories(gothic-worlddata-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
  add_executable(gothic-wayheights-contract EXCLUDE_FROM_ALL tests/wayheights_contract.cpp)
  target_link_libraries(gothic-wayheights-contract PRIVATE OpenGothic AiBridge gothic-base-import gothic-video-import)
  add_executable(gothic-settings-test EXCLUDE_FROM_ALL tests/settings_test.cpp)
  target_link_libraries(gothic-settings-test PRIVATE OpenGothic AiBridge)
  if(NOT MSVC)
    target_compile_options(gothic-settings-test PRIVATE -Wall -Wconversion -Werror)
  endif()
  if(UNIX)
    # The hand motion receiver (docs/hand-motion.md) over a real loopback socket; the test's sender is POSIX.
    add_executable(gothic-hand-motion-test EXCLUDE_FROM_ALL tests/hand_motion_test.cpp)
    target_link_libraries(gothic-hand-motion-test PRIVATE OpenGothic AiBridge)
    target_compile_options(gothic-hand-motion-test PRIVATE -Wall -Wconversion -Werror)
  endif()
  if(TARGET content-convert)
    add_executable(gothic-vob-layer-test EXCLUDE_FROM_ALL tests/vob_layer_test.cpp)
    target_link_libraries(gothic-vob-layer-test PRIVATE OpenGothic AiBridge gothic-base-import gothic-video-import)
    target_include_directories(gothic-vob-layer-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
    target_compile_definitions(gothic-vob-layer-test PRIVATE
      GOTHIC_VOB_FIXTURE_SCRIPT="${PROJECT_SOURCE_DIR}/../scripts/vob_layer_fixture.py"
      GOTHIC_CONTENT_CONVERT="$<TARGET_FILE:content-convert>"
      GOTHIC_BASE_FORMAT_SHA256="${BASE_FORMAT_SHA256}")
    add_dependencies(gothic-vob-layer-test content-convert)
    if(NOT MSVC)
      target_compile_options(gothic-vob-layer-test PRIVATE -Wall -Wconversion -Werror)
    endif()
  endif()
  add_executable(gothic-basecontent-contract EXCLUDE_FROM_ALL tests/basecontent_contract.cpp common/game/definitions/baseprogram.cpp)
  target_link_libraries(gothic-basecontent-contract PRIVATE OpenGothic AiBridge gothic-base-import gothic-video-import
    gothic-offline-bindings)
  target_include_directories(gothic-basecontent-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
  if(UNIX)
    add_executable(gothic-video-contract EXCLUDE_FROM_ALL tests/video_contract.cpp)
    target_link_libraries(gothic-video-contract PRIVATE OpenGothic AiBridge gothic-base-import gothic-video-import)
    target_compile_options(gothic-video-contract PRIVATE -Wall -Wconversion -Werror)
    add_executable(gothic-base-store-contract EXCLUDE_FROM_ALL tests/basestore_contract.cpp common/zenkitlog.cpp)
    target_link_libraries(gothic-base-store-contract PRIVATE OpenGothic AiBridge gothic-base-import gothic-video-import)
    target_include_directories(gothic-base-store-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
    target_compile_options(gothic-base-store-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  if(NOT MSVC)
    target_compile_options(gothic-worlddata-contract PRIVATE -Wall -Wconversion -Werror)
    target_compile_options(gothic-wayheights-contract PRIVATE -Wall -Wconversion -Werror)
    target_compile_options(gothic-basecontent-contract PRIVATE -Wall -Wconversion -Werror)
    target_compile_options(gothic-worldbase-contract PRIVATE -Wall -Wconversion -Werror)
    target_compile_options(gothic-wcb-contract PRIVATE -Wall -Wconversion -Werror)
    target_compile_options(gothic-wcb-source-contract PRIVATE -Wall -Wconversion -Werror)
    target_compile_options(gothic-worldcollision-chunks-contract PRIVATE -Wall -Wconversion -Werror)
    target_compile_options(gothic-collisioncache-cpu-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-cloth
    COMMAND $<TARGET_FILE:gothic-cloth-contract>
    COMMAND $<TARGET_FILE:gothic-clothgeometry-contract>
    COMMAND $<TARGET_FILE:gothic-worldcloth-contract>
    DEPENDS gothic-cloth-contract gothic-clothgeometry-contract gothic-worldcloth-contract USES_TERMINAL)
  add_executable(gothic-ragdoll-contract EXCLUDE_FROM_ALL tests/physics_ragdoll_contract.cpp tests/physics_ragdoll_brace_contract.cpp)
  target_link_libraries(gothic-ragdoll-contract PRIVATE OpenGothic AiBridge gothic-base-import)
  add_executable(gothic-ragdoll-v2-contract EXCLUDE_FROM_ALL tests/physics_ragdoll_v2_contract.cpp)
  target_link_libraries(gothic-ragdoll-v2-contract PRIVATE OpenGothic AiBridge gothic-base-import)
  add_custom_target(check-ragdoll-v2
    COMMAND $<TARGET_FILE:gothic-ragdoll-v2-contract>
    DEPENDS gothic-ragdoll-v2-contract USES_TERMINAL)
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
  target_include_directories(gothic-parkour-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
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
  target_include_directories(gothic-motionmatch-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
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
  add_executable(gothic-physics-handoff-contract EXCLUDE_FROM_ALL tests/physics_handoff_contract.cpp)
  target_link_libraries(gothic-physics-handoff-contract PRIVATE engine-platform)
  target_include_directories(gothic-physics-handoff-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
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
  add_executable(gothic-ragdoll-save-contract EXCLUDE_FROM_ALL tests/ragdoll_save_contract.cpp)
  target_link_libraries(gothic-ragdoll-save-contract PRIVATE OpenGothic AiBridge gothic-base-import)
  add_custom_target(check-ragdoll-save
    COMMAND $<TARGET_FILE:gothic-ragdoll-save-contract>
    DEPENDS gothic-ragdoll-save-contract USES_TERMINAL)
  add_custom_target(check-ragdoll
    COMMAND $<TARGET_FILE:gothic-ragdoll-contract>
    COMMAND $<TARGET_FILE:gothic-ragdoll-save-contract>
    DEPENDS gothic-ragdoll-contract gothic-ragdoll-save-contract USES_TERMINAL)
  add_executable(gothic-instance-storage-contract EXCLUDE_FROM_ALL tests/instance_storage_contract.cpp)
  target_link_libraries(gothic-instance-storage-contract PRIVATE OpenGothic AiBridge)
  add_custom_target(check-instance-storage
    COMMAND $<TARGET_FILE:gothic-instance-storage-contract>
    DEPENDS gothic-instance-storage-contract USES_TERMINAL)

# editor

  add_executable(gothic-npc-deeds-contract EXCLUDE_FROM_ALL tests/npc_deeds_contract.cpp)
  target_include_directories(gothic-npc-deeds-contract PRIVATE common)
  add_custom_target(check-npc-deeds
    COMMAND $<TARGET_FILE:gothic-npc-deeds-contract>
    DEPENDS gothic-npc-deeds-contract USES_TERMINAL)

# Navigation eye has an independent contract block to keep parallel navigation work isolated.
  add_executable(gothic-navigation-eye-contract EXCLUDE_FROM_ALL tests/navigation_eye_contract.cpp)
  target_link_libraries(gothic-navigation-eye-contract PRIVATE OpenGothic AiBridge gothic-base-import)
  add_custom_target(check-navigation-eye
    COMMAND $<TARGET_FILE:gothic-navigation-eye-contract>
    DEPENDS gothic-navigation-eye-contract USES_TERMINAL)
  add_executable(gothic-navigation-memory-contract EXCLUDE_FROM_ALL tests/navigation_memory_contract.cpp)
  target_link_libraries(gothic-navigation-memory-contract PRIVATE OpenGothic AiBridge)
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
target_link_libraries(gothic-modkit-phase1-contract PRIVATE OpenGothic AiBridge)
if(NOT MSVC)
  target_compile_options(gothic-modkit-phase1-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-phase1
  COMMAND $<TARGET_FILE:gothic-modkit-phase1-contract>
  DEPENDS gothic-modkit-phase1-contract USES_TERMINAL)

# Phase 2/R2 modkit headless runner (SDK export, manifest/data/Luau validator, vertical-slice runner, build-world).
add_executable(gothic-mod-runner EXCLUDE_FROM_ALL tools/mod_runner.cpp tools/mod_worldbuilder.cpp)
target_link_libraries(gothic-mod-runner PRIVATE OpenGothic AiBridge)
target_include_directories(gothic-mod-runner SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
if(NOT MSVC)
  target_compile_options(gothic-mod-runner PRIVATE -Wall -Wconversion -Werror)
endif()

# Phase 2 modkit contract tests (Luau ModHost, 3-mod vertical slice, migrations, hot reload, OOM, live NEWWORLD.ZEN).
add_executable(gothic-modkit-phase2-contract EXCLUDE_FROM_ALL tests/modkit_phase2_contract.cpp)
target_link_libraries(gothic-modkit-phase2-contract PRIVATE OpenGothic AiBridge)
target_compile_definitions(gothic-modkit-phase2-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-phase2-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-phase2
  COMMAND $<TARGET_FILE:gothic-modkit-phase2-contract>
  DEPENDS gothic-modkit-phase2-contract USES_TERMINAL)

# Phase 3 modkit contract tests (quests, native dialogs at GOTHIC_AI=0, reputation, routines, AI-bridge mod_catalog/mod_fact).
add_executable(gothic-modkit-phase3-contract EXCLUDE_FROM_ALL tests/modkit_phase3_contract.cpp)
target_link_libraries(gothic-modkit-phase3-contract PRIVATE OpenGothic AiBridge)
target_compile_definitions(gothic-modkit-phase3-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-phase3-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-phase3
  COMMAND $<TARGET_FILE:gothic-modkit-phase3-contract>
  DEPENDS gothic-modkit-phase3-contract USES_TERMINAL)

# Phase 4 modkit contract tests (synchronous <=0.25 ms combat/spell/tooltip hooks, loot.roll, declarative UI panels).
add_executable(gothic-modkit-phase4-contract EXCLUDE_FROM_ALL tests/modkit_phase4_contract.cpp)
target_link_libraries(gothic-modkit-phase4-contract PRIVATE OpenGothic)
target_compile_definitions(gothic-modkit-phase4-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-phase4-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-phase4
  COMMAND $<TARGET_FILE:gothic-modkit-phase4-contract>
  DEPENDS gothic-modkit-phase4-contract USES_TERMINAL)

# Phase 5A modkit contract tests (OPENGOTHIC_MODS_DISABLED, multi-root mod content stack, ParticleContent stack).
add_executable(gothic-modkit-phase5-contract EXCLUDE_FROM_ALL tests/modkit_phase5_contract.cpp)
target_link_libraries(gothic-modkit-phase5-contract PRIVATE OpenGothic)
if(NOT MSVC)
  target_compile_options(gothic-modkit-phase5-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-phase5
  COMMAND $<TARGET_FILE:gothic-modkit-phase5-contract>
  DEPENDS gothic-modkit-phase5-contract USES_TERMINAL)

# Phase R1 standalone RPG contract (UTF-8 GthFont, kind="game", ModGameRules, --game session & v58 save without Gothic II).
add_executable(gothic-standalone-game-contract EXCLUDE_FROM_ALL tests/standalone_game_contract.cpp)
target_link_libraries(gothic-standalone-game-contract PRIVATE OpenGothic)
target_compile_definitions(gothic-standalone-game-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-standalone-game-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-standalone-game
  COMMAND $<TARGET_FILE:gothic-standalone-game-contract>
  DEPENDS gothic-standalone-game-contract USES_TERMINAL)

# Phase R2 SDK v2.0 & build-world contract (5 schemas, v2 queries/tx/events/hooks, GLB->chunks/Jolt/Recast navmesh.bin, live --game).
add_executable(gothic-modkit-v2-contract EXCLUDE_FROM_ALL tests/modkit_v2_contract.cpp tools/mod_worldbuilder.cpp)
target_link_libraries(gothic-modkit-v2-contract PRIVATE OpenGothic)
target_include_directories(gothic-modkit-v2-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gothic-modkit-v2-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
target_compile_definitions(gothic-modkit-v2-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-v2-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-v2
  COMMAND $<TARGET_FILE:gothic-modkit-v2-contract>
  DEPENDS gothic-modkit-v2-contract USES_TERMINAL)

# Track 3C Luau status.* API + SimEventBus bridge contract (0 Gothic II files).
add_executable(gothic-modkit-status-contract EXCLUDE_FROM_ALL tests/modkit_status_contract.cpp)
target_link_libraries(gothic-modkit-status-contract PRIVATE OpenGothic)
target_include_directories(gothic-modkit-status-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
if(NOT MSVC)
  target_compile_options(gothic-modkit-status-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-status
  COMMAND $<TARGET_FILE:gothic-modkit-status-contract>
  DEPENDS gothic-modkit-status-contract USES_TERMINAL)

# Phase R4 playable standalone vertical-slice contract (ashvale_demo: 0 Gothic II files, navmesh, both endings, v58 save).
add_executable(gothic-ashvale-demo-contract EXCLUDE_FROM_ALL tests/ashvale_demo_contract.cpp tools/mod_worldbuilder.cpp)
target_link_libraries(gothic-ashvale-demo-contract PRIVATE OpenGothic)
target_include_directories(gothic-ashvale-demo-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gothic-ashvale-demo-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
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
target_include_directories(gothic-gltf-skin-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
target_compile_definitions(gothic-gltf-skin-test PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-gltf-skin-test PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-gltf-skin
  COMMAND $<TARGET_FILE:gothic-gltf-skin-test>
  DEPENDS gothic-gltf-skin-test USES_TERMINAL)

# Native X-SOMA animation sidecar migration contract (M0: V1-V7, synthetic assets only, no Gothic base).
add_executable(gothic-xsoma-anim-migration-test EXCLUDE_FROM_ALL tests/xsoma_anim_migration_test.cpp)
target_link_libraries(gothic-xsoma-anim-migration-test PRIVATE OpenGothic AiBridge)
target_include_directories(gothic-xsoma-anim-migration-test SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
target_compile_definitions(gothic-xsoma-anim-migration-test PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-xsoma-anim-migration-test PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-xsoma-anim-migration
  COMMAND $<TARGET_FILE:gothic-xsoma-anim-migration-test>
  DEPENDS gothic-xsoma-anim-migration-test USES_TERMINAL)

# Phase M1 modkit asset independence contract (sounds, music, VFX, particles, cameras, FightAi, fonts, video, anim overrides).
add_executable(gothic-modkit-assets-contract EXCLUDE_FROM_ALL tests/modkit_assets_contract.cpp)
target_link_libraries(gothic-modkit-assets-contract PRIVATE OpenGothic)
target_include_directories(gothic-modkit-assets-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gothic-modkit-assets-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
target_compile_definitions(gothic-modkit-assets-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-assets-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-assets
  COMMAND $<TARGET_FILE:gothic-modkit-assets-contract>
  DEPENDS gothic-modkit-assets-contract USES_TERMINAL)

# Phase M2 universal patches/*.json, base_gothic root package & v57-v59 save compatibility contract.
add_executable(gothic-modkit-patches-contract EXCLUDE_FROM_ALL tests/modkit_patches_contract.cpp tests/modkit_patches_relocation_contract.cpp)
target_link_libraries(gothic-modkit-patches-contract PRIVATE OpenGothic AiBridge)
target_include_directories(gothic-modkit-patches-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gothic-modkit-patches-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
target_compile_definitions(gothic-modkit-patches-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-patches-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-patches
  COMMAND $<TARGET_FILE:gothic-modkit-patches-contract>
  DEPENDS gothic-modkit-patches-contract USES_TERMINAL)

# Phase M3 declarative UI, theming & MENU.DAT removal contract.
add_executable(gothic-modkit-ui-contract EXCLUDE_FROM_ALL tests/modkit_ui_contract.cpp)
target_link_libraries(gothic-modkit-ui-contract PRIVATE OpenGothic AiBridge)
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
target_link_libraries(gothic-ai-bridge-contract PRIVATE OpenGothic AiBridge)
target_include_directories(gothic-ai-bridge-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gothic-ai-bridge-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/lib/rapidjson/include)
target_compile_definitions(gothic-ai-bridge-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-ai-bridge-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-ai-bridge
  COMMAND $<TARGET_FILE:gothic-ai-bridge-contract>
  DEPENDS gothic-ai-bridge-contract USES_TERMINAL)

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

install(TARGETS Gothic2Notr DESTINATION bin)
install(FILES "${engine_font_dir}/OFL.txt" DESTINATION share/licenses/OpenGothic/ptserif)
install(FILES common/utils/Unicode-LICENSE.txt DESTINATION share/licenses/OpenGothic/unicode)
install(FILES "$<TARGET_FILE_DIR:Gothic2Notr>/native-catalog-version.txt" DESTINATION bin)

include(cmake/ZenKitGuard.cmake)
include(cmake/EngineLayerGuard.cmake)
include(cmake/EnginePlatform.cmake)
# Society and Modkit Luau runtime belong to the RPG layer and the platform must not inherit them.
include(cmake/EngineRpg.cmake)
include(cmake/Island.cmake)
