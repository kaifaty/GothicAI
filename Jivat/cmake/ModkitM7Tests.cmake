# Phase M7 unified ModGameRules + RpgStoryProgramRunner (Option A) contract.
add_executable(gothic-modkit-m7-contract EXCLUDE_FROM_ALL tests/modkit_m7_contract.cpp)
target_link_libraries(gothic-modkit-m7-contract PRIVATE Jivat AiBridge)
target_include_directories(gothic-modkit-m7-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gothic-modkit-m7-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
target_compile_definitions(gothic-modkit-m7-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-m7-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-m7
  COMMAND $<TARGET_FILE:gothic-modkit-m7-contract>
  DEPENDS gothic-modkit-m7-contract USES_TERMINAL)
