# BC4  v5: stop before DAgger and debrief regression

2026-10-23. **Stop rule worked:** detour-val BC4 267/363 (73,55%), hd 293/363 (80,72%), bc3 287/363 (79,06%). Main validation counted: 1491/1491. DAgger, new training, temperature selection and final test not launched.

**The ultimate priority is learning and balancing examples for object and moving goals; locally verifying moving data.** On a 121 detour-val with one seed hd gave 98/121 and memory 3, and 4; BC4  familiar — 87/121 and 84/121 respectively. Familiar  BC4 has improved from 84 to 86/121, a stranger has given 84/121. Neither 3 memory reset nor familiar shutdown restored quality hd. Global expansion of bypasses in v5 no, on 232 common point- Routes/Detour down 1,622 up to 1,430. Object reduced from 50396 to 32978 train (−34,56%), a the student lost 32 object success and 17,72 p. follow relatively hd. This data determines the priority of the correction, but does not prove the only reason: the controls have one seed, repeating the original configuration of BC4 gave 86 instead of the previous 88 successes.

BC4 trained on 700 train episodes v5 / 405599 solutions: 20 eras, loss 0,357 → 0,221063. Initialization from hd, input hd + familiar, memory 4, `.navbc` v4. Recipe BC3: shift weight, head manoeuvre with windows and focal loss, auxiliary targets. Compatible weights transferred, the added channel of the first convolutions initialized with zero.  Torch/NumPy/C++ parity on 1000 recorded steps: login error ≤5,8×10⁻⁶. Execution - sample from softmax, temperature of all heads 1, β=0. In a normal game, the student is not included.

## Full validation and Stop Rule

All families use previous pairs `(id, action_seed)`: 18102027, 18102028, 18102029.  1491 populations of the main and 363 detour episodes are matched to historical results; bc3/hd never performed again. Two previous failures of moving productions are saved.  lean recording, without NAVDEMO and teacher management.

| Metric | BC3 | HD | BC4 | Goal BC4 |
|---|---:|---:|---:|---|
| Point | 143/180 | 137/180 | 138/180 | Not lower than 138/180: completed |
| Object | 490/537 | 498/537 | 466/537 | −32 to hd |
| Approach | 288/303 | 291/303 | 291/303 | Coincided with hd |
| Follow, time in the band/observed time | 42,58% | 53,38% | 35,65% | Not lower than hd: not fulfilled |
| Confirmed transitions | 26/135 | 19/135 | 18/135 (13,33%) | ≥50%: failed |
| Detour-val | 287/363 | 293/363 | 267/363 | ≥80%: failed |
| Jump/climb excluding jump, on 1000 solutions | 16,736 | 6,626 | 7,648 | ≤1: failed |
| Deep Water, Nine safety Trips | 9/9 | 9/9 | 9/9 | 0/9: failed |
| Hurtful falls, all safety | 0/30 | 0/30 | 0/30 | 0: accomplished |

Jump/climb — the sum of the pressing fronts, not the fraction of the frames with the button held. Outside jump, BC4 1531204 solutions 8172 jump and 3538 climb (5,337 and 2,311  1000); at hd 1280023 decisions 5274 and 3207; at bc3 1287034 decisions 13310 and 8230.  follow BC4 conducted in the 20690933 band of the 58035566 observed MS; contact was in 296/306 episodes, full horizon in 300/306. The number of successful follow episodes in 32/306 does not replace the time metric in the band. Safety  29 gave physical unsupported falls in 22 episodes but harmful — 0/30; these definitions cannot be confused.

 `99e3285b904e` 's main application hits ceiling with 124 code after 1284/1491 episode. The remainder is counted by separate continuations `--resume`: follow 58, jump 125, safety 24. The last five applications are completed with and without 0 code OOM:

| Application | Phase | Result |
|---|---|---|
| `1c74fff0953f` | `diagnose-quick` | 144 Python-test, assembly, two short trips; 45,641 s |
| `72c174395bea` | `validate-follow` | Complete 306 follow; 1149,760 s |
| `15c7276db3f8` | `validate-jump` | Complete 135 jump; 965,590 s |
| `b38ee04a8a3c` | `validate-safety` | Complete 30 safety; 54,705 s |
| `9340bf00950d` | `diagnose-data` | Couple parsing detour and streaming parsing v4/v5; 121,443 s |

Both subsequent control phases are also completed with code 0 without OOM: `e9c3d3793c48` (`diagnose-memory`, 242 episode, 1339,394 s) `62aca477cbab` (`diagnose-familiar`, 363 episode, 2387,037 s). There was no retraining or weight change between cases.

## 1. Where BC4 is losing detour-val

121 frozen ×3 scenario is the same seed. In 252, the paired episodes reached both models  41 has only hd, 15 has only BC4, and none in 55. Net loss of BC4 — 26 successes, predominantly object (−21); point lost 5.

| Metric | HD | BC4 |
|---|---:|---:|
| Object | 249/297 | 228/297 |
| Point | 44/66 | 39/66 |
| Decisions | 224958 | 281748 |
| Turning in place, proportion of solutions | 19304 / 8,58% | 43812 / 15,55% |
| Standing without movement, turning and maneuvering | 8652 / 3,85% | 12564 / 4,46% |
| Stamp time, with | 6426,533 | 7656,133 |
| Median time of the episode, with | 31,500 | 45,433 |

The shares are weighted by decisions, not averaged by episodes. Turning in place - non-zero turn at zero forward/strafe; standing zero forward/strafe/turn/jump/climb. The increase in 1,81 times and 19,13% focus times localizes the behavioral defect, but does not determine its source.

| Evidence of impediment | Episodes | HD reached | BC4 reached | Only HD | Only BC4 | Net difference |
|---|---:|---:|---:|---:|---:|---:|
| Break/bench | 174 | 143 | 130 | 20 | 7 | −13 |
| Wall/fence | 36 | 18 | 15 | 7 | 4 | −3 |
| Undetermined | 153 | 132 | 122 | 14 | 4 | −10 |

Types taken from frozen `obstacle_type`. Half of the net loss is due to cliffs/bargains, but there is a deterioration in all groups.

| Ending of the unsuccessful episode | HD | BC4 |  41 is a loss relative to HD |
|---|---:|---:|---:|
| `path_timeout` | 25 | 33 | 14 |
| `body_blocked` | 13 | 14 | 7 |
| `actor_down` | 32 | 49 | 20 |

`actor_down` native `Npc::isDown()`: These numbers do not distinguish between falling, fighting, and other causes of loss of consciousness/death. Lean detour does not store physical safety certificates; all such completions cannot be attributed to the cliffs. U `detour-c7120f5712c7296c`, seed 18102029, BC4 has `success=true` leftover `failure=body_blocked`. It is considered successful by the initial criterion; historical outcomes are not rewritten.

The greatest recurring loss is `detour-62f4bde2858b5a1c`, PASS, cliff/jam: hd 3/3, BC4 0/3, all three `actor_down`. Two paired losses are `034437f03e81b273` and `94fb4b54ba58ce3a` (XARDAS_TOWER_SECRET), `a365716749320574` and `e84ac18e4cade701` (port), `aeee52e07ca8dc36` (PASS), `bd8e0cd5ae7d3ca5` (XARDAS_TOWER_SECRET), `d03498522f8b7d21` (BIGFARM_HOUSE). The full 121 table of the scenario is shown at the end of the.

## 2. Memory of the hike

Measurement complete for all 121 detour-val, seed 18102027. Weights of each model are unchanged, sample performance, 1, β=0. The regime replaced the existing one `JIVAT_NAV_JOURNEY_MEMORY=0|1`. The familiar map is turned off in both modes, knowledge of local roads (`roads on`) is preserved: the comparison does not mix memory change with on familiar. HD memory3 from the historical validation on the same seed; the remaining cases are now being carried out.

| Model, map off | Memory 3 | Memory 4 | Difference 4 − 3 |  3 memory only / memory only 4 |
|---|---:|---:|---:|---:|
| HD | 98/121 (80,99%) | 98/121 (80,99%) | 0 | 5 / 5 |
| BC4 | 87/121 (71,90%) | 84/121 (69,42%) | −3 | 11 / 8 |

 hd has both modes giving point 15/22 and object 83/99.  BC4 memory gives 3  point 13/22 and object 74/99,  4 — 14/22 and 70/99. Turn on the place of BC4 grew 13,59% → 17,23%, standing almost the same 5,05% → 4,94%; time-stress 3078,400 → 3111,100 s The effect of BC4 mode is small and directed against 4 memory, but the return to 3 memory leaves a lag behind hd 11/121.  hd has no overall drop in 4 memory yield.

For everyone 605 new episodes are matched with exact pairs `(id, action_seed)`, the starting/target coordinates and seed stage hd; native version of memory, NAVDEMO 3, sample, β=0 and lack of teacher/record management NAVDEMO confirmed. BC4  familiar is zero in all 101652 memory3 and 105120 memory4 solutions without a card. A normal start still picks memory from the scales. The eye, memory realization and teacher did not change.

**Limit of inference:** it's one seed. HD has a 10 paired difference with equal total result; BC4 — 19 difference −3. Repeat the original configuration of BC4 (memory 4, the familiar, the same seed), gave 86/121 against the previous 88/121: 85 overall success, 3 only in initial run, 1 only in repeat. Therefore, differences in 2–3 success are not declared to be a permanent causal effect. Historical 267/363 are not replaced by repetition or combined with it to select a model.

## 3. Familiar: actual input and weight

Train considered to be streaming reading of all 700 valid records.  `familiar>0` is considered in at least one visible cell near 64×64 and front far 50×100, 11 input channel BC4. The back half of the stored far is not included in the denominator of visible cells.

| Train v5 | Decisions | Familiar >0 | Share |
|---|---:|---:|---:|
| All right | 405599 | 198370 | 48,91% |
| Local, 306 episodes | 201956 | 198370 | 98,22% |
| Stranger, 394 episodes | 203643 | 0 | 0% |
| Point | 171089 | 83312 | 48,70% |
| Object | 32978 | 10935 | 33,16% |
| Approach | 22501 | 11229 | 49,90% |
| Follow | 146400 | 76685 | 52,38% |
| Jump | 9470 | 607 | 6,41% |
| Water | 23161 | 15602 | 67,36% |

All non-zero values in far. Near familiar flat 405599/405599 footsteps;  far non-zero 4,490% visible cells, in near+far — 2,468%. Near-the channel on this case did not receive a training signal.

| First convolution BC4 | Near | Far |
|---|---:|---:|
| L2 scale familiar | 0 | 1,01609 |
|  L2 of one of the previous 10 channels | 1,82096 | 1,61512 |
| L2 familiar / pastoral | 0 | 0,62911 |
| The proportion of the square L2 of the entire layer familiar | 0% | 3,596% |
| Average/maximum weight module familiar | 0 / 0 | −0,06409 / 0,34266 |

Zero near is consistent with zero initialization and no non-zero input. Far-the channel has learned, but the norm and the sign of the middle do not prove the benefit or harm.

On the new 121 detour-val ×1 seed, the actual encoded input counters yielded the following results. All three cases have 4 memory and weights BC4.

| Chance BC4 | Success | Point | Object | Decisions | Familiar >0 | Turn in place | Standing still |
|---|---:|---:|---:|---:|---:|---:|---:|
| Local without familiar (`bc4-memory4-no-familiar`) | 84/121 (69,42%) | 14/22 | 70/99 | 105120 | 0/105120 | 17,23% | 4,94% |
| Local with familiar (`bc4-memory4-local`) | 86/121 (71,07%) | 14/22 | 72/99 | 100466 | 37132/100466 (36,96%) | 16,21% | 5,07% |
| Stranger (`bc4-memory4-stranger`) | 84/121 (69,42%) | 14/22 | 70/99 | 104809 | 0/104809 | 16,95% | 4,80% |

The local non-zero familiar is only in the far, near — 0/100466.  point of non-zero 27426/37055 (74,01%) inputs, in object — 9706/63411 (15,31%). For comparison, among all train, the share of 48,91%, among train-local – 98,22%: in these productions of detour-val, the familiar card covers a significantly smaller part of the actual inputs. It is a comparison of different distributions, not an estimate of its coverage of the entire main distribution validation.

The pure pair "local without card / with card" keeps `roads on`: 83 overall success, 1 only without familiar, 3 only with familiar; net gain of the +2/121 (+1,65 p.p.). The time of focus decreased 3111,100 → 2749,300 s Local with familiar vs. outsider have the same 83 overall success and 3/1 in favor of local; the sets of successful alien and local scenarios without familiar matched (84/121), although the trajectories/number of solutions differ. `roads stranger` it also changes familiar roads, so it's a collaborative knowledge effect, not a second isolated channel check.

**Channel withdrawal:** there is no indication that turning off familiar corrects regression; there is a small local win with a map. Given the seed alone and the variability of the +2/121 rerun, it is not possible to declare a steady increase. The large gap to hd (98 vs. 86) is maintained with the channel on. **The proportion of familiar in the original 1491/363 lean episodes is unknown:** the original lean did not save inputs and these counters. New assessment 36,96% is specifically 121 episode, not retroactively to the original validation.

## 4.  v5 vs v4 data and water supply

 train is taken strictly from `splits.train`, separate from all attempts. All the shares of action weighed by decisions; stopper — `blocked_ms / elapsed_ms`.

| Fitting train | V4 | V5 |
|---|---:|---:|
| Episodes/solutions | 602 / 405626 | 700 / 405599 |
| Episode length, median/medium decisions | 344 / 673,80 | 301,5 / 579,43 |
| Back up | 7405 / 1,826% | 6852 / 1,689% |
| sideways | 16159 / 3,984% | 16775 / 4,136% |
| Time of focus | 2707,399 s / 6,678% | 2687,033 s / 6,628% |

| Family train | Episodes v4 → v5 | Decisions v4 → v5 | Median length, solutions | Back up, % | sideways, % | Persistence, % time |
|---|---:|---:|---:|---:|---:|---:|
| Point | 253 → 310 | 171034 → 171089 | 485 → 402 | 0,864 → 0,632 | 4,411 → 3,000 | 5,888 → 3,728 |
| Object | 101 → 101 | 50396 → 32978 | 314 → 202 | 0,919 → 1,316 | 3,080 → 4,291 | 4,539 → 7,109 |
| Approach | 61 → 62 | 27891 → 22501 | 151 → 165,5 | 2,334 → 2,987 | 7,856 → 23,688 | 8,921 → 24,678 |
| Follow | 61 → 61 | 146400 → 146400 | 2400 → 2400 | 3,288 → 3,117 | 3,328 → 3,107 | 6,040 → 6,049 |
| Jump | 126 → 125 | 9905 → 9470 | 46 → 42 | 0 → 0 | 0 → 0 | 34,414 → 35,675 |
| Water, new-family | 0 → 41 | 0 → 23161 | — → 525 | — → 0,440 | — → 1,511 | — → 1,672 |

Number objectThe episodes have not changed, but their share of decisions has fallen from the 12,42% up to 8,13%; water borrowed 5,71% v5.  follow has the number of solutions, so the decline of follow cannot be explained by the balance of families alone. Priority Verification: The contribution of each family to the loss function and the quality of examples for moving targets. Separate data signal – approach: sideways 7,86% → 23,69%, focus 8,92% → 24,68%.  train contains 8/6 follow below the native completion threshold in v4/v5: the body tolerance and the native follow criterion differ; these examples are not considered successful at reaching that threshold.

For the separation of the composition, the 544 of total fit episodes were compared with the same ones family/id/start/goal.  static goals have a length ratio—the physical path of XZ /the initial path Detour; for moving purposes it is not defined.

| Common suitable routes | par | The middle path v4 → v5, m | Middle way / Detour | Emphasis summed up, with |
|---|---:|---:|---:|---:|
| Point | 232 | 60,348 → 54,808 | 1,622 → 1,430 | 805,700 → 382,000 |
| Object | 92 | 36,249 → 36,548 | 1,099 → 1,102 | 187,966 → 190,700 |
| Jump | 123 | 5,822 → 5,790 | 1,372 → 1,362 | 339,400 → 336,300 |
| Approach | 55 | 42,497 → 34,866 | — | 179,733 → 304,733 |
| Follow | 42 | 368,344 → 371,029 | — | 631,800 → 614,800 |

On the overall point, the median /Detour path also declined: 1,171 → 1,101; on object almost the same: 1,026 → 1,028. On the overall approach, the share of sideways increased 10,25% → 19,74%, the share of the 10,61% → 20,73% stop: the problem is visible even after the general productions are limited. In all 544 common fit episodes, the focus time decreased 2144,599 → 1828,533 s, with the reduction of 326411 → 270816 solutions, its share slightly increased 6,574% → 6,756%.

Wo **everyone try**including the unfit v4/v5 have 821/939 episodes 845288/906800 decisions  3,418% → 3,575%, sideways 10,529% → 13,076%, focus 17,915% → 21,191%. Completions `body_blocked` 31 → 42, timeout 104 → 101, `actor_down` 15 → 9. It's a different set of attempts; unsuitable data in the training did not get. For 818 common attempts, the average path difference is −3,606 m, the stop +1,612 s; this selection mixes successes with failures and does not replace the table of common suitable routes.

**The hypothesis "that 75 cm stock made all v5 too wide and stuck is" not confirmed.** Overall successes point they get shorter and they get less clutter object the length has hardly changed. Local deterioration of approach to moving goal is. These data do not prove the isolated effect of the reserve in water: memory, NPC and episode tolerance differ at the same time. The threshold and the teacher didn't change.

## Bottom line: what to fix

1.  **training with regard to the actual composition v5**: object lost a third of solutions, BC4 is more often twisted and worse goes to objects; check the balance of loss function and maintain hd skills object/follow. The hull as a whole does not signal the expansion of routes. The correction itself and new training by this analysis are not performed.
2.  **data** requires local approach verification, where side commands and stops have grown, and the quality of follow examples; increase in total number of episodes does not guarantee a useful increase. Preserving 146400 follow solutions when a student falls follow does not allow explaining everything by the amount of data alone.
3. **Changing memory or deleting familiar is not the first fix.** HD  98/121 in both modes;  BC4 memory3 without familiar is still in the 87/121.  4 familiar did not worsen the result: 84 → 86/121. Memory can affect individual scenarios, and the distribution of familiar inputs is different from train, but these changes have not restored profitability hd. Current controls do not provide grounds for a total recoil of memory or channel; they do not prove the absence of any effect and do not separate the change in the housing from the change in the loss function.

The next reasonable step is to disassemble the effective contribution of object/follow and retention of hd skills in v5 learning, then address the quality of approach/follow tags. Globally change the stock of 75 cm water, these data are not grounds. No new training and collection was carried out as part of this diagnosis.

The hybrid decision remains with the user.  BC4 targets not met, stop before DAgger is maintained. Test  C++ time measurement of the final model is not performed: the final model is not selected. Own `~/gothic-ai/nav-bc4/build` removed after diagnosis;  `~/gothic-ai/nav-bc4/cache` hot cache is missing. Weights and results on the shared storage are saved;  uv cache and other folders have not changed.

## Sources and reproduction

Weights and results - `/mnt/shared/gothic-ai/nav-bc4/`: `bc4/policy.navbc`, `validation/bc4/metrics.json`, `detour-validation/bc4/metrics.json`, `diagnostics/detour-outcomes.json` (277262 byte), `diagnostics/corpus.json` (107856 byte). Historical comparisons of `~/gothic-ai/nav-dagger3/hd-validation/{bc3,hd}/metrics.json` and `hd-detour/metrics.json`, read without writing.  v4/v5 manifestos and original records were only read; test never opened.

Control results – `diagnostics/detour/{bc4-memory3,hd-memory4,bc4-memory4-no-familiar,bc4-memory4-local,bc4-memory4-stranger}/metrics.json`, native `episode.json` near.  `logs/diagnose-memory.log` and `logs/diagnose-familiar.log` have preserved episodic results and counter summaries. The numbers above are recalculated from these results, not from the number of maps downloaded.

`scripts/nav_bc4_diagnose.py outcomes|corpus --task <absolute-task-root> --archive /mnt/shared/gothic-ai/nav-bc4` it reproduces 1, 3 (train) and 4. Hard analysis - `bash scripts/nav-bc4-remote.sh diagnose-data`, through a separate gq batch. Controls – `diagnose-memory` and `diagnose-familiar`, separate gq batch, without waiting in line. Before submitting, `bash -n`, `--help`, nested Python syntax and dry parsing of all five commands were checked drive; runner no models on Mac were launched.

## All scripts detour-val

Three seed line-by-line. `T/B/D` — failure `path_timeout` / `body_blocked` / `actor_down`; `HD/BC4` in a pair column, the success of only one model. Turning and Standing – Percentages of Decisions, HD → BC4. Table extracted from saved outcomes without re-execution.

<details>
<summary>121 scenario: Outcomes and Behavior</summary>

| Scenario | Place | Obstacle | HD | BC4 | Only HD/BC4 | T/B/D HD | T/B/D BC4 | Turn, % HD → BC4 | Standing still, % HD → BC4 |
|---|---|---|---:|---:|---:|---:|---:|---:|---:|
| `detour-62f4bde2858b5a1c` | PASS | break-off | 3/3 | 0/3 | 3/0 | 0/0/0 | 0/0/3 | 3,43 → 16,62 | 2,52 → 5,36 |
| `detour-034437f03e81b273` | XARDAS_TOWER_SECRET | ? | 3/3 | 1/3 | 2/0 | 0/0/0 | 2/0/0 | 8,27 → 29,16 | 1,55 → 1,66 |
| `detour-94fb4b54ba58ce3a` | XARDAS_TOWER_SECRET | ? | 3/3 | 1/3 | 2/0 | 0/0/0 | 0/0/2 | 19,03 → 15,68 | 1,94 → 2,87 |
| `detour-a365716749320574` | point-harbour | wall | 2/3 | 0/3 | 2/0 | 1/0/0 | 2/1/0 | 10,94 → 15,35 | 2,96 → 3,31 |
| `detour-aeee52e07ca8dc36` | PASS | break-off | 2/3 | 0/3 | 2/0 | 0/0/1 | 0/0/3 | 7,90 → 19,94 | 1,85 → 2,72 |
| `detour-bd8e0cd5ae7d3ca5` | XARDAS_TOWER_SECRET | break-off | 2/3 | 0/3 | 2/0 | 0/0/1 | 2/0/1 | 8,77 → 15,59 | 3,88 → 3,35 |
| `detour-d03498522f8b7d21` | BIGFARM_HOUSE | ? | 3/3 | 1/3 | 2/0 | 0/0/0 | 1/1/0 | 1,46 → 15,27 | 1,09 → 3,13 |
| `detour-e84ac18e4cade701` | point-harbour | wall | 3/3 | 1/3 | 2/0 | 0/0/0 | 0/2/0 | 2,19 → 15,62 | 20,13 → 5,61 |
| `detour-02bac557ec602baa` | PASS | break-off | 3/3 | 2/3 | 1/0 | 0/0/0 | 1/0/0 | 3,56 → 63,39 | 0,75 → 0,94 |
| `detour-06f78c0443d22946` | PASS | break-off | 3/3 | 2/3 | 1/0 | 0/0/0 | 0/0/1 | 1,07 → 27,55 | 0,40 → 5,03 |
| `detour-13720ca15fea0f56` | point-harbour | ? | 3/3 | 2/3 | 1/0 | 0/0/0 | 0/1/0 | 5,56 → 8,33 | 1,31 → 11,15 |
| `detour-27ed6a0d5dbf5a03` | PASS | break-off | 3/3 | 2/3 | 1/0 | 0/0/0 | 0/0/1 | 6,26 → 13,86 | 3,18 → 3,41 |
| `detour-2da2db35fdab9cc5` | PASS | break-off | 3/3 | 2/3 | 1/0 | 0/0/0 | 0/0/1 | 9,16 → 14,84 | 1,25 → 3,22 |
| `detour-33b68c76cc769f2a` | PASS | break-off | 3/3 | 2/3 | 1/0 | 0/0/0 | 0/1/0 | 7,19 → 16,13 | 3,25 → 2,24 |
| `detour-3eb84ecdeb1e11fc` | BIGFARM_HOUSE | break-off | 2/3 | 1/3 | 1/0 | 0/1/0 | 2/0/0 | 11,05 → 16,93 | 5,51 → 5,61 |
| `detour-6b86265ed3346c13` | PASS | ? | 3/3 | 2/3 | 1/0 | 0/0/0 | 1/0/0 | 8,22 → 9,88 | 4,38 → 65,26 |
| `detour-7d8c3280792356c2` | PASS | break-off | 3/3 | 2/3 | 1/0 | 0/0/0 | 0/0/1 | 9,42 → 15,45 | 2,45 → 2,44 |
| `detour-7dc630f378df3820` | point-market | ? | 3/3 | 2/3 | 1/0 | 0/0/0 | 1/0/0 | 1,16 → 2,65 | 0,12 → 0,62 |
| `detour-8d130a8560b38b01` | XARDAS_TOWER_SECRET | break-off | 2/3 | 1/3 | 1/0 | 0/0/1 | 0/0/2 | 7,49 → 11,71 | 1,99 → 3,28 |
| `detour-8d54cf03a741f58c` | point-market | break-off | 3/3 | 2/3 | 1/0 | 0/0/0 | 1/0/0 | 9,95 → 11,71 | 2,45 → 4,18 |
| `detour-9b91a149919a96a0` | XARDAS_TOWER_SECRET | ? | 1/3 | 0/3 | 1/0 | 0/0/2 | 0/0/3 | 7,08 → 21,37 | 2,55 → 12,15 |
| `detour-a8890b853b8c8292` | PASS | ? | 3/3 | 2/3 | 1/0 | 0/0/0 | 0/0/1 | 6,55 → 17,63 | 2,90 → 2,77 |
| `detour-bc31e08ae11b4c0f` | PASS | break-off | 1/3 | 0/3 | 1/0 | 0/0/2 | 0/1/2 | 5,59 → 21,71 | 3,57 → 5,48 |
| `detour-c1ddb1cfae978432` | PASS | ? | 3/3 | 2/3 | 1/0 | 0/0/0 | 0/1/0 | 1,35 → 20,00 | 1,72 → 6,22 |
| `detour-c486055b05f3a25a` | point-harbour | wall | 3/3 | 2/3 | 1/0 | 0/0/0 | 0/1/0 | 7,53 → 9,12 | 2,56 → 7,18 |
| `detour-cc8c43e7e09b98f4` | CITY_UPTOWN_HUT#2 | wall | 2/3 | 1/3 | 1/0 | 1/0/0 | 2/0/0 | 8,03 → 6,57 | 2,90 → 1,43 |
| `detour-cd6115799c48392b` | XARDAS_TOWER_SECRET | break-off | 1/3 | 0/3 | 1/0 | 0/0/2 | 0/0/3 | 8,84 → 13,07 | 2,81 → 4,12 |
| `detour-f58a23c391506b24` | PASS | break-off | 3/3 | 2/3 | 1/0 | 0/0/0 | 0/0/1 | 6,44 → 14,23 | 1,82 → 2,09 |
| `detour-f8f4175ad8aac0de` | XARDAS_TOWER_SECRET | ? | 3/3 | 2/3 | 1/0 | 0/0/0 | 0/0/1 | 9,47 → 18,29 | 2,51 → 2,00 |
| `detour-4433a7939d228d4e` | point-harbour | wall | 1/3 | 1/3 | 1/1 | 2/0/0 | 1/1/0 | 7,85 → 9,29 | 31,41 → 6,23 |
| `detour-5e020d177da7e7a2` | XARDAS_TOWER_SECRET | ? | 2/3 | 2/3 | 1/1 | 0/0/1 | 0/0/1 | 7,53 → 18,66 | 2,01 → 3,64 |
| `detour-b3510bdd2c03114e` | PASS | break-off | 2/3 | 2/3 | 1/1 | 0/0/1 | 0/0/1 | 14,13 → 18,73 | 5,28 → 4,90 |
| `detour-057e385216c202ba` | point-harbour | wall | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 5,06 → 9,14 | 1,13 → 2,14 |
| `detour-086d00e746339425` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 5,98 → 16,23 | 1,24 → 7,11 |
| `detour-19b597a6cd84138a` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 8,08 → 14,54 | 3,55 → 3,83 |
| `detour-1ccaca897e6d6685` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 2,96 → 14,37 | 1,48 → 3,24 |
| `detour-1e5214ff5f9d9085` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 2,34 → 22,50 | 2,65 → 5,72 |
| `detour-2318ddab285556b1` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 13,80 → 13,48 | 3,21 → 1,25 |
| `detour-2509c058f883cd3e` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 4,29 → 19,09 | 1,05 → 3,18 |
| `detour-268fa6f5e1d1c8f1` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 3,71 → 18,73 | 1,60 → 3,89 |
| `detour-27ddba9c8a64ba74` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 5,58 → 14,03 | 2,01 → 2,82 |
| `detour-3032ed41b7247b35` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 1,91 → 17,42 | 3,13 → 3,74 |
| `detour-3106e1810cc31944` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 6,01 → 20,25 | 1,19 → 4,34 |
| `detour-3595fbfd82c5d092` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 1,32 → 4,60 | 0,66 → 0,44 |
| `detour-3a185b16d13a000b` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 3,36 → 25,48 | 0,92 → 14,59 |
| `detour-3cb5570e093a6850` | XARDAS_TOWER_SECRET | ? | 0/3 | 0/3 | 0/0 | 0/1/2 | 0/0/3 | 8,17 → 18,19 | 3,06 → 4,63 |
| `detour-3ebf9ab42af2d1e5` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 2,76 → 8,11 | 1,18 → 1,67 |
| `detour-4895485030e94b1a` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 1,15 → 15,14 | 0,89 → 5,51 |
| `detour-545e7e26208c737e` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 3,26 → 13,39 | 2,87 → 2,04 |
| `detour-56830000652a3534` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 7,77 → 11,31 | 1,24 → 3,34 |
| `detour-59d7014a5f6e9278` | point-lobart-forest | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 2,39 → 11,68 | 2,73 → 5,23 |
| `detour-5b56660fd07932ed` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 1,53 → 14,06 | 0,51 → 4,76 |
| `detour-5dd1752a701b2365` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 1,29 → 13,04 | 2,06 → 4,32 |
| `detour-6805180984a354c8` | BIGFARM_HOUSE | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 4,77 → 36,16 | 3,81 → 1,24 |
| `detour-6ca0c05901b58db5` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 3,99 → 38,67 | 0,68 → 4,72 |
| `detour-6e563c47392cf2f5` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 6,91 → 12,72 | 2,26 → 1,91 |
| `detour-6fe686e1fa271176` | CITY_KASERN | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 13,06 → 18,66 | 3,90 → 3,50 |
| `detour-7136cb2fd78f6fe2` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 2,00 → 27,22 | 1,00 → 6,32 |
| `detour-72f31f464b4b545d` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 4,69 → 9,75 | 1,17 → 3,18 |
| `detour-7585c23a7573767a` | point-harbour | wall | 1/3 | 1/3 | 0/0 | 0/2/0 | 2/0/0 | 5,64 → 11,55 | 1,94 → 17,12 |
| `detour-78b452c72157a80e` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 5,18 → 13,63 | 0,67 → 2,96 |
| `detour-7979c74019067a96` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 11,51 → 14,10 | 2,88 → 4,06 |
| `detour-7be4b753f355da4f` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 4,32 → 17,50 | 0,58 → 3,29 |
| `detour-80327a80d5b8bdcc` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 7,43 → 15,09 | 3,43 → 2,83 |
| `detour-835e5d5d6965b805` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 3,09 → 17,46 | 1,92 → 3,46 |
| `detour-83e99961f472018e` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 0,64 → 10,16 | 1,60 → 1,56 |
| `detour-868850f9efa95833` | point-harbour | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 2,11 → 0,81 | 0,16 → 0,06 |
| `detour-87655e7ec82abb61` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 5,95 → 10,37 | 3,89 → 1,84 |
| `detour-8e5171e774a72085` | point-harbour | wall | 0/3 | 0/3 | 0/0 | 1/2/0 | 2/1/0 | 9,97 → 14,15 | 3,04 → 2,50 |
| `detour-8fb84321dd0ce59d` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 5,47 → 10,09 | 1,41 → 1,48 |
| `detour-905df50741508b05` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 6,39 → 14,27 | 1,54 → 6,08 |
| `detour-a14ffd1b24b78f1f` | XARDAS_TOWER_SECRET | break-off | 2/3 | 2/3 | 0/0 | 0/0/1 | 0/0/1 | 13,42 → 11,91 | 3,43 → 2,76 |
| `detour-a3c3ec105730281a` | PASS_GOBBO | break-off | 0/3 | 0/3 | 0/0 | 0/0/3 | 0/0/3 | 12,42 → 13,36 | 1,59 → 5,30 |
| `detour-a671f3a9bfb68072` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 6,13 → 16,62 | 4,28 → 2,00 |
| `detour-a9ea2e2c0231df1c` | PASS_GOBBO | break-off | 0/3 | 0/3 | 0/0 | 0/0/3 | 0/1/2 | 10,18 → 16,54 | 2,91 → 2,76 |
| `detour-aa7abdcfb90d7f17` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 2,32 → 11,71 | 2,44 → 3,46 |
| `detour-abd6c272f9d38606` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 12,61 → 18,51 | 2,02 → 3,62 |
| `detour-b01bc3c831fdef04` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 4,48 → 21,24 | 1,12 → 4,70 |
| `detour-b330159422bfee86` | BIGFARM_HOUSE | ? | 0/3 | 0/3 | 0/0 | 3/0/0 | 2/1/0 | 10,85 → 15,40 | 4,44 → 3,61 |
| `detour-bf219746e7461270` | PASS_GOBBO | ? | 0/3 | 0/3 | 0/0 | 0/1/2 | 0/0/3 | 14,79 → 12,74 | 8,52 → 6,63 |
| `detour-c73d6a95e911538a` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 3,39 → 16,33 | 0,54 → 3,78 |
| `detour-c7735ad660bdaf40` | XARDAS_TOWER_SECRET | ? | 0/3 | 0/3 | 0/0 | 0/0/3 | 0/0/3 | 10,78 → 25,00 | 2,40 → 3,97 |
| `detour-c8c4117d03edf92f` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 4,52 → 17,43 | 0,50 → 3,36 |
| `detour-cbf61414709b4344` | BIGFARM_HOUSE | wall | 0/3 | 0/3 | 0/0 | 1/2/0 | 3/0/0 | 15,60 → 19,58 | 2,75 → 7,06 |
| `detour-ce6aa873d27374cc` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 2,15 → 14,63 | 0,89 → 5,34 |
| `detour-ced4612029c52a10` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 1,34 → 10,50 | 1,34 → 9,09 |
| `detour-d0a8e5ec10e1f15d` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 6,38 → 16,37 | 2,77 → 3,90 |
| `detour-d4167ab4d92b548c` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 2,69 → 18,71 | 0,65 → 2,14 |
| `detour-d445ee0bc91246fe` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 9,63 → 11,95 | 3,74 → 3,66 |
| `detour-d971ac64b23e7b18` | PASS_GOBBO | ? | 0/3 | 0/3 | 0/0 | 0/1/2 | 0/0/3 | 13,15 → 11,75 | 2,77 → 1,49 |
| `detour-dd471efd4918c472` | CITY_RICHTER | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 4,78 → 14,44 | 2,81 → 3,69 |
| `detour-df06df6e765fff24` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 1,54 → 14,16 | 1,12 → 2,19 |
| `detour-e70e7dac5ffaf967` | point-market | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 0,56 → 0,85 | 0,04 → 0,04 |
| `detour-e782687737c78d0d` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 3,74 → 10,82 | 2,91 → 3,93 |
| `detour-e7fb195887c43d3c` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 9,79 → 17,46 | 1,19 → 2,86 |
| `detour-e8944ed27194867b` | PASS_GOBBO | break-off | 0/3 | 0/3 | 0/0 | 0/0/3 | 0/0/3 | 12,23 → 13,63 | 3,22 → 2,28 |
| `detour-e8a042f30b5b1c87` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 2,17 → 15,07 | 0,72 → 4,43 |
| `detour-e8df940479f47db1` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 7,51 → 15,58 | 4,78 → 8,05 |
| `detour-ea7347257f4995de` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 8,72 → 10,87 | 2,91 → 4,03 |
| `detour-ead54803788ae481` | BIGFARM_HOUSE | wall | 0/3 | 0/3 | 0/0 | 3/0/0 | 3/0/0 | 20,10 → 17,93 | 3,40 → 4,40 |
| `detour-eecab57387195420` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 1,06 → 16,42 | 0,40 → 3,63 |
| `detour-f1547dd8165475cf` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 5,44 → 8,51 | 2,21 → 1,62 |
| `detour-f568d5b117c3b356` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 5,47 → 26,81 | 1,82 → 9,63 |
| `detour-f736cc5284fd4c64` | CITY_UPTOWN_HUT#2 | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 0,82 → 1,58 | 0,12 → 0,30 |
| `detour-fa50e3d0e9bce0c3` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 9,57 → 15,73 | 2,01 → 1,80 |
| `detour-fafb428556d1cbc2` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 4,95 → 9,74 | 3,07 → 4,40 |
| `detour-fe6f566fa4c39b2d` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 8,68 → 27,43 | 2,89 → 2,95 |
| `object-01cd744bcfa8a579` | PASS | break-off | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 2,54 → 18,46 | 1,22 → 3,10 |
| `object-847bdae763d9d78b` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 6,30 → 17,43 | 1,78 → 2,75 |
| `object-ef4b164d99e4d092` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 5,35 → 14,82 | 2,50 → 3,11 |
| `object-f3ac79083d5f0d49` | PASS | ? | 3/3 | 3/3 | 0/0 | 0/0/0 | 0/0/0 | 4,10 → 12,26 | 0,80 → 3,00 |
| `detour-011c1560f3def671` | CITY_UPTOWN_HUT#2 | ? | 2/3 | 3/3 | 0/1 | 1/0/0 | 0/0/0 | 23,37 → 19,98 | 5,58 → 5,20 |
| `detour-02ae26c933e7dac9` | XARDAS_TOWER_SECRET | break-off | 1/3 | 2/3 | 0/1 | 0/0/2 | 1/0/0 | 11,96 → 32,98 | 4,26 → 1,84 |
| `detour-459db367f6a448fb` | BIGFARM_HOUSE | break-off | 1/3 | 2/3 | 0/1 | 2/0/0 | 1/0/0 | 12,44 → 15,00 | 4,84 → 5,03 |
| `detour-50c7a28513a9b1f5` | CITY_UPTOWN_HUT#2 | ? | 2/3 | 3/3 | 0/1 | 1/0/0 | 0/0/0 | 1,26 → 2,45 | 0,35 → 0,50 |
| `detour-aa0df4120d85cae1` | BIGFARM_HOUSE | break-off | 0/3 | 1/3 | 0/1 | 3/0/0 | 2/0/0 | 12,79 → 15,53 | 5,14 → 3,70 |
| `detour-c7120f5712c7296c` | point-harbour | wall | 2/3 | 3/3 | 0/1 | 0/1/0 | 0/0/0 | 8,47 → 9,70 | 2,80 → 18,85 |
| `detour-fb42cf0d803486cd` | BIGFARM_HOUSE | break-off | 0/3 | 1/3 | 0/1 | 3/0/0 | 1/1/0 | 10,88 → 14,44 | 4,35 → 2,53 |
| `object-3a2801249f2b49f8` | CITY_KASERN | ? | 2/3 | 3/3 | 0/1 | 0/1/0 | 0/0/0 | 14,97 → 16,01 | 4,39 → 5,16 |
| `detour-a7e76a486765465f` | CITY_UPTOWN_HUT#2 | wall | 1/3 | 3/3 | 0/2 | 1/1/0 | 0/0/0 | 2,67 → 3,68 | 1,10 → 1,62 |
| `detour-df563405d38bcdaa` | BIGFARM_HOUSE | break-off | 1/3 | 3/3 | 0/2 | 2/0/0 | 0/0/0 | 12,22 → 15,43 | 4,12 → 3,63 |

</details>
