#pragma once

#include "contentregistry.h"
#include "entityid.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace modkit {

class IWorldAdapter;

struct SavedModEntry final {
  std::string id;
  std::string version;
  uint32_t    stateSchema = 1;
  };

struct ModVersionDiff final {
  std::string id;
  std::string savedVersion;
  std::string activeVersion;
  uint32_t    savedSchema  = 1;
  uint32_t    activeSchema = 1;

  bool schemaDowngrade() const noexcept { return savedSchema > activeSchema; }
  };

struct SaveModDiff final {
  std::vector<SavedModEntry>  savedMods;
  std::vector<SavedModEntry>  missingMods;
  std::vector<ModVersionDiff> changedMods;
  std::vector<SavedModEntry>  addedMods;

  bool        hasWarning() const noexcept { return !missingMods.empty() || !changedMods.empty(); }
  bool        hasMissing() const noexcept { return !missingMods.empty(); }
  std::string shortWarning(size_t maxNames = 3) const;
  };

struct ItemStatRow final {
  std::string label;
  std::string value;
  };

// Parses a comma- or semicolon-separated list of disabled mod IDs (e.g. from OPENGOTHIC_MODS_DISABLED).
std::set<std::string> parseDisabledModIds(std::string_view raw);

// Reads OPENGOTHIC_MODS_DISABLED from the process environment.
std::set<std::string> disabledModIdsFromEnv();

// Resolves the active mods root directory from `--mods` CLI option and OPENGOTHIC_MODS env (`--mods` wins).
std::filesystem::path activeModsRoot(std::string_view cliModsDir);

// Discovers `*/mod.json` under `modsRoot`, skips IDs listed in `disabledIds`,
// and produces a deterministic topological load order. Skips `kind == "game"` packages unless `includeGames` is true.
bool discoverMods(const std::filesystem::path& modsRoot,
                  const std::set<std::string>& disabledIds,
                  std::vector<ModManifest>& outOrdered,
                  std::map<std::string, std::filesystem::path>& outDirByMod,
                  std::string& error,
                  bool includeGames = false,
                  const std::filesystem::path& rootGameDir = {});

// Resolves a standalone `--game <path_or_id>` package (validates `kind == "game"` and `game.entry_world`).
bool resolveStandaloneGame(std::string_view gameSpec,
                           std::string_view cliModsDir,
                           ModManifest& outGameManifest,
                           std::filesystem::path& outGameDir,
                           std::string& error);

// Locates the open `assets/engine-core/` directory from CLI, OPENGOTHIC_ENGINE_CORE, or relative search.
std::filesystem::path findEngineCoreDir(std::string_view cliEngineCoreDir = {});

// Parses the optional `game_id` field from a v58 save's `mods/manifest.json`.
bool parseSavedGameId(std::string_view savedManifestJson, std::string& outGameId);

// Discovers currently active mod manifests from CLI/env configuration.
std::vector<ModManifest> activeModManifests(std::string_view cliModsDir, std::string* errorOut = nullptr);

// Returns existing `<mod>/content` directories in topological load order (lowest priority first,
// later mods override earlier mods and OPENGOTHIC_CONTENT).
std::vector<std::filesystem::path> resolveModContentDirs(const std::filesystem::path& modsRoot,
                                                         const std::set<std::string>& disabledIds,
                                                         std::string& error,
                                                         const std::filesystem::path& rootGameDir = {});

// Returns existing `<mod>/data` directories in topological load order (lowest priority first,
// later mods override earlier mods).
std::vector<std::filesystem::path> resolveModDataDirs(const std::filesystem::path& modsRoot,
                                                      const std::set<std::string>& disabledIds,
                                                      std::string& error,
                                                      const std::filesystem::path& rootGameDir = {});

// Returns active `<mod>` root directories in topological load order (lowest priority first),
// regardless of whether each mod provides `content/`, `data/`, or both.
std::vector<std::filesystem::path> resolveModPackageDirs(const std::filesystem::path& modsRoot,
                                                         const std::set<std::string>& disabledIds,
                                                         std::string& error,
                                                         const std::filesystem::path& rootGameDir = {});

// Parses the `mods` array from a v58 save's `mods/manifest.json`.
bool parseSavedModsJson(std::string_view savedManifestJson,
                        std::vector<SavedModEntry>& outMods,
                        std::string& error);

// Compares mods recorded in a v58 save against the currently active mod set.
SaveModDiff compareSaveMods(const std::vector<SavedModEntry>& savedMods,
                            const std::vector<ModManifest>& activeMods);

// Pure UI helpers for CraftingMenu: category badge, deduplicated stat rows, and max craftable batches.
std::string              itemCategoryLabel(const ItemRecord& rec);
std::vector<ItemStatRow> collectItemStatRows(const ItemArchetype& arch);
uint32_t                 maxCraftableBatches(const RecipeDef& rec,
                                             const IWorldAdapter& world,
                                             EntityId crafter);

// Validates a relative script path (`scripts/*.luau`, no traversal/absolute/backslash).
bool isSafeModScriptPath(std::string_view relPath);

// Resolves ordered script entrypoints for a mod (`manifest.scripts` if non-empty,
// otherwise `scripts/items.luau`, `scripts/spells.luau`, `scripts/main.luau` if present).
bool resolveModScriptPaths(const std::filesystem::path& modRoot,
                           const ModManifest& manifest,
                           std::vector<std::filesystem::path>& outScripts,
                           std::string& error);

} // namespace modkit
