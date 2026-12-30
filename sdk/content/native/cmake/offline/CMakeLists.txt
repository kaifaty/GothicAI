cmake_minimum_required(VERSION 3.21)
project(GothicOffline LANGUAGES CXX)

get_filename_component(BASE_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(COMMON_ROOT "${BASE_ROOT}/common")
set(STORY_ROOT "${BASE_ROOT}/ai_bridge/storygraph")
set(RAPIDJSON_INCLUDE_DIR "${BASE_ROOT}/lib/rapidjson/include")
set_property(DIRECTORY PROPERTY INCLUDE_DIRECTORIES "")
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
  add_compile_options(/utf-8)
  add_compile_definitions(NOMINMAX _USE_MATH_DEFINES)
endif()

if(PROJECT_IS_TOP_LEVEL)
  include(../NpcSnapshot.cmake)
  npc_snapshot_fields("${BASE_ROOT}" BASE_NPC_FIELDS BASE_ITEM_FIELDS)
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${COMMON_ROOT}/world/records/itemrecord.h" "${COMMON_ROOT}/world/records/npcrecord.h"
  "${COMMON_ROOT}/daedalus/classes.cpp")
set(NPC_SNAPSHOT_GENERATED_DIR "${CMAKE_BINARY_DIR}/npc-generated")
file(CONFIGURE OUTPUT "${NPC_SNAPSHOT_GENERATED_DIR}/npcsnapshotfields.h" CONTENT "@BASE_NPC_FIELDS@" @ONLY)
file(CONFIGURE OUTPUT "${NPC_SNAPSHOT_GENERATED_DIR}/itemrecordfields.h" CONTENT "@BASE_ITEM_FIELDS@" @ONLY)

function(record_library target)
  set(files ${ARGN})
  list(TRANSFORM files PREPEND "${COMMON_ROOT}/")
  add_library(${target} STATIC ${files})
  target_include_directories(${target} PUBLIC "${COMMON_ROOT}")
  target_include_directories(${target} SYSTEM PRIVATE "${RAPIDJSON_INCLUDE_DIR}")
  if(NOT MSVC)
    target_compile_options(${target} PRIVATE -Wall -Wconversion)
  endif()
endfunction()

# Only format readers and writers belong on the platform link line.
record_library(gothic-content-codecs sha256.cpp gothicglb.cpp gltfmesh.cpp basemesh.cpp
  modeldata.cpp worlddata.cpp worldchunks.cpp)
# cgltf node transforms and indoor ray-triangle math must round identically on ARM and x86.
set_property(SOURCE "${COMMON_ROOT}/gltfmesh.cpp" "${COMMON_ROOT}/worlddata.cpp" APPEND PROPERTY COMPILE_OPTIONS
  "$<IF:$<CXX_COMPILER_ID:MSVC>,/fp:precise,-ffp-contract=off>")
record_library(gothic-definition-codecs routinedefinitions.cpp npcdefinitions.cpp
  activitydefinitions.cpp npchelperdefinitions.cpp asset/npchelperdefinitions.cpp)
target_link_libraries(gothic-definition-codecs PUBLIC gothic-content-codecs)
record_library(gothic-record-codecs outputunits.cpp itemdefinitions.cpp placementdefinitions.cpp
  game/definitions/effectdefinitiondata.cpp game/definitions/dialoginfodata.cpp)
target_include_directories(gothic-record-codecs PUBLIC "${NPC_SNAPSHOT_GENERATED_DIR}")
target_link_libraries(gothic-record-codecs PUBLIC gothic-definition-codecs)

add_subdirectory("${COMMON_ROOT}/daedalus" daedalus)
# The packaged OU reader selects a language from the index without decoding bytecode.
record_library(gothic-program-index programdata.cpp)
target_link_libraries(gothic-program-index PUBLIC gothic-record-codecs)
include(StoryGraph.cmake)

# The native client owns its literal roots. A source-only kit takes the header
# generated from that client, never a partial scan of the exported readers.
set(RUNTIME_BINDING_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/runtime-bindings-generated")
if(PROJECT_IS_TOP_LEVEL AND DEFINED OFFLINE_BINDING_ROOTS)
  configure_file("${OFFLINE_BINDING_ROOTS}" "${RUNTIME_BINDING_GENERATED_DIR}/runtimebindingroots.h" COPYONLY)
else()
  include(../RuntimeBindingRecipe.cmake)
  file(CONFIGURE OUTPUT "${RUNTIME_BINDING_GENERATED_DIR}/runtimebindingroots.h" CONTENT [=[
#pragma once

#include <array>
#include <string_view>

inline constexpr std::string_view RuntimeBindingRootsSha256 = "@RUNTIME_BINDING_ROOTS_SHA@";
inline constexpr std::array<std::string_view,@RUNTIME_BINDING_NAME_COUNT@> RuntimeBindingLiteralNames = {
    @RUNTIME_BINDING_NAME_ROWS@
    };
]=] @ONLY)
endif()

if(NOT BASE_READER_ONLY)
  record_library(gothic-program-codec import/programcodec.cpp)
  target_link_libraries(gothic-program-codec PUBLIC gothic-program-index)
  record_library(gothic-npc-snapshot import/npcsnapshot.cpp import/npcdefinitions.cpp
    import/placementdefinitions.cpp import/activitydefinitions.cpp import/npchelperdefinitions.cpp
    import/gameplaydefinitions.cpp import/itemdefinitions.cpp import/routinedefinitions.cpp
    import/effectdefinitions.cpp)
  target_include_directories(gothic-npc-snapshot PUBLIC "${COMMON_ROOT}/import")
  target_link_libraries(gothic-npc-snapshot PUBLIC gothic-daedalus gothic-program-codec)
  record_library(gothic-story-import import/storygraph.cpp import/stockstoryprograms.cpp
    game/definitions/symbolcatalog.cpp import/dialoginfodata.cpp import/questclosuredata.cpp)
  target_link_libraries(gothic-story-import PUBLIC gothic-npc-snapshot StoryGraph)
  record_library(gothic-offline-bindings game/definitions/runtimebindings.cpp game/definitions/definitiontypes.cpp
    game/definitions/questclosuredata.cpp)
  target_sources(gothic-offline-bindings PRIVATE "${BASE_ROOT}/tools/runtimebindingroots.cpp")
  target_include_directories(gothic-offline-bindings PUBLIC "${RUNTIME_BINDING_GENERATED_DIR}")
  target_link_libraries(gothic-offline-bindings PRIVATE gothic-program-codec gothic-script-data StoryGraphRuntime)
  target_link_libraries(gothic-story-import PUBLIC gothic-offline-bindings)
endif()

if(PROJECT_IS_TOP_LEVEL)
  enable_testing()
  add_executable(gothic-worlddata-read-contract "${BASE_ROOT}/tests/worlddata_read_contract.cpp")
  target_include_directories(gothic-worlddata-read-contract SYSTEM PRIVATE "${RAPIDJSON_INCLUDE_DIR}")
  target_link_libraries(gothic-worlddata-read-contract PRIVATE gothic-content-codecs)
  add_test(NAME worlddata-read COMMAND gothic-worlddata-read-contract)
else()
  set(NPC_SNAPSHOT_GENERATED_DIR "${NPC_SNAPSHOT_GENERATED_DIR}" PARENT_SCOPE)
  set(RUNTIME_BINDING_GENERATED_DIR "${RUNTIME_BINDING_GENERATED_DIR}" PARENT_SCOPE)
endif()
