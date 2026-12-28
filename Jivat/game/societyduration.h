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

// Sample the left endpoint of each five-minute interval after decisions.
struct DayDurations : ShiftSeconds {
  explicit DayDurations(const Sim& sim)
    : hungry(sim.world->npcs.size()), worked(hungry.size()), gathered(hungry.size()), posts(sim.s.social.dutyGroups.size()) {}

  Time workSec = 0, forageSec = 0;
  uint32_t workers = 0;
  std::vector<Time> hungry;
  std::vector<Time> worked, gathered;
  std::vector<ShiftSeconds> posts;

  void reset() {
    required = covered = vacant = workSec = forageSec = 0;
    workers = 0;
    std::fill(worked.begin(),worked.end(),0);
    std::fill(gathered.begin(),gathered.end(),0);
    std::fill(hungry.begin(),hungry.end(),0);
    std::fill(posts.begin(),posts.end(),ShiftSeconds{});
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
      if(food<needCount(w) && needLevel(sim,npc,food)<=w.config.needs.critical[food]) {
        hungry[npc] += Marks::Period;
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

    for(size_t g=0; g<s.social.dutyGroups.size(); ++g) {
      const auto& group = s.social.dutyGroups[g];
      // minActive is concurrent demand. The group's work points can be alternatives.
      const Time demand = group.minActive;
      Time scheduled = 0, working = 0;
      for(uint8_t i=0; i<group.memberCount; ++i) {
        const auto npc = group.members[i];
        if((s.flags[npc] & (Dead|Absent)) || !isOnDutyShift(sim,npc,s.now))
          continue;
        ++scheduled;
        if((s.flags[npc] & Moving) || s.mode[npc]!=uint8_t(Mode::Routine) || s.stateEntry[npc]==NoEntry)
          continue;
        // Count the actual work station of this entry, including multi-station jobs.
        const auto entry = w.entryIndex(npc,s.stateEntry[npc]);
        const auto state = s.state[npc];
        if(state==NoState || state==w.forageState || state!=w.routines.state[entry] ||
           s.place[npc]==NoPoint || s.place[npc]!=w.routines.point[entry])
          continue;
        if(w.statePost[state] || fillsWork(state))
          ++working;
        }
      const ShiftSeconds interval{Marks::Period*demand, Marks::Period*std::min(demand,working),
                                  Marks::Period*(demand-std::min(demand,scheduled))};
      add(interval);
      posts[g].add(interval);
      }
    return first;
    }
  };

}
