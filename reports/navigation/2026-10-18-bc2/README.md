# BC2 carrot-dressed — 2026-10-18

**Objective achieved: 2 's best round reached 19/27 deferred pairs (70,37%)**, where the teacher came v2. On previous 30 training pairs – **17/30**, control **The mallet at the fence passed for 29,0 with**.  0 round yielded 15/27, so `<3/27` stop rule didn't work; all three rounds have been held DAgger. The last round worsened the result to 7/27 and returned the spin. The final weights of the 2 round, the era 20.

## Data and entry

Source recordings read only: `/home/kaifaty/gothic-ai/nav-demos-v2/` on Ryzen, 204 episodes. In the basic set only **143 successful episodes / 87 884 decision**: **116 train / 75 613 decision-making**, **27 validation / 12 271 decision**. Failed routine teacher demonstrations not included in the training. The pairings are taken from `/home/kaifaty/gothic-ai/nav-bc/cache/index.json`; 20 the successful v2 pairs, which were not in the old index of successful demonstrations, were added to the list of the following train. Previous postponed pairs retained.

From the previous 31 postponed pairs, the v2 teacher reached the 27; four of his failures, initial episodes excluded 010, 152, 162, 185. The benchmark here is **27/27**, the median of success time **35,633 with**. On the same 30 learning pairs, five per district, the **25/30** teacher benchmark, the median of successful trips **39,767 with**. Malet's control reproduces the staging at the fence from the former test bench. Task threshold — **14/27**.  checkpoint selection uses the same 27 deferred pairs; there is no independent test set.

[Preparation](../../../scripts/nav_bc_data.py), [teaching](../../../scripts/nav_bc_train.py)  [C++](../../../Jivat/common/navpolicy.cpp) and `learner_input()` v2: an eye, two memory cards, a body and ten road numbers are in order `carrot_direction[3]`, `carrot_distance_cm/1000`, `goal_direction[3]`, `goal_distance_cm/1000`, `remaining_known_cm/1000`, `beyond_known`. Distances are limited [0; 50]. Vector - **2166 number**, maps — **9×32×32 and 9×25×25**. `previous_keys`, world posture and teacher tip are not coded. The header of the scales contains `navdemo_version=2`, `roads_schema=carrot_v2`, order of road fields and composition of the entrance; C++ circuit headlined. Eye, memory, familiar roads, carrot, teacher, binary record writer, traffic and bridge didn't change.

## Training and collection DAgger

Architecture: CNN of two cards, linear vector input, GRU 256, six heads; **614 223 parameter, 1 014 344 MAC**. Each round is trained from scratch with seed 17: **20 epoch**, AdamW, lr 3×10⁻⁴, weight decay 10⁻⁴, batch 8 episodes, TBPTT 64, grad clip 1. Class and head weights are calculated in the same way. Checkpoint is selected by the average turn macro-F1 and forward balanced accuracy; in all four rounds, the era was chosen 20. Time sum of eras with estimation, no import and queue: **231,36 / 289,73 / 341,64 / 396,41 with** for rounds 0–3.

On each collection solution, an independent Bernoulli selects which keys to apply. GRU student is always updated; teacher's response is recorded in all states visited. A separate RNG mixing does not waste the randomness of the world. Only the previous 30 train pairs are used; held-out and the controls don't get in DAgger. Failed DAgger trips persist with teacher tags. The N round uses initial successful demonstrations and all fees 1…N; **in each packet, DAgger takes up no more than half of the episodes and actual tagged steps loss**.

| Round of learning | Collection policy | β | Actual decisions of the teacher | Marked decisions | Success of mixed collection | Episodes train, teacher + DAgger |
|---|---|---:|---:|---:|---:|---:|
| 0 | — | — | — | — | — | 116 + 0 |
| 1 | round-trip 0 | 0,5 | 15 154 / 30 349 = 49,93% | 30 349 | 24/30 | 116 + 30 |
| 2 | round-trip 1 | 0,25 | 7 343 / 29 428 = 24,95% | 29 428 | 25/30 | 116 + 60 |
| 3 | round-trip 2 | 0 | 0 / 39 951 = 0% | 39 951 | 17/30 | 116 + 90 |

Totally **99 728 new-label DAgger**. The success of the mixed collection is not used as an assessment of student achievement.

On the teacher's records at the best round of 2: forward accuracy **95,25%**, forward balanced accuracy **86,64%**, turn macro-F1 **0,49021**, all heads on 853 shifts **48,77%**. Matrixes, bases and cuts — [offline-metrics.json](offline-metrics.json). It's a separate offline score.

## Clean rounds driving

All of them **232 measurement-trip** β=0The number of decisions under the guidance of the teacher is zero; `dagger_collection=false`. Couples and seeds match between rounds, limit - **240 with** playing time. Full metrics and results of each pair: [round-trip 0](metrics-round0.json), [round-trip 1](metrics-round1.json), [round-trip 2](metrics-round2.json), [round-trip 3](metrics-round3.json).

Time – median of all trips/only successful. Stucks – `blocked_spans` / `blocked_ms` standard translated into seconds. Additionally, the number of episodes where there is a 3-second window with a displacement of its 3D-terminals ≤25 cm; this detector sees a turn in place, which the meter of the stuck when trying to walk can miss. Turning on the spot - the proportion of decisions with `turn≠0`, `forward=strafe=0`; these are not all possible path loops.

Action change: the difference in the teacher’s adjacent answers by at least one of the six categorical heads; first-decision excluded. Accuracy means the simultaneous matching of all six heads with the teacher in these steps. The difference is considered for all decisions of each head: **F** forward, **S** strafe, **T** turn, **W** walk, **J** jump, **C** climb. Shares are combined by decision, and profitability by pairs; long failures have a lot of weight in shares.

### 27 deferred couples successful with the teacher v2

| Round | Got it | Time all/success, with | Stuck, p.c | Episodes with window ≤25 cm | Turn in place | All 6 heads on shifts | Disparity F / S / T / W / J / C, % |
|---|---:|---:|---:|---:|---:|---:|---|
| 0 | 15/27 (55,56%) | 66,3 / 33,3 | 17 / 2592,4 | 14/27 | 1,12% | 65/323 (20,12%) | 80,35 / 0,00 / 92,86 / 0,00 / 0,00 / 0,00 |
| 1 | 14/27 (51,85%) | 210,8 / 35,3 | 42 / 2836,4 | 16/27 | 4,33% | 197/547 (36,01%) | 78,77 / 0,00 / 83,28 / 0,00 / 0,00 / 0,00 |
| 2 | 19/27 (70,37%) | 47,4 / 40,4 | 27 / 1277,3 | 13/27 | 19,37% | 276/970 (28,45%) | 51,82 / 0,00 / 70,89 / 0,00 / 0,00 / 0,00 |
| 3 | 7/27 (25,93%) | 240,0 / 89,8 | 30 / 575,1 | 24/27 | 57,94% | 800/2632 (30,40%) | 37,02 / 0,00 / 66,41 / 0,00 / 0,00 / 0,00 |

### Previous 30 Couples of Learning Couples

| Round | Got it | Time all/success, with | Stuck, p.c | Episodes with window ≤25 cm | Turn in place | All 6 heads on shifts | Disparity F / S / T / W / J / C, % |
|---|---:|---:|---:|---:|---:|---:|---|
| 0 | 17/30 (56,67%) | 233,2 / 53,7 | 20 / 2872,7 | 15/30 | 0,87% | 214/702 (30,48%) | 61,35 / 0,00 / 74,31 / 0,00 / 0,00 / 0,00 |
| 1 | 18/30 (60,00%) | 137,5 / 40,5 | 21 / 1715,0 | 15/30 | 15,30% | 349/1062 (32,86%) | 48,55 / 0,00 / 70,77 / 0,00 / 0,00 / 0,00 |
| 2 | 17/30 (56,67%) | 119,5 / 36,3 | 19 / 1224,9 | 15/30 | 28,64% | 330/3131 (10,54%) | 28,83 / 0,00 / 47,32 / 0,00 / 0,00 / 0,00 |
| 3 | 4/30 (13,33%) | 240,0 / 166,7 | 39 / 1700,0 | 29/30 | 30,25% | 757/3549 (21,33%) | 57,56 / 0,00 / 74,74 / 0,00 / 0,00 / 0,00 |

### Control: Mallet by the fence

| Round | Got it | Time all/success, with | Stuck, p.c | Episodes with window ≤25 cm | Turn in place | All 6 heads on shifts | Disparity F / S / T / W / J / C, % |
|---|---:|---:|---:|---:|---:|---:|---|
| 0 | 1/1 (100,00%) | 29,5 / 29,5 | 0 / 0,0 | 0/1 | 4,07% | 2/11 (18,18%) | 15,25 / 0,00 / 77,63 / 0,00 / 0,00 / 0,00 |
| 1 | 1/1 (100,00%) | 27,1 / 27,1 | 0 / 0,0 | 0/1 | 5,15% | 3/9 (33,33%) | 0,74 / 0,00 / 60,66 / 0,00 / 0,00 / 0,00 |
| 2 | 1/1 (100,00%) | 29,0 / 29,0 | 0 / 0,0 | 0/1 | 5,17% | 3/11 (27,27%) | 2,76 / 0,00 / 74,14 / 0,00 / 0,00 / 0,00 |
| 3 | 0/1 (0,00%) | 240,0 / — | 0 / 0,0 | 1/1 | 93,54% | 36/71 (50,70%) | 6,46 / 0,00 / 54,37 / 0,00 / 0,00 / 0,00 |

 2 round by area: **3/6** port, **5/6** Lobart, **3/4**, Onar **3/6**, **4/4** port streets, Upper Quarter **1/1**. Of the eight failures, six end without movement in the last 10 s, one with local movement, one with movement to timeout. Recovery from strands remains open: Turning on the spot takes **19,37%** decisions of the best round. On his 19 successful trips divergence forward/turn — **9,20% / 42,22%**; eight failures give **19 200 from 28 927** solutions, so the total shares are noticeably higher.

Third round didn't improve the best: turnaround on place on deferred rose to **57,94%**And Malet has until **93,54%**. Malet has `blocked_spans=0`, but there is a small displacement window: one stuck counter does not describe this behavior. No next rounds; ≥50% completed by 2 round scales, eight delayed routes not yet completed.

## Six pairs of the best round

On the left, the v2 teacher, on the right, the 2 student, the same scale in each pair. Shown in one pair of six districts: **001, 008, 014, 016, 023, 026**; four successes and two failures of the student. All six teachers have a successful teacher. Circle - start, square - finish, star - goal; coordinates X/Z in meters. These are examples, total returns counted for all 27 pairs.

![ v2 teacher and 2 round student on six postponed pairs](trajectories.png)

## Checks

`free(): invalid pointer` played ASan when mixing the old `navpolicy.o` with the new layout `NavPolicy` after adding `demoVersion` ( `bad-free → NavPolicy::Linear::~Linear → NavPolicy::~NavPolicy` stack, 8 byte shift); A complete clean assembly from a stable copy of the source materials eliminated the accident, the initial weights and fixture pass ASan/UBSan and the usual assembly under the control of the engine gdb. The stack is obtained by controlled reproduction of mixed ABI; the original core has not survived. Log — `/home/kaifaty/gothic-ai/nav-bc2/abi-repro-stack.log`.

C++/NumPy  **1000 real-world NAVDEMO v2** with hidden transfer, separately for each weight:

| Round | max mistake sign | max mistake logits | max mistake hidden |
|---|---:|---:|---:|
| 0 | 1,90735×10⁻⁶ | 1,90735×10⁻⁶ | 8,94070×10⁻⁷ |
| 1 | 1,90735×10⁻⁶ | 2,86102×10⁻⁶ | 9,05246×10⁻⁷ |
| 2 | 1,90735×10⁻⁶ | 2,38419×10⁻⁶ | 1,01328×10⁻⁶ |
| 3 | 1,90735×10⁻⁶ | 1,90735×10⁻⁶ | 1,42306×10⁻⁶ |

Admission of signs **10⁻⁵**, logits/hidden **10⁻⁴**. Difference in signs 1,9×10⁻⁶ arise summation float32 downsizing; rounding-off. Leak checks change the previous keys, world posture, hint and inactive road fields of another version, including the NaN.

- Synthetic contracts **v1 and v2**, **1000 stepping-step**: signs **0**, logits **2,79397×10⁻⁹**, hidden **5,58794×10⁻⁹**. v1 used only to verify C++ compatibility, learning accepts only v2.
- Torch/NumPy in all four rounds, on **1000 stepping-step**: maximums logits **3,814697×10⁻⁶**, hidden **4,231930×10⁻⁶**. For the weights chosen — [verification.json](verification.json).
- On Ryzen through `gq`: **60 tests were performed on 2,49 with** — `scripts/tests/test_nav_bc_*`, `test_nav_drive.py`, `test_nav_demos.py`.
-  **322 new travel / 452 808 solutions**: 232 net measurement and 90 DAgger fees, all tested NAVDEMO v2. All measurements have been checked β=0 and zero number of teacher interventions.
- On Ryzen, cleanly assembled **Gothic2Notr, gothic-body-runner, gothic-navpolicy-contract**;  Mac completed **compilation of Gothic2Notr and contract** in final test, successfully.  pytest and e2e are not fully operational; the Mac models were not executed.

## What's left on Ryzen

Best weights: **`/home/kaifaty/gothic-ai/nav-bc2/round2/run/policy.navbc`** (2 467 646 byte).  `best.pt`, `last.pt`, history and configuration. Weights of the remaining rounds — `round0…round3/run/`; net trips and their teacher tags – `roundN/dagger/`, mixed fees – `collection1…collection3/dagger/train/`, caches – `cache-r0…cache-r3/`, NumPy-fixture and numerical reconciliations — `roundN/parity-real/`, `roundN/parity.json`. All the way around **`/home/kaifaty/gothic-ai/nav-bc2/`**. Sources and diagnostic logs are stored there. No weights or records in git.

All heavy phases went through `gq`: training - `batch`, by the era of application; collection and driving – `batch`, three trips per application; check-in — `quick`. Learning memory limit **8 GB**, GPU application **2 GB**.  `nvidia-smi` is performed before each training, before collection — `df -h ~`; queue tolerances waited.  `nav-demos*`, `nav-drive`/`nav-dagger` and other directories have not changed.  **`build/` removed after completion**, all data and weights left; loosely **72 GB**.
