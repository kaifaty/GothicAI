# An update of two dependent mods on a save of the previous versions: `gothic-mod check-upgrade` and a real GameSession.
add_executable(gothic-modkit-upgrade-contract EXCLUDE_FROM_ALL tests/modkit_upgrade_contract.cpp tools/mod_upgrade.cpp)
target_link_libraries(gothic-modkit-upgrade-contract PRIVATE Jivat AiBridge)
target_include_directories(gothic-modkit-upgrade-contract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gothic-modkit-upgrade-contract SYSTEM BEFORE PRIVATE ${PROJECT_SOURCE_DIR}/../sdk/content/native/lib/rapidjson/include)
target_compile_definitions(gothic-modkit-upgrade-contract PRIVATE MODKIT_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT MSVC)
  target_compile_options(gothic-modkit-upgrade-contract PRIVATE -Wall -Wconversion -Werror)
endif()
add_custom_target(check-modkit-upgrade
  COMMAND $<TARGET_FILE:gothic-modkit-upgrade-contract>
  DEPENDS gothic-modkit-upgrade-contract USES_TERMINAL)
