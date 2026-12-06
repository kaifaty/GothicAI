#pragma once

#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>

namespace FileUtil {

inline std::filesystem::path pathFromUtf8(std::string_view value) {
  return std::filesystem::path(std::u8string(value.begin(),value.end()));
  }

inline std::string pathToUtf8(const std::filesystem::path& value) {
  const auto bytes=value.u8string();
  return {bytes.begin(),bytes.end()};
  }

inline std::filesystem::path envPath(const char* key) {
#ifdef _WIN32
  const std::string_view name(key);
  const auto* value=_wgetenv(std::wstring(name.begin(),name.end()).c_str());
#else
  const auto* value=std::getenv(key);
#endif
  return value ? std::filesystem::path(value) : std::filesystem::path();
  }
}
