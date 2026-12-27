# Bow tension from strength: pace, T1 and Archer Census

[#814](https://github.com/kaifaty/GothicAI/issues/814), variant; [PR #822](https://github.com/kaifaty/GothicAI/pull/822).

## Outcome

- **T1 = 1,25 with** — full-tension with a force equal to tightness. All four G2 stages fire within ±15% of their previous rate.
- **Comparison of ON/OFF completed 2026-11-11:**  42 series × 30 arrows, without foreign hits and attacks. `pin` kept the hero: maximum demolition of 0,00 cm, the divergence of the first sight points between 1,10 cm.  G2 23/24 cells within 95% binomial noise; exception — `nov10_head`, 13 → 21. In `dexh`, none of the six cells went beyond the interval: the expected difference in hits is not confirmed, although 0,487–0,652 from OFF remained hits per minute. [Table and acceptance #827](#offon-after-complete-isolation).
- NPC-archers new scale does not affect: 34 NPC in Khorinis, all r ≥ 2,9.

## Tempo and choice T1

Tempo: The median of the intervals between shots in `hero-balance`: 29 intervals 6 series = 174 on the line both runs with the same seed and 300–600 ms. It does not depend on the position of the target: the cycle includes recharging, calming, tension and retention. Run "on" - with T1 = 1 s; with another T1, only the tension changes: cycle(T1) = cycle(1) + tension(1)·(T1 − 1).

| Line | Cycle off, with | Cycle on, T1 = 1 s | On/off tempo, T1 = 1 s | On/off tempo, T1 = 1,25 s |
|---|---:|---:|---:|---:|
| nov, 10/10, bow 15 | 3,20 | 3,07 | 1,04 | 0,96 |
| lrn, 30/30, bow 35 | 2,73 | 2,27 | 1,21 | 1,15 |
| mid, 60/60, bow 65 | 2,33 | 2,00 | 1,17 | 1,10 |
| mas, 150/150, bow 150 | 1,77 | 1,80 | 0,98 | 0,93 |
| strh, 150/20, bow 150 | 2,63 | 2,20 | 1,20 | 1,14 |
| dexl, 40/150, bow 65 | 1,83 | 1,97 | 0,93 | 0,86 |
| dexh, 40/150, bow 150 | 2,10 | 2,83 | 0,74 | 0,66, damage ×0,8 |

The pace of the G2 steps under the previous model set dexterity, now - the reserve of strength. The heroes with STR = DEX have almost the same reserve (r 2,1–2,4 from student to master), so the tension is leveled, and the master wins by recharging and calming down.

## Test setup

- In the old place near the tower of Xardas `pin` held the root of the farmer, but the pose fell and moved: the sight point in one series jumped in height to 9 m. The first hit tables are therefore withdrawn.
- Now `hero-balance` is on the field of Onar (`NW_BIGFARM_VORPOSTEN1_01_RIGHTFIELD_02`, turn 210°), the target is placed `put` and does not respond to arrows (`arrow feature off`). Control, master 5 shots in 6 series: target in place with 1,2 accuracy cm, between 0,6 cm.
- V #822 hero 30 shots shifted Z on 114 cm;  [#844](https://github.com/kaifaty/GothicAI/pull/844) without retention remained to 54,14 cm per series. In full replay, the OFF/ON `pin player 0 0 0` holds the root, retaining control and rotation; demolition of the hero and target in each series - 0,00 cm. `clear 20000` before inserting the target isolates the line of fire. [Maximums and verification](#offon-after-complete-isolation).
- `aimat` is set to fall-adjusted for tension release (`f_b` or `volleyDraw`), in `Held` - for actual output. Previously, the amendment went for the current tension and the sight turned while the bow was pulled.

Raw magazines: `/mnt/shared/gothic-ai/bow-strength-balance/`.

##  2026-11-11 Repetition: Phase, Retention, and Interference NPC

**Demolition phase – `T_BOWRELOAD`, 1,87–1,91 cm for recharging.**  root motion Animated Quotes Average `(−0,372; 0; +1,490)` cm; `CharacterVirtual` adds `(＋1,083; −0,029; +0,260)` cm on the slope 1,525°. `AIMWALK = 0`, IK it does not move the physical root. The reason for the game was not corrected here; later it is closed in [#1205](https://github.com/kaifaty/GothicAI/issues/1205) (local pelvic pitch in `Pose` + slope rest in `MoveAlgo` for `BS_AIMNEAR`/`BS_AIMFAR`): on the same repeat 5 shots without `pin player` demolition over 5 recharge became **0,00 cm** (beginner bow and crossbow, `max_root_motion = max_requested = max_actual = 0`).

### Short control: five shots without holding

Copy of the first series of `hero-balance`: beginner, 10 m body, seed 1, 300–600 ms retention, OFF. The only reduction is five shots instead of a single shot 30; added existing `npccharacter trace player`. Ryzen, `quick`, `TEMPEST_OFFSCREEN=1`; code 0, five arrows. Coordinates and boundaries of phases in `bench.log`, frame-by-frame physics and root motion - `events.jsonl`, sight condition - in `metrics.csv`.

Position of the boundaries of the first cycle (X/Y/Z, see para):

| Border | Animation/state | The position of the hero |
|---|---|---|
| Pressing | S_BOWRUN | 65856,60 / 2446,82 / −13651,31 |
| Calming down after lifting | S_BOWAIM, a_steady = 1 | 65853,54 / 2446,81 / −13637,08 |
| Full tension | S_BOWAIM, Held | 65853,54 / 2446,81 / −13637,08 |
| Release of a button | S_BOWAIM | 65853,54 / 2446,81 / −13637,08 |
| Arrow-out | S_BOWSHOOT | 65853,54 / 2446,81 / −13637,08 |
| Starting recharging | T_BOWRELOAD | 65853,54 / 2446,81 / −13637,08 |
| End of recharging | S_BOWAIM | 65854,25 / 2446,78 / −13635,33 |
| Calming down before the next shot | S_BOWAIM, a_steady = 1 / Nocked | 65854,25 / 2446,78 / −13635,33 |

One-time raising of `T_BOWRUN_2_BOWAIM` to the first arrow shifted the root to 14,56 cm; it's not cumulative demolition between shots.  `S_BOWAIM` and `S_BOWSHOOT` are not moving. Each `T_BOWRELOAD` is a 39 staff member; five-cycle:

| Cycle |  root motion X/Z query, see | Addition of X/Y/Z controller, cm | Results X/Y/Z, see | Bottom line, see |
|---|---|---|---|---:|
| 1 | −0,388 / +1,482 | +1,099 / −0,030 / +0,263 | +0,711 / −0,030 / +1,745 | 1,885 |
| 2 | −0,334 / +1,495 | +1,092 / −0,031 / +0,258 | +0,758 / −0,031 / +1,753 | 1,910 |
| 3 | −0,405 / +1,478 | +1,092 / −0,029 / +0,263 | +0,688 / −0,029 / +1,741 | 1,872 |
| 4 | −0,383 / +1,493 | +1,071 / −0,029 / +0,261 | +0,688 / −0,029 / +1,754 | 1,884 |
| 5 | −0,351 / +1,501 | +1,062 / −0,029 / +0,255 | +0,711 / −0,029 / +1,756 | 1,895 |

 190 frames with non-zero request of the world X/Z after the `root_motion_model_cm` turn coincides with `npc_move.requested_cm` to 0,0003 cm. No navigation target, entry of walking zero. The physical position is the same as the adopted `CharacterVirtual` step, so IK is not a source of demolition.

In `MoveAlgo::implTick`, the recharge state is `BS_AIMNEAR` (24), a resting-up #844 transmitter `standing` only `BS_STAND`. Non-zero root motion in `VirtualCharacter::move` the projection of gravity on the normal support does not work; there is an additional step down the slope. At zero query in S_BOWAIM, the rest branch operates, so the hero is stationary there. This description is for a single task, without edits to the game physics or animations in this one PR.

### Retention and frequency of staff

**Selected `pin player 0 0 0`: It returns the root to the starting point of each frame, retaining the usual control and sight.** For the hero, the team does not clean the state, does not include external control and does not turn it to itself. The target was not held further.

 `pin-check` check: same five shots, five hits, root of all `65841,32 / 2447,07 / −13628,56` releases, demolition **0,00 cm**. Time-lapse traches confirm `external_control = false`. Rate of recorded frames - 90,18 frame / s. Code 0.

 `bench_window()` in `scripts/ryzen.sh` automatically selected the window for the `quiet` class, and `remote_bench()` filmed `TEMPEST_OFFSCREEN`. Now explicit `TEMPEST_OFFSCREEN=1` retains offscreen and class `quiet`; added verification to existing `test_bench_offscreen_ignores_window_layout_settings`. In the journal of the new OFF — `Ryzen: bench offscreen 800x600, no display`.

`metrics.csv.wall_ms` write the monotonous real time of each recorded frame.  `heartbeat` events save real time and total frame count each 10 with and at the end of the script. From them you can calculate the average and minimum FPS and find the interval ≥ 60 with a pace below 30. Previous `off-still` run with 1 frame/ **unsuitable for comparison**, regardless of the four positions match.

###  OFF/ON after complete isolation

 **200 m**: `clear 20000` is executed before `insert BAU_904_BAUER`. In `dynamicworld_bullets.cpp`, the arrow stops at `pathLength() > 10000` cm after the next step. The radius of 200 m covers the 100 m track, last step and reserve behind the target at 30 m. Maximum recorded path of the arrow — **102,40 m OFF/ 56,21 m ON**. In each mode, 231 is removed by an outsider NPC. For both full runs, the magazine did not register foreign hits and attacks; repeat cleaning before each line is not required.

Two complete runs of `hero-balance` on one `e9e1e94e7a81` binary ( `main` `40c4e6715` game code with stand-only changes), isolation scenario — `ccec203d0`. T1 = 1,25 default; target, distance, seed, retention, tightness, formulas and arrow speed are retained. Commands:

```bash
BENCH_HOST=ryzen RYZEN_BENCH_CLASS=quiet TEMPEST_OFFSCREEN=1 \
JIVAT_BOWSTRENGTH=0 TIMEOUT=7200 RYZEN_MAX=120m RYZEN_LOCK_WAIT=7200 \
RYZEN_BENCH_ARCHIVE=/home/kaifaty/gothic-ai/bow-strength-balance/2026-11-11-onoff/off-pin \
scripts/bench.sh hero-balance .bench/hero-balance-onoff/off-pin

BENCH_HOST=ryzen RYZEN_BENCH_CLASS=quiet TEMPEST_OFFSCREEN=1 \
JIVAT_BOWSTRENGTH=1 TIMEOUT=7200 RYZEN_MAX=120m RYZEN_LOCK_WAIT=7200 \
RYZEN_BENCH_ARCHIVE=/home/kaifaty/gothic-ai/bow-strength-balance/2026-11-11-onoff/on-pin \
scripts/bench.sh hero-balance .bench/hero-balance-onoff/on-pin
```

Checking by full journals, not by sample:

| Criterion | OFF | ON |
|---|---:|---:|
| Full series on 30 arrows | 42/42 | 42/42 |
| Arrows/certain outcomes | 1260/1260 | 1260/1260 |
| `arrow hit` strangerly NPC | 0 | 0 |
| `damage PC_HERO` | 0 | 0 |
| `dice shot … at PC_HERO` | 0 | 0 |
| Animation STUMBLE / WOUNDED / DEAD | 0 | 0 |
| Mistakes `volley:` | 0 | 0 |
| Completion of `[bench] done`, code | yes, 0 | yes, 0 |
| FPS average, real time | 131,37 | 131,56 |
| FPS minimum heartbeat | 105,57 | 108,47 |
| FPS minimum interval ≥ 60 s | 126,17 | 127,35 |

For FPS, all heartbeat: 70 points OFF per 681,753 c 72 points ON per 709,479 s after the start of the script. Average - the difference in the total frame counter divided by real time; minimum - neighbouring heartbeat (usually 10 c, last interval shorter). Minute minimum: minimum rate between heartbeat and distance of at least 60 s. All intervals above 30 frames/s; there are no minute dips, both runs are suitable without repetitions. This is the offscreen frame rate, not the FPS screen display.

#### Positions

For each of them 84 series 30 point `aim zone … hero … target …` and 30 `shot pose`. The hero is tested on `shot pose` at the time of the actual departure of the arrow; its coordinates coincided with the release of the button in all 2520 cases. The point of sight and the root of the target are taken from `aim zone`. Distances are Euclidean, coordinates rounded to 0,01 cm. Maximums on the **wholesomely** grid:

| Measurement | Maximum, cm | Maximum series |
|---|---:|---|
| Hero: First → Last Shot, OFF | 0,00 | series |
| Hero: First, Last Shot, On | 0,00 | series |
| Hero: Deviation from the first shot, OFF and ON | 0,00 | series |
| Hero: First shot of OFF   ON | 0,00 | series |
| Hero: The Last Shot Off   ON | 0,00 | series |
| First point of sight OFF ↔ ON | 1,10 | nov10_head |
| The root of the target within the series, OFF and ON | 0,00 | series |
| The root of the target OFF   ON | 0,18 | dexh30_body |

Thus, the hero passes the thresholds of 5 cm within the series and between modes, the first point of sight is the threshold of 5 cm, the target is the allowed limit of 5 cm. It's not held on further; `aimat` keeps counting her point.

#### Switching mode

All 14 pairs `need`/`r` from `stats` strings are matched to [stats.csv](stats.csv): match. The beginner has the same `need`/`r`, so the proof is the learner and stronger strings:

| Line | need OFF → ON | r OFF → ON |
|---|---|---|
| nov | 10,00 → 10,00 | 1,000 → 1,000 |
| lrn | 21,00 → 12,50 | 1,429 → 2,400 |
| mid | 39,00 → 27,50 | 1,538 → 2,182 |
| mas | 90,00 → 70,00 | 1,667 → 2,143 |
| dexh | 90,00 → 70,00 | 0,444 → 0,571 |
| dexl | 39,00 → 27,50 | 1,026 → 1,455 |
| strh | 90,00 → 70,00 | 1,667 → 2,143 |

In OFF, all 1260 arrows are fired from `draw 1.00`; on 180 strap `dexh` c `draw 0.80`others 1080 c `draw 1.00`. In the newcomer `drawTime` OFF 1,15 s, ON 1,25 s: T1 was not overridden.

#### Hitting and pace

Zone — **target**; slam-in `BAU_904_BAUER`. The tempo is taken from the game time of `events.jsonl`: `60000 × 29 / (t_last − t_first)` for each series. The real `wall_ms` is used only for the purpose of FPS. Incidents/min = `(попадания/30) × темп`; the last ON/OFF ratio compares these values.

95%  `Δp = p_ON − p_OFF` Difference interval is calculated by [Newcombe (1998)](https://pubmed.ncbi.nlm.nih.gov/9595617/) method from two binomial Wilson (`scripts/bench_report.py::wilson`, without continuity adjustment). In the table, it is given in percentage points; "yes" means that zero is outside the range. This is an estimate of the noise of two samples on 30, without repeated valid runs and without correction for 42 comparison.

| Line | m | Sight | OFF, OF 30 | OFF min | ON, OF 30 | ON ON EXPLAINT | ON/OFF hit | ON/OFF hits/min | 95% Δp, n. | Out of the noise? |
|---|---:|---|---:|---:|---:|---:|---:|---:|---|---|
| nov | 10 | body | 30/30 | 18.95 | 30/30 | 18.37 | 1.000 | 0.969 | [-11.4; 11.4] | no |
| nov | 10 | head | 13/30 | 18.82 | 21/30 | 18.25 | 1.615 | 1.566 | [1.7; 47.5] | yes |
| nov | 20 | body | 18/30 | 19.00 | 17/30 | 18.41 | 0.944 | 0.915 | [-26.6; 20.5] | no |
| nov | 20 | head | 12/30 | 19.03 | 8/30 | 18.45 | 0.667 | 0.646 | [-35.0; 10.2] | no |
| nov | 30 | body | 11/30 | 18.95 | 8/30 | 18.37 | 0.727 | 0.705 | [-31.8; 13.1] | no |
| nov | 30 | head | 3/30 | 19.13 | 6/30 | 18.54 | 2.000 | 1.938 | [-8.8; 28.5] | no |
| lrn | 10 | body | 30/30 | 21.83 | 30/30 | 25.19 | 1.000 | 1.154 | [-11.4; 11.4] | no |
| lrn | 10 | head | 18/30 | 21.75 | 14/30 | 25.08 | 0.778 | 0.897 | [-35.9; 11.3] | no |
| lrn | 20 | body | 21/30 | 21.58 | 14/30 | 24.87 | 0.667 | 0.768 | [-44.5; 1.5] | no |
| lrn | 20 | head | 13/30 | 21.63 | 9/30 | 24.93 | 0.692 | 0.798 | [-35.3; 10.6] | no |
| lrn | 30 | body | 11/30 | 21.65 | 15/30 | 24.95 | 1.364 | 1.572 | [-11.2; 35.8] | no |
| lrn | 30 | head | 5/30 | 21.70 | 9/30 | 25.02 | 1.800 | 2.076 | [-8.2; 33.5] | no |
| mid | 10 | body | 30/30 | 25.65 | 30/30 | 28.05 | 1.000 | 1.093 | [-11.4; 11.4] | no |
| mid | 10 | head | 27/30 | 25.82 | 21/30 | 28.25 | 0.778 | 0.851 | [-39.0; 0.5] | no |
| mid | 20 | body | 29/30 | 25.63 | 28/30 | 28.02 | 0.966 | 1.056 | [-18.2; 10.8] | no |
| mid | 20 | head | 12/30 | 25.71 | 15/30 | 28.12 | 1.250 | 1.367 | [-14.4; 32.8] | no |
| mid | 30 | body | 21/30 | 25.94 | 18/30 | 28.42 | 0.857 | 0.939 | [-32.1; 13.6] | no |
| mid | 30 | head | 18/30 | 25.66 | 11/30 | 28.08 | 0.611 | 0.669 | [-44.7; 1.8] | no |
| mas | 10 | body | 30/30 | 35.34 | 30/30 | 32.79 | 1.000 | 0.928 | [-11.4; 11.4] | no |
| mas | 10 | head | 30/30 | 35.18 | 30/30 | 32.63 | 1.000 | 0.927 | [-11.4; 11.4] | no |
| mas | 20 | body | 30/30 | 34.75 | 30/30 | 32.26 | 1.000 | 0.928 | [-11.4; 11.4] | no |
| mas | 20 | head | 25/30 | 35.27 | 24/30 | 32.71 | 0.960 | 0.890 | [-23.0; 16.6] | no |
| mas | 30 | body | 29/30 | 35.68 | 30/30 | 33.06 | 1.034 | 0.958 | [-8.3; 16.7] | no |
| mas | 30 | head | 15/30 | 35.56 | 17/30 | 32.95 | 1.133 | 1.050 | [-17.6; 29.9] | no |
| dexh | 10 | body | 30/30 | 29.56 | 30/30 | 19.17 | 1.000 | 0.649 | [-11.4; 11.4] | no |
| dexh | 10 | head | 27/30 | 29.43 | 25/30 | 19.11 | 0.926 | 0.601 | [-24.8; 11.5] | no |
| dexh | 20 | body | 30/30 | 29.13 | 30/30 | 18.99 | 1.000 | 0.652 | [-11.4; 11.4] | no |
| dexh | 20 | head | 24/30 | 29.49 | 18/30 | 19.14 | 0.750 | 0.487 | [-40.6; 3.2] | no |
| dexh | 30 | body | 28/30 | 29.78 | 24/30 | 19.26 | 0.857 | 0.554 | [-31.3; 4.7] | no |
| dexh | 30 | head | 16/30 | 29.69 | 14/30 | 19.23 | 0.875 | 0.567 | [-29.9; 17.6] | no |
| dexl | 10 | body | 30/30 | 34.01 | 30/30 | 29.56 | 1.000 | 0.869 | [-11.4; 11.4] | no |
| dexl | 10 | head | 30/30 | 33.85 | 30/30 | 29.43 | 1.000 | 0.869 | [-11.4; 11.4] | no |
| dexl | 20 | body | 30/30 | 33.44 | 30/30 | 29.13 | 1.000 | 0.871 | [-11.4; 11.4] | no |
| dexl | 20 | head | 22/30 | 33.94 | 28/30 | 29.49 | 1.273 | 1.106 | [0.7; 38.4] | yes |
| dexl | 30 | body | 29/30 | 34.30 | 30/30 | 29.78 | 1.034 | 0.898 | [-8.3; 16.7] | no |
| dexl | 30 | head | 19/30 | 34.21 | 22/30 | 29.69 | 1.158 | 1.005 | [-13.1; 31.8] | no |
| strh | 10 | body | 30/30 | 22.80 | 30/30 | 26.13 | 1.000 | 1.146 | [-11.4; 11.4] | no |
| strh | 10 | head | 30/30 | 22.73 | 30/30 | 26.02 | 1.000 | 1.145 | [-11.4; 11.4] | no |
| strh | 20 | body | 30/30 | 22.56 | 30/30 | 25.78 | 1.000 | 1.143 | [-11.4; 11.4] | no |
| strh | 20 | head | 25/30 | 22.77 | 22/30 | 26.07 | 0.880 | 1.007 | [-30.1; 11.0] | no |
| strh | 30 | body | 29/30 | 22.94 | 29/30 | 26.30 | 1.000 | 1.146 | [-13.6; 13.6] | no |
| strh | 30 | head | 19/30 | 22.89 | 18/30 | 26.23 | 0.947 | 1.085 | [-26.4; 20.2] | no |

**Conclusion G2:** 23  24 cells are included in the evaluation of binomial noise. Exception: `nov10_head`: OFF 13/30, ON 21/30; 95%  **[+1,7; +47,5] p.** Difference Range Expectation of G2 match within noise disturbed in one cell. Another out-of-the-box exit G2 — `dexl20_head`, 22 → 28, **[+0,7; +38,4] p.**

**Conclusion dexh:** 155/180 OFF and 141/180 ON hits; however **none of the six cells went beyond the 95% interval**. Expected differences in `dexh` accuracy in these samples are not confirmed. Observed ON rate – about 19 vs. 29–30 ooze/min OFF; hit-min — **0,487–0,652**. The numbers were not adjusted and good runs for the sake of the result were not repeated.

### Withdrawal of preparation without cleaning

Before isolation, full OFF was interrupted after 675 arrows: 22 full series, two incomplete and four without shots. Fester got an arrow before the target at 18,31 m, came and attacked the hero; `lrn20_head` the next four episodes did not begin after two arrows. In 18 magazine hitting outsiders: Fester — 4, BAU_915_BAEUERIN — 7, BAU_905_BAUER — 7. The waiting ON was then stopped before the game. This section, like the early controls without pin and with 1 frame/s, **not entering** in the table. After the isolation was resolved, `clear 20000` was added and two new full runs were performed above.

### Raw data and checks

All magazines: `/mnt/shared/gothic-ai/bow-strength-balance/2026-11-11-onoff/`.

- **`off-pin/` — fitting full OFF, 1260 arrows, 204 436 663 byte;**
- **`on-pin/` — fitting full ON, 1260 arrows, 212 343 562 byte;**
- `phase/` — five shots without holding, frame-by-frame physics, 13 583 237 byte, staff archiving gq;
- `pin-check/` — five shots with pin, 13 497 646 byte, staff archiving gq;
- `off-pin-interrupted/` — interrupted by OFF with pin, 675 arrows, 120 423 751 byte; moved to NAS with reconciliation `nas_archive.py move`;
- `off-unheld/` —  91 shot without hold (54,14 / 52,97 / 52,38 cm in three complete series,) 28 286 792 byte;
- `off-still/` — previous four shots with still and 1 frame/s, unusable control, 10 177 983 byte.

Both complete archives moved by `gq --archive` with reconciliation SHA-256; inside – `bench.log`, `game.log`, `events.jsonl`, `metrics.csv`, heartbeat and runner report.

 `scripts/build-engine.sh` assembly on Mac passed (code 0). `python3 scripts/check.py run`: launcher — 42, scripts — 235 and 212 subtests, content — 2; it's gone. Changes in game movement or bow pattern in PR are not included.

## Parameters for each line

Numbers of stiffness, `r`, `drawTime`, `f_s/f_b` are taken from strings `stats`. `drawTime` it means time to the level limit without a jerk; `f выпуска` it is taken from `arrow shot` (the magazine prints two characters). All shots of each build have the same `f` in this mode.  `dexh` has a flat limit of 0,571 in the enabled mode, a jerk — 0,800; actual time of the snatch greater than the printed `drawTime` without a snatch. In the current game data, `ItRw_Bow_L_01` has damage to **15**, and `ItRw_Bow_L_03` — **35**; the weapons of the initial stages were not replaced.

| Building, strength/skill, damage | Toughness off | r off | drawTime, c, off | f_s/f_b off | f squash |
|---|---:|---:|---:|---|---|
| nov, 10/10, 15 | 10.00 → 10.00 | 1.000 → 1.000 | 1.15 → 1.00 | 1.000/1.000 → 1.000/1.000 | 1.0 → 1.0 |
| lrn, 30/30, 35 | 21.00 → 12.50 | 1.429 → 2.400 | 0.89 → 0.41 | 1.000/1.000 → 1.000/1.000 | 1.0 → 1.0 |
| mid, 60/60, 65 | 39.00 → 27.50 | 1.538 → 2.182 | 0.74 → 0.43 | 1.000/1.000 → 1.000/1.000 | 1.0 → 1.0 |
| mas, 150/150, 150 | 90.00 → 70.00 | 1.667 → 2.143 | 0.40 → 0.44 | 1.000/1.000 → 1.000/1.000 | 1.0 → 1.0 |
| dexh, 40/150, 150 | 90.00 → 70.00 | 0.444 → 0.571 | 0.75 → 0.57 | 1.000/1.000 → 0.571/0.800 | 1.0 → 0.8 |
| dexl, 40/150, 65 | 39.00 → 27.50 | 1.026 → 1.455 | 0.49 → 0.60 | 1.000/1.000 → 1.000/1.000 | 1.0 → 1.0 |
| strh, 150/20, 150 | 90.00 → 70.00 | 1.667 → 2.143 | 0.89 → 0.44 | 1.000/1.000 → 1.000/1.000 | 1.0 → 1.0 |


Parameters are from [stats.csv](stats.csv) (runs from T1 = 1 s; at 1,25 from the tension times of ON × 1,25 to rounding, OFF does not change).

##  NPC Census: Khorinis, chapter 1

 `bowstrength on` team, then `archers` immediately after the start of the new `WORLD=NEWWORLD.ZEN` game, before inserting a test target and changing the hero's inventory. For each NPC, equipped long-range weapons are taken, otherwise the maximum damage and cost from the inventory; the availability of ammunition and equipment requirements for this ownership census are not filtered out. Hero excluded. Mode - forecast for the limit of tension; failure due to unsupported animation is not modeled here. The names from the game log are decoded from CP1251.

| Indicator | Number of |
|---|---:|
| Total NPC with main long-range weapon | 34 |
| With onions | 29 |
| With a crossbow | 5 |
| r < 1 | 0 |
| Hands straight | 34 |
| Hands jerking | 0 |
| cube: draw below minimum | 0 |

NPC, sliding into the dice due to the new scale, **no**. Ten Minimum `r` (with equality, force, then symbol):

| NPC | Name | Force | Agility | Weapons | Damage | Toughness | r | f_s/f_b | Mode |
|---|---|---:|---:|---|---:|---:|---:|---|---|
| VLK_440_BARTOK | bartok | 125 | 125 | ITRW_BOW_M_03 | 95 | 42.50 | 2.9412 | 1.0000/1.0000 | flatly |
| MIL_317_RUGA | ruga | 100 | 100 | ITRW_MIL_CROSSBOW | 45 | 30.00 | 3.3333 | 1.0000/1.0000 | flatly |
| BDT_1022_LEUCHTTURMBANDIT | Bandit | 125 | 125 | ITRW_MIL_CROSSBOW | 45 | 30.00 | 4.1667 | 1.0000/1.0000 | flatly |
| BDT_1011_BANDIT_M | Bandit | 50 | 50 | ITRW_SLD_BOW | 30 | 10.00 | 5.0000 | 1.0000/1.0000 | flatly |
| BDT_10301_ADDON_RANGERBANDIT_M | Bandit | 50 | 50 | ITRW_SLD_BOW | 30 | 10.00 | 5.0000 | 1.0000/1.0000 | flatly |
| BDT_10307_ADDON_RANGERBANDIT_M | Bandit | 50 | 50 | ITRW_SLD_BOW | 30 | 10.00 | 5.0000 | 1.0000/1.0000 | flatly |
| BDT_10311_ADDON_RANGERBANDIT_M | Bandit | 50 | 50 | ITRW_SLD_BOW | 30 | 10.00 | 5.0000 | 1.0000/1.0000 | flatly |
| BDT_10314_ADDON_RANGERBANDIT_M | Bandit | 50 | 50 | ITRW_SLD_BOW | 30 | 10.00 | 5.0000 | 1.0000/1.0000 | flatly |
| SLD_802_BUSTER | buster | 50 | 50 | ITRW_SLD_BOW | 30 | 10.00 | 5.0000 | 1.0000/1.0000 | flatly |
| SLD_810_DAR | Darling | 50 | 50 | ITRW_SLD_BOW | 30 | 10.00 | 5.0000 | 1.0000/1.0000 | flatly |
