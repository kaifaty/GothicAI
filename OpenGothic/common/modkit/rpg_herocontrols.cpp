#include "rpg_herocontrols.h"

#include "utils/ascii.h"
#include "world/aiqueue.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"

#include <algorithm>
#include <bit>

namespace modkit {

bool RpgHeroControls::containsCi(std::string_view haystack, std::string_view needle) noexcept {
  if(needle.empty())
    return true;
  if(haystack.size() < needle.size())
    return false;
  for(size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
    bool match = true;
    for(size_t j = 0; j < needle.size(); ++j) {
      if(GothicText::asciiLower(haystack[i + j]) != GothicText::asciiLower(needle[j])) {
        match = false;
        break;
        }
      }
    if(match)
      return true;
    }
  return false;
  }

BeliarPenaltyResult RpgHeroControls::computeBeliarPenalty(int32_t currentHp, const RulesDef& rules) noexcept {
  const auto& p   = rules.crime.beliarPenalty;
  const int32_t d = std::max<int32_t>(1, p.hpDen);
  const int32_t n = std::max(p.minHp, std::bit_cast<int32_t>(uint32_t(currentHp) * uint32_t(p.hpNum)) / d);
  const int32_t l = std::bit_cast<int32_t>(uint32_t(currentHp) - uint32_t(n));
  return {n, l};
  }

EmptyLootKeys RpgHeroControls::selectEmptyLootKeys(int32_t roll, const RulesDef& rules) noexcept {
  const auto& t = rules.crime.emptyLootThresholds;
  if(roll <= t.tier1Chance)
    return {"PRINT_NOTHINGTOGET", "NOTHINGTOGET"};
  if(roll <= t.tier2Chance)
    return {"PRINT_NOTHINGTOGET02", "NOTHINGTOGET02"};
  return {"PRINT_NOTHINGTOGET03", "NOTHINGTOGET03"};
  }

bool RpgHeroControls::startAnimatedHotkeyPotion(Npc& player,
                                                bool mana,
                                                const ContentRegistry& registry,
                                                const BenchNoteFn& onSelectedName) {
  if(player.isDown()) {
    if(onSelectedName)
      onSelectedName("none");
    return true;
    }
  if(player.hasState(BS_ITEMINTERACT) || player.hasQueuedItemUse())
    return true;
  const char* group = mana ? "mana" : "hp";
  const int32_t missing = player.attribute(mana ? ATR_MANAMAX : ATR_HITPOINTSMAX) -
                          player.attribute(mana ? ATR_MANA : ATR_HITPOINTS);
  if(missing <= 0) {
    if(onSelectedName)
      onSelectedName("none");
    return false;
    }
  const auto* chosen = ItemEffectRuntime::pickBestHotkeyPotionArch(player, group, mana, missing, registry);
  if(chosen == nullptr || chosen->runtimeId == 0) {
    if(onSelectedName)
      onSelectedName("none");
    return false;
    }
  const size_t selected = size_t(chosen->runtimeId);
  if(onSelectedName)
    onSelectedName(chosen->id);
  if(player.weaponState() != WeaponState::NoWeapon &&
     player.getItem(selected) != nullptr &&
     player.itemUseInHandAnimation(*player.getItem(selected)).empty()) {
    player.stopAnim("");
    player.aiPush(AiQueue::aiRemoveWeapon());
    }
  player.aiPush(AiQueue::aiUseItem(int32_t(selected)));
  return true;
  }

bool RpgHeroControls::useInstantHotkeyPotion(Npc& player,
                                             bool mana,
                                             const ContentRegistry& registry,
                                             ItemEffectRuntime& itemRuntime,
                                             const RpgEffectEnv& env,
                                             std::string_view emptyMsg,
                                             std::string_view fullMsg,
                                             const PrintFn& emitPrint,
                                             const SoundFn& playSound,
                                             const ExecuteUseFn& executeUse) {
  const char* group = mana ? "mana" : "hp";
  const auto items = registry.hotkeyItems(group);
  if(items.empty())
    return false;
  const int32_t missing = std::bit_cast<int32_t>(
    uint32_t(player.attribute(mana ? ATR_MANAMAX : ATR_HITPOINTSMAX)) -
    uint32_t(player.attribute(mana ? ATR_MANA : ATR_HITPOINTS)));
  if(missing <= 0) {
    if(emitPrint)
      emitPrint(fullMsg);
    return true;
    }
  const ItemArchetype* chosen = ItemEffectRuntime::pickBestHotkeyPotionArch(player, group, mana, missing, registry);
  if(chosen == nullptr) {
    for(const auto* arch : items) {
      if(arch != nullptr && arch->runtimeId != 0 && player.itemCount(arch->runtimeId) > 0) {
        chosen = arch;
        break;
        }
      }
    }
  if(chosen == nullptr) {
    if(emitPrint)
      emitPrint(emptyMsg);
    return true;
    }
  Item* it = player.getItem(chosen->runtimeId);
  if(it == nullptr) {
    if(emitPrint)
      emitPrint(emptyMsg);
    return true;
    }
  const size_t before = player.itemCount(chosen->runtimeId);
  const bool executed = executeUse ? executeUse(player, *it, *chosen)
                                   : itemRuntime.executeUse(player, *it, *chosen, env);
  if(executed) {
    if(player.itemCount(chosen->runtimeId) == before)
      player.delItem(chosen->runtimeId, 1);
    if(playSound)
      playSound("DRINKBOTTLE");
    }
  return true;
  }

} // namespace modkit
