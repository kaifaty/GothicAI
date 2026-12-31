#pragma once

#include "gltfskin.h"

namespace CookedGlb {
inline constexpr std::string_view Magic = "JSK1";

bool matches(const std::filesystem::path& path);
void cook(const std::filesystem::path& glb, const std::filesystem::path& output);
GltfSkinnedModel read(const std::filesystem::path& path);
}
