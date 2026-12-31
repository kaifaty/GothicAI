// Decisions of the society stand's core (docs/society-sim.md, «Решения»): when a decider is asked, the menu of
// options and their masks, what a choice does (the walk, the activity, its end, the reservations), the teacher and
// the random policy. The routine and the needs are sim.cpp's.
#include "core.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace Society {

// --- Nearby: the places of options around a waynet point ------------------------------------------------------

Nearby::Nearby(const World& w) : world(&w) {
  if(w.config.decisions.loaded && w.clockRate>0) {
    lists.resize(w.points.size());
    done.assign(w.points.size(),0);
    dist.assign(w.points.size(),0);
    stamp.assign(w.points.size(),0);
    // The farthest a decider walks in the travel limit or the teacher's window, the longer (travelSeconds rounds to the
    // second), and a metre more: a place beyond it is farther than both (Option::back).
    const auto& d = w.config.decisions;
    const double cm = double(std::max(d.travelLimit,d.horizon)+1)*w.deciderWalk/w.clockRate;
    reach = int64_t(std::ceil(cm))+100;
    }
  }

namespace {

Nearby::Index finalizeNearbyIndex(const World& w, std::vector<Nearby::Item>&& sortedItems) {
  Nearby::Index idx;
  idx.items = std::move(sortedItems);
  const size_t numKinds = w.config.objectKinds.size();
  idx.kindBegin.assign(numKinds+1,0u);
  for(const auto& it:idx.items)
    ++idx.kindBegin[size_t(it.kind)+1];
  for(size_t k=1; k<=numKinds; ++k)
    idx.kindBegin[k] += idx.kindBegin[k-1];
  idx.presentKindsMask = 0;
  const size_t maskLim = std::min<size_t>(numKinds,64);
  for(size_t k=0; k<maskLim; ++k)
    if(idx.kindBegin[k]<idx.kindBegin[k+1])
      idx.presentKindsMask |= uint64_t(1u)<<k;
  idx.kindItems.resize(idx.items.size());
  thread_local std::vector<uint32_t> writePos;
  writePos.assign(idx.kindBegin.begin(),idx.kindBegin.begin()+ptrdiff_t(numKinds));
  for(uint32_t rank=0; rank<idx.items.size(); ++rank) {
    const auto& it = idx.items[rank];
    idx.kindItems[writePos[it.kind]++] = {it.cm,it.target,rank};
    }

  thread_local std::vector<uint32_t> ptStamp;
  thread_local uint32_t ptRound = 0;
  thread_local std::vector<Nearby::PointSlot> uniq;
  if(ptStamp.size()!=w.points.size()) {
    ptStamp.assign(w.points.size(),0u);
    ptRound = 0;
    }
  if(++ptRound==0) {
    std::fill(ptStamp.begin(),ptStamp.end(),0u);
    ptRound = 1;
    }
  uniq.clear();
  for(const auto& it:idx.items) {
    const uint32_t id = targetId(it.target);
    const uint32_t pt = targetIsPoint(it.target) ? id : w.objects.waypoint[id];
    if(ptStamp[pt]!=ptRound) {
      ptStamp[pt] = ptRound;
      uniq.push_back({pt,it.cm});
      }
    }
  if(!uniq.empty()) {
    size_t cap = 16;
    while(cap<uniq.size()*2)
      cap <<= 1;
    idx.pointSlots.assign(cap,Nearby::PointSlot{NoPoint,-1});
    idx.pointMask = uint32_t(cap-1);
    for(const auto& u:uniq) {
      uint32_t s = uint32_t((uint64_t(u.point)*0x9e3779b97f4a7c15ull)>>32) & idx.pointMask;
      while(idx.pointSlots[s].point!=NoPoint)
        s = (s+1) & idx.pointMask;
      idx.pointSlots[s] = u;
      }
    }
  return idx;
  }

}

const Nearby::Index& Nearby::indexAt(uint32_t g) {
  if(done[g])
    return lists[g];
  done[g] = 1;
  ++builtCount;
  const auto& w = *world;
  if(++round==0) {
    std::fill(stamp.begin(),stamp.end(),0u);
    round = 1;
    }
  // Dijkstra from g bounded by the reach: the exact shortest lengths of every waynet point within it.
  const auto later = [](const std::pair<int64_t,uint32_t>& x, const std::pair<int64_t,uint32_t>& y) { return x>y; };
  heap.clear();
  visited.clear();
  dist[g]  = 0;
  stamp[g] = round;
  heap.emplace_back(0,g);
  while(!heap.empty()) {
    std::pop_heap(heap.begin(),heap.end(),later);
    const auto [d,u] = heap.back();
    heap.pop_back();
    if(d!=dist[u])
      continue;
    visited.push_back(u);
    for(uint32_t k=w.edgeBegin[u]; k<w.edgeBegin[u+1]; ++k) {
      const uint32_t v  = w.edgeTo[k];
      const int64_t  nd = d+w.edgeCm[k];
      if(nd>reach)
        continue;
      if(stamp[v]!=round || nd<dist[v]) {
        stamp[v] = round;
        dist[v]  = nd;
        heap.emplace_back(nd,v);
        std::push_heap(heap.begin(),heap.end(),later);
        }
      }
    }
  std::vector<Item> built;
  for(auto u:visited)
    for(uint32_t k=w.targetBegin[u]; k<w.targetBegin[u+1]; ++k) {
      const uint32_t t = w.targets[k];
      // A freepoint is its near_waypoint and the straight segment to it, as Paths::length sums it.
      const int64_t cm = dist[u]+(targetIsPoint(t) ? w.points.graphCm[targetId(t)] : 0);
      if(cm<=reach)
        built.push_back({int32_t(cm),t,w.targetKind[k]});
      }
  std::sort(built.begin(),built.end(),[](const Item& a, const Item& b) {
    return a.cm!=b.cm ? a.cm<b.cm : a.target!=b.target ? a.target<b.target : a.kind<b.kind;
    });
  lists[g] = finalizeNearbyIndex(w,std::move(built));
  return lists[g];
  }

const Nearby::Index& SharedCaches::nearbyIndexAt(uint32_t g) {
  if(nearbyDone[g].load(std::memory_order_acquire)!=0)
    return nearbyLists[g];
  struct Scratch {
    std::vector<int64_t>  dist;
    std::vector<uint32_t> stamp, visited;
    std::vector<std::pair<int64_t,uint32_t>> heap;
    uint32_t round = 0;
    };
  thread_local Scratch sc;
  const auto& w = *world;
  const size_t n = w.points.size();
  if(sc.stamp.size()!=n) {
    sc.dist.assign(n,0);
    sc.stamp.assign(n,0);
    sc.round = 0;
    }
  if(++sc.round==0) {
    std::fill(sc.stamp.begin(),sc.stamp.end(),0u);
    sc.round = 1;
    }
  const auto later = [](const std::pair<int64_t,uint32_t>& x, const std::pair<int64_t,uint32_t>& y) { return x>y; };
  sc.heap.clear();
  sc.visited.clear();
  sc.dist[g]  = 0;
  sc.stamp[g] = sc.round;
  sc.heap.emplace_back(0,g);
  while(!sc.heap.empty()) {
    std::pop_heap(sc.heap.begin(),sc.heap.end(),later);
    const auto [d,u] = sc.heap.back();
    sc.heap.pop_back();
    if(d!=sc.dist[u])
      continue;
    sc.visited.push_back(u);
    for(uint32_t k=w.edgeBegin[u]; k<w.edgeBegin[u+1]; ++k) {
      const uint32_t v  = w.edgeTo[k];
      const int64_t  nd = d+w.edgeCm[k];
      if(nd>reach)
        continue;
      if(sc.stamp[v]!=sc.round || nd<sc.dist[v]) {
        sc.stamp[v] = sc.round;
        sc.dist[v]  = nd;
        sc.heap.emplace_back(nd,v);
        std::push_heap(sc.heap.begin(),sc.heap.end(),later);
        }
      }
    }
  std::vector<Nearby::Item> built;
  for(auto u:sc.visited)
    for(uint32_t k=w.targetBegin[u]; k<w.targetBegin[u+1]; ++k) {
      const uint32_t t = w.targets[k];
      const int64_t cm = sc.dist[u]+(targetIsPoint(t) ? w.points.graphCm[targetId(t)] : 0);
      if(cm<=reach)
        built.push_back({int32_t(cm),t,w.targetKind[k]});
      }
  std::sort(built.begin(),built.end(),[](const Nearby::Item& a, const Nearby::Item& b) {
    return a.cm!=b.cm ? a.cm<b.cm : a.target!=b.target ? a.target<b.target : a.kind<b.kind;
    });
  Nearby::Index indexed = finalizeNearbyIndex(w,std::move(built));
  std::lock_guard lock(nearbyMu);
  if(nearbyDone[g].load(std::memory_order_relaxed)==0) {
    nearbyLists[g] = std::move(indexed);
    nearbyDone[g].store(1,std::memory_order_release);
    }
  return nearbyLists[g];
  }

namespace detail {
namespace {

constexpr Time Never = std::numeric_limits<Time>::max();

enum class Hold : uint8_t { Free = 0, Anchor = 1, Post = 2 };

const Config::Decisions& dec(const Sim& sim) {
  return sim.world->config.decisions;
  }

Mode modeOf(const State& s, uint32_t npc) {
  return Mode(s.mode[npc]);
  }

// What the routine's entry in force allows: a guard's post holds (unless posts release for needs), an anchor entry
// gives way to a critical need only, a free one to any decision.
Hold hold(const Sim& sim, uint32_t npc) {
  if(isGuest(sim,npc))
    return Hold::Free;
  const auto& w = *sim.world;
  if(socialEnabled(sim)) {
    // DutyGroup members: Anchor while on their staggered shift, Free off shift (living NPCs!).
    if(w.offDutyState==NoState && npc<sim.s.social.dutyGroupOf.size() && sim.s.social.dutyGroupOf[npc]!=NoDutyGroup)
      return isOnDutyShift(sim,npc,sim.s.now) ? Hold::Anchor : Hold::Free;
    const auto state = entryState(sim,npc,sim.s.entry[npc]);
    if(state==NoState)
      return Hold::Free;
    const auto row = w.stateRow[state];
    return row!=NoState && w.config.states.kind[row]==uint8_t(StateKind::Anchor) ? Hold::Anchor : Hold::Free;
    }
  const auto state = entryState(sim,npc,sim.s.entry[npc]);
  if(state==NoState)
    return Hold::Free;
  if(w.statePost[state] && !dec(sim).postsRelease)
    return Hold::Post;
  const auto row = w.stateRow[state];
  return row!=NoState && w.config.states.kind[row]==uint8_t(StateKind::Anchor) ? Hold::Anchor : Hold::Free;
  }

bool critical(const Sim& sim, uint32_t npc) {
  const size_t n = needCount(*sim.world);
  for(size_t k=0; k<n; ++k)
    if(getNeedZone(sim.s,n,npc,k)==2)
      return true;
  return false;
  }

// A need of the decider is in want: low or critical.
bool wanting(const Sim& sim, uint32_t npc) {
  const size_t n = needCount(*sim.world);
  for(size_t k=0; k<n; ++k)
    if(getNeedZone(sim.s,n,npc,k)>0)
      return true;
  return false;
  }

// A need in want that what the NPC does — its state, or the one it passes to (into bed) — does not fill, as its
// decisions see it: low or critical in a free entry and in a chosen activity, critical in an anchor entry, none on a
// guard's post.
bool unfilled(const Sim& sim, uint32_t npc) {
  const auto& w = *sim.world;
  const auto h = hold(sim,npc);
  if(h==Hold::Post)
    return false;
  const uint8_t  least = h==Hold::Anchor ? 2 : 1;
  const uint16_t state = sim.s.state[npc];
  const uint16_t next  = state==NoState ? NoState : w.followState[state];
  const size_t n = needCount(w);
  for(size_t k=0; k<n; ++k)
    if(getNeedZone(sim.s,n,npc,k)>=least && !fills(w,state,k) && !(next!=NoState && fills(w,next,k)))
      return true;
  return false;
  }

void armRecheck(Sim& sim, uint32_t npc) {
  auto& s = sim.s;
  pushRecheck(s,s.now+dec(sim).recheck,npc);
  }

// A decision was taken: while a need is in want, the recheck comes decisions.recheck later; none without one.
void decided(Sim& sim, uint32_t npc) {
  if(wanting(sim,npc))
    armRecheck(sim,npc); else
    cancelRecheck(sim.s,npc);
  }

// The state fills a need that is critical now.
bool fillsCritical(const Sim& sim, uint32_t npc, uint16_t state) {
  const auto& w = *sim.world;
  const auto row = state==NoState ? NoState : w.stateRow[state];
  if(row==NoState)
    return false;
  const size_t n = needCount(w);
  for(size_t k=0; k<n; ++k)
    if(getNeedZone(sim.s,n,npc,k)==2 && w.config.states.fill[size_t(row)*n+k]>0)
      return true;
  return false;
  }

// The routine holds the NPC in this entry: an anchor entry or a guard's post.
bool anchorEntry(const Sim& sim, uint32_t npc, uint16_t e) {
  const auto& w = *sim.world;
  const auto state = entryState(sim,npc,e);
  if(state==NoState)
    return false;
  if(w.statePost[state])
    return true;
  const auto row = w.stateRow[state];
  return row!=NoState && w.config.states.kind[row]==uint8_t(StateKind::Anchor);
  }

// The next run of anchor entries after the free entry in force, within a day: where each of its entries begins and
// its state, and where the run ends.
struct AnchorRun {
  Time begin = -1, end = -1;
  std::array<std::pair<Time,uint16_t>,8> piece = {};
  size_t pieces = 0;
  };

bool nextAnchorRun(const Sim& sim, uint32_t npc, AnchorRun& run) {
  const auto& w = *sim.world;
  const Time now = sim.s.now;
  Time next = 0;
  auto e = entryAt(w,npc,now,&next);
  if(w.offDutyState!=NoState && socialEnabled(sim) && npc<sim.s.social.dutyGroupOf.size() &&
     sim.s.social.dutyGroupOf[npc]!=NoDutyGroup && !isOnDutyShift(sim,npc,now) && e!=NoEntry) {
    const auto& ss = sim.s.social;
    const auto& group = ss.dutyGroups[ss.dutyGroupOf[npc]];
    const Time shift = Time(group.shiftHours)*3600;
    const Time start = 6*3600+ss.dutyPhase[npc]*shift;
    run.begin = now+((start-now)%DaySeconds+DaySeconds)%DaySeconds;
    run.end = run.begin+shift;
    run.piece[run.pieces++] = {run.begin,w.routines.state[w.entryIndex(npc,entryAt(w,npc,run.begin))]};
    return true;
    }
  if(e==NoEntry || anchorEntry(sim,npc,e))
    return false;
  while(next!=Never && (run.pieces>0 || next-now<=DaySeconds)) {
    const Time t = next;
    e = entryAt(w,npc,t,&next);
    if(!anchorEntry(sim,npc,e)) {
      if(run.pieces>0) {
        run.end = t;
        return true;
        }
      continue;
      }
    if(run.pieces==run.piece.size()) {
      run.end = t;
      return true;
      }
    if(run.pieces==0)
      run.begin = t;
    run.piece[run.pieces++] = {t,entryState(sim,npc,e)};
    }
  return false;
  }

// The lowest level need k reaches by the end of that run: its free entry's state until the run, then each anchor
// entry's state as it is done at its point (into bed is asleep).
double forecastLowWith(const Sim& sim, uint32_t npc, size_t k, double levelNow, double decay, const AnchorRun& run) {
  const auto& w = *sim.world;
  const auto& s = sim.s;
  double level = needLevelAt(levelNow,needRate(w,k,decay,entryState(sim,npc,s.entry[npc]),false),s.now,run.begin);
  double low = level;
  for(size_t j=0; j<run.pieces; ++j) {
    auto state = run.piece[j].second;
    if(state!=NoState && w.followState[state]!=NoState)
      state = w.followState[state];
    const Time from = run.piece[j].first, to = j+1<run.pieces ? run.piece[j+1].first : run.end;
    level = needLevelAt(level,needRate(w,k,decay,state,false),from,to);
    low   = std::min(low,level);
    }
  return low;
  }

// The needs of a decider in a free entry that would be critical in its next anchor run: by how much the forecast low
// is under the level now (0 for the others). Returns the run's start, -1 when none would be.
Time forecastWith(const Sim& sim, uint32_t npc, std::span<const double> levelNow, std::span<const double> decay,
                  std::span<double> under) {
  const auto& w = *sim.world;
  const size_t n = needCount(w);
  std::fill(under.begin(),under.end(),0.0);
  AnchorRun run;
  if(sim.s.entry[npc]==NoEntry || !nextAnchorRun(sim,npc,run))
    return -1;
  bool any = false;
  for(size_t k=0; k<n; ++k) {
    const double low = forecastLowWith(sim,npc,k,levelNow[k],decay[k],run);
    if(low<=w.config.needs.critical[k]) {
      under[k] = low-levelNow[k];
      any = true;
      }
    }
  return any ? run.begin : -1;
  }

Time forecast(const Sim& sim, uint32_t npc, std::span<double> under) {
  const auto& w = *sim.world;
  const auto& s = sim.s;
  const size_t n = needCount(w);
  std::fill(under.begin(),under.end(),0.0);
  AnchorRun run;
  if(s.entry[npc]==NoEntry || !nextAnchorRun(sim,npc,run))
    return -1;
  const bool inactive = (s.flags[npc] & NeedInactive)!=0;
  const bool nMoving  = (s.flags[npc] & NeedMoving)!=0;
  const uint16_t nState = s.needState[npc];
  const Time nSince = s.needSince[npc];
  const size_t base = size_t(npc)*n;
  bool any = false;
  for(size_t k=0; k<n; ++k) {
    const double decay = needDecay(sim,npc,k);
    const double rate  = inactive ? 0.0 : needRate(w,k,decay,nState,nMoving);
    const double cur   = needLevelAt(s.needLevel[base+k],rate,nSince,s.now);
    const double low   = forecastLowWith(sim,npc,k,cur,decay,run);
    if(low<=w.config.needs.critical[k]) {
      under[k] = low-cur;
      any = true;
      }
    }
  return any ? run.begin : -1;
  }

uint16_t& holders(State& s, OptionType type, uint32_t object, uint32_t point) {
  return type==OptionType::Object ? s.objectUse[object] : s.pointUse[point];
  }

void scheduleActivity(Sim& sim, uint32_t npc) {
  auto& s = sim.s;
  const auto* act = chosenActivity(s,npc);
  Time next = act->end==NeverSimTime ? Never : Time(act->end);
  if(s.deferred[npc]!=0 && act->minEnd!=NeverSimTime)
    next = std::min(next,Time(act->minEnd));
  pushActivity(s,std::max(next,s.now),npc);
  }

void release(Sim& sim, uint32_t npc) {
  auto& s = sim.s;
  const auto* act = chosenActivity(s,npc);
  if(act==nullptr) {
    cancelActivity(s,npc);
    s.deferred[npc] = 0;
    return;
    }
  if(OptionType(act->type)==OptionType::Social) {
    cancelSocialActivity(sim,npc);
    cancelActivity(s,npc);
    s.deferred[npc] = 0;
    freeChosenActivity(s,npc);
    return;
    }
  const auto& w = *sim.world;
  if(w.config.social.strictEconomy && w.forageState!=NoState && w.kindState[act->kind]==w.forageState &&
     act->begin>=0 && s.now>act->begin && act->end>act->begin) {
    // One reserved portion. An interruption loses the uncollected fraction.
    const auto span = act->end-act->begin;
    const auto worked = std::min<Time>(span,s.now-act->begin);
    consumeEnergy(sim,npc,worked,span);
    adjustNeedLevel(sim,npc,findNeedIndex(w,"food"),0.75*double(worked)/span);
    if(!sim.flows.empty()) {
      if(worked==span)
        ++sim.flows[npc].forageEaten;
      else
        sim.flows[npc].foragePartialSec += worked;
      }
    }
  if(act->kind==sim.hearthKind && !sim.cooking.empty()) {
    updateEnergy(sim,npc);
    finishCooking(sim,npc,act->begin>=0 && s.now-act->begin>=3600 && s.now>=act->end);
    }
  auto& h = holders(s,OptionType(act->type),act->object,act->point);
  if(h==0)
    throw std::logic_error("society core: a reservation is released twice");
  --h;
  const auto target = targetOf(OptionType(act->type),act->object,act->point);
  sim.places.removeChosen(target,npc);
  changedPlace(sim,target);
  cancelActivity(s,npc);
  s.deferred[npc] = 0;
  freeChosenActivity(s,npc);
  }

void emitOption(Sim& sim, EventKind kind, uint32_t npc, uint8_t reason) {
  const auto* act = chosenActivity(sim.s,npc);
  emit(sim,kind,npc,reason,act->kind,act->point,act->object);
  }

// The chosen activity stops before its end: on the way it failed, at its place it finished.
void stopChosen(Sim& sim, uint32_t npc, FinishReason reason) {
  auto& s = sim.s;
  const auto* act = chosenActivity(s,npc);
  if(act!=nullptr && OptionType(act->type)==OptionType::Social) {
    release(sim,npc);
    s.mode[npc] = uint8_t(Mode::Routine);
    return;
    }
  if(act->begin<0)
    emitOption(sim,EventKind::ActionFailed,npc,uint8_t(FailReason::Interrupted)); else
    emitOption(sim,EventKind::ActivityFinished,npc,uint8_t(reason));
  release(sim,npc);
  s.mode[npc] = uint8_t(Mode::Routine);
  }

// The routine's entry under way takes over again: its state, then the walk to its point.
void toRoutine(Sim& sim, uint32_t npc, ActivityReason reason) {
  auto& s = sim.s;
  s.mode[npc]  = uint8_t(Mode::Routine);
  s.flags[npc] = uint8_t(s.flags[npc] & ~PendingStart);
  const bool walking = moving(s,npc);
  setState(sim,npc,entryState(sim,npc,s.stateEntry[npc]),reason,walking ? NoPoint : s.place[npc]);
  if(!walking)
    follow(sim,npc);
  }

// What choosing the routine does in each mode.
void routine(Sim& sim, uint32_t npc) {
  auto& s = sim.s;
  switch(modeOf(s,npc)) {
    case Mode::Chosen:
      stopChosen(sim,npc,FinishReason::Switched);
      toRoutine(sim,npc,ActivityReason::Return);
      return;
    case Mode::Finished:
      toRoutine(sim,npc,ActivityReason::Return);
      return;
    case Mode::Routine:
      if(s.flags[npc] & PendingStart)
        toRoutine(sim,npc,ActivityReason::Entry);
      return;
    }
  }

// The routine's place of the NPC goes free; returns it (NoObject for none).
uint32_t releaseRoutine(Sim& sim, uint32_t npc) {
  auto& s = sim.s;
  const uint32_t t = s.routineTarget[npc];
  if(t==NoObject)
    return NoObject;
  const uint32_t id = targetId(t);
  auto& h = targetIsPoint(t) ? s.pointUse[id] : s.objectUse[id];
  if(h==0)
    throw std::logic_error("society core: a routine's place is released twice");
  --h;
  changedPlace(sim,t);
  const uint16_t kind = s.routineKind[npc];
  s.routineTarget[npc] = NoObject;
  s.routineKind[npc]   = NoKind;
  emit(sim,EventKind::PlaceReleased,npc,0,kind,targetIsPoint(t) ? id : sim.world->objects.waypoint[id],
       targetIsPoint(t) ? NoObject : id);
  return t;
  }

// A place of the routine went free (`freed`, once its releaser holds what it takes instead): the routine's users that
// wait at their full places look again, so no chosen activity takes it from under them. While one waits, every place
// of its own is held by the routine's users only (a chosen one there it evicts), so only these releases free them.
void refill(Sim& sim, uint32_t freed, uint32_t except) {
  if(freed==NoObject)
    return;
  uint32_t cursor=0;
  for(;;) {
    const uint32_t first=sim.places.findFirstAvailableWaiter(cursor,except);
    if(first==NoNpc)
      return;
    routinePlace(sim,first);
    cursor=first+1;
    }
  }

void startChosen(Sim& sim, uint32_t npc, const Option& o) {
  auto& s = sim.s;
  s.mode[npc]      = uint8_t(Mode::Chosen);
  s.flags[npc]     = uint8_t(s.flags[npc] & ~PendingStart);
  auto& act        = allocChosenActivity(s,npc);
  act.type         = uint8_t(o.type);
  act.kind         = o.kind;
  act.point        = o.point;
  act.object       = o.object;
  act.begin        = NoSimTime;
  act.minEnd       = NeverSimTime;
  act.end          = NeverSimTime;
  act.finish       = uint8_t(FinishReason::MaxTime);
  cancelActivity(s,npc);
  s.deferred[npc]  = 0;
  const uint32_t freed = releaseRoutine(sim,npc);
  if(o.kind==sim.hearthKind && !sim.cooking.empty())
    beginCooking(sim,npc,o.travel);
  ++holders(s,o.type,o.object,o.point);
  const auto target=targetOf(o.type,o.object,o.point);
  sim.places.addChosen(target,npc);
  changedPlace(sim,target);
  refill(sim,freed,npc);
  const bool walking = moving(s,npc);
  if(!walking)
    cancelBody(s,npc); // a follow-on of the routine (into bed) no longer comes
  setState(sim,npc,o.state,ActivityReason::Chosen,walking ? NoPoint : s.place[npc]);
  if(!walking)
    follow(sim,npc);
  }

// How long an activity of `state` lasts for these levels: until every need it fills is at the setpoint (1), within
// [least, longest] of its kind: the least is min_dwell_min, but never over the longest. A state that fills nothing
// lasts its kind's longest time. In an anchor entry the activity only takes the needs it fills out of danger: it
// lasts until each of them that is low or critical is above low. `full`: the target comes first.
inline Time durationWith(const Sim& sim, uint16_t kind, uint16_t state, const double* levels,
                         const double* decay, size_t n, bool anchored, bool& full) {
  const auto& w = *sim.world;
  const Time longest = Time(w.config.objectKinds.minutes[kind])*60;
  if(w.config.social.strictEconomy && state!=NoState && state==w.forageState) {
    full = false;
    return std::min<Time>(longest,30*60); // one portion per work block
    }
  const Time least   = std::min(dec(sim).minDwell,longest);
  const auto row = w.stateRow[state];
  if(row==NoState) {
    full = false;
    return longest;
    }
  const bool asleep = w.config.states.asleep[row]!=0;
  const double* fillRow = w.config.states.fill.data()+size_t(row)*n;
  const auto& needs = w.config.needs;
  Time t = -1;
  if(n<=64 && !w.stateFillMask.empty()) {
    uint64_t fmask = w.stateFillMask[state];
    while(fmask!=0) {
      const size_t k = size_t(std::countr_zero(fmask));
      fmask &= fmask-1;
      double rate = asleep && needs.awakeOnly[k] ? 0.0 : -decay[k];
      rate += fillRow[k];
      const double low  = needs.low[k];
      const double goal = anchored ? (levels[k]<=low ? low : levels[k]) : 1.0;
      double need = 0;
      if(levels[k]<goal || (anchored && levels[k]<=low))
        need = rate>0 ? std::floor((goal-levels[k])/rate)+1 : 1e18;
      t = std::max(t,Time(std::min(need,1e15)));
      }
    } else {
    for(size_t k=0; k<n; ++k) {
      if(!(fillRow[k]>0))
        continue;
      double rate = asleep && needs.awakeOnly[k] ? 0.0 : -decay[k];
      rate += fillRow[k];
      const double low  = needs.low[k];
      const double goal = anchored ? (levels[k]<=low ? low : levels[k]) : 1.0;
      double need = 0;
      if(levels[k]<goal || (anchored && levels[k]<=low))
        need = rate>0 ? std::floor((goal-levels[k])/rate)+1 : 1e18;
      t = std::max(t,Time(std::min(need,1e15)));
      }
    }
  if(t<0) {
    full = false;
    return longest;
    }
  full = t<=longest;
  return std::clamp(t,least,longest);
  }

Time duration(const Sim& sim, uint32_t npc, uint16_t kind, uint16_t state, std::span<const double> levels, bool anchored,
              bool& full) {
  const auto& w = *sim.world;
  const size_t n = needCount(w);
  const Time longest = Time(w.config.objectKinds.minutes[kind])*60;
  if(w.config.social.strictEconomy && state!=NoState && state==w.forageState) {
    full = false;
    return std::min<Time>(longest,30*60); // one portion per work block
    }
  const Time least   = std::min(dec(sim).minDwell,longest);
  const auto row = w.stateRow[state];
  Time t = -1;
  for(size_t k=0; k<n && row!=NoState; ++k) {
    if(!(w.config.states.fill[size_t(row)*n+k]>0))
      continue;
    const double rate = needRate(w,k,needDecay(sim,npc,k),state,false);
    const double low  = w.config.needs.low[k];
    const double goal = anchored ? (levels[k]<=low ? low : levels[k]) : 1.0;
    double need = 0;
    if(levels[k]<goal || (anchored && levels[k]<=low))
      need = rate>0 ? std::floor((goal-levels[k])/rate)+1 : 1e18;
    t = std::max(t,Time(std::min(need,1e15)));
    }
  if(t<0) {
    full = false;
    return longest;
    }
  full = t<=longest;
  return std::clamp(t,least,longest);
  }

void levelsNow(const Sim& sim, uint32_t npc, std::vector<double>& out) {
  const size_t n = needCount(*sim.world);
  out.resize(n);
  for(size_t k=0; k<n; ++k)
    out[k] = needLevel(sim,npc,k);
  }

// Game seconds of walking from `from` to `to` as follow() would do it: none within NearPointCm, for no point or
// across components (a teleport).
Time walk(Sim& sim, uint32_t npc, uint32_t from, uint32_t to) {
  const auto& w = *sim.world;
  if(to==NoPoint || to==from || near(w,to,from))
    return 0;
  const int64_t cm = sim.pathLength(from,to);
  return cm<0 ? 0 : travelSeconds(cm,npcWalkSpeed(sim,npc),w.clockRate);
  }

inline Access targetAccessFast(const World& w, uint32_t npc, uint32_t guild, uint32_t target, KindAt at) {
  if(at==KindAt::Outdoors || at==KindAt::Places)
    return Access::Public;
  const uint32_t id = targetId(target);
  const auto acc = targetIsPoint(target) ? accessForGuild(npc,guild,w.pointOwnerNpc[id],w.pointOwnerGuild[id])
                                         : accessForGuild(npc,guild,w.objectOwnerNpc[id],w.objectOwnerGuild[id]);
  if(at==KindAt::OwnRooms)
    return acc==Access::Own || acc==Access::Guild ? acc : Access::Other;
  return acc;
  }

// Each harvest queues one regeneration interval. A full point accumulates no extra stock.
bool forageAvailable(const Sim& sim, uint32_t point) {
  const auto& cfg = sim.world->config.social;
  return sim.s.social.forageReady[point]<=sim.s.now+(cfg.forageCapacity-1)*cfg.forageRegenSec;
  }

// The menu of one row: the routine, then the options within the travel limit (docs/society-sim.md, «Меню»).
// Populates `memo` (when needCount <= 8) so buildBatchInPlace can hand precomputed (now, decay, under) to teacherScores.
void buildRow(Sim& sim, uint32_t npc, DecisionBatch& b, RowNeedMemo& memo) {
  if(sim.planMeals || sim.planLoad || sim.packMeals)
    updateEnergy(sim,npc);
  memo.forecastRun = -1;
  memo.valid       = false;
  memo.hasUnder    = false;
  if(buildSocialProposalRow(sim,npc,b))
    return;
  auto& s = sim.s;
  const auto& w = *sim.world;
  const auto& d = dec(sim);
  const size_t K = b.stride;
  const size_t at = b.menu.size();
  b.menu.resize(at+K);
  b.mask.resize(at+K,0);
  const bool walking = moving(s,npc);
  const uint32_t origin = walking ? s.dest[npc] : s.place[npc];
  const Time     ahead  = walking ? s.arrive[npc]-s.now : 0;
  const Mode     mode   = modeOf(s,npc);
  const Hold     h      = hold(sim,npc);

  Option r;
  r.type  = OptionType::Routine;
  r.state = entryState(sim,npc,s.stateEntry[npc]);
  r.point = entryPoint(sim,npc,s.stateEntry[npc]);
  if(mode==Mode::Routine && !(s.flags[npc] & PendingStart))
    r.travel = ahead; else
    r.travel = ahead+walk(sim,npc,origin,r.point);
  b.menu[at] = r;
  b.mask[at] = 1;

  // Candidates nearest first; the nearest allowed of every kind leads, an outdoor kind offers only that one.
  struct Cand { Option o; uint32_t rank; bool ok; };
  thread_local std::vector<Cand> cands;
  cands.clear();
  const auto& idx = sim.nearbyIndexAt(w.points.graph[origin]);
  const int64_t offset = w.points.graphCm[origin];
  const double  speed  = npcWalkSpeed(sim,npc);
  const auto*   act    = mode==Mode::Chosen ? chosenActivity(s,npc) : nullptr;
  const auto depleted = [&](uint16_t kind, uint32_t point) {
    if(!w.config.social.strictEconomy || w.forageState==NoState || w.kindState[kind]!=w.forageState)
      return false;
    // Continuing a harvest already in progress needs no second portion.
    if(act && OptionType(act->type)!=OptionType::Social && act->kind==kind && act->point==point && act->begin>=0)
      return false;
    if(forageAvailable(sim,point))
      return false;
    if(!sim.flows.empty())
      ++sim.flows[npc].forageSkipped;
    return true;
    };
  const uint32_t npcG  = npcGuild(sim,npc);
  const size_t n = needCount(w);
  const bool useMask = n<=64 && !w.stateFillMask.empty();
  uint64_t critMask = 0;
  if(h!=Hold::Free && useMask) {
    for(size_t k=0; k<n; ++k)
      if(getNeedZone(s,n,npc,k)==2)
        critMask |= uint64_t(1u)<<k;
    }
  const auto fillsCritFast = [&](uint16_t state) -> bool {
    if(state==NoState)
      return false;
    return useMask ? ((w.stateFillMask[state] & critMask)!=0) : fillsCritical(sim,npc,state);
    };
  // The limit holds for the whole walk from where the NPC is: the rest of a walk under way, then from its end. The
  // longest walk within what is left, in cm (travelSeconds rounds to the second), so the scan compares integers.
  const Time budget = d.travelLimit-ahead;
  int64_t reach = budget<0 ? -1 : int64_t(std::floor((double(budget)+0.5)*speed/w.clockRate))+2;
  while(reach>=0 && travelSeconds(reach,speed,w.clockRate)>budget)
    --reach;
  // A few of each kind are enough: the nearest allowed leads, the rest only fill the menu. The closed ones do not use
  // up a kind's allowed places (a full bed nearby must not hide a free one farther away), and fill at most two slots.
  constexpr uint8_t PerKind = 4, ClosedPerKind = 2;
  const size_t numKinds = w.config.objectKinds.size();
  if(reach>=0 && (offset==0 || reach>=2*offset)) {
    // Fast per-kind CSR scan: visits only the short prefix of each kind needed to hit PerKind / first allowed,
    // then restores exact global (cm, target, kind) order by original rank.
    const int64_t maxItCm = reach-offset;
    const auto scanKind = [&](uint16_t kind) {
      const uint32_t kb = idx.kindBegin[kind], ke = idx.kindBegin[size_t(kind)+1];
      if(kb==ke || int64_t(idx.kindItems[kb].cm)>maxItCm)
        return;
      const auto& kg = w.config.objectKinds.guilds[kind];
      const bool gMay = kg.empty() || std::binary_search(kg.begin(),kg.end(),npcG);
      const uint16_t kState = w.kindState[kind];
      const bool holdOk = h==Hold::Free || fillsCritFast(kState);
      const uint32_t cap = w.config.objectKinds.capacity[kind];
      const auto kAt = KindAt(w.config.objectKinds.at[kind]);
      if(kAt==KindAt::Listed) {
        const bool canAllow = gMay && holdOk;
        uint8_t allowed = 0, closed = 0;
        for(uint32_t p=kb; p<ke; ++p) {
          const auto& ki = idx.kindItems[p];
          if(int64_t(ki.cm)>maxItCm)
            break;
          const uint32_t id = targetId(ki.target);
          const bool isPt = targetIsPoint(ki.target);
          const uint32_t point = isPt ? id : w.objects.waypoint[id];
          const auto type = isPt ? OptionType::Point : OptionType::Object;
          const uint32_t object = isPt ? NoObject : id;
          const bool mine = (act!=nullptr && OptionType(act->type)==type && act->kind==kind &&
                             act->point==point && act->object==object) || s.routineTarget[npc]==ki.target;
          const uint32_t use = uint32_t(holders(s,type,object,point))-(mine ? 1u : 0u);
          if(use>=cap && closed>=ClosedPerKind)
            continue;
          const Access acc = targetAccessFast(w,npc,npcG,ki.target,kAt);
          const bool prelimOk = canAllow && acc!=Access::Other && use<cap && !depleted(kind,point);
          if(!prelimOk && closed>=ClosedPerKind)
            continue;
          const int64_t cm = point==origin ? 0 : offset+ki.cm;
          const Time travel = cm<=NearPointCm && near(w,point,origin) ? Time(0) : travelSeconds(cm,speed,w.clockRate);
          const Time totalTravel = ahead+travel;
          const bool ok = prelimOk && totalTravel<=d.travelLimit;
          if(ok) {
            Option o;
            o.type   = type;
            o.access = acc;
            o.kind   = kind;
            o.state  = kState;
            o.point  = point;
            o.object = object;
            o.travel = totalTravel;
            o.use    = use;
            cands.push_back({o,ki.rank,true});
            if(++allowed>=PerKind)
              break;
            } else if(closed<ClosedPerKind) {
            Option o;
            o.type   = type;
            o.access = acc;
            o.kind   = kind;
            o.state  = kState;
            o.point  = point;
            o.object = object;
            o.travel = totalTravel;
            o.use    = use;
            cands.push_back({o,ki.rank,false});
            if(++closed>=ClosedPerKind && !canAllow)
              break;
            }
          }
        return;
        }
      // Outdoors, own rooms, places: the nearest allowed one of each such kind this NPC may use.
      if(!gMay || !holdOk)
        return;
      for(uint32_t p=kb; p<ke; ++p) {
        const auto& ki = idx.kindItems[p];
        if(int64_t(ki.cm)>maxItCm)
          break;
        const Access acc = targetAccessFast(w,npc,npcG,ki.target,kAt);
        if(acc==Access::Other)
          continue;
        const uint32_t id = targetId(ki.target);
        const bool isPt = targetIsPoint(ki.target);
        const uint32_t point = isPt ? id : w.objects.waypoint[id];
        const auto type = isPt ? OptionType::Point : OptionType::Object;
        const uint32_t object = isPt ? NoObject : id;
        const bool mine = (act!=nullptr && OptionType(act->type)==type && act->kind==kind &&
                           act->point==point && act->object==object) || s.routineTarget[npc]==ki.target;
        const uint32_t use = uint32_t(holders(s,type,object,point))-(mine ? 1u : 0u);
        if(use>=cap || depleted(kind,point))
          continue;
        const int64_t cm = point==origin ? 0 : offset+ki.cm;
        const Time travel = cm<=NearPointCm && near(w,point,origin) ? Time(0) : travelSeconds(cm,speed,w.clockRate);
        const Time totalTravel = ahead+travel;
        if(totalTravel>d.travelLimit)
          continue;
        Option o;
        o.type   = type;
        o.access = acc;
        o.kind   = kind;
        o.state  = kState;
        o.point  = point;
        o.object = object;
        o.travel = totalTravel;
        o.use    = use;
        cands.push_back({o,ki.rank,true});
        break;
        }
      };
    if(numKinds<=64) {
      uint64_t km = idx.presentKindsMask;
      while(km!=0) {
        const uint16_t kind = uint16_t(std::countr_zero(km));
        km &= km-1;
        scanKind(kind);
        }
      } else {
      for(uint16_t kind=0; kind<numKinds; ++kind)
        scanKind(kind);
      }
    if(cands.size()>1)
      std::sort(cands.begin(),cands.end(),[](const Cand& a, const Cand& b) { return a.rank<b.rank; });
    } else if(reach>=0) {
    // Rare edge case: freepoint origin with very small remaining travel budget (reach < 2 * offset).
    thread_local std::vector<uint8_t> seen, allowedOf, closedOf;
    seen.assign(numKinds,0);
    allowedOf.assign(numKinds,0);
    closedOf.assign(numKinds,0);
    const auto consider = [&](OptionType type, uint16_t kind, uint32_t object, uint32_t point, Access acc, Time travel) {
      Option o;
      o.type   = type;
      o.access = acc;
      o.kind   = kind;
      o.state  = w.kindState[kind];
      o.point  = point;
      o.object = object;
      o.travel = ahead+travel;
      const bool mine = (act!=nullptr && OptionType(act->type)==type && act->kind==kind && act->point==point &&
                         act->object==object) || s.routineTarget[npc]==targetOf(type,object,point);
      o.use = uint32_t(holders(s,type,object,point))-(mine ? 1u : 0u);
      const bool ok = acc!=Access::Other && guildMay(sim,npc,kind) && o.use<w.config.objectKinds.capacity[kind] &&
                      o.travel<=d.travelLimit && (h==Hold::Free || fillsCritFast(o.state)) && !depleted(kind,point);
      cands.push_back({o,0u,ok});
      return ok;
      };
    for(const auto& it:idx.items) {
      const uint32_t id = targetId(it.target);
      const uint32_t point = targetIsPoint(it.target) ? id : w.objects.waypoint[id];
      const int64_t cm = point==origin ? 0 : offset+it.cm;
      if(cm>reach)
        break;
      const auto kind = it.kind;
      const auto travel = [&]() { return cm<=NearPointCm && near(w,point,origin) ? Time(0) : travelSeconds(cm,speed,w.clockRate); };
      const auto type = targetIsPoint(it.target) ? OptionType::Point : OptionType::Object;
      const auto object = targetIsPoint(it.target) ? NoObject : id;
      if(KindAt(w.config.objectKinds.at[kind])==KindAt::Listed) {
        if(allowedOf[kind]>=PerKind)
          continue;
        if(consider(type,kind,object,point,targetAccess(sim,npc,it.target,kind),travel()))
          ++allowedOf[kind];
        else if(closedOf[kind]<ClosedPerKind)
          ++closedOf[kind];
        else
          cands.pop_back();
        continue;
        }
      if(seen[kind])
        continue;
      if(!guildMay(sim,npc,kind)) {
        seen[kind] = 1;
        continue;
        }
      const auto acc = targetAccess(sim,npc,it.target,kind);
      if(acc==Access::Other)
        continue;
      consider(type,kind,object,point,acc,travel());
      if(cands.back().ok)
        seen[kind] = 1; else
        cands.pop_back();
      }
    }
  size_t count = 1;
  const auto add = [&](const Cand& c) {
    if(count<K) {
      b.menu[at+count] = c.o;
      b.mask[at+count] = c.ok ? 1 : 0;
      ++count;
      }
    };
  // The leaders of the kinds that fill a need in want (low, critical, or forecast critical in the next anchor run)
  // go first: with more kinds than slots a far bed must not lose its place to a near chair.
  thread_local std::vector<double> underVec;
  std::span<double> under;
  if(n<=8) {
    auto& cache = sim.sameSecCache;
    const uint8_t nFlags = uint8_t(s.flags[npc] & (NeedInactive | NeedMoving));
    const uint32_t cSlot = (cache.at==s.now && cache.needWidth==n && npc<cache.slotOf.size())
                           ? cache.slotOf[npc] : NoNpc;
    bool hit = false;
    if(cSlot!=NoNpc) {
      const auto& ce = cache.entries[cSlot];
      if(ce.needSince==s.needSince[npc] && ce.needState==s.needState[npc] &&
         ce.entry==s.entry[npc] && ce.flags==nFlags && ce.held==uint8_t(h)) {
        hit = true;
        memo.forecastRun = ce.forecastRun;
        memo.hasUnder    = ce.hasUnder!=0;
        memo.valid       = true;
        for(size_t k=0; k<n; ++k) {
          memo.now[k]   = ce.now[k];
          memo.decay[k] = ce.decay[k];
          memo.under[k] = ce.under[k];
          }
        under = {memo.under,n};
        }
      }
    if(!hit) {
      const bool inactive = (nFlags & NeedInactive)!=0;
      const bool nMoving  = (nFlags & NeedMoving)!=0;
      const uint16_t nState = s.needState[npc];
      const Time nSince = s.needSince[npc];
      const size_t baseIdx = size_t(npc)*n;
      for(size_t k=0; k<n; ++k) {
        const double dk = needDecay(sim,npc,k);
        memo.decay[k] = dk;
        const double rk = inactive ? 0.0 : needRate(w,k,dk,nState,nMoving);
        memo.now[k]   = needLevelAt(s.needLevel[baseIdx+k],rk,nSince,s.now);
        memo.under[k] = 0.0;
        }
      under = {memo.under,n};
      if(h==Hold::Free) {
        memo.forecastRun = forecastWith(sim,npc,{memo.now,n},{memo.decay,n},under);
        memo.hasUnder    = memo.forecastRun>=0;
        }
      memo.valid = true;
      if(cache.at==s.now && cache.needWidth==n && npc<cache.slotOf.size()) {
        const uint32_t newSlot = uint32_t(cache.entries.size());
        auto& ce = cache.entries.emplace_back();
        ce.npc         = npc;
        ce.forecastRun = memo.forecastRun;
        ce.needSince   = s.needSince[npc];
        ce.needState   = s.needState[npc];
        ce.entry       = s.entry[npc];
        ce.flags       = nFlags;
        ce.held        = uint8_t(h);
        ce.hasUnder    = memo.hasUnder ? 1u : 0u;
        for(size_t k=0; k<n; ++k) {
          ce.now[k]   = memo.now[k];
          ce.decay[k] = memo.decay[k];
          ce.under[k] = memo.under[k];
          }
        if(cache.slotOf[npc]==NoNpc)
          cache.touched.push_back(npc);
        cache.slotOf[npc] = newSlot;
        }
      }
    } else {
    underVec.resize(n);
    under = underVec;
    if(h==Hold::Free)
      memo.forecastRun = forecast(sim,npc,under); else
      std::fill(under.begin(),under.end(),0.0);
    }
  uint64_t wantMask = 0;
  if(useMask) {
    for(size_t k=0; k<n; ++k)
      if(getNeedZone(s,n,npc,k)>0 || under[k]<0)
        wantMask |= uint64_t(1u)<<k;
    }
  const auto wanted = [&](uint16_t state) {
    if(useMask)
      return state!=NoState && (w.stateFillMask[state] & wantMask)!=0;
    for(size_t k=0; k<n; ++k)
      if((getNeedZone(s,n,npc,k)>0 || under[k]<0) && fills(w,state,k))
        return true;
    return false;
    };
  uint8_t takenBuf[256];
  thread_local std::vector<uint8_t> leadVec, takenVec;
  uint8_t* taken = nullptr;
  if(cands.size()<=256) {
    std::fill_n(takenBuf,cands.size(),uint8_t(0));
    taken = takenBuf;
    } else {
    takenVec.assign(cands.size(),0);
    taken = takenVec.data();
    }
  if(numKinds<=64) {
    uint64_t leadMask = 0;
    for(int pass=0; pass<2; ++pass)
      for(size_t i=0; i<cands.size(); ++i) {
        const uint64_t kb = uint64_t(1u)<<cands[i].o.kind;
        if(cands[i].ok && (leadMask & kb)==0 && (pass==1 || wanted(cands[i].o.state))) {
          leadMask |= kb;
          taken[i] = 1;
          add(cands[i]);
          }
        }
    } else {
    leadVec.assign(numKinds,0);
    for(int pass=0; pass<2; ++pass)
      for(size_t i=0; i<cands.size(); ++i)
        if(cands[i].ok && !leadVec[cands[i].o.kind] && (pass==1 || wanted(cands[i].o.state))) {
          leadVec[cands[i].o.kind] = 1;
          taken[i] = 1;
          add(cands[i]);
          }
    }
  for(size_t i=0; i<cands.size(); ++i)
    if(cands[i].ok && !taken[i])
      add(cands[i]);
  for(size_t i=0; i<cands.size(); ++i)
    if(!cands[i].ok)
      add(cands[i]);

  if(socialEnabled(sim)) {
    for(size_t j=1; j<count; ++j)
      if(b.mask[at+j] && !socialAllowsObjectOption(sim,npc,b.menu[at+j]))
        b.mask[at+j] = 0;
    appendSocialOptions(sim,npc,b,at,count,origin,ahead,h!=Hold::Free,memo.valid ? &memo : nullptr);
    if(sim.packMeals && h==Hold::Free)
      for(size_t j=1; j<count; ++j) {
        auto& o = b.menu[at+j];
        if(b.mask[at+j] && o.socialAction==SocialAction::TradeBuyFood)
          o.packForShift = canPackForShift(sim,npc,o);
        }
    }

  // The walk back from each option's place to the routine's point (Option::back), as walk() counts the routine's own
  // walk: O(1) lookup in the Nearby::Index point table of the routine's point.
  const uint32_t home = r.point;
  const Nearby::Index* homeIdx = nullptr;
  const int64_t homeGraphCm = home!=NoPoint ? w.points.graphCm[home] : 0;
  const uint32_t homeComp   = home!=NoPoint ? w.points.component[home] : 0;
  uint32_t lastPt = NoPoint;
  Time     lastBack = 0;
  for(size_t j=1; j<count; ++j) {
    auto& o = b.menu[at+j];
    if(o.point==lastPt) {
      o.back = lastBack;
      continue;
      }
    if(home==NoPoint || o.point==home || near(w,o.point,home) || w.points.component[o.point]!=homeComp) {
      o.back = 0;
      lastPt = o.point;
      lastBack = 0;
      continue;
      }
    if(!homeIdx)
      homeIdx = &sim.nearbyIndexAt(w.points.graph[home]);
    const int32_t c = homeIdx->findPointCm(o.point);
    const Time back = c>=0 ? travelSeconds(homeGraphCm+c,speed,w.clockRate) : FarBack;
    o.back = back;
    lastPt = o.point;
    lastBack = back;
    }
  b.count.push_back(uint8_t(count));
  }

}

// --- What the core calls ------------------------------------------------------------------------------------------

void sizeDecisions(Sim& sim) {
  auto& s = sim.s;
  const auto& w = *sim.world;
  const size_t n = w.npcs.size();
  s.mode.resize(n);
  s.want.resize(n);
  s.deferred.resize(n);
  s.actSlot.resize(n,NoActSlot);
  s.actHandle.resize(n);
  s.recheckHandle.resize(n);
  s.forecastFor.resize(n);
  s.lastDecisionAt.resize(n,NoSimTime);
  s.routineTarget.resize(n);
  s.routineKind.resize(n);
  s.routineWait.resize(n);
  s.objectUse.resize(w.objects.size());
  s.pointUse.resize(w.points.size());
  s.asked.reserve(n);
  s.batch.stride = w.config.decisions.menu;
  }

void resetDecisions(Sim& sim) {
  sim.places={};
  auto& s = sim.s;
  std::fill(s.mode.begin(),s.mode.end(),uint8_t(Mode::Routine));
  std::fill(s.want.begin(),s.want.end(),0);
  std::fill(s.deferred.begin(),s.deferred.end(),0);
  std::fill(s.actSlot.begin(),s.actSlot.end(),NoActSlot);
  s.chosenActs.clear();
  s.freeActSlots.clear();
  std::fill(s.actHandle.begin(),s.actHandle.end(),0);
  std::fill(s.recheckHandle.begin(),s.recheckHandle.end(),0);
  std::fill(s.forecastFor.begin(),s.forecastFor.end(),NoSimTime);
  std::fill(s.lastDecisionAt.begin(),s.lastDecisionAt.end(),NoSimTime);
  std::fill(s.routineTarget.begin(),s.routineTarget.end(),NoObject);
  std::fill(s.routineKind.begin(),s.routineKind.end(),NoKind);
  std::fill(s.routineWait.begin(),s.routineWait.end(),0);
  std::fill(s.objectUse.begin(),s.objectUse.end(),0);
  std::fill(s.pointUse.begin(),s.pointUse.end(),0);
  s.asked.clear();
  s.batch.clear();
  s.decisions = 0;
  }

void clearDecisionsForSync(Sim& sim, uint32_t npc) {
  auto& s = sim.s;
  s.want[npc] = 0;
  s.deferred[npc] = 0;
  cancelActivity(s,npc);
  cancelRecheck(s,npc);
  s.forecastFor[npc] = NoSimTime;
  s.lastDecisionAt[npc] = NoSimTime;
  if(s.routineWait[npc]) {
    stopWaiting(sim,npc);
    s.routineWait[npc] = 0;
    }
  if(modeOf(s,npc)==Mode::Chosen) {
    const auto* act = chosenActivity(s,npc);
    if(act!=nullptr && OptionType(act->type)!=OptionType::Social) {
      const auto target = targetOf(OptionType(act->type),act->object,act->point);
      release(sim,npc);
      refill(sim,target,npc);
      } else {
      release(sim,npc);
      }
    }
  const uint32_t freed = releaseRoutine(sim,npc);
  refill(sim,freed,npc);
  s.mode[npc] = uint8_t(Mode::Routine);
  freeChosenActivity(s,npc);
  }

// A decision is asked now, or held until the chosen activity's least time is over (the walk to it included).
void ask(Sim& sim, uint32_t npc, uint8_t cause) {
  auto& s = sim.s;
  if(modeOf(s,npc)==Mode::Chosen) {
    const auto* act = chosenActivity(s,npc);
    if(act->begin<0 || s.now<act->minEnd) {
      const bool first = s.deferred[npc]==0;
      s.deferred[npc] = uint8_t(s.deferred[npc] | cause);
      if(first && act->begin>=0)
        scheduleActivity(sim,npc);
      return;
      }
    }
  if(s.want[npc]==0)
    s.asked.push_back(npc);
  s.want[npc] = uint8_t(s.want[npc] | cause);
  }

void askSocial(Sim& sim, uint32_t npc, uint8_t cause) {
  if(!deciding(sim) || !decides(sim,npc))
    return;
  auto& s = sim.s;
  // Incoming bilateral proposal gets an immediate 2-option Respond turn without deferral.
  if(socialEnabled(sim) && s.social.proposals.count(npc)!=0) {
    if(s.want[npc]==0)
      s.asked.push_back(npc);
    s.want[npc] = uint8_t(s.want[npc] | cause);
    return;
    }
  ask(sim,npc,cause);
  }

void releaseForSocial(Sim& sim, uint32_t npc) {
  auto& s = sim.s;
  if(npc>=s.mode.size())
    return;
  if(modeOf(s,npc)==Mode::Chosen) {
    const auto* act = chosenActivity(s,npc);
    if(act!=nullptr && OptionType(act->type)!=OptionType::Social)
      stopChosen(sim,npc,FinishReason::Switched);
    }
  const uint32_t freed = releaseRoutine(sim,npc);
  refill(sim,freed,npc);
  s.flags[npc] = uint8_t(s.flags[npc] & ~PendingStart);
  if(!moving(s,npc))
    cancelBody(s,npc);
  }

void scheduleSocialActivity(Sim& sim, uint32_t npc) {
  scheduleActivity(sim,npc);
  }

void startDecisions(Sim& sim, uint32_t npc) {
  const auto h = hold(sim,npc);
  if(h==Hold::Free)
    ask(sim,npc,CauseStart);
  else if(h==Hold::Anchor && critical(sim,npc))
    ask(sim,npc,CauseAnchorCritical);
  }

void beginEntry(Sim& sim, uint32_t npc) {
  auto& s = sim.s;
  const auto& w = *sim.world;
  const auto e = entryAt(w,npc,s.now);
  s.stateEntry[npc] = e;
  s.stateEnd[npc]   = toSimTime(stateEndAt(w,npc,e,s.now));
  push(s,Time(s.stateEnd[npc])+StartDelay,npc,Pending::Begin);
  const auto h = hold(sim,npc);
  const bool yields = h==Hold::Free || (h==Hold::Anchor && critical(sim,npc));
  const uint8_t cause = h==Hold::Free ? CauseFreeEntry : CauseAnchorCritical;
  const auto mode = modeOf(s,npc);
  if(mode!=Mode::Routine) {
    if(yields) {
      ask(sim,npc,cause);
      return;
      }
    // A post or an anchor entry without a critical need takes the NPC back at once.
    if(mode==Mode::Chosen)
      stopChosen(sim,npc,FinishReason::Anchor);
    toRoutine(sim,npc,ActivityReason::Entry);
    return;
    }
  const bool walking = moving(s,npc);
  if(!yields || walking) {
    // As the routine alone: the state now (on the way the walk goes on and its arrival looks at the new point).
    setState(sim,npc,entryState(sim,npc,e),ActivityReason::Entry,walking ? NoPoint : s.place[npc]);
    if(!walking)
      follow(sim,npc);
    if(yields)
      ask(sim,npc,cause);
    return;
    }
  // Standing: the entry's state and its walk wait for the decision of this second.
  s.flags[npc] = uint8_t(s.flags[npc] | PendingStart);
  cancelBody(s,npc);
  routinePlace(sim,npc); // waiting for the decision it holds no place: the batch's menus must not see the old one
  ask(sim,npc,cause);
  }

void onDown(Sim& sim, uint32_t npc, uint8_t zone) {
  // A need came into want: the recheck runs from now, if none does (a decision of this second sets it anew).
  if(sim.s.recheckHandle[npc]==0)
    armRecheck(sim,npc);
  const uint8_t cause = zone>=2 ? CauseNeedCritical : CauseNeedLow;
  if(modeOf(sim.s,npc)!=Mode::Routine) {
    ask(sim,npc,cause);
    return;
    }
  const auto h = hold(sim,npc);
  if(h==Hold::Free)
    ask(sim,npc,cause);
  else if(h==Hold::Anchor && zone>=2)
    ask(sim,npc,CauseAnchorCritical);
  }

void onSegment(Sim& sim, uint32_t npc) {
  auto& s = sim.s;
  if(modeOf(s,npc)!=Mode::Routine || (s.flags[npc] & PendingStart) || s.want[npc]!=0 || s.entry[npc]==NoEntry ||
     hold(sim,npc)!=Hold::Free)
    return;
  AnchorRun run;
  if(!nextAnchorRun(sim,npc,run))
    return;
  const SimTime runBegin = toSimTime(run.begin);
  if(s.forecastFor[npc]==runBegin)
    return;
  const auto& w = *sim.world;
  const size_t n = needCount(w);
  const bool inactive = (s.flags[npc] & NeedInactive)!=0;
  const bool nMoving  = (s.flags[npc] & NeedMoving)!=0;
  const uint16_t nState = s.needState[npc];
  const Time nSince = s.needSince[npc];
  const size_t base = size_t(npc)*n;
  bool any = false;
  for(size_t k=0; k<n; ++k) {
    const double decay = needDecay(sim,npc,k);
    const double rate  = inactive ? 0.0 : needRate(w,k,decay,nState,nMoving);
    const double cur   = needLevelAt(s.needLevel[base+k],rate,nSince,s.now);
    if(forecastLowWith(sim,npc,k,cur,decay,run)<=w.config.needs.critical[k]) {
      any = true;
      break;
      }
    }
  if(!any)
    return;
  s.forecastFor[npc] = runBegin;
  ask(sim,npc,CauseForecast);
  }

void onRecheck(Sim& sim, uint32_t npc) {
  auto& s = sim.s;
  if(!wanting(sim,npc))
    return;
  // The chain goes on while a need is in want, through masks and deferrals; a decision sets it anew.
  armRecheck(sim,npc);
  if(s.want[npc]==0 && unfilled(sim,npc))
    ask(sim,npc,CauseRecheck);
  }

// A chosen activity at `target` gives way to the place's routine user: on the way to it it failed, at it it finished
// (Evicted); its NPC is asked again at this second, with the causes it held. False when no chosen activity holds the
// place. Evict the first such NPC by index, even when its reservation began later.
bool evict(Sim& sim, uint32_t target) {
  auto& s = sim.s;
  const uint32_t j = sim.places.firstChosen(target);
  if(j!=NoNpc) {
    const uint8_t held = s.deferred[j];
    if(chosenActivity(s,j)->begin<0)
      emitOption(sim,EventKind::ActionFailed,j,uint8_t(FailReason::Evicted)); else
      emitOption(sim,EventKind::ActivityFinished,j,uint8_t(FinishReason::Evicted));
    release(sim,j);
    s.mode[j] = uint8_t(Mode::Finished);
    if(sim.sameSecCache.at==s.now)
      sim.sameSecCache.invalidate(j);
    ask(sim,j,uint8_t(CauseFinished | held));
    return true;
    }
  return false;
  }

void routinePlace(Sim& sim, uint32_t npc) {
  auto& s = sim.s;
  const auto& w = *sim.world;
  uint32_t want = NoObject;
  uint16_t wantKind = NoKind;
  const uint16_t state = s.state[npc];
  if(s.routineWait[npc]) {
    stopWaiting(sim,npc);
    s.routineWait[npc]=0;
    }
  // Only at the point its routine entry wants it at (within NearPointCm it does the entry where it stands): an NPC
  // passing a place on its way does not take it.
  const uint32_t entry = entryPoint(sim,npc,s.stateEntry[npc]);
  const bool atEntry = entry==NoPoint || entry==s.place[npc] || near(w,entry,s.place[npc]);
  if(modeOf(s,npc)==Mode::Routine && !moving(s,npc) && state!=NoState && atEntry && !(s.flags[npc] & PendingStart)) {
    const uint16_t next = w.followState[state];
    const auto fits = [&](uint16_t kind) { return w.kindState[kind]==state || w.kindState[kind]==next; };
    // The places of the entry's point, then of where it stands (World::spots, nearest first).
    const uint32_t refs[2] = {entry, entry==s.place[npc] ? NoPoint : s.place[npc]};
    const auto spotOf = [&](uint32_t r, uint32_t t, uint16_t kind) {
      for(uint32_t k=r==NoPoint ? 0 : w.spotBegin[r]; r!=NoPoint && k<w.spotBegin[r+1]; ++k)
        if(w.spots[k]==t && w.spotKind[k]==kind)
          return true;
      return false;
      };
    // The place it holds stays its own while it does that kind's state there.
    const uint32_t mine = s.routineTarget[npc];
    if(mine!=NoObject && fits(s.routineKind[npc]) &&
       (spotOf(refs[0],mine,s.routineKind[npc]) || spotOf(refs[1],mine,s.routineKind[npc])))
      return;
    // The nearest place of a kind whose state it does (or passes to) with room.
    thread_local std::vector<std::pair<uint32_t,uint16_t>> full;
    full.clear();
    for(const uint32_t r:refs) {
      if(r==NoPoint || want!=NoObject)
        continue;
      for(uint32_t k=w.spotBegin[r]; k<w.spotBegin[r+1] && want==NoObject; ++k) {
        const uint16_t kind = w.spotKind[k];
        if(!fits(kind))
          continue;
        const uint32_t t  = w.spots[k];
        const uint32_t id = targetId(t);
        const uint16_t used = targetIsPoint(t) ? s.pointUse[id] : s.objectUse[id];
        if(used<w.config.objectKinds.capacity[kind]) {
          want     = t;
          wantKind = kind;
          } else {
          full.emplace_back(t,kind);
          }
        }
      }
    // None: the routine's user comes first, a chosen activity at the nearest full place that has one gives way.
    for(size_t i=0; want==NoObject && i<full.size(); ++i)
      if(evict(sim,full[i].first)) {
        want     = full[i].first;
        wantKind = full[i].second;
        }
    // Every place full of the routine's users: it waits for one to go free (refill).
    s.routineWait[npc] = want==NoObject && !full.empty() ? 1 : 0;
    if(s.routineWait[npc])
      for(const auto& [target,kind]:full)
        waitAt(sim,npc,target,kind);
    }
  if(want==s.routineTarget[npc] && wantKind==s.routineKind[npc])
    return;
  const uint32_t freed = releaseRoutine(sim,npc);
  if(want!=NoObject) {
    const uint32_t id = targetId(want);
    ++(targetIsPoint(want) ? s.pointUse[id] : s.objectUse[id]);
    changedPlace(sim,want);
    s.routineTarget[npc] = want;
    s.routineKind[npc]   = wantKind;
    emit(sim,EventKind::PlaceHeld,npc,0,wantKind,targetIsPoint(want) ? id : w.objects.waypoint[id],
         targetIsPoint(want) ? NoObject : id);
    }
  refill(sim,freed,npc);
  }

void arrivedChosen(Sim& sim, uint32_t npc) {
  if(arrivedSocial(sim,npc))
    return;
  auto& s = sim.s;
  cancelBody(s,npc);
  auto* act = chosenActivity(s,npc);
  const auto& w = *sim.world;
  const auto unavailable = [&]() {
    const auto target = targetOf(OptionType(act->type),act->object,act->point);
    stopChosen(sim,npc,FinishReason::Switched);
    refill(sim,target,npc);
    toRoutine(sim,npc,ActivityReason::Return);
    ask(sim,npc,CauseFinished);
    };
  if(w.config.social.strictEconomy && w.forageState!=NoState && w.kindState[act->kind]==w.forageState) {
    // Another resident can take the last portion while this one is walking.
    if(!forageAvailable(sim,act->point)) {
      if(!sim.flows.empty())
        ++sim.flows[npc].forageEmpty;
      return unavailable();
      }
    auto& ready = s.social.forageReady[act->point];
    ready = std::max(ready,s.now)+w.config.social.forageRegenSec;
    if(!sim.flows.empty())
      ++sim.flows[npc].forageTaken;
    } else if(socialEnabled(sim) && consumesMeal(w,act->kind)) {
    auto& stock = s.social.foodStock[npc];
    if(stock==0 && !takeHomeRation(sim,npc))
      return unavailable();
    const auto meal = takeFood(sim,FoodStore::Personal,npc);
    if(sim.traceMarket && meal.payee!=NoNpc)
      sim.jobObservations.push_back({s.now-sim.world->startTime(),meal.payee,npc,"ration_eaten",0,0,
                                     s.social.gold[meal.payee]});
    --stock;
    consumeEnergy(sim,npc,1,1,meal.kcal);
    if(!sim.flows.empty())
      ++sim.flows[npc].foodEaten;
    s.social.dutyFlags[npc] |= DutyPaidMeal;
    if(sim.world->config.social.strictEconomy)
      adjustNeedLevel(sim,npc,findNeedIndex(*sim.world,"food"),0.75);
    }
  if(act->kind==sim.hearthKind && !sim.cooking.empty())
    updateEnergy(sim,npc); // the hearth shares its state with ordinary rest
  act->begin = toSimTime(s.now);
  thread_local std::vector<double> levels;
  levelsNow(sim,npc,levels);
  bool full = false;
  // In an anchor entry the goal is out of danger, not the setpoint: its end says so (FinishReason::AboveLow).
  const bool anchored = hold(sim,npc)==Hold::Anchor;
  const Time dur = duration(sim,npc,act->kind,s.state[npc],levels,anchored,full);
  act->end    = toSimTime(s.now+dur);
  act->finish = uint8_t(!full ? FinishReason::MaxTime : anchored ? FinishReason::AboveLow : FinishReason::Setpoint);
  // A routine recheck during the walk must not cancel the reserved hour.
  act->minEnd = act->kind==sim.hearthKind && !sim.cooking.empty() ? act->end :
                toSimTime(s.now+std::min(dec(sim).minDwell,dur));
  scheduleActivity(sim,npc);
  }

void onActivity(Sim& sim, uint32_t npc) {
  auto& s = sim.s;
  if(modeOf(s,npc)!=Mode::Chosen)
    return;
  const auto* act = chosenActivity(s,npc);
  if(act->begin<0)
    return;
  if(act->end!=NeverSimTime && s.now>=act->end) {
    const uint8_t held = s.deferred[npc];
    if(OptionType(act->type)!=OptionType::Social)
      emitOption(sim,EventKind::ActivityFinished,npc,act->finish);
    release(sim,npc);
    s.mode[npc] = uint8_t(Mode::Finished);
    ask(sim,npc,uint8_t(CauseFinished | held));
    return;
    }
  if(s.deferred[npc]!=0 && act->minEnd!=NeverSimTime && s.now>=act->minEnd) {
    const uint8_t held = s.deferred[npc];
    s.deferred[npc] = 0;
    ask(sim,npc,held);
    }
  scheduleActivity(sim,npc);
  }

size_t buildBatchInPlace(Sim& sim) {
  auto& s = sim.s;
  auto& b = s.batch;
  auto& cache = sim.sameSecCache;
  b.clear();
  b.stride = dec(sim).menu;
  const size_t nNeeds = needCount(*sim.world);
  const bool trackCache = nNeeds<=8;
  if(trackCache) {
    if(cache.at!=s.now || cache.needWidth!=nNeeds) {
      cache.clear();
      cache.at        = s.now;
      cache.needWidth = nNeeds;
      }
    if(cache.slotOf.size()<s.place.size())
      cache.slotOf.resize(s.place.size(),NoNpc);
    } else if(cache.at!=-1) {
    cache.clear();
    }
  thread_local std::vector<uint32_t> asked;
  asked.swap(s.asked);
  s.asked.clear();
  std::sort(asked.begin(),asked.end());
  RowNeedMemo memo;
  for(auto npc:asked) {
    const uint8_t cause = s.want[npc];
    s.want[npc] = 0;
    if(cause==0)
      continue;
    // A guard whose post is in force does not decide, whatever it did (a chosen activity may end in the seconds
    // between the post's start and its state's): back to the routine.
    if(hold(sim,npc)==Hold::Post) {
      cache.invalidate(npc);
      routine(sim,npc);
      continue;
      }
    b.npc.push_back(npc);
    b.cause.push_back(cause);
    buildRow(sim,npc,b,memo);
    // A decision in a free entry already sees the forecast of the next anchor run: no second ask for it.
    if(memo.forecastRun>=0)
      s.forecastFor[npc] = toSimTime(memo.forecastRun);
    const size_t row = b.npc.size()-1, K = b.stride;
    uint32_t allowed = 0;
    size_t soleIdx = 0;
    uint32_t socialMask = 0;
    if(socialEnabled(sim))
      socialMask = (1u<<30) | (hold(sim,npc)==Hold::Anchor ? 1u<<29 : 0u);
    for(size_t j=0; j<b.count[row]; ++j)
      if(b.mask[row*K+j]) {
        ++allowed;
        soleIdx = j;
        const auto& option = b.menu[row*K+j];
        if(option.type==OptionType::Social)
          socialMask |= 1u<<uint8_t(option.socialAction);
        }
    emit(sim,EventKind::DecisionRequested,npc,cause,b.count[row],allowed,socialMask);
    ++s.decisions;
    if(allowed>1)
      continue;
    const Option sole = allowed==1 ? b.menu[row*K+soleIdx] : Option{};
    if(npc==sim.traceBuyer)
      for(auto& r:sim.sellerObservations)
        if(r.menu==sim.buyerMenu && r.choice<0) {
          r.choice = int(soleIdx);
          r.automatic = true;
          r.selected = sole;
          }
    // Only one option is allowed: the core answers itself.
    b.npc.pop_back();
    b.cause.pop_back();
    b.count.pop_back();
    b.menu.resize(row*K);
    b.mask.resize(row*K);
    cache.invalidate(npc);
    if(allowed==1 && sole.type==OptionType::Social) {
      emit(sim,EventKind::ActionChosen,npc,uint8_t(Chooser::Routine),uint32_t(NoKind)-1u,sole.point,uint32_t(sole.socialAction));
      if(sole.socialAction!=SocialAction::RespondAccept && sole.socialAction!=SocialAction::RespondDecline &&
         modeOf(s,npc)==Mode::Chosen)
        stopChosen(sim,npc,FinishReason::Switched);
      applySocialChoice(sim,npc,sole,cause);
      decided(sim,npc);
      s.lastDecisionAt[npc] = toSimTime(s.now);
      continue;
      }
    emit(sim,EventKind::ActionChosen,npc,uint8_t(Chooser::Routine),NoKind,NoPoint,NoObject);
    routine(sim,npc);
    decided(sim,npc);
    s.lastDecisionAt[npc] = toSimTime(s.now);
    }
  asked.clear();
  return b.size();
  }

size_t buildBatch(Sim& sim, DecisionBatch& out) {
  buildBatchInPlace(sim);
  out = sim.s.batch;
  return out.size();
  }

void applyChoices(Sim& sim, std::span<const Choice> choices) {
  auto& s = sim.s;
  auto& b = s.batch;
  const size_t K = b.stride;
  if(choices.size()!=b.size())
    throw std::logic_error("society core: "+std::to_string(choices.size())+" choices for a batch of "+
                           std::to_string(b.size())+" rows");
  for(size_t r=0; r<choices.size(); ++r) {
    const auto& c = choices[r];
    if(c.npc!=b.npc[r])
      throw std::logic_error("society core: choice "+std::to_string(r)+" is for another NPC than its row");
    if(c.option>=b.count[r] || b.mask[r*K+c.option]==0) {
      const std::string who = isGuest(sim,c.npc) ? ("guest#"+std::to_string(c.npc)) : sim.world->npcs.key[c.npc];
      throw std::logic_error("society core: the choice of "+who+", option "+
                             std::to_string(c.option)+", is out of its mask");
      }
    }
  thread_local DecisionBatch rows;
  rows.clear();
  std::swap(rows,b);
  b.stride = K;
  const auto apply = [&](size_t r) {
    const uint32_t npc = rows.npc[r];
    const auto& o = rows.menu[r*K+choices[r].option];
    if(npc==sim.traceBuyer)
      for(auto& seller:sim.sellerObservations)
        if(seller.menu==sim.buyerMenu && seller.choice<0) {
          seller.choice = choices[r].option;
          seller.selected = o;
          }
    const uint32_t evA = o.type==OptionType::Social ? uint32_t(NoKind)-1u : uint32_t(o.kind);
    const uint32_t evC = o.type==OptionType::Social ? uint32_t(o.socialAction) : o.object;
    emit(sim,EventKind::ActionChosen,npc,uint8_t(choices[r].by),evA,o.point,evC);
    if(o.type==OptionType::Routine) {
      sim.sameSecCache.invalidate(npc);
      routine(sim,npc);
      return;
      }
    if(o.type==OptionType::Social) {
      sim.sameSecCache.invalidate(npc);
      if(o.socialAction!=SocialAction::RespondAccept && o.socialAction!=SocialAction::RespondDecline &&
         modeOf(s,npc)==Mode::Chosen)
        stopChosen(sim,npc,FinishReason::Switched);
      applySocialChoice(sim,npc,o,rows.cause[r]);
      return;
      }
    const auto mode = modeOf(s,npc);
    const auto* act = mode==Mode::Chosen ? chosenActivity(s,npc) : nullptr;
    const bool same = act!=nullptr && OptionType(act->type)==o.type && act->kind==o.kind &&
                      act->point==o.point && act->object==o.object;
    if(same) {
      sim.sameSecCache.invalidate(npc);
      return;
      }
    // A place taken since the menu was made (by an earlier row of this batch): a chosen activity goes on; otherwise
    // the NPC is asked again at this second, with the menu as it is now.
    const uint32_t own = s.routineTarget[npc]==targetOf(o.type,o.object,o.point) ? 1u : 0u;
    // An earlier buyer in this batch can also have taken the last ingredient.
    if(uint32_t(holders(s,o.type,o.object,o.point))-own>=sim.world->config.objectKinds.capacity[o.kind] ||
       (o.kind==sim.hearthKind && !sim.cooking.empty() && !canCook(sim,npc,o.point,o.travel))) {
      emit(sim,EventKind::ActionFailed,npc,uint8_t(FailReason::Taken),o.kind,o.point,o.object);
      if(mode!=Mode::Chosen)
        ask(sim,npc,rows.cause[r]);
      return;
      }
    sim.sameSecCache.invalidate(npc);
    if(mode==Mode::Chosen)
      stopChosen(sim,npc,FinishReason::Switched);
    startChosen(sim,npc,o);
    };
  for(size_t r=0; r<choices.size(); ++r) {
    apply(r);
    decided(sim,rows.npc[r]);
    s.lastDecisionAt[rows.npc[r]] = toSimTime(s.now);
    }
  rows.clear();
  if(rows.menu.capacity()>4096*MenuSize)
    rows = DecisionBatch{};
  }

}

// --- Policies -----------------------------------------------------------------------------------------------------

double drive(const World& w, std::span<const double> h) {
  const auto& d = w.config.decisions;
  double sum = 0;
  for(size_t k=0; k<h.size(); ++k) {
    const double x = std::abs(1.0-h[k]);
    double p = 0;
    if(d.n==4) {
      const double x2 = x*x;
      p = x2*x2;
      } else {
      p = std::pow(x,d.n);
      }
    const double term = d.weight[k]*p;
    sum += term;
    }
  return d.m==2 ? std::sqrt(sum) : std::pow(sum,1.0/d.m);
  }

namespace {

template<size_t StaticN>
inline void runRatesN(const double* rates, Time dt, double* h, size_t dynN) {
  if(dt<=0)
    return;
  const size_t n = StaticN!=0 ? StaticN : dynN;
  const double dtf = double(dt);
  for(size_t k=0; k<n; ++k) {
    const double change = rates[k]*dtf;
    const double v      = h[k]+change;
    h[k] = std::clamp(v,0.0,1.0);
    }
  }

template<size_t StaticN>
inline void runWalkN(const double* decay, Time dt, double* h, size_t dynN) {
  if(dt<=0)
    return;
  const size_t n = StaticN!=0 ? StaticN : dynN;
  const double dtf = double(dt);
  for(size_t k=0; k<n; ++k) {
    const double change = (-decay[k])*dtf;
    const double v      = h[k]+change;
    h[k] = std::clamp(v,0.0,1.0);
    }
  }

template<size_t StaticN>
inline void runStandingN(const World& w, const double* decay, uint16_t state, Time dt, double* h, size_t dynN) {
  if(dt<=0)
    return;
  const size_t n = StaticN!=0 ? StaticN : dynN;
  const auto& c   = w.config;
  const auto  row = state==NoState ? NoState : w.stateRow[state];
  const double dtf = double(dt);
  if(row==NoState) {
    for(size_t k=0; k<n; ++k) {
      const double change = (-decay[k])*dtf;
      const double v      = h[k]+change;
      h[k] = std::clamp(v,0.0,1.0);
      }
    return;
    }
  const bool asleep = c.states.asleep[row]!=0;
  const double* fillRow = c.states.fill.data()+size_t(row)*n;
  const uint8_t* awakeOnly = c.needs.awakeOnly.data();
  for(size_t k=0; k<n; ++k) {
    double rate = asleep && awakeOnly[k] ? 0.0 : -decay[k];
    rate += fillRow[k];
    const double change = rate*dtf;
    const double v      = h[k]+change;
    h[k] = std::clamp(v,0.0,1.0);
    }
  }

template<size_t StaticN>
inline double aheadDriveN(const Config::Decisions& d, const double* x, const double* under,
                          bool hasUnder, bool fastNM, size_t dynN) {
  const size_t n = StaticN!=0 ? StaticN : dynN;
  const double* weights = d.weight.data();
  double sum = 0.0;
  if(fastNM) {
    for(size_t k=0; k<n; ++k) {
      const double hk = hasUnder ? std::clamp(x[k]+under[k],0.0,1.0) : x[k];
      const double dx = std::abs(1.0-hk);
      const double x2 = dx*dx;
      const double p  = x2*x2;
      const double term = weights[k]*p;
      sum += term;
      }
    return std::sqrt(sum);
    }
  for(size_t k=0; k<n; ++k) {
    const double hk = hasUnder ? std::clamp(x[k]+under[k],0.0,1.0) : x[k];
    const double dx = std::abs(1.0-hk);
    const double p  = d.n==4 ? ((dx*dx)*(dx*dx)) : std::pow(dx,d.n);
    const double term = weights[k]*p;
    sum += term;
    }
  return d.m==2 ? std::sqrt(sum) : std::pow(sum,1.0/d.m);
  }

template<size_t StaticN>
void teacherScoresImpl(const Sim& sim, const DecisionBatch& b, std::span<float> scores, size_t dynN,
                       SameSecondCache* mutCache) {
  const auto& w = *sim.world;
  const auto& s = sim.s;
  const auto& d = w.config.decisions;
  const size_t K = b.stride;
  const size_t n = StaticN!=0 ? StaticN : dynN;
  const bool fastNM = (d.n==4.0 && d.m==2.0);
  double nowBuf[8], hBuf[8], decayBuf[8], underBuf[8], seenBuf[8], routineRateBuf[8], afterWalkBuf[8];
  thread_local std::vector<double> nowVec, hVec, decayVec, underVec, seenVec, routineRateVec, afterWalkVec;
  double *nowTmp, *h, *decayTmp, *underTmp, *seen, *routineRateTmp, *afterWalkTmp;
  if constexpr(StaticN!=0 && StaticN<=8) {
    nowTmp = nowBuf; h = hBuf; decayTmp = decayBuf; underTmp = underBuf;
    seen = seenBuf; routineRateTmp = routineRateBuf; afterWalkTmp = afterWalkBuf;
    } else if(n<=8) {
    nowTmp = nowBuf; h = hBuf; decayTmp = decayBuf; underTmp = underBuf;
    seen = seenBuf; routineRateTmp = routineRateBuf; afterWalkTmp = afterWalkBuf;
    } else {
    nowVec.resize(n); hVec.resize(n); decayVec.resize(n); underVec.resize(n);
    seenVec.resize(n); routineRateVec.resize(n); afterWalkVec.resize(n);
    nowTmp = nowVec.data(); h = hVec.data(); decayTmp = decayVec.data(); underTmp = underVec.data();
    seen = seenVec.data(); routineRateTmp = routineRateVec.data(); afterWalkTmp = afterWalkVec.data();
    }
  const SameSecondCache* readCache = mutCache ? mutCache : &sim.sameSecCache;
  const bool cacheActive = n<=8 && readCache->at==s.now && readCache->needWidth==n;
  SameSecondCache::ScoreItem optMemo[MenuSize];

  for(size_t r=0; r<b.size(); ++r) {
    const uint32_t npc = b.npc[r];
    const auto held = Society::detail::hold(sim,npc);
    const uint8_t nFlags = uint8_t(s.flags[npc] & (NeedInactive | NeedMoving));
    uint32_t cSlot = (cacheActive && npc<readCache->slotOf.size()) ? readCache->slotOf[npc] : NoNpc;
    if(cSlot!=NoNpc) {
      const auto& ce = readCache->entries[cSlot];
      if(ce.needSince!=s.needSince[npc] || ce.needState!=s.needState[npc] ||
         ce.entry!=s.entry[npc] || ce.flags!=nFlags || ce.held!=uint8_t(held))
        cSlot = NoNpc;
      }

    const double *now, *decay, *under;
    bool hasUnder = false;
    if(cSlot!=NoNpc) {
      const auto& ce = readCache->entries[cSlot];
      now      = ce.now;
      decay    = ce.decay;
      under    = ce.under;
      hasUnder = ce.hasUnder!=0;
      } else {
      const bool inactive = (nFlags & NeedInactive)!=0;
      const bool nMoving  = (nFlags & NeedMoving)!=0;
      const uint16_t nState = s.needState[npc];
      const Time nSince = s.needSince[npc];
      const size_t baseIdx = size_t(npc)*n;
      for(size_t k=0; k<n; ++k) {
        const double dk = needDecay(sim,npc,k);
        decayTmp[k] = dk;
        const double rk = inactive ? 0.0 : needRate(w,k,dk,nState,nMoving);
        nowTmp[k]   = needLevelAt(s.needLevel[baseIdx+k],rk,nSince,s.now);
        }
      // Foresight: in a free entry, a need that would be critical in the next anchor run counts at its forecast low,
      // so what fills it now is worth what it saves there.
      if(held==Society::detail::Hold::Free) {
        const Time fr = Society::detail::forecastWith(sim,npc,{nowTmp,n},{decayTmp,n},{underTmp,n});
        hasUnder = fr>=0;
        } else {
        for(size_t k=0; k<n; ++k)
          underTmp[k] = 0.0;
        }
      now   = nowTmp;
      decay = decayTmp;
      under = underTmp;
      }

    const auto mode = Mode(s.mode[npc]);
    const auto* act = mode==Mode::Chosen ? chosenActivity(s,npc) : nullptr;
    const bool anchored = held==Society::detail::Hold::Anchor;
    const auto& r0 = b.menu[r*K];
    const double *routineRate, *afterWalk;
    bool   fixedWalk = false;
    double base      = 0.0;
    bool   canMemoEntry = false;

    if(cSlot!=NoNpc && readCache->entries[cSlot].routineReady &&
       readCache->entries[cSlot].r0State==r0.state && readCache->entries[cSlot].r0Travel==r0.travel) {
      const auto& ce = readCache->entries[cSlot];
      routineRate  = ce.routineRate;
      afterWalk    = ce.afterWalk;
      fixedWalk    = ce.fixedWalk!=0;
      base         = ce.base;
      canMemoEntry = true;
      } else {
      // The routine's state as it is done at its point: into bed is asleep there (FollowStates).
      uint16_t routineState = r0.state;
      if(routineState!=NoState && w.followState[routineState]!=NoState)
        routineState = w.followState[routineState];
      double* rrDst = (mutCache && cSlot!=NoNpc) ? mutCache->entries[cSlot].routineRate : routineRateTmp;
      double* awDst = (mutCache && cSlot!=NoNpc) ? mutCache->entries[cSlot].afterWalk   : afterWalkTmp;
      for(size_t k=0; k<n; ++k)
        rrDst[k] = needRate(w,k,decay[k],routineState,false);
      // Precompute post-walk state once when r0.travel <= d.horizon (every span >= d.horizon walks the full r0.travel).
      fixedWalk = r0.travel<=d.horizon;
      if(fixedWalk) {
        for(size_t k=0; k<n; ++k)
          awDst[k] = now[k];
        runWalkN<StaticN>(decay,r0.travel,awDst,n);
        for(size_t k=0; k<n; ++k)
          seen[k] = awDst[k];
        runRatesN<StaticN>(rrDst,d.horizon-r0.travel,seen,n);
        } else {
        for(size_t k=0; k<n; ++k)
          seen[k] = now[k];
        const Time walkT = std::min(r0.travel,d.horizon);
        runWalkN<StaticN>(decay,walkT,seen,n);
        runRatesN<StaticN>(rrDst,d.horizon-walkT,seen,n);
        }
      base        = aheadDriveN<StaticN>(d,seen,under,hasUnder,fastNM,n);
      routineRate = rrDst;
      afterWalk   = awDst;
      if(mutCache && cSlot!=NoNpc) {
        auto& ce = mutCache->entries[cSlot];
        ce.r0State      = r0.state;
        ce.r0Travel     = r0.travel;
        ce.fixedWalk    = fixedWalk ? 1u : 0u;
        ce.base         = base;
        ce.scoreHead    = NoNpc;
        ce.routineReady = 1u;
        canMemoEntry    = true;
        }
      }

    // The drive after `span` seconds of the routine: its walk, then its state.
    const auto routineOver = [&](Time span) {
      if(fixedWalk) {
        for(size_t k=0; k<n; ++k)
          seen[k] = afterWalk[k];
        runRatesN<StaticN>(routineRate,span-r0.travel,seen,n);
        } else {
        for(size_t k=0; k<n; ++k)
          seen[k] = now[k];
        const Time walkT = std::min(r0.travel,span);
        runWalkN<StaticN>(decay,walkT,seen,n);
        runRatesN<StaticN>(routineRate,span-walkT,seen,n);
        }
      return aheadDriveN<StaticN>(d,seen,under,hasUnder,fastNM,n);
      };
    Time   lastSpan  = d.horizon;
    double lastRBase = base;
    size_t optMemoCount = 0;
    const size_t cnt = b.count[r];
    const Option* menuRow = b.menu.data()+r*K;
    const uint8_t* maskRow = b.mask.data()+r*K;
    float* scoreRow = scores.data()+r*K;
    // Social incentives and object scores use different scales. Give an
    // urgent need priority over discretionary trades and repeated proposals.
    const auto urgency = [&](uint16_t state, Time travel) {
      if(!socialEnabled(sim) || state==NoState)
        return 0.0;
      double priority = 0.0;
      for(size_t k=0; k<n; ++k) {
        if(!Society::detail::fills(w,state,k))
          continue;
        const double low = w.config.needs.low[k];
        const double critical = w.config.needs.critical[k];
        if(!anchored && hasUnder && under[k]<0 && now[k]<0.85)
          priority = std::max(priority,1.4*(1.0-now[k]));
        if(now[k]<=critical)
          priority = std::max(priority,4.0+critical-now[k]);
        else if(now[k]<(low+critical)*0.5)
          priority = std::max(priority,(low+critical-2*now[k])/(low-critical));
        }
      return priority/(1.0+double(travel)/3600.0);
      };
    const size_t socialNeed = socialEnabled(sim) ? detail::cachedNeedIndex(w,w.socialIdx.needSocial,"social") : n;
    const int talk = socialNeed<n ? detail::cachedTraitScale(w,npc,w.socialIdx.scaleTalk,"talk")-w.config.middle : 0;
    const auto plan = detail::householdPlan(sim,npc);
    // Use only the resident's schedule, own reserve and offers already in the menu.
    const auto foodNeed = w.socialIdx.needFood;
    const auto* energy = (sim.planMeals || sim.planLoad) && npc<s.energy.size() && foodNeed<n ?
                         &s.energy[npc] : nullptr;
    double mealValue = 0.0, finishShift = 0.0, conserve = 0.0;
    if(energy && now[foodNeed]>w.config.needs.critical[foodNeed]) {
      const auto reserve = energy->reserve;
      if(!anchored) {
        if(sim.planMeals) {
          // Budget one hour of physical work or the interval to the end of imminent duty.
          Time budget = 3600*205;
          detail::AnchorRun run;
          if(detail::nextAnchorRun(sim,npc,run) && run.begin-s.now<=3600)
            budget = (run.begin-s.now)*160+(run.end-run.begin)*110;
          if(reserve<budget || (energy->depletion() && reserve<=2400*Energy::Scale))
            mealValue = 1.0;
          }
        if(sim.planLoad && energy->depletion() && now[foodNeed]>w.config.needs.low[foodNeed] &&
           !s.social.privateJobs.count(npc))
          conserve = double(energy->depletion())/7.0;
        } else if(sim.planLoad && !energy->depletion() && reserve>2400*Energy::Scale &&
                  now[foodNeed]<=w.config.needs.low[foodNeed] &&
                  now[foodNeed]-1800*decay[foodNeed]>w.config.needs.critical[foodNeed] &&
                  isOnDutyShift(sim,npc,s.now) && !isOnDutyShift(sim,npc,s.now+1800)) {
        finishShift = 0.5;
        }
      }
    const double routinePriority = finishShift+urgency(r0.state==NoState || w.followState[r0.state]==NoState ?
                                            r0.state : w.followState[r0.state],r0.travel);
    for(size_t j=0; j<K; ++j) {
      auto& out = scoreRow[j];
      out = -std::numeric_limits<float>::infinity();
      if(j>=cnt || !maskRow[j])
        continue;
      const auto& o = menuRow[j];
      if(o.type==OptionType::Routine) {
        out = float(plan.adjust(o)+routinePriority+(mode!=Mode::Chosen ? d.inertia : 0.0));
        continue;
        }
      if(o.type==OptionType::Social) {
        const bool restores = o.socialAction==SocialAction::TradeBuyMeal ||
                              o.socialAction==SocialAction::Chat || o.socialAction==SocialAction::JoinChat;
        const auto proposal = o.socialAction==SocialAction::RespondAccept ? sim.s.social.proposals.find(npc) :
                              sim.s.social.proposals.end();
        const bool offeredWork = proposal!=sim.s.social.proposals.end() &&
                                 proposal->second.action==SocialAction::TaskDelegate;
        double meal = 0.0;
        if(mealValue && o.socialAction==SocialAction::TradeBuyMeal) {
          const auto funds = s.social.mealFunds(npc);
          if(funds>=-o.goldDelta)
            meal = mealValue/(1.0+double(o.travel)/3600.0-double(o.goldDelta)/std::max(1,int(funds)));
          }
        out = float(meal+plan.adjust(o,offeredWork)+detail::scoreSocialOption(sim,npc,o,now,n,decay)+(restores ? urgency(o.state,o.travel) : 0.0));
        continue;
        }
      const bool current = act!=nullptr && OptionType(act->type)==o.type && act->kind==o.kind &&
                           act->point==o.point && act->object==o.object;
      double baseScore = 0.0;
      bool found = false;
      if(canMemoEntry) {
        for(uint32_t ci=readCache->entries[cSlot].scoreHead; ci!=NoNpc; ) {
          const auto& chunk = readCache->scoreChunks[ci];
          for(uint32_t m=0; m<chunk.count; ++m) {
            const auto& it = chunk.items[m];
            if(it.kind==o.kind && it.travel==o.travel && it.back==o.back && it.state==o.state) {
              baseScore = it.baseScore;
              found = true;
              break;
              }
            }
          if(found)
            break;
          ci = chunk.next;
          }
        }
      if(!found && optMemoCount>0) {
        for(size_t m=0; m<optMemoCount; ++m) {
          const auto& it = optMemo[m];
          if(it.kind==o.kind && it.travel==o.travel && it.back==o.back && it.state==o.state) {
            baseScore = it.baseScore;
            found = true;
            break;
            }
          }
        }
      if(!found) {
        // The walk, the activity, then the routine as the routine option itself goes — the walk back to its point (only
        // decay; the rest of the window when longer), then its state — over the window: at least the walk and an hour
        // of the activity, so a far place gets its due; against the routine over the same window.
        for(size_t k=0; k<n; ++k)
          h[k] = now[k];
        runWalkN<StaticN>(decay,o.travel,h,n);
        bool full = false;
        const Time dur  = Society::detail::durationWith(sim,o.kind,o.state,h,decay,n,anchored,full);
        const bool gather = w.config.social.strictEconomy && o.state!=NoState && o.state==w.forageState;
        const Time span = std::max(d.horizon,o.travel+(gather ? dur : std::min(dur,d.horizon)));
        const Time actT = std::min(dur,span-o.travel);
        runStandingN<StaticN>(w,decay,o.state,actT,h,n);
        if(gather) {
          const auto food = w.socialIdx.needFood;
          if(food<n)
            h[food] = std::min(1.0,std::max(0.0,now[food]-decay[food]*double(o.travel+actT))+0.75);
          }
        const Time rest = span-o.travel-actT;
        const Time back = std::min(o.back,rest);
        runWalkN<StaticN>(decay,back,h,n);
        runRatesN<StaticN>(routineRate,rest-back,h,n);
        double rBase;
        if(span==d.horizon) {
          rBase = base;
          } else if(span==lastSpan) {
          rBase = lastRBase;
          } else {
          rBase = routineOver(span);
          lastSpan = span;
          lastRBase = rBase;
          }
        baseScore = rBase-aheadDriveN<StaticN>(d,h,under,hasUnder,fastNM,n);
        baseScore -= d.travelCost*double(o.travel);
        if(mutCache && canMemoEntry) {
          auto& ce = mutCache->entries[cSlot];
          if(ce.scoreHead==NoNpc || mutCache->scoreChunks[ce.scoreHead].count==SameSecondCache::ScoreChunk::Cap) {
            const uint32_t newIdx = uint32_t(mutCache->scoreChunks.size());
            auto& ch = mutCache->scoreChunks.emplace_back();
            ch.next = ce.scoreHead;
            ce.scoreHead = newIdx;
            }
          auto& ch = mutCache->scoreChunks[ce.scoreHead];
          ch.items[ch.count++] = {o.travel,o.back,baseScore,o.kind,o.state};
          } else if(optMemoCount<MenuSize) {
          optMemo[optMemoCount++] = {o.travel,o.back,baseScore,o.kind,o.state};
          }
        }
      double score = baseScore+urgency(o.state,o.travel);
      if(mealValue && detail::consumesMeal(w,o.kind))
        score += mealValue/(1.0+double(o.travel)/3600.0);
      if(conserve && !current && o.state<w.socialIdx.stateIsFoodProd.size() && w.socialIdx.stateIsFoodProd[o.state])
        score -= conserve;
      // A talkative resident also seeks company at shared gathering places.
      if(talk!=0 && detail::fills(w,o.state,socialNeed))
        score += 0.25*double(talk)*(1.0-now[socialNeed]);
      if(socialEnabled(sim) && current && w.stateRow[o.state]!=NoState &&
         w.config.states.asleep[w.stateRow[o.state]] && !anchored)
        score += 1.0;
      if(w.config.social.strictEconomy && o.state<w.socialIdx.stateIsFoodProd.size() &&
         w.socialIdx.stateIsFoodProd[o.state] &&
         (sim.s.social.foodCargo[npc]==0 || (sim.fieldShift && sim.s.social.privateJobs.count(npc)))) {
        const auto& ss = sim.s.social;
        const auto role = SocialRole(ss.socialRole[npc]);
        if(role!=SocialRole::Merchant && role!=SocialRole::Innkeeper)
          score += ss.privateJobs.count(npc) ? 2.5 : homeGrower(sim,npc) ? 1.0 : 0.08*detail::bestSupplyBid(sim,npc,false);
        }
      if(plan.enabled && plan.work>0) {
        const auto work = detail::cachedNeedIndex(w,w.socialIdx.needWork,"work");
        score += plan.adjust(o,work<n && detail::fills(w,o.state,work));
        }
      if(o.kind==sim.hearthKind && !sim.cooking.empty()) {
        // Value future food against the grower's remembered sale bid.
        const double hunger = 1.0-now[w.socialIdx.needFood];
        score += 1.35*hunger*hunger-0.08*detail::bestSupplyBid(sim,npc,false);
        }
      if(socialEnabled(sim) && w.config.objectKinds.id[o.kind]=="forage")
        score -= 0.35;
      if(socialEnabled(sim) && w.config.objectKinds.id[o.kind]=="sleep_ground")
        score -= 0.25; // Prefer a bed within walking distance.
      if(current)
        score += d.inertia;
      out = float(score);
      }
    }
  }

}

void teacherScores(const Sim& sim, const DecisionBatch& b, std::span<float> scores) {
  const size_t n = needCount(*sim.world);
  if(scores.size()<b.size()*b.stride)
    throw std::invalid_argument("society core: the teacher's scores need [rows × K] slots");
  if(n==7)
    teacherScoresImpl<7>(sim,b,scores,7,nullptr);
  else
    teacherScoresImpl<0>(sim,b,scores,n,nullptr);
  }

void teacher(Sim& sim, const DecisionBatch& b, std::vector<Choice>& out) {
  const auto& d = sim.world->config.decisions;
  const size_t K = b.stride;
  const size_t n = needCount(*sim.world);
  thread_local std::vector<float> scores;
  scores.assign(b.size()*K,0.f);
  if(n==7)
    teacherScoresImpl<7>(sim,b,scores,7,&sim.sameSecCache);
  else
    teacherScoresImpl<0>(sim,b,scores,n,&sim.sameSecCache);
  out.clear();
  out.reserve(b.size());
  const size_t maxTop = std::max<size_t>(1,d.top);
  thread_local std::vector<uint16_t> order;
  for(size_t r=0; r<b.size(); ++r) {
    const float* sc = scores.data()+r*K;
    const uint8_t* maskRow = b.mask.data()+r*K;
    const uint16_t cnt = b.count[r];
    uint16_t bestStack[8];
    const uint16_t* topIdx = nullptr;
    size_t top = 0;
    if(maxTop<=8) {
      size_t bestCount = 0;
      for(uint16_t j=0; j<cnt; ++j) {
        if(!maskRow[j])
          continue;
        const float sj = sc[j];
        if(bestCount==maxTop && !(sj>sc[bestStack[maxTop-1]]))
          continue;
        size_t pos = bestCount<maxTop ? bestCount++ : maxTop-1;
        while(pos>0 && sj>sc[bestStack[pos-1]]) {
          bestStack[pos] = bestStack[pos-1];
          --pos;
          }
        bestStack[pos] = j;
        }
      top = std::min<size_t>(d.top,bestCount);
      topIdx = bestStack;
      } else {
      order.clear();
      for(uint16_t j=0; j<cnt; ++j)
        if(maskRow[j])
          order.push_back(j);
      std::stable_sort(order.begin(),order.end(),[&](uint16_t x, uint16_t y) { return sc[x]>sc[y]; });
      top = std::min<size_t>(d.top,order.size());
      topIdx = order.data();
      }
    if(top==0)
      throw std::invalid_argument("society core: no legal choice for the teacher");
    uint16_t pick = topIdx[0];
    if(d.temperature>0 && top>1) {
      double weight[MenuSize] = {}, sum = 0;
      const double s0 = double(sc[topIdx[0]]);
      for(size_t i=0; i<top; ++i) {
        weight[i] = std::exp((double(sc[topIdx[i]])-s0)/d.temperature);
        sum += weight[i];
        }
      double u = sim.s.rng.unit()*sum;
      for(size_t i=0; i<top; ++i) {
        pick = topIdx[i];
        if(u<weight[i])
          break;
        u -= weight[i];
        }
      }
    out.push_back({b.npc[r],pick,Chooser::Teacher});
    }
  }

void randomPolicy(Sim& sim, const DecisionBatch& b, std::vector<Choice>& out) {
  const size_t K = b.stride;
  out.clear();
  for(size_t r=0; r<b.size(); ++r) {
    uint16_t allowed = 0;
    for(size_t j=0; j<b.count[r]; ++j)
      allowed = uint16_t(allowed+b.mask[r*K+j]);
    auto k = uint16_t(sim.s.rng.unit()*double(allowed));
    uint16_t pick = 0;
    for(uint16_t j=0; j<b.count[r]; ++j)
      if(b.mask[r*K+j] && k--==0) {
        pick = j;
        break;
        }
    out.push_back({b.npc[r],pick,Chooser::Random});
    }
  }

}
