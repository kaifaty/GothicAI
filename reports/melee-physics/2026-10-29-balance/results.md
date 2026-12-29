# Balance of physical combat – the complete matrix 29.10.2026

Comparison of the original Gothic (`vanilla`: `melee_blade_shadow`, `melee_physics_hits`, `melee_posture` off) with current `main` (`posture-on`: all three on) on single sids. Main `5749adcfd`,  64 duels per series, 100000–100063 seats, limit 60 s Fighters - mirror pair of arena (300 HP, strength and agility 60, leather, protection 30); double-handed — `ITMW_2H_BAU_AXE`. Tools and definitions of metrics - in [README](README.md).

Running: `scripts/melee-balance-remote.sh --run-name balance-main-5749adc`, exit 0. Data and `balance.json` / `balance.md`: `/mnt/shared/gothic-ai/melee-balance/runs/balance-main-5749adc/`.

## Summary

| Series | Wins/Losses/Timeouts | Duration, c: mean/median | Percentage of hits | Damage for hitting | Damage per second | Knockdowns to duel |
|---|---|---|---:|---:|---:|---:|
| native 1h, original | 39 / 25 / 0 | 16,5 / 15,3 | 75,5% | 39,6 | 22,5 | — |
| native 1h, main | 34 / 30 / 0 | 22,2 / 21,7 | 55,2% | 33,8 | 16,7 | 1,09 |
| native 2h, original | 25 / 39 / 0 | 19,0 / 18,2 | 84,7% | 45,0 | 22,0 | — |
| native 2h, main | 32 / 31 / 1 | 23,5 / 21,6 | 61,0% | 38,6 | 16,0 | 1,25 |
| P30 1h, original | 64 / 0 / 0 | 9,8 / 10,0 | 93,5% | 38,9 | 31,5 | — |
| P30 1h, main | 63 / 1 / 0 | 23,2 / 21,8 | 47,7% | 34,0 | 16,7 | 1,31 |

The share of hits - hits with damage from the started strokes of both fighters. The duel damage in both modes is the same (370–417 HP for two): the speed changes, not the outcome.

## Knockdowns

| Series | duel with 0 / 1 / 2 / 3+ | Repeated knockdown ≤10 with after lifting, duel | Time to lie down, share of duel to fighter | Damage down, fraction | Top-down strikes: started/hit |
|---|---|---:|---:|---:|---:|
| native 1h | 11% / 72% / 16% / 2% | 0,03 | 14–16% | 11% | 5 / 4 |
| native 2h | 11% / 59% / 25% / 5% | 0,13 | 15–17% | 12% | 6 / 1 |
| P30 1h | 2% / 69% / 27% / 3% | 0,27 (all-against P30) | counter-fighter P30 32% | 13% | 9 / 5 |

The first downed lost in 83% (native 1h), 84% (2h) and 97% (P30) duels. Knockdown is almost always given to those who already lose  native 1h in 52 of 57 solved duels first to fall to this at the moment, it lagged behind more than 20 HP, in 2h - in 50 from the top 56. For comparison: the original fighter, who lagged behind on 60 HP, loses in 59% (1h) and 69% (2h) duels. Knockdown doesn't turn the fight around, but almost takes away the chance to recoup.

## Where the misses come from

Native 1h, main, 1269 swing:
- 45% the strokes that the original rules would count (`applied`) were not brought to the body (498 from the original 1118);  2h — 41% (349 of Q 859). The gap between the torsos at misses - median 67 cm (1h) and 74 cm (2h): fighters close, the blade passes by.
- 31% (172 from 548) occurs while the target is lying or standing up;  2h — 38% (146 of Q 385). On the lying and rising target falls 31% swings (79 from the 251). A NPC kick from above is rare: 5 times over a 64 duel with a 251 swing over a reclining one.
- On the worthwhile target gets 61% swings against 75,5% in the original.

Blade against wall stops at 0 Arena: open playground.

## Conclusions

1. **Knockdowns are too many.** 1,1–1,3 for a duel, at least one in 89–98% duels; guide 0,2–0,8. With a two-handed, every third duel gives two or more. The knockdown is given to the loser and consolidates his defeat (83–84% vs. 59–69% in the laggard in the original).
2. **The fight is a third longer** (native +34% single-handed, +24% with two-handed,)damage per second −26…−27%. Causes: Three times more misses (2,8 → 8,6 duel in 1h), damage for hitting −15% (speed multiplier of the blade), about 15% time each fighter lies or gets up.
3. **NPC wave wasted.** A third of all misses on a lying or rising target, while a blow from above almost does not happen. This is the kind of fight that the player will see in every dump NPC.
4. **Repeated knockdowns are rare with one-handed see below (0,03 the)two-handed and the two-handed (0,13) and P30 (0,27).**  4 immunity works after lifting, but P30 has learned to finish off the risen: his opponent lies a third of the duel.
5. **P30 cannot fit into a physical blade:**  93,5% → 47,7% – duel three times longer. He was taught the rules of the original; it continues to win (63 / 1) but looks worse. We need a separate cycle of additional training, not the correction of mechanics.

The battle of the hero with NPC this matrix does not cover: in the arena both fighters — NPC.  1–3 ’s conclusions are partially related to the hero: his knockdowns and misses are considered according to the same rules, but the player makes decisions.

## What is proposed

1. Reduce knockdown frequency to 0,4–0,8 duel: bruising the equilibrium threshold (currently 120 N·s × mass / 75) on native 1h and 2h by 64 duels and the choice of multiplier that falls into the landmark with both weapons.
2. NPC do not wave at the rising target and on the impact lying outside the distance from above: wait or approach the finishing distance. First, find out why the top kick starts 5 times 251.
3. Failures on a worthwhile goal (61% vs. 75,5%) – to return to them with the physical block, after points 1–2.
4. P30 train on physical hits with a separate task.

## The knockdown threshold from skill

User solution: knockdown frequency is part of pumping through Gothic talents, resilience also grows from them.

Searching the common threshold multiplier (`JIVAT_MELEE_POSTURE_SCALE`), native, by 64 duels, the same seds:

| Multiplier | 1h: knockdown | 2h | 1h: knockdown duels | Duration of 1h, with |
|---:|---:|---:|---:|---:|
| 1 | 1,09 | 1,25 | 11% | 22,2 |
| 1,5 | 0,33 | 0,36 | 67% | 20,1 |
| 2 | 0,06 | 0,13 | 94% | 19,0 |
| 3 | 0 | 0 | 100% | 18,7 |

Launches `sweep-k1p5`, `sweep-k2`, `sweep-k3` in `/mnt/shared/gothic-ai/melee-balance/runs/`.

Formula (`MeleeImpact::skillThresholdScale`): = 1,2 × D /A multiplier where A = clamp(0,7 + 0,005 x percent ownership the attacker's weapon + 0,002 × (force - 60), 0,5…1,4), D = 0,8 + 0,004 x best 1H/2H percentage target. Indicators of the brute force curve:

| Fight | Multiplier | Expected knockdowns for duel |
|---|---:|---:|
| two Masters of 60%, Force 60 (Arena) | 1,25 | ~0,6 |
| hero of the High (100%, Force 100) against the Thieves 30% | 0,86 | >1,5 |
|  30% Robber, the power of 40 against a pumped hero | 1,78 | ~0,15 |
| hero in the Beginning (10%, Force 15) vs. the Thieves 30% | 1,67 | ~0,2 |

Check for main + editing, by 64 duel (`skill-v1`). In the arena, the paladin has a two-handed percentage higher than the one-handed one, so its stability is 1,272 against 1,248 in the robber.

| Series | Knockdowns for duel | duel 0 / 1 / 2 / 3+ | Repeated duels | The first feller lost | Duration, with |
|---|---:|---|---:|---:|---:|
| native 1h | 0,66 | 45% / 44% / 11% / 0% | 0,02 | 74% | 21,5 |
| native 2h | 0,75 | 38% / 52% / 9% / 2% | 0,06 | 83% | 22,5 |
| P30 1h | 1,06 | 5% / 84% / 11% / 0% | 0,11 | 100% | 20,5 |

Native I got into the 0,4–0,8 with both weapons. P30 he knocks down his opponent in almost every duel: it is his tactics, not the threshold; jelly further education. The duration of the fight has not changed: it is kept misses (paragraphs 2–3 sentences above). Different percentages of ownership of the fighters of the arena does not check: both have the same status; direction `check-physics`.
