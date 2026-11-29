#pragma once

#include "contentregistry.h"

#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace modkit {

// Parses a comma- or semicolon-separated list of disabled mod IDs (e.g. from OPENGOTHIC_MODS_DISABLED).
std::set<std::string> parseDisabledModIds(std::string_view raw);

// Reads OPENGOTHIC_MODS_DISABLED from the process environment.
std::set<std::string> disabledModIdsFromEnv();

// Resolves the active mods root directory from `--mods` CLI option and OPENGOTHIC_MODS env (`--mods` wins).
std::filesystem::path activeModsRoot(std::string_view cliModsDir);

// Discovers `*/mod.json` under `modsRoot`, skips IDs listed in `disabledIds`,
// and produces a deterministic topological load order.
bool discoverMods(const std::filesystem::path& modsRoot,
                  const std::set<std::string>& disabledIds,
                  std::vector<ModManifest>& outOrdered,
                  std::map<std::string, std::filesystem::path>& outDirByMod,
                  std::string& error);

// Returns existing `<mod>/content` directories in topological load order (lowest priority first,
// later mods override earlier mods and OPENGOTHIC_CONTENT).
std::vector<std::filesystem::path> resolveModContentDirs(const std::filesystem::path& modsRoot,
                                                         const std::set<std::string>& disabledIds,
                                                         std::string& error);

} // namespace modkit
