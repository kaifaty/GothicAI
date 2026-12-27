#pragma once

#include <Tempest/Matrix4x4>
#include "asset/worldtypes.h"

#include <atomic>
#include <memory>
#include <optional>

#include "graphics/mesh/animationsolver.h"
#include "graphics/mesh/animationinteractive.h"
#include "graphics/objvisual.h"
#include "world/triggers/abstracttrigger.h"
#include "game/inventory.h"
#include "modkit/entityid.h"
#include "utils/keycodec.h"
#include "placedobject.h"
#include "animationsound.h"

class Npc;
class World;
class Trigger;
struct HeroDeed;
struct InteractiveLoadContract;

class Interactive : public PlacedObject, public AnimationSound, public AnimationInteractive {
  public:
    Interactive(const WorldEntities::SceneEntry* parent, World& world, const WorldEntities::SceneEntry& vob, Flags flags);
    ~Interactive() override;

    void                load(Serialize& fin) override;
    void                save(Serialize& fout) const override;
    void                postValidate();

    void                drawVobBox(DbgPainter& p) const;
    void                drawVobRay(DbgPainter& p, const Npc& npc) const;

    void                resetPositionToTA(int32_t state);
    void                updateAnimation(uint64_t dt);
    void                tick(uint64_t dt);
    void                onKeyInput(KeyCodec::Action act);

    std::string_view    tag() const;
    std::string_view    focusName() const;
    bool                checkMobName(std::string_view dest) const;
    std::string_view    ownerName() const;
    std::string_view    ownerGuildName() const { return ownerGuild; }
    std::shared_ptr<HeroDeed> heroUseDeed() const { return useDeed; }
    void                setHeroUseDeed(std::shared_ptr<HeroDeed> deed) { useDeed = std::move(deed); }

    bool                overrideFocus() const;

    Tempest::Vec3       displayPosition() const;
    std::string_view    displayName() const;

    auto                bBox() const -> const Tempest::Vec3*;

    int32_t             stateId() const { return use.state; }
    // Parked by the idle state machine: the world's tick walk skips it until a mutator wakes it.
    bool                isParked() const { return !animChanged && parked.load(std::memory_order_relaxed); }
    bool                isAnimStatic() const { return animStatic.load(std::memory_order_relaxed); }
    uint32_t            zenId() const { return runtimeHandle; }
    modkit::EntityId    entityId() const { return entId; }
    void                setEntityId(modkit::EntityId id) { entId = id; }
    const ObjVisual&    objVisual() const { return visual; }
    int32_t             stateCount() const { return stateNum; }
    bool                setMobState(std::string_view scheme,int32_t st) override;
    bool                applyMobStateSelf(int32_t st);
    void                collectMobStateReceivers(std::vector<Interactive*>& interactives,
                                                 std::vector<StaticObj*>& animatedStatics) override;
    void                emitTriggerEvent(TriggerEvent::Type type) const;
    void                emitSoundEffect(std::string_view sound, float range, bool freeSlot) override;
    std::string_view    schemeName() const;
    std::string_view    cachedSchemeNameQuiet() const;
    void                refreshSchemeCache();
    std::string_view    posSchemeName() const;

    bool                isContainer() const;
    bool                isDoor() const;
    bool                isTrueDoor(const Npc& npc) const;
    bool                isLadder() const;
    std::string_view    pickLockCode() const { return containerLock ? std::string_view(containerLock->pickLockStr) : std::string_view{}; }
    void                setAsCracked(bool c) { use.isLockCracked = c; }
    bool                isCracked() const { return use.isLockCracked; }
    bool                needToLockpick(const Npc& pl) const;
    // ai_bridge (npc chests): the name in the world, whether it is locked now, and the key's instance
    std::string_view    vobNameStr() const { return vobName; }
    std::string         chestAddress() const;
    std::string_view    modMobId() const;
    bool                isLocked() const { return use.locked && !use.isLockCracked; }
    std::string_view    keyName() const { return containerLock ? std::string_view(containerLock->keyInstance) : std::string_view{}; }
    std::string_view    startItems() const { return containerLock ? std::string_view(containerLock->startContents) : std::string_view{}; }  // "ItMi_Gold:29,ItRw_Arrow:15"

    Inventory&          inventory();
    const Inventory&    inventory() const;
    void                setSlotItem(ItemView&& itm, std::string_view slot);

    uint32_t            stateMask() const;

    bool                canSeeNpc(const Npc &npc, bool freeLos) const;
    Tempest::Vec3       nearestPoint(const Npc& to) const;
    std::string_view    useItem() const { return useWithItem; }  // the item one needs in hand to use it, or none

    bool                isAvailable() const;
    bool                isStaticState() const;
    bool                hasSettledUser(const Npc& npc) const;
    bool                isDetachState(const Npc& npc) const;
    bool                canQuitAtState(const Npc& npc, int32_t state) const;
    void                prepareInteractionFloor();
    bool                attach(Npc& npc);
    bool                detach(Npc& npc, bool quick);
    bool                isAttached(const Npc& to);
    size_t              userCount() const;

    auto                animNpc(const AnimationSolver &solver, Anim t) const -> const Animation::Sequence* override;
    void                marchInteractives(DbgPainter& p) const;

  protected:
    enum Phase : uint8_t {
      NotStarted = 0,
      Started    = 1,
      Quit       = 2,
      };

    struct Pos final {
      std::string         name;
      Npc*                user       = nullptr;
      Phase               started    = NotStarted;
      bool                attachMode = false;
      size_t              nodeId     = 0;

      struct Support {
        Tempest::Vec3 anchor;
        float         floorY;
        };
      std::optional<Support> support;

      std::string_view    posTag() const;
      bool                isAttachPoint() const;
      bool                isDistPos() const;
      };

    Tempest::Vec3       nodePosition(const Npc* npc, const Pos &to) const;
    Tempest::Matrix4x4  nodeTranform(const Npc* npc, const Pos &to) const;
    Tempest::Matrix4x4  mapBone(std::string_view nodeName) const;

    void                moveEvent() override;
    float               extendedSearchRadius() const override;
    virtual void        onStateChanged(){}

  private:
    struct ContainerLockState final {
      std::string keyInstance;
      std::string pickLockStr;
      Inventory   invent;
      std::string chestPlacement;
      std::string startContents;  // what the world's data put in it at the start (not saved: from the ZEN)
      bool        sharedPlacement = false;
      };

    ContainerLockState& ensureContainerLock();
    void                setVisual(const WorldEntities::SceneEntry& vob);
    void                invokeStateFunc(Npc &npc);
    void                implTick(Pos &p);
    void                implQuitInteract(Pos &p);
    bool                setPos(Npc& npc, const Tempest::Vec3& pos);
    void                setDir(Npc& npc,const Tempest::Matrix4x4& mt);
    bool                attach(Npc& npc,Pos& to);
    void                implAddItem(std::string_view name);
    void                autoDetachNpc();
    void                implChState(bool next);
    bool                checkUseConditions(Npc& npc);
    void                wake();

    auto                setAnim(Anim t) -> const Animation::Sequence*;
    bool                setAnim(Npc* npc, Anim dir);
    void                setState(int st);

    template<class P, class Inter>
    static P*           findNearest(Inter& in, const Npc& to);

    const Pos*          findNearest(const Npc& to) const;
    Pos*                findNearest(const Npc& to);
    const Pos*          findFreePos() const;
    Pos*                findFreePos();
    float               qDistTo(const Npc &npc, const Pos &to) const;

    std::string         vobName;
    std::string         focName;
    std::string         mdlVisual;
    Tempest::Vec3       bbox[2]={};
    std::string         owner;
    std::string         ownerGuild;
    std::shared_ptr<HeroDeed> useDeed;
    bool                focOver=false;
    bool                showVisual=true;
    bool                rewind = false;
    Tempest::Vec3       displayOffset;
    // oCMobInter / oCMobLadder
    int                 stateNum=0;
    int                 stepsCount = 0;
    std::string         triggerTarget;
    std::string         useWithItem;
    std::string         conditionFunc;
    std::string         onStateFunc;
    // oCMobContainer / locked oCMobDoor (lazy: null for chairs, benches, beds, anvils, ladders, unlocked doors)
    std::unique_ptr<ContainerLockState> containerLock;

    WorldEntities::Mechanism* logic=nullptr;
    WorldEntities::UseState localUse;
    WorldEntities::UseState& use;
    bool                animChanged   = false;
    // Idle parking (OPENGOTHIC_INTERACTIVE_LOD): set by tick at rest, cleared by every mutator. A worker may
    // wake it from an animation event while the main thread walks the tick list, hence atomic.
    std::atomic<bool>   parked{false};
    // Static idle visual (OPENGOTHIC_INTERACTIVE_LOD): parked object with no animated/PFX/SFX pose work.
    std::atomic<bool>   animStatic{false};
    std::atomic<bool>   inActiveTick{false};
    std::atomic<bool>   inActiveAnim{false};
    uint32_t            interactiveOrderIndex = 0;
    mutable std::atomic<uint32_t> cachedStateMask{uint32_t(-1)};

    std::vector<Pos>    attPos;
    ObjVisual           visual;
    modkit::EntityId    entId{};
    std::string         cachedScheme;
    uint64_t            cachedSchemeRev = 0;
  friend class WorldObjects;
  friend struct WorldMobsiIdContract;
  friend struct WorldMobStateContract;
  friend struct MobReservationsContract;
  friend struct InteractiveLoadContract;
  };
