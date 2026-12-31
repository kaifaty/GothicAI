# Split the RPG framework layer out of Jivat into `engine-rpg` and verify at link time
# that it depends only on `engine-platform`, `society-core`, and Luau — with zero symbols from
# `gothic`, `import`, `bridge`, or `tools`.
if(NOT EXISTS "${guard_rules}")
  message(WARNING "Engine RPG library and link check skipped: no layer rules at ${guard_rules}")
  target_link_libraries(Jivat society-core Luau.VM Luau.Compiler)
  return()
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${guard_rules}")
engine_layer_guard_read_rules("${guard_rules}" rpg_patterns rpg_layers rpg_regexes)
set(rpg_sources)
set(modkit_sources)
foreach(source IN LISTS JIVAT_SOURCES ObjCSOURCES)
  file(RELATIVE_PATH relative "${CMAKE_CURRENT_SOURCE_DIR}" "${source}")
  engine_layer_guard_layer_of("${relative}" "${rpg_regexes}" "${rpg_layers}" layer)
  if(layer STREQUAL "rpg")
    list(APPEND rpg_sources "${source}")
  elseif(layer STREQUAL "modkit")
    list(APPEND modkit_sources "${source}")
  endif()
endforeach()
get_target_property(remaining_game_sources Jivat SOURCES)
list(REMOVE_ITEM remaining_game_sources ${rpg_sources} ${modkit_sources})
set_property(TARGET Jivat PROPERTY SOURCES "${remaining_game_sources}")

set(manifest_sources "${CMAKE_CURRENT_SOURCE_DIR}/common/modkit/manifest.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/modkit/modversion.cpp")
list(REMOVE_ITEM modkit_sources ${manifest_sources})
add_library(engine-modkit STATIC ${manifest_sources})
target_include_directories(engine-modkit PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/common")
target_include_directories(engine-modkit SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include")

add_executable(gothic-manifest-contract EXCLUDE_FROM_ALL tests/manifest_contract.cpp)
target_link_libraries(gothic-manifest-contract PRIVATE engine-modkit)
target_include_directories(gothic-manifest-contract SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include")
target_compile_definitions(gothic-manifest-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
engine_link_map_check(gothic-manifest-contract "modkit")
add_custom_target(check-manifest
  COMMAND $<TARGET_FILE:gothic-manifest-contract>
  DEPENDS gothic-manifest-contract USES_TERMINAL)
add_dependencies(check-standalone-game check-manifest)

add_library(engine-modkit-runtime STATIC ${modkit_sources})
target_include_directories(engine-modkit-runtime SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include")
target_link_libraries(engine-modkit-runtime PUBLIC engine-modkit engine-platform Luau.VM Luau.Compiler)
# Choose the game stack at the application boundary. Terrain preparation
# is a separate operation and must never pull the RPG host into engine-game.
add_executable(engine-game EXCLUDE_FROM_ALL
  application/main.cpp application/gamescene.cpp application/gameservices.cpp
  application/gamescript.cpp application/gamewindow.cpp)
target_link_libraries(engine-game PRIVATE engine-modkit-runtime)
target_include_directories(engine-game SYSTEM BEFORE PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include")
if(MSVC)
  target_sources(engine-game PRIVATE "${CMAKE_CURRENT_LIST_DIR}/utf8.manifest")
else()
  target_compile_options(engine-game PRIVATE -Wall -Wconversion -Werror)
endif()
engine_link_map_check(engine-game "platform;modkit")

add_executable(gothic-package-contract EXCLUDE_FROM_ALL tests/package_contract.cpp)
target_link_libraries(gothic-package-contract PRIVATE engine-modkit-runtime)
target_compile_definitions(gothic-package-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
engine_link_map_check(gothic-package-contract "platform;modkit")

add_executable(gothic-portalrooms-contract EXCLUDE_FROM_ALL tests/portalrooms_contract.cpp)
target_link_libraries(gothic-portalrooms-contract PRIVATE gothic-base-runtime)
target_include_directories(gothic-portalrooms-contract PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/common")
if(MSVC)
  target_compile_options(gothic-portalrooms-contract PRIVATE /fp:precise)
else()
  target_compile_options(gothic-portalrooms-contract PRIVATE -Wall -Wconversion -Werror -ffp-contract=off)
endif()
add_custom_target(check-portalrooms
  COMMAND $<TARGET_FILE:gothic-portalrooms-contract>
  DEPENDS gothic-portalrooms-contract USES_TERMINAL)

add_library(engine-rpg STATIC ${rpg_sources})
foreach(property COMPILE_OPTIONS COMPILE_DEFINITIONS INCLUDE_DIRECTORIES)
  get_target_property(value Jivat ${property})
  if(value)
    set_property(TARGET engine-rpg PROPERTY ${property} "${value}")
  endif()
endforeach()
target_include_directories(engine-rpg PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/ai_bridge")
target_include_directories(engine-rpg SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include")
target_link_libraries(engine-rpg PUBLIC engine-modkit-runtime gothic-rpg-runtime society-core StoryGraphRuntime)
target_link_libraries(Jivat engine-rpg)

set(rpg_link_main "${CMAKE_CURRENT_BINARY_DIR}/engine-rpg-link.cpp")
file(CONFIGURE OUTPUT "${rpg_link_main}" CONTENT "int main() {}\n")
add_executable(engine-rpg-link "${rpg_link_main}")
if(MSVC)
  target_link_libraries(engine-rpg-link PRIVATE engine-rpg)
  target_link_options(engine-rpg-link PRIVATE
    "/WHOLEARCHIVE:$<TARGET_FILE:engine-rpg>" /OPT:NOREF /INCREMENTAL:NO)
elseif(APPLE)
  target_link_libraries(engine-rpg-link PRIVATE engine-rpg)
  target_link_options(engine-rpg-link PRIVATE "LINKER:-force_load,$<TARGET_FILE:engine-rpg>")
else()
  target_link_libraries(engine-rpg-link PRIVATE
    "-Wl,--whole-archive" engine-rpg "-Wl,--no-whole-archive")
endif()
engine_link_map_check(engine-rpg-link "platform;modkit;rpg")
foreach(target Gothic2Notr gothic-body-runner)
  if(TARGET ${target})
    add_dependencies(${target} engine-rpg-link)
  endif()
endforeach()
