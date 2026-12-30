#pragma once

#include <Tempest/Vec>

#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>
#include <vector>

class StartupFloor;
class Npc;
class World;
class WorldObjects;

namespace modkit {

class ContentRegistry;

// Chapter variants of a named person share a single resident NPC.
Npc* regionalNpc(World& world, WorldObjects& objects, size_t instance, bool insert);

struct StartupPlacementOverride final {
  uint64_t                     entityRaw = 0;
  std::optional<Tempest::Vec3> pos;
  std::optional<float>         yaw;
  };

struct DeferredPositionSpawn final {
  size_t               sym         = 0;
  Tempest::Vec3        pos{};
  std::optional<float> yaw;
  bool                 initialDead = false;
  };

struct WorldStartupResult final {
  size_t                                spawnedNpcs   = 0;
  size_t                                spawnedItems  = 0;
  size_t                                killedNpcs    = 0;
  size_t                                appliedRooms  = 0;
  size_t                                appliedMobs   = 0;
  std::vector<StartupPlacementOverride> overrides;
  std::vector<DeferredPositionSpawn>    deferredSpawns;
  };

// Unified RPG-layer world startup runner for both standalone `--game` packages and `base_gothic`.
// Spawns WorldDef::spawns + placements.json (NPCs, items, conditional spawns), sets initial time,
// kills initialDeadNpcs, assigns room guilds, and configures mob routines.
class RpgWorldStartup final {
  public:
    using FlagReaderFn = std::function<int32_t(std::string_view)>;

    static WorldStartupResult run(World& world,
                                  const ContentRegistry& reg,
                                  std::string_view worldName,
                                  bool firstTime,
                                  StartupFloor* floor = nullptr,
                                  const FlagReaderFn& readFlag = {},
                                  int32_t currentChapter = 1,
                                  int32_t heroGuild = 0);

    static void enterAddon(World& world);
    static void restoreNeighbourRooms(World& world, const FlagReaderFn& readFlag);
    static void restoreNeighbourRoutines(World& world);
    static void applyOverrides(World& world, WorldStartupResult& result);
  };

} // namespace modkit
