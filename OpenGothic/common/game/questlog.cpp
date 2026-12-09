#include "questlog.h"
#include "serialize.h"
#include "modkit/modstate.h"
#include "utils/utf8.h"

#include <unordered_map>
#include <unordered_set>

QuestLog::QuestLog() {
  }

QuestLog::Quest &QuestLog::add(std::string_view name, Section s) {
  if(auto m = find(name))
    return *m;
  Quest q;
  q.name    = name;
  q.section = s;
  quests.emplace_back(q);
  return quests.back();
  }

void QuestLog::setStatus(std::string_view name, QuestLog::Status s) {
  auto m = find(name);
  if(m==nullptr && s==Status::Obsolete)
    return;
  auto& q  = add(name,Mission);
  q.status = s;
  }

void QuestLog::addEntry(std::string_view name, std::string_view entry) {
  if(auto m = find(name))
    m->entry.emplace_back(entry);
  }

QuestLog::Quest *QuestLog::find(std::string_view name) {
  for(auto& i:quests)
    if(i.name==name)
      return &i;
  return nullptr;
  }

const QuestLog::Quest *QuestLog::findQuest(std::string_view name) const {
  for(const auto& i:quests)
    if(i.name==name)
      return &i;
  return nullptr;
  }

void QuestLog::save(Serialize &fout) {
  uint32_t sz=uint32_t(quests.size());
  fout.write(sz);
  for(auto& i:quests){
    fout.write(i.name,uint8_t(i.section),uint8_t(i.status),i.entry);
    }
  }

void QuestLog::load(Serialize &fin, const modkit::ModStateStore& mods) {
  uint32_t sz=0;
  fin.read(sz);
  quests.resize(sz);

  // The old Gothic and mod APIs could contribute different encodings to the same topic.
  std::unordered_map<std::string_view,std::unordered_set<std::string_view>> modEntries;
  if(fin.globalVersion()<SaveArchive::Utf8Text) {
    for(const auto& [id,quest] : mods.quests()) {
      auto& entries = modEntries[quest.title];
      entries.insert(quest.entries.begin(),quest.entries.end());
      }
    }
  for(auto& i:quests){
    fin.read(i.name,reinterpret_cast<uint8_t&>(i.section),reinterpret_cast<uint8_t&>(i.status),i.entry);
    if(fin.globalVersion()<SaveArchive::Utf8Text) {
      const auto mod = modEntries.find(i.name);
      if(mod==modEntries.end())
        i.name = GothicText::fromWindows1251(i.name,true);
      for(auto& entry : i.entry)
        if(mod==modEntries.end() || !mod->second.contains(entry))
          entry = GothicText::fromWindows1251(entry,true);
      }
    }
  }
