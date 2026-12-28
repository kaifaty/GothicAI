#include "sourcefile.h"

#include "utils/fileutil.h"

#include <filesystem>
#include <fstream>
#include <stdexcept>

std::vector<uint8_t> Dx8::openSourceFile(const std::vector<std::u16string>& paths, const char16_t* file,
                                         std::u16string& openedPath) {
  for(const auto& path:paths) {
    auto filepath = FileUtil::nestedPath(path,{file},FileUtil::Directory::FT_File);
    std::ifstream input(std::filesystem::path(filepath),std::ios::binary|std::ios::ate);
    if(!input)
      continue;
    const auto size = input.tellg();
    if(size<0)
      throw std::runtime_error("cannot get DirectMusic source size");
    std::vector<uint8_t> data(static_cast<size_t>(size));
    input.seekg(0);
    if(!input.read(reinterpret_cast<char*>(data.data()),std::streamsize(data.size())))
      throw std::runtime_error("cannot read DirectMusic source");
    openedPath = std::move(filepath);
    return data;
    }
  throw std::runtime_error("file not found");
  }
