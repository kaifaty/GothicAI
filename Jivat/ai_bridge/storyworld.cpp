#include "storyworld.h"

#include <Tempest/Log>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <utility>
#include <vector>

#include "game/gamerules.h"
#include "game/bodycontroller.h"
#include "game/inventory.h"
#include "game/storyscripthost.h"
#include "modkit/modhooks.h"
#include "modkit/modhost.h"
#include "modkit/worldadapter.h"
#include "physics/dynamicworld.h"
#include "utils/ascii.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include "chesttake.h"
#include "exprjson.h"
#include "jsonread.h"
#include "jsonwriter.h"
#include "knockout.h"
#include "npcfind.h"
#include "npcchests.h"
#include "npcsteal.h"
#include "npcview.h"
#include "storyeffects.h"

using namespace Tempest;

namespace {

constexpr uint64_t ScanMs   = 500;   // how often deaths are looked for
constexpr uint64_t ReportMs = 1000;  // how often tags are reported

using AiNpc::upper;

std::string symbolOf(World& world, const Npc& npc) {
  return AiNpc::npcSymbol(world,npc);
  }

Npc* bySymbol(World& world, std::string_view symbol) {
  const auto id = AiNpc::npcInstanceId(world,symbol);
  return id ? world.findNpcByInstance(*id) : nullptr;
  }

float distance(const Npc& a, const Npc& b) {
  auto d = a.position()-b.position();
  return std::sqrt(d.x*d.x+d.y*d.y+d.z*d.z);
  }

std::string_view symbolKindName(IStoryScriptHost::SymbolKind kind) {
  using Kind = IStoryScriptHost::SymbolKind;
  switch(kind) {
    case Kind::Npc:      return "npc";
    case Kind::Item:     return "item";
    case Kind::Info:     return "info";
    case Kind::Constant: return "const";
    case Kind::Variable: return "var";
    case Kind::Function: return "func";
    case Kind::Other:    return "other";
    }
  return "other";
  }

template<class F>
void eachString(const rapidjson::Value& msg, const char* key, F f) {
  auto it = msg.FindMember(key);
  if(it==msg.MemberEnd() || !it->value.IsArray())
    return;
  for(auto& v : it->value.GetArray())
    if(v.IsString())
      f(upper(std::string_view(v.GetString(),v.GetStringLength())));
  }

}

StoryWorld::StoryWorld(std::function<void(std::string&&)> send, std::function<void(World&,Npc&)> release)
  :send(std::move(send)), release(std::move(release)) {
  }

void StoryWorld::clear() {
  tags.clear();
  deaths.clear();
  nextScan = nextReport = 0;
  }

int StoryWorld::spawn(World& world, const rapidjson::Value& msg, std::string& error) {
  Npc*       pl    = world.player();
  const auto inst  = upper(JsonRead::str(msg,"instance"));
  const auto tag   = std::string(JsonRead::str(msg,"tag"));
  const auto near  = JsonRead::str(msg,"near");
  const auto count = std::clamp<int64_t>(JsonRead::integer(msg,"count",1),1,20);
  const auto id    = AiNpc::npcInstanceId(world,inst);
  Npc*       at    = near.empty() ? pl : bySymbol(world,near);
  if(!id || at==nullptr || pl==nullptr || tag.empty()) {
    error = tag.empty() ? "no tag" : !id ? "unknown instance " + inst : "unknown npc to spawn near";
    return 0;
    }
  if(auto name = JsonRead::str(msg,"waypoint"); !name.empty()) {
    // where the scripts would put them, as Wld_InsertNpc does
    if(world.findPoint(name)==nullptr) {
      error = "unknown waypoint " + std::string(name);
      return 0;
      }
    int made = 0;
    for(int64_t i=0; i<count; ++i)
      if(Npc* n = world.addNpc(*id,name)) {
        tags[tag].push_back(n->entityId());
        made++;
        }
    Log::i("[story] spawned ",made," ",inst," at ",name," as ",tag);
    if(made==0)
      error = "could not spawn";
    return made;
    }
  // in a row across the way from the npc to the player, so they stand on ground both have walked
  const float dist = float(JsonRead::integer(msg,"distance",600));
  auto        base = at->position();
  float       dx   = std::cos(at->rotationRad()), dz = std::sin(at->rotationRad());
  if(at!=pl) {
    const auto  d   = pl->position()-base;
    const float len = std::sqrt(d.x*d.x+d.z*d.z);
    if(len>1) {
      dx = d.x/len;
      dz = d.z/len;
      }
    }
  int made = 0;
  for(int64_t i=0; i<count; ++i) {
    auto pos   = base;
    float side = float(i-count/2)*150.f;
    pos.x += dist*dx - side*dz;
    pos.z += dist*dz + side*dx;
    if(Npc* n = world.addNpc(*id,pos)) {
      tags[tag].push_back(n->entityId());
      made++;
      }
    }
  Log::i("[story] spawned ",made," ",inst," as ",tag);
  if(made==0)
    error = "could not spawn";
  return made;
  }

int StoryWorld::tag(World& world, const rapidjson::Value& msg) {
  const auto t     = std::string(JsonRead::str(msg,"tag"));
  int        found = 0;
  if(t.empty())
    return 0;
  auto& list = tags[t];
  eachString(msg,"npcs",[&](const std::string& name) {
    if(Npc* n = bySymbol(world,name)) {
      const auto eid = n->entityId();
      if(std::find(list.begin(),list.end(),eid)==list.end())
        list.push_back(eid);
      found++;
      }
    });
  Log::i("[story] tagged ",found," npc(s) as ",t);
  return found;
  }

void StoryWorld::watch(const rapidjson::Value& msg) {
  auto& list = watchers[std::string(JsonRead::str(msg,"owner"))];
  list.clear();
  eachString(msg,"npcs",[&](const std::string& name) { list.push_back(name); });
  }

bool StoryWorld::effects(World& world, const rapidjson::Value& msg, std::string& error, std::string& value) {
  Npc* npc = bySymbol(world,JsonRead::str(msg,"npc"));
  Npc* pl  = world.player();
  if(npc==nullptr || pl==nullptr) {
    error = "no npc " + std::string(JsonRead::str(msg,"npc"));
    return false;
    }
  auto* script = world.rules().storyHost();
  if(script==nullptr) {
    error = "no story script";
    return false;
    }
  std::vector<StoryEffect> list;
  if(auto it = msg.FindMember("effects"); it!=msg.MemberEnd() && it->value.IsArray()) {
    for(auto& x : it->value.GetArray()) {
      StoryEffect e;
      error = StoryEffect::read(x,*script,e);
      if(!error.empty())
        return false;
      list.push_back(std::move(e));
      }
    }
  std::vector<ChestTake::Request> takes;
  for(auto& e : list) {
    if(e.kind=="chest_take")
      takes.push_back({e.chest,e.item,e.count});
    // v39: a mission item (ITEM_MISSION) never goes from one npc to another
    const auto id = e.kind=="give" && e.toNpc ? script->findItemInstance(e.item) : std::nullopt;
    if(auto* it = id ? const_cast<Inventory&>(npc->inventory()).getItem(*id) : nullptr; it!=nullptr && it->isMission()) {
      error = "a mission item: " + e.item;
      return false;
      }
    }
  // Mandatory for chest_take even without check:true: no partial take, no mission stack, and no
  // earlier effect may run before every requested source stack passes preflight.
  error = ChestTake::check(takes,[&](const std::string& chest, const std::string& item)
      -> std::optional<ChestTake::Stock> {
    auto* source = NpcChests::find(world,chest);
    if(source==nullptr)
      return std::nullopt;
    const auto id = script->findItemInstance(item);
    if(!id)
      return std::nullopt;
    auto* stock = source->inventory().getItem(*id);
    return ChestTake::Stock{int64_t(source->inventory().itemCount(*id)),stock!=nullptr && stock->isMission()};
    });
  if(!error.empty())
    return false;
  const auto inspect = [](Npc* actor) {
    Knockout::Actor state;
    if(actor==nullptr)
      return state;
    state.exists = true;
    state.human = actor->world().rules().isHumanGuild(actor->guild());
    state.hero = actor->isPlayer();
    state.dead = actor->isDead();
    state.down = actor->isDown();
    state.immortal = actor->isImmortal();
    state.insideSimulation = actor->processPolicy()==NpcProcessPolicy::AiNormal;
    state.bodyControlled = BodyController::owns(*actor);
    state.externalControl = actor->isExternalControl();
    state.hp = actor->attribute(ATR_HITPOINTS);
    if(auto* weapon = actor->currentMeleeWeapon())
      state.weapon = AiNpc::itemSymbol(actor->world(),weapon->clsId());
    return state;
    };
  // Mandatory even without check:true, before any other effect or controller release.
  struct FightOutcome {
    Npc* by = nullptr;
    Knockout::Result knockout;
    Knockout::WoundResult wound;
    };
  std::vector<FightOutcome> outcomes(list.size());
  std::map<Npc*,Knockout::Actor> actors;
  auto actor = [&](Npc* n) -> Knockout::Actor& { return actors.try_emplace(n,inspect(n)).first->second; };
  for(size_t i=0;i<list.size();++i) {
    const auto& e = list[i];
    if(e.kind!="knockout" && e.kind!="wound")
      continue;
    auto& outcome = outcomes[i];
    outcome.by = bySymbol(world,e.by);
    auto& self = actor(npc);
    auto& by = actor(outcome.by);
    if(e.kind=="knockout") {
      outcome.knockout = Knockout::check(self,by,npc==outcome.by,e.loss);
      error = outcome.knockout.error;
      if(error.empty()) {
        self.down = true; // a second knockout of this self rejects the entire batch
        self.hp = 1;
        by.hp = outcome.knockout.winnerHp;
        }
      } else {
      outcome.wound = Knockout::wound(self,by,npc==outcome.by,e.loss,e.byLoss);
      error = outcome.wound.error;
      if(error.empty()) {
        self.hp = outcome.wound.selfHp;
        by.hp = outcome.wound.byHp;
        }
      }
    if(!error.empty())
      return false;
    }
  if(JsonRead::boolean(msg,"check",false)) {
    // all or nothing (v10, a deal): each giver must have all it gives, or nothing happens; what the npc
    // creates (v17, its stash) is its own to give, and the hero must have the learning points of all
    // that is taught
    std::map<std::pair<bool,std::string>,int64_t> need;  // (the hero gives, item) -> count
    std::map<std::string,int64_t>                 made;  // item -> created for the npc
    int64_t                                       lp = 0;
    for(auto& e : list) {
      if(e.kind=="give")
        need[{!e.toHero && !e.toNpc,e.item}] += e.count;
      else if(e.kind=="create")
        made[e.item] += e.count;
      else if(e.kind=="teach") {
        const int32_t cost = e.learnCost(*script,*npc,*pl,error);
        if(cost<0)
          return false;
        lp += cost;
        }
      }
    for(auto& [k,count] : need) {
      Npc&         giver = k.first ? *pl : *npc;
      const auto   id    = script->findItemInstance(k.second);
      const auto   has   = int64_t(id ? giver.itemCount(*id) : 0) + (k.first ? 0 : made[k.second]);
      if(has<count) {
        error = "missing: " + std::string(k.first ? "hero " : "npc ") + k.second + " " + std::to_string(count) +
                " (has " + std::to_string(has) + ")";
        return false;
        }
      }
    if(lp>pl->learningPoints()) {
      error = "missing: hero LP " + std::to_string(lp) + " (has " + std::to_string(pl->learningPoints()) + ")";
      return false;
      }
    }
  const auto who = symbolOf(world,*npc);
  for(size_t i=0;i<list.size();++i) {
    auto& e = list[i];
    auto* winner = outcomes[i].by;
    auto& outcome = outcomes[i].knockout;
    if(e.kind=="wound") {
      const auto& wounded = outcomes[i].wound;
      npc->mutableHandle().attribute[ATR_HITPOINTS] = wounded.selfHp;
      winner->mutableHandle().attribute[ATR_HITPOINTS] = wounded.byHp;
      rapidjson::StringBuffer buf;
      rapidjson::Writer<rapidjson::StringBuffer> result(buf);
      result.StartObject();
      result.Key("self_hp"); result.Int(wounded.selfHp);
      result.Key("by_hp"); result.Int(wounded.byHp);
      result.EndObject();
      value.assign(buf.GetString(),buf.GetSize());
      continue;
      }
    if(e.kind=="knockout") {
      winner->mutableHandle().attribute[ATR_HITPOINTS] = outcome.winnerHp;
      outcome.dropped.clear();
      if(auto* weapon = npc->currentMeleeWeapon()) {
        const auto id = weapon->clsId();
        outcome.dropped = AiNpc::itemSymbol(world,id);
        Matrix4x4 at;
        at.identity();
        at.translate(npc->position());
        world.addItemDyn(id,at,npc->instanceSymbol())->setCount(1);
        // Unequip even a stacked weapon so the native fall cannot drop another copy.
        npc->unequipItem(id);
        npc->delItem(id,1);
        }
      npc->setLastHitBy(winner);
      npc->setRagdollDown(false); // onNoHealth(false, HS_NoSound), no combat perceptions
      rapidjson::StringBuffer buf;
      rapidjson::Writer<rapidjson::StringBuffer> result(buf);
      result.StartObject();
      result.Key("winner_hp"); result.Int(outcome.winnerHp);
      result.Key("dropped");
      if(outcome.dropped.empty())
        result.Null(); else
        result.String(outcome.dropped.data(),rapidjson::SizeType(outcome.dropped.size()));
      result.EndObject();
      value.assign(buf.GetString(),buf.GetSize());
      continue;
      }
    if(e.kind=="mod_tool") {
      modkit::AiToolCallHookResult hookRes;
      if(auto* mh = world.modHost(); mh != nullptr && mh->hasAiToolCallHook()) {
        modkit::RealWorldAdapter adapter(world);
        modkit::AiToolCallHookInput in;
        in.toolName  = e.tool;
        in.npcSymbol = who;
        in.npc       = npc->entityId();
        in.player    = pl->entityId();
        in.argsJson  = e.argsJson;
        hookRes      = mh->evaluateAiToolCall(adapter, in);
        }
      rapidjson::StringBuffer buf;
      rapidjson::Writer<rapidjson::StringBuffer> result(buf);
      result.StartObject();
      result.Key("handled");  result.Bool(hookRes.handled);
      result.Key("ok");       result.Bool(hookRes.ok);
      result.Key("response"); result.String(hookRes.message.data(), rapidjson::SizeType(hookRes.message.size()));
      result.EndObject();
      value.assign(buf.GetString(), buf.GetSize());
      continue;
      }
    if(e.kind=="attack" || e.kind=="refuse_talk" || e.kind=="calm")
      release(world,*npc);  // the scripts carry these out: an npc the server holds is let go first
    e.run(*script,*npc,*pl,who);
    }
  return true;
  }

std::string StoryWorld::nearby(World& world, const rapidjson::Value& msg) {
  Npc*        at     = bySymbol(world,JsonRead::str(msg,"npc"));
  const float radius = float(JsonRead::integer(msg,"radius",2000));
  if(at==nullptr)
    return {};
  rapidjson::StringBuffer                    buf;
  rapidjson::Writer<rapidjson::StringBuffer> w(buf);
  w.StartArray();
  world.detectNpc(at->position(),radius,[&](Npc& n) {
    if(&n==at || n.isPlayer() || n.isDead() || n.isMonster())
      return;
    const float d = distance(*at,n);
    if(d>radius)
      return;
    auto sym  = symbolOf(world,n);
    auto name = n.displayName();
    w.StartObject();
    w.Key("npc");      w.String(sym.data(),rapidjson::SizeType(sym.size()));
    w.Key("name");     w.String(name.data(),rapidjson::SizeType(name.size()));
    w.Key("distance"); w.Int(int(d));
    w.Key("guild");    w.Uint(n.guild());
    w.EndObject();
    });
  w.EndArray();
  return std::string(buf.GetString(),buf.GetSize());
  }

std::string StoryWorld::state(World& world, const rapidjson::Value& msg) {
  auto* script = world.rules().storyHost();
  Npc*       pl = world.player();
  rapidjson::StringBuffer                    buf;
  rapidjson::Writer<rapidjson::StringBuffer> w(buf);
  auto key = [&](const std::string& k) { w.Key(k.data(),rapidjson::SizeType(k.size())); };
  w.StartObject();

  w.Key("vars");
  w.StartObject();
  if(script!=nullptr) {
    eachString(msg,"vars",[&](const std::string& name) {
      const auto symbol = name.starts_with(DirectorSymbolPrefix) ? name : storygraph::symbolName(name);
      if(const auto value = script->globalIntSymbol(symbol)) {
        key(name);
        w.Int(*value);
        }
      });
    }
  w.EndObject();

  w.Key("npcs");
  w.StartObject();
  Npc* near = bySymbol(world,JsonRead::str(msg,"near"));
  eachString(msg,"npcs",[&](const std::string& name) {
    Npc* n = bySymbol(world,name);
    key(name);
    w.StartObject();
    w.Key("state");
    w.String(n==nullptr ? "absent" : n->isDead() ? "dead" : "alive");
    if(n!=nullptr) {
      auto display = n->displayName();
      w.Key("name");
      w.String(display.data(),rapidjson::SizeType(display.size()));
      // v48: authoritative positions for a batch of far NPCs, without running their bodies.
      const auto pos = n->position()+world.regionOrigin();
      w.Key("pos");
      w.StartArray(); w.Double(pos.x); w.Double(pos.y); w.Double(pos.z); w.EndArray();
      }
    if(n!=nullptr && near!=nullptr) {
      // alive or dead: how far an npc would go to see for itself, and whether it sees it from here (v12)
      w.Key("distance");
      w.Int(int(distance(*near,*n)));
      w.Key("seen");
      w.Bool(near!=n && npcSees(*near,*n));
      }
    w.EndObject();
    });
  w.EndObject();

  w.Key("knows");
  w.StartObject();
  if(pl!=nullptr && script!=nullptr) {
    eachString(msg,"knows",[&](const std::string& name) {
      if(const auto known = script->queryNpcKnowsInfo(*pl,storygraph::symbolName(name))) {
        key(name);
        w.Bool(*known);
        }
      });
    }
  w.EndObject();

  w.Key("symbols");
  w.StartObject();
  if(script!=nullptr) {
    eachString(msg,"symbols",[&](const std::string& name) {
      const auto symbol = name.starts_with(DirectorSymbolPrefix) ? name : storygraph::symbolName(name);
      if(const auto kind = script->storySymbolKind(symbol)) {
        key(name);
        const auto label = symbolKindName(*kind);
        w.String(label.data(),rapidjson::SizeType(label.size()));
        }
      });
    }
  w.EndObject();

  std::vector<std::pair<std::string,int32_t>> itemValues;
  w.Key("items");
  w.StartObject();
  if(script!=nullptr) {
    eachString(msg,"items",[&](const std::string& name) {
      const auto id = script->findItemInstance(name);
      if(!id)
        return;
      if(const auto display = script->itemNameForQuery(*id)) {
        key(name);
        w.String(display->data(),rapidjson::SizeType(display->size()));
        }
      if(const auto val = script->itemValueForQuery(*id))
        itemValues.emplace_back(name,*val);
      });
    }
  w.EndObject();

  w.Key("item_values");
  w.StartObject();
  for(const auto& [name,value] : itemValues) {
    key(name);
    w.Int(value);
    }
  w.EndObject();

  if(auto target = msg.FindMember("deed_target"); target!=msg.MemberEnd() && target->value.IsObject()) {
    const auto preview = NpcSteal::preview(world,target->value);
    w.Key("deed_target");
    w.RawValue(preview.data(),preview.size(),rapidjson::kObjectType);
    }

  const auto now = world.time();
  w.Key("dialog");   w.Bool(world.isInDialog());
  w.Key("cutscene"); w.Bool(world.currentCs()!=nullptr);
  w.Key("day");      w.Int64(now.day());
  w.Key("hour");     w.Int64(now.hour());
  w.Key("minute");   w.Int64(now.minute());
  w.EndObject();
  return std::string(buf.GetString(),buf.GetSize());
  }

std::string StoryWorld::people(World& world) {
  rapidjson::StringBuffer                    buf;
  rapidjson::Writer<rapidjson::StringBuffer> w(buf);
  auto str = [&](std::string_view v) { w.String(v.data(),rapidjson::SizeType(v.size())); };
  w.StartArray();
  for(uint32_t i=0; i<world.npcCount(); ++i) {
    Npc* n = world.npcById(i);
    if(n==nullptr || n->isPlayer() || n->isDead() || n->isMonster())
      continue;
    auto sym  = symbolOf(world,*n);
    auto name = n->displayName();
    w.StartObject();
    w.Key("npc");   str(sym);
    w.Key("name");  str(name);
    w.Key("guild"); w.Uint(n->guild());
    std::string homeRoom;
    w.Key("routine");
    w.StartArray();
    n->forEachRoutine([&](const Npc::RoutineInfo& r) {
      w.StartObject();
      w.Key("start");    w.Int(int(r.start.hour()*60+r.start.minute()));
      w.Key("end");      w.Int(int(r.end.hour()*60+r.end.minute()));
      const auto state = AiNpc::stateName(world,r.state);
      w.Key("state");    str(state);
      w.Key("waypoint"); str(r.point);
      if(auto* wp = world.findPoint(r.point,false)) {
        auto p = wp->position();
        if(state=="ZS_GOTOBED" || state=="ZS_SLEEP") {
          // The roster includes distant beds. The BSP room remains available
          // when the floor is outside the physics window or hidden by a bed.
          homeRoom = world.roomAt(p);
          if(world.physic()->terrainReady(p,p)) {
            const auto ground = world.physic()->landRay(p+Tempest::Vec3(0,50,0),500);
            if(ground.hasCol && ground.sector!=nullptr && ground.sector[0]!='\0')
              homeRoom = ground.sector;
            }
          }
        const auto global = p+world.regionOrigin();
        w.Key("pos");
        w.StartArray(); w.Int(int(global.x)); w.Int(int(global.y)); w.Int(int(global.z)); w.EndArray();
        }
      w.EndObject();
      });
    w.EndArray();
    w.Key("home_room"); str(homeRoom);
    w.EndObject();
    }
  w.EndArray();
  return std::string(buf.GetString(),buf.GetSize());
  }

void StoryWorld::onDeaths(World& world, std::span<const DeathScan::Death> list) {
  if(list.empty())
    return;
  // deaths: of people (a quest giver, a witness) and of the director's creatures
  std::unordered_set<modkit::EntityId> tagged;
  for(const auto& [tag,ids] : tags)
    for(const auto eid : ids)
      tagged.insert(eid);
  for(const auto& death : list) {
    Npc* n  = death.npc;
    Npc* by = death.killer;
    if(n==nullptr)
      continue;
    auto* sh = world.rules().storyHost();
    if(by!=nullptr && (by->isPlayer() || (sh!=nullptr && sh->isPartyMember(*by)))) {
      // whoever the hero killed, person or creature (v17): an npc's contract may count it. One of his
      // companions killed counts too (v30), as the scripts give him the experience for it (ZS_Dead)
      JsonWriter k("hero_kill");
      k.str("npc",symbolOf(world,*n)).str("name",n->displayName())
       .integer("guild",int64_t(n->guild())).boolean("monster",n->isMonster());
      send(k.finish());
      }
    const auto eid = n->entityId();
    if(n->isMonster() && !tagged.count(eid))
      continue;
    std::string tag;
    for(const auto& [t,ids] : tags)
      if(std::find(ids.begin(),ids.end(),eid)!=ids.end())
        tag = t;
    JsonWriter j("npc_died");
    j.str("npc",symbolOf(world,*n)).str("name",n->displayName());
    if(!tag.empty())
      j.str("tag",tag);
    j.str("killer",by==nullptr ? std::string() : by->isPlayer() ? std::string("PLAYER") : symbolOf(world,*by));
    send(j.finish());
    }
  }

void StoryWorld::tick(World& world, bool scanDeaths) {
  const uint64_t now = world.tickCount();
  if(scanDeaths && (now>=nextScan || nextScan>now+ScanMs)) {
    nextScan = now+ScanMs;
    const auto found = deaths.look(world);
    onDeaths(world,found);
    }
  if(!tags.empty() && (now>=nextReport || nextReport>now+ReportMs)) {
    // Stagger story_world reports +250 ms after initial tick so they don't align with roster/views.
    const bool first = nextReport==0;
    nextReport = now+ReportMs+(first ? 250u : 0u);
    report(world);
    }
  }

void StoryWorld::report(World& world) {
  JsonWriter j("story_world");
  j.array("tags");
  for(auto& [tag,list] : tags) {
    int alive = 0;
    for(const auto eid : list) {
      Npc* n = world.findNpcByEntityId(eid);
      alive += (n!=nullptr && !n->isDead());
      }
    j.object().str("tag",tag).integer("alive",alive).integer("dead",int64_t(list.size())-alive);
    std::set<std::string> all;
    for(auto& [owner,wlist] : watchers)
      all.insert(wlist.begin(),wlist.end());
    j.array("near");
    for(auto& w : all) {
      Npc* who = bySymbol(world,w);
      if(who==nullptr)
        continue;
      // the nearest living one, and the nearest it sees (v12)
      float best = std::numeric_limits<float>::max(), seen = best;
      for(const auto eid : list) {
        Npc* n = world.findNpcByEntityId(eid);
        if(n!=nullptr && !n->isDead()) {
          const float d = distance(*who,*n);
          best = std::min(best,d);
          if(d<seen && npcSees(*who,*n))
            seen = d;
          }
        }
      if(best<std::numeric_limits<float>::max()) {
        j.object().str("npc",w).integer("distance",int64_t(best));
        if(seen<std::numeric_limits<float>::max())
          j.integer("seen",int64_t(seen));
        j.end();
        }
      }
    j.endArray();
    j.end();
    }
  j.endArray();
  send(j.finish());
  }
