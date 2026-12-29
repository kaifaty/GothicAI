cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
project(gothic_content_convert LANGUAGES C CXX)
if(MSVC)
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /utf-8")
  add_compile_definitions(_USE_MATH_DEFINES NOMINMAX) # M_PI and std::min, as Jivat/CMakeLists.txt does
endif()
set(CMAKE_CXX_STANDARD 20)
set(ZK_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ZK_ENABLE_ASAN OFF CACHE BOOL "" FORCE)
set(ZK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(ZK_ENABLE_DEPRECATION OFF CACHE BOOL "" FORCE)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64)$")
  set(BUILD_SQUISH_WITH_SSE2 OFF CACHE BOOL "" FORCE)
endif()
add_subdirectory(../../converters/zengin/vendor/ZenKit zenkit EXCLUDE_FROM_ALL)
add_library(miniz STATIC ../../sdk/content/native/lib/miniz/miniz.c)
set(DM_BUILD_STATIC ON CACHE INTERNAL "")
set(DM_ENABLE_ASAN OFF CACHE INTERNAL "")
add_subdirectory(../../sdk/content/native/lib/dmusic dmusic EXCLUDE_FROM_ALL)
include(../../Jivat/cmake/BaseImport.cmake)
# runtime manifest reading, cooked chunks, world cloth and the MSVC flag (one list with the game)
include(../../Jivat/cmake/BaseRuntime.cmake)
include(../../Jivat/cmake/VideoImport.cmake)
add_subdirectory(../../Jivat/ai_bridge/storygraph storygraph EXCLUDE_FROM_ALL)
endif()
if(MSVC)
  # The game forces mainCRTStartup. Let the console linker select main or wmain for each tool.
  string(REPLACE "/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup" "" CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS}")
endif()
add_executable(gothic2-import EXCLUDE_FROM_ALL ../../converters/gothic2/main.cpp
  ../../sdk/content/native/common/game/definitions/nativebasecatalog.cpp)
target_include_directories(gothic2-import SYSTEM PRIVATE ../../sdk/content/native/lib/rapidjson/include)
target_link_libraries(gothic2-import PRIVATE gothic-video-import gothic-base-import)
if(MSVC)
  target_sources(gothic2-import PRIVATE ../../Jivat/cmake/utf8.manifest)
endif()

add_executable(content-convert provider.cpp importprocess.cpp convert.cpp stressbase.cpp stressmeshes.cpp clusterlodcensus.cpp ../../Jivat/common/basestore.cpp
  treenanitecook.cpp ../../Jivat/tools/treenaniteasset.cpp
  ../../Jivat/tools/nativebasecatalogimport.cpp
  ../../sdk/content/native/common/game/definitions/nativebasecatalog.cpp
  ../../Jivat/common/world/voblayer.cpp ../../Jivat/common/world/movablevobs.cpp
  ../../Jivat/common/game/definitions/particlecontent.cpp)
add_dependencies(content-convert gothic2-import)
add_custom_target(content-validator
  COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:content-convert>"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${CMAKE_CURRENT_SOURCE_DIR}/../../sdk/content/validate.py"
          "$<TARGET_FILE_DIR:content-convert>/content-validate.py"
  VERBATIM)
add_dependencies(content-convert content-validator)
if(WIN32)
  target_link_libraries(content-convert PRIVATE shell32)
endif()
if(MSVC)
  target_sources(content-convert PRIVATE ../../Jivat/cmake/utf8.manifest)
endif()
set_property(SOURCE treenanitecook.cpp APPEND PROPERTY COMPILE_DEFINITIONS squish=gothic_import_squish)
set_property(SOURCE treenanitecook.cpp APPEND PROPERTY COMPILE_OPTIONS
  "$<IF:$<CXX_COMPILER_ID:MSVC>,/fp:precise,-ffp-contract=off>")
get_filename_component(VOB_LAYER_MOVABLE_CSV "${CMAKE_CURRENT_SOURCE_DIR}/../../Jivat/data/movable-vobs.csv" ABSOLUTE)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${VOB_LAYER_MOVABLE_CSV}")
endif()
file(READ "${VOB_LAYER_MOVABLE_CSV}" MOVABLE_VOBS_CSV)
configure_file(../../Jivat/common/world/movablevobsdata.h.in vob-layer-generated/movablevobsdata.h @ONLY)
target_include_directories(content-convert PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/vob-layer-generated"
  "${CMAKE_BINARY_DIR}/baseimport-generated" "${RUNTIME_BINDING_GENERATED_DIR}")
target_include_directories(content-convert PRIVATE ../../Jivat/common ../../Jivat/tools)
add_subdirectory(../../Jivat/tools/prepare prepare)
target_link_libraries(content-convert PRIVATE jivat-content-prepare)
target_include_directories(content-convert SYSTEM PRIVATE ../../sdk/content/native/lib/rapidjson/include ../../sdk/content/native/lib/miniz)
if(NOT MSVC)
  target_compile_options(content-convert PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wconversion>)
endif()
# Offline particle checks (check-particles) use the game's particlecontent loader and VM adapter without writing base data.
target_sources(content-convert PRIVATE ../../Jivat/common/import/particlecontent_vm.cpp)
# Definitions import executes item constructors through the shared snapshot library.
target_link_libraries(content-convert PRIVATE gothic-base-import gothic-video-import gothic-daedalus gothic-offline-bindings)
target_link_libraries(content-convert PRIVATE gothic-cluster-lod meshoptimizer)

target_link_libraries(content-convert PRIVATE gothic-npc-snapshot StoryGraph)
set(native_definition_readers
  ../../Jivat/common/game/itemdefinitionruntime.cpp
  ../../Jivat/common/game/npcdefinitionruntime.cpp
  ../../Jivat/common/game/npchelperruntime.cpp
  ../../Jivat/common/game/routinedefinitionruntime.cpp
  ../../Jivat/common/import/npcdefinitionruntime_vm.cpp
  ../../Jivat/common/import/npchelperruntime_vm.cpp
  ../../Jivat/common/import/routinedefinitionruntime_vm.cpp)
target_sources(content-convert PRIVATE ${native_definition_readers}
  ../../Jivat/common/game/definitions/nativeworldplacement.cpp)
target_include_directories(content-convert PRIVATE "${NPC_SNAPSHOT_GENERATED_DIR}")
add_executable(gothic-npc-snapshot-contract EXCLUDE_FROM_ALL ../../Jivat/tests/npc_snapshot_contract.cpp
  ${native_definition_readers}
  ../../Jivat/tools/itemdefinitionimport.cpp
  ../../sdk/content/native/common/game/definitions/nativebasecatalog.cpp
  ../../Jivat/common/game/placementdefinitionruntime.cpp
  ../../Jivat/common/world/objects/npcroutinetable.cpp
  ../../Jivat/common/world/waypoint.cpp)
target_include_directories(gothic-npc-snapshot-contract PRIVATE "${NPC_SNAPSHOT_GENERATED_DIR}")
target_include_directories(gothic-npc-snapshot-contract SYSTEM PRIVATE ../../sdk/content/native/lib/rapidjson/include)
target_link_libraries(gothic-npc-snapshot-contract PRIVATE gothic-npc-snapshot gothic-base-runtime)
if(NOT MSVC)
  target_compile_options(gothic-npc-snapshot PRIVATE -Wall -Wextra -Wconversion)
  target_compile_options(gothic-npc-snapshot-contract PRIVATE -Wall -Wextra -Wconversion)
endif()
