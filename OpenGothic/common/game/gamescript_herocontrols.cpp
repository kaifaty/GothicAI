#include "gamescript.h"
#include "gamescript_programs.h"

#include "game/gamesession.h"
#include "game/healing.h"
#include "gothic.h"
#include "modkit/contentregistry.h"
#include "modkit/rpg_effects.h"
#include "settings.h"
#include "utils/string_frm.h"
#include "world/benchhooks.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <limits>
#include <ranges>
#include <stdexcept>

namespace {

struct PotionHotkey {
  std::array<const char*,3> items;
  std::array<const char*,3> amounts;
  Attribute attribute;
  Attribute maximum;
  const char* emptyMessage;
  const char* fullMessage;
  };

constexpr PotionHotkey healthPotionKey = {
  {"ITPO_HEALTH_01","ITPO_HEALTH_02","ITPO_HEALTH_03"},
  {"HP_ESSENZ","HP_EXTRAKT","HP_ELIXIER"},
  ATR_HITPOINTS, ATR_HITPOINTSMAX,
  "HERO_HEALTH_POTION_MISSING", "HERO_HEALTH_POTION_FULL"
  };
constexpr PotionHotkey manaPotionKey = {
  {"ITPO_MANA_01","ITPO_MANA_02","ITPO_MANA_03"},
  {"MANA_ESSENZ","MANA_EXTRAKT","MANA_ELIXIER"},
  ATR_MANA, ATR_MANAMAX,
  "HERO_MANA_POTION_MISSING", "HERO_MANA_POTION_FULL"
  };

int32_t subtract(int32_t left, int32_t right) {
  return std::bit_cast<int32_t>(uint32_t(left)-uint32_t(right));
  }

bool containsCi(std::string_view haystack, std::string_view needle) {
  if(needle.empty())
    return true;
  if(haystack.size() < needle.size())
    return false;
  auto lower = [](char c) { return char(std::tolower(static_cast<unsigned char>(c))); };
  for(size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
    bool match = true;
    for(size_t j = 0; j < needle.size(); ++j) {
      if(lower(haystack[i + j]) != lower(needle[j])) {
        match = false;
        break;
        }
      }
    if(match)
      return true;
    }
  return false;
  }

bool isAttrStat(std::string_view stat, bool mana) {
  std::string k;
  k.reserve(stat.size());
  for(char c : stat)
    k.push_back(char(std::tolower(static_cast<unsigned char>(c))));
  return mana ? (k == "mana" || k == "atr_mana") : (k == "hp" || k == "atr_hitpoints");
  }

const modkit::ItemArchetype* pickBestHotkeyPotionArch(const Npc& pl, std::string_view group, bool mana,
                                                      int32_t missing, const modkit::ContentRegistry& registry) {
  const auto items = registry.hotkeyItems(group);
  const modkit::ItemArchetype* bestUnder = nullptr;
  int32_t bestUnderAmt  = -1;
  int32_t bestUnderPrio = std::numeric_limits<int32_t>::min();
  const modkit::ItemArchetype* smallestOver = nullptr;
  int32_t smallestOverAmt  = std::numeric_limits<int32_t>::max();
  int32_t smallestOverPrio = std::numeric_limits<int32_t>::max();
  for(const auto* arch : items) {
    if(arch == nullptr || arch->runtimeId == 0 || pl.itemCount(arch->runtimeId) == 0)
      continue;
    int32_t amt = 0;
    bool full = false;
    for(const auto& eff : arch->effects.useEffects) {
      if(eff.type == "full_restore") { full = true; break; }
      if(eff.type == "restore" && isAttrStat(eff.stat, mana))
        amt += std::max(0, eff.amount);
      }
    const int32_t effectiveAmt = full ? std::numeric_limits<int32_t>::max() : amt;
    const int32_t prio = arch->effects.hotkeyPriority;
    if(effectiveAmt > 0 && effectiveAmt <= missing) {
      if(effectiveAmt > bestUnderAmt || (effectiveAmt == bestUnderAmt && prio > bestUnderPrio)) {
        bestUnderAmt  = effectiveAmt;
        bestUnderPrio = prio;
        bestUnder     = arch;
        }
      } else if(effectiveAmt > 0) {
      if(effectiveAmt < smallestOverAmt || (effectiveAmt == smallestOverAmt && prio < smallestOverPrio)) {
        smallestOverAmt  = effectiveAmt;
        smallestOverPrio = prio;
        smallestOver     = arch;
        }
      }
    }
  return bestUnder != nullptr ? bestUnder : smallestOver;
  }

} // namespace

void GameScript::runStockHeroFeedback(std::string_view message, std::string_view line, bool gesture) {
  Gothic::inst().onPrint(itemRuntimeText(message));
  if(gesture || !line.empty()) {
    const auto self = std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot("SELF"));
    if(gesture)
      ai_playani(self,"T_DONTKNOW");
    if(!line.empty())
      sayToNpc(self,self,line,true);
    }
  }

void GameScript::runStockHeroMissingLockpick() {
  const auto hero = std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot("HERO"));
  const auto trained = npc_gettalentskill(hero,itemRuntimeInt("NPC_TALENT_PICKLOCK"));
  if(trained==itemRuntimeInt("FALSE"))
    runStockHeroFeedback("PRINT_NOPICKLOCKTALENT","$NOPICKLOCKTALENT",true);
  else
    runStockHeroFeedback("PRINT_PICKLOCKMISSING","$PICKLOCKMISSING",true);
  }

void GameScript::runStockHeroEmptyLoot() {
  const auto roll = hlp_random(100);
  setItemRuntimeInt("PLAYER_PLUNDER_IS_EMPTY.RND",roll);
  const auto& lootThresholds = activeRules().crime.emptyLootThresholds;
  if(roll<=lootThresholds.tier1Chance)
    runStockHeroFeedback("PRINT_NOTHINGTOGET","$NOTHINGTOGET");
  else if(roll<=lootThresholds.tier2Chance)
    runStockHeroFeedback("PRINT_NOTHINGTOGET02","$NOTHINGTOGET02");
  else
    runStockHeroFeedback("PRINT_NOTHINGTOGET03","$NOTHINGTOGET03");
  }

void GameScript::runStockHeroWeaponPenalty() {
  const auto hero=std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot("HERO"));
  const auto hp=hero->attribute[ATR_HITPOINTS];
  const auto& penalty=activeRules().crime.beliarPenalty;
  const int32_t den=std::max<int32_t>(1,penalty.hpDen);
  const auto next=std::max(penalty.minHp,std::bit_cast<int32_t>(uint32_t(hp)*uint32_t(penalty.hpNum))/den);
  const auto lost=subtract(hp,next);
  setItemRuntimeInt("B_BLITZINARSCH.CURRENTHITPOINTS",hp);
  setItemRuntimeInt("B_BLITZINARSCH.BLITZINARSCH_HITPOINTS",next);
  setItemRuntimeInt("B_BLITZINARSCH.ABZUG",lost);
  if(lost<=0)
    return;
  auto suffix=std::string(itemRuntimeText("HERO_WEAPON_DAMAGE_SUFFIX"));
  suffix+=itemRuntimeText("NAME_DAMAGE");
  setItemRuntimeText("B_BLITZINARSCH.CONCATTEXT1",suffix);
  const auto message=std::to_string(lost)+suffix;
  setItemRuntimeText("B_BLITZINARSCH.CONCATTEXT2",message);
  ai_printscreen(message,-1,itemRuntimeInt("YPOS_GOLDTAKEN"),itemRuntimeText("FONT_SCREENSMALL"),2);
  wld_playeffect(penalty.vfx.empty() ? std::string_view("spellFX_BELIARSRAGE") : std::string_view(penalty.vfx),
                 hero,hero,0,0,0,itemRuntimeInt("FALSE"));
  hero->attribute[ATR_HITPOINTS]=next;
  }

void GameScript::runStockHeroEquipDenial(bool player, int32_t attribute, int32_t required) {
  setItemRuntimeInt("G_CANNOTUSE.BISPLAYER",player);
  setItemRuntimeInt("G_CANNOTUSE.NATTRIBUTE",attribute);
  setItemRuntimeInt("G_CANNOTUSE.NVALUE",required);
  if(attribute==ATR_MANAMAX && required==666666) {
    setItemRuntimeText("G_CANNOTUSE.STRMESSAGE",itemRuntimeText("PRINT_ADDON_BELIARSCOURSE_MISSING"));
    runStockHeroWeaponPenalty();
    setItemRuntimeInt("SC_FAILEDTOEQUIPBELIARSWEAPON",itemRuntimeInt("TRUE"));
    } else {
    static constexpr std::string_view captions[] = {
      "PRINT_HITPOINTS_MISSING", "PRINT_HITPOINTS_MAX_MISSING", "PRINT_MANA_MISSING",
      "PRINT_MANA_MAX_MISSING", "PRINT_STRENGTH_MISSING", "PRINT_DEXTERITY_MISSING",
      };
    int32_t current=0;
    auto reason=itemRuntimeText("HERO_EQUIP_UNKNOWN_REASON");
    if(attribute>=0 && size_t(attribute)<std::size(captions)) {
      const auto self=std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot("SELF"));
      if(self)
        current=self->attribute[attribute];
      reason=itemRuntimeText(captions[attribute]);
      }
    const auto missing=subtract(required,current);
    const auto number=std::to_string(missing);
    auto message=number;
    message+=itemRuntimeText("HERO_EQUIP_ATTRIBUTE_SUFFIX");
    message+=reason;
    setItemRuntimeText("G_CANNOTUSE.STRATTRIBUTEMISSING",reason);
    setItemRuntimeInt("G_CANNOTUSE.NATTRIBUTEVALUE",current);
    setItemRuntimeInt("G_CANNOTUSE.NDIFFERENCE",missing);
    setItemRuntimeText("G_CANNOTUSE.STRDIFFERENCE",number);
    setItemRuntimeText("G_CANNOTUSE.STRMESSAGE",message);
    }
  if(player)
    Gothic::inst().onPrint(itemRuntimeText("G_CANNOTUSE.STRMESSAGE"));
  }

void GameScript::runStockHeroCastDenial(bool player, int32_t requiredCircle, int32_t actualCircle) {
  const auto missing=subtract(requiredCircle,actualCircle);
  const auto number=std::to_string(missing);
  auto message=number;
  message+=itemRuntimeText("HERO_CAST_CIRCLE_SUFFIX");
  message+=itemRuntimeText("PRINT_MAGCIRCLES_MISSING");
  setItemRuntimeInt("G_CANNOTCAST.BISPLAYER",player);
  setItemRuntimeInt("G_CANNOTCAST.NCIRCLENEEDED",requiredCircle);
  setItemRuntimeInt("G_CANNOTCAST.NCIRCLEPOSSESSED",actualCircle);
  setItemRuntimeInt("G_CANNOTCAST.NDIFFERENCE",missing);
  setItemRuntimeText("G_CANNOTCAST.STRDIFFERENCE",number);
  setItemRuntimeText("G_CANNOTCAST.STRMESSAGE",message);
  if(player)
    Gothic::inst().onPrint(message);
  }

int GameScript::playerHotKeyScreenMap(Npc& pl) {
  ActorScope self(storyActorSlot("SELF"), &pl);
  const auto hero = std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot("HERO"));
  constexpr auto saved       = "PLAYERMAPINSTANCE";
  constexpr auto oldInstance = "PLAYER_HOTKEY_SCREEN_MAP.OLDINSTANCE";
  constexpr auto newInstance = "PLAYER_HOTKEY_SCREEN_MAP.NEWINSTANCE";
  int32_t old = itemRuntimeInt(saved);
  setItemRuntimeInt(oldInstance, old);
  const auto saveMap = [&](int32_t item) {
    setItemRuntimeInt("B_SETPLAYERMAP.MAPINSTANCE", item);
    setItemRuntimeInt(saved, item);
    };
  if(npc_hasitems(hero, old) < 1 && old > 0) {
    old = 0;
    setItemRuntimeInt(oldInstance, old);
    saveMap(old);
    }
  setItemRuntimeInt(newInstance, old);

  const auto& registry = owner.contentRegistry();
  int32_t map = old;
  if(!registry.mapPresetItems().empty()) {
    if(old > 0) {
      if(const auto* arch = registry.findItemByRuntimeId(uint32_t(old));
         arch != nullptr && arch->effects.mapPreset.has_value() &&
         !arch->effects.mapPreset->worldId.empty()) {
        if(!containsCi(pl.world().name(), arch->effects.mapPreset->worldId))
          setItemRuntimeInt(newInstance, 0);
        }
      }
    if(itemRuntimeInt(newInstance) <= 0) {
      const int32_t chosen = modkit::ItemEffectRuntime::openMap(
        pl, registry, [&](Npc&, const modkit::ItemArchetype& arch) {
          setItemRuntimeInt(newInstance, int32_t(arch.runtimeId));
          saveMap(int32_t(arch.runtimeId));
          return int32_t(arch.runtimeId);
          });
      if(chosen > 0)
        map = chosen;
      else
        map = old;
      } else {
      map = itemRuntimeInt(newInstance);
      if(map > 0)
        saveMap(map);
      }
    } else {
    static constexpr const char* maps[] = {
      "ITWR_MAP_NEWWORLD","ITWR_MAP_SHRINE_MIS","ITWR_MAP_CAVES_MIS","ITWR_MAP_NEWWORLD_ORNAMENTS_ADDON",
      "ITWR_MAP_NEWWORLD_DEXTER","ITWR_SHATTEREDGOLEM_MIS","ITWR_MAP_ORCELITE_MIS","ITWR_MAP_NEWWORLD_CITY",
      "ITWR_MAP_OLDWORLD","ITWR_MAP_OLDWORLD_OREMINES_MIS","ITWR_MAP_ADDONWORLD","ITWR_ADDON_TREASUREMAP",
      };
    std::array<int32_t, std::size(maps)> ids;
    std::transform(std::begin(maps), std::end(maps), ids.begin(),
                   [&](const char* name) { return int32_t(findItemInstance(name).value()); });
    const std::span<const int32_t> all(ids);
    const auto khorinis   = all.first<8>();
    const auto valley     = all.subspan<8, 2>();
    const auto jharkendar = all.last<2>();
    const int32_t level   = itemRuntimeInt("CURRENTLEVEL");
    const auto filter     = [&](std::span<const int32_t> group, const char* name) {
      if(level != itemRuntimeInt(name) && std::ranges::find(group, old) != group.end())
        setItemRuntimeInt(newInstance, 0);
      };
    filter(khorinis, "NEWWORLD_ZEN");
    filter(valley, "OLDWORLD_ZEN");
    filter(jharkendar, "ADDONWORLD_ZEN");
    const auto firstOwned = [&](std::span<const int32_t> group) -> int32_t {
      const auto it = std::ranges::find_if(group, [&](int32_t id) { return npc_hasitems(hero, id) >= 1; });
      return it == group.end() ? 0 : *it;
      };
    if(itemRuntimeInt(newInstance) <= 0) {
      std::span<const int32_t> group;
      if(level == itemRuntimeInt("NEWWORLD_ZEN"))        group = khorinis;
      else if(level == itemRuntimeInt("OLDWORLD_ZEN"))   group = valley;
      else if(level == itemRuntimeInt("ADDONWORLD_ZEN")) group = jharkendar;
      setItemRuntimeInt(newInstance, firstOwned(group));
      }
    if(old <= 0 && itemRuntimeInt(newInstance) <= 0)
      setItemRuntimeInt(newInstance, firstOwned(all));
    const int32_t selected = itemRuntimeInt(newInstance);
    if(selected > 0) {
      saveMap(selected);
      map = selected;
      }
    }

  if(map >= 0)
    pl.useItem(size_t(map));
  return map;
  }

bool GameScript::useInstantHotkeyPotion(Npc& pl, bool mana, std::string_view emptyMsg, std::string_view fullMsg) {
  const auto& registry = owner.contentRegistry();
  const char* group = mana ? "mana" : "hp";
  const auto items = registry.hotkeyItems(group);
  if(items.empty())
    return false;
  const int32_t missing = subtract(pl.attribute(mana ? ATR_MANAMAX : ATR_HITPOINTSMAX),
                                   pl.attribute(mana ? ATR_MANA : ATR_HITPOINTS));
  if(missing <= 0) {
    Gothic::inst().onPrint(itemRuntimeText(fullMsg));
    return true;
    }
  const modkit::ItemArchetype* chosen = pickBestHotkeyPotionArch(pl, group, mana, missing, registry);
  if(chosen == nullptr) {
    for(const auto* arch : items) {
      if(arch != nullptr && arch->runtimeId != 0 && pl.itemCount(arch->runtimeId) > 0) {
        chosen = arch;
        break;
        }
      }
    }
  if(chosen == nullptr) {
    Gothic::inst().onPrint(itemRuntimeText(emptyMsg));
    return true;
    }
  Item* it = pl.getItem(chosen->runtimeId);
  if(it == nullptr) {
    Gothic::inst().onPrint(itemRuntimeText(emptyMsg));
    return true;
    }
  const size_t before = pl.itemCount(chosen->runtimeId);
  if(executeItemUseEffects(pl, *it, *chosen)) {
    if(pl.itemCount(chosen->runtimeId) == before)
      pl.delItem(chosen->runtimeId, 1);
    snd_play("DRINKBOTTLE");
    }
  return true;
  }

void GameScript::playerHotLamePotion(Npc& pl) {
  if(Settings::getI("GAME", "usePotionKeys") == 0)
    return;
  if(Settings::physicsFlags().meleeHealInterrupt && startHotkeyPotion(pl, true))
    return;
  if(pl.isDown())
    return;
  const int32_t missing = subtract(pl.attribute(ATR_MANAMAX), pl.attribute(ATR_MANA));
  if(Settings::physicsFlags().meleeHealInterrupt) {
    if(!owner.contentRegistry().hotkeyItems("mana").empty()) {
      Gothic::inst().onPrint(itemRuntimeText(missing <= 0 ? manaPotionKey.fullMessage : manaPotionKey.emptyMessage));
      return;
      }
    } else if(useInstantHotkeyPotion(pl, true, manaPotionKey.emptyMessage, manaPotionKey.fullMessage)) {
    return;
    }
  const auto hero = std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot("HERO"));
  for(size_t i = manaPotionKey.items.size(); i > 0; --i) {
    const auto id = int32_t(findItemInstance(manaPotionKey.items[i - 1]).value());
    const auto amt = itemRuntimeInt(manaPotionKey.amounts[i - 1]);
    if(npc_hasitems(hero, id) > 0 && missing >= amt) {
      pl.useItem(size_t(id), Item::NSLOT, false);
      snd_play("DRINKBOTTLE");
      return;
      }
    }
  if(missing != 0) {
    for(size_t i = 0; i < manaPotionKey.items.size(); ++i) {
      const auto id = int32_t(findItemInstance(manaPotionKey.items[i]).value());
      if(npc_hasitems(hero, id) > 0) {
        pl.useItem(size_t(id), Item::NSLOT, false);
        snd_play("DRINKBOTTLE");
        return;
        }
      }
    }
  Gothic::inst().onPrint(itemRuntimeText(missing != 0 ? manaPotionKey.emptyMessage : manaPotionKey.fullMessage));
  }

void GameScript::playerHotLameHeal(Npc& pl) {
  if(Settings::getI("GAME", "usePotionKeys") == 0)
    return;
  if(Settings::physicsFlags().meleeHealInterrupt && startHotkeyPotion(pl, false))
    return;
  if(pl.isDown())
    return;
  const int32_t missing = subtract(pl.attribute(ATR_HITPOINTSMAX), pl.attribute(ATR_HITPOINTS));
  if(Settings::physicsFlags().meleeHealInterrupt) {
    if(!owner.contentRegistry().hotkeyItems("hp").empty()) {
      Gothic::inst().onPrint(itemRuntimeText(missing <= 0 ? healthPotionKey.fullMessage : healthPotionKey.emptyMessage));
      return;
      }
    } else if(useInstantHotkeyPotion(pl, false, healthPotionKey.emptyMessage, healthPotionKey.fullMessage)) {
    return;
    }
  const auto hero = std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot("HERO"));
  for(size_t i = healthPotionKey.items.size(); i > 0; --i) {
    const auto id = int32_t(findItemInstance(healthPotionKey.items[i - 1]).value());
    const auto amt = itemRuntimeInt(healthPotionKey.amounts[i - 1]);
    if(npc_hasitems(hero, id) > 0 && missing >= amt) {
      pl.useItem(size_t(id), Item::NSLOT, false);
      snd_play("DRINKBOTTLE");
      return;
      }
    }
  if(missing != 0) {
    for(size_t i = 0; i < healthPotionKey.items.size(); ++i) {
      const auto id = int32_t(findItemInstance(healthPotionKey.items[i]).value());
      if(npc_hasitems(hero, id) > 0) {
        pl.useItem(size_t(id), Item::NSLOT, false);
        snd_play("DRINKBOTTLE");
        return;
        }
      }
    }
  Gothic::inst().onPrint(itemRuntimeText(missing != 0 ? healthPotionKey.emptyMessage : healthPotionKey.fullMessage));
  }

bool GameScript::startHotkeyPotion(Npc& pl, bool mana) {
  const char* kind = mana ? "mana" : "health";
  auto note = [kind](std::string_view item) {
    if(Bench::isActive())
      Bench::note(string_frm("heal hotkey ",kind,": ",item).c_str());
    };
  if(pl.isDown()) {
    note("none");
    return true;
    }
  if(pl.hasState(BS_ITEMINTERACT) || pl.hasQueuedItemUse())
    return true;

  const auto& potion = mana ? manaPotionKey : healthPotionKey;
  const auto missing = pl.attribute(potion.maximum) - pl.attribute(potion.attribute);
  const auto& registry = owner.contentRegistry();
  const auto modPotions = registry.hotkeyItems(mana ? "mana" : "hp");
  size_t selected = Healing::NoPotion;
  if(!modPotions.empty()) {
    if(const auto* chosen = pickBestHotkeyPotionArch(pl, mana ? "mana" : "hp", mana, missing, registry))
      selected = size_t(chosen->runtimeId);
    } else {
    Healing::Potion candidates[3] = {};
    for(size_t i = 0; i < potion.items.size(); ++i) {
      const auto id = findItemInstance(potion.items[i]);
      if(!id)
        throw std::runtime_error("missing potion hotkey item " + std::string(potion.items[i]));
      candidates[i] = {*id, itemRuntimeInt(potion.amounts[i]), pl.itemCount(*id) > 0};
      }
    // PLAYER_HOTKEY_LAME_* uses the strongest dose that fits the missing amount,
    // otherwise the weakest available dose. The caller handles feedback when none can be used.
    selected = Healing::choosePotion(candidates, missing);
    }
  if(selected==Healing::NoPotion) {
    note("none");
    return false;
    }
  const auto itemName=storyItemName(uint32_t(selected));
  note(itemName);
  if(pl.weaponState()!=WeaponState::NoWeapon && pl.itemUseInHandAnimation(*pl.getItem(selected)).empty()) {
    if(Bench::isActive())
      Bench::note(("item use "+std::string(Bench::who(&pl))+": "+
                      std::string(itemName)+" holster path: no compatible in-hand clip or deferred effect").c_str());
    pl.stopAnim("");
    pl.aiPush(AiQueue::aiRemoveWeapon());
    }
  pl.aiPush(AiQueue::aiUseItem(int32_t(selected)));
  return true;
  }
