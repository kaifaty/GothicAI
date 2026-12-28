#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "game/gamerules.h"
#include "game/scripttypes.h"
#include "game/storyscripthost.h"
#include "modkit/contentregistry.h"
#include "modkit/modhost.h"
#include "utils/ascii.h"
#include "world/objects/npc.h"
#include "world/world.h"

namespace AiNpc {

inline constexpr float GiveRange = 350;  // cm: an npc hands an item over from this close

inline std::string upper(std::string_view s) {
  std::string r(s);
  for(auto& c:r)
    c = GothicText::asciiUpper(c);
  return r;
  }

inline std::string lower(std::string_view s) {
  std::string r(s);
  for(auto& c:r)
    c = GothicText::asciiLower(c);
  return r;
  }

struct StringHash final {
  using is_transparent = void;
  size_t operator()(std::string_view sv) const noexcept { return std::hash<std::string_view>{}(sv); }
  size_t operator()(const std::string& s) const noexcept { return std::hash<std::string_view>{}(s); }
  size_t operator()(const char* s) const noexcept { return std::hash<std::string_view>{}(s); }
  };

using StringEqual = std::equal_to<>;

inline std::string_view weaponName(const Npc& npc) {
  switch(npc.weaponState()) {
    case WeaponState::NoWeapon: return "none";
    case WeaponState::Fist:     return "fists";
    case WeaponState::W1H:
    case WeaponState::W2H:      return "melee";
    case WeaponState::Bow:
    case WeaponState::CBow:     return "ranged";
    case WeaponState::Mage:     return "magic";
    }
  return "none";
  }

inline bool isFacing(const Npc& from, const Npc& to, float minCos) {
  const auto  d   = to.position()-from.position();
  const float len = std::sqrt(d.x*d.x+d.z*d.z);
  if(len<1.f)
    return true;
  const float rot = from.rotationRad();
  return (d.x*std::cos(rot)+d.z*std::sin(rot))/len>=minCos;
  }

inline bool iequals(std::string_view a, std::string_view b) {
  if(a.size()!=b.size())
    return false;
  for(size_t i = 0; i<a.size(); ++i)
    if(GothicText::asciiUpper(a[i])!=GothicText::asciiUpper(b[i]))
      return false;
  return true;
  }

inline const modkit::ContentRegistry* contentRegistryOf(const World& world) {
  if(const auto* mh = world.modHost()) {
    if(const auto* reg = mh->registry())
      return reg;
    }
  return &world.contentRegistry();
  }

inline std::string npcSymbol(World& world, const Npc& npc) {
  if(auto* sh = world.rules().storyHost()) {
    const auto name = sh->storyNpcName(npc.instanceSymbol());
    if(!name.empty())
      return std::string(name);
    }
  if(const auto* reg = contentRegistryOf(world)) {
    if(const auto* def = reg->findNpcByRuntimeId(uint32_t(npc.instanceSymbol())))
      return std::string(reg->npcAiKey(*def));
    }
  if(const auto name = world.rules().symbolName(npc.instanceSymbol()); !name.empty())
    return std::string(name);
  return npc.isPlayer() ? std::string("PC_HERO") : std::string();
  }

inline std::string npcId(World& world, const Npc& npc) {
  if(npc.isPlayer())
    return "PLAYER";
  return npcSymbol(world,npc);
  }

inline std::optional<size_t> npcInstanceId(World& world, std::string_view symbol) {
  if(symbol.empty())
    return std::nullopt;
  if(auto* sh = world.rules().storyHost()) {
    if(const auto id = sh->storyNpcId(symbol))
      return size_t(*id);
    }
  if(const auto* reg = contentRegistryOf(world)) {
    std::string lowerSym(symbol);
    for(char& c : lowerSym)
      c = GothicText::asciiLower(c);
    if(const auto id = reg->runtimeIdOfNpc(lowerSym))
      return size_t(*id);
    for(const auto& [id, def] : reg->npcs()) {
      if(def.disabled)
        continue;
      if((!def.aiPersona.empty() && iequals(def.aiPersona, symbol)) || iequals(def.id, symbol))
        return size_t(def.runtimeId);
      }
    for(const auto& [id, def] : reg->npcs()) {
      if(def.disabled)
        continue;
      const size_t colon = def.id.find(':');
      if(colon!=std::string::npos && iequals(std::string_view(def.id).substr(colon+1), symbol))
        return size_t(def.runtimeId);
      }
    }
  if(const size_t idx = world.rules().findSymbolIndex(symbol); idx!=size_t(-1) && world.rules().isNpcInstance(idx))
    return idx;
  if(iequals(symbol,"PC_HERO")) {
    if(const Npc* pl = world.player())
      return pl->instanceSymbol();
    }
  return std::nullopt;
  }

// An NPC of the world by its instance/persona symbol (case-insensitive fallback scan).
inline Npc* npcBySymbol(World& world, std::string_view symbol) {
  if(const auto id = npcInstanceId(world,symbol)) {
    if(Npc* n = world.findNpcByInstance(*id))
      return n;
    }
  for(uint32_t i = 0; i < world.npcCount(); ++i) {
    Npc* n = world.npcById(i);
    if(n!=nullptr && iequals(npcSymbol(world,*n),symbol))
      return n;
    }
  return nullptr;
  }

inline std::string itemSymbol(World& world, size_t cls) {
  if(cls==size_t(-1))
    return {};
  if(auto* sh = world.rules().storyHost()) {
    const auto name = sh->storyItemName(uint32_t(cls));
    if(!name.empty())
      return std::string(name);
    }
  if(const auto* reg = contentRegistryOf(world)) {
    if(const auto* item = reg->findItemByRuntimeId(uint32_t(cls)))
      return item->id;
    }
  if(const auto name = world.rules().symbolName(cls); !name.empty())
    return std::string(name);
  return {};
  }

inline std::optional<size_t> findItemInstance(World& world, std::string_view symbol) {
  if(symbol.empty())
    return std::nullopt;
  if(auto* sh = world.rules().storyHost()) {
    if(const auto id = sh->findItemInstance(symbol))
      return size_t(*id);
    }
  if(const auto* reg = contentRegistryOf(world)) {
    std::string lowerSym(symbol);
    for(char& c : lowerSym)
      c = GothicText::asciiLower(c);
    if(const auto id = reg->runtimeIdOfItem(lowerSym))
      return size_t(*id);
    for(const auto& [id, item] : reg->items()) {
      if(item.disabled)
        continue;
      if(iequals(item.id, symbol))
        return size_t(item.runtimeId);
      }
    for(const auto& [id, item] : reg->items()) {
      if(item.disabled)
        continue;
      const size_t colon = item.id.find(':');
      if(colon!=std::string::npos && iequals(std::string_view(item.id).substr(colon+1), symbol))
        return size_t(item.runtimeId);
      }
    }
  if(const size_t idx = world.rules().findSymbolIndex(symbol); idx!=size_t(-1) && !world.rules().isNpcInstance(idx))
    return idx;
  return std::nullopt;
  }

inline std::string itemDisplayName(World& world, size_t cls) {
  if(cls==size_t(-1))
    return {};
  if(auto* sh = world.rules().storyHost()) {
    if(const auto name = sh->itemNameForQuery(uint32_t(cls)))
      return std::string(*name);
    }
  if(const auto* reg = contentRegistryOf(world)) {
    if(const auto* item = reg->findItemByRuntimeId(uint32_t(cls)))
      return item->record.name;
    }
  return {};
  }

// An npc by script symbol ("PLAYER" for the hero). Symbols of monsters are shared by all of their kind
// ("WOLF"): with `near` the closest living one is taken, not just the first in the world.
inline Npc* findNpc(World& world, std::string_view name, const Npc* near = nullptr) {
  if(iequals(name,"PLAYER") || iequals(name,"HERO"))
    return world.player();
  const auto id = npcInstanceId(world,name);
  if(!id)
    return nullptr;
  if(near!=nullptr) {
    Npc*  best  = nullptr;
    float bestD = 0;
    world.detectNpc(near->position(),5000,[&](Npc& n) {
      if(n.instanceSymbol()!=*id || n.isDead() || &n==near)
        return;
      const float d = n.qDistTo(*near);
      if(best==nullptr || d<bestD) {
        best  = &n;
        bestD = d;
        }
      });
    if(best!=nullptr)
      return best;
    }
  return world.findNpcByInstance(*id);
  }

// a script state function (ZS_ATTACK, ZS_FLEE...), invalid if the scripts have none by that name
inline ScriptFn scriptState(World& world, std::string_view name) {
  auto* sh = world.rules().storyHost();
  const auto id = sh!=nullptr ? sh->storyScriptFunctionId(name) : std::nullopt;
  return id ? ScriptFn(*id) : ScriptFn();
  }

// the name of a script state function, empty if none
inline std::string stateName(World& world, ScriptFn fn) {
  auto* sh = world.rules().storyHost();
  return (fn.isValid() && sh!=nullptr) ? std::string(sh->storyProgramName(uint32_t(fn.ptr))) : std::string();
  }

// `from` hands up to `count` of `item` to `to` once it has walked up (within twice GiveRange): an attached
// npc's give_item, a free npc's give to another (v15)
inline bool giveItem(Npc& from, Npc& to, size_t item, size_t count, std::string& err) {
  if(from.qDistTo(to)>GiveRange*GiveRange*4) {
    err = "could not reach the target";
    return false;
    }
  const size_t have = from.inventory().itemCount(item);
  if(have==0) {
    err = "npc no longer has the item";
    return false;
    }
  to.addItem(item,from,std::min(have,count));
  return true;
  }

// walking, running: anything but standing at its place or doing something there
inline bool isMoving(const Npc& npc) {
  const auto bs = npc.bodyStateMasked();
  return bs==BS_WALK || bs==BS_SNEAK || bs==BS_RUN || bs==BS_SPRINT;
  }

}
