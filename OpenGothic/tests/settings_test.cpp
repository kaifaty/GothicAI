#include "commandline.h"
#include "settings.h"
#include "utils/inifile.h"
#include "utils/utf8path.h"

#include <Tempest/File>

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <unistd.h>

namespace {
size_t assertions = 0;

void require(bool value, const char* message) {
  ++assertions;
  if(!value)
    throw std::runtime_error(message);
  }

struct Fixture {
  std::filesystem::path root;

  Fixture() {
    auto pattern = (std::filesystem::temp_directory_path()/"gothic-settings-XXXXXX").string();
    const auto* path = mkdtemp(pattern.data());
    require(path!=nullptr,"create temporary settings directory");
    root = path;
    }

  ~Fixture() {
    std::filesystem::remove_all(root);
    }
  };

struct Changes {
  int count = 0;
  void changed() { ++count; }
  };
}

int main() {
  try {
    Fixture fixture;
    const auto game = fixture.root/u8"Игры"/u8"Götik 🙂";
    std::filesystem::create_directories(game/"system");
    const auto systemIni = game/"system"/u8"Дополнение.ini";
    const auto userIni = fixture.root/"user.ini";
    {
      std::ofstream system(systemIni);
      system << "[GAME]\nenableMouse=0\ninvCatOrder=SYSTEM\nmouseSensitivity=0.25\n"
                "[SOUND]\nsoundVolume=0.75\n"
                "[SYSTEM_ONLY]\nvalue=1\n";
      std::ofstream user(userIni);
      user << "[GAME]\nenableMouse=2\ninvCatOrder=USER\nmouseSensitivity=0.125\n";
      require(bool(system) && bool(user),"write temporary ini files");
    }

    {
      const auto file = game/u8"Ёж Götik 🙂.txt";
      const auto name = FileUtil::pathToUtf8(file);
      const auto padded = name+"unused";
      const auto view = std::string_view(padded).substr(0,name.size());
      {
        Tempest::WFile output(view);
        require(output.write("x",1)==1,"write file through a Unicode path view");
      }
      require(std::filesystem::is_regular_file(file),"bounded UTF-8 view creates the intended file");
      char byte = 0;
      Tempest::RFile input(view);
      require(input.read(&byte,1)==1 && byte=='x',"read file through a Unicode path view");
    }

    Settings settings;
    const auto gamePath = FileUtil::pathToUtf8(game);
    const char* args[] = {"gothic-settings-test","-g",gamePath.c_str(),"-game:Дополнение.ini","--mods","Моды/Ёж"};
    CommandLine commandLine(6,args);
    require(commandLine.rootPath()==game.u16string()+u"/","-g preserves Unicode including supplementary characters");
    require(commandLine.modPath()==systemIni.u16string(),"-game locates the Unicode file under the installation");
    require(FileUtil::pathFromUtf8(commandLine.modsDir())==std::filesystem::absolute(u8"Моды/Ёж"),
            "--mods preserves a relative Unicode path when making it absolute");
    settings.load(commandLine.modPath(),userIni.u16string());
    // Gothic owns these refresh points: its settings handler and the start of a world tick.
    settings.onSettingsChanged.bind(&settings,&Settings::refreshPhysicsFlags);
    settings.refreshPhysicsFlags();
    Changes changes;
    settings.onSettingsChanged.bind(&changes,&Changes::changed);

    require(Settings::getI("GAME","enableMouse")==2,"user integer overrides system and defaults");
    require(Settings::getF("GAME","mouseSensitivity")==0.125f,"user float overrides system and defaults");
    require(Settings::getS("GAME","invCatOrder")=="USER","user string overrides system and defaults");
    require(Settings::getF("SOUND","soundVolume")==0.75f,"system overrides default volume");
    require(Settings::getI("GAME","ragdoll")==1,"fall back to defaults");
    require(Settings::has("GAME") && Settings::has("SYSTEM_ONLY"),"has reads user and system sections");
    require(!Settings::has("SKY_OUTDOOR"),"has ignores default sections");
    require(Settings::physicsFlags().meleeStagger && Settings::physicsFlags().meleeBeastPoise,"default composite physics flags");

    Settings::setI("GAME","melee_posture",0);
    require(changes.count==1,"integer setter emits settings change");
    require(!Settings::physicsFlags().meleePosture && !Settings::physicsFlags().meleeStagger &&
            !Settings::physicsFlags().meleeBeastPoise,"posture gates stagger and beast poise");
    Settings::setI("GAME","melee_posture",1);
    Settings::setI("GAME","melee_stagger",0);
    require(Settings::physicsFlags().meleePosture && !Settings::physicsFlags().meleeStagger &&
            !Settings::physicsFlags().meleeBeastPoise,"stagger gates beast poise");
    Settings::setI("GAME","melee_stagger",1);
    Settings::setI("GAME","melee_beast_poise",0);
    require(Settings::physicsFlags().meleeStagger && !Settings::physicsFlags().meleeBeastPoise,"beast poise has its own switch");
    Settings::setI("GAME","melee_beast_poise",1);
    require(Settings::physicsFlags().meleeBeastPoise,"composite flags reenable synchronously");
    Settings::setS("GAME","arrow_physics","0");
    require(changes.count==7 && !Settings::physicsFlags().arrowPhysics,"string setter emits and refreshes physics flags");
    {
      // A world loads behind the open menu (ui/menubackdrop.h): its thread reads the flags while the options change them.
      const auto& kept = Settings::physicsFlags();
      const bool  was  = kept.cloth;
      Settings::PhysicsFlags on = kept, off = kept;
      on.meleePosture  = on.meleeStagger  = on.meleeBeastPoise  = true;
      off.meleePosture = off.meleeStagger = off.meleeBeastPoise = false;
      std::atomic<bool> stop{false}, whole{true};
      std::atomic<size_t> reads{0};
      std::thread loader([&] {
        while(!stop.load()) {
          const auto& now = Settings::physicsFlags();
          if(!(now==on) && !(now==off))
            whole.store(false);
          reads.fetch_add(1);
          }
        });
      const int before = changes.count;
      for(int i=0; i<2000 || reads.load()<2000; ++i)
        Settings::setI("GAME","melee_posture",i%2);
      Settings::setI("GAME","melee_posture",1);
      stop.store(true);
      loader.join();
      require(whole.load(),"a loading thread sees whole sets of physics flags");
      Settings::setI("GAME","cloth",was ? 0 : 1);
      require(kept.cloth==was && Settings::physicsFlags().cloth!=was,"a set kept by a loading thread does not change");
      Settings::setI("GAME","cloth",was ? 1 : 0);
      changes.count = before;
    }
    Settings::setF("SOUND","soundVolume",0.25f);
    require(changes.count==8 && Settings::soundVolume()==0.25f,"float setter emits and updates sound volume");
    Settings::setI("SOUND","soundEnabled",0);
    require(Settings::soundVolume()==0.f,"disabled sound has zero volume");
    Settings::flush();
    IniFile persisted(userIni.u16string());
    require(persisted.getI("GAME","melee_stagger")==1 && persisted.getF("SOUND","soundVolume")==0.25f,
            "flush persists user changes");

    // With an empty user file the same keys resolve through the system file.
    settings.load(systemIni.u16string(),(fixture.root/"empty.ini").u16string());
    require(Settings::getI("GAME","enableMouse")==0,"system integer overrides default");
    require(Settings::getF("GAME","mouseSensitivity")==0.25f,"system float overrides default");
    require(Settings::getS("GAME","invCatOrder")=="SYSTEM","system string overrides default");
    require(Settings::getF("VIDEO","zVidGamma")==0.5f && Settings::getS("SKY_OUTDOOR","zSunName")=="unsun5.tga",
            "float and string defaults remain available");
    std::cout << "settings: " << assertions << " assertions passed\n";
    return 0;
    }
  catch(const std::exception& error) {
    std::cerr << "settings: " << error.what() << '\n';
    return 1;
    }
  }
