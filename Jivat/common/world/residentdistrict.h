#pragma once

#include "society/society.h"
#include "utils/deadlineheap.h"
#include "world/itemcorrection.h"
#include "world/nearregions.h"
#include "world/statuseffects.h"

#include <array>
#include <atomic>
#include <filesystem>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

class World;
class Serialize;
class Npc;

// Additional residents with their own identities, not a projection of native NPCs.
// Partitioned into independent regions so mass schedule shifts prepare in parallel,
// with bidirectional materialization/dematerialization around the player and
// autonomous O(log M) inter-region migration.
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

    // Configures autonomous migration streams across all linked regions (replaces existing streams).
    void configureMigration(const World& owner, double ratePerHour, uint32_t dwellMin,
                            uint32_t dwellMax = 0, std::string_view prefix = {});

    // How the start of a fight between two residents without bodies ended.
    enum class FightStart : uint8_t { Started, Unknown, Dead, Down, InFight, HasBody, OnTheWay, Asleep, Apart, NoProfile, OldTime };
    static std::string_view name(FightStart start);
    // Starts a fight of two residents where they are. They must have met: awake, on their feet, standing in one region
    // within MeetDistance of each other. Each fights with its own health and weapon.
    FightStart startEncounter(World& owner, uint32_t idA, uint32_t idB, bool lethal = false);
    // A fight ordered by hand, for the bench: residents who are apart are put next to each other, one without a
    // profile gets a typical one.
    FightStart startTrainingEncounter(World& owner, uint32_t idA, uint32_t idB, bool lethal = false);
    // Gives (delta>0) or takes (delta<0, as many as there are) items: the same with a body and without one.
    bool modifyInventory(World& owner, uint32_t id, std::string_view itemSym, int32_t delta);
    // What a resident without a body will find changed in its first items.
    ItemCorrection itemCorrection(uint32_t id, std::string_view itemSym) const;
    // Checks whether resident `id` is currently engaged in an active off-screen combat encounter.
    bool inCombat(uint32_t id) const;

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
      int32_t hp = -1;
      bool inCombat = false;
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
    size_t autoDepartureCount() const { return totalAutoDepartures; }
    size_t autoReturnCount() const { return totalAutoReturns; }
    size_t migrationStreamCount() const { return streams.size(); }
    size_t inTransitCount() const { return inTransitById.size(); }
    size_t reservationsBoundCount() const { return totalReservationsBound; }
    size_t overrideCount() const { return overrides.size(); }
    size_t activeEncounterCount() const;
    size_t resolvedEncounterCount() const;
    size_t combatEventCount() const;
    size_t liveToFarCombatCount() const;
    size_t farToLiveCombatCount() const;
    uint64_t lastCombatNs() const;
    uint64_t maxCombatNs() const;
    double clockRate() const { return rate; }

    struct Publication {
      Society::Time at = 0;
      uint64_t elapsedNs = 0, events = 0;
      uint64_t prepareNs = 0, batchNs = 0, waitNs = 0;
      uint64_t maxAdvanceNs = 0, totalWaitNs = 0, missedDeadlines = 0;
      uint64_t borderNs = 0, maxBorderNs = 0, totalBorderNs = 0;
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
    friend struct DistrictTravelContract;
    friend struct ResidentItemsContract;
    friend struct ResidentFightContract;

    struct WorldTemplate;
    struct Timeline;
    struct Region;
    struct BgWave;
    struct TickScratch;
    struct CombatState;
    struct LinkPathCache;
    class  PrepPool;

    struct ActiveBody {
      uint32_t residentId = Society::NoNpc;
      Npc*     npc = nullptr;
      uint64_t spawnedAtTick = 0;
      bool     pinned = false;
      std::vector<std::pair<std::string,uint32_t>> baseItems;
      uint64_t handoffPass = 0; // the last tryHandoffDistantFights that has paired it
      };

    struct ResidentOverride {
      int32_t  hp = -1;
      bool     dead = false;
      std::vector<std::pair<std::string,ItemCorrection>> inventoryDelta;
      uint64_t statusSavedAtMs = 0;
      std::vector<StatusEffectSystem::SavedInstance> statuses;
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

    using DueHeap = IndexedDeadlineHeap<Society::Time,uint32_t,uint32_t>;

    struct JourneyPlan {
      uint32_t              targetRegion    = 0;
      uint32_t              targetPoint     = Society::NoPoint;
      std::vector<uint32_t> linkPath;
      uint32_t              nextHop         = 0;
      Society::Time         returnDwellSec  = 0;
      uint32_t              streamIndex     = Society::NoNpc;
      Society::Time         borderDueAt     = std::numeric_limits<Society::Time>::max();
      uint32_t              borderDueHandle = DueHeap::InvalidHandle;
      };

    struct TransitEntry {
      Society::Time     arriveAt         = 0;
      uint32_t          residentId       = Society::NoNpc;
      uint32_t          linkIndex        = 0;
      Society::Traveler traveler;
      uint32_t          transitDueHandle = DueHeap::InvalidHandle;
      };

    struct MigrationStream {
      uint32_t      fromRegion         = 0;
      uint32_t      targetRegion       = Society::NoNpc; // NoNpc = deterministic outgoing neighbor
      uint32_t      targetPoint        = Society::NoPoint;
      std::string   prefix;
      Society::Time intervalSec        = 60;
      Society::Time dwellMinSec        = 0;
      Society::Time dwellMaxSec        = 0;
      uint8_t       minHour            = 0;
      uint8_t       maxHour            = 24;
      uint32_t      maxAway            = 0;
      uint32_t      awayCount          = 0;
      Society::Time nextAt             = std::numeric_limits<Society::Time>::max();
      uint64_t      rngState           = 0;
      uint32_t      migrationDueHandle = DueHeap::InvalidHandle;
      };

    struct ReturnEntry {
      Society::Time returnAt        = 0;
      uint32_t      streamIndex     = Society::NoNpc;
      uint32_t      returnDueHandle = DueHeap::InvalidHandle;
      };

    struct RawMigrationRule {
      std::string from;
      std::string to;
      std::string toPoint;
      std::string prefix;
      double      ratePerHour = 0.0;
      uint32_t    dwellMin    = 0;
      uint32_t    dwellMax    = 0;
      uint8_t     minHour     = 0;
      uint8_t     maxHour     = 24;
      double      maxAwayPct  = 0.05;
      };

    ResidentDistrict(std::vector<std::shared_ptr<const WorldTemplate>> templates,
                     std::vector<LoadedRegionSpec> specs,
                     bool decisionsEnabled);

    void initRegions(std::vector<LoadedRegionSpec> specs, bool decisionsEnabled);
    void scheduleRegion(Region& r, std::shared_ptr<Timeline> spare, Society::Time now);
    void discardRegionPrepared(Region& r);
    void reapRetiredPreps();
    void pollBgWave();
    void syncBgWave() const;
    void waitRegionFront(Region& r) const;
    void catchUp(uint32_t id, Society::Time now);
    void waitAllPrepCopies() const;
    void syncRegionEventHeap(Region& r) const;
    void syncRegionHeaps(Region& r);
    void recomputeNextWake() const;
    void rebuildLinkIndex();
    void invalidateLinkPathCache() const noexcept;
    void rebuildBorderIndices();
    void updateBorderDue(uint32_t residentId, Society::Time dueAt);
    void cancelJourney(uint32_t residentId);
    void initMigrationStreams(const std::vector<RawMigrationRule>& rules, Society::Time now);
    bool startTravelInternal(uint32_t id, uint32_t targetRegIdx, uint32_t targetPt, Society::Time nowSec,
                             Society::Time dwellSec, uint32_t streamIdx, bool flushNow);
    void tickMigrations(Society::Time now, bool depart);
    void resyncMigrationStreams(Society::Time now);
    void flushBorders(Society::Time now, bool depart = true);
    void replayTravel(Society::Time from, Society::Time now);
    bool hasDueBorderWork(Society::Time now) const;
    void collectBorderDueRegions(Society::Time now, std::vector<uint8_t>& outFlags) const;
    bool regionHasBody(const Region& r) const;
    std::pair<Region*, uint32_t> homeLocate(uint32_t globalId) const;
    CurrentLoc currentLocate(uint32_t globalId) const;
    std::string residentKey(uint32_t globalId) const;
    std::string_view residentInstanceId(uint32_t globalId) const;
    // Returns a view into the cached directed-pair path (valid until the next shortestLinkPathView / invalidation).
    std::span<const uint32_t> shortestLinkPathView(uint32_t fromRegion, uint32_t toRegion) const;
    std::vector<uint32_t> shortestLinkPath(uint32_t fromRegion, uint32_t toRegion) const;
    void registerBody(uint32_t globalId, Npc* npc, uint64_t tickMs, bool pinned,
                      std::vector<std::pair<std::string,uint32_t>> baseItems = {});
    bool materializeResident(World& owner, uint32_t globalId, bool pinned);
    bool materializeResidentCore(World& owner, uint32_t globalId, bool pinned, bool ignoreRadius,
                                 const std::array<float,2>* overrideXZ = nullptr);
    void dematerializeResident(World& owner, uint32_t globalId);
    bool isDeadResident(uint32_t globalId) const;
    int32_t residentOverrideHp(uint32_t globalId) const;
    float support(const World& owner, const WorldTemplate& tpl, const Society::Paths::Sample& sample, uint32_t guild) const;

    // Bridge helpers (residentdistrict_combat.cpp): inventory, place reservations, off-screen combat, v8 save/load.
    void initCombat(int64_t nowMs);
    FightStart fightObstacle(const World& owner, uint32_t id) const;
    FightStart beginEncounter(World& owner, uint32_t idA, uint32_t idB, bool lethal, bool training);
    std::array<float,3> residentPosition(uint32_t id, int64_t nowMs) const;
    size_t instanceSymbol(const World& owner, uint32_t id) const;
    std::unique_ptr<Npc> makeFighter(World& owner, uint32_t id, const std::array<float,3>& pos) const;
    void applyOverrideBody(World& owner, uint32_t globalId, Npc& npc) const;
    void tickCombat(int64_t nowMs);
    std::optional<Society::Time> nextCombatWakeSec() const;
    void applyMaterializedOverrides(World& owner, uint32_t globalId, Npc& npc,
                                    std::vector<std::pair<std::string,uint32_t>>& outBaseItems);
    void bindPlaceReservation(World& owner, const Society::Sim& sim, const Society::World& data,
                              uint32_t slot, Npc& npc, bool moving);
    void releasePlaceReservation(Npc& npc);
    void recordDematerializedOverride(const World& owner, uint32_t globalId, const ActiveBody& body, Npc& npc);
    bool handoffEncounterToLive(World& owner, uint32_t encId, uint32_t triggerId, bool pinned);
    void tryHandoffDistantFights(World& owner, std::vector<uint32_t>& outDematerialize);
    void saveBodiesAndOverrides(Serialize& out) const;
    void loadBodiesAndOverrides(Serialize& in, World& owner, bool itemsAtLeast);
    void saveCombatState(Serialize& out, int64_t nowMs) const;
    void loadCombatState(Serialize& in);
    // Links, journeys, travelers, returns and migration streams of the checkpoint (residentdistrict_travel.cpp).
    void saveTravel(Serialize& out, bool socialTransit) const;
    void loadTravel(Serialize& in, bool socialTransit);

    std::vector<std::shared_ptr<const WorldTemplate>> templates;
    std::vector<std::unique_ptr<Region>>              regions;
    std::unordered_map<std::string,uint32_t>          regionByName;
    std::vector<BorderLink>                           links;
    std::vector<std::vector<uint32_t>>                linksFrom;
    mutable std::unique_ptr<LinkPathCache>            linkPathCache;
    std::unique_ptr<PrepPool>                         pool;
    std::unique_ptr<BgWave>                           bgWave;
    std::unique_ptr<CombatState>                      combat;
    std::atomic_bool                                  stopping = false;
    size_t                                            totalResidents = 0;
    size_t                                            totalClocks = 0;
    double                                            rate = 0;
    bool                                              decisions = false;
    mutable Society::Time                             nextWake = 0;
    Society::Time                                     lastAdvanceNow = 0;
    Society::Time                                     lastTickNow = 0; // of advance(), with something to do or not
    Publication                                       last;

    size_t                                            autoMaxBodies = 0;
    size_t                                            totalMaterialized = 0;
    size_t                                            totalDematerialized = 0;
    size_t                                            totalMigrations = 0;
    size_t                                            totalAutoDepartures = 0;
    size_t                                            totalAutoReturns = 0;
    size_t                                            totalReservationsBound = 0;
    uint32_t                                          selected = Society::NoNpc;
    bool                                              selectedTransferred = false;
    std::unordered_map<uint32_t,ActiveBody>           bodies;
    std::unordered_map<const Npc*,uint32_t>           bodyByNpc;
    std::unordered_map<uint32_t,ResidentOverride>     overrides;
    std::unordered_map<uint32_t,MigratedLoc>          migrated;
    std::unordered_map<uint32_t,JourneyPlan>          activeJourneys;
    DueHeap                                           borderDue;
    std::unordered_map<uint32_t,TransitEntry>         inTransitById;
    DueHeap                                           transitDue;
    std::unordered_map<uint32_t,ReturnEntry>          pendingReturns;
    DueHeap                                           returnDue;
    std::vector<MigrationStream>                      streams;
    DueHeap                                           migrationDue;
    mutable DueHeap                                   regionEventHeap;
    DueHeap                                           regionPublishHeap;
    mutable DueHeap                                   regionTriggerHeap;
    std::vector<uint32_t>                             dueRegionScratch;
    std::vector<uint8_t>                              dueRegionMarks;
    std::vector<Region*>                              bgBatchScratch;
    std::vector<Region*>                              activeBodyRegionsScratch;
    NearRegions                                       nearRegions;
    std::unique_ptr<TickScratch>                      scratch;
    uint64_t                                          handoffPass = 0;
    size_t                                            materializeScanCursor = 0;
    int32_t                                           lastMatLoX = std::numeric_limits<int32_t>::max();
    int32_t                                           lastMatHiX = std::numeric_limits<int32_t>::min();
    int32_t                                           lastMatLoZ = std::numeric_limits<int32_t>::max();
    int32_t                                           lastMatHiZ = std::numeric_limits<int32_t>::min();
    bool                                              lastAdvancePublished = false;
  };
