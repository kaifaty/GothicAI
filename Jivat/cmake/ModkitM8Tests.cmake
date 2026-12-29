if(JIVAT_BUILD_TOOLS)
  # Phase M8a unified StoryIR + world.enter/leave + save v60 contract.
  add_executable(gothic-modkit-m8a-contract EXCLUDE_FROM_ALL tests/modkit_m8a_contract.cpp)
  target_link_libraries(gothic-modkit-m8a-contract PRIVATE Jivat AiBridge gothic-base-import)
  target_include_directories(gothic-modkit-m8a-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_include_directories(gothic-modkit-m8a-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
  target_compile_definitions(gothic-modkit-m8a-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
  if(NOT MSVC)
    target_compile_options(gothic-modkit-m8a-contract PRIVATE -Wall -Wconversion -Werror)
  endif()
  add_custom_target(check-modkit-m8a
    COMMAND $<TARGET_FILE:gothic-modkit-m8a-contract>
    DEPENDS gothic-modkit-m8a-contract USES_TERMINAL)
endif()

# Phase M8b data-driven RPG ecology/rules + FastFlag-gated Luau AI hooks contract.
add_executable(gothic-modkit-m8b-contract EXCLUDE_FROM_ALL tests/modkit_m8b_contract.cpp)
target_link_libraries(gothic-modkit-m8b-contract PRIVATE Jivat AiBridge)
target_include_directories(gothic-modkit-m8b-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gothic-modkit-m8b-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
target_compile_definitions(gothic-modkit-m8b-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-m8b-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-m8b
  COMMAND $<TARGET_FILE:gothic-modkit-m8b-contract>
  DEPENDS gothic-modkit-m8b-contract USES_TERMINAL)

# Phase M8c parameterized melee/archery/nav/VOB physics + combat.dodge hook contract.
add_executable(gothic-modkit-m8c-contract EXCLUDE_FROM_ALL tests/modkit_m8c_contract.cpp)
target_link_libraries(gothic-modkit-m8c-contract PRIVATE Jivat AiBridge)
target_include_directories(gothic-modkit-m8c-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gothic-modkit-m8c-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
target_compile_definitions(gothic-modkit-m8c-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-m8c-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-m8c
  COMMAND $<TARGET_FILE:gothic-modkit-m8c-contract>
  DEPENDS gothic-modkit-m8c-contract USES_TERMINAL)
