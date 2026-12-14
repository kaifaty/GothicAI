#include "basegothic_story.h"

#include "daedalus/script.h"
#include "game/definitions/dialoginfodata.h"
#include "game/definitions/nativebasecatalog.h"
#include "game/definitions/questclosuredata.h"
#include "game/definitions/stockstoryprograms.h"
#include "stocklanguage.h"
#include "utils/ascii.h"
#include "utils/codepage.h"
#include "utils/utf8.h"
#include "world/records/npcrecord.h"

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>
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
  if(ctx.outDir != nullptr)
    writeJsonCompact(*ctx.outDir / "data" / "dialogs.json", doc);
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
      addStr(obj, "vob_function", fn, a);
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

hooks.register("chapter.enter", function(ctx)
  local marker = CHAPTER_MARKERS[ctx.chapter]
  if marker ~= nil and query.flag(marker) == 0 then
    world.transaction(function(tx)
      tx:set_flag(marker, 1)
    end)
  end
  return nil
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

} // namespace BaseGothicStory
