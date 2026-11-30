#include "modgamerules.h"

#include "game/gamehost.h"
#include "game/serialize.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

namespace modkit {

namespace {

class NullAiOutputPipe final : public AiOuputPipe {
  public:
    bool output(Npc&, std::string_view) override { return true; }
    bool outputSvm(Npc&, std::string_view, std::string_view, Npc*) override { return true; }
    bool outputOv(Npc&, std::string_view, std::string_view, Npc*) override { return true; }
    bool printScr(Npc&, int, std::string_view, int, int, std::string_view) override { return true; }
    bool isFinished() override { return true; }
    bool close() override { return true; }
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
  : config(std::move(cfg)), nullPipe(std::make_unique<NullAiOutputPipe>()), rng(config.rngSeed) {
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

  // Baseline Action-RPG guild traits (0 = None, 1..7 = Humanoid factions, 8..15 = Monsters).
  traits = GuildTraits{};
  traits.none        = GuildNone;
  traits.publicGuild = GuildNone;
  traits.flags.assign(GuildRecord::count, 0);
  for(size_t i = 0; i < 8; ++i)
    traits.flags[i] = GuildTraits::Human | GuildTraits::SinkingBody;
  for(size_t i = 8; i < GuildRecord::count; ++i)
    traits.flags[i] = GuildTraits::Monster;

  // Sensible humanoid locomotion & combat reach defaults for all guild slots.
  guilds = GuildRecord{};
  for(uint32_t i = 0; i < GuildRecord::count; ++i) {
    guilds.water_depth_knee[i]    = 70;
    guilds.water_depth_chest[i]   = 120;
    guilds.jumpup_height[i]       = 200;
    guilds.swim_time[i]           = 10000;
    guilds.dive_time[i]           = 30000;
    guilds.step_height[i]         = 60;
    guilds.jumplow_height[i]      = 110;
    guilds.jumpmid_height[i]      = 170;
    guilds.slide_angle[i]         = 60;
    guilds.slide_angle2[i]        = 5;
    guilds.disable_autoroll[i]    = 0;
    guilds.surface_align[i]       = 0;
    guilds.climb_heading_angle[i] = 50;
    guilds.climb_horiz_angle[i]   = 50;
    guilds.climb_ground_angle[i]  = 50;
    guilds.fight_range_base[i]    = 60;
    guilds.fight_range_fist[i]    = 50;
    guilds.fight_range_g[i]       = 100;
    guilds.fight_range_1hs[i]     = 70;
    guilds.fight_range_1ha[i]     = 70;
    guilds.fight_range_2hs[i]     = 100;
    guilds.fight_range_2ha[i]     = 100;
    guilds.falldown_height[i]     = 500;
    guilds.falldown_damage[i]     = 10;
    guilds.blood_disabled[i]      = 0;
    guilds.blood_max_distance[i]  = 500;
    guilds.blood_amount[i]        = 10;
    guilds.blood_flow[i]          = 0;
    guilds.turn_speed[i]          = 150;
    }

  fNorm  = makeFocus(800.f,  300.f, 350.f, 60.f);
  fMelee = makeFocus(1000.f, 200.f, 250.f, 65.f);
  fRange = makeFocus(3500.f, 200.f, 250.f, 35.f);
  fMage  = makeFocus(2500.f, 200.f, 250.f, 45.f);

  perRanges = PerDist{};
  for(auto& r : perRanges.range)
    r = 1500;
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
  rec->level                        = 1;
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
  return rec;
  }

size_t ModGameRules::findSymbolIndex(std::string_view name) {
  if(name.empty())
    return size_t(-1);
  if(registry != nullptr) {
    if(auto id = registry->runtimeIdOfItem(name))
      return size_t(*id);
    }
  const std::string key = normalizeSymbol(name);
  if(auto it = symbolToId.find(key); it != symbolToId.end())
    return it->second;
  return size_t(-1);
  }

std::string_view ModGameRules::symbolName(size_t id) {
  if(registry != nullptr && id >= ContentRegistry::ModItemIdBase) {
    if(const auto* item = registry->findItemByRuntimeId(uint32_t(id)))
      return item->id;
    }
  if(auto it = idToSymbol.find(id); it != idToSymbol.end())
    return it->second;
  return {};
  }

ScriptFn ModGameRules::findFunction(std::string_view) {
  return ScriptFn{};
  }

int32_t ModGameRules::intSymbol(std::string_view, int32_t fallback) {
  return fallback;
  }

std::string_view ModGameRules::stringSymbol(std::string_view) {
  return {};
  }

bool ModGameRules::isNpcInstance(size_t id) {
  return id == kPlayerSymbolId;
  }

auto ModGameRules::npcRecord(size_t id) -> std::shared_ptr<NpcRecord> {
  if(id == size_t(-1))
    return nullptr;
  return makeDefaultNpcRecord(id);
  }

size_t ModGameRules::goldItemId() const {
  if(registry != nullptr) {
    if(auto id = registry->runtimeIdOfItem("gothic:itmi_gold"))
      return size_t(*id);
    }
  return size_t(-1);
  }

uint32_t ModGameRules::lockPickId() const {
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

uint32_t ModGameRules::initializeInstanceNpc(const std::shared_ptr<NpcRecord>&, size_t instance) {
  return (instance == size_t(-1)) ? 0u : uint32_t(instance);
  }

auto ModGameRules::loadNpc(Serialize& fin, Npc* owner, uint32_t& kind) -> std::shared_ptr<NpcRecord> {
  auto rec = std::make_shared<NpcRecord>();
  uint32_t symbol = 0;
  fin.read(symbol);
  kind = symbol;
  fin.readNpc(*rec);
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
  if(symbol >= ContentRegistry::ModItemIdBase && config.remapSavedItemId)
    symbol = config.remapSavedItemId(symbol);
  kind = symbol;
  auto rec = createItem(symbol);
  fin.readItem(*rec);
  return rec;
  }

void ModGameRules::attachItem(const std::shared_ptr<ItemRecord>&, Item&) {}

void ModGameRules::setInstanceNPC(std::string_view name, Npc& npc) {
  namedNpcs[normalizeSymbol(name)] = &npc;
  }

void ModGameRules::setInstanceItem(Npc&, size_t) {}

const AiState& ModGameRules::aiState(ScriptFn) { return emptyState; }
void ModGameRules::invokeState(const std::shared_ptr<NpcRecord>&, const std::shared_ptr<NpcRecord>&, const char*) {}
int  ModGameRules::invokeState(Npc*, Npc*, Npc*, ScriptFn) { return 0; }
const ActivityEvents::Record* ModGameRules::eventActivity(ScriptFn) { return nullptr; }
void ModGameRules::runActivityGesture(Npc&, const ActivityEvents::Record&) {}
void ModGameRules::invokeItem(Npc*, ScriptFn) {}
int  ModGameRules::invokeCond(Npc&, std::string_view) { return 1; }
void ModGameRules::invokePickLock(Npc&, int, int) {}
void ModGameRules::invokeRefreshAtInsert(Npc&) {}
void ModGameRules::invokeWorldTrigger(std::string_view) {}
void ModGameRules::useInteractive(const std::shared_ptr<NpcRecord>&, std::string_view) {}

bool ModGameRules::isDead(const Npc& npc) {
  return npc.attribute(ATR_HITPOINTS) <= 0;
  }

bool ModGameRules::isUnconscious(const Npc&) { return false; }
bool ModGameRules::isTalk(const Npc&) { return false; }
bool ModGameRules::isAttack(const Npc&) const { return false; }
ScriptFn ModGameRules::playerPercAssessMagic() { return ScriptFn{}; }
const PerDist& ModGameRules::percRanges() const { return perRanges; }

Attitude ModGameRules::personAttitude(const Npc& a, const Npc& b) const {
  if(&a == &b)
    return ATT_FRIENDLY;
  const bool aMonster = traits.has(int32_t(a.guild()), GuildTraits::Monster);
  const bool bMonster = traits.has(int32_t(b.guild()), GuildTraits::Monster);
  if(aMonster != bMonster)
    return ATT_HOSTILE;
  return ATT_NEUTRAL;
  }

bool ModGameRules::isFriendlyFire(const Npc&, const Npc&) const { return false; }

DamageValue ModGameRules::damageValue(Npc& src, Npc& other, const Bullet*, bool isSpell,
                                      const Damage& spellDamage, CollideMask, int) {
  int32_t raw = 0;
  if(isSpell) {
    for(size_t i = 0; i < PROT_MAX; ++i)
      raw += std::max(0, spellDamage.val[i] - other.protection(Protection(i)));
    } else {
    const int32_t atk = std::max(5, src.attribute(ATR_STRENGTH));
    const int32_t def = std::max(0, other.protection(PROT_EDGE));
    raw = std::max(5, atk - def);
    }
  return DamageValue(raw, false);
  }

float ModGameRules::meleeMultiplier(float, float, float, float, size_t) { return 1.f; }

DamageValue ModGameRules::damageFall(Npc& npc, float speed) {
  const float threshold = 1000.f;
  if(speed <= threshold)
    return DamageValue(0, false);
  const int32_t dmg = std::max(0, int32_t((speed - threshold) * 0.08f) - npc.protection(PROT_FALL));
  return DamageValue(dmg, false);
  }

int32_t ModGameRules::vanillaChance(int32_t hitChance, float) {
  return std::clamp(hitChance, 0, 100);
  }

Damage ModGameRules::rangeDamageValue(Npc& npc) {
  Damage d{};
  d[PROT_POINT] = std::max(5, npc.attribute(ATR_DEXTERITY));
  return d;
  }

int32_t ModGameRules::damageTypeMask(Npc&) { return 1 << PROT_EDGE; }
const FightTactic& ModGameRules::fightAi(size_t) { return defaultTactic; }
float ModGameRules::attackFinishDistance() { return 160.f; }

const SpellRecord& ModGameRules::spellDesc(int32_t) { return emptySpell; }
const VisualFx* ModGameRules::spellVfx(int32_t) { return nullptr; }
PhysicalSpell ModGameRules::physicalSpell(int32_t) const { return PhysicalSpell{}; }
int  ModGameRules::invokeMana(Npc&, Npc*, int) { return 0; }
int  ModGameRules::invokeManaRelease(Npc&, Npc*, int) { return 0; }
void ModGameRules::invokeSpell(Npc&, Npc*, Item&) {}
CollideMask ModGameRules::canNpcCollideWithSpell(Npc&, Npc*, int32_t) { return COLL_APPLYDAMAGE; }
std::string_view ModGameRules::spellCastAnim(Npc&, Item&) { return {}; }
int ModGameRules::whirlwindDuration() { return 0; }

AiOuputPipe* ModGameRules::openAiOuput() { return nullPipe.get(); }
AiOuputPipe* ModGameRules::openDlgOuput(Npc&, Npc&) { return nullPipe.get(); }

auto ModGameRules::dialogChoices(std::shared_ptr<NpcRecord>, std::shared_ptr<NpcRecord>,
                                 const std::vector<uint32_t>&, bool) -> std::vector<DlgChoice> {
  return {};
  }

std::string_view ModGameRules::messageFromSvm(std::string_view, int) const { return {}; }
uint32_t ModGameRules::messageTime(std::string_view) const { return 1500; }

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
float ModGameRules::tradeValueMultiplier() const { return 0.3f; }
BodyState ModGameRules::schemeToBodystate(std::string_view) { return BS_MOBINTERACT; }
int  ModGameRules::playerHotKeyScreenMap(Npc&) { return 0; }
void ModGameRules::playerHotLamePotion(Npc&) {}
void ModGameRules::playerHotLameHeal(Npc&) {}
void ModGameRules::onWldItemRemoved(const Item&) {}
void ModGameRules::fixNpcPosition(Npc&, float, float) {}
void ModGameRules::startupFloorForget(Npc&) {}
void ModGameRules::startupFloorBeforeResetMove(Npc&, const Tempest::Vec3&) {}
void ModGameRules::startupFloorBeforeKeep(Npc&) {}
std::array<int32_t, 3> ModGameRules::storyNpcTypes() { return {0, 0, 0}; }
size_t ModGameRules::scriptStatePayloadSize() const { return 0; }

} // namespace modkit
