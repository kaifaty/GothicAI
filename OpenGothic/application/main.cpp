#include "gamescene.h"
#include "resources.h"
#include "gameservices.h"
#include "gamewindow.h"

#include "graphics/shaders.h"

#include <Tempest/Application>
#if defined(__APPLE__)
#include <Tempest/MetalApi>
#else
#include <Tempest/VulkanApi>
#endif

#include <chrono>
#include <cstdio>
#include <stdexcept>

namespace fs = std::filesystem;

namespace {
constexpr auto usage = "engine-game --game DIR [--engine-core DIR] [--script FILE [--headless]]";

struct Options {
  fs::path package, core = "assets/engine-core", script;
  bool headless = false;
  };

struct RouteSlot {
  fs::path directory;

  ~RouteSlot() {
    if(directory.empty())
      return;
    std::error_code ec;
    fs::remove(directory/"slot.sav",ec);
    fs::remove(directory,ec);
    }
  };

int run(const Options& opts, Tempest::Device* device, Tempest::Application* app) {
  application::Options settings(opts.package);
  application::Services services;
  std::unique_ptr<Shaders> shaders;
  if(device)
    shaders = std::make_unique<Shaders>();
  GameScene game(opts.package);
  application::SceneBinding binding(services,game);
  auto slot = fs::current_path()/"game-slots"/(game.id()+".sav");
  RouteSlot routeSlot;
  if(!opts.script.empty()) {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = fs::temp_directory_path()/("game-route-"+std::to_string(stamp));
    if(!fs::create_directory(path))
      throw std::runtime_error("Cannot create isolated route slot");
    routeSlot.directory = path;
    slot = path/"slot.sav";
    }
  if(device) {
    GameWindow window(*device,game,slot,opts.script);
    app->exec();
    return window.exitCode();
    }

  GameScript route(opts.script);
  auto press = [&](std::string_view key) {
    if(key=="capture")
      return; // No framebuffer in headless mode.
    if(key.size()==1 && std::string_view("WASDQE").find(key)!=std::string_view::npos)
      game.scene().camera().moveFree(16,key=="A",key=="D",float(key=="E")-float(key=="Q"),
                                    float(key=="W")-float(key=="S"));
    else if(key!="Esc" && !gameCommand(game,key,slot))
      throw std::runtime_error("Unhandled route key: "+std::string(key));
    };
  while(route.step(game,press)) {
    game.scene().tick(16);
    game.scene().updateLandscape();
    }
  return 0;
  }
}

int main(int argc, const char** argv) {
  try {
    Options opts;
    for(int i=1;i<argc;++i) {
      const std::string_view flag = argv[i];
      if(flag=="--help") {
        std::puts(usage);
        return 0;
        }
      if(flag=="--headless") {
        opts.headless = true;
        continue;
        }
      if(++i==argc || !*argv[i])
        throw std::runtime_error(usage);
      if(flag=="--game")
        opts.package = fs::canonical(argv[i]);
      else if(flag=="--engine-core")
        opts.core = argv[i];
      else if(flag=="--script")
        opts.script = argv[i];
      else
        throw std::runtime_error(usage);
      }
    if(opts.package.empty() || (opts.headless && opts.script.empty()))
      throw std::runtime_error(usage);
    application::Arguments args(opts.package);
    Resources::setExtraContentDirs({fs::canonical(opts.core),opts.package/"content"});
    if(opts.headless) {
      Resources resources;
      return run(opts,nullptr,nullptr);
      }
    Tempest::Device::setPipelineCacheDirectory(fs::current_path()/"cache"/"pipelines");
    Tempest::Device::setShaderCacheDirectory(fs::current_path()/"cache"/"msl");
#if defined(__APPLE__)
    Tempest::MetalApi api;
#else
    Tempest::VulkanApi api;
#endif
    Tempest::Device device(api);
    Tempest::Application app;
    Resources resources(device,Resources::Audio::Off);
    return run(opts,&device,&app);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr,"engine-game: %s\n",e.what());
    return 1;
    }
  }
