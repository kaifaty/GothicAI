#include "residentdistrict_internal.h"

#include "game/aistatetraits.h"
#include "game/gamerules.h"
#include "game/inventory.h"
#include "game/serialize.h"
#include "objects/interactive.h"
#include "objects/item.h"
#include "objects/npc.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>
#include <utility>

using namespace residentdistrict_detail;

namespace {

using InvList = std::vector<std::pair<std::string,uint32_t>>;
using InvDelta = std::vector<std::pair<std::string,ItemCorrection>>;

InvList snapshotInventory(const World& owner, const Npc& npc) {
  std::map<std::string,uint32_t> counts;
  for(auto it = npc.inventory().iterator(Inventory::T_Inventory); it.isValid(); ++it) {
    const auto sym = owner.rules().symbolName(it->clsId());
    if(sym.empty())
      continue;
    counts[std::string(sym)] += uint32_t(it.count());
    }
  InvList out;
  out.reserve(counts.size());
  for(auto& [k,v]:counts)
    out.emplace_back(k,v);
  return out;
  }

InvDelta diffInventory(const InvList& base, const InvList& cur) {
  InvDelta out;
  size_t i = 0, j = 0;
  while(i<base.size() || j<cur.size()) {
    if(j==cur.size() || (i<base.size() && base[i].first<cur[j].first)) {
      const int32_t d = -int32_t(base[i].second);
      if(d!=0)
        out.emplace_back(base[i].first,ItemCorrection{d});
      ++i;
      } else if(i==base.size() || cur[j].first<base[i].first) {
      const int32_t d = int32_t(cur[j].second);
      if(d!=0)
        out.emplace_back(cur[j].first,ItemCorrection{d});
      ++j;
      } else {
      const int32_t d = int32_t(cur[j].second)-int32_t(base[i].second);
      if(d!=0)
        out.emplace_back(cur[j].first,ItemCorrection{d});
      ++i;
      ++j;
      }
    }
  return out;
  }

void correctItems(Npc& npc, size_t cls, const ItemCorrection& c) {
  const uint32_t have = uint32_t(npc.itemCount(cls));
  const uint32_t want = c.apply(have);
  if(want>have)
    npc.addItem(cls,want-have);
  else if(want<have)
    npc.delItem(cls,have-want);
  }

std::string_view fallbackSchemeForState(std::string_view state) {
  if(state=="ZS_SIT_BENCH")
    return "BENCH";
  if(state=="ZS_SIT_CHAIR")
    return "CHAIR";
  if(state=="ZS_SLEEP")
    return "BEDHIGH";
  if(state=="ZS_SMITH_WEAPON")
    return "BSANVIL";
  if(state=="ZS_COOK_CAULDRON")
    return "CAULDRON";
  return {};
  }

Society::Combat::Millis scaleRealMs(double realMs, double clockRate) {
  const double r = clockRate>0.0 ? clockRate : 14.5;
  return std::max<Society::Combat::Millis>(1,Society::Combat::Millis(std::llround(realMs*r)));
  }

void buildCombatProfileAndActor(World& owner, uint32_t globalId, uint32_t side, uint32_t profileIdx,
                                uint32_t targetId, Npc* npc, const std::array<float,3>& pos,
                                int32_t overrideHp, double clockRate,
                                Society::Combat::AttackProfile& prof, Society::Combat::Combatant& actor) {
  using namespace Society::Combat;
  prof = AttackProfile{};
  prof.calibrated          = true;
  prof.minDamage           = 5;
  prof.normalDamageDivisor = 10;
  prof.hitPermille         = 650;

  actor = Combatant{};
  actor.id              = globalId;
  actor.side            = side;
  actor.profile         = profileIdx;
  actor.target          = targetId;
  actor.position        = {int32_t(std::lround(pos[0])),int32_t(std::lround(pos[2]))};
  actor.moveCmPerSecond = std::max<int32_t>(10,int32_t(std::lround(350.0/(clockRate>0.0 ? clockRate : 14.5))));
  actor.state           = ActorState::Active;
  actor.readyAt         = 0;

  if(npc!=nullptr) {
    const int32_t baseHp = std::max<int32_t>(1,npc->attribute(ATR_HITPOINTS));
    actor.hp       = overrideHp>=0 ? std::max<int32_t>(1,overrideHp) : baseHp;
    actor.strength = std::max<int32_t>(0,npc->attribute(ATR_STRENGTH));
    actor.mana     = std::max<int32_t>(0,npc->attribute(ATR_MANA));
    for(size_t k=0; k<actor.protection.size(); ++k)
      actor.protection[k] = npc->protection(Protection(k));

    Item* weap = npc->currentMeleeWeapon();
    if(!weap)
      weap = npc->activeWeapon();
    if(weap!=nullptr && !npc->isMonster()) {
      const bool is2h = weap->is2H();
      prof.kind     = AttackKind::HumanMelee;
      prof.rangeCm  = std::max<int32_t>(120,weap->swordLength()+100);
      prof.windup   = scaleRealMs(is2h ? 500.0 : 400.0,clockRate);
      prof.recovery = scaleRealMs(is2h ? 2482.0 : 2185.0,clockRate);
      const int32_t hc = npc->hitChance(is2h ? TALENT_2H : TALENT_1H);
      prof.criticalPermille = uint16_t(std::clamp(hc*10,50,1000));
      const auto& h = weap->handle();
      for(size_t d=0; d<DamageType::NUM && d<prof.damage.size(); ++d) {
        if(h.damage[d]>0) {
          prof.damage[d] = h.damage[d];
          prof.damageMask |= uint8_t(1u<<d);
          }
        }
      if(prof.damageMask==0) {
        const int32_t total = std::max<int32_t>(10,h.damage_total);
        const uint32_t mask = uint32_t(h.damage_type) & 0xFFu;
        if(mask!=0) {
          for(size_t d=0; d<DamageType::NUM && d<prof.damage.size(); ++d) {
            if(mask & (1u<<d)) {
              prof.damage[d] = total;
              prof.damageMask |= uint8_t(1u<<d);
              break;
              }
            }
          }
        if(prof.damageMask==0) {
          prof.damage[DamageType::EDGE] = total;
          prof.damageMask = uint8_t(1u<<DamageType::EDGE);
          }
        }
      } else {
      const bool monster = npc->isMonster();
      prof.kind             = monster ? AttackKind::BeastMelee : AttackKind::HumanMelee;
      prof.rangeCm          = 150;
      prof.windup           = scaleRealMs(350.0,clockRate);
      prof.recovery         = scaleRealMs(1823.0,clockRate);
      prof.criticalPermille = monster ? 1000 : 100;
      prof.damage[DamageType::BLUNT] = std::max<int32_t>(10,actor.strength);
      prof.damageMask                = uint8_t(1u<<DamageType::BLUNT);
      }
    } else {
    actor.hp       = overrideHp>=0 ? std::max<int32_t>(1,overrideHp) : 40;
    actor.strength = 20;
    prof.kind             = AttackKind::HumanMelee;
    prof.rangeCm          = 160;
    prof.windup           = scaleRealMs(400.0,clockRate);
    prof.recovery         = scaleRealMs(2185.0,clockRate);
    prof.criticalPermille = 150;
    prof.damage[DamageType::EDGE] = 20;
    prof.damageMask               = uint8_t(1u<<DamageType::EDGE);
    }
  (void)owner;
  }

void startNativeAttack(World& owner, Npc& attacker, Npc& target, bool lethal) {
  if(attacker.isDead() || target.isDead())
    return;
  const auto zsAttack = owner.rules().findFunction(attacker.isMonster() ? "ZS_MM_ATTACK" : "ZS_ATTACK");
  if(!zsAttack.isValid())
    return;
  if(lethal) {
    const int32_t reasonIdx = owner.rules().intSymbol("AIV_ATTACKREASON",-1);
    const int32_t killVal   = owner.rules().intSymbol("AR_KILL",-1);
    if(reasonIdx>=0 && killVal>=0 && size_t(reasonIdx)<std::size(attacker.handle().aivar))
      attacker.handle().aivar[size_t(reasonIdx)] = killVal;
    }
  attacker.clearAiQueue();
  attacker.setExternalControl(false);
  attacker.setOther(&target);
  attacker.setVictim(nullptr);
  attacker.setTarget(&target);
  if(!lethal && !attacker.isMonster())
    attacker.setNonlethalFight(target);
  attacker.startState(zsAttack,"",gtime::endOfTime(),true);
  attacker.setOther(&target);
  attacker.setTarget(&target);
  if(attacker.weaponState()==WeaponState::NoWeapon)
    attacker.aiPush(AiQueue::aiDrawWeapon());
  }

}

void ResidentDistrict::initCombat(int64_t nowMs) {
  combat = std::make_unique<CombatState>(nowMs);
  }

size_t ResidentDistrict::activeEncounterCount() const {
  return combat ? combat->activeIds.size() : 0;
  }

size_t ResidentDistrict::resolvedEncounterCount() const {
  return combat ? combat->totalResolved : 0;
  }

size_t ResidentDistrict::combatEventCount() const {
  return combat ? combat->totalEvents : 0;
  }

size_t ResidentDistrict::liveToFarCombatCount() const {
  return combat ? combat->totalLiveToFar : 0;
  }

size_t ResidentDistrict::farToLiveCombatCount() const {
  return combat ? combat->totalFarToLive : 0;
  }

uint64_t ResidentDistrict::lastCombatNs() const {
  return combat ? combat->lastCombatNs : 0;
  }

uint64_t ResidentDistrict::maxCombatNs() const {
  return combat ? combat->maxCombatNs : 0;
  }

Npc* ResidentDistrict::body(uint32_t id) const {
  if(auto it = bodies.find(id); it!=bodies.end())
    return it->second.npc;
  return nullptr;
  }

bool ResidentDistrict::inCombat(uint32_t id) const {
  return combat && combat->encounters.owner(id).has_value();
  }

int32_t ResidentDistrict::residentOverrideHp(uint32_t globalId) const {
  if(auto it = overrides.find(globalId); it!=overrides.end())
    return it->second.hp;
  return -1;
  }

std::optional<Society::Time> ResidentDistrict::nextCombatWakeSec() const {
  if(!combat)
    return {};
  if(const auto next = combat->encounters.nextAt())
    return Society::Time((*next)/1000);
  return {};
  }

void ResidentDistrict::applyMaterializedOverrides(World& owner, uint32_t globalId, Npc& npc,
                                                  std::vector<std::pair<std::string,uint32_t>>& outBaseItems) {
  outBaseItems = snapshotInventory(owner,npc);
  applyOverrideBody(owner,globalId,npc);
  auto ov = overrides.find(globalId);
  if(ov!=overrides.end() && !ov->second.statuses.empty()) {
    const uint64_t nowMs   = owner.tickCount();
    const uint64_t elapsed = nowMs>ov->second.statusSavedAtMs ? (nowMs - ov->second.statusSavedAtMs) : uint64_t(0);
    owner.statuses().fastForwardAndRestore(&npc,ov->second.statuses,elapsed,nowMs);
    ov->second.statuses.clear();
    ov->second.statusSavedAtMs = 0;
    }
  }

void ResidentDistrict::applyOverrideBody(World& owner, uint32_t globalId, Npc& npc) const {
  const auto ov = overrides.find(globalId);
  if(ov==overrides.end())
    return;
  if(ov->second.hp>=0) {
    const int32_t delta = ov->second.hp-npc.attribute(ATR_HITPOINTS);
    if(delta!=0)
      npc.changeAttribute(ATR_HITPOINTS,delta,false);
    }
  for(const auto& [sym,correction]:ov->second.inventoryDelta)
    if(const size_t cls = owner.rules().findSymbolIndex(sym); cls!=size_t(-1))
      correctItems(npc,cls,correction);
  }

void ResidentDistrict::recordDematerializedOverride(const World& owner, uint32_t globalId,
                                                    const ActiveBody& body, Npc& npc) {
  const bool dead     = npc.isDead();
  const int32_t hp    = npc.attribute(ATR_HITPOINTS);
  const int32_t maxHp = npc.attribute(ATR_HITPOINTSMAX);
  const auto curItems = snapshotInventory(owner,npc);
  auto delta          = diffInventory(body.baseItems,curItems);
  std::vector<StatusEffectSystem::SavedInstance> savedStatuses;
  if(!dead && npc.hasStatusEffects())
    savedStatuses = owner.statuses().snapshotFor(&npc,owner.tickCount());
  if(dead || hp<maxHp || !delta.empty() || !savedStatuses.empty()) {
    auto& ov = overrides[globalId];
    ov.hp              = hp;
    ov.dead            = dead;
    ov.inventoryDelta  = std::move(delta);
    ov.statusSavedAtMs = savedStatuses.empty() ? uint64_t(0) : owner.tickCount();
    ov.statuses        = std::move(savedStatuses);
    } else {
    overrides.erase(globalId);
    }
  }

bool ResidentDistrict::modifyInventory(World& owner, uint32_t id, std::string_view itemSym, int32_t delta) {
  if(id>=totalResidents || delta==0 || itemSym.empty())
    return false;
  const size_t cls = owner.rules().findSymbolIndex(itemSym);
  if(cls==size_t(-1))
    return false;
  if(auto it = bodies.find(id); it!=bodies.end() && it->second.npc!=nullptr) {
    correctItems(*it->second.npc,cls,ItemCorrection{delta});
    return true;
    }
  auto& ov = overrides[id];
  const std::string sym(owner.rules().symbolName(cls));
  auto it = std::lower_bound(ov.inventoryDelta.begin(),ov.inventoryDelta.end(),sym,
                             [](const auto& kv, const std::string& k) { return kv.first<k; });
  if(it==ov.inventoryDelta.end() || it->first!=sym)
    it = ov.inventoryDelta.emplace(it,sym,ItemCorrection{});
  it->second.add(delta);
  if(it->second.isNone())
    ov.inventoryDelta.erase(it);
  if(ov.hp<0 && !ov.dead && ov.inventoryDelta.empty())
    overrides.erase(id);
  return true;
  }

ItemCorrection ResidentDistrict::itemCorrection(uint32_t id, std::string_view itemSym) const {
  auto it = overrides.find(id);
  if(it==overrides.end())
    return {};
  for(const auto& [sym,d]:it->second.inventoryDelta)
    if(sym==itemSym)
      return d;
  return {};
  }

void ResidentDistrict::bindPlaceReservation(World& owner, const Society::Sim& sim, const Society::World& data,
                                            uint32_t slot, Npc& npc, bool moving) {
  if(moving || npc.isDead())
    return;
  std::string_view scheme;
  std::string_view fpName;
  if(sim.config.decisions) {
    if(Society::Mode(sim.s.mode[slot])==Society::Mode::Chosen) {
      if(const auto* act = Society::chosenActivity(sim.s,slot)) {
        if(act->object!=Society::NoObject && act->object<data.objects.size())
          scheme = data.objects.scheme[act->object];
        else if(act->point!=Society::NoPoint && act->point<data.points.size())
          fpName = data.points.name[act->point];
        }
      } else {
      const uint32_t rt = sim.s.routineTarget[slot];
      if(rt!=Society::NoObject) {
        if(Society::targetIsPoint(rt)) {
          const uint32_t pid = Society::targetId(rt);
          if(pid<data.points.size())
            fpName = data.points.name[pid];
          } else {
          const uint32_t oid = Society::targetId(rt);
          if(oid<data.objects.size())
            scheme = data.objects.scheme[oid];
          }
        }
      }
    }
  if(scheme.empty() && fpName.empty()) {
    const uint32_t place = sim.s.place[slot];
    if(place<data.points.size() && data.points.free[place])
      fpName = data.points.name[place];
    else if(sim.s.state[slot]!=Society::NoState && sim.s.state[slot]<data.stateNames.size())
      scheme = fallbackSchemeForState(data.stateNames[sim.s.state[slot]]);
    }

  if(!scheme.empty()) {
    if(auto* mob = owner.availableMob(npc,scheme)) {
      if(npc.setInteraction(mob,true)) {
        ++totalReservationsBound;
        return;
        }
      }
    }
  if(!fpName.empty()) {
    if(const auto* fp = owner.findFreePoint(npc,fpName)) {
      npc.attachToPoint(fp);
      ++totalReservationsBound;
      return;
      }
    }
  }

void ResidentDistrict::releasePlaceReservation(Npc& npc) {
  if(npc.interactive()!=nullptr) {
    npc.setInteraction(nullptr,true);
    if(npc.interactive()!=nullptr)
      npc.quitInteraction();
    }
  npc.attachToPoint(nullptr);
  }

std::string_view ResidentDistrict::name(FightStart start) {
  switch(start) {
    case FightStart::Started:   return "started";
    case FightStart::Unknown:   return "unknown";
    case FightStart::Dead:      return "dead";
    case FightStart::Down:      return "down";
    case FightStart::InFight:   return "in_fight";
    case FightStart::HasBody:   return "has_body";
    case FightStart::OnTheWay:  return "on_the_way";
    case FightStart::Asleep:    return "asleep";
    case FightStart::Apart:     return "apart";
    case FightStart::NoProfile: return "no_profile";
    case FightStart::OldTime:   return "old_time";
    }
  return "unknown";
  }

size_t ResidentDistrict::instanceSymbol(const World& owner, uint32_t id) const {
  const auto [r,local]  = homeLocate(id);
  const uint32_t clock  = r->tpl->clockOf(local);
  const auto&    loaded = r->tpl->clockInstanceSymbols;
  return clock<loaded.size() ? loaded[clock] : owner.rules().findSymbolIndex(residentInstanceId(id));
  }

// The resident as its body would come, outside the world: the actor of the same name there may be hurt or armed
// otherwise, and World::removeNpc keeps what it removes.
std::unique_ptr<Npc> ResidentDistrict::makeFighter(World& owner, uint32_t id, const std::array<float,3>& pos) const {
  const size_t instance = instanceSymbol(owner,id);
  if(instance==size_t(-1))
    return nullptr;
  auto npc = std::make_unique<Npc>(owner,instance,"");
  npc->setPosition(pos[0],pos[1],pos[2]);
  owner.rules().invokeRefreshAtInsert(*npc);
  applyOverrideBody(owner,id,*npc);
  npc->autoEquipWeapons();
  // A new npc takes the name of its instance in the scripts: give it back.
  if(auto* named = owner.findNpcByInstance(instance))
    owner.rules().bindNpc(named->handlePtr());
  return npc;
  }

std::array<float,3> ResidentDistrict::residentPosition(uint32_t id, int64_t nowMs) const {
  if(const auto* npc = body(id)) {
    const auto p = npc->position();
    return {p.x,p.y,p.z};
    }
  const auto loc = currentLocate(id);
  waitRegionFront(*loc.region);
  auto& sim = loc.region->front->sim;
  sim.s.now = std::max(sim.s.now,Society::Time(nowMs/1000));
  return Society::location(sim,loc.slot,uint16_t(nowMs%1000)).at;
  }

// What keeps a resident without a body out of a fight of its own.
ResidentDistrict::FightStart ResidentDistrict::fightObstacle(const World& owner, uint32_t id) const {
  if(bodies.contains(id))
    return FightStart::HasBody; // its fight is the native one
  if(const int32_t hp = residentOverrideHp(id); hp>=0 && hp<=1)
    return FightStart::Down;
  const auto loc = currentLocate(id);
  waitRegionFront(*loc.region);
  const auto& s = loc.region->front->sim.s;
  if((s.flags[loc.slot]&Society::Moving)!=0 || activeJourneys.contains(id))
    return FightStart::OnTheWay; // at a border too, waiting to be let through
  if(const auto state = s.state[loc.slot]; state!=Society::NoState) {
    const auto traits = AiStateTraits::named(loc.region->tpl->data.stateNames.at(state));
    if(traits.has(AiStateTraits::Asleep) || traits.has(AiStateTraits::RestingBody))
      return FightStart::Asleep;
    }
  return instanceSymbol(owner,id)==size_t(-1) ? FightStart::NoProfile : FightStart::Started;
  }

ResidentDistrict::FightStart ResidentDistrict::startEncounter(World& owner, uint32_t idA, uint32_t idB, bool lethal) {
  if(idA==idB || idA>=totalResidents || idB>=totalResidents)
    return FightStart::Unknown;
  // Where they are now, not where the last tick has left them.
  const int64_t nowMs = int64_t(owner.time().toInt());
  advance(Society::Time(nowMs/1000));
  catchUp(idA,Society::Time(nowMs/1000));
  catchUp(idB,Society::Time(nowMs/1000));
  tickCombat(nowMs);
  if(isDeadResident(idA) || isDeadResident(idB))
    return FightStart::Dead;
  if(inCombat(idA) || inCombat(idB))
    return FightStart::InFight;
  const auto locA = currentLocate(idA), locB = currentLocate(idB);
  if(locA.inTransit || locB.inTransit || !locA.region || !locB.region)
    return FightStart::OnTheWay;
  for(const uint32_t id:{idA,idB})
    if(const auto obstacle = fightObstacle(owner,id); obstacle!=FightStart::Started)
      return obstacle;
  // Regions may lie over each other in the coordinates.
  if(locA.region!=locB.region)
    return FightStart::Apart;
  const auto a = residentPosition(idA,nowMs), b = residentPosition(idB,nowMs);
  if(!((Tempest::Vec3(a[0],a[1],a[2])-Tempest::Vec3(b[0],b[1],b[2])).quadLength()<=MeetDistance*MeetDistance))
    return FightStart::Apart;
  return beginEncounter(owner,idA,idB,lethal,false);
  }

ResidentDistrict::FightStart ResidentDistrict::startTrainingEncounter(World& owner, uint32_t idA, uint32_t idB, bool lethal) {
  return beginEncounter(owner,idA,idB,lethal,true);
  }

ResidentDistrict::FightStart ResidentDistrict::beginEncounter(World& owner, uint32_t idA, uint32_t idB, bool lethal, bool training) {
  if(idA==idB || idA>=totalResidents || idB>=totalResidents)
    return FightStart::Unknown;
  if(isDeadResident(idA) || isDeadResident(idB))
    return FightStart::Dead;
  const int64_t nowMs = int64_t(owner.time().toInt());
  if(!combat)
    initCombat(nowMs);
  if(inCombat(idA) || inCombat(idB))
    return FightStart::InFight;
  for(const uint32_t id:{idA,idB})
    if(const auto loc = currentLocate(id); loc.inTransit || !loc.region)
      return FightStart::OnTheWay;

  tickCombat(nowMs);
  if(nowMs<combat->clockMs)
    return FightStart::OldTime;

  const auto posA = residentPosition(idA,nowMs);
  auto       posB = residentPosition(idB,nowMs);
  Npc *npcA = body(idA), *npcB = body(idB);
  if(training && (npcA==nullptr || npcB==nullptr)) {
    const float dx = posB[0]-posA[0], dz = posB[2]-posA[2];
    if(dx*dx+dz*dz>1000.f*1000.f)
      posB = {posA[0]+200.f,posA[1],posA[2]};
    }
  std::unique_ptr<Npc> ownA, ownB;
  if(npcA==nullptr)
    npcA = (ownA = makeFighter(owner,idA,posA)).get();
  if(npcB==nullptr)
    npcB = (ownB = makeFighter(owner,idB,posB)).get();
  if(!training && (npcA==nullptr || npcB==nullptr))
    return FightStart::NoProfile;

  std::array<Society::Combat::AttackProfile,2> profiles{};
  std::array<Society::Combat::Combatant,2>     actors{};
  buildCombatProfileAndActor(owner,idA,0,0,idB,npcA,posA,
                             bodies.contains(idA) ? -1 : residentOverrideHp(idA),rate,profiles[0],actors[0]);
  buildCombatProfileAndActor(owner,idB,1,1,idA,npcB,posB,
                             bodies.contains(idB) ? -1 : residentOverrideHp(idB),rate,profiles[1],actors[1]);

  const uint32_t encId = combat->nextEncounterId++;
  const uint64_t seed = (uint64_t(nowMs)<<20) ^ (uint64_t(idA)*0x9e3779b97f4a7c15ull) ^
                        (uint64_t(idB)*0xbf58476d1ce4e5b9ull) ^ uint64_t(encId);
  constexpr Society::Combat::Millis CombatDeadlineMs = 30*60*1000;
  auto enc = Society::Combat::start(combat->clockMs,combat->clockMs+CombatDeadlineMs,lethal,seed,actors,profiles,false);
  combat->encounters.insert(encId,std::move(enc));
  combat->activeIds.insert(encId);
  combat->lethalByEnc[encId] = lethal;
  recomputeNextWake();
  return FightStart::Started;
  }

void ResidentDistrict::tickCombat(int64_t nowMs) {
  if(!combat)
    return;
  if(nowMs<combat->clockMs)
    return;
  if(combat->activeIds.empty()) {
    if(nowMs>combat->clockMs) {
      combat->encounters.runNext(nowMs);
      combat->clockMs = nowMs;
      }
    return;
    }

  const auto start = Clock::now();
  auto markDeadInSim = [&](uint32_t gid) {
    cancelJourney(gid);
    const auto loc = currentLocate(gid);
    if(loc.inTransit || !loc.region)
      return;
    Region* r = loc.region;
    if(!loc.guest && r->tpl->countOf(loc.slot)!=1)
      return;
    waitRegionFront(*r);
    discardRegionPrepared(*r);
    auto& tl = *r->front;
    const Society::Time nowSec = Society::Time(nowMs/1000);
    if(tl.sim.s.now<nowSec)
      tl.advance(nowSec);
    Society::syncActor(tl.sim,loc.slot,{tl.sim.s.place[loc.slot],true});
    tl.updateLocation(loc.slot);
    tl.collectMassArrivals();
    r->due = r->nextMassDeadline(nowSec);
    r->refreshCache();
    syncRegionHeaps(*r);
    recomputeNextWake();
    };

  auto syncActorFromEnc = [&](const Society::Combat::Combatant& c) {
    auto& ov = overrides[c.id];
    if(c.state==Society::Combat::ActorState::Dead) {
      const bool newlyDead = !ov.dead;
      ov.dead = true;
      ov.hp   = 0;
      if(newlyDead)
        markDeadInSim(c.id);
      } else if(c.state==Society::Combat::ActorState::KnockedOut) {
      ov.hp = std::max<int32_t>(1,c.hp);
      } else {
      ov.hp = std::max<int32_t>(0,c.hp);
      }
    };

  while(auto stepped = combat->encounters.runNext(nowMs)) {
    const uint32_t encId = stepped->first;
    const auto& ev       = *stepped->second;
    ++combat->totalEvents;

    const auto& enc = combat->encounters.at(encId);
    for(const auto& ch:ev.changes) {
      for(const auto& c:enc.actors()) {
        if(c.id==ch.id) {
          syncActorFromEnc(c);
          break;
          }
        }
      }

    if(ev.outcome!=Society::Combat::Outcome::Active) {
      auto finished = combat->encounters.take(encId);
      combat->activeIds.erase(encId);
      combat->lethalByEnc.erase(encId);
      ++combat->totalResolved;
      for(const auto& c:finished.actors())
        syncActorFromEnc(c);
      }
    }

  combat->clockMs      = nowMs;
  combat->lastCombatNs = nsSince(start);
  combat->maxCombatNs  = std::max(combat->maxCombatNs,combat->lastCombatNs);
  }

bool ResidentDistrict::handoffEncounterToLive(World& owner, uint32_t encId, uint32_t triggerId, bool pinned) {
  if(!combat || !combat->activeIds.contains(encId))
    return false;
  const bool lethal = combat->lethalByEnc[encId];
  auto enc = combat->encounters.take(encId);
  combat->activeIds.erase(encId);
  combat->lethalByEnc.erase(encId);
  ++combat->totalFarToLive;

  std::vector<uint32_t> side0, side1;
  for(const auto& c:enc.actors()) {
    auto& ov = overrides[c.id];
    if(c.state==Society::Combat::ActorState::Dead) {
      ov.dead = true;
      ov.hp   = 0;
      continue;
      }
    ov.hp = std::max<int32_t>(1,c.hp);
    if(c.state==Society::Combat::ActorState::Active) {
      const std::array<float,2> xz{float(c.position.x),float(c.position.z)};
      if(materializeResidentCore(owner,c.id,pinned && c.id==triggerId,true,&xz)) {
        if(c.side==0)
          side0.push_back(c.id); else
          side1.push_back(c.id);
        }
      }
    }

  if(!side0.empty() && !side1.empty()) {
    Npc* lead0 = body(side0.front());
    Npc* lead1 = body(side1.front());
    if(lead0 && lead1) {
      for(uint32_t id0:side0)
        if(Npc* n0 = body(id0))
          startNativeAttack(owner,*n0,*lead1,lethal);
      for(uint32_t id1:side1)
        if(Npc* n1 = body(id1))
          startNativeAttack(owner,*n1,*lead0,lethal);
      }
    }

  recomputeNextWake();
  return bodies.contains(triggerId);
  }

void ResidentDistrict::tryHandoffDistantFights(World& owner, std::vector<uint32_t>& outDematerialize) {
  if(bodies.size()<2 || !owner.player())
    return;
  const auto hero       = owner.player()->position();
  const uint64_t tickNow = owner.tickCount();
  const uint64_t pass    = ++handoffPass;

  auto distantReady = [&](uint32_t id, const ActiveBody& b) -> bool {
    if(b.pinned || !b.npc || b.npc->isDead() || b.npc->isTalk() || b.npc->isDown())
      return false;
    if(tickNow<b.spawnedAtTick+MinBodyLifetimeMs)
      return false;
    if((b.npc->position()-hero).quadLength()<=DematerializeRadius*DematerializeRadius)
      return false;
    const auto blocker = owner.societyVisibilityBlocker(*b.npc);
    if(!blocker.empty() && blocker!="no_camera" && blocker!="native_pose_needed")
      return false;
    return b.handoffPass!=pass && !inCombat(id);
    };

  auto& pairs = scratch->fightPairs;
  pairs.clear();
  for(auto& [idA,bA]:bodies) {
    if(!distantReady(idA,bA))
      continue;
    Npc* tgt = bA.npc->target();
    if(!tgt)
      continue;
    auto itTgt = bodyByNpc.find(tgt);
    if(itTgt==bodyByNpc.end())
      continue;
    const uint32_t idB = itTgt->second;
    if(idA==idB)
      continue;
    auto itB = bodies.find(idB);
    if(itB==bodies.end() || !distantReady(idB,itB->second))
      continue;
    if(!bA.npc->isAttack() && !itB->second.npc->isAttack())
      continue;
    bA.handoffPass          = pass;
    itB->second.handoffPass = pass;
    pairs.emplace_back(idA,idB);
    }

  for(const auto& [idA,idB]:pairs) {
    Npc* npcA = body(idA);
    Npc* npcB = body(idB);
    if(!npcA || !npcB)
      continue;
    const bool lethal = !npcA->isNonlethalFight(*npcB) && !npcB->isNonlethalFight(*npcA);
    if(beginEncounter(owner,idA,idB,lethal,false)==FightStart::Started) {
      ++combat->totalLiveToFar;
      npcA->setTarget(nullptr);
      npcB->setTarget(nullptr);
      outDematerialize.push_back(idA);
      outDematerialize.push_back(idB);
      }
    }
  }

void ResidentDistrict::saveBodiesAndOverrides(Serialize& out) const {
  out.write(uint32_t(autoMaxBodies),selected,selectedTransferred,uint32_t(bodies.size()));
  std::vector<uint32_t> sortedIds;
  sortedIds.reserve(bodies.size());
  for(const auto& [id,_]:bodies)
    sortedIds.push_back(id);
  std::sort(sortedIds.begin(),sortedIds.end());
  for(uint32_t id:sortedIds) {
    const auto& b = bodies.at(id);
    if(!b.npc || !b.npc->entityId())
      throw std::logic_error("resident body has no entity");
    out.write(id,b.pinned,b.npc->entityId().raw,uint32_t(b.baseItems.size()));
    for(const auto& [sym,cnt]:b.baseItems)
      out.write(sym,cnt);
    }

  sortedIds.clear();
  sortedIds.reserve(overrides.size());
  for(const auto& [id,_]:overrides)
    sortedIds.push_back(id);
  std::sort(sortedIds.begin(),sortedIds.end());
  out.write(uint32_t(sortedIds.size()));
  for(uint32_t id:sortedIds) {
    const auto& ov = overrides.at(id);
    out.write(id,ov.hp,ov.dead,uint32_t(ov.inventoryDelta.size()));
    for(const auto& [sym,correction]:ov.inventoryDelta)
      out.write(sym,correction.delta,correction.atLeast);
    out.write(ov.statusSavedAtMs,uint32_t(ov.statuses.size()));
    for(const auto& st:ov.statuses)
      out.write(st.statusId,st.stacks,st.magnitude,st.remainingMs,st.nextTickInMs);
    }
  }

void ResidentDistrict::loadBodiesAndOverrides(Serialize& in, World& owner, bool itemsAtLeast) {
  uint32_t maxBodies = 0, sel = Society::NoNpc, bodyCount = 0;
  bool selTransferred = false;
  in.read(maxBodies,sel,selTransferred,bodyCount);
  if(maxBodies>0 && autoMaxBodies==0)
    autoMaxBodies = maxBodies;
  if(sel!=Society::NoNpc)
    selectWalker(sel);
  selectedTransferred = selTransferred;
  for(uint32_t k=0; k<bodyCount; ++k) {
    uint32_t id=0;
    modkit::EntityId actor;
    bool pinned=false;
    in.read(id,pinned,actor.raw);
    InvList baseItems;
    uint32_t itemCount = 0;
    in.read(itemCount);
    baseItems.resize(itemCount);
    for(uint32_t m=0; m<itemCount; ++m)
      in.read(baseItems[m].first,baseItems[m].second);
    auto* npc=owner.activeActor(actor);
    if(!npc || bodies.count(id) || bodyByNpc.count(npc) ||
       owner.rules().symbolName(npc->instanceSymbol())!=residentInstanceId(id))
      throw std::runtime_error("invalid resident body in checkpoint");
    registerBody(id,npc,owner.tickCount(),pinned,std::move(baseItems));
    }

  uint32_t ovCount = 0;
  in.read(ovCount);
  for(uint32_t k=0; k<ovCount; ++k) {
    uint32_t id = 0;
    int32_t hp = -1;
    bool dead = false;
    in.read(id,hp,dead);
    InvDelta invDelta;
    uint32_t dCount = 0;
    in.read(dCount);
    invDelta.resize(dCount);
    for(auto& [sym,correction]:invDelta) {
      in.read(sym,correction.delta);
      if(itemsAtLeast)
        in.read(correction.atLeast);
      }
    uint64_t statusSavedAtMs = 0;
    std::vector<StatusEffectSystem::SavedInstance> statuses;
    uint32_t sCount = 0;
    in.read(statusSavedAtMs,sCount);
    statuses.resize(sCount);
    for(uint32_t m=0; m<sCount; ++m)
      in.read(statuses[m].statusId,statuses[m].stacks,statuses[m].magnitude,
              statuses[m].remainingMs,statuses[m].nextTickInMs);
    overrides[id] = {hp,dead,std::move(invDelta),statusSavedAtMs,std::move(statuses)};
    }
  }

void ResidentDistrict::saveCombatState(Serialize& out, int64_t nowMs) const {
  const uint64_t clockMs  = uint64_t(combat ? combat->clockMs : nowMs);
  const uint32_t nextId   = combat ? combat->nextEncounterId : 1u;
  const uint64_t resolved = combat ? uint64_t(combat->totalResolved) : 0ull;
  const uint64_t events   = combat ? uint64_t(combat->totalEvents) : 0ull;
  const uint64_t l2f      = combat ? uint64_t(combat->totalLiveToFar) : 0ull;
  const uint64_t f2l      = combat ? uint64_t(combat->totalFarToLive) : 0ull;
  const uint64_t resBound = uint64_t(totalReservationsBound);
  const uint32_t count    = combat ? uint32_t(combat->activeIds.size()) : 0u;
  out.write(clockMs,nextId,resolved,events,l2f,f2l,resBound,count);
  if(!combat)
    return;
  for(uint32_t encId:combat->activeIds) {
    const auto bytes = Society::Combat::save(combat->encounters.at(encId));
    std::string blob(reinterpret_cast<const char*>(bytes.data()),bytes.size());
    const bool lethal = combat->lethalByEnc.contains(encId) ? combat->lethalByEnc.at(encId) : false;
    out.write(encId,lethal,blob);
    }
  }

void ResidentDistrict::loadCombatState(Serialize& in) {
  uint64_t clockMsRaw = 0;
  uint32_t nextId = 1, count = 0;
  uint64_t resolved = 0, events = 0, l2f = 0, f2l = 0, resBound = 0;
  in.read(clockMsRaw,nextId,resolved,events,l2f,f2l,resBound,count);
  const int64_t clockMs = int64_t(clockMsRaw);
  totalReservationsBound = size_t(resBound);

  struct RestoredEnc {
    uint32_t                   id = 0;
    bool                       lethal = false;
    Society::Combat::Encounter enc;
    };
  std::vector<RestoredEnc> restored;
  restored.reserve(count);
  for(uint32_t k=0; k<count; ++k) {
    uint32_t encId = 0;
    bool lethal = false;
    std::string blob;
    in.read(encId,lethal,blob);
    const std::span<const uint8_t> bytes(reinterpret_cast<const uint8_t*>(blob.data()),blob.size());
    restored.push_back({encId,lethal,Society::Combat::restore(bytes,false)});
    }

  std::sort(restored.begin(),restored.end(),[](const RestoredEnc& a, const RestoredEnc& b) {
    return a.enc.now()!=b.enc.now() ? a.enc.now()<b.enc.now() : a.id<b.id;
    });

  const int64_t initClock = restored.empty() ? clockMs : std::min(clockMs,restored.front().enc.now());
  combat = std::make_unique<CombatState>(initClock);
  combat->nextEncounterId = nextId;
  combat->totalResolved   = size_t(resolved);
  combat->totalEvents     = size_t(events);
  combat->totalLiveToFar  = size_t(l2f);
  combat->totalFarToLive  = size_t(f2l);

  for(auto& r:restored) {
    if(r.enc.now()>combat->clockMs) {
      combat->encounters.runNext(r.enc.now());
      combat->clockMs = r.enc.now();
      }
    const uint32_t encId = r.id;
    const bool lethal    = r.lethal;
    combat->encounters.insert(encId,std::move(r.enc));
    combat->activeIds.insert(encId);
    combat->lethalByEnc[encId] = lethal;
    }
  if(clockMs>combat->clockMs) {
    combat->encounters.runNext(clockMs);
    combat->clockMs = clockMs;
    }
  }
