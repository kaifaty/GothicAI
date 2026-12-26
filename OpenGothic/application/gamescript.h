#pragma once

#include <filesystem>
#include <fstream>
#include <functional>
#include <string_view>

#include <Tempest/Vec>

class GameScene;

bool gameCommand(GameScene& game, std::string_view key, const std::filesystem::path& slot);

// A route exercises the same command handler in the window and in CI.
class GameScript final {
  public:
    using SendKey = std::function<void(std::string_view)>;
    explicit GameScript(const std::filesystem::path& file);
    bool active() const { return input.is_open(); }
    bool step(GameScene& game, const SendKey& sendKey);

  private:
    std::ifstream input;
    Tempest::Vec3 position{};
    bool marked = false;
  };
