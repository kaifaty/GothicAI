# storygraph: lifts the story layer of a compiled GOTHIC.DAT (dialogs, quest variables) into a graph.
# See docs/story-graph.md in the monorepo.
#
# Standalone build (shared base importer, no game):
#   cmake -S Jivat/ai_bridge/storygraph -B Jivat/ai_bridge/storygraph/build -G Ninja
#   cmake --build Jivat/ai_bridge/storygraph/build
# Configure with -DSTORYGRAPH_TOOL=OFF for the prepared-base reader alone, without ZenKit.

cmake_minimum_required(VERSION 3.21)
project(StoryGraph LANGUAGES C CXX)
option(STORYGRAPH_TOOL "build the storygraph command line tool" ${PROJECT_IS_TOP_LEVEL})

if(PROJECT_IS_TOP_LEVEL)
  if(MSVC)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /utf-8")
  endif()
  set(CMAKE_CXX_STANDARD 20)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
  endif()
  if(STORYGRAPH_TOOL)
    set(BUILD_SQUISH_WITH_SSE2 OFF CACHE INTERNAL "")
    set(ZK_ENABLE_ASAN         OFF CACHE INTERNAL "")
    set(ZK_ENABLE_DEPRECATION  OFF CACHE INTERNAL "")
    set(ZK_ENABLE_INSTALL      OFF CACHE INTERNAL "")
    set(ZK_BUILD_TESTS         OFF CACHE INTERNAL "")
    add_subdirectory(../../../converters/zengin/vendor/ZenKit zenkit EXCLUDE_FROM_ALL)
    set(DM_BUILD_STATIC ON CACHE INTERNAL "")
    set(DM_ENABLE_ASAN OFF CACHE INTERNAL "")
    add_subdirectory(../../../sdk/content/native/lib/dmusic dmusic EXCLUDE_FROM_ALL)
  else()
    set(BASE_READER_ONLY ON)
  endif()
  add_library(miniz STATIC ../../../sdk/content/native/lib/miniz/miniz.c)
  include(../../cmake/BaseImport.cmake)
  # runtime manifest reading, cooked chunks, world cloth and the MSVC flag (one list with the game)
  include(../../cmake/BaseRuntime.cmake)
  # basestore.cpp, linked into the tool below, also resolves the video part
  include(../../cmake/VideoImport.cmake)
  if(MSVC AND STORYGRAPH_TOOL)
    # M_PI in the Dx8 mixer (gothic-base-import) and Bink decoder (gothic-video-import);
    # the game's root CMakeLists.txt defines this for every target
    target_compile_definitions(gothic-base-import PRIVATE _USE_MATH_DEFINES)
    target_compile_definitions(gothic-video-import PRIVATE _USE_MATH_DEFINES)
  endif()
endif()

# A full base uses its program index to select the same language as the game.
add_executable(storygraph-ou oumain.cpp oumessages.cpp ../../common/basestore.cpp)
if(MSVC)
  target_sources(storygraph-ou PRIVATE ../../cmake/utf8.manifest)
endif()
target_include_directories(storygraph-ou SYSTEM PRIVATE ../../../sdk/content/native/lib/rapidjson/include)
target_link_libraries(storygraph-ou PRIVATE gothic-program-index gothic-base-runtime gothic-video-runtime)
if(NOT MSVC)
  target_compile_options(storygraph-ou PRIVATE -Wall -Wconversion -Werror)
endif()
if(BASE_READER_ONLY)
  return()
endif()
set_target_properties(storygraph-ou PROPERTIES EXCLUDE_FROM_ALL TRUE)

# The game build exposes the tool as an explicit target, without building it by default.
add_executable(storygraph main.cpp oumessages.cpp scan.cpp check.cpp check.h fuzz.cpp saveworld.cpp saveworld.h
                            effects.cpp effects.h execcheck.cpp execcheck.h snapshot.h
                            ../../common/basestore.cpp
                            ../../../sdk/content/native/common/game/definitions/nativebasecatalog.cpp)
target_link_libraries(storygraph PRIVATE StoryGraph gothic-base-import gothic-video-import gothic-daedalus
  gothic-offline-bindings)
if(NOT STORYGRAPH_TOOL)
  set_target_properties(storygraph PROPERTIES EXCLUDE_FROM_ALL TRUE)
endif()
if(NOT MSVC)
  target_compile_options(storygraph PRIVATE -Wall -Wconversion -Werror)
endif()
if(MSVC)
  target_sources(storygraph PRIVATE ../../cmake/utf8.manifest)
endif()
