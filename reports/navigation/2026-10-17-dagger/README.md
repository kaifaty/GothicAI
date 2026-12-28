# DAgger no previous keys: stop after the first round

2026-10-17, stage 5 [navigation](../../../docs/navigation.md).

**The student progressed to 3/31 deferred pairs (9,68%) and 4/30 learning (13,33%). ≥50% not achieved.** First round stop rule: **3/31 < 10%**, so no 2 and 3 rounds. Malet's control at the fence not passed: 240 s, to target 8,00 m.

 `previous_keys` direct entrance removed. The new major failure is long turns in place, often with a change of direction. On the deferred pairs they occupy **66,87% decision-making**. The body really turns; the error is reproduced when NumPy and C++ pass coincide.

## Entry, data and training

[Data preparation](../../../scripts/nav_bc_data.py), [teaching](../../../scripts/nav_bc_train.py), [C++ policy](../../../Jivat/common/navpolicy.cpp).

Vector reduced by **2174 → 2166**: eye **238×9**, familiar roads **10**, body **14**. The previous memory cards are **9×32×32** and **9×25×25**. Politics doesn't read past keys, world posture, and teacher tips. History preserves GRU. `nav_demos.learner_input()` and the format of the records is retained; the past key field is used only for metrics, not for signs.

The header of the scales contains `preprocessing.vector_order = ["eye", "roads", "body"]` and `architecture.inputs.vector = [2166]`. C++ selects the composition according to this title, compares the dimensions of the architecture and tensors, rejects the unknown composition. Reading the previous scheme from 2174 numbers saved. The contract of the new scheme checks the immutability of the features when replacing past keys, including NaN.

The split is taken from **`ryzen:/home/kaifaty/gothic-ai/nav-bc/cache/index.json`**, without re-distribution of pairs. The equality of the sets themselves has been verified: **125 training / 31 Deferred Couple**.  `pairs.jsonl` trip selection file by byte coincides with the first ride;  seed, NPC, initial positions and limit **240 with**.

| Round data 1 | Episodes | Decisions | Purpose |
|---|---:|---:|---|
| Successful teacher records, teaching couples | 125 | 80 372 | Training |
| First riding of a student, teaching couples | 30 | 72 000 | Training; included 30 trip-wreck |
| Successful teacher records, delayed couples | 31 | 16 826 | Checking and selection of checkpoint |
| First ride, delayed pairs and control | 32 | — | Excluded from training |
| **Total training** | **155** | **152 372** | **125 pairing** |

35 failed teacher records excluded.  `keys` teacher's answers in student's failed trips saved as targets. Neither the delayed DAgger pairs nor the control add learning examples. Preparation takes repeatable `--dagger-source`; the following rounds can combine sources, maintaining the original partition.

Learning from scratch: **20 epoch**, seed **17**, AdamW **3×10⁻⁴**, weight decay **10⁻⁴**, batch **8 episode**, TBPTT **64 step**, GRU **256**, gradient-limitation **1**. Architecture and weights of loss: **2/1/2/1/1/1** heads, `sqrt(N/(K_present*n))` class weights, limited `[0,5; 3]`. **614 223 parameter**, **1 014 344 MAC** decision.

The **17-I'm an era** is the same as the `turn macro-F1` average and `forward balanced accuracy`. The change of action metric is diagnostic and does not change this criterion. At the selected point, the total accuracy ahead of **75,75%**, rotation **72,13%**, macro-F1 turn **0,3953**. Loss: **0,5970 → 0,1170**  20 era; check metrics fluctuate, improving loss does not guarantee improved riding. [A Brief History of 20 Eras](history.json), [full-metrics](offline-metrics.json). The full history of learning remains next to the weights on Ryzen.

All the calculations of the models and the ride are performed on Ryzen.  `nvidia-smi` tested before training: about **0,6 GiB** is occupied by the RTX 3080. Time of eras with evaluation, without waiting for lock and import processes — **428,63 with**. Maximum RSS **3,36 GiB** training, **168,5 MiB** training, below 12 GB. The common castle was vacated after each era and every three pairs; last pack, two pairs. Before the collection was checked free space. The waiting for others' runs at these times is not included.

## Profitability and stuckness

| Round | Sample | Got it | Time of all trips, median, c | Time of success, median, with | Keyboard jamming | Travel with immobility ≥3 s |
|---|---|---:|---:|---:|---:|---:|
| **1** | **Deferred** | **3/31 (9,68%)** | **240,00** | **21,47** | **17** | **29/31** |
| 1 | Teaching | 4/30 (13,33%) | 240,00 | 97,32 | 29 | 29/30 |
| 1 | Malet's control | 0/1 | 240,00 | — | 0 | 1/1 |

The saved teacher on these **31/31 and 30/30** pairs has medians **40,17 and 44,53 with**. The median time of a student’s success refers only to his or her three or four successful trips; it does not mean time superiority over the teacher in the entire sample.

Keystroke: offset in XZ **<50 cm for 3 with**, translation action requested at least **1,5 with** window; overlapping windows are joined together. Total **841,0 with** on Deferred and **600,9 with** on Training, Maximum Episode **236,2 and 190,8 with**. Immobility is considered separately: 3D offset between the ends of the 3 second window **≤25 cm**.  **188 / 241 / 1** of such intervals on deferred / training / control. Turning without movement does not require pressing "forward", so a low meter of stuckness does not mean that the student is going.

| Place | Deferred | Teaching |
|---|---:|---:|
| harbor | 0/6 | 0/5 |
| Lobart | 1/6 | 0/5 |
| Market | 0/5 | 0/5 |
| onara | 1/6 | 4/5 |
| Port streets | 0/6 | 0/5 |
| Upper quarter | 1/2 | 0/5 |

### Disagree with the teacher while driving

Proportion of decisions with a mismatch between the student’s actual action and the teacher’s response in the same state. Axes are compared by sign, flags by non-zero value, like classes of politics. Terminal key reset is excluded.

| Round/sampling | Decisions | Let's go | sideways | Turn | Step | Jump | Get in | Any head |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 / laid-back | 66 116 | 28,25% | 0% | 61,56% | 0% | 0% | 0% | 65,67% |
| 1 / teaching | 64 413 | 36,85% | 0% | 66,66% | 0% | 0% | 0% | 74,24% |
| 1 / control | 2400 | 9,04% | 0% | 53,08% | 0% | 0% | 0% | 54,96% |

## New metric out of the drive: change of action

The mask is at least one of **six-head** `keys` different `previous_keys`; head corners are not included in the exit of politics and the mask. On the teacher's pending records, it's a change in his own past action. No tags or masks are sent to the network. The base "repeat past keys" accuracy of all heads on such a mask by definition **0%**.

| Round | Shift steps | Let's go | sideways | Turn | Step | Jump | Get in | All heads at the same time |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **1** | **2834 / 16 826** | **72,55%** | 100% | **43,90%** | 100% | 100% | 100% | **35,07% (994/2834)** |

This is the accuracy of the selected **17-ephemeral** that actually drove. On the same mask, the "always forward" base has accuracy ahead of **95,94%**, a turnaround **46,75%**. The new model is inferior to her in these two accuracy. The other four heads have permanent target classes: no target strafe, jump, climb and running; theirs 100% they do not have the ability to perform these actions.

While riding, `previous_keys` belongs to the student. The same mask means asking the teacher to correct the student’s past action, not changing the teacher’s past action. Accuracy all heads on this mask: delayed **15,18% / 43 583 step**, **6,78% / 47 893** training, control **26,57% / 1351**. These numbers do not replace the metric outside the ride above. [All driving metrics and individual pairs](drive-metrics.json).

## What does a student do

| Sample | Go ahead, share of solutions | Turning without movement | Neutral movement and turning | Change of teams | Percentage of Neighboring Teams |
|---|---:|---:|---:|---:|---:|
| Deferred | 27,41% | **66,87%** | 5,72% | 15 409 | 76,68% |
| Teaching | 25,80% | **63,58%** | 10,62% | 10 920 | 83,04% |
| Controlling | 7,75% | **92,04%** | 0,21% | 733 | 69,45% |

"Go can" be combined with a turn; "turning without movement" requires zero forward/strafe. Replays are counted within episodes on six heads, without a terminal line. On all `walk=1` trips, back /strafe/jump/climb is not pressed.

**The observed failure has changed:** instead of a long, unchanging "forward" from the first ride, the student often stops the forward movement and continues to turn. On the first delayed pair - **1097 shift**, **2119/2400 turn-over**, then **37,8 with** of one turn command. For the entire episode, the sum of the modules of changes in the actual yaw of the body is **19 449°**, about 54 revolutions taking into account both directions. These are body-made turns, not just recorded requests.

| Example | To the end of the goal | The latest 10 s XZ | The latest 100 solutions: forward/turn on the spot | Observation |
|---|---:|---:|---:|---|
| Delayed 000, harbor | 7,66 m | 0 cm | 0 / 100 | He leaves the teacher's almost straight trajectory and remains spinning |
| Delayed 012, market | 27,38 m | 0 cm | 0 / 100 | Teacher walks across the street; student hardly leaves the start, 99,75% decisions - turn on the spot |
| Delayed 028, Port Streets | 2,75 m | 0 cm | 0 / 100 | It travels most of the way, then rotates near the target; angularity 19 494° |
|  005 Teaching, Lobart Field | 2,02 m | 0 cm | 0 / 94 | Comes close, then stands or turns; it doesn't reach the radius of success |

 **28 delayed travel**: **23** have a path beyond the last ≤10 with no more than 0,5 m; **1** moves locally with a displacement ≤0,5 m; **3** still moving on the limit; **1** finished early in `actor_down`. On the trainers: **22 / 0 / 3 / 1**, respectively. The specific interference and cause of NPC ’s failure by these trajectories are not established.

All three delayed successes are shown below: the teacher has them in his possession **16,80 / 18,87 / 13,57 with**, at the pupil's **19,03 / 46,47 / 21,47 with**. On these short passes, the student eventually begins to move toward the goal. A short straight path alone does not guarantee success: 000 also has a near-direct trajectory for the teacher.

**Hypothesis for the next study – shifting the distribution of learning activities.** In successful teacher training records, the stop is **3651/80 372 (4,54%)**, the turn — **14,63%**. In the 72 000 first-drive solutions added, the teacher requires a stop in **87,66%**, a turn in the first-drive **98,06%**. After the merger — **43,82% stops and 54,05% turns**. This is consistent with frequent stops and spins of new policies. The separate influence of the data distribution, loss weights, checkpoint selection criterion and number of epochs was not measured. After the stop rule is triggered, the selection and subsequent rounds are terminated.

## Malet's control at the fence

Preparation repeats [first-drive](../2026-10-17-drive/README.md) and [baseline](../2026-10-16-stuck/intentional.bench): hero in `NW_FARM1_ENTRANCE_03`, Malet displaced by `(0,0,-1400)`, hero moved to `NW_FARM1_ENTRANCE_01`, waiting **1000 ms**;  `drive-current` to `FP_ROAM_FARM1_SHEEP_09`, limit **240 with**.

**Didn't get it**, leftover **799,86 cm**.  2400 solutions **2209** – turn without forward movement, **186** – forward. The latest 10 with path zero; stuck with the requested **0** movement, fixed interval **1**. The previous policy was to control the **107,4 with**; the new round doesn't keep it.

## Trajectories from above

![ 1 round: three successful and three unsuccessful postponed couples, teacher on left, student on right](trajectories.png)

 **009, 021, 030, 000, 012, 028** pairs: all three delayed successes and one failure each from the harbor, market and port streets, with a total of six seats. On each row, the total scale of the two panels. Circle - start, square - finish, star - goal. This is a XZ trajectory in meters; the world coordinates are used only for analysis, the entry of policies is not received.

## Checks and saved files

- **23 the test was completed for 2,57 with** on Ryzen: `scripts/tests/test_nav_bc_*.py`, `scripts/tests/test_nav_drive.py`. Checked the absence of past keys in the input, the initial partition, the inclusion of unsuccessful DAgger-trips, the shift mask and its aggregation, export and GRU.
- On Ryzen collected `Gothic2Notr`, `gothic-body-runner`, `check-navpolicy`. Synthetic contract: **1000 stepping-step**, maximum logistic error **2,79×10⁻⁹**.
- **Torch ↔ NumPy:** 1000 sequential steps of delayed `episodes__033` episode, one GRU without reset. Maximum Logistics Error **5,72×10⁻⁶**, hidden **3,93×10⁻⁶**. [Figures](numpy-parity.json).
- **C++ ↔ NumPy:** 1000 consecutive initial steps of `nav-demos/episodes/000`, without resetting GRU. Error of **9,54×10⁻⁷**, **3,81×10⁻⁶**, hidden **2,53×10⁻⁶** logins, tolerance **10⁻⁴**. This is a separate reconciliation on the initial signs; Torch/NumPy above uses the cache float16. [Figures](cpp-parity.json).
- All new records checked `nav_demos.py check`: **62  132 929 decisions, `validated=true`**. Compressed samples — **2 120 462 732 byte**. [Result](dagger-check.json).
-  Mac has an engine and runner with `--parallel 2`, compilation only. Final Assembly Challenge: `ninja: no work to do`.
- Complete pytest, e2e and local model computations on Mac were not run.  git saves report, picture and numerical results; there's no weights or records.

**Weight of the best and only round:** `ryzen:/home/kaifaty/gothic-ai/nav-dagger/round-1/run/policy.navbc`, **2 467 390 byte**, epoch **17**. Nearby - `best.pt`, `last.pt`, history and settings of learning.

New recordings: **`ryzen:/home/kaifaty/gothic-ai/nav-dagger/round-1/dagger/{validation,train,control}/`**.  `nav-demos/` and `nav-drive/` are used for reading only. Cash training — `round-1/bc-cache/`; standards - `round-1/parity-real/` and `round-1/run/reference-1000.npz`; script and `pairs.jsonl` - in `round-1/`. The operating scripts of the launch - `nav-dagger/run-round.sh` and `nav-dagger/checks.sh`.

Major teams Ryzen; all the ways of withdrawal are absolute:

```bash
task=/home/kaifaty/gothic-ai/nav-dagger
out="$task/round-1"
export PATH=/home/kaifaty/gothic-ai/nav-bc/.venv/bin:$PATH
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1
lock=/home/kaifaty/gothic-ai/body-simulation.lock

flock "$lock" nvidia-smi
flock "$lock" python -I "$task/source/scripts/nav_bc_data.py" prepare \
  --source /home/kaifaty/gothic-ai/nav-demos --output "$out/bc-cache" \
  --split-index /home/kaifaty/gothic-ai/nav-bc/cache/index.json \
  --dagger-source /home/kaifaty/gothic-ai/nav-drive/dagger

# One process and one lock capture per era, transferring optimizer/GRU scales through the last.pt.
for epoch in {1..20}; do
  resume=()
  if [[ -f "$out/run/last.pt" ]]; then resume=(--resume); fi
  flock "$lock" python -I "$task/source/scripts/nav_bc_train.py" train \
    --cache "$out/bc-cache" --output "$out/run" --device cuda --threads 4 \
    --epochs "$epoch" "${resume[@]}"
  sleep 1
done
flock "$lock" python -I "$task/source/scripts/nav_bc_train.py" evaluate \
  --cache "$out/bc-cache" --output "$out/run" --device cuda
flock "$lock" python -I "$task/source/scripts/nav_bc_train.py" verify \
  --cache "$out/bc-cache" --output "$out/run" --device cpu --steps 1000
flock "$lock" python -I "$task/source/scripts/check_nav_policy.py" \
  --output "$out/parity-real" --weights "$out/run/policy.navbc" \
  --source /home/kaifaty/gothic-ai/nav-demos --steps 1000
flock "$lock" "$task/build/jivat/gothic-navpolicy-contract" \
  "$out/run/policy.navbc" "$out/parity-real/parity.bin.gz"

cp /home/kaifaty/gothic-ai/nav-drive/pairs.jsonl "$out/pairs.jsonl"
bash "$task/source/scripts/nav-drive-batch.sh" --output "$out" \
  --runner "$task/build/jivat/gothic-body-runner" \
  --assets /home/kaifaty/gothic-ai/game --save "$task/save_slot_1.sav" \
  --cache "$task/navmesh-cache" --weights "$out/run/policy.navbc" \
  --limit-ms 240000 --batch-size 3 --lock-wait 3600 --resume
flock "$lock" python -I "$task/source/scripts/nav_drive.py" analyze --output "$out"
flock "$lock" python -I "$task/source/scripts/nav_drive.py" plot \
  --output "$out" --indices 9,21,30,0,12,28
```
