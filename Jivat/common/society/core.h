#pragma once

// The rules' internals shared by sim.cpp (the routine and the needs) and decide.cpp (the menu, the masks, the
// activities chosen and the policies). Not part of the interface: society.h is.

#include "society.h"

namespace Society {
namespace detail {

int productKcal(const Sim&,int index);
void planCounter(Sim&,int term,int daysLeft,bool rotate=false);
void creditCounter(Sim&,Time until);
void sampleCounter(Sim&);
void expireFood(Sim&);
FoodUnit takeFood(Sim&,FoodStore,uint32_t);
void addFood(Sim&,FoodStore,uint32_t,FoodUnit,int count=1);
void addPayRation(Sim&,uint32_t worker,FoodUnit);
void moveFood(Sim&,FoodStore,uint32_t,FoodStore,uint32_t,int count=1,int yield=1);
void checkTravelerFood(const Sim&,const Traveler&);

inline uint32_t residentIdOf(const Sim& sim, uint32_t npc) noexcept {
  if(npc<sim.world->npcs.size())
    return sim.config.residentOffset+npc;
  return sim.s.guests[npc-sim.world->npcs.size()].residentId;
  }

inline uint64_t fnv1a64(std::string_view bytes, uint64_t h = 14695981039346656037ull) {
  for(char c:bytes) {
    h ^= uint8_t(c);
    h *= 1099511628211ull;
    }
  return h;
  }

inline bool later(const Pending& x, const Pending& y) {
  return x.time!=y.time ? x.time>y.time : x.seq>y.seq;
  }

// world.cpp
double computeWorldHeuristicScale(const World& w) noexcept;

// sim.cpp
SimTime  toSimTime(Time t);
Seq      push(State& s, Time t, uint32_t npc, Pending::Kind kind);
void     pushBody(State& s, Time t, uint32_t npc, Pending::Kind kind);
void     pushNeed(State& s, Time t, uint32_t npc);
void     pushActivity(State& s, Time t, uint32_t npc);
void     pushRecheck(State& s, Time t, uint32_t npc);

inline void cancelHandle(State& s, uint32_t& handle) {
  if(handle!=0) {
    s.queue.erase(handle-1u);
    handle = 0;
    ++s.processed;
    }
  }
inline void cancelBody(State& s, uint32_t npc)     { cancelHandle(s,s.bodyHandle[npc]); }
inline void cancelNeed(State& s, uint32_t npc)     { cancelHandle(s,s.needHandle[npc]); }
inline void cancelActivity(State& s, uint32_t npc) { cancelHandle(s,s.actHandle[npc]); }
inline void cancelRecheck(State& s, uint32_t npc)  { cancelHandle(s,s.recheckHandle[npc]); }
// An event of the journal; one that can change what a person does ends its needs' segment (thresholds first).
void     emit(Sim& sim, EventKind kind, uint32_t npc, uint8_t reason, uint32_t a, uint32_t b, Time c = 0);
void     setState(Sim& sim, uint32_t npc, uint16_t state, ActivityReason reason, uint32_t at);
// A standing NPC goes where it should be: its chosen activity's place, or its routine entry's point.
void     follow(Sim& sim, uint32_t npc);
bool     near(const World& w, uint32_t a, uint32_t b);
uint32_t entryPoint(const Sim& sim, uint32_t npc, uint16_t e);
uint16_t entryState(const Sim& sim, uint32_t npc, uint16_t e);
inline bool deciding(const Sim& sim) { return !sim.s.mode.empty(); }
inline bool moving(const State& s, uint32_t npc) { return (s.flags[npc] & Moving)!=0; }
inline uint32_t targetOf(OptionType type, uint32_t object, uint32_t point) {
  return type==OptionType::Object ? object : point|TargetPoint;
  }

// reach.cpp: what the decisions section gives a world at load.
void   applyReach(World& w, const std::unordered_map<std::string,std::string>& placeOf);
bool   fills(const World& w, uint16_t state, size_t need);        // the state raises the need
bool   guildMay(const World& w, uint32_t npc, uint16_t kind);     // the kind's guilds let the NPC use it
bool   guildMay(const Sim& sim, uint32_t npc, uint16_t kind);
Access access(const World& w, uint32_t npc, uint32_t ownerNpc, int32_t ownerGuild);
Access accessForGuild(uint32_t npc, uint32_t guild, uint32_t ownerNpc, int32_t ownerGuild);
// Who an option's place is to the NPC by its kind's rule: outdoors and places are public, own rooms only own or
// the guild's; Access::Other is closed.
Access targetAccess(const World& w, uint32_t npc, uint32_t target, uint16_t kind);
Access targetAccess(const Sim& sim, uint32_t npc, uint32_t target, uint16_t kind);

// decide.cpp
void   sizeDecisions(Sim& sim);
void   resetDecisions(Sim& sim);
void   clearDecisionsForSync(Sim& sim, uint32_t npc);
void   rebuildPlaces(Sim& sim);
void   changedPlace(Sim& sim, uint32_t target);
void   waitAt(Sim& sim, uint32_t npc, uint32_t target, uint16_t kind);
void   stopWaiting(Sim& sim, uint32_t npc);
// At the start: a decider in a free entry (or with a critical need in an anchor one) is asked.
void   startDecisions(Sim& sim, uint32_t npc);
// The state's end of a decider has passed: the routine's next entry begins under the rules of decisions.
void   beginEntry(Sim& sim, uint32_t npc);
// A decider's needs began a segment: in a free entry a need forecast to be critical in the next anchor entry asks.
void   onSegment(Sim& sim, uint32_t npc);
// A need of a decider fell to `zone` (1 low, 2 critical).
void   onDown(Sim& sim, uint32_t npc, uint8_t zone);
// A decider's recheck (decisions.recheck after its last decision, or after a need came into want): a need in want
// that what it does does not fill asks (CauseRecheck); the masks hold (critical in an anchor entry, none on a post).
void   onRecheck(Sim& sim, uint32_t npc);
// The place the NPC's routine uses, now (after its state, walk or standing changes): standing at its entry's point in
// Routine mode doing a kind's state (or the one its into-bed passes to), it holds the nearest place of that kind with
// room among World::spots — a mobsi of the point, a freepoint within FreePointCm; otherwise it lets the one it held go.
// When every such place is full, a chosen activity at the nearest one gives way (Evicted); with none, it waits and
// takes the first such place another routine's user lets go. Only with decisions.
void   routinePlace(Sim& sim, uint32_t npc);
// A decider stands at its chosen activity's place: the activity begins.
void   arrivedChosen(Sim& sim, uint32_t npc);
void   onActivity(Sim& sim, uint32_t npc);
// The rows of the NPCs asked at this second; the ones whose only allowed option is the routine are answered here.
size_t buildBatchInPlace(Sim& sim);
size_t buildBatch(Sim& sim, DecisionBatch& out);
void   applyChoices(Sim& sim, std::span<const Choice> choices);
void   askSocial(Sim& sim, uint32_t npc, uint8_t cause);
void   releaseForSocial(Sim& sim, uint32_t npc);
void   scheduleSocialActivity(Sim& sim, uint32_t npc);
void   adjustNeedLevel(Sim& sim, uint32_t npc, size_t need, double delta);
size_t findNeedIndex(const World& w, std::string_view id);
int    traitScale(const World& w, uint32_t npc, std::string_view scaleName);

inline size_t cachedNeedIndex(const World& w, uint16_t cached, std::string_view fallback) {
  if(w.socialIdx.ready)
    return cached==World::SocialIndices::Missing ? w.config.needs.id.size() : size_t(cached);
  return findNeedIndex(w,fallback);
  }

inline int cachedTraitScale(const World& w, uint32_t npc, uint16_t cached, std::string_view fallback) {
  if(w.socialIdx.ready) {
    if(cached==World::SocialIndices::Missing || npc>=w.npcs.size() || w.config.scales.empty())
      return w.config.middle;
    return int(w.npcScale[size_t(npc)*w.config.scales.size()+cached]);
    }
  return traitScale(w,npc,fallback);
  }

inline uint16_t cachedSocialState(const World& w, uint16_t cached, std::string_view fallbackName, uint16_t fallback) {
  if(w.socialIdx.ready)
    return cached!=NoState ? cached : fallback;
  for(size_t i=0; i<w.stateNames.size(); ++i)
    if(w.stateNames[i]==fallbackName)
      return uint16_t(i);
  return fallback;
  }

inline void rebuildGuestSlotIndex(State& s, size_t nativeCount) {
  s.guestSlotByResId.clear();
  if(s.guests.empty())
    return;
  const uint32_t base = uint32_t(nativeCount);
  for(size_t i=0; i<s.guests.size(); ++i) {
    const auto& g = s.guests[i];
    if((g.flags & Guest::Active)!=0 && g.residentId!=NoNpc && g.residentId!=PlayerId)
      s.guestSlotByResId.emplace(g.residentId,base+uint32_t(i));
    }
  }

// social.cpp (S6-a: zero-cost no-op unless world.config.social.enabled == true)
inline bool matchesAny(std::string_view text, const std::vector<std::string>& patterns) {
  for(const auto& pattern:patterns)
    if(text.find(pattern)!=std::string_view::npos) return true;
  return false;
  }
SocialRole inferSocialRole(const World& w, uint32_t npc);
void   initSocial(Sim& sim);
void   resetSocial(Sim& sim, uint64_t seed);
void   sizeSocialGuest(Sim& sim, uint32_t slot);
void   rebuildSocialIndex(Sim& sim);
void   rememberFieldTarget(Sim& sim, uint32_t npc);
void   socialOnPlaceChange(Sim& sim, uint32_t npc, uint32_t oldPoint, uint32_t newPoint);
void   socialClearForSync(Sim& sim, uint32_t npc, bool dead);
void   onSocialEvent(Sim& sim, uint32_t npc);
struct RowNeedMemo {
  Time   forecastRun = -1;
  bool   valid       = false;
  bool   hasUnder    = false;
  double now[8]{};
  double decay[8]{};
  double under[8]{};
  };

bool   buildSocialProposalRow(Sim& sim, uint32_t npc, DecisionBatch& b);
void   appendSocialOptions(Sim& sim, uint32_t npc, DecisionBatch& b, size_t rowAt, size_t& count,
                           uint32_t origin, Time ahead, bool anchored, const RowNeedMemo* memo = nullptr);
bool   applySocialChoice(Sim& sim, uint32_t npc, const Option& o, uint8_t cause);
bool   arrivedSocial(Sim& sim, uint32_t npc);
void   cancelSocialActivity(Sim& sim, uint32_t npc);
struct HouseholdPlan {
  bool enabled = false;
  double foodDays = 0, cashDays = 0, expected = 0, work = 0;
  int32_t due = 0;
  const BeliefSlot *demand = nullptr, *vacancy = nullptr;
  double adjust(const Option& o, bool workOption=false) const;
  };
HouseholdPlan householdPlan(const Sim& sim, uint32_t npc);
bool canCook(const Sim&, uint32_t npc, uint32_t point, Time travel);
void beginCooking(Sim&, uint32_t npc, Time travel);
void finishCooking(Sim&, uint32_t npc, bool completed);
int32_t bestSupplyBid(const Sim& sim, uint32_t npc, bool tools);
bool   canPackForShift(Sim& sim, uint32_t npc, const Option& o);
double scoreSocialOption(const Sim& sim, uint32_t npc, const Option& o, const double* levels, size_t nNeeds,
                         const double* decay = nullptr);
inline bool consumesMealStock(std::string_view id) {
  return id=="eat_ration" || id=="eat_home" || id=="eat_campfire";
  }
bool   consumesMeal(const World& w, uint16_t kind);
bool   socialAllowsObjectOption(const Sim& sim, uint32_t npc, const Option& o);
void   socialOnNeedFilled(Sim& sim, uint32_t npc, uint16_t state, Time durationSec);
void   socialExportTraveler(Sim& sim, uint32_t npc, Traveler& t);
void   socialImportTraveler(Sim& sim, uint32_t slot, const Traveler& t);
void   socialReturnHome(Sim& sim, uint32_t nativeSlot, const Traveler& t);

}
}
