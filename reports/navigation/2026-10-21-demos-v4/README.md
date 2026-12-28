# Demonstrations of v4 on the memory version 3

Collection completed by 20 October 2026  14:28:02 Ryzen (11:28:02 UTC),  3 phase of the chain: **821 episode, 845 288 decisions 13 188 981 071 byte**. For nav-bc3 selected **602  405 626 decisions**. The student didn't learn. No new records were launched in the preparation of this report.

All demonstrations – NAVDEMO v2, **3**, `gaze`, physics `cv`. Roads, objects, approach and follow are marked by the teacher v3;  v2 teacher, because v3 does not give jump/climb. Raw records and tracks remain in `/home/kaifaty/gothic-ai/nav-demos-v4/` on Ryzen.

## Manifest for nav-bc3

[`manifest.json`](manifest.json) contains a complete inventory of the 821 episode with absolute Ryzen paths, samples hashes, number of solutions and stored shelf life. `splits.train` it only refers to 602 fit episodes; the rest of the records are saved for analysis and are not included in the training. Copy of the manifest Ryzen: `/home/kaifaty/gothic-ai/nav-demos-v4/manifest.json`.

`splits.validation`  `splits.test` and contain scenario definitions for future student run: `episode=null`, `recorded=false`, recorded decisions **0**. There are no new teacher demonstrations in these parts.

| Family | Train: episodes | Train: decision | Validation: scenario | Test: scenario |
|---|---:|---:|---:|---:|
| point | 253 | 171 034 | 60 | 60 |
| object | 101 | 50 396 | 179 | 245 |
| approach | 61 | 27 891 | 102 | 101 |
| jump | 126 | 9 905 | 45 | 54 |
| follow_below_gate | 61 | 146 400 | 103 | 103 |
| **Totally** | **602** | **405 626** | **489** | **563** |

The split is saved from the original scenarios; the options of one place are not randomly divided by episodes or decisions:

- **Facilities:** separate `place_id` in train, validation and test. The object pool retains 16 locations validation and 16 test. Only scenarios that undergo the same preliminary examination of the visibility of the center/edge, support and necessary bypass are selected for the run as train;  v3 teacher score is not used for selection. One testThere is no qualified script, therefore in the test presented 15 place. The full source pools and hashes of their files are listed in the manifest.
- **Moving objectives:** train — `harbour`, `market`, `port_streets`, `upper_streets`; validation — `onar`; test — `lobart`. Frozen `moving-all-splits.jsonl` is used, including previous scenarios.
- **Transitions:**  267 of `nav-jumps` routes, place/junction partition: 168 train, 45 validation, 54 test. Recorded only 168 train.
- **Roads:** 60  `input/ppo-validation.jsonl` pairs given away validation; 60 pair `input/holdout-cv.jsonl` — test. Historically CVfile field `split` name `validation`: the source tag and the source role are stored separately as `source_split`/`source_final_test`, and the role in nav-bc3 is explicitly stated. Both orientations of all these pairs were excluded in the selection of road, object and moving train scenarios.

It is **splitting**, not the world’s shared spatial holdout. The train road covers all six areas, including `onar`/`lobart`, set aside for moving targets; other families may also be found in the same broad areas. Therefore, these estimates are not a test of completely unfamiliar geography between all families. Road insulation refers to exact pairs, object - to `place_id`, moving - to the area, jump - to the place of transition. This boundary is clearly written in the `split_policy` manifest.

Unrecorded training candidates not converted to validation/test: 58 road pairs marked as excluded for budget; remaining pools of objects, approach and follow-up as unused train. Seed and the parameters of the finished records are taken from their `episode.json`, the validity is from the final summary. Three early completed episodes were left without annotations of the collector inside `episode.json`; their ID, split and suitability are kept in the general summary. The original files were not rewritten.

## Volume and action

The table includes all completed episodes, including unsuitable ones. Lots back and sideways: the number of solutions divided into all solutions in the family.  `actions.txt` 's test confirmed  526 jump and 208 climb — individual fronts of 0→1: there are no multi-stroke holdouts here.

| Family | Episodes | Fitting | Decisions | Back up | sideways | Jump | Climb | Bytes |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| point | 342 | 253 | 380 033 | 2,1267% | 12,0013% | 0 | 0 | 5 789 666 346 |
| object | 126 | 101 | 82 600 | 3,6223% | 7,0412% | 0 | 0 | 1 268 501 500 |
| approach | 81 | 61 | 75 891 | 9,4912% | 19,7744% | 0 | 0 | 900 325 521 |
| jump | 168 | 126 | 61 158 | 0% | 0% | 526 | 208 | 1 119 080 960 |
| follow_below_gate | 104 | 61 | 245 606 | 4,3220% | 9,1891% | 0 | 0 | 4 109 581 651 |
| **Totally** | **821** | **602** | **845 288** | **3,4180%** | **10,5291%** | **526** | **208** | **13 187 155 978** |

Sum of episode catalogues - 13 187 155 978 byte. The **13 188 981 071 byte (13,189 GB)** chain result further includes 1 825 093 bytes of general summary, status, plan and diagnostic files at completion. In the training part of jump — 175 presses jump and 29 climb. Full number of active solutions: back 28 892, sideways 89 001.

## Why there are 342 road pairs left

The planner did not delete the records made. Before the phases, he estimated the remainder by the average episode length and the proportion of valid attempts: at least 17 000 bytes per solution, 10% margin for future records and 256 MiB for service data. The other goals are 100 suitable objects, 60 approaches 168 train routes jump and 60 suitable follow - not decreased.

| Solution | Outlook to be reduced | Existing limit | New plan | Forecast of the new plan |
|---|---:|---:|---:|---:|
| Before phase 1: 400 → 372 | 15 509 371 163 | 15 000 000 000 | 62 district | 14 881 362 829 |
| Before phase 3: 372 → 342 | 14 728 792 005 | 14 124 785 009 | 57 district | 14 089 694 235 |

In the second case, the forecast was still placed in 15 GB, but the general drive Ryzen tightened the limit  24 334 753 792 byte was free a the plan kept 20 GiB (21 474 836 480 byte). With already occupied 11 264 867 697 bytes, this is the case it left an effective limit of 14 124 785 009 bytes. After completion and release of the assembly, the missing routes were not reached: 342 pairs were deemed sufficient for nav-bc3, collection closed.

Removed **58/400 pair (14,5%)**, by 9–10 to the area. Initial quotas are 67 in `harbour`, `lobart`, `market`, `onar` and 66  `port_streets`, `upper_streets`. In fact, all six areas are recorded **by 57**. Spatial balance of attempts preserved, but route diversity reduced; the same number of good examples does not follow:

| District | Recorded | Fitting |
|---|---:|---:|
| harbour | 57 | 41 |
| lobart | 57 | 47 |
| market | 57 | 39 |
| onar | 57 | 43 |
| port_streets | 57 | 50 |
| upper_streets | 57 | 33 |

Especially sparse is Upper Quarter's fit train: 33 episode vs 50 port streets. Smaller sample sizes increase the risk that nav-bc3 will generalize worse within such areas. The manifest lists all 58 of the missed pairs and stores the original pairs validation/test; they didn't end up breaking up.

## Shelf life rules

For point, object and approach, fitness means saved `success=true`; the object additionally passes the preliminary visibility/geometry qualification.  v3 Honesty – Student Entry Function – retained; the eye, memory, student policy, walking and physics did not change in this task.

**Jump: 147 successful goals of 126 transitions.** Getting to the end point is not enough. The `demo_goal_action_landing_side_v1` rule requires a planned transition, confirmed native action/dynamics, the correct side of the landing, the completion of the action without returning to the original side and the achievement of the goal.  147 Excluded from Excluded 21:

| Reason | Episodes |
|---|---:|
| `landing_side_ambiguous` | 11 |
| `completed_landing_side_not_witnessed` | 5 |
| `native_action_not_witnessed` | 3 |
| `approach_never_on_transition` | 1 |
| `returned_to_takeoff_after_landing` | 1 |

The remaining 21 episodes from 168 are not on target and are also unusable.  [`assess_episode`](../../../scripts/nav_jump_record.py) Rule, without changing the previous teacher v2.

**Follow: 53 teacher's success, 61 fitting episode.** Native success requires ≥80% of time in the 2–5 m band after first close-up. The user has separately authorized the `follow_below_gate` family with the **≥70%** threshold, full horizon, contact and live members. Therefore, eight episodes in the range were added to 53 successes 70–80%; 43 episodes did not enter train. No one’s native success was unworthy. The field of native success is kept separately; the teacher's threshold didn't go down.

## Moving objectives

In the production of the teachers v3 and v2 run further than 4 m, move a step closer to 3 m, and with the observed run, the targets run further than 3 m. V3 evaluates the movement of the target only by the history of the student's entrances. Follow the point 2,5 m to the target; the result is measured by time in the band, not by `path_timeout`.  approach target protected and not hostile, its normal wandering preserved.

Re-validation before recording - by 10 episodes each type for v3 and v2, without NAVDEMO: approach **10/10**; follow v3 **75,92%**, v2 **84,93%** time-band.  80% threshold for v3 not passed; further edits to the teacher are stopped, and the `follow_below_gate` recording is allowed by the user separately.

| Follow, saved train attempts | All right 104 | Fitting 61 |
|---|---:|---:|
| After the first contact, with | 18 133,5 | 12 952,7 |
| In the 2–5 m band, with | 13 277,8 | 11 635,8 |
| In the lane after contact | **73,2225%** | **89,8330%** |
| Episodes with target speed >250 sm | **90/104** | **58/61** |
| Time of such speed of the target, c | 6 740,1 | 4 730,1 |

Contact was in 87 from 104 attempts; 15  `follow_no_contact` ended, two episodes lost their target (`target_down`) and failed. For full post-contact set closer to 2 m - 934,3 s (5,1523%),  5 m - 3 921,4 m (21,6252%). Time fractions are aggregated weighted by duration, not by the average percentage of episodes. High proportion of eligible students is the result of selection, not a new measure of teacher quality.

The exact **team** number of the target run is not recorded: in `target-trajectory.txt` there is time, position, distance and a sign of a lane, but there is no gait, route section number and queue status AI. In horizontal displacement, speed >250 cm/s was observed in 90 episodes, summarizing in 1 748 continuous-speed. Animation and twists crush them: it's **not** 1 748 switching to running. Number of episodes and duration higher - reproducible score of running on finished tracks, without new runs.

All right 81 goal approach they remained peaceful and protected; no dead or fallen targets. Follow maintains the usual stride/running sequence through the network of paths; his target is not made invulnerable, two loss of target remained in the unfit records.

## Rejected candidate and record security

The only refusal to stage — `follow-d790094b6039c0bf`, train, `upper_streets`, seed 19102123. Start `NW_CITY_UPTOWN_HUT_04_IN`; route: `FP_STAND_VATRAS_03 → NW_CITY_UPTOWN_HUT_04_IN → FP_STAND_VATRAS_01`. Runner drop out NAVDEMO: `Runner rejected advance: navdemos moving route needs distinct connected points`.

It is in `rejected_candidates`, `training_eligible=false`, `recorded=false`, separate from the 821 episode. Diagnosis is saved in its catalogue; samples and there's no training episode. Failure to stage no longer ends the phase: candidate is missed, next ones are taken from the pool.  runner death, unknown errors, NAVDEMO and disk errors still stop work; results of parallel completed episodes remain.

Ready-made entries were accepted as authoritative: their parameters and ratings were not recalculated for new candidates.  NAVDEMO and saved hashes checked samples. For all families, both suitable and unsuitable episodes are preserved; old `nav-demos-v2`, `nav-jumps`, `nav-demos-v3` sets are unchanged.

## Checks and cleaning

- Final check of finished files on Ryzen completed without new applications `gq`Starting the game and recording episode files `nav_demos.summarize(..., validate=True)` The same test path as the `nav_demos.py check`.  **821 episode / 845 288 decisions** is tested, **2** format only, memory only **3**. SHA256  **821** files in `samples.bin.gz` matched the final summary. The check took 272,444 s
- Target Python tests of the assembler, budget, chain, validation setting, follow analysis, NAVDEMO and used assistants: **339 passed, 1 skipped**. Opt-in historical case test missed: it calls a collector with the previous limit point=400 and would have saved the final report for 342 record. Instead, an independent check of the finished files above was performed. The code of this test in the design task has not changed.
- Mac: `CMAKE_BUILD_PARALLEL_LEVEL=4 scripts/build-engine.sh`  worktree ended with **0**, `RelWithDebInfo`, collected `Gothic2Notr` (Mach-O arm64). This is just a compilation: the game and e2e did not start. Local `Jivat/build` created in this task is deleted after verification.
- Linux `RelWithDebInfo`  moving-teacher contract was tested before collection; no contract differences. Subsequent changes were related to Python collection and its continuation; there are no new engine runs when designing.
- The manifest is tested for a 821 unique episode 602 unique train links and 405 626 train solutions no ID/group intersections between validation and test of each family. Local copy and `/home/kaifaty/gothic-ai/nav-demos-v4/manifest.json` are by-byte identical: SHA256 `a612479659afb4395ab29202f860598a85d9a54693a99e0b5aab7c9dee3d0527`.

Obsolete `recordings/collection-error.json` with `Recording seed differs: point-9bebbd5128b16c95` error deleted: the code has only its record in case of error, no readers. Upper `collection-chain.json` retains historical `error/detail` first phase failure; the result is determined by `status=complete`, the last phase and the final summary, not the presence of the old error text. Phase history preserved.

On Ryzen remotely `/home/kaifaty/gothic-ai/nav-demos-v4/build` (**4,5 GiB** by `du -sh`). `recordings/*/`, `validation`, `.venv`, source sets and other folders have not changed. The report and manifest are in git; the raw data remain on Ryzen.
