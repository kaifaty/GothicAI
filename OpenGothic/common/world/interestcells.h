#pragma once

#include <Tempest/Vec>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

// The sleepers of the world by chunk (WorldObjects::FarIdleState, SocietyProjection). When the hero or the camera
// moves, a chunk whose box is out of interest is passed over with all its sleepers. A sleeper stands still, so it is
// put in with its box and taken out by the place it got. A chunk keeps its memory after the last sleeper has left,
// but is no longer walked. CPU only, checked by gothic-interest-cells-contract.
class InterestCells final {
  public:
    struct Place final {
      uint32_t cell = uint32_t(-1);
      uint32_t slot = 0;
      };

    Place add(int32_t x, int32_t z, uint32_t actor, const Tempest::Vec3& lo, const Tempest::Vec3& hi) {
      const auto [it,fresh] = byKey.try_emplace((uint64_t(uint32_t(x))<<32) | uint64_t(uint32_t(z)),uint32_t(cells.size()));
      if(fresh)
        cells.emplace_back();
      Cell& c = cells[it->second];
      if(c.sleepers.empty()) {
        c.busy  = uint32_t(busy.size());
        c.lo    = lo;
        c.hi    = hi;
        c.loose = false;
        busy.push_back(it->second);
        } else {
        grow(c,lo,hi);
        }
      c.sleepers.push_back({actor,lo,hi});
      return {it->second,uint32_t(c.sleepers.size()-1)};
      }

    // moved(actor,place): the last sleeper of the chunk has taken the free place
    template<class F>
    void remove(const Place& at, F&& moved) {
      Cell&         c    = cells[at.cell];
      const Sleeper gone = c.sleepers[at.slot];
      if(size_t(at.slot)+1<c.sleepers.size()) {
        c.sleepers[at.slot] = c.sleepers.back();
        moved(c.sleepers[at.slot].actor,at);
        }
      c.sleepers.pop_back();
      if(c.sleepers.empty()) {
        cells[busy.back()].busy = c.busy;
        busy[c.busy]            = busy.back();
        busy.pop_back();
        return;
        }
      // only a sleeper at the side of the box may have held it there
      c.loose |= gone.lo.x<=c.lo.x || gone.lo.y<=c.lo.y || gone.lo.z<=c.lo.z ||
                 gone.hi.x>=c.hi.x || gone.hi.y>=c.hi.y || gone.hi.z>=c.hi.z;
      }

    // f(actor) for the sleepers of every chunk whose box is of interest. Not to be changed from inside.
    template<class Interest, class F>
    void visit(Interest&& interest, F&& f) {
      for(const uint32_t id:busy) {
        Cell& c = cells[id];
        if(!interest(c.lo,c.hi))
          continue;
        if(c.loose) {
          // the box is made exact when it is first in the way, not at every waking
          c.loose = false;
          c.lo    = c.sleepers.front().lo;
          c.hi    = c.sleepers.front().hi;
          for(const Sleeper& s:c.sleepers)
            grow(c,s.lo,s.hi);
          if(!interest(c.lo,c.hi))
            continue;
          }
        for(const Sleeper& s:c.sleepers)
          f(s.actor);
        }
      }

    size_t busyCells() const { return busy.size(); }

  private:
    struct Sleeper final {
      uint32_t      actor = 0;
      Tempest::Vec3 lo, hi;
      };
    struct Cell final {
      Tempest::Vec3        lo, hi;
      std::vector<Sleeper> sleepers;
      uint32_t             busy  = 0;     // its index in `busy`
      bool                 loose = false; // the box may be larger than the sleepers need
      };

    static void grow(Cell& c, const Tempest::Vec3& lo, const Tempest::Vec3& hi) {
      c.lo = Tempest::Vec3(std::min(c.lo.x,lo.x),std::min(c.lo.y,lo.y),std::min(c.lo.z,lo.z));
      c.hi = Tempest::Vec3(std::max(c.hi.x,hi.x),std::max(c.hi.y,hi.y),std::max(c.hi.z,hi.z));
      }

    std::vector<Cell>                     cells;
    std::vector<uint32_t>                 busy;  // the chunks with sleepers
    std::unordered_map<uint64_t,uint32_t> byKey; // chunk -> its index in `cells`
  };
