#include "rpg_story.h"

#include "utils/ascii.h"

#include <algorithm>
#include <tuple>

namespace modkit {
namespace {

thread_local uint32_t tlsTriggerDepth = 0;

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
  return "known:" + upperAscii(npcSymbol) + ":" + std::string(dialogId);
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
  std::string out = lowerAscii(s);
  if(out.ends_with(".wav") || out.ends_with(".ogg"))
    out.resize(out.size() - 4);
  return out;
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
                                                                const ModStateStore& state) {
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
                                       const TriggerEnterGuard& beforeTrigger) {
  if(registry == nullptr || fnName.empty() || depth >= MaxTriggerDepth)
    return false;
  std::optional<TriggerDepthGuard> localGuard;
  if(tlsTriggerDepth == 0) {
    localGuard.emplace();
    if(localGuard->exceeded())
      return false;
    }
  const uint32_t effectiveDepth = std::max(depth + 1u, tlsTriggerDepth);

  std::vector<const TriggerDef*> matches = registry->triggersForFunction(fnName);
  if(matches.empty()) {
    if(const auto* byId = registry->findTrigger(fnName))
      matches.push_back(byId);
    }
  if(matches.empty())
    return false;

  auto& store = activeStore();
  const std::string curWorldUpper = upperAscii(currentWorld);
  const int32_t curChapter = world.currentChapter().value_or(chapter(store));
  const EntityId hero = world.heroId();
  bool firedAny = false;

  for(const auto* trig : matches) {
    if(trig == nullptr || trig->disabled)
      continue;
    if(!trig->world.empty() && !curWorldUpper.empty() && upperAscii(trig->world) != curWorldUpper)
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
    if(beforeTrigger && !beforeTrigger(*trig))
      continue;

    if(trig->once)
      markTriggerFired(store, trig->id);
    firedAny = true;

    if(!trig->actions.empty()) {
      executeActions(
        trig->actions, registry, store, world, hero, EntityId{}, trig->ownerMod,
        [&](int32_t nextCh) {
          advanceChapter(nextCh, heroGuild, world, bannerSink, onQuestChanged, beforeEnter);
          },
        [&](std::string_view nestedFn) {
          if(nestedTriggerDispatch) {
            nestedTriggerDispatch(nestedFn);
            } else if(!world.fireTrigger(nestedFn)) {
            fireWorldTrigger(nestedFn, currentWorld, world, heroGuild, bannerSink, onQuestChanged,
                             effectiveDepth, beforeEnter, nestedTriggerDispatch, onXpAdded, beforeTrigger);
            }
          },
        onQuestChanged, onXpAdded);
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
    const std::string idLow = lowerAscii(s.id);
    stringByLowerKey[idLow] = std::string(text);

    const auto colon = s.id.find(':');
    const std::string local = lowerAscii(colon != std::string::npos ? std::string_view(s.id).substr(colon + 1)
                                                                    : std::string_view(s.id));
    if(!local.empty() && (overwriteShort || !stringByLowerKey.contains(local)))
      stringByLowerKey[local] = std::string(text);

    if(!s.audio.empty()) {
      const std::string audioLow = lowerAscii(s.audio);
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
  const std::string low = lowerAscii(id);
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
  std::string member = lowerAscii(raw);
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
