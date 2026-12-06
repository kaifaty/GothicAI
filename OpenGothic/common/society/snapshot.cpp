#include "core.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace Society {
namespace {

constexpr std::string_view Magic = "GSOCCKPT";
constexpr uint32_t VersionV1 = 1;
constexpr uint32_t VersionV2 = 2;
constexpr uint32_t Version   = 3;
constexpr size_t QueueRecordBytesV1 = sizeof(Time)+sizeof(uint64_t)+sizeof(uint32_t)+sizeof(uint8_t);
constexpr size_t QueueRecordBytesV2 = sizeof(SimTime)+sizeof(Seq)+sizeof(uint32_t)+sizeof(uint8_t);
constexpr Time MaxTime = NeverSimTime-1;
constexpr Time NeverV1 = std::numeric_limits<Time>::max();

void require(bool valid, const char* reason) {
  if(!valid)
    throw std::invalid_argument(std::string("society checkpoint: ")+reason);
  }

struct Writer {
  std::string bytes;

  template<class T>
  void scalar(T value) {
    uint64_t number = 0;
    if constexpr(std::is_same_v<T,double>)
      number = std::bit_cast<uint64_t>(value);
    else if constexpr(std::is_same_v<T,float>)
      number = std::bit_cast<uint32_t>(value);
    else
      number = std::make_unsigned_t<T>(value);
    for(size_t i=0; i<sizeof(T); ++i)
      bytes.push_back(char(uint8_t(number>>(8*i))));
    }

  template<class T>
  void array(const std::vector<T>& data, size_t count) {
    require(data.size()==count,"state size does not match the world");
    for(T value:data)
      scalar(value);
    }

  void queue(const std::vector<Pending>& data, uint64_t count) {
    require(data.size()==count,"queue size does not match the schedule counters");
    for(const auto& p:data) {
      scalar(p.time);
      scalar(p.seq);
      scalar(p.npc);
      scalar(uint8_t(p.kind));
      }
    }
  };

struct Reader {
  std::string_view bytes;

  template<class T>
  void scalar(T& value) {
    require(bytes.size()>=sizeof(T),"truncated field");
    uint64_t number = 0;
    for(size_t i=0; i<sizeof(T); ++i)
      number |= uint64_t(uint8_t(bytes[i]))<<(8*i);
    if constexpr(std::is_same_v<T,double>)
      value = std::bit_cast<double>(number);
    else if constexpr(std::is_same_v<T,float>)
      value = std::bit_cast<float>(uint32_t(number));
    else
      value = std::bit_cast<T>(std::make_unsigned_t<T>(number));
    bytes.remove_prefix(sizeof(T));
    }

  template<class T>
  void array(std::vector<T>& data, size_t count) {
    require(count<=bytes.size()/sizeof(T),"truncated state array");
    data.resize(count);
    for(auto& value:data)
      scalar(value);
    }

  void queueV2(std::vector<Pending>& data, uint64_t count) {
    require(count<=bytes.size()/QueueRecordBytesV2,"truncated event queue");
    data.resize(size_t(count));
    for(auto& p:data) {
      uint8_t kind = 0;
      scalar(p.time);
      scalar(p.seq);
      scalar(p.npc);
      scalar(kind);
      require(kind<=Pending::Recheck,"unknown event kind");
      p.kind = Pending::Kind(kind);
      }
    }

  void queueV1(std::vector<Pending>& data, uint64_t count) {
    require(count<=bytes.size()/QueueRecordBytesV1,"truncated event queue");
    data.resize(size_t(count));
    for(auto& p:data) {
      Time t = 0;
      uint64_t seq = 0;
      uint8_t kind = 0;
      scalar(t);
      scalar(seq);
      scalar(p.npc);
      scalar(kind);
      require(kind<=Pending::Recheck && t>=0 && t<=MaxTime && seq<=std::numeric_limits<Seq>::max(),"invalid v1 event");
      p.time = SimTime(t);
      p.seq  = Seq(seq);
      p.kind = Pending::Kind(kind);
      }
    }
  };

template<class Codec, class S>
void transferV2(Codec& io, S& s, const World& w, bool decisions, size_t npcs) {
  const size_t n = needCount(w);
  const size_t needing = n!=0 ? npcs : 0;
  const size_t needs = npcs*n;
  const size_t zoneBytes = npcs*needZoneStride(n);
  const size_t choosing = decisions ? npcs : 0;
  io.scalar(s.now);
  io.scalar(s.seq);
  io.scalar(s.queueSeq);
  io.scalar(s.processed);
  io.scalar(s.emitted);
  io.scalar(s.decisions);
  for(auto& word:s.rng.s)
    io.scalar(word);
  require(s.processed<=s.seq && s.seq<=uint64_t(MaxTime) && s.queueSeq<=s.seq,"invalid schedule counters");
  io.array(s.place,npcs);
  io.array(s.dest,npcs);
  io.array(s.depart,npcs);
  io.array(s.arrive,npcs);
  io.array(s.bodySeq,npcs);
  io.array(s.entry,npcs);
  io.array(s.stateEntry,npcs);
  io.array(s.stateEnd,npcs);
  io.array(s.state,npcs);
  io.array(s.stateStart,npcs);
  io.array(s.flags,npcs);
  io.array(s.needLevel,needs);
  io.array(s.needZones,zoneBytes);
  io.array(s.needState,needing);
  io.array(s.needSince,needing);
  io.array(s.needSeq,needing);
  io.array(s.needAt,needing);
  io.array(s.mode,choosing);
  io.array(s.want,choosing);
  io.array(s.deferred,choosing);
  io.array(s.actType,choosing);
  io.array(s.actKind,choosing);
  io.array(s.actPoint,choosing);
  io.array(s.actObject,choosing);
  io.array(s.actBegin,choosing);
  io.array(s.actMin,choosing);
  io.array(s.actEnd,choosing);
  io.array(s.actFinish,choosing);
  io.array(s.actSeq,choosing);
  io.array(s.recheckSeq,choosing);
  io.array(s.objectUse,decisions ? w.objects.size() : 0);
  io.array(s.pointUse,decisions ? w.points.size() : 0);
  io.array(s.routineTarget,choosing);
  io.array(s.routineKind,choosing);
  io.array(s.routineWait,choosing);
  io.array(s.forecastFor,choosing);
  if constexpr(std::is_same_v<Codec,Writer>)
    io.queue(s.queue,s.seq-s.processed);
  else
    io.queueV2(s.queue,s.seq-s.processed);
  }

void readV1(Reader& io, State& s, const World& w, bool decisions) {
  const size_t npcs = w.npcs.size();
  const size_t n = needCount(w);
  const size_t needing = n!=0 ? npcs : 0;
  const size_t needs = npcs*n;
  const size_t choosing = decisions ? npcs : 0;
  const auto readTimeArr = [&](std::vector<SimTime>& out, size_t count, bool allowUnset, bool allowNever) {
    std::vector<Time> raw;
    io.array(raw,count);
    out.resize(count);
    for(size_t i=0; i<count; ++i) {
      if(allowUnset && raw[i]==-1)
        out[i] = NoSimTime;
      else if(allowNever && raw[i]==NeverV1)
        out[i] = NeverSimTime;
      else {
        require(raw[i]>=0 && raw[i]<=MaxTime,"invalid v1 time");
        out[i] = SimTime(raw[i]);
        }
      }
    };
  const auto readSeqArr = [&](std::vector<Seq>& out, size_t count) {
    std::vector<uint64_t> raw;
    io.array(raw,count);
    out.resize(count);
    for(size_t i=0; i<count; ++i) {
      require(raw[i]<=std::numeric_limits<Seq>::max(),"invalid v1 sequence");
      out[i] = Seq(raw[i]);
      }
    };

  io.scalar(s.now);
  io.scalar(s.seq);
  io.scalar(s.processed);
  io.scalar(s.emitted);
  io.scalar(s.decisions);
  for(auto& word:s.rng.s)
    io.scalar(word);
  require(s.processed<=s.seq && s.seq<=std::numeric_limits<Seq>::max() && s.seq<=uint64_t(MaxTime),"invalid schedule counters");
  s.queueSeq = Seq(s.seq);
  io.array(s.place,npcs);
  io.array(s.dest,npcs);
  readTimeArr(s.depart,npcs,false,false);
  readTimeArr(s.arrive,npcs,false,false);
  readSeqArr(s.bodySeq,npcs);
  io.array(s.entry,npcs);
  io.array(s.stateEntry,npcs);
  readTimeArr(s.stateEnd,npcs,false,false);
  io.array(s.state,npcs);
  readTimeArr(s.stateStart,npcs,false,false);
  io.array(s.flags,npcs);
  io.array(s.needLevel,needs);
  std::vector<double> legacyRate, legacyDecay;
  std::vector<uint8_t> legacyZone;
  io.array(legacyRate,needs);
  io.array(legacyDecay,needs);
  io.array(legacyZone,needs);
  for(size_t i=0; i<needs; ++i)
    require(std::isfinite(legacyRate[i]) && std::isfinite(legacyDecay[i]) && legacyDecay[i]>=0 && legacyZone[i]<=2,
            "invalid v1 need state");
  if(needing!=0) {
    s.needZones.assign(npcs*needZoneStride(n),0);
    s.needState.resize(npcs,NoState);
    for(uint32_t i=0; i<npcs; ++i) {
      for(size_t k=0; k<n; ++k)
        setNeedZone(s,n,i,k,legacyZone[size_t(i)*n+k]);
      if(w.npcNeeds[i]!=0) {
        s.needState[i] = s.state[i];
        if((s.flags[i] & Moving)!=0)
          s.flags[i] = uint8_t(s.flags[i] | NeedMoving);
        } else {
        s.flags[i] = uint8_t(s.flags[i] | NeedInactive);
        }
      }
    }
  readTimeArr(s.needSince,needing,false,false);
  readSeqArr(s.needSeq,needing);
  readTimeArr(s.needAt,needing,false,false);
  io.array(s.mode,choosing);
  io.array(s.want,choosing);
  io.array(s.deferred,choosing);
  io.array(s.actType,choosing);
  io.array(s.actKind,choosing);
  io.array(s.actPoint,choosing);
  io.array(s.actObject,choosing);
  readTimeArr(s.actBegin,choosing,true,false);
  readTimeArr(s.actMin,choosing,false,true);
  readTimeArr(s.actEnd,choosing,false,true);
  io.array(s.actFinish,choosing);
  readSeqArr(s.actSeq,choosing);
  readSeqArr(s.recheckSeq,choosing);
  io.array(s.objectUse,decisions ? w.objects.size() : 0);
  io.array(s.pointUse,decisions ? w.points.size() : 0);
  io.array(s.routineTarget,choosing);
  io.array(s.routineKind,choosing);
  io.array(s.routineWait,choosing);
  readTimeArr(s.forecastFor,choosing,true,false);
  io.queueV1(s.queue,s.seq-s.processed);
  }

bool validTime(Time t) {
  return t>=0 && t<=MaxTime;
  }

bool slotHasNeeds(const State& s, const World& w, uint32_t i) {
  if(i<w.npcs.size())
    return w.npcNeeds[i]!=0;
  return (s.guests[i-w.npcs.size()].flags & (Guest::Active | Guest::HasNeeds))==(Guest::Active | Guest::HasNeeds);
  }

bool slotDecides(const State& s, const World& w, uint32_t i) {
  if(i<w.npcs.size())
    return decides(w,i);
  return (s.guests[i-w.npcs.size()].flags & (Guest::Active | Guest::Decider))==(Guest::Active | Guest::Decider);
  }

void validateQueue(const State& s, const World& w, bool decisions) {
  enum : uint8_t { Body = 1, Need = 2, Activity = 4, Recheck = 8 };
  const size_t total = s.place.size();
  std::vector<uint8_t> active(total);
  std::vector<Seq> serial;
  serial.reserve(s.queue.size());
  for(const auto& p:s.queue) {
    require(p.npc<total && validTime(p.time) && p.time>=s.now && p.seq<s.queueSeq,"invalid scheduled event");
    serial.push_back(p.seq);
    const auto i = p.npc;
    const auto key = p.seq+1;
    if(p.kind==Pending::Arrival || p.kind==Pending::Settle) {
      if(s.bodySeq[i]==key) {
        const bool moving = (s.flags[i] & Moving)!=0;
        require((p.kind==Pending::Arrival)==moving && (!moving || s.arrive[i]==p.time),"invalid body event");
        active[i] |= Body;
        }
      }
    else if(p.kind==Pending::Need) {
      require(!s.needSeq.empty() && (s.needSeq[i]!=key || slotHasNeeds(s,w,i)),"unexpected need event");
      if(s.needSeq[i]==key) {
        require(s.needAt[i]==p.time,"invalid need event time");
        active[i] |= Need;
        }
      }
    else if(p.kind==Pending::Activity || p.kind==Pending::Recheck) {
      require(decisions && (i<w.npcs.size() ? decides(w,i) : (s.guests[i-w.npcs.size()].flags & Guest::Decider)!=0),
              "unexpected decision event");
      if(p.kind==Pending::Activity && s.actSeq[i]==key)
        active[i] |= Activity;
      if(p.kind==Pending::Recheck && s.recheckSeq[i]==key)
        active[i] |= Recheck;
      }
    else if(p.kind==Pending::RoutineChange)
      require(i<w.npcs.size() && w.entryCount(i)!=0,"unexpected routine event");
    }
  std::sort(serial.begin(),serial.end());
  require(std::adjacent_find(serial.begin(),serial.end())==serial.end(),"duplicate event sequence");
  require(std::is_heap(s.queue.begin(),s.queue.end(),detail::later),"invalid event heap");
  for(size_t i=0; i<active.size(); ++i) {
    require(bool(active[i] & Body)==(s.bodySeq[i]!=0),"missing body event");
    if(!s.needSeq.empty())
      require(bool(active[i] & Need)==(s.needSeq[i]!=0),"missing need event");
    if(decisions)
      require(bool(active[i] & Activity)==(s.actSeq[i]!=0) && bool(active[i] & Recheck)==(s.recheckSeq[i]!=0),
              "missing decision event");
    }
  }

void validateActors(const State& s, const World& w, bool decisions) {
  require(validTime(s.now) && s.now>=w.startTime(),"invalid world time");
  require(std::any_of(s.rng.s.begin(),s.rng.s.end(),[](uint64_t value) { return value!=0; }),"invalid RNG state");
  const size_t total = w.npcs.size()+s.guests.size();
  require(s.place.size()==total,"guest count mismatch");
  for(const auto& g:s.guests) {
    require(g.goalPoint==NoPoint || g.goalPoint<w.points.size(),"invalid guest goal point");
    require(g.goalState==NoState || g.goalState<w.stateNames.size(),"invalid guest goal state");
    require(std::isfinite(g.walkCmPerS) && g.walkCmPerS>=0.f,"invalid guest walk speed");
    }
  for(uint32_t fg:s.freeGuests)
    require(fg>=w.npcs.size() && fg<total && (s.guests[fg-w.npcs.size()].flags & Guest::Active)==0,"invalid free guest slot");
  for(const auto& [slot,pt]:s.travelGoals)
    require(slot<w.npcs.size() && pt<w.points.size(),"invalid travel goal");
  const auto kindCount = w.config.objectKinds.size();
  const auto nNeeds = needCount(w);
  std::vector<uint32_t> objects(s.objectUse.size()), points(s.pointUse.size());
  for(uint32_t i=0; i<total; ++i) {
    const bool guest = i>=w.npcs.size();
    require(s.place[i]<w.points.size() && !(s.flags[i] & ~(Moving | AtStart | NeedMoving | NeedInactive)),
            "invalid actor placement or flags");
    if(s.flags[i] & Moving) {
      require(s.dest[i]<w.points.size() && s.bodySeq[i]!=0 && validTime(s.depart[i]) && validTime(s.arrive[i]) &&
              s.depart[i]<=s.now && s.now<=s.arrive[i],"invalid actor travel");
      }
    else
      require(s.dest[i]==NoPoint && s.depart[i]==0 && s.arrive[i]==0,"invalid standing actor");
    const bool dormantOrGuest = guest || (s.stateEnd[i]==NeverSimTime && s.state[i]==NoState && s.stateEntry[i]==NoEntry);
    require((dormantOrGuest || s.entry[i]==entryAt(w,i,s.now)) &&
            (s.stateEntry[i]==NoEntry || (!guest && s.stateEntry[i]<w.entryCount(i))) &&
            (s.state[i]==NoState || s.state[i]<w.stateNames.size()) && (dormantOrGuest || validTime(s.stateEnd[i])) &&
            validTime(s.stateStart[i]) && s.stateStart[i]<=s.now,"invalid actor routine");
    if(!s.needSince.empty()) {
      require(validTime(s.needSince[i]) && s.needSince[i]<=s.now && validTime(s.needAt[i]) &&
              (s.needState[i]==NoState || s.needState[i]<w.stateNames.size()),"invalid need time");
      for(size_t k=0; k<nNeeds; ++k)
        require(getNeedZone(s,nNeeds,i,k)<=2,"invalid need zone");
      }
    if(!decisions)
      continue;
    require(s.mode[i]<=uint8_t(Mode::Chosen) && s.want[i]==0 && s.routineWait[i]<=1 &&
            s.actType[i]<=uint8_t(OptionType::Point) && s.actFinish[i]<=uint8_t(FinishReason::AboveLow),
            "invalid or unsettled decision state");
    require(!s.routineWait[i] || (s.state[i]!=NoState && s.mode[i]==uint8_t(Mode::Routine) &&
            s.routineTarget[i]==NoObject && !(s.flags[i]&Moving)),"invalid routine waiter");
    require((s.actBegin[i]==NoSimTime || (validTime(s.actBegin[i]) && s.actBegin[i]<=s.now)) &&
            (s.actMin[i]==NeverSimTime || validTime(s.actMin[i])) && (s.actEnd[i]==NeverSimTime || validTime(s.actEnd[i])) &&
            (s.forecastFor[i]==NoSimTime || validTime(s.forecastFor[i])),"invalid activity time");
    const auto held = s.routineTarget[i];
    if(held!=NoObject) {
      const auto id = targetId(held);
      const bool point = targetIsPoint(held);
      auto& uses = point ? points : objects;
      require(s.mode[i]==uint8_t(Mode::Routine) && id<uses.size() && s.routineKind[i]<kindCount &&
              (point ? w.points.free[id]!=0 : w.objectKind[id]==s.routineKind[i]),"invalid routine reservation");
      ++uses[id];
      }
    else
      require(s.routineKind[i]==NoKind,"invalid routine reservation kind");
    if(s.mode[i]!=uint8_t(Mode::Chosen)) {
      require(s.actKind[i]==NoKind && s.actSeq[i]==0 && s.deferred[i]==0,"invalid inactive activity");
      continue;
      }
    require(slotDecides(s,w,i) && s.actPoint[i]<points.size() && s.actKind[i]<kindCount,"invalid chosen activity");
    if(s.actType[i]==uint8_t(OptionType::Object)) {
      const auto id = s.actObject[i];
      require(id<objects.size() && w.objectKind[id]==s.actKind[i] && w.objects.waypoint[id]==s.actPoint[i],
              "invalid chosen object");
      ++objects[id];
      }
    else {
      require(s.actType[i]==uint8_t(OptionType::Point) && s.actObject[i]==NoObject,"invalid chosen point");
      ++points[s.actPoint[i]];
      }
    }
  require(std::equal(points.begin(),points.end(),s.pointUse.begin()) &&
          std::equal(objects.begin(),objects.end(),s.objectUse.begin()),"invalid reservation counts");
  for(size_t i=0; i<s.needLevel.size(); ++i)
    require(s.needLevel[i]>=0 && s.needLevel[i]<=1,"invalid need state");
  }

}

std::string serialize(const Sim& sim) {
  const auto& w = *sim.world;
  const auto& s = sim.s;
  require(w.exportHash!=0,"a world export is required");
  require(s.batch.size()==0 && s.asked.empty() &&
          std::none_of(s.want.begin(),s.want.end(),[](uint8_t want) { return want!=0; }),"settle decisions before saving");
  require(sim.drained==s.events.size(),"drain the journal before saving");

  Writer writer{std::string(Magic)};
  writer.scalar(Version);
  writer.scalar(w.exportHash);
  writer.scalar(w.config.resolvedHash);
  writer.scalar(uint8_t(sim.config.decisions));
  writer.scalar(sim.seed);
  writer.scalar(uint32_t(s.guests.size()));
  for(const auto& g:s.guests) {
    writer.scalar(g.residentId);
    writer.scalar(g.guild);
    writer.scalar(g.walkCmPerS);
    writer.scalar(g.goalPoint);
    writer.scalar(g.goalState);
    writer.scalar(g.flags);
    writer.scalar(g.needMask);
    writer.scalar(g.noiseSeed);
    for(float d:g.baseDecay)
      writer.scalar(d);
    }
  writer.scalar(uint32_t(s.freeGuests.size()));
  for(uint32_t fg:s.freeGuests)
    writer.scalar(fg);
  writer.scalar(uint32_t(s.travelGoals.size()));
  for(const auto& [slot,pt]:s.travelGoals) {
    writer.scalar(slot);
    writer.scalar(pt);
    }
  transferV2(writer,s,w,sim.config.decisions,w.npcs.size()+s.guests.size());
  writer.scalar(detail::fnv1a64(writer.bytes));
  return std::move(writer.bytes);
  }

void deserialize(Sim& sim, std::string_view bytes) {
  const auto& w = *sim.world;
  require(w.exportHash!=0,"a world export is required");
  require(bytes.starts_with(Magic) && bytes.size()>=Magic.size()+sizeof(uint64_t),"invalid header");
  uint64_t checksum = 0;
  Reader trailer{bytes.substr(bytes.size()-sizeof(checksum))};
  trailer.scalar(checksum);
  bytes.remove_suffix(sizeof(checksum));
  require(detail::fnv1a64(bytes)==checksum,"checksum mismatch");

  Reader reader{bytes.substr(Magic.size())};
  uint32_t version = 0;
  uint64_t world = 0, config = 0, seed = 0;
  uint8_t decisions = 0;
  reader.scalar(version);
  require(version==VersionV1 || version==VersionV2 || version==Version,"unsupported version");
  reader.scalar(world);
  reader.scalar(config);
  reader.scalar(decisions);
  reader.scalar(seed);
  require(world==w.exportHash && config==w.config.resolvedHash && decisions==uint8_t(sim.config.decisions),
          "world, config or decision mode mismatch");

  State state;
  if(sim.config.decisions)
    state.batch.stride = w.config.decisions.menu;
  if(version==VersionV1) {
    readV1(reader,state,w,sim.config.decisions);
    } else if(version==VersionV2) {
    transferV2(reader,state,w,sim.config.decisions,w.npcs.size());
    } else {
    uint32_t guestCount = 0;
    reader.scalar(guestCount);
    state.guests.resize(guestCount);
    for(auto& g:state.guests) {
      reader.scalar(g.residentId);
      reader.scalar(g.guild);
      reader.scalar(g.walkCmPerS);
      reader.scalar(g.goalPoint);
      reader.scalar(g.goalState);
      reader.scalar(g.flags);
      reader.scalar(g.needMask);
      reader.scalar(g.noiseSeed);
      for(float& d:g.baseDecay)
        reader.scalar(d);
      }
    uint32_t freeCount = 0;
    reader.scalar(freeCount);
    state.freeGuests.resize(freeCount);
    for(uint32_t& fg:state.freeGuests)
      reader.scalar(fg);
    uint32_t goalCount = 0;
    reader.scalar(goalCount);
    for(uint32_t i=0; i<goalCount; ++i) {
      uint32_t slot = 0, pt = 0;
      reader.scalar(slot);
      reader.scalar(pt);
      state.travelGoals.emplace(slot,pt);
      }
    transferV2(reader,state,w,sim.config.decisions,w.npcs.size()+state.guests.size());
    }
  require(reader.bytes.empty(),"trailing data");
  validateActors(state,w,sim.config.decisions);
  validateQueue(state,w,sim.config.decisions);
  sim.s = std::move(state);
  detail::rebuildPlaces(sim);
  sim.batchCache.clear();
  sim.seed = seed;
  sim.drained = 0;
  }

}
