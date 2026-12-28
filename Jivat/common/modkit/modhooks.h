#pragma once

#include "entityid.h"

#include <cstdint>
#include <optional>
#include <string>

namespace modkit {

struct ItemUseHookInput final {
  EntityId    actor{};
  std::string itemId;
  std::string scriptFn;
  uint8_t     stateIndex = 0;
  bool        isPlayer   = false;
  };

struct ItemEquipHookInput final {
  EntityId    actor{};
  std::string itemId;
  std::string scriptFn;
  bool        equip    = true;
  bool        isPlayer = false;
  int32_t     failedAttribute = -1;
  int32_t     requiredValue = 0;
  };

struct SpellManaHookInput final {
  EntityId    caster{};
  EntityId    target{};
  int32_t     spellId = 0;
  std::string spellCanonicalId;
  std::string scriptFn;
  int32_t     manaInvested   = 0;
  int32_t     manaCost       = 0;
  int32_t     spellLevel     = 0;
  bool        isScroll       = false;
  bool        targetSelected = false;
  bool        release        = false;
  };

struct SpellManaHookResult final {
  bool                       handled   = false;
  bool                       hasStatus = false;
  int32_t                    status    = 0;
  std::optional<int32_t>     manaCost;
  std::optional<int32_t>     nextLevel;
  std::optional<std::string> fxName;
  };

struct SpellExecuteHookInput final {
  EntityId    caster{};
  EntityId    target{};
  int32_t     spellId = 0;
  std::string spellCanonicalId;
  std::string scriptFn;
  int32_t     manaInvested = 0;
  int32_t     spellLevel   = 0;
  bool        isScroll     = false;
  };

struct RoutineLifecycleHookInput final {
  EntityId    entity{};
  std::string npcSymbol;
  std::string stateId;    // canonical "ns:zs_..." or uppercase "ZS_..."
  std::string waypoint;
  int32_t     hour   = 0;
  int32_t     minute = 0;
  };

struct RoutineLifecycleHookResult final {
  bool        handled = false;
  bool        cancel  = false;
  std::string nextState;
  };

struct DialogCanShowHookInput final {
  EntityId    player{};
  EntityId    npc{};
  std::string dialogId;
  std::string npcSymbol;
  bool        important = false;
  };

struct DialogCanShowHookResult final {
  bool decided = false;
  bool visible = true;
  };

struct DialogChoicesHookInput final {
  EntityId    player{};
  EntityId    npc{};
  std::string dialogId;
  std::string npcSymbol;
  };

struct DialogExecHookInput final {
  EntityId    player{};
  EntityId    npc{};
  std::string dialogId;
  std::string choiceId;
  std::string npcSymbol;
  };

struct DialogExecHookResult final {
  bool handled   = false;
  bool openTrade = false;
  bool endDialog = false;
  };

struct ChapterEnterHookInput final {
  EntityId    hero{};
  int32_t     chapter   = 1;
  std::string chapterId;
  int32_t     heroGuild = 0;
  };

struct ChapterEnterHookResult final {
  bool handled = false;
  bool cancel  = false;
  };

struct TriggerFireHookInput final {
  EntityId    hero{};
  std::string triggerId;
  std::string handler;
  std::string world;
  };

struct TriggerFireHookResult final {
  bool handled = false;
  bool cancel  = false;
  };

struct WorldEnterHookInput final {
  EntityId    hero{};
  std::string worldId;
  std::string worldStem;
  std::string prevWorld;
  std::string waypoint;
  bool        firstTime = false;
  int32_t     chapter   = 1;
  int32_t     heroGuild = 0;
  };

struct WorldEnterHookResult final {
  bool handled = false;
  bool cancel  = false;
  };

struct WorldLeaveHookInput final {
  EntityId    hero{};
  std::string worldId;
  std::string worldStem;
  std::string nextWorld;
  std::string waypoint;
  };

struct PerceptionAssessHookInput final {
  EntityId    npc{};
  std::string npcSymbol;
  EntityId    other{};
  std::string otherSymbol;
  EntityId    victim{};
  std::string perceptionName;
  };

struct PerceptionAssessHookResult final {
  bool handled = false;
  bool cancel  = false;
  };

struct AiStateHookInput final {
  EntityId    npc{};
  std::string npcSymbol;
  EntityId    other{};
  std::string stateName;
  };

struct AiStateHookResult final {
  bool handled = false;
  bool cancel  = false;
  };

struct CrimeReportHookInput final {
  EntityId    witness{};
  std::string witnessSymbol;
  EntityId    offender{};
  int32_t     crime = 0;
  int32_t     day   = 0;
  };

struct CrimeReportHookResult final {
  bool                   cancel = false;
  std::optional<int32_t> crimeOverride;
  };

struct CombatDodgeHookInput final {
  EntityId    actor{};
  std::string actorSymbol;
  std::string kind;      // "dash" | "roll" | "heavy_roll"
  std::string direction; // "back" | "left" | "right" | "forward"
  float       staminaCost = 15.f;
  uint64_t    iFrameEndMs = 360;
  };

struct CombatDodgeHookResult final {
  bool                    cancel = false;
  std::optional<float>    staminaCostOverride;
  std::optional<uint64_t> iFrameEndMsOverride;
  };

struct AiToolCallHookInput final {
  std::string toolName;
  std::string npcSymbol;
  EntityId    npc{};
  EntityId    player{};
  std::string argsJson;
  };

struct AiToolCallHookResult final {
  bool        handled = false;
  bool        ok      = true;
  std::string message;
  };

}
