# Two Levels of Human Equilibrium – A Step 4 NRFTW

2026-10-31. Mechanical code: `28500b219`. Test setup: [`melee-stagger.bench`](../../../scripts/bench/melee-stagger.bench). Current behavior and switches — [physics.md](../../../docs/physics.md#how-it-works-now).

`[GAME] melee_stagger=1` it works together with `melee_posture=1`: the 100 scale stuns standing at 1500 ms, a heavy hit on `posture` starts the previous knockdown. The ×1,5 bonus works for all three causes of stunning, the threshold takes into account the class of armor worn, the 2H swing and the blow from above are protected from interruption to the end of the blade window. OFF returns to the old mechanics. View, beasts, monsters, P30 entrances, prices and parrying rules did not change.

## Mac-smock ON/OFF

One assembly, `NEWWORLD.ZEN`, seed 73013. The scale is filled with the `strike` command via the `Npc::takeDamage` standard, without contact geometry; then the hero strikes a real side-kick 1H or 2H through the `press action` / `tap left`. To hit the stunned fixed position of the target; `pin` not switch off body reactions. The 2H strike in OFF mode becomes a standard strike from above on the already lying one.

```sh
BENCH_HOST=local WORLD=NEWWORLD.ZEN NO_BUILD=1 \
MELEE_POSTURE=1 MELEE_STAGGER=1 MELEE_PHYSICS_HITS=1 \
MELEE_PARRY=1 MELEE_PARRY_AI=1 JIVAT_BODY_TRACE=1 TIMEOUT=300 \
scripts/bench.sh melee-stagger .bench/melee-stagger-on2-20261031

BENCH_HOST=local WORLD=NEWWORLD.ZEN NO_BUILD=1 \
MELEE_POSTURE=1 MELEE_STAGGER=0 MELEE_PHYSICS_HITS=1 \
MELEE_PARRY=1 MELEE_PARRY_AI=1 JIVAT_BODY_TRACE=1 TIMEOUT=300 \
scripts/bench.sh melee-stagger .bench/melee-stagger-off-20261031
```

| Event for Screenplay | ON | OFF |
|---|---:|---:|
| Hits/records `damage` | 56 | 56 |
| `stun_start(reason=posture, duration_ms=1500)` / `stagger` | 3 | 0 |
| Stunners `parried`, 1000 ms | 2 | 2 |
| Stunners `guard_break`, 1000 ms | 1 | 1 |
| Knockdowns | 1 | 3 |
| Knockdowns `cause=heavy_on_staggered`, `heavy=two_handed` | 1 | 0 |
| Getting hit with `stun_bonus=1.5` | 32 | 0 |
| Getting hit with `super_armor=true` | 10 | 0 |
| Script errors | 0 | 0 |
| Completion code `bench.sh` | 0 | 0 |

Numbers taken from `events.jsonl`, `run/melee-posture.jsonl` and `run/melee-blade-shadow.jsonl` in the local folders specified `.bench/` (not included in git). `stun_bonus` — numerical multiplier 1 or 1,5; `super_armor` — boulder.

- **Light kick:** at ON the bandit scale was filled in at 2467 ms; stunning ended at 3967 ms - exactly 1500 ms.  `T_1HATTACKL` hit recorded `stun_bonus=1.5`, damage 8; fall in this segment 0. At OFF, the bandit fell to 2467 ms just off the scale.
- **Heavy hit:** the second stunner of the bandit at ON began on 13801 ms.  `T_2HATTACKL` hit caused 19 damage with 1,5 bonus and 14534 ms launched `heavy_on_staggered / two_handed`; same moment `stun_end(reason=knockdown)`. The fall of HP itself did not remove: `knockdown_health` — 99131 → 99131. Recovery and recovery are completed normally. With OFF scale dropped the bandit already on 13801 ms.
- **Other causes:** two 2H hits on a bandit with `parried` and `guard_break` causes and one hit by a bandit on a stunned hero gave 3 a bonus ×1,5 at ON, no knockdowns. Duration of each stunning – 1000 ms. At OFF, the same 3 stuns are preserved, there is no bonus.
- **Super-armour hero:** 10  2H recorded `super_armor=true`, damage and scale passed. Tenth filled the scale: `posture` at 26734 ms, end at 28234 ms. Next 11 hits in this segment received a bonus ×1,5. At OFF on 26734 ms, the hero immediately fell; no super armor records.
- **Magazines:** both of these slags are in the hands of the ON `stun_bonus=1.5`; all 32 bonuses are present in the `defence_result`. With OFF, all factors are equal to 1, all the features of super armor — false.

Preparation required one repetition of ON: the original run of `.bench/melee-stagger-on-20261031` reached `done` and gave the same numerical events, but the shell ended with the code 2, as `bench.sh` was changed during its execution. New scenario added to existing list `-nointro`; ON and OFF were run with a stable script and ended with code 0. It's a failure of preparation, not a failure of mechanics.

The Ryzen duel matrix was not launched. These 56 hits on the mode check the rules;  0,2–0,5 knockdown frequency was not assessed. Video recording and species assessment not performed.

## Contracts and assembly

| Verification | Result |
|---|---|
| `cmake --build Jivat/build --target gothic-physics-contract gothic-meleeparry-contract gothic-meleestamina-contract` launching all three contracts | final 3/3, exit 0 |
| `uv run --with pytest pytest scripts/tests/test_melee_balance_report.py -q` | 7 passed, 0,23 s, exit 0 |
| `cmake --build Jivat/build --target check-bodypolicy` | 4  1280 steps, 0 discrepancies, exit 0 |
| `CMAKE_BUILD_PARALLEL_LEVEL=6 scripts/build-engine.sh` | exit 0 |
| `bash -n scripts/bench.sh scripts/ryzen.sh scripts/melee-balance-remote.sh` | 3/3, exit 0 |
| `git diff --check` | exit 0 |

New checks added to existing `gothic-physics-contract`: two-handed, down 0,6 / 0,59, boost 40 / 39,9;  39 / 40 / 79 / 80 armor classes and multipliers 1 / 1,15 / 1,3; causes of stunning 1000 / 1000 / 1500 ms. The first attempt at the contract revealed the rounding of `0.6f * speed` at the exact boundary: the `(80, -60, 0)` vector was mistakenly rejected. Comparison corrected by a fraction of vertical speed; second attempt was made. Parrying and Endurance Contracts Have Passed Since First Launch. Report test checks `stuns_posture`, amount, duel values and unknown cause.

## The duel matrix

64  native duels on Ryzen, `melee_stagger` OFF → ON with endurance enabled, frame stop, parry and `melee_parry_ai`. Data — `/mnt/shared/gothic-ai/melee-balance-stamina/runs/stagger-{off1,on1}/`.

| | 1H | 2H | Original Gothic |
|---|---|---|---|
| Knockdowns to a duel | 0,47 → 0,08 | 0,81 → 0,09 | — |
| Stunned by balance in duel | — → 0,22 | — → 0,53 | — |
| Stunned just for a duel | 1,97 → 2,03 | 0,16 → 1,06 | — |
| Damage per second | 24,5 → 28,9 | 24,4 → 32,4 | 22,5 / 22,0 |
| Length of battle | 17,8 → 14,9 s | 16,1 → 11,7 s | 16,5 / 19,0 s |

What ends in stunning equilibrium: 1H 5 knockdowns, 5 deaths from impact ×1,5, 4 expired without hitting;  2H 6, 10 and 18. The two-man rarely manages to make the next swing for 1,5 s ×1,5 blows on the stunned give 34% all the damage to 1H (mainly after parrying) and 18% y 2H. Super armor kept a swing in 81 from 449 hits on two-hander.

Knockdowns are smaller than the 0,2–0,5 benchmark, the fight is shorter than the original. The balance at this step is not adjusted (user decision 2026-11-01): the number of combat will be adjusted by a separate common balancing system with its test benchs and models, and the transfer steps check the mechanics.
