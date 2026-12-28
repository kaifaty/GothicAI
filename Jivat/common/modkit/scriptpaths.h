#pragma once

#include "manifest.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace modkit {

// Validates a relative script path (`.luau` extension, no traversal/absolute/backslash).
bool isSafeModScriptPath(std::string_view relPath);

// Resolves ordered script entrypoints for a mod (`manifest.scripts` if non-empty,
// otherwise `scripts/items.luau`, `scripts/spells.luau`, `scripts/main.luau` if present).
bool resolveModScriptPaths(const std::filesystem::path& modRoot,
                           const ModManifest& manifest,
                           std::vector<std::filesystem::path>& outScripts,
                           std::string& error);

} // namespace modkit
