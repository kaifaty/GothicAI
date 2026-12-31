#pragma once

#include "societyduration.h"
#include "society/core.h"

#include <bit>
#include <fstream>
#include <iomanip>
#include <map>
#include <stdexcept>
#include <string>

namespace Society {

// Optional single-world accounting. Neither checkpoints nor the policy see these observations.
struct HomeTotals {
  int64_t gold=0, food=0, members=0, brokeWithAccess=0;

  void add(const SocialState& s, size_t i) {
    if(s.homes.empty() || s.homes[i].partner==NoNpc)
      return;
    ++members;
    // Count each balance once, but check access for both members.
    gold += s.homes[i].gold;
    food += s.homes[i].food;
    const auto& pool = s.homes[std::min(i,size_t(s.homes[i].partner))];
    brokeWithAccess += s.gold[i]==0 && (pool.gold>0 || pool.food>0);
    }
  };

struct SupplyTotals {
  int64_t escrow=0, food=0;

  explicit SupplyTotals(const SocialState& s, uint32_t retailer=NoNpc) {
    const auto add = [&](const SupplyOrder& order) {
      escrow += int64_t(order.remaining)*order.wage;
      food += order.reserve;
      };
    if(retailer==NoNpc) {
      for(const auto& entry:s.supply)
        add(entry.second);
      } else if(auto it=s.supply.find(retailer); it!=s.supply.end()) {
      add(it->second);
      }
    }
  };

class FlowReport {
  using F = SocialFlows;
  struct Column { const char* name; int64_t F::* value; };
  static constexpr Column fields[] = {
      {"job_offers",&F::jobOffers},
      {"job_started",&F::jobStarted},
      {"job_done",&F::jobDone},
      {"job_lapsed",&F::jobLapsed},
      {"job_rejected",&F::jobRejected},
      {"job_coin_in",&F::jobCoinIn},
      {"job_coin_out",&F::jobCoinOut},
      {"job_food_in",&F::jobFoodIn},
      {"job_food_out",&F::jobFoodOut},
      {"learned",&F::learned},
      {"opened_shop",&F::openedShop},
      {"left_service",&F::leftService},
      {"shift_pay",&F::shiftPay},
      {"shift_miss",&F::shiftMiss},
      {"work_pay",&F::workPay},
      {"work_miss",&F::workMiss},
      {"shift_paid_count",&F::shiftPaidCount},
      {"shift_miss_count",&F::shiftMissCount},
      {"work_paid_count",&F::workPaidCount},
      {"work_miss_count",&F::workMissCount},
      {"reward_in",&F::rewardIn},
      {"reward_out",&F::rewardOut},
      {"public_reward",&F::publicReward},
      {"reward_deferred",&F::rewardDeferred},
      {"tax",&F::tax},
      {"sales_tax",&F::salesTax},
      {"demand_rows",&F::demandRows},
      {"bulk_filled",&F::bulkFilled},
      {"peer_offers",&F::peerOffers},
      {"counter_offers",&F::counterOffers},
      {"peer_refused",&F::peerRefused},
      {"peer_sold",&F::peerSold},
      {"peer_bought",&F::peerBought},
      {"peer_revenue",&F::peerRevenue},
      {"peer_cost",&F::peerCost},
      {"barter_in",&F::barterIn},
      {"barter_out",&F::barterOut},
      {"deposited",&F::deposited},
      {"returned",&F::returned},
      {"cancelled",&F::cancelled},
      {"consigned_sales",&F::consignedSales},
      {"lot_spoiled",&F::lotSpoiled},
      {"commission",&F::commission},
      {"late_loan_days",&F::lateLoans},
      {"subsidy",&F::subsidy},
      {"shop_revenue",&F::shopRevenue},
      {"food_cost",&F::foodCost},
      {"goods_revenue",&F::goodsRevenue},
      {"goods_cost",&F::goodsCost},
      {"clearing",&F::clearing},
      {"help_gold_in",&F::helpGoldIn},
      {"help_gold_out",&F::helpGoldOut},
      {"theft_gold_in",&F::theftGoldIn},
      {"theft_gold_out",&F::theftGoldOut},
      {"debt_in",&F::debtIn},
      {"debt_out",&F::debtOut},
      {"food_made",&F::foodMade},
      {"food_bought",&F::foodBought},
      {"food_eaten",&F::foodEaten},
      {"food_spoiled",&F::foodSpoiled},
      {"food_subsidy",&F::foodSubsidy},
      {"help_food_in",&F::helpFoodIn},
      {"help_food_out",&F::helpFoodOut},
      {"theft_food_in",&F::theftFoodIn},
      {"theft_food_out",&F::theftFoodOut},
      {"harvested",&F::harvested},
      {"cargo_spoiled",&F::cargoSpoiled},
      {"cargo_sold",&F::cargoSold},
      {"tools_received",&F::toolsReceived},
      {"freight",&F::freight},
      {"planned_delivery_sec",&F::deliverySec},
      {"supply_full",&F::supplyFull},
      {"supply_slow",&F::supplySlow},
      {"route_missing",&F::routeMissing},
      {"route_far",&F::routeFar},
      {"wider_offers",&F::widerOffers},
      {"delivery_rejected",&F::deliveryRejected},
      {"forage_taken",&F::forageTaken},
      {"forage_eaten",&F::forageEaten},
      {"forage_partial_sec",&F::foragePartialSec},
      {"forage_empty",&F::forageEmpty},
      {"forage_skipped",&F::forageSkipped},
      {"goods_made",&F::goodsMade},
      {"goods_sold",&F::goodsSold},
      {"goods_worn",&F::goodsWorn},
      {"goods_received",&F::goodsReceived},
      {"shop_restock",&F::shopRestock},
      {"shop_spoiled",&F::shopSpoiled},
      {"shop_meals",&F::shopMeals},
      {"shop_bulk",&F::shopBulk},
      {"meals_bought",&F::mealsBought},
      {"forage_starts",&F::forageStarts},
      {"sale_rows",&F::saleRows},
      {"no_shop_rows",&F::noShopRows},
      {"sale_offers",&F::saleOffers},
      {"mask_closed",&F::maskClosed},
      {"mask_hostile",&F::maskHostile},
      {"mask_travel",&F::maskTravel},
      {"mask_stock",&F::maskStock},
      {"mask_reserve",&F::maskReserve},
      {"mask_poor",&F::maskPoor},
      {"mask_broke_shop",&F::maskBrokeShop},
      {"mask_full_shop",&F::maskFullShop},
      {"fail_unavailable",&F::failUnavailable},
      {"fail_cash",&F::failCash},
      {"fail_stock",&F::failStock},
      {"fail_capacity",&F::failCapacity},
      {"home_food_in",&F::homeFoodIn},
      {"home_food_out",&F::homeFoodOut},
      {"home_gold_in",&F::homeGoldIn},
      {"home_gold_out",&F::homeGoldOut},
      {"home_joined",&F::homeJoined},
      {"home_left",&F::homeLeft},
      {"home_work",&F::homeWork},
      {"order_posted",&F::orderPosted},
      {"order_filled",&F::orderFilled},
      {"order_expired",&F::orderExpired},
      {"order_cancelled",&F::orderCancelled},
      {"order_locked",&F::orderLocked},
      {"order_refund",&F::orderRefund},
      {"order_paid",&F::orderPaid},
      {"order_unfunded",&F::orderUnfunded},
      {"order_no_route",&F::orderNoRoute},
      {"order_idle",&F::orderIdle},
      {"order_partial",&F::orderPartial},
      {"reserve_in",&F::reserveIn},
      {"reserve_out",&F::reserveOut},
      {"reserve_lost",&F::reserveLost},
      {"reserve_stolen",&F::reserveStolen},
      {"cooked",&F::cooked},
    };
  std::span<const Column> columns = fields;

  struct Stocks {
    int64_t gold, food, goods, cargo, shop;
    Stocks(const SocialState& s, uint32_t i)
      : gold(s.gold[i]), food(s.foodStock[i]), goods(s.goodsStock[i]), cargo(s.foodCargo[i]),
        shop(s.merchantFood.count(i) ? s.merchantFood.at(i) : 0) {}
    };

  struct Activity {
    int64_t production=0, trade=0;
    unsigned productionDays=0, tradeDays=0;

    void advance(const F& f, bool fieldShift) {
      // Only changes matter. Count both sides of a completed exchange, including
      // barter and consignment. Private jobs also increment goodsSold, so remove them.
      const auto output = f.harvested+f.homeWork+f.soloWork;
      const auto privateLots = fieldShift ? f.fieldLots : f.jobDone;
      const auto exchanged = f.mealsBought+f.bulkFilled+f.peerSold+f.shopMeals+f.shopBulk+
                             f.consignedSales+f.commission+f.goodsSold-privateLots+f.goodsCost+f.clearing;
      productionDays = ((productionDays<<1) | unsigned(output>production)) & 0x3fffu;
      tradeDays = ((tradeDays<<1) | unsigned(exchanged>trade)) & 0x7fu;
      production = output;
      trade = exchanged;
      }
    };

  std::ofstream demand, out, residents, market, contracts, freshness, duty, prices, critical, energy;
  DayDurations durations;
  std::vector<Stocks> opening;
  int64_t treasury;
  std::vector<Time> poorDays;
  std::vector<Activity> activity;
  uint32_t firstHungry = NoNpc;
  Time firstSecond = 0;
  bool firstRation = false;
  int64_t firstFunds = 0, firstStock = 0, firstShelves = 0;

  void writeEnergy(Sim& sim, Time day) {
    for(const auto& [key,items]:sim.rationKcal) {
      const auto [store,npc] = key;
      const auto& ss = sim.s.social;
      const auto count = store==FoodStore::Personal ? ss.foodStock.at(npc) : ss.homes.at(npc).food;
      if(items.size()!=size_t(count))
        throw std::runtime_error("product stock mismatch for NPC "+std::to_string(npc)+" at day "+std::to_string(day));
      }
    for(auto i:people) {
      updateEnergy(sim,i);
      const auto& e = sim.s.energy[i];
      if(Energy::Initial+e.intake+e.unmet!=e.reserve+e.overflow+e.spent)
        throw std::runtime_error("energy balance mismatch for NPC "+std::to_string(i)+" at day "+std::to_string(day));
      energy << day << ',' << i << ',' << e.reserve << ',' << e.minimum << ',' << e.spent << ',' << e.intake
             << ',' << e.overflow << ',' << e.unmet << ',' << e.last << ',' << e.lastMeal << ',' << e.maxGap
             << ',' << e.lowSeconds << ',' << int(e.depletion()) << ',' << e.depletionTicks;
      if(sim.productMeals) {
        const auto& products = sim.consumedProducts.at(i);
        energy << ',' << products.count << ',' << products.kcal;
        }
      energy << '\n';
      }
    }

  void writeDuty(Time day) {
    for(size_t g=0; g<durations.posts.size(); ++g) {
      const auto& old = durations.posts[g];
      const auto& d = durations.duty[g];
      if(old.covered+old.vacant+d.sleep+d.hunger+d.noRoute+d.travel+d.other!=old.required ||
         d.attended>d.demand || d.demand>old.required || d.attended>old.covered)
        throw std::runtime_error("duty balance mismatch at day "+std::to_string(day));
      duty << day << ',' << g << ',' << unsigned(durations.roster[g].memberCount)
           << ',' << durations.explicitMembers[g] << ',' << old.required << ',' << old.covered
           << ',' << old.vacant << ',' << d.demand << ',' << d.attended << ',' << d.sleep
           << ',' << d.hunger << ',' << d.noRoute << ',' << d.travel << ',' << d.other
           << ',' << d.onShiftTravel << ',' << d.onShiftHunger << '\n';
      }
    }

  void writeFreshness(const Sim& sim, Time day) {
    const auto& s = sim.s.social;
    validateFoodDates(s,sim.s.now,sim.world->config.social.foodLifetime);
    struct Dates {
      Time cargoAge=0, shelfAge=0;
      size_t count=0;
      };
    int64_t portions = 0, losses = 0, classified = 0, converted = 0;
    for(uint32_t i=0; i<sim.flows.size(); ++i) {
      const auto& f = sim.flows[i];
      portions += opening[i].food+opening[i].shop+2*opening[i].cargo+2*f.harvested+f.foodMade
                  -f.foodEaten-f.shopMeals-f.agedUnits-f.overflowUnits-f.closedUnits;
      losses += f.cargoSpoiled+f.lotSpoiled;
      classified += f.lostRawNoAttempt+f.lostRawCapacity+f.lostRawPrice+f.lostRawOther;
      converted += f.convertedLots-f.cargoSold-f.peerSold-f.consignedSales-f.cooked;
      }
    std::vector<Dates> dates(sim.flows.size());
    for(const auto& [key,units]:s.foodDates) {
      auto& d = dates.at(key.second);
      d.count += units.size();
      const bool raw = key.first==FoodStore::Cargo || key.first==FoodStore::Consigned;
      portions -= int64_t(units.size())*(raw ? 2 : 1);
      if(key.first==FoodStore::Cargo)
        d.cargoAge = sim.s.now-units.front().born;
      if(key.first==FoodStore::Shelf)
        d.shelfAge = sim.s.now-units.front().born;
      }
    for(const auto& held:sim.shiftEscrow)
      portions -= int64_t(held.second.size());
    if(portions || losses!=classified || converted)
      throw std::runtime_error("food balance mismatch at day "+std::to_string(day));
    for(uint32_t i=0; i<sim.flows.size(); ++i) {
      const auto& f = sim.flows[i];
      const auto& d = dates[i];
      const Stocks now(s,i);
      freshness << day << ',' << i << ',' << f.homeSpoiled << ',' << f.agedUnits << ',' << f.overflowUnits
                << ',' << f.closedUnits << ',' << f.convertedLots << ',' << f.lostRawNoAttempt
                << ',' << f.lostRawCapacity << ',' << f.lostRawPrice << ',' << f.lostRawOther
                << ',' << f.returned << ',' << f.shopMeals+f.shopBulk << ',' << d.cargoAge << ',' << d.shelfAge
                << ',' << now.cargo << ',' << now.shop << ',' << d.count << '\n';
      }
    }

  void writeResidents(const Sim& sim, Time day) {
    const auto& s = sim.s.social;
    for(auto i:people) {
      // Access is per member. The world total counts the pool just once.
      const auto* pool = s.pool(i);
      residents << day << ',' << i << ',' << s.gold[i] << ',' << unsigned(s.foodStock[i])
                << ',' << (pool ? pool->gold : 0) << ',' << (pool ? pool->food : 0)
                << ',' << s.mealFunds(i) << ',' << s.hasRation(i)
                << ',' << sim.world->config.social.baseMealPrice << ',' << (poorDays[i]>=7)
                << ',' << durations.hungry[i] << ',' << durations.worked[i] << ',' << durations.gathered[i];
      for(auto c:columns)
        residents << ',' << sim.flows[i].*c.value;
      if(!durations.hungryCargo.empty())
        residents << ',' << durations.hungryCargo[i];
      if(sim.pantryTrial) {
        const auto& f = sim.flows[i];
        residents << ',' << f.soloWork << ',' << f.splitFood << ',' << f.splitGold << ',' << s.homes[i].partner;
        }
      if(sim.skilledShift)
        residents << ',' << sim.flows[i].fieldLots;
      if(sim.exportBudget>=0)
        residents << ',' << sim.flows[i].exportLots << ',' << sim.flows[i].exportRevenue;
      if(sim.portTrade)
        residents << ',' << sim.flows[i].portLots;
      if(sim.portAdvance)
        residents << ',' << sim.flows[i].portAdvanced << ',' << sim.flows[i].portReturned
                  << ',' << sim.flows[i].portOffset << ',' << sim.flows[i].portLoss;
      residents << '\n';
      }
    }

  void sample(const Sim& sim) {
    const auto i = durations.sample(sim);
    if(i==NoNpc || firstHungry!=NoNpc)
      return;
    const auto& s = sim.s.social;
    firstHungry = i;
    firstSecond = sim.s.now-sim.world->startTime();
    firstRation = s.hasRation(i);
    firstFunds = s.mealFunds(i);
    for(const auto& entry:s.merchantFood)
      firstShelves += entry.second;
    firstStock = firstShelves+SupplyTotals(s,NoNpc).food;
    for(auto count:s.foodStock)
      firstStock += count;
    for(const auto& home:s.homes)
      firstStock += home.food;
    }

  std::map<std::string,std::vector<uint32_t>> roles, districts;
  std::vector<uint32_t> people;

  static std::string district(const World& w, uint32_t point) {
    if(point>=w.points.size())
      return "unknown";
    point = w.points.graph[point];
    if(point>=w.points.size())
      return "unknown";
    // Generated homes are each linked to a single public square.
    if(w.points.name[point].starts_with("HOME_"))
      for(auto e=w.edgeBegin[point]; e<w.edgeBegin[point+1]; ++e)
        if(w.points.name[w.edgeTo[e]].starts_with("ZONE_")) {
          point = w.edgeTo[e];
          break;
          }
    const auto& name = w.points.name[point];
    // Khorinis exports waypoint families, not district boundaries.
    const auto key = name.substr(0,name.find('_',name.starts_with("ZONE_") ? 5 : name.starts_with("NW_") ? 3 : 0));
    if(key.empty() || key.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")!=std::string::npos)
      return "unknown";
    return key;
    }

  void writeActivity(const Sim& sim, Time day) {
    const auto& w = *sim.world;
    const auto food = w.socialIdx.needFood;
    uint32_t producers=0, traders=0, hungry=0, withoutRation=0;
    int64_t firstTrade=0, firstHire=0, firstReserve=0;
    const auto earliest = [](int64_t& first, int64_t value) {
      if(value && (!first || value<first))
        first = value;
      };
    for(auto i:people) {
      const auto& f = sim.flows[i];
      auto& a = activity[i];
      if(day>0)
        a.advance(f,sim.fieldShift);
      if(day>=14 && std::popcount(a.productionDays & 0x7fu)>=5 && std::popcount(a.productionDays>>7)>=5)
        ++producers;
      if(std::popcount(a.tradeDays)>=3)
        ++traders;
      earliest(firstTrade,f.firstTradeAt);
      earliest(firstHire,f.firstHireAt);
      earliest(firstReserve,f.firstReserveAt);
      if(!(sim.s.flags[i] & (Dead|Absent)) && food<needCount(w) &&
         needLevel(sim,i,food)<=w.config.needs.critical[food]) {
        ++hungry;
        if(!sim.s.social.hasRation(i))
          ++withoutRation;
        }
      }
    out << ',' << durations.workSec << ',' << durations.forageSec << ',' << durations.workers
        << ',' << producers << ',' << traders;
    for(auto value:{firstTrade,firstHire,firstReserve}) {
      out << ',';
      if(value)
        out << value-1;
      }
    out << ',' << hungry << ',' << withoutRation;
    if(firstHungry!=NoNpc)
      out << ',' << firstSecond << ',' << firstHungry << ',' << firstRation << ',' << firstFunds
          << ',' << firstStock << ',' << firstShelves;
    else
      out << ",,,,,,";
    }

  void write(const Sim& sim, Time day, const char* scope, const std::string& name,
             const std::vector<uint32_t>& ids, bool world=false, uint32_t retailer=NoNpc,
             const ShiftSeconds* shifts=nullptr) {
    const auto& s = sim.s.social;
    int64_t gold=0, food=0, goods=0, shop=0, broke=0, persistent=0;
    Time hungry=0, worst=0;
    std::vector<int32_t> balances;
    F sum;
    HomeTotals homes;
    for(auto i:ids) {
      const Stocks now(s,i);
      homes.add(s,i);
      gold += now.gold;
      food += now.food;
      goods += now.goods;
      shop += now.shop;
      broke += now.gold==0;
      persistent += poorDays[i]>=7;
      hungry += durations.hungry[i];
      worst = std::max(worst,durations.hungry[i]);
      balances.push_back(s.gold[i]);
      for(auto c:columns)
        sum.*c.value += sim.flows[i].*c.value;
      sum.ownLots += sim.flows[i].ownLots;
      sum.fieldLots += sim.flows[i].fieldLots;
      sum.portAdvanced += sim.flows[i].portAdvanced;
      sum.portReturned += sim.flows[i].portReturned;
      sum.portOffset += sim.flows[i].portOffset;
      sum.portLoss += sim.flows[i].portLoss;
      sum.portLots += sim.flows[i].portLots;
      sum.exportLots += sim.flows[i].exportLots;
      sum.exportRevenue += sim.flows[i].exportRevenue;
      }
    std::sort(balances.begin(),balances.end());
    const auto n = int64_t(balances.size());
    double weighted = 0;
    for(int64_t i=0; i<n; ++i)
      weighted += double(2*i+1-n)*balances[size_t(i)];
    const auto percentile = [&](size_t p) {
      return balances.empty() ? 0 : balances[(balances.size()-1)*p/100];
      };
    out << day << ',' << scope << ',' << name << ',' << n << ',' << gold << ',' << food << ',' << goods << ',' << shop
        << ',' << broke << ',' << persistent << ',' << percentile(10) << ',' << percentile(50) << ',' << percentile(90)
        << ',' << (gold ? weighted/(double(n)*double(gold)) : 0.0) << ',' << hungry << ',' << worst;
    out << ',';
    if(world) {
      out << s.treasuryGold+sim.counter.reserved;
      shifts = &durations;
      }
    if(shifts)
      out << ',' << shifts->required << ',' << shifts->covered << ',' << shifts->vacant;
    else
      out << ",,,";
    for(auto c:columns)
      out << ',' << sum.*c.value;
    if(sim.planDemand)
      out << ',' << sum.ownLots;
    if(sim.fieldShift)
      out << ',' << sum.fieldLots;
    if(sim.exportBudget>=0) {
      if(world && sum.exportRevenue+sim.exportBudget+sum.portLoss+sim.portOutstanding!=Sim::ExportPurse)
        throw std::runtime_error("external balance mismatch at day "+std::to_string(day));
      out << ',' << sum.exportLots << ',' << sum.exportRevenue;
      if(sim.portTrade) {
        const auto& [a,b] = sim.traders;
        if(world && (sum.portAdvanced-sum.portReturned-sum.portOffset!=sum.portLoss+sim.portOutstanding ||
                     a.coins+b.coins!=sim.exportBudget || a.coins<0 || b.coins<0 ||
                     a.lots+b.lots!=sum.portLots || sum.portLots!=sum.exportLots))
          throw std::runtime_error("port balance mismatch at day "+std::to_string(day));
        out << ',' << sum.portLots;
        if(sim.portAdvance)
          out << ',' << sum.portAdvanced << ',' << sum.portReturned << ',' << sum.portOffset << ',' << sum.portLoss;
        }
      }
    out << ',';
    if(world)
      out << s.treasuryGold+sim.counter.reserved-treasury-sum.treasuryDelta(sim.world->config.social.strictEconomy);
    out << ',' << homes.members << ',' << homes.brokeWithAccess;
    // Households can span roles and districts. Never attribute the pool to an arbitrary member.
    if(world)
      out << ',' << homes.gold << ',' << homes.food;
    else
      out << ",,";
    if(world || retailer!=NoNpc) {
      const SupplyTotals totals(s,retailer);
      out << ',' << totals.escrow << ',' << totals.food;
      } else {
      out << ",,";
      }
    // Per-shop timestamps use one-based seconds internally so an event at start is visible.
    for(auto field:{&F::shortageAt,&F::detectedAt,&F::deliveredAt,&F::restoredAt,
                    &F::paidOrderAt,&F::paidHireAt,&F::paidWalkAt,&F::paidRecoveryAt}) {
      out << ',';
      if(retailer!=NoNpc && sim.flows[retailer].*field)
        out << (sim.flows[retailer].*field)-1;
      }
    if(world)
      writeActivity(sim,day);
    else
      out << ",,,,,,,,,,,,,,,,";
    out << '\n';
    }

  public:
    FlowReport(Sim& sim, const std::filesystem::path& dir)
      : out(dir/"society-flows.csv",std::ios::binary), durations(sim),
        treasury(sim.s.social.treasuryGold), poorDays(sim.world->npcs.size()), activity(poorDays.size()) {
      if(sim.hearthKind==NoKind)
        columns = columns.first(columns.size()-1);
      if(sim.trackDemand) {
        demand.exceptions(std::ios::failbit | std::ios::badbit);
        demand.open(dir/"society-demand.csv",std::ios::binary);
        demand << "day,shop,sold,shortfall,cash,closed,incoming,shelf,reserve,due_loss,committed,wallet,wage,net,"
                  "forecast,expected,target,own_cost,made,action\n";
        }
      out.exceptions(std::ios::failbit | std::ios::badbit);
      duty.exceptions(std::ios::failbit | std::ios::badbit);
      duty.open(dir/"society-duty.csv",std::ios::binary);
      duty << "day,group,members,explicit_members,required_sec,covered_sec,vacant_sec,demand_sec,attended_sec,"
              "sleep_sec,hunger_sec,no_route_sec,travel_sec,other_sec,on_shift_travel_sec,on_shift_hunger_sec\n";
      if(sim.world->config.social.foodLifetime>0) {
        freshness.exceptions(std::ios::failbit | std::ios::badbit);
        freshness.open(dir/"society-freshness.csv",std::ios::binary);
        freshness << "day,npc,home_spoiled,aged_units,overflow_units,closed_units,converted_lots,"
                     "lost_raw_no_attempt,lost_raw_capacity,lost_raw_price,lost_raw_other,returned,shelf_sold,"
                     "oldest_cargo_sec,oldest_shelf_sec,cargo,shelf,date_entries\n";
        }
      if(sim.traceMarket) {
        critical.exceptions(std::ios::failbit | std::ios::badbit);
        critical.open(dir/"society-critical.csv",std::ios::binary);
        critical << "day,need,person_sec\n";
        residents.exceptions(std::ios::failbit | std::ios::badbit);
        market.exceptions(std::ios::failbit | std::ios::badbit);
        residents.open(dir/"society-residents.csv",std::ios::binary);
        contracts.exceptions(std::ios::failbit | std::ios::badbit);
        contracts.open(dir/"society-jobs.csv",std::ios::binary);
        contracts << "elapsed,worker,shop,event,seconds,wage,gold\n";
        prices.exceptions(std::ios::failbit | std::ios::badbit);
        prices.open(dir/"society-prices.csv",std::ios::binary);
        prices << "elapsed,npc,target,amount,reason\n";
        market.open(dir/"society-market.csv",std::ios::binary);
        residents << "day,npc,gold,food,home_gold,home_food,meal_funds,has_ration,base_meal_price,"
                     "poor_7d,critical_person_sec,work_sec,forage_sec";
        for(auto c:columns)
          residents << ',' << c.name;
        if(!durations.hungryCargo.empty())
          residents << ",critical_cargo_sec";
        if(sim.pantryTrial)
          residents << ",solo_work,split_food,split_gold,partner";
        if(sim.skilledShift)
          residents << ",field_lots";
        if(sim.exportBudget>=0)
          residents << ",export_lots,export_revenue";
        if(sim.portTrade)
          residents << ",port_lots";
        if(sim.portAdvance)
          residents << ",port_advanced,port_returned,port_offset,port_loss";
        residents << '\n';
        market << "elapsed,npc,kind,gold,home_gold,food,home_food,cargo,critical,anchored,shops,closed,"
                  "hostile,remote,no_route,too_far,stocked,price,travel,meal_offers,sale_offers,full,broke,"
                  "target,amount,reason,quota,partner,store_trip_sec,max_stock\n";
        }
      out << "day,scope,name,people,gold,food,goods,merchant_food,no_gold,poor_7d,p10,p50,p90,gini,"
             "critical_person_sec,critical_max_sec,treasury,required_sec,covered_sec,vacant_sec";
      for(auto c:columns)
        out << ',' << c.name;
      if(sim.planDemand)
        out << ",own_lots";
      if(sim.fieldShift)
        out << ",field_lots";
      if(sim.exportBudget>=0)
        out << ",export_lots,export_revenue";
      if(sim.portTrade)
        out << ",port_lots";
      if(sim.portAdvance)
        out << ",port_advanced,port_returned,port_offset,port_loss";
      out << ",outside_treasury_delta,home_members,no_gold_with_home,home_gold,home_food,"
             "order_escrow,reserve_food,shortage_at,detected_at,delivered_at,restored_at,"
             "paid_order_at,paid_hire_at,paid_walk_at,paid_recovery_at,"
             "work_sec,forage_sec,workers,stable_producers,repeat_traders,first_trade_sec,first_hire_sec,"
             "first_reserve_sec,hungry_now,hungry_without_ration,"
             "first_hunger_sec,hunger_npc,hunger_ration,hunger_funds,hunger_stock,hunger_shelves\n";
      const auto& w = *sim.world;
      const auto& s = sim.s.social;
      sim.flows.resize(w.npcs.size());
      if(w.config.social.strictEconomy && sim.config.decisions) {
        startEnergy(sim);
        energy.exceptions(std::ios::failbit | std::ios::badbit);
        energy.open(dir/"society-energy.csv",std::ios::binary);
        energy << "day,npc,reserve,minimum,spent,intake,overflow,unmet,last,lastMeal,maxGap,lowSeconds,depletion,depletion_ticks";
        if(sim.productMeals) {
          sim.consumedProducts.resize(w.npcs.size());
          energy << ",products_eaten,product_kcal";
          }
        energy << '\n';
        }
      if(w.config.social.strictEconomy)
        for(const auto& [shop,stock]:s.merchantFood)
          if(stock<2)
            sim.flows[shop].shortageAt = 1;
      constexpr const char* names[] = {"citizen","producer","salaried","merchant","innkeeper","outlaw"};
      for(uint32_t i=0; i<w.npcs.size(); ++i) {
        opening.emplace_back(s,i);
        if(!w.npcs.person[i] || !w.npcNeeds[i])
          continue;
        people.push_back(i);
        roles[names[s.socialRole[i]]].push_back(i);
        districts[district(w,w.npcs.startPoint[i])].push_back(i);
        }
      }

    void mark(Sim& sim, Time elapsed, Time end) {
      for(const auto& d:sim.demandLog)
        demand << d.day << ',' << d.shop << ',' << d.sold << ',' << d.shortfall << ',' << d.cash << ',' << d.closed
               << ',' << d.incoming << ',' << d.shelf << ',' << d.reserve << ',' << d.dueLoss << ',' << d.committed
               << ',' << d.wallet << ',' << d.wage << ',' << d.net << ',' << d.forecast << ',' << d.expected
               << ',' << d.target << ',' << d.ownCost << ',' << d.made << ',' << d.action << '\n';
      sim.demandLog.clear();
      if(sim.counter.shop!=NoNpc && elapsed<end)
        detail::sampleCounter(sim);
      if(sim.traceMarket) {
        for(const auto& m:sim.marketObservations)
          market << m.elapsed << ',' << m.npc << ',' << m.kind << ',' << m.gold << ',' << m.homeGold
                 << ',' << m.food << ',' << m.homeFood << ',' << m.cargo << ',' << m.critical << ',' << m.anchored
                 << ',' << m.shops << ',' << m.closed << ',' << m.hostile << ',' << m.remote << ',' << m.noRoute
                 << ',' << m.tooFar << ',' << m.stocked << ',' << m.price << ',' << m.travel << ',' << m.mealOffers
                 << ',' << m.saleOffers << ',' << m.full << ',' << m.broke << ',' << m.target << ',' << m.amount
                 << ',' << m.reason << ',' << m.quota << ',' << m.partner << ',' << m.storeTripSec << ',' << m.maxStock << '\n';
        sim.marketObservations.clear();
        for(const auto& p:sim.peerSettlements)
          prices << p.elapsed << ',' << p.buyer << ',' << p.seller << ',' << p.amount << ',' << p.reason << '\n';
        sim.peerSettlements.clear();
        for(const auto& j:sim.jobObservations)
          contracts << j.elapsed << ',' << j.worker << ',' << j.shop << ',' << j.event << ',' << j.seconds
                    << ',' << j.wage << ',' << j.gold << '\n';
        sim.jobObservations.clear();
        }
      if(elapsed%DaySeconds==0) {
        const auto day = elapsed/DaySeconds;
        auto expected = treasury;
        int64_t jobs = 0, wages = 0, rations = 0;
        int64_t homeGold = 0, homeFood = 0;
        for(const auto& f:sim.flows) {
          homeGold += f.homeGoldOut-f.homeGoldIn;
          homeFood += f.homeFoodOut-f.homeFoodIn-f.homeSpoiled;
          jobs += f.jobStarted-f.jobDone-f.jobLapsed;
          wages += f.jobCoinIn-f.jobCoinOut;
          rations += f.jobFoodIn-f.jobFoodOut;
          }
        for(const auto& home:sim.s.social.homes) {
          homeGold -= home.gold;
          homeFood -= home.food;
          }
        if(homeGold!=0 || homeFood!=0)
          throw std::runtime_error("household flow mismatch at day "+std::to_string(day));
        for(const auto& [key,owners]:sim.rationOwners) {
          const auto& ss = sim.s.social;
          const auto stock = key.first==FoodStore::Personal ? ss.foodStock.at(key.second) : ss.homes.at(key.second).food;
          if(owners.size()!=stock)
            throw std::runtime_error("ration trace mismatch at day "+std::to_string(day));
          }
        if(jobs!=int64_t(sim.s.social.privateJobs.size()) || wages!=0 || rations!=0)
          throw std::runtime_error("private employment mismatch at day "+std::to_string(day));
        int64_t pending = 0;
        for(const auto& f:sim.flows)
          pending += f.deposited-f.returned-f.consignedSales-f.lotSpoiled;
        if(pending!=int64_t(sim.s.social.consignments.size()))
          throw std::runtime_error("consignment mismatch at day "+std::to_string(day));
        const auto& config = sim.world->config.social;
        // Residents without needs can still draw ordinary wages from the shared treasury.
        for(uint32_t i=0; i<sim.flows.size(); ++i) {
          const auto& f = sim.flows[i];
          const auto& before = opening[i];
          Stocks now(sim.s.social,i);
          // A withheld ration still belongs to the employer until payday.
          if(sim.shiftRations) {
            const auto& hired = sim.s.social.hiredWorker;
            if(auto it=hired.find(i); it!=hired.end())
              now.food += int64_t(sim.shiftEscrow.at(it->second).size());
            }
          if(config.supplyOrders) {
            const SupplyTotals actual(sim.s.social,i);
            if(f.orderLocked-f.orderRefund-f.orderPaid!=actual.escrow || f.orderPaid>f.jobCoinOut ||
               f.reserveIn-f.reserveOut-f.reserveLost-f.reserveStolen!=actual.food)
              throw std::runtime_error("supply order mismatch for NPC "+std::to_string(i)+" at day "+std::to_string(day));
            }
          if(now.gold!=before.gold+f.goldDelta() || now.food!=before.food+f.foodDelta() ||
             now.cargo!=before.cargo+f.harvested-f.ownLots-f.fieldLots-f.exportLots+f.portLots-f.cooked-f.cargoSold-f.cargoSpoiled-f.peerSold-f.deposited+f.returned || now.cargo>now.goods ||
             now.goods!=before.goods+f.goodsDelta() || now.shop!=before.shop+f.shopDelta())
            throw std::runtime_error("flow mismatch for NPC "+std::to_string(i)+" at day "+std::to_string(day));
          expected += f.treasuryDelta(config.strictEconomy);
          if(day>0)
            poorDays[i] = now.gold<config.baseMealPrice ? poorDays[i]+1 : 0;
          }
        if(expected!=sim.s.social.treasuryGold+sim.counter.reserved)
          throw std::runtime_error("treasury flow mismatch at day "+std::to_string(day));
        if(energy.is_open())
          writeEnergy(sim,day);
        if(freshness.is_open())
          writeFreshness(sim,day);
        if(sim.traceMarket)
          writeResidents(sim,day);
        writeDuty(day);
        write(sim,day,"world","all",people,true);
        if(day%30==0 || day==7 || day%365==0 || elapsed==end) {
          for(const auto& [name,ids]:roles)
            write(sim,day,"role",name,ids);
          // A group can have alternative posts. Keep its demand at the first,
          // even if all members leave or commute from other districts.
          std::map<std::string,ShiftSeconds> shifts;
          for(size_t g=0; g<durations.posts.size(); ++g) {
            const auto key = district(*sim.world,sim.s.social.dutyGroups[g].workPoints[0]);
            shifts[key].add(durations.posts[g]);
            districts.try_emplace(key);
            }
          for(const auto& [name,ids]:districts)
            write(sim,day,"district",name,ids,false,NoNpc,&shifts[name]);
          for(auto i:people)
            if(sim.s.social.merchantFood.count(i))
              write(sim,day,"shop",std::to_string(i),{i},false,i);
          }
        if(day>0)
          for(size_t k=0; k<durations.criticalSeconds.size(); ++k)
            critical << day << ',' << std::quoted(sim.world->config.needs.id[k],'"','"')
                     << ',' << durations.criticalSeconds[k] << '\n';
        durations.reset();
        }
      if(elapsed<end)
        sample(sim);
      else {
        out.close();
        duty.close();
        if(energy.is_open())
          energy.close();
        if(freshness.is_open())
          freshness.close();
        if(sim.traceMarket) {
          critical.close();
          residents.close();
          market.close();
          prices.close();
          contracts.close();
          }
        }
      }
  };

}
