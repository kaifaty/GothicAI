#include "gamescript.h"

#include "game/definitions/basescripts.h"
#include "game/definitions/nativebasecatalog.h"
#include "game/gamesession.h"
#include "gothic.h"
#include "modkit/contentregistry.h"
#include "modkit/modhost.h"
#include "modkit/rpg_story.h"
#include "modkit/worldadapter.h"
#include "resources.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <stdexcept>
#include <type_traits>

namespace {
constexpr storygraph::NativeInstance operationActor = 1;

std::string_view normalizeWorldStem(std::string_view worldId) noexcept {
  if(const size_t colon = worldId.find(':'); colon != std::string_view::npos)
    worldId = worldId.substr(colon + 1);
  if(const size_t dot = worldId.rfind('.'); dot != std::string_view::npos)
    worldId = worldId.substr(0, dot);
  return worldId;
  }

bool eqIgnoreCaseAscii(std::string_view a, std::string_view b) noexcept {
  if(a.size() != b.size())
    return false;
  for(size_t i = 0; i < a.size(); ++i)
    if(std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
      return false;
  return true;
  }

struct ShipCompanion {
  std::string_view flag, npc, partner = {};
  };
constexpr ShipCompanion captains[] = {
  {"JORGENISCAPTAIN", "VLK_4250_JORGEN_DI"},
  {"TORLOFISCAPTAIN", "SLD_801_TORLOF_DI"},
  {"JACKISCAPTAIN",   "VLK_444_JACK_DI"},
  };
constexpr ShipCompanion crew[] = {
  {"LEE_ISONBOARD",      "SLD_800_LEE_DI"},
  {"MILTENNW_ISONBOARD", "PC_MAGE_DI",        "LESTER_ISONBOARD"},
  {"LESTER_ISONBOARD",   "PC_PSIONIC_DI",     "MILTENNW_ISONBOARD"},
  {"MARIO_ISONBOARD",    "NONE_101_MARIO_DI"},
  {"WOLF_ISONBOARD",     "SLD_811_WOLF_DI"},
  {"VATRAS_ISONBOARD",   "VLK_439_VATRAS_DI"},
  {"BENNET_ISONBOARD",   "SLD_809_BENNET_DI"},
  {"DIEGO_ISONBOARD",    "PC_THIEF_DI",       "LARES_ISONBOARD"},
  {"GORN_ISONBOARD",     "PC_FIGHTER_DI"},
  {"LARES_ISONBOARD",    "VLK_449_LARES_DI",  "DIEGO_ISONBOARD"},
  {"BIFF_ISONBOARD",     "DJG_713_BIFF_DI"},
  {"ANGAR_ISONBOARD",    "DJG_705_ANGAR_DI"},
  {"GIRION_ISONBOARD",   "PAL_207_GIRION_DI"},
  };
}

using storygraph::NativeValue;

void GameScript::loadNativeWorldEntry() {
  const auto* catalog = baseNativeCatalog();
  if(catalog==nullptr)
    throw std::runtime_error("Missing native world placement catalog");
  bindRuntimeVariable("CURRENTLEVEL",currentStoryWorld);
  static constexpr std::pair<std::string_view,int32_t GhostProgress::*> ghostFlags[]={
    {"GHOST_SCKNOWSHOW2GETINADANOSTEMPEL",&GhostProgress::knowsTempleEntrance},
    {"SC_SUMMONEDANCIENTGHOST",&GhostProgress::summonedAncientGhost},
    {"B_REMOVEQUARHODRON_ONETIME",&GhostProgress::removedQuarhodron},
    {"ADW_ADANOSTEMPEL_STONEGRD_TRIGG_FUNC_01_ONETIME",&GhostProgress::stoneGuardianTrigger},
    {"SC_TOOKRHADEMESTRAP",&GhostProgress::tookRhademesTrap},
    {"SC_TALKEDTORHADEMAFTER",&GhostProgress::talkedToRhademesAfter},
    {"B_REMOVERHADEMES_ONETIME",&GhostProgress::removedRhademes},
    {"GHOSTATTACKWARN",&GhostProgress::attackWarn},
    };
  for(const auto& [name,field]:ghostFlags)
    bindRuntimeVariable(name,ghostProgress.*field);
  nativeWorldPlacement = NativeWorldPlacement::Definitions::load(Resources::baseDir(),
                                                                 catalog->profile->gameSha256,*catalog);
  }

NativeValue GameScript::nativeWorldActor(const ScriptVars::Object& actor) {
  return NativeValue::instance(actor ? operationActor : 0);
  }

NativeValue GameScript::nativeWorldOperation(std::string_view name,std::initializer_list<NativeValue> args,
                                            const ScriptVars::Object& actor) {
  const auto found = nativeExternals.find(name);
  if(found==nativeExternals.end())
    throw std::runtime_error("Missing world operation "+std::string(name));
  const auto& operation = found->second;
  if(!std::ranges::equal(operation.signature.parameters,args,{},std::identity{},&NativeValue::type))
    throw std::runtime_error("Invalid world operation arguments for "+std::string(name));
  const auto resolve = [&actor](storygraph::NativeInstance id) { return id==operationActor ? actor : nullptr; };
  return operation.call(args,resolve,{}).value;
  }

void GameScript::nativeWorldFunction(std::string_view name,const std::vector<storygraph::StoryArgument>& args) {
  const auto [self,other] = storyActors();
  const auto result = callStoryFunction(name,self,other,args);
  if(!result.ok)
    throw std::runtime_error("World function "+std::string(name)+": "+result.error);
  }

int32_t GameScript::nativeWorldNumber(std::string_view name) const {
  if(const auto value = globalIntSymbol(name))
    return *value;
  throw std::runtime_error("Missing world state "+std::string(name));
  }

void GameScript::nativeWorldFlag(std::string_view name,int32_t value) {
  if(!setGlobalIntSymbol(name,value))
    throw std::runtime_error("Missing writable world state "+std::string(name));
  }

int32_t GameScript::nativeWorldActorId(std::string_view name,bool npc) {
  const auto value = npc ? storyNpcId(name) : findItemInstance(name);
  if(!value)
    throw std::runtime_error("Missing placement identity "+std::string(name));
  return int32_t(*value);
  }

void GameScript::nativeWorldSpawn(const NativeWorldPlacement::Spawn& row) {
  if(row.npc) {
    if(isNpcDisabledRuntime(row.instance))
      return;
    } else if(disabledItemRuntimeIds.contains(row.instance)) {
    return;
    }
  nativeWorldOperation(row.npc ? "WLD_INSERTNPC" : "WLD_INSERTITEM",
                      {NativeValue::integer(int32_t(row.instance)),NativeValue::str(row.point)});
  }

bool GameScript::shouldSpawnStockPlacement(std::string_view canonicalPlacementId,
                                           std::string_view currentWorldTag,
                                           const NativeWorldPlacement::Spawn& fallbackRow,
                                           NativeWorldPlacement::Spawn& outRow,
                                           std::optional<Tempest::Vec3>& outPos,
                                           std::optional<float>& outYaw) {
  outRow = fallbackRow;
  outPos.reset();
  outYaw.reset();
  const auto& reg = owner.contentRegistry();
  if(canonicalPlacementId.empty()) {
    if(fallbackRow.npc)
      return !isNpcDisabledRuntime(fallbackRow.instance);
    return !disabledItemRuntimeIds.contains(fallbackRow.instance);
    }
  if(removedPlacementIds.contains(std::string(canonicalPlacementId)))
    return false;
  if(!patchedPlacementIds.contains(std::string(canonicalPlacementId))) {
    if(fallbackRow.npc) {
      if(isNpcDisabledRuntime(fallbackRow.instance))
        return false;
      } else if(disabledItemRuntimeIds.contains(fallbackRow.instance)) {
      return false;
      }
    spawnedStockPlacementIds.insert(std::string(canonicalPlacementId));
    return true;
    }

  const auto* def = reg.findPlacement(canonicalPlacementId);
  if(def == nullptr || def->disabled)
    return false;

  if(relocatedPlacementIds.contains(std::string(canonicalPlacementId)) && !currentWorldTag.empty()) {
    const std::string_view defWorld = normalizeWorldStem(def->worldId);
    if(defWorld.empty()) {
      if(eqIgnoreCaseAscii(currentWorldTag, "global"))
        return false;
      } else if(!eqIgnoreCaseAscii(defWorld, currentWorldTag)) {
      return false;
      }
    }

  if(def->kind == "npc" || def->kind == "item")
    outRow.npc = (def->kind == "npc");
  if(!def->waypoint.empty())
    outRow.point = def->waypoint;
  if(!def->archetypeId.empty()) {
    if(outRow.npc) {
      if(const auto* npcArch = reg.findNpc(def->archetypeId)) {
        if(npcArch->disabled)
          return false;
        outRow.instance = npcArch->runtimeId;
        } else {
        const size_t idx = findSymbolIndex(def->archetypeId);
        if(idx != size_t(-1))
          outRow.instance = uint32_t(idx);
        }
      } else {
      const auto* itemArch = reg.findItem(def->archetypeId);
      if(itemArch != nullptr) {
        if(itemArch->disabled)
          return false;
        outRow.instance = itemArch->runtimeId;
        } else {
        const size_t idx = findSymbolIndex(def->archetypeId);
        if(idx != size_t(-1))
          outRow.instance = uint32_t(idx);
        }
      }
    }
  if(outRow.npc && isNpcDisabledRuntime(outRow.instance))
    return false;
  if(!outRow.npc && disabledItemRuntimeIds.contains(outRow.instance))
    return false;
  if(def->pos.has_value() &&
     std::isfinite(def->pos->x) && std::isfinite(def->pos->y) && std::isfinite(def->pos->z))
    outPos = Tempest::Vec3{def->pos->x, def->pos->y, def->pos->z};
  if(std::isfinite(def->yaw) &&
     (def->yaw != 0.f || patchedPlacementYawIds.contains(std::string(canonicalPlacementId))))
    outYaw = def->yaw;
  spawnedStockPlacementIds.insert(std::string(canonicalPlacementId));
  return true;
  }

void GameScript::spawnModAddedPlacements(std::string_view startupTag) {
  if(!hasModAddedPlacements && relocatedPlacementIds.empty())
    return;
  const auto& reg = owner.contentRegistry();
  for(const auto& [id, def] : reg.placements()) {
    if(def.disabled)
      continue;
    const bool isModAdded  = (def.ownerMod != "base_gothic" && def.ownerMod != "gothic");
    const bool isRelocated = (!isModAdded && relocatedPlacementIds.contains(id));
    if(!isModAdded && !isRelocated)
      continue;
    if(isRelocated && spawnedStockPlacementIds.contains(id))
      continue;
    if(def.kind != "npc" && def.kind != "item")
      continue;
    const std::string_view defWorld = normalizeWorldStem(def.worldId);
    if(defWorld.empty()) {
      if(eqIgnoreCaseAscii(startupTag, "global"))
        continue;
      } else if(!eqIgnoreCaseAscii(defWorld, startupTag)) {
      continue;
      }

    if(def.kind == "npc") {
      const auto* npcArch = reg.findNpc(def.archetypeId);
      if(npcArch != nullptr && npcArch->disabled)
        continue;
      const size_t sym = npcArch ? size_t(npcArch->runtimeId) : findSymbolIndex(def.archetypeId);
      if(sym == size_t(-1) || isNpcDisabledRuntime(uint32_t(sym)))
        continue;
      if(def.pos.has_value()) {
        if(!std::isfinite(def.pos->x) || !std::isfinite(def.pos->y) || !std::isfinite(def.pos->z))
          continue;
        const Tempest::Vec3 targetPos{def.pos->x, def.pos->y, def.pos->z};
        if(Npc* spawned = world().addNpc(sym, targetPos)) {
          std::optional<float> yawOpt;
          if(std::isfinite(def.yaw) && def.yaw != 0.f) {
            yawOpt = def.yaw;
            spawned->setDirection(def.yaw);
            spawned->updateTransform();
            }
          startupPlacementOverrides.push_back(StartupPlacementOverride{
            spawned->entityId().raw, targetPos, yawOpt});
          }
        } else if(!def.waypoint.empty() && world().findPoint(def.waypoint, false) != nullptr) {
        if(std::isfinite(def.yaw) && def.yaw != 0.f) {
          if(Npc* spawned = world().addNpc(sym, def.waypoint)) {
            spawned->setDirection(def.yaw);
            spawned->updateTransform();
            startupPlacementOverrides.push_back(StartupPlacementOverride{
              spawned->entityId().raw, std::nullopt, def.yaw});
            }
          } else {
          nativeWorldSpawn({uint32_t(sym), def.waypoint, true});
          }
        }
      } else {
      const auto* itemArch = reg.findItem(def.archetypeId);
      if(itemArch != nullptr && itemArch->disabled)
        continue;
      const size_t sym = itemArch ? size_t(itemArch->runtimeId) : findSymbolIndex(def.archetypeId);
      if(sym == size_t(-1) || disabledItemRuntimeIds.contains(uint32_t(sym)))
        continue;
      if(def.pos.has_value()) {
        if(!std::isfinite(def.pos->x) || !std::isfinite(def.pos->y) || !std::isfinite(def.pos->z))
          continue;
        world().addItem(sym, Tempest::Vec3{def.pos->x, def.pos->y, def.pos->z});
        } else if(!def.waypoint.empty()) {
        nativeWorldSpawn({uint32_t(sym), def.waypoint, false});
        }
      }
    }
  }

void GameScript::applyStartupPlacementOverrides(World& wrld) {
  spawnedStockPlacementIds.clear();
  if(startupPlacementOverrides.empty())
    return;
  for(const auto& ov : startupPlacementOverrides) {
    Npc* npc = wrld.findNpcByEntityId(modkit::EntityId{ov.entityRaw});
    if(npc == nullptr)
      continue;
    if(ov.pos.has_value())
      npc->setPosition(*ov.pos);
    if(ov.yaw.has_value())
      npc->setDirection(*ov.yaw);
    npc->updateTransform();
    }
  startupPlacementOverrides.clear();
  }

void GameScript::invokeWorldTrigger(std::string_view name) {
  modkit::RpgStoryRuntime::TriggerDepthGuard depthGuard;
  if(depthGuard.exceeded())
    return;
  if(auto* mh = world().modHost(); mh != nullptr && mh->hasMods()) {
    modkit::RealWorldAdapter adapter(world());
    adapter.setSymbolBridge(&symbolBridge);
    adapter.setDocumentHandler([this](const modkit::DocumentOpenSpec& spec) { return openModDocument(spec); });
    adapter.setChapterHandler([this](int32_t ch, const modkit::ChapterDef* def) {
      setGlobalIntSymbol("KAPITEL", ch);
      if(def != nullptr)
        Gothic::inst().showChapterBanner(def->title, def->subtitle, def->image, def->sound, def->durationMs);
      else
        Gothic::inst().showChapterBanner("Chapter " + std::to_string(ch), "", "", "", 6000);
      });
    const auto& reg = owner.contentRegistry();
    const modkit::EntityId heroId = adapter.heroId();
    auto matches = reg.triggersForFunction(name);
    if(matches.empty()) {
      if(const auto* byId = reg.findTrigger(name))
        matches.push_back(byId);
      }
    auto evalHookForTrigger = [&](std::string_view trigId) -> bool {
      if(!mh->hasTriggerFireHook())
        return true;
      modkit::TriggerFireHookInput in;
      in.hero        = heroId;
      in.vobFunction = std::string(name);
      in.world       = std::string(world().name());
      in.triggerId   = std::string(trigId);
      const auto hr  = mh->evaluateTriggerFire(adapter, in);
      return !(hr.cancel || hr.handled);
      };
    if(matches.empty()) {
      if(!evalHookForTrigger({}))
        return;
      }
    bool hasModOrPatched = false;
    for(const auto* trig : matches) {
      if(trig == nullptr)
        continue;
      if(trig->ownerMod != "base_gothic" && trig->ownerMod != "gothic") {
        hasModOrPatched = true;
        break;
        }
      if(!trig->actions.empty()) {
        hasModOrPatched = true;
        break;
        }
      }
    if(hasModOrPatched) {
      modkit::RpgStoryRuntime storyRt;
      storyRt.setRegistry(&reg);
      storyRt.setStateStore(&mh->stateStore());
      const int32_t heroGuild = world().player() ? int32_t(world().player()->guild()) : 0;
      modkit::RpgStoryRuntime::ChapterEnterGuard beforeEnter;
      if(mh->hasChapterEnterHook()) {
        beforeEnter = [mh, &adapter, heroId](int32_t nextCh, int32_t guildId, const modkit::ChapterDef* cd) {
          modkit::ChapterEnterHookInput cin;
          cin.hero      = heroId;
          cin.chapter   = nextCh;
          cin.heroGuild = guildId;
          if(cd != nullptr)
            cin.chapterId = cd->id;
          return !mh->evaluateChapterEnter(adapter, cin).cancel;
          };
        }
      bool stockCancelled = false;
      modkit::RpgStoryRuntime::TriggerEnterGuard beforeTrigger;
      if(mh->hasTriggerFireHook()) {
        beforeTrigger = [&](const modkit::TriggerDef& trig) {
          const bool allowed = evalHookForTrigger(trig.id);
          if(!allowed && (trig.ownerMod == "base_gothic" || trig.ownerMod == "gothic"))
            stockCancelled = true;
          return allowed;
          };
        }
      (void)storyRt.fireWorldTrigger(
        name, world().name(), adapter, heroGuild,
        [this](const modkit::ChapterBanner& b) {
          setGlobalIntSymbol("KAPITEL", b.chapter);
          Gothic::inst().showChapterBanner(b.title, b.subtitle, b.image, b.sound, b.durationMs);
          },
        [mh, &adapter](const modkit::QuestRuntimeState& q, std::string_view entry) {
          mh->dispatchQuestChanged(adapter, q, entry);
          },
        0, beforeEnter,
        [&adapter](std::string_view nestedFn) {
          adapter.fireTrigger(nestedFn);
          },
        [mh, &adapter](modkit::EntityId ent, int32_t) {
          mh->checkLevelUp(adapter, ent);
          },
        beforeTrigger);
      if(!storyScriptFunctionId(name).has_value() || stockCancelled)
        return;
      }
    else if(!matches.empty()) {
      if(mh->hasTriggerFireHook()) {
        std::string curWorldUpper(world().name());
        for(char& ch : curWorldUpper)
          ch = GothicText::asciiUpper(ch);
        for(const auto* trig : matches) {
          if(trig == nullptr || trig->disabled)
            continue;
          if(!trig->world.empty() && !curWorldUpper.empty()) {
            std::string tw(trig->world);
            for(char& ch : tw)
              ch = GothicText::asciiUpper(ch);
            if(tw != curWorldUpper)
              continue;
            }
          if(!evalHookForTrigger(trig->id))
            return;
          }
        }
      if(reg.hasTriggerForFunction(name) && !storyScriptFunctionId(name).has_value())
        return;
      }
    }
  const auto function = storyScriptFunctionId(name);
  int32_t result = 0;
  bool failed = false;
  if(!function || !invokeStockProgram(*function,result,&failed) || failed)
    throw std::runtime_error("Cannot execute world trigger "+std::string(name));
  }

void GameScript::runWorldFirstEntryTrigger(bool oldWorld) {
  invokeWorldTrigger(oldWorld ? "ENTER_OLDWORLD_FIRSTTIME_TRIGGER" : "ENTER_ADDONWORLD_FIRSTTIME_TRIGGER_FUNC");
  }

void GameScript::runStartup(std::string_view name) {
  const auto key = storygraph::nativeOperationName(name);
  if(key=="STARTUP_DRAGONISLAND") {
    const auto aboard = [&](std::string_view npc) {
      nativeWorldSpawn({uint32_t(nativeWorldActorId(npc,true)),"SHIP_DECK_01",true});
      };
    const auto success = nativeWorldNumber("LOG_SUCCESS");
    const auto yes = nativeWorldNumber("TRUE");
    for(const auto& row : captains)
      if(nativeWorldNumber(row.flag)==yes)
        aboard(row.npc);
    for(const auto& row : crew) {
      if(nativeWorldNumber(row.flag)!=success)
        continue;
      aboard(row.npc);
      if(!row.partner.empty() && nativeWorldNumber(row.partner)!=success) {
        auto* companion = findNpcById(uint32_t(nativeWorldActorId(row.npc,true)));
        nativeWorldFunction("B_STARTOTHERROUTINE",{companion,std::string("SittingShipDI")});
        }
      }
    aboard("NOV_600_PEDRO_DI");
    for(const auto* point : {"FP_ITEM_SHIP_03","FP_ITEM_SHIP_07"})
      nativeWorldSpawn({uint32_t(nativeWorldActorId("ITMI_FLASK",false)),point,false});
    for(size_t i = 0; i < nativeWorldPlacement.dragonIsland.size(); ++i) {
      NativeWorldPlacement::Spawn adjusted;
      std::optional<Tempest::Vec3> overridePos;
      std::optional<float> overrideYaw;
      if(shouldSpawnStockPlacement("base_gothic:dragonisland_" + std::to_string(i), "dragonisland",
                                   nativeWorldPlacement.dragonIsland[i], adjusted, overridePos, overrideYaw)) {
        if(overridePos.has_value()) {
          if(adjusted.npc) {
            if(Npc* spawned = world().addNpc(adjusted.instance, *overridePos)) {
              if(overrideYaw.has_value()) {
                spawned->setDirection(*overrideYaw);
                spawned->updateTransform();
                }
              startupPlacementOverrides.push_back(StartupPlacementOverride{
                spawned->entityId().raw, *overridePos, overrideYaw});
              }
            } else {
            world().addItem(adjusted.instance, *overridePos);
            }
          } else if(adjusted.npc && overrideYaw.has_value()) {
          if(Npc* spawned = world().addNpc(adjusted.instance, adjusted.point)) {
            spawned->setDirection(*overrideYaw);
            spawned->updateTransform();
            startupPlacementOverrides.push_back(StartupPlacementOverride{
              spawned->entityId().raw, std::nullopt, overrideYaw});
            }
          } else {
          nativeWorldSpawn(adjusted);
          }
        }
      }
    spawnModAddedPlacements("dragonisland");

    nativeWorldOperation("PLAYVIDEO",{NativeValue::str("SHIP.BIK")});
    const auto* topic = NativeBaseCatalog::findConstant(*baseNativeCatalog(),"TOPIC_HALLENVONIRDORATH");
    const auto* text = topic==nullptr ? nullptr : std::get_if<std::vector<std::string>>(&topic->values);
    if(text==nullptr || text->size()!=1)
      throw std::runtime_error("Missing Dragon Island journal topic");
    const auto title = NativeValue::str(text->front());
    nativeWorldOperation("LOG_CREATETOPIC",{title,NativeValue::integer(nativeWorldNumber("LOG_MISSION"))});
    nativeWorldOperation("LOG_SETTOPICSTATUS",{title,NativeValue::integer(nativeWorldNumber("LOG_RUNNING"))});
    nativeWorldOperation("LOG_ADDENTRY",{title,NativeValue::str(nativeWorldPlacement.dragonArrival)});
    nativeWorldFunction("B_KAPITELWECHSEL",{int32_t(6),nativeWorldNumber("DRAGONISLAND_ZEN")});
    return;
    }

  const auto found = nativeWorldPlacement.startup.find(key);
  if(found==nativeWorldPlacement.startup.end())
    throw std::runtime_error("Missing world startup "+key);
  std::string_view startupTag;
  if(key == "STARTUP_NEWWORLD")        startupTag = "newworld";
  else if(key == "STARTUP_OLDWORLD")   startupTag = "oldworld";
  else if(key == "STARTUP_ADDONWORLD") startupTag = "addonworld";
  else if(key == "STARTUP_GLOBAL")     startupTag = "global";

  size_t spawnIdx = 0;
  using namespace NativeWorldPlacement;
  for(const auto& step : found->second) {
    std::visit([&](const auto& value) {
      using T = std::decay_t<decltype(value)>;
      if constexpr(std::is_same_v<T,Spawn>) {
        const std::string cid = startupTag.empty()
                                  ? std::string()
                                  : ("base_gothic:" + std::string(startupTag) + "_" + std::to_string(spawnIdx));
        ++spawnIdx;
        Spawn adjusted;
        std::optional<Tempest::Vec3> overridePos;
        std::optional<float> overrideYaw;
        if(shouldSpawnStockPlacement(cid, startupTag, value, adjusted, overridePos, overrideYaw)) {
          if(overridePos.has_value()) {
            if(adjusted.npc) {
              if(Npc* spawned = world().addNpc(adjusted.instance, *overridePos)) {
                if(overrideYaw.has_value()) {
                  spawned->setDirection(*overrideYaw);
                  spawned->updateTransform();
                  }
                startupPlacementOverrides.push_back(StartupPlacementOverride{
                  spawned->entityId().raw, *overridePos, overrideYaw});
                }
              } else {
              world().addItem(adjusted.instance, *overridePos);
              }
            } else if(adjusted.npc && overrideYaw.has_value()) {
            if(Npc* spawned = world().addNpc(adjusted.instance, adjusted.point)) {
              spawned->setDirection(*overrideYaw);
              spawned->updateTransform();
              startupPlacementOverrides.push_back(StartupPlacementOverride{
                spawned->entityId().raw, std::nullopt, overrideYaw});
              }
            } else {
            nativeWorldSpawn(adjusted);
            }
          }
        }
      else if constexpr(std::is_same_v<T,SetFlag>)
        nativeWorldFlag(value.name,value.value);
      else if constexpr(std::is_same_v<T,KillNpc>)
        nativeWorldFunction("B_KILLNPC",{int32_t(value.instance)});
      else if constexpr(std::is_same_v<T,InitLanguage>)
        nativeWorldOperation("GAME_INITGERMAN");
      else if constexpr(std::is_same_v<T,PlayVideo>)
        nativeWorldOperation("PLAYVIDEO",{NativeValue::str(value.name)});
      else if constexpr(std::is_same_v<T,SetTime>)
        nativeWorldOperation("WLD_SETTIME",{NativeValue::integer(value.hour),NativeValue::integer(value.minute)});
      },step);
    }
  if(!startupTag.empty())
    spawnModAddedPlacements(startupTag);
  }

void GameScript::runNativeWorldRooms(std::string_view name) {
  const auto& region = nativeWorldPlacement.rooms.at(std::string(name));
  for(const auto& mob : region.mobs)
    nativeWorldOperation("WLD_SETMOBROUTINE",{NativeValue::integer(mob.hour),NativeValue::integer(mob.minute),
                                           NativeValue::str(mob.name),NativeValue::integer(mob.state)});
  const auto assign = [&](const NativeWorldPlacement::Room& room) {
    nativeWorldOperation("WLD_ASSIGNROOMTOGUILD",{NativeValue::str(room.label),NativeValue::integer(room.guild)});
    };
  for(const auto& room : region.rooms) {
    if(const auto* fixed = std::get_if<NativeWorldPlacement::Room>(&room)) {
      assign(*fixed);
      } else {
      const auto& choice = std::get<NativeWorldPlacement::RoomChoice>(room);
      assign(nativeWorldNumber(choice.flag)==choice.expected ? choice.equal : choice.otherwise);
      }
    }
  }

void GameScript::runNativeAddonChapterEntry() {
  nativeWorldOperation("B_INITNPCGLOBALS");
  const auto yes = nativeWorldNumber("TRUE");
  const auto no = nativeWorldNumber("FALSE");
  const auto remove = [&](std::string_view actor) {
    nativeWorldFunction("B_REMOVENPC",{nativeWorldActorId(actor,true)});
    };
  if(storyChapter>=1) {
    if(nativeWorldNumber("RAVENISDEAD")==yes)
      remove("KDW_14030_ADDON_MYXIR_ADW");
    if(nativeWorldNumber("REMOVESKLAVEN")==no && nativeWorldNumber("SKLAVEN_WEG")==yes) {
      for(const auto* actor : {"STRF_1118_ADDON_PATRICK","STRF_1119_ADDON_MONTY","STRF_1120_ADDON_TONAK",
                               "STRF_1121_ADDON_TELBOR","STRF_1122_ADDON_PARDOS"})
        remove(actor);
      nativeWorldFlag("REMOVESKLAVEN",yes);
      }
    }
  constexpr std::array chapters = {"ENTERADW_KAPITEL2","ENTERADW_KAPITEL3","ENTERADW_KAPITEL4",
                                   "ENTERADW_KAPITEL5","ENTERADW_KAPITEL6"};
  for(size_t i=0;i<chapters.size();++i) {
    const int32_t chapter = int32_t(i)+2;
    if(storyChapter<chapter || nativeWorldNumber(chapters[i])!=no)
      continue;
    if(chapter==4)
      for(const auto& row : nativeWorldPlacement.addonChapter4)
        nativeWorldSpawn(row);
    nativeWorldFlag(chapters[i],yes);
    }
  currentStoryWorld = nativeWorldNumber("ADDONWORLD_ZEN");
  nativeWorldOperation("B_INITNPCGLOBALS");
  }

void GameScript::runWorldInit(std::string_view name) {
  const auto key = storygraph::nativeOperationName(name);
  if(key=="INIT_GLOBAL") {
    nativeWorldOperation("GAME_INITGERMAN");
    return;
    }
  const bool oldWorld = key=="INIT_OLDWORLD";
  const bool addonWorld = key=="INIT_ADDONWORLD";
  const bool dragonIsland = key=="INIT_DRAGONISLAND";
  if(!oldWorld && !addonWorld && !dragonIsland && key!="INIT_NEWWORLD")
    throw std::runtime_error("Missing world initialization "+key);

  if(oldWorld) {
    runNativeWorldRooms("INIT_SUB_OLDCAMP");
    runNativeWorldRooms("INIT_SUB_SURFACE");
    nativeWorldFunction("B_ENTER_OLDWORLD");
    }
  if(addonWorld)
    runNativeWorldRooms("INIT_SUB_ADDON_PART_BANDITSCAMP_01");
  nativeWorldOperation("B_INITMONSTERATTITUDES");
  nativeWorldOperation("B_INITNPCGLOBALS");
  if(addonWorld) {
    runNativeAddonChapterEntry();
    return;
    }
  if(dragonIsland) {
    currentStoryWorld = nativeWorldNumber("DRAGONISLAND_ZEN");
    const auto& player = storyActorSlot("HERO");
    const auto actor = nativeWorldActor(player);
    const auto item = NativeValue::integer(nativeWorldActorId("ITKE_SHIP_LEVELCHANGE_MIS",false));
    if(nativeWorldOperation("NPC_HASITEMS",{actor,item},player).i!=0)
      nativeWorldOperation("NPC_REMOVEINVITEMS",{actor,item,NativeValue::integer(1)},player);
    nativeWorldOperation("B_INITNPCGLOBALS");
    return;
    }

  nativeWorldFunction(oldWorld ? "B_ENTER_OLDWORLD" : "B_ENTER_NEWWORLD");
  const auto yes = nativeWorldNumber("TRUE");
  const auto no = nativeWorldNumber("FALSE");
  const auto advance = [&](int32_t chapter,std::string_view latch,std::string_view ready) {
    if(nativeWorldNumber(latch)==no && nativeWorldNumber(ready)==yes) {
      nativeWorldFunction("B_KAPITELWECHSEL",{chapter,nativeWorldNumber(oldWorld ? "OLDWORLD_ZEN" : "NEWWORLD_ZEN")});
      nativeWorldFlag(latch,yes);
      }
    };
  if(oldWorld) {
    advance(4,"B_CHAPTER4_ONETIME","MIS_READYFORCHAPTER4");
    return;
    }

  constexpr auto thievesCleared = "ANDRE_DIEBESGILDE_AUFGERAEUMT";
  if(nativeWorldNumber(thievesCleared)!=yes && nativeWorldNumber("DIEBESGILDE_VERRATEN")!=0) {
    const auto alive = [&](std::string_view alias) {
      const auto& npc = storyActorSlot(alias);
      return nativeWorldOperation("NPC_ISDEAD",{nativeWorldActor(npc)},npc).i==0;
      };
    const bool ramirez = alive("RAMIREZ");
    const bool jesper = alive("JESPER");
    const bool cassia = alive("CASSIA");
    if(ramirez || jesper || cassia) {
      for(const auto* actor : {"VLK_447_CASSIA","VLK_446_JESPER","VLK_445_RAMIREZ"})
        nativeWorldFunction("B_KILLNPC",{nativeWorldActorId(actor,true)});
      nativeWorldFlag(thievesCleared,yes);
      }
    }
  for(const auto* region : {"INIT_SUB_NEWWORLD_PART_CITY_01","INIT_SUB_NEWWORLD_PART_FARM_01",
                            "INIT_SUB_NEWWORLD_PART_MONASTERY_01","INIT_SUB_NEWWORLD_PART_GREATPEASANT_01"})
    runNativeWorldRooms(region);
  advance(3,"B_CHAPTER3_ONETIME","MIS_READYFORCHAPTER3");
  advance(5,"B_CHAPTER5_ONETIME","MIS_ALLDRAGONSDEAD");
  }
