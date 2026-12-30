#include "core.h"

#include <algorithm>
#include <stdexcept>

namespace Society {
namespace {
bool validUnits(const std::vector<FoodUnit>& units,Time now) {
  Time previous = 0;
  for(const auto& unit:units) {
    if(unit.born<previous || unit.born>now || unit.attempts>7)
      return false;
    previous = unit.born;
    }
  return true;
  }
}

void validateFoodDates(const SocialState& ss,Time now,int32_t lifetime) {
  size_t stocks = 0;
  auto check = [&](FoodStore store,uint32_t i,int count) {
    if(!count)
      return;
    ++stocks;
    const auto it = ss.foodDates.find({store,i});
    if(lifetime<=0 || it==ss.foodDates.end() || it->second.size()!=size_t(count) ||
       !validUnits(it->second,now) || now-it->second.front().born>=lifetime ||
       !ss.foodExpiry.count({it->second.front().born+lifetime,store,i}))
      throw std::invalid_argument("society: inconsistent food dates");
    };
  for(uint32_t i=0;i<ss.foodStock.size();++i) {
    check(FoodStore::Personal,i,ss.foodStock[i]);
    check(FoodStore::Cargo,i,ss.foodCargo.at(i));
    if(i<ss.homes.size())
      check(FoodStore::Home,i,ss.homes[i].food);
    }
  for(const auto& [i,count]:ss.merchantFood)
    check(FoodStore::Shelf,i,count);
  for(const auto& [i,order]:ss.supply)
    check(FoodStore::Reserve,i,order.reserve);
  for(const auto& lot:ss.consignments)
    check(FoodStore::Consigned,lot.first,1);
  if(stocks!=ss.foodDates.size() || stocks!=ss.foodExpiry.size())
    throw std::invalid_argument("society: orphan food dates");
  }

namespace detail {
void checkTravelerFood(const Sim& sim,const Traveler& t) {
  if(!t.hasSocial)
    return;
  if(t.foodLifetime!=sim.world->config.social.foodLifetime ||
     (t.foodLifetime && (t.foodDates.size()!=t.foodStock || t.cargoDates.size()!=t.foodCargo ||
      t.foodStock>16 || t.foodCargo>4 || t.foodCargo>t.goodsStock ||
      !validUnits(t.foodDates,sim.s.now) || !validUnits(t.cargoDates,sim.s.now))))
    throw std::invalid_argument("society: incompatible traveler food dates");
  }

static PriceHistory* seller(Sim& sim,FoodStore store,uint32_t i) {
  if(store==FoodStore::Cargo && !sim.directPrices.empty())
    return &sim.directPrices.at(i);
  if(store==FoodStore::Shelf && !sim.shelfPrices.empty())
    return &sim.shelfPrices.at(i);
  return nullptr;
  }

// Undated portions are fungible. Use FIFO for attribution only, including
// stocks already present when the village runner enabled the experiment.
static std::vector<uint32_t>* rationQueue(Sim& sim,FoodStore store,uint32_t i) {
  if(!sim.shiftRations || !sim.traceMarket || (store!=FoodStore::Personal && store!=FoodStore::Home))
    return nullptr;
  const auto& s = sim.s.social;
  const auto stock = store==FoodStore::Personal ? s.foodStock.at(i) : s.homes.at(i).food;
  return &sim.rationOwners.try_emplace({store,i},stock,NoNpc).first->second;
  }

// Purchases can be shared, stolen or spoiled before they are eaten. Preserve
// ordinary portions already in the store ahead of the first purchased product.
static std::vector<uint16_t>* productQueue(Sim& sim,FoodStore store,uint32_t i) {
  if(!sim.productMeals || (store!=FoodStore::Personal && store!=FoodStore::Home))
    return nullptr;
  const auto& s = sim.s.social;
  const auto stock = store==FoodStore::Personal ? s.foodStock.at(i) : s.homes.at(i).food;
  return &sim.rationKcal.try_emplace({store,i},stock,0).first->second;
  }

void addPayRation(Sim& sim,uint32_t worker,FoodUnit unit) {
  unit.payee = worker;
  addFood(sim,FoodStore::Personal,worker,unit);
  }

// The expiry index has one deadline per occupied store, even after repeated transfers.
FoodUnit takeFood(Sim& sim,FoodStore store,uint32_t i) {
  if(auto* history=seller(sim,store,i)) {
    if(history->received.empty())
      throw std::logic_error("price trial: missing stock receipt");
    history->received.erase(history->received.begin());
    history->refused = false;
    }
  const auto life = sim.world->config.social.foodLifetime;
  if(!life) {
    FoodUnit unit;
    if(auto* products=productQueue(sim,store,i)) {
      unit.kcal = products->at(0);
      products->erase(products->begin());
      }
    if(auto* owners=rationQueue(sim,store,i)) {
      unit.payee = owners->at(0);
      owners->erase(owners->begin());
      }
    return unit;
    }
  auto& ss = sim.s.social;
  auto& units = ss.foodDates.at({store,i});
  auto unit = units.front();
  ss.foodExpiry.erase({unit.born+life,store,i});
  units.erase(units.begin());
  if(units.empty())
    ss.foodDates.erase({store,i});
  else
    ss.foodExpiry.emplace(units.front().born+life,store,i);
  return unit;
  }

void addFood(Sim& sim,FoodStore store,uint32_t i,FoodUnit unit,int count) {
  if(auto* history=seller(sim,store,i))
    history->received.insert(history->received.end(),size_t(count),sim.s.now);
  const auto life = sim.world->config.social.foodLifetime;
  if(!life) {
    if(auto* products=productQueue(sim,store,i))
      products->insert(products->end(),size_t(count),unit.kcal);
    if(auto* owners=rationQueue(sim,store,i))
      owners->insert(owners->end(),size_t(count),unit.payee);
    return;
    }
  if(!count)
    return;
  auto& ss = sim.s.social;
  auto& units = ss.foodDates[{store,i}];
  if(!units.empty())
    ss.foodExpiry.erase({units.front().born+life,store,i});
  const auto pos = std::upper_bound(units.begin(),units.end(),unit.born,
                                    [](Time t,const FoodUnit& u){ return t<u.born; });
  units.insert(pos,size_t(count),unit);
  ss.foodExpiry.emplace(units.front().born+life,store,i);
  }

void moveFood(Sim& sim,FoodStore from,uint32_t src,FoodStore to,uint32_t dst,int count,int yield) {
  if(!sim.world->config.social.foodLifetime && !sim.shiftRations && !sim.productMeals &&
     sim.directPrices.empty() && sim.shelfPrices.empty())
    return;
  // A grower's own cargo cooked at home keeps the ordinary yield.
  const bool purchase = sim.productMeals && to==FoodStore::Personal &&
                        (from==FoodStore::Shelf || from==FoodStore::Consigned ||
                         (from==FoodStore::Cargo && src!=dst));
  for(int j=0;j<count;++j) {
    auto unit = takeFood(sim,from,src);
    if(sim.traceMarket && from==FoodStore::Home && unit.payee!=NoNpc)
      sim.jobObservations.push_back({sim.s.now-sim.world->startTime(),unit.payee,dst,"ration_home",0,0,
                                     sim.s.social.gold[unit.payee]});
    if(yield==2 && sim.world->config.social.foodLifetime) {
      unit.attempts = 0;
      const auto owner = from==FoodStore::Consigned ? sim.s.social.consignments.at(src).owner : src;
      if(owner<sim.flows.size())
        ++sim.flows[owner].convertedLots;
      }
    if(purchase) {
      for(int k=0;k<yield;++k) {
        unit.kcal = uint16_t(productKcal(sim,j*yield+k));
        addFood(sim,to,dst,unit);
        }
      } else {
      addFood(sim,to,dst,unit,yield);
      }
    }
  }
} // namespace detail
} // namespace Society
