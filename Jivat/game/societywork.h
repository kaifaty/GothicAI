#pragma once

#include "society/society.h"

#include <algorithm>
#include <array>
#include <ostream>

namespace Society {

// Per-resident memory for an external stand policy. No changes to checkpoints,
// the list of legal options, settlement or the Teacher's non-work decisions.
struct WorkTrial {
  enum Task { None, Field, Sell, Hire, Deliver };
  Task previous = None;
  bool visited = false;
  std::array<unsigned,5> counts{};
  unsigned switches=0, left=0, returned=0, changed=0;

  static Task task(const World& w,const Option& o) {
    if(o.type!=OptionType::Social)
      return o.state<w.socialIdx.stateIsFoodProd.size() && w.socialIdx.stateIsFoodProd[o.state] ? Field : None;
    if(o.socialAction!=SocialAction::TradeSellGoods)
      return None;
    if(o.payloadSlot==DeliverJob)
      return Deliver;
    if(o.payloadSlot>=HireBase && o.payloadSlot<=HireMax)
      return Hire;
    return o.payloadSlot==0 || o.payloadSlot==Consign ? Sell : None;
    }

  // Expected coins per hour from here. Learn only from the worker's own
  // cumulative settlements and losses. One success and one failure form the prior.
  double rate(const Sim& sim,uint32_t npc,const Option& o,Task work,Time fieldWalk) const {
    const auto& cfg = sim.world->config;
    const auto& ss = sim.s.social;
    const auto& f = sim.flows[npc];
    const auto job = ss.privateJobs.find(npc);
    const auto dwell = std::max<Time>(1,cfg.decisions.minDwell);
    const auto switching = previous!=None && previous!=work ? dwell : 0;
    Time seconds = o.travel+switching;
    const auto chance = [](int64_t paid,int64_t lost) {
      return (1.0+double(paid))/(2.0+double(paid+lost));
      };
    const double meal = ss.hasRation(npc) ? 0.5*cfg.social.baseFoodPrice : cfg.social.baseMealPrice;
    if(work==Hire || work==Deliver) {
      if(work==Hire) {
        // Budget one hour in the field and the walk via the current point
        // from the employer to the nearest offered plot and back.
        if(job!=ss.privateJobs.end() || fieldWalk==FarBack)
          return 0;
        const Time roundTrip = 2*(o.travel+fieldWalk)+3600+dwell;
        if(roundTrip>=JobTerm)
          return 0;
        seconds += roundTrip;
        } else if(job==ss.privateJobs.end() || !job->second.harvested ||
                  job->second.employer!=o.targetNpc || sim.s.now+o.travel>=job->second.deadline)
        return 0;
      const double pay = o.goldDelta ? o.goldDelta : meal;
      return pay*chance(f.jobDone,f.jobLapsed+f.jobRejected)*3600.0/double(seconds+dwell);
      }
    // A signed contract reserves the crop until completion or cancellation.
    if(job!=ss.privateJobs.end())
      return 0;
    const auto paid = f.cargoSold-f.jobDone+f.peerSold-f.barterIn+f.consignedSales;
    const auto lost = f.cargoSpoiled+f.lotSpoiled+f.deliveryRejected;
    const double clears = chance(paid,lost);
    if(work==Sell) {
      double price = o.goldDelta;
      if(o.payloadSlot==Consign) {
        const auto pack = cfg.social.baseFoodPrice;
        price = pack-(pack+2)/4; // net of commission
        seconds += std::max<Time>(0,ss.nextDailyAt-sim.s.now)/2;
        }
      return price*clears*3600.0/double(seconds+dwell);
      }
    seconds += 3600;
    if(homeGrower(sim,npc))
      return 2*meal*3600.0/double(seconds);
    const auto* bid = economicBelief(sim,npc,BeliefKind::Price);
    const auto* shortage = economicBelief(sim,npc,BeliefKind::Shortage);
    const auto* tip = shortage ? shortage : bid;
    if(ss.goodsStock[npc]>=16 || ss.foodCargo[npc]>=(bid ? 4 : 1))
      return 0;
    // Without a quote, only previous direct sales give a price estimate.
    double price = double(f.peerRevenue)/double(std::max<int64_t>(1,f.peerSold));
    if(tip)
      price = tip->subject*double(tip->strength)/255.0;
    const double wait = double(dwell)*(1.0+double(f.saleRows))/(1.0+double(f.saleOffers));
    return price*clears*3600.0/(double(seconds)+wait);
    }

  void choose(const Sim& sim,const DecisionBatch& batch,size_t row,Choice& choice,bool enabled) {
    const auto offset = batch.stride*row;
    const auto* menu = batch.menu.data()+offset;
    const auto* mask = batch.mask.data()+offset;
    const auto original = task(*sim.world,menu[choice.option]);
    if(original==None)
      return;
    auto selected = original;
    if(enabled) {
      Time walk = FarBack;
      for(uint16_t j=0; j<batch.count[row]; ++j)
        if(mask[j] && task(*sim.world,menu[j])==Field)
          walk = std::min(walk,menu[j].travel);
      auto best = rate(sim,choice.npc,menu[choice.option],original,walk);
      for(uint16_t j=0; j<batch.count[row]; ++j) {
        const auto candidate = task(*sim.world,menu[j]);
        if(!mask[j] || candidate==None || candidate==original)
          continue;
        const auto estimate = rate(sim,choice.npc,menu[j],candidate,walk);
        if(estimate>best) {
          best = estimate;
          selected = candidate;
          choice.option = j;
          choice.by = Chooser::External;
          }
        }
      }
    changed += selected!=original;
    ++counts[selected];
    if(previous!=None && previous!=selected) {
      ++switches;
      left += previous==Field;
      returned += selected==Field && visited;
      }
    visited |= selected==Field;
    previous = selected;
    }

  void write(std::ostream& out,Time day,size_t npc) {
    out << day << ',' << npc << ',' << counts[Field] << ',' << counts[Sell] << ',' << counts[Hire]
        << ',' << counts[Deliver] << ',' << switches << ',' << left << ',' << returned << ',' << changed << '\n';
    counts.fill(0);
    switches = left = returned = changed = 0;
    }
  };

}
