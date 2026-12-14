#include "modgamerules.h"
#include "rpg_story_programs.h"

#include "game/storyscripthost.h"
#include "utils/ascii.h"
#include "world/aiqueue.h"
#include "world/objects/item.h"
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

// Unified RPG-layer IStoryScriptHost adapter for ModGameRules sessions.
// Serves both pure declarative standalone games (RpgStoryRuntime) and games with
// prepared `story-programs.json` (RpgStoryProgramRunner), with zero GameScript / Daedalus dependency.
class ModStoryHost final : public IStoryScriptHost {
  public:
    explicit ModStoryHost(ModGameRules& r) : rules(r) {}

    RpgStoryProgramRunner* programs() noexcept {
      auto* p = rules.storyPrograms();
      return (p != nullptr && p->isLoaded()) ? p : nullptr;
      }

    const RpgStoryProgramRunner* programs() const noexcept {
      const auto* p = rules.storyPrograms();
      return (p != nullptr && p->isLoaded()) ? p : nullptr;
      }

    std::string_view storyNpcName(uint32_t id) override {
      if(const auto* p = programs()) {
        if(const auto name = p->symbolName(id); !name.empty())
          return name;
        }
      if(const auto* reg = rules.contentRegistry()) {
        if(const auto* def = reg->findNpcByRuntimeId(id))
          return def->aiPersona.empty() ? std::string_view(def->id) : std::string_view(def->aiPersona);
        }
      return rules.symbolName(id);
      }

    std::optional<uint32_t> storyNpcId(std::string_view name) override {
      if(const size_t idx = rules.findSymbolIndex(name); idx != size_t(-1) && rules.isNpcInstance(idx))
        return uint32_t(idx);
      if(const auto* p = programs()) {
        if(const auto id = p->symbolIndex(name); id && *id > 0) {
          if(const auto kind = p->symbolKind(name); kind && *kind == SymbolKind::Npc)
            return uint32_t(*id);
          }
        }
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
      if(const auto* p = programs()) {
        if(const auto name = p->symbolName(id); !name.empty())
          return name;
        }
      return rules.symbolName(id);
      }

    std::string_view storySymbolName(uint32_t id) override {
      if(const auto* p = programs()) {
        if(const auto name = p->symbolName(id); !name.empty())
          return name;
        }
      return rules.symbolName(id);
      }

    std::optional<int32_t> storySymbolIndex(std::string_view name) override {
      if(const auto* p = programs()) {
        if(const auto idx = p->symbolIndex(name))
          return idx;
        }
      const size_t idx = rules.findSymbolIndex(name);
      if(idx == size_t(-1))
        return std::nullopt;
      return int32_t(idx);
      }

    std::optional<SymbolKind> storySymbolKind(std::string_view name) override {
      if(const auto* p = programs()) {
        if(const auto k = p->symbolKind(name))
          return k;
        }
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
      if(const auto* p = programs()) {
        if(const auto id = p->scriptFunctionId(name))
          return id;
        }
      const ScriptFn fn = rules.findFunction(name);
      if(!fn.isValid())
        return std::nullopt;
      return uint32_t(fn.ptr);
      }

    std::string_view storyProgramName(uint32_t id) override {
      if(const auto* p = programs()) {
        if(const auto name = p->programName(id); !name.empty())
          return name;
        }
      return rules.symbolName(id);
      }

    std::optional<uint32_t> findItemInstance(std::string_view name) const override {
      if(const auto* reg = rules.contentRegistry()) {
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
        }
      if(const auto* p = programs()) {
        if(const auto* id = NativeBaseCatalog::findIdentity(p->nativeCatalog().identities.items, name))
          return id->id;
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
      if(const auto* p = programs()) {
        if(const auto c = p->intConstant(name))
          return c;
        }
      if(upperAscii(name) == "KAPITEL")
        return rules.story().currentChapter();
      return std::nullopt;
      }

    std::optional<int32_t> globalIntSymbol(std::string_view name) const override {
      if(const auto* p = programs()) {
        if(const auto v = p->globalInt(name))
          return v;
        }
      if(upperAscii(name) == "KAPITEL")
        return rules.story().currentChapter();
      return rules.story().storyFlag(name);
      }

    bool setGlobalIntSymbol(std::string_view name, int32_t value) override {
      if(auto* p = programs()) {
        if(p->setGlobalInt(name, value)) {
          if(upperAscii(name) == "KAPITEL") {
            if(auto* store = rules.modStateStore())
              RpgStoryRuntime::setChapter(*store, value);
            }
          return true;
          }
        }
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
      if(const auto* p = programs()) {
        if(const auto s = p->stringSymbol(name); !s.empty())
          return s;
        }
      if(auto s = rules.story().resolveString(name); !s.empty())
        return s;
      return fallback;
      }

    bool storySlotWritable(std::string_view name) override {
      if(const auto* p = programs())
        return p->slotWritable(name);
      return true;
      }

    std::string addStoryVariable(std::string_view name, int32_t first) override {
      if(auto* p = programs()) {
        if(const auto* entry = p->ownSymbols().find(name))
          return entry->kind == OwnSymbols::Kind::Int ? std::string() : std::string(name) + " is taken";
        std::string why;
        if(!p->ownSymbols().addInt(name, why))
          return why.empty() ? "failed to add story variable" : why;
        p->ownSymbols().setInt(name, first);
        return {};
        }
      rules.story().setStoryFlag(name, first);
      return {};
      }

    Npc* directorNpc(std::string_view name) override {
      if(auto* p = programs())
        return p->directorNpc(name);
      return nullptr;
      }

    std::optional<uint32_t> addDirectorNpcSymbol(std::string_view name, std::string_view like, std::string& why) override {
      if(auto* p = programs())
        return p->ownSymbols().addNpc(name, like, why);
      why = "director NPC symbols require a loaded story program catalog";
      return std::nullopt;
      }

    bool hasDirectorNpcVisual() const override { return programs() != nullptr; }

    void setupDirectorNpcEquipment(Npc& npc, const DirectorNpcLook* look,
                                   std::span<const std::pair<uint32_t, int32_t>> items) override {
      if(look != nullptr) {
        const auto* p = programs();
        if(p == nullptr)
          return;
        // Remove the template's armor before dressing the new actor.
        if(auto* previous = npc.currentArmor()) {
          const auto inst = previous->clsId();
          npc.unequipItem(inst);
          npc.delItem(inst, 1);
          }
        const int32_t genderAivar = p->intConstant("AIV_GENDER").value_or(17);
        const int32_t maleVal     = p->intConstant("MALE").value_or(0);
        if(genderAivar >= 0 && size_t(genderAivar) < NpcRecord::aivar_count)
          npc.handle().aivar[size_t(genderAivar)] = look->gender;
        npc.setVisual("HUMANS.MDS");
        int32_t bodyTex = look->skin;
        const bool isMale = (look->gender == maleVal);
        if(!isMale && bodyTex >= 0 && bodyTex <= 3)
          bodyTex += 4;
        npc.setVisualBody(look->face, 0, bodyTex, 0,
                          isMale ? "hum_body_Naked0" : "Hum_Body_Babe0", look->head);
        if(look->armor >= 0 && !rules.isItemDisabledOrRemoved(uint32_t(look->armor))) {
          if(npc.itemCount(uint32_t(look->armor)) == 0)
            npc.addItem(uint32_t(look->armor), 1);
          npc.useItem(uint32_t(look->armor), Item::NSLOT, true);
          }
        if(isMale) {
          const int32_t str = npc.handle().attribute[ATR_STRENGTH];
          if(str < 50)
            npc.setScale(0.9f, 1.0f, 1.0f);
          else if(str > 100)
            npc.setScale(1.1f, 1.0f, 1.0f);
          }
        }
      for(const auto& [item, count] : items) {
        if(count > 0 && !rules.isItemDisabledOrRemoved(item))
          npc.addItem(item, size_t(count));
        }
      }

    std::vector<std::string_view> storyRoutineVariants(int32_t npcId) const override {
      if(const auto* p = programs())
        return p->routineVariants(npcId);
      return {};
      }

    bool exchangeNpcRoutine(Npc& npc, std::string_view name) override {
      return rules.exchangeNpcRoutine(npc, name);
      }

    bool isPartyMember(const Npc& npc) override {
      return npc.handlePtr() != nullptr && npc.handlePtr()->aivar[15] != 0; // AIV_PARTYMEMBER
      }

    void setPartyMember(Npc& npc, bool active) override {
      npc.handle().aivar[15] = active ? 1 : 0;
      }

    std::optional<bool> queryNpcKnowsInfo(const Npc& npc, std::string_view name) override {
      if(const auto* p = programs()) {
        if(const auto id = p->symbolIndex(name); id && *id > 0 && npc.handlePtr() != nullptr)
          return p->doesNpcKnowInfo(*npc.handlePtr(), size_t(*id));
        }
      const auto sym = rules.symbolName(npc.instanceSymbol());
      return rules.story().knowsDialog(sym, name);
      }

    bool markNpcInfoKnown(const Npc& npc, std::string_view name) override {
      if(auto* p = programs()) {
        if(const auto id = p->symbolIndex(name); id && *id > 0) {
          p->setNpcInfoKnown(uint32_t(npc.instanceSymbol()), uint32_t(*id));
          return true;
          }
        }
      const auto sym = rules.symbolName(npc.instanceSymbol());
      rules.story().markDialogKnown(sym, name);
      return true;
      }

    void endDirectorDialog(Npc& npc) override {
      int order = 0;
      if(auto* p = programs())
        order = p->nextAiOutOrderId();
      npc.aiPush(AiQueue::aiStopProcessInfo(order));
      }

    void skipImportantInfos(Npc& npc, Npc& pl) override {
      if(auto* p = programs())
        p->skipImportantInfos(npc, pl);
      }

    std::string_view originalMessageName(std::string_view id) const override { return id; }
    bool hasPatchedOutputUnit(std::string_view key) const override {
      return !rules.story().resolveString(key).empty();
      }
    bool usesVerifiedNpcProgram() const override { return programs() != nullptr; }
    std::string_view stockGameSha256() const override {
      if(const auto* p = programs())
        return p->stockGameSha256();
      return {};
      }

    std::optional<DirectorSymbolInfo> findDirectorSymbol(std::string_view name) const override {
      if(const auto* p = programs()) {
        if(const auto* e = p->ownSymbols().find(name))
          return DirectorSymbolInfo{
            e->kind == OwnSymbols::Kind::Int ? DirectorSymbolKind::Int : DirectorSymbolKind::Npc,
            e->index
            };
        }
      if(auto it = dirInts.find(std::string(name)); it != dirInts.end())
        return DirectorSymbolInfo{DirectorSymbolKind::Int, 0u};
      return std::nullopt;
      }

    std::optional<int32_t> directorIntValue(std::string_view name) const override {
      if(const auto* p = programs()) {
        if(const auto v = p->ownSymbols().intValue(name))
          return v;
        }
      if(auto it = dirInts.find(std::string(name)); it != dirInts.end())
        return it->second;
      return std::nullopt;
      }

    bool setDirectorIntValue(std::string_view name, int32_t value) override {
      if(auto* p = programs()) {
        if(p->ownSymbols().setInt(name, value))
          return true;
        }
      dirInts[std::string(name)] = value;
      return true;
      }

    std::optional<storygraph::NativeFunction> storyFunction(std::string_view name) override {
      if(const auto* p = programs())
        return p->function(name);
      return std::nullopt;
      }

    std::unique_ptr<storygraph::NativeExecutionHost> makeStoryHost(Npc* self, Npc* other, bool effects) override {
      if(auto* p = programs())
        return p->makeHost(self, other, effects);
      return nullptr;
      }

    std::string checkStoryProgram(const storygraph::Program& prog, size_t args, bool choices, bool effects) override {
      if(auto* p = programs())
        return p->checkProgram(prog, args, choices, effects);
      return "standalone story host uses declarative dialogs";
      }

    storygraph::NativeInterpreter::Result runStoryProgram(
        const storygraph::Program& prog, Npc* self, Npc* other, bool effects,
        std::function<std::string(const std::string&, const std::string&)> ownLine,
        std::function<bool(const storygraph::Step&)> choices,
        const std::vector<storygraph::NativeValue>& args) override {
      if(auto* p = programs())
        return p->runStoryProgram(prog, self, other, effects, std::move(ownLine), std::move(choices), args);
      return {};
      }

    storygraph::NativeInterpreter::Result callStoryFunction(
        std::string_view name, Npc* self, Npc* other,
        const std::vector<storygraph::StoryArgument>& args) override {
      if(auto* p = programs())
        return p->callStoryFunction(name, self, other, args);
      return {};
      }

    const storygraph::Program* preparedStockProgram(uint32_t id) override {
      if(const auto* p = programs()) {
        if(const auto* e = p->program(id))
          return &e->program;
        }
      return nullptr;
      }

    bool invokeStockProgram(uint32_t id, int32_t& result, bool* failed) override {
      if(auto* p = programs())
        return p->runProgram(id, result, failed);
      return false;
      }

    std::pair<Npc*, Npc*> storyActors() override {
      if(auto* p = programs())
        return p->storyActors();
      return {nullptr, nullptr};
      }

    std::string_view storyDialogName(uint32_t id) const override {
      if(const auto* p = programs())
        return p->dialogName(id);
      return {};
      }

    std::optional<uint32_t> storyDialogFunction(std::string_view name, bool condition) const override {
      if(const auto* p = programs())
        return p->dialogFunction(name, condition);
      return std::nullopt;
      }

    bool doesNpcKnowInfo(const NpcRecord& npc, size_t infoInstance) const override {
      if(const auto* p = programs())
        return p->doesNpcKnowInfo(npc, infoInstance);
      return false;
      }

    const QuestLog& questLog() const override {
      return rules.story().questLog();
      }

    std::vector<::DlgChoice> updateDialog(const ::DlgChoice& dlg, Npc& player, Npc& npc) override {
      if(auto* p = programs())
        return p->updateDialog(dlg, player, npc);
      return {};
      }

    void execDialog(const ::DlgChoice& dlg, Npc& player, Npc& npc) override {
      if(auto* p = programs())
        (void)p->execDialog(dlg, player, npc);
      }

  private:
    ModGameRules& rules;
    std::unordered_map<std::string, int32_t> dirInts;
  };

} // namespace

std::unique_ptr<IStoryScriptHost> makeStandaloneStoryHost(ModGameRules& rules) {
  return std::make_unique<ModStoryHost>(rules);
  }

} // namespace modkit
