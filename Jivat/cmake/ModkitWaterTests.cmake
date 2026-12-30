# SDK v4 Water Volumes, Sources/Sinks, Level/Viscosity, Physics, Luau API, Persistence & Sluice Demo contract.
add_executable(gothic-modkit-water-contract EXCLUDE_FROM_ALL tests/modkit_water_contract.cpp)
target_link_libraries(gothic-modkit-water-contract PRIVATE Jivat AiBridge)
target_include_directories(gothic-modkit-water-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gothic-modkit-water-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
target_compile_definitions(gothic-modkit-water-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-water-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-water
  COMMAND $<TARGET_FILE:gothic-modkit-water-contract>
  DEPENDS gothic-modkit-water-contract USES_TERMINAL)
