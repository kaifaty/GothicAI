#include "gamescene.h"

#include "modkit/manifest.h"
#include "modkit/modkit_text.h"
#include "savearchive.h"
#include "worldchunkmanifest.h"

#include <Tempest/File>

#include <chrono>
#include <cmath>
#include <stdexcept>

namespace fs = std::filesystem;

namespace {
fs::path preparedWorld(const fs::path& package, const modkit::GameEntryConfig& game) {
  if(!game.startWaypoint.empty())
    throw std::runtime_error("Free scenes do not support start waypoints");
  const auto name = modkit::detail::toLowerAscii(game.entryWorld);
  if(!name.ends_with(".zen") || name.find_first_of("/\\:")!=std::string::npos ||
     name.find('\0')!=std::string::npos)
    throw std::runtime_error("Expected a ZEN file name in game.entry_world");
  const auto stem = name.substr(0,name.size()-4);
  if(stem.empty() || stem=="." || stem=="..")
    throw std::runtime_error("Invalid game.entry_world");
  const auto dir = fs::canonical(package/"content"/"worlds"/stem);
  const auto relative = dir.lexically_relative(package);
  if(relative.empty() || relative=="." || *relative.begin()=="..")
    throw std::runtime_error("Prepared world must be inside the game package");
  if(!modkit::detail::eqIgnoreCase(readWorldChunkManifest(dir).source.world,name))
    throw std::runtime_error("Prepared world does not match game.entry_world");
  return dir;
  }

// Keep the application slot separate from RPG archives, even for the same package.
FreeScene::State readScene(SaveArchive& in, const modkit::ModManifest& manifest) {
  if(!in.setEntry("scene/session"))
    throw std::runtime_error("Expected a free scene slot");
  std::string id, world;
  uint32_t schema = 0;
  FreeScene::State state{};
  in.read(id,world,schema,state.ticks,state.timeMs);
  if(id!=manifest.id || world!=manifest.game->entryWorld || schema!=manifest.stateSchema)
    throw std::runtime_error("Slot belongs to a different game, world or state schema");
  if(!in.setEntry("game/camera"))
    throw std::runtime_error("Missing scene camera");
  auto& c = state.camera;
  in.read(c.range,c.spin,c.target,c.interTarget,c.rotOffset,c.origin,c.angles,c.veloTrans,c.userRange);
  for(auto v : {c.spin,c.target,c.interTarget,c.rotOffset,c.origin,c.angles,c.veloTrans})
    if(!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z))
      throw std::runtime_error("Invalid saved camera vector");
  if(!std::isfinite(c.range) || !std::isfinite(c.userRange))
    throw std::runtime_error("Invalid saved camera range");
  return state;
  }
}

GameScene::GameScene(const fs::path& directory) : package(fs::canonical(directory)) {
  reload(true);
  }

const std::string& GameScene::id() const {
  return host->manifest().id;
  }

bool GameScene::hotkey(std::string_view key, std::string& error) {
  return host->dispatchHotkey(key,error);
  }

void GameScene::reload(bool full) {
  std::string error;
  if(!full) {
    if(!host->reload(error))
      throw std::runtime_error(error);
    return;
    }

  auto next = std::make_unique<modkit::PackageHost>();
  if(!next->loadGame(package,error))
    throw std::runtime_error(error);
  if(host && next->manifest().id!=id())
    throw std::runtime_error("Cannot switch game ID during reload");
  const auto& game = *next->manifest().game;
  auto scene = std::make_unique<FreeScene>(preparedWorld(package,game),game.entryWorld,Tempest::Vec3(0,200,0));
  scene->setTime(12*60*60*1000);
  next->onSetTime = [clock=scene.get()](int32_t hour, int32_t minute) {
    clock->setTime(uint64_t(hour*60+minute)*60000);
    };
  host.swap(next);
  world.swap(scene);
  }

void GameScene::save(const fs::path& slot) {
  const auto& m = host->manifest();
  if(fs::exists(slot)) {
    Tempest::RFile file(slot.u16string());
    SaveArchive in(file);
    readScene(in,m);
    }
  if(slot.has_parent_path())
    fs::create_directories(slot.parent_path());
  auto temp = slot;
  temp += ".tmp-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
  try {
    {
      Tempest::WFile file(temp.u16string());
      SaveArchive out(file);
      const auto saved = world->save();
      const auto& c = saved.camera;
      out.setEntry("scene/session");
      out.write(m.id,m.game->entryWorld,m.stateSchema,saved.ticks,saved.timeMs);
      out.setEntry("game/camera");
      out.write(c.range,c.spin,c.target,c.interTarget,c.rotOffset,c.origin,c.angles,c.veloTrans,c.userRange);
      host->save(out);
    }
    fs::rename(temp,slot);
    }
  catch(...) {
    std::error_code ec;
    fs::remove(temp,ec);
    throw;
    }
  }

void GameScene::load(const fs::path& slot) {
  Tempest::RFile file(slot.u16string());
  SaveArchive in(file);
  const auto saved = readScene(in,host->manifest());
  std::string error;
  if(!host->load(in,error))
    throw std::runtime_error(error);
  world->restore(saved);
  }
