#pragma once

#include <array>
#include <atomic>
#include <vector>
#include <memory>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <unordered_map>
#include <unordered_set>

#include "asset/worldtypes.h"

#include "bullet.h"
#include "spaceindex.h"
#include "physics/dynamicworld.h"
#include "physics/npcwalkcursor.h"
#include "game/gametime.h"
#include "game/perceptionmsg.h"
#include "game/rpgvocabulary.h"
#include "modkit/entityid.h"
#include "objects/vob.h"
#include "npcsimtier.h"
#include "npcsimtick.h"
#include "animationlod.h"
#include "mobreservations.h"
#include "npcspatialtable.h"
#include "simeventbus.h"
#include "simscheduler.h"
#include "statuseffects.h"
#include "utils/deadlineheap.h"

class Npc;
class Item;
class Vob;
class StaticObj;
class Interactive;
class World;
class Serialize;
class TriggerEvent;
class AbstractTrigger;
class MoveTrigger;
class CsCamera;
class CollisionZone;
struct PhysicsNoise;

class WorldObjects final {
  public:
    size_t probeVobBytes() const;

    WorldObjects(World &owner);
    ~WorldObjects();

    enum SearchFlg : uint8_t {
      NoFlg         = 0,
      NoDeath       = 1,
      NoUnconscious = 2,
      NoAngle       = 4,
      NoRay         = 8,
      FcOverride    = 16,
      };

    struct SearchOpt final {
      SearchOpt()=default;
      SearchOpt(float rangeMin, float rangeMax, float azi, TargetCollect collectAlgo=TARGET_COLLECT_CASTER, TargetType collectType=TARGET_TYPE_ALL, SearchFlg flags=NoFlg);
      float         rangeMin    = 0;
      float         rangeMax    = 0;
      float         azi         = 0;
      TargetCollect collectAlgo = TARGET_COLLECT_CASTER;
      TargetType    collectType = TARGET_TYPE_ALL;
      SearchFlg     flags       = NoFlg;
      };

    void           load(Serialize& fout);
    void           save(Serialize& fout);
    void           tick(uint64_t dt, uint64_t dtPlayer);
    // Updates NPC simulation tiers (npcsimtier.h); tick() calls it
    // first, loading calls it once the hero, camera and residency are ready.
    void           updateSimTiers();
    const NpcSimTiers::Stats& simTierStats() const { return simTiers; }
    void noteGraphFpLoadResolution() { ++simTiers.fpLoadResolutions; }
    void noteNpcGraphFallback(bool ground) {
      if(ground) ++simTiers.graphFallbackGround; else ++simTiers.graphFallbackSegment;
      }
    void           prepareRagdolls();
    void           syncRagdolls();

    struct PlacedItem {
      uint32_t zenId = uint32_t(-1);
      size_t instance = size_t(-1);
      std::string visual;
      Tempest::Matrix4x4 origin;
      Item* item = nullptr;
      DynamicWorld::PlacedItemCensusEntry validation;
      };
    void           finalizePlacedItems();
    // Creates the temporary census bodies only when the live census runs
    // (cache miss, disabled cache or check mode); reports that in `bodies`.
    std::vector<DynamicWorld::PlacedItemCensusEntry> placedCensusVerdicts(
        const std::vector<DynamicWorld::PlacedItemCandidate>& candidates, bool& bodies);
    const std::vector<PlacedItem>& placedItemCensus() const { return placedItems; }
    double         placedItemValidationMilliseconds() const { return placedValidationMs; }
    struct PlacedCensusLoad {
      std::string status = "off"; // off, cache, or the miss reason (absent, version, inputs, corrupt)
      size_t items = 0;
      bool checked = false;
      double keyMs = 0, readMs = 0, censusMs = 0, writeMs = 0, checkMs = 0;
      };
    const PlacedCensusLoad& placedCensusLoad() const { return placedCensus; }
    // Body-level equivalence of the census cache paths: every native body,
    // the owners of movable vob bodies, and every world Item with a body
    // (index, instance, ZEN-ID, body ID, sleep, matrix).
    struct PhysicsDigest {
      DynamicWorld::BodyDigest native;
      size_t itemBodies = 0;
      std::string items;
      };
    PhysicsDigest  physicsDigest() const;
    size_t         placedItemsCreatedThisFrame() const { return placedCreatedThisFrame; }

    Npc*           addNpc(size_t itemInstance, std::string_view     at);
    Npc*           addNpc(size_t itemInstance, const Tempest::Vec3& at);
    Npc*           insertPlayer(std::unique_ptr<Npc>&& npc, std::string_view at);
    auto           takeNpc(const Npc* npc) -> std::unique_ptr<Npc>;
    void           removeNpc(Npc& npc);

    void           updateAnimation(uint64_t dt);
    // The animation pass and the shadow loop after it pass this NPC over (frozen world, OPENGOTHIC_ANIM_SKIP_FAR).
    static bool    animationPassSkips(const Npc& npc, const Npc* player, bool skipFar, bool frozen);
    // Animation LOD: deferred NPCs the camera now sees get their pose (after the
    // camera tick, before drawing); before a save every deferred NPC does.
    void           catchUpAnimation();
    void           syncDeferredAnimation();

    bool           isTargeted(Npc& npc);
    Npc*           findHero();
    Npc*           findNpcByInstance(size_t instance, size_t n = 0);
    Item*          findItemByInstance(size_t instance, size_t n = 0);
    void           detectNpcNear(const std::function<void(Npc&)>& f);
    const std::vector<Npc*>& npcNearList() const { return npcNear; }
    void           onPlacedItemPhysicsEnabled(Item& item);
    void           onPlacedItemPhysicsDisabled(Item& item);
    void           onItemPhysicsDisabled(Item& item);
    void           invalidatePlacedItemCells() { placedItemCellsDirty = true; }
    void           detectNpc (const float x, const float y, const float z, const float r, const std::function<void(Npc&)>&  f);
    void           detectItem(const float x, const float y, const float z, const float r, const std::function<void(Item&)>& f);
    uint64_t       itemsVersion() const { return items.version(); }
    void           enableCharacterItems(const Tempest::Vec3& center, float r, bool skipPlaced);

    uint32_t       npcId(const Npc *ptr) const;
    Npc*           findNpcByEntityId(modkit::EntityId id) const;
    Interactive*   findInteractiveByEntityId(modkit::EntityId id) const;
    Item*          findItemByEntityId(modkit::EntityId id) const;
    size_t         npcCount()    const { return npcArr.size(); }
    // Active and retired (npcInvalid) NPCs: both are kept in a save.
    template<class F>
    void           forEachStoredNpc(F&& f) { for(auto& i:npcArr) f(*i); for(auto& i:npcInvalid) f(*i); }
    const Npc&     npc(size_t i) const { return *npcArr[i];    }
    Npc&           npc(size_t i)       { return *npcArr[i];    }

    size_t         itmCount()    const { return itemArr.size(); }
    Item&          itm(size_t i)       { return *itemArr[i];    }
    uint32_t       itmId(const void* ptr) const;

    size_t         mobsiCount()    const { return interactiveObj.size();        }
    Interactive&   mobsi(size_t i)       { return **(interactiveObj.begin()+i); }
    uint32_t       mobsiId(const void* ptr) const;

    void           setCurrentCs(CsCamera* cs);
    CsCamera*      currentCs() const;

    void           addTrigger(AbstractTrigger* trigger);
    void           detectMover(const std::function<void(MoveTrigger&)>& f);
    void           enableDefTrigger(AbstractTrigger& trigger);
    void           triggerEvent(const TriggerEvent& e);
    bool           triggerOnStart(bool firstTime);
    void           execDelayedEvents();
    bool           execTriggerEvent(const TriggerEvent& e);
    void           enableTicks (AbstractTrigger& t);
    void           disableTicks(AbstractTrigger& t);
    void           enableCollizionZone (CollisionZone& z);
    void           disableCollizionZone(CollisionZone& z);

    void           runEffect(Effect&& e);
    void           stopEffect(const VisualFx& vfx);

    Item*          addItem   (size_t itemInstance, std::string_view at);
    Item*          addItem   (const asset::VItem &vob);
    Item*          addItem   (size_t itemInstance, const Tempest::Vec3& pos);
    Item*          addItem   (size_t itemInstance, const Tempest::Vec3& pos, const Tempest::Vec3& dir);
    Item*          addItemDyn(size_t itemInstance, const Tempest::Matrix4x4& pos, size_t owner);
    auto           takeItem(Item& it) -> std::unique_ptr<Item>;
    void           removeItem(Item& it);
    size_t         hasItems(std::string_view tag, size_t itemCls);
    void           onItemRemoved(const Item& itm);

    Bullet&        shootBullet(const Item &itmId, const Tempest::Vec3& pos, const Tempest::Vec3& dir, float tgRange, float speed);
    bool           hasActiveProjectileFrom(const Npc& npc) const;

    void           addInteractive(Interactive*         obj);
    void           addStatic     (StaticObj*           obj);
    void           addRoot       (const std::shared_ptr<asset::VirtualObject>& vob, bool startup);
    void           invalidateVobIndex();
    std::vector<Vob::AttachmentSnapshot> vobAttachmentSnapshot(uint32_t zenId) const;

    Interactive*   validateInteractive(Interactive *def);
    Npc*           validateNpc        (Npc         *def);
    Item*          validateItem       (Item        *def);

    bool           testFocusNpc       (const Npc &pl, Npc *def, const SearchOpt& opt);

    Interactive*   findInteractive(const Npc& pl, Interactive *def, const SearchOpt& opt);
    Npc*           findNpcNear    (const Npc& pl, Npc* def, const SearchOpt& opt);
    Item*          findItem       (const Npc& pl, Item* def, const SearchOpt& opt);

    void           marchInteractives(DbgPainter& p) const;
    void           marchCsCameras   (DbgPainter& p) const;
    void           drawVobBoxNpcNear(DbgPainter& p) const;
    void           drawMeleeShadow  (DbgPainter& p) const;

    Interactive*   availableMob(const Npc& pl, std::string_view name);
    MobReservations& mobReservations() { return reservations; }
    void           setMobRoutine(gtime time, std::string_view scheme, int32_t state);

    void           sendPassivePerc  (Npc& self, Npc& other, Npc* victim, Item* itm, int32_t perc, std::shared_ptr<HeroDeed> deed = {});
    void           sendImmediatePerc(Npc& self, Npc& other, Npc& victim, Item* itm, int32_t perc);

    void           emitPhysicsNoise(const PhysicsNoise& noise);

    void           resetPositionToTA();
    WorldScheduler&           scheduler()       { return simScheduler; }
    const WorldScheduler&     scheduler() const { return simScheduler; }
    SimEventBus&              events()          { return eventBus; }
    const SimEventBus&        events()    const { return eventBus; }
    StatusEffectSystem&       statuses()        { return statusEffects; }
    const StatusEffectSystem& statuses()  const { return statusEffects; }
    void                      syncModBindings();
    void                      syncModBindingsIfNeeded();

  private:
    friend class World;
    friend class SocietyProjection;
    void tickFarFights(bool frozen);
    void updateFarFightInterest();
    void stopFarFight(Npc& npc, std::vector<Npc*>* woken = nullptr);
    void saveFarFights(Serialize& out);
    void loadFarFights(Serialize& in);
    bool farFightOutside(const Npc& npc) const;
    bool canTargetFar(const Npc& target) const;
    bool canFightFar(Npc& npc, Npc& other) const;
    bool tryFarFight(Npc& npc);
    void holdFarFighter(Npc& npc, Npc& target, uint64_t due);
    void strikeFar(Npc& npc, uint64_t due);
    IndexedDeadlineHeap<uint64_t,Npc*,uint64_t> farStrikes;
    uint64_t                                    farStrikeSeq = 1;
    std::optional<AnimationLod::View> farFightView;
    Tempest::Vec3 farFightHero;
    struct FarIdleState;
    struct FarIdleDeleter { void operator()(FarIdleState*) const; };
    std::unique_ptr<FarIdleState, FarIdleDeleter> farIdle;
    void destroyFarIdle();
    bool farIdleEnabled() const;
    const AnimationLod::View* farIdleInterestView() const;
    uint64_t farIdleViewGeneration() const;
    void prepareFarIdle(uint64_t dt);
    void updateFarIdleInterest();
    bool tryFarIdle(Npc& npc, bool enabledChecked = false);
    void sleepFarIdle(Npc& npc, std::optional<gtime> monsterWindowEnd = {}, uint64_t nativeThresholdMs = 0);
    void wakeFarIdle(Npc& npc);
    void wakeAllFarIdle();
    void scheduleFarIdle(uint32_t seq, uint64_t now);
    void resumeFarIdlePose(Npc& npc, uint64_t poseClock);
    void invalidateNpcOrder();
    void refreshSocietyDispatch();
    void noteNpcCellChange(Npc& npc);
    void noteNpcRagdoll(Npc& npc, bool active);
    void noteNpcMeleeWindow(Npc& npc, bool active);
    void noteNpcInstanceChange(Npc& npc);
    void noteNpcCombat(Npc& npc);
    void noteInteractiveWake(Interactive& obj);
    void noteInteractiveTickActive(Interactive& obj);
    void refreshNpcCells();
    void updateNpcCell(Npc& npc);
    const std::vector<Npc*>& collectLatePoses(const AnimationLod::View& view, bool persistent);
    bool bodyNeedsSimulation(const Npc& npc, const AnimationLod::View& view, bool resting) const;

    static constexpr float NpcNearPolicyRadius = 3000.f;
    using NpcCellKey = std::pair<int32_t,int32_t>;
    struct NpcCell {
      std::vector<Npc*> actors;
      Tempest::Vec3 lo{}, hi{};
      size_t        deferred = 0;
      size_t        deferredListIdx = size_t(-1);
      uint64_t      viewRevision = 0;
      bool          dirtyBounds = true;
      bool          couldSee = false;
      std::optional<std::array<NpcSimTier,2>> tiers;
      };
    std::map<NpcCellKey,NpcCell> npcCells;
    std::vector<NpcCell*> deferredNpcCells;
    std::unordered_set<Npc*> societyPoseDebts;
    std::mutex npcCellChangeLock;
    std::vector<Npc*> npcCellChanges, latePoses, cachedLatePoses;
    bool latePosesDirty = true;
    bool cachedLatePosesPersistent = false;
    bool inAnimPass = false;
    std::atomic<bool> anyPassCellChanges{false};
    std::optional<AnimationLod::View> latePoseView;
    std::optional<AnimationLod::View> lastAnimPassView;
    std::optional<AnimationLod::View> bodyCheckView;
    const Npc* bodyCheckHero = nullptr;
    Tempest::Vec3 bodyCheckHeroPos = {};
    bool bodyCheckDirty = true;
    uint64_t npcCellChangeSeq = 0;
    uint64_t lastAnimPassCellSeq = 0;
    uint64_t latePoseViewRevision = 0;
    bool npcCellsDirty = true, npcSortDirty = true;
    bool npcTiersRebuild = true, npcPoliciesRebuild = true;
    bool npcTierFixture = false, npcPolicyFixture = false;
    const ChunkResidency* npcTierResidency = nullptr;
    const Npc* npcTierHero = nullptr;
    const Npc* npcPolicyHero = nullptr;
    std::optional<std::pair<ChunkId,ChunkId>> npcTierFocus;
    std::optional<Tempest::Vec3> npcPolicyPosition;
    std::vector<Npc*> npcTierChanges, npcPolicyChanges;
    std::unordered_set<Npc*> npcNearMembers, npcCombat, npcBodyCandidates;
    std::vector<Npc*> npcSpatialOrder, npcBodyCandidatesOrder, animLodPinned;
    bool npcBodyCandidatesDirty = true;
    static bool npcSimulationFixtureActive();
    static bool isFrozenWorld();
    void noteNpcTierChange(Npc& npc);
    void noteNpcPolicyChange(Npc& npc);
    void clearNpcTierChanges();
    void clearNpcPolicyChanges();
    void syncDeferredCell(NpcCell& cell);
    void orderNpcCandidates(const std::unordered_set<Npc*>& candidates);
    void orderNpcCandidates(const std::vector<Npc*>& candidates);
    void updateSocietyDispatch(Npc& npc);
    void refreshSocietyPoseDispatch();
    size_t nextNativeNpc(size_t first, bool persistent, bool idleCadence) const;
    void noteIdleNpcChange(Npc& npc);
    void prepareIdleNpcCadence(uint64_t dt, uint64_t period);
    size_t clearIdleNpcCadence(uint64_t clock, size_t visited = 0, size_t* nativeDeferred = nullptr);
    void parkIdleNpc(Npc& npc, bool nativeCombat);
    void unparkIdleNpc(Npc& npc, uint64_t clock);
    void noteNpcCadence(uint64_t dt);
    uint64_t societyDueStep(const Npc& npc, uint64_t entered) const;
    bool           makeAnimationLodView(AnimationLod::View& view) const;
    void           pinAnimationLodTargets();
    bool           mustUpdateAnimation(const Npc& npc, const AnimationLod::View& view, bool allowSettledFurniture=false) const;
    // worldobjects_animtail.cpp: the main-thread steps after the animation pass (world/animationtail.h)
    static bool    animationTailKeepsShadow();
    void           updateAnimationTail(uint64_t dt, const Npc* player, bool skipFar, bool frozen);
    uint32_t       animationLodFrame = 0;
    uint64_t       animationLodDeferred = 0;
    std::vector<uint8_t> tailPlan; // per npcArr slot, AnimationTail::Step bits
    alignas(64) std::atomic<uint8_t> tailAnyStep{0};
    std::vector<uint64_t> nativeNpcMask;
    std::vector<uint64_t> walkIntervalMask, walkFrozenMask;
    static constexpr size_t IdleAgeSlots = 2*NpcSimTick::MaxPeriodMs+1;
    std::array<std::vector<uint64_t>, NpcSimTick::MaxPeriodMs> idlePhase;
    std::array<std::vector<uint64_t>, IdleAgeSlots> idleAge;
    std::vector<uint64_t> idleParked, idleReady, societyWalkParked, idleNativeParked;
    std::unique_ptr<std::atomic<uint64_t>[]> idleUrgent;
    uint64_t idlePeriod = 0;
    bool idleCadenceInvalid = true;
    std::vector<size_t> nativePoseIndices;
    bool npcDispatchDirty = true;
    bool poseDispatchDirty = true;
    bool societyPoseWakePending = false;
    uint64_t npcAnimationClock = 0;
    uint64_t societyWalkOwnedCount = 0;
    struct NpcCadenceStep {
      uint64_t clock = 0, dt = 0;
      };
    // A native cadence node is never further away than its period (at most 66 ms).
    std::array<NpcCadenceStep, 68> npcCadence;
    size_t npcCadenceEnd = 0, npcCadenceCount = 0;
    std::vector<Tempest::Vec3> fighters;
    std::vector<Item*> characterItemsScratch;
    std::vector<Item*> unenabledNonPlacedItems;
    struct NearNpcBound {
      Npc*          npc = nullptr;
      Tempest::Vec3 pos;
      Tempest::Vec3 size;
      };
    std::vector<NearNpcBound> nearNpcBoundsScratch;
    std::vector<size_t>       activeNearZonesScratch;
    void           trackUnenabledNonPlacedItem(Item& item);
    void           untrackUnenabledNonPlacedItem(Item& item);
    friend struct WorldDataContract;
    friend struct NpcDefinitionContract;
    void           saveItemPhysics(Serialize& fout) const;
    void           loadItemPhysics(Serialize& fin);
    void           savePlacedItems(Serialize& fout) const;
    void           loadPlacedItems(Serialize& fin);
    void           tickPlacedItems();
    void           linkPlacedItem(PlacedItem& source, Item& item);

    struct MobRoutine {
      gtime   time;
      int32_t state = 0;
      };

    struct MobStates {
      std::string             scheme;
      std::vector<MobRoutine> routines;
      int32_t                 curState = 0;
      int32_t                 stateByTime(gtime t) const;
      void                    save(Serialize& fout);
      void                    load(Serialize& fin);
      };

    struct EffectState {
      Effect   eff;
      uint64_t timeUntil = 0;
      };

    World&                             owner;
    // First: NPCs give their reservations up when they are destroyed.
    MobReservations                    reservations{owner};

    std::vector<CollisionZone*>        collisionZn;
    std::vector<std::unique_ptr<Vob>>  rootVobs;

    SpaceIndex<Interactive>            interactiveObj;
    std::mutex                         interactiveWakeLock;
    std::atomic<bool>                  hasPendingWakeTick{false};
    std::atomic<bool>                  hasPendingWakeAnim{false};
    std::vector<Interactive*>          activeTickInteractives;
    std::vector<Interactive*>          activeAnimInteractives;
    std::vector<Interactive*>          pendingWakeTick;
    std::vector<Interactive*>          pendingWakeAnim;
    SpaceIndex<Item>                   items;

    std::vector<StaticObj*>            objStatic;
    std::vector<std::unique_ptr<Item>> itemArr;
    std::vector<PlacedItem>            placedItems;
    struct PlacedCellItem {
      Item*         item = nullptr;
      Tempest::Vec3 pos{};
      uint32_t      order = 0;
      };
    std::vector<Item*>                 placedDynamicItems;
    std::unordered_map<int64_t,std::vector<PlacedCellItem>> placedItemCells;
    std::vector<std::pair<uint32_t,Item*>> placedWakeScratch;
    bool                               placedItemCellsDirty = true;
    void                               rebuildPlacedItemCells();
    double                            placedValidationMs = 0;
    PlacedCensusLoad                  placedCensus;
    size_t                            placedCreatedThisFrame = 0;
    std::list<MobStates>               routines;
    gtime                              nextMobRoutineAt    = gtime(0,0);
    gtime                              lastMobRoutineCheck = gtime(0,0);
    bool                               mobRoutinesDirty    = true;
    void                               tickMobRoutines();
    SimEventBus                        eventBus;
    WorldScheduler                     simScheduler;
    StatusEffectSystem                 statusEffects{simScheduler, eventBus};
    SimEventBus::Subscription          modStatusSub{};
    SimEventBus::Subscription          modDamageSub{};
    SimEventBus::Subscription          modLifecycleSub{};
    uint64_t                           syncedModBindingsVersion = 0;
    void                               saveStatusEffects(Serialize& fout) const;
    void                               loadStatusEffects(Serialize& fin);

    std::list<Bullet>                  bullets;
    std::vector<EffectState>           effects;

    NpcSpatialTable                    npcSpatial;
    std::vector<Npc*>                  activeRagdolls;
    std::vector<Npc*>                  activeMeleeWindows;
    Npc*                               heroCache = nullptr;

    std::vector<std::unique_ptr<Npc>>  npcArr;
    std::vector<std::unique_ptr<Npc>>  npcInvalid; // dead or invalid TA
    std::vector<std::unique_ptr<Npc>>  npcRemoved; // removed, but may have a dangling references in game
    std::vector<Npc*>                  npcNear;
    std::unordered_map<uint64_t,Npc*>         npcByEntityId;
    std::unordered_map<uint64_t,Interactive*> mobsiByEntityId;
    std::unordered_map<uint64_t,Item*>        itemByEntityId;
    void registerNpcEntity(Npc& npc);
    void unregisterNpcEntity(const Npc& npc);
    void registerInteractiveEntity(Interactive& obj);
    void registerItemEntity(Item& item);
    void unregisterItemEntity(const Item& item);
    void saveEntityIds(Serialize& fout) const;
    void loadEntityIds(Serialize& fin);
    NpcSimTiers::Stats                 simTiers;
    bool                               npcBodiesSuspended = false;
    static bool                       keepsFullSimulation(const Npc& npc);
    static bool                       keepsNearPolicy(const Npc& npc);
    void                              updateSimTiers(bool beforeTick);
    // worldobjects_npctick.cpp: the Npc::tick loop; far NPCs at the rate of world/npcsimtick.h
    struct MovePrefetchStorage;
    struct MovePrefetchDeleter { void operator()(MovePrefetchStorage*) const; };
    std::unique_ptr<MovePrefetchStorage, MovePrefetchDeleter> movePrefetch;
    uint64_t                          npcOrderGeneration = 0;
    uint32_t                          lastMovingNativeCount = 0;
    uint32_t                          prefetchProbeCounter = 0;
    void                              prefetchNpcMovement(uint64_t dt, uint64_t previous, const Npc* pl, bool frozen);
    void                              tickNpcs(uint64_t dt, uint64_t dtPlayer, const Npc* pl, bool freeCam, bool frozen);
    void                              stepNpc(Npc& npc, uint64_t dt, bool simplified);
    bool                              societyWalkOutsideInterest(const Npc& npc) const;
    void                              prepareSocietyWalk(bool frozen, uint64_t dt);
    void                              advanceSkippedWalkers(size_t from, size_t to);
    void                              planWalkInterval(Npc& npc);
    void                              finishWalkInterval(Npc& npc);
    void                              clearWalkIntervals();
    void                              releaseSocietyWalks();
    NpcWalkCursor::Epoch              walkEpoch;
    uint64_t                          walkTick = 0;
    IndexedDeadlineHeap<uint64_t,Npc*,uintptr_t> walkEnds;
    IndexedDeadlineHeap<gtime,Npc*,uintptr_t>    walkWorldEnds;
    std::optional<AnimationLod::View>  societyWalkView;
    uint64_t                          simTickClock = 0; // the sum of the dt the loop handed out (not dtPlayer)
    void                              updateNpcPolicies(const Npc* player, const Tempest::Vec3& position);

    std::vector<AbstractTrigger*>      triggers;
    std::vector<AbstractTrigger*>      triggersTk;
    std::vector<AbstractTrigger*>      triggersDef;
    std::vector<PerceptionMsg>         sndPerc;
    std::vector<TriggerEvent>          triggerEvents;
    CsCamera*                          currentCsCamera = nullptr;

    template<class T>
    auto findObj(T &src, const Npc &pl, const SearchOpt& opt) -> typename std::remove_reference<decltype(src[0])>::type;

    template<class T>
    bool testObj(T &src, const Npc &pl, const SearchOpt& opt);
    template<class T>
    bool testObj(T &src, const Npc &pl, const SearchOpt& opt, float& rlen);

    void             setMobState(std::string_view scheme, int32_t st);
    void             passivePerceptionProcess(PerceptionMsg& msg, Npc& npc, Npc& pl);

    void             tickNear(uint64_t dt);
    void             tickTriggers(uint64_t dt);
    static bool      isTargetedBy(Npc& npc,Npc& by);
  };
