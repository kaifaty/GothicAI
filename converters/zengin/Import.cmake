# The four Dx8 files keep the game's old compile context: TSF_NO_STDIO (the root add_definitions) and
# no floating-point contraction (inherited there from Jolt's PUBLIC options), without linking Jolt.
# hydra.cpp includes the engine's TinySoundFont by explicit path; GothicKit's <tsf.h> stays its own.
set_source_files_properties(
  "${BASE_ROOT}/common/dmusic/dlscollection.cpp" "${BASE_ROOT}/common/dmusic/wave.cpp"
  "${BASE_ROOT}/common/dmusic/soundfont.cpp" "${BASE_ROOT}/common/dmusic/hydra.cpp"
  "${BASE_ROOT}/common/dmusic/mixer.cpp" "${BASE_ROOT}/common/import/musicrender.cpp"
  PROPERTIES COMPILE_DEFINITIONS TSF_NO_STDIO
             COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/fp:precise,-ffp-contract=off>")
# The musicnative sources see dmusic's private structs (_Internal.h, thread/Thread.h): it must use the C11-thread
# backend the linked dmusic target was built with. Only that one private choice is mirrored.
get_target_property(BASE_DMUSIC_DEFINITIONS dmusic COMPILE_DEFINITIONS)
if("_DM_USE_NATIVE_THREAD=1" IN_LIST BASE_DMUSIC_DEFINITIONS)
  set_property(SOURCE "${BASE_ROOT}/common/musicnative.c" "${BASE_ROOT}/common/musicnativeimport.c"
    APPEND PROPERTY COMPILE_DEFINITIONS _DM_USE_NATIVE_THREAD=1)
endif()
set(BASE_IMPORT_SOURCES ${BASE_SOURCES})
list(REMOVE_ITEM BASE_IMPORT_SOURCES ${BASE_RUNTIME_SOURCES})
list(TRANSFORM BASE_IMPORT_SOURCES PREPEND "${BASE_ROOT}/")
# BaseFormat still hashes every implementation. Compile each source in its owning library only.
foreach(owner gothic-content-codecs gothic-definition-codecs gothic-record-codecs gothic-program-codec
              gothic-npc-snapshot gothic-story-import gothic-offline-bindings)
  get_target_property(owned ${owner} SOURCES)
  list(REMOVE_ITEM BASE_IMPORT_SOURCES ${owned})
endforeach()
add_library(gothic-base-import STATIC ${BASE_IMPORT_SOURCES})
target_sources(gothic-base-import PRIVATE "${BASE_ROOT}/common/import/basegothic_ai.cpp"
  "${BASE_ROOT}/tools/nativeworldplacementimport.cpp")
target_link_libraries(gothic-base-import PUBLIC gothic-story-import)
target_link_libraries(gothic-base-import PUBLIC gothic-base-runtime)
target_include_directories(gothic-base-import PUBLIC "${CMAKE_CURRENT_LIST_DIR}" "${BASE_ROOT}/common" "${BASE_ROOT}/lib/Tempest/Engine/include")
target_include_directories(gothic-base-import PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/baseimport-generated")
target_include_directories(gothic-base-import SYSTEM PRIVATE "${BASE_ROOT}/lib/rapidjson/include" "${BASE_ROOT}/lib/miniz"
  "${BASE_ROOT}/lib/TinySoundFont" "${BASE_ROOT}/lib/dmusic/src" "${BASE_ROOT}/lib/dmusic/vendor/TinySoundFont")
target_compile_definitions(gothic-base-import PRIVATE TSF_NO_STDIO)
# The source manifest runs the game's dmusic loader (target `dmusic`, static, added by the
# including project) and reads its parsed structures, which need C11.
set_target_properties(gothic-base-import PROPERTIES C_STANDARD 11)
target_link_libraries(gothic-base-import PUBLIC zenkit miniz dmusic)
# Import tools can link ZenKit's Squish alongside Tempest's
# different version. Keep both implementations and give the import copy its own symbols.
target_compile_definitions(squish PRIVATE squish=gothic_import_squish)
target_compile_definitions(zenkit PRIVATE squish=gothic_import_squish)
if(NOT MSVC)
  target_compile_options(gothic-base-import PRIVATE -Wall -Wconversion)
endif()
