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

inline uint32_t residentIdOf(const Sim& sim, uint32_t npc) noexcept {
  if(npc<sim.world->npcs.size())
    return npc;
  return sim.s.guests[npc-sim.world->npcs.size()].residentId;
  }

} // namespace

double scoreSocialOption(const Sim& sim, uint32_t npc, const Option& o, const double* levels, size_t nNeeds) {
  const auto& w   = *sim.world;
  const auto& ss  = sim.s.social;
  const auto& d   = w.config.decisions;
  const int greed     = traitScale(w,npc,"greed")     - w.config.middle; // -2..+2
  const int honesty   = traitScale(w,npc,"honesty")   - w.config.middle;
  const int courage   = traitScale(w,npc,"courage")   - w.config.middle;
  const int talk      = traitScale(w,npc,"talk")      - w.config.middle;
  const int pushy     = traitScale(w,npc,"pushy")     - w.config.middle;
  const int strangers = traitScale(w,npc,"strangers") - w.config.middle;

  const size_t foodIdx    = findNeedIndex(w,"food");
  const size_t socialIdx  = findNeedIndex(w,"social");
  const size_t leisureIdx = findNeedIndex(w,"leisure");
  const size_t safetyIdx  = findNeedIndex(w,"safety");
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
      double s = 0.08 + 0.65*aff + 0.10*fam + 0.08*double(talk) + 0.08*double(strangers)*(1.0-fam);
      if(helpsFood)      s += 0.90*(1.0-curFood) + (ss.foodStock[npc]==0 ? 0.35 : 0.0);
      else if(helpsCoin) s += 0.45 + (ss.gold[npc]<15 ? 0.35 : 0.0);
      else if(isHandoff) s += 0.55;
      else {
        s += 0.40*(1.0-curSocial);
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
      const double personBonus = 0.16*aff + 0.06*fam + 0.05*double(talk) + 0.06*double(strangers)*(1.0-fam);
      return needGain + groupBonus + personBonus - (prevChat ? 0.18 : 0.0) - walkPen;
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
      const double base = -0.06 + freshBonus + 0.06*double(talk) + 0.04*double(pushy) + 0.08*aff + 0.30*(1.0-curSocial);
      return base - repPen - walkPen;
      }
    case SocialAction::TradeBuyMeal: {
      const double hunger = std::pow(1.0-curFood,2.0)*1.35 + (1.0-curLeisure)*0.12 - 0.06;
      const double priceRatio = double(-o.goldDelta)/double(std::max<int32_t>(1,ss.gold[npc]));
      const double greedPen = (0.08+0.04*double(greed))*priceRatio;
      return hunger - greedPen - repPen - walkPen;
      }
    case SocialAction::TradeBuyFood: {
      const double lowStock = ss.foodStock[npc]==0 ? 0.42 : ss.foodStock[npc]==1 ? 0.14 : -0.10;
      return lowStock + (1.0-curFood)*0.25 - 0.03*double(greed) - repPen - walkPen;
      }
    case SocialAction::TradeSellGoods: {
      const double needGold = ss.gold[npc]<20 ? 0.45 : ss.goodsStock[npc]>=2 ? 0.24 : 0.02;
      return needGold + 0.05*double(greed) + 0.04*double(ss.goodsStock[npc]) - repPen - walkPen;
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
      const size_t witnesses = g<ss.atPoint.size() ? ss.atPoint[g].size() : 0;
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

int32_t mealPrice(const Sim& sim, uint32_t merchantNpc) {
  const auto& cfg = sim.world->config.social;
  auto it = sim.s.social.merchantFood.find(merchantNpc);
  const int32_t stock = it==sim.s.social.merchantFood.end() ? cfg.merchantTargetFood : it->second;
  const double ratio = cfg.merchantTargetFood>0 ? double(stock)/double(cfg.merchantTargetFood) : 1.0;
  const double mult = ratio<0.5 ? 1.5 : ratio>1.5 ? 0.8 : 1.0 + (1.0-ratio)*0.4;
  return std::max<int32_t>(1,int32_t(std::lround(double(cfg.baseMealPrice)*mult)));
  }

int32_t foodPrice(const Sim& sim, uint32_t merchantNpc) {
  const auto& cfg = sim.world->config.social;
  auto it = sim.s.social.merchantFood.find(merchantNpc);
  const int32_t stock = it==sim.s.social.merchantFood.end() ? cfg.merchantTargetFood : it->second;
  const double ratio = cfg.merchantTargetFood>0 ? double(stock)/double(cfg.merchantTargetFood) : 1.0;
  const double mult = ratio<0.5 ? 1.5 : ratio>1.5 ? 0.8 : 1.0 + (1.0-ratio)*0.4;
  return std::max<int32_t>(1,int32_t(std::lround(double(cfg.baseFoodPrice)*mult)));
  }

int32_t goodsPrice(const Sim& sim, uint32_t merchantNpc) {
  const auto& cfg = sim.world->config.social;
  auto it = sim.s.social.merchantFood.find(merchantNpc);
  const int32_t stock = it==sim.s.social.merchantFood.end() ? cfg.merchantTargetFood : it->second;
  const double ratio = cfg.merchantTargetFood>0 ? double(stock)/double(cfg.merchantTargetFood) : 1.0;
  const double mult = ratio<0.5 ? 1.25 : ratio>1.5 ? 0.85 : 1.0;
  return std::max<int32_t>(1,int32_t(std::lround(double(cfg.baseGoodsPrice)*mult)));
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

static bool hasSubstr(std::string_view hay, std::string_view needle) noexcept {
  return hay.find(needle)!=std::string_view::npos;
  }

SocialRole inferSocialRole(const World& w, uint32_t npc) {
  const uint32_t g = w.npcs.guild[npc];
  if(g==9 || g==10 || g==11 || g==13)
    return SocialRole::Outlaw;
  const auto& id = w.npcs.id[npc];
  if(hasSubstr(id,"WIRT") || hasSubstr(id,"CARDIF") || hasSubstr(id,"CORAGON") ||
     hasSubstr(id,"ORLAN") || hasSubstr(id,"THEKLA"))
    return SocialRole::Innkeeper;
  if(hasSubstr(id,"HAENDLER") || hasSubstr(id,"HALT") || hasSubstr(id,"ZURIS") ||
     hasSubstr(id,"HAAKON") || hasSubstr(id,"JORGEN") || hasSubstr(id,"MATTEO") ||
     hasSubstr(id,"BOSPER") || hasSubstr(id,"CONSTANTINO") || hasSubstr(id,"HARAD") ||
     hasSubstr(id,"BRAHIM") || hasSubstr(id,"BALTRAM") || hasSubstr(id,"CANTHAR") ||
     hasSubstr(id,"SARAH") || hasSubstr(id,"JORA") || hasSubstr(id,"SALANDRIL") ||
     hasSubstr(id,"GORAX") || hasSubstr(id,"ELENA") || hasSubstr(id,"KHALED"))
    return SocialRole::Merchant;

  bool hasGuard = false, hasWork = false, hasCook = false;
  for(uint32_t k=w.npcs.routineBegin[npc]; k<w.npcs.routineBegin[npc+1]; ++k) {
    const auto st = w.routines.state[k];
    if(st<w.statePost.size() && w.statePost[st])
      hasGuard = true;
    const auto& sname = w.stateNames[st];
    if(hasSubstr(sname,"COOK") || hasSubstr(sname,"ROAST"))
      hasCook = true;
    if(hasSubstr(sname,"SMITH") || hasSubstr(sname,"PICK") || hasSubstr(sname,"RAKE") ||
       hasSubstr(sname,"SAW") || hasSubstr(sname,"HERB") || hasSubstr(sname,"ALCHEMY") ||
       hasSubstr(sname,"REPAIR") || hasSubstr(sname,"SWEEP"))
      hasWork = true;
    }
  if(hasGuard || g==1 || g==2 || g==4 || g==5 || g==7 || g==14)
    return SocialRole::Salaried;
  if(hasWork || hasCook || g==8)
    return SocialRole::Producer;
  return SocialRole::Citizen;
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
  const uint32_t off = uint32_t(ss.relPool.size());
  ss.relOffset.resize(newN,off);
  ss.relCount.resize(newN,0);
  ss.relCap.resize(newN,uint8_t(OrdinaryRelCap));
  ss.relPool.resize(off+OrdinaryRelCap,RelationSlot{});
  ss.beliefBucket.resize(newN,NoBeliefBucket);
  ss.atPointPos.resize(newN,NoNpc);
  }

static void removeFromPoint(SocialState& ss, uint32_t g, uint32_t npc) {
  if(g>=ss.atPoint.size() || npc>=ss.atPointPos.size())
    return;
  const uint32_t pos = ss.atPointPos[npc];
  auto& v = ss.atPoint[g];
  if(pos>=v.size() || v[pos]!=npc)
    return;
  const uint32_t last = v.back();
  v[pos] = last;
  ss.atPointPos[last] = pos;
  v.pop_back();
  ss.atPointPos[npc] = NoNpc;
  }

static void addToPoint(SocialState& ss, uint32_t g, uint32_t npc) {
  if(g>=ss.atPoint.size())
    return;
  if(npc>=ss.atPointPos.size())
    ss.atPointPos.resize(npc+1,NoNpc);
  if(ss.atPointPos[npc]!=NoNpc)
    return;
  auto& v = ss.atPoint[g];
  ss.atPointPos[npc] = uint32_t(v.size());
  v.push_back(npc);
  }

void rebuildSocialIndex(Sim& sim) {
  if(!socialEnabled(sim))
    return;
  auto& ss = sim.s.social;
  ss.atPoint.assign(sim.world->points.size(),{});
  ss.atPointPos.assign(sim.s.place.size(),NoNpc);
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

bool socialAllowsObjectOption(const Sim& sim, uint32_t npc, const Option& o) {
  if(!socialEnabled(sim) || o.kind==NoKind)
    return true;
  const auto& w = *sim.world;
  const auto& ss = sim.s.social;
  const auto& kindId = w.config.objectKinds.id[o.kind];
  // Paired social only: block empty-point standalone smalltalk so NPCs socialize with people!
  if(w.config.social.pairedSocialOnly && kindId=="smalltalk")
    return false;
  // Eating at home consumes food_stock: mask out if empty so NPCs buy food / work / ask help!
  if((kindId=="eat_home" || kindId=="eat_campfire") && npc<ss.foodStock.size() && ss.foodStock[npc]==0)
    return false;
  // Eating at tavern via raw object masked if a live Innkeeper/Merchant trade is available (use TradeBuyMeal).
  if(kindId=="eat_tavern" && !ss.merchantFood.empty())
    return false;
  return true;
  }

} // namespace detail

} // namespace Society
