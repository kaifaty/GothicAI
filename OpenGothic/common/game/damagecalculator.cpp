#include "damagecalculator.h"
#include "game/gamerules.h"
#include "modkit/rpg_rules.h"
#include "world/objects/npc.h"
#include "world/world.h"

DamageCalculator::Val DamageCalculator::damageValue(Npc& src, Npc& other, const Bullet* b, bool isSpell, const DamageCalculator::Damage& splDmg, const CollideMask bMsk, int critRoll, int32_t spellId) {
  return src.world().rules().damageValueWithSpell(src, other, b, isSpell, splDmg, bMsk, critRoll, spellId);
  }

float DamageCalculator::meleeMultiplier(float speedCmS, float typicalCmS, float bladeFraction, float surfaceAngleDeg, size_t targetIndex) {
  modkit::RulesDef defaults;
  defaults.combatFormula.mode = "gothic2";
  return modkit::RpgDamageCalculator::meleeMultiplier(defaults, speedCmS, typicalCmS, bladeFraction, surfaceAngleDeg, targetIndex);
  }

float DamageCalculator::meleeMultiplier(GameRules& rules, float speedCmS, float typicalCmS, float bladeFraction, float surfaceAngleDeg, size_t targetIndex) {
  return rules.meleeMultiplier(speedCmS, typicalCmS, bladeFraction, surfaceAngleDeg, targetIndex);
  }

int32_t DamageCalculator::vanillaChance(GameRules& rules, int32_t hitChance, float dist) {
  return rules.vanillaChance(hitChance, dist);
  }

DamageCalculator::Val DamageCalculator::damageFall(Npc& npc, float speed) {
  return npc.world().rules().damageFall(npc, speed);
  }

int32_t DamageCalculator::damageTypeMask(Npc& npc) {
  return modkit::RpgDamageCalculator::damageTypeMask(npc);
  }

DamageCalculator::Damage DamageCalculator::rangeDamageValue(Npc& src) {
  return src.world().rules().rangeDamageValue(src);
  }
