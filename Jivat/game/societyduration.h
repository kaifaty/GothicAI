#pragma once

#include "society/journal.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace Society {

struct ShiftSeconds {
  Time required = 0;
  Time covered  = 0;
  Time vacant   = 0;

  void add(const ShiftSeconds& interval) {
    required += interval.required;
    covered += interval.covered;
    vacant += interval.vacant;
    }
  };

struct DutySeconds {
  Time demand=0, attended=0;
  Time sleep=0, hunger=0, noRoute=0, travel=0, other=0;
  Time onShiftTravel=0, onShiftHunger=0;
  };

// Sample the left endpoint of each five-minute interval after decisions.
struct DayDurations : ShiftSeconds {
  explicit DayDurations(const Sim& sim)
    : hungry(sim.world->npcs.size()), worked(hungry.size()), gathered(hungry.size()), posts(sim.s.social.dutyGroups.size()),
      duty(posts.size()), roster(sim.s.social.dutyGroups), explicitMembers(posts.size()) {
    if(sim.traceMarket)
      criticalSeconds.resize(needCount(*sim.world));
    if(sim.hearthKind!=NoKind)
      hungryCargo.resize(hungry.size());
    const auto& w = *sim.world;
    for(size_t g=0; g<posts.size(); ++g) {
      const auto& group = roster[g];
      for(uint8_t i=0; i<group.memberCount; ++i) {
        const auto npc = group.members[i];
        for(auto k=w.npcs.routineBegin[npc]; k<w.npcs.routineBegin[npc+1]; ++k)
          if(w.routines.point[k]!=NoPoint && w.statePost[w.routines.state[k]]) {
            ++explicitMembers[g];
            break;
            }
        }
      }
    }

  Time workSec = 0, forageSec = 0;
  uint32_t workers = 0;
  std::vector<int64_t> criticalSeconds;
  std::vector<Time> hungry, hungryCargo;
  std::vector<Time> worked, gathered;
  std::vector<ShiftSeconds> posts;
  std::vector<DutySeconds> duty;
  // Resignation changes attendance, never the original service requirement.
  std::vector<DutyGroup> roster;
  std::vector<unsigned> explicitMembers;

  void reset() {
    required = covered = vacant = workSec = forageSec = 0;
    workers = 0;
    std::fill(criticalSeconds.begin(),criticalSeconds.end(),0);
    std::fill(worked.begin(),worked.end(),0);
    std::fill(gathered.begin(),gathered.end(),0);
    std::fill(hungryCargo.begin(),hungryCargo.end(),0);
    std::fill(hungry.begin(),hungry.end(),0);
    std::fill(posts.begin(),posts.end(),ShiftSeconds{});
    std::fill(duty.begin(),duty.end(),DutySeconds{});
    }

  uint32_t sample(const Sim& sim) {
    uint32_t first = NoNpc;
    const auto& w = *sim.world;
    const auto& s = sim.s;
    const auto food = w.socialIdx.needFood;
    const auto work = w.socialIdx.needWork;
    const auto fillsWork = [&](uint16_t state) {
      const auto row = w.stateRow[state];
      return work<needCount(w) && row!=NoState && w.config.states.fill[size_t(row)*needCount(w)+work]>0;
      };
    for(uint32_t npc=0; npc<w.npcs.size(); ++npc) {
      if(!w.npcs.person[npc] || !w.npcNeeds[npc] || (s.flags[npc] & (Dead|Absent)))
        continue;
      for(size_t k=0; k<criticalSeconds.size(); ++k)
        if(needLevel(sim,npc,k)<=w.config.needs.critical[k])
          criticalSeconds[k] += Marks::Period;
      if(food<needCount(w) && needLevel(sim,npc,food)<=w.config.needs.critical[food]) {
        hungry[npc] += Marks::Period;
        if(!hungryCargo.empty() && s.social.foodCargo[npc] && !s.social.hasRation(npc))
          hungryCargo[npc] += Marks::Period;
        if(first==NoNpc)
          first = npc;
        }
      const auto state = s.state[npc];
      if(state==NoState || (s.flags[npc] & Moving))
        continue;
      if(state==w.forageState) {
        forageSec += Marks::Period;
        gathered[npc] += Marks::Period;
        }
      else if(fillsWork(state)) {
        workSec += Marks::Period;
        if(!worked[npc])
          ++workers;
        worked[npc] += Marks::Period;
        }
      }

    const auto minute = (s.now%DaySeconds)/60;
    const auto workWindow = [&](uint32_t k) {
      if(w.routines.point[k]==NoPoint || !fillsWork(w.routines.state[k]))
        return false;
      const auto start = w.routines.start[k], end = w.routines.end[k];
      // Equal endpoints count as a full day, as in duty group creation.
      return start<end ? start<=minute && minute<end : start<=minute || minute<end;
      };
    for(size_t g=0; g<s.social.dutyGroups.size(); ++g) {
      const auto& group = s.social.dutyGroups[g];
      auto& row = duty[g];
      // An explicit post remains continuous even in a mixed group. Otherwise take
      // the union of authored work windows, including windows of absent members.
      const bool continuous = explicitMembers[g]!=0;
      bool open = continuous;
      for(uint8_t i=0; !open && i<roster[g].memberCount; ++i) {
        const auto npc = roster[g].members[i];
        for(auto k=w.npcs.routineBegin[npc]; k<w.npcs.routineBegin[npc+1]; ++k)
          if(workWindow(k)) {
            open = true;
            break;
            }
        }
      const Time demand = group.minActive;
      Time scheduled = 0, working = 0, attending = 0;
      Time asleep = 0, hungryNow = 0, disconnected = 0, travelling = 0;
      for(uint8_t i=0; i<group.memberCount; ++i) {
        const auto npc = group.members[i];
        if((s.flags[npc] & (Dead|Absent)) || !isOnDutyShift(sim,npc,s.now))
          continue;
        ++scheduled;
        const auto state = s.state[npc];
        const bool moving = (s.flags[npc] & Moving)!=0;
        const bool critical = food<needCount(w) && needLevel(sim,npc,food)<=w.config.needs.critical[food];
        if(moving)
          row.onShiftTravel += Marks::Period;
        if(critical)
          row.onShiftHunger += Marks::Period;
        if(!moving && s.mode[npc]==uint8_t(Mode::Routine) && s.stateEntry[npc]!=NoEntry) {
          const auto entry = w.entryIndex(npc,s.stateEntry[npc]);
          if(state!=NoState && state!=w.forageState && state==w.routines.state[entry] &&
             s.place[npc]!=NoPoint && s.place[npc]==w.routines.point[entry] &&
             (w.statePost[state] || fillsWork(state))) {
            ++working;
            if(continuous ? w.statePost[state]!=0 : workWindow(entry))
              ++attending;
            continue;
            }
          }
        const auto stateRow = state==NoState ? NoState : w.stateRow[state];
        if(stateRow!=NoState && w.config.states.asleep[stateRow])
          ++asleep;
        else if(critical)
          ++hungryNow;
        else {
          const auto e = entryAt(w,npc,s.now);
          bool noRoute = false;
          if(e!=NoEntry && s.place[npc]!=NoPoint) {
            const auto k = w.entryIndex(npc,e);
            const auto point = w.routines.point[k];
            noRoute = point!=NoPoint && (w.statePost[w.routines.state[k]] || workWindow(k)) &&
                      w.points.component[s.place[npc]]!=w.points.component[point];
            }
          if(noRoute)
            ++disconnected;
          else if(moving)
            ++travelling;
          }
        }
      const ShiftSeconds interval{Marks::Period*demand, Marks::Period*std::min(demand,working),
                                  Marks::Period*(demand-std::min(demand,scheduled))};
      add(interval);
      posts[g].add(interval);
      if(open) {
        row.demand += interval.required;
        row.attended += Marks::Period*std::min(demand,attending);
        }
      // Attribute only uncovered assigned slots. Multiple simultaneous misses
      // are observations, not proof of what caused an absence.
      Time missing = interval.required-interval.covered-interval.vacant;
      auto count = [&](Time& category,Time people) {
        const Time seconds = std::min(missing,people*Marks::Period);
        category += seconds;
        missing -= seconds;
        };
      count(row.sleep,asleep);
      count(row.hunger,hungryNow);
      count(row.noRoute,disconnected);
      count(row.travel,travelling);
      row.other += missing;
      }
    return first;
    }
  };

}
