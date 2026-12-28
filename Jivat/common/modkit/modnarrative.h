#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace modkit {

enum class QuestStatus : uint8_t {
  None     = 0,
  Running  = 1,
  Success  = 2,
  Failed   = 3,
  Obsolete = 4,
  };

enum class QuestSection : uint8_t {
  Mission = 0,
  Note    = 1,
  };

inline std::string_view questStatusName(QuestStatus s) noexcept {
  switch(s) {
    case QuestStatus::None:     return "none";
    case QuestStatus::Running:  return "running";
    case QuestStatus::Success:  return "success";
    case QuestStatus::Failed:   return "failed";
    case QuestStatus::Obsolete: return "obsolete";
    }
  return "none";
  }

inline std::optional<QuestStatus> parseQuestStatus(std::string_view s) noexcept {
  if(s == "none")     return QuestStatus::None;
  if(s == "running")  return QuestStatus::Running;
  if(s == "success")  return QuestStatus::Success;
  if(s == "failed")   return QuestStatus::Failed;
  if(s == "obsolete") return QuestStatus::Obsolete;
  return std::nullopt;
  }

struct QuestDef final {
  std::string              id;            // canonical "mod:quest"
  std::string              title;         // UTF-8 display title
  QuestSection             section = QuestSection::Mission;
  std::string              summary;       // short summary for UI / AI
  std::string              initialEntry;  // optional initial journal entry
  std::vector<std::string> aiTags;
  std::string              topicSymbol;   // optional stock TOPIC_* symbol
  int32_t                  closeOnChapter = 0; // 0 = no auto-closure; 2..6 = close when chapter >= N
  QuestStatus              closeStatus    = QuestStatus::Obsolete;
  std::vector<int32_t>     closeExcludeGuilds; // guilds exempt from auto-closure
  std::string              onStartHook;
  std::string              onCompleteHook;
  bool                     disabled = false;
  std::string              ownerMod;
  };

struct QuestRuntimeState final {
  std::string              id;
  std::string              title;
  QuestSection             section     = QuestSection::Mission;
  QuestStatus              status      = QuestStatus::Running;
  std::vector<std::string> entries;
  uint64_t                 updatedAtMs = 0;
  std::string              ownerMod;
  };

struct DialogLineDef final {
  bool        hero = false;  // true = spoken by hero, false = spoken by NPC
  std::string text;          // UTF-8
  std::string audio;         // optional OU audio cue / WAV key
  std::string anim;          // optional gesture/animation name
  };

// Declarative narrative action executed by RpgStoryRuntime (dialogs, sub-choices, triggers, chapters).
struct DialogActionDef final {
  // "quest_start" | "quest_entry" | "quest_status" | "set_flag" | "add_flag" |
  // "give_item" | "take_item" | "give_xp" | "set_chapter" | "trigger" |
  // "set_routine" | "open_trade" | "end_dialog" | "emit_fact"
  std::string kind;
  std::string target;      // quest id, flag name, item id, routine id, trigger id, etc.
  std::string text;        // journal entry text, quest title, or fact text
  int32_t     intValue = 0; // item count, XP amount, flag value/delta, chapter number
  QuestStatus status   = QuestStatus::Running;
  };

struct DialogChoiceDef final {
  std::string                  id;            // unique choice id within dialog
  std::string                  title;         // UTF-8 label shown in DialogMenu
  int32_t                      nr        = 10;
  std::vector<std::string>     requiresFlags; // all listed story flags must be non-zero
  std::vector<DialogLineDef>   lines;
  std::vector<DialogActionDef> actions;
  std::string                  conditionIrJson;
  std::string                  stepsIrJson;
  bool                         endDialog = false;
  };

struct DialogDef final {
  std::string                  id;            // canonical "mod:dialog"
  std::string                  npc;           // uppercase NPC script symbol (e.g. "VLK_412_HARAD")
  std::string                  title;         // UTF-8 choice label
  int32_t                      nr        = 10;
  bool                         important = false;
  bool                         permanent = false;
  bool                         trade     = false;
  std::string                  requiresQuest;
  QuestStatus                  requiresQuestStatus = QuestStatus::None;
  int32_t                      requiresChapterMin  = 0; // 0 = no min
  int32_t                      requiresChapterMax  = 0; // 0 = no max
  std::vector<std::string>     requiresFlags;
  std::vector<std::string>     requiresKnownDialogs;
  std::string                  conditionHook; // optional Luau hook / tag
  std::string                  execHook;      // optional Luau hook / tag
  std::string                  choicesHook;   // optional Luau hook / tag
  std::string                  conditionSymbol; // stock C_INFO.CONDITION symbol (metadata)
  std::string                  infoSymbol;      // stock C_INFO.INFORMATION symbol (metadata)
  std::vector<DialogLineDef>   lines;
  std::vector<DialogChoiceDef> choices;
  std::vector<DialogActionDef> actions;
  // M8a unified StoryIR (Option C): declarative AST programs shared by base_gothic, mods & AI Director.
  std::string                  conditionIrJson;
  std::string                  stepsIrJson;
  std::string                  prependStepsIrJson;
  std::string                  appendStepsIrJson;
  bool                         disabled = false;
  std::string                  ownerMod;
  };

struct ChapterDef final {
  std::string              id;          // canonical "mod:chapter_2"
  int32_t                  chapter = 1; // >= 1
  std::string              title;       // UTF-8 banner title
  std::string              subtitle;    // UTF-8 banner subtitle
  std::string              image;       // chapter screen background texture
  std::string              sound;       // chapter intro sound/music cue
  int32_t                  durationMs = 6000;
  std::vector<std::string> closeQuests; // canonical quest IDs to auto-close on entry
  std::string              onEnterHook;
  bool                     disabled = false;
  std::string              ownerMod;
  };

struct TriggerDef final {
  std::string                  id;          // canonical "mod:trigger"
  std::string                  handler; // Shared handler key. The canonical id addresses just this target.
  std::string                  world;       // optional world filter (e.g. "NEWWORLD.ZEN")
  bool                         once = false;
  int32_t                      requiresChapterMin = 0;
  std::vector<std::string>     requiresFlags;
  std::vector<DialogActionDef> actions;
  std::string                  conditionIrJson;
  std::string                  stepsIrJson;
  std::string                  prependStepsIrJson;
  std::string                  appendStepsIrJson;
  std::string                  onTriggerHook;
  bool                         disabled = false;
  std::string                  ownerMod;
  };

struct AmbientDialogDef final {
  int32_t                  guild    = 0;
  uint32_t                 npcTypes = 0;
  int32_t                  voice    = -1; // -1 = any voice
  std::string              suffix;
  std::vector<std::string> dialogs;
  std::string              ownerMod;
  };

struct FactionDef final {
  std::string id;           // canonical "base_gothic:citizens" / "gothic:citizens" or "mod:faction"
  std::string name;
  std::string description;
  bool        disabled = false;
  std::string ownerMod;
  };

struct GuildValuesDef final {
  int32_t     waterDepthKnee    = 0;
  int32_t     waterDepthChest   = 0;
  int32_t     jumpupHeight      = 0;
  int32_t     swimTime          = 0;
  int32_t     diveTime          = 0;
  int32_t     stepHeight        = 0;
  int32_t     jumplowHeight     = 0;
  int32_t     jumpmidHeight     = 0;
  int32_t     slideAngle        = 0;
  int32_t     slideAngle2       = 0;
  int32_t     disableAutoroll   = 0;
  int32_t     surfaceAlign      = 0;
  int32_t     climbHeadingAngle = 0;
  int32_t     climbHorizAngle   = 0;
  int32_t     climbGroundAngle  = 0;
  int32_t     fightRangeBase    = 0;
  int32_t     fightRangeFist    = 0;
  int32_t     fightRangeG       = 0;
  int32_t     fightRange1hs     = 0;
  int32_t     fightRange1ha     = 0;
  int32_t     fightRange2hs     = 0;
  int32_t     fightRange2ha     = 0;
  int32_t     falldownHeight    = 0;
  int32_t     falldownDamage    = 0;
  int32_t     bloodDisabled     = 0;
  int32_t     bloodMaxDistance  = 0;
  int32_t     bloodAmount       = 0;
  int32_t     bloodFlow         = 0;
  std::string bloodEmitter;
  std::string bloodTexture;
  int32_t     turnSpeed         = 0;
  };

struct GuildConfigDef final {
  int32_t     guildCount      = 66;
  int32_t     tableSize       = 42;
  int32_t     noneGuild       = 0;
  int32_t     publicGuild     = 15;
  int32_t     humanGuild      = 1;
  int32_t     humanSeparator  = 16;
  int32_t     orcSeparator    = 58;
  int32_t     beyondFlags     = 0;
  std::string defaultAttitude = "hostile";
  };

struct GuildDef final {
  int32_t                  id               = 0;
  std::string              symbol;
  std::string              displayName;
  std::string              faction;
  std::vector<std::string> traits;
  bool                     isToughGuy       = false;
  bool                     callsGuards      = false;
  std::string              jurisdiction;
  bool                     botheredByWeapon = true;
  GuildValuesDef           values{};
  bool                     hasValues        = false;
  uint64_t                 valuesFieldMask  = 0;
  };

struct GuildAttitudeEntry final {
  int32_t     from     = 0;
  int32_t     to       = 0;
  std::string attitude = "hostile";
  };

struct MonsterAttitudeEntry final {
  int32_t     from     = 0;
  int32_t     to       = 0;
  std::string attitude = "hostile";
  };

struct GuildAttitudeOverride final {
  int32_t     from         = 0;
  int32_t     to           = 0;
  std::string attitude     = "hostile";
  std::string ownerMod;
  bool        monsterTable = false;
  };

struct GuildRulesConfig final {
  GuildConfigDef                    config{};
  std::vector<GuildDef>             guilds;
  std::vector<GuildAttitudeEntry>   attitudes;
  std::vector<MonsterAttitudeEntry> monsterAttitudes;

  const GuildDef* findGuildById(int32_t id) const noexcept {
    for(const auto& g : guilds)
      if(g.id == id)
        return &g;
    return nullptr;
    }

  const GuildDef* findGuildBySymbol(std::string_view symbol) const noexcept {
    for(const auto& g : guilds)
      if(g.symbol == symbol)
        return &g;
    return nullptr;
    }
  };

struct ModFact final {
  std::string              factId;
  std::string              mod;
  std::string              scope = "global"; // "global" | "npc" | "faction"
  std::string              subject;          // NPC symbol, faction ID, or empty
  std::string              text;             // UTF-8 natural-language fact for AI NPCs
  std::vector<std::string> tags;
  uint64_t                 gameTimeMs = 0;
  };

struct ModDialogChoice final {
  std::string dialogId;
  std::string choiceId; // non-empty for nested sub-choices (`updateDialog`)
  std::string title;    // UTF-8
  int32_t     nr        = 10;
  bool        important = false;
  bool        isTrade   = false;
  };

} // namespace modkit
