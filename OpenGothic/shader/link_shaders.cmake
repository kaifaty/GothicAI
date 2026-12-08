file(GLOB SOURCES
    "sprv/*.sprv"
  )
list(SORT SOURCES)

set(HEADER     "${CMAKE_CURRENT_BINARY_DIR}/sprv/shader.h")
set(HEADER_TMP "${CMAKE_CURRENT_BINARY_DIR}/sprv/shader.h.tmp")
set(CPP        "${CMAKE_CURRENT_BINARY_DIR}/sprv/shader.cpp")

set(HDR_CONTENT
  "#include <cstdint>\n#include <string_view>\n\nstruct GothicShader {\n  const char* data;\n  size_t      len;\n")

set(SHADER_NAMES "")
foreach(i ${SOURCES})
  get_filename_component(NAME ${i} NAME)
  list(APPEND SHADER_NAMES "${NAME}")
  string(REPLACE "." "_" CLEAN_NAME ${NAME})
  string(APPEND HDR_CONTENT "  static const GothicShader ${CLEAN_NAME};\n")
endforeach()
string(APPEND HDR_CONTENT "  static GothicShader get(std::string_view name);\n  };\n")
list(SORT SHADER_NAMES)

# Only touch shader.h when the shader symbol table actually changes, avoiding engine C++ rebuilds.
file(WRITE "${HEADER_TMP}" "${HDR_CONTENT}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${HEADER_TMP}" "${HEADER}")
file(REMOVE "${HEADER_TMP}")

# Pack SPIR-V 32-bit words as uint32_t literals (4x fewer C++ tokens than byte arrays, 4-byte aligned).
file(WRITE "${CPP}"
  "#include \"shader.h\"\n"
  "#include <algorithm>\n"
  "#include <stdexcept>\n"
  "#include <string>\n"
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

set(TABLE_CONTENT "\nnamespace {\nstruct ShaderTableEntry {\n  std::string_view    name;\n  const GothicShader* shader;\n  };\nstatic const ShaderTableEntry kShaderTable[] = {\n")
foreach(NAME ${SHADER_NAMES})
  string(REPLACE "." "_" CLEAN_NAME ${NAME})
  string(APPEND TABLE_CONTENT "  {\"${NAME}\", &GothicShader::${CLEAN_NAME}},\n")
endforeach()
string(APPEND TABLE_CONTENT
  "};\n}\n\n"
  "GothicShader GothicShader::get(std::string_view name) {\n"
  "  constexpr size_t count = sizeof(kShaderTable) / sizeof(kShaderTable[0]);\n"
  "  const auto* begin = kShaderTable;\n"
  "  const auto* end   = kShaderTable + count;\n"
  "  const auto* it = std::lower_bound(begin, end, name, [](const ShaderTableEntry& e, std::string_view key) {\n"
  "    return e.name < key;\n"
  "    });\n"
  "  if(it != end && it->name == name)\n"
  "    return *it->shader;\n"
  "  throw std::runtime_error(\"shader not found: \" + std::string(name));\n"
  "  }\n")
file(APPEND "${CPP}" "${TABLE_CONTENT}")
