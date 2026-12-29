# Eh2.1 - recording of the guard and admissions of classes at points

**The moderator's decision 2026-11-22: preparation of E2.1 sternly accepted E2.2 same seed 73106.** Numerical profile thresholds — **0 lost shifts and 0 stuck NPC**. In the control days, E2.1 guard VM. [User decision on E2.2](e2-free-points.md#decision-on-the-guard).

 **73106 → 73107** reconciliation is preserved as an observation of the natural scattering of the original: **10/12**, three windows at one NPC. This is **evasion 3** and not proof of the actual character hanging between the lines of the magazine.  CSV derivatives, tool output, primary SHA and network artifacts saved; no new game launches.

## Current result of the review F1–F4, 2026-11-22

F1 prevents the previous post from being taken after the TA change: in addition to the previous retention, the nearest WP relative to the previous target is checked.  `PAL_227_SCHIFFSWACHE#0`, t=170 in seed 73107, no arrival for the new `SHIP_DECK_29`: retained `FP_STAND_SHIP_01` former `SHIP_DECK_20`. F2 excludes legitimate expectation from comparison of postures only when posture or the other party's legal expectation; sleep in B is not hidden by Stand A. A portion of A in the spare rack is considered lost if B has not been on FP or in legal expectation for the entire period. Partial B rack is not declared a total loss. F3  `on_routine_wp` B only matches its target WP with the WP standard A. For another purpose, the bit doesn't prove the arrival. F4 corrects the reference to the source of derivatives below.

In intergrain observation **31585** marks, **341** physical arrival control 73106, p95/max **0/5** minutes, collisions **0**. Guard and general sample pass 10/12; four-form — 12/12. Both self-comparisons pass **12/12**: 73106 **341** parish 73107 **342**. Failures of the pair – `max_point_missed_segments` (**3 >0**) and `max_activity_stuck` (**1 >0**), that is, one NPC on the instrument counter. All three windows on `PAL_227_SCHIFFSWACHE#0`  `SHIP_DECK_29`:

| Segment, mine | A | B |
|---|---|---|
| 50–55 | waiting-in | jog unobserved |
| 110–115 | approach, then legitimate waiting | jog unobserved |
| 170–175 | approach, then legitimate waiting | capture the previous FP, then move |

These are the phase differences of the original on a five-minute grid. In the `bd6391ddc` test, the segments without physical arrival A did not fall into the gaps at all. Declare the previous 12/12 as the result of corrected intergrain reconciliation cannot be. The decision of the host separates this observation from the strict acceptance of the candidate for the seed 73106;  0 threshold not extended. No additional day was requested or launched.

Substitution on derivative copies 73106: `MIL_307_TUERWACHE#0` - the hold is off t=115, old post saved for t=120, new arrest delayed until t=155: **+30 minute**refusal `max_point_arrival_max`; `VLK_413_BOSPER#0` — sleep t=0.955: **191 posture**, **1 pass/ 1 stuck**three refusals; `VLK_405_FERNANDO#0` — former TA up to t=210, newcomer t=215: **+30 minute**refusal `max_point_arrival_max`. Self-checking gives zero delays and omissions. Numbers and executable recipe — `/mnt/shared/gothic-ai/npc-events-e2/review-f1-f4/`.

 F1/F3, 2026-11-22: binding to target WP A applies  `point_status` to all FP, `STAND_WP` and spare rack. With a full substitution of `rows` and `point` MIL_307 s t=115 on t=120.150 the arrival is **A +5 / B +35**,  **30** delay, `max_point_arrival_max` (failure also a collision is observed). Rupert and temporary empty ZS on the same TA pass through. Evidence — `review-final-small/held-target.json`. In the existing synthetic fixture of delay **5/10** give p95 **9,75**maximum **10**; temporary p95 substitution maximum rejected. The thresholds and derivatives of CSV have not changed; recalibration is not removed: TA of the original archival pair match in all marks.

## How it works now

Staff imports write `activities.json` v3. In NotR and G2 Classic, he recognized five point and eight object classes. In cross-arms, NotR adds a story throw, and Classic resets the timer immediately after the gesture. C++-the contract checked the reading of the accepted v2 section and the import of DAT Classic. The game performs four forms of E2.3 events, if they have records of them v3. In 73106 allowed repeat, all four forms were 12/12 in all 16 visibility variants. With the original VM 73107, they also passed through the 12/12. [Reconciliation and assembly](e2-free-points.md#retesting-e23-after-review). For the guard, the measuring thresholds below are in effect. [Contract of records](e2-free-points.md#the-e-notes23) · [Decision E2.2](e2-free-points.md#decision-on-the-guard).

### Imports on accepted E2.1 (v2)

`activities.json` v2 contains a separate template `point`. In the present `GOTHIC.DAT`, he removes only `ZS_STAND_GUARDING`: the approach to the point of order beyond 500 cm, the free point `STAND`, when busy - alignment at the point of order, the input `T_STAND_2_HGUARD`, the output `T_HGUARD_2_STAND`.  `Npc_GetStateTime > 5` seconds toss `Hlp_Random(10)`: 0 outcome plays `T_HGUARD_LOOKAROUND`, others don't play gesture; every outcome resets a timer.  `aivar[19]`: Init 1, Climbing to 2 Free Point, Coming to 1, Position 0. S2.2 A regular game performs a confirmed recording of the guard on events. `JIVAT_ACTIVITY_EVENTS=0` scriptback LoopAnd seven classes of E1 — Loop recording.

The recognizer doesn't check the state name. It compares the orderly flow of questions, commands readings and recordings of the stage and return of Loop from fresh VM to **1226 situation**: 20 Init, 6 End and 1200 Loop. Checked branches "on point / available / occupied", stages −1, 0, 1, 2, 3 and INT_MAX, 0, 4, 5, 6, and INT_MAX, each outcome 0.9.  500/5 and 10 ranges give this first shape; other forms remain in VM rather than extending the pattern silently. Total in the 55 state case, removed 9 (8 former object and guard), verified 1774 situation.

| Candidate | Result | Reason |
|---|---|---|
| `ZS_STAND_GUARDING` | recognized | the whole flow and stages correspond to the form |
| `ZS_STAND_ARMSCROSSED` | unrecognized |  7 cast, extra 200 toss and earthquake branch with guild/world/site global readings; importation stops at `C_NPC.GUILD` |
| `ZS_SIT_CAMPFIRE` | unrecognized | the entrance depends on the state of the body, posture through `AI_PlayAniBS`, not the shape of the guard |
| `ZS_STAND_WP` | unrecognized | there is no free point and no branches; `no_point_pose` |
| `ZS_PEE` | unrecognized |  `Npc_IsOnFP` and other order of commands/reads before entering, no timer and throw; `point_template_mismatch` |

### Measurement of points

 `npc-day.csv` columns added after previous 24 columns `fp,fp_x,fp_y,fp_z,on_fp,aivar_19,fp_available,on_routine_wp`. The first four describe the **retained** free point; the name is not unique, the comparison is made by three coordinates. `on_fp` repeats the `Npc_IsOnFP` rule: the current free point, the same name and `MoveAlgo::isClose` with the same name `MAX_AI_USE_DISTANCE`. The presence of a suitable point and the distance to the point of order are taken by the former search / distance functions; they are needed to distinguish between legitimate waiting and loss of employment. Movement, point lock, command queue, saves and throw order did not change.

For `on_routine_wp`, the name WP and for `fp_available` the free point type are taken via `forEachRoutine` over **same `currentRoutineIndex()` as the `ta`**, and the distance is considered to be the existing one `NpcEngineCalls::distanceToWaypoint`. `handle().wp` no longer used: on a line change, it can still indicate the previous post. Before this correction, the old column could indicate proximity to another target.

`scripts/npc_day_parity.py --activity-states …` considers the coincidence of the held point, the time of the B/A posture, the first arrival in the TA segment of the standard A (sign difference B−A, p95 and maximum), the gaps of the segments and the double occupation of the point in the B. Physical arrival does not depend on ZS; posture requires the expected ZS temporary `-` between End and Init. The other ZS is not considered the same pose. At the TA boundary, the previous ZS can still be executed: such a residue is not considered to be the arrival of the next class with another ZS. Double-occupation checks see the second owner outside the selected states. For `STAND_WP`, the retention point is not applicable; the arrival is considered by distance to the point of routine, the posture is by stage 0. The fire pose is `BS_SIT` (11), the remaining four have `BS_STAND` (0) and stage 0; use of the object is not considered a guard posture.

The legal stand at the occupied free point is shown by a separate line A/B: NPC stands within a radius of 500 cm from the standard's order point, not at the free point, and the search for a suitable free point finds nothing. Raw share and time are retained; waiting is excluded from both populations if the other party is also in the occupation position or is legally waiting. Observed B waiting intervals are subtracted from lateness. For physical arrival A, the absence of B is permissible only if **each** corresponds to the expectation of the class A mark B. For change A only in the spare rack, at least one observed performance in the B; in the absence of a posture / waiting B, the change is lost.  MOB metrics for non-empty sampling without objects are not applicable. The lost period is also taken into account in `max_activity_stuck`.

When a new TA string directs NPC to another WP, the initial retention of the former FP **beyond the range of the new target** is not considered to be the arrival of a new post. Capture beyond the border is also excluded if the nearest WP is still the previous target. A suitable FP for a new target is counted without care and recapture. A and B use a single physical first parish search, including a temporary one-off ZS `-`; active ZS standard does not shift the beginning of measurement. For `STAND_WP` and the spare rack, the B bit is only applicable to the same WP target as A. Raw retention marks and postures from the filter of the old post do not change. One change in TA time/index with the previous WP does not exclude retention.

Without the point fields in at least one journal, point omissions are not computed and are not added to the old one `max_activity_stuck`. The points profile turned on still rejects such inputs. Diagnostic `Extra MOB` is defined by all object-free A marks, even if there are no objects in A at all; the inapplicability of object thresholds is preserved.

The class table considers the actual active ZS, and the point table considers the current state TA. The state, which is found only in the schedule, retains a string with zero active samples and undefined ZS/MOB relations (`None`, in the graph Markdown `—`); measurable indicators of the point and its omissions are not lost. The omissions of such lines are included in `max_activity_stuck` and the corresponding summary line. A single-selective transition from ZS `-` and a short transition through another ZS are tested in the existing fixture: the comparison with itself passes 12/12, the loss of a point gives one pass and one hover without a single hover `KeyError`. The non-empty TA has strictly four fields `routineText`; the fictional shortened format is no longer understood.

At zero comparable poses on both sides, the B/A ratio is not applicable; the loss of the observed position in A remains numerical zero. Object thresholds are not applicable to a sample that is present only in TA, without active ZS. Completely missing filter still fails numerical checks.

## How it's taken

- Control seed **73106**: `89865c4166bf`, 1205 from test bench / 1190,459 from magazine, archive **105243056 byte**. Full result saved from previous move; new control not removed.
- The only seed **73107**: `e3b1235f519b`, 2026-11-21, start 10:21:23 (Moscow), **1095 with** test bench / **1086,936 with** magazine, output **0**, archive **104105843 byte**. Total 3 launch task: 2 complete and 1 former cancelled.
- Both Ryzen, `gq batch`, 4 stream / 6 GB, GPU and window not required; `BENCH_HOST=ryzen`, fresh `NEWWORLD.ZEN`, `auto`, streaming, seed, `shared`, without `probe`/`trace`, `JIVAT_ACTIVITY_EVENTS=0`.
- The measurement code is exactly the same as the control: `acd9025eb` image, fingerprint **`e511168ff045db643c00b75ef6413a6554d360fcbbf291b1c4a2a4774ca206a5`**. Before launch, the print of the source and SHA-256 saved were verified runner: **`e52bec07a49d1f0d3e48e2a0b3bbdb569a4ac6f39998aee93fe787a70308d547`**. Used saved assembly, without reassembly and changing flags.
- The check branch is separately integrated with `origin/main` **`287340784`**, merge **`7bc3bf38e`**. It included a correction of the horn's preparation PR #1688. It didn't change the frozen calibration assembly.
- Measurement and verification database – **`e9f37d43305045e674d4b763e78b4d51881242cb1693dd24597a1f0f7e024d17`**, cache and storage only inside folders `npc-events-e2/`. Common bases unchanged.
- Both magazines: **done, 1440,003 game minutes, 289 samples, 304317 lines, 1053 NPC with hero**;  `28800478..115200657` world ms, inserts/deletions/deaths **0**. Heroless reconciliation: **304028** common marks/ **1052** NPC, only one way and missing at the end **0**.
- Archives with `gq --archive`: `/mnt/shared/gothic-ai/npc-events-e2/seed-73106/` and `seed-73107/`. Source of the received derivative - **`accepted-calibration/`** in the same; `review-final/` — previous count, `calibration-final/` - previous substitutions. Reconciliation after a new review — `review-f1-f4/`. Cancelled `seed-73107-incomplete/` – only historical archive, not measurement input.

## Bypass control

Old **24** column of new 73106 control and all `npc-day-events.csv` bitwise4 `/mnt/shared/gothic-ai/npc-data-d4h/day-shared/`: **0 difference**including the hero. SHA-256:

| File | SHA-256 |
|---|---|
| `npc-day.csv`, projection | `baea25b82e8bbe7d1029699e8000c18413ab95268e48093e1288bf80107cd2cd` |
| `npc-day-events.csv` | `ded0b5c1051a7ce59383b47a8b7b78c10b042b477b11bc2b69baa4c25e1d4ee3` |

Newly verified 73107 against **full-fledged** archive0 equally seed. All events are equal in byte (SHA-256 `3978475674bffa44174b9e3d61759fc4a49f57f681c8e4dc72e5bcd7df31f88a`). Old columns have one difference: `PAL_227_SCHIFFSWACHE#0`, t=1390, Y **698,3 → 698,2 cm**; the other fields of this line and all other lines are equal. This is the coordinate error on 0,1 cm of the same order as was already observed in D4;  WP and FP held unchanged. A specific source of rounding in geometry was not traced. There's no threshold under it. Total difference — `wp-noise-full.json`.

## Recovery of Archival Fields

 `HUMANS.MDH` skeleton sets `root_translation.y = 99.9495620727539` cm; `Pose` preserve `trY`, `Npc::centerPosition()` adds Y. All right **325 type NPC with TA** use HUMANS: **284** via `B_SETNPCVISUAL`, **41** directly. This is checked by the records of the designers and assistants; `humans-proof.json` retains challenges and SHA source.  **2289** FP skeleton and catalog re-checked against installed base `e9f37d…`; no original metadata added to git.

Distance restored from `(x, y + 99.9495620727539, z)` to the original float32 XYZ WP of the current TA in `waynet.json`. Runtime `WayPoint::position()` it's the ones that are returning XYZ; the earth's ray changes the individual `groundPos`. `distanceToWaypoint` this is because the `<=500` condition is equal to **d < 501 cm**, not Q d <=500. Unknown WP gives false as the original engine call. In every **93925** journal, non-empty TA, all have four fields. Code references: [centre NPC](../../../Jivat/common/world/objects/npc.cpp), [displacement Pose](../../../Jivat/common/graphics/mesh/pose.cpp), [coordinates WP](../../../Jivat/common/world/waypoint.cpp), [distance](../../../Jivat/common/game/npcactivityhost.cpp).

Rounding of coordinates CSV to 0,1 cm gives the interval ±0,05 on each axis, the error of the norm is not more **√3·0,05 = 0,086602541 cm**. Among **608634** lines, only three solutions cross 501 cm; all of them belong to `VLK_455_BUERGER#0`  `FP_STAND_VATRAS_03`. In the derivative, all three bits are clearly equal to **0** in the central estimate of distance.  **all 8 combinations** tested, `point_metrics` result is completely the same:

| Seed | t, play-minutes | Distance, see | Rounding interval, see para |
|---|---:|---:|---|
| 73106 | 1430 | 501.071928 | 500.997711–501.146149 |
| 73106 | 1435 | 501.015251 | 500.941036–501.089470 |
| 73107 | 1425 | 501.011943 | 500.937777–501.086112 |

 FP is only available when the active ZS request type matches and TA. When TA does not require FP, the result is −1. For a new query, its own suitable FP gives 1; lack of suitable FP strictly within 800 cm from the center or retention of all candidates by others NPC — 0. Owners matched by **same minute**, by name and XYZ, including `on_fp=0`. Known bits of an old query of another type are not portable.

| Recovery `fp_available` | 73106 | 73107 |
|---|---:|---:|
| TA  FP requires no old request | 234 | 210 |
| TA different type FP | 4 | 4 |
| Old request is unnecessary | 308 | 305 |
| It's yours FP | 18 | 12 |
| No candidates within radius | 59 | 46 |
| All candidates are being held | 85 | 80 |
| Visibility not established | 76 | 76 |
| They can change the metrics | **4** | **4** |

The four significant lines of each seed: `MIL_312_WULFGAR#0`, t=1380/1385 (`FP_STAND_KASERN_01`) and `PAL_207_GIRION#0`, t=1385/1390 (`FP_STAND_GIRION`), everything `ZS_STAND_ARMSCROSSED`. The archive did not preserve the head bone and the result of the physical beam. In the derivative, they are transparently assigned **1**, the remaining 72 unknown strings — **−1**; these are selected values, not measured visibility. All uncertainties are kept separately in `uncertainties.json`. On `bd6391ddc`, the 256 brute force retained all 12 values. After F2, the numerical ratio of the ARMSCROSSED postures changes within the range of **1.000626860994.1.001881762584**; range **0.999955108637.1.000314295977**. Repeated **256/256** it is the outcome that preserves: the guard and the result 10/12 (3 pass/ 1 NPC), other forms 12/12. The numbers are stored in `review-f1-f4/visibility-256.json` and `ranges.json`. The total expectation of A/B may be **7657.7661 / 7653.7657**. The guard of significant unknown **0**, the expectation is unequivocal **5084/5080**.

U `PAL_236_RITTER#0`, t=1440, the nearest STAND is in 1569 cm; both sides legitimately wait, restored `fp_available=0` removes former asymmetry 0/−1. In the new C++, FP and WP are extracted together with `routineText` in one round of the routine. Primary CSV is unchanged. Derivatives, generators, sources and reports are saved outside git: `/mnt/shared/gothic-ai/npc-events-e2/accepted-calibration/`.

###  SHA-256 and derivative for E2.2

| Source | SHA-256 |
|---|---|
| 73106 `npc-day.csv` | `066d5c17f6b638f492c1a585f9880783f5e87e34f2185da3be51f6744d1dd9cf` |
| 73107 `npc-day.csv` | `9c40fce8058d1c90b15e9066e1c052615157abe18c63a4e0b87eabc754e6751b` |
| `waynet.json` | `552b6bc9722d8f3a84e918db0b551e39ff1c7e8383a5948d52a7a4a3dbf11a21` |
| Base: `models/HUMANS.MDH.json` | `1f81ce6804d5c4e96385fb0c8fbaeba06491724afb91136238efa2d3b4f8a82b` |
| Base: `worlds/NEWWORLD/vobs.json` | `19ed4cd4deed9b561defca57612babcc79579632f75befb991f74993b559f4dd` |

`seed-73106-sources.json`  `seed-73107-sources.json` contains SHA primary and derivative CSV events and titles; `runtime-sources.json` — base sources, `verification.json` — HEAD, profile and SHA measured at generation `final-head.json` – CLI testing on **historical `bd6391ddc`** together and in each form. The yardstick for the table after F1–F4 written `review-f1-f4/replay-source.json`The subsequent point check of the target binding - in `review-final-small/held-target.json`. Independent comparison of all 608634 rows (`derivative-integrity.json`) confirmed that only `on_routine_wp` and `fp_available` change, the remaining 30 columns and events are bypass saved.  `seed-73106/npc-day.csv.gz` and `seed-73107/npc-day.csv.gz` derivatives are read by a regular command without changing the format.

Historical recipe for the creation of a derivative `bd6391ddc` (2026-11-22):

```sh
REPO=/absolute/path/to/gothic
ARCHIVE=/mnt/shared/gothic-ai/npc-events-e2
A="$ARCHIVE/accepted-calibration"
python3 "$A/reproduce.py" "$REPO" "$ARCHIVE"
python3 "$A/variants.py" "$REPO"  # 256 архивных сочетаний
python3 "$REPO/scripts/npc_day_parity.py" "$A/seed-73106" /absolute/candidate \
  --activity-states ZS_STAND_GUARDING \
  --tolerances "$REPO/scripts/bench/npc-day-parity.tolerances-points.json" \
  --out /absolute/guard.md --json /absolute/guard.json
```

 12/12 checks inside historical `reproduce.py` are among the most important `bd6391ddc`. For the current yardstick from the root checkout is run `python3 "$ARCHIVE/review-f1-f4/check.py"`; it reads the finished derivatives and checks the current reasons for failure without overwriting the original ones CSV.

For future comparison of all five forms of team `python3 "$A/variants.py" "$REPO" /absolute/candidate` repeat **16** variants of visibility of control 73106 and retains the values/outputs of the five groups in `candidate-16.json`. You can not transfer the outcome of the archival couple to the future candidate without this brute force. For the guard, the derivative is unambiguous; additional monitoring days are not required.

## Noise of five sessions after revue F1–F4

Sample - **31585** marks of the current TA. The posture requires a suitable body, so the remaining stage of 0 at `BS_ITEMINTERACT` (14) is excluded. U `KDF_511_DARON#0`, t=325both seed pose 0; first-timer t=330. Legal expectation is excluded from both populations symmetrically.

| State | Markings | Same one FP | Posture A / B | Posture B/A without waiting | Waiting A / B | Parish | p95 / max, min | Omissions/collisions |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `ZS_PEE` | 16 | 100.000000% | 13 / 13 | 1.000000000 (13/13) | 0 / 0 | 2 | 0 / 0 | 0 / 0 |
| `ZS_SIT_CAMPFIRE` | 4939 | 95.195876% | 4844 / 4842 | 0.999587118 (4842/4844) | 0 / 0 | 51 | 0 / 5 | 0 / 0 |
| `ZS_STAND_ARMSCROSSED` | 9188 | 99.984377% | 8940 / 8948 | 1.001254508 (6385/6377) | 2573 / 2573 | 88 | 0 / 5 | 0 / 0 |
| `ZS_STAND_GUARDING` | 15421 | 99.945307% | 14169 / 14166 | 0.999670944 (9114/9117) | 5084 / 5080 | 178 | 0 / 5 | 3 / 0 |
| `ZS_STAND_WP` | 2021 | irrelevant | 1921 / 1921 | 1.000000000 (1921/1921) | 0 / 0 | 22 | 0 / 0 | 0 / 0 |

Total **341 coming**, p95 **0**, maximum **5 minute**,  **3** passes stuck with **1**, collisions **0**. Comparative posture B/A — **22275/22272 = 1.000134698**, raw — **29890/29887 = 1.000100378**. The table shows canonical unknown bits 1.  ARMSCROSSED Raw Position Can Be 8940.8944 / 8948.8952, Expecting 2573.2577 on Each Side. Same one FP — **20167/20406 = 98.828776%**. Four forms pass **12/12**, guard and general sampling — **10/12**. Historically, `bd6391ddc` 's comparable posture was 22268/22261, 0 skips and checkup 12/12; it's not the result of a new measure. Previous 338 parishes and 31575 marks corrected earlier; current — 31585/341.

## Measurement → previously approved unchanged threshold → stock

| Verification | Worst measurement of five forms | Threshold | Reserve |
|---|---|---|---|
| `require_done` | true | true | bare-door |
| `require_full_length` | true | true | bare-door |
| `max_only_samples` | 0 | 0 | 0 |
| `max_missing_end` | 0 | 0 | 0 |
| `min_point_same_fp` | 0.951958762887 | 0.94 | 0.0119587628866 |
| `min_point_pose_ratio` | 0.999587118084 | 0.99 | 0.00958711808423 |
| `max_point_pose_ratio` | 1.00188176258 (uncertainly) | 1.01 | 0.00811823741571 |
| `max_point_arrival_p95` | 0 | 5 | 5 |
| `max_point_arrival_max` | 5 | 10 | 5 |
| `max_point_missed_segments` | 3 | 0 | **−3, refusal** |
| `max_point_double_occupancy` | 0 | 0 | 0 |
| `max_activity_stuck` | 1 | 0 | **−1, refusal** |

 FP noise remains at the campfire due to seat exchange NPC. The threshold of the nearest WP under 98,69% has not been adjusted. The boundaries of the 0,99.1,01 posture, the arrival of 5/10 minutes and zero tolerances for omissions / collisions did not expand. The negative supply of intergrain pair counters is indicated directly; `comment` the profile fixes a strict acceptance of the candidate for the same seed 73106.

## Why the guard had 98,69% of the same WP

This is the original sample **active ZS**; table of points above uses TA.

**15184/15385 = 98,693533%**, **201** the inconsistency of the nearest WP  **11** NPC. Names and minutes below (ranges with 5 increments of minutes):

| NPC | Disparities | t, playtimes from the beginning of the magazine |
|---|---:|---|
| `PAL_227_SCHIFFSWACHE#0` | 62 | 30, 40–45, 55–115, 125–155, 165–175, 225, 305, 315–320, 330, 340, 350, 400–405, 450–465, 570–575, 585, 605, 615–630, 650, 665, 675–690, 710, 725, 735–740, 770, 820, 845, 1205, 1420 |
| `PAL_228_SCHIFFSWACHE#0` | 56 | 25, 40–45, 70–90, 115, 130–165, 195–230, 340–350, 400, 460–470, 495–530, 580–590, 640–650, 675–710, 1085, 1420 |
| `PAL_241_RITTER#0` | 32 | 70, 85, 105, 135, 190, 205, 225, 270, 310, 345, 370, 390, 445, 495, 550, 730, 750, 790, 805, 825, 850, 970–975, 990, 1030, 1065, 1090, 1270, 1330, 1390, 1405, 1425 |
| `PAL_240_RITTER#0` | 25 | 70–75, 90, 310–315, 450, 490, 525, 610, 625, 645, 670, 730, 745, 765, 910, 1005, 1030, 1150–1155, 1275, 1330, 1345, 1365, 1410 |
| `PAL_226_SCHIFFSWACHE#0` | 17 | 65, 125, 355–360, 535–540, 595–605, 715–720, 835–845, 1085, 1435–1440 |
| `MIL_326_MILIZ#0` | 2 | 130, 605 |
| `MIL_327_MILIZ#0` | 2 | 155, 395 |
| `MIL_322_MILIZ#0` | 2 | 425, 665 |
| `MIL_316_WAMBO#0` | 1 | 250 |
| `MIL_319_PABLO#0` | 1 | 545 |
| `MIL_307_TUERWACHE#0` | 1 | 605 |

**192/201** — five patrolling paladins: ship sentries change posts once in 10 game minutes, knights walk ship-camp on sentries TA. All right **201** the notes are in motion in at least one journal;  **184** goes both ways.  **199/201** does not have FP held in both records; in **2/201**, it is only A (`MIL_326_MILIZ#0`, t=130 and 605), B still. Two different points of restraint with the same name **0**, two different points of restraint in general **0**. TA it is the same in all 201 scores; ZS — in 198.

At six starting points, the old field of proximity to the script WP showed the rack of one side when the other was moving. All of them are `PAL_227_SCHIFFSWACHE#0`: A stands / B goes to **t=55,60,115,175**; A goes / B stands for **t=85,90**. These are different phases of transition between posts; the old field does not in itself prove the legitimate expectation of the acting TA. In the current calibration, it has been restored to a relatively new target. The rest of the discrepancies are the phase of the path without restraint FP.

Example t=70, `PAL_241_RITTER#0`,  TA to `NW_CITY_PALCAMP_08`: A x/z **−7518,4/−16398,2**, the closest `NW_CITY_WAY_TO_SHIP_16`; B **−7522,8/−16455,2**, nearest `…_17`. Between **57 cm** positions, both go. In **56/201**, the distance between positions is less than a meter. The nearest WP changes when it crosses the border of its region, even if the actual discrepancy is small. Therefore, 98,69% is mainly a five-minute grid phase, not another FP or lost guard. The specific random call that shifted the phase of each transition, the logs do not show; it's not set. The threshold of the nearest WP under this number **didn't get up**: the profile of the points checks the held FP. All 201 lines with FP fields, postures and availability — `wp-noise-full.json`.

## Control and substitution on `bd6391ddc` (History 2026-11-22)

The same recovered fields are applied to the control and four previous copies of the `calibration-final`. No game launches.

| Pair | All five forms | Only the guard | Refusal |
|---|---:|---:|---|
| noise | 12/12 | 12/12 | pass |
| self | 12/12 | 12/12 | pass |
| mutant-lost | 10/12 | 9/12 | `max_point_missed_segments`, `max_activity_stuck` |
| mutant-late | 11/12 | 11/12 | `max_point_arrival_max` |
| mutant-double | 11/12 | 11/12 | `max_point_double_occupancy` |
| mutant-fallback | 12/12 | 12/12 | pass |

Previous substitutions: `BAU_950_LOBART#0`, t=0.895 loss 180 free-mark FP,  +30 minutes at six marks, collision with second NPC outside the filter and legal spare rack. Loss gives 1 pass and 1 stuck; delay maximises 30 >10; collision — 1 >0; spare-stack.

## Reviews before `bd6391ddc` (History 2026-11-22)

- F1: recovered fields and recalculated all the numbers above; rounding ambiguity checked 8/8. No additional days are required.
- F2: the journal selects FP from TA even when active ZS `-`;  PAL_236 recovered from geometry, legal expectation coincides.
- F3: guard and other standing postures require `body=0` and stage 0.  14 body does not give out a pose even when empty ZS; Daron checked by archive and synthetic fixture.
- F4: MOB-thresholds are not applicable to the existing sample only for TA without MOB; missing state filter still deflects.
- F5: with A=0 and B=0 posture. With the observed position A and the lost B, the ratio remains 0 and falls below the lower threshold.
- F6: both positive collision checks use four `routineText` fields, including a downloaded profile. Short TA backup and search for first active ZS removed; unsupported string falls clearly.

Save check: `python3 scripts/check.py run && git diff --check origin/main...HEAD` — 19/19 tests, code 0.  `Gothic2Notr`, `gothic-body-runner` builds on Linux and Mac games 0. New Days, e2e, Minutes of the Game Stand — **0**. Imports have previously tested 8/8 negative substitutions snapshot Contract – 58498 statements, body-watch — 58 cases of /5565 statements; the island passed with 4 intersections, 14 downloads /5 unloads, 1 jump, no errors. The previous Mortis horn failure was reproduced once on the branch and main and corrected PR #1688; current gaming contracts have not been re-launched.

## Restrictions and artifacts

 5 magazine resolution of game minutes, between marks short exits not visible. Two seed they don't describe the entire random distribution. Archival recovery is limited to these people with HUMANS skeleton and verified metadata; analyzers, new options and names are not added to the work path NPC.  **73106 → 73107** 's initial acceptance on `bd6391ddc` left as history. The subsequent decision of the lead takes the preparation of E2.1 for the strict verification of candidate E2.2 controlled 73106 **same seed**with zero lost shifts and stuck, with no exceptions NPC. Intergrain pair remains an observation 10/12; the reverse direction is not automatically accepted. The unknown visibility of the four lines of each seed should be retained as options for the next five-form comparison.

The original `seed-73106/`, `seed-73107/`, the former `calibration-final/`, `review-final/` and the accepted derivative are stored on the storage `accepted-calibration/`. The latter are `README.md`, `reproduce.py`, `variants.py`, `uncertainties.json`, `visibility-256.json`, `humans-proof.json`, source SHA and reports. The archives and general databases have not changed; metadata databases were read only to reconcile the skeleton and catalog FP. Own Ryzen build removed after inspection. Complete CSV and original metadata not added to git.

## Plan and log

- 2026-11-20–21:  point import and two full controls; the previous second launch was cancelled from the outside t=995 and replaced with one authorized launch. Just two full pieces and one scrap; snippet.
- 2026-11-22: fixed ZS transitions, FP journal purpose/type, body metrics, inapplicability and true TA formats in tests. Calibration restored from the archives; the erroneous requirement of two new days is removed. Thresholds maintained; archive noise and substitutions checked without play.
- 2026-11-22,  F3 leader's decision: no extra days needed, previous two-day requirement was wrong. Independent reproduction and derivative confirmed 31585 marks, 341 arrival and 12/12 on the current meter. Three boundary bits, eight unknown significant bits of visibility and a 16 control generator are saved; 8/8  256/256 combinations tested. Thresholds approved for 73106 → 73107 without attenuation. Performance and work E2.2 unchanged.
- 2026-11-22,  F1–F4 rev: Fixed old post capture after TA change, shift loss with expectation only A and someone else's target WP in bit B; re-enacted. Self-checking and substitutions checked. In the archive pair found 3 pass PAL_227, profile 10/12; zero tolerances maintained. Requires a decision of the leader on the new calibration; play-off 0.
- 2026-11-22, final decision of the leader: preparation of the2.1 sternly accepted E2.2 on seed 73106. Thresholds are maintained, the candidate needs lost shifts 0 stuck 0 without exception NPC.  73106 → 73107 remains 10/12 observation, three windows/one NPC; self-comparison 12/12. Code, numerical data, tool output and network artifacts did not change.
