#include "startupfloor.h"

#include <Tempest/Log>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "loadprobe.h"
#include "physics/dynamicworld.h"
#include "world/objects/npc.h"
#include "world/world.h"

namespace {

// fixNpcFloorPosition tests points up to distBias + 800 cm away: 150 at insertion, 100 in the final placement.
constexpr float FixReach   = 150.f + 800.f;
constexpr float PlaceReach = 100.f + 800.f;

enum class Mode : uint8_t { Off, Exact, Loose };

Mode mode() {
  static const Mode value = [] {
    const char* env = std::getenv("JIVAT_STARTUP_FLOOR_DEFER");
    if(env==nullptr || std::strcmp(env,"loose")==0 || std::strcmp(env,"1")==0)
      return Mode::Loose;
    if(std::strcmp(env,"0")==0)
      return Mode::Off;
    if(std::strcmp(env,"exact")==0)
      return Mode::Exact;
    Tempest::Log::e("JIVAT_STARTUP_FLOOR_DEFER=",env,": expected 0, exact or loose; using loose");
    return Mode::Loose;
    }();
  return value;
  }

bool loosePlacement() {
  return mode()==Mode::Loose;
  }

float distXZ(const Tempest::Vec3& a, const Tempest::Vec3& b) {
  const float dx = a.x-b.x, dz = a.z-b.z;
  return std::sqrt(dx*dx+dz*dz);
  }

constexpr const char* noneExternals[] = {
  "hlp_random", "hlp_isvalidnpc", "hlp_isvaliditem", "hlp_isitem", "hlp_getnpc", "hlp_getinstanceid",
  "wld_getday", "wld_setguildattitude", "wld_getguildattitude", "wld_exchangeguildattitudes", "wld_istime",
  "wld_israining", "wld_assignroomtoguild",
  "wld_setmobroutine", "wld_insertitem",
  "npc_isinstate", "npc_isinroutine", "npc_wasinstate", "npc_isdead", "npc_knowsinfo",
  "npc_settalentskill", "npc_gettalentskill", "npc_settalentvalue", "npc_gettalentvalue",
  "npc_setrefusetalk", "npc_refusetalk", "npc_hasitems", "npc_hasspell", "npc_getinvitem", "npc_getinvitembyslot",
  "npc_hasequippedarmor", "npc_setperctime", "npc_percenable", "npc_percdisable", "npc_isplayer",
  "npc_getstatetime", "npc_setstatetime", "npc_getequippedmeleeweapon", "npc_getequippedrangedweapon",
  "npc_getequippedarmor", "npc_hasequippedweapon", "npc_hasequippedmeleeweapon", "npc_hasequippedrangedweapon",
  "npc_getactivespell", "npc_getactivespellisscroll", "npc_getactivespellcat", "npc_setactivespellinfo",
  "npc_getactivespelllevel", "npc_settrueguild", "npc_gettrueguild", "npc_getattitude", "npc_getpermattitude",
  "npc_setattitude", "npc_settempattitude", "npc_hasbodyflag", "npc_getlasthitspellid", "npc_getlasthitspellcat",
  "npc_checkinfo", "npc_isinfightmode", "npc_getreadiedweapon", "npc_hasreadiedweapon",
  "npc_hasreadiedmeleeweapon", "npc_hasreadiedrangedweapon", "npc_hasrangedweaponwithammo",
  "npc_isdrawingspell", "npc_isdrawingweapon", "npc_isincutscene", "npc_gettarget",
  "ta_min", "createinvitem", "createinvitems", "perc_setrange", "mob_hasitems",
  "log_createtopic", "log_settopicstatus", "log_addentry", "info_addchoice", "info_clearchoices",
  "infomanager_hasfinished", "snd_play", "game_initgerman", "game_initenglish",
  };

constexpr const char* argsExternals[] = {
  "npc_changeattribute",
  "mdl_setvisual", "mdl_setvisualbody", "mdl_setmodelfatness", "mdl_applyoverlaymds", "mdl_applyoverlaymdstimed",
  "mdl_removeoverlaymds", "mdl_setmodelscale", "mdl_startfaceani", "mdl_applyrandomani",
  "mdl_applyrandomanifreq", "mdl_applyrandomfaceani",
  "npc_settofightmode", "npc_settofistmode",
  "equipitem", "npc_removeinvitem", "npc_removeinvitems", "npc_clearinventory", "npc_exchangeroutine",
  "npc_getdisttowp", "npc_getdisttonpc", "npc_getnearestwp", "npc_getnextwp", "npc_isonfp", "npc_getheighttonpc",
  "npc_getdisttoitem", "npc_getheighttoitem", "npc_getdisttoplayer", "npc_canseenpc", "npc_canseenpcfreelos",
  "npc_canseeitem", "npc_getportalguild", "npc_isinplayersroom", "npc_getbodystate", "npc_getlookattarget",
  "wld_getmobstate", "snd_play3d",
  };

} // namespace

void fixNpcFloorPosition(World& world, Npc& npc, float angle0, float distBias) {
  LoadProbe::Startup::Detail::Scope detail("fix_position");
  auto* dynPtr = world.physic();
  if(dynPtr == nullptr)
    return;
  auto& dyn  = *dynPtr;
  auto  pos0 = npc.position();
  // Distant routines keep the baked waypoint or interaction anchor. The
  // returning physical actor resolves the live floor in updateSimpleMovement.
  if(!npc.isPlayer() && !dyn.terrainReady(pos0,pos0,800.f+distBias)) {
    npc.updateTransform();
    return;
    }

  if(!npc.hasCollision()) {
    auto ray = dyn.ray(pos0 + Tempest::Vec3(0, 100, 0), pos0 + Tempest::Vec3(0, -200, 0));
    if(ray.hasCol && std::abs(pos0.y - ray.v.y) < 10.f) {
      npc.updateTransform();
      return;
      }
    }

  for(int r = 0; r <= 800; r += 20) {
    for(int ang = 0; ang < 360; ang += 30) {
      float a = float((float(ang) + angle0) * M_PI / 180.0);
      float d = float(r) + distBias;
      auto  p = pos0 + Tempest::Vec3(std::cos(a) * d, 0, std::sin(a) * d);

      auto ray = dyn.ray(p + Tempest::Vec3(0, 100, 0), p + Tempest::Vec3(0, -1000, 0));
      detail.work();
      if(!ray.hasCol)
        continue;
      p.y = ray.v.y;
      npc.setPosition(p);
      if(!npc.hasCollision()) {
        npc.updateTransform();
        return;
        }
      if(d == 0) {
        // no need to loop multiple angles, with R of zero
        break;
        }
      }
    }
  }

StartupFloor::Access StartupFloor::classify(std::string_view external) {
  for(auto n : noneExternals)
    if(external == n)
      return Access::None;
  for(auto n : argsExternals)
    if(external == n)
      return Access::Args;
  if(external == "wld_insertnpc")
    return Access::None; // handled by inserted()
  return Access::All;
  }

bool StartupFloor::enabled() {
  return mode() != Mode::Off;
  }

size_t StartupFloor::registerExternal(std::string_view name, Access a) {
  ExternalStat st;
  st.name   = std::string(name);
  st.access = a;
  externals.push_back(std::move(st));
  return externals.size() - 1;
  }

void StartupFloor::begin(World* world) {
  worldPtr = world;
  pending.clear();
  inserts = deferred = cleared = 0;
  std::fill(std::begin(byReason), std::end(byReason), 0);
  for(auto& e : externals)
    e = ExternalStat{e.name, e.access};
  window.clear();
  globalReads = 0;
  isActive = enabled();
  }

void StartupFloor::end() {
  if(!isActive)
    return;
  while(!pending.empty())
    materialise(*pending.front().npc, R_End);
  if(LoadProbe::enabled())
    report();
  isActive = false;
  worldPtr = nullptr;
  }

void StartupFloor::inserted(Npc& npc) {
  if(worldPtr == nullptr)
    worldPtr = &npc.world();
  ++inserts;
  if(LoadProbe::enabled())
    window[&npc] = Window{};
  Entry e;
  e.npc    = &npc;
  e.anchor = npc.position();
  e.seq    = npc.creationSeq();
  pending.push_back(e);
  npc.setStartupFloorPending(true);
  if(npc.isDead()) {
    materialise(npc, R_Dead);
    return;
    }
  ++deferred;
  }

void StartupFloor::external(size_t id, Npc* const* args, size_t count) {
  auto& st = externals[id];
  if(LoadProbe::enabled()) {
    ++st.calls;
    if(!pending.empty())
      ++st.callsPending;
    for(size_t i = 0; i < count; ++i) {
      auto it = window.find(args[i]);
      if(it == window.end() || it->second.placed)
        continue;
      if(st.access == Access::None)
        ++it->second.dataCalls; else
        ++it->second.reads;
      if(args[i]->startupFloorPending())
        ++st.pendingArgs;
      }
    if(st.access == Access::All)
      ++globalReads;
    }
  if(pending.empty() || st.access == Access::None)
    return;
  if(st.access == Access::All) {
    st.materialised += pending.size();
    while(!pending.empty())
      materialise(*pending.front().npc, R_External);
    return;
    }
  for(size_t i = 0; i < count; ++i) {
    Npc* npc = args[i];
    if(npc == nullptr)
      continue;
    const size_t before = pending.size();
    if(npc->startupFloorPending())
      materialise(*npc, R_External);
    materialiseNewerNear(npc->position(), FixReach + 2.f * radius(npc), npc->creationSeq(), R_Neighbour);
    st.materialised += before - pending.size();
    }
  }

void StartupFloor::beforeResetMove(Npc& npc, const Tempest::Vec3& dest) {
  if(!isActive)
    return;
  placed(npc);
  if(pending.empty())
    return;
  if(loosePlacement()) {
    if(npc.startupFloorPending()) {
      pending.erase(pending.begin() + ptrdiff_t(find(npc)));
      npc.setStartupFloorPending(false);
      ++cleared;
      }
    return;
    }
  const float r = radius(&npc);
  const bool          self   = npc.startupFloorPending();
  const Tempest::Vec3 from   = self ? pending[find(npc)].anchor : npc.position();
  const float         reachF = (self ? FixReach : 0.f) + FixReach + 2.f * r;
  const float         reachT = PlaceReach + FixReach + 2.f * r;
  const uint32_t      seq    = npc.creationSeq();
  for(size_t i = 0; i < pending.size();) {
    auto& e = pending[i];
    if(e.npc == &npc) {
      ++i;
      continue;
      }
    bool need = distXZ(e.anchor, dest) <= reachT;
    if(!need && e.seq > seq)
      need = distXZ(e.anchor, from) <= reachF;
    if(!need) {
      ++i;
      continue;
      }
    const size_t before = pending.size();
    materialise(*e.npc, R_ResetMove);
    i = (pending.size() < before) ? 0 : i + 1;
    }
  if(npc.startupFloorPending()) {
    const size_t at = find(npc);
    pending.erase(pending.begin() + ptrdiff_t(at));
    npc.setStartupFloorPending(false);
    ++cleared;
    }
  }

void StartupFloor::beforeKeep(Npc& npc) {
  if(!isActive)
    return;
  placed(npc);
  if(npc.startupFloorPending())
    materialise(npc, R_Keep);
  }

void StartupFloor::placed(const Npc& npc) {
  auto it = window.find(&npc);
  if(it != window.end())
    it->second.placed = true;
  }

void StartupFloor::forget(Npc& npc) {
  const size_t at = find(npc);
  if(at < pending.size())
    pending.erase(pending.begin() + ptrdiff_t(at));
  npc.setStartupFloorPending(false);
  window.erase(&npc);
  }

void StartupFloor::materialise(Npc& npc, Reason r) {
  const size_t at = find(npc);
  if(at >= pending.size())
    return;
  const Entry e = pending[at];
  materialiseNear(e.anchor, 2.f * FixReach + 2.f * radius(&npc), e.seq, R_Neighbour);

  const size_t now = find(npc);
  pending.erase(pending.begin() + ptrdiff_t(now));
  npc.setStartupFloorPending(false);
  ++byReason[r];

  auto& wrld = npc.world();
  auto* phys = wrld.physic();
  if(phys != nullptr)
    phys->setNpcReplaySeq(e.seq);
  fixNpcFloorPosition(wrld, npc, 0, 150);
  if(phys != nullptr)
    phys->setNpcReplaySeq(0);
  }

void StartupFloor::materialiseNear(const Tempest::Vec3& at, float reach, uint32_t olderThan, Reason r) {
  for(size_t i = 0; i < pending.size();) {
    auto& e = pending[i];
    if(e.seq >= olderThan || distXZ(e.anchor, at) > reach) {
      ++i;
      continue;
      }
    materialise(*e.npc, r);
    i = 0;
    }
  }

void StartupFloor::materialiseNewerNear(const Tempest::Vec3& at, float reach, uint32_t newerThan, Reason r) {
  for(size_t i = 0; i < pending.size();) {
    auto& e = pending[i];
    if(e.seq <= newerThan || distXZ(e.anchor, at) > reach) {
      ++i;
      continue;
      }
    materialise(*e.npc, r);
    i = 0;
    }
  }

size_t StartupFloor::find(const Npc& npc) const {
  for(size_t i = 0; i < pending.size(); ++i)
    if(pending[i].npc == &npc)
      return i;
  return pending.size();
  }

float StartupFloor::radius(const Npc* hint) const {
  const World* w = worldPtr ? worldPtr : (hint ? &hint->world() : nullptr);
  if(w == nullptr && !pending.empty())
    w = &pending.front().npc->world();
  return (w != nullptr && w->physic() != nullptr) ? w->physic()->npcMaxRadiusXZ() : 0.f;
  }

void StartupFloor::report() const {
  char line[512];
  std::snprintf(line, sizeof(line),
                "[loadprobe-floor] inserts=%llu deferred=%llu cleared=%llu external=%llu neighbour=%llu reset_move=%llu keep=%llu dead=%llu end=%llu",
                (unsigned long long)inserts, (unsigned long long)deferred, (unsigned long long)cleared,
                (unsigned long long)byReason[R_External], (unsigned long long)byReason[R_Neighbour],
                (unsigned long long)byReason[R_ResetMove], (unsigned long long)byReason[R_Keep],
                (unsigned long long)byReason[R_Dead], (unsigned long long)byReason[R_End]);
  Tempest::Log::i(line);
  for(auto& e : externals) {
    if(e.calls == 0)
      continue;
    const char* access = e.access == Access::None ? "none" : (e.access == Access::Args ? "args" : "all");
    std::snprintf(line, sizeof(line),
                  "[loadprobe-floor-external] name=%s access=%s calls=%llu calls_pending=%llu pending_args=%llu materialised=%llu",
                  e.name.c_str(), access, (unsigned long long)e.calls, (unsigned long long)e.callsPending,
                  (unsigned long long)e.pendingArgs, (unsigned long long)e.materialised);
    Tempest::Log::i(line);
    }
  std::vector<uint32_t> reads, data;
  for(auto& w : window) {
    reads.push_back(w.second.reads);
    data.push_back(w.second.dataCalls);
    }
  auto summary = [](std::vector<uint32_t>& v, uint32_t& nonZero, uint64_t& sum, uint32_t& mx) {
    nonZero = 0; sum = 0; mx = 0;
    for(auto x : v) {
      nonZero += (x > 0 ? 1u : 0u);
      sum += x;
      mx = std::max(mx, x);
      }
    };
  uint32_t rn = 0, rm = 0, dn = 0, dm = 0;
  uint64_t rs = 0, ds = 0;
  summary(reads, rn, rs, rm);
  summary(data, dn, ds, dm);
  std::snprintf(line, sizeof(line),
                "[loadprobe-floor-reads] npcs=%zu read_npcs=%u reads=%llu max_per_npc=%u data_npcs=%u data_calls=%llu data_max_per_npc=%u all_calls=%llu",
                window.size(), rn, (unsigned long long)rs, rm, dn, (unsigned long long)ds, dm, (unsigned long long)globalReads);
  Tempest::Log::i(line);
  }
