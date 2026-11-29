#include "residentdistrict.h"

#include "game/serialize.h"
#include "game/gamerules.h"
#include "frameprofile.h"
#include "resources.h"
#include "world.h"
#include "worldchunkmanifest.h"
#include "objects/npc.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <numbers>
#include <numeric>
#include <stdexcept>
#include <unordered_set>

namespace {
constexpr size_t MassClocks=128;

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
  :source(std::move(bytes)), data(loadData(source,rows,config)) {
  if(data.version!=3 || data.dataFingerprint.empty() || data.dataFingerprint!=Resources::selectedBaseFingerprint() ||
     !std::ranges::equal(data.worldName,owner.name(),[](unsigned char a,unsigned char b){return std::toupper(a)==std::toupper(b);}))
    throw std::runtime_error("resident district belongs to a different world or base");
  auto sim=Society::makeSim(data,{.decisions=!config.empty()});
  if(checkpoint.empty())
    Society::drainEvents(sim); else
    Society::deserialize(sim,checkpoint);
  front=std::make_unique<Timeline>(rows,std::move(sim));
  // Eligible seconds come from the authored schedules, never from bench coordinates or IDs.
  // Small unaligned events still run synchronously. Count clocks (not identical residents).
  std::map<Society::Time,size_t> frequency;
  for(uint32_t i=0;i<clocks();++i) {
    std::set<Society::Time> times;
    if(data.npcs.timelineBegin[i+1]-data.npcs.timelineBegin[i]>1)
      for(auto k=data.npcs.timelineBegin[i];k<data.npcs.timelineBegin[i+1];++k)
        times.insert(data.npcs.timelineMinute[k]*60);
    for(auto k=data.npcs.routineBegin[i];k<data.npcs.routineBegin[i+1];++k)
      times.insert((data.routines.end[k]*60+Society::StartDelay)%Society::DaySeconds);
    for(auto t:times)
      ++frequency[t];
    }
  for(const auto& [time,count]:frequency)
    if(count>=MassClocks)
      shifts.push_back(time);
  if(!shifts.empty()) {
    front->collectMassArrivals();
    prepare(std::make_unique<Timeline>(rows,front->sim),front->sim.s.now);
    }
  }

ResidentDistrict::~ResidentDistrict() {
  stopping.store(true);
  if(prepared.valid())
    prepared.wait();
  }

ResidentDistrict::Timeline::Timeline(const Society::DistrictResidents& rows,Society::Sim state)
  :rows(rows),sim(std::move(state)),membership(sim.world->npcs.size(),groups.end()) {
  for(uint32_t i=0;i<membership.size();++i)
    updateLocation(i);
  }

void ResidentDistrict::Timeline::advance(Society::Time now) {
  if(now<sim.s.now)
    throw std::runtime_error("resident district cannot rewind without its checkpoint");
  if(sim.s.asked.empty() && (sim.s.queue.empty() || sim.s.queue.front().time>now)) {
    sim.s.now=now;
    return;
    }
  do {
    Society::advanceToMenu(sim,batch,now);
    if(batch.size()) {
      Society::teacher(sim,batch,choices);
      Society::act(sim,choices);
      }
    for(const auto& e:Society::drainEvents(sim))
      if(e.kind==Society::EventKind::TravelStarted || e.kind==Society::EventKind::Arrived || e.kind==Society::EventKind::Teleported)
        updateLocation(e.npc);
    } while(batch.size());
  }

// Only predicts when to prepare a version. The ordinary queue still resolves every
// arrival and reservation in sequence, including changes before the predicted second.
void ResidentDistrict::Timeline::collectMassArrivals() {
  std::map<Society::Time,size_t> counts;
  for(const auto& [journey,group]:groups) {
    const auto arrive=std::get<3>(journey);
    if(arrive>sim.s.now)
      counts[arrive]+=group.ids.size();
    }
  massArrivals.clear();
  for(const auto& [time,count]:counts)
    if(count>=MassClocks)
      massArrivals.push_back(time);
  }

namespace {
using Clock=std::chrono::steady_clock;
uint64_t nsSince(Clock::time_point start) {
  return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count());
  }
}

void ResidentDistrict::prepare(std::unique_ptr<Timeline> spare,Society::Time now) {
  const auto day=now%Society::DaySeconds;
  const auto next=std::upper_bound(shifts.begin(),shifts.end(),day);
  due=now-day+(next!=shifts.end() ? *next : Society::DaySeconds+shifts.front());
  const auto& arrivals=front->massArrivals;
  if(auto it=std::upper_bound(arrivals.begin(),arrivals.end(),now);it!=arrivals.end())
    due=std::min(due,*it);
  prepared=std::async(std::launch::async,[this,t=due,bank=std::move(spare)]() mutable {
    // Allow a world unload to stop a long replay. No game/physics/script calls or
    // native RNG on the worker. Only the immutable export and row counts are shared.
    const auto start=Clock::now();
    while(bank->sim.s.now<t-1 && !stopping.load())
      bank->advance(std::min(t-1,bank->sim.s.now+600));
    if(!stopping.load()) {
      const auto started=Clock::now();
      bank->advance(t);
      bank->batchNs=nsSince(started);
      bank->collectMassArrivals();
      bank->prepareNs=nsSince(start);
      }
    return std::move(bank);
    });
  }

void ResidentDistrict::advance(Society::Time now) {
  const auto& s=front->sim.s;
  const bool publish=prepared.valid() && now>=due;
  if(!publish && s.asked.empty() && (s.queue.empty() || s.queue.front().time>now)) {
    front->advance(now);
    return;
    }
  const bool profile=FrameProfile::enabled();
  const auto start=profile ? Clock::now() : Clock::time_point{};
  const auto before=s.processed; // Count from the visible state, even when the clock jumps across a shift.
  Publication stats;
  stats.at=now;
  if(publish) {
    stats.prepared=true;
    stats.ready=prepared.wait_for(std::chrono::seconds(0))==std::future_status::ready;
    auto next=prepared.get(); // Mandatory at the deadline even if the worker missed it.
    if(profile && !stats.ready)
      stats.waitNs=nsSince(start);
    front.swap(next);
    stats.prepareNs=front->prepareNs;
    stats.batchNs=front->batchNs;
    prepare(std::move(next),now);
    }
  front->advance(now);
  if(profile) {
    stats.events=front->sim.s.processed-before;
    stats.elapsedNs=nsSince(start);
    last=stats;
    }
  }

// A group's occupants share a position at every time on this journey, not just
// its endpoints. They still have individual identities, routines and deadlines.
void ResidentDistrict::Timeline::updateLocation(uint32_t id) {
  const auto& data=*sim.world;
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

ResidentDistrict::Interest ResidentDistrict::nearby(const World& owner,const std::array<float,3>& center,float radius) {
  const auto nowMs=owner.time().toInt();
  advance(nowMs/1000);
  auto& sim=front->sim;
  const auto& cells=front->cells;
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
  if(actor) {
    const auto delta=actor->position()-Tempest::Vec3(center[0],center[1],center[2]);
    if(const auto d=delta.quadLength(); d<=best) {
      result.residents=1;
      result.nearest=selected;
      best=d;
      }
    }
  for(const auto* group:candidates) {
    const bool ownsBody=transferred && &front->membership[rows.clock[selected]]->second==group;
    if(group->residents==size_t(ownsBody))
      continue;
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
    result.residents+=group->residents-size_t(ownsBody);
    auto nearest=rows.first[first];
    if(ownsBody && nearest==selected) {
      nearest=nextInClock;
      if(group->ids.size()>1)
        nearest=std::min(nearest,rows.first[*std::next(group->ids.begin())]);
      }
    if(d<best || (d==best && nearest<result.nearest)) {
      result.nearest=nearest;
      best=d;
      }
    }
  return result;
  }

void ResidentDistrict::selectWalker(uint32_t id) {
  if(id>=size() || front->sim.config.decisions || !data.npcs.person[rows.clock[id]])
    throw std::invalid_argument("encounter needs a human resident on a plain routine");
  if(selected!=Society::NoNpc && selected!=id)
    throw std::logic_error("district already has a selected walker");
  selected=id;
  }

void ResidentDistrict::transfer(Npc* npc) {
  const auto clock=rows.clock[selected];
  if(rows.count[clock]>1 && rows.first[clock]==selected)
    nextInClock=uint32_t(std::find(rows.clock.begin()+selected+1,rows.clock.end(),clock)-rows.clock.begin());
  actor=npc;
  transferred=true;
  }

void ResidentDistrict::tick(World& owner) {
  using Tempest::Vec3;
  const auto ms=owner.time().toInt();
  advance(ms/1000);
  if(selected==Society::NoNpc || transferred || !owner.player())
    return;
  auto& sim=front->sim;
  const auto i=rows.clock[selected];
  if(!(sim.s.flags[i]&Society::Moving))
    return;
  const auto hero=owner.player()->position();
  constexpr float range=6000.f;
  const auto lo=ChunkId::fromPosition(hero.x-range,hero.z-range);
  const auto hi=ChunkId::fromPosition(hero.x+range,hero.z+range);
  const auto& footprint=front->membership[i]->second.footprint;
  bool close=false;
  for(int x=lo.x;x<=hi.x && !close;++x)
    for(int z=lo.z;z<=hi.z && !close;++z)
      close=footprint.contains({x,z});
  if(!close)
    return;
  const auto sample=Society::location(sim,i,uint16_t(ms%1000));
  if(std::hypot(sample.at[0]-hero.x,sample.at[2]-hero.z)>range)
    return;
  const auto guild=data.npcs.guild[i];
  const Vec3 at(sample.at[0],support(owner,sample,guild),sample.at[2]);
  if((at-hero).quadLength()>range*range)
    return;
  const auto* from=owner.findPoint(data.points.name[sample.from],false);
  const auto* to=owner.findPoint(data.points.name[sample.to],false);
  const auto delta=to->groundPos-from->groundPos;
  const float len=std::hypot(delta.x,delta.z);
  if(len<1.f)
    return;
  const Vec3 dir(delta.x/len,0,delta.z/len),side(-dir.z,0,dir.x);
  const auto instance=owner.rules().findSymbolIndex(data.npcs.id[i]);
  const auto* model=owner.findNpcByInstance(instance);
  if(!model || !model->visualSkeleton())
    throw std::runtime_error("walking resident needs its native template skeleton");
  // The movement collision query omits simplified actors. On an approach those same
  // actors can become solid before rendering, so include their occupied volumes now.
  struct Occupant { Vec3 at; float radius,height; };
  std::vector<Occupant> occupied;
  owner.detectNpc(at,600.f,[&](Npc& other) {
    if(const auto* box=other.bBoxCol()) {
      float r=std::max({std::abs(box[0].x),std::abs(box[1].x),std::abs(box[0].z),std::abs(box[1].z)});
      occupied.push_back({other.position(),r,box[1].y-box[0].y});
      }
    });
  // Probe the live floor and template capsule before constructing a script instance.
  // Prefer a place behind the walker in front, on this same edge.
  const auto spot=[&]() -> std::optional<Vec3> {
    auto capsule=owner.physic()->addGhostObj(model->visualSkeleton());
    capsule.setRotation(std::atan2(dir.z,dir.x)*180.f/std::numbers::pi_v<float>);
    const float radius=capsule.radiusXZ();
    const float width=2.f*radius+15.f;
    const auto& values=owner.rules().guildVal();
    const float step=float(values.step_height[guild]>0 ? values.step_height[guild] : 50);
    const float slope=std::cos(float(values.slide_angle[guild])*std::numbers::pi_v<float>/180.f);
    for(const auto offset:{Vec3(),dir*(-width),side*width,side*(-width),dir*width}) {
      auto p=at+offset;
      const float along=Vec3::dotProduct(p-from->groundPos,dir);
      if(along<0 || along>len)
        continue;
      p.y=owner.groundProfile(from->groundPos,to->groundPos,guild).heightAt(p);
      const Vec3 up(0,step,0);
      if(offset!=Vec3() && owner.physic()->rayStatic(at+up,p+up).hasCol)
        continue;
      const auto floor=owner.physic()->landRay(p+up,2.f*step);
      if(!floor.hasCol || floor.n.y<=0 || floor.n.y<slope)
        continue;
      if(std::ranges::any_of(occupied,[&](const Occupant& other) {
        const auto d=floor.v-other.at;
        return d.y<other.height && -d.y<model->bBoxCol()[1].y-model->bBoxCol()[0].y &&
               std::hypot(d.x,d.z)<radius+other.radius+5.f;
        }))
        continue;
      capsule.setPosition(floor.v);
      if(!capsule.hasCollision())
        return floor.v;
      }
    return {};
    }();
  if(!spot)
    return;
  auto* npc=owner.addNpc(instance,*spot);
  npc->setDirection(dir);
  if(npc->navigationCapsule().x<=0 || npc->hasCollision())
    throw std::runtime_error("resident body differs from its placement capsule");
  auto end=gtime();
  end.addMilis(uint64_t(sim.s.stateEnd[i])*1000);
  const auto state=owner.rules().findFunction(data.stateNames.at(sim.s.state[i]));
  if(!npc->startState(state,data.points.name[sim.s.dest[i]],end,false))
    throw std::runtime_error("cannot start resident routine at handoff");
  npc->setWalkMode(WalkBit::WM_Walk);
  npc->aiPush(AiQueue::aiGoToPoint(*to));
  npc->updateTransform();
  transfer(npc);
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
  if(id==selected && transferred) {
    if(!actor)
      throw std::out_of_range("district resident has left the world");
    const auto p=actor->position();
    const auto goal=actor->navigationGoal();
    const auto* wp=actor->currentWayPoint();
    const auto state=actor->currentState();
    return {rows.key[id],state.isValid() ? owner.rules().symbolName(state.ptr) : std::string_view{},
            wp ? std::string_view(wp->name) : std::string_view{},goal.name,{},{},0,0,0,0,
            Society::NoObject,false,{p.x,p.y,p.z},{p.x,p.y,p.z}};
    }
  const auto nowMs=owner.time().toInt();
  advance(nowMs/1000);
  auto& sim=front->sim;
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
  out.write(uint32_t(3),front->sim.config.decisions,source,Society::serialize(front->sim),selected,transferred,owner.npcId(actor));
  }

std::unique_ptr<ResidentDistrict> ResidentDistrict::load(Serialize& in, World& owner) {
  if(!in.setEntry("worlds/",owner.name(),"/resident-district"))
    return {};
  uint32_t version=0;
  in.read(version);
  if(version<1 || version>3)
    throw std::runtime_error("unsupported resident district checkpoint");
  std::string source,checkpoint;
  bool decides=false;
  if(version>=2)
    in.read(decides);
  in.read(source,checkpoint);
  if(checkpoint.empty())
    throw std::runtime_error("missing resident district checkpoint");
  const auto config=decides ? decisionConfig() : std::filesystem::path{};
  if(decides && config.empty())
    throw std::runtime_error("resident district checkpoint requires its Society config");
  auto district=std::make_unique<ResidentDistrict>(owner,std::move(source),config,checkpoint);
  if(version==3) {
    uint32_t id,slot;
    bool claimed;
    in.read(id,claimed,slot);
    if(id!=Society::NoNpc)
      district->selectWalker(id);
    if(claimed) {
      auto* npc=owner.npcById(slot);
      if(id==Society::NoNpc || (slot!=Society::NoNpc && (!npc ||
         owner.rules().symbolName(npc->instanceSymbol())!=district->data.npcs.id[district->rows.clock[id]])))
        throw std::runtime_error("invalid resident body in checkpoint");
      district->transfer(npc);
      }
    }
  return district;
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
