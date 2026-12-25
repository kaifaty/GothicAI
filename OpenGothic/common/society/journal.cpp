#include "journal.h"

#include <cstdio>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <type_traits>

namespace Society {
namespace {

template<class T>
void put(std::string& out, T v) {
  // Little-endian whatever the machine.
  using U = std::make_unsigned_t<T>;
  const U u = U(v);
  for(size_t i=0; i<sizeof(T); ++i)
    out.push_back(char(uint8_t(u>>(8*i))));
  }

uint32_t time32(Time t) {
  if(t<0 || t>Time(std::numeric_limits<uint32_t>::max()))
    throw std::out_of_range("society journal: a time does not fit the record's u32 field");
  return uint32_t(t);
  }

// As the engine's journal cleans text for its CSV (common/npcdayjournal.cpp).
void clean(std::string& out, std::string_view s) {
  if(s.empty()) {
    out += '-';
    return;
    }
  for(char c:s)
    out += (c==',' || c=='\n' || c=='\r' || c=='"') ? '_' : c;
  }

void minutes(std::string& out, Time seconds) {
  char buf[32];
  const int n = std::snprintf(buf,sizeof(buf),"%.2f",double(seconds)/60.0);
  out.append(buf,size_t(n));
  }

}

namespace Journal {

std::string header(const World& w, uint64_t seed, std::string_view policy) {
  const size_t needs = needCount(w);
  if(!policy.empty() && needs==0)
    throw std::invalid_argument("society journal: decisions need needs");
  std::string out(Magic,sizeof(Magic));
  const uint32_t ver = !policy.empty() ? (w.config.social.enabled ? SocialVersion : DecisionsVersion)
                     : needs>0 ? NeedsVersion : Version;
  put(out,ver);
  put(out,RecordBytes);
  put(out,w.exportHash);
  put(out,seed);
  put(out,int64_t(w.startTime()));
  put(out,uint32_t(w.npcs.size()));
  put(out,uint32_t(w.points.size()));
  put(out,uint32_t(w.stateNames.size()));
  for(const auto& name:w.stateNames) {
    put(out,uint16_t(name.size()));
    out += name;
    }
  if(needs==0)
    return out;
  put(out,w.config.hash);
  put(out,uint32_t(needs));
  for(const auto& id:w.config.needs.id) {
    put(out,uint16_t(id.size()));
    out += id;
    }
  if(policy.empty())
    return out;
  put(out,uint16_t(policy.size()));
  out += policy;
  put(out,uint32_t(w.config.decisions.menu));
  return out;
  }

void append(std::string& out, std::span<const Event> events) {
  out.reserve(out.size()+events.size()*RecordBytes);
  for(const auto& e:events) {
    put(out,time32(e.time));
    put(out,e.npc);
    put(out,uint8_t(e.kind));
    put(out,e.reason);
    put(out,e.entry);
    put(out,e.a);
    put(out,e.b);
    put(out,e.kind==EventKind::TravelStarted ? time32(e.c) : uint32_t(e.c));
    }
  }

}

namespace Marks {

std::string header(const World& w, bool decisions) {
  std::string out = "t_min,key,routine,state,moving,point,to,arrive_min,x,y,z,display_name";
  for(const auto& id:w.config.needs.id)
    out += ",need_"+id;
  if(decisions)
    out += ",source,target";
  return out+"\n";
  }

void append(std::string& out, Sim& sim) {
  const auto& w = *sim.world;
  const auto& s = sim.s;
  const Time  start = w.startTime();
  const size_t needs = s.needSince.empty() ? 0 : needCount(w);
  char t[32];
  const int tn = std::snprintf(t,sizeof(t),"%lld,",(long long)((s.now-start)/60));
  for(uint32_t i=0; i<w.npcs.size(); ++i) {
    out.append(t,size_t(tn));
    out += w.npcs.key[i];
    out += ',';
    if(const auto e = s.entry[i]; e!=NoEntry) {
      const auto k = w.entryIndex(i,e);
      char buf[48];
      const int n = std::snprintf(buf,sizeof(buf),"%u %02u:%02u-%02u:%02u ",unsigned(e),
                                  unsigned(w.routines.start[k]/60),unsigned(w.routines.start[k]%60),
                                  unsigned(w.routines.end[k]/60),unsigned(w.routines.end[k]%60));
      out.append(buf,size_t(n));
      out += w.stateNames[w.routines.state[k]];
      out += ' ';
      clean(out,w.routines.pointName[k]);
      } else {
      out += '-';
      }
    out += ',';
    if(s.state[i]!=NoState)
      out += w.stateNames[s.state[i]]; else
      out += '-';
    const bool moving = (s.flags[i] & Moving)!=0;
    out += moving ? ",1," : ",0,";
    clean(out,w.points.name[s.place[i]]);
    out += ',';
    const auto at = position(sim,i);
    if(moving) {
      clean(out,w.points.name[s.dest[i]]);
      out += ',';
      minutes(out,s.arrive[i]-start);
      } else {
      out += "-,-";
      }
    char pos[96];
    const int pn = std::snprintf(pos,sizeof(pos),",%.1f,%.1f,%.1f",double(at[0]),double(at[1]),double(at[2]));
    out.append(pos,size_t(pn));
    out += ',';
    clean(out,w.npcs.name.at(i));
    for(size_t k=0; k<needs; ++k) {
      if(!w.npcNeeds[i] || (!w.needActive.empty() && !w.needActive[size_t(i)*needs+k])) {
        out += ",-";
        continue;
        }
      char level[32];
      const int ln = std::snprintf(level,sizeof(level),",%.4f",needLevel(sim,i,k));
      out.append(level,size_t(ln));
      }
    if(!s.mode.empty()) {
      if(s.mode[i]!=uint8_t(Mode::Chosen)) {
        out += ",routine,-";
        } else {
        const auto* act = chosenActivity(s,i);
        if(act!=nullptr && OptionType(act->type)==OptionType::Social) {
          out += ",social,action:";
          out += std::to_string(unsigned(act->kind));
          } else {
          out += ",need,";
          out += w.config.objectKinds.id[act->kind];
          out += ':';
          if(OptionType(act->type)==OptionType::Object) {
            const auto& vob = w.objects.vob[act->object];
            if(vob.empty())
              out += "#"+std::to_string(act->object); else
              clean(out,vob);
            } else {
            clean(out,w.points.name[act->point]);
            }
          }
        }
      }
    out += '\n';
    }
  }

}

std::string formatTraceLine(const World& w, const Event& e) {
  const int64_t day  = e.time/DaySeconds;
  const int64_t tod  = ((e.time%DaySeconds)+DaySeconds)%DaySeconds;
  const int     hh   = int(tod/3600);
  const int     mm   = int((tod%3600)/60);
  const auto npcName = [&](uint32_t id) -> std::string {
    if(id==PlayerId) return "HERO";
    if(id<w.npcs.size()) return w.npcs.name[id].empty() ? w.npcs.key[id] : w.npcs.name[id];
    return "#"+std::to_string(id);
    };
  const auto ptName = [&](uint32_t p) -> std::string {
    return p<w.points.size() ? w.points.name[p] : "-";
    };
  char head[48];
  std::snprintf(head,sizeof(head),"D%lld %02d:%02d %-14s ",(long long)day,hh,mm,eventName(e.kind));
  std::ostringstream os;
  os << head;
  switch(e.kind) {
    case EventKind::RoutineEntry:
      os << "routine " << (e.a<w.stateNames.size() ? w.stateNames[e.a] : "-") << " @ " << ptName(e.b);
      break;
    case EventKind::TravelStarted:
      os << ptName(e.a) << " -> " << ptName(e.b);
      break;
    case EventKind::Arrived:
      os << "at " << ptName(e.a);
      break;
    case EventKind::ActivityStarted:
      os << (e.a<w.stateNames.size() ? w.stateNames[e.a] : "-") << " @ " << ptName(e.b);
      break;
    case EventKind::NeedThreshold:
      os << (e.a<w.config.needs.id.size() ? w.config.needs.id[e.a] : "?")
         << (e.reason==0 ? " fell to " : " rose above ")
         << (e.b==2 ? "CRITICAL" : "low");
      break;
    case EventKind::SocialProposed:
      os << "proposed action=" << e.a << " to " << npcName(e.b) << " @ " << ptName(uint32_t(e.c));
      break;
    case EventKind::SocialResponded:
      os << (e.reason ? "ACCEPTED" : "DECLINED") << " action=" << e.a << " from " << npcName(e.b);
      break;
    case EventKind::SocialPaired:
      os << (e.reason==0 ? "started" : e.reason==2 ? "joined" : "finished")
         << " paired action=" << e.a << " with " << npcName(e.b) << " @ " << ptName(uint32_t(e.c));
      break;
    case EventKind::GossipPassed:
      os << "told " << npcName(e.a) << " belief kind=" << unsigned(e.reason)
         << " about " << npcName(e.b) << " (str=" << e.c << ")";
      break;
    case EventKind::TradeDone:
      os << (e.reason==uint8_t(SocialAction::TradeBuyMeal) ? "bought meal"
          : e.reason==uint8_t(SocialAction::TradeBuyFood) ? "bought food" : "sold goods")
         << " with " << npcName(e.a) << " for " << e.b << " gold (qty=" << e.c << ")";
      break;
    case EventKind::HelpGiven:
      os << (e.reason==uint8_t(SocialAction::HelpShareFood) ? "shared food" : "gave coin")
         << " to " << npcName(e.a) << " (amt=" << e.b << ")";
      break;
    case EventKind::TaskChanged:
      os << "task#" << e.a << " kind=" << e.b << " status=" << unsigned(e.reason) << " target=" << npcName(uint32_t(e.c));
      break;
    case EventKind::ConflictHappened:
      os << (e.reason==uint8_t(SocialAction::ConflictAmends) ? "made amends"
          : e.reason==uint8_t(SocialAction::ConflictAccuse) ? "accused" : "argued")
         << " with " << npcName(e.a) << (e.b ? (" ("+std::to_string(e.b)+" gold)") : "");
      break;
    case EventKind::ShiftHandoff:
      os << "handoff to " << npcName(e.a) << " (group=" << e.b << ", beliefs=" << unsigned(e.reason)
         << ", wage=" << e.c << " gold)";
      break;
    case EventKind::StealHappened:
      os << (e.reason ? "CAUGHT stealing" : "stole unseen") << " from " << npcName(e.a)
         << " (gold=" << e.b << ", food=" << e.c << ")";
      break;
    case EventKind::PatchApplied:
      os << "patch kind=" << unsigned(e.reason) << " other=" << npcName(e.a) << " val=" << e.b;
      break;
    case EventKind::PatchRejected:
      os << "patch REJECTED reason=" << unsigned(e.reason) << " kind=" << e.a;
      break;
    default:
      os << "a=" << e.a << " b=" << e.b << " c=" << e.c;
      break;
    }
  return os.str();
  }

}
