#pragma once

#include "entityid.h"

#include <array>
#include <cctype>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace modkit {

// SDK v2.0 declarative world, NPC, interactive mob, spell, and RPG rule schemas.
// Loaded in Data Stage Pass 1 from `data/*.json` alongside items/recipes/quests/dialogs/factions.

struct Vec3f final {
  float x = 0.f;
  float y = 0.f;
  float z = 0.f;
  };

struct EntityPose final {
  float x   = 0.f;
  float y   = 0.f;
  float z   = 0.f;
  float yaw = 0.f; // degrees
  };

struct TimeOfDay final {
  int32_t day    = 1;
  int32_t hour   = 8;
  int32_t minute = 0;
  };

// --- data/worlds.json ---

struct WorldWaypointDef final {
  std::string name;
  Vec3f       pos{};
  Vec3f       dir{0.f, 0.f, 1.f};
  bool        freePoint = false;
  };

struct WorldZoneDef final {
  std::string id;                // canonical "ns:zone" or short name
  std::string name;
  std::string shape = "box";     // "box" | "sphere"
  Vec3f       center{};
  Vec3f       halfExtents{200.f, 200.f, 200.f}; // cm for box
  float       radius = 200.f;                   // cm for sphere
  std::string onEnterEvent;                     // optional custom event name
  std::string onExitEvent;
  std::string applyStatus;                      // optional canonical StatusEffectDef ID applied on enter
  bool        removeStatusOnExit = true;        // automatically remove `applyStatus` on zone exit
  };

struct WorldSpawnDef final {
  std::string          npcId;    // canonical NPC archetype ID
  std::string          waypoint; // optional named waypoint
  std::optional<Vec3f> pos;      // optional explicit position (cm)
  float                yaw   = 0.f;
  uint32_t             count = 1;
  };

struct WorldMobPlacementDef final {
  std::string mobId;             // canonical MobDef ID
  Vec3f       pos{};
  float       yaw = 0.f;
  };

struct WorldMobRoutineDef final {
  int32_t     hour   = 0;
  int32_t     minute = 0;
  std::string name;
  int32_t     state  = 0;
  };

struct WorldRoomGuildDef final {
  std::string label;
  int32_t     guild         = 0;
  std::string conditionFlag;     // optional story flag name
  int32_t     expectedValue = 0;
  std::string otherwiseLabel;
  int32_t     otherwiseGuild = 0;
  };

struct NavTolerancesDef final {
  float stepHeightOverride = 0.f;
  float slideAngleOverride = 0.f;
  float ledgeTolerance     = 0.f;
  };

struct MovableVobRuleDef final {
  std::string visualPattern;
  std::string className;
  float       massMultiplier = 1.f;
  bool        blocksWalking  = false;
  };

struct DestructibleVobRuleDef final {
  std::string visualPattern;
  std::string className;
  float       health        = 100.f;
  float       threshold     = 5.f;
  float       impactDamage  = 250.f;
  float       arrowDamage   = 8.333334f;
  float       meleeWeapon   = 0.5f;
  float       meleeStrength = 0.5f;
  float       fist          = 0.35f;
  float       oneHand       = 1.f;
  float       twoHand       = 1.3f;
  };

struct ClothVobRuleDef final {
  std::string visual;
  std::string pins;
  float       stiffness = 0.85f;
  std::string material  = "*";
  std::string capsule;
  };

struct VobPhysicsRulesDef final {
  bool                                hasConfig       = false;
  bool                                replaceBuiltins = false;
  std::vector<MovableVobRuleDef>      movable;
  std::vector<DestructibleVobRuleDef> destructible;
  std::vector<ClothVobRuleDef>        cloth;
  };

struct CombatMeleeTuningDef final {
  bool     hasConfig              = false;
  float    dashCost               = 15.f;
  float    rollCost               = 20.f;
  float    heavyRollCost          = 30.f;
  uint64_t dashIFrameBeginMs      = 40;
  uint64_t dashIFrameEndMs        = 360;
  uint64_t rollIFrameBeginMs      = 40;
  uint64_t rollIFrameEndMs        = 470;
  uint64_t heavyRollIFrameBeginMs = 40;
  uint64_t heavyRollIFrameEndMs   = 390;
  };

struct CombatArcheryTuningDef final {
  bool  hasConfig    = false;
  float swayNovice   = 0.9f;
  float swayMaster   = 0.25f;
  float settleNovice = 0.6f;
  float settleMaster = 0.2f;
  float breathNovice = 2.f;
  float breathMaster = 5.f;
  float drawSlow     = 1.2f;
  float drawFast     = 0.5f;
  float reloadSlow   = 0.85f;
  float reloadFast   = 1.6f;
  float speedLight   = 5.0f;
  float speedHeavy   = 7.5f;
  float coneNovice   = 0.6f;
  float coneMaster   = 0.1f;
  float headDamage   = 2.f;
  float limbDamage   = 0.6f;
  };

enum class WaterBodyShape : uint8_t { Box, Cylinder, Sphere };

struct WaterBodyDef final {
  std::string    id;
  WaterBodyShape shape        = WaterBodyShape::Box;
  Vec3f          center{};
  Vec3f          halfExtents{};
  float          radius       = 0.f;
  float          halfHeight   = 0.f;
  float          defaultLevel = 0.f;
  float          level        = 0.f;
  float          minLevel     = 0.f;
  float          maxLevel     = 0.f;
  float          viscosity    = 1.f;
  float          recoveryRate = 25.f;
  Vec3f          flow{};
  bool           persistent      = false;
  bool           hasHalfExtents  = false;
  bool           hasRadius       = false;
  bool           hasHalfHeight   = false;
  bool           hasDefaultLevel = false;
  bool           hasLevel        = false;
  bool           hasMinLevel     = false;
  bool           hasMaxLevel     = false;
  };

struct WaterPortDef final {
  std::string id;
  std::string bodyId;
  Vec3f       pos{};
  float       radius     = 0.f;
  float       rate       = 0.f;
  Vec3f       flow{};
  bool        enabled    = true;
  bool        persistent = false;
  };

inline constexpr size_t kMaxWaterBodiesPerWorld   = 256;
inline constexpr size_t kMaxWaterSourcesPerWorld  = 512;
inline constexpr size_t kMaxWaterSinksPerWorld    = 512;
inline constexpr size_t kMaxWaterPortsPerBody     = 32;
inline constexpr size_t kMaxWaterBodyOverlapDepth = 16;
inline constexpr size_t kMaxWaterIdLength         = 256;
inline constexpr float  kMaxWaterFlowCmS         = 1.0e5f;
inline constexpr float  kMaxWaterRateCmS         = 1.0e5f;
inline constexpr float  kMaxWaterViscosity       = 1.0e4f;
inline constexpr float  kMaxWaterCoordCm         = 1.0e6f;

struct WorldWaterDef final {
  std::vector<WaterBodyDef> bodies;
  std::vector<WaterPortDef> sources;
  std::vector<WaterPortDef> sinks;
  };

struct WaterBodyOverride final {
  std::string id;
  bool        hasLevel     = false;
  float       level        = 0.f;
  bool        hasViscosity = false;
  float       viscosity    = 1.f;
  bool        hasFlow      = false;
  Vec3f       flow{};
  bool        persistent   = false;
  bool        reset        = false;
  };

struct WaterPortOverride final {
  std::string id;
  bool        isSink     = false;
  bool        hasEnabled = false;
  bool        enabled    = true;
  bool        hasRate    = false;
  float       rate       = 0.f;
  bool        hasFlow    = false;
  Vec3f       flow{};
  bool        hasRadius  = false;
  float       radius     = 0.f;
  bool        persistent = false;
  };

struct WaterOverrideState final {
  std::vector<WaterBodyOverride> bodies;
  std::vector<WaterPortOverride> ports;

  bool empty() const noexcept { return bodies.empty() && ports.empty(); }
  };

struct WorldDef final {
  std::string                       id;           // canonical "ns:world"
  std::string                       worldFile;    // e.g. "meadow.zen"
  std::string                       contentDir;   // e.g. "worlds/meadow"
  std::string                       navmesh;      // e.g. "navmesh.bin"
  std::string                       startWaypoint = "START";
  std::optional<Vec3f>              startPoint;
  std::optional<TimeOfDay>          initialTime;
  std::string                       skyPreset = "day";     // "day" | "dusk" | "night" | "storm"
  std::string                       weather   = "clear";   // "clear" | "rain" | "snow"
  std::vector<WorldWaypointDef>     waypoints;
  std::vector<WorldZoneDef>         zones;
  std::vector<WorldSpawnDef>        spawns;
  std::vector<WorldMobPlacementDef> mobs;
  std::vector<std::string>          initialDeadNpcs;
  std::vector<std::string>          initialDeadBonusItems;
  NavTolerancesDef                  navTolerances{};
  std::vector<WorldMobRoutineDef>   mobRoutines;
  std::vector<WorldRoomGuildDef>    roomGuilds;
  WorldWaterDef                     water;
  std::string                       sourceFile;
  size_t                            sourceIndex = 0;
  bool                              disabled = false;
  std::string                       ownerMod;
  };

// --- data/npcs.json ---

struct NpcInventoryEntry final {
  std::string itemId;
  uint32_t    count = 1;
  };

struct NpcRoutineStep final {
  int32_t     hour     = 8;
  int32_t     minute   = 0;
  std::string waypoint;
  std::string activity = "stand"; // "stand" | "patrol" | "work" | "sleep" | "sit"
  };

struct NpcLootEntry final {
  std::string itemId;
  uint32_t    count  = 1;
  float       chance = 1.f; // 0.0 .. 1.0
  };

struct NpcVisualDef final {
  std::string              bodyMesh;
  int32_t                  bodyTex      = 0;
  int32_t                  bodyTexColor = 0;
  std::string              headMesh;
  int32_t                  headTex      = 0;
  int32_t                  teethTex     = 0;
  std::vector<std::string> overlays;
  Vec3f                    scale{1.f, 1.f, 1.f};
  float                    fatness      = 0.f;
  bool                     hasVisual    = false;
  bool                     hasScale     = false;
  };

struct NpcArchetypeDef final {
  std::string                    id;           // canonical "ns:name"
  uint32_t                       runtimeId = 0;
  std::string                    name;
  std::string                    model;        // optional .glb / mesh name
  std::string                    skeleton;     // optional skeleton / rig name
  NpcVisualDef                   visual{};
  int32_t                        npcId       = 0;
  int32_t                        npcType     = 0;
  int32_t                        flags       = 0;
  int32_t                        voice       = 0;
  int32_t                        senses      = 0;
  int32_t                        sensesRange = 0;
  bool                           hasSenses   = false;
  uint32_t                       guild = 1;    // 1..7 humanoids, 8..15 monsters
  std::string                    faction;      // optional canonical faction ID
  int32_t                        level = 1;
  std::map<std::string, int32_t> attrs{
    {"hp", 100}, {"hp_max", 100}, {"mana", 50}, {"mana_max", 50}, {"str", 15}, {"dex", 15}
    };
  bool                           hasAttrs = false;
  std::map<std::string, int32_t> protections;  // barrier, blunt, edge, fire, fly, magic, point, fall
  std::array<int32_t, 4>         hitChance{0, 0, 0, 0}; // 1H, 2H, BOW, CBOW
  bool                           hasHitChance = false;
  std::map<int32_t, int32_t>     talents;      // talent index -> skill level
  std::map<int32_t, int32_t>     aivar;        // sparse aivar index -> initial value
  std::string                    dailyRoutine;
  std::string                    startAiState;
  int32_t                        damageType = 0;
  bool                           hasDamageType = false;
  std::array<int32_t, 8>         damage{};
  bool                           hasDamage = false;
  int32_t                        bodyStateInterruptableOverride = 0;
  std::string                    effect;
  int32_t                        noFocus = 0;
  int32_t                        exp     = 0;
  int32_t                        expNext = 0;
  int32_t                        lp      = 0;
  bool                           fistMode = false;
  std::string                    fightModeWeapon;
  std::optional<int32_t>         attitude;
  std::optional<int32_t>         tempAttitude;
  bool                           ambientInv = false;
  int32_t                        fightTactic = 0;
  std::vector<std::string>       equipment;    // canonical item IDs
  std::vector<NpcInventoryEntry> inventory;
  std::vector<NpcRoutineStep>    routine;
  std::vector<NpcLootEntry>      lootTable;
  std::string                    combatProfile;
  std::string                    aiPersona;
  bool                           isMonster = false;
  bool                           isBoss    = false;
  bool                           disabled  = false;
  std::string                    ownerMod;
  };

// --- data/mobs.json ---

struct MobDef final {
  std::string                    id;         // canonical "ns:name"
  std::string                    name;
  std::string                    scheme;     // e.g. "CHESTBIG", "BSANVIL", "BEDHIGH"
  std::string                    visual;     // .glb / mesh name
  bool                           locked = false;
  std::string                    keyItem;    // optional canonical key item ID
  std::string                    pickLockCombo;
  std::vector<NpcInventoryEntry> loot;
  std::string                    onUseEvent; // custom event emitted on interaction
  bool                           disabled = false;
  std::string                    ownerMod;
  };

// --- data/items.json declarative effects & presets ---

struct ItemUseEffectDef final {
  std::string type;           // "restore" | "full_restore" | "permanent_attr" | "apply_status" | "remove_status" | "dispel_tag" | "script"
  std::string stat;           // "hp" | "hp_max" | "mana" | "mana_max" | "str" | "dex"
  int32_t     amount = 0;
  std::string refillStat;     // optional e.g. "hp" | "mana"
  std::string statusId;       // optional canonical StatusEffectDef ID
  std::string tag;            // optional status tag for "dispel_tag"
  std::string script;         // optional script hook/function override
  std::string hotkeyGroup;    // optional "" | "hp" | "mana"
  int32_t     hotkeyPriority = 0;
  };

struct ItemEquipEffectDef final {
  std::string            type;        // "stat_delta" | "protection_delta" | "talent_delta" | "set_flag" | "script"
  std::string            stat;        // stat, protection, or talent key
  int32_t                amount      = 0;
  bool                   playerOnly  = false;
  bool                   directWrite = false; // direct attribute write vs npc_changeattribute
  std::optional<int32_t> minValue;            // optional floor clamp on unequip
  std::string            flagName;
  int32_t                flagValue   = 0;

  bool operator==(const ItemEquipEffectDef&) const = default;
  };

struct ItemSetDef final {
  std::string                     role;       // "armor" | "belt" | "artifact_piece"
  std::string                     setId;      // canonical or symbolic set identifier
  std::string                     armorFlag;
  std::string                     beltFlag;
  bool                            applyBaseBeforePlayerCheck = false;
  int32_t                         equipBonus   = 0;
  int32_t                         unequipBonus = 0;
  std::string                     equipBonusSymbol;
  std::string                     unequipBonusSymbol;
  std::vector<std::string>        requiresItems;
  std::string                     pieceRole;       // optional "amulet" | "ring_1" | "ring_2"
  std::string                     pieceFlag;
  std::string                     amuletFlag;
  std::string                     ring1Flag;
  std::string                     ring2Flag;
  std::string                     onceEffectFlag;
  std::string                     vfx;
  std::string                     sfx;
  std::string                     valueSymbol;
  std::string                     oldValueSymbol;
  std::string                     newValueSymbol;
  std::string                     bonusStat;
  int32_t                         ringSoloBonus     = 0;
  int32_t                         ringDoubleBonus   = 0;
  int32_t                         amuletSoloBonus   = 0;
  int32_t                         amuletSingleBonus = 0;
  int32_t                         amuletSetBonus    = 0;
  std::vector<ItemEquipEffectDef> baseEffects;
  std::vector<ItemEquipEffectDef> bonusEffects;

  bool operator==(const ItemSetDef&) const = default;
  };

using ItemDocumentArg = std::variant<int32_t, std::string>;

struct ItemDocumentCallDef final {
  std::string                  function;
  std::vector<ItemDocumentArg> args;
  };

struct ItemDocumentDef final {
  bool                             isMap = false;
  std::string                      handleSymbol;
  std::vector<ItemDocumentCallDef> calls;
  };

struct ItemMapPresetDef final {
  std::string levelName;
  std::string worldId;
  std::string playerVar = "PLAYERMAPINSTANCE";
  int32_t     priority  = 0;
  };

struct ItemEffectsDef final {
  std::vector<ItemUseEffectDef>   useEffects;
  std::vector<ItemEquipEffectDef> equipEffects;
  std::vector<ItemEquipEffectDef> unequipEffects;
  std::optional<ItemSetDef>       armorSet;
  std::optional<ItemDocumentDef>  document;
  std::optional<ItemMapPresetDef> mapPreset;
  std::string                     onUseScript;
  std::string                     onEquipScript;
  std::string                     onUnequipScript;
  std::string                     hotkeyGroup;
  int32_t                         hotkeyPriority = 0;

  bool empty() const noexcept {
    return useEffects.empty() && equipEffects.empty() && unequipEffects.empty() &&
           !armorSet.has_value() && !document.has_value() && !mapPreset.has_value() &&
           onUseScript.empty() && onEquipScript.empty() && onUnequipScript.empty() &&
           hotkeyGroup.empty() && hotkeyPriority == 0;
    }
  };

// --- data/spells.json ---

struct SpellSummonDef final {
  std::string heroNpc;
  std::string npcNpc;
  uint32_t    count          = 1;
  uint32_t    lifetimeMs     = 500000;
  float       radiusCm       = 500.f;
  std::string selectionOrder = "after"; // "before" | "both" | "after"
  };

struct SpellCollisionDef final {
  std::string              mode              = "default"; // "default" | "all_npcs" | "humans_only" | "undead_only" | "enemies_only" | "custom"
  uint32_t                 baseMask          = 1;         // COLL_DOEVERYTHING (1) | COLL_APPLYDAMAGE (2)
  bool                     dontKill          = false;
  std::string              elementalModifier = "none";    // "none" | "heat" | "cold" | "sturdy"
  std::vector<uint32_t>    excludeGuilds;
  std::vector<uint32_t>    casterExceptionGuilds;
  std::optional<int32_t>   maxTargetHpMax;
  std::string              maxTargetHpMaxSymbol;
  std::optional<float>     maxDistanceCm;
  bool                     skipGateGuards          = false;
  bool                     wetOrDownOnly           = false;
  bool                     lightningWetProbe       = false;
  bool                     allowDead               = false;
  bool                     allowUnconscious        = false;
  bool                     excludeCaster           = true;
  bool                     requireEvil             = false;
  bool                     requireUndead           = false;
  bool                     excludeUndead           = false;
  bool                     excludeEvil             = false;
  bool                     excludeImmortal         = false;
  bool                     excludeNonHuman         = false;
  bool                     sturdyAppliesDamageOnly = false;
  bool                     sturdyRejects           = false;
  bool                     undeadHalfDamage        = false;
  bool                     dragonHalfDamage        = false;
  bool                     trollHalfDamage         = false;
  bool                     nonHeroHalfDamage       = false;
  bool                     overHpMaxHalfDamage     = false;
  bool                     gateGuardDamageOnly     = false;
  bool                     nonHumanDamageOnly      = false;
  bool                     fireDoubleDamage        = false;
  bool                     downOnlyReject          = false;
  std::vector<std::string> excludeMonsterIds;
  };

struct SpellDef final {
  std::string id;                      // canonical "ns:name"
  int32_t     runtimeId      = 0;
  std::string name;
  std::string description;
  int32_t     costMana       = 10;
  int32_t     costStamina    = 0;
  uint32_t    cooldownMs     = 0;
  std::string targetMode     = "target"; // "self" | "target" | "cone" | "projectile" | "aoe"
  float       projectileSpeed = 1200.f;
  float       range          = 1500.f;
  int32_t     damage         = 25;
  std::string damageType     = "magic"; // "magic" | "fire" | "edge" | "blunt" | "point" | "fly" | ...
  std::string vfx;
  std::string sfx;
  std::string onCastHook;
  std::string applyStatus;             // optional canonical StatusEffectDef ID applied on successful cast
  bool        disabled = false;
  std::string ownerMod;

  // M5a extended SpellRecord + declarative cast/payment/effect/collision fields
  std::string                 spellType                   = "bad"; // "bad" | "good" | "neutral"
  int32_t                     targetCollectAlgo           = 0;
  int32_t                     targetCollectType           = 0;
  int32_t                     targetCollectAzi            = 60;
  int32_t                     targetCollectElev           = 60;
  float                       timePerMana                 = 0.f;
  bool                        isMultiEffect               = false;
  bool                        canTurnDuringInvest         = true;
  bool                        canChangeTargetDuringInvest = true;
  uint32_t                    damageTypeMask              = 0;
  bool                        hasExplicitDamageTypeMask   = false;
  std::vector<std::string>    damageTypes;
  std::string                 paymentMode                 = "scroll_or_rune"; // "scroll_or_rune" | "charge_step" | "scroll_or_drain" | "custom"
  std::string                 preCastMode                 = "none";           // "none" | "swarm_scroll_pay_rune" | "charm_clear_aggro" | "sleep_prepay_state" | "inflate_prepay_state" | "suck_energy"
  bool                        isCharge                    = false;
  int32_t                     manaPerLevel                = 0;
  int32_t                     scrollManaCost              = 5;
  std::string                 castAnim;
  uint32_t                    flags                       = 0;
  std::string                 effectKind                  = "damage"; // "damage" | "heal" | "summon" | "transform" | "teleport" | "light" | "fear" | "status" | "custom"
  int32_t                     healAmount                  = 0;
  std::optional<SpellSummonDef> summon;
  std::string                 transformNpc;
  std::string                 teleportWaypoint;
  std::string                 worldId;
  std::string                 lightPreset;
  std::string                 victimStatus;
  SpellCollisionDef           collision{};
  std::string                 onManaScript;
  std::string                 onExecuteScript;

  static uint32_t damageBitForName(std::string_view raw) noexcept {
    std::string k;
    k.reserve(raw.size());
    for(char c : raw)
      k.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    if(k.rfind("dam_", 0) == 0)
      k.erase(0, 4);
    if(k == "barrier" || k == "0") return 1u << 0;
    if(k == "blunt"   || k == "1") return 1u << 1;
    if(k == "edge"    || k == "2") return 1u << 2;
    if(k == "fire"    || k == "3") return 1u << 3;
    if(k == "fly"     || k == "4") return 1u << 4;
    if(k == "magic"   || k == "5") return 1u << 5;
    if(k == "point"   || k == "6") return 1u << 6;
    if(k == "fall"    || k == "7") return 1u << 7;
    return 0u;
    }

  uint32_t effectiveDamageTypeMask() const noexcept {
    if(hasExplicitDamageTypeMask || damageTypeMask != 0)
      return damageTypeMask;
    const uint32_t bit = damageBitForName(damageType);
    return bit != 0 ? bit : (1u << 5); // PROT_MAGIC
    }
  };

// --- data/statuses.json ---

// Data-only status effect specification shared between declarative `data/statuses.json`,
// Luau `status.register(spec)`, and World's sparse event-driven StatusEffectSystem.
struct StatusSpec final {
  std::string id;
  uint32_t    tags                = 0;
  uint32_t    dispelsTags         = 0;
  uint32_t    blockedByTags       = 0;
  uint8_t     stackPolicy         = 0; // 0=Refresh, 1=Stack, 2=ReplaceStrongest, 3=Independent
  uint16_t    maxStacks           = 1;
  uint64_t    durationMs          = 0; // 0 = permanent until removed/dispelled
  uint64_t    tickIntervalMs      = 0; // 0 = no periodic tick
  float       magnitude           = 1.f;
  float       damageOutgoingScale = 1.f;
  float       damageIncomingScale = 1.f;
  float       moveSpeedScale      = 1.f;
  float       staminaRegenScale   = 1.f;
  int32_t     armorFlat           = 0;
  int32_t     hpTickDelta         = 0;
  int32_t     manaTickDelta       = 0;

  // M5a extensions
  std::string           vfx;
  std::string           sfx;
  std::string           aiStateHint;
  std::string           controlFlag = "none"; // "none" | "freeze" | "sleep" | "flee" | "whirlwind" | "shrink" | "inflate" | "root"
  std::string           damageType;
  std::vector<uint32_t> immuneGuilds;
  };

struct StatusModSummary final {
  float   damageOutgoingScale = 1.f;
  float   damageIncomingScale = 1.f;
  float   moveSpeedScale      = 1.f;
  float   staminaRegenScale   = 1.f;
  int32_t armorFlat           = 0;
  };

struct StatusEffectDef final {
  StatusSpec  spec{};
  std::string name;
  std::string description;
  bool        disabled = false;
  std::string ownerMod;
  };

// --- data/rules.json ---

struct CombatRulesFlags final {
  bool stamina  = true;
  bool dodge    = true;
  bool parry    = true;
  bool posture  = true;
  bool backstab = true;
  bool charge   = true;
  };

struct LearnBracket final {
  int32_t upTo   = -1; // < 0 means unbounded upper limit
  int32_t lpCost = 1;
  };

struct CombatFormulaRulesDef final {
  std::string mode                = "action_rpg"; // "gothic2" | "action_rpg"
  bool        useLegacyHitScaling = false;        // true when mode == "gothic2" or explicitly enabled
  int32_t     minDamage           = 5;
  int32_t     nonCritDivisor      = 10;
  bool        monstersAlwaysCrit  = true;
  bool        useTalentCritRoll   = true;
  float       rangedChanceMinDist = 1500.f;
  float       rangedChanceMaxDist = 4500.f;
  float       maxMagicRange       = 3500.f;
  float       meleeMultMin        = 0.5f;
  float       meleeMultMax        = 1.5f;
  float       meleeMultCleaveDecay = 0.6f;
  float       attackFinishDistance = 160.f; // 180.f in base_gothic
  float       defaultFallGravity  = 0.00098f;
  };

struct ProgressionRulesDef final {
  std::string                                        mode             = "action_rpg"; // "gothic2" | "action_rpg"
  bool                                               allowLevelZero   = false;
  int32_t                                            xpPerVictory     = 10;
  int32_t                                            xpPerLevelStep   = 500;
  int32_t                                            lpPerLevel       = 10;
  int32_t                                            hpPerLevel       = 12;
  std::string                                        levelUpSfx       = "LEVELUP";
  std::map<std::string, std::vector<LearnBracket>>   attrLearnBrackets;
  std::vector<LearnBracket>                          combatTalentLearnBrackets;
  std::map<std::string, std::vector<int32_t>>        fixedTalentCosts;
  int32_t                                            fixedTalentFallbackCost = 5;
  };

struct TradeRulesDef final {
  float       buyMultiplier  = 1.0f;
  float       sellMultiplier = 0.3f;
  std::string currencyItem;
  };

struct CrimePerceptionDistancesDef final {
  float dialog           = 1000.f;
  float height           = 1000.f;
  float indoorHeight     = 250.f;
  float intermediate     = 2000.f;
  float activeMax        = 4500.f;
  float monsterActiveMax = 4500.f;
  };

struct JurisdictionRulesDef final {
  std::vector<int32_t>       guilds;
  std::vector<std::string>   npcTypes;
  std::string                checkSymbol;
  std::string                absolutionSymbol;
  std::array<std::string, 4> counterSymbols;
  bool                       isCity = false;
  };

struct DisguiseRulesDef final {
  std::vector<std::string>                        banditArmors;
  std::vector<std::string>                        pirateArmors;
  std::vector<std::string>                        rangerArmors;
  bool                                            hasBanditArmors = false;
  bool                                            hasPirateArmors = false;
  bool                                            hasRangerArmors = false;
  std::map<std::string, std::vector<std::string>> guildArmors;
  };

struct EmptyLootThresholdsDef final {
  int32_t tier1Chance = 40;
  int32_t tier2Chance = 80;
  };

struct BeliarPenaltyDef final {
  int32_t     hpNum = 4;
  int32_t     hpDen = 5;
  int32_t     minHp = 2;
  std::string vfx;
  };

struct CrimeRulesDef final {
  struct ProtectedAnimals final {
    std::vector<int32_t> guilds;
    int32_t              exemptAivar = -1;
    int32_t              attackReason = 0;
    int32_t              crime = 0;
    } protectedAnimals;
  CrimePerceptionDistancesDef               perceptionDistances{};
  int32_t                                   crimeExpireDays = 2;
  std::vector<int32_t>                      witnessExemptGuilds;
  bool                                      hasWitnessExemptGuilds = false;
  bool                                      botheredByWeaponIgnoreFriendly = true;
  std::map<std::string, JurisdictionRulesDef> jurisdictions;
  DisguiseRulesDef                          disguises{};
  EmptyLootThresholdsDef                    emptyLootThresholds{};
  BeliarPenaltyDef                          beliarPenalty{};
  };

struct TransferRulesDef final {
  int32_t                            itemGivenY = 39;
  int32_t                            itemTakenY = 42;
  int32_t                            goldGivenY = 34;
  int32_t                            goldTakenY = 36;
  std::string                        defaultLockpickItem;
  std::map<std::string, std::string> noticeKeys;
  };

struct FocusPresetDef final {
  float npcLongrange = 1000.f;
  float npcRange1    = 100.f;
  float npcRange2    = 600.f;
  float npcAzi       = 30.f;
  float npcElevdo    = -50.f;
  float npcElevup    = 50.f;
  int32_t npcPrio    = 1;

  float itemRange1   = 50.f;
  float itemRange2   = 350.f;
  float itemAzi      = 35.f;
  float itemElevdo   = -60.f;
  float itemElevup   = 60.f;
  int32_t itemPrio   = 1;

  float mobRange1    = 50.f;
  float mobRange2    = 400.f;
  float mobAzi       = 35.f;
  float mobElevdo    = -60.f;
  float mobElevup    = 60.f;
  int32_t mobPrio    = 1;
  bool    valid      = false;
  };

struct AmbientInvTableDef final {
  int32_t                                                    randomBound = 0;
  std::map<int32_t, std::vector<std::vector<NpcInventoryEntry>>> guilds;
  std::vector<std::vector<NpcInventoryEntry>>                fallback;
  };

struct PicklockSoundsDef final {
  std::string move    = "PICKLOCK_MOV";
  std::string success = "PICKLOCK_SUCCESS";
  std::string broken  = "PICKLOCK_BROKEN";
  std::string unlock  = "PICKLOCK_UNLOCK";
  };

struct AivarSlotsDef final {
  int32_t crimeType        = 1;  // AIV_LastPlayerAR / AIV_NpcSawPlayerCommit
  int32_t crimeDay         = 2;  // AIV_CrimeDay / AIV_NpcSawPlayerCommitDay
  int32_t pickedPocket     = 6;  // AIV_PlayerHasPickedMyPocket
  int32_t attackReason     = 9;  // AIV_AttackReason
  int32_t partyMember      = 15; // AIV_PARTYMEMBER
  int32_t foodChoice       = 18; // AIV_Food
  int32_t positionStage    = 19; // AIV_TAPosition
  int32_t selectSpell      = 20; // AIV_SelectSpell
  int32_t waitBeforeAttack = 23; // AIV_WaitBeforeAttack
  int32_t speciesId        = 43; // AIV_MM_Real_ID
  int32_t absolutionLevel  = 46; // AIV_LastAbsolutionLevel / AIV_CrimeAbsolutionLevel
  int32_t invChapter       = 49; // AIV_ChapterInv
  int32_t magicUser        = 51; // AIV_MagicUser
  int32_t toughGuy         = 57; // AIV_ToughGuy

  static constexpr size_t clampSlot(int32_t slot, size_t fallback) noexcept {
    return (slot >= 0 && size_t(slot) < 100u) ? size_t(slot) : fallback;
    }
  };

struct CombatSpellAction final {
  std::string               spell;
  std::optional<int32_t>    before;
  std::optional<int32_t>    at;
  std::optional<int32_t>    next;
  std::optional<int32_t>    throughChapter;
  std::optional<int32_t>    maxRoll;
  std::optional<int32_t>    hpBelow;
  std::optional<int32_t>    flags;
  std::optional<int32_t>    minDistance;
  std::string               targetProfile;
  std::string               excludeState;
  bool                      nonlethal = false;
  bool                      evil = false;
  };

struct CombatSpellGroup final {
  std::optional<int32_t>    guild;
  std::optional<int32_t>    magic;
  std::optional<int32_t>    npcType;
  std::optional<int32_t>    playerBelowGuild;
  std::optional<int32_t>    tactic;
  std::string               profile;
  std::vector<int32_t>      species;
  std::vector<std::string>  grants;
  bool                      keepDrawn = false;
  std::optional<int32_t>    startRoll;
  std::optional<int32_t>    resetAt;
  std::optional<int32_t>    resetTo;
  bool                      hold = false;
  bool                      clearQueue = false;
  std::vector<CombatSpellAction> actions;
  };

struct GuildEcologyDef final {
  std::vector<int32_t> evilSpecies;
  std::vector<int32_t> undeadSpecies;
  std::vector<int32_t> undeadGuilds;
  std::vector<int32_t> sturdyGuilds;
  std::vector<int32_t> trollGuilds;
  std::vector<int32_t> fireCreatureGuilds;
  std::vector<int32_t> fireCreatureSpecies;
  std::vector<int32_t> heatSpecies;
  std::vector<int32_t> coldSpecies;
  std::vector<int32_t> freezeResistantSpecies;
  int32_t              humanSeparator = 16;
  std::vector<int32_t> fireImmuneGuilds;
  std::vector<int32_t> iceImmuneGuilds;
  std::vector<int32_t> evilGuilds;
  std::vector<int32_t> guardAlarmGuilds;
  std::vector<int32_t> predatorGuilds;
  std::vector<int32_t> preyGuilds;
  std::vector<int32_t> fleeOnlyGuilds;
  bool                 hasConfig = false;
  };

struct RoutineBehaviorRulesDef final {
  struct Food final {
    std::string item;
    std::string gesture;
    std::string enterGesture;
    };
  std::map<std::string, std::string, std::less<>> props;
  std::vector<Food> foods;
  std::string foodEndGesture;
  std::vector<std::pair<int32_t, std::string>> practiceGestures;
  std::string bedScheme = "BEDHIGH";
  std::string fleeOverlay = "HUMANS_FLEE.MDS";
  std::string sanctumWaypoint;
  std::string sanctumItem;
  std::string sanctumFreepoint;
  };

struct RulesDef final {
  std::string                    id;               // optional canonical "ns:rules"
  std::map<std::string, int32_t> startAttrs{
    {"hp", 100}, {"hp_max", 100}, {"mana", 50}, {"mana_max", 50}, {"str", 15}, {"dex", 15}
    };
  bool                           hasStartAttrs = false;
  std::map<std::string, int32_t> maxAttrs{
    {"hp", 2000}, {"hp_max", 2000}, {"mana", 1000}, {"mana_max", 1000}, {"str", 300}, {"dex", 300}
    };
  std::vector<int32_t>           xpThresholds;     // optional explicit XP needed per level (index 0 -> lvl 2)
  int32_t                        xpBase     = 500; // fallback linear/quadratic curve: base * lvl + step * lvl*(lvl-1)/2
  int32_t                        xpStep     = 250;
  int32_t                        lpPerLevel = 10;
  int32_t                        hpPerLevel = 12;
  CombatRulesFlags               combat{};
  float                          tradeMultiplier     = 0.3f;
  float                          fallDamageThreshold = 1000.f;
  std::string                    hudPreset           = "default"; // "default" | "minimal" | "custom"
  CombatFormulaRulesDef          combatFormula{};
  ProgressionRulesDef            progression{};
  TradeRulesDef                  trade{};
  CrimeRulesDef                  crime{};
  TransferRulesDef               transfer{};
  std::map<std::string, int32_t, std::less<>> perceptionRanges; // PERC_* name -> cm
  FocusPresetDef                 focusNormal{};
  FocusPresetDef                 focusMelee{};
  FocusPresetDef                 focusRanged{};
  FocusPresetDef                 focusMagic{};
  int32_t                        npcDamDiveTime    = 100;
  int32_t                        viewTimePerChar   = 550;
  int32_t                        whirlwindDuration = 10000;
  std::array<int32_t, 3>         storyNpcTypes{0, 2, 3};
  PicklockSoundsDef              picklockSounds{};
  AmbientInvTableDef             ambientInv{};
  AivarSlotsDef                  aivarSlots{};
  GuildEcologyDef                guildEcology{};
  std::vector<CombatSpellGroup>  combatSpells;
  std::vector<std::string>       replenishAmmo;
  std::string                    finishingWeapon;
  RoutineBehaviorRulesDef        routineBehavior{};
  CombatMeleeTuningDef           combatMelee{};
  CombatArcheryTuningDef         combatArchery{};
  std::map<std::string, std::string> heroFeedbackSvm;
  std::string                    combatFormulaHook;
  std::string                    levelUpHook;
  bool                           disabled = false;
  std::string                    ownerMod;

  void syncTradeSellMultiplier(float value) noexcept {
    tradeMultiplier      = value;
    trade.sellMultiplier = value;
    }

  int32_t xpRequiredForLevel(int32_t targetLevel) const noexcept {
    if(progression.allowLevelZero || progression.mode == "gothic2") {
      if(targetLevel <= 0)
        return 0;
      if(!xpThresholds.empty() && size_t(targetLevel) < xpThresholds.size())
        return xpThresholds[size_t(targetLevel)];
      const int64_t step = std::max<int32_t>(1, progression.xpPerLevelStep);
      const int64_t req  = (int64_t(targetLevel) * int64_t(targetLevel + 1) / 2) * step;
      return int32_t(std::min<int64_t>(req, std::numeric_limits<int32_t>::max()));
      }
    if(targetLevel <= 1)
      return 0;
    const size_t idx = size_t(targetLevel - 2);
    if(!xpThresholds.empty()) {
      if(idx < xpThresholds.size())
        return xpThresholds[idx];
      const int32_t last = xpThresholds.back();
      const int32_t extra = int32_t(idx - xpThresholds.size() + 1);
      return last + extra * std::max<int32_t>(100, xpStep);
      }
    const int32_t n = targetLevel - 1;
    return xpBase * n + (xpStep * n * (n - 1)) / 2;
    }
  };

// --- SDK v2.0 synchronous hooks ---

struct CombatFormulaInput final {
  EntityId    attacker{};
  std::string attackerSymbol;
  EntityId    victim{};
  std::string victimSymbol;
  std::string kind = "melee"; // "melee" | "ranged" | "spell"
  int32_t     attackerStrength  = 0;
  int32_t     attackerDexterity = 0;
  int32_t     weaponDamage      = 0;
  int32_t     victimProtection  = 0;
  int32_t     spellId           = 0;
  int32_t     defaultDamage     = 0;
  bool        critical          = false;
  };

struct CombatFormulaResult final {
  int32_t damage   = 0;
  bool    critical = false;
  bool    handled  = false;
  };

struct LevelUpHookInput final {
  EntityId entity{};
  int32_t  oldLevel   = 1;
  int32_t  newLevel   = 2;
  int32_t  totalXp    = 0;
  int32_t  lpGained   = 10;
  int32_t  hpGained   = 12;
  };

struct LevelUpHookResult final {
  int32_t lpGained = 10;
  int32_t hpGained = 12;
  bool    modified = false;
  };

} // namespace modkit
