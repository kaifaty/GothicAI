# First ride with GRU -trained keys

2026-10-17, stage 5 [navigation](../../../docs/navigation.md).

**Student made 0 from 31 delayed pair vs 31/31 from teacher.** On individual 30 learning pairs – **0/30**, the teacher 30/30. Malet's control at the fence — **got to 107,4 with**. Weights did not change on the results of the ride.

The direct pass of C++ coincided with `NumpyPolicy` on **1000 step-by-step**: maximum error of **2,03×10⁻⁶**, GRU — **2,00×10⁻⁶** logins, tolerance **10⁻⁴**. All right **62 travel / 147 474 solution** tested NAVDEMO and kept on Ryzen for DAgger.

## Performance and entry

[NavPolicy](../../../Jivat/common/navpolicy.cpp) reads `.navbc` and executes two convolutional branches, linear layers and GRU in normal cycles C++ float32. No new libraries; JSON squander rapidjson. Each artist has a GRU state, and at the beginning of the episode it is zero. Action – argmax of each of the six goals on 10 Hz through the existing `NpcKeys`;  NPC 's view is straight forward.

The input is taken from the same `NavDemoWriter::Snapshot`, which is recorded immediately. First, byte quantization of memory probabilities is repeated, then `encode_features`: map reduction, relative height, rationing, one-hot, roads, body, and past actual keys. Politics does not read world posture, body turn in the world, memory posture and teacher tips. The contract changes these fields and checks the invariability of the input and the result.

[NavDemos](../../../Jivat/common/navdemos.cpp) adds only test bench modes `drive`, `drive-current`, `speed` and metrics. Eye, memory, familiar roads, keys, teacher and writer of records did not change. No new access points were needed. `npc.cpp`, `testbench.cpp`, body/Simulation files, bridge, game and server Python files are unchanged.

## Pairs and conditions

All deferred pairs (31) are taken from the stored pair `nav-bc/cache/index.json`. The training part is selected by 5 different pairs of each 6 places, standard `random.Random(17)` by sorted list. The breakdown hasn't changed; all the original episodes of the teacher are successful. [Full list and outcomes](pairs.csv), [metrics of each episode](metrics.json). The teacher in comparison is a saved original trip with the same pair and seed, without a new run.

Every trip: fresh reset of the world saved seed 7, 10:00, `BAU_954_MALETH`,  240 000 limit for ms simulation. Success: distance to `goal.groundPos` in 3D <100 see, no flight or lift. Default step without changing speed. `roads on` it is switched on before the NPC transfer, so its familiarity with the roads remains the same. On trips with a given start, the hero stands in 5 m at +Z from the start; the control conditions are described separately below. `movable_vobs=0`, standard switching of CharacterVirtual distance. The Ryzen common lock was taken on the 2 pair and released between packs.

The ride and reconciliation of C++ are performed on `e219ebe2`; weight: `ryzen:~/gothic-ai/nav-drive/policy.navbc`, copy of the original `nav-bc/run/policy.navbc`, SHA-256 `ace13a86c73564f5ab4682bc77237ca0c5e8321cee67c4e83339b90b9fef4038`.

## Profitability, time and stuckness

Student time is the median of all trips/median of successful trips; teacher time is the median of all pairs of the corresponding line. Each unsuccessful move of the student ended at the 240 limit with the. The full time of each move is in CSV.

| Sample/place | Apprentice | Teacher | Student, all/success, with | Teacher, with | Stucks | Moves stopping ≥3 s |
|---|---:|---:|---:|---:|---:|---:|
| Deferred: All | 0/31 | 31/31 | 240,00 / — | 40,17 | 30 | 31 |
| Deferred: Market | 0/5 | 5/5 | 240,00 / — | 40,17 | 2 | 5 |
| Deferred: Harbour | 0/6 | 6/6 | 240,00 / — | 58,28 | 7 | 6 |
| Deferred: Onara Farm | 0/6 | 6/6 | 240,00 / — | 35,70 | 7 | 6 |
| Deferred: Lobart Farm | 0/6 | 6/6 | 240,00 / — | 39,35 | 4 | 6 |
| Deferred: Port streets | 0/6 | 6/6 | 240,00 / — | 57,37 | 0 | 6 |
| Deferred: Upper quarter | 0/2 | 2/2 | 240,00 / — | 111,00 | 10 | 2 |
| Educators: all | 0/30 | 30/30 | 240,00 / — | 44,53 | 14 | 30 |
| Educators: The Market | 0/5 | 5/5 | 240,00 / — | 91,73 | 2 | 5 |
| Teachers: Harbour | 0/5 | 5/5 | 240,00 / — | 57,13 | 2 | 5 |
| Educators: Onara Farm | 0/5 | 5/5 | 240,00 / — | 35,63 | 5 | 5 |
| Teachers: Lobart Farm | 0/5 | 5/5 | 240,00 / — | 39,43 | 2 | 5 |
| Trainers: Port streets | 0/5 | 5/5 | 240,00 / — | 60,77 | 3 | 5 |
| Teaching: Upper quarter | 0/5 | 5/5 | 240,00 / — | 102,37 | 0 | 5 |

The keys are stuck: behind the slides 3 shift-in XZ <50 cm and the progressive action requested at least 1,5 window. Covering windows are combined into episodes. This is a separate counter test bench: the standard `goTo` detector needs a target native stroke, which does not have the keys. The stop ≥3 s in the table also sees the turn in place and the neutral keys: 3D offset between the ends of the 3-second window ≤25 cm.

In deferred pairs, the total 2725,90 with keys stuck, a maximum of one episode of 225,90 s; in the training, 1168,90 and 213,50 s

## Causes of failure

As in the teacher's report: the diagnosis is determined by the actual 3D trajectory over the last ≤10 s First, there is no path, then early termination of `isDown()`, then immobility, local movement and movement at the limit.  `body_blocked` is not considered a diagnosis by itself. The specific object-interference and cause of damage according to these data are not established.

| Observation | Deferred | Teaching | Controlling |
|---|---:|---:|---:|
| There's no way to go | 0 | 0 | 0 |
| NPC knocked out | 0 | 0 | 0 |
| Path over the last ≤10 s ≤0,5 m | 30 | 28 | 0 |
| Path >0,5 m, displacement ≤0,5 m | 0 | 0 | 0 |
| Moved near the limit | 1 | 2 | 0 |

| Pair | Observation | To the target, m | Last ≤10 s: path/shift, m |
|---|---|---:|---:|
| train 000 | Path over the last ≤10 s ≤0,5 m | 22,84 | 0,00 / 0,00 |
| train 001 | Path over the last ≤10 s ≤0,5 m | 39,84 | 0,00 / 0,00 |
| train 002 | Path over the last ≤10 s ≤0,5 m | 9,01 | 0,00 / 0,00 |
| train 003 | Path over the last ≤10 s ≤0,5 m | 12,86 | 0,00 / 0,00 |
| train 004 | Path over the last ≤10 s ≤0,5 m | 16,78 | 0,01 / 0,00 |
| train 005 | Path over the last ≤10 s ≤0,5 m | 137,12 | 0,00 / 0,00 |
| train 006 | Path over the last ≤10 s ≤0,5 m | 33,81 | 0,00 / 0,00 |
| train 007 | Path over the last ≤10 s ≤0,5 m | 29,34 | 0,00 / 0,00 |
| train 008 | Path over the last ≤10 s ≤0,5 m | 19,70 | 0,00 / 0,00 |
| train 009 | Path over the last ≤10 s ≤0,5 m | 37,29 | 0,00 / 0,00 |
| train 010 | Path over the last ≤10 s ≤0,5 m | 11,79 | 0,00 / 0,00 |
| train 011 | Path over the last ≤10 s ≤0,5 m | 69,63 | 0,00 / 0,00 |
| train 012 | Path over the last ≤10 s ≤0,5 m | 23,48 | 0,00 / 0,00 |
| train 013 | Moved near the limit | 4,93 | 6,92 / 6,88 |
| train 014 | Moved near the limit | 27,10 | 8,98 / 8,34 |
| train 015 | Path over the last ≤10 s ≤0,5 m | 31,36 | 0,00 / 0,00 |
| train 016 | Path over the last ≤10 s ≤0,5 m | 41,92 | 0,00 / 0,00 |
| train 017 | Path over the last ≤10 s ≤0,5 m | 6,27 | 0,00 / 0,00 |
| train 018 | Path over the last ≤10 s ≤0,5 m | 125,88 | 0,00 / 0,00 |
| train 019 | Path over the last ≤10 s ≤0,5 m | 14,85 | 0,30 / 0,26 |
| train 020 | Path over the last ≤10 s ≤0,5 m | 39,87 | 0,00 / 0,00 |
| train 021 | Path over the last ≤10 s ≤0,5 m | 26,89 | 0,00 / 0,00 |
| train 022 | Path over the last ≤10 s ≤0,5 m | 22,39 | 0,00 / 0,00 |
| train 023 | Path over the last ≤10 s ≤0,5 m | 12,91 | 0,00 / 0,00 |
| train 024 | Path over the last ≤10 s ≤0,5 m | 27,97 | 0,00 / 0,00 |
| train 025 | Path over the last ≤10 s ≤0,5 m | 25,29 | 0,00 / 0,00 |
| train 026 | Path over the last ≤10 s ≤0,5 m | 33,55 | 0,00 / 0,00 |
| train 027 | Path over the last ≤10 s ≤0,5 m | 35,13 | 0,00 / 0,00 |
| train 028 | Path over the last ≤10 s ≤0,5 m | 28,95 | 0,00 / 0,00 |
| train 029 | Path over the last ≤10 s ≤0,5 m | 21,64 | 0,00 / 0,00 |
| validation 000 | Path over the last ≤10 s ≤0,5 m | 9,40 | 0,00 / 0,00 |
| validation 001 | Path over the last ≤10 s ≤0,5 m | 34,01 | 0,00 / 0,00 |
| validation 002 | Path over the last ≤10 s ≤0,5 m | 30,11 | 0,00 / 0,00 |
| validation 003 | Path over the last ≤10 s ≤0,5 m | 22,27 | 0,00 / 0,00 |
| validation 004 | Path over the last ≤10 s ≤0,5 m | 40,42 | 0,00 / 0,00 |
| validation 005 | Path over the last ≤10 s ≤0,5 m | 19,17 | 0,00 / 0,00 |
| validation 006 | Path over the last ≤10 s ≤0,5 m | 21,41 | 0,00 / 0,00 |
| validation 007 | Path over the last ≤10 s ≤0,5 m | 23,06 | 0,00 / 0,00 |
| validation 008 | Path over the last ≤10 s ≤0,5 m | 66,81 | 0,00 / 0,00 |
| validation 009 | Path over the last ≤10 s ≤0,5 m | 56,47 | 0,00 / 0,00 |
| validation 010 | Path over the last ≤10 s ≤0,5 m | 18,06 | 0,00 / 0,00 |
| validation 011 | Path over the last ≤10 s ≤0,5 m | 15,51 | 0,00 / 0,00 |
| validation 012 | Path over the last ≤10 s ≤0,5 m | 25,73 | 0,50 / 0,48 |
| validation 013 | Path over the last ≤10 s ≤0,5 m | 12,04 | 0,00 / 0,00 |
| validation 014 | Path over the last ≤10 s ≤0,5 m | 26,20 | 0,00 / 0,00 |
| validation 015 | Path over the last ≤10 s ≤0,5 m | 24,54 | 0,00 / 0,00 |
| validation 016 | Path over the last ≤10 s ≤0,5 m | 14,25 | 0,00 / 0,00 |
| validation 017 | Path over the last ≤10 s ≤0,5 m | 29,36 | 0,00 / 0,00 |
| validation 018 | Path over the last ≤10 s ≤0,5 m | 35,99 | 0,01 / 0,00 |
| validation 019 | Path over the last ≤10 s ≤0,5 m | 36,31 | 0,00 / 0,00 |
| validation 020 | Moved near the limit | 154,06 | 8,63 / 8,48 |
| validation 021 | Path over the last ≤10 s ≤0,5 m | 19,15 | 0,00 / 0,00 |
| validation 022 | Path over the last ≤10 s ≤0,5 m | 12,04 | 0,00 / 0,00 |
| validation 023 | Path over the last ≤10 s ≤0,5 m | 39,53 | 0,00 / 0,00 |
| validation 024 | Path over the last ≤10 s ≤0,5 m | 33,58 | 0,00 / 0,00 |
| validation 025 | Path over the last ≤10 s ≤0,5 m | 27,93 | 0,00 / 0,00 |
| validation 026 | Path over the last ≤10 s ≤0,5 m | 37,60 | 0,00 / 0,00 |
| validation 027 | Path over the last ≤10 s ≤0,5 m | 36,43 | 0,00 / 0,00 |
| validation 028 | Path over the last ≤10 s ≤0,5 m | 10,13 | 0,00 / 0,00 |
| validation 029 | Path over the last ≤10 s ≤0,5 m | 36,72 | 0,00 / 0,00 |
| validation 030 | Path over the last ≤10 s ≤0,5 m | 10,14 | 0,00 / 0,00 |

Control prepared as [intentional.bench](../2026-10-16-stuck/intentional.bench): hero in `NW_FARM1_ENTRANCE_03`, Malet displaced by `(0,0,-1400)`, hero moved to `NW_FARM1_ENTRANCE_01`, waiting for 1000 ms. Then the student leads the current posture to `FP_ROAM_FARM1_SHEEP_09`. Outcome — **107,40 c, to the goal 98,67 see, 0 translation keys**; one stop ≥3 s. Student limit 240 s; the historical direct native move in the initial control lasted 40 with and gave a 28,867 stuck with the. It's a comparison of different performers.

## Trajectories from above

![Six pairs: the teacher’s saved path and the student’s live ride](trajectories.png)

On each row, the same scale of the two panels; circle - start, square - finish, star - goal. Unsuccessful couples from all six places are shown: the second line is Lobart's training pair, the rest are postponed. Coordinates in metres; this is debugging visualization, these coordinates don't come to politics.

## DAgger

All the records are in `ryzen:~/gothic-ai/nav-drive/dagger/{validation,train,control}/`. `keys` — the decision of the unaltered teacher from the current state of the student; `previous_keys` — actual action of the student on the previous decision. `actions.txt` maintains the actual student keys and neutral terminal string. Format `NAVDEMO` version 1 and `learner_input()` unchanged.

Minimally extended [nav_demos.py](../../../scripts/nav_demos.py) verification: with `episode.json.drive=true`, the past keys are checked against `actions.txt`, and the tags remain teacher’s. Regular demonstrations still require matching actions and labels. Discrepancies within and between reading blocks, including corrupted recordings, checked.

`python3 -I scripts/nav_demos.py check` passed **62  147 474 decisions**, `validated=true`; compressed — **2 005 810 214 byte (1,868 GiB)**. [Results of the verification](dagger-check.json).

Proportion of decisions with the mismatch of the student’s argmax and the teacher’s response in the student’s state visited:

| Head | Deferred | Teaching | Controlling | All right 62 |
|---|---:|---:|---:|---:|
| Go/back | 54,55% | 39,59% | 48,42% | 47,20% |
| sideways | 0,00% | 0,00% | 0,00% | 0,00% |
| Turn | 73,92% | 65,14% | 73,93% | 69,64% |
| Step/run | 0,00% | 0,00% | 0,00% | 0,00% |
| Jump | 0,00% | 0,00% | 0,00% | 0,00% |
| Get in | 0,00% | 0,00% | 0,00% | 0,00% |
| Any head | 77,74% | 70,13% | 76,91% | 74,02% |

Student failures preserved completely. Retraining was not carried out; `scripts/nav_bc_*` left unchanged. The current `prepare` filters `success=false`, so the next DAgger round should include the student’s unsuccessful trips: their teacher’s responses remain valid markup.

## Cost C++

Ryzen 3950X, one thread, RelWithDebInfo build, without fast-math and external mathematics. Each 100 ms, one live observation is encoded once and passes through the 20/50 of individual states GRU. This is a measurement of the direct pass price for the number of performers;  20/50 physics of different bodies is not measured. First 30 decisions – warming up, next 100 clocks measured. Libra loading, sensor collection, teacher and recording excluded from pass time.

| Conditions NPC | Measured passageways | Passage, median/ p95, μx | Entry coding, μx | The whole population tact, MS |
|---:|---:|---:|---:|---:|
| 20 | 2000 | 237,20 / 288,12 | 355,99 / 373,19 | 5,18 / 5,37 |
| 50 | 5000 | 232,94 / 259,07 | 352,98 / 369,64 | 12,11 / 12,53 |

The last column includes one common input coding; living NPC everyone needs entry. [Exact numbers](performance.json).

MacBook Apple M1 Pro, one thread, the same 13 with and 20 states: **263,33 / 296,59 µs** pass, **138,98 / 152,42 µs** encoding, whole clock **5,48 / 5,78 ms**. Before the start, `LC_ALL=C pgrep -f '^[^ ]*Gothic2Notr -g'` returned an empty result; guard the collector checked it out again. [Figures Mac](performance-mac.json).

## Checks

-  Ryzen is collected by `Gothic2Notr` and `gothic-body-runner`; `check-navpolicy` passed on small synthetic scales and 1000 steps, logit error 1,86265×10⁻⁹.
- Real reconciliation: first 1000 consecutive `nav-demos/episodes/000` solutions, initial trained weights, one continuous GRU without reset. Sign error 9.53674e-07logit 2.02656e-06condition 1.99676e-06. [Figures](parity.json). Fixtures remain in `~/gothic-ai/nav-drive/parity-real/` and `build/navpolicy-fixture/`.
- Six spots Python-tests DAgger passed 0,57 s including the preservation of fractional axes in previous demonstrations.
-  Mac has an engine and runner, compilation only, parallel=2; final check of the relevance of the assembly passed.
-  20 states are measured in Mac after the game was completed and two empty checks were completed pgrep. Other local model calculations were not started.
- Full pytest, e2e and live language models not running. Weights and entries in git not added.

## Repeat

[Collector and analysis](../../../scripts/nav_drive.py), [lock-pack](../../../scripts/nav-drive-batch.sh), [contractor](../../../scripts/check_nav_policy.py). All teams are executed on Ryzen; new riding requires a new output or `--resume` to continue the existing set.

```bash
task=/home/kaifaty/gothic-ai/nav-drive
export PATH=/home/kaifaty/gothic-ai/nav-bc/.venv/bin:$PATH
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1
flock /home/kaifaty/gothic-ai/body-simulation.lock \
  cmake --build "$task/build" --target Gothic2Notr gothic-body-runner check-navpolicy --parallel 12
flock /home/kaifaty/gothic-ai/body-simulation.lock \
  python3 -I "$task/source/scripts/check_nav_policy.py" --output "$task/parity-real" \
    --weights "$task/policy.navbc" --source /home/kaifaty/gothic-ai/nav-demos --steps 1000
flock /home/kaifaty/gothic-ai/body-simulation.lock \
  "$task/build/jivat/gothic-navpolicy-contract" "$task/policy.navbc" "$task/parity-real/parity.bin.gz"
python3 -I "$task/source/scripts/nav_drive.py" prepare --output "$task"
args=(--output "$task" --runner "$task/build/jivat/gothic-body-runner"
      --assets /home/kaifaty/gothic-ai/game --save "$task/save_slot_1.sav"
      --cache "$task/cache" --weights "$task/policy.navbc")
bash "$task/source/scripts/nav-drive-batch.sh" "${args[@]}" --resume
flock /home/kaifaty/gothic-ai/body-simulation.lock \
  python3 -I "$task/source/scripts/nav_drive.py" speed "${args[@]}" --resume
flock /home/kaifaty/gothic-ai/body-simulation.lock \
  python3 -I "$task/source/scripts/nav_demos.py" check "$task/dagger"
flock /home/kaifaty/gothic-ai/body-simulation.lock \
  python3 -I "$task/source/scripts/nav_drive.py" analyze --output "$task"
flock /home/kaifaty/gothic-ai/body-simulation.lock \
  python3 -I "$task/source/scripts/nav_drive.py" plot --output "$task" --indices 0,36,12,20,23,29
```
