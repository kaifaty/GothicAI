# Shared carrot of student and teacher — 2026-10-18

**Consistency has passed all three thresholds. The yield failed:** 143/204, a on the pairs common with v1 - 135/191 vs. 156/191, loss of 21 success at permissible 10. After the second negative test of mechanics, the work is stopped according to the rule of the problem. The student’s training and driving were not started.

## Design

[KnownRoads::updateGuidance](../../../Jivat/common/game/knownroads.cpp) keeps the rough familiar path and progress inside the episode. Polyline consists of familiar nodes, without an artificial segment from the starting posture to the first node. NPC projected into 3D; progress: Maximum of the previous and new projection. The carrot lies on **L = 600 cm** further along the length of the polyline, rather than at a distance of L from the body in a straight line. The grid doesn't count.

The path is held until the exit from the polyline **further 800 cm**; then build again from the current posture.  800 does not cause any restructuring. When `progress + L` reaches the end of a familiar path, the carrot becomes the target, `beyond_known=1`; further movement to the goal does not cause rearrangements due to the removal from the last familiar node. New goal or episode resets state. The empty path immediately conveys the lead to the goal.

[Teacher v2](../../../Jivat/common/navkeyteacher.cpp) steers to the same carrot. `NavMesh::straightWalkable` checks the ground segment: with a free segment, the purpose of steering is a carrot, otherwise a short Detour path to it is used. In the familiar way, Detour leads to the ultimate goal. Transitions are performed by the former teacher. On the ground, v2 is used deadband `max(10°, turnSpeed × 0,05 с)`; forward-leading — 28°. Action is calculated from the current state, carrot and local path, without a rescue timer or action history.  v1 teacher and `start` team saved; v2 get out `start-v2` / `--teacher-version 2`.

V2 calculates the entrance of the road and the condition of the teacher from one physical position of the legs NPC. The entry gets **factual** `Decision::hint.nextCorner`, which selected the keys, without again requesting the path for the hint.

## NAVDEMO v2

[Loader](../../../scripts/nav_demos.py) selects the diagram according to the title version and reads v1 and v2. The previous record size is **173 838 byte**, the header is 32 byte.  `learner_input()` for v2 contains a `roads` block:

- `carrot_direction`, `carrot_distance_cm` — single direction of carrots in the body system and distance to it;
- `remaining_known_cm` — remnant of the familiar polyline length from the projection;
- `goal_direction`, `goal_distance_cm` — direction and distance to the final target;
- `beyond_known` — flag goal-seeking.

Body axes: X to the right, Y up, Z forward. World posture and teacher tip remain diagnostic, `learner_input()` does not include. Eye, memory, keys, `NavPolicy` and learning code did not change.

## 1. Consistency of new records

[Numbers and method](guidance-v2.json), [script](../../../scripts/nav_guidance.py). All right **228 606 decisions from 204 episodes**, including failures, without selecting successful tracks. The formulas are the same as in [background](../2026-10-18-guidance/README.md): angle to the actual steering goal and the rule of turning with a threshold 10°. Only solutions of one episode with 100 ms.

| Metric | V2 | Requirement |
|---|---:|---:|
| Median 3D angle of carrot → steering goal | 0,000031° | ≤15° — passed |
| Rule match with `turn`, all tags | 174 368 / 228 606 = **76,2745%** | ≥75% — passed |
| Coincidence among non-zero corners | 13 951 / 16 357 = **85,2907%** | cut-off |
| Leaps of direction >90° solution-to-decision | 29 / 228 402 = **0,012697%** | <0,5% — passed |

The number of jumps is the same in 3D, horizontal projection and world direction; none of them are in the last 5 m to the target. Consistency is not absolute: angle >45° stays 14,3645% decisions >90° - on 8,0173%. This is a measured discrepancy residue, not proof that the local bypass will already learn from the eye. Old 79,12° / 28,31% obtained on the training section of the former housing; the sample is wider, but the formulas are retained.

## 2. Reachability

Same [204 pair](../2026-10-16-navmesh/raw/pairs.jsonl), Malet, seed 7, walking, fresh world for each couple, limit **240 with**. Used the same save picture as the old examples: SHA-256 `c2852f4c009f23225e1c9c70f564ca36b4c12e8220736d1c72a1dbfce8d3372f`. Old records were not re-recorded; v1 below is historical metadata, no v1 rerun was recorded.

Time – **median of all outcomes**, including those that have ended. [Full results](summary.json) they also contain medians of successful races and each pair.

| Place | V1, succession | V1, with | V2, succession | V2, with |
|---|---:|---:|---:|---:|
| Market | 27/34 | 79,317 | 20/34 | 177,883 |
| harbor | 28/34 | 73,734 | 30/34 | 78,583 |
| nahar | 29/34 | 48,133 | 29/34 | 45,334 |
| Lobart | 30/34 | 44,117 | 29/34 | 48,784 |
| Port streets | 29/34 | 69,167 | 18/34 | 99,767 |
| Upper quarter | 13/21 | 198,933 | 17/34 | 191,617 |
| All available records | **156/191** | **64,867** | **143/204** | **69,817** |
| Only Total 191 pairs | **156/191** | **64,867** | **135/191** | **68,967** |

On the common pairs of the Upper Quarter, v2 has **9/21**, the median of 240 s;  13 pairs have been successful in 8. Even without the sample alignment, 143 success is less than acceptable 146. Median time of successful general runs only: v1 51,617 s, v2 49,033 s; all successes of v2 — 48,867 s

61 failure: 51 `body_blocked`, 3 `no_path:disconnected`, 5 `path_timeout`, 2 `actor_down`. These are the diagnostic outcomes of the test bench, the undetermined cause of each stop.

After a complete negative run, one edit of conventional ground control was checked: standard rotation accuracy 4,5°/9and moving forward only within 10°with the preservation of air operations and transitions.  **1, 8, 136, 139** pairs: v1 **4/4**, first v2 **0/4**, after editing again **0/4**, each 240 c1 finished `path_timeout`others — `body_blocked`. The correction did not restore these passages and was canceled. The second negative result stopped further changes in mechanics; the final code corresponds to the full hull above. Raw control records left in the `~/gothic-ai/nav-carrot/precision-probe/`.

## Four pairs above

Green dotted: familiar paths, including rearrangements, orange dots, once per second, blue, teacher's actual trajectory. The scale of X/Z is the same.  **3, 34, 102, 138** pairs are automatically selected from full moving episodes with at least three familiar nodes, if possible from different locations. These are illustrations of the device, not a sample for metrics.

![The Familiar Path, Carrots and the Teacher's Path in Four Pairs](trajectories.png)

## Data and verification

Body on Ryzen: **`/home/kaifaty/gothic-ai/nav-demos-v2/`**. [Result `check`](dataset-check.json): NAVDEMO v2, **204 episode, 228 606 decisions, validated=true**, half-episode 0. Episode files - **3 894 519 358 byte (3,895 GB)**, among `samples.bin.gz` — 3 790 377 839 byte; unpacked records – 39 740 416 356 byte. The entire directory with the assembler’s working files is 3 916 565 458 byte. All 212 967 solutions with forward movement – walking; there are no live jump/climb tags in the body.

On Ryzen through `gq`:

- assembled **Gothic2Notr and gothic-body-runner**;
- passed **check-navigation-roads, check-navkeyteacher, check-navmesh**; A contract without assets covers monotonous projection, target transfer, care >8 m, the exact boundary 8 m, start off the road, empty path and different floors;
- **32 test** `scripts/tests/test_nav_demos.py`  `scripts/tests/test_nav_guidance.py` passed 0,42 s;
- `nav_demos.py check` the entire body - exit 0, 67,431 s; `nav_guidance.py` — exit 0, 57,262 s, RSS 79,461 MiB;
- fee - `batch` class, four pairs, 2 stream / 3 GB; analysis — `quick`. The disc was checked before collection.

On Mac at the end completed **compilation Gothic2Notr**, exit 0. Full pytest, e2e, training and riding of the student did not start. Own Ryzen-daddy `nav-carrot/build/` deleted after work, data left behind. The old `nav-demos/` hasn't changed.

Collector: `scripts/nav-demos-batch.sh collect --teacher-version 2 --batch-size 4 --limit-ms 240000` with absolute `--runner`, `--assets`, `--save`, `--cache`, `--output`. Analysis within the permitted `gq quick`:

```sh
python3 -I scripts/nav_demos.py check /home/kaifaty/gothic-ai/nav-demos-v2
python3 -I scripts/nav_guidance.py --source /home/kaifaty/gothic-ai/nav-demos-v2 --output /home/kaifaty/gothic-ai/nav-carrot/guidance-v2.json --no-lock --pause-seconds 0
python3 -I scripts/nav_carrot_report.py --source /home/kaifaty/gothic-ai/nav-demos-v2 --output /home/kaifaty/gothic-ai/nav-carrot/report --baseline /home/kaifaty/gothic-ai/nav-demos/episodes
```

 5 is still open in terms of availability. The overall visible landmark is implemented and measured; the threshold of loss of no more than ten pairs is reached.
