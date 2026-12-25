#include "rpg_story.h"

#include "modkit_text.h"
#include "storygraph/exprjson.h"
#include "storygraph/nativeexec.h"

#include <rapidjson/document.h>

#include <algorithm>
#include <tuple>

namespace modkit {
namespace {

using detail::toLowerAscii;
using detail::toUpperAscii;

thread_local uint32_t tlsTriggerDepth = 0;

QuestLog::Section toLogSection(QuestSection s) noexcept {
  return s == QuestSection::Note ? QuestLog::Section::Note : QuestLog::Section::Mission;
  }

QuestLog::Status toLogStatus(QuestStatus s) noexcept {
  switch(s) {
    case QuestStatus::Running:  return QuestLog::Status::Running;
    case QuestStatus::Success:  return QuestLog::Status::Success;
    case QuestStatus::Failed:   return QuestLog::Status::Failed;
    case QuestStatus::Obsolete: return QuestLog::Status::Obsolete;
    case QuestStatus::None:     return QuestLog::Status::Running;
    }
  return QuestLog::Status::Running;
  }

std::string makeKnownKey(std::string_view npcSymbol, std::string_view dialogId) {
  return "known:" + toUpperAscii(npcSymbol) + ":" + std::string(dialogId);
  }

std::string makeKnownAnyKey(std::string_view dialogId) {
  return "known_any:" + std::string(dialogId);
  }

std::string makeTriggerOnceKey(std::string_view triggerId) {
  return "trigger:" + std::string(triggerId);
  }

std::string makeFlagKey(std::string_view name) {
  return std::string(RpgStoryRuntime::FlagPrefix) + std::string(name);
  }

std::string_view pickBestLocalizedText(const std::map<std::string, std::string>& textMap) {
  if(auto it = textMap.find("default"); it != textMap.end() && !it->second.empty())
    return it->second;
  if(auto it = textMap.find("en"); it != textMap.end() && !it->second.empty())
    return it->second;
  for(const auto& [k, v] : textMap) {
    (void)k;
    if(!v.empty())
      return v;
    }
  return {};
  }

std::string stripAudioExtLower(std::string_view s) {
  std::string out = toLowerAscii(s);
  if(out.ends_with(".wav") || out.ends_with(".ogg"))
    out.resize(out.size() - 4);
  return out;
  }

// Lightweight unified StoryIR NativeExecutionHost backed directly by ModStateStore + IWorldAdapter.
// Runs declarative `condition_ir` / `steps_ir` identically for standalone games, mods, and stock patches.
class ModStoryIrHost final : public storygraph::NativeExecutionHost {
  public:
    ModStoryIrHost(const ContentRegistry* reg,
                   ModStateStore* writableStore,
                   const ModStateStore& readStore,
                   IWorldAdapter* world,
                   EntityId player,
                   EntityId npc,
                   std::string_view ownerMod,
                   std::string_view npcSymbol,
                   bool allowEffects,
                   const RpgStoryRuntime::ChapterAdvanceHook* onChapterAdvance = nullptr,
                   const RpgStoryRuntime::TriggerFireHook* onTriggerFire = nullptr,
                   const RpgStoryRuntime::QuestChangedSink* onQuestChanged = nullptr,
                   const RpgStoryRuntime::XpAddedSink* onXpAdded = nullptr)
      : reg(reg), writableStore(writableStore), readStore(readStore), world(world),
        player(player), npc(npc), ownerMod(ownerMod), npcSymbol(npcSymbol), effects(allowEffects),
        onChapterAdvance(onChapterAdvance), onTriggerFire(onTriggerFire),
        onQuestChanged(onQuestChanged), onXpAdded(onXpAdded) {}

    bool hasVariable(std::string_view name, bool instanceOnly) const override {
      if(name.empty())
        return false;
      const std::string up = toUpperAscii(name);
      if(up == "SELF" || up == "OTHER" || up == "HERO")
        return true;
      return !instanceOnly;
      }

    bool hasMember(std::string_view, uint16_t) const override { return false; }

    bool acceptsCall(std::string_view name, bool external) const override {
      if(!external)
        return false;
      return findFunction(name).has_value();
      }

    std::optional<int32_t> symbolIndex(std::string_view name) const override {
      // Preserve canonical namespaced IDs (e.g. "demo:key") verbatim so case-sensitive
      // inventory/dialog lookups match; normalize legacy unnamespaced Daedalus symbols to uppercase.
      const std::string key = (name.find(':') != std::string_view::npos) ? std::string(name) : toUpperAscii(name);
      for(size_t i = 0; i < symTable.size(); ++i) {
        if(symTable[i] == key)
          return int32_t(i + 1);
        }
      symTable.push_back(key);
      return int32_t(symTable.size());
      }

    void resolveOutputKey(std::string&, bool) const override {}

    std::string instanceName(storygraph::NativeInstance id) const override {
      if(id == kHeroInst)
        return "HERO";
      if(id == kNpcInst)
        return std::string(npcSymbol);
      return {};
      }

    std::optional<storygraph::NativeValue> read(const storygraph::NativeSlot& slot, std::string&) override {
      using storygraph::NativeValue;
      const std::string up = toUpperAscii(slot.name);
      if(slot.kind == storygraph::NativeSlot::Instance) {
        if(up == "SELF")
          return NativeValue::instance(kNpcInst);
        if(up == "OTHER" || up == "HERO")
          return NativeValue::instance(kHeroInst);
        return NativeValue::instance(0);
        }
      if(up == "CHAPTER" || (world && world->symbolBridge() && world->symbolBridge()->isChapterGlobal(slot.name))) {
        if(world != nullptr) {
          if(const auto ch = world->currentChapter(); ch.has_value())
            return NativeValue::integer(*ch);
          }
        return NativeValue::integer(RpgStoryRuntime::chapter(readStore));
        }
      if(up == "TRUE")
        return NativeValue::integer(1);
      if(up == "FALSE")
        return NativeValue::integer(0);
      std::string storyKey(RpgStoryRuntime::FlagPrefix);
      storyKey.append(slot.name);
      if(readStore.get(RpgStoryRuntime::StoryNamespace, storyKey).has_value())
        return NativeValue::integer(RpgStoryRuntime::flag(readStore, slot.name));
      std::string upperKey(RpgStoryRuntime::FlagPrefix);
      upperKey.append(up);
      if(readStore.get(RpgStoryRuntime::StoryNamespace, upperKey).has_value())
        return NativeValue::integer(RpgStoryRuntime::flag(readStore, up));
      if(world != nullptr) {
        if(auto* sb = world->symbolBridge()) {
          if(const auto v = sb->getInt(slot.name); v.has_value())
            return NativeValue::integer(*v);
          }
        if(const auto c = world->storyConst(slot.name); c.has_value())
          return NativeValue::integer(*c);
        }
      return NativeValue::integer(0);
      }

    bool write(const storygraph::NativeSlot& slot, const storygraph::NativeValue& value, std::string& error) override {
      if(!effects || writableStore == nullptr) {
        error = "StoryIR write not allowed in read-only context";
        return false;
        }
      if(slot.kind != storygraph::NativeSlot::Variable || value.type != storygraph::NativeValue::Int) {
        error = "StoryIR unsupported write target " + std::string(slot.name);
        return false;
        }
      const std::string up = toUpperAscii(slot.name);
      if(up == "CHAPTER" || (world && world->symbolBridge() && world->symbolBridge()->isChapterGlobal(slot.name))) {
        if(onChapterAdvance != nullptr && *onChapterAdvance)
          (*onChapterAdvance)(value.i);
        else
          RpgStoryRuntime::setChapter(*writableStore, value.i);
        return true;
        }
      RpgStoryRuntime::setFlag(*writableStore, slot.name, value.i);
      if(world != nullptr) {
        if(auto* sb = world->symbolBridge())
          sb->setInt(slot.name, value.i);
        }
      return true;
      }

    std::optional<storygraph::NativeFunction> findFunction(std::string_view name) const override {
      using storygraph::NativeFunction;
      using storygraph::NativeValue;
      const std::string up = toUpperAscii(name);
      if(up == "NPC_KNOWSINFO" || up == "KNOWS_DIALOG")
        return NativeFunction{{NativeValue::Inst, NativeValue::Int}, NativeValue::Int, nullptr};
      if(up == "NPC_HASITEMS")
        return NativeFunction{{NativeValue::Inst, NativeValue::Int}, NativeValue::Int, nullptr};
      if(up == "GET_FLAG" || up == "STORY_FLAG")
        return NativeFunction{{NativeValue::Str}, NativeValue::Int, nullptr};
      if(!effects)
        return std::nullopt;
      if(up == "SET_FLAG" || up == "ADD_FLAG")
        return NativeFunction{{NativeValue::Str, NativeValue::Int}, std::nullopt, nullptr};
      if(up == "B_GIVEPLAYERXP" || up == "GIVE_XP")
        return NativeFunction{{NativeValue::Int}, std::nullopt, nullptr};
      if(up == "AI_OUTPUT")
        return NativeFunction{{NativeValue::Inst, NativeValue::Inst, NativeValue::Str}, std::nullopt, nullptr};
      if(up == "CREATEINVITEMS" || up == "GIVE_ITEM")
        return NativeFunction{{NativeValue::Inst, NativeValue::Str, NativeValue::Int}, std::nullopt, nullptr};
      if(up == "TAKE_ITEM")
        return NativeFunction{{NativeValue::Inst, NativeValue::Str, NativeValue::Int}, std::nullopt, nullptr};
      if(up == "NPC_EXCHANGEROUTINE" || up == "SET_ROUTINE")
        return NativeFunction{{NativeValue::Inst, NativeValue::Str}, std::nullopt, nullptr};
      if(up == "LOG_CREATETOPIC")
        return NativeFunction{{NativeValue::Str, NativeValue::Int}, std::nullopt, nullptr};
      if(up == "LOG_SETTOPICSTATUS")
        return NativeFunction{{NativeValue::Str, NativeValue::Int}, std::nullopt, nullptr};
      if(up == "B_LOGENTRY" || up == "LOG_ADDENTRY")
        return NativeFunction{{NativeValue::Str, NativeValue::Str}, std::nullopt, nullptr};
      if(up == "FIRE_TRIGGER")
        return NativeFunction{{NativeValue::Str}, std::nullopt, nullptr};
      if(up == "OPEN_TRADE" || up == "END_DIALOG")
        return NativeFunction{{}, std::nullopt, nullptr};
      return std::nullopt;
      }

    std::optional<storygraph::NativeValue> invoke(std::string_view name,
                                                  const std::vector<storygraph::NativeValue>& args,
                                                  std::string& error) override {
      auto call = invokeBound(name, args, error);
      if(!call)
        return std::nullopt;
      return std::move(call->value);
      }

    std::optional<storygraph::NativeCall> invokeBound(std::string_view name,
                                                      const std::vector<storygraph::NativeValue>& args,
                                                      std::string& error) override {
      using storygraph::NativeCall;
      using storygraph::NativeValue;
      const std::string up = toUpperAscii(name);
      auto entityFor = [&](storygraph::NativeInstance inst) -> EntityId {
        return inst == kHeroInst ? player : (inst == kNpcInst ? npc : EntityId{});
        };
      if((up == "NPC_KNOWSINFO" || up == "KNOWS_DIALOG") && args.size() == 2) {
        const std::string_view sym = symbolById(args[1].i);
        bool known = RpgStoryRuntime::knowsDialog(readStore, npcSymbol, sym) ||
                     RpgStoryRuntime::knowsDialogAny(readStore, sym);
        if(!known && world != nullptr)
          known = world->knowsStockDialog(sym);
        return NativeCall{NativeValue::integer(known ? 1 : 0), std::nullopt};
        }
      if(up == "NPC_HASITEMS" && args.size() == 2) {
        const EntityId ent = entityFor(args[0].inst);
        const std::string_view itemSym = symbolById(args[1].i);
        int32_t cnt = 0;
        if(world != nullptr && ent.valid() && !itemSym.empty())
          cnt = int32_t(world->itemCount(ent, itemSym));
        return NativeCall{NativeValue::integer(cnt), std::nullopt};
        }
      if((up == "GET_FLAG" || up == "STORY_FLAG") && args.size() == 1) {
        return NativeCall{NativeValue::integer(RpgStoryRuntime::flag(readStore, args[0].s)), std::nullopt};
        }
      if(!effects || writableStore == nullptr) {
        error = "StoryIR effect call not allowed in read-only context: " + std::string(name);
        return std::nullopt;
        }
      if(up == "SET_FLAG" && args.size() == 2) {
        RpgStoryRuntime::setFlag(*writableStore, args[0].s, args[1].i);
        if(world != nullptr)
          if(auto* sb = world->symbolBridge())
            sb->setInt(args[0].s, args[1].i);
        return NativeCall{NativeValue::integer(0), std::nullopt};
        }
      if(up == "ADD_FLAG" && args.size() == 2) {
        const int32_t next = RpgStoryRuntime::addFlag(*writableStore, args[0].s, args[1].i);
        if(world != nullptr)
          if(auto* sb = world->symbolBridge())
            sb->setInt(args[0].s, next);
        return NativeCall{NativeValue::integer(next), std::nullopt};
        }
      if((up == "B_GIVEPLAYERXP" || up == "GIVE_XP") && args.size() == 1) {
        if(world != nullptr && player.valid() && args[0].i > 0 && world->addXp(player, args[0].i)) {
          if(onXpAdded != nullptr && *onXpAdded)
            (*onXpAdded)(player, args[0].i);
          }
        return NativeCall{NativeValue::integer(0), std::nullopt};
        }
      if(up == "AI_OUTPUT" && args.size() == 3) {
        if(world != nullptr) {
          DialogLineDef line;
          line.hero = (args[0].inst == kHeroInst);
          line.text = args[2].s;
          if(reg != nullptr) {
            if(const auto txt = reg->findStringText(args[2].s, "default"); !txt.empty())
              line.text = std::string(txt);
            }
          world->playDialogLines(player, npc, {line});
          }
        return NativeCall{NativeValue::integer(0), std::nullopt};
        }
      if((up == "CREATEINVITEMS" || up == "GIVE_ITEM") && args.size() == 3) {
        const EntityId ent = entityFor(args[0].inst);
        if(world != nullptr && ent.valid() && !args[1].s.empty() && args[2].i > 0)
          world->giveItem(ent, args[1].s, uint32_t(args[2].i), std::nullopt);
        return NativeCall{NativeValue::integer(0), std::nullopt};
        }
      if(up == "TAKE_ITEM" && args.size() == 3) {
        const EntityId ent = entityFor(args[0].inst);
        if(world != nullptr && ent.valid() && !args[1].s.empty() && args[2].i > 0)
          world->consumeItem(ent, args[1].s, uint32_t(args[2].i), std::nullopt, std::nullopt);
        return NativeCall{NativeValue::integer(0), std::nullopt};
        }
      if((up == "NPC_EXCHANGEROUTINE" || up == "SET_ROUTINE") && args.size() == 2) {
        const EntityId ent = entityFor(args[0].inst);
        if(world != nullptr && ent.valid() && !args[1].s.empty())
          world->setRoutine(ent, args[1].s);
        return NativeCall{NativeValue::integer(0), std::nullopt};
        }
      if(up == "LOG_CREATETOPIC" && args.size() == 2) {
        const QuestSection sec = args[1].i == 2 ? QuestSection::Note : QuestSection::Mission;
        const uint64_t nowMs = world != nullptr ? world->gameTimeMs() : 0;
        auto& qs = writableStore->startQuest(args[0].s, args[0].s, sec, std::string(ownerMod), nowMs);
        if(world != nullptr)
          world->syncQuest(qs, {});
        if(onQuestChanged != nullptr && *onQuestChanged)
          (*onQuestChanged)(qs, {});
        return NativeCall{NativeValue::integer(0), std::nullopt};
        }
      if(up == "LOG_SETTOPICSTATUS" && args.size() == 2) {
        const uint64_t nowMs = world != nullptr ? world->gameTimeMs() : 0;
        QuestStatus st = QuestStatus::Running;
        switch(args[1].i) {
          case 2: st = QuestStatus::Success; break;
          case 3: st = QuestStatus::Failed; break;
          case 4: st = QuestStatus::Obsolete; break;
          default: st = QuestStatus::Running; break;
          }
        if(writableStore->setQuestStatus(args[0].s, st, nowMs)) {
          if(const auto* qs = writableStore->questState(args[0].s)) {
            if(world != nullptr)
              world->syncQuest(*qs, {});
            if(onQuestChanged != nullptr && *onQuestChanged)
              (*onQuestChanged)(*qs, {});
            }
          }
        return NativeCall{NativeValue::integer(0), std::nullopt};
        }
      if((up == "B_LOGENTRY" || up == "LOG_ADDENTRY") && args.size() == 2) {
        const uint64_t nowMs = world != nullptr ? world->gameTimeMs() : 0;
        if(writableStore->questState(args[0].s) == nullptr)
          writableStore->startQuest(args[0].s, args[0].s, QuestSection::Mission, std::string(ownerMod), nowMs);
        if(writableStore->addQuestEntry(args[0].s, args[1].s, nowMs)) {
          if(const auto* qs = writableStore->questState(args[0].s)) {
            if(world != nullptr)
              world->syncQuest(*qs, args[1].s);
            if(onQuestChanged != nullptr && *onQuestChanged)
              (*onQuestChanged)(*qs, args[1].s);
            }
          }
        return NativeCall{NativeValue::integer(0), std::nullopt};
        }
      if(up == "FIRE_TRIGGER" && args.size() == 1) {
        if(!args[0].s.empty() && onTriggerFire != nullptr && *onTriggerFire)
          (*onTriggerFire)(args[0].s);
        return NativeCall{NativeValue::integer(0), std::nullopt};
        }
      if(up == "OPEN_TRADE" && args.empty()) {
        openTrade = true;
        return NativeCall{NativeValue::integer(0), std::nullopt};
        }
      if(up == "END_DIALOG" && args.empty()) {
        endDialog = true;
        return NativeCall{NativeValue::integer(0), std::nullopt};
        }
      error = "Unsupported StoryIR function " + std::string(name);
      return std::nullopt;
      }

    bool openTrade = false;
    bool endDialog = false;

  private:
    static constexpr storygraph::NativeInstance kNpcInst  = 1;
    static constexpr storygraph::NativeInstance kHeroInst = 2;

    std::string_view symbolById(int32_t id) const {
      if(id <= 0 || size_t(id) > symTable.size())
        return {};
      return symTable[size_t(id - 1)];
      }

    const ContentRegistry*                      reg = nullptr;
    ModStateStore*                              writableStore = nullptr;
    const ModStateStore&                        readStore;
    IWorldAdapter*                              world = nullptr;
    EntityId                                    player;
    EntityId                                    npc;
    std::string_view                            ownerMod;
    std::string_view                            npcSymbol;
    bool                                        effects = false;
    const RpgStoryRuntime::ChapterAdvanceHook*  onChapterAdvance = nullptr;
    const RpgStoryRuntime::TriggerFireHook*     onTriggerFire = nullptr;
    const RpgStoryRuntime::QuestChangedSink*    onQuestChanged = nullptr;
    const RpgStoryRuntime::XpAddedSink*         onXpAdded = nullptr;
    mutable std::vector<std::string>            symTable;
  };

storygraph::Program parseStoryIrProgram(std::string_view jsonText, bool isCondition) {
  storygraph::Program prog;
  if(jsonText.empty())
    return prog;
  rapidjson::Document doc;
  doc.Parse(jsonText.data(), jsonText.size());
  if(doc.HasParseError() || !doc.IsArray()) {
    prog.error = "malformed StoryIR JSON";
    return prog;
    }
  if(isCondition && !doc.Empty() && doc[0].IsString()) {
    std::string err;
    auto expr = storygraph::readExpr(doc, err);
    if(!expr) {
      prog.error = err;
      return prog;
      }
    prog.returns = true;
    storygraph::Step st;
    st.kind  = storygraph::Step::Return;
    st.value = std::move(expr);
    prog.steps.push_back(std::move(st));
    return prog;
    }
  return storygraph::readProgram(doc, isCondition);
  }

} // namespace

RpgStoryRuntime::TriggerDepthGuard::TriggerDepthGuard() noexcept {
  if(tlsTriggerDepth >= RpgStoryRuntime::MaxTriggerDepth) {
    overLimit = true;
    return;
    }
  ++tlsTriggerDepth;
  }

RpgStoryRuntime::TriggerDepthGuard::~TriggerDepthGuard() {
  if(!overLimit && tlsTriggerDepth > 0)
    --tlsTriggerDepth;
  }

uint32_t RpgStoryRuntime::activeTriggerDepth() noexcept {
  return tlsTriggerDepth;
  }

ModEvent RpgStoryRuntime::makeQuestChangedEvent(const QuestRuntimeState& quest,
                                                std::string_view newEntry,
                                                std::string_view eventName) {
  ModEvent ev;
  ev.name = std::string(eventName);
  ev.payload.emplace("quest_id",  quest.id);
  ev.payload.emplace("title",     quest.title);
  ev.payload.emplace("status",    std::string(questStatusName(quest.status)));
  ev.payload.emplace("section",   std::string(quest.section == QuestSection::Note ? "note" : "mission"));
  ev.payload.emplace("entry",     std::string(newEntry));
  ev.payload.emplace("owner_mod", quest.ownerMod);
  return ev;
  }

void RpgStoryRuntime::setRegistry(const ContentRegistry* reg) {
  registry = reg;
  rebuildStringIndex();
  }

void RpgStoryRuntime::syncQuest(const QuestRuntimeState& quest, std::string_view newEntry) {
  const std::string& title = quest.title.empty() ? quest.id : quest.title;
  if(title.empty())
    return;
  auto& q = log.add(title, toLogSection(quest.section));
  if(quest.status != QuestStatus::None)
    log.setStatus(title, toLogStatus(quest.status));
  if(!newEntry.empty()) {
    const bool alreadyPresent = std::find(q.entry.begin(), q.entry.end(), newEntry) != q.entry.end();
    if(!alreadyPresent)
      log.addEntry(title, newEntry);
    } else {
    for(const auto& e : quest.entries) {
      if(e.empty())
        continue;
      if(std::find(q.entry.begin(), q.entry.end(), e) == q.entry.end())
        log.addEntry(title, e);
      }
    }
  }

void RpgStoryRuntime::syncAllQuests(const ModStateStore& state) {
  log = QuestLog{};
  for(const auto& [id, q] : state.quests()) {
    (void)id;
    syncQuest(q);
    }
  }

int32_t RpgStoryRuntime::chapter(const ModStateStore& state) {
  if(auto v = state.get(StoryNamespace, ChapterKey)) {
    if(const auto* iv = std::get_if<int64_t>(&*v))
      return *iv >= 1 ? int32_t(*iv) : 1;
    if(const auto* dv = std::get_if<double>(&*v))
      return *dv >= 1.0 ? int32_t(*dv) : 1;
    }
  return 1;
  }

void RpgStoryRuntime::setChapter(ModStateStore& state, int32_t chapterNum) {
  const int32_t clamped = std::max<int32_t>(1, chapterNum);
  state.set(std::string(StoryNamespace), std::string(ChapterKey), ItemPropValue(int64_t(clamped)));
  }

int32_t RpgStoryRuntime::flag(const ModStateStore& state, std::string_view name) {
  if(name.empty())
    return 0;
  if(auto v = state.get(StoryNamespace, makeFlagKey(name))) {
    if(const auto* iv = std::get_if<int64_t>(&*v))
      return int32_t(*iv);
    if(const auto* bv = std::get_if<bool>(&*v))
      return *bv ? 1 : 0;
    if(const auto* dv = std::get_if<double>(&*v))
      return int32_t(*dv);
    }
  return 0;
  }

void RpgStoryRuntime::setFlag(ModStateStore& state, std::string_view name, int32_t value) {
  if(name.empty())
    return;
  state.set(std::string(StoryNamespace), makeFlagKey(name), ItemPropValue(int64_t(value)));
  }

int32_t RpgStoryRuntime::addFlag(ModStateStore& state, std::string_view name, int32_t delta) {
  if(name.empty())
    return 0;
  const int64_t next = int64_t(flag(state, name)) + int64_t(delta);
  const int32_t clamped = int32_t(std::clamp<int64_t>(next, INT32_MIN, INT32_MAX));
  setFlag(state, name, clamped);
  return clamped;
  }

bool RpgStoryRuntime::knowsDialog(const ModStateStore& state,
                                  std::string_view npcSymbol,
                                  std::string_view dialogId,
                                  std::string_view ownerMod) {
  if(dialogId.empty())
    return false;
  if(!npcSymbol.empty() && state.hasOnceKey(StoryNamespace, makeKnownKey(npcSymbol, dialogId)))
    return true;
  if(!ownerMod.empty() && state.hasOnceKey(ownerMod, "dialog:" + std::string(dialogId)))
    return true;
  return false;
  }

bool RpgStoryRuntime::knowsDialogAny(const ModStateStore& state,
                                     std::string_view dialogId,
                                     std::string_view ownerMod) {
  if(dialogId.empty())
    return false;
  if(state.hasOnceKey(StoryNamespace, makeKnownAnyKey(dialogId)))
    return true;
  if(!ownerMod.empty() && state.hasOnceKey(ownerMod, "dialog:" + std::string(dialogId)))
    return true;
  const auto ns = ContentRegistry::namespaceOf(dialogId);
  if(!ns.empty() && state.hasOnceKey(ns, "dialog:" + std::string(dialogId)))
    return true;
  return false;
  }

void RpgStoryRuntime::markDialogKnown(ModStateStore& state,
                                      std::string_view npcSymbol,
                                      std::string_view dialogId,
                                      std::string_view ownerMod) {
  if(dialogId.empty())
    return;
  const std::string ns(StoryNamespace);
  if(!npcSymbol.empty())
    state.markOnceKey(ns, makeKnownKey(npcSymbol, dialogId));
  state.markOnceKey(ns, makeKnownAnyKey(dialogId));
  if(!ownerMod.empty())
    state.markOnceKey(std::string(ownerMod), "dialog:" + std::string(dialogId));
  }

bool RpgStoryRuntime::hasTriggerFired(const ModStateStore& state, std::string_view triggerId) {
  if(triggerId.empty())
    return false;
  return state.hasOnceKey(StoryNamespace, makeTriggerOnceKey(triggerId));
  }

void RpgStoryRuntime::markTriggerFired(ModStateStore& state, std::string_view triggerId) {
  if(triggerId.empty())
    return;
  state.markOnceKey(std::string(StoryNamespace), makeTriggerOnceKey(triggerId));
  }

int32_t RpgStoryRuntime::currentChapter() const {
  return chapter(activeStore());
  }

int32_t RpgStoryRuntime::storyFlag(std::string_view name) const {
  return flag(activeStore(), name);
  }

void RpgStoryRuntime::setStoryFlag(std::string_view name, int32_t value) {
  setFlag(activeStore(), name, value);
  }

bool RpgStoryRuntime::knowsDialog(std::string_view npcSymbol, std::string_view dialogId) const {
  std::string_view owner;
  if(registry != nullptr) {
    if(const auto* d = registry->findDialog(dialogId))
      owner = d->ownerMod;
    }
  return knowsDialog(activeStore(), npcSymbol, dialogId, owner);
  }

void RpgStoryRuntime::markDialogKnown(std::string_view npcSymbol, std::string_view dialogId) {
  std::string_view owner;
  if(registry != nullptr) {
    if(const auto* d = registry->findDialog(dialogId))
      owner = d->ownerMod;
    }
  markDialogKnown(activeStore(), npcSymbol, dialogId, owner);
  }

bool RpgStoryRuntime::checkDeclarativePrerequisites(const DialogDef& dlg,
                                                    const ModStateStore& state,
                                                    std::string_view npcSymbol,
                                                    int32_t chapterOverride,
                                                    const StockDialogKnownFn& stockKnown) {
  if(!dlg.requiresQuest.empty() && state.questStatus(dlg.requiresQuest) != dlg.requiresQuestStatus)
    return false;
  const int32_t curChapter = (chapterOverride > 0) ? chapterOverride : chapter(state);
  if(dlg.requiresChapterMin > 0 && curChapter < dlg.requiresChapterMin)
    return false;
  if(dlg.requiresChapterMax > 0 && curChapter > dlg.requiresChapterMax)
    return false;
  for(const auto& f : dlg.requiresFlags) {
    if(flag(state, f) == 0)
      return false;
    }
  for(const auto& reqDlg : dlg.requiresKnownDialogs) {
    if(!knowsDialog(state, npcSymbol, reqDlg) &&
       !knowsDialogAny(state, reqDlg) &&
       !(stockKnown && stockKnown(reqDlg)))
      return false;
    }
  return true;
  }

bool RpgStoryRuntime::checkDialogConditions(const DialogDef& dlg,
                                            const ModStateStore& state,
                                            std::string_view npcSymbol,
                                            bool includeImportant,
                                            int32_t chapterOverride,
                                            const StockDialogKnownFn& stockKnown) {
  if(dlg.disabled)
    return false;
  if(dlg.important != includeImportant)
    return false;
  if(!dlg.permanent && knowsDialog(state, npcSymbol, dlg.id, dlg.ownerMod))
    return false;
  return checkDeclarativePrerequisites(dlg, state, npcSymbol, chapterOverride, stockKnown);
  }

std::vector<ModDialogChoice> RpgStoryRuntime::collectSubChoices(const DialogDef& dlg,
                                                                const ModStateStore& state,
                                                                IWorldAdapter* world,
                                                                EntityId player,
                                                                EntityId npc,
                                                                std::string_view npcSymbol) {
  std::vector<ModDialogChoice> out;
  out.reserve(dlg.choices.size());
  for(const auto& ch : dlg.choices) {
    bool ok = true;
    for(const auto& f : ch.requiresFlags) {
      if(flag(state, f) == 0) {
        ok = false;
        break;
        }
      }
    if(ok && !ch.conditionIrJson.empty())
      ok = evaluateConditionIr(ch.conditionIrJson, state, world, player, npc, npcSymbol);
    if(!ok)
      continue;
    ModDialogChoice mc;
    mc.dialogId = dlg.id;
    mc.choiceId = ch.id;
    mc.title    = ch.title;
    mc.nr       = ch.nr;
    for(const auto& a : ch.actions) {
      if(a.kind == "open_trade") {
        mc.isTrade = true;
        break;
        }
      }
    out.push_back(std::move(mc));
    }
  std::stable_sort(out.begin(), out.end(), [](const ModDialogChoice& a, const ModDialogChoice& b) {
    return a.nr < b.nr;
    });
  return out;
  }

bool RpgStoryRuntime::evaluateConditionIr(std::string_view conditionIrJson,
                                          const ModStateStore& state,
                                          IWorldAdapter* world,
                                          EntityId player,
                                          EntityId npc,
                                          std::string_view npcSymbol) {
  if(conditionIrJson.empty())
    return true;
  const auto prog = parseStoryIrProgram(conditionIrJson, true);
  if(!prog.error.empty() || prog.steps.empty())
    return false;
  ModStoryIrHost host(nullptr, nullptr, state, world, player, npc, {}, npcSymbol, false);
  storygraph::NativeInterpreter interp(host);
  const auto res = interp.run(prog);
  if(!res.ok)
    return false;
  return res.returned.type == storygraph::NativeValue::Int && res.returned.i != 0;
  }

StoryActionResult RpgStoryRuntime::executeStepsIr(std::string_view stepsIrJson,
                                                  const ContentRegistry* registry,
                                                  ModStateStore& state,
                                                  IWorldAdapter& world,
                                                  EntityId player,
                                                  EntityId npc,
                                                  std::string_view ownerMod,
                                                  const ChapterAdvanceHook& onChapterAdvance,
                                                  const TriggerFireHook& onTriggerFire,
                                                  const QuestChangedSink& onQuestChanged,
                                                  const XpAddedSink& onXpAdded) {
  StoryActionResult out;
  if(stepsIrJson.empty())
    return out;
  const auto prog = parseStoryIrProgram(stepsIrJson, false);
  if(!prog.error.empty() || prog.steps.empty())
    return out;
  ModStoryIrHost host(registry, &state, state, &world, player, npc, ownerMod, {}, true,
                      &onChapterAdvance, &onTriggerFire, &onQuestChanged, &onXpAdded);
  storygraph::NativeInterpreter interp(host);
  interp.ownLine = [&](const std::string&, const std::string& text) {
    return text;
    };
  (void)interp.run(prog);
  out.openTrade = host.openTrade;
  out.endDialog = host.endDialog;
  return out;
  }

std::pair<std::string_view, std::string_view> RpgStoryRuntime::splitDialogAndChoice(std::string_view externalTail) {
  const size_t hash = externalTail.find('#');
  if(hash == std::string_view::npos)
    return {externalTail, {}};
  return {externalTail.substr(0, hash), externalTail.substr(hash + 1)};
  }

StoryActionResult RpgStoryRuntime::executeActions(const std::vector<DialogActionDef>& actions,
                                                  const ContentRegistry* registry,
                                                  ModStateStore& state,
                                                  IWorldAdapter& world,
                                                  EntityId player,
                                                  EntityId npc,
                                                  std::string_view ownerMod,
                                                  const ChapterAdvanceHook& onChapterAdvance,
                                                  const TriggerFireHook& onTriggerFire,
                                                  const QuestChangedSink& onQuestChanged,
                                                  const XpAddedSink& onXpAdded) {
  StoryActionResult res;
  const uint64_t nowMs = world.gameTimeMs();

  for(const auto& a : actions) {
    if(a.kind == "quest_start") {
      if(a.target.empty())
        continue;
      std::string title = a.text;
      QuestSection sec = QuestSection::Mission;
      std::string initialEntry;
      if(registry != nullptr) {
        if(const auto* qd = registry->findQuest(a.target)) {
          if(title.empty())
            title = qd->title;
          sec = qd->section;
          initialEntry = qd->initialEntry;
          }
        }
      if(title.empty())
        title = a.target;
      auto& qs = state.startQuest(a.target, title, sec, std::string(ownerMod), nowMs);
      if(!initialEntry.empty())
        state.addQuestEntry(a.target, initialEntry, nowMs);
      world.syncQuest(qs, initialEntry);
      if(onQuestChanged)
        onQuestChanged(qs, initialEntry);
      }
    else if(a.kind == "quest_entry") {
      if(a.target.empty() || a.text.empty())
        continue;
      if(state.questState(a.target) == nullptr) {
        std::string title = a.target;
        QuestSection sec = QuestSection::Mission;
        if(registry != nullptr) {
          if(const auto* qd = registry->findQuest(a.target)) {
            title = qd->title;
            sec   = qd->section;
            }
          }
        state.startQuest(a.target, title, sec, std::string(ownerMod), nowMs);
        }
      if(state.addQuestEntry(a.target, a.text, nowMs)) {
        if(const auto* qs = state.questState(a.target)) {
          world.syncQuest(*qs, a.text);
          if(onQuestChanged)
            onQuestChanged(*qs, a.text);
          }
        }
      }
    else if(a.kind == "quest_status") {
      if(a.target.empty())
        continue;
      if(state.questState(a.target) == nullptr) {
        std::string title = a.target;
        QuestSection sec = QuestSection::Mission;
        if(registry != nullptr) {
          if(const auto* qd = registry->findQuest(a.target)) {
            title = qd->title;
            sec   = qd->section;
            }
          }
        state.startQuest(a.target, title, sec, std::string(ownerMod), nowMs);
        }
      if(state.setQuestStatus(a.target, a.status, nowMs)) {
        if(const auto* qs = state.questState(a.target)) {
          world.syncQuest(*qs, {});
          if(onQuestChanged)
            onQuestChanged(*qs, {});
          }
        }
      }
    else if(a.kind == "set_flag") {
      setFlag(state, a.target, a.intValue);
      }
    else if(a.kind == "add_flag") {
      addFlag(state, a.target, a.intValue);
      }
    else if(a.kind == "give_item") {
      if(!a.target.empty() && player.valid()) {
        const uint32_t cnt = uint32_t(std::max<int32_t>(1, a.intValue));
        world.giveItem(player, a.target, cnt, std::nullopt);
        }
      }
    else if(a.kind == "take_item") {
      if(!a.target.empty() && player.valid()) {
        const uint32_t cnt = uint32_t(std::max<int32_t>(1, a.intValue));
        world.consumeItem(player, a.target, cnt, std::nullopt, std::nullopt);
        }
      }
    else if(a.kind == "give_xp") {
      if(a.intValue > 0 && player.valid() && world.addXp(player, a.intValue)) {
        if(onXpAdded)
          onXpAdded(player, a.intValue);
        }
      }
    else if(a.kind == "set_chapter") {
      if(a.intValue >= 1) {
        if(onChapterAdvance)
          onChapterAdvance(a.intValue);
        else
          setChapter(state, a.intValue);
        }
      }
    else if(a.kind == "trigger") {
      if(!a.target.empty() && onTriggerFire)
        onTriggerFire(a.target);
      }
    else if(a.kind == "set_routine") {
      const EntityId who = npc.valid() ? npc : player;
      if(!a.target.empty() && who.valid())
        world.setRoutine(who, a.target);
      }
    else if(a.kind == "open_trade") {
      res.openTrade = true;
      }
    else if(a.kind == "end_dialog") {
      res.endDialog = true;
      }
    else if(a.kind == "emit_fact") {
      if(!a.target.empty()) {
        ModFact fact;
        fact.factId     = a.target;
        fact.text       = a.text;
        fact.mod        = std::string(ownerMod);
        fact.scope      = "global";
        fact.gameTimeMs = nowMs;
        state.recordFact(fact);
        world.notifyModFact(fact);
        }
      }
    }
  return res;
  }

bool RpgStoryRuntime::advanceChapterInStore(const ContentRegistry* registry,
                                            ModStateStore& store,
                                            int32_t newChapter,
                                            int32_t heroGuild,
                                            IWorldAdapter& world,
                                            const ChapterBannerSink& bannerSink,
                                            const QuestChangedSink& onQuestChanged,
                                            const ChapterEnterGuard& beforeEnter,
                                            const std::function<void(const QuestRuntimeState&)>& localQuestSync) {
  if(newChapter < 1)
    return false;
  const ChapterDef* chDef = registry ? registry->findChapterByNumber(newChapter) : nullptr;
  if(beforeEnter && !beforeEnter(newChapter, heroGuild, chDef))
    return false;

  setChapter(store, newChapter);

  const uint64_t nowMs = world.gameTimeMs();

  auto closeQuestIfRunning = [&](std::string_view questId, QuestStatus closeStatus) {
    const auto* existing = store.questState(questId);
    if(existing == nullptr || existing->status != QuestStatus::Running)
      return;
    const QuestStatus st = (closeStatus == QuestStatus::None) ? QuestStatus::Obsolete : closeStatus;
    if(store.setQuestStatus(questId, st, nowMs)) {
      if(const auto* updated = store.questState(questId)) {
        if(localQuestSync)
          localQuestSync(*updated);
        world.syncQuest(*updated, {});
        if(onQuestChanged)
          onQuestChanged(*updated, {});
        }
      }
    };

  if(chDef != nullptr) {
    for(const auto& qid : chDef->closeQuests)
      closeQuestIfRunning(qid, QuestStatus::Obsolete);
    }

  if(registry != nullptr) {
    for(const auto& [qid, qd] : registry->quests()) {
      if(qd.disabled || qd.closeOnChapter <= 0 || newChapter < qd.closeOnChapter)
        continue;
      const bool excluded = std::find(qd.closeExcludeGuilds.begin(),
                                      qd.closeExcludeGuilds.end(),
                                      heroGuild) != qd.closeExcludeGuilds.end();
      if(excluded)
        continue;
      closeQuestIfRunning(qid, qd.closeStatus);
      }
    }

  if(bannerSink) {
    ChapterBanner banner;
    banner.chapter = newChapter;
    if(chDef != nullptr) {
      banner.title      = chDef->title;
      banner.subtitle   = chDef->subtitle;
      banner.image      = chDef->image;
      banner.sound      = chDef->sound;
      banner.durationMs = chDef->durationMs;
      } else {
      banner.title = "Chapter " + std::to_string(newChapter);
      }
    bannerSink(banner);
    }
  return true;
  }

bool RpgStoryRuntime::advanceChapter(int32_t newChapter,
                                     int32_t heroGuild,
                                     IWorldAdapter& world,
                                     const ChapterBannerSink& bannerSink,
                                     const QuestChangedSink& onQuestChanged,
                                     const ChapterEnterGuard& beforeEnter) {
  return advanceChapterInStore(
    registry, activeStore(), newChapter, heroGuild, world, bannerSink, onQuestChanged, beforeEnter,
    [this](const QuestRuntimeState& q) { syncQuest(q); });
  }

bool RpgStoryRuntime::fireWorldTrigger(std::string_view fnName,
                                       std::string_view currentWorld,
                                       IWorldAdapter& world,
                                       int32_t heroGuild,
                                       const ChapterBannerSink& bannerSink,
                                       const QuestChangedSink& onQuestChanged,
                                       uint32_t depth,
                                       const ChapterEnterGuard& beforeEnter,
                                       const TriggerFireHook& nestedTriggerDispatch,
                                       const XpAddedSink& onXpAdded,
                                       const TriggerEnterGuard& beforeTrigger,
                                       const ChapterAdvanceHook& onChapterAdvance) {
  if(registry == nullptr || fnName.empty() || depth >= MaxTriggerDepth)
    return false;
  std::optional<TriggerDepthGuard> localGuard;
  if(tlsTriggerDepth == 0) {
    localGuard.emplace();
    if(localGuard->exceeded())
      return false;
    }
  const uint32_t effectiveDepth = std::max(depth + 1u, tlsTriggerDepth);

  std::vector<const TriggerDef*> matches = registry->resolveTriggers(fnName);
  if(matches.empty())
    return false;

  auto& store = activeStore();
  const std::string curWorldUpper = toUpperAscii(currentWorld);
  const int32_t curChapter = world.currentChapter().value_or(chapter(store));
  const EntityId hero = world.heroId();
  bool firedAny = false;

  for(const auto* trig : matches) {
    if(trig == nullptr || trig->disabled)
      continue;
    if(!trig->world.empty() && !curWorldUpper.empty() && toUpperAscii(trig->world) != curWorldUpper)
      continue;
    if(trig->once && hasTriggerFired(store, trig->id))
      continue;
    if(trig->requiresChapterMin > 0 && curChapter < trig->requiresChapterMin)
      continue;
    bool flagsOk = true;
    for(const auto& f : trig->requiresFlags) {
      if(flag(store, f) == 0) {
        flagsOk = false;
        break;
        }
      }
    if(!flagsOk)
      continue;
    if(!trig->conditionIrJson.empty() && !evaluateConditionIr(trig->conditionIrJson, store, &world, hero, EntityId{}))
      continue;
    if(beforeTrigger && !beforeTrigger(*trig))
      continue;

    if(trig->once)
      markTriggerFired(store, trig->id);
    firedAny = true;

    auto onChAdv = [&](int32_t nextCh) {
      if(onChapterAdvance)
        onChapterAdvance(nextCh);
      else
        advanceChapter(nextCh, heroGuild, world, bannerSink, onQuestChanged, beforeEnter);
      };
    auto onTrigFire = [&](std::string_view nestedFn) {
      if(nestedTriggerDispatch) {
        nestedTriggerDispatch(nestedFn);
        } else if(!world.fireTrigger(nestedFn)) {
        fireWorldTrigger(nestedFn, currentWorld, world, heroGuild, bannerSink, onQuestChanged,
                         effectiveDepth, beforeEnter, nestedTriggerDispatch, onXpAdded, beforeTrigger, onChapterAdvance);
        }
      };

    if(!trig->prependStepsIrJson.empty()) {
      executeStepsIr(trig->prependStepsIrJson, registry, store, world, hero, EntityId{}, trig->ownerMod,
                     onChAdv, onTrigFire, onQuestChanged, onXpAdded);
      }
    if(!trig->stepsIrJson.empty()) {
      executeStepsIr(trig->stepsIrJson, registry, store, world, hero, EntityId{}, trig->ownerMod,
                     onChAdv, onTrigFire, onQuestChanged, onXpAdded);
      } else if(!trig->actions.empty()) {
      executeActions(
        trig->actions, registry, store, world, hero, EntityId{}, trig->ownerMod,
        onChAdv, onTrigFire, onQuestChanged, onXpAdded);
      }
    if(!trig->appendStepsIrJson.empty()) {
      executeStepsIr(trig->appendStepsIrJson, registry, store, world, hero, EntityId{}, trig->ownerMod,
                     onChAdv, onTrigFire, onQuestChanged, onXpAdded);
      }
    }
  return firedAny;
  }

void RpgStoryRuntime::rebuildStringIndex() {
  stringByLowerKey.clear();
  svmByVoiceKey.clear();
  if(registry == nullptr)
    return;

  // Insert base_gothic entries first so addon/game mods can shadow short keys cleanly.
  auto indexOne = [&](const StringEntryDef& s, bool overwriteShort) {
    if(s.disabled)
      return;
    const std::string_view text = pickBestLocalizedText(s.text);
    if(text.empty())
      return;
    const std::string idLow = toLowerAscii(s.id);
    stringByLowerKey[idLow] = std::string(text);

    const auto colon = s.id.find(':');
    const std::string local = toLowerAscii(colon != std::string::npos ? std::string_view(s.id).substr(colon + 1)
                                                                    : std::string_view(s.id));
    if(!local.empty() && (overwriteShort || !stringByLowerKey.contains(local)))
      stringByLowerKey[local] = std::string(text);

    if(!s.audio.empty()) {
      const std::string audioLow = toLowerAscii(s.audio);
      if(overwriteShort || !stringByLowerKey.contains(audioLow))
        stringByLowerKey[audioLow] = std::string(text);
      const std::string stemLow = stripAudioExtLower(s.audio);
      if(!stemLow.empty() && (overwriteShort || !stringByLowerKey.contains(stemLow)))
        stringByLowerKey[stemLow] = std::string(text);
      }

    if(s.category == "svm" && s.voice >= 0) {
      // Expected canonical local forms: "svm.<voice>.<member>" or "<member>"
      std::string member = local;
      const std::string prefix = "svm." + std::to_string(s.voice) + ".";
      if(member.starts_with(prefix))
        member = member.substr(prefix.size());
      else if(const size_t dot = member.rfind('.'); dot != std::string::npos)
        member = member.substr(dot + 1);
      if(!member.empty()) {
        const std::string key = std::to_string(s.voice) + ":" + member;
        if(overwriteShort || !svmByVoiceKey.contains(key))
          svmByVoiceKey[key] = std::string(text);
        }
      }
    };

  for(const auto& [id, s] : registry->strings()) {
    (void)id;
    if(s.ownerMod == "base_gothic")
      indexOne(s, false);
    }
  for(const auto& [id, s] : registry->strings()) {
    (void)id;
    if(s.ownerMod != "base_gothic")
      indexOne(s, true);
    }
  }

std::string_view RpgStoryRuntime::resolveString(std::string_view id) const {
  if(id.empty())
    return {};
  const std::string low = toLowerAscii(id);
  if(auto it = stringByLowerKey.find(low); it != stringByLowerKey.end())
    return it->second;
  const std::string stem = stripAudioExtLower(id);
  if(stem != low) {
    if(auto it = stringByLowerKey.find(stem); it != stringByLowerKey.end())
      return it->second;
    }
  return {};
  }

std::string_view RpgStoryRuntime::resolveSvm(std::string_view id, int voice) const {
  if(id.empty() || voice < 0)
    return {};
  std::string_view raw = id;
  if(!raw.empty() && raw.front() == '$')
    raw.remove_prefix(1);
  if(raw.empty())
    return {};
  std::string member = toLowerAscii(raw);
  if(member.starts_with("svm_")) {
    // Strip "svm_<num>_" if a full symbol was passed.
    const size_t second = member.find('_', 4);
    if(second != std::string::npos)
      member = member.substr(second + 1);
    }
  const std::string key = std::to_string(voice) + ":" + member;
  if(auto it = svmByVoiceKey.find(key); it != svmByVoiceKey.end())
    return it->second;
  return resolveString(raw);
  }

} // namespace modkit
