#pragma once

#include "packagestate.h"
#include "scriptvm.h"

#include <filesystem>
#include <map>
#include <memory>
#include <vector>

namespace modkit {

struct ModManifest;

// One standalone game per VM. No hero, inventory or other RPG services.
class PackageHost final {
  public:
    PackageHost();
    ~PackageHost();

    bool loadGame(const std::filesystem::path& directory, std::string& error);
    bool reload(std::string& error);
    bool dispatchHotkey(std::string_view key, std::string& error);
    void save(SaveArchive& out) const;
    bool load(SaveArchive& in, std::string& error);
    const ModManifest& manifest() const;
    const PackageState& state() const;
    const std::string& hudTitle() const;
    const std::vector<std::string>& hudLines() const;
    const std::map<std::string,std::string>& hotkeyLabels() const;
    std::function<void(int32_t,int32_t)> onSetTime;

  private:
    struct Runtime;
    ScriptWatchdog watchdog;
    std::unique_ptr<Runtime> game;
  };

} // namespace modkit
