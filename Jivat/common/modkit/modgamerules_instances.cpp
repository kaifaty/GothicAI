#include "modgamerules.h"
#include "rpg_combat_fsm.h"
#include "rpg_perceptions.h"
#include "rpg_story_programs.h"
#include "world/records/liveinstances.h"

#include "game/serialize.h"
#include "resources.h"
#include "utils/hotpath.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"

#include <algorithm>
#include <cctype>
#include <iterator>

namespace modkit {

bool ModGameRules::isPlayerInstanceId(size_t instance) const noexcept {
  if(config.playerArchetype.empty() || instance == size_t(-1))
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

void ModGameRules::populateDefaultNpcRecord(NpcRecord& rec, size_t instance) const {
  const bool isPlayer = isPlayerInstanceId(instance);
  rec.id                           = int32_t(instance);
  rec.name[0]                      = isPlayer ? "Hero" : "Adventurer";
  rec.guild                        = 1;
  rec.level                        = (isPlayer && registry != nullptr && registry->rules().progression.allowLevelZero) ? 0 : 1;
  rec.attribute[ATR_HITPOINTS]     = 100;
  rec.attribute[ATR_HITPOINTSMAX]  = 100;
  rec.attribute[ATR_MANA]          = 50;
  rec.attribute[ATR_MANAMAX]       = 50;
  rec.attribute[ATR_STRENGTH]      = 15;
  rec.attribute[ATR_DEXTERITY]     = 15;
  rec.attribute[ATR_REGENERATEHP]  = 0;
  rec.attribute[ATR_REGENERATEMANA]= 0;
  rec.damage_type                  = 2;
  rec.senses                       = 1 | 2 | 4; // SEE | HEAR | SMELL
  rec.senses_range                 = 2000;

  if(registry != nullptr)
    applyArchetypeRecordFields(rec, instance, resolveNpcArchetype(instance), false);
  }

std::shared_ptr<NpcInstance> ModGameRules::makeDefaultNpcInstance(size_t instance) const {
  auto rec = std::make_shared<NpcInstance>();
  rec->setRecordIdentity((instance == size_t(-1)) ? 0u : uint32_t(instance));
  populateDefaultNpcRecord(*rec, instance);
  return rec;
  }

std::shared_ptr<NpcRecord> ModGameRules::makeDefaultNpcRecord(size_t instance) const {
  return makeDefaultNpcInstance(instance);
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

ScriptFn ModGameRules::resolveFunctionNoSlow(std::string_view name) const {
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

void ModGameRules::rebuildPerceptionFnCache() const {
  HotPath::Event ev;
  for(size_t i = 0; i < cachedPerceptionFns.size(); ++i) {
    const auto pfn = static_cast<RpgPerceptionRuntime::PerceptionFn>(i);
    ScriptFn fn = resolveFunctionNoSlow(RpgPerceptionRuntime::functionName(pfn));
    if(!fn.isValid())
      fn = ScriptFn(RpgPerceptionRuntime::PerceptionFnIdBase + i);
    cachedPerceptionFns[i] = fn;
    }
  cachedPerceptionCatalogRev = (storyProgramRunner && storyProgramRunner->isLoaded())
      ? storyProgramRunner->catalogRevision()
      : 0u;
  cachedPerceptionRoutineRev = routineTable.revision();
  cachedPerceptionFnsValid = true;
  }

const RpgPerceptionRuntime::PerceptionFnTable& ModGameRules::perceptionFnTable() const {
  const uint64_t rev = (storyProgramRunner && storyProgramRunner->isLoaded())
      ? storyProgramRunner->catalogRevision()
      : 0u;
  if(!cachedPerceptionFnsValid || cachedPerceptionCatalogRev != rev ||
     cachedPerceptionRoutineRev != routineTable.revision())
    rebuildPerceptionFnCache();
  return cachedPerceptionFns;
  }

ScriptFn ModGameRules::findFunction(std::string_view name) {
  HotPath::slow("GameRules::findFunction");
  return resolveFunctionNoSlow(name);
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
  if(!config.playerArchetype.empty() && id == kPlayerSymbolId)
    return true;
  return resolveNpcArchetype(id) != nullptr;
  }

namespace {

bool recordsEqualIgnoringOverrides(const NpcRecord& a, const NpcRecord& b) {
  return a.id == b.id &&
         a.slot == b.slot &&
         a.effect == b.effect &&
         a.type == b.type &&
         a.flags == b.flags &&
         a.damage_type == b.damage_type &&
         a.guild == b.guild &&
         a.level == b.level &&
         a.fight_tactic == b.fight_tactic &&
         a.voice == b.voice &&
         a.voice_pitch == b.voice_pitch &&
         a.body_mass == b.body_mass &&
         a.daily_routine == b.daily_routine &&
         a.start_aistate == b.start_aistate &&
         a.spawnpoint == b.spawnpoint &&
         a.spawn_delay == b.spawn_delay &&
         a.exp == b.exp &&
         a.exp_next == b.exp_next &&
         a.lp == b.lp &&
         a.bodystate_interruptable_override == b.bodystate_interruptable_override &&
         a.no_focus == b.no_focus &&
         std::equal(std::begin(a.name), std::end(a.name), std::begin(b.name)) &&
         std::equal(std::begin(a.attribute), std::end(a.attribute), std::begin(b.attribute)) &&
         std::equal(std::begin(a.hitchance), std::end(a.hitchance), std::begin(b.hitchance)) &&
         std::equal(std::begin(a.damage), std::end(a.damage), std::begin(b.damage)) &&
         std::equal(std::begin(a.mission), std::end(a.mission), std::begin(b.mission)) &&
         std::equal(std::begin(a.aivar), std::begin(a.aivar) + 19, std::begin(b.aivar)) &&
         std::equal(std::begin(a.aivar) + 20, std::end(a.aivar), std::begin(b.aivar) + 20);
  }

} // namespace

std::shared_ptr<NpcInstance> ModGameRules::getOrCreateNpcTemplate(uint32_t key) {
  if(auto it = npcTemplateCache.find(key); it != npcTemplateCache.end())
    return it->second;
  auto rec = makeDefaultNpcInstance(size_t(key));
  if(rec->damage_type == 0)
    rec->damage_type = 2;
  if(const NpcArchetypeDef* arch = resolveNpcArchetype(size_t(key));
     arch != nullptr && !isPlayerInstanceId(size_t(key))) {
    if(!arch->dailyRoutine.empty()) {
      if(const ScriptFn rtnId = routineTable.findRoutineId(arch->dailyRoutine); rtnId.isValid())
        rec->daily_routine = int32_t(rtnId.ptr);
      }
    if(!arch->startAiState.empty()) {
      if(const ScriptFn stInit = routineTable.findStateInit(arch->startAiState); stInit.isValid())
        rec->start_aistate = int32_t(stInit.ptr);
      }
    }
  rec->setRecordIdentity(key);
  rec->setImmutableTemplate(true);
  npcTemplateCache.emplace(key, rec);
  return rec;
  }

auto ModGameRules::npcRecord(size_t id) -> std::shared_ptr<NpcRecord> {
  if(id == size_t(-1))
    return nullptr;
  for(const auto& [recPtr, ownerPtr] : npcOwners) {
    if(ownerPtr != nullptr && ownerPtr->instanceSymbol() == id)
      return ownerPtr->handlePtr();
    }
  if(!isPlayerInstanceId(id) && resolveNpcArchetype(id) != nullptr)
    return getOrCreateNpcTemplate(uint32_t(id));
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
  if(instance == size_t(-1)) {
    kind = 0u;
    if(!emptyNpcTemplate) {
      emptyNpcTemplate = makeDefaultNpcInstance(size_t(-1));
      emptyNpcTemplate->setRecordIdentity(0u);
      emptyNpcTemplate->setImmutableTemplate(true);
      }
    return emptyNpcTemplate;
    }

  kind = uint32_t(instance);
  const bool mustDetach = isPlayerInstanceId(instance) ||
                          (storyProgramRunner && storyProgramRunner->isLoaded() &&
                           storyProgramRunner->ownedInstance(kind) != nullptr);
  if(!mustDetach && resolveNpcArchetype(instance) != nullptr)
    return getOrCreateNpcTemplate(kind);

  auto rec = makeDefaultNpcInstance(instance);
  if(!waypoint.empty())
    rec->wp = std::string(waypoint);
  rec->setRecordIdentity(kind);
  rec->setImmutableTemplate(false);
  rec->user_ptr = &owner;
  npcOwners[rec.get()] = &owner;
  bindNpc(rec);
  return rec;
  }

uint32_t ModGameRules::initializeInstanceNpc(Npc& npc, size_t instance) {
  const uint32_t kind = (instance == size_t(-1)) ? 0u : uint32_t(instance);
  if(registry == nullptr)
    return kind;

  const bool isPlayer = isPlayerInstanceId(instance) || npc.isPlayer();
  const NpcArchetypeDef* arch = resolveNpcArchetype(instance);
  if(arch == nullptr)
    return kind;

  const NpcRecord& cur = npc.handle();
  if(npc.instanceSymbol() != kind || static_cast<const NpcInstance&>(cur).symbol_index() != kind) {
    NpcRecord& mut = npc.mutableHandle();
    static_cast<NpcInstance&>(mut).setRecordIdentity(kind);
    applyArchetypeRecordFields(mut, instance, arch, true);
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
        npc.setVisual(vis);
        npc.setVisualBody(0, 0, 0, 0, vis, "");
        npc.setAnim(Npc::Anim::Idle);
        } else {
        vis = vis.substr(0, vis.size() - 4) + ".3DS";
        npc.setVisualBody(0, 0, 0, 0, vis, "");
        }
      }
    else if(ext == ".3ds" || ext == ".mrm") {
      npc.setVisualBody(0, 0, 0, 0, vis, "");
      } else {
      npc.setVisual(vis);
      }
    }
  if(arch->visual.hasVisual) {
    if(!arch->visual.bodyMesh.empty() || !arch->visual.headMesh.empty()) {
      npc.setVisualBody(arch->visual.headTex, arch->visual.teethTex,
                         arch->visual.bodyTex, arch->visual.bodyTexColor,
                         arch->visual.bodyMesh, arch->visual.headMesh);
      }
    if(arch->visual.hasScale)
      npc.setScale(arch->visual.scale.x, arch->visual.scale.y, arch->visual.scale.z);
    if(arch->visual.fatness != 0.f)
      npc.setFatness(arch->visual.fatness);
    for(const auto& ov : arch->visual.overlays)
      npc.addOverlay(ov, 0);
    }

  for(const auto& [talentIdx, skillLvl] : arch->talents) {
    if(talentIdx >= 0 && talentIdx < TALENT_MAX_G2)
      npc.setTalentSkill(Talent(talentIdx), skillLvl);
    }

  if(arch->hasHitChance && isHumanGuild(arch->guild)) {
    auto applyWeaponOverlay = [&](Talent t, int32_t pct, const char* t1, const char* t2) {
      if(arch->talents.contains(int32_t(t)))
        return;
      if(pct >= 60)      npc.addOverlay(t2, 0);
      else if(pct >= 30) npc.addOverlay(t1, 0);
      };
    applyWeaponOverlay(TALENT_1H,       arch->hitChance[0], "HUMANS_1HST1.MDS", "HUMANS_1HST2.MDS");
    applyWeaponOverlay(TALENT_2H,       arch->hitChance[1], "HUMANS_2HST1.MDS", "HUMANS_2HST2.MDS");
    applyWeaponOverlay(TALENT_BOW,      arch->hitChance[2], "HUMANS_BOWT1.MDS", "HUMANS_BOWT2.MDS");
    applyWeaponOverlay(TALENT_CROSSBOW, arch->hitChance[3], "HUMANS_CBOWT1.MDS", "HUMANS_CBOWT2.MDS");
    }

  for(const auto& itemId : arch->equipment) {
    if(auto rtId = registry->runtimeIdOfItem(itemId)) {
      if(npc.itemCount(*rtId) == 0)
        npc.addItem(*rtId, 1);
      npc.useItem(*rtId, Item::NSLOT, true);
      }
    }
  for(const auto& entry : arch->inventory) {
    if(entry.count == 0)
      continue;
    if(auto rtId = registry->runtimeIdOfItem(entry.itemId))
      npc.addItem(*rtId, entry.count);
    }
  if(arch->ambientInv && !npcInventoryReplacedIds.contains(arch->id) &&
     registry->rules().ambientInv.randomBound > 0) {
    const auto& amb = registry->rules().ambientInv;
    const uint32_t roll = rand(uint32_t(amb.randomBound), &npc);
    const auto gIt = amb.guilds.find(npc.handle().guild);
    const auto& rolls = (gIt != amb.guilds.end()) ? gIt->second : amb.fallback;
    if(roll < rolls.size()) {
      for(const auto& entry : rolls[roll]) {
        if(entry.count == 0)
          continue;
        if(auto rtId = registry->runtimeIdOfItem(entry.itemId))
          npc.addItem(*rtId, entry.count);
        }
      }
    }
  if(arch->fistMode)
    npc.setToFistMode();
  if(!arch->fightModeWeapon.empty()) {
    if(auto rtId = registry->runtimeIdOfItem(arch->fightModeWeapon))
      npc.setToFightMode(*rtId);
    }
  if(arch->attitude.has_value())
    npc.setAttitude(Attitude(*arch->attitude));
  if(arch->tempAttitude.has_value())
    npc.setTempAttitude(Attitude(*arch->tempAttitude));
  if(!isPlayer) {
    if(!arch->dailyRoutine.empty()) {
      if(const ScriptFn rtnId = routineTable.findRoutineId(arch->dailyRoutine); rtnId.isValid()) {
        if(npc.handle().daily_routine != int32_t(rtnId.ptr))
          npc.mutableHandle().daily_routine = int32_t(rtnId.ptr);
        routineTable.applyRoutineToNpc(npc.world(), npc, rtnId);
        } else {
        routineTable.applyNpcInitialRoutine(npc.world(), npc, arch->id, arch->routine);
        }
      } else {
      routineTable.applyNpcInitialRoutine(npc.world(), npc, arch->id, arch->routine);
      }
    if(!arch->startAiState.empty()) {
      if(const ScriptFn stInit = routineTable.findStateInit(arch->startAiState); stInit.isValid()) {
        if(npc.handle().start_aistate != int32_t(stInit.ptr))
          npc.mutableHandle().start_aistate = int32_t(stInit.ptr);
        }
      }
    }
  return kind;
  }

auto ModGameRules::loadNpc(Serialize& fin, Npc* owner, uint32_t& kind) -> std::shared_ptr<NpcRecord> {
  uint32_t symbol = 0;
  fin.read(symbol);
  const uint32_t originalSymbol = symbol;
  if(config.remapSavedNpcId)
    symbol = config.remapSavedNpcId(originalSymbol);
  kind = symbol;

  if(!loadNpcScratch)
    loadNpcScratch = std::make_shared<NpcInstance>();
  else
    *loadNpcScratch = NpcInstance{};
  loadNpcScratch->setRecordIdentity(kind);
  fin.readNpc(*loadNpcScratch);

  const bool mustDetach = (owner == nullptr) ||
                          isPlayerInstanceId(kind) ||
                          (storyProgramRunner && storyProgramRunner->isLoaded() &&
                           storyProgramRunner->ownedInstance(kind) != nullptr);
  if(!mustDetach && resolveNpcArchetype(kind) != nullptr) {
    auto tmpl = getOrCreateNpcTemplate(kind);
    if(recordsEqualIgnoringOverrides(static_cast<const NpcRecord&>(*loadNpcScratch),
                                     static_cast<const NpcRecord&>(*tmpl))) {
      return tmpl;
      }
    }

  auto rec = std::make_shared<NpcInstance>();
  static_cast<NpcRecord&>(*rec) = static_cast<const NpcRecord&>(*loadNpcScratch);
  rec->setRecordIdentity(kind);
  rec->setImmutableTemplate(false);
  if(owner != nullptr) {
    rec->user_ptr = owner;
    npcOwners[rec.get()] = owner;
    }
  bindNpc(rec);
  return rec;
  }

auto ModGameRules::cloneNpc(const NpcRecord& src, Npc& owner, uint32_t kind) -> std::shared_ptr<NpcRecord> {
  auto rec = std::make_shared<NpcInstance>();
  static_cast<NpcRecord&>(*rec) = src;
  rec->setRecordIdentity(kind == uint32_t(-1) ? 0u : kind);
  rec->setImmutableTemplate(false);
  rec->user_ptr = &owner;
  npcOwners[rec.get()] = &owner;
  return rec;
  }

const NpcRecord* ModGameRules::lastLoadedNpcScratch() const {
  return loadNpcScratch.get();
  }

void ModGameRules::bindNpc(const std::shared_ptr<NpcRecord>& rec) {
  if(!storyProgramRunner || !storyProgramRunner->isLoaded() || !rec)
    return;
  auto inst = std::static_pointer_cast<NpcInstance>(rec);
  if(inst->isImmutableTemplate())
    return;
  if(auto* alias = storyProgramRunner->ownedInstance(inst->symbol_index()))
    *alias = std::move(inst);
  }

auto ModGameRules::copyNpc(const std::shared_ptr<NpcRecord>& npc) -> std::shared_ptr<NpcRecord> {
  if(!npc)
    return nullptr;
  auto copy = std::make_shared<NpcInstance>();
  static_cast<NpcRecord&>(*copy) = *npc;
  copy->setRecordIdentity(static_cast<const NpcInstance*>(npc.get())->symbol_index());
  copy->setImmutableTemplate(false);
  return copy;
  }

void ModGameRules::restoreNpc(const std::shared_ptr<NpcRecord>& dst, const std::shared_ptr<NpcRecord>& src, Npc& owner) {
  if(dst && src) {
    *dst = *src;
    auto* dstInst = static_cast<NpcInstance*>(dst.get());
    const auto* srcInst = static_cast<const NpcInstance*>(src.get());
    dstInst->setRecordIdentity(srcInst->symbol_index());
    dstInst->setImmutableTemplate(false);
    dstInst->user_ptr = &owner;
    npcOwners[dst.get()] = &owner;
    }
  }

void ModGameRules::detachNpc(const std::shared_ptr<NpcRecord>& npc, Npc& owner) {
  if(npc) {
    auto* inst = static_cast<NpcInstance*>(npc.get());
    if(!inst->isImmutableTemplate()) {
      if(inst->user_ptr == &owner)
        inst->user_ptr = nullptr;
      auto it = npcOwners.find(npc.get());
      if(it != npcOwners.end() && it->second == &owner)
        npcOwners.erase(it);
      }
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

namespace {

bool itemRecordsEqual(const ItemRecord& a, const ItemRecord& b) {
  return a.id == b.id && a.hp == b.hp && a.hp_max == b.hp_max && a.main_flag == b.main_flag &&
         a.flags == b.flags && a.weight == b.weight && a.value == b.value &&
         a.damage_type == b.damage_type && a.damage_total == b.damage_total &&
         a.wear == b.wear && a.nutrition == b.nutrition &&
         a.magic == b.magic && a.on_equip == b.on_equip && a.on_unequip == b.on_unequip &&
         a.owner == b.owner && a.owner_guild == b.owner_guild && a.disguise_guild == b.disguise_guild &&
         a.visual_skin == b.visual_skin && a.material == b.material &&
         a.munition == b.munition && a.spell == b.spell && a.range == b.range && a.mag_circle == b.mag_circle &&
         a.inv_zbias == b.inv_zbias && a.inv_rot_x == b.inv_rot_x && a.inv_rot_y == b.inv_rot_y &&
         a.inv_rot_z == b.inv_rot_z && a.inv_animate == b.inv_animate &&
         std::equal(std::begin(a.damage), std::end(a.damage), std::begin(b.damage)) &&
         std::equal(std::begin(a.protection), std::end(a.protection), std::begin(b.protection)) &&
         std::equal(std::begin(a.cond_atr), std::end(a.cond_atr), std::begin(b.cond_atr)) &&
         std::equal(std::begin(a.cond_value), std::end(a.cond_value), std::begin(b.cond_value)) &&
         std::equal(std::begin(a.change_atr), std::end(a.change_atr), std::begin(b.change_atr)) &&
         std::equal(std::begin(a.change_value), std::end(a.change_value), std::begin(b.change_value)) &&
         std::equal(std::begin(a.on_state), std::end(a.on_state), std::begin(b.on_state)) &&
         std::equal(std::begin(a.count), std::end(a.count), std::begin(b.count)) &&
         a.name == b.name && a.name_id == b.name_id &&
         a.visual == b.visual && a.visual_change == b.visual_change &&
         a.effect == b.effect && a.scheme_name == b.scheme_name && a.description == b.description &&
         std::equal(std::begin(a.text), std::end(a.text), std::begin(b.text));
  }

} // namespace

std::shared_ptr<ItemInstance> ModGameRules::getOrCreateItemTemplate(uint32_t key) {
  if(auto it = itemTemplateCache.find(key); it != itemTemplateCache.end())
    return it->second;
  auto rec = std::make_shared<ItemInstance>();
  if(registry != nullptr) {
    if(const auto* arch = registry->findItemByRuntimeId(key)) {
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
  rec->setRecordIdentity(key);
  rec->setImmutableTemplate(true);
  itemTemplateCache.emplace(key, rec);
  return rec;
  }

auto ModGameRules::createItem(Item& /*owner*/, size_t instance, uint32_t& kind) -> std::shared_ptr<ItemRecord> {
  kind = (instance == size_t(-1)) ? 0u : uint32_t(instance);
  return getOrCreateItemTemplate(kind);
  }

auto ModGameRules::createItem(size_t instance) -> std::shared_ptr<ItemRecord> {
  const uint32_t key = (instance == size_t(-1)) ? 0u : uint32_t(instance);
  return getOrCreateItemTemplate(key);
  }

auto ModGameRules::loadItem(Serialize& fin, Item& owner, uint32_t& kind) -> std::shared_ptr<ItemRecord> {
  uint32_t symbol = 0;
  fin.read(symbol);
  const uint32_t originalSymbol = symbol;
  if(config.remapSavedItemId)
    symbol = config.remapSavedItemId(originalSymbol);
  if(isItemDisabledOrRemoved(symbol)) {
    fin.readItem(loadItemScratch);
    kind = uint32_t(-1);
    if(!emptyItemTemplate) {
      emptyItemTemplate = std::make_shared<ItemInstance>();
      emptyItemTemplate->setRecordIdentity(0u);
      emptyItemTemplate->setImmutableTemplate(true);
      }
    return emptyItemTemplate;
    }
  kind = symbol;
  fin.readItem(loadItemScratch);
  auto tmpl = getOrCreateItemTemplate(symbol);
  if(itemRecordsEqual(static_cast<const ItemRecord&>(*tmpl), loadItemScratch))
    return tmpl;
  auto rec = std::make_shared<ItemInstance>();
  static_cast<ItemRecord&>(*rec) = loadItemScratch;
  rec->setRecordIdentity(symbol);
  rec->user_ptr = &owner;
  return rec;
  }

auto ModGameRules::cloneItem(const ItemRecord& src, Item& owner, uint32_t kind) -> std::shared_ptr<ItemRecord> {
  auto rec = std::make_shared<ItemInstance>();
  static_cast<ItemRecord&>(*rec) = src;
  rec->setRecordIdentity(kind == uint32_t(-1) ? 0u : kind);
  rec->user_ptr = &owner;
  return rec;
  }

void ModGameRules::attachItem(const std::shared_ptr<ItemRecord>& rec, Item& owner) {
  if(!rec)
    return;
  auto* inst = static_cast<ItemInstance*>(rec.get());
  if(!inst->isImmutableTemplate())
    inst->user_ptr = &owner;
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

} // namespace modkit
