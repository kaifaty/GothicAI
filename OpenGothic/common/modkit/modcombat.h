#pragma once

#include "entityid.h"
#include "itemprops.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace modkit {

// Phase 4 synchronous combat hook input (`damage.calculate`, read-only, budget <= 0.25 ms).
struct DamageHookInput final {
  EntityId                         attacker{};
  std::string                      attackerSymbol;
  EntityId                         victim{};
  std::string                      victimSymbol;
  std::string                      kind;          // "melee" | "ranged" | "spell"
  std::string                      weaponId;      // canonical item ID or ""
  ItemUid                          weaponUid{};
  std::optional<ItemInstanceProps> weaponProps;
  int32_t                          spellId     = 0;
  int32_t                          baseDamage  = 0;
  bool                             critical    = false;
  bool                             invincible  = false;
  };

struct DamageHookResult final {
  int32_t damage   = 0;
  bool    critical = false;
  bool    modified = false;
  };

// Phase 4 synchronous spell hook input (`spell.cast`, read-only, budget <= 0.25 ms).
struct SpellCastHookInput final {
  EntityId    caster{};
  std::string casterSymbol;
  EntityId    target{};
  std::string targetSymbol;
  int32_t     spellId        = 0;
  std::string spellItemId;   // canonical item ID of rune/scroll
  ItemUid     spellItemUid{};
  bool        isScroll       = false;
  int32_t     castLevel      = 1;
  int32_t     manaCost       = 0;
  int32_t     damagePerLevel = 0;
  };

struct SpellCastHookResult final {
  bool    cancelled   = false;
  float   damageScale = 1.0f;
  int32_t bonusDamage = 0;
  };

// Phase 4 death loot hook (`loot.roll`, read-only).
struct LootRollInput final {
  EntityId    victim{};
  std::string victimSymbol;
  EntityId    killer{};
  std::string killerSymbol;
  bool        isMonster = false;
  };

struct LootDropEntry final {
  std::string                      itemId;
  uint32_t                         count = 1;
  std::optional<ItemInstanceProps> props;
  };

// Phase 4 dynamic item tooltip hook (`item.tooltip`, read-only, budget <= 0.25 ms).
struct TooltipRow final {
  std::string label;
  std::string value;
  };

// Phase 4 declarative native UI panel (`tx:show_panel` / `ModPanelMenu`).
enum class PanelTone : uint8_t {
  Normal = 0,
  Accent = 1,
  Muted  = 2,
  Good   = 3,
  Warn   = 4,
  };

struct PanelRowDef final {
  std::string label;
  std::string value;
  PanelTone   tone = PanelTone::Normal;
  };

struct PanelActionDef final {
  std::string id;
  std::string label;
  bool        enabled = true;
  };

struct PanelSpec final {
  std::string                 id;       // canonical "mod:panel"
  std::string                 title;    // UTF-8 header
  std::string                 subtitle; // optional UTF-8 subheader
  std::vector<PanelRowDef>    rows;
  std::vector<PanelActionDef> actions;
  std::string                 ownerMod;
  };

// Read-only weapon summary for `query.active_weapon(entity)`.
struct ActiveWeaponInfo final {
  std::string                      itemId;
  ItemUid                          uid{};
  std::optional<ItemInstanceProps> props;
  };

} // namespace modkit
