#pragma once

#include "freescene.h"
#include "modkit/packagehost.h"

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

class GameScene final {
  public:
    explicit GameScene(const std::filesystem::path& package);
    FreeScene& scene() { return *world; }
    const modkit::PackageHost& packageHost() const { return *host; }
    const modkit::PackageState& state() const { return host->state(); }
    const std::string& id() const;
    bool hotkey(std::string_view key, std::string& error);

    // Data reload keeps the scene and package state, rebuilding only the scripts.
    // Full reload starts a fresh game. Reconnect the camera and view after success.
    void reload(bool full);
    void save(const std::filesystem::path& slot);
    void load(const std::filesystem::path& slot);

  private:
    std::filesystem::path package;
    std::unique_ptr<FreeScene> world;
    std::unique_ptr<modkit::PackageHost> host;
  };
