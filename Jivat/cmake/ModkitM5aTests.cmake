# Phase M5a declarative items, spells, statuses & multi-script Luau effects contract.
add_executable(gothic-modkit-m5a-contract EXCLUDE_FROM_ALL tests/modkit_m5a_effects_contract.cpp)
target_link_libraries(gothic-modkit-m5a-contract PRIVATE Jivat AiBridge)
target_include_directories(gothic-modkit-m5a-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gothic-modkit-m5a-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
target_compile_definitions(gothic-modkit-m5a-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-m5a-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-m5a
  COMMAND $<TARGET_FILE:gothic-modkit-m5a-contract>
  DEPENDS gothic-modkit-m5a-contract USES_TERMINAL)
