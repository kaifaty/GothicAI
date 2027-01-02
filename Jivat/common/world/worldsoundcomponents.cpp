#include "worldsoundcomponents.h"
#include "world/worldsound_internal.h"

#include "resources.h"
#include "world.h"
#include "game/gamehost.h"
#include "sound/soundfx.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <future>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {
using namespace WorldEntities;
using Location=ComponentStream::SoundLocation;
using Cell=std::pair<int32_t,int32_t>;
using Clock=ComponentStream::Clock;
constexpr size_t   PcmLimit=16*1024*1024;
constexpr size_t   SampleLimit=256;
constexpr float    Warmup=2000.f;
constexpr float    Playback=800.f;
constexpr uint32_t InvalidSlot=0xFFFFFFFFu;
constexpr uint8_t  MaxBands=35; // ChunkId::Size (6400) << 33 < (1LL << 46) < 6400 << 34

Tempest::Vec3 point(const Location& src) noexcept {
  return {src.position.x,src.position.y,src.position.z};
  }

int minutes(float hour) noexcept {
  return int(hour)*60+int(hour*60)%60;
  }

const std::string& clipAt(const WorldEntities::Sound& sound,const gtime& time) {
  const int now=int(time.hour())*60+int(time.minute());
  return minutes(sound.startHour)<=now && now<minutes(sound.endHour) ? sound.clip : sound.alternate;
  }

// Use the smallest power-of-two grid that covers this source's reach in a
// single cell width. Even a very large radius needs just one index entry.
uint8_t scaleBand(float radius) noexcept {
  int64_t width=ChunkId::Size;
  uint8_t band=0;
  const double reach=double(float(radius+Warmup));
  while(double(width)<reach && width<(int64_t(1)<<46)) {
    width*=2;
    ++band;
    }
  return band;
  }

constexpr int64_t bandWidth(uint8_t band) noexcept {
  return int64_t(ChunkId::Size)<<band;
  }

Cell cell(const Tempest::Vec3& pos,int64_t width) noexcept {
  if(!std::isfinite(pos.x) || !std::isfinite(pos.z))
    return {0,0};
  return {int32_t(std::floor(pos.x/double(width))),int32_t(std::floor(pos.z/double(width)))};
  }

constexpr uint64_t packCell(int32_t cx,int32_t cz) noexcept {
  return (uint64_t(uint32_t(cx))<<32) | uint64_t(uint32_t(cz));
  }

constexpr uint64_t hashU64(uint64_t x) noexcept {
  x^=x>>30;
  x*=0xbf58476d1ce4e5b9ULL;
  x^=x>>27;
  x*=0x94d049bb133111ebULL;
  x^=x>>31;
  return x;
  }

struct FlatU64Map final {
  struct Slot final {
    uint64_t key=0;
    uint32_t value=InvalidSlot;
    uint32_t pad=0;
    };
  static_assert(sizeof(Slot)==16);
  static_assert(std::is_trivially_copyable_v<Slot>);

  std::vector<Slot> table;
  size_t            count=0;

  void reserve(size_t entries) {
    size_t need=64;
    while(need<entries*2) need<<=1;
    if(need>table.size()) rehash(need);
    }

  void rehash(size_t newCap) {
    std::vector<Slot> next(newCap);
    const size_t mask=newCap-1;
    for(const auto& s:table) {
      if(s.value==InvalidSlot) continue;
      size_t i=size_t(hashU64(s.key))&mask;
      while(next[i].value!=InvalidSlot) i=(i+1)&mask;
      next[i]=s;
      }
    table.swap(next);
    }

  uint32_t find(uint64_t key) const noexcept {
    if(table.empty()) return InvalidSlot;
    const size_t mask=table.size()-1;
    size_t i=size_t(hashU64(key))&mask;
    while(table[i].value!=InvalidSlot) {
      if(table[i].key==key) return table[i].value;
      i=(i+1)&mask;
      }
    return InvalidSlot;
    }

  void insertOrAssign(uint64_t key,uint32_t val) {
    if(table.empty())
      rehash(64);
    else if((count+1)*2>table.size())
      rehash(table.size()*2);
    const size_t mask=table.size()-1;
    size_t i=size_t(hashU64(key))&mask;
    while(table[i].value!=InvalidSlot) {
      if(table[i].key==key) {
        table[i].value=val;
        return;
        }
      i=(i+1)&mask;
      }
    table[i]=Slot{key,val,0};
    ++count;
    }

  // Knuth Algorithm R backward-shift deletion: zero tombstones.
  bool erase(uint64_t key) noexcept {
    if(table.empty()) return false;
    const size_t mask=table.size()-1;
    size_t i=size_t(hashU64(key))&mask;
    while(table[i].value!=InvalidSlot) {
      if(table[i].key==key) {
        size_t hole=i;
        size_t next=(hole+1)&mask;
        while(table[next].value!=InvalidSlot) {
          const size_t home=size_t(hashU64(table[next].key))&mask;
          if(((hole-home)&mask)<((next-home)&mask)) {
            table[hole]=table[next];
            hole=next;
            }
          next=(next+1)&mask;
          }
        table[hole]=Slot{};
        --count;
        return true;
        }
      i=(i+1)&mask;
      }
    return false;
    }

  void clear() noexcept {
    for(auto& s:table) s=Slot{};
    count=0;
    }
  };

struct TransparentStringHash final {
  using is_transparent=void;
  size_t operator()(std::string_view sv) const noexcept { return std::hash<std::string_view>{}(sv); }
  size_t operator()(const std::string& s) const noexcept { return std::hash<std::string_view>{}(s); }
  size_t operator()(const char* s) const noexcept { return std::hash<std::string_view>{}(s); }
  };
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
    uint32_t waterVersion=0; // of the answer below
    bool     replaced=false;
    };
  struct Read {
    std::weak_ptr<Clip> clip;
    std::future<SoundFx::Buffer> result;
    };
  struct Entry {
    Id             id{};
    Location       location{};
    int32_t        cellX=0;
    int32_t        cellZ=0;
    uint32_t       seenStamp=0;
    uint32_t       gridPos=InvalidSlot;
    uint32_t       ticketPos=InvalidSlot;
    uint32_t       sourcePos=InvalidSlot;
    Stream::Ticket ticket=0;
    uint8_t        band=0;
    bool           hasLocation=false;
    bool           hasTicket=false;
    bool           ticketAudible=false;
    bool           hasSource=false;
    std::string    ticketError;
    Source         source;
    };
  struct Candidate final {
    uint32_t slot=InvalidSlot;
    uint32_t order=0;
    Id       id{};
    bool     audible=false;
    };
  struct PendingCancel final {
    Id             id{};
    Stream::Ticket ticket=0;
    uint32_t       slot=InvalidSlot;
    };
  struct SpatialBand final {
    FlatU64Map                          cells;
    std::vector<std::vector<uint32_t>>  buckets;
    std::vector<uint32_t>               freeBuckets;
    size_t                              sourceCount=0;

    const std::vector<uint32_t>* findCell(int32_t cx,int32_t cz) const noexcept {
      const uint32_t idx=cells.find(packCell(cx,cz));
      return idx!=InvalidSlot ? &buckets[idx] : nullptr;
      }

    uint32_t insert(int32_t cx,int32_t cz,uint32_t slot) {
      const uint64_t key=packCell(cx,cz);
      uint32_t idx=cells.find(key);
      if(idx==InvalidSlot) {
        if(!freeBuckets.empty()) {
          idx=freeBuckets.back();
          freeBuckets.pop_back();
          } else {
          idx=uint32_t(buckets.size());
          buckets.emplace_back();
          if(freeBuckets.capacity()<buckets.size())
            freeBuckets.reserve(buckets.capacity());
          }
        cells.insertOrAssign(key,idx);
        }
      auto& vec=buckets[idx];
      const uint32_t pos=uint32_t(vec.size());
      vec.push_back(slot);
      ++sourceCount;
      return pos;
      }

    void erase(int32_t cx,int32_t cz,uint32_t slot,std::vector<Entry>& entries) noexcept {
      const uint64_t key=packCell(cx,cz);
      const uint32_t idx=cells.find(key);
      if(idx==InvalidSlot) return;
      auto& vec=buckets[idx];
      const uint32_t pos=entries[slot].gridPos;
      if(pos<vec.size() && vec[pos]==slot) {
        const uint32_t lastSlot=vec.back();
        vec[pos]=lastSlot;
        entries[lastSlot].gridPos=pos;
        vec.pop_back();
        entries[slot].gridPos=InvalidSlot;
        --sourceCount;
        if(vec.empty()) {
          cells.erase(key);
          freeBuckets.push_back(idx);
          }
        }
      }

    void clear() noexcept {
      for(auto& s:cells.table) {
        if(s.value!=InvalidSlot) {
          buckets[s.value].clear();
          freeBuckets.push_back(s.value);
          s=FlatU64Map::Slot{};
          }
        }
      cells.count=0;
      sourceCount=0;
      }
    };

  WorldEntities::Simulation& game;
  Tempest::SoundDevice* device;
  WorldSound* live;
  Stats counters;

  FlatU64Map                          idToSlot;
  std::vector<Entry>                  entries;
  std::vector<uint32_t>               freeSlots;
  std::vector<uint32_t>               activeTicketSlots;
  std::vector<uint32_t>               activeSourceSlots;
  size_t                              locationCount=0;
  std::array<SpatialBand,MaxBands>    bands;
  uint64_t                            activeBandsMask=0;
  uint32_t                            currentStamp=0;

  std::vector<Location>               changes;
  std::vector<Candidate>              order;
  std::vector<PendingCancel>          cancelScratch;
  std::unordered_map<std::string,std::shared_ptr<Clip>,TransparentStringHash,std::equal_to<>> clips;
  std::unordered_map<std::string,SoundFx::Buffer,TransparentStringHash,std::equal_to<>>       buffers;
  Read read;

  Impl(WorldEntities::Simulation& game,Tempest::SoundDevice* device,WorldSound* live):game(game),device(device),live(live) {}

  uint32_t findSlot(Id id) const noexcept {
    return idToSlot.find(id.raw);
    }

  uint32_t getOrCreateSlot(Id id) {
    const uint32_t existing=idToSlot.find(id.raw);
    if(existing!=InvalidSlot) return existing;
    uint32_t slot=InvalidSlot;
    if(!freeSlots.empty()) {
      slot=freeSlots.back();
      freeSlots.pop_back();
      } else {
      slot=uint32_t(entries.size());
      entries.emplace_back();
      if(freeSlots.capacity()<entries.size())
        freeSlots.reserve(entries.capacity());
      }
    Entry& e=entries[slot];
    e.id=id;
    idToSlot.insertOrAssign(id.raw,slot);
    return slot;
    }

  void maybeFreeSlot(uint32_t slot) noexcept {
    Entry& e=entries[slot];
    if(e.hasLocation || e.hasTicket || e.hasSource) return;
    if(!e.id.valid()) return;
    idToSlot.erase(e.id.raw);
    e.id={};
    e.location={};
    e.cellX=0;
    e.cellZ=0;
    e.seenStamp=0;
    e.gridPos=InvalidSlot;
    e.ticketPos=InvalidSlot;
    e.sourcePos=InvalidSlot;
    e.ticket=0;
    e.band=0;
    e.ticketAudible=false;
    e.ticketError.clear();
    e.source={};
    freeSlots.push_back(slot);
    }

  void addActiveTicket(uint32_t slot) {
    Entry& e=entries[slot];
    e.hasTicket=true;
    e.ticketPos=uint32_t(activeTicketSlots.size());
    activeTicketSlots.push_back(slot);
    }

  void removeActiveTicketAt(size_t idx) noexcept {
    const uint32_t slot=activeTicketSlots[idx];
    const uint32_t lastSlot=activeTicketSlots.back();
    activeTicketSlots[idx]=lastSlot;
    entries[lastSlot].ticketPos=uint32_t(idx);
    activeTicketSlots.pop_back();
    Entry& e=entries[slot];
    e.hasTicket=false;
    e.ticketPos=InvalidSlot;
    e.ticket=0;
    e.ticketAudible=false;
    e.ticketError.clear();
    }

  void removeActiveTicket(uint32_t slot) noexcept {
    const uint32_t pos=entries[slot].ticketPos;
    if(pos<activeTicketSlots.size() && activeTicketSlots[pos]==slot)
      removeActiveTicketAt(pos);
    }

  void addActiveSource(uint32_t slot) {
    Entry& e=entries[slot];
    e.hasSource=true;
    e.sourcePos=uint32_t(activeSourceSlots.size());
    activeSourceSlots.push_back(slot);
    }

  void removeActiveSource(uint32_t slot) noexcept {
    const uint32_t pos=entries[slot].sourcePos;
    if(pos<activeSourceSlots.size() && activeSourceSlots[pos]==slot) {
      const uint32_t lastSlot=activeSourceSlots.back();
      activeSourceSlots[pos]=lastSlot;
      entries[lastSlot].sourcePos=pos;
      activeSourceSlots.pop_back();
      }
    Entry& e=entries[slot];
    e.hasSource=false;
    e.sourcePos=InvalidSlot;
    }

  void unlinkLocation(uint32_t slot) noexcept {
    Entry& e=entries[slot];
    if(!e.hasLocation) return;
    auto& band=bands[e.band];
    band.erase(e.cellX,e.cellZ,slot,entries);
    if(band.sourceCount==0)
      activeBandsMask&=~(uint64_t(1)<<e.band);
    e.hasLocation=false;
    --locationCount;
    }

  void linkLocation(uint32_t slot,const Location& src,uint8_t newBand,int32_t cx,int32_t cz) {
    auto& band=bands[newBand];
    const uint32_t pos=band.insert(cx,cz,slot);
    activeBandsMask|=(uint64_t(1)<<newBand);
    Entry& e=entries[slot];
    e.location=src;
    e.band=newBand;
    e.cellX=cx;
    e.cellZ=cz;
    e.gridPos=pos;
    e.hasLocation=true;
    ++locationCount;
    }

  void resetLocationsAndTickets() noexcept {
    uint64_t mask=activeBandsMask;
    while(mask!=0) {
      const uint8_t b=uint8_t(std::countr_zero(mask));
      mask&=(mask-1);
      bands[b].clear();
      }
    activeBandsMask=0;
    locationCount=0;
    activeTicketSlots.clear();
    order.clear();
    for(uint32_t s=0;s<uint32_t(entries.size());++s) {
      Entry& e=entries[s];
      if(!e.id.valid()) continue;
      e.hasLocation=false;
      e.gridPos=InvalidSlot;
      e.location={};
      e.hasTicket=false;
      e.ticketPos=InvalidSlot;
      e.ticket=0;
      e.ticketAudible=false;
      e.ticketError.clear();
      maybeFreeSlot(s);
      }
    }

  void applyChanges(std::span<const Location> batch,Stream* stream,bool reset) {
    if(reset)
      resetLocationsAndTickets();
    for(const auto& src:batch) {
      if(!src.id.valid()) continue;
      uint32_t slot=findSlot(src.id);
      if(slot!=InvalidSlot) {
        Entry& e=entries[slot];
        if(e.hasTicket && stream!=nullptr && stream->status(e.ticket)==Stream::Status::Missing)
          removeActiveTicket(slot);
        if(src.radius<0) {
          if(e.hasLocation)
            unlinkLocation(slot);
          maybeFreeSlot(slot);
          continue;
          }
        const uint8_t newBand=scaleBand(src.radius);
        const auto [newCx,newCz]=cell(point(src),bandWidth(newBand));
        if(e.hasLocation) {
          if(e.band==newBand && e.cellX==newCx && e.cellZ==newCz) {
            e.location=src;
            continue;
            }
          unlinkLocation(slot);
          }
        linkLocation(slot,src,newBand,newCx,newCz);
        continue;
        }
      if(src.radius<0) continue;
      slot=getOrCreateSlot(src.id);
      const uint8_t newBand=scaleBand(src.radius);
      const auto [newCx,newCz]=cell(point(src),bandWidth(newBand));
      linkLocation(slot,src,newBand,newCx,newCz);
      }
    }

  void updateIndex(Stream& stream) {
    const bool reset=stream.soundChanges(changes);
    applyChanges(changes,&stream,reset);
    }

  void stop(Source& src) {
    if(src.voice) {
      src.voice.reset();
      ++counters.stopped;
      }
    src.clip.reset();
    }

  void collect() {
    if(!clips.empty())
      std::erase_if(clips,[](const auto& entry){ return entry.second.use_count()==1; });
    if(!buffers.empty()) {
      std::erase_if(buffers,[&](const auto& entry) {
        if(entry.second.use_count()!=1) return false;
        counters.pcm-=Tempest::SoundDevice::bufferSize(*entry.second);
        return true;
        });
      }
    }

  void release(Id id) {
    const uint32_t slot=findSlot(id);
    if(slot==InvalidSlot) return;
    Entry& e=entries[slot];
    if(!e.hasSource) return;
    stop(e.source);
    e.source={};
    removeActiveSource(slot);
    maybeFreeSlot(slot);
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
      if(device==nullptr && live==nullptr) throw std::runtime_error("no audio output");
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

    ++currentStamp;
    if(currentStamp==0) {
      for(auto& e:entries) e.seenStamp=0;
      currentStamp=1;
      }
    order.clear();

    if(enabled && std::isfinite(listener.x) && std::isfinite(listener.y) && std::isfinite(listener.z)) {
      uint64_t mask=activeBandsMask;
      while(mask!=0) {
        const uint8_t b=uint8_t(std::countr_zero(mask));
        mask&=(mask-1);
        const int64_t width=bandWidth(b);
        const auto [x,z]=cell(listener,width);
        const auto& band=bands[b];
        for(int dx=-1;dx<=1;++dx) {
          for(int dz=-1;dz<=1;++dz) {
            const int32_t nx=int32_t(int64_t(x)+dx);
            const int32_t nz=int32_t(int64_t(z)+dz);
            const auto* slots=band.findCell(nx,nz);
            if(slots==nullptr) continue;
            for(const uint32_t slot:*slots) {
              Entry& e=entries[slot];
              const float warm=e.location.radius+Warmup;
              const float dist=(point(e.location)-listener).quadLength();
              if(!(dist<warm*warm)) continue;
              const auto* inst=game.find(e.id);
              if(inst==nullptr || (!inst->sound.value() && !(e.hasSource && e.source.voice))) continue;
              const float audible=e.location.radius+Playback;
              const bool  isAudible=dist<audible*audible;
              if(e.seenStamp!=currentStamp) {
                e.seenStamp=currentStamp;
                order.push_back(Candidate{slot,e.location.order,e.id,isAudible});
                }
              }
            }
          }
        }
      }

    cancelScratch.clear();
    for(size_t i=0;i<activeTicketSlots.size();) {
      const uint32_t slot=activeTicketSlots[i];
      Entry& e=entries[slot];
      if(e.seenStamp==currentStamp) {
        ++i;
        continue;
        }
      cancelScratch.push_back(PendingCancel{e.id,e.ticket,slot});
      removeActiveTicketAt(i);
      }
    if(cancelScratch.size()>1) {
      std::sort(cancelScratch.begin(),cancelScratch.end(),
                [](const PendingCancel& a,const PendingCancel& b) noexcept { return a.id<b.id; });
      }
    for(const auto& c:cancelScratch) {
      stream.cancel(c.ticket);
      if(c.slot<entries.size() && entries[c.slot].id==c.id)
        maybeFreeSlot(c.slot);
      }

    // Admit audible sources first, preserve registration order within a band, and
    // break equal-order ties by ascending EntityId (matching std::map + stable_sort).
    std::sort(order.begin(),order.end(),[](const Candidate& a,const Candidate& b) noexcept {
      if(a.audible!=b.audible) return a.audible;
      if(a.order!=b.order) return a.order<b.order;
      return a.id<b.id;
      });
    for(const auto& c:order) {
      {
        const Entry& e=entries[c.slot];
        if(e.hasTicket && e.ticketAudible==c.audible) continue;
      }
      const auto ticket=stream.request(c.id,WorldEntities::Kind::Sound,
                                       {Stream::Reason::Listener,0,c.audible ? 1 : 0});
      if(ticket && c.slot<entries.size() && entries[c.slot].id==c.id) {
        Entry& e=entries[c.slot];
        if(!e.hasTicket)
          addActiveTicket(c.slot);
        e.ticket=ticket;
        e.ticketAudible=c.audible;
        e.ticketError.clear();
        }
      }
    }

  void update(Stream& stream,const gtime& time,Stream::Frame budget) {
    for(const auto& c:order) {
      if(c.slot>=entries.size() || entries[c.slot].id!=c.id) continue;
      Entry& e=entries[c.slot];
      if(!e.hasSource) {
        if(e.hasTicket && e.ticketError.empty() && stream.status(e.ticket)==Stream::Status::Failed) {
          e.ticketError=stream.error(e.ticket);
          ++counters.failures;
          }
        continue;
        }
      auto& src=e.source;
      const auto* statePtr=game.find(c.id);
      if(statePtr==nullptr) continue;
      const auto& state=*statePtr;
      if(live && live->water && src.waterVersion!=live->water->revision()) {
        src.waterVersion=live->water->revision();
        src.replaced=live->replacedByWater(clipAt(*src.description,time),point(e.location));
        }
      if(src.replaced) {
        stop(src);
        continue;
        }
      if(src.voice) {
        if(!c.audible || (src.description->mode==0 && !state.sound.value())) stop(src);
        else if(src.voice->isFinished()) {
          if(src.voice->loop) src.voice->play();
          else src.voice.reset();
          }
        else {
          src.voice->pos=point(e.location);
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
    for(const auto& c:order) {
      if(Clock::now()>=budget.until) break;
      if(c.slot>=entries.size() || entries[c.slot].id!=c.id) continue;
      Entry& e=entries[c.slot];
      if(!e.hasSource) continue;
      auto& src=e.source;
      if(src.replaced || !src.clip || !src.error.empty()) continue;
      prepare(src.clip);
      if(!src.clip->ready || !src.clip->error.empty() || src.voice || !c.audible) continue;
      const auto* statePtr=game.find(c.id);
      if(statePtr==nullptr || !statePtr->sound.value() || statePtr->soundReadyAt>game.time()) continue;
      play(c.id,src,point(e.location));
      if(--available==0) break;
      }
    }
  };

WorldSound::Components::Components(WorldEntities::Simulation& game,Tempest::SoundDevice* device,WorldSound* live)
  :impl(std::make_unique<Impl>(game,device,live)) {}

void WorldSound::Components::requestAt(Stream& stream,const Tempest::Vec3& listener,bool enabled) {
  impl->request(stream,listener,enabled);
  }

void WorldSound::Components::applyLocationChanges(std::span<const Stream::SoundLocation> batch,bool reset,Stream* stream) {
  impl->applyChanges(batch,stream,reset);
  }

void WorldSound::Components::snapshotOrder(std::vector<OrderedEntry>& out) const {
  out.clear();
  out.reserve(impl->order.size());
  for(const auto& c:impl->order)
    out.push_back(OrderedEntry{c.id,c.audible,c.order});
  }

void WorldSound::Components::snapshotTickets(std::vector<TicketSnapshot>& out) const {
  out.clear();
  out.reserve(impl->activeTicketSlots.size());
  for(const uint32_t slot:impl->activeTicketSlots) {
    const auto& e=impl->entries[slot];
    out.push_back(TicketSnapshot{e.id,e.ticket,e.ticketAudible});
    }
  std::sort(out.begin(),out.end(),[](const TicketSnapshot& a,const TicketSnapshot& b) noexcept {
    return a.id<b.id;
    });
  }

void WorldSound::Components::setLiveVoiceForTest(Id id,bool active) {
  if(active) {
    const uint32_t slot=impl->getOrCreateSlot(id);
    auto& e=impl->entries[slot];
    if(!e.hasSource)
      impl->addActiveSource(slot);
    if(!e.source.voice)
      e.source.voice=std::make_unique<WorldSound::Effect>();
    } else {
    const uint32_t slot=impl->findSlot(id);
    if(slot==InvalidSlot) return;
    auto& e=impl->entries[slot];
    if(!e.hasSource) return;
    e.source.voice.reset();
    if(!e.source.description && !e.source.clip && e.source.error.empty()) {
      impl->removeActiveSource(slot);
      impl->maybeFreeSlot(slot);
      }
    }
  }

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
      const uint32_t slot=impl->getOrCreateSlot(r.entity);
      auto& e=impl->entries[slot];
      if(!e.hasSource)
        impl->addActiveSource(slot);
      e.source.description={r.data,sound};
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
  stats.sources=impl->locationCount;
  stats.requested=impl->activeTicketSlots.size();
  stats.reading=impl->read.result.valid();
  for(const uint32_t slot:impl->activeSourceSlots) {
    const auto& src=impl->entries[slot].source;
    stats.voices+=bool(src.voice);
    stats.prepared+=src.clip && src.clip->ready && src.clip->error.empty();
    }
  return stats;
  }

std::string WorldSound::Components::error(Id id) const {
  const uint32_t slot=impl->findSlot(id);
  if(slot==InvalidSlot) return {};
  const auto& e=impl->entries[slot];
  if(e.hasTicket && !e.ticketError.empty()) return e.ticketError;
  if(!e.hasSource) return {};
  const auto& src=e.source;
  return !src.error.empty() || !src.clip ? src.error : src.clip->error;
  }
