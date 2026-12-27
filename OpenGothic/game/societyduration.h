#pragma once

#include "society/journal.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace Society {

// Sample the left endpoint of each five-minute interval after decisions.
struct DayDurations {
  explicit DayDurations(const Sim& sim) : hungry(sim.world->npcs.size()) {}

  Time required = 0;
  Time covered  = 0;
  Time vacant   = 0;
  std::vector<Time> hungry;

  void reset() {
    required = covered = vacant = 0;
    std::fill(hungry.begin(),hungry.end(),0);
    }

  void sample(const Sim& sim) {
    const auto& w = *sim.world;
    const auto& s = sim.s;
    const auto food = w.socialIdx.needFood;
    if(food<needCount(w)) {
      for(uint32_t npc=0; npc<w.npcs.size(); ++npc)
        if(w.npcs.person[npc] && w.npcNeeds[npc] && !(s.flags[npc] & (Dead|Absent)) &&
           needLevel(sim,npc,food)<=w.config.needs.critical[food])
          hungry[npc] += Marks::Period;
      }

    for(const auto& group:s.social.dutyGroups) {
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
        const auto work = w.socialIdx.needWork;
        const auto row = w.stateRow[state];
        if(w.statePost[state] || (work<needCount(w) && row!=NoState && w.config.states.fill[size_t(row)*needCount(w)+work]>0))
          ++working;
        }
      required += Marks::Period*demand;
      covered  += Marks::Period*std::min(demand,working);
      vacant   += Marks::Period*(demand-std::min(demand,scheduled));
      }
    }
  };

}
