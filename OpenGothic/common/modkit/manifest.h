#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace modkit {

enum class ModKind : uint8_t {
  Mod  = 0,
  Game = 1,
  };

struct GameEntryConfig final {
  std::string title;
  std::string entryWorld;
  std::string startWaypoint;
  std::string playerArchetype;  // Raw SDK value. The game supplies its default.
  std::string rulesFile;
  std::string aiPack;
  };

struct ModManifest final {
  std::string                    id;
  std::string                    version;
  std::string                    title;
  ModKind                        kind = ModKind::Mod;
  std::optional<GameEntryConfig> game;
  std::string                    sdkApi;
  uint32_t                       stateSchema = 1;
  std::vector<std::string>       dependencies;
  std::map<std::string, std::string> dependencyRanges; // package -> required version, see modversion.h
  std::vector<std::string>       loadAfter;
  std::vector<std::string>       conflicts;
  std::vector<std::string>       permissions;
  std::vector<std::string>       dataFiles;
  std::vector<std::string>       uiFiles;
  std::vector<std::string>       patchFiles;
  std::vector<std::string>       scripts;
  };

bool isValidNamespace(std::string_view ns) noexcept;
bool isValidCanonicalId(std::string_view id) noexcept;
bool isCompatibleSdkApi(std::string_view sdkApi) noexcept;
bool parseManifestJson(std::string_view jsonText, ModManifest& out, std::string& error);
bool resolveLoadOrder(const std::vector<ModManifest>& mods, std::vector<ModManifest>& outOrdered,
                      std::string& error, std::string_view basePackage = {});

} // namespace modkit
