# Phase M5d declarative story, quests, dialogs, chapters & world triggers contract.
add_executable(gothic-modkit-m5d-contract EXCLUDE_FROM_ALL tests/modkit_m5d_story_contract.cpp)
target_link_libraries(gothic-modkit-m5d-contract PRIVATE Jivat AiBridge)
target_include_directories(gothic-modkit-m5d-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gothic-modkit-m5d-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
target_compile_definitions(gothic-modkit-m5d-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-m5d-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-m5d
  COMMAND $<TARGET_FILE:gothic-modkit-m5d-contract>
  DEPENDS gothic-modkit-m5d-contract USES_TERMINAL)
