#pragma once

#include "contentregistry.h"
#include "game/rpgvocabulary.h"
#include "game/scripttypes.h"
#include "modtransaction.h"
#include "modv2schemas.h"
#include "world/records/spellrecord.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>

class Item;
class Npc;
class Serialize;
class VisualFx;
class World;

namespace modkit {

class ModHost;

using DocumentSink       = std::function<bool(Npc& actor, const DocumentOpenSpec& spec)>;
using MapSink            = std::function<int32_t(Npc& player, const ItemArchetype& mapItem)>;
using PrintScreenHandler = std::function<bool(std::string_view, int32_t, int32_t, std::string_view, int32_t)>;

struct RpgEffectEnv final {
  const ContentRegistry* registry        = nullptr;
  ModHost*               modHost         = nullptr;
  IScriptSymbolBridge*   symbolBridge    = nullptr;
  DocumentSink           documentSink;
  MapSink                mapSink;
  PrintScreenHandler     printScreenHandler;
  bool                   manaAlreadyPaid = false;
  };

// Shared RPG execution runtime for item use, equipment changes, armor/artifact sets,
// document construction, map hotkeys, and healing/mana hotkey potion selection.
class ItemEffectRuntime final {
  public:
    void reset();
    void save(Serialize& fout) const;
    void load(Serialize& fin);

    int32_t getFlag(const IScriptSymbolBridge* bridge, std::string_view key, int32_t fallback = 0) const;
    void    setFlag(IScriptSymbolBridge* bridge, std::string_view key, int32_t value);

    bool executeUse(Npc& actor, Item& item, const ItemArchetype& arch, const RpgEffectEnv& env);
    bool executeEquipChange(Npc& actor, Item& item, const ItemArchetype& arch, bool equip, const RpgEffectEnv& env);

    static DocumentOpenSpec     buildDocumentSpec(const ItemDocumentDef& doc, const IScriptSymbolBridge* bridge);
    static const ItemArchetype* pickBestHotkeyPotionArch(const Npc& player, std::string_view group, bool mana,
                                                         int32_t missing, const ContentRegistry& registry);
    static void                 pickHotkeyPotion(Npc& player, std::string_view group, const ContentRegistry& registry);
    static int32_t              openMap(Npc& player, const ContentRegistry& registry, const MapSink& sink = {});

  private:
    static std::string normalizeKey(std::string_view key);
    void applyEquipEffectsList(Npc& actor, Item& item, const ItemArchetype& arch,
                               const std::vector<ItemEquipEffectDef>& list,
                               bool equip, int32_t signMultiplier,
                               const RpgEffectEnv& env, bool& dispatchedEquipHook);

    std::unordered_map<std::string, int32_t> intFlags;
  };

// Shared RPG execution runtime for spell descriptors, VFX lookup, collision masks,
// direct rune costs, mana investment evaluation, and spell execution.
class SpellRuntime final {
  public:
    void reset();

    static SpellRecord      buildSpellRecord(const SpellDef& def);
    const SpellRecord&      spellDesc(int32_t spellId, const ContentRegistry* registry);
    static const VisualFx*  spellVfx(int32_t spellId, const ContentRegistry* registry);
    static PhysicalSpell    physicalSpell(int32_t spellId, const ContentRegistry* registry);
    static int32_t          directRuneManaCost(int32_t spellId, const ContentRegistry* registry,
                                               const ModHost* modHost = nullptr);
    static std::string_view spellCastAnim(Npc& npc, Item& item, const ContentRegistry* registry);
    static CollideMask      canNpcCollideWithSpell(Npc& npc, Npc* shooter, int32_t spellId,
                                                   const ContentRegistry* registry,
                                                   const IScriptSymbolBridge* bridge = nullptr);
    static int32_t          evaluateMana(Npc& npc, Npc* target, int32_t manaInvested, bool release,
                                         const RpgEffectEnv& env);
    static void             applyVictim(Npc& caster, Npc& target, const SpellDef& spell);
    static void             executeCast(Npc& npc, Npc* target, Item& item, const RpgEffectEnv& env);

  private:
    std::unordered_map<int32_t, SpellRecord> spellRecordCache;
    SpellRecord                              emptyRecord{};
  };

} // namespace modkit
