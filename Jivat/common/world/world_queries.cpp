#include "modkit/rpg_world_startup.h"
#include "game/worldstatestorage.h"
#include "world.h"
#include "worldobjects.h"
#include "worldsaveitemindex.h"
#include "world/waymatrix.h"

#include "entitysimulation.h"
#include "focus.h"
#include "game/gamehost.h"
#include "game/gamerules.h"
#include "modkit/contentregistry.h"
#include "utils/ascii.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/triggers/abstracttrigger.h"
#include "world/triggers/cscamera.h"

#include <Tempest/Log>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>

static const FocusRecord& searchPolicy(GameRules& rules, const Npc& pl, TargetCollect& collAlgo, TargetType& collType, WorldObjects::SearchFlg& opt) {
  opt      = WorldObjects::NoFlg;
  collAlgo = TARGET_COLLECT_FOCUS;
  collType = TARGET_TYPE_ALL;

  switch(pl.weaponState()) {
    case WeaponState::Fist:
    case WeaponState::W1H:
    case WeaponState::W2H:
      opt = WorldObjects::NoDeath;
      return rules.focusMelee();
    case WeaponState::Bow:
    case WeaponState::CBow:
      opt = WorldObjects::SearchFlg(WorldObjects::NoDeath | WorldObjects::NoUnconscious);
      return rules.focusRange();
    case WeaponState::Mage:{
      if(auto weapon = pl.inventory().activeWeapon()) {
        int32_t id  = weapon->spellId();
        auto&   spl = rules.spellDesc(id);
        collAlgo = TargetCollect(spl.target_collect_algo);
        collType = TargetType(spl.target_collect_type);
        }
      opt = WorldObjects::SearchFlg(WorldObjects::NoDeath | WorldObjects::NoUnconscious);
      return rules.focusMage();
      }
    case WeaponState::NoWeapon:
      return rules.focusNorm();
    }
  return rules.focusNorm();
  }

Npc* World::activeActor(modkit::EntityId id) const {
  auto* npc=findNpcByEntityId(id);
  return npc && npc->inNpcArr ? npc : nullptr;
  }

uint32_t World::npcId(const Npc *ptr) const {
  return wobj().npcId(ptr);
  }

Npc *World::npcById(uint32_t id) {
  if(id<wobj().npcCount())
    return &wobj().npc(id);
  return nullptr;
  }

uint32_t World::npcCount() const {
  return uint32_t(wobj().npcCount());
  }

void World::logStartupFloorDigest() {
  const uint32_t n = npcCount();
  for(uint32_t i=0; i<n; ++i) {
    auto* npc = npcById(i);
    if(npc==nullptr)
      continue;
    const auto sym = rules().symbolName(npc->instanceSymbol());
    Tempest::Log::i("[loadprobe-floor-digest] i=",i," npc=",sym.empty() ? std::to_string(npc->instanceSymbol()) : std::string(sym),
                    " ",npc->startupFloorDigest());
    }
  }

Npc* World::npcForRagdoll(const Ragdoll* body) {
  return body!=nullptr ? wobj().npcForRagdoll(*body) : nullptr;
  }

uint32_t World::mobsiId(const Interactive* ptr) const {
  return wobj().mobsiId(ptr);
  }

Interactive* World::mobsiById(uint32_t id) {
  if(id<wobj().mobsiCount())
    return &wobj().mobsi(id);
  return nullptr;
  }

Interactive* World::findContainerByAddress(std::string_view address) {
  return wobj().findContainerByAddress(address);
  }

const std::vector<Interactive*>& World::containersByOwner(std::string_view ownerExactUpper) {
  return wobj().containersByOwner(ownerExactUpper);
  }

const std::vector<Interactive*>& World::keyedContainers() {
  return wobj().keyedContainers();
  }

void World::forEachUnownedContainerInRadius(const Tempest::Vec3& at, float radius,
                                            const std::function<void(Interactive&)>& visit) {
  wobj().forEachUnownedContainerInRadius(at, radius, visit);
  }

uint32_t World::containerOrder(const Interactive* ptr) {
  return wobj().containerOrder(ptr);
  }

void World::invalidateContainerIndex() {
  wobj().invalidateContainerIndex();
  }

void World::setContainerQueryProbe(ContainerQueryProbe* probe) noexcept {
  wobj().setContainerQueryProbe(probe);
  }

World::SaveItemRecordIndexScope::SaveItemRecordIndexScope(const World& w) noexcept
  : scope(w.wobj()) {
  }

World::SaveItemRecordIndexScope::~SaveItemRecordIndexScope() noexcept = default;

uint32_t World::itmId(const Item* ptr) const {
  return wobj().itmId(ptr);
  }

uint32_t World::itmId(const void *ptr) const {
  return wobj().itmId(ptr);
  }

uint32_t World::itmId(std::nullptr_t) const {
  return wobj().itmId(nullptr);
  }

Item *World::itmById(uint32_t id) {
  if(id<wobj().itmCount())
    return &wobj().itm(id);
  return nullptr;
  }

modkit::EntityId World::allocEntityId() {
  if(auto* gen = GameHost::inst().sessionModIds(game))
    return gen->allocEntity();
  return fallbackModIds.allocEntity();
  }

void World::observeEntityId(modkit::EntityId id) {
  if(auto* gen = GameHost::inst().sessionModIds(game))
    gen->observeEntity(id); else
    fallbackModIds.observeEntity(id);
  }

modkit::ItemUid World::allocItemUid() {
  if(auto* gen = GameHost::inst().sessionModIds(game))
    return gen->allocItem();
  return fallbackModIds.allocItem();
  }

void World::observeItemUid(modkit::ItemUid uid) {
  if(auto* gen = GameHost::inst().sessionModIds(game))
    gen->observeItem(uid); else
    fallbackModIds.observeItem(uid);
  }

modkit::ContentRegistry& World::contentRegistry() {
  if(auto* reg = GameHost::inst().sessionContentRegistry(game))
    return *reg;
  if(!fallbackRegistry)
    fallbackRegistry = std::make_unique<modkit::ContentRegistry>();
  return *fallbackRegistry;
  }

const modkit::ContentRegistry& World::contentRegistry() const {
  if(const auto* reg = GameHost::inst().sessionContentRegistry(game))
    return *reg;
  if(!fallbackRegistry)
    fallbackRegistry = std::make_unique<modkit::ContentRegistry>();
  return *fallbackRegistry;
  }

modkit::ModHost* World::modHost() {
  return GameHost::inst().sessionModHost(game);
  }

const modkit::ModHost* World::modHost() const {
  return GameHost::inst().sessionModHost(game);
  }

void World::syncModQuest(const modkit::QuestRuntimeState& quest, std::string_view newEntry) {
  GameHost::inst().syncModQuest(game, quest, newEntry);
  }

bool World::setModNpcRoutine(Npc& npc, std::string_view routineName) {
  return GameHost::inst().setModNpcRoutine(game, npc, routineName);
  }

Item* World::findItemByInstance(size_t instance, size_t n) {
  return wobj().findItemByInstance(instance,n);
  }

Npc *World::findNpcByInstance(size_t instance, size_t n) {
  auto* npc = wobj().findNpcByInstance(instance,n);
  if(npc || n!=0 || !hasJoinedPass())
    return npc;
  return modkit::regionalNpc(*this,wobj(),instance,false);
  }

Focus World::validateFocus(const Focus &def) {
  Focus ret = def;
  ret.npc         = wobj().validateNpc(ret.npc);
  ret.interactive = def.interactiveId ? wobj().findInteractiveByEntityId(def.interactiveId) : wobj().validateInteractive(ret.interactive);
  if(!ret.interactive) ret.interactiveId={};
  ret.item        = wobj().validateItem(ret.item);

  return ret;
  }

Focus World::findFocus(const Npc &pl, const Focus& def) {
  auto  opt      = WorldObjects::NoFlg;
  auto  collAlgo = TARGET_COLLECT_FOCUS;
  auto  collType = TARGET_TYPE_ALL;
  auto& policy   = searchPolicy(rules(),pl,collAlgo,collType,opt);

  WorldObjects::SearchOpt optNpc {policy.npc_range1,  policy.npc_range2,  policy.npc_azi,  collAlgo, collType, opt};
  WorldObjects::SearchOpt optMob {policy.mob_range1,  policy.mob_range2,  policy.mob_azi,  collAlgo};
  WorldObjects::SearchOpt optItm {policy.item_range1, policy.item_range2, policy.item_azi, collAlgo, collType};

  if(pl.weaponState()==WeaponState::NoWeapon) {
    // used only for dialogs it seems
    optNpc.rangeMax = std::max(optNpc.rangeMax, policy.npc_longrange);
    }

  auto n     = policy.npc_prio <0 ? nullptr : wobj().findNpcNear    (pl,def.npc,        optNpc);
  auto it    = policy.item_prio<0 ? nullptr : wobj().findItem       (pl,def.item,       optItm);
  auto* previous = def.interactiveId ? wobj().findInteractiveByEntityId(def.interactiveId) : def.interactive;
  auto inter = policy.mob_prio <0 ? nullptr : wobj().findInteractive(pl,previous,optMob);
  auto ws = pl.weaponState();
  if(ws==WeaponState::Bow || ws==WeaponState::CBow) {
    optMob.flags = WorldObjects::SearchFlg(WorldObjects::FcOverride | WorldObjects::NoRay);
    inter = wobj().findInteractive(pl,previous,optMob);
    }

  if(policy.npc_prio>=policy.item_prio &&
     policy.npc_prio>=policy.mob_prio) {
    if(n)
      return Focus(*n);
    if(policy.item_prio>=policy.mob_prio && it)
      return Focus(*it);
    return inter ? Focus(*inter) : Focus();
    }

  if(policy.mob_prio>=policy.item_prio &&
     policy.mob_prio>=policy.npc_prio) {
    if(inter)
      return Focus(*inter);
    if(policy.npc_prio>=policy.item_prio && n)
      return Focus(*n);
    return it ? Focus(*it) : Focus();
    }

  if(policy.item_prio>=policy.mob_prio &&
     policy.item_prio>=policy.npc_prio) {
    if(it)
      return Focus(*it);
    if(policy.npc_prio>=policy.mob_prio && n)
      return Focus(*n);
    return inter ? Focus(*inter) : Focus();
    }

  return Focus();
  }

Focus World::findFocus(const Focus &def) {
  if(npcPlayer==nullptr || npcPlayer->interactive()!=nullptr)
    return Focus();
  return findFocus(*npcPlayer,def);
  }

bool World::testFocusNpc(Npc* def) {
  auto  opt      = WorldObjects::NoFlg;
  auto  collAlgo = TARGET_COLLECT_FOCUS;
  auto  collType = TARGET_TYPE_ALL;
  auto& policy   = searchPolicy(rules(),*npcPlayer,collAlgo,collType,opt);

  WorldObjects::SearchOpt optNpc{policy.npc_range1, policy.npc_range2, policy.npc_azi, collAlgo, collType, opt};
  return wobj().testFocusNpc(*npcPlayer,def,optNpc);
  }

Interactive *World::availableMob(const Npc &pl, std::string_view name) {
  return wobj().availableMob(pl,name);
  }

Interactive* World::findInteractive(const Npc& pl) {
  WorldObjects::SearchOpt optMvMob;
  optMvMob.rangeMax = 100;
  optMvMob.flags    = WorldObjects::SearchFlg::NoAngle;

  return wobj().findInteractive(pl,nullptr,optMvMob);
  }

void World::triggerEvent(const TriggerEvent &e) {
  components().postTrigger(e);
  }

void World::execTriggerEvent(const TriggerEvent& e) {
  if(e.timeBarrier > this->tickCount()) {
    triggerEvent(e);
    return;
    }

  bool emitted = wobj().execTriggerEvent(e);
  if(!emitted) {
    emitted = wsound.execTriggerEvent(e);
    }

  if(!emitted) {
    if(e.target=="EVT_LEFT_ROOM_01_TRAP_MOVER_FOR_DMG_MASTER" ||
       e.target=="EVT_LEFT_UP_01_TOGGLE_TRIGGER_01" ||
       e.target=="EVT_RIGHT_ROOM_01_SPAWN_ROT_02_SOUND" ||
       e.target=="NULL")
      return; // known problem on dragonisland.zen, skip for now
    Tempest::Log::d("unable to process trigger: \"",e.target,"\"");
    }
  }

void World::enableDefTrigger(SignalReceiver& t) {
  wobj().enableDefTrigger(t);
  }

void World::enableTicks(SignalReceiver& t) {
  wobj().enableTicks(t);
  }

void World::disableTicks(SignalReceiver& t) {
  wobj().disableTicks(t);
  }

void World::setCurrentCs(CsCamera* cs) {
  wobj().setCurrentCs(cs);
  }

CsCamera* World::currentCs() const {
  return wobj().currentCs();
  }

bool World::isCutsceneLock() const {
  if(auto cs = wobj().currentCs())
    return !cs->isPlayerMovable();
  return false;
  }

void World::enableCollizionZone(CollisionZone& z) {
  wobj().enableCollizionZone(z);
  }

void World::disableCollizionZone(CollisionZone& z) {
  wobj().disableCollizionZone(z);
  }

std::string World::portalTarget(const WorldRegions::Region* destination,std::string_view waypoint) const {
  const bool scoped=hasJoinedPass() && destination && destination!=WorldRegions::find(wname) &&
                    (waypoint=="START" || waypoint=="TOT");
  return regionalTarget(waypoint,scoped);
  }

void World::triggerChangeWorld(std::string_view world, std::string_view wayPoint) {
  if(teleporting())
    return;
  auto stem=[](std::string_view s) {
    s.remove_prefix(s.find_last_of("/\\")+1);
    return s.substr(0,s.find_last_of('.'));
    };
  if(hasJoinedAddon()) {
    if(const auto* portal=layout->portal(storyWorld(),world); portal && portal->entry==wayPoint) {
      if(const auto* to=findPoint(wayPoint,false))
        teleportPlayer(*to);
      else
        Tempest::Log::e("Missing portal waypoint: ",wayPoint);
      return;
      }
    }
  if((hasJoinedPass() && WorldRegions::find(world)) ||
     (!world.empty() && std::ranges::equal(stem(world),stem(wname),{},GothicText::asciiLower,GothicText::asciiLower))) {
    const auto target=portalTarget(WorldRegions::find(world),wayPoint);
    if(const auto* to=findPoint(target,target==wayPoint))
      teleportPlayer(*to);
    else
      Tempest::Log::e("Unknown portal destination: ",wayPoint);
    return;
    }
  GameHost::inst().changeWorld(game,world,wayPoint);
  }

void World::setMobRoutine(gtime time, std::string_view scheme, int32_t state) {
  setMobRoutine(time,scheme,state,inNeighbour(),inAddon());
  }

void World::setMobRoutine(gtime time, std::string_view scheme, int32_t state, bool neighbour, bool addon) {
  wobj().setMobRoutine(time,scheme,state,neighbour,addon);
  }

void World::marchInteractives(DbgPainter &p) const {
  wobj().marchInteractives(p);
  }

void World::marchPoints(DbgPainter& p) const {
  wmatrix->marchPoints(p);
  }

void World::marchCsCameras(DbgPainter& p) const {
  wobj().marchCsCameras(p);
  }

void World::drawMeleeShadow(DbgPainter& p) const {
  wobj().drawMeleeShadow(p);
  }

void World::drawVobBoxNpcNear(DbgPainter& p) const {
  wobj().drawVobBoxNpcNear(p);
  }

bool World::isTargeted(Npc& npc) {
  return wobj().isTargeted(npc);
  }

Npc *World::addNpc(std::string_view name, std::string_view at) {
  size_t id = rules().findSymbolIndex(name);
  if(id==size_t(-1))
    return nullptr;
  return addNpc(id,at);
  }

Npc *World::addNpc(size_t npcInstance, std::string_view at) {
  if(auto* npc=modkit::regionalNpc(*this,wobj(),npcInstance,true))
    return npc;
  return wobj().addNpc(npcInstance,at);
  }

Npc* World::addNpc(size_t npcInstance, const Tempest::Vec3& at) {
  if(auto* npc=modkit::regionalNpc(*this,wobj(),npcInstance,true))
    return npc;
  return wobj().addNpc(npcInstance,at);
  }

void World::removeNpc(Npc& npc) {
  return wobj().removeNpc(npc);
  }

Item *World::addItem(size_t itemInstance, std::string_view at) {
  return wobj().addItem(itemInstance,at);
  }

Item* World::addItem(const WorldEntities::SceneEntry& vob,const WorldEntities::Pickup& pickup) {
  return wobj().addItem(vob,pickup);
  }

Item* World::addItem(size_t itemInstance, const Tempest::Vec3& pos) {
  return wobj().addItem(itemInstance, pos);
  }

Item* World::addItemDyn(size_t itemInstance, const Tempest::Matrix4x4& pos, size_t owner) {
  return wobj().addItemDyn(itemInstance, pos, owner);
  }

std::unique_ptr<Item> World::takeItem(Item &it) {
  return wobj().takeItem(it);
  }

void World::removeItem(Item& it) {
  wobj().removeItem(it);
  }

size_t World::hasItems(std::string_view tag, size_t itemCls) {
  return wobj().hasItems(tag,itemCls);
  }

void World::detectMover(const std::function<void(MoveTrigger&)>& f) {
  wobj().detectMover(f);
  }

void World::addTrigger(SignalReceiver* trigger) {
  wobj().addTrigger(trigger);
  }

void World::addInteractive(Interactive* inter) {
  wobj().addInteractive(inter);
  }

void World::addPlacement(const std::shared_ptr<WorldEntities::SceneEntry>& vob, bool startup) {
  wobj().installScene({&vob,1},startup);
  }

void World::invalidateVobIndex() {
  wobj().invalidateVobIndex();
  }

void World::invalidateMobStateIndex() {
  wobj().invalidateMobStateIndex();
  }

RegionalSave World::regionalSave() const {
  if(!hasJoinedPass())
    return {};
  return {WorldRegions::find(wname),passages,storyInNeighbour,visitedNeighbour,joinedAddon,storyInAddon,visitedAddon,
          joinedAddon && layout->hasOcean()};
  }

std::string_view World::storyWorld() const {
  if(storyInAddon)
    return WorldRegions::addon().world;
  if(storyInNeighbour)
    return WorldRegions::neighbour(*WorldRegions::find(wname)).world;
  return name();
  }

std::string_view World::storyWorldAt(const Tempest::Vec3& position) const {
  if(!hasJoinedPass())
    return name();
  const auto& home=*WorldRegions::find(wname);
  if(inAddon(position))
    return WorldRegions::addon().world;
  const auto global=home.toGlobal(position);
  // The pass boundary ends at the coast. Crossing its latitude at sea
  // must not start a region until we reach one of its terrain cells.
  if(joinedAddon && layout->hasOcean() && !layout->sourceAt(home,global) &&
     !layout->sourceAt(WorldRegions::neighbour(home),global) &&
     (storyInAddon || layout->overOcean(global)))
    return storyWorld();
  return layout->storyAt(global,storyInAddon ? home.world : storyWorld());
  }

bool World::enterRegion(bool neighbour,bool addon) {
  storyInAddon=addon;
  if(addon) {
    storyInNeighbour=false;
    const bool first=!visitedAddon;
    visitedAddon=true;
    return first;
    }
  const bool first=neighbour && !visitedNeighbour;
  storyInNeighbour=neighbour;
  visitedNeighbour|=neighbour;
  return first;
  }

std::string World::regionalTarget(std::string_view target, bool neighbour, bool addon) const {
  if(addon && !target.empty())
    return std::string(WorldRegions::addon().world)+"/"+std::string(target);
  if(neighbour && !target.empty())
    return std::string(WorldRegions::neighbour(*WorldRegions::find(wname)).world)+"/"+std::string(target);
  return std::string(target);
  }

void World::triggerOnStart(bool firstTime) {
  wobj().triggerOnStart(firstTime);
  }

void World::noteSocietyWalkDispatch(Npc& npc, bool held) {
  if(held) {
    ++wobj().societyWalkOwnedCount;
    ++wobj().simTiers.societyWalkHolds;
    }
  else if(wobj().societyWalkOwnedCount>0) {
    --wobj().societyWalkOwnedCount;
    ++wobj().simTiers.societyWalkMaterializations;
    }
  wobj().simTiers.societyWalkOwned = wobj().societyWalkOwnedCount;
  wobj().updateSocietyDispatch(npc);
  }

uint64_t World::farIdleViewGeneration() const {
  return wobj().farIdleViewGeneration();
  }

void World::noteIdleNpcChange(Npc& npc) {
  wobj().noteIdleNpcChange(npc);
  }

uint64_t World::npcCadenceClock() const {
  return wobj().simTickClock;
  }

uint64_t World::npcAnimationClock() const {
  return wobj().npcAnimationClock;
  }

void World::finishWalkInterval(Npc& npc) {
  wobj().finishWalkInterval(npc);
  }

void World::clearWalkIntervals() {
  wobj().clearWalkIntervals();
  }

void World::noteNpcCellChange(Npc& npc) {
  wobj().noteNpcCellChange(npc);
  }

void World::noteNpcDeferredAnimation(Npc& npc) {
  wobj().noteNpcDeferredAnimation(npc);
  }

void World::applyWorldItemRefState(Npc& npc, bool want) {
  wobj().applyWorldItemRefState(npc,want);
  }

void World::noteNpcRagdoll(Npc& npc, bool active) {
  wobj().noteNpcRagdoll(npc,active);
  }

void World::syncDeadNpc(Npc& npc) {
  wobj().syncDeadNpc(npc);
  }

void World::noteNpcRagdollPrepare(Npc& npc) {
  wobj().noteNpcRagdollPrepare(npc);
  }

void World::removeNpcRagdollPrepare(Npc& npc) {
  wobj().removeNpcRagdollPrepare(npc);
  }

void World::noteNpcMeleeWindow(Npc& npc, bool active) {
  wobj().noteNpcMeleeWindow(npc,active);
  }

void World::noteNpcInstanceChange(Npc& npc) {
  wobj().noteNpcInstanceChange(npc);
  }

void World::noteNpcCombat(Npc& npc) {
  wobj().noteNpcCombat(npc);
  }

void World::noteInteractiveWake(Interactive& obj) {
  wobj().noteInteractiveWake(obj);
  }

void World::noteInteractiveTickActive(Interactive& obj) {
  wobj().noteInteractiveTickActive(obj);
  }

void World::stopFarFight(Npc& npc) {
  wobj().stopFarFight(npc);
  }

void World::invalidateNpcTiers() {
  wobj().npcTiersRebuild = true;
  }

const std::vector<WorldPlacedItem>& World::placedItemCensus() const {
  return wobj().placedItemCensus();
  }

WorldPhysicsDigest World::physicsDigest() const {
  return wobj().physicsDigest();
  }

double World::placedItemValidationMilliseconds() const {
  return wobj().placedItemValidationMilliseconds();
  }

size_t World::placedItemsCreatedThisFrame() const {
  return wobj().placedItemsCreatedThisFrame();
  }

void World::updateNpcSimTiers() {
  placingNpcs=false;
  wobj().updateSimTiers();
  }

const NpcSimTiers::Stats& World::npcSimTierStats() const {
  return wobj().simTierStats();
  }

void World::noteGraphFpLoadResolution() {
  wobj().noteGraphFpLoadResolution();
  }

void World::noteNpcGraphFallback(bool ground) {
  wobj().noteNpcGraphFallback(ground);
  }

Npc* World::findNpcByEntityId(modkit::EntityId id) const {
  return wobj().findNpcByEntityId(id);
  }

Interactive* World::findInteractiveByEntityId(modkit::EntityId id) const {
  return wobj().findInteractiveByEntityId(id);
  }

Item* World::findItemByEntityId(modkit::EntityId id) const {
  return wobj().findItemByEntityId(id);
  }

const std::vector<Npc*>& World::npcNearList() const {
  return wobj().npcNearList();
  }

const NearNpcSpatial& World::nearNpcSpatial() const {
  return wobj().nearNpcSpatial();
  }

bool World::hasDeadNpcs() const noexcept {
  return wobj().hasDeadNpcs();
  }

NearestQueryProbe* World::nearestQueryProbe() const noexcept {
  return wobj().nearestQueryProbePtr();
  }

void World::onPlacedItemPhysicsEnabled(Item& item) {
  wobj().onPlacedItemPhysicsEnabled(item);
  }

void World::onPlacedItemPhysicsDisabled(Item& item) {
  wobj().onPlacedItemPhysicsDisabled(item);
  }

void World::updateItemIndex(Item& item) {
  wobj().updateItemIndex(item);
  }

void World::onItemPhysicsEnabled(Item& item) {
  wobj().onItemPhysicsEnabled(item);
  }

void World::onItemPhysicsDisabled(Item& item) {
  wobj().onItemPhysicsDisabled(item);
  }

void World::onPlacedItemMoved(Item& item) {
  wobj().onPlacedItemMoved(item);
  }

void World::onItemRecordChanged(const Item&) {
  wobj().invalidateSaveItemRecordIndex();
  }

uint64_t World::itemsVersion() const {
  return wobj().itemsVersion();
  }

SceneComponents& World::scene() {
  return *wobj().scene;
  }

WorldScheduler& World::scheduler() {
  return wobj().scheduler();
  }

const WorldScheduler& World::scheduler() const {
  return wobj().scheduler();
  }

SimEventBus& World::events() {
  return wobj().events();
  }

const SimEventBus& World::events() const {
  return wobj().events();
  }

StatusEffectSystem& World::statuses() {
  return wobj().statuses();
  }

const StatusEffectSystem& World::statuses() const {
  return wobj().statuses();
  }

void World::syncModBindings() {
  wobj().syncModBindings();
  }

void World::refreshAiStateStatus() {
  wobj().refreshAiStateStatus();
  }

void World::syncModBindingsIfNeeded() {
  wobj().syncModBindingsIfNeeded();
  }

MobReservations& World::mobReservations() {
  return wobj().mobReservations();
  }

std::vector<PlacedObject::AttachmentSnapshot> World::vobAttachmentSnapshot(const WorldEntities::Key& key) const {
  return wobj().vobAttachmentSnapshot(key);
  }

std::vector<PlacedObject::AttachmentSnapshot> World::vobAttachmentSnapshot(uint32_t zenId) const {
  return wobj().vobAttachmentSnapshot(zenId);
  }
