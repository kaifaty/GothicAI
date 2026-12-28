// Standalone S6-a social simulation contract (links only society-core, zero game data required).
// Verifies every architectural invariant locked in reports/society/2026-12-15-social-policy-architecture/README.md:
// - Struct compactness (RelationSlot=12B, BeliefSlot=16B, Task=32B, Pending=12B) & hot state budget;
// - Equal simulation of ALL human NPCs (no static plot-NPC ban);
// - RelationSlot tiered caps (16 ordinary / 32 hub), Pinned/ActiveDebt eviction protection, PlayerId unification, lazy decay;
// - BeliefSlot deduplication, toldCount <= 3, TTL expiry (3d everyday / 14d major), Traveler v2 migration (up to 4 beliefs);
// - 3-resource economy (gold, food_stock, goods_stock), dynamic supply-driven prices, merchant aff <= -50 hard refusal;
// - Paired protocol: Approach -> 2-option Respond [Accept, Decline] -> PairedActivity, simultaneous merge, JoinChat up to 4;
// - Universal DutyGroup staggered shifts, proportional pay, ShiftHandoff belief transfer;
// - Personality-gated Steal (honesty <= 2) + witness Belief(Theft);
// - Validated Patch API (Hero -> Diego -> Lester task chain, StaleSeq rejection, InsufficientResource rejection);
// - Snapshot / serialize v5 / deserialize bit-for-bit replay determinism & trace formatting.
#include "../game/societyduration.h"
#include "society/core.h"
#include "society/journal.h"
#include "society/society.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool cond, const std::string& msg) {
  if(!cond) {
    std::printf("FAIL: %s\n",msg.c_str());
    ++failures;
    }
  }

// Synthetic 8-NPC town with innkeeper, merchant, farmer, 2 guards on a 24/7 post, 2 townsfolk (including a thief),
// and a plot leader (Hagen) — exercises every S6-a mechanic in milliseconds.
const char* SyntheticWorld = R"JSON({
  "format": "society-world",
  "version": 3,
  "world": "SOCIAL_TEST.ZEN",
  "data_fingerprint": "0000000000000000000000000000000000000000000000000000000000000001",
  "engine_commit": "test",
  "start": {"day": 0, "minute": 480},
  "clock": {"game_seconds_per_real_second": 14.5},
  "movement": {"walk_cm_per_s": 115.0, "run_cm_per_s": 345.0, "source": "synthetic"},
  "waypoints": [
    {"id": 0, "name": "WP_SQUARE",  "pos": [0.0, 0.0, 0.0],    "freepoint": false, "near_waypoint": null, "room": null},
    {"id": 1, "name": "WP_TAVERN",  "pos": [600.0, 0.0, 0.0],  "freepoint": false, "near_waypoint": null, "room": "TAVERN"},
    {"id": 2, "name": "WP_GATE",    "pos": [-600.0, 0.0, 0.0], "freepoint": false, "near_waypoint": null, "room": null},
    {"id": 3, "name": "WP_BARRACKS","pos": [-900.0, 0.0, 0.0], "freepoint": false, "near_waypoint": null, "room": "BARRACKS"},
    {"id": 4, "name": "WP_FIELD",   "pos": [0.0, 0.0, 800.0],  "freepoint": false, "near_waypoint": null, "room": null},
    {"id": 5, "name": "FP_SMALLTALK_01", "pos": [100.0, 0.0, 0.0], "freepoint": true, "near_waypoint": 0, "room": null},
    {"id": 6, "name": "FP_CAMPFIRE_01",  "pos": [550.0, 0.0, 50.0], "freepoint": true, "near_waypoint": 1, "room": null}
  ],
  "rooms": [
    {"name": "BARRACKS", "owner_npc": null, "owner_guild": 2},
    {"name": "TAVERN",   "owner_npc": null, "owner_guild": null}
  ],
  "edges": [
    [0, 1, 600],
    [0, 2, 600],
    [0, 4, 800],
    [1, 0, 600],
    [2, 0, 600],
    [2, 3, 300],
    [3, 2, 300],
    [4, 0, 800]
  ],
  "objects": [
    {"id": 0, "vob": "BED_1", "scheme": "BEDHIGH", "focus": "", "pos": [-900.0,0.0,0.0], "waypoint": 3, "owner_npc": null, "owner_guild": null, "room": "BARRACKS", "container": false},
    {"id": 1, "vob": "BED_2", "scheme": "BEDHIGH", "focus": "", "pos": [600.0,0.0,0.0],  "waypoint": 1, "owner_npc": null, "owner_guild": null, "room": "TAVERN",   "container": false},
    {"id": 2, "vob": "BENCH_1","scheme": "BENCH",  "focus": "", "pos": [0.0,0.0,0.0],    "waypoint": 0, "owner_npc": null, "owner_guild": null, "room": null,       "container": false},
    {"id": 3, "vob": "STOVE_1","scheme": "STOVE",  "focus": "", "pos": [600.0,0.0,0.0],  "waypoint": 1, "owner_npc": null, "owner_guild": null, "room": "TAVERN",   "container": false}
  ],
  "npcs": [
    {"id": "VLK_400_CARDIF", "key": "VLK_400_CARDIF#0", "name": "Cardif", "guild": 3, "person": true, "start_waypoint": 1, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 1, "waypoint_name": "WP_TAVERN"}]},
    {"id": "VLK_409_ZURIS",  "key": "VLK_409_ZURIS#0",  "name": "Zuris",  "guild": 3, "person": true, "start_waypoint": 0, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 0, "waypoint_name": "WP_SQUARE"}]},
    {"id": "BAU_900_LOBART", "key": "BAU_900_LOBART#0", "name": "Lobart", "guild": 8, "person": true, "start_waypoint": 4, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [
       {"start": 480, "end": 960,  "state": "ZS_PICK_FP",  "waypoint": 4, "waypoint_name": "WP_FIELD"},
       {"start": 960, "end": 1380, "state": "ZS_STAND_WP", "waypoint": 0, "waypoint_name": "WP_SQUARE"},
       {"start": 1380,"end": 480,  "state": "ZS_GOTOBED",  "waypoint": 1, "waypoint_name": "WP_TAVERN"}
     ]},
    {"id": "MIL_301_GUARD_A","key": "MIL_301_GUARD_A#0","name": "Pablo",  "guild": 2, "person": true, "start_waypoint": 2, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_GUARDING", "waypoint": 2, "waypoint_name": "WP_GATE"}]},
    {"id": "MIL_302_GUARD_B","key": "MIL_302_GUARD_B#0","name": "Mika",   "guild": 2, "person": true, "start_waypoint": 2, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_GUARDING", "waypoint": 2, "waypoint_name": "WP_GATE"}]},
    {"id": "VLK_410_DIEGO",  "key": "VLK_410_DIEGO#0",  "name": "Diego",  "guild": 3, "person": true, "start_waypoint": 0, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 0, "waypoint_name": "WP_SQUARE"}]},
    {"id": "VLK_411_LESTER", "key": "VLK_411_LESTER#0", "name": "Lester", "guild": 3, "person": true, "start_waypoint": 0, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 0, "waypoint_name": "WP_SQUARE"}]},
    {"id": "PAL_200_HAGEN",  "key": "PAL_200_HAGEN#0",  "name": "Hagen",  "guild": 1, "person": true, "start_waypoint": 0, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 0, "waypoint_name": "WP_SQUARE"}]}
  ]
})JSON";

const char* SyntheticConfig = R"JSON({
  "format": "society-config",
  "version": 1,
  "needs": [
    {"id": "food",    "name": "food",    "empty_hours": 16, "low": 0.4,  "critical": 0.15, "start": 1.0, "awake_only": false},
    {"id": "sleep",   "name": "sleep",   "empty_hours": 20, "low": 0.35, "critical": 0.1,  "start": 1.0, "awake_only": true},
    {"id": "safety",  "name": "safety",  "empty_hours": 96, "low": 0.4,  "critical": 0.15, "start": 1.0, "awake_only": true},
    {"id": "social",  "name": "social",  "empty_hours": 12, "low": 0.5,  "critical": 0.15, "start": 0.4, "awake_only": true},
    {"id": "work",    "name": "work",    "empty_hours": 14, "low": 0.3,  "critical": 0.1,  "start": 1.0, "awake_only": true},
    {"id": "leisure", "name": "leisure", "empty_hours": 24, "low": 0.3,  "critical": 0.1,  "start": 1.0, "awake_only": true}
  ],
  "states": [
    {"state": "ZS_GOTOBED",        "kind": "anchor", "asleep": false, "fill_hours": {}},
    {"state": "ZS_SLEEP",          "kind": "anchor", "asleep": true,  "fill_hours": {"sleep": 8}},
    {"state": "ZS_STAND_GUARDING", "kind": "anchor", "asleep": false, "fill_hours": {"work": 2}},
    {"state": "ZS_PICK_FP",        "kind": "anchor", "asleep": false, "fill_hours": {"work": 2}},
    {"state": "ZS_COOK_STOVE",     "kind": "anchor", "asleep": false, "fill_hours": {"work": 2, "food": 1}},
    {"state": "ZS_STAND_WP",       "kind": "free",   "asleep": false, "fill_hours": {}},
    {"state": "ZS_SMALLTALK",      "kind": "free",   "asleep": false, "fill_hours": {"social": 1}},
    {"state": "ZS_SIT_BENCH",      "kind": "free",   "asleep": false, "fill_hours": {"leisure": 3}},
    {"state": "ZS_SIT_CAMPFIRE",   "kind": "free",   "asleep": false, "fill_hours": {"social": 3, "leisure": 3}},
    {"state": "ZS_STAND_EATING",   "kind": "free",   "asleep": false, "fill_hours": {"food": 1}}
  ],
  "object_kinds": [
    {"kind": "bed",       "schemes": ["BEDHIGH"], "freepoints": [],              "state": "ZS_SLEEP",        "fill_hours": {"sleep": 8}, "capacity": 1, "minutes": 480},
    {"kind": "bench",     "schemes": ["BENCH"],   "freepoints": [],              "state": "ZS_SIT_BENCH",    "fill_hours": {"leisure": 3},"capacity": 1, "minutes": 60},
    {"kind": "stove",     "schemes": ["STOVE"],   "freepoints": [],              "state": "ZS_COOK_STOVE",   "fill_hours": {"work": 2, "food": 1}, "capacity": 2, "minutes": 60},
    {"kind": "smalltalk", "schemes": [],          "freepoints": ["FP_SMALLTALK"],"state": "ZS_SMALLTALK",    "fill_hours": {"social": 1},"capacity": 1, "minutes": 30},
    {"kind": "campfire",  "schemes": [],          "freepoints": ["FP_CAMPFIRE"], "state": "ZS_SIT_CAMPFIRE", "fill_hours": {"social": 3, "leisure": 3}, "capacity": 4, "minutes": 60}
  ],
  "decisions": {
    "menu": 32,
    "travel_limit_min": 60,
    "min_dwell_min": 10,
    "recheck_min": 30,
    "posts_release_for_needs": true,
    "post_states": ["ZS_STAND_GUARDING"],
    "no_needs_guilds": [59],
    "protected": null,
    "guild_names": {"GIL_PAL": 1, "GIL_MIL": 2, "GIL_VLK": 3, "GIL_BAU": 8},
    "teacher": {
      "n": 4, "m": 2,
      "weights": {"food": 1, "sleep": 1, "safety": 1, "social": 1, "work": 1, "leisure": 1},
      "horizon_min": 60, "travel_cost_per_min": 0.005, "inertia": 0.05, "temperature": 0.0, "top": 1
    }
  },
  "traits": {
    "cards": null,
    "scales": ["greed", "honesty", "courage", "talk", "pushy", "strangers"],
    "middle": 3,
    "noise": 0.0,
    "decay": [{"scale": "talk", "need": "social", "per_point": 0.15}]
  },
  "social": {
    "enabled": true,
    "off_duty_state": "ZS_STAND_WP",
    "talk_state": "ZS_SMALLTALK",
    "meal_state": "ZS_STAND_EATING",
    "merchant_ids": ["ZURIS"],
    "innkeeper_ids": ["CARDIF"],
    "food_states": ["PICK_FP"],
    "guild_roles": [
      {"guilds": [1, 2, 4, 5, 14], "role": "salaried", "duty": "guard"},
      {"guilds": [8], "role": "producer", "duty": "laborer"}
    ],
    "equal_simulation": true,
    "paired_social_only": true,
    "start_gold": 30,
    "start_food": 2,
    "base_meal_price": 6,
    "base_food_price": 8,
    "base_goods_price": 16,
    "default_shift_pay": 25,
    "shift_hours": 8,
    "chat_range_min": 15,
    "gossip_range_min": 30,
    "task_range_min": 60,
    "pair_cooldown_min": 60,
    "steal_cooldown_hours": 12,
    "gossip_ttl_days": 3,
    "major_ttl_days": 14,
    "merchant_refuse_aff": -50,
    "merchant_target_food": 20
  }
})JSON";

void runTo(Society::Sim& sim, Society::Time horizon) {
  Society::DecisionBatch batch;
  std::vector<Society::Choice> choices;
  while(Society::advanceToMenu(sim,batch,horizon)>0) {
    Society::teacher(sim,batch,choices);
    Society::act(sim,choices);
    }
  }

} // namespace

int main() {
  try {
    auto w = Society::parseWorld(SyntheticWorld,SyntheticConfig);
    w.exportHash = 0x123456789ABCDEF0ull; // allow serialize/deserialize test

    // 1. Equal simulation: ALL 8 human NPCs decide (including Hagen, guards, innkeeper, merchant).
    for(uint32_t i=0; i<w.npcs.size(); ++i)
      check(Society::decides(w,i),"equal_simulation: npc "+w.npcs.id[i]+" must decide");

    Society::SimConfig cfg;
    cfg.seed = 42;
    cfg.decisions = true;
    auto sim = Society::makeSim(w,cfg);
    check(Society::socialEnabled(sim),"social must be enabled");

    // Paired worlds must differ in assignments without silently changing starting capital.
    {
    std::string source = SyntheticConfig;
    source.insert(source.find(R"("enabled": true)"),R"("uniform_start": true, "strict_economy": true, )");
    const auto paired = Society::parseWorld(SyntheticWorld,source);
    const auto town = Society::makeSim(paired,cfg);
    const auto& stock = town.s.social;
    for(uint32_t i=0; i<paired.npcs.size(); ++i)
      check(stock.gold[i]==paired.config.social.startGold && stock.foodStock[i]==paired.config.social.startFood &&
            stock.goodsStock[i]==1 && stock.foodCargo[i]==0,"uniform stock must not depend on occupation");
    check(stock.merchantFood.at(0)==0 && stock.merchantFood.at(1)==0 && sim.s.social.merchantFood.at(0)>0 &&
          sim.s.social.gold[1]==4*w.config.social.startGold,"only the uniform start removes shop endowments");
    }

    // 2. Tiered relation caps (32 hubs, 16 ordinary) + DutyGroup creation for Pablo(3) & Mika(4).
    check(sim.s.social.relCap[0]==Society::HubRelCap,"Cardif (innkeeper) must have 32 relation cap");
    check(sim.s.social.relCap[1]==Society::HubRelCap,"Zuris (merchant) must have 32 relation cap");
    check(sim.s.social.relCap[5]==Society::OrdinaryRelCap,"Diego must have 16 relation cap");
    check(sim.s.social.dutyGroups.size()==1,"Pablo & Mika must form 1 universal DutyGroup");
    check(sim.s.social.dutyGroupOf[3]==0 && sim.s.social.dutyGroupOf[4]==0,"guards assigned to DutyGroup 0");
    check(sim.s.social.dutyPhase[3]!=sim.s.social.dutyPhase[4],"guards must have staggered shift phases");
    check(w.offDutyState!=Society::NoState && sim.s.state[4]==w.offDutyState &&
          w.statePost[sim.s.state[3]],"only the current guard starts on the post");
    {
    auto watch = sim;
    Society::DayDurations duration(watch);
    duration.sample(watch);
    watch.s.flags[3] |= Society::Dead;
    duration.sample(watch);
    check(duration.required==2*Society::Marks::Period && duration.covered==Society::Marks::Period &&
          duration.vacant==Society::Marks::Period,"an absent guard leaves one interval vacant without reducing demand");
    check(duration.explicitMembers[0]==2 && duration.duty[0].demand==duration.required &&
          duration.duty[0].attended==duration.covered,"both guards share one continuous post");
    auto split = w;
    watch = sim;
    watch.world = &split;
    watch.s.place[3] = 0;
    ++split.points.component[0];
    duration.reset();
    duration.sample(watch);
    watch.s.needLevel[3*Society::needCount(w)+w.socialIdx.needFood] = 0;
    duration.sample(watch);
    check(duration.duty[0].noRoute==Society::Marks::Period && duration.duty[0].hunger==Society::Marks::Period,
          "disconnected post and hunger are separate misses even when both apply");
    }
    {
    // Stretch the field entry to 13 hours, leaving its evening and night off the new schedule.
    auto farm = w;
    const auto field = farm.entryIndex(2,0);
    farm.routines.end[field] = farm.routines.start[field+1] = 21*60;
    auto town = Society::makeSim(farm,cfg);
    const auto g = town.s.social.dutyGroupOf[2];
    check(g!=Society::NoDutyGroup && town.s.social.dutyGroups[g].memberCount==1,"long field work needs relief");
    Society::DayDurations duration(town);
    town.s.social.dutyGroups[g].memberCount = 0;
    duration.sample(town);
    town.s.now += 13*3600;
    duration.sample(town);
    check(duration.posts[g].vacant==2*Society::Marks::Period && duration.duty[g].demand==Society::Marks::Period &&
          !duration.duty[g].attended,"a resignation leaves authored hours open, with both legacy vacancies visible");
    duration.reset();
    check(!duration.duty[g].demand && !duration.posts[g].required,"daily reset clears both series");
    }
    check(Society::dutyPartner(sim,3)==4,"Pablo's duty partner must be Mika");
    check(Society::findRelation(sim,3,4)!=nullptr &&
          (Society::findRelation(sim,3,4)->roleBits & Society::RelPinned)!=0,"shift partners must be Pinned");

    // 3. Relation eviction protection (Pinned + PlayerId) and overflow handling.
    Society::upsertRelation(sim,5,Society::PlayerId,50,+20,+30,0,Society::RelPinned);
    for(uint32_t fake=100; fake<130; ++fake)
      Society::upsertRelation(sim,5,fake,10,+1,0,0,0);
    check(sim.s.social.relCount[5]==Society::OrdinaryRelCap,"ordinary cap 16 must hold");
    check(Society::findRelation(sim,5,Society::PlayerId)!=nullptr,"Pinned PlayerId relation must never be evicted");

    // 4. Belief deduplication, TTL, and Traveler v2 migration (up to 4 beliefs).
    for(uint8_t k=1; k<=5; ++k) {
      Society::BeliefSlot b;
      b.subject  = 2;
      b.object   = k;
      b.timeMin  = uint32_t(sim.s.now/60)+k;
      b.kind     = uint8_t(Society::BeliefKind::Theft);
      b.source   = uint8_t(Society::BeliefSource::Saw);
      b.strength = uint8_t(200+k*5);
      check(Society::addBelief(sim,5,b),"addBelief unique slot");
      }
    check(Society::beliefsOf(sim,5).size()==5,"Diego holds 5 distinct beliefs");
    // Duplicate with lower strength must be ignored.
    {
      Society::BeliefSlot dup = Society::beliefsOf(sim,5)[0];
      dup.strength = 50;
      check(!Society::addBelief(sim,5,dup),"weaker duplicate belief must be ignored");
    }
    auto trav = Society::exportTraveler(sim,5,5005);
    check(trav.hasSocial,"Traveler v2 must carry social state");
    check(trav.beliefCount==Society::TravelerBeliefs,"Traveler v2 carries 4 freshest beliefs");
    auto guestSlot = Society::importTraveler(sim,trav,0,1);
    check(Society::beliefsOf(sim,guestSlot).size()==Society::TravelerBeliefs,"imported guest keeps 4 beliefs");

    // Reset fresh sim for live multi-day simulation, economy, paired chat, Patch & serialization!
    sim = Society::makeSim(w,cfg);

    // 5. Dynamic supply-driven pricing + merchant aff <= -50 hard refusal + standalone smalltalk masked out.
    const int32_t normalPrice = Society::mealPrice(sim,0);
    sim.s.social.merchantFood[0] = 4; // scarce!
    const int32_t scarcePrice = Society::mealPrice(sim,0);
    check(scarcePrice>normalPrice,"scarce stock must raise dynamic meal price");
    sim.s.social.merchantFood[0] = 20;

    // Hostile customer (merchant aff <= -50) must be masked out from trading with Cardif (0) AND standalone smalltalk must never be offered!
    Society::upsertRelation(sim,0,5,100,-80,-40,0);
    {
      Society::DecisionBatch b;
      Society::advance(sim,b,w.startTime());
      bool sawCardifTrade = false;
      bool sawStandaloneSmalltalk = false;
      const size_t K = b.stride;
      for(size_t r=0; r<b.size(); ++r) {
        if(b.npc[r]!=5)
          continue;
        for(size_t j=0; j<b.count[r]; ++j) {
          if(!b.mask[r*K+j])
            continue;
          const auto& o = b.menu[r*K+j];
          if(o.type==Society::OptionType::Social &&
             (o.socialAction==Society::SocialAction::TradeBuyMeal ||
              o.socialAction==Society::SocialAction::TradeBuyFood ||
              o.socialAction==Society::SocialAction::TradeSellGoods) &&
             o.targetNpc==0)
            sawCardifTrade = true;
          if(o.type!=Society::OptionType::Social && o.kind<w.config.objectKinds.id.size() &&
             w.config.objectKinds.id[o.kind]=="smalltalk")
            sawStandaloneSmalltalk = true;
          }
        }
      check(!sawCardifTrade,"merchant with aff <= -50 must hard-refuse trade in menu");
      check(!sawStandaloneSmalltalk,"standalone smalltalk must be masked out when social.enabled");
    }

    // 5b. Personality-gated Steal: honest NPC (middle=3) never sees Steal even when starving/broke;
    // dishonest NPC (honesty=1, greed=5) DOES see Steal & executes it!
    {
      auto wThief = w;
      // Set Diego (5) honesty=1, greed=5 in trait scales; Lester (6) stays middle (3,3).
      size_t hIdx = 0, gIdx = 0;
      for(size_t k=0; k<wThief.config.scales.size(); ++k) {
        if(wThief.config.scales[k]=="honesty") hIdx = k;
        if(wThief.config.scales[k]=="greed")   gIdx = k;
        }
      wThief.npcScale.assign(wThief.npcs.size()*wThief.config.scales.size(),uint8_t(wThief.config.middle));
      wThief.npcScale[5*wThief.config.scales.size()+hIdx] = 1;
      wThief.npcScale[5*wThief.config.scales.size()+gIdx] = 5;
      auto simT = Society::makeSim(wThief,cfg);
      simT.s.social.gold[5] = 0;
      simT.s.social.foodStock[5] = 0;
      simT.s.social.gold[6] = 0;
      simT.s.social.foodStock[6] = 0;
      Society::DecisionBatch b;
      Society::advance(simT,b,wThief.startTime());
      bool thiefSawSteal = false, honestSawSteal = false;
      const size_t K = b.stride;
      for(size_t r=0; r<b.size(); ++r) {
        for(size_t j=0; j<b.count[r]; ++j) {
          if(!b.mask[r*K+j]) continue;
          const auto& o = b.menu[r*K+j];
          if(o.type==Society::OptionType::Social && o.socialAction==Society::SocialAction::Steal) {
            if(b.npc[r]==5) thiefSawSteal = true;
            if(b.npc[r]==6) honestSawSteal = true;
            }
          }
        }
      check(thiefSawSteal,"dishonest greedy NPC (honesty<=2, greed>=4) must see Steal");
      check(!honestSawSteal,"honest NPC (honesty>=3) must NEVER see Steal");
    }

    // 5c. RespondDecline + pair cooldown: hostile Lester (-90 aff) declines Diego's chat proposal.
    {
      auto simD = Society::makeSim(w,cfg);
      Society::upsertRelation(simD,6,5,100,-90,-80,0); // Lester hates Diego
      Society::upsertRelation(simD,5,6,100,+80,+80,0); // Diego likes Lester
      Society::DecisionBatch b;
      std::vector<Society::Choice> ch;
      bool declined = false;
      const Society::Time tEnd = w.startTime()+4*3600;
      while(Society::advance(simD,b,tEnd)>0) {
        Society::teacher(simD,b,ch);
        // Force Diego to pick Chat with Lester when offered so we specifically exercise Lester's Respond!
        const size_t K = b.stride;
        for(size_t r=0; r<b.size(); ++r) {
          if(b.npc[r]==5) {
            for(size_t j=0; j<b.count[r]; ++j)
              if(b.mask[r*K+j] && b.menu[r*K+j].type==Society::OptionType::Social &&
                 b.menu[r*K+j].socialAction==Society::SocialAction::Chat && b.menu[r*K+j].targetNpc==6) {
                ch[r].option = uint16_t(j);
                break;
                }
            }
          }
        Society::act(simD,ch);
        if(simD.s.social.stats.proposalsDeclined>0) {
          declined = true;
          break;
          }
        }
      check(declined,"hostile target must choose RespondDecline in 2-option Respond menu");
    }

    // 5d. Hero -> Diego -> Lester task delegation chain: completing child task completes parent task!
    {
      auto simC = Society::makeSim(w,cfg);
      Society::Patch pParent;
      pParent.kind      = Society::PatchKind::CreateTask;
      pParent.npc       = 5;
      pParent.otherNpc  = Society::PlayerId;
      pParent.subKind   = uint8_t(Society::TaskKind::Directive);
      pParent.point     = 1;
      pParent.minutes   = 240;
      pParent.goldDelta = 30;
      Society::PatchResult rParent;
      Society::patch(simC,{&pParent,1},{&rParent,1});
      Society::Patch pChild;
      pChild.kind       = Society::PatchKind::CreateTask;
      pChild.npc        = 6; // Lester
      pChild.otherNpc   = 5; // Diego
      pChild.parentTask = rParent.createdId;
      pChild.subKind    = uint8_t(Society::TaskKind::Directive);
      pChild.point      = 1;
      pChild.minutes    = 180;
      pChild.goldDelta  = 15;
      Society::PatchResult rChild;
      Society::patch(simC,{&pChild,1},{&rChild,1});
      // Give Lester a high reward urgency & run 4 hours; Lester completes child -> parent also completes!
      runTo(simC,w.startTime()+4*3600);
      check(simC.s.social.tasks[rChild.createdId].status==uint8_t(Society::TaskStatus::Done),
            "delegated child task must complete");
      check(simC.s.social.tasks[rParent.createdId].status==uint8_t(Society::TaskStatus::Done),
            "completing child task must auto-complete parent task");
    }

    // Reset clean sim for 3-day test + checkpoint determinism.
    sim = Society::makeSim(w,cfg);

    // 6. Validated Patch API: stale seq rejected, Hero -> Diego -> Lester task chain works.
    Society::Patch pStale;
    pStale.kind        = Society::PatchKind::CreateTask;
    pStale.expectedSeq = sim.s.seq+999;
    pStale.npc         = 5;
    Society::PatchResult rStale;
    Society::patch(sim,{&pStale,1},{&rStale,1});
    check(rStale.status==Society::PatchRejectReason::StaleSeq,"Patch with stale seq must be rejected");

    Society::Patch pInsuff;
    pInsuff.kind      = Society::PatchKind::TransferResource;
    pInsuff.npc       = 5;
    pInsuff.goldDelta = -9999;
    Society::PatchResult rInsuff;
    Society::patch(sim,{&pInsuff,1},{&rInsuff,1});
    check(rInsuff.status==Society::PatchRejectReason::InsufficientResource,"Patch overdrawing gold must be rejected");

    Society::Patch pTask;
    pTask.kind      = Society::PatchKind::CreateTask;
    pTask.expectedSeq = sim.s.seq;
    pTask.npc       = 5; // Diego
    pTask.otherNpc  = Society::PlayerId;
    pTask.subKind   = uint8_t(Society::TaskKind::Directive);
    pTask.point     = 1; // WP_TAVERN
    pTask.minutes   = 180;
    pTask.goldDelta = 20;
    Society::PatchResult rTask;
    Society::patch(sim,{&pTask,1},{&rTask,1});
    check(rTask.status==Society::PatchRejectReason::Ok && rTask.createdId!=Society::NoTask,"Patch CreateTask succeeds");

    // Seed a fresh Theft belief on Diego so gossip propagates during simulation.
    {
      Society::BeliefSlot b;
      b.subject  = 2;
      b.object   = 0;
      b.timeMin  = uint32_t(sim.s.now/60);
      b.kind     = uint8_t(Society::BeliefKind::Theft);
      b.source   = uint8_t(Society::BeliefSource::Saw);
      b.strength = 240;
      Society::addBelief(sim,5,b);
    }

    // 7. Run 3 game days with checkpoint & replay verification mid-run!
    const Society::Time start = w.startTime();
    runTo(sim,start+Society::DaySeconds);
    // Drain journal before serialize.
    auto ev1 = Society::drainEvents(sim);
    check(!ev1.empty(),"day 1 must emit events");
    const std::string sampleTrace = Society::formatTraceLine(w,ev1.front());
    check(!sampleTrace.empty(),"formatTraceLine produces non-empty output");

    const std::string ckpt = Society::serialize(sim);
    auto simCopy = Society::makeSim(w,cfg);
    Society::deserialize(simCopy,ckpt);
    check(simCopy.s.social.stats.pairedChats==sim.s.social.stats.pairedChats &&
          simCopy.s.social.stats.tradesMeal==sim.s.social.stats.tradesMeal,
          "v4 checkpoint must preserve SocialStats counters");

    runTo(sim,start+3*Society::DaySeconds);
    runTo(simCopy,start+3*Society::DaySeconds);
    const auto tailA = Society::drainEvents(sim);
    const auto tailB = Society::drainEvents(simCopy);
    check(tailA.size()==tailB.size(),"v4 checkpoint replay event count must match bit-for-bit");
    bool exact = tailA.size()==tailB.size();
    for(size_t i=0; i<tailA.size() && exact; ++i)
      if(tailA[i].time!=tailB[i].time || tailA[i].npc!=tailB[i].npc || tailA[i].kind!=tailB[i].kind ||
         tailA[i].a!=tailB[i].a || tailA[i].b!=tailB[i].b || tailA[i].c!=tailB[i].c)
        exact = false;
    check(exact,"v4 checkpoint replay tail events must match exactly");
    check(simCopy.s.social.stats.pairedChats==sim.s.social.stats.pairedChats &&
          simCopy.s.social.stats.tradesMeal==sim.s.social.stats.tradesMeal &&
          simCopy.s.social.stats.shiftsPaid==sim.s.social.stats.shiftsPaid,
          "v4 checkpoint replay final SocialStats must match exactly");

    // 9. Codex review regression tests (P1/P2 edge cases).
    {
      // 9a. encode() must handle active OptionType::Social without indexing objectKinds by SocialAction ID (e.g. Steal=18).
      auto simEnc = Society::makeSim(w,cfg);
      simEnc.s.social.gold[7] = 0;
      simEnc.s.social.foodStock[7] = 0;
      simEnc.s.mode[7] = uint8_t(Society::Mode::Chosen);
      auto& act = Society::allocChosenActivity(simEnc.s,7);
      act.type   = uint8_t(Society::OptionType::Social);
      act.kind   = uint16_t(Society::SocialAction::Steal); // 18 > 5 objectKinds
      act.point  = 0;
      act.object = 5;
      Society::DecisionBatch eb;
      eb.stride = w.config.decisions.menu;
      eb.npc.push_back(7);
      eb.cause.push_back(Society::CauseFreeEntry);
      eb.count.push_back(1);
      eb.menu.resize(eb.stride);
      eb.mask.resize(eb.stride,0);
      eb.mask[0] = 1;
      Society::encode(simEnc,eb);
      check(!eb.own.empty(),"encode() with active SocialAction Steal(18) must not crash or overflow");

      // 9b. Dead resident (syncActor dead=true) must be excluded from social options & proposals.
      auto simDead = Society::makeSim(w,cfg);
      Society::syncActor(simDead,6,{0,true}); // kill Lester (6)
      Society::DecisionBatch db;
      Society::advanceToMenu(simDead,db,w.startTime()+60);
      bool offersDead = false;
      for(size_t r=0; r<db.size(); ++r) {
        for(size_t j=0; j<db.count[r]; ++j) {
          const auto& opt = db.menu[r*db.stride+j];
          if(db.mask[r*db.stride+j] && opt.type==Society::OptionType::Social && opt.targetNpc==6)
            offersDead = true;
          }
        }
      check(!offersDead,"dead resident must never be offered as a social target");

      // 9c. FetchFood must not complete when executor holds 0 foodStock (and no food is available).
      auto simFF = Society::makeSim(w,cfg);
      for(auto& fs:simFF.s.social.foodStock) fs = 0;
      for(auto& g:simFF.s.social.gold) g = 0;
      Society::Patch pf;
      pf.kind      = Society::PatchKind::CreateTask;
      pf.npc       = 6; // Lester
      pf.otherNpc  = 5; // Diego
      pf.subKind   = uint8_t(Society::TaskKind::FetchFood);
      pf.point     = 0;
      pf.minutes   = 120;
      pf.goldDelta = 10;
      Society::PatchResult rpf;
      Society::patch(simFF,{&pf,1},{&rpf,1});
      runTo(simFF,w.startTime()+30*60);
      check(simFF.s.social.tasks[rpf.createdId].status!=uint8_t(Society::TaskStatus::Done) &&
            simFF.s.social.foodStock[5]==0,
            "FetchFood must not complete Done while executor has 0 foodStock");

      auto full = Society::makeSim(w,cfg);
      full.s.social.foodStock[5] = 16;
      Society::patch(full,{&pf,1},{&rpf,1});
      runTo(full,w.startTime()+60);
      check(full.s.social.foodStock[6]==2 && full.s.social.gold[6]==30 &&
            full.s.social.tasks[rpf.createdId].status==uint8_t(Society::TaskStatus::Active),
            "a full recipient cannot accept a paid delivery");

      // 9d. Duty shift boundary fires at 18:00 (06:00 + 12h for 2-guard DutyGroup), paying out phase-0 guard at 18:00.
      auto simDuty = Society::makeSim(w,cfg);
      uint32_t morningGuard = Society::NoNpc;
      for(uint32_t g: {3u, 4u}) // Pablo (3) & Mika (4)
        if(simDuty.s.social.dutyGroupOf[g]!=Society::NoDutyGroup && simDuty.s.social.dutyPhase[g]==0)
          morningGuard = g;
      check(morningGuard!=Society::NoNpc,"duty group must have phase-0 (06:00-18:00) guard");
      if(morningGuard!=Society::NoNpc) {
        const int32_t goldBefore = simDuty.s.social.gold[morningGuard];
        runTo(simDuty,18*3600+60); // 18:01 — right after 18:00 shift end!
        check(simDuty.s.social.gold[morningGuard]>goldBefore,
              "06:00-18:00 duty guard must receive shift payout at 18:00 boundary");
        }

      // 9e. Recycled guest slot must reset previous guest's beliefs and relations.
      auto simG = Society::makeSim(w,cfg);
      auto t1 = Society::exportTraveler(simG,5,5001);
      t1.beliefCount = 1;
      t1.beliefs[0] = Society::BeliefSlot{2,0,500,uint8_t(Society::BeliefKind::Theft),uint8_t(Society::BeliefSource::Saw),250,0};
      const uint32_t gSlot1 = Society::importTraveler(simG,t1,0,0);
      Society::upsertRelation(simG,gSlot1,5,100,+30,+20,0);
      check(!Society::beliefsOf(simG,gSlot1).empty() && Society::findRelation(simG,gSlot1,5)!=nullptr,
            "first guest has belief and relation");
      Society::syncActor(simG,gSlot1,{0,true}); // frees gSlot1 into freeGuests
      auto t2 = Society::exportTraveler(simG,6,5002);
      t2.beliefCount = 0;
      const uint32_t gSlot2 = Society::importTraveler(simG,t2,0,0);
      check(gSlot2==gSlot1,"freeGuests slot should be recycled");
      check(Society::beliefsOf(simG,gSlot2).empty() && Society::findRelation(simG,gSlot2,5)==nullptr,
            "recycled guest slot must not inherit previous guest's beliefs or relations");

      // 9f. Cancelling approaching A must not disrupt B's unrelated active session with C.
      auto simCancel = Society::makeSim(w,cfg);
      // Put B(6) and C(4) into an active paired session, and A(5) approaching B(6).
      const uint32_t bcPid = 0;
      simCancel.s.social.pairs.resize(2);
      auto& bc = simCancel.s.social.pairs[bcPid];
      bc.id = bcPid; bc.action = Society::SocialAction::Chat; bc.phase = Society::PairedPhase::Active;
      bc.initiator = 6; bc.participants[0] = 6; bc.participants[1] = 4; bc.count = 2;
      bc.point = 0; bc.deadline = Society::SimTime(w.startTime()+1200);
      simCancel.s.social.pairOf[6] = bcPid;
      simCancel.s.social.pairOf[4] = bcPid;
      simCancel.s.mode[6] = uint8_t(Society::Mode::Chosen);
      auto& actB = Society::allocChosenActivity(simCancel.s,6);
      actB.type = uint8_t(Society::OptionType::Social); actB.kind = uint16_t(Society::SocialAction::Chat);
      const uint32_t abPid = 1;
      auto& ab = simCancel.s.social.pairs[abPid];
      ab.id = abPid; ab.action = Society::SocialAction::Chat; ab.phase = Society::PairedPhase::Approaching;
      ab.initiator = 5; ab.participants[0] = 5; ab.participants[1] = 6; ab.count = 2;
      ab.point = 0; ab.deadline = Society::SimTime(w.startTime()+600);
      simCancel.s.social.pairOf[5] = abPid;
      Society::syncActor(simCancel,5,{0,false}); // cancels A's approach
      check(simCancel.s.social.pairOf[6]==bcPid && simCancel.s.mode[6]==uint8_t(Society::Mode::Chosen),
            "cancelling approaching A must leave B's active B-C session intact");

      // 9g. Merchant becoming hostile or moving away before arrival must cancel trade execution.
      auto simMerch = Society::makeSim(w,cfg);
      Society::syncActor(simMerch,5,{0,false}); // Diego at WP_SQUARE (0)
      Society::syncActor(simMerch,0,{1,false}); // Cardif (0) at WP_TAVERN (1)
      simMerch.s.social.gold[5] = 40;
      const int32_t diegoGold0 = simMerch.s.social.gold[5];
      const int32_t cardifStock0 = simMerch.s.social.merchantFood[0];
      Society::DecisionBatch mb;
      Society::advanceToMenu(simMerch,mb,w.startTime()+30);
      size_t diegoRow = mb.size();
      uint16_t mealOpt = 0xFFFF;
      for(size_t r=0; r<mb.size(); ++r) {
        if(mb.npc[r]==5) {
          diegoRow = r;
          for(size_t j=0; j<mb.count[r]; ++j) {
            const auto& opt = mb.menu[r*mb.stride+j];
            if(mb.mask[r*mb.stride+j] && opt.type==Society::OptionType::Social &&
               opt.socialAction==Society::SocialAction::TradeBuyMeal && opt.targetNpc==0) {
              mealOpt = uint16_t(j);
              break;
              }
            }
          }
        }
      check(diegoRow<mb.size() && mealOpt!=0xFFFF,"Diego must see TradeBuyMeal option for Cardif");
      if(diegoRow<mb.size() && mealOpt!=0xFFFF) {
        std::vector<Society::Choice> ch;
        Society::teacher(simMerch,mb,ch);
        ch[diegoRow].option = mealOpt;
        Society::act(simMerch,ch);
        // Make Cardif hostile and move him away while Diego walks to WP_TAVERN!
        Society::upsertRelation(simMerch,0,5,80,-80,-60,0);
        Society::syncActor(simMerch,0,{3,false});
        runTo(simMerch,w.startTime()+120);
        check(simMerch.s.social.gold[5]==diegoGold0 && simMerch.s.social.merchantFood[0]==cardifStock0,
              "trade must not execute if merchant moved away or became hostile before arrival");
        }

      // 9h. Exported native resident must be excluded from social options until returnHome().
      auto simExp = Society::makeSim(w,cfg);
      const auto expT = Society::exportTraveler(simExp,6,6006); // export Lester (6)
      Society::DecisionBatch expB;
      Society::advanceToMenu(simExp,expB,w.startTime()+60);
      bool offersAbsent = false;
      for(size_t r=0; r<expB.size(); ++r)
        for(size_t j=0; j<expB.count[r]; ++j)
          if(expB.mask[r*expB.stride+j] && expB.menu[r*expB.stride+j].type==Society::OptionType::Social &&
             expB.menu[r*expB.stride+j].targetNpc==6)
            offersAbsent = true;
      check(!offersAbsent,"exported native resident must not be offered as a social target");
      Society::Patch transfer;
      transfer.kind = Society::PatchKind::TransferResource;
      transfer.npc = 5; transfer.otherNpc = 6; transfer.goldDelta = 10;
      Society::PatchResult result;
      Society::patch(simExp,{&transfer,1},{&result,1});
      check(result.status==Society::PatchRejectReason::InvalidNpc && simExp.s.social.gold[5]==30,
            "a transfer cannot debit an absent resident");
      transfer.otherNpc = 9999;
      Society::patch(simExp,{&transfer,1},{&result,1});
      check(result.status==Society::PatchRejectReason::InvalidNpc,"unknown resident cannot fund a transfer");
      Society::returnHome(simExp,6,expT,0);
      check((simExp.s.flags[6] & Society::Absent)==0,"returnHome must clear Absent flag");

      // 9i. Assigning a second CreateTask to the same executor must terminate the displaced first task.
      auto simTwo = Society::makeSim(w,cfg);
      Society::Patch pt1{}, pt2{};
      pt1.kind = pt2.kind = Society::PatchKind::CreateTask;
      pt1.npc  = pt2.npc  = 5;
      pt1.otherNpc = pt2.otherNpc = Society::PlayerId;
      pt1.subKind  = pt2.subKind  = uint8_t(Society::TaskKind::Directive);
      pt1.point    = pt2.point    = 0;
      pt1.minutes  = pt2.minutes  = 15;
      Society::PatchResult rt1{}, rt2{};
      Society::patch(simTwo,{&pt1,1},{&rt1,1});
      pt2.point = uint32_t(w.points.size());
      Society::patch(simTwo,{&pt2,1},{&rt2,1});
      check(rt2.status==Society::PatchRejectReason::InvalidArgs &&
            simTwo.s.social.activeTask[5]==rt1.createdId,"an invalid directive must not replace a valid task");
      pt2.point = 0;
      Society::patch(simTwo,{&pt2,1},{&rt2,1});
      check(simTwo.s.social.tasks[rt1.createdId].status==uint8_t(Society::TaskStatus::Failed) &&
            simTwo.s.social.tasks[rt2.createdId].status==uint8_t(Society::TaskStatus::Active),
            "second CreateTask must mark displaced first task Failed instead of stranding it Active");

      // 9j. Switching state right after a shift-boundary payout must not double-count dutyWorkSec.
      auto simDbl = Society::makeSim(w,cfg);
      runTo(simDbl,18*3600+1); // 06:00-18:00 guard (3) paid at 18:00
      const uint32_t workAfterPay = simDbl.s.social.dutyWorkSec[3];
      const int32_t  goldAt18     = simDbl.s.social.gold[3];
      runTo(simDbl,30*3600+60); // guard (3) is off-shift 18:00-06:00 -> must NOT be paid again at 06:00!
      check(workAfterPay==0 && simDbl.s.social.gold[3]<=goldAt18,
            "off-shift guard must not receive duplicate duty payout from pre-boundary work");

      // 9k + 9l. Mutually selected Chat while 600 cm apart (Diego at WP_SQUARE, Cardif at WP_TAVERN)
      // must stay Approaching until arrival, then activate with ZS_SMALLTALK.
      auto simMut = Society::makeSim(w,cfg);
      Society::DecisionBatch mutB;
      Society::advanceToMenu(simMut,mutB,w.startTime()+30);
      size_t r5 = mutB.size(), r0 = mutB.size();
      uint16_t o5 = 0xFFFF, o0 = 0xFFFF;
      for(size_t r=0; r<mutB.size(); ++r) {
        if(mutB.npc[r]==5) {
          r5 = r;
          for(size_t j=0; j<mutB.count[r]; ++j)
            if(mutB.mask[r*mutB.stride+j] && mutB.menu[r*mutB.stride+j].type==Society::OptionType::Social &&
               mutB.menu[r*mutB.stride+j].socialAction==Society::SocialAction::Chat &&
               mutB.menu[r*mutB.stride+j].targetNpc==0) { o5 = uint16_t(j); break; }
          }
        if(mutB.npc[r]==0) {
          r0 = r;
          for(size_t j=0; j<mutB.count[r]; ++j)
            if(mutB.mask[r*mutB.stride+j] && mutB.menu[r*mutB.stride+j].type==Society::OptionType::Social &&
               mutB.menu[r*mutB.stride+j].socialAction==Society::SocialAction::Chat &&
               mutB.menu[r*mutB.stride+j].targetNpc==5) { o0 = uint16_t(j); break; }
          }
        }
      check(r5<mutB.size() && r0<mutB.size() && o5!=0xFFFF && o0!=0xFFFF,
            "separated Diego and Cardif must see mutual Chat options");
      if(r5<mutB.size() && r0<mutB.size() && o5!=0xFFFF && o0!=0xFFFF) {
        const auto& chatOpt = mutB.menu[r5*mutB.stride+o5];
        check(chatOpt.state<w.stateNames.size() && w.stateNames[chatOpt.state]=="ZS_SMALLTALK",
              "Chat option must resolve ZS_SMALLTALK even when stateNames is not globally sorted");
        std::vector<Society::Choice> ch;
        Society::teacher(simMut,mutB,ch);
        ch[r5].option = o5;
        ch[r0].option = o0;
        Society::act(simMut,ch);
        const uint32_t pid = simMut.s.social.pairOf[5];
        check(pid!=Society::NoPair && simMut.s.social.pairOf[0]==pid &&
              simMut.s.social.pairs[pid].phase==Society::PairedPhase::Approaching,
              "mutually selected Chat while 600 cm apart must remain Approaching until rendezvous");
        runTo(simMut,simMut.s.now+300);
        check(simMut.s.social.pairs[pid].phase==Society::PairedPhase::Active &&
              w.stateNames[simMut.s.state[5]]=="ZS_SMALLTALK",
              "mutual Chat must become Active with ZS_SMALLTALK once participants meet");
        }

      // 9m. Instantaneous need jump from critical (0.125) to normal (0.875) via meal must emit NeedThreshold Up events.
      auto simThr = Society::makeSim(w,cfg);
      simThr.s.social.gold[5] = 40;
      const size_t nN = Society::needCount(w);
      simThr.s.needLevel[5*nN+0] = 0.125; // food critical (zone 2)
      simThr.s.needZones[5*((nN+3)/4)] = uint8_t((simThr.s.needZones[5*((nN+3)/4)] & ~3u) | 2u);
      Society::drainEvents(simThr);
      Society::DecisionBatch tb;
      Society::advanceToMenu(simThr,tb,w.startTime()+30);
      size_t tr5 = tb.size(); uint16_t mealJ = 0xFFFF;
      for(size_t r=0; r<tb.size(); ++r)
        if(tb.npc[r]==5) {
          tr5 = r;
          for(size_t j=0; j<tb.count[r]; ++j)
            if(tb.mask[r*tb.stride+j] && tb.menu[r*tb.stride+j].type==Society::OptionType::Social &&
               tb.menu[r*tb.stride+j].socialAction==Society::SocialAction::TradeBuyMeal) { mealJ = uint16_t(j); break; }
          }
      check(tr5<tb.size() && mealJ!=0xFFFF,"hungry Diego must see TradeBuyMeal");
      if(tr5<tb.size() && mealJ!=0xFFFF) {
        std::vector<Society::Choice> ch;
        Society::teacher(simThr,tb,ch);
        ch[tr5].option = mealJ;
        Society::act(simThr,ch);
        runTo(simThr,simThr.s.now+200); // Diego walks 600 cm to Cardif and eats meal
        const auto evs = Society::drainEvents(simThr);
        int up2 = 0, up1 = 0;
        for(const auto& e:evs)
          if(e.npc==5 && e.kind==Society::EventKind::NeedThreshold && e.reason==uint8_t(Society::NeedDirection::Up) && e.a==0) {
            if(e.b==2) ++up2;
            if(e.b==1) ++up1;
            }
        check(up2==1 && up1==1,"instantaneous meal food jump (0.125 -> 0.875) must emit Up(2) and Up(1) NeedThreshold events");
        }

      // 9n. Security: corrupted v4 checkpoint with out-of-bounds relOffset must be rejected before modifying sim.
      {
        auto simBad = Society::makeSim(w,cfg);
        runTo(simBad,w.startTime()+60);
        Society::drainEvents(simBad);
        simBad.s.social.relOffset[0] = uint32_t(simBad.s.social.relPool.size()) + 100u;
        const std::string badCkpt = Society::serialize(simBad); // validly checksummed, corrupted cross-ref!
        auto simTarget = Society::makeSim(w,cfg);
        bool rejected = false;
        try {
          Society::deserialize(simTarget,badCkpt);
          }
        catch(const std::invalid_argument&) {
          rejected = true;
          }
        check(rejected,"v4 checkpoint with out-of-bounds relOffset must be rejected");
      }

      // 9o. P1: Checkpoints containing Dead and Absent flags must serialize and deserialize cleanly.
      {
        auto simDA = Society::makeSim(w,cfg);
        runTo(simDA,w.startTime()+60);
        Society::syncActor(simDA,6,{0,true});          // Dead
        (void)Society::exportTraveler(simDA,5,5555);   // Absent
        Society::drainEvents(simDA);
        const std::string daCkpt = Society::serialize(simDA);
        auto simDA2 = Society::makeSim(w,cfg);
        Society::deserialize(simDA2,daCkpt);
        check((simDA2.s.flags[6] & Society::Dead)!=0 && (simDA2.s.flags[5] & Society::Absent)!=0,
              "checkpoint with Dead and Absent flags must restore cleanly");
      }

        // 9p. P2: Dead duty guard must not be woken by shift boundary at 18:00.
      {
        auto simDeadDuty = Society::makeSim(w,cfg);
        Society::syncActor(simDeadDuty,3,{2,true}); // kill Pablo (guard 3)
        Society::DecisionBatch ddb;
        Society::advanceToMenu(simDeadDuty,ddb,18*3600+60);
        bool deadAsked = false;
        for(uint32_t id:ddb.npc)
          if(id==3) deadAsked = true;
        check(!deadAsked,"dead DutyGroup guard must not be woken at 14:00 shift boundary");
      }

      // 9q. P2: DeliverNews without a belief must not complete Done; OverrideActivity(NoPoint) & food overflow rejected.
      {
        auto simMisc = Society::makeSim(w,cfg);
        Society::Patch dn{};
        dn.kind = Society::PatchKind::CreateTask; dn.npc = 6; dn.otherNpc = 5;
        dn.subKind = uint8_t(Society::TaskKind::DeliverNews); dn.point = 0; dn.minutes = 60; dn.goldDelta = 5;
        Society::PatchResult rdn{};
        Society::patch(simMisc,{&dn,1},{&rdn,1});
        runTo(simMisc,w.startTime()+30*60);
        check(simMisc.s.social.tasks[rdn.createdId].status!=uint8_t(Society::TaskStatus::Done),
              "DeliverNews without a valid belief must not complete Done");

        Society::Patch ov{};
        ov.kind = Society::PatchKind::OverrideActivity; ov.npc = 5; ov.point = Society::NoPoint;
        Society::PatchResult rov{};
        Society::patch(simMisc,{&ov,1},{&rov,1});
        check(rov.status==Society::PatchRejectReason::InvalidArgs,"OverrideActivity without waypoint must be rejected");

        simMisc.s.social.foodStock[5] = 16;
        simMisc.s.social.foodStock[6] = 2;
        Society::Patch tr{};
        tr.kind = Society::PatchKind::TransferResource; tr.npc = 5; tr.otherNpc = 6; tr.foodDelta = 2;
        Society::PatchResult rtr{};
        Society::patch(simMisc,{&tr,1},{&rtr,1});
        check(rtr.status==Society::PatchRejectReason::InvalidArgs &&
              simMisc.s.social.foodStock[5]==16 && simMisc.s.social.foodStock[6]==2,
              "food transfer exceeding recipient capacity 16 must be rejected without destroying food");
      }

      // 9r. P2: Importing traveler with foreign parentId must not alias destination task 0.
      {
        auto simSrc = Society::makeSim(w,cfg);
        auto simDst = Society::makeSim(w,cfg);
        Society::Patch pDst{};
        pDst.kind = Society::PatchKind::CreateTask; pDst.npc = 5; pDst.otherNpc = Society::PlayerId;
        pDst.subKind = uint8_t(Society::TaskKind::Directive); pDst.point = 0; pDst.minutes = 120;
        Society::PatchResult rDst{};
        Society::patch(simDst,{&pDst,1},{&rDst,1}); // destination task id 0
        auto trav = Society::exportTraveler(simSrc,6,7777);
        trav.activeTask.id = 0; trav.activeTask.parentId = 0; trav.activeTask.status = uint8_t(Society::TaskStatus::Active);
        trav.activeTask.kind = uint8_t(Society::TaskKind::Directive); trav.activeTask.targetObj = 0;
        trav.activeTask.deadline = Society::SimTime(w.startTime()+7200);
        const uint32_t gs = Society::importTraveler(simDst,trav,0,0);
        const uint32_t importedTid = simDst.s.social.activeTask[gs];
        check(importedTid!=Society::NoTask && simDst.s.social.tasks[importedTid].parentId==Society::NoTask,
              "imported traveler task must not alias foreign parentId into destination task pool");
      }

      // 9s. P2: SettleDebt must transfer owed gold and zero debt before completing Done.
      {
        auto simDebt = Society::makeSim(w,cfg);
        Society::upsertRelation(simDebt,6,5,100,+10,+10,-10,Society::RelActiveDebt); // Lester owes Diego 10g
        Society::upsertRelation(simDebt,5,6,100,+10,+10,+10,Society::RelActiveDebt);
        simDebt.s.social.gold[6] = 25;
        const int32_t diegoGold0 = simDebt.s.social.gold[5];
        Society::Patch pd{};
        pd.kind = Society::PatchKind::CreateTask; pd.npc = 6; pd.otherNpc = 5;
        pd.subKind = uint8_t(Society::TaskKind::SettleDebt); pd.point = 0; pd.minutes = 120; pd.goldDelta = 0;
        Society::PatchResult rpd{};
        Society::patch(simDebt,{&pd,1},{&rpd,1});
        runTo(simDebt,w.startTime()+30*60);
        const auto* r65 = Society::findRelation(simDebt,6,5);
        check(simDebt.s.social.tasks[rpd.createdId].status==uint8_t(Society::TaskStatus::Done) &&
              r65!=nullptr && r65->debt==0 && simDebt.s.social.gold[5]>=diegoGold0+10,
              "SettleDebt must settle debt to 0 and transfer owed gold to creditor");
      }

      // 9t. P2: RespondAccept vs RespondDecline must produce distinct encoded option feature vectors;
      // CoverShift rejected; imported traveler task giver does not alias destination NPC slots.
      {
        auto simF = Society::makeSim(w,cfg);
        Society::DecisionBatch fb;
        fb.stride = w.config.decisions.menu;
        fb.npc.push_back(5);
        fb.cause.push_back(Society::CauseFreeEntry);
        fb.count.push_back(2);
        fb.menu.resize(fb.stride);
        fb.mask.resize(fb.stride,0);
        fb.menu[0].type = Society::OptionType::Social;
        fb.menu[0].socialAction = Society::SocialAction::RespondAccept;
        fb.menu[0].targetNpc = 6;
        fb.menu[1].type = Society::OptionType::Social;
        fb.menu[1].socialAction = Society::SocialAction::RespondDecline;
        fb.menu[1].targetNpc = 6;
        fb.mask[0] = fb.mask[1] = 1;
        Society::upsertRelation(simF,5,6,100,+100,+50,0);
        Society::encode(simF,fb);
        const auto lay = Society::featureLayout(w);
        const size_t C = lay.options.size();
        bool diff = false;
        for(size_t k=0; k<C; ++k)
          if(fb.options[k]!=fb.options[C+k]) diff = true;
        const float affPos = fb.options[C-4];
        const float food2  = fb.own[lay.own.size()-4];
        Society::upsertRelation(simF,5,6,0,-200,0,0); // aff -> -100
        simF.s.social.foodStock[5] = 0;
        Society::encode(simF,fb);
        const float affNeg = fb.options[C-4];
        const float food0  = fb.own[lay.own.size()-4];
        check(diff && affPos>0.5f && affNeg<-0.5f && food2>food0,
              "encode() must distinguish RespondAccept vs RespondDecline and encode target affinity & foodStock");

        Society::Patch pcs{};
        pcs.kind = Society::PatchKind::CreateTask; pcs.npc = 5;
        pcs.subKind = uint8_t(Society::TaskKind::CoverShift); pcs.point = 2; pcs.minutes = 60;
        Society::PatchResult rcs{};
        Society::patch(simF,{&pcs,1},{&rcs,1});
        check(rcs.status==Society::PatchRejectReason::InvalidArgs,"CoverShift task must be rejected until supported");
        pcs.subKind = 255;
        Society::patch(simF,{&pcs,1},{&rcs,1});
        check(rcs.status==Society::PatchRejectReason::InvalidArgs,"undefined TaskKind 255 must be rejected");

        auto simSrc2 = Society::makeSim(w,cfg);
        auto tr2 = Society::exportTraveler(simSrc2,6,8888);
        tr2.activeTask.id = 0; tr2.activeTask.giver = 5; tr2.activeTask.status = uint8_t(Society::TaskStatus::Active);
        tr2.activeTask.kind = uint8_t(Society::TaskKind::Directive); tr2.activeTask.targetObj = 0;
        tr2.activeTask.deadline = Society::SimTime(w.startTime()+7200);
        const uint32_t gs2 = Society::importTraveler(simF,tr2,0,0);
        check(simF.s.social.tasks[simF.s.social.activeTask[gs2]].giver==Society::NoNpc,
              "imported traveler task must not alias foreign giver into destination NPC slot");

        // 9u. Completing an exported task abroad and returning home must reconcile source task without double payout.
        auto simHome = Society::makeSim(w,cfg);
        auto simAbroad = Society::makeSim(w,cfg);
        Society::Patch ph{};
        ph.kind = Society::PatchKind::CreateTask; ph.npc = 5; ph.otherNpc = Society::PlayerId;
        ph.subKind = uint8_t(Society::TaskKind::Directive); ph.point = 0; ph.minutes = 180; ph.goldDelta = 5;
        Society::PatchResult rph{};
        Society::patch(simHome,{&ph,1},{&rph,1});
        auto tOut = Society::exportTraveler(simHome,5,9001);
        const uint32_t gAb = Society::importTraveler(simAbroad,tOut,0,0);
        runTo(simAbroad,w.startTime()+60*60); // completes Directive abroad (+5g)
        auto tBack = Society::exportTraveler(simAbroad,gAb,9001);
        Society::returnHome(simHome,5,tBack,0);
        check(simHome.s.social.activeTask[5]==Society::NoTask &&
              simHome.s.social.tasks[rph.createdId].status==uint8_t(Society::TaskStatus::Done),
              "returning traveler who completed task abroad must reconcile source task Done without re-executing");

        // 9v. P2: DeliverNews must clear BeliefTaskPinned on the listener's copy so it expires after TTL.
        auto simPin = Society::makeSim(w,cfg);
        Society::BeliefSlot hb{};
        hb.subject = 5; hb.object = 6; hb.timeMin = uint32_t(w.startTime()/60);
        hb.kind = uint8_t(Society::BeliefKind::Helped); hb.source = uint8_t(Society::BeliefSource::Saw); hb.strength = 200;
        Society::addBelief(simPin,6,hb);
        Society::Patch pdn{};
        pdn.kind = Society::PatchKind::CreateTask; pdn.npc = 6; pdn.otherNpc = 5;
        pdn.subKind = uint8_t(Society::TaskKind::DeliverNews); pdn.point = 0; pdn.minutes = 60; pdn.goldDelta = 0;
        Society::PatchResult rpdn{};
        Society::patch(simPin,{&pdn,1},{&rpdn,1});
        runTo(simPin,w.startTime()+30*60);
        const auto dstBl = Society::beliefsOf(simPin,5);
        check(!dstBl.empty() && (dstBl[0].flags & Society::BeliefTaskPinned)==0,
              "DeliverNews must not copy BeliefTaskPinned onto the listener's belief");

        // 9w. P2: Task given by guest (residentId 5005) must resolve residentId to guest slot and debit reward.
        auto simGst = Society::makeSim(w,cfg);
        auto simGstSrc = Society::makeSim(w,cfg);
        auto trG = Society::exportTraveler(simGstSrc,6,5005);
        trG.gold = 30;
        const uint32_t gSlot = Society::importTraveler(simGst,trG,0,0);
        const int32_t execGold0 = simGst.s.social.gold[5];
        Society::Patch pg{};
        pg.kind = Society::PatchKind::CreateTask; pg.npc = 5; pg.otherNpc = gSlot;
        pg.subKind = uint8_t(Society::TaskKind::Directive); pg.point = 0; pg.minutes = 120; pg.goldDelta = 10;
        Society::PatchResult rpg{};
        Society::patch(simGst,{&pg,1},{&rpg,1});
        runTo(simGst,w.startTime()+30*60);
        check(simGst.s.social.tasks[rpg.createdId].status==uint8_t(Society::TaskStatus::Done) &&
              simGst.s.social.gold[gSlot]==20 && simGst.s.social.gold[5]>=execGold0+10,
              "guest-funded task reward must debit guest slot resolved via residentId");

        // 9x. P2: Anchored on-duty recipient with only RespondDecline allowed must decline immediately (not routine).
        auto simAnc = Society::makeSim(w,cfg);
        // Put Diego (5) at Pablo's gate post (wp 2) and send a Chat proposal directly to on-duty Pablo (3).
        simAnc.s.place[5] = 2;
        simAnc.s.place[3] = 2;
        Society::SocialProposal prop{};
        prop.fromNpc = 5; prop.action = Society::SocialAction::Chat; prop.point = 2; prop.pairId = 0;
        prop.expiresAt = Society::SimTime(w.startTime()+600);
        Society::PairedSession ps{};
        ps.id = 0; ps.action = Society::SocialAction::Chat; ps.phase = Society::PairedPhase::WaitingResponse;
        ps.initiator = 5; ps.participants[0] = 5; ps.participants[1] = 3; ps.count = 2; ps.point = 2;
        ps.deadline = prop.expiresAt;
        simAnc.s.social.pairs.push_back(ps);
        simAnc.s.social.pairOf[5] = 0;
        simAnc.s.social.proposals[3] = prop;
        simAnc.s.want[3] = Society::CauseFreeEntry;
        simAnc.s.asked.push_back(3);
        Society::drainEvents(simAnc);
        Society::DecisionBatch ab;
        Society::advanceToMenu(simAnc,ab,w.startTime());
        bool sawDeclineEv = false;
        for(const auto& ev:Society::drainEvents(simAnc))
          if(ev.kind==Society::EventKind::SocialResponded && ev.npc==3 && ev.reason==0)
            sawDeclineEv = true;
        check(sawDeclineEv && simAnc.s.social.stats.proposalsDeclined==1 &&
              simAnc.s.social.proposals.find(3)==simAnc.s.social.proposals.end(),
              "sole allowed RespondDecline for anchored guard must execute decline immediately instead of routine");

        // 9y. P2: Delegated DeliverNews completion must also unpin the parent executor's belief slot.
        auto simDel = Society::makeSim(w,cfg);
        Society::BeliefSlot db{};
        db.subject = 5; db.object = 6; db.timeMin = uint32_t(w.startTime()/60);
        db.kind = uint8_t(Society::BeliefKind::Helped); db.source = uint8_t(Society::BeliefSource::Saw); db.strength = 210;
        Society::addBelief(simDel,5,db);
        Society::Patch pPar{};
        pPar.kind = Society::PatchKind::CreateTask; pPar.npc = 5; pPar.otherNpc = 7;
        pPar.subKind = uint8_t(Society::TaskKind::DeliverNews); pPar.point = 0; pPar.minutes = 120;
        Society::PatchResult rPar{};
        Society::patch(simDel,{&pPar,1},{&rPar,1});
        // Delegate child task to NPC 6 (simulating finishPairedSession delegation).
        Society::addBelief(simDel,6,db);
        Society::Patch pCh{};
        pCh.kind = Society::PatchKind::CreateTask; pCh.npc = 6; pCh.otherNpc = 7;
        pCh.subKind = uint8_t(Society::TaskKind::DeliverNews); pCh.point = 0; pCh.minutes = 120; pCh.parentTask = rPar.createdId;
        Society::PatchResult rCh{};
        Society::patch(simDel,{&pCh,1},{&rCh,1});
        runTo(simDel,w.startTime()+45*60);
        const auto parBl = Society::beliefsOf(simDel,5);
        check(simDel.s.social.tasks[rPar.createdId].status==uint8_t(Society::TaskStatus::Done) &&
              !parBl.empty() && (parBl[0].flags & Society::BeliefTaskPinned)==0,
              "delegated DeliverNews resolution must release BeliefTaskPinned on parent executor");

        // 9z. P2: Replacing active task mid-TaskWork must not complete the new task at the old destination.
        auto simSwap = Society::makeSim(w,cfg);
        Society::Patch pT1{};
        pT1.kind = Society::PatchKind::CreateTask; pT1.npc = 5; pT1.otherNpc = Society::PlayerId;
        pT1.subKind = uint8_t(Society::TaskKind::Directive); pT1.point = 4; pT1.minutes = 120; pT1.goldDelta = 0;
        Society::PatchResult rT1{};
        Society::patch(simSwap,{&pT1,1},{&rT1,1});
        runTo(simSwap,w.startTime()+2); // starts walking toward wp 4
        const int32_t gBefore = simSwap.s.social.gold[5];
        Society::Patch pT2{};
        pT2.kind = Society::PatchKind::CreateTask; pT2.npc = 5; pT2.otherNpc = Society::PlayerId;
        pT2.subKind = uint8_t(Society::TaskKind::Directive); pT2.point = 1; pT2.minutes = 120; pT2.goldDelta = 10;
        Society::PatchResult rT2{};
        Society::patch(simSwap,{&pT2,1},{&rT2,1});
        // Run until either T2 completes or 30m passes; verify when T2 completes, NPC is at wp 1 (not wp 4!).
        bool completedAtWrongWp = false;
        Society::DecisionBatch swb;
        const Society::Time swEnd = w.startTime()+30*60;
        while(simSwap.s.now<swEnd) {
          if(Society::advanceToMenu(simSwap,swb,swEnd)==0) break;
          std::vector<Society::Choice> ch;
          Society::teacher(simSwap,swb,ch);
          Society::act(simSwap,ch);
          if(simSwap.s.social.tasks[rT2.createdId].status==uint8_t(Society::TaskStatus::Done)) {
            if(simSwap.s.place[5]!=1) completedAtWrongWp = true;
            break;
            }
          }
        check(!completedAtWrongWp && simSwap.s.social.tasks[rT2.createdId].status==uint8_t(Society::TaskStatus::Done) &&
              simSwap.s.social.gold[5]>=gBefore+10,
              "replacing Directive mid-approach must complete at new target waypoint, not old destination");

        // 9aa. P1: Steal failed approach against a moving victim must honor pair cooldown (no zero-time loop).
        auto simSt = Society::makeSim(w,cfg);
        // Make Diego (5) desperate & dishonest/greedy, Lester (6) walking toward Diego's point (wp 0) from afar.
        simSt.s.place[5] = 0;
        simSt.s.place[6] = 4;
        simSt.s.dest[6]  = 0;
        simSt.s.depart[6] = Society::SimTime(w.startTime());
        simSt.s.arrive[6] = Society::SimTime(w.startTime()+600);
        simSt.s.flags[6] |= Society::Moving;
        simSt.s.social.gold[5] = 0; simSt.s.social.foodStock[5] = 0;
        simSt.s.social.gold[6] = 50;
        const size_t nCnt = w.config.needs.id.size();
        simSt.s.needLevel[5*nCnt + 0] = 0.05; // critical hunger
        // Run 5 minutes with teacher: must complete without throwing zero-time decision loop!
        bool stOk = true;
        try { runTo(simSt,w.startTime()+300); } catch(...) { stOk = false; }
        check(stOk,"Steal against moving victim must honor failed-approach cooldown without zero-time loop");

        // 9ab. P2: Moving bystander already far from departure point must not witness theft there.
        auto simWit = Society::makeSim(w,cfg);
        simWit.s.place[5] = 0; // thief at wp 0
        simWit.s.place[6] = 0; // sleeping victim at wp 0
        // Put victim 6 asleep and witness 7 moving far away from wp 0 (70% of 1000cm+ road to wp 4).
        for(uint16_t st=0; st<w.stateRow.size(); ++st)
          if(w.stateRow[st]!=Society::NoState && w.config.states.asleep[w.stateRow[st]]) {
            simWit.s.state[6] = st;
            break;
            }
        simWit.s.place[7] = 0;
        simWit.s.dest[7]  = 4;
        simWit.s.depart[7] = Society::SimTime(w.startTime()-800);
        simWit.s.arrive[7] = Society::SimTime(w.startTime()+200);
        simWit.s.flags[7] |= Society::Moving;
        simWit.s.social.gold[5] = 0; simWit.s.social.foodStock[5] = 0;
        simWit.s.social.gold[6] = 40;
        // Ensure no other awake witnesses at wp 0 using public syncActor API.
        for(uint32_t u=0; u<8; ++u)
          if(u!=5 && u!=6 && u!=7 && simWit.s.place[u]==0)
            Society::syncActor(simWit,u,{2,false});
        // Trigger Steal directly at wp 0.
        Society::Option stealOpt{};
        stealOpt.type = Society::OptionType::Social;
        stealOpt.socialAction = Society::SocialAction::Steal;
        stealOpt.targetNpc = 6;
        stealOpt.point = 0;
        Society::DecisionBatch wb;
        wb.stride = w.config.decisions.menu;
        wb.npc.push_back(5); wb.cause.push_back(Society::CauseFreeEntry); wb.count.push_back(1);
        wb.menu.resize(wb.stride); wb.mask.resize(wb.stride,0);
        wb.menu[0] = stealOpt; wb.mask[0] = 1;
        simWit.s.batch = wb;
        Society::Choice sc{5,0,Society::Chooser::Teacher};
        Society::act(simWit,{&sc,1});
        check(simWit.s.social.stats.stealsAttempted==1 && simWit.s.social.stats.stealsCaught==0 &&
              Society::beliefsOf(simWit,7).empty(),
              "moving bystander already far from departure point must not witness theft at departure point");

        // 9ac. P2: Checkpoint with pending TaskWork whose taskId >= total NPC slots must deserialize cleanly.
        auto simCkT = Society::makeSim(w,cfg);
        Society::Patch pFill{};
        pFill.kind = Society::PatchKind::CreateTask; pFill.npc = 5; pFill.otherNpc = Society::PlayerId;
        pFill.subKind = uint8_t(Society::TaskKind::Directive); pFill.point = 4; pFill.minutes = 120;
        Society::PatchResult rFill{};
        for(int k=0; k<10; ++k)
          Society::patch(simCkT,{&pFill,1},{&rFill,1}); // creates taskId 9 (>= 8 NPC slots)
        runTo(simCkT,w.startTime()+2); // starts approaching wp 4 for TaskWork taskId 9
        Society::drainEvents(simCkT);
        const std::string ckT = Society::serialize(simCkT);
        auto simCkT2 = Society::makeSim(w,cfg);
        bool ckTOk = true;
        try { Society::deserialize(simCkT2,ckT); } catch(...) { ckTOk = false; }
        check(ckTOk && simCkT2.s.social.activeTask[5]==9,
              "checkpoint with pending TaskWork taskId >= resident count must deserialize cleanly");

        // 9ad. P2: Replacing an exported task abroad and completing the replacement must return Failed for original task.
        auto simHomeF = Society::makeSim(w,cfg);
        auto simAbrF  = Society::makeSim(w,cfg);
        Society::Patch pOrig{};
        pOrig.kind = Society::PatchKind::CreateTask; pOrig.npc = 5; pOrig.otherNpc = Society::PlayerId;
        pOrig.subKind = uint8_t(Society::TaskKind::Directive); pOrig.point = 4; pOrig.minutes = 180; pOrig.goldDelta = 10;
        Society::PatchResult rOrig{};
        Society::patch(simHomeF,{&pOrig,1},{&rOrig,1});
        auto tOutF = Society::exportTraveler(simHomeF,5,9002);
        const uint32_t gAbrF = Society::importTraveler(simAbrF,tOutF,0,0);
        // Replace abroad with a Directive at wp 0 and complete it before original deadline.
        Society::Patch pRep{};
        pRep.kind = Society::PatchKind::CreateTask; pRep.npc = gAbrF; pRep.otherNpc = Society::PlayerId;
        pRep.subKind = uint8_t(Society::TaskKind::Directive); pRep.point = 0; pRep.minutes = 60;
        Society::PatchResult rRep{};
        Society::patch(simAbrF,{&pRep,1},{&rRep,1});
        runTo(simAbrF,w.startTime()+15*60);
        auto tBackF = Society::exportTraveler(simAbrF,gAbrF,9002);
        Society::returnHome(simHomeF,5,tBackF,0);
        check(simHomeF.s.social.tasks[rOrig.createdId].status==uint8_t(Society::TaskStatus::Failed) &&
              simHomeF.s.social.activeTask[5]==Society::NoTask,
              "returning traveler whose exported task was replaced/failed abroad must mark source task Failed, not Done");

        // 9ae. P2: Purchased TradeBuyMeal must NOT consume the customer's personal foodStock when eating finishes.
        auto simMeal = Society::makeSim(w,cfg);
        simMeal.flows.resize(w.npcs.size());
        simMeal.s.place[5] = 1; // put Diego right at Cardif (WP_TAVERN)
        simMeal.s.social.foodStock[5] = 2;
        simMeal.s.social.gold[5] = 40;
        // Find ZS_STAND_EATING state index if present.
        uint16_t eatSt = 0;
        for(uint16_t st=0; st<w.stateNames.size(); ++st)
          if(w.stateNames[st]=="ZS_STAND_EATING") { eatSt = st; break; }
        Society::Option bmOpt{};
        bmOpt.type = Society::OptionType::Social;
        bmOpt.socialAction = Society::SocialAction::TradeBuyMeal;
        bmOpt.targetNpc = 0; bmOpt.point = 1; bmOpt.state = eatSt;
        Society::DecisionBatch bmb;
        bmb.stride = w.config.decisions.menu;
        bmb.npc.push_back(5); bmb.cause.push_back(Society::CauseFreeEntry); bmb.count.push_back(1);
        bmb.menu.resize(bmb.stride); bmb.mask.resize(bmb.stride,0);
        bmb.menu[0] = bmOpt; bmb.mask[0] = 1;
        simMeal.s.batch = bmb;
        Society::Choice bmc{5,0,Society::Chooser::Teacher};
        Society::act(simMeal,{&bmc,1});
        const auto& buyer = simMeal.flows[5];
        const auto& seller = simMeal.flows[0];
        check(buyer.mealsBought==1 && buyer.foodCost>0 && buyer.goldDelta()==simMeal.s.social.gold[5]-40 &&
              buyer.goldDelta()+seller.goldDelta()==0 && buyer.foodDelta()==0 && seller.shopDelta()==-1,
              "one meal must transfer the price and consume one shop portion");
        // Advance past the 15-min meal so it returns to routine and calls setState/socialOnNeedFilled!
        runTo(simMeal,w.startTime()+20*60);
        check(simMeal.s.social.stats.tradesMeal>=1 && simMeal.s.social.foodStock[5]>=2,
              "purchased TradeBuyMeal must not consume customer's personal foodStock upon returning to routine");

        // A meal selected before a transfer is charged only if food is still available on arrival.
        auto mealWorld = w;
        mealWorld.config.objectKinds.id[2] = "eat_home";
        mealWorld.socialIdx = {}; // invalidate precomputed SocialIndices after mutating objectKinds
        for(bool empty:{false,true}) {
          auto home = Society::makeSim(mealWorld,cfg);
          home.s.social.foodStock[5] = 1;
          Society::DecisionBatch first;
          Society::advanceToMenu(home,first,w.startTime());
          auto& batch = home.s.batch;
          batch = bmb;
          auto& o = batch.menu[0];
          o.type = Society::OptionType::Object; o.kind = 2; o.object = 3;
          o.point = 1; o.state = mealWorld.kindState[2];
          Society::act(home,{&bmc,1});
          if(empty) {
            Society::Patch debit;
            debit.kind = Society::PatchKind::TransferResource;
            debit.npc = 5; debit.foodDelta = -1;
            Society::PatchResult res;
            Society::patch(home,{&debit,1},{&res,1});
            check(res.status==Society::PatchRejectReason::Ok,"food must be available until arrival");
            }
          Society::advanceToMenu(home,first,w.startTime()+100);
          check(home.s.social.foodStock[5]==0 && (home.s.state[5]==mealWorld.kindState[2])!=empty,
                "only a resident with stock on arrival may eat");
          }

        // 9af. P2: NPC-targeted Directive carried abroad must be suspended (not turned into targetless free gold).
        auto simSuspHome = Society::makeSim(w,cfg);
        auto simSuspAbr  = Society::makeSim(w,cfg);
        Society::Patch pNpcDir{};
        pNpcDir.kind = Society::PatchKind::CreateTask; pNpcDir.npc = 5; pNpcDir.otherNpc = 7; // targetNpc = Hagen (7)
        pNpcDir.subKind = uint8_t(Society::TaskKind::Directive); pNpcDir.point = Society::NoPoint;
        pNpcDir.minutes = 180; pNpcDir.goldDelta = 10;
        Society::PatchResult rNpcDir{};
        Society::patch(simSuspHome,{&pNpcDir,1},{&rNpcDir,1});
        auto tSuspOut = Society::exportTraveler(simSuspHome,5,9003);
        const uint32_t gSusp = Society::importTraveler(simSuspAbr,tSuspOut,4,4);
        runTo(simSuspAbr,w.startTime()+15*60);
        check(simSuspAbr.s.social.activeTask[gSusp]==Society::NoTask && simSuspAbr.s.social.stats.tasksCompleted==0,
              "NPC-targeted Directive carried abroad must stay suspended rather than completing targetless");

        // 9ag. P2: OverrideActivity targeting a non-deciding resident (excluded guild) must be rejected.
        Society::World wEx = w;
        wEx.npcs.guild[6] = 59;
        wEx.npcDecider[6] = 0; // excluded guild non-deciding resident
        auto simEx = Society::makeSim(wEx,cfg);
        Society::Patch pEx{};
        pEx.kind = Society::PatchKind::OverrideActivity; pEx.npc = 6; pEx.point = 1; pEx.minutes = 30;
        Society::PatchResult rEx{};
        Society::patch(simEx,{&pEx,1},{&rEx,1});
        check(rEx.status==Society::PatchRejectReason::InvalidArgs,
              "OverrideActivity on a non-deciding resident must be rejected");

        // 9ah. P2: Importing a Directive into a different exported world (different exportHash) must suspend it.
        Society::World wAlien = w;
        wAlien.exportHash ^= 0x123456789ABCDEF0ULL;
        auto simAlienHome = Society::makeSim(w,cfg);
        auto simAlienDst  = Society::makeSim(wAlien,cfg);
        Society::Patch pAl{};
        pAl.kind = Society::PatchKind::CreateTask; pAl.npc = 5; pAl.otherNpc = Society::PlayerId;
        pAl.subKind = uint8_t(Society::TaskKind::Directive); pAl.point = 4; pAl.minutes = 120; pAl.goldDelta = 10;
        Society::PatchResult rAl{};
        Society::patch(simAlienHome,{&pAl,1},{&rAl,1});
        auto tAl = Society::exportTraveler(simAlienHome,5,9004);
        const uint32_t gAl = Society::importTraveler(simAlienDst,tAl,4,4);
        runTo(simAlienDst,w.startTime()+15*60);
        check(simAlienDst.s.social.activeTask[gAl]==Society::NoTask && simAlienDst.s.social.stats.tasksCompleted==0,
              "Directive imported into a different world must stay suspended rather than matching alien waypoint index");

        // 9ai. P2: Traveler who completed task abroad before deadline but returns after source deadline must reconcile Done.
        auto simLateHome = Society::makeSim(w,cfg);
        auto simLateAbr  = Society::makeSim(w,cfg);
        Society::Patch pLt{};
        pLt.kind = Society::PatchKind::CreateTask; pLt.npc = 5; pLt.otherNpc = Society::PlayerId;
        pLt.subKind = uint8_t(Society::TaskKind::Directive); pLt.point = 0; pLt.minutes = 60; pLt.goldDelta = 5;
        Society::PatchResult rLt{};
        Society::patch(simLateHome,{&pLt,1},{&rLt,1});
        auto tLtOut = Society::exportTraveler(simLateHome,5,9005);
        const uint32_t gLt = Society::importTraveler(simLateAbr,tLtOut,0,0);
        runTo(simLateAbr,w.startTime()+15*60); // completes before 60-min deadline
        auto tLtBack = Society::exportTraveler(simLateAbr,gLt,9005);
        runTo(simLateHome,w.startTime()+90*60); // home advances PAST the 60-min deadline while traveler is away!
        Society::returnHome(simLateHome,5,tLtBack,0);
        check(simLateHome.s.social.tasks[rLt.createdId].status==uint8_t(Society::TaskStatus::Done) &&
              simLateHome.s.social.activeTask[5]==Society::NoTask,
              "returning traveler who completed task abroad must reconcile Done even after home deadline fired");

        // 9aj. P2: JoinChat must check proximity to the active group's current point (reject moved group).
        auto simJoin = Society::makeSim(w,cfg);
        // Active chat group at WP_TAVERN (1) with Diego (5) & Cardif (0).
        Society::PairedSession grp{};
        grp.id = 0; grp.action = Society::SocialAction::Chat; grp.phase = Society::PairedPhase::Active;
        grp.initiator = 5; grp.participants[0] = 5; grp.participants[1] = 0; grp.count = 2;
        grp.point = 1; grp.deadline = Society::SimTime(w.startTime()+600);
        simJoin.s.social.pairs.push_back(grp);
        simJoin.s.social.pairOf[5] = 0;
        simJoin.s.social.pairOf[0] = 0;
        // Hagen (7) is at WP_SQUARE (0, 600cm away > NearPointCm) attempting JoinChat with target 5 at point 0.
        simJoin.s.place[7] = 0;
        Society::Option jOpt{};
        jOpt.type = Society::OptionType::Social; jOpt.socialAction = Society::SocialAction::JoinChat;
        jOpt.targetNpc = 5; jOpt.point = 0;
        Society::DecisionBatch jb;
        jb.stride = w.config.decisions.menu;
        jb.npc.push_back(7); jb.cause.push_back(Society::CauseFreeEntry); jb.count.push_back(1);
        jb.menu.resize(jb.stride); jb.mask.resize(jb.stride,0);
        jb.menu[0] = jOpt; jb.mask[0] = 1;
        simJoin.s.batch = jb;
        Society::Choice jc{7,0,Society::Chooser::Teacher};
        Society::act(simJoin,{&jc,1});
        check(simJoin.s.social.pairs[0].count==2 && simJoin.s.social.pairOf[7]==Society::NoPair,
              "JoinChat must reject joining an active group located beyond NearPointCm");

        // 9ak. P2: 4-hour start_aistate restart for a no-routine decider must not clobber an active chosen activity.
        Society::World wNoRt = w;
        wNoRt.npcs.routineBegin[8] = wNoRt.npcs.routineBegin[7]; // remove NPC 7's routine
        wNoRt.npcs.startState[7] = 0; // ZS_STAND_WP
        auto simNoRt = Society::makeSim(wNoRt,cfg);
        runTo(simNoRt,w.startTime()+4*3600-60);
        uint16_t sleepSt = 0;
        for(uint16_t st=0; st<wNoRt.stateRow.size(); ++st)
          if(wNoRt.stateRow[st]!=Society::NoState && wNoRt.config.states.asleep[wNoRt.stateRow[st]]) {
            sleepSt = st; break;
            }
        simNoRt.s.mode[7] = uint8_t(Society::Mode::Chosen);
        auto& actS = Society::allocChosenActivity(simNoRt.s,7);
        actS.type = uint8_t(Society::OptionType::Object); actS.kind = 0; actS.point = 1; actS.object = 1;
        actS.begin = Society::SimTime(simNoRt.s.now); actS.end = Society::SimTime(simNoRt.s.now+1800);
        actS.minEnd = actS.end;
        simNoRt.s.state[7] = sleepSt;
        runTo(simNoRt,w.startTime()+4*3600+30);
        check(simNoRt.s.state[7]==sleepSt,
              "4-hour start_aistate restart must not overwrite an active chosen activity state");

        // 9al. P2: merchantAvailable must reject a moving merchant at arrival (no remote trades).
        auto simMovM = Society::makeSim(w,cfg);
        simMovM.s.place[5] = 0; // Diego at WP_SQUARE
        simMovM.s.place[1] = 0; // Zuris departed WP_SQUARE
        simMovM.s.dest[1]  = 4;
        simMovM.s.depart[1] = Society::SimTime(w.startTime()-500);
        simMovM.s.arrive[1] = Society::SimTime(w.startTime()+500);
        simMovM.s.flags[1] |= Society::Moving;
        Society::Option tmOpt{};
        tmOpt.type = Society::OptionType::Social; tmOpt.socialAction = Society::SocialAction::TradeBuyMeal;
        tmOpt.targetNpc = 1; tmOpt.point = 0;
        Society::DecisionBatch tmb;
        tmb.stride = w.config.decisions.menu;
        tmb.npc.push_back(5); tmb.cause.push_back(Society::CauseFreeEntry); tmb.count.push_back(1);
        tmb.menu.resize(tmb.stride); tmb.mask.resize(tmb.stride,0);
        tmb.menu[0] = tmOpt; tmb.mask[0] = 1;
        simMovM.s.batch = tmb;
        Society::Choice tmc{5,0,Society::Chooser::Teacher};
        Society::act(simMovM,{&tmc,1});
        check(simMovM.s.social.stats.tradesMeal==0,
              "TradeBuyMeal must reject a moving merchant upon arrival");

        // 9am. P2: Perceived danger (ss.safety drop from crime beliefs) must elevate teacher safety action scores.
        auto simDan = Society::makeSim(w,cfg);
        Society::Patch pMur{};
        pMur.kind = Society::PatchKind::InjectBelief; pMur.npc = 5; pMur.otherNpc = 6;
        pMur.subKind = uint8_t(Society::BeliefKind::Murder); pMur.point = 0; pMur.strength = 250;
        Society::PatchResult rMur{};
        Society::patch(simDan,{&pMur,1},{&rMur,1});
        Society::patch(simDan,{&pMur,1},{&rMur,1}); // safety -> 5000 while safety need is still 1.0
        Society::DecisionBatch danB;
        Society::advanceToMenu(simDan,danB,w.startTime());
        std::vector<Society::Choice> danCh;
        Society::teacher(simDan,danB,danCh);
        bool pickedSafety = false;
        for(size_t r=0; r<danB.size(); ++r) {
          if(danB.npc[r]==5) {
            const auto& chosen = danB.menu[r*danB.stride + danCh[r].option];
            if(chosen.type==Society::OptionType::Social &&
               (chosen.socialAction==Society::SocialAction::SafetyShelter ||
                chosen.socialAction==Society::SocialAction::SafetyAlertGuard ||
                chosen.socialAction==Society::SocialAction::SafetyIntervene))
              pickedSafety = true;
            }
          }
        check(pickedSafety,"teacher must respond to perceived danger (ss.safety drop) with a safety action");

        // 9an. P2: Travel time while retaining a work-filling state must not be credited as work/production.
        std::string longRoadJson = SyntheticWorld;
        auto replAll = [](std::string& s, const std::string& from, const std::string& to) {
          for(size_t p=0; (p=s.find(from,p))!=std::string::npos; p+=to.size())
            s.replace(p,from.size(),to);
          };
        replAll(longRoadJson,"[0, 4, 800]","[0, 4, 250000]");
        replAll(longRoadJson,"[4, 0, 800]","[4, 0, 250000]");
        const auto wLong = Society::parseWorld(longRoadJson,SyntheticConfig);
        auto simTrv = Society::makeSim(wLong,cfg);
        simTrv.s.social.goodsStock[2] = 1; // Lobart starts at wp 4, move him to wp 0 so he walks 2500m to wp 4
        Society::syncActor(simTrv,2,{0,false});
        // Run until Lobart arrives at wp 4 after walking > 30 min game time.
        const Society::Time trvLim = wLong.startTime()+8*3600;
        while(simTrv.s.now<trvLim && simTrv.s.place[2]!=4) {
          Society::DecisionBatch tb;
          if(Society::advanceToMenu(simTrv,tb,simTrv.s.now+60)>0) {
            std::vector<Society::Choice> tc;
            Society::teacher(simTrv,tb,tc);
            Society::act(simTrv,tc);
            }
          }
        // Immediately syncActor right after arrival (0 stationary work time elapsed at wp 4).
        Society::syncActor(simTrv,2,{4,false});
        check(simTrv.s.place[2]==4 && simTrv.s.social.goodsStock[2]==1,
              "travel duration while retaining work state must not credit producer goodsStock upon arrival");

        // 9ao. P2: Resident with no stove/eat_home objects but reachable merchants must still have active food need.
        std::string noStoveJson = SyntheticWorld;
        replAll(noStoveJson,"\"scheme\": \"STOVE\"","\"scheme\": \"BENCH\"");
        const auto wNoStove = Society::parseWorld(noStoveJson,SyntheticConfig);
        const size_t fIdx = 0; // food is need 0 in social_config.json
        check(!wNoStove.needActive.empty() && wNoStove.needActive[5*wNoStove.config.needs.id.size()+fIdx]!=0,
              "merchant-dependent resident without stove objects must still have active food need");

        // 9ap. P2: Successive TransferResource patches with the same expectedSeq must reject the second as StaleSeq.
        auto simRev = Society::makeSim(w,cfg);
        simRev.s.social.gold[5] = 30;
        simRev.s.social.gold[6] = 30;
        const uint64_t rev0 = Society::socialRevision(simRev);
        Society::Patch pRev{};
        pRev.kind = Society::PatchKind::TransferResource; pRev.expectedSeq = rev0;
        pRev.npc = 5; pRev.otherNpc = 6; pRev.goldDelta = 10;
        Society::PatchResult rRev1{}, rRev2{};
        Society::patch(simRev,{&pRev,1},{&rRev1,1});
        Society::patch(simRev,{&pRev,1},{&rRev2,1});
        check(rRev1.status==Society::PatchRejectReason::Ok &&
              rRev2.status==Society::PatchRejectReason::StaleSeq &&
              simRev.s.social.gold[5]==40 && simRev.s.social.gold[6]==20,
              "second patch reusing the same expectedSeq after a resource write must be rejected as StaleSeq");

        // 9aq. P2: Salaried non-guard resident (e.g. mage/novice guild 4 without guard post) must earn work wages.
        Society::World wMage = w;
        wMage.npcs.guild[2] = 4; // Lobart as guild-4 mage/novice with work-filling farming routine (not in DutyGroup)
        auto simMage = Society::makeSim(wMage,cfg);
        const int32_t mageGold0 = simMage.s.social.gold[2];
        runTo(simMage,wMage.startTime()+12*3600);
        check(simMage.s.social.dutyGroupOf[2]==Society::NoDutyGroup && simMage.s.social.gold[2]>mageGold0,
              "salaried non-guard resident performing work-filling routine must earn wages");

        // Exhaust the budget while work and merchant activity continue.
        wMage.config.social.strictEconomy = true;
        // Both members can see the same last ration. Only the first arrival gets it.
        for(bool hiring:{false,true}) {
          auto shared = wMage;
          shared.config.social.households = true;
          shared.config.social.privateHiring = hiring;
          auto family = Society::makeSim(shared,cfg);
          family.flows.resize(shared.npcs.size());
          auto& stock = family.s.social;
          const auto daily = [&] {
            stock.nextDailyAt = Society::detail::toSimTime(family.s.now);
            Society::detail::onSocialEvent(family,0);
            };
          Society::upsertRelation(family,5,6,100,+60,+30,0);
          Society::upsertRelation(family,6,5,100,-60,-30,0);
          daily();
          check(!stock.pool(5),"one willing member cannot enroll a neighbor");
          Society::upsertRelation(family,6,5,100,+100,+80,0);
          stock.foodStock[5] = stock.foodStock[6] = 0;
          stock.gold[5] = 0;
          stock.gold[6] = 30;
          daily();
          check(stock.homes[5].partner==6 && stock.homes[6].partner==5 && stock.homes[5].gold==6 &&
                stock.gold[6]==24 && stock.gold[5]==0 && stock.mealFunds(5)==6,
                "shared purchasing power remains distinct from personal income");
          auto diner = family;
          diner.s.place[5] = 1;
          diner.s.social.merchantFood[0] = 20;
          diner.s.batch = bmb;
          Society::act(diner,{&bmc,1});
          check(diner.s.social.gold[5]==0 && diner.s.social.homes[5].gold==0 &&
                diner.flows[5].homeGoldIn==6 && diner.flows[5].mealsBought==1,
                "a member with no income can use the purse for a meal");
          const auto field = uint16_t(std::find(shared.stateNames.begin(),shared.stateNames.end(),"ZS_PICK_FP")-
                                      shared.stateNames.begin());
          check(Society::homeGrower(family,5) && !Society::homeGrower(family,6),"one resident supplies the pantry");
          Society::detail::socialOnNeedFilled(family,5,field,3600);
          check(stock.homes[5].food==2 && !stock.foodCargo[5] && family.flows[5].homeWork==1 &&
                !family.flows[5].workPay && !Society::takeHomeRation(family,2),
                "unpaid field work produces two shared portions without a saleable lot");
          check(Society::takeHomeRation(family,6),"partner can use the crop");
          --stock.foodStock[6];
          check(stock.hasRation(5) && stock.hasRation(6) && Society::takeHomeRation(family,5) &&
                !Society::takeHomeRation(family,6) && !stock.homes[5].food,"last ration has one recipient");
          stock.homes[5].food = 1;
          Society::upsertRelation(family,6,5,100,-120,0,0);
          daily();
          check(!stock.pool(5) && !stock.pool(6) && stock.gold[5]==3 && stock.gold[6]==27 &&
                stock.foodStock[5]==2 && !stock.foodStock[6] && !Society::takeHomeRation(family,6),
                "withdrawal splits the purse and leaves the odd ration with the remaining member");

          if(hiring) {
            auto loss = Society::makeSim(shared,cfg);
            loss.flows.resize(shared.npcs.size());
            auto& ledger = loss.s.social;
            const uint32_t guard = ledger.dutyPhase[3]==0 ? 3 : 4;
            const auto mate = Society::dutyPartner(loss,guard);
            ledger.treasuryGold = 0;
            std::fill(ledger.gold.begin(),ledger.gold.end(),0); // No taxable surplus to restart payroll.
            ledger.foodStock[guard] = 0;
            ledger.foodStock[mate] = 2;
            ledger.careers[guard].missed = 3;
            ledger.dutyWorkSec[guard] = 3600;
            ledger.nextDailyAt = 18*3600;
            loss.s.now = 18*3600;
            Society::detail::onSocialEvent(loss,0);
            Society::detail::onSocialEvent(loss,guard);
            check(loss.flows[guard].leftService==1 && ledger.gold[guard]==0 &&
                  ledger.homes[guard].partner==mate && Society::takeHomeRation(loss,guard) &&
                  ledger.foodStock[mate]==1 && ledger.foodStock[guard]==1,
                  "a guard leaving unpaid service can still eat from a partner's contribution");
            }

          auto replay = Society::makeSim(shared,cfg);
          runTo(replay,replay.s.now+1);
          Society::drainEvents(replay);
          auto& homes = replay.s.social.homes;
          homes[5] = {6,1,6};
          homes[6].partner = 5;
          const auto saved = Society::serialize(replay);
          auto copy = Society::makeSim(shared,cfg);
          Society::deserialize(copy,saved);
          check(copy.s.social.homes==homes,"shared balances survive reload");
          runTo(copy,copy.s.now+3600);
          runTo(replay,replay.s.now+3600);
          const auto a = Society::drainEvents(copy);
          const auto b = Society::drainEvents(replay);
          const auto same = [](const Society::Event& x, const Society::Event& y) {
            return x.time==y.time && x.npc==y.npc && x.kind==y.kind && x.reason==y.reason &&
                   x.entry==y.entry && x.a==y.a && x.b==y.b && x.c==y.c;
            };
          check(!a.empty() && std::equal(a.begin(),a.end(),b.begin(),b.end(),same) &&
                copy.s.social.homes==homes && copy.s.social.gold==replay.s.social.gold &&
                copy.s.social.foodStock==replay.s.social.foodStock,"household replay remains deterministic");
          }
        // A shop buys two real harvests. The second payment stays locked after the first delivery.
        for(bool reserve:{false,true}) {
          auto market = wMage;
          auto& policy = market.config.social;
          policy.privateHiring = policy.supplyOrders = true;
          policy.foodReserve = policy.households = reserve;
          auto town = Society::makeSim(market,cfg);
          town.flows.resize(market.npcs.size());
          auto& store = town.s.social;
          store.merchantFood[0] = store.merchantFood[1] = 0;
          store.gold[0] = 50;
          store.gold[1] = 0;
          town.s.now += 3600;
          policy.harvestContracts = false;
          Society::detail::onSocialEvent(town,0);
          check(store.gold[0]==50 && !town.flows[0].postedAt, "disabled hiring locks no funds");
          policy.harvestContracts = true;
          Society::detail::onSocialEvent(town,0);
          auto& order = store.supply.at(0);
          const auto bid = order.wage;
          check(bid>0 && order.remaining==2 && store.gold[0]==50-2*bid &&
                town.flows[1].orderUnfunded==1 && !store.supply.at(1).remaining,
                "only a solvent shop can lock both payments");
          const auto actAtShop = [&](Society::Sim& test, Society::SocialAction action, uint8_t terms) {
            Society::detail::socialOnPlaceChange(test,5,test.s.place[5],1);
            test.s.place[5] = 1;
            test.s.batch = bmb;
            test.s.batch.menu[0].socialAction = action;
            test.s.batch.menu[0].payloadSlot = terms;
            Society::act(test,{&bmc,1});
            };
          const auto sell = Society::SocialAction::TradeSellGoods;
          const auto field = uint16_t(std::find(market.stateNames.begin(),market.stateNames.end(),"ZS_PICK_FP")-
                                      market.stateNames.begin());
          for(int lot=0; lot<2; ++lot) {
            actAtShop(town,sell,uint8_t(Society::HireBase+bid));
            check(store.privateJobs.count(5)==1,"sign a funded order");
            actAtShop(town,sell,Society::DeliverJob);
            check(town.flows[0].orderPaid==lot*bid,"no advance or duplicate pay");
            town.s.now += 20*60;
            Society::detail::socialOnNeedFilled(town,5,field,20*60);
            if(lot==0) {
              auto cancelled = town;
              Society::syncActor(cancelled,0,{1,true});
              check(cancelled.s.social.privateJobs.empty() && !cancelled.s.social.foodCargo[5] &&
                    !cancelled.flows[0].orderPaid && cancelled.flows[0].orderRefund==2*bid,
                    "closing the shop during work must release escrow without producing a lot");
              }
            town.s.now += 45*60;
            Society::detail::socialOnNeedFilled(town,5,field,40*60);
            if(lot==0) {
              auto road = town;
              Society::detail::socialOnPlaceChange(road,5,1,4);
              road.s.place[5] = 4;
              auto options = bmb;
              size_t count = 1;
              Society::detail::appendSocialOptions(road,5,options,0,count,4,market.config.decisions.travelLimit,false);
              check(road.flows[0].orderNoRoute==1,"a delivery beyond the travel budget is unavailable");
              count = 1;
              Society::detail::appendSocialOptions(road,5,options,0,count,4,0,false);
              road.s.batch = bmb;
              for(size_t j=1; j<count; ++j)
                if(options.menu[j].socialAction==sell && options.menu[j].payloadSlot==Society::DeliverJob)
                  road.s.batch.menu[0] = options.menu[j];
              check(road.s.batch.menu[0].payloadSlot==Society::DeliverJob && road.s.batch.menu[0].travel>0,
                    "reachable return journey offers the actual delivery");
              Society::act(road,{&bmc,1});
              check((road.s.flags[5] & Society::Moving) && road.s.arrive[5]>road.s.now &&
                    !road.flows[0].orderPaid,"selecting a delivery from the field starts a real unpaid walk");
              }
            actAtShop(town,sell,Society::DeliverJob);
            check(order.remaining==1-lot && town.flows[0].orderPaid==(lot+1)*bid &&
                  store.gold[0]==50-2*bid,"debit escrow exactly once per real delivery");
            if(lot==0) {
              auto late = town;
              late.s.now = order.deadline;
              Society::detail::onSocialEvent(late,0);
              check(late.flows[0].orderExpired==1 && late.flows[0].orderPartial==1 &&
                    late.flows[0].orderRefund==bid && late.s.social.gold[0]+late.flows[0].homeGoldOut==50-bid,
                    "timeout refunds only the unfilled part");
              auto stopped = town;
              Society::syncActor(stopped,0,{1,true});
              check(stopped.flows[0].orderCancelled==1 && stopped.flows[0].orderRefund==bid &&
                    !stopped.s.social.supply.count(0),"shop closure cancels the balance");
              }
            }
          actAtShop(town,sell,Society::DeliverJob);
          check(town.flows[0].orderFilled==1 && town.flows[0].orderPaid==2*bid &&
                order.reserve==int(reserve) && store.merchantFood[0]+order.reserve==4,
                "the reserve is carved from delivered food");
          if(reserve) {
            auto stale = town;
            stale.s.now = market.startTime()+7*Society::DaySeconds;
            Society::detail::onSocialEvent(stale,0);
            check(!stale.s.social.supply.at(0).reserve && stale.flows[0].reserveLost==1,
                  "weekly spoilage removes a real reserve portion");
            auto raid = town;
            raid.s.social.foodStock[5] = 0;
            for(uint32_t i=0; i<market.npcs.size(); ++i)
              if(i!=5)
                raid.s.state[i] = uint16_t(std::find(market.stateNames.begin(),market.stateNames.end(),"ZS_SLEEP")-
                                           market.stateNames.begin());
            actAtShop(raid,Society::SocialAction::Steal,0);
            check(raid.flows[0].reserveStolen==1 && !raid.s.social.supply.at(0).reserve &&
                  raid.s.social.foodStock[5]==1,"unwitnessed theft transfers a single portion");
            actAtShop(town,Society::SocialAction::TradeBuyMeal,0);
            check(order.reserve==1 && store.merchantFood[0]==2,"buyers cannot draw the reserve directly");
            actAtShop(town,Society::SocialAction::TradeBuyMeal,0);
            check(!order.reserve && store.merchantFood[0]==2 && town.flows[0].reserveOut==1,
                  "the shop releases only enough to restore two portions");
            }

          auto reload = Society::makeSim(market,cfg);
          runTo(reload,reload.s.now+1);
          Society::drainEvents(reload);
          reload.s.social.supply[0] = {reload.s.now+3600,bid,1,uint8_t(reserve)};
          auto copy = Society::makeSim(market,cfg);
          Society::deserialize(copy,Society::serialize(reload));
          const auto& restored = copy.s.social.supply.at(0);
          check(restored.remaining==1 && restored.wage==bid && restored.reserve==int(reserve) &&
                restored.deadline==reload.s.now+3600,"checkpoint preserves partial order and reserve");
          }
        wMage.config.social.privateHiring = true;
        {
        const auto crop = uint16_t(std::find(wMage.stateNames.begin(),wMage.stateNames.end(),"ZS_PICK_FP")-
                                   wMage.stateNames.begin());
        for(int scenario=0; scenario<5; ++scenario) {
          auto jobs = Society::makeSim(wMage,cfg);
          jobs.flows.resize(wMage.npcs.size());
          jobs.traceMarket = true;
          auto& ledger = jobs.s.social;
          ledger.gold[0] = scenario==1 ? 0 : 50;
          ledger.foodStock[0] = 4;
          ledger.foodStock[5] = 0;
          ledger.merchantFood[0] = 0;
          ledger.merchantFood[1] = 20;
          ledger.careers[5].experience = 1;
          Society::detail::socialOnPlaceChange(jobs,5,jobs.s.place[5],1);
          jobs.s.place[5] = 1;
          auto options = bmb;
          size_t count = 1;
          Society::detail::appendSocialOptions(jobs,5,options,0,count,1,0,false);
          uint8_t offer = 0;
          for(size_t j=1; j<count; ++j)
            if(options.menu[j].socialAction==Society::SocialAction::TradeSellGoods && options.menu[j].targetNpc==0)
              offer = options.menu[j].payloadSlot;
          check(offer>=Society::HireBase && (offer==Society::HireBase)==(scenario==1),"funded harvest quote");
          const auto order = [&](uint8_t terms, uint32_t shop=0) {
            jobs.s.batch = bmb;
            jobs.s.batch.menu[0].targetNpc = shop;
            jobs.s.batch.menu[0].socialAction = Society::SocialAction::TradeSellGoods;
            jobs.s.batch.menu[0].payloadSlot = terms;
            Society::act(jobs,{&bmc,1});
            };
          if(scenario==2)
            ledger.gold[0] = 0;
          order(offer);
          if(scenario==2) {
            check(ledger.privateJobs.empty() && jobs.flows[5].jobRejected==1,"cannot substitute food for quoted cash");
            continue;
            }
          check(ledger.privateJobs.count(5) && !jobs.flows[5].goldDelta(),"agree without advance payment");
          if(!ledger.privateJobs.count(5))
            continue;
          if(scenario==0) {
            auto checkpoint = jobs;
            runTo(checkpoint,checkpoint.s.now+1);
            Society::drainEvents(checkpoint);
            Society::detail::socialOnNeedFilled(checkpoint,5,crop,1800);
            auto copy = Society::makeSim(wMage,cfg);
            Society::deserialize(copy,Society::serialize(checkpoint));
            const auto& restored = copy.s.social.privateJobs.at(5);
            check(restored.wage==offer-Society::HireBase && restored.worked==1 && restored.creditedUntil==copy.s.now &&
                  copy.s.social.hiredWorker.at(0)==5 && copy.s.social.careers[5].experience==1,
                  "only work since signing may survive checkpoint reload");
            Society::detail::socialOnNeedFilled(copy,5,crop,1800);
            check(restored.worked==1,"replaying an interval after reload must not double credit work");
            copy.s.social.privateJobs.at(5).creditedUntil++;
            bool rejected = false;
            try {
              (void)Society::serialize(copy);
              }
            catch(const std::invalid_argument&) {
              rejected = true;
              }
            check(rejected,"future contract credit must be rejected");
            }
          jobs.s.now += 1800;
          Society::detail::socialOnNeedFilled(jobs,5,crop,1800);
          check(!ledger.foodCargo[5] && ledger.privateJobs.at(5).worked==1800 && !ledger.fieldProgress.count(5),
                "private work must not credit the worker's personal field");
          if(scenario==3) {
            jobs.s.now = ledger.privateJobs.at(5).deadline;
            Society::detail::onSocialEvent(jobs,5);
            check(ledger.privateJobs.empty() && jobs.flows[5].jobLapsed==1,"unfinished order expires once");
            ledger.merchantFood[1] = 0;
            ledger.gold[1] = 50;
            Society::detail::socialOnPlaceChange(jobs,1,jobs.s.place[1],1);
            jobs.s.place[1] = 1;
            order(offer,1);
            jobs.s.now += 1800;
            Society::detail::socialOnNeedFilled(jobs,5,crop,1800);
            check(ledger.privateJobs.count(5) && ledger.privateJobs.at(5).employer==1 &&
                  ledger.privateJobs.at(5).worked==1800 && !ledger.foodCargo[5],
                  "the next employer must not inherit expired work");
            continue;
            }
          jobs.s.now += 600;
          Society::detail::socialOnNeedFilled(jobs,5,crop,1800);
          check(ledger.privateJobs.at(5).worked==2400 && !ledger.foodCargo[5],"credit only the non-overlapping tail");
          jobs.s.now += 2400;
          Society::detail::socialOnNeedFilled(jobs,5,crop,1200);
          Society::detail::socialOnNeedFilled(jobs,5,crop,1200);
          check(ledger.foodCargo[5]==1 && !jobs.flows[5].workPay && !ledger.privateJobs.at(5).worked &&
                !ledger.privateJobs.at(5).creditedUntil,"one order produces once without public pay");
          if(scenario==4)
            ledger.gold[0] = 0;
          order(Society::DeliverJob);
          const auto& f = jobs.flows[5];
          if(scenario==4) {
            check(f.jobLapsed==1 && !f.jobDone && ledger.foodCargo[5]==1,"failed payment leaves the crop with worker");
            continue;
            }
          check(!jobs.jobObservations.empty() && std::string(jobs.jobObservations.back().event)=="paid" &&
                jobs.jobObservations.back().wage==offer-Society::HireBase,"trace the agreed payment on delivery");
          check(f.jobDone==1 && ledger.merchantFood[0]==2 && !ledger.foodCargo[5] &&
                f.jobCoinIn==offer-Society::HireBase && f.jobCoinIn==jobs.flows[0].jobCoinOut &&
                f.jobFoodIn==scenario && f.jobFoodIn==jobs.flows[0].jobFoodOut &&
                f.learned==1 && ledger.careers[5].experience==2,"settle agreed terms once and gain experience");
          }
        auto replacement = Society::makeSim(wMage,cfg);
        replacement.flows.resize(wMage.npcs.size());
        for(auto shop:{0u,1u})
          Society::syncActor(replacement,shop,{0,true});
        auto& ledger = replacement.s.social;
        ledger.gold[5] = ledger.gold[6] = 100;
        ledger.foodStock[6] = 0;
        ledger.nextDailyAt = Society::detail::toSimTime(replacement.s.now);
        Society::detail::onSocialEvent(replacement,0);
        check(ledger.merchantFood.size()==3,"a resident can replace lost retailers");
        auto unpaid = Society::makeSim(wMage,cfg);
        unpaid.flows.resize(wMage.npcs.size());
        auto& payroll = unpaid.s.social;
        const uint32_t guard = payroll.dutyPhase[3]==0 ? 3 : 4;
        auto overlap = Society::makeSim(wMage,cfg);
        overlap.s.now = 18*3600;
        overlap.s.mode[guard] = uint8_t(Society::Mode::Chosen);
        Society::allocChosenActivity(overlap.s,guard).begin = 17*3600;
        overlap.s.state[guard] = crop;
        overlap.s.stateStart[guard] = 17*3600;
        Society::detail::onSocialEvent(overlap,guard);
        check(overlap.s.social.workLastTick[guard]==overlap.s.now && overlap.s.social.stats.shiftsPaid==1,
              "paid work spanning relief must not count again as harvest");
        payroll.treasuryGold = 0;
        payroll.dutyWorkSec[guard] = 3600;
        payroll.careers[guard].missed = 1;
        unpaid.s.now = 18*3600;
        auto loyal = unpaid;
        Society::upsertRelation(unpaid,guard,Society::dutyPartner(unpaid,guard),100,-60,0,0);
        auto daring = loyal;
        auto boldWorld = wMage;
        boldWorld.npcScale[guard*boldWorld.config.scales.size()+2] = 5; // courage in SyntheticConfig
        daring.world = &boldWorld;
        Society::detail::onSocialEvent(daring,guard);
        check(daring.s.social.dutyGroupOf[guard]==Society::NoDutyGroup,"high courage reduces tolerance for missed shifts");
        auto experienced = loyal;
        experienced.s.social.careers[guard].experience = 2;
        Society::detail::onSocialEvent(unpaid,guard);
        Society::detail::onSocialEvent(loyal,guard);
        Society::detail::onSocialEvent(experienced,guard);
        check(payroll.dutyGroupOf[guard]==Society::NoDutyGroup && unpaid.flows[guard].leftService==1 &&
              loyal.s.social.dutyGroupOf[guard]!=Society::NoDutyGroup &&
              experienced.s.social.dutyGroupOf[guard]==Society::NoDutyGroup,
              "loyalty delays exit after two missed wages unless the worker knows another trade");
        }
        wMage.config.social.privateHiring = false;
        wMage.config.social.economicMemory = true;
        // A retracted quote cannot monopolize gossip ahead of a live report.
        {
        auto news = Society::makeSim(wMage,cfg);
        const auto now = uint32_t(news.s.now/60);
        using Kind = Society::BeliefKind;
        Society::addBelief(news,5,{7,3,now,uint8_t(Kind::Price),0,240,0});
        Society::addBelief(news,5,{0,3,now,uint8_t(Kind::Price),0,240,0});
        Society::addBelief(news,5,{5,2,now,uint8_t(Kind::Shortage),0,200,0});
        news.s.now += 600;
        auto options = bmb;
        size_t count = 1;
        Society::detail::appendSocialOptions(news,5,options,0,count,0,0,false);
        bool useful = false;
        for(size_t j=1; j<count; ++j)
          if(options.menu[j].socialAction==Society::SocialAction::Gossip)
            useful |= Society::beliefsOf(news,5)[options.menu[j].payloadSlot].subject==5;
        check(useful,"offer the live shortage instead of the withdrawn price");
        }

        // A distant shortage must not hide a reachable harvest bid.
        {
        auto routes = Society::makeSim(wMage,cfg);
        routes.s.social.foodCargo[2] = routes.s.social.goodsStock[2] = 1;
        const auto now = uint32_t(routes.s.now/60);
        Society::addBelief(routes,2,{7,3,now,uint8_t(Society::BeliefKind::Shortage),0,240,0});
        Society::addBelief(routes,2,{5,0,now,uint8_t(Society::BeliefKind::Price),0,160,0});
        auto options = bmb;
        size_t count = 1;
        // From the field, 150 seconds covers 800 cm to the square, but not 1700 cm to the barracks.
        Society::detail::appendSocialOptions(routes,2,options,0,count,4,wMage.config.decisions.travelLimit-150,false);
        bool reachable = false;
        for(size_t j=1; j<count; ++j) {
          const auto& o = options.menu[j];
          if(o.socialAction==Society::SocialAction::TradeSellGoods && o.targetNpc==Society::NoNpc && o.point==0)
            reachable = true;
          }
        check(reachable,"a reachable price report must survive an out-of-range shortage");

        // Both stores are at the same stop. Only the second can buy the shipment.
        auto& stock = routes.s.social;
        Society::detail::socialOnPlaceChange(routes,1,routes.s.place[1],1);
        routes.s.place[1] = 1;
        Society::detail::socialOnPlaceChange(routes,2,routes.s.place[2],1);
        routes.s.place[2] = 1;
        stock.merchantFood[0] = 0;
        stock.gold[0] = 50;
        routes.s.now += 60;
        stock.merchantFood[1] = wMage.config.social.merchantTargetFood;
        count = 1;
        Society::detail::appendSocialOptions(routes,2,options,0,count,1,0,false);
        const auto* bid = Society::economicBelief(routes,2,Society::BeliefKind::Price);
        const auto* shortage = Society::economicBelief(routes,2,Society::BeliefKind::Shortage);
        check(bid && bid->object==1 && shortage && shortage->object==1,
              "a full shop must not erase the other shop's bid and shortage at the same stop");
        stock.merchantFood[0] = wMage.config.social.merchantTargetFood;
        stock.merchantFood[1] = 0;
        stock.gold[1] = 50;
        routes.s.batch = bmb;
        routes.s.batch.npc[0] = 2;
        auto& delivery = routes.s.batch.menu[0];
        delivery.socialAction = Society::SocialAction::TradeSellGoods;
        delivery.targetNpc = Society::NoNpc;
        delivery.payloadSlot = Society::Hauled;
        const Society::Choice deliver{2,0,Society::Chooser::Teacher};
        Society::act(routes,{&deliver,1});
        check(stock.foodCargo[2]==0 && stock.merchantFood[1]==2,"skip the full shop at a reported stop");
        }

        // Compare the same alternatives with different information and obligations.
        {
        auto village = Society::makeSim(wMage,cfg);
        auto& ledger = village.s.social;
        using Kind = Society::BeliefKind;
        using Action = Society::SocialAction;
        const auto plan = [&]() { return Society::detail::householdPlan(village,5); };
        const auto tip = [&](Kind kind) { return Society::economicBelief(village,5,kind); };
        Society::Option buy{},sell{},job{},wait{};
        buy.type = sell.type = job.type = Society::OptionType::Social;
        buy.socialAction = Action::TradeBuyFood;
        buy.goldDelta = -8;
        sell.socialAction = Action::TradeSellGoods;
        sell.point = 1;
        job.point = 0;
        job.socialAction = Action::TaskWork;
        wait.type = Society::OptionType::Routine;
        const auto prefers = [&](const Society::Option& a, const Society::Option& b) {
          auto menu = bmb;
          menu.menu[0] = wait;
          menu.menu[1] = a;
          menu.menu[2] = b;
          menu.count[0] = 3;
          menu.mask[1] = menu.mask[2] = 1;
          std::vector<float> scores(menu.stride);
          Society::teacherScores(village,menu,scores);
          return scores[1]>scores[2];
          };
        ledger.gold[5] = 8;
        ledger.foodStock[5] = 2;
        check(prefers(wait,buy),"one day of reserves allows waiting");
        ledger.gold[5] = 0;
        ledger.foodStock[5] = 0;
        check(prefers(job,buy),"seek work with no reserves");
        auto reply = bmb;
        reply.menu[0].point = 1;
        reply.menu[0].socialAction = Action::RespondAccept;
        auto& proposal = ledger.proposals[5];
        proposal.action = Action::TaskDelegate;
        const auto score = [&]() {
          std::vector<float> scores(reply.stride);
          Society::teacherScores(village,reply,scores);
          return scores[0];
          };
        const auto unadvertised = score();
        Society::addBelief(village,5,{8,1,uint32_t(village.s.now/60),uint8_t(Kind::Vacancy),0,240,0});
        check(score()>unadvertised,"a known vacancy must raise the actual work acceptance score");
        ledger.proposals.erase(5);
        check(!Society::detail::bestSupplyBid(village,5,false),"no unseen global harvest bid");
        ledger.dutyGroupOf[5] = uint32_t(ledger.dutyGroups.size());
        ledger.dutyGroups.emplace_back();
        ledger.dutyPhase[5] = 0;
        village.s.now = 12*3600;
        ledger.dutyWorkSec[5] = 4*3600;
        ledger.gold[5] = 8;
        Society::upsertRelation(village,5,6,0,0,0,-10,Society::RelMealLoan);
        ledger.nextDailyAt = 15*3600;
        check(plan().expected==12.5 && plan().cashDays>1 && prefers(buy,job),
              "a payment before settlement covers the loan and a food pack");
        ledger.nextDailyAt = 12*3600;
        Society::detail::onSocialEvent(village,0); // Insufficient cash, the repayment rolls over.
        ledger.nextDailyAt = 14*3600;
        check(plan().cashDays<0 && prefers(sell,job),
              "settlement at the same time as payroll still favors a sale");
        ledger.nextDailyAt = 15*3600;
        const auto now = uint32_t(village.s.now/60);
        Society::addBelief(village,5,{25,1,now,uint8_t(Kind::Nonpayment),0,240,0});
        check(plan().expected<1 && plan().cashDays<0,"missed pay must discount expected wages");
        Society::addBelief(village,6,{7,1,now,uint8_t(Kind::Shortage),0,200,Society::BeliefIsLie});
        auto pass = [&]() {
          auto& batch = village.s.batch;
          batch = bmb;
          batch.npc[0] = 6;
          batch.menu[0].targetNpc = 5;
          batch.menu[0].point = village.s.place[5];
          batch.menu[0].socialAction = Action::Gossip;
          const Society::Choice choice{6,0,Society::Chooser::Teacher};
          Society::act(village,{&choice,1});
          };
        pass();
        check(!tip(Kind::Shortage),"economic gossip must not spread immediately");
        village.s.now += 600;
        pass();
        const auto* rumor = tip(Kind::Shortage);
        check(rumor && rumor->timeMin==now && rumor->source==uint8_t(Society::BeliefSource::Heard) &&
              rumor->strength<200 && plan().adjust(sell)>0.65,"heard demand influences the reported destination");
        // The shop has no shortage. A visit must supersede the rumor without a forced correction.
        ledger.merchantFood[0] = 8;
        village.s.place[5] = village.s.place[0] = 1;
        village.s.batch = bmb;
        const Society::Choice visit{5,0,Society::Chooser::Teacher};
        Society::act(village,{&visit,1});
        check(!tip(Kind::Shortage) && plan().adjust(sell)==0.65,"a local correction removes the false premium");
        village.s.now += (wMage.config.social.gossipTtlDays+1)*Society::DaySeconds;
        check(!tip(Kind::Nonpayment),"old pay history must expire");
        }

        {
        auto credit = Society::makeSim(wMage,cfg);
        runTo(credit,wMage.startTime()+1);
        auto& bank = credit.s.social;
        check(bank.pairOf[5]==Society::NoPair && bank.pairOf[6]==Society::NoPair,"loan partners must start free");
        bank.gold[5] = 40;
        bank.gold[6] = 0;
        uint32_t other = 0;
        while(other<5 && bank.pairOf[other]!=Society::NoPair)
          ++other;
        if(other==5)
          throw std::runtime_error("missing free second lender");
        bank.gold[other] = 40;
        Society::upsertRelation(credit,5,6,40,30,20,0);
        Society::upsertRelation(credit,6,5,40,30,20,0);
        const auto transfer = [&](Society::SocialAction action, uint32_t lender=5) {
          Society::PairedSession ps{};
          ps.action = action;
          ps.phase = Society::PairedPhase::Active;
          ps.count = 2;
          ps.initiator = ps.participants[0] = lender;
          ps.participants[1] = 6;
          ps.goldAmount = 10;
          ps.deadline = Society::SimTime(credit.s.now);
          ps.id = uint32_t(bank.pairs.size());
          bank.pairs.push_back(ps);
          bank.pairOf[lender] = bank.pairOf[6] = ps.id;
          Society::detail::onSocialEvent(credit,lender);
          };
        transfer(Society::SocialAction::HelpGiveCoin);
        Society::upsertRelation(credit,other,6,40,30,20,0);
        Society::upsertRelation(credit,6,other,40,30,20,0);
        bank.gold[6] -= 10;
        bank.gold[other] += 10;
        transfer(Society::SocialAction::HelpGiveCoin,other);
        check(bank.gold[5]==30 && bank.gold[6]==0 && Society::findRelation(credit,6,5)->debt==-10,
              "an unpaid loan must block a second advance");
        bank.gold[other] -= 10;
        bank.gold[6] += 10;
        Society::Patch edit{};
        edit.kind = Society::PatchKind::AdjustRelation;
        edit.npc = 6;
        edit.otherNpc = 5;
        edit.dDebt = 1;
        Society::PatchResult result{};
        Society::patch(credit,{&edit,1},{&result,1});
        check(result.status==Society::PatchRejectReason::InvalidArgs,"cannot edit one side of a meal loan");
        edit.kind = Society::PatchKind::CreateTask;
        edit.subKind = uint8_t(Society::TaskKind::SettleDebt);
        Society::patch(credit,{&edit,1},{&result,1});
        check(result.status==Society::PatchRejectReason::InvalidArgs,"meal loans cannot be settled twice");
        runTo(credit,credit.s.now+1);
        Society::drainEvents(credit);
        const auto due = Society::serialize(credit);
        auto replay = Society::makeSim(wMage,cfg);
        Society::deserialize(replay,due);
        for(auto* test:{&credit,&replay}) {
          auto& ledger = test->s.social;
          ledger.nextDailyAt = Society::SimTime(test->s.now);
          Society::detail::onSocialEvent(*test,0);
          check(Society::findRelation(*test,6,5)->debt==-10,"one meal must remain protected at settlement");
          ledger.gold[6] += 10;
          ledger.gold[5] -= 10;
          ledger.nextDailyAt = Society::SimTime(test->s.now);
          Society::detail::onSocialEvent(*test,0);
          check(Society::findRelation(*test,6,5)->debt==0 && Society::findRelation(*test,5,6)->debt==0 &&
                ledger.gold[6]==10,"funded debt must settle once after reload");
          }
        // The checkpoint writes unordered maps in iteration order. Compare actual balances by resident.
        check(bank.gold==replay.s.social.gold && bank.treasuryGold==replay.s.social.treasuryGold &&
              bank.merchantFood==replay.s.social.merchantFood,"loan replay must match");
        const auto cash = bank.gold;
        transfer(Society::SocialAction::ConflictAmends);
        check(bank.gold==cash,"a stale repayment must not create reverse debt or income");
        bank.merchantFood[0] = wMage.config.social.merchantTargetFood;
        const auto normalBid = Society::goodsPrice(credit,0);
        check(normalBid==6 && Society::foodPrice(credit,0)==8 && Society::mealPrice(credit,0)==6,
              "at target stock a delivery must leave room for sales tax");
        bank.merchantFood[0] = 0;
        check(Society::goodsPrice(credit,0)>normalBid,"depletion must raise the funded bid");
        }

        wMage.config.social.economicMemory = false;
        // Two short visits to the same field can finish a single unfunded lot.
        {
        auto farm = Society::makeSim(wMage,cfg);
        auto& ledger = farm.s.social;
        ledger.socialRole[2] = uint8_t(Society::SocialRole::Producer);
        ledger.goodsStock[2] = 0;
        const auto field = uint16_t(std::find(wMage.stateNames.begin(),wMage.stateNames.end(),"ZS_PICK_FP")-
                                    wMage.stateNames.begin());
        const auto visit = [&](Society::Sim& sim) {
          Society::detail::socialOnNeedFilled(sim,2,field,35*60);
          };
        runTo(farm,farm.s.now+1);
        Society::drainEvents(farm);
        visit(farm);
        check(!ledger.foodCargo[2],"unfinished work must not create harvest");
        const auto saved = Society::serialize(farm);
        auto invalid = farm;
        invalid.s.social.fieldProgress.at(2).seconds = 3600;
        bool rejected = false;
        try {
          (void)Society::serialize(invalid);
          } catch(const std::exception&) {
          rejected = true;
          }
        check(rejected,"a complete lot cannot be saved as unfinished work");
        auto resumed = Society::makeSim(wMage,cfg);
        Society::deserialize(resumed,saved);
        resumed.s.now += 45*60;
        visit(resumed);
        check(resumed.s.social.foodCargo[2]==1 && resumed.s.social.goodsStock[2]==1 &&
              resumed.s.social.fieldProgress.empty(),"two short visits across reload must yield one lot");
        auto other = farm;
        const auto first = ledger.fieldProgress.at(2).point;
        const auto second = first==1 ? 2u : 1u;
        Society::allocChosenActivity(other.s,2).point = second;
        Society::detail::setState(other,2,field,Society::ActivityReason::Chosen,first);
        Society::freeChosenActivity(other.s,2);
        other.s.now += 35*60;
        Society::detail::setState(other,2,Society::NoState,Society::ActivityReason::Return,first);
        check(!other.s.social.foodCargo[2] && other.s.social.fieldProgress.at(2).point==second,
              "two fields reached from one waypoint must not share work");
        Society::detail::setState(other,2,Society::NoState,Society::ActivityReason::Return,first);
        check(!other.s.social.foodCargo[2],"repeated settlement must not credit the same interval");
        auto moving = farm;
        moving.s.state[2] = field;
        moving.s.flags[2] |= Society::Moving;
        moving.s.now += 35*60;
        Society::syncActor(moving,2,{first,false});
        check(!moving.s.social.foodCargo[2],"sync must not count travel as field work");
        auto tomorrow = farm;
        tomorrow.s.now += Society::DaySeconds;
        visit(tomorrow);
        check(!tomorrow.s.social.foodCargo[2],"unfinished work must expire at the day boundary");
        auto full = farm;
        full.s.social.goodsStock[2] = 16;
        visit(full);
        check(!full.s.social.foodCargo[2] && full.s.social.goodsStock[2]==16,"respect inventory limit");
        Society::Traveler traveler;
        Society::detail::socialExportTraveler(farm,2,traveler);
        check(ledger.fieldProgress.empty() && !traveler.foodCargo,"work in progress belongs to the source field");
        }
        // Follow a field lot from labor through a funded delivery to one meal.
        {
        auto supply = Society::makeSim(wMage,cfg);
        supply.flows.resize(wMage.npcs.size());
        auto& store = supply.s.social;
        store.socialRole[2] = uint8_t(Society::SocialRole::Producer);
        store.goodsStock[2] = 0;
        const auto field = uint16_t(std::find(wMage.stateNames.begin(),wMage.stateNames.end(),"ZS_PICK_FP")-
                                    wMage.stateNames.begin());
        const auto work = [&](int minutes) {
          Society::detail::socialOnNeedFilled(supply,2,field,minutes*60);
          };
        work(30);
        work(60);
        work(60);
        check(store.foodCargo[2]==1 && supply.flows[2].supplySlow==1 && supply.flows[2].supplyFull==1,
              "full stores permit one buffered lot only after an hour of work");
        auto anchored = supply;
        anchored.traceMarket = true;
        anchored.s.entry[2] = 0; // Lobart's field routine, without a duty group.
        anchored.s.now = anchored.s.social.nextDailyAt;
        Society::detail::onSocialEvent(anchored,0);
        const auto& losses = anchored.marketObservations;
        check(losses.size()==1 && losses.front().npc==2 && losses.front().anchored &&
              std::string(losses.front().kind)=="cargo_loss" && losses.front().cargo==1 &&
              !anchored.s.social.foodCargo[2],"a routine anchor prevents rescue of a lost field lot");
        store.merchantFood[0] = 0;
        work(29);
        check(store.foodCargo[2]==1,"high prices must not skip the labor floor");
        work(30);
        check(store.foodCargo[2]==2,"scarcity should make the next half-hour productive");
        const auto trade = [&](uint32_t who, Society::SocialAction action, uint8_t payload=0) {
          supply.s.place[who] = 1;
          auto& batch = supply.s.batch;
          batch = bmb;
          batch.npc[0] = who;
          batch.menu[0].socialAction = action;
          batch.menu[0].payloadSlot = payload;
          const Society::Choice choice{who,0,Society::Chooser::Teacher};
          Society::act(supply,{&choice,1});
          };
        store.gold[0] = 40;
        supply.traceMarket = true;
        trade(2,Society::SocialAction::TradeSellGoods);
        check(store.foodCargo[2]==1 && store.merchantFood[0]==2 && supply.flows[2].cargoSold==1 &&
              supply.flows[2].goodsRevenue==supply.flows[0].goodsCost && supply.flows[0].goodsCost>0,
              "one crop delivery must fund the supplier and create exactly two portions");
        store.goodsStock[6] = 1;
        trade(6,Society::SocialAction::TradeSellGoods,1);
        check(store.goodsStock[6]==1 && supply.flows[6].deliveryRejected==1 && store.merchantFood[0]==2,
              "the inn must refuse tools without consuming or converting them");
        trade(5,Society::SocialAction::TradeBuyMeal);
        check(supply.flows[5].mealsBought==1 && store.merchantFood[0]==1,
              "a purchased meal must leave exactly one portion from this delivery");
        const auto& events = supply.marketObservations;
        check(events.size()==6 && std::string(events[0].kind)=="sale_start" &&
              std::string(events[1].kind)=="sale_paid" && events[1].cargo==1 &&
              events[1].amount==supply.flows[2].goodsRevenue && events[1].gold==store.gold[2] &&
              std::string(events[3].kind)=="sale_failed" && std::string(events[3].reason)=="capacity" &&
              std::string(events[5].kind)=="meal_paid" && events[5].amount==supply.flows[5].foodCost,
              "market observations must distinguish rejection from settlement and report closing stocks");
        }

        wMage.config.social.economicMemory = true;
        // One standing ask. A stale surplus bid must not silently pay the counter.
        {
        auto market = Society::makeSim(wMage,cfg);
        market.flows.resize(wMage.npcs.size());
        auto& stock = market.s.social;
        using Action = Society::SocialAction;
        const auto trade = [&](Society::Sim& test, uint32_t who, uint32_t other, Action action, uint8_t terms) {
          Society::detail::socialOnPlaceChange(test,who,test.s.place[who],test.s.place[other]);
          test.s.place[who] = test.s.place[other];
          test.s.flags[who] &= uint8_t(~Society::Moving); // Force arrival at the counter.
          auto& batch = test.s.batch;
          batch = bmb;
          batch.npc[0] = who;
          batch.menu[0].targetNpc = other;
          batch.menu[0].point = test.s.place[other];
          batch.menu[0].socialAction = action;
          batch.menu[0].payloadSlot = terms;
          const Society::Choice choice{who,0,Society::Chooser::Teacher};
          Society::act(test,{&choice,1});
          };
        {
          auto retail = wMage;
          retail.config.social.merchantTargetFood = 24;
          retail.config.social.economicMemory = false;
          auto shop = Society::makeSim(retail,cfg);
          auto& ledger = shop.s.social;
          ledger.merchantFood[0] = 22;
          ledger.goodsStock[2] = ledger.foodCargo[2] = 2;
          check(Society::mealPrice(shop,0)==6 && Society::goodsPrice(shop,0)==6,
                "22 of 24 portions still round to base meal and bid");
          trade(shop,2,0,Action::TradeSellGoods,0);
          trade(shop,2,0,Action::TradeSellGoods,0);
          check(ledger.merchantFood[0]==24 && ledger.foodCargo[2]==1,"accept exactly one more two-portion lot");
          shop.shelfPrices.resize(retail.npcs.size());
          auto& shelf = shop.shelfPrices[0];
          shelf.received.assign(22,shop.s.now);
          ledger.merchantFood[0] = 22;
          shop.s.now += Society::DaySeconds/2;
          check(Society::mealPrice(shop,0)==5 && Society::foodPrice(shop,0)==6 && Society::goodsPrice(shop,0)==4,
                "aged shelf with zero sales gets a discount before full capacity and lowers the capped bid");
          shelf.yesterday = 22;
          check(Society::mealPrice(shop,0)==6,"a day of demand restores the price");
          shelf.received.clear();
          ledger.merchantFood[0] = 0;
          check(Society::mealPrice(shop,0)==7,"an empty shelf never discounts");
        }
        // Lots harvested on opposite sides of the daily tick get the same shelf life.
        {
          using Store = Society::FoodStore;
          auto dated = wMage;
          auto& policy = dated.config.social;
          policy.foodLifetime = 2*Society::DaySeconds;
          policy.uniformStart = true;
          policy.startFood = 0;
          policy.economicMemory = false;
          auto town = Society::makeSim(dated,cfg);
          auto& food = town.s.social;
          food.socialRole[2] = uint8_t(Society::SocialRole::Producer);
          const auto field = uint16_t(std::find(dated.stateNames.begin(),dated.stateNames.end(),"ZS_PICK_FP")-
                                      dated.stateNames.begin());
          const auto first = dated.startTime()+Society::DaySeconds-1;
          const auto second = first+1800;
          town.s.now = first;
          Society::detail::socialOnNeedFilled(town,2,field,1800);
          ++town.s.now;
          Society::detail::onSocialEvent(town,0);
          town.s.now = second;
          Society::detail::socialOnNeedFilled(town,2,field,1800);
          check(food.foodCargo[2]==2,"the daily tick must preserve the previous harvest");
          trade(town,2,0,Action::TradeSellGoods,0);
          check(food.merchantFood[0]==2 && food.foodDates.at({Store::Shelf,0}).at(1).born==first &&
                food.foodDates.at({Store::Cargo,2}).at(0).born==second,
                "delivery splits the oldest lot without refreshing either portion");
          auto raid = town;
          policy.foodReserve = true;
          trade(raid,2,0,Action::TradeSellGoods,0);
          policy.foodReserve = false;
          auto& ledger = raid.s.social;
          check(ledger.foodDates.at({Store::Reserve,0}).front().born==first,"reserve keeps the oldest portion");
          for(uint32_t i=0;i<dated.npcs.size();++i)
            if(i!=5)
              raid.s.state[i] = uint16_t(std::find(dated.stateNames.begin(),dated.stateNames.end(),"ZS_SLEEP")-
                                         dated.stateNames.begin());
          trade(raid,5,0,Action::Steal,0);
          check(ledger.foodDates.at({Store::Personal,5}).front().born==first,"theft keeps the reserve date");
          ledger.homes.resize(dated.npcs.size());
          ledger.homes[5].partner = 6;
          ledger.homes[6].partner = 5;
          ledger.homes[5].food = 1;
          --ledger.foodStock[5];
          Society::detail::moveFood(raid,Store::Personal,5,Store::Home,5);
          check(Society::takeHomeRation(raid,6) && ledger.foodDates.at({Store::Personal,6}).front().born==first,
                "withdrawing a family ration keeps its date");
          Society::validateFoodDates(ledger,raid.s.now,policy.foodLifetime);

          trade(town,2,0,Action::TradeSellGoods,0);
          trade(town,5,0,Action::TradeBuyMeal,0);
          town.s.now = first+policy.foodLifetime-1;
          Society::detail::expireFood(town);
          check(food.merchantFood[0]==3,"all unsold portions survive until the exact deadline");
          ++town.s.now;
          Society::detail::expireFood(town);
          check(food.merchantFood[0]==2 && food.foodDates.at({Store::Shelf,0}).at(0).born==second,
                "one older portion was eaten first and the other expired");
          town.s.now = second+policy.foodLifetime;
          Society::detail::expireFood(town);
          check(!food.merchantFood[0] && food.goodsStock[2]==1,"only the tool survives both harvests");
          Society::validateFoodDates(food,town.s.now,policy.foodLifetime);

          policy.startFood = 2;
          auto fresh = Society::makeSim(dated,cfg);
          runTo(fresh,fresh.s.now+1);
          Society::drainEvents(fresh);
          auto restored = Society::makeSim(dated,cfg);
          Society::deserialize(restored,Society::serialize(fresh));
          const auto packet = Society::exportTraveler(restored,5,5005);
          auto arrived = packet;
          arrived.foodDates.clear();
          Society::deserializeTravelerSocial(arrived,Society::serializeTravelerSocial(packet));
          const auto guest = Society::importTraveler(restored,arrived,0,1);
          auto& stores = restored.s.social;
          check(stores.foodDates.at({Store::Personal,guest}).at(0).born==dated.startTime(),
                "reload and travel must preserve the original date of the packed meals");
          Society::syncActor(restored,guest,{0,true});
          restored.flows.resize(dated.npcs.size());
          check(Society::importTraveler(restored,arrived,0,1)==guest,"recycle guest slot");
          Society::validateFoodDates(stores,restored.s.now,policy.foodLifetime);
          restored.s.now = dated.startTime()+policy.foodLifetime;
          Society::detail::expireFood(restored);
          check(!stores.foodStock[guest] && !stores.foodStock[6],"guest and resident meals expire together");
          Society::validateFoodDates(stores,restored.s.now,policy.foodLifetime);
        }
        stock.gold[5] = 13;
        stock.gold[2] = 0;
        stock.foodStock[5] = 0;
        stock.goodsStock[2] = stock.foodCargo[2] = 2;
        {
          auto direct = market;
          direct.traceMarket = true;
          direct.directPrices.resize(wMage.npcs.size());
          auto& lots = direct.directPrices[2];
          lots.received = {direct.s.now,direct.s.now+1};
          direct.s.now += Society::DaySeconds/2;
          lots.yesterday = 2;
          check(!lots.surplus(direct.s.now),"one day of sales covers the old lot");
          lots.refused = true;
          trade(direct,5,2,Action::TradeBuyFood,Society::PeerBid);
          trade(direct,5,2,Action::TradeBuyFood,Society::PeerDiscount);
          trade(direct,5,2,Action::TradeBuyFood,Society::PeerDiscount);
          check(direct.peerSettlements.size()==1 && direct.peerSettlements.front().amount==4 &&
                direct.s.social.gold[5]==9 && lots.today==1 && !lots.refused,
                "stale bids fail and the discount clears with the refused lot");
        }
        wMage.config.social.marketExchange = false;
        trade(market,5,2,Action::TradeBuyFood,Society::PeerBid);
        check(stock.gold[5]==13 && stock.foodCargo[2]==2 && !market.flows[5].firstTradeAt,
              "disabled exchange rejects a stale bid");
        wMage.config.social.marketExchange = true;
        trade(market,5,2,Action::TradeBuyFood,Society::PeerBid);
        trade(market,5,2,Action::TradeBuyFood,Society::PeerBid);
        check(stock.gold[5]==7 && stock.gold[2]==6 && stock.foodCargo[2]==1 && stock.foodStock[5]==2,
              "only the surplus lot may clear at the opening bid");
        trade(market,5,2,Action::TradeBuyFood,Society::PeerCounter);
        check(stock.gold[5]==0 && stock.gold[2]==13 && stock.foodStock[5]==4 && !stock.goodsStock[2],
              "last lot must clear at the counter price");
        stock.goodsStock[5] = 1;
        stock.goodsStock[2] = stock.foodCargo[2] = 1;
        stock.foodStock[5] = 15;
        trade(market,5,2,Action::TradeBuyFood,Society::PeerBarter);
        check(stock.foodStock[5]==15 && stock.goodsStock[5]==1 && stock.foodCargo[2]==1,"reject overflow");
        stock.foodStock[5] = 0;
        trade(market,5,2,Action::TradeBuyFood,Society::PeerBarter);
        check(stock.foodStock[5]==2 && !stock.goodsStock[5] && !stock.foodCargo[2] && stock.goodsStock[2]==1 &&
              stock.gold[2]==13 && !stock.gold[5],"barter must exchange a tool for two portions without cash");

        stock.merchantFood[0] = 0;
        stock.gold[0] = 0;
        stock.gold[5] = 8;
        stock.foodStock[5] = 0;
        stock.goodsStock[2] = stock.foodCargo[2] = 1;
        const auto deposit = [&]() { trade(market,2,0,Action::TradeSellGoods,Society::Consign); };
        deposit();
        check(stock.consignments.count(0) && !stock.goodsStock[2] && stock.gold[2]==13 &&
              !stock.gold[0] && !stock.merchantFood[0],"empty shop must hold the lot without paying");
        trade(market,2,0,Action::TradeSellGoods,Society::Reclaim);
        check(stock.foodCargo[2]==1 && stock.consignments.empty() && market.flows[2].cancelled==1,
              "cancellation must restore exactly one lot");
        deposit();
        runTo(market,market.s.now+1);
        Society::addBelief(market,5,{12,1,uint32_t(market.s.now/60),uint8_t(Society::BeliefKind::Vacancy),0,210,0});
        Society::drainEvents(market);
        auto replay = Society::makeSim(wMage,cfg);
        Society::deserialize(replay,Society::serialize(market));
        const auto* opening = Society::economicBelief(replay,5,Society::BeliefKind::Vacancy);
        check(opening && opening->subject==12 && opening->object==1 && opening->strength==210,
              "economic reports must survive checkpoint reload");
        for(auto* test:{&market,&replay}) {
          auto& ledger = test->s.social;
          const auto treasury = ledger.treasuryGold;
          trade(*test,5,0,Action::TradeBuyFood,Society::BuyConsigned);
          check(ledger.consignments.empty() && ledger.gold[2]==19 && ledger.gold[0]==1 &&
                ledger.treasuryGold==treasury+1 && !ledger.gold[5] && ledger.foodStock[5]==2,
                "commission sale must split eight coins between owner, shop and treasury after reload");
          }
        stock.goodsStock[2] = stock.foodCargo[2] = 1;
        deposit();
        const auto expire = [&]() {
          stock.nextDailyAt = Society::SimTime(market.s.now);
          Society::detail::onSocialEvent(market,0);
          };
        expire();
        check(stock.consignments.empty() && stock.foodCargo[2]==1 && market.flows[2].returned==2,
              "daily close must return the unsold lot");
        deposit();
        stock.goodsStock[2] = stock.foodCargo[2] = 4;
        trade(market,2,0,Action::TradeSellGoods,Society::Reclaim);
        check(stock.consignments.count(0) && stock.foodCargo[2]==4,"a full owner cannot reclaim a fifth lot");
        Society::syncActor(market,0,{1,true});
        check(stock.consignments.empty() && market.flows[2].lotSpoiled==1 && stock.goodsStock[2]==4,
              "an unreturnable lot must spoil once");
        }

        auto closed = Society::makeSim(wMage,cfg);
        closed.flows.resize(wMage.npcs.size());
        auto& ledger = closed.s.social;
        ledger.treasuryGold = 1;
        ledger.merchantFood[0] = 0;
        const auto money = [&]() {
          int64_t total = ledger.treasuryGold;
          for(auto balance:ledger.gold)
            total += balance;
          return total;
          };
        Society::Patch gift{};
        gift.kind = Society::PatchKind::TransferResource;
        gift.npc = 5;
        gift.otherNpc = Society::PlayerId;
        gift.goldDelta = 1;
        Society::PatchResult rejected{};
        const auto initial = money();
        const auto initialGold = ledger.gold;
        const auto initialGoods = ledger.goodsStock;
        const auto initialFood = ledger.foodStock;
        Society::patch(closed,{&gift,1},{&rejected,1});
        check(rejected.status==Society::PatchRejectReason::InvalidArgs && money()==initial,
              "strict economy must reject external resource transfers");
        for(int day=1; day<=7; ++day) {
          runTo(closed,wMage.startTime()+day*Society::DaySeconds);
          check(ledger.treasuryGold>=0 && money()==initial,"strict economy must conserve funded money");
          int64_t expectedTreasury = 1;
          for(size_t i=0; i<closed.flows.size(); ++i) {
            const auto& flows = closed.flows[i];
            expectedTreasury += flows.treasuryDelta(true);
            check(initialGold[i]+flows.goldDelta()==ledger.gold[i] &&
                  initialFood[i]+flows.foodDelta()==ledger.foodStock[i] &&
                  initialGoods[i]+flows.goodsDelta()==ledger.goodsStock[i],"individual daily flows must reconcile");
            }
          check(ledger.treasuryGold==expectedTreasury && ledger.merchantFood[0]==closed.flows[0].shopDelta(),
                "treasury and depleted shop must reconcile daily");
          check(ledger.merchantFood[0]<=int64_t(ledger.stats.tradesGoods)*2,"strict stores cannot restock for free");
          }

        check(closed.flows[3].shiftMissCount+closed.flows[4].shiftMissCount>0,
              "a depleted treasury must skip unfunded guard wages");
        Society::Task due{};
        due.executor = 5;
        due.giver = Society::PlayerId;
        due.status = uint8_t(Society::TaskStatus::Done);
        due.reward = 1;
        due.id = uint32_t(ledger.tasks.size());
        ledger.tasks.push_back(due);
        ledger.unpaidTasks.push_back(due.id);
        ledger.treasuryGold = 10000;
        const auto funded = money();
        runTo(closed,wMage.startTime()+8*Society::DaySeconds);
        check(ledger.unpaidTasks.empty() && money()==funded,"funded rewards must settle without travel");

        // 9ar. P2: Delegated NPC-funded Directive completed abroad must conserve gold (debit giver on returnHome).
        auto simConHome = Society::makeSim(w,cfg);
        auto districtCfg = cfg;
        districtCfg.residentOffset = 8;
        auto simConAbr  = Society::makeSim(w,districtCfg);
        simConHome.s.social.gold[5] = 30; // delegator
        simConHome.s.social.gold[6] = 30; // executor
        Society::Patch pCP{};
        pCP.kind = Society::PatchKind::CreateTask; pCP.npc = 5; pCP.otherNpc = Society::PlayerId;
        pCP.subKind = uint8_t(Society::TaskKind::Directive); pCP.point = 0; pCP.minutes = 180; pCP.goldDelta = 10;
        Society::PatchResult rCP{};
        Society::patch(simConHome,{&pCP,1},{&rCP,1});
        Society::Patch pCC{};
        pCC.kind = Society::PatchKind::CreateTask; pCC.npc = 6; pCC.otherNpc = 5;
        pCC.subKind = uint8_t(Society::TaskKind::Directive); pCC.point = 0; pCC.minutes = 180; pCC.goldDelta = 5;
        pCC.parentTask = rCP.createdId;
        Society::PatchResult rCC{};
        Society::patch(simConHome,{&pCC,1},{&rCC,1});
        // Match real TaskDelegate on a point-targeted Directive: giver=5 (NPC), targetNpc=NoNpc, targetObj=0.
        simConHome.s.social.tasks[rCC.createdId].targetNpc = Society::NoNpc;
        auto tConOut = Society::exportTraveler(simConHome,6,6);
        auto transit = tConOut;
        transit.hasSocial = false;
        transit.gold = 0;
        transit.activeTask = {};
        Society::deserializeTravelerSocial(transit,Society::serializeTravelerSocial(tConOut));
        check(transit.hasSocial && transit.gold==30 && transit.activeTask.id==rCC.createdId,
              "district transit must preserve the wallet and task");
        const uint32_t gCon = Society::importTraveler(simConAbr,transit,0,0);
        runTo(simConAbr,w.startTime()+15*60);
        check(simConAbr.s.social.activeTask[gCon]==Society::NoTask,
              "a visitor's global ID must not resolve to the same-numbered native slot");
        auto tConBack = Society::exportTraveler(simConAbr,gCon,6);
        Society::returnHome(simConHome,6,tConBack,0);
        check(simConHome.s.social.gold[5]==35 && simConHome.s.social.gold[6]==35,
              "delegated NPC-funded task completed abroad must debit giver on returnHome and conserve gold");

        // 9as. P2: Crowded point (>48 residents) must preserve identical candidate menus across checkpoint restore.
        auto simCrd = Society::makeSim(w,cfg);
        auto simCrdSrc = Society::makeSim(w,cfg);
        for(uint32_t k=0; k<60; ++k) {
          auto tg = Society::exportTraveler(simCrdSrc,6,6000+k);
          Society::importTraveler(simCrd,tg,0,0);
          }
        // Trigger swap-and-pop reordering at wp 0 by moving early guests away.
        for(uint32_t k=0; k<16; ++k)
          Society::syncActor(simCrd,8+k,{4,false});
        runTo(simCrd,w.startTime()+10);
        Society::drainEvents(simCrd);
        const std::string crdCk = Society::serialize(simCrd);
        auto simCrd2 = Society::makeSim(w,cfg);
        Society::deserialize(simCrd2,crdCk);
        check(simCrd.s.social.pointOccupants(0)==simCrd2.s.social.pointOccupants(0),
              "crowded-point occupancy order must be preserved bit-for-bit across checkpoint restore");

        // 9at. P2: Relation to a guest with residentId >= slot count must resolve to guest slot in candidate search.
        // The guest is outside the local radius. Sleeping neighbours cannot
        // supply a conversation and must not suppress the longer visit.
        auto visitWorld = w;
        visitWorld.config.decisions.travelLimit = 1;
        auto simRelG = Society::makeSim(visitWorld,cfg);
        for(uint16_t st=0; st<w.stateRow.size(); ++st)
          if(w.stateRow[st]!=Society::NoState && w.config.states.asleep[w.stateRow[st]])
            for(uint32_t i=0; i<w.npcs.size(); ++i)
              if(i!=5)
                simRelG.s.state[i] = st;
        auto simRelSrc = Society::makeSim(w,cfg);
        auto tRelG = Society::exportTraveler(simRelSrc,6,5005);
        const uint32_t gRel = Society::importTraveler(simRelG,tRelG,3,3); // WP_BARRACKS (2 hops from WP_SQUARE)
        Society::upsertRelation(simRelG,5,5005,120,+40,+40,0);
        simRelG.s.needLevel[5*visitWorld.config.needs.size()+visitWorld.socialIdx.needSocial] = 0.2; // low social
        Society::DecisionBatch rgb;
        Society::advanceToMenu(simRelG,rgb,w.startTime()+10);
        bool sawGuestChat = false;
        for(size_t r=0; r<rgb.size(); ++r)
          if(rgb.npc[r]==5)
            for(size_t j=0; j<rgb.count[r]; ++j)
              if(rgb.mask[r*rgb.stride+j] && rgb.menu[r*rgb.stride+j].type==Society::OptionType::Social &&
                 rgb.menu[r*rgb.stride+j].targetNpc==gRel &&
                 rgb.menu[r*rgb.stride+j].socialAction==Society::SocialAction::Chat &&
                 rgb.menu[r*rgb.stride+j].travel>visitWorld.config.decisions.travelLimit)
                sawGuestChat = true;
        check(sawGuestChat,"known guest acquaintance (residentId 5005) must resolve to local slot in social menu");

        // 9au. P2: Outgoing guard paid at shift boundary must retain ShiftHandoff eligibility (DutyHandoffDue).
        auto simHo = Society::makeSim(w,cfg);
        // Run routine-only until 18:00 shift boundary (2 guards -> 12h shifts: 06-18 & 18-06; guard 3 gets paid, DutyHandoffDue set).
        const Society::Time hoEnd = 18*3600+5;
        bool sawHandoffOpt = false;
        while(simHo.s.now<hoEnd) {
          Society::DecisionBatch hb;
          if(Society::advanceToMenu(simHo,hb,hoEnd)==0) break;
          std::vector<Society::Choice> hc(hb.size());
          for(size_t r=0; r<hb.size(); ++r) {
            if(hb.npc[r]==3)
              for(size_t j=0; j<hb.count[r]; ++j)
                if(hb.mask[r*hb.stride+j] && hb.menu[r*hb.stride+j].type==Society::OptionType::Social &&
                   hb.menu[r*hb.stride+j].socialAction==Society::SocialAction::ShiftHandoff)
                  sawHandoffOpt = true;
            hc[r] = {hb.npc[r],0,Society::Chooser::Routine}; // keep everyone on routine
            }
          Society::act(simHo,hc);
          }
        check(sawHandoffOpt,"outgoing guard paid at shift boundary must still be offered ShiftHandoff");

        // 9av. P2: setTravelGoal mid-walk must reindex social occupancy so arrival indexes destination correctly.
        auto simRedir = Society::makeSim(w,cfg);
        Society::syncActor(simRedir,2,{4,false}); // Lobart at wp 4
        Society::setTravelGoal(simRedir,2,3);     // walk 4 -> 0 -> 2 -> 3 (1700 cm = ~214 game sec)
        runTo(simRedir,w.startTime()+130);        // past wp 0 on way to wp 3 (rebased curPoint == 0 != 4)
        Society::setTravelGoal(simRedir,2,1);     // redirect mid-walk toward wp 1
        runTo(simRedir,w.startTime()+400);        // arrives at wp 1
        const uint32_t g1 = w.points.graph[1];
        const bool atDest = simRedir.s.place[2]==1 && simRedir.s.social.isAtPoint(2,g1);
        check(atDest,"setTravelGoal mid-walk must keep social occupancy synchronized at final destination");

        // 9aw. P2: FetchFood targeting guest residentId 10000 must NOT deliver to replacement resident 20000 reusing slot.
        auto simSlot = Society::makeSim(w,cfg);
        auto simSlotSrc = Society::makeSim(w,cfg);
        auto t10k = Society::exportTraveler(simSlotSrc,6,10000);
        const uint32_t g10k = Society::importTraveler(simSlot,t10k,0,0);
        simSlot.s.social.foodStock[5] = 4;
        Society::Patch pFF{};
        pFF.kind = Society::PatchKind::CreateTask; pFF.npc = 5; pFF.otherNpc = g10k;
        pFF.subKind = uint8_t(Society::TaskKind::FetchFood); pFF.point = 0; pFF.minutes = 120;
        Society::PatchResult rFF{};
        Society::patch(simSlot,{&pFF,1},{&rFF,1});
        // Resident 10000 leaves, resident 20000 takes the exact same recycled guest slot!
        Society::exportTraveler(simSlot,g10k,10000);
        auto t20k = Society::exportTraveler(simSlotSrc,6,20000);
        t20k.gold = 0; t20k.foodStock = 0;
        const uint32_t g20k = Society::importTraveler(simSlot,t20k,0,0);
        runTo(simSlot,w.startTime()+15*60);
        check(g20k==g10k && simSlot.s.social.tasks[rFF.createdId].status==uint8_t(Society::TaskStatus::Active) &&
              simSlot.s.social.foodStock[g20k]==0,
              "FetchFood targeting departed guest 10000 must not deliver to replacement guest 20000 in recycled slot");

        // 9ax. P2: In-memory save()/restore() must preserve exact atPoint occupancy order on crowded points.
        auto simMem = Society::makeSim(w,cfg);
        auto simMemSrc = Society::makeSim(w,cfg);
        for(uint32_t k=0; k<55; ++k) {
          auto tg = Society::exportTraveler(simMemSrc,6,7000+k);
          Society::importTraveler(simMem,tg,0,0);
          }
        for(uint32_t k=0; k<12; ++k)
          Society::syncActor(simMem,8+k,{4,false});
        const auto savedMem = Society::save(simMem);
        auto simMem2 = Society::makeSim(w,cfg);
        Society::restore(simMem2,savedMem);
        check(simMem.s.social.pointOccupants(0)==simMem2.s.social.pointOccupants(0),
              "in-memory save()/restore() must preserve exact atPoint occupancy order");

        // 9ay. P2: SettleDebt must not offer TaskDelegate (personal debt cannot be discharged by proxy).
        auto simSd = Society::makeSim(w,cfg);
        Society::upsertRelation(simSd,5,6,120,+40,+120,-10,Society::RelActiveDebt); // Diego owes Lester 10g
        Society::upsertRelation(simSd,5,7,120,+40,+120,0); // Diego trusts Hagen
        Society::Patch pSd{};
        pSd.kind = Society::PatchKind::CreateTask; pSd.npc = 5; pSd.otherNpc = 6;
        pSd.subKind = uint8_t(Society::TaskKind::SettleDebt); pSd.point = 0; pSd.minutes = 120;
        Society::PatchResult rSd{};
        Society::patch(simSd,{&pSd,1},{&rSd,1});
        Society::DecisionBatch sdb;
        Society::advanceToMenu(simSd,sdb,w.startTime());
        bool offeredSdDel = false;
        for(size_t r=0; r<sdb.size(); ++r)
          if(sdb.npc[r]==5)
            for(size_t j=0; j<sdb.count[r]; ++j)
              if(sdb.mask[r*sdb.stride+j] && sdb.menu[r*sdb.stride+j].type==Society::OptionType::Social &&
                 sdb.menu[r*sdb.stride+j].socialAction==Society::SocialAction::TaskDelegate)
                offeredSdDel = true;
        check(!offeredSdDel,"SettleDebt must not offer TaskDelegate to avoid proxy debt discharge");

        // 9az. P2: Compacting expired beliefs must also remap targetObj on suspended delegated DeliverNews parents.
        auto simCmp = Society::makeSim(w,cfg);
        Society::BeliefSlot oldB{}, pinB{};
        oldB.subject = 1; oldB.object = 2; oldB.timeMin = 0; // expires after 3 days
        oldB.kind = uint8_t(Society::BeliefKind::Helped); oldB.source = uint8_t(Society::BeliefSource::Heard); oldB.strength = 100;
        pinB.subject = 5; pinB.object = 6; pinB.timeMin = uint32_t(w.startTime()/60);
        pinB.kind = uint8_t(Society::BeliefKind::Helped); pinB.source = uint8_t(Society::BeliefSource::Saw); pinB.strength = 210;
        Society::addBelief(simCmp,5,oldB); // slot 0
        Society::addBelief(simCmp,5,pinB); // slot 1
        Society::Patch pParC{};
        pParC.kind = Society::PatchKind::CreateTask; pParC.npc = 5; pParC.otherNpc = 7;
        pParC.subKind = uint8_t(Society::TaskKind::DeliverNews); pParC.point = 1; pParC.minutes = 10000;
        Society::PatchResult rParC{};
        Society::patch(simCmp,{&pParC,1},{&rParC,1});
        // Delegate to NPC 6 (clears activeTask[5] while parent stays Active with targetObj == 1).
        Society::addBelief(simCmp,6,pinB);
        Society::Patch pChC{};
        pChC.kind = Society::PatchKind::CreateTask; pChC.npc = 6; pChC.otherNpc = 7;
        pChC.subKind = uint8_t(Society::TaskKind::DeliverNews); pChC.point = 0; pChC.minutes = 10000;
        pChC.parentTask = rParC.createdId;
        Society::PatchResult rChC{};
        Society::patch(simCmp,{&pChC,1},{&rChC,1});
        // Advance clock past gossip TTL and trigger compaction via addBelief on NPC 5.
        simCmp.s.now += 5*Society::DaySeconds;
        Society::BeliefSlot freshB = pinB;
        freshB.subject = 3; freshB.timeMin = uint32_t(simCmp.s.now/60);
        Society::addBelief(simCmp,5,freshB);
        check(simCmp.s.social.tasks[rParC.createdId].targetObj==0,
              "belief compaction must remap targetObj on suspended delegated DeliverNews parent task");

        // 9ba. P2: Delegated parent task must not reward a replacement guest reusing departed executor's slot.
        auto simPEx = Society::makeSim(w,cfg);
        auto simPExSrc = Society::makeSim(w,cfg);
        auto tP10 = Society::exportTraveler(simPExSrc,6,10000);
        tP10.gold = 30;
        const uint32_t gP10 = Society::importTraveler(simPEx,tP10,0,0);
        Society::Patch pGP{};
        pGP.kind = Society::PatchKind::CreateTask; pGP.npc = gP10; pGP.otherNpc = Society::PlayerId;
        pGP.subKind = uint8_t(Society::TaskKind::Directive); pGP.point = 0; pGP.minutes = 180; pGP.goldDelta = 10;
        Society::PatchResult rGP{};
        Society::patch(simPEx,{&pGP,1},{&rGP,1});
        Society::Patch pGC{};
        pGC.kind = Society::PatchKind::CreateTask; pGC.npc = 5; pGC.otherNpc = gP10;
        pGC.subKind = uint8_t(Society::TaskKind::Directive); pGC.point = 0; pGC.minutes = 180;
        pGC.parentTask = rGP.createdId;
        pGC.goldDelta = 5;
        Society::PatchResult rGC{};
        Society::patch(simPEx,{&pGC,1},{&rGC,1});
        simPEx.s.social.tasks[rGC.createdId].targetNpc = Society::NoNpc;
        // Resident 10000 leaves; resident 20000 reuses the exact same guest slot!
        auto departed = Society::exportTraveler(simPEx,gP10,10000);
        auto tP20 = Society::exportTraveler(simPExSrc,6,20000);
        tP20.gold = 30;
        const uint32_t gP20 = Society::importTraveler(simPEx,tP20,0,0);
        runTo(simPEx,w.startTime()+15*60);
        check(gP20==gP10 && simPEx.s.social.gold[gP20]==30,
              "suspended delegated parent must not pay reward to replacement guest reusing departed executor's slot");

        Society::drainEvents(simPEx);
        auto restored = Society::makeSim(w,cfg);
        Society::deserialize(restored,Society::serialize(simPEx));
        auto returned = Society::importTraveler(restored,departed,0,0);
        check(restored.s.social.gold[returned]==35 && restored.s.social.gold[5]==35 &&
              restored.s.social.unpaidTasks.empty(),
              "a returning delegator must receive the reward once, including after reload");

        // 9bb. P2: Declining a proposal while PendingStart is set must re-ask and clear PendingStart (valid checkpoint).
        auto simPS = Society::makeSim(w,cfg);
        simPS.s.mode[6] = uint8_t(Society::Mode::Routine);
        simPS.s.flags[6] |= Society::PendingStart;
        Society::PairedSession psPS{};
        psPS.id = 0; psPS.action = Society::SocialAction::Chat; psPS.phase = Society::PairedPhase::WaitingResponse;
        psPS.initiator = 5; psPS.participants[0] = 5; psPS.participants[1] = 6; psPS.count = 2; psPS.point = 0;
        psPS.deadline = Society::SimTime(w.startTime()+600);
        simPS.s.social.pairs.push_back(psPS);
        simPS.s.social.pairOf[5] = 0;
        Society::SocialProposal propPS{};
        propPS.pairId = 0; propPS.fromNpc = 5; propPS.action = Society::SocialAction::Chat; propPS.point = 0;
        propPS.expiresAt = psPS.deadline;
        simPS.s.social.proposals[6] = propPS;
        simPS.s.want[6] = Society::CauseFreeEntry;
        simPS.s.asked.push_back(6);
        // Decline explicitly then settle decisions and verify checkpoint round-trips without throwing!
        Society::DecisionBatch psB;
        Society::advanceToMenu(simPS,psB,w.startTime());
        std::vector<Society::Choice> psCh;
        Society::teacher(simPS,psB,psCh);
        for(size_t r=0; r<psB.size(); ++r)
          if(psB.npc[r]==6)
            psCh[r] = {6,1,Society::Chooser::Teacher}; // force RespondDecline
        Society::act(simPS,psCh);
        runTo(simPS,w.startTime()+5);
        Society::drainEvents(simPS);
        const std::string psCk = Society::serialize(simPS);
        auto simPS2 = Society::makeSim(w,cfg);
        bool psOk = true;
        try { Society::deserialize(simPS2,psCk); } catch(...) { psOk = false; }
        check(psOk && (simPS.s.flags[6] & Society::PendingStart)==0,
              "declining proposal with PendingStart set must resume routine decision so checkpoint stays valid");

        // 9bc. P2: Starving NPC with 0 gold/food must accept HelpShareFood from a friendly acquaintance.
        auto simHF = Society::makeSim(w,cfg);
        Society::upsertRelation(simHF,6,5,100,+45,+30,0);
        simHF.s.social.gold[6] = 0; simHF.s.social.foodStock[6] = 0;
        simHF.s.needLevel[6*w.config.needs.id.size()+0] = 0.01; // starving!
        Society::PairedSession psHF{};
        psHF.id = 0; psHF.action = Society::SocialAction::HelpShareFood; psHF.phase = Society::PairedPhase::WaitingResponse;
        psHF.initiator = 5; psHF.participants[0] = 5; psHF.participants[1] = 6; psHF.count = 2; psHF.point = 0;
        psHF.foodAmount = 1; psHF.deadline = Society::SimTime(w.startTime()+600);
        simHF.s.social.pairs.push_back(psHF);
        simHF.s.social.pairOf[5] = 0;
        Society::SocialProposal propHF{};
        propHF.pairId = 0; propHF.fromNpc = 5; propHF.action = Society::SocialAction::HelpShareFood;
        propHF.point = 0; propHF.foodAmount = 1; propHF.expiresAt = psHF.deadline;
        simHF.s.social.proposals[6] = propHF;
        simHF.s.want[6] = Society::CauseFreeEntry;
        simHF.s.asked.push_back(6);
        Society::DecisionBatch hfB;
        Society::advanceToMenu(simHF,hfB,w.startTime());
        std::vector<Society::Choice> hfCh;
        Society::teacher(simHF,hfB,hfCh);
        bool acceptedFood = false;
        for(size_t r=0; r<hfB.size(); ++r)
          if(hfB.npc[r]==6 && hfB.menu[r*hfB.stride+hfCh[r].option].socialAction==Society::SocialAction::RespondAccept)
            acceptedFood = true;
        check(acceptedFood,"starving NPC must accept HelpShareFood proposal from friendly acquaintance");

        // 9bd. P2: 2-guard DutyGroup must cover all 24 hours with zero unstaffed shift gaps.
        bool allHoursCovered = true;
        for(int h=0; h<24; ++h) {
          const Society::Time t = Society::Time(h)*3600+60;
          if(!Society::isOnDutyShift(sim,3,t) && !Society::isOnDutyShift(sim,4,t))
            allHoursCovered = false;
          }
        check(allHoursCovered && sim.s.social.dutyGroups[0].shiftHours==12,
              "2-guard DutyGroup must adapt shiftHours to 12h so all 24 hours have an on-duty guard");

        // 9be. P2: Pending Gossip belief slot must be protected & remapped during approach compaction.
        auto simGsp = Society::makeSim(w,cfg);
        Society::BeliefSlot expB{}, chosenB{}, newB{};
        expB.subject = 10; expB.object = 0; expB.timeMin = 0;
        expB.kind = uint8_t(Society::BeliefKind::Helped); expB.source = uint8_t(Society::BeliefSource::Heard); expB.strength = 80;
        chosenB.subject = 11; chosenB.object = 0; chosenB.timeMin = uint32_t(w.startTime()/60);
        chosenB.kind = uint8_t(Society::BeliefKind::Helped); chosenB.source = uint8_t(Society::BeliefSource::Saw); chosenB.strength = 200;
        Society::addBelief(simGsp,5,expB);    // slot 0
        Society::addBelief(simGsp,5,chosenB); // slot 1
        // Put Diego (5) approaching Cardif (0) at WP_TAVERN (1) with Gossip payloadSlot = 1.
        Society::Option gOpt{};
        gOpt.type = Society::OptionType::Social; gOpt.socialAction = Society::SocialAction::Gossip;
        gOpt.targetNpc = 0; gOpt.point = 1; gOpt.payloadSlot = 1;
        Society::DecisionBatch gspB;
        gspB.stride = w.config.decisions.menu;
        gspB.npc.push_back(5); gspB.cause.push_back(Society::CauseFreeEntry); gspB.count.push_back(1);
        gspB.menu.resize(gspB.stride); gspB.mask.resize(gspB.stride,0);
        gspB.menu[0] = gOpt; gspB.mask[0] = 1;
        simGsp.s.batch = gspB;
        Society::Choice gCh{5,0,Society::Chooser::Teacher};
        Society::act(simGsp,{&gCh,1});
        // Expire slot 0 and add unrelated belief subject 12 while Diego is mid-approach!
        simGsp.s.now += 4*Society::DaySeconds;
        chosenB.timeMin = uint32_t(simGsp.s.now/60); // keep chosenB fresh
        simGsp.s.social.beliefBuckets[simGsp.s.social.beliefBucket[5]].slots[1].timeMin = chosenB.timeMin;
        newB = chosenB; newB.subject = 12;
        Society::addBelief(simGsp,5,newB);
        const auto* gAct = Society::chosenActivity(simGsp.s,5);
        check(gAct!=nullptr && gAct->finish==0 && Society::beliefsOf(simGsp,5)[0].subject==11,
              "pending Gossip payloadSlot must remap to chosen belief (subject 11) across compaction");

        // 9bf. P2: Theft witness within NearPointCm at an adjacent graph waypoint must still detect theft.
        std::string adjWitJson = SyntheticWorld;
        replAll(adjWitJson,"[-600.0, 0.0, 0.0]","[-300.0, 0.0, 0.0]");
        const auto wAdj = Society::parseWorld(adjWitJson,SyntheticConfig);
        auto simAdj = Society::makeSim(wAdj,cfg);
        // Diego (5) & sleeping Lester (6) at WP_SQUARE (0,0,0); Pablo (3) stationary at WP_GATE (-300,0,0) (300cm <= NearPointCm!).
        for(uint16_t st=0; st<wAdj.stateRow.size(); ++st)
          if(wAdj.stateRow[st]!=Society::NoState && wAdj.config.states.asleep[wAdj.stateRow[st]]) {
            simAdj.s.state[6] = st; break;
            }
        for(uint32_t u=0; u<8; ++u)
          if(u!=5 && u!=6 && u!=3 && (simAdj.s.place[u]==0 || simAdj.s.place[u]==2))
            Society::syncActor(simAdj,u,{1,false});
        Society::Option stAdj{};
        stAdj.type = Society::OptionType::Social; stAdj.socialAction = Society::SocialAction::Steal;
        stAdj.targetNpc = 6; stAdj.point = 0;
        Society::DecisionBatch adjB;
        adjB.stride = wAdj.config.decisions.menu;
        adjB.npc.push_back(5); adjB.cause.push_back(Society::CauseFreeEntry); adjB.count.push_back(1);
        adjB.menu.resize(adjB.stride); adjB.mask.resize(adjB.stride,0);
        adjB.menu[0] = stAdj; adjB.mask[0] = 1;
        simAdj.s.batch = adjB;
        Society::Choice adjC{5,0,Society::Chooser::Teacher};
        Society::act(simAdj,{&adjC,1});
        check(simAdj.s.social.stats.stealsCaught==1 && !Society::beliefsOf(simAdj,3).empty(),
              "awake witness within NearPointCm at adjacent waypoint must detect theft");

        // 9bg. P2: Recycled guest slot must not inherit previous guest's pairCooldowns.
        auto simCd = Society::makeSim(w,cfg);
        auto simCdSrc = Society::makeSim(w,cfg);
        auto tCd1 = Society::exportTraveler(simCdSrc,6,10000);
        const uint32_t gCd1 = Society::importTraveler(simCd,tCd1,0,0);
        // Put resident 10000 on pair cooldown with Diego (5), then recycle slot with resident 20000.
        simCd.s.social.pairCooldowns[(uint64_t(5)<<32) | 10000u] = Society::SimTime(w.startTime()+3600);
        Society::exportTraveler(simCd,gCd1,10000);
        auto tCd2 = Society::exportTraveler(simCdSrc,6,20000);
        const uint32_t gCd2 = Society::importTraveler(simCd,tCd2,0,0);
        simCd.s.needLevel[5*w.config.needs.id.size()+2] = 0.2;
        Society::DecisionBatch cdB;
        Society::advanceToMenu(simCd,cdB,w.startTime());
        bool sawNewGuest = false;
        for(size_t r=0; r<cdB.size(); ++r)
          if(cdB.npc[r]==5)
            for(size_t j=0; j<cdB.count[r]; ++j)
              if(cdB.mask[r*cdB.stride+j] && cdB.menu[r*cdB.stride+j].type==Society::OptionType::Social &&
                 cdB.menu[r*cdB.stride+j].targetNpc==gCd2)
                sawNewGuest = true;
        check(gCd2==gCd1 && sawNewGuest,
              "replacement guest reusing slot must not inherit previous guest's pair cooldowns");

        // 9bh. P2: Routine-less human decider must resume decisions after syncActor() even when needs are already critical.
        Society::World wNoRtSync = w;
        wNoRtSync.npcs.routineBegin[8] = wNoRtSync.npcs.routineBegin[7];
        wNoRtSync.npcs.startState[7] = 0;
        auto simNRS = Society::makeSim(wNoRtSync,cfg);
        simNRS.s.needLevel[7*wNoRtSync.config.needs.id.size()+0] = 0.05; // already critical hunger
        runTo(simNRS,wNoRtSync.startTime()+10);
        Society::syncActor(simNRS,7,{0,false});
        Society::DecisionBatch nrsB;
        Society::advanceToMenu(simNRS,nrsB,wNoRtSync.startTime()+3600);
        bool askedNrs = false;
        for(uint32_t id:nrsB.npc)
          if(id==7) askedNrs = true;
        check(askedNrs,"routine-less decider must resume decisions after syncActor() with critical needs");

        // 9bi. P2: Cross-world imported beliefs about source-local NPC slots must not incriminate unrelated destination NPCs.
        Society::World wAlienB = w;
        wAlienB.exportHash ^= 0x0F0F0F0F0F0F0F0FULL;
        auto simSrcB = Society::makeSim(w,cfg);
        auto simDstB = Society::makeSim(wAlienB,cfg);
        Society::BeliefSlot locMur{}, plyFame{};
        locMur.subject = 5; locMur.object = 0; locMur.timeMin = uint32_t(w.startTime()/60);
        locMur.kind = uint8_t(Society::BeliefKind::Murder); locMur.source = uint8_t(Society::BeliefSource::Saw); locMur.strength = 250;
        plyFame.subject = Society::PlayerId; plyFame.object = 0; plyFame.timeMin = uint32_t(w.startTime()/60);
        plyFame.kind = uint8_t(Society::BeliefKind::Fame); plyFame.source = uint8_t(Society::BeliefSource::Saw); plyFame.strength = 200;
        Society::addBelief(simSrcB,6,locMur);
        Society::addBelief(simSrcB,6,plyFame);
        auto tCrossB = Society::exportTraveler(simSrcB,6,9010);
        const uint32_t gCrossB = Society::importTraveler(simDstB,tCrossB,0,0);
        const auto impB = Society::beliefsOf(simDstB,gCrossB);
        check(impB.size()==1 && impB[0].subject==Society::PlayerId,
              "cross-world belief import must drop source-local NPC slot subjects while keeping PlayerId beliefs");
        locMur.subject = 4;
        Society::addBelief(simDstB,gCrossB,locMur);
        const auto back = Society::exportTraveler(simDstB,gCrossB,9010);
        Society::returnHome(simSrcB,6,back,0);
        for(const auto& belief:Society::beliefsOf(simSrcB,6))
          check(belief.subject!=4,"returnHome must not accuse an unrelated local resident");

        // 9bj. Precomputed World::SocialIndices, flat intrusive atPoint, and O(1) guestSlotByResId parity.
        {
          check(w.socialIdx.ready,"parseWorld must precompute World::SocialIndices");
          Society::World wFallback = w;
          wFallback.socialIdx = Society::World::SocialIndices{}; // force string-scan fallback path
          auto simFast = Society::makeSim(w,cfg);
          auto simSlow = Society::makeSim(wFallback,cfg);
          const Society::Time parityEnd = w.startTime()+12*3600;
          auto runAndCollect = [&](Society::Sim& s) {
            std::string j;
            Society::DecisionBatch b;
            std::vector<Society::Choice> ch;
            while(Society::advanceToMenu(s,b,parityEnd)!=0) {
              Society::teacher(s,b,ch);
              Society::act(s,ch);
              Society::Journal::append(j,Society::drainEvents(s));
              }
            Society::Journal::append(j,Society::drainEvents(s));
            return std::pair{std::move(j),Society::serialize(s)};
            };
          const auto [jFast,ckFast] = runAndCollect(simFast);
          const auto [jSlow,ckSlow] = runAndCollect(simSlow);
          check(jFast==jSlow,"precomputed World::SocialIndices journal must match string-scan fallback bit-for-bit");
          check(ckFast==ckSlow,"precomputed World::SocialIndices checkpoint must match string-scan fallback bit-for-bit");

          // Verify guestSlotByResId stays synchronized across import, export, dead syncActor, slot reuse, save/restore, and deserialize.
          auto simG    = Society::makeSim(w,cfg);
          auto simGSrc = Society::makeSim(w,cfg);
          std::vector<uint32_t> guestSlots;
          for(uint32_t k=0; k<16; ++k) {
            auto tg = Society::exportTraveler(simGSrc,6,11000u+k);
            guestSlots.push_back(Society::importTraveler(simG,tg,0,0));
            }
          check(simG.s.guestSlotByResId.size()==16u,"guestSlotByResId must index all 16 active guests");
          for(uint32_t k=0; k<16; ++k) {
            const auto it = simG.s.guestSlotByResId.find(11000u+k);
            check(it!=simG.s.guestSlotByResId.end() && it->second==guestSlots[k],"guestSlotByResId mismatch after import");
            }
          // Export 4 guests and kill 4 guests -> verify removal from guestSlotByResId and flat atPoint head/mid/tail unlink.
          for(uint32_t k=0; k<4; ++k)
            Society::exportTraveler(simG,guestSlots[k],11000u+k);
          for(uint32_t k=4; k<8; ++k)
            Society::syncActor(simG,guestSlots[k],{0,true});
          check(simG.s.guestSlotByResId.size()==8u,"guestSlotByResId must drop exported and dead guests");
          for(uint32_t k=0; k<8; ++k)
            check(!simG.s.guestSlotByResId.contains(11000u+k),"departed/dead guest must be absent from guestSlotByResId");
          // Re-import 4 replacement guests into recycled slots.
          for(uint32_t k=0; k<4; ++k) {
            auto tg = Society::exportTraveler(simGSrc,6,12000u+k);
            const uint32_t reused = Society::importTraveler(simG,tg,0,0);
            const auto it = simG.s.guestSlotByResId.find(12000u+k);
            check(it!=simG.s.guestSlotByResId.end() && it->second==reused,"guestSlotByResId must track recycled guest slot");
            }
          check(simG.s.guestSlotByResId.size()==12u,"guestSlotByResId must reflect 12 active guests after reuse");
          // Verify serialize/deserialize and in-memory save/restore preserve both guestSlotByResId and flat atPoint order.
          runTo(simG,w.startTime()+10);
          Society::drainEvents(simG);
          const std::string gCk = Society::serialize(simG);
          auto simGDes = Society::makeSim(w,cfg);
          Society::deserialize(simGDes,gCk);
          check(simGDes.s.guestSlotByResId==simG.s.guestSlotByResId,"deserialize must rebuild exact guestSlotByResId");
          check(simGDes.s.social.pointOccupants(0)==simG.s.social.pointOccupants(0),
                "deserialize must preserve flat intrusive atPoint order");
          auto simGRes = Society::makeSim(w,cfg);
          Society::restore(simGRes,Society::save(simG));
          check(simGRes.s.guestSlotByResId==simG.s.guestSlotByResId,"restore must preserve exact guestSlotByResId");
          check(simGRes.s.social.pointOccupants(0)==simG.s.social.pointOccupants(0),
                "restore must preserve flat intrusive atPoint order");
          Society::reset(simG,42);
          check(simG.s.guestSlotByResId.empty(),"reset must clear guestSlotByResId");
        }

        // 9bk. Crowded-bucket (>48) removal must preserve swap-tail order and select identical candidate IDs.
        {
          auto simCrowd    = Society::makeSim(w,cfg);
          auto simCrowdSrc = Society::makeSim(w,cfg);
          // Isolate bucket 0 to native 5 plus imported guests so all 48 candidate slots come solely from bucket 0.
          for(uint32_t u=0; u<w.npcs.size(); ++u)
            if(u!=5)
              Society::syncActor(simCrowd,u,{0,true});
          const uint32_t g0 = w.points.graph[0];
          std::vector<uint32_t> expected{5u};
          auto swapPopExpected = [&](uint32_t id) {
            const auto it = std::find(expected.begin(),expected.end(),id);
            check(it!=expected.end(),"expected bucket occupant missing");
            *it = expected.back();
            expected.pop_back();
            };
          // Import 48 non-decider guests (slots 8..55, fill the 48-candidate cap without Chat) and 4 decider guests (56..59).
          const auto tBase = Society::exportTraveler(simCrowdSrc,6,13000u);
          for(uint32_t k=0; k<52; ++k) {
            auto tg = tBase;
            tg.residentId = 13000u+k;
            if(k<48)
              tg.flags = uint8_t(tg.flags & ~Society::Guest::Decider);
            else
              tg.flags = uint8_t(tg.flags | Society::Guest::Decider);
            const uint32_t slot = Society::importTraveler(simCrowd,tg,0,0);
            expected.push_back(slot);
            }
          check(simCrowd.s.social.pointOccupants(g0)==expected,"crowded bucket initial order mismatch");

          // Remove early guests 8 and 9 from the >48 bucket: swap-tail moves 59 and 58 into indices 1 and 2,
          // bringing {58, 59} inside the 48-candidate cap while leaving {56, 57} outside (simple unlink would pick {56, 57}).
          Society::syncActor(simCrowd,expected[1],{4,false}); swapPopExpected(expected[1]);
          check(simCrowd.s.social.pointOccupants(g0)==expected,"swap-tail order mismatch after first mid removal");
          Society::syncActor(simCrowd,expected[2],{4,false}); swapPopExpected(expected[2]);
          check(simCrowd.s.social.pointOccupants(g0)==expected,"swap-tail order mismatch after second mid removal");

          Society::DecisionBatch cb;
          Society::advanceToMenu(simCrowd,cb,w.startTime()+10);
          std::vector<uint32_t> chatTargets;
          bool foundRow5 = false;
          for(size_t r=0; r<cb.npc.size(); ++r) {
            if(cb.npc[r]!=5) continue;
            foundRow5 = true;
            const size_t base = r*cb.stride;
            for(size_t j=0; j<cb.count[r]; ++j) {
              const auto& o = cb.menu[base+j];
              if(cb.mask[base+j]!=0 && o.type==Society::OptionType::Social &&
                 o.socialAction==Society::SocialAction::Chat)
                chatTargets.push_back(o.targetNpc);
              }
            }
          check(foundRow5,"crowded-bucket test must generate decision menu for resident 5");
          const std::vector<uint32_t> wantChat{58u,59u};
          check(chatTargets==wantChat,
                "crowded-bucket swap-tail removal must expose tail-swapped candidate IDs {58,59} instead of {56,57}");

          // Exercise remaining swap-tail branches on bucket 0: head, adjacent-to-tail, and tail removals.
          const uint32_t headId = expected.front();
          Society::syncActor(simCrowd,headId,{4,false}); swapPopExpected(headId);
          check(simCrowd.s.social.pointOccupants(g0)==expected,"swap-tail order mismatch after head removal");
          const uint32_t adjTailId = expected[expected.size()-2];
          Society::syncActor(simCrowd,adjTailId,{4,false}); swapPopExpected(adjTailId);
          check(simCrowd.s.social.pointOccupants(g0)==expected,"swap-tail order mismatch after adjacent-to-tail removal");
          const uint32_t tailId = expected.back();
          Society::syncActor(simCrowd,tailId,{4,false}); swapPopExpected(tailId);
          check(simCrowd.s.social.pointOccupants(g0)==expected,"swap-tail order mismatch after tail removal");

          // Exercise small-bucket edge cases on wp 3: 3-elem head -> 2-elem head -> sole-elem removal.
          const uint32_t g3 = w.points.graph[3];
          Society::syncActor(simCrowd,56,{3,false});
          Society::syncActor(simCrowd,57,{3,false});
          Society::syncActor(simCrowd,58,{3,false});
          check(simCrowd.s.social.pointOccupants(g3)==std::vector<uint32_t>({56u,57u,58u}),"3-elem bucket setup mismatch");
          Society::syncActor(simCrowd,56,{4,false});
          check(simCrowd.s.social.pointOccupants(g3)==std::vector<uint32_t>({58u,57u}),"3-elem head swap-tail mismatch");
          Society::syncActor(simCrowd,58,{4,false});
          check(simCrowd.s.social.pointOccupants(g3)==std::vector<uint32_t>({57u}),"2-elem head swap-tail mismatch");
          Society::syncActor(simCrowd,57,{4,false});
          check(simCrowd.s.social.pointOccupants(g3).empty() && simCrowd.s.social.pointCount(g3)==0u,
                "sole-elem removal must leave empty bucket");
        }
      }
    }

    // Two residents race for the same portion. A later arrival can take the alternative route.
    {
      std::string source = SyntheticConfig;
      source.insert(source.find(R"("enabled": true)"),R"("strict_economy": true, "forage_capacity": 1, "forage_regen_hours": 1, )");
      source.insert(source.find(R"({"state": "ZS_STAND_EATING")"),
                    R"({"state":"ZS_FORAGE","kind":"free","asleep":false,"fill_hours":{"food":2}},)");
      source.insert(source.find(R"({"kind": "bed")"),
                    R"({"kind":"forage","schemes":[],"freepoints":[],"at":"outdoors","state":"ZS_FORAGE",)"
                    R"("fill_hours":{"food":2},"capacity":2,"minutes":10},)");
      auto wild = Society::parseWorld(SyntheticWorld,source);
      wild.exportHash = w.exportHash;
      auto gather = Society::makeSim(wild,cfg);
      gather.flows.resize(wild.npcs.size());
      const auto start = wild.startTime();
      bool fallback = false;
      const auto visit = [&](Society::Sim& town, Society::Time until) {
        Society::DecisionBatch menu;
        while(Society::advanceToMenu(town,menu,until)>0) {
          std::vector<Society::Choice> pick;
          for(size_t row=0; row<menu.size(); ++row) {
            const auto npc = menu.npc[row];
            pick.push_back({npc,0,Society::Chooser::External});
            if(npc!=5 && npc!=6)
              continue;
            for(uint16_t j=1; j<menu.count[row]; ++j) {
              const auto at = row*menu.stride+j;
              const auto& opt = menu.menu[at];
              if(!menu.mask[at] || opt.type!=Society::OptionType::Point || opt.state!=wild.forageState)
                continue;
              if(opt.point==0 && (town.s.now==start || town.s.now==start+3600))
                pick.back().option = j;
              if(npc==6 && opt.point!=0 && town.s.now==start && town.flows[6].forageEmpty && !fallback) {
                pick.back().option = j;
                fallback = true;
                }
              }
            }
          Society::act(town,pick);
          }
        };
      visit(gather,start+1);
      check(gather.flows[5].forageTaken==1 && gather.flows[6].forageEmpty==1 &&
            gather.flows[6].forageSkipped>0 && fallback,"depletion must redirect the second gatherer");
      Society::drainEvents(gather);
      auto saved = Society::serialize(gather);
      visit(gather,start+300);
      const auto food = wild.socialIdx.needFood;
      Society::detail::adjustNeedLevel(gather,5,food,-0.75);
      const auto before = Society::needLevel(gather,5,food);
      gather.s.social.foodCargo[5] = gather.s.social.goodsStock[5] = 1;
      const auto packet = Society::exportTraveler(gather,5,5);
      Society::Traveler arrived;
      Society::deserializeTravelerSocial(arrived,Society::serializeTravelerSocial(packet));
      check(packet.needLevel[food]==before+0.375 && arrived.foodCargo==1,"travel must preserve partial meals and cargo");
      check(gather.flows[5].foragePartialSec==300 && gather.flows[5].forageEaten==0 &&
            gather.s.social.forageReady[0]==start+3600,"interruption credits only work done without refunding the source");
      auto resumed = Society::makeSim(wild,cfg);
      resumed.flows.resize(wild.npcs.size());
      Society::deserialize(resumed,saved);
      check(resumed.s.social.forageReady[0]==start+3600,"checkpoint must preserve depleted gathering points");
      visit(resumed,start+3600);
      check(resumed.flows[5].forageEaten==1 && resumed.flows[6].forageEaten==1,
            "the second resident must finish at an alternative source");
      Society::detail::askSocial(resumed,6,Society::CauseFreeEntry);
      visit(resumed,start+3600);
      check(resumed.s.social.forageReady[0]==start+7200,"one portion must regenerate after an hour");
    }

    const auto& st = sim.s.social.stats;
    std::printf("3-day synthetic social stats: paired_chats=%llu joins=%llu acc=%llu dec=%llu gossips=%llu "
                "trades(meal=%llu food=%llu goods=%llu) tasks(done=%llu fail=%llu) handoffs=%llu shifts_paid=%llu\n",
                (unsigned long long)st.pairedChats,(unsigned long long)st.groupJoins,
                (unsigned long long)st.proposalsAccepted,(unsigned long long)st.proposalsDeclined,
                (unsigned long long)st.gossipsPassed,(unsigned long long)st.tradesMeal,
                (unsigned long long)st.tradesFood,(unsigned long long)st.tradesGoods,
                (unsigned long long)st.tasksCompleted,(unsigned long long)st.tasksFailed,
                (unsigned long long)st.shiftHandoffs,(unsigned long long)st.shiftsPaid);

    check(st.pairedChats>0,"paired Chat protocol must produce completed paired chats");
    check(st.proposalsAccepted>0,"Respond [Accept, Decline] must accept proposals");
    check(st.gossipsPassed>0,"gossip must propagate beliefs between NPCs");
    check(st.tradesMeal+st.tradesFood+st.tradesGoods>0,"economy must execute real trades");
    check(st.tasksCompleted>0,"Patch-created task must be executed by SocPolicy/teacher");
    check(st.shiftsPaid+st.shiftHandoffs>0,"DutyGroup guards must receive shift pay / handoffs");

    // 8. Verify Journal v8 header emitted when social.enabled == true.
    const std::string jh = Society::Journal::header(w,42,"teacher");
    uint32_t jver = 0;
    for(size_t i=0; i<4; ++i)
      jver |= uint32_t(uint8_t(jh[8+i]))<<(8*i);
    check(jver==Society::Journal::SocialVersion,"social config must write Journal v8 header");

    if(failures>0) {
      std::printf("FAILED: %d checks failed\n",failures);
      return EXIT_FAILURE;
      }
    std::printf("PASS: gothic-society-social-contract (all checks passed)\n");
    return EXIT_SUCCESS;
    }
  catch(const std::exception& e) {
    std::fprintf(stderr,"EXCEPTION: %s\n",e.what());
    return EXIT_FAILURE;
    }
  }
