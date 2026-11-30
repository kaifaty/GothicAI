#pragma once

#include "society/society.h"

#include <array>
#include <atomic>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class World;
class Serialize;
class Npc;

// Additional residents with their own identities, not a projection of native NPCs.
// Partitioned into independent regions so mass schedule shifts prepare in parallel,
// with bidirectional materialization/dematerialization around the player.
class ResidentDistrict final {
  public:
    ResidentDistrict(const World& owner, std::string source, const std::filesystem::path& config,
                     std::string_view checkpoint={}, const std::filesystem::path& sourceDir={});
    ResidentDistrict(const ResidentDistrict&) = delete;
    ~ResidentDistrict();

    void advance(Society::Time now);
    void save(Serialize& out, const World& owner);
    static std::unique_ptr<ResidentDistrict> load(Serialize& in, World& owner);

    // Explicit encounter pilot: pins one walking resident to one-way native ownership.
    void selectWalker(uint32_t id);
    // Automatic bidirectional pool: materializes nearby residents within 60 m and returns them beyond 75 m out of view.
    void setAutoBodyLimit(size_t maxBodies);
    size_t autoBodyLimit() const { return autoMaxBodies; }

    // Directs resident `id` to travel across region borders to `targetRegion` (and optional `targetPoint`).
    // Returns false if target region/point is unknown or unreachable in the border link graph.
    bool startTravel(const World& owner, uint32_t id, std::string_view targetRegion, std::string_view targetPoint = {});

    void tick(World& owner);
    Npc* body(uint32_t id) const;
    void forget(const Npc& npc);

    struct Resident {
      std::string key;
      std::string_view region, state, from, to, edgeFrom, edgeTo;
      Society::Time began, ends, depart, arrive;
      uint32_t routinePlace;
      bool waiting, inTransit;
      std::array<float,3> position, feet;
      };
    Resident resident(const World& owner, uint32_t id);

    struct Interest {
      uint32_t nearest = Society::NoNpc;
      size_t residents = 0, testedGroups = 0;
      };
    Interest nearby(const World& owner, const std::array<float,3>& center, float radius);

    size_t size() const { return totalResidents; }
    size_t clocks() const { return totalClocks; }
    size_t regionCount() const { return regions.size(); }
    size_t activeBodies() const { return bodies.size(); }
    size_t materializedCount() const { return totalMaterialized; }
    size_t dematerializedCount() const { return totalDematerialized; }
    size_t migrationCount() const { return totalMigrations; }
    size_t inTransitCount() const { return inTransit.size(); }
    double clockRate() const { return rate; }

    struct Publication {
      Society::Time at = 0;
      uint64_t elapsedNs = 0, events = 0;
      uint64_t prepareNs = 0, batchNs = 0, waitNs = 0;
      uint64_t maxAdvanceNs = 0, totalWaitNs = 0, missedDeadlines = 0;
      bool prepared = false, ready = false;
      };
    const Publication& lastPublication() const { return last; }

    struct MemoryStats {
      size_t regions = 0;
      size_t templates = 0;
      size_t residents = 0;
      size_t clocks = 0;
      size_t liveTimelines = 0;
      size_t stateBytes = 0;
      size_t queueBytes = 0;
      size_t indexBytes = 0;
      size_t batchBytes = 0;
      size_t compressedSourceBytes = 0;
      };
    MemoryStats memoryStats() const;

  private:
    struct WorldTemplate;
    struct Timeline;
    struct Region;
    struct BgWave;
    class  PrepPool;

    struct ActiveBody {
      uint32_t residentId = Society::NoNpc;
      Npc*     npc = nullptr;
      uint64_t spawnedAtTick = 0;
      bool     pinned = false;
      };

    struct ResidentOverride {
      int32_t hp = -1;
      bool    dead = false;
      };

    struct LoadedRegionSpec {
      size_t templateIndex = 0;
      std::string name;
      std::string prefix;
      uint64_t seed = 0;
      std::string checkpoint;
      };

    struct BorderLink {
      uint32_t      fromRegion = 0;
      uint32_t      fromPoint  = Society::NoPoint;
      uint32_t      toRegion   = 0;
      uint32_t      toPoint    = Society::NoPoint;
      Society::Time transitSec = 0;
      };

    struct MigratedLoc {
      uint32_t region    = 0;
      uint32_t slot      = Society::NoNpc;
      bool     inTransit = false;
      };

    struct CurrentLoc {
      Region*  region      = nullptr;
      uint32_t regionIndex = 0;
      uint32_t slot        = Society::NoNpc; // clock/slot index inside region->front->sim
      bool     guest       = false;
      bool     inTransit   = false;
      };

    struct JourneyPlan {
      uint32_t              targetRegion = 0;
      uint32_t              targetPoint  = Society::NoPoint;
      std::vector<uint32_t> linkPath;
      uint32_t              nextHop      = 0;
      };

    struct TransitEntry {
      Society::Time     arriveAt   = 0;
      uint32_t          residentId = Society::NoNpc;
      uint32_t          linkIndex  = 0;
      Society::Traveler traveler;
      };

    ResidentDistrict(const World& owner,
                     std::vector<std::shared_ptr<const WorldTemplate>> templates,
                     std::vector<LoadedRegionSpec> specs,
                     bool decisionsEnabled);

    void initRegions(std::vector<LoadedRegionSpec> specs, bool decisionsEnabled);
    void scheduleRegion(Region& r, std::unique_ptr<Timeline> spare, Society::Time now);
    void recomputeNextWake();
    void pollBgWave();
    void syncBgWave() const;
    void flushBorders(Society::Time now);
    bool regionHasBody(const Region& r) const;
    std::pair<Region*, uint32_t> homeLocate(uint32_t globalId) const;
    CurrentLoc currentLocate(uint32_t globalId) const;
    std::string residentKey(uint32_t globalId) const;
    std::string_view residentInstanceId(uint32_t globalId) const;
    std::vector<uint32_t> shortestLinkPath(uint32_t fromRegion, uint32_t toRegion) const;
    void registerBody(uint32_t globalId, Npc* npc, uint64_t tickMs, bool pinned);
    bool materializeResident(World& owner, uint32_t globalId, bool pinned);
    void dematerializeResident(World& owner, uint32_t globalId);
    bool isDeadResident(uint32_t globalId) const;
    float support(const World& owner, const Society::World& data, const Society::Paths::Sample& sample, uint32_t guild) const;

    std::vector<std::shared_ptr<const WorldTemplate>> templates;
    std::vector<std::unique_ptr<Region>>              regions;
    std::unordered_map<std::string,uint32_t>          regionByName;
    std::vector<BorderLink>                           links;
    std::unique_ptr<PrepPool>                         pool;
    std::unique_ptr<BgWave>                           bgWave;
    std::atomic_bool                                  stopping = false;
    size_t                                            totalResidents = 0;
    size_t                                            totalClocks = 0;
    double                                            rate = 0;
    bool                                              decisions = false;
    Society::Time                                     nextWake = 0;
    Society::Time                                     lastAdvanceNow = 0;
    Publication                                       last;

    size_t                                            autoMaxBodies = 0;
    size_t                                            totalMaterialized = 0;
    size_t                                            totalDematerialized = 0;
    size_t                                            totalMigrations = 0;
    uint32_t                                          selected = Society::NoNpc;
    bool                                              selectedTransferred = false;
    std::unordered_map<uint32_t,ActiveBody>           bodies;
    std::unordered_map<const Npc*,uint32_t>           bodyByNpc;
    std::unordered_map<uint32_t,ResidentOverride>     overrides;
    std::unordered_map<uint32_t,MigratedLoc>          migrated;
    std::unordered_map<uint32_t,JourneyPlan>          activeJourneys;
    std::vector<TransitEntry>                         inTransit;
  };
