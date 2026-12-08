#pragma once

#include "modv2schemas.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace modkit {

// Unified Phase M2 Data Stage schemas for trades, trophies, placements, routines, activities,
// localized strings (UI / OU / SVM), and per-field patch provenance.

// --- data/trades.json ---

struct TradeGrantDef final {
  std::string itemId;     // canonical item ID
  std::string itemSymbol; // optional Daedalus item/global symbol (e.g. "RI_PROTFIRE02")
  uint32_t    amount = 1;
  };

struct TradeBatchDef final {
  std::string                id;
  std::optional<int32_t>     minimumChapter;
  bool                       requiresOldWorld = false;
  bool                       once             = true; // true for one-time / granted-latched batches; false for unlatched repeatable batches
  std::vector<TradeGrantDef> grants;
  std::string                bonusCondition; // "" | "hero_guild" | "secret_sign"
  std::vector<TradeGrantDef> bonusGrants;
  std::vector<TradeGrantDef> followingGrants;
  };

struct TradeDef final {
  std::string                id;       // canonical "ns:trade"
  std::string                traderId; // canonical NPC ID or NPC symbol
  std::string                functionName;
  std::vector<TradeBatchDef> batches;
  bool                       disabled = false;
  std::string                ownerMod;
  };

// --- data/trophies.json ---

struct TrophyGrantDef final {
  std::string itemId; // canonical item ID
  uint32_t    amount = 1;
  float       chance = 1.f; // 0.0 .. 1.0
  };

struct TrophyDef final {
  std::string                 id;     // canonical "ns:trophy"
  std::string                 target; // canonical NPC ID or "species:<id>"
  std::string                 talent; // hunting talent name or index
  int32_t                     chanceThreshold = -1;
  bool                        chanceExact     = false;
  std::vector<TrophyGrantDef> grants;
  bool                        disabled = false;
  std::string                 ownerMod;
  };

// --- data/placements.json ---

struct PlacementDef final {
  std::string                    id;           // canonical "ns:placement"
  std::string                    worldId;      // canonical world ID or world filename/stem
  std::string                    kind = "mob"; // "npc" | "item" | "mob" | "trigger"
  std::string                    archetypeId;  // canonical ID or scheme/vobName match key
  std::string                    vobName;      // optional explicit VOB name match
  std::string                    waypoint;
  std::optional<Vec3f>           pos;
  float                          yaw    = 0.f;
  bool                           locked = false;
  std::string                    keyItem;
  std::string                    pickLockCombo;
  std::vector<NpcInventoryEntry> loot;
  int32_t                        chapter = 0;
  std::string                    guildCondition;
  bool                           disabled = false;
  std::string                    ownerMod;
  };

// --- data/routines.json ---

struct RoutineRowDef final {
  int32_t     startHour   = 0;
  int32_t     startMinute = 0;
  int32_t     endHour     = 0;
  int32_t     endMinute   = 0;
  std::string stateId;
  std::string waypoint;
  };

struct RoutineDef final {
  std::string                id;    // canonical "ns:routine"
  std::string                npcId; // canonical NPC ID or routine symbol
  std::vector<RoutineRowDef> rows;
  bool                       disabled = false;
  std::string                ownerMod;
  };

// --- data/activities.json ---

struct ActivityDef final {
  std::string              id;                           // canonical "ns:activity"
  std::string              kind             = "mob";     // "mob" | "point"
  std::string              scheme;
  std::string              approach         = "nearest_waypoint"; // "nearest_waypoint" | "distance"
  int32_t                  approachDistance = 0;
  int32_t                  walkMode         = 0;
  int32_t                  busyBodyState    = 0;
  int32_t                  timerSeconds     = 0;
  std::vector<std::string> gestures;
  std::string              perceptionsHook;
  bool                     disabled         = false;
  std::string              ownerMod;
  };

// --- data/strings.json, data/ou.json, data/svm.json ---

struct StringEntryDef final {
  std::string                        id;                  // canonical "ns:key"
  std::string                        category = "general"; // "ui" | "ou" | "svm" | "general"
  std::string                        speaker;
  int32_t                            voice    = -1;
  std::string                        audio;               // original .WAV/.OGG cue (preserved on text patch)
  std::map<std::string, std::string> text;                // locale code ("default", "ru", "en", "de", "pl") -> UTF-8
  bool                               disabled = false;
  std::string                        ownerMod;
  };

// --- Data Stage Pass 2 patch provenance ---

struct PatchProvenanceRecord final {
  std::string domain;
  std::string targetId;
  std::string field;
  std::string op;
  std::string modId;
  std::string previousModId;
  uint64_t    order = 0;
  };

} // namespace modkit
