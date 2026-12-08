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
  };

struct DialogDef final {
  std::string                id;            // canonical "mod:dialog"
  std::string                npc;           // uppercase NPC script symbol (e.g. "VLK_412_HARAD")
  std::string                title;         // UTF-8 choice label
  int32_t                    nr        = 10;
  bool                       important = false;
  bool                       permanent = false;
  std::string                requiresQuest;
  QuestStatus                requiresQuestStatus = QuestStatus::None;
  std::string                conditionHook; // optional Luau hook / tag
  std::vector<DialogLineDef> lines;
  bool                       disabled = false;
  std::string                ownerMod;
  };

struct FactionDef final {
  std::string id;           // canonical "base_gothic:citizens" / "gothic:citizens" or "mod:faction"
  std::string name;
  std::string description;
  bool        disabled = false;
  std::string ownerMod;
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
  std::string title; // UTF-8
  int32_t     nr        = 10;
  bool        important = false;
  };

} // namespace modkit
