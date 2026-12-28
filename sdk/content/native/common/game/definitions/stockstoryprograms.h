#pragma once

#include "stocklanguage.h"

#include "storygraph/program.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace StockStoryPrograms {

inline constexpr std::string_view format = "gothic-stock-story-programs";
inline constexpr int version = 2;

inline constexpr std::string_view stockProgram = NativeBaseCatalog::russian.gameSha256;

struct Entry {
  uint32_t id = 0;
  std::string name;
  uint32_t returnType = 0;
  std::vector<uint32_t> parameters;
  std::vector<uint32_t> calls;
  storygraph::Program program;
  };

struct Catalog {
  std::map<uint32_t,Entry> programs;
  std::map<std::string,uint32_t,std::less<>> symbols;
  std::map<std::string,int32_t,std::less<>> integers;
  std::map<std::string,std::string,std::less<>> strings;
  };

std::filesystem::path section(const std::filesystem::path& base, std::string_view program);
Catalog read(const std::filesystem::path& base, std::string_view program);

}
