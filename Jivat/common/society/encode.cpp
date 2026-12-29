// Observation tensors shared by the society simulator and its policies.
#include "core.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>

namespace Society {
namespace {

constexpr std::array OwnNames = {
  "time.sin", "time.cos", "dt_log1p_min", "moving", "activity.chosen",
  "activity.elapsed_minutes", "activity.remaining_minutes", "routine.anchor",
  "routine.time_limited", "routine.remaining_minutes", "place.outdoors",
  "place.freepoint", "place.object"
  };

constexpr std::array NeedNames = {"level", "active", "decay_per_hour", "rate_per_hour"};

constexpr std::array SocialSelfNames = {
  "social.gold", "social.food_stock", "social.goods_stock", "social.food_cargo",
  "social.mood", "social.safety", "social.can_afford_meal",
  "social.home.has_partner", "social.home.food", "social.home.gold",
  "social.own_shop.is_merchant", "social.own_shop.food", "social.own_shop.reserve",
  "social.duty.has_group", "social.duty.on_shift", "social.duty.work_hours", "social.duty.handoff_due",
  "social.contract.private_job", "social.contract.supply_order",
  "social.contract.consignment_own", "social.contract.active_task",
  "social.proposal.pending", "social.proposal.action",
  "social.proposal.gold_norm", "social.proposal.food_norm",
  "social.last_action.0", "social.last_action.1", "social.last_action.2"
  };

constexpr std::array SocialCtxNames = {
  "ctx.crowd_near", "ctx.acquaintances_near", "ctx.guards_near",
  "ctx.merchants_near", "ctx.witnesses_near", "ctx.local_threat"
  };

constexpr std::array OptionNames = {
  "type.routine", "type.object", "type.point", "travel_minutes", "return_minutes", "return_beyond_reach",
  "access.public", "access.own", "access.guild", "access.other", "capacity", "holders", "free_slots",
  "duration_minutes", "current"
  };

constexpr std::array SocialRelNames = {
  "social.rel.fam", "social.rel.aff", "social.rel.trust", "social.rel.debt",
  "social.rel.pinned_or_house", "social.rel.shift_partner", "social.target.public_role"
  };

constexpr std::array SocialTermNames = {
  "social.gold_delta", "social.food_delta", "social.goods_delta",
  "social.term.contract", "social.term.trade_flag", "social.term.proposal_kind"
  };

constexpr std::array SocialMetaNames = {
  "social.belief.kind", "social.belief.source", "social.belief.strength",
  "social.belief.age_days", "social.belief.told_count",
  "social.task.kind", "social.task.urgency"
  };

float minutes(Time seconds) {
  return float(double(seconds)/60.0);
  }

float perHour(double perSecond) {
  return float(perSecond*3600.0);
  }

constexpr size_t SocialSelfSlots   = SocialSelfNames.size(); // 28
constexpr size_t CtxBaseSlots      = 1;                      // ctx.night
constexpr size_t SocialCtxSlots    = SocialCtxNames.size();  // 6
constexpr size_t SocialActionSlots = 21;                     // SocialAction::None (0) .. RespondDecline (20)
constexpr size_t SocialOptionSlots =
  1 + SocialActionSlots + SocialRelNames.size() + SocialTermNames.size() + SocialMetaNames.size(); // 42
constexpr uint32_t MaxCtxScan      = 48;

static_assert(SocialSelfSlots == 28);
static_assert(SocialCtxSlots == 6);
static_assert(SocialOptionSlots == 42);

size_t selfWidth(const World& w) {
  return OwnNames.size()+needCount(w)*NeedNames.size()+w.config.objectKinds.size()+
         (w.config.social.enabled ? SocialSelfSlots : 0);
  }

size_t ctxWidth(const World& w) {
  return CtxBaseSlots+(w.config.social.enabled ? SocialCtxSlots : 0);
  }

size_t personaWidth(const World& w) {
  return w.config.scales.size();
  }

size_t ownWidth(const World& w) {
  return selfWidth(w)+ctxWidth(w)+personaWidth(w);
  }

size_t optionWidth(const World& w) {
  return OptionNames.size()+needCount(w)+w.config.objectKinds.size()+
         (w.config.social.enabled ? SocialOptionSlots : 0);
  }

Time routineRemaining(const Sim& sim, uint32_t npc, bool& limited) {
  if(npc>=sim.world->npcs.size()) {
    limited = false;
    return 0;
    }
  Time next = 0;
  entryAt(*sim.world,npc,sim.s.now,&next);
  limited = next!=std::numeric_limits<Time>::max();
  return limited ? next-sim.s.now : 0;
  }

bool anchored(const Sim& sim, uint32_t npc) {
  const auto& w = *sim.world;
  if(npc>=w.npcs.size() || sim.s.entry[npc]==NoEntry)
    return false;
  const auto state = detail::entryState(sim,npc,sim.s.entry[npc]);
  const auto row = state==NoState ? NoState : w.stateRow[state];
  return row!=NoState && w.config.states.kind[row]==uint8_t(StateKind::Anchor);
  }

void encodeOwn(const Sim& sim, uint32_t npc, Time routineLeft, bool routineLimited,
               float timeSin, float timeCos, float* out) {
  const auto& w = *sim.world;
  const auto& c = w.config;
  const auto& s = sim.s;
  const Mode mode = Mode(s.mode[npc]);
  const bool chosen = mode==Mode::Chosen;
  const auto* act = chosen ? chosenActivity(s,npc) : nullptr;
  const bool moving = detail::moving(s,npc);
  const bool activityStarted = act!=nullptr && act->begin>=0;
  const bool socialAct = act!=nullptr && OptionType(act->type)==OptionType::Social;
  const uint16_t kind = act!=nullptr ? (socialAct ? NoKind : act->kind)
                      : (npc<s.routineKind.size() ? s.routineKind[npc] : NoKind);
  const Time elapsed = activityStarted ? s.now-act->begin
                     : mode==Mode::Routine && s.state[npc]!=NoState ? s.now-s.stateStart[npc] : 0;
  const Time actEnd = (act!=nullptr && act->end!=NeverSimTime) ? Time(act->end)
                    : (act!=nullptr && act->minEnd!=NeverSimTime) ? Time(act->minEnd)
                    : s.now;
  const Time left = activityStarted ? std::max(Time(0),actEnd-s.now)
                  : (chosen && !socialAct && kind!=NoKind && kind<c.objectKinds.size())
                    ? Time(c.objectKinds.minutes[kind])*60
                  : socialAct ? Time(15*60) : 0;
  const uint32_t point = moving ? NoPoint : s.place[npc];
  const uint32_t routineTarget = npc<s.routineTarget.size() ? s.routineTarget[npc] : NoObject;
  const bool atObject = activityStarted ? act->object!=NoObject
                      : routineTarget!=NoObject && !targetIsPoint(routineTarget);
  const float dtLog1pMin =
    (npc<s.lastDecisionAt.size() && s.lastDecisionAt[npc]!=NoSimTime)
    ? std::log1p(std::max(0.0f,float(double(s.now-s.lastDecisionAt[npc])/60.0)))
    : 0.0f;
  const std::array fixed = {
    timeSin, timeCos, dtLog1pMin, float(moving), float(chosen), minutes(elapsed), minutes(left),
    float(anchored(sim,npc)), float(routineLimited), minutes(routineLeft),
    float(point<w.pointOutdoors.size() && w.pointOutdoors[point]!=0),
    float(point<w.points.free.size() && w.points.free[point]!=0),
    float(!moving && atObject)
    };
  static_assert(fixed.size()==OwnNames.size());
  out = std::copy(fixed.begin(),fixed.end(),out);
  const size_t needs = needCount(w);
  for(size_t k=0; k<needs; ++k) {
    bool active = false;
    if(npc<w.npcs.size()) {
      active = w.needActive.empty() || w.needActive[size_t(npc)*needs+k]!=0;
      } else {
      const size_t guestIdx = size_t(npc)-w.npcs.size();
      active = guestIdx<s.guests.size() && k<8 && (s.guests[guestIdx].needMask & (1u<<k))!=0;
      }
    const std::array values = {
      float(needLevel(sim,npc,k)),
      float(active),
      perHour(needDecay(sim,npc,k)),
      perHour(needRate(sim,npc,k))
      };
    static_assert(values.size()==NeedNames.size());
    out = std::copy(values.begin(),values.end(),out);
    }
  if(kind!=NoKind && kind<c.objectKinds.size())
    out[kind] = 1.0f;
  out += c.objectKinds.size();

  if(c.social.enabled) {
    const auto& ss = s.social;
    if(npc<ss.gold.size()) {
      out[0] = std::log1p(float(std::max<int32_t>(0,ss.gold[npc])));
      out[1] = float(ss.foodStock[npc])*0.25f;
      out[2] = float(ss.goodsStock[npc])*0.25f;
      out[3] = float(ss.foodCargo[npc])*0.25f;
      out[4] = float(ss.mood[npc])/10000.0f;
      out[5] = float(ss.safety[npc])/10000.0f;
      out[6] = ss.mealFunds(npc)>=c.social.baseMealPrice ? 1.0f : 0.0f;
      } else {
      out[5] = 1.0f;
      }
    const Home* pool = ss.pool(npc);
    if(pool!=nullptr) {
      out[7] = 1.0f;
      out[8] = float(pool->food)*0.25f;
      out[9] = std::log1p(float(std::max<int32_t>(0,pool->gold)));
      }
    const bool isShop = npc<ss.socialRole.size() &&
                        (SocialRole(ss.socialRole[npc])==SocialRole::Merchant ||
                         SocialRole(ss.socialRole[npc])==SocialRole::Innkeeper);
    if(isShop) {
      out[10] = 1.0f;
      if(const auto mfIt = ss.merchantFood.find(npc); mfIt!=ss.merchantFood.end())
        out[11] = float(mfIt->second)/float(std::max<int32_t>(1,c.social.merchantTargetFood));
      if(const auto supIt = ss.supply.find(npc); supIt!=ss.supply.end()) {
        out[12] = float(supIt->second.reserve)*0.25f;
        if(supIt->second.remaining>0)
          out[18] = float(supIt->second.remaining)/2.0f;
        }
      }
    if(npc<ss.dutyGroupOf.size() && ss.dutyGroupOf[npc]!=NoDutyGroup)
      out[13] = 1.0f;
    out[14] = isOnDutyShift(sim,npc,s.now) ? 1.0f : 0.0f;
    if(npc<ss.dutyWorkSec.size())
      out[15] = float(double(ss.dutyWorkSec[npc])/3600.0);
    if(npc<ss.dutyFlags.size() && (ss.dutyFlags[npc] & DutyHandoffDue)!=0)
      out[16] = 1.0f;
    if(const auto pjIt = ss.privateJobs.find(npc); pjIt!=ss.privateJobs.end())
      out[17] = pjIt->second.harvested ? 1.0f : 0.5f;
    bool hasConsign = isShop && ss.consignments.contains(npc);
    if(!hasConsign) {
      for(const auto& [shopId,lot]:ss.consignments) {
        (void)shopId;
        if(lot.owner==npc) {
          hasConsign = true;
          break;
          }
        }
      }
    out[19] = hasConsign ? 1.0f : 0.0f;
    if(npc<ss.activeTask.size() && ss.activeTask[npc]!=NoTask && ss.activeTask[npc]<ss.tasks.size())
      out[20] = 1.0f;
    if(const auto propIt = ss.proposals.find(npc); propIt!=ss.proposals.end()) {
      out[21] = 1.0f;
      out[22] = float(uint8_t(propIt->second.action))/20.0f;
      out[23] = float(propIt->second.goldAmount)/50.0f;
      out[24] = float(propIt->second.foodAmount)*0.25f;
      }
    if(npc<ss.lastActions.size()) {
      out[25] = float(ss.lastActions[npc][0])/20.0f;
      out[26] = float(ss.lastActions[npc][1])/20.0f;
      out[27] = float(ss.lastActions[npc][2])/20.0f;
      }
    out += SocialSelfSlots;
    }

  // x_ctx
  out[0] = timeCos<0.0f ? 1.0f : 0.0f;
  if(c.social.enabled) {
    const auto& ss = s.social;
    const uint32_t ctxPt = npc<s.place.size() ? s.place[npc] : NoPoint;
    if(ctxPt<w.points.size()) {
      const uint32_t originG = w.points.graph[ctxPt];
      out[1] = float(std::min<uint32_t>(ss.pointCount(originG),16u))/16.0f;
      uint32_t scanned = 0;
      uint32_t acq = 0, guards = 0, merch = 0, witnesses = 0;
      ss.forEachAtPoint(originG,[&](uint32_t other) {
        if(scanned>=MaxCtxScan)
          return false;
        ++scanned;
        if(other>=s.place.size() || (s.flags[other] & (Dead | Absent))!=0)
          return true;
        const bool human = other<w.npcs.size()
                           ? (w.npcs.person[other]!=0 && w.npcNeeds[other]!=0)
                           : isGuestActive(sim,other);
        if(!human)
          return true;
        if(other!=npc && findRelation(sim,npc,detail::residentIdOf(sim,other))!=nullptr)
          ++acq;
        if(other<ss.dutyGroupOf.size() && ss.dutyGroupOf[other]!=NoDutyGroup)
          ++guards;
        const uint16_t st = s.state[other];
        const uint16_t srow = st==NoState ? NoState : w.stateRow[st];
        const bool asleep = srow!=NoState && c.states.asleep[srow]!=0;
        if(!asleep) {
          if(other<ss.socialRole.size()) {
            const auto role = SocialRole(ss.socialRole[other]);
            if(role==SocialRole::Merchant || role==SocialRole::Innkeeper)
              ++merch;
            }
          if(other!=npc)
            ++witnesses;
          }
        return true;
        });
      out[2] = float(std::min<uint32_t>(acq,8u))/8.0f;
      out[3] = float(std::min<uint32_t>(guards,4u))/4.0f;
      out[4] = float(std::min<uint32_t>(merch,4u))/4.0f;
      out[5] = float(std::min<uint32_t>(witnesses,8u))/8.0f;
      const uint32_t nowMin = s.now<=0 ? 0u : uint32_t(s.now/60);
      bool threat = false;
      for(const auto& b:beliefsOf(sim,npc)) {
        const auto bk = BeliefKind(b.kind);
        if(bk!=BeliefKind::ThreatAtPlace && bk!=BeliefKind::Assault && bk!=BeliefKind::Murder)
          continue;
        if(b.object!=ctxPt && b.object!=originG)
          continue;
        const uint32_t ttlMin = uint32_t(beliefIsMajor(bk) ? c.social.majorTtlDays : c.social.gossipTtlDays)*24u*60u;
        const bool expired = nowMin>b.timeMin && (nowMin-b.timeMin)>ttlMin;
        if(!expired) {
          threat = true;
          break;
          }
        }
      out[6] = threat ? 1.0f : 0.0f;
      }
    out += 1+SocialCtxSlots;
    } else {
    out += CtxBaseSlots;
    }

  // x_persona
  const size_t traits = c.scales.size();
  for(size_t k=0; k<traits; ++k)
    *out++ = (npc<w.npcs.size() && traits>0)
             ? float(int(w.npcScale[size_t(npc)*traits+k])-c.middle)*0.5f
             : 0.0f;
  }

void encodeOption(const Sim& sim, uint32_t npc, const Option& o, Time routineLeft, float* out) {
  const auto& w = *sim.world;
  const auto& s = sim.s;
  const auto& kinds = w.config.objectKinds;
  const bool routine = o.type==OptionType::Routine;
  const bool chosen = Mode(s.mode[npc])==Mode::Chosen;
  const auto* act = chosen ? chosenActivity(s,npc) : nullptr;
  uint32_t pendTgt = NoNpc;
  if(o.type==OptionType::Social)
    if(const auto it = s.social.pendingTarget.find(npc); it!=s.social.pendingTarget.end())
      pendTgt = uint32_t(it->second & 0xFFFFFFFFu);
  const bool current = routine ? !chosen
                     : act!=nullptr && OptionType(act->type)==o.type &&
                       (o.type==OptionType::Social
                        ? (act->kind==uint16_t(o.socialAction) && pendTgt==o.targetNpc)
                        : (act->kind==o.kind && act->point==o.point && act->object==o.object));
  const bool farBack = o.back==FarBack;
  const uint32_t capacity = (routine || o.kind==NoKind || o.kind>=kinds.size()) ? 0 : kinds.capacity[o.kind];
  const uint32_t free = capacity>o.use ? capacity-o.use : 0;
  const Time optActEnd = (act!=nullptr && act->end!=NeverSimTime) ? Time(act->end)
                       : (act!=nullptr && act->minEnd!=NeverSimTime) ? Time(act->minEnd)
                       : s.now;
  const float duration = routine ? minutes(routineLeft)
                       : current && act->begin>=0 ? minutes(std::max(Time(0),optActEnd-s.now))
                       : (o.kind==NoKind || o.kind>=kinds.size()) ? 20.0f
                       : float(kinds.minutes[o.kind]);
  const std::array fixed = {
    float(routine), float(o.type==OptionType::Object), float(o.type==OptionType::Point),
    minutes(o.travel), farBack ? 0.0f : minutes(o.back), float(farBack),
    float(o.access==Access::Public), float(o.access==Access::Own),
    float(o.access==Access::Guild), float(o.access==Access::Other),
    float(capacity), float(o.use), float(free), duration, float(current)
    };
  static_assert(fixed.size()==OptionNames.size());
  out = std::copy(fixed.begin(),fixed.end(),out);
  // The end state of the routine is what it does at its point (going to bed becomes sleep).
  uint16_t state = o.state;
  if(routine && state!=NoState && w.followState[state]!=NoState)
    state = w.followState[state];
  const uint16_t stateRow = state==NoState ? NoState : w.stateRow[state];
  const size_t needs = needCount(w);
  for(size_t k=0; k<needs; ++k)
    *out++ = stateRow==NoState ? 0.0f : perHour(w.config.states.fill[size_t(stateRow)*needs+k]);
  if(o.kind!=NoKind && o.kind<kinds.size())
    out[o.kind] = 1.0f;
  if(w.config.social.enabled && o.type==OptionType::Social) {
    float* soc = out+kinds.size();
    const auto& ss = s.social;
    soc[0] = 1.0f;
    if(size_t(o.socialAction)<SocialActionSlots)
      soc[1+size_t(o.socialAction)] = 1.0f;
    const size_t relBase = 1+SocialActionSlots;
    const uint32_t tgt = o.targetNpc;
    if(tgt<s.place.size()) {
      const uint32_t otherId = detail::residentIdOf(sim,tgt);
      const auto* rel = findRelation(sim,npc,otherId);
      soc[relBase+0] = rel ? float(rel->fam)/255.0f : 0.0f;
      soc[relBase+1] = float(relationAffinity(sim,npc,otherId))/127.0f;
      soc[relBase+2] = rel ? float(rel->trust)/255.0f : 0.5f;
      soc[relBase+3] = rel ? std::clamp(float(rel->debt),-100.0f,100.0f)/100.0f : 0.0f;
      soc[relBase+4] = (rel && (rel->roleBits & (RelPinned | RelHousehold))!=0) ? 1.0f : 0.0f;
      soc[relBase+5] = (rel && (rel->roleBits & RelShiftPartner)!=0) ? 1.0f : 0.0f;
      if(tgt<ss.gold.size()) {
        const auto role = SocialRole(ss.socialRole[tgt]);
        if(role==SocialRole::Merchant || role==SocialRole::Innkeeper)
          soc[relBase+6] = 0.5f;
        else if(isOnDutyShift(sim,tgt,s.now))
          soc[relBase+6] = 1.0f;
        }
      } else {
      soc[relBase+2] = 0.5f;
      }

    const size_t termBase = relBase+SocialRelNames.size();
    soc[termBase+0] = float(o.goldDelta)/50.0f;
    soc[termBase+1] = float(o.foodDelta)*0.25f;
    soc[termBase+2] = (o.socialAction==SocialAction::TradeSellGoods &&
                       o.payloadSlot<HireBase && o.payloadSlot!=Reclaim) ? -0.5f : 0.0f;
    soc[termBase+3] =
      (o.socialAction==SocialAction::TradeSellGoods &&
       (o.payloadSlot==DeliverJob || (o.payloadSlot>=HireBase && o.payloadSlot<=HireMax))) ? 1.0f :
      (o.socialAction==SocialAction::TaskWork || o.socialAction==SocialAction::TaskDelegate) ? 0.5f : 0.0f;
    float tradeFlag = 0.0f;
    if(o.socialAction==SocialAction::TradeSellGoods) {
      if(o.payloadSlot==Reclaim)
        tradeFlag = 0.75f;
      else if(o.payloadSlot<DeliverJob && (o.payloadSlot & Consign)!=0)
        tradeFlag = 0.5f;
      else if(o.payloadSlot<DeliverJob && (o.payloadSlot & ToolLot)!=0)
        tradeFlag = 0.25f;
      } else if(o.socialAction==SocialAction::TradeBuyFood) {
      if(o.payloadSlot==BuyConsigned || o.payloadSlot==PeerBid || o.payloadSlot==PeerDiscount ||
         o.payloadSlot==PeerCounter || o.payloadSlot==PeerBarter)
        tradeFlag = 1.0f;
      }
    soc[termBase+4] = tradeFlag;
    if(o.socialAction==SocialAction::RespondAccept || o.socialAction==SocialAction::RespondDecline)
      if(const auto propIt = ss.proposals.find(npc); propIt!=ss.proposals.end())
        soc[termBase+5] = float(uint8_t(propIt->second.action))/20.0f;

    const size_t metaBase = termBase+SocialTermNames.size();
    if(o.socialAction==SocialAction::Gossip || o.socialAction==SocialAction::SafetyAlertGuard) {
      const auto beliefs = beliefsOf(sim,npc);
      if(o.payloadSlot<beliefs.size()) {
        const auto& b = beliefs[o.payloadSlot];
        const uint32_t nowMin = s.now<=0 ? 0u : uint32_t(s.now/60);
        const int64_t ageMin = std::max<int64_t>(0,int64_t(nowMin)-int64_t(b.timeMin));
        soc[metaBase+0] = float(b.kind)/13.0f;
        soc[metaBase+1] = float(b.source)/3.0f;
        soc[metaBase+2] = float(b.strength)/255.0f;
        soc[metaBase+3] = std::clamp(float(double(ageMin)/1440.0),0.0f,14.0f)/14.0f;
        soc[metaBase+4] = float(beliefToldCount(b))/3.0f;
        }
      }
    uint32_t tid = NoTask;
    if(o.socialAction==SocialAction::TaskWork || o.socialAction==SocialAction::TaskDelegate) {
      if(npc<ss.activeTask.size())
        tid = ss.activeTask[npc];
      } else if(o.socialAction==SocialAction::RespondAccept) {
      if(const auto propIt = ss.proposals.find(npc); propIt!=ss.proposals.end())
        tid = propIt->second.taskId;
      }
    if(tid<ss.tasks.size()) {
      const auto& t = ss.tasks[tid];
      const int64_t remSec = std::max<int64_t>(0,int64_t(t.deadline)-int64_t(s.now));
      soc[metaBase+5] = float(int(t.kind)+1)/5.0f;
      soc[metaBase+6] = 1.0f-std::clamp(float(double(remSec)/double(DaySeconds)),0.0f,1.0f);
      }
    }
  }

}

FeatureLayout featureLayout(const World& w) {
  FeatureLayout layout;
  layout.stride = w.config.decisions.menu;
  layout.own.reserve(ownWidth(w));
  layout.options.reserve(optionWidth(w));
  layout.own.assign(OwnNames.begin(),OwnNames.end());
  layout.options.assign(OptionNames.begin(),OptionNames.end());
  for(const auto& id:w.config.needs.id) {
    for(const auto suffix:NeedNames)
      layout.own.push_back("need."+id+"."+suffix);
    layout.options.push_back("fill."+id+".per_hour");
    }
  for(const auto& id:w.config.objectKinds.id) {
    layout.own.push_back("activity.kind."+id);
    layout.options.push_back("kind."+id);
    }
  if(w.config.social.enabled) {
    for(const auto name:SocialSelfNames)
      layout.own.push_back(name);
    }
  layout.selfDim = layout.own.size();
  layout.own.push_back("ctx.night");
  if(w.config.social.enabled) {
    for(const auto name:SocialCtxNames)
      layout.own.push_back(name);
    }
  layout.ctxDim = layout.own.size()-layout.selfDim;
  for(const auto& scale:w.config.scales)
    layout.own.push_back("trait."+scale);
  layout.personaDim = layout.own.size()-layout.selfDim-layout.ctxDim;
  if(w.config.social.enabled) {
    layout.options.push_back("social.is_social");
    for(size_t k=0; k<SocialActionSlots; ++k)
      layout.options.push_back("social.action."+std::to_string(k));
    for(const auto name:SocialRelNames)
      layout.options.push_back(name);
    for(const auto name:SocialTermNames)
      layout.options.push_back(name);
    for(const auto name:SocialMetaNames)
      layout.options.push_back(name);
    }
  return layout;
  }

void encode(const Sim& sim, DecisionBatch& b) {
  const auto& w = *sim.world;
  const size_t F = ownWidth(w), C = optionWidth(w);
  const size_t ownNeed = b.size()*F;
  b.own.resize(ownNeed);
  std::fill(b.own.begin(),b.own.end(),0.0f);
  const size_t optNeed = b.size()*b.stride*C;
  b.options.resize(optNeed);
  std::fill(b.options.begin(),b.options.end(),0.0f);
  if(b.size()==0)
    return;
  const double angle = double(sim.s.now%DaySeconds)*(2.0*std::numbers::pi/double(DaySeconds));
  const float timeSin = float(std::sin(angle)), timeCos = float(std::cos(angle));
  for(size_t r=0; r<b.size(); ++r) {
    const uint32_t npc = b.npc[r];
    bool routineLimited = false;
    const Time routineLeft = routineRemaining(sim,npc,routineLimited);
    encodeOwn(sim,npc,routineLeft,routineLimited,timeSin,timeCos,b.own.data()+r*F);
    const size_t row = r*b.stride;
    for(size_t j=0; j<b.count[r]; ++j)
      encodeOption(sim,npc,b.menu[row+j],routineLeft,b.options.data()+(row+j)*C);
    }
  }

}
