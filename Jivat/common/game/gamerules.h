#pragma once

#include "game/aistate.h"
#include "game/aistatetraits.h"
#include "game/damagetypes.h"
#include "game/fighttactic.h"
#include "game/gametime.h"
#include "game/guildtraits.h"
#include "game/aiouputpipe.h"
#include "game/scripttypes.h"
#include "world/records/focusrecord.h"
#include "world/records/guildrecord.h"
#include "world/records/itemrecord.h"
#include "world/records/npcrecord.h"
#include "world/records/spellrecord.h"

#include <Tempest/Vec>
#include <array>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

class Bullet;
class IStoryScriptHost;
class Item;
class Npc;
class OwnSymbols;
class QuestLog;
class Serialize;
class VisualFx;
namespace ActivityEvents { struct Record; }
namespace modkit { struct DocumentOpenSpec; struct QuestRuntimeState; }

class GameRules {
  public:
    virtual ~GameRules() = default;

    // Symbols and kinds.
    virtual size_t           findSymbolIndex(std::string_view name) = 0;
    virtual std::optional<size_t> findNpcInstance(std::string_view name) {
      const size_t id = findSymbolIndex(name);
      return id != size_t(-1) ? std::optional<size_t>(id) : std::nullopt;
      }
    virtual std::optional<size_t> findItemInstance(std::string_view name) {
      const size_t id = findSymbolIndex(name);
      return id != size_t(-1) ? std::optional<size_t>(id) : std::nullopt;
      }
    virtual std::string_view symbolName(size_t id) = 0;
    virtual ScriptFn         findFunction(std::string_view name) = 0;
    virtual int32_t          intSymbol(std::string_view name, int32_t fallback) = 0;
    virtual std::optional<int32_t> intConstant(std::string_view /*name*/) const { return std::nullopt; }
    virtual std::string_view stringSymbol(std::string_view name) = 0;
    virtual const OwnSymbols* ownSymbols() const { return nullptr; }
    virtual Npc*             directorNpc(std::string_view /*name*/) { return nullptr; }
    virtual std::string_view menuMain() const { return "MENU_MAIN"; }
    virtual bool             isNpcInstance(size_t id) = 0;
    virtual auto             npcRecord(size_t id) -> std::shared_ptr<NpcRecord> = 0;
    virtual size_t           goldItemId() const = 0;
    virtual std::string_view currencyName() const { return {}; }
    virtual uint32_t         lockPickId() const = 0;

    // Creating, loading and binding NPC and item instances.
    virtual auto     createNpc(Npc& owner, size_t instance, std::string_view waypoint, uint32_t& kind) -> std::shared_ptr<NpcRecord> = 0;
    virtual uint32_t initializeInstanceNpc(Npc& npc, size_t instance) = 0;
    virtual auto     loadNpc(Serialize& fin, Npc* owner, uint32_t& kind) -> std::shared_ptr<NpcRecord> = 0;
    virtual auto     cloneNpc(const NpcRecord& src, Npc& owner, uint32_t kind) -> std::shared_ptr<NpcRecord> = 0;
    virtual const NpcRecord* lastLoadedNpcScratch() const { return nullptr; }
    virtual void     bindNpc(const std::shared_ptr<NpcRecord>& npc) = 0;
    virtual auto     copyNpc(const std::shared_ptr<NpcRecord>& npc) -> std::shared_ptr<NpcRecord> = 0;
    virtual void     restoreNpc(const std::shared_ptr<NpcRecord>& dst, const std::shared_ptr<NpcRecord>& src, Npc& owner) = 0;
    virtual void     detachNpc(const std::shared_ptr<NpcRecord>& npc, Npc& owner) = 0;
    virtual Npc*     findNpc(NpcRecord* npc) = 0;
    virtual auto     createItem(Item& owner, size_t instance, uint32_t& kind) -> std::shared_ptr<ItemRecord> = 0;
    // Read-only query record: may return a shared immutable template; callers must not mutate it in place.
    virtual auto     createItem(size_t instance) -> std::shared_ptr<ItemRecord> = 0;
    virtual auto     loadItem(Serialize& fin, Item& owner, uint32_t& kind) -> std::shared_ptr<ItemRecord> = 0;
    virtual auto     cloneItem(const ItemRecord& src, Item& owner, uint32_t kind) -> std::shared_ptr<ItemRecord> = 0;
    virtual void     attachItem(const std::shared_ptr<ItemRecord>& item, Item& owner) = 0;
    virtual void     setInstanceNPC(std::string_view name, Npc& npc) = 0;
    virtual void     setInstanceItem(Npc& holder, size_t itemId) = 0;

    // AI states and script calls.
    virtual const AiState& aiState(ScriptFn id) = 0;
    virtual void invokeState(const std::shared_ptr<NpcRecord>& npc, const std::shared_ptr<NpcRecord>& other, const char* name) = 0;
    virtual int  invokeState(Npc* npc, Npc* other, Npc* victim, ScriptFn fn) = 0;
    // The record of a state whose activity runs by events (world/activityevents.h), null when its Loop is polled.
    virtual const ActivityEvents::Record* eventActivity(ScriptFn init) = 0;
    virtual void runActivityGesture(Npc& npc, const ActivityEvents::Record& activity) = 0;
    virtual bool routineTimerDue(const Npc&, ScriptFn) const { return true; }
    virtual std::optional<gtime> monsterRoutineWindowEnd(const Npc&, ScriptFn, gtime) const { return {}; }
    virtual bool exchangeNpcRoutine(Npc&, std::string_view) { return false; }
    virtual void invokeItem(Npc* npc, ScriptFn fn) = 0;
    virtual void onUseItem(Npc&, Item&) {}
    virtual void onEquipItem(Npc&, Item&, bool /*equip*/) {}
    virtual int  invokeCond(Npc& npc, std::string_view func) = 0;
    virtual void invokePickLock(Npc& npc, int success, int brokenOpen) = 0;
    virtual void invokeRefreshAtInsert(Npc& npc) = 0;
    virtual void invokeWorldTrigger(std::string_view fn) = 0;
    virtual void useInteractive(const std::shared_ptr<NpcRecord>& npc, std::string_view func) = 0;
    // The meaning of a state by its init function: a table lookup, never a search by name.
    // Ask the NPC (Npc::isDead and others), it keeps the traits of its current state.
    virtual AiStateTraits aiStateTraits(ScriptFn init) const = 0;
    virtual ScriptFn playerPercAssessMagic() = 0;
    virtual const PerDist& percRanges() const = 0;
    virtual bool usesNativeQuietSound(ScriptFn) const { return false; }

    // Guilds and attitudes.
    virtual const GuildTraits& guildTraits() const = 0;
    virtual const GuildRecord& guildVal() const = 0;
    virtual Attitude personAttitude(const Npc& a, const Npc& b) const = 0;
    virtual Attitude guildAttitude(const Npc& a, const Npc& b) const { return personAttitude(a, b); }
    virtual bool isFriendlyFire(const Npc& src, const Npc& dst) const = 0;
    virtual bool isGuildWolf(uint32_t /*guild*/) const { return false; }
    virtual bool isHumanGuild(uint32_t guild) const {
      return guildTraits().has(int64_t(guild), GuildTraits::Human);
      }
    virtual bool isBanditGuild(uint32_t /*guild*/) const { return false; }
    virtual std::string_view guildName(uint32_t /*guild*/) const { return {}; }

    // Damage and native combat tactics.
    // A scheduled exchange supplies its own melee roll; native damage draws from the script stream.
    virtual DamageValue damageValue(Npc& src, Npc& other, const Bullet* bullet, bool isSpell, const Damage& spellDamage, CollideMask mask, int critRoll=-1) = 0;
    virtual DamageValue damageValueWithSpell(Npc& src, Npc& other, const Bullet* bullet, bool isSpell, const Damage& spellDamage, CollideMask mask, int critRoll, int32_t /*spellId*/) {
      return damageValue(src, other, bullet, isSpell, spellDamage, mask, critRoll);
      }
    virtual float meleeMultiplier(float speedCmS, float typicalCmS, float bladeFraction, float surfaceAngleDeg, size_t targetIndex) = 0;
    virtual DamageValue damageFall(Npc& npc, float speed) = 0;
    virtual int32_t vanillaChance(int32_t hitChance, float distance) = 0;
    virtual Damage rangeDamageValue(Npc& npc) = 0;
    virtual int32_t damageTypeMask(Npc& npc) = 0;
    virtual const FightTactic& fightAi(size_t tactic) = 0;
    virtual float attackFinishDistance() = 0;

    // Spells.
    virtual const SpellRecord& spellDesc(int32_t spellId) = 0;
    virtual const VisualFx* spellVfx(int32_t spellId) = 0;
    virtual PhysicalSpell physicalSpell(int32_t spellId) const = 0;
    virtual std::string_view spellTag(int32_t /*spellId*/) const { return {}; }
    // Non-zero mana cost only for instant single-target direct-damage runes without special states/AoE/summons.
    virtual int32_t directRuneManaCost(int32_t /*spellId*/) { return 0; }
    virtual int  invokeMana(Npc& npc, Npc* target, int mana) = 0;
    virtual int  invokeManaRelease(Npc& npc, Npc* target, int mana) = 0;
    virtual void invokeSpell(Npc& npc, Npc* target, Item& item) = 0;
    virtual CollideMask canNpcCollideWithSpell(Npc& npc, Npc* shooter, int32_t spellId) = 0;
    virtual std::string_view spellCastAnim(Npc& npc, Item& item) = 0;
    virtual int whirlwindDuration() = 0;

    // Messages and dialogue.
    virtual AiOuputPipe* openAiOuput() = 0;
    virtual AiOuputPipe* openDlgOuput(Npc& player, Npc& npc) = 0;
    virtual auto dialogChoices(std::shared_ptr<NpcRecord> self, std::shared_ptr<NpcRecord> npc, const std::vector<uint32_t>& except, bool includeImp) -> std::vector<DlgChoice> = 0;
    virtual void skipImportantInfos(Npc& /*npc*/, Npc& /*player*/) {}
    virtual std::string_view messageFromSvm(std::string_view id, int voice) const = 0;
    virtual std::string_view messageByName(std::string_view /*id*/) const { return {}; }
    virtual uint32_t messageTime(std::string_view id) const = 0;
    virtual std::string resolveOutputAudioCue(std::string_view id) const {
      return id.empty() ? std::string{} : (std::string(id) + ".WAV");
      }
    virtual void printCannotUseError(Npc& npc, int32_t attribute, int32_t value) = 0;
    virtual void printCannotCastError(Npc& npc, int32_t playerMagic, int32_t itemMagic) = 0;
    virtual void printCannotBuyError(Npc& npc) = 0;
    virtual void printMobMissingItem(Npc& npc) = 0;
    virtual void printMobAnotherIsUsing(Npc& npc) = 0;
    virtual void printMobMissingKey(Npc& npc) = 0;
    virtual void printMobMissingKeyOrLockpick(Npc& npc) = 0;
    virtual void printMobMissingLockpick(Npc& npc) = 0;
    virtual void printMobTooFar(Npc& npc) = 0;
    virtual void printNothingToGet() = 0;

    // Random numbers.
    virtual uint32_t rand(uint32_t max, const Npc* actor = nullptr) = 0;
    virtual std::string randomState(const Npc* actor) const = 0;
    virtual void setSeed(uint32_t /*seed*/) {}
    virtual void isolateRandom(const Npc& /*actor*/, uint32_t /*seed*/, uint32_t /*stream*/) {}
    virtual void clearIsolatedRandom() {}
    virtual void releaseIsolatedRandom(const Npc* /*actor*/) {}

    // Focus.
    virtual const FocusRecord& focusNorm() const = 0;
    virtual const FocusRecord& focusMelee() const = 0;
    virtual const FocusRecord& focusRange() const = 0;
    virtual const FocusRecord& focusMage() const = 0;

    // Other game rules and startup placement.
    virtual void tick(uint64_t /*dt*/) {}
    virtual int  npcDamDiveTime() = 0;
    virtual float tradeValueMultiplier() const = 0;
    virtual float tradeBuyMultiplier() const { return 1.0f; }
    virtual BodyState schemeToBodystate(std::string_view scheme) = 0;
    virtual int  playerHotKeyScreenMap(Npc& player) = 0;
    virtual void playerHotLamePotion(Npc& player) = 0;
    virtual void playerHotLameHeal(Npc& player) = 0;
    virtual void onWldItemRemoved(const Item& item) = 0;
    virtual void fixNpcPosition(Npc& npc, float angle, float distanceBias) = 0;
    virtual void startupFloorForget(Npc& npc) = 0;
    virtual void startupFloorBeforeResetMove(Npc& npc, const Tempest::Vec3& destination) = 0;
    virtual void startupFloorBeforeKeep(Npc& npc) = 0;
    virtual std::array<int32_t,3> storyNpcTypes() = 0;
    virtual size_t scriptStatePayloadSize() const = 0;
    virtual IStoryScriptHost* storyHost() { return nullptr; }
    virtual const IStoryScriptHost* storyHost() const { return nullptr; }
    virtual const QuestLog* rulesQuestLog() const { return nullptr; }
    virtual void syncModQuest(const modkit::QuestRuntimeState& /*quest*/, std::string_view /*newEntry*/) {}
    virtual int32_t storyChapterValue() const { return 1; }
    virtual bool hasKnownDialog(std::string_view /*dialogId*/) const { return false; }
    virtual bool openModDocument(Npc& /*actor*/, const modkit::DocumentOpenSpec& /*spec*/) { return false; }
  };
