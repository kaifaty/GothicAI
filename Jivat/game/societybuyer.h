#pragma once

#include "society/society.h"

#include <filesystem>
#include <fstream>

namespace Society {

struct BuyerReport {
  std::ofstream sellers, events;

  explicit BuyerReport(const std::filesystem::path& dir) {
    sellers.exceptions(std::ios::badbit | std::ios::failbit);
    events.exceptions(std::ios::badbit | std::ios::failbit);
    sellers.open(dir/"society-sellers.csv",std::ios::binary);
    events.open(dir/"society-buyer.csv",std::ios::binary);
    sellers << "menu,elapsed,buyer,seller,origin,point,ahead,distance_cm,travel,gold,home_gold,food,home_food,food_need,"
               "stock,price,buyer_aff,seller_aff,bid,shortage,critical,anchored,candidate,inspected,quota,inactive,asleep,"
               "moving,hostile,remote,no_route,too_far,poor,empty,blocked_anchor,offered,automatic,choice,type,action,target,destination,walk\n";
    events << "elapsed,npc,kind,menu,target,amount,reason,travel,gold,home_gold,food_before,food_after\n";
    }

  void decisions(Sim& sim) {
    for(const auto& r:sim.sellerObservations) {
      if(r.choice<0)
        throw std::runtime_error("seller census has no matching decision");
      const auto& o = r.selected;
      sellers << r.menu << ',' << r.elapsed << ',' << r.buyer << ',' << r.seller << ',' << r.origin << ',' << r.point
              << ',' << r.ahead << ',' << r.distanceCm << ',' << r.travel << ',' << r.gold << ',' << r.homeGold
              << ',' << r.food << ',' << r.homeFood << ',' << r.foodNeed << ',' << r.stock << ',' << r.price
              << ',' << r.buyerAff << ',' << r.sellerAff << ',' << r.bid << ',' << r.shortage << ',' << r.critical
              << ',' << r.anchored << ',' << r.candidate << ',' << r.inspected << ',' << r.quota << ',' << r.inactive
              << ',' << r.asleep << ',' << r.moving << ',' << r.hostile << ',' << r.remote << ',' << r.noRoute
              << ',' << r.tooFar << ',' << r.poor << ',' << r.empty << ',' << r.blockedAnchor << ',' << r.offered
              << ',' << r.automatic << ',' << r.choice << ',' << int(o.type) << ',' << int(o.socialAction) << ',' << o.targetNpc
              << ',' << o.point << ',' << o.travel << '\n';
      }
    sim.sellerObservations.clear();
    }

  void threshold(const Sim& sim, const Event& e) {
    if(e.npc==sim.traceBuyer && e.kind==EventKind::NeedThreshold && e.a==sim.world->socialIdx.needFood && e.b==2)
      events << e.time-sim.world->startTime() << ',' << e.npc
             << (e.reason==uint8_t(NeedDirection::Down) ? ",critical_enter" : ",critical_exit") << ",,,,,,,,,\n";
    }

  void settlements(const Sim& sim) {
    for(const auto& m:sim.marketObservations)
      if(m.npc==sim.traceBuyer && m.mealMenu && std::string_view(m.kind)!="menu")
        events << m.elapsed << ',' << m.npc << ',' << m.kind << ',' << m.mealMenu << ',' << m.target << ',' << m.amount
               << ',' << m.reason << ',' << m.travel << ',' << m.gold << ',' << m.homeGold << ',' << m.foodBefore
               << ',' << m.foodAfter << '\n';
    }
  };

}
