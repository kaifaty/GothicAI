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
#include "mechanism.h"
#include "spaceindex.h"
#include "physics/dynamicworld.h"
#include "physics/npcwalkcursor.h"
#include "game/gametime.h"
#include "game/perceptionmsg.h"
#include "game/rpgvocabulary.h"
#include "modkit/entityid.h"
#include "objects/placedobject.h"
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
class PlacedObject;
class StaticObj;
class Interactive;
class World;
class Serialize;
class TriggerEvent;
class SceneComponents;
class SignalReceiver;
class MoveTrigger;
class CsCamera;
class CollisionZone;
struct PhysicsNoise;
struct WorldNpcIdContract;
struct WorldMobsiIdContract;
struct WorldMobStateContract;
struct WorldItemRemovedContract;
struct WorldPlacedItemsLoadContract;
struct WorldTakeItemContract;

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
    void           noteNpcRagdollPrepare(Npc& npc);
    void           removeNpcRagdollPrepare(Npc& npc);
    size_t         lastRagdollPrepareVisited() const noexcept { return lastRagdollPrepareVisitedCount; }

    struct PlacedItem {
      std::string placement;
      uint32_t zenId = uint32_t(-1);
      size_t instance = size_t(-1);
      std::string visual;
      Tempest::Matrix4x4 origin;
      Item* item = nullptr;
      DynamicWorld::PlacedItemCensusEntry validation;
      // Where the item stands in placedItemCells and placedDynamicItems; -1: nowhere
      int64_t  cellKey     = 0;
      uint32_t cellSlot    = uint32_t(-1);
      uint32_t dynamicSlot = uint32_t(-1);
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
    size_t         lastDeferredSyncVisited() const { return lastDeferredSyncVisitedCount; }

    bool           isTargeted(Npc& npc);
    Npc*           findHero();
    Npc*           findNpcByInstance(size_t instance, size_t n = 0);
    Item*          findItemByInstance(size_t instance, size_t n = 0);
    void           detectNpcNear(const std::function<void(Npc&)>& f);
    const std::vector<Npc*>& npcNearList() const { return npcNear; }
    void           onPlacedItemPhysicsEnabled(Item& item);
    void           onPlacedItemPhysicsDisabled(Item& item);
    void           onItemPhysicsDisabled(Item& item);
    void           onPlacedItemMoved(Item& item);
    void           detectNpc (const float x, const float y, const float z, const float r, const std::function<void(Npc&)>&  f);
    void           detectItem(const float x, const float y, const float z, const float r, const std::function<void(Item&)>& f);
    uint64_t       itemsVersion() const { return items.version(); }
    void           enableCharacterItems(const Tempest::Vec3& center, float r, bool skipPlaced);

    uint32_t       npcId(const Npc *ptr) const;

  private:
    struct SaveNpcIndex final {
      static constexpr size_t SmallSaveThreshold = 64;
      struct Entry final {
        const Npc* ptr  = nullptr;
        uint32_t   slot = 0;
        };

      std::vector<Entry> entries;
      size_t             mask  = 0;
      bool               built = false;

      void     invalidate() noexcept;
      void     build(const WorldObjects& wo);
      uint32_t lookup(const WorldObjects& wo, const Npc* ptr);
      uint32_t lookupProbed(const WorldObjects& wo, const Npc* ptr, uint64_t& visited);
      };

    struct SaveMobsiIndex final {
      static constexpr size_t SmallSaveThreshold = 64;
      struct Entry final {
        const void* ptr  = nullptr;
        uint32_t    slot = 0;
        };

      std::vector<Entry> entries;
      size_t             mask      = 0;
      size_t             builtSize = 0;
      bool               built     = false;

      void     invalidate() noexcept;
      void     build(const WorldObjects& wo);
      uint32_t lookup(const WorldObjects& wo, const void* ptr);
      uint32_t lookupProbed(const WorldObjects& wo, const void* ptr, uint64_t& visited);
      };

  public:
    class SaveNpcIndexScope final {
      public:
        static constexpr size_t SmallSaveThreshold = SaveNpcIndex::SmallSaveThreshold;

        explicit SaveNpcIndexScope(const WorldObjects& wo) noexcept;
        ~SaveNpcIndexScope() noexcept;

        SaveNpcIndexScope(const WorldObjects&&) = delete;
        SaveNpcIndexScope(const SaveNpcIndexScope&) = delete;
        SaveNpcIndexScope& operator=(const SaveNpcIndexScope&) = delete;
        SaveNpcIndexScope(SaveNpcIndexScope&&) = delete;
        SaveNpcIndexScope& operator=(SaveNpcIndexScope&&) = delete;

      private:
        const WorldObjects& owner;
        SaveNpcIndex        storage;
        bool                owns = false;
      };

    class SaveMobsiIndexScope final {
      public:
        static constexpr size_t SmallSaveThreshold = SaveMobsiIndex::SmallSaveThreshold;

        explicit SaveMobsiIndexScope(const WorldObjects& wo) noexcept;
        ~SaveMobsiIndexScope() noexcept;

        SaveMobsiIndexScope(const WorldObjects&&) = delete;
        SaveMobsiIndexScope(const SaveMobsiIndexScope&) = delete;
        SaveMobsiIndexScope& operator=(const SaveMobsiIndexScope&) = delete;
        SaveMobsiIndexScope(SaveMobsiIndexScope&&) = delete;
        SaveMobsiIndexScope& operator=(SaveMobsiIndexScope&&) = delete;

      private:
        const WorldObjects& owner;
        SaveMobsiIndex      storage;
        bool                owns = false;
      };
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
    Interactive&   mobsi(size_t i)       { return *interactiveObj[i]; }
    uint32_t       mobsiId(const void* ptr) const;

    void           setCurrentCs(CsCamera* cs);
    CsCamera*      currentCs() const;

    void           addTrigger(SignalReceiver* trigger);
    void           detectMover(const std::function<void(MoveTrigger&)>& f);
    void           enableDefTrigger(SignalReceiver& trigger);
    bool           triggerOnStart(bool firstTime);
    void           execDelayedEvents();
    bool           execTriggerEvent(const TriggerEvent& e);
    void           enableTicks (SignalReceiver& t);
    void           disableTicks(SignalReceiver& t);
    void           enableCollizionZone (CollisionZone& z);
    void           disableCollizionZone(CollisionZone& z);

    void           runEffect(Effect&& e);
    void           stopEffect(const VisualFx& vfx);

    Item*          addItem   (size_t itemInstance, std::string_view at);
    Item*          addItem   (const WorldEntities::SceneEntry &vob,const WorldEntities::Pickup& pickup);
    Item*          addItem   (size_t itemInstance, const Tempest::Vec3& pos);
    Item*          addItem   (size_t itemInstance, const Tempest::Vec3& pos, const Tempest::Vec3& dir);
    Item*          addItemDyn(size_t itemInstance, const Tempest::Matrix4x4& pos, size_t owner);
    auto           takeItem(Item& it) -> std::unique_ptr<Item>;
    void           removeItem(Item& it);
    size_t         hasItems(std::string_view tag, size_t itemCls);
    void           onItemRemoved(const Item& itm);
    size_t         lastItemRemovedVisited() const noexcept { return lastItemRemovedVisitedCount; }

    Bullet&        shootBullet(const Item &itmId, const Tempest::Vec3& pos, const Tempest::Vec3& dir, float tgRange, float speed);
    bool           hasActiveProjectileFrom(const Npc& npc) const;

    void           addInteractive(Interactive*         obj);
    void           addStatic     (StaticObj*           obj);
    void           installScene(std::span<const std::shared_ptr<WorldEntities::SceneEntry>> rows, bool startup);
    void           invalidateVobIndex();
    void           invalidateMobStateIndex();
    std::vector<PlacedObject::AttachmentSnapshot> vobAttachmentSnapshot(uint32_t zenId) const;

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
    void                      refreshAiStateStatus();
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
    void noteNpcDeferredAnimation(Npc& npc);
    void applyDeferredAnimationState(Npc& npc);
    void removeDeferredAnimation(Npc& npc);
    void drainDeferredAnimations();
    void applyWorldItemRefState(Npc& npc, bool want);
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
    std::optional<Tempest::Vec3> npcPhysicsFocus;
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
    void clearIdleReady();
    void parkIdleNpc(Npc& npc, bool nativeCombat);
    void unparkIdleNpc(Npc& npc, uint64_t clock);
    void noteNpcCadence(uint64_t dt);
    uint64_t societyDueStep(const Npc& npc, uint64_t entered) const;
    bool           makeAnimationLodView(AnimationLod::View& view) const;
    void           pinAnimationLodTargets();
    bool           mustUpdateAnimation(const Npc& npc, const AnimationLod::View& view, bool allowSettledFurniture=false) const;
    // worldobjects_animtail.cpp: the main-thread steps after the animation pass (world/animationtail.h)
    static bool    animationTailKeepsShadow();
    void           updateAnimationTail(uint64_t dt, const Npc* player, bool skipFar, bool frozen, bool sparse = false);
    uint32_t       animationLodFrame = 0;
    uint64_t       animationLodDeferred = 0;
    std::vector<uint8_t> tailPlan; // per npcArr slot, AnimationTail::Step bits
    alignas(64) std::atomic<uint8_t> tailAnyStep{0};
    std::vector<uint64_t> nativeNpcMask;
    std::vector<uint64_t> walkIntervalMask, walkFrozenMask;
    static constexpr size_t IdleAgeSlots = 2*NpcSimTick::MaxPeriodMs+1;
    struct IdleBitBucket final {
      struct SparseEntry final {
        uint64_t bits = 0; // 0 marks an empty slot
        uint32_t word = 0;
        uint32_t pad  = 0;
        };

      enum class Mode : uint8_t { Empty, Sparse, Dense };

      static constexpr size_t InitialSparseCap = 8;
      static constexpr size_t MaxPooledDense   = 8;

      std::vector<SparseEntry> sparse;
      std::vector<uint64_t>    dense;
      uint32_t                 activeWords = 0;
      Mode                     mode        = Mode::Empty;

      static uint32_t hashWord(uint32_t w) noexcept;
      static size_t   maxSparseCap(size_t denseWords) noexcept;
      static size_t   maxSparseLoad(size_t cap) noexcept;
      static size_t   demoteThreshold(size_t denseWords) noexcept;

      bool   empty() const noexcept { return mode==Mode::Empty; }
      size_t heapBytes() const noexcept;
      void   reset() noexcept;
      void   set(size_t word, uint64_t bit, size_t denseWords,
                 std::vector<std::vector<uint64_t>>& densePool);
      void   clear(size_t word, uint64_t bit, size_t denseWords,
                   std::vector<std::vector<uint64_t>>& densePool);
      void   applyTo(std::vector<uint64_t>& ready, std::vector<uint32_t>& dirtyWords,
                     bool& allDirty) const;

      private:
      void rehashSparse(size_t newCap);
      void promoteToDense(size_t denseWords, std::vector<std::vector<uint64_t>>& densePool);
      void demoteToSparse(size_t denseWords, std::vector<std::vector<uint64_t>>& densePool);
      };
    std::array<IdleBitBucket, NpcSimTick::MaxPeriodMs> idlePhase;
    std::array<IdleBitBucket, IdleAgeSlots> idleAge;
    std::vector<std::vector<uint64_t>> idleDensePool;
    std::vector<uint64_t> idleParked, idleReady, societyWalkParked, idleNativeParked;
    std::vector<uint32_t> idleReadyDirty;
    std::unique_ptr<std::atomic<uint64_t>[]> idleUrgent;
    size_t idleParkedCount = 0;
    uint64_t idlePeriod = 0;
    bool idleReadyAllDirty = false;
    bool idleCadenceInvalid = true;
    std::vector<size_t> nativePoseIndices;
    bool npcDispatchDirty = true;
    bool poseDispatchDirty = true;
    bool nativePoseOrderDirty = false;
    uint32_t nativePoseIterDepth = 0;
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
    friend struct WorldDeferredAnimContract;
    friend struct WorldNpcIdContract;
    friend struct WorldMobsiIdContract;
    friend struct WorldMobStateContract;
    friend struct WorldItemRemovedContract;
    friend struct WorldPlacedItemsLoadContract;
    friend struct WorldTakeItemContract;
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
    std::unique_ptr<SceneComponents>   scene;
    std::vector<std::unique_ptr<PlacedObject>>  placedObjects;

    struct MobStateIndex final {
      struct TransparentHash final {
        using is_transparent = void;
        size_t operator()(std::string_view sv) const noexcept { return std::hash<std::string_view>{}(sv); }
        size_t operator()(const std::string& s) const noexcept { return std::hash<std::string_view>{}(s); }
        };

      std::unordered_map<std::string, std::vector<Interactive*>, TransparentHash, std::equal_to<>> interactivesByScheme;
      std::vector<StaticObj*> animatedStatics;
      uint64_t                registryRev = 0;
      bool                    dirty       = true;

      void invalidate() noexcept { dirty = true; }
      };
    MobStateIndex                      mobStateIndex;
    uint64_t                           syncedMobRegistryRevision = 0;
    struct MobStateProbe final {
      uint64_t indexBuilds             = 0;
      uint64_t interactiveVisits       = 0;
      uint64_t staticVisits            = 0;
      uint64_t resetRoutineComparisons = 0;
      };
    MobStateProbe*                     mobStateProbe            = nullptr;
    bool                               mobStateIndexBypass      = false;
    bool                               resetRoutineLookupBypass = false;
    void                               rebuildMobStateIndex();

    std::vector<Interactive*>          interactiveObj;
    InteractionIndex                   interactions;
    void nearbyInteractions(const Tempest::Vec3& p,float radius,const std::function<void(Interactive&)>& visit);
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
    PlacedItem*                        placedSource(const Item& item);
    void                               insertPlacedCell(PlacedItem& source);
    void                               erasePlacedCell(PlacedItem& source);
    void                               erasePlacedDynamic(PlacedItem& source);
    void                               unlinkPlacedItem(Item& item);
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
    template<class T>
    struct PtrValidSet final {
      static constexpr size_t SmallThreshold = 64;
      std::vector<const T*> slots;
      bool                  dirty = true;

      void invalidate() noexcept { dirty = true; }
      void clear() noexcept {
        slots.clear();
        dirty = true;
        }

      static size_t hashPtr(const T* p) noexcept {
        uint64_t x = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(p)) >> 3;
        x ^= x >> 30;
        x *= 0xbf58476d1ce4e5b9ull;
        x ^= x >> 27;
        x *= 0x94d049bb133111ebull;
        x ^= x >> 31;
        return static_cast<size_t>(x);
        }

      template<class Extract>
      void rebuild(size_t count, Extract&& getPtr) {
        if(count<=SmallThreshold) {
          slots.clear();
          dirty = false;
          return;
          }
        size_t cap = 128;
        while(cap*2u < count*3u)
          cap <<= 1;
        slots.assign(cap,nullptr);
        const size_t mask = cap-1u;
        for(size_t i=0; i<count; ++i) {
          const T* p = getPtr(i);
          if(p==nullptr)
            continue;
          size_t s = hashPtr(p)&mask;
          while(slots[s]!=nullptr && slots[s]!=p)
            s = (s+1u)&mask;
          slots[s] = p;
          }
        dirty = false;
        }

      bool contains(const T* p) const noexcept {
        if(p==nullptr || slots.empty())
          return false;
        const size_t mask = slots.size()-1u;
        size_t s = hashPtr(p)&mask;
        for(;;) {
          const T* cur = slots[s];
          if(cur==p)
            return true;
          if(cur==nullptr)
            return false;
          s = (s+1u)&mask;
          }
        }
      };
    PtrValidSet<Npc>                   npcValidSet;
    PtrValidSet<Interactive>           interactiveValidSet;
    std::vector<Npc*>                  activeRagdolls;
    std::vector<Npc*>                  ragdollSyncScratch;
    bool                               activeRagdollsOrderDirty = false;
    std::vector<Npc*>                  ragdollPrepareNpcs;
    std::vector<Npc*>                  ragdollPrepareScratch;
    bool                               ragdollPrepareOrderDirty = false;
    uint32_t                           ragdollPreparePolicyStamp = ~uint32_t(0);
    size_t                             lastRagdollPrepareVisitedCount = 0;
    uint32_t                           currentRagdollPreparePolicyStamp() const;
    void                               resyncRagdollPrepareCandidates();
    std::vector<Npc*>                  activeMeleeWindows;
    Npc*                               heroCache = nullptr;

    std::mutex                         deferredAnimLock;
    std::vector<Npc*>                  deferredAnimations;
    std::vector<Npc*>                  deferredAnimChanges;
    std::vector<Npc*>                  deferredSyncScratch;
    std::vector<Npc*>                  worldItemRefNpcs;
    uint64_t                           nextNpcOrderSeq = 0;
    size_t                             lastDeferredSyncVisitedCount = 0;
    size_t                             lastItemRemovedVisitedCount = 0;
    std::vector<uint64_t>*             deferredSyncOrderProbe = nullptr;
    struct NpcIdProbe final {
      uint64_t               calls         = 0;
      uint64_t               visited       = 0;
      uint64_t               elapsedNs     = 0;
      uint64_t               indexBuilds   = 0;
      uint64_t               indexBuildNs  = 0;
      uint64_t               indexBytes    = 0;
      uint64_t               indexCapacity = 0;
      std::vector<uint32_t>* recordedIds   = nullptr;
      };
    mutable NpcIdProbe*                npcIdProbe         = nullptr;
    mutable SaveNpcIndex*              activeSaveNpcIndex = nullptr;
    mutable bool                       saveNpcIndexBypass = false;
    struct MobsiIdProbe final {
      uint64_t               calls              = 0;
      uint64_t               visited            = 0;
      uint64_t               elapsedNs          = 0;
      uint64_t               indexBuilds        = 0;
      uint64_t               indexBuildNs       = 0;
      uint64_t               indexBytes         = 0;
      uint64_t               indexCapacity      = 0;
      bool                   bypassNullFastPath = false;
      std::vector<uint32_t>* recordedIds        = nullptr;
      };
    mutable MobsiIdProbe*              mobsiIdProbe         = nullptr;
    mutable SaveMobsiIndex*            activeSaveMobsiIndex = nullptr;
    mutable bool                       saveMobsiIndexBypass = false;
    struct PlacedItemsLoadProbe final {
      uint64_t searchSteps   = 0; // linear scan visits (bypassed) or buildSteps + lookupSteps (indexed)
      uint64_t buildSteps    = 0; // placedItems elements inserted / probed during build
      uint64_t lookupSteps   = 0; // hash table probe steps during linking
      uint64_t indexBuilds   = 0;
      uint64_t indexBytes    = 0; // temporary flat index buffer capacity * sizeof(Entry)
      uint64_t indexCap      = 0; // temporary flat index slot capacity
      uint64_t linkedBuckets = 0; // bypassed std::unordered_set<uint32_t>::bucket_count()
      uint64_t linkedNodes   = 0; // bypassed std::unordered_set<uint32_t>::size()
      uint64_t linkedBytes   = 0; // bypassed deterministic lower bound: bucket_count*sizeof(void*) + size*(sizeof(void*)+sizeof(uint32_t)+4)
      uint64_t buildNs       = 0;
      uint64_t elapsedNs     = 0;
      };
    mutable PlacedItemsLoadProbe*      placedItemsLoadProbe  = nullptr;
    mutable bool                       placedItemsLoadBypass = false;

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
    void saveActorComponents(Serialize& fout) const;
    void loadActorComponents(Serialize& fin);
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

    std::vector<SignalReceiver*>      triggers;
    std::vector<uint32_t>              triggersTk, triggersDef, moverIds;
    std::vector<uint32_t>              tickingTriggers;
    std::vector<PerceptionMsg>         sndPerc;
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
