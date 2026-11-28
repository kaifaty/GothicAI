#include "residentdistrict.h"

#include "game/serialize.h"
#include "frameprofile.h"
#include "resources.h"
#include "world.h"
#include "worldchunkmanifest.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <numeric>
#include <stdexcept>
#include <unordered_set>

namespace {
std::string readDistrictFile(const std::filesystem::path& path) {
  std::ifstream file(path,std::ios::binary);
  if(!file)
    throw std::runtime_error("cannot open resident district input: "+path.string());
  return {std::istreambuf_iterator<char>(file),{}};
  }

std::filesystem::path decisionConfig() {
  const auto* path=std::getenv("OPENGOTHIC_SOCIETY_CONFIG");
  return path ? path : "";
  }

Society::World loadData(std::string_view source,Society::DistrictResidents& rows,const std::filesystem::path& config) {
  if(config.empty())
    return Society::parseRoutineDistrict(source,rows);
  auto data=Society::parseWorld(source,readDistrictFile(config),config.parent_path());
  if(!data.config.decisions.loaded)
    throw std::runtime_error("resident district needs a decisions config");
  rows.key=data.npcs.key;
  if(std::unordered_set<std::string_view>(rows.key.begin(),rows.key.end()).size()!=rows.key.size())
    throw std::runtime_error("duplicate resident keys");
  rows.clock.resize(rows.key.size());
  std::iota(rows.clock.begin(),rows.clock.end(),0u);
  rows.first=rows.clock;
  rows.count.assign(rows.key.size(),1u);
  return data;
  }
}

ResidentDistrict::ResidentDistrict(const World& owner, std::string bytes,const std::filesystem::path& config,std::string_view checkpoint)
  :source(std::move(bytes)), data(loadData(source,rows,config)), sim(Society::makeSim(data,{.decisions=!config.empty()})) {
  if(data.version!=3 || data.dataFingerprint.empty() || data.dataFingerprint!=Resources::selectedBaseFingerprint() ||
     !std::ranges::equal(data.worldName,owner.name(),[](unsigned char a,unsigned char b){return std::toupper(a)==std::toupper(b);}))
    throw std::runtime_error("resident district belongs to a different world or base");
  if(checkpoint.empty())
    Society::drainEvents(sim); else
    Society::deserialize(sim,checkpoint);
  rebuildLocations();
  }

void ResidentDistrict::advance(Society::Time now) {
  if(now<sim.s.now)
    throw std::runtime_error("resident district cannot rewind without its checkpoint");
  if(sim.s.asked.empty() && (sim.s.queue.empty() || sim.s.queue.front().time>now)) {
    sim.s.now=now;
    return;
    }
  const bool profile=FrameProfile::enabled();
  using Clock=std::chrono::steady_clock;
  const auto started=profile ? Clock::now() : Clock::time_point{};
  const auto before=sim.s.processed;
  do {
    Society::advance(sim,batch,now);
    if(batch.size()) {
      Society::teacher(sim,batch,choices);
      Society::act(sim,choices);
      }
    for(const auto& e:Society::drainEvents(sim))
      if(e.kind==Society::EventKind::TravelStarted || e.kind==Society::EventKind::Arrived || e.kind==Society::EventKind::Teleported)
        updateLocation(e.npc);
    } while(batch.size());
  if(profile)
    last={now,uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-started).count()),sim.s.processed-before};
  }

// A group's occupants share a position at every time on this journey, not just
// its endpoints. They still have individual identities, routines and deadlines.
void ResidentDistrict::updateLocation(uint32_t id) {
  const auto& s=sim.s;
  Journey key{s.place[id],s.dest[id],s.depart[id],s.arrive[id],data.npcs.guild[id]};
  auto& old=membership[id];
  if(old!=groups.end()) {
    if(old->first==key)
      return;
    auto& group=old->second;
    group.ids.erase(id);
    group.residents-=rows.count[id];
    if(group.ids.empty()) {
      for(const auto& cell:group.footprint) {
        auto it=cells.find(cell);
        it->second.erase(&group);
        if(it->second.empty())
          cells.erase(it);
        }
      groups.erase(old);
      }
    }
  auto [it,inserted]=groups.try_emplace(key);
  old=it;
  auto& group=it->second;
  group.ids.insert(id);
  group.residents+=rows.count[id];
  if(!inserted)
    return;
  // Cover every intermediate segment conservatively, including cell crossings.
  // The 3D distance test at query time rejects out-of-range occupants.
  const auto& p=data.points.pos[s.place[id]];
  auto prev=ChunkId::fromPosition(p[0],p[2]);
  group.footprint.emplace(prev.x,prev.z);
  if(s.flags[id]&Society::Moving) {
    for(const auto point:sim.paths.route(s.place[id],s.dest[id])) {
      const auto& q=data.points.pos[point];
      const auto next=ChunkId::fromPosition(q[0],q[2]);
      for(int x=std::min(prev.x,next.x); x<=std::max(prev.x,next.x); ++x)
        for(int z=std::min(prev.z,next.z); z<=std::max(prev.z,next.z); ++z)
          group.footprint.emplace(x,z);
      prev=next;
      }
    }
  for(const auto& cell:group.footprint)
    cells[cell].insert(&group);
  }

void ResidentDistrict::rebuildLocations() {
  cells.clear();
  groups.clear();
  membership.assign(clocks(),groups.end());
  for(uint32_t id=0; id<clocks(); ++id)
    updateLocation(id);
  }

ResidentDistrict::Interest ResidentDistrict::nearby(const World& owner,const std::array<float,3>& center,float radius) {
  const auto nowMs=owner.time().toInt();
  advance(nowMs/1000);
  const auto lo=ChunkId::fromPosition(center[0]-radius,center[2]-radius);
  const auto hi=ChunkId::fromPosition(center[0]+radius,center[2]+radius);
  std::set<const Group*> candidates;
  for(int x=lo.x;x<=hi.x;++x)
    for(int z=lo.z;z<=hi.z;++z)
      if(auto i=cells.find({x,z}); i!=cells.end())
        candidates.insert(i->second.begin(),i->second.end());
  Interest result;
  result.testedGroups=candidates.size();
  double best=double(radius)*radius;
  for(const auto* group:candidates) {
    const auto first=*group->ids.begin();
    const auto point=Society::location(sim,first,uint16_t(nowMs%1000));
    const double x=double(point.at[0])-center[0], z=double(point.at[2])-center[2];
    const double horizontal=x*x+z*z;
    if(horizontal>double(radius)*radius)
      continue;
    const double y=double(support(owner,point,data.npcs.guild[first]))-center[1];
    const double d=horizontal+y*y;
    if(d>double(radius)*radius)
      continue;
    result.residents+=group->residents;
    if(d<best || (d==best && rows.first[first]<result.nearest)) {
      result.nearest=rows.first[first];
      best=d;
      }
    }
  return result;
  }

float ResidentDistrict::support(const World& owner,const Society::Paths::Sample& point,uint32_t guild) const {
  const auto* a=owner.findPoint(data.points.name[point.from],false);
  const auto* b=owner.findPoint(data.points.name[point.to],false);
  if(!a || !b)
    throw std::runtime_error("resident edge missing in active world");
  return a==b ? a->groundPos.y : owner.groundProfile(a->groundPos,b->groundPos,guild)
                                    .heightAt({point.at[0],point.at[1],point.at[2]});
  }

ResidentDistrict::Resident ResidentDistrict::resident(const World& owner, uint32_t id) {
  const auto nowMs=owner.time().toInt();
  advance(nowMs/1000);
  const auto& s=sim.s;
  const auto i=rows.clock.at(id);
  const auto from=s.place[i];
  const bool moving=(s.flags[i]&Society::Moving)!=0;
  const auto point=Society::location(sim,i,uint16_t(nowMs%1000));
  auto feet=point.at;
  feet[1]=support(owner,point,data.npcs.guild[i]);
  return {rows.key[id],s.state[i]==Society::NoState ? std::string_view{} : data.stateNames[s.state[i]],
          data.points.name[from],moving ? std::string_view(data.points.name[s.dest[i]]) : std::string_view{},
           data.points.name[point.from],data.points.name[point.to],s.stateStart[i],s.stateEnd[i],s.depart[i],s.arrive[i],
          sim.config.decisions ? s.routineTarget[i] : Society::NoObject, sim.config.decisions && s.routineWait[i],
          point.at,feet};
  }

void ResidentDistrict::save(Serialize& out, const World& owner) {
  advance(owner.time().toInt()/1000);
  out.setEntry("worlds/",owner.name(),"/resident-district");
  out.write(uint32_t(2),sim.config.decisions,source,Society::serialize(sim));
  }

std::unique_ptr<ResidentDistrict> ResidentDistrict::load(Serialize& in, const World& owner) {
  if(!in.setEntry("worlds/",owner.name(),"/resident-district"))
    return {};
  uint32_t version=0;
  in.read(version);
  if(version!=1 && version!=2)
    throw std::runtime_error("unsupported resident district checkpoint");
  std::string source,checkpoint;
  bool decides=false;
  if(version==2)
    in.read(decides);
  in.read(source,checkpoint);
  if(checkpoint.empty())
    throw std::runtime_error("missing resident district checkpoint");
  const auto config=decides ? decisionConfig() : std::filesystem::path{};
  if(decides && config.empty())
    throw std::runtime_error("resident district checkpoint requires its Society config");
  return std::make_unique<ResidentDistrict>(owner,std::move(source),config,checkpoint);
  }

void World::addResidentDistrict(const std::filesystem::path& path, double clockRate) {
  if(residents)
    throw std::logic_error("resident district already installed");
  auto next=std::make_unique<ResidentDistrict>(*this,readDistrictFile(path),decisionConfig());
  if(next->clockRate()!=clockRate)
    throw std::runtime_error("resident district clock rate mismatch");
  next->advance(time().toInt()/1000);
  residents=std::move(next);
  }
