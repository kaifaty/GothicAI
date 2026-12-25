#include "import/basegothicexport.h"
#include "../../tools/nativeworldplacementimport.h"
#include "import/basegothic_effects.h"
#include "import/basegothic_routines.h"
#include "import/basegothic_rules.h"
#include "import/basegothic_story.h"

#include "activitydefinitions.h"
#include "daedalus/classes.h"
#include "daedalus/script.h"
#include "definitionjson.h"
#include "game/definitions/deathtrophydefinitions.h"
#include "game/definitions/nativebasecatalog.h"
#include "game/definitions/tradeinventorydata.h"
#include "import/npcsnapshot.h"
#include "npcdefinitions.h"
#include "npchelperdefinitions.h"
#include "outputunits.h"
#include "programdata.h"
#include "routinedefinitions.h"
#include "stocklanguage.h"
#include "utils/ascii.h"
#include "utils/codepage.h"

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fs = std::filesystem;

namespace BaseGothicExport {
namespace {

using DefinitionJson::Json;
using DefinitionJson::Allocator;

std::string lowerAscii(std::string_view s) {
  std::string out(s);
  for(char& c : out)
    c = GothicText::asciiLower(c);
  return out;
  }

std::string upperAscii(std::string_view s) {
  std::string out(s);
  for(char& c : out)
    c = GothicText::asciiUpper(c);
  return out;
  }

std::string sanitizeUtf8(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  const auto* p = reinterpret_cast<const uint8_t*>(s.data());
  size_t i = 0;
  const size_t n = s.size();
  while(i < n) {
    const uint8_t b0 = p[i];
    if(b0 < 0x80u) {
      if(b0 == 0) {
        ++i;
        continue;
        }
      out.push_back(char(b0));
      ++i;
      continue;
      }
    auto appendReplacement = [&]() {
      out.append("\xEF\xBF\xBD");
      ++i;
      };
    if((b0 & 0xE0u) == 0xC0u) {
      if(i + 1 >= n || b0 < 0xC2u || (p[i + 1] & 0xC0u) != 0x80u) {
        appendReplacement();
        continue;
        }
      out.push_back(char(b0));
      out.push_back(char(p[i + 1]));
      i += 2;
      } else if((b0 & 0xF0u) == 0xE0u) {
      if(i + 2 >= n || (p[i + 1] & 0xC0u) != 0x80u || (p[i + 2] & 0xC0u) != 0x80u ||
         (b0 == 0xE0u && p[i + 1] < 0xA0u) || (b0 == 0xEDu && p[i + 1] >= 0xA0u)) {
        appendReplacement();
        continue;
        }
      out.push_back(char(b0));
      out.push_back(char(p[i + 1]));
      out.push_back(char(p[i + 2]));
      i += 3;
      } else if((b0 & 0xF8u) == 0xF0u) {
      if(i + 3 >= n || b0 > 0xF4u || (p[i + 1] & 0xC0u) != 0x80u || (p[i + 2] & 0xC0u) != 0x80u ||
         (p[i + 3] & 0xC0u) != 0x80u || (b0 == 0xF0u && p[i + 1] < 0x90u) ||
         (b0 == 0xF4u && p[i + 1] >= 0x90u)) {
        appendReplacement();
        continue;
        }
      out.push_back(char(b0));
      out.push_back(char(p[i + 1]));
      out.push_back(char(p[i + 2]));
      out.push_back(char(p[i + 3]));
      i += 4;
      } else {
      appendReplacement();
      }
    }
  return out;
  }

std::string sanitizeLocalId(std::string_view raw, std::string_view fallbackPrefix = "entry") {
  std::string out;
  out.reserve(std::min<size_t>(raw.size(), 120));
  for(char ch : raw) {
    const char c = GothicText::asciiLower(ch);
    const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                    c == '_' || c == '-' || c == '.' || c == '/';
    out.push_back(ok ? c : '_');
    if(out.size() >= 120)
      break;
    }
  if(out.empty())
    out = std::string(fallbackPrefix);
  return "base_gothic:" + out;
  }

std::string makeUniqueCanonicalId(std::string_view raw,
                                  std::unordered_set<std::string>& used,
                                  std::string_view fallbackPrefix = "entry") {
  std::string base = sanitizeLocalId(raw, fallbackPrefix);
  if(used.insert(base).second)
    return base;
  for(uint32_t i = 2; ; ++i) {
    const std::string suffix = "_" + std::to_string(i);
    std::string cand = base;
    if(cand.size() + suffix.size() > 140)
      cand.resize(140 - suffix.size());
    cand += suffix;
    if(used.insert(cand).second)
      return cand;
    }
  }

void writeJsonCompact(const fs::path& path, const rapidjson::Document& doc) {
  rapidjson::StringBuffer buffer;
  rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
  if(!doc.Accept(writer))
    throw std::runtime_error("base_gothic export: failed to encode " + path.string());
  fs::create_directories(path.parent_path());
  const auto tmp = path.string() + ".tmp";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    out.write(buffer.GetString(), std::streamsize(buffer.GetSize()));
    out.put('\n');
    if(!out)
      throw std::runtime_error("base_gothic export: failed to write " + tmp);
  }
  fs::rename(tmp, path);
  }

void addStr(Json& obj, const char* key, std::string_view val, Allocator& a) {
  const std::string clean = sanitizeUtf8(val);
  obj.AddMember(Json(key, a), Json(clean.data(), rapidjson::SizeType(clean.size()), a), a);
  }

void addStrRaw(Json& arr, std::string_view val, Allocator& a) {
  const std::string clean = sanitizeUtf8(val);
  arr.PushBack(Json(clean.data(), rapidjson::SizeType(clean.size()), a), a);
  }

struct StockContext {
  const NativeBaseCatalog::Profile*            profile = nullptr;
  const ProgramData::Source*                   game = nullptr;
  const OutputUnits::Source*                   ouSource = nullptr;
  std::string                                  sha;
  std::unique_ptr<daedalus::DaedalusScript>    script;
  std::unordered_map<uint32_t, std::string>    itemByIdx;
  std::unordered_map<uint32_t, std::string>    npcByIdx;
  std::unordered_map<uint32_t, std::string>    dialogByIdx;
  std::unordered_map<uint32_t, std::string>    symbolByIdx;
  std::unordered_set<std::string>              exportedItems;
  std::unordered_set<std::string>              exportedNpcs;
  std::unordered_set<std::string>              exportedFactions;
  };

std::string canonicalItemOf(const StockContext& ctx, std::string_view sym) {
  return sanitizeLocalId(sym, "item");
  }

std::string canonicalNpcOf(const StockContext& ctx, std::string_view sym) {
  (void)ctx;
  return sanitizeLocalId(sym, "npc");
  }

void writeManifest(const fs::path& out, bool includeEffectScripts, bool includeStoryHooks, bool includeWorldTransitions) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  addStr(doc, "id", "base_gothic", a);
  addStr(doc, "version", "1.0.0", a);
  addStr(doc, "kind", "game", a);
  addStr(doc, "title", "Gothic II: Night of the Raven", a);
  addStr(doc, "sdk_api", "^4.0", a);
  doc.AddMember("state_schema", 1u, a);

  Json game(rapidjson::kObjectType);
  addStr(game, "title", "Gothic II", a);
  addStr(game, "entry_world", "NEWWORLD.ZEN", a);
  addStr(game, "start_waypoint", "START", a);
  addStr(game, "player_archetype", "base_gothic:pc_hero", a);
  addStr(game, "rules", "data/rules.json", a);
  addStr(game, "ai_pack", "ai", a);
  doc.AddMember("game", std::move(game), a);

  Json data(rapidjson::kArrayType);
  for(const char* file : {
        "data/items.json", "data/npcs.json", "data/factions.json",
        "data/spells.json", "data/quests.json", "data/dialogs.json",
        "data/ambient_dialogs.json",
        "data/chapters.json", "data/triggers.json",
        "data/recipes.json", "data/statuses.json", "data/rules.json",
        "data/worlds.json", "data/mobs.json",
        "data/trades.json", "data/trophies.json", "data/placements.json",
        "data/routines.json", "data/activities.json",
        "data/strings.json", "data/ou.json", "data/svm.json"
      }) {
    data.PushBack(Json(file, a), a);
    }
  doc.AddMember("data", std::move(data), a);
  if(includeEffectScripts || includeStoryHooks || includeWorldTransitions) {
    Json scripts(rapidjson::kArrayType);
    if(includeEffectScripts) {
      scripts.PushBack(Json("scripts/items.luau", a), a);
      scripts.PushBack(Json("scripts/spells.luau", a), a);
      }
    if(includeStoryHooks)
      scripts.PushBack(Json("scripts/story_hooks.luau", a), a);
    if(includeWorldTransitions)
      scripts.PushBack(Json("scripts/world_transitions.luau", a), a);
    doc.AddMember("scripts", std::move(scripts), a);
    }
  doc.AddMember("patches", Json(rapidjson::kArrayType), a);
  writeJsonCompact(out / "mod.json", doc);
  }

void writeSimpleStubs(const fs::path& dataDir) {
  {
    rapidjson::Document doc(rapidjson::kObjectType);
    auto& a = doc.GetAllocator();
    doc.AddMember("recipes", Json(rapidjson::kArrayType), a);
    writeJsonCompact(dataDir / "recipes.json", doc);
  }
  {
    rapidjson::Document doc(rapidjson::kObjectType);
    auto& a = doc.GetAllocator();
    doc.AddMember("mobs", Json(rapidjson::kArrayType), a);
    writeJsonCompact(dataDir / "mobs.json", doc);
  }
  }

void exportWorlds(const fs::path& out, const StockContext& ctx) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json worlds(rapidjson::kArrayType);

  struct WorldMeta {
    const char* id;
    const char* zen;
    const char* dir;
    const char* startupSym;
    std::vector<const char*> roomRegions;
    };
  const std::vector<WorldMeta> stockWorlds = {
    {"base_gothic:newworld",     "NEWWORLD.ZEN",     "worlds/NEWWORLD",     "STARTUP_NEWWORLD",
     {"INIT_SUB_NEWWORLD_PART_CITY_01", "INIT_SUB_NEWWORLD_PART_FARM_01",
      "INIT_SUB_NEWWORLD_PART_MONASTERY_01", "INIT_SUB_NEWWORLD_PART_GREATPEASANT_01"}},
    {"base_gothic:oldworld",     "OLDWORLD.ZEN",     "worlds/OLDWORLD",     "STARTUP_OLDWORLD",
     {"INIT_SUB_OLDCAMP", "INIT_SUB_SURFACE"}},
    {"base_gothic:addonworld",   "ADDONWORLD.ZEN",   "worlds/ADDONWORLD",   "STARTUP_ADDONWORLD",
     {"INIT_SUB_ADDON_PART_BANDITSCAMP_01"}},
    {"base_gothic:dragonisland", "DRAGONISLAND.ZEN", "worlds/DRAGONISLAND", "STARTUP_DRAGONISLAND",
     {}},
    };

  rapidjson::Document pDoc;
  bool hasPlacement = false;
  const fs::path placementPath = out / "definitions" / ctx.sha / "placement.json";
  if(!ctx.sha.empty() && fs::is_regular_file(placementPath)) {
    try { pDoc = DefinitionJson::read(placementPath); hasPlacement = true; } catch(...) {}
    }

  // The native projection writes world-placement.json after this package.
  // Resolve the same startup inputs now, while the script is available.
  rapidjson::Document nwpDoc;
  if(ctx.script && hasPlacement)
    nwpDoc = NativeWorldPlacement::prepare(out,ctx.sha,*ctx.script);

  for(const auto& w : stockWorlds) {
    Json wObj(rapidjson::kObjectType);
    addStr(wObj, "id", w.id, a);
    addStr(wObj, "world_file", w.zen, a);
    addStr(wObj, "content_dir", w.dir, a);

    // Extract WLD_SETTIME and B_KILLNPC from placement.json startup steps
    if(hasPlacement && pDoc.HasMember("records") && pDoc["records"].IsArray()) {
      std::vector<std::string> deadNpcs;
      bool hasInitTime = false;
      int32_t initH = 8, initM = 0;
      for(const auto& rec : pDoc["records"].GetArray()) {
        if(!rec.IsObject() || !rec.HasMember("symbol") || !rec["symbol"].IsString() ||
           !rec.HasMember("steps") || !rec["steps"].IsArray())
          continue;
        const std::string_view recSym = rec["symbol"].GetString();
        if(recSym != w.startupSym && !(std::string_view(w.startupSym) == "STARTUP_NEWWORLD" && recSym == "STARTUP_GLOBAL"))
          continue;
        for(const auto& st : rec["steps"].GetArray()) {
          if(!st.IsObject() || !st.HasMember("function") || !st["function"].IsString() ||
             !st.HasMember("arguments") || !st["arguments"].IsArray())
            continue;
          const std::string_view fn = st["function"].GetString();
          const auto& args = st["arguments"];
          if(fn == "WLD_SETTIME" && args.Size() == 2 &&
             args[0].IsObject() && args[0].HasMember("value") && args[0]["value"].IsInt() &&
             args[1].IsObject() && args[1].HasMember("value") && args[1]["value"].IsInt()) {
            initH = args[0]["value"].GetInt();
            initM = args[1]["value"].GetInt();
            hasInitTime = true;
            } else if(fn == "B_KILLNPC" && args.Size() >= 1 &&
                      args[0].IsObject() && args[0].HasMember("type") && args[0]["type"] == "symbol" &&
                      args[0].HasMember("value") && args[0]["value"].IsString()) {
            const std::string cid = canonicalNpcOf(ctx, args[0]["value"].GetString());
            if(ctx.exportedNpcs.contains(cid))
              deadNpcs.push_back(cid);
            }
          }
        }
      if(hasInitTime) {
        Json tod(rapidjson::kObjectType);
        tod.AddMember("day", 0, a);
        tod.AddMember("hour", initH, a);
        tod.AddMember("minute", initM, a);
        wObj.AddMember("initial_time", std::move(tod), a);
        }
      if(!deadNpcs.empty()) {
        Json dnArr(rapidjson::kArrayType);
        for(const auto& dn : deadNpcs)
          addStrRaw(dnArr, dn, a);
        wObj.AddMember("initial_dead_npcs", std::move(dnArr), a);
        Json bonusArr(rapidjson::kArrayType);
        addStrRaw(bonusArr, "base_gothic:itmi_oldcoin", a);
        wObj.AddMember("initial_dead_bonus_items", std::move(bonusArr), a);
        }
      }

    if(nwpDoc.IsObject() && !w.roomRegions.empty()) {
      const auto& regions = nwpDoc["rooms"];
      Json mrArr(rapidjson::kArrayType);
      Json rgArr(rapidjson::kArrayType);
      for(const char* rName : w.roomRegions) {
        auto rIt = regions.FindMember(rName);
        if(rIt == regions.MemberEnd() || !rIt->value.IsObject())
          continue;
        if(auto mIt = rIt->value.FindMember("mobs"); mIt != rIt->value.MemberEnd() && mIt->value.IsArray()) {
          for(const auto& mob : mIt->value.GetArray()) {
            if(!mob.IsObject()) continue;
            Json mr(rapidjson::kObjectType);
            mr.AddMember("hour",   mob.HasMember("hour")   && mob["hour"].IsInt()   ? mob["hour"].GetInt()   : 0, a);
            mr.AddMember("minute", mob.HasMember("minute") && mob["minute"].IsInt() ? mob["minute"].GetInt() : 0, a);
            addStr(mr, "name", mob.HasMember("name") && mob["name"].IsString() ? DefinitionJson::bytes(mob["name"]) : std::string{}, a);
            mr.AddMember("state",  mob.HasMember("state")  && mob["state"].IsInt()  ? mob["state"].GetInt()  : 0, a);
            mrArr.PushBack(std::move(mr), a);
            }
          }
        if(auto rmIt = rIt->value.FindMember("rooms"); rmIt != rIt->value.MemberEnd() && rmIt->value.IsArray()) {
          for(const auto& rm : rmIt->value.GetArray()) {
            if(!rm.IsObject()) continue;
            Json rg(rapidjson::kObjectType);
            if(rm.HasMember("flag") && rm["flag"].IsString() && rm.HasMember("equal") && rm["equal"].IsObject() &&
               rm.HasMember("otherwise") && rm["otherwise"].IsObject()) {
              const auto& eq = rm["equal"];
              const auto& ow = rm["otherwise"];
              addStr(rg, "label", eq.HasMember("label") && eq["label"].IsString() ? DefinitionJson::bytes(eq["label"]) : std::string{}, a);
              rg.AddMember("guild", eq.HasMember("guild") && eq["guild"].IsInt() ? eq["guild"].GetInt() : 0, a);
              addStr(rg, "condition_flag", rm["flag"].GetString(), a);
              rg.AddMember("expected_value", rm.HasMember("expected") && rm["expected"].IsInt() ? rm["expected"].GetInt() : 0, a);
              addStr(rg, "otherwise_label", ow.HasMember("label") && ow["label"].IsString() ? DefinitionJson::bytes(ow["label"]) : std::string{}, a);
              rg.AddMember("otherwise_guild", ow.HasMember("guild") && ow["guild"].IsInt() ? ow["guild"].GetInt() : 0, a);
              } else if(rm.HasMember("label") && rm["label"].IsString()) {
              addStr(rg, "label", DefinitionJson::bytes(rm["label"]), a);
              rg.AddMember("guild", rm.HasMember("guild") && rm["guild"].IsInt() ? rm["guild"].GetInt() : 0, a);
              } else {
              continue;
              }
            rgArr.PushBack(std::move(rg), a);
            }
          }
        }
      if(!mrArr.Empty())
        wObj.AddMember("mob_routines", std::move(mrArr), a);
      if(!rgArr.Empty())
        wObj.AddMember("room_guilds", std::move(rgArr), a);
      }

    worlds.PushBack(std::move(wObj), a);
    }
  doc.AddMember("worlds", std::move(worlds), a);
  writeJsonCompact(out / "data" / "worlds.json", doc);
  }

void exportNpcs(const fs::path& out, StockContext& ctx) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  if(ctx.script) {
    NpcDefinitions::Library npcLib;
    if(fs::is_regular_file(out / "definitions" / ctx.sha / "npcs.json"))
      npcLib = NpcDefinitions::read(out, ctx.sha);
    NpcHelperDefinitions::Library helperLib;
    if(fs::is_regular_file(out / "definitions" / ctx.sha / "helpers.json"))
      helperLib = NpcHelperDefinitions::read(out, ctx.sha);

    std::unordered_set<std::string> seenIds;
    std::vector<std::pair<uint32_t, std::string>> sortedNpcs(ctx.npcByIdx.begin(), ctx.npcByIdx.end());
    std::sort(sortedNpcs.begin(), sortedNpcs.end());

    for(const auto& [symId, symName] : sortedNpcs) {
      const std::string cid = sanitizeLocalId(symName, "npc");
      if(!seenIds.insert(cid).second)
        continue;
      ctx.exportedNpcs.insert(cid);

      std::string displayName = symName;
      std::string skeleton;
      std::string bodyMesh, headMesh;
      int32_t bodyTex = 0, bodyTexColor = 0, headTex = 0, teethTex = 0;
      float fatness = 0.f;
      std::array<float, 3> scale{1.f, 1.f, 1.f};
      bool hasVisual = false, hasScale = false;
      std::vector<std::string> overlays;
      int32_t npcId = 0, npcType = 0, flags = 0, voice = 0, senses = 0, sensesRange = 0;
      bool hasSenses = false;
      std::array<int32_t, 4> hitChance{0, 0, 0, 0};
      bool hasHitChance = false;
      std::map<int32_t, int32_t> talents;
      std::map<int32_t, int32_t> aivar;
      std::string dailyRoutine, startAiState;
      uint32_t guild = 1;
      int32_t level = 1;
      int32_t fightTactic = 0;
      int32_t damageType = 0;
      bool hasDamageType = false;
      std::array<int32_t, 8> damage{};
      bool hasDamage = false;
      int32_t bodyStateInterruptableOverride = 0;
      std::string effect;
      int32_t noFocus = 0;
      int32_t exp = 0, expNext = 0, lp = 0;
      bool fistMode = false;
      std::string fightModeWeapon;
      std::optional<int32_t> attitude;
      std::optional<int32_t> tempAttitude;
      bool ambientInv = false;
      std::map<std::string, int32_t> attrs{
        {"hp", 100}, {"hp_max", 100}, {"mana", 50}, {"mana_max", 50}, {"str", 15}, {"dex", 15}
        };
      std::map<std::string, int32_t> protections;
      std::vector<std::string> equipment;
      std::vector<std::pair<std::string, uint32_t>> inventory;

      auto applyIntField = [&](std::string_view binding, uint16_t idx, int32_t val) {
        if(binding == "C_NPC.ID") npcId = val;
        else if(binding == "C_NPC.NPCTYPE") npcType = val;
        else if(binding == "C_NPC.FLAGS") flags = val;
        else if(binding == "C_NPC.VOICE") voice = val;
        else if(binding == "C_NPC.SENSES") { senses = val; hasSenses = true; }
        else if(binding == "C_NPC.SENSES_RANGE") sensesRange = val;
        else if(binding == "C_NPC.GUILD" && val >= 0) guild = uint32_t(val);
        else if(binding == "C_NPC.LEVEL") level = std::max(0, val);
        else if(binding == "C_NPC.FIGHT_TACTIC") fightTactic = val;
        else if(binding == "C_NPC.DAMAGETYPE") { damageType = val; hasDamageType = true; }
        else if(binding == "C_NPC.DAMAGE" && idx < damage.size()) { damage[idx] = val; hasDamage = true; }
        else if(binding == "C_NPC.BODYSTATEINTERRUPTABLEOVERRIDE") bodyStateInterruptableOverride = val;
        else if(binding == "C_NPC.NOFOCUS") noFocus = val;
        else if(binding == "C_NPC.EXP") exp = val;
        else if(binding == "C_NPC.EXP_NEXT") expNext = val;
        else if(binding == "C_NPC.LP") lp = val;
        else if(binding == "C_NPC.HITCHANCE" && idx >= 1 && idx <= 4) {
          hitChance[size_t(idx - 1)] = val;
          hasHitChance = true;
          }
        else if(binding == "C_NPC.AIVAR") aivar[int32_t(idx)] = val;
        else if(binding == "C_NPC.ATTRIBUTE") {
          if(idx == 0) attrs["hp"] = val;
          else if(idx == 1) attrs["hp_max"] = val;
          else if(idx == 2) attrs["mana"] = val;
          else if(idx == 3) attrs["mana_max"] = val;
          else if(idx == 4) attrs["str"] = val;
          else if(idx == 5) attrs["dex"] = val;
          }
        else if(binding == "C_NPC.PROTECTION") {
          static constexpr const char* kProt[daedalus::DamageType::NUM] = {
            "barrier", "blunt", "edge", "fire", "fly", "magic", "point", "fall"
            };
          if(idx < daedalus::DamageType::NUM)
            protections[kProt[idx]] = val;
          }
        };

      auto readIntField = [&](std::string_view binding, uint16_t idx) -> int32_t {
        if(binding == "C_NPC.GUILD") return int32_t(guild);
        if(binding == "C_NPC.LEVEL") return level;
        if(binding == "C_NPC.HITCHANCE" && idx >= 1 && idx <= 4) return hitChance[size_t(idx - 1)];
        if(binding == "C_NPC.AIVAR") {
          if(auto it = aivar.find(int32_t(idx)); it != aivar.end())
            return it->second;
          return 0;
          }
        if(binding == "C_NPC.ATTRIBUTE") {
          if(idx == 0) return attrs["hp"];
          if(idx == 1) return attrs["hp_max"];
          if(idx == 2) return attrs["mana"];
          if(idx == 3) return attrs["mana_max"];
          if(idx == 4) return attrs["str"];
          if(idx == 5) return attrs["dex"];
          }
        return 0;
        };

      auto applyExternalCall = [&](std::string_view fn, std::span<const NpcDefinitions::Value> args) {
        auto numFloat = [](const NpcDefinitions::Value& v) -> float {
          return v.kind == NpcDefinitions::Value::Kind::Float ? v.real : float(v.integer);
          };
        if(fn == "MDL_SETVISUAL" && args.size() >= 2 &&
           args[1].kind == NpcDefinitions::Value::Kind::String) {
          skeleton = args[1].text;
          } else if(fn == "MDL_SETVISUALBODY" && args.size() >= 7) {
          hasVisual    = true;
          bodyMesh     = args[1].text;
          bodyTex      = args[2].integer;
          bodyTexColor = args[3].integer;
          headMesh     = args[4].text;
          headTex      = args[5].integer;
          teethTex     = args[6].integer;
          if(args.size() >= 8) {
            std::string armorCid;
            if(args[7].kind == NpcDefinitions::Value::Kind::Symbol) {
              armorCid = canonicalItemOf(ctx, args[7].text);
              } else if(args[7].kind == NpcDefinitions::Value::Kind::Int && args[7].integer >= 0) {
              if(auto it = ctx.itemByIdx.find(uint32_t(args[7].integer)); it != ctx.itemByIdx.end())
                armorCid = canonicalItemOf(ctx, it->second);
              }
            if(!armorCid.empty() && ctx.exportedItems.contains(armorCid))
              equipment.push_back(armorCid);
            }
          } else if(fn == "MDL_SETMODELSCALE" && args.size() >= 4) {
          hasVisual = true;
          hasScale  = true;
          scale     = {numFloat(args[1]), numFloat(args[2]), numFloat(args[3])};
          } else if(fn == "MDL_SETMODELFATNESS" && args.size() >= 2) {
          hasVisual = true;
          fatness   = numFloat(args[1]);
          } else if(fn == "MDL_APPLYOVERLAYMDS" && args.size() >= 2 &&
                    args[1].kind == NpcDefinitions::Value::Kind::String && !args[1].text.empty()) {
          hasVisual = true;
          overlays.push_back(args[1].text);
          } else if(fn == "NPC_SETTALENTSKILL" && args.size() >= 3 &&
                    args[1].kind == NpcDefinitions::Value::Kind::Int &&
                    args[2].kind == NpcDefinitions::Value::Kind::Int) {
          talents[args[1].integer] = args[2].integer;
          } else if(fn == "EQUIPITEM" && args.size() >= 2 &&
                    args[1].kind == NpcDefinitions::Value::Kind::Symbol) {
          const std::string itemCid = canonicalItemOf(ctx, args[1].text);
          if(ctx.exportedItems.contains(itemCid))
            equipment.push_back(itemCid);
          } else if(fn == "CREATEINVITEM" && args.size() >= 2 &&
                    args[1].kind == NpcDefinitions::Value::Kind::Symbol) {
          const std::string itemCid = canonicalItemOf(ctx, args[1].text);
          if(ctx.exportedItems.contains(itemCid))
            inventory.emplace_back(itemCid, 1u);
          } else if(fn == "CREATEINVITEMS" && args.size() >= 3 &&
                    args[1].kind == NpcDefinitions::Value::Kind::Symbol &&
                    args[2].kind == NpcDefinitions::Value::Kind::Int &&
                    args[2].integer > 0) {
          const std::string itemCid = canonicalItemOf(ctx, args[1].text);
          if(ctx.exportedItems.contains(itemCid))
            inventory.emplace_back(itemCid, uint32_t(args[2].integer));
          } else if(fn == "NPC_SETTOFISTMODE") {
          fistMode = true;
          } else if(fn == "NPC_SETTOFIGHTMODE" && args.size() >= 2 &&
                    args[1].kind == NpcDefinitions::Value::Kind::Symbol) {
          const std::string itemCid = canonicalItemOf(ctx, args[1].text);
          if(ctx.exportedItems.contains(itemCid))
            fightModeWeapon = itemCid;
          } else if(fn == "NPC_SETATTITUDE" && args.size() >= 2 &&
                    args[1].kind == NpcDefinitions::Value::Kind::Int) {
          attitude = args[1].integer;
          } else if(fn == "NPC_SETTEMPATTITUDE" && args.size() >= 2 &&
                    args[1].kind == NpcDefinitions::Value::Kind::Int) {
          tempAttitude = args[1].integer;
          }
        };

      struct ExportHelperHost final : NpcHelperDefinitions::Host {
        decltype(readIntField)&      readFn;
        decltype(applyIntField)&     writeFn;
        decltype(applyExternalCall)& extFn;
        ExportHelperHost(decltype(readIntField)& r, decltype(applyIntField)& w, decltype(applyExternalCall)& e)
          : readFn(r), writeFn(w), extFn(e) {}
        int32_t get(std::string_view binding, uint16_t index) override { return readFn(binding, index); }
        void set(std::string_view binding, uint16_t index, int32_t value) override { writeFn(binding, index, value); }
        void external(std::string_view function, std::span<const NpcDefinitions::Value> arguments) override {
          extFn(function, arguments);
          }
        int32_t random(int32_t) override { return 0; }
        void local(std::string_view, const NpcDefinitions::Value&) override {}
        };
      ExportHelperHost helperHost(readIntField, applyIntField, applyExternalCall);

      if(auto it = npcLib.npcs.find(symName); it != npcLib.npcs.end()) {
        const std::string symUpper = upperAscii(symName);
        for(const auto& step : it->second.steps) {
          if(const auto* f = std::get_if<NpcDefinitions::Field>(&step)) {
            if(f->binding == "C_NPC.NAME" && f->value.kind == NpcDefinitions::Value::Kind::String && !f->value.text.empty())
              displayName = f->value.text;
            else if(f->binding == "C_NPC.EFFECT" && f->value.kind == NpcDefinitions::Value::Kind::String)
              effect = f->value.text;
            else if(f->binding == "C_NPC.DAILY_ROUTINE" && (f->value.kind == NpcDefinitions::Value::Kind::Symbol || f->value.kind == NpcDefinitions::Value::Kind::String))
              dailyRoutine = f->value.text;
            else if(f->binding == "C_NPC.START_AISTATE" && (f->value.kind == NpcDefinitions::Value::Kind::Symbol || f->value.kind == NpcDefinitions::Value::Kind::String))
              startAiState = f->value.text;
            else if(f->value.kind == NpcDefinitions::Value::Kind::Int)
              applyIntField(f->binding, f->index, f->value.integer);
            } else if(const auto* call = std::get_if<NpcDefinitions::Call>(&step)) {
            const bool isTargetSelf =
                call->args.empty() ||
                call->args[0].kind == NpcDefinitions::Value::Kind::Self ||
                (call->args[0].kind == NpcDefinitions::Value::Kind::Symbol &&
                 upperAscii(call->args[0].text) == symUpper);
            if(!isTargetSelf)
              continue;
            if(call->function == "B_CREATEAMBIENTINV") {
              ambientInv = true;
              } else if(call->deferred) {
              if(auto hIt = helperLib.helpers.find(call->function); hIt != helperLib.helpers.end())
                NpcHelperDefinitions::run(hIt->second, call->args, helperHost);
              } else {
              applyExternalCall(call->function, call->args);
              }
            }
          }
        }

      Json obj(rapidjson::kObjectType);
      addStr(obj, "id", cid, a);
      obj.AddMember("runtime_id", symId, a);
      addStr(obj, "name", displayName, a);
      if(symName == "DMT_1299_OBERDEMENTOR_DI")
        addStr(obj, "combat_profile", "high_seeker", a);
      if(symName == "RAVEN")
        addStr(obj, "combat_profile", "deathball_target", a);
      if(!skeleton.empty())
        addStr(obj, "skeleton", skeleton, a);
      if(hasVisual) {
        Json vObj(rapidjson::kObjectType);
        if(!bodyMesh.empty()) addStr(vObj, "body_mesh", bodyMesh, a);
        vObj.AddMember("body_tex", bodyTex, a);
        vObj.AddMember("body_tex_color", bodyTexColor, a);
        if(!headMesh.empty()) addStr(vObj, "head_mesh", headMesh, a);
        vObj.AddMember("head_tex", headTex, a);
        vObj.AddMember("teeth_tex", teethTex, a);
        if(fatness != 0.f) vObj.AddMember("fatness", double(fatness), a);
        if(hasScale) {
          Json scArr(rapidjson::kArrayType);
          scArr.PushBack(double(scale[0]), a);
          scArr.PushBack(double(scale[1]), a);
          scArr.PushBack(double(scale[2]), a);
          vObj.AddMember("scale", std::move(scArr), a);
          }
        if(!overlays.empty()) {
          Json ovArr(rapidjson::kArrayType);
          for(const auto& ov : overlays)
            addStrRaw(ovArr, ov, a);
          vObj.AddMember("overlays", std::move(ovArr), a);
          }
        obj.AddMember("visual", std::move(vObj), a);
        }
      if(npcId != 0)       obj.AddMember("npc_id", npcId, a);
      if(npcType != 0)     obj.AddMember("npc_type", npcType, a);
      if(flags != 0)       obj.AddMember("flags", flags, a);
      if(voice != 0)       obj.AddMember("voice", voice, a);
      if(hasSenses)        obj.AddMember("senses", senses, a);
      if(sensesRange != 0) obj.AddMember("senses_range", sensesRange, a);
      if(!dailyRoutine.empty()) addStr(obj, "daily_routine", dailyRoutine, a);
      if(!startAiState.empty()) addStr(obj, "start_aistate", startAiState, a);
      obj.AddMember("guild", guild, a);
      obj.AddMember("level", level, a);
      obj.AddMember("fight_tactic", fightTactic, a);
      obj.AddMember("is_monster", guild >= 16u, a);
      if(hasDamageType)
        obj.AddMember("damage_type", damageType, a);
      if(hasDamage) {
        Json dmgArr(rapidjson::kArrayType);
        for(int32_t d : damage)
          dmgArr.PushBack(d, a);
        obj.AddMember("damage", std::move(dmgArr), a);
        }
      if(bodyStateInterruptableOverride != 0)
        obj.AddMember("bodystate_interruptable_override", bodyStateInterruptableOverride, a);
      if(!effect.empty())
        addStr(obj, "effect", effect, a);
      if(noFocus != 0)
        obj.AddMember("no_focus", noFocus, a);
      if(exp != 0)
        obj.AddMember("exp", exp, a);
      if(expNext != 0)
        obj.AddMember("exp_next", expNext, a);
      if(lp != 0)
        obj.AddMember("lp", lp, a);
      if(fistMode)
        obj.AddMember("fist_mode", true, a);
      if(!fightModeWeapon.empty())
        addStr(obj, "fight_mode_weapon", fightModeWeapon, a);
      if(attitude.has_value())
        obj.AddMember("attitude", *attitude, a);
      if(tempAttitude.has_value())
        obj.AddMember("temp_attitude", *tempAttitude, a);
      if(ambientInv)
        obj.AddMember("ambient_inv", true, a);
      if(hasHitChance) {
        Json hcObj(rapidjson::kObjectType);
        hcObj.AddMember("1h",   hitChance[0], a);
        hcObj.AddMember("2h",   hitChance[1], a);
        hcObj.AddMember("bow",  hitChance[2], a);
        hcObj.AddMember("cbow", hitChance[3], a);
        obj.AddMember("hitchance", std::move(hcObj), a);
        }
      if(!talents.empty()) {
        Json tObj(rapidjson::kObjectType);
        for(const auto& [k, v] : talents)
          tObj.AddMember(Json(std::to_string(k).c_str(), a), Json(v), a);
        obj.AddMember("talents", std::move(tObj), a);
        }
      if(!aivar.empty()) {
        Json avObj(rapidjson::kObjectType);
        for(const auto& [k, v] : aivar) {
          if(v != 0)
            avObj.AddMember(Json(std::to_string(k).c_str(), a), Json(v), a);
          }
        if(avObj.MemberCount() > 0)
          obj.AddMember("aivar", std::move(avObj), a);
        }

      Json attrsObj(rapidjson::kObjectType);
      for(const auto& [k, v] : attrs)
        attrsObj.AddMember(Json(k.c_str(), a), Json(v), a);
      obj.AddMember("attrs", std::move(attrsObj), a);

      if(!protections.empty()) {
        Json protObj(rapidjson::kObjectType);
        for(const auto& [k, v] : protections) {
          if(v != 0)
            protObj.AddMember(Json(k.c_str(), a), Json(v), a);
          }
        if(protObj.MemberCount() > 0)
          obj.AddMember("protections", std::move(protObj), a);
        }

      if(!equipment.empty()) {
        Json eqArr(rapidjson::kArrayType);
        for(const auto& eq : equipment)
          addStrRaw(eqArr, eq, a);
        obj.AddMember("equipment", std::move(eqArr), a);
        }

      if(!inventory.empty()) {
        Json invArr(rapidjson::kArrayType);
        for(const auto& [iid, cnt] : inventory) {
          Json e(rapidjson::kObjectType);
          addStr(e, "item_id", iid, a);
          e.AddMember("count", cnt, a);
          invArr.PushBack(std::move(e), a);
          }
        obj.AddMember("inventory", std::move(invArr), a);
        }

      arr.PushBack(std::move(obj), a);
      }
    }

  doc.AddMember("npcs", std::move(arr), a);
  writeJsonCompact(out / "data" / "npcs.json", doc);
  }

void exportTrades(const fs::path& out, const StockContext& ctx) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  if(ctx.script) {
    if(const auto rec = TradeInventoryData::load(out, ctx.sha)) {
      std::unordered_set<std::string> seenIds;
      auto encodeGrants = [&](const std::vector<TradeInventoryData::Grant>& src) -> Json {
        Json gArr(rapidjson::kArrayType);
        for(const auto& g : src) {
          if(g.amount <= 0)
            continue;
          std::string itemCid;
          std::string itemSymName;
          if(g.item > 0) {
            if(auto it = ctx.itemByIdx.find(uint32_t(g.item)); it != ctx.itemByIdx.end())
              itemCid = canonicalItemOf(ctx, it->second);
            }
          if(g.itemSymbol) {
            if(itemCid.empty()) {
              if(auto it = ctx.itemByIdx.find(*g.itemSymbol); it != ctx.itemByIdx.end())
                itemCid = canonicalItemOf(ctx, it->second);
              }
            if(auto sIt = ctx.symbolByIdx.find(*g.itemSymbol); sIt != ctx.symbolByIdx.end())
              itemSymName = sIt->second;
            }
          const bool hasItemId = !itemCid.empty() && ctx.exportedItems.contains(itemCid);
          if(!hasItemId && itemSymName.empty())
            continue;
          Json gObj(rapidjson::kObjectType);
          if(hasItemId)
            addStr(gObj, "item_id", itemCid, a);
          if(!itemSymName.empty())
            addStr(gObj, "item_symbol", itemSymName, a);
          gObj.AddMember("amount", uint32_t(g.amount), a);
          gArr.PushBack(std::move(gObj), a);
          }
        return gArr;
        };

      for(const auto& st : rec->stock) {
        const auto fnIt = ctx.symbolByIdx.find(st.function);
        const std::string fnName = fnIt != ctx.symbolByIdx.end() ? upperAscii(fnIt->second)
                                                                 : ("TRADE_" + std::to_string(st.function));
        const std::string cid = makeUniqueCanonicalId(fnName, seenIds, "trade");

        std::string traderId = cid;
        if(auto npcIt = ctx.npcByIdx.find(st.actor); npcIt != ctx.npcByIdx.end())
          traderId = canonicalNpcOf(ctx, npcIt->second);
        else if(auto symIt = ctx.symbolByIdx.find(st.actor); symIt != ctx.symbolByIdx.end())
          traderId = sanitizeLocalId(symIt->second, "trader");

        Json obj(rapidjson::kObjectType);
        addStr(obj, "id", cid, a);
        addStr(obj, "trader_id", traderId, a);
        addStr(obj, "function_name", fnName, a);

        Json bArr(rapidjson::kArrayType);
        for(size_t bi = 0; bi < st.batches.size(); ++bi) {
          const auto& b = st.batches[bi];
          Json bObj(rapidjson::kObjectType);
          std::string batchId = "batch_" + std::to_string(bi);
          const bool batchOnce = b.granted.has_value();
          if(b.granted.has_value()) {
            if(auto symIt = ctx.symbolByIdx.find(*b.granted); symIt != ctx.symbolByIdx.end() && !symIt->second.empty())
              batchId = symIt->second;
            }
          addStr(bObj, "id", batchId, a);
          bObj.AddMember("once", batchOnce, a);
          if(b.minimumChapter)
            bObj.AddMember("minimum_chapter", *b.minimumChapter, a);
          if(b.requiresOldWorld) {
            Json condition(rapidjson::kObjectType);
            addStr(condition, "fact", "ENTEROW_KAPITEL2", a);
            bObj.AddMember("condition", std::move(condition), a);
            }
          bObj.AddMember("grants", encodeGrants(b.grants), a);
          if(b.bonus) {
            Json condition(rapidjson::kObjectType);
            if(b.bonus->condition == TradeInventoryData::Bonus::Condition::SecretSign) {
              addStr(condition, "fact", "KNOWS_SECRETSIGN", a);
              } else {
              Json guilds(rapidjson::kArrayType);
              addStrRaw(guilds, "GIL_MIL", a);
              addStrRaw(guilds, "GIL_PAL", a);
              condition.AddMember("hero_guilds", std::move(guilds), a);
              }
            bObj.AddMember("bonus_condition", std::move(condition), a);
            bObj.AddMember("bonus_grants", encodeGrants(b.bonus->grants), a);
            bObj.AddMember("following_grants", encodeGrants(b.bonus->following), a);
            }
          bArr.PushBack(std::move(bObj), a);
          }
        obj.AddMember("batches", std::move(bArr), a);
        arr.PushBack(std::move(obj), a);
        }
      }
    }

  doc.AddMember("trades", std::move(arr), a);
  writeJsonCompact(out / "data" / "trades.json", doc);
  }

void exportTrophies(const fs::path& out, const StockContext& ctx) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  if(ctx.script) {
    if(const auto cat = DeathTrophyDefinitions::load(out, ctx.sha)) {
      std::unordered_set<std::string> seenIds;
      auto emitTrophyList = [&](const DeathTrophyDefinitions::Trophies& list,
                                std::string_view groupTag,
                                std::string_view talentLabel) {
        for(size_t idx = 0; idx < list.size(); ++idx) {
          const auto& tr = list[idx];
          Json gArr(rapidjson::kArrayType);
          for(const auto& g : tr.grants) {
            if(g.amount <= 0 || g.item < 0)
              continue;
            auto it = ctx.itemByIdx.find(uint32_t(g.item));
            if(it == ctx.itemByIdx.end())
              continue;
            const std::string itemCid = canonicalItemOf(ctx, it->second);
            if(!ctx.exportedItems.contains(itemCid))
              continue;
            Json gObj(rapidjson::kObjectType);
            addStr(gObj, "item_id", itemCid, a);
            gObj.AddMember("amount", uint32_t(g.amount), a);
            gObj.AddMember("chance", 1.0, a);
            gArr.PushBack(std::move(gObj), a);
            }
          if(gArr.Empty())
            continue;

          std::string target;
          if(tr.match == DeathTrophyDefinitions::Match::Instance) {
            if(auto nIt = ctx.npcByIdx.find(tr.symbol); nIt != ctx.npcByIdx.end())
              target = canonicalNpcOf(ctx, nIt->second);
            else
              target = "base_gothic:npc_" + std::to_string(tr.symbol);
            } else {
            if(auto sIt = ctx.symbolByIdx.find(tr.symbol); sIt != ctx.symbolByIdx.end())
              target = "species:" + lowerAscii(sIt->second);
            else
              target = "species:" + std::to_string(tr.symbol);
            }

          const std::string cid = makeUniqueCanonicalId("trophy_" + std::string(groupTag) + "_" + std::to_string(idx),
                                                        seenIds, "trophy");
          Json obj(rapidjson::kObjectType);
          addStr(obj, "id", cid, a);
          addStr(obj, "target", target, a);
          addStr(obj, "talent", talentLabel, a);
          if(tr.chance) {
            obj.AddMember("chance_threshold", tr.chance->threshold, a);
            obj.AddMember("chance_exact", tr.chance->exact, a);
            }
          obj.AddMember("grants", std::move(gArr), a);
          arr.PushBack(std::move(obj), a);
          }
        };

      for(const auto& taught : cat->taught) {
        const std::string tIdx = std::to_string(taught.index);
        emitTrophyList(taught.trophies, "taught_" + tIdx, tIdx);
        }
      emitTrophyList(cat->unconditional, "unconditional", "unconditional");
      for(size_t d = 0; d < cat->randomized.size(); ++d) {
        for(size_t c = 0; c < cat->randomized[d].choices.size(); ++c) {
          emitTrophyList(cat->randomized[d].choices[c],
                         "rand_" + std::to_string(d) + "_" + std::to_string(c),
                         "random_" + std::to_string(d));
          }
        }
      }
    }

  doc.AddMember("trophies", std::move(arr), a);
  writeJsonCompact(out / "data" / "trophies.json", doc);
  }

void exportPlacements(const fs::path& out, const StockContext& ctx) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  const fs::path placementPath = out / "definitions" / ctx.sha / "placement.json";
  if(ctx.script && fs::is_regular_file(placementPath)) {
    const auto pDoc = DefinitionJson::read(placementPath);
    std::unordered_set<std::string> seenIds;

    auto emitSpawn = [&](std::string_view tag,
                         std::string_view worldId,
                         size_t idx,
                         const std::string& kind,
                         const std::string& archetypeId,
                         const std::string& waypoint) {
      if(waypoint.empty() || archetypeId.empty())
        return;
      if(kind == "npc" && !ctx.exportedNpcs.contains(archetypeId))
        return;
      if(kind == "item" && !ctx.exportedItems.contains(archetypeId))
        return;
      const std::string cid = makeUniqueCanonicalId(std::string(tag) + "_" + std::to_string(idx),
                                                    seenIds, "placement");
      Json obj(rapidjson::kObjectType);
      addStr(obj, "id", cid, a);
      addStr(obj, "world_id", worldId, a);
      addStr(obj, "kind", kind, a);
      addStr(obj, "archetype_id", archetypeId, a);
      addStr(obj, "waypoint", waypoint, a);
      arr.PushBack(std::move(obj), a);
      };

    auto mapStartupWorld = [](std::string_view sym) -> std::pair<std::string_view, std::string_view> {
      if(sym == "STARTUP_NEWWORLD")   return {"newworld",   "base_gothic:newworld"};
      if(sym == "STARTUP_OLDWORLD")   return {"oldworld",   "base_gothic:oldworld"};
      if(sym == "STARTUP_ADDONWORLD") return {"addonworld", "base_gothic:addonworld"};
      if(sym == "STARTUP_GLOBAL")     return {"global",     "startup_global"};
      return {};
      };

    if(pDoc.HasMember("records") && pDoc["records"].IsArray()) {
      for(const auto& rec : pDoc["records"].GetArray()) {
        if(!rec.IsObject() || !rec.HasMember("symbol") || !rec["symbol"].IsString() ||
           !rec.HasMember("steps") || !rec["steps"].IsArray())
          continue;
        const std::string symName = rec["symbol"].GetString();
        const auto [tag, worldId] = mapStartupWorld(symName);
        if(tag.empty())
          continue;
        size_t idx = 0;
        for(const auto& st : rec["steps"].GetArray()) {
          if(!st.IsObject() || !st.HasMember("function") || !st["function"].IsString() ||
             !st.HasMember("arguments") || !st["arguments"].IsArray())
            continue;
          const std::string fn = st["function"].GetString();
          if(fn != "WLD_INSERTNPC" && fn != "WLD_INSERTITEM")
            continue;
          const auto& args = st["arguments"];
          if(args.Size() != 2 || !args[0].IsObject() || !args[1].IsObject())
            continue;
          const auto& a0 = args[0];
          const auto& a1 = args[1];
          if(!a0.HasMember("type") || a0["type"] != "symbol" || !a0.HasMember("value") || !a0["value"].IsString() ||
             !a1.HasMember("type") || a1["type"] != "string" || !a1.HasMember("value") || !a1["value"].IsString())
            continue;
          const bool isNpc = (fn == "WLD_INSERTNPC");
          const std::string archSym = a0["value"].GetString();
          const std::string archId = isNpc ? canonicalNpcOf(ctx, archSym) : canonicalItemOf(ctx, archSym);
          const std::string wp = DefinitionJson::bytes(a1["value"]);
          emitSpawn(tag, worldId, idx++, isNpc ? "npc" : "item", archId, wp);
          }
        }
      }

    if(pDoc.HasMember("dragon_island") && pDoc["dragon_island"].IsArray()) {
      size_t idx = 0;
      for(const auto& row : pDoc["dragon_island"].GetArray()) {
        if(!row.IsObject() || !row.HasMember("instance") || !row["instance"].IsUint() ||
           !row.HasMember("point") || !row["point"].IsString() ||
           !row.HasMember("npc") || !row["npc"].IsBool())
          continue;
        const uint32_t symIdx = row["instance"].GetUint();
        const bool isNpc = row["npc"].GetBool();
        std::string archId;
        if(isNpc) {
          if(auto it = ctx.npcByIdx.find(symIdx); it != ctx.npcByIdx.end())
            archId = canonicalNpcOf(ctx, it->second);
          } else {
          if(auto it = ctx.itemByIdx.find(symIdx); it != ctx.itemByIdx.end())
            archId = canonicalItemOf(ctx, it->second);
          }
        const std::string wp = DefinitionJson::bytes(row["point"]);
        emitSpawn("dragonisland", "base_gothic:dragonisland", idx++, isNpc ? "npc" : "item", archId, wp);
        }
      }
    }

  doc.AddMember("placements", std::move(arr), a);
  writeJsonCompact(out / "data" / "placements.json", doc);
  }

void exportStringsAndOuAndSvm(const fs::path& out, const StockContext& ctx) {
  // 1. data/strings.json (named string constants for UI / item / mob labels)
  {
    rapidjson::Document doc(rapidjson::kObjectType);
    auto& a = doc.GetAllocator();
    Json arr(rapidjson::kArrayType);
    if(ctx.script && ctx.profile != nullptr) {
      std::unordered_set<std::string> seenIds;
      for(const auto& sym : ctx.script->symbols()) {
        if(!sym.is_const() || sym.is_member() || sym.is_generated() ||
           sym.type() != daedalus::DaedalusDataType::STRING || sym.count() != 1)
          continue;
        const auto& name = sym.name();
        if(name.starts_with("TOPIC_"))
          continue;
        const std::string cid = sanitizeLocalId(name, "str");
        if(!seenIds.insert(cid).second)
          continue;
        Json obj(rapidjson::kObjectType);
        addStr(obj, "id", cid, a);
        addStr(obj, "category", "ui", a);
        Json txt(rapidjson::kObjectType);
        addStr(txt, "default", GothicText::fromLegacy(ctx.profile->textEncoding, sym.get_string(0)), a);
        obj.AddMember("text", std::move(txt), a);
        arr.PushBack(std::move(obj), a);
        }
      }
    doc.AddMember("strings", std::move(arr), a);
    writeJsonCompact(out / "data" / "strings.json", doc);
  }

  // 2. data/ou.json (OutputUnits dialog line library)
  {
    rapidjson::Document doc(rapidjson::kObjectType);
    auto& a = doc.GetAllocator();
    Json arr(rapidjson::kArrayType);
    if(ctx.ouSource != nullptr && fs::is_regular_file(out / "outputunits" / "outputunits.json")) {
      const auto units = OutputUnits::readIndex(out / "outputunits");
      const auto lib   = OutputUnits::readLibrary(units.path(*ctx.ouSource));
      const auto msgs  = OutputUnits::messagesInArchiveOrder(lib);
      std::unordered_set<std::string> seenIds;
      for(const auto& msg : msgs) {
        if(!msg || msg->name.empty())
          continue;
        std::string stem = msg->name;
        const size_t dot = stem.rfind('.');
        if(dot != std::string::npos) {
          const std::string ext = upperAscii(stem.substr(dot));
          if(ext == ".WAV" || ext == ".OGG")
            stem.resize(dot);
          }
        const std::string cid = sanitizeLocalId(stem, "ou");
        if(!seenIds.insert(cid).second)
          continue;
        Json obj(rapidjson::kObjectType);
        addStr(obj, "id", cid, a);
        addStr(obj, "category", "ou", a);
        addStr(obj, "audio", msg->name, a);
        Json txt(rapidjson::kObjectType);
        addStr(txt, "default", msg->text, a);
        obj.AddMember("text", std::move(txt), a);
        arr.PushBack(std::move(obj), a);
        }
      }
    doc.AddMember("ou", std::move(arr), a);
    writeJsonCompact(out / "data" / "ou.json", doc);
  }

  // 3. data/svm.json (GameplayDefinitions SVM_<voice> lines)
  {
    rapidjson::Document doc(rapidjson::kObjectType);
    auto& a = doc.GetAllocator();
    Json arr(rapidjson::kArrayType);
    const fs::path gpPath = out / "definitions" / ctx.sha / "gameplay.json";
    if(ctx.profile != nullptr && fs::is_regular_file(gpPath)) {
      const auto gp = DefinitionJson::read(gpPath);
      if(gp.HasMember("instances") && gp["instances"].IsObject()) {
        std::unordered_set<std::string> seenIds;
        for(auto it = gp["instances"].MemberBegin(); it != gp["instances"].MemberEnd(); ++it) {
          const std::string name(it->name.GetString(), it->name.GetStringLength());
          if(!name.starts_with("SVM_") || !it->value.IsObject())
            continue;
          int32_t voice = -1;
          try {
            voice = std::stoi(name.substr(4));
            }
          catch(...) {
            continue;
            }
          if(voice < 0)
            continue;
          for(auto m = it->value.MemberBegin(); m != it->value.MemberEnd(); ++m) {
            std::string member(m->name.GetString(), m->name.GetStringLength());
            if(member.starts_with("C_SVM."))
              member = member.substr(6);
            if(member.empty() || !m->value.IsArray() || m->value.Empty() || !m->value[0].IsString())
              continue;
            const std::string cid = makeUniqueCanonicalId("svm." + std::to_string(voice) + "." + lowerAscii(member),
                                                          seenIds, "svm");
            const std::string rawBytes = DefinitionJson::bytes(m->value[0]);
            const std::string utf8 = GothicText::fromLegacy(ctx.profile->textEncoding, rawBytes);
            Json obj(rapidjson::kObjectType);
            addStr(obj, "id", cid, a);
            addStr(obj, "category", "svm", a);
            obj.AddMember("voice", voice, a);
            if(!rawBytes.empty())
              addStr(obj, "audio", upperAscii(member) + ".WAV", a);
            Json txt(rapidjson::kObjectType);
            addStr(txt, "default", utf8, a);
            obj.AddMember("text", std::move(txt), a);
            arr.PushBack(std::move(obj), a);
            }
          }
        }
      }
    doc.AddMember("svm", std::move(arr), a);
    writeJsonCompact(out / "data" / "svm.json", doc);
  }
  }

} // namespace

void write(const fs::path& out) {
  const fs::path dataDir = out / "data";
  fs::create_directories(dataDir);
  writeSimpleStubs(dataDir);

  StockContext ctx;
  ProgramData::Index programs;
  OutputUnits::Index units;
  if(fs::is_regular_file(out / "programs" / "programs.json") &&
     fs::is_regular_file(out / "outputunits" / "outputunits.json")) {
    programs = ProgramData::readIndex(out / "programs");
    units    = OutputUnits::readIndex(out / "outputunits");
    if(const auto stock = ProgramData::stockSelection(programs, units)) {
      ctx.profile  = stock->profile;
      ctx.game     = stock->game;
      ctx.ouSource = stock->output;
      ctx.sha      = stock->game->recordSha256;
      auto prog    = NpcSnapshot::readProgram(programs.path(*stock->game),
                                              stock->game->program,
                                              stock->game->recordSha256);
      ctx.script   = std::make_unique<daedalus::DaedalusScript>(
                         daedalus::DaedalusScript::from_program(std::move(prog.data)));
      for(const auto& sym : ctx.script->symbols())
        ctx.symbolByIdx.emplace(sym.index(), sym.name());
      ctx.script->enumerate_instances_by_class_name("C_ITEM", [&](const auto& sym) {
        if(!sym.is_member() && !sym.is_generated())
          ctx.itemByIdx.emplace(sym.index(), sym.name());
        });
      ctx.script->enumerate_instances_by_class_name("C_NPC", [&](const auto& sym) {
        if(!sym.is_member() && !sym.is_generated())
          ctx.npcByIdx.emplace(sym.index(), sym.name());
        });
      ctx.script->enumerate_instances_by_class_name("C_INFO", [&](const auto& sym) {
        if(!sym.is_member() && !sym.is_generated())
          ctx.dialogByIdx.emplace(sym.index(), sym.name());
        });
      }
    }

  BaseGothicEffects::ExportContext effCtx;
  effCtx.outDir        = &out;
  effCtx.script        = ctx.script.get();
  effCtx.textEncoding  = ctx.profile ? ctx.profile->textEncoding : GothicText::Codepage::Windows1251;
  effCtx.sha           = ctx.sha;
  effCtx.itemByIdx     = &ctx.itemByIdx;
  effCtx.exportedItems = &ctx.exportedItems;

  BaseGothicRules::ExportContext rulesCtx;
  rulesCtx.outDir           = &out;
  rulesCtx.script           = ctx.script.get();
  rulesCtx.textEncoding     = effCtx.textEncoding;
  rulesCtx.sha              = ctx.sha;
  rulesCtx.exportedFactions = &ctx.exportedFactions;

  BaseGothicEffects::exportItemsAndEffects(effCtx);
  BaseGothicRules::exportRules(rulesCtx);
  BaseGothicRules::exportFactionsAndGuilds(rulesCtx);
  exportNpcs(out, ctx);
  exportWorlds(out, ctx);
  BaseGothicEffects::exportSpellsAndEffects(effCtx);
  BaseGothicEffects::exportStatuses(effCtx);
  const bool hasEffectScripts = BaseGothicEffects::exportEffectScripts(effCtx);

  BaseGothicStory::ExportContext storyCtx;
  storyCtx.outDir      = &out;
  storyCtx.script      = ctx.script.get();
  storyCtx.profile     = ctx.profile;
  storyCtx.sha         = ctx.sha;
  storyCtx.npcByIdx    = &ctx.npcByIdx;
  storyCtx.itemByIdx   = &ctx.itemByIdx;
  storyCtx.dialogByIdx = &ctx.dialogByIdx;
  BaseGothicStory::exportQuests(storyCtx);
  BaseGothicStory::exportDialogs(storyCtx);
  BaseGothicStory::exportAmbientDialogs(storyCtx);
  BaseGothicStory::exportChapters(storyCtx);
  BaseGothicStory::exportTriggers(storyCtx);
  const bool hasStoryHooks       = BaseGothicStory::exportStoryHooks(storyCtx);
  const bool hasWorldTransitions = BaseGothicStory::exportWorldTransitions(storyCtx);
  writeManifest(out, hasEffectScripts, hasStoryHooks, hasWorldTransitions);

  exportTrades(out, ctx);
  exportTrophies(out, ctx);
  exportPlacements(out, ctx);
  BaseGothicRoutines::ExportContext rtnCtx;
  rtnCtx.outDir    = &out;
  rtnCtx.script    = ctx.script.get();
  rtnCtx.sha       = ctx.sha;
  rtnCtx.itemByIdx = &ctx.itemByIdx;
  BaseGothicRoutines::exportRoutines(rtnCtx);
  BaseGothicRoutines::exportActivities(rtnCtx);
  exportStringsAndOuAndSvm(out, ctx);
  }

} // namespace BaseGothicExport
