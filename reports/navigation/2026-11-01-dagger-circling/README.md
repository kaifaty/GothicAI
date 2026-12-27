# Offline spinning DAgger4 r1 — 2026-11-01

DAgger it contains fewer forward: **47,82%** against **71,91% / 76,94%** in v4/v5and more turn_only: **13,81%** against **10,06% / 7,11%**. In this case, the neighboring opposite turns are found **less**: **6,74%** vs **13,68% / 11,43%**. Takeover `heading`  forward in **88,83%**, turn_only in **3,42%**.

At the fixed below criterion of proximity of inputs found **153909 pair** with opposite turns; participate **41069/568845 decision-making (7,22%)**. These solutions are on average closer to the teacher’s two-second path and less likely to have recorded stall than others. In a live stranger run, the target in the input is retained, but after 30 s r1 often chooses the absence of forward and the turn away from the target, including those with higher probabilities 0,997. The causal relationship of these actions with the found pairs of labels offline analysis does not establish.

## Data and definitions

Only the finished data on Mac via `/Volumes/shared/gothic-ai` (same NASwhat `/mnt/shared/gothic-ai` on Ryzen). New gq applications, games, learning and policy withdrawals: **0**.

- v4: `/mnt/shared/gothic-ai/archive/nav-demos-v4-20261029`, flatly `splits.train` — **602 episode/ 405626 decisions**.
- v5: **700 / 405599**, exactly `splits.train`  `/mnt/shared/gothic-ai/nav-demos-v5/manifest.json`. Learning read a XZ copy `/mnt/shared/gothic-ai/nav-lean-data/corpus-v5`. Analysis takes joint labels and order from the original `actions.txt`; additionally checks for all 700 XZ episodes the original SHA from metadata, the number of solutions and histogram forward/strafe/turn/walk.
- DAgger: `/mnt/shared/gothic-ai/nav-dagger4/round1/phase-{1…6}/dagger`, **600 / 568845**. Tags - `keys` from NAVDEMO; control and takeover — `samples.jsonl`, connection by exact `time_ms`. The result is checked with `control-metrics.json`; playlist — `round1-train.jsonl`.
- Live recordings: `/mnt/shared/gothic-ai/nav-live/dagger4-r1/{dagger4-r1,HD}/10-local-stranger/seed-18102029` and `05-wall-pocket/seed-18102027`. Wall seed selected from unsuccessful r1 runs; HD same seed came.

 v4/v5 `executePolicy()` returns `sample.keys`: `actions.txt[:decisions]` matches tags; last stop without NAVDEMO is excluded.  DAgger `keys` is always **teacher-mark**, including steps under the control of the learner; `previous_keys` — real-time. Therefore, the tables below are not a distribution of executed DAgger actions. See also. [`navdemos.cpp`](../../../Jivat/common/navdemos.cpp), `executePolicy`, `mixTeacher`, `finish`.

Shares are considered by decision, without averaging the proportions of episodes. `forward`: forward>0; `turn_only`: forward=strafe=0 and turn≠0; `walk`:  walk flag itself, including stops; `idle`: forward=strafe=turn=jump=climb=0, walk disregarded. These are overlapping signs. `turn_only` exclude jump/climb. Change of sign - strictly turn(t)·turn(t+100 ms)<0; cross-country turn=0 not counted. In a subgroup, both neighboring labels must belong to the subgroup: removing someone else's lines does not create new neighbors. The gaps between episodes are excluded.

## 1. Label distribution

All the shares in the table are percentages. "Changes/pairs" also give the denominator for the frequency. V4/v5 teacher-led; subgroups of students and takeover are not available for them. The comparison of the buildings is not paired: it includes differences in the composition of families and visited states.

| Source/Who is in charge / takeover | Decisions | forward | turn_only | walk | idle | Changes/Next Couples | Shifts, % |
|---|---:|---:|---:|---:|---:|---:|---:|
| v4 / teacher | 405626 | 71,91 | 10,06 | 76,53 | 12,22 | 55414/405024 | 13,68 |
| v5 / teacher | 405599 | 76,94 | 7,11 | 77,25 | 10,12 | 46296/404899 | 11,43 |
| DAgger / everything | 568845 | 47,82 | 13,81 | 60,19 | 14,45 | 38297/568245 | 6,74 |
| DAgger / teacher | 188259 | 41,42 | 11,85 | 70,70 | 21,71 | 9170/145037 | 6,32 |
| DAgger / student | 380586 | 50,99 | 14,77 | 54,99 | 10,86 | 22256/336980 | 6,60 |
| teacher / beta | 42774 | 51,01 | 14,66 | 55,16 | 10,78 | 366/4540 | 8,06 |
| teacher / stall | 47035 | 19,79 | 2,60 | 86,50 | 39,02 | 1309/46348 | 2,82 |
| teacher / memory_danger | 70349 | 31,12 | 19,69 | 68,46 | 23,37 | 5430/65342 | 8,31 |
| teacher / heading | 28101 | 88,83 | 3,42 | 73,51 | 5,24 | 1940/27469 | 7,06 |

If you leave in the denominator only neighboring pairs, where both turn are non-zero, the changes are **61,31% v4, 56,54% v5, 17,09% DAgger**;  DAgger under a teacher **29,26%**, under a student **14,37%**. Common frequency differences DAgger−v4: **−6,94 p.**, DAgger−v5: **−4,69 p.**

`takeover` denotes the reason for the retention of control, not necessarily the current condition `trigger`. Priority of triggers in code: stall → memory_danger → heading; retention - 1 s, outside it — beta.  1 phase is the **27589/28101 (98,18%)** solution with cause heading. It's got old rapids: the teacher **63660/102845 (61,90%)**; phased 2–6 — **124599/466000 (26,74%)**. The phases are not combined as one immutable collection regime.

**433 DART-decision** — 0,076% all collection, 0,230% teacher management. DART outraged forward/strafe/turn/walk; the corrective tags saved are not disturbed.  DART commands are not counted as tag noise.

## 2. Opposite marks at close entrances

The criterion is set before calculation: all unordered **single-episode** pairs, without time limit and sampling; turn have opposite nonzero signs. The angle between three-dimensional unit directions of the target ≤5°, the distance difference to the target ≤50 cm. Central 8×8 m near cards (32×32 source cells by 25 cm), seven probability channels averaged by 8×8 blocks to the 4×4 grid: the average absolute difference of all 112 values ≤0,02, the maximum ≤0,10.

Got it **153909 pair**. The following table shows unique solutions that have at least one such partner. The partner may be under other management or takeover; subgroups in the table are determined by the decision itself.

| Subgroup | Decisions with the opposite partner / everything | Share, % |
|---|---:|---:|
| All right | 41069/568845 | 7,22 |
| Master's running | 12210/188259 | 6,49 |
| Managing the student | 28859/380586 | 7,58 |
| beta | 3133/42774 | 7,32 |
| stall | 839/47035 | 1,78 |
| memory_danger | 6901/70349 | 9,81 |
| heading | 1337/28101 | 4,76 |

Distance measured to **teacher's path two seconds ago**: last plan with time ≤t−2000 ms Translated from Body to World; minimum horizontal distance to its segments. Before the current plan, the distance would be zero in construction – it starts at the body. This is the distance, not the recorded `teacher_path_progress_cm` (that is the change in the arc coordinate). For v2 jump the full corridor is not recorded **52540 decision-making** they are excluded from this metric, as are the first ones 2 s v3-episodes.

| Sign | With the opposite partner | Others |
|---|---:|---:|
| Decisions | 41069 | 527776 |
| Average horizontal angle module to the target | 66,03° | 56,00° |
| Average distance to frozen track | 0,67 m (n=33118) | 0,80 m (n=473227) |
| Recorded stall=true | 228/32866 (0,69%) | 33738/433134 (7,79%) |
| Displacement <30 sm 2 s | 5004/40713 (12,29%) | 106162/516343 (20,56%) |

 stall flag is only available in 2–6: **466000/568845** phases; in the 1 phase is not available for **102845**. The last line is a separate geometric feature available after the first line 2 s; it does not require a movement command and is not suppressed in the follow band, so it does not replace the real one stall.

These are opposite marks in **approximately similar current inputs**, not proof of a complete state contradiction. Couples between different episodes were not sought.  far map, height, rays, speed and history were not compared; averaging can hide local map differences. The teacher has internal stuck/recovery counters and target movement state ([`navmemoryteacher.cpp`](../../../Jivat/common/navmemoryteacher.cpp)); they're not the criteria. The student also has a recurrent history.

## 3. Goal in Entry and Actions of the Living r1/HD

 roads scalar vector is not stored in `live-observations.bin.gz`: maps and rays are there. The direction and distance are reconstructed from `goal_cm−position_cm` and `yaw_deg` by the same conversion  `navdemos.cpp`: x to the right, y up, z to the front; normalization at full 3D distance. The entrance of the distance clip(cm/1000,0,50) not meters. The direction takes vector[2146:2149], distance [2149] with 238 rays. All restored destinations are non-zero; distance nowhere reaches the cutoff 50.

The angle is atan2(x,z). "Turning away from purpose" means turnangle>0 with |angle|>10°. This is a geometric check of the team, not an assessment of the correctness of the obstacle bypass. Effective forward require strafe=0: in the engine strafe priority before forward.

| Place, model, seed | Decisions/time, with/coming | Distance: First → Last, m | forward, % | Effective forward, % | turn_only, % | walk, % | idle, % |
|---|---:|---:|---:|---:|---:|---:|---:|
| stranger, r1, 18102029 | 1800 / 180,00 / no | 40,67 → 26,17 | 35,06 | 24,22 | 29,22 | 71,72 | 1,56 |
| stranger, HD, 18102029 | 166 / 16,57 / yes | 40,67 → 1,14 | 90,36 | 89,76 | 3,61 | 12,05 | 2,41 |
| wall-pocket, r1, 18102027 | 900 / 90,00 / no | 24,38 → 25,91 | 34,22 | 16,78 | 13,22 | 93,33 | 5,78 |
| wall-pocket, HD, 18102027 | 284 / 28,37 / yes | 24,38 → 1,18 | 85,21 | 82,75 | 7,75 | 43,31 | 1,06 |

Same sector of the objective ±30°; forward teachers here are their **same trajectory** mark, not their path forecast HD:

| Run | Goal in ±30°, solutions | forward r1/HD, % | forward teacher, % | Turning away from the goal, % |
|---|---:|---:|---:|---:|
| stranger, r1 | 737 | 35,55 | 77,88 | 29,85 |
| stranger, HD | 96 | 86,46 | 87,50 | 13,54 |
| wall-pocket, r1 | 162 | 53,09 | 39,51 | 28,40 |
| wall-pocket, HD | 86 | 88,37 | 87,21 | 9,30 |

**Stranger:** the first 16,6 with r1 gives forward **90,96%** and turn_only **3,61%**, but walk **76,51%**; distance **40,67 up to 29,32 m**. HD  16,567 with **1,14 m**, walk for the entire run **12,05%**. After 30 with r1: **1500 decision-making**, target to **25,17–33,57 m** (distance input **2,517–3,357**), forward **29,93%**, effective forward **17,80%**, turn_only **32,93%**. In the ±30° — **574** sector, solutions are: forward **143/574 (24,91%)**, teacher tag **426/574 (74,22%)**, turn away from goal **183/574 (31,88%)**.  forward is zero in **71,80%** late decisions mean P(forward=+1) — **29,14%**: lack of progress is present in the distribution of actions.

**Wall-pocket:** r1  90 c stays on **20,63–26,19 m** from the target ( **2,063–2,619** input), maximum distance from the start **5,22 m**; HD the same seed comes to the **28,367 with**. After 30 with r1, the goal is ±30° in **120** solutions forward **55,83%**, a turn away from target **30,00%**. But for all of it r1- run-through teacher's tag requires forward only **39,51%** from 162 decisions ±30°; the simple conclusion "teacher would go straight" for this place is not supported by the data.

In stranger, the maximum removal of r1 from start is **19,25 m**: the record is not 180 seconds of complete immobility. Raw yaw across JSON: r1 stranger **−90,84…323,16°**, wall **5,93…527,93°** (without causing [0;360)).

Binary observations are compared with decisions on `decision_index` and time **450 / 42** staff stranger r1/HD and **225 / 71** wall r1/HD. All **3150** actions coincided with `actions.txt`. On the direction to the target, near cells were selected at distances 50,100,…,300 cm, to the very target. Proportion of cells with free≥128/255: stranger r1 **88,93% (2700 cellulose)**, HD **84,27% (248)**; wall r1 **89,93% (1350)**, HD **89,62% (424)**. Probabilistic channels are independent; such a sample does not prove the visibility of the whole target or the free passage to it.

## 4. Share of DAgger and weight of tags

| Volume | Decisions/Amount of Base Weights | Share |
|---|---:|---:|
| v4 | 405626 | 29,39% case |
| v5 | 405599 | 29,39% case |
| DAgger | 568845 | 41,22% case |
| Totally | 1380070 | 100% |
| DAgger, teacher | 188259 × 0,5 = 94129,5 | 33,09% raw solutions DAgger |
| DAgger, student | 380586 × 1 = 380586 | 66,91% raw solutions DAgger |
| DAgger base-weight | 474715,5 | 36,92% base weights of the entire body |

 DAgger **78538/568845 (13,81%)** tags turn_only: under a teacher **22307/188259 (11,85%)**, under a student **56231/380586 (14,77%)**. After the base 0,5 multiplier, it is **67384,5/474715,5 (14,19%)** weight DAgger. Raw DAgger-turn_only make up **5,69%** whole-body.

It's the volume of the case, not the number of uses per era. `history.json` the actual selection of the decision after the restriction DAgger≤50% in each segment 20 epoch **5817767 DAgger / 22061434 everything (26,37%)**, the range of shares by era **25,36–27,70%**. In the last era **309070/(309070+811467) = 27,58%**. The proportion of turn_only above is related to the total DAgger body; `source_decisions` does not contain a separate counter of these labels among the selected solutions.

0,5 — base weight DAgger under the teacher, 1 under the student and for v4/v5 ([`nav_bc_data.py`](../../../scripts/nav_bc_data.py), `encode_episode`). The final loss additionally contains the balance of families, class/head weights and other standard multipliers ([`nav_bc_train.py`](../../../scripts/nav_bc_train.py)). In the 20 era, the multipliers of the families are object **1,3181097200**, follow **1,0008552681**, and others **1**.  36,92% is the share before selection and balance, not the share of the total loss.

## Three case examples

Marking order: `[forward, strafe, turn, walk, jump, climb]`. Objective vector — `[right, up, forward]`.

1. **DAgger, phase-1/approach/approach-014106904906e553/seed-23102027, 3,3 and 3,5 s.** Both steps are performed by the teacher with takeover=heading. Target inputs `[0,34272; 0,24236; 0,90764]`, **11,7966 m**, and `[0,36418; 0,24808; 0,89768]`, **11,5373 m**. Difference of **1,394°** directions, distances **25,926 cm**; MAE averaged near-cards **0,011535**maximum **0,062806**. Tags **`[1,0,+1,0,0,0]` → `[0,+1,−1,0,0,0]`**. Distances to the frozen path **77,85 → 1,09 cm**; stall not recorded in this phase. It's also a change of traffic mode, not just a turnaround sign.

2. **r1 stranger, seed 18102029, 99,6 s.**  `[-0,238243; -0,005223; 0,971191]`, **30,0016 m**, **−13,783°** angle, distance input **3,00016**. Speed **0 sm**. r1: **`[0,0,−1,1,0,0]`**, teacher: **`[1,0,0,1,0,0]`**. **P(forward=0)=0,997691**, **P(turn=−1)=0,999348**. For a negative angle turn=−1 increases the directional error module: a turn is selected from the target.

3. **r1 wall-pocket, seed 18102027, 60,0 s.**  `[-0,514603; 0,001605; 0,857427]`, **24,6073 m**, **−30,971°** angle, distance input **2,46073**. r1: **`[0,+1,0,1,0,0]`**, teacher: **`[1,0,+1,1,0,0]`**; speed **177,46 sm**. U r1 **P(forward=0)=0,627992**, **P(strafe=+1)=0,616428**. The target stays in front of the left, the sideways movement to the right is performed.

## Reproduction and verification

[`scripts/nav_dagger_circling.py`](../../../scripts/nav_dagger_circling.py)  JSON is issued with counters, denominators, matching pairs and four live tracks. Input files are opened only for reading.

```sh
uv run --with numpy --with pillow python scripts/nav_dagger_circling.py \
  --shared-root /Volumes/shared/gothic-ai > /tmp/nav-circling.json
uv run --with numpy --with pytest python -m pytest scripts/tests/test_nav_bc_data.py -q
```

A synthetic example is added to the existing `test_nav_bc_data.py`: opposite marks at close entry, cutting off another map/distance, control neighborhood and distance to the segment. **32 test-passed**.  DAgger 's complete pass tested **600 episodes / 568845 tags**, no phase skip; time and final time intervals — **0**.
