# NVIDIA DLSS Super Resolution for the Vulkan backend (gapi/vulkan/vdlss.*), with -DTEMPEST_BUILD_DLSS=ON.
#
# The SDK is under NVIDIA's own licence, which lets nobody publish it outside an application. So none of its files are
# in the repository: they come from NVIDIA's at configure time, pinned by commit and SHA-256, into the build directory.
# TEMPEST_DLSS_SDK=<folder> takes them from a checkout of github.com/NVIDIA/DLSS instead, with the same check.
#
# Before a build with it is given to other people, NVIDIA's licence (LICENSE.txt beside the downloaded headers) and its
# DLSS programming guide ask for: the attribution and NVIDIA's marks, the notices of the library's third-party code,
# terms that protect the SDK as much as the licence does, and a notification before a commercial release.
# Only the release library is copied: the development one must not be distributed at all.

set(DLSS_COMMIT "9981c6350dc58c0ce21f024fd65e31e851c31689") # 310.9.16
set(TEMPEST_DLSS_SDK "" CACHE PATH "A checkout of github.com/NVIDIA/DLSS; empty downloads the files needed")

function(dlss_file out path sha256)
  set(dst "${PROJECT_BINARY_DIR}/dlss-${DLSS_COMMIT}/${path}")
  set(${out} "${dst}" PARENT_SCOPE)
  if(EXISTS "${dst}")
    file(SHA256 "${dst}" have)
    if(have STREQUAL sha256)
      return()
    endif()
  endif()

  if(TEMPEST_DLSS_SDK)
    get_filename_component(dir "${dst}" DIRECTORY)
    file(COPY "${TEMPEST_DLSS_SDK}/${path}" DESTINATION "${dir}")
  else()
    set(url "https://raw.githubusercontent.com/NVIDIA/DLSS/${DLSS_COMMIT}/${path}")
    message(STATUS "DLSS: ${url}")
    file(DOWNLOAD "${url}" "${dst}" STATUS status TLS_VERIFY ON)
    list(GET status 0 code)
    if(NOT code EQUAL 0)
      file(REMOVE "${dst}")
      message(FATAL_ERROR "DLSS: ${url}: ${status}")
    endif()
  endif()
  file(SHA256 "${dst}" have)
  if(NOT have STREQUAL sha256)
    file(REMOVE "${dst}")
    message(FATAL_ERROR "DLSS: ${path} has SHA-256 ${have}, expected ${sha256}")
  endif()
endfunction()

function(target_add_dlss target)
  if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|amd64|x86_64)$" OR
     NOT (MSVC OR CMAKE_SYSTEM_NAME STREQUAL "Linux"))
    message(FATAL_ERROR "TEMPEST_BUILD_DLSS: only x86-64 Windows with MSVC and Linux")
  endif()

  dlss_file(license "LICENSE.txt"                    d4216e39ebef5f9b50a6712ebb37beeb5379862a67733a9999c651f21592aaf0)
  dlss_file(header  "include/nvsdk_ngx_defs.h"       ea23f33497cd274860d1c25a97644fce807dcb0037c594547203343103fad03e)
  dlss_file(header  "include/nvsdk_ngx_defs_vk.h"    0a24d0861ace7d6b9362a67b7f08bea1b33ea123c5ce730b19133de8a891d031)
  dlss_file(header  "include/nvsdk_ngx_params.h"     943bc8cc5cdae03b6303016fbad3183636f2335ae27a2d18776798c3b4efabbc)
  dlss_file(header  "include/nvsdk_ngx_vk.h"         2d364ce7132881eb669e9498fd570d74cba563b1fbebc82c235f8e1ad2dd8b6d)
  dlss_file(header  "include/nvsdk_ngx_helpers_vk.h" c192bff72138f12f770db48e12c1d8f712dfc81ea0e8e055ebb27d8dd1b31623)
  if(WIN32)
    # built for the release runtime (/MD): RelWithDebInfo and Release, not Debug
    dlss_file(library "lib/Windows_x86_64/x64/nvsdk_ngx_d.lib" bc43df9ec032004fde681d3e3afd01cde239e03a0125b822e88674c84287f99c)
    dlss_file(runtime "lib/Windows_x86_64/rel/nvngx_dlss.dll"  d00b5b0ab29c3ca101b70c3a5ecb3a01b7ef33766a3383a28a18623083e6123e)
    set(system advapi32 user32)
  else()
    dlss_file(library "lib/Linux_x86_64/libnvsdk_ngx.a"                       d3c50bb0d9624fc35e502a8e929b8fc1e2b505017ebdb84c0d5b627e11a235df)
    dlss_file(runtime "lib/Linux_x86_64/rel/libnvidia-ngx-dlss.so.310.9.16"   30982c937afed85c96b8d313323de9a650a2eec6de1bb0f714b21750f4ce98f6)
    set(system ${CMAKE_DL_LIBS})
  endif()

  get_filename_component(include "${header}" DIRECTORY)
  target_compile_definitions(${target} PRIVATE TEMPEST_BUILD_DLSS)
  target_include_directories(${target} SYSTEM PRIVATE "${include}")
  target_link_libraries(${target} PRIVATE "${library}" ${system})

  # NGX looks for the library beside the executable
  get_filename_component(name "${runtime}" NAME)
  target_append_redist_file("${name}" "${runtime}")
endfunction()
