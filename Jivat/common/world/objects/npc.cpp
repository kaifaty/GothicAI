#include "npc.h"

#include "asset/activitydefinitions.h"
#include "world/records/liveinstances.h"
#include "npc_transformback.h"
#include "npc_melee_shadow.h"
#include "npc_ranged_internal.h"
#include "graphics/effect.h"
#include "graphics/mesh/eyeblink.h"
#include "world/animationlod.h"
#include "world/bloodspawn.h"
#include "game/rpgvocabulary.h"
#include "game/bodycontroller.h"
#include "game/bodyobservations.h"
#include "game/npckeys.h"
#include "game/serialize.h"
#include "game/gamerules.h"
#include "game/gamehost.h"
#include "physics/dynamicworld.h"
#include "physics/ragdoll.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/waypoint.h"
#include "world/nearnpcspatial.h"
#include "world/world.h"
#include "world/benchhooks.h"
#include "settings.h"

#include <Tempest/Log>
#include <Tempest/Matrix4x4>
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Tempest;

// Npc::tick may intentionally return without calling MoveAlgo (for example a native attack gate).
// Observe that branch explicitly instead of advancing movement just to make telemetry contiguous.
struct Npc::BodyMovementTrace final {
  BodyMovementTrace(Npc& npc, uint64_t dt)
    :npc(npc),dt(dt),serial(npc.mvAlgo.traceTickSerial()),previous(npc.bodyTraceMovementActive) {
    active = npc.currentTarget!=nullptr && Bench::bodyTracing();
    if(active)
      start = npc.position();
    npc.bodyTraceMovementActive = previous || active;
    }

  ~BodyMovementTrace() {
    npc.bodyTraceMovementActive = previous;
    if(!active || npc.mvAlgo.traceTickSerial()!=serial)
      return;
    const auto end = npc.position();
    const auto moved = end-start;
    const auto state = npc.mvAlgo.state();
    char fields[1500];
    std::snprintf(fields,sizeof(fields),
                  "\"sample_phase\":\"npc_post_movement\",\"movealgo_tick\":false,"
                  "\"skip_reason\":\"npc_tick_without_movealgo\",\"dt_ms\":%llu,\"move_flags\":0,"
                  "\"root_dx\":0,\"root_dy\":0,\"root_dz\":0,"
                  "\"requested_dx\":0,\"requested_dy\":0,\"requested_dz\":0,"
                  "\"moved_dx\":%.6f,\"moved_dy\":%.6f,\"moved_dz\":%.6f,"
                  "\"x\":%.6f,\"y\":%.6f,\"z\":%.6f,\"yaw\":%.6f,"
                  "\"grounded\":%s,\"movement_state\":%u,\"collision_scope\":\"none\","
                  "\"collision_attempts\":0,\"collision_failed_count\":0,"
                  "\"collision_land\":false,\"collision_npc\":false,\"collision_vob\":false,\"collision_prefall\":false",
                  (unsigned long long)dt,double(moved.x),double(moved.y),double(moved.z),
                  double(end.x),double(end.y),double(end.z),double(npc.rotation()),
                  state==MoveAlgo::Run ? "true" : "false",unsigned(state));
    Bench::bodyEvent(npc,npc.currentTarget,"physics_step",npc.owner.tickCount(),fields);
    }

  Npc& npc;
  uint64_t dt = 0, serial = 0;
  bool active = false, previous = false;
  Vec3 start = {};
  };

void Npc::GoTo::save(Serialize& fout) const {
  // A waypoint walk does not use pos. Keep its exact free point there for names shared by several posts.
  const bool freePoint = (flag==GT_Way || flag==GT_NextFp) && wp && wp->isFreePoint();
  fout.write(npc, uint8_t(flag), wp, freePoint ? wp->position() : pos);
  }

void Npc::GoTo::load(Serialize& fin) {
  pointDistance = 0.f;
  nativeCombatTarget = nullptr;
  activity = false;
  fin.read(npc, reinterpret_cast<uint8_t&>(flag), wp, pos);
  if(flag==GoToHint::GT_Enemy || flag==GoToHint::GT_EnemyG)
    clear(); // Combat targets are transient.
  }

Vec3 Npc::GoTo::target() const {
  if(npc!=nullptr)
    return npc->centerPosition();
  if(wp!=nullptr)
    return wp->position();
  return pos;
  }

bool Npc::GoTo::isClose(const Npc& self, float dist) const {
  if(flag==GT_Enemy)
    return self.fightAlgo().isInWRange(self, *npc, self.owner.rules()); // consistent with implAttack
  if(npc!=nullptr && pointDistance>0.f && !self.canSeeNpc(*npc,true))
    return false;
  if(npc!=nullptr)
    return MoveAlgo::isClose(self, *npc, dist);
  if(wp!=nullptr)
    return MoveAlgo::isClose(self, *wp, dist);
  if(flag==GT_Item) {
    // Ground and table items are approached horizontally; ItmGet handles height.
    const auto delta=pos-self.position();
    return Vec2(delta.x,delta.z).quadLength()<dist*dist;
    }
  return MoveAlgo::isClose(self, pos, dist);
  }

bool Npc::GoTo::empty() const {
  return flag==Npc::GT_No;
  }

void Npc::GoTo::clear() {
  npc  = nullptr;
  wp   = nullptr;
  flag = Npc::GT_No;
  pointDistance = 0.f;
  nativeCombatTarget = nullptr;
  activity = false;
  }

void Npc::GoTo::set(Npc* to, Npc::GoToHint hnt) {
  nativeCombatTarget = nullptr;
  activity = false;
  npc  = to;
  wp   = nullptr;
  flag = hnt;
  }

void Npc::GoTo::set(const WayPoint* to, GoToHint hnt) {
  nativeCombatTarget = nullptr;
  activity = false;
  npc  = nullptr;
  wp   = to;
  flag = hnt;
  }

void Npc::GoTo::set(const Item* to) {
  nativeCombatTarget = nullptr;
  activity = false;
  pos  = to->position();
  flag = Npc::GT_Item;
  }

void Npc::GoTo::set(const Vec3& to) {
  nativeCombatTarget = nullptr;
  activity = false;
  pos  = to;
  flag = GT_Point;
  pointDistance = 0.f;
  }

void Npc::GoTo::setFlee() {
  nativeCombatTarget = nullptr;
  activity = false;
  flag = GT_Flee;
  }

Npc::Npc(World &owner, size_t instance, std::string_view waypoint, NpcProcessPolicy aiPolicy)
  :owner(owner),aiPolicy(aiPolicy),mvAlgo(*this) {
  static std::atomic<uint32_t> creationCounter{0};
  creationSeqValue = ++creationCounter;
  animLodSeed    = AnimationLod::nextSeed();
  outputPipe     = owner.rules().openAiOuput();

  hnpc = owner.rules().createNpc(*this,instance,waypoint,npcInstanceSymbol);

  if(instance==size_t(-1))
    return;

  if(!waypoint.empty())
    setWaypointName(waypoint);

  owner.rules().initializeInstanceNpc(*this,instance);

  // vanilla behavior: equip best weapon and set non-zero damage type
  if(!isPlayer())
    invent.autoEquipWeapons(*this);
  if(hnpc->damage_type==0)
    mutableHandle().damage_type = 2;
  setTrueGuild(hnpc->guild); // https://worldofplayers.ru/threads/12446/post-878087
  setPerceptionTime(5000);   // https://github.com/Try/OpenGothic/pull/720#issuecomment-2602908614
  if(visual.visualSkeleton()==nullptr && !physic.hasBody() && owner.physic()!=nullptr)
    setPhysic(owner.physic()->addGhostObj(nullptr,createLogicalBody()));
  }

Npc::~Npc(){
  if(worldItemRefIdx!=uint32_t(-1)) {
    inNpcArr = false;
    owner.applyWorldItemRefState(*this,false);
    }
  if(deadNpcIdx!=uint32_t(-1)) {
    inNpcArr = false;
    owner.syncDeadNpc(*this);
    }
  if(hasStatusEffectsFlag)
    owner.statuses().forget(this);
  if(owner.events().hasLifecycleListeners())
    owner.events().emitLifecycle({this,SimEventBus::LifecycleKind::Destroyed,owner.tickCount()});
  if(physic.hasBody())
    physic.setWalkCursor(nullptr);
  if(startupFloorPendingValue)
    owner.rules().startupFloorForget(*this);
  endMeleeAiSpecial();
  clearMeleeShadow();
  if(inActiveMeleeWindows)
    owner.noteNpcMeleeWindow(*this,false);
  if(inActiveRagdolls)
    owner.noteNpcRagdoll(*this,false);
  if(ragdollPrepareIdx!=uint32_t(-1))
    owner.removeNpcRagdollPrepare(*this);
  if(inNpcCombat()) {
    currentTarget = nullptr;
    owner.noteNpcCombat(*this);
    }
  if(std::getenv("JIVAT_MELEE_BENCH")!=nullptr && owner.physic()!=nullptr)
    owner.physic()->removeMeleeBlade(this);
  NpcKeys::forget(this);
  BodyObservations::forget(this);
  Bench::bodyForget(this);
  stopActivityEvents(ActivityEvents::Interrupted);
  if(currentInteract)
    currentInteract->detach(*this,true);
  owner.rules().detachNpc(hnpc,*this);
  }

bool Npc::isSharedRecord() const noexcept {
  return hnpc != nullptr && static_cast<const NpcInstance*>(hnpc.get())->isImmutableTemplate();
  }

bool Npc::hasExternalRecordRefs() const noexcept {
  return hnpc != nullptr && !isSharedRecord() && hnpc.use_count() > 1;
  }

void Npc::clearRecordOverrides() noexcept {
  recordOverrideFlags = 0;
  std::string{}.swap(wpOverride);
  aivar19Override     = 0;
  sensesOverride      = 0;
  sensesRangeOverride = 0;
  weaponOverride      = 0;
  protectionTableId   = NpcProtectionTables::InvalidId;
  }

bool Npc::hasAnyRecordOverride() const noexcept {
  return recordOverrideFlags != 0 || protectionTableId != NpcProtectionTables::InvalidId;
  }

void Npc::materializeRecordOverrides(NpcRecord& dst) const {
  if(recordOverrideFlags & OVR_WP)
    dst.wp = wpOverride;
  if(recordOverrideFlags & OVR_AIVAR19)
    dst.aivar[19] = aivar19Override;
  if(recordOverrideFlags & OVR_SENSES)
    dst.senses = sensesOverride;
  if(recordOverrideFlags & OVR_SENSES_RANGE)
    dst.senses_range = sensesRangeOverride;
  if(recordOverrideFlags & OVR_WEAPON)
    dst.weapon = weaponOverride;
  if(protectionTableId != NpcProtectionTables::InvalidId) {
    const auto& tbl = owner.npcProtectionTables().table(protectionTableId);
    for(size_t i = 0; i < PROT_MAX; ++i)
      dst.protection[i] = tbl[i];
    }
  }

void Npc::applyLoadedRecordOverrides(const NpcRecord& loaded) {
  if(!isSharedRecord())
    return;
  const NpcRecord& tmpl = *hnpc;
  if(loaded.wp != tmpl.wp) {
    wpOverride = loaded.wp;
    recordOverrideFlags |= OVR_WP;
    }
  if(loaded.aivar[19] != tmpl.aivar[19]) {
    aivar19Override = loaded.aivar[19];
    recordOverrideFlags |= OVR_AIVAR19;
    }
  if(loaded.senses != tmpl.senses) {
    sensesOverride = loaded.senses;
    recordOverrideFlags |= OVR_SENSES;
    }
  if(loaded.senses_range != tmpl.senses_range) {
    sensesRangeOverride = loaded.senses_range;
    recordOverrideFlags |= OVR_SENSES_RANGE;
    }
  if(loaded.weapon != tmpl.weapon) {
    weaponOverride = loaded.weapon;
    recordOverrideFlags |= OVR_WEAPON;
    }
  bool protDiffers = false;
  for(size_t i = 0; i < PROT_MAX; ++i) {
    if(loaded.protection[i] != tmpl.protection[i]) {
      protDiffers = true;
      break;
      }
    }
  if(protDiffers) {
    NpcProtectionTables::Table tbl;
    for(size_t i = 0; i < PROT_MAX; ++i)
      tbl[i] = loaded.protection[i];
    protectionTableId = owner.npcProtectionTables().intern(tbl);
    }
  }

void Npc::ensureUniqueRecord() {
  if(!isSharedRecord())
    return;
  const uint32_t kind = static_cast<const NpcInstance*>(hnpc.get())->symbol_index();
  auto cloned = owner.rules().cloneNpc(*hnpc, *this, kind);
  if(recordOverrideFlags & OVR_WP) {
    cloned->wp = std::move(wpOverride);
    std::string{}.swap(wpOverride);
    }
  if(recordOverrideFlags & OVR_AIVAR19)
    cloned->aivar[19] = aivar19Override;
  if(recordOverrideFlags & OVR_SENSES)
    cloned->senses = sensesOverride;
  if(recordOverrideFlags & OVR_SENSES_RANGE)
    cloned->senses_range = sensesRangeOverride;
  if(recordOverrideFlags & OVR_WEAPON)
    cloned->weapon = weaponOverride;
  if(protectionTableId != NpcProtectionTables::InvalidId) {
    const auto& tbl = owner.npcProtectionTables().table(protectionTableId);
    for(size_t i = 0; i < PROT_MAX; ++i)
      cloned->protection[i] = tbl[i];
    }
  clearRecordOverrides();
  hnpc = std::move(cloned);
  owner.rules().bindNpc(hnpc);
  }

NpcRecord& Npc::mutableHandle() {
  ensureUniqueRecord();
  return *hnpc;
  }

const std::shared_ptr<NpcRecord>& Npc::handlePtr() {
  ensureUniqueRecord();
  return hnpc;
  }

std::string_view Npc::waypointName() const noexcept {
  return (recordOverrideFlags & OVR_WP) ? std::string_view(wpOverride) : std::string_view(hnpc->wp);
  }

void Npc::setWaypointName(std::string_view wpName) {
  if(waypointName() == wpName)
    return;
  if(!isSharedRecord()) {
    hnpc->wp.assign(wpName);
    return;
    }
  if(wpName == hnpc->wp) {
    recordOverrideFlags &= uint8_t(~OVR_WP);
    std::string{}.swap(wpOverride);
    return;
    }
  wpOverride.assign(wpName);
  recordOverrideFlags |= OVR_WP;
  }

int32_t Npc::aivar(size_t idx) const noexcept {
  if(idx >= NpcRecord::aivar_count)
    return 0;
  return (idx == 19 && (recordOverrideFlags & OVR_AIVAR19)) ? aivar19Override : hnpc->aivar[idx];
  }

void Npc::setAivar(size_t idx, int32_t v) {
  if(idx >= NpcRecord::aivar_count || aivar(idx) == v)
    return;
  if(idx == 19 && isSharedRecord()) {
    if(v == hnpc->aivar[19]) {
      recordOverrideFlags &= uint8_t(~OVR_AIVAR19);
      aivar19Override = 0;
      } else {
      aivar19Override = v;
      recordOverrideFlags |= OVR_AIVAR19;
      }
    return;
    }
  mutableHandle().aivar[idx] = v;
  }

int32_t Npc::senses() const noexcept {
  return (recordOverrideFlags & OVR_SENSES) ? sensesOverride : hnpc->senses;
  }

void Npc::setSenses(int32_t v) {
  if(senses() == v)
    return;
  if(!isSharedRecord()) {
    hnpc->senses = v;
    return;
    }
  if(v == hnpc->senses) {
    recordOverrideFlags &= uint8_t(~OVR_SENSES);
    sensesOverride = 0;
    } else {
    sensesOverride = v;
    recordOverrideFlags |= OVR_SENSES;
    }
  }

int32_t Npc::sensesRange() const noexcept {
  return (recordOverrideFlags & OVR_SENSES_RANGE) ? sensesRangeOverride : hnpc->senses_range;
  }

void Npc::setSensesRange(int32_t v) {
  if(sensesRange() == v)
    return;
  if(!isSharedRecord()) {
    hnpc->senses_range = v;
    return;
    }
  if(v == hnpc->senses_range) {
    recordOverrideFlags &= uint8_t(~OVR_SENSES_RANGE);
    sensesRangeOverride = 0;
    } else {
    sensesRangeOverride = v;
    recordOverrideFlags |= OVR_SENSES_RANGE;
    }
  }

int32_t Npc::weaponFlags() const noexcept {
  return (recordOverrideFlags & OVR_WEAPON) ? weaponOverride : hnpc->weapon;
  }

void Npc::setWeaponFlags(int32_t v) {
  if(weaponFlags() == v)
    return;
  if(!isSharedRecord()) {
    hnpc->weapon = v;
    return;
    }
  if(v == hnpc->weapon) {
    recordOverrideFlags &= uint8_t(~OVR_WEAPON);
    weaponOverride = 0;
    } else {
    weaponOverride = v;
    recordOverrideFlags |= OVR_WEAPON;
    }
  }

void Npc::syncWorldItemRefTrackingImpl(bool want) {
  owner.applyWorldItemRefState(*this,want);
  }

void Npc::clearAiQueuesForBodyControl(bool clearOverlay) {
  aiQueue.clear();
  if(clearOverlay && aiQueueOverlay)
    aiQueueOverlay->clear();
  syncWorldItemRefTracking();
  }

const Npc::BodyTrace& Npc::bodyTrace() const {
  if(bodyBlood)
    return bodyBlood->trace;
  static const BodyTrace emptyTrace{};
  return emptyTrace;
  }

Npc::BodyBloodState& Npc::ensureBodyBlood() {
  if(!bodyBlood)
    bodyBlood = std::make_unique<BodyBloodState>();
  return *bodyBlood;
  }

Npc::PhysicsNoiseState& Npc::ensurePhysicsNoise() {
  if(!physicsNoise)
    physicsNoise = std::make_unique<PhysicsNoiseState>();
  return *physicsNoise;
  }

Npc::ItemUseFoodState& Npc::ensureItemUseFood() {
  if(!itemUseFood) {
    itemUseFood = std::make_unique<ItemUseFoodState>();
    itemUseFood->foodPoolTick = owner.tickCount();
    }
  return *itemUseFood;
  }

Npc::CharacterVisualState& Npc::ensureCharacterVisual() {
  if(!characterVisual)
    characterVisual = std::make_unique<CharacterVisualState>();
  return *characterVisual;
  }

Attention& Npc::ensureAttention() {
  if(!attentionState)
    attentionState = std::make_unique<Attention>();
  return *attentionState;
  }

void Npc::tickFace(uint64_t dt) {
  if(aiPolicy>NpcProcessPolicy::AiNormal) {
    const uint64_t now = owner.tickCount();
    if(aiOutputBarrier<=now && !visual.needsFarFaceTick(*this,now))
      return;
    }
  visual.updateMouth(*this,dt);
  visual.updateGestures(*this,dt);
  if(aiPolicy<=NpcProcessPolicy::AiNormal || this==EyeBlink::probeNpc)
    visual.updateBlink(*this,dt);
  }

void Npc::tickAttention() {
  if(aiPolicy==NpcProcessPolicy::AiFar2) {
    if(attentionState && attentionState->target()!=nullptr)
      attentionState->clear();
    return;
    }
  if(!visual.hasGaze())
    return;
  if(attentionState) {
    if(owner.tickCount()>=attentionState->nextCheckTime())
      attentionState->tick(*this,owner);
    return;
    }
  Npc* pl = owner.player();
  if(pl==nullptr || qDistTo(*pl)>Attention::NearHero*Attention::NearHero || !Attention::canLook(*this))
    return;
  ensureAttention().tick(*this,owner);
  }

AiQueue& Npc::ensureAiQueueOverlay() {
  if(!aiQueueOverlay)
    aiQueueOverlay = std::make_unique<AiQueue>();
  return *aiQueueOverlay;
  }

Npc::ParkourInputState& Npc::ensureParkourInput() {
  if(!parkourInput)
    parkourInput = std::make_unique<ParkourInputState>();
  return *parkourInput;
  }

Npc::MeleeCombatState& Npc::ensureMeleeCombat() {
  if(!meleeCombat)
    meleeCombat = std::make_unique<MeleeCombatState>();
  return *meleeCombat;
  }

std::string Npc::startupFloorDigest() const {
  // Exact bits, so off/on runs compare byte for byte.
  std::string ret;
  auto bits = [&ret](float v) {
    uint32_t u = 0;
    std::memcpy(&u,&v,sizeof(u));
    char buf[12];
    std::snprintf(buf,sizeof(buf),"%08x",unsigned(u));
    ret += buf;
    ret += ' ';
    };
  bits(x); bits(y); bits(z);
  bits(angle); bits(angleY);
  ret += "wp=";
  ret += currentFp!=nullptr ? currentFp->name : std::string("-");
  ret += " ta=";
  ret += waypointName();
  ret += " body=";
  if(physic.hasBody()) {
    const auto p = physic.position();
    bits(p.x); bits(p.y); bits(p.z);
    }
  ret += "mat=";
  const auto m = visual.transform();
  for(int i=0;i<4;++i)
    for(int j=0;j<4;++j)
      bits(m.at(i,j));
  return ret;
  }

void Npc::syncLogicalBodyState(bool rebuild) {
  logicalBody.sync(*this,rebuild);
  }

uint64_t Npc::pendingSimTick() const {
  return actorSimulation.clock.idleParked ? owner.npcCadenceClock()-actorSimulation.clock.lastIdleTick : actorSimulation.clock.pending;
  }

void Npc::wakeSociety() {
  if(farOpponent && !farFightApplying)
    owner.stopFarFight(*this);
  monsterRestSleeping = false;
  if(societyWalkOwnedValue && !societyWalkApplying)
    releaseSocietyWalk();
  if(restingBody)
    resumeBody();
  if(actorSimulation.clock.idleParked)
    owner.noteIdleNpcChange(*this);
  actorSimulation.clock.walkScheduled = false;
  if(societySleeping)
    owner.wakeSocietyNpc(*this);
  }

void Npc::setExternalControl(bool e) {
  if(externalCtrl!=e)
    wakeSociety();
  externalCtrl = e;
  }

void Npc::setProcessPolicy(NpcProcessPolicy t) {
  if(aiPolicy==t)
    return;
  wakeSociety();
  if(aiPolicy==NpcProcessPolicy::Player)
    runAng = 0;
  aiPolicy=t;
  if(t==NpcProcessPolicy::Player)
    owner.noteNpcRagdollPrepare(*this);
  owner.noteNpcCellChange(*this);
  visual.setTextureOwner(position(),!isPlayer());
  }

void Npc::setSimTierOverride(std::optional<NpcSimTier> t) {
  if(actorSimulation.overrideTier==t)
    return;
  actorSimulation.overrideTier = t;
  owner.noteNpcCellChange(*this);
  }

void Npc::setSimTier(NpcSimTier t) {
  if(actorSimulation.tier!=t || !actorSimulation.assigned)
    owner.invalidateNpcTiers();
  applySimTier(t);
  }

void Npc::applySimTier(NpcSimTier t) {
  if(actorSimulation.tier!=t && (!farOpponent || actorSimulation.assigned))
    wakeSociety();
  actorSimulation.tier = t;
  actorSimulation.assigned = true;
  if(usesSimplifiedMovement() && characterVisual)
    resetCharacterVisualHeight();
  if(t!=NpcSimTier::Simplified)
    owner.noteNpcRagdollPrepare(*this);
  if(!loadedFpReferences)
    return;
  loadedFpReferences = false;
  const bool graph = t==NpcSimTier::Simplified && !isPlayer() && simplifiedMovementEnabled();
  const auto* record = activityEvents.activity;
  const auto* guard = record ? record->point : nullptr;
  if(!graph && !guard)
    return;

  // An exact saved destination identifies the guard's walk and lock. For a pose or an older
  // save without that destination, keep the point nearest to the saved body.
  const auto* savedWalk = (go2.flag==GT_Way || go2.flag==GT_NextFp) ? go2.wp : nullptr;
  const auto* retained=pendingSimpleGoTo();
  const auto* retainedPost=guard && retained && retained->hasExactPoint() ? retained->point : nullptr;
  const auto resolve=[&](const WayPoint* point,const char* reference,bool walk=false) {
    if(point==nullptr || !point->isFreePoint() || (!graph && !point->checkName(guard->point)))
      return point;
    // A graph walk may still be on an intermediate edge while its retained command owns the final post.
    if(walk && retainedPost && retainedPost->name==point->name)
      return retainedPost;
    const WayPoint* nearest=nullptr;
    const WayPoint* exact=nullptr;
    size_t matches=0;
    float distance=std::numeric_limits<float>::max();
    owner.forEachWayPoint([&](const WayPoint& candidate) {
      if(!candidate.isFreePoint() || candidate.name!=point->name)
        return;
      ++matches;
      if(walk && point==savedWalk && guard && candidate.checkName(guard->point) && candidate.position()==go2.pos)
        exact=&candidate;
      const float d=(candidate.position()-loadedFpPosition).quadLength();
      if(d<distance) {
        distance=d;
        nearest=&candidate;
        }
      });
    if(matches<=1)
      return point;
    if(exact)
      nearest=exact;
    if(!graph)
      return nearest;
    owner.noteGraphFpLoadResolution();
    const auto symbol=owner.rules().symbolName(instanceSymbol());
    Log::i("npc_graph_fp_load_resolution npc=",!symbol.empty() ? symbol : displayName(),
           " world_id=",owner.npcId(this)," id=",hnpc->id," fp=",point->name," reference=",reference,
           " candidates=",matches," saved=(",loadedFpPosition.x,",",loadedFpPosition.y,",",loadedFpPosition.z,
           ") resolved=(",nearest->position().x,",",nearest->position().y,",",nearest->position().z,
           ") changed=",nearest!=point);
    return nearest;
    };
  currentFp=resolve(currentFp,"currentFp",true);
  const auto* lock=resolve(currentFpLock.point(),"currentFpLock",true);
  currentFpLock=FpLock(lock,isActivityPoint(lock));
  go2.wp=resolve(go2.wp,"goTo",true);
  WayPath path;
  while(const auto* point=wayPath.pop())
    path.add(*resolve(point,"path"));
  path.reverse();
  wayPath=std::move(path);
  for(auto* queue:{&aiQueue,aiQueueOverlay.get()}) {
    if(queue==nullptr)
      continue;
    bool terminal=queue==&aiQueue && pendingSimpleGoTo()!=nullptr;
    std::vector<AiQueue::AiAction> actions;
    actions.reserve(queue->size());
    while(queue->size()>0) {
      auto action=queue->pop();
      if(!action.hasExactPoint())
        action.point=resolve(action.point,"queue",terminal);
      terminal=false;
      actions.push_back(std::move(action));
      }
    for(auto i=actions.rbegin();i!=actions.rend();++i)
      queue->pushFront(std::move(*i));
    }
  }

void Npc::setWalkMode(WalkBit m) {
  if(walkInterval && m!=wlkMode)
    wakeSociety();
  if(isUsingItemInHand() && !bool(m&WalkBit::WM_Walk))
    interruptItemUse("run");
  //NOTE: other bits are situational, and should not be set directly
  wlkMode = m & (WalkBit::WM_Run | WalkBit::WM_Walk | WalkBit::WM_Sneak);
  }

WalkBit Npc::walkMode() const {
  auto wlk = wlkMode;
  if(mvAlgo.isDive())
    wlk = WalkBit::WM_Dive;
  else if(mvAlgo.isSwim())
    wlk = WalkBit::WM_Swim;
  else if(mvAlgo.isInWater())
    wlk = WalkBit::WM_Water;
  return wlk;
  }

bool Npc::inTransit() const {
  return owner.inTransit(entityId());
  }

bool Npc::isPlayer() const {
  return aiPolicy==NpcProcessPolicy::Player;
  }

bool Npc::startClimb(JumpStatus jump) {
  setPosition(physic.position());
  visual.setAnimRotate(*this,0);
  return mvAlgo.startClimb(jump);
  }

void Npc::refreshMeleeFighter() {
  const auto mode = weaponState();
  const bool melee = mode==WeaponState::Fist || mode==WeaponState::W1H || mode==WeaponState::W2H;
  const auto delta = currentTarget!=nullptr ? currentTarget->position()-position() : Vec3{};
  if(MeleeFighter::qualifies(isPlayer(),melee,isAttack(),currentTarget!=nullptr,
                            currentTarget!=nullptr && currentTarget->isDown(),delta.x*delta.x+delta.z*delta.z)) {
    if(currentTarget->actorSimulation.clock.idleParked)
      owner.noteIdleNpcChange(*currentTarget);
    MeleeFighter::refresh(ensureMeleeCombat().fighter,currentTarget->ensureMeleeCombat().fighter,owner.tickCount());
    owner.noteNpcRagdollPrepare(*this);
    owner.noteNpcRagdollPrepare(*currentTarget);
    }
  }

bool Npc::isMeleeFighter() const {
  return meleeCombat && MeleeFighter::active(meleeCombat->fighter,owner.tickCount(),isPlayer());
  }

bool Npc::hasAutoroll() const {
  auto gl = std::min<uint32_t>(guild(),owner.guildTraits().count());
  return owner.rules().guildVal().disable_autoroll[gl]==0;
  }

void Npc::stopWalkAnimation() {
  if(interactive()==nullptr)
    visual.stopWalkAnim(*this);
  setAnimRotate(0);
  }

Npc *Npc::updateNearestEnemy() {
  if(aiPolicy!=NpcProcessPolicy::AiNormal)
    return nullptr;

  auto* probe = owner.nearestQueryProbe();
  if(probe!=nullptr)
    ++probe->enemyCalls;

  Npc*     ret       = nullptr;
  float    dist      = std::numeric_limits<float>::max();
  bool     retSticky = false;
  uint32_t retOrder  = UINT32_MAX;
  if(nearestEnemy!=nullptr &&
     (!nearestEnemy->isDown() && canSenseNpc(*nearestEnemy,true)!=SensesBit::SENSE_NONE)) {
    ret       = nearestEnemy;
    dist      = qDistTo(*ret);
    retSticky = true;
    }

  const auto& spatial = owner.nearNpcSpatial();
  if(spatial.entries.empty()) {
    nearestEnemy = ret;
    return nearestEnemy;
    }

  const auto& nearList     = owner.npcNearList();
  const float senseRange   = float(sensesRange());
  const float senseRangeSq = senseRange*senseRange;
  const auto  selfPos      = position();
  const float reach        = std::abs(senseRange)+1.f;

  auto visitEntry = [&](const NearNpcSpatial::Entry& e) {
    if(probe!=nullptr)
      ++probe->enemyCandidateVisits;
    const float dx = selfPos.x - e.x;
    const float dz = selfPos.z - e.z;
    if(dx*dx+dz*dz>senseRangeSq)
      return;
    Npc* ptr = nearList[e.nearIdx];
    if(ptr==this)
      return;
    if(probe!=nullptr)
      ++probe->enemyNpcDerefs;
    Npc& n = *ptr;
    const float d = qDistTo(n);
    if(d>dist || (d==dist && (ret==nullptr || retSticky || e.nearIdx>=retOrder)))
      return;
    if(n.isDown() || !isEnemy(n))
      return;
    if(canSenseNpc(n,true)!=SensesBit::SENSE_NONE) {
      ret       = &n;
      dist      = d;
      retSticky = false;
      retOrder  = e.nearIdx;
      }
    };

  int32_t x0 = 0, x1 = 0, z0 = 0, z1 = 0;
  if(spatial.tryQueryBounds(selfPos.x,selfPos.z,reach,spatial.entries.size(),x0,x1,z0,z1)) {
    for(int32_t cz=z0; cz<=z1; ++cz) {
      for(int32_t cx=x0; cx<=x1; ++cx) {
        const auto* bucket = spatial.findBucket(cx,cz);
        if(bucket==nullptr)
          continue;
        for(uint32_t k=bucket->begin; k<bucket->deadBegin; ++k)
          visitEntry(spatial.entries[k]);
        }
      }
    } else {
    for(const auto& e:spatial.entries) {
      visitEntry(e);
      }
    }

  nearestEnemy = ret;
  return nearestEnemy;
  }

Npc* Npc::updateNearestBody() {
  if(aiPolicy!=NpcProcessPolicy::AiNormal)
    return nullptr;

  auto* probe = owner.nearestQueryProbe();
  if(probe!=nullptr)
    ++probe->bodyCalls;

  if(!owner.hasDeadNpcs())
    return nullptr;

  const auto& spatial = owner.nearNpcSpatial();
  if(spatial.deadEntries.empty())
    return nullptr;

  const auto& nearList     = owner.npcNearList();
  Npc*        ret          = nullptr;
  float       dist         = std::numeric_limits<float>::max();
  uint32_t    retOrder     = UINT32_MAX;

  const float senseRange   = float(sensesRange());
  const float senseRangeSq = senseRange*senseRange;
  const auto  selfPos      = position();
  const float reach        = std::abs(senseRange)+1.f;

  auto visitDeadEntry = [&](const NearNpcSpatial::Entry& e) {
    if(probe!=nullptr)
      ++probe->bodyCandidateVisits;
    const float dx = selfPos.x - e.x;
    const float dz = selfPos.z - e.z;
    if(dx*dx+dz*dz>senseRangeSq)
      return;
    if(probe!=nullptr)
      ++probe->bodyNpcDerefs;
    Npc& n = *nearList[e.nearIdx];
    const float d = qDistTo(n);
    if(d>dist || (d==dist && (ret==nullptr || e.nearIdx>=retOrder)))
      return;
    if(!n.isDead())
      return;
    if(canSenseNpc(n,true)!=SensesBit::SENSE_NONE) {
      ret      = &n;
      dist     = d;
      retOrder = e.nearIdx;
      }
    };

  int32_t x0 = 0, x1 = 0, z0 = 0, z1 = 0;
  if(spatial.deadEntries.size()>NearNpcSpatial::DeadLinearLimit &&
     spatial.tryQueryBounds(selfPos.x,selfPos.z,reach,spatial.deadEntries.size(),x0,x1,z0,z1)) {
    for(int32_t cz=z0; cz<=z1; ++cz) {
      for(int32_t cx=x0; cx<=x1; ++cx) {
        const auto* bucket = spatial.findBucket(cx,cz);
        if(bucket==nullptr)
          continue;
        for(uint32_t k=bucket->deadBegin; k<bucket->end; ++k)
          visitDeadEntry(spatial.entries[k]);
        }
      }
    } else {
    for(const auto& e:spatial.deadEntries) {
      visitDeadEntry(e);
      }
    }

  return ret;
  }

bool Npc::tickBenchOverride(uint64_t dt) {
  const auto benchTick = Bench::beforeNpcTick(*this);
  if(benchTick==BenchNpcTick::MeleeDrain) {
    tickAnimationTags();
    if(isAttackAnim())
      mvAlgo.tick(dt,MoveAlgo::WaitMove);
    }
  return benchTick!=BenchNpcTick::Normal;
  }

void Npc::tick(uint64_t dt) {
  if(inTransit())
    return;
  if(tickBenchOverride(dt))
    return;
  updateQuiver();
  updateSimpleMovement();
  NpcLogicalState::Tick logicalTick(*this,dt);
  if(bodyBlood && !bodyBlood->bloodPoolDone && isDead() &&
     owner.tickCount()-bodyBlood->bloodDeathTick>=BloodSpawn::SettleMs) {
    bodyBlood->bloodPoolDone = true;
    BloodSpawn::onDead(owner,*this);
    }
  if(ragdoll || hasBodyImpactPending())
    tickBodyImpact();
  if(itemUseFood) {
    if(itemUseFood->foodPool.remaining!=0)
      tickFoodPool();
    else
      itemUseFood->foodPoolTick = owner.tickCount();
    }
  if(hasMeleeParryState() ||
     (isHuman() && !isDown() && !isLiveRagdollFall() && weaponState()!=WeaponState::NoWeapon))
    tickMeleeParry();
  if(meleeCombat)
    tickMeleeStamina();
  if(hasMeleeChargeActive())
    tickMeleeCharge();
  if(hasMeleeAiSpecial())
    tickMeleeAiSpecial();
  // Only NPCs inserted in the live world are ticked. A restored NPC starts
  // with fresh shadow geometry, never a sweep from its former holding point.
  meleeShadowSuspended = physic.isLogical();
  headInput.reset();
  if(hasMeleePostureWork() && tickMeleePosture(dt))
    return;
  if(highFallRagdoll && tickHighFallRagdoll(dt))
    return;
  if(isPlayer() && tickParkourSkillpacks(dt))
    return;
  if(nonlethalTarget!=size_t(-1) && owner.tickCount()>nonlethalUntil) {
    auto* other = owner.findNpcByInstance(nonlethalTarget);
    if(other==nullptr || (!isAttack() && !isDown() && !other->isAttack() && !other->isDown()))
      nonlethalTarget = size_t(-1);
    }
  static bool dbg = false;
  static int  kId = 432;
  if(dbg && !isPlayer() && hnpc->id!=kId)
    return;

  assert(go2.flag!=GoToHint::GT_Enemy && go2.flag!=GoToHint::GT_EnemyG);

  BodyMovementTrace movementTrace(*this,dt);
  traceCombatSnapshot();
  traceVisibilityDiagnostic("npc_pre_tick");
  // A field can lift an actor before its turn in the NPC list. Admit the queued
  // magical state before ordinary airborne/animation waits, independent of tick order.
  if(isInAir() && hasQueuedPhysicalSpellState(aiQueue))
    nextAiAction(aiQueue,dt);
  if(spellFrozen()) {
    // Script time and the real state callbacks keep running even if the queued freeze
    // animation is waiting in mid-air. B_StopMagicFreeze owns queue cleanup and StandUp.
    lastEventTime = owner.tickCount();
    visual.setNpcEffect(owner,*this,hnpc->effect,hnpc->flags);
    mvAlgo.clearSpeed();
    tickRoutine();
    return;
    }
  if(spellWhirling()) {
    // The vortex may keep the actor airborne for the entire state. Its script
    // loop must still reach B_StopWhirlwind while queued animations wait to land.
    lastEventTime = owner.tickCount();
    tickRoutine();
    mvAlgo.tick(dt);
    return;
    }
  tickAnimationTags();
  if(peeStream)
    tickPeeStream();
  tickFace(dt);

  if(visual.visualSkeleton()!=nullptr && !visual.pose().hasAnim())
    setAnim(AnimationSolver::Idle);

  if(isMeleeAiCharge()) {
    if(isMeleeCharging() && currentTarget!=nullptr)
      implTurnToFai(*currentTarget,dt);
    mvAlgo.clearSpeed();
    mvAlgo.tick(dt,MoveAlgo::WaitMove);
    return;
    }

  if(isMeleeStunned()) {
    tickMeleeStunLook();
    waitForMeleeStamina(dt);
    return;
    }

  if(isDive()) {
    uint32_t gl = guild();
    int32_t  v  = world().rules().guildVal().dive_time[gl]*1000;
    int32_t  t  = diveTime();
    if(v>=0 && t>v+int(dt)) {
      int tickSz = world().rules().npcDamDiveTime();
      if(tickSz>0) {
        t-=v;
        int dmg = t/tickSz - (t-int(dt))/tickSz;
        if(dmg>0) {
          lastHit = nullptr;
          changeAttribute(ATR_HITPOINTS,-dmg,false);
          }
        }
      }
    }

  if(hasAiQueueOverlay())
    nextAiAction(*aiQueueOverlay,dt);

  if(tickCast(dt))
    return;

  if(!isDead()) {
    if(hnpc->attribute[ATR_REGENERATEHP]!=0)
      tickRegen(ATR_HITPOINTS,ATR_HITPOINTSMAX,hnpc->attribute[ATR_REGENERATEHP],dt);
    if(hnpc->attribute[ATR_REGENERATEMANA]!=0)
      tickRegen(ATR_MANA,ATR_MANAMAX,hnpc->attribute[ATR_REGENERATEMANA],dt);
    }

  tickAttention();

  // an archer aiming by hand draws, holds and reloads through the fight AI's waits (game/archerai)
  if(!isPlayer() && ranged && !ranged->archAi.idle())
    ranged->archAi.tick(*this,dt);

  if(BodyController::tick(*this,dt))
    return;
  if(NpcKeys::tick(*this,dt))
    return;

  if(isMeleeCharging()) {
    mvAlgo.clearSpeed();
    mvAlgo.tick(dt,MoveAlgo::WaitMove);
    return;
    }

  const bool physicalMovement = ragdoll ||
      (!physic.isLogical() && Settings::physicsFlags().ragdoll && isDown() && !isRagdollLegacyDown() && !isRagdollRecovering());

  // A nearby impact briefly interrupts idle work, including an AI_Wait. Combat,
  // conversation and sleep immediately regain control if they begin meanwhile.
  if(physicsNoise && physicsNoise->noiseUntil>owner.tickCount()) {
    if(Settings::physicsFlags().physicsNoise && canHearPhysicsNoise()) {
      if(prepareTurn()) {
        const auto direction = physicsNoise->noisePosition-position();
        implTurnTo(direction.x,direction.z,AnimationSolver::TurnType::Std,dt);
        }
      mvAlgo.tick(dt,MoveAlgo::WaitMove);
      return;
      }
    physicsNoise->noiseUntil = 0;
    }

  if(physicsNoise && physicsNoise->investigationUntil!=0 && tickPhysicsInvestigation(dt))
    return;

  // Ahead of the walk and the queue, which keep the routine tick out (world/activityevents.h).
  if(activityEvents.activity!=nullptr)
    tickActivityDeadline();

  if(aniWaitTime<owner.tickCount() && aniWaitTime==logicalBody.nativeWaitEnd)
    logicalBody.waitReleased(owner.tickCount());
  const bool fearActive = hasStatusEffectsFlag && !isPlayer() && !isDead() && !isDown() &&
                          owner.statuses().hasControlFlag(this, StatusControlFlag::Flee);
  if((waitTime>=owner.tickCount() && !fearActive && !statusFleeActive) ||
     aniWaitTime>=owner.tickCount() || outWaitTime>owner.tickCount()) {
    traceCombatGate("tick_wait_or_animation_lock");
    if(physicalMovement)
      return;
    if(!isPlayer() && go2.flag!=GT_Flee && faiWaitTime<owner.tickCount() && currentTarget!=nullptr) {
      const bool magnetHeading = visual.pose().isAttackAnim() && meleeShadow && meleeShadow->window && meleeShadow->physicsHits &&
                                 meleeShadow->magnet.eligible;
      if(!magnetHeading)
        implTurnToFai(*currentTarget,dt);
      }
    if(!restingBodySuspended())
      mvAlgo.tick(dt,MoveAlgo::WaitMove);
    return;
    }

  if(physicalMovement) {
    // Keep the ordinary AI barriers above; native bodies alone own gravity/root movement.
    implAiTick(dt);
    return;
    }

  if(!isDown()) {
    if(visual.hasGaze()) {
      // the gaze turns the head and the body (gazeTarget): the old turn of the head goes back
      if(visual.pose().headRotation()!=Vec2())
        implHeadBack(dt);
      } else {
      if(currentLookAtNpc!=nullptr)
        implLookAtNpc(dt);
      if(currentLookAt!=nullptr)
        implLookAtWp(dt);
      }

    if(hasStatusEffectsFlag || statusFleeActive) {
      if(fearActive) {
        statusFleeActive = true;
        waitTime = 0;
        if(currentTarget == nullptr) {
          if(Npc* pl = owner.player(); pl != nullptr && pl != this)
            setTarget(pl);
          }
        if(currentTarget != nullptr) {
          if(currentInteract != nullptr && !setInteraction(nullptr)) {
            if(!bodySuspended() || logicalPhysics())
              mvAlgo.tick(dt);
            return;
            }
          attachToPoint(nullptr);
          implAiFlee(dt);
          if(!bodySuspended() || logicalPhysics())
            mvAlgo.tick(dt);
          return;
          }
        } else if(statusFleeActive) {
        statusFleeActive = false;
        if(go2.flag == GT_Flee)
          clearGoTo();
        setAnim(Anim::Idle);
        }
      }

    if((currentTarget!=nullptr || (meleeCombat && (meleeCombat->paradeTiming || meleeCombat->aiDodgeTiming))) && implAttack(dt))
      return;

    if((!go2.empty() || aiQueue.size()!=0) && implGoTo(dt)) {
      if(go2.flag==GT_Flee)
        implAiTick(dt);
      return;
      }
    }

  if(!bodySuspended() || logicalPhysics())
    mvAlgo.tick(dt);
  implAiTick(dt);
  }

bool Npc::prepareTurn() {
  if(usesGraphMovement()) {
    // A dialogue can queue a heading before its next line. Turn only the
    // angle; its native body layers retain ownership between voiced lines.
    if(nativeBodyAction())
      return GameHost::inst().isNpcInDialog(*this);
    visual.stopWalkAnim(*this);
    setAnimRotate(0);
    if(!visual.pose().hasAnim())
      setAnim(Anim::Idle);
    if(visual.pose().bodyState()==BS_STAND)
      simpleMovement.body = BS_STAND;
    return true;
    }
  const auto st = bodyStateMasked();
  if(interactive()==nullptr && (st==BS_WALK || st==BS_SNEAK)) {
    visual.stopWalkAnim(*this);
    setAnimRotate(0);
    return false;
    }
  if(interactive()==nullptr) {
    visual.stopWalkAnim(*this);
    visual.stopDlgAnim(*this);
    }
  return true;
  }

bool Npc::hasQueuedPhysicalSpellState(const AiQueue& queue) const {
  if(!Settings::physicsFlags().spellPhysics)
    return false;
  const auto* action = queue.front();
  if(action==nullptr || action->act!=AI_StartState)
    return false;
  const auto traits = owner.rules().aiStateTraits(action->func);
  return traits.has(AiStateTraits::Frozen) || traits.has(AiStateTraits::Whirling);
  }

void Npc::setTarget(Npc *t) {
  if(t && (t->inTransit() || inTransit()))
    t=nullptr;
  if(!BodyController::owns(*this) && currentTarget!=t)
    BodyController::takeover(*this,"target_changed");
  if(BodyController::owns(*this) && currentTarget!=t) {
    const auto bodyTargetId=t ? BodyObservations::entityId(*t) : 0;
    BodyController::deferNative(*this,[this,bodyTargetId] { setTarget(BodyObservations::findEntity(bodyTargetId)); });
    return;
    }
  if(t!=nullptr)
    stopPhysicsInvestigation(false);
  if(currentTarget==t)
    return;

  wakeSociety();
  if(t!=nullptr) {
    t->wakeSociety();
    resumeBody();
    t->resumeBody();
    }
  currentTarget = t;
  owner.noteNpcCellChange(*this);
  owner.noteNpcCombat(*this);
  if(!go2.empty() && !isPlayer())
    clearGoTo();
  }

Npc *Npc::target() const {
  return currentTarget;
  }

void Npc::clearNearestEnemy() {
  nearestEnemy = nullptr;
  }

void Npc::setOther(Npc *ot) {
  if(isTalk() && ot && !ot->isPlayer())
    Log::e("unxepected perc acton");
  currentOther = ot;
  }

void Npc::setVictim(Npc* ot) {
  currentVictim = ot;
  }

bool Npc::isTargetableBySpell(TargetType t) const {
  if(bool(t&(TARGET_TYPE_ALL|TARGET_TYPE_NPCS)))
    return true;

  const auto gil = trueGuild();

  const auto G2_UNDEAD = owner.guildTraits().has(gil,GuildTraits::Undead);

  if(bool(t&TARGET_TYPE_HUMANS) && isHuman())
    return true;
  if(bool(t&TARGET_TYPE_ORCS) && owner.guildTraits().has(gil,GuildTraits::Orc))
    return true;
  if(bool(t&TARGET_TYPE_UNDEAD) && G2_UNDEAD)
    return true;

  return false;
  }

bool Npc::checkGoToNpcdistance(const Npc &other) {
  return fightAlgo().isInAttackRange(*this,other,owner.rules());
  }

bool Npc::isEnemy(const Npc &other) const {
  if(inTransit() || other.inTransit())
    return false;
  return owner.rules().personAttitude(*this,other)==ATT_HOSTILE;
  }

void Npc::refreshAiStateStatus() {
  aiState.traits = owner.rules().aiStateTraits(aiState.funcIni);
  owner.syncDeadNpc(*this);
  if(isDown() || spellFrozen())
    owner.noteNpcRagdollPrepare(*this);
  }

void Npc::noteFarIdleVisible() {
  if(const auto gen = owner.farIdleViewGeneration(); gen!=0) {
    farIdleVisibleGen    = gen;
    farIdleVisiblePos    = position();
    farIdleVisibleBounds = visual.boundsVersion();
    }
  }

void Npc::processDefInvTorch() {
  if(invTorch || isUsingTorch()) {
    visual.setTorch(invTorch,owner);
    invTorch = !invTorch;
    }
  }

void Npc::setDetectedMob(Interactive* id) {
  moveMob         = id;
  moveMobCacheKey = position();
  }

Interactive* Npc::detectedMob() const {
  if(currentInteract!=nullptr)
    return currentInteract;
  if((moveMobCacheKey-position()).quadLength()<10.f*10.f)
    return moveMob;
  return nullptr;
  }

bool Npc::isAiQueueEmpty() const {
  return !isPhysicsInvestigating() && aiQueue.size()==0 &&
         go2.empty() &&
         waitTime<owner.tickCount();
  }
