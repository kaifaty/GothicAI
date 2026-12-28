# The pace of entry of navigation policy (`.navbc` v5) — 2026-11-03

 2026-11-03 user decision: The pace (step or run) is set by the game, later perhaps a separate small network rather than a navigation network. Companion mode is always running. The basis - [forced-moment HD/r1](../2026-11-01-forced-pace/README.md): at the same imposed pace, the loss of r1 in profitability disappeared; HD it is a step away from worse, 75% vs 88%. Here are made format, converter, training, output in C++ and test bench. Full learning and validation didn't start: this is the next challenge.

## Format

- **Number of format — 5.** The brief name for the new format is v3, but the numbers 3 (HD) and 4 (BC4) are already occupied by weights on the scales NAS. Repeating the number would be breaking the reading of the old scales, so the new format is a new one — `.navbc` v5.
- **Entry: HD (v3) and one number after body:** walk=1, run=0. `preprocessing.vector_order = [eye, roads, body, pace]`, `input_fields` ending `pace`vector 2167 instead 2166. NAVDEMO v2,  near 10×64×64 and far 10×50×100,  3 or 4 version of the scales - like HD.
- **Heads:** forward, strafe, turn, maneuver;  walk head no. Temperatures, if any, are for these four.
- **Reading:** Torch (`nav_bc_model.py`), NumPy (`nav_bc_numpy.py`) and C++ (`NavPolicy`) read v1–v5; older weights are working as before.  v5 C++ `encode(observation, walk)` requires a pace, `step()` returns a `keys.walk` equal to input. `NumpyPolicy.sample(..., walk=)` requires a pace exactly for v5.

## converter v3 → v5

[`nav_pace_convert.py`](../../../scripts/nav_pace_convert.py) reads the HD `last.pt` + `policy.navbc` pair and first checks that the `.navbc` tensors are bitwise equal `last.pt`. All weights are copied, `vector_encoder.0.weight` adds a zero column of tempo input, the head walk is discarded.  `last.pt` (with auxiliary heads, without an optimizer) and `policy.navbc`. Before writing, NumPy compares HD and v5 at random recurrent inputs at both rates.

HD — `/mnt/shared/gothic-ai/archive/nav-dagger3-20261030/hd-run`: `policy.navbc` sha256 `304ea6c6…251a6b`, `last.pt` `2d0640fa…03be43`; files are only readable. Result — `/mnt/shared/gothic-ai/nav-pace-input/pace-from-hd/`, `policy.navbc` sha256 `c26f40c3…6fc542`. Logistics and Probabilities divergence of all four heads – **0,0** on 256 steps at each pace (seed 20261103): the zero column does not change a single bit. The `test_pace_conversion_keeps_hd_distributions_and_matches_torch` test tests the same for small HD: head walk shifty 3,0 discarded, probability error <10⁻⁶, Torch v5 is the same as NumPy, initialization of learning from HD gives the same tensors as the converter.

## Training

`nav_bc_train.py train --pace-input` teaches v5 on ready-made HD cache, including on the unit `--aggregate-cache`. Tempo input – the teacher’s walk tag on the same solution, taken from cache tags; no new cache.  walk tag doesn't learn. Changes of action are counted without walk; global weight of `clip(N/n_I, 1, 10)` is calculated by caches. The weight of the rest of the heads is the same: (2, 1, 2, 1)/7. `--init` receives HD `last.pt` (with the same conversion as the converter) or v5 `last.pt`. Direct read of records (`--source`), BC4 input and PPO. `--pace-input` with any cache other than HD (version of 5), and with `--source`, the Cache will fail immediately after reading the index, before selecting a coach, and before creating a output folder. Previously, the compact cache version 3 silently taught the previous model with a head walk. Checks `test_pace_input_refuses_compact_caches_before_choosing_a_trainer` (3 cache versions and 4).

## Test setup

- `nav_rl.py drive --force-pace walk|run` (or `JIVAT_NAV_FORCE_PACE`) for v5 puts in the tempo and key walk. For the old scales only the key changes, as in the PR #676.
- The `follow` (follow family and live-set follow locations) target always runs at a forced pace. This also applies to the old scales with the flag; without a flag, the old weights do not change.
- No `drive` flag with v5 fails: "Pace-input weights (.navbc v5) need --force-pace walk|run; the stand never picks a pace by default". Runner fails to load weights, `population` v5 does not accept.
- `episode.json` writer `pace_input` factual `pace` (`walk`, `run` or `null`).
- **Live kit.** The pace of the place is set by the `pace` field in [`scripts/nav-live/scenarios.json`](../../../scripts/nav-live/scenarios.json) and goes to the frozen `qualified-suite.json`: follow (№3) — run, rerouting (2, three positions)  walkThe other seven seats — run. The set rejects follow not with run. For scales v5 `nav_live.py` puts `JIVAT_NAV_FORCE_PACE` c the game environment within the application gq the sender's environment does not send, but `nav-live.sh` inherited value. The tempo is written in `episode.json` (`forced_pace`) and `summary.json` (`forced_pace` and applied `pace`). For v5, he's entering into `identity.json`; no `pace` with v5 is denied. Older weights (v1–v4) go without pace, their teams and `identity.json` are the same.
- In a normal game, v5 is not included. The rule of the stage "into the world" is recorded in [navigation.md](../../../docs/navigation.md#how-it-works-now): pace from the NPC walking mode, companion - running.

## Checks

All the heavy checks went to Ryzen via `gq batch` under the `nav_job.py`: [`nav-pace-remote.sh`](../../../scripts/nav-pace-remote.sh) `smoke`, `drive`, `teacher`. Results — `/mnt/shared/gothic-ai/nav-pace-input/{smoke,drive,teacher,pace-from-hd}`.

###  Torch/NumPy/C++, 1000 steps parity

Synthetic weights and records — `check_nav_policy.py --weight-version N`. Real weights – 1000 recorded steps of one v4 `approach-000109916a16455a` (NAVDEMO v2) episode with state transfer GRU. For v5, the input tempo is the walk key of the teacher recording, as in learning. C++ also checks that tempo sets walk key and that changing the teacher keys and privileged fields does not change the signs.

| Libra | Format | Torch−NumPy: logistic / hidden | Signs C++ | C++−NumPy: logistic / hidden |
|---|---:|---|---:|---|
| synthetic v1 | 1 | 3,73·10⁻⁹ / 5,59·10⁻⁹ | 0 | 2,79·10⁻⁹ / 5,59·10⁻⁹ |
| synthetic v2 | 2 | 3,73·10⁻⁹ / 5,59·10⁻⁹ | 0 | 3,73·10⁻⁹ / 5,59·10⁻⁹ |
| synthetic v3 | 3 | 1,86·10⁻⁹ / 5,59·10⁻⁹ | 0 | 1,86·10⁻⁹ / 7,45·10⁻⁹ |
| synthetic v4 | 4 | 2,33·10⁻⁹ / 5,59·10⁻⁹ | 0 | 1,86·10⁻⁹ / 5,59·10⁻⁹ |
| synthetic v5 | 5 | 1,86·10⁻⁹ / 5,59·10⁻⁹ | 0 | 1,86·10⁻⁹ / 5,59·10⁻⁹ |
| HD (`hd-run`) | 3 | 8,58·10⁻⁶ / 8,37·10⁻⁶ | 0 | 7,87·10⁻⁶ / 9,48·10⁻⁶ |
| v5 from HD | 5 | 1,22·10⁻⁵ / 1,11·10⁻⁵ | 0 | 7,87·10⁻⁶ / 9,48·10⁻⁶ |
| smoke, 1 epoch | 5 | 1,38·10⁻⁵ / 1,46·10⁻⁵ | 0 | 1,93·10⁻⁵ / 2,15·10⁻⁵ |

Admission 10⁻⁴. U v5 from HD divergence C++−NumPy same as HD. `gothic-navpolicy-contract --memory` passed for all eight weights: 9 cases of memory configuration (BC4 — 3), 6 incorrect metadata, 4 incorrect ones override.

### One era

 HD caches from the first eight train episodes of v4 (`/mnt/shared/gothic-ai/archive/nav-demos-v4-20261029`, manifest) and v5 (`/mnt/shared/gothic-ai/nav-lean-data/corpus-v5`, `reports/navigation/2026-10-22-demos-v5/manifest.json`); memory-stuff 4. Initialization – v5 from HD. One epoch at a time GPU, batch 8, TBPTT 64, lr 0,0003, seed 17: **6981 decision** (point 4113, approach 2868), **16,6 with**, loss **0,439352** (forward 0,4713, strafe 0,4547, turn 0,8300, maneuver 0,000256, stuck 0,0124, next_near 0,0133); finality. Action changes without walk: 3685 from 6981, weight 1,8944. Exports: `.navbc` v5 with memory 4, sha256 `288decb2…37f29a`; it is read by NumPy and C++ (the line "smoke"above). Cache removed after application.

### Test setup

 `eecf02f69058` application (a snapshot of the `abcf1215039d3f9a560c`), runner branch-and runner from main `1539faa3c` same base `032e902a…0b14b` (only reading with NAS). Validation v5 (`/mnt/shared/gothic-ai/nav-demos-v5/manifest.json`), first scenario of each family of point, object, follow_below_gate (0, 60, 239), action seed 18102027, lean, CV, sampling, β=0limit 240 s Weights v5 — v5 from HD. Share walk judged by the line of decision `actions.txt` without the last line: this is a key reset after the end of the episode, in it walk=1 scaled.

| Weights/flag | Family | Success | Time, ms | Decisions | `pace` | walk, % | sha256 actions |
|---|---|---|---:|---:|---|---:|---|
| v5 / run | point | yes | 21233 | 213 | run | 0 | `6af8ac95…` |
| v5 / run | object | yes | 12567 | 126 | run | 0 | `8e93f2e9…` |
| v5 / run | follow | yes | 240000 | 2400 | run | 0 | `6ba7930d…` |
| v5 / walk | point | yes | 77833 | 779 | walk | 100 | `953a9263…` |
| v5 / walk | object | yes | 48167 | 482 | walk | 100 | `c4f0b09a…` |
| v5 / walk | follow | yes | 240000 | 2400 | run | 0 | `6ba7930d…` |

- follow  `--force-pace walk` runs and repeats follow with `run` byte: both flags have the same input and key.
- Older non-flag formats: `actions.txt` and `trajectory.txt` branches and main coincided byte in 9/9 episodes (three per format; seed 18102027, same three scenarios). Weights just read.

| Format | Libra (sha256) | Family | Success | Time, ms | Decisions | walk, % | actions main = branch | trajectory main = branch |
|---|---|---|---|---:|---:|---:|---|---|
| v1 | PPO it35 `archive/nav-ppo/run/iter-000035/update` (`6bd12291…`) | point | yes | 74100 | 741 | 100 | `6cda59ed…` yes | `d125935d…` yes |
| v1 | | object | yes | 45400 | 454 | 100 | `59d1bd5b…` yes | `ef6c0cc7…` yes |
| v1 | | follow | no | 240000 | 2400 | 100 | `f7d4956d…` yes | `9a0d6394…` yes |
| v2 | BC3 `archive/nav-bc3-20261029/run/it35` (`7e603b76…`) | point | yes | 22233 | 223 | 13,5 | `8a7f523a…` yes | `120b8397…` yes |
| v2 | | object | yes | 37367 | 374 | 85,6 | `42c4ba11…` yes | `442979e5…` yes |
| v2 | | follow | yes | 240000 | 2400 | 71,9 | `2617033a…` yes | `17db8cd3…` yes |
| v3 | HD `archive/nav-dagger3-20261030/hd-run` (`304ea6c6…`) | point | yes | 75633 | 757 | 100 | `9b6a8b0c…` yes | `3de936d4…` yes |
| v3 | | object | yes | 50333 | 504 | 98,6 | `e14efdd2…` yes | `d76fc87d…` yes |
| v3 | | follow | yes | 240000 | 2400 | 77,5 | `b9cf206b…` yes | `21c0af25…` yes |

  The branch `pace_input=false`, `pace=null`. The first comparison of HD with main `479573c94` ( `26410e7fa255` application) yielded the same hashes.
-  `nav_rl.py drive` flagless with v5 comes with 1 code before game launch: "Pace-input weights (.navbc v5) need --force-pace walk|run; the stand never picks a pace by default".
- If you bypass this Python, runner will fail to load the scales: "Runner rejected advance: navdemos: pace-input weights (.navbc v5) need JIVAT_NAV_FORCE_PACE=walk|run (nav_rl.py drive --force-pace); the stand never picks a pace by default". `episode.json` it doesn't appear.
- Outcome — `/mnt/shared/gothic-ai/nav-pace-input/drive/drive.json`.

### Alive smoke v5

 `64f6a785d4b3`, gq quick with window, same shot `abcf1215…`. Build Gothic2Notr from a picture, `nav_live.run_episode` without recording video, v5 weight from HD, place and pace from the image `scripts/nav-live/scenarios.json`. Limit reduced to 5 s: checks the road to decisions, not profitability.

| Place | `pace` place | `forced_pace` | applied `pace` | Decisions | Decisions in step | Episode summary |
|---|---|---|---|---:|---:|---|
| 03-follow-hero | run | run | run | 50 | 0 | `follow_band_below_threshold` |
| 02-routine-return-forest-tree | walk | walk | walk | 50 | 50 | `path_timeout` |
| 05-wall-pocket | run | run | run | 50 | 0 | `path_timeout` |

Outcome — `/mnt/shared/gothic-ai/nav-pace-input/live/live.json`. Test `test_live_game_gets_frozen_place_pace_only_for_pace_input_weights` check the environment of the game follow, routine-return and other places v5 and v3. The sender's value does not reach the game.

### Launcher

- Each `nav-pace-remote.sh` application comes from its immutable image `~/gothic-ai/nav-pace-input/source/<хеш>`. The hash is taken by `Jivat/`, `scripts/`, `AGENTS.md` and manifest v5; the copy is first placed in a temporary folder and renamed. The existing image is not overwritten, and re-run with other source codes creates a new folder. Main lie `main/<ревизия>`.
- Build, venv, navmesh cache and work files each application has its own (`build/<этап>-<снимок>`, `venv-<этап>`, `work/<этап>-<снимок>`).
-  drive and live are verified by separate teams with explicit stop to disk and build: "run the smoke stage first", "no converted weights", "missing main snapshot".  `test -f … && test -x …` under `set -e` did not stop the application. Checking `test_pace_launcher_stops_each_missing_precondition_explicitly`.

### Tests and assembly

- Mac: `scripts/build-engine.sh` — exit 0; `gothic-navpolicy-contract` assembled, synthetic v5 on 200 steps: 0 signs, logins 1,86·10⁻⁹. `python3 scripts/check.py run` after the revision scripts — 546 passed, scripts-torch — 55 passed and 35 subtests.
- Ryzen (smoke): `test_nav_bc_model.py`, `test_nav_bc_train.py`, `test_nav_bc_contract.py`, `test_nav_bc_data.py`, `test_nav_rl.py`, `test_nav_drive.py` — 280 passed, 35 subtests.  smoke `3222bf54fb85` — 330 s, exit 0.

## Teacher's step and setting

[`nav_pace_teacher.py`](../../../scripts/nav_pace_teacher.py) I read all train records from the same manifest: v4 — 602 episode / 405 626 decisions v5 — 700 / 405 599 ( `04b282e2a9e4`, 45 s, 12 processes). For each solution, the teacher’s walk key and three student inputs of the same solution are taken:

- **eye-opener** — near-beam |normal_y| < 0,5 (steer surface), distance along the beam;
- **wall** — the nearest near-memory 64×64 (25 cm) cell with wall ≥ 0,5, from the center of the card;
- **goal** — `roads.goal_distance_cm`.

Full numbers — [`teacher-pace.json`](teacher-pace.json). Below are facts, without any conclusions about behavior.

| Corps | Family | Episodes | Decisions | walk, % |
|---|---|---:|---:|---:|
| v4 | approach | 61 | 27891 | 56.8 |
| v4 | follow_below_gate | 61 | 146400 | 60.2 |
| v4 | jump | 126 | 9905 | 54.4 |
| v4 | object | 101 | 50396 | 91.8 |
| v4 | point | 253 | 171034 | 90.5 |
| v4 | **everything** | 602 | 405626 | 76.5 |
| v5 | approach | 62 | 22501 | 41.5 |
| v5 | follow_below_gate | 61 | 146400 | 62.6 |
| v5 | jump | 125 | 9470 | 52.8 |
| v5 | object | 101 | 32978 | 83.6 |
| v5 | point | 310 | 171089 | 92.2 |
| v5 | water | 41 | 23161 | 95.4 |
| v5 | **everything** | 700 | 405599 | 77.3 |

**Nearest sharp hit of an eye.** In the cell - decisions / share walk, %.

| Corps | Family | <1 m | 1–2 m | 2–4 m | ≥4 m or not |
|---|---|---:|---:|---:|---:|
| v4 | approach | 15916 / 68.1 | 6819 / 30.5 | 4911 / 58.4 | 245 / 26.1 |
| v4 | follow_below_gate | 28144 / 56.5 | 50936 / 63.5 | 64850 / 60.6 | 2470 / 24.9 |
| v4 | jump | 8033 / 50.6 | 1351 / 71.9 | 253 / 75.5 | 268 / 60.8 |
| v4 | object | 9730 / 92.1 | 13913 / 89.7 | 10557 / 91.4 | 16196 / 93.7 |
| v4 | point | 33009 / 86.2 | 60520 / 89.4 | 49490 / 93.0 | 28015 / 93.4 |
| v4 | **everything** | 94832 / 71.9 | 133539 / 76.4 | 130061 / 75.4 | 47194 / 89.4 |
| v5 | approach | 11100 / 53.6 | 7664 / 31.0 | 3340 / 28.0 | 397 / 16.6 |
| v5 | follow_below_gate | 26553 / 65.4 | 50834 / 65.2 | 66142 / 61.0 | 2871 / 25.7 |
| v5 | jump | 7618 / 48.9 | 1293 / 70.2 | 261 / 77.4 | 298 / 54.7 |
| v5 | object | 5573 / 79.5 | 8465 / 81.3 | 7409 / 83.9 | 11531 / 87.0 |
| v5 | point | 24686 / 89.8 | 60087 / 92.4 | 52461 / 92.8 | 33855 / 92.5 |
| v5 | water | 2233 / 82.5 | 5655 / 93.6 | 7791 / 98.3 | 7482 / 97.7 |
| v5 | **everything** | 77763 / 71.4 | 133998 / 77.7 | 137404 / 75.7 | 56434 / 87.9 |

**Nearest wall cell in near memory.** In the cell - decisions / share walk, %.

| Corps | Family | <1 m | 1–2 m | 2–4 m | ≥4 m or not |
|---|---|---:|---:|---:|---:|
| v4 | approach | 17403 / 65.8 | 4728 / 25.2 | 4910 / 58.8 | 850 / 38.4 |
| v4 | follow_below_gate | 31277 / 53.6 | 42582 / 64.5 | 58301 / 61.5 | 14240 / 56.8 |
| v4 | jump | 8810 / 52.1 | 771 / 77.6 | 92 / 63.0 | 232 / 63.4 |
| v4 | object | 8807 / 89.5 | 8589 / 87.5 | 12087 / 91.3 | 20913 / 94.8 |
| v4 | point | 38839 / 85.9 | 47367 / 89.1 | 48596 / 93.0 | 36232 / 93.7 |
| v4 | **everything** | 105136 / 70.4 | 104037 / 75.9 | 123986 / 76.7 | 72467 / 86.0 |
| v5 | approach | 12775 / 51.2 | 5587 / 30.9 | 3465 / 23.1 | 674 / 38.6 |
| v5 | follow_below_gate | 37153 / 67.5 | 37848 / 61.1 | 56075 / 60.9 | 15324 / 60.4 |
| v5 | jump | 8414 / 50.4 | 709 / 76.6 | 104 / 78.8 | 243 / 52.7 |
| v5 | object | 7185 / 81.2 | 6059 / 82.5 | 7947 / 82.8 | 11787 / 86.0 |
| v5 | point | 33203 / 90.7 | 48701 / 93.6 | 52112 / 92.0 | 37073 / 91.8 |
| v5 | water | 3326 / 82.7 | 4305 / 94.8 | 10595 / 98.4 | 4935 / 98.1 |
| v5 | **everything** | 102056 / 73.1 | 103209 / 77.6 | 130298 / 76.8 | 70036 / 83.8 |

**Distance to target.** In the cell - decisions / share walk, %.

| Corps | Family | <5 m | 5–20 m | 20–50 m | ≥50 m |
|---|---|---:|---:|---:|---:|
| v4 | approach | 5012 / 90.3 | 9936 / 50.9 | 10000 / 46.1 | 2943 / 56.6 |
| v4 | follow_below_gate | 121793 / 70.1 | 15784 / 9.0 | 8646 / 15.4 | 177 / 4.5 |
| v4 | jump | 9628 / 53.9 | 277 / 73.3 | 0 / — | 0 / — |
| v4 | object | 7657 / 96.8 | 24478 / 92.9 | 14566 / 88.2 | 3695 / 88.3 |
| v4 | point | 13235 / 95.2 | 63798 / 90.3 | 86104 / 90.6 | 7897 / 82.6 |
| v4 | **everything** | 157325 / 73.2 | 114273 / 76.2 | 119316 / 81.1 | 14712 / 77.9 |
| v5 | approach | 2134 / 78.4 | 7513 / 42.0 | 11088 / 34.1 | 1766 / 40.7 |
| v5 | follow_below_gate | 122567 / 71.7 | 16291 / 14.9 | 7542 / 17.2 | 0 / — |
| v5 | jump | 9258 / 52.3 | 212 / 75.0 | 0 / — | 0 / — |
| v5 | object | 4695 / 94.0 | 11834 / 75.3 | 12836 / 84.0 | 3613 / 95.7 |
| v5 | point | 14690 / 96.5 | 61835 / 90.8 | 79272 / 92.8 | 15292 / 90.5 |
| v5 | water | 1448 / 99.0 | 5755 / 97.1 | 10537 / 95.3 | 5421 / 92.9 |
| v5 | **everything** | 154792 / 73.9 | 103440 / 73.8 | 121275 / 82.0 | 26092 / 88.3 |

What you see in the tables:

- In general, the teacher is a step in 76,5% solutions v4 and 77,3% v5. By family: point 90,5/92,2%, object 91,8/83,6%, water (only v5) 95,4%, follow 60,2/62,6%, approach 56,8/41,5%, jump 54,4/52,8% (v4/v5).
- Within point and object, the pitch fraction of obstacles is lower than in the distance, on 1–8 p. Example: point v4 in the eye <1 m- 86,2%, ≥4 m — 93,4%. On all decisions, the difference is greater (v4: 71,9% vs. 89,4%) because near obstacles there are more follow and jump, which have less pitch.
- The most important step depends on the distance to the target in follow: <5 m- 70,1/71,7%, 5–20 m - 9,0/14,9%, 20–50 m — 15,4/17,2%. V approach step more often at goal 90,3/78,4% with <5 versus 46–57/34–42% further.
- Teacher in follow is stepping into 60–63% solutions, and in the test environment follow always runs. So, on validation student v5 see follow entrance run and where in learning the teacher walked a step.

(2026-11-03): The input of tempo into the data remains the actual pace of the teacher so that the data is consistent with the movement of the body;  follow teachers, who always run, are reworked as a separate task - it will give new follow examples with running.

## Cost

 Ryzen: teacher 45 s smoke 330 s, drive 757 s (`26410e7fa255`);  drive 1521 s (`eecf02f69058`) and live 191 s (`64f6a785d4b3`). Three previous drive applications settled on test bench preparation, not pace mechanics, and corrected in launcher:

- `4380c061d5e5`, 6  main did not get `scripts/convert`, CMake did not get set up;
- `31e24caf7999`, 341 s: walk share test counted reset string;  v5/run episodes were correct, 0 decisions walk;
- `646579be4e92`, 316 s: Failure check catches `ValueError` and `nav_rl.py` communicates it via code output 1. Step and run by this point have passed.

 `~/gothic-ai/nav-pace-input` builds, cache and work folder removed after checks; result NAS.
