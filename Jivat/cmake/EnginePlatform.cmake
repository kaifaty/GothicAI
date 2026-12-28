# Split only the existing game source list, after all its compile settings are known.
# EngineLayerGuard.cmake has already defined the shared LAYER_RULES reader/classifier.
if(NOT EXISTS "${guard_rules}")
  message(WARNING "Engine platform library and link check skipped: no layer rules at ${guard_rules}")
  target_link_libraries(gothic-base-runtime PUBLIC gothic-record-codecs)
  return()
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${guard_rules}")
engine_layer_guard_read_rules("${guard_rules}" platform_patterns platform_layers platform_regexes)
# Split the application build after the source guards have seen the full list.
# BaseImport.cmake and VideoImport.cmake are format inputs. Keep the platform
# readers under their original target so video and island content inherit only those.
get_target_property(base_sources gothic-base-runtime SOURCES)
set(base_rpg_sources)
set(base_import_sources)
foreach(source IN LISTS base_sources)
  file(RELATIVE_PATH relative "${CMAKE_CURRENT_SOURCE_DIR}" "${source}")
  engine_layer_guard_layer_of("${relative}" "${platform_regexes}" "${platform_layers}" layer)
  if(layer STREQUAL "rpg" OR layer STREQUAL "import")
    list(APPEND base_${layer}_sources "${source}")
  elseif(NOT layer STREQUAL "platform")
    message(FATAL_ERROR "Unexpected ${layer} source in gothic-base-runtime: ${relative}")
  endif()
endforeach()
list(REMOVE_ITEM base_sources ${base_rpg_sources} ${base_import_sources})
set_property(TARGET gothic-base-runtime PROPERTY SOURCES "${base_sources}")
foreach(layer rpg import)
  if(layer STREQUAL "import" AND NOT TARGET gothic-base-import)
    continue()
  endif()
  add_library(gothic-${layer}-runtime STATIC EXCLUDE_FROM_ALL ${base_${layer}_sources})
  target_include_directories(gothic-${layer}-runtime SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include")
  target_link_libraries(gothic-${layer}-runtime PUBLIC gothic-base-runtime)
  if(NOT MSVC)
    target_compile_options(gothic-${layer}-runtime PRIVATE -Wall -Wconversion)
  endif()
endforeach()
target_link_libraries(gothic-rpg-runtime PUBLIC gothic-record-codecs)
if(TARGET gothic-base-import)
  target_link_libraries(gothic-base-import PUBLIC gothic-rpg-runtime gothic-import-runtime)
endif()

set(platform_sources)
foreach(source IN LISTS JIVAT_SOURCES ObjCSOURCES)
  file(RELATIVE_PATH relative "${CMAKE_CURRENT_SOURCE_DIR}" "${source}")
  engine_layer_guard_layer_of("${relative}" "${platform_regexes}" "${platform_layers}" layer)
  if(layer STREQUAL "platform")
    list(APPEND platform_sources "${source}")
  endif()
endforeach()
get_target_property(game_sources Jivat SOURCES)
list(REMOVE_ITEM game_sources ${platform_sources})
set_property(TARGET Jivat PROPERTY SOURCES "${game_sources}")
add_library(engine-platform STATIC ${platform_sources})
target_link_libraries(engine-platform PRIVATE meshoptimizer)
target_sources(engine-platform PRIVATE "${PLACED_CENSUS_BUILDER_HEADER}")
foreach(property COMPILE_OPTIONS COMPILE_DEFINITIONS INCLUDE_DIRECTORIES)
  get_target_property(value Jivat ${property})
  if(value)
    set_property(TARGET engine-platform PROPERTY ${property} "${value}")
  endif()
endforeach()
# COMPILE_DEFINITIONS above only affects the library itself. Its consumers also instantiate
# WorldView, whose embedded RtScene has additional fields in profiling builds.
if(JIVAT_ENABLE_FRAME_PROFILE)
  target_compile_definitions(engine-platform INTERFACE JIVAT_ENABLE_FRAME_PROFILE=1)
endif()
# CMake exposes no target property for PRIVATE SYSTEM include directories.
target_include_directories(engine-platform SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include")
# Explicit current link inputs: vendored libraries, generated platform shader data, OS
# libraries and the base and video readers. SOURCE_DIR alone would reject miniz, which is
# created in the root directory. New dependencies require an intentional review here.
set(platform_allowed_dependencies
  GothicShaders edd_dbg Tempest miniz minivorbis zlibstatic Recast Detour Jolt
  shlwapi DbgHelp ws2_32 -lpthread -ldl "-framework AppKit"
  gothic-base-runtime gothic-video-runtime)
get_target_property(platform_dependencies Jivat LINK_LIBRARIES)
# The VM and the game's authored story runtime belong to Jivat only.
list(REMOVE_ITEM platform_dependencies gothic-daedalus gothic-script-state StoryGraphRuntime)
foreach(dependency IN LISTS platform_dependencies)
  if(NOT dependency IN_LIST platform_allowed_dependencies)
    message(FATAL_ERROR "engine-platform: Jivat dependency '${dependency}' is not an allowed platform link input. "
      "Keep RPG, Gothic and bridge libraries on Jivat only. Review new vendored/system dependencies "
      "before adding them to platform_allowed_dependencies in cmake/EnginePlatform.cmake.")
  endif()
endforeach()
target_link_libraries(engine-platform PUBLIC ${platform_dependencies})
# Jivat uses the plain signature, whose interface is public by default.
target_link_libraries(Jivat engine-platform)

# Archive member names come from the actual runtime source lists, never a second layer list.
set(members)
foreach(runtime gothic-content-codecs gothic-definition-codecs gothic-record-codecs gothic-base-runtime gothic-video-runtime gothic-rpg-runtime gothic-import-runtime)
  if(NOT TARGET ${runtime})
    continue()
  endif()
  get_target_property(sources ${runtime} SOURCES)
  get_target_property(source_dir ${runtime} SOURCE_DIR)
  foreach(source IN LISTS sources)
    if(NOT source MATCHES "\\.(cpp|c|mm)$")
      continue()
    endif()
    get_filename_component(absolute "${source}" ABSOLUTE BASE_DIR "${source_dir}")
    file(RELATIVE_PATH relative "${CMAKE_CURRENT_SOURCE_DIR}" "${absolute}")
    get_filename_component(name "${source}" NAME)
    if(MSVC)
      list(APPEND members "${runtime}|${name}.obj|${relative}")
    else()
      list(APPEND members "${runtime}|${name}.o|${relative}")
    endif()
  endforeach()
endforeach()
set(ENGINE_LINK_MAP_INPUTS "${CMAKE_CURRENT_BINARY_DIR}/engine-platform-map-inputs.cmake")
set(ENGINE_LINK_MAP_CHECK "${CMAKE_CURRENT_LIST_DIR}/EnginePlatformMap.cmake")
file(GENERATE OUTPUT "${ENGINE_LINK_MAP_INPUTS}" CONTENT
  "set(PLATFORM_RULES [==[${guard_rules}]==])\nset(PLATFORM_MEMBERS [==[${members}]==])\n")

# The link map of a program of the platform: an undefined symbol fails the link, and after it every object of the
# runtime archives the linker took must be of `layers` (a ;-list), else the
# build fails. engine-platform-link takes the platform alone, engine-island (Island.cmake) the platform and the island.
function(engine_link_map_check target layers)
  set(map "${CMAKE_CURRENT_BINARY_DIR}/${target}-$<CONFIG>.map")
  set(format native)
  if(MSVC)
    target_link_options(${target} PRIVATE "/MAP:${map}")
    if(NOT CMAKE_GENERATOR MATCHES "^(Ninja|.*Makefiles.*)$")
      message(WARNING "${target}: mixed-runtime map check disabled for ${CMAKE_GENERATOR}; "
        "linker output capture requires single-config Ninja or Makefiles; the link itself remains")
      return()
    endif()
    # /MAP lists public symbols only. Full /VERBOSE records archive extraction before
    # /OPT:REF and /OPT:ICF remove/fold COMDATs, including objects absent from /MAP.
    # /VERBOSE:LIB only lists searched libraries on current MSVC.
    # An incremental relink can reuse .ilk state without emitting the Loaded
    # records checked below. Keep incremental compilation, but relink fully.
    target_link_options(${target} PRIVATE /VERBOSE /INCREMENTAL:NO)
    # RULE_LAUNCH_LINK does not promise generator expressions on CMake 3.20.
    set(map "${CMAKE_CURRENT_BINARY_DIR}/${target}-${CMAKE_BUILD_TYPE}.map.link.log")
    set(format MSVC)
    # The rule wrapper installs capture directly around link.exe, before vs_link_exe
    # can suppress its output. Keep the manifest command and support CMake 3.20.
    set_property(TARGET ${target} PROPERTY RULE_LAUNCH_LINK
      "\"${CMAKE_COMMAND}\" \"-DPLATFORM_CAPTURE_LOG=${map}\" -P \"${ENGINE_LINK_MAP_CHECK}\" --")
  elseif(APPLE)
    target_link_options(${target} PRIVATE "LINKER:-map,${map}" "LINKER:-undefined,error")
  else()
    target_link_options(${target} PRIVATE "LINKER:-Map,${map}" "LINKER:--no-undefined")
  endif()
  string(REPLACE ";" "," allowed "${layers}")
  string(REPLACE ";" " or " named "${layers}")
  set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS
    "${ENGINE_LINK_MAP_CHECK}" "${ENGINE_LINK_MAP_INPUTS}" "${guard_rules}" "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/EngineLayerGuard.cmake")
  add_custom_command(TARGET ${target} POST_BUILD
    COMMAND "${CMAKE_COMMAND}" "-DPLATFORM_MAP=${map}" "-DPLATFORM_INPUTS=${ENGINE_LINK_MAP_INPUTS}"
      "-DPLATFORM_TARGET=${target}" "-DPLATFORM_LAYERS=${allowed}" "-DPLATFORM_MAP_FORMAT=${format}"
      -P "${ENGINE_LINK_MAP_CHECK}"
    COMMENT "Checking ${target}: mixed runtime objects must belong to ${named}"
    VERBATIM)
endfunction()

set(link_main "${CMAKE_CURRENT_BINARY_DIR}/engine-platform-link.cpp")
file(CONFIGURE OUTPUT "${link_main}" CONTENT "int main() {}\n")
add_executable(engine-platform-link "${link_main}")
if(MSVC)
  target_link_libraries(engine-platform-link PRIVATE engine-platform)
  target_link_options(engine-platform-link PRIVATE
    "/WHOLEARCHIVE:$<TARGET_FILE:engine-platform>" /OPT:NOREF /INCREMENTAL:NO)
elseif(APPLE)
  target_link_libraries(engine-platform-link PRIVATE engine-platform)
  target_link_options(engine-platform-link PRIVATE "LINKER:-force_load,$<TARGET_FILE:engine-platform>")
else()
  target_link_libraries(engine-platform-link PRIVATE
    "-Wl,--whole-archive" engine-platform "-Wl,--no-whole-archive")
endif()
engine_link_map_check(engine-platform-link platform)
foreach(target Gothic2Notr gothic-body-runner)
  if(TARGET ${target})
    add_dependencies(${target} engine-platform-link)
  endif()
endforeach()

# A prepared meadow, free camera and scene checkpoint with no game or mod host.
add_executable(gothic-scene-contract EXCLUDE_FROM_ALL tests/scene_contract.cpp)
target_link_libraries(gothic-scene-contract PRIVATE engine-platform)
target_include_directories(gothic-scene-contract SYSTEM BEFORE PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include")
if(NOT MSVC)
  target_compile_options(gothic-scene-contract PRIVATE -Wall -Wconversion -Werror)
endif()
engine_link_map_check(gothic-scene-contract platform)
