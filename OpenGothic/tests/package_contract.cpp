#include "modkit/packagehost.h"
#include "savearchive.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>

#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;

static void check(bool result, const std::string& message) {
  if(!result)
    throw std::runtime_error(message);
  }

static void run(const fs::path& temp) {
  const auto mods = fs::path(MODKIT_REPO_ROOT)/"mods";
  const auto solar = mods/"fixtures/solar_clock";
  modkit::PackageHost host;
  int time = -1;
  host.onSetTime = [&](int32_t h, int32_t m) { time = h*60+m; };
  std::string error;
  check(!host.loadGame(mods/"examples/empty_game",error),"accepted RPG data");
  check(host.loadGame(solar,error),error);
  check(host.dispatchHotkey("alt+7",error),error);
  check(time==0,"expected midnight");
  std::vector<uint8_t> bytes;
  {
    Tempest::MemWriter writer(bytes);
    SaveArchive archive(writer);
    host.save(archive);
  }
  check(host.reload(error),error);
  check(host.dispatchHotkey("Alt+7",error) && time==720,"reload lost state");
  {
    Tempest::MemReader reader(bytes);
    SaveArchive archive(reader);
    check(host.load(archive,error),error);
  }
  check(host.dispatchHotkey("Alt+7",error) && time==720,"slot lost state");

  fs::create_directories(temp/"scripts");
  // Exercise SDK discovery of scripts/main.luau without an explicit list.
  std::ofstream(temp/"mod.json") << R"({
    "id":"solar_clock", "version":"0.1.0", "kind":"game", "sdk_api":"^4.0",
    "title":"Test", "state_schema":1,
    "game":{"entry_world":"meadow.zen","player_archetype":"@none"}
  })";
  std::ofstream(temp/"scripts/main.luau") << R"(
    ui.register_hotkey({id="bad",default_key="F6"})
    ui.register_hotkey({id="node",default_key="F7"})
    events.on("modkit:hotkey",function(event)
      if event.key=="F7" then
        world.transaction(function(tx)
          tx:set_hud({id="notice",body={{type="button",text="Unavailable"}}})
        end)
        return
      end
      assert(event.mod_id=="solar_clock" and event.hotkey_id=="solar_clock:bad" and event.key=="F6")
      world.transaction(function(tx)
        tx:set_state("partial",true)
        tx:set_time(5,30)
        tx:set_hud({id="notice",body={{type="text",text="Pending"}}})
        tx:give_item(1,"example:item",1)
      end)
    end)
  )";
  modkit::PackageHost other;
  other.onSetTime = host.onSetTime;
  check(other.loadGame(temp,error),error);
  check(!other.dispatchHotkey("F6",error) && error.find("Unsupported transaction operation: tx:give_item")!=std::string::npos,
        "missing RPG diagnostic: "+error);
  check(!other.state().get("solar_clock","partial") && time==720 && other.hudLines().empty(),"partial transaction");
  check(!other.dispatchHotkey("F7",error) && error.find("only text nodes")!=std::string::npos,
        "missing HUD node diagnostic: "+error);
  check(host.dispatchHotkey("Alt+7",error) && time==0,"state leaked across package VMs");
  }

int main() {
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto temp = fs::temp_directory_path()/("package-contract-"+std::to_string(stamp));
  if(!fs::create_directory(temp))
    return 1;
  try {
    run(temp);
    }
  catch(const std::exception& e) {
    std::cerr << "Package contract failed: " << e.what() << '\n';
    fs::remove_all(temp);
    return 1;
    }
  fs::remove_all(temp);
  std::cout << "PASS: standalone Luau hotkey, clock, state, reload and rollback\n";
  return 0;
  }
