#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <string>
#include <vector>
#include <memory>
#include <list>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "asset/worldtypes.h"

#include "graphics/effect.h"
#include "mechanism.h"
#include "spaceindex.h"
#include "physics/dynamicworldtypes.h"
#include "physics/npcwalkcursor.h"
#include "game/gametime.h"
#include "game/perceptionmsg.h"
#include "game/rpgvocabulary.h"
#include "modkit/entityid.h"
#include "utils/ascii.h"
#include "objects/placedobject.h"
#include "npcsimtier.h"
#include "npcsimtick.h"
#include "animationlod.h"
#include "mobreservations.h"
#include "nearnpcspatial.h"
#include "npcspatialtable.h"
#include "simeventbus.h"
#include "simscheduler.h"
#include "statuseffects.h"
#include "utils/deadlineheap.h"

class Bullet;
class Npc;
class Item;
class PlacedObject;
class StaticObj;
class Interactive;
class World;
class SaveArchive;
class Serialize;
class TriggerEvent;
class SceneComponents;
class SignalReceiver;
class MoveTrigger;
class CsCamera;
class CollisionZone;
struct PhysicsNoise;
struct ContainerQueryProbe;
struct WorldNpcIdContract;
struct WorldDeadNpcsContract;
struct WorldNpcCellsContract;
struct WorldMobsiIdContract;
struct WorldItmIdContract;
struct WorldMobStateContract;
struct WorldItemRemovedContract;
struct WorldPlacedItemsLoadContract;
struct WorldTakeItemContract;
struct InteractiveLoadContract;
struct SpaceIndexContract;

struct WorldPlacedItem {
  std::string placement;
  uint32_t zenId = uint32_t(-1);
  size_t instance = size_t(-1);
  std::string visual;
  Tempest::Matrix4x4 origin;
  Item* item = nullptr;
  DynamicWorldTypes::PlacedItemCensusEntry validation;
  // Where the item stands in placedItemCells and placedDynamicItems; -1: nowhere
  int64_t  cellKey     = 0;
  uint32_t cellSlot    = uint32_t(-1);
  uint32_t dynamicSlot = uint32_t(-1);
  };

struct WorldPhysicsDigest {
  DynamicWorldTypes::BodyDigest native;
  size_t itemBodies = 0;
  std::string items;
  };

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

    using PlacedItem = WorldPlacedItem;
    void           finalizePlacedItems();
    // Creates the temporary census bodies only when the live census runs
    // (cache miss, disabled cache or check mode); reports that in `bodies`.
    std::vector<DynamicWorldTypes::PlacedItemCensusEntry> placedCensusVerdicts(
        const std::vector<DynamicWorldTypes::PlacedItemCandidate>& candidates, bool& bodies);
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
    using PhysicsDigest = WorldPhysicsDigest;
    PhysicsDigest  physicsDigest() const;
    size_t         placedItemsCreatedThisFrame() const { return placedCreatedThisFrame; }

    Npc*           addNpc(size_t itemInstance, std::string_view     at);
    Npc*           addNpc(size_t itemInstance, const Tempest::Vec3& at);
    Npc*           insertPlayer(std::unique_ptr<Npc>&& npc, std::string_view at);
    auto           takeNpc(const Npc* npc) -> std::unique_ptr<Npc>;
    void           removeNpc(Npc& npc);

    void           updateAnimation(uint64_t dt);
    // The animation pass and the shadow loop after it pass this NPC over (frozen world, JIVAT_ANIM_SKIP_FAR).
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
    void           onItemPhysicsEnabled(Item& item);
    void           updateItemIndex(Item& item);
    void           onItemPhysicsDisabled(Item& item);
    void           onPlacedItemMoved(Item& item);
    void           invalidateSaveItemRecordIndex() const noexcept;
    void           detectNpc (const float x, const float y, const float z, const float r, const std::function<void(Npc&)>&  f);
    void           detectItem(const float x, const float y, const float z, const float r, const std::function<void(Item&)>& f);
    uint64_t       itemsVersion() const { return items.version(); }
    void           enableCharacterItems(const Tempest::Vec3& center, float r, bool skipPlaced);

    uint32_t       npcId(const Npc *ptr) const;

  private:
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

  private:
    struct SaveItemRecordIndex final {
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
    class SaveItemRecordIndexScope final {
      public:
        static constexpr size_t SmallSaveThreshold = SaveItemRecordIndex::SmallSaveThreshold;

        explicit SaveItemRecordIndexScope(const WorldObjects& wo) noexcept;
        ~SaveItemRecordIndexScope() noexcept;

        SaveItemRecordIndexScope(const WorldObjects&&) = delete;
        SaveItemRecordIndexScope(const SaveItemRecordIndexScope&) = delete;
        SaveItemRecordIndexScope& operator=(const SaveItemRecordIndexScope&) = delete;
        SaveItemRecordIndexScope(SaveItemRecordIndexScope&&) = delete;
        SaveItemRecordIndexScope& operator=(SaveItemRecordIndexScope&&) = delete;

      private:
        const WorldObjects& owner;
        SaveItemRecordIndex storage;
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
    uint32_t       itmId(const Item* ptr) const;
    uint32_t       itmId(const void* ptr) const;
    uint32_t       itmId(std::nullptr_t) const;

    size_t         mobsiCount()    const { return interactiveObj.size();        }
    Interactive&   mobsi(size_t i)       { return *interactiveObj[i]; }
    uint32_t       mobsiId(const void* ptr) const;
    Interactive*                     findContainerByAddress(std::string_view address);
    const std::vector<Interactive*>& containersByOwner(std::string_view ownerExactUpper);
    const std::vector<Interactive*>& keyedContainers();
    void                             forEachUnownedContainerInRadius(const Tempest::Vec3& at, float radius,
                                                                     const std::function<void(Interactive&)>& visit);
    uint32_t                         containerOrder(const Interactive* ptr);
    void                             invalidateContainerIndex();
    void                             setContainerQueryProbe(ContainerQueryProbe* probe) noexcept;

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
    void           removeInteractive(Interactive*      obj);
    void           addStatic     (StaticObj*           obj);
    void           installScene(std::span<const std::shared_ptr<WorldEntities::SceneEntry>> rows, bool startup, PlacedObject::Flags flags=PlacedObject::None);
    void           invalidateVobIndex();
    void           invalidateMobStateIndex();
    std::vector<PlacedObject::AttachmentSnapshot> vobAttachmentSnapshot(uint32_t zenId) const;
    std::vector<PlacedObject::AttachmentSnapshot> vobAttachmentSnapshot(const WorldEntities::Key& key) const;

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
    void           setMobRoutine(gtime time, std::string_view scheme, int32_t state, bool neighbour, bool addon=false);

    void           sendPassivePerc  (Npc& self, Npc& other, Npc* victim, Item* itm, int32_t perc, std::shared_ptr<HeroDeed> deed = {});
    void           sendImmediatePerc(Npc& self, Npc& other, Npc& victim, Item* itm, int32_t perc);

    void           emitPhysicsNoise(const PhysicsNoise& noise);

    void           resetPositionToTA(bool restoringWorld = false);
    WorldScheduler&           scheduler()       { return simScheduler; }
    const WorldScheduler&     scheduler() const { return simScheduler; }
    SimEventBus&              events()          { return eventBus; }
    const SimEventBus&        events()    const { return eventBus; }
    StatusEffectSystem&       statuses()        { return statusEffects; }
    const StatusEffectSystem& statuses()  const { return statusEffects; }
    void                      syncModBindings();
    void                      refreshAiStateStatus();
    void                      syncModBindingsIfNeeded();

    // Placement keys of the interactive objects in a `worlds/<world>/entity-ids` entry. A world loads only with the
    // same ones in the same order.
    static std::vector<std::string> savedInteractives(SaveArchive& archive, const std::string& entry);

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
    void appendNpcToArr(std::unique_ptr<Npc>&& owned);
    void rebuildNpcPtrIndex() const;
    void refreshSocietyDispatch();
    void noteNpcCellChange(Npc& npc);
    void noteNpcDeferredAnimation(Npc& npc);
    void applyDeferredAnimationState(Npc& npc);
    void removeDeferredAnimation(Npc& npc);
    void drainDeferredAnimations();
    void applyWorldItemRefState(Npc& npc, bool want);
    void noteNpcRagdoll(Npc& npc, bool active);
    Npc* npcForRagdoll(const Ragdoll& body) const;
    // Call after the NPC's state or its place in npcArr changes.
    void syncDeadNpc(Npc& npc);
    // The dead of npcArr, the hero included, in its order. Valid until an NPC dies, rises, comes or leaves.
    const std::vector<Npc*>& deadNpcs() const;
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
      int32_t       cx = 0;
      int32_t       cz = 0;
      uint32_t      activeIdx = uint32_t(-1);
      bool          dirtyBounds = true;
      bool          couldSee = false;
      std::optional<std::array<NpcSimTier,2>> tiers;

      void resetForReuse(int32_t x, int32_t z) noexcept {
        actors.clear();
        lo = {};
        hi = {};
        deferred = 0;
        deferredListIdx = size_t(-1);
        viewRevision = 0;
        cx = x;
        cz = z;
        activeIdx = uint32_t(-1);
        dirtyBounds = true;
        couldSee = false;
        tiers.reset();
        }
      };

    struct NpcCellMap final {
      static constexpr uint32_t Empty      = uint32_t(-1);
      static constexpr size_t   InitialCap = 16;

      struct Slot final {
        uint64_t key     = 0;
        uint32_t poolIdx = Empty;
        uint32_t pad     = 0;
        };

      std::vector<Slot>     slots;
      std::vector<NpcCell>  pool;
      std::vector<uint32_t> freeList;
      std::vector<uint32_t> activeCells;
      size_t                count = 0;

      static constexpr uint64_t packKey(int32_t cx, int32_t cz) noexcept {
        return (uint64_t(uint32_t(cx)) << 32) | uint64_t(uint32_t(cz));
        }

      static uint64_t hashKey(uint64_t x) noexcept {
        x ^= x >> 30;
        x *= 0xbf58476d1ce4e5b9ull;
        x ^= x >> 27;
        x *= 0x94d049bb133111ebull;
        x ^= x >> 31;
        return x;
        }

      size_t         size() const noexcept { return count; }
      bool           empty() const noexcept { return count == 0; }
      NpcCell&       at(uint32_t poolIdx) noexcept { return pool[poolIdx]; }
      const NpcCell& at(uint32_t poolIdx) const noexcept { return pool[poolIdx]; }
      const std::vector<uint32_t>& active() const noexcept { return activeCells; }

      void clear() {
        for(auto& s : slots)
          s.poolIdx = Empty;
        for(uint32_t idx : activeCells) {
          pool[idx].resetForReuse(0, 0);
          freeList.push_back(idx);
          }
        activeCells.clear();
        count = 0;
        }

      uint32_t findIndex(int32_t cx, int32_t cz) const noexcept {
        if(count == 0 || slots.empty())
          return Empty;
        const uint64_t key  = packKey(cx, cz);
        const size_t   mask = slots.size() - 1u;
        size_t         pos  = size_t(hashKey(key)) & mask;
        for(;;) {
          const auto& s = slots[pos];
          if(s.poolIdx == Empty)
            return Empty;
          if(s.key == key)
            return s.poolIdx;
          pos = (pos + 1u) & mask;
          }
        }

      NpcCell* find(int32_t cx, int32_t cz) noexcept {
        const uint32_t idx = findIndex(cx, cz);
        return idx == Empty ? nullptr : &pool[idx];
        }

      const NpcCell* find(int32_t cx, int32_t cz) const noexcept {
        const uint32_t idx = findIndex(cx, cz);
        return idx == Empty ? nullptr : &pool[idx];
        }

      uint32_t getOrCreate(int32_t cx, int32_t cz) {
        const uint64_t key = packKey(cx, cz);
        if(!slots.empty()) {
          const size_t mask = slots.size() - 1u;
          size_t       pos  = size_t(hashKey(key)) & mask;
          for(;;) {
            const auto& s = slots[pos];
            if(s.poolIdx == Empty) {
              if((count + 1u) * 10u <= slots.size() * 7u)
                return insertAt(pos, key, cx, cz);
              break;
              }
            if(s.key == key)
              return s.poolIdx;
            pos = (pos + 1u) & mask;
            }
          }
        rehash(slots.empty() ? InitialCap : slots.size() * 2u);
        const size_t mask = slots.size() - 1u;
        size_t       pos  = size_t(hashKey(key)) & mask;
        while(slots[pos].poolIdx != Empty)
          pos = (pos + 1u) & mask;
        return insertAt(pos, key, cx, cz);
        }

      bool erase(int32_t cx, int32_t cz) {
        if(count == 0 || slots.empty())
          return false;
        const uint64_t key  = packKey(cx, cz);
        const size_t   mask = slots.size() - 1u;
        size_t         pos  = size_t(hashKey(key)) & mask;
        for(;;) {
          if(slots[pos].poolIdx == Empty)
            return false;
          if(slots[pos].key == key)
            break;
          pos = (pos + 1u) & mask;
          }
        const uint32_t poolIdx = slots[pos].poolIdx;

        // Backward-shift deletion keeps probe chains compact with zero tombstones.
        size_t hole = pos;
        size_t cur  = (hole + 1u) & mask;
        while(slots[cur].poolIdx != Empty) {
          const size_t home = size_t(hashKey(slots[cur].key)) & mask;
          if(((hole - home) & mask) < ((cur - home) & mask)) {
            slots[hole] = slots[cur];
            hole = cur;
            }
          cur = (cur + 1u) & mask;
          }
        slots[hole].poolIdx = Empty;
        --count;

        auto& cell = pool[poolIdx];
        assert(cell.actors.empty() && cell.deferred == 0 && cell.deferredListIdx == size_t(-1));
        const uint32_t aidx = cell.activeIdx;
        if(aidx != uint32_t(-1)) {
          const uint32_t movedPoolIdx = activeCells.back();
          activeCells[aidx] = movedPoolIdx;
          pool[movedPoolIdx].activeIdx = aidx;
          activeCells.pop_back();
          }
        cell.resetForReuse(0, 0);
        freeList.push_back(poolIdx);
        return true;
        }

      private:
      uint32_t insertAt(size_t pos, uint64_t key, int32_t cx, int32_t cz) {
        uint32_t idx = Empty;
        if(!freeList.empty()) {
          idx = freeList.back();
          freeList.pop_back();
          pool[idx].resetForReuse(cx, cz);
          } else {
          idx = uint32_t(pool.size());
          pool.emplace_back();
          pool[idx].cx = cx;
          pool[idx].cz = cz;
          if(freeList.capacity() < pool.size())
            freeList.reserve(pool.capacity());
          }
        pool[idx].activeIdx = uint32_t(activeCells.size());
        activeCells.push_back(idx);
        slots[pos].key     = key;
        slots[pos].poolIdx = idx;
        ++count;
        return idx;
        }

      void rehash(size_t newCap) {
        std::vector<Slot> next(newCap);
        const size_t mask = newCap - 1u;
        for(const auto& s : slots) {
          if(s.poolIdx == Empty)
            continue;
          size_t pos = size_t(hashKey(s.key)) & mask;
          while(next[pos].poolIdx != Empty)
            pos = (pos + 1u) & mask;
          next[pos] = s;
          }
        slots.swap(next);
        }
      };

    struct DenseNpcSet final {
      std::vector<Npc*> items;

      bool   empty() const noexcept { return items.empty(); }
      size_t size()  const noexcept { return items.size(); }
      auto   begin() const noexcept { return items.begin(); }
      auto   end()   const noexcept { return items.end(); }
      const std::vector<Npc*>& vector() const noexcept { return items; }

      template<class SlotFn>
      bool insert(Npc& npc, SlotFn&& slotOf) {
        uint32_t& slot = slotOf(npc);
        if(slot != uint32_t(-1))
          return false;
        const uint32_t idx = uint32_t(items.size());
        items.push_back(&npc);
        slot = idx;
        return true;
        }

      template<class SlotFn>
      bool erase(Npc& npc, SlotFn&& slotOf) noexcept {
        uint32_t& slot = slotOf(npc);
        const uint32_t idx = slot;
        if(idx == uint32_t(-1))
          return false;
        if(idx < items.size() && items[idx] == &npc) {
          const size_t last = items.size() - 1u;
          if(idx != last) {
            Npc* moved = items[last];
            items[idx] = moved;
            slotOf(*moved) = idx;
            }
          items.pop_back();
          }
        slot = uint32_t(-1);
        return true;
        }

      template<class SlotFn>
      void clear(SlotFn&& slotOf) noexcept {
        for(Npc* npc : items)
          slotOf(*npc) = uint32_t(-1);
        items.clear();
        }
      };

    NpcCellMap npcCells;
    std::vector<uint32_t> deferredNpcCells;
    DenseNpcSet societyPoseDebts;
    std::mutex npcCellChangeLock;
    std::vector<Npc*> npcCellChanges, latePoses, cachedLatePoses;
    std::vector<Npc*> detectNpcHitsScratch;
    bool detectNpcHitsInUse = false;
    std::vector<Item*> detectItemHitsScratch;
    bool detectItemHitsInUse = false;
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
    std::optional<AnimationLod::View> simTierBodyView;
    const Npc* simTierBodyHero = nullptr;
    Tempest::Vec3 simTierBodyHeroPos = {};
    const ChunkResidency* simTierBodyResidency = nullptr;
    uint64_t simTierBodyTick = 0;
    gtime simTierBodyWorldTime = {};
    NpcSimTiers::Mode simTierBodyMode = NpcSimTiers::Mode::Auto;
    bool simTierBodyAnimLodEnabled = false;
    bool simTierBodyHasSimplified = false;
    bool simTierBodyHasTimedWait = false;
    bool simTierBodyValid = false;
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
    bool npcPhysicsEmpty = false;
    std::vector<Tempest::Vec3> npcPhysicsCenters;
    std::vector<Tempest::Vec3> npcPolicyCenters;
    std::vector<Npc*> npcTierChanges, npcPolicyChanges;
    DenseNpcSet npcNearMembers, npcCombat, npcBodyCandidates;
    std::vector<Npc*> npcSpatialOrder, npcBodyCandidatesOrder, animLodPinned;
    bool npcBodyCandidatesDirty = true;
    static bool npcSimulationFixtureActive();
    static bool isFrozenWorld();
    void noteNpcTierChange(Npc& npc);
    void noteNpcPolicyChange(Npc& npc);
    void clearNpcTierChanges();
    void clearNpcPolicyChanges();
    void clearNpcTrackingSets();
    void removeNpcFromTrackingSets(Npc& npc);
    void syncDeferredCell(uint32_t poolIdx);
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
    bool           mustUpdateAnimation(const Npc& npc, bool allowSettledFurniture=false) const;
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
    friend struct WorldNpcCellsContract;
    friend struct WorldNpcIdContract;
    friend struct WorldDeadNpcsContract;
    friend struct WorldMobsiIdContract;
    friend struct WorldItmIdContract;
    friend struct WorldMobStateContract;
    friend struct WorldItemRemovedContract;
    friend struct WorldPlacedItemsLoadContract;
    friend struct WorldTakeItemContract;
    friend struct InteractiveLoadContract;
    friend struct SpaceIndexContract;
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
      bool                    neighbour = false;
      bool                    addon = false;
      bool                    matches(const PlacedObject& obj) const {
        return neighbour==obj.fromNeighbour() && addon==obj.fromAddon();
        }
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
    bool                               hasNeighbourObjects = false;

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
    struct ChestPlacementIndex final {
      struct Bucket final {
        Interactive* rep   = nullptr;
        uint32_t     count = 0;
        };

      std::unordered_map<std::string, Bucket, MobStateIndex::TransparentHash, std::equal_to<>> byPlacement;
      size_t indexedCount = 0;
      bool   dirty        = false;

      void clear() noexcept;
      void onAdd(Interactive* obj);
      void rebuild(const std::vector<Interactive*>& mobs);
      };
    ChestPlacementIndex                chestPlacementIndex;
    struct InteractivesByTagIndex final {
      static constexpr size_t SmallThreshold = 64;
      struct Bucket final {
        Interactive* rep   = nullptr;
        uint32_t     count = 0;
        };

      std::unordered_map<std::string, Bucket, MobStateIndex::TransparentHash, std::equal_to<>> byTag;
      size_t indexedCount = 0;
      bool   dirty        = true;

      void clear() noexcept;
      void invalidate() noexcept { dirty = true; }
      void onAdd(Interactive* obj);
      void onRemove(Interactive* obj, const std::vector<Interactive*>& mobs);
      void rebuild(const std::vector<Interactive*>& mobs);
      };
    InteractivesByTagIndex             interactivesByTag;
    struct NpcInstanceIndex final {
      static constexpr size_t MaxIncrementalShift = 64;
      struct Bucket final {
        Npc*              first = nullptr;
        std::vector<Npc*> extra;
        };

      std::unordered_map<uint32_t, Bucket> bySymbol;
      size_t indexedCount = 0;
      bool   dirty        = true;

      void clear() noexcept;
      void invalidate() noexcept { dirty = true; }
      void onAppend(uint32_t sym, Npc* npc);
      void onPopTail(uint32_t sym, const Npc* npc);
      void onErase(uint32_t sym, const Npc* npc);
      void rebuild(const std::vector<std::unique_ptr<Npc>>& arr);
      Npc* find(uint32_t sym, size_t n) const noexcept;
      };
    NpcInstanceIndex                   npcInstanceIndex;
    struct ItemInstanceIndex final {
      static constexpr size_t MaxIncrementalShift = 64;
      struct Bucket final {
        Item*              first = nullptr;
        std::vector<Item*> extra;
        };

      std::unordered_map<size_t, Bucket> byClass;
      size_t indexedCount = 0;
      bool   dirty        = true;

      void  clear() noexcept;
      void  invalidate() noexcept { dirty = true; }
      void  onAppend(size_t clsId, Item* it);
      void  onSwapPop(size_t removedCls, const Item* removed, size_t swappedCls, Item* swapped);
      void  rebuild(const std::vector<std::unique_ptr<Item>>& arr);
      Item* find(size_t clsId, size_t n) const noexcept;
      };
    ItemInstanceIndex                  itemInstanceIndex;
    struct ContainerIndex final {
      struct AsciiUpperHash final {
        using is_transparent = void;
        size_t operator()(std::string_view sv) const noexcept {
          size_t h = 14695981039346656037ULL;
          for(char c : sv) {
            h ^= static_cast<unsigned char>(GothicText::asciiUpper(c));
            h *= 1099511628211ULL;
            }
          return h;
          }
        size_t operator()(const std::string& s) const noexcept { return (*this)(std::string_view(s)); }
        size_t operator()(const char* s) const noexcept { return (*this)(std::string_view(s)); }
        };
      struct AsciiUpperEqual final {
        using is_transparent = void;
        bool operator()(std::string_view a, std::string_view b) const noexcept {
          if(a.size() != b.size())
            return false;
          for(size_t i = 0; i < a.size(); ++i)
            if(GothicText::asciiUpper(a[i]) != GothicText::asciiUpper(b[i]))
              return false;
          return true;
          }
        };
      struct UnownedKdNode final {
        float    x   = 0.f;
        float    y   = 0.f;
        float    z   = 0.f;
        uint32_t idx = 0;
        };

      std::unordered_map<std::string, Interactive*, AsciiUpperHash, AsciiUpperEqual>               byAddress;
      std::unordered_map<std::string, std::vector<Interactive*>, MobStateIndex::TransparentHash, std::equal_to<>> byOwner;
      std::unordered_map<const Interactive*, uint32_t>                                              orderByPtr;
      std::vector<Interactive*>                                                                     withKey;
      std::vector<Interactive*>                                                                     unowned;
      std::vector<UnownedKdNode>                                                                    unownedKd;
      size_t indexedCount = 0;
      bool   dirty        = true;

      void clear() noexcept;
      void invalidate() noexcept { dirty = true; }
      void rebuild(const std::vector<Interactive*>& mobs);
      };
    ContainerIndex                     containerIndex;
    ContainerQueryProbe*               containerQueryProbe = nullptr;
    void                               ensureContainerIndex();
    struct HasItemsProbe final {
      uint64_t calls       = 0;
      uint64_t visited     = 0;
      uint64_t indexBuilds = 0;
      };
    HasItemsProbe*                     hasItemsProbe       = nullptr;
    bool                               hasItemsIndexBypass = false;
    InteractionIndex                   interactions;
    void ensureInteractionsIndex();
    template<class Fn>
    void nearbyInteractions(const Tempest::Vec3& p,float radius,Fn&& visit) {
      ensureInteractionsIndex();
      interactions.findTargets(p,radius,std::forward<Fn>(visit));
      }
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

    struct NpcPtrIndex final {
      static constexpr size_t   SmallThreshold = 64;
      static constexpr uint32_t EmptySlot      = uint32_t(-1);

      struct Entry final {
        const Npc* ptr  = nullptr;
        uint32_t   slot = EmptySlot;
        };

      std::vector<Entry> slots;
      size_t             count = 0;
      bool               dirty = true;

      void invalidate() noexcept { dirty = true; }
      void clear() noexcept {
        slots.clear();
        count = 0;
        dirty = true;
        }

      static size_t hashPtr(const Npc* p) noexcept {
        uint64_t x = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(p));
        x ^= x >> 33;
        x *= 0xff51afd7ed558ccdULL;
        x ^= x >> 33;
        x *= 0xc4ceb9fe1a85ec53ULL;
        x ^= x >> 33;
        return static_cast<size_t>(x);
        }

      static size_t capacityFor(size_t n) noexcept {
        size_t cap = 128;
        while(cap * 2u < n * 3u)
          cap <<= 1;
        return cap;
        }

      void rehash(size_t newCap) {
        std::vector<Entry> next(newCap);
        const size_t mask = newCap - 1u;
        for(const auto& e : slots) {
          if(e.ptr == nullptr)
            continue;
          size_t s = hashPtr(e.ptr) & mask;
          while(next[s].ptr != nullptr)
            s = (s + 1u) & mask;
          next[s] = e;
          }
        slots.swap(next);
        }

      template<class Extract>
      void rebuild(size_t n, Extract&& getPtr) {
        assert(n < size_t(EmptySlot));
        if(n <= SmallThreshold) {
          slots.clear();
          count = 0;
          dirty = false;
          return;
          }
        const size_t cap = capacityFor(n);
        slots.assign(cap, Entry{});
        const size_t mask = cap - 1u;
        size_t inserted = 0;
        for(size_t i = 0; i < n; ++i) {
          const Npc* p = getPtr(i);
          if(p == nullptr)
            continue;
          size_t s = hashPtr(p) & mask;
          while(slots[s].ptr != nullptr && slots[s].ptr != p)
            s = (s + 1u) & mask;
          if(slots[s].ptr == nullptr) {
            slots[s] = Entry{p, static_cast<uint32_t>(i)};
            ++inserted;
            }
          }
        count = inserted;
        dirty = false;
        }

      void insert(const Npc* p, uint32_t slot, size_t newSize) {
        if(dirty || p == nullptr)
          return;
        if(newSize <= SmallThreshold) {
          if(!slots.empty()) {
            slots.clear();
            count = 0;
            }
          return;
          }
        if(slots.empty()) {
          dirty = true;
          return;
          }
        if((count + 1u) * 3u > slots.size() * 2u)
          rehash(slots.size() * 2u);
        const size_t mask = slots.size() - 1u;
        size_t s = hashPtr(p) & mask;
        while(slots[s].ptr != nullptr) {
          if(slots[s].ptr == p) {
            slots[s].slot = slot;
            return;
            }
          s = (s + 1u) & mask;
          }
        slots[s] = Entry{p, slot};
        ++count;
        }

      bool erase(const Npc* p, size_t newSize) noexcept {
        if(dirty || slots.empty() || p == nullptr)
          return false;
        const size_t mask = slots.size() - 1u;
        size_t pos = hashPtr(p) & mask;
        for(;;) {
          const Npc* cur = slots[pos].ptr;
          if(cur == nullptr)
            return false;
          if(cur == p)
            break;
          pos = (pos + 1u) & mask;
          }
        // Backward-shift deletion preserves open-addressing probe chains with zero tombstones.
        size_t hole = pos;
        size_t cur  = (hole + 1u) & mask;
        while(slots[cur].ptr != nullptr) {
          const size_t home = hashPtr(slots[cur].ptr) & mask;
          if(((hole - home) & mask) < ((cur - home) & mask)) {
            slots[hole] = slots[cur];
            hole = cur;
            }
          cur = (cur + 1u) & mask;
          }
        slots[hole] = Entry{};
        --count;
        if(newSize <= SmallThreshold) {
          slots.clear();
          count = 0;
          }
        return true;
        }

      void updateSlot(const Npc* p, uint32_t newSlot) noexcept {
        if(dirty || slots.empty() || p == nullptr)
          return;
        const size_t mask = slots.size() - 1u;
        size_t s = hashPtr(p) & mask;
        for(;;) {
          Entry& cur = slots[s];
          if(cur.ptr == p) {
            cur.slot = newSlot;
            return;
            }
          if(cur.ptr == nullptr)
            return;
          s = (s + 1u) & mask;
          }
        }

      uint32_t find(const Npc* p) const noexcept {
        if(p == nullptr || slots.empty())
          return EmptySlot;
        const size_t mask = slots.size() - 1u;
        size_t s = hashPtr(p) & mask;
        for(;;) {
          const Entry& cur = slots[s];
          if(cur.ptr == p)
            return cur.slot;
          if(cur.ptr == nullptr)
            return EmptySlot;
          s = (s + 1u) & mask;
          }
        }

      uint32_t findProbed(const Npc* p, uint64_t& visited) const noexcept {
        if(p == nullptr || slots.empty())
          return EmptySlot;
        const size_t mask = slots.size() - 1u;
        size_t s = hashPtr(p) & mask;
        for(;;) {
          ++visited;
          const Entry& cur = slots[s];
          if(cur.ptr == p)
            return cur.slot;
          if(cur.ptr == nullptr)
            return EmptySlot;
          s = (s + 1u) & mask;
          }
        }

      bool contains(const Npc* p) const noexcept {
        return find(p) != EmptySlot;
        }
      };

    mutable NpcPtrIndex                npcValidSet;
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
    mutable std::vector<Npc*>          deadNpcArr;
    mutable bool                       deadNpcOrderDirty = false;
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
    mutable bool                       npcIdIndexBypass   = false;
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
    struct ItmIdProbe final {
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
    mutable ItmIdProbe*                itmIdProbe                = nullptr;
    mutable SaveItemRecordIndex*       activeSaveItemRecordIndex = nullptr;
    mutable bool                       saveItemRecordIndexBypass = false;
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

    using NearestQueryProbe = ::NearestQueryProbe;
    mutable NearNpcSpatial             nearSpatial;
    mutable bool                       nearSpatialDirty  = true;
    mutable NearestQueryProbe*         nearestQueryProbe = nullptr;
    const NearNpcSpatial&              nearNpcSpatial() const;
    void                               noteNearSpatialMoved(const Npc& npc) noexcept;
    bool                               hasDeadNpcs() const noexcept { return !deadNpcArr.empty(); }
    NearestQueryProbe*                 nearestQueryProbePtr() const noexcept { return nearestQueryProbe; }

    std::vector<std::unique_ptr<Npc>>  npcArr;
    std::vector<std::unique_ptr<Npc>>  npcInvalid; // dead or invalid TA
    std::vector<std::unique_ptr<Npc>>  npcRemoved; // removed, but may have a dangling references in game
    std::vector<Npc*>                  npcNear;
    uint32_t                           npcNearIterDepth = 0;
    std::vector<Npc*>                  npcNearPendingErase;
    struct NpcNearIterGuard final {
      WorldObjects& self;
      explicit NpcNearIterGuard(WorldObjects& self) noexcept : self(self) {
        ++self.npcNearIterDepth;
        }
      ~NpcNearIterGuard() noexcept {
        if(--self.npcNearIterDepth==0 && !self.npcNearPendingErase.empty())
          self.flushPendingNpcNearErase();
        }
      NpcNearIterGuard(const NpcNearIterGuard&) = delete;
      NpcNearIterGuard& operator=(const NpcNearIterGuard&) = delete;
      };
    bool isPendingNpcNearErase(const Npc* ptr) const noexcept {
      return !npcNearPendingErase.empty() &&
             std::find(npcNearPendingErase.begin(),npcNearPendingErase.end(),ptr)!=npcNearPendingErase.end();
      }
    void flushPendingNpcNearErase() noexcept;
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
    bool                              inNpcPhysicsRange(const Tempest::Vec3& position) const;
    void                              updateSimTiers(bool beforeTick);
    void                              updateSimTiers(bool beforeTick, bool physics);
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
    // the walks and far fights one move of the camera ends; kept for their memory
    struct InterestEnd { uint64_t due, tie; Npc* npc; };
    std::vector<InterestEnd>          interestEnds;
    uint64_t                          simTickClock = 0; // the sum of the dt the loop handed out (not dtPlayer)
    float                             npcPolicyDistance2(const Tempest::Vec3& position) const;
    void                              updateNpcPolicies(const Npc* player, const Tempest::Vec3& position);

    std::vector<SignalReceiver*>      triggers;
    std::vector<uint32_t>              triggersTk, triggersDef, moverIds;
    std::vector<uint32_t>              tickingTriggers;
    std::vector<PerceptionMsg>         sndPerc;
    // the lists a tick works through while new entries gather in the ones above; kept for their memory
    std::vector<PerceptionMsg>         passivePerc;
    std::vector<uint32_t>              triggersDefRun;
    CsCamera*                          currentCsCamera = nullptr;

    template<class T>
    auto findObj(T &src, const Npc &pl, const SearchOpt& opt) -> typename std::remove_reference<decltype(src[0])>::type;

    template<class T>
    bool testObj(T &src, const Npc &pl, const SearchOpt& opt);
    template<class T>
    bool testObj(T &src, const Npc &pl, const SearchOpt& opt, float& rlen);

    void             setMobState(std::string_view scheme, int32_t st, bool neighbour, bool addon=false);
    void             periodicPerceptionProcess(Npc& npc);
    void             passivePerceptionProcess(PerceptionMsg& msg, Npc& npc);

    void             tickNear(uint64_t dt);
    void             tickTriggers(uint64_t dt);
    static bool      isTargetedBy(Npc& npc,Npc& by);
  };
