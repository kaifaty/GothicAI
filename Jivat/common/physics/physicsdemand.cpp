#include "physicsdemand.h"

#include "frameprofile.h"
#include "worldchunkmanifest.h"
#include <Tempest/Log>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <tuple>

namespace {
using Vec3 = Tempest::Vec3;
using Cell = std::pair<int32_t,int32_t>;
using Key = std::tuple<std::string_view,std::string_view,uint32_t>;
constexpr double rangeCm = 12800;
constexpr double grid = ChunkId::Size;

// Clip against the cell expanded by the sweep radius. Conservative at rounded
// corners, but a long diagonal does not demand its entire bounding rectangle.
bool crosses(double x, double z, const Vec3& a, const Vec3& b, double r) {
  double enter=0, leave=1;
  const auto clip=[&](double start,double end,double low) {
    const double d=end-start;
    if(d==0)
      return low-r<=start && start<=low+grid+r;
    const double p=(low-r-start)/d, q=(low+grid+r-start)/d;
    enter=std::max(enter,std::min(p,q));
    leave=std::min(leave,std::max(p,q));
    return enter<=leave;
    };
  return clip(a.x,b.x,x) && clip(a.z,b.z,z);
  }
}

struct PhysicsDemand::Row {
  std::set<Cell> cells, missing;
  uint64_t queries=0, outside=0, invalid=0;
  std::atomic<uint64_t> elapsedNs{0}, wakes{0};
  double reachCm=0;
  };

struct PhysicsDemand::State {
  using Table = std::map<Key,Row>;
  std::mutex mutex;
  Phase phase=Phase::Startup;
  Vec3 hero={};
  Table rows, loading;

  Stats summary() const {
    Stats result;
    std::set<Cell> cells,missing;
    for(auto& entry:rows) {
      auto& row=entry.second;
      cells.insert(row.cells.begin(),row.cells.end());
      missing.insert(row.missing.begin(),row.missing.end());
      result.queries+=row.queries;
      result.invalid+=row.invalid;
      result.outside+=row.outside;
      result.wakes+=row.wakes.load(std::memory_order_relaxed);
      result.elapsedNs+=row.elapsedNs.load(std::memory_order_relaxed);
      result.reachCm=std::max(result.reachCm,row.reachCm);
      }
    result.cells=cells.size();
    result.outsideCells=missing.size();
    return result;
    }

  void print(std::string_view stage) const {
    // Tempest formats doubles in 16 bytes. Long sweeps can exceed that
    // even when we reject their cell count, which trips sprintf_s on MSVC.
    for(auto& [key,row]:rows) {
      const auto& [kind,file,line]=key;
      Tempest::Log::i("[physics-demand] phase=",stage," kind=",kind," site=",file,":",line,
                      " queries=",row.queries," cells=",row.cells.size()," outside=",row.outside,
                      " missing_cells=",row.missing.size()," max_cm=",std::to_string(row.reachCm),
                      " wakes=",row.wakes.load()," ns=",row.elapsedNs.load()," invalid=",row.invalid);
      }
    const auto s=summary();
    Tempest::Log::i("[physics-demand-total] phase=",stage," queries=",s.queries," cells=",s.cells,
                    " outside=",s.outside," missing_cells=",s.outsideCells," max_cm=",std::to_string(s.reachCm),
                    " wakes=",s.wakes," ns=",s.elapsedNs," invalid=",s.invalid);
    }
  };

PhysicsDemand::PhysicsDemand() {
  const char* value=std::getenv("JIVAT_PHYSICS_DEMAND");
  if(value!=nullptr && std::string_view(value)=="1")
    state=std::make_unique<State>();
  }

PhysicsDemand::PhysicsDemand(bool enabled) {
  if(enabled)
    state=std::make_unique<State>();
  }

PhysicsDemand::~PhysicsDemand() {
  if(state)
    state->print(state->phase==Phase::Play ? "play" : state->phase==Phase::Restore ? "restore" : "startup");
  }

void PhysicsDemand::begin(Phase phase) {
  if(state)
    state->phase=phase;
  }

void PhysicsDemand::observe(const Vec3& hero) {
  if(!state)
    return;
  std::lock_guard guard(state->mutex);
  if(state->phase!=Phase::Play) {
    state->print(state->phase==Phase::Restore ? "restore" : "startup");
    // Keep references valid for queries finishing on a worker during handover.
    state->rows.swap(state->loading);
    state->phase=Phase::Play;
    }
  state->hero=hero;
  }

PhysicsDemand::Stats PhysicsDemand::stats() const {
  if(!state)
    return {};
  std::lock_guard guard(state->mutex);
  return state->summary();
  }

void PhysicsDemand::Query::start(const char* type, const Vec3& a, const Vec3& b, float r, Site src, bool box) {
  const std::string_view path=src.file_name();
  const auto file=path.substr(path.find_last_of("/\\")+1);
  wakes=0;
  bool outside=false;
  {
    std::lock_guard guard(state->mutex);
    row=&state->rows[{type,file,src.line()}];
    ++row->queries;
    const auto& h=state->hero;
    const auto valid=[](const Vec3& p) {
      return std::abs(p.x)<1.e10f && std::abs(p.z)<1.e10f;
      };
    if(std::string_view(type)=="export") {
      // Offline consumers require a full snapshot, independent of the hero.
      } else if(!valid(a) || !valid(b) || !valid(h) || !(r>=0 && r<1.e10f)) {
      ++row->invalid;
      } else {
      const auto lo=ChunkId::fromPosition(std::min(a.x,b.x)-r,std::min(a.z,b.z)-r);
      const auto hi=ChunkId::fromPosition(std::max(a.x,b.x)+r,std::max(a.z,b.z)+r);
      const bool play=state->phase==Phase::Play;
      if(play) {
        const auto distance=[&](double x,double z) { return std::hypot(x-h.x,z-h.z); };
        double reach=std::max(distance(a.x,a.z),distance(b.x,b.z));
        if(box)
          reach=std::max({reach,distance(a.x,b.z),distance(b.x,a.z)});
        reach+=r;
        row->reachCm=std::max(row->reachCm,reach);
        outside=reach>rangeCm;
        row->outside+=outside;
        }
      // Bound the diagnostic work even for corrupt or artificially long rays.
      if(int64_t(hi.x-lo.x+1)*(hi.z-lo.z+1)>65536) {
        ++row->invalid;
        } else {
        for(int32_t x=lo.x;x<=hi.x;++x)
          for(int32_t z=lo.z;z<=hi.z;++z) {
            const double left=x*grid, top=z*grid;
            if(!box && !crosses(left,top,a,b,r))
              continue;
            row->cells.emplace(x,z);
            if(!outside)
              continue;
            const double dx=std::clamp(double(h.x),left,left+grid)-h.x;
            const double dz=std::clamp(double(h.z),top,top+grid)-h.z;
            if(dx*dx+dz*dz>rangeCm*rangeCm)
              row->missing.emplace(x,z);
            }
        }
      }
  }
  FrameProfile::add(FrameProfile::Amount::PhysicsDemandQueries,1);
  if(outside)
    FrameProfile::add(FrameProfile::Amount::PhysicsDemandOutside,1);
  started=std::chrono::steady_clock::now();
  }

void PhysicsDemand::Query::finish() {
  const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-started);
  row->elapsedNs.fetch_add(uint64_t(ns.count()),std::memory_order_relaxed);
  FrameProfile::add(FrameProfile::Amount::PhysicsDemandNs,uint64_t(ns.count()));
  if(wakes!=0) {
    row->wakes.fetch_add(wakes,std::memory_order_relaxed);
    FrameProfile::add(FrameProfile::Amount::PhysicsDemandWakes,wakes);
    }
  }
