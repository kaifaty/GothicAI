#pragma once

#include "sceneinstance.h"
#include "resourcetypes.h"

#include <Tempest/VertexBuffer>
#include <Tempest/IndexBuffer>
#include <Tempest/Matrix4x4>
#include <random>
#include <string>
#include <string_view>
#include <functional>
#include <future>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_map>

#include "worlddata.h"
#include "worldbase.h"
#include "graphics/mesh/animation.h"
#include "clothworld.h"
#include "blooddecalsource.h"
#include "physics/physicshost.h"

#include "graphics/foliageactors.h"
#include "graphics/lightgroup.h"
#include "graphics/meshobjects.h"
#include "graphics/itemview.h"
#include "game/guildtraits.h"
#include "game/gametime.h"
#include "game/rpgvocabulary.h"
#include "modkit/entityid.h"
#include "world/actorcomponents.h"
#include "physics/dynamicworldtypes.h"
#include "world/objects/npc_tables.h"
#include "world/objects/npcroutinetable.h"
#include "animationlod.h"
#include "mechanism.h"
#include "mobreservations.h"
#include "npcsimtier.h"
#include "objects/placedobject.h"
#include "simeventbus.h"
#include "simscheduler.h"
#include "statuseffects.h"
#include "worldsound.h"
#include "waypoint.h"
#include "wayheights.h"
#include "waypath.h"
#include "portalrooms.h"
#include "chunkresidency.h"
#include "bodytraces.h"
#include "bloodstains.h"

// Session-local controller slots. Zero has no authority.
enum class PlayerId : uint32_t { Local = 1 };

class AiOuputPipe;
class GameRules;
class GameSession;
class Bullet;
class CsCamera;
class CollisionZone;
class DbgPainter;
class MoveTrigger;
class SaveArchive;
class SceneComponents;
class SignalReceiver;
class WorldObjects;
struct NearNpcSpatial;
struct NearestQueryProbe;
struct WorldPlacedItem;
struct WorldPhysicsDigest;
namespace WorldEntities { class ComponentStream; class Simulation; class StaticObjects; }
struct RegionalSave;
class Focus;
class WayMatrix;
class VisualFx;
class GlobalEffects;
class ParticleFx;
class Interactive;
class GlobalFx;
class WorldView;
class AttachmentGroup;
class ClothVisual;
class MdlVisual;
class SocietyProjection;
class ResidentDistrict;
struct PhysicsNoise;
struct WorldNpcIdContract;
struct WorldDeadNpcsContract;
struct WorldMobsiIdContract;
struct WorldItmIdContract;
struct WorldItemRemovedContract;
struct WorldTakeItemContract;
struct SpaceIndexContract;
struct TerrainDemand;
struct HeroDeed;
struct ItemRecord;
struct FocusRecord;
namespace modkit {
class ContentRegistry;
class ModHost;
struct QuestRuntimeState;
struct WaterOverrideState;
}

struct ContainerQueryProbe final {
  uint64_t findCalls       = 0;
  uint64_t indexBuilds     = 0;
  uint64_t ownerLookups    = 0;
  uint64_t keyedScans      = 0;
  uint64_t unownedKdVisits = 0;
  uint64_t unownedHits     = 0;
  };

class World final : public ClothWorld, public BloodDecalSource, public PhysicsHost {
  public:
    static TerrainDemand terrainDemand(const Tempest::Vec3& position,float reachCm,float speedCmSec,
                                       float leadSeconds,float maxStepCm);
    std::optional<Tempest::Vec3> predictArrival(const Tempest::Vec3& position,const Tempest::Vec3& delta,
                                                uint64_t elapsedMs) const;
    void setOriginalClothVisible(bool visible) override;
    PhysicsHost::PhysicalSpell physicalSpell(int32_t spellId) const override;
    std::weak_ptr<void> npcHandle(Npc& npc) const override;
    Npc* resolveNpc(const std::shared_ptr<void>& handle) const override;
    std::string npcTraceName(const Npc& npc) const override;
    std::string_view npcSymbolName(const Npc* npc) const override;
    Tempest::Vec3 npcPosition(const Npc& npc) const override;
    uint64_t npcTickCount(const Npc& npc) const override;
    bool npcUsesSimplifiedMovement(const Npc& npc) const override;
    uint32_t npcCreationSeq(const Npc& npc) const override;
    void finishNpcSupport(Npc& npc, uint64_t dt) override;
    bool npcBodySinks(const Npc& npc) const override;
    ItemMaterial itemMaterial(const Item& item) const override;
    std::string_view itemVisual(const Item& item) const override;
    bool isPlacedItem(const Item& item) const override;
    uint32_t placedItemZenId(const Item& item) const override;
    void setPhysicsMatrix(Item& item, const Tempest::Matrix4x4& matrix) override;
    void setPhysicsDisable(Item& item) override;
    size_t wakeItems(const Tempest::Vec3& min, const Tempest::Vec3& max, std::span<const ItemWakeStroke> way, size_t budget) override;
    void itemHit(Item& item, asset::MaterialGroup material, float impulse, float mass) override;

    // inPfxRange: the visual is in the particles' range; out of it only stops and looped effects come
    void animationPfx(const Animation::MdsParticleEffect& event, MdlVisual& visual, bool inPfxRange);

    void probeMemory(std::string_view stage) const;

    World()=delete;
    World(const World&)=delete;
    World(GameSession& game, GameRules& rules, std::string_view file, bool startup, std::function<void(int)> loadProgress,
          bool allowPair = true, std::shared_ptr<PreparedWorld> prepared = {}, bool allowAddon = true);
    static std::future<std::shared_ptr<PreparedWorld>> prepare(std::string_view file,bool allowPair);
    std::string_view nearbyPortal(const Tempest::Vec3& position,float radius) const;
    ~World();

    void                 createPlayer(std::string_view cls);
    void                 insertPlayer(std::unique_ptr<Npc>&& npc, std::string_view waypoint);
    bool                 assignPlayer(PlayerId id, Npc& npc);
    bool                 releasePlayer(PlayerId id);
    Npc*                 player(PlayerId id) const;
    Npc*                 solePlayer() const {
      if(otherPlayers.empty())
        return npcPlayer;
      return !npcPlayer && otherPlayers.size()==1 ? otherPlayers.begin()->second : nullptr;
      }
    void                 requireSinglePlayer() const;
    void                 postInit();
    void                 addResidentDistrict(const std::filesystem::path& path, double clockRate);
    ResidentDistrict*    residentDistrict() { return residents.get(); }
    void                 startSocietyProjection(double clockRate);
    void                 restoreSocietyProjection(double clockRate, Serialize& archive);
    void                 saveSocietyProjection(Serialize& archive);
    bool                 hasSocietyProjection() const { return societyProjection!=nullptr; }
    bool                 societyHoldsRoutine(const Npc& npc, std::string_view blocker);
    void                 retainDeferredSocietyRoutine(const Npc& npc);
    bool                 societyHoldsRoutineAfterTick(const Npc& npc) const;
    bool                 societyEarlyTickEnabled() const;
    bool                 societyAnimationEnabled() const;
    bool                 societyHoldsAnimation(const Npc& npc, uint64_t leadMs=0) const;
    std::string_view     societyVisibilityBlocker(const Npc& npc) const;
    std::string_view     societyVisibilityBlocker(const Npc& npc, const AnimationLod::View* view) const;
    uint64_t             farIdleViewGeneration() const;
    void                 recordSocietyRoutineExecution(bool skipped);
    void                 recordSocietyEarlyTick(const Npc& npc);
    void                 sleepSocietyNpc(Npc& npc);
    void                 wakeSocietyNpc(Npc& npc);
    void                 noteIdleNpcChange(Npc& npc);
    NpcPerceptionTables&       npcPerceptionTables() noexcept { return npcPerceptionTablesVal; }
    const NpcPerceptionTables& npcPerceptionTables() const noexcept { return npcPerceptionTablesVal; }
    NpcTalentTables&           npcTalentTables() noexcept { return npcTalentTablesVal; }
    const NpcTalentTables&     npcTalentTables() const noexcept { return npcTalentTablesVal; }
    NpcProtectionTables&       npcProtectionTables() noexcept { return npcProtectionTablesVal; }
    const NpcProtectionTables& npcProtectionTables() const noexcept { return npcProtectionTablesVal; }
    NpcRoutineTables&          npcRoutineTables() noexcept { return npcRoutineTablesVal; }
    const NpcRoutineTables&    npcRoutineTables() const noexcept { return npcRoutineTablesVal; }
    uint64_t             npcCadenceClock() const;
    uint64_t             npcAnimationClock() const;
    void                 finishWalkInterval(Npc& npc);
    void                 clearWalkIntervals();
    void                 noteSocietyWalkDispatch(Npc& npc, bool held);
    bool                 persistentSocietyEnabled() const;
    bool                 persistentIdleEnabled() const;
    void                 prepareSocietyTick(uint64_t dt);
    void                 noteNpcCellChange(Npc& npc);
    void                 noteNpcDeferredAnimation(Npc& npc);
    void                 applyWorldItemRefState(Npc& npc, bool want);
    void                 noteNpcRagdoll(Npc& npc, bool active);
    void                 syncDeadNpc(Npc& npc);
    void                 noteNpcRagdollPrepare(Npc& npc);
    void                 removeNpcRagdollPrepare(Npc& npc);
    void                 noteNpcMeleeWindow(Npc& npc, bool active);
    void                 noteNpcInstanceChange(Npc& npc);
    void                 noteNpcCombat(Npc& npc);
    void                 noteInteractiveWake(Interactive& obj);
    void                 noteInteractiveTickActive(Interactive& obj);
    void                 stopFarFight(Npc& npc);
    void                 invalidateNpcTiers();
    void                 updateSocietyInterest();
    std::optional<bool>  stepSocietyRoute(Npc& npc, const WayPoint* destination, uint64_t dt, float destDist);
    std::string_view     name() const override { return wname; }
    double               loadMilliseconds() const { return worldLoadMs; }
    const std::vector<WorldPlacedItem>& placedItemCensus() const;
    WorldPhysicsDigest   physicsDigest() const;
    double               placedItemValidationMilliseconds() const;
    size_t               placedItemsCreatedThisFrame() const;
    const ChunkTable&    chunkTable() const { return chunks; }
    bool                 hasJoinedPass() const override { return passages.oreTrail; }
    bool                 hasJoinedMine() const { return passages.mine; }
    RegionalSave         regionalSave() const;
    // The save and coordinate frame keep name() for the entire visit.
    const WorldRegions*  regionLayout() const { return layout; }
    const WorldRegionLayout::Layout* regionalGraph() const { return packageRegions ? &packageRegions->graph : nullptr; }
    const WorldRegionLayout::Region* packageRegionAt(const Tempest::Vec3& position) const {
      return packageRegions ? packageRegions->at(position.x,position.z) : nullptr;
      }
    Tempest::Vec3        regionOrigin() const {
      return hasJoinedPass() ? WorldRegions::find(name())->origin : Tempest::Vec3{};
      }
    std::string_view     storyWorld() const;
    std::string_view     storyWorldAt(const Tempest::Vec3& position) const;
    bool                 hasJoinedAddon() const { return joinedAddon; }
    bool                 inAddon() const { return storyInAddon; }
    bool                 inNeighbour() const { return storyInNeighbour || storyInAddon; }
    bool                 inAddon(const Tempest::Vec3& pos) const;
    bool                 enterRegion(bool neighbour,bool addon=false);
    std::string          portalTarget(const WorldRegions::Region* destination, std::string_view waypoint) const;
    std::string          regionalTarget(std::string_view target, bool neighbour, bool addon=false) const;
    ChunkResidency*      chunkResidency() const { return residency.get(); }
    void                 adoptComponentThread();
    void                 updateLandscape(const Camera& camera);
    // NPC simulation tiers (world/npcsimtier.h): recomputed every world tick;
    // loading calls updateNpcSimTiers() after the first residency update.
    void                 updateNpcSimTiers();
    bool                 npcPhysicsStreaming() const;
    bool                 hasPlayers() const { return npcPlayer || !otherPlayers.empty(); }
    bool                 emptyPhysicsWindow() const;
    bool                 inPlayerPhysicsRange(const Tempest::Vec3& position) const;
    void                 prepareTeleport(const WayPoint& to, int32_t mana);
    void                 cancelTeleport();
    bool                 teleportPlayer(const WayPoint& to, bool spell=false);
    void                 spentTeleportScroll(std::string_view symbol);
    bool                 returningFromTeleport() const { return transfer.phase==Transfer::Returning; }
    bool                 teleporting() const { return transfer.travelling(); }
    bool                 inTransit(modkit::EntityId actor) const { return teleporting() && transfer.owns(actor); }
    bool                 canTeleportImmediately(const Tempest::Vec3& at);
    Tempest::Vec3        physicsFocus() const;
    const NpcSimTiers::Stats& npcSimTierStats() const;
    void noteGraphFpLoadResolution();
    void noteNpcGraphFallback(bool ground);
    bool                 landscapeReady() const;

    void                 load(Serialize& fin );
    void                 save(Serialize& fout);

    uint32_t             npcId(const Npc* ptr) const;
    Npc*                 npcById(uint32_t id);
    uint32_t             npcCount() const;
    // Load probe: one line per NPC after a fresh start's placement (game/gamescript_startupfloor.h).
    void                 logStartupFloorDigest();
    Npc*                 npcForRagdoll(const Ragdoll* body);
    bool                 stickArrow(ItemView&& arrow, const Tempest::Matrix4x4& worldMatrix,
                                    std::string_view visual = {},
                                    std::shared_ptr<const DynamicWorldTypes::MovableVobPose> movable = {},
                                    const Npc* culprit = nullptr, const Tempest::Vec3* sightPoint = nullptr,
                                    std::string_view surface = "unknown");
    size_t               stuckArrowCount() const { return stuckArrows.size(); }
    bool                 stuckArrowTransform(size_t index, Tempest::Matrix4x4& out) const;
    const ItemView*      stuckArrowView(size_t index) const { return index<stuckArrows.size() ? &stuckArrows[index].mesh : nullptr; }
    bool                 stuckArrowAttachment(size_t index, uint32_t& zenId, Tempest::Matrix4x4& local) const;
    struct PhysicsTrace {
      std::string id, kind, name;
      Tempest::Vec3 position;
      std::array<Tempest::Vec3,6> sightPoints;
      int64_t appearedAt = -1; // game minutes; -1 for traces from legacy saves
      std::string culprit; // engine truth: never serialize this field to the AI bridge
      std::string npc;     // a body: the dead one's instance symbol, as npc_view's look names it
      };
    // `viewer` (with `range`, cm): body rows farther from it are not built; the rows that are
    // built do not change. Without it, every trace of the world.
    std::vector<PhysicsTrace> physicsTraces(const Tempest::Vec3* viewer = nullptr, float range = 0) const;

    // Bodies (physics stage 8, step 4b; world/bodytraces.h holds the rules).
    int64_t              gameMinute() const;                  // minutes since the first day began
    uint32_t             allocBodyTraceId() { return nextBodyTraceId++; }
    std::string          bodyTraceId(const Npc& body) const;  // "<world>:body:<n>"
    std::array<Tempest::Vec3,6> bodySightPoints(const Npc& body) const;
    bool                 heroSeesBody(const Npc& hero, const Npc& body) const;
    bool                 isStoryNpcType(int32_t type) const;
    BodyTraces::Body     bodyRule(const Npc& body, const Npc* hero) const; // all but heroSees

    // Blood (physics stage 8, step 4c; world/bloodstains.h holds the rules). [GAME] blood=0:
    // addBloodStain adds nothing, bloodStains() is empty and there are no `blood` traces.
    uint32_t             addBloodStain(BloodStains::Stain stain); // its id; 0: blood is off
    const std::vector<BloodStains::Stain>& bloodStains() const override;
    int64_t bloodTime() const override { return time().toInt(); }
    float                rainIntensity() const { return weatherRain; }
    bool                 isRaining() const { return weatherRain > 0.01f; }
    void                 setRain(float intensity) { weatherRain = std::clamp(intensity, 0.f, 1.f); }
    bool                 bodyInWorld(uint32_t bodyTraceId) const;  // a dead NPC with this body trace id
    bool                 bodyTraceInWorld(uint32_t bodyTraceId) const; // ... and it is reported as a body trace
    std::string          bloodTraceId(uint32_t stainId) const;     // "<world>:blood:<n>"
    // On the ground below `near` (Marvin and bridge `blood`, benches): surface, normal and indoor
    // from the world; 0 when blood is off or there is no ground.
    uint32_t             placeBloodStain(const Tempest::Vec3& near, BloodStains::Kind kind, float radiusCm,
                                         uint32_t bodyId = 0);

    uint32_t             mobsiId(const Interactive* ptr) const;
    Interactive*         mobsiById(uint32_t id);
    Interactive*                     findContainerByAddress(std::string_view address);
    const std::vector<Interactive*>& containersByOwner(std::string_view ownerExactUpper);
    const std::vector<Interactive*>& keyedContainers();
    void                             forEachUnownedContainerInRadius(const Tempest::Vec3& at, float radius,
                                                                     const std::function<void(Interactive&)>& visit);
    uint32_t                         containerOrder(const Interactive* ptr);
    void                             invalidateContainerIndex();
    void                             setContainerQueryProbe(ContainerQueryProbe* probe) noexcept;

    class SaveItemRecordIndexScope;

    uint32_t             itmId(const Item* ptr) const;
    uint32_t             itmId(const void* ptr) const;
    uint32_t             itmId(std::nullptr_t) const;
    Item*                itmById(uint32_t id);

    modkit::EntityId     allocEntityId();
    void                 observeEntityId(modkit::EntityId id);
    modkit::ItemUid      allocItemUid();
    void                 observeItemUid(modkit::ItemUid uid);
    modkit::ContentRegistry&       contentRegistry();
    const modkit::ContentRegistry& contentRegistry() const;
    modkit::ModHost*               modHost();
    const modkit::ModHost*         modHost() const;
    void                           syncModQuest(const modkit::QuestRuntimeState& quest, std::string_view newEntry);
    bool                           setModNpcRoutine(Npc& npc, std::string_view routineName);
    Npc*                 activeActor(modkit::EntityId id) const;
    Npc*                 findNpcByEntityId(modkit::EntityId id) const;
    Interactive*         findInteractiveByEntityId(modkit::EntityId id) const;
    Item*                findItemByEntityId(modkit::EntityId id) const;

    const WayPoint*      findPoint(std::string_view name, bool inexact=true) const;
    const WayPoint*      findWayPoint(std::string_view name) const;
    int                  freePointOrdinal(const WayPoint& point) const;
    const WayPoint*      findFreePointByOrdinal(std::string_view name, int ordinal) const;
    void                 forEachWayPoint(const std::function<void(const WayPoint&)>& f) const;
    const WayPoint*      findWayPoint(const Tempest::Vec3& pos) const;
    const WayPoint*      findWayPoint(const Tempest::Vec3& pos, const std::function<bool(const WayPoint&)>& f) const;
    const WayPoint*      findWayPoint(const Tempest::Vec3& pos, std::string_view name) const;
    size_t               findNearestWayPoints(const Tempest::Vec3& pos, float maxRadius,
                                              NearestWayPoint* out, size_t maxCount) const;

    const WayPoint*      findFreePoint(const Npc& npc, std::string_view name, std::vector<const WayPoint*>* occupied=nullptr) const;
    const WayPoint*      findFreePoint(const Tempest::Vec3& pos, std::string_view name) const;

    const WayPoint*      findNextFreePoint(const Npc& pos, std::string_view name) const;
    const WayPoint*      findNextWayPoint(const Npc &npc) const;
    const WayPoint*      findNextPoint(const WayPoint& pos) const;

    const WayPoint&      startPoint() const;
    const WayPoint&      deadPoint() const;

    void                 detectNpcNear(std::function<void(Npc&)> f);
    const std::vector<Npc*>& npcNearList() const;
    const NearNpcSpatial&    nearNpcSpatial() const;
    bool                     hasDeadNpcs() const noexcept;
    NearestQueryProbe*       nearestQueryProbe() const noexcept;
    void                 onPlacedItemPhysicsEnabled(Item& item);
    void                 onPlacedItemPhysicsDisabled(Item& item);
    void                 onItemPhysicsEnabled(Item& item);
    void                 updateItemIndex(Item& item);
    void                 onItemPhysicsDisabled(Item& item);
    void                 onPlacedItemMoved(Item& item);
    void                 onItemRecordChanged(const Item&);
    void                 detectNpc (const Tempest::Vec3& p, const float r, const std::function<void(Npc&)>& f);
    void                 detectItem(const Tempest::Vec3& p, const float r, const std::function<void(Item&)>& f);
    uint64_t             itemsVersion() const;
    void                 enableCharacterItems(const Tempest::Vec3& p, float r, bool skipPlaced);

    WayPath              wayTo(const Npc& pos,const WayPoint& end) const;
    WayPath              wayTo(const WayPoint& begin, const WayPoint& end) const;
    const WayHeights::Profile& groundProfile(const Tempest::Vec3& from,const Tempest::Vec3& to,
                                             uint32_t guild) const;
    const WayHeights::Profile* tryGroundProfile(const Tempest::Vec3& from,const Tempest::Vec3& to,
                                                   uint32_t guild,std::string* error=nullptr,bool cachedOnly=false) const;

    WorldView*           view()     const { return wview.get();    }
    WorldEntities::Mechanism* mechanism(const WorldEntities::SceneEntry& source);
    WorldEntities::Simulation& components() { return *simulation; }
    WorldEntities::ComponentStream* streamComponents() const { return componentStream.get(); }
    SceneComponents&     scene();
    WorldEntities::StaticObjects* staticObjects() const { return staticParts.get(); }
    WorldSound*          sound()          { return &wsound;        }
    DynamicWorld*        physic()   const override { return wdynamic.get(); }
    GlobalEffects*       globalFx() const { return globFx.get();   }

    GameRules&           rules()    const { return *gameRules; }
    const GuildTraits&   guildTraits() const { return guildKinds; }
    GameSession&         gameSession() const { return game; }

    void                 assignRoomToGuild(std::string_view room, int32_t guildId);
    void                 assignRoomToGuild(std::string_view room, int32_t guildId, bool neighbour, bool addon=false);
    int32_t              guildOfRoom(const Tempest::Vec3& pos);
    int32_t              guildOfRoom(std::string_view portalName,const Tempest::Vec3& pos);
    int32_t              guildOfRoom(std::string_view portalName);

    void                 runEffect(Effect&& e);
    void                 stopEffect(const VisualFx& vfx);

    GlobalFx             addGlobalEffect(std::string_view what, uint64_t len, const std::string* argv, size_t argc);
    MeshObjects::Mesh    addView(std::string_view visual) const;
    MeshObjects::Mesh    addView(std::string_view visual, int32_t headTex, int32_t teetTex, int32_t bodyColor) const;
    MeshObjects::Mesh    addView(const ItemRecord& itm);
    MeshObjects::Mesh    addView(const ProtoMesh* visual);
    MeshObjects::Mesh    addAtachView (const ProtoMesh::Attach& visual, const int32_t version);
    MeshObjects::Mesh    addStaticView(const ProtoMesh* visual, bool staticDraw) override;
    MeshObjects::Mesh    addStaticView(std::string_view visual);
    MeshObjects::Mesh    addDecalView (const asset::VisualDecal& decal);
    LightGroup::Light    addLight(std::string_view preset);
    LightGroup::Light    addLight(const asset::LightPreset& preset);

    void                 updateAnimation(uint64_t dt);
    void                 catchUpAnimation();
    void                 resetPositionToTA(bool restoringWorld = false);

    auto                 takeHero() -> std::unique_ptr<Npc>;
    Npc*                 player() const { return npcPlayer; }
    Npc*                 findNpcByInstance(size_t instance, size_t n = 0);
    Item*                findItemByInstance(size_t instance, size_t n = 0);
    std::string_view     roomAt(const Tempest::Vec3& arr);
    bool                 isIndoor(const Tempest::Vec3& point) const;
    // BSP root bounds: the whole level, independent of landscape streaming.
    auto                 bspBounds() const -> std::pair<Tempest::Vec3,Tempest::Vec3>;

    void                 scaleTime(uint64_t& dt);
    bool                 preparePhysicsStep(uint64_t dt, uint64_t& installed);
    void                 tick(uint64_t dt, uint64_t installed=0);
    uint64_t             tickCount() const override { return tickCountPtr!=nullptr ? *tickCountPtr : implTickCount(); }
    void                 setDayTime(int32_t h,int32_t min);
    gtime                time() const;
    WorldScheduler&           scheduler();
    const WorldScheduler&     scheduler() const;
    SimEventBus&              events();
    const SimEventBus&        events()    const;
    StatusEffectSystem&       statuses();
    const StatusEffectSystem& statuses()  const;
    void                      syncModBindings();
    void                      refreshAiStateStatus();
    void                      syncModBindingsIfNeeded();

    Focus                validateFocus(const Focus& def);
    Focus                findFocus(const Npc& pl, const Focus &def);
    Focus                findFocus(const Focus& def);
    bool                 testFocusNpc(Npc *def);

    void                 triggerOnStart(bool firstTime);
    void                 triggerEvent(const TriggerEvent& e);
    void                 detectMover(const std::function<void(MoveTrigger&)>& f);
    void                 triggerChangeWorld(std::string_view world, std::string_view wayPoint);
    void                 execTriggerEvent(const TriggerEvent& e);
    void                 enableDefTrigger(SignalReceiver& t);
    void                 enableTicks (SignalReceiver& t);
    void                 disableTicks(SignalReceiver& t);
    void                 setCurrentCs(CsCamera* cs);
    CsCamera*            currentCs() const;
    bool                 isCutsceneLock() const;
    void                 enableCollizionZone (CollisionZone& z);
    void                 disableCollizionZone(CollisionZone& z);

    Interactive*         availableMob(const Npc &pl, std::string_view name);
    MobReservations&     mobReservations();
    Interactive*         findInteractive(const Npc& pl);
    void                 setMobRoutine(gtime time, std::string_view scheme, int32_t state);
    void                 setMobRoutine(gtime time, std::string_view scheme, int32_t state, bool neighbour, bool addon=false);

    void                 marchInteractives(DbgPainter& p) const;
    void                 marchPoints      (DbgPainter& p) const;
    void                 marchCsCameras   (DbgPainter& p) const;
    void                 drawVobBoxNpcNear(DbgPainter& p) const;
    void                 drawMeleeShadow  (DbgPainter& p) const;

    AiOuputPipe*         openDlgOuput(Npc &player, Npc &npc);
    void                 aiOutputSound(Npc &player, std::string_view msg);
    bool                 isInDialog() const;

    bool                 isTargeted (Npc& npc);
    Npc*                 addNpc     (std::string_view name, std::string_view     at);
    Npc*                 addNpc     (size_t npcInstance,    std::string_view     at);
    Npc*                 addNpc     (size_t npcInstance,    const Tempest::Vec3& at);
    void                 removeNpc  (Npc& npc);

    Item*                addItem    (size_t itemInstance,   std::string_view     at);
    Item*                addItem    (const WorldEntities::SceneEntry& vob,const WorldEntities::Pickup& pickup);
    Item*                addItem    (size_t itemInstance, const Tempest::Vec3&      pos);
    Item*                addItemDyn (size_t itemInstance, const Tempest::Matrix4x4& pos, size_t owner);
    auto                 takeItem   (Item& it) -> std::unique_ptr<Item>;
    void                 removeItem (Item& it);
    size_t               hasItems(std::string_view tag, size_t itemCls);

    Bullet&              shootBullet(const Item &itmId, const Npc& npc, Npc* target, const Interactive* inter);
    // an arrow aimed by hand: from there, that way (a unit vector), that fast (cm/ms)
    Bullet&              shootArrow(const Item& itm, const Tempest::Vec3& pos, const Tempest::Vec3& dir, float speed);
    // the velocity an arrow, a bolt leaves with to fall onto the target
    static Tempest::Vec3 bulletVelocity(const Tempest::Vec3& from, const Tempest::Vec3& to);
    Bullet&              shootSpell(const Item &itm, const Npc &npc, Npc *target);
    bool                 hasActiveProjectileFrom(const Npc& npc) const;
    void                 applySpellImpact(int32_t spellId, const Tempest::Vec3& point, Npc* caster, Npc* target);
    enum class SpellElement : uint8_t { None, Fire, Ice, Water };
    static SpellElement  classifySpellElement(std::string_view spellTag);
    void                 applySpellElemental(int32_t spellId, const Tempest::Vec3& point, Npc* caster = nullptr);
    void                 applySpellElementalTag(std::string_view spellTag, const Tempest::Vec3& point, Npc* caster = nullptr);
    void                 tickElemental(uint64_t dt);
    static void          registerElementalStatusDefs(StatusEffectSystem& sys);
    void                 elementalActorStatusCounts(uint32_t& outBurning, uint32_t& outChilled) const;
    void                 tickClothGpu(uint64_t dt);
    void                 clearClothGpu();
    struct ClothGpuCapes {
      uint32_t wearers = 0;     // people near the hero, the hero too, in an armor with a cape
      uint32_t live    = 0;     // of them with a simulated one
      bool     hero    = false; // the hero has one
      uint64_t given   = 0;     // capes handed out so far
      };
    ClothGpuCapes        clothGpuCapes() const;
    void                 saveElementalField(SaveArchive& fout) const;
    void                 loadElementalField(SaveArchive& fin);
    void                       hydrateWaterVolumes();
    modkit::WaterOverrideState exportPersistentWaterState(uint32_t ownerTag) const;
    void                       applyWaterOverrides(const modkit::WaterOverrideState& state,
                                                   std::optional<uint32_t> ownerTag = std::nullopt);
    // Stable water-state tags: primary 0, paired mainland 1, addon 2.
    uint32_t                   waterOwnerCount() const { return joinedAddon ? 3u : pairedNeighbourWorld_.empty() ? 1u : 2u; }
    std::string_view           waterOwnerWorld(uint32_t tag) const;
    Tempest::Vec3              waterOwnerShift(uint32_t tag) const;
    uint32_t                   activeRegionOwnerTag() const noexcept { return storyInAddon ? 2u : storyInNeighbour ? 1u : 0u; }
    bool                       hasBodyForOwner(std::string_view id, uint32_t ownerTag) const;
    bool                       hasPortForOwner(std::string_view id, bool isSink, uint32_t ownerTag) const;
    void                 startSpellField(int32_t spellId, const Tempest::Vec3& point, Npc* caster, Npc* target);
    size_t               spellFieldCount() const { return spellFields.size(); }

    void                 sendPassivePerc  (Npc& self, Npc& other, int32_t perc);
    void                 sendPassivePerc  (Npc& self, Npc& other, Npc& victim, int32_t perc, std::shared_ptr<HeroDeed> deed = {});
    void                 sendPassivePerc  (Npc& self, Npc& other, Item& item, int32_t perc, std::shared_ptr<HeroDeed> deed = {});
    void                 sendPassivePerc  (Npc& self, Npc& other, Npc& victim, Item& item, int32_t perc);

    void                 sendImmediatePerc(Npc& self, Npc& other, Npc& victim, int32_t perc);
    void                 sendImmediatePerc(Npc& self, Npc& other, Npc& victim, Item& item, int32_t perc);

    bool                 isInSfxRange(const Tempest::Vec3& pos,float margin=0.f) const;
    bool                 isInPfxRange(const Tempest::Vec3& pos) const;
    // A headless run that stands in for the rendered game: the camera origin the renderer would hand to
    // its particle range after this step. Without it a headless world treats every point as in range.
    void                 setHeadlessViewer(const Tempest::Vec3& pos) { headlessViewer = pos; hasHeadlessViewer = true; }

    void                 addDlgSound(std::string_view s, const Tempest::Vec3& pos, float range, uint64_t &timeLen,
                                     std::shared_ptr<LipSync::Track>* voice = nullptr);

    Sound                addWeaponHitEffect(Npc&         src, const Bullet* srcArrow, Npc&  reciver);
    Sound                addWeaponBlkEffect(ItemMaterial src, ItemMaterial          reciver, const Tempest::Matrix4x4& pos);
    Sound                addLandHitEffect  (ItemMaterial src, asset::MaterialGroup reciver, const Tempest::Matrix4x4& pos);
    void                 emitPhysicsNoise(const PhysicsNoise& noise);

    void                 addTrigger    (SignalReceiver* trigger);
    void                 addInteractive(Interactive* inter);
    void                 addPlacement(const std::shared_ptr<WorldEntities::SceneEntry>& vob, bool startup);
    void                 addStartPoint (const Tempest::Vec3& pos, const Tempest::Vec3& dir, std::string_view name);
    void                 addFreePoint  (const Tempest::Vec3& pos, const Tempest::Vec3& dir, std::string_view name);

    void                 invalidateVobIndex();
    void                 invalidateMobStateIndex();
    std::vector<PlacedObject::AttachmentSnapshot> vobAttachmentSnapshot(uint32_t zenId) const;
    std::vector<PlacedObject::AttachmentSnapshot> vobAttachmentSnapshot(const WorldEntities::Key& key) const;

  private:
    friend class GameSession;
    void saveSnapshot(Serialize& fout);
    friend class WorldObjects;
    void                 forgetPlayer(Npc& npc);
    friend class SocietyProjection;
    friend class AttachmentGroup;
    friend struct WorldDataContract;
    friend struct WorldDeferredAnimContract;
    friend struct WorldNpcCellsContract;
    friend struct WorldNpcIdContract;
    friend struct WorldDeadNpcsContract;
    friend struct WorldMobsiIdContract;
    friend struct WorldItmIdContract;
    friend struct WorldMobStateContract;
    friend struct InteractiveLoadContract;
    friend struct MobReservationsContract;
    friend struct WorldItemRemovedContract;
    friend struct WorldPlacedItemsLoadContract;
    friend struct WorldTakeItemContract;
    friend struct SpaceIndexContract;
    friend struct NpcDefinitionContract;
    friend struct WayHeightsContract;
    friend struct WayMatrixContract;
    friend struct AiBridgePerfContract;
    struct BindComponentsProbe final {
      uint64_t searchSteps   = 0;
      uint64_t indexBuilds   = 0;
      uint64_t mobsiEntries  = 0;
      uint64_t pickupEntries = 0;
      };
    mutable BindComponentsProbe* bindComponentsProbe  = nullptr;
    mutable bool                 bindComponentsBypass = false;
    double               worldLoadMs = 0;
    bool                 textureLoadingPending = true;
    ResourceTypes::TextureStartup textureStartup;
    void pumpComponents();
    void bindComponents(Serialize* saved);

    std::string                           wname;
    GameSession&                          game;
    const uint64_t*                       tickCountPtr = nullptr;
    GameRules*                            gameRules;
    const GuildTraits&                    guildKinds;
    uint64_t                              implTickCount() const;

    struct LevelPortal {
      asset::Aabb bounds;
      const WorldEntities::Mechanism* mechanism;
      bool neighbour;
      };
    std::vector<LevelPortal>              levelPortals;
    std::unique_ptr<WayMatrix>            wmatrix;
    ChunkTable                            chunks;
    std::unique_ptr<const WorldRegionLayout::Catalogue> packageRegions;
    const WorldRegions*                  layout = nullptr;
    WorldRegions::Passages                passages;
    bool                                  storyInNeighbour = false;
    bool                                  visitedNeighbour = false;
    bool                                  joinedAddon = false;
    bool                                  storyInAddon = false;
    bool                                  visitedAddon = false;
    std::unique_ptr<ChunkResidency>        residency;

    struct BspSector final {
      int32_t guild=GuildNone;
      };

    struct BspTreeState final {
      static constexpr uint32_t InvalidSector   = uint32_t(-1);
      static constexpr uint32_t AmbiguousSector = uint32_t(-2);
      std::vector<asset::BspNode>        nodes;
      std::vector<asset::BspSector>      sectors;
      std::vector<std::uint64_t>          leaf_node_indices;
      std::vector<BspSector>              sectorsData;
      std::vector<uint32_t>               leafNodeToSector;
      PortalRooms::Volumes                windRooms;
      void init(WorldData::Data& data);
      void buildBspSectorLookup();
      std::string_view roomAt(const Tempest::Vec3& p) const;
      std::string_view roomAt(const asset::BspNode& node) const;
      BspSector* portalAt(std::string_view tag);
      } bsp, neighbourBsp, addonBsp;

    Npc*                                  npcPlayer=nullptr; // Local view and legacy player()
    bool withinPlayerRange(const Tempest::Vec3& lo,const Tempest::Vec3& hi,float range) const;
    std::span<const TerrainDemand> playerAreas(PlayerId replace={},const Tempest::Vec3& target={});
    std::vector<TerrainDemand>             physicsAreas,forecasts;
    uint64_t                              previousStepMs=0;
    std::unordered_map<Npc*,Tempest::Vec3> lastCoveredPosition;
    std::unordered_map<PlayerId,Npc*>      otherPlayers;

    using Transfer=WorldEntities::ActorTransfer;
    Transfer transfer;
    uint64_t nextTransfer=1;
    void detachTraveller();
    void tickTeleport();
    void saveTeleport(Serialize& out);
    void loadTeleport(Serialize& in);
    bool landingPosition(Tempest::Vec3& point);

    // Owned by this session's active world. Outlives every device owner and adapter.
    std::unique_ptr<WorldEntities::Simulation> simulation;
    std::unique_ptr<WorldEntities::StaticObjects> staticParts;
    std::unique_ptr<DynamicWorld>         wdynamic;
    std::unique_ptr<WorldView>            wview;
    static constexpr float                ActorVolume = 0.08f; // m3 of a character under water
    struct WaterActor {
      uint64_t      id = 0;
      Tempest::Vec3 pos;
      Tempest::Vec3 speed;       // m/s
      bool          wet = false; // the feet are under water
      std::array<float,2> sole = {}; // left and right, over the water, cm
      };
    static constexpr float                ActorMass   = 80.f;  // kg
    static constexpr float                AnkleHeight = 9.f;   // cm, of the foot's bone over the sole
    static constexpr float                WadeDepth   = 60.f;  // cm, a running foot does not rise higher
    std::vector<WaterActor>               waterActors; // those near the camera a frame ago
    uint64_t                              waterActorsTime = 0;
    std::minstd_rand                      waterDrips; // where the next drop falls off a wet character
    Tempest::Vec3                         headlessViewer;
    bool                                  hasHeadlessViewer = false;
    bool                                  placingNpcs = false;
    std::vector<std::unique_ptr<ClothVisual>> clothSurfaces;
    struct ClothGpuLive;
    struct ClothGpuLiveDeleter { void operator()(ClothGpuLive*) const; };
    std::unique_ptr<ClothGpuLive, ClothGpuLiveDeleter> clothGpuLive;
    mutable MeshObjects                  cpuObjects;
    std::unique_ptr<GlobalEffects>        globFx;
    WorldSound                            wsound;
    // The stream releases resident resources before their owners are destroyed.
    std::unique_ptr<WorldEntities::ComponentStream> componentStream;
    std::vector<AttachmentGroup*>         attachments;
    NpcPerceptionTables                   npcPerceptionTablesVal;
    NpcTalentTables                       npcTalentTablesVal;
    NpcProtectionTables                   npcProtectionTablesVal;
    NpcRoutineTables                      npcRoutineTablesVal;
    // NPC destructors can call back into World during WorldObjects teardown.
    // Keep the pointer valid until delete returns, even on constructor unwind.
    struct ObjectStorage final {
      explicit ObjectStorage(World& world);
      ObjectStorage(const ObjectStorage&) = delete;
      ~ObjectStorage();
      WorldObjects* const ptr;
      } objectStorage;
    WorldObjects&       wobj()       noexcept { return *objectStorage.ptr; }
    const WorldObjects& wobj() const noexcept { return *objectStorage.ptr; }
    std::unique_ptr<SocietyProjection>    societyProjection;
    std::unique_ptr<ResidentDistrict>     residents;
    struct StuckArrow {
      ItemView mesh; // with the arrow's effect while it fades (graphics/itemview)
      std::string visual;
      Tempest::Matrix4x4 local;
      std::weak_ptr<const DynamicWorldTypes::MovableVobPose> movable;
      bool attached = false;
      uint64_t traceId = 0;
      int64_t appearedAt = -1;
      std::string culprit, surface = "unknown";
      Tempest::Vec3 sightPoint;
      };
    std::vector<StuckArrow>               stuckArrows;
    std::vector<FoliageActors::Candidate> foliageNear; // the npc's near the bushes, of one updateAnimation
    uint64_t                             nextArrowTraceId = 1;
    uint32_t                             nextBodyTraceId  = 1;
    int64_t                              bodySweepMinute  = -1;
    mutable std::array<int32_t,3>        storyNpcTypes    = BodyTraces::StoryTypes;
    mutable bool                         storyNpcTypesRead = false;
    std::vector<BloodStains::Stain>      blood;
    uint32_t                             nextBloodStainId = 1;
    float                                weatherRain      = 0.f;
    std::string                          pairedNeighbourWorld_;
    Tempest::Vec3                        pairedNeighbourShift_{};
    void                                 saveWaterState(SaveArchive& fout) const;
    void                                 loadWaterState(SaveArchive& fin);
    void                                 sweepBodies();
    void                                 sweepBodiesAt(int64_t now);
    void                                 sweepBloodStains();
    void                                 saveBloodStains(Serialize& fout) const;
    void                                 loadBloodStains(Serialize& fin);
    void                                 saveBodyTraces(Serialize& fout) const;
    void                                 loadBodyTraces(Serialize& fin);
    void                                 saveStuckArrows(Serialize& fout) const;
    void                                 loadStuckArrows(Serialize& fin);
    void                                 updateStuckArrows(uint64_t dt = 0);
    struct SpellField {
      Tempest::Vec3 center;
      Npc* caster = nullptr; // identities only; never dereferenced by a field
      Npc* target = nullptr;
      uint64_t until = 0;
      int32_t spellId = 0;
      };
    std::vector<SpellField>               spellFields;
    std::unique_ptr<Npc>                  lvlInspector;
    modkit::IdGenerator                   fallbackModIds;
    mutable std::unique_ptr<modkit::ContentRegistry> fallbackRegistry;

    void         buildBspSectorLookup() { bsp.buildBspSectorLookup(); }
    auto         roomAt(const asset::BspNode &node) -> std::string_view { return bsp.roomAt(node); }
    bool         inNeighbour(const Tempest::Vec3& pos) const;
    int32_t      portalGuild(std::string_view portalName, bool neighbour, bool addon=false);

    void         initScripts(bool firstTime);
    void         tickSpellFields(uint64_t dt);

    Sound        addHitEffect(std::string_view src, std::string_view reciver, std::string_view scheme, const Tempest::Matrix4x4& pos);
  };
