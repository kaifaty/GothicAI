#pragma once

#include "gothicglb.h"

#include <filesystem>
#include <map>
#include <stdexcept>

namespace ModelInputs {
inline std::map<std::string,std::filesystem::path> catalog(const std::filesystem::path& dir) {
  const auto check=[](bool ok) {
    if(!ok) throw std::runtime_error("invalid model catalog");
    };
  const auto file=dir/"models.json";
  check(std::filesystem::file_size(file)<=(64u<<20));
  const auto bytes=gothicglb::readFile(file);
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseValidateEncodingFlag>(reinterpret_cast<const char*>(bytes.data()),bytes.size());
  check(!doc.HasParseError() && doc.IsObject() && doc.HasMember("format") && doc["format"].IsString() &&
        std::string_view(doc["format"].GetString(),doc["format"].GetStringLength())=="gothic-models" &&
        doc.HasMember("version") && doc["version"].IsUint() && doc["version"].GetUint()==1 &&
        doc.HasMember("files") && doc["files"].IsObject());
  std::map<std::string,std::filesystem::path> list;
  for(const auto& item:doc["files"].GetObject()) {
    std::string id(item.name.GetString(),item.name.GetStringLength());
    check(item.value.IsString() && list.size()<1000000);
    std::string name(item.value.GetString(),item.value.GetStringLength());
    check(name.ends_with(".json") && name.find_first_of("/\\:")==std::string::npos &&
          name.find('\0')==std::string::npos && id.find('\0')==std::string::npos);
    const auto json=dir/name;
    check(list.emplace(id,json).second);
    }
  return list;
  }
}
