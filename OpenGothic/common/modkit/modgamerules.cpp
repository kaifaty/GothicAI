#include "modgamerules.h"
#include "modhost.h"
#include "rpg_combat_fsm.h"
#include "rpg_crime.h"
#include "rpg_herocontrols.h"
#include "rpg_perceptions.h"
#include "rpg_story_programs.h"
#include "world/records/liveinstances.h"

#include "game/archery.h"
#include "game/gamehost.h"
#include "game/meleedodge.h"
#include "game/movealgo.h"
#include "graphics/clothvisual.h"
#include "physics/fracture.h"
#include "world/movablevobs.h"
#include "game/healing.h"
#include "game/serialize.h"
#include "game/storyscripthost.h"
#include "gameservices.h"
#include "graphics/mesh/lipsync.h"
#include "resources.h"
#include "settings.h"
#include "utils/ascii.h"
#include "utils/hotpath.h"
#include "utils/string_frm.h"
#include "utils/utf8.h"
#include "world/aiqueue.h"
#include "world/benchhooks.h"
#include "world/npcactivityprobe.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "world/worldsound.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <sstream>

namespace modkit {

namespace {

bool endsWithCi(std::string_view text, std::string_view ext) {
  if(text.size() < ext.size())
    return false;
  const size_t off = text.size() - ext.size();
  for(size_t i = 0; i < ext.size(); ++i) {
    if(std::tolower(static_cast<unsigned char>(text[off + i])) != ext[i])
      return false;
    }
  return true;
  }

bool hasPatchedItemUseEffects(const ContentRegistry& registry, std::string_view itemId) {
  for(const auto& rec : registry.patchHistory()) {
    if(rec.domain != "items" || rec.targetId != itemId || rec.op == "disable" || rec.op == "remove")
      continue;
    if(rec.field.empty() || rec.field == "*" || rec.field == "use_effects" ||
       rec.field.starts_with("use_effects.") || rec.field.starts_with("use_effects[") ||
       rec.field == "on_use_script")
      return true;
    }
  return false;
  }

std::string resolveModAudioCue(std::string_view text) {
  if(text.empty())
    return {};
  if(endsWithCi(text, ".wav") || endsWithCi(text, ".ogg"))
    return std::string(text);
  return std::string(text) + ".WAV";
  }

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
        if(symbol == "KAPITEL" || symbol == "kapitel")
          RpgStoryRuntime::setChapter(*store, value);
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
  if(config.playerArchetype.empty())
    config.playerArchetype = "PC_HERO";

  const std::string heroSym = normalizeSymbol(config.playerArchetype);
  symbolToId[heroSym]         = kPlayerSymbolId;
  idToSymbol[kPlayerSymbolId] = heroSym;
  symbolToId["PC_HERO"]       = kPlayerSymbolId;

  // Baseline Action-RPG guild traits, physics values, attitudes, and standalone state machine.
  guildTable.rebuild(nullptr);
  routineTable.rebuild(nullptr, {}, true);
  rebuildStateTraits();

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
                                            registry != nullptr ? &registry->rules() : nullptr);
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

static bool asciiContainsLower(std::string_view haystack, std::string_view needle) {
  if(needle.empty() || haystack.size() < needle.size())
    return false;
  for(size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
    bool match = true;
    for(size_t j = 0; j < needle.size(); ++j) {
      if(GothicText::asciiLower(haystack[i + j]) != GothicText::asciiLower(needle[j])) {
        match = false;
        break;
        }
      }
    if(match)
      return true;
    }
  return false;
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
  stockDispatchCache.clear();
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
    if(asciiContainsLower(arch.id, "wolf") || asciiContainsLower(arch.faction, "wolf"))
      wolfGuildMask.set(arch.guild);
    if(asciiContainsLower(arch.faction, "bandit") || asciiContainsLower(arch.faction, "raider") ||
       asciiContainsLower(arch.id, "bandit") || asciiContainsLower(arch.id, "raider"))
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

bool ModGameRules::isPlayerInstanceId(size_t instance) const noexcept {
  if(instance == size_t(-1))
    return false;
  if(cachedPlayerRuntimeId.has_value()) {
    if(instance == size_t(*cachedPlayerRuntimeId))
      return true;
    return instance == kPlayerSymbolId && !cachedHasNpcAtPlayerFallbackId;
    }
  return instance == kPlayerSymbolId;
  }

const NpcArchetypeDef* ModGameRules::resolveNpcArchetype(size_t instance) const {
  if(registry == nullptr)
    return nullptr;
  const NpcArchetypeDef* arch = nullptr;
  if(instance != size_t(-1))
    arch = registry->findNpcByRuntimeId(uint32_t(instance));
  if(arch == nullptr && instance != size_t(-1) && storyProgramRunner && storyProgramRunner->isLoaded()) {
    if(const auto* entry = storyProgramRunner->ownSymbols().find(uint32_t(instance));
       entry != nullptr && entry->kind == OwnSymbols::Kind::Npc && !entry->like.empty()) {
      arch = registry->findNpcBySymbolOrId(entry->like);
      }
    }
  if(arch == nullptr && isPlayerInstanceId(instance))
    arch = registry->findNpcBySymbolOrId(config.playerArchetype);
  return arch;
  }

void ModGameRules::applyArchetypeRecordFields(NpcRecord& rec, size_t instance, const NpcArchetypeDef* arch,
                                              bool preserveProgression) const {
  const bool isPlayer = isPlayerInstanceId(instance);
  auto applyAttrs = [&](const std::map<std::string, int32_t>& attrs) {
    auto get = [&](const char* k, int32_t def) {
      auto it = attrs.find(k);
      return it != attrs.end() ? it->second : def;
      };
    rec.attribute[ATR_HITPOINTS]    = get("hp",       rec.attribute[ATR_HITPOINTS]);
    rec.attribute[ATR_HITPOINTSMAX] = get("hp_max",   rec.attribute[ATR_HITPOINTS]);
    rec.attribute[ATR_MANA]         = get("mana",     rec.attribute[ATR_MANA]);
    rec.attribute[ATR_MANAMAX]      = get("mana_max", rec.attribute[ATR_MANA]);
    rec.attribute[ATR_STRENGTH]     = get("str",      rec.attribute[ATR_STRENGTH]);
    rec.attribute[ATR_DEXTERITY]    = get("dex",      rec.attribute[ATR_DEXTERITY]);
    };

  if(arch != nullptr) {
    rec.name[0]      = arch->name.empty() ? arch->id : arch->name;
    if(arch->npcId != 0)
      rec.id         = arch->npcId;
    rec.type         = NpcType(arch->npcType);
    rec.flags        = NpcFlag(arch->flags);
    rec.voice        = arch->voice;
    if(arch->hasSenses)
      rec.senses     = arch->senses;
    if(arch->sensesRange > 0)
      rec.senses_range = arch->sensesRange;
    rec.guild        = int32_t(std::min<uint32_t>(arch->guild, GuildRecord::count - 1));
    rec.level        = arch->level;
    rec.fight_tactic = arch->fightTactic;
    if(arch->hasDamageType)
      rec.damage_type = arch->damageType;
    if(preserveProgression) {
      std::fill(std::begin(rec.damage),     std::end(rec.damage),     0);
      std::fill(std::begin(rec.protection), std::end(rec.protection), 0);
      std::fill(std::begin(rec.hitchance),  std::end(rec.hitchance),  0);
      }
    if(arch->hasDamage) {
      for(size_t i = 0; i < std::min(arch->damage.size(), std::size(rec.damage)); ++i)
        rec.damage[i] = arch->damage[i];
      }
    rec.bodystate_interruptable_override = arch->bodyStateInterruptableOverride;
    if(!arch->effect.empty())
      rec.effect = arch->effect;
    rec.no_focus = arch->noFocus;
    if(!preserveProgression) {
      rec.exp      = arch->exp;
      rec.exp_next = arch->expNext;
      rec.lp       = arch->lp;
      }
    if(arch->hasAttrs || !isPlayer)
      applyAttrs(arch->attrs);
    auto setProt = [&](const char* k, Protection p) {
      if(auto it = arch->protections.find(k); it != arch->protections.end())
        rec.protection[p] = it->second;
      };
    setProt("barrier", PROT_BARRIER);
    setProt("blunt",   PROT_BLUNT);
    setProt("edge",    PROT_EDGE);
    setProt("fire",    PROT_FIRE);
    setProt("fly",     PROT_FLY);
    setProt("magic",   PROT_MAGIC);
    setProt("point",   PROT_POINT);
    setProt("fall",    PROT_FALL);
    if(arch->hasHitChance) {
      for(size_t i = 0; i < 4; ++i)
        rec.hitchance[i + 1] = arch->hitChance[i];
      }
    for(const auto& [idx, val] : arch->aivar) {
      if(idx >= 0 && size_t(idx) < std::size(rec.aivar))
        rec.aivar[size_t(idx)] = val;
      }
    }
  if(!preserveProgression && isPlayer && registry != nullptr && registry->hasCustomRules()) {
    if(registry->rules().hasStartAttrs || arch == nullptr || !arch->hasAttrs)
      applyAttrs(registry->rules().startAttrs);
    }
  }

std::shared_ptr<NpcRecord> ModGameRules::makeDefaultNpcRecord(size_t instance) const {
  auto rec = std::make_shared<NpcInstance>();
  const bool isPlayer = isPlayerInstanceId(instance);
  rec->setRecordIdentity((instance == size_t(-1)) ? 0u : uint32_t(instance));
  rec->id                           = int32_t(instance);
  rec->name[0]                      = isPlayer ? "Hero" : "Adventurer";
  rec->guild                        = 1;
  rec->level                        = (isPlayer && registry != nullptr && registry->rules().progression.allowLevelZero) ? 0 : 1;
  rec->attribute[ATR_HITPOINTS]     = 100;
  rec->attribute[ATR_HITPOINTSMAX]  = 100;
  rec->attribute[ATR_MANA]          = 50;
  rec->attribute[ATR_MANAMAX]       = 50;
  rec->attribute[ATR_STRENGTH]      = 15;
  rec->attribute[ATR_DEXTERITY]     = 15;
  rec->attribute[ATR_REGENERATEHP]  = 0;
  rec->attribute[ATR_REGENERATEMANA]= 0;
  rec->damage_type                  = 2;
  rec->senses                       = 1 | 2 | 4; // SEE | HEAR | SMELL
  rec->senses_range                 = 2000;

  if(registry != nullptr)
    applyArchetypeRecordFields(*rec, instance, resolveNpcArchetype(instance), false);
  return rec;
  }

size_t ModGameRules::findSymbolIndex(std::string_view name) {
  HotPath::slow("GameRules::findSymbolIndex");
  if(name.empty())
    return size_t(-1);
  if(registry != nullptr) {
    if(const auto* npc = registry->findNpcBySymbolOrId(name); npc != nullptr && npc->runtimeId != 0)
      return size_t(npc->runtimeId);
    if(const auto* item = registry->findItemBySymbolOrId(name); item != nullptr && item->runtimeId != 0)
      return size_t(item->runtimeId);
    }
  const std::string key = normalizeSymbol(name);
  if(auto it = symbolToId.find(key); it != symbolToId.end())
    return it->second;
  if(storyProgramRunner && storyProgramRunner->isLoaded()) {
    if(const auto id = storyProgramRunner->symbolIndex(name); id && *id >= 0)
      return size_t(*id);
    }
  return size_t(-1);
  }

std::optional<size_t> ModGameRules::findNpcInstance(std::string_view name) {
  if(name.empty())
    return std::nullopt;
  if(registry != nullptr) {
    if(const auto* arch = registry->findNpcBySymbolOrId(name); arch != nullptr && !arch->disabled && arch->runtimeId > 0)
      return size_t(arch->runtimeId);
    }
  if(storyProgramRunner && storyProgramRunner->isLoaded()) {
    if(const auto kind = storyProgramRunner->symbolKind(name); kind && *kind == StorySymbolKind::Npc) {
      if(const auto idx = storyProgramRunner->symbolIndex(name); idx && *idx > 0)
        return size_t(*idx);
      }
    }
  if(const size_t id = findSymbolIndex(name); id != size_t(-1) && isNpcInstance(id))
    return id;
  return std::nullopt;
  }

std::optional<size_t> ModGameRules::findItemInstance(std::string_view name) {
  if(name.empty())
    return std::nullopt;
  if(registry != nullptr) {
    if(const auto* arch = registry->findItemBySymbolOrId(name); arch != nullptr && !arch->disabled && arch->runtimeId > 0)
      return size_t(arch->runtimeId);
    }
  if(storyProgramRunner && storyProgramRunner->isLoaded()) {
    if(registry != nullptr && registry->isItemDisabled(name))
      return std::nullopt;
    if(const auto kind = storyProgramRunner->symbolKind(name); kind && *kind == StorySymbolKind::Item) {
      if(const auto idx = storyProgramRunner->symbolIndex(name); idx && *idx > 0)
        return size_t(*idx);
      }
    }
  return std::nullopt;
  }

std::optional<int32_t> ModGameRules::intConstant(std::string_view name) const {
  HotPath::slow("GameRules::intConstant");
  if(storyProgramRunner && storyProgramRunner->isLoaded()) {
    if(const auto c = storyProgramRunner->intConstant(name))
      return c;
    if(const auto v = storyProgramRunner->globalInt(name))
      return v;
    }
  return std::nullopt;
  }

const OwnSymbols* ModGameRules::ownSymbols() const {
  return (storyProgramRunner && storyProgramRunner->isLoaded()) ? &storyProgramRunner->ownSymbols() : nullptr;
  }

Npc* ModGameRules::directorNpc(std::string_view name) {
  if(storyProgramRunner && storyProgramRunner->isLoaded())
    return storyProgramRunner->directorNpc(name);
  return nullptr;
  }

void ModGameRules::skipImportantInfos(Npc& npc, Npc& player) {
  if(storyProgramRunner && storyProgramRunner->isLoaded())
    storyProgramRunner->skipImportantInfos(npc, player);
  }

std::string_view ModGameRules::symbolName(size_t id) {
  HotPath::slow("GameRules::symbolName");
  if(id == size_t(-1))
    return {};
  if(registry != nullptr) {
    if(id >= ContentRegistry::ModNpcIdBase) {
      if(const auto* npc = registry->findNpcByRuntimeId(uint32_t(id)))
        return npc->id;
      }
    else if(id >= ContentRegistry::ModItemIdBase) {
      if(const auto* item = registry->findItemByRuntimeId(uint32_t(id)))
        return item->id;
      }
    }
  if(const auto* st = routineTable.findAiState(ScriptFn(id)); st != nullptr && !st->mname.empty())
    return st->mname;
  if(const std::string_view combatName = RpgCombatFsmRuntime::phaseName(ScriptFn(id)); !combatName.empty())
    return combatName;
  if(const std::string_view percName = RpgPerceptionRuntime::functionName(ScriptFn(id)); !percName.empty())
    return percName;
  if(storyProgramRunner && storyProgramRunner->isLoaded()) {
    if(const std::string_view sym = storyProgramRunner->symbolName(uint32_t(id)); !sym.empty())
      return sym;
    }
  if(registry != nullptr) {
    if(const auto* npc = registry->findNpcByRuntimeId(uint32_t(id)))
      return npc->id;
    if(const auto* item = registry->findItemByRuntimeId(uint32_t(id)))
      return item->id;
    }
  if(auto it = idToSymbol.find(id); it != idToSymbol.end())
    return it->second;
  return {};
  }

ScriptFn ModGameRules::findFunction(std::string_view name) {
  HotPath::slow("GameRules::findFunction");
  if(ScriptFn fn = routineTable.findPhaseFunction(name); fn.isValid())
    return fn;
  if(storyProgramRunner && storyProgramRunner->isLoaded()) {
    if(const auto id = storyProgramRunner->scriptFunctionId(name))
      return ScriptFn(*id);
    }
  if(ScriptFn fn = RpgCombatFsmRuntime::findFunction(name); fn.isValid())
    return fn;
  if(ScriptFn fn = RpgPerceptionRuntime::findFunction(name); fn.isValid())
    return fn;
  return {};
  }

int32_t ModGameRules::intSymbol(std::string_view name, int32_t fallback) {
  HotPath::slow("GameRules::intSymbol");
  if(storyProgramRunner && storyProgramRunner->isLoaded()) {
    if(const auto v = storyProgramRunner->globalInt(name))
      return *v;
    if(const auto c = storyProgramRunner->intConstant(name))
      return *c;
    }
  if(auto* br = symbolBridge()) {
    if(auto v = br->getInt(name); v.has_value())
      return *v;
    }
  return fallback;
  }

std::string_view ModGameRules::stringSymbol(std::string_view name) {
  HotPath::slow("GameRules::stringSymbol");
  static constexpr char kEmptyString[] = "";
  const std::string upper = normalizeSymbol(name);
  if(removedStringKeys.contains(upper))
    return std::string_view(kEmptyString, 0);
  if(const auto it = patchedUiStringKeys.find(upper); it != patchedUiStringKeys.end()) {
    if(registry != nullptr) {
      if(const auto* entry = registry->findString(it->second))
        return entry->disabled ? std::string_view(kEmptyString, 0) : storyRuntime.resolveString(it->second);
      }
    }
  if(storyProgramRunner && storyProgramRunner->isLoaded()) {
    if(const auto s = storyProgramRunner->stringSymbol(name); !s.empty())
      return s;
    }
  return storyRuntime.resolveString(name);
  }

bool ModGameRules::isNpcInstance(size_t id) {
  if(id == kPlayerSymbolId)
    return true;
  return resolveNpcArchetype(id) != nullptr;
  }

auto ModGameRules::npcRecord(size_t id) -> std::shared_ptr<NpcRecord> {
  if(id == size_t(-1))
    return nullptr;
  for(const auto& [recPtr, ownerPtr] : npcOwners) {
    if(ownerPtr != nullptr && ownerPtr->instanceSymbol() == id)
      return ownerPtr->handlePtr();
    }
  return makeDefaultNpcRecord(id);
  }

size_t ModGameRules::goldItemId() const {
  return cachedGoldItemId;
  }

std::string_view ModGameRules::currencyName() const {
  const size_t gid = goldItemId();
  if(registry == nullptr || gid == size_t(-1))
    return {};
  const auto* item = registry->findItemByRuntimeId(uint32_t(gid));
  if(item == nullptr)
    return {};
  if(item->record.name.empty())
    return item->id;
  return item->record.name;
  }

uint32_t ModGameRules::lockPickId() const {
  if(registry != nullptr && !registry->rules().transfer.defaultLockpickItem.empty()) {
    if(auto id = registry->runtimeIdOfItem(registry->rules().transfer.defaultLockpickItem))
      return *id;
    }
  return 0;
  }

auto ModGameRules::createNpc(Npc& owner, size_t instance, std::string_view waypoint, uint32_t& kind)
    -> std::shared_ptr<NpcRecord> {
  auto rec = makeDefaultNpcRecord(instance);
  if(!waypoint.empty())
    rec->wp = std::string(waypoint);
  kind = (instance == size_t(-1)) ? 0u : uint32_t(instance);
  auto* inst = static_cast<NpcInstance*>(rec.get());
  inst->setRecordIdentity(kind);
  inst->user_ptr = &owner;
  npcOwners[rec.get()] = &owner;
  bindNpc(rec);
  return rec;
  }

uint32_t ModGameRules::initializeInstanceNpc(const std::shared_ptr<NpcRecord>& rec, size_t instance) {
  const uint32_t kind = (instance == size_t(-1)) ? 0u : uint32_t(instance);
  if(registry == nullptr || !rec)
    return kind;
  Npc* npc = findNpc(rec.get());
  if(npc == nullptr)
    return kind;

  const bool isPlayer = isPlayerInstanceId(instance) || npc->isPlayer();
  const NpcArchetypeDef* arch = resolveNpcArchetype(instance);
  if(arch == nullptr)
    return kind;

  auto* inst = static_cast<NpcInstance*>(rec.get());
  if(inst->symbol_index() != kind) {
    inst->setRecordIdentity(kind);
    applyArchetypeRecordFields(*rec, instance, arch, true);
    }

  const std::string& visSource = !arch->model.empty() ? arch->model : arch->skeleton;
  if(!visSource.empty()) {
    std::string vis = visSource;
    std::string ext;
    if(vis.size() > 4) {
      ext = vis.substr(vis.size() - 4);
      for(auto& c : ext) c = char(std::tolower(uint8_t(c)));
      }
    if(ext == ".glb") {
      for(auto& c : vis) c = char(std::toupper(uint8_t(c)));
      if(Resources::isSkinnedGltfVisual(vis)) {
        npc->setVisual(vis);
        npc->setVisualBody(0, 0, 0, 0, vis, "");
        npc->setAnim(Npc::Anim::Idle);
        } else {
        vis = vis.substr(0, vis.size() - 4) + ".3DS";
        npc->setVisualBody(0, 0, 0, 0, vis, "");
        }
      }
    else if(ext == ".3ds" || ext == ".mrm") {
      npc->setVisualBody(0, 0, 0, 0, vis, "");
      } else {
      npc->setVisual(vis);
      }
    }
  if(arch->visual.hasVisual) {
    if(!arch->visual.bodyMesh.empty() || !arch->visual.headMesh.empty()) {
      npc->setVisualBody(arch->visual.headTex, arch->visual.teethTex,
                         arch->visual.bodyTex, arch->visual.bodyTexColor,
                         arch->visual.bodyMesh, arch->visual.headMesh);
      }
    if(arch->visual.hasScale)
      npc->setScale(arch->visual.scale.x, arch->visual.scale.y, arch->visual.scale.z);
    if(arch->visual.fatness != 0.f)
      npc->setFatness(arch->visual.fatness);
    for(const auto& ov : arch->visual.overlays)
      npc->addOverlay(ov, 0);
    }

  for(const auto& [talentIdx, skillLvl] : arch->talents) {
    if(talentIdx >= 0 && talentIdx < TALENT_MAX_G2)
      npc->setTalentSkill(Talent(talentIdx), skillLvl);
    }

  if(arch->hasHitChance && isHumanGuild(arch->guild)) {
    auto applyWeaponOverlay = [&](Talent t, int32_t pct, const char* t1, const char* t2) {
      if(arch->talents.contains(int32_t(t)))
        return;
      if(pct >= 60)      npc->addOverlay(t2, 0);
      else if(pct >= 30) npc->addOverlay(t1, 0);
      };
    applyWeaponOverlay(TALENT_1H,       arch->hitChance[0], "HUMANS_1HST1.MDS", "HUMANS_1HST2.MDS");
    applyWeaponOverlay(TALENT_2H,       arch->hitChance[1], "HUMANS_2HST1.MDS", "HUMANS_2HST2.MDS");
    applyWeaponOverlay(TALENT_BOW,      arch->hitChance[2], "HUMANS_BOWT1.MDS", "HUMANS_BOWT2.MDS");
    applyWeaponOverlay(TALENT_CROSSBOW, arch->hitChance[3], "HUMANS_CBOWT1.MDS", "HUMANS_CBOWT2.MDS");
    }

  for(const auto& itemId : arch->equipment) {
    if(auto rtId = registry->runtimeIdOfItem(itemId)) {
      if(npc->itemCount(*rtId) == 0)
        npc->addItem(*rtId, 1);
      npc->useItem(*rtId, Item::NSLOT, true);
      }
    }
  for(const auto& entry : arch->inventory) {
    if(entry.count == 0)
      continue;
    if(auto rtId = registry->runtimeIdOfItem(entry.itemId))
      npc->addItem(*rtId, entry.count);
    }
  if(arch->ambientInv && !npcInventoryReplacedIds.contains(arch->id) &&
     registry->rules().ambientInv.randomBound > 0) {
    const auto& amb = registry->rules().ambientInv;
    const uint32_t roll = rand(uint32_t(amb.randomBound), npc);
    const auto gIt = amb.guilds.find(rec->guild);
    const auto& rolls = (gIt != amb.guilds.end()) ? gIt->second : amb.fallback;
    if(roll < rolls.size()) {
      for(const auto& entry : rolls[roll]) {
        if(entry.count == 0)
          continue;
        if(auto rtId = registry->runtimeIdOfItem(entry.itemId))
          npc->addItem(*rtId, entry.count);
        }
      }
    }
  if(arch->fistMode)
    npc->setToFistMode();
  if(!arch->fightModeWeapon.empty()) {
    if(auto rtId = registry->runtimeIdOfItem(arch->fightModeWeapon))
      npc->setToFightMode(*rtId);
    }
  if(arch->attitude.has_value())
    npc->setAttitude(Attitude(*arch->attitude));
  if(arch->tempAttitude.has_value())
    npc->setTempAttitude(Attitude(*arch->tempAttitude));
  if(!isPlayer) {
    if(!arch->dailyRoutine.empty()) {
      if(const ScriptFn rtnId = routineTable.findRoutineId(arch->dailyRoutine); rtnId.isValid()) {
        rec->daily_routine = int32_t(rtnId.ptr);
        routineTable.applyRoutineToNpc(npc->world(), *npc, rtnId);
        } else {
        routineTable.applyNpcInitialRoutine(npc->world(), *npc, arch->id, arch->routine);
        }
      } else {
      routineTable.applyNpcInitialRoutine(npc->world(), *npc, arch->id, arch->routine);
      }
    if(!arch->startAiState.empty()) {
      if(const ScriptFn stInit = routineTable.findStateInit(arch->startAiState); stInit.isValid())
        rec->start_aistate = int32_t(stInit.ptr);
      }
    }
  return kind;
  }

auto ModGameRules::loadNpc(Serialize& fin, Npc* owner, uint32_t& kind) -> std::shared_ptr<NpcRecord> {
  auto rec = std::make_shared<NpcInstance>();
  uint32_t symbol = 0;
  fin.read(symbol);
  const uint32_t originalSymbol = symbol;
  if(config.remapSavedNpcId)
    symbol = config.remapSavedNpcId(originalSymbol);
  kind = symbol;
  rec->setRecordIdentity(kind);
  fin.readNpc(*rec);
  if(owner != nullptr) {
    rec->user_ptr = owner;
    npcOwners[rec.get()] = owner;
    }
  bindNpc(rec);
  return rec;
  }

void ModGameRules::bindNpc(const std::shared_ptr<NpcRecord>& rec) {
  if(!storyProgramRunner || !storyProgramRunner->isLoaded() || !rec)
    return;
  auto inst = std::static_pointer_cast<NpcInstance>(rec);
  if(auto* alias = storyProgramRunner->ownedInstance(inst->symbol_index()))
    *alias = std::move(inst);
  }

auto ModGameRules::copyNpc(const std::shared_ptr<NpcRecord>& npc) -> std::shared_ptr<NpcRecord> {
  if(!npc)
    return nullptr;
  auto copy = std::make_shared<NpcInstance>();
  static_cast<NpcRecord&>(*copy) = *npc;
  copy->setRecordIdentity(static_cast<const NpcInstance*>(npc.get())->symbol_index());
  return copy;
  }

void ModGameRules::restoreNpc(const std::shared_ptr<NpcRecord>& dst, const std::shared_ptr<NpcRecord>& src, Npc& owner) {
  if(dst && src) {
    *dst = *src;
    static_cast<NpcInstance*>(dst.get())->user_ptr = &owner;
    npcOwners[dst.get()] = &owner;
    }
  }

void ModGameRules::detachNpc(const std::shared_ptr<NpcRecord>& npc, Npc& owner) {
  if(npc) {
    auto* inst = static_cast<NpcInstance*>(npc.get());
    if(inst->user_ptr == &owner)
      inst->user_ptr = nullptr;
    auto it = npcOwners.find(npc.get());
    if(it != npcOwners.end() && it->second == &owner)
      npcOwners.erase(it);
    }
  for(auto it = namedNpcs.begin(); it != namedNpcs.end(); ) {
    if(it->second == &owner)
      it = namedNpcs.erase(it);
    else
      ++it;
    }
  }

Npc* ModGameRules::findNpc(NpcRecord* npc) {
  if(npc == nullptr)
    return nullptr;
  // Fast O(1) path: user_ptr is kept synchronized with npcOwners in createNpc/loadNpc/restoreNpc/detachNpc.
  if(auto* inst = static_cast<NpcInstance*>(npc); inst->user_ptr != nullptr)
    return static_cast<Npc*>(inst->user_ptr);
  auto it = npcOwners.find(npc);
  if(it != npcOwners.end())
    return it->second;
  return nullptr;
  }

auto ModGameRules::createItem(Item& owner, size_t instance, uint32_t& kind) -> std::shared_ptr<ItemRecord> {
  kind = (instance == size_t(-1)) ? 0u : uint32_t(instance);
  auto rec = createItem(instance);
  static_cast<ItemInstance*>(rec.get())->user_ptr = &owner;
  return rec;
  }

auto ModGameRules::createItem(size_t instance) -> std::shared_ptr<ItemRecord> {
  auto rec = std::make_shared<ItemInstance>();
  if(registry != nullptr && instance != size_t(-1)) {
    if(const auto* arch = registry->findItemByRuntimeId(uint32_t(instance))) {
      static_cast<ItemRecord&>(*rec) = arch->record;
      auto resolveCallbackSym = [this](std::string_view fnName) -> int32_t {
        if(fnName.empty())
          return 0;
        const size_t idx = findSymbolIndex(fnName);
        return (idx != size_t(-1) && idx > 0) ? int32_t(idx) : 1;
        };
      for(size_t i = 0; i < arch->onStateNames.size(); ++i) {
        if(rec->on_state[i] == 0 && !arch->onStateNames[i].empty())
          rec->on_state[i] = resolveCallbackSym(arch->onStateNames[i]);
        }
      if(rec->on_equip == 0 && !arch->effects.onEquipScript.empty())
        rec->on_equip = resolveCallbackSym(arch->effects.onEquipScript);
      if(rec->on_unequip == 0 && !arch->effects.onUnequipScript.empty())
        rec->on_unequip = resolveCallbackSym(arch->effects.onUnequipScript);
      }
    }
  rec->setRecordIdentity((instance == size_t(-1)) ? 0u : uint32_t(instance));
  return rec;
  }

auto ModGameRules::loadItem(Serialize& fin, Item& owner, uint32_t& kind) -> std::shared_ptr<ItemRecord> {
  uint32_t symbol = 0;
  fin.read(symbol);
  const uint32_t originalSymbol = symbol;
  if(config.remapSavedItemId)
    symbol = config.remapSavedItemId(originalSymbol);
  if(isItemDisabledOrRemoved(symbol)) {
    ItemRecord scratch{};
    fin.readItem(scratch);
    kind = uint32_t(-1);
    return std::make_shared<ItemInstance>();
    }
  kind = symbol;
  auto rec = createItem(symbol);
  fin.readItem(*rec);
  static_cast<ItemInstance*>(rec.get())->user_ptr = &owner;
  return rec;
  }

void ModGameRules::attachItem(const std::shared_ptr<ItemRecord>& rec, Item& owner) {
  if(rec)
    static_cast<ItemInstance*>(rec.get())->user_ptr = &owner;
  }

void ModGameRules::setInstanceNPC(std::string_view name, Npc& npc) {
  namedNpcs[normalizeSymbol(name)] = &npc;
  if(storyProgramRunner && storyProgramRunner->isLoaded())
    storyProgramRunner->setActor(name, &npc);
  }

void ModGameRules::setInstanceItem(Npc& holder, size_t itemId) {
  if(storyProgramRunner && storyProgramRunner->isLoaded())
    storyProgramRunner->setItemSlot(holder.getItem(uint32_t(itemId)));
  }

const AiState& ModGameRules::aiState(ScriptFn id) {
  if(const auto* st = routineTable.findAiState(id))
    return *st;
  if(const auto* st = RpgCombatFsmRuntime::aiState(id))
    return *st;
  if(storyProgramRunner && storyProgramRunner->isLoaded() && id.isValid()) {
    if(auto it = stockCombatStates.find(id.ptr); it != stockCombatStates.end())
      return it->second;
    HotPath::Event event; // once per state, the result is kept
    if(const std::string_view sym = storyProgramRunner->symbolName(uint32_t(id.ptr)); !sym.empty()) {
      if(const ScriptFn cfn = RpgCombatFsmRuntime::findFunction(sym); cfn.isValid()) {
        if(const auto* st = RpgCombatFsmRuntime::aiState(cfn)) {
          AiState mapped = *st;
          mapped.funcIni = id.ptr;
          const std::string loopName = std::string(sym) + "_LOOP";
          const std::string endName  = std::string(sym) + "_END";
          if(const auto lid = storyProgramRunner->scriptFunctionId(loopName); lid && *lid > 0)
            mapped.funcLoop = size_t(*lid);
          if(const auto eid = storyProgramRunner->scriptFunctionId(endName); eid && *eid > 0)
            mapped.funcEnd = size_t(*eid);
          return stockCombatStates.emplace(id.ptr, std::move(mapped)).first->second;
          }
        }
      }
    }
  return emptyState;
  }

void ModGameRules::invokeState(const std::shared_ptr<NpcRecord>& actor, const std::shared_ptr<NpcRecord>& other,
                               const char* name) {
  HotPath::Event event;
  if(name == nullptr || *name == '\0')
    return;
  const ScriptFn fn = findFunction(name);
  if(fn.isValid())
    invokeState(findNpc(actor.get()), findNpc(other.get()), nullptr, fn);
  }

int ModGameRules::invokeState(Npc* npc, Npc* other, Npc* victim, ScriptFn fn) {
  HotPath::Event event;
  if(npc == nullptr || !fn.isValid())
    return 0;

  World& world = npc->world();
  auto makeCombatCtx = [&]() noexcept {
    return RpgCombatFsmRuntime::CallContext{symbolBridge(), other, victim, world.player()};
    };

  if(int res = 0;
     routineTable.tryRunPhase(world, *npc, fn, routineCbTemplate,
                              RpgRoutineRuntime::CallContext{other, victim, world.player(), nullptr, nullptr}, res))
    return res;

  if(routineTable.applyRoutineToNpc(world, *npc, fn))
    return 0;

  if(RpgCombatFsmRuntime::isCombatStateFn(fn)) {
    if(fn == cachedFnZsTalk && storyProgramRunner && storyProgramRunner->isLoaded())
      storyProgramRunner->assignAmbientInfos(npc->handlePtr());
    int res = 0;
    RpgCombatFsmRuntime::dispatch(world, *npc, fn, res, combatCbTemplate, makeCombatCtx());
    return res;
    }

  auto dispatchPerceptionFn = [&](RpgPerceptionRuntime::PerceptionFn pfn) -> int {
    switch(pfn) {
      case RpgPerceptionRuntime::PerceptionFn::RestartInflate: {
        int res = 0;
        RpgCombatFsmRuntime::runTimedSpellRestart(world, *npc, RpgCombatFsmRuntime::StateKind::Inflate,
                                                  res, combatCbTemplate, makeCombatCtx());
        return res;
        }
      case RpgPerceptionRuntime::PerceptionFn::RestartSuckEnergy: {
        int res = 0;
        RpgCombatFsmRuntime::runTimedSpellRestart(world, *npc, RpgCombatFsmRuntime::StateKind::SuckEnergy,
                                                  res, combatCbTemplate, makeCombatCtx());
        return res;
        }
      case RpgPerceptionRuntime::PerceptionFn::RestartSwarm: {
        int res = 0;
        RpgCombatFsmRuntime::runTimedSpellRestart(world, *npc, RpgCombatFsmRuntime::StateKind::Swarm,
                                                  res, combatCbTemplate, makeCombatCtx());
        return res;
        }
      default:
        break;
      }
    const RpgPerceptionRuntime::CallContext pctx{symbolBridge(), int32_t(world.time().day())};
    RpgPerceptionRuntime::dispatch(world, *npc, other, victim, pfn, perceptionCbTemplate, pctx);
    return 0;
    };

  if(RpgPerceptionRuntime::isPerceptionFunction(fn))
    return dispatchPerceptionFn(RpgPerceptionRuntime::perceptionFn(fn));

  if(storyProgramRunner && storyProgramRunner->isLoaded()) {
    auto it = stockDispatchCache.find(fn.ptr);
    if(it == stockDispatchCache.end()) {
      StockDispatchTarget target{};
      if(const std::string_view sym = storyProgramRunner->symbolName(uint32_t(fn.ptr)); !sym.empty()) {
        if(const ScriptFn cfn = RpgCombatFsmRuntime::findFunction(sym); cfn.isValid()) {
          target.kind      = StockDispatchTarget::Kind::Combat;
          target.slotIndex = uint16_t(cfn.ptr - RpgCombatFsmRuntime::CombatStateIdBase);
          } else if(const ScriptFn pfn = RpgPerceptionRuntime::findFunction(sym); pfn.isValid()) {
          target.kind      = StockDispatchTarget::Kind::Perception;
          target.slotIndex = uint16_t(pfn.ptr - RpgPerceptionRuntime::PerceptionFnIdBase);
          }
        }
      it = stockDispatchCache.emplace(fn.ptr, target).first;
      }
    const StockDispatchTarget target = it->second;
    if(target.kind == StockDispatchTarget::Kind::Combat) {
      const ScriptFn cfn(RpgCombatFsmRuntime::CombatStateIdBase + size_t(target.slotIndex));
      if(cfn == cachedFnZsTalk)
        storyProgramRunner->assignAmbientInfos(npc->handlePtr());
      int res = 0;
      RpgCombatFsmRuntime::dispatch(world, *npc, cfn, res, combatCbTemplate, makeCombatCtx());
      return res;
      }
    if(target.kind == StockDispatchTarget::Kind::Perception)
      return dispatchPerceptionFn(static_cast<RpgPerceptionRuntime::PerceptionFn>(target.slotIndex));
    }

  return 0;
  }

const ActivityEvents::Record* ModGameRules::eventActivity(ScriptFn init) {
  return routineTable.eventActivity(init);
  }

void ModGameRules::runActivityGesture(Npc& npc, const ActivityEvents::Record& activity) {
  HotPath::Event event;
  auto randFn = [this](uint32_t max, const Npc* actor) { return rand(max, actor); };
  RpgRoutineRuntime::GestureCallbacks gcb;
  gcb.onPortal = [this](Npc& actor, const ActivityDefinitions::PointActivity::PortalEvent& pe, int32_t) {
    if(pe.function.empty())
      return;
    if(routineTable.findRoutineId(pe.function).isValid()) {
      exchangeNpcRoutine(actor, pe.function);
      return;
      }
    if(const ScriptFn phaseFn = routineTable.findPhaseFunction(pe.function); phaseFn.isValid()) {
      invokeState(&actor, nullptr, nullptr, phaseFn);
      return;
      }
    if(const ScriptFn combatFn = RpgCombatFsmRuntime::findFunction(pe.function); combatFn.isValid()) {
      invokeState(&actor, nullptr, nullptr, combatFn);
      return;
      }
    if(const ScriptFn percFn = RpgPerceptionRuntime::findFunction(pe.function); percFn.isValid()) {
      invokeState(&actor, nullptr, nullptr, percFn);
      return;
      }
    if(storyProgramRunner && storyProgramRunner->isLoaded()) {
      int32_t ignored = 0;
      storyProgramRunner->runProgramByName(pe.function, &actor, nullptr, ignored, nullptr);
      }
    };
  routineTable.runActivityGesture(npc, activity, randFn, gcb);
  }

bool ModGameRules::routineTimerDue(const Npc& npc, ScriptFn loop) const {
  return routineTable.routineTimerDue(npc, loop);
  }

std::optional<gtime> ModGameRules::monsterRoutineWindowEnd(const Npc& npc, ScriptFn loop, gtime now) const {
  return routineTable.monsterRoutineWindowEnd(npc, loop, now);
  }

bool ModGameRules::exchangeNpcRoutine(Npc& npc, std::string_view routineName) {
  HotPath::Event event;
  if(const ScriptFn rtnId = routineTable.findRoutineId(routineName); rtnId.isValid()) {
    npc.clearRoutine();
    routineTable.applyRoutineToNpc(npc.world(), npc, rtnId);
    return true;
    }
  if(const ScriptFn stInit = routineTable.findStateInit(routineName); stInit.isValid()) {
    npc.startState(stInit, npc.handle().wp);
    return true;
    }
  return false;
  }
void ModGameRules::invokeItem(Npc*, ScriptFn) {}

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

void ModGameRules::onUseItem(Npc& npc, Item& item) {
  HotPath::Event event;
  if(registry == nullptr)
    return;
  const auto* arch = registry->findItemByRuntimeId(uint32_t(item.clsId()));
  if(arch == nullptr)
    return;
  const bool externalHook    = (modHostPtr != nullptr && modHostPtr->hasExternalItemUseEffectHook(arch->id));
  const bool patchedUse      = hasPatchedItemUseEffects(*registry, arch->id);
  const bool suppressBaseLua = patchedUse && !externalHook;
  if(suppressBaseLua) {
    ItemArchetype patched = *arch;
    patched.effects.onUseScript.clear();
    auto env = makeEffectEnv(npc.world());
    env.modHost = nullptr;
    itemRuntime.executeUse(npc, item, patched, env);
    return;
    }
  itemRuntime.executeUse(npc, item, *arch, makeEffectEnv(npc.world()));
  }

void ModGameRules::onEquipItem(Npc& npc, Item& item, bool equip) {
  HotPath::Event event;
  if(registry == nullptr)
    return;
  const auto* arch = registry->findItemByRuntimeId(uint32_t(item.clsId()));
  if(arch == nullptr)
    return;
  itemRuntime.executeEquipChange(npc, item, *arch, equip, makeEffectEnv(npc.world()));
  }
int ModGameRules::invokeCond(Npc& npc, std::string_view func) {
  HotPath::Event event;
  if(mobsiCondFn) {
    if(const auto overridden = mobsiCondFn(npc, func))
      return *overridden;
    }
  if(storyProgramRunner && storyProgramRunner->isLoaded() && !func.empty()) {
    int32_t result = 1;
    bool    failed = false;
    if(storyProgramRunner->runProgramByName(func, &npc, nullptr, result, &failed) && !failed)
      return result;
    }
  return 1;
  }
void ModGameRules::invokePickLock(Npc& npc, int success, int brokenOpen) {
  HotPath::Event event;
  const auto& rules = (registry != nullptr) ? registry->rules() : defaultRules;
  const auto& ps    = rules.picklockSounds;
  std::string_view sound = ps.move;
  std::string_view msgKey = "PRINT_PICKLOCK_FAILURE";
  std::string_view fallback = "That didn't work";
  if(success != 0 && brokenOpen != 0) {
    sound = ps.unlock;
    msgKey = "PRINT_PICKLOCK_UNLOCK";
    fallback = "Lock opened";
    } else if(success != 0) {
    sound = ps.success;
    msgKey = "PRINT_PICKLOCK_SUCCESS";
    fallback = "Good";
    } else if(brokenOpen != 0) {
    sound = ps.broken;
    msgKey = "PRINT_PICKLOCK_BROKEN";
    fallback = "Lockpick broken";
    }
  if(!sound.empty())
    npc.emitSoundEffect(sound, 2500.f, true);
  GameHost::inst().emitPrint(uiText(msgKey, fallback));
  if(!success && brokenOpen) {
    if(rand(100, &npc) <= 25)
      npc.world().sendPassivePerc(npc, npc, npc, PERC_ASSESSQUIETSOUND);
    }
  }
void ModGameRules::invokeRefreshAtInsert(Npc& npc) {
  HotPath::Event event;
  auto& record = npc.handle();
  if(record.attribute[ATR_HITPOINTS] <= 0)
    return;
  const size_t heroSym = findSymbolIndex(config.playerArchetype);
  Npc* hero = (heroSym != size_t(-1)) ? npc.world().findNpcByInstance(heroSym) : npc.world().player();
  if(storyProgramRunner && storyProgramRunner->isLoaded())
    storyProgramRunner->setActor("B_REFRESHATINSERT.HER", hero);
  if(&npc == hero || npc.isPlayer() || !isHumanGuild(uint32_t(record.guild)))
    return;
  record.attribute[ATR_HITPOINTS] = record.attribute[ATR_HITPOINTSMAX];
  if(npc.currentMeleeWeapon() != nullptr || npc.currentRangedWeapon() != nullptr)
    return;
  // G2 guild list: GIL_PAL(1), GIL_MIL(2), GIL_NOV(5), GIL_SLD(7), GIL_BAU(8)
  switch(record.guild) {
    case 1:
    case 2:
    case 5:
    case 7:
    case 8: {
      const size_t clubId = findSymbolIndex("ITMW_1H_BAU_MACE");
      if(clubId != size_t(-1))
        npc.addItem(clubId, 1);
      break;
      }
    default:
      break;
    }
  }
void ModGameRules::invokeWorldTrigger(std::string_view fn) {
  HotPath::Event event;
  if(worldTriggerHandledFn && worldTriggerHandledFn(fn))
    return;
  if(worldTriggerFn)
    worldTriggerFn(fn);
  if(storyProgramRunner && storyProgramRunner->isLoaded() && !fn.empty()) {
    if(storyProgramRunner->program(fn) != nullptr) {
      int32_t result = 0;
      bool    failed = false;
      World*  wrld   = storyProgramRunner->activeWorld();
      Npc*    hero   = wrld != nullptr ? wrld->player() : nullptr;
      storyProgramRunner->runProgramByName(fn, hero, nullptr, result, &failed);
      }
    }
  }

void ModGameRules::useInteractive(const std::shared_ptr<NpcRecord>& actor, std::string_view func) {
  HotPath::Event event;
  if(func.empty())
    return;
  Npc* npc = findNpc(actor.get());
  if(mobsiUseFn && npc != nullptr && mobsiUseFn(*npc, func))
    return;
  if(storyProgramRunner && storyProgramRunner->isLoaded()) {
    int32_t result = 0;
    bool    failed = false;
    storyProgramRunner->runProgramByName(func, npc, nullptr, result, &failed);
    }
  }

ScriptFn ModGameRules::playerPercAssessMagic() { return findFunction("B_ASSESSMAGIC"); }
const PerDist& ModGameRules::percRanges() const { return perRanges; }

Attitude ModGameRules::personAttitude(const Npc& a, const Npc& b) const {
  return guildTable.personAttitude(a, b);
  }

Attitude ModGameRules::guildAttitude(const Npc& a, const Npc& b) const {
  return guildTable.guildAttitude(a, b);
  }

bool ModGameRules::isFriendlyFire(const Npc& src, const Npc& dst) const {
  return guildTable.isFriendlyFire(src, dst);
  }

bool ModGameRules::isGuildWolf(uint32_t guild) const {
  if(guildTable.isGuildWolf(guild))
    return true;
  return guild < wolfGuildMask.size() && wolfGuildMask.test(guild);
  }

bool ModGameRules::isHumanGuild(uint32_t guild) const {
  return guildTraits().has(int64_t(guild), GuildTraits::Human);
  }

bool ModGameRules::isBanditGuild(uint32_t guild) const {
  if(guildTable.isBanditGuild(guild))
    return true;
  return guild < banditGuildMask.size() && banditGuildMask.test(guild);
  }

std::string_view ModGameRules::guildName(uint32_t guild) const {
  if(const std::string_view disp = guildTable.guildDisplayName(guild); !disp.empty())
    return disp;
  if(registry != nullptr) {
    const std::string_view facId = guildTable.guildFaction(guild);
    if(!facId.empty()) {
      if(const auto* fac = registry->findFaction(facId)) {
        if(!fac->name.empty())
          return fac->name;
        }
      return facId;
      }
    for(const auto& [id, arch] : registry->npcs()) {
      if(arch.disabled || arch.guild != guild || arch.faction.empty())
        continue;
      if(const auto* fac = registry->findFaction(arch.faction)) {
        if(!fac->name.empty())
          return fac->name;
        }
      return arch.faction;
      }
    }
  return {};
  }

DamageValue ModGameRules::damageValue(Npc& src, Npc& other, const Bullet* bullet, bool isSpell,
                                      const Damage& spellDamage, CollideMask mask, int critRoll) {
  return damageValueWithSpell(src, other, bullet, isSpell, spellDamage, mask, critRoll, -1);
  }

DamageValue ModGameRules::damageValueWithSpell(Npc& src, Npc& other, const Bullet* bullet, bool isSpell,
                                               const Damage& spellDamage, CollideMask mask, int critRoll, int32_t spellId) {
  const RulesDef& activeRules = (registry != nullptr) ? registry->rules() : defaultRules;
  auto randFn = [this](uint32_t max, const Npc* actor) {
    return const_cast<ModGameRules*>(this)->rand(max, actor);
    };
  HotPath::Event event; // a hit
  const std::string_view srcSym = symbolName(src.instanceSymbol());
  const std::string_view dstSym = symbolName(other.instanceSymbol());
  return RpgDamageCalculator::damageValue(
    activeRules, guildTraits(), randFn, src, other, bullet, isSpell, spellDamage,
    mask, critRoll, spellId, combatFormulaFn, srcSym, dstSym,
    Bench::isActive(), [](const char* msg) { Bench::note(msg); });
  }

float ModGameRules::meleeMultiplier(float speedCmS, float typicalCmS, float bladeFraction, float surfaceAngleDeg, size_t targetIndex) {
  const RulesDef& activeRules = (registry != nullptr) ? registry->rules() : defaultRules;
  return RpgDamageCalculator::meleeMultiplier(activeRules, speedCmS, typicalCmS, bladeFraction, surfaceAngleDeg, targetIndex);
  }

DamageValue ModGameRules::damageFall(Npc& npc, float speed) {
  const RulesDef& activeRules = (registry != nullptr) ? registry->rules() : defaultRules;
  return RpgDamageCalculator::damageFall(activeRules, guildTable.guildValuesPtr().get(), DynamicWorld::gravity, npc, speed);
  }

int32_t ModGameRules::vanillaChance(int32_t hitChance, float distance) {
  const RulesDef& activeRules = (registry != nullptr) ? registry->rules() : defaultRules;
  return RpgDamageCalculator::vanillaChance(activeRules, hitChance, distance);
  }

Damage ModGameRules::rangeDamageValue(Npc& npc) {
  const RulesDef& activeRules = (registry != nullptr) ? registry->rules() : defaultRules;
  return RpgDamageCalculator::rangeDamageValue(activeRules, npc);
  }

int32_t ModGameRules::damageTypeMask(Npc& npc) {
  const RulesDef& activeRules = (registry != nullptr) ? registry->rules() : defaultRules;
  if(activeRules.combatFormula.mode == "gothic2")
    return RpgDamageCalculator::damageTypeMask(npc);
  if(auto w = npc.inventory().activeWeapon())
    return w->handle().damage_type;
  return 1 << PROT_EDGE;
  }

const FightTactic& ModGameRules::fightAi(size_t tactic) {
  (void)defaultTactic;
  return GameHost::inst().fightAi(tactic);
  }

float ModGameRules::attackFinishDistance() {
  return (registry != nullptr && registry->hasCustomRules())
           ? registry->rules().combatFormula.attackFinishDistance
           : 160.f;
  }

const SpellRecord& ModGameRules::spellDesc(int32_t spellId) {
  return spellRuntime.spellDesc(spellId, registry);
  }
const VisualFx* ModGameRules::spellVfx(int32_t spellId) {
  return SpellRuntime::spellVfx(spellId, registry);
  }
PhysicalSpell ModGameRules::physicalSpell(int32_t spellId) const {
  return SpellRuntime::physicalSpell(spellId, registry);
  }
std::string_view ModGameRules::spellTag(int32_t spellId) const {
  if(registry != nullptr) {
    if(const auto* def = registry->findSpellByRuntimeId(spellId)) {
      if(!def->vfx.empty()) {
        std::string_view tag = def->vfx;
        if(tag.size() > 8) {
          constexpr std::string_view kPrefix = "spellfx_";
          bool matchesPrefix = true;
          for(size_t i = 0; i < kPrefix.size(); ++i) {
            if(GothicText::asciiLower(tag[i]) != kPrefix[i]) {
              matchesPrefix = false;
              break;
              }
            }
          if(matchesPrefix)
            tag.remove_prefix(kPrefix.size());
          }
        return tag;
        }
      return def->id;
      }
    }
  return {};
  }
int32_t ModGameRules::directRuneManaCost(int32_t spellId) {
  return SpellRuntime::directRuneManaCost(spellId, registry, modHostPtr);
  }
int ModGameRules::invokeMana(Npc& npc, Npc* target, int mana) {
  if(npc.inTransit())
    return SPL_SENDSTOP;
  const int32_t before=npc.attribute(ATR_MANA);
  const auto status=SpellRuntime::evaluateMana(npc, target, mana, false, makeEffectEnv(npc.world()));
  if(npc.isPlayer() && status==SPL_SENDCAST && registry && npc.activeWeapon()) {
    const auto* def=registry->findSpellByRuntimeId(npc.activeWeapon()->spellId());
    if(def && def->effectKind=="teleport" && !def->teleportWaypoint.empty())
      if(const auto* to=npc.world().findPoint(def->teleportWaypoint,true))
        npc.world().prepareTeleport(*to,before-npc.attribute(ATR_MANA));
    }
  return status;
  }
int ModGameRules::invokeManaRelease(Npc& npc, Npc* target, int mana) {
  return SpellRuntime::evaluateMana(npc, target, mana, true, makeEffectEnv(npc.world()));
  }
void ModGameRules::invokeSpell(Npc& npc, Npc* target, Item& item) {
  if(!npc.inTransit())
    SpellRuntime::executeCast(npc, target, item, makeEffectEnv(npc.world()));
  }
CollideMask ModGameRules::canNpcCollideWithSpell(Npc& npc, Npc* shooter, int32_t spellId) {
  return SpellRuntime::canNpcCollideWithSpell(npc, shooter, spellId, registry, symbolBridge());
  }
std::string_view ModGameRules::spellCastAnim(Npc& npc, Item& item) {
  return SpellRuntime::spellCastAnim(npc, item, registry);
  }
int ModGameRules::whirlwindDuration() {
  return (registry != nullptr) ? registry->rules().whirlwindDuration : 10000;
  }

AiOuputPipe* ModGameRules::openAiOuput() { return nullPipe.get(); }
AiOuputPipe* ModGameRules::openDlgOuput(Npc& player, Npc& npc) {
  AiOuputPipe* pipe = player.isPlayer()
                          ? GameHost::inst().openDlgOuput(player, npc)
                          : GameHost::inst().openDlgOuput(npc, player);
  return pipe != nullptr ? pipe : nullPipe.get();
  }

auto ModGameRules::dialogChoices(std::shared_ptr<NpcRecord> self, std::shared_ptr<NpcRecord> npc,
                                 const std::vector<uint32_t>& except, bool includeImp) -> std::vector<DlgChoice> {
  if(!self || !npc)
    return {};
  Npc* plObj  = findNpc(self.get());
  Npc* npcObj = findNpc(npc.get());
  for(int important = includeImp ? 1 : 0; important >= 0; --important) {
    std::vector<DlgChoice> choices;
    if(storyProgramRunner && storyProgramRunner->isLoaded())
      choices = storyProgramRunner->collectStockDialogChoices(self, npc, except, important != 0);
    if(dialogChoicesFn && plObj != nullptr && npcObj != nullptr) {
      auto modChoices = dialogChoicesFn(*plObj, *npcObj, important != 0);
      choices.insert(choices.end(), std::make_move_iterator(modChoices.begin()),
                     std::make_move_iterator(modChoices.end()));
      }
    if(!choices.empty()) {
      std::stable_sort(choices.begin(), choices.end(), [](const DlgChoice& a, const DlgChoice& b) {
        return a.sort < b.sort;
        });
      return choices;
      }
    }
  return {};
  }

std::string_view ModGameRules::messageFromSvm(std::string_view id, int voice) const {
  return storyRuntime.resolveSvm(id, voice);
  }
std::string_view ModGameRules::messageByName(std::string_view id) const {
  static constexpr char kEmptyString[] = "";
  std::string_view msg;
  uint32_t         time = 0;
  if(GameHost::inst().externalMessageFn && GameHost::inst().externalMessageFn(id, msg, time))
    return msg;
  const std::string upper = normalizeSymbol(id);
  if(removedStringKeys.contains(upper))
    return std::string_view(kEmptyString, 0);
  if(const auto it = patchedOuStringKeys.find(upper); it != patchedOuStringKeys.end() && registry != nullptr) {
    if(const auto* entry = registry->findString(it->second); entry != nullptr && entry->disabled)
      return std::string_view(kEmptyString, 0);
    }
  return storyRuntime.resolveString(id);
  }
std::string ModGameRules::resolveOutputAudioCue(std::string_view id) const {
  if(id.empty())
    return {};
  const std::string upper = normalizeSymbol(id);
  if(removedStringKeys.contains(upper))
    return {};
  if(registry != nullptr) {
    const StringEntryDef* entry = registry->findString(id);
    if(entry == nullptr) {
      if(const auto it = patchedOuStringKeys.find(upper); it != patchedOuStringKeys.end())
        entry = registry->findString(it->second);
      }
    if(entry == nullptr) {
      std::string lower("base_gothic:");
      lower.reserve(lower.size() + id.size());
      for(char c : id)
        lower.push_back(char(std::tolower(static_cast<unsigned char>(c))));
      entry = registry->findString(lower);
      }
    if(entry != nullptr) {
      if(entry->disabled)
        return {};
      if(!entry->audio.empty())
        return resolveModAudioCue(entry->audio);
      }
    }
  return resolveModAudioCue(id);
  }

uint32_t ModGameRules::messageTime(std::string_view id) const {
  std::string_view msg;
  uint32_t         extTime = 0;
  if(GameHost::inst().externalMessageFn && GameHost::inst().externalMessageFn(id, msg, extTime))
    return extTime > 0 ? extTime : 1500u;
  if(id.empty())
    return 0;

  const std::string upper = normalizeSymbol(id);
  if(removedStringKeys.contains(upper))
    return 0;

  std::string key(id);
  if(auto it = msgTimings.find(key); it != msgTimings.end())
    return it->second;

  uint32_t time = 0;
  const std::string audioCue = resolveOutputAudioCue(id);
  if(audioCue.empty()) {
    msgTimings.emplace(std::move(key), 0u);
    return 0;
    }
  {
    const uint64_t length = Resources::loadSpeech(audioCue, false)->sound.timeLength();
    if(length > 0)
      time = uint32_t(length);
    }
  if(time == 0) {
    const std::string_view txt = messageByName(id);
    if(!txt.empty()) {
      time = uint32_t(float(GothicText::count(txt)) * viewTimePerChar);
      time = std::min(time, 16000u);
      } else {
      time = 1500u;
      }
    }
  msgTimings.emplace(std::move(key), time);
  return time;
  }

std::string_view ModGameRules::uiText(std::string_view key, std::string_view fallback) const {
  if(const std::string_view s = storyRuntime.resolveString(key); !s.empty())
    return s;
  return fallback;
  }

void ModGameRules::emitHeroFeedback(Npc* actor, std::string_view msgKey, std::string_view fallbackMsg,
                                    std::string_view svmKey, bool gesture) {
  GameHost::inst().emitPrint(uiText(msgKey, fallbackMsg));
  if(actor != nullptr) {
    if(gesture)
      actor->aiPush(AiQueue::aiPlayAnim("T_DONTKNOW"));
    if(!svmKey.empty()) {
      const std::string_view line = messageFromSvm(svmKey, actor->handle().voice);
      if(!line.empty())
        actor->aiPush(AiQueue::aiOutputSvmOverlay(*actor, svmKey, 0));
      }
    }
  }

void ModGameRules::printCannotUseError(Npc& npc, int32_t attribute, int32_t value) {
  static constexpr std::string_view captions[] = {
    "PRINT_HITPOINTS_MISSING", "PRINT_HITPOINTS_MAX_MISSING", "PRINT_MANA_MISSING",
    "PRINT_MANA_MAX_MISSING", "PRINT_STRENGTH_MISSING", "PRINT_DEXTERITY_MISSING",
    };
  int32_t current = 0;
  std::string_view reason = uiText("HERO_EQUIP_UNKNOWN_REASON", "attribute");
  if(attribute >= 0 && size_t(attribute) < std::size(captions)) {
    current = npc.attribute(Attribute(attribute));
    reason  = uiText(captions[size_t(attribute)], reason);
    }
  const int32_t missing = std::max(0, value - current);
  if(npc.isPlayer()) {
    const std::string_view suffix = uiText("HERO_EQUIP_ATTRIBUTE_SUFFIX", " ");
    const std::string msg = std::to_string(missing) + std::string(suffix) + std::string(reason);
    GameHost::inst().emitPrint(msg);
    }
  }

void ModGameRules::printCannotCastError(Npc& npc, int32_t playerMagic, int32_t itemMagic) {
  if(!npc.isPlayer())
    return;
  const int32_t missing = std::max(0, itemMagic - playerMagic);
  const std::string_view suffix = uiText("HERO_CAST_CIRCLE_SUFFIX", " ");
  const std::string_view label  = uiText("PRINT_MAGCIRCLES_MISSING", "magic circle(s) missing");
  const std::string msg = std::to_string(missing) + std::string(suffix) + std::string(label);
  GameHost::inst().emitPrint(msg);
  }

void ModGameRules::printCannotBuyError(Npc& npc) {
  emitHeroFeedback(&npc, "PRINT_TRADE_NOTENOUGHGOLD", "Not enough gold");
  }
void ModGameRules::printMobMissingItem(Npc& npc) {
  emitHeroFeedback(&npc, "PRINT_MISSINGITEM", "Missing required item", "NEEDTHEKEY", true);
  }
void ModGameRules::printMobAnotherIsUsing(Npc& npc) {
  emitHeroFeedback(&npc, "PRINT_MOB_ANOTHER_IS_USING", "Object is in use", "DOESNTWORK", true);
  }
void ModGameRules::printMobMissingKey(Npc& npc) {
  emitHeroFeedback(&npc, "PRINT_KEYMISSING", "Locked: missing key", "NEEDTHEKEY", true);
  }
void ModGameRules::printMobMissingKeyOrLockpick(Npc& npc) {
  emitHeroFeedback(&npc, "PRINT_KEYORLOCKPICKMISSING", "Locked", "NEEDTHEKEY", true);
  }
void ModGameRules::printMobMissingLockpick(Npc& npc) {
  const bool trained = npc.talentSkill(TALENT_PICKLOCK) != 0;
  if(!trained)
    emitHeroFeedback(&npc, "PRINT_NOPICKLOCKTALENT", "No lockpicking skill", "NOPICKLOCKTALENT", true);
  else
    emitHeroFeedback(&npc, "PRINT_PICKLOCKMISSING", "Missing lockpick", "PICKLOCKMISSING", true);
  }
void ModGameRules::printMobTooFar(Npc& npc) {
  emitHeroFeedback(&npc, "PRINT_MOB_TOO_FAR", "Too far away");
  }
void ModGameRules::printNothingToGet() {
  Npc* hero = GameHost::inst().activePlayer();
  const auto& rules = (registry != nullptr) ? registry->rules() : defaultRules;
  const int32_t roll = int32_t(rand(100, hero));
  const auto keys = RpgHeroControls::selectEmptyLootKeys(roll, rules);
  emitHeroFeedback(hero, keys.messageKey, "Nothing to take", keys.svmKey);
  }

uint32_t ModGameRules::rand(uint32_t max, const Npc* actor) {
  if(max == 0)
    return 0;
  auto* stream = &rng;
  if(actor != nullptr && !isolatedRandom.empty()) {
    if(auto it = isolatedRandom.find(actor); it != isolatedRandom.end())
      stream = &it->second;
    }
  const uint32_t result = uint32_t((*stream)() % max);
  if(auto* probe = NpcActivityProbe::instance)
    probe->random(actor, max, result, false);
  return result;
  }

std::string ModGameRules::randomState(const Npc* actor) const {
  const auto* stream = &rng;
  if(actor != nullptr && !isolatedRandom.empty()) {
    if(auto it = isolatedRandom.find(actor); it != isolatedRandom.end())
      stream = &it->second;
    }
  std::ostringstream out;
  out << *stream;
  return out.str();
  }

void ModGameRules::isolateRandom(const Npc& actor, uint32_t seed, uint32_t stream) {
  std::seed_seq sequence{seed, stream, 0x5C21D7u};
  isolatedRandom[&actor].seed(sequence);
  }

void ModGameRules::tick(uint64_t) {}
int ModGameRules::npcDamDiveTime() {
  return (registry != nullptr) ? registry->rules().npcDamDiveTime : 100;
  }
float ModGameRules::tradeValueMultiplier() const {
  return (registry != nullptr && registry->hasCustomRules()) ? registry->rules().trade.sellMultiplier : 0.3f;
  }
float ModGameRules::tradeBuyMultiplier() const {
  return (registry != nullptr && registry->hasCustomRules()) ? registry->rules().trade.buyMultiplier : 1.0f;
  }
BodyState ModGameRules::schemeToBodystate(std::string_view scheme) {
  return routineTable.schemeToBodystate(scheme);
  }
int ModGameRules::playerHotKeyScreenMap(Npc& player) {
  if(registry == nullptr)
    return 0;
  if(playerMapInstance > 0 && player.itemCount(uint32_t(playerMapInstance)) == 0)
    playerMapInstance = 0;
  int32_t chosen = playerMapInstance;
  if(chosen > 0) {
    if(const auto* arch = registry->findItemByRuntimeId(uint32_t(chosen));
       arch != nullptr && arch->effects.mapPreset.has_value() && !arch->effects.mapPreset->worldId.empty()) {
      if(!asciiContainsLower(player.world().name(), arch->effects.mapPreset->worldId))
        chosen = 0;
      }
    }
  if(chosen <= 0) {
    chosen = ItemEffectRuntime::openMap(player, *registry, mapSink);
    if(chosen > 0)
      playerMapInstance = chosen;
    } else if(const auto* arch = registry->findItemByRuntimeId(uint32_t(chosen));
              arch != nullptr && mapSink) {
    mapSink(player, *arch);
    } else {
    player.useItem(size_t(chosen));
    }
  return chosen;
  }

bool ModGameRules::startHotkeyPotion(Npc& pl, bool mana) {
  if(registry == nullptr)
    return false;
  return RpgHeroControls::startAnimatedHotkeyPotion(pl, mana, *registry);
  }

bool ModGameRules::useInstantHotkeyPotion(Npc& pl, bool mana, std::string_view emptyKey, std::string_view fullKey) {
  if(registry == nullptr)
    return false;
  return RpgHeroControls::useInstantHotkeyPotion(
    pl, mana, *registry, itemRuntime, makeEffectEnv(pl.world()),
    uiText(emptyKey, mana ? "No mana potion" : "No health potion"),
    uiText(fullKey,  mana ? "Mana is already full" : "Health is already full"),
    [](std::string_view msg) { GameHost::inst().emitPrint(msg); },
    [](std::string_view sfx) { GameHost::inst().emitGlobalSound(sfx); });
  }

void ModGameRules::playerHotLamePotion(Npc& player) {
  if(Settings::exists() && Settings::has("GAME", "usePotionKeys") && Settings::getI("GAME", "usePotionKeys") == 0)
    return;
  const bool animated = Settings::physicsFlags().meleeHealInterrupt &&
                        registry != nullptr &&
                        (registry->rules().combatFormula.useLegacyHitScaling || registry->rules().combatFormula.mode == "gothic2") &&
                        !player.bodyVisual().empty();
  if(animated && startHotkeyPotion(player, true))
    return;
  if(player.isDown())
    return;
  const int32_t missing = player.attribute(ATR_MANAMAX) - player.attribute(ATR_MANA);
  if(animated) {
    if(registry != nullptr && !registry->hotkeyItems("mana").empty()) {
      GameHost::inst().emitPrint(uiText(missing <= 0 ? "HERO_MANA_POTION_FULL" : "HERO_MANA_POTION_MISSING",
                                        missing <= 0 ? "Mana is already full" : "No mana potion"));
      return;
      }
    } else if(useInstantHotkeyPotion(player, true, "HERO_MANA_POTION_MISSING", "HERO_MANA_POTION_FULL")) {
    return;
    }
  if(registry != nullptr)
    ItemEffectRuntime::pickHotkeyPotion(player, "mana", *registry);
  }

void ModGameRules::playerHotLameHeal(Npc& player) {
  if(Settings::exists() && Settings::has("GAME", "usePotionKeys") && Settings::getI("GAME", "usePotionKeys") == 0)
    return;
  const bool animated = Settings::physicsFlags().meleeHealInterrupt &&
                        registry != nullptr &&
                        (registry->rules().combatFormula.useLegacyHitScaling || registry->rules().combatFormula.mode == "gothic2") &&
                        !player.bodyVisual().empty();
  if(animated && startHotkeyPotion(player, false))
    return;
  if(player.isDown())
    return;
  const int32_t missing = player.attribute(ATR_HITPOINTSMAX) - player.attribute(ATR_HITPOINTS);
  if(animated) {
    if(registry != nullptr && !registry->hotkeyItems("hp").empty()) {
      GameHost::inst().emitPrint(uiText(missing <= 0 ? "HERO_HEALTH_POTION_FULL" : "HERO_HEALTH_POTION_MISSING",
                                        missing <= 0 ? "Health is already full" : "No health potion"));
      return;
      }
    } else if(useInstantHotkeyPotion(player, false, "HERO_HEALTH_POTION_MISSING", "HERO_HEALTH_POTION_FULL")) {
    return;
    }
  if(registry != nullptr)
    ItemEffectRuntime::pickHotkeyPotion(player, "hp", *registry);
  }

void ModGameRules::onWldItemRemoved(const Item&) {}
void ModGameRules::fixNpcPosition(Npc& npc, float angle, float distanceBias) {
  fixNpcFloorPosition(npc.world(), npc, angle, distanceBias);
  }
void ModGameRules::startupFloorForget(Npc& npc) {
  floorDefer.forget(npc);
  }
void ModGameRules::startupFloorBeforeResetMove(Npc& npc, const Tempest::Vec3& destination) {
  floorDefer.beforeResetMove(npc, destination);
  }
void ModGameRules::startupFloorBeforeKeep(Npc& npc) {
  floorDefer.beforeKeep(npc);
  }
std::array<int32_t, 3> ModGameRules::storyNpcTypes() {
  if(registry != nullptr && registry->rulesPatched())
    return registry->rules().storyNpcTypes;
  if(storyProgramRunner && storyProgramRunner->isLoaded()) {
    return {
      storyProgramRunner->globalInt("NPCTYPE_MAIN").value_or(1),
      storyProgramRunner->globalInt("NPCTYPE_OCMAIN").value_or(4),
      storyProgramRunner->globalInt("NPCTYPE_BL_MAIN").value_or(7),
      };
    }
  return (registry != nullptr) ? registry->rules().storyNpcTypes : std::array<int32_t, 3>{0, 2, 3};
  }
size_t ModGameRules::scriptStatePayloadSize() const { return 0; }

RpgStoryProgramRunner& ModGameRules::ensureStoryPrograms() {
  if(!storyProgramRunner)
    storyProgramRunner = std::make_unique<RpgStoryProgramRunner>(*this);
  return *storyProgramRunner;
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

namespace {

std::string normalizeDialogKeyBareLower(std::string_view dialogId) {
  std::string lower;
  lower.reserve(dialogId.size());
  for(char c : dialogId)
    lower.push_back(GothicText::asciiLower(c));
  constexpr std::string_view kBasePrefix = "base_gothic:";
  constexpr std::string_view kGothPrefix = "gothic:";
  if(lower.starts_with(kBasePrefix))
    return lower.substr(kBasePrefix.size());
  if(lower.starts_with(kGothPrefix))
    return lower.substr(kGothPrefix.size());
  return lower;
  }

} // namespace

bool ModGameRules::hasKnownDialog(std::string_view dialogId) const {
  if(dialogId.empty())
    return false;
  if(knownDialogs.contains(dialogId))
    return true;
  // Stack-allocated lowercase + prefix-strip fast path avoids heap allocation on hot dialog filters.
  char buf[256];
  if(dialogId.size() <= sizeof(buf)) {
    for(size_t i = 0; i < dialogId.size(); ++i)
      buf[i] = GothicText::asciiLower(dialogId[i]);
    std::string_view bare(buf, dialogId.size());
    constexpr std::string_view kBasePrefix = "base_gothic:";
    constexpr std::string_view kGothPrefix = "gothic:";
    if(bare.starts_with(kBasePrefix))
      bare.remove_prefix(kBasePrefix.size());
    else if(bare.starts_with(kGothPrefix))
      bare.remove_prefix(kGothPrefix.size());
    return knownDialogsBareLower.contains(bare);
    }
  return knownDialogsBareLower.contains(normalizeDialogKeyBareLower(dialogId));
  }

void ModGameRules::markKnownDialog(std::string_view dialogId) {
  if(dialogId.empty())
    return;
  knownDialogs.emplace(dialogId);
  std::string lower;
  lower.reserve(dialogId.size());
  for(char c : dialogId)
    lower.push_back(GothicText::asciiLower(c));
  if(lower.find(':') == std::string::npos)
    knownDialogs.emplace("base_gothic:" + lower);
  knownDialogsBareLower.emplace(normalizeDialogKeyBareLower(dialogId));
  }

IStoryScriptHost* ModGameRules::declarativeStoryHost() {
  if(!standaloneStoryHost)
    standaloneStoryHost = makeStandaloneStoryHost(*this);
  return standaloneStoryHost.get();
  }

const IStoryScriptHost* ModGameRules::declarativeStoryHost() const {
  if(!standaloneStoryHost)
    standaloneStoryHost = makeStandaloneStoryHost(const_cast<ModGameRules&>(*this));
  return standaloneStoryHost.get();
  }

int32_t ModGameRules::storyChapterValue() const {
  if(storyProgramRunner && storyProgramRunner->isLoaded()) {
    if(const auto kap = storyProgramRunner->globalInt("KAPITEL"); kap && *kap > 0)
      return *kap;
    }
  return storyRuntime.currentChapter();
  }

void ModGameRules::savePerc(Serialize& fout) const {
  fout.write(uint32_t(PERC_Count));
  for(size_t i = 0; i < PERC_Count; ++i)
    fout.write(perRanges.range[i]);
  }

void ModGameRules::loadPerc(Serialize& fin) {
  uint32_t count = 0;
  fin.read(count);
  if(count != PERC_Count)
    return;
  for(size_t i = 0; i < PERC_Count; ++i)
    fin.read(perRanges.range[i]);
  }

void ModGameRules::saveQuests(Serialize& fout) {
  storyRuntime.questLog().save(fout);
  if(storyProgramRunner && storyProgramRunner->isLoaded())
    storyProgramRunner->saveKnownDialogs(fout);
  else
    fout.write(uint32_t(0));
  fout.write(guildTable.attitudes());
  }

void ModGameRules::loadQuests(Serialize& fin) {
  storyRuntime.questLog().load(fin);
  if(storyProgramRunner && storyProgramRunner->isLoaded()) {
    storyProgramRunner->loadKnownDialogs(fin);
    } else {
    uint32_t sz = 0;
    fin.read(sz);
    for(uint32_t i = 0; i < sz; ++i) {
      uint32_t f = 0, s = 0;
      fin.read(f, s);
      }
    }
  std::vector<int32_t> savedAtts;
  fin.read(savedAtts);
  if(!savedAtts.empty())
    guildTable.reconcileLoadedAttitudes(savedAtts);
  }

void ModGameRules::saveEffectState(Serialize& fout) const {
  itemRuntime.save(fout);
  }

void ModGameRules::loadEffectState(Serialize& fin) {
  itemRuntime.load(fin);
  }

void ModGameRules::saveRulesState(Serialize& fout) const {
  constexpr uint32_t kVersion = 1u;
  fout.write(kVersion);
  fout.write(uint32_t(PERC_Count));
  for(size_t i = 0; i < PERC_Count; ++i)
    fout.write(perRanges.range[i]);
  const auto& atts = guildTable.attitudes();
  fout.write(uint32_t(atts.size()));
  for(int32_t v : atts)
    fout.write(v);
  fout.write(playerMapInstance);
  fout.write(uint32_t(knownDialogs.size()));
  std::vector<std::string> sorted(knownDialogs.begin(), knownDialogs.end());
  std::sort(sorted.begin(), sorted.end());
  for(const auto& d : sorted)
    fout.write(d);
  }

void ModGameRules::loadRulesState(Serialize& fin) {
  uint32_t version = 0;
  fin.read(version);
  if(version != 1u)
    return;
  uint32_t percCount = 0;
  fin.read(percCount);
  for(uint32_t i = 0; i < percCount; ++i) {
    int32_t v = 0;
    fin.read(v);
    if(i < PERC_Count)
      perRanges.range[i] = v;
    }
  uint32_t attCount = 0;
  fin.read(attCount);
  std::vector<int32_t> savedAtts(attCount);
  for(uint32_t i = 0; i < attCount; ++i)
    fin.read(savedAtts[i]);
  if(!savedAtts.empty())
    guildTable.reconcileLoadedAttitudes(savedAtts);
  fin.read(playerMapInstance);
  if(playerMapInstance > 0 && config.remapSavedItemId) {
    const uint32_t mapped = config.remapSavedItemId(uint32_t(playerMapInstance));
    playerMapInstance = (mapped == uint32_t(-1)) ? 0 : int32_t(mapped);
    }
  uint32_t dlgCount = 0;
  fin.read(dlgCount);
  knownDialogs.clear();
  knownDialogsBareLower.clear();
  for(uint32_t i = 0; i < dlgCount; ++i) {
    std::string d;
    fin.read(d);
    if(!d.empty()) {
      knownDialogsBareLower.emplace(normalizeDialogKeyBareLower(d));
      knownDialogs.insert(std::move(d));
      }
    }
  }

} // namespace modkit
