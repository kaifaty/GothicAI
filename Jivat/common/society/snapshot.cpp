#include "core.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>
#include <type_traits>
#include <unordered_set>
#include <utility>

namespace Society {
namespace {

constexpr std::string_view Magic = "GSOCCKPT";
constexpr uint32_t VersionV1 = 1;
constexpr uint32_t VersionV2 = 2;
constexpr uint32_t Version   = 3;
constexpr uint32_t VersionV16 = 16; // v15 plus depletion and the current activity rate
constexpr uint32_t VersionV15 = 15; // v14 plus the strict village energy ledger
constexpr uint32_t VersionV14 = 14; // decisions mode: v3..v13 layout + lastDecisionAt
constexpr uint32_t VersionV13 = 13; // v7-v12 strict layout plus FIFO food dates
constexpr uint32_t VersionV12 = 12; // v11 layout, possibly no field entries, with private job credit
constexpr uint32_t VersionV11 = 11; // v7-v10 strict layout with sparse unfinished field work
constexpr uint32_t VersionV10 = 10; // v8 + household and food reserve flags, optional homes and supply orders
constexpr uint32_t VersionV9 = 9; // v7 + hiring flag, optional v8 records and shared households
constexpr uint32_t VersionV8 = 8; // v7 + careers and private jobs
constexpr uint32_t VersionV7 = 7; // v6 + outstanding consignments
constexpr uint32_t VersionV6 = 6; // strict economy: food cargo and gathering point stocks
constexpr uint32_t VersionV5 = 5; // v4 + outstanding task rewards
constexpr uint32_t VersionV4 = 4; // v3 + S6-a SocialState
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
      scalar(p.npc());
      scalar(uint8_t(p.kind()));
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
      SimTime time = 0;
      Seq seq = 0;
      uint32_t npc = 0;
      uint8_t kind = 0;
      scalar(time);
      scalar(seq);
      scalar(npc);
      scalar(kind);
      require(kind<=Pending::Social && npc<=Pending::MaxNpc,"unknown event kind");
      p = Pending::make(time,seq,npc,Pending::Kind(kind));
      }
    }

  void queueV1(std::vector<Pending>& data, uint64_t count) {
    require(count<=bytes.size()/QueueRecordBytesV1,"truncated event queue");
    data.resize(size_t(count));
    for(auto& p:data) {
      Time t = 0;
      uint64_t seq = 0;
      uint32_t npc = 0;
      uint8_t kind = 0;
      scalar(t);
      scalar(seq);
      scalar(npc);
      scalar(kind);
      require(kind<=Pending::Recheck && npc<=Pending::MaxNpc && t>=0 && t<=MaxTime &&
              seq<=std::numeric_limits<Seq>::max(),"invalid v1 event");
      p = Pending::make(SimTime(t),Seq(seq),npc,Pending::Kind(kind));
      }
    }
  };

bool validTime(Time t) {
  return t>=0 && t<=MaxTime;
  }

void packChosenActivities(State& s, size_t choosing,
                          const std::vector<uint8_t>& actType, const std::vector<uint16_t>& actKind,
                          const std::vector<uint32_t>& actPoint, const std::vector<uint32_t>& actObject,
                          const std::vector<SimTime>& actBegin, const std::vector<SimTime>& actMin,
                          const std::vector<SimTime>& actEnd, const std::vector<uint8_t>& actFinish) {
  s.actSlot.assign(choosing,NoActSlot);
  s.chosenActs.clear();
  s.freeActSlots.clear();
  for(size_t i=0; i<choosing; ++i) {
    require(actType[i]<=uint8_t(OptionType::Social) &&
            (actType[i]==uint8_t(OptionType::Social) || actFinish[i]<=uint8_t(FinishReason::AboveLow)),
            "invalid or unsettled decision state");
    require((actBegin[i]==NoSimTime || (validTime(actBegin[i]) && actBegin[i]<=s.now)) &&
            (actMin[i]==NeverSimTime || validTime(actMin[i])) &&
            (actEnd[i]==NeverSimTime || validTime(actEnd[i])),"invalid activity time");
    if(s.mode[i]!=uint8_t(Mode::Chosen)) {
      require(actKind[i]==NoKind,"invalid inactive activity");
      continue;
      }
    s.actSlot[i] = uint32_t(s.chosenActs.size());
    s.chosenActs.push_back({actPoint[i],actObject[i],actBegin[i],actMin[i],actEnd[i],
                            actKind[i],actType[i],actFinish[i]});
    }
  }

struct RawQueue {
  std::vector<Seq>     body;
  std::vector<Seq>     need;
  std::vector<Seq>     act;
  std::vector<Seq>     recheck;
  std::vector<Pending> items;
  };

void writeHandleSeq(Writer& io, const EventQueue& queue, const std::vector<uint32_t>& handles, size_t count) {
  require(handles.size()==count,"state size does not match the world");
  for(uint32_t h:handles) {
    require(h==0 || queue.isLive(h-1u),"invalid queue handle");
    io.scalar(h!=0 ? Seq(queue.node(h-1u).p.seq+1u) : Seq(0));
    }
  }

template<class Codec, class S>
void transferV2(Codec& io, S& s, const World& w, bool decisions, size_t npcs, RawQueue* rawQ) {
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
  if constexpr(std::is_same_v<Codec,Writer>) {
    (void)rawQ;
    writeHandleSeq(io,s.queue,s.bodyHandle,npcs);
    } else
    io.array(rawQ->body,npcs);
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
  if constexpr(std::is_same_v<Codec,Writer>)
    writeHandleSeq(io,s.queue,s.needHandle,needing);
  else
    io.array(rawQ->need,needing);
  io.array(s.needAt,needing);
  io.array(s.mode,choosing);
  io.array(s.want,choosing);
  io.array(s.deferred,choosing);
  if constexpr(std::is_same_v<Codec,Writer>) {
    require(s.actSlot.size()==choosing,"state size does not match the world");
    for(size_t i=0; i<choosing; ++i) {
      const auto* a = chosenActivity(s,uint32_t(i));
      io.scalar(a ? a->type : uint8_t(0));
      }
    for(size_t i=0; i<choosing; ++i) {
      const auto* a = chosenActivity(s,uint32_t(i));
      io.scalar(a ? a->kind : NoKind);
      }
    for(size_t i=0; i<choosing; ++i) {
      const auto* a = chosenActivity(s,uint32_t(i));
      io.scalar(a ? a->point : NoPoint);
      }
    for(size_t i=0; i<choosing; ++i) {
      const auto* a = chosenActivity(s,uint32_t(i));
      io.scalar(a ? a->object : NoObject);
      }
    for(size_t i=0; i<choosing; ++i) {
      const auto* a = chosenActivity(s,uint32_t(i));
      io.scalar(a ? a->begin : NoSimTime);
      }
    for(size_t i=0; i<choosing; ++i) {
      const auto* a = chosenActivity(s,uint32_t(i));
      io.scalar(a ? a->minEnd : NeverSimTime);
      }
    for(size_t i=0; i<choosing; ++i) {
      const auto* a = chosenActivity(s,uint32_t(i));
      io.scalar(a ? a->end : NeverSimTime);
      }
    for(size_t i=0; i<choosing; ++i) {
      const auto* a = chosenActivity(s,uint32_t(i));
      io.scalar(a ? a->finish : uint8_t(FinishReason::MaxTime));
      }
    } else {
    std::vector<uint8_t>  actType, actFinish;
    std::vector<uint16_t> actKind;
    std::vector<uint32_t> actPoint, actObject;
    std::vector<SimTime>  actBegin, actMin, actEnd;
    io.array(actType,choosing);
    io.array(actKind,choosing);
    io.array(actPoint,choosing);
    io.array(actObject,choosing);
    io.array(actBegin,choosing);
    io.array(actMin,choosing);
    io.array(actEnd,choosing);
    io.array(actFinish,choosing);
    packChosenActivities(s,choosing,actType,actKind,actPoint,actObject,actBegin,actMin,actEnd,actFinish);
    }
  if constexpr(std::is_same_v<Codec,Writer>) {
    writeHandleSeq(io,s.queue,s.actHandle,choosing);
    writeHandleSeq(io,s.queue,s.recheckHandle,choosing);
    } else {
    io.array(rawQ->act,choosing);
    io.array(rawQ->recheck,choosing);
    }
  io.array(s.objectUse,decisions ? w.objects.size() : 0);
  io.array(s.pointUse,decisions ? w.points.size() : 0);
  io.array(s.routineTarget,choosing);
  io.array(s.routineKind,choosing);
  io.array(s.routineWait,choosing);
  io.array(s.forecastFor,choosing);
  if constexpr(std::is_same_v<Codec,Writer>) {
    std::vector<Pending> sorted;
    s.queue.collectSorted(sorted);
    io.queue(sorted,s.seq-s.processed);
    } else {
    io.queueV2(rawQ->items,s.seq-s.processed);
    }
  }

void readV1(Reader& io, State& s, RawQueue& rawQ, const World& w, bool decisions) {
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
  readSeqArr(rawQ.body,npcs);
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
  readSeqArr(rawQ.need,needing);
  readTimeArr(s.needAt,needing,false,false);
  io.array(s.mode,choosing);
  io.array(s.want,choosing);
  io.array(s.deferred,choosing);
  {
    std::vector<uint8_t>  actType, actFinish;
    std::vector<uint16_t> actKind;
    std::vector<uint32_t> actPoint, actObject;
    std::vector<SimTime>  actBegin, actMin, actEnd;
    io.array(actType,choosing);
    io.array(actKind,choosing);
    io.array(actPoint,choosing);
    io.array(actObject,choosing);
    readTimeArr(actBegin,choosing,true,false);
    readTimeArr(actMin,choosing,false,true);
    readTimeArr(actEnd,choosing,false,true);
    io.array(actFinish,choosing);
    packChosenActivities(s,choosing,actType,actKind,actPoint,actObject,actBegin,actMin,actEnd,actFinish);
  }
  readSeqArr(rawQ.act,choosing);
  readSeqArr(rawQ.recheck,choosing);
  io.array(s.objectUse,decisions ? w.objects.size() : 0);
  io.array(s.pointUse,decisions ? w.points.size() : 0);
  io.array(s.routineTarget,choosing);
  io.array(s.routineKind,choosing);
  io.array(s.routineWait,choosing);
  readTimeArr(s.forecastFor,choosing,true,false);
  io.queueV1(rawQ.items,s.seq-s.processed);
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

void validateRawQueue(const RawQueue& rawQ, const State& s, const World& w, bool decisions) {
  enum : uint8_t { Body = 1, Need = 2, Activity = 4, Recheck = 8 };
  const size_t total = s.place.size();
  std::vector<uint8_t> active(total);
  std::vector<Seq> serial;
  serial.reserve(rawQ.items.size());
  for(const auto& p:rawQ.items) {
    const uint32_t i = p.npc();
    const auto kind = p.kind();
    require(i<total && validTime(p.time) && p.time>=s.now && p.seq<s.queueSeq,"invalid scheduled event");
    serial.push_back(p.seq);
    const auto key = p.seq+1;
    if(kind==Pending::Arrival || kind==Pending::Settle) {
      if(rawQ.body[i]==key) {
        const bool moving = (s.flags[i] & Moving)!=0;
        require((kind==Pending::Arrival)==moving && (!moving || s.arrive[i]==p.time),"invalid body event");
        active[i] |= Body;
        }
      }
    else if(kind==Pending::Need) {
      require(!rawQ.need.empty() && (rawQ.need[i]!=key || slotHasNeeds(s,w,i)),"unexpected need event");
      if(rawQ.need[i]==key) {
        require(s.needAt[i]==p.time,"invalid need event time");
        active[i] |= Need;
        }
      }
    else if(kind==Pending::Activity || kind==Pending::Recheck) {
      require(decisions && (i<w.npcs.size() ? decides(w,i) : (s.guests[i-w.npcs.size()].flags & Guest::Decider)!=0),
              "unexpected decision event");
      if(kind==Pending::Activity && rawQ.act[i]==key)
        active[i] |= Activity;
      if(kind==Pending::Recheck && rawQ.recheck[i]==key)
        active[i] |= Recheck;
      }
    else if(kind==Pending::RoutineChange)
      require(i<w.npcs.size() && w.entryCount(i)!=0,"unexpected routine event");
    else if(kind==Pending::Social)
      require(!s.social.empty() && i<s.social.socialSeq.size(),"unexpected social event");
    }
  std::sort(serial.begin(),serial.end());
  require(std::adjacent_find(serial.begin(),serial.end())==serial.end(),"duplicate event sequence");
  require(std::is_heap(rawQ.items.begin(),rawQ.items.end(),detail::later),"invalid event heap");
  for(size_t i=0; i<active.size(); ++i) {
    require(bool(active[i] & Body)==(rawQ.body[i]!=0),"missing body event");
    if(!rawQ.need.empty())
      require(bool(active[i] & Need)==(rawQ.need[i]!=0),"missing need event");
    if(decisions)
      require(bool(active[i] & Activity)==(rawQ.act[i]!=0) && bool(active[i] & Recheck)==(rawQ.recheck[i]!=0),
              "missing decision event");
    }
  }

void populateEventQueue(State& s, const RawQueue& rawQ, const World& w, bool decisions) {
  require(validTime(s.now) && s.now>=w.startTime(),"invalid world time");
  const size_t total = s.place.size();
  s.bodyHandle.assign(total,0u);
  if(!rawQ.need.empty())
    s.needHandle.assign(total,0u);
  if(decisions) {
    s.actHandle.assign(total,0u);
    s.recheckHandle.assign(total,0u);
    }
  s.queue.clear();
  s.queue.initAt(SimTime(s.now));
  s.queue.reserve(rawQ.items.size());
  for(const Pending& p:rawQ.items) {
    const uint32_t i = p.npc();
    const Seq key = p.seq+1u;
    const auto kind = p.kind();
    bool live = true;
    uint32_t* dst = nullptr;
    if(kind==Pending::Arrival || kind==Pending::Settle) {
      live = rawQ.body[i]==key;
      dst = &s.bodyHandle[i];
      } else if(kind==Pending::Need) {
      live = !rawQ.need.empty() && rawQ.need[i]==key;
      dst = &s.needHandle[i];
      } else if(kind==Pending::Activity) {
      live = decisions && rawQ.act[i]==key;
      dst = &s.actHandle[i];
      } else if(kind==Pending::Recheck) {
      live = decisions && rawQ.recheck[i]==key;
      dst = &s.recheckHandle[i];
      }
    if(!live) {
      ++s.processed;
      continue;
      }
    const uint32_t idx = s.queue.push(p);
    if(dst!=nullptr)
      *dst = idx+1u;
    }
  require(s.queue.validateStructure() && s.queue.size()==s.seq-s.processed,"corrupt event queue");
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
    require(s.place[i]<w.points.size() && !(s.flags[i] & ~(Moving | AtStart | NeedMoving | NeedInactive | Dead | Absent)),
            "invalid actor placement or flags");
    if(s.flags[i] & Moving) {
      require(s.dest[i]<w.points.size() && s.bodyHandle[i]!=0 && validTime(s.depart[i]) && validTime(s.arrive[i]) &&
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
    require(s.mode[i]<=uint8_t(Mode::Chosen) && s.want[i]==0 && s.routineWait[i]<=1,
            "invalid or unsettled decision state");
    require(!s.routineWait[i] || (s.state[i]!=NoState && s.mode[i]==uint8_t(Mode::Routine) &&
            s.routineTarget[i]==NoObject && !(s.flags[i]&Moving)),"invalid routine waiter");
    require(s.forecastFor[i]==NoSimTime || validTime(s.forecastFor[i]),"invalid activity time");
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
      require(s.actSlot[i]==NoActSlot && s.actHandle[i]==0 && s.deferred[i]==0,"invalid inactive activity");
      continue;
      }
    require(s.actSlot[i]<s.chosenActs.size(),"invalid chosen activity slot");
    const auto& act = s.chosenActs[s.actSlot[i]];
    if(act.type==uint8_t(OptionType::Social)) {
      require(!s.social.empty() && slotDecides(s,w,i) && act.point<points.size(),"invalid social activity");
      continue;
      }
    require(act.type<=uint8_t(OptionType::Point) && act.finish<=uint8_t(FinishReason::AboveLow) &&
            (act.begin==NoSimTime || (validTime(act.begin) && act.begin<=s.now)) &&
            (act.minEnd==NeverSimTime || validTime(act.minEnd)) &&
            (act.end==NeverSimTime || validTime(act.end)),"invalid activity time");
    require(slotDecides(s,w,i) && act.point<points.size() && act.kind<kindCount,"invalid chosen activity");
    if(act.type==uint8_t(OptionType::Object)) {
      const auto id = act.object;
      require(id<objects.size() && w.objectKind[id]==act.kind && w.objects.waypoint[id]==act.point,
              "invalid chosen object");
      ++objects[id];
      }
    else {
      require(act.type==uint8_t(OptionType::Point) && act.object==NoObject,"invalid chosen point");
      ++points[act.point];
      }
    }
  require(std::equal(points.begin(),points.end(),s.pointUse.begin()) &&
          std::equal(objects.begin(),objects.end(),s.objectUse.begin()),"invalid reservation counts");
  for(size_t i=0; i<s.needLevel.size(); ++i)
    require(s.needLevel[i]>=0 && s.needLevel[i]<=1,"invalid need state");
  }

template<class Codec, class SS>
void transferSocial(Codec& io, SS& ss, size_t total, size_t pointCount) {
  io.array(ss.gold,total);
  io.array(ss.foodStock,total);
  io.array(ss.goodsStock,total);
  io.array(ss.mood,total);
  io.array(ss.safety,total);
  if constexpr(std::is_same_v<Codec,Writer>) {
    require(ss.lastActions.size()==total,"social state size mismatch");
    for(const auto& la:ss.lastActions) {
      io.scalar(la[0]); io.scalar(la[1]); io.scalar(la[2]);
      }
    } else {
    ss.lastActions.resize(total);
    for(auto& la:ss.lastActions) {
      io.scalar(la[0]); io.scalar(la[1]); io.scalar(la[2]);
      }
    }
  io.array(ss.dutyFlags,total);
  io.array(ss.activeTask,total);
  io.array(ss.socialRole,total);
  io.array(ss.socialSeq,total);
  io.array(ss.pairOf,total);
  io.array(ss.dutyGroupOf,total);
  io.array(ss.dutyPhase,total);
  io.array(ss.dutyWorkSec,total);
  io.array(ss.dutyLastTick,total);
  io.array(ss.workLastTick,total);
  io.array(ss.relOffset,total);
  io.array(ss.relCount,total);
  io.array(ss.relCap,total);
  uint32_t relPoolSz = uint32_t(ss.relPool.size());
  io.scalar(relPoolSz);
  if constexpr(!std::is_same_v<Codec,Writer>) {
    require(size_t(relPoolSz)<=io.bytes.size()/12,"invalid social relPool size");
    ss.relPool.resize(relPoolSz);
    }
  for(auto& r:ss.relPool) {
    io.scalar(r.otherId); io.scalar(r.fam); io.scalar(r.aff);
    io.scalar(r.trust);   io.scalar(r.roleBits); io.scalar(r.debt); io.scalar(r.lastDay);
    }
  io.array(ss.beliefBucket,total);
  uint32_t bucketSz = uint32_t(ss.beliefBuckets.size());
  io.scalar(bucketSz);
  if constexpr(!std::is_same_v<Codec,Writer>) {
    require(size_t(bucketSz)<=io.bytes.size()/(1+BeliefCap*16),"invalid social beliefBuckets size");
    ss.beliefBuckets.resize(bucketSz);
    }
  for(auto& b:ss.beliefBuckets) {
    io.scalar(b.count);
    for(auto& sl:b.slots) {
      io.scalar(sl.subject); io.scalar(sl.object); io.scalar(sl.timeMin);
      io.scalar(sl.kind); io.scalar(sl.source); io.scalar(sl.strength); io.scalar(sl.flags);
      }
    }
  uint32_t taskSz = uint32_t(ss.tasks.size());
  io.scalar(taskSz);
  if constexpr(!std::is_same_v<Codec,Writer>) {
    require(size_t(taskSz)<=io.bytes.size()/32,"invalid social tasks size");
    ss.tasks.resize(taskSz);
    }
  for(auto& t:ss.tasks) {
    io.scalar(t.id); io.scalar(t.parentId); io.scalar(t.giver); io.scalar(t.executor);
    io.scalar(t.targetNpc); io.scalar(t.targetObj); io.scalar(t.deadline);
    io.scalar(t.reward); io.scalar(t.kind); io.scalar(t.status);
    }
  uint32_t pairSz = uint32_t(ss.pairs.size());
  io.scalar(pairSz);
  if constexpr(!std::is_same_v<Codec,Writer>) {
    require(size_t(pairSz)<=io.bytes.size()/46,"invalid social pairs size");
    ss.pairs.resize(pairSz);
    }
  for(auto& p:ss.pairs) {
    io.scalar(p.id);
    uint8_t act = uint8_t(p.action), ph = uint8_t(p.phase);
    io.scalar(act); io.scalar(ph); io.scalar(p.count);
    if constexpr(!std::is_same_v<Codec,Writer>) {
      p.action = SocialAction(act);
      p.phase  = PairedPhase(ph);
      }
    io.scalar(p.initiator);
    for(auto& m:p.participants)
      io.scalar(m);
    io.scalar(p.point); io.scalar(p.begin); io.scalar(p.deadline);
    io.scalar(p.taskId); io.scalar(p.payloadSlot); io.scalar(p.goldAmount); io.scalar(p.foodAmount);
    }
  uint32_t fpSz = uint32_t(ss.freePairs.size());
  io.scalar(fpSz);
  if constexpr(!std::is_same_v<Codec,Writer>) {
    require(size_t(fpSz)<=io.bytes.size()/4,"invalid social freePairs size");
    ss.freePairs.resize(fpSz);
    }
  for(auto& x:ss.freePairs)
    io.scalar(x);
  uint32_t dgSz = uint32_t(ss.dutyGroups.size());
  io.scalar(dgSz);
  if constexpr(!std::is_same_v<Codec,Writer>) {
    require(size_t(dgSz)<=io.bytes.size()/56,"invalid social dutyGroups size");
    ss.dutyGroups.resize(dgSz);
    }
  for(auto& dg:ss.dutyGroups) {
    io.scalar(dg.roleKind); io.scalar(dg.minActive); io.scalar(dg.shiftHours);
    io.scalar(dg.handoffBeliefs); io.scalar(dg.payPerShift); io.scalar(dg.postCount); io.scalar(dg.memberCount);
    for(auto& wp:dg.workPoints) io.scalar(wp);
    for(auto& mb:dg.members)    io.scalar(mb);
    }
  io.scalar(ss.treasuryGold);
  io.scalar(ss.nextDailyAt);
  io.scalar(ss.stats.pairedChats);
  io.scalar(ss.stats.groupJoins);
  io.scalar(ss.stats.proposalsAccepted);
  io.scalar(ss.stats.proposalsDeclined);
  io.scalar(ss.stats.gossipsPassed);
  io.scalar(ss.stats.tradesMeal);
  io.scalar(ss.stats.tradesFood);
  io.scalar(ss.stats.tradesGoods);
  io.scalar(ss.stats.helpsGiven);
  io.scalar(ss.stats.tasksCreated);
  io.scalar(ss.stats.tasksCompleted);
  io.scalar(ss.stats.tasksFailed);
  io.scalar(ss.stats.tasksDelegated);
  io.scalar(ss.stats.conflicts);
  io.scalar(ss.stats.amends);
  io.scalar(ss.stats.alerts);
  io.scalar(ss.stats.shiftHandoffs);
  io.scalar(ss.stats.shiftsPaid);
  io.scalar(ss.stats.stealsAttempted);
  io.scalar(ss.stats.stealsCaught);
  io.scalar(ss.stats.patchesApplied);
  io.scalar(ss.stats.patchesRejected);
  if constexpr(std::is_same_v<Codec,Writer>) {
    io.scalar(uint32_t(ss.merchantFood.size()));
    for(const auto& [k,v]:ss.merchantFood) { io.scalar(k); io.scalar(v); }
    io.scalar(uint32_t(ss.pairCooldowns.size()));
    for(const auto& [k,v]:ss.pairCooldowns) { io.scalar(k); io.scalar(v); }
    io.scalar(uint32_t(ss.stealCooldown.size()));
    for(const auto& [k,v]:ss.stealCooldown) { io.scalar(k); io.scalar(v); }
    io.scalar(uint32_t(ss.proposals.size()));
    for(const auto& [k,p]:ss.proposals) {
      io.scalar(k); io.scalar(p.pairId); io.scalar(p.fromNpc);
      uint8_t act = uint8_t(p.action);
      io.scalar(act); io.scalar(p.point); io.scalar(p.taskId);
      io.scalar(p.expiresAt); io.scalar(p.payloadSlot); io.scalar(p.goldAmount); io.scalar(p.foodAmount);
      }
    io.scalar(uint32_t(ss.pendingTarget.size()));
    for(const auto& [k,v]:ss.pendingTarget) { io.scalar(k); io.scalar(v); }
    io.scalar(uint32_t(ss.guestOriginTask.size()));
    for(const auto& [k,v]:ss.guestOriginTask) { io.scalar(k); io.scalar(v); }
    require(ss.atPointHead.size()==pointCount && ss.atPointCount.size()==pointCount && ss.atPointNext.size()==total,
            "social atPoint size mismatch");
    uint32_t nonEmpty = 0;
    for(uint32_t c:ss.atPointCount) if(c>0) ++nonEmpty;
    io.scalar(nonEmpty);
    for(uint32_t g=0; g<ss.atPointCount.size(); ++g) {
      if(ss.atPointCount[g]==0) continue;
      io.scalar(g);
      io.scalar(ss.atPointCount[g]);
      for(uint32_t p=ss.atPointHead[g]; p!=NoNpc; p=ss.atPointNext[p])
        io.scalar(p);
      }
    } else {
    ss.merchantFood.clear();
    ss.pairCooldowns.clear();
    ss.stealCooldown.clear();
    ss.proposals.clear();
    ss.pendingTarget.clear();
    ss.guestOriginTask.clear();
    uint32_t mfSz = 0; io.scalar(mfSz);
    require(size_t(mfSz)<=io.bytes.size()/8,"invalid social merchantFood size");
    ss.merchantFood.reserve(mfSz);
    for(uint32_t i=0; i<mfSz; ++i) { uint32_t k = 0; int32_t v = 0; io.scalar(k); io.scalar(v); ss.merchantFood.emplace(k,v); }
    uint32_t cdSz = 0; io.scalar(cdSz);
    require(size_t(cdSz)<=io.bytes.size()/12,"invalid social pairCooldowns size");
    ss.pairCooldowns.reserve(cdSz);
    for(uint32_t i=0; i<cdSz; ++i) { uint64_t k = 0; SimTime v = 0; io.scalar(k); io.scalar(v); ss.pairCooldowns.emplace(k,v); }
    uint32_t scSz = 0; io.scalar(scSz);
    require(size_t(scSz)<=io.bytes.size()/8,"invalid social stealCooldown size");
    ss.stealCooldown.reserve(scSz);
    for(uint32_t i=0; i<scSz; ++i) { uint32_t k = 0; SimTime v = 0; io.scalar(k); io.scalar(v); ss.stealCooldown.emplace(k,v); }
    uint32_t prSz = 0; io.scalar(prSz);
    require(size_t(prSz)<=io.bytes.size()/29,"invalid social proposals size");
    ss.proposals.reserve(prSz);
    for(uint32_t i=0; i<prSz; ++i) {
      uint32_t k = 0; SocialProposal p; uint8_t act = 0;
      io.scalar(k); io.scalar(p.pairId); io.scalar(p.fromNpc);
      io.scalar(act); p.action = SocialAction(act);
      io.scalar(p.point); io.scalar(p.taskId);
      io.scalar(p.expiresAt); io.scalar(p.payloadSlot); io.scalar(p.goldAmount); io.scalar(p.foodAmount);
      ss.proposals.emplace(k,p);
      }
    uint32_t ptSz = 0; io.scalar(ptSz);
    require(size_t(ptSz)<=io.bytes.size()/12,"invalid social pendingTarget size");
    ss.pendingTarget.reserve(ptSz);
    for(uint32_t i=0; i<ptSz; ++i) { uint32_t k = 0; uint64_t v = 0; io.scalar(k); io.scalar(v); ss.pendingTarget.emplace(k,v); }
    uint32_t gtSz = 0; io.scalar(gtSz);
    require(size_t(gtSz)<=io.bytes.size()/12,"invalid social guestOriginTask size");
    ss.guestOriginTask.reserve(gtSz);
    for(uint32_t i=0; i<gtSz; ++i) { uint32_t k = 0; uint64_t v = 0; io.scalar(k); io.scalar(v); ss.guestOriginTask.emplace(k,v); }
    ss.atPointHead.assign(pointCount,NoNpc);
    ss.atPointTail.assign(pointCount,NoNpc);
    ss.atPointCount.assign(pointCount,0u);
    ss.atPointPrev.assign(total,NoNpc);
    ss.atPointNext.assign(total,NoNpc);
    ss.atPointBucket.assign(total,NoPoint);
    uint32_t nonEmpty = 0; io.scalar(nonEmpty);
    require(size_t(nonEmpty)<=pointCount && size_t(nonEmpty)<=io.bytes.size()/8,"invalid social atPoint count");
    for(uint32_t b=0; b<nonEmpty; ++b) {
      uint32_t g = 0, cnt = 0; io.scalar(g); io.scalar(cnt);
      require(g<pointCount && ss.atPointCount[g]==0 && cnt<=total && size_t(cnt)<=io.bytes.size()/4,
              "invalid social atPoint bucket");
      for(uint32_t j=0; j<cnt; ++j) {
        uint32_t p = 0; io.scalar(p);
        require(p<total && ss.atPointBucket[p]==NoPoint,"invalid social atPoint resident");
        const uint32_t tail = ss.atPointTail[g];
        ss.atPointPrev[p]   = tail;
        ss.atPointNext[p]   = NoNpc;
        ss.atPointBucket[p] = g;
        if(tail!=NoNpc) ss.atPointNext[tail] = p; else ss.atPointHead[g] = p;
        ss.atPointTail[g] = p;
        ++ss.atPointCount[g];
        }
      }
    }
  }

void validateConsignments(const State& s, const World& w) {
  const auto& ss = s.social;
  const auto& cfg = w.config.social;
  require(ss.consignmentByOwner.size()==ss.consignments.size(),"consignment index size mismatch");
  std::unordered_set<uint32_t> owners;
  for(const auto& [shop,lot]:ss.consignments) {
    require(!ss.empty() && cfg.strictEconomy && cfg.consignment && shop<w.npcs.size() && lot.owner<w.npcs.size() &&
            shop!=lot.owner && w.npcNeeds[shop] && w.npcNeeds[lot.owner] &&
            shop<ss.socialRole.size() && lot.owner<ss.socialRole.size(),
            "invalid consignment participants");
    const auto idxIt = ss.consignmentByOwner.find(lot.owner);
    require(idxIt!=ss.consignmentByOwner.end() && idxIt->second==shop,"consignment index mismatch");
    const auto owner = SocialRole(ss.socialRole[lot.owner]);
    require(owner<=SocialRole::Outlaw && owner!=SocialRole::Merchant && owner!=SocialRole::Innkeeper &&
            owners.insert(lot.owner).second,
            "invalid or duplicate consignment owner");
    const auto role = SocialRole(ss.socialRole[shop]);
    const auto stock = ss.merchantFood.find(shop);
    require((role==SocialRole::Merchant || role==SocialRole::Innkeeper) && stock!=ss.merchantFood.end() &&
            stock->second>=0 && stock->second<=cfg.merchantTargetFood-2,"invalid consignment shop or capacity");
    require(lot.price>=3 && lot.price==cfg.baseFoodPrice && lot.expires==ss.nextDailyAt &&
            lot.expires>s.now && lot.expires<=s.now+DaySeconds,"invalid consignment terms");
    }
  }

void validateFieldProgress(const State& s, const World& w, uint32_t npc, const FieldProgress& work, bool reduced) {
  require(npc<s.flags.size() && !(s.flags[npc] & (Dead|Absent)) && work.point<w.points.size(),
          "invalid field worker or point");
  if(npc>=w.npcs.size())
    require(s.guests[npc-w.npcs.size()].flags & Guest::Active,"inactive guest field worker");
  require(work.day>=w.startTime()/DaySeconds && work.day<=s.now/DaySeconds &&
          work.seconds>=(reduced ? 1170 : 1800) && work.seconds<3600,"invalid field work interval");
  }

void validateHomes(const State& s, const World& w) {
  const auto& homes = s.social.homes;
  const auto n = w.npcs.size();
  require(homes.size()==n && s.flags.size()>=n,"invalid household count");
  for(size_t i=0; i<n; ++i) {
    const auto& home = homes[i];
    const auto other = home.partner;
    if(other!=NoNpc)
      require(other<n && other!=i && homes[other].partner==i && w.npcs.person[i] && w.npcNeeds[i] &&
              !(s.flags[i] & (Dead|Absent)),"invalid household pair");
    if(other==NoNpc || other<i)
      require(!home.food && !home.gold,"unowned or duplicate household stock");
    else
      require(home.food<=4 && home.gold>=0 && home.gold<=2*w.config.social.baseMealPrice,"invalid household stock");
    }
  }

bool hasJobProgress(const SocialState& ss) {
  return std::any_of(ss.privateJobs.begin(),ss.privateJobs.end(),[](const auto& entry) {
    return entry.second.worked!=0;
    });
  }

void validateHiring(const State& s, const World& w) {
  const auto& ss = s.social;
  const auto n = w.npcs.size();
  require(ss.careers.size()==n && ss.socialRole.size()>=n && ss.foodCargo.size()>=n &&
          ss.dutyFlags.size()>=n && ss.dutyGroupOf.size()>=n && s.flags.size()>=n,"invalid career count");
  size_t assigned = 0;
  for(size_t i=0; i<n; ++i) {
    require(ss.careers[i].experience<=5 && ss.careers[i].missed<=4,"invalid career history");
    const auto role = SocialRole(ss.socialRole[i]);
    const bool shop = role==SocialRole::Merchant || role==SocialRole::Innkeeper;
    require(role<=SocialRole::Outlaw && shop==ss.merchantFood.contains(uint32_t(i)),"invalid career role");
    if(ss.dutyGroupOf[i]!=NoDutyGroup) {
      require(!(ss.dutyFlags[i] & DutyResigned),"resigned worker on duty roster");
      ++assigned;
      }
    }
  size_t listed = 0;
  for(size_t group=0; group<ss.dutyGroups.size(); ++group) {
    const auto& dg = ss.dutyGroups[group];
    require(dg.memberCount<=8,"invalid duty roster size");
    for(uint8_t k=0; k<dg.memberCount; ++k) {
      const auto member = dg.members[k];
      require(member<n && ss.dutyGroupOf[member]==group &&
              std::find(dg.members,dg.members+k,member)==dg.members+k,"invalid duty roster member");
      ++listed;
      }
    }
  require(listed==assigned,"missing duty roster member");
  require(ss.hiredWorker.size()==ss.privateJobs.size(),"invalid hiring index");
  for(const auto& [worker,job]:ss.privateJobs) {
    const auto shop = job.employer;
    require(worker<n && shop<n && w.npcNeeds[worker] && w.npcNeeds[shop] &&
            ((s.flags[worker]|s.flags[shop]) & (Dead|Absent))==0 &&
            !ss.merchantFood.contains(worker) && ss.merchantFood.contains(shop) &&
            ss.hiredWorker.contains(shop) && ss.hiredWorker.at(shop)==worker,"invalid private job participants");
    require(job.wage>=0 && job.wage<=HireMax-HireBase && job.deadline>0 && job.harvested<=1 &&
            job.harvested<=ss.foodCargo[worker],"invalid private job terms");
    const Time start = job.deadline-JobTerm;
    require(job.worked==0 ? job.creditedUntil==0 :
            (!job.harvested && job.worked<3600 && start>=w.startTime() && job.creditedUntil<=s.now &&
             job.creditedUntil<job.deadline && job.creditedUntil>=start+job.worked),"invalid private job progress");
    }
  }

void validateSupply(const State& s, const World& w) {
  const auto& ss = s.social;
  for(const auto& [shop,order]:ss.supply) {
    require(shop<w.npcs.size() && w.npcs.person[shop] && w.npcNeeds[shop] &&
            !(s.flags[shop] & (Dead|Absent)) && ss.merchantFood.contains(shop),"invalid supply shop");
    require(order.reserve<=4 && (!order.reserve || w.config.social.foodReserve),"invalid food reserve");
    if(order.remaining)
      require(order.remaining<=2 && order.wage>=1 && order.wage<=HireMax-HireBase &&
              order.deadline>0,"invalid supply order terms");
    else
      require(!order.wage && !order.deadline,"inactive supply order with terms");
    }
  for(const auto& [worker,job]:ss.privateJobs) {
    const auto it = ss.supply.find(job.employer);
    require(it!=ss.supply.end() && it->second.remaining && it->second.wage==job.wage &&
            job.deadline<=it->second.deadline,"unfunded supply job");
    }
  }

void validateSocial(const State& s, const World& w) {
  const auto& ss = s.social;
  if(ss.empty())
    return;
  const size_t total = s.place.size();
  require(ss.gold.size()==total && ss.foodStock.size()==total && ss.goodsStock.size()==total &&
          ss.mood.size()==total && ss.safety.size()==total && ss.lastActions.size()==total &&
          ss.dutyFlags.size()==total && ss.activeTask.size()==total && ss.socialRole.size()==total &&
          ss.socialSeq.size()==total && ss.pairOf.size()==total && ss.dutyGroupOf.size()==total &&
          ss.dutyPhase.size()==total && ss.dutyWorkSec.size()==total && ss.dutyLastTick.size()==total &&
          ss.workLastTick.size()==total && ss.relOffset.size()==total && ss.relCount.size()==total &&
          ss.relCap.size()==total && ss.beliefBucket.size()==total,
          "social state array length mismatch");
  std::vector<uint8_t> live(ss.relPool.size(),0u);
  for(size_t i=0; i<total; ++i) {
    require(ss.foodCargo[i]<=ss.goodsStock[i],"invalid food cargo");
    const uint8_t cap = ss.relCap[i];
    require((cap==0 || cap==uint8_t(InitRelCap) || cap==8 || cap==uint8_t(OrdinaryRelCap) || cap==uint8_t(HubRelCap)) &&
            cap<=relationMaxCap(ss,uint32_t(i)),"invalid social relation cap");
    if(cap==0)
      require(ss.relOffset[i]==0 && ss.relCount[i]==0,"invalid empty social relation bucket");
    require(ss.relCount[i]<=cap,"invalid social relation count");
    require(size_t(ss.relOffset[i])+size_t(cap)<=ss.relPool.size(),"invalid social relation offset");
    if(!ss.relPool.empty()) {
      for(size_t k=0; k<cap; ++k) {
        const size_t pos = size_t(ss.relOffset[i])+k;
        require(live[pos]==0u,"overlapping social relation bucket");
        live[pos] = 1u;
        }
      }
    require(ss.beliefBucket[i]==NoBeliefBucket || ss.beliefBucket[i]<ss.beliefBuckets.size(),"invalid social belief bucket");
    require(ss.activeTask[i]==NoTask || ss.activeTask[i]<ss.tasks.size(),"invalid social activeTask");
    require(ss.pairOf[i]==NoPair || ss.pairOf[i]<ss.pairs.size(),"invalid social pairOf");
    require(ss.dutyGroupOf[i]==NoDutyGroup || ss.dutyGroupOf[i]<ss.dutyGroups.size(),"invalid social dutyGroupOf");
    }
  for(const auto& b:ss.beliefBuckets)
    require(b.count<=BeliefCap,"invalid social belief bucket count");
  for(const auto& t:ss.tasks) {
    require(t.parentId==NoTask || t.parentId<ss.tasks.size(),"invalid social task parentId");
    }
  for(const auto& p:ss.pairs) {
    require(uint8_t(p.phase)<=uint8_t(PairedPhase::Active),"invalid social pair phase");
    require(p.count<=MaxGroupChat,"invalid social pair count");
    require(p.point==NoPoint || p.point<w.points.size(),"invalid social pair point");
    require(p.taskId==NoTask || p.taskId<ss.tasks.size(),"invalid social pair taskId");
    if(p.phase!=PairedPhase::None) {
      require(p.initiator<total,"invalid social pair initiator");
      for(uint8_t k=0; k<p.count; ++k)
        require(p.participants[k]<total,"invalid social pair participant");
      }
    }
  for(uint32_t x:ss.freePairs)
    require(x<ss.pairs.size(),"invalid social freePair index");
  for(const auto& dg:ss.dutyGroups) {
    require(dg.postCount<=4 && dg.memberCount<=8,"invalid social dutyGroup counts");
    for(uint8_t k=0; k<dg.postCount; ++k)
      require(dg.workPoints[k]<w.points.size(),"invalid social dutyGroup workPoint");
    for(uint8_t k=0; k<dg.memberCount; ++k)
      require(dg.members[k]<total,"invalid social dutyGroup member");
    }
  for(const auto& [k,v]:ss.merchantFood) {
    (void)v;
    require(k<total,"invalid social merchantFood npc");
    }
  for(const auto& [k,v]:ss.stealCooldown) {
    (void)v;
    require(k<total,"invalid social stealCooldown npc");
    }
  for(const auto& [k,p]:ss.proposals) {
    require(k<total && p.pairId<ss.pairs.size() && p.fromNpc<total,"invalid social proposal npc or pair");
    require(p.point==NoPoint || p.point<w.points.size(),"invalid social proposal point");
    require(p.taskId==NoTask || p.taskId<ss.tasks.size(),"invalid social proposal taskId");
    }
  for(const auto& [k,v]:ss.pendingTarget) {
    require(k<total,"invalid social pendingTarget");
    const uint32_t slot = uint32_t(v & 0xFFFFFFFFu);
    const auto* act = chosenActivity(s,k);
    if(act && OptionType(act->type)==OptionType::Social && act->kind==uint16_t(SocialAction::TaskWork)) {
      const uint32_t tid = uint32_t(v >> 32);
      require(tid==slot && (tid==NoTask || tid<ss.tasks.size()),"invalid social pendingTarget task");
      } else {
      require(slot==NoNpc || slot==PlayerId || slot<total,"invalid social pendingTarget");
      }
    }
  for(const auto& [k,v]:ss.guestOriginTask) {
    const uint32_t localTid = uint32_t(v & 0xFFFFFFFFu);
    require(k<total && localTid<ss.tasks.size(),"invalid social guestOriginTask");
    }
  require(ss.atPointHead.size()==w.points.size() && ss.atPointTail.size()==w.points.size() &&
          ss.atPointCount.size()==w.points.size() && ss.atPointPrev.size()==total &&
          ss.atPointNext.size()==total && ss.atPointBucket.size()==total,
          "invalid social atPoint dimensions");
  size_t activeIndexed = 0;
  for(size_t i=0; i<total; ++i) {
    const bool active = (s.flags[i] & (Dead | Absent))==0 &&
                        (i<w.npcs.size() || (s.guests[i-w.npcs.size()].flags & Guest::Active)!=0);
    if(active && s.place[i]<w.points.size()) {
      const uint32_t g = w.points.graph[s.place[i]];
      require(ss.atPointBucket[i]==g,"invalid social atPoint membership");
      ++activeIndexed;
      } else {
      require(ss.atPointBucket[i]==NoPoint && ss.atPointPrev[i]==NoNpc && ss.atPointNext[i]==NoNpc,
              "inactive resident in social atPoint");
      }
    }
  size_t bucketSum = 0;
  for(uint32_t g=0; g<ss.atPointCount.size(); ++g) {
    uint32_t walked = 0, prev = NoNpc;
    for(uint32_t p=ss.atPointHead[g]; p!=NoNpc; p=ss.atPointNext[p]) {
      require(p<total && ss.atPointBucket[p]==g && ss.atPointPrev[p]==prev && walked<total,
              "corrupt social atPoint intrusive list");
      prev = p;
      ++walked;
      }
    require(walked==ss.atPointCount[g] && prev==ss.atPointTail[g],"invalid social atPoint bucket count or tail");
    bucketSum += walked;
    }
  require(bucketSum==activeIndexed,"social atPoint count mismatch");
  }

}

namespace {
template<class Codec, class Ledger>
void transferEnergy(Codec& io, Ledger& ledger, const World& w, Time now, bool depletion) {
  const size_t count = w.npcs.size();
  if constexpr(std::is_same_v<Codec,Reader>) {
    require(count<=io.bytes.size()/(10*sizeof(int64_t)),"truncated energy ledger");
    ledger.resize(count);
    }
  require(count>0 && ledger.size()==count,"invalid energy ledger size");
  for(auto& e:ledger) {
    io.scalar(e.reserve);
    io.scalar(e.minimum);
    io.scalar(e.spent);
    io.scalar(e.intake);
    io.scalar(e.overflow);
    io.scalar(e.unmet);
    io.scalar(e.last);
    io.scalar(e.lastMeal);
    io.scalar(e.maxGap);
    io.scalar(e.lowSeconds);
    if(depletion) {
      io.scalar(e.depletionTicks);
      io.scalar(e.workLevel);
      require(e.depletionTicks>=0 && e.depletionTicks<=Energy::MaxTicks && e.workLevel<=7,
              "invalid depletion state");
      }
    require(e.last>=w.startTime() && e.last<=now &&
            (e.lastMeal==-1 || (e.lastMeal>=w.startTime() && e.lastMeal<=e.last)) &&
            e.maxGap>=0 && e.maxGap<=e.last-w.startTime() &&
            e.lowSeconds>=0 && e.lowSeconds<=now-w.startTime(),"invalid energy timeline");
    // Bound the counters before arithmetic so malformed input cannot overflow the balance check.
    constexpr auto limit = std::numeric_limits<int64_t>::max()/4;
    require(e.minimum>=0 && e.minimum<=e.reserve && e.reserve<=Energy::Capacity &&
            e.overflow>=0 && e.overflow<=e.intake && e.intake<=limit &&
            e.unmet>=0 && e.unmet<=e.spent && e.spent<=limit &&
            Energy::Initial+e.intake-e.spent==e.reserve+e.overflow-e.unmet,"invalid energy balance");
    }
  }

template<class Codec, class Units>
void transferFoodUnits(Codec& io, Units& units, size_t count) {
  if constexpr(std::is_same_v<Codec,Reader>) {
    require(count<=io.bytes.size()/(sizeof(Time)+1),"truncated food dates");
    units.resize(count);
    }
  require(units.size()==count,"food date count mismatch");
  Time previous = 0;
  for(auto& unit:units) {
    io.scalar(unit.born);
    io.scalar(unit.attempts);
    require(unit.born>=previous && unit.born<=MaxTime && unit.attempts<=7,"invalid food date or sale history");
    previous = unit.born;
    }
  }

void readFoodDates(Reader& reader, State& s, const SocialConfig& cfg) {
  auto& ss = s.social;
  int32_t lifetime = 0;
  reader.scalar(lifetime);
  require(lifetime==cfg.foodLifetime,"food lifetime mismatch");
  uint32_t stores = 0;
  reader.scalar(stores);
  require(stores<=6*s.flags.size(),"too many food stores");
  for(uint32_t i=0; i<stores; ++i) {
    uint8_t kind = 0;
    uint32_t npc = 0;
    uint16_t count = 0;
    reader.scalar(kind);
    reader.scalar(npc);
    reader.scalar(count);
    require(kind<=uint8_t(FoodStore::Consigned) && npc<s.flags.size(),"invalid food store");
    const auto store = FoodStore(kind);
    require(count>0 && count<=(store==FoodStore::Shelf ? cfg.merchantTargetFood : 16),"invalid food store size");
    auto [it,inserted] = ss.foodDates.try_emplace(std::pair{store,npc});
    require(inserted,"duplicate food store");
    transferFoodUnits(reader,it->second,count);
    ss.foodExpiry.emplace(it->second.front().born+cfg.foodLifetime,store,npc);
    }
  validateFoodDates(ss,s.now,cfg.foodLifetime);
  }

template<class Codec, class Packet>
void transferTravelDates(Codec& io, Packet& tv) {
  io.scalar(tv.foodLifetime);
  io.scalar(tv.foodCargo);
  require(tv.foodLifetime>0 && tv.foodStock<=16 && tv.foodCargo<=4 &&
          tv.foodCargo<=tv.goodsStock,"invalid dated traveler stock");
  transferFoodUnits(io,tv.foodDates,tv.foodStock);
  transferFoodUnits(io,tv.cargoDates,tv.foodCargo);
  }

template<class Codec, class Packet>
void transferTravelSocial(Codec& io, Packet& tv) {
  io.scalar(tv.gold); io.scalar(tv.foodStock); io.scalar(tv.goodsStock);
  io.scalar(tv.mood); io.scalar(tv.safety); io.scalar(tv.beliefCount);
  require(tv.beliefCount<=tv.beliefs.size(),"invalid traveler belief count");
  for(size_t i=0; i<tv.beliefCount; ++i) {
    auto& b = tv.beliefs[i];
    io.scalar(b.subject); io.scalar(b.object); io.scalar(b.timeMin);
    io.scalar(b.kind); io.scalar(b.source); io.scalar(b.strength); io.scalar(b.flags);
    }
  io.scalar(tv.taskWorldHash);
  auto& t = tv.activeTask;
  io.scalar(t.id); io.scalar(t.parentId); io.scalar(t.giver); io.scalar(t.executor);
  io.scalar(t.targetNpc); io.scalar(t.targetObj); io.scalar(t.deadline);
  io.scalar(t.reward); io.scalar(t.kind); io.scalar(t.status);
  }
}

std::string serializeTravelerSocial(const Traveler& tv) {
  if(!tv.hasSocial) return {};
  Writer writer;
  transferTravelSocial(writer,tv);
  if(tv.foodLifetime) {
    writer.scalar(uint8_t(0)); // Legacy trailers contain only a nonzero cargo count.
    transferTravelDates(writer,tv);
    } else {
    require(tv.foodDates.empty() && tv.cargoDates.empty(),"unexpected traveler food dates");
    if(tv.foodCargo)
      writer.scalar(tv.foodCargo);
    }
  return std::move(writer.bytes);
  }

void deserializeTravelerSocial(Traveler& tv, std::string_view bytes) {
  tv.foodCargo = 0;
  tv.foodLifetime = 0;
  tv.foodDates.clear();
  tv.cargoDates.clear();
  tv.hasSocial = !bytes.empty();
  if(!tv.hasSocial) return;
  Reader reader{bytes};
  transferTravelSocial(reader,tv);
  if(!reader.bytes.empty()) {
    reader.scalar(tv.foodCargo);
    if(!tv.foodCargo)
      transferTravelDates(reader,tv);
    else
      require(tv.foodCargo<=tv.goodsStock,"invalid traveler food cargo");
    }
  require(reader.bytes.empty(),"trailing traveler social data");
  }

std::string serialize(const Sim& sim) {
  const auto& w = *sim.world;
  const auto& s = sim.s;
  require(w.exportHash!=0,"a world export is required");
  require(s.batch.size()==0 && s.asked.empty() &&
          std::none_of(s.want.begin(),s.want.end(),[](uint8_t want) { return want!=0; }),"settle decisions before saving");
  require(sim.drained==s.events.size(),"drain the journal before saving");

  const bool hasSocial = !s.social.empty();
  Writer writer{std::string(Magic)};
  validateConsignments(s,w);
  require(!w.config.social.supplyOrders || (w.config.social.strictEconomy && w.config.social.privateHiring),
          "supply orders require strict hiring");
  require(w.config.social.supplyOrders || (!w.config.social.foodReserve && s.social.supply.empty()),
          "unexpected supply orders or reserve");
  const auto strictVersion = w.config.social.supplyOrders ? VersionV10 :
                             w.config.social.households ? VersionV9 :
                             w.config.social.privateHiring ? VersionV8 : VersionV7;
  const bool jobProgress = hasJobProgress(s.social);
  require(!jobProgress || w.config.social.privateHiring,"contract work requires private hiring");
  const bool hasProgress = jobProgress || !s.social.fieldProgress.empty();
  require(!hasProgress || (hasSocial && w.config.social.strictEconomy),"field work requires strict economy");
  const auto socialVersion = w.config.social.strictEconomy ? strictVersion : VersionV5;
  const auto progressVersion = jobProgress ? VersionV12 : VersionV11;
  const auto layout = hasProgress ? progressVersion : (hasSocial ? socialVersion : Version);
  const bool dated = hasSocial && w.config.social.foodLifetime>0;
  require(!dated || w.config.social.strictEconomy,"food dates require strict economy");
  require(dated || (s.social.foodDates.empty() && s.social.foodExpiry.empty()),"unexpected food dates");
  const uint32_t baseVersion = dated ? VersionV13 : layout;
  require(s.energy.empty() || (sim.config.decisions && hasSocial && w.config.social.strictEconomy),
          "energy ledger requires strict decisions");
  const auto decisionVersion = s.energy.empty() ? VersionV14 : VersionV16;
  writer.scalar(sim.config.decisions ? decisionVersion : baseVersion);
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
  transferV2(writer,s,w,sim.config.decisions,w.npcs.size()+s.guests.size(),nullptr);
  if(sim.config.decisions)
    writer.scalar(uint8_t(baseVersion));
  if(hasSocial) {
    transferSocial(writer,s.social,w.npcs.size()+s.guests.size(),w.points.size());
    writer.scalar(uint32_t(s.social.unpaidTasks.size()));
    writer.array(s.social.unpaidTasks,s.social.unpaidTasks.size());
    if(w.config.social.strictEconomy) {
      writer.array(s.social.foodCargo,w.npcs.size()+s.guests.size());
      writer.array(s.social.forageReady,w.points.size());
      if(dated)
        writer.scalar(uint8_t(layout));
      if(hasProgress) {
        writer.scalar(uint8_t(strictVersion));
        writer.scalar(uint32_t(s.social.fieldProgress.size()));
        for(const auto& [npc,work]:s.social.fieldProgress) {
          validateFieldProgress(s,w,npc,work,!s.energy.empty());
          writer.scalar(npc);
          writer.scalar(work.point);
          writer.scalar(work.day);
          writer.scalar(work.seconds);
          }
        }
      writer.scalar(uint32_t(s.social.consignments.size()));
      for(const auto& [shop,lot]:s.social.consignments) {
        writer.scalar(shop);
        writer.scalar(lot.owner);
        writer.scalar(lot.price);
        writer.scalar(lot.expires);
        }
      if(w.config.social.supplyOrders) {
        writer.scalar(uint8_t(w.config.social.households));
        writer.scalar(uint8_t(w.config.social.foodReserve));
        } else if(w.config.social.households)
        writer.scalar(uint8_t(w.config.social.privateHiring));
      if(w.config.social.privateHiring) {
        validateHiring(s,w);
        for(const auto& career:s.social.careers) {
          writer.scalar(career.experience);
          writer.scalar(career.missed);
          }
        writer.scalar(uint32_t(s.social.privateJobs.size()));
        for(const auto& [worker,job]:s.social.privateJobs) {
          writer.scalar(worker);
          writer.scalar(job.employer);
          writer.scalar(job.wage);
          writer.scalar(job.deadline);
          writer.scalar(job.harvested);
          if(jobProgress) {
            writer.scalar(job.worked);
            writer.scalar(job.creditedUntil);
            }
          }
        }
      if(w.config.social.households) {
        validateHomes(s,w);
        for(const auto& home:s.social.homes) {
          writer.scalar(home.partner);
          writer.scalar(home.food);
          writer.scalar(home.gold);
          }
        }
      if(w.config.social.supplyOrders) {
        validateSupply(s,w);
        writer.scalar(uint32_t(s.social.supply.size()));
        for(const auto& [shop,order]:s.social.supply) {
          writer.scalar(shop);
          writer.scalar(order.deadline);
          writer.scalar(order.wage);
          writer.scalar(order.remaining);
          writer.scalar(order.reserve);
          }
        }
      if(dated) {
        validateFoodDates(s.social,s.now,w.config.social.foodLifetime);
        writer.scalar(w.config.social.foodLifetime);
        writer.scalar(uint32_t(s.social.foodDates.size()));
        for(const auto& [key,units]:s.social.foodDates) {
          writer.scalar(uint8_t(key.first));
          writer.scalar(key.second);
          writer.scalar(uint16_t(units.size()));
          transferFoodUnits(writer,units,units.size());
          }
        }
      }
    }
  if(sim.config.decisions)
    writer.array(s.lastDecisionAt,w.npcs.size()+s.guests.size());
  if(!s.energy.empty())
    transferEnergy(writer,s.energy,w,s.now,true);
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
  require(version==VersionV1 || version==VersionV2 || version==Version || version==VersionV4 || version==VersionV5 ||
          version==VersionV6 || version==VersionV7 || version==VersionV8 || version==VersionV9 || version==VersionV10 ||
          version==VersionV11 || version==VersionV12 || version==VersionV13 || version==VersionV14 || version==VersionV15 || version==VersionV16,
          "unsupported version");
  if(version>=VersionV14)
    require(sim.config.decisions,"checkpoint requires decisions mode");
  reader.scalar(world);
  reader.scalar(config);
  reader.scalar(decisions);
  reader.scalar(seed);
  require(world==w.exportHash && config==w.config.resolvedHash && decisions==uint8_t(sim.config.decisions),
          "world, config or decision mode mismatch");

  const bool hasDecisionTimes = version>=VersionV14;
  uint32_t origVersion = version;
  State state;
  RawQueue rawQ;
  if(sim.config.decisions)
    state.batch.stride = w.config.decisions.menu;
  if(version==VersionV1) {
    readV1(reader,state,rawQ,w,sim.config.decisions);
    } else if(version==VersionV2) {
    transferV2(reader,state,w,sim.config.decisions,w.npcs.size(),&rawQ);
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
    transferV2(reader,state,w,sim.config.decisions,w.npcs.size()+state.guests.size(),&rawQ);
    uint32_t payloadVersion = version;
    if(hasDecisionTimes) {
      uint8_t baseVersion = 0;
      reader.scalar(baseVersion);
      require(baseVersion==Version || (baseVersion>=VersionV4 && baseVersion<=VersionV13),
              "invalid decision base layout");
      payloadVersion = baseVersion;
      }
    origVersion = payloadVersion;
    if(payloadVersion>=VersionV4) {
      require(w.config.social.enabled && sim.config.decisions,"social checkpoint requires social config");
      transferSocial(reader,state.social,w.npcs.size()+state.guests.size(),w.points.size());
      if(payloadVersion>=VersionV5) {
        uint32_t count = 0;
        reader.scalar(count);
        require(count<=state.social.tasks.size(),"invalid unpaid reward count");
        reader.array(state.social.unpaidTasks,count);
        for(uint32_t id:state.social.unpaidTasks)
          require(id<state.social.tasks.size() && state.social.tasks[id].status==uint8_t(TaskStatus::Done),
                  "invalid unpaid task");
        }
      require((payloadVersion>=VersionV6)==w.config.social.strictEconomy,"strict economy checkpoint mismatch");
      if(payloadVersion>=VersionV6) {
        reader.array(state.social.foodCargo,state.social.goodsStock.size());
        reader.array(state.social.forageReady,w.points.size());
        const auto& cfg = w.config.social;
        for(auto ready:state.social.forageReady)
          require(ready>=0 && ready<=state.now+cfg.forageCapacity*cfg.forageRegenSec,"invalid forage stock");
        const bool dated = payloadVersion==VersionV13;
        require(dated==(cfg.foodLifetime>0),"food dating mode mismatch");
        if(dated) {
          uint8_t layout = 0;
          reader.scalar(layout);
          require(layout>=VersionV7 && layout<=VersionV12,"invalid dated food layout");
          payloadVersion = layout;
          }
        const bool jobProgress = payloadVersion==VersionV12;
        if(payloadVersion>=VersionV11) {
          uint8_t layout = 0;
          reader.scalar(layout);
          require(layout>=VersionV7 && layout<=VersionV10,"invalid strict economy layout");
          payloadVersion = layout;
          uint32_t count = 0;
          reader.scalar(count);
          require((jobProgress || count) && count<=state.flags.size(),"invalid field worker count");
          for(uint32_t i=0; i<count; ++i) {
            uint32_t npc = 0;
            FieldProgress work{};
            reader.scalar(npc);
            reader.scalar(work.point);
            reader.scalar(work.day);
            reader.scalar(work.seconds);
            validateFieldProgress(state,w,npc,work,version==VersionV16);
            require(state.social.fieldProgress.emplace(npc,work).second,"duplicate field worker");
            }
          }
        require((payloadVersion==VersionV10)==cfg.supplyOrders,"supply checkpoint mismatch");
        if(payloadVersion>=VersionV7) {
          uint32_t count = 0;
          reader.scalar(count);
          require(count<=state.social.merchantFood.size(),"invalid consignment count");
          for(uint32_t i=0; i<count; ++i) {
            uint32_t shop = 0;
            reader.scalar(shop);
            auto [it,inserted] = state.social.consignments.try_emplace(shop);
            require(inserted,"duplicate consignment shop");
            reader.scalar(it->second.owner);
            reader.scalar(it->second.price);
            reader.scalar(it->second.expires);
            require(state.social.consignmentByOwner.emplace(it->second.owner,shop).second,
                    "invalid or duplicate consignment owner");
            }
          validateConsignments(state,w);
          }
        uint8_t hiring = uint8_t(payloadVersion==VersionV8 || payloadVersion==VersionV10);
        uint8_t households = uint8_t(payloadVersion==VersionV9);
        uint8_t reserve = 0;
        if(payloadVersion==VersionV10) {
          reader.scalar(households);
          reader.scalar(reserve);
          } else if(payloadVersion==VersionV9)
          reader.scalar(hiring);
        require(households==uint8_t(cfg.households),"household checkpoint mismatch");
        require(reserve==uint8_t(cfg.foodReserve),"food reserve checkpoint mismatch");
        require(hiring==uint8_t(cfg.privateHiring),"private hiring checkpoint mismatch");
        if(cfg.privateHiring) {
          state.social.careers.resize(w.npcs.size());
          for(auto& career:state.social.careers) {
            reader.scalar(career.experience);
            reader.scalar(career.missed);
            }
          uint32_t count = 0;
          reader.scalar(count);
          require(count<=state.social.merchantFood.size(),"invalid private job count");
          for(uint32_t i=0; i<count; ++i) {
            uint32_t worker = 0;
            reader.scalar(worker);
            auto [it,inserted] = state.social.privateJobs.try_emplace(worker);
            require(inserted,"duplicate private job worker");
            reader.scalar(it->second.employer);
            reader.scalar(it->second.wage);
            reader.scalar(it->second.deadline);
            reader.scalar(it->second.harvested);
            if(jobProgress) {
              reader.scalar(it->second.worked);
              reader.scalar(it->second.creditedUntil);
              }
            state.social.hiredWorker.emplace(it->second.employer,worker);
            }
          validateHiring(state,w);
          }
        require(!jobProgress || hasJobProgress(state.social),"missing private job progress");
        if(cfg.households) {
          state.social.homes.resize(w.npcs.size());
          for(auto& home:state.social.homes) {
            reader.scalar(home.partner);
            reader.scalar(home.food);
            reader.scalar(home.gold);
            }
          validateHomes(state,w);
          }
        if(cfg.supplyOrders) {
          uint32_t count = 0;
          reader.scalar(count);
          require(count<=state.social.merchantFood.size(),"invalid supply order count");
          for(uint32_t i=0; i<count; ++i) {
            uint32_t shop = 0;
            reader.scalar(shop);
            auto [it,inserted] = state.social.supply.try_emplace(shop);
            require(inserted,"duplicate supply shop");
            reader.scalar(it->second.deadline);
            reader.scalar(it->second.wage);
            reader.scalar(it->second.remaining);
            reader.scalar(it->second.reserve);
            }
          validateSupply(state,w);
          }
        if(dated)
          readFoodDates(reader,state,cfg);
        } else {
        state.social.foodCargo.assign(state.social.goodsStock.size(),0);
        }
      } else {
      require(!(w.config.social.enabled && sim.config.decisions && (w.npcs.size()+state.guests.size())>0),
              "missing social state for social config");
      }
    }
  const size_t totalSlots = w.npcs.size()+state.guests.size();
  if(hasDecisionTimes) {
    reader.array(state.lastDecisionAt,totalSlots);
    for(SimTime dt:state.lastDecisionAt)
      require(dt==NoSimTime || (validTime(dt) && dt<=state.now),"invalid lastDecisionAt");
    } else if(sim.config.decisions) {
    state.lastDecisionAt.assign(totalSlots,NoSimTime);
    }
  if(version>=VersionV15) {
    require(!state.social.empty() && w.config.social.strictEconomy,"energy ledger requires strict economy");
    transferEnergy(reader,state.energy,w,state.now,version==VersionV16);
    }
  require(reader.bytes.empty(),"trailing data");
  validateRawQueue(rawQ,state,w,sim.config.decisions);
  populateEventQueue(state,rawQ,w,sim.config.decisions);
  validateActors(state,w,sim.config.decisions);
  validateSocial(state,w);
  if(!state.social.relPool.empty()) {
    auto& ss = state.social;
    std::vector<uint8_t> live(ss.relPool.size(),0u);
    for(size_t i=0; i<ss.relCap.size(); ++i)
      for(size_t k=0; k<ss.relCap[i]; ++k)
        live[size_t(ss.relOffset[i])+k] = 1u;
    size_t pos = 0;
    while(pos<live.size()) {
      if(live[pos]!=0u) {
        ++pos;
        continue;
        }
      size_t end = pos+1;
      while(end<live.size() && live[end]==0u)
        ++end;
      while(end-pos>=InitRelCap) {
        const size_t rem = end-pos;
        const uint8_t chunkCap = rem>=HubRelCap ? uint8_t(HubRelCap) :
                                 rem>=OrdinaryRelCap ? uint8_t(OrdinaryRelCap) :
                                 rem>=8 ? uint8_t(8) : uint8_t(InitRelCap);
        ss.relFree[relationBucketIndex(chunkCap)].push_back(uint32_t(pos));
        pos += chunkCap;
        }
      pos = end;
      }
    }
  detail::rebuildGuestSlotIndex(state,w.npcs.size());
  sim.s = std::move(state);
  detail::rebuildPlaces(sim);
  if(origVersion<VersionV4)
    detail::rebuildSocialIndex(sim);
  if(w.config.social.strictEconomy && !sim.s.social.empty())
    for(uint32_t npc=0;npc<sim.s.state.size();++npc)
      detail::rememberFieldTarget(sim,npc);
  sim.sameSecCache.clear();
  sim.seed = seed;
  sim.drained = 0;
  }

}
