# Phase M5c declarative routines, states, activities & lifecycle Luau hooks contract.
add_executable(gothic-modkit-m5c-contract EXCLUDE_FROM_ALL tests/modkit_m5c_routines_contract.cpp)
target_link_libraries(gothic-modkit-m5c-contract PRIVATE Jivat AiBridge)
target_include_directories(gothic-modkit-m5c-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gothic-modkit-m5c-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
target_compile_definitions(gothic-modkit-m5c-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-m5c-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-m5c
  COMMAND $<TARGET_FILE:gothic-modkit-m5c-contract>
  DEPENDS gothic-modkit-m5c-contract USES_TERMINAL)
