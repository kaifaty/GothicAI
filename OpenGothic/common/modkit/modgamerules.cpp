#include "modgamerules.h"

#include "game/gamehost.h"
#include "game/serialize.h"
#include "game/storyscripthost.h"
#include "graphics/mesh/lipsync.h"
#include "resources.h"
#include "world/benchhooks.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "world/worldsound.h"

#include <algorithm>
#include <cctype>
#include <cmath>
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
      const std::string audioCue = resolveModAudioCue(text);
      uint64_t dt = 0;
      std::shared_ptr<LipSync::Track> voice;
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

  fNorm  = makeFocus(800.f,  300.f, 350.f, 60.f);
  fMelee = makeFocus(1000.f, 200.f, 250.f, 65.f);
  fRange = makeFocus(3500.f, 200.f, 250.f, 35.f);
  fMage  = makeFocus(2500.f, 200.f, 250.f, 45.f);

  perRanges = PerDist{};
  for(auto& r : perRanges.range)
    r = 1500;
  }

void ModGameRules::setContentRegistry(const ContentRegistry* reg) {
  registry = reg;
  guildTable.rebuild(
      (registry != nullptr && registry->hasGuildRules()) ? &registry->guildRules() : nullptr,
      registry != nullptr ? &registry->modAttitudeOverrides() : nullptr);
  routineTable.rebuild(registry, {}, true);
  storyRuntime.setRegistry(registry);
  perRanges = PerDist{};
  for(auto& r : perRanges.range)
    r = 1500;
  if(registry != nullptr && !registry->perceptionRanges().empty()) {
    for(const auto& [k, v] : registry->perceptionRanges()) {
      if(k == "default" || k == "*") {
        for(auto& r : perRanges.range)
          r = v;
        }
      }
    }
  }

std::string ModGameRules::normalizeSymbol(std::string_view name) const {
  std::string out(name);
  for(auto& c : out)
    c = char(std::toupper(static_cast<unsigned char>(c)));
  return out;
  }

std::shared_ptr<NpcRecord> ModGameRules::makeDefaultNpcRecord(size_t instance) const {
  auto rec = std::make_shared<NpcRecord>();
  rec->id                           = int32_t(instance);
  rec->name[0]                      = (instance == kPlayerSymbolId) ? "Hero" : "Adventurer";
  rec->guild                        = 1;
  rec->level                        = (instance == kPlayerSymbolId && registry != nullptr && registry->rules().progression.allowLevelZero) ? 0 : 1;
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

  auto applyAttrs = [&](const std::map<std::string, int32_t>& attrs) {
    auto get = [&](const char* k, int32_t def) {
      auto it = attrs.find(k);
      return it != attrs.end() ? it->second : def;
      };
    rec->attribute[ATR_HITPOINTS]    = get("hp",       rec->attribute[ATR_HITPOINTS]);
    rec->attribute[ATR_HITPOINTSMAX] = get("hp_max",   rec->attribute[ATR_HITPOINTS]);
    rec->attribute[ATR_MANA]         = get("mana",     rec->attribute[ATR_MANA]);
    rec->attribute[ATR_MANAMAX]      = get("mana_max", rec->attribute[ATR_MANA]);
    rec->attribute[ATR_STRENGTH]     = get("str",      rec->attribute[ATR_STRENGTH]);
    rec->attribute[ATR_DEXTERITY]    = get("dex",      rec->attribute[ATR_DEXTERITY]);
    };

  if(registry != nullptr) {
    if(instance == kPlayerSymbolId && registry->hasCustomRules()) {
      applyAttrs(registry->rules().startAttrs);
      }
    else if(instance != kPlayerSymbolId && instance != size_t(-1)) {
      if(const auto* arch = registry->findNpcByRuntimeId(uint32_t(instance))) {
        rec->name[0]      = arch->name.empty() ? arch->id : arch->name;
        rec->guild        = int32_t(std::min<uint32_t>(arch->guild, GuildRecord::count - 1));
        rec->level        = arch->level;
        rec->fight_tactic = arch->fightTactic;
        applyAttrs(arch->attrs);
        auto setProt = [&](const char* k, Protection p) {
          if(auto it = arch->protections.find(k); it != arch->protections.end())
            rec->protection[p] = it->second;
          };
        setProt("edge",  PROT_EDGE);
        setProt("blunt", PROT_BLUNT);
        setProt("point", PROT_POINT);
        setProt("fire",  PROT_FIRE);
        setProt("magic", PROT_MAGIC);
        setProt("fall",  PROT_FALL);
        }
      }
    }
  return rec;
  }

size_t ModGameRules::findSymbolIndex(std::string_view name) {
  if(name.empty())
    return size_t(-1);
  if(registry != nullptr) {
    if(auto id = registry->runtimeIdOfNpc(name))
      return size_t(*id);
    if(auto id = registry->runtimeIdOfItem(name))
      return size_t(*id);
    }
  const std::string key = normalizeSymbol(name);
  if(auto it = symbolToId.find(key); it != symbolToId.end())
    return it->second;
  return size_t(-1);
  }

std::string_view ModGameRules::symbolName(size_t id) {
  if(registry != nullptr && id != size_t(-1)) {
    if(id >= ContentRegistry::ModNpcIdBase) {
      if(const auto* npc = registry->findNpcByRuntimeId(uint32_t(id)))
        return npc->id;
      }
    else if(id >= ContentRegistry::ModItemIdBase) {
      if(const auto* item = registry->findItemByRuntimeId(uint32_t(id)))
        return item->id;
      }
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
  return routineTable.findPhaseFunction(name);
  }

int32_t ModGameRules::intSymbol(std::string_view, int32_t fallback) {
  return fallback;
  }

std::string_view ModGameRules::stringSymbol(std::string_view) {
  return {};
  }

bool ModGameRules::isNpcInstance(size_t id) {
  if(id == kPlayerSymbolId)
    return true;
  return registry != nullptr && id != size_t(-1) &&
         registry->findNpcByRuntimeId(uint32_t(id)) != nullptr;
  }

auto ModGameRules::npcRecord(size_t id) -> std::shared_ptr<NpcRecord> {
  if(id == size_t(-1))
    return nullptr;
  return makeDefaultNpcRecord(id);
  }

size_t ModGameRules::goldItemId() const {
  if(registry != nullptr) {
    if(!registry->rules().trade.currencyItem.empty()) {
      if(auto id = registry->runtimeIdOfItem(registry->rules().trade.currencyItem))
        return size_t(*id);
      }
    if(auto id = registry->runtimeIdOfItem("base_gothic:itmi_gold"))
      return size_t(*id);
    }
  return size_t(-1);
  }

std::string_view ModGameRules::currencyName() const {
  if(registry != nullptr) {
    const size_t gid = goldItemId();
    if(gid != size_t(-1)) {
      if(const auto* it = registry->findItemByRuntimeId(uint32_t(gid)); it != nullptr && !it->record.name.empty())
        return it->record.name;
      }
    }
  return "Gold";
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
  npcOwners[rec.get()] = &owner;
  return rec;
  }

uint32_t ModGameRules::initializeInstanceNpc(const std::shared_ptr<NpcRecord>& rec, size_t instance) {
  const uint32_t kind = (instance == size_t(-1)) ? 0u : uint32_t(instance);
  if(registry == nullptr || !rec)
    return kind;
  Npc* npc = findNpc(rec.get());
  if(npc == nullptr)
    return kind;

  const NpcArchetypeDef* arch = nullptr;
  if(instance == kPlayerSymbolId)
    arch = registry->findNpc(config.playerArchetype);
  else if(instance != size_t(-1))
    arch = registry->findNpcByRuntimeId(uint32_t(instance));
  if(arch == nullptr)
    return kind;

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
  if(instance != kPlayerSymbolId)
    routineTable.applyNpcInitialRoutine(npc->world(), *npc, arch->id, arch->routine);
  return kind;
  }

auto ModGameRules::loadNpc(Serialize& fin, Npc* owner, uint32_t& kind) -> std::shared_ptr<NpcRecord> {
  auto rec = std::make_shared<NpcRecord>();
  uint32_t symbol = 0;
  fin.read(symbol);
  const uint32_t originalSymbol = symbol;
  const bool savedAsModNpc = (originalSymbol >= ContentRegistry::ModNpcIdBase);
  if(config.remapSavedNpcId)
    symbol = config.remapSavedNpcId(originalSymbol);
  kind = symbol;
  fin.readNpc(*rec, savedAsModNpc ? Serialize::RecordSource::Mod : Serialize::RecordSource::Gothic);
  if(owner != nullptr)
    npcOwners[rec.get()] = owner;
  return rec;
  }

void ModGameRules::bindNpc(const std::shared_ptr<NpcRecord>&) {}

auto ModGameRules::copyNpc(const std::shared_ptr<NpcRecord>& npc) -> std::shared_ptr<NpcRecord> {
  if(!npc)
    return nullptr;
  return std::make_shared<NpcRecord>(*npc);
  }

void ModGameRules::restoreNpc(const std::shared_ptr<NpcRecord>& dst, const std::shared_ptr<NpcRecord>& src, Npc& owner) {
  if(dst && src) {
    *dst = *src;
    npcOwners[dst.get()] = &owner;
    }
  }

void ModGameRules::detachNpc(const std::shared_ptr<NpcRecord>& npc, Npc& owner) {
  if(npc) {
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
  auto it = npcOwners.find(npc);
  return it != npcOwners.end() ? it->second : nullptr;
  }

auto ModGameRules::createItem(Item&, size_t instance, uint32_t& kind) -> std::shared_ptr<ItemRecord> {
  kind = (instance == size_t(-1)) ? 0u : uint32_t(instance);
  return createItem(instance);
  }

auto ModGameRules::createItem(size_t instance) -> std::shared_ptr<ItemRecord> {
  if(registry != nullptr && instance != size_t(-1)) {
    if(const auto* arch = registry->findItemByRuntimeId(uint32_t(instance)))
      return std::make_shared<ItemRecord>(arch->record);
    }
  return std::make_shared<ItemRecord>();
  }

auto ModGameRules::loadItem(Serialize& fin, Item&, uint32_t& kind) -> std::shared_ptr<ItemRecord> {
  uint32_t symbol = 0;
  fin.read(symbol);
  const uint32_t originalSymbol = symbol;
  const bool savedAsModItem = (originalSymbol >= ContentRegistry::ModItemIdBase);
  if(config.remapSavedItemId)
    symbol = config.remapSavedItemId(originalSymbol);
  kind = symbol;
  auto rec = createItem(symbol);
  fin.readItem(*rec, savedAsModItem ? Serialize::RecordSource::Mod : Serialize::RecordSource::Gothic);
  return rec;
  }

void ModGameRules::attachItem(const std::shared_ptr<ItemRecord>&, Item&) {}

void ModGameRules::setInstanceNPC(std::string_view name, Npc& npc) {
  namedNpcs[normalizeSymbol(name)] = &npc;
  }

void ModGameRules::setInstanceItem(Npc&, size_t) {}

const AiState& ModGameRules::aiState(ScriptFn id) {
  if(const auto* st = routineTable.findAiState(id))
    return *st;
  return emptyState;
  }

void ModGameRules::invokeState(const std::shared_ptr<NpcRecord>& actor, const std::shared_ptr<NpcRecord>& other,
                               const char* name) {
  if(name == nullptr || *name == '\0')
    return;
  const ScriptFn fn = routineTable.findPhaseFunction(name);
  if(fn.isValid())
    invokeState(findNpc(actor.get()), findNpc(other.get()), nullptr, fn);
  }

int ModGameRules::invokeState(Npc* npc, Npc* /*other*/, Npc* /*victim*/, ScriptFn fn) {
  if(npc == nullptr || !fn.isValid())
    return 0;
  if(routineTable.hasRoutine(fn)) {
    routineTable.applyRoutineToNpc(npc->world(), *npc, fn);
    return 0;
    }
  if(routineTable.hasPhase(fn)) {
    RpgRoutineRuntime::RunCallbacks cb;
    cb.createItem = [npc](int32_t itemId) {
      if(itemId > 0)
        npc->addItem(uint32_t(itemId), 1);
      };
    cb.onEnter = routineEnterFn;
    cb.onExit  = routineExitFn;
    return routineTable.runPhase(npc->world(), *npc, fn, cb);
    }
  return 0;
  }

const ActivityEvents::Record* ModGameRules::eventActivity(ScriptFn init) {
  return routineTable.eventActivity(init);
  }

void ModGameRules::runActivityGesture(Npc& npc, const ActivityEvents::Record& activity) {
  auto randFn = [this](uint32_t max, const Npc* actor) { return rand(max, actor); };
  routineTable.runActivityGesture(npc, activity, randFn);
  }

bool ModGameRules::routineTimerDue(const Npc& npc, ScriptFn loop) const {
  return routineTable.routineTimerDue(npc, loop);
  }

std::optional<gtime> ModGameRules::monsterRoutineWindowEnd(const Npc& npc, ScriptFn loop, gtime now) const {
  return routineTable.monsterRoutineWindowEnd(npc, loop, now);
  }

bool ModGameRules::exchangeNpcRoutine(Npc& npc, std::string_view routineName) {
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

RpgEffectEnv ModGameRules::makeEffectEnv(World& wrld) const {
  RpgEffectEnv env;
  env.registry           = registry;
  env.modHost            = wrld.modHost();
  env.documentSink       = documentSink;
  env.mapSink            = mapSink;
  env.printScreenHandler = printScreenHandler;
  return env;
  }

void ModGameRules::onUseItem(Npc& npc, Item& item) {
  if(registry == nullptr)
    return;
  const auto* arch = registry->findItemByRuntimeId(uint32_t(item.clsId()));
  if(arch == nullptr)
    return;
  itemRuntime.executeUse(npc, item, *arch, makeEffectEnv(npc.world()));
  }

void ModGameRules::onEquipItem(Npc& npc, Item& item, bool equip) {
  if(registry == nullptr)
    return;
  const auto* arch = registry->findItemByRuntimeId(uint32_t(item.clsId()));
  if(arch == nullptr)
    return;
  itemRuntime.executeEquipChange(npc, item, *arch, equip, makeEffectEnv(npc.world()));
  }
int  ModGameRules::invokeCond(Npc&, std::string_view) { return 1; }
void ModGameRules::invokePickLock(Npc&, int, int) {}
void ModGameRules::invokeRefreshAtInsert(Npc&) {}
void ModGameRules::invokeWorldTrigger(std::string_view fn) {
  if(worldTriggerFn)
    worldTriggerFn(fn);
  }
void ModGameRules::useInteractive(const std::shared_ptr<NpcRecord>&, std::string_view) {}

bool ModGameRules::isDead(const Npc& npc) {
  return npc.attribute(ATR_HITPOINTS) <= 0 || routineTable.isDeadState(npc.currentState());
  }

bool ModGameRules::isUnconscious(const Npc& npc) {
  return routineTable.isUnconsciousState(npc.currentState());
  }

bool ModGameRules::isTalk(const Npc& npc) {
  return routineTable.isTalkState(npc.currentState());
  }

bool ModGameRules::isAttack(const Npc& npc) const {
  return routineTable.isAttackState(npc.currentState());
  }
ScriptFn ModGameRules::playerPercAssessMagic() { return ScriptFn{}; }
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

static bool asciiContainsLower(std::string_view haystack, std::string_view needle) {
  if(needle.empty() || haystack.size() < needle.size())
    return false;
  for(size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
    bool match = true;
    for(size_t j = 0; j < needle.size(); ++j) {
      const char a = char(std::tolower(static_cast<unsigned char>(haystack[i + j])));
      const char b = char(std::tolower(static_cast<unsigned char>(needle[j])));
      if(a != b) {
        match = false;
        break;
        }
      }
    if(match)
      return true;
    }
  return false;
  }

bool ModGameRules::isGuildWolf(uint32_t guild) const {
  if(registry == nullptr)
    return false;
  for(const auto& [id, arch] : registry->npcs()) {
    if(arch.disabled || arch.guild != guild)
      continue;
    if(asciiContainsLower(arch.id, "wolf") || asciiContainsLower(arch.faction, "wolf"))
      return true;
    }
  return false;
  }

bool ModGameRules::isHumanGuild(uint32_t guild) const {
  return guildTraits().has(int64_t(guild), GuildTraits::Human);
  }

bool ModGameRules::isBanditGuild(uint32_t guild) const {
  if(registry == nullptr)
    return false;
  for(const auto& [id, arch] : registry->npcs()) {
    if(arch.disabled || arch.guild != guild)
      continue;
    if(asciiContainsLower(arch.faction, "bandit") || asciiContainsLower(arch.faction, "raider") ||
       asciiContainsLower(arch.id, "bandit") || asciiContainsLower(arch.id, "raider"))
      return true;
    }
  return false;
  }

std::string_view ModGameRules::guildName(uint32_t guild) const {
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
int32_t ModGameRules::directRuneManaCost(int32_t spellId) {
  return SpellRuntime::directRuneManaCost(spellId, registry, modHostPtr);
  }
int ModGameRules::invokeMana(Npc& npc, Npc* target, int mana) {
  return SpellRuntime::evaluateMana(npc, target, mana, false, makeEffectEnv(npc.world()));
  }
int ModGameRules::invokeManaRelease(Npc& npc, Npc* target, int mana) {
  return SpellRuntime::evaluateMana(npc, target, mana, true, makeEffectEnv(npc.world()));
  }
void ModGameRules::invokeSpell(Npc& npc, Npc* target, Item& item) {
  SpellRuntime::executeCast(npc, target, item, makeEffectEnv(npc.world()));
  }
CollideMask ModGameRules::canNpcCollideWithSpell(Npc& npc, Npc* shooter, int32_t spellId) {
  return SpellRuntime::canNpcCollideWithSpell(npc, shooter, spellId, registry);
  }
std::string_view ModGameRules::spellCastAnim(Npc& npc, Item& item) {
  return SpellRuntime::spellCastAnim(npc, item, registry);
  }
int ModGameRules::whirlwindDuration() { return 0; }

AiOuputPipe* ModGameRules::openAiOuput() { return nullPipe.get(); }
AiOuputPipe* ModGameRules::openDlgOuput(Npc& player, Npc& npc) {
  AiOuputPipe* pipe = player.isPlayer()
                          ? GameHost::inst().openDlgOuput(player, npc)
                          : GameHost::inst().openDlgOuput(npc, player);
  return pipe != nullptr ? pipe : nullPipe.get();
  }

auto ModGameRules::dialogChoices(std::shared_ptr<NpcRecord> self, std::shared_ptr<NpcRecord> npc,
                                 const std::vector<uint32_t>&, bool includeImp) -> std::vector<DlgChoice> {
  if(!dialogChoicesFn || !self || !npc)
    return {};
  Npc* plObj  = findNpc(self.get());
  Npc* npcObj = findNpc(npc.get());
  if(plObj == nullptr || npcObj == nullptr)
    return {};
  for(int important = includeImp ? 1 : 0; important >= 0; --important) {
    auto choices = dialogChoicesFn(*plObj, *npcObj, important != 0);
    if(!choices.empty()) {
      std::sort(choices.begin(), choices.end(), [](const DlgChoice& a, const DlgChoice& b) {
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
  std::string_view msg;
  uint32_t         time = 0;
  if(GameHost::inst().externalMessageFn && GameHost::inst().externalMessageFn(id, msg, time))
    return msg;
  return storyRuntime.resolveString(id);
  }
uint32_t ModGameRules::messageTime(std::string_view id) const {
  std::string_view msg;
  uint32_t         time = 0;
  if(GameHost::inst().externalMessageFn && GameHost::inst().externalMessageFn(id, msg, time))
    return time > 0 ? time : 1500u;
  return 1500u;
  }

void ModGameRules::printCannotUseError(Npc&, int32_t, int32_t) { GameHost::inst().emitPrint("Cannot equip item"); }
void ModGameRules::printCannotCastError(Npc&, int32_t, int32_t) { GameHost::inst().emitPrint("Not enough mana"); }
void ModGameRules::printCannotBuyError(Npc&) { GameHost::inst().emitPrint("Not enough gold"); }
void ModGameRules::printMobMissingItem(Npc&) { GameHost::inst().emitPrint("Missing required item"); }
void ModGameRules::printMobAnotherIsUsing(Npc&) { GameHost::inst().emitPrint("Object is in use"); }
void ModGameRules::printMobMissingKey(Npc&) { GameHost::inst().emitPrint("Locked: missing key"); }
void ModGameRules::printMobMissingKeyOrLockpick(Npc&) { GameHost::inst().emitPrint("Locked"); }
void ModGameRules::printMobMissingLockpick(Npc&) { GameHost::inst().emitPrint("Missing lockpick"); }
void ModGameRules::printMobTooFar(Npc&) { GameHost::inst().emitPrint("Too far away"); }
void ModGameRules::printNothingToGet() { GameHost::inst().emitPrint("Nothing to take"); }

uint32_t ModGameRules::rand(uint32_t max, const Npc*) {
  if(max == 0)
    return 0;
  return uint32_t(rng() % max);
  }

std::string ModGameRules::randomState(const Npc*) const {
  std::ostringstream out;
  out << rng;
  return out.str();
  }

void ModGameRules::tick(uint64_t) {}
int  ModGameRules::npcDamDiveTime() { return 30000; }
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
  return ItemEffectRuntime::openMap(player, *registry, mapSink);
  }
void ModGameRules::playerHotLamePotion(Npc& player) {
  if(registry != nullptr)
    ItemEffectRuntime::pickHotkeyPotion(player, "mana", *registry);
  }
void ModGameRules::playerHotLameHeal(Npc& player) {
  if(registry != nullptr)
    ItemEffectRuntime::pickHotkeyPotion(player, "hp", *registry);
  }
void ModGameRules::onWldItemRemoved(const Item&) {}
void ModGameRules::fixNpcPosition(Npc&, float, float) {}
void ModGameRules::startupFloorForget(Npc&) {}
void ModGameRules::startupFloorBeforeResetMove(Npc&, const Tempest::Vec3&) {}
void ModGameRules::startupFloorBeforeKeep(Npc&) {}
std::array<int32_t, 3> ModGameRules::storyNpcTypes() { return {0, 0, 0}; }
size_t ModGameRules::scriptStatePayloadSize() const { return 0; }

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
void ModGameRules::saveEffectState(Serialize& fout) const {
  itemRuntime.save(fout);
  }
void ModGameRules::loadEffectState(Serialize& fin) {
  itemRuntime.load(fin);
  }

} // namespace modkit
