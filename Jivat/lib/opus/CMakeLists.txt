# Portable decoder and local Ogg file I/O. Share libogg with Tempest's Vorbis reader.
file(GLOB sources CONFIGURE_DEPENDS codec/src/*.c codec/celt/*.c codec/silk/*.c file/src/*.c)
add_library(music-opus STATIC ${sources})
target_compile_definitions(music-opus PRIVATE OPUS_BUILD USE_ALLOCA ENABLE_HARDENING OP_DISABLE_HTTP)
target_include_directories(music-opus PRIVATE codec/src codec/celt codec/silk)
target_include_directories(music-opus SYSTEM PUBLIC
  codec/include file/include . ../Tempest/Engine/thirdparty/minivorbis)
target_link_libraries(music-opus PRIVATE minivorbis)
install(FILES codec/COPYING DESTINATION share/licenses/Jivat/opus)
install(FILES file/COPYING DESTINATION share/licenses/Jivat/opusfile)
