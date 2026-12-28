#pragma once

#include "npcdefinitions.h"

#include <array>
#include <optional>
#include <variant>

namespace PlacementDefinitions {
using Value = NpcDefinitions::Value;
using Call = NpcDefinitions::Call;
struct GlobalWrite {
  std::string symbol;
  uint16_t index = 0;
  Value value;
  bool operator==(const GlobalWrite&) const = default;
  };
using Step = std::variant<Call,GlobalWrite>;
struct Definition {
  std::vector<Step> steps;
  bool operator==(const Definition&) const = default;
  };
struct LiteralInsert {
  uint32_t instance;
  uint32_t point;
  uint32_t external;
  };
struct KhorinisEarlyChapters {
  std::vector<LiteralInsert> chapter2;
  std::vector<std::vector<LiteralInsert>> chapter3;
  };
struct KhorinisLateChapters {
  std::vector<std::vector<LiteralInsert>> chapter4;
  std::vector<std::vector<LiteralInsert>> chapter5;
  };
struct OldWorldChapters {
  std::vector<std::vector<LiteralInsert>> chapter3;
  std::vector<std::vector<LiteralInsert>> chapter4;
  };
struct RoomAssignment {
  uint32_t label;
  std::optional<uint32_t> guild;
  };
struct RoomChoice {
  uint32_t expected, flag;
  RoomAssignment equal, otherwise;
  };
struct MobRoutine {
  int32_t hour, minute;
  uint32_t name;
  int32_t state;
  };
struct RoomInitializer {
  std::vector<MobRoutine> mobs;
  std::vector<std::variant<RoomAssignment,RoomChoice>> rooms;
  };
inline constexpr struct RoomInitializerShape {
  const char* name;
  size_t rooms, choices = 0, mobs = 0;
  } roomInitializerShapes[] = {
  {"INIT_SUB_ADDON_PART_BANDITSCAMP_01",6}, {"INIT_SUB_NEWWORLD_PART_MONASTERY_01",13}, {"INIT_SUB_OLDCAMP",25},
  {"INIT_SUB_NEWWORLD_PART_CITY_01",44,4,3}, {"INIT_SUB_NEWWORLD_PART_GREATPEASANT_01",13,2},
  };
struct FirstEntries {
  static constexpr size_t oldWorldCount = 18;
  static constexpr size_t addonWorldCount = 19;
  std::vector<uint32_t> oldWorld, addonWorld;
  };
inline constexpr struct IslandRoomSpawn {
  std::string_view name;
  int32_t limit = 9;
  size_t count = 1;
  } islandRoomSpawns[] = {
  {"EVT_KEYMASTER_01",1}, {"EVT_KEYMASTER_02",1}, {"EVT_KEYMASTER_03",1}, {"EVT_KEYMASTER_04",1},
  {"EVT_LEFT_UP_01_SPAWNNEW",3,3},
  {"EVT_LEFT_DOWN_01_SKEL_01"}, {"EVT_LEFT_DOWN_01_SKEL_02"}, {"EVT_LEFT_DOWN_01_SKEL_03"},
  {"EVT_LEFT_ROOM_02_SKEL_01"}, {"EVT_LEFT_ROOM_02_SKEL_02"}, {"EVT_LEFT_ROOM_02_SKEL_03"},
  {"EVT_LEFT_ROOM_02_SKEL_04"}, {"EVT_LEFT_ROOM_02_SKEL_05"},
  {"EVT_RIGHT_DOWN_01_SKEL_01"}, {"EVT_RIGHT_DOWN_01_SKEL_02"}, {"EVT_RIGHT_DOWN_01_SKEL_03"},
  {"EVT_RIGHT_DOWN_01_SKEL_04"}, {"EVT_RIGHT_ROOM_01_SKEL_01"}, {"EVT_RIGHT_ROOM_01_SKEL_02"},
  {"EVT_RIGHT_ROOM_02_SKEL_01"}, {"EVT_RIGHT_ROOM_02_SKEL_02"},
  {"EVT_RIGHT_UP_01_SKEL_01"}, {"EVT_RIGHT_UP_01_SKEL_02"},
  {"EVT_RIGHT_UP_02_SKEL_01"}, {"EVT_RIGHT_UP_02_SKEL_02"}, {"EVT_RIGHT_UP_02_SKEL_03"},
  };
inline constexpr std::string_view islandTraps[] = {
  "EVT_UNDEADDRAGON_TRAP_01_FUNC", "EVT_UNDEADDRAGON_TRAP_02_FUNC", "EVT_UNDEADDRAGON_TRAP_03_FUNC",
  };
inline constexpr std::string_view cryptTriggers[] = {"EVT_CRYPT_01","EVT_CRYPT_02","EVT_CRYPT_03","EVT_CRYPT_FINAL"};
using TriggerInsertGroups = std::vector<std::vector<LiteralInsert>>;
using TriggerInserts = std::map<std::string,TriggerInsertGroups,std::less<>>;
struct Library {
  std::map<std::string,Definition> placements;
  std::map<std::string,std::string> uncaptured;
  std::optional<KhorinisLateChapters> khorinisLateChapters;
  std::vector<LiteralInsert> addonChapter4;
  std::optional<std::vector<uint32_t>> startupFunctions;
  std::optional<OldWorldChapters> oldWorldChapters;
  std::vector<LiteralInsert> dragonIsland;
  std::map<std::string,RoomInitializer> roomInitializers;
  std::optional<FirstEntries> firstEntries;
  std::optional<KhorinisEarlyChapters> khorinisEarlyChapters;
  TriggerInserts triggerInserts;
  };
}
