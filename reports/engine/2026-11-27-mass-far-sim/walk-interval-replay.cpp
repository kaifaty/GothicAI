// Stand for the recorded Linux 10k run. See replay_walk.py and next-step.md.
#include "world/wayheights.h"
#include "physics/npccontactgrid.h"
#include "physics/npcwalkcursor.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <vector>
using namespace Tempest;
using Profile=WayHeights::Profile;
struct Row {
  uint32_t actor,time,dt,profile;
  Vec3 edge,start,end;
  float speed;
};
static_assert(sizeof(Row)==56);
#include "walk-interval-native.inc"

template<class T> T get(std::istream& in) {
  T value{};
  if(!in.read(reinterpret_cast<char*>(&value),sizeof value)) throw std::runtime_error("Truncated trace");
  return value;
}
bool bits(Vec3 a,Vec3 b) { return std::memcmp(&a,&b,sizeof a)==0; }

// A cursor owns one grounded segment and consumes clock intervals only at an observation.
struct Cursor {
  const Profile& support;
  Vec3 edge,position;
  float speed;
  uint32_t last,firstVertex=0;

  Vec3 read(uint32_t time,const std::map<uint32_t,uint32_t>& clock) {
    if(time<last) throw std::runtime_error("Clock moved backwards");
    for(auto it=clock.upper_bound(last); it!=clock.end() && it->first<=time; ++it) {
      auto [now,dt]=*it;
      if(now-last!=dt) throw std::runtime_error("Clock has a gap");
      position=groundStep(position,edge,support,speed*float(dt));
      auto vertex=support.to;
      vertex.y=support.heightAt(vertex);
      if(!firstVertex && (position-vertex).quadLength()<=.01f*.01f) firstVertex=now;
      last=now;
      }
    return position;
  }
};

// The physics grid indexes feet. A scheduled cell crossing can publish the new
// bucket in the native slot, without putting an entire long road into every bucket.
// This replay knows future dt of the lockstep clock; a realtime planner does not.
uint32_t nextSpatialEvent(Cursor& preview,const std::map<uint32_t,uint32_t>& clock) {
  if(preview.firstVertex) return 0;
  const auto cell=[](Vec3 p){ return std::pair(std::floor(p.x/512.f),std::floor(p.z/512.f)); };
  const auto before=cell(preview.position);
  for(auto it=clock.upper_bound(preview.last);it!=clock.end();++it) {
    const auto now=it->first;
    if(cell(preview.read(now,clock))!=before || preview.firstVertex) return now;
  }
  return 0;
}

int main(int argc,char** argv) {
  if(argc!=2) return 2;
  const auto path=std::filesystem::path(argv[1]);
  std::ifstream p(path/"walk-interval-profiles.bin",std::ios::binary),s(path/"walk-interval-steps.bin",std::ios::binary);
  if(!p || !s) throw std::runtime_error("Cannot read native trace");
  std::map<uint32_t,Profile> profiles;
  while(p.peek()!=EOF) {
    auto id=get<uint32_t>(p),n=get<uint32_t>(p);
    auto& profile=profiles[id];
    profile.from=get<Vec3>(p); profile.to=get<Vec3>(p);
    profile.length=get<float>(p); profile.spacing=get<float>(p);
    for(uint32_t i=0;i<n;++i) profile.samples.push_back(get<Profile::Sample>(p));
  }
  std::map<uint32_t,std::vector<Row>> actors;
  std::map<uint32_t,uint32_t> clock;
  while(s.peek()!=EOF) {
    auto r=get<Row>(s);
    auto [it,inserted]=clock.emplace(r.time,r.dt);
    if(!inserted && it->second!=r.dt) throw std::runtime_error("Cadence is not uniform across this cohort");
    actors[r.actor].push_back(r);
  }
  size_t runs=0,slots=0,observations=0,skips=0,atVertex=0,diffBefore=0,diffAfter=0,diffSparse=0,badEvent=0;
  size_t spatialEvents=0,gridMisses=0,staleMisses=0;
  size_t cursorBefore=0,cursorAfter=0,outsideHeight=0;
  std::vector<size_t> hits;
  auto found=[&](const NpcContactGrid& grid,Vec3 p) {
    grid.candidates(p.x,p.z,0,hits);
    return std::find(hits.begin(),hits.end(),0u)!=hits.end();
  };
  float maxError=0;
  for(auto& [actor,rows]:actors) {
    for(size_t i=0;i<rows.size();) {
      auto& entry=rows[i];
      // End a contract on native handoff, new support, changed walk mode/speed or new edge.
      size_t j=i+1;
      while(j<rows.size() && rows[j].time-rows[j].dt==rows[j-1].time &&
            rows[j].profile==entry.profile && bits(rows[j].edge,entry.edge) && rows[j].speed==entry.speed) ++j;
      Cursor every{profiles.at(entry.profile),entry.edge,entry.start,entry.speed,entry.time-entry.dt};
      auto sparse=every;
      auto preview=every;
      NpcContactGrid grid,stale;
      grid.add(entry.start.x,entry.start.z);
      stale.add(entry.start.x,entry.start.z);
      auto next=nextSpatialEvent(preview,clock);
      // Predict the first possible vertex from the clock and entry alone. Handoffs
      // interrupt this prediction; no destination, height or future position is fed back.
      auto prediction=every;
      prediction.read(clock.rbegin()->first,clock);
      NpcWalkCursor::Epoch epoch;
      NpcWalkCursor cursor;
      cursor.epoch=&epoch;
      cursor.slot=actor;
      cursor.anchor.position=entry.start;
      cursor.from=entry.edge;
      cursor.speed=entry.speed;
      cursor.support=&every.support;
      cursor.advance=[](const NpcWalkCursor& c,const NpcWalkCursor::Pose& pose,NpcWalkCursor::Step step) {
        const auto& p=*static_cast<const Profile*>(c.support);
        return NpcWalkCursor::Pose{groundStep(pose.position,c.from,p,c.speed*float(step.dt)),0,step.dt,step.tick};
      };
      auto vertex=every.support.to;
      vertex.y=every.support.heightAt(vertex);
      uint32_t nativeVertex=0;
      ++runs;
      for(size_t k=i;k<j;++k) {
        const auto& r=rows[k];
        if(epoch.frame-cursor.start==cursor.Capacity) {
          cursor.anchor=cursor.read();
          cursor.start=epoch.frame;
        }
        ++epoch.frame;
        epoch.steps[epoch.frame%cursor.Capacity]={r.dt,r.time};
        epoch.passed=cursor.slot;
        cursorBefore+=!bits(cursor.read().position,r.start);
        epoch.passed=cursor.slot+1;
        const auto observed=cursor.read();
        cursorAfter+=!bits(observed.position,r.end) || observed.dt!=r.dt || observed.tick!=r.time;
        if(every.support.length>0) {
          const auto [lo,hi]=every.support.heightBounds(r.start,r.speed*float(r.dt)+1.f);
          outsideHeight+=r.end.y<lo || r.end.y>hi;
        }
        ++slots;
        gridMisses+=!found(grid,r.start);
        if(next==r.time) {
          grid.move(0,preview.position.x,preview.position.z);
          ++spatialEvents;
          next=nextSpatialEvent(preview,clock);
        }
        gridMisses+=!found(grid,r.end);
        staleMisses+=!found(stale,r.end);
        if(!nativeVertex && (r.end-vertex).quadLength()<=.01f*.01f) nativeVertex=r.time;
        diffBefore+=!bits(every.read(r.time-r.dt,clock),r.start);
        const auto received=every.read(r.time,clock);
        if(!bits(received,r.end)) {
          ++diffAfter;
          maxError=std::max(maxError,(received-r.end).length());
        }
        if(k==(i+j)/2 || k+1==j) {
          diffSparse+=!bits(sparse.read(r.time-r.dt,clock),r.start);
          diffSparse+=!bits(sparse.read(r.time,clock),r.end);
          ++observations;
        } else ++skips;
      }
      auto deadline=prediction.firstVertex;
      if(deadline>rows[j-1].time) deadline=0;
      badEvent+=deadline!=nativeVertex;
      atVertex+=nativeVertex!=0;
      i=j;
    }
  }
  if(actors.size()!=5312 || slots!=165055 || profiles.size()!=5322)
    throw std::runtime_error("Incomplete 10k replay");
  std::cout<<"actors="<<actors.size()<<" profiles="<<profiles.size()<<" intervals="<<runs<<" slots="<<slots
           <<" sparse_observed_slots="<<observations<<" sparse_omitted_slots="<<skips<<" arrivals="<<atVertex
           <<" mismatch_before="<<diffBefore<<" mismatch_after="<<diffAfter<<" mismatch_sparse="<<diffSparse
           <<" mismatch_vertex="<<badEvent<<" cursor_before="<<cursorBefore<<" cursor_after="<<cursorAfter
           <<" outside_height="<<outsideHeight<<" max_cm="<<maxError
           <<" spatial_events="<<spatialEvents<<" grid_misses="<<gridMisses<<" anchor_only_misses="<<staleMisses<<'\n';
  return diffBefore || diffAfter || diffSparse || badEvent || cursorBefore || cursorAfter || outsideHeight || gridMisses || !staleMisses;
}
