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

bool isValidActionKind(std::string_view kind) noexcept {
  return kind == "quest_start" || kind == "quest_entry" || kind == "quest_status" ||
         kind == "set_flag" || kind == "add_flag" ||
         kind == "give_item" || kind == "take_item" || kind == "give_xp" ||
         kind == "set_chapter" || kind == "trigger" || kind == "set_routine" ||
         kind == "open_trade" || kind == "end_dialog" || kind == "emit_fact";
  }

bool parseLineObj(const rapidjson::Value& obj, DialogLineDef& out, std::string& error) {
  if(!obj.IsObject()) {
    error = "Dialog line must be an object";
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

bool parseActionObj(const rapidjson::Value& obj, DialogActionDef& out, std::string& error) {
  if(!obj.IsObject()) {
    error = "Story action must be an object";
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
      error = "Invalid quest status in story action";
      return false;
      }
    out.status = *st;
    }
  return true;
  }

bool parseChoiceObj(const rapidjson::Value& obj, DialogChoiceDef& out, std::string& error) {
  if(!obj.IsObject()) {
    error = "Dialog choice must be an object";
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
      if(!parseLineObj(l, line, error))
        return false;
      if(!line.text.empty())
        out.lines.push_back(std::move(line));
      }
    }
  if(auto it = obj.FindMember("actions"); it != obj.MemberEnd() && it->value.IsArray()) {
    for(const auto& a : it->value.GetArray()) {
      DialogActionDef act;
      if(!parseActionObj(a, act, error))
        return false;
      out.actions.push_back(std::move(act));
      }
    }
  return true;
  }

bool validateActions(const std::vector<DialogActionDef>& actions, std::string_view ownerId, std::string& error) {
  for(const auto& act : actions) {
    if(!isValidActionKind(act.kind)) {
      error = "Story entry '" + std::string(ownerId) + "' has invalid action kind '" + act.kind + "'";
      return false;
      }
    if(act.kind == "set_chapter" && act.intValue < 1) {
      error = "Story entry '" + std::string(ownerId) + "' set_chapter action requires int_value >= 1";
      return false;
      }
    }
  return true;
  }

} // namespace

bool ContentRegistry::registerChapter(ChapterDef def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen; cannot register chapter '" + def.id + "'";
    return false;
    }
  if(!isValidCanonicalId(def.id)) {
    error = "Invalid canonical chapter ID '" + def.id + "'";
    return false;
    }
  const auto ns = namespaceOf(def.id);
  if(!def.ownerMod.empty() && ns != def.ownerMod) {
    error = "Mod '" + def.ownerMod + "' cannot declare chapter '" + def.id + "' in foreign namespace";
    return false;
    }
  const auto alias = canonicalAliasId(def.id);
  if(chaptersById.find(def.id) != chaptersById.end() ||
     (!alias.empty() && chaptersById.find(alias) != chaptersById.end())) {
    error = "Duplicate chapter ID: " + def.id;
    return false;
    }
  if(def.chapter < 1) {
    error = "Chapter '" + def.id + "' must have chapter >= 1";
    return false;
    }
  if(def.ownerMod.empty())
    def.ownerMod = std::string(ns);
  chaptersById.emplace(def.id, std::move(def));
  return true;
  }

bool ContentRegistry::registerTrigger(TriggerDef def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen; cannot register trigger '" + def.id + "'";
    return false;
    }
  if(!isValidCanonicalId(def.id)) {
    error = "Invalid canonical trigger ID '" + def.id + "'";
    return false;
    }
  const auto ns = namespaceOf(def.id);
  if(!def.ownerMod.empty() && ns != def.ownerMod) {
    error = "Mod '" + def.ownerMod + "' cannot declare trigger '" + def.id + "' in foreign namespace";
    return false;
    }
  const auto alias = canonicalAliasId(def.id);
  if(triggersById.find(def.id) != triggersById.end() ||
     (!alias.empty() && triggersById.find(alias) != triggersById.end())) {
    error = "Duplicate trigger ID: " + def.id;
    return false;
    }
  if(def.ownerMod.empty())
    def.ownerMod = std::string(ns);
  if(!def.vobFunction.empty())
    def.vobFunction = upperAscii(def.vobFunction);
  if(!def.world.empty())
    def.world = upperAscii(def.world);
  triggersById.emplace(def.id, std::move(def));
  return true;
  }

const ChapterDef* ContentRegistry::findChapter(std::string_view canonicalId) const {
  if(auto it = chaptersById.find(canonicalId); it != chaptersById.end())
    return &it->second;
  if(const auto alias = canonicalAliasId(canonicalId); !alias.empty())
    if(auto it = chaptersById.find(alias); it != chaptersById.end())
      return &it->second;
  return nullptr;
  }

const ChapterDef* ContentRegistry::findChapterByNumber(int32_t chapter) const {
  const ChapterDef* stockFallback = nullptr;
  for(const auto& [id, ch] : chaptersById) {
    (void)id;
    if(ch.disabled || ch.chapter != chapter)
      continue;
    if(ch.ownerMod != "base_gothic" && ch.ownerMod != "gothic")
      return &ch;
    stockFallback = &ch;
    }
  return stockFallback;
  }

const TriggerDef* ContentRegistry::findTrigger(std::string_view canonicalId) const {
  if(auto it = triggersById.find(canonicalId); it != triggersById.end())
    return &it->second;
  if(const auto alias = canonicalAliasId(canonicalId); !alias.empty())
    if(auto it = triggersById.find(alias); it != triggersById.end())
      return &it->second;
  return nullptr;
  }

std::vector<const TriggerDef*> ContentRegistry::triggersForFunction(std::string_view vobFunction) const {
  std::vector<const TriggerDef*> out;
  if(vobFunction.empty())
    return out;
  const std::string upper = upperAscii(vobFunction);
  for(const auto& [id, trig] : triggersById) {
    if(trig.disabled)
      continue;
    if(trig.vobFunction == upper || id == vobFunction || canonicalAliasId(id) == vobFunction)
      out.push_back(&trig);
    }
  return out;
  }

bool ContentRegistry::hasTriggerForFunction(std::string_view vobFunction) const {
  if(vobFunction.empty())
    return false;
  const std::string upper = upperAscii(vobFunction);
  for(const auto& [id, trig] : triggersById) {
    if(trig.vobFunction == upper || id == vobFunction || canonicalAliasId(id) == vobFunction)
      return true;
    }
  return false;
  }

bool ContentRegistry::loadStoryJson(const std::string& modId, std::string_view jsonText, std::string& error) {
  rapidjson::Document doc;
  doc.Parse(jsonText.data(), jsonText.size());
  if(doc.HasParseError() || !doc.IsObject())
    return true; // parse errors already handled by loadDataJson

  if(auto chIt = doc.FindMember("chapters"); chIt != doc.MemberEnd() && chIt->value.IsArray()) {
    for(const auto& v : chIt->value.GetArray()) {
      if(!v.IsObject()) {
        error = "Chapter entry must be an object";
        return false;
        }
      ChapterDef def;
      def.ownerMod = modId;
      if(auto it = v.FindMember("id"); it != v.MemberEnd() && it->value.IsString())
        def.id.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = v.FindMember("chapter"); it != v.MemberEnd() && it->value.IsInt())
        def.chapter = it->value.GetInt();
      if(auto it = v.FindMember("title"); it != v.MemberEnd() && it->value.IsString())
        def.title.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = v.FindMember("subtitle"); it != v.MemberEnd() && it->value.IsString())
        def.subtitle.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = v.FindMember("image"); it != v.MemberEnd() && it->value.IsString())
        def.image.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = v.FindMember("sound"); it != v.MemberEnd() && it->value.IsString())
        def.sound.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = v.FindMember("duration_ms"); it != v.MemberEnd() && it->value.IsInt())
        def.durationMs = std::max(0, it->value.GetInt());
      if(auto it = v.FindMember("close_quests"); it != v.MemberEnd() && it->value.IsArray()) {
        for(const auto& q : it->value.GetArray())
          if(q.IsString())
            def.closeQuests.emplace_back(q.GetString(), q.GetStringLength());
        }
      if(auto it = v.FindMember("on_enter_hook"); it != v.MemberEnd() && it->value.IsString())
        def.onEnterHook.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = v.FindMember("disabled"); it != v.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(!registerChapter(std::move(def), error))
        return false;
      }
    }

  if(auto trIt = doc.FindMember("triggers"); trIt != doc.MemberEnd() && trIt->value.IsArray()) {
    for(const auto& v : trIt->value.GetArray()) {
      if(!v.IsObject()) {
        error = "Trigger entry must be an object";
        return false;
        }
      TriggerDef def;
      def.ownerMod = modId;
      if(auto it = v.FindMember("id"); it != v.MemberEnd() && it->value.IsString())
        def.id.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = v.FindMember("vob_function"); it != v.MemberEnd() && it->value.IsString())
        def.vobFunction.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = v.FindMember("world"); it != v.MemberEnd() && it->value.IsString())
        def.world.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = v.FindMember("once"); it != v.MemberEnd() && it->value.IsBool())
        def.once = it->value.GetBool();
      if(auto it = v.FindMember("requires_chapter_min"); it != v.MemberEnd() && it->value.IsInt())
        def.requiresChapterMin = it->value.GetInt();
      if(auto it = v.FindMember("requires_flags"); it != v.MemberEnd() && it->value.IsArray()) {
        for(const auto& f : it->value.GetArray())
          if(f.IsString())
            def.requiresFlags.emplace_back(f.GetString(), f.GetStringLength());
        }
      if(auto it = v.FindMember("actions"); it != v.MemberEnd() && it->value.IsArray()) {
        for(const auto& a : it->value.GetArray()) {
          DialogActionDef act;
          if(!parseActionObj(a, act, error))
            return false;
          def.actions.push_back(std::move(act));
          }
        }
      if(auto it = v.FindMember("on_trigger_hook"); it != v.MemberEnd() && it->value.IsString())
        def.onTriggerHook.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = v.FindMember("disabled"); it != v.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(!registerTrigger(std::move(def), error))
        return false;
      }
    }

  if(auto ambIt = doc.FindMember("ambient_dialogs"); ambIt != doc.MemberEnd() && ambIt->value.IsArray()) {
    for(const auto& v : ambIt->value.GetArray()) {
      if(!v.IsObject()) {
        error = "Ambient dialog entry must be an object";
        return false;
        }
      AmbientDialogDef def;
      def.ownerMod = modId;
      if(auto it = v.FindMember("guild"); it != v.MemberEnd() && it->value.IsInt())
        def.guild = it->value.GetInt();
      if(auto it = v.FindMember("npc_types"); it != v.MemberEnd() && it->value.IsUint())
        def.npcTypes = it->value.GetUint();
      if(auto it = v.FindMember("voice"); it != v.MemberEnd() && it->value.IsInt())
        def.voice = it->value.GetInt();
      if(auto it = v.FindMember("suffix"); it != v.MemberEnd() && it->value.IsString())
        def.suffix.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = v.FindMember("dialogs"); it != v.MemberEnd() && it->value.IsArray()) {
        for(const auto& d : it->value.GetArray()) {
          if(d.IsString())
            def.dialogs.emplace_back(d.GetString(), d.GetStringLength());
          else if(d.IsUint())
            def.dialogs.push_back(std::to_string(d.GetUint()));
          }
        }
      ambientDialogList.push_back(std::move(def));
      }
    }

  return true;
  }

bool ContentRegistry::validateStoryFreeze(std::string& error) const {
  for(const auto& [id, q] : questsById) {
    if(q.disabled)
      continue;
    if(q.closeOnChapter < 0 || q.closeOnChapter > 99) {
      error = "Quest '" + id + "' close_on_chapter out of range [0, 99]";
      return false;
      }
    }
  for(const auto& [id, d] : dialogsById) {
    if(d.disabled)
      continue;
    if(d.requiresChapterMin < 0 || d.requiresChapterMax < 0 ||
       (d.requiresChapterMax > 0 && d.requiresChapterMin > d.requiresChapterMax)) {
      error = "Dialog '" + id + "' has invalid requires_chapter range";
      return false;
      }
    if(!validateActions(d.actions, id, error))
      return false;
    std::unordered_set<std::string_view> seenChoiceIds;
    for(const auto& ch : d.choices) {
      if(ch.id.empty()) {
        error = "Dialog '" + id + "' has sub-choice with empty id";
        return false;
        }
      if(!seenChoiceIds.insert(ch.id).second) {
        error = "Dialog '" + id + "' has duplicate sub-choice id '" + ch.id + "'";
        return false;
        }
      if(!validateActions(ch.actions, id + "#" + ch.id, error))
        return false;
      }
    }
  for(const auto& [id, ch] : chaptersById) {
    if(ch.disabled)
      continue;
    if(ch.chapter < 1) {
      error = "Chapter '" + id + "' must have chapter >= 1";
      return false;
      }
    }
  for(const auto& [id, tr] : triggersById) {
    if(tr.disabled)
      continue;
    if(tr.vobFunction.empty()) {
      error = "Trigger '" + id + "' must have non-empty vob_function";
      return false;
      }
    if(tr.requiresChapterMin < 0) {
      error = "Trigger '" + id + "' requires_chapter_min must be >= 0";
      return false;
      }
    if(!validateActions(tr.actions, id, error))
      return false;
    }
  return true;
  }

void ContentRegistry::clearStory() {
  chaptersById.clear();
  triggersById.clear();
  ambientDialogList.clear();
  }

namespace detail {

bool parseQuestExtendedFields(QuestDef& q, const void* jsonObjPtr, std::string& error) {
  const auto& v = *static_cast<const rapidjson::Value*>(jsonObjPtr);
  if(auto it = v.FindMember("topic_symbol"); it != v.MemberEnd() && it->value.IsString())
    q.topicSymbol.assign(it->value.GetString(), it->value.GetStringLength());
  if(auto it = v.FindMember("close_on_chapter"); it != v.MemberEnd() && it->value.IsInt())
    q.closeOnChapter = it->value.GetInt();
  if(auto it = v.FindMember("close_status"); it != v.MemberEnd() && it->value.IsString()) {
    const auto st = parseQuestStatus(std::string_view(it->value.GetString(), it->value.GetStringLength()));
    if(!st.has_value()) {
      error = "Invalid close_status in quest '" + q.id + "'";
      return false;
      }
    q.closeStatus = *st;
    }
  if(auto it = v.FindMember("close_exclude_guilds"); it != v.MemberEnd() && it->value.IsArray()) {
    q.closeExcludeGuilds.clear();
    for(const auto& g : it->value.GetArray())
      if(g.IsInt())
        q.closeExcludeGuilds.push_back(g.GetInt());
    }
  if(auto it = v.FindMember("on_start_hook"); it != v.MemberEnd() && it->value.IsString())
    q.onStartHook.assign(it->value.GetString(), it->value.GetStringLength());
  if(auto it = v.FindMember("on_complete_hook"); it != v.MemberEnd() && it->value.IsString())
    q.onCompleteHook.assign(it->value.GetString(), it->value.GetStringLength());
  return true;
  }

bool parseDialogExtendedFields(DialogDef& d, const void* jsonObjPtr, std::string& error) {
  const auto& v = *static_cast<const rapidjson::Value*>(jsonObjPtr);
  if(auto it = v.FindMember("trade"); it != v.MemberEnd() && it->value.IsBool())
    d.trade = it->value.GetBool();
  if(auto it = v.FindMember("requires_chapter_min"); it != v.MemberEnd() && it->value.IsInt())
    d.requiresChapterMin = it->value.GetInt();
  if(auto it = v.FindMember("requires_chapter_max"); it != v.MemberEnd() && it->value.IsInt())
    d.requiresChapterMax = it->value.GetInt();
  if(auto it = v.FindMember("requires_flags"); it != v.MemberEnd() && it->value.IsArray()) {
    for(const auto& f : it->value.GetArray())
      if(f.IsString())
        d.requiresFlags.emplace_back(f.GetString(), f.GetStringLength());
    }
  if(auto it = v.FindMember("requires_known_dialogs"); it != v.MemberEnd() && it->value.IsArray()) {
    for(const auto& kd : it->value.GetArray())
      if(kd.IsString())
        d.requiresKnownDialogs.emplace_back(kd.GetString(), kd.GetStringLength());
    }
  if(auto it = v.FindMember("exec_hook"); it != v.MemberEnd() && it->value.IsString())
    d.execHook.assign(it->value.GetString(), it->value.GetStringLength());
  if(auto it = v.FindMember("choices_hook"); it != v.MemberEnd() && it->value.IsString())
    d.choicesHook.assign(it->value.GetString(), it->value.GetStringLength());
  if(auto it = v.FindMember("condition_symbol"); it != v.MemberEnd() && it->value.IsString())
    d.conditionSymbol.assign(it->value.GetString(), it->value.GetStringLength());
  if(auto it = v.FindMember("info_symbol"); it != v.MemberEnd() && it->value.IsString())
    d.infoSymbol.assign(it->value.GetString(), it->value.GetStringLength());
  // Re-enrich existing lines with audio/anim if present
  if(auto it = v.FindMember("lines"); it != v.MemberEnd() && it->value.IsArray()) {
    size_t idx = 0;
    for(const auto& lVal : it->value.GetArray()) {
      if(!lVal.IsObject())
        continue;
      auto tIt = lVal.FindMember("text");
      if(tIt == lVal.MemberEnd() || !tIt->value.IsString() || tIt->value.GetStringLength() == 0)
        continue;
      if(idx < d.lines.size()) {
        if(auto a = lVal.FindMember("audio"); a != lVal.MemberEnd() && a->value.IsString())
          d.lines[idx].audio.assign(a->value.GetString(), a->value.GetStringLength());
        if(auto an = lVal.FindMember("anim"); an != lVal.MemberEnd() && an->value.IsString())
          d.lines[idx].anim.assign(an->value.GetString(), an->value.GetStringLength());
        }
      ++idx;
      }
    }
  if(auto it = v.FindMember("choices"); it != v.MemberEnd() && it->value.IsArray()) {
    for(const auto& cVal : it->value.GetArray()) {
      DialogChoiceDef ch;
      if(!parseChoiceObj(cVal, ch, error))
        return false;
      d.choices.push_back(std::move(ch));
      }
    }
  if(auto it = v.FindMember("actions"); it != v.MemberEnd() && it->value.IsArray()) {
    for(const auto& aVal : it->value.GetArray()) {
      DialogActionDef act;
      if(!parseActionObj(aVal, act, error))
        return false;
      d.actions.push_back(std::move(act));
      }
    }
  return true;
  }

} // namespace detail

} // namespace modkit
