#include "gamescript.h"

#include "gamescene.h"

#include <iostream>
#include <sstream>
#include <stdexcept>

bool gameCommand(GameScene& game, std::string_view key, const std::filesystem::path& slot) {
  if(key=="F2" || key=="F3")
    game.reload(key=="F3");
  else if(key=="F4")
    game.save(slot);
  else if(key=="F5")
    game.load(slot);
  else {
    std::string error;
    if(!game.hotkey(key,error)) {
      if(!error.empty())
        throw std::runtime_error(error);
      return false;
      }
    }
  return true;
  }

GameScript::GameScript(const std::filesystem::path& file) {
  if(file.empty())
    return;
  input.open(file);
  if(!input)
    throw std::runtime_error("Cannot open game script: "+file.string());
  }

bool GameScript::step(GameScene& game, const SendKey& sendKey) {
  std::string line;
  while(std::getline(input,line)) {
    std::istringstream parser(line);
    std::string op, arg, value, extra;
    if(!(parser>>op) || op.front()=='#')
      continue;
    parser>>arg>>value;
    const auto here = game.scene().camera().saveState().origin;
    bool ok = false;
    if(parser>>extra)
      throw std::runtime_error("Unexpected argument: "+line);
    if(op=="capture" && arg.empty()) {
      sendKey("capture");
      return true;
      }
    if(op=="key" && !arg.empty() && value.empty()) {
      sendKey(arg);
      if(arg=="Esc") {
        std::cout << "PASS: " << game.id() << " route\n";
        return false;
        }
      return true;
      }
    if(op=="hour" && value.empty())
      ok = std::to_string((game.scene().time()/3600000)%24)==arg;
    if(op=="state" && !value.empty()) {
      const auto actual = game.state().get(game.id(),arg);
      std::ostringstream text;
      text << std::boolalpha;
      if(actual)
        std::visit([&](const auto& v) { text << v; },*actual);
      ok = actual && text.str()==value;
      }
    if(op=="mark" && arg.empty()) {
      position = here;
      ok = marked = true;
      }
    if((op=="moved" || op=="restored") && marked && arg.empty()) {
      const float distance = (here-position).length();
      ok = op=="moved" ? distance>0.01f : distance<=0.01f;
      }
    if(!ok)
      throw std::runtime_error("Game route failed: "+line);
    std::cout << "checked " << line << '\n';
    return true;
    }
  throw std::runtime_error("Expected key Esc at end of game route");
  }
