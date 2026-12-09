#include "contentregistry.h"

#include <rapidjson/document.h>

#include <algorithm>
#include <cctype>

namespace modkit {

namespace {

std::string upperAscii(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for(char c : s)
    out.push_back(char(std::toupper(static_cast<unsigned char>(c))));
  return out;
  }

template <class MapT>
auto findMutableAlias(MapT& m, std::string_view id) -> typename MapT::iterator {
  if(auto it = m.find(id); it != m.end())
    return it;
  if(const auto alias = ContentRegistry::canonicalAliasId(id); !alias.empty())
    return m.find(alias);
  return m.end();
  }

bool parseActionValue(const rapidjson::Value& obj, DialogActionDef& out, std::string& error) {
  if(!obj.IsObject()) {
    error = "Story action patch expects an object";
    return false;
    }
  if(auto it = obj.FindMember("kind"); it != obj.MemberEnd() && it->value.IsString())
    out.kind.assign(it->value.GetString(), it->value.GetStringLength());
  if(auto it = obj.FindMember("target"); it != obj.MemberEnd() && it->value.IsString())
    out.target.assign(it->value.GetString(), it->value.GetStringLength());
  if(auto it = obj.FindMember("text"); it != obj.MemberEnd() && it->value.IsString())
    out.text.assign(it->value.GetString(), it->value.GetStringLength());
  if(auto it = obj.FindMember("int_value"); it != obj.MemberEnd() && it->value.IsInt())
    out.intValue = it->value.GetInt();
  else if(auto it2 = obj.FindMember("value"); it2 != obj.MemberEnd() && it2->value.IsInt())
    out.intValue = it2->value.GetInt();
  else if(auto it3 = obj.FindMember("amount"); it3 != obj.MemberEnd() && it3->value.IsInt())
    out.intValue = it3->value.GetInt();
  if(auto it = obj.FindMember("status"); it != obj.MemberEnd() && it->value.IsString()) {
    const auto st = parseQuestStatus(std::string_view(it->value.GetString(), it->value.GetStringLength()));
    if(!st.has_value()) {
      error = "Invalid quest status in story action patch";
      return false;
      }
    out.status = *st;
    }
  return true;
  }

bool parseLineValue(const rapidjson::Value& obj, DialogLineDef& out, std::string& error) {
  if(!obj.IsObject()) {
    error = "Dialog line patch expects an object";
    return false;
    }
  if(auto h = obj.FindMember("hero"); h != obj.MemberEnd() && h->value.IsBool())
    out.hero = h->value.GetBool();
  else if(auto sp = obj.FindMember("speaker"); sp != obj.MemberEnd() && sp->value.IsString()) {
    const std::string_view s(sp->value.GetString(), sp->value.GetStringLength());
    out.hero = (s == "hero" || s == "player");
    }
  if(auto t = obj.FindMember("text"); t != obj.MemberEnd() && t->value.IsString())
    out.text.assign(t->value.GetString(), t->value.GetStringLength());
  if(auto a = obj.FindMember("audio"); a != obj.MemberEnd() && a->value.IsString())
    out.audio.assign(a->value.GetString(), a->value.GetStringLength());
  if(auto an = obj.FindMember("anim"); an != obj.MemberEnd() && an->value.IsString())
    out.anim.assign(an->value.GetString(), an->value.GetStringLength());
  return true;
  }

bool parseChoiceValue(const rapidjson::Value& obj, DialogChoiceDef& out, std::string& error) {
  if(!obj.IsObject()) {
    error = "Dialog choice patch expects an object";
    return false;
    }
  if(auto it = obj.FindMember("id"); it != obj.MemberEnd() && it->value.IsString())
    out.id.assign(it->value.GetString(), it->value.GetStringLength());
  if(auto it = obj.FindMember("title"); it != obj.MemberEnd() && it->value.IsString())
    out.title.assign(it->value.GetString(), it->value.GetStringLength());
  if(auto it = obj.FindMember("nr"); it != obj.MemberEnd() && it->value.IsInt())
    out.nr = it->value.GetInt();
  if(auto it = obj.FindMember("end_dialog"); it != obj.MemberEnd() && it->value.IsBool())
    out.endDialog = it->value.GetBool();
  if(auto it = obj.FindMember("requires_flags"); it != obj.MemberEnd() && it->value.IsArray()) {
    for(const auto& f : it->value.GetArray())
      if(f.IsString())
        out.requiresFlags.emplace_back(f.GetString(), f.GetStringLength());
    }
  if(auto it = obj.FindMember("lines"); it != obj.MemberEnd() && it->value.IsArray()) {
    for(const auto& l : it->value.GetArray()) {
      DialogLineDef line;
      if(!parseLineValue(l, line, error))
        return false;
      if(!line.text.empty())
        out.lines.push_back(std::move(line));
      }
    }
  if(auto it = obj.FindMember("actions"); it != obj.MemberEnd() && it->value.IsArray()) {
    for(const auto& a : it->value.GetArray()) {
      DialogActionDef act;
      if(!parseActionValue(a, act, error))
        return false;
      out.actions.push_back(std::move(act));
      }
    }
  return true;
  }

bool applyStringListPatch(std::vector<std::string>& vec, std::string_view op,
                          const rapidjson::Value& val, std::string_view fieldName, std::string& error) {
  if(op == "array_add") {
    if(val.IsString()) {
      vec.emplace_back(val.GetString(), val.GetStringLength());
      return true;
      }
    if(val.IsArray()) {
      for(const auto& x : val.GetArray()) {
        if(!x.IsString()) {
          error = "Story patch '" + std::string(fieldName) + "' array_add expects strings";
          return false;
          }
        vec.emplace_back(x.GetString(), x.GetStringLength());
        }
      return true;
      }
    error = "Story patch '" + std::string(fieldName) + "' array_add expects string or string array";
    return false;
    }
  if(op == "array_remove") {
    if(!val.IsString()) {
      error = "Story patch '" + std::string(fieldName) + "' array_remove expects string";
      return false;
      }
    const std::string_view rem(val.GetString(), val.GetStringLength());
    vec.erase(std::remove(vec.begin(), vec.end(), rem), vec.end());
    return true;
    }
  if(!val.IsArray()) {
    error = "Story patch '" + std::string(fieldName) + "' expects string array";
    return false;
    }
  vec.clear();
  for(const auto& x : val.GetArray()) {
    if(!x.IsString()) {
      error = "Story patch '" + std::string(fieldName) + "' elements must be strings";
      return false;
      }
    vec.emplace_back(x.GetString(), x.GetStringLength());
    }
  return true;
  }

bool applyActionsPatch(std::vector<DialogActionDef>& vec, std::string_view op,
                       const rapidjson::Value& val, std::string& error) {
  if(op == "array_add") {
    if(val.IsObject()) {
      DialogActionDef act;
      if(!parseActionValue(val, act, error))
        return false;
      vec.push_back(std::move(act));
      return true;
      }
    if(val.IsArray()) {
      for(const auto& x : val.GetArray()) {
        DialogActionDef act;
        if(!parseActionValue(x, act, error))
          return false;
        vec.push_back(std::move(act));
        }
      return true;
      }
    error = "Story patch 'actions' array_add expects object or array";
    return false;
    }
  if(!val.IsArray()) {
    error = "Story patch 'actions' expects array";
    return false;
    }
  vec.clear();
  for(const auto& x : val.GetArray()) {
    DialogActionDef act;
    if(!parseActionValue(x, act, error))
      return false;
    vec.push_back(std::move(act));
    }
  return true;
  }

bool applyChapterField(ChapterDef& ch, std::string_view k, std::string_view op,
                       const rapidjson::Value& val, std::string& error) {
  if(k == "chapter") {
    if(!val.IsInt()) { error = "Chapter patch 'chapter' expects int"; return false; }
    ch.chapter = val.GetInt();
    return true;
    }
  if(k == "title") {
    if(!val.IsString()) { error = "Chapter patch 'title' expects string"; return false; }
    ch.title.assign(val.GetString(), val.GetStringLength());
    return true;
    }
  if(k == "subtitle") {
    if(!val.IsString()) { error = "Chapter patch 'subtitle' expects string"; return false; }
    ch.subtitle.assign(val.GetString(), val.GetStringLength());
    return true;
    }
  if(k == "image") {
    if(!val.IsString()) { error = "Chapter patch 'image' expects string"; return false; }
    ch.image.assign(val.GetString(), val.GetStringLength());
    return true;
    }
  if(k == "sound") {
    if(!val.IsString()) { error = "Chapter patch 'sound' expects string"; return false; }
    ch.sound.assign(val.GetString(), val.GetStringLength());
    return true;
    }
  if(k == "duration_ms") {
    if(!val.IsInt()) { error = "Chapter patch 'duration_ms' expects int"; return false; }
    ch.durationMs = std::max(0, val.GetInt());
    return true;
    }
  if(k == "close_quests")
    return applyStringListPatch(ch.closeQuests, op, val, k, error);
  if(k == "on_enter_hook") {
    if(!val.IsString()) { error = "Chapter patch 'on_enter_hook' expects string"; return false; }
    ch.onEnterHook.assign(val.GetString(), val.GetStringLength());
    return true;
    }
  if(k == "disabled") {
    if(!val.IsBool()) { error = "Chapter patch 'disabled' expects bool"; return false; }
    ch.disabled = val.GetBool();
    return true;
    }
  error = "Unsupported chapter patch field '" + std::string(k) + "'";
  return false;
  }

bool applyTriggerField(TriggerDef& tr, std::string_view k, std::string_view op,
                       const rapidjson::Value& val, std::string& error) {
  if(k == "vob_function") {
    if(!val.IsString()) { error = "Trigger patch 'vob_function' expects string"; return false; }
    tr.vobFunction = upperAscii(std::string_view(val.GetString(), val.GetStringLength()));
    return true;
    }
  if(k == "world") {
    if(!val.IsString()) { error = "Trigger patch 'world' expects string"; return false; }
    tr.world = upperAscii(std::string_view(val.GetString(), val.GetStringLength()));
    return true;
    }
  if(k == "once") {
    if(!val.IsBool()) { error = "Trigger patch 'once' expects bool"; return false; }
    tr.once = val.GetBool();
    return true;
    }
  if(k == "requires_chapter_min") {
    if(!val.IsInt()) { error = "Trigger patch 'requires_chapter_min' expects int"; return false; }
    tr.requiresChapterMin = val.GetInt();
    return true;
    }
  if(k == "requires_flags")
    return applyStringListPatch(tr.requiresFlags, op, val, k, error);
  if(k == "actions")
    return applyActionsPatch(tr.actions, op, val, error);
  if(k == "on_trigger_hook") {
    if(!val.IsString()) { error = "Trigger patch 'on_trigger_hook' expects string"; return false; }
    tr.onTriggerHook.assign(val.GetString(), val.GetStringLength());
    return true;
    }
  if(k == "disabled") {
    if(!val.IsBool()) { error = "Trigger patch 'disabled' expects bool"; return false; }
    tr.disabled = val.GetBool();
    return true;
    }
  error = "Unsupported trigger patch field '" + std::string(k) + "'";
  return false;
  }

} // namespace

bool ContentRegistry::tryApplyStoryPatchEntry(const std::string& modId, std::string_view domainHint,
                                              std::string_view target, std::string_view op,
                                              const void* patchObjPtr,
                                              std::vector<std::string>& warnings, std::string& error,
                                              bool& handled) {
  handled = false;
  const bool wantChapter = (domainHint == "chapters") || (domainHint.empty() && findChapter(target) != nullptr);
  const bool wantTrigger = (domainHint == "triggers") || (domainHint.empty() && findTrigger(target) != nullptr);
  if(!wantChapter && !wantTrigger)
    return true;

  const auto& pVal = *static_cast<const rapidjson::Value*>(patchObjPtr);
  handled = true;

  auto applyToEntry = [&](std::string_view domain, const std::string& resolvedId, auto& entry, auto&& fieldFn) -> bool {
    if(op == "remove" || op == "disable") {
      entry.disabled = true;
      recordPatchField(modId, domain, resolvedId, "disabled", op, warnings);
      return true;
      }
    if(auto fIt = pVal.FindMember("field"); fIt != pVal.MemberEnd() && fIt->value.IsString()) {
      const std::string fieldName(fIt->value.GetString(), fIt->value.GetStringLength());
      auto vIt = pVal.FindMember("value");
      if(vIt == pVal.MemberEnd()) {
        error = "Patch for '" + resolvedId + "' field '" + fieldName + "' requires 'value'";
        return false;
        }
      if(!fieldFn(entry, fieldName, op, vIt->value, error))
        return false;
      recordPatchField(modId, domain, resolvedId, fieldName, op, warnings);
      return true;
      }
    if(auto vIt = pVal.FindMember("value"); vIt != pVal.MemberEnd() && vIt->value.IsObject()) {
      for(auto m = vIt->value.MemberBegin(); m != vIt->value.MemberEnd(); ++m) {
        const std::string fieldName(m->name.GetString(), m->name.GetStringLength());
        if(!fieldFn(entry, fieldName, op, m->value, error))
          return false;
        recordPatchField(modId, domain, resolvedId, fieldName, op, warnings);
        }
      return true;
      }
    if(auto sIt = pVal.FindMember("set"); sIt != pVal.MemberEnd() && sIt->value.IsObject()) {
      for(auto m = sIt->value.MemberBegin(); m != sIt->value.MemberEnd(); ++m) {
        const std::string fieldName(m->name.GetString(), m->name.GetStringLength());
        if(!fieldFn(entry, fieldName, "set", m->value, error))
          return false;
        recordPatchField(modId, domain, resolvedId, fieldName, "set", warnings);
        }
      return true;
      }
    error = "Story patch for '" + resolvedId + "' requires 'field'+'value', 'value' object, or 'set' object";
    return false;
    };

  if(wantChapter) {
    auto it = findMutableAlias(chaptersById, target);
    if(it == chaptersById.end()) {
      error = "Patch target '" + std::string(target) + "' not found in chapters";
      return false;
      }
    return applyToEntry("chapters", it->first, it->second, applyChapterField);
    }

  auto it = findMutableAlias(triggersById, target);
  if(it == triggersById.end()) {
    error = "Patch target '" + std::string(target) + "' not found in triggers";
    return false;
    }
  return applyToEntry("triggers", it->first, it->second, applyTriggerField);
  }

namespace detail {

bool applyQuestExtendedField(QuestDef& q, std::string_view k, std::string_view op,
                             const void* jsonValPtr, std::string& error) {
  const auto& val = *static_cast<const rapidjson::Value*>(jsonValPtr);
  if(k == "topic_symbol") {
    if(!val.IsString()) { error = "Quest patch 'topic_symbol' expects string"; return false; }
    q.topicSymbol.assign(val.GetString(), val.GetStringLength());
    return true;
    }
  if(k == "close_on_chapter") {
    if(!val.IsInt()) { error = "Quest patch 'close_on_chapter' expects int"; return false; }
    q.closeOnChapter = val.GetInt();
    return true;
    }
  if(k == "close_status") {
    if(!val.IsString()) { error = "Quest patch 'close_status' expects string"; return false; }
    const auto st = parseQuestStatus(std::string_view(val.GetString(), val.GetStringLength()));
    if(!st.has_value()) { error = "Invalid close_status in quest patch"; return false; }
    q.closeStatus = *st;
    return true;
    }
  if(k == "close_exclude_guilds") {
    if(op == "array_add" && val.IsInt()) {
      q.closeExcludeGuilds.push_back(val.GetInt());
      return true;
      }
    if(op == "array_remove" && val.IsInt()) {
      q.closeExcludeGuilds.erase(std::remove(q.closeExcludeGuilds.begin(), q.closeExcludeGuilds.end(), val.GetInt()),
                                 q.closeExcludeGuilds.end());
      return true;
      }
    if(!val.IsArray()) { error = "Quest patch 'close_exclude_guilds' expects int array"; return false; }
    q.closeExcludeGuilds.clear();
    for(const auto& x : val.GetArray()) {
      if(!x.IsInt()) { error = "Quest patch 'close_exclude_guilds' element must be int"; return false; }
      q.closeExcludeGuilds.push_back(x.GetInt());
      }
    return true;
    }
  if(k == "on_start_hook") {
    if(!val.IsString()) { error = "Quest patch 'on_start_hook' expects string"; return false; }
    q.onStartHook.assign(val.GetString(), val.GetStringLength());
    return true;
    }
  if(k == "on_complete_hook") {
    if(!val.IsString()) { error = "Quest patch 'on_complete_hook' expects string"; return false; }
    q.onCompleteHook.assign(val.GetString(), val.GetStringLength());
    return true;
    }
  return false;
  }

bool applyDialogExtendedField(DialogDef& d, std::string_view k, std::string_view op,
                              const void* jsonValPtr, std::string& error) {
  const auto& val = *static_cast<const rapidjson::Value*>(jsonValPtr);
  if(k == "trade") {
    if(!val.IsBool()) { error = "Dialog patch 'trade' expects bool"; return false; }
    d.trade = val.GetBool();
    return true;
    }
  if(k == "requires_chapter_min") {
    if(!val.IsInt()) { error = "Dialog patch 'requires_chapter_min' expects int"; return false; }
    d.requiresChapterMin = val.GetInt();
    return true;
    }
  if(k == "requires_chapter_max") {
    if(!val.IsInt()) { error = "Dialog patch 'requires_chapter_max' expects int"; return false; }
    d.requiresChapterMax = val.GetInt();
    return true;
    }
  if(k == "requires_flags")
    return applyStringListPatch(d.requiresFlags, op, val, k, error);
  if(k == "requires_known_dialogs")
    return applyStringListPatch(d.requiresKnownDialogs, op, val, k, error);
  if(k == "exec_hook") {
    if(!val.IsString()) { error = "Dialog patch 'exec_hook' expects string"; return false; }
    d.execHook.assign(val.GetString(), val.GetStringLength());
    return true;
    }
  if(k == "choices_hook") {
    if(!val.IsString()) { error = "Dialog patch 'choices_hook' expects string"; return false; }
    d.choicesHook.assign(val.GetString(), val.GetStringLength());
    return true;
    }
  if(k == "actions")
    return applyActionsPatch(d.actions, op, val, error);
  if(k == "choices") {
    if(op == "array_add") {
      if(val.IsObject()) {
        DialogChoiceDef ch;
        if(!parseChoiceValue(val, ch, error))
          return false;
        d.choices.push_back(std::move(ch));
        return true;
        }
      if(val.IsArray()) {
        for(const auto& x : val.GetArray()) {
          DialogChoiceDef ch;
          if(!parseChoiceValue(x, ch, error))
            return false;
          d.choices.push_back(std::move(ch));
          }
        return true;
        }
      error = "Dialog patch 'choices' array_add expects object or array";
      return false;
      }
    if(op == "array_remove") {
      if(!val.IsString()) { error = "Dialog patch 'choices' array_remove expects choice id string"; return false; }
      const std::string_view rem(val.GetString(), val.GetStringLength());
      d.choices.erase(std::remove_if(d.choices.begin(), d.choices.end(),
                                     [&](const DialogChoiceDef& c) { return c.id == rem; }),
                      d.choices.end());
      return true;
      }
    if(!val.IsArray()) { error = "Dialog patch 'choices' expects array"; return false; }
    d.choices.clear();
    for(const auto& x : val.GetArray()) {
      DialogChoiceDef ch;
      if(!parseChoiceValue(x, ch, error))
        return false;
      d.choices.push_back(std::move(ch));
      }
    return true;
    }
  return false;
  }

} // namespace detail

} // namespace modkit
