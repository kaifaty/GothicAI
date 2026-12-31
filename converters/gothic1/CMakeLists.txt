cmake_minimum_required(VERSION 3.21)
project(Gothic1Import LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
  add_compile_options(/utf-8)
  add_compile_definitions(NOMINMAX _USE_MATH_DEFINES)
endif()
set(ZK_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ZK_ENABLE_ASAN OFF CACHE BOOL "" FORCE)
set(ZK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(ZK_ENABLE_DEPRECATION OFF CACHE BOOL "" FORCE)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64)$")
  set(BUILD_SQUISH_WITH_SSE2 OFF CACHE BOOL "" FORCE)
endif()
add_subdirectory(../zengin/vendor/ZenKit zenkit EXCLUDE_FROM_ALL)
get_filename_component(native "../../sdk/content/native" ABSOLUTE)
add_library(miniz STATIC "${native}/lib/miniz/miniz.c")
set(DM_BUILD_STATIC ON CACHE INTERNAL "")
set(DM_ENABLE_ASAN OFF CACHE INTERNAL "")
add_subdirectory("${native}/lib/dmusic" dmusic EXCLUDE_FROM_ALL)
include("${native}/cmake/BaseImport.cmake")
include("${native}/cmake/VideoImport.cmake")
if(MSVC)
  target_compile_options(gothic-base-import PRIVATE $<$<COMPILE_LANGUAGE:C>:/experimental:c11atomics>)
endif()
add_executable(gothic1-import main.cpp animation.cpp geometry.cpp story.cpp catalog.cpp worlds.cpp scripts.cpp models.cpp media.cpp soundusage.cpp
               "${native}/common/game/definitions/nativebasecatalog.cpp")
target_include_directories(gothic1-import PRIVATE "${native}/ai_bridge")
target_include_directories(gothic1-import SYSTEM PRIVATE "${native}/lib/rapidjson/include")
target_link_libraries(gothic1-import PRIVATE gothic-video-import gothic-base-import)
if(MSVC)
  # Archive paths also pass through narrow file APIs in the standalone build.
  file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/utf8.manifest" CONTENT [=[
<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">
  <application xmlns="urn:schemas-microsoft-com:asm.v3">
    <windowsSettings>
      <activeCodePage xmlns="http://schemas.microsoft.com/SMI/2019/WindowsSettings">UTF-8</activeCodePage>
    </windowsSettings>
  </application>
</assembly>
]=])
  target_sources(gothic1-import PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/utf8.manifest")
endif()
