# Phase M6a unified SDK v4.0 single-source-of-truth & sdk_api compatibility contract.
add_executable(gothic-modkit-m6a-contract EXCLUDE_FROM_ALL tests/modkit_m6_sdk_contract.cpp)
target_link_libraries(gothic-modkit-m6a-contract PRIVATE Jivat AiBridge)
target_include_directories(gothic-modkit-m6a-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gothic-modkit-m6a-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
target_compile_definitions(gothic-modkit-m6a-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-m6a-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-m6a
  COMMAND $<TARGET_FILE:gothic-modkit-m6a-contract>
  DEPENDS gothic-modkit-m6a-contract USES_TERMINAL)
