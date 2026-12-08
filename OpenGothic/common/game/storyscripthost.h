#pragma once

#include "game/questlog.h"
#include "game/scripttypes.h"
#include "storygraph/nativeexec.h"
#include "storygraph/program.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

class Npc;
struct ItemRecord;
struct NpcRecord;

namespace storygraph {
using StoryArgument = std::variant<int32_t, float, std::string, Npc*>;
}

struct DirectorNpcLook final {
  std::string head;
  int32_t     gender = 0, face = 0, skin = 0, armor = -1;
  };

enum class DirectorSymbolKind : uint8_t {
  Int = 0,
  Npc = 1,
  };

struct DirectorSymbolInfo final {
  DirectorSymbolKind kind  = DirectorSymbolKind::Int;
  uint32_t           index = 0;
  };

// Pure RPG-layer contract for the story/script host (implemented by GameScript in the `gothic` layer).
// Consumed by `ai_bridge/` and `StoryRuntime`/`DialogGraph`/`StoryEffect` without touching Daedalus or GameScript.
class IStoryScriptHost {
  public:
    using SymbolKind         = ::StorySymbolKind;
    using DirectorNpcLook    = ::DirectorNpcLook;
    using DirectorSymbolKind = ::DirectorSymbolKind;
    using DirectorSymbolInfo = ::DirectorSymbolInfo;

    virtual ~IStoryScriptHost() = default;

    static constexpr std::string_view ownSymbolsPrefix() noexcept { return DirectorSymbolPrefix; }
    static bool isOwnDialogSymbol(std::string_view name) noexcept {
      return name.starts_with(DirectorSymbolPrefix);
      }

    // Symbols, items, NPCs, routines, constants.
    virtual std::string_view              storyNpcName(uint32_t id) = 0;
    virtual std::optional<uint32_t>       storyNpcId(std::string_view name) = 0;
    virtual std::string_view              storyItemName(uint32_t id) = 0;
    virtual std::string_view              storySymbolName(uint32_t id) = 0;
    virtual std::optional<int32_t>        storySymbolIndex(std::string_view name) = 0;
    virtual std::optional<SymbolKind>     storySymbolKind(std::string_view name) = 0;
    virtual std::optional<uint32_t>       storyScriptFunctionId(std::string_view name) = 0;
    virtual std::string_view              storyProgramName(uint32_t id) = 0;
    virtual std::optional<uint32_t>       findItemInstance(std::string_view name) const = 0;
    virtual std::optional<std::string>    itemNameForQuery(size_t instance) = 0;
    virtual std::optional<int32_t>        itemValueForQuery(size_t instance) const = 0;
    virtual std::shared_ptr<ItemRecord>   createItemForQuery(size_t instance) = 0;
    virtual std::optional<int32_t>        intConstant(std::string_view name) const = 0;
    virtual std::optional<int32_t>        globalIntSymbol(std::string_view name) const = 0;
    virtual bool                          setGlobalIntSymbol(std::string_view name, int32_t value) = 0;
    virtual std::string_view              stringSymbol(std::string_view name, std::string_view fallback) const = 0;
    virtual bool                          storySlotWritable(std::string_view name) = 0;
    virtual std::string                   addStoryVariable(std::string_view name, int32_t first) = 0;
    virtual Npc*                          directorNpc(std::string_view name) = 0;
    virtual std::optional<uint32_t>       addDirectorNpcSymbol(std::string_view name, std::string_view like, std::string& why) = 0;
    virtual bool                          hasDirectorNpcVisual() const = 0;
    virtual void                          setupDirectorNpcEquipment(Npc& npc, const DirectorNpcLook* look,
                                                                      std::span<const std::pair<uint32_t,int32_t>> items) = 0;
    virtual std::vector<std::string_view> storyRoutineVariants(int32_t npcId) const = 0;
    virtual std::vector<std::string_view> eventActivityNames() { return {}; }
    virtual bool                          exchangeNpcRoutine(Npc& npc, std::string_view name) = 0;
    virtual bool                          isPartyMember(const Npc& npc) = 0;
    virtual void                          setPartyMember(Npc& npc, bool active) = 0;
    virtual std::optional<bool>           queryNpcKnowsInfo(const Npc& npc, std::string_view name) = 0;
    virtual bool                          markNpcInfoKnown(const Npc& npc, std::string_view name) = 0;
    virtual void                          endDirectorDialog(Npc& npc) = 0;
    virtual void                          skipImportantInfos(Npc& npc, Npc& pl) = 0;
    virtual std::string_view              originalMessageName(std::string_view id) const = 0;
    virtual bool                          hasPatchedOutputUnit(std::string_view key) const = 0;
    virtual bool                          usesVerifiedNpcProgram() const = 0;
    virtual std::string_view              stockGameSha256() const = 0;

    // Director symbols (OwnSymbols abstraction).
    virtual std::optional<DirectorSymbolInfo> findDirectorSymbol(std::string_view name) const = 0;
    virtual std::optional<int32_t>            directorIntValue(std::string_view name) const = 0;
    virtual bool                              setDirectorIntValue(std::string_view name, int32_t value) = 0;

    // StoryGraph execution, dialogs, and quest log.
    virtual std::optional<storygraph::NativeFunction>      storyFunction(std::string_view name) = 0;
    virtual std::unique_ptr<storygraph::NativeExecutionHost> makeStoryHost(Npc* self, Npc* other, bool effects = false) = 0;
    virtual std::string checkStoryProgram(const storygraph::Program& program, size_t arguments = 0,
                                          bool choices = false, bool effects = true) = 0;
    virtual storygraph::NativeInterpreter::Result runStoryProgram(
      const storygraph::Program& program, Npc* self, Npc* other, bool effects = true,
      std::function<std::string(const std::string&, const std::string&)> ownLine = {},
      std::function<bool(const storygraph::Step&)> choices = {},
      const std::vector<storygraph::NativeValue>& args = {}) = 0;
    virtual storygraph::NativeInterpreter::Result callStoryFunction(
      std::string_view name, Npc* self, Npc* other,
      const std::vector<storygraph::StoryArgument>& args = {}) = 0;
    virtual const storygraph::Program*      preparedStockProgram(uint32_t id) = 0;
    virtual bool                            invokeStockProgram(uint32_t id, int32_t& result, bool* failed = nullptr) = 0;
    virtual std::pair<Npc*, Npc*>           storyActors() = 0;
    virtual std::string_view                storyDialogName(uint32_t info) const = 0;
    virtual std::optional<uint32_t>         storyDialogFunction(std::string_view name, bool condition = false) const = 0;
    virtual bool                            doesNpcKnowInfo(const NpcRecord& npc, size_t infoInstance) const = 0;
    virtual const QuestLog&                 questLog() const = 0;
    virtual std::vector<::DlgChoice>        updateDialog(const ::DlgChoice& dlg, Npc& player, Npc& npc) = 0;
    virtual void                            execDialog(const ::DlgChoice& dlg, Npc& player, Npc& npc) = 0;
  };
