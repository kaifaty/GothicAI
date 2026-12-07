#include "import/basegothicexport.h"

#include "activitydefinitions.h"
#include "daedalus/classes.h"
#include "daedalus/script.h"
#include "definitionjson.h"
#include "game/definitions/deathtrophydefinitions.h"
#include "game/definitions/dialoginfodata.h"
#include "game/definitions/nativebasecatalog.h"
#include "game/definitions/questclosuredata.h"
#include "game/definitions/tradeinventorydata.h"
#include "import/npcsnapshot.h"
#include "npcdefinitions.h"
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

std::string itemCategoryFromFlags(uint32_t mainFlag, uint32_t flags) {
  // Exact ITM_CAT_* bitmasks matching OpenGothic/common/game/rpgvocabulary.h (ItmFlags)
  // and daedalus::ItemFlag bitmasks matching OpenGothic/common/world/records/itemrecord.h.
  constexpr uint32_t kCatNf     = 1u << 1u;
  constexpr uint32_t kCatFf     = 1u << 2u;
  constexpr uint32_t kCatArmor  = 1u << 4u;
  constexpr uint32_t kCatFood   = 1u << 5u;
  constexpr uint32_t kCatDocs   = 1u << 6u;
  constexpr uint32_t kCatPotion = 1u << 7u;
  constexpr uint32_t kCatRune   = 1u << 9u;
  constexpr uint32_t kCatMagic  = 1u << 31u;

  if((mainFlag & kCatNf) != 0) {
    constexpr uint32_t kTwoHand = uint32_t(daedalus::ItemFlag::TWO_HANDED_SWORD) |
                                  uint32_t(daedalus::ItemFlag::TWO_HANDED_AXE);
    if((flags & kTwoHand) != 0)
      return "weapon_2h";
    return "weapon_1h";
    }
  if((mainFlag & kCatFf) != 0) {
    if((flags & uint32_t(daedalus::ItemFlag::CROSSBOW)) != 0)
      return "crossbow";
    return "bow";
    }
  if((mainFlag & kCatArmor) != 0)
    return "armor";
  if((mainFlag & kCatFood) != 0)
    return "food";
  if((mainFlag & kCatPotion) != 0)
    return "potion";
  if((mainFlag & kCatRune) != 0)
    return "rune";
  if((mainFlag & kCatDocs) != 0)
    return "document";
  if((mainFlag & kCatMagic) != 0) {
    if((flags & uint32_t(daedalus::ItemFlag::RING)) != 0)   return "ring";
    if((flags & uint32_t(daedalus::ItemFlag::AMULET)) != 0) return "amulet";
    if((flags & uint32_t(daedalus::ItemFlag::BELT)) != 0)   return "belt";
    return "magic";
    }
  return "misc";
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

void writeManifest(const fs::path& out) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  addStr(doc, "id", "base_gothic", a);
  addStr(doc, "version", "1.0.0", a);
  addStr(doc, "kind", "game", a);
  addStr(doc, "title", "Gothic II: Night of the Raven", a);
  addStr(doc, "sdk_api", "^2.0", a);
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
        "data/recipes.json", "data/statuses.json", "data/rules.json",
        "data/worlds.json", "data/mobs.json",
        "data/trades.json", "data/trophies.json", "data/placements.json",
        "data/routines.json", "data/activities.json",
        "data/strings.json", "data/ou.json", "data/svm.json"
      }) {
    data.PushBack(Json(file, a), a);
    }
  doc.AddMember("data", std::move(data), a);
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
    doc.AddMember("statuses", Json(rapidjson::kArrayType), a);
    writeJsonCompact(dataDir / "statuses.json", doc);
  }
  {
    rapidjson::Document doc(rapidjson::kObjectType);
    auto& a = doc.GetAllocator();
    doc.AddMember("mobs", Json(rapidjson::kArrayType), a);
    writeJsonCompact(dataDir / "mobs.json", doc);
  }
  {
    rapidjson::Document doc(rapidjson::kObjectType);
    auto& a = doc.GetAllocator();
    Json rules(rapidjson::kObjectType);
    addStr(rules, "id", "base_gothic:rules", a);
    doc.AddMember("rules", std::move(rules), a);
    writeJsonCompact(dataDir / "rules.json", doc);
  }
  {
    rapidjson::Document doc(rapidjson::kObjectType);
    auto& a = doc.GetAllocator();
    Json worlds(rapidjson::kArrayType);
    struct StockWorld { const char* id; const char* zen; const char* dir; };
    for(const StockWorld& w : {
          StockWorld{"base_gothic:newworld",     "NEWWORLD.ZEN",     "worlds/NEWWORLD"},
          StockWorld{"base_gothic:oldworld",     "OLDWORLD.ZEN",     "worlds/OLDWORLD"},
          StockWorld{"base_gothic:addonworld",   "ADDONWORLD.ZEN",   "worlds/ADDONWORLD"},
          StockWorld{"base_gothic:dragonisland", "DRAGONISLAND.ZEN", "worlds/DRAGONISLAND"}
        }) {
      Json wObj(rapidjson::kObjectType);
      addStr(wObj, "id", w.id, a);
      addStr(wObj, "world_file", w.zen, a);
      addStr(wObj, "content_dir", w.dir, a);
      worlds.PushBack(std::move(wObj), a);
      }
    doc.AddMember("worlds", std::move(worlds), a);
    writeJsonCompact(dataDir / "worlds.json", doc);
  }
  }

void exportItems(const fs::path& out, StockContext& ctx) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  std::unordered_map<std::string, const rapidjson::Value*> fieldsBySymbol;
  rapidjson::Document itemsDoc;
  bool legacy = false;
  const fs::path itemsPath = out / "definitions" / ctx.sha / "items.json";
  if(ctx.script && fs::is_regular_file(itemsPath)) {
    itemsDoc = DefinitionJson::read(itemsPath);
    if(itemsDoc.HasMember("version") && itemsDoc["version"].IsInt() && itemsDoc["version"].GetInt() == 1)
      legacy = true;
    if(itemsDoc.HasMember("records") && itemsDoc["records"].IsArray()) {
      for(const auto& rec : itemsDoc["records"].GetArray()) {
        if(!rec.IsObject() || !rec.HasMember("symbol") || !rec["symbol"].IsString())
          continue;
        if(rec.HasMember("fields") && rec["fields"].IsObject())
          fieldsBySymbol.emplace(rec["symbol"].GetString(), &rec["fields"]);
        }
      }
    }

  if(ctx.script) {
    std::unordered_set<std::string> seenIds;
    std::vector<std::pair<uint32_t, std::string>> sortedItems(ctx.itemByIdx.begin(), ctx.itemByIdx.end());
    std::sort(sortedItems.begin(), sortedItems.end());

    for(const auto& [symId, symName] : sortedItems) {
      const std::string cid = sanitizeLocalId(symName, "item");
      if(!seenIds.insert(cid).second)
        continue;
      ctx.exportedItems.insert(cid);

      Json obj(rapidjson::kObjectType);
      addStr(obj, "id", cid, a);
      obj.AddMember("runtime_id", symId, a);

      auto fIt = fieldsBySymbol.find(symName);
      if(fIt != fieldsBySymbol.end()) {
        const auto& f = *fIt->second;
        auto readDisp = [&](const char* key) -> std::string {
          auto it = f.FindMember(key);
          if(it == f.MemberEnd() || !it->value.IsString())
            return {};
          return legacy ? GothicText::fromWindows1251(DefinitionJson::bytes(it->value))
                        : DefinitionJson::string(it->value);
          };
        auto readInt = [&](const char* key, int32_t def = 0) -> int32_t {
          auto it = f.FindMember(key);
          return (it != f.MemberEnd() && it->value.IsInt()) ? it->value.GetInt() : def;
          };
        auto readU32 = [&](const char* key, uint32_t def = 0) -> uint32_t {
          auto it = f.FindMember(key);
          if(it == f.MemberEnd())
            return def;
          if(it->value.IsUint())
            return it->value.GetUint();
          if(it->value.IsInt())
            return uint32_t(it->value.GetInt());
          if(it->value.IsInt64())
            return uint32_t(it->value.GetInt64());
          return def;
          };

        std::string name = readDisp("name");
        if(name.empty())
          name = symName;
        std::string desc = readDisp("description");
        if(desc.empty())
          desc = name;
        std::string visual = readDisp("visual");

        const uint32_t mainFlag = readU32("main_flag");
        const uint32_t flags    = readU32("flags");
        const int32_t value     = readInt("value");
        const int32_t range     = readInt("range");
        const std::string cat   = itemCategoryFromFlags(mainFlag, flags);

        addStr(obj, "name", name, a);
        addStr(obj, "description", desc, a);
        if(!visual.empty())
          addStr(obj, "visual", visual, a);
        obj.AddMember("base_value", value, a);
        addStr(obj, "category", cat, a);
        if(range > 0)
          obj.AddMember("range", range, a);

        Json dmg(rapidjson::kObjectType);
        static constexpr std::pair<uint32_t, const char*> kDmgTypes[6] = {
          {daedalus::DamageType::BLUNT, "blunt"},
          {daedalus::DamageType::EDGE,  "edge"},
          {daedalus::DamageType::FIRE,  "fire"},
          {daedalus::DamageType::FLY,   "fly"},
          {daedalus::DamageType::MAGIC, "magic"},
          {daedalus::DamageType::POINT, "point"},
          };
        if(auto dIt = f.FindMember("damage"); dIt != f.MemberEnd() && dIt->value.IsArray()) {
          for(const auto& [idx, label] : kDmgTypes) {
            if(idx < dIt->value.Size() && dIt->value[idx].IsInt()) {
              const int32_t v = dIt->value[idx].GetInt();
              if(v > 0)
                dmg.AddMember(Json(label, a), Json(v), a);
              }
            }
          }
        if(dmg.MemberCount() == 0) {
          const int32_t damageTotal = readInt("damage_total");
          const uint32_t damageType = readU32("damage_type");
          if(damageTotal > 0 && damageType != 0) {
            for(const auto& [idx, label] : kDmgTypes) {
              if((damageType & (1u << idx)) != 0)
                dmg.AddMember(Json(label, a), Json(damageTotal), a);
              }
            }
          }
        if(dmg.MemberCount() > 0)
          obj.AddMember("damage", std::move(dmg), a);

        const bool nonStackable = (cat == "weapon_1h" || cat == "weapon_2h" || cat == "bow" ||
                                   cat == "crossbow" || cat == "armor" || cat == "ring" ||
                                   cat == "amulet" || cat == "belt");
        obj.AddMember("stackable", !nonStackable, a);
        } else {
        addStr(obj, "name", symName, a);
        addStr(obj, "description", symName, a);
        addStr(obj, "category", symName == "ITMI_INNOSEYE_BROKEN_MIS" ? "magic" : "misc", a);
        obj.AddMember("stackable", symName != "ITMI_INNOSEYE_BROKEN_MIS", a);
        }

      arr.PushBack(std::move(obj), a);
      }
    }

  doc.AddMember("items", std::move(arr), a);
  writeJsonCompact(out / "data" / "items.json", doc);
  }

void exportFactions(const fs::path& out, StockContext& ctx) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  struct StockFaction { const char* id; const char* name; const char* desc; };
  static constexpr StockFaction kBaseFactions[] = {
    {"base_gothic:citizens",    "Citizens of Khorinis", "Artisans, merchants and townsfolk of Khorinis."},
    {"base_gothic:blacksmiths", "Smiths Guild",         "Master blacksmiths and forge apprentices."},
    {"base_gothic:militia",     "City Militia",         "Town watch and militia of Khorinis."},
    {"base_gothic:paladins",    "Order of Paladins",    "The King's paladins stationed in Khorinis."},
    {"base_gothic:mercenaries", "Onar's Mercenaries",   "Lee's mercenaries defending Onar's farm."},
    {"base_gothic:fire_mages",  "Circle of Fire",       "Magicians of Innos at the Monastery."},
    {"base_gothic:water_mages", "Circle of Water",      "Adanos mages researching the ancient ruins."},
    {"base_gothic:bandits",     "Bandits",              "Outlaws roaming the wilds of Khorinis."},
    };
  for(const auto& f : kBaseFactions) {
    Json obj(rapidjson::kObjectType);
    addStr(obj, "id", f.id, a);
    addStr(obj, "name", f.name, a);
    addStr(obj, "description", f.desc, a);
    arr.PushBack(std::move(obj), a);
    ctx.exportedFactions.insert(f.id);
    }

  doc.AddMember("factions", std::move(arr), a);
  writeJsonCompact(out / "data" / "factions.json", doc);
  }

void exportNpcs(const fs::path& out, StockContext& ctx) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  if(ctx.script) {
    NpcDefinitions::Library npcLib;
    if(fs::is_regular_file(out / "definitions" / ctx.sha / "npcs.json"))
      npcLib = NpcDefinitions::read(out, ctx.sha);

    std::unordered_set<std::string> seenIds;
    std::vector<std::pair<uint32_t, std::string>> sortedNpcs(ctx.npcByIdx.begin(), ctx.npcByIdx.end());
    std::sort(sortedNpcs.begin(), sortedNpcs.end());

    for(const auto& [symId, symName] : sortedNpcs) {
      const std::string cid = sanitizeLocalId(symName, "npc");
      if(!seenIds.insert(cid).second)
        continue;
      ctx.exportedNpcs.insert(cid);

      std::string displayName = symName;
      uint32_t guild = 1;
      int32_t level = 1;
      int32_t fightTactic = 0;
      std::map<std::string, int32_t> attrs{
        {"hp", 100}, {"hp_max", 100}, {"mana", 50}, {"mana_max", 50}, {"str", 15}, {"dex", 15}
        };
      std::map<std::string, int32_t> protections;
      std::vector<std::string> equipment;
      std::vector<std::pair<std::string, uint32_t>> inventory;

      if(auto it = npcLib.npcs.find(symName); it != npcLib.npcs.end()) {
        const std::string symUpper = upperAscii(symName);
        for(const auto& step : it->second.steps) {
          if(const auto* f = std::get_if<NpcDefinitions::Field>(&step)) {
            if(f->binding == "C_NPC.NAME" && f->value.kind == NpcDefinitions::Value::Kind::String && !f->value.text.empty())
              displayName = f->value.text;
            else if(f->binding == "C_NPC.GUILD" && f->value.kind == NpcDefinitions::Value::Kind::Int && f->value.integer >= 0)
              guild = uint32_t(f->value.integer);
            else if(f->binding == "C_NPC.LEVEL" && f->value.kind == NpcDefinitions::Value::Kind::Int)
              level = std::max(1, f->value.integer);
            else if(f->binding == "C_NPC.FIGHT_TACTIC" && f->value.kind == NpcDefinitions::Value::Kind::Int)
              fightTactic = f->value.integer;
            else if(f->binding == "C_NPC.ATTRIBUTE" && f->value.kind == NpcDefinitions::Value::Kind::Int) {
              if(f->index == 0) attrs["hp"] = f->value.integer;
              else if(f->index == 1) attrs["hp_max"] = f->value.integer;
              else if(f->index == 2) attrs["mana"] = f->value.integer;
              else if(f->index == 3) attrs["mana_max"] = f->value.integer;
              else if(f->index == 4) attrs["str"] = f->value.integer;
              else if(f->index == 5) attrs["dex"] = f->value.integer;
              }
            else if(f->binding == "C_NPC.PROTECTION" && f->value.kind == NpcDefinitions::Value::Kind::Int) {
              static constexpr const char* kProt[daedalus::DamageType::NUM] = {
                "barrier", "blunt", "edge", "fire", "fly", "magic", "point", "fall"
                };
              if(f->index < daedalus::DamageType::NUM && f->value.integer != 0)
                protections[kProt[f->index]] = f->value.integer;
              }
            } else if(const auto* call = std::get_if<NpcDefinitions::Call>(&step)) {
            const bool isTargetSelf =
                !call->args.empty() &&
                (call->args[0].kind == NpcDefinitions::Value::Kind::Self ||
                 (call->args[0].kind == NpcDefinitions::Value::Kind::Symbol &&
                  upperAscii(call->args[0].text) == symUpper));
            if(isTargetSelf && call->function == "EQUIPITEM" && call->args.size() >= 2 &&
               call->args[1].kind == NpcDefinitions::Value::Kind::Symbol) {
              const std::string itemCid = canonicalItemOf(ctx, call->args[1].text);
              if(ctx.exportedItems.contains(itemCid))
                equipment.push_back(itemCid);
              } else if(isTargetSelf && call->function == "CREATEINVITEM" && call->args.size() >= 2 &&
                        call->args[1].kind == NpcDefinitions::Value::Kind::Symbol) {
              const std::string itemCid = canonicalItemOf(ctx, call->args[1].text);
              if(ctx.exportedItems.contains(itemCid))
                inventory.emplace_back(itemCid, 1u);
              } else if(isTargetSelf && call->function == "CREATEINVITEMS" && call->args.size() >= 3 &&
                        call->args[1].kind == NpcDefinitions::Value::Kind::Symbol &&
                        call->args[2].kind == NpcDefinitions::Value::Kind::Int &&
                        call->args[2].integer > 0) {
              const std::string itemCid = canonicalItemOf(ctx, call->args[1].text);
              if(ctx.exportedItems.contains(itemCid))
                inventory.emplace_back(itemCid, uint32_t(call->args[2].integer));
              }
            }
          }
        }

      Json obj(rapidjson::kObjectType);
      addStr(obj, "id", cid, a);
      obj.AddMember("runtime_id", symId, a);
      addStr(obj, "name", displayName, a);
      obj.AddMember("guild", guild, a);
      obj.AddMember("level", level, a);
      obj.AddMember("fight_tactic", fightTactic, a);
      obj.AddMember("is_monster", guild >= 16u, a);

      Json attrsObj(rapidjson::kObjectType);
      for(const auto& [k, v] : attrs)
        attrsObj.AddMember(Json(k.c_str(), a), Json(v), a);
      obj.AddMember("attrs", std::move(attrsObj), a);

      if(!protections.empty()) {
        Json protObj(rapidjson::kObjectType);
        for(const auto& [k, v] : protections)
          protObj.AddMember(Json(k.c_str(), a), Json(v), a);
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

void exportSpells(const fs::path& out, StockContext& ctx) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  const fs::path gameplayPath = out / "definitions" / ctx.sha / "gameplay.json";
  if(ctx.script && fs::is_regular_file(gameplayPath)) {
    const auto gameplay = DefinitionJson::read(gameplayPath);
    if(gameplay.HasMember("instances") && gameplay["instances"].IsObject()) {
      std::unordered_set<std::string> seenIds;
      std::set<int32_t> usedRuntimeIds;
      int32_t nextFallbackId = -1;

      std::vector<std::string> spellNames;
      for(auto it = gameplay["instances"].MemberBegin(); it != gameplay["instances"].MemberEnd(); ++it) {
        const std::string name(it->name.GetString(), it->name.GetStringLength());
        if(name.starts_with("SPELL_"))
          spellNames.push_back(name);
        }
      std::sort(spellNames.begin(), spellNames.end());

      for(const auto& name : spellNames) {
        const auto& row = gameplay["instances"][name.c_str()];
        if(!row.IsObject())
          continue;
        const std::string cid = sanitizeLocalId(name, "spell");
        if(!seenIds.insert(cid).second)
          continue;

        int32_t runtimeId = 0;
        bool hasUniqueId = false;
        const std::string splConstName = "SPL_" + name.substr(6);
        if(const auto* sym = ctx.script->find_symbol_by_name(splConstName);
           sym != nullptr && sym->is_const() && sym->type() == daedalus::DaedalusDataType::INT && sym->count() >= 1) {
          const int32_t val = sym->get_int(0);
          if(usedRuntimeIds.insert(val).second) {
            runtimeId = val;
            hasUniqueId = true;
            }
          }
        if(!hasUniqueId) {
          while(!usedRuntimeIds.insert(nextFallbackId).second)
            --nextFallbackId;
          runtimeId = nextFallbackId--;
          }

        auto intField = [&](const char* key, int32_t def = 0) -> int32_t {
          auto it = row.FindMember(key);
          if(it != row.MemberEnd() && it->value.IsArray() && !it->value.Empty() && it->value[0].IsInt())
            return it->value[0].GetInt();
          return def;
          };

        Json obj(rapidjson::kObjectType);
        addStr(obj, "id", cid, a);
        obj.AddMember("runtime_id", runtimeId, a);
        addStr(obj, "name", name.substr(6), a);
        obj.AddMember("damage", intField("C_SPELL.DAMAGE_PER_LEVEL", 25), a);
        addStr(obj, "damage_type", "magic", a);
        const int32_t range = intField("C_SPELL.TARGETCOLLECTRANGE", 1500);
        if(range > 0)
          obj.AddMember("range", double(range), a);
        arr.PushBack(std::move(obj), a);
        }
      }
    }

  doc.AddMember("spells", std::move(arr), a);
  writeJsonCompact(out / "data" / "spells.json", doc);
  }

void exportQuests(const fs::path& out, StockContext& ctx) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  if(ctx.script && ctx.profile != nullptr) {
    std::unordered_set<std::string> seenIds;
    std::set<std::string> topicSymbols;

    if(fs::is_regular_file(QuestClosureData::section(out, ctx.sha))) {
      const auto groups = QuestClosureData::read(out, ctx.sha);
      for(const auto& grp : groups) {
        for(const auto& row : grp.rows) {
          if(const auto* sym = ctx.script->find_symbol_by_index(row.topic))
            topicSymbols.insert(sym->name());
          }
        if(grp.guildRule) {
          if(const auto* sym = ctx.script->find_symbol_by_index(grp.guildRule->topic))
            topicSymbols.insert(sym->name());
          }
        }
      }

    for(const auto& sym : ctx.script->symbols()) {
      if(!sym.is_member() && !sym.is_generated() && sym.count() == 1 &&
         sym.type() == daedalus::DaedalusDataType::STRING && sym.name().starts_with("TOPIC_")) {
        topicSymbols.insert(sym.name());
        }
      }

    for(const auto& symName : topicSymbols) {
      const std::string cid = sanitizeLocalId(symName, "quest");
      if(!seenIds.insert(cid).second)
        continue;
      std::string title = symName;
      if(const auto* sym = ctx.script->find_symbol_by_name(symName);
         sym != nullptr && sym->type() == daedalus::DaedalusDataType::STRING && sym->count() >= 1) {
        const std::string decoded = GothicText::fromLegacy(ctx.profile->textEncoding, sym->get_string(0));
        if(!decoded.empty())
          title = decoded;
        }
      Json obj(rapidjson::kObjectType);
      addStr(obj, "id", cid, a);
      addStr(obj, "title", title, a);
      addStr(obj, "section", "mission", a);
      arr.PushBack(std::move(obj), a);
      }
    }

  doc.AddMember("quests", std::move(arr), a);
  writeJsonCompact(out / "data" / "quests.json", doc);
  }

void exportDialogs(const fs::path& out, StockContext& ctx) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  if(ctx.script) {
    if(const auto rows = DialogInfoData::load(out, ctx.sha)) {
      std::unordered_set<std::string> seenIds;
      for(const auto& [dlgIdx, writes] : *rows) {
        auto dlgIt = ctx.dialogByIdx.find(dlgIdx);
        const std::string dlgSym = (dlgIt != ctx.dialogByIdx.end()) ? dlgIt->second : ("C_INFO_" + std::to_string(dlgIdx));
        const std::string cid = makeUniqueCanonicalId(dlgSym, seenIds, "dialog");

        std::string npcSym = "AMBIENT";
        std::string title = dlgSym;
        int32_t nr = 0;
        bool important = false;
        bool permanent = false;

        for(const auto& w : writes) {
          if(w.member >= DialogInfoData::memberNames.size())
            continue;
          const auto member = DialogInfoData::memberNames[w.member];
          if(member == "C_INFO.NPC") {
            if(const auto* iv = std::get_if<int32_t>(&w.value); iv != nullptr && *iv >= 0) {
              if(auto nIt = ctx.npcByIdx.find(uint32_t(*iv)); nIt != ctx.npcByIdx.end())
                npcSym = upperAscii(nIt->second);
              }
            } else if(member == "C_INFO.NR") {
            if(const auto* iv = std::get_if<int32_t>(&w.value))
              nr = *iv;
            } else if(member == "C_INFO.IMPORTANT") {
            if(const auto* iv = std::get_if<int32_t>(&w.value))
              important = (*iv != 0);
            } else if(member == "C_INFO.PERMANENT") {
            if(const auto* iv = std::get_if<int32_t>(&w.value))
              permanent = (*iv != 0);
            } else if(member == "C_INFO.DESCRIPTION") {
            if(const auto* sv = std::get_if<std::string>(&w.value); sv != nullptr && !sv->empty())
              title = *sv;
            else if(const auto* lv = std::get_if<DialogInfoData::Lesson>(&w.value); lv != nullptr && !lv->title.empty())
              title = lv->title;
            }
          }

        Json obj(rapidjson::kObjectType);
        addStr(obj, "id", cid, a);
        addStr(obj, "npc", npcSym, a);
        addStr(obj, "title", title, a);
        obj.AddMember("nr", nr, a);
        obj.AddMember("important", important, a);
        obj.AddMember("permanent", permanent, a);
        arr.PushBack(std::move(obj), a);
        }
      }
    }

  doc.AddMember("dialogs", std::move(arr), a);
  writeJsonCompact(out / "data" / "dialogs.json", doc);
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
          bObj.AddMember("requires_old_world", b.requiresOldWorld, a);
          bObj.AddMember("grants", encodeGrants(b.grants), a);
          if(b.bonus) {
            const char* cond = b.bonus->condition == TradeInventoryData::Bonus::Condition::SecretSign
                                 ? "secret_sign"
                                 : "hero_guild";
            addStr(bObj, "bonus_condition", cond, a);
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

void exportRoutines(const fs::path& out, const StockContext& ctx) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  const fs::path rtnPath = out / "definitions" / ctx.sha / "routines.json";
  if(ctx.script && fs::is_regular_file(rtnPath)) {
    const auto lib = RoutineDefinitions::read(out, ctx.sha);
    std::unordered_set<std::string> seenIds;
    for(const auto& [name, rows] : lib.routines) {
      const std::string cid = makeUniqueCanonicalId(name, seenIds, "routine");
      Json obj(rapidjson::kObjectType);
      addStr(obj, "id", cid, a);
      addStr(obj, "npc_id", cid, a);
      Json rArr(rapidjson::kArrayType);
      for(const auto& row : rows) {
        Json rObj(rapidjson::kObjectType);
        rObj.AddMember("start_hour", row.startHour, a);
        rObj.AddMember("start_minute", row.startMinute, a);
        rObj.AddMember("end_hour", row.endHour, a);
        rObj.AddMember("end_minute", row.endMinute, a);
        addStr(rObj, "state_id", row.state, a);
        addStr(rObj, "waypoint", row.waypoint, a);
        rArr.PushBack(std::move(rObj), a);
        }
      obj.AddMember("rows", std::move(rArr), a);
      arr.PushBack(std::move(obj), a);
      }
    }

  doc.AddMember("routines", std::move(arr), a);
  writeJsonCompact(out / "data" / "routines.json", doc);
  }

void exportActivities(const fs::path& out, const StockContext& ctx) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  const fs::path actPath = out / "definitions" / ctx.sha / "activities.json";
  if(ctx.script && fs::is_regular_file(actPath)) {
    const auto lib = ActivityDefinitions::read(out, ctx.sha);
    std::unordered_set<std::string> seenIds;
    for(const auto& [name, mob] : lib.activities) {
      const std::string cid = makeUniqueCanonicalId(name, seenIds, "activity");
      Json obj(rapidjson::kObjectType);
      addStr(obj, "id", cid, a);
      addStr(obj, "kind", "mob", a);
      addStr(obj, "scheme", mob.scheme, a);
      addStr(obj, "approach", mob.approach == ActivityDefinitions::Approach::Distance ? "distance" : "nearest_waypoint", a);
      obj.AddMember("approach_distance", mob.approachDistance, a);
      obj.AddMember("walk_mode", mob.walkMode, a);
      obj.AddMember("busy_body_state", mob.busyBodyState, a);
      if(mob.timer) {
        obj.AddMember("timer_seconds", mob.timer->timerSeconds, a);
        if(!mob.timer->gestures.empty()) {
          Json gArr(rapidjson::kArrayType);
          for(const auto& g : mob.timer->gestures)
            addStrRaw(gArr, g.animation, a);
          obj.AddMember("gestures", std::move(gArr), a);
          }
        }
      if(!mob.perceptions.empty())
        addStr(obj, "perceptions_hook", mob.perceptions, a);
      arr.PushBack(std::move(obj), a);
      }
    for(const auto& [name, pt] : lib.points) {
      const std::string cid = makeUniqueCanonicalId(name, seenIds, "activity");
      Json obj(rapidjson::kObjectType);
      addStr(obj, "id", cid, a);
      addStr(obj, "kind", "point", a);
      addStr(obj, "scheme", pt.point, a);
      addStr(obj, "approach", "distance", a);
      obj.AddMember("approach_distance", pt.approachDistance, a);
      obj.AddMember("walk_mode", pt.walkMode, a);
      obj.AddMember("busy_body_state", pt.enterBodyState, a);
      obj.AddMember("timer_seconds", pt.timerSeconds, a);
      if(!pt.gestures.empty()) {
        Json gArr(rapidjson::kArrayType);
        for(const auto& g : pt.gestures)
          if(!g.animation.empty())
            addStrRaw(gArr, g.animation, a);
        obj.AddMember("gestures", std::move(gArr), a);
        }
      if(!pt.perceptions.empty())
        addStr(obj, "perceptions_hook", pt.perceptions, a);
      arr.PushBack(std::move(obj), a);
      }
    }

  doc.AddMember("activities", std::move(arr), a);
  writeJsonCompact(out / "data" / "activities.json", doc);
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
  writeManifest(out);
  writeSimpleStubs(dataDir);

  StockContext ctx;
  if(fs::is_regular_file(out / "programs" / "programs.json") &&
     fs::is_regular_file(out / "outputunits" / "outputunits.json")) {
    const auto programs = ProgramData::readIndex(out / "programs");
    const auto units    = OutputUnits::readIndex(out / "outputunits");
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

  exportItems(out, ctx);
  exportFactions(out, ctx);
  exportNpcs(out, ctx);
  exportSpells(out, ctx);
  exportQuests(out, ctx);
  exportDialogs(out, ctx);
  exportTrades(out, ctx);
  exportTrophies(out, ctx);
  exportPlacements(out, ctx);
  exportRoutines(out, ctx);
  exportActivities(out, ctx);
  exportStringsAndOuAndSvm(out, ctx);
  }

} // namespace BaseGothicExport
