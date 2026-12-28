# What every build with gothic-base-runtime adds after BaseImport.cmake: the runtime manifest reading and the cooked
# chunks (.wcb), the catalogue start, world cloth, and the MSVC flag for the base C sources. One list for the game
# (CMakeLists.txt), content-convert (scripts/convert) and the standalone storygraph (ai_bridge/storygraph): a source
# added to one copy only once broke the others' link. Runtime-only sources and flags stay outside the importer digest.
get_filename_component(BASE_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
include(${CMAKE_CURRENT_LIST_DIR}/ClusterLod.cmake)
target_link_libraries(gothic-base-runtime PRIVATE gothic-cluster-lod)
target_include_directories(gothic-base-runtime PUBLIC "${BASE_ROOT}/common" "${BASE_ROOT}/lib/Tempest/Engine/include")
if(TARGET Tempest)
  target_link_libraries(gothic-base-runtime PUBLIC Tempest)
else()
  target_sources(gothic-base-runtime PRIVATE "${BASE_ROOT}/lib/Tempest/Engine/utility/log.cpp")
endif()
# Keep chunk reader rounding consistent with gltfmesh.cpp in gothic-content-codecs.
set_property(SOURCE "${BASE_ROOT}/common/worldchunksruntime.cpp"
  APPEND PROPERTY COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/fp:precise,-ffp-contract=off>")
target_sources(gothic-base-runtime PRIVATE "${BASE_ROOT}/common/worldchunksruntime.cpp"
  "${BASE_ROOT}/common/worldentitiesauthored.cpp"
  "${BASE_ROOT}/common/worldentityarchive.cpp"
  "${BASE_ROOT}/common/worldchunkbinary.cpp" "${BASE_ROOT}/common/worldchunkindex.cpp" "${BASE_ROOT}/common/worldchunkcook.cpp"
  "${BASE_ROOT}/common/worldchunkassemble.cpp" "${BASE_ROOT}/common/worldchunkcookedsource.cpp"
  "${BASE_ROOT}/common/worldchunkcatalogue.cpp" "${BASE_ROOT}/common/meshclusterlod.cpp"
  "${BASE_ROOT}/common/worldfartilebundle.cpp")
include(${CMAKE_CURRENT_LIST_DIR}/WorldCloth.cmake)
if(MSVC AND TARGET gothic-base-import)
  # basemusic.c/musicnativeimport.c/musicnative.c (import only) read dmusic's private structs
  # with C11 _Atomic counters; dmusic opts its own sources in the same way.
  target_compile_options(gothic-base-import PRIVATE $<$<COMPILE_LANGUAGE:C>:/experimental:c11atomics>)
endif()
