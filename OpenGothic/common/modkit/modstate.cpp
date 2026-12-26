#include "modstate.h"

#include "savearchive.h"

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <utility>

namespace modkit {

const QuestRuntimeState* ModStateStore::questState(std::string_view questId) const {
  auto it = questsById.find(questId);
  return it != questsById.end() ? &it->second : nullptr;
  }

QuestStatus ModStateStore::questStatus(std::string_view questId) const {
  if(const auto* q = questState(questId))
    return q->status;
  return QuestStatus::None;
  }

QuestRuntimeState& ModStateStore::startQuest(const std::string& questId, const std::string& title,
                                             QuestSection section, const std::string& ownerMod, uint64_t timeMs) {
  auto& q = questsById[questId];
  q.id          = questId;
  if(!title.empty())
    q.title = title;
  else if(q.title.empty())
    q.title = questId;
  q.section     = section;
  q.status      = QuestStatus::Running;
  q.updatedAtMs = timeMs;
  if(!ownerMod.empty())
    q.ownerMod = ownerMod;
  return q;
  }

bool ModStateStore::addQuestEntry(std::string_view questId, const std::string& entry, uint64_t timeMs) {
  auto it = questsById.find(questId);
  if(it == questsById.end())
    return false;
  if(!entry.empty())
    it->second.entries.push_back(entry);
  it->second.updatedAtMs = timeMs;
  return true;
  }

bool ModStateStore::setQuestStatus(std::string_view questId, QuestStatus status, uint64_t timeMs) {
  auto it = questsById.find(questId);
  if(it == questsById.end())
    return false;
  it->second.status      = status;
  it->second.updatedAtMs = timeMs;
  return true;
  }

std::string ModStateStore::normalizeFactionKey(std::string_view factionId) {
  static constexpr std::string_view kLegacyPrefix = "gothic:";
  if(factionId.size() > kLegacyPrefix.size() &&
     factionId.compare(0, kLegacyPrefix.size(), kLegacyPrefix) == 0) {
    return "base_gothic:" + std::string(factionId.substr(kLegacyPrefix.size()));
    }
  return std::string(factionId);
  }

int32_t ModStateStore::reputation(std::string_view factionId) const {
  const std::string key = normalizeFactionKey(factionId);
  auto it = reputationByFaction.find(key);
  if(it != reputationByFaction.end())
    return it->second;
  it = reputationByFaction.find(factionId);
  return it != reputationByFaction.end() ? it->second : 0;
  }

int32_t ModStateStore::modifyReputation(const std::string& factionId, int32_t delta) {
  auto& val = reputationByFaction[normalizeFactionKey(factionId)];
  val += delta;
  return val;
  }

void ModStateStore::recordFact(ModFact fact) {
  static constexpr size_t MaxFacts = 256;
  for(auto& existing : factLog) {
    if(!fact.factId.empty() && existing.factId == fact.factId) {
      existing = std::move(fact);
      return;
      }
    }
  factLog.push_back(std::move(fact));
  if(factLog.size() > MaxFacts)
    factLog.erase(factLog.begin(), factLog.begin() + ptrdiff_t(factLog.size() - MaxFacts));
  }

bool ModStateStore::hasFact(std::string_view factId) const {
  for(const auto& f : factLog)
    if(f.factId == factId)
      return true;
  return false;
  }

void ModStateStore::clear() {
  PackageState::clear();
  questsById.clear();
  reputationByFaction.clear();
  factLog.clear();
  }

std::string ModStateStore::serializeQuestsJson() const {
  rapidjson::StringBuffer sb;
  rapidjson::Writer<rapidjson::StringBuffer> w(sb);
  w.StartArray();
  for(const auto& [id, q] : questsById) {
    (void)id;
    w.StartObject();
    w.Key("id");            w.String(q.id.data(), rapidjson::SizeType(q.id.size()));
    w.Key("title");         w.String(q.title.data(), rapidjson::SizeType(q.title.size()));
    const char* sec = (q.section == QuestSection::Note) ? "note" : "mission";
    w.Key("section");       w.String(sec);
    const auto st = questStatusName(q.status);
    w.Key("status");        w.String(st.data(), rapidjson::SizeType(st.size()));
    w.Key("updated_at_ms"); w.Uint64(q.updatedAtMs);
    w.Key("owner_mod");     w.String(q.ownerMod.data(), rapidjson::SizeType(q.ownerMod.size()));
    w.Key("entries");
    w.StartArray();
    for(const auto& e : q.entries)
      w.String(e.data(), rapidjson::SizeType(e.size()));
    w.EndArray();
    w.EndObject();
    }
  w.EndArray();
  return std::string(sb.GetString(), sb.GetSize());
  }

bool ModStateStore::deserializeQuestsJson(std::string_view jsonText, std::string& error) {
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseValidateEncodingFlag>(jsonText.data(), jsonText.size());
  if(doc.HasParseError() || !doc.IsArray()) {
    error = "Invalid mods/quests.json";
    return false;
    }
  questsById.clear();
  for(const auto& el : doc.GetArray()) {
    if(!el.IsObject())
      continue;
    QuestRuntimeState q;
    if(auto it = el.FindMember("id"); it != el.MemberEnd() && it->value.IsString())
      q.id.assign(it->value.GetString(), it->value.GetStringLength());
    if(q.id.empty())
      continue;
    if(auto it = el.FindMember("title"); it != el.MemberEnd() && it->value.IsString())
      q.title.assign(it->value.GetString(), it->value.GetStringLength());
    if(auto it = el.FindMember("section"); it != el.MemberEnd() && it->value.IsString())
      q.section = (std::string_view(it->value.GetString(), it->value.GetStringLength()) == "note")
                  ? QuestSection::Note : QuestSection::Mission;
    if(auto it = el.FindMember("status"); it != el.MemberEnd() && it->value.IsString()) {
      if(auto st = parseQuestStatus(std::string_view(it->value.GetString(), it->value.GetStringLength())))
        q.status = *st;
      }
    if(auto it = el.FindMember("updated_at_ms"); it != el.MemberEnd() && it->value.IsUint64())
      q.updatedAtMs = it->value.GetUint64();
    if(auto it = el.FindMember("owner_mod"); it != el.MemberEnd() && it->value.IsString())
      q.ownerMod.assign(it->value.GetString(), it->value.GetStringLength());
    if(auto it = el.FindMember("entries"); it != el.MemberEnd() && it->value.IsArray()) {
      for(const auto& e : it->value.GetArray())
        if(e.IsString())
          q.entries.emplace_back(e.GetString(), e.GetStringLength());
      }
    questsById.emplace(q.id, std::move(q));
    }
  return true;
  }

std::string ModStateStore::serializeReputationJson() const {
  rapidjson::StringBuffer sb;
  rapidjson::Writer<rapidjson::StringBuffer> w(sb);
  w.StartObject();
  for(const auto& [faction, score] : reputationByFaction) {
    w.Key(faction.data(), rapidjson::SizeType(faction.size()));
    w.Int(score);
    }
  w.EndObject();
  return std::string(sb.GetString(), sb.GetSize());
  }

bool ModStateStore::deserializeReputationJson(std::string_view jsonText, std::string& error) {
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseValidateEncodingFlag>(jsonText.data(), jsonText.size());
  if(doc.HasParseError() || !doc.IsObject()) {
    error = "Invalid mods/reputation.json";
    return false;
    }
  reputationByFaction.clear();
  for(auto m = doc.MemberBegin(); m != doc.MemberEnd(); ++m) {
    if(m->value.IsInt()) {
      const std::string key = normalizeFactionKey(std::string_view(m->name.GetString(), m->name.GetStringLength()));
      reputationByFaction[key] += m->value.GetInt();
      }
    }
  return true;
  }

std::string ModStateStore::serializeFactsJson() const {
  rapidjson::StringBuffer sb;
  rapidjson::Writer<rapidjson::StringBuffer> w(sb);
  w.StartArray();
  for(const auto& f : factLog) {
    w.StartObject();
    w.Key("fact_id"); w.String(f.factId.data(), rapidjson::SizeType(f.factId.size()));
    w.Key("mod");     w.String(f.mod.data(), rapidjson::SizeType(f.mod.size()));
    w.Key("scope");   w.String(f.scope.data(), rapidjson::SizeType(f.scope.size()));
    w.Key("subject"); w.String(f.subject.data(), rapidjson::SizeType(f.subject.size()));
    w.Key("text");    w.String(f.text.data(), rapidjson::SizeType(f.text.size()));
    w.Key("t");       w.Uint64(f.gameTimeMs);
    w.Key("tags");
    w.StartArray();
    for(const auto& t : f.tags)
      w.String(t.data(), rapidjson::SizeType(t.size()));
    w.EndArray();
    w.EndObject();
    }
  w.EndArray();
  return std::string(sb.GetString(), sb.GetSize());
  }

bool ModStateStore::deserializeFactsJson(std::string_view jsonText, std::string& error) {
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseValidateEncodingFlag>(jsonText.data(), jsonText.size());
  if(doc.HasParseError() || !doc.IsArray()) {
    error = "Invalid mods/facts.json";
    return false;
    }
  factLog.clear();
  for(const auto& el : doc.GetArray()) {
    if(!el.IsObject())
      continue;
    ModFact f;
    if(auto it = el.FindMember("fact_id"); it != el.MemberEnd() && it->value.IsString())
      f.factId.assign(it->value.GetString(), it->value.GetStringLength());
    if(auto it = el.FindMember("mod"); it != el.MemberEnd() && it->value.IsString())
      f.mod.assign(it->value.GetString(), it->value.GetStringLength());
    if(auto it = el.FindMember("scope"); it != el.MemberEnd() && it->value.IsString())
      f.scope.assign(it->value.GetString(), it->value.GetStringLength());
    if(auto it = el.FindMember("subject"); it != el.MemberEnd() && it->value.IsString())
      f.subject.assign(it->value.GetString(), it->value.GetStringLength());
    if(auto it = el.FindMember("text"); it != el.MemberEnd() && it->value.IsString())
      f.text.assign(it->value.GetString(), it->value.GetStringLength());
    if(auto it = el.FindMember("t"); it != el.MemberEnd() && it->value.IsUint64())
      f.gameTimeMs = it->value.GetUint64();
    if(auto it = el.FindMember("tags"); it != el.MemberEnd() && it->value.IsArray()) {
      for(const auto& t : it->value.GetArray())
        if(t.IsString())
          f.tags.emplace_back(t.GetString(), t.GetStringLength());
      }
    factLog.push_back(std::move(f));
    }
  return true;
  }

void ModStateStore::save(SaveArchive& fout) const {
  saveOnce(fout);
  if(!questsById.empty()) {
    const std::string questsJson = serializeQuestsJson();
    fout.setEntry("mods/quests.json");
    fout.write(questsJson);
    }
  if(!reputationByFaction.empty()) {
    const std::string repJson = serializeReputationJson();
    fout.setEntry("mods/reputation.json");
    fout.write(repJson);
    }
  if(!factLog.empty()) {
    const std::string factsJson = serializeFactsJson();
    fout.setEntry("mods/facts.json");
    fout.write(factsJson);
    }
  saveBuckets(fout);
  }

bool ModStateStore::load(SaveArchive& fin, const std::vector<std::string>& modIds, std::string& error) {
  clear();
  if(!loadOnce(fin, error))
    return false;
  if(fin.setEntry("mods/quests.json")) {
    std::string questsJson;
    fin.read(questsJson);
    if(!deserializeQuestsJson(questsJson, error))
      return false;
    }
  if(fin.setEntry("mods/reputation.json")) {
    std::string repJson;
    fin.read(repJson);
    if(!deserializeReputationJson(repJson, error))
      return false;
    }
  if(fin.setEntry("mods/facts.json")) {
    std::string factsJson;
    fin.read(factsJson);
    if(!deserializeFactsJson(factsJson, error))
      return false;
    }
  bool loadedStory = false;
  for(const auto& modId : modIds) {
    if(modId == "__story")
      loadedStory = true;
    if(!loadBucket(fin, modId, error))
      return false;
    }
  return loadedStory || loadBucket(fin, "__story", error);
  }

} // namespace modkit
