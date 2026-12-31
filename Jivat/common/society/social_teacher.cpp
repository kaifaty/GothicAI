// C++ Social Teacher scoring for S6-a social options (all 6 character scales + anti-repetition).
#include "core.h"

#include <algorithm>
#include <cmath>

namespace Society {
namespace detail {

namespace {

constexpr uint16_t SafetyMax = 10000;

inline uint32_t currentMinute(const Sim& sim) noexcept {
  return sim.s.now<=0 ? 0u : uint32_t(sim.s.now/60);
  }

} // namespace

// Only value an existing offer. Daily spoilage protects the first two personal
// portions, so buying a pair from empty needs no prediction of seller stock.
bool canPackForShift(Sim& sim, uint32_t npc, const Option& o) {
  const auto& w = *sim.world;
  const auto& s = sim.s;
  const auto& ss = s.social;
  const auto food = w.socialIdx.needFood;
  if(o.point==NoPoint || ss.foodStock[npc] || ss.gold[npc]<-o.goldDelta ||
     w.config.social.foodLifetime || food>=needCount(w) || npc>=s.energy.size())
    return false;
  const auto level = needLevel(sim,npc,food);
  const auto critical = w.config.needs.critical[food];
  if(level<=critical)
    return false;

  Time start = 0, duration = 0;
  uint32_t post = sim.counter.point;
  const auto group = ss.dutyGroupOf[npc];
  if(group!=NoDutyGroup) {
    if(isOnDutyShift(sim,npc,s.now))
      return false;
    duration = Time(ss.dutyGroups[group].shiftHours)*3600;
    const auto opening = 6*3600+ss.dutyPhase[npc]*duration;
    start = s.now+((opening-s.now)%DaySeconds+DaySeconds)%DaySeconds;
    const auto entry = entryAt(w,npc,start);
    if(entry==NoEntry)
      return false;
    post = w.routines.point[w.entryIndex(npc,entry)];
    } else if(npc==sim.counter.shop) {
    start = s.now/DaySeconds*DaySeconds+8*3600;
    duration = 10*3600;
    } else if(npc==sim.counter.relief && sim.counter.reserved) {
    start = sim.counter.opening;
    duration = 4*3600;
    } else {
    return false;
    }
  const auto lead = start-s.now;
  if(lead<=0 || lead>4*3600 || post==NoPoint || o.travel+120>lead)
    return false;
  const auto cm = sim.pathLength(o.point,post);
  if(cm<0)
    return false;
  const auto walk = o.travel+travelSeconds(cm,npcWalkSpeed(sim,npc),w.clockRate);
  if(walk+120>lead)
    return false;
  // Until release, estimate walking, quiet waiting, then guard or counter work.
  const auto cost = walk*160+(lead-walk)*60+duration*(group!=NoDutyGroup ? 70 : 110);
  return level-double(lead+duration)*needDecay(sim,npc,food)<=critical || s.energy[npc].reserve<cost;
  }

double scoreSocialOption(const Sim& sim, uint32_t npc, const Option& o, const double* levels, size_t nNeeds,
                         const double* decay) {
  const auto& w   = *sim.world;
  const auto& ss  = sim.s.social;
  const auto& d   = w.config.decisions;
  const auto& idx     = w.socialIdx;
  const int greed     = cachedTraitScale(w,npc,idx.scaleGreed,"greed")         - w.config.middle; // -2..+2
  const int honesty   = cachedTraitScale(w,npc,idx.scaleHonesty,"honesty")     - w.config.middle;
  const int courage   = cachedTraitScale(w,npc,idx.scaleCourage,"courage")     - w.config.middle;
  const int talk      = cachedTraitScale(w,npc,idx.scaleTalk,"talk")           - w.config.middle;
  const int pushy     = cachedTraitScale(w,npc,idx.scalePushy,"pushy")         - w.config.middle;
  const int strangers = cachedTraitScale(w,npc,idx.scaleStrangers,"strangers") - w.config.middle;

  const size_t foodIdx    = cachedNeedIndex(w,idx.needFood,"food");
  const size_t socialIdx  = cachedNeedIndex(w,idx.needSocial,"social");
  const size_t leisureIdx = cachedNeedIndex(w,idx.needLeisure,"leisure");
  const size_t safetyIdx  = cachedNeedIndex(w,idx.needSafety,"safety");
  const double curFood    = foodIdx<nNeeds ? levels[foodIdx] : 1.0;
  const double curSocial  = socialIdx<nNeeds ? levels[socialIdx] : 1.0;
  const double curLeisure = leisureIdx<nNeeds ? levels[leisureIdx] : 1.0;
  const double percSafe   = double(ss.safety[npc])/double(SafetyMax);
  const double curSafety  = safetyIdx<nNeeds ? std::min(levels[safetyIdx],percSafe) : percSafe;

  const uint32_t target = o.targetNpc;
  const uint32_t tgtRes = target<ss.gold.size() ? residentIdOf(sim,target) : NoNpc;
  const auto* rel = tgtRes!=NoNpc ? findRelation(sim,npc,tgtRes) : nullptr;
  const double fam = rel ? double(rel->fam)/255.0 : 0.0;
  const double aff = tgtRes!=NoNpc ? double(relationAffinity(sim,npc,tgtRes))/127.0 : 0.0;
  const double tr  = rel ? double(rel->trust)/255.0 : 0.5;
  const double walkPen = d.travelCost*double(o.travel);

  // 2-option Respond [Accept, Decline] scoring (proposal-aware: never refuse food when starving!).
  if(o.socialAction==SocialAction::RespondAccept || o.socialAction==SocialAction::RespondDecline) {
    SocialAction pAct = SocialAction::Chat;
    if(auto it = ss.proposals.find(npc); it!=ss.proposals.end())
      pAct = it->second.action;
    const bool helpsFood = pAct==SocialAction::HelpShareFood;
    const bool helpsCoin = pAct==SocialAction::HelpGiveCoin || pAct==SocialAction::ConflictAmends;
    const bool isHandoff = pAct==SocialAction::ShiftHandoff;
    if(o.socialAction==SocialAction::RespondAccept) {
      double s = 0.08 + 0.65*aff + 0.10*fam + 0.30*double(talk) + 0.08*double(strangers)*(1.0-fam);
      if(helpsFood)      s += 0.90*(1.0-curFood) + (ss.foodStock[npc]==0 ? 0.35 : 0.0);
      else if(helpsCoin) s += 0.45 + (ss.gold[npc]<15 ? 0.35 : 0.0);
      else if(isHandoff) s += 0.55;
      else {
        s += 0.40*(1.0-curSocial);
        if(curSocial<0.25 || (socialIdx<nNeeds && target<ss.gold.size() &&
           needLevel(sim,target,socialIdx)<=w.config.needs.critical[socialIdx]))
          s += 0.65;
        if(curFood<0.25) s -= 0.45;
        }
      return s;
      }
    double s = 0.22 - 0.45*aff + 0.20*curSocial;
    if(helpsFood)      s -= 0.70*(1.0-curFood);
    else if(helpsCoin) s -= 0.35;
    else if(isHandoff) s -= 0.40;
    else if(curFood<0.25) s += 0.25;
    return s;
    }

  const uint8_t prevAct = ss.lastActions[npc][0];
  const double repPen = prevAct==uint8_t(o.socialAction) ? 0.20 : 0.0;

  switch(o.socialAction) {
    case SocialAction::Chat:
    case SocialAction::JoinChat: {
      const bool prevChat = prevAct==uint8_t(SocialAction::Chat) || prevAct==uint8_t(SocialAction::JoinChat);
      const double needGain = std::pow(1.0-curSocial,2.0)*1.05 + (1.0-curLeisure)*0.10 - 0.14;
      const double groupBonus = o.socialAction==SocialAction::JoinChat ? 0.06 : 0.0;
      const double personBonus = 0.16*aff + 0.06*fam + 0.40*double(talk)*std::min(1.0,3.0*(1.0-curSocial)) + 0.06*double(strangers)*(1.0-fam);
      // A remote visit has to start before the walk itself consumes the
      // remaining social reserve.
      const double arrival = socialIdx<nNeeds ? curSocial-double(o.travel)*(decay ? decay[socialIdx] : needDecay(sim,npc,socialIdx)) : curSocial;
      double urgency = 0;
      if(socialIdx<nNeeds && arrival<=w.config.needs.critical[socialIdx])
        urgency = 1.0;
      // Defer optional visits before a meal or sleep. A nearby conversation
      // can still resolve an already critical need without a long walk.
      if(o.travel>d.travelLimit || (socialIdx<nNeeds && curSocial>w.config.needs.critical[socialIdx])) {
        const auto sleep = findNeedIndex(w,"sleep");
        for(size_t k:{foodIdx,sleep})
          if(k<nNeeds && levels[k]-double(o.travel+w.config.decisions.minDwell)*(decay ? decay[k] : needDecay(sim,npc,k))<=w.config.needs.critical[k])
            return -10.0;
        }
      if(o.travel>d.travelLimit && socialIdx<nNeeds)
        urgency = 1.0+walkPen*0.75;
      return needGain + urgency + groupBonus + personBonus - (prevChat ? 0.35 : 0.0) - walkPen;
      }
    case SocialAction::Gossip: {
      double freshBonus = 0.0;
      const auto bls = beliefsOf(sim,npc);
      if(o.payloadSlot<bls.size()) {
        const auto& bl = bls[o.payloadSlot];
        const uint32_t nowM = currentMinute(sim);
        const uint32_t ageM = nowM>=bl.timeMin ? nowM-bl.timeMin : 0;
        if(beliefIsMajor(BeliefKind(bl.kind)) && ageM<6*60)
          freshBonus = 0.18;
        else if(ageM<4*60)
          freshBonus = 0.08;
        }
      const double base = -0.06 + freshBonus + 0.07*double(talk) + 0.04*double(pushy) + 0.08*aff + 0.30*(1.0-curSocial);
      return base - repPen - walkPen;
      }
    case SocialAction::TradeBuyMeal: {
      const double hunger = std::pow(1.0-curFood,2.0)*1.35 + (1.0-curLeisure)*0.12 - 0.06;
      const double priceRatio = double(-o.goldDelta)/double(std::max<int64_t>(1,ss.mealFunds(npc)));
      const double greedPen = (0.08+0.04*double(greed))*priceRatio;
      return hunger - greedPen - repPen - walkPen;
      }
    case SocialAction::TradeBuyFood: {
      const double lowStock = ss.foodStock[npc]==0 ? 0.42 : ss.foodStock[npc]==1 ? 0.14 : -0.10;
      const double prep = sim.packMeals && o.packForShift ?
                          1.0/(1.0+double(o.travel)/3600.0-double(o.goldDelta)/std::max(1,int(ss.gold[npc]))) : 0.0;
      return prep + lowStock + (1.0-curFood)*0.25 - 0.03*double(greed) - repPen - walkPen;
      }
    case SocialAction::TradeSellGoods: {
      if(o.payloadSlot==DeliverJob)
        return 2.5-walkPen;
      if(o.payloadSlot>=HireBase && o.payloadSlot<=HireMax && npc<ss.careers.size()) {
        const auto& career = ss.careers[npc];
        const double value = sim.shiftRations ?
          0.06*o.goldDelta + o.foodDelta*(ss.hasRation(npc) ? 0.10 : 0.60) :
          o.goldDelta ? 0.06*o.goldDelta : (ss.foodStock[npc]==0 ? 0.6 : 0.1);
        return value+0.12*career.missed+0.04*career.experience+0.08*double(courage)+0.15*aff+
               (ss.gold[npc]<20 ? 0.4 : 0.0)-walkPen;
        }
      if(o.payloadSlot==Reclaim)
        return -1.0;
      const double needGold = ss.gold[npc]<20 ? 0.45 : ss.goodsStock[npc]>=2 ? 0.24 : 0.02;
      const double perishable = sim.world->config.social.strictEconomy && (o.payloadSlot==0 || o.payloadSlot==Consign) ? 0.35 : 0.0;
      return needGold + perishable + 0.05*double(greed) + 0.04*double(ss.goodsStock[npc]) - repPen - walkPen;
      }
    case SocialAction::HelpShareFood:
    case SocialAction::HelpGiveCoin: {
      const double altruism = 0.02 + 0.35*aff + 0.15*tr - 0.12*double(greed) + 0.06*double(honesty);
      return altruism - repPen - walkPen;
      }
    case SocialAction::TaskWork: {
      return 0.55 + 0.06*double(honesty) + 0.04*double(greed) - walkPen*0.5;
      }
    case SocialAction::TaskDelegate: {
      return 0.18 + 0.08*double(pushy) + 0.15*tr - 0.06*double(honesty) - walkPen;
      }
    case SocialAction::ConflictAmends: {
      return 0.18 + 0.12*double(honesty) - 0.08*double(greed) + 0.10*aff - repPen - walkPen;
      }
    case SocialAction::ConflictArgue:
    case SocialAction::ConflictAccuse: {
      const bool prevConf = prevAct==uint8_t(SocialAction::ConflictArgue) || prevAct==uint8_t(SocialAction::ConflictAccuse);
      return -0.10 - 0.30*aff + 0.07*double(courage) + 0.07*double(pushy) - (prevConf ? 0.25 : 0.0) - walkPen;
      }
    case SocialAction::SafetyShelter: {
      return std::pow(1.0-curSafety,2.0)*1.40 - 0.10*double(courage) - walkPen;
      }
    case SocialAction::SafetyAlertGuard: {
      return std::pow(1.0-curSafety,2.0)*1.10 + 0.08*double(honesty) - 0.05*double(courage) - walkPen;
      }
    case SocialAction::SafetyIntervene: {
      return std::pow(1.0-curSafety,2.0)*0.95 + 0.16*double(courage) - walkPen;
      }
    case SocialAction::ShiftHandoff: {
      const bool offSoon = !isOnDutyShift(sim,npc,sim.s.now+15*60);
      return (offSoon ? 0.65 : 0.15) + 0.06*double(honesty) - walkPen;
      }
    case SocialAction::Steal: {
      const uint32_t g = w.points.graph[o.point];
      const size_t witnesses = ss.pointCount(g);
      const double riskPen = witnesses>1 ? 0.60 : 0.0;
      const double motive  = (curFood<0.2 && ss.gold[npc]==0 ? 0.85 : 0.20) + 0.12*double(greed) - 0.18*double(honesty);
      return motive - riskPen - walkPen;
      }
    default:
      return -1.0;
    }
  }

} // namespace detail

const RelationSlot* findRelation(const Sim& sim, uint32_t npc, uint32_t otherId) {
  const auto& ss = sim.s.social;
  if(npc>=ss.relOffset.size())
    return nullptr;
  const uint32_t off = ss.relOffset[npc];
  const uint8_t  cnt = ss.relCount[npc];
  for(uint8_t i=0; i<cnt; ++i)
    if(ss.relPool[off+i].otherId==otherId)
      return &ss.relPool[off+i];
  return nullptr;
  }

int8_t relationAffinity(const Sim& sim, uint32_t npc, uint32_t otherId) {
  const auto* r = findRelation(sim,npc,otherId);
  if(!r)
    return 0;
  RelationSlot copy = *r;
  const uint16_t today = sim.s.now<=0 ? uint16_t(0) : uint16_t(sim.s.now/DaySeconds);
  if((copy.roleBits & RelPinned)==0 && today>copy.lastDay+7) {
    const int step = std::min(std::abs(int(copy.aff)),(int(today-copy.lastDay)-7)*2);
    if(copy.aff>0)      copy.aff = int8_t(copy.aff-step);
    else if(copy.aff<0) copy.aff = int8_t(copy.aff+step);
    }
  return copy.aff;
  }

uint8_t relationTrust(const Sim& sim, uint32_t npc, uint32_t otherId) {
  const auto* r = findRelation(sim,npc,otherId);
  return r ? r->trust : uint8_t(128);
  }

static double priceMultiplier(const Sim& sim, uint32_t merchantNpc, bool goods) {
  const auto& cfg = sim.world->config.social;
  auto it = sim.s.social.merchantFood.find(merchantNpc);
  const int32_t stock = it==sim.s.social.merchantFood.end() ? cfg.merchantTargetFood : it->second;
  const double ratio = cfg.merchantTargetFood>0 ? double(stock)/double(cfg.merchantTargetFood) : 1.0;
  if(!goods && !sim.shelfPrices.empty() && it!=sim.s.social.merchantFood.end() &&
     ratio>=0.5 && sim.shelfPrices.at(merchantNpc).surplus(sim.s.now))
    return 0.8;
  if(cfg.strictEconomy)
    return 1.0+0.2*std::clamp(1.0-ratio,-1.0,1.0);
  if(goods)
    return ratio<0.5 ? 1.25 : ratio>1.5 ? 0.85 : 1.0;
  return ratio<0.5 ? 1.5 : ratio>1.5 ? 0.8 : 1.0 + (1.0-ratio)*0.4;
  }

int32_t mealPrice(const Sim& sim, uint32_t merchantNpc) {
  return std::max<int32_t>(1,int32_t(std::lround(sim.world->config.social.baseMealPrice*priceMultiplier(sim,merchantNpc,false))));
  }

int32_t foodPrice(const Sim& sim, uint32_t merchantNpc) {
  return std::max<int32_t>(1,int32_t(std::lround(sim.world->config.social.baseFoodPrice*priceMultiplier(sim,merchantNpc,false))));
  }

int32_t goodsPrice(const Sim& sim, uint32_t merchantNpc) {
  const auto& cfg = sim.world->config.social;
  const auto bid = std::max<int32_t>(1,int32_t(std::lround(cfg.baseGoodsPrice*priceMultiplier(sim,merchantNpc,true))));
  if(!cfg.strictEconomy)
    return bid;
  // One delivery yields two portions. Leave room for the sales levy and inventory risk.
  const auto proceeds = std::min(foodPrice(sim,merchantNpc),2*mealPrice(sim,merchantNpc));
  return std::min(bid,std::max(1,3*proceeds/4));
  }

bool isOnDutyShift(const Sim& sim, uint32_t npc, Time t) {
  const auto& ss = sim.s.social;
  if(npc>=ss.dutyGroupOf.size() || ss.dutyGroupOf[npc]==NoDutyGroup)
    return false;
  const auto& dg = ss.dutyGroups[ss.dutyGroupOf[npc]];
  if(dg.shiftHours==0 || dg.shiftHours>=24)
    return true;
  const uint32_t hour = uint32_t((((t%DaySeconds)+DaySeconds)%DaySeconds)/3600);
  const uint32_t start = (6u + uint32_t(ss.dutyPhase[npc])*uint32_t(dg.shiftHours)) % 24u;
  const uint32_t end   = (start + uint32_t(dg.shiftHours)) % 24u;
  return start<end ? (hour>=start && hour<end) : (hour>=start || hour<end);
  }

uint32_t dutyPartner(const Sim& sim, uint32_t npc) {
  const auto& ss = sim.s.social;
  if(npc>=ss.dutyGroupOf.size() || ss.dutyGroupOf[npc]==NoDutyGroup)
    return NoNpc;
  const auto& dg = ss.dutyGroups[ss.dutyGroupOf[npc]];
  const uint8_t nextPhase = uint8_t((ss.dutyPhase[npc]+1u) % std::max<uint8_t>(1u,uint8_t(24u/std::max<uint8_t>(1u,dg.shiftHours))));
  uint32_t fallback = NoNpc;
  for(uint8_t i=0; i<dg.memberCount; ++i) {
    const uint32_t m = dg.members[i];
    if(m==npc || m>=ss.dutyPhase.size())
      continue;
    if(ss.dutyPhase[m]==nextPhase)
      return m;
    if(fallback==NoNpc)
      fallback = m;
    }
  return fallback;
  }

std::span<const BeliefSlot> beliefsOf(const Sim& sim, uint32_t npc) {
  const auto& ss = sim.s.social;
  if(npc>=ss.beliefBucket.size() || ss.beliefBucket[npc]==NoBeliefBucket)
    return {};
  const auto& bucket = ss.beliefBuckets[ss.beliefBucket[npc]];
  return {bucket.slots.data(),bucket.count};
  }

uint64_t socialRevision(const Sim& sim) noexcept {
  return sim.s.seq + sim.s.social.stats.patchesApplied;
  }

namespace detail {

SocialRole inferSocialRole(const World& w, uint32_t npc) {
  const auto& cfg = w.config.social;
  const auto guild = cfg.guildRoles.find(w.npcs.guild[npc]);
  const auto role = guild==cfg.guildRoles.end() ? SocialRole::Citizen : guild->second;
  if(role==SocialRole::Outlaw) return role;
  if(matchesAny(w.npcs.id[npc],cfg.innkeeperIds)) return SocialRole::Innkeeper;
  if(matchesAny(w.npcs.id[npc],cfg.merchantIds)) return SocialRole::Merchant;
  if(role==SocialRole::Salaried) return role;
  bool producer = role==SocialRole::Producer;
  for(uint32_t k=w.npcs.routineBegin[npc]; k<w.npcs.routineBegin[npc+1]; ++k) {
    const auto st = w.routines.state[k];
    if(st<w.statePost.size() && w.statePost[st]) return SocialRole::Salaried;
    if(st<w.stateNames.size() && matchesAny(w.stateNames[st],cfg.productionStates)) producer = true;
    }
  return producer ? SocialRole::Producer : SocialRole::Citizen;
  }

void sizeSocialGuest(Sim& sim, uint32_t slot) {
  if(!socialEnabled(sim))
    return;
  auto& ss = sim.s.social;
  if(slot<ss.gold.size())
    return;
  const size_t newN = slot+1;
  ss.gold.resize(newN,sim.world->config.social.startGold);
  ss.foodStock.resize(newN,sim.world->config.social.startFood);
  ss.goodsStock.resize(newN,0);
  ss.foodCargo.resize(newN,0);
  ss.mood.resize(newN,0);
  ss.safety.resize(newN,SafetyMax);
  ss.lastActions.resize(newN,{0,0,0});
  ss.dutyFlags.resize(newN,0);
  ss.activeTask.resize(newN,NoTask);
  ss.socialRole.resize(newN,uint8_t(SocialRole::Citizen));
  ss.socialSeq.resize(newN,0);
  ss.pairOf.resize(newN,NoPair);
  ss.dutyGroupOf.resize(newN,NoDutyGroup);
  ss.dutyPhase.resize(newN,0);
  ss.dutyWorkSec.resize(newN,0);
  ss.dutyLastTick.resize(newN,toSimTime(sim.s.now));
  ss.workLastTick.resize(newN,toSimTime(sim.s.now));
  ss.relOffset.resize(newN,0u);
  ss.relCount.resize(newN,uint8_t(0));
  ss.relCap.resize(newN,uint8_t(0));
  ss.beliefBucket.resize(newN,NoBeliefBucket);
  ss.atPointPrev.resize(newN,NoNpc);
  ss.atPointNext.resize(newN,NoNpc);
  ss.atPointBucket.resize(newN,NoPoint);
  }

static void removeFromPoint(SocialState& ss, uint32_t g, uint32_t npc) {
  if(g>=ss.atPointHead.size() || npc>=ss.atPointBucket.size())
    return;
  if(ss.atPointBucket[npc]!=g)
    return;
  const uint32_t tail = ss.atPointTail[g];
  const uint32_t prev = ss.atPointPrev[npc];
  if(npc==tail || tail==NoNpc) {
    // Pop tail (handles sole element and last element).
    if(prev!=NoNpc)
      ss.atPointNext[prev] = NoNpc;
    else
      ss.atPointHead[g] = NoNpc;
    ss.atPointTail[g] = prev;
    } else {
    // Preserve exact std::vector swap-and-pop order: move tail into npc's slot so
    // bounded candidate scans (appendSocialOptions cap 48) select identical resident IDs.
    const uint32_t next = ss.atPointNext[npc];
    if(next==tail) {
      // [..., prev, npc, tail] -> [..., prev, tail]
      ss.atPointPrev[tail] = prev;
      ss.atPointNext[tail] = NoNpc;
      if(prev!=NoNpc)
        ss.atPointNext[prev] = tail;
      else
        ss.atPointHead[g] = tail;
      } else {
      // [..., prev, npc, next, ..., tailPrev, tail] -> [..., prev, tail, next, ..., tailPrev]
      const uint32_t tailPrev = ss.atPointPrev[tail];
      if(tailPrev!=NoNpc)
        ss.atPointNext[tailPrev] = NoNpc;
      ss.atPointTail[g]    = tailPrev;
      ss.atPointPrev[tail] = prev;
      ss.atPointNext[tail] = next;
      if(prev!=NoNpc)
        ss.atPointNext[prev] = tail;
      else
        ss.atPointHead[g] = tail;
      ss.atPointPrev[next] = tail;
      }
    }
  --ss.atPointCount[g];
  ss.atPointPrev[npc]   = NoNpc;
  ss.atPointNext[npc]   = NoNpc;
  ss.atPointBucket[npc] = NoPoint;
  }

static void addToPoint(SocialState& ss, uint32_t g, uint32_t npc) {
  if(g>=ss.atPointHead.size())
    return;
  if(npc>=ss.atPointBucket.size()) {
    const size_t newN = size_t(npc)+1;
    ss.atPointPrev.resize(newN,NoNpc);
    ss.atPointNext.resize(newN,NoNpc);
    ss.atPointBucket.resize(newN,NoPoint);
    }
  if(ss.atPointBucket[npc]!=NoPoint)
    return;
  const uint32_t tail = ss.atPointTail[g];
  ss.atPointPrev[npc]   = tail;
  ss.atPointNext[npc]   = NoNpc;
  ss.atPointBucket[npc] = g;
  if(tail!=NoNpc)
    ss.atPointNext[tail] = npc;
  else
    ss.atPointHead[g] = npc;
  ss.atPointTail[g] = npc;
  ++ss.atPointCount[g];
  }

void rebuildSocialIndex(Sim& sim) {
  if(!socialEnabled(sim))
    return;
  auto& ss = sim.s.social;
  ss.atPointHead.assign(sim.world->points.size(),NoNpc);
  ss.atPointTail.assign(sim.world->points.size(),NoNpc);
  ss.atPointCount.assign(sim.world->points.size(),0u);
  ss.atPointPrev.assign(sim.s.place.size(),NoNpc);
  ss.atPointNext.assign(sim.s.place.size(),NoNpc);
  ss.atPointBucket.assign(sim.s.place.size(),NoPoint);
  for(uint32_t i=0; i<sim.s.place.size(); ++i) {
    if((sim.s.flags[i] & (Dead | Absent))!=0 || (i>=sim.world->npcs.size() && !isGuestActive(sim,i)))
      continue;
    if(sim.s.place[i]<sim.world->points.size())
      addToPoint(ss,sim.world->points.graph[sim.s.place[i]],i);
    }
  }

void socialOnPlaceChange(Sim& sim, uint32_t npc, uint32_t oldPoint, uint32_t newPoint) {
  if(!socialEnabled(sim))
    return;
  auto& ss = sim.s.social;
  const auto& w = *sim.world;
  const uint32_t oldG = oldPoint<w.points.size() ? w.points.graph[oldPoint] : NoPoint;
  const uint32_t newG = newPoint<w.points.size() ? w.points.graph[newPoint] : NoPoint;
  if(oldG==newG)
    return;
  if(oldG!=NoPoint)
    removeFromPoint(ss,oldG,npc);
  if(newG!=NoPoint)
    addToPoint(ss,newG,npc);
  }

bool consumesMeal(const World& w, uint16_t kind) {
  if(w.socialIdx.ready && kind<w.socialIdx.objectKindFlags.size())
    return (w.socialIdx.objectKindFlags[kind] & World::SocialIndices::ObjConsumesMeal)!=0;
  return consumesMealStock(w.config.objectKinds.id[kind]);
  }

bool socialAllowsObjectOption(const Sim& sim, uint32_t npc, const Option& o) {
  if(!socialEnabled(sim) || o.kind==NoKind)
    return true;
  const auto& w = *sim.world;
  const auto& ss = sim.s.social;
  if(w.socialIdx.ready && o.kind<w.socialIdx.objectKindFlags.size()) {
    const uint8_t flags = w.socialIdx.objectKindFlags[o.kind];
    if(flags==0u)
      return true;
    // Paired social only: block empty-point standalone smalltalk so NPCs socialize with people!
    if(w.config.social.pairedSocialOnly && (flags & World::SocialIndices::ObjSmalltalk)!=0)
      return false;
    // Eating at home consumes food_stock: mask out if empty so NPCs buy food / work / ask help!
    if((flags & World::SocialIndices::ObjConsumesMeal)!=0 && npc<ss.foodStock.size() && !ss.hasRation(npc))
      return false;
    // Eating at tavern via raw object masked if a live Innkeeper/Merchant trade is available (use TradeBuyMeal).
    if((flags & World::SocialIndices::ObjEatTavern)!=0 && !ss.merchantFood.empty())
      return false;
    return true;
    }
  const auto& kindId = w.config.objectKinds.id[o.kind];
  // Paired social only: block empty-point standalone smalltalk so NPCs socialize with people!
  if(w.config.social.pairedSocialOnly && kindId=="smalltalk")
    return false;
  // Eating at home consumes food_stock: mask out if empty so NPCs buy food / work / ask help!
  if(consumesMeal(w,o.kind) && npc<ss.foodStock.size() && !ss.hasRation(npc))
    return false;
  // Eating at tavern via raw object masked if a live Innkeeper/Merchant trade is available (use TradeBuyMeal).
  if(kindId=="eat_tavern" && !ss.merchantFood.empty())
    return false;
  return true;
  }

} // namespace detail

} // namespace Society
