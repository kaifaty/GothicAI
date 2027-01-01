#include "modgamerules.h"
#include "modgamerules_internal.h"
#include "rpg_combat_fsm.h"
#include "rpg_perceptions.h"
#include "rpg_story_programs.h"

#include "game/archery.h"
#include "game/gamehost.h"
#include "game/meleedodge.h"
#include "game/movealgo.h"
#include "game/storyscripthost.h"
#include "graphics/clothvisual.h"
#include "graphics/mesh/lipsync.h"
#include "physics/fracture.h"
#include "utils/ascii.h"
#include "world/aiqueue.h"
#include "world/movablevobs.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "world/worldsound.h"

#include <cctype>
#include <cstring>

namespace modkit {

namespace {

class ModAiOutputPipe final : public AiOuputPipe {
  public:
    explicit ModAiOutputPipe(ModGameRules& rules) : rules(rules) {}

    bool output(Npc& npc, std::string_view text) override {
      return emitLine(npc, text, false);
      }

    bool outputSvm(Npc& npc, std::string_view text, std::string_view svm, Npc* target) override {
      return emitSvm(npc, text, svm, target, false);
      }

    bool outputOv(Npc& npc, std::string_view text, std::string_view svm, Npc* target) override {
      return emitSvm(npc, text, svm, target, true);
      }

    bool printScr(Npc&, int, std::string_view msg, int, int, std::string_view) override {
      GameHost::inst().emitPrint(msg);
      return true;
      }

    bool isFinished() override { return true; }
    bool close() override { return true; }

  private:
    bool emitLine(Npc& npc, std::string_view text, bool overlay) {
      const std::string audioCue = rules.resolveOutputAudioCue(text);
      uint64_t dt = 0;
      std::shared_ptr<LipSync::Track> voice;
      if(!audioCue.empty())
        npc.world().addDlgSound(audioCue, npc.mapHeadBone(), WorldSound::talkRange, dt, &voice);
      npc.startSpeech(std::move(voice));
      npc.setAiOutputBarrier(rules.messageTime(text), overlay);
      return true;
      }

    bool emitSvm(Npc& npc, std::string_view text, std::string_view svm, Npc* target, bool overlay) {
      if(!text.empty()) {
        if(auto& fn = GameHost::inst().interceptSvm; fn && fn(npc, svm, text, target, overlay)) {
          npc.setAiOutputBarrier(rules.messageTime(text), overlay);
          return true;
          }
        return emitLine(npc, text, overlay);
        }
      return true;
      }

    ModGameRules& rules;
  };

FocusRecord makeFocus(float npcR2, float itemR2, float mobR2, float azi) {
  FocusRecord f{};
  f.npc_longrange = npcR2 * 1.5f;
  f.npc_range1    = 0.f;
  f.npc_range2    = npcR2;
  f.npc_azi       = azi;
  f.npc_elevdo    = -45.f;
  f.npc_elevup    = 45.f;
  f.npc_prio      = 1;
  f.item_range1   = 0.f;
  f.item_range2   = itemR2;
  f.item_azi      = azi;
  f.item_elevdo   = -60.f;
  f.item_elevup   = 45.f;
  f.item_prio     = 1;
  f.mob_range1    = 0.f;
  f.mob_range2    = mobR2;
  f.mob_azi       = azi;
  f.mob_elevdo    = -45.f;
  f.mob_elevup    = 45.f;
  f.mob_prio      = 1;
  return f;
  }

FocusRecord toFocusRecord(const FocusPresetDef& src) {
  FocusRecord f{};
  f.npc_longrange = src.npcLongrange;
  f.npc_range1    = src.npcRange1;
  f.npc_range2    = src.npcRange2;
  f.npc_azi       = src.npcAzi;
  f.npc_elevdo    = src.npcElevdo;
  f.npc_elevup    = src.npcElevup;
  f.npc_prio      = src.npcPrio;
  f.item_range1   = src.itemRange1;
  f.item_range2   = src.itemRange2;
  f.item_azi      = src.itemAzi;
  f.item_elevdo   = src.itemElevdo;
  f.item_elevup   = src.itemElevup;
  f.item_prio     = src.itemPrio;
  f.mob_range1    = src.mobRange1;
  f.mob_range2    = src.mobRange2;
  f.mob_azi       = src.mobAzi;
  f.mob_elevdo    = src.mobElevdo;
  f.mob_elevup    = src.mobElevup;
  f.mob_prio      = src.mobPrio;
  return f;
  }

std::optional<PercType> parsePerceptionName(std::string_view raw) {
  std::string k;
  k.reserve(raw.size());
  for(char c : raw)
    k.push_back(GothicText::asciiLower(c));
  if(k.starts_with("perc_"))
    k.erase(0, 5);
  if(k == "assessplayer")       return PERC_ASSESSPLAYER;
  if(k == "assessenemy")        return PERC_ASSESSENEMY;
  if(k == "assessfighter")      return PERC_ASSESSFIGHTER;
  if(k == "assessbody")         return PERC_ASSESSBODY;
  if(k == "assessitem")         return PERC_ASSESSITEM;
  if(k == "assessmurder")       return PERC_ASSESSMURDER;
  if(k == "assessdefeat")       return PERC_ASSESSDEFEAT;
  if(k == "assessdamage")       return PERC_ASSESSDAMAGE;
  if(k == "assessothersdamage") return PERC_ASSESSOTHERSDAMAGE;
  if(k == "assessthreat")       return PERC_ASSESSTHREAT;
  if(k == "assessremoveweapon") return PERC_ASSESSREMOVEWEAPON;
  if(k == "observeintruder")    return PERC_OBSERVEINTRUDER;
  if(k == "assessfightscene")   return PERC_ASSESSFIGHTSOUND;
  if(k == "assessfightsound")   return PERC_ASSESSFIGHTSOUND;
  if(k == "assessquietsound")   return PERC_ASSESSQUIETSOUND;
  if(k == "assesswarn")         return PERC_ASSESSWARN;
  if(k == "catchthief")         return PERC_CATCHTHIEF;
  if(k == "assesstheft")        return PERC_ASSESSTHEFT;
  if(k == "assesscall")         return PERC_ASSESSCALL;
  if(k == "assesstalk")         return PERC_ASSESSTALK;
  if(k == "assessgiveitem")     return PERC_ASSESSGIVENITEM;
  if(k == "assessgivenitem")    return PERC_ASSESSGIVENITEM;
  if(k == "assessfakeguild")    return PERC_ASSESSFAKEGUILD;
  if(k == "movemob")            return PERC_MOVEMOB;
  if(k == "movenpc")            return PERC_MOVENPC;
  if(k == "drawweapon")         return PERC_DRAWWEAPON;
  if(k == "observesuspect")     return PERC_OBSERVESUSPECT;
  if(k == "npccommand")         return PERC_NPCCOMMAND;
  if(k == "assessmagic")        return PERC_ASSESSMAGIC;
  if(k == "assessstopmagic")    return PERC_ASSESSSTOPMAGIC;
  if(k == "assesscaster")       return PERC_ASSESSCASTER;
  if(k == "assesssurprise")     return PERC_ASSESSSURPRISE;
  if(k == "assessenterroom")    return PERC_ASSESSENTERROOM;
  if(k == "assessusemob")       return PERC_ASSESSUSEMOB;
  return std::nullopt;
  }

class ModStateSymbolBridge final : public IScriptSymbolBridge {
  public:
    explicit ModStateSymbolBridge(ModGameRules& owner) : owner(owner) {}

    bool isChapterGlobal(std::string_view symbol) const override {
      const auto* runner = owner.storyPrograms();
      return runner && runner->isChapterGlobal(symbol);
      }

    bool isProgramDialog(std::string_view id) const override {
      const auto* runner = owner.storyPrograms();
      return runner && runner->bindings().dialogSources.contains(std::string(id));
      }

    std::optional<int32_t> getInt(std::string_view symbol) const override {
      if(symbol.empty())
        return std::nullopt;
      if(const auto* runner = owner.storyPrograms(); runner != nullptr && runner->isLoaded()) {
        if(const auto v = runner->globalInt(symbol))
          return v;
        if(const auto c = runner->intConstant(symbol))
          return c;
        }
      if(auto* store = owner.modStateStore()) {
        if(const auto* storyBucket = store->bucket(RpgStoryRuntime::StoryNamespace);
           storyBucket != nullptr && !storyBucket->values.empty()) {
          const auto prefix = RpgStoryRuntime::FlagPrefix;
          const size_t totalLen = prefix.size() + symbol.size();
          char buf[128];
          if(totalLen <= sizeof(buf)) {
            std::memcpy(buf, prefix.data(), prefix.size());
            std::memcpy(buf + prefix.size(), symbol.data(), symbol.size());
            if(const auto it = storyBucket->values.find(std::string_view(buf, totalLen));
               it != storyBucket->values.end()) {
              if(const auto* iv = std::get_if<int64_t>(&it->second))
                return int32_t(*iv);
              if(const auto* dv = std::get_if<double>(&it->second))
                return int32_t(*dv);
              if(const auto* bv = std::get_if<bool>(&it->second))
                return *bv ? 1 : 0;
              return 0;
              }
            } else {
            std::string storyKey(prefix);
            storyKey.append(symbol);
            if(storyBucket->values.find(storyKey) != storyBucket->values.end())
              return RpgStoryRuntime::flag(*store, symbol);
            }
          }
        if(auto v = store->get("base_gothic", symbol)) {
          if(const auto* iv = std::get_if<int64_t>(&*v))
            return int32_t(*iv);
          if(const auto* bv = std::get_if<bool>(&*v))
            return *bv ? 1 : 0;
          }
        }
      if(symbol == "TRUE" || symbol == "LOG_RUNNING")
        return 1;
      if(symbol == "FALSE")
        return 0;
      if(symbol == "XP_AMBIENT")
        return 50;
      return std::nullopt;
      }

    bool setInt(std::string_view symbol, int32_t value) override {
      if(symbol.empty())
        return false;
      bool written = false;
      if(auto* runner = owner.storyPrograms(); runner != nullptr && runner->isLoaded())
        written = runner->setGlobalInt(symbol, value);
      if(auto* store = owner.modStateStore()) {
        RpgStoryRuntime::setFlag(*store, symbol, value);
        written = true;
        }
      return written;
      }

    std::optional<std::string> getText(std::string_view symbol) const override {
      if(symbol.empty())
        return std::nullopt;
      if(const auto* runner = owner.storyPrograms(); runner != nullptr && runner->isLoaded()) {
        if(const auto s = runner->stringSymbol(symbol); !s.empty())
          return std::string(s);
        }
      if(auto direct = owner.story().resolveString(symbol); !direct.empty())
        return std::string(direct);
      std::string cid = "base_gothic:";
      cid.reserve(cid.size() + symbol.size());
      for(char c : symbol)
        cid.push_back(GothicText::asciiLower(c));
      if(auto s = owner.story().resolveString(cid); !s.empty())
        return std::string(s);
      return std::nullopt;
      }

  private:
    ModGameRules& owner;
  };

} // namespace

ModGameRules::ModGameRules()
  : ModGameRules(Config{}) {
  }

ModGameRules::ModGameRules(Config cfg)
  : config(std::move(cfg)), nullPipe(std::make_unique<ModAiOutputPipe>(*this)), rng(config.rngSeed) {
  initDefaults();
  }

ModGameRules::~ModGameRules() = default;

void ModGameRules::initDefaults() {
  if(!config.playerArchetype.empty()) {
    const std::string heroSym = normalizeSymbol(config.playerArchetype);
    symbolToId[heroSym]         = kPlayerSymbolId;
    idToSymbol[kPlayerSymbolId] = heroSym;
    symbolToId["PC_HERO"]       = kPlayerSymbolId;
    }

  // Baseline Action-RPG guild traits, physics values, attitudes, and standalone state machine.
  guildTable.rebuild(nullptr);
  routineTable.rebuild(nullptr, {}, true);
  rebuildStateTraits();
  rebuildPerceptionFnCache();
  refreshInsertSymbolCache();

  fNorm  = makeFocus(800.f,  300.f, 350.f, 60.f);
  fMelee = makeFocus(1000.f, 200.f, 250.f, 65.f);
  fRange = makeFocus(3500.f, 200.f, 250.f, 35.f);
  fMage  = makeFocus(2500.f, 200.f, 250.f, 45.f);

  perRanges = PerDist{};
  for(auto& r : perRanges.range)
    r = 1500;

  // Eagerly initialize the symbol bridge so hot-path invokeState never allocates it lazily.
  if(!stateSymbolBridge)
    stateSymbolBridge = std::make_unique<ModStateSymbolBridge>(*this);

  // Cache static combat FSM state IDs and pre-build reusable immutable runtime callback tables.
  cachedFnZsTalk = RpgCombatFsmRuntime::findFunction("ZS_TALK");

  auto randCb = [this](uint32_t max, const Npc* actor) { return rand(max, actor); };
  auto saySvmOverlayCb = [this](Npc& speaker, Npc* listener, std::string_view line, bool overlay) {
    std::string_view key = line;
    if(key.starts_with('$'))
      key.remove_prefix(1);
    if(!key.empty() && !messageFromSvm(key, speaker.handle().voice).empty()) {
      Npc& target = listener ? *listener : speaker;
      speaker.aiPush(overlay ? AiQueue::aiOutputSvmOverlay(target, key, 0)
                             : AiQueue::aiOutputSvm(target, key, 0));
      }
    };

  combatCbTemplate                          = RpgCombatFsmRuntime::Callbacks{};
  combatCbTemplate.guilds                   = &guildTable;
  combatCbTemplate.randFn                   = randCb;
  combatCbTemplate.levelUpFn                = levelUpFn;
  combatCbTemplate.saySvm                   = saySvmOverlayCb;
  combatCbTemplate.settleInventoryWithOther = [this](Npc& targetNpc, Npc* otherActor, bool death) -> bool {
    if(storyProgramRunner && storyProgramRunner->isLoaded()) {
      storyProgramRunner->settleNpcInventory(targetNpc, otherActor, death);
      return true;
      }
    return false;
    };

  routineCbTemplate                     = RpgRoutineRuntime::RunCallbacks{};
  routineCbTemplate.randFn              = randCb;
  routineCbTemplate.getRuleInt          = [this](std::string_view name) { return symbolBridge()->getInt(name).value_or(0); };
  routineCbTemplate.setRuleInt          = [this](std::string_view name, int32_t value) { symbolBridge()->setInt(name, value); };
  routineCbTemplate.saySvm              = [this](Npc& speaker, Npc* listener, std::string_view line) {
    std::string_view key = line;
    if(key.starts_with('$'))
      key.remove_prefix(1);
    if(!key.empty() && !messageFromSvm(key, speaker.handle().voice).empty())
      speaker.aiPush(AiQueue::aiOutputSvm(listener ? *listener : speaker, key, 0));
    };
  routineCbTemplate.perceptionHelperNpc = [this](World& w, Npc& actor, std::string_view preset) {
    RpgPerceptionRuntime::applyPresetByName(w, actor, preset,
                                            registry != nullptr ? &registry->rules() : nullptr,
                                            false, &perceptionFnTable());
    };
  routineCbTemplate.createItemNpc       = [](Npc& actor, int32_t itemId) {
    if(itemId > 0)
      actor.addItem(uint32_t(itemId), 1);
    };
  routineCbTemplate.combatFsmDispatchWithCtx = [this](World& w, Npc& n, Npc* otherActor, Npc* victimActor,
                                                      std::string_view pName, int& outRes) -> bool {
    const ScriptFn cfn = RpgCombatFsmRuntime::findFunction(pName);
    if(!cfn.isValid())
      return false;
    if(cfn == cachedFnZsTalk && storyProgramRunner && storyProgramRunner->isLoaded())
      storyProgramRunner->assignAmbientInfos(n.handlePtr());
    const RpgCombatFsmRuntime::CallContext cctx{symbolBridge(), otherActor, victimActor, w.player()};
    return RpgCombatFsmRuntime::dispatch(w, n, cfn, outRes, combatCbTemplate, cctx);
    };
  routineCbTemplate.onEnter = routineEnterFn;
  routineCbTemplate.onExit  = routineExitFn;

  perceptionCbTemplate        = RpgPerceptionRuntime::Callbacks{};
  perceptionCbTemplate.guilds = &guildTable;
  perceptionCbTemplate.randFn = randCb;
  perceptionCbTemplate.saySvm = saySvmOverlayCb;
  }

void ModGameRules::setContentRegistry(const ContentRegistry* reg) {
  registry = reg;
  msgTimings.clear();
  guildTable.rebuild(
      (registry != nullptr && registry->hasGuildRules()) ? &registry->guildRules() : nullptr,
      registry != nullptr ? &registry->modAttitudeOverrides() : nullptr);
  routineTable.rebuild(registry, {}, true);
  storyRuntime.setRegistry(registry);

  fNorm  = makeFocus(800.f,  300.f, 350.f, 60.f);
  fMelee = makeFocus(1000.f, 200.f, 250.f, 65.f);
  fRange = makeFocus(3500.f, 200.f, 250.f, 35.f);
  fMage  = makeFocus(2500.f, 200.f, 250.f, 45.f);
  viewTimePerChar = 550.f;

  perRanges = PerDist{};
  for(auto& r : perRanges.range)
    r = 1500;

  if(registry != nullptr) {
    const auto& r = registry->rules();
    if(r.combatMelee.hasConfig) {
      MeleeDodge::Tuning mt;
      mt.dashCost        = r.combatMelee.dashCost;
      mt.rollCost        = r.combatMelee.rollCost;
      mt.heavyRollCost   = r.combatMelee.heavyRollCost;
      mt.dashWindow      = {r.combatMelee.dashIFrameBeginMs, r.combatMelee.dashIFrameEndMs};
      mt.rollWindow      = {r.combatMelee.rollIFrameBeginMs, r.combatMelee.rollIFrameEndMs};
      mt.heavyRollWindow = {r.combatMelee.heavyRollIFrameBeginMs, r.combatMelee.heavyRollIFrameEndMs};
      MeleeDodge::setTuning(mt);
      } else {
      MeleeDodge::resetTuning();
      }
    if(r.combatArchery.hasConfig) {
      Archery::Tuning at;
      at.swayNovice   = r.combatArchery.swayNovice;
      at.swayMaster   = r.combatArchery.swayMaster;
      at.settleNovice = r.combatArchery.settleNovice;
      at.settleMaster = r.combatArchery.settleMaster;
      at.breathNovice = r.combatArchery.breathNovice;
      at.breathMaster = r.combatArchery.breathMaster;
      at.drawSlow     = r.combatArchery.drawSlow;
      at.drawFast     = r.combatArchery.drawFast;
      at.reloadSlow   = r.combatArchery.reloadSlow;
      at.reloadFast   = r.combatArchery.reloadFast;
      at.speedLight   = r.combatArchery.speedLight;
      at.speedHeavy   = r.combatArchery.speedHeavy;
      at.coneNovice   = r.combatArchery.coneNovice;
      at.coneMaster   = r.combatArchery.coneMaster;
      at.headDamage   = r.combatArchery.headDamage;
      at.limbDamage   = r.combatArchery.limbDamage;
      Archery::setTuning(at);
      } else {
      Archery::resetTuning();
      }
    const auto& vp = registry->vobPhysics();
    const bool append = !vp.replaceBuiltins;
    if(vp.hasConfig && (!vp.movable.empty() || vp.replaceBuiltins)) {
      std::vector<MovableVobs::Rule> mRules;
      mRules.reserve(vp.movable.size());
      for(const auto& m : vp.movable)
        mRules.push_back({m.visualPattern, m.className, m.massMultiplier, m.blocksWalking});
      MovableVobs::setRuntimeRules(std::move(mRules), append);
      } else {
      MovableVobs::clearRuntimeRules();
      }
    if(vp.hasConfig && (!vp.destructible.empty() || vp.replaceBuiltins)) {
      std::vector<FractureRule> dRules;
      dRules.reserve(vp.destructible.size());
      for(const auto& d : vp.destructible) {
        FractureRule fr;
        fr.visualPattern = d.visualPattern;
        fr.className     = d.className;
        fr.health        = d.health;
        fr.threshold     = d.threshold;
        fr.impactDamage  = d.impactDamage;
        fr.arrowDamage   = d.arrowDamage;
        fr.meleeWeapon   = d.meleeWeapon;
        fr.meleeStrength = d.meleeStrength;
        fr.fist          = d.fist;
        fr.oneHand       = d.oneHand;
        fr.twoHand       = d.twoHand;
        dRules.push_back(std::move(fr));
        }
      FractureRule::setRuntimeRules(std::move(dRules), append);
      } else {
      FractureRule::clearRuntimeRules();
      }
    if(vp.hasConfig && (!vp.cloth.empty() || vp.replaceBuiltins)) {
      std::vector<ClothVisual::Rule> cRules;
      cRules.reserve(vp.cloth.size());
      for(const auto& c : vp.cloth)
        cRules.push_back({c.visual, c.pins, c.stiffness, c.material, c.capsule});
      ClothVisual::setRuntimeRules(cRules, append);
      } else {
      ClothVisual::clearRuntimeRules();
      }
    if(!activeWorldName.empty())
      applyWorldNavTolerances(activeWorldName);
    if(r.focusNormal.valid) fNorm  = toFocusRecord(r.focusNormal);
    if(r.focusMelee.valid)  fMelee = toFocusRecord(r.focusMelee);
    if(r.focusRanged.valid) fRange = toFocusRecord(r.focusRanged);
    if(r.focusMagic.valid)  fMage  = toFocusRecord(r.focusMagic);
    if(r.viewTimePerChar > 0)
      viewTimePerChar = float(r.viewTimePerChar);

    auto applyPercMap = [&](const auto& src) {
      for(const auto& [k, v] : src) {
        if(k == "default" || k == "*") {
          for(auto& slot : perRanges.range)
            slot = v;
          }
        }
      for(const auto& [k, v] : src) {
        if(k == "default" || k == "*")
          continue;
        if(auto pt = parsePerceptionName(k))
          perRanges.range[*pt] = v;
        }
      };
    applyPercMap(r.perceptionRanges);
    applyPercMap(registry->perceptionRanges());
    }
  syncPatchCaches();
  }

void ModGameRules::applyWorldNavTolerances(std::string_view worldName) {
  activeWorldName.assign(worldName);
  if(registry == nullptr || worldName.empty()) {
    MoveAlgo::resetNavTolerances();
    return;
    }
  auto upper = [](std::string_view sv) {
    std::string out(sv);
    for(char& c : out)
      c = GothicText::asciiUpper(c);
    return out;
    };
  auto stemOf = [](std::string_view sv) {
    const auto slash = sv.find_last_of("/\\");
    if(slash != std::string_view::npos)
      sv.remove_prefix(slash + 1);
    const auto dot = sv.rfind('.');
    if(dot != std::string_view::npos)
      sv = sv.substr(0, dot);
    return sv;
    };
  const std::string wantFull = upper(worldName);
  const std::string wantStem = upper(stemOf(worldName));
  for(const auto& [id, wdef] : registry->worlds()) {
    const auto& src = wdef.navTolerances;
    if(wdef.disabled || (src.stepHeightOverride <= 0.f && src.slideAngleOverride <= 0.f && src.ledgeTolerance <= 0.f))
      continue;
    const std::string idUp   = upper(id);
    const std::string fileUp = upper(wdef.worldFile);
    const std::string fStem  = upper(stemOf(wdef.worldFile));
    const auto colon = idUp.find(':');
    const std::string localId = colon != std::string::npos ? idUp.substr(colon + 1) : idUp;
    if(idUp == wantFull || localId == wantStem || fileUp == wantFull || fStem == wantStem) {
      MoveAlgo::NavTolerances nt;
      nt.maxStepHeightCm  = src.stepHeightOverride;
      nt.maxSlideAngleDeg = src.slideAngleOverride;
      nt.ledgeDropCm      = src.ledgeTolerance;
      MoveAlgo::setNavTolerances(nt);
      return;
      }
    }
  MoveAlgo::resetNavTolerances();
  }

// The one place where the names of states get their meaning. Runs whenever the tables behind the ids change.
void ModGameRules::rebuildStateTraits() {
  stateTraits.clear();
  const auto add = [this](ScriptFn init, std::string_view name) {
    if(const auto traits = AiStateTraits::named(name); init.isValid() && traits != AiStateTraits{})
      stateTraits.insert_or_assign(init.ptr, traits);
    };
  routineTable.forEachState(add);
  const bool story = storyProgramRunner && storyProgramRunner->isLoaded();
  for(const auto& row : AiStateTraits::stock()) {
    add(RpgCombatFsmRuntime::findFunction(row.name), row.name);
    if(const auto id = story ? storyProgramRunner->scriptFunctionId(row.name) : std::nullopt; id && *id != 0)
      add(ScriptFn(*id), row.name);
    }
  }

AiStateTraits ModGameRules::aiStateTraits(ScriptFn init) const {
  const auto it = stateTraits.find(init.ptr);
  return it != stateTraits.end() ? it->second : AiStateTraits{};
  }

void ModGameRules::syncPatchCaches() {
  rebuildStateTraits();
  rebuildPerceptionFnCache();
  refreshInsertSymbolCache();
  stockDispatchCache.clear();
  npcTemplateCache.clear();
  itemTemplateCache.clear();
  patchedUiStringKeys.clear();
  patchedOuStringKeys.clear();
  removedStringKeys.clear();
  disabledItemRuntimeIds.clear();
  disabledNpcRuntimeIds.clear();
  npcInventoryReplacedIds.clear();
  msgTimings.clear();
  cachedGoldItemId = size_t(-1);
  cachedPlayerRuntimeId.reset();
  cachedHasNpcAtPlayerFallbackId = false;
  wolfGuildMask.reset();
  banditGuildMask.reset();
  combatCbTemplate.registry   = registry;
  combatCbTemplate.rules      = registry != nullptr ? &registry->rules() : nullptr;
  perceptionCbTemplate.rules  = combatCbTemplate.rules;

  if(registry == nullptr)
    return;

  if(!registry->rules().trade.currencyItem.empty()) {
    if(auto id = registry->runtimeIdOfItem(registry->rules().trade.currencyItem))
      cachedGoldItemId = size_t(*id);
    }
  cachedPlayerRuntimeId = registry->runtimeIdOfNpc(config.playerArchetype);
  cachedHasNpcAtPlayerFallbackId = (registry->findNpcByRuntimeId(kPlayerSymbolId) != nullptr);

  for(const auto& [id, arch] : registry->npcs()) {
    (void)id;
    if(arch.disabled || arch.guild >= GuildRecord::count)
      continue;
    if(detail::asciiContainsLower(arch.id, "wolf") || detail::asciiContainsLower(arch.faction, "wolf"))
      wolfGuildMask.set(arch.guild);
    if(detail::asciiContainsLower(arch.faction, "bandit") || detail::asciiContainsLower(arch.faction, "raider") ||
       detail::asciiContainsLower(arch.id, "bandit") || detail::asciiContainsLower(arch.id, "raider"))
      banditGuildMask.set(arch.guild);
    }

  auto toUpperSuffix = [this](std::string_view canonicalId) {
    const size_t colon = canonicalId.find(':');
    const std::string_view suffix = (colon != std::string_view::npos) ? canonicalId.substr(colon + 1) : canonicalId;
    return normalizeSymbol(suffix);
    };

  std::unordered_set<std::string> patchedStringIds;
  std::unordered_set<std::string> removedItemIds;
  std::unordered_set<std::string> removedNpcIds;

  for(const auto& rec : registry->patchHistory()) {
    if(rec.domain == "strings" || rec.domain == "ou") {
      if(rec.op == "remove")
        removedStringKeys.insert(toUpperSuffix(rec.targetId));
      else
        patchedStringIds.insert(rec.targetId);
      } else if(rec.domain == "items" && rec.op == "remove") {
      removedItemIds.insert(rec.targetId);
      } else if(rec.domain == "npcs") {
      if(rec.op == "remove")
        removedNpcIds.insert(rec.targetId);
      else if(rec.field.empty() || rec.field == "inventory" ||
              rec.field.starts_with("inventory[") || rec.field.starts_with("inventory."))
        npcInventoryReplacedIds.insert(rec.targetId);
      }
    }

  for(const auto& [id, entry] : registry->strings()) {
    const bool modAdded = (entry.ownerMod != "base_gothic" && entry.ownerMod != "gothic");
    if(!patchedStringIds.contains(id) && !modAdded && !entry.disabled)
      continue;
    const std::string upper = toUpperSuffix(id);
    if(entry.category == "ui" || entry.category == "general")
      patchedUiStringKeys[upper] = id;
    if(entry.category == "ou" || entry.category == "general" || !entry.audio.empty() || entry.disabled)
      patchedOuStringKeys[upper] = id;
    }

  for(const auto& [id, item] : registry->items()) {
    (void)id;
    if(item.disabled)
      disabledItemRuntimeIds.insert(item.runtimeId);
    }
  for(const auto& [id, npc] : registry->npcs()) {
    (void)id;
    if(npc.disabled)
      disabledNpcRuntimeIds.insert(npc.runtimeId);
    }

  if(storyProgramRunner && storyProgramRunner->isLoaded()) {
    const auto& cat = storyProgramRunner->nativeCatalog();
    for(const auto& id : removedItemIds) {
      if(const auto* ident = NativeBaseCatalog::findIdentity(cat.identities.items, toUpperSuffix(id)))
        disabledItemRuntimeIds.insert(ident->id);
      }
    for(const auto& id : removedNpcIds) {
      if(const auto* ident = NativeBaseCatalog::findIdentity(cat.identities.npcs, toUpperSuffix(id)))
        disabledNpcRuntimeIds.insert(ident->id);
      }
    storyProgramRunner->syncRegistryPatches();
    }
  }

bool ModGameRules::isItemDisabledOrRemoved(uint32_t runtimeId) const {
  if(disabledItemRuntimeIds.contains(runtimeId))
    return true;
  if(registry != nullptr) {
    if(runtimeId >= ContentRegistry::ModItemIdBase) {
      const auto* arch = registry->findItemByRuntimeId(runtimeId);
      return arch == nullptr || arch->disabled;
      }
    if(const auto* arch = registry->findItemByRuntimeId(runtimeId))
      return arch->disabled;
    }
  return false;
  }

bool ModGameRules::isNpcDisabledOrRemoved(uint32_t runtimeId) const {
  if(disabledNpcRuntimeIds.contains(runtimeId))
    return true;
  if(registry != nullptr) {
    if(runtimeId >= ContentRegistry::ModNpcIdBase) {
      const auto* arch = registry->findNpcByRuntimeId(runtimeId);
      return arch == nullptr || arch->disabled;
      }
    if(const auto* arch = registry->findNpcByRuntimeId(runtimeId))
      return arch->disabled;
    }
  return false;
  }

std::string ModGameRules::normalizeSymbol(std::string_view name) const {
  std::string out(name);
  for(auto& c : out)
    c = char(std::toupper(static_cast<unsigned char>(c)));
  return out;
  }

IScriptSymbolBridge* ModGameRules::symbolBridge() noexcept {
  if(!stateSymbolBridge)
    stateSymbolBridge = std::make_unique<ModStateSymbolBridge>(*this);
  return stateSymbolBridge.get();
  }

RpgEffectEnv ModGameRules::makeEffectEnv(World& wrld) const {
  if(!stateSymbolBridge)
    stateSymbolBridge = std::make_unique<ModStateSymbolBridge>(const_cast<ModGameRules&>(*this));
  RpgEffectEnv env;
  env.registry           = registry;
  env.modHost            = wrld.modHost();
  env.symbolBridge       = stateSymbolBridge.get();
  env.documentSink       = documentSink;
  env.mapSink            = mapSink;
  env.printScreenHandler = printScreenHandler;
  return env;
  }

void ModGameRules::syncStockRoutineIds() {
  stockCombatStates.clear();
  stockDispatchCache.clear();
  if(!storyProgramRunner || !storyProgramRunner->isLoaded())
    return;
  std::unordered_map<std::string, uint32_t> routineIds;
  routineIds.reserve(storyProgramRunner->nativeCatalog().routines.size());
  for(const auto& r : storyProgramRunner->nativeCatalog().routines)
    routineIds.emplace(r.name, r.id);

  auto stateResolver = [this](std::string_view upperName) -> std::optional<RpgRoutineRuntime::StockStateIds> {
    const auto ini = storyProgramRunner->scriptFunctionId(upperName);
    if(!ini || *ini == 0)
      return std::nullopt;
    RpgRoutineRuntime::StockStateIds ids{};
    ids.init = *ini;
    if(const auto lp = storyProgramRunner->scriptFunctionId(std::string(upperName) + "_LOOP"))
      ids.loop = *lp;
    if(const auto en = storyProgramRunner->scriptFunctionId(std::string(upperName) + "_END"))
      ids.end = *en;
    return ids;
    };
  auto routineResolver = [&routineIds](std::string_view upperName) -> std::optional<uint32_t> {
    if(auto it = routineIds.find(std::string(upperName)); it != routineIds.end())
      return it->second;
    return std::nullopt;
    };
  routineTable.rebuild(registry, stateResolver, true, routineResolver);
  syncPatchCaches();
  }

} // namespace modkit
