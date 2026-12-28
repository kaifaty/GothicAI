# Phase M6e end-to-end total-conversion / patch-mod contract & SDK v3 documentation parity.
add_executable(gothic-modkit-m6e-contract EXCLUDE_FROM_ALL tests/modkit_m6_e2e_contract.cpp)
target_link_libraries(gothic-modkit-m6e-contract PRIVATE Jivat AiBridge)
target_include_directories(gothic-modkit-m6e-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gothic-modkit-m6e-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
target_compile_definitions(gothic-modkit-m6e-contract PRIVATE MODKIT_REPO_ROOT="${PROJECT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-m6e-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-m6e
  COMMAND $<TARGET_FILE:gothic-modkit-m6e-contract>
  DEPENDS gothic-modkit-m6e-contract USES_TERMINAL)
