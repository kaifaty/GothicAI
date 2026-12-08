#include "damagecalculator.h"
#include "game/gamescript.h"
#include "modkit/rpg_rules.h"
#include "physics/dynamicworld.h"
#include "world/benchhooks.h"
#include "world/objects/npc.h"
#include "world/world.h"

DamageCalculator::Val DamageCalculator::damageValue(Npc& src, Npc& other, const Bullet* b, bool isSpell, const DamageCalculator::Damage& splDmg, const CollideMask bMsk, int critRoll, int32_t spellId) {
  auto& script = src.world().script();
  auto randFn  = [&script](uint32_t max, const Npc* actor) {
    return script.rand(max, actor);
    };
  return modkit::RpgDamageCalculator::damageValue(
    script.activeRules(),
    script.guildTraits(),
    randFn,
    src,
    other,
    b,
    isSpell,
    splDmg,
    bMsk,
    critRoll,
    spellId,
    script.combatFormulaCallback(),
    script.symbolName(src.instanceSymbol()),
    script.symbolName(other.instanceSymbol()),
    Bench::isActive(),
    [](const char* msg) { Bench::note(msg); });
  }

float DamageCalculator::meleeMultiplier(float speedCmS, float typicalCmS, float bladeFraction, float surfaceAngleDeg, size_t targetIndex) {
  modkit::RulesDef defaults;
  defaults.combatFormula.mode = "gothic2";
  return modkit::RpgDamageCalculator::meleeMultiplier(defaults, speedCmS, typicalCmS, bladeFraction, surfaceAngleDeg, targetIndex);
  }

float DamageCalculator::meleeMultiplier(const GameScript& script, float speedCmS, float typicalCmS, float bladeFraction, float surfaceAngleDeg, size_t targetIndex) {
  return modkit::RpgDamageCalculator::meleeMultiplier(script.activeRules(), speedCmS, typicalCmS, bladeFraction, surfaceAngleDeg, targetIndex);
  }

int32_t DamageCalculator::vanillaChance(const GameScript& script, int32_t hitChance, float dist) {
  return modkit::RpgDamageCalculator::vanillaChance(script.activeRules(), hitChance, dist);
  }

DamageCalculator::Val DamageCalculator::damageFall(Npc& npc, float speed) {
  auto& script = npc.world().script();
  return modkit::RpgDamageCalculator::damageFall(script.activeRules(), &script.guildVal(), DynamicWorld::gravity, npc, speed);
  }

int32_t DamageCalculator::damageTypeMask(Npc& npc) {
  return modkit::RpgDamageCalculator::damageTypeMask(npc);
  }

DamageCalculator::Damage DamageCalculator::rangeDamageValue(Npc& src) {
  return modkit::RpgDamageCalculator::rangeDamageValue(src.world().script().activeRules(), src);
  }
