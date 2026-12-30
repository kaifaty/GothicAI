// gothic-society-day: plays N days of a `society-world` export (v1, v2 or v3) on the society stand's core
// (docs/society-sim.md) and writes its journal and 5-minute marks.
//
//   gothic-society-day --world <export.json> --out <dir> [--days N] [--seed S] [--config <config.json>]
//                      [--policy routine|teacher|random]
//
// <dir>/society-day.journal — the binary journal (common/society/journal.h);
// <dir>/society-marks.csv   — a row per NPC every 5 game minutes from the start.
// With --config (data/society/config.json) people have needs: journal v3 with need_threshold, marks with a level
// column per need. Without it, or with `"needs": []`, the run is the routine-only one byte for byte.
// --policy: routine (the default) asks for no decisions, as before; teacher and random decide at the decision points
// (the config's `decisions` section): journal v6, marks with source and target.
// Prints the load, each day's events and simulation time (advance, the policy and act, without writing) and the
// totals.
#include "society/core.h"
#include "society/journal.h"
#include "society/society.h"

#include "societybuyer.h"
#include "societyflows.h"
#include "societywork.h"

#include <optional>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

// Both trial arms have the same single-place hearth at each village home.
// Only the owner's decision menu can reserve it, using the existing point queue.
uint16_t addHearths(Society::World& w) {
  using namespace Society;
  const auto idle = w.offDutyState;
  auto& kinds = w.config.objectKinds;
  if(w.npcs.size()!=30 || idle==NoState || w.stateNames[idle]!="ZS_STAND_WP" ||
     w.socialIdx.needFood>=w.config.needs.size() || kinds.size()>=NoKind ||
     w.stateRow[idle]==NoState || w.stateFillMask.at(idle)!=0)
    throw std::runtime_error("--hearth needs a 30-person village with neutral home activity");
  for(auto p:w.npcs.startPoint)
    if(p>=w.points.size() || !w.points.name[p].starts_with("HOME_"))
      throw std::runtime_error("--hearth requires village HOME_ start points");
  const auto kind = uint16_t(kinds.size());
  kinds.id.emplace_back("trial_hearth");
  kinds.state.push_back(w.stateNames[idle]);
  kinds.fill.resize(kinds.size()*w.config.needs.size());
  kinds.capacity.push_back(1);
  kinds.minutes.push_back(60);
  kinds.at.push_back(uint8_t(KindAt::Listed));
  kinds.places.emplace_back();
  kinds.guilds.emplace_back();
  w.kindState.push_back(idle);
  w.socialIdx.objectKindFlags.push_back(0);
  return kind;
  }

// The final two residents have one home entry each. Only the contracted
// worker travels to the square, using the ordinary routine transition.
constexpr uint32_t ReliefNpc = 29;
constexpr uint32_t AlternateNpc = ReliefNpc-1;

uint32_t prepareCounter(Society::World& w,const std::string& seller,uint32_t firstClerk) {
  using namespace Society;
  auto& n = w.npcs;
  auto& r = w.routines;
  const auto idle = w.offDutyState;
  uint32_t shop = NoNpc;
  for(uint32_t i=0; i<n.size(); ++i)
    if(n.key[i]==seller)
      shop = i;
  if(n.size()!=ReliefNpc+1 || w.people!=n.size() || shop>=ReliefNpc || w.entryCount(shop)!=2 ||
     idle==NoState || w.stateNames[idle]!="ZS_STAND_WP" || !w.npcNeeds[shop])
    throw std::runtime_error("--counter needs an assigned 30-person village with a scheduled seller");
  const auto k = n.routineBegin[shop];
  const auto point = r.point[k];
  if(point>=w.points.size() || !w.points.name[point].ends_with("_SQUARE") || r.state[k]!=idle ||
     r.start[k]!=8*60 || r.end[k]!=18*60 || r.state[k+1]!=idle || r.point[k+1]!=n.startPoint[shop] ||
     r.start[k+1]!=18*60 || r.end[k+1]!=8*60)
    throw std::runtime_error("--counter needs a seller scheduled on the square from 08:00 to 18:00");
  for(auto npc=firstClerk; npc<=ReliefNpc; ++npc) {
    const auto home = n.startPoint[npc];
    const auto h = n.routineBegin[npc];
    const auto t = n.timelineBegin[npc];
    if(w.entryCount(npc)!=1 || !decides(w,npc) || !w.npcNeeds[npc] || n.timelineBegin[npc+1]!=t+1 ||
       r.start[h]!=0 || r.end[h]!=0 || r.state[h]!=idle || r.point[h]!=home ||
       home>=w.points.size() || !w.points.name[home].starts_with("HOME_"))
      throw std::runtime_error("--counter needs free clerks with one home entry each");
    const auto evening = firstClerk==ReliefNpc ? point : home;
    r.start[h] = 22*60;
    r.end[h] = 18*60;
    r.start.insert(r.start.begin()+h+1,18*60);
    r.end.insert(r.end.begin()+h+1,22*60);
    r.state.insert(r.state.begin()+h+1,idle);
    r.point.insert(r.point.begin()+h+1,evening);
    r.pointName.insert(r.pointName.begin()+h+1,w.points.name[evening]);
    ++w.peopleEntries;
    // Before the first transition, entryAt wraps to the previous day's home entry.
    n.timelineMinute[t] = 18*60;
    n.timelineEntry[t] = 1;
    n.timelineMinute.insert(n.timelineMinute.begin()+t+1,22*60);
    n.timelineEntry.insert(n.timelineEntry.begin()+t+1,0);
    for(auto i=npc+1; i<=n.size(); ++i) {
      ++n.routineBegin[i];
      ++n.timelineBegin[i];
      }
    }
  return shop;
  }

double since(Clock::time_point from) {
  return std::chrono::duration<double>(Clock::now()-from).count();
  }

// A signed shift gives the permitted routine priority over discretionary
// activities. Keep the Teacher's choice for urgent needs or unfinished work.
void honorCounter(const Society::Sim& sim,const Society::DecisionBatch& batch,std::vector<Society::Choice>& choices) {
  using namespace Society;
  const auto& c = sim.counter;
  const auto& w = *sim.world;
  const auto now = sim.s.now;
  const auto close = c.opening+4*3600;
  if(!c.reserved || now<c.opening || now>=close)
    return;
  for(size_t row=0; row<batch.size(); ++row) {
    auto& choice = choices[row];
    if(choice.npc!=c.relief || choice.option==0)
      continue;
    const auto at = row*batch.stride;
    const auto& routine = batch.menu[at];
    if(!batch.mask[at] || routine.type!=OptionType::Routine || routine.point!=c.point ||
       now+routine.travel>=close || sim.s.mode[c.relief]==uint8_t(Mode::Chosen))
      return;
    for(size_t k=0; k<needCount(w); ++k)
      if(w.config.needs.id[k]!="work" && needLevel(sim,c.relief,k)<=w.config.needs.critical[k])
        return;
    choice.option = 0;
    choice.by = Chooser::External;
    return;
    }
  }

// Change only the priority of existing allowed choices. Arrival and settlement
// still run through the same simulation as the control.
struct DutyTrial {
  uint64_t eligible=0, changed=0;
  Society::Time plannedTravel=0;

  void choose(Society::Sim& sim,const Society::DecisionBatch& batch,std::vector<Society::Choice>& choices,bool meal) {
    using namespace Society;
    const auto& w = *sim.world;
    const auto& s = sim.s;
    const auto& ss = s.social;
    for(size_t row=0; row<batch.size(); ++row) {
      auto& choice = choices[row];
      const auto npc = choice.npc;
      const auto group = ss.dutyGroupOf[npc];
      if(group==NoDutyGroup || isOnDutyShift(sim,npc,s.now))
        continue;
      Time start = 0;
      uint32_t post = NoPoint;
      if(meal) {
        const auto food = w.socialIdx.needFood;
        if(food>=needCount(w) || !ss.hasRation(npc))
          continue;
        // Shift boundaries are whole hours. Predict hunger without a refill.
        start = (s.now/3600+1)*3600;
        if(!isOnDutyShift(sim,npc,start))
          start += 3600;
        if(!isOnDutyShift(sim,npc,start))
          continue;
        const auto untilEnd = start-s.now+3600*ss.dutyGroups[group].shiftHours;
        if(needLevel(sim,npc,food)-double(untilEnd)*needDecay(sim,npc,food)>w.config.needs.critical[food])
          continue;
        const auto e = entryAt(w,npc,start);
        if(e==NoEntry)
          continue;
        post = w.routines.point[w.entryIndex(npc,e)];
        if(post==NoPoint)
          continue;
        } else if(!(ss.dutyFlags[npc]&DutyHandoffDue))
        continue;
      for(uint16_t j=1; j<batch.count[row]; ++j) {
        const auto index = row*batch.stride+j;
        const auto& o = batch.menu[index];
        if(!batch.mask[index])
          continue;
        Time travel = o.travel;
        if(meal) {
          if(o.point==NoPoint || o.kind>=w.socialIdx.objectKindFlags.size() ||
             !(w.socialIdx.objectKindFlags[o.kind]&World::SocialIndices::ObjConsumesMeal))
            continue;
          const auto cm = sim.pathLength(o.point,post);
          if(cm<0)
            continue;
          travel += travelSeconds(cm,npcWalkSpeed(sim,npc),w.clockRate);
          if(travel+60*Time(w.config.objectKinds.minutes[o.kind])>start-s.now)
            continue;
          } else if(o.socialAction!=SocialAction::ShiftHandoff || !isOnDutyShift(sim,o.targetNpc,s.now))
          continue;
        ++eligible;
        if(choice.option!=j) {
          ++changed;
          plannedTravel += travel;
          choice.option = j;
          choice.by = Chooser::External;
          }
        break;
        }
      }
    }
  };

int usage() {
  std::fprintf(stderr,"usage: gothic-society-day --world <export.json> --out <dir> [--days N] [--seed S] [--config <config.json>] "
                      "[--policy routine|teacher|random] [--trace <npc_key_or_id> | --summary-only "
                      "[--flows [--access [--trace <npc_key_or_id>]] [--price-trial direct|shelf|both] [--work-trial] "
                      "[--export-market | --export-policy closed|spot|spot-open|advance|advance-open|port|port-stock|port-advance] "
                      "[--product-meals] [--portion-kcal 1000|1200|1500|1800|2000 [--satiety-percent 100|110|120|150|180|200]] "
                      "[--energy-plan meal|load|both] [--depletion-work] [--pack-meals] [--single-portion] "
                      "[--field-shift [--skilled-shift [--mentoring]] [--shift-pay cash|food|mixed]] [--local-offers first|single|nearby|compare|counter] "
                      "[--demand-plan shelf|history] [--civic-seller <npc_key> [--counter solo|relay|daily|weekly|rotate] [--meal-aid]] "
                      "[--hearth control|cook] [--pantry control|solo] [--meal-trip control|visit|early] [--duty-trial handoff|meal] [--opening-shock empty-treasury|concentration]]]\n");
  return 2;
  }

void write(std::ofstream& out, std::string& bytes) {
  out.write(bytes.data(),std::streamsize(bytes.size()));
  if(!out)
    throw std::runtime_error("cannot write the output");
  bytes.clear();
  }

}

int main(int argc, char** argv) {
  std::filesystem::path world, outDir, configPath;
  std::string policy = "routine", traceNpc;
  std::optional<std::string> shock, dutyTrial, priceTrial, mealTrip, energyPlan;
  bool summaryOnly = false, flows = false, access = false, workTrial = false;
  bool reliefTrial = false;
  bool depletionWork = false, fieldShift = false, skilledShift = false, mentoring = false, legacyExport = false;
  bool mealAid = false, packMeals = false, singlePortion = false, productMeals = false;
  std::optional<int> portionKcal, satietyPercent;
  std::optional<std::string> civicSeller, counter, hearth, pantry, shiftPay, demandPlan, exportPolicy, localOffers;
  unsigned long days = 1;
  unsigned long long seed = 0;
  for(int i=1; i<argc; ++i) {
    const bool hasValue = i+1<argc;
    if(std::strcmp(argv[i],"--world")==0 && hasValue)
      world = argv[++i];
    else if(std::strcmp(argv[i],"--out")==0 && hasValue)
      outDir = argv[++i];
    else if(std::strcmp(argv[i],"--days")==0 && hasValue)
      days = std::strtoul(argv[++i],nullptr,10);
    else if(std::strcmp(argv[i],"--seed")==0 && hasValue)
      seed = std::strtoull(argv[++i],nullptr,10);
    else if(std::strcmp(argv[i],"--config")==0 && hasValue)
      configPath = argv[++i];
    else if(std::strcmp(argv[i],"--policy")==0 && hasValue)
      policy = argv[++i];
    else if(std::strcmp(argv[i],"--access")==0)
      access = true;
    else if(std::strcmp(argv[i],"--flows")==0)
      flows = true;
    else if(std::strcmp(argv[i],"--civic-seller")==0 && hasValue && !civicSeller)
      civicSeller = argv[++i];
    else if(std::strcmp(argv[i],"--counter")==0 && hasValue && !counter)
      counter = argv[++i];
    else if(std::strcmp(argv[i],"--relief-trial")==0 && !reliefTrial)
      reliefTrial = true;
    else if(std::strcmp(argv[i],"--pantry")==0 && hasValue && !pantry)
      pantry = argv[++i];
    else if(std::strcmp(argv[i],"--hearth")==0 && hasValue && !hearth)
      hearth = argv[++i];
    else if(std::strcmp(argv[i],"--meal-aid")==0 && !mealAid)
      mealAid = true;
    else if(std::strcmp(argv[i],"--price-trial")==0 && hasValue && !priceTrial)
      priceTrial = argv[++i];
    else if(std::strcmp(argv[i],"--meal-trip")==0 && hasValue && !mealTrip)
      mealTrip = argv[++i];
    else if(std::strcmp(argv[i],"--work-trial")==0 && !workTrial)
      workTrial = true;
    else if(std::strcmp(argv[i],"--shift-pay")==0 && hasValue && !shiftPay)
      shiftPay = argv[++i];
    else if(std::strcmp(argv[i],"--local-offers")==0 && hasValue && !localOffers)
      localOffers = argv[++i];
    else if(std::strcmp(argv[i],"--demand-plan")==0 && hasValue && !demandPlan)
      demandPlan = argv[++i];
    else if(std::strcmp(argv[i],"--export-market")==0 && !exportPolicy) {
      legacyExport = true;
      exportPolicy = "spot";
      }
    else if(std::strcmp(argv[i],"--export-policy")==0 && hasValue && !exportPolicy)
      exportPolicy = argv[++i];
    else if(std::strcmp(argv[i],"--field-shift")==0 && !fieldShift)
      fieldShift = true;
    else if(std::strcmp(argv[i],"--depletion-work")==0 && !depletionWork)
      depletionWork = true;
    else if(std::strcmp(argv[i],"--pack-meals")==0 && !packMeals)
      packMeals = true;
    else if(std::strcmp(argv[i],"--product-meals")==0 && !productMeals)
      productMeals = true;
    else if(std::strcmp(argv[i],"--portion-kcal")==0 && hasValue && !portionKcal) {
      const auto* value = argv[++i];
      for(int kcal:{1000,1200,1500,1800,2000})
        if(std::to_string(kcal)==value)
          portionKcal = kcal;
      if(!portionKcal)
        return usage();
      }
    else if(std::strcmp(argv[i],"--satiety-percent")==0 && hasValue && !satietyPercent) {
      const auto* value = argv[++i];
      for(int percent:{100,110,120,150,180,200})
        if(std::to_string(percent)==value)
          satietyPercent = percent;
      if(!satietyPercent)
        return usage();
      }
    else if(std::strcmp(argv[i],"--single-portion")==0 && !singlePortion)
      singlePortion = true;
    else if(std::strcmp(argv[i],"--energy-plan")==0 && hasValue && !energyPlan)
      energyPlan = argv[++i];
    else if(std::strcmp(argv[i],"--skilled-shift")==0 && !skilledShift)
      skilledShift = true;
    else if(std::strcmp(argv[i],"--mentoring")==0 && !mentoring)
      mentoring = true;
    else if(std::strcmp(argv[i],"--duty-trial")==0 && hasValue && !dutyTrial)
      dutyTrial = argv[++i];
    else if(std::strcmp(argv[i],"--opening-shock")==0 && hasValue && !shock)
      shock = argv[++i];
    else if(std::strcmp(argv[i],"--summary-only")==0)
      summaryOnly = true;
    else if(std::strcmp(argv[i],"--trace")==0 && hasValue)
      traceNpc = argv[++i];
    else
      return usage();
    }
  if(world.empty() || outDir.empty() || days==0 || (policy!="routine" && policy!="teacher" && policy!="random"))
    return usage();
  const bool decide = policy!="routine";

  try {
    auto from = Clock::now();
    auto w = Society::loadWorld(world,configPath);
    std::printf("world %s: %zu bytes, hash %016llx; npcs %zu (people %zu), routine entries %zu, points %zu, "
                "edges %zu, objects %zu; loaded in %.1f ms\n",world.string().c_str(),w.exportBytes,
                (unsigned long long)w.exportHash,w.npcs.size(),w.people,w.routines.size(),w.points.size(),
                w.edgeTo.size(),w.objects.size(),since(from)*1000.0);
    if(w.config.loaded) {
      size_t carded = 0, kinds = 0, freepoints = 0;
      for(uint32_t i=0; i<w.npcs.size(); ++i)
        carded += w.npcs.person[i] && w.npcCard[i] ? 1 : 0;
      for(auto k:w.objectKind)
        kinds += k!=Society::NoKind ? 1 : 0;
      for(auto k:w.pointKind)
        freepoints += k!=Society::NoKind ? 1 : 0;
      std::printf("config %s: %zu bytes, hash %016llx; needs %zu, states %zu, object kinds %zu (objects %zu, freepoints "
                  "%zu), cards %zu (people with one %zu)\n",configPath.string().c_str(),w.config.bytes,
                  (unsigned long long)w.config.hash,w.config.needs.size(),w.config.states.size(),
                  w.config.objectKinds.size(),kinds,freepoints,w.config.cards,carded);
      if(w.config.decisions.loaded) {
        size_t deciders = 0, protectedPeople = 0;
        for(uint32_t i=0; i<w.npcs.size(); ++i) {
          deciders        += Society::decides(w,i) ? 1 : 0;
          protectedPeople += w.npcs.person[i] && w.npcProtected[i] ? 1 : 0;
          }
        size_t needers = 0;
        for(uint32_t i=0; i<w.npcs.size(); ++i)
          needers += w.npcNeeds[i];
        std::printf("decisions: K %u, travel limit %lld min, protected %zu of %zu listed (people %zu), deciders %zu; people "
                    "with needs %zu, needs not in use %zu (%s)\n",w.config.decisions.menu,
                    (long long)(w.config.decisions.travelLimit/60),w.protectedFound,w.protectedListed,protectedPeople,
                    deciders,needers,w.unmet.size(),summaryOnly ? "summary only" : "society-needs-unmet.csv");
        }
      }
    if(decide && !w.config.decisions.loaded)
      throw std::runtime_error("--policy "+policy+" needs a --config with needs and its decisions section");

    if(w.config.social.strictEconomy && !decide)
      throw std::runtime_error("strict_economy requires teacher or random policy");
    if(flows && !summaryOnly)
      throw std::runtime_error("--flows requires --summary-only");
    if(access && (!flows || policy!="teacher" || !w.config.social.strictEconomy))
      throw std::runtime_error("--access requires strict_economy, teacher and --summary-only --flows");
    const bool earlyMeal = mealTrip=="early";
    const bool otherTrip = mealTrip && !earlyMeal;
    if(earlyMeal && (!w.config.social.strictEconomy || reliefTrial || priceTrial || workTrial || mealAid))
      throw std::runtime_error("Early meals require strict economy without relief, price, work or meal aid trials");
    if(mealTrip && (!access || !w.config.social.economicMemory || !w.config.social.marketExchange ||
                    dutyTrial || shock || (otherTrip && *mealTrip!="control" && *mealTrip!="visit")))
      throw std::runtime_error("--meal-trip needs control, visit or early, --access, exchange and economic memory");
    if(priceTrial && (w.config.social.foodLifetime || !access || shock || dutyTrial ||
                      (*priceTrial!="direct" && *priceTrial!="shelf" && *priceTrial!="both")))
      throw std::runtime_error("--price-trial needs direct, shelf or both, legacy losses, --access and no shock or duty trial");
    if(workTrial && (!access || !w.config.social.economicMemory || !w.config.social.privateHiring || dutyTrial))
      throw std::runtime_error("--work-trial requires --access, economic_memory, private_hiring and no duty trial");
    if(depletionWork && (!access || (fieldShift && !skilledShift)))
      throw std::runtime_error("--depletion-work requires --access and delivery or skilled shifts");
    if(productMeals && (!access || w.config.social.foodLifetime || shiftPay=="food" || shiftPay=="mixed"))
      throw std::runtime_error("--product-meals requires --access, daily food losses and no in-kind shift pay");
    if(portionKcal && !access)
      throw std::runtime_error("--portion-kcal requires --access");
    if(satietyPercent && (!portionKcal || *satietyPercent*10>*portionKcal))
      throw std::runtime_error("--satiety-percent requires --portion-kcal and cannot exceed its relative size");
    if(singlePortion && (!access || !w.config.social.marketExchange || packMeals))
      throw std::runtime_error("--single-portion requires --access and market exchange without --pack-meals");
    if(packMeals && (!access || w.config.social.foodLifetime))
      throw std::runtime_error("--pack-meals requires --access and daily food losses");
    if(energyPlan && (!access || (*energyPlan!="meal" && *energyPlan!="load" && *energyPlan!="both")))
      throw std::runtime_error("--energy-plan requires meal, load or both and --access");
    if(skilledShift && !fieldShift)
      throw std::runtime_error("--skilled-shift requires --field-shift");
    if(mentoring && (!skilledShift || (shiftPay && *shiftPay!="cash")))
      throw std::runtime_error("--mentoring requires --skilled-shift and cash wages");
    if(localOffers && ((*localOffers!="first" && *localOffers!="single" && *localOffers!="nearby" &&
                        *localOffers!="compare" && *localOffers!="counter") ||
                       (shiftPay && *shiftPay!="cash")))
      throw std::runtime_error("--local-offers requires first, single, nearby, compare or counter and cash wages");
    if(shiftPay && (!fieldShift || (*shiftPay!="cash" && *shiftPay!="food" && *shiftPay!="mixed") ||
                    w.config.social.baseMealPrice<1 || w.config.social.baseMealPrice>(Society::HireMax-Society::HireBase)/2))
      throw std::runtime_error("--shift-pay requires cash, food or mixed, --field-shift and a representable two-meal wage");
    if(legacyExport && fieldShift)
      throw std::runtime_error("--export-market requires delivery contracts");
    const bool exportMarket = exportPolicy && exportPolicy!="closed";
    const bool advance = exportPolicy=="advance" || exportPolicy=="advance-open";
    const bool port = exportPolicy=="port" || exportPolicy=="port-stock" || exportPolicy=="port-advance";
    if(exportMarket && !advance && !port && exportPolicy!="spot" && exportPolicy!="spot-open")
      throw std::runtime_error("unknown --export-policy: "+*exportPolicy);
    if(exportMarket && w.config.social.foodLifetime)
      throw std::runtime_error("exports require undated goods");
    if(demandPlan && ((*demandPlan!="shelf" && *demandPlan!="history") || w.config.social.foodLifetime || !w.config.social.strictEconomy))
      throw std::runtime_error("--demand-plan requires shelf or history, strict economy and undated goods");
    if((fieldShift || exportMarket || demandPlan || localOffers) && (!access || w.npcs.size()!=30 || w.people!=30 || !w.config.social.marketExchange ||
                      !w.config.social.economicMemory || !w.config.social.privateHiring || !w.config.social.harvestContracts ||
                      !w.config.social.supplyOrders || shock || dutyTrial || priceTrial || workTrial || otherTrip ||
                      (civicSeller && !counter) || mealAid || reliefTrial))
      throw std::runtime_error("Field, export, demand and local offer trials require --access, 30 residents, exchange, memory, private hiring, "
                               "harvest contracts, supply orders and no unrelated trials");
    if(dutyTrial && (!flows || policy!="teacher" || !w.config.social.strictEconomy || shock ||
                     (*dutyTrial!="meal" && *dutyTrial!="handoff")))
      throw std::runtime_error("--duty-trial needs meal or handoff, strict teacher flows and no opening shock");
    if(shock && (!flows || !w.config.social.strictEconomy))
      throw std::runtime_error("--opening-shock requires strict_economy and --summary-only --flows");
    if(shock && *shock!="empty-treasury" && *shock!="concentration")
      throw std::runtime_error("unknown --opening-shock: "+*shock);
    if(summaryOnly && (!decide || (!traceNpc.empty() && !access) || !w.config.social.enabled))
      throw std::runtime_error("--summary-only requires a social config, teacher or random policy and --access for tracing");
    if(summaryOnly && days>=static_cast<unsigned long>((Society::NeverSimTime-w.startTime())/Society::DaySeconds))
      throw std::runtime_error("summary horizon exceeds the simulation clock");
    std::filesystem::create_directories(outDir);
    if(w.config.decisions.loaded && !summaryOnly) {
      // The needs not in use: nothing fills them within the travel limit of the routine (World::unmet).
      std::ofstream unmet(outDir/"society-needs-unmet.csv",std::ios::binary);
      unmet << "key,need,kind,place,travel_min\n";
      for(const auto& u:w.unmet) {
        unmet << w.npcs.key[u.npc] << ',' << w.config.needs.id[u.need] << ',';
        if(u.kind==Society::NoKind) {
          unmet << "-,-,-\n";
          continue;
          }
        const auto& place = u.object!=Society::NoObject && !w.objects.vob[u.object].empty() ? w.objects.vob[u.object]
                                                                                            : w.points.name[u.point];
        char minutes[32];
        std::snprintf(minutes,sizeof(minutes),"%.1f",double(u.travel)/60.0);
        unmet << w.config.objectKinds.id[u.kind] << ',' << place << ',' << minutes << '\n';
        }
      if(!unmet)
        throw std::runtime_error("cannot write society-needs-unmet.csv");
      }
    Society::SimConfig config;
    config.seed      = seed;
    config.decisions = decide;
    if(hearth && ((*hearth!="control" && *hearth!="cook") || !access || !w.config.social.economicMemory ||
                  !w.config.social.marketExchange || reliefTrial || priceTrial || workTrial || dutyTrial || otherTrip || shock))
      throw std::runtime_error("--hearth requires control or cook, --access, exchange, memory and no unrelated trials");
    if(pantry && ((*pantry!="control" && *pantry!="solo") || !access || !w.config.social.households ||
                  !w.config.social.marketExchange || !w.config.social.economicMemory || w.npcs.size()!=30 ||
                  reliefTrial || priceTrial || workTrial || dutyTrial || otherTrip || shock))
      throw std::runtime_error("--pantry requires control or solo, --access, village households, exchange and memory");
    const bool contracts = counter=="daily" || counter=="weekly" || counter=="rotate";
    if(counter && ((!contracts && *counter!="solo" && *counter!="relay") ||
                   !civicSeller || !access || !traceNpc.empty() || reliefTrial))
      throw std::runtime_error("--counter needs solo, relay, daily, weekly or rotate, --civic-seller and --access without tracing or relief trial");
    if(contracts && (!summaryOnly || w.startMinute!=8*60))
      throw std::runtime_error("Counter contracts require --summary-only and an 08:00 start");
    const auto firstClerk = contracts ? AlternateNpc : counter=="relay" ? ReliefNpc : Society::NoNpc;
    const auto shopId = counter ? prepareCounter(w,*civicSeller,firstClerk) : Society::NoNpc;
    const auto hearthKind = hearth ? addHearths(w) : Society::NoKind;
    auto sim = Society::makeSim(w,config);
    if(exportMarket)
      sim.exportBudget = Society::Sim::ExportPurse;
    sim.advanceExport = advance;
    sim.portTrade = port;
    sim.portHiring = port && exportPolicy!="port-stock";
    sim.portAdvance = exportPolicy=="port-advance";
    sim.keepExportLot = exportPolicy!="spot-open" && exportPolicy!="advance-open";
    sim.fieldShift = fieldShift;
    sim.skilledShift = skilledShift;
    sim.depletionWork = depletionWork;
    sim.packMeals = packMeals;
    sim.singlePortion = singlePortion;
    sim.productMeals = productMeals;
    if(portionKcal)
      sim.portionKcal = *portionKcal;
    sim.satietyPercent = satietyPercent.value_or(100);
    sim.planMeals = energyPlan=="meal" || energyPlan=="both";
    sim.planLoad = energyPlan=="load" || energyPlan=="both";
    sim.mentoring = mentoring;
    if(localOffers=="single")
      sim.localOffers = Society::LocalOffers::Single;
    else if(localOffers=="nearby")
      sim.localOffers = Society::LocalOffers::Nearby;
    else if(localOffers=="compare")
      sim.localOffers = Society::LocalOffers::Compare;
    else if(localOffers=="counter")
      sim.localOffers = Society::LocalOffers::Counter;
    sim.trackDemand = demandPlan.has_value();
    sim.planDemand = demandPlan=="history";
    sim.matchedPay = shiftPay.has_value();
    sim.shiftRations = shiftPay=="food" ? 2 : shiftPay=="mixed" ? 1 : 0;
    sim.pantryTrial = pantry.has_value();
    sim.soloPantry = pantry=="solo";
    sim.hearthKind = hearthKind;
    if(hearth=="cook")
      sim.cooking.resize(w.npcs.size());
    uint32_t traceIdx = Society::NoNpc;
    if(!traceNpc.empty()) {
      for(uint32_t i=0; i<w.npcs.size(); ++i)
        if(w.npcs.key[i]==traceNpc || w.npcs.id[i]==traceNpc) {
          traceIdx = i;
          break;
          }
      if(traceIdx==Society::NoNpc)
        throw std::runtime_error("unknown --trace NPC: "+traceNpc);
      }
    sim.traceMarket = access;
    if((reliefTrial || civicSeller) && (!access || !w.config.social.marketExchange || !w.config.social.economicMemory ||
                                       shock || dutyTrial || priceTrial || workTrial || otherTrip))
      throw std::runtime_error("civic trials require --access, exchange, economic memory and no other trials");
    if(mealAid && (!civicSeller || reliefTrial))
      throw std::runtime_error("--meal-aid requires --civic-seller and excludes --relief-trial");
    if(mealAid)
      sim.nextMealAid.resize(w.npcs.size());
    if(reliefTrial)
      sim.nextRelief.resize(w.npcs.size());
    if(civicSeller) {
      sim.civicSellers.resize(w.npcs.size());
      bool found = false;
      for(const auto& [shop,stock]:sim.s.social.merchantFood)
        if(w.npcs.key[shop]==*civicSeller) {
          sim.civicSellers[shop] = 1;
          found = true;
          }
      if(!found)
        throw std::runtime_error("unknown --civic-seller shop key: "+*civicSeller);
      }
    if(counter) {
      sim.counter.shop = shopId;
      sim.counter.eveningShift = contracts || counter=="relay";
      sim.counter.point = w.routines.point[w.npcs.routineBegin[shopId]];
      for(auto npc=firstClerk; npc<=ReliefNpc; ++npc)
        if(Society::SocialRole(sim.s.social.socialRole[npc])!=Society::SocialRole::Citizen)
          throw std::runtime_error("--counter requires unassigned citizens as evening clerks");
      if(*counter=="relay")
        sim.counter.relief = ReliefNpc;
      }
    sim.earlyMeal = earlyMeal;
    if(earlyMeal || mealTrip=="visit")
      sim.mealTrips.resize(w.npcs.size());
    std::optional<Society::BuyerReport> buyer;
    if(access && traceIdx!=Society::NoNpc) {
      sim.traceBuyer = traceIdx;
      buyer.emplace(outDir);
      }
    if(priceTrial && *priceTrial!="shelf")
      sim.directPrices.resize(w.npcs.size());
    if(priceTrial && *priceTrial!="direct") {
      sim.shelfPrices.resize(w.npcs.size());
      for(const auto& [shop,count]:sim.s.social.merchantFood)
        sim.shelfPrices.at(shop).received.assign(size_t(count),sim.s.now);
      }
    // Apply the intervention before both the balance checks and the flow report take their baseline.
    if(shock=="empty-treasury")
      sim.s.social.treasuryGold = 0;
    if(shock=="concentration") {
      auto& wallets = sim.s.social.gold;
      if(wallets.size()!=30 || w.people!=30)
        throw std::runtime_error("concentration requires exactly 30 residents");
      for(size_t i=0; i<wallets.size(); ++i)
        if(!w.npcNeeds[i] || wallets[i]!=30)
          throw std::runtime_error("concentration requires 30 active residents with 30 coins each");
      // The first ten residents in export order hold 80% of the same 900 coins.
      for(size_t i=0; i<wallets.size(); ++i)
        wallets[i] = i<10 ? 72 : 9;
      }
    Society::DecisionBatch batch;
    std::vector<Society::Choice> choices;
    DutyTrial trial;
    std::vector<Society::WorkTrial> work(access ? w.npcs.size() : 0);
    uint64_t rows = 0;
    int64_t initialMoney = sim.s.social.treasuryGold;
    for(auto balance:sim.s.social.gold)
      initialMoney += balance;
    // Plays to `t`, answering every batch on the way with the policy.
    const auto playTo = [&](Society::Time t) {
      while(Society::advance(sim,batch,t)>0) {
        rows += batch.size();
        if(policy=="teacher")
          Society::teacher(sim,batch,choices); else
          Society::randomPolicy(sim,batch,choices);
        if(contracts)
          honorCounter(sim,batch,choices);
        if(dutyTrial)
          trial.choose(sim,batch,choices,*dutyTrial=="meal");
        if(access)
          for(size_t row=0; row<batch.size(); ++row)
            work[choices[row].npc].choose(sim,batch,row,choices[row],workTrial);
        Society::act(sim,choices);
        }
      if(w.config.social.strictEconomy && (t-w.startTime())%Society::DaySeconds==0) {
        const auto day = (t-w.startTime())/Society::DaySeconds;
        const auto& ss = sim.s.social;
        int64_t total = ss.treasuryGold+sim.counter.reserved+Society::SupplyTotals(ss).escrow;
        for(auto balance:ss.gold) {
          if(balance<0)
            throw std::runtime_error("negative gold at day "+std::to_string(day));
          total += balance;
          }
        for(const auto& home:ss.homes) {
          if(home.gold<0)
            throw std::runtime_error("negative household gold at day "+std::to_string(day));
          total += home.gold;
          }
        if(exportMarket)
          total += sim.exportBudget-Society::Sim::ExportPurse;
        if(ss.treasuryGold<0 || total!=initialMoney)
          throw std::runtime_error("strict economy balance mismatch at day "+std::to_string(day));
        }
      };
    if(summaryOnly) {
      std::ofstream out(outDir/"society-summary.csv",std::ios::binary);
      out.exceptions(std::ios::failbit | std::ios::badbit);
      out << "day,people,gold,treasury,food,merchant_food,goods,no_gold,no_food,events,decisions,chats,meals,food_trades,paid_shifts,"
             "goods_trades,critical_food,empty_shops,forage_starts,first_empty_treasury_day,"
             "home_members,no_gold_with_home,home_gold,home_food,order_escrow,reserve_food\n";
      std::optional<Society::FlowReport> report;
      if(flows)
        report.emplace(sim,outDir);
      std::ofstream workOut;
      if(access) {
        workOut.exceptions(std::ios::failbit | std::ios::badbit);
        workOut.open(outDir/"society-work.csv",std::ios::binary);
        workOut << "day,npc,field,sell,hire,deliver,switches,left_field,returned_field,changed\n";
        }
      std::ofstream trips;
      std::vector<Society::Time> sleep;
      if(mealTrip) {
        sleep.resize(w.npcs.size());
        trips.exceptions(std::ios::failbit | std::ios::badbit);
        trips.open(outDir/"society-trips.csv",std::ios::binary);
        trips << "elapsed,npc,kind,seller,point,age,quote,travel,amount,reason,sleep_sec\n";
        }
      uint64_t forageStarts = 0;
      Society::Time emptyDay = -1;
      // Match the journal runner's time boundaries and release events at the same cadence.
      const auto end = Society::Time(days)*Society::DaySeconds;
      for(Society::Time elapsed=0; elapsed<=end; elapsed+=Society::Marks::Period) {
        playTo(w.startTime()+elapsed);
        // The clerk's standing state supplies no work satisfaction on its own.
        // Settle actual service at close using the village's two-hour work fill.
        if(contracts && elapsed%Society::DaySeconds==14*3600 &&
           sim.counter.relief!=Society::NoNpc && sim.counter.lastAttendance>0)
          Society::detail::adjustNeedLevel(sim,sim.counter.relief,w.socialIdx.needWork,
                                           double(sim.counter.lastAttendance)/7200.0);
        if(contracts && elapsed%Society::DaySeconds==0 && elapsed<end) {
          Society::detail::planCounter(sim,*counter=="weekly" ? 7 : 1,int((end-elapsed)/Society::DaySeconds),
                                       *counter=="rotate");
          for(auto npc=AlternateNpc; npc<=ReliefNpc; ++npc) {
            const auto e = w.entryIndex(npc,1);
            const auto point = npc==sim.counter.relief ? sim.counter.point : w.npcs.startPoint[npc];
            w.routines.point[e] = point;
            w.routines.pointName[e] = w.points.name[point];
            }
          }
        for(const auto& event:Society::drainEvents(sim)) {
          if(buyer)
            buyer->threshold(sim,event);
          if(event.kind==Society::EventKind::ActivityStarted && event.a==w.forageState && event.b!=Society::NoPoint) {
            ++forageStarts;
            if(report)
              ++sim.flows[event.npc].forageStarts;
            }
          }
        if(buyer) {
          buyer->decisions(sim);
          buyer->settlements(sim);
          }
        if(mealTrip) {
          for(const auto& m:sim.marketObservations)
            if(m.tripAge>=0)
              trips << m.elapsed << ',' << m.npc << ',' << m.kind << ',' << m.tripSeller << ',' << m.tripPoint
                    << ',' << m.tripAge << ',' << m.tripPrice << ',' << m.travel << ',' << m.amount << ',' << m.reason << ",\n";
          for(size_t i=0; i<sleep.size(); ++i) {
            const auto state = sim.s.state[i];
            const auto row = state==Society::NoState ? Society::NoState : w.stateRow[state];
            if(row!=Society::NoState && w.config.states.asleep[row] && !(sim.s.flags[i]&Society::Moving) && elapsed<end)
              sleep[i] += Society::Marks::Period;
            if(elapsed==end)
              trips << elapsed << ',' << i << ",sleep,,,,,,,," << sleep[i] << '\n';
            }
          }
        if(report)
          report->mark(sim,elapsed,end);
        const auto day = elapsed/Society::DaySeconds;
        if(elapsed%Society::DaySeconds!=0)
          continue;
        const auto& ss = sim.s.social;
        for(size_t i=0; i<work.size(); ++i)
          if(w.npcNeeds[i])
            work[i].write(workOut,day,i);
        if(emptyDay<0 && ss.treasuryGold<=0)
          emptyDay = day;
        if(day%30!=0 && day%365!=0 && elapsed!=end)
          continue;
        int64_t people=0, gold=0, food=0, goods=0, stock=0, broke=0, emptyPantry=0;
        size_t criticalFood=0, emptyShops=0;
        Society::HomeTotals homes;
        const Society::SupplyTotals orders(ss);
        for(size_t i=0; i<w.npcs.size(); ++i) {
          if(!w.npcs.person[i] || !w.npcNeeds[i])
            continue;
          ++people;
          homes.add(ss,i);
          for(size_t k=0; k<w.config.needs.size(); ++k)
            if(w.config.needs.id[k]=="food" && Society::needLevel(sim,uint32_t(i),k)<=w.config.needs.critical[k])
              ++criticalFood;
          gold  += ss.gold[i];
          food  += ss.foodStock[i];
          goods += ss.goodsStock[i];
          broke += ss.gold[i]<=0;
          emptyPantry += ss.foodStock[i]==0;
          }
        for(const auto& item:ss.merchantFood) {
          stock += item.second;
          emptyShops += item.second==0;
          }
        out << day << ',' << people << ',' << gold << ',' << ss.treasuryGold << ',' << food << ',' << stock
            << ',' << goods << ',' << broke << ',' << emptyPantry << ',' << sim.s.emitted << ',' << sim.s.decisions
            << ',' << ss.stats.pairedChats << ',' << ss.stats.tradesMeal << ',' << ss.stats.tradesFood << ','
            << ss.stats.shiftsPaid << ',' << ss.stats.tradesGoods << ',' << criticalFood << ',' << emptyShops
            << ',' << forageStarts << ',' << emptyDay << ',' << homes.members << ',' << homes.brokeWithAccess
            << ',' << homes.gold << ',' << homes.food << ',' << orders.escrow << ',' << orders.food << std::endl;
        }
      if(buyer) {
        buyer->events.close();
        buyer->sellers.close();
        }
      if(mealTrip)
        trips.close();
      out.close();
      if(access)
        workOut.close();
      if(flows)
        std::printf("duty: eligible %llu, changed %llu, planned travel %lld s, completed handoffs %llu\n",
                    (unsigned long long)trial.eligible,(unsigned long long)trial.changed,
                    (long long)trial.plannedTravel,(unsigned long long)sim.s.social.stats.shiftHandoffs);
      return EXIT_SUCCESS;
      }

    const auto journalPath = outDir/"society-day.journal";
    const auto marksPath   = outDir/"society-marks.csv";
    std::ofstream journal(journalPath,std::ios::binary), marksFile(marksPath,std::ios::binary);
    if(!journal || !marksFile)
      throw std::runtime_error("cannot create the output in "+outDir.string());

    std::ofstream traceFile;
    if(traceIdx!=Society::NoNpc)
      traceFile.open(outDir/"society-trace.txt",std::ios::binary);

    std::string jbytes = Society::Journal::header(w,seed,decide ? policy : std::string());
    std::string mbytes = Society::Marks::header(w,decide);
    const auto drainAndRecord = [&]() {
      const auto evs = Society::drainEvents(sim);
      Society::Journal::append(jbytes,evs);
      if(traceIdx!=Society::NoNpc) {
        for(const auto& e:evs)
          if(e.npc==traceIdx)
            traceFile << Society::formatTraceLine(w,e) << '\n';
        }
      };
    playTo(w.startTime());
    drainAndRecord();
    Society::Marks::append(mbytes,sim);

    const Society::Time start = w.startTime();
    const Society::Time marksPerDay = Society::DaySeconds/Society::Marks::Period;
    double   simTotal = 0, writeTotal = 0;
    uint64_t events = sim.s.emitted, journalBytes = 0, marks = 1;
    for(unsigned long day=0; day<days; ++day) {
      const uint64_t eventsBefore = sim.s.emitted;
      double simDay = 0;
      for(Society::Time k=1; k<=marksPerDay; ++k) {
        const auto t = start+(Society::Time(day)*marksPerDay+k)*Society::Marks::Period;
        from = Clock::now();
        playTo(t);
        simDay += since(from);
        drainAndRecord();
        Society::Marks::append(mbytes,sim);
        ++marks;
        }
      from = Clock::now();
      journalBytes += jbytes.size();
      write(journal,jbytes);
      write(marksFile,mbytes);
      writeTotal += since(from);
      simTotal   += simDay;
      events      = sim.s.emitted;
      std::printf("day %lu: %llu events, %.2f ms\n",day+1,(unsigned long long)(sim.s.emitted-eventsBefore),simDay*1000.0);
      std::fflush(stdout);
      }
    journal.close();
    marksFile.close();
    if(decide)
      std::printf("policy %s: %llu decisions, %llu rows answered by the policy, menus around %zu waynet points\n",
                  policy.c_str(),(unsigned long long)sim.s.decisions,(unsigned long long)rows,sim.nearby.built());
    if(Society::socialEnabled(sim)) {
      const auto& st = sim.s.social.stats;
      std::printf("social: duty_groups %zu, paired_chats %llu (joins %llu, acc %llu / dec %llu), gossips %llu, "
                  "trades (meal %llu / food %llu / goods %llu), helps %llu, tasks (created %llu / done %llu / fail %llu / del %llu), "
                  "conflicts %llu (amends %llu), alerts %llu, handoffs %llu (shifts_paid %llu), steals %llu (caught %llu)\n",
                  sim.s.social.dutyGroups.size(),(unsigned long long)st.pairedChats,(unsigned long long)st.groupJoins,
                  (unsigned long long)st.proposalsAccepted,(unsigned long long)st.proposalsDeclined,
                  (unsigned long long)st.gossipsPassed,(unsigned long long)st.tradesMeal,(unsigned long long)st.tradesFood,
                  (unsigned long long)st.tradesGoods,(unsigned long long)st.helpsGiven,(unsigned long long)st.tasksCreated,
                  (unsigned long long)st.tasksCompleted,(unsigned long long)st.tasksFailed,(unsigned long long)st.tasksDelegated,
                  (unsigned long long)st.conflicts,(unsigned long long)st.amends,(unsigned long long)st.alerts,
                  (unsigned long long)st.shiftHandoffs,(unsigned long long)st.shiftsPaid,
                  (unsigned long long)st.stealsAttempted,(unsigned long long)st.stealsCaught);
      }
    std::printf("%lu days, seed %llu: %llu events, %llu queue pops, path searches %zu (cached pairs %zu); "
                "simulation %.3f s (%.2f ms per day, %.0f events/s); journal %s %llu bytes, marks %s %llu marks, "
                "write %.2f s\n",
                days,seed,(unsigned long long)events,(unsigned long long)sim.s.processed,sim.paths.searches(),
                sim.paths.cached(),simTotal,simTotal*1000.0/double(days),simTotal>0 ? double(events)/simTotal : 0.0,
                journalPath.string().c_str(),(unsigned long long)journalBytes,marksPath.string().c_str(),
                (unsigned long long)marks,writeTotal);
    return EXIT_SUCCESS;
    }
  catch(const std::exception& e) {
    std::fprintf(stderr,"gothic-society-day: %s\n",e.what());
    return EXIT_FAILURE;
    }
  }
