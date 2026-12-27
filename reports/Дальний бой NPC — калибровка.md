# Long-range NPC combat - calibration

Sizing v1, 2026-11-02. **Reception didn't pass; A decision on the further approach is required.** The option B selected by the training pairs was tested once on 60 postponed duels. It is better than `uncalibrated`, but worse than the constant model; no timeouts and losses HP. `server/src/gothic_ai/gamedata/far_fight.json` left unchanged from `source: "uncalibrated"`.

Current output — [v2: measured parts, acceptance not passed](#v2--measured-parts-acceptance-not-passed-2026-11-02). Below is the report first saved v1; the search for the coefficients is replaced by the evaluation of parts in the same `far_fight_fit.py`.

## Data and recovery of fighters

Run `far-fight-run`, all five parts `duels-000`–`duels-004`: **240  180 training (9 pairs × 2 roles × 10), 60 deferred (3 pair × 2 role × 10)**. Part sizes: 59 / 59 / 59 / 59 / 4. On the first 177 records performed a preliminary fit; after full collection, the choice is repeated only for all 180 trainers. Prior to selection, holdout outcomes were not validated, turned into fighters, or used in assessments. Gathering hasn't restarted. Model countdown from scratch, `TIME_LIMIT_S=120`.

Older shots contain `weapon_damage[8]`, but not `damageTotal`: the recorded weapons have all eight values of zero. [Handbook](../data/npc/far-fight-weapons.json) obtained by direct execution of `C_ITEM` constructors from `GOTHIC.DAT` through ZenKit 1.3.0.4. SHA256 the source matched the game base specified in `programs.json`; hash and exact reading command saved in the directory. The peasant axe `damageTotal=7`, mace - 10, one-handed weapons of the police / mercenaries - 40, two-handed — 60.  `damagetype`, `flags` and `damage[8]` are saved in all seven instances of 12 pairs.

`npcduel` removes the newly created NPC before the weapon is removed. The adapter restores 48 values to `story_eval` and calls the `combatant_from_values` server common: replacing the contribution of the extracted weapon with a worn neighbor, choosing 1H/2H by flags and the corresponding talent / chance of the cretan. For unarmed `VLK_474_BUERGER` `HITCHANCE[0]=0` read from the same DAT. Future images contain `weapon_damage_total` and `hitchance.fist`; checking and checking take both forms.

## Training cells

A/Z/T – victory of attacker/guard/timeout. Loss of HP – median of `(hp_before − hp_after) / hp_max` among all cell winners. Model values - selected B on full training; it's a learning diagnosis, not a delayed acceptance.

| Pair | Attacking defender | n | Observations A/Z/T | Model P(A/Z/T) | HP: record/model | Duration, median with | Death |
|---|---|---:|---|---|---|---:|---:|
| farms | BAU_937_BAUER → BAU_943_BAUER | 10 | 6 / 3 / 1 | 0.438 / 0.383 / 0.180 | 0.481 / 0.188 | 47.367 | 0 |
| farms | BAU_943_BAUER → BAU_937_BAUER | 10 | 6 / 4 / 0 | 0.422 / 0.420 / 0.158 | 0.584 / 0.281 | 77.083 | 0 |
| level-gap | BAU_955_BAUER → SLD_819_SOELDNER | 10 | 0 / 10 / 0 | 0.000 / 0.988 / 0.013 | 0.017 / 0.000 | 10.683 | 0 |
| level-gap | SLD_819_SOELDNER → BAU_955_BAUER | 10 | 10 / 0 / 0 | 0.983 / 0.000 / 0.018 | 0.000 / 0.000 | 6.617 | 0 |
| lobart-equals | BAU_953_BAUER → BAU_955_BAUER | 10 | 4 / 6 / 0 | 0.422 / 0.477 / 0.100 | 0.672 / 0.188 | 52.650 | 0 |
| lobart-equals | BAU_955_BAUER → BAU_953_BAUER | 10 | 6 / 4 / 0 | 0.430 / 0.468 / 0.102 | 0.469 / 0.188 | 48.834 | 0 |
| militia-1h | MIL_318_MILIZ → SLD_815_SOELDNER | 10 | 4 / 6 / 0 | 0.172 / 0.700 / 0.128 | 0.382 / 0.077 | 33.066 | 0 |
| militia-1h | SLD_815_SOELDNER → MIL_318_MILIZ | 10 | 8 / 1 / 1 | 0.693 / 0.168 / 0.140 | 0.000 / 0.038 | 30.100 | 0 |
| militia-2h | MIL_318_MILIZ → SLD_826_SOELDNER | 10 | 0 / 10 / 0 | 0.120 / 0.723 / 0.158 | 0.129 / 0.077 | 25.600 | 0 |
| militia-2h | SLD_826_SOELDNER → MIL_318_MILIZ | 10 | 4 / 0 / 6 | 0.688 / 0.160 / 0.152 | 0.000 / 0.077 | 120.000 | 0 |
| militia-equals | MIL_320_MILIZ → MIL_322_MILIZ | 10 | 3 / 6 / 1 | 0.318 / 0.520 / 0.163 | 0.170 / 0.092 | 21.267 | 0 |
| militia-equals | MIL_322_MILIZ → MIL_320_MILIZ | 10 | 4 / 3 / 3 | 0.460 / 0.360 / 0.180 | 0.000 / 0.092 | 33.033 | 0 |
| onar-1h-2h | SLD_815_SOELDNER → SLD_826_SOELDNER | 10 | 3 / 7 / 0 | 0.333 / 0.585 / 0.083 | 0.690 / 0.000 | 17.717 | 0 |
| onar-1h-2h | SLD_826_SOELDNER → SLD_815_SOELDNER | 10 | 8 / 2 / 0 | 0.570 / 0.365 / 0.065 | 0.000 / 0.000 | 11.633 | 1 |
| peasant-militia | BAU_953_BAUER → MIL_318_MILIZ | 10 | 0 / 10 / 0 | 0.000 / 0.927 / 0.072 | 0.056 / 0.037 | 16.534 | 0 |
| peasant-militia | MIL_318_MILIZ → BAU_953_BAUER | 10 | 8 / 0 / 2 | 0.932 / 0.000 / 0.068 | 0.013 / 0.037 | 25.334 | 0 |
| unarmed-peasant | BAU_955_BAUER → VLK_474_BUERGER | 10 | 9 / 0 / 1 | 0.703 / 0.010 / 0.287 | 0.400 / 0.281 | 62.950 | 0 |
| unarmed-peasant | VLK_474_BUERGER → BAU_955_BAUER | 10 | 0 / 3 / 7 | 0.022 / 0.680 / 0.297 | 0.269 / 0.188 | 120.000 | 0 |

## Method and cross-checking

Goal: sum of logarithms of the probabilities of the outcomes of individual duels: `Σ count(outcome) × log(max(1/800, P(outcome)))`, without renormalization after cut-off. For each cell – 400 of the draws with common random numbers, SHA256 from fixed space `far-fight-fit-v1`, id pairs and roles. Vector calculation reproduces Python RNG (`expovariate` and `randrange`) in order of events; the test compares all 400 outcomes and losses of HP with a scalar server simulator, including one and two zero frequencies. The damage and grain of the server business did not change.

- And: `rate_base`, `rate_per_tier`, `damage_scale`.
- B: A and `max(0, 1 − parry_per_tier × tier_защитника)` multiplier for attacker frequency.
- B: B and `starter_rate` for instigator (`fighter` on server, `attacker` on record).

Deterministic grid: `rate_base=[0.05,0.2,0.8]`, `rate_per_tier=[0,0.5,2]`, `damage_scale=[0.25,1,2]`, `parry_per_tier=[0,0.25,0.5]`, `starter_rate=[0.5,1,2]`: 27 / 81 / 243 points for A/B/B. Then three levels of coordinate refinement with initial steps of `[0.1,0.5,0.25,0.125,0.5]`, each level is half the size of the. At each level, passes are repeated until there is no rigorous improvement; on the plateau the current point is maintained. Equal improving candidates are selected lexicographically. Boundaries, respectively `[0.01,1.6]`, `[0,4]`, `[0.11,4]`, `[0,1]`, `[0.125,8]`.

Cross-checking "without one pair" excludes both directions of the whole pair from fitting. Total 9 of each variant fold; 1040 different estimates of coefficients with reuse of calculations. Geometrical plausibility compared to duel `exp(LL / 180)`. The first option is chosen for which `best / candidate < 1.01`. Deferred couples are not involved.

| Variant | rate_base | rate_per_tier | damage_scale | parry_per_tier | starter_rate | LL teaching | LL CV | The plausibility of a duel CV |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| And | 0.05 | 0.0 | 2.8125 | 0.0 | 1.0 | -135.996818 | -145.641072 | 0.445251 |
| B | 0.05 | 0.0 | 3.0625 | 0.5 | 1.0 | -121.218793 | -141.496497 | 0.455622 |
| V | 0.05 | 0.0 | 3.0625 | 0.5 | 1.0 | -121.218793 | -144.656163 | 0.447694 |

**Selected B:** 0.05 / 0 / 3.0625 / 0.5 / 1 column-order.  CV is better than A on 2.33%, B on 1.77%; the difference with the simpler A is greater than 1%. The role of the instigator did not give additional winnings.  v2 support and `hits_v2` tag for B/B ready, neutrality of extensions fixed by the test; candidate not applied due to acceptance.

| The Excluded Couple | n | LL And | LL B | LL V |
|---|---:|---:|---:|---:|
| farms | 20 | -25.674272 | -18.486741 | -18.486741 |
| level-gap | 20 | -0.430380 | -0.302337 | -0.302337 |
| lobart-equals | 20 | -17.496254 | -15.986654 | -15.986654 |
| militia-1h | 20 | -16.395398 | -16.766328 | -16.766328 |
| militia-2h | 20 | -27.261887 | -22.332943 | -19.781674 |
| militia-equals | 20 | -23.896206 | -20.497933 | -23.007896 |
| onar-1h-2h | 20 | -13.490840 | -14.303582 | -14.303582 |
| peasant-militia | 20 | -7.416564 | -7.637790 | -10.838762 |
| unarmed-peasant | 20 | -13.579270 | -25.182189 | -25.182189 |

## Delayed reception - one launch, not passed

Only the selected B is tested;  holdout variants A/B were not compared and were not adjusted after acceptance. For each cell, the central 95% predictive interval is the 0,025 and 0,975 distribution quantiles `Bin(n, P)`. The number of victories of the attacker and timeouts should fall into the intervals. For ≥3 winners, the absolute difference in the combined median of the lost HP must be ≤0,15.

| Pair | Attacking defender | n | A/Z/T | P(A/Z/T) | Victories A: number / 95% | Timeouts: number / 95% | HP: record/model/difference | HP ≤0,15 | All cell criteria |
|---|---|---:|---|---|---|---|---|---|---|
| bengar-equals | BAU_964_BAUER → BAU_965_BAUER | 10 | 5 / 5 / 0 | 0.595 / 0.253 / 0.152 | 5 / [3, 9] (yes) | 0 / [0, 4] (yes) | 0.697 / 0.281 / 0.416 | **no** | **no** |
| bengar-equals | BAU_965_BAUER → BAU_964_BAUER | 10 | 1 / 9 / 0 | 0.263 / 0.565 / 0.172 | 1 / [0, 6] (yes) | 0 / [0, 4] (yes) | 0.650 / 0.188 / 0.462 | **no** | **no** |
| militia-sword | MIL_322_MILIZ → SLD_824_SOELDNER | 10 | 3 / 7 / 0 | 0.205 / 0.705 / 0.090 | 3 / [0, 5] (yes) | 0 / [0, 3] (yes) | 0.403 / 0.077 / 0.326 | **no** | **no** |
| militia-sword | SLD_824_SOELDNER → MIL_322_MILIZ | 10 | 8 / 2 / 0 | 0.670 / 0.188 / 0.142 | 8 / [4, 9] (yes) | 0 / [0, 4] (yes) | 0.000 / 0.077 / 0.077 | yes | yes |
| unarmed-militia | MIL_320_MILIZ → VLK_474_BUERGER | 10 | 6 / 0 / 4 | 0.925 / 0.000 / 0.075 | 6 / [7, 10] (**no**) | 4 / [0, 3] (**no**) | 0.000 / 0.037 / 0.037 | yes | **no** |
| unarmed-militia | VLK_474_BUERGER → MIL_320_MILIZ | 10 | 0 / 0 / 10 | 0.000 / 0.935 / 0.065 | 0 / [0, 0] (yes) | 10 / [0, 2] (**no**) | — / 0.037 / — | untested | **no** |

**Intervals did not pass in 2/6 cells (3/12 of individual checks); HP —  3/5 of the testable cells; all the criteria of the cell passed only 1/6.** Unarmed instigator 10/10 timeouts with model 6,5%, the permissible number 0–2. In reverse, 4/10 timeouts in 7,5% are acceptable 0–3; the attacker has defeated 6 times under permissible conditions 7–10.

In addition, the overall likelihood of a duel must strictly exceed both basic models. The constant model is fixed by training frequencies A/Z/T = **83/180, 75/180, 22/180** (0,461111 / 0,416667 / 0,122222).  `uncalibrated` — 0.4 / 0.5 / 1.0 with neutral additions.

| Model | LL on 60 duels | The plausibility of a duel |
|---|---:|---:|
| Selected B | -67.868989 | 0.322662 |
| uncalibrated | -117.413955 | 0.141296 |
| Permanent | -67.367256 | 0.325372 |

The B-chosen is better than `uncalibrated`, but worse than the constant model on 0.83% is likely to duel.  1% threshold refers to CV selection, not to a weakening of acceptance. **The coefficients are not written in the server file.** Next Approach and New Independent holdout Need a Solution; this holdout has already been used once.

## What the model doesn't catch

- **Empty duels.** In 22/180 timeout training (12,22%), in 20/22 both NPC scored zero hits. Selected B expects 0.204 duels to be completely free of 180 hits on independent watches; observed 20. On holdout, all 14/60 timeouts (23,33%) were completed without hitting either side. Repeat v2 on Mac up to #751 with a full simulation does not confirm the departure of routine: an unarmed attacker chooses a shot from a distance on a not yet meeting the goal. From 281 swing 245 — `T_FISTATTACKMOVE`; median of the initial distance - 233 cm, reach of a running strike - about 58 cm, target shift behind swing - 8 cm. In 244 cases, the magnet is stopped with `no_preview`; `legacy applied` — 68/281, loss-hit HP — 0. According to the analysis of v1 leading, this NPC did not fall into the 16/20 duels as a striker, although defending, he got fists.  2H seed 18 magnet is working (29/29 pre-contacts, `predicted`), but the impact is also missing: `legacy applied` — 24/29, physical hits - 0, minimum clearance - 4,9 cm. The host host hosted a test bench with five such duels; [repeat-field](../scripts/bench/README.md#native-npc-calibration-duels), correction of melee combat is a separate task.
- **Loss HP.** On holdout, the model underestimates the median loss of the winner on 0,416 and 0,462 shares of the maximum HP at two directions `bengar-equals`, 0,326 at a policeman against a mercenary with a sword. Acceptance allows 0,15. Outcome fit does not guarantee the distribution of residual HP.
- **Talent and tactics.** In 360 training, observations of fighters are presented only tier 0/1. Frequency hits below. Selected B has a baseline 0,05 hit/s frequency, against the defender tier 1 — 0,025; these numbers and the magnitude of 3,0625 damage cannot be considered as measured frequency or true multiplier of physical contact.  `parry_per_tier=0.5` frequency against tier 2 is zeroed; tier 2 in no training this extrapolation is not verified.

| Weapons | Tier | Fighter's observations | Hitting | Second of battle | Incidences/s |
|---|---:|---:|---:|---:|---:|
| 1h | 0 | 140 | 1414 | 7454.168 | 0.189693 |
| 1h | 1 | 140 | 454 | 4986.700 | 0.091042 |
| 2h | 1 | 60 | 185 | 1547.033 | 0.119584 |
| fist | 0 | 20 | 110 | 1794.767 | 0.061289 |

- **Role of the role.** In training, the instigator defeated 83 times, the defender - 75, timeouts 22. In unarmed instigator against peasant timeouts 7/10, in reverse role — 1/10; two-handed mercenary against a policeman - 6/10 against 0/10. On holdout, unarmed against police officer gave 10/10 timeouts, back-to-back role — 4/10. Selected B has no multiplier role; In full learning also stopped at neutral `starter_rate=1`, and the transfer over CV is worse. The native state of the defender, distance, endurance and spatial hits are not modeled.
- **Body damage.** One death from 180 training duels (0,56%), on holdout deaths 0/60. `onar-1h-2h`,  `SLD_826_SOELDNER`, seed 25, duration 13,433 s  `SLD_815_SOELDNER` HP 0, the winner 520/520. Famous defect of non-lethal melee - `body_impact` in the fall. Not excluded: the victory of the other side is counted, `SLD_826_SOELDNER`. The close combat and body damage didn't change.

## Reproduction and verification

`FAR_FIGHT_RUN` — folder of the original run, the inputs are read unchanged. Python it is run in a server environment with an existing server NumPy. Unaccepted fitting:

```sh
cd server
uv run python ../scripts/far_fight_fit.py "$FAR_FIGHT_RUN"/duels-00{0,1,2,3,4} \
  --out ../.bench/far-fight-fit/full-training.json
uv run python ../scripts/far_fight_fit.py "$FAR_FIGHT_RUN"/duels-00{4,3,2,1,0} \
  --out ../.bench/far-fight-fit/full-repeat.json
cmp ../.bench/far-fight-fit/{full-training,full-repeat}.json
```

Both complete calculations yielded the same JSON: 37921 byte, SHA256 `8722452e417a9abd8d5ebaf0150cba340067da68b6167fa22bde265859c67c0a`. Repeated on the first 177 recordings, the result was reproduced.

The command of the already performed single start of acceptance (after two identical calculations of training):

```sh
uv run python ../scripts/far_fight_fit.py "$FAR_FIGHT_RUN"/duels-00{0,1,2,3,4} \
  --accept --out ../.bench/far-fight-fit/acceptance.json
```

The script itself does not change the server coefficients. Tests in existing `scripts/tests/test_melee_balance_report.py` and `server/tests/test_npc_far.py` fix parsing of old / new images, independent equality to the server fighter, manual plausibility, accurate 400 draws, determinism, convergence of refinement, exclusion of holdout and neutrality of B / B.

Implementation audits:

- The requested `sh -c 'python3 scripts/check.py run && (cd server && uv run ruff check src tests)'` team passed twice; final launch: **4328** server tests (426,79 s), **38** launcher **195** scripting and **128 subtests** (227,20 s), **2** content, Ruff pure; exit 0.
- `scripts/build-engine.sh`:  `Gothic2Notr` build on Mac passed, code 0. Linux- `c7daaeb89938` application cancelled to tolerance (`gq` estimated waiting to 8999 s), build on Ryzen was not started.
- E2E `npc_far`, `LLM=off`, `TTS=fake`, `ASR=fake`: two identical branch runs stopped after **12 done** in preparation for Lobart's pose — `prepare_npc_pose` → `npc_goto`: `npc not found or busy`. We didn't get to the checkout 1. Pure temporary worktree base `claude/wonderful-golick-9705c1` commite **4116cd6e5**with a separate engine, repeated exactly the same failure and **12 done**code 1. Failure is not counted as failure of the clean control rule task; script didn't work out. Temporary worktree removed. The first technical launch before them did not start the game due to the missing catalog of magazines; the catalogue is created, the code has not changed.

Bottom line: implementation and reproducibility tested, e2e game limited to previous training failure, statistical model acceptance not passed. The server coefficient file is not changed.


## v2 — measured parts, acceptance not passed (2026-11-02)

The **v3** format model is assembled from measurement `npcduel` v2 (PR #755), without matching victories, duration or losses HP. The only admission not passed: **criterion (a) not met; (b) executed in 6/6 cells**.  F1/F2 review reveals double counting of defender's expectation; frequency corrections are only for training. The historical acceptance numbers below refer to the previous erroneous estimate.

**User decision 2026-11-02:** no exact match with close combat is required, no third round of calibration will be required. Corrected v3 **included as a game approximation**: `server/src/gothic_ai/gamedata/far_fight.json` contains tables from the `far_fight_fit.py` learning result without `--accept`, 220 duels. `source` records the unpassed acceptance and decision of the user;  `npc_crime_defense` facts are written `model: "hits_v3"`. A reference comparison after this decision is given below separately from acceptance; he didn't pick anything up on it.

### Data, exclusions and damage base verification

Six parts of `far-fight-v2-data/duels-000`–`duels-005`: **300 duel**, 15 pairs × 2 roles × 10 grains (17–26). The event in JSON is called `npc_duel`. Twelve pairs – training, three new pairs with `holdout: true` – delayed acceptance. No new duels have been launched.

 **piece** and learning outcomes are excluded from **20 duel**, two cells on the 10: `unarmed-peasant`, `VLK_474_BUERGER → BAU_955_BAUER`; `unarmed-militia`, `VLK_474_BUERGER → MIL_320_MILIZ`. The reason is a known defect of an unarmed instigator in close combat. Counters and strikes on both sides of these duels are not used. Stay **220 training duels, 22 cells**. Fists are measured only in reverse roles where the unarmed defends (20 duels).  holdout exceptions **0**, acceptance — **60 duels, 6 cells, 3 pairs**.

For each recorded hit, the same fighter was restored as on the server: a worn weapon instead of the one extracted, its damage mask and the weapon was removed talent 1H/2H/fist.  `hit_damage(attacker, victim, critical=hit["critical"], coefficients=Coefficients(.4,.5,1.))` challenge replicated `base_damage` **3318/3318 once (100%)**, including ruled duels: 2931/2931 training delayed 387/387; divergence 0. Verification uses a recorded crit, not a random one. Minimum base - 5, division of non-critical damage by type - as in G2.

### Zamaha and predetermined association

`swing_rate[weapon][own_tier] = Σrate_swings / Σexposure_s` both-part. For the instigator `rate_swings = swings`, `exposure_s = duration_s`. For `rate_swings = swings − 1`, `exposure_s = (duration_ms − max(first_received_hit_ms, defender_first_swing_ms))/1000`: the first answer is already `response_delay`, only the following swings are exponential. Without the first answer, both contributions to frequency are zero. The original `swings` remains for uniting cells and p_hit. The frequency table below is updated after F1/F2; historical acceptance is kept separate from reference comparison of corrected v3. `p_hit[weapon][own_tier][opponent_tier] = ΣHP-loss hits / Σswings`; leftovers combine blocks and misses.

Rule fixed before acceptance: **less 30 swings** in the exact cell → ignore the shooting range of the enemy; if it is less than 30, ignore our shooting range, combining all weapons. For frequency, where the shooting range of the enemy is no longer counted, the second step is used.  30 is a separate cell. In the absence of swings of its dash, the same predetermined pool of weapons is used. Tier 2 no training; it is a combination, not a measurement tier 2. The fists are always in the game tier 0.

| Weapons | His shooting range | The initial swings | Swing pools for unification | Exponential Pool Events | Active seconds of the pool | pool | Zamaha |
|---|---:|---:|---:|---:|---:|---|---:|
| fist | 0 | 270 | 270 | 253 | 549.700 | shooting-hole | 0.460251 |
| fist | 1 | 0 | 270 | 253 | 549.700 | weaponry | 0.460251 |
| fist | 2 | 0 | 270 | 253 | 549.700 | weaponry | 0.460251 |
| 1h | 0 | 3697 | 3697 | 3630 | 8951.931 | shooting-hole | 0.405499 |
| 1h | 1 | 1354 | 1354 | 1306 | 3809.239 | shooting-hole | 0.342851 |
| 1h | 2 | 0 | 5051 | 4936 | 12761.170 | weaponry | 0.386798 |
| 2h | 0 | 0 | 394 | 365 | 1088.298 | weaponry | 0.335386 |
| 2h | 1 | 394 | 394 | 365 | 1088.298 | shooting-hole | 0.335386 |
| 2h | 2 | 0 | 394 | 365 | 1088.298 | weaponry | 0.335386 |

| Weapons | His shooting range | enemy's tyre | The initial swings | Initial hits | pool | Used hits/strikes | p_hit |
|---|---:|---:|---:|---:|---|---:|---:|
| fist | 0 | 0 | 242 | 63 | spot-cell | 63 / 242 | 0.260331 |
| fist | 0 | 1 | 28 | 10 | shooting-hole | 73 / 270 | 0.270370 |
| fist | 0 | 2 | 0 | 0 | shooting-hole | 73 / 270 | 0.270370 |
| fist | 1 | 0 | 0 | 0 | weaponry | 73 / 270 | 0.270370 |
| fist | 1 | 1 | 0 | 0 | weaponry | 73 / 270 | 0.270370 |
| fist | 1 | 2 | 0 | 0 | weaponry | 73 / 270 | 0.270370 |
| fist | 2 | 0 | 0 | 0 | weaponry | 73 / 270 | 0.270370 |
| fist | 2 | 1 | 0 | 0 | weaponry | 73 / 270 | 0.270370 |
| fist | 2 | 2 | 0 | 0 | weaponry | 73 / 270 | 0.270370 |
| 1h | 0 | 0 | 3455 | 1888 | spot-cell | 1888 / 3455 | 0.546454 |
| 1h | 0 | 1 | 242 | 138 | spot-cell | 138 / 242 | 0.570248 |
| 1h | 0 | 2 | 0 | 0 | shooting-hole | 2026 / 3697 | 0.548012 |
| 1h | 1 | 0 | 283 | 140 | spot-cell | 140 / 283 | 0.494700 |
| 1h | 1 | 1 | 1071 | 459 | spot-cell | 459 / 1071 | 0.428571 |
| 1h | 1 | 2 | 0 | 0 | shooting-hole | 599 / 1354 | 0.442393 |
| 1h | 2 | 0 | 0 | 0 | weaponry | 2625 / 5051 | 0.519699 |
| 1h | 2 | 1 | 0 | 0 | weaponry | 2625 / 5051 | 0.519699 |
| 1h | 2 | 2 | 0 | 0 | weaponry | 2625 / 5051 | 0.519699 |
| 2h | 0 | 0 | 0 | 0 | weaponry | 198 / 394 | 0.502538 |
| 2h | 0 | 1 | 0 | 0 | weaponry | 198 / 394 | 0.502538 |
| 2h | 0 | 2 | 0 | 0 | weaponry | 198 / 394 | 0.502538 |
| 2h | 1 | 0 | 93 | 50 | spot-cell | 50 / 93 | 0.537634 |
| 2h | 1 | 1 | 301 | 148 | spot-cell | 148 / 301 | 0.491694 |
| 2h | 1 | 2 | 0 | 0 | shooting-hole | 198 / 394 | 0.502538 |
| 2h | 2 | 0 | 0 | 0 | weaponry | 198 / 394 | 0.502538 |
| 2h | 2 | 1 | 0 | 0 | weaponry | 198 / 394 | 0.502538 |
| 2h | 2 | 2 | 0 | 0 | weaponry | 198 / 394 | 0.502538 |

The only non-empty accurate cell below the threshold is `fist / 0 / 1`: 28 swings, 10 hits. It uses combined 270 swings/ 73 hits, `p_hit=0.270370`. Empty cells are also clearly shown in the table.

### Damage and first response

Damage: G2 base with `HITCHANCE` crit multiplied by a random **`melee_scale × stun_bonus × backstab_mult`** sample from training hits of the same type of weapon. Each sample has the same probability, repeats are retained; return-choice. `hp_loss / base_damage` not used: last blow cut to 1 HP. The result is rounded to the nearest integer with halves upwards (`std::lround` for positive damage), the loser is left behind 1 HP.

| Weapons | Samples | Minimum | Q25 | median | Q75 | Maximum |
|---|---:|---:|---:|---:|---:|---:|
| fist | 73 | 0.500000 | 1.500000 | 1.500000 | 1.500000 | 2.250000 |
| 1h | 2625 | 0.500000 | 0.500000 | 0.747242 | 1.123080 | 4.500000 |
| 2h | 198 | 0.500000 | 0.683406 | 0.992693 | 1.405825 | 4.500000 |

The defender does not attack until the first time he is hit (`B_AssessDamage`). The first stroke is assigned at the time of the first hit plus an occasional measured delay `max(0, defender_first_swing_ms − first_received_hit_ms) / 1000`. No additional exponential interval is added to this first stroke: the delay has already been measured before the stroke. Subsequent intervals exponential.

| Distribution | Samples | Without a measured pair of events | Negative, replaced by 0 | At least, with | Q25, with | Mediana, with | Q75, with | Maximum, with |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| General delay in response | 161 | 59 | 0 | 0.600 | 1.333 | 1.400 | 2.733 | 6.600 |

 59 duels do not measure the first answer; they don’t turn into zero latency. Their 0 defenders have swings; they don’t add expectation to the frequency exposure. Instigators' counters and hit logs remain in the assessment of the respective parts. Delay distribution describes measured responses, not the probability of no response.

### The only delayed admission

**Historical calculation before correction F1/F2.** Defender's frequency was understated by double waiting count. These numbers are not a reception of corrected frequencies. The latest reference comparison on the same holdout is given after the user's decision separately.

 **120 with** Limit, Three A/Z/T Outcomes: Winning the Instigator/Warrior/Timeout. For the cell, exactly **400 prank** is the same scalar simulator as in the server. Preserved space grains `far-fight-fit-v1`: SHA256 from space, id pair, instigator and defender;  SHA256 derivatives for 400 lots. Probabilities in LL are limited to the bottom of **1/800**, without renormalization. The constant model is fixed by the included training duels: **125 / 92 / 3 from 220** (0.568182 / 0.418182 / 0.013636). Uncalibrated – former 0.4 / 0.5 / 1.0, no response delay and multipliers v3.

**() a The mean natural logarithm of likelihood shall be strictly above both basic models.**

| Model | Amount of LL on 60 | Medium LL | exp(LL/60) |
|---|---:|---:|---:|
| Measured parts v3 | -22.160270 | -0.369338 | 0.691192 |
| Current uncalibrated | -20.302621 | -0.338377 | 0.712926 |
| Continuing education | -41.888483 | -0.698141 | 0.497509 |

**Not implemented:** v3 better constant, but worse `uncalibrated` on 1.857650 total LL (0.030961 average LL; geometrical plausibility below 3.05%).

**(b) The instigator's victories must be in the central 95% interval `Bin(n=10, p_attacker)`, the 0.025 and 0.975 quantiles, in all six cells.**

| Pair | The instigator | A/Z/T | Model P(A/Z/T) | 95% win-win | Verification |
|---|---|---:|---|---|---|
| onar-2h-equals | SLD_818_SOELDNER → SLD_827_SOELDNER | 9 / 1 / 0 | 0.5950 / 0.4050 / 0.0000 | [3, 9] | yes |
| onar-2h-equals | SLD_827_SOELDNER → SLD_818_SOELDNER | 7 / 3 / 0 | 0.5075 / 0.4925 / 0.0000 | [2, 8] | yes |
| onar-axe-city-militia | MIL_326_MILIZ → SLD_817_SOELDNER | 0 / 10 / 0 | 0.2550 / 0.6575 / 0.0875 | [0, 5] | yes |
| onar-axe-city-militia | SLD_817_SOELDNER → MIL_326_MILIZ | 8 / 2 / 0 | 0.7700 / 0.1825 / 0.0475 | [5, 10] | yes |
| onar-peasant-city-militia | BAU_901_BAUER → MIL_323_MILIZ | 0 / 10 / 0 | 0.0000 / 0.9975 / 0.0025 | [0, 0] | yes |
| onar-peasant-city-militia | MIL_323_MILIZ → BAU_901_BAUER | 10 / 0 / 0 | 1.0000 / 0.0000 / 0.0000 | [10, 10] | yes |

**Completed: 6/6. Acceptance score - not passed**, because it is required simultaneously () a and (b). Duration and HP are reported below and are not included in the decision.

| Pair | Instigator | Median duration: record/model, with | Median loss HP winner: record/model, share hp_max |
|---|---|---:|---:|
| onar-2h-equals | SLD_818_SOELDNER | 11.217 / 24.643 | 0.0000 / 0.3663 |
| onar-2h-equals | SLD_827_SOELDNER | 28.666 / 27.005 | 0.4837 / 0.4096 |
| onar-axe-city-militia | MIL_326_MILIZ | 37.534 / 68.648 | 0.6298 / 0.5192 |
| onar-axe-city-militia | SLD_817_SOELDNER | 41.483 / 62.742 | 0.1702 / 0.4173 |
| onar-peasant-city-militia | BAU_901_BAUER | 11.216 / 27.137 | 0.0312 / 0.0950 |
| onar-peasant-city-militia | MIL_323_MILIZ | 6.367 / 24.206 | 0.0000 / 0.0575 |

### Where it does not fit and what is left behind

The biggest contributor to the current model is `MIL_326_MILIZ → SLD_817_SOELDNER`:  10 wins defender from 10, v3 gives him 0.6575 vs 0.8025  `uncalibrated`. LL  −4.193105 vs. −2.200234 (deterioration by the 1.992871). At the same time, a wide binomial verification of the instigator's victories allows for an observed zero in the interval [0,5]So, the passage b (does) not replace (a).

In a previous erroneous calculation, v3 overstated the median duration in 5/6 cells; A policeman against a mercenary with an axe 68.648 with a 37.534 c, a policeman against a peasant 24.206 with a 6.367 with a sack. In the first equal two-hander role, the HP winner's loss to the 0.3663 vs. the observed 0.  F1/F2 's review found a specific bias: the defender's wait reduced the measured frequency and was then re-added by the simulator. On 220 training duels 2748, the defenders swings were divided into 8248.899 with (0.333135/s); after the first exposure, the exposure is 6521.063 s (0.421404/s). Simulator-consistent score after first response – 2587 subsequent swings / 6150.269 with = 0.420632/s. From 220, the defenders answered 161;  59 has zero events and exposure. The correction is made only for training, without a new comparison of options for holdout; the causal contribution to its individual outcomes after correction was not measured.

The server reads v3 and writes `model: "hits_v3"`. The absence/damage of the file stops the download. Seed `act`, 400 derivatives of lots, 120 s, outcomes, knockout and `wound` saved; the engine, protocol, melee and test bench in this task did not correct.

### User decision and reference comparison after it

By the **2026-11-02** user's decision, the corrected v3 is enabled as a game approximation despite the unpassed acceptance. There will be no third round of calibration. Tables are set from the result of training without `--accept`; changed only `source` to fix the basis of inclusion.

**Comparison after user decision, not acceptance.** Same 60 delayed duels, 6 cells, 400 lotions per cell and gender probability 1/800. Existing `Evaluator`, `cell_result` and `log_likelihood` are used `far_fight_fit.py`; `accept` never called. No parts were selected for these numbers.

| Model | Amount of LL on 60 | Medium LL | The plausibility of a duel, exp(LL/60) |
|---|---:|---:|---:|
| Corrected v3 (F1/F2) | −20.513601 | −0.341893 | 0.710424 |
| Uncalibrated 0.4 / 0.5 / 1.0 | −20.302621 | −0.338377 | 0.712926 |

Known simplifications of the accepted game approximation:

- Shock-opening not highlighted. The first blow of the instigator on the defender, who goes according to routine, is a blow to the back × 3 approximately in the **74% duel**; often he's the only one who decides to fight. The model independently selects a multiplier from the general distribution and such fights stretch.
- The test bench puts the pair's fighters equally in all grains; the initial conditions and the initial conditions do not vary.
- Unarmed attacker excluded from the assessment: he hits from a distance and does not reach. It's a melee defect; the kulaks are judged by duels, where the unarmed defends himself.

### Reproduction and verification v2

Existing `scripts/far_fight_fit.py` now ranks parts instead of v1 search for outcomes. A regular launch evaluates and checks only the training part; `--accept` check out holdout. Script writes the result, but does not change the server file. Complete empirical samples and counters of all cells are in its JSON output. First-learning and single-acceptance commands **on the `1e132d441` commite, before correction of the frequency estimate** (`FAR_FIGHT_V2_DATA` - data catalog above):

```sh
cd server
uv run python ../scripts/far_fight_fit.py "$FAR_FIGHT_V2_DATA"/duels-00* \
  --out /tmp/far-fight-v2-training.json
uv run python ../scripts/far_fight_fit.py "$FAR_FIGHT_V2_DATA"/duels-00* \
  --accept --out /tmp/far-fight-v2-acceptance.json
```

On that commite, the calibration tables in the two results were identical; corrected frequency estimate established from training result (`acceptance: null`); A later reference comparison does not change this result. The mandatory final command only runs the learning assessment (without `--accept`), so the delayed acceptance is not repeated. Tests in existing `test_npc_far.py` and `test_melee_balance_report.py` check for v3 parsing and broken file, `act` repeatability, no response before hitting, delay after hit, 29/30 threshold, combining two levels and eliminating an unarmed instigator.


Final v2 checks before revue:

- The saved command `sh -c 'python3 scripts/check.py run && (cd server && uv run ruff check src tests) && (cd server && uv run python ../scripts/far_fight_fit.py "$FAR_FIGHT_V2_DATA"/duels-00* --out /tmp/far-fight-fit-check.json)'` — **code 0**: 76 server tests per 10.81 s, 13 scripts per 5.68 s Ruff clean, re-learning 220 duels/ 20 exceptions/ 2931 match base from 2931. JSON the training coincides with the first launch. Delayed reception has not been re-started.
- `SCENARIO=npc_far scripts/ryzen.sh e2e` — **code 1, 0 done**, before the game Linux- the engine assembly stopped at `Jivat/common/world/bloodspawn.cpp:70`comparison `int32_t` with `Guild` (`-Werror=sign-compare`). Clean `origin/main` **ee04e50bd** temporary `git worktree` repeated the same mistake: **code 1, 0 done**. Logs of two launches: `gothic-ryzen.xCtJAp/launcher.log` and `gothic-ryzen.IV1H0I/launcher.log` in the system time directory. Temporary worktree and its folder on Ryzen deleted. The engine didn't work; in the pure control rule, it is a failure outside the task, not an attempt at mechanics. Successful e2e game is not confirmed by PR.

After fixing F1/F2, the saved command passed again: **code 0**, 76 server tests per 2.50 s, 13 scripts per 1.41 s Ruff pure (including `far_fight_fit.py`), 220 training duels/ 20 excluded/ 2931 match base from 2931, `acceptance: null`. The existing test adds manual active time checks, exclusion of the first response from exponential events, and lack of input from an unanswered defense counsel. The game code and uncalibrated file have not changed; e2e in this correction has not been repeated.


Checking the game approximation enabled:

- The saved command from the task is **code 0**: **78** server tests per 2.76 s, **13** scripts per 1.32 s, Ruff net;  220 duels training / 20 exceptions / 2931 match base from 2931, `acceptance: null`. The tables of v3 supplied coincide with this result, differing only from the `source`. Knockout and timeout check `hits_v1` and `hits_v3` literatures when downloading the corresponding versions of files; A separate check up loads the supplied file as v3.
- Damage database on all data re-checked: **3318/3318, 100%**, discrepancies 0. A reference comparison on 60 postponed duels is given above; no re-acceptance and no re-acceptance.
- `SCENARIO=npc_far scripts/ryzen.sh e2e` post-infusion `origin/main` — **code 1, 0 done**. Linux-build fixed: engine assembled for **156 with**, `storygraph` for **17 with**. Before the script was launched, the `storygraph "$GOTHIC_DIR" --ou-messages` team stopped: `no ready base ...: base importer format differs` for print `0c9592832818a70560e502bfadcddf6b1017c7bcaac5d28046ff392ef36277d9`. The game didn't start; knockout and timeout game run not checked. Log: `gothic-ryzen.2KZ2BH/launcher.log` in the System Time Catalog.
- **Clean control:**  detached worktree `origin/main` on the **f08f38c89**. Preparation of the e2e staff passed for **1 with** from cache; engine digest and `storygraph` are the same — `75187943d67a`. The pending application window was cancelled via `gq` after **73 with** (complete e2e control code, 143, 0 done), then checked the flat step without a window, also through `gq quick` (1 stream, 1 GiB). `ryzen_game.game_environment()`  main chose the same base; same `storygraph "$GOTHIC_DIR" --ou-messages` gave **code 1** identical `base importer format differs`. This is a reproduction of the main prep failure, not a second attempt at mechanics. The game base and engine didn't correct.  worktree Control and its folder on Ryzen deleted. For the game run, a compatible importer format base is needed; updating it beyond the task.
