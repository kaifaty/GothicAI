#include "import/basegothic_effects.h"
#include "import/armorprofile.h"

#include "daedalus/classes.h"
#include "daedalus/script.h"
#include "definitionjson.h"
#include "game/definitions/nativebasecatalog.h"
#include "utils/ascii.h"
#include "utils/codepage.h"
#include "utils/utf8.h"

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fs = std::filesystem;

namespace BaseGothicEffects {
namespace {

using DefinitionJson::Json;
using Allocator = rapidjson::Document::AllocatorType;

std::string upperAscii(std::string_view s) {
  std::string out(s);
  for(char& c : out)
    c = GothicText::asciiUpper(c);
  return out;
  }

std::string lowerAscii(std::string_view s) {
  std::string out(s);
  for(char& c : out)
    c = GothicText::asciiLower(c);
  return out;
  }

std::string sanitizeUtf8(std::string_view s) {
  if(GothicText::valid(s))
    return std::string(s);
  std::string out;
  out.reserve(s.size());
  for(size_t offset = 0; offset < s.size();)
    GothicText::append(out, GothicText::next(s, offset));
  return out;
  }

std::string sanitizeLocalId(std::string_view raw, std::string_view fallbackPrefix = "entry") {
  if(raw.starts_with("base_gothic:"))
    raw.remove_prefix(12);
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

void addStr(Json& obj, const char* key, std::string_view val, Allocator& a) {
  const std::string clean = sanitizeUtf8(val);
  obj.AddMember(Json(key, a), Json(clean.data(), rapidjson::SizeType(clean.size()), a), a);
  }

void addStrRaw(Json& arr, std::string_view val, Allocator& a) {
  const std::string clean = sanitizeUtf8(val);
  arr.PushBack(Json(clean.data(), rapidjson::SizeType(clean.size()), a), a);
  }

void writeJsonCompact(const fs::path& path, const rapidjson::Document& doc) {
  fs::create_directories(path.parent_path());
  rapidjson::StringBuffer buf;
  rapidjson::Writer<rapidjson::StringBuffer> writer(buf);
  doc.Accept(writer);
  std::ofstream out(path, std::ios::binary);
  out.write(buf.GetString(), std::streamsize(buf.GetSize()));
  out.put('\n');
  }

void writeTextFile(const fs::path& path, std::string_view content) {
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary);
  out.write(content.data(), std::streamsize(content.size()));
  }

std::string escapeLuauString(std::string_view raw) {
  const std::string utf = sanitizeUtf8(raw);
  std::string out;
  out.reserve(utf.size() + 2);
  out.push_back('"');
  for(const char rawCh : utf) {
    const uint8_t c = static_cast<uint8_t>(rawCh);
    switch(c) {
      case '\\': out += "\\\\"; break;
      case '"':  out += "\\\""; break;
      case '\n': out += "\\n";  break;
      case '\r': out += "\\r";  break;
      case '\t': out += "\\t";  break;
      default:
        if(c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\x%02X", unsigned(c));
          out += buf;
          } else {
          out.push_back(rawCh);
          }
        break;
      }
    }
  out.push_back('"');
  return out;
  }

std::string itemCategoryFromFlags(uint32_t mainFlag, uint32_t flags) {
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
    return (flags & kTwoHand) != 0 ? "weapon_2h" : "weapon_1h";
    }
  if((mainFlag & kCatFf) != 0)
    return (flags & uint32_t(daedalus::ItemFlag::CROSSBOW)) != 0 ? "crossbow" : "bow";
  if((mainFlag & kCatArmor) != 0)  return "armor";
  if((mainFlag & kCatFood) != 0)   return "food";
  if((mainFlag & kCatPotion) != 0) return "potion";
  if((mainFlag & kCatRune) != 0)   return "rune";
  if((mainFlag & kCatDocs) != 0)   return "document";
  if((mainFlag & kCatMagic) != 0) {
    if((flags & uint32_t(daedalus::ItemFlag::RING)) != 0)   return "ring";
    if((flags & uint32_t(daedalus::ItemFlag::AMULET)) != 0) return "amulet";
    if((flags & uint32_t(daedalus::ItemFlag::BELT)) != 0)   return "belt";
    return "magic";
    }
  return "misc";
  }

struct CatalogLookup final {
  const daedalus::DaedalusScript*            script = nullptr;
  GothicText::Codepage                       encoding = GothicText::Codepage::Windows1251;
  std::optional<NativeBaseCatalog::Selection> catalog;

  void loadCatalog(const fs::path& outDir) {
    const fs::path catPath = NativeBaseCatalog::section(outDir);
    if(!fs::is_regular_file(catPath))
      return;
    try {
      catalog = NativeBaseCatalog::read(outDir);
    } catch(...) {
      catalog.reset();
    }
    }

  int32_t constInt(std::string_view name, int32_t def = 0) const {
    if(script != nullptr) {
      if(const auto* sym = script->find_symbol_by_name(name);
         sym != nullptr && sym->type() == daedalus::DaedalusDataType::INT && sym->count() >= 1) {
        return sym->get_int(0);
        }
      }
    if(catalog.has_value()) {
      if(const auto* c = NativeBaseCatalog::findConstant(*catalog, name)) {
        if(const auto* v = std::get_if<std::vector<int32_t>>(&c->values); v != nullptr && !v->empty())
          return v->front();
        }
      }
    return def;
    }

  std::string constStr(std::string_view name, std::string_view def = {}) const {
    if(script != nullptr) {
      if(const auto* sym = script->find_symbol_by_name(name);
         sym != nullptr && sym->type() == daedalus::DaedalusDataType::STRING && sym->count() >= 1) {
        const std::string decoded = GothicText::fromLegacy(encoding, sym->get_string(0));
        if(!decoded.empty())
          return decoded;
        }
      }
    if(catalog.has_value()) {
      if(const auto* c = NativeBaseCatalog::findConstant(*catalog, name)) {
        if(const auto* v = std::get_if<std::vector<std::string>>(&c->values); v != nullptr && !v->empty())
          return sanitizeUtf8(v->front());
        }
      for(const auto& row : catalog->initialState) {
        if(row.name == name) {
          if(const auto* v = std::get_if<std::vector<std::string>>(&row.value); v != nullptr && !v->empty() && !v->front().empty())
            return sanitizeUtf8(v->front());
          }
        }
      }
    return std::string(def);
    }

  std::vector<std::string> constStrArray(std::string_view name) const {
    std::vector<std::string> out;
    if(script != nullptr) {
      if(const auto* sym = script->find_symbol_by_name(name);
         sym != nullptr && sym->type() == daedalus::DaedalusDataType::STRING) {
        out.reserve(sym->count());
        for(uint32_t i = 0; i < sym->count(); ++i)
          out.push_back(GothicText::fromLegacy(encoding, sym->get_string(uint16_t(i))));
        return out;
        }
      }
    if(catalog.has_value()) {
      if(const auto* c = NativeBaseCatalog::findConstant(*catalog, name)) {
        if(const auto* v = std::get_if<std::vector<std::string>>(&c->values)) {
          for(const auto& s : *v)
            out.push_back(sanitizeUtf8(s));
          }
        }
      }
    return out;
    }
  };

const char* protNameForIndex(int32_t p) {
  switch(p) {
    case 0: return "barrier";
    case 1: return "blunt";
    case 2: return "edge";
    case 3: return "fire";
    case 4: return "fly";
    case 5: return "magic";
    case 6: return "point";
    case 7: return "fall";
    default: return "edge";
    }
  }

struct RestoreSpec {
  std::string_view fn;
  std::string_view stat1;
  std::string_view const1;
  int32_t          lit1 = 0;
  std::string_view stat2;
  std::string_view const2;
  int32_t          lit2 = 0;
  };

constexpr RestoreSpec kRestoreSpecs[] = {
  {"USE_SHELLFLESH",     "hp",   "HP_SHELLFLESH",     0, {},     {},                0},
  {"USERUM",             "mana", "MANA_RUM",          0, {},     {},                0},
  {"USEGROG",            "hp",   "HP_GROG",           0, {},     {},                0},
  {"USE_CHEESE",         "hp",   "HP_CHEESE",         0, {},     {},                0},
  {"USE_BACON",          "hp",   "HP_BACON",          0, {},     {},                0},
  {"USE_BREAD",          "hp",   "HP_BREAD",          0, {},     {},                0},
  {"USE_FISH",           "hp",   "HP_FISH",           0, {},     {},                0},
  {"USE_RAWMEAT",        "hp",   "HP_RAWMEAT",        0, {},     {},                0},
  {"USE_MEAT",           "hp",   "HP_MEAT",           0, {},     {},                0},
  {"USE_STEW",           "hp",   "HP_STEW",           0, {},     {},                0},
  {"USE_FISHSOUP",       "hp",   "HP_FISHSOUP",       0, {},     {},                0},
  {"USE_SAUSAGE",        "hp",   "HP_SAUSAGE",        0, {},     {},                0},
  {"USE_HONEY",          "hp",   "HP_HONEY",          0, {},     {},                0},
  {"USE_WATER",          "hp",   "HP_WATER",          0, {},     {},                0},
  {"USE_BEET",           "hp",   "HP_BEET",           0, {},     {},                0},
  {"USE_MANA_HERB_01",   "mana", "MANA_MANA_HERB_01", 0, {},     {},                0},
  {"USE_MANA_HERB_02",   "mana", "MANA_MANA_HERB_02", 0, {},     {},                0},
  {"USE_MANA_HERB_03",   "mana", "MANA_MANA_HERB_03", 0, {},     {},                0},
  {"USE_HEALTH_HERB_01", "hp",   "HP_HEALTH_HERB_01", 0, {},     {},                0},
  {"USE_HEALTH_HERB_02", "hp",   "HP_HEALTH_HERB_02", 0, {},     {},                0},
  {"USE_HEALTH_HERB_03", "hp",   "HP_HEALTH_HERB_03", 0, {},     {},                0},
  {"USE_MUSHROOM_02",    "hp",   "HP_MUSHROOM_02",    0, {},     {},                0},
  {"USE_FORESTBERRY",    "hp",   "HP_FORESTBERRY",    0, {},     {},                0},
  {"USE_PLANEBERRY",     "hp",   "HP_PLANEBERRY",     0, {},     {},                0},
  {"USE_TEMP_HERB",      "hp",   "HP_TEMP_HERB",      0, {},     {},                0},
  {"USE_PERM_HERB",      "hp",   "HP_PERM_HERB",      5, {},     {},                0},
  {"USEITPO_MANA_01",    "mana", "MANA_ESSENZ",       0, {},     {},                0},
  {"USEITPO_MANA_02",    "mana", "MANA_EXTRAKT",      0, {},     {},                0},
  {"USEITPO_MANA_03",    "mana", "MANA_ELIXIER",      0, {},     {},                0},
  {"USEITPO_HEALTH_01",  "hp",   "HP_ESSENZ",         0, {},     {},                0},
  {"USEITPO_HEALTH_02",  "hp",   "HP_EXTRAKT",        0, {},     {},                0},
  {"USEITPO_HEALTH_03",  "hp",   "HP_ELIXIER",        0, {},     {},                0},
  {"USE_SMELLYFISH",     "hp",   "HP_HERING",         0, {},     {},                0},
  {"USE_SCHAFSWURST",    "hp",   "HP_SAUSAGE",        0, {},     {},                0},
  {"USE_HEALHILDA",      "hp",   "HP_ESSENZ",         0, {},     {},                0},
  {"USE_HEALRANDOLPH",   "hp",   "HP_ESSENZ",         0, {},     {},                0},
  {"USE_BEER",           "hp",   "HP_BEER",           0, "mana", "MANA_BEER",       0},
  {"USE_BOOZE",          "hp",   "HP_BOOZE",          0, "mana", "MANA_BOOZE",      0},
  {"USE_WINE",           "hp",   "HP_WINE",           0, "mana", "MANA_WINE",       0},
  {"USE_MILK",           "hp",   "HP_MILK",           0, "mana", "MANA_MILK",       0},
  {"USE_BLUEPLANT",      "mana", "MANA_BLUEPLANT",    0, "hp",   "HP_BLUEPLANT",    0},
  {"USE_MEATBUGFLESH",   "hp",   {},                 10, {},     {},                0},
  };

struct PermAttrSpec {
  std::string_view fn;
  std::string_view stat;
  std::string_view amountConst;
  int32_t          litAmount = 0;
  std::string_view refillStat;
  };

constexpr PermAttrSpec kPermSpecs[] = {
  {"USEITPO_PERM_STR",     "str",      "STR_ELIXIER",     0, {}},
  {"USEITPO_PERM_DEX",     "dex",      "DEX_ELIXIER",     0, {}},
  {"USEITPO_PERM_HEALTH",  "hp_max",   "HPMAX_ELIXIER",   0, "hp"},
  {"USEITPO_PERM_MANA",    "mana_max", "MANAMAX_ELIXIER", 0, "mana"},
  {"USEITPO_LITTLEMANA",   "mana_max", {},                3, "mana"},
  {"USE_STRENGTH_HERB_01", "str",      {},                1, {}},
  {"USE_DEX_HERB_01",      "dex",      {},                1, {}},
  };

struct EquipChangeSpec {
  std::string_view type;        // "stat_delta" | "protection_delta"
  std::string_view stat;
  std::string_view amountConst;
  bool             directWrite = false;
  };

struct EquipStatEntry {
  std::string_view        suffix; // without EQUIP_/UNEQUIP_
  std::vector<EquipChangeSpec> equipChanges;
  std::vector<EquipChangeSpec> unequipChanges; // if empty, negate equipChanges
  };

const std::vector<EquipStatEntry>& equipStatEntries() {
  static const std::vector<EquipStatEntry> entries = {
    {"ITAM_PROT_EDGE_01", {{"protection_delta", "edge", "AM_PROTEDGE"}, {"protection_delta", "blunt", "AM_PROTEDGE"}}, {}},
    {"ITAM_PROT_FIRE_01", {{"protection_delta", "fire", "AM_PROTFIRE"}}, {}},
    {"ITAM_PROT_MAGE_01", {{"protection_delta", "magic", "AM_PROTMAGE"}}, {}},
    {"ITAM_PROT_POINT_01", {{"protection_delta", "point", "AM_PROTPOINT"}}, {}},
    {"VALUE_AM_PROTTOTAL", {
      {"protection_delta", "edge", "AM_TPROTEDGE"},
      {"protection_delta", "blunt", "AM_TPROTEDGE"},
      {"protection_delta", "point", "AM_TPROTPOINT"},
      {"protection_delta", "fire", "AM_TPROTFIRE"},
      {"protection_delta", "magic", "AM_TPROTMAGE"},
      }, {}},
    {"ITBE_ADDON_PROT_EDGE", {{"protection_delta", "edge", "BELTBONUS_PROTEDGE"}, {"protection_delta", "blunt", "BELTBONUS_PROTEDGE"}}, {}},
    {"ITBE_ADDON_PROT_EDGPOI", {{"protection_delta", "edge", "BELTBONUS_PROTEDGPOI"}, {"protection_delta", "blunt", "BELTBONUS_PROTEDGPOI"}, {"protection_delta", "point", "BELTBONUS_PROTEDGPOI"}}, {}},
    {"ITBE_ADDON_PROT_FIRE", {{"protection_delta", "fire", "BELTBONUS_PROTFIRE"}}, {}},
    {"ITBE_ADDON_PROT_MAGIC", {{"protection_delta", "magic", "BELTBONUS_PROTMAGIC"}}, {}},
    {"ITBE_ADDON_PROT_POINT", {{"protection_delta", "point", "BELTBONUS_PROTPOINT"}}, {}},
    {"ITBE_ADDON_PROT_TOTAL", {
      {"protection_delta", "edge", "BELTBONUS_PROTTOTAL"},
      {"protection_delta", "blunt", "BELTBONUS_PROTTOTAL"},
      {"protection_delta", "point", "BELTBONUS_PROTTOTAL"},
      {"protection_delta", "magic", "BELTBONUS_PROTTOTAL"},
      {"protection_delta", "fire", "BELTBONUS_PROTTOTAL"},
      }, {}},
    {"ITRI_PROT_EDGE_01", {{"protection_delta", "edge", "RI_PROTEDGE"}, {"protection_delta", "blunt", "RI_PROTEDGE"}}, {}},
    {"ITRI_PROT_EDGE_02", {{"protection_delta", "edge", "RI_PROTEDGE02"}, {"protection_delta", "blunt", "RI_PROTEDGE02"}}, {}},
    {"ITRI_PROT_FIRE_01", {{"protection_delta", "fire", "RI_PROTFIRE"}}, {}},
    {"ITRI_PROT_FIRE_02", {{"protection_delta", "fire", "RI_PROTFIRE02"}}, {}},
    {"ITRI_PROT_MAGE_01", {{"protection_delta", "magic", "RI_PROTMAGE"}}, {}},
    {"ITRI_PROT_MAGE_02", {{"protection_delta", "magic", "RI_PROTMAGE02"}}, {}},
    {"ITRI_PROT_POINT_01", {{"protection_delta", "point", "RI_PROTPOINT"}}, {}},
    {"ITRI_PROT_POINT_01_MIS", {{"protection_delta", "point", "RI_PROTPOINT"}}, {}},
    {"ITRI_PROT_POINT_02", {{"protection_delta", "point", "RI_PROTPOINT02"}}, {}},
    {"ITRI_PROT_TOTAL_01", {
      {"protection_delta", "edge", "RI_TPROTEDGE"},
      {"protection_delta", "blunt", "RI_TPROTEDGE"},
      {"protection_delta", "point", "RI_TPROTPOINT"},
      {"protection_delta", "fire", "RI_TPROTFIRE"},
      {"protection_delta", "magic", "RI_TPROTMAGE"},
      }, {}},
    {"ITRI_PROT_TOTAL_02", {
      {"protection_delta", "edge", "RI_TPROTEDGE02"},
      {"protection_delta", "blunt", "RI_TPROTEDGE02"},
      {"protection_delta", "point", "RI_TPROTPOINT02"},
      {"protection_delta", "fire", "RI_TPROTFIRE02"},
      {"protection_delta", "magic", "RI_TPROTMAGE02"},
      }, {}},
    {"VALENTINOSRING", {{"protection_delta", "edge", "RI_PROTEDGE"}, {"protection_delta", "blunt", "RI_PROTEDGE"}}, {}},
    {"ITAM_DEX_01", {{"stat_delta", "dex", "AM_DEX"}}, {}},
    {"ITAM_DEX_STRG_01", {{"stat_delta", "dex", "AM_DEXSTRG_DEX"}, {"stat_delta", "str", "AM_DEXSTRG_STRG"}}, {}},
    {"ITAM_STRG_01", {{"stat_delta", "str", "AM_STRG"}}, {}},
    {"ITBE_ADDON_DEX_10", {{"stat_delta", "dex", "BELTBONUS_DEX02"}}, {}},
    {"ITBE_ADDON_DEX_5", {{"stat_delta", "dex", "BELTBONUS_DEX01"}}, {}},
    {"ITBE_ADDON_STR_10", {{"stat_delta", "str", "BELTBONUS_STR02"}}, {}},
    {"ITBE_ADDON_STR_5", {{"stat_delta", "str", "BELTBONUS_STR01"}}, {}},
    {"ITRI_DEX_01", {{"stat_delta", "dex", "RI_DEX"}}, {}},
    {"ITRI_DEX_02", {{"stat_delta", "dex", "RI_DEX02"}}, {}},
    {"ITRI_DEX_STRG_01", {{"stat_delta", "str", "RI_DEXSTRG_STRG"}, {"stat_delta", "dex", "RI_DEXSTRG_DEX"}}, {}},
    {"ITRI_STR_01", {{"stat_delta", "str", "RI_STRG"}}, {}},
    {"ITRI_STR_02", {{"stat_delta", "str", "RI_STRG02"}}, {}},
    {"ITAM_ADDON_FRANCO", {
      {"stat_delta", "str", "STR_FRANCO"},
      {"stat_delta", "dex", "DEX_FRANCO"},
      {"stat_delta", "hp_max", "HP_ITAM_ADDON_FRANCO"},
      {"stat_delta", "hp", "HP_ITAM_ADDON_FRANCO", true},
      }, {}},
    {"ITAM_HP_01", {{"stat_delta", "hp_max", "AM_HP"}, {"stat_delta", "hp", "AM_HP", true}}, {}},
    {"ITAM_MANA_01", {{"stat_delta", "mana_max", "AM_MANA"}, {"stat_delta", "mana", "AM_MANA", true}}, {}},
    {"ITAM_MANA_ANGAR", {{"stat_delta", "mana_max", "AM_MANA"}, {"stat_delta", "mana", "AM_MANA", true}}, {}},
    {"ITRI_HP_01", {{"stat_delta", "hp_max", "RI_HP"}, {"stat_delta", "hp", "RI_HP", true}}, {}},
    {"ITRI_HP_02", {{"stat_delta", "hp_max", "RI_HP02"}, {"stat_delta", "hp", "RI_HP02", true}}, {}},
    {"ITRI_MANA_01", {{"stat_delta", "mana_max", "RI_MANA"}, {"stat_delta", "mana", "RI_MANA", true}}, {}},
    {"ITRI_MANA_02", {{"stat_delta", "mana_max", "RI_MANA02"}, {"stat_delta", "mana", "RI_MANA02", true}}, {}},
    {"ITRI_TENGRON", {{"stat_delta", "hp_max", "RI_HP"}, {"stat_delta", "hp", "RI_HP", true}}, {}},
    {"ITAM_HP_MANA_01", {
      {"stat_delta", "hp", "AM_HPMANA_HP", true},
      {"stat_delta", "hp_max", "AM_HPMANA_HP"},
      {"stat_delta", "mana", "AM_HPMANA_MANA", true},
      {"stat_delta", "mana_max", "AM_HPMANA_MANA"},
      }, {}},
    {"ITRI_HP_MANA_01", {
      {"stat_delta", "mana", "RI_HPMANA_MANA", true},
      {"stat_delta", "mana_max", "RI_HPMANA_MANA"},
      {"stat_delta", "hp", "RI_HPMANA_HP", true},
      {"stat_delta", "hp_max", "RI_HPMANA_HP"},
      }, {
      {"stat_delta", "mana_max", "RI_HPMANA_MANA"},
      {"stat_delta", "hp_max", "RI_HPMANA_HP"},
      {"stat_delta", "hp", "RI_HPMANA_HP", true},
      {"stat_delta", "mana", "RI_HPMANA_HP", true}, // stock G2 quirk: subtracts HP bonus from mana
      }},
    };
  return entries;
  }

struct ArmorSetPiece {
  std::string_view item;
  std::string_view role; // "armor" | "belt"
  std::string_view setId;
  std::string_view armorFlag;
  std::string_view beltFlag;
  };

constexpr ArmorSetPiece kArmorSetPieces[] = {
  {"ITAR_MIL_L",            "armor", "mil",     "MILARMOR_EQUIPPED",     "MIL01_EQUIPPED"},
  {"ITAR_MIL_M",            "armor", "mil",     "MILARMOR_EQUIPPED",     "MIL01_EQUIPPED"},
  {"ITBE_ADDON_MIL_01",     "belt",  "mil",     "MILARMOR_EQUIPPED",     "MIL01_EQUIPPED"},
  {"ITAR_SLD_L",            "armor", "sld",     "SLDARMOR_EQUIPPED",     "SLD01_EQUIPPED"},
  {"ITAR_SLD_M",            "armor", "sld",     "SLDARMOR_EQUIPPED",     "SLD01_EQUIPPED"},
  {"ITAR_SLD_H",            "armor", "sld",     "SLDARMOR_EQUIPPED",     "SLD01_EQUIPPED"},
  {"ITBE_ADDON_SLD_01",     "belt",  "sld",     "SLDARMOR_EQUIPPED",     "SLD01_EQUIPPED"},
  {"ITAR_DJG_CRAWLER",      "armor", "mc",      "MCARMOR_EQUIPPED",      "MC_EQUIPPED"},
  {"ITBE_ADDON_MC",         "belt",  "mc",      "MCARMOR_EQUIPPED",      "MC_EQUIPPED"},
  {"ITAR_NOV_L",            "armor", "nov",     "NOVARMOR_EQUIPPED",     "NOV01_EQUIPPED"},
  {"ITBE_ADDON_NOV_01",     "belt",  "nov",     "NOVARMOR_EQUIPPED",     "NOV01_EQUIPPED"},
  {"ITAR_KDF_L",            "armor", "kdf",     "KDFARMOR_EQUIPPED",     "KDF01_EQUIPPED"},
  {"ITAR_KDF_H",            "armor", "kdf",     "KDFARMOR_EQUIPPED",     "KDF01_EQUIPPED"},
  {"ITBE_ADDON_KDF_01",     "belt",  "kdf",     "KDFARMOR_EQUIPPED",     "KDF01_EQUIPPED"},
  {"ITAR_LEATHER_L",        "armor", "leather", "LEATHERARMOR_EQUIPPED", "LEATHER01_EQUIPPED"},
  {"ITBE_ADDON_LEATHER_01", "belt",  "leather", "LEATHERARMOR_EQUIPPED", "LEATHER01_EQUIPPED"},
  };

struct ArtifactSetPiece {
  std::string_view item;
  std::string_view setId;
  std::string_view prefix;
  std::string_view pieceRole; // "amulet" | "ring_1" | "ring_2"
  std::string_view bonusStat;
  std::string_view vfxFallback;
  std::string_view sfxFallback;
  };

constexpr ArtifactSetPiece kArtifactSetPieces[] = {
  {"ITAM_ADDON_HEALTH",    "adanos_health", "HP",  "amulet", "hp_max", "spellFX_Heal", "SFX_HealObsession"},
  {"ITRI_ADDON_HEALTH_01", "adanos_health", "HP",  "ring_1", "hp_max", "spellFX_Heal", "SFX_HealObsession"},
  {"ITRI_ADDON_HEALTH_02", "adanos_health", "HP",  "ring_2", "hp_max", "spellFX_Heal", "SFX_HealObsession"},
  {"ITAM_ADDON_MANA",      "adanos_mana",   "MA",  "amulet", "mana_max", "spellFX_LightStar_Blue", "SFX_HealObsession"},
  {"ITRI_ADDON_MANA_01",   "adanos_mana",   "MA",  "ring_1", "mana_max", "spellFX_LightStar_Blue", "SFX_HealObsession"},
  {"ITRI_ADDON_MANA_02",   "adanos_mana",   "MA",  "ring_2", "mana_max", "spellFX_LightStar_Blue", "SFX_HealObsession"},
  {"ITAM_ADDON_STR",       "adanos_str",    "STR", "amulet", "edge_blunt", "spellFX_Fear", "MFX_FEAR_CAST"},
  {"ITRI_ADDON_STR_01",    "adanos_str",    "STR", "ring_1", "edge_blunt", "spellFX_Fear", "MFX_FEAR_CAST"},
  {"ITRI_ADDON_STR_02",    "adanos_str",    "STR", "ring_2", "edge_blunt", "spellFX_Fear", "MFX_FEAR_CAST"},
  };

std::optional<std::pair<std::string_view, int32_t>> parseFightSkillCb(std::string_view fn, const CatalogLookup& cat) {
  bool equip = false;
  std::string_view suffix;
  if(fn.starts_with("EQUIP_")) {
    equip = true;
    suffix = fn.substr(6);
    } else if(fn.starts_with("UNEQUIP_")) {
    equip = false;
    suffix = fn.substr(8);
    } else {
    return std::nullopt;
    }

  if(suffix == "ALRIKSSWORD" || suffix == "MORGANSRING")
    return std::make_pair(std::string_view("1h"), equip ? 10 : -10);
  if(suffix.starts_with("1H_") || suffix.starts_with("2H_")) {
    const std::string_view talent = suffix.starts_with("1H_") ? "1h" : "2h";
    const std::string constName = "WAFFENBONUS_" + std::string(suffix.substr(3));
    const int32_t bonus = cat.constInt(constName, 0);
    if(bonus != 0)
      return std::make_pair(talent, equip ? bonus : -bonus);
    }
  return std::nullopt;
  }

bool isScriptedEquipCallback(std::string_view fn) {
  return fn == "EQUIP_INNOSEYE" || fn == "UNEQUIP_INNOSEYE" ||
         fn == "EQUIP_ITMI_INNOSEYE_DISCHARGED_MIS" ||
         fn == "EQUIP_ITMI_INNOSEYE_BROKEN_MIS" ||
         fn == "EQUIP_ITAM_AMULETTOFDEATH_MIS" || fn == "UNEQUIP_ITAM_AMULETTOFDEATH_MIS" ||
         fn == "EQUIP_ITRI_RANGER_ADDON" || fn == "UNEQUIP_ITRI_RANGER_ADDON" ||
         fn == "EQUIP_ORCELITERING" || fn == "UNEQUIP_ORCELITERING" ||
         fn == "EQUIP_ZAUBERSTAB" || fn == "UNEQUIP_ZAUBERSTAB" ||
         fn == "EQUIP_WISPDETECTOR" || fn == "UNEQUIP_WISPDETECTOR";
  }

std::string resolveDocumentString(const rapidjson::Value& v, bool legacy) {
  if(!v.IsString())
    return {};
  return legacy ? GothicText::fromWindows1251(DefinitionJson::bytes(v))
                : DefinitionJson::string(v);
  }

void appendJsonEquipEffect(Json& arr, std::string_view type, std::string_view stat, int32_t amount,
                           bool playerOnly, bool directWrite, Allocator& a) {
  Json e(rapidjson::kObjectType);
  addStr(e, "type", type, a);
  addStr(e, "stat", stat, a);
  e.AddMember("amount", amount, a);
  if(playerOnly)
    e.AddMember("player_only", true, a);
  if(directWrite)
    e.AddMember("direct_write", true, a);
  arr.PushBack(std::move(e), a);
  }

struct SpellTemplateMap final {
  int32_t          id = 0;
  std::string_view splConst;
  std::string_view tagOverride;
  std::string_view templateName;
  std::string_view costConst;
  bool             isCharge = false;
  std::string_view paymentMode = "scroll_or_rune";
  std::string_view preCastMode = "none";
  std::string_view effectKind = "damage";
  std::string_view healConst;
  std::string_view heroSummon;
  std::string_view npcSummon;
  uint32_t         summonCount = 1;
  uint32_t         summonLifeMs = 500000;
  std::string_view summonOrder = "after";
  std::string_view transformNpc;
  std::string_view tpWorld;
  std::string_view tpWaypoint;
  std::string_view lightPreset;
  std::string_view victimStatus;
  std::string_view onManaScript;
  std::string_view onExecScript;
  };

constexpr SpellTemplateMap kStockSpellTable[] = {
  {0,  "SPL_PALLIGHT",           "PalLight",           "SPELL_PALLIGHT",           "SPL_COST_PALLIGHT",           false, "scroll_or_rune", "none", "light", {}, {}, {}, 1, 500000, "after", {}, {}, {}, "PalLight", {}, {}, "SPELL_CAST_PALLIGHT"},
  {1,  "SPL_PALLIGHTHEAL",       "PalLightHeal",       "SPELL_PALHEAL",            "SPL_COST_PALLIGHTHEAL",       false, "scroll_or_rune", "none", "heal", "SPL_HEAL_PALLIGHTHEAL", {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, "SPELL_CAST_PALHEAL"},
  {2,  "SPL_PALHOLYBOLT",        "PalHolyBolt",        "SPELL_PALHOLYBOLT",        "SPL_COST_PALHOLYBOLT",        false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {3,  "SPL_PALMEDIUMHEAL",      "PalMediumHeal",      "SPELL_PALHEAL",            "SPL_COST_PALMEDIUMHEAL",      false, "scroll_or_rune", "none", "heal", "SPL_HEAL_PALMEDIUMHEAL", {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, "SPELL_CAST_PALHEAL"},
  {4,  "SPL_PALREPELEVIL",       "PalRepelEvil",       "SPELL_PALREPELEVIL",       "SPL_COST_PALREPELEVIL",       false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {5,  "SPL_PALFULLHEAL",        "PalFullHeal",        "SPELL_PALHEAL",            "SPL_COST_PALFULLHEAL",        false, "scroll_or_rune", "none", "heal", "SPL_HEAL_PALFULLHEAL", {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, "SPELL_CAST_PALHEAL"},
  {6,  "SPL_PALDESTROYEVIL",     "PalDestroyEvil",     "SPELL_PALDESTROYEVIL",     "SPL_COST_PALDESTROYEVIL",     false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {7,  "SPL_PALTELEPORTSECRET",  "PalTeleportSecret",  "SPELL_TELEPORT",           "SPL_COST_TELEPORT",           false, "scroll_or_rune", "none", "teleport", {}, {}, {}, 1, 500000, "after", {}, "NEWWORLD_ZEN", "NW_PAL_SECRETCHAMBER", {}, {}, "SPELL_LOGIC_PALTELEPORTSECRET", "SPELL_CAST_PALTELEPORTSECRET"},
  {8,  "SPL_TELEPORTSEAPORT",    "TeleportSeaport",    "SPELL_TELEPORT",           "SPL_COST_TELEPORT",           false, "scroll_or_rune", "none", "teleport", {}, {}, {}, 1, 500000, "after", {}, "NEWWORLD_ZEN", "HAFEN", {}, {}, "SPELL_LOGIC_TELEPORTSEAPORT", "SPELL_CAST_TELEPORTSEAPORT"},
  {9,  "SPL_TELEPORTMONASTERY",  "TeleportMonastery",  "SPELL_TELEPORT",           "SPL_COST_TELEPORT",           false, "scroll_or_rune", "none", "teleport", {}, {}, {}, 1, 500000, "after", {}, "NEWWORLD_ZEN", "KLOSTER", {}, {}, "SPELL_LOGIC_TELEPORTMONASTERY", "SPELL_CAST_TELEPORTMONASTERY"},
  {10, "SPL_TELEPORTFARM",       "TeleportFarm",       "SPELL_TELEPORT",           "SPL_COST_TELEPORT",           false, "scroll_or_rune", "none", "teleport", {}, {}, {}, 1, 500000, "after", {}, "NEWWORLD_ZEN", "BIGFARM", {}, {}, "SPELL_LOGIC_TELEPORTFARM", "SPELL_CAST_TELEPORTFARM"},
  {11, "SPL_TELEPORTXARDAS",     "TeleportXardas",     "SPELL_TELEPORT",           "SPL_COST_TELEPORT",           false, "scroll_or_rune", "none", "teleport", {}, {}, {}, 1, 500000, "after", {}, "NEWWORLD_ZEN", "XARDAS", {}, {}, "SPELL_LOGIC_TELEPORTXARDAS", "SPELL_CAST_TELEPORTXARDAS"},
  {12, "SPL_TELEPORTPASSNW",     "TeleportPassNW",     "SPELL_TELEPORT",           "SPL_COST_TELEPORT",           false, "scroll_or_rune", "none", "teleport", {}, {}, {}, 1, 500000, "after", {}, "NEWWORLD_ZEN", "LEVELCHANGE", {}, {}, "SPELL_LOGIC_TELEPORTPASSNW", "SPELL_CAST_TELEPORTPASSNW"},
  {13, "SPL_TELEPORTPASSOW",     "TeleportPassOW",     "SPELL_TELEPORT",           "SPL_COST_TELEPORT",           false, "scroll_or_rune", "none", "teleport", {}, {}, {}, 1, 500000, "after", {}, "OLDWORLD_ZEN", "SPAWN_MOLERAT02_SPAWN01", {}, {}, "SPELL_LOGIC_TELEPORTPASSOW", "SPELL_CAST_TELEPORTPASSOW"},
  {14, "SPL_TELEPORTOC",         "TeleportOC",         "SPELL_TELEPORT",           "SPL_COST_TELEPORT",           false, "scroll_or_rune", "none", "teleport", {}, {}, {}, 1, 500000, "after", {}, "OLDWORLD_ZEN", "OC_MAGE_CENTER", {}, {}, "SPELL_LOGIC_TELEPORTOC", "SPELL_CAST_TELEPORTOC"},
  {15, "SPL_TELEPORTOWDEMONTOWER","TeleportOWDemonTower","SPELL_TELEPORT",         "SPL_COST_TELEPORT",           false, "scroll_or_rune", "none", "teleport", {}, {}, {}, 1, 500000, "after", {}, "OLDWORLD_ZEN", "DT_E3_03", {}, {}, "SPELL_LOGIC_TELEPORTOWDEMONTOWER", "SPELL_CAST_TELEPORTOWDEMONTOWER"},
  {16, "SPL_TELEPORTTAVERNE",    "TeleportTaverne",    "SPELL_TELEPORT",           "SPL_COST_TELEPORT",           false, "scroll_or_rune", "none", "teleport", {}, {}, {}, 1, 500000, "after", {}, "NEWWORLD_ZEN", "NW_TAVERNE_04", {}, {}, "SPELL_LOGIC_TELEPORTTAVERNE", "SPELL_CAST_TELEPORTTAVERNE"},
  {17, "SPL_TELEPORT_3",         "Teleport_3",         "SPELL_TELEPORT",           "SPL_COST_TELEPORT",           false, "scroll_or_rune", "none", "teleport", {}, {}, {}, 1, 500000, "after", {}, "ADDONWORLD_ZEN", "ADW_PORTAL_TEMPEL", {}, {}, "SPELL_LOGIC_TELEPORT_3", "SPELL_CAST_TELEPORT_3"},
  {18, "SPL_LIGHT",              "Light",              "SPELL_LIGHT",              "SPL_COST_LIGHT",              false, "scroll_or_rune", "none", "light", {}, {}, {}, 1, 500000, "after", {}, {}, {}, "Light", {}, {}, "SPELL_CAST_LIGHT"},
  {19, "SPL_FIREBOLT",           "Firebolt",           "SPELL_FIREBOLT",           "SPL_COST_FIREBOLT",           false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, "base_gothic:magic_burn", {}, {}},
  {20, "SPL_ICEBOLT",            "Icebolt",            "SPELL_ICEBOLT",            "SPL_COST_ICEBOLT",            false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {21, "SPL_LIGHTHEAL",          "LightHeal",          "SPELL_HEAL",               "SPL_COST_LIGHTHEAL",          false, "scroll_or_rune", "none", "heal", "SPL_HEAL_LIGHTHEAL", {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, "SPELL_CAST_HEAL"},
  {22, "SPL_SUMMONGOBLINSKELETON","SumGobSkel",        "SPELL_SUMMONGOBLINSKELETON","SPL_COST_SUMMONGOBLINSKELETON",false,"scroll_or_rune","none","summon", {}, "SUMMONED_GOBBO_SKELETON", "GOBBO_SKELETON", 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {23, "SPL_INSTANTFIREBALL",    "InstantFireball",    "SPELL_INSTANTFIREBALL",    "SPL_COST_INSTANTFIREBALL",    false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, "base_gothic:magic_burn", {}, {}},
  {24, "SPL_ZAP",                "Zap",                "SPELL_ZAP",                "SPL_COST_ZAP",                false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {25, "SPL_SUMMONWOLF",         "SumWolf",            "SPELL_SUMMONWOLF",         "SPL_COST_SUMMONWOLF",         false, "scroll_or_rune", "none", "summon", {}, "SUMMONED_WOLF", "WOLF", 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {26, "SPL_WINDFIST",           "WindFist",           "SPELL_WINDFIST",           "STEP_WINDFIST",               true,  "charge_step",    "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, "SPELL_LOGIC_WINDFIST", "SPELL_CAST_WINDFIST"},
  {27, "SPL_SLEEP",              "Sleep",              "SPELL_SLEEP",              "SPL_COST_SLEEP",              false, "scroll_or_rune", "sleep_prepay_state", "status", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, "base_gothic:magic_sleep", "SPELL_LOGIC_SLEEP", "SPELL_CAST_SLEEP"},
  {28, "SPL_MEDIUMHEAL",         "MediumHeal",         "SPELL_HEAL",               "SPL_COST_MEDIUMHEAL",         false, "scroll_or_rune", "none", "heal", "SPL_HEAL_MEDIUMHEAL", {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, "SPELL_CAST_HEAL"},
  {29, "SPL_LIGHTNINGFLASH",     "LightningFlash",     "SPELL_LIGHTNINGFLASH",     "SPL_COST_LIGHTNINGFLASH",     false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {30, "SPL_CHARGEFIREBALL",     "ChargeFireball",     "SPELL_CHARGEFIREBALL",     "STEP_CHARGEFIREBALL",         true,  "charge_step",    "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, "base_gothic:magic_burn", "SPELL_LOGIC_CHARGEFIREBALL", "SPELL_CAST_CHARGEFIREBALL"},
  {31, "SPL_SUMMONSKELETON",     "SumSkel",            "SPELL_SUMMONSKELETON",     "SPL_COST_SUMMONSKELETON",     false, "scroll_or_rune", "none", "summon", {}, "SUMMONED_SKELETON", "SKELETON", 1, 500000, "before", {}, {}, {}, {}, {}, {}, {}},
  {32, "SPL_FEAR",               "Fear",               "SPELL_FEAR",               "SPL_COST_FEAR",               false, "scroll_or_rune", "none", "fear",   {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, "base_gothic:magic_flee", {}, "SPELL_CAST_FEAR"},
  {33, "SPL_ICECUBE",            "IceCube",            "SPELL_ICECUBE",            "SPL_COST_ICECUBE",            false, "scroll_or_rune", "none", "status", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, "base_gothic:magic_freeze", {}, {}},
  {34, "SPL_CHARGEZAP",          "ThunderBall",        "SPELL_CHARGEZAP",          "STEP_CHARGEZAP",              true,  "charge_step",    "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, "SPELL_LOGIC_CHARGEZAP", "SPELL_CAST_CHARGEZAP"},
  {35, "SPL_SUMMONGOLEM",        "SumGol",             "SPELL_SUMMONGOLEM",        "SPL_COST_SUMMONGOLEM",        false, "scroll_or_rune", "none", "summon", {}, "SUMMONED_GOLEM", "STONEGOLEM", 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {36, "SPL_DESTROYUNDEAD",      "HarmUndead",         "SPELL_DESTROYUNDEAD",      "SPL_COST_DESTROYUNDEAD",      false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {37, "SPL_PYROKINESIS",        "Pyrokinesis",        "SPELL_PYROKINESIS",        "STEP_FIRESTORM",              true,  "charge_step",    "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, "base_gothic:magic_burn", "SPELL_LOGIC_PYROKINESIS", "SPELL_CAST_PYROKINESIS"},
  {38, "SPL_FIRESTORM",          "Firestorm",          "SPELL_FIRESTORM",          "SPL_COST_INSTANTFIRESTORM",   false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, "base_gothic:magic_burn", {}, {}},
  {39, "SPL_ICEWAVE",            "IceWave",            "SPELL_ICEWAVE",            "SPL_COST_ICEWAVE",            false, "scroll_or_rune", "none", "status", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, "base_gothic:magic_freeze", {}, {}},
  {40, "SPL_SUMMONDEMON",        "SumDemon",           "SPELL_SUMMONDEMON",        "SPL_COST_SUMMONDEMON",        false, "scroll_or_rune", "none", "summon", {}, "SUMMONED_DEMON", "DEMON", 1, 1000000, "after", {}, {}, {}, {}, {}, {}, {}},
  {41, "SPL_FULLHEAL",           "FullHeal",           "SPELL_HEAL",               "SPL_COST_FULLHEAL",           false, "scroll_or_rune", "none", "heal", "SPL_HEAL_FULLHEAL", {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, "SPELL_CAST_HEAL"},
  {42, "SPL_FIRERAIN",           "FireRain",           "SPELL_FIRERAIN",           "SPL_COST_FIRERAIN",           false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, "base_gothic:magic_burn", {}, {}},
  {43, "SPL_BREATHOFDEATH",      "BreathOfDeath",      "SPELL_BREATHOFDEATH",      "SPL_COST_BREATHOFDEATH",      false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {44, "SPL_MASSDEATH",          "MassDeath",          "SPELL_MASSDEATH",          "SPL_COST_MASSDEATH",          false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {45, "SPL_ARMYOFDARKNESS",     "ArmyOfDarkness",     "SPELL_ARMYOFDARKNESS",     "SPL_COST_ARMYOFDARKNESS",     false, "scroll_or_rune", "none", "summon", {}, "SUMMONED_SKELETON", "SKELETON", 6, 800000, "after", {}, {}, {}, {}, {}, {}, {}},
  {46, "SPL_SHRINK",             "Shrink",             "SPELL_SHRINK",             "SPL_COST_SHRINK",             false, "scroll_or_rune", "none", "shrink", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, "base_gothic:magic_shrink", {}, {}},
  {47, "SPL_TRFSHEEP",           "TrfSheep",           "SPELL_TRANSFORM",          "SPL_COST_TRFSHEEP",           false, "scroll_or_rune", "none", "transform", {}, {}, {}, 1, 500000, "after", "SHEEP", {}, {}, {}, {}, "SPELL_LOGIC_TRFSHEEP", "SPELL_CAST_TRFSHEEP"},
  {48, "SPL_TRFSCAVENGER",       "TrfScavenger",       "SPELL_TRANSFORM",          "SPL_COST_TRFSCAVENGER",       false, "scroll_or_rune", "none", "transform", {}, {}, {}, 1, 500000, "after", "SCAVENGER", {}, {}, {}, {}, "SPELL_LOGIC_TRFSCAVENGER", "SPELL_CAST_TRFSCAVENGER"},
  {49, "SPL_TRFGIANTRAT",        "TrfGiantRat",        "SPELL_TRANSFORM",          "SPL_COST_TRFGIANTRAT",        false, "scroll_or_rune", "none", "transform", {}, {}, {}, 1, 500000, "after", "GIANT_RAT", {}, {}, {}, {}, "SPELL_LOGIC_TRFGIANTRAT", "SPELL_CAST_TRFGIANTRAT"},
  {50, "SPL_TRFGIANTBUG",        "TrfGiantBug",        "SPELL_TRANSFORM",          "SPL_COST_TRFGIANTBUG",        false, "scroll_or_rune", "none", "transform", {}, {}, {}, 1, 500000, "after", "GIANT_BUG", {}, {}, {}, {}, "SPELL_LOGIC_TRFGIANTBUG", "SPELL_CAST_TRFGIANTBUG"},
  {51, "SPL_TRFWOLF",            "TrfWolf",            "SPELL_TRANSFORM",          "SPL_COST_TRFWOLF",            false, "scroll_or_rune", "none", "transform", {}, {}, {}, 1, 500000, "after", "WOLF", {}, {}, {}, {}, "SPELL_LOGIC_TRFWOLF", "SPELL_CAST_TRFWOLF"},
  {52, "SPL_TRFWARAN",           "TrfWaran",           "SPELL_TRANSFORM",          "SPL_COST_TRFWARAN",           false, "scroll_or_rune", "none", "transform", {}, {}, {}, 1, 500000, "after", "WARAN", {}, {}, {}, {}, "SPELL_LOGIC_TRFWARAN", "SPELL_CAST_TRFWARAN"},
  {53, "SPL_TRFSNAPPER",         "TrfSnapper",         "SPELL_TRANSFORM",          "SPL_COST_TRFSNAPPER",         false, "scroll_or_rune", "none", "transform", {}, {}, {}, 1, 500000, "after", "SNAPPER", {}, {}, {}, {}, "SPELL_LOGIC_TRFSNAPPER", "SPELL_CAST_TRFSNAPPER"},
  {54, "SPL_TRFWARG",            "TrfWarg",            "SPELL_TRANSFORM",          "SPL_COST_TRFWARG",            false, "scroll_or_rune", "none", "transform", {}, {}, {}, 1, 500000, "after", "WARG", {}, {}, {}, {}, "SPELL_LOGIC_TRFWARG", "SPELL_CAST_TRFWARG"},
  {55, "SPL_TRFFIREWARAN",       "TrfFireWaran",       "SPELL_TRANSFORM",          "SPL_COST_TRFFIREWARAN",       false, "scroll_or_rune", "none", "transform", {}, {}, {}, 1, 500000, "after", "FIREWARAN", {}, {}, {}, {}, "SPELL_LOGIC_TRFFIREWARAN", "SPELL_CAST_TRFFIREWARAN"},
  {56, "SPL_TRFLURKER",          "TrfLurker",          "SPELL_TRANSFORM",          "SPL_COST_TRFLURKER",          false, "scroll_or_rune", "none", "transform", {}, {}, {}, 1, 500000, "after", "LURKER", {}, {}, {}, {}, "SPELL_LOGIC_TRFLURKER", "SPELL_CAST_TRFLURKER"},
  {57, "SPL_TRFSHADOWBEAST",     "TrfShadowbeast",     "SPELL_TRANSFORM",          "SPL_COST_TRFSHADOWBEAST",     false, "scroll_or_rune", "none", "transform", {}, {}, {}, 1, 500000, "after", "SHADOWBEAST", {}, {}, {}, {}, "SPELL_LOGIC_TRFSHADOWBEAST", "SPELL_CAST_TRFSHADOWBEAST"},
  {58, "SPL_TRFDRAGONSNAPPER",   "TrfDragonSnapper",   "SPELL_TRANSFORM",          "SPL_COST_TRFDRAGONSNAPPER",   false, "scroll_or_rune", "none", "transform", {}, {}, {}, 1, 500000, "after", "DRAGONSNAPPER", {}, {}, {}, {}, "SPELL_LOGIC_TRFDRAGONSNAPPER", "SPELL_CAST_TRFDRAGONSNAPPER"},
  {59, "SPL_CHARM",              "Charm",              "SPELL_CHARM",              "SPL_COST_CHARM",              false, "scroll_or_rune", "charm_restore_attitude", "status", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, "SPELL_LOGIC_CHARM", "SPELL_CAST_CHARM"},
  {60, "SPL_MASTEROFDISASTER",   "MasterOfDisaster",   "SPELL_MASTEROFDISASTER",   "SPL_COST_MASTEROFDISASTER",   false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {61, "SPL_DEATHBOLT",          "Deathbolt",          "SPELL_DEATHBOLT",          "SPL_COST_DEATHBOLT",          false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {62, "SPL_DEATHBALL",          "Deathball",          "SPELL_DEATHBALL",          "SPL_COST_DEATHBALL",          false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {63, "SPL_CONCUSSIONBOLT",     "ConcussionBolt",     "SPELL_CONCUSSIONBOLT",     "SPL_COST_CONCUSSIONBOLT",     false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {70, "SPL_THUNDERSTORM",       "Thunderstorm",       "SPELL_THUNDERSTORM",       "SPL_COST_THUNDERSTORM",       false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {71, "SPL_WHIRLWIND",          "Whirlwind",          "SPELL_WHIRLWIND",          "SPL_COST_WHIRLWIND",          false, "scroll_or_rune", "none", "status", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, "base_gothic:magic_whirlwind", {}, {}},
  {72, "SPL_WATERFIST",          "WaterFist",          "SPELL_WATERFIST",          "SPL_COST_WATERFIST",          false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {73, "SPL_ICELANCE",           "IceLance",           "SPELL_ICELANCE",           "SPL_COST_ICELANCE",           false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {74, "SPL_INFLATE",            "Inflate",            "SPELL_INFLATE",            "SPL_COST_INFLATE",            false, "scroll_or_rune", "inflate_prepay_state", "status", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, "base_gothic:magic_inflate", "SPELL_LOGIC_INFLATE", "SPELL_CAST_INFLATE"},
  {75, "SPL_GEYSER",             "Geyser",             "SPELL_GEYSER",             "SPL_COST_GEYSER",             false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {81, "SPL_SWARM",              "Swarm",              "SPELL_SWARM",              "SPL_COST_SWARM",              false, "scroll_or_rune", "swarm_scroll_pay_rune", "status", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, "base_gothic:magic_swarm", "SPELL_LOGIC_SWARM", "SPELL_CAST_SWARM"},
  {82, "SPL_GREENTENTACLE",      "Greententacle",      "SPELL_GREENTENTACLE",      "SPL_COST_GREENTENTACLE",      false, "scroll_or_rune", "none", "status", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, "base_gothic:magic_greententacle", {}, {}},
  {84, "SPL_SUMMONGUARDIAN",     "SumGuardian",        "SPELL_SUMMONGUARDIAN",     "SPL_COST_SUMMONGUARDIAN",     false, "scroll_or_rune", "none", "summon", {}, "SUMMONED_GUARDIAN", "STONEGUARDIAN", 1, 500000, "both", {}, {}, {}, {}, {}, {}, {}},
  {85, "SPL_ENERGYBALL",         "BeliarsRage",        "SPELL_ENERGYBALL",         "SPL_COST_ENERGYBALL",         false, "scroll_or_rune", "none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {86, "SPL_SUCKENERGY",         "SuckEnergy",         "SPELL_SUCKENERGY",         "SPL_COST_SUCKENERGY",         false, "scroll_or_rune", "suck_energy", "status", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, "base_gothic:magic_suckenergy", "SPELL_LOGIC_SUCKENERGY", "SPELL_CAST_SUCKENERGY"},
  {87, "SPL_SKULL",              "Skull",              "SPELL_SKULL",              "SPL_COST_SKULL",              false, "scroll_or_drain","none", "damage", {}, {}, {}, 1, 500000, "after", {}, {}, {}, {}, {}, "SPELL_LOGIC_SKULL", "SPELL_CAST_SKULL"},
  {88, "SPL_SUMMONZOMBIE",       "SumZombie",          "SPELL_SUMMONZOMBIE",       "SPL_COST_SUMMONZOMBIE",       false, "scroll_or_rune", "none", "summon", {}, "SUMMONED_ZOMBIE", "ZOMBIE01", 1, 500000, "after", {}, {}, {}, {}, {}, {}, {}},
  {89, "SPL_SUMMONMUD",          "SumMud",             "SPELL_SUMMONMUD",          "SPL_COST_SUMMONMUD",          false, "scroll_or_rune", "none", "summon", {}, "SUMMONED_MUD", "UNDEAD_MUD", 1, 1000000, "after", {}, {}, {}, {}, {}, {}, {}},
  };

void buildSpellCollisionJson(int32_t spellId, const CatalogLookup& cat, Json& col, Allocator& a) {
  auto addGuildArr = [&](const char* key, std::initializer_list<uint32_t> guilds) {
    Json arr(rapidjson::kArrayType);
    for(uint32_t g : guilds)
      arr.PushBack(g, a);
    col.AddMember(Json(key, a), std::move(arr), a);
    };

  // Guild numeric IDs matching Gothic II GIL_* constants (OpenGothic/common/game/constants.h).
  constexpr uint32_t kGilDmt = 11;
  constexpr uint32_t kGilBloodfly = 25;
  constexpr uint32_t kGilShadowbeast = 36;
  constexpr uint32_t kGilHarpy = 38;
  constexpr uint32_t kGilGolem = 39;
  constexpr uint32_t kGilFireGolem = 40;
  constexpr uint32_t kGilIceGolem = 41;
  constexpr uint32_t kGilSummonedGolem = 42;
  constexpr uint32_t kGilDemon = 43;
  constexpr uint32_t kGilTroll = 45;
  constexpr uint32_t kGilSwampshark = 46;
  constexpr uint32_t kGilDragon = 47;
  constexpr uint32_t kGilStoneguardian = 51;
  constexpr uint32_t kGilGargoyle = 52;

  std::string_view mode = "default";
  uint32_t baseMask = 1;
  bool dontKill = false;
  std::string_view elemental = "none";

  switch(spellId) {
    case 2: // PalHolyBolt
      mode = "custom";
      col.AddMember("require_evil", true, a);
      break;
    case 4: // PalRepelEvil
      mode = "custom";
      col.AddMember("require_evil", true, a);
      col.AddMember("over_hp_max_half_damage", true, a);
      addStr(col, "max_target_hp_max_symbol", "SPL_DAMAGE_PALREPELEVIL", a);
      col.AddMember("max_target_hp_max", cat.constInt("SPL_DAMAGE_PALREPELEVIL", 300), a);
      break;
    case 6: // PalDestroyEvil
      mode = "custom";
      col.AddMember("require_evil", true, a);
      addStr(col, "max_target_hp_max_symbol", "SPL_DAMAGE_PALDESTROYEVIL", a);
      col.AddMember("max_target_hp_max", cat.constInt("SPL_DAMAGE_PALDESTROYEVIL", 1000), a);
      break;
    case 19: case 23: case 30: case 37: case 38: case 42: // Fire spells
      elemental = "heat";
      col.AddMember("wet_or_down_only", true, a);
      col.AddMember("sturdy_applies_damage_only", true, a);
      if(spellId == 38 || spellId == 42)
        addGuildArr("caster_exception_guilds", {kGilDmt});
      if(spellId == 42)
        col.AddMember("non_hero_half_damage", false, a);
      break;
    case 20: case 33: case 39: // Ice spells
      elemental = "cold";
      col.AddMember("wet_or_down_only", true, a);
      col.AddMember("sturdy_applies_damage_only", true, a);
      break;
    case 24: case 34: case 63: // Zap, ChargeZap, ConcussionBolt
      baseMask = 2; // COLL_APPLYDAMAGE
      dontKill = true;
      col.AddMember("down_only_reject", true, a);
      break;
    case 26: // WindFist
      col.AddMember("max_distance_cm", 1000.0, a);
      break;
    case 29: // LightningFlash
      col.AddMember("down_only_reject", true, a);
      col.AddMember("lightning_wet_probe", true, a);
      addGuildArr("caster_exception_guilds", {kGilDmt});
      break;
    case 32: // Fear
      mode = "custom";
      col.AddMember("skip_gate_guards", true, a);
      col.AddMember("exclude_evil", true, a);
      addGuildArr("exclude_guilds", {kGilTroll, kGilSwampshark, kGilSummonedGolem, kGilGolem, kGilIceGolem, kGilFireGolem});
      break;
    case 36: // DestroyUndead
      mode = "undead_only";
      col.AddMember("require_undead", true, a);
      addStr(col, "max_target_hp_max_symbol", "SPL_DAMAGE_DESTROYUNDEAD", a);
      col.AddMember("max_target_hp_max", cat.constInt("SPL_DAMAGE_DESTROYUNDEAD", 1000), a);
      break;
    case 43: // BreathOfDeath
      col.AddMember("exclude_undead", true, a);
      col.AddMember("max_distance_cm", 1000.0, a);
      col.AddMember("dragon_half_damage", true, a);
      col.AddMember("non_hero_half_damage", true, a);
      break;
    case 44: // MassDeath
      col.AddMember("exclude_undead", true, a);
      col.AddMember("dragon_half_damage", true, a);
      break;
    case 46: // Shrink
      col.AddMember("wet_or_down_only", true, a);
      addGuildArr("exclude_guilds", {kGilDragon});
      break;
    case 60: // MasterOfDisaster
      mode = "custom";
      col.AddMember("require_evil", true, a);
      col.AddMember("wet_or_down_only", true, a);
      break;
    case 61: case 62: // DeathBolt, DeathBall
      elemental = "heat";
      col.AddMember("wet_or_down_only", true, a);
      col.AddMember("sturdy_applies_damage_only", true, a);
      break;
    case 70: case 73: // Thunderstorm, IceLance
      baseMask = (spellId == 73) ? 2u : 1u;
      elemental = "cold";
      col.AddMember("wet_or_down_only", true, a);
      break;
    case 71: // Whirlwind
      col.AddMember("wet_or_down_only", true, a);
      col.AddMember("sturdy_rejects", true, a);
      col.AddMember("exclude_immortal", true, a);
      col.AddMember("gate_guard_damage_only", true, a);
      addGuildArr("exclude_guilds", {kGilGargoyle, kGilShadowbeast, kGilStoneguardian, kGilFireGolem, kGilIceGolem});
      break;
    case 72: // WaterFist
      baseMask = 2;
      dontKill = true;
      col.AddMember("wet_or_down_only", true, a);
      col.AddMember("troll_half_damage", true, a);
      col.AddMember("dragon_half_damage", true, a);
      col.AddMember("fire_double_damage", true, a);
      break;
    case 75: // Geyser
      baseMask = 2;
      dontKill = true;
      col.AddMember("wet_or_down_only", true, a);
      col.AddMember("sturdy_rejects", true, a);
      addGuildArr("exclude_guilds", {kGilStoneguardian, kGilFireGolem, kGilIceGolem});
      break;
    case 81: // Swarm
      col.AddMember("exclude_undead", true, a);
      col.AddMember("wet_or_down_only", true, a);
      col.AddMember("sturdy_rejects", true, a);
      col.AddMember("gate_guard_damage_only", true, a);
      col.AddMember("non_human_damage_only", true, a);
      addGuildArr("exclude_guilds", {kGilStoneguardian, kGilDmt, kGilGargoyle, kGilBloodfly, kGilFireGolem, kGilIceGolem});
      break;
    case 82: // GreenTentacle
      col.AddMember("skip_gate_guards", true, a);
      col.AddMember("wet_or_down_only", true, a);
      addGuildArr("exclude_guilds", {kGilGargoyle, kGilHarpy, kGilDragon, kGilTroll, kGilDemon, kGilBloodfly});
      {
        Json mons(rapidjson::kArrayType);
        addStrRaw(mons, "ID_SKELETON_MAGE", a);
        col.AddMember("exclude_monster_ids", std::move(mons), a);
      }
      break;
    case 85: // BeliarsRage / EnergyBall
      col.AddMember("wet_or_down_only", true, a);
      col.AddMember("undead_half_damage", true, a);
      break;
    case 86: // SuckEnergy
      col.AddMember("wet_or_down_only", true, a);
      col.AddMember("max_distance_cm", 1000.0, a);
      col.AddMember("exclude_non_human", true, a);
      col.AddMember("exclude_immortal", true, a);
      addGuildArr("exclude_guilds", {kGilDmt});
      break;
    case 87: // Skull
      col.AddMember("exclude_undead", true, a);
      col.AddMember("wet_or_down_only", true, a);
      break;
    default:
      break;
    }

  addStr(col, "mode", mode, a);
  col.AddMember("base_mask", baseMask, a);
  col.AddMember("dont_kill", dontKill, a);
  addStr(col, "elemental_modifier", elemental, a);
  }

} // namespace

void exportItemsAndEffects(const ExportContext& ctx) {
  if(ctx.outDir == nullptr)
    return;

  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  CatalogLookup cat{ctx.script, ctx.textEncoding, std::nullopt};
  cat.loadCatalog(*ctx.outDir);

  rapidjson::Document itemsDoc;
  std::unordered_map<std::string, const rapidjson::Value*> fieldsBySymbol;
  bool legacy = false;
  if(ctx.script != nullptr && !ctx.sha.empty()) {
    const fs::path itemsPath = *ctx.outDir / "definitions" / ctx.sha / "items.json";
    if(fs::is_regular_file(itemsPath)) {
      itemsDoc = DefinitionJson::read(itemsPath);
      if(itemsDoc.HasMember("version") && itemsDoc["version"].IsInt() && itemsDoc["version"].GetInt() == 1)
        legacy = true;
      if(itemsDoc.HasMember("records") && itemsDoc["records"].IsArray()) {
        for(const auto& rec : itemsDoc["records"].GetArray()) {
          if(rec.IsObject() && rec.HasMember("symbol") && rec["symbol"].IsString() &&
             rec.HasMember("fields") && rec["fields"].IsObject()) {
            fieldsBySymbol.emplace(rec["symbol"].GetString(), &rec["fields"]);
            }
          }
        }
      }
    }

  rapidjson::Document docsDoc;
  std::unordered_map<std::string, const rapidjson::Value*> docCallsByFn;
  if(ctx.script != nullptr && !ctx.sha.empty()) {
    const fs::path docsPath = *ctx.outDir / "definitions" / ctx.sha / "item-documents.json";
    if(fs::is_regular_file(docsPath)) {
      docsDoc = DefinitionJson::read(docsPath);
      if(docsDoc.HasMember("records") && docsDoc["records"].IsObject()) {
        for(auto it = docsDoc["records"].MemberBegin(); it != docsDoc["records"].MemberEnd(); ++it) {
          if(it->value.IsObject())
            docCallsByFn.emplace(it->name.GetString(), &it->value);
          }
        }
      }
    }

  const auto& equipStats = equipStatEntries();
  std::unordered_map<std::string_view, const EquipStatEntry*> equipStatBySuffix;
  for(const auto& e : equipStats)
    equipStatBySuffix.emplace(e.suffix, &e);

  if(ctx.script != nullptr && ctx.itemByIdx != nullptr) {
    std::unordered_set<std::string> seenIds;
    std::vector<std::pair<uint32_t, std::string>> sortedItems(ctx.itemByIdx->begin(), ctx.itemByIdx->end());
    std::sort(sortedItems.begin(), sortedItems.end());

    for(const auto& [symId, symName] : sortedItems) {
      const std::string cid = sanitizeLocalId(symName, "item");
      if(!seenIds.insert(cid).second)
        continue;
      if(ctx.exportedItems != nullptr)
        ctx.exportedItems->insert(cid);

      Json obj(rapidjson::kObjectType);
      addStr(obj, "id", cid, a);
      obj.AddMember("runtime_id", symId, a);

      Json effects(rapidjson::kObjectType);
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
          if(it == f.MemberEnd()) return def;
          if(it->value.IsUint())  return it->value.GetUint();
          if(it->value.IsInt())   return uint32_t(it->value.GetInt());
          if(it->value.IsInt64()) return uint32_t(it->value.GetInt64());
          return def;
          };
        auto readOptStr = [&](const char* key) -> std::string {
          auto it = f.FindMember(key);
          return (it != f.MemberEnd() && it->value.IsString()) ? DefinitionJson::string(it->value) : std::string{};
          };

        std::string name = readDisp("name");
        if(name.empty()) name = symName;
        std::string desc = readDisp("description");
        if(desc.empty()) desc = name;

        const uint32_t mainFlag = readU32("main_flag");
        const uint32_t flags    = readU32("flags");
        const std::string catStr = itemCategoryFromFlags(mainFlag, flags);

        addStr(obj, "name", name, a);
        if(const std::string nid = readDisp("name_id"); !nid.empty())
          addStr(obj, "name_id", nid, a);
        addStr(obj, "description", desc, a);
        if(const std::string v = readDisp("visual"); !v.empty())
          addStr(obj, "visual", v, a);
        if(const std::string vc = readDisp("visual_change"); !vc.empty())
          addStr(obj, "visual_change", vc, a);
        if(const std::string ef = readDisp("effect"); !ef.empty())
          addStr(obj, "effect", ef, a);
        if(const std::string sc = readDisp("scheme_name"); !sc.empty())
          addStr(obj, "scheme_name", sc, a);
        obj.AddMember("base_value", readInt("value"), a);
        addStr(obj, "category", catStr, a);
        obj.AddMember("main_flag", mainFlag, a);
        obj.AddMember("flags", flags, a);
        if(const int32_t r = readInt("range"); r > 0)
          obj.AddMember("range", r, a);
        if(const int32_t m = readInt("material"); m != 0)
          obj.AddMember("material", m, a);
        if(const int32_t w = readInt("weight"); w != 0)
          obj.AddMember("weight", w, a);
        if(const int32_t hp = readInt("hp"); hp != 0)
          obj.AddMember("hp", hp, a);
        if(const int32_t hpm = readInt("hp_max"); hpm != 0)
          obj.AddMember("hp_max", hpm, a);
        if(const int32_t wr = readInt("wear"); wr != 0)
          obj.AddMember("wear", wr, a);
        if(const int32_t nut = readInt("nutrition"); nut != 0)
          obj.AddMember("nutrition", nut, a);
        if(const int32_t mun = readInt("munition"); mun != 0)
          obj.AddMember("munition", mun, a);
        if(const int32_t spl = readInt("spell"); spl != 0)
          obj.AddMember("spell", spl, a);
        if(const int32_t mc = readInt("mag_circle"); mc != 0)
          obj.AddMember("mag_circle", mc, a);
        if(const int32_t vs = readInt("visual_skin"); vs != 0)
          obj.AddMember("visual_skin", vs, a);
        if(const int32_t og = readInt("owner_guild"); og != 0)
          obj.AddMember("owner_guild", og, a);
        if(const int32_t dg = readInt("disguise_guild"); dg != 0)
          obj.AddMember("disguise_guild", dg, a);
        if(const int32_t zb = readInt("inv_zbias"); zb != 0)
          obj.AddMember("inv_zbias", zb, a);
        if(const int32_t rx = readInt("inv_rot_x"); rx != 0)
          obj.AddMember("inv_rot_x", rx, a);
        if(const int32_t ry = readInt("inv_rot_y"); ry != 0)
          obj.AddMember("inv_rot_y", ry, a);
        if(const int32_t rz = readInt("inv_rot_z"); rz != 0)
          obj.AddMember("inv_rot_z", rz, a);
        if(const int32_t ia = readInt("inv_animate"); ia != 0)
          obj.AddMember("inv_animate", ia, a);

        const std::string onEquip   = readOptStr("on_equip");
        const std::string onUnequip = readOptStr("on_unequip");
        if(!onEquip.empty())
          addStr(obj, "on_equip", onEquip, a);
        if(!onUnequip.empty())
          addStr(obj, "on_unequip", onUnequip, a);

        std::array<std::string, 4> onState{};
        if(auto osIt = f.FindMember("on_state"); osIt != f.MemberEnd() && osIt->value.IsArray()) {
          Json osArr(rapidjson::kArrayType);
          bool hasAny = false;
          for(rapidjson::SizeType i = 0; i < 4; ++i) {
            if(i < osIt->value.Size() && osIt->value[i].IsString()) {
              onState[i] = DefinitionJson::string(osIt->value[i]);
              hasAny = true;
              addStrRaw(osArr, onState[i], a);
              } else {
              osArr.PushBack(Json(rapidjson::kNullType), a);
              }
            }
          if(hasAny)
            obj.AddMember("on_state", std::move(osArr), a);
          }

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
        if(const int32_t dt = readInt("damage_total"); dt != 0)
          obj.AddMember("damage_total", dt, a);
        if(const uint32_t dty = readU32("damage_type"); dty != 0)
          obj.AddMember("damage_type", dty, a);

        if(auto pIt = f.FindMember("protection"); pIt != f.MemberEnd() && pIt->value.IsArray()) {
          Json prot(rapidjson::kObjectType);
          for(rapidjson::SizeType i = 0; i < std::min<rapidjson::SizeType>(pIt->value.Size(), 8); ++i) {
            if(pIt->value[i].IsInt() && pIt->value[i].GetInt() != 0)
              prot.AddMember(Json(protNameForIndex(int32_t(i)), a), Json(pIt->value[i].GetInt()), a);
            }
          if(prot.MemberCount() > 0)
            obj.AddMember("protection", std::move(prot), a);
          }

        auto copyIntArr = [&](const char* key) {
          auto it = f.FindMember(key);
          if(it == f.MemberEnd() || !it->value.IsArray()) return;
          bool anyNonZero = false;
          Json outArr(rapidjson::kArrayType);
          for(const auto& el : it->value.GetArray()) {
            const int32_t val = el.IsInt() ? el.GetInt() : 0;
            if(val != 0) anyNonZero = true;
            outArr.PushBack(val, a);
            }
          if(anyNonZero)
            obj.AddMember(Json(key, a), std::move(outArr), a);
          };
        copyIntArr("cond_atr");
        copyIntArr("cond_value");
        copyIntArr("change_atr");
        copyIntArr("change_value");
        copyIntArr("count");

        if(auto tIt = f.FindMember("text"); tIt != f.MemberEnd() && tIt->value.IsArray()) {
          Json tArr(rapidjson::kArrayType);
          bool anyText = false;
          for(const auto& el : tIt->value.GetArray()) {
            std::string line;
            if(el.IsString()) {
              line = legacy ? GothicText::fromWindows1251(DefinitionJson::bytes(el))
                            : DefinitionJson::string(el);
              }
            if(!line.empty()) anyText = true;
            addStrRaw(tArr, line, a);
            }
          if(anyText)
            obj.AddMember("text", std::move(tArr), a);
          }

        constexpr uint32_t kItemMultiFlag = 1u << 21u; // ITM_MULTI
        obj.AddMember("stackable", (flags & kItemMultiFlag) != 0, a);

        // --- Declarative use_effects / document / map_preset / scripts ---
        Json useArr(rapidjson::kArrayType);
        const std::string primaryUseFn = !onState[0].empty() ? onState[0] : onState[1];
        bool useMatched = false;

        if(!onState[0].empty()) {
          for(const auto& rs : kRestoreSpecs) {
            if(rs.fn == onState[0]) {
              const int32_t amt1 = rs.const1.empty() ? rs.lit1 : cat.constInt(rs.const1, rs.lit1);
              Json u1(rapidjson::kObjectType);
              addStr(u1, "type", "restore", a);
              addStr(u1, "stat", rs.stat1, a);
              u1.AddMember("amount", amt1, a);
              useArr.PushBack(std::move(u1), a);
              if(!rs.stat2.empty()) {
                const int32_t amt2 = rs.const2.empty() ? rs.lit2 : cat.constInt(rs.const2, rs.lit2);
                Json u2(rapidjson::kObjectType);
                addStr(u2, "type", "restore", a);
                addStr(u2, "stat", rs.stat2, a);
                u2.AddMember("amount", amt2, a);
                useArr.PushBack(std::move(u2), a);
                }
              useMatched = true;
              break;
              }
            }
          if(!useMatched && (onState[0] == "USEITPO_HEALTH_04" || onState[0] == "USEITPO_MANA_04")) {
            const bool isHp = (onState[0] == "USEITPO_HEALTH_04");
            Json u(rapidjson::kObjectType);
            addStr(u, "type", "full_restore", a);
            addStr(u, "stat", isHp ? "hp" : "mana", a);
            addStr(u, "refill_stat", isHp ? "hp_max" : "mana_max", a);
            useArr.PushBack(std::move(u), a);
            useMatched = true;
            }
          if(!useMatched) {
            for(const auto& ps : kPermSpecs) {
              if(ps.fn == onState[0]) {
                const int32_t amt = ps.amountConst.empty() ? ps.litAmount : cat.constInt(ps.amountConst, ps.litAmount);
                Json u(rapidjson::kObjectType);
                addStr(u, "type", "permanent_attr", a);
                addStr(u, "stat", ps.stat, a);
                u.AddMember("amount", amt, a);
                if(!ps.refillStat.empty())
                  addStr(u, "refill_stat", ps.refillStat, a);
                useArr.PushBack(std::move(u), a);
                useMatched = true;
                break;
                }
              }
            }
          if(!useMatched && onState[0] == "USE_XPSTEW") {
            Json u1(rapidjson::kObjectType);
            addStr(u1, "type", "restore", a);
            addStr(u1, "stat", "hp", a);
            u1.AddMember("amount", cat.constInt("HP_STEW", 20), a);
            useArr.PushBack(std::move(u1), a);
            Json u2(rapidjson::kObjectType);
            addStr(u2, "type", "permanent_attr", a);
            addStr(u2, "stat", "str", a);
            u2.AddMember("amount", 1, a);
            useArr.PushBack(std::move(u2), a);
            useMatched = true;
            }
          if(!useMatched) {
            if(auto docIt = docCallsByFn.find(onState[0]); docIt != docCallsByFn.end()) {
              const auto& dval = *docIt->second;
              Json docObj(rapidjson::kObjectType);
              const bool isMap = dval.HasMember("map") && dval["map"].IsBool() && dval["map"].GetBool();
              docObj.AddMember("is_map", isMap, a);
              if(dval.HasMember("handle") && dval["handle"].IsString())
                addStr(docObj, "handle_symbol", DefinitionJson::string(dval["handle"]), a);

              std::string mapLevel;
              if(dval.HasMember("calls") && dval["calls"].IsArray()) {
                Json callsArr(rapidjson::kArrayType);
                for(const auto& call : dval["calls"].GetArray()) {
                  if(!call.IsObject() || !call.HasMember("function") || !call["function"].IsString())
                    continue;
                  const std::string fnName = DefinitionJson::string(call["function"]);
                  Json cObj(rapidjson::kObjectType);
                  addStr(cObj, "function", fnName, a);
                  Json argsArr(rapidjson::kArrayType);
                  if(call.HasMember("arguments") && call["arguments"].IsArray()) {
                    for(const auto& arg : call["arguments"].GetArray()) {
                      if(arg.IsInt())
                        argsArr.PushBack(arg.GetInt(), a);
                      else if(arg.IsString()) {
                        const std::string s = resolveDocumentString(arg, legacy);
                        if(fnName == "DOC_SETLEVEL" && mapLevel.empty())
                          mapLevel = s;
                        addStrRaw(argsArr, s, a);
                        }
                      }
                    }
                  cObj.AddMember("args", std::move(argsArr), a);
                  callsArr.PushBack(std::move(cObj), a);
                  }
                docObj.AddMember("calls", std::move(callsArr), a);
                }
              effects.AddMember("document", std::move(docObj), a);
              if(isMap && !mapLevel.empty()) {
                Json mp(rapidjson::kObjectType);
                addStr(mp, "level_name", mapLevel, a);
                addStr(mp, "player_var", "PLAYERMAPINSTANCE", a);
                effects.AddMember("map_preset", std::move(mp), a);
                }
              useMatched = true;
              }
            }
          }

        if(!useMatched && !primaryUseFn.empty()) {
          addStr(effects, "on_use_script", primaryUseFn, a);
          Json u(rapidjson::kObjectType);
          addStr(u, "type", "script", a);
          addStr(u, "script", primaryUseFn, a);
          useArr.PushBack(std::move(u), a);
          }

        struct MapPresetSpec { std::string_view item; std::string_view worldId; int32_t priority; };
        static constexpr MapPresetSpec kStockMapPresets[] = {
          {"ITWR_MAP_NEWWORLD", "NEWWORLD.ZEN", 120}, {"ITWR_MAP_SHRINE_MIS", "NEWWORLD.ZEN", 110},
          {"ITWR_MAP_CAVES_MIS", "NEWWORLD.ZEN", 100}, {"ITWR_MAP_NEWWORLD_ORNAMENTS_ADDON", "NEWWORLD.ZEN", 90},
          {"ITWR_MAP_NEWWORLD_DEXTER", "NEWWORLD.ZEN", 80}, {"ITWR_SHATTEREDGOLEM_MIS", "NEWWORLD.ZEN", 70},
          {"ITWR_MAP_ORCELITE_MIS", "NEWWORLD.ZEN", 60}, {"ITWR_MAP_NEWWORLD_CITY", "NEWWORLD.ZEN", 50},
          {"ITWR_MAP_OLDWORLD", "OLDWORLD.ZEN", 40}, {"ITWR_MAP_OLDWORLD_OREMINES_MIS", "OLDWORLD.ZEN", 30},
          {"ITWR_MAP_ADDONWORLD", "ADDONWORLD.ZEN", 20}, {"ITWR_ADDON_TREASUREMAP", "ADDONWORLD.ZEN", 10},
          };
        for(const auto& mpSpec : kStockMapPresets) {
          if(mpSpec.item == symName) {
            if(!effects.HasMember("map_preset")) {
              Json mp(rapidjson::kObjectType);
              addStr(mp, "player_var", "PLAYERMAPINSTANCE", a);
              effects.AddMember("map_preset", std::move(mp), a);
              }
            auto& mp = effects["map_preset"];
            if(!mp.HasMember("world_id")) addStr(mp, "world_id", mpSpec.worldId, a);
            if(!mp.HasMember("priority")) mp.AddMember("priority", mpSpec.priority, a);
            break;
            }
          }

        static constexpr struct { std::string_view item; std::string_view grp; int32_t prio; } kHotkeys[] = {
          {"ITPO_HEALTH_01", "hp", 1}, {"ITPO_HEALTH_02", "hp", 2},
          {"ITPO_HEALTH_03", "hp", 3}, {"ITPO_HEALTH_ADDON_04", "hp", 4},
          {"ITPO_MANA_01", "mana", 1}, {"ITPO_MANA_02", "mana", 2},
          {"ITPO_MANA_03", "mana", 3}, {"ITPO_MANA_ADDON_04", "mana", 4},
          };
        for(const auto& hk : kHotkeys) {
          if(hk.item == symName) {
            addStr(effects, "hotkey_group", hk.grp, a);
            effects.AddMember("hotkey_priority", hk.prio, a);
            break;
            }
          }

        if(useArr.Size() > 0)
          effects.AddMember("use_effects", std::move(useArr), a);

        // --- Declarative equip_effects / unequip_effects / armor_set / equip scripts ---
        Json eqArr(rapidjson::kArrayType);
        Json unArr(rapidjson::kArrayType);

        auto processEquipCb = [&](std::string_view fn, bool isEquipSlot) {
          if(fn.empty())
            return;
          if(isScriptedEquipCallback(fn)) {
            addStr(effects, isEquipSlot ? "on_equip_script" : "on_unequip_script", fn, a);
            if(fn == "EQUIP_INNOSEYE" || fn == "UNEQUIP_INNOSEYE") {
              const int32_t sign = isEquipSlot ? 1 : -1;
              const int32_t edge = cat.constInt("AM_EYEPROTEDGE", 10) * sign;
              const int32_t pnt  = cat.constInt("AM_EYEPROTPOINT", 10) * sign;
              const int32_t fire = cat.constInt("AM_EYEPROTFIRE", 30) * sign;
              const int32_t mag  = cat.constInt("AM_EYEPROTMAGE", 20) * sign;
              Json& dst = isEquipSlot ? eqArr : unArr;
              appendJsonEquipEffect(dst, "protection_delta", "edge",  edge, false, false, a);
              appendJsonEquipEffect(dst, "protection_delta", "blunt", edge, false, false, a);
              appendJsonEquipEffect(dst, "protection_delta", "point", pnt,  false, false, a);
              appendJsonEquipEffect(dst, "protection_delta", "fire",  fire, false, false, a);
              appendJsonEquipEffect(dst, "protection_delta", "magic", mag,  false, false, a);
              } else if(fn == "EQUIP_ITAM_AMULETTOFDEATH_MIS" || fn == "UNEQUIP_ITAM_AMULETTOFDEATH_MIS") {
              const int32_t amt = isEquipSlot ? 30 : -30;
              Json& dst = isEquipSlot ? eqArr : unArr;
              for(const char* pstat : {"edge", "blunt", "point", "fire", "magic"})
                appendJsonEquipEffect(dst, "protection_delta", pstat, amt, false, false, a);
              }
            return;
            }
          if(const auto fs = parseFightSkillCb(fn, cat)) {
            // Note: ITMW_ADDON_KEULE_* swaps EQUIP_/UNEQUIP_ symbols in stock G2; parseFightSkillCb reads actual fn polarity.
            const bool playerOnly = !fn.ends_with("ALRIKSSWORD") && !fn.ends_with("MORGANSRING");
            appendJsonEquipEffect(isEquipSlot ? eqArr : unArr, "talent_delta", fs->first, fs->second, playerOnly, false, a);
            return;
            }
          std::string_view suffix;
          bool fnEquip = true;
          if(fn.starts_with("EQUIP_")) { fnEquip = true; suffix = fn.substr(6); }
          else if(fn.starts_with("UNEQUIP_")) { fnEquip = false; suffix = fn.substr(8); }
          if(auto esIt = equipStatBySuffix.find(suffix); esIt != equipStatBySuffix.end()) {
            const auto& entry = *esIt->second;
            const auto& list = (!fnEquip && !entry.unequipChanges.empty()) ? entry.unequipChanges : entry.equipChanges;
            const int32_t sign = fnEquip ? 1 : -1;
            for(const auto& c : list) {
              const int32_t amt = cat.constInt(c.amountConst, 0) * sign;
              if(amt != 0)
                appendJsonEquipEffect(isEquipSlot ? eqArr : unArr, c.type, c.stat, amt, false, c.directWrite, a);
              }
            }
          };

        processEquipCb(onEquip, true);
        processEquipCb(onUnequip, false);

        // Armor + Belt sets
        for(const auto& ap : kArmorSetPieces) {
          if(ap.item == symName) {
            Json setObj(rapidjson::kObjectType);
            addStr(setObj, "role", ap.role, a);
            addStr(setObj, "set_id", ap.setId, a);
            addStr(setObj, "armor_flag", ap.armorFlag, a);
            addStr(setObj, "belt_flag", ap.beltFlag, a);
            const int32_t b01 = cat.constInt("BA_BONUS01", 10);
            const int32_t b02 = cat.constInt("BA_BONUS02", 5);
            Json bonusArr(rapidjson::kArrayType);
            if(ap.role == "belt") {
              const int32_t baseProt = cat.constInt("BELT_PROT_01", 5);
              for(const char* pstat : {"edge", "blunt", "point"}) {
                appendJsonEquipEffect(eqArr, "protection_delta", pstat, baseProt, false, false, a);
                appendJsonEquipEffect(unArr, "protection_delta", pstat, -baseProt, false, false, a);
                }
              if(symName == "ITBE_ADDON_LEATHER_01")
                setObj.AddMember("apply_base_before_player_check", true, a);
              const bool isMc = (symName == "ITBE_ADDON_MC");
              const int32_t magBonus = isMc ? b01 : b02;
              for(const char* pstat : {"edge", "blunt", "point"})
                appendJsonEquipEffect(bonusArr, "protection_delta", pstat, b01, false, false, a);
              for(const char* pstat : {"magic", "fire"})
                appendJsonEquipEffect(bonusArr, "protection_delta", pstat, magBonus, false, false, a);
              if(isMc) {
                setObj.AddMember("equip_bonus", b01, a);
                setObj.AddMember("unequip_bonus", b02, a);
                }
              } else {
              for(const char* pstat : {"edge", "blunt", "point", "magic", "fire"})
                appendJsonEquipEffect(bonusArr, "protection_delta", pstat, b01, false, false, a);
              setObj.AddMember("equip_bonus", b01, a);
              setObj.AddMember("unequip_bonus", b01, a);
              }
            setObj.AddMember("bonus_effects", std::move(bonusArr), a);
            effects.AddMember("armor_set", std::move(setObj), a);
            break;
            }
          }

        // Adanos artifact sets
        for(const auto& art : kArtifactSetPieces) {
          if(art.item == symName) {
            const std::string p(art.prefix);
            const std::string amuletFlag = p + "_AMULETT_EQUIPPED";
            const std::string ring1Flag  = p + "_RING_1_EQUIPPED";
            const std::string ring2Flag  = p + "_RING_2_EQUIPPED";
            const std::string& pieceFlag = (art.pieceRole == "amulet") ? amuletFlag
                                         : (art.pieceRole == "ring_1") ? ring1Flag : ring2Flag;
            Json setObj(rapidjson::kObjectType);
            addStr(setObj, "role", "artifact_piece", a);
            addStr(setObj, "set_id", art.setId, a);
            addStr(setObj, "piece_role", art.pieceRole, a);
            addStr(setObj, "piece_flag", pieceFlag, a);
            addStr(setObj, "amulet_flag", amuletFlag, a);
            addStr(setObj, "ring1_flag", ring1Flag, a);
            addStr(setObj, "ring2_flag", ring2Flag, a);
            addStr(setObj, "once_effect_flag", p + "_ARTEFAKT_EFFEKT", a);
            addStr(setObj, "value_symbol", "C_" + p + "_ARTEFAKTVALUE." + p + "_ARTEFAKT_VALUE", a);
            addStr(setObj, "old_value_symbol", onEquip + ".OLDVALUE", a);
            addStr(setObj, "new_value_symbol", onEquip + ".NEWVALUE", a);
            addStr(setObj, "bonus_stat", art.bonusStat, a);
            setObj.AddMember("ring_solo_bonus", cat.constInt(p + "_RING_SOLO_BONUS", 0), a);
            setObj.AddMember("ring_double_bonus", cat.constInt(p + "_RING_DOUBLE_BONUS", 0), a);
            setObj.AddMember("amulet_solo_bonus", cat.constInt(p + "_AMULETT_SOLO_BONUS", 0), a);
            setObj.AddMember("amulet_single_bonus", cat.constInt(p + "_AMULETT_EINRING_BONUS", 0), a);
            setObj.AddMember("amulet_set_bonus", cat.constInt(p + "_AMULETT_ARTEFAKT_BONUS", 0), a);
            const std::string visKey = p == "HP" ? "ITEM_HEALTH_SET_VISUAL" : (p == "MA" ? "ITEM_MANA_SET_VISUAL" : "ITEM_STRENGTH_SET_VISUAL");
            const std::string sfxKey = p == "HP" ? "ITEM_HEALTH_SET_SOUND" : (p == "MA" ? "ITEM_MANA_SET_SOUND" : "ITEM_STRENGTH_SET_SOUND");
            addStr(setObj, "vfx", cat.constStr(visKey, art.vfxFallback), a);
            addStr(setObj, "sfx", cat.constStr(sfxKey, art.sfxFallback), a);
            effects.AddMember("armor_set", std::move(setObj), a);
            break;
            }
          }

        // Beliar weapons also route equip/unequip hooks when scripted.
        if(symName.starts_with("ITMW_BELIARWEAPON_")) {
          if(!effects.HasMember("on_equip_script"))
            addStr(effects, "on_equip_script", "EQUIP_BELIARWEAPON", a);
          if(!effects.HasMember("on_unequip_script"))
            addStr(effects, "on_unequip_script", "UNEQUIP_BELIARWEAPON", a);
          }

        if(eqArr.Size() > 0)
          effects.AddMember("equip_effects", std::move(eqArr), a);
        if(unArr.Size() > 0)
          effects.AddMember("unequip_effects", std::move(unArr), a);
        } else {
        // Uncaptured item fallback (e.g. ITMI_INNOSEYE_BROKEN_MIS)
        const bool isBrokenEye = (symName == "ITMI_INNOSEYE_BROKEN_MIS");
        std::string eyeName = isBrokenEye ? cat.constStr("ITEM_BROKEN_EYE_NAME", "") : symName;
        if(isBrokenEye && eyeName.empty())
          eyeName = cat.constStr("NAME_INNOSEYE_BROKEN", symName);
        addStr(obj, "name", eyeName, a);
        addStr(obj, "description", eyeName, a);
        addStr(obj, "category", isBrokenEye ? "amulet" : "misc", a);
        obj.AddMember("stackable", !isBrokenEye, a);
        if(isBrokenEye) {
          addStr(obj, "visual", cat.constStr("ITEM_BROKEN_EYE_VISUAL", "ItMi_InnosEye_Broken_MIS.3ds"), a);
          obj.AddMember("main_flag", uint32_t(0x80000000u), a);
          obj.AddMember("flags", uint32_t(daedalus::ItemFlag::AMULET) | uint32_t(daedalus::ItemFlag::MISSION), a);
          obj.AddMember("material", cat.constInt("MAT_STONE", 2), a);
          obj.AddMember("inv_zbias", cat.constInt("INVCAM_ENTF_AMULETTE_STANDARD", 200), a);
          addStr(obj, "on_equip", "EQUIP_ITMI_INNOSEYE_BROKEN_MIS", a);
          Json txt(rapidjson::kArrayType);
          std::string eyeText0 = cat.constStr("TEXT_INNOSEYE_SETTING", "");
          if(eyeText0.empty())
            eyeText0 = cat.constStr("TEXT_INNOSEYE_SETTING_BROKEN", "");
          addStrRaw(txt, eyeText0, a);
          addStrRaw(txt, cat.constStr("TEXT_INNOSEYE_GEM", ""), a);
          for(int i = 2; i < 6; ++i) addStrRaw(txt, "", a);
          obj.AddMember("text", std::move(txt), a);
          addStr(effects, "on_equip_script", "EQUIP_ITMI_INNOSEYE_BROKEN_MIS", a);
          }
        }

      if(effects.MemberCount() > 0)
        obj.AddMember("effects", std::move(effects), a);
      arr.PushBack(std::move(obj), a);
      }
    }

  rapidjson::Document capes(rapidjson::kArrayType);
  auto& alloc=capes.GetAllocator();
  for(const auto& item:arr.GetArray()) {
    const auto id=item["runtime_id"].GetUint();
    Cape cape;
    if(!(item.HasMember("visual_change") && matchArmorCape(item["visual_change"].GetString(),cape)) &&
       !matchArmorCape(ctx.itemByIdx->at(id),cape))
      continue;
    Json row(rapidjson::kObjectType);
    row.AddMember("item",id,alloc);
    row.AddMember("preset",uint32_t(cape.preset),alloc);
    row.AddMember("top",cape.widthTop,alloc);
    row.AddMember("bottom",cape.widthBot,alloc);
    row.AddMember("height",cape.height,alloc);
    const auto color=[&](Cape::Color c) {
      Json values(rapidjson::kArrayType);
      values.PushBack(c.x,alloc).PushBack(c.y,alloc).PushBack(c.z,alloc).PushBack(c.w,alloc);
      return values;
      };
    row.AddMember("main",color(cape.colorMain),alloc);
    row.AddMember("trim",color(cape.colorTrim),alloc);
    capes.PushBack(std::move(row),alloc);
    }
  writeJsonCompact(*ctx.outDir / "definitions" / "armor-capes.json", capes);
  doc.AddMember("items", std::move(arr), a);
  writeJsonCompact(*ctx.outDir / "data" / "items.json", doc);
  }

void exportSpellsAndEffects(const ExportContext& ctx) {
  if(ctx.outDir == nullptr)
    return;

  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  CatalogLookup cat{ctx.script, ctx.textEncoding, std::nullopt};
  cat.loadCatalog(*ctx.outDir);

  if(ctx.script != nullptr && !ctx.sha.empty()) {
    const fs::path gameplayPath = *ctx.outDir / "definitions" / ctx.sha / "gameplay.json";
    rapidjson::Document gameplay;
    if(fs::is_regular_file(gameplayPath))
      gameplay = DefinitionJson::read(gameplayPath);

    const auto fxNames = cat.constStrArray("SPELLFXINSTANCENAMES");
    const auto aniLetters = cat.constStrArray("SPELLFXANILETTERS");
    const int32_t scrollCost = cat.constInt("SPL_COST_SCROLL", 5);

    auto findGameplayRow = [&](std::string_view tmplName) -> const rapidjson::Value* {
      if(!gameplay.IsObject() || !gameplay.HasMember("instances") || !gameplay["instances"].IsObject())
        return nullptr;
      const auto& inst = gameplay["instances"];
      const std::string key(tmplName);
      auto it = inst.FindMember(key.c_str());
      if(it != inst.MemberEnd() && it->value.IsObject())
        return &it->value;
      return nullptr;
      };

    auto intField = [](const rapidjson::Value* row, const char* key, int32_t def = 0) -> int32_t {
      if(row == nullptr) return def;
      auto it = row->FindMember(key);
      if(it != row->MemberEnd() && it->value.IsArray() && !it->value.Empty() && it->value[0].IsInt())
        return it->value[0].GetInt();
      return def;
      };
    auto floatField = [](const rapidjson::Value* row, const char* key, float def = 0.f) -> float {
      if(row == nullptr) return def;
      auto it = row->FindMember(key);
      if(it != row->MemberEnd() && it->value.IsArray() && !it->value.Empty() && it->value[0].IsNumber())
        return float(it->value[0].GetDouble());
      return def;
      };

    std::unordered_set<std::string> seenIds;
    std::set<int32_t> usedRuntimeIds;

    auto emitSpellObj = [&](int32_t runtimeId, std::string cid, std::string_view displayName,
                            const rapidjson::Value* row, const SpellTemplateMap* spec) {
      if(!seenIds.insert(cid).second)
        return;
      usedRuntimeIds.insert(runtimeId);

      Json obj(rapidjson::kObjectType);
      addStr(obj, "id", cid, a);
      obj.AddMember("runtime_id", runtimeId, a);
      addStr(obj, "name", displayName, a);

      const int32_t costMana = (spec != nullptr && !spec->costConst.empty())
                                 ? cat.constInt(spec->costConst, 10)
                                 : cat.constInt("SPL_COST_" + upperAscii(displayName), 10);
      obj.AddMember("cost_mana", std::max<int32_t>(0, costMana), a);
      obj.AddMember("scroll_mana_cost", scrollCost, a);

      const int32_t dmgPerLevel = intField(row, "C_SPELL.DAMAGE_PER_LEVEL", 0);
      obj.AddMember("damage", dmgPerLevel, a);

      const uint32_t dmgMask = uint32_t(intField(row, "C_SPELL.DAMAGETYPE", 32));
      obj.AddMember("damage_type", dmgMask, a);

      const int32_t spellType = intField(row, "C_SPELL.SPELLTYPE", 2);
      addStr(obj, "spell_type", spellType == 0 ? "good" : (spellType == 1 ? "neutral" : "bad"), a);
      obj.AddMember("target_collect_algo", intField(row, "C_SPELL.TARGETCOLLECTALGO", 0), a);
      obj.AddMember("target_collect_type", intField(row, "C_SPELL.TARGETCOLLECTTYPE", 0), a);
      const int32_t range = intField(row, "C_SPELL.TARGETCOLLECTRANGE", 1500);
      if(range > 0)
        obj.AddMember("range", double(range), a);
      obj.AddMember("target_collect_azi", intField(row, "C_SPELL.TARGETCOLLECTAZI", 60), a);
      obj.AddMember("target_collect_elev", intField(row, "C_SPELL.TARGETCOLLECTELEV", 60), a);
      obj.AddMember("time_per_mana", double(floatField(row, "C_SPELL.TIME_PER_MANA", 0.f)), a);
      obj.AddMember("is_multi_effect", intField(row, "C_SPELL.ISMULTIEFFECT", 0) != 0, a);
      obj.AddMember("can_turn_during_invest", intField(row, "C_SPELL.CANTURNDURINGINVEST", 1) != 0, a);
      obj.AddMember("can_change_target_during_invest", intField(row, "C_SPELL.CANCHANGETARGETDURINGINVEST", 1) != 0, a);

      if(runtimeId >= 0 && size_t(runtimeId) < fxNames.size() && !fxNames[size_t(runtimeId)].empty())
        addStr(obj, "vfx", "spellFX_" + fxNames[size_t(runtimeId)], a);
      else if(spec != nullptr && !spec->tagOverride.empty())
        addStr(obj, "vfx", "spellFX_" + std::string(spec->tagOverride), a);

      if(runtimeId >= 0 && size_t(runtimeId) < aniLetters.size() && !aniLetters[size_t(runtimeId)].empty())
        addStr(obj, "cast_anim", aniLetters[size_t(runtimeId)], a);

      if(spec != nullptr) {
        obj.AddMember("is_charge", spec->isCharge, a);
        if(spec->isCharge)
          obj.AddMember("mana_per_level", std::max<int32_t>(0, costMana), a);
        addStr(obj, "payment_mode", spec->paymentMode, a);
        addStr(obj, "pre_cast_mode", spec->preCastMode, a);
        addStr(obj, "effect_kind", spec->effectKind, a);
        if(spec->effectKind == "fear")
          addStr(obj, "target_mode", "area", a);

        if(!spec->healConst.empty()) {
          const int32_t healVal = cat.constInt(spec->healConst, 200);
          obj.AddMember("heal_amount", healVal, a);
          }
        if(!spec->heroSummon.empty()) {
          Json sum(rapidjson::kObjectType);
          addStr(sum, "hero_npc", spec->heroSummon, a);
          addStr(sum, "npc_npc", spec->npcSummon, a);
          sum.AddMember("count", spec->summonCount, a);
          sum.AddMember("lifetime_ms", spec->summonLifeMs, a);
          addStr(sum, "selection_order", spec->summonOrder, a);
          obj.AddMember("summon", std::move(sum), a);
          }
        if(!spec->transformNpc.empty())
          addStr(obj, "transform_npc", spec->transformNpc, a);
        if(!spec->tpWaypoint.empty()) {
          addStr(obj, "teleport_waypoint", spec->tpWaypoint, a);
          addStr(obj, "world_id", spec->tpWorld, a);
          }
        if(!spec->lightPreset.empty())
          addStr(obj, "light_preset", spec->lightPreset, a);
        if(!spec->victimStatus.empty())
          addStr(obj, "victim_status", spec->victimStatus, a);
        if(!spec->onManaScript.empty())
          addStr(obj, "on_mana_script", spec->onManaScript, a);
        if(!spec->onExecScript.empty())
          addStr(obj, "on_execute_script", spec->onExecScript, a);
        }

      Json col(rapidjson::kObjectType);
      buildSpellCollisionJson(runtimeId, cat, col, a);
      obj.AddMember("collision", std::move(col), a);

      arr.PushBack(std::move(obj), a);
      };

    // 1. Emit every canonical Gothic II spell reconciled with SPL_* / SPELLFXINSTANCENAMES / C_SPELL.
    for(const auto& spec : kStockSpellTable) {
      const int32_t runtimeId = cat.constInt(spec.splConst, spec.id);
      const std::string cid = sanitizeLocalId("spell_" + lowerAscii(spec.tagOverride), "spell");
      const rapidjson::Value* row = findGameplayRow(spec.templateName);
      emitSpellObj(runtimeId, cid, spec.tagOverride, row, &spec);
      }

    // 2. Emit any remaining C_SPELL instances from gameplay.json not yet emitted.
    if(gameplay.IsObject() && gameplay.HasMember("instances") && gameplay["instances"].IsObject()) {
      std::vector<std::string> extraNames;
      for(auto it = gameplay["instances"].MemberBegin(); it != gameplay["instances"].MemberEnd(); ++it) {
        const std::string name(it->name.GetString(), it->name.GetStringLength());
        if(name.starts_with("SPELL_"))
          extraNames.push_back(name);
        }
      std::sort(extraNames.begin(), extraNames.end());
      int32_t nextFallbackId = -1;
      for(const auto& name : extraNames) {
        if(name == "SPELL_HEAL" || name == "SPELL_PALHEAL" ||
           name == "SPELL_TELEPORT" || name == "SPELL_TRANSFORM")
          continue; // shared templates already fanned out above
        const std::string cid = sanitizeLocalId(name, "spell");
        if(seenIds.find(cid) != seenIds.end())
          continue;
        const std::string splConst = "SPL_" + name.substr(6);
        int32_t rid = cat.constInt(splConst, -999999);
        if(rid == -999999 || usedRuntimeIds.find(rid) != usedRuntimeIds.end()) {
          while(usedRuntimeIds.find(nextFallbackId) != usedRuntimeIds.end())
            --nextFallbackId;
          rid = nextFallbackId--;
          }
        emitSpellObj(rid, cid, name.substr(6), findGameplayRow(name), nullptr);
        }
      }
    }

  doc.AddMember("spells", std::move(arr), a);
  writeJsonCompact(*ctx.outDir / "data" / "spells.json", doc);
  }

void exportStatuses(const ExportContext& ctx) {
  if(ctx.outDir == nullptr)
    return;

  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  if(ctx.script != nullptr) {
    CatalogLookup cat{ctx.script, ctx.textEncoding, std::nullopt};
    cat.loadCatalog(*ctx.outDir);

    auto addStatus = [&](std::string_view id, std::string_view name,
                         uint64_t durationMs, uint64_t tickMs,
                         int32_t hpTickDelta, float moveScale,
                         std::string_view controlFlag, std::string_view aiHint,
                         std::string_view vfx, std::string_view sfx,
                         std::string_view dmgType) {
      Json st(rapidjson::kObjectType);
      addStr(st, "id", id, a);
      addStr(st, "name", name, a);
      st.AddMember("tags", uint32_t(1), a);
      st.AddMember("stack_policy", uint32_t(0), a);
      st.AddMember("max_stacks", uint32_t(1), a);
      st.AddMember("duration_ms", uint64_t(durationMs), a);
      st.AddMember("tick_interval_ms", uint64_t(tickMs), a);
      st.AddMember("move_speed_scale", double(moveScale), a);
      st.AddMember("hp_tick_delta", hpTickDelta, a);
      if(!vfx.empty())         addStr(st, "vfx", vfx, a);
      if(!sfx.empty())         addStr(st, "sfx", sfx, a);
      if(controlFlag == "sleep" || controlFlag == "inflate") {
        Json immune(rapidjson::kArrayType);
        immune.PushBack(cat.constInt("GIL_PAL", 1), a);
        immune.PushBack(cat.constInt("GIL_KDF", 4), a);
        immune.PushBack(cat.constInt("GIL_DMT", 11), a);
        st.AddMember("immune_guilds", std::move(immune), a);
        }
      if(!aiHint.empty())      addStr(st, "ai_state_hint", aiHint, a);
      if(!controlFlag.empty()) addStr(st, "control_flag", controlFlag, a);
      if(!dmgType.empty())     addStr(st, "damage_type", dmgType, a);
      arr.PushBack(std::move(st), a);
      };

    const uint64_t tFreeze    = uint64_t(std::max(1, cat.constInt("SPL_TIME_FREEZE", 19))) * 1000u;
    const uint64_t tSleep     = uint64_t(std::max(1, cat.constInt("SPL_TIME_SLEEP", 30))) * 1000u;
    const uint64_t tFear      = uint64_t(std::max(1, cat.constInt("SPL_TIME_FEAR", 5))) * 1000u;
    const uint64_t tInflate   = uint64_t(std::max(1, cat.constInt("SPL_TIME_INFLATE", 19))) * 1000u;
    const uint64_t tSwarm     = uint64_t(std::max(1, cat.constInt("SPL_TIME_SWARM", 6))) * 1000u;
    const uint64_t tTentacle  = uint64_t(std::max(1, cat.constInt("SPL_TIME_GREENTENTACLE", 20))) * 1000u;
    const uint64_t tSuck      = uint64_t(std::max(1, cat.constInt("SPL_TIME_SUCKENERGY", 9))) * 1000u;
    const uint64_t tWhirl     = uint64_t(std::max(1, cat.constInt("SPL_TIME_WHIRLWIND", 10))) * 1000u;

    const int32_t dBurn       = -std::max(1, cat.constInt("SPL_MAGICBURN_DAMAGE_PER_SEC", 1));
    const int32_t dFreeze     = -std::max(1, cat.constInt("SPL_FREEZE_DAMAGE", 2));
    const int32_t dInflate    = -std::max(1, cat.constInt("SPL_INFLATE_DAMAGE", 5));
    const int32_t dSwarm      = -std::max(1, cat.constInt("SPL_SWARM_DAMAGE", 80));
    const int32_t dSuck       = -std::max(1, cat.constInt("SPL_SUCKENERGY_DAMAGE", 100));
    const int32_t dWhirl      = -std::max(1, cat.constInt("SPL_WHIRLWIND_DAMAGE", 1));

    addStatus("base_gothic:magic_freeze", "Magic Freeze", tFreeze, 1000, dFreeze, 0.f, "freeze", "ZS_MAGICFREEZE", "spellFX_IceCube", "MFX_ICECUBE_CAST", "magic");
    addStatus("base_gothic:magic_burn", "Magic Burn", 5000, 1000, dBurn, 1.f, "none", "ZS_MAGICBURN", "spellFX_Firestorm", {}, "fire");
    addStatus("base_gothic:magic_flee", "Magic Flee", tFear, 0, 0, 1.15f, "flee", "ZS_MAGICFLEE", "spellFX_Fear", "MFX_FEAR_CAST", "magic");
    addStatus("base_gothic:magic_sleep", "Magic Sleep", tSleep, 0, 0, 0.f, "sleep", "ZS_MAGICSLEEP", "spellFX_Sleep", "MFX_SLEEP_CAST", "magic");
    addStatus("base_gothic:magic_inflate", "Inflate", tInflate, 1000, dInflate, 0.f, "inflate", "ZS_INFLATE", "spellFX_Inflate", {}, "magic");
    addStatus("base_gothic:magic_swarm", "Swarm", tSwarm, 1000, dSwarm, 0.5f, "root", "ZS_SWARM", "spellFX_Swarm", {}, "magic");
    addStatus("base_gothic:magic_greententacle", "Green Tentacle", tTentacle, 0, 0, 0.f, "root", "ZS_GREENTENTACLE", "spellFX_Greententacle", {}, "magic");
    addStatus("base_gothic:magic_suckenergy", "Suck Energy", tSuck, 1000, dSuck, 0.f, "root", "ZS_SUCKENERGY", "spellFX_SuckEnergy_BloodFly", {}, "magic");
    addStatus("base_gothic:magic_whirlwind", "Whirlwind", tWhirl, 1000, dWhirl, 0.f, "whirlwind", "ZS_WHIRLWIND", "spellFX_Whirlwind", {}, "magic");
    addStatus("base_gothic:magic_shrink", "Shrink", 60000, 0, 0, 0.7f, "shrink", "ZS_MAGICSHRINK", "spellFX_Shrink", {}, "magic");
    addStatus("base_gothic:speed_boost", "Speed Boost", uint64_t(std::max(1000, cat.constInt("SPEED_BOOST", 15000))), 0, 0, 1.35f, "none", {}, {}, {}, {});
    }

  doc.AddMember("statuses", std::move(arr), a);
  writeJsonCompact(*ctx.outDir / "data" / "statuses.json", doc);
  }

bool exportEffectScripts(const ExportContext& ctx) {
  if(ctx.outDir == nullptr || ctx.script == nullptr)
    return false;

  CatalogLookup cat{ctx.script, ctx.textEncoding, std::nullopt};
  cat.loadCatalog(*ctx.outDir);

  const auto lstr = [&](std::string_view sym, std::string_view def = {}) {
    return escapeLuauString(cat.constStr(sym, def));
    };

  std::ostringstream itemsLuau;
  itemsLuau
    << "-- Auto-generated at import time by gothic-base-import (BaseGothicEffects).\n"
    << "-- Registers per-ID item hooks so unhooked declarative items incur 0 Watchdog wakeups.\n\n"
    << "local EYE_VISUAL = " << lstr("ITEM_EYE_CHARGED_VISUAL", "spellFX_INNOSEYE") << "\n"
    << "local EYE_GLOW = " << lstr("ITEM_EYE_CHARGED_GLOW", "spellFX_INNOSEYE_GLOW") << "\n"
    << "local EYE_QUAKE = " << lstr("ITEM_EYE_CHARGED_QUAKE", "spellFX_INNOSEYE_QUAKE") << "\n"
    << "local EYE_ANIM = " << lstr("ITEM_EYE_CHARGED_ANIMATION", "T_INNOSEYE_EQUIP") << "\n"
    << "local EYE_SOUND = " << lstr("ITEM_EYE_CHARGED_SOUND", "SFX_INNOSEYE_EQUIP") << "\n"
    << "local EYE_MSG = " << escapeLuauString([&]() {
         auto s = cat.constStr("ITEM_EYE_CHARGED_MESSAGE", "");
         return s.empty() ? cat.constStr("PRINT_INNOSEYE", "You feel a mysterious power.") : s;
       }()) << "\n"
    << "local EYE_DIS_VISUAL = " << lstr("ITEM_EYE_DISCHARGED_VISUAL", "spellFX_Fear") << "\n"
    << "local EYE_DIS_SOUND = " << lstr("ITEM_EYE_DISCHARGED_SOUND", "MFX_FEAR_CAST") << "\n"
    << "local PRINT_ORC_RING = " << lstr("PRINT_ORCELITERINGEQUIP", "Orcish curse weakens your strength!") << "\n"
    << "local PRINT_RANGER = " << lstr("PRINT_ADDON_SCISWEARINGRANGERRING", "Ring of the Water Ring equipped.") << "\n"
    << "local PRINT_NO_OPEN = " << lstr("PRINT_IRDORATHBOOKDOESNTOPEN", "This book refuses to open.") << "\n"
    << "local PRINT_HEALED = " << lstr("PRINT_FULLYHEALED", "Fully healed.") << "\n"
    << "local WISP_VFX = " << lstr("ITEM_WISP_VISUAL", "spellFX_LightStar_Blue") << "\n"
    << "local WISP_EQ_SFX = " << lstr("ITEM_WISP_EQUIP_SOUND", "SFX_HealObsession") << "\n"
    << "local WISP_UN_SFX = " << lstr("ITEM_WISP_UNEQUIP_SOUND", "SFX_HealObsession") << "\n"
    << "local DEATH_AMULET_LIGHT = " << lstr("ITEM_DEATH_AMULET_LIGHT", "spellFX_LightStar_Blue") << "\n"
    << "local DEATH_AMULET_QUAKE = " << lstr("ITEM_DEATH_AMULET_QUAKE", "spellFX_INNOSEYE_QUAKE") << "\n"
    << "local DEATH_AMULET_VISUAL = " << lstr("ITEM_DEATH_AMULET_VISUAL", "spellFX_INNOSEYE") << "\n"
    << "local DEATH_AMULET_ANIM = " << lstr("ITEM_DEATH_AMULET_ANIMATION", "T_INNOSEYE_EQUIP") << "\n"
    << "local DEATH_AMULET_SFX = " << lstr("ITEM_DEATH_AMULET_SOUND", "SFX_HealObsession") << "\n"
    << "local STRORDEX_MEGA = " << cat.constInt("STRORDEX_MEGADRINK", 15) << "\n\n"
    << "local function equipChargedEye(ctx)\n"
    << "  world.transaction(function(tx)\n"
    << "    if ctx.equip then\n"
    << "      tx:play_vfx(EYE_VISUAL, ctx.actor, ctx.actor)\n"
    << "      tx:play_vfx(EYE_GLOW, ctx.actor, ctx.actor)\n"
    << "      tx:play_vfx(EYE_QUAKE, ctx.actor, ctx.actor)\n"
    << "      tx:play_ani(ctx.actor, EYE_ANIM)\n"
    << "      tx:standup(ctx.actor, false)\n"
    << "      tx:play_sound(EYE_SOUND)\n"
    << "      tx:print_screen(EYE_MSG, -1, -1, \"FONT_OLD_20_WHITE.TGA\", 2)\n"
    << "    end\n"
    << "  end)\n"
    << "  return true\n"
    << "end\n"
    << "hooks.register(\"item.equip\", \"base_gothic:itmi_innoseye_mis\", equipChargedEye)\n"
    << "hooks.register(\"item.unequip\", \"base_gothic:itmi_innoseye_mis\", equipChargedEye)\n\n"
    << "hooks.register(\"item.equip\", \"base_gothic:itmi_innoseye_discharged_mis\", function(ctx)\n"
    << "  world.transaction(function(tx)\n"
    << "    tx:play_vfx(EYE_DIS_VISUAL, ctx.actor, ctx.actor)\n"
    << "    tx:play_sound(EYE_DIS_SOUND)\n"
    << "  end)\n"
    << "  return true\n"
    << "end)\n\n"
    << "hooks.register(\"item.equip\", \"base_gothic:itmi_innoseye_broken_mis\", function(ctx)\n"
    << "  world.transaction(function(tx)\n"
    << "    tx:play_vfx(\"spellFX_Fear\", ctx.actor, ctx.actor)\n"
    << "    tx:play_sound(\"MFX_FEAR_CAST\")\n"
    << "  end)\n"
    << "  return true\n"
    << "end)\n\n"
    << "hooks.register(\"item.equip\", \"base_gothic:itam_amulettofdeath_mis\", function(ctx)\n"
    << "  if ctx.equip then\n"
    << "    world.transaction(function(tx)\n"
    << "      tx:play_vfx(DEATH_AMULET_LIGHT, ctx.actor, ctx.actor)\n"
    << "      tx:play_vfx(DEATH_AMULET_QUAKE, ctx.actor, ctx.actor)\n"
    << "      tx:play_vfx(DEATH_AMULET_VISUAL, ctx.actor, ctx.actor)\n"
    << "      tx:play_ani(ctx.actor, DEATH_AMULET_ANIM)\n"
    << "      tx:standup(ctx.actor, false)\n"
    << "      tx:play_sound(DEATH_AMULET_SFX)\n"
    << "    end)\n"
    << "  end\n"
    << "  return true\n"
    << "end)\n\n"
    << "local function equipOrcRing(ctx)\n"
    << "  world.transaction(function(tx)\n"
    << "    tx:modify_attr(ctx.actor, \"str\", ctx.equip and -20 or 20)\n"
    << "    if ctx.equip then tx:toast(PRINT_ORC_RING) end\n"
    << "  end)\n"
    << "  return true\n"
    << "end\n"
    << "hooks.register(\"item.equip\", \"base_gothic:itri_orcelitering\", equipOrcRing)\n"
    << "hooks.register(\"item.unequip\", \"base_gothic:itri_orcelitering\", equipOrcRing)\n\n"
    << "local function equipRangerRing(ctx)\n"
    << "  if not query.is_player(ctx.actor) then return true end\n"
    << "  if ctx.equip then\n"
    << "    if (bridge.get_int(\"ENTERED_ADDONWORLD\") or 0) == 0 and query.item_count(ctx.actor, \"base_gothic:itri_ranger_addon\") == 0 then\n"
    << "      bridge.set_int(\"RANGERRINGISLARESRING\", 1)\n"
    << "    end\n"
    << "    bridge.set_int(\"SCISWEARINGRANGERRING\", 1)\n"
    << "    world.transaction(function(tx) tx:toast(PRINT_RANGER) end)\n"
    << "  else\n"
    << "    if (bridge.get_int(\"SC_ISRANGER\") or 0) == 0 then\n"
    << "      bridge.set_int(\"SCISWEARINGRANGERRING\", 0)\n"
    << "    end\n"
    << "    bridge.set_int(\"RANGERRINGISLARESRING\", 0)\n"
    << "  end\n"
    << "  return true\n"
    << "end\n"
    << "for _, id in ipairs({\"base_gothic:itri_ranger_addon\", \"base_gothic:itri_ranger_lares_addon\", \"base_gothic:itri_lancering\"}) do\n"
    << "  hooks.register(\"item.equip\", id, equipRangerRing)\n"
    << "  hooks.register(\"item.unequip\", id, equipRangerRing)\n"
    << "end\n\n"
    << "local function equipMagicStaff(ctx)\n"
    << "  if not query.is_player(ctx.actor) then return true end\n"
    << "  world.transaction(function(tx)\n"
    << "    tx:modify_attr(ctx.actor, \"mana_max\", ctx.equip and 20 or -20)\n"
    << "    if ctx.equip then\n"
    << "      tx:modify_attr(ctx.actor, \"mana\", 20)\n"
    << "    else\n"
    << "      local cur = query.attr(ctx.actor, \"mana\")\n"
    << "      tx:modify_attr(ctx.actor, \"mana\", -math.min(cur, 20))\n"
    << "    end\n"
    << "  end)\n"
    << "  return true\n"
    << "end\n"
    << "hooks.register(\"item.equip\", \"base_gothic:itmw_addon_stab02\", equipMagicStaff)\n"
    << "hooks.register(\"item.unequip\", \"base_gothic:itmw_addon_stab02\", equipMagicStaff)\n\n"
    << "local function equipWisp(ctx)\n"
    << "  if not query.is_player(ctx.actor) then return true end\n"
    << "  if ctx.equip and (bridge.get_int(\"EQUIP_WISPDETECTOR_ONETIME\") or 0) == 0 then\n"
    << "    bridge.set_int(\"PLAYER_TALENT_WISPDETECTOR\", 1)\n"
    << "    bridge.set_int(\"WISPSEARCHING\", bridge.get_int(\"WISPSEARCH_NF\") or 1)\n"
    << "    bridge.set_int(\"EQUIP_WISPDETECTOR_ONETIME\", 1)\n"
    << "  end\n"
    << "  world.transaction(function(tx)\n"
    << "    if ctx.equip then\n"
    << "      tx:play_vfx(WISP_VFX, ctx.actor, ctx.actor)\n"
    << "      tx:play_sound(WISP_EQ_SFX)\n"
    << "    else\n"
    << "      tx:play_sound(WISP_UN_SFX)\n"
    << "    end\n"
    << "  end)\n"
    << "  return true\n"
    << "end\n"
    << "hooks.register(\"item.equip\", \"base_gothic:itam_addon_wispdetector\", equipWisp)\n"
    << "hooks.register(\"item.unequip\", \"base_gothic:itam_addon_wispdetector\", equipWisp)\n\n"
    << R"luau(
-- Data reload runs this script again after patches have been applied.
local ATR_MANAMAX = 3
local penalty = query.rules().crime.beliar_penalty
local curseMessage = query.string("base_gothic:print_addon_beliarscourse_missing")
if curseMessage == "" then curseMessage = "Beliar's curse prevents equipping this weapon" end
hooks.register("item.equip_rejected", function(ctx)
  if ctx.reason ~= "attribute" or ctx.attribute ~= ATR_MANAMAX or ctx.required ~= 666666 then
    return false
  end
  local hp = query.attr(ctx.actor, "hp")
  local remaining = math.max(penalty.min_hp, math.floor(hp * penalty.hp_num / math.max(1, penalty.hp_den)))
  local ok = world.transaction(function(tx)
    if remaining < hp then
      tx:play_vfx(penalty.vfx ~= "" and penalty.vfx or "spellFX_BELIARSRAGE", ctx.actor, ctx.actor)
      tx:modify_attr(ctx.actor, "hp", remaining - hp)
    end
    if ctx.is_player then tx:print_notice(curseMessage) end
  end)
  return ok
end)

)luau"
    << "local function equipBeliarWeapon(ctx)\n"
    << "  if not query.is_player(ctx.actor) then return true end\n"
    << "  bridge.set_int(\"BELIARWEAPON_EQUIPPED\", ctx.equip and 1 or 0)\n"
    << "  if ctx.equip then\n"
    << "    world.transaction(function(tx)\n"
    << "      tx:play_vfx(\"spellFX_BELIARSRAGE\", ctx.actor, ctx.actor)\n"
    << "    end)\n"
    << "  end\n"
    << "  return true\n"
    << "end\n"
    << "for i = 1, 20 do\n"
    << "  local s = string.format(\"%02d\", i)\n"
    << "  hooks.register(\"item.equip\", \"base_gothic:itmw_beliarweapon_1h_\" .. s, equipBeliarWeapon)\n"
    << "  hooks.register(\"item.unequip\", \"base_gothic:itmw_beliarweapon_1h_\" .. s, equipBeliarWeapon)\n"
    << "  hooks.register(\"item.equip\", \"base_gothic:itmw_beliarweapon_2h_\" .. s, equipBeliarWeapon)\n"
    << "  hooks.register(\"item.unequip\", \"base_gothic:itmw_beliarweapon_2h_\" .. s, equipBeliarWeapon)\n"
    << "end\n"
    << "hooks.register(\"item.equip\", \"base_gothic:itmw_beliarweapon_raven\", equipBeliarWeapon)\n"
    << "hooks.register(\"item.unequip\", \"base_gothic:itmw_beliarweapon_raven\", equipBeliarWeapon)\n\n"
    << "hooks.register(\"item.use_effect\", \"base_gothic:itpl_speed_herb_01\", function(ctx)\n"
    << "  world.transaction(function(tx) tx:apply_status(ctx.actor, \"base_gothic:speed_boost\") end)\n"
    << "  return true\n"
    << "end)\n\n"
    << "hooks.register(\"item.use_effect\", \"base_gothic:itpo_speed\", function(ctx)\n"
    << "  world.transaction(function(tx) tx:apply_status(ctx.actor, \"base_gothic:speed_boost\") end)\n"
    << "  return true\n"
    << "end)\n\n"
    << "hooks.register(\"item.use_effect\", \"base_gothic:itpo_megadrink\", function(ctx)\n"
    << "  world.transaction(function(tx)\n"
    << "    local strVal = query.attr(ctx.actor, \"str\")\n"
    << "    local dexVal = query.attr(ctx.actor, \"dex\")\n"
    << "    tx:modify_attr(ctx.actor, (strVal < dexVal) and \"dex\" or \"str\", STRORDEX_MEGA)\n"
    << "    tx:play_sound(\"LevelUp\")\n"
    << "  end)\n"
    << "  return true\n"
    << "end)\n\n"
    << "hooks.register(\"item.use_effect\", \"base_gothic:itpo_addon_geist_02\", function(ctx)\n"
    << "  if not query.is_player(ctx.actor) then return true end\n"
    << "  local xp = bridge.get_int(\"XP_AMBIENT\")\n"
    << "  if not xp or xp <= 0 then xp = 50 end\n"
    << "  world.transaction(function(tx) tx:add_xp(ctx.actor, xp * 5) end)\n"
    << "  return true\n"
    << "end)\n\n"
    << "hooks.register(\"item.use_effect\", \"base_gothic:itat_sting\", function(ctx)\n"
    << "  local bonus = bridge.get_int(\"BLOODFLY_BONUS\") or 0\n"
    << "  if (bridge.get_int(\"KNOWS_BLOODFLY\") or 0) == 1 and bonus <= 10 then\n"
    << "    world.transaction(function(tx)\n"
    << "      local need = math.max(0, query.attr(ctx.actor, \"hp_max\") - query.attr(ctx.actor, \"hp\"))\n"
    << "      if need > 0 then tx:modify_attr(ctx.actor, \"hp\", need) end\n"
    << "      tx:toast(PRINT_HEALED)\n"
    << "    end)\n"
    << "    bridge.set_int(\"BLOODFLY_BONUS\", bonus + 1)\n"
    << "  end\n"
    << "  return true\n"
    << "end)\n\n"
    << "hooks.register(\"item.use_effect\", \"base_gothic:itwr_xardasbookforpyrokar_mis\", function(ctx)\n"
    << "  world.transaction(function(tx)\n"
    << "    tx:toast(PRINT_NO_OPEN)\n"
    << "    tx:play_vfx(\"spellFX_Fear\", ctx.actor, ctx.actor)\n"
    << "    tx:play_sound(\"MFX_FEAR_CAST\")\n"
    << "  end)\n"
    << "  return true\n"
    << "end)\n\n"
    << "local function regGoldPocket(id, amount)\n"
    << "  hooks.register(\"item.use_effect\", id, function(ctx)\n"
    << "    world.transaction(function(tx)\n"
    << "      tx:give_item(ctx.actor, \"base_gothic:itmi_gold\", amount)\n"
    << "      tx:play_sound(\"Geldbeutel\")\n"
    << "    end)\n"
    << "    return true\n"
    << "  end)\n"
    << "end\n"
    << "regGoldPocket(\"base_gothic:itse_goldpocket25\", 25)\n"
    << "regGoldPocket(\"base_gothic:itse_goldpocket50\", 50)\n"
    << "regGoldPocket(\"base_gothic:itse_goldpocket100\", 100)\n\n"
    << "local function regStoneplate(id, level, stat, delta, isTalent)\n"
    << "  hooks.register(\"item.use_effect\", id, function(ctx)\n"
    << "    if query.talent(ctx.actor, \"foreignlanguage\") < level then\n"
    << "      world.transaction(function(tx) tx:give_item(ctx.actor, id, 1) end)\n"
    << "      return true\n"
    << "    end\n"
    << "    world.transaction(function(tx)\n"
    << "      if isTalent then\n"
    << "        tx:modify_talent(ctx.actor, stat, delta)\n"
    << "      else\n"
    << "        tx:modify_attr(ctx.actor, stat, delta)\n"
    << "        if stat == \"hp_max\" then tx:modify_attr(ctx.actor, \"hp\", delta) end\n"
    << "        if stat == \"mana_max\" then tx:modify_attr(ctx.actor, \"mana\", delta) end\n"
    << "      end\n"
    << "    end)\n"
    << "    return true\n"
    << "  end)\n"
    << "end\n";

  static constexpr struct { const char* id; int lvl; const char* stat; int delta; bool tal; } kStones[] = {
    {"itwr_strstoneplate", 1, "str", 2, false}, {"itwr_strstoneplate", 2, "str", 4, false}, {"itwr_strstoneplate", 3, "str", 6, false},
    {"itwr_dexstoneplate", 1, "dex", 2, false}, {"itwr_dexstoneplate", 2, "dex", 4, false}, {"itwr_dexstoneplate", 3, "dex", 6, false},
    {"itwr_hitpointstoneplate", 1, "hp_max", 5, false}, {"itwr_hitpointstoneplate", 2, "hp_max", 10, false}, {"itwr_hitpointstoneplate", 3, "hp_max", 15, false},
    {"itwr_manastoneplate", 1, "mana_max", 2, false}, {"itwr_manastoneplate", 2, "mana_max", 4, false}, {"itwr_manastoneplate", 3, "mana_max", 6, false},
    {"itwr_onehstoneplate", 1, "1h", 2, true}, {"itwr_onehstoneplate", 2, "1h", 4, true}, {"itwr_onehstoneplate", 3, "1h", 6, true},
    {"itwr_twohstoneplate", 1, "2h", 2, true}, {"itwr_twohstoneplate", 2, "2h", 4, true}, {"itwr_twohstoneplate", 3, "2h", 6, true},
    {"itwr_bowstoneplate", 1, "bow", 2, true}, {"itwr_bowstoneplate", 2, "bow", 4, true}, {"itwr_bowstoneplate", 3, "bow", 6, true},
    {"itwr_crsbowstoneplate", 1, "crossbow", 2, true}, {"itwr_crsbowstoneplate", 2, "crossbow", 4, true}, {"itwr_crsbowstoneplate", 3, "crossbow", 6, true},
    };
  for(const auto& s : kStones)
    itemsLuau << "regStoneplate(\"base_gothic:" << s.id << s.lvl << "_addon\", " << s.lvl << ", \"" << s.stat << "\", " << s.delta << ", " << (s.tal ? "true" : "false") << ")\n";
  itemsLuau << "\n"
    << "hooks.register(\"item.use_effect\", \"base_gothic:itpl_swampherb\", function(ctx)\n"
    << "  if query.is_player(ctx.actor) then\n"
    << "    world.transaction(function(tx) tx:play_vfx(\"SLOW_TIME\", ctx.actor, ctx.actor) end)\n"
    << "  end\n"
    << "  return true\n"
    << "end)\n\n"
    << "hooks.register(\"item.use_effect\", \"base_gothic:itmi_zeitspalt_addon\", function(ctx)\n"
    << "  if query.is_player(ctx.actor) then\n"
    << "    world.transaction(function(tx) tx:play_vfx(\"spellFX_BELIARSRAGE\", ctx.actor, ctx.actor) end)\n"
    << "  end\n"
    << "  return true\n"
    << "end)\n\n"
    << "hooks.register(\"item.use_effect\", \"base_gothic:itmi_rake\", function(ctx)\n"
    << "  return true\n"
    << "end)\n\n"
    << "for _, lp in ipairs({2, 3, 5, 8}) do\n"
    << "  hooks.register(\"item.use_effect\", \"base_gothic:itwr_addon_booklp\" .. lp, function(ctx)\n"
    << "    world.transaction(function(tx) tx:play_sound(\"LevelUp\"); tx:modify_attr(ctx.actor, \"lp\", lp) end)\n"
    << "    return true\n"
    << "  end)\n"
    << "end\n"
    << "for _, xp in ipairs({250, 500, 1000}) do\n"
    << "  hooks.register(\"item.use_effect\", \"base_gothic:itwr_addon_bookxp\" .. xp, function(ctx)\n"
    << "    world.transaction(function(tx) tx:add_xp(ctx.actor, xp) end)\n"
    << "    return true\n"
    << "  end)\n"
    << "end\n\n"
    << "hooks.register(\"item.use_effect\", \"base_gothic:itse_hannasbeutel\", function(ctx)\n"
    << "  world.transaction(function(tx)\n"
    << "    tx:give_item(ctx.actor, \"base_gothic:itke_lockpick\", 10)\n"
    << "    tx:give_item(ctx.actor, \"base_gothic:itke_thieftreasure\", 1)\n"
    << "  end)\n"
    << "  return true\n"
    << "end)\n\n"
    << "hooks.register(\"item.use_effect\", \"base_gothic:itse_xardasnotfallbeutel_mis\", function(ctx)\n"
    << "  world.transaction(function(tx)\n"
    << "    tx:give_item(ctx.actor, \"base_gothic:itwr_xardasermahnungfueridioten_mis\", 1)\n"
    << "    tx:give_item(ctx.actor, \"base_gothic:itmi_innoseye_discharged_mis\", 1)\n"
    << "  end)\n"
    << "  return true\n"
    << "end)\n\n"
    << "local function useDeathPotion(ctx)\n"
    << "  world.transaction(function(tx)\n"
    << "    tx:play_vfx(\"spellFX_LIGHTSTAR_BLUE\", ctx.actor, ctx.actor)\n"
    << "    tx:play_sound(\"SFX_HealObsession\")\n"
    << "  end)\n"
    << "  return true\n"
    << "end\n"
    << "hooks.register(\"item.use_effect\", \"base_gothic:itpo_potionofdeath_01_mis\", useDeathPotion)\n"
    << "hooks.register(\"item.use_effect\", \"base_gothic:itpo_potionofdeath_02_mis\", useDeathPotion)\n";

  std::ostringstream spellsLuau;
  spellsLuau
    << "-- Auto-generated at import time by gothic-base-import (BaseGothicEffects).\n"
    << "-- Stock G2 spells execute via declarative data/spells.json + SpellRuntime (0 Watchdog wakeups).\n"
    << "-- Addon mods can register per-ID `spell.mana`, `spell.cast`, or `spell.execute` hooks for any `base_gothic:spell_*`.\n";

  writeTextFile(*ctx.outDir / "scripts" / "items.luau", itemsLuau.str());
  writeTextFile(*ctx.outDir / "scripts" / "spells.luau", spellsLuau.str());
  return true;
  }

} // namespace BaseGothicEffects
