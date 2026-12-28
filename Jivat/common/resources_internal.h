#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct GltfAnimationLibrary;
struct GltfSkinnedModel;

namespace ResourcesInternal {
std::string modelKey(std::string_view name);
std::string censusSourcePath(const std::filesystem::path& source);
const char* scriptDirectory(int language);
void        resetModDataDirs();
bool        contentPath(const std::string& path, const char* ext);
bool        contentGlbPath(const std::string& path);
std::string wayHeightFileStamp(const std::filesystem::path& file);
void        applyGltfMeshAnimations(
                GltfSkinnedModel& loaded,
                std::string_view key,
                const std::vector<std::filesystem::path>& fallbackAnimations,
                bool useDefaultAnimations,
                std::optional<bool> preferUe65Animations,
                const std::function<const GltfAnimationLibrary*(const std::filesystem::path&)>& loadLib,
                const std::function<std::filesystem::path(bool)>& defaultHumanoidLib);
}
