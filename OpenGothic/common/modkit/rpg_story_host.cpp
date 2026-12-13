#include "modgamerules.h"

#include "game/storyscripthost.h"
#include "utils/ascii.h"
#include "world/objects/npc.h"

#include <algorithm>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace modkit {
namespace {

std::string upperAscii(std::string_view s) {
  std::string out(s);
  for(char& c : out)
    c = GothicText::asciiUpper(c);
  return out;
  }

// Lightweight RPG-layer IStoryScriptHost adapter for standalone ModGameRules sessions.
// Allows ai_bridge / StoryRuntime / Director queries and narrative state access without GameScript or Daedalus.
class StandaloneStoryHost final : public IStoryScriptHost {
  public:
    explicit StandaloneStoryHost(ModGameRules& r) : rules(r) {}

    std::string_view storyNpcName(uint32_t id) override {
      if(const auto* reg = rules.contentRegistry()) {
        if(const auto* def = reg->findNpcByRuntimeId(id))
          return def->aiPersona.empty() ? std::string_view(def->id) : std::string_view(def->aiPersona);
        }
      return rules.symbolName(id);
      }

    std::optional<uint32_t> storyNpcId(std::string_view name) override {
      if(const size_t idx = rules.findSymbolIndex(name); idx != size_t(-1) && rules.isNpcInstance(idx))
        return uint32_t(idx);
      if(const auto* reg = rules.contentRegistry()) {
        const std::string want = upperAscii(name);
        for(const auto& [cid, def] : reg->npcs()) {
          (void)cid;
          if(def.disabled)
            continue;
          if((!def.aiPersona.empty() && upperAscii(def.aiPersona) == want) || upperAscii(def.id) == want)
            return def.runtimeId;
          }
        for(const auto& [cid, def] : reg->npcs()) {
          (void)cid;
          if(def.disabled)
            continue;
          const size_t colon = def.id.find(':');
          if(colon != std::string::npos && upperAscii(std::string_view(def.id).substr(colon + 1)) == want)
            return def.runtimeId;
          }
        }
      return std::nullopt;
      }

    std::string_view storyItemName(uint32_t id) override {
      return rules.symbolName(id);
      }

    std::string_view storySymbolName(uint32_t id) override {
      return rules.symbolName(id);
      }

    std::optional<int32_t> storySymbolIndex(std::string_view name) override {
      const size_t idx = rules.findSymbolIndex(name);
      if(idx == size_t(-1))
        return std::nullopt;
      return int32_t(idx);
      }

    std::optional<SymbolKind> storySymbolKind(std::string_view name) override {
      const size_t idx = rules.findSymbolIndex(name);
      if(idx == size_t(-1))
        return std::nullopt;
      if(rules.isNpcInstance(idx))
        return SymbolKind::Npc;
      if(findItemInstance(name).has_value())
        return SymbolKind::Item;
      return SymbolKind::Other;
      }

    std::optional<uint32_t> storyScriptFunctionId(std::string_view name) override {
      const ScriptFn fn = rules.findFunction(name);
      if(!fn.isValid())
        return std::nullopt;
      return uint32_t(fn.ptr);
      }

    std::string_view storyProgramName(uint32_t id) override {
      return rules.symbolName(id);
      }

    std::optional<uint32_t> findItemInstance(std::string_view name) const override {
      const auto* reg = rules.contentRegistry();
      if(reg == nullptr)
        return std::nullopt;
      if(const auto* it = reg->findItem(name))
        return it->runtimeId;
      for(const auto& [cid, arch] : reg->items()) {
        (void)cid;
        const auto colon = arch.id.find(':');
        const std::string_view local = colon != std::string::npos ? std::string_view(arch.id).substr(colon + 1)
                                                                  : std::string_view(arch.id);
        if(upperAscii(local) == upperAscii(name))
          return arch.runtimeId;
        }
      return std::nullopt;
      }

    std::optional<std::string> itemNameForQuery(size_t instance) override {
      const auto* reg = rules.contentRegistry();
      if(reg == nullptr)
        return std::nullopt;
      if(const auto* it = reg->findItemByRuntimeId(uint32_t(instance)))
        return it->record.name;
      return std::nullopt;
      }

    std::optional<int32_t> itemValueForQuery(size_t instance) const override {
      const auto* reg = rules.contentRegistry();
      if(reg == nullptr)
        return std::nullopt;
      if(const auto* it = reg->findItemByRuntimeId(uint32_t(instance)))
        return it->record.value;
      return std::nullopt;
      }

    std::shared_ptr<ItemRecord> createItemForQuery(size_t instance) override {
      return rules.createItem(instance);
      }

    std::optional<int32_t> intConstant(std::string_view name) const override {
      if(upperAscii(name) == "KAPITEL")
        return rules.story().currentChapter();
      return std::nullopt;
      }

    std::optional<int32_t> globalIntSymbol(std::string_view name) const override {
      if(upperAscii(name) == "KAPITEL")
        return rules.story().currentChapter();
      return rules.story().storyFlag(name);
      }

    bool setGlobalIntSymbol(std::string_view name, int32_t value) override {
      if(upperAscii(name) == "KAPITEL") {
        rules.story().setStoryFlag("__chapter_shadow", value);
        if(auto* store = rules.modStateStore())
          RpgStoryRuntime::setChapter(*store, value);
        return true;
        }
      rules.story().setStoryFlag(name, value);
      return true;
      }

    std::string_view stringSymbol(std::string_view name, std::string_view fallback) const override {
      if(auto s = rules.story().resolveString(name); !s.empty())
        return s;
      return fallback;
      }

    bool storySlotWritable(std::string_view) override { return true; }

    std::string addStoryVariable(std::string_view name, int32_t first) override {
      rules.story().setStoryFlag(name, first);
      return std::string(name);
      }

    Npc* directorNpc(std::string_view) override { return nullptr; }

    std::optional<uint32_t> addDirectorNpcSymbol(std::string_view, std::string_view, std::string& why) override {
      why = "director NPC symbols are not supported in standalone story host";
      return std::nullopt;
      }

    bool hasDirectorNpcVisual() const override { return false; }

    void setupDirectorNpcEquipment(Npc&, const DirectorNpcLook*,
                                   std::span<const std::pair<uint32_t, int32_t>>) override {}

    std::vector<std::string_view> storyRoutineVariants(int32_t) const override { return {}; }

    bool exchangeNpcRoutine(Npc& npc, std::string_view name) override {
      return rules.exchangeNpcRoutine(npc, name);
      }

    bool isPartyMember(const Npc&) override { return false; }
    void setPartyMember(Npc&, bool) override {}

    std::optional<bool> queryNpcKnowsInfo(const Npc& npc, std::string_view name) override {
      const auto sym = rules.symbolName(npc.instanceSymbol());
      return rules.story().knowsDialog(sym, name);
      }

    bool markNpcInfoKnown(const Npc& npc, std::string_view name) override {
      const auto sym = rules.symbolName(npc.instanceSymbol());
      rules.story().markDialogKnown(sym, name);
      return true;
      }

    void endDirectorDialog(Npc&) override {}
    void skipImportantInfos(Npc&, Npc&) override {}

    std::string_view originalMessageName(std::string_view id) const override { return id; }
    bool hasPatchedOutputUnit(std::string_view key) const override {
      return !rules.story().resolveString(key).empty();
      }
    bool usesVerifiedNpcProgram() const override { return false; }
    std::string_view stockGameSha256() const override { return {}; }

    std::optional<DirectorSymbolInfo> findDirectorSymbol(std::string_view name) const override {
      if(auto it = dirInts.find(std::string(name)); it != dirInts.end())
        return DirectorSymbolInfo{DirectorSymbolKind::Int, 0u};
      return std::nullopt;
      }

    std::optional<int32_t> directorIntValue(std::string_view name) const override {
      if(auto it = dirInts.find(std::string(name)); it != dirInts.end())
        return it->second;
      return std::nullopt;
      }

    bool setDirectorIntValue(std::string_view name, int32_t value) override {
      dirInts[std::string(name)] = value;
      return true;
      }

    std::optional<storygraph::NativeFunction> storyFunction(std::string_view) override { return std::nullopt; }
    std::unique_ptr<storygraph::NativeExecutionHost> makeStoryHost(Npc*, Npc*, bool) override { return nullptr; }
    std::string checkStoryProgram(const storygraph::Program&, size_t, bool, bool) override {
      return "standalone story host uses declarative dialogs";
      }
    storygraph::NativeInterpreter::Result runStoryProgram(
      const storygraph::Program&, Npc*, Npc*, bool,
      std::function<std::string(const std::string&, const std::string&)>,
      std::function<bool(const storygraph::Step&)>,
      const std::vector<storygraph::NativeValue>&) override {
      return {};
      }
    storygraph::NativeInterpreter::Result callStoryFunction(
      std::string_view, Npc*, Npc*,
      const std::vector<storygraph::StoryArgument>&) override {
      return {};
      }
    const storygraph::Program* preparedStockProgram(uint32_t) override { return nullptr; }
    bool invokeStockProgram(uint32_t, int32_t&, bool*) override { return false; }
    std::pair<Npc*, Npc*> storyActors() override { return {nullptr, nullptr}; }
    std::string_view storyDialogName(uint32_t) const override { return {}; }
    std::optional<uint32_t> storyDialogFunction(std::string_view, bool) const override { return std::nullopt; }
    bool doesNpcKnowInfo(const NpcRecord&, size_t) const override { return false; }

    const QuestLog& questLog() const override {
      return rules.story().questLog();
      }

    std::vector<::DlgChoice> updateDialog(const ::DlgChoice&, Npc&, Npc&) override { return {}; }
    void execDialog(const ::DlgChoice&, Npc&, Npc&) override {}

  private:
    ModGameRules& rules;
    std::unordered_map<std::string, int32_t> dirInts;
  };

} // namespace

std::unique_ptr<IStoryScriptHost> makeStandaloneStoryHost(ModGameRules& rules) {
  return std::make_unique<StandaloneStoryHost>(rules);
  }

} // namespace modkit
