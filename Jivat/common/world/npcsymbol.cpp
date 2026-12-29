#include "benchhooks.h"
#include "game/gamerules.h"
#include "objects/npc.h"
#include "world.h"
#include "utils/hotpath.h"

std::string_view Bench::who(const Npc* npc) {
  HotPath::Event event; // names in bench notes and records
  if(npc==nullptr)
    return "none";
  auto name = npc->world().rules().symbolName(size_t(npc->instanceSymbol()));
  return name.empty() ? std::string_view("npc") : name;
  }

std::string_view World::npcSymbolName(const Npc* npc) const { return Bench::who(npc); }
