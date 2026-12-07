#include "contentregistry.h"
#include "world/statuseffects.h"

#include <rapidjson/document.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>

namespace modkit {

namespace {

std::string strOf(const rapidjson::Value& obj, const char* key, std::string_view fallback = {}) {
  if(auto it = obj.FindMember(key); it != obj.MemberEnd() && it->value.IsString())
    return std::string(it->value.GetString(), it->value.GetStringLength());
  return std::string(fallback);
  }

std::string lowerAscii(std::string_view s) {
  std::string out(s.size(), '\0');
  for(size_t i = 0; i < s.size(); ++i)
    out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(s[i])));
  return out;
  }

uint32_t parseStatusTag(std::string_view raw) {
  const std::string tag = lowerAscii(raw);
  if(tag == "buff")     return StatusTag::Buff;
  if(tag == "debuff")   return StatusTag::Debuff;
  if(tag == "fire")     return StatusTag::Fire;
  if(tag == "frost")    return StatusTag::Frost;
  if(tag == "poison")   return StatusTag::Poison;
  if(tag == "bleed")    return StatusTag::Bleed;
  if(tag == "wet")      return StatusTag::Wet;
  if(tag == "electric") return StatusTag::Electric;
  if(tag == "stun")     return StatusTag::Stun;
  if(tag == "slow")     return StatusTag::Slow;
  if(tag == "haste")    return StatusTag::Haste;
  if(tag == "shield")   return StatusTag::Shield;
  if(tag == "dot")      return StatusTag::DoT;
  if(tag == "hot")      return StatusTag::HoT;
  if(tag == "magic")    return StatusTag::Magic;
  if(tag == "alchemy")  return StatusTag::Alchemy;
  return StatusTag::None;
  }

uint32_t readJsonTagMask(const rapidjson::Value& obj, const char* key) {
  auto it = obj.FindMember(key);
  if(it == obj.MemberEnd())
    return 0u;
  if(it->value.IsString())
    return parseStatusTag(std::string_view(it->value.GetString(), it->value.GetStringLength()));
  if(it->value.IsUint())
    return it->value.GetUint();
  if(it->value.IsArray()) {
    uint32_t mask = 0u;
    for(const auto& entry : it->value.GetArray()) {
      if(entry.IsString())
        mask |= parseStatusTag(std::string_view(entry.GetString(), entry.GetStringLength()));
      }
    return mask;
    }
  return 0u;
  }

uint8_t parseStackPolicyName(std::string_view raw) {
  const std::string p = lowerAscii(raw);
  if(p == "stack")             return static_cast<uint8_t>(StatusStackPolicy::Stack);
  if(p == "replace_strongest") return static_cast<uint8_t>(StatusStackPolicy::ReplaceStrongest);
  if(p == "independent")       return static_cast<uint8_t>(StatusStackPolicy::Independent);
  return static_cast<uint8_t>(StatusStackPolicy::Refresh);
  }

bool readVec3(const rapidjson::Value& val, Vec3f& out) {
  if(val.IsArray() && val.Size() == 3 &&
     val[0].IsNumber() && val[1].IsNumber() && val[2].IsNumber()) {
    out = Vec3f{float(val[0].GetDouble()), float(val[1].GetDouble()), float(val[2].GetDouble())};
    return true;
    }
  if(val.IsObject() &&
     val.HasMember("x") && val["x"].IsNumber() &&
     val.HasMember("y") && val["y"].IsNumber() &&
     val.HasMember("z") && val["z"].IsNumber()) {
    out = Vec3f{float(val["x"].GetDouble()), float(val["y"].GetDouble()), float(val["z"].GetDouble())};
    return true;
    }
  return false;
  }

std::string lowerStem(std::string_view p) {
  std::string s = std::filesystem::path(std::string(p)).stem().string();
  for(auto& c : s)
    c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
  }

template<class Map>
typename Map::const_iterator findWithAlias(const Map& map, std::string_view id) {
  if(auto it = map.find(id); it != map.end())
    return it;
  if(const auto alias = ContentRegistry::canonicalAliasId(id); !alias.empty())
    return map.find(alias);
  return map.end();
  }

} // namespace

bool ContentRegistry::registerWorld(WorldDef def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!isValidCanonicalId(def.id)) {
    error = "Invalid world id: '" + def.id + "'";
    return false;
    }
  if(!def.ownerMod.empty() && namespaceOf(def.id) != def.ownerMod) {
    error = "World '" + def.id + "' must belong to mod namespace '" + def.ownerMod + ":'";
    return false;
    }
  if(worldsById.find(def.id) != worldsById.end()) {
    error = "Duplicate world id: '" + def.id + "'";
    return false;
    }
  if(const auto alias = canonicalAliasId(def.id); !alias.empty() && worldsById.find(alias) != worldsById.end()) {
    error = "Duplicate world alias id: '" + def.id + "'";
    return false;
    }
  worldsById.emplace(def.id, std::move(def));
  return true;
  }

bool ContentRegistry::registerStockNpc(std::string canonicalId, uint32_t fixedId, NpcArchetypeDef def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!isValidCanonicalId(canonicalId)) {
    error = "Invalid stock npc id: '" + canonicalId + "'";
    return false;
    }
  if(!def.ownerMod.empty() && namespaceOf(canonicalId) != def.ownerMod) {
    error = "NPC '" + canonicalId + "' must belong to mod namespace '" + def.ownerMod + ":'";
    return false;
    }
  if(npcsById.find(canonicalId) != npcsById.end()) {
    error = "Duplicate npc id: '" + canonicalId + "'";
    return false;
    }
  if(const auto alias = canonicalAliasId(canonicalId); !alias.empty() && npcsById.find(alias) != npcsById.end()) {
    error = "Duplicate npc alias id: '" + canonicalId + "'";
    return false;
    }
  if(npcIdByRuntime.find(fixedId) != npcIdByRuntime.end()) {
    error = "Duplicate stock npc runtime id: " + std::to_string(fixedId);
    return false;
    }
  def.id        = std::move(canonicalId);
  def.runtimeId = fixedId;
  if(def.ownerMod.empty())
    def.ownerMod = std::string(namespaceOf(def.id));
  const std::string key = def.id;
  npcsById.emplace(key, std::move(def));
  npcIdByRuntime.emplace(fixedId, key);
  return true;
  }

bool ContentRegistry::registerNpc(NpcArchetypeDef def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!isValidCanonicalId(def.id)) {
    error = "Invalid npc id: '" + def.id + "'";
    return false;
    }
  if(!def.ownerMod.empty() && namespaceOf(def.id) != def.ownerMod) {
    error = "NPC '" + def.id + "' must belong to mod namespace '" + def.ownerMod + ":'";
    return false;
    }
  if(npcsById.find(def.id) != npcsById.end()) {
    error = "Duplicate npc id: '" + def.id + "'";
    return false;
    }
  if(const auto alias = canonicalAliasId(def.id); !alias.empty() && npcsById.find(alias) != npcsById.end()) {
    error = "Duplicate npc alias id: '" + def.id + "'";
    return false;
    }
  if(def.ownerMod.empty())
    def.ownerMod = std::string(namespaceOf(def.id));
  while(npcIdByRuntime.find(nextModNpcId) != npcIdByRuntime.end())
    ++nextModNpcId;
  const uint32_t rtId = nextModNpcId++;
  def.runtimeId = rtId;
  const std::string key = def.id;
  npcsById.emplace(key, std::move(def));
  npcIdByRuntime.emplace(rtId, key);
  return true;
  }

bool ContentRegistry::registerMob(MobDef def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!isValidCanonicalId(def.id)) {
    error = "Invalid mob id: '" + def.id + "'";
    return false;
    }
  if(!def.ownerMod.empty() && namespaceOf(def.id) != def.ownerMod) {
    error = "Mob '" + def.id + "' must belong to mod namespace '" + def.ownerMod + ":'";
    return false;
    }
  if(mobsById.find(def.id) != mobsById.end()) {
    error = "Duplicate mob id: '" + def.id + "'";
    return false;
    }
  if(const auto alias = canonicalAliasId(def.id); !alias.empty() && mobsById.find(alias) != mobsById.end()) {
    error = "Duplicate mob alias id: '" + def.id + "'";
    return false;
    }
  mobsById.emplace(def.id, std::move(def));
  return true;
  }

bool ContentRegistry::registerStockSpell(std::string canonicalId, int32_t fixedId, SpellDef def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!isValidCanonicalId(canonicalId)) {
    error = "Invalid stock spell id: '" + canonicalId + "'";
    return false;
    }
  if(!def.ownerMod.empty() && namespaceOf(canonicalId) != def.ownerMod) {
    error = "Spell '" + canonicalId + "' must belong to mod namespace '" + def.ownerMod + ":'";
    return false;
    }
  if(spellsById.find(canonicalId) != spellsById.end()) {
    error = "Duplicate spell id: '" + canonicalId + "'";
    return false;
    }
  if(const auto alias = canonicalAliasId(canonicalId); !alias.empty() && spellsById.find(alias) != spellsById.end()) {
    error = "Duplicate spell alias id: '" + canonicalId + "'";
    return false;
    }
  if(spellIdByRuntime.find(fixedId) != spellIdByRuntime.end()) {
    error = "Duplicate stock spell runtime id: " + std::to_string(fixedId);
    return false;
    }
  def.id        = std::move(canonicalId);
  def.runtimeId = fixedId;
  if(def.ownerMod.empty())
    def.ownerMod = std::string(namespaceOf(def.id));
  const std::string key = def.id;
  spellsById.emplace(key, std::move(def));
  spellIdByRuntime.emplace(fixedId, key);
  return true;
  }

bool ContentRegistry::registerSpell(SpellDef def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!isValidCanonicalId(def.id)) {
    error = "Invalid spell id: '" + def.id + "'";
    return false;
    }
  if(!def.ownerMod.empty() && namespaceOf(def.id) != def.ownerMod) {
    error = "Spell '" + def.id + "' must belong to mod namespace '" + def.ownerMod + ":'";
    return false;
    }
  if(spellsById.find(def.id) != spellsById.end()) {
    error = "Duplicate spell id: '" + def.id + "'";
    return false;
    }
  if(const auto alias = canonicalAliasId(def.id); !alias.empty() && spellsById.find(alias) != spellsById.end()) {
    error = "Duplicate spell alias id: '" + def.id + "'";
    return false;
    }
  if(def.ownerMod.empty())
    def.ownerMod = std::string(namespaceOf(def.id));
  while(spellIdByRuntime.find(nextModSpellId) != spellIdByRuntime.end())
    ++nextModSpellId;
  const int32_t rtId = nextModSpellId++;
  def.runtimeId = rtId;
  const std::string key = def.id;
  spellsById.emplace(key, std::move(def));
  spellIdByRuntime.emplace(rtId, key);
  return true;
  }

bool ContentRegistry::registerStatusEffect(StatusEffectDef def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!isValidCanonicalId(def.spec.id)) {
    error = "Invalid status effect id: '" + def.spec.id + "'";
    return false;
    }
  if(!def.ownerMod.empty() && namespaceOf(def.spec.id) != def.ownerMod) {
    error = "Status effect '" + def.spec.id + "' must belong to mod namespace '" + def.ownerMod + ":'";
    return false;
    }
  if(statusesById.find(def.spec.id) != statusesById.end()) {
    error = "Duplicate status effect id: '" + def.spec.id + "'";
    return false;
    }
  if(const auto alias = canonicalAliasId(def.spec.id); !alias.empty() && statusesById.find(alias) != statusesById.end()) {
    error = "Duplicate status effect alias id: '" + def.spec.id + "'";
    return false;
    }
  const std::string key = def.spec.id;
  statusesById.emplace(key, std::move(def));
  return true;
  }

bool ContentRegistry::mergeRules(const RulesDef& def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!def.id.empty() && !isValidCanonicalId(def.id)) {
    error = "Invalid rules id: '" + def.id + "'";
    return false;
    }
  if(!def.id.empty() && !def.ownerMod.empty() && namespaceOf(def.id) != def.ownerMod) {
    error = "Rules '" + def.id + "' must belong to mod namespace '" + def.ownerMod + ":'";
    return false;
    }
  const std::string preservedId = activeRulesDef.id;
  activeRulesDef = def;
  if(activeRulesDef.id.empty()) {
    if(!preservedId.empty())
      activeRulesDef.id = preservedId;
    else if(!activeRulesDef.ownerMod.empty())
      activeRulesDef.id = activeRulesDef.ownerMod + ":rules";
    else
      activeRulesDef.id = "base_gothic:rules";
    }
  hasRulesDef    = true;
  return true;
  }

const WorldDef* ContentRegistry::findWorld(std::string_view canonicalId) const {
  auto it = findWithAlias(worldsById, canonicalId);
  return it != worldsById.end() ? &it->second : nullptr;
  }

const WorldDef* ContentRegistry::findWorldByFile(std::string_view worldFile) const {
  if(worldFile.empty())
    return nullptr;
  if(const auto* direct = findWorld(worldFile))
    return direct;
  const std::string target = lowerStem(worldFile);
  for(const auto& [id, w] : worldsById) {
    if(w.disabled)
      continue;
    if(!w.worldFile.empty() && lowerStem(w.worldFile) == target)
      return &w;
    if(!w.contentDir.empty() && lowerStem(w.contentDir) == target)
      return &w;
    }
  return nullptr;
  }

const NpcArchetypeDef* ContentRegistry::findNpc(std::string_view canonicalId) const {
  auto it = findWithAlias(npcsById, canonicalId);
  return it != npcsById.end() ? &it->second : nullptr;
  }

const NpcArchetypeDef* ContentRegistry::findNpcByRuntimeId(uint32_t runtimeId) const {
  auto it = npcIdByRuntime.find(runtimeId);
  if(it == npcIdByRuntime.end())
    return nullptr;
  return findNpc(it->second);
  }

std::optional<uint32_t> ContentRegistry::runtimeIdOfNpc(std::string_view canonicalId) const {
  const auto* npc = findNpc(canonicalId);
  if(npc == nullptr)
    return std::nullopt;
  return npc->runtimeId;
  }

const MobDef* ContentRegistry::findMob(std::string_view canonicalId) const {
  auto it = findWithAlias(mobsById, canonicalId);
  return it != mobsById.end() ? &it->second : nullptr;
  }

const SpellDef* ContentRegistry::findSpell(std::string_view canonicalId) const {
  auto it = findWithAlias(spellsById, canonicalId);
  return it != spellsById.end() ? &it->second : nullptr;
  }

const SpellDef* ContentRegistry::findSpellByRuntimeId(int32_t runtimeId) const {
  auto it = spellIdByRuntime.find(runtimeId);
  if(it == spellIdByRuntime.end())
    return nullptr;
  return findSpell(it->second);
  }

const StatusEffectDef* ContentRegistry::findStatusEffect(std::string_view canonicalId) const {
  auto it = findWithAlias(statusesById, canonicalId);
  return it != statusesById.end() ? &it->second : nullptr;
  }

bool ContentRegistry::loadV2DataJson(const std::string& modId, std::string_view jsonText, std::string& error) {
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseValidateEncodingFlag>(jsonText.data(), jsonText.size());
  if(doc.HasParseError() || !doc.IsObject()) {
    error = "Invalid v2 data JSON for mod '" + modId + "'";
    return false;
    }

  // --- worlds ---
  if(auto wIt = doc.FindMember("worlds"); wIt != doc.MemberEnd()) {
    if(!wIt->value.IsArray()) {
      error = "Field 'worlds' must be an array";
      return false;
      }
    for(const auto& wVal : wIt->value.GetArray()) {
      if(!wVal.IsObject()) {
        error = "World entry must be an object";
        return false;
        }
      WorldDef def;
      def.ownerMod      = modId;
      def.id            = strOf(wVal, "id");
      def.worldFile     = strOf(wVal, "world_file");
      def.contentDir    = strOf(wVal, "content_dir");
      def.navmesh       = strOf(wVal, "navmesh");
      def.startWaypoint = strOf(wVal, "start_waypoint", "START");
      def.skyPreset     = strOf(wVal, "sky_preset", "day");
      def.weather       = strOf(wVal, "weather", "clear");
      if(auto it = wVal.FindMember("start_point"); it != wVal.MemberEnd()) {
        Vec3f sp{};
        if(readVec3(it->value, sp))
          def.startPoint = sp;
        }
      if(auto it = wVal.FindMember("waypoints"); it != wVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& wpVal : it->value.GetArray()) {
          if(!wpVal.IsObject()) continue;
          WorldWaypointDef wp;
          wp.name = strOf(wpVal, "name");
          if(auto p = wpVal.FindMember("pos"); p != wpVal.MemberEnd())
            readVec3(p->value, wp.pos);
          if(auto d = wpVal.FindMember("dir"); d != wpVal.MemberEnd())
            readVec3(d->value, wp.dir);
          if(auto fp = wpVal.FindMember("free_point"); fp != wpVal.MemberEnd() && fp->value.IsBool())
            wp.freePoint = fp->value.GetBool();
          if(!wp.name.empty())
            def.waypoints.push_back(std::move(wp));
          }
        }
      if(auto it = wVal.FindMember("zones"); it != wVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& zVal : it->value.GetArray()) {
          if(!zVal.IsObject()) continue;
          WorldZoneDef z;
          z.id           = strOf(zVal, "id");
          z.name         = strOf(zVal, "name", z.id);
          z.shape        = strOf(zVal, "shape", "box");
          z.onEnterEvent = strOf(zVal, "on_enter_event");
          z.onExitEvent  = strOf(zVal, "on_exit_event");
          z.applyStatus  = strOf(zVal, "apply_status");
          if(auto rm = zVal.FindMember("remove_status_on_exit"); rm != zVal.MemberEnd() && rm->value.IsBool())
            z.removeStatusOnExit = rm->value.GetBool();
          if(auto c = zVal.FindMember("center"); c != zVal.MemberEnd())
            readVec3(c->value, z.center);
          if(auto h = zVal.FindMember("half_extents"); h != zVal.MemberEnd())
            readVec3(h->value, z.halfExtents);
          if(auto r = zVal.FindMember("radius"); r != zVal.MemberEnd() && r->value.IsNumber())
            z.radius = float(r->value.GetDouble());
          if(!z.id.empty())
            def.zones.push_back(std::move(z));
          }
        }
      if(auto it = wVal.FindMember("spawns"); it != wVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& sVal : it->value.GetArray()) {
          if(!sVal.IsObject()) continue;
          WorldSpawnDef sp;
          sp.npcId    = strOf(sVal, "npc_id");
          sp.waypoint = strOf(sVal, "waypoint");
          if(auto p = sVal.FindMember("pos"); p != sVal.MemberEnd()) {
            Vec3f v{};
            if(readVec3(p->value, v))
              sp.pos = v;
            }
          if(auto y = sVal.FindMember("yaw"); y != sVal.MemberEnd() && y->value.IsNumber())
            sp.yaw = float(y->value.GetDouble());
          if(auto c = sVal.FindMember("count"); c != sVal.MemberEnd() && c->value.IsUint())
            sp.count = std::max(1u, c->value.GetUint());
          if(!sp.npcId.empty())
            def.spawns.push_back(std::move(sp));
          }
        }
      if(auto it = wVal.FindMember("mobs"); it != wVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& mVal : it->value.GetArray()) {
          if(!mVal.IsObject()) continue;
          WorldMobPlacementDef mp;
          mp.mobId = strOf(mVal, "mob_id");
          if(auto p = mVal.FindMember("pos"); p != mVal.MemberEnd())
            readVec3(p->value, mp.pos);
          if(auto y = mVal.FindMember("yaw"); y != mVal.MemberEnd() && y->value.IsNumber())
            mp.yaw = float(y->value.GetDouble());
          if(!mp.mobId.empty())
            def.mobs.push_back(std::move(mp));
          }
        }
      if(auto it = wVal.FindMember("disabled"); it != wVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(!registerWorld(std::move(def), error))
        return false;
      }
    }

  // --- npcs ---
  if(auto nIt = doc.FindMember("npcs"); nIt != doc.MemberEnd()) {
    if(!nIt->value.IsArray()) {
      error = "Field 'npcs' must be an array";
      return false;
      }
    for(const auto& nVal : nIt->value.GetArray()) {
      if(!nVal.IsObject()) {
        error = "NPC entry must be an object";
        return false;
        }
      NpcArchetypeDef def;
      def.ownerMod  = modId;
      def.id        = strOf(nVal, "id");
      def.name      = strOf(nVal, "name", def.id);
      def.model     = strOf(nVal, "model", strOf(nVal, "glb"));
      def.skeleton  = strOf(nVal, "skeleton");
      def.faction   = strOf(nVal, "faction");
      def.aiPersona = strOf(nVal, "ai_persona");
      if(auto it = nVal.FindMember("is_monster"); it != nVal.MemberEnd() && it->value.IsBool())
        def.isMonster = it->value.GetBool();
      if(auto it = nVal.FindMember("is_boss"); it != nVal.MemberEnd() && it->value.IsBool())
        def.isBoss = it->value.GetBool();
      if(auto it = nVal.FindMember("guild"); it != nVal.MemberEnd()) {
        if(it->value.IsUint()) {
          def.guild = it->value.GetUint();
          if(def.guild >= 8) def.isMonster = true;
          } else if(it->value.IsString()) {
          const std::string_view g(it->value.GetString(), it->value.GetStringLength());
          if(g == "monster" || g == "beast") {
            def.guild     = 8;
            def.isMonster = true;
            } else {
            def.guild = 1;
            }
          }
        } else if(def.isMonster) {
        def.guild = 8;
        }
      if(auto it = nVal.FindMember("level"); it != nVal.MemberEnd() && it->value.IsInt())
        def.level = std::max(1, it->value.GetInt());
      if(auto it = nVal.FindMember("fight_tactic"); it != nVal.MemberEnd() && it->value.IsInt())
        def.fightTactic = it->value.GetInt();
      if(auto it = nVal.FindMember("attrs"); it != nVal.MemberEnd() && it->value.IsObject()) {
        for(auto m = it->value.MemberBegin(); m != it->value.MemberEnd(); ++m) {
          if(m->value.IsInt())
            def.attrs[std::string(m->name.GetString(), m->name.GetStringLength())] = m->value.GetInt();
          }
        if(def.attrs.count("hp") && !def.attrs.count("hp_max"))
          def.attrs["hp_max"] = def.attrs["hp"];
        if(def.attrs.count("mana") && !def.attrs.count("mana_max"))
          def.attrs["mana_max"] = def.attrs["mana"];
        }
      if(auto it = nVal.FindMember("protections"); it != nVal.MemberEnd() && it->value.IsObject()) {
        for(auto m = it->value.MemberBegin(); m != it->value.MemberEnd(); ++m) {
          if(m->value.IsInt())
            def.protections[std::string(m->name.GetString(), m->name.GetStringLength())] = m->value.GetInt();
          }
        }
      if(auto it = nVal.FindMember("equipment"); it != nVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& eq : it->value.GetArray()) {
          if(eq.IsString() && eq.GetStringLength() > 0)
            def.equipment.emplace_back(eq.GetString(), eq.GetStringLength());
          }
        }
      if(auto it = nVal.FindMember("inventory"); it != nVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& inv : it->value.GetArray()) {
          if(!inv.IsObject()) continue;
          NpcInventoryEntry e;
          e.itemId = strOf(inv, "item_id", strOf(inv, "item"));
          if(auto c = inv.FindMember("count"); c != inv.MemberEnd() && c->value.IsUint())
            e.count = std::max(1u, c->value.GetUint());
          if(!e.itemId.empty())
            def.inventory.push_back(std::move(e));
          }
        }
      if(auto it = nVal.FindMember("routine"); it != nVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& step : it->value.GetArray()) {
          if(!step.IsObject()) continue;
          NpcRoutineStep rs;
          if(auto h = step.FindMember("hour"); h != step.MemberEnd() && h->value.IsInt())
            rs.hour = h->value.GetInt();
          if(auto mn = step.FindMember("minute"); mn != step.MemberEnd() && mn->value.IsInt())
            rs.minute = mn->value.GetInt();
          rs.waypoint = strOf(step, "waypoint");
          rs.activity = strOf(step, "activity", "stand");
          def.routine.push_back(std::move(rs));
          }
        }
      if(auto it = nVal.FindMember("loot_table"); it != nVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& lt : it->value.GetArray()) {
          if(!lt.IsObject()) continue;
          NpcLootEntry le;
          le.itemId = strOf(lt, "item_id", strOf(lt, "item"));
          if(auto c = lt.FindMember("count"); c != lt.MemberEnd() && c->value.IsUint())
            le.count = std::max(1u, c->value.GetUint());
          if(auto ch = lt.FindMember("chance"); ch != lt.MemberEnd() && ch->value.IsNumber())
            le.chance = std::clamp(float(ch->value.GetDouble()), 0.f, 1.f);
          if(!le.itemId.empty())
            def.lootTable.push_back(std::move(le));
          }
        }
      if(auto it = nVal.FindMember("disabled"); it != nVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(auto rtIt = nVal.FindMember("runtime_id"); rtIt != nVal.MemberEnd()) {
        if(modId != "base_gothic") {
          error = "Only 'base_gothic' may specify explicit runtime_id for NPC '" + def.id + "'";
          return false;
          }
        if(!rtIt->value.IsUint()) {
          error = "NPC 'runtime_id' must be an unsigned integer for '" + def.id + "'";
          return false;
          }
        const uint32_t fixedId = rtIt->value.GetUint();
        const std::string npcId = def.id;
        if(!registerStockNpc(npcId, fixedId, std::move(def), error))
          return false;
        } else if(!registerNpc(std::move(def), error)) {
        return false;
        }
      }
    }

  // --- mobs ---
  if(auto mIt = doc.FindMember("mobs"); mIt != doc.MemberEnd()) {
    if(!mIt->value.IsArray()) {
      error = "Field 'mobs' must be an array";
      return false;
      }
    for(const auto& mVal : mIt->value.GetArray()) {
      if(!mVal.IsObject()) {
        error = "Mob entry must be an object";
        return false;
        }
      MobDef def;
      def.ownerMod      = modId;
      def.id            = strOf(mVal, "id");
      def.name          = strOf(mVal, "name", def.id);
      def.scheme        = strOf(mVal, "scheme", "MOBINTER");
      def.visual        = strOf(mVal, "visual");
      def.keyItem       = strOf(mVal, "key_item");
      def.pickLockCombo = strOf(mVal, "pick_lock_combo");
      def.onUseEvent    = strOf(mVal, "on_use_event");
      if(auto it = mVal.FindMember("locked"); it != mVal.MemberEnd() && it->value.IsBool())
        def.locked = it->value.GetBool();
      if(auto it = mVal.FindMember("loot"); it != mVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& lt : it->value.GetArray()) {
          if(!lt.IsObject()) continue;
          NpcInventoryEntry e;
          e.itemId = strOf(lt, "item_id", strOf(lt, "item"));
          if(auto c = lt.FindMember("count"); c != lt.MemberEnd() && c->value.IsUint())
            e.count = std::max(1u, c->value.GetUint());
          if(!e.itemId.empty())
            def.loot.push_back(std::move(e));
          }
        }
      if(auto it = mVal.FindMember("disabled"); it != mVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(!registerMob(std::move(def), error))
        return false;
      }
    }

  // --- spells ---
  if(auto sIt = doc.FindMember("spells"); sIt != doc.MemberEnd()) {
    if(!sIt->value.IsArray()) {
      error = "Field 'spells' must be an array";
      return false;
      }
    for(const auto& sVal : sIt->value.GetArray()) {
      if(!sVal.IsObject()) {
        error = "Spell entry must be an object";
        return false;
        }
      SpellDef def;
      def.ownerMod    = modId;
      def.id          = strOf(sVal, "id");
      def.name        = strOf(sVal, "name", def.id);
      def.description = strOf(sVal, "description");
      def.targetMode  = strOf(sVal, "target_mode", "target");
      def.damageType  = strOf(sVal, "damage_type", "magic");
      def.vfx         = strOf(sVal, "vfx");
      def.sfx         = strOf(sVal, "sfx");
      def.onCastHook  = strOf(sVal, "on_cast_hook");
      def.applyStatus = strOf(sVal, "apply_status");
      if(auto it = sVal.FindMember("cost_mana"); it != sVal.MemberEnd() && it->value.IsInt())
        def.costMana = std::max(0, it->value.GetInt());
      if(auto it = sVal.FindMember("cost_stamina"); it != sVal.MemberEnd() && it->value.IsInt())
        def.costStamina = std::max(0, it->value.GetInt());
      if(auto it = sVal.FindMember("cooldown_ms"); it != sVal.MemberEnd() && it->value.IsUint())
        def.cooldownMs = it->value.GetUint();
      if(auto it = sVal.FindMember("projectile_speed"); it != sVal.MemberEnd() && it->value.IsNumber())
        def.projectileSpeed = float(it->value.GetDouble());
      if(auto it = sVal.FindMember("range"); it != sVal.MemberEnd() && it->value.IsNumber())
        def.range = float(it->value.GetDouble());
      if(auto it = sVal.FindMember("damage"); it != sVal.MemberEnd() && it->value.IsInt())
        def.damage = it->value.GetInt();
      if(auto it = sVal.FindMember("disabled"); it != sVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(auto rtIt = sVal.FindMember("runtime_id"); rtIt != sVal.MemberEnd()) {
        if(modId != "base_gothic") {
          error = "Only 'base_gothic' may specify explicit runtime_id for spell '" + def.id + "'";
          return false;
          }
        if(!rtIt->value.IsInt()) {
          error = "Spell 'runtime_id' must be an integer for '" + def.id + "'";
          return false;
          }
        const int32_t fixedId = rtIt->value.GetInt();
        const std::string spellId = def.id;
        if(!registerStockSpell(spellId, fixedId, std::move(def), error))
          return false;
        } else if(!registerSpell(std::move(def), error)) {
        return false;
        }
      }
    }

  // --- statuses ---
  if(auto stIt = doc.FindMember("statuses"); stIt != doc.MemberEnd()) {
    if(!stIt->value.IsArray()) {
      error = "Field 'statuses' must be an array";
      return false;
      }
    for(const auto& stVal : stIt->value.GetArray()) {
      if(!stVal.IsObject()) {
        error = "Status effect entry must be an object";
        return false;
        }
      StatusEffectDef def;
      def.ownerMod             = modId;
      def.spec.id              = strOf(stVal, "id");
      def.name                 = strOf(stVal, "name", def.spec.id);
      def.description          = strOf(stVal, "description");
      def.spec.tags            = readJsonTagMask(stVal, "tags");
      def.spec.dispelsTags     = readJsonTagMask(stVal, "dispels_tags");
      def.spec.blockedByTags   = readJsonTagMask(stVal, "blocked_by_tags");
      if(auto it = stVal.FindMember("stack_policy"); it != stVal.MemberEnd() && it->value.IsString())
        def.spec.stackPolicy = parseStackPolicyName(std::string_view(it->value.GetString(), it->value.GetStringLength()));
      if(auto it = stVal.FindMember("max_stacks"); it != stVal.MemberEnd() && it->value.IsUint())
        def.spec.maxStacks = static_cast<uint16_t>(std::clamp(it->value.GetUint(), 1u, 1000u));
      if(auto it = stVal.FindMember("duration_ms"); it != stVal.MemberEnd() && it->value.IsUint64())
        def.spec.durationMs = it->value.GetUint64();
      if(auto it = stVal.FindMember("tick_interval_ms"); it != stVal.MemberEnd() && it->value.IsUint64())
        def.spec.tickIntervalMs = it->value.GetUint64();
      if(auto it = stVal.FindMember("magnitude"); it != stVal.MemberEnd() && it->value.IsNumber()) {
        const double m = it->value.GetDouble();
        if(std::isfinite(m) && m > 0.0)
          def.spec.magnitude = static_cast<float>(m);
        }
      if(auto mIt = stVal.FindMember("modifiers"); mIt != stVal.MemberEnd() && mIt->value.IsObject()) {
        const auto& mObj = mIt->value;
        if(auto it = mObj.FindMember("damage_outgoing_scale"); it != mObj.MemberEnd() && it->value.IsNumber())
          def.spec.damageOutgoingScale = static_cast<float>(it->value.GetDouble());
        if(auto it = mObj.FindMember("damage_incoming_scale"); it != mObj.MemberEnd() && it->value.IsNumber())
          def.spec.damageIncomingScale = static_cast<float>(it->value.GetDouble());
        if(auto it = mObj.FindMember("move_speed_scale"); it != mObj.MemberEnd() && it->value.IsNumber())
          def.spec.moveSpeedScale = static_cast<float>(it->value.GetDouble());
        if(auto it = mObj.FindMember("stamina_regen_scale"); it != mObj.MemberEnd() && it->value.IsNumber())
          def.spec.staminaRegenScale = static_cast<float>(it->value.GetDouble());
        if(auto it = mObj.FindMember("armor_flat"); it != mObj.MemberEnd() && it->value.IsInt())
          def.spec.armorFlat = it->value.GetInt();
        if(auto it = mObj.FindMember("hp_tick_delta"); it != mObj.MemberEnd() && it->value.IsInt())
          def.spec.hpTickDelta = it->value.GetInt();
        if(auto it = mObj.FindMember("mana_tick_delta"); it != mObj.MemberEnd() && it->value.IsInt())
          def.spec.manaTickDelta = it->value.GetInt();
        }
      if(auto it = stVal.FindMember("disabled"); it != stVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(!registerStatusEffect(std::move(def), error))
        return false;
      }
    }

  // --- rules ---
  if(auto rIt = doc.FindMember("rules"); rIt != doc.MemberEnd()) {
    if(!rIt->value.IsObject()) {
      error = "Field 'rules' must be an object";
      return false;
      }
    const auto& rVal = rIt->value;
    RulesDef def = hasRulesDef ? activeRulesDef : RulesDef{};
    def.ownerMod = modId;
    if(auto it = rVal.FindMember("id"); it != rVal.MemberEnd() && it->value.IsString())
      def.id.assign(it->value.GetString(), it->value.GetStringLength());
    else
      def.id.clear();
    if(auto it = rVal.FindMember("start_attrs"); it != rVal.MemberEnd() && it->value.IsObject()) {
      for(auto m = it->value.MemberBegin(); m != it->value.MemberEnd(); ++m) {
        if(m->value.IsInt())
          def.startAttrs[std::string(m->name.GetString(), m->name.GetStringLength())] = m->value.GetInt();
        }
      }
    if(auto it = rVal.FindMember("max_attrs"); it != rVal.MemberEnd() && it->value.IsObject()) {
      for(auto m = it->value.MemberBegin(); m != it->value.MemberEnd(); ++m) {
        if(m->value.IsInt())
          def.maxAttrs[std::string(m->name.GetString(), m->name.GetStringLength())] = m->value.GetInt();
        }
      }
    if(auto it = rVal.FindMember("xp_thresholds"); it != rVal.MemberEnd() && it->value.IsArray()) {
      def.xpThresholds.clear();
      for(const auto& x : it->value.GetArray()) {
        if(x.IsInt() && x.GetInt() > 0)
          def.xpThresholds.push_back(x.GetInt());
        }
      }
    if(auto it = rVal.FindMember("xp_base"); it != rVal.MemberEnd() && it->value.IsInt())
      def.xpBase = std::max(1, it->value.GetInt());
    if(auto it = rVal.FindMember("xp_step"); it != rVal.MemberEnd() && it->value.IsInt())
      def.xpStep = std::max(0, it->value.GetInt());
    if(auto it = rVal.FindMember("lp_per_level"); it != rVal.MemberEnd() && it->value.IsInt())
      def.lpPerLevel = std::max(0, it->value.GetInt());
    if(auto it = rVal.FindMember("hp_per_level"); it != rVal.MemberEnd() && it->value.IsInt())
      def.hpPerLevel = std::max(0, it->value.GetInt());
    if(auto it = rVal.FindMember("combat"); it != rVal.MemberEnd() && it->value.IsObject()) {
      const auto& c = it->value;
      if(auto b = c.FindMember("stamina");  b != c.MemberEnd() && b->value.IsBool()) def.combat.stamina  = b->value.GetBool();
      if(auto b = c.FindMember("dodge");    b != c.MemberEnd() && b->value.IsBool()) def.combat.dodge    = b->value.GetBool();
      if(auto b = c.FindMember("parry");    b != c.MemberEnd() && b->value.IsBool()) def.combat.parry    = b->value.GetBool();
      if(auto b = c.FindMember("posture");  b != c.MemberEnd() && b->value.IsBool()) def.combat.posture  = b->value.GetBool();
      if(auto b = c.FindMember("backstab"); b != c.MemberEnd() && b->value.IsBool()) def.combat.backstab = b->value.GetBool();
      if(auto b = c.FindMember("charge");   b != c.MemberEnd() && b->value.IsBool()) def.combat.charge   = b->value.GetBool();
      }
    if(auto it = rVal.FindMember("trade_multiplier"); it != rVal.MemberEnd() && it->value.IsNumber())
      def.tradeMultiplier = std::clamp(float(it->value.GetDouble()), 0.01f, 10.f);
    if(auto it = rVal.FindMember("fall_damage_threshold"); it != rVal.MemberEnd() && it->value.IsNumber())
      def.fallDamageThreshold = std::max(100.f, float(it->value.GetDouble()));
    if(auto it = rVal.FindMember("hud_preset"); it != rVal.MemberEnd() && it->value.IsString())
      def.hudPreset.assign(it->value.GetString(), it->value.GetStringLength());
    if(auto it = rVal.FindMember("combat_formula_hook"); it != rVal.MemberEnd() && it->value.IsString())
      def.combatFormulaHook.assign(it->value.GetString(), it->value.GetStringLength());
    if(auto it = rVal.FindMember("level_up_hook"); it != rVal.MemberEnd() && it->value.IsString())
      def.levelUpHook.assign(it->value.GetString(), it->value.GetStringLength());
    if(auto it = rVal.FindMember("disabled"); it != rVal.MemberEnd() && it->value.IsBool())
      def.disabled = it->value.GetBool();
    if(!mergeRules(def, error))
      return false;
    }

  return true;
  }

bool ContentRegistry::validateV2Freeze(std::string& error) const {
  for(const auto& [id, npc] : npcsById) {
    if(npc.disabled)
      continue;
    if(!npc.faction.empty() && findFaction(npc.faction) == nullptr) {
      error = "NPC '" + id + "' references unknown faction '" + npc.faction + "'";
      return false;
      }
    for(const auto& eq : npc.equipment) {
      if(findItem(eq) == nullptr) {
        error = "NPC '" + id + "' references unknown equipment item '" + eq + "'";
        return false;
        }
      }
    for(const auto& inv : npc.inventory) {
      if(findItem(inv.itemId) == nullptr) {
        error = "NPC '" + id + "' references unknown inventory item '" + inv.itemId + "'";
        return false;
        }
      }
    for(const auto& lt : npc.lootTable) {
      if(findItem(lt.itemId) == nullptr) {
        error = "NPC '" + id + "' references unknown loot item '" + lt.itemId + "'";
        return false;
        }
      }
    }
  for(const auto& [id, mob] : mobsById) {
    if(mob.disabled)
      continue;
    if(!mob.keyItem.empty() && findItem(mob.keyItem) == nullptr) {
      error = "Mob '" + id + "' references unknown key_item '" + mob.keyItem + "'";
      return false;
      }
    for(const auto& lt : mob.loot) {
      if(findItem(lt.itemId) == nullptr) {
        error = "Mob '" + id + "' references unknown loot item '" + lt.itemId + "'";
        return false;
        }
      }
    }
  for(const auto& [id, w] : worldsById) {
    if(w.disabled)
      continue;
    for(const auto& sp : w.spawns) {
      if(findNpc(sp.npcId) == nullptr) {
        error = "World '" + id + "' spawn references unknown NPC '" + sp.npcId + "'";
        return false;
        }
      }
    for(const auto& mp : w.mobs) {
      if(findMob(mp.mobId) == nullptr) {
        error = "World '" + id + "' placement references unknown mob '" + mp.mobId + "'";
        return false;
        }
      }
    for(const auto& z : w.zones) {
      if(!z.applyStatus.empty() && findStatusEffect(z.applyStatus) == nullptr) {
        error = "World '" + id + "' zone '" + z.id + "' references unknown status '" + z.applyStatus + "'";
        return false;
        }
      }
    }
  for(const auto& [id, sp] : spellsById) {
    if(sp.disabled)
      continue;
    if(!sp.applyStatus.empty() && findStatusEffect(sp.applyStatus) == nullptr) {
      error = "Spell '" + id + "' references unknown apply_status '" + sp.applyStatus + "'";
      return false;
      }
    }
  return true;
  }

void ContentRegistry::clearV2() {
  nextModNpcId   = ModNpcIdBase;
  nextModSpellId = ModSpellIdBase;
  worldsById.clear();
  npcsById.clear();
  npcIdByRuntime.clear();
  mobsById.clear();
  spellsById.clear();
  spellIdByRuntime.clear();
  statusesById.clear();
  activeRulesDef = RulesDef{};
  hasRulesDef    = false;
  }

} // namespace modkit
