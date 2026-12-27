#include "freescene.h"
#include "resources.h"
#include "meadow_fixture.h"
#include "platform_services.h"

#include <chrono>
#include <cstdio>
#include <stdexcept>

namespace fs = std::filesystem;

namespace {
void require(bool ok, const char* message) {
  if(!ok)
    throw std::runtime_error(message);
  }

void run(const fs::path& root) {
  const auto dir = root/"meadow";
  writeWorldChunks(buildMeadowMesh(), WorldChunkSource{"MEADOW.ZEN", 0, 0}, dir, 6400);

  platform::Arguments args(root);
  Resources resources;
  platform::Options options(root);
  platform::Game game;

  const Tempest::Vec3 start(-100, 200, 100);
  FreeScene::State saved{};
  {
    FreeScene scene(dir, "MEADOW.ZEN", start);
    game.cam = &scene.camera();
    require(game.cam->isFree() && !scene.view(), "expected a headless free camera");
    scene.setTime(43200000);
    scene.updateLandscape();
    const auto& chunks = scene.residency();
    require(chunks.viewKnown() && chunks.stats().near>0, "no meadow chunks near the camera");
    game.cam->moveFree(250, false, false, 1, 1);
    scene.tick(250);
    scene.updateLandscape();
    saved = scene.save();
    require(saved.camera.origin.x>0 && saved.camera.angles.y!=0, "camera did not move and turn");
    require(chunks.viewMove()>0 && chunks.viewCamera().x==saved.camera.origin.x, "stale landscape");
    require(saved.timeMs==43200250 && saved.ticks==250, "scene clock did not advance");
    game.cam = nullptr;
  }
  {
    FreeScene scene(dir, "MEADOW.ZEN", start);
    game.cam = &scene.camera();
    require(scene.tickCount()==0 && !scene.residency().viewKnown(), "previous scene leaked into restart");
    scene.restore(saved);
    scene.updateLandscape();
    require(scene.time()==saved.timeMs && scene.tickCount()==saved.ticks, "clock not restored");
    require((scene.residency().viewCamera()-saved.camera.origin).length()==0 &&
            scene.camera().saveState().angles.y==saved.camera.angles.y, "camera not restored");
    scene.tick(16);
    require(scene.time()==saved.timeMs+16, "clock did not resume");
    game.cam = nullptr;
  }
  }
}

int main(int argc, const char** argv) {
  try {
    if(argc==4 && std::string_view(argv[1])=="--prepare") {
      const fs::path source = fs::canonical(argv[2]);
      const fs::path dest = fs::weakly_canonical(argv[3]);
      const auto relative = dest.lexically_relative(source);
      require(relative.empty() || *relative.begin()=="..", "output must be outside the source package");
      require(fs::is_regular_file(source/"mod.json"), "expected package with mod.json");
      require(fs::create_directory(dest), "expected a new output directory");
      fs::copy(source,dest,fs::copy_options::recursive | fs::copy_options::skip_symlinks);
      const auto dir = dest/"content"/"worlds"/"meadow";
      writeWorldChunks(buildMeadowMesh(), WorldChunkSource{"MEADOW.ZEN",0,0},dir,6400);
      return 0;
      }
    require(argc==1, "usage: gothic-scene-contract [--prepare PACKAGE NEW_DIR]");
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root = fs::temp_directory_path()/("gothic-scene-"+std::to_string(stamp));
    require(fs::create_directory(root), "cannot create scene test directory");
    run(root);
    fs::remove_all(root);
    std::puts("PASS: prepared meadow, free camera, landscape, clock and restart");
    return 0;
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "FAIL: %s\n", e.what());
    return 1;
    }
  }
