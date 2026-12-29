include(FetchContent)
# Offline builds can set FETCHCONTENT_SOURCE_DIR_YOJIMBO to this checkout.
FetchContent_Declare(yojimbo
  GIT_REPOSITORY https://github.com/mas-bandwidth/yojimbo.git
  GIT_TAG 15dd2488d17ff21d0b6d5c1579485ae80aa63b07
  GIT_SUBMODULES "")
set(YOJIMBO_BUILD_TESTS OFF)
set(YOJIMBO_INSTALL OFF)
FetchContent_MakeAvailable(yojimbo)

add_library(jivat-network STATIC session.cpp)
target_compile_features(jivat-network PUBLIC cxx_std_20)
target_include_directories(jivat-network PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(jivat-network PRIVATE Yojimbo::yojimbo)
# The inline serializers require the same floating-point rules as Yojimbo.
if(MSVC)
  target_compile_options(jivat-network PRIVATE /fp:precise)
else()
  target_compile_options(jivat-network PRIVATE -ffp-contract=off)
endif()

add_executable(gothic-network-contract EXCLUDE_FROM_ALL ../tests/network_contract.cpp)
target_link_libraries(gothic-network-contract PRIVATE jivat-network)
add_custom_target(check-network
  COMMAND $<TARGET_FILE:gothic-network-contract>
  DEPENDS gothic-network-contract USES_TERMINAL)

target_sources(jivat-network PRIVATE replication.cpp)
target_include_directories(jivat-network PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/../common")
add_executable(gothic-replication-contract EXCLUDE_FROM_ALL ../tests/replication_contract.cpp)
target_link_libraries(gothic-replication-contract PRIVATE jivat-network)
add_custom_target(check-replication
  COMMAND $<TARGET_FILE:gothic-replication-contract>
  DEPENDS gothic-replication-contract USES_TERMINAL)
