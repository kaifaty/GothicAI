#include "worldsoundcomponents.h"
#include "world/worldsound_internal.h"

#include "resources.h"
#include "world.h"
#include "game/gamehost.h"
#include "sound/soundfx.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <future>
#include <stdexcept>

namespace {
using namespace WorldEntities;
using Location=ComponentStream::SoundLocation;
using Cell=std::pair<int32_t,int32_t>;
using Clock=ComponentStream::Clock;
constexpr size_t PcmLimit=16*1024*1024;
constexpr size_t SampleLimit=256;
constexpr float Warmup=2000.f;
constexpr float Playback=800.f;

Tempest::Vec3 point(const Location& src) {
  return {src.position.x,src.position.y,src.position.z};
  }

int minutes(float hour) {
  return int(hour)*60+int(hour*60)%60;
  }

const std::string& clipAt(const WorldEntities::Sound& sound,const gtime& time) {
  const int now=int(time.hour())*60+int(time.minute());
  return minutes(sound.startHour)<=now && now<minutes(sound.endHour) ? sound.clip : sound.alternate;
  }

// Use the smallest power-of-two grid that covers this source's reach in a
// single cell width. Even a very large radius needs just one index entry.
int64_t scale(const Location& source) {
  int64_t width=ChunkId::Size;
  while(double(width)<source.radius+Warmup && width<(int64_t(1)<<46)) width*=2;
  return width;
  }

Cell cell(const Tempest::Vec3& pos,int64_t width) {
  return {int32_t(std::floor(pos.x/double(width))),int32_t(std::floor(pos.z/double(width)))};
  }
}

struct WorldSound::Components::Impl {
  using Resource=Stream::Resource;
  using Description=WorldEntities::Sound;
  struct Clip {
    SoundFx::Candidates groups;
    size_t group=0,part=0;
    std::vector<SoundFx::Sample> samples;
    std::string error;
    bool ready=false;
    };
  struct Source {
    std::shared_ptr<const Description> description;
    std::shared_ptr<Clip> clip;
    std::unique_ptr<WorldSound::Effect> voice;
    std::string error;
    };
  struct Read {
    std::weak_ptr<Clip> clip;
    std::future<SoundFx::Buffer> result;
    };
  struct Request {
    Stream::Ticket ticket=0;
    bool audible=false;
    std::string error;
    };

  WorldEntities::Simulation& game;
  Tempest::SoundDevice* device;
  WorldSound* live;
  Stats counters;
  std::map<Id,Location> locations;
  std::map<int64_t,std::map<Cell,std::set<Id>>> grid;
  std::vector<Location> changes;
  std::map<Id,Request> tickets;
  std::map<Id,bool> inRange;
  std::vector<Id> order;
  std::map<Id,Source> sources;
  std::map<std::string,std::shared_ptr<Clip>> clips;
  std::map<std::string,SoundFx::Buffer> buffers;
  Read read;

  Impl(WorldEntities::Simulation& game,Tempest::SoundDevice* device,WorldSound* live):game(game),device(device),live(live) {}

  void updateIndex(Stream& stream) {
    if(stream.soundChanges(changes)) {
      grid.clear();
      locations.clear();
      tickets.clear();
      }
    for(const auto& src:changes) {
      if(auto it=tickets.find(src.id);it!=tickets.end() && stream.status(it->second.ticket)==Stream::Status::Missing)
        tickets.erase(it);
      if(auto it=locations.find(src.id);it!=locations.end()) {
        const auto width=scale(it->second);
        auto& cells=grid.at(width);
        auto bucket=cells.find(cell(point(it->second),width));
        bucket->second.erase(src.id);
        if(bucket->second.empty()) cells.erase(bucket);
        if(cells.empty()) grid.erase(width);
        locations.erase(it);
        }
      if(src.radius<0) continue;
      locations.emplace(src.id,src);
      const auto width=scale(src);
      grid[width][cell(point(src),width)].insert(src.id);
      }
    }

  void stop(Source& src) {
    if(src.voice) {
      src.voice.reset();
      ++counters.stopped;
      }
    src.clip.reset();
    }

  void collect() {
    std::erase_if(clips,[](const auto& entry){ return entry.second.use_count()==1; });
    std::erase_if(buffers,[&](const auto& entry) {
      if(entry.second.use_count()!=1) return false;
      counters.pcm-=Tempest::SoundDevice::bufferSize(*entry.second);
      return true;
      });
    }

  void release(Id id) {
    auto it=sources.find(id);
    if(it==sources.end()) return;
    stop(it->second);
    sources.erase(it);
    collect();
    }

  void fail(Clip& clip,const std::string& message) {
    clip.error=message;
    clip.samples.clear();
    clip.ready=true;
    ++counters.failures;
    }

  void accept(Clip& clip,SoundFx::Buffer sample) {
    const auto& group=clip.groups.at(clip.group);
    const auto& var=group.at(clip.part);
    if(sample) clip.samples.push_back({sample,var.vol,var.loop});
    // A missing root can still have an _A1. The first missing suffix ends
    // this group. Try uppercase or raw lookup only if no variant succeeded.
    if((sample || clip.part==0) && ++clip.part<group.size()) return;
    if(!clip.samples.empty()) clip.ready=true;
    else if(++clip.group==clip.groups.size()) fail(clip,"no playable sound variant");
    else clip.part=0;
    }

  void finish() {
    if(!read.result.valid() || read.result.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
    auto clip=read.clip.lock();
    if(!clip) {
      read={};
      ++counters.discarded;
      return;
      }
    try {
      auto sample=read.result.get();
      if(!sample) { accept(*clip,{}); return; }
      const auto bytes=Tempest::SoundDevice::bufferSize(*sample);
      if(bytes>PcmLimit-counters.pcm || buffers.size()>=SampleLimit) {
        fail(*clip,"sound PCM budget exceeded");
        return;
        }
      const auto& file=clip->groups[clip->group][clip->part].file;
      buffers.emplace(file,sample);
      counters.pcm+=bytes;
      counters.peakPcm=std::max(counters.peakPcm,counters.pcm);
      accept(*clip,sample);
      }
    catch(const std::exception& e) { fail(*clip,e.what()); }
    }

  void prepare(const std::shared_ptr<Clip>& clip) {
    if(clip->ready || read.result.valid()) return;
    try {
      const auto& file=clip->groups.at(clip->group).at(clip->part).file;
      if(auto it=buffers.find(file);it!=buffers.end()) { accept(*clip,it->second); return; }
      auto reader=Resources::soundReader(file);
      read.clip=clip;
      read.result=std::async(std::launch::async,[reader=std::move(reader),alive=read.clip]() -> SoundFx::Buffer {
        if(alive.expired()) return {};
        auto data=reader();
        if(data.isEmpty()) return {};
        return std::make_shared<Tempest::Sound>(std::move(data));
        });
      ++counters.reads;
      }
    catch(const std::exception& e) { fail(*clip,e.what()); }
    }

  void select(Source& src,const std::string& name) {
    if(name.empty()) { stop(src); return; }
    auto& clip=clips[name];
    if(!clip) {
      clip=std::make_shared<Clip>();
      clip->groups=SoundFx::candidates(name);
      if(clip->groups.empty()) fail(*clip,"unknown sound: "+name);
      }
    if(src.clip!=clip) {
      stop(src);
      src.error.clear();
      src.clip=clip;
      }
    }

  void play(Id id,Source& src,const Tempest::Vec3& pos) {
    const auto& desc=*src.description;
    const auto& samples=src.clip->samples;
    const auto& chosen=samples[size_t(std::rand())%samples.size()];
    try {
      auto voice=std::make_unique<WorldSound::Effect>();
      voice->eff=device ? device->load(*chosen.sound) : GameHost::inst().loadSound(live->game,*chosen.sound);
      voice->ambient=desc.ambient || !desc.obstruction;
      if(voice->isEmpty()) throw std::runtime_error("empty device voice");
      voice->eff.setPosition(pos);
      voice->pos=pos;
      voice->eff.setMaxDistance(desc.radius);
      voice->maxDist=desc.radius;
      voice->loop=chosen.loop;
      voice->setVolume(chosen.volume);
      voice->play();
      src.voice=std::move(voice);
      ++counters.starts;
      const uint64_t variation=uint64_t(std::max(desc.variation,0.f)*1000);
      const uint64_t delay=uint64_t(std::max(desc.delay,0.f)*1000)+(variation ? uint64_t(std::rand())%variation : 0);
      game.soundStarted(id,desc.mode==0,delay);
      }
    catch(const std::exception& e) {
      src.error=e.what();
      ++counters.failures;
      }
    }

  void request(Stream& stream,const Tempest::Vec3& listener,bool enabled) {
    updateIndex(stream);
    if(device) device->setListenerPosition(listener);
    inRange.clear();
    if(enabled) for(const auto& [width,cells]:grid) {
      const auto [x,z]=cell(listener,width);
      for(int dx=-1;dx<=1;++dx)
        for(int dz=-1;dz<=1;++dz) {
          auto it=cells.find({x+dx,z+dz});
          if(it==cells.end()) continue;
          for(auto id:it->second) {
            const auto active=sources.find(id);
            if(!game.find(id)->sound.value() && (active==sources.end() || !active->second.voice)) continue;
            const auto& loc=locations.at(id);
            const auto dist=(point(loc)-listener).quadLength();
            const auto warm=loc.radius+Warmup, audible=loc.radius+Playback;
            if(dist<warm*warm) inRange[id]=dist<audible*audible;
            }
          }
      }
    std::erase_if(tickets,[&](const auto& entry) {
      if(inRange.contains(entry.first)) return false;
      stream.cancel(entry.second.ticket);
      return true;
      });

    // Admit audible sources first, and preserve registration order within a band.
    order.clear();
    for(const auto& [id,audible]:inRange) order.push_back(id);
    std::stable_sort(order.begin(),order.end(),[&](Id a,Id b) {
      if(inRange.at(a)!=inRange.at(b)) return inRange.at(a);
      return locations.at(a).order<locations.at(b).order;
      });
    for(auto id:order) {
      auto existing=tickets.find(id);
      if(existing!=tickets.end() && existing->second.audible==inRange.at(id)) continue;
      const auto ticket=stream.request(id,WorldEntities::Kind::Sound,
                                       {Stream::Reason::Listener,0,inRange.at(id) ? 1 : 0});
      if(ticket) tickets[id]={ticket,inRange.at(id),{}};
      }
    }

  void update(Stream& stream,const gtime& time,Stream::Frame budget) {
    for(auto id:order) {
      auto it=sources.find(id);
      if(it==sources.end()) {
        auto req=tickets.find(id);
        if(req!=tickets.end() && req->second.error.empty() && stream.status(req->second.ticket)==Stream::Status::Failed) {
          req->second.error=stream.error(req->second.ticket);
          ++counters.failures;
          }
        continue;
        }
      auto& src=it->second;
      const auto& state=*game.find(id);
      if(src.voice) {
        if(!inRange.at(id) || (src.description->mode==0 && !state.sound.value())) stop(src);
        else if(src.voice->isFinished()) {
          if(src.voice->loop) src.voice->play();
          else src.voice.reset();
          }
        else {
          src.voice->pos=point(locations.at(id));
          src.voice->eff.setPosition(src.voice->pos);
          if(live) live->tickSlot(*src.voice);
          }
        }
      if(state.sound.value()) select(src,clipAt(*src.description,time));
      else if(!src.voice) src.clip.reset();
      }
    // Withdraw before consuming a completed read, even when the new listener
    // needs a different instance of the same file after a teleport.
    collect();
    finish();
    unsigned available=2;
    for(auto id:order) {
      if(Clock::now()>=budget.until) break;
      auto it=sources.find(id);
      if(it==sources.end()) continue;
      auto& src=it->second;
      if(!src.clip || !src.error.empty()) continue;
      prepare(src.clip);
      if(!src.clip->ready || !src.clip->error.empty() || src.voice || !inRange.at(id)) continue;
      const auto& state=*game.find(id);
      if(!state.sound.value() || state.soundReadyAt>game.time()) continue;
      play(id,src,point(locations.at(id)));
      if(--available==0) break;
      }
    }
  };

WorldSound::Components::Components(WorldEntities::Simulation& game,Tempest::SoundDevice& device)
  :impl(std::make_unique<Impl>(game,&device,nullptr)) {}

WorldSound::Components::Components(WorldSound& sound)
  :impl(std::make_unique<Impl>(sound.owner.components(),nullptr,&sound)) {}

void WorldSound::Components::request(Stream& stream) {
  if(!impl->live) throw std::logic_error("session listener required");
  impl->request(stream,impl->live->plPos,impl->live->worldSoundsEnabled);
  }

void WorldSound::Components::update(Stream& stream,const gtime& time,Stream::Frame budget) {
  impl->update(stream,time,budget);
  }

WorldSound::Components::~Components()=default;

WorldSound::Components::Stream::Owner WorldSound::Components::owner() {
  return {
    [this](const Stream::Resource& r,const WorldEntities::Instance&) {
      auto* sound=std::get_if<WorldEntities::Sound>(r.data.get());
      if(!sound) throw std::invalid_argument("invalid sound component");
      impl->sources[r.entity].description={r.data,sound};
      },
    [this](const Stream::Resource& r,WorldEntities::Simulation*){ impl->release(r.entity); }
    };
  }

void WorldSound::Components::tick(Stream& stream,const Tempest::Vec3& listener,const gtime& time,Stream::Frame budget) {
  impl->request(stream,listener,true);
  stream.pump(budget);
  update(stream,time,budget);
  }

WorldSound::Components::Stats WorldSound::Components::stats() const {
  auto stats=impl->counters;
  stats.sources=impl->locations.size();
  stats.requested=impl->tickets.size();
  stats.reading=impl->read.result.valid();
  for(const auto& [id,src]:impl->sources) {
    stats.voices+=bool(src.voice);
    stats.prepared+=src.clip && src.clip->ready && src.clip->error.empty();
    }
  return stats;
  }

std::string WorldSound::Components::error(Id id) const {
  auto ticket=impl->tickets.find(id);
  if(ticket!=impl->tickets.end() && !ticket->second.error.empty()) return ticket->second.error;
  auto it=impl->sources.find(id);
  if(it==impl->sources.end()) return {};
  const auto& src=it->second;
  return !src.error.empty() || !src.clip ? src.error : src.clip->error;
  }
