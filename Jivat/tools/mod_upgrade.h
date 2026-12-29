#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace modkit { class ContentRegistry; }

// The stock items that example mods name, for runs without the game data.
void registerDefaultStockPlaceholders(modkit::ContentRegistry& reg);

struct UpgradeReport final {
  bool                     ok = true;
  std::vector<std::string> lines;
  std::vector<std::string> problems;
  std::string text() const;
  };

// Starts the mods in an empty world and writes what they save. Throws std::runtime_error.
void writeStateSave(const std::filesystem::path& modsDir, const std::filesystem::path& save);

// Loads the mods of `modsDir` with a copy of the save as the game does: dependency versions, the package check,
// migrations, and one more load of what was converted. The save is only read. `out` receives the mods/* sections of
// the converted copy; it must not exist. `game` is the standalone game or the prepared base the save was made in:
// a save does not say whose geometry it names, so without it a resource missing from the mods is only a warning.
UpgradeReport checkModUpgrade(const std::filesystem::path& save, const std::filesystem::path& modsDir,
                              const std::filesystem::path& out = {}, const std::filesystem::path& game = {});
