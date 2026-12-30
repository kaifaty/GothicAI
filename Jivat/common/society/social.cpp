// S6-a social simulation engine (reports/society/2026-12-15-social-policy-architecture/README.md).
// Implements compact social memory, 3-resource economy, universal DutyGroup shifts, paired interaction protocol,
// K=32 menu quotas, validated Patch API, Traveler v2 belief migration, Social Teacher and trace formatting.
#include "core.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string_view>

namespace Society {
namespace detail {
int32_t bestSupplyBid(const Sim& sim, uint32_t npc, bool tools);
}

namespace {

constexpr int32_t MoodMin = -10000;
constexpr int32_t MoodMax =  10000;
constexpr uint16_t SafetyMax = 10000;

inline uint64_t pairKey(uint32_t a, uint32_t b) noexcept {
  return a<b ? ((uint64_t(a)<<32) | b) : ((uint64_t(b)<<32) | a);
  }

inline uint16_t currentDay(const Sim& sim) noexcept {
  return sim.s.now<=0 ? uint16_t(0) : uint16_t(sim.s.now/DaySeconds);
  }

inline uint32_t currentMinute(const Sim& sim) noexcept {
  return sim.s.now<=0 ? 0u : uint32_t(sim.s.now/60);
  }

using detail::residentIdOf;
using detail::moveFood;
using detail::takeFood;
using Store = FoodStore;

void recordFlow(Sim& sim, uint32_t npc, int64_t SocialFlows::*field, int64_t amount=1) {
  if(npc<sim.flows.size())
    sim.flows[npc].*field += amount;
  }

void lostRaw(Sim& sim,uint32_t owner,FoodUnit lot) {
  recordFlow(sim,owner,!lot.attempts ? &SocialFlows::lostRawNoAttempt :
                       lot.attempts&2 ? &SocialFlows::lostRawCapacity :
                       lot.attempts&4 ? &SocialFlows::lostRawPrice : &SocialFlows::lostRawOther);
  }

void markOffer(Sim& sim,uint32_t npc,uint8_t slot,uint8_t reason=0) {
  auto& ss = sim.s.social;
  if(sim.world->config.social.foodLifetime && ss.foodCargo[npc] &&
     (slot==Consign || slot==DeliverJob || (slot<Reclaim && !(slot&ToolLot))))
    ss.foodDates.at({Store::Cargo,npc}).front().attempts |= uint8_t(1|reason);
  }

void traceTrip(MarketObservation& event,const MealTrip& trip,Time age) {
  event.tripAge = age;
  event.tripSeller = trip.seller;
  event.tripPoint = trip.point;
  event.tripPrice = trip.price;
  }

MarketObservation& marketEvent(Sim& sim, uint32_t npc, const char* kind, uint32_t target=NoNpc,
                               int64_t amount=0, const char* reason="") {
  const auto& ss = sim.s.social;
  const auto* pool = ss.pool(npc);
  auto& ev = sim.marketObservations.emplace_back();
  ev.elapsed = sim.s.now-sim.world->startTime();
  ev.npc = npc;
  ev.kind = kind;
  if(npc==sim.traceBuyer && std::string_view(kind).starts_with("meal_")) {
    if(std::string_view(kind)=="meal_start")
      sim.pendingMealMenu = sim.buyerMenu;
    ev.mealMenu = sim.pendingMealMenu;
    }
  ev.gold = ss.gold[npc];
  ev.homeGold = pool ? pool->gold : 0;
  ev.food = ss.foodStock[npc];
  ev.homeFood = pool ? pool->food : 0;
  ev.cargo = ss.foodCargo[npc];
  ev.target = target;
  ev.amount = amount;
  ev.reason = reason;
  if(npc<sim.mealTrips.size() && sim.mealTrips[npc].age>=0 && std::string_view(kind).starts_with("meal_")) {
    auto& trip = sim.mealTrips[npc];
    traceTrip(ev,trip,trip.age);
    if(std::string_view(kind)!="meal_start" && std::string_view(kind)!="meal_aid")
      trip = {};
    }
  return ev;
  }

bool ordinarySale(SocialAction action, uint8_t slot) {
  return action==SocialAction::TradeSellGoods && slot<Reclaim;
  }

inline uint32_t slotOfResidentId(const Sim& sim, uint32_t resId) noexcept {
  if(resId==NoNpc || resId==PlayerId)
    return NoNpc;
  const uint32_t base = uint32_t(sim.world->npcs.size());
  const uint32_t local = resId-sim.config.residentOffset;
  if(local<base)
    return (sim.s.flags[local] & Absent)!=0 ? NoNpc : local;
  if(sim.s.guestSlotByResId.empty())
    return NoNpc;
  if(const auto it = sim.s.guestSlotByResId.find(resId); it!=sim.s.guestSlotByResId.end())
    return it->second;
  return NoNpc;
  }

inline bool isHumanActive(const Sim& sim, uint32_t npc) noexcept {
  if(npc>=sim.s.place.size() || (sim.s.flags[npc] & (Dead | Absent))!=0)
    return false;
  if(npc<sim.world->npcs.size())
    return sim.world->npcs.person[npc]!=0 && sim.world->npcNeeds[npc]!=0;
  return isGuestActive(sim,npc);
  }

inline bool canRespondSocial(const Sim& sim, uint32_t npc) noexcept {
  if(!isHumanActive(sim,npc))
    return false;
  if(npc<sim.world->npcs.size())
    return decides(*sim.world,npc);
  return (sim.s.guests[npc-sim.world->npcs.size()].flags & Guest::Decider)!=0;
  }

constexpr Time ShiftEpochSec = 6*3600;
inline Time nextShiftBoundary(Time now, Time span) noexcept {
  const Time shifted = now-ShiftEpochSec;
  const Time q = shifted>=0 ? (shifted/span) : -(((-shifted)+span-1)/span);
  return ShiftEpochSec+(q+1)*span;
  }
inline bool isShiftBoundary(Time now, Time span) noexcept {
  return (now-ShiftEpochSec)%span==0;
  }

void finishSocialSlot(Sim& sim, uint32_t p) {
  auto& s = sim.s;
  const uint8_t held = s.deferred[p];
  detail::cancelActivity(s,p);
  s.deferred[p] = 0;
  freeChosenActivity(s,p);
  s.mode[p] = uint8_t(Mode::Finished);
  detail::askSocial(sim,p,uint8_t(CauseFinished | held));
  }

inline bool isAsleep(const Sim& sim, uint32_t npc) noexcept {
  const auto st = sim.s.state[npc];
  if(st==NoState)
    return false;
  const auto row = sim.world->stateRow[st];
  return row!=NoState && sim.world->config.states.asleep[row]!=0;
  }

inline void clampMood(int16_t& m, int delta) noexcept {
  m = int16_t(std::clamp(int(m)+delta,MoodMin,MoodMax));
  }

inline void clampSafety(uint16_t& sf, int delta) noexcept {
  sf = uint16_t(std::clamp(int(sf)+delta,0,int(SafetyMax)));
  }

inline void recordLastAction(SocialState& ss, uint32_t npc, SocialAction a) noexcept {
  auto& la = ss.lastActions[npc];
  la[2] = la[1];
  la[1] = la[0];
  la[0] = uint8_t(a);
  }

void pushSocial(Sim& sim, Time t, uint32_t npc) {
  auto& ss = sim.s.social;
  if(npc>=ss.socialSeq.size())
    return;
  ss.socialSeq[npc] = detail::push(sim.s,t,npc,Pending::Social)+1;
  }

DutyRole dutyRoleOf(const World& w, uint32_t npc, SocialRole sr) {
  if(sr==SocialRole::Innkeeper) return DutyRole::Innkeeper;
  if(sr==SocialRole::Merchant)  return DutyRole::Merchant;
  const auto& roles = w.config.social.dutyRoles;
  if(auto it=roles.find(w.npcs.guild[npc]); it!=roles.end()) return it->second;
  return sr==SocialRole::Producer ? DutyRole::Craftsman : DutyRole::Custom;
  }

bool isDutyCandidate(const World& w, uint32_t npc, uint32_t& outPostPoint) {
  outPostPoint = NoPoint;
  for(uint32_t k=w.npcs.routineBegin[npc]; k<w.npcs.routineBegin[npc+1]; ++k) {
    const auto st = w.routines.state[k];
    if(st<w.statePost.size() && w.statePost[st] && w.routines.point[k]!=NoPoint) {
      outPostPoint = w.routines.point[k];
      return true;
      }
    }
  // Overlong working days need relief too, even without an explicit guard post.
  if(w.offDutyState!=NoState && w.entryCount(npc)>0) {
    const auto work = detail::cachedNeedIndex(w,w.socialIdx.needWork,"work");
    if(work>=needCount(w)) return false;
    unsigned minutes = 0;
    for(uint32_t k=w.npcs.routineBegin[npc]; k<w.npcs.routineBegin[npc+1]; ++k) {
      const auto st = w.routines.state[k];
      if(!detail::fills(w,st,work) || w.routines.point[k]==NoPoint)
        continue;
      if(outPostPoint==NoPoint)
        outPostPoint = w.routines.point[k];
      const int span = int(w.routines.end[k])-int(w.routines.start[k]);
      minutes += unsigned(span>0 ? span : span+1440);
      }
    return minutes>12*60;
    }
  return false;
  }

double distCm3(const std::array<float,3>& a, const std::array<float,3>& b) noexcept {
  const double dx = double(a[0])-b[0], dy = double(a[1])-b[1], dz = double(a[2])-b[2];
  return std::sqrt(dx*dx+dy*dy+dz*dz);
  }

void applyLazyDecay(RelationSlot& r, uint16_t today) noexcept {
  if((r.roleBits & RelPinned)!=0 || today<=r.lastDay+7)
    return;
  const int extra = int(today-r.lastDay)-7;
  const int step  = std::min(std::abs(int(r.aff)),extra*2);
  if(r.aff>0)      r.aff = int8_t(r.aff-step);
  else if(r.aff<0) r.aff = int8_t(r.aff+step);
  r.lastDay = today;
  }

RelationSlot* findRelationMut(Sim& sim, uint32_t npc, uint32_t otherId) {
  auto& ss = sim.s.social;
  if(npc>=ss.relOffset.size())
    return nullptr;
  const uint32_t off = ss.relOffset[npc];
  const uint8_t  cnt = ss.relCount[npc];
  const uint16_t today = currentDay(sim);
  for(uint8_t i=0; i<cnt; ++i) {
    auto& slot = ss.relPool[off+i];
    if(slot.otherId==otherId) {
      applyLazyDecay(slot,today);
      return &slot;
      }
    }
  return nullptr;
  }

bool beliefExpired(const Sim& sim, const BeliefSlot& b) noexcept {
  const uint32_t nowMin = currentMinute(sim);
  const auto& cfg = sim.world->config.social;
  const uint32_t ttlMin = uint32_t(beliefIsMajor(BeliefKind(b.kind)) ? cfg.majorTtlDays : cfg.gossipTtlDays)*24u*60u;
  return nowMin>b.timeMin && (nowMin-b.timeMin)>ttlMin;
  }

bool economicKind(BeliefKind kind) {
  return kind>=BeliefKind::Price && kind<=BeliefKind::Nonpayment;
  }

bool canTell(const Sim& sim, const BeliefSlot& b) {
  if(beliefToldCount(b)>=3 || (b.flags & BeliefSilenced)!=0 || beliefExpired(sim,b))
    return false;
  if(!economicKind(BeliefKind(b.kind)))
    return true;
  // Give the observation ten minutes to circulate. A retelling keeps its original age.
  const auto& cfg = sim.world->config.social;
  const auto now = currentMinute(sim);
  // A zero amount is a local retraction, not an offer for a new listener.
  return cfg.strictEconomy && cfg.economicMemory && b.subject && now>=b.timeMin && now-b.timeMin>=10;
  }

void observe(Sim& sim, uint32_t npc, BeliefKind kind, uint32_t point, int32_t coins) {
  const auto& cfg = sim.world->config.social;
  if(!cfg.strictEconomy || !cfg.economicMemory || point>=sim.world->points.size())
    return;
  addBelief(sim,npc,{uint32_t(coins),point,currentMinute(sim),uint8_t(kind),uint8_t(BeliefSource::Saw),240,0});
  }

inline ChosenActivity* pendingBeliefAct(Sim& sim, uint32_t npc) noexcept {
  if(npc>=sim.s.mode.size() || sim.s.mode[npc]!=uint8_t(Mode::Chosen)) return nullptr;
  const auto slot = sim.s.actSlot[npc];
  if(slot>=sim.s.chosenActs.size()) return nullptr;
  auto& act = sim.s.chosenActs[slot];
  if(OptionType(act.type)==OptionType::Social && act.begin==NoSimTime &&
     (act.kind==uint16_t(SocialAction::Gossip) || act.kind==uint16_t(SocialAction::SafetyAlertGuard)))
    return &act;
  return nullptr;
  }

void purgeExpiredBeliefs(Sim& sim, uint32_t npc) {
  auto& ss = sim.s.social;
  if(npc>=ss.beliefBucket.size() || ss.beliefBucket[npc]==NoBeliefBucket)
    return;
  auto& bucket = ss.beliefBuckets[ss.beliefBucket[npc]];
  auto* pend = pendingBeliefAct(sim,npc);
  uint8_t w = 0;
  for(uint8_t i=0; i<bucket.count; ++i) {
    const bool keepPend = pend && pend->finish==i;
    if((bucket.slots[i].flags & BeliefTaskPinned)!=0 || keepPend || !beliefExpired(sim,bucket.slots[i])) {
      if(w!=i) {
        bucket.slots[w] = bucket.slots[i];
        if(keepPend) pend->finish = w;
        if((bucket.slots[w].flags & BeliefTaskPinned)!=0) {
          const uint32_t npcRes = residentIdOf(sim,npc);
          for(auto& t:ss.tasks)
            if(t.executor==npcRes && t.status==uint8_t(TaskStatus::Active) &&
               t.kind==uint8_t(TaskKind::DeliverNews) && t.targetObj==i)
              t.targetObj = w;
          }
        }
      ++w;
      }
    }
  bucket.count = w;
  }

bool onCooldown(const Sim& sim, uint32_t a, uint32_t b) noexcept {
  const uint32_t ra = a<sim.s.place.size() ? residentIdOf(sim,a) : a;
  const uint32_t rb = b<sim.s.place.size() ? residentIdOf(sim,b) : b;
  const auto& cd = sim.s.social.pairCooldowns;
  auto it = cd.find(pairKey(ra,rb));
  return it!=cd.end() && sim.s.now<it->second;
  }

void setCooldown(Sim& sim, uint32_t a, uint32_t b, Time dur) {
  const uint32_t ra = a<sim.s.place.size() ? residentIdOf(sim,a) : a;
  const uint32_t rb = b<sim.s.place.size() ? residentIdOf(sim,b) : b;
  sim.s.social.pairCooldowns[pairKey(ra,rb)] = detail::toSimTime(sim.s.now+dur);
  }

Time walkTimeBetween(Sim& sim, uint32_t npc, uint32_t from, uint32_t to) {
  if(from==to || from==NoPoint || to==NoPoint)
    return 0;
  if(detail::near(*sim.world,from,to))
    return 0;
  const int64_t cm = sim.pathLength(from,to);
  if(cm<0)
    return -1;
  return travelSeconds(cm,npcWalkSpeed(sim,npc),sim.world->clockRate);
  }

bool socialAnchor(const Sim& sim, uint32_t npc) {
  const auto& ss = sim.s.social;
  const auto& w = *sim.world;
  const uint16_t eSt  = detail::entryState(sim,npc,sim.s.entry[npc]);
  const uint16_t eRow = eSt==NoState ? NoState : w.stateRow[eSt];
  if(w.offDutyState!=NoState)
    return eRow!=NoState && w.config.states.kind[eRow]==uint8_t(StateKind::Anchor);
  const bool anchored = isOnDutyShift(sim,npc,sim.s.now) ||
                        (eRow!=NoState && w.config.states.kind[eRow]==uint8_t(StateKind::Anchor) &&
                         ss.dutyGroupOf[npc]==NoDutyGroup);
  return anchored;
  }

// Numeric storage replay only. Synthetic villages use point zero as the common square.
void traceStoreAccess(Sim& sim,MarketObservation& event) {
  const auto npc = event.npc;
  const auto& ss = sim.s.social;
  if(ss.pool(npc))
    event.partner = ss.homes[npc].partner;
  if(!isHumanActive(sim,npc) || detail::moving(sim.s,npc) || isAsleep(sim,npc))
    return;
  const auto place = sim.s.place[npc];
  if(place>=sim.world->points.size())
    return;
  const auto outward = walkTimeBetween(sim,npc,place,0);
  const auto back = walkTimeBetween(sim,npc,0,place);
  if(outward>=0 && back>=0)
    event.storeTripSec = outward+back;
  }

uint32_t predictedPoint(const Sim& sim, uint32_t other) noexcept {
  if(detail::moving(sim.s,other) && sim.s.dest[other]!=NoPoint)
    return sim.s.dest[other];
  return sim.s.place[other];
  }

uint32_t allocPair(SocialState& ss) {
  uint32_t id = NoPair;
  if(!ss.freePairs.empty()) {
    id = ss.freePairs.back();
    ss.freePairs.pop_back();
    } else {
    id = uint32_t(ss.pairs.size());
    ss.pairs.emplace_back();
    }
  ss.pairs[id] = PairedSession{};
  ss.pairs[id].id = id;
  return id;
  }

void releasePair(Sim& sim, uint32_t pairId) {
  auto& ss = sim.s.social;
  if(pairId==NoPair || pairId>=ss.pairs.size())
    return;
  auto& ps = ss.pairs[pairId];
  if(ps.phase==PairedPhase::None)
    return;
  for(uint8_t i=0; i<ps.count; ++i) {
    const uint32_t p = ps.participants[i];
    if(p<ss.pairOf.size() && ss.pairOf[p]==pairId)
      ss.pairOf[p] = NoPair;
    auto it = ss.proposals.find(p);
    if(it!=ss.proposals.end() && it->second.pairId==pairId)
      ss.proposals.erase(it);
    }
  ps = PairedSession{};
  ss.freePairs.push_back(pairId);
  }

void completeTask(Sim& sim, uint32_t taskId, bool success);

uint32_t createTaskInternal(Sim& sim, TaskKind kind, uint32_t giver, uint32_t executor,
                            uint32_t targetNpc, uint32_t targetObj, Time deadline,
                            uint16_t reward, uint32_t parentId) {
  auto& ss = sim.s.social;
  if(executor<ss.activeTask.size() && ss.activeTask[executor]!=NoTask)
    completeTask(sim,ss.activeTask[executor],false);
  const uint32_t id = uint32_t(ss.tasks.size());
  Task t;
  t.id        = id;
  t.parentId  = parentId;
  t.giver     = giver;
  t.executor  = executor<sim.s.place.size() ? residentIdOf(sim,executor) : executor;
  t.targetNpc = targetNpc;
  t.targetObj = targetObj;
  t.deadline  = detail::toSimTime(deadline);
  t.reward    = reward;
  t.kind      = uint8_t(kind);
  t.status    = uint8_t(TaskStatus::Active);
  ss.tasks.push_back(t);
  if(parentId!=NoTask && parentId<ss.tasks.size()) {
    const uint32_t pe = slotOfResidentId(sim,ss.tasks[parentId].executor);
    if(pe<ss.activeTask.size() && ss.activeTask[pe]==parentId)
      ss.activeTask[pe] = NoTask;
    }
  if(executor<ss.activeTask.size()) {
    ss.activeTask[executor] = id;
    if(kind==TaskKind::DeliverNews && executor<ss.beliefBucket.size() && ss.beliefBucket[executor]!=NoBeliefBucket) {
      auto& bk = ss.beliefBuckets[ss.beliefBucket[executor]];
      if(targetObj<bk.count) bk.slots[targetObj].flags = uint8_t(bk.slots[targetObj].flags | BeliefTaskPinned);
      }
    if(reward)
      observe(sim,executor,BeliefKind::Vacancy,sim.s.place[executor],reward);
    pushSocial(sim,deadline,executor);
    if(executor<sim.s.mode.size() && sim.s.mode[executor]==uint8_t(Mode::Chosen)) {
      const auto* act = chosenActivity(sim.s,executor);
      if(act && OptionType(act->type)==OptionType::Social && act->kind==uint16_t(SocialAction::TaskWork)) {
        ss.pendingTarget.erase(executor);
        finishSocialSlot(sim,executor);
        }
      }
    }
  ++ss.stats.tasksCreated;
  detail::emit(sim,EventKind::TaskChanged,executor,uint8_t(TaskStatus::Active),id,uint32_t(kind),targetNpc);
  return id;
  }

// Settlement follows resident identities, never reusable guest slots.
bool payReward(Sim& sim, const Task& task) {
  auto& gold = sim.s.social.gold;
  const uint32_t to = slotOfResidentId(sim,task.executor);
  if(to>=gold.size())
    return false;
  int32_t amount = task.reward;
  if(task.giver!=PlayerId && task.giver!=NoNpc) {
    const uint32_t from = slotOfResidentId(sim,task.giver);
    if(from>=gold.size())
      return false;
    if(sim.world->config.social.strictEconomy && gold[from]<amount)
      return false;
    amount = std::min(amount,gold[from]);
    gold[from] -= amount;
    recordFlow(sim,from,&SocialFlows::rewardOut,amount);
    recordFlow(sim,to,&SocialFlows::rewardIn,amount);
    } else {
    if(sim.world->config.social.strictEconomy) {
      if(sim.s.social.treasuryGold<amount)
        return false;
      sim.s.social.treasuryGold -= amount;
      }
    recordFlow(sim,to,&SocialFlows::publicReward,amount);
    }
  gold[to] += amount;
  return true;
  }

void settleRewards(Sim& sim, uint32_t slot) {
  auto& ss = sim.s.social;
  const auto id = residentIdOf(sim,slot);
  std::erase_if(ss.unpaidTasks,[&](uint32_t tid) {
    const auto& t = ss.tasks[tid];
    return (id==t.executor || id==t.giver) && payReward(sim,t);
    });
  }

void completeTask(Sim& sim, uint32_t taskId, bool success) {
  auto& ss = sim.s.social;
  if(taskId==NoTask || taskId>=ss.tasks.size())
    return;
  auto& t = ss.tasks[taskId];
  if(t.status!=uint8_t(TaskStatus::Active) && t.status!=uint8_t(TaskStatus::Open))
    return;
  t.status = uint8_t(success ? TaskStatus::Done : TaskStatus::Failed);
  const uint32_t exec = slotOfResidentId(sim,t.executor);
  if(exec<ss.activeTask.size() && ss.activeTask[exec]==taskId)
    ss.activeTask[exec] = NoTask;
  if(t.kind==uint8_t(TaskKind::DeliverNews) && exec<ss.beliefBucket.size() && ss.beliefBucket[exec]!=NoBeliefBucket) {
    bool stillPinned = false;
    if(exec<ss.activeTask.size() && ss.activeTask[exec]!=NoTask && ss.activeTask[exec]<ss.tasks.size()) {
      const auto& cur = ss.tasks[ss.activeTask[exec]];
      stillPinned = cur.status==uint8_t(TaskStatus::Active) &&
                    cur.kind==uint8_t(TaskKind::DeliverNews) && cur.targetObj==t.targetObj;
      }
    if(!stillPinned) {
      auto& bk = ss.beliefBuckets[ss.beliefBucket[exec]];
      if(t.targetObj<bk.count)
        bk.slots[t.targetObj].flags = uint8_t(bk.slots[t.targetObj].flags & ~BeliefTaskPinned);
      }
    }
  const uint32_t giverSlot = slotOfResidentId(sim,t.giver);
  if(success) {
    ++ss.stats.tasksCompleted;
    if(exec<ss.mood.size())
      clampMood(ss.mood[exec],+600);
    if(t.giver!=NoNpc && exec<sim.s.place.size()) {
      upsertRelation(sim,exec,t.giver,12,+12,+14,0);
      if(giverSlot<sim.s.place.size())
        upsertRelation(sim,giverSlot,t.executor,12,+14,+16,0);
      }
    // Propagate completion up parent chain if giver also held a parent task.
    if(t.parentId!=NoTask && t.parentId<ss.tasks.size() &&
       ss.tasks[t.parentId].status==uint8_t(TaskStatus::Active))
      completeTask(sim,t.parentId,true);
    if(t.reward>0 && !payReward(sim,t)) {
      ss.unpaidTasks.push_back(taskId);
      if(exec<ss.gold.size()) {
        observe(sim,exec,BeliefKind::Nonpayment,sim.s.place[exec],t.reward);
        recordFlow(sim,exec,&SocialFlows::rewardDeferred,t.reward);
        }
      }
    } else {
    ++ss.stats.tasksFailed;
    if(exec<ss.mood.size())
      clampMood(ss.mood[exec],-500);
    if(giverSlot<sim.s.place.size()) {
      upsertRelation(sim,giverSlot,t.executor,4,-14,-20,0);
      BeliefSlot b;
      b.subject  = t.executor;
      b.object   = t.giver;
      b.timeMin  = currentMinute(sim);
      b.kind     = uint8_t(BeliefKind::DebtBroken);
      b.source   = uint8_t(BeliefSource::Saw);
      b.strength = 220;
      addBelief(sim,giverSlot,b);
      }
    // If a delegated child task failed, resume parent task on its original executor (or fail if expired).
    if(t.parentId!=NoTask && t.parentId<ss.tasks.size() &&
       ss.tasks[t.parentId].status==uint8_t(TaskStatus::Active)) {
      const auto& parent = ss.tasks[t.parentId];
      const uint32_t pe = slotOfResidentId(sim,parent.executor);
      if(pe<ss.activeTask.size() && ss.activeTask[pe]==NoTask && sim.s.now<parent.deadline) {
        ss.activeTask[pe] = t.parentId;
        pushSocial(sim,parent.deadline,pe);
        } else {
        completeTask(sim,t.parentId,false);
        }
      }
    }
  detail::emit(sim,EventKind::TaskChanged,exec<sim.s.place.size() ? exec : 0u,t.status,t.id,t.kind,t.targetNpc);
  }

bool passGossipBelief(Sim& sim, uint32_t fromNpc, uint32_t toNpc, uint8_t slotIdx) {
  auto& ss = sim.s.social;
  if(fromNpc>=ss.beliefBucket.size() || ss.beliefBucket[fromNpc]==NoBeliefBucket)
    return false;
  const uint32_t fromBucket = ss.beliefBucket[fromNpc];
  if(slotIdx>=ss.beliefBuckets[fromBucket].count)
    return false;
  const BeliefSlot src = ss.beliefBuckets[fromBucket].slots[slotIdx];
  const uint8_t told = beliefToldCount(src);
  if(!canTell(sim,src))
    return false;
  const uint8_t trustToSpeaker = relationTrust(sim,toNpc,residentIdOf(sim,fromNpc));
  const int newStrength = std::clamp(int(src.strength)*7/10 + (int(trustToSpeaker)-128)/6, 30, 240);
  BeliefSlot copy = src;
  copy.source   = uint8_t(BeliefSource::Heard);
  copy.strength = uint8_t(newStrength);
  copy.flags    = uint8_t(src.flags & ~(BeliefToldMask | BeliefTaskPinned)); // reset toldCount & task-local pin
  if(!addBelief(sim,toNpc,copy))
    return false;
  // Re-index after addBelief: ss.beliefBuckets may have reallocated when allocating toNpc's bucket!
  auto& orig = ss.beliefBuckets[fromBucket].slots[slotIdx];
  orig.flags = uint8_t((orig.flags & ~BeliefToldMask) | ((told+1u) & BeliefToldMask));
  ++ss.stats.gossipsPassed;
  const auto bk = BeliefKind(copy.kind);
  if(bk==BeliefKind::Theft || bk==BeliefKind::Assault || bk==BeliefKind::Murder || bk==BeliefKind::DebtBroken) {
    if(copy.subject!=residentIdOf(sim,toNpc))
      upsertRelation(sim,toNpc,copy.subject,4,-12,-16,0);
    if(bk==BeliefKind::Assault || bk==BeliefKind::Murder || bk==BeliefKind::Theft)
      clampSafety(ss.safety[toNpc],-1200);
    } else if(bk==BeliefKind::ThreatAtPlace) {
    clampSafety(ss.safety[toNpc],-1500);
    } else if(bk==BeliefKind::Helped || bk==BeliefKind::Fame) {
    if(copy.subject!=residentIdOf(sim,toNpc))
      upsertRelation(sim,toNpc,copy.subject,4,+8,+8,0);
    }
  upsertRelation(sim,fromNpc,residentIdOf(sim,toNpc),6,+4,+3,0);
  upsertRelation(sim,toNpc,residentIdOf(sim,fromNpc),6,+4,+3,0);
  detail::emit(sim,EventKind::GossipPassed,fromNpc,copy.kind,toNpc,copy.subject,copy.strength);
  return true;
  }

// A retail TradeBuyFood offer has no peer terms. Preserve its quantity in
// the chosen activity during travel since foodDelta is only present in the menu.
constexpr uint8_t SingleTakeaway = 1;

// Keep a quarter of target stock available for individual meals.
int32_t bulkThreshold(const SocialConfig& cfg) {
  return 2+(cfg.strictEconomy ? cfg.merchantTargetFood/4 : 0);
  }

void payDutyShift(Sim& sim, uint32_t npc) {
  auto& ss = sim.s.social;
  const uint32_t dgIdx = ss.dutyGroupOf[npc];
  if(dgIdx==NoDutyGroup || dgIdx>=ss.dutyGroups.size())
    return;
  const auto& dg = ss.dutyGroups[dgIdx];
  const uint32_t shiftSec = uint32_t(dg.shiftHours)*3600u;
  if(shiftSec==0 || ss.dutyWorkSec[npc]==0)
    return;
  const double frac = std::clamp(double(ss.dutyWorkSec[npc])/double(shiftSec),0.0,1.0);
  const int32_t wage = int32_t(std::lround(double(dg.payPerShift)*frac));
  ss.dutyWorkSec[npc] = 0;
  if(wage>0 && (!sim.world->config.social.strictEconomy || ss.treasuryGold>=wage)) {
    ss.gold[npc]     += wage;
    ss.treasuryGold  -= wage;
    ++ss.stats.shiftsPaid;
    if(npc<ss.careers.size())
      ss.careers[npc].missed = 0;
    recordFlow(sim,npc,&SocialFlows::shiftPay,wage);
    recordFlow(sim,npc,&SocialFlows::shiftPaidCount);
    } else if(wage>0) {
    if(npc<ss.careers.size() && ss.careers[npc].missed<4)
      ++ss.careers[npc].missed;
    observe(sim,npc,BeliefKind::Nonpayment,sim.s.place[npc],wage);
    recordFlow(sim,npc,&SocialFlows::shiftMiss,wage);
    recordFlow(sim,npc,&SocialFlows::shiftMissCount);
    }
  }

void collectTax(Sim& sim, uint32_t npc, int32_t tax) {
  auto& ss = sim.s.social;
  ss.gold[npc] -= tax;
  ss.treasuryGold += tax;
  recordFlow(sim,npc,&SocialFlows::tax,tax);
  }

void recordShopSale(Sim& sim, uint32_t merchant, int32_t price) {
  recordFlow(sim,merchant,&SocialFlows::shopRevenue,price);
  if(sim.world->config.social.strictEconomy) {
    const int32_t levy = (price+4)/8;
    collectTax(sim,merchant,levy);
    recordFlow(sim,merchant,&SocialFlows::salesTax,levy);
    if(!sim.nextRelief.empty() || !sim.nextMealAid.empty())
      sim.reliefCredit += levy;
    }
  }

// A single interest-free advance between known residents. Both debt entries must
// already fit, and neither party may leave with a guest slot's temporary ledger.
bool canLend(const Sim& sim, uint32_t lender, uint32_t borrower) {
  if(lender==borrower)
    return false;
  const auto& ss = sim.s.social;
  const auto& w = *sim.world;
  if(lender>=w.npcs.size() || borrower>=w.npcs.size() || !isHumanActive(sim,lender) || !isHumanActive(sim,borrower) ||
     ss.gold[lender]<25 || ss.gold[borrower]>=w.config.social.baseMealPrice)
    return false;
  const auto* a = findRelation(sim,lender,residentIdOf(sim,borrower));
  const auto* b = findRelation(sim,borrower,residentIdOf(sim,lender));
  if(!a || !b || a->debt!=0 || b->debt!=0)
    return false;
  for(uint32_t npc:{lender,borrower})
    for(uint8_t j=0; j<ss.relCount[npc]; ++j)
      if(ss.relPool[ss.relOffset[npc]+j].debt<0)
        return false;
  return true;
  }

void settleLoans(Sim& sim) {
  auto& ss = sim.s.social;
  for(uint32_t i=0; i<sim.world->npcs.size(); ++i) {
    if(!isHumanActive(sim,i))
      continue;
    for(uint8_t j=0; j<ss.relCount[i]; ++j) {
      auto& loan = ss.relPool[ss.relOffset[i]+j];
      if(!(loan.roleBits & RelMealLoan) || loan.debt>=0)
        continue;
      const auto lender = slotOfResidentId(sim,loan.otherId);
      const auto id = residentIdOf(sim,i);
      const auto* claim = findRelation(sim,lender,id);
      const auto due = -int32_t(loan.debt);
      if(!claim || !(claim->roleBits & RelMealLoan) || claim->debt!=due || !isHumanActive(sim,lender) ||
         ss.gold[i]<due+sim.world->config.social.baseMealPrice) {
        recordFlow(sim,i,&SocialFlows::lateLoans);
        continue;
        }
      ss.gold[i] -= due;
      ss.gold[lender] += due;
      recordFlow(sim,i,&SocialFlows::debtOut,due);
      recordFlow(sim,lender,&SocialFlows::debtIn,due);
      upsertRelation(sim,i,loan.otherId,0,0,0,due);
      upsertRelation(sim,lender,id,0,0,0,-due);
      }
    }
  }

bool hasCargoSpace(const SocialState& ss, uint32_t owner) {
  return ss.goodsStock[owner]<16 && ss.foodCargo[owner]<4;
  }

void traceJob(Sim& sim, uint32_t worker, uint32_t shop, const char* event, Time seconds=0, int32_t wage=0) {
  if(sim.traceMarket)
    sim.jobObservations.push_back({sim.s.now-sim.world->startTime(),worker,shop,event,seconds,wage,
                                   sim.s.social.gold[worker]});
  }

int farming(const Sim& sim, uint32_t npc) {
  const auto& w = *sim.world;
  const auto& ss = sim.s.social;
  const auto& skills = w.config.social.farmingSkill;
  const auto it = skills.find(w.npcs.id[npc]);
  const int base = it!=skills.end() ? it->second : (SocialRole(ss.socialRole[npc])==SocialRole::Producer ? 3 : 1);
  return std::min(5,base+ss.careers[npc].experience);
  }

Time harvestSeconds(const Sim& sim, uint32_t worker) {
  return 3600-450*(farming(sim,worker)-1);
  }

// Scale only new output. Charging the difference of cumulative lost seconds
// makes a split interval identical to a continuous one at the same work level.
Time productiveSeconds(const Sim& sim, uint32_t worker, Time start, Time seconds) {
  if(!sim.depletionWork || worker>=sim.s.energy.size())
    return seconds;
  const auto level = sim.s.energy[worker].workLevel;
  return seconds-((start+seconds)*level/20-start*level/20);
  }

bool workingField(const Sim& sim, uint32_t worker) {
  const auto& w = *sim.world;
  const auto state = sim.s.state[worker];
  return !detail::moving(sim.s,worker) && state<w.socialIdx.stateIsFoodProd.size() &&
         w.socialIdx.stateIsFoodProd[state] && w.socialIdx.needWork<needCount(w) &&
         detail::fills(w,state,w.socialIdx.needWork);
  }

constexpr Time FieldHour = 3600;
constexpr uint32_t FieldLot = 378000; // LCM of the five harvest durations.

// One hour adds at most two lots. Visits to several sites can also complete
// earlier work. Reserve the upper bound once, before the first visit.
int shiftSpace(const Sim& sim, uint32_t shop) {
  if(!sim.skilledShift)
    return 2;
  int64_t carried = 0;
  for(const auto& [site,progress]:sim.fieldWork)
    if(site.first==shop)
      carried += progress;
  return 4+2*int(carried/FieldLot);
  }

void updateShelf(Sim& sim, uint32_t shop, bool delivery);

size_t portBuyer(const Sim& sim) {
  const auto voyage = (sim.exportDue-sim.world->startTime())/(7*DaySeconds);
  return size_t(voyage-1)%sim.traders.size();
  }

// Unused wage escrow repays the visiting buyer before any shop cash is released.
void refundPayroll(Sim& sim, uint32_t shop, int refund) {
  const int returned = sim.portShop==shop ? std::min(refund,sim.portOutstanding) : 0;
  if(returned) {
    sim.traders[portBuyer(sim)].coins += returned;
    sim.exportBudget += returned;
    sim.portOutstanding -= returned;
    recordFlow(sim,shop,&SocialFlows::portReturned,returned);
    traceJob(sim,shop,shop,"port_return",0,returned);
    }
  sim.s.social.gold[shop] += refund-returned;
  recordFlow(sim,shop,&SocialFlows::orderRefund,refund);
  }

// One prepaid slot covers up to one field hour. Keep the two-slot posting
// intact until settlement, so an interruption needs no new escrow balance.
void settleShift(Sim& sim, uint32_t worker) {
  auto& ss = sim.s.social;
  const auto job = ss.privateJobs.at(worker);
  const auto shop = job.employer;
  const bool complete = job.worked==FieldHour;
  auto& order = ss.supply.at(shop);
  ss.privateJobs.erase(worker);
  ss.hiredWorker.erase(shop);
  recordFlow(sim,worker,complete ? &SocialFlows::jobDone : &SocialFlows::jobLapsed);
  int paid = int(job.wage*job.worked/FieldHour);
  if(sim.shiftRations) {
    // The cash guarantee covers fractional earnings, expiry and a full pack.
    const auto& cfg = sim.world->config.social;
    int delivered = 0;
    for(auto unit:sim.shiftEscrow.at(worker)) {
      if(cfg.foodLifetime && sim.s.now-unit.born>=cfg.foodLifetime) {
        recordFlow(sim,shop,&SocialFlows::foodSpoiled);
        recordFlow(sim,shop,&SocialFlows::agedUnits);
        traceJob(sim,worker,shop,"ration_expired");
        } else if(paid>=cfg.baseMealPrice && ss.foodStock[worker]<16) {
        detail::addPayRation(sim,worker,unit);
        ++ss.foodStock[worker];
        ++delivered;
        paid -= cfg.baseMealPrice;
        } else if(ss.foodStock[shop]<16) {
        detail::addFood(sim,Store::Personal,shop,unit);
        ++ss.foodStock[shop];
        } else {
        recordFlow(sim,shop,&SocialFlows::foodSpoiled);
        recordFlow(sim,shop,&SocialFlows::overflowUnits);
        }
      }
    sim.shiftEscrow.erase(worker);
    if(delivered) {
      recordFlow(sim,shop,&SocialFlows::jobFoodOut,delivered);
      recordFlow(sim,worker,&SocialFlows::jobFoodIn,delivered);
      traceJob(sim,worker,shop,"ration_paid",job.worked,delivered);
      }
    }
  if(!job.worked)
    return;
  ss.gold[worker] += paid;
  refundPayroll(sim,shop,job.wage-paid);
  recordFlow(sim,worker,&SocialFlows::jobCoinIn,paid);
  recordFlow(sim,shop,&SocialFlows::jobCoinOut,paid);
  recordFlow(sim,shop,&SocialFlows::orderPaid,paid);
  traceJob(sim,worker,shop,complete ? "shift_paid" : "shift_partial",job.worked,paid);
  if(sim.localOffers==LocalOffers::Counter && complete && order.remaining==2)
    sim.renewals[shop] = {worker};
  if(--order.remaining==0) {
    order.wage = 0;
    order.deadline = 0;
    recordFlow(sim,shop,&SocialFlows::orderFilled);
    }
  const int lots = sim.skilledShift ? job.lots : int(complete);
  if(!lots)
    return;
  // Direct handover at the field. Personal cargo is neither used nor sold.
  recordFlow(sim,worker,&SocialFlows::fieldLots,lots);
  recordFlow(sim,worker,&SocialFlows::harvested,lots);
  recordFlow(sim,worker,&SocialFlows::goodsMade,lots);
  recordFlow(sim,worker,&SocialFlows::goodsSold,lots);
  recordFlow(sim,shop,&SocialFlows::goodsReceived,lots);
  for(int i=0;i<lots;++i) {
    detail::addFood(sim,Store::Shelf,shop,{sim.s.now},2);
    ss.merchantFood.at(shop) += 2;
    if(sim.skilledShift)
      traceJob(sim,worker,shop,"field_lot");
    }
  updateShelf(sim,shop,true);
  }

uint32_t fieldPoint(const Sim& sim, uint32_t worker) {
  const auto& targets = sim.s.social.fieldTargets;
  const auto it = targets.find(worker);
  return it==targets.end() ? sim.s.place[worker] : it->second;
  }

// A standing offer exchanges one independent field visit for the posted
// cash wage. Match only a complete shared interval, before the tutor settles it.
void mentorShift(Sim& sim, uint32_t worker, uint32_t point, const PrivateJob& job, Time start) {
  auto& ss = sim.s.social;
  const auto shop = job.employer;
  const auto fee = job.wage;
  if(sim.shiftRations || fee<=0 || ss.gold[shop]<fee || farming(sim,worker)>=5 ||
     !isHumanActive(sim,worker) || !isHumanActive(sim,shop))
    return;
  for(uint32_t tutor=0;tutor<sim.world->npcs.size();++tutor) {
    if(tutor==worker || !isHumanActive(sim,tutor) || ss.merchantFood.count(tutor) ||
       ss.dutyGroupOf[tutor]!=NoDutyGroup || ss.activeTask[tutor]!=NoTask ||
       ss.privateJobs.count(tutor) || sim.counter.relief==tutor || !workingField(sim,tutor) ||
       fieldPoint(sim,tutor)!=point || farming(sim,tutor)<=farming(sim,worker))
      continue;
    const auto visit = std::max(Time(sim.s.stateStart[tutor]),Time(ss.workLastTick[tutor]));
    if(visit<start || sim.s.now-visit<15*60)
      continue;
    // The trainee accepts free instruction from a trusted-enough expert.
    // The expert requires at least a meal and can independently refuse.
    if(relationAffinity(sim,worker,residentIdOf(sim,tutor))<0 ||
       relationAffinity(sim,tutor,residentIdOf(sim,worker))<0 ||
       fee<sim.world->config.social.baseMealPrice)
      continue;
    ss.gold[shop] -= fee;
    ss.gold[tutor] += fee;
    recordFlow(sim,shop,&SocialFlows::jobCoinOut,fee);
    recordFlow(sim,tutor,&SocialFlows::jobCoinIn,fee);
    ss.workLastTick[tutor] = detail::toSimTime(sim.s.now);
    ++ss.careers[worker].experience;
    traceJob(sim,worker,shop,"mentored",sim.s.now-visit,fee);
    traceJob(sim,tutor,shop,"mentor_paid",sim.s.now-visit,fee);
    return;
    }
  }

void creditShift(Sim& sim, uint32_t worker, Time since) {
  auto& ss = sim.s.social;
  auto& job = ss.privateJobs.at(worker);
  const Time start = std::max({since,job.deadline-JobTerm,job.creditedUntil});
  const Time end = std::min(sim.s.now,job.deadline);
  if(end<=start)
    return;
  const Time seconds = std::min(end-start,FieldHour-job.worked);
  if(sim.skilledShift) {
    const auto point = fieldPoint(sim,worker);
    if(point==NoPoint)
      return;
    auto& progress = sim.fieldWork[{job.employer,point}];
    auto& career = ss.careers[worker];
    // Split at practice boundaries so that
    // callbacks and changes of worker cannot retroactively speed up old labor.
    for(Time left=seconds;left>0;) {
      const auto part = std::min(left,FieldHour-career.practice);
      const auto productive = productiveSeconds(sim,worker,start+seconds-left,part);
      progress += uint32_t(productive*(FieldLot/harvestSeconds(sim,worker)));
      job.lots = uint16_t(job.lots+progress/FieldLot);
      progress %= FieldLot;
      left -= part;
      career.practice = uint16_t(career.practice+part);
      if(career.practice==FieldHour) {
        career.practice = 0;
        if(career.experience<5)
          ++career.experience;
        }
      }
    if(sim.mentoring && job.worked+seconds==FieldHour && start+seconds==sim.s.now)
      mentorShift(sim,worker,point,job,start);
    if(!progress)
      sim.fieldWork.erase({job.employer,point});
    }
  job.worked = uint16_t(job.worked+seconds);
  job.creditedUntil = end;
  ss.workLastTick[worker] = detail::toSimTime(sim.s.now);
  traceJob(sim,worker,job.employer,"work",seconds);
  }

void lapseJob(Sim& sim, uint32_t worker, const char* reason) {
  auto& ss = sim.s.social;
  if(auto it=ss.privateJobs.find(worker); it!=ss.privateJobs.end()) {
    const auto& job = it->second;
    if(sim.fieldShift) {
      if(workingField(sim,worker))
        creditShift(sim,worker,std::max(Time(sim.s.stateStart[worker]),Time(ss.workLastTick[worker])));
      traceJob(sim,worker,job.employer,reason);
      settleShift(sim,worker);
      return;
      }
    // A field activity can span cancellation. Its contract time cannot earn a second, personal lot.
    if(workingField(sim,worker)) {
      const auto begin = std::max({Time(sim.s.stateStart[worker]),Time(ss.workLastTick[worker]),
                                   job.deadline-JobTerm,job.creditedUntil});
      if(sim.s.now>begin)
        traceJob(sim,worker,job.employer,"interrupted_work",sim.s.now-begin);
      ss.workLastTick[worker] = detail::toSimTime(sim.s.now);
      }
    traceJob(sim,worker,job.employer,reason);
    ss.hiredWorker.erase(it->second.employer);
    ss.privateJobs.erase(it);
    recordFlow(sim,worker,&SocialFlows::jobLapsed);
    }
  }

void closeOrder(Sim& sim, uint32_t shop, SupplyOrder& order, bool expired) {
  if(!order.remaining)
    return;
  auto& ss = sim.s.social;
  if(auto it=ss.hiredWorker.find(shop); it!=ss.hiredWorker.end())
    lapseJob(sim,it->second,expired ? "order_expired" : "shop_cancelled");
  if(!order.remaining)
    return;
  const int refund = order.wage*order.remaining;
  refundPayroll(sim,shop,refund);
  recordFlow(sim,shop,expired ? &SocialFlows::orderExpired : &SocialFlows::orderCancelled);
  if(order.remaining==1)
    recordFlow(sim,shop,&SocialFlows::orderPartial);
  else if(expired)
    recordFlow(sim,shop,&SocialFlows::orderIdle);
  order.remaining = 0;
  order.wage = 0;
  order.deadline = 0;
  }

void cancelJobs(Sim& sim, uint32_t npc) {
  auto& supply = sim.s.social.supply;
  if(auto it=supply.find(npc); it!=supply.end()) {
    closeOrder(sim,npc,it->second,false);
    recordFlow(sim,npc,&SocialFlows::reserveLost,it->second.reserve);
    for(int k=0;k<it->second.reserve;++k)
      takeFood(sim,Store::Reserve,npc);
    recordFlow(sim,npc,&SocialFlows::closedUnits,it->second.reserve);
    if(sim.skilledShift)
      std::erase_if(sim.fieldWork,[npc](const auto& entry) { return entry.first.first==npc; });
    supply.erase(it);
    }
  lapseJob(sim,npc,"worker_left");
  const auto& workers = sim.s.social.hiredWorker;
  if(auto it=workers.find(npc); it!=workers.end())
    lapseJob(sim,it->second,"shop_left");
  }

// Unsold goods stay outside retail stock. Settle before either party leaves the world.
void returnLots(Sim& sim, uint32_t leaving=NoNpc) {
  auto& ss = sim.s.social;
  for(auto it=ss.consignments.begin(); it!=ss.consignments.end(); ) {
    const auto owner = it->second.owner;
    if(leaving!=NoNpc && leaving!=owner && leaving!=it->first) {
      ++it;
      continue;
      }
    if(isHumanActive(sim,owner) && hasCargoSpace(ss,owner)) {
      ++ss.goodsStock[owner];
      moveFood(sim,Store::Consigned,it->first,Store::Cargo,owner);
      ++ss.foodCargo[owner];
      recordFlow(sim,owner,&SocialFlows::returned);
      } else {
      lostRaw(sim,owner,takeFood(sim,Store::Consigned,it->first));
      recordFlow(sim,owner,isHumanActive(sim,owner) ? &SocialFlows::overflowUnits : &SocialFlows::closedUnits,2);
      recordFlow(sim,owner,&SocialFlows::lotSpoiled);
      }
    it = ss.eraseConsignment(it);
    }
  }

// A vacancy is a missing shift, not a reason to stretch the remaining shifts.
bool leaveUnpaidShift(Sim& sim, uint32_t npc) {
  auto& ss = sim.s.social;
  const auto& w = *sim.world;
  if(!w.config.social.strictEconomy || !w.config.social.privateHiring || !ss.careers[npc].missed ||
     ss.merchantFood.count(npc) || ss.privateJobs.count(npc))
    return false;
  auto& dg = ss.dutyGroups[ss.dutyGroupOf[npc]];
  bool loyal = false;
  for(uint8_t i=0; i<dg.memberCount; ++i) {
    const auto peer = dg.members[i];
    if(peer!=npc && isHumanActive(sim,peer) && relationAffinity(sim,npc,residentIdOf(sim,peer))>=30)
      loyal = true;
    }
  const int risk = detail::cachedTraitScale(w,npc,w.socialIdx.scaleCourage,"courage")-w.config.middle;
  const int tolerance = 2+loyal+(risk<0)-(risk>0)-(ss.careers[npc].experience>=2);
  if(ss.careers[npc].missed<std::max(1,tolerance))
    return false;
  // Keep friendships and debts, release the pin unless they also share a household.
  auto release = [&](uint32_t a, uint32_t b) {
    if(auto* r = findRelationMut(sim,a,residentIdOf(sim,b))) {
      r->roleBits &= uint8_t(~RelShiftPartner);
      if(!(r->roleBits & RelHousehold))
        r->roleBits &= uint8_t(~RelPinned);
      }
    };
  uint8_t kept = 0;
  for(uint8_t i=0; i<dg.memberCount; ++i) {
    const auto peer = dg.members[i];
    if(peer==npc)
      continue;
    release(npc,peer);
    release(peer,npc);
    dg.members[kept++] = peer;
    }
  if(kept<dg.memberCount)
    dg.members[kept] = NoNpc;
  dg.memberCount = kept;
  ss.dutyGroupOf[npc] = NoDutyGroup;
  ss.dutyPhase[npc] = 0;
  ss.dutyFlags[npc] = uint8_t((ss.dutyFlags[npc] & ~DutyHandoffDue) | DutyResigned);
  ss.workLastTick[npc] = detail::toSimTime(sim.s.now);
  ss.socialRole[npc] = uint8_t(SocialRole::Producer);
  recordFlow(sim,npc,&SocialFlows::leftService);
  return true;
  }

void openReplacementShop(Sim& sim) {
  auto& ss = sim.s.social;
  const auto& w = *sim.world;
  const auto& cfg = w.config.social;
  if(cfg.merchantTargetFood<2)
    return;
  for(const auto& shop:ss.merchantFood)
    if(isHumanActive(sim,shop.first))
      return;
  // At least one other resident must be able to buy a meal at empty-shop prices.
  const auto price = std::max<long>(1,std::lround(1.2*cfg.baseMealPrice));
  auto customer = [&](uint32_t i) { return ss.foodStock[i]<2 && ss.gold[i]>=price; };
  int customers = 0;
  for(uint32_t i=0; i<w.npcs.size(); ++i)
    if(canRespondSocial(sim,i) && customer(i))
      ++customers;
  if(!customers)
    return;
  uint32_t best = NoNpc;
  std::array<int,3> rank{};
  for(uint32_t i=0; i<w.npcs.size(); ++i) {
    const auto role = SocialRole(ss.socialRole[i]);
    if((role!=SocialRole::Citizen && role!=SocialRole::Producer) || !canRespondSocial(sim,i) ||
       customers<=int(customer(i)) || ss.gold[i]<2*cfg.baseMealPrice+cfg.baseFoodPrice ||
       ss.dutyGroupOf[i]!=NoDutyGroup || ss.activeTask[i]!=NoTask || ss.privateJobs.count(i) || ss.foodCargo[i] ||
       ss.hasConsignmentOwner(i))
      continue;
    const auto skill = cfg.tradeSkill.find(w.npcs.id[i]);
    const std::array<int,3> score{skill==cfg.tradeSkill.end() ? 3 : skill->second,ss.careers[i].experience,ss.gold[i]};
    if(score>rank) {
      best = i;
      rank = score;
      }
    }
  if(best==NoNpc)
    return;
  // Retain the resident's own purse and relationship pool. Stock comes from deliveries.
  ss.socialRole[best] = uint8_t(SocialRole::Merchant);
  ss.merchantFood.emplace(best,0);
  recordFlow(sim,best,&SocialFlows::openedShop);
  }

void leaveHome(Sim& sim, uint32_t npc, bool dead) {
  auto& ss = sim.s.social;
  const auto* pool = ss.pool(npc);
  if(!pool)
    return;
  const auto other = ss.homes[npc].partner;
  // On separation the remaining member keeps the odd unit. Death transfers the entire pool.
  int food = pool->food;
  int gold = pool->gold;
  for(auto member:{npc,other}) {
    const int share = member==other ? gold : dead ? 0 : gold/2;
    const int ration = member==other ? food : dead ? 0 : food/2;
    const int kept = std::min(ration,16-int(ss.foodStock[member]));
    ss.gold[member] += share;
    moveFood(sim,Store::Home,std::min(npc,other),Store::Personal,member,kept);
    for(int k=kept;k<ration;++k)
      takeFood(sim,Store::Home,std::min(npc,other));
    recordFlow(sim,member,&SocialFlows::overflowUnits,ration-kept);
    ss.foodStock[member] += uint8_t(kept);
    recordFlow(sim,member,&SocialFlows::homeGoldIn,share);
    recordFlow(sim,member,&SocialFlows::homeFoodIn,ration);
    recordFlow(sim,member,&SocialFlows::foodSpoiled,ration-kept);
    if(sim.pantryTrial) {
      recordFlow(sim,member,&SocialFlows::splitFood,ration);
      recordFlow(sim,member,&SocialFlows::splitGold,share);
      }
    recordFlow(sim,member,&SocialFlows::homeLeft);
    gold -= share;
    food -= ration;
    ss.homes[member] = {};
    }
  }

void settleHomes(Sim& sim) {
  auto& ss = sim.s.social;
  const int meal = sim.world->config.social.baseMealPrice;
  const auto willing = [&](uint32_t a, uint32_t b) {
    const auto id = residentIdOf(sim,b);
    return relationAffinity(sim,a,id)>=10 && relationTrust(sim,a,id)>=128;
    };
  for(uint32_t i=0; i<ss.homes.size(); ++i) {
    if(!canRespondSocial(sim,i))
      continue;
    auto& home = ss.homes[i];
    if(home.partner==NoNpc) {
      // Only known peers can form a pair. Stable slot order breaks ties.
      for(uint8_t k=0; k<ss.relCount[i]; ++k) {
        const auto j = slotOfResidentId(sim,ss.relPool[ss.relOffset[i]+k].otherId);
        if(j<=i || j>=ss.homes.size() || ss.homes[j].partner!=NoNpc || !canRespondSocial(sim,j) ||
           !willing(i,j) || !willing(j,i))
          continue;
        home.partner = j;
        ss.homes[j].partner = i;
        recordFlow(sim,i,&SocialFlows::homeJoined);
        recordFlow(sim,j,&SocialFlows::homeJoined);
        break;
        }
      }
    const auto j = home.partner;
    if(j==NoNpc || j<i)
      continue;
    const bool stay = willing(i,j);
    if(!stay || !willing(j,i)) {
      leaveHome(sim,stay ? j : i,false);
      continue;
      }
    for(auto member:{i,j}) {
      if(ss.foodStock[member]>1 && home.food<4) {
        moveFood(sim,Store::Personal,member,Store::Home,i);
        --ss.foodStock[member];
        ++home.food;
        recordFlow(sim,member,&SocialFlows::homeFoodOut);
        }
      if(ss.gold[member]>2*meal && home.gold<2*meal) {
        const auto amount = std::min({meal,ss.gold[member]-2*meal,2*meal-home.gold});
        ss.gold[member] -= amount;
        home.gold += amount;
        recordFlow(sim,member,&SocialFlows::homeGoldOut,amount);
        }
      }
    }
  }

// Timestamps are observations only. Zero denotes an event that never occurred.
void firstFlowEvent(Sim& sim, uint32_t shop, int64_t SocialFlows::*field) {
  if(!sim.flows.empty() && shop<sim.flows.size() && !(sim.flows[shop].*field))
    sim.flows[shop].*field = sim.s.now-sim.world->startTime()+1;
  }

void updateShelf(Sim& sim, uint32_t shop, bool delivery) {
  auto& ss = sim.s.social;
  const auto& cfg = sim.world->config.social;
  if(!cfg.strictEconomy || shop>=sim.world->npcs.size())
    return;
  auto& stock = ss.merchantFood.at(shop);
  if(stock<2)
    firstFlowEvent(sim,shop,&SocialFlows::shortageAt);
  if(cfg.foodReserve) {
    auto& order = ss.supply[shop];
    // Only a real delivery can set aside a portion. Only this shop can release it.
    if(delivery && stock>2 && order.reserve<4) {
      --stock;
      moveFood(sim,Store::Shelf,shop,Store::Reserve,shop);
      ++order.reserve;
      recordFlow(sim,shop,&SocialFlows::reserveIn);
      firstFlowEvent(sim,shop,&SocialFlows::firstReserveAt);
      }
    if(stock<2 && order.reserve) {
      const auto count = uint8_t(std::min<int>(2-stock,order.reserve));
      moveFood(sim,Store::Reserve,shop,Store::Shelf,shop,count);
      order.reserve -= count;
      stock += count;
      recordFlow(sim,shop,&SocialFlows::reserveOut,count);
      }
    }
  if(stock>=2 && shop<sim.flows.size() && sim.flows[shop].shortageAt)
    firstFlowEvent(sim,shop,&SocialFlows::restoredAt);
  int full = sim.planDemand ? std::max(4,sim.demand[shop].target) : 4;
  if(sim.portHiring && sim.portShop==shop)
    full = std::max(full,bulkThreshold(cfg)+2);
  if(stock>=full && cfg.supplyOrders)
    closeOrder(sim,shop,ss.supply[shop],false);
  }

// The shelf rule is also observed, without changing its bids or posting dates.
bool planSupply(Sim& sim, uint32_t shop, int wage) {
  auto& ss = sim.s.social;
  auto& order = ss.supply.at(shop);
  auto& stock = ss.merchantFood.at(shop);
  const auto& cfg = sim.world->config.social;
  const bool low = stock<2 && !order.remaining;
  const Time day = (sim.s.now-sim.world->startTime())/DaySeconds;
  if(!sim.trackDemand || !day)
    return low;

  auto& local = sim.demand[shop];
  auto& row = sim.demandLog.emplace_back();
  row.shop = shop;
  row.day = day;
  local.close(row);
  row.shelf = stock;
  row.reserve = order.reserve;
  row.dueLoss = int(stock>cfg.merchantTargetFood/2);
  row.committed = 2*order.remaining; // The hired worker occupies one of these slots.
  row.wallet = ss.gold[shop];
  row.wage = wage;
  const auto afterLevy = [](int price) { return price-(price+4)/8; };
  row.net = std::min(afterLevy(foodPrice(sim,shop)),2*afterLevy(mealPrice(sim,shop)));
  // A bulk sale must leave the protected meal buffer behind.
  row.target = std::min(cfg.merchantTargetFood,row.forecast ? row.forecast+bulkThreshold(cfg)-2 : 2);
  row.ownCost = int((wage*harvestSeconds(sim,shop)+FieldHour-1)/FieldHour);
  if(!sim.planDemand) {
    row.action = low ? (row.wallet>=2*wage ? "hire" : "unfunded") : "shelf";
    return low;
    }
  local.target = row.target;
  const int gap = row.target-(stock-row.dueLoss+row.reserve+row.committed);
  if(gap<=0 || order.remaining)
    return false;

  // Prefer one real field block for a small residual if its time costs less
  // than the local lot. A plan alone earns neither stock nor personal wages.
  const int residual = gap-row.expected;
  if(residual>0 && residual<=2 && row.forecast && row.ownCost<goodsPrice(sim,shop) &&
     row.net>row.ownCost && stock+2<=cfg.merchantTargetFood) {
    local.own = true;
    row.action = "own";
    return false;
    }
  // Existing orders fund two slots. Do not promise both wages for a single portion.
  if(residual>=3 && row.forecast>=3 && row.net>wage && row.wallet>=2*wage &&
     stock+shiftSpace(sim,shop)<=cfg.merchantTargetFood) {
    row.action = "hire";
    return true;
    }
  if(row.net>=goodsPrice(sim,shop) && row.wallet>=goodsPrice(sim,shop))
    row.action = "buy";
  else
    local.target = 0;
  return false;
  }

constexpr int PortBids[] = {10,9};

void reviewSupply(Sim& sim, uint32_t shop, Time deadline) {
  auto& ss = sim.s.social;
  auto& order = ss.supply[shop];
  if(order.remaining && order.deadline<=sim.s.now)
    closeOrder(sim,shop,order,true);
  if(!sim.world->config.social.foodLifetime && order.reserve && (sim.s.now-sim.world->startTime())%(7*DaySeconds)==0) {
    --order.reserve;
    recordFlow(sim,shop,&SocialFlows::reserveLost);
    }
  if(!sim.world->config.social.harvestContracts)
    return;
  const int wage = sim.matchedPay ? 2*sim.world->config.social.baseMealPrice :
                   std::clamp(goodsPrice(sim,shop),1,int(HireMax-HireBase));
  int advance = 0;
  if(!planSupply(sim,shop,wage)) {
    // Only a fully backed pair of export lots can justify two extra
    // prepaid slots. Local orders keep the ordinary cash requirement.
    if(!sim.portHiring || sim.portShop!=shop || order.remaining)
      return;
    auto& trader = sim.traders[portBuyer(sim)];
    const int stock = ss.merchantFood.at(shop);
    const auto& cfg = sim.world->config.social;
    constexpr int value = PortBids[0]+PortBids[1];
    if(trader.coins<value || 2*wage>=value || stock>bulkThreshold(cfg)-2 ||
       stock+shiftSpace(sim,shop)>cfg.merchantTargetFood)
      return;
    traceJob(sim,shop,shop,"port_demand",0,wage);
    if(sim.portAdvance && ss.gold[shop]<2*wage) {
      advance = 2*wage-ss.gold[shop];
      sim.portOutstanding = advance;
      trader.coins -= advance;
      sim.exportBudget -= advance;
      recordFlow(sim,shop,&SocialFlows::portAdvanced,advance);
      traceJob(sim,shop,shop,"port_advance",0,advance);
      }
    }
  if(ss.merchantFood.at(shop)<2)
    firstFlowEvent(sim,shop,&SocialFlows::shortageAt);
  firstFlowEvent(sim,shop,&SocialFlows::detectedAt);
  traceJob(sim,shop,shop,"demand",0,wage);
  if(ss.gold[shop]+advance<2*wage) {
    traceJob(sim,shop,shop,"unfunded",0,wage);
    recordFlow(sim,shop,&SocialFlows::orderUnfunded);
    return;
    }
  traceJob(sim,shop,shop,"posted",0,wage);
  ss.gold[shop] -= 2*wage-advance;
  sim.renewals.erase(shop);
  order.remaining = 2;
  order.wage = wage;
  order.deadline = deadline;
  if(shop<sim.flows.size())
    sim.flows[shop].postedAt = sim.s.now-sim.world->startTime()+1;
  recordFlow(sim,shop,&SocialFlows::orderPosted);
  recordFlow(sim,shop,&SocialFlows::orderLocked,2*wage);
  }

// A bid reserves the buyer's money and one pickup slot. Local demand can
// still consume the crop before collection, in which case there is no payout.
void collectExports(Sim& sim) {
  const auto day = (sim.s.now-sim.world->startTime())/DaySeconds;
  auto& ss = sim.s.social;
  const auto eligible = [&](uint32_t i) {
    if(!isHumanActive(sim,i) || ss.foodStock[i]<2 || ss.privateJobs.count(i))
      return false;
    const auto* act = chosenActivity(sim.s,i);
    return !act || sim.cooking.empty() || act->kind!=sim.hearthKind;
    };
  const auto trace = [&](uint32_t i, const char* event, int bid) {
    if(sim.traceMarket)
      marketEvent(sim,i,event,NoNpc,1).price = bid;
    };
  const auto collect = [&](uint32_t i, int bid) {
    takeFood(sim,Store::Cargo,i);
    --ss.foodCargo[i];
    --ss.goodsStock[i];
    sim.exportBudget -= bid;
    ss.gold[i] += bid;
    recordFlow(sim,i,&SocialFlows::goodsSold);
    recordFlow(sim,i,&SocialFlows::goodsRevenue,bid);
    recordFlow(sim,i,&SocialFlows::exportLots);
    recordFlow(sim,i,&SocialFlows::exportRevenue,bid);
    trace(i,"export",bid);
    };
  if(sim.advanceExport && sim.exportDue && sim.s.now>=sim.exportDue) {
    for(const auto& [i,bid]:sim.exportOrders) {
      if(sim.s.now!=sim.exportDue || ss.foodCargo[i]<=sim.keepExportLot)
        trace(i,"export_expire",bid);
      else if(!eligible(i))
        trace(i,"export_cancel",bid);
      else
        collect(i,bid);
      }
    sim.exportOrders.clear();
    sim.exportWorked.clear();
    sim.exportDue = 0;
    }
  const auto pickup = day+int(sim.advanceExport);
  if(pickup<=0 || pickup%7!=0 || sim.exportDue)
    return;
  const auto n = uint32_t(sim.world->npcs.size());
  auto available = sim.exportBudget;
  int bid = 6;
  for(uint32_t offset=0; offset<n && bid>=3 && available>=bid; ++offset) {
    const auto i = uint32_t((pickup/7-1+offset)%n);
    if(sim.advanceExport) {
      if(!ss.foodCargo[i] && (i>=sim.flows.size() || !sim.flows[i].harvested))
        continue;
      if(!eligible(i) || detail::bestSupplyBid(sim,i,false)>bid) {
        trace(i,"export_refuse",bid);
        continue;
        }
      sim.exportOrders.emplace(i,bid);
      sim.exportDue = sim.s.now+DaySeconds;
      trace(i,"export_accept",bid);
      } else {
      if(ss.foodCargo[i]<=sim.keepExportLot || !eligible(i))
        continue;
      collect(i,bid);
      }
    available -= bid;
    --bid;
    }
  }

// One ship calls each week. The two merchants alternate and carry their
// remaining cash between calls. Local retail can still use the goods.
void portVisit(Sim& sim) {
  auto& ss = sim.s.social;
  const auto day = (sim.s.now-sim.world->startTime())/DaySeconds;
  const auto trace = [&](uint32_t shop, const char* event, int bid, size_t buyer) {
    if(sim.traceMarket)
      marketEvent(sim,shop,event,NoNpc,1,buyer==0 ? "trader_a" : "trader_b").price = bid;
    };
  if(sim.portShop!=NoNpc && sim.s.now>=sim.exportDue) {
    const auto shop = sim.portShop;
    const auto buyer = portBuyer(sim);
    // A departed seller has already released unused escrow in cancelJobs.
    if(auto it=ss.supply.find(shop); sim.portOutstanding && it!=ss.supply.end())
      closeOrder(sim,shop,it->second,true);
    auto& trader = sim.traders[buyer];
    const auto shelf = ss.merchantFood.find(shop);
    // A missed first lot does not free capacity for an unquoted second.
    int committed = trader.coins+sim.portOutstanding;
    for(const int bid:PortBids) {
      if(committed<bid)
        break;
      committed -= bid;
      if(sim.s.now!=sim.exportDue || !isHumanActive(sim,shop) || shelf==ss.merchantFood.end() ||
         shelf->second<bulkThreshold(sim.world->config.social)) {
        trace(shop,"port_expire",bid,buyer);
        continue;
        }
      takeFood(sim,Store::Shelf,shop);
      takeFood(sim,Store::Shelf,shop);
      shelf->second -= 2;
      const int offset = std::min(sim.portOutstanding,bid);
      sim.portOutstanding -= offset;
      recordFlow(sim,shop,&SocialFlows::portOffset,offset);
      if(offset)
        traceJob(sim,shop,shop,"port_offset",0,offset);
      trader.coins -= bid-offset;
      ++trader.lots;
      sim.exportBudget -= bid-offset;
      ss.gold[shop] += bid-offset;
      recordFlow(sim,shop,&SocialFlows::goodsSold);
      recordFlow(sim,shop,&SocialFlows::goodsRevenue,bid);
      recordFlow(sim,shop,&SocialFlows::portLots);
      recordFlow(sim,shop,&SocialFlows::exportLots);
      recordFlow(sim,shop,&SocialFlows::exportRevenue,bid);
      trace(shop,"port_sale",bid,buyer);
      }
    // A missed shipment cannot claw back earned wages or create new money.
    if(sim.portOutstanding) {
      recordFlow(sim,shop,&SocialFlows::portLoss,sim.portOutstanding);
      traceJob(sim,shop,shop,"port_loss",0,sim.portOutstanding);
      sim.portOutstanding = 0;
      }
    sim.portShop = NoNpc;
    sim.exportDue = 0;
    }
  if(day%7!=6 || sim.portShop!=NoNpc)
    return;
  const auto buyer = size_t(day/7)%sim.traders.size();
  int available = sim.traders[buyer].coins;
  if(available<PortBids[0])
    return;
  const auto n = uint32_t(sim.world->npcs.size());
  for(uint32_t offset=0;offset<n;++offset) {
    const auto shop = (sim.nextPortShop+offset)%n;
    if(!ss.merchantFood.count(shop) || !isHumanActive(sim,shop))
      continue;
    sim.portShop = shop;
    sim.nextPortShop = (shop+1)%n;
    sim.exportDue = sim.s.now+DaySeconds;
    for(const int bid:PortBids) {
      if(available<bid)
        break;
      available -= bid;
      trace(shop,"port_order",bid,buyer);
      }
    break;
    }
  }

void runDailyMaintenance(Sim& sim) {
  for(auto* prices:{&sim.directPrices,&sim.shelfPrices})
    for(auto& history:*prices) {
      history.yesterday = history.today;
      history.today = 0;
      }
  auto& ss = sim.s.social;
  std::erase_if(ss.fieldProgress,[&](const auto& entry) { return entry.second.day<sim.s.now/DaySeconds; });
  const auto& cfg = sim.world->config.social;
  if(cfg.strictEconomy)
    settleLoans(sim);
  if(cfg.households)
    settleHomes(sim);
  if(cfg.strictEconomy && cfg.privateHiring)
    openReplacementShop(sim);
  if(cfg.strictEconomy && sim.portTrade)
    portVisit(sim);
  else if(cfg.strictEconomy && sim.exportBudget>0)
    collectExports(sim);
  // Decide once for the district so collection never depends on resident order.
  // Moving city funds into a payroll reserve is not expenditure.
  const bool replenish = ss.treasuryGold+sim.counter.reserved<SocialState::OpeningTreasury;
  for(uint32_t i=0; i<sim.world->npcs.size(); ++i) {
    if(!isHumanActive(sim,i))
      continue;
    const auto role = SocialRole(ss.socialRole[i]);
    if(cfg.strictEconomy) {
      // Keep two meals liquid and four delivery bids at a shop.
      const bool shop = role==SocialRole::Merchant || role==SocialRole::Innkeeper;
      const int32_t reserve = 2*cfg.baseMealPrice+(shop ? 4*goodsPrice(sim,i) : 0);
      if(replenish && ss.gold[i]>reserve)
        collectTax(sim,i,(ss.gold[i]-reserve)/4);
      // Preserve two personal rations. Excess perishables spoil daily, tools wear weekly.
      if(!cfg.foodLifetime && ss.foodStock[i]>2) {
        takeFood(sim,Store::Personal,i);
        --ss.foodStock[i];
        recordFlow(sim,i,&SocialFlows::foodSpoiled);
        }
      if(!cfg.foodLifetime && ss.foodCargo[i]>0) {
        const auto it = ss.privateJobs.find(i);
        const bool reserved = it!=ss.privateJobs.end() && it->second.harvested;
        if(sim.traceMarket) {
          auto& event = marketEvent(sim,i,"cargo_loss",NoNpc,1,reserved ? "contract" : "free");
          event.anchored = socialAnchor(sim,i);
          traceStoreAccess(sim,event);
          }
        if(reserved)
          lapseJob(sim,i,"spoiled");
        takeFood(sim,Store::Cargo,i);
        --ss.foodCargo[i];
        --ss.goodsStock[i];
        recordFlow(sim,i,&SocialFlows::cargoSpoiled);
        }
      if((sim.s.now-sim.world->startTime())/DaySeconds%7==0 && ss.goodsStock[i]>ss.foodCargo[i]) {
        --ss.goodsStock[i];
        recordFlow(sim,i,&SocialFlows::goodsWorn);
        }
      }
    if(role==SocialRole::Merchant || role==SocialRole::Innkeeper) {
      auto& stock = ss.merchantFood[i];
      if(cfg.supplyOrders)
        reviewSupply(sim,i,sim.s.now+DaySeconds);
      if(cfg.strictEconomy && !cfg.foodLifetime && stock>cfg.merchantTargetFood/2) {
        takeFood(sim,Store::Shelf,i);
        --stock;
        recordFlow(sim,i,&SocialFlows::shopSpoiled);
        }
      if(!cfg.strictEconomy && stock<cfg.merchantTargetFood) {
        const auto before = stock;
        stock = std::min(cfg.merchantTargetFood,stock+std::max(4,(cfg.merchantTargetFood-stock)/2));
        recordFlow(sim,i,&SocialFlows::shopRestock,stock-before);
        }
      if(!cfg.strictEconomy && ss.gold[i]>500)
        collectTax(sim,i,(ss.gold[i]-500)/5);
      } else if(!cfg.strictEconomy && role==SocialRole::Outlaw) {
      // Off-city outlaw income (hunting/raiding/foraging) so outlaws participate without city treasury.
      ss.gold[i] += cfg.outlawDailyPay;
      recordFlow(sim,i,&SocialFlows::subsidy,cfg.outlawDailyPay);
      if(ss.foodStock[i]<2) {
        ss.foodStock[i] = uint8_t(ss.foodStock[i]+1);
        recordFlow(sim,i,&SocialFlows::foodSubsidy);
        }
      }
    // Recover baseline safety gradually each day if calm.
    clampSafety(ss.safety[i],+1500);
    // Prune expired TTL beliefs.
    purgeExpiredBeliefs(sim,i);
    }
  // Taxes and trade can fund outstanding rewards even when nobody travels.
  if(cfg.strictEconomy)
    std::erase_if(ss.unpaidTasks,[&](uint32_t tid) { return payReward(sim,ss.tasks[tid]); });
  // Prune expired cooldowns.
  for(auto it=ss.pairCooldowns.begin(); it!=ss.pairCooldowns.end(); )
    it = it->second<=sim.s.now ? ss.pairCooldowns.erase(it) : std::next(it);
  for(auto it=ss.stealCooldown.begin(); it!=ss.stealCooldown.end(); )
    it = it->second<=sim.s.now ? ss.stealCooldown.erase(it) : std::next(it);
  // Schedule next daily maintenance.
  returnLots(sim);
  ss.nextDailyAt = detail::toSimTime(sim.s.now+DaySeconds);
  pushSocial(sim,ss.nextDailyAt,0);
  }

void finishPairedSession(Sim& sim, uint32_t pairId) {
  auto& ss = sim.s.social;
  if(pairId==NoPair || pairId>=ss.pairs.size())
    return;
  const PairedSession ps = ss.pairs[pairId];
  if(ps.phase!=PairedPhase::Active) {
    releasePair(sim,pairId);
    return;
    }
  for(uint8_t i=0; i<ps.count; ++i)
    if(ps.participants[i]<ss.lastActions.size())
      recordLastAction(ss,ps.participants[i],ps.action);
  const auto& idx = sim.world->socialIdx;
  const size_t socialNeed = detail::cachedNeedIndex(*sim.world,idx.needSocial,"social");
  const size_t foodNeed   = detail::cachedNeedIndex(*sim.world,idx.needFood,"food");
  const size_t leisureNeed = detail::cachedNeedIndex(*sim.world,idx.needLeisure,"leisure");
  const uint32_t a = ps.participants[0];
  const uint32_t b = ps.count>1 ? ps.participants[1] : NoNpc;

  if(ps.action==SocialAction::Chat || ps.action==SocialAction::JoinChat) {
    ++ss.stats.pairedChats;
    for(uint8_t i=0; i<ps.count; ++i) {
      const uint32_t p = ps.participants[i];
      if(socialNeed<needCount(*sim.world))
        detail::adjustNeedLevel(sim,p,socialNeed,+0.55);
      if(leisureNeed<needCount(*sim.world))
        detail::adjustNeedLevel(sim,p,leisureNeed,+0.12);
      clampMood(ss.mood[p],+350);
      for(uint8_t j=uint8_t(i+1); j<ps.count; ++j) {
        const uint32_t q = ps.participants[j];
        upsertRelation(sim,p,residentIdOf(sim,q),10,+6,+4,0);
        upsertRelation(sim,q,residentIdOf(sim,p),10,+6,+4,0);
        setCooldown(sim,p,q,sim.world->config.social.pairCooldownSec);
        // Natural gossip exchange inside Chat if either participant holds a fresh belief!
        if(p<ss.beliefBucket.size() && ss.beliefBucket[p]!=NoBeliefBucket)
          passGossipBelief(sim,p,q,0);
        if(q<ss.beliefBucket.size() && ss.beliefBucket[q]!=NoBeliefBucket)
          passGossipBelief(sim,q,p,0);
        }
      // reason=1 once per session (participant 0) so journal paired_finished matches paired_started & stats.pairedChats;
      // reason=3 for additional participants so per-NPC --trace still records completion for every member.
      detail::emit(sim,EventKind::SocialPaired,p,i==0 ? 1 : 3,uint32_t(ps.action),i==0 ? b : a,ps.point);
      }
    } else if(ps.action==SocialAction::HelpShareFood && b!=NoNpc) {
    if(ss.foodStock[a]>0 && ss.foodStock[b]<16) {
      const auto fee = sim.world->config.social.baseMealPrice;
      const bool relief = b<sim.nextRelief.size() && sim.s.now>=sim.nextRelief[b] &&
                          foodNeed<needCount(*sim.world) && !ss.hasRation(b) && ss.mealFunds(b)<fee &&
                          needLevel(sim,b,foodNeed)<=sim.world->config.needs.critical[foodNeed] &&
                          sim.reliefCredit>=fee && ss.treasuryGold>=SocialState::OpeningTreasury+fee;
      recordFlow(sim,a,&SocialFlows::helpFoodOut);
      recordFlow(sim,b,&SocialFlows::helpFoodIn);
      moveFood(sim,Store::Personal,a,Store::Personal,b);
      --ss.foodStock[a];
      ss.foodStock[b] = uint8_t(std::min<int>(16,int(ss.foodStock[b])+1));
      if(!sim.world->config.social.strictEconomy && foodNeed<needCount(*sim.world))
        detail::adjustNeedLevel(sim,b,foodNeed,+0.45);
      if(relief) {
        ss.treasuryGold -= fee;
        ss.gold[a] += fee;
        sim.reliefCredit -= fee;
        sim.nextRelief[b] = sim.s.now+DaySeconds;
        recordFlow(sim,a,&SocialFlows::publicReward,fee);
        if(sim.traceMarket)
          marketEvent(sim,a,"relief_paid",b,fee);
        }
      const int debt = sim.world->config.social.strictEconomy ? 0 : 6;
      upsertRelation(sim,a,residentIdOf(sim,b),10,+12,+10,debt);
      upsertRelation(sim,b,residentIdOf(sim,a),10,+18,+16,-debt);
      clampMood(ss.mood[a],+400);
      clampMood(ss.mood[b],+700);
      ++ss.stats.helpsGiven;
      BeliefSlot bl;
      bl.subject  = residentIdOf(sim,a);
      bl.object   = residentIdOf(sim,b);
      bl.timeMin  = currentMinute(sim);
      bl.kind     = uint8_t(BeliefKind::Helped);
      bl.source   = uint8_t(BeliefSource::Saw);
      bl.strength = 200;
      addBelief(sim,b,bl);
      detail::emit(sim,EventKind::HelpGiven,a,uint8_t(SocialAction::HelpShareFood),b,1,0);
      }
    setCooldown(sim,a,b,sim.world->config.social.pairCooldownSec);
    } else if(ps.action==SocialAction::HelpGiveCoin && b!=NoNpc) {
    const int32_t amt = std::min<int32_t>(ss.gold[a],std::max<int32_t>(1,ps.goldAmount));
    const bool strict = sim.world->config.social.strictEconomy;
    if(amt>0 && (!strict || (amt<=10 && canLend(sim,a,b)))) {
      ss.gold[a] -= amt;
      recordFlow(sim,a,&SocialFlows::helpGoldOut,amt);
      recordFlow(sim,b,&SocialFlows::helpGoldIn,amt);
      ss.gold[b] += amt;
      if(strict) {
        upsertRelation(sim,a,residentIdOf(sim,b),0,0,0,amt,RelMealLoan);
        upsertRelation(sim,b,residentIdOf(sim,a),0,0,0,-amt,RelMealLoan);
        } else {
        upsertRelation(sim,a,residentIdOf(sim,b),8,+10,+8,int(amt),RelActiveDebt);
        upsertRelation(sim,b,residentIdOf(sim,a),8,+15,+12,-int(amt),RelActiveDebt);
        clampMood(ss.mood[b],+600);
        }
      ++ss.stats.helpsGiven;
      detail::emit(sim,EventKind::HelpGiven,a,uint8_t(SocialAction::HelpGiveCoin),b,uint32_t(amt),0);
      }
    setCooldown(sim,a,b,sim.world->config.social.pairCooldownSec);
    } else if(ps.action==SocialAction::ConflictAmends && b!=NoNpc) {
    int32_t pay = std::min<int32_t>(ss.gold[a],std::max<int32_t>(1,ps.goldAmount));
    if(sim.world->config.social.strictEconomy) {
      const auto* debt = findRelation(sim,a,residentIdOf(sim,b));
      pay = debt && !(debt->roleBits & RelMealLoan) ? std::min(pay,-int32_t(debt->debt)) : 0;
      }
    if(pay>0) {
      ss.gold[a] -= pay;
      recordFlow(sim,a,&SocialFlows::debtOut,pay);
      recordFlow(sim,b,&SocialFlows::debtIn,pay);
      ss.gold[b] += pay;
      upsertRelation(sim,a,residentIdOf(sim,b),6,+10,+12,+int(pay));
      upsertRelation(sim,b,residentIdOf(sim,a),6,+14,+16,-int(pay));
      ++ss.stats.amends;
      detail::emit(sim,EventKind::ConflictHappened,a,uint8_t(SocialAction::ConflictAmends),b,uint32_t(pay),0);
      }
    setCooldown(sim,a,b,sim.world->config.social.pairCooldownSec);
    } else if(ps.action==SocialAction::TaskDelegate && b!=NoNpc && ps.taskId!=NoTask && ps.taskId<ss.tasks.size()) {
    const auto parent = ss.tasks[ps.taskId];
    if(parent.status==uint8_t(TaskStatus::Active) && parent.deadline>sim.s.now &&
       parent.kind!=uint8_t(TaskKind::SettleDebt)) {
      uint32_t childObj = parent.targetObj;
      bool canDelegate = true;
      if(parent.kind==uint8_t(TaskKind::DeliverNews)) {
        const auto srcB = beliefsOf(sim,a);
        if(parent.targetObj<srcB.size()) {
          const BeliefSlot wanted = srcB[parent.targetObj];
          passGossipBelief(sim,a,b,uint8_t(parent.targetObj));
          const auto dstB = beliefsOf(sim,b);
          canDelegate = false;
          for(size_t k=0; k<dstB.size(); ++k)
            if(dstB[k].kind==wanted.kind && dstB[k].subject==wanted.subject && dstB[k].object==wanted.object) {
              childObj = uint32_t(k);
              canDelegate = true;
              break;
              }
          } else {
          canDelegate = false;
          }
        }
      if(canDelegate) {
        createTaskInternal(sim,TaskKind(parent.kind),residentIdOf(sim,a),b,parent.targetNpc,childObj,
                           parent.deadline,uint16_t(parent.reward/2),parent.id);
        ++ss.stats.tasksDelegated;
        }
      }
    setCooldown(sim,a,b,sim.world->config.social.pairCooldownSec);
    } else if(ps.action==SocialAction::ShiftHandoff && b!=NoNpc) {
    // Transfer up to 2 freshest shift beliefs between DutyGroup partners + pay outgoing wage!
    uint8_t transferred = 0;
    const uint32_t dgIdx = ss.dutyGroupOf[a];
    if(dgIdx!=NoDutyGroup && dgIdx<ss.dutyGroups.size() && ss.dutyGroups[dgIdx].handoffBeliefs) {
      if(a<ss.beliefBucket.size() && ss.beliefBucket[a]!=NoBeliefBucket) {
        const uint8_t cnt = ss.beliefBuckets[ss.beliefBucket[a]].count;
        for(uint8_t k=0; k<cnt && transferred<2; ++k) {
          passGossipBelief(sim,a,b,k);
          ++transferred;
          }
        }
      }
    const int32_t beforeGold = ss.gold[a];
    payDutyShift(sim,a);
    ss.dutyFlags[a] = uint8_t(ss.dutyFlags[a] & ~DutyHandoffDue);
    const int32_t paid = std::max<int32_t>(0,ss.gold[a]-beforeGold);
    upsertRelation(sim,a,residentIdOf(sim,b),6,+4,+5,0);
    upsertRelation(sim,b,residentIdOf(sim,a),6,+4,+5,0);
    ++ss.stats.shiftHandoffs;
    setCooldown(sim,a,b,sim.world->config.social.pairCooldownSec);
    detail::emit(sim,EventKind::ShiftHandoff,a,transferred,b,dgIdx,paid);
    }

  releasePair(sim,pairId);
  for(uint8_t i=0; i<ps.count; ++i) {
    const uint32_t p = ps.participants[i];
    if(p<sim.s.mode.size() && sim.s.mode[p]==uint8_t(Mode::Chosen)) {
      const auto* act = chosenActivity(sim.s,p);
      if(!act || OptionType(act->type)==OptionType::Social)
        finishSocialSlot(sim,p);
      }
    }
  }

void startActivePaired(Sim& sim, uint32_t pairId) {
  auto& ss = sim.s.social;
  auto& ps = ss.pairs[pairId];
  ps.phase = PairedPhase::Active;
  ps.begin = detail::toSimTime(sim.s.now);
  Time dur = 2*60;
  if(ps.action==SocialAction::Chat || ps.action==SocialAction::JoinChat) {
    const auto& w = *sim.world;
    const int speaker = detail::cachedTraitScale(w,ps.participants[0],w.socialIdx.scaleTalk,"talk")-w.config.middle;
    const int listener = detail::cachedTraitScale(w,ps.participants[1],w.socialIdx.scaleTalk,"talk")-w.config.middle;
    dur = 60*std::clamp(20+5*speaker+3*listener,5,40);
    }
  ps.deadline = detail::toSimTime(sim.s.now+dur);
  const uint16_t talkState = detail::cachedSocialState(*sim.world,sim.world->socialIdx.talkState,
                                                       sim.world->config.social.talkState,sim.s.state[ps.participants[0]]);
  for(uint8_t i=0; i<ps.count; ++i) {
    const uint32_t p = ps.participants[i];
    detail::releaseForSocial(sim,p);
    if(detail::moving(sim.s,p)) {
      sim.s.dest[p]    = NoPoint;
      sim.s.depart[p]  = 0;
      sim.s.arrive[p]  = 0;
      detail::cancelBody(sim.s,p);
      sim.s.flags[p]   = uint8_t(sim.s.flags[p] & ~Moving);
      }
    ss.pairOf[p] = pairId;
    sim.s.mode[p] = uint8_t(Mode::Chosen);
    auto& act = allocChosenActivity(sim.s,p);
    act.type   = uint8_t(OptionType::Social);
    act.kind   = NoKind;
    act.point  = ps.point;
    act.object = NoObject;
    act.begin  = ps.begin;
    act.end    = NeverSimTime;
    act.minEnd = ps.deadline;
    detail::cancelActivity(sim.s,p);
    detail::setState(sim,p,talkState,ActivityReason::Chosen,sim.s.place[p]);
    }
  if(ps.count>=2)
    detail::emit(sim,EventKind::SocialPaired,ps.participants[0],0,uint32_t(ps.action),ps.participants[1],ps.point);
  pushSocial(sim,ps.deadline,ps.participants[0]);
  }

// A lot is carried by its producer. Keep the promised type through travel,
// even if daily spoilage removes the last harvest before arrival.
bool acceptsLot(const Sim& sim, uint32_t shop, bool tools, bool contract=false) {
  const auto& ss = sim.s.social;
  if(tools)
    return SocialRole(ss.socialRole[shop])==SocialRole::Merchant && ss.goodsStock[shop]<2;
  const auto it = ss.merchantFood.find(shop);
  if(sim.planDemand && !contract && it!=ss.merchantFood.end()) {
    const auto plan = sim.demand.find(shop);
    if(plan!=sim.demand.end() && plan->second.days) {
      // Count funded slots once, including any current worker. A delivery
      // itself bypasses this purchasing limit but still needs physical space.
      const auto order = ss.supply.find(shop);
      const int committed = order==ss.supply.end() ? 0 : 2*order->second.remaining;
      if(it->second+committed+(plan->second.own ? 2 : 0)>=plan->second.target)
        return false;
      }
    }
  int reserved = ss.consignments.count(shop) ? 2 : 0;
  if(sim.fieldShift && ss.hiredWorker.count(shop))
    reserved += ss.privateJobs.at(ss.hiredWorker.at(shop)).reservedPortions;
  return it!=ss.merchantFood.end() && it->second+reserved+2<=sim.world->config.social.merchantTargetFood;
  }

int32_t lotPrice(const Sim& sim, uint32_t shop, bool tools) {
  return tools ? std::max(1,sim.world->config.social.baseGoodsPrice/4) : goodsPrice(sim,shop);
  }

bool civicSeller(const Sim& sim, uint32_t shop) {
  return shop<sim.civicSellers.size() && sim.civicSellers[shop];
  }

int32_t mealAid(const Sim& sim, uint32_t buyer, uint32_t shop, int32_t price) {
  if(buyer>=sim.nextMealAid.size() || !civicSeller(sim,shop) || sim.s.now<sim.nextMealAid[buyer])
    return 0;
  const auto& w = *sim.world;
  const auto& ss = sim.s.social;
  const auto funds = ss.mealFunds(buyer);
  const size_t food = detail::cachedNeedIndex(w,w.socialIdx.needFood,"food");
  if(funds>=price || ss.hasRation(buyer) || food>=needCount(w) ||
     needLevel(sim,buyer,food)>w.config.needs.critical[food])
    return 0;
  const int32_t gap = price-int32_t(funds);
  return sim.reliefCredit>=gap && ss.treasuryGold>=SocialState::OpeningTreasury+gap ? gap : 0;
  }

// A posted timetable identifies one counter, not a second merchant or a remote supplier.
uint32_t counterClerk(const Sim& sim) {
  const auto& c = sim.counter;
  const auto hour = sim.s.now%DaySeconds/3600;
  const auto i = hour<8 || hour>=22 ? NoNpc : hour<18 ? c.shop : c.relief;
  if(i==NoNpc || !isHumanActive(sim,i) || isAsleep(sim,i) || detail::moving(sim.s,i) ||
     sim.s.mode[i]!=uint8_t(Mode::Routine) || sim.s.state[i]==NoState ||
     sim.s.place[i]>=sim.world->points.size() || (sim.s.place[i]!=c.point && !detail::near(*sim.world,sim.s.place[i],c.point)))
    return NoNpc;
  return i;
  }

bool atCounter(const Sim& sim,uint32_t npc) {
  const auto point = sim.s.place[npc];
  return point<sim.world->points.size() && (point==sim.counter.point || detail::near(*sim.world,point,sim.counter.point));
  }

bool merchantAvailable(const Sim& sim, uint32_t npc, uint32_t target, bool retail=false, bool localNotice=false) {
  const auto& ss = sim.s.social;
  if(retail && target!=NoNpc && target==sim.counter.shop) {
    const auto clerk = counterClerk(sim);
    return clerk!=NoNpc && clerk!=npc && target!=npc && atCounter(sim,npc);
    }
  if(target>=ss.gold.size() || !isHumanActive(sim,target) || isAsleep(sim,target) || detail::moving(sim.s,target))
    return false;
  const auto role = SocialRole(ss.socialRole[target]);
  if(role!=SocialRole::Merchant && role!=SocialRole::Innkeeper)
    return false;
  if(!(retail && civicSeller(sim,target)) &&
     relationAffinity(sim,target,residentIdOf(sim,npc))<=sim.world->config.social.merchantRefuseAff)
    return false;
  if(localNotice) {
    // A notice reaches the merchant's graph point and its immediate neighbors.
    const auto& w = *sim.world;
    if(sim.s.place[npc]>=w.points.size() || sim.s.place[target]>=w.points.size())
      return false;
    const auto from = w.points.graph[sim.s.place[npc]], to = w.points.graph[sim.s.place[target]];
    if(from==to)
      return true;
    for(auto e=w.edgeBegin[from];e<w.edgeBegin[from+1];++e)
      if(w.edgeTo[e]==to)
        return true;
    }
  return sim.s.place[target]==sim.s.place[npc] || detail::near(*sim.world,sim.s.place[target],sim.s.place[npc]);
  }

void observeShop(Sim& sim, uint32_t npc, uint32_t shop) {
  const auto& cfg = sim.world->config.social;
  const auto& ss = sim.s.social;
  if(!cfg.marketExchange || !cfg.strictEconomy || !cfg.economicMemory || !ss.merchantFood.count(shop) ||
     detail::moving(sim.s,npc) || !merchantAvailable(sim,npc,shop))
    return;
  const auto point = sim.s.place[shop];
  if(shop!=sim.counter.shop && npc<sim.mealTrips.size() && sim.mealTrips[npc].age<0) {
    auto& trip = sim.mealTrips[npc];
    if(ss.merchantFood.at(shop)>0)
      trip = {shop,point,mealPrice(sim,shop),sim.s.now};
    else if(trip.seller==shop)
      trip = {};
    }
  // A report describes the entire waypoint. A full neighboring shop cannot
  // withdraw another merchant's bid, regardless of observation order.
  int32_t bid = 0, shortage = 0;
  ss.forEachAtPoint(sim.world->points.graph[point],[&](uint32_t other) {
    if(other==npc || sim.s.place[other]!=point || !ss.merchantFood.count(other) || !merchantAvailable(sim,npc,other))
      return true;
    const auto price = goodsPrice(sim,other);
    if(acceptsLot(sim,other,false) && ss.gold[other]>=price)
      bid = std::max(bid,price);
    if(ss.merchantFood.at(other)<2)
      shortage = std::max(shortage,price);
    return true;
    });
  observe(sim,npc,BeliefKind::Price,point,bid);
  observe(sim,npc,BeliefKind::Shortage,point,shortage);
  }

bool localPartners(const Sim& sim, uint32_t buyer, uint32_t seller) {
  const auto& ss = sim.s.social;
  const auto ready = [&](uint32_t i) {
    return i<sim.world->npcs.size() && isHumanActive(sim,i) && !isAsleep(sim,i) &&
           !detail::moving(sim.s,i) && ss.pairOf[i]==NoPair;
    };
  const auto limit = sim.world->config.social.merchantRefuseAff;
  return buyer!=seller && ready(buyer) && ready(seller) &&
         relationAffinity(sim,buyer,residentIdOf(sim,seller))>limit &&
         relationAffinity(sim,seller,residentIdOf(sim,buyer))>limit;
  }

// A standing local ask is valid only while the producer holds harvest.
// Accept a lower bid for surplus, otherwise counter halfway to the retail pack.
int32_t peerPrice(const SocialConfig& cfg, uint8_t terms) {
  if(terms==PeerBarter)
    return 0;
  if(terms==PeerDiscount)
    return std::max(1,cfg.baseFoodPrice/2);
  const int32_t bid = std::max(1,3*cfg.baseFoodPrice/4);
  return terms==PeerBid ? bid : (bid+cfg.baseFoodPrice+1)/2;
  }

bool conflictsWithShift(const Sim& sim, uint32_t worker, Time arrival) {
  // Duty boundaries are whole hours. Include a walk already in progress.
  const Time end = arrival+JobTerm;
  if(worker==sim.counter.relief && sim.counter.reserved && sim.s.now<sim.counter.opening+4*3600 &&
     end>sim.counter.opening)
    return true;
  for(Time t=sim.s.now;t<end;t=(t/3600+1)*3600)
    if(isOnDutyShift(sim,worker,t))
      return true;
  return false;
  }

// One outstanding order per shop. A quote reserves neither money nor goods.
int jobWage(Sim& sim, uint32_t worker, uint32_t shop, bool observe=false) {
  const auto& ss = sim.s.social;
  const auto& cfg = sim.world->config.social;
  if(worker==sim.counter.relief && sim.counter.reserved &&
     sim.s.now<sim.counter.opening+4*3600 && sim.s.now+JobTerm>sim.counter.opening)
    return -1;
  if(!cfg.harvestContracts || worker>=ss.careers.size() || shop>=ss.careers.size() || !ss.merchantFood.count(shop) ||
     ss.merchantFood.count(worker) || ss.privateJobs.count(worker) || ss.activeTask[worker]!=NoTask ||
     (!sim.fieldShift && ss.goodsStock[worker]>=16) || isOnDutyShift(sim,worker,sim.s.now) ||
     !merchantAvailable(sim,worker,shop,false,observe && sim.localOffers!=LocalOffers::First &&
                         sim.localOffers!=LocalOffers::Nearby) || !acceptsLot(sim,shop,false,true))
    return -1;
  if(sim.skilledShift && ss.merchantFood.at(shop)+(ss.consignments.count(shop) ? 2 : 0)+shiftSpace(sim,shop)>cfg.merchantTargetFood)
    return -1;
  if(cfg.supplyOrders) {
    const auto it = ss.supply.find(shop);
    if(it==ss.supply.end() || !it->second.remaining || ss.hiredWorker.count(shop) ||
       sim.s.now+JobTerm>it->second.deadline)
      return -1;
    if(!sim.fieldShift && ss.foodCargo[worker]) {
      if(observe)
        traceJob(sim,worker,shop,"blocked_cargo",0,it->second.wage);
      return -1;
      }
    if(ss.foodStock[shop]<sim.shiftRations) {
      if(observe)
        traceJob(sim,worker,shop,"ration_short",0,sim.shiftRations);
      return -1;
      }
    return it->second.wage;
    }
  if(ss.foodCargo[worker])
    return -1;
  const int skill = farming(sim,worker);
  const int stock = ss.merchantFood.at(shop);
  if(2*stock>=cfg.merchantTargetFood || (skill<3 && 4*stock>=cfg.merchantTargetFood))
    return -1;
  if(ss.hiredWorker.count(shop))
    return -1;
  const int wage = std::clamp(goodsPrice(sim,shop)-(5-skill)/2,1,int(HireMax-HireBase));
  if(ss.gold[shop]>=wage)
    return wage;
  return ss.foodStock[shop]>2 && ss.foodStock[worker]<16 ? 0 : -1;
  }

bool privateTrade(Sim& sim, uint32_t worker, uint32_t shop, uint8_t terms) {
  auto& ss = sim.s.social;
  if(terms!=DeliverJob) {
    int wage = jobWage(sim,worker,shop);
    if(wage<0 || (sim.localOffers!=LocalOffers::First && conflictsWithShift(sim,worker,sim.s.now)))
      return false;
    if(terms!=HireBase+wage) {
      // Only the last slot can be raised. Recheck and lock the supplement
      // atomically at arrival. A failed walk cannot consume the shop's cash.
      const auto it = sim.renewals.find(shop);
      if(sim.localOffers!=LocalOffers::Counter || it==sim.renewals.end() || it->second.worker!=worker || !it->second.quoted ||
         terms!=HireBase+wage+1 || ss.gold[shop]<1 || ss.supply.at(shop).remaining!=1)
        return false;
      --ss.gold[shop];
      ss.supply.at(shop).wage = ++wage;
      recordFlow(sim,shop,&SocialFlows::orderLocked);
      }
    sim.renewals.erase(shop);
    const auto deadline = sim.s.now+JobTerm;
    ss.privateJobs.emplace(worker,PrivateJob{shop,wage,deadline,0});
    if(sim.skilledShift)
      ss.privateJobs.at(worker).reservedPortions = uint16_t(shiftSpace(sim,shop));
    ss.hiredWorker.emplace(shop,worker);
    for(int k=0;k<sim.shiftRations;++k) {
      sim.shiftEscrow[worker].push_back(takeFood(sim,Store::Personal,shop));
      --ss.foodStock[shop];
      }
    pushSocial(sim,deadline,worker);
    traceJob(sim,worker,shop,"hired",0,wage);
    if(ss.foodCargo[worker])
      traceJob(sim,worker,shop,"hired_cargo",0,wage);
    recordFlow(sim,worker,&SocialFlows::jobStarted);
    firstFlowEvent(sim,worker,&SocialFlows::firstHireAt);
    return true;
    }
  const auto it = ss.privateJobs.find(worker);
  if(it==ss.privateJobs.end() || it->second.employer!=shop || !it->second.harvested ||
     !ss.foodCargo[worker] || !merchantAvailable(sim,worker,shop))
    return false;
  const int wage = it->second.wage;
  const bool funded = sim.world->config.social.supplyOrders;
  if(funded && sim.s.place[worker]!=sim.s.place[shop])
    return false;
  if(sim.s.now>=it->second.deadline || isOnDutyShift(sim,worker,sim.s.now) ||
     !acceptsLot(sim,shop,false,true) || (!funded && ss.gold[shop]<wage) ||
     (!wage && (!ss.foodStock[shop] || ss.foodStock[worker]>=16))) {
    if(sim.s.now<it->second.deadline && !isOnDutyShift(sim,worker,sim.s.now))
      markOffer(sim,worker,DeliverJob,!acceptsLot(sim,shop,false,true) ? 2 : wage ? 4 : 0);
    lapseJob(sim,worker,sim.s.now>=it->second.deadline ? "expired" :
             isOnDutyShift(sim,worker,sim.s.now) ? "shift" : "settlement_failed");
    return false;
    }
  if(wage) {
    ss.gold[worker] += wage;
    if(funded) {
      auto& order = ss.supply.at(shop);
      recordFlow(sim,shop,&SocialFlows::orderPaid,wage);
      if(shop<sim.flows.size() && !sim.flows[shop].deliveredAt) {
        auto& f = sim.flows[shop];
        f.paidOrderAt = f.postedAt;
        f.paidHireAt = it->second.deadline-JobTerm-sim.world->startTime()+1;
        f.paidWalkAt = sim.flows[worker].departedAt;
        firstFlowEvent(sim,shop,&SocialFlows::deliveredAt);
        if(ss.merchantFood.at(shop)<2)
          f.paidRecoveryAt = f.deliveredAt;
        }
      if(sim.localOffers==LocalOffers::Counter && order.remaining==2)
        sim.renewals[shop] = {worker};
      if(--order.remaining==0) {
        order.wage = 0;
        order.deadline = 0;
        recordFlow(sim,shop,&SocialFlows::orderFilled);
        }
      } else {
      ss.gold[shop] -= wage;
      }
    recordFlow(sim,worker,&SocialFlows::jobCoinIn,wage);
    recordFlow(sim,shop,&SocialFlows::jobCoinOut,wage);
    } else {
    moveFood(sim,Store::Personal,shop,Store::Personal,worker);
    ++ss.foodStock[worker];
    --ss.foodStock[shop];
    recordFlow(sim,worker,&SocialFlows::jobFoodIn);
    recordFlow(sim,shop,&SocialFlows::jobFoodOut);
    }
  --ss.goodsStock[worker];
  moveFood(sim,Store::Cargo,worker,Store::Shelf,shop,1,2);
  --ss.foodCargo[worker];
  ss.merchantFood[shop] += 2;
  recordFlow(sim,worker,&SocialFlows::goodsSold);
  recordFlow(sim,worker,&SocialFlows::cargoSold);
  recordFlow(sim,shop,&SocialFlows::goodsReceived);
  traceJob(sim,worker,shop,"paid",0,wage);
  recordFlow(sim,worker,&SocialFlows::jobDone);
  ss.hiredWorker.erase(shop);
  ss.privateJobs.erase(it);
  updateShelf(sim,shop,true);
  auto& xp = ss.careers[worker].experience;
  if(xp<5)
    ++xp;
  if(xp>=2 && SocialRole(ss.socialRole[worker])==SocialRole::Citizen && ss.dutyGroupOf[worker]==NoDutyGroup) {
    ss.socialRole[worker] = uint8_t(SocialRole::Producer);
    recordFlow(sim,worker,&SocialFlows::learned);
    }
  upsertRelation(sim,worker,residentIdOf(sim,shop),4,+3,+3,0);
  upsertRelation(sim,shop,residentIdOf(sim,worker),4,+3,+3,0);
  ++ss.stats.tradesGoods;
  detail::emit(sim,EventKind::TradeDone,worker,uint8_t(SocialAction::TradeSellGoods),shop,uint32_t(wage),1);
  return true;
  }

uint8_t peerQuote(const Sim& sim, uint32_t buyer, uint32_t seller) {
  const auto& ss = sim.s.social;
  const auto& cfg = sim.world->config.social;
  if(!cfg.strictEconomy || !cfg.directTrade || !localPartners(sim,buyer,seller) ||
     ss.foodStock[buyer]>14 || !ss.foodCargo[seller] || ss.privateJobs.count(seller) || ss.merchantFood.count(seller))
    return 0;
  const auto terms = !sim.directPrices.empty() && sim.directPrices.at(seller).surplus(sim.s.now) ?
                     PeerDiscount : ss.foodCargo[seller]>1 ? PeerBid : PeerCounter;
  if(ss.gold[buyer]>=peerPrice(cfg,terms))
    return terms;
  if(ss.goodsStock[buyer]>ss.foodCargo[buyer] && ss.goodsStock[seller]-ss.foodCargo[seller]<2)
    return PeerBarter;
  return 0;
  }

bool canConsign(const Sim& sim, uint32_t owner, uint32_t shop) {
  const auto& ss = sim.s.social;
  const auto& cfg = sim.world->config.social;
  return cfg.strictEconomy && cfg.consignment && cfg.baseFoodPrice>=3 && ss.nextDailyAt>sim.s.now &&
         !ss.merchantFood.count(owner) && !ss.privateJobs.count(owner) && ss.foodCargo[owner] && !ss.consignments.count(shop) &&
         acceptsLot(sim,shop,false) && localPartners(sim,owner,shop) &&
         !ss.hasConsignmentOwner(owner);
  }

bool settleLocalPurchase(Sim& sim, uint32_t buyer, uint32_t seller, uint8_t terms) {
  auto& ss = sim.s.social;
  const auto& cfg = sim.world->config.social;
  if(!cfg.strictEconomy || !localPartners(sim,buyer,seller) || ss.foodStock[buyer]>14 ||
     (sim.s.place[buyer]!=sim.s.place[seller] && !detail::near(*sim.world,sim.s.place[buyer],sim.s.place[seller])))
    return false;
  int32_t price = 0;
  if(terms==BuyConsigned) {
    auto lot = ss.consignments.find(seller);
    if(lot==ss.consignments.end() || lot->second.expires<=sim.s.now || lot->second.owner==buyer ||
       !isHumanActive(sim,lot->second.owner) || ss.gold[buyer]<lot->second.price)
      return false;
    price = lot->second.price;
    const auto owner = lot->second.owner;
    const auto fee = (price+2)/4;
    moveFood(sim,Store::Consigned,seller,Store::Personal,buyer,1,2);
    ss.eraseConsignment(lot);
    ss.gold[seller] += fee;
    ss.gold[owner] += price-fee;
    recordShopSale(sim,seller,price);
    recordFlow(sim,seller,&SocialFlows::goodsCost,price-fee);
    recordFlow(sim,seller,&SocialFlows::commission,fee);
    recordFlow(sim,owner,&SocialFlows::goodsRevenue,price-fee);
    recordFlow(sim,owner,&SocialFlows::consignedSales);
    recordFlow(sim,buyer,&SocialFlows::foodCost,price);
    } else {
    // Refuse stale quotes. A walking buyer never switches to barter or pays more.
    if(!terms || peerQuote(sim,buyer,seller)!=terms)
      return false;
    price = peerPrice(cfg,terms);
    moveFood(sim,Store::Cargo,seller,Store::Personal,buyer,1,2);
    --ss.foodCargo[seller];
    --ss.goodsStock[seller];
    if(terms==PeerBarter) {
      --ss.goodsStock[buyer];
      ++ss.goodsStock[seller];
      recordFlow(sim,buyer,&SocialFlows::barterOut);
      recordFlow(sim,seller,&SocialFlows::barterIn);
      }
    ss.gold[seller] += price;
    recordFlow(sim,buyer,&SocialFlows::peerCost,price);
    recordFlow(sim,seller,&SocialFlows::peerRevenue,price);
    recordFlow(sim,buyer,&SocialFlows::peerBought);
    recordFlow(sim,seller,&SocialFlows::peerSold);
    if(!sim.directPrices.empty())
      ++sim.directPrices.at(seller).today;
    if(sim.traceMarket)
      sim.peerSettlements.push_back({sim.s.now-sim.world->startTime(),buyer,seller,price,
                                    terms==PeerBid ? "bid" : terms==PeerCounter ? "counter" :
                                    terms==PeerBarter ? "barter" : "discount"});
    }
  ss.gold[buyer] -= price;
  ss.foodStock[buyer] += 2;
  recordFlow(sim,buyer,&SocialFlows::foodBought,2);
  recordFlow(sim,buyer,&SocialFlows::bulkFilled);
  recordLastAction(ss,buyer,SocialAction::TradeBuyFood);
  ++ss.stats.tradesFood;
  firstFlowEvent(sim,buyer,&SocialFlows::firstTradeAt);
  detail::emit(sim,EventKind::TradeDone,buyer,uint8_t(SocialAction::TradeBuyFood),seller,uint32_t(price),2);
  return true;
  }

bool executeUnilateralSocial(Sim& sim, uint32_t npc, const Option& o) {
  auto& ss = sim.s.social;
  const auto& w = *sim.world;
  const auto& idx = w.socialIdx;
  const size_t foodNeed    = detail::cachedNeedIndex(w,idx.needFood,"food");
  const size_t leisureNeed = detail::cachedNeedIndex(w,idx.needLeisure,"leisure");
  const size_t socialNeed  = detail::cachedNeedIndex(w,idx.needSocial,"social");
  const size_t safetyNeed  = detail::cachedNeedIndex(w,idx.needSafety,"safety");
  const uint32_t target    = o.targetNpc;

  const auto isNearNow = [&](uint32_t u) -> bool {
    if(u>=ss.gold.size() || !isHumanActive(sim,u))
      return false;
    if(!detail::moving(sim.s,u))
      return sim.s.place[u]==sim.s.place[npc] || detail::near(w,sim.s.place[u],sim.s.place[npc]);
    return distCm3(location(sim,u).at,w.points.pos[sim.s.place[npc]])<=double(NearPointCm);
    };

  const auto retailReason = [&]() {
    return civicSeller(sim,target) && relationAffinity(sim,target,residentIdOf(sim,npc))<=w.config.social.merchantRefuseAff
           ? "civic" : "";
    };
  const bool single = o.socialAction==SocialAction::TradeBuyFood && !o.payloadSlot && o.foodDelta==1;
  const auto rejectTrade = [&](int64_t SocialFlows::*reason) {
    const bool meal = o.socialAction==SocialAction::TradeBuyMeal;
    if(sim.trackDemand && ss.merchantFood.count(target) &&
       (meal || (o.socialAction==SocialAction::TradeBuyFood && !o.payloadSlot))) {
      auto& local = sim.demand[target];
      if(reason==&SocialFlows::failUnavailable)
        ++local.closed;
      else if(reason==&SocialFlows::failCash)
        ++local.cash;
      else if(reason==&SocialFlows::failStock && (meal || ss.foodStock[npc]<(single ? 16 : 15)))
        local.refused[npc] = meal || single ? 1 : 2;
      }
    if(o.socialAction==SocialAction::TradeSellGoods)
      markOffer(sim,npc,o.payloadSlot,reason==&SocialFlows::failCapacity ? 2 : reason==&SocialFlows::failCash ? 4 : 0);
    if(!sim.directPrices.empty() && ordinarySale(o.socialAction,o.payloadSlot) &&
       !(o.payloadSlot&ToolLot) && (reason==&SocialFlows::failCapacity || reason==&SocialFlows::failCash))
      sim.directPrices.at(npc).refused = true;
    if(sim.traceMarket && (single || ordinarySale(o.socialAction,o.payloadSlot) || o.socialAction==SocialAction::TradeBuyMeal)) {
      const auto* why = reason==&SocialFlows::failCash ? "cash" : reason==&SocialFlows::failStock ? "stock" :
                        reason==&SocialFlows::failCapacity ? "capacity" : "unavailable";
      if(o.socialAction==SocialAction::TradeBuyMeal && npc<sim.mealTrips.size() && sim.mealTrips[npc].age>=0 &&
         reason==&SocialFlows::failUnavailable) {
        if(target==sim.counter.shop || target>=ss.gold.size() || !isHumanActive(sim,target) || isAsleep(sim,target))
          why = "closed";
        else if(detail::moving(sim.s,target) || sim.s.place[target]!=o.point)
          why = "moved";
        else if(relationAffinity(sim,target,residentIdOf(sim,npc))<=w.config.social.merchantRefuseAff)
          why = "hostile";
        else
          why = "closed";
        }
      const auto* kind = single ? "single_failed" : o.socialAction==SocialAction::TradeBuyMeal ? "meal_failed" : "sale_failed";
      marketEvent(sim,npc,kind,target,0,why);
      }
    if(o.socialAction==SocialAction::TradeSellGoods)
      recordFlow(sim,npc,&SocialFlows::deliveryRejected);
    recordFlow(sim,npc,reason);
    return false;
    };
  if(o.socialAction==SocialAction::TradeBuyMeal || o.socialAction==SocialAction::TradeBuyFood ||
     o.socialAction==SocialAction::TradeSellGoods) {
    if(!w.config.social.marketExchange && !(o.socialAction==SocialAction::TradeSellGoods && o.payloadSlot>=DeliverJob))
      return false;
    observeShop(sim,npc,target);
    }
  switch(o.socialAction) {
    case SocialAction::TradeBuyMeal: {
      if(!merchantAvailable(sim,npc,target,true) ||
         (npc<sim.mealTrips.size() && sim.mealTrips[npc].age>=0 && target!=sim.counter.shop &&
          sim.s.place[target]!=o.point))
        return rejectTrade(&SocialFlows::failUnavailable);
      const int32_t price = mealPrice(sim,target);
      const int32_t aid = mealAid(sim,npc,target,price);
      const int32_t cost = price-aid;
      if(ss.mealFunds(npc)<cost)
        return rejectTrade(&SocialFlows::failCash);
      if(ss.merchantFood[target]<=0)
        return rejectTrade(&SocialFlows::failStock);
      recordLastAction(ss,npc,o.socialAction);
      if(ss.gold[npc]<cost) {
        const int deficit = cost-ss.gold[npc];
        ss.homes[std::min(npc,ss.homes[npc].partner)].gold -= deficit;
        recordFlow(sim,npc,&SocialFlows::homeGoldIn,deficit);
        ss.gold[npc] += deficit;
        }
      if(aid>0) {
        ss.treasuryGold -= aid;
        sim.reliefCredit -= aid;
        sim.nextMealAid[npc] = sim.s.now+DaySeconds;
        recordFlow(sim,npc,&SocialFlows::publicReward,aid);
        }
      ss.gold[npc]    -= cost;
      ss.gold[target] += price;
      takeFood(sim,Store::Shelf,target);
      --ss.merchantFood[target];
      updateShelf(sim,target,false);
      recordFlow(sim,npc,&SocialFlows::foodCost,price);
      recordShopSale(sim,target,price);
      consumeEnergy(sim,npc,1,1,detail::productKcal(sim,2));
      recordFlow(sim,npc,&SocialFlows::mealsBought);
      if(aid>0 && sim.traceMarket)
        marketEvent(sim,npc,"meal_aid",target,aid);
      auto* paid = sim.traceMarket ? &marketEvent(sim,npc,"meal_paid",target,price,retailReason()) : nullptr;
      if(sim.trackDemand) {
        auto& local = sim.demand[target];
        local.refused.erase(npc);
        local.sold += 1;
        }
      recordFlow(sim,target,&SocialFlows::shopMeals);
      if(!sim.shelfPrices.empty())
        ++sim.shelfPrices.at(target).today;
      ss.dutyFlags[npc] |= DutyPaidMeal;
      if(foodNeed<needCount(w)) {
        if(paid && npc==sim.traceBuyer)
          paid->foodBefore = needLevel(sim,npc,foodNeed);
        detail::adjustNeedLevel(sim,npc,foodNeed,+0.75);
        if(paid && npc==sim.traceBuyer)
          paid->foodAfter = needLevel(sim,npc,foodNeed);
        }
      if(leisureNeed<needCount(w))
        detail::adjustNeedLevel(sim,npc,leisureNeed,+0.25);
      if(socialNeed<needCount(w))
        detail::adjustNeedLevel(sim,npc,socialNeed,+0.15);
      clampMood(ss.mood[npc],+450);
      upsertRelation(sim,npc,residentIdOf(sim,target),4,+3,+2,0);
      upsertRelation(sim,target,residentIdOf(sim,npc),4,+2,+2,0);
      ++ss.stats.tradesMeal;
      firstFlowEvent(sim,npc,&SocialFlows::firstTradeAt);
      detail::emit(sim,EventKind::TradeDone,npc,uint8_t(SocialAction::TradeBuyMeal),target,uint32_t(price),1);
      return true;
      }
    case SocialAction::TradeBuyFood: {
      if(o.payloadSlot!=0) {
        if(settleLocalPurchase(sim,npc,target,o.payloadSlot))
          return true;
        if(o.payloadSlot!=BuyConsigned)
          recordFlow(sim,npc,&SocialFlows::peerRefused);
        if(ss.foodStock[npc]>14)
          return rejectTrade(&SocialFlows::failCapacity);
        if(!localPartners(sim,npc,target) || !isNearNow(target))
          return rejectTrade(&SocialFlows::failUnavailable);
        if(o.payloadSlot==BuyConsigned ? !ss.consignments.count(target) : !ss.foodCargo[target])
          return rejectTrade(&SocialFlows::failStock);
        const auto price = o.payloadSlot==BuyConsigned ? w.config.social.baseFoodPrice :
                           peerPrice(w.config.social,o.payloadSlot);
        return rejectTrade(ss.gold[npc]<price ? &SocialFlows::failCash : &SocialFlows::failUnavailable);
        }
      if((single && (!sim.singlePortion || !w.config.social.strictEconomy)) || !merchantAvailable(sim,npc,target,true))
        return rejectTrade(&SocialFlows::failUnavailable);
      const int portions = single ? 1 : 2;
      const int32_t price = single ? mealPrice(sim,target) : foodPrice(sim,target);
      if(ss.gold[npc]<price)
        return rejectTrade(&SocialFlows::failCash);
      if(ss.merchantFood[target]<bulkThreshold(w.config.social)-2+portions)
        return rejectTrade(&SocialFlows::failStock);
      if(ss.foodStock[npc]+portions>16)
        return rejectTrade(&SocialFlows::failCapacity);
      recordLastAction(ss,npc,o.socialAction);
      ss.gold[npc]      -= price;
      ss.gold[target]   += price;
      moveFood(sim,Store::Shelf,target,Store::Personal,npc,portions);
      ss.merchantFood[target] -= portions;
      updateShelf(sim,target,false);
      recordFlow(sim,npc,&SocialFlows::foodCost,price);
      recordShopSale(sim,target,price);
      recordFlow(sim,npc,&SocialFlows::foodBought,portions);
      recordFlow(sim,npc,&SocialFlows::bulkFilled);
      if(sim.trackDemand) {
        auto& local = sim.demand[target];
        local.refused.erase(npc);
        local.sold += portions;
        }
      recordFlow(sim,target,&SocialFlows::shopBulk,portions);
      if(!sim.shelfPrices.empty())
        sim.shelfPrices.at(target).today += portions;
      ss.foodStock[npc] = uint8_t(ss.foodStock[npc]+portions);
      if(sim.traceMarket)
        marketEvent(sim,npc,single ? "single_paid" : "stock_paid",target,price,retailReason());
      upsertRelation(sim,npc,residentIdOf(sim,target),3,+2,+2,0);
      ++ss.stats.tradesFood;
      firstFlowEvent(sim,npc,&SocialFlows::firstTradeAt);
      detail::emit(sim,EventKind::TradeDone,npc,uint8_t(SocialAction::TradeBuyFood),target,uint32_t(price),portions);
      return true;
      }
    case SocialAction::TradeSellGoods: {
      if(o.payloadSlot>=DeliverJob) {
        if(!privateTrade(sim,npc,target,o.payloadSlot)) {
          traceJob(sim,npc,target,o.payloadSlot==DeliverJob ? "delivery_rejected" : "hire_rejected");
          recordFlow(sim,npc,&SocialFlows::jobRejected);
          return false;
          }
        recordLastAction(ss,npc,o.socialAction);
        return true;
        }
      if(ss.privateJobs.count(npc)) {
        if(sim.traceMarket && ordinarySale(o.socialAction,o.payloadSlot))
          marketEvent(sim,npc,"sale_failed",target,0,"contract");
        return false;
        }
      if(!merchantAvailable(sim,npc,target))
        return rejectTrade(&SocialFlows::failUnavailable);
      const bool strict = w.config.social.strictEconomy;
      if(strict && o.payloadSlot==Consign) {
        if(!canConsign(sim,npc,target)) {
          if(!acceptsLot(sim,target,false))
            markOffer(sim,npc,Consign,2);
          return rejectTrade(&SocialFlows::failUnavailable);
          }
        moveFood(sim,Store::Cargo,npc,Store::Consigned,target);
        ss.setConsignment(target,Consignment{npc,w.config.social.baseFoodPrice,ss.nextDailyAt});
        --ss.foodCargo[npc];
        --ss.goodsStock[npc];
        recordFlow(sim,npc,&SocialFlows::deposited);
        if(sim.traceMarket)
          marketEvent(sim,npc,"sale_consign",target);
        recordLastAction(ss,npc,o.socialAction);
        return true;
        }
      if(strict && o.payloadSlot==Reclaim) {
        const auto it = ss.consignments.find(target);
        if(it==ss.consignments.end() || it->second.owner!=npc || !localPartners(sim,npc,target))
          return rejectTrade(&SocialFlows::failUnavailable);
        if(!hasCargoSpace(ss,npc))
          return rejectTrade(&SocialFlows::failCapacity);
        returnLots(sim,npc);
        recordFlow(sim,npc,&SocialFlows::cancelled);
        return true;
        }
      const bool tools = strict && (o.payloadSlot & ToolLot);
      if(ss.goodsStock[npc]==0 || (strict && (tools ? ss.goodsStock[npc]<=ss.foodCargo[npc] : !ss.foodCargo[npc])))
        return rejectTrade(&SocialFlows::failStock);
      if(strict && !acceptsLot(sim,target,tools))
        return rejectTrade(&SocialFlows::failCapacity);
      const int32_t freight = strict && (o.payloadSlot & Hauled) ? 1 : 0;
      const int32_t price = lotPrice(sim,target,tools)+freight;
      if(w.config.social.strictEconomy && ss.gold[target]<price)
        return rejectTrade(&SocialFlows::failCash);
      recordLastAction(ss,npc,o.socialAction);
      --ss.goodsStock[npc];
      ss.gold[npc] += price;
      recordFlow(sim,npc,&SocialFlows::goodsSold);
      recordFlow(sim,target,&SocialFlows::goodsReceived);
      recordFlow(sim,npc,&SocialFlows::goodsRevenue,price);
      if(ss.gold[target]>=price) {
        ss.gold[target] -= price;
        recordFlow(sim,target,&SocialFlows::goodsCost,price);
        } else {
        ss.treasuryGold -= price; // district trade clearing
        recordFlow(sim,target,&SocialFlows::clearing,price);
        }
      recordFlow(sim,npc,&SocialFlows::freight,freight);
      if(tools) {
        ++ss.goodsStock[target];
        recordFlow(sim,target,&SocialFlows::toolsReceived);
        } else {
        if(strict) {
          moveFood(sim,Store::Cargo,npc,Store::Shelf,target,1,2);
          --ss.foodCargo[npc];
          recordFlow(sim,npc,&SocialFlows::cargoSold);
          }
        if(sim.trackDemand)
          sim.demand[target].incoming += 2;
        ss.merchantFood[target] += 2;
        updateShelf(sim,target,true);
        }
      if(sim.traceMarket)
        marketEvent(sim,npc,"sale_paid",target,price,tools ? "tools" : "crop");
      upsertRelation(sim,npc,residentIdOf(sim,target),4,+3,+3,0);
      upsertRelation(sim,target,residentIdOf(sim,npc),4,+3,+3,0);
      ++ss.stats.tradesGoods;
      firstFlowEvent(sim,npc,&SocialFlows::firstTradeAt);
      detail::emit(sim,EventKind::TradeDone,npc,uint8_t(SocialAction::TradeSellGoods),target,uint32_t(price),1);
      return true;
      }
    case SocialAction::Gossip: {
      if(target>=ss.gold.size() || isAsleep(sim,target) || !isNearNow(target))
        return false;
      recordLastAction(ss,npc,o.socialAction);
      passGossipBelief(sim,npc,target,o.payloadSlot);
      if(socialNeed<needCount(w))
        detail::adjustNeedLevel(sim,npc,socialNeed,+0.20);
      setCooldown(sim,npc,target,w.config.social.pairCooldownSec/2);
      return true;
      }
    case SocialAction::ConflictArgue:
    case SocialAction::ConflictAccuse: {
      if(target>=ss.gold.size() || isAsleep(sim,target) || !isNearNow(target))
        return false;
      recordLastAction(ss,npc,o.socialAction);
      upsertRelation(sim,npc,residentIdOf(sim,target),4,-14,-12,0);
      upsertRelation(sim,target,residentIdOf(sim,npc),4,-16,-14,0);
      clampMood(ss.mood[npc],-400);
      clampMood(ss.mood[target],-600);
      BeliefSlot bl;
      bl.subject  = residentIdOf(sim,target);
      bl.object   = residentIdOf(sim,npc);
      bl.timeMin  = currentMinute(sim);
      bl.kind     = uint8_t(o.socialAction==SocialAction::ConflictAccuse ? BeliefKind::Theft : BeliefKind::Argue);
      bl.source   = uint8_t(BeliefSource::Inferred);
      bl.strength = 170;
      addBelief(sim,target,bl);
      ++ss.stats.conflicts;
      setCooldown(sim,npc,target,w.config.social.pairCooldownSec*4);
      detail::emit(sim,EventKind::ConflictHappened,npc,uint8_t(o.socialAction),target,0,0);
      detail::askSocial(sim,target,CauseFreeEntry);
      return true;
      }
    case SocialAction::SafetyShelter: {
      recordLastAction(ss,npc,o.socialAction);
      clampSafety(ss.safety[npc],+3500);
      if(safetyNeed<needCount(w))
        detail::adjustNeedLevel(sim,npc,safetyNeed,+0.50);
      clampMood(ss.mood[npc],+200);
      return true;
      }
    case SocialAction::SafetyAlertGuard: {
      if(target>=ss.gold.size() || isAsleep(sim,target) || !isNearNow(target))
        return false;
      recordLastAction(ss,npc,o.socialAction);
      passGossipBelief(sim,npc,target,o.payloadSlot);
      clampSafety(ss.safety[npc],+2500);
      if(safetyNeed<needCount(w))
        detail::adjustNeedLevel(sim,npc,safetyNeed,+0.40);
      ++ss.stats.alerts;
      setCooldown(sim,npc,target,w.config.social.pairCooldownSec*4);
      detail::askSocial(sim,target,CauseFreeEntry);
      return true;
      }
    case SocialAction::SafetyIntervene: {
      recordLastAction(ss,npc,o.socialAction);
      clampSafety(ss.safety[npc],+2500);
      if(safetyNeed<needCount(w))
        detail::adjustNeedLevel(sim,npc,safetyNeed,+0.35);
      const uint32_t g = w.points.graph[sim.s.place[npc]];
      ss.forEachAtPoint(g,[&](uint32_t other) {
        if(other<ss.safety.size() && isNearNow(other))
          clampSafety(ss.safety[other],+2000);
        return true;
        });
      return true;
      }
    case SocialAction::TaskWork: {
      const uint32_t tid = ss.activeTask[npc];
      if(tid==NoTask || tid>=ss.tasks.size())
        return false;
      const auto& t = ss.tasks[tid];
      const uint32_t tSlot = slotOfResidentId(sim,t.targetNpc);
      if(t.kind==uint8_t(TaskKind::DeliverNews)) {
        if(tSlot>=ss.gold.size() || !isNearNow(tSlot) || !passGossipBelief(sim,npc,tSlot,uint8_t(t.targetObj)))
          return false;
        } else if(t.kind==uint8_t(TaskKind::FetchFood)) {
        if(tSlot>=ss.gold.size() || !isNearNow(tSlot) || ss.foodStock[npc]==0 || ss.foodStock[tSlot]>=16)
          return false;
        recordFlow(sim,npc,&SocialFlows::helpFoodOut);
        recordFlow(sim,tSlot,&SocialFlows::helpFoodIn);
        moveFood(sim,Store::Personal,npc,Store::Personal,tSlot);
        --ss.foodStock[npc];
        ss.foodStock[tSlot] = uint8_t(std::min<int>(16,int(ss.foodStock[tSlot])+1));
        } else if(t.kind==uint8_t(TaskKind::SettleDebt)) {
        if(tSlot>=ss.gold.size() || !isNearNow(tSlot))
          return false;
        const uint32_t otherRes = t.targetNpc;
        const auto* r = findRelation(sim,npc,otherRes);
        const int32_t owed = (r && !(r->roleBits & RelMealLoan) && r->debt<0) ? -int32_t(r->debt) : 0;
        if(owed<=0 || ss.gold[npc]<owed)
          return false;
        ss.gold[npc]   -= owed;
        recordFlow(sim,npc,&SocialFlows::debtOut,owed);
        recordFlow(sim,tSlot,&SocialFlows::debtIn,owed);
        ss.gold[tSlot] += owed;
        upsertRelation(sim,npc,otherRes,6,+8,+12,+owed);
        upsertRelation(sim,tSlot,residentIdOf(sim,npc),6,+10,+14,-owed);
        } else if(t.kind==uint8_t(TaskKind::Directive)) {
        if(t.targetNpc!=NoNpc && t.targetNpc!=PlayerId) {
          if(tSlot>=ss.gold.size() || !isNearNow(tSlot))
            return false;
          } else if(t.targetObj>=w.points.size() ||
                    (sim.s.place[npc]!=t.targetObj && !detail::near(w,sim.s.place[npc],t.targetObj))) {
          return false;
          }
        } else {
        return false; // defensively reject unsupported or undefined TaskKind
        }
      recordLastAction(ss,npc,o.socialAction);
      completeTask(sim,tid,true);
      return true;
      }
    case SocialAction::Steal: {
      if(target<ss.gold.size() && !isNearNow(target))
        return false;
      recordLastAction(ss,npc,o.socialAction);
      ++ss.stats.stealsAttempted;
      ss.stealCooldown[npc] = detail::toSimTime(sim.s.now+w.config.social.stealCooldownSec);
      const uint32_t g = w.points.graph[sim.s.place[npc]];
      // Check awake witnesses at this point and 1-hop adjacent points within NearPointCm.
      std::vector<uint32_t> witnesses;
      auto scanWit = [&](uint32_t gp) {
        ss.forEachAtPoint(gp,[&](uint32_t p) {
          if(p!=npc && p!=target && !isAsleep(sim,p) && isNearNow(p))
            witnesses.push_back(p);
          return true;
          });
        };
      scanWit(g);
      if(g+1<w.edgeBegin.size())
        for(uint32_t e=w.edgeBegin[g]; e<w.edgeBegin[g+1]; ++e)
          scanWit(w.edgeTo[e]);
      std::sort(witnesses.begin(),witnesses.end());
      witnesses.erase(std::unique(witnesses.begin(),witnesses.end()),witnesses.end());
      const bool caught = !witnesses.empty() || (target<ss.gold.size() && !isAsleep(sim,target) && isNearNow(target));
      int32_t stolenGold = 0;
      uint8_t stolenFood = 0;
      if(caught) {
        ++ss.stats.stealsCaught;
        BeliefSlot bl;
        bl.subject  = residentIdOf(sim,npc);
        bl.object   = target<ss.gold.size() ? residentIdOf(sim,target) : sim.s.place[npc];
        bl.timeMin  = currentMinute(sim);
        bl.kind     = uint8_t(BeliefKind::Theft);
        bl.source   = uint8_t(BeliefSource::Saw);
        bl.strength = 255;
        for(uint32_t wt:witnesses) {
          addBelief(sim,wt,bl);
          upsertRelation(sim,wt,residentIdOf(sim,npc),6,-25,-35,0);
          clampSafety(ss.safety[wt],-2500);
          detail::askSocial(sim,wt,CauseFreeEntry);
          }
        if(target<ss.gold.size()) {
          addBelief(sim,target,bl);
          upsertRelation(sim,target,residentIdOf(sim,npc),8,-35,-45,0);
          }
        clampMood(ss.mood[npc],-800);
        } else if(target<ss.gold.size()) {
        auto cache = ss.supply.find(target);
        if(cache!=ss.supply.end() && cache->second.reserve && ss.foodStock[npc]<4) {
          moveFood(sim,Store::Reserve,target,Store::Personal,npc);
          --cache->second.reserve;
          recordFlow(sim,target,&SocialFlows::reserveStolen);
          ++ss.foodStock[npc];
          recordFlow(sim,npc,&SocialFlows::theftFoodIn);
          stolenFood = 1;
          } else if(ss.foodStock[target]>0 && ss.foodStock[npc]<4) {
          moveFood(sim,Store::Personal,target,Store::Personal,npc);
          --ss.foodStock[target];
          recordFlow(sim,target,&SocialFlows::theftFoodOut);
          recordFlow(sim,npc,&SocialFlows::theftFoodIn);
          ++ss.foodStock[npc];
          stolenFood = 1;
          }
        if(ss.gold[target]>0) {
          stolenGold = std::min<int32_t>(ss.gold[target],10);
          ss.gold[target] -= stolenGold;
          recordFlow(sim,target,&SocialFlows::theftGoldOut,stolenGold);
          recordFlow(sim,npc,&SocialFlows::theftGoldIn,stolenGold);
          ss.gold[npc]    += stolenGold;
          }
        }
      detail::emit(sim,EventKind::StealHappened,npc,caught ? 1 : 0,target,uint32_t(stolenGold),stolenFood);
      return true;
      }
    default:
      return false;
    }
  }

} // namespace

bool takeHomeRation(Sim& sim, uint32_t npc) {
  auto& ss = sim.s.social;
  const auto* pool = ss.pool(npc);
  if(!pool || !pool->food || ss.foodStock[npc])
    return false;
  moveFood(sim,Store::Home,std::min(npc,ss.homes[npc].partner),Store::Personal,npc);
  --ss.homes[std::min(npc,ss.homes[npc].partner)].food;
  ++ss.foodStock[npc];
  recordFlow(sim,npc,&SocialFlows::homeFoodIn);
  return true;
  }

bool homeGrower(const Sim& sim, uint32_t npc) {
  const auto& ss = sim.s.social;
  const auto* pool = ss.pool(npc);
  if(!pool && !sim.soloPantry)
    return false;
  const auto available = [&](uint32_t i) {
    return !ss.merchantFood.count(i) && !ss.privateJobs.count(i) &&
           ss.activeTask[i]==NoTask && !isOnDutyShift(sim,i,sim.s.now);
    };
  if(!pool)
    return ss.foodStock[npc]<2 && available(npc);
  if(pool->food>=2)
    return false;
  const auto other = ss.homes[npc].partner;
  // The poorer available member supplies food while the other can earn cash.
  return available(npc) && (!available(other) || ss.gold[npc]<ss.gold[other] ||
                           (ss.gold[npc]==ss.gold[other] && npc<other));
  }

// --- Public S6-a API -----------------------------------------------------------------------------------------

// findRelation / relationAffinity / relationTrust live in social_teacher.cpp.

void upsertRelation(Sim& sim, uint32_t npc, uint32_t otherId,
                    int dFam, int dAff, int dTrust, int dDebt, uint8_t addRoleBits) {
  auto& ss = sim.s.social;
  if(npc>=ss.relOffset.size() || otherId==residentIdOf(sim,npc) || otherId==NoNpc)
    return;
  if(npc<sim.world->npcs.size() && (!sim.world->npcs.person[npc] || !sim.world->npcNeeds[npc]))
    return;
  const uint16_t today = currentDay(sim);
  if(auto* existing = findRelationMut(sim,npc,otherId)) {
    existing->fam      = uint8_t(std::clamp(int(existing->fam)+dFam,0,255));
    existing->aff      = int8_t(std::clamp(int(existing->aff)+dAff,-127,127));
    existing->trust    = uint8_t(std::clamp(int(existing->trust)+dTrust,0,255));
    existing->debt     = int16_t(std::clamp(int(existing->debt)+dDebt,-32000,32000));
    existing->roleBits = uint8_t(existing->roleBits | addRoleBits);
    if(existing->debt!=0) existing->roleBits = uint8_t(existing->roleBits | RelActiveDebt);
    else                  existing->roleBits = uint8_t(existing->roleBits & ~(RelActiveDebt | RelMealLoan));
    existing->lastDay  = today;
    return;
    }
  uint32_t off = ss.relOffset[npc];
  const uint8_t cap = ss.relCap[npc];
  uint8_t idx = ss.relCount[npc];
  if(idx>=cap) {
    const uint8_t maxCap = relationMaxCap(ss,npc);
    if(cap<maxCap) {
      const uint8_t newCap = cap==0 ? uint8_t(InitRelCap) : uint8_t(std::min<uint8_t>(maxCap,uint8_t(cap*2)));
      const uint8_t newBucket = relationBucketIndex(newCap);
      uint32_t newOff = 0;
      if(!ss.relFree[newBucket].empty()) {
        newOff = ss.relFree[newBucket].back();
        ss.relFree[newBucket].pop_back();
        } else {
        newOff = uint32_t(ss.relPool.size());
        ss.relPool.resize(size_t(newOff)+newCap);
        }
      if(cap>0) {
        const uint32_t oldOff = off;
        for(uint8_t k=0; k<idx; ++k)
          ss.relPool[newOff+k] = ss.relPool[oldOff+k];
        for(uint8_t k=idx; k<newCap; ++k)
          ss.relPool[newOff+k] = RelationSlot{};
        for(uint8_t k=0; k<cap; ++k)
          ss.relPool[oldOff+k] = RelationSlot{};
        ss.relFree[relationBucketIndex(cap)].push_back(oldOff);
        } else {
        for(uint8_t k=0; k<newCap; ++k)
          ss.relPool[newOff+k] = RelationSlot{};
        }
      ss.relOffset[npc] = newOff;
      ss.relCap[npc]    = newCap;
      off = newOff;
      ++ss.relCount[npc];
      } else {
      // Evict lowest-value unprotected slot (never evict Pinned, ActiveDebt, or active Task partner).
      uint32_t taskOther = NoNpc;
      if(npc<ss.activeTask.size() && ss.activeTask[npc]!=NoTask && ss.activeTask[npc]<ss.tasks.size())
        taskOther = ss.tasks[ss.activeTask[npc]].targetNpc;
      int bestScore = std::numeric_limits<int>::max();
      uint8_t victim = cap;
      for(uint8_t i=0; i<cap; ++i) {
        const auto& s = ss.relPool[off+i];
        if((s.roleBits & (RelPinned | RelActiveDebt))!=0 || s.debt!=0 || s.otherId==taskOther)
          continue;
        const int unseen = today>s.lastDay ? int(today-s.lastDay) : 0;
        const int score  = std::abs(int(s.aff)) + int(s.fam)/2 + std::abs(int(s.trust)-128)/2 - std::min(100,unseen*3);
        if(score<bestScore) {
          bestScore = score;
          victim = i;
          }
        }
      if(victim>=cap)
        return; // all slots protected
      idx = victim;
      }
    } else {
    ++ss.relCount[npc];
    }
  RelationSlot ns;
  ns.otherId  = otherId;
  ns.fam      = uint8_t(std::clamp(dFam,0,255));
  ns.aff      = int8_t(std::clamp(dAff,-127,127));
  ns.trust    = uint8_t(std::clamp(128+dTrust,0,255));
  ns.debt     = int16_t(std::clamp(dDebt,-32000,32000));
  ns.roleBits = uint8_t(addRoleBits | (ns.debt!=0 ? RelActiveDebt : 0));
  ns.lastDay  = today;
  ss.relPool[off+idx] = ns;
  }

template<class Accept>
static const BeliefSlot* selectReport(const Sim& sim, uint32_t npc, BeliefKind kind, Accept accept) {
  const auto& cfg = sim.world->config.social;
  if(!cfg.strictEconomy || !cfg.economicMemory || !economicKind(kind))
    return nullptr;
  const BeliefSlot* best = nullptr;
  for(const auto& b:beliefsOf(sim,npc)) {
    if(b.kind!=uint8_t(kind) || !b.subject || !b.strength || b.object>=sim.world->points.size() ||
       b.timeMin>currentMinute(sim) || beliefExpired(sim,b) || !accept(b.object))
      continue;
    if(!best || b.strength>best->strength || (b.strength==best->strength && b.timeMin>best->timeMin))
      best = &b;
    }
  return best;
  }

const BeliefSlot* economicBelief(const Sim& sim, uint32_t npc, BeliefKind kind) {
  return selectReport(sim,npc,kind,[](uint32_t) { return true; });
  }

bool addBelief(Sim& sim, uint32_t npc, const BeliefSlot& b) {
  auto& ss = sim.s.social;
  if(npc>=ss.beliefBucket.size() || b.kind==uint8_t(BeliefKind::None))
    return false;
  const bool economic = economicKind(BeliefKind(b.kind));
  const auto& cfg = sim.world->config.social;
  if(economic && (!cfg.strictEconomy || !cfg.economicMemory || b.object>=sim.world->points.size() ||
                  b.subject>65535 || b.timeMin>currentMinute(sim) || beliefExpired(sim,b)))
    return false;
  if(ss.beliefBucket[npc]==NoBeliefBucket) {
    if(economic && !b.subject)
      return false;
    ss.beliefBucket[npc] = uint32_t(ss.beliefBuckets.size());
    ss.beliefBuckets.emplace_back();
    }
  purgeExpiredBeliefs(sim,npc);
  auto& bucket = ss.beliefBuckets[ss.beliefBucket[npc]];
  // Deduplicate by (kind, subject, object) within a 6-hour bucket.
  for(uint8_t i=0; i<bucket.count; ++i) {
    auto& e = bucket.slots[i];
    if(economic && e.kind==b.kind && e.object==b.object) {
      // A newer quote replaces the old amount. Repeated sightings do not reset
      // the gossip delay or tell count on every decision at the counter.
      const auto* pending = pendingBeliefAct(sim,npc);
      if((e.flags & BeliefTaskPinned) || (pending && pending->finish==i) || b.timeMin<e.timeMin ||
         (b.timeMin==e.timeMin && b.source!=uint8_t(BeliefSource::Saw) &&
          (e.source==uint8_t(BeliefSource::Saw) || e.strength>=b.strength)) ||
         (e.subject==b.subject && e.source==b.source && e.strength>=b.strength && b.timeMin-e.timeMin<60))
        return false;
      e = b;
      return true;
      }
    const uint32_t dt = e.timeMin>b.timeMin ? e.timeMin-b.timeMin : b.timeMin-e.timeMin;
    if(e.kind==b.kind && e.subject==b.subject && e.object==b.object && dt<=360) {
      if(e.strength>=b.strength)
        return false;
      e.strength = b.strength;
      e.source   = b.source;
      e.timeMin  = b.timeMin;
      return true;
      }
    }
  if(economic && !b.subject) // Zero retracts a prior observation without creating another entry.
    return false;
  if(bucket.count<BeliefCap) {
    bucket.slots[bucket.count++] = b;
    return true;
    }
  // Evict lowest-priority unpinned slot (never evict BeliefTaskPinned or pending Gossip/AlertGuard payload!).
  auto* pend = pendingBeliefAct(sim,npc);
  uint8_t victim = BeliefCap;
  int lowest = std::numeric_limits<int>::max();
  for(uint8_t i=0; i<BeliefCap; ++i) {
    const auto& e = bucket.slots[i];
    if((e.flags & BeliefTaskPinned)!=0 || (pend && pend->finish==i))
      continue;
    const int score = int(e.strength)+(beliefIsMajor(BeliefKind(e.kind)) ? 80 : 0);
    if(score<lowest) {
      lowest = score;
      victim = i;
      }
    }
  if(victim>=BeliefCap)
    return false;
  bucket.slots[victim] = b;
  return true;
  }

// beliefsOf / mealPrice / foodPrice / goodsPrice / isOnDutyShift / dutyPartner live in social_teacher.cpp.

void patch(Sim& sim, std::span<const Patch> patches, std::span<PatchResult> results) {
  if(results.size()<patches.size())
    throw std::invalid_argument("society patch: results span smaller than patches");
  const bool on = socialEnabled(sim);
  for(size_t i=0; i<patches.size(); ++i) {
    const auto& p = patches[i];
    auto& res = results[i];
    res = PatchResult{};
    if(!on) {
      res.status = PatchRejectReason::Disabled;
      continue;
      }
    auto& ss = sim.s.social;
    const auto reject = [&](PatchRejectReason r) {
      res.status = r;
      ++ss.stats.patchesRejected;
      detail::emit(sim,EventKind::PatchRejected,p.npc<sim.s.place.size() ? p.npc : 0u,uint8_t(r),uint32_t(p.kind),0,0);
      };
    if(p.expectedSeq!=0 && p.expectedSeq!=socialRevision(sim)) { reject(PatchRejectReason::StaleSeq); continue; }
    if(!isHumanActive(sim,p.npc))                    { reject(PatchRejectReason::InvalidNpc); continue; }
    const bool external = p.otherNpc==NoNpc || p.otherNpc==PlayerId;
    if((p.kind==PatchKind::TransferResource || p.kind==PatchKind::CreateTask) &&
       !external && !isHumanActive(sim,p.otherNpc)) {
      reject(PatchRejectReason::InvalidNpc);
      continue;
      }
    switch(p.kind) {
      case PatchKind::CreateTask: {
        const auto tk = TaskKind(p.subKind);
        if((tk!=TaskKind::DeliverNews && tk!=TaskKind::FetchFood &&
            tk!=TaskKind::SettleDebt  && tk!=TaskKind::Directive) ||
           (external && (tk!=TaskKind::Directive || p.point>=sim.world->points.size())) ||
           (p.parentTask!=NoTask && (p.parentTask>=ss.tasks.size() || external ||
            ss.tasks[p.parentTask].status!=uint8_t(TaskStatus::Active) ||
            ss.tasks[p.parentTask].executor==residentIdOf(sim,p.npc))))
          { reject(PatchRejectReason::InvalidArgs); continue; }
        const Time dl = sim.s.now + Time(std::max<uint16_t>(15,p.minutes))*60;
        const uint32_t giver = p.otherNpc==NoNpc ? PlayerId :
                               (p.otherNpc<sim.s.place.size() ? residentIdOf(sim,p.otherNpc) : p.otherNpc);
        const uint32_t targetRes = (p.otherNpc==NoNpc || p.otherNpc==PlayerId) ? NoNpc : giver;
        if(tk==TaskKind::SettleDebt) {
          const auto* r = findRelation(sim,p.npc,targetRes);
          if(r && (r->roleBits & RelMealLoan)) {
            reject(PatchRejectReason::InvalidArgs);
            continue;
            }
          }
        const uint16_t rew = uint16_t(std::clamp(p.goldDelta,0,65000));
        res.createdId = createTaskInternal(sim,TaskKind(p.subKind),giver,p.npc,
                                           targetRes,p.point,dl,rew,p.parentTask);
        ++ss.stats.patchesApplied;
        detail::emit(sim,EventKind::PatchApplied,p.npc,uint8_t(p.kind),giver,res.createdId,0);
        detail::askSocial(sim,p.npc,CauseFreeEntry);
        break;
        }
      case PatchKind::TransferResource: {
        const int64_t gold = p.goldDelta, food = p.foodDelta;
        const auto validBalance = [&](uint32_t slot, int64_t dg, int64_t df) {
          const int64_t g = ss.gold[slot]+dg, f = ss.foodStock[slot]+df;
          if(g<0 || f<0) { reject(PatchRejectReason::InsufficientResource); return false; }
          if(g>INT32_MAX || f>16) { reject(PatchRejectReason::InvalidArgs); return false; }
          return true;
          };
        if(external && sim.world->config.social.strictEconomy) {
          reject(PatchRejectReason::InvalidArgs);
          continue;
          }
        if(!validBalance(p.npc,gold,food) || (!external && !validBalance(p.otherNpc,-gold,-food)))
          continue;
        ss.gold[p.npc] += p.goldDelta;
        if(!external && food && p.npc!=p.otherNpc)
          moveFood(sim,Store::Personal,food>0 ? p.otherNpc : p.npc,Store::Personal,food>0 ? p.npc : p.otherNpc,int(std::abs(food)));
        ss.foodStock[p.npc] = uint8_t(ss.foodStock[p.npc]+food);
        if(!external) {
          ss.gold[p.otherNpc] -= p.goldDelta;
          ss.foodStock[p.otherNpc] = uint8_t(ss.foodStock[p.otherNpc]-food);
          }
        ++ss.stats.patchesApplied;
        detail::emit(sim,EventKind::PatchApplied,p.npc,uint8_t(p.kind),p.otherNpc,uint32_t(std::abs(gold)),0);
        break;
        }
      case PatchKind::AdjustRelation: {
        if(p.otherNpc==NoNpc) { reject(PatchRejectReason::InvalidArgs); continue; }
        // An automatic loan can only change through the two-sided settlement.
        const auto* r = findRelation(sim,p.npc,p.otherNpc);
        if(p.dDebt!=0 && r && (r->roleBits & RelMealLoan)) {
          reject(PatchRejectReason::InvalidArgs);
          continue;
          }
        upsertRelation(sim,p.npc,p.otherNpc,8,p.dAff,p.dTrust,p.dDebt);
        ++ss.stats.patchesApplied;
        detail::emit(sim,EventKind::PatchApplied,p.npc,uint8_t(p.kind),p.otherNpc,0,0);
        break;
        }
      case PatchKind::InjectBelief: {
        BeliefSlot b;
        b.subject  = p.otherNpc;
        b.object   = p.point;
        b.timeMin  = currentMinute(sim);
        b.kind     = p.subKind==0 ? uint8_t(BeliefKind::Patch) : p.subKind;
        b.source   = p.source;
        b.strength = p.strength;
        b.flags    = p.flags;
        if(!addBelief(sim,p.npc,b) && economicKind(BeliefKind(b.kind))) {
          reject(PatchRejectReason::InvalidArgs);
          continue;
          }
        if(BeliefKind(b.kind)==BeliefKind::ThreatAtPlace || BeliefKind(b.kind)==BeliefKind::Murder ||
           BeliefKind(b.kind)==BeliefKind::Assault)
          clampSafety(ss.safety[p.npc],-2500);
        ++ss.stats.patchesApplied;
        detail::emit(sim,EventKind::PatchApplied,p.npc,uint8_t(p.kind),b.subject,b.kind,0);
        detail::askSocial(sim,p.npc,CauseFreeEntry);
        break;
        }
      case PatchKind::OverrideActivity: {
        if(p.point==NoPoint || p.point>=sim.world->points.size() || !canRespondSocial(sim,p.npc))
          { reject(PatchRejectReason::InvalidArgs); continue; }
        detail::cancelSocialActivity(sim,p.npc);
        detail::releaseForSocial(sim,p.npc);
        sim.s.mode[p.npc] = uint8_t(Mode::Chosen);
        auto& act = allocChosenActivity(sim.s,p.npc);
        act.type   = uint8_t(OptionType::Social);
        act.kind   = NoKind;
        act.point  = p.point;
        act.object = NoObject;
        act.begin  = NoSimTime;
        act.end    = detail::toSimTime(sim.s.now+Time(std::max<uint16_t>(5,p.minutes))*60);
        act.minEnd = act.end;
        const uint16_t st = p.state<sim.world->stateNames.size() ? p.state : sim.s.state[p.npc];
        detail::setState(sim,p.npc,st,ActivityReason::Chosen,detail::moving(sim.s,p.npc) ? NoPoint : sim.s.place[p.npc]);
        if(!detail::moving(sim.s,p.npc))
          detail::follow(sim,p.npc);
        ++ss.stats.patchesApplied;
        detail::emit(sim,EventKind::PatchApplied,p.npc,uint8_t(p.kind),p.point,p.minutes,0);
        break;
        }
      }
    }
  }

// --- Internal S6-a Hooks (namespace Society::detail) ---------------------------------------------------------

namespace detail {

// Integrate the state before each event. Only the rostered evening worker earns a wage.
// The day runner advances at five-minute marks, including both shift boundaries.
// The village runner offers the same real evening vacancy to its last two
// residents. Lock the full award outside the spendable treasury before travel.
void planCounter(Sim& sim,int term,int daysLeft,bool rotate) {
  auto& c = sim.counter;
  auto& ss = sim.s.social;
  const auto opening = sim.s.now/DaySeconds*DaySeconds+18*3600;
  if(opening<=c.opening)
    return;
  c.opening = opening;
  const auto incumbent = c.relief;
  const auto available = [&](uint32_t i) {
    return isHumanActive(sim,i) && !ss.privateJobs.count(i) && ss.activeTask[i]==NoTask &&
           !ss.merchantFood.count(i) && ss.dutyGroupOf[i]==NoDutyGroup;
    };
  const bool shopOpen = isHumanActive(sim,c.shop) && ss.merchantFood.count(c.shop);
  if(c.reserved) {
    if(shopOpen && c.lastAttendance && available(incumbent))
      return;
    traceJob(sim,incumbent,c.shop,"counter_cancel",c.reserved*600,c.reserved);
    ss.treasuryGold += c.reserved;
    c.reserved = 0;
    }
  c.relief = NoNpc;
  const int budget = std::min(term,daysLeft)*24;
  if(!shopOpen || ss.treasuryGold<budget)
    return;
  const auto first = uint32_t(sim.world->npcs.size()-1);
  // Rotation changes the order of offers only. A complete absence still costs one renewal.
  const auto alternate = incumbent==first ? first-1 : first;
  const auto preferred = incumbent!=NoNpc && !rotate && c.lastAttendance>=7200 ? incumbent : alternate;
  for(auto i:{preferred,preferred==first ? first-1 : first}) {
    if(!available(i) || (i==incumbent && !c.lastAttendance) ||
       (!ss.foodStock[i] && ss.mealFunds(i)<sim.world->config.social.baseMealPrice) ||
       bestSupplyBid(sim,i,false)>6) {
      traceJob(sim,i,c.shop,"counter_decline");
      continue;
      }
    c.relief = i;
    ss.treasuryGold -= budget;
    c.reserved = budget;
    traceJob(sim,i,c.shop,incumbent!=NoNpc && incumbent!=i ? "counter_replace" : "counter_sign",
             budget*600,budget);
    return;
    }
  }

void creditCounter(Sim& sim,Time until) {
  auto& c = sim.counter;
  if(until<=sim.s.now || c.relief==NoNpc)
    return;
  const auto start = sim.s.now/DaySeconds*DaySeconds+18*3600;
  const auto close = start+4*3600;
  if(sim.s.now<start || sim.s.now>=close || (c.opening && (start!=c.opening || !c.reserved)))
    return;
  const auto through = std::min(until,close);
  if(through<=c.creditedUntil)
    return;
  if(counterClerk(sim)==c.relief)
    c.seconds += through-std::max(sim.s.now,c.creditedUntil);
  c.creditedUntil = through;
  if(until<close)
    return;
  auto& ss = sim.s.social;
  // A short visit still counts toward the next whole coin.
  auto& carry = c.opening ? c.carry[sim.world->npcs.size()-1-c.relief] : c.remainder;
  const auto earned = c.seconds+carry;
  const auto wage = int32_t(earned/600);
  carry = earned%600;
  if(c.opening) {
    c.lastAttendance = c.seconds;
    c.reserved -= 24;
    ss.treasuryGold += 24;
    }
  if(wage && ss.treasuryGold>=wage) {
    ss.treasuryGold -= wage;
    ss.gold[c.relief] += wage;
    ++ss.stats.shiftsPaid;
    recordFlow(sim,c.relief,&SocialFlows::shiftPay,wage);
    recordFlow(sim,c.relief,&SocialFlows::shiftPaidCount);
    } else if(wage) {
    recordFlow(sim,c.relief,&SocialFlows::shiftMiss,wage);
    recordFlow(sim,c.relief,&SocialFlows::shiftMissCount);
    }
  if(sim.traceMarket)
    sim.jobObservations.push_back({close-sim.world->startTime(),c.relief,c.shop,"counter_due",c.seconds,wage,ss.gold[c.relief]});
  c.seconds = 0;
  }

// Five-minute left endpoints for potential access. The planner never sees these probes.
void sampleCounter(Sim& sim) {
  const auto& w = *sim.world;
  const auto& ss = sim.s.social;
  const auto shop = sim.counter.shop;
  const auto clerk = counterClerk(sim);
  const auto stock = ss.merchantFood.at(shop);
  const auto price = mealPrice(sim,shop);
  const auto food = cachedNeedIndex(w,w.socialIdx.needFood,"food");
  marketEvent(sim,shop,"counter",clerk,stock).price = price;
  for(uint32_t i=0;i<w.npcs.size();++i) {
    if(i==shop || i==clerk || !isHumanActive(sim,i) || isAsleep(sim,i) || moving(sim.s,i) ||
       ss.hasRation(i) || food>=needCount(w) || needLevel(sim,i,food)>w.config.needs.critical[food])
      continue;
    auto& r = marketEvent(sim,i,"counter_access",clerk,stock);
    r.closed = clerk==NoNpc;
    r.remote = !atCounter(sim,i);
    r.price = price;
    r.broke = ss.mealFunds(i)<price;
    r.hostile = relationAffinity(sim,shop,residentIdOf(sim,i))<=w.config.social.merchantRefuseAff;
    r.stocked = stock>0;
    }
  }


void initSocial(Sim& sim) {
  const auto& w = *sim.world;
  if(!w.config.social.enabled || !sim.config.decisions)
    return;
  auto& ss = sim.s.social;
  const size_t n = w.npcs.size();
  ss.clear();
  if(w.config.social.strictEconomy)
    ss.forageReady.assign(w.points.size(),0);
  ss.gold.assign(n,0);
  sim.rationKcal.clear();
  ss.foodStock.assign(n,0);
  ss.goodsStock.assign(n,0);
  ss.foodCargo.assign(n,0);
  ss.mood.assign(n,0);
  ss.safety.assign(n,SafetyMax);
  ss.lastActions.assign(n,{0,0,0});
  ss.dutyFlags.assign(n,0);
  ss.activeTask.assign(n,NoTask);
  ss.socialRole.assign(n,uint8_t(SocialRole::Citizen));
  ss.socialSeq.assign(n,0);
  ss.pairOf.assign(n,NoPair);
  ss.dutyGroupOf.assign(n,NoDutyGroup);
  ss.dutyPhase.assign(n,0);
  ss.dutyWorkSec.assign(n,0);
  if(w.config.social.households)
    ss.homes.resize(n);
  if(sim.world->config.social.privateHiring)
    ss.careers.resize(sim.world->npcs.size());
  ss.dutyLastTick.assign(n,NoSimTime);
  ss.workLastTick.assign(n,NoSimTime);
  ss.relOffset.assign(n,0);
  ss.relCount.assign(n,0);
  ss.relCap.assign(n,0);
  ss.beliefBucket.assign(n,NoBeliefBucket);
  ss.atPointHead.assign(w.points.size(),NoNpc);
  ss.atPointTail.assign(w.points.size(),NoNpc);
  ss.atPointCount.assign(w.points.size(),0u);
  ss.atPointPrev.assign(n,NoNpc);
  ss.atPointNext.assign(n,NoNpc);
  ss.atPointBucket.assign(n,NoPoint);

  for(uint32_t i=0; i<n; ++i) {
    if(!w.npcs.person[i] || !w.npcNeeds[i])
      continue;
    const auto role = inferSocialRole(w,i);
    ss.socialRole[i] = uint8_t(role);
    const bool isHub = role==SocialRole::Merchant || role==SocialRole::Innkeeper;
    if(isHub)
      ss.dutyFlags[i] = uint8_t(ss.dutyFlags[i] | DutyIsHub);
    }
  }

void resetSocial(Sim& sim, uint64_t /*seed*/) {
  const auto& w = *sim.world;
  if(!w.config.social.enabled || !sim.config.decisions)
    return;
  initSocial(sim);
  auto& ss = sim.s.social;
  const auto& cfg = w.config.social;
  const size_t n = w.npcs.size();

  // Initialize resources and spatial index (s.place is populated right after resetSocial).
  for(uint32_t i=0; i<n; ++i) {
    if(w.npcs.startPoint[i]<w.points.size())
      socialOnPlaceChange(sim,i,NoPoint,w.npcs.startPoint[i]);
    if(!w.npcs.person[i] || !w.npcNeeds[i])
      continue;
    const auto role = SocialRole(ss.socialRole[i]);
    const bool shop = role==SocialRole::Merchant || role==SocialRole::Innkeeper;
    ss.gold[i]       = shop && !cfg.uniformStart ? cfg.startGold*4 : cfg.startGold;
    addFood(sim,Store::Personal,i,{sim.s.now},cfg.startFood);
    ss.foodStock[i]  = cfg.startFood;
    ss.goodsStock[i] = uint8_t(cfg.uniformStart || role==SocialRole::Producer);
    ss.mood[i]       = 1000; // calm positive baseline
    ss.safety[i]     = SafetyMax;
    ss.dutyLastTick[i] = toSimTime(sim.s.now);
    ss.workLastTick[i] = toSimTime(sim.s.now);
    if(shop) {
      ss.merchantFood[i] = cfg.uniformStart ? 0 : cfg.merchantTargetFood;
      addFood(sim,Store::Shelf,i,{sim.s.now},ss.merchantFood[i]);
      }
    }

  // Build universal DutyGroups (auto-slicing 24/7 duty routines by guild + proximity into staggered shifts).
  struct DutyCand { uint32_t npc; uint32_t postPt; uint32_t guild; };
  std::vector<DutyCand> cands;
  for(uint32_t i=0; i<n; ++i) {
    if(!w.npcs.person[i] || !w.npcNeeds[i])
      continue;
    uint32_t postPt = NoPoint;
    if(isDutyCandidate(w,i,postPt))
      cands.push_back({i,postPt,w.npcs.guild[i]});
    }
  // Index non-full DutyGroups by (guild, 45m spatial cell) for O(N) grouping at 1M scale.
  std::unordered_map<uint64_t,uint32_t> openDutyByGuildCell;
  for(const auto& c:cands) {
    const auto& cp = w.points.pos[c.postPt];
    const int64_t cx = int64_t(std::floor(double(cp[0])/4500.0)) & 0xFFFFF;
    const int64_t cz = int64_t(std::floor(double(cp[2])/4500.0)) & 0xFFFFF;
    const uint64_t cellKey = (uint64_t(c.guild & 0xFFFFFFu)<<40) | (uint64_t(cx)<<20) | uint64_t(cz);
    uint32_t found = NoDutyGroup;
    if(auto it = openDutyByGuildCell.find(cellKey); it!=openDutyByGuildCell.end()) {
      const uint32_t gi = it->second;
      auto& dg = ss.dutyGroups[gi];
      if(dg.memberCount<8 && dg.postCount>0 && distCm3(w.points.pos[dg.workPoints[0]],cp)<=4500.0)
        found = gi;
      }
    if(found==NoDutyGroup) {
      found = uint32_t(ss.dutyGroups.size());
      DutyGroup dg;
      dg.roleKind       = uint8_t(dutyRoleOf(w,c.npc,SocialRole(ss.socialRole[c.npc])));
      dg.shiftHours     = cfg.shiftHours;
      dg.payPerShift    = uint16_t(cfg.defaultShiftPay);
      dg.handoffBeliefs = 1;
      dg.minActive      = 1;
      ss.dutyGroups.push_back(dg);
      openDutyByGuildCell[cellKey] = found;
      }
    auto& dg = ss.dutyGroups[found];
    const uint8_t idx = dg.memberCount++;
    dg.members[idx] = c.npc;
    bool hasPt = false;
    for(uint8_t p=0; p<dg.postCount; ++p)
      if(dg.workPoints[p]==c.postPt)
        hasPt = true;
    if(!hasPt && dg.postCount<4)
      dg.workPoints[dg.postCount++] = c.postPt;
    if(dg.memberCount>=8)
      openDutyByGuildCell.erase(cellKey);
    ss.dutyGroupOf[c.npc] = found;
    }

  // Share continuous coverage when there is relief. A lone worker cannot
  // cover 24 hours: use the configured shift and leave the vacancy visible.
  for(auto& dg:ss.dutyGroups) {
    uint8_t h = std::max<uint8_t>(1u,dg.shiftHours);
    while(h<24 && !(dg.memberCount==1 && w.offDutyState!=NoState) && (24u%h!=0 || (24u/h)>dg.memberCount))
      ++h;
    dg.shiftHours = h;
    const uint8_t phases = std::max<uint8_t>(1u,uint8_t(24u/h));
    for(uint8_t i=0; i<dg.memberCount; ++i)
      ss.dutyPhase[dg.members[i]] = uint8_t(i % phases);
    }

  // Seed mutual ShiftPartner relations (Pinned).
  for(const auto& dg:ss.dutyGroups) {
    for(uint8_t i=0; i<dg.memberCount; ++i)
      for(uint8_t j=uint8_t(i+1); j<dg.memberCount; ++j) {
        upsertRelation(sim,dg.members[i],residentIdOf(sim,dg.members[j]),180,+30,+42,0,RelPinned | RelShiftPartner);
        upsertRelation(sim,dg.members[j],residentIdOf(sim,dg.members[i]),180,+30,+42,0,RelPinned | RelShiftPartner);
        }
    }

  // Seed Household relations (same non-empty room) and nearby GuildPeer relations (no start amnesia).
  std::unordered_map<std::string,std::vector<uint32_t>> byRoom;
  for(uint32_t i=0; i<n; ++i) {
    if(!w.npcs.person[i] || !w.npcNeeds[i])
      continue;
    const uint32_t pt = w.npcs.startPoint[i];
    if(pt<w.points.room.size() && !w.points.room[pt].empty())
      byRoom[w.points.room[pt]].push_back(i);
    }
  for(const auto& [room,members]:byRoom) {
    if(members.size()>12)
      continue;
    for(size_t i=0; i<members.size(); ++i)
      for(size_t j=i+1; j<members.size(); ++j) {
        upsertRelation(sim,members[i],residentIdOf(sim,members[j]),200,+45,+52,0,RelPinned | RelHousehold);
        upsertRelation(sim,members[j],residentIdOf(sim,members[i]),200,+45,+52,0,RelPinned | RelHousehold);
        }
    }
  // O(N) spatial-hashed GuildPeer seeding (30 m cells, cap 16 per cell, up to 5 outgoing introductions — safe at 1M NPCs).
  std::unordered_map<uint64_t,std::vector<uint32_t>> byGuildCell;
  for(uint32_t i=0; i<n; ++i) {
    if(!w.npcs.person[i] || !w.npcNeeds[i])
      continue;
    const auto& pi = w.points.pos[w.npcs.startPoint[i]];
    const int64_t cx = int64_t(std::floor(double(pi[0])/3000.0)) & 0xFFFFF;
    const int64_t cz = int64_t(std::floor(double(pi[2])/3000.0)) & 0xFFFFF;
    const uint64_t key = (uint64_t(w.npcs.guild[i] & 0xFFFFFFu)<<40) | (uint64_t(cx)<<20) | uint64_t(cz);
    auto& cell = byGuildCell[key];
    if(cell.size()<16)
      cell.push_back(i);
    }
  for(const auto& [cellKey,peers]:byGuildCell) {
    (void)cellKey;
    for(size_t a=0; a<peers.size(); ++a) {
      const uint32_t i = peers[a];
      const auto& pi = w.points.pos[w.npcs.startPoint[i]];
      uint8_t seeded = 0;
      const auto knowledge = cfg.localKnowledge.find(w.npcs.id[i]);
      const int contacts = knowledge==cfg.localKnowledge.end() ? 4 : knowledge->second;
      for(size_t b=a+1; b<peers.size() && seeded<contacts; ++b) {
        const uint32_t j = peers[b];
        if(distCm3(pi,w.points.pos[w.npcs.startPoint[j]])<=3000.0) {
          upsertRelation(sim,i,residentIdOf(sim,j),110,+15,+12,0,RelGuildPeer);
          upsertRelation(sim,j,residentIdOf(sim,i),110,+15,+12,0,RelGuildPeer);
          ++seeded;
          }
        }
      }
    }

  if(cfg.supplyOrders && n>0)
    pushSocial(sim,sim.s.now+3600,0);
  // Schedule first daily maintenance on slot 0.
  ss.nextDailyAt = toSimTime(sim.s.now+DaySeconds);
  if(n>0)
    pushSocial(sim,ss.nextDailyAt,0);
  // Schedule first shift-boundary wakeup for every DutyGroup member (aligned to ShiftEpochSec).
  for(const auto& dg:ss.dutyGroups) {
    const Time span = Time(std::max<uint8_t>(1u,dg.shiftHours))*3600;
    const Time nextBoundary = nextShiftBoundary(sim.s.now,span);
    for(uint8_t i=0; i<dg.memberCount; ++i)
      pushSocial(sim,nextBoundary,dg.members[i]);
    }
  }

// sizeSocialGuest / rebuildSocialIndex / socialOnPlaceChange live in social_teacher.cpp.

void socialClearForSync(Sim& sim, uint32_t npc, bool dead) {
  if(!socialEnabled(sim))
    return;
  cancelSocialActivity(sim,npc);
  auto& ss = sim.s.social;
  if(dead) {
    ss.fieldProgress.erase(npc);
    leaveHome(sim,npc,true);
    cancelJobs(sim,npc);
    ss.fieldTargets.erase(npc);
    returnLots(sim,npc);
    if(sim.world->config.social.foodLifetime && npc>=sim.world->npcs.size()) {
      // A dead guest releases its slot. No dated inventory may pass to the next visitor.
      recordFlow(sim,npc,&SocialFlows::closedUnits,ss.foodStock[npc]+2*ss.foodCargo[npc]);
      recordFlow(sim,npc,&SocialFlows::foodSpoiled,ss.foodStock[npc]);
      recordFlow(sim,npc,&SocialFlows::cargoSpoiled,ss.foodCargo[npc]);
      for(int k=0;k<ss.foodStock[npc];++k)
        takeFood(sim,Store::Personal,npc);
      for(int k=0;k<ss.foodCargo[npc];++k)
        lostRaw(sim,npc,takeFood(sim,Store::Cargo,npc));
      ss.goodsStock[npc] -= ss.foodCargo[npc];
      ss.foodStock[npc] = ss.foodCargo[npc] = 0;
      }
    }
  if(dead && npc<ss.activeTask.size() && ss.activeTask[npc]!=NoTask)
    completeTask(sim,ss.activeTask[npc],false);
  if(!dead && npc<ss.dutyGroupOf.size() && ss.dutyGroupOf[npc]!=NoDutyGroup &&
     (sim.s.flags[npc] & (Dead | Absent))!=0) {
    const auto& dg = ss.dutyGroups[ss.dutyGroupOf[npc]];
    const Time span = Time(std::max<uint8_t>(1u,dg.shiftHours))*3600;
    ss.dutyLastTick[npc] = toSimTime(sim.s.now);
    pushSocial(sim,nextShiftBoundary(sim.s.now,span),npc);
    }
  }

// One-day horizon, two portions per day. Estimates influence ranking only.
HouseholdPlan householdPlan(const Sim& sim, uint32_t npc) {
  HouseholdPlan p;
  const auto& cfg = sim.world->config.social;
  const auto& ss = sim.s.social;
  if(!cfg.strictEconomy || !cfg.economicMemory || npc>=ss.gold.size())
    return p;
  p.enabled = true;
  p.foodDays = ss.foodStock[npc]/2.0;
  for(uint32_t j=0; j<ss.relCount[npc]; ++j) {
    const auto& r = ss.relPool[ss.relOffset[npc]+j];
    if(r.debt<0)
      p.due -= r.debt;
    }
  const auto* missed = economicBelief(sim,npc,BeliefKind::Nonpayment);
  const double confidence = missed ? 1.0-missed->strength/255.0 : 1.0;
  if(isOnDutyShift(sim,npc,sim.s.now)) {
    const auto& group = ss.dutyGroups[ss.dutyGroupOf[npc]];
    const Time span = Time(group.shiftHours)*3600;
    if(span>0) {
      const auto payday = nextShiftBoundary(sim.s.now,span);
      // Daily settlement runs before payroll when their timestamps coincide.
      const bool inTime = p.due ? payday<ss.nextDailyAt : payday<=sim.s.now+DaySeconds;
      if(inTime && double(payday-sim.s.now)<=std::max(0.5,p.foodDays)*DaySeconds)
        p.expected = confidence*group.payPerShift*std::min(1.0,double(ss.dutyWorkSec[npc])/double(span));
      }
    }
  p.cashDays = (ss.gold[npc]-p.due+p.expected)/std::max(1,cfg.baseFoodPrice);
  p.work = std::clamp(1.0-p.foodDays-p.cashDays,0.0,1.0)*confidence;
  p.vacancy = economicBelief(sim,npc,BeliefKind::Vacancy);
  p.demand = economicBelief(sim,npc,BeliefKind::Shortage);
  return p;
  }

double HouseholdPlan::adjust(const Option& o, bool workOption) const {
  if(!enabled)
    return 0;
  if(o.type==OptionType::Routine)
    return foodDays>=1 && cashDays>=1 && !due ? 0.18 : 0;
  if(o.type==OptionType::Social && o.socialAction==SocialAction::TradeBuyFood)
    return foodDays>=1 ? -0.3 : (cashDays>=1 || o.goldDelta==0 ? 0.45 : (foodDays>0 ? -0.45 : 0));
  if(o.type==OptionType::Social && o.socialAction==SocialAction::TradeSellGoods && o.payloadSlot<Reclaim) {
    const double signal = demand && demand->object==o.point && !o.payloadSlot
                          ? 0.6*demand->strength/255.0 : 0;
    return signal+(due && o.payloadSlot!=Consign ? 0.65 : 0);
    }
  if(workOption || (o.type==OptionType::Social && o.socialAction==SocialAction::TaskWork)) {
    const double opening = vacancy && vacancy->object==o.point ? vacancy->strength/255.0 : 0;
    return work*(0.5+0.4*opening);
    }
  return 0;
  }

int32_t bestSupplyBid(const Sim& sim, uint32_t npc, bool tools) {
  if(!sim.world->config.social.marketExchange)
    return 0;
  const auto& cfg = sim.world->config.social;
  if(cfg.strictEconomy && cfg.economicMemory) {
    const auto* quote = tools ? nullptr : economicBelief(sim,npc,BeliefKind::Price);
    return quote ? int32_t(std::lround(std::min<double>(quote->subject,cfg.baseFoodPrice)*quote->strength/255.0)) : 0;
    }
  const auto& ss = sim.s.social;
  int32_t bid = 0;
  for(const auto& entry:ss.merchantFood) {
    const auto shop = entry.first;
    if(!isHumanActive(sim,shop) || !acceptsLot(sim,shop,tools))
      continue;
    const auto price = lotPrice(sim,shop,tools);
    if(ss.gold[shop]>=price)
      bid = std::max(bid,price);
    }
  return bid;
  }

// Stand-only private hearth. Protect the head of the FIFO across travel and work.
static int64_t removedCargo(const SocialFlows& f) {
  return f.cargoSold+f.cargoSpoiled+f.peerSold+f.deposited+f.exportLots;
  }

static bool freeIngredient(const Sim& sim, uint32_t npc) {
  const auto& s = sim.s.social;
  return s.foodCargo[npc] && s.goodsStock[npc] && !s.hasRation(npc) && isHumanActive(sim,npc) &&
         !s.privateJobs.count(npc) && !s.hiredWorker.count(npc) && !s.merchantFood.count(npc) &&
         s.activeTask[npc]==NoTask && s.dutyGroupOf[npc]==NoDutyGroup &&
         !s.pendingTarget.count(npc) && s.pairOf[npc]==NoPair && !s.proposals.count(npc) &&
         !s.hasConsignmentOwner(npc);
  }

bool canCook(const Sim& sim, uint32_t npc, uint32_t point, Time travel) {
  const auto& w = *sim.world;
  if(point>=w.points.size() || point!=w.npcs.startPoint[npc] || sim.s.pointUse[point] ||
     travel<0 || travel>w.config.decisions.travelLimit || !freeIngredient(sim,npc))
    return false;
  return !w.config.social.foodLifetime || sim.s.now+travel+3600 <
         sim.s.social.foodDates.at({Store::Cargo,npc}).front().born+w.config.social.foodLifetime;
  }

void beginCooking(Sim& sim, uint32_t npc, Time travel) {
  auto& cook = sim.cooking[npc];
  cook.removed = removedCargo(sim.flows[npc]);
  if(sim.world->config.social.foodLifetime)
    cook.born = sim.s.social.foodDates.at({Store::Cargo,npc}).front().born;
  if(sim.traceMarket)
    marketEvent(sim,npc,"cook_start",NoNpc,travel);
  }

void finishCooking(Sim& sim, uint32_t npc, bool completed) {
  auto& s = sim.s.social;
  auto& f = sim.flows[npc];
  const auto& cook = sim.cooking[npc];
  const auto life = sim.world->config.social.foodLifetime;
  const auto home = sim.world->npcs.startPoint[npc];
  if(!completed || (sim.s.place[npc]!=home && !near(*sim.world,sim.s.place[npc],home)) || !freeIngredient(sim,npc) ||
     removedCargo(f)!=cook.removed || (life && (sim.s.now>=cook.born+life ||
     s.foodDates.at({Store::Cargo,npc}).front().born!=cook.born))) {
    if(sim.traceMarket)
      marketEvent(sim,npc,"cook_failed",NoNpc,0,completed ? "unavailable" : "interrupted");
    return;
    }
  moveFood(sim,Store::Cargo,npc,Store::Personal,npc,1,2);
  --s.foodCargo[npc];
  --s.goodsStock[npc];
  s.foodStock[npc] += 2;
  ++f.cooked;
  if(sim.traceMarket)
    marketEvent(sim,npc,"cook_done",NoNpc,2,s.pool(npc) ? "home" : "solo");
  }

void expireFood(Sim& sim) {
  auto& ss = sim.s.social;
  while(!ss.foodExpiry.empty()) {
    const auto [deadline,store,i] = *ss.foodExpiry.begin();
    if(deadline>sim.s.now)
      break;
    const auto unit = takeFood(sim,store,i);
    const auto owner = store==Store::Consigned ? ss.consignments.at(i).owner : i;
    const bool raw = store==Store::Cargo || store==Store::Consigned;
    recordFlow(sim,owner,&SocialFlows::agedUnits,raw ? 2 : 1);
    if(raw)
      lostRaw(sim,owner,unit);
    switch(store) {
      case Store::Personal:
        --ss.foodStock[i];
        recordFlow(sim,i,&SocialFlows::foodSpoiled);
        break;
      case Store::Cargo:
        if(auto it=ss.privateJobs.find(i); it!=ss.privateJobs.end() && it->second.harvested)
          lapseJob(sim,i,"spoiled");
        --ss.foodCargo[i];
        --ss.goodsStock[i];
        recordFlow(sim,i,&SocialFlows::cargoSpoiled);
        break;
      case Store::Shelf:
        --ss.merchantFood.at(i);
        recordFlow(sim,i,&SocialFlows::shopSpoiled);
        break;
      case Store::Reserve:
        --ss.supply.at(i).reserve;
        recordFlow(sim,i,&SocialFlows::reserveLost);
        break;
      case Store::Home:
        --ss.homes[i].food;
        recordFlow(sim,i,&SocialFlows::homeSpoiled);
        break;
      case Store::Consigned:
        ss.eraseConsignmentAtShop(i);
        recordFlow(sim,owner,&SocialFlows::lotSpoiled);
        break;
      }
    }
  }

void socialOnNeedFilled(Sim& sim, uint32_t npc, uint16_t state, Time durationSec) {
  if(!socialEnabled(sim) || durationSec<=0 || npc>=sim.s.social.gold.size())
    return;
  auto& ss = sim.s.social;
  const auto& w = *sim.world;
  const size_t workNeed = cachedNeedIndex(w,w.socialIdx.needWork,"work");
  const size_t foodNeed = cachedNeedIndex(w,w.socialIdx.needFood,"food");
  // Foraging consumes the gathered food in place and earns no wage.
  if(state!=NoState && state==w.forageState)
    return;
  // Legacy cooking consumes stock on exit. Strict rations are charged on arrival.
  if(!w.config.social.strictEconomy && foodNeed<needCount(w) && state!=NoState && fills(w,state,foodNeed) &&
     durationSec>=60 && (ss.dutyFlags[npc] & DutyPaidMeal)==0 && ss.foodStock[npc]>0) {
    --ss.foodStock[npc];
    recordFlow(sim,npc,&SocialFlows::foodEaten);
    }
  if(workNeed<needCount(w) && state!=NoState && fills(w,state,workNeed)) {
    // Accumulate only duty shift seconds not already accounted by dutyLastTick (prevents double-pay at boundaries).
    if(ss.dutyGroupOf[npc]!=NoDutyGroup && isOnDutyShift(sim,npc,std::max<Time>(0,sim.s.now-1))) {
      const Time segStart = std::max<Time>(sim.s.now-durationSec,Time(ss.dutyLastTick[npc]));
      if(sim.s.now>segStart)
        ss.dutyWorkSec[npc] += uint32_t(sim.s.now-segStart);
      ss.dutyLastTick[npc] = toSimTime(sim.s.now);
      }
    if(w.config.social.privateHiring) {
      if(isOnDutyShift(sim,npc,sim.s.now-1))
        return;
      if(auto it=ss.privateJobs.find(npc); it!=ss.privateJobs.end()) {
        auto& job = it->second;
        if(sim.fieldShift) {
          if(matchesAny(w.stateNames[state],w.config.social.foodStates)) {
            creditShift(sim,npc,sim.s.now-durationSec);
            if(job.worked==FieldHour)
              settleShift(sim,npc);
            }
          return;
          }
        if(job.harvested || sim.s.now>=job.deadline || isOnDutyShift(sim,npc,sim.s.now) ||
           !matchesAny(w.stateNames[state],w.config.social.foodStates) || ss.goodsStock[npc]>=16)
          return;
        const Time start = std::max({sim.s.now-durationSec,job.deadline-JobTerm,job.creditedUntil});
        if(start>=sim.s.now)
          return;
        const Time needed = harvestSeconds(sim,npc);
        traceJob(sim,npc,job.employer,"work",sim.s.now-start);
        const Time total = job.worked+productiveSeconds(sim,npc,start,sim.s.now-start);
        if(!total)
          return;
        if(total<needed) {
          job.worked = uint16_t(total);
          job.creditedUntil = sim.s.now;
          } else {
          job.worked = 0;
          job.creditedUntil = 0;
          job.harvested = 1;
          traceJob(sim,npc,job.employer,"harvest");
          ++ss.goodsStock[npc];
          addFood(sim,Store::Cargo,npc,{sim.s.now});
          ++ss.foodCargo[npc];
          recordFlow(sim,npc,&SocialFlows::goodsMade);
          recordFlow(sim,npc,&SocialFlows::harvested);
          }
        return;
        }
      }
    if(sim.skilledShift && sim.s.now<=Time(ss.workLastTick[npc]))
      return;
    if(sim.traceMarket && matchesAny(w.stateNames[state],w.config.social.foodStates))
      traceJob(sim,npc,NoNpc,"own_field",durationSec);
    // Produce goods/income on meaningful work blocks (>= 30 min).
    if(durationSec>=30*60) {
      const auto role = SocialRole(ss.socialRole[npc]);
      const auto& cfg = w.config.social;
      // Divert one field work block to the pantry instead of earning wages or a saleable lot.
      if(durationSec>=3600 && homeGrower(sim,npc) && matchesAny(w.stateNames[state],cfg.foodStates) &&
         !isOnDutyShift(sim,npc,sim.s.now-1)) {
        if(ss.pool(npc)) {
          const auto owner = std::min(npc,ss.homes[npc].partner);
          addFood(sim,Store::Home,owner,{sim.s.now},2);
          ss.homes[owner].food += 2;
          recordFlow(sim,npc,&SocialFlows::homeFoodOut,2);
          recordFlow(sim,npc,&SocialFlows::homeWork);
          } else {
          // A single resident owns the harvest directly, including its expiry date.
          addFood(sim,Store::Personal,npc,{sim.s.now},2);
          ss.foodStock[npc] += 2;
          recordFlow(sim,npc,&SocialFlows::soloWork);
          }
        recordFlow(sim,npc,&SocialFlows::foodMade,2);
        return;
        }
      if(sim.planDemand && ss.merchantFood.count(npc) && matchesAny(w.stateNames[state],cfg.foodStates)) {
        auto& plan = sim.demand[npc];
        auto& stock = ss.merchantFood.at(npc);
        const auto start = std::max({sim.s.now-durationSec,Time(ss.workLastTick[npc]),
                                     ss.nextDailyAt-DaySeconds});
        if(plan.own && stock<plan.target && acceptsLot(sim,npc,false,true) &&
           sim.s.now-start>=harvestSeconds(sim,npc)) {
          plan.own = false;
          plan.made = 2;
          ss.workLastTick[npc] = detail::toSimTime(sim.s.now);
          addFood(sim,Store::Shelf,npc,{sim.s.now},2);
          stock += 2;
          recordFlow(sim,npc,&SocialFlows::goodsMade);
          recordFlow(sim,npc,&SocialFlows::harvested);
          recordFlow(sim,npc,&SocialFlows::ownLots);
          updateShelf(sim,npc,true);
          return;
          }
        }
      // Poor residents can take production work without changing their permanent role.
      const bool harvest = cfg.strictEconomy && matchesAny(w.stateNames[state],cfg.foodStates);
      const bool labor = cfg.strictEconomy && role!=SocialRole::Merchant && role!=SocialRole::Innkeeper &&
                         (harvest || (ss.gold[npc]<cfg.baseMealPrice && matchesAny(w.stateNames[state],cfg.productionStates)));
      if(cfg.strictEconomy && (role==SocialRole::Producer || labor)) {
        // Only field work produces edible lots. Cooking transforms no raw inputs here.
        if(!harvest && !matchesAny(w.stateNames[state],cfg.productionStates))
          return;
        // A producer buffers one speculative lot. Extra output needs a funded bid.
        const auto bid = bestSupplyBid(sim,npc,!harvest);
        const int lots = harvest ? ss.foodCargo[npc] : ss.goodsStock[npc]-ss.foodCargo[npc];
        // An outside order justifies one extra lot, never faster harvesting.
        // Count only time after acceptance and stop backing production once
        // this order has used its one extra block, even if sold locally.
        const bool extra = harvest && !bid && lots<2 && sim.keepExportLot &&
                           sim.exportOrders.count(npc) && !sim.exportWorked.count(npc) &&
                           sim.s.now<=sim.exportDue && sim.s.now-durationSec>=sim.exportDue-DaySeconds;
        const int limit = bid ? 4 : extra ? 2 : 1;
        if(lots>=limit || ss.goodsStock[npc]>=16) {
          recordFlow(sim,npc,&SocialFlows::supplyFull);
          return;
          }
        const Time perLot = bid>3*cfg.baseFoodPrice/4 ? 1800 : 3600;
        Time productive = harvest ? productiveSeconds(sim,npc,sim.s.now-durationSec,durationSec) : durationSec;
        if(productive<perLot) {
          // Eligibility uses time present. Keep the work already credited at its original pace.
          const auto target = ss.fieldTargets.find(npc);
          const auto point = target==ss.fieldTargets.end() ? sim.s.place[npc] : target->second;
          if(!harvest || point==NoPoint || (sim.s.now-durationSec)/DaySeconds!=sim.s.now/DaySeconds) {
            recordFlow(sim,npc,&SocialFlows::supplySlow);
            return;
            }
          const auto day = toSimTime(sim.s.now/DaySeconds);
          auto& pending = ss.fieldProgress[npc];
          // A stronger bid speeds up this visit only. Store partial lots in ordinary field seconds.
          const Time prior = pending.day==day && pending.point==point ? pending.seconds : 0;
          const Time progress = prior+productive*(FieldHour/perLot);
          if(progress<FieldHour) {
            pending = {point,day,uint16_t(progress)};
            recordFlow(sim,npc,&SocialFlows::supplySlow);
            return;
            }
          productive = perLot;
          ss.fieldProgress.erase(npc);
          }
        const int room = std::min(limit-lots,16-int(ss.goodsStock[npc]));
        const auto made = uint8_t(std::min<Time>(room,productive/perLot));
        if(extra && lots+made>1) {
          sim.exportWorked.insert(npc);
          if(sim.traceMarket)
            marketEvent(sim,npc,"export_work",NoNpc,perLot).price = sim.exportOrders.at(npc);
          }
        ss.goodsStock[npc] += made;
        recordFlow(sim,npc,&SocialFlows::goodsMade,made);
        if(harvest) {
          addFood(sim,Store::Cargo,npc,{sim.s.now},made);
          ss.foodCargo[npc] += made;
          recordFlow(sim,npc,&SocialFlows::harvested,made);
          }
        } else if(role==SocialRole::Producer) {
        if(ss.goodsStock[npc]<16) {
          ++ss.goodsStock[npc];
          recordFlow(sim,npc,&SocialFlows::goodsMade);
          }
        const bool isFoodProd = (w.socialIdx.ready && state<w.socialIdx.stateIsFoodProd.size())
                                ? (w.socialIdx.stateIsFoodProd[state]!=0)
                                : matchesAny(w.stateNames[state],w.config.social.foodStates);
        if(isFoodProd && ss.foodStock[npc]<16) {
          ++ss.foodStock[npc];
          recordFlow(sim,npc,&SocialFlows::foodMade);
          }
        } else if((role==SocialRole::Citizen || role==SocialRole::Salaried) && ss.dutyGroupOf[npc]==NoDutyGroup) {
        const int32_t earn = std::max<int32_t>(4,int32_t(durationSec/600));
        if(!cfg.strictEconomy || ss.treasuryGold>=earn) {
          if(cfg.strictEconomy)
            ss.treasuryGold -= earn;
          ss.gold[npc] += earn;
          recordFlow(sim,npc,&SocialFlows::workPay,earn);
          recordFlow(sim,npc,&SocialFlows::workPaidCount);
          } else {
          observe(sim,npc,BeliefKind::Nonpayment,sim.s.place[npc],earn);
          recordFlow(sim,npc,&SocialFlows::workMiss,earn);
          recordFlow(sim,npc,&SocialFlows::workMissCount);
          }
        }
      }
    }
  }

void onSocialEvent(Sim& sim, uint32_t npc) {
  if(!socialEnabled(sim))
    return;
  auto& ss = sim.s.social;
  if(npc<ss.socialSeq.size())
    ss.socialSeq[npc] = 0;

  if(auto it=ss.privateJobs.find(npc); it!=ss.privateJobs.end() &&
     (sim.s.now>=it->second.deadline || isOnDutyShift(sim,npc,sim.s.now)))
    lapseJob(sim,npc,sim.s.now>=it->second.deadline ? "expired" : "shift");

  if(npc==0 && sim.world->config.social.supplyOrders && sim.s.now==sim.world->startTime()+3600)
    for(const auto& [shop,stock]:ss.merchantFood)
      if(shop<sim.world->npcs.size() && isHumanActive(sim,shop) && stock<2)
        reviewSupply(sim,shop,ss.nextDailyAt);

  // 1. Daily maintenance on slot 0.
  if(npc==0 && sim.s.now>=ss.nextDailyAt)
    runDailyMaintenance(sim);

  // 2. PairedSession deadline (active finish or approach/response timeout).
  if(npc<ss.pairOf.size() && ss.pairOf[npc]!=NoPair) {
    const uint32_t pid = ss.pairOf[npc];
    if(pid<ss.pairs.size()) {
      const auto& ps = ss.pairs[pid];
      if(ps.phase==PairedPhase::Active && sim.s.now>=ps.deadline) {
        finishPairedSession(sim,pid);
        } else if((ps.phase==PairedPhase::Approaching || ps.phase==PairedPhase::WaitingResponse) &&
                  sim.s.now>=ps.deadline) {
        uint32_t owned[MaxGroupChat];
        uint8_t  ownedN = 0;
        for(uint8_t i=0; i<ps.count; ++i) {
          const uint32_t p = ps.participants[i];
          if(p<ss.pairOf.size() && ss.pairOf[p]==pid)
            owned[ownedN++] = p;
          }
        releasePair(sim,pid);
        for(uint8_t i=0; i<ownedN; ++i) {
          const uint32_t p = owned[i];
          if(p<sim.s.mode.size() && sim.s.mode[p]==uint8_t(Mode::Chosen)) {
            const auto* act = chosenActivity(sim.s,p);
            if(!act || OptionType(act->type)==OptionType::Social)
              finishSocialSlot(sim,p);
            }
          }
        }
      }
    }

  // 3. Active task deadline expiry (skip absent travelers — reconciled on returnHome!).
  if(npc<ss.activeTask.size() && ss.activeTask[npc]!=NoTask && (sim.s.flags[npc] & Absent)==0) {
    const uint32_t tid = ss.activeTask[npc];
    if(tid<ss.tasks.size() && ss.tasks[tid].status==uint8_t(TaskStatus::Active) &&
       sim.s.now>=ss.tasks[tid].deadline)
      completeTask(sim,tid,false);
    }

  // 4. Duty shift transition: pay out / wake for ShiftHandoff & schedule next boundary (skip dead/absent).
  if(npc<ss.dutyGroupOf.size() && ss.dutyGroupOf[npc]!=NoDutyGroup && isHumanActive(sim,npc)) {
    const auto& dg = ss.dutyGroups[ss.dutyGroupOf[npc]];
    const Time span = Time(std::max<uint8_t>(1u,dg.shiftHours))*3600;
    if(isShiftBoundary(sim.s.now,span) && sim.s.now>ss.dutyLastTick[npc]) {
      // The authored post lasts all day. Start the effective routine at
      // relief, even if the underlying entry index has not changed.
      const auto& w = *sim.world;
      const auto e = sim.s.entry[npc];
      const size_t workNeed = cachedNeedIndex(w,w.socialIdx.needWork,"work");
      const bool post = e!=NoEntry && workNeed<needCount(w) && fills(w,w.routines.state[w.entryIndex(npc,e)],workNeed);
      auto refreshPost = [&]() {
        const auto st = entryState(sim,npc,e);
        emit(sim,EventKind::RoutineEntry,npc,0,st,entryPoint(sim,npc,e));
        if(sim.s.mode[npc]==uint8_t(Mode::Routine) && sim.s.stateEntry[npc]==e) {
          setState(sim,npc,st,ActivityReason::Entry,moving(sim.s,npc) ? NoPoint : sim.s.place[npc]);
          if(!moving(sim.s,npc))
            follow(sim,npc);
          }
        };
      const bool relieved = w.offDutyState!=NoState && post &&
                            isOnDutyShift(sim,npc,sim.s.now)!=isOnDutyShift(sim,npc,sim.s.now-1);
      if(relieved)
        refreshPost();
      if(workNeed<needCount(w) && sim.s.state[npc]!=NoState && sim.s.state[npc]!=w.forageState && !moving(sim.s,npc) &&
         fills(*sim.world,sim.s.state[npc],workNeed) &&
         isOnDutyShift(sim,npc,std::max<Time>(0,sim.s.now-1))) {
        const Time since = std::max<Time>(std::max<Time>(Time(sim.s.stateStart[npc]),Time(ss.dutyLastTick[npc])),
                                          Time(ss.workLastTick[npc]));
        if(sim.s.now>since)
          ss.dutyWorkSec[npc] += uint32_t(sim.s.now-since);
        // Chosen work can span relief without a state transition.
        if(w.config.social.privateHiring || w.config.social.households)
          ss.workLastTick[npc] = toSimTime(sim.s.now);
        }
      ss.dutyLastTick[npc] = toSimTime(sim.s.now);
      if(!isOnDutyShift(sim,npc,sim.s.now) || dg.shiftHours>=24) {
        if(ss.dutyWorkSec[npc]>=30*60) ss.dutyFlags[npc] = uint8_t(ss.dutyFlags[npc] | DutyHandoffDue);
        if(ss.dutyWorkSec[npc]>0) payDutyShift(sim,npc);
        const bool resigned = isOnDutyShift(sim,npc,sim.s.now-1) && leaveUnpaidShift(sim,npc);
        if(resigned && !relieved && e!=NoEntry && entryState(sim,npc,e)!=w.routines.state[w.entryIndex(npc,e)])
          refreshPost();
        askSocial(sim,npc,CauseFreeEntry);
        } else {
        ss.dutyFlags[npc] = uint8_t(ss.dutyFlags[npc] & ~DutyHandoffDue);
        askSocial(sim,npc,CauseFreeEntry);
        }
      if(ss.dutyGroupOf[npc]!=NoDutyGroup)
        pushSocial(sim,nextShiftBoundary(sim.s.now,span),npc);
      }
    }
  }

bool buildSocialProposalRow(Sim& sim, uint32_t npc, DecisionBatch& b) {
  if(!socialEnabled(sim))
    return false;
  auto& ss = sim.s.social;
  auto it = ss.proposals.find(npc);
  if(it==ss.proposals.end())
    return false;
  if(!isHumanActive(sim,npc) || !isHumanActive(sim,it->second.fromNpc) ||
     sim.s.now>it->second.expiresAt || it->second.pairId>=ss.pairs.size() ||
     ss.pairs[it->second.pairId].phase!=PairedPhase::WaitingResponse) {
    const uint32_t stalePair = it->second.pairId;
    ss.proposals.erase(it);
    if(stalePair<ss.pairs.size() && ss.pairs[stalePair].phase==PairedPhase::WaitingResponse)
      releasePair(sim,stalePair);
    return false;
    }
  const auto prop = it->second;
  if(prop.action==SocialAction::TaskDelegate && prop.taskId<ss.tasks.size() && ss.tasks[prop.taskId].reward>=2)
    observe(sim,npc,BeliefKind::Vacancy,prop.point,ss.tasks[prop.taskId].reward/2);
  const size_t K  = b.stride;
  const size_t at = b.menu.size();
  b.menu.resize(at+K);
  b.mask.resize(at+K,0);

  const auto& w = *sim.world;
  const bool anchored = socialAnchor(sim,npc);
  const size_t socIdx = cachedNeedIndex(w,w.socialIdx.needSocial,"social");
  const bool socCrit  = socIdx<needCount(w) && needLevel(sim,npc,socIdx)<=w.config.needs.critical[socIdx];
  const bool mayAccept = !anchored || prop.action==SocialAction::ShiftHandoff ||
                         (prop.action==SocialAction::Chat && socCrit);

  Option acc;
  acc.type         = OptionType::Social;
  acc.socialAction = SocialAction::RespondAccept;
  acc.targetNpc    = prop.fromNpc;
  acc.point        = prop.point;
  acc.payloadSlot  = prop.payloadSlot;
  acc.goldDelta    = prop.goldAmount;
  acc.foodDelta    = prop.foodAmount;
  b.menu[at+0] = acc;
  b.mask[at+0] = mayAccept ? 1 : 0;

  Option dec;
  dec.type         = OptionType::Social;
  dec.socialAction = SocialAction::RespondDecline;
  dec.targetNpc    = prop.fromNpc;
  dec.point        = prop.point;
  b.menu[at+1] = dec;
  b.mask[at+1] = 1;

  b.count.push_back(2);
  return true;
  }

static std::span<SellerObservation> traceSellers(Sim& sim, MarketObservation& menu, uint32_t origin,
                                                  Time ahead, double walkSpeed, std::span<const uint32_t> candidates) {
  const auto& w = *sim.world;
  const auto& ss = sim.s.social;
  const auto npc = menu.npc;
  if(!sim.buyerMenu)
    sim.sellerPaths = Paths(w);
  menu.mealMenu = ++sim.buyerMenu;
  SellerObservation row;
  row.menu = menu.mealMenu;
  row.elapsed = menu.elapsed;
  row.buyer = npc;
  row.origin = origin;
  row.ahead = ahead;
  row.gold = menu.gold;
  row.homeGold = menu.homeGold;
  row.food = menu.food;
  row.homeFood = menu.homeFood;
  row.foodNeed = menu.foodBefore;
  row.critical = menu.critical!=0;
  row.anchored = menu.anchored!=0;
  row.blockedAnchor = row.anchored && !row.critical;
  const auto first = sim.sellerObservations.size();
  for(uint32_t other=0; other<ss.gold.size(); ++other) {
    const auto role = SocialRole(ss.socialRole[other]);
    if(other==npc || (role!=SocialRole::Merchant && role!=SocialRole::Innkeeper))
      continue;
    auto& r = sim.sellerObservations.emplace_back(row);
    r.seller = other;
    r.candidate = std::binary_search(candidates.begin(),candidates.end(),other);
    r.point = predictedPoint(sim,other);
    r.inactive = !isHumanActive(sim,other);
    r.asleep = isAsleep(sim,other);
    r.moving = detail::moving(sim.s,other);
    r.buyerAff = relationAffinity(sim,npc,residentIdOf(sim,other));
    r.sellerAff = relationAffinity(sim,other,residentIdOf(sim,npc));
    r.hostile = r.sellerAff<=w.config.social.merchantRefuseAff;
    const auto place = sim.s.place[other];
    r.remote = place!=sim.s.place[npc] && (place>=w.points.size() || !detail::near(w,place,sim.s.place[npc]));
    if(r.point<w.points.size()) {
      r.distanceCm = sim.sellerPaths.length(origin,r.point);
      if(r.point==origin || detail::near(w,origin,r.point))
        r.travel = 0;
      else if(r.distanceCm>=0)
        r.travel = travelSeconds(r.distanceCm,walkSpeed,w.clockRate);
      }
    r.noRoute = r.travel<0;
    r.tooFar = !r.noRoute && ahead+r.travel>w.config.decisions.travelLimit;
    if(const auto it=ss.merchantFood.find(other); it!=ss.merchantFood.end())
      r.stock = it->second;
    r.price = mealPrice(sim,other);
    r.empty = r.stock<=0;
    r.poor = ss.mealFunds(npc)<r.price;
    const auto here = [&](uint32_t point) { return point==r.point; };
    if(const auto* report=selectReport(sim,npc,BeliefKind::Price,here))
      r.bid = report->subject;
    if(const auto* report=selectReport(sim,npc,BeliefKind::Shortage,here))
      r.shortage = report->subject;
    }
  if(first==sim.sellerObservations.size())
    sim.sellerObservations.push_back(row);
  return std::span<SellerObservation>(sim.sellerObservations).subspan(first);
  }

void appendSocialOptions(Sim& sim, uint32_t npc, DecisionBatch& b, size_t rowAt, size_t& count,
                         uint32_t origin, Time ahead, bool anchored, const RowNeedMemo* memo) {
  if(!socialEnabled(sim) || npc>=sim.s.social.gold.size() || !isHumanActive(sim,npc))
    return;
  auto& ss = sim.s.social;
  const auto& w = *sim.world;
  const auto& cfg = w.config.social;
  const size_t K = b.stride;
  // Reserve one legal option per critical need first, then per low need. A row
  // crowded with several beds or chairs must still leave room for a meal.
  const size_t maxObjWithRoutine = std::min<size_t>(11,K);
  if(count>maxObjWithRoutine) {
    size_t write = 1;
    uint64_t covered = 0;
    for(int zone=2; zone>=1; --zone) {
      uint64_t wanted = 0;
      for(size_t k=0; k<needCount(w) && k<64; ++k)
        if(getNeedZone(sim.s,needCount(w),npc,k)>=zone)
          wanted |= uint64_t(1)<<k;
      for(size_t j=write; j<count && (wanted & ~covered)!=0; ++j) {
        const auto st = b.menu[rowAt+j].state;
        if(!b.mask[rowAt+j] || st>=w.stateFillMask.size() || !(w.stateFillMask[st] & wanted & ~covered))
          continue;
        covered |= w.stateFillMask[st];
        std::swap(b.menu[rowAt+j],b.menu[rowAt+write]);
        std::swap(b.mask[rowAt+j],b.mask[rowAt+write]);
        ++write;
        }
      }
    for(size_t j=maxObjWithRoutine; j<count; ++j)
      b.mask[rowAt+j] = 0;
    count = maxObjWithRoutine;
    }

  const auto pushOpt = [&](const Option& o, bool allowed, size_t& bucketUsed, size_t bucketMax) {
    if(count>=K || bucketUsed>=bucketMax)
      return false;
    b.menu[rowAt+count] = o;
    b.mask[rowAt+count] = allowed ? 1 : 0;
    ++count;
    ++bucketUsed;
    return true;
    };

  const auto& idx = w.socialIdx;
  const size_t foodNeed   = cachedNeedIndex(w,idx.needFood,"food");
  const size_t socialNeed = cachedNeedIndex(w,idx.needSocial,"social");
  const size_t safetyNeed = cachedNeedIndex(w,idx.needSafety,"safety");
  const auto npcNeedLevel = [&](size_t k) -> double {
    if(k>=needCount(w))
      return 1.0;
    return (memo && memo->valid && k<8) ? memo->now[k] : needLevel(sim,npc,k);
    };
  const double curFood    = npcNeedLevel(foodNeed);
  const double curSocial  = npcNeedLevel(socialNeed);
  const bool   foodCrit   = foodNeed<needCount(w) && curFood<=w.config.needs.critical[foodNeed];
  const bool   socCrit    = socialNeed<needCount(w) && curSocial<=w.config.needs.critical[socialNeed];
  const bool   lowSafety  = ss.safety[npc]<6500 || (safetyNeed<needCount(w) && npcNeedLevel(safetyNeed)<=0.4);

  // Gather bounded candidate NPCs in O(1): own RelationSlots + local spatial point & 1-hop graph neighbors (<= 48).
  thread_local std::vector<uint32_t> candNpcs;
  thread_local std::vector<uint32_t> candStamp;
  thread_local uint32_t candGen = 0;
  candNpcs.clear();
  const size_t nSlots = ss.gold.size();
  if(candStamp.size()<nSlots)
    candStamp.resize(nSlots,0u);
  if(++candGen==0) {
    std::fill(candStamp.begin(),candStamp.end(),0u);
    candGen = 1;
    }
  const auto addCand = [&](uint32_t other) {
    if(other==npc || other>=nSlots || !isHumanActive(sim,other))
      return;
    if(candStamp[other]==candGen)
      return;
    candStamp[other] = candGen;
    candNpcs.push_back(other);
    };
  // 1. Own relations first (always find friends/household/partners even in a crowd!).
  const uint32_t rOff = ss.relOffset[npc];
  for(uint8_t i=0; i<ss.relCount[npc]; ++i) {
    const uint32_t oid = slotOfResidentId(sim,ss.relPool[rOff+i].otherId);
    if(oid<ss.gold.size())
      addCand(oid);
    }
  // 2. Bounded spatial scan at current graph point and 1-hop neighbors (cap 48).
  const uint32_t originG = w.points.graph[origin];
  auto scanG = [&](uint32_t g) {
    ss.forEachAtPoint(g,[&](uint32_t p) {
      if(candNpcs.size()>=48)
        return false;
      addCand(p);
      return true;
      });
    };
  scanG(originG);
  for(uint32_t e=w.edgeBegin[originG]; e<w.edgeBegin[originG+1] && candNpcs.size()<48; ++e)
    scanG(w.edgeTo[e]);
  // 3. A bounded search for shops and company. Only sparse areas need a
  // larger radius to reach the next inhabited cluster.
  size_t merchFound = 0;
  for(uint32_t c:candNpcs) {
    const auto role = SocialRole(ss.socialRole[c]);
    if(role==SocialRole::Merchant || role==SocialRole::Innkeeper) ++merchFound;
    }
  const bool seeksCompany = socialNeed<needCount(w) && (curSocial<w.config.needs.low[socialNeed] ||
                            (!anchored && candNpcs.size()<4 && curSocial<0.75));
  if((merchFound<4 || seeksCompany) && originG<ss.atPointHead.size()) {
    thread_local std::vector<uint32_t> bfsStamp;
    thread_local uint32_t bfsGen = 0;
    if(bfsStamp.size()<w.points.size())
      bfsStamp.resize(w.points.size(),0u);
    if(++bfsGen==0) {
      std::fill(bfsStamp.begin(),bfsStamp.end(),0u);
      bfsGen = 1;
      }
    uint32_t q[512]; size_t qh = 0, qt = 0, visited = 0;
    bfsStamp[originG] = bfsGen;
    q[qt++] = originG;
    // A crowded point can still leave a critical need unmet when everyone
    // nearby is busy or asleep. Search the wider area in that case too.
    const size_t budget = seeksCompany ? (socCrit || candNpcs.size()<3 ? 512u : 48u) : 24u;
    while(qh<qt && (merchFound<4 || seeksCompany) && visited<budget) {
      const uint32_t g = q[qh++];
      for(uint32_t e=w.edgeBegin[g]; e<w.edgeBegin[g+1] && qt<budget && (merchFound<4 || seeksCompany) && visited<budget; ++e) {
        const uint32_t nb = w.edgeTo[e];
        if(bfsStamp[nb]!=bfsGen) {
          bfsStamp[nb] = bfsGen;
          q[qt++] = nb;
          ss.forEachAtPoint(nb,[&](uint32_t p) {
            if(++visited>budget || (merchFound>=4 && !seeksCompany))
              return false;
            const auto role = SocialRole(ss.socialRole[p]);
            if(role==SocialRole::Merchant || role==SocialRole::Innkeeper) {
              const size_t before = candNpcs.size();
              addCand(p);
              if(candNpcs.size()>before) ++merchFound;
              } else if(seeksCompany && candNpcs.size()<48) {
              addCand(p);
              }
            return true;
            });
          }
        }
      }
    }
  std::sort(candNpcs.begin(),candNpcs.end());
  if(cfg.strictEconomy && cfg.economicMemory && merchFound)
    for(uint32_t other:candNpcs)
      observeShop(sim,npc,other);

  const uint32_t originComp    = origin<w.points.component.size() ? w.points.component[origin] : 0u;
  const int64_t  originGraphCm = origin<w.points.graphCm.size() ? int64_t(w.points.graphCm[origin]) : 0;
  const Nearby::Index* originIdx = (w.config.decisions.loaded && w.clockRate>0 && originG<w.points.size())
                                   ? &sim.nearbyIndexAt(originG) : nullptr;
  const double walkSpeed = npcWalkSpeed(sim,npc);
  struct WalkMemoSlot { uint32_t pt = NoPoint; Time tr = 0; };
  WalkMemoSlot walkMemo[128];
  const auto walkTime = [&](uint32_t pt) -> Time {
    if(pt==origin || pt==NoPoint)
      return 0;
    if(pt>=w.points.size())
      return -1;
    if(detail::near(w,origin,pt))
      return 0;
    const uint32_t h = uint32_t((uint64_t(pt)*0x9e3779b97f4a7c15ull)>>32) & 127u;
    uint32_t emptySlot = 128u;
    for(uint32_t p=0; p<8u; ++p) {
      const uint32_t s = (h+p) & 127u;
      if(walkMemo[s].pt==pt)
        return walkMemo[s].tr;
      if(walkMemo[s].pt==NoPoint) {
        emptySlot = s;
        break;
        }
      }
    Time tr = -1;
    if(pt>=w.points.component.size() || w.points.component[pt]==originComp) {
      int64_t cm = -1;
      if(originIdx!=nullptr) {
        const int32_t c = originIdx->findPointCm(pt);
        if(c>=0)
          cm = originGraphCm+int64_t(c);
        }
      if(cm<0)
        cm = sim.pathLength(origin,pt);
      tr = cm<0 ? Time(-1) : travelSeconds(cm,walkSpeed,w.clockRate);
      }
    const uint32_t dst = emptySlot<128u ? emptySlot : h;
    walkMemo[dst] = {pt,tr};
    return tr;
    };

  const uint16_t talkState = cachedSocialState(w,idx.talkState,cfg.talkState,sim.s.state[npc]);
  const uint16_t eatState  = cachedSocialState(w,idx.mealState,cfg.mealState,talkState);

  // --- Bucket 1: Social with NPCs (quota 8) ---
  size_t socialUsed = 0;
  const auto beliefs = beliefsOf(sim,npc);
  int bestBeliefIdx = -1;
  uint8_t bestBeliefStr = 0;
  for(size_t bi=0; bi<beliefs.size(); ++bi) {
    if(canTell(sim,beliefs[bi]) && beliefs[bi].strength>bestBeliefStr) {
      bestBeliefStr = beliefs[bi].strength;
      bestBeliefIdx = int(bi);
      }
    }

  // A local resident only rules out a longer visit if the same chat would
  // actually be offered below. A sleeping neighbour or full group cannot help.
  const auto chatAction = [&](uint32_t other, Time travel) {
    if((anchored && !socCrit) || isAsleep(sim,other) || onCooldown(sim,npc,other))
      return SocialAction::None;
    const auto pair = ss.pairOf[other];
    if(pair!=NoPair) {
      if(pair<ss.pairs.size()) {
        const auto& ps = ss.pairs[pair];
        if((ps.action==SocialAction::Chat || ps.action==SocialAction::JoinChat) &&
           ps.phase==PairedPhase::Active && ps.count<MaxGroupChat && sim.s.now+travel<ps.deadline)
          return SocialAction::JoinChat;
        }
      return SocialAction::None;
      }
    if(!canRespondSocial(sim,other) || relationAffinity(sim,npc,residentIdOf(sim,other))<=-40)
      return SocialAction::None;
    // Visitors have a goal state, not a local shift schedule. Preserve their
    // short-range proposals and let the recipient decide on arrival.
    const bool canChat = (other>=w.npcs.size() && travel<=15*60) || !socialAnchor(sim,other) ||
                         (ss.dutyGroupOf[other]!=NoDutyGroup && !isOnDutyShift(sim,other,sim.s.now+travel)) ||
                         (socialNeed<needCount(w) && getNeedZone(sim.s,needCount(w),other,socialNeed)==2);
    return canChat ? SocialAction::Chat : SocialAction::None;
    };
  Time chatRange = std::min<Time>(cfg.chatRangeSec,15*60);
  if(seeksCompany) {
    chatRange = cfg.chatRangeSec;
    for(uint32_t other:candNpcs) {
      const auto tr = walkTime(predictedPoint(sim,other));
      if(tr>=0 && tr+ahead<=w.config.decisions.travelLimit && chatAction(other,tr+ahead)!=SocialAction::None) {
        chatRange = std::min<Time>(chatRange,w.config.decisions.travelLimit);
        break;
        }
      }
    }
  for(uint32_t other:candNpcs) {
    if(socialUsed>=8)
      break;
    if(isAsleep(sim,other))
      continue;
    const uint32_t targetPt = predictedPoint(sim,other);
    const Time tr = walkTime(targetPt);
    if(tr<0)
      continue;
    const Time totalTr = ahead+tr;
    const uint32_t otherRes = residentIdOf(sim,other);
    const auto* rel = findRelation(sim,npc,otherRes);
    const int8_t aff = relationAffinity(sim,npc,otherRes);
    const bool respOk = canRespondSocial(sim,other);
    const auto chat = totalTr<=chatRange ? chatAction(other,totalTr) : SocialAction::None;
    if(chat!=SocialAction::None) {
      Option o;
      o.type         = OptionType::Social;
      o.socialAction = chat;
      o.targetNpc    = other;
      o.point        = chat==SocialAction::JoinChat ? ss.pairs[ss.pairOf[other]].point : targetPt;
      o.state        = talkState;
      o.travel       = totalTr;
      pushOpt(o,true,socialUsed,8);
      if(chat==SocialAction::JoinChat)
        continue;
      }

    // Gossip if we hold a fresh belief that target does not know yet.
    if(bestBeliefIdx>=0 && !anchored && totalTr<=cfg.gossipRangeSec && !onCooldown(sim,npc,other) &&
       (economicKind(BeliefKind(beliefs[size_t(bestBeliefIdx)].kind)) ||
        beliefs[size_t(bestBeliefIdx)].subject!=residentIdOf(sim,other))) {
      const auto& bSrc = beliefs[size_t(bestBeliefIdx)];
      bool alreadyKnows = false;
      for(const auto& ob:beliefsOf(sim,other))
        if(ob.kind==bSrc.kind && ob.object==bSrc.object &&
           (economicKind(BeliefKind(bSrc.kind)) ? ob.timeMin>=bSrc.timeMin :
            (ob.subject==bSrc.subject && ob.strength>=bSrc.strength)))
          alreadyKnows = true;
      if(!alreadyKnows) {
        Option o;
        o.type         = OptionType::Social;
        o.socialAction = SocialAction::Gossip;
        o.targetNpc    = other;
        o.point        = targetPt;
        o.state        = talkState;
        o.travel       = totalTr;
        o.payloadSlot  = uint8_t(bestBeliefIdx);
        pushOpt(o,true,socialUsed,8);
        }
      }

    // HelpShareFood if friend/household is hungry and we have spare food.
    if(respOk && !anchored && ss.pairOf[other]==NoPair && ss.foodStock[npc]>=2 && aff>=10 &&
       foodNeed<needCount(w) && needLevel(sim,other,foodNeed)<=0.45 &&
       totalTr<=cfg.gossipRangeSec && !onCooldown(sim,npc,other)) {
      Option o;
      o.type         = OptionType::Social;
      o.socialAction = SocialAction::HelpShareFood;
      o.targetNpc    = other;
      o.point        = targetPt;
      o.state        = talkState;
      o.travel       = totalTr;
      o.foodDelta    = -1;
      pushOpt(o,true,socialUsed,8);
      }

    // HelpGiveCoin if friend is broke and we have spare gold.
    if(respOk && !anchored && ss.pairOf[other]==NoPair && ss.gold[npc]>=25 && ss.gold[other]<cfg.baseMealPrice &&
       aff>=15 && totalTr<=cfg.gossipRangeSec && !onCooldown(sim,npc,other) &&
       (!cfg.strictEconomy || canLend(sim,npc,other))) {
      Option o;
      o.type         = OptionType::Social;
      o.socialAction = SocialAction::HelpGiveCoin;
      o.targetNpc    = other;
      o.point        = targetPt;
      o.state        = talkState;
      o.travel       = totalTr;
      o.goldDelta    = -10;
      pushOpt(o,true,socialUsed,8);
      }

    // ConflictAmends if we owe other money (debt < 0) and have gold.
    if(respOk && !anchored && ss.pairOf[other]==NoPair && rel && rel->debt<0 && !(rel->roleBits & RelMealLoan) && ss.gold[npc]>0 &&
       totalTr<=cfg.gossipRangeSec && !onCooldown(sim,npc,other)) {
      const int16_t pay = int16_t(std::min<int32_t>(ss.gold[npc],-int32_t(rel->debt)));
      Option o;
      o.type         = OptionType::Social;
      o.socialAction = SocialAction::ConflictAmends;
      o.targetNpc    = other;
      o.point        = targetPt;
      o.state        = talkState;
      o.travel       = totalTr;
      o.goldDelta    = int16_t(-pay);
      pushOpt(o,true,socialUsed,8);
      }

    // ConflictArgue / ConflictAccuse if strong animosity or overdue debt owed to us.
    if(!anchored && totalTr<=cfg.chatRangeSec && !onCooldown(sim,npc,other) &&
       (aff<=-45 || (rel && rel->debt>=10))) {
      Option o;
      o.type         = OptionType::Social;
      o.socialAction = (aff<=-40) ? SocialAction::ConflictAccuse : SocialAction::ConflictArgue;
      o.targetNpc    = other;
      o.point        = targetPt;
      o.state        = talkState;
      o.travel       = totalTr;
      pushOpt(o,true,socialUsed,8);
      }
    }

  if(sim.traceMarket) {
    const auto it = ss.privateJobs.find(npc);
    if(it!=ss.privateJobs.end() && !it->second.harvested) {
      Time best = -1;
      for(size_t j=0; j<count; ++j) {
        const auto& option = b.menu[rowAt+j];
        if(b.mask[rowAt+j] && option.type!=OptionType::Social &&
           option.state<w.socialIdx.stateIsFoodProd.size() && w.socialIdx.stateIsFoodProd[option.state] &&
           (best<0 || option.travel<best))
          best = option.travel;
        }
      const Time need = (sim.fieldShift ? FieldHour : harvestSeconds(sim,npc))-it->second.worked;
      traceJob(sim,npc,it->second.employer,workingField(sim,npc) ? "in_field" : best<0 ? "no_field" :
               sim.s.now+best+need>=it->second.deadline ? "late" : "field",best);
      }
    }

  // --- Bucket 2: Economy (quota 4) ---
  // Later counter and cooking events can reallocate the trace before singles are added.
  const auto menuIndex = sim.marketObservations.size();
  auto* market = sim.traceMarket ? &marketEvent(sim,npc,"menu") : nullptr;
  if(market) {
    market->critical = foodCrit;
    market->anchored = anchored;
    if(foodCrit && !market->food && !market->homeFood)
      traceStoreAccess(sim,*market);
    }
  std::span<SellerObservation> sellers;
  if(market && npc==sim.traceBuyer) {
    market->foodBefore = curFood;
    sellers = traceSellers(sim,*market,origin,ahead,walkSpeed,candNpcs);
    }
  const auto sellerRole = SocialRole(ss.socialRole[npc]);
  const bool selling = cfg.marketExchange && !anchored && !ss.privateJobs.count(npc) && ss.goodsStock[npc]>0 &&
                       (!cfg.strictEconomy || (sellerRole!=SocialRole::Merchant && sellerRole!=SocialRole::Innkeeper));
  if(selling) {
    recordFlow(sim,npc,&SocialFlows::saleRows);
    if(merchFound==0)
      recordFlow(sim,npc,&SocialFlows::noShopRows);
    }
  // Prefer perishables. A shop with full shelves may still take a tool.
  const auto quote = [&](uint32_t shop, Time travel) -> int {
    if(!cfg.strictEconomy)
      return 0;
    bool space = false;
    for(bool tools:{false,true}) {
      if((tools ? ss.goodsStock[npc]==ss.foodCargo[npc] : !ss.foodCargo[npc]) || !acceptsLot(sim,shop,tools))
        continue;
      space = true;
      if(ss.gold[shop]>=lotPrice(sim,shop,tools)+(travel>0 ? 1 : 0))
        return tools ? ToolLot : 0;
      if(!tools && canConsign(sim,npc,shop))
        return Consign;
      }
    recordFlow(sim,npc,space ? &SocialFlows::maskBrokeShop : &SocialFlows::maskFullShop);
    if(market)
      ++(space ? market->broke : market->full);
    return -1;
    };
  bool offered = false;
  size_t econUsed = 0;
  if(cfg.privateHiring && !anchored && npc<ss.careers.size()) {
    const auto job = ss.privateJobs.find(npc);
    const bool delivery = job!=ss.privateJobs.end();
    const auto candidates = delivery ? std::span<const uint32_t>(&job->second.employer,1) :
                                       std::span<const uint32_t>(candNpcs);
    const auto firstOffer = count;
    for(const auto shop:candidates) {
      if(!ss.merchantFood.count(shop) || onCooldown(sim,npc,shop))
        continue;
      if(delivery && (!job->second.harvested || moving(sim.s,shop) || isAsleep(sim,shop)))
        continue;
      const int wage = delivery ? job->second.wage : jobWage(sim,npc,shop,true);
      if(wage<0)
        continue;
      Option o;
      o.type = OptionType::Social;
      o.socialAction = SocialAction::TradeSellGoods;
      o.targetNpc = shop;
      o.point = predictedPoint(sim,shop);
      o.state = talkState;
      o.travel = walkTime(o.point);
      if(o.travel<0 || ahead+o.travel>w.config.decisions.travelLimit) {
        if(cfg.supplyOrders)
          recordFlow(sim,shop,&SocialFlows::orderNoRoute);
        continue;
        }
      if(sim.localOffers!=LocalOffers::First && !delivery) {
        const auto arrival = sim.s.now+ahead+o.travel;
        if(arrival+JobTerm>ss.supply.at(shop).deadline || conflictsWithShift(sim,npc,arrival))
          continue;
        }
      o.payloadSlot = delivery ? uint8_t(DeliverJob) : uint8_t(HireBase+wage);
      o.goldDelta = int16_t(wage);
      o.foodDelta = wage==0;
      if(sim.shiftRations) {
        o.foodDelta = sim.shiftRations;
        o.goldDelta = int16_t(wage-sim.shiftRations*cfg.baseMealPrice);
        }
      if(pushOpt(o,true,econUsed,4)) {
        traceJob(sim,npc,shop,delivery ? "delivery_offer" : "offer",o.travel,wage);
        if(!delivery && ss.foodCargo[npc])
          traceJob(sim,npc,shop,"offer_cargo",o.travel,wage);
        if(!delivery)
          recordFlow(sim,npc,&SocialFlows::jobOffers);
        }
      if(sim.localOffers==LocalOffers::First || sim.localOffers==LocalOffers::Single || delivery || econUsed==4 || count==K)
        break;
      }
    // Additional quotes share the job allowance so peer trade keeps its budget.
    if(count>firstOffer+1)
      econUsed = 1;
    if(sim.localOffers==LocalOffers::Counter && !delivery && count>firstOffer+1) {
      for(size_t j=firstOffer;j<count;++j) {
        auto& o = b.menu[rowAt+j];
        const auto shop = o.targetNpc;
        const auto it = sim.renewals.find(shop);
        if(it==sim.renewals.end() || it->second.worker!=npc || ss.gold[shop]<1 || o.payloadSlot>=HireMax)
          continue;
        it->second.quoted = true;
        ++o.payloadSlot;
        ++o.goldDelta;
        traceJob(sim,npc,shop,"counter_offer",o.travel,o.goldDelta);
        }
      }
    }
  const auto offer = [&](uint32_t shop, uint32_t point, Time travel, int lot, int32_t estimate=0) {
    Option o;
    o.type         = OptionType::Social;
    o.socialAction = SocialAction::TradeSellGoods;
    o.targetNpc    = shop;
    o.point        = point;
    o.state        = talkState;
    o.travel       = travel;
    o.payloadSlot  = uint8_t(lot);
    o.goldDelta    = lot>=Consign ? 0 : int16_t((estimate ? estimate : lotPrice(sim,shop,lot==ToolLot))+(cfg.strictEconomy && travel>0 ? 1 : 0));
    if(pushOpt(o,true,econUsed,4) && lot!=Reclaim) {
      offered = true;
      recordFlow(sim,npc,&SocialFlows::saleOffers);
      if(market)
        ++market->saleOffers;
      }
    };
  const bool wantsStock = cfg.marketExchange && !anchored && ss.foodStock[npc]<4;
  if(wantsStock)
    recordFlow(sim,npc,&SocialFlows::demandRows);
  const auto purchase = [&](uint32_t seller, uint32_t point, Time travel, uint8_t terms, int32_t price, int8_t portions=2) {
    Option o;
    o.type         = OptionType::Social;
    o.socialAction = SocialAction::TradeBuyFood;
    o.targetNpc    = seller;
    o.point        = point;
    o.state        = talkState;
    o.travel       = travel;
    o.payloadSlot  = terms;
    o.goldDelta    = int16_t(-price);
    o.foodDelta    = portions;
    return pushOpt(o,true,econUsed,4);
    };
  if(cfg.strictEconomy && cfg.directTrade && wantsStock) {
    for(uint32_t other:candNpcs) {
      if(econUsed>=2)
        break;
      if(!ss.foodCargo[other] || ss.merchantFood.count(other) || other==npc)
        continue;
      const auto point = predictedPoint(sim,other);
      const auto tr = walkTime(point);
      if(tr<0 || ahead+tr>w.config.decisions.travelLimit)
        continue;
      const auto terms = peerQuote(sim,npc,other);
      if(!terms)
        recordFlow(sim,npc,&SocialFlows::peerRefused);
      else if(purchase(other,point,ahead+tr,terms,peerPrice(cfg,terms))) {
        recordFlow(sim,npc,&SocialFlows::peerOffers);
        if(terms==PeerCounter)
          recordFlow(sim,npc,&SocialFlows::counterOffers);
        }
      }
    }
  struct Takeaway { uint32_t seller, point; Time travel; int32_t price; };
  std::array<Takeaway,4> singles;
  size_t pendingSingles = 0;
  const auto retail = [&](uint32_t other,uint32_t targetPt,Time tr,int32_t mStock,SellerObservation* traced) {
    // Buy meal (allowed even during anchor if food critical).
    const int32_t mp = mealPrice(sim,other);
    if(market && mStock>0) {
      ++market->stocked;
      market->maxStock = std::max(market->maxStock,mStock);
      if(!market->price || mp<market->price) {
        market->price = mp;
        market->travel = ahead+tr;
        market->target = other;
        market->amount = mStock;
        }
      }
    const int32_t cost = mp-mealAid(sim,npc,other,mp);
    if((!anchored || foodCrit) && ss.mealFunds(npc)<cost)
      recordFlow(sim,npc,&SocialFlows::maskPoor);
    else if((!anchored || foodCrit) && mStock<=0)
      recordFlow(sim,npc,&SocialFlows::maskStock);
    else if(!anchored || foodCrit) {
      Option o;
      o.type         = OptionType::Social;
      o.socialAction = SocialAction::TradeBuyMeal;
      o.targetNpc    = other;
      o.point        = targetPt;
      o.state        = eatState;
      o.travel       = ahead+tr;
      o.goldDelta    = int16_t(-cost);
      if(pushOpt(o,true,econUsed,4) && market) {
        ++market->mealOffers;
        if(traced)
          traced->offered = true;
        }
      }
    // Buy food stock (free hours).
    const int32_t fp = foodPrice(sim,other);
    if(wantsStock && ss.gold[npc]<fp)
      recordFlow(sim,npc,&SocialFlows::maskPoor);
    else if(wantsStock && mStock<bulkThreshold(cfg))
      recordFlow(sim,npc,mStock<2 ? &SocialFlows::maskStock : &SocialFlows::maskReserve);
    else if(wantsStock) {
      purchase(other,targetPt,ahead+tr,0,fp);
      return;
      }
    // A personal purchase at the unsubsidized meal price only when the
    // pair from this same shelf was unaffordable or would touch the reserve.
    if(sim.singlePortion && cfg.strictEconomy && wantsStock && ss.gold[npc]>=mp &&
       mStock>=bulkThreshold(cfg)-1 && pendingSingles<singles.size())
      singles[pendingSingles++] = {other,targetPt,ahead+tr,mp};
    };
  for(uint32_t other:candNpcs) {
    if(!cfg.marketExchange || econUsed>=4)
      break;
    const auto role = SocialRole(ss.socialRole[other]);
    if(role!=SocialRole::Merchant && role!=SocialRole::Innkeeper)
      continue;
    if(market)
      ++market->shops;
    SellerObservation* traced = nullptr;
    for(auto& seller:sellers)
      if(seller.seller==other) {
        traced = &seller;
        traced->inspected = true;
        traced->quota = count>=K;
        break;
        }
    if(cfg.strictEconomy && cfg.economicMemory && !merchantAvailable(sim,npc,other,other!=sim.counter.shop)) {
      if(market) {
        if(!isHumanActive(sim,other) || isAsleep(sim,other) || moving(sim.s,other))
          ++market->closed;
        else if(!civicSeller(sim,other) && relationAffinity(sim,other,residentIdOf(sim,npc))<=cfg.merchantRefuseAff)
          ++market->hostile;
        else
          ++market->remote;
        }
      continue;
      }
    if(isAsleep(sim,other) || moving(sim.s,other)) {
      if(market)
        ++market->closed;
      recordFlow(sim,npc,&SocialFlows::maskClosed);
      continue;
      }
    // A public retail mandate does not extend to suppliers or private consignments.
    const bool refused = relationAffinity(sim,other,residentIdOf(sim,npc))<=cfg.merchantRefuseAff;
    if(refused && !civicSeller(sim,other)) {
      if(market)
        ++market->hostile;
      recordFlow(sim,npc,&SocialFlows::maskHostile);
      continue;
      }
    const uint32_t targetPt = predictedPoint(sim,other);
    const Time tr = walkTime(targetPt);
    if(tr<0 || ahead+tr>w.config.decisions.travelLimit) {
      if(market)
        ++(tr<0 ? market->noRoute : market->tooFar);
      recordFlow(sim,npc,&SocialFlows::maskTravel);
      if(selling)
        recordFlow(sim,npc,tr<0 ? &SocialFlows::routeMissing : &SocialFlows::routeFar);
      continue;
      }
    const auto mfIt = ss.merchantFood.find(other);
    const int32_t mStock = mfIt!=ss.merchantFood.end() ? mfIt->second : 0;

    const auto lotIt = ss.consignments.find(other);
    if(!refused && lotIt!=ss.consignments.end() && localPartners(sim,npc,other)) {
      if(lotIt->second.owner==npc) {
        if(!anchored && hasCargoSpace(ss,npc))
          offer(other,targetPt,ahead+tr,Reclaim);
        }
      else if(wantsStock && ss.gold[npc]>=lotIt->second.price)
        purchase(other,targetPt,ahead+tr,BuyConsigned,lotIt->second.price);
      }

    // Consignment may have used the last slot before the meal.
    if(traced)
      traced->quota = econUsed>=4 || count>=K;
    if(other!=sim.counter.shop)
      retail(other,targetPt,tr,mStock,traced);
    // Sell goods stock (producers converting goods -> gold!).
    if(selling && !refused) {
      const int lot = quote(other,ahead+tr);
      if(lot>=0)
        offer(other,targetPt,ahead+tr,lot);
      }
    }

  // The town posts one location and timetable. Only nearby buyers see the live quote.
  const auto& c = sim.counter;
  const bool counterFull = econUsed>=4 || count>=K;
  const auto beforeCounter = count;
  if(c.shop!=NoNpc && npc!=c.shop && merchantAvailable(sim,npc,c.shop,true)) {
    // A staffed counter advertises its fixed location, even during relief service.
    if(sim.earlyMeal && npc<sim.mealTrips.size() && sim.mealTrips[npc].age<0) {
      auto& seen = sim.mealTrips[npc];
      if(ss.merchantFood.at(c.shop)>0)
        seen = {c.shop,c.point,mealPrice(sim,c.shop),sim.s.now};
      else if(seen.seller==c.shop)
        seen = {};
      }
    const auto tr = walkTime(c.point);
    if(tr>=0 && ahead+tr<=w.config.decisions.travelLimit && !counterFull)
      retail(c.shop,c.point,tr,ss.merchantFood.at(c.shop),nullptr);
    }

  const bool counterMeal = count>beforeCounter && b.menu[rowAt+beforeCounter].socialAction==SocialAction::TradeBuyMeal;
  for(auto& seller:sellers)
    if(seller.candidate && !seller.inspected)
      seller.quota = cfg.marketExchange && econUsed>=4;

  // The buyer can try one remembered location, never the seller's current position.
  const bool tripTime = sim.earlyMeal ? !anchored && !foodCrit && foodNeed<needCount(w) &&
                                       curFood<=w.config.needs.low[foodNeed] : foodCrit;
  if(market && npc<sim.mealTrips.size() && cfg.strictEconomy && cfg.economicMemory && cfg.marketExchange &&
     tripTime && !ss.hasRation(npc) && !market->mealOffers && econUsed<4 && count<K) {
    const auto& trip = sim.mealTrips[npc];
    const Time age = sim.s.now-trip.seen;
    if(trip.seller!=NoNpc && trip.age<0 && age>=0 && age<DaySeconds && ss.mealFunds(npc)>=trip.price) {
      const auto tr = walkTime(trip.point);
      const auto now = sim.s.now%DaySeconds;
      const auto arrival = now+ahead+tr;
      const bool inShift = now>=8*3600 && (now<18*3600 ? arrival<18*3600 : c.eveningShift && arrival<22*3600);
      if(tr>0 && ahead+tr<=w.config.decisions.travelLimit && (trip.seller!=c.shop || inShift)) {
        Option o;
        o.type         = OptionType::Social;
        o.socialAction = SocialAction::TradeBuyMeal;
        o.payloadSlot  = 1;
        o.targetNpc    = trip.seller;
        o.point        = trip.point;
        o.state        = eatState;
        o.travel       = ahead+tr;
        o.goldDelta    = int16_t(-trip.price);
        if(pushOpt(o,true,econUsed,4)) {
          ++market->mealOffers;
          traceTrip(*market,trip,age);
          for(auto& seller:sellers)
            if(seller.seller==trip.seller)
              seller.offered = true;
          }
        }
      }
    }

  // Only loaded suppliers without a local offer look beyond the neighborhood.
  if(cfg.strictEconomy && cfg.economicMemory && selling && ss.foodCargo[npc] && !offered && econUsed<4 && count<K) {
    // A report identifies a destination, never the current balance or shelf contents.
    for(const auto kind:{BeliefKind::Shortage,BeliefKind::Price}) {
      const auto* tip = selectReport(sim,npc,kind,[&](uint32_t point) {
        const auto tr = walkTime(point);
        return tr>0 && ahead+tr<=w.config.decisions.travelLimit;
        });
      if(!tip)
        continue;
      const auto tr = walkTime(tip->object);
      offer(NoNpc,tip->object,ahead+tr,0,int32_t(std::min(tip->subject,30000u)));
      if(offered)
        recordFlow(sim,npc,&SocialFlows::widerOffers);
      break;
      }
    }
  // Keep the public shop directory for the original policy.
  if(cfg.strictEconomy && !cfg.economicMemory && selling && !offered && econUsed<4 && count<K) {
    uint32_t best = NoNpc;
    int bestLot = -1;
    Time shortest = w.config.decisions.travelLimit;
    for(const auto& entry:ss.merchantFood) {
      const auto shop = entry.first;
      if(std::binary_search(candNpcs.begin(),candNpcs.end(),shop) || !isHumanActive(sim,shop) ||
         isAsleep(sim,shop) || moving(sim.s,shop) || relationAffinity(sim,shop,residentIdOf(sim,npc))<=cfg.merchantRefuseAff)
        continue;
      const auto tr = walkTime(sim.s.place[shop]);
      if(tr<0 || ahead+tr>w.config.decisions.travelLimit) {
        recordFlow(sim,npc,tr<0 ? &SocialFlows::routeMissing : &SocialFlows::routeFar);
        continue;
        }
      const int lot = quote(shop,ahead+tr);
      if(lot<0)
        continue;
      if(ahead+tr<shortest || (ahead+tr==shortest && shop<best)) {
        best = shop;
        shortest = ahead+tr;
        bestLot = lot;
        }
      }
    if(best!=NoNpc) {
      offer(best,sim.s.place[best],shortest,bestLot);
      recordFlow(sim,npc,&SocialFlows::widerOffers);
      }
    }

  if(market) {
    market->quota = econUsed>=4 || count>=K;
    if(foodCrit && !ss.hasRation(npc) && market->price && !sim.nextMealAid.empty()) {
      const auto seller = market->target;
      market->reason = !civicSeller(sim,seller) ? "private" :
                       ss.mealFunds(npc)>=market->price ? "funded" :
                       sim.s.now<sim.nextMealAid[npc] ? "cooldown" :
                       sim.reliefCredit<market->price-ss.mealFunds(npc) ? "credit" :
                       ss.treasuryGold<SocialState::OpeningTreasury+market->price-ss.mealFunds(npc) ? "floor" : "eligible";
      }
    }
  if(market && c.shop!=NoNpc && npc!=c.shop && foodCrit && !ss.hasRation(npc)) {
    const auto clerk = counterClerk(sim);
    const auto tr = walkTime(c.point);
    const auto price = mealPrice(sim,c.shop);
    auto& r = marketEvent(sim,npc,"counter_menu",clerk,ss.merchantFood.at(c.shop));
    r.closed = clerk==NoNpc;
    r.remote = !atCounter(sim,npc);
    r.noRoute = tr<0;
    r.tooFar = tr>=0 && ahead+tr>w.config.decisions.travelLimit;
    r.hostile = relationAffinity(sim,c.shop,residentIdOf(sim,npc))<=cfg.merchantRefuseAff;
    r.broke = ss.mealFunds(npc)<price;
    r.price = price;
    r.stocked = r.amount>0;
    r.quota = counterFull;
    r.mealOffers = counterMeal;
    }
  if(!sim.cooking.empty() && !anchored && ss.foodCargo[npc] && foodNeed<needCount(w) &&
     curFood<=w.config.needs.low[foodNeed] && count<K) {
    const auto point = w.npcs.startPoint[npc];
    const Time tr = walkTime(point);
    if(tr>=0 && canCook(sim,npc,point,ahead+tr)) {
      Option o;
      o.type = OptionType::Point;
      o.access = Access::Own;
      o.point = point;
      o.kind = sim.hearthKind;
      o.state = w.kindState[o.kind];
      o.travel = ahead+tr;
      b.menu[rowAt+count] = o;
      b.mask[rowAt+count++] = 1;
      if(sim.traceMarket)
        marketEvent(sim,npc,"cook_offer",NoNpc,o.travel);
      }
    }

  // --- Bucket 3: Tasks & Duty Shifts (quota 4) ---
  size_t taskUsed = 0;
  if(ss.activeTask[npc]!=NoTask && ss.activeTask[npc]<ss.tasks.size()) {
    const auto& t = ss.tasks[ss.activeTask[npc]];
    if(t.status==uint8_t(TaskStatus::Active)) {
      const bool hasNpcTgt = t.targetNpc!=NoNpc && t.targetNpc!=PlayerId;
      const uint32_t tSlot = hasNpcTgt ? slotOfResidentId(sim,t.targetNpc) : NoNpc;
      uint32_t destPt = t.targetObj<w.points.size() ? t.targetObj : NoPoint;
      if(tSlot<ss.gold.size()) destPt = predictedPoint(sim,tSlot);
      if(destPt==NoPoint) destPt = origin;
      const bool fetchReady = t.kind!=uint8_t(TaskKind::FetchFood) ||
                              (ss.foodStock[npc]>0 && tSlot<ss.gold.size() && ss.foodStock[tSlot]<16 && isHumanActive(sim,tSlot));
      const bool newsReady  = t.kind!=uint8_t(TaskKind::DeliverNews) ||
                              (tSlot<ss.gold.size() && isHumanActive(sim,tSlot) &&
                               t.targetObj<beliefsOf(sim,npc).size());
      bool debtReady = true;
      if(t.kind==uint8_t(TaskKind::SettleDebt)) {
        const auto* r = tSlot<ss.gold.size() ? findRelation(sim,npc,t.targetNpc) : nullptr;
        const int32_t owed = (r && !(r->roleBits & RelMealLoan) && r->debt<0) ? -int32_t(r->debt) : 0;
        debtReady = tSlot<ss.gold.size() && isHumanActive(sim,tSlot) && owed>0 && ss.gold[npc]>=owed;
        }
      const bool targetAlive = !hasNpcTgt || (tSlot<ss.gold.size() && isHumanActive(sim,tSlot) && !onCooldown(sim,npc,tSlot));
      const Time tr = (fetchReady && newsReady && debtReady && targetAlive) ? walkTime(destPt) : -1;
      if(tr>=0 && ahead+tr<=cfg.taskRangeSec) {
        Option o;
        o.type         = OptionType::Social;
        o.socialAction = SocialAction::TaskWork;
        o.targetNpc    = tSlot;
        o.point        = destPt;
        o.state        = talkState;
        o.travel       = ahead+tr;
        o.goldDelta    = int16_t(t.reward);
        pushOpt(o,true,taskUsed,4);
        }
      // Option to delegate active task to a trusted nearby acquaintance (exclude personal SettleDebt).
      if(!anchored && t.parentId==NoTask && t.kind!=uint8_t(TaskKind::SettleDebt)) {
        for(uint32_t other:candNpcs) {
          if(taskUsed>=3)
            break;
          if(!canRespondSocial(sim,other) || isAsleep(sim,other) || ss.pairOf[other]!=NoPair || ss.activeTask[other]!=NoTask)
            continue;
          if(relationTrust(sim,npc,residentIdOf(sim,other))<140)
            continue;
          const uint32_t pt = predictedPoint(sim,other);
          const Time dtr = walkTime(pt);
          if(dtr>=0 && ahead+dtr<=cfg.gossipRangeSec && !onCooldown(sim,npc,other)) {
            Option o;
            o.type         = OptionType::Social;
            o.socialAction = SocialAction::TaskDelegate;
            o.targetNpc    = other;
            o.point        = pt;
            o.state        = talkState;
            o.travel       = ahead+dtr;
            pushOpt(o,true,taskUsed,4);
            break;
            }
          }
        }
      }
    }
  // ShiftHandoff for DutyGroup members near shift change or with accumulated duty time.
  if(ss.dutyGroupOf[npc]!=NoDutyGroup) {
    const uint32_t partner = dutyPartner(sim,npc);
    if(partner<ss.gold.size() && canRespondSocial(sim,partner) && !isAsleep(sim,partner) && ss.pairOf[partner]==NoPair &&
       !onCooldown(sim,npc,partner) && (ss.dutyWorkSec[npc]>=30*60 || (ss.dutyFlags[npc] & DutyHandoffDue)!=0)) {
      const uint32_t pt = predictedPoint(sim,partner);
      const Time tr = walkTime(pt);
      if(tr>=0 && ahead+tr<=cfg.gossipRangeSec) {
        Option o;
        o.type         = OptionType::Social;
        o.socialAction = SocialAction::ShiftHandoff;
        o.targetNpc    = partner;
        o.point        = pt;
        o.state        = talkState;
        o.travel       = ahead+tr;
        pushOpt(o,true,taskUsed,4);
        }
      }
    }

  // --- Bucket 4: Safety & Character-Gated Crime (quota 3) ---
  size_t safeUsed = 0;
  if(lowSafety) {
    // Shelter: move to own start point / indoor room.
    const uint32_t home = npc<w.npcs.size() ? w.npcs.startPoint[npc] : origin;
    const Time tr = walkTime(home);
    if(tr>=0 && ahead+tr<=w.config.decisions.travelLimit) {
      Option o;
      o.type         = OptionType::Social;
      o.socialAction = SocialAction::SafetyShelter;
      o.point        = home;
      o.state        = talkState;
      o.travel       = ahead+tr;
      pushOpt(o,true,safeUsed,3);
      }
    // AlertGuard if we have a major crime/threat belief and a guard is reachable.
    int crimeBelief = -1;
    for(size_t bi=0; bi<beliefs.size(); ++bi) {
      const auto bk = BeliefKind(beliefs[bi].kind);
      if((beliefIsMajor(bk) || bk==BeliefKind::ThreatAtPlace) && !beliefExpired(sim,beliefs[bi])) {
        crimeBelief = int(bi);
        break;
        }
      }
    if(crimeBelief>=0) {
      for(uint32_t other:candNpcs) {
        if(safeUsed>=2)
          break;
        if(isAsleep(sim,other) || ss.dutyGroupOf[other]==NoDutyGroup)
          continue;
        const uint32_t pt = predictedPoint(sim,other);
        const Time gtr = walkTime(pt);
        if(gtr>=0 && ahead+gtr<=cfg.gossipRangeSec && !onCooldown(sim,npc,other)) {
          Option o;
          o.type         = OptionType::Social;
          o.socialAction = SocialAction::SafetyAlertGuard;
          o.targetNpc    = other;
          o.point        = pt;
          o.state        = talkState;
          o.travel       = ahead+gtr;
          o.payloadSlot  = uint8_t(crimeBelief);
          pushOpt(o,true,safeUsed,3);
          break;
          }
        }
      }
    // Brave / guard intervene.
    const int courage = cachedTraitScale(w,npc,idx.scaleCourage,"courage");
    if(courage>=4 || ss.dutyGroupOf[npc]!=NoDutyGroup) {
      Option o;
      o.type         = OptionType::Social;
      o.socialAction = SocialAction::SafetyIntervene;
      o.point        = origin;
      o.state        = talkState;
      o.travel       = ahead;
      pushOpt(o,true,safeUsed,3);
      }
    }

  // Personality-gated Steal (honesty <= 2 AND (greed >= 4 OR critical hunger with gold==0 && foodStock==0)).
  const int honesty = cachedTraitScale(w,npc,idx.scaleHonesty,"honesty");
  const int greed   = cachedTraitScale(w,npc,idx.scaleGreed,"greed");
  const bool desperate = foodCrit && ss.gold[npc]==0 && ss.foodStock[npc]==0;
  const auto scIt = ss.stealCooldown.find(npc);
  const bool stealReady = scIt==ss.stealCooldown.end() || sim.s.now>=scIt->second;
  if(honesty<=2 && (greed>=4 || desperate) && stealReady && (!anchored || desperate)) {
    for(uint32_t other:candNpcs) {
      if(safeUsed>=3)
        break;
      if(ss.gold[other]<=0 && ss.foodStock[other]==0 && (!ss.supply.count(other) || !ss.supply.at(other).reserve))
        continue;
      if(onCooldown(sim,npc,other))
        continue;
      if(relationAffinity(sim,npc,residentIdOf(sim,other))>=40)
        continue; // don't rob close friends/family
      const uint32_t pt = predictedPoint(sim,other);
      const Time str = walkTime(pt);
      if(str>=0 && ahead+str<=cfg.chatRangeSec) {
        Option o;
        o.type         = OptionType::Social;
        o.socialAction = SocialAction::Steal;
        o.targetNpc    = other;
        o.point        = pt;
        o.state        = talkState;
        o.travel       = ahead+str;
        o.goldDelta    = int16_t(std::min<int32_t>(10,ss.gold[other]));
        pushOpt(o,true,safeUsed,3);
        break;
        }
      }
    }
  // Keep the original menu intact, including later sales and emergency meals.
  for(size_t j=0; j<pendingSingles && econUsed<4 && count<K; ++j) {
    const auto& q = singles[j];
    purchase(q.seller,q.point,q.travel,0,q.price,1);
    if(sim.traceMarket && (econUsed>=4 || count>=K))
      sim.marketObservations[menuIndex].quota = true;
    }
  }

bool applySocialChoice(Sim& sim, uint32_t npc, const Option& o, uint8_t /*cause*/) {
  if(!socialEnabled(sim) || o.type!=OptionType::Social || !isHumanActive(sim,npc))
    return false;
  auto& ss = sim.s.social;
  auto& s  = sim.s;

  // Handle RespondAccept / RespondDecline immediately!
  if(o.socialAction==SocialAction::RespondAccept || o.socialAction==SocialAction::RespondDecline) {
    const auto resume = [&]() {
      if(s.mode[npc]==uint8_t(Mode::Finished)) askSocial(sim,npc,CauseFinished);
      else if(s.mode[npc]==uint8_t(Mode::Routine) && (s.flags[npc] & PendingStart)!=0) askSocial(sim,npc,CauseFreeEntry);
      };
    auto it = ss.proposals.find(npc);
    if(it==ss.proposals.end()) { resume(); return true; }
    const auto prop = it->second;
    ss.proposals.erase(it);
    const bool accepted = o.socialAction==SocialAction::RespondAccept;
    emit(sim,EventKind::SocialResponded,npc,accepted ? 1 : 0,uint32_t(prop.action),prop.fromNpc,prop.pairId);
    if(prop.pairId>=ss.pairs.size() || ss.pairs[prop.pairId].phase!=PairedPhase::WaitingResponse) { resume(); return true; }
    if(accepted) {
      ++ss.stats.proposalsAccepted;
      startActivePaired(sim,prop.pairId);
      } else {
      ++ss.stats.proposalsDeclined;
      clampMood(ss.mood[prop.fromNpc],-250);
      setCooldown(sim,prop.fromNpc,npc,sim.world->config.social.pairCooldownSec);
      const uint32_t init = prop.fromNpc;
      releasePair(sim,prop.pairId);
      if(init<s.mode.size() && s.mode[init]==uint8_t(Mode::Chosen)) {
        const auto* act = chosenActivity(s,init);
        if(!act || OptionType(act->type)==OptionType::Social) finishSocialSlot(sim,init);
        }
      resume();
      }
    return true;
    }

  // Simultaneous mutual merge: handle both Approaching and co-located WaitingResponse BEFORE cancelling proposal!
  const uint32_t target = o.targetNpc;
  if(o.socialAction==SocialAction::Chat && target<ss.pairOf.size() && ss.pairOf[target]!=NoPair) {
    auto& ps = ss.pairs[ss.pairOf[target]];
    if(ps.action==SocialAction::Chat &&
       (ps.phase==PairedPhase::Approaching || ps.phase==PairedPhase::WaitingResponse) &&
       ps.count>=2 && ps.participants[1]==npc) {
      ss.proposals.erase(npc);
      ss.pendingTarget.erase(npc);
      releaseForSocial(sim,npc);
      ss.pairOf[npc] = ps.id;
      const bool together = !moving(s,target) && !moving(s,npc) &&
                            (s.place[npc]==s.place[target] || near(*sim.world,s.place[npc],s.place[target]));
      if(together) {
        startActivePaired(sim,ps.id);
        return true;
        }
      ps.phase = PairedPhase::Approaching;
      ps.deadline = std::max(ps.deadline,toSimTime(s.now+o.travel+5*60));
      s.mode[npc] = uint8_t(Mode::Chosen);
      auto& act = allocChosenActivity(s,npc);
      act.type   = uint8_t(OptionType::Social);
      act.kind   = uint16_t(SocialAction::Chat);
      act.point  = ps.point;
      act.object = NoObject;
      act.begin  = NoSimTime;
      act.end    = NeverSimTime;
      act.minEnd = NeverSimTime;
      const uint32_t tRes = target<s.place.size() ? residentIdOf(sim,target) : target;
      ss.pendingTarget[npc] = (uint64_t(tRes)<<32) | target;
      const uint16_t st = o.state<sim.world->stateNames.size() ? o.state : s.state[npc];
      setState(sim,npc,st,ActivityReason::Chosen,moving(s,npc) ? NoPoint : s.place[npc]);
      if(!moving(s,npc))
        follow(sim,npc);
      return true;
      }
    }

  cancelSocialActivity(sim,npc);
  releaseForSocial(sim,npc);
  const bool bilateral = o.socialAction==SocialAction::Chat || o.socialAction==SocialAction::JoinChat ||
                         o.socialAction==SocialAction::HelpShareFood || o.socialAction==SocialAction::HelpGiveCoin ||
                         o.socialAction==SocialAction::TaskDelegate || o.socialAction==SocialAction::ShiftHandoff ||
                         o.socialAction==SocialAction::ConflictAmends;

  // Set up walk/arrival via ChosenActivity (keep act.object == NoObject so body binding never binds a mobsi!).
  s.mode[npc] = uint8_t(Mode::Chosen);
  auto& act = allocChosenActivity(s,npc);
  act.type   = uint8_t(OptionType::Social);
  act.kind   = uint16_t(o.socialAction);
  act.point  = o.point;
  act.object = NoObject;
  act.begin  = NoSimTime;
  act.end    = NeverSimTime;
  act.minEnd = NeverSimTime;
  if(o.socialAction==SocialAction::TradeSellGoods)
    markOffer(sim,npc,o.payloadSlot);
  const bool single = o.socialAction==SocialAction::TradeBuyFood && !o.payloadSlot && o.foodDelta==1;
  act.finish = single ? SingleTakeaway : o.payloadSlot;
  if(sim.traceMarket) {
    if(o.socialAction==SocialAction::TradeSellGoods && o.payloadSlot>=DeliverJob)
      traceJob(sim,npc,target,o.payloadSlot==DeliverJob ? "delivery_start" : "hire_start",o.travel,o.goldDelta);
    if(single)
      marketEvent(sim,npc,"single_start",target,-o.goldDelta).travel = o.travel;
    else if(ordinarySale(o.socialAction,o.payloadSlot))
      marketEvent(sim,npc,"sale_start",target,o.goldDelta).travel = o.travel;
    else if(o.socialAction==SocialAction::TradeBuyMeal) {
      if(o.payloadSlot==1 && npc<sim.mealTrips.size())
        sim.mealTrips[npc].age = s.now-sim.mealTrips[npc].seen;
      marketEvent(sim,npc,"meal_start",target,-o.goldDelta).travel = o.travel;
      }
    }
  if(o.socialAction==SocialAction::TradeSellGoods && o.payloadSlot==DeliverJob && npc<sim.flows.size())
    sim.flows[npc].departedAt = s.now-sim.world->startTime()+1;
  if(o.socialAction==SocialAction::TradeSellGoods && sim.world->config.social.strictEconomy && o.travel>0 &&
     (o.payloadSlot<=ToolLot || o.payloadSlot==DeliverJob)) {
    if(o.payloadSlot<=ToolLot)
      act.finish |= Hauled;
    recordFlow(sim,npc,&SocialFlows::deliverySec,o.travel);
    }
  if(o.socialAction==SocialAction::TaskWork)
    ss.pendingTarget[npc] = (uint64_t(ss.activeTask[npc])<<32) | ss.activeTask[npc];
  else {
    const uint32_t tRes = target<s.place.size() ? residentIdOf(sim,target) : target;
    ss.pendingTarget[npc] = (uint64_t(tRes)<<32) | target;
    }

  if(bilateral) {
    const uint32_t pid = allocPair(ss);
    auto& ps = ss.pairs[pid];
    ps.action          = o.socialAction;
    ps.phase           = PairedPhase::Approaching;
    ps.initiator       = npc;
    ps.participants[0] = npc;
    ps.participants[1] = target;
    ps.count           = 2;
    ps.point           = o.point;
    ps.payloadSlot     = o.payloadSlot;
    ps.goldAmount      = o.goldDelta<0 ? int16_t(-o.goldDelta) : o.goldDelta;
    ps.foodAmount      = o.foodDelta<0 ? int8_t(-o.foodDelta) : o.foodDelta;
    ps.taskId          = ss.activeTask[npc];
    ps.deadline        = toSimTime(s.now+o.travel+5*60); // strict approach timeout!
    ss.pairOf[npc]     = pid;
    pushSocial(sim,ps.deadline,npc);
    emit(sim,EventKind::SocialProposed,npc,0,uint32_t(o.socialAction),target,o.point);
    }

  const uint16_t st = o.state<sim.world->stateNames.size() ? o.state : s.state[npc];
  setState(sim,npc,st,ActivityReason::Chosen,moving(s,npc) ? NoPoint : s.place[npc]);
  if(!moving(s,npc))
    follow(sim,npc);
  return true;
  }

bool arrivedSocial(Sim& sim, uint32_t npc) {
  auto& s = sim.s;
  auto* act = chosenActivity(s,npc);
  if(!act || OptionType(act->type)!=OptionType::Social)
    return false;
  auto& ss = s.social;
  cancelBody(s,npc);

  // PatchKind::OverrideActivity arrival: keep active until act->end.
  if(act->kind==NoKind && act->end!=NeverSimTime) {
    act->begin = toSimTime(s.now);
    scheduleSocialActivity(sim,npc);
    return true;
    }

  const auto action  = SocialAction(act->kind);
  uint32_t tgt = NoNpc, expectedRes = NoNpc;
  if(auto it = ss.pendingTarget.find(npc); it!=ss.pendingTarget.end()) {
    tgt         = uint32_t(it->second & 0xFFFFFFFFu);
    expectedRes = uint32_t(it->second >> 32);
    ss.pendingTarget.erase(it);
    }
  if(action==SocialAction::TaskWork) {
    if(expectedRes!=ss.activeTask[npc]) {
      finishSocialSlot(sim,npc);
      return true;
      }
    tgt = expectedRes<ss.tasks.size() ? slotOfResidentId(sim,ss.tasks[expectedRes].targetNpc) : NoNpc;
    } else if(tgt<s.place.size() && residentIdOf(sim,tgt)!=expectedRes) {
    tgt = NoNpc;
    }
  const uint32_t pt  = act->point;
  const uint8_t slot = act->finish;

  // Check if this is a bilateral Approaching session.
  if(npc<ss.pairOf.size() && ss.pairOf[npc]!=NoPair) {
    const uint32_t pid = ss.pairOf[npc];
    auto& ps = ss.pairs[pid];
    if(ps.phase==PairedPhase::Active)
      return true;
    // Mutual approach rendezvous: activate only once both participants are together!
    if(ps.phase==PairedPhase::Approaching && tgt<ss.pairOf.size() && ss.pairOf[tgt]==pid) {
      if(!moving(s,tgt) && (s.place[tgt]==s.place[npc] || near(*sim.world,s.place[tgt],s.place[npc]))) {
        ps.point = s.place[npc];
        startActivePaired(sim,pid);
        }
      return true;
      }
    // JoinChat into existing active group (< 4) only when actually near the group's current point.
    if(action==SocialAction::JoinChat && tgt<ss.pairOf.size() && ss.pairOf[tgt]!=NoPair) {
      const uint32_t grpId = ss.pairOf[tgt];
      auto& grp = ss.pairs[grpId];
      if(grp.phase==PairedPhase::Active && grp.count<MaxGroupChat &&
         (grp.action==SocialAction::Chat || grp.action==SocialAction::JoinChat) &&
         (grp.point==s.place[npc] || near(*sim.world,grp.point,s.place[npc]))) {
        releasePair(sim,pid);
        grp.participants[grp.count++] = npc;
        ss.pairOf[npc] = grpId;
        act->begin  = toSimTime(s.now);
        act->end    = NeverSimTime;
        act->minEnd = grp.deadline;
        ++ss.stats.groupJoins;
        emit(sim,EventKind::SocialPaired,npc,2,uint32_t(SocialAction::JoinChat),tgt,grp.point);
        return true;
        }
      }
    // Target must be response-capable, stationary, reachable, awake, and free.
    const bool tgtFree = tgt<ss.gold.size() && canRespondSocial(sim,tgt) && !isAsleep(sim,tgt) &&
                         !moving(s,tgt) && ss.pairOf[tgt]==NoPair && !ss.proposals.count(tgt) &&
                         (s.place[tgt]==s.place[npc] || near(*sim.world,s.place[tgt],s.place[npc]));
    if(!tgtFree) {
      if(tgt<ss.gold.size())
        setCooldown(sim,npc,tgt,15*60);
      releasePair(sim,pid);
      finishSocialSlot(sim,npc);
      return true;
      }
    // Enter WaitingResponse and ask target for 2-option [Accept, Decline]!
    ps.phase    = PairedPhase::WaitingResponse;
    ps.point    = s.place[npc];
    ps.deadline = toSimTime(s.now+60);
    SocialProposal prop;
    prop.pairId      = pid;
    prop.fromNpc     = npc;
    prop.action      = ps.action;
    prop.point       = ps.point;
    prop.taskId      = ps.taskId;
    prop.expiresAt   = ps.deadline;
    prop.payloadSlot = ps.payloadSlot;
    prop.goldAmount  = ps.goldAmount;
    prop.foodAmount  = ps.foodAmount;
    ss.proposals[tgt] = prop;
    pushSocial(sim,ps.deadline,npc);
    askSocial(sim,tgt,CauseFreeEntry);
    return true;
    }

  if(action==SocialAction::TradeSellGoods && expectedRes==NoNpc && sim.world->config.social.economicMemory) {
    // Check a reported destination only upon arrival, including empty locations.
    ss.forEachAtPoint(sim.world->points.graph[pt],[&](uint32_t shop) {
      if(s.place[shop]!=pt || !merchantAvailable(sim,npc,shop) || !acceptsLot(sim,shop,false))
        return true;
      const int32_t freight = (slot & Hauled) ? 1 : 0;
      if(ss.gold[shop]<lotPrice(sim,shop,false)+freight)
        return true;
      tgt = shop;
      return false;
      });
    if(tgt==NoNpc) {
      observe(sim,npc,BeliefKind::Shortage,pt,0);
      observe(sim,npc,BeliefKind::Price,pt,0);
      }
    }

  // Class I unilateral / service action: execute effect and hold for realistic duration (never dt == 0 loop).
  Option o;
  o.type         = OptionType::Social;
  o.socialAction = action;
  o.targetNpc    = tgt;
  o.point        = pt;
  if(action==SocialAction::TradeBuyFood && slot==SingleTakeaway)
    o.foodDelta = 1;
  else
    o.payloadSlot = slot;
  if(!executeUnilateralSocial(sim,npc,o)) {
    if(tgt<ss.gold.size())
      setCooldown(sim,npc,tgt,15*60);
    finishSocialSlot(sim,npc);
    return true;
    }
  const Time dur = (action==SocialAction::TradeBuyMeal || action==SocialAction::SafetyShelter) ? 15*60 : 2*60;
  act->begin  = toSimTime(s.now);
  act->end    = toSimTime(s.now+dur);
  act->minEnd = act->end;
  scheduleSocialActivity(sim,npc);
  return true;
  }

void cancelSocialActivity(Sim& sim, uint32_t npc) {
  if(!socialEnabled(sim))
    return;
  auto& ss = sim.s.social;
  if(sim.traceMarket) {
    const auto* act = chosenActivity(sim.s,npc);
    const auto it = ss.pendingTarget.find(npc);
    if(act && OptionType(act->type)==OptionType::Social && it!=ss.pendingTarget.end()) {
      const auto action = SocialAction(act->kind);
      if(action==SocialAction::TradeSellGoods && act->finish>=DeliverJob)
        traceJob(sim,npc,uint32_t(it->second),act->finish==DeliverJob ? "delivery_interrupted" : "hire_interrupted");
      if(action==SocialAction::TradeBuyFood && act->finish==SingleTakeaway)
        marketEvent(sim,npc,"single_failed",uint32_t(it->second),0,"interrupted");
      else if(ordinarySale(action,act->finish) || action==SocialAction::TradeBuyMeal)
        marketEvent(sim,npc,action==SocialAction::TradeBuyMeal ? "meal_failed" : "sale_failed",
                    uint32_t(it->second),0,"interrupted");
      }
    }
  if(npc<ss.pairOf.size() && ss.pairOf[npc]!=NoPair) {
    const uint32_t pid = ss.pairOf[npc];
    const auto ps = ss.pairs[pid];
    uint32_t owned[MaxGroupChat];
    uint8_t  ownedN = 0;
    for(uint8_t i=0; i<ps.count; ++i) {
      const uint32_t p = ps.participants[i];
      if(p!=npc && p<ss.pairOf.size() && ss.pairOf[p]==pid)
        owned[ownedN++] = p;
      }
    releasePair(sim,pid);
    for(uint8_t i=0; i<ownedN; ++i) {
      const uint32_t p = owned[i];
      if(p<sim.s.mode.size() && sim.s.mode[p]==uint8_t(Mode::Chosen)) {
        const auto* act = chosenActivity(sim.s,p);
        if(!act || OptionType(act->type)==OptionType::Social)
          finishSocialSlot(sim,p);
        }
      }
    }
  ss.proposals.erase(npc);
  ss.pendingTarget.erase(npc);
  }

void socialExportTraveler(Sim& sim, uint32_t npc, Traveler& t) {
  if(!socialEnabled(sim) || npc>=sim.s.social.gold.size())
    return;
  auto& ss = sim.s.social;
  ss.fieldProgress.erase(npc);
  leaveHome(sim,npc,false);
  cancelJobs(sim,npc);
  ss.fieldTargets.erase(npc);
  returnLots(sim,npc);
  t.hasSocial  = true;
  t.gold       = ss.gold[npc];
  t.foodStock  = ss.foodStock[npc];
  t.goodsStock = ss.goodsStock[npc];
  t.foodCargo  = ss.foodCargo[npc];
  t.foodLifetime = sim.world->config.social.foodLifetime;
  if(t.foodLifetime) {
    for(int k=0;k<t.foodStock;++k)
      t.foodDates.push_back(takeFood(sim,Store::Personal,npc));
    for(int k=0;k<t.foodCargo;++k)
      t.cargoDates.push_back(takeFood(sim,Store::Cargo,npc));
    ss.foodStock[npc] = 0;
    ss.goodsStock[npc] -= t.foodCargo;
    ss.foodCargo[npc] = 0;
    }
  t.mood       = ss.mood[npc];
  t.safety     = ss.safety[npc];
  t.beliefCount = 0;
  // Export up to TravelerBeliefs (4) freshest non-expired beliefs so rumors travel between regions!
  purgeExpiredBeliefs(sim,npc);
  const auto bl = beliefsOf(sim,npc);
  std::vector<BeliefSlot> sorted(bl.begin(),bl.end());
  std::sort(sorted.begin(),sorted.end(),[](const BeliefSlot& a, const BeliefSlot& b) {
    return a.timeMin!=b.timeMin ? a.timeMin>b.timeMin : a.strength>b.strength;
    });
  for(size_t i=0; i<sorted.size() && i<TravelerBeliefs; ++i) {
    t.beliefs[t.beliefCount] = sorted[i];
    t.beliefs[t.beliefCount].flags = uint8_t(t.beliefs[t.beliefCount].flags & ~BeliefTaskPinned);
    ++t.beliefCount;
    }
  t.taskWorldHash = sim.world->exportHash;
  if(auto it = ss.guestOriginTask.find(npc); it!=ss.guestOriginTask.end()) {
    const uint32_t srcTid   = uint32_t(it->second >> 32);
    const uint32_t localTid = uint32_t(it->second & 0xFFFFFFFFu);
    if(localTid<ss.tasks.size()) {
      t.activeTask    = ss.tasks[localTid];
      t.activeTask.id = srcTid;
      } else {
      t.activeTask = Task{};
      }
    } else if(ss.activeTask[npc]!=NoTask && ss.activeTask[npc]<ss.tasks.size()) {
    t.activeTask = ss.tasks[ss.activeTask[npc]];
    } else {
    t.activeTask = Task{};
    }
  }

static void importBeliefs(Sim& sim, uint32_t slot, const Traveler& t) {
  const bool local = t.taskWorldHash!=0 && t.taskWorldHash==sim.world->exportHash;
  for(uint8_t i=0; i<t.beliefCount && i<TravelerBeliefs; ++i) {
    auto belief = t.beliefs[i];
    if(!local) {
      if(economicKind(BeliefKind(belief.kind)))
        continue;
      if(belief.subject!=PlayerId && belief.subject!=NoNpc)
        continue;
      if(belief.object!=PlayerId)
        belief.object = NoNpc;
      }
    addBelief(sim,slot,belief);
    }
  }

static void unpackFood(Sim& sim,uint32_t slot,const Traveler& t) {
  if(!t.foodLifetime)
    return;
  for(auto u:t.foodDates)
    addFood(sim,Store::Personal,slot,u);
  for(auto u:t.cargoDates)
    addFood(sim,Store::Cargo,slot,u);
  expireFood(sim);
  }

void socialImportTraveler(Sim& sim, uint32_t slot, const Traveler& t) {
  if(!socialEnabled(sim))
    return;
  sizeSocialGuest(sim,slot);
  auto& ss = sim.s.social;
  ss.fieldProgress.erase(slot);
  ss.fieldTargets.erase(slot);
  // Reset any resident-specific social memory before applying incoming payload (recycled freeGuests slot safety).
  ss.relCount[slot] = 0;
  if(ss.beliefBucket[slot]!=NoBeliefBucket) ss.beliefBuckets[ss.beliefBucket[slot]].count = 0;
  ss.activeTask[slot] = NoTask; ss.pairOf[slot] = NoPair; ss.lastActions[slot] = {0,0,0};
  ss.dutyFlags[slot] = 0; ss.dutyGroupOf[slot] = NoDutyGroup; ss.dutyPhase[slot] = 0;
  ss.dutyWorkSec[slot] = 0; ss.socialRole[slot] = uint8_t(SocialRole::Citizen);
  ss.proposals.erase(slot); ss.pendingTarget.erase(slot);
  ss.guestOriginTask.erase(slot); ss.stealCooldown.erase(slot);
  if(!t.hasSocial) {
    ss.gold[slot] = sim.world->config.social.startGold;
    addFood(sim,Store::Personal,slot,{sim.s.now},sim.world->config.social.startFood);
    ss.foodStock[slot] = sim.world->config.social.startFood;
    ss.goodsStock[slot] = 0; ss.foodCargo[slot] = 0; ss.mood[slot] = 0; ss.safety[slot] = SafetyMax;
    settleRewards(sim,slot);
    return;
    }
  ss.gold[slot]       = t.gold;
  ss.foodStock[slot]  = t.foodStock;
  ss.goodsStock[slot] = t.goodsStock;
  ss.foodCargo[slot] = t.foodCargo;
  unpackFood(sim,slot,t);
  ss.mood[slot]       = t.mood;
  ss.safety[slot]     = t.safety;
  const bool sameWorld = t.taskWorldHash!=0 && t.taskWorldHash==sim.world->exportHash;
  settleRewards(sim,slot);
  importBeliefs(sim,slot,t);
  if(t.activeTask.id!=NoTask && t.activeTask.status==uint8_t(TaskStatus::Active) && t.activeTask.deadline>sim.s.now) {
    // Only activate imported tasks whose destination belongs to this exported world (suspend cross-world/NPC tasks).
    const bool hasNpcTarget = t.activeTask.targetNpc!=NoNpc && t.activeTask.targetNpc!=PlayerId;
    const bool hasValidDest = sameWorld && t.activeTask.kind==uint8_t(TaskKind::Directive) && !hasNpcTarget &&
                              t.activeTask.targetObj<sim.world->points.size();
    if(hasValidDest) {
      const bool extFunded = t.activeTask.giver==PlayerId || t.activeTask.giver==NoNpc;
      const uint32_t destGiver = extFunded ? t.activeTask.giver : NoNpc;
      // Only externally funded tasks pay abroad; NPC-funded rewards settle against the original giver on returnHome.
      const uint16_t destReward = extFunded ? t.activeTask.reward : uint16_t(0);
      const uint32_t localTid = createTaskInternal(sim,TaskKind(t.activeTask.kind),destGiver,slot,
                                                   t.activeTask.targetNpc,t.activeTask.targetObj,
                                                   t.activeTask.deadline,destReward,NoTask);
      ss.guestOriginTask[slot] = (uint64_t(t.activeTask.id)<<32) | localTid;
      }
    }
  }

void socialReturnHome(Sim& sim, uint32_t nativeSlot, const Traveler& t) {
  if(!socialEnabled(sim) || !t.hasSocial || nativeSlot>=sim.s.social.gold.size())
    return;
  auto& ss = sim.s.social;
  ss.gold[nativeSlot]       = t.gold;
  ss.foodStock[nativeSlot]  = t.foodStock;
  ss.goodsStock[nativeSlot] = t.goodsStock;
  ss.foodCargo[nativeSlot] = t.foodCargo;
  unpackFood(sim,nativeSlot,t);
  ss.mood[nativeSlot]       = t.mood;
  ss.safety[nativeSlot]     = t.safety;
  settleRewards(sim,nativeSlot);
  importBeliefs(sim,nativeSlot,t);
  // Reconcile source task using preserved task identity and terminal outcome (never infer Done from absence).
  if(ss.activeTask[nativeSlot]!=NoTask && ss.activeTask[nativeSlot]<ss.tasks.size()) {
    const uint32_t tid = ss.activeTask[nativeSlot];
    const bool matchedDone   = t.activeTask.id==tid && t.activeTask.status==uint8_t(TaskStatus::Done);
    const bool matchedFailed = t.activeTask.id==tid &&
                               (t.activeTask.status==uint8_t(TaskStatus::Failed) ||
                                t.activeTask.status==uint8_t(TaskStatus::Cancelled));
    const bool expired = sim.s.now>=ss.tasks[tid].deadline;
    if((matchedDone || matchedFailed || expired) && ss.tasks[tid].status==uint8_t(TaskStatus::Active)) {
      ss.activeTask[nativeSlot] = NoTask;
      auto& task = ss.tasks[tid];
      task.status = uint8_t(matchedDone ? TaskStatus::Done : TaskStatus::Failed);
      if(task.kind==uint8_t(TaskKind::DeliverNews) && ss.beliefBucket[nativeSlot]!=NoBeliefBucket) {
        auto& bk = ss.beliefBuckets[ss.beliefBucket[nativeSlot]];
        if(task.targetObj<bk.count) bk.slots[task.targetObj].flags = uint8_t(bk.slots[task.targetObj].flags & ~BeliefTaskPinned);
        }
      if(matchedDone) {
        ++ss.stats.tasksCompleted;
        if(task.parentId!=NoTask && task.parentId<ss.tasks.size() &&
           ss.tasks[task.parentId].status==uint8_t(TaskStatus::Active))
          completeTask(sim,task.parentId,true);
        // The destination already paid externally funded rewards.
        if(task.reward>0 && task.giver!=PlayerId && task.giver!=NoNpc && !payReward(sim,task))
          ss.unpaidTasks.push_back(tid);
        } else {
        ++ss.stats.tasksFailed;
        if(task.parentId!=NoTask && task.parentId<ss.tasks.size() &&
           ss.tasks[task.parentId].status==uint8_t(TaskStatus::Active)) {
          const auto& parent = ss.tasks[task.parentId];
          const uint32_t pe = slotOfResidentId(sim,parent.executor);
          if(pe<ss.activeTask.size() && ss.activeTask[pe]==NoTask && sim.s.now<parent.deadline) {
            ss.activeTask[pe] = task.parentId;
            pushSocial(sim,parent.deadline,pe);
            } else {
            completeTask(sim,task.parentId,false);
            }
          }
        }
      detail::emit(sim,EventKind::TaskChanged,nativeSlot,task.status,task.id,task.kind,task.targetNpc);
      } else if(ss.tasks[tid].status==uint8_t(TaskStatus::Active)) {
      pushSocial(sim,ss.tasks[tid].deadline,nativeSlot);
      }
    }
  }

} // namespace detail
} // namespace Society
