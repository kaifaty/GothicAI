// The places behind the main menu (ui/menuscenes.h): the camera of a scene and the choice of one, how a package
// describes them and the layout of a screen, and that the data of a package can be read without running its scripts.
// CPU only: no device, no game data.
#include "ui/menuscenes.h"

#include "modkit/contentregistry.h"
#include "modkit/modhost.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace Tempest;

namespace {
void require(bool condition, const std::string& message) {
  if(!condition)
    throw std::runtime_error(message);
  }

void near(const Vec3& got, const Vec3& want, const char* what) {
  require((got-want).length()<0.01f, std::string(what)+": got "+std::to_string(got.x)+" "+std::to_string(got.y)+" "+
                                     std::to_string(got.z));
  }

void camera() {
  const modkit::UiSceneCamera view = {200,80,50,0};
  auto eye = MenuScenes::eye(Vec3(1000,10,500),0,view);
  near(eye.pos,Vec3(920,60,300),"behind and to the left, looking along +Z");
  near(eye.dir,Vec3(0,0,1),"direction +Z");
  eye = MenuScenes::eye(Vec3(),90,view);
  near(eye.pos,Vec3(-200,50,80),"behind and to the left, looking along +X");
  near(eye.dir,Vec3(1,0,0),"direction +X");
  eye = MenuScenes::eye(Vec3(),0,{0,0,0,30});
  near(eye.dir,Vec3(0,0.5f,std::sqrt(0.75f)),"a positive pitch looks up");
  }

constexpr const char* Screen = R"({
  "ui_themes": [{"id": "demo:night"}],
  "ui_screens": [{
    "id": "demo:main_menu", "title": "Demo", "layout_outgame": "column", "back_world": "demo.zen",
    "back_scenes": [
      {"id": "gate", "at": [1, 2.5, -3], "look": 90, "hour": 21.5, "character": "demo:hero",
       "pose": {"enter": "T_A", "hold": "S_A"}, "camera": {"back": 300, "pitch": 5}},
      {"id": "empty-road", "at": [0, 0, 0]}
    ],
    "root": [{"id": "start", "kind": "text", "text": "Start"}]},
    {"id": "demo:options"}
  ]})";

void description() {
  modkit::ContentRegistry reg;
  std::string             err;
  require(reg.loadUiJson("demo",Screen,err), err);
  const auto* scr = reg.findUiScreen("demo:main_menu");
  require(scr!=nullptr && scr->layoutOutgame=="column" && scr->backWorld=="demo.zen" && scr->backScenes.size()==2,"the screen");
  const auto& gate = scr->backScenes[0];
  near(MenuScenes::place(gate),Vec3(1,2.5f,-3),"the place");
  require(gate.look==90.f && gate.hour==21.5f && gate.character=="demo:hero" && gate.poseEnter=="T_A" && gate.poseHold=="S_A","the scene");
  require(gate.camera.back==300.f && gate.camera.pitch==5.f && gate.camera.side==modkit::UiSceneCamera().side,"the camera, the rest by default");
  const auto& road = scr->backScenes[1];
  require(road.character.empty() && road.poseEnter.empty() && road.hour==12.f,"a scene without a character");
  const auto* options = reg.findUiScreen("demo:options");
  require(options!=nullptr && options->layoutOutgame.empty() && options->backScenes.empty(),"nothing is described: the original look");

  const auto& all = scr->backScenes;
  for(uint32_t i=0; i<all.size(); ++i) {
    require(&MenuScenes::choose(all,all[i].id,i+1)==&all[i],"a name wins over the dice");
    require(&MenuScenes::choose(all,"",i)==&all[i],"every scene can come up");
    require(&MenuScenes::choose(all,"no such place",i+2)==&all[i],"an unknown name falls back to the dice");
    }

  // a mod's theme must be seen, so it takes the screen out of the layout; the layout can be asked for again
  std::vector<std::string> warnings;
  require(reg.applyUiPatchesJson("demo",R"({"patches":[
    {"domain":"ui_screens","target":"demo:main_menu","op":"set","field":"theme_id","value":"demo:night"}]})",warnings,err),err);
  require(reg.findUiScreen("demo:main_menu")->layoutOutgame.empty(),"a new theme drops the layout");
  // so must its picture and the change of the theme itself; a text leaves the layout alone
  auto keeps = [&](const std::string& patch) {
    require(reg.applyUiPatchesJson("demo",R"({"patches":[
      {"domain":"ui_screens","target":"demo:main_menu","op":"set","field":"layout_outgame","value":"column"},)"+patch+"]}",
      warnings,err),err);
    return reg.findUiScreen("demo:main_menu")->layoutOutgame=="column";
    };
  require(!keeps(R"({"domain":"ui_screens","target":"demo:main_menu","op":"set","field":"back_tex","value":"MY.TGA"})"),"a back picture");
  require(!keeps(R"({"domain":"ui_screens","target":"demo:main_menu","op":"set","field":"root[0].texture","value":"MY.TGA"})"),"a logo");
  require(!keeps(R"({"domain":"ui_themes","target":"demo:night","op":"set","field":"text_color","value":"#ff0000"})"),"the colours of its theme");
  require(keeps(R"({"domain":"ui_screens","target":"demo:main_menu","op":"set","field":"root[0].text","value":"Go"})"),"a text");
  require(reg.applyUiPatchesJson("demo",R"({"patches":[
    {"domain":"ui_screens","target":"demo:main_menu","op":"set","field":"layout_outgame","value":"window"},
    {"domain":"ui_screens","target":"demo:main_menu","op":"set","field":"back_scenes","value":[]}]})",warnings,err),err);
  require(reg.findUiScreen("demo:main_menu")->layoutOutgame=="window" && reg.findUiScreen("demo:main_menu")->backScenes.empty(),"patched");

  for(const char* bad:{R"("layout_outgame":"grid")",
                       R"("back_scenes":{})",
                       R"("back_scenes":[{"at":[0,0,0]}])",
                       R"("back_scenes":[{"id":"a","at":[0,0]}])",
                       R"("back_scenes":[{"id":"a","at":[0,0,"x"]}])",
                       R"("back_scenes":[{"id":"a","at":[0,0,0],"hour":24}])",
                       R"("back_scenes":[{"id":"a","at":[0,0,0],"pose":{"enter":"T_A"}}])",
                       R"("back_scenes":[{"id":"a","at":[0,0,0],"camera":{"back":"far"}}])",
                       R"("back_scenes":[{"id":"a","at":[0,0,0]},{"id":"a","at":[1,0,0]}])"}) {
    modkit::ContentRegistry other;
    err.clear();
    require(!other.loadUiJson("demo",std::string(R"({"ui_screens":[{"id":"demo:x",)")+bad+"}]}",err) && !err.empty(),
            std::string("must be refused: ")+bad);
    }
  }

void write(const std::filesystem::path& file, std::string_view text) {
  std::filesystem::create_directories(file.parent_path());
  std::ofstream(file,std::ios::binary) << text;
  }

// What the world behind the menu needs of a mod is its data. A script of it must not even be compiled: this one is broken.
void dataWithoutScripts() {
  const auto root = std::filesystem::temp_directory_path()/"gothic_menu_scenes_test";
  std::filesystem::remove_all(root);
  write(root/"demo"/"mod.json",R"({"id":"demo","version":"1.0.0","sdk_api":"^4.0","title":"Demo","state_schema":1,"ui":["ui/menu.json"]})");
  write(root/"demo"/"ui"/"menu.json",Screen);
  write(root/"demo"/"scripts"/"main.luau","error('the script has run')");

  std::string              err;
  std::vector<std::string> warnings;
  {
    modkit::ContentRegistry reg;
    modkit::ModHost         host;
    require(!host.loadFromDirectory(root,reg,warnings,err),"the script runs with an ordinary host");
  }
  err.clear();
  modkit::ContentRegistry reg;
  modkit::ModHost         host(modkit::ModHostConfig{.scripts=false});
  require(host.loadFromDirectory(root,reg,warnings,err),err);
  require(!host.hasMods(),"no mod to send events to");
  require(reg.findUiScreen("demo:main_menu")!=nullptr,"its data is there");
  std::filesystem::remove_all(root);
  }
}

int main() {
  try {
    camera();
    description();
    dataWithoutScripts();
    std::cout << "menu scenes: passed\n";
    return 0;
    }
  catch(const std::exception& e) {
    std::cerr << "menu scenes: " << e.what() << "\n";
    return 1;
    }
  }
