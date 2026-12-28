get_filename_component(BASE_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
include("${CMAKE_CURRENT_LIST_DIR}/BaseFormat.cmake")
add_subdirectory("${BASE_ROOT}/cmake/offline" offline EXCLUDE_FROM_ALL)
set(BASE_RUNTIME_SOURCES
  common/worldentities.cpp common/worldentityarchive.cpp
  common/baseidentity.cpp common/fontdata.cpp common/audiodata.cpp
  common/game/definitions/fightdefinitiondata.cpp
  common/game/definitions/cameradefinitiondata.cpp common/game/definitions/sfxdefinitiondata.cpp
  common/game/definitions/musicdefinitiondata.cpp
  common/game/definitions/npcworlddata.cpp common/game/definitions/tradeinventorydata.cpp
  common/game/definitions/deathtrophydefinitions.cpp
  common/utils/fileutil.cpp common/musicdata.cpp)
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/baseimport-generated/baseformat.h"
  CONTENT "#pragma once\ninline constexpr char BaseFormatSha256[] = \"@BASE_FORMAT_SHA256@\";\ninline constexpr char BaseImportSha256[] = \"@BASE_IMPORT_SHA256@\";\n" @ONLY)
if(NOT BASE_READER_ONLY)
  include("${BASE_ROOT}/../converters/zengin/Import.cmake")
endif()
list(TRANSFORM BASE_RUNTIME_SOURCES PREPEND "${BASE_ROOT}/")
add_library(gothic-base-runtime STATIC ${BASE_RUNTIME_SOURCES})
target_sources(gothic-base-runtime PRIVATE "${BASE_ROOT}/common/worldchunksruntime.cpp")
target_include_directories(gothic-base-runtime PUBLIC "${BASE_ROOT}/common" "${BASE_ROOT}/lib/Tempest/Engine/include")
target_include_directories(gothic-base-runtime PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/baseimport-generated")
target_include_directories(gothic-base-runtime SYSTEM PRIVATE "${BASE_ROOT}/lib/rapidjson/include" "${BASE_ROOT}/lib/miniz")
target_link_libraries(gothic-base-runtime PUBLIC miniz)
target_link_libraries(gothic-base-runtime PUBLIC gothic-definition-codecs)
target_include_directories(gothic-base-runtime PUBLIC "${NPC_SNAPSHOT_GENERATED_DIR}")
if(NOT TARGET Jivat)
  target_link_libraries(gothic-base-runtime PUBLIC gothic-record-codecs)
endif()
if(TARGET Tempest)
  target_link_libraries(gothic-base-runtime PUBLIC Tempest)
else()
  list(TRANSFORM BASE_NATIVE_IO PREPEND "${BASE_ROOT}/")
  add_library(gothic-native-io STATIC ${BASE_NATIVE_IO})
  target_include_directories(gothic-native-io PUBLIC "${BASE_ROOT}/lib/Tempest/Engine/include"
    PRIVATE "${BASE_ROOT}/lib/Tempest/Engine")
  if(WIN32)
    target_compile_definitions(gothic-native-io PRIVATE NOMINMAX)
  endif()
  target_link_libraries(gothic-base-runtime PUBLIC gothic-native-io)
endif()
if(WIN32)
  target_link_libraries(gothic-base-runtime PUBLIC shlwapi)
endif()
if(NOT MSVC)
  target_compile_options(gothic-base-runtime PRIVATE -Wall -Wconversion)
endif()
