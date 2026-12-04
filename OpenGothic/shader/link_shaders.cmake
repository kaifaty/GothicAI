file(GLOB SOURCES
    "sprv/*.sprv"
  )
list(SORT SOURCES)

set(HEADER     "${CMAKE_CURRENT_BINARY_DIR}/sprv/shader.h")
set(HEADER_TMP "${CMAKE_CURRENT_BINARY_DIR}/sprv/shader.h.tmp")
set(CPP        "${CMAKE_CURRENT_BINARY_DIR}/sprv/shader.cpp")

set(HDR_CONTENT
  "#include <cstdint>\n#include <string_view>\n#include <string>\n#include <stdexcept>\n\nstruct GothicShader {\n  const char* data;\n  size_t      len;\n")

foreach(i ${SOURCES})
  get_filename_component(NAME ${i} NAME)
  string(REPLACE "." "_" CLEAN_NAME ${NAME})
  string(APPEND HDR_CONTENT "  static const GothicShader ${CLEAN_NAME};\n")
endforeach()
string(APPEND HDR_CONTENT "  static GothicShader get(std::string_view name);\n  };\n\n")

string(APPEND HDR_CONTENT "inline GothicShader GothicShader::get(std::string_view name) {\n")
foreach(i ${SOURCES})
  get_filename_component(NAME ${i} NAME)
  string(REPLACE "." "_" CLEAN_NAME ${NAME})
  string(APPEND HDR_CONTENT "  if(\"${NAME}\"==name)\n    return ${CLEAN_NAME};\n")
endforeach()
string(APPEND HDR_CONTENT "  throw std::runtime_error(\"shader not found: \"+std::string(name));\n  }\n")

# Only touch shader.h when the shader symbol table actually changes, avoiding engine C++ rebuilds.
file(WRITE "${HEADER_TMP}" "${HDR_CONTENT}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${HEADER_TMP}" "${HEADER}")
file(REMOVE "${HEADER_TMP}")

# Pack SPIR-V 32-bit words as uint32_t literals (4x fewer C++ tokens than byte arrays, 4-byte aligned).
file(WRITE "${CPP}"
  "#include \"shader.h\"\n"
  "#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__)\n"
  "#error \"SPIR-V word packing assumes little-endian host\"\n"
  "#endif\n")

foreach(i ${SOURCES})
  get_filename_component(NAME ${i} NAME)
  string(REPLACE "." "_" CLEAN_NAME ${NAME})
  file(READ "${i}" SHADER_SPRV HEX)
  string(REGEX REPLACE "([0-9a-f][0-9a-f])([0-9a-f][0-9a-f])([0-9a-f][0-9a-f])([0-9a-f][0-9a-f])" "0x\\4\\3\\2\\1u," SHADER_SPRV "${SHADER_SPRV}")
  file(APPEND "${CPP}" "static const uint32_t SRC_${CLEAN_NAME}[] = {${SHADER_SPRV}};\n")
endforeach()
file(APPEND "${CPP}" "\n")

foreach(i ${SOURCES})
  get_filename_component(NAME ${i} NAME)
  string(REPLACE "." "_" CLEAN_NAME ${NAME})
  file(APPEND "${CPP}" "const GothicShader GothicShader::${CLEAN_NAME} = {reinterpret_cast<const char*>(SRC_${CLEAN_NAME}),sizeof(SRC_${CLEAN_NAME})};\n")
endforeach()
file(APPEND "${CPP}" "\n")
