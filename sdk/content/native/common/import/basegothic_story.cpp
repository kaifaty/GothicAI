#include "basegothic_story.h"

#include "daedalus/script.h"
#include "definitionjson.h"
#include "game/definitions/dialoginfodata.h"
#include "game/definitions/nativebasecatalog.h"
#include "game/definitions/questclosuredata.h"
#include "game/definitions/stockstoryprograms.h"
#include "game/rpgvocabulary.h"
#include "placementdefinitions.h"
#include "stocklanguage.h"
#include "utils/ascii.h"
#include "utils/codepage.h"
#include "utils/utf8.h"
#include "world/records/npcrecord.h"

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace fs = std::filesystem;

namespace BaseGothicStory {

namespace {

using Json = rapidjson::Value;

void addStr(Json& obj, const char* key, std::string_view val, rapidjson::Document::AllocatorType& a) {
  obj.AddMember(Json(key, a), Json(val.data(), rapidjson::SizeType(val.size()), a), a);
  }

void writeJsonCompact(const fs::path& path, const rapidjson::Document& doc) {
  fs::create_directories(path.parent_path());
  rapidjson::StringBuffer buf;
  rapidjson::Writer<rapidjson::StringBuffer> writer(buf);
  doc.Accept(writer);
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if(!out)
    throw std::runtime_error("base_gothic story export: cannot write " + path.string());
  out.write(buf.GetString(), std::streamsize(buf.GetSize()));
  }

std::string upperAscii(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for(char c : s)
    out.push_back(char(std::toupper(static_cast<unsigned char>(c))));
  return out;
  }

std::string sanitizeLocalId(std::string_view raw, std::string_view fallback) {
  std::string out;
  out.reserve(raw.size() + 12);
  for(char c : raw) {
    const unsigned char uc = static_cast<unsigned char>(c);
    if(std::isalnum(uc) || c == '_' || c == '-' || c == '.')
      out.push_back(char(std::tolower(uc)));
    else if(c == ' ' || c == ':' || c == '/' || c == '\\')
      out.push_back('_');
    }
  while(!out.empty() && !std::isalnum(static_cast<unsigned char>(out.front())))
    out.erase(out.begin());
  if(out.empty())
    out = std::string(fallback);
  return "base_gothic:" + out;
  }

std::string makeUniqueCanonicalId(std::string_view raw, std::unordered_set<std::string>& seen,
                                  std::string_view fallback) {
  std::string base = sanitizeLocalId(raw, fallback);
  if(seen.insert(base).second)
    return base;
  for(uint32_t i = 2; ; ++i) {
    std::string cand = base + "_" + std::to_string(i);
    if(seen.insert(cand).second)
      return cand;
    }
  }

int32_t readClosureNumber(const daedalus::DaedalusScript& script, const QuestClosureData::Number& n) {
  if(const auto* iv = std::get_if<int32_t>(&n))
    return *iv;
  if(const auto* sv = std::get_if<uint32_t>(&n)) {
    if(const auto* sym = script.find_symbol_by_index(*sv);
       sym != nullptr && sym->type() == daedalus::DaedalusDataType::INT && sym->count() >= 1)
      return sym->get_int(0);
    }
  return 0;
  }

std::string decodeStringSymbol(const daedalus::DaedalusScript& script, const NativeBaseCatalog::Profile& profile,
                               std::string_view symName, std::string_view fallback) {
  if(const auto* sym = script.find_symbol_by_name(std::string(symName));
     sym != nullptr && sym->type() == daedalus::DaedalusDataType::STRING && sym->count() >= 1) {
    const std::string decoded = GothicText::fromLegacy(profile.textEncoding, sym->get_string(0));
    if(!decoded.empty())
      return decoded;
    }
  return std::string(fallback);
  }

} // namespace

void exportQuests(const ExportContext& ctx) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  if(ctx.outDir != nullptr && ctx.script != nullptr && ctx.profile != nullptr) {
    const fs::path& out = *ctx.outDir;
    std::unordered_set<std::string> seenIds;
    std::set<std::string> topicSymbols;

    struct ClosureMeta {
      int32_t              closeOnChapter = 0;
      std::string          closeStatus    = "obsolete";
      std::vector<int32_t> excludeGuilds;
      };
    std::unordered_map<std::string, ClosureMeta> closureByTopic;

    if(fs::is_regular_file(QuestClosureData::section(out, ctx.sha))) {
      const auto groups = QuestClosureData::read(out, ctx.sha);
      for(const auto& grp : groups) {
        for(const auto& row : grp.rows) {
          if(const auto* sym = ctx.script->find_symbol_by_index(row.topic)) {
            topicSymbols.insert(sym->name());
            // values[2] in B_CloseTopic(topic, status, chapter, logStatus) holds chapter threshold when >0
            const int32_t v0 = readClosureNumber(*ctx.script, row.values[0]);
            const int32_t v1 = readClosureNumber(*ctx.script, row.values[1]);
            const int32_t v2 = readClosureNumber(*ctx.script, row.values[2]);
            ClosureMeta& m = closureByTopic[sym->name()];
            if(v1 >= 2 && v1 <= 6)
              m.closeOnChapter = (m.closeOnChapter == 0) ? v1 : std::min(m.closeOnChapter, v1);
            else if(v2 >= 2 && v2 <= 6)
              m.closeOnChapter = (m.closeOnChapter == 0) ? v2 : std::min(m.closeOnChapter, v2);
            if(v0 == 3)
              m.closeStatus = "failed";
            else if(v0 == 4)
              m.closeStatus = "obsolete";
            }
          }
        if(grp.guildRule) {
          if(const auto* sym = ctx.script->find_symbol_by_index(grp.guildRule->topic)) {
            topicSymbols.insert(sym->name());
            ClosureMeta& m = closureByTopic[sym->name()];
            if(m.closeOnChapter == 0)
              m.closeOnChapter = 2;
            for(uint32_t gSymIdx : grp.guildRule->excluded) {
              if(const auto* gSym = ctx.script->find_symbol_by_index(gSymIdx);
                 gSym != nullptr && gSym->type() == daedalus::DaedalusDataType::INT && gSym->count() >= 1)
                m.excludeGuilds.push_back(gSym->get_int(0));
              }
            }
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
      const std::string title = decodeStringSymbol(*ctx.script, *ctx.profile, symName, symName);
      Json obj(rapidjson::kObjectType);
      addStr(obj, "id", cid, a);
      addStr(obj, "title", title, a);
      addStr(obj, "section", "mission", a);
      addStr(obj, "topic_symbol", symName, a);
      if(auto cIt = closureByTopic.find(symName); cIt != closureByTopic.end() && cIt->second.closeOnChapter > 0) {
        obj.AddMember("close_on_chapter", cIt->second.closeOnChapter, a);
        addStr(obj, "close_status", cIt->second.closeStatus, a);
        if(!cIt->second.excludeGuilds.empty()) {
          Json gArr(rapidjson::kArrayType);
          for(int32_t g : cIt->second.excludeGuilds)
            gArr.PushBack(g, a);
          obj.AddMember("close_exclude_guilds", std::move(gArr), a);
          }
        }
      arr.PushBack(std::move(obj), a);
      }
    }

  doc.AddMember("quests", std::move(arr), a);
  if(ctx.outDir != nullptr)
    writeJsonCompact(*ctx.outDir / "data" / "quests.json", doc);
  }

void exportDialogs(const ExportContext& ctx) {
  rapidjson::Document doc(rapidjson::kObjectType);
  rapidjson::Document bindings(rapidjson::kObjectType);
  Json sources(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  if(ctx.outDir != nullptr && ctx.script != nullptr && ctx.npcByIdx != nullptr && ctx.dialogByIdx != nullptr) {
    if(const auto rows = DialogInfoData::load(*ctx.outDir, ctx.sha)) {
      std::unordered_set<std::string> seenIds;
      for(const auto& [dlgIdx, writes] : *rows) {
        auto dlgIt = ctx.dialogByIdx->find(dlgIdx);
        const std::string dlgSym = (dlgIt != ctx.dialogByIdx->end()) ? dlgIt->second : ("C_INFO_" + std::to_string(dlgIdx));
        const std::string cid = makeUniqueCanonicalId(dlgSym, seenIds, "dialog");

        std::string npcSym = "AMBIENT";
        std::string title = dlgSym;
        std::string condSym;
        std::string infoSym;
        int32_t nr = 0;
        bool important = false;
        bool permanent = false;
        bool trade = false;

        for(const auto& w : writes) {
          if(w.member >= DialogInfoData::memberNames.size())
            continue;
          const auto member = DialogInfoData::memberNames[w.member];
          if(member == "C_INFO.NPC") {
            if(const auto* iv = std::get_if<int32_t>(&w.value); iv != nullptr && *iv >= 0) {
              if(auto nIt = ctx.npcByIdx->find(uint32_t(*iv)); nIt != ctx.npcByIdx->end())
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
            } else if(member == "C_INFO.TRADE") {
            if(const auto* iv = std::get_if<int32_t>(&w.value))
              trade = (*iv != 0);
            } else if(member == "C_INFO.CONDITION") {
            if(const auto* iv = std::get_if<int32_t>(&w.value); iv != nullptr && *iv > 0) {
              if(const auto* sym = ctx.script->find_symbol_by_index(uint32_t(*iv)))
                condSym = sym->name();
              }
            } else if(member == "C_INFO.INFORMATION") {
            if(const auto* iv = std::get_if<int32_t>(&w.value); iv != nullptr && *iv > 0) {
              if(const auto* sym = ctx.script->find_symbol_by_index(uint32_t(*iv)))
                infoSym = sym->name();
              }
            } else if(member == "C_INFO.DESCRIPTION") {
            if(const auto* sv = std::get_if<std::string>(&w.value); sv != nullptr && !sv->empty())
              title = *sv;
            else if(const auto* lv = std::get_if<DialogInfoData::Lesson>(&w.value); lv != nullptr && !lv->title.empty())
              title = lv->title;
            }
          }

        Json obj(rapidjson::kObjectType);
        addStr(obj, "id", cid, a);
        sources.AddMember(Json(cid.c_str(), bindings.GetAllocator()), Json(dlgIdx), bindings.GetAllocator());
        addStr(obj, "npc", npcSym, a);
        addStr(obj, "title", title, a);
        obj.AddMember("nr", nr, a);
        obj.AddMember("important", important, a);
        obj.AddMember("permanent", permanent, a);
        if(trade)
          obj.AddMember("trade", true, a);
        if(!condSym.empty())
          addStr(obj, "condition_symbol", condSym, a);
        if(!infoSym.empty())
          addStr(obj, "info_symbol", infoSym, a);
        arr.PushBack(std::move(obj), a);
        }
      }
    }

  doc.AddMember("dialogs", std::move(arr), a);
  if(ctx.outDir == nullptr)
    return;
  writeJsonCompact(*ctx.outDir / "data" / "dialogs.json", doc);

  // Package data is hashed into existing saves. Keep private program links outside it.
  auto& alloc = bindings.GetAllocator();
  bindings.AddMember("dialogs", std::move(sources), alloc);
  addStr(bindings, "chapter_global", "KAPITEL", alloc);
  addStr(bindings, "chapter_transition", "B_KAPITELWECHSEL", alloc);
  auto cost = [&](const char* key, std::string fn, const char* argument, bool skill,
                  std::initializer_list<std::tuple<int, int, const char*>> training) {
    Json op(rapidjson::kObjectType), slots(rapidjson::kArrayType);
    addStr(op, "function", fn, alloc);
    addStr(op, "actor", fn + ".OTH", alloc);
    addStr(op, "argument", fn + argument, alloc);
    addStr(op, "result", fn + ".KOSTEN", alloc);
    if(skill)
      addStr(op, "skill", fn + ".SKILL", alloc);
    for(const auto& [id, index, attribute] : training) {
      Json slot(rapidjson::kObjectType);
      slot.AddMember("id", id, alloc);
      slot.AddMember("aivar", index, alloc);
      addStr(slot, "attribute", attribute, alloc);
      slots.PushBack(std::move(slot), alloc);
      }
    op.AddMember("training", std::move(slots), alloc);
    bindings.AddMember(Json(key, alloc), std::move(op), alloc);
    };
  cost("attribute_cost", "B_GETLEARNCOSTATTRIBUTE", ".ATTRIBUT", false,
       {{ATR_STRENGTH,81,"str"}, {ATR_DEXTERITY,82,"dex"}, {ATR_MANAMAX,83,"mana_max"}});
  cost("talent_cost", "B_GETLEARNCOSTTALENT", ".TALENT", true,
       {{TALENT_1H,84,""}, {TALENT_2H,85,""}, {TALENT_BOW,86,""}, {TALENT_CROSSBOW,87,""}});
  writeJsonCompact(*ctx.outDir / "definitions" / "story-bindings.json", bindings);
  }

void exportAmbientDialogs(const ExportContext& ctx) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  // Canonical Gothic II B_AssignAmbientInfos selectors (guild, npc_type bitmask, voice, suffix).
  constexpr uint32_t kAmbient    = 1u << uint32_t(NpcType::G2_AMBIENT);
  constexpr uint32_t kOldCamp    = 1u << uint32_t(NpcType::G2_OC_AMBIENT);
  constexpr uint32_t kBanditCamp = 1u << uint32_t(NpcType::G2_BL_AMBIENT);
  constexpr uint32_t kValley     = 1u << uint32_t(NpcType::G2_TAL_AMBIENT);
  constexpr int32_t  kAnyVoice   = -1;
  static constexpr struct Selector {
    int32_t          guild;
    uint32_t         types;
    int32_t          voice;
    std::string_view suffix;
    } kSelectors[] = {
    {3,  kAmbient,                1,         "VLK_1"},
    {3,  kAmbient,                6,         "VLK_6"},
    {3,  kAmbient,                8,         "VLK_8"},
    {3,  kAmbient,                16,        "VLK_16"},
    {3,  kAmbient,                17,        "VLK_17"},
    {2,  kAmbient,                6,         "MIL_6"},
    {2,  kAmbient,                7,         "MIL_7"},
    {2,  kOldCamp,                1,         "OCVLK_1"},
    {2,  kOldCamp,                6,         "OCVLK_6"},
    {1,  kAmbient,                4,         "PAL_4"},
    {1,  kAmbient,                9,         "PAL_9"},
    {1,  kAmbient,                12,        "PAL_12"},
    {1,  kOldCamp,                4,         "OCPAL_4"},
    {1,  kOldCamp,                9,         "OCPAL_9"},
    {8,  kAmbient,                1,         "BAU_1"},
    {8,  kAmbient,                7,         "BAU_7"},
    {8,  kAmbient,                13,        "BAU_13"},
    {8,  kAmbient,                16,        "BAU_16"},
    {7,  kAmbient,                6,         "SLD_6"},
    {7,  kAmbient,                7,         "SLD_7"},
    {5,  kAmbient,                3,         "NOV_3"},
    {5,  kAmbient,                8,         "NOV_8"},
    {13, kAmbient,                6,         "ADDON_PIR_6"},
    {13, kAmbient,                7,         "ADDON_PIR_7"},
    {12, kAmbient,                1,         "OUT_1"},
    {12, kAmbient,                7,         "OUT_7"},
    {12, kAmbient,                13,        "OUT_13"},
    {12, kOldCamp,                4,         "OWPAL_4"},
    {10, kAmbient | kOldCamp,     1,         "STRF_1"},
    {10, kAmbient | kOldCamp,     13,        "STRF_13"},
    {10, kBanditCamp,             kAnyVoice, "ADDON_SKLAVEN_3"},
    {9,  kAmbient | kOldCamp,     1,         "BDT_1"},
    {9,  kAmbient | kOldCamp,     13,        "BDT_13"},
    {9,  kBanditCamp,             1,         "ADDON_BL_BDT_1"},
    {9,  kBanditCamp,             13,        "ADDON_BL_BDT_13"},
    {9,  kValley,                 1,         "ADDON_TAL_BDT_1"},
    {9,  kValley,                 13,        "ADDON_TAL_BDT_13"},
    {11, kAmbient | kOldCamp,     19,        ""},
    };

  std::optional<DialogInfoData::AmbientBindings> ambientData;
  if(ctx.outDir != nullptr && !ctx.sha.empty())
    ambientData = DialogInfoData::loadAmbient(*ctx.outDir, ctx.sha);

  for(const auto& sel : kSelectors) {
    Json obj(rapidjson::kObjectType);
    obj.AddMember("guild", sel.guild, a);
    obj.AddMember("npc_types", sel.types, a);
    obj.AddMember("voice", sel.voice, a);
    addStr(obj, "suffix", sel.suffix, a);
    Json topics(rapidjson::kArrayType);
    if(ambientData && !sel.suffix.empty()) {
      const std::string key = std::string("B_ASSIGNAMBIENTINFOS_").append(sel.suffix);
      if(const auto it = ambientData->find(key); it != ambientData->end()) {
        for(uint32_t topicId : it->second.topics) {
          if(ctx.dialogByIdx != nullptr) {
            if(const auto dIt = ctx.dialogByIdx->find(topicId); dIt != ctx.dialogByIdx->end())
              topics.PushBack(Json(dIt->second.c_str(), rapidjson::SizeType(dIt->second.size()), a), a);
            else
              topics.PushBack(topicId, a);
            } else {
            topics.PushBack(topicId, a);
            }
          }
        }
      } else if(sel.guild == 11 && sel.suffix.empty()) {
      topics.PushBack(Json("DIA_AMBIENTDEMENTOR_EXIT", a), a);
      topics.PushBack(Json("DIA_AMBIENTDEMENTOR", a), a);
      }
    obj.AddMember("dialogs", std::move(topics), a);
    arr.PushBack(std::move(obj), a);
    }

  doc.AddMember("ambient_dialogs", std::move(arr), a);
  if(ctx.outDir != nullptr)
    writeJsonCompact(*ctx.outDir / "data" / "ambient_dialogs.json", doc);
  }

void exportChapters(const ExportContext& ctx) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  static constexpr struct {
    int32_t     num;
    const char* id;
    const char* titleSym;
    const char* subtitleSym;
    const char* image;
    const char* sound;
    } kG2Chapters[] = {
    {1, "base_gothic:chapter_1", "KAPITELWECHSEL_1", "KAPITELWECHSEL_1_TEXT", "Chapter_1.tga", "chapter_01.wav"},
    {2, "base_gothic:chapter_2", "KAPITELWECHSEL_2", "KAPITELWECHSEL_2_TEXT", "Chapter_2.tga", "chapter_01.wav"},
    {3, "base_gothic:chapter_3", "KAPITELWECHSEL_3", "KAPITELWECHSEL_3_TEXT", "Chapter_3.tga", "chapter_01.wav"},
    {4, "base_gothic:chapter_4", "KAPITELWECHSEL_4", "KAPITELWECHSEL_4_TEXT", "Chapter_4.tga", "chapter_01.wav"},
    {5, "base_gothic:chapter_5", "KAPITELWECHSEL_5", "KAPITELWECHSEL_5_TEXT", "Chapter_5.tga", "chapter_01.wav"},
    {6, "base_gothic:chapter_6", "KAPITELWECHSEL_6", "KAPITELWECHSEL_6_TEXT", "Chapter_6.tga", "chapter_01.wav"},
    };

  for(const auto& ch : kG2Chapters) {
    Json obj(rapidjson::kObjectType);
    addStr(obj, "id", ch.id, a);
    obj.AddMember("chapter", ch.num, a);
    std::string title = "Chapter " + std::to_string(ch.num);
    std::string subtitle;
    if(ctx.script != nullptr && ctx.profile != nullptr) {
      title    = decodeStringSymbol(*ctx.script, *ctx.profile, ch.titleSym, title);
      subtitle = decodeStringSymbol(*ctx.script, *ctx.profile, ch.subtitleSym, "");
      }
    addStr(obj, "title", title, a);
    addStr(obj, "subtitle", subtitle, a);
    addStr(obj, "image", ch.image, a);
    addStr(obj, "sound", ch.sound, a);
    obj.AddMember("duration_ms", 6000, a);
    arr.PushBack(std::move(obj), a);
    }

  doc.AddMember("chapters", std::move(arr), a);
  if(ctx.outDir != nullptr)
    writeJsonCompact(*ctx.outDir / "data" / "chapters.json", doc);
  }

void exportTriggers(const ExportContext& ctx) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  if(ctx.outDir != nullptr) {
    std::set<std::string> triggerFns = {
      "ENTER_OLDWORLD_FIRSTTIME_TRIGGER",
      "ENTER_ADDONWORLD_FIRSTTIME_TRIGGER_FUNC",
      };
    const fs::path spPath = StockStoryPrograms::section(*ctx.outDir, ctx.sha);
    if(fs::is_regular_file(spPath)) {
      try {
        const auto catalog = StockStoryPrograms::read(*ctx.outDir, ctx.sha);
        for(const auto& [id, entry] : catalog.programs) {
          (void)id;
          const std::string up = upperAscii(entry.name);
          if(up.starts_with("EVT_") || up.find("TRIGGER") != std::string::npos ||
             up.starts_with("TRG_") || up.starts_with("S1_"))
            triggerFns.insert(up);
          }
        }
      catch(...) {}
      }

    std::unordered_set<std::string> seenIds;
    for(const auto& fn : triggerFns) {
      const std::string cid = makeUniqueCanonicalId(fn, seenIds, "trigger");
      Json obj(rapidjson::kObjectType);
      addStr(obj, "id", cid, a);
      addStr(obj, "handler", fn, a);
      obj.AddMember("once", false, a);
      arr.PushBack(std::move(obj), a);
      }
    }

  doc.AddMember("triggers", std::move(arr), a);
  if(ctx.outDir != nullptr)
    writeJsonCompact(*ctx.outDir / "data" / "triggers.json", doc);
  }

std::string generateStoryHooksLuau() {
  return R"LUAU(-- Auto-generated by BaseGothicStory::exportStoryHooks (Phase M7e).
-- Gothic II quest/named-NPC story counters & chapter progression hooks on top of ModHost SDK v3.

local function bareUpper(sym)
  if type(sym) ~= "string" then
    return ""
  end
  local colon = string.find(sym, ":", 1, true)
  if colon ~= nil then
    sym = string.sub(sym, colon + 1)
  end
  return string.upper(sym)
end

local DRAGON_FLAGS = {
  DRAGON_SWAMP = "SWAPDRAGNISDEAD",
  DRAGON_ROCK  = "RCKDRAGNISDEAD",
  DRAGON_FIRE  = "FREDRAGNISDEAD",
  DRAGON_ICE   = "ICDRAGNISDEAD",
}

local BOSS_DEAD_FLAGS = {
  DRAGON_UNDEAD           = "UNDEADDRAGONISDEAD",
  BDT_1090_ADDON_RAVEN    = "RAVENISDEAD",
  BDT_1085_ADDON_BLOODWYN = "BLOODWYN_ISDEAD",
  BDT_1093_ADDON_FRANCO   = "FRANCO_ISDEAD",
  BDT_1092_ADDON_RAMON    = "RAMON_ISDEAD",
  BDT_1079_ADDON_FORTUNO  = "FORTUNO_ISDEAD",
  PIR_1354_ADDON_HENRY    = "HENRY_ISDEAD",
}

local KILL_COUNTERS = {
  CANYONRAZOR01   = "CANYONRAZORBODYCOUNT",
  CANYONRAZOR02   = "CANYONRAZORBODYCOUNT",
  CANYONRAZOR03   = "CANYONRAZORBODYCOUNT",
  CANYONRAZOR04   = "CANYONRAZORBODYCOUNT",
  CANYONRAZOR05   = "CANYONRAZORBODYCOUNT",
  CANYONRAZOR06   = "CANYONRAZORBODYCOUNT",
  CANYONRAZOR07   = "CANYONRAZORBODYCOUNT",
  CANYONRAZOR08   = "CANYONRAZORBODYCOUNT",
  CANYONRAZOR09   = "CANYONRAZORBODYCOUNT",
  CANYONRAZOR10   = "CANYONRAZORBODYCOUNT",
  GOLDMINECRAWLER = "MINECRAWLER_KILLED",
  GIANT_BUG       = "FESTERS_GIANT_BUG_KILLED",
  SWAMPRAT        = "ALLIGATORJACK_KROKOSKILLED",
  SWAMPDRONE      = "SWAMPDRONE_KILLED",
}

events.on("modkit:npc_death", function(ev)
  local sym = bareUpper(ev.victim_symbol)
  if sym == "" then
    return
  end

  local dragonFlag = DRAGON_FLAGS[sym]
  if dragonFlag ~= nil then
    if query.flag(dragonFlag) == 0 then
      world.transaction(function(tx)
        tx:set_flag(dragonFlag, 1)
        tx:add_flag("MIS_KILLEDDRAGONS", 1)
        local deadCount = 0
        for _, f in pairs(DRAGON_FLAGS) do
          if f == dragonFlag or query.flag(f) ~= 0 then
            deadCount = deadCount + 1
          end
        end
        if deadCount >= 4 then
          tx:set_flag("MIS_ALLDRAGONSDEAD", 1)
        end
      end)
    end
    return
  end

  local bossFlag = BOSS_DEAD_FLAGS[sym]
  if bossFlag ~= nil then
    world.transaction(function(tx)
      tx:set_flag(bossFlag, 1)
    end)
    return
  end

  local counterFlag = KILL_COUNTERS[sym]
  if counterFlag ~= nil then
    world.transaction(function(tx)
      tx:add_flag(counterFlag, 1)
    end)
  end
end)

local CHAPTER_MARKERS = {
  [3] = "B_CHAPTER3_ONETIME",
  [4] = "B_CHAPTER4_ONETIME",
  [5] = "B_CHAPTER5_ONETIME",
  [6] = "STARTUP_DRAGONISLAND_ENTERED",
}

-- A later chapter.enter hook can still veto the transition.
events.on("modkit:chapter_changed", function(ev)
  local marker = CHAPTER_MARKERS[ev.chapter]
  if marker ~= nil and query.flag(marker) == 0 then
    world.transaction(function(tx)
      tx:set_flag(marker, 1)
    end)
  end
end)
)LUAU";
  }

bool exportStoryHooks(const ExportContext& ctx) {
  if(ctx.outDir == nullptr)
    return false;
  const fs::path dst = *ctx.outDir / "scripts" / "story_hooks.luau";
  fs::create_directories(dst.parent_path());
  std::ofstream out(dst, std::ios::binary | std::ios::trunc);
  if(!out)
    return false;
  const std::string body = generateStoryHooksLuau();
  out.write(body.data(), std::streamsize(body.size()));
  return bool(out);
  }

namespace {

std::string quoteLuauString(std::string_view s) {
  std::string out;
  out.reserve(s.size() + 2);
  out.push_back('"');
  for(char ch : s) {
    const unsigned char c = static_cast<unsigned char>(ch);
    switch(c) {
      case '\\': out.append("\\\\"); break;
      case '"':  out.append("\\\""); break;
      case '\n': out.append("\\n");  break;
      case '\r': out.append("\\r");  break;
      case '\t': out.append("\\t");  break;
      default:
        if(c < 0x20u) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\%03u", unsigned(c));
          out.append(buf);
          } else {
          out.push_back(char(c));
          }
        break;
      }
    }
  out.push_back('"');
  return out;
  }

} // namespace

std::string generateWorldTransitionsLuau(const ExportContext& ctx) {
  std::string dragonArrival;
  struct SpawnEntry {
    bool        isNpc = true;
    std::string id;
    std::string point;
    };
  std::vector<SpawnEntry> addonCh4;

  if(ctx.outDir != nullptr && !ctx.sha.empty()) {
    const fs::path nwpPath = *ctx.outDir / "definitions" / ctx.sha / "world-placement.json";
    if(fs::is_regular_file(nwpPath)) {
      try {
        const auto doc = DefinitionJson::read(nwpPath);
        const bool isV1 = doc.HasMember("version") && doc["version"].IsInt() && doc["version"].GetInt() == 1;
        if(doc.HasMember("dragon_arrival"))
          dragonArrival = DefinitionJson::displayText(doc["dragon_arrival"], isV1);
        if(doc.HasMember("addon_chapter_4") && doc["addon_chapter_4"].IsArray()) {
          for(const auto& row : doc["addon_chapter_4"].GetArray()) {
            if(!row.IsObject() || !row.HasMember("instance") || !row["instance"].IsUint() ||
               !row.HasMember("point") || !row.HasMember("npc") || !row["npc"].IsBool())
              continue;
            const uint32_t instId = row["instance"].GetUint();
            const bool isNpc = row["npc"].GetBool();
            const std::string point = DefinitionJson::bytes(row["point"]);
            std::string symName;
            if(isNpc && ctx.npcByIdx != nullptr) {
              if(auto it = ctx.npcByIdx->find(instId); it != ctx.npcByIdx->end())
                symName = it->second;
              } else if(!isNpc && ctx.itemByIdx != nullptr) {
              if(auto it = ctx.itemByIdx->find(instId); it != ctx.itemByIdx->end())
                symName = it->second;
              }
            if(!symName.empty() && !point.empty())
              addonCh4.push_back({isNpc, sanitizeLocalId(symName, isNpc ? "npc" : "item"), point});
            }
          }
        }
      catch(...) {}
      } else if(ctx.script != nullptr) {
      // On a fresh BaseImport::write, world-placement.json is not yet written (it is generated later
      // during native-base-v3 projection). Extract the exact same inputs directly from placement.json
      // and the already-loaded DaedalusScript so shipped scripts/world_transitions.luau is complete.
      try {
        const auto placement = PlacementDefinitions::read(*ctx.outDir, ctx.sha);
        for(const auto& row : placement.addonChapter4) {
          const auto* extSym = ctx.script->find_symbol_by_index(row.external);
          const auto* ptSym  = ctx.script->find_symbol_by_index(row.point);
          if(extSym == nullptr || ptSym == nullptr || !extSym->is_external() ||
             ptSym->type() != daedalus::DaedalusDataType::STRING || !ptSym->is_const())
            continue;
          const bool isNpc = (extSym->name() == "WLD_INSERTNPC");
          if(!isNpc && extSym->name() != "WLD_INSERTITEM")
            continue;
          std::string symName;
          if(isNpc && ctx.npcByIdx != nullptr) {
            if(auto it = ctx.npcByIdx->find(row.instance); it != ctx.npcByIdx->end())
              symName = it->second;
            } else if(!isNpc && ctx.itemByIdx != nullptr) {
            if(auto it = ctx.itemByIdx->find(row.instance); it != ctx.itemByIdx->end())
              symName = it->second;
            }
          const std::string point = ptSym->get_string();
          if(!symName.empty() && !point.empty())
            addonCh4.push_back({isNpc, sanitizeLocalId(symName, isNpc ? "npc" : "item"), point});
          }
        }
      catch(...) {}

      try {
        const auto* fnSym     = ctx.script->find_symbol_by_name("STARTUP_DRAGONISLAND");
        const auto* calleeSym = ctx.script->find_symbol_by_name("LOG_ADDENTRY");
        if(fnSym != nullptr && calleeSym != nullptr) {
          std::array<daedalus::DaedalusInstruction, 2> args{};
          for(auto pc = fnSym->address(); pc < ctx.script->size(); ) {
            const auto op = ctx.script->instruction_at(pc);
            pc += op.size;
            if(op.op == daedalus::DaedalusOpcode::RSR)
              break;
            if(op.op == daedalus::DaedalusOpcode::BE && op.symbol == calleeSym->index() &&
               args[0].op == daedalus::DaedalusOpcode::PUSHV && args[1].op == daedalus::DaedalusOpcode::PUSHV) {
              const auto* lit = ctx.script->find_symbol_by_index(args[1].symbol);
              if(lit != nullptr && lit->is_const() && lit->type() == daedalus::DaedalusDataType::STRING) {
                dragonArrival = ctx.profile != nullptr
                                  ? GothicText::fromLegacy(ctx.profile->textEncoding, lit->get_string())
                                  : lit->get_string();
                break;
                }
              }
            args[0] = args[1];
            args[1] = op;
            }
          }
        }
      catch(...) {}
      }
    }

  std::string out;
  out.reserve(8192);
  out.append("-- Auto-generated by BaseGothicStory::exportWorldTransitions (Phase M8a).\n");
  out.append("-- Gothic II world entry, Irdorath ship companions, chapter transitions, and story flags on ModHost SDK v3.\n\n");
  out.append("local DRAGON_ARRIVAL_TEXT = ");
  out.append(quoteLuauString(dragonArrival));
  out.append("\n\n");

  out.append("local ADDON_CHAPTER4_SPAWNS = {\n");
  for(const auto& sp : addonCh4) {
    out.append("  { npc = ");
    out.append(sp.isNpc ? "true" : "false");
    out.append(", id = ");
    out.append(quoteLuauString(sp.id));
    out.append(", point = ");
    out.append(quoteLuauString(sp.point));
    out.append(" },\n");
    }
  out.append("}\n\n");

  out.append(R"LUAU(local CAPTAINS = {
  { flag = "JORGENISCAPTAIN", npc = "base_gothic:vlk_4250_jorgen_di" },
  { flag = "TORLOFISCAPTAIN", npc = "base_gothic:sld_801_torlof_di" },
  { flag = "JACKISCAPTAIN",   npc = "base_gothic:vlk_444_jack_di" },
}

local CREW = {
  { flag = "LEE_ISONBOARD",      npc = "base_gothic:sld_800_lee_di",    sym = "SLD_800_LEE_DI" },
  { flag = "MILTENNW_ISONBOARD", npc = "base_gothic:pc_mage_di",        sym = "PC_MAGE_DI",       partner = "LESTER_ISONBOARD" },
  { flag = "LESTER_ISONBOARD",   npc = "base_gothic:pc_psionic_di",     sym = "PC_PSIONIC_DI",    partner = "MILTENNW_ISONBOARD" },
  { flag = "MARIO_ISONBOARD",    npc = "base_gothic:none_101_mario_di", sym = "NONE_101_MARIO_DI" },
  { flag = "WOLF_ISONBOARD",     npc = "base_gothic:sld_811_wolf_di",   sym = "SLD_811_WOLF_DI" },
  { flag = "VATRAS_ISONBOARD",   npc = "base_gothic:vlk_439_vatras_di", sym = "VLK_439_VATRAS_DI" },
  { flag = "BENNET_ISONBOARD",   npc = "base_gothic:sld_809_bennet_di", sym = "SLD_809_BENNET_DI" },
  { flag = "DIEGO_ISONBOARD",    npc = "base_gothic:pc_thief_di",       sym = "PC_THIEF_DI",      partner = "LARES_ISONBOARD" },
  { flag = "GORN_ISONBOARD",     npc = "base_gothic:pc_fighter_di",     sym = "PC_FIGHTER_DI" },
  { flag = "LARES_ISONBOARD",    npc = "base_gothic:vlk_449_lares_di",  sym = "VLK_449_LARES_DI", partner = "DIEGO_ISONBOARD" },
  { flag = "BIFF_ISONBOARD",     npc = "base_gothic:djg_713_biff_di",   sym = "DJG_713_BIFF_DI" },
  { flag = "ANGAR_ISONBOARD",    npc = "base_gothic:djg_705_angar_di",  sym = "DJG_705_ANGAR_DI" },
  { flag = "GIRION_ISONBOARD",   npc = "base_gothic:pal_207_girion_di", sym = "PAL_207_GIRION_DI" },
}

local ADDON_SLAVES = {
  "STRF_1118_ADDON_PATRICK",
  "STRF_1119_ADDON_MONTY",
  "STRF_1120_ADDON_TONAK",
  "STRF_1121_ADDON_TELBOR",
  "STRF_1122_ADDON_PARDOS",
}

local ADDON_CHAPTER_LATCHES = {
  { ch = 2, flag = "ENTERADW_KAPITEL2" },
  { ch = 3, flag = "ENTERADW_KAPITEL3" },
  { ch = 4, flag = "ENTERADW_KAPITEL4" },
  { ch = 5, flag = "ENTERADW_KAPITEL5" },
  { ch = 6, flag = "ENTERADW_KAPITEL6" },
}

local THIEVES_LEADERS = {
  "VLK_447_CASSIA",
  "VLK_446_JESPER",
  "VLK_445_RAMIREZ",
}

local function readConst(name, fallback)
  local v = query.story_const(name)
  if v == 0 and fallback ~= nil then
    return fallback
  end
  return v
end

local function advanceChapterIfReady(tx, hero, chapterNum, latchFlag, readyFlag, zenConst, yesVal, noVal)
  if query.chapter() < chapterNum and query.flag(latchFlag) == noVal and query.flag(readyFlag) == yesVal then
    tx:call_story_ir("B_KAPITELWECHSEL", hero, nil, { chapterNum, query.story_const(zenConst) })
  end
end

hooks.register("world.enter", function(ctx)
  local stem = string.upper(ctx.world_stem or "")
  local yesVal = readConst("TRUE", 1)
  local noVal = query.story_const("FALSE")
  local successVal = query.story_const("LOG_SUCCESS")

  -- Ensure Bennet quest variables are registered in unified ModStateStore for legacy bases.
  world.transaction(function(tx)
    tx:set_flag("MIS_BENNET_BRINGORE", query.flag("MIS_BENNET_BRINGORE"))
    tx:set_flag("BENNET_TEACHSMITH", query.flag("BENNET_TEACHSMITH"))
  end)

  if stem == "DRAGONISLAND" then
    if ctx.first_time then
      local sitSolo = {}
      world.transaction(function(tx)
        for _, row in ipairs(CAPTAINS) do
          if query.flag(row.flag) == yesVal then
            tx:spawn_npc(row.npc, "SHIP_DECK_01")
          end
        end
        for _, row in ipairs(CREW) do
          if query.flag(row.flag) == successVal then
            tx:spawn_npc(row.npc, "SHIP_DECK_01")
            if row.partner ~= nil and query.flag(row.partner) ~= successVal then
              table.insert(sitSolo, row.sym)
            end
          end
        end
        tx:spawn_npc("base_gothic:nov_600_pedro_di", "SHIP_DECK_01")
        tx:spawn_item_at("base_gothic:itmi_flask", "FP_ITEM_SHIP_03", 1)
        tx:spawn_item_at("base_gothic:itmi_flask", "FP_ITEM_SHIP_07", 1)
        tx:play_video("SHIP.BIK", false)
        if DRAGON_ARRIVAL_TEXT ~= "" then
          tx:quest_start("base_gothic:topic_hallenvonirdorath")
          tx:quest_entry("base_gothic:topic_hallenvonirdorath", DRAGON_ARRIVAL_TEXT)
        end
      end)
      if #sitSolo > 0 then
        world.transaction(function(tx)
          for _, sym in ipairs(sitSolo) do
            local ent = query.npc_by_symbol(sym)
            if ent ~= nil and ent > 0 then
              tx:set_routine(ent, "SittingShipDI")
            end
          end
        end)
      end
    end

    world.transaction(function(tx)
      -- A veto may leave the hero in chapter 5 after the first arrival.
      if ctx.chapter < 6 and query.flag("STARTUP_DRAGONISLAND_ENTERED") == noVal then
        tx:call_story_ir("B_KAPITELWECHSEL", ctx.hero, nil, { 6, query.story_const("DRAGONISLAND_ZEN") })
      end
      tx:set_flag("CURRENTLEVEL", query.story_const("DRAGONISLAND_ZEN"))
      if ctx.hero ~= nil and ctx.hero > 0 and query.item_count(ctx.hero, "base_gothic:itke_ship_levelchange_mis") > 0 then
        tx:consume_item(ctx.hero, "base_gothic:itke_ship_levelchange_mis", 1)
      end
    end)
    return { handled = true }
  end

  if stem == "ADDONWORLD" then
    if ctx.first_time then
      world.transaction(function(tx)
        tx:set_flag("ENTERED_ADDONWORLD", yesVal)
      end)
    end
    local chapter = query.flag("KAPITEL")
    if chapter <= 0 then
      chapter = ctx.chapter or 1
    end
    world.transaction(function(tx)
      if chapter >= 1 then
        if query.flag("RAVENISDEAD") == yesVal then
          local id = query.story_const("KDW_14030_ADDON_MYXIR_ADW")
          if id > 0 then
            tx:call_story_ir("B_REMOVENPC", ctx.hero, nil, { id })
          end
        end
        if query.flag("REMOVESKLAVEN") == noVal and query.flag("SKLAVEN_WEG") == yesVal then
          for _, sym in ipairs(ADDON_SLAVES) do
            local id = query.story_const(sym)
            if id > 0 then
              tx:call_story_ir("B_REMOVENPC", ctx.hero, nil, { id })
            end
          end
          tx:set_flag("REMOVESKLAVEN", yesVal)
        end
      end
      for _, row in ipairs(ADDON_CHAPTER_LATCHES) do
        if chapter >= row.ch and query.flag(row.flag) == noVal then
          if row.ch == 4 then
            for _, sp in ipairs(ADDON_CHAPTER4_SPAWNS) do
              if sp.npc then
                tx:spawn_npc(sp.id, sp.point)
              else
                tx:spawn_item_at(sp.id, sp.point, 1)
              end
            end
          end
          tx:set_flag(row.flag, yesVal)
        end
      end
      tx:set_flag("CURRENTLEVEL", query.story_const("ADDONWORLD_ZEN"))
    end)
    return { handled = true }
  end

  if stem == "OLDWORLD" then
    world.transaction(function(tx)
      tx:call_story_ir("B_ENTER_OLDWORLD", ctx.hero, nil, {})
      advanceChapterIfReady(tx, ctx.hero, 4, "B_CHAPTER4_ONETIME", "MIS_READYFORCHAPTER4", "OLDWORLD_ZEN", yesVal, noVal)
    end)
    return { handled = true }
  end

  if stem == "NEWWORLD" then
    world.transaction(function(tx)
      tx:call_story_ir("B_ENTER_NEWWORLD", ctx.hero, nil, {})
      if query.flag("ANDRE_DIEBESGILDE_AUFGERAEUMT") ~= yesVal and query.flag("DIEBESGILDE_VERRATEN") ~= 0 then
        local anyAlive = false
        for _, sym in ipairs(THIEVES_LEADERS) do
          if query.npc_alive(sym) then
            anyAlive = true
            break
          end
        end
        if anyAlive then
          for _, sym in ipairs(THIEVES_LEADERS) do
            local id = query.story_const(sym)
            if id > 0 then
              tx:call_story_ir("B_KILLNPC", ctx.hero, nil, { id })
            end
          end
          tx:set_flag("ANDRE_DIEBESGILDE_AUFGERAEUMT", yesVal)
        end
      end
      advanceChapterIfReady(tx, ctx.hero, 3, "B_CHAPTER3_ONETIME", "MIS_READYFORCHAPTER3", "NEWWORLD_ZEN", yesVal, noVal)
      advanceChapterIfReady(tx, ctx.hero, 5, "B_CHAPTER5_ONETIME", "MIS_ALLDRAGONSDEAD", "NEWWORLD_ZEN", yesVal, noVal)
    end)
    return { handled = true }
  end

  return nil
end)
)LUAU");
  return out;
  }

bool exportWorldTransitions(const ExportContext& ctx) {
  if(ctx.outDir == nullptr)
    return false;
  const fs::path dst = *ctx.outDir / "scripts" / "world_transitions.luau";
  fs::create_directories(dst.parent_path());
  std::ofstream out(dst, std::ios::binary | std::ios::trunc);
  if(!out)
    return false;
  const std::string body = generateWorldTransitionsLuau(ctx);
  out.write(body.data(), std::streamsize(body.size()));
  return bool(out);
  }

} // namespace BaseGothicStory
