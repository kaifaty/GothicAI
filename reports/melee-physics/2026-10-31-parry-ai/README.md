# Native AI: parade under swing and hit on the stunned

2026-10-31.  3 step symmetry of NRFTW, `[GAME] melee_parry_ai=1` by default, only when `melee_parry=1`. People with 1H, 2H and fists; hero and P30 are not affected.

`MV_BLOCK` predicts the nearest future `OPTIMAL_FRAME` of the current target attack segment, taking into account the speed of the layer and the return after the frame stops. Start - contact - window /2 − lead + normal error, σ = 150 − 1,1 × talent MS. Mistake uses RNG FAI; when changing the layer or `sOrigin` is selected again. NPC first holds the move, stand and turn to 600 ms in anticipation of a swing, then waits for the calculated start; total speed limit - 1000 ms. The stunned one has an approach, a turn, a blow with the former endurance gates and `faiWait`.

## Initial Mac Smoke ON/OFF

 [`melee-parry-ai.bench`](../../../scripts/bench/melee-parry-ai.bench): seed 73013, new `NEWWORLD.ZEN`,  1H hero with `cheat god` and `still player on`, immortal `BDT_1013_BANDIT_L`, initial distance 160 cm, native `fight BDT_1013_BANDIT_L player`, 50 attack requests via 1400 ms. Talent of the bandit - 10: window 133 ms, σ 139 ms, aim 66,5 ms. Lead — 0. Bridge is off (`GOTHIC_AI=0`), AI services are not used.

For each run: `BENCH_HOST=local WORLD=NEWWORLD.ZEN NO_BUILD=1 JIVAT_BODY_TRACE=1 MELEE_PARRY=1`, ready base selected through `JIVAT_BASE_FINGERPRINT`; later:

```sh
MELEE_PARRY_AI=1 scripts/bench.sh melee-parry-ai "$PWD/.bench/melee-parry-ai-on"
MELEE_PARRY_AI=0 scripts/bench.sh melee-parry-ai "$PWD/.bench/melee-parry-ai-off"
```

Both launches ended with 0 and `done` codes `bench.log`; the script took 74 433 ms of game time. Raw magazines - `.bench/melee-parry-ai-{on,off}/events.jsonl` in this worktree.

| Counter | ON | OFF |
|---|---:|---:|
| Events of everything | 13 507 | 10 826 |
| `hit_attempt` hero | 11 | 3 |
| `hit_attempt` bandit | 31 | 33 |
| `parade_timed` bandit | 1 | 0 |
| `parade_skipped` bandit | 2 (`no_swing`) | 0 |
| Parrying bandit | 1 | 1 |
| Late defense of the bandit | 0 | 0 |
| Median `parade_ms` of all the bandit's recaptured contacts | 100 ms | 100 ms |
| `stunned_target`: move / turn / attack | 0 / 1 / 1 | 0 / 0 / 0 |
| New phases in the entire journal | 5 | 0 |

 `parade_timed` predicted contact via 100 ms, −166,529663 ms error gave `wait_ms=0`. At 4601 ms, the bandit parried, the hero received `stun_start(reason=parried)`; on 5134 ms the bandit took a hit on him (`stunned_target(action=attack)`), for 467 ms until the end of the stunning on 5601 ms. Median 100 ms inside the 133 ms. OFF retains normal paring, no new phases.

This is a mechanical smock: one broken contact, conclusions about the balance and the share of parations are not. Postponed start, swing change and timeout separately in live combat were not measured. The Ryzen duel matrix was not launched.

Preparation: In the first scenario, the hero pressed `action` only once; after the first parry, the staff `PlayerControl::clearInput` left the following requests without any further request action. It was only 2 `hit_attempt` hero; and there was a parrying on 100 ms and a blow to the stunned. Scenario corrected: release and press action again before each swing. This is the setting of the test environment input, the engine hasn't changed. Before the game launch, one base preparation (code 143) is also stopped to disable the bridge and select the ready base.

## Checks

-  `MAC_BUILD=0 ~/.codex/checks/gothic/engine-targets.sh . gothic-meleeparry-contract gothic-meleestamina-contract gothic-physics-contract` Requested: `gq` ’s Application Withdrawed Before Tests Launch  8 → 5 – Expectation to 13 200 s; exit 143. Under the repository rule, the same three contracts were transferred to the Mac.
- `cmake --build Jivat/build --target gothic-meleeparry-contract gothic-meleestamina-contract gothic-physics-contract` and launch three binarys from `Jivat/build/jivat/`:all 3 coded 0 first-launch. The paring contract checks σ 150/84/40, mid-window at zero error, past start → now, error/lead and approach/turn/hit at stunned.
- `cmake --build Jivat/build --target check-bodypolicy`:  0, 1280 steps, 4 episode, 0 discrepancies; max logits error 9,313225746e−9, max hidden error 5,960464478e−8.
- `scripts/build-engine.sh`:  0 code, first complete Mac build completed; final launch after contracts — `ninja: no work to do`.
- `bash -n` for three modified shell scripts, AST parsing `body_sim_bench.py`, `git diff --check`: code 0.


## Post-matrix correction native

According to the user-provided `parryai-off1` / `parryai-on1` (64 duels native, `MELEE_BALANCE_TASK=gothic-ai/melee-balance-stamina`) oo 1H became 0,11 instead 2,45 the duel, the share of hits increased with 0,710 up to 0,834.  381 PARRY missed 372 s `no_swing`;  2H — 299 from 316. This showed that the move was often chosen before the target was attacked. The matrix in this correction was not started.

Now `MV_BLOCK` starts counting down when performing a move and without swinging waits to 600 ms in the same rack and with a turn to the goal. The swing that appears starts the usual calculation with a new error; `parade_timed.held_ms` it shows the age of the held stroke before calculation.  600 ms – `no_swing` without parade and penalty. Total limit of 1000 ms and `swing_gone` retained. Contract checks 0/599 ms → wait, 600 ms without swing → give up, the swing appeared → consider the start.

In `melee_balance_report.py`, the availability of counters of parrying and stunning is determined by series: if there are events in at least one episode, episodes without them give zeros. The duel amounts and values take into account all episodes. The entire series without events remains unavailable; other data gaps are not reset.

Before checks, `origin/main`, merge-committee is poured into the branch `cb1ffcad2`. Conflicts in the settings lists are resolved with `melee_parry_ai` saved and `placed_items`.

Post-merger checks:

- `uv run --with pytest pytest scripts/tests/test_melee_balance_report.py -q`: **7 passed**,  0 code, including mixed and eventless series.
- `gothic-meleeparry-contract`, `gothic-meleestamina-contract`, `gothic-physics-contract`: **3/3**,  0 code from the first run;  Mac assembly passed.
- `check-bodypolicy`: 1280 steps, 4 episode, **0 divergence**, code 0.
- Mac-smook `melee-parry-ai`, `MELEE_PARRY_AI=1`: code 0, `done`, 9078 events, 44 433 ms game time. The thug **2 `parade_timed`, `held_ms` = 200 and 100 ms**, both are bigger than zero. Expectation of start – 240 and 411 ms, predicted contact – via 287 ms;  10, aim 66,5 ms, 19,044571 and 190,496170 ms. The hero 9 `hit_attempt`, the bandit 18; `parry`, `guard` and `parade_skipped` — 0. This Smook checks for hold; no balance sheet conclusions.

For this Smoak, the script turns the hero to a moving bandit before each of the 50 attack requests, the interval is 800 ms. Equilibrium is disabled only in (`MELEE_POSTURE=0`)so that knockdowns do not break the input; endurance, parrying and stunning included. The team used `GOTHIC_AI=0`, `BENCH_HOST=local`, `WORLD=NEWWORLD.ZEN`, `NO_BUILD=1`, `JIVAT_BODY_TRACE=1`, `MELEE_PARRY=1`, `MELEE_PARRY_AI=1` and ready base via `JIVAT_BASE_FINGERPRINT`. Log — `.bench/melee-parry-ai-wait-on/events.jsonl`.

Preparation after main: the previous base was rejected before the script was launched due to the change in the format of the importer. New imported for 121 773 ms, then selected from local cache; preparation process stopped before the game (code 143). Two preliminary combat runs did not give a case of waiting for a swing: the original scenario chose the only PARRY with `held_ms=0`, and the option with a turn / interval 800 ms did not choose PARRY and gave 2 a knockdown of the hero. After the exclusion of knockdowns received two positive `held_ms`; C++ the green contracts have not changed.

## Matrix after waiting for a swing

64  native duels, with stamina, parrying, frame stop and balance, one build `1af1c4acd`;  `parryai-off3` (`MELEE_PARRY_AI=0`) and `parryai-on3` (`=1`) runs in `/mnt/shared/gothic-ai/melee-balance-stamina/runs/`.

| | 1H OFF | 1H ON | 2H OFF | 2H ON |
|---|---:|---:|---:|---:|
| duel-block | 2,44 | 1,97 | 0,23 | 0,16 |
| parry | 6% | 100% | 100% | 100% |
| slurring | 0,16 | 1,97 | 0,23 | 0,16 |
| battle-time | 0,9% | 10,8% | 1,4% | 1,0% |
| duel-parade | 3,45 | 0,25 | 4,58 | 0 |
| hit-rate | 0,720 | 0,709 | 0,857 | 0,875 |
| per second | 22,4 | 24,5 | 23,6 | 24,4 |
| knockdown | 0,73 | 0,47 | 1,02 | 0,81 |
| fight | 17,1 | 17,8 | 16,7 | 16,1 |
| victory of the main fighter | 40/24 | 32/32 | 33/31 | 39/25 |

`parade_ms`  1H median 100 ms (was 434), all inside the window.  1H 157 calculated parades were given 126 parations (80%), 124 from 126 stunned hit in second of stunning; 285  PARRY moves surrendered without a swing.  2H swings are rare: 11 calculated parades, 10 parrying, all with retaliatory strike, 305 surrenders. There is no protection (the late part of the window): a swing is noticed when before the 100–200 ms contact, and an early error simply puts the parade at once, causing the contact to still fall into the paring window. No exhaustion.

Bottom line: 1H ’s pay block defense became a parry with almost a sure return, stunning took a tenth of the fight, damage per second increased on 9%, a fight of almost the same length.  2H has changed little.
