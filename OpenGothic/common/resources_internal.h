#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace ResourcesInternal {
std::string modelKey(std::string_view name);
std::string censusSourcePath(const std::filesystem::path& source);
const char* scriptDirectory(int language);
void        resetModDataDirs();
bool        contentPath(const std::string& path, const char* ext);
bool        contentGlbPath(const std::string& path);
std::string wayHeightFileStamp(const std::filesystem::path& file);
}
