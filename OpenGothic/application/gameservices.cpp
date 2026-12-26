#include "gameservices.h"

#include "gamescene.h"
#include "freescene.h"
#include "utils/utf8path.h"

#include <cstdlib>
#include <stdexcept>

namespace application {

namespace {
std::string packagePath(const std::filesystem::path& gameDir) {
  // An empty --game would trigger installation detection in CommandLine.
  if(gameDir.empty())
    throw std::invalid_argument("Missing standalone game directory");
  return FileUtil::pathToUtf8(gameDir);
  }
}

Arguments::Arguments(const std::filesystem::path& gameDir)
  : path(packagePath(gameDir)), argv{"engine-game", "--game", path.c_str()}, cmd(int(argv.size()), argv.data()) {
  // The legacy loose texture directory is scanned even in standalone mode.
#if defined(_WIN32)
  if(_putenv_s("OPENGOTHIC_TEXTURES", "")!=0)
#else
  if(unsetenv("OPENGOTHIC_TEXTURES")!=0)
#endif
    throw std::runtime_error("Cannot isolate standalone textures");
  }

Options::Options(const std::filesystem::path& root) {
  settings.load((root/"system.ini").u16string(), (root/"user.ini").u16string());
  settings.setupOptions();
  settings.refreshPhysicsFlags();
  }

Services::Services() {
  preset.best_range     = 3;
  preset.min_range      = 2;
  preset.max_range      = 10;
  preset.best_elevation = 30;
  preset.max_elevation  = 90;
  preset.velo_trans     = 40;
  preset.velo_rot       = 2;
  preset.translate      = 1;
  preset.rotate         = 1;
  }

WorldView* Services::worldView() const {
  return game ? game->scene().view() : nullptr;
  }

Camera* Services::camera() {
  return game ? &game->scene().camera() : nullptr;
  }

int64_t Services::worldTime() const {
  return game ? int64_t(game->scene().time()) : 0;
  }

uint64_t Services::worldTickCount() const {
  return game ? game->scene().tickCount() : 0;
  }

SceneBinding::SceneBinding(Services& services, GameScene& game) : services(services) {
  if(services.game)
    throw std::logic_error("A game scene is already bound");
  services.game = &game;
  }

SceneBinding::~SceneBinding() {
  services.game = nullptr;
  }

}
