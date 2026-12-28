# Catch a long-range fight in the game

28 november 2026. `JIVAT_FAR_FIGHT=1`, default-off. In a windowless game, the hero left the fighting farmer and bandit, returned to them alive and inflicted damage with his weapon. The winner of the hero’s departure is not selected.

## What's being transmitted

Participants must already attack **each other**, see the enemy, be at a strike distance and beyond 60 m from the hero, outside the frame and visible shadow. Open swing, native projectile in flight, an outside attacker or external control leave the engine fighting. [Executive](../../../Jivat/common/world/worldobjects_farfight.cpp) keep one term per fighter. Damage, defense, death and knockout use the rules of the game; the pace and chance of hand-to-hand hits - approximation. Parity of outcomes with physical duels was not measured.

Between deadlines, fighters are excluded from the circumvention of `Npc::tick`, passing poses and its late stages. Collision bodies removed. When hit, a real arrow or mana is spent, the HP of the person itself changes NPC. At the entrance, each fighter receives one grain from the game generator; further hit and crit throws use its own 32-bit state.  `worlds/<имя>/far-strikes` contains terms, order, and these states. It is a game performer, separate from `Society::Combat` in the test environment and server `hits_v3`.

## What happened in the game

Windowless `NEWWORLD.ZEN`, Mac, step 33–34 ms:

| Verification | Observation |
|---|---|
| The hero's departure and return | Two fighters, 8 long-range attempts. On the Return - 0 fighters in line. Native stroke took off 52 HP. Then the hero's blows from the game input removed the bandit yet again 5 + 5 HP; queue didn't decide the outcome. |
| Saving in the middle of an exchange | Both were 550 ms. After the load and four more attempts, the order of the fighters coincided, the absolute timing of the next attacks (both 17 284 ms), both generator states and the loss of the generator HP (2296 → 2231). The hit is recorded on 12 301 / 12 300 ms due to step phase. After the return, the usual simulation begins. |
| Wolf and scavenger | In the mutual attack - 35 attempts, 16 hits, both survived. When attacked by **wolf**, 16 with registered 9 of its regular hits, response - 0, transmissions — 0. Unilateral hunting and flight is still native. |
| Ammunition | While the two archers were without physical bodies, both had their last arrows changed from 1 to 0 in two attempts. In the next attack, without arrows, the control returned;  `B_CreateAmmo` staff replenished stocks. On the next measurement, both are back in auto combat with 9 arrows. |
| Magic | In a duel between Xardas and Pyrokar and `ITRU_INSTANTFIREBALL`, both queued up with 90 mana, spent on 15 per attempt.  75 manas in both bodies removed; after 12 attempts in both 0 mana, queue empty and bodies returned. `Ice Bolt` allowed by code, not separately run. |
| Intervention and completion | When the bandit was chosen by the third attacker, the queue immediately decreased from 2 to 0. The death was caused by 0 HP and `dead=true`; in a non-death fight, the loser was left with the 1 HP, `down=true`, `dead=false`. In both cases, the line was empty. |

## Price of the queue

One separate run with 18 set pairs of full-time NPC, a still hero and a camera, `JIVAT_FAR_CLASS_PROFILE=1`. At the beginning and end of the measuring window, the 34 and 36 fighters were in line. In 360 steps (12 game seconds), she processed **168 attempts for 0,403 ms total**, or **0,0011 step-by-step**.

This is `tickFarFights` time: checking interest in front of a tick and handling deadlines, including misses. It doesn't include new pairings, late camera check, rendering and the rest of the world. There is no comparison of frame time with the car combat turned off. Measurement does not set the price of a step world with 10 000 NPC and does not prove the achievement of 33 ms.

The main [scripture](../../../scripts/bench/far-fight.bench) uses the usual command to start a fight and enter a hero. [How to reproduce](../../../scripts/bench/README.md#native-npc-calibration-duels). Logs, control saves, additional scenarios and verification of continuations: `~/.local/share/gothic-ai/mass-far-sim/far-fight-v2/`.

## Pilot reconnaissance (30 November 2026, `far-strikes` v3)

The pilot of the ranged combat brought from strictly symmetrical pairs 1 on 1 with rough constants to the working game mode:

- **Calibration of hand-to-hand combat (`hits_v3`):** instead of rough animation and 50% hits in `worldobjects_farfight.cpp`, a `hits_v3`,  220 calibrated to `npcduel` staff duels and 2026-11-02 ([calibration](../../Дальний%20бой%20NPC%20—%20калибровка.md)):  `W1H` strike intervals on the `0/1/2` — `2466 / 2917 / 2585 мс`, `W2H` — `2982 мс`, and the human fist is `2173 мс`, magic - `2000 мс`, beasts and bows / crossbows - according to the staff clips; the chance of `meleeHitPermille(attacker, target)` hit depends on the weapons and range of both fighters (beasts — 50%).
- ** `N vs M` Group Fighting and Unilateral Hunting:** `farOpponent` is a target, and the number of long-range attacking targets is taken into account in the `Npc::farAttackers`. The admission no longer requires a mutual attack and does not reset the queue when a 3 participant appears: 2 combat on 1 (including archer + melee fighter) and the one-sided hunt of the beast for a fleeing target work. Stopping combat (`stopFarFight`) bypasses the attacker/target communication component through BFS; `updateFarFightInterest` checks the hero, camera and shadow for both ends of the rib (`npc` and scalp `farOpponent`).
- **Close-quarter approach to 18 m:** close combat tolerance extended to `1800 см`  `|dy| <= 300 см`. If the distance is greater than the impact radius, `strikeFar` takes the approach step (`<= 250 см`) to check `rayStatic` obstacles, `landRay` support, allowable slope and hero zone; the `farFightApplying` flag prevents its own movement from waking a fighter in the `wakeSociety`. When a cliff, wall or entrance to the hero zone, the control immediately returns to the normal navigation.
- **15 straight-fly:** instead of two runes (`InstantFireball`, `IceBolt`) all 15 pure single-bore runes of direct damage are allowed (`SPL_FIREBOLT`, `SPL_INSTANTFIREBALL`, `SPL_ICEBOLT`, `SPL_ICELANCE`, `SPL_LIGHTNINGFLASH`, `SPL_ZAP`, `SPL_DEATHBOLT`, `SPL_DEATHBALL`, `SPL_CONCUSSIONBOLT`, `SPL_PALHOLYBOLT`, `SPL_PALDESTROYEVIL`, `SPL_DESTROYUNDEAD`, `SPL_WATERFIST`, `SPL_ENERGYBALL`, `SPL_MASTEROFDISASTER`). Scrolls, Charging, AoE, Calls and Freeze Remain Native.
- ** `far-strikes` v3 save and archer's loading crash fix:**  `worlds/<имя>/far-strikes` section is translated to 3 version with explicit `(npc, target, dueDelta, random)` record while maintaining backward read compatibility v2. When checking the loading of 2-on -1 archer on top of the removed target found and fixed hidden SIGSEGV in `Npc::collosionCenter()` (referring to an empty physical body at `MdlVisual::updateAim()` before loading the target body).

### Checks (Mac, `NEWWORLD.ZEN`, `gothic-body-runner`, 30 November 2026)

| Verification | Observation |
|---|---|
| `far-fight.bench` (1v1 + heroism) | `far_fighters=2`, `far_strikes=6 → 10` calibrated cadence `2585 мс` (`W1H` tyre 2), return `far_fighters=0`, standard hits of the hero (`2127 → 2122 → 2117 HP`). |
| Save/download v3 in the middle of a fight (`far-fight`) | `restored`: `far_fighters=2, far_strikes=0`; before returning exactly 4 attempts (`10 - 6 = 4`), exact matching of the blows on `13 634 мс` (`2192 → 2127`, `2388 → 2382`), after `far_fighters=0` return and regular hit (`2127 → 2094`). |
|  2 Group on 1 (archer + near vs bandit) + save v3 | Both strikers (`SLD_815_SOELDNER`, `BAU_904_BAUER`) are held in `farStrikes` (`far_fighters=2`, `far_strikes=8 → 12`, 14 hits, returns `far_fighters=0`). Download v3 in the middle of the battle went smoothly (`ok: true`, `far_fighters=2`, `far_strikes=4`, return `far_fighters=0`). |
|  2 Group on 1 (Pure Hand-to-Hand) | Two Farmers vs. Bandit: `far_fighters=2`, `far_strikes=4 → 6`, 8 hits, return `far_fighters=0`. |
| One-way hunting (wolf → scavenger) | Earlier 0 gears;  `far_fighters=1`, `far_strikes=7 → 20` (13 hits with interval `800 мс`, `900 → 835 HP`), return `far_fighters=0`. |
| Expanded runes (`KDF_500_PYROKAR` vs `KDF_511_DARON`, `SPL_CONCUSSIONBOLT`) | `far_fighters=2`, `far_strikes=5 → 11` (11 hits every `2000 мс`), after the 90 mana has been exhausted net return `far_fighters=0`. |
| Couple measurement of 18 pairs (36 fighters, 12 from a distance): `OFF` vs `ON` | Total wall run time: **`18,45 с → 10,21 с`** (first pair `22,92 с → 10,73 с`, acceleration **1,8–2,1×**).  `far_combat_ms` Delta in a 12-second window: **`1577,3 мс → 635,3 мс`** (**−2,48×**). The queue held 32 fighters and performed 140 strikes for `4,55 мс` in total (**`0,0126 мс/шаг`**). |

### Unified Damage Path and Declarative Rune Admission (30 November 2026)

To make sure that new combat formulas, `ModKit` hooks and simple runes automatically work in auto combat without duplication of code:

- **Single use of hitting (`npc_damage.cpp`):** `Npc::takeDamage` and the new `Npc::applyFarCombatHit` share common `evaluateCombatHit` (`rules.damageValue` + synchronous `ModHost::evaluateDamageCalculate`), `computeNonlethalHit` (including the inspection of navigation and `COLL_DONTKILL`), `emitCombatDamagePerc` (`PERC_ASSESSOTHERSDAMAGE/DEFEAT/MURDER`) and `dispatchModCombatHit` (`ModHost::dispatchCombatHit`).  `strikeFar` also tests `rules.isFriendlyFire` for projectiles and magic.
- **Single hooks caste spells (`npc_ranged.cpp`):** `Npc::commitSpell`  `Npc::commitFarSpellCast` divides `makeSpellCastInput` and `buildSpellDamage` (`ModHost::evaluateSpellCast` with cancellation and `damageScale`/`bonusDamage`, plus `dispatchSpellCast`).
- **Declarative admission of runes (`GameRules::directRuneManaCost`):** hand-list of 15 rune names removed from `worldobjects_farfight.cpp`. `GameScript::directRuneManaCost` outputs the tolerance from the general tables `stockSpellAdmissions`, `stockSpellCasts`, `SpellRecord` (`SPELL_BAD`/`SPELL_NEUTRAL`, `damage_per_level > 0`, without `DAM_FLY`, `is_multi_effect == 0`, `time_per_mana == 0`, `TARGET_COLLECT_FOCUS_FALLBACK_NONE`),  `assessMagic` function is `hasScriptedMagicState`, `physicalSpell` and `VisualFx` ( `secsPerDamage > 0` and secondary AoE collisions are excluded `SPL_FIRESTORM`). Unknown or complex mechanics automatically return `0` and remain in native combat.
- **Verification:** `gothic-modkit-phase4-contract --world <Gothic II>` (live `NEWWORLD.ZEN` with `ember_combat`): `Npc::applyFarCombatHit` bonus `damage.calculate` chilled `Ember Blade` via `modkit:combat_hit` (`700 → 680 °`,  `99 → 98`), `Npc::commitFarSpellCast` applied `spell.cast` (`1,2× + 5`) and wrote off manu `directRuneManaCost` declaratively allowed all 15 straight runes and rejected 22 complex spells (AoE, control, call, charge, treatment, mana drain, `SPL_FIRESTORM`).  `far-fight.bench` (`far_fighters=2`, `far_strikes=6 → 10`, `0`), `runes-expanded.bench` (`far_strikes=5 → 8`return `0`) and `group-2v1.bench` (`far_fighters=2`, `far_strikes=6 → 9`, return `0`).
