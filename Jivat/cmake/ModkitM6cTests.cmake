# Phase M6c patch provenance inspector (Mod Hub) & mod reload --data / --full contract.
add_executable(gothic-modkit-m6c-contract EXCLUDE_FROM_ALL tests/modkit_m6c_reload_provenance_contract.cpp)
target_link_libraries(gothic-modkit-m6c-contract PRIVATE Jivat AiBridge)
target_include_directories(gothic-modkit-m6c-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gothic-modkit-m6c-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
if(NOT MSVC)
  target_compile_options(gothic-modkit-m6c-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-m6c
  COMMAND $<TARGET_FILE:gothic-modkit-m6c-contract>
  DEPENDS gothic-modkit-m6c-contract USES_TERMINAL)
