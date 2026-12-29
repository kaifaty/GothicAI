#include "testbench_internal.h"

#include <cctype>
#include <charconv>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>
#if defined(__APPLE__)
#include <mach/mach.h>
#include <sys/resource.h>
#elif defined(__linux__)
#include <sys/resource.h>
#endif

#include "../game/societyexport.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "world/world.h"
#include "world/residentdistrict.h"
#include "world/objects/npc.h"

using namespace testbench_detail;

// Bench-only society commands over the LIVE world, after bench commands such as `npcscale` have
// changed it. `society export <name>` writes the stand's world (format v3) for the offline stand.
// `society start <name>` writes that export and engages the permanent Society pilot on it at the
// current game time, so a population probe can A/B the existing far-ownership machinery at scale.
// The export and the start happen within one command (no world step between them): the projection's
// fresh-world check requires startTime == now. The pilot itself is the existing flag-gated engine
// path; without this command the game is unchanged.

namespace {

void setSocietyEnv(const char* name, const char* value) {
#ifdef _WIN32
  const auto error = _putenv_s(name,value);
#else
  const auto error = setenv(name,value,1);
#endif
  if(error!=0)
    throw std::runtime_error(std::string("cannot set ")+name);
  }

std::pair<uint64_t,uint64_t> processMemoryBytes() {
  uint64_t rss = 0, peak = 0;
#if defined(__APPLE__)
  mach_task_basic_info info{};
  mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
  if(task_info(mach_task_self(),MACH_TASK_BASIC_INFO,reinterpret_cast<task_info_t>(&info),&count)==KERN_SUCCESS)
    rss = info.resident_size;
  rusage usage{};
  if(getrusage(RUSAGE_SELF,&usage)==0 && usage.ru_maxrss>0)
    peak = uint64_t(usage.ru_maxrss);
#elif defined(__linux__)
  std::ifstream st("/proc/self/status");
  std::string line;
  while(std::getline(st,line)) {
    if(line.starts_with("VmRSS:")) {
      const auto* p = line.c_str()+6;
      while(*p==' ' || *p=='\t') ++p;
      rss = std::strtoull(p,nullptr,10)*1024ull;
      } else if(line.starts_with("VmHWM:")) {
      const auto* p = line.c_str()+6;
      while(*p==' ' || *p=='\t') ++p;
      peak = std::strtoull(p,nullptr,10)*1024ull;
      }
    }
  if(peak==0) {
    rusage usage{};
    if(getrusage(RUSAGE_SELF,&usage)==0 && usage.ru_maxrss>0)
      peak = uint64_t(usage.ru_maxrss)*1024ull;
    }
#endif
  return {rss,peak};
  }

std::string sanitizeName(std::string name) {
  for(char& c:name)
    if(!(std::isalnum(uint8_t(c)) || c=='-' || c=='_' || c=='.'))
      c='-';
  return name;
  }

// Writes the live world's export; returns the path, or empty on failure.
std::string writeExport(World& w, const std::string& name) {
  const auto result = SocietyExport::build(w);
  const auto path   = outDir+"/"+name;
  std::ofstream out(path,std::ios::binary|std::ios::trunc);
  out.write(result.json.data(),std::streamsize(result.json.size()));
  out.flush();
  const bool ok = bool(out);
  out.close();
  if(!ok) {
    say("society: cannot write "+path);
    return {};
    }
  say("society export: "+path+"; "+result.summary+"; "+std::to_string(result.json.size())+" bytes");
  event("society_export","\"path\":"+jsonStr(path)+",\"bytes\":"+std::to_string(result.json.size()));
  return path;
  }

}

namespace testbench_detail {

bool societyExportCommand(const std::vector<std::string>& a, World& w) {
  if(a.size()==4 && a[1]=="witness") {
    const auto key=a[2]+"#"+a[3];
    auto* npc=SocietyExport::atKey(w,key);
    if(npc==nullptr)
      throw std::runtime_error("missing native society witness: "+key);
    bench.subject=npc;
    const auto* point=npc->currentWayPoint();
    if(!point)
      point=w.findWayPoint(npc->position());
    event("resident_witness","\"key\":"+jsonStr(key)+",\"slot\":"+std::to_string(w.npcId(npc))+
          ",\"start\":"+jsonStr(point ? std::string_view(point->name) : std::string_view{}));
    return true;
    }
  if(a.size()==2 && a[1]=="nearby") {
    if(!w.residentDistrict() || !w.player())
      throw std::runtime_error("society nearby needs a district and the player");
    auto& district=*w.residentDistrict();
    const auto p=w.player()->position();
    const auto result=district.nearby(w,{p.x,p.y,p.z},6000.f);
    event("resident_interest","\"residents\":"+std::to_string(result.residents)+",\"tested_groups\":"+std::to_string(result.testedGroups)+
          ",\"nearest\":"+(result.nearest==Society::NoNpc ? "null" : std::to_string(result.nearest)));
    return true;
    }
  if(a.size()==2 && (a[1]=="district" || a[1]=="status")) {
    const auto [rssBytes,peakRssBytes]=processMemoryBytes();
    if(!w.residentDistrict()) {
      if(a[1]=="district")
        throw std::runtime_error("no resident district installed");
      event("resident_district","\"installed\":false,\"residents\":0,\"native_npcs\":"+std::to_string(w.npcCount())+
            ",\"rss_bytes\":"+std::to_string(rssBytes)+",\"peak_rss_bytes\":"+std::to_string(peakRssBytes));
      return true;
      }
    const auto& d = *w.residentDistrict();
    const auto& publication=d.lastPublication();
    const auto mem=d.memoryStats();
    event("resident_district","\"installed\":true,\"residents\":"+std::to_string(d.size())+
          ",\"routine_clocks\":"+std::to_string(d.clocks())+
          ",\"regions\":"+std::to_string(mem.regions)+",\"templates\":"+std::to_string(mem.templates)+
          ",\"active_bodies\":"+std::to_string(d.activeBodies())+
          ",\"materialized\":"+std::to_string(d.materializedCount())+
          ",\"dematerialized\":"+std::to_string(d.dematerializedCount())+
          ",\"migrations\":"+std::to_string(d.migrationCount())+
          ",\"auto_departures\":"+std::to_string(d.autoDepartureCount())+
          ",\"auto_returns\":"+std::to_string(d.autoReturnCount())+
          ",\"migration_streams\":"+std::to_string(d.migrationStreamCount())+
          ",\"in_transit\":"+std::to_string(d.inTransitCount())+
          ",\"reservations_bound\":"+std::to_string(d.reservationsBoundCount())+
          ",\"overrides\":"+std::to_string(d.overrideCount())+
          ",\"active_encounters\":"+std::to_string(d.activeEncounterCount())+
          ",\"resolved_encounters\":"+std::to_string(d.resolvedEncounterCount())+
          ",\"combat_events\":"+std::to_string(d.combatEventCount())+
          ",\"live_to_far_combats\":"+std::to_string(d.liveToFarCombatCount())+
          ",\"far_to_live_combats\":"+std::to_string(d.farToLiveCombatCount())+
          ",\"combat_ns\":"+std::to_string(d.lastCombatNs())+
          ",\"max_combat_ns\":"+std::to_string(d.maxCombatNs())+
          ",\"border_ns\":"+std::to_string(publication.borderNs)+
          ",\"max_border_ns\":"+std::to_string(publication.maxBorderNs)+
          ",\"total_border_ns\":"+std::to_string(publication.totalBorderNs)+
          ",\"state_bytes\":"+std::to_string(mem.stateBytes)+",\"queue_bytes\":"+std::to_string(mem.queueBytes)+
          ",\"index_bytes\":"+std::to_string(mem.indexBytes)+",\"batch_bytes\":"+std::to_string(mem.batchBytes)+
          ",\"source_bytes\":"+std::to_string(mem.compressedSourceBytes)+
          ",\"rss_bytes\":"+std::to_string(rssBytes)+",\"peak_rss_bytes\":"+std::to_string(peakRssBytes)+
          ",\"last_due\":"+std::to_string(publication.at)+",\"queue_pops\":"+std::to_string(publication.events)+
          ",\"publish_ns\":"+std::to_string(publication.elapsedNs)+
          ",\"prepared\":"+(publication.prepared ? "true" : "false")+
          ",\"ready_at_due\":"+(publication.ready ? "true" : "false")+
          ",\"worker_ns\":"+std::to_string(publication.prepareNs)+",\"worker_batch_ns\":"+std::to_string(publication.batchNs)+
          ",\"wait_ns\":"+std::to_string(publication.waitNs)+
          ",\"max_advance_ns\":"+std::to_string(publication.maxAdvanceNs)+
          ",\"total_wait_ns\":"+std::to_string(publication.totalWaitNs)+
          ",\"missed_deadlines\":"+std::to_string(publication.missedDeadlines)+
          ",\"native_npcs\":"+std::to_string(w.npcCount()));
    return true;
    }
  if(a.size()==3 && a[1]=="bodies") {
    size_t maxBodies = 0;
    const auto end = a[2].data()+a[2].size();
    const auto [last,error] = std::from_chars(a[2].data(),end,maxBodies);
    if(error!=std::errc{} || last!=end || !w.residentDistrict())
      throw std::runtime_error("society bodies needs an installed district and a numeric limit");
    w.residentDistrict()->setAutoBodyLimit(maxBodies);
    return true;
    }
  if((a.size()==3 || a.size()==4 || a.size()==5) && a[1]=="migrate") {
    if(!w.residentDistrict())
      throw std::runtime_error("society migrate needs an installed district");
    char* endRate = nullptr;
    const double ratePerHour = std::strtod(a[2].c_str(),&endRate);
    if(endRate==a[2].c_str() || *endRate!='\0' || ratePerHour<0.0)
      throw std::runtime_error("society migrate needs a non-negative rate_per_hour");
    uint32_t dwellMin = 60;
    if(a.size()>=4) {
      const auto end = a[3].data()+a[3].size();
      const auto [last,error] = std::from_chars(a[3].data(),end,dwellMin);
      if(error!=std::errc{} || last!=end)
        throw std::runtime_error("society migrate needs numeric dwell_min");
      }
    const std::string_view prefix = a.size()==5 ? std::string_view(a[4]) : std::string_view{};
    w.residentDistrict()->configureMigration(w,ratePerHour,dwellMin,dwellMin,prefix);
    event("resident_migrate","\"rate_per_hour\":"+std::to_string(ratePerHour)+
          ",\"dwell_min\":"+std::to_string(dwellMin)+
          ",\"streams\":"+std::to_string(w.residentDistrict()->migrationStreamCount()));
    return true;
    }
  // society fight <a> <b> [lethal|0] [training]
  if(a.size()>=4 && a.size()<=6 && a[1]=="fight") {
    if(!w.residentDistrict())
      throw std::runtime_error("society fight needs an installed district");
    uint32_t idA=0, idB=0;
    const auto [lA,eA]=std::from_chars(a[2].data(),a[2].data()+a[2].size(),idA);
    const auto [lB,eB]=std::from_chars(a[3].data(),a[3].data()+a[3].size(),idB);
    if(eA!=std::errc{} || lA!=a[2].data()+a[2].size() || eB!=std::errc{} || lB!=a[3].data()+a[3].size())
      throw std::runtime_error("society fight needs two numeric resident ids");
    const bool lethal = a.size()>=5 && (a[4]=="lethal" || a[4]=="1" || a[4]=="true");
    if(a.size()==6 && a[5]!="training")
      throw std::runtime_error("the last word of society fight is training");
    const bool training = a.size()==6;
    const auto start = training ? w.residentDistrict()->startTrainingEncounter(w,idA,idB,lethal)
                                : w.residentDistrict()->startEncounter(w,idA,idB,lethal);
    event("resident_fight","\"a\":"+std::to_string(idA)+",\"b\":"+std::to_string(idB)+
          ",\"lethal\":"+(lethal ? "true" : "false")+",\"training\":"+(training ? "true" : "false")+
          ",\"ok\":"+(start==ResidentDistrict::FightStart::Started ? "true" : "false")+
          ",\"start\":\""+std::string(ResidentDistrict::name(start))+"\""+
          ",\"active_encounters\":"+std::to_string(w.residentDistrict()->activeEncounterCount()));
    return true;
    }
  if(a.size()==5 && a[1]=="item") {
    if(!w.residentDistrict())
      throw std::runtime_error("society item needs an installed district");
    uint32_t id=0;
    int32_t delta=0;
    const auto [lId,eId]=std::from_chars(a[2].data(),a[2].data()+a[2].size(),id);
    const auto [lD,eD]=std::from_chars(a[4].data(),a[4].data()+a[4].size(),delta);
    if(eId!=std::errc{} || lId!=a[2].data()+a[2].size() || eD!=std::errc{} || lD!=a[4].data()+a[4].size())
      throw std::runtime_error("society item needs numeric id, symbol, and signed delta");
    const bool ok = w.residentDistrict()->modifyInventory(w,id,a[3],delta);
    size_t liveCount = 0;
    if(auto* npc = w.residentDistrict()->body(id)) {
      const size_t cls = w.rules().findSymbolIndex(a[3]);
      if(cls!=size_t(-1))
        liveCount = npc->itemCount(cls);
      }
    const auto correction = w.residentDistrict()->itemCorrection(id,a[3]);
    event("resident_item","\"id\":"+std::to_string(id)+",\"symbol\":"+jsonStr(a[3])+
          ",\"delta\":"+std::to_string(delta)+",\"ok\":"+(ok ? "true" : "false")+
          ",\"live_count\":"+std::to_string(liveCount)+
          ",\"override_delta\":"+std::to_string(correction.delta)+
          ",\"override_at_least\":"+std::to_string(correction.atLeast));
    return true;
    }
  if((a.size()==4 || a.size()==5) && a[1]=="travel") {
    uint32_t id=0;
    const auto end=a[2].data()+a[2].size();
    const auto [last,error]=std::from_chars(a[2].data(),end,id);
    if(error!=std::errc{} || last!=end || !w.residentDistrict())
      throw std::runtime_error("society travel needs an installed district, numeric id, and target region");
    const std::string_view targetPoint = a.size()==5 ? std::string_view(a[4]) : std::string_view{};
    const bool ok = w.residentDistrict()->startTravel(w,id,a[3],targetPoint);
    event("resident_travel","\"id\":"+std::to_string(id)+",\"target_region\":"+jsonStr(a[3])+
          ",\"target_point\":"+jsonStr(targetPoint)+",\"ok\":"+(ok ? "true" : "false"));
    return true;
    }
  if(a.size()==3 && (a[1]=="resident" || a[1]=="meet" || a[1]=="body")) {
    uint32_t id=0;
    const auto end=a[2].data()+a[2].size();
    const auto [last,error]=std::from_chars(a[2].data(),end,id);
    if(error!=std::errc{} || last!=end || !w.residentDistrict())
      throw std::runtime_error("society resident needs an installed district and a numeric id");
    auto& district=*w.residentDistrict();
    if(a[1]=="meet") {
      district.selectWalker(id);
      return true;
      }
    if(a[1]=="body") {
      auto* npc=district.body(id);
      if(!npc)
        throw std::runtime_error("selected district resident has no native body");
      bench.subject=npc;
      const auto p=npc->position();
      const auto floor=w.physic()->landRay(p+Tempest::Vec3(0,30,0),60.f);
      const auto goal=npc->navigationGoal();
      event("resident_body","\"key\":"+jsonStr(district.resident(w,id).key)+",\"slot\":"+std::to_string(w.npcId(npc))+
            ",\"world_ms\":"+std::to_string(w.time().toInt())+",\"native_npcs\":"+std::to_string(w.npcCount())+
            ",\"hp\":"+std::to_string(npc->attribute(ATR_HITPOINTS))+
            ",\"interactive\":"+(npc->interactive()!=nullptr ? "true" : "false")+
            ",\"locked_fp\":"+(npc->lockedWayPoint()!=nullptr ? jsonStr(npc->lockedWayPoint()->name) : "null")+
            ",\"is_attack\":"+(npc->isAttack() ? "true" : "false")+
            ",\"cm\":["+std::to_string(p.x)+","+std::to_string(p.y)+","+std::to_string(p.z)+"]"+
            ",\"floor_cm\":"+(floor.hasCol ? std::to_string(floor.v.y) : "null")+
            ",\"collision\":"+(npc->hasCollision() ? "true" : "false")+
            ",\"state\":"+jsonStr(w.rules().symbolName(npc->currentState().ptr))+",\"goal\":"+jsonStr(goal.name));
      return true;
      }
    const auto now=w.time().toInt()/1000;
    const auto resident=district.resident(w,id);
    event("resident","\"id\":"+std::to_string(id)+",\"key\":"+jsonStr(resident.key)+
          ",\"region\":"+jsonStr(resident.region)+",\"in_transit\":"+(resident.inTransit ? "true" : "false")+
          ",\"state\":"+jsonStr(resident.state)+
          ",\"from\":"+jsonStr(resident.from)+",\"to\":"+jsonStr(resident.to)+",\"now\":"+std::to_string(now)+
          ",\"world_ms\":"+std::to_string(w.time().toInt())+
          ",\"depart\":"+std::to_string(resident.depart)+",\"arrive\":"+std::to_string(resident.arrive)+
          ",\"began\":"+std::to_string(resident.began)+",\"ends\":"+std::to_string(resident.ends)+
          ",\"edge_from\":"+jsonStr(resident.edgeFrom)+",\"edge_to\":"+jsonStr(resident.edgeTo)+
          ",\"routine_place\":"+(resident.routinePlace==Society::NoObject ? "null" : std::to_string(resident.routinePlace))+
          ",\"waiting\":"+(resident.waiting ? "true" : "false")+
          ",\"hp\":"+std::to_string(resident.hp)+
          ",\"in_combat\":"+(resident.inCombat ? "true" : "false")+
          ",\"feet\":["+std::to_string(resident.feet[0])+","+std::to_string(resident.feet[1])+","+std::to_string(resident.feet[2])+"]"+
          ",\"position\":["+std::to_string(resident.position[0])+","+std::to_string(resident.position[1])+","+
          std::to_string(resident.position[2])+"],\"native_npcs\":"+std::to_string(w.npcCount()));
    return true;
    }
  if(a.size()<2) {
    say("society: usage: society export <name> | society start <name>");
    return true;
    }
  const std::string name = sanitizeName(a.size()>2 ? a[2] : "world.json");
  if(a[1]=="export") {
    writeExport(w,name);
    return true;
    }
  if(a[1]=="start") {
    const auto path = writeExport(w,name);
    if(path.empty())
      return true;
    setSocietyEnv("JIVAT_SOCIETY_WORLD",path.c_str());
    setSocietyEnv("JIVAT_SOCIETY_PILOT_GROUP","32");
    setSocietyEnv("JIVAT_SOCIETY_PILOT_WIDE","1");
    setSocietyEnv("JIVAT_SOCIETY_PILOT_EARLY","1");
    w.startSocietyProjection(GameSession::clockRate());
    const bool active = w.persistentSocietyEnabled();
    say(std::string("society start: ")+(active ? "permanent pilot active":"projection inactive (world mismatch)"));
    event("society_start",std::string("\"active\":")+(active ? "true":"false"));
    return true;
    }
  say("society: usage: society export <name> | society start <name>");
  return true;
  }

}
