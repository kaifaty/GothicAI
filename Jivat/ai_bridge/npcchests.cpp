#include "npcchests.h"
#include "game/storyscripthost.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include "game/inventory.h"
#include "npcfind.h"
#include "utils/ascii.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/waypoint.h"
#include "world/world.h"


namespace {

constexpr float HomeRange = 1500;  // cm: a chest nobody owns this close to a point of its routine is the npc's

using AiNpc::upper;

std::string npcSymbol(World& world, const Npc& npc) {
  return AiNpc::npcSymbol(world,npc);
  }

float dist(const Tempest::Vec3& a, const Tempest::Vec3& b) {
  auto d = a-b;
  return std::sqrt(d.x*d.x+d.y*d.y+d.z*d.z);
  }

bool hasKey(World& world, Npc& npc, Interactive& chest) {
  if(chest.keyName().empty())
    return false;
  const auto key = AiNpc::findItemInstance(world,chest.keyName());
  return key && npc.inventory().itemCount(*key)>0;
  }

// what the world's data put in the chest at the start: "ItMi_Gold:29, ItRw_Arrow:15"
void writeStart(World& world, Interactive& chest, rapidjson::Writer<rapidjson::StringBuffer>& w) {
  w.StartArray();
  std::string_view rest = chest.startItems();
  while(!rest.empty()) {
    const size_t     comma = rest.find(',');
    std::string_view part  = rest.substr(0,comma);
    rest = comma==std::string_view::npos ? std::string_view() : rest.substr(comma+1);
    while(!part.empty() && std::isspace(static_cast<unsigned char>(part.front())))
      part.remove_prefix(1);
    while(!part.empty() && std::isspace(static_cast<unsigned char>(part.back())))
      part.remove_suffix(1);
    if(part.empty())
      continue;
    const size_t colon = part.rfind(':');
    bool hasCountSuffix = false;
    if(colon != std::string_view::npos && colon + 1 < part.size()) {
      const std::string_view suffix = part.substr(colon + 1);
      hasCountSuffix = std::all_of(suffix.begin(), suffix.end(), [](char c) {
        return c >= '0' && c <= '9';
        });
      }
    std::string_view itemToken = hasCountSuffix ? part.substr(0, colon) : part;
    while(!itemToken.empty() && std::isspace(static_cast<unsigned char>(itemToken.front())))
      itemToken.remove_prefix(1);
    while(!itemToken.empty() && std::isspace(static_cast<unsigned char>(itemToken.back())))
      itemToken.remove_suffix(1);
    if(itemToken.empty())
      continue;
    const long count = hasCountSuffix
                         ? std::strtol(std::string(part.substr(colon + 1)).c_str(), nullptr, 10)
                         : 1;
    if(count<=0)
      continue;
    auto id = AiNpc::findItemInstance(world,itemToken);
    if(!id)
      id = AiNpc::findItemInstance(world,upper(itemToken));
    if(!id)
      continue;
    const auto sym  = AiNpc::itemSymbol(world,*id);
    const auto inst = sym.empty() ? upper(itemToken) : sym;
    const auto name = AiNpc::itemDisplayName(world,*id);
    w.StartObject();
    w.Key("item");  w.String(inst.data(),rapidjson::SizeType(inst.size()));
    w.Key("name");  w.String(name.data(),rapidjson::SizeType(name.size()));
    w.Key("count"); w.Int64(count);
    w.EndObject();
    }
  w.EndArray();
  }

void writeItems(World& world, Interactive& chest, rapidjson::Writer<rapidjson::StringBuffer>& w) {
  w.StartArray();
  for(auto it = std::as_const(chest).inventory().iterator(Inventory::T_Ransack); it.isValid(); ++it) {
    const auto sym  = AiNpc::itemSymbol(world,it->clsId());
    const auto name = it->displayName();
    w.StartObject();
    w.Key("item");  w.String(sym.data(),rapidjson::SizeType(sym.size()));
    w.Key("name");  w.String(name.data(),rapidjson::SizeType(name.size()));
    w.Key("count"); w.Uint64(uint64_t(it.count()));
    w.EndObject();
    }
  w.EndArray();
  }

}

std::string NpcChests::id(Interactive& chest) {
  return upper(chest.chestAddress());
  }

Interactive* NpcChests::find(World& world, std::string_view id) {
  return world.findContainerByAddress(id);
  }

std::string NpcChests::whose(World& world, Npc& npc, Interactive& chest) {
  if(!chest.isContainer())
    return {};
  const auto me    = npcSymbol(world,npc);
  const auto owner = upper(chest.ownerName());
  if(!owner.empty() && owner==me)
    return "owner";
  if(hasKey(world,npc,chest))
    return "key";
  if(!owner.empty())
    return {};  // another's
  bool home = false;
  npc.forEachRoutine([&](const Npc::RoutineInfo& r) {
    if(home || r.point.empty())
      return;
    if(auto wp = world.findPoint(r.point))
      home = dist(wp->position(),chest.position())<=HomeRange;
    });
  return home ? "home" : std::string();
  }

std::string NpcChests::items(World& world, Interactive& chest) {
  rapidjson::StringBuffer                    buf;
  rapidjson::Writer<rapidjson::StringBuffer> w(buf);
  writeItems(world,chest,w);
  return std::string(buf.GetString(),buf.GetSize());
  }

std::string NpcChests::of(World& world, Npc& npc) {
  struct Mine { Interactive* chest; std::string_view why; float d; uint32_t order; bool hasKeyFlag; };
  std::vector<Mine> mine;
  const auto npcPos = npc.position();
  const auto me     = npcSymbol(world,npc);

  const auto& owned = world.containersByOwner(me);
  const auto& keyed = world.keyedContainers();

  std::unordered_set<const Interactive*> seen;
  seen.reserve(owned.size() + 8u);
  mine.reserve(owned.size());

  // Memoize per-call key inventory lookups in O(1) so each distinct key name resolves once.
  std::unordered_map<std::string_view, bool> keyCache;
  auto npcHasKey = [&](Interactive& c) -> bool {
    const std::string_view kn = c.keyName();
    if(kn.empty())
      return false;
    auto [it, inserted] = keyCache.emplace(kn, false);
    if(inserted)
      it->second = hasKey(world, npc, c);
    return it->second;
    };

  // 1) Owner-matched containers (exact `upper(owner) == me` via indexed uppercase bucket).
  //    `ContainerIndex::rebuild` inserts each container once, so we record directly into `seen` in O(1).
  for(Interactive* m : owned) {
    if(m == nullptr)
      continue;
    seen.insert(m);
    mine.push_back({m, "owner", dist(npcPos, m->position()), world.containerOrder(m), npcHasKey(*m)});
    }

  // 2) Keyed containers (checked before other-owner exclusion, matching `whose()`).
  for(Interactive* m : keyed) {
    if(m == nullptr || seen.find(m) != seen.end())
      continue;
    if(npcHasKey(*m)) {
      seen.insert(m);
      mine.push_back({m, "key", dist(npcPos, m->position()), world.containerOrder(m), true});
      }
    }

  // 3) Unowned containers within HomeRange of any point in the NPC's daily routine (resolved once).
  std::vector<const WayPoint*> routineWps;
  npc.forEachRoutine([&](const Npc::RoutineInfo& r) {
    if(r.point.empty())
      return;
    if(const WayPoint* wp = world.findPoint(r.point)) {
      if(std::find(routineWps.begin(), routineWps.end(), wp) == routineWps.end())
        routineWps.push_back(wp);
      }
    });
  for(const WayPoint* wp : routineWps) {
    world.forEachUnownedContainerInRadius(wp->position(), HomeRange, [&](Interactive& c) {
      if(!seen.insert(&c).second)
        return;
      mine.push_back({&c, "home", dist(npcPos, c.position()), world.containerOrder(&c), false});
      });
    }

  // Restore exact `mobsiById` input order before sorting by distance so equal-distance ties match identically.
  std::sort(mine.begin(), mine.end(), [](const Mine& a, const Mine& b) { return a.order < b.order; });
  std::sort(mine.begin(), mine.end(), [](const Mine& a, const Mine& b) { return a.d < b.d; });

  rapidjson::StringBuffer                    buf;
  rapidjson::Writer<rapidjson::StringBuffer> w(buf);
  auto str = [&](const char* key, std::string_view v) {
    w.Key(key);
    w.String(v.data(),rapidjson::SizeType(v.size()));
    };
  w.StartArray();
  for(auto& m:mine) {
    Interactive& c = *m.chest;
    const auto   p = c.position();
    w.StartObject();
    str("id",NpcChests::id(c));
    str("why",m.why);
    const auto global = p+world.regionOrigin();
    w.Key("pos"); w.StartArray(); w.Double(global.x); w.Double(global.y); w.Double(global.z); w.EndArray();
    w.Key("distance"); w.Int(int(m.d));
    if(auto wp = world.findWayPoint(p))
      str("waypoint",wp->name);
    w.Key("locked"); w.Bool(c.isLocked());
    if(!c.keyName().empty())
      str("key",upper(c.keyName()));
    w.Key("has_key"); w.Bool(m.hasKeyFlag);
    w.Key("items");
    writeItems(world,c,w);
    w.Key("start");
    writeStart(world,c,w);
    w.EndObject();
    }
  w.EndArray();
  return std::string(buf.GetString(),buf.GetSize());
  }
