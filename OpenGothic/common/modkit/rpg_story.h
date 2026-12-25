#pragma once

#include "contentregistry.h"
#include "game/questlog.h"
#include "game/scripttypes.h"
#include "modnarrative.h"
#include "modstate.h"
#include "modtransaction.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace modkit {

struct ChapterBanner final {
  int32_t     chapter    = 1;
  std::string title;
  std::string subtitle;
  std::string image;
  std::string sound;
  int32_t     durationMs = 6000;
  };

struct StoryActionResult final {
  bool                  openTrade = false;
  bool                  endDialog = false;
  std::vector<ModEvent> emittedEvents;
  };

// Pure RPG-layer declarative story, quest, dialog, chapter, and world-trigger runtime.
// Zero dependency on Daedalus, GameScript, or OPENGOTHIC_BASE.
// Persistent story state lives in ModStateStore (`mods/state/__story.json`, `mods/once.json`, `mods/quests.json`).
class RpgStoryRuntime final {
  public:
    static constexpr std::string_view StoryNamespace   = "__story";
    static constexpr std::string_view ChapterKey       = "chapter";
    static constexpr std::string_view FlagPrefix       = "flag:";
    static constexpr uint32_t         MaxTriggerDepth  = 8u;

    using ChapterBannerSink  = std::function<void(const ChapterBanner&)>;
    using ChapterEnterGuard  = std::function<bool(int32_t, int32_t, const ChapterDef*)>;
    using QuestChangedSink   = std::function<void(const QuestRuntimeState&, std::string_view)>;
    using ChapterAdvanceHook = std::function<void(int32_t)>;
    using TriggerFireHook    = std::function<void(std::string_view)>;
    using StockDialogKnownFn = std::function<bool(std::string_view)>;
    using XpAddedSink        = std::function<void(EntityId, int32_t)>;
    using TriggerEnterGuard  = std::function<bool(const TriggerDef&)>;

    class TriggerDepthGuard final {
      public:
        TriggerDepthGuard() noexcept;
        ~TriggerDepthGuard();
        TriggerDepthGuard(const TriggerDepthGuard&) = delete;
        TriggerDepthGuard& operator=(const TriggerDepthGuard&) = delete;
        bool exceeded() const noexcept { return overLimit; }
      private:
        bool overLimit = false;
      };
    static uint32_t activeTriggerDepth() noexcept;

    static ModEvent makeQuestChangedEvent(const QuestRuntimeState& quest,
                                          std::string_view newEntry = {},
                                          std::string_view eventName = "quest.changed");

    void setRegistry(const ContentRegistry* reg);
    void setStateStore(ModStateStore* store) noexcept { stateStore = store; }

    // QuestLog owned for standalone games (and synced with ModStateStore::quests()).
    const QuestLog& questLog() const noexcept { return log; }
    QuestLog&       questLog() noexcept       { return log; }
    void            syncQuest(const QuestRuntimeState& quest, std::string_view newEntry = {});
    void            syncAllQuests(const ModStateStore& state);
    void            clearQuests() { log = QuestLog{}; }

    // Static helpers operating directly on any ModStateStore.
    static int32_t chapter(const ModStateStore& state);
    static void    setChapter(ModStateStore& state, int32_t chapterNum);
    static int32_t flag(const ModStateStore& state, std::string_view name);
    static void    setFlag(ModStateStore& state, std::string_view name, int32_t value);
    static int32_t addFlag(ModStateStore& state, std::string_view name, int32_t delta);
    static bool    knowsDialog(const ModStateStore& state,
                               std::string_view npcSymbol,
                               std::string_view dialogId,
                               std::string_view ownerMod = {});
    static bool    knowsDialogAny(const ModStateStore& state,
                                  std::string_view dialogId,
                                  std::string_view ownerMod = {});
    static void    markDialogKnown(ModStateStore& state,
                                   std::string_view npcSymbol,
                                   std::string_view dialogId,
                                   std::string_view ownerMod = {});
    static bool    hasTriggerFired(const ModStateStore& state, std::string_view triggerId);
    static void    markTriggerFired(ModStateStore& state, std::string_view triggerId);

    // Instance accessors (use attached ModStateStore when set, else fallback in-memory store).
    int32_t currentChapter() const;
    int32_t storyFlag(std::string_view name) const;
    void    setStoryFlag(std::string_view name, int32_t value);
    bool    knowsDialog(std::string_view npcSymbol, std::string_view dialogId) const;
    void    markDialogKnown(std::string_view npcSymbol, std::string_view dialogId);

    // Declarative dialog conditions, sub-choices, and action execution.
    static bool checkDeclarativePrerequisites(const DialogDef& dlg,
                                              const ModStateStore& state,
                                              std::string_view npcSymbol,
                                              int32_t chapterOverride = 0,
                                              const StockDialogKnownFn& stockKnown = {});
    static bool checkDialogConditions(const DialogDef& dlg,
                                      const ModStateStore& state,
                                      std::string_view npcSymbol,
                                      bool includeImportant,
                                      int32_t chapterOverride = 0,
                                      const StockDialogKnownFn& stockKnown = {});
    static std::vector<ModDialogChoice> collectSubChoices(const DialogDef& dlg,
                                                          const ModStateStore& state,
                                                          IWorldAdapter* world = nullptr,
                                                          EntityId player = {},
                                                          EntityId npc = {},
                                                          std::string_view npcSymbol = {});
    static std::pair<std::string_view, std::string_view> splitDialogAndChoice(std::string_view externalTail);

    // Unified StoryIR condition and step execution over ModStateStore + IWorldAdapter
    // (works identically for standalone games, mods, and base_gothic without Daedalus or story-programs.json).
    static bool evaluateConditionIr(std::string_view conditionIrJson,
                                    const ModStateStore& state,
                                    IWorldAdapter* world = nullptr,
                                    EntityId player = {},
                                    EntityId npc = {},
                                    std::string_view npcSymbol = {});

    static StoryActionResult executeStepsIr(std::string_view stepsIrJson,
                                            const ContentRegistry* registry,
                                            ModStateStore& state,
                                            IWorldAdapter& world,
                                            EntityId player,
                                            EntityId npc,
                                            std::string_view ownerMod,
                                            const ChapterAdvanceHook& onChapterAdvance = {},
                                            const TriggerFireHook& onTriggerFire = {},
                                            const QuestChangedSink& onQuestChanged = {},
                                            const XpAddedSink& onXpAdded = {});

    static StoryActionResult executeActions(const std::vector<DialogActionDef>& actions,
                                            const ContentRegistry* registry,
                                            ModStateStore& state,
                                            IWorldAdapter& world,
                                            EntityId player,
                                            EntityId npc,
                                            std::string_view ownerMod,
                                            const ChapterAdvanceHook& onChapterAdvance = {},
                                            const TriggerFireHook& onTriggerFire = {},
                                            const QuestChangedSink& onQuestChanged = {},
                                            const XpAddedSink& onXpAdded = {});

    static bool advanceChapterInStore(const ContentRegistry* registry,
                                      ModStateStore& state,
                                      int32_t newChapter,
                                      int32_t heroGuild,
                                      IWorldAdapter& world,
                                      const ChapterBannerSink& bannerSink = {},
                                      const QuestChangedSink& onQuestChanged = {},
                                      const ChapterEnterGuard& beforeEnter = {},
                                      const std::function<void(const QuestRuntimeState&)>& localQuestSync = {});

    bool advanceChapter(int32_t newChapter,
                        int32_t heroGuild,
                        IWorldAdapter& world,
                        const ChapterBannerSink& bannerSink = {},
                        const QuestChangedSink& onQuestChanged = {},
                        const ChapterEnterGuard& beforeEnter = {});

    bool fireWorldTrigger(std::string_view fnName,
                          std::string_view currentWorld,
                          IWorldAdapter& world,
                          int32_t heroGuild = 0,
                          const ChapterBannerSink& bannerSink = {},
                          const QuestChangedSink& onQuestChanged = {},
                          uint32_t depth = 0,
                          const ChapterEnterGuard& beforeEnter = {},
                          const TriggerFireHook& nestedTriggerDispatch = {},
                          const XpAddedSink& onXpAdded = {},
                          const TriggerEnterGuard& beforeTrigger = {},
                          const ChapterAdvanceHook& onChapterAdvance = {});

    // Localized string & SVM/OU lookups backed by ContentRegistry::strings().
    std::string_view resolveString(std::string_view id) const;
    std::string_view resolveSvm(std::string_view id, int voice) const;

  private:
    ModStateStore&       activeStore() noexcept { return stateStore ? *stateStore : fallbackState; }
    const ModStateStore& activeStore() const noexcept { return stateStore ? *stateStore : fallbackState; }
    void                 rebuildStringIndex();

    const ContentRegistry*                       registry   = nullptr;
    ModStateStore*                               stateStore = nullptr;
    ModStateStore                                fallbackState;
    QuestLog                                     log;
    std::unordered_map<std::string, std::string> stringByLowerKey;
    std::unordered_map<std::string, std::string> svmByVoiceKey;
  };

} // namespace modkit
