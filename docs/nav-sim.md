# Navigation training in nav-sim

A test bench separate from the engine that gathers NPC navigation experience and learns the network ten times faster `gothic-body-runner`. Users chose a hybrid 4 november 2026 the year: traffic, eyes, roads and teachers are counted on CPUAnd memory and network on GPU. As they came to this, with measurements, in [study](../reports/navigation/2026-11-04-nav-sim-research/README.md).

## How it works now

The test bench is assembled in parts. Ready:
- **Episode data and award (S4a)** — [`common/navreward.*`](../Jivat/common/navreward.h) counts the previous point (window 3 s, commands ≥1,5 s, displacement XZ <50 cm) and transition components population; incomplete Detour retains its previous length. Contract — `gothic-navreward-contract`.  `navdemos dump-package REVISION PLACES TRAIN VALIDATION TEST NPC...` team unloads data from one world download; reader — [`formats.py`](../scripts/navsim/formats.py).
  - ** NEWWORLD package checked for NAS:** `/mnt/shared/gothic-ai/nav-sim-research/stand/package/e1fee1b6b5af7b02c6cdf5adbd5f7ca532674109/`. Manifest  10 data files (11, with the data itself manifest);  **10/10 SHA-256** and size matched, no missing or unnecessary files. The place book and PPO split files matched the sources train **2400**, validation **60**, test **60** pair pair pairs. The package contains OGNAV001 v2 (**1537** tiles) **99** links, road graph (**2959** knots / **3402** edges) knowledge of a population actor with home/stranger and engine track lengths.
  - **Parity of paths:** the stored external process assembled from the original `NavMesh::findPath` and Detour compared the **2520 pairing** from the packet.  **0** discrepancies, the maximum absolute error of the length of **4,990234288×10⁻⁷ m** at the tolerance **10⁻⁴ m**. Result – `path-parity.json` in the raw application archive listed below.
  -  `JIVAT_NAV_PASSAGE_TRACE` writes `roads-passages.jsonl`: for every `decision_index`, `elapsed_ms` and all call-in road check calls (`from_cm`, `to_cm`, `verdict`: `Free`, `Closed`, `Unknown`). In population, the same variable includes `roads-guidance.txt`; without it, the previous withdrawal of the PPO collection is maintained, requests are not collected. Population takes v5 with the tempo of the episode: the team's final `walk|run` → the pair's third column `FROM TO [walk|run]` → run. Older weights without pace input retain their former head walk; gauntlet `gothic-navpolicy-contract`.
  - **Determinism and the pre/after reward:** [`population_runs.py`](../scripts/navsim/population_runs.py), HD head-on walk, N=6, seed `18102027`, sample/CV. Two runs of one assembly coincided on **12 episodes/ 8104 decisions**. The baseline main `2cb385fc` comparison to `e1fee1b6` also matched the **12 / 8104**: **0** differences in `rewards`, all `path_*`, `terminated`, `truncated`, times and selected actions; **0** differences in trajectories and metadata episodes. This is a confirmation for a fixed set, not a guarantee of determinism of all population runs. Comparisons are re-checked on files on NAS: `/mnt/shared/gothic-ai/nav-sim-research/stand/determinism/e1fee1b6b5af7b02c6cdf5adbd5f7ca532674109/` (`determinism.json`, `before.json`, `first/`, `second/`, `before/`).
  - ** v5 standard tested:** `/mnt/shared/gothic-ai/nav-sim-research/stand/reference/` — previous purpose of an already completed application; new launches are being used `stand/reference/<ревизия>/`. **60** point-episodes on the same validation pairs and in the same order as in the packet; N=6, sample, seed `18102027`, CV/run, live-weight `b70d3185…`. **33196 decision-making**, arrivals **55/60 (91,67%)**;  **5** is truncated on `path_timeout` at the limit **240000 ms**. Records — **NAVDEMO v2, memory 3**; teacher tags are kept separate from policy actions performed.
  - **Comparison of the standard:** NAVDEMO, `samples.jsonl`,  `d` guidance strings and pass track strings contain **33196** solutions; the indexes and times matched without disturbance, the postures and yaw matched `trajectory.txt` after reading as float32. Full binary stream has passed CRC test, field limbs, flags, eyes, maps and continuity of action. The eye and both maps contain observations in all **33196** solutions. The trail contains a **139253** call: Free **280**, Closed **137617**, Unknown **1356**; coordinates are finite, verdicts are correct. `remaining_known_cm`  guidance — double with 9 significant numbers, and NAVDEMO — float32: maximum difference of **0,001675 cm**, rounding intervals are compatible in all **33196** cases. It is a difference of presentation, not a dissynchronization of solutions.
  - **Safety and launch:** `README.md` describes fields and file combinations by episode/index/time; **515/515 SHA-256** coinciding: the list accurately covers 515 data files, inventory with itself `SHA256SUMS` — **516 files / 489198081 byte**. Application `gq f192165a80d9` finished ** 0 for 2217 with** (body-- 2216,842 s);  `e1fee1b6b5af7b02c6cdf5adbd5f7ca532674109`, baseline `2cb385fcd837400178363a10303253a3b91f11e6`, batch 4 stream / 6 GB / 2 h. Raw Archive with Journal and Parity — `/mnt/shared/gothic-ai/nav-sim-stand-package/raw-e1fee1b6b5af7b02c6cdf5adbd5f7ca532674109/`; copying to NAS verified by `gq`, assemblies and venv removed. Independent verification performed on copies of saved files; no new runs were served.
  - [`package-remote.sh`](../scripts/navsim/package-remote.sh) these steps are not expected to be completed through `gq submit`  `--archive`. Sources secured by audits; each feed receives its `raw-<ревизия>-<UUID>`, and the availability of the final package/determinism/reference of this revision is checked before submission and before assembly. Re-launch corrections apply to future filings, data of the completed application were not carried forward.
- **Peace and eye of the test bench (S1)** —  [`scripts/navsim/stand/native/`](../scripts/navsim/stand/native/) library and wrapper [`eye.py`](../scripts/navsim/stand/eye.py). The library loads `static.bin` into Embree 4.4.0 and holds N agents, each with the `NavigationEye` engine core  `navigationeye.cpp` file is collected as is, the rays it asks from `RayCaster`, the back faces are sifted out.  C ABI is used to define the head posture and `gameMs` agents. The eye of all agents is updated on the pool of threads, 476 slots on the agent come out in the layout of the input `gpumem`.
  - Match with the engine on 24 000 updates `rays.bin` (acceptance 2): World 99,996%, StaticVob 99,97%, Water 100%.  far schedule coincides with 100%, cache after agreed far cast - slot in slot. The rest of the discrepancies come from moving objects: they are not in the dump. Outcome — [`eye.json`](../reports/navigation/2026-11-04-nav-sim-research/data/stand/eye.json).
  - Price for 2 048 agents on total Ryzen: 65 μx of flow for eye renewal in one stream 69 on 8 threads (8,6 μx on the wall, 117 thousand updates / s).  28 threads came out 8,1 μs on the wall (124 thousand / s), but there were also 18 streams of other people's applications nearby, so the growth after 8 streams was not measured.  raybench, 43 μx, measured only the caste of one eye. Here is the price of the entire core on 2 048 agents; difference not arranged.
  - Build and verify `scripts/navsim/stand/stand-remote.sh selftest|run|cost 28`: Ryzen via `gq`, raw data in `/mnt/shared/gothic-ai/nav-sim-research/stand/eye/`. The launches go one by one: the second immediately comes out with the code 75. Acceptance (`eye_accept.py parity`) comes with the code 1, if the rays do not converge, the schedule far, `complete` or cache. The old archive is checked with its own before recording `SHA256SUMS`.  [`test_navsim_stand_eye.py`](../scripts/tests/test_navsim_stand_eye.py) test is on a synthetic box, without a collected library skipped.
  - In the engine, the nucleus of the eye no longer knows physics. The game responds to its rays via [`navigationeyeworld.cpp`](../Jivat/common/game/navigationeyeworld.cpp), that is `DynamicWorld::navigationRay`. That the substituted `RayCaster` gives the same slots, checks `gothic-navigation-eye-contract`.
- **Movement on the ground (S2)** — in the same library ([`native/motion.cpp`](../scripts/navsim/stand/native/motion.cpp)), wrapper [`motion.py`](../scripts/navsim/stand/motion.py). Jolt 5.6 assembled from `Jivat/lib/JoltPhysics` with engine settings.  `static.bin` statics are three common impediments: landscape, static and kinematic objects; waterless. Agents are divided into 112 groups. Each group has its own `PhysicsSystem` with copies of three bodies, and one pool stream walks it: blockages of bodies do not divide the streams.
  - **Agent's decision.** Keys, three past decisions and the age of the keys select the shift in the table for 100 ms - forward and right in the axes of the beginning of the decision. The displacement is multiplied by the pace of NPC, your own for running and walking. Rotation - code, 90°/s, as in `npckeys.cpp`. The solution is in three 33/34/33 ms, as in the case: in each stroke, first movement, then rotation.
  - **Tactical movement** — CharacterVirtual with capsule NPC (radius 8,2 cm, height 125 cm), step 60 cm and slope 50°. This is the transfer of `VirtualCharacter::move` (stick to the floor, `WalkStairs`) and `NpcItem::moveVirtual` (proof against step into the void, the test of the stop). Verticals only give physics. On a steep slope and in the air, the body carries its own speed.
  - **C ABI**: body posture and key history (including the middle of the episode), decision keys, pace, step of all agents. For each bar, there are a position, direction, `gameMs`, limits and flags: support, emphasis, fall, steep slope, step. Fields and units - like `pose_*` in `StepBatch`.
  - **Table and pace of the test bench** adjusted to 750 training episodes `nav-demos-v5` (`motion_accept.py fit`). The table teaches all steps on flat ground, except those where the test bench itself rests: the emphasis on static gives physics. The study table taught only "free" steps, and its sign of focus threw out slow transitions between animations. Tempo - the ratio of the path traversed by NPC to the table on a straight course forward. The NPC walk differs from the  0,96 medians to 1,37 on p90 (164 NPC), A one NPC in different episodes – on 2–3%: a set of animations is different for each NPC. Table - `table-stand.json` on NAS, next to raw data.
  - **Acceptance 1**  189 Deferred Episodes (same `split_episodes` and `SEED` as Tables). Three of the five thresholds are taken:
    - free step - p90 4,6 cm (5 threshold, table 4,8);
    -  10 window with free step movement - p90 0,80 m (1 m threshold, 2,1 m table);
    - turn in place - 90°/s.

    Not taken: ground emphasis - p90 18,5 cm (15 threshold - half of the table on the same steps (30 cm); at all stops along with S5 — 24 vs. 34) and the 10 window with all earth steps - 2,1 m. The rate of these errors is almost not involved (5% p90), the error is in the length of the displacement. The emphasis on statics is repeated to 1,6 cm (p90, 17% stops). There are steps where the engine went slower, but the test bench is not. 61% of them - the first solution after changing the keys, that is, the phase of transition of animation, which is not in the key of the table. In 14%, the engine was standing at all, although the static test bench did not meet: NPC and mobile items in the dump are not found. Earth windows without a stop - 0,85 m, with five or more stops - 2,7 m. The result is [`motion.json`](../reports/navigation/2026-11-04-nav-sim-research/data/stand/motion.json), raw data — `/mnt/shared/gothic-ai/nav-sim-research/stand/motion/`.
  - **Cost** with 2 048 agents on recorded poses and keys, the solution is three bars, 20 repeats after warming up: 17 μx stream per agent in one thread (59 thousand solutions / s), 23 on 8 threads (2,8 μs on the wall, 354 thousand / s) 53 on 28 streams (1,9 μs on the wall, 530 thousand / s). There were two other people's applications nearby `batch` by 12 the growth of the streams after 8 flow not measured. The reference point §3.2 — 45 μs per solution (14,9 μs per clock when running 3,45 m / s in the random side); corps agents are more likely to step.  25 000 solutions/with motion are half the flow.
  - **Assembly and inspection** — `scripts/navsim/stand/motion-remote.sh selftest|accept|cost|summary|clean`: Ryzen via `gq`, class `quick`; raw data transfers `gq --archive`. Test [`test_navsim_stand_motion.py`](../scripts/tests/test_navsim_stand_motion.py) it's on a synthetic stage: floor, wall, steps 30 and 90 see 60° and 30°. Without a collected library, it's skipped.
  - **Limitations.** Jumping, climbing, water and swimming – a task S5. In the air, the test bench leads CharacterVirtual by inertia, and the engine - its own `tryMove`. The rebound from the wall (`onMoveFailed`) is not transferred: in the case it almost does not change course. Kinematic objects of the dump (doors, mobsi) are considered interactive and do not serve as a step; static interactive objects from other statics in the dump can not be distinguished. NPC without a recorded pace, they go with pace 1.
- **Memory on GPU** — [`scripts/navsim/gpumem/`](../scripts/navsim/gpumem/). Bitwise equals the `NavigationMemory` engine.  17–18 μx is worth a solution on RTX 3080 and 12–14 on the solution RTX 3090. Measurement — `bench.py remote --host ryzen|dev-ubuntu`.
- **Rays and CharacterVirtual on static dump** — [`scripts/navsim/raybench/`](../scripts/navsim/raybench/). Embree it is similar to the engine on 99,97–99,996% rays. CharacterVirtual it is then turned into a stream if each stream has its own PhysicsSystem.
- **Cycle on GPU (S3, initial measurement)** — [`scripts/navsim/stand/loop.py`](../scripts/navsim/stand/loop.py). The original S3 took the ready-made vector from CPU along with rays and postures, considered 3 memory updates and network v5; the current two-phase S4b contract is described below. Agents are split in two with their flows CUDA. CPU-the side in this measurement replaces the repetition of 24 records `memory-cost.bin` ([`cpu_replay.py`](../scripts/navsim/stand/cpu_replay.py)). On repeat, the actions in fp32 coincided with the engine benchmark on 5 653 from 5 653 readings fp16 s CUDA Graph is the same as fp32  99,77%.  RTX 3080 with 2 048 agents GPU part costs 23,1 μx to solve  18 memory, 2,7 network, copy 2,1. The cycle gives ≈47 thousand solutions / s. With artificial delay CPU 200 max flow to the decision 24 flowing46 thousand, that is CPU hide behind GPU.  3 072 agents are 22,7 μx and ≈48 thousand solutions/s with delay and without. Videos need to be stored 4,3 GIB 2 048 agents and 6,4 GIB 3 072. Measurement - `loop.py remote`, total — [`data/stand/loop.json`](../reports/navigation/2026-11-04-nav-sim-research/data/stand/loop.json).
- **Memory Passage and Two-Phase Cycle (S4b)** — [`passage_kernels.h`](../scripts/navsim/gpumem/passage_kernels.h), `Memory.passage` and `step(actions)` → `finish(verdicts)` in `stand/`. The request contains the agent, the world ends of the segment, the width of the corridor and the skip of its own trace;  Unknown/Free/Closed from memory after the strokes of this solution. Near checked with the corridor, behind its edge is a full far card, including the back half, which is not in the input network. Familiar cells are not considered to be the freeway seen; take into account walls, ledges, cliffs and water. Memory update cores have not changed.
  - In CUDA, one segment serves 16 streams. Near-middle- corridor cells are distributed across the grid 4×4; each stream reuses the result of its last cell at adjacent points in the segment. The card reader unit calculates the position and limits of movement once for its cells. For a drop within a step height, the distance between the cells is not considered. The vector from CPU B is loaded with a separate CUDA stream parallel to the card reading, the network waits for the transmission to be completed.
  - CPU can request more segments without repeating the clock and updating the memory; limit four-way.  `cpu_replay.py` repeats all 34 rearrangement requests in 2% solutions in advance — 0–1; corridor/track parameters – 20/25 cm, like `KnownRoads` via `FollowTrail`. The repetition vector remains recorded, the teacher's marks are invalid: real roads and the teacher enter into the system S4a.
  -  [`passage_ref.cpp`](../scripts/navsim/gpumem/passage_ref.cpp) compiles `navsim_memory_ref.cpp` and `navigationpassage.cpp` engine unchanged. [`passage.py`](../scripts/navsim/gpumem/passage.py) compares the 192 segment on each of the 5 653 reads of 24 records — 1 085 376; random, zero, beyond the edge of near, only far, along the edge of the cell and through real cells wall/fall/water.
  - On Mac Clang compressed the arithmetic of the cell boundaries of the standard in FMA: the same `-ffp-contract=off` for host/standard  `--fmad=false` for CUDA eliminates 1 530/1 536 → 1 536/1 536 nucleus-free.
  - CPU-contract and re-check [`test_navsim_stand_loop.py`](../scripts/tests/test_navsim_stand_loop.py); [`test_navsim_passage.py`](../scripts/tests/test_navsim_passage.py) check out hostwithout CUDA pass only CUDA-parameter. Original `synthetic(seed=5, updates=24)` saved; a separate short record with neighboring hits to the ground at 25 cm horizontally and 150 cm in height checks the real near cliff and ledge. In far, the cliff together with the free land seen according to the engine rules gives Unknown; far-the segments are selected separately from the Free and closed cells without free land. The result prints Free/Closed/Unknown for each category and rejects incomplete coverage. Host: 1 728/1 728, mistake no-no; far_only — 48/40/56, drop — 0/16/0 (Free/Closed/Unknown).
  - `loop.py remote` submits RTX 3080 via `gq submit` and immediately prints id applications. Raw data is written only in `~/gothic-ai/nav-sim-stand-passage/runs/<stamp>/raw/`; `nas_archive.move`  `destination_relative` and `attempt_id` transfers them to the `/mnt/shared/gothic-ai/nav-sim-research/stand/passage/<stamp>/`. There, the application creates a compact `passage.json`, including pass categories, parity of actions, decomposition of the GPU part, speed and VRAM. `gq --archive` insures your folder when publishing fails. The collection and copy of the source are deleted at the end of the application; venv tasks.  CPU — 180 μx flow to A and 20 to B, total 24 flow pool.
  - On RTX 3080 with 2 048 agents, the pass check takes 0,94 μs per solution  CPU latency cycle gives 46,25 thousand solutions/s. Comparison with the engine - 1 085 376/1 085 376  5 653/5 653 Cards and Actions fp32. The initial measurement of S4b — [`passage.json`](../reports/navigation/2026-11-04-nav-sim-research/data/stand/passage.json), acceptance of [#929](https://github.com/kaifaty/GothicAI/issues/929) - in the journal below.

- **Output and training of the network by a pack** — [`scripts/navsim/infer_bench.py`](../scripts/navsim/infer_bench.py).
- **Root movement tables** — [`scripts/navsim/motion_table.py`](../scripts/navsim/motion_table.py).
- **Collision and ray dump runner** — `navdemos perception-replay dump-static`; format [`scripts/navsim/formats.py`](../scripts/navsim/formats.py).

The game doesn't change. Politics still takes live set in engine.

## Plan and log

### Design

One Python process to GPU (Ryzen — RTX 3080, 2 048–3 072 agent) and the C++ `navsim`, which it calls through C ABI, as `navsim_memory_ref`.

| Part part | Location | What |
|---|---|---|
| Peace | CPU, library | `static.bin` (NAVSTAT1): Embree eye-wise; Jolt with common shapes and its PhysicsSystem per flow for movement |
| Eyes eye | CPU |  `NavigationEye` core engine behind interface `RayCaster`; in the test bench rays emits Embree with screening of inverse faces |
| Movement | CPU, library (S2) | keyboards - Common code with `npckeys`; translational movement - table test bench × pace NPC, rotation - code, CharacterVirtual with capsule NPC |
| Roads, rewards, teachers | CPU | Detour — your `dtNavMeshQuery` to flow; graph of roads and places - unloading from the engine |
| Memory and network input | GPU |  `gpumem`: 3 updates to solution, read directly to the network input |
| Network | GPU | HD/v5 in PyTorch, pack, CUDA Graph |
| Training | GPU, same-process | data does not leave the video memory, there is no case on the disk |

One step test bench – one solution (100 ms) for all agents:
1. **Phase A, `step(actions)`.** CPU performs world, eye, reward and end of episode. Returns rays, poses, reward components, flags and segments that roads need to be checked from memory.
2. GPU updates the memory of this solution and checks the segments.  CPU returns only byte verdicts; cards remain GPU.
3. **Phase B, `finish(verdicts)`.** CPU ends roads, encodes the vector of entry and teacher tags. If you need another segment, returns requests: GPU checks them from the same memory and calls again `finish`. The tacts of world, the eye, the reward and the reset of the episode are not repeated.
4. After sending verdicts, GPU reads cards into the network at the same time as the CPU phase B; after the final B, the vector is added and the action is given. CUDA Graph divided into updates, reads and network. The course of the half is held until the setting of its network: the next long A hides behind the full GPU solution of the other half.

Agents are split into two halves: while GPU counts one, CPU steps the other. Halfs are counted on GPU in turn: each waits for the end of the account of the other, and copies go parallel. If both halves are counted simultaneously, they end together, and then the CPU step is not hidden behind the two sides GPU.

#### Contract CPU-parties

Code — [`contract.py`](../scripts/navsim/stand/contract.py). `CpuSide` provides a fixed set of agents; the cycle holds two sides, one by half. Phase A (`reset()` or `step(actions)`) returns `StepBatch`.  B (`finish(verdicts)`) returns `FinishBatch` or `PassageQueries` to another lap. Even at zero, `finish` is called with an empty array. `actions` — uint8 [n, 4], head-classes `NavPolicy.head_sizes`; valid during the call. Returned buffers are valid until the next CPU call.

| Phase/field | Form and type | What |
|---|---|---|
| A: `ray_origin`, `ray_point` | [n, 476, 3] float32 | full Eye Out after Updating in This Solution, Slots layout `gpumem` |
| A: `ray_distance`, `ray_normal_y` | [n, 476] float32 | distance, cm, and normal y |
| A: `ray_time` | [n, 476] uint32 | ray time, ms game |
| A: `ray_kind`, `ray_hit` | [n, 476] uint8 | type and presence |
| A: `pose_pos`, `pose_fwd`, `pose_limits` | [n, 3, 3] float32 | position, direction and limits (step, slope, body) of three bars |
| A: `pose_ms` | [n, 3] uint32 | clock time, ms game |
| A: `ticks`, `first` | [n] uint8 | number of actual clocks and the beginning of the episode |
| A: `reward` | [n, 8] float32 | weightless: `progress_cm`, `arrived`, `blocked`, `fall_damage`, `death`, `jump`, `climb`, `time` |
| A: `terminated`, `truncated` | [n] uint8 | episode ends on transition |
| A/extra circle: `queries.agents` | [34n] int32 | local Agent Number for each request |
| A/extra circle: `queries.segments` | [34n, 8] float32 | `from.xyz`, `to.xyz`, `corridorCm`, `footprintCm`, world coordinates and distances in cm |
| A/extra circle: `queries.count` | whole CPU | real first `count` requests 0 up to 34n |
| Argument B: `verdicts` | [count] uint8 | requestingly: Unknown = 0, Free = 1, Closed = 2 |
| B: `vector` | [n, 2 167] float32 | `NavPolicy::encode` v5, the roads after the verdicts of this decision |
| B: `teacher`, `teacher_valid` | [n, 4] uint8 | teacher classes and the validity of each head; repeat leaves tags invalid |

Rules:
- **Eye on the last bar** (index 2). The clocks are aligned to the right: usually `ticks` = 3, the first decision of the episode — 1. Early bars use the former exit of the eye.
- **`first`:** before the first effective beat, the memory is reset, before the network — GRU. Repeated requests do not make new discharges.
- **End of episode:** the award and flags refer to the completed transition. CPU in the same step, the next episode begins, and the poses with rays already belong to his first decision (`first` = 1, `ticks` = 1). The last observation of the previous episode is not transmitted.
- **Procedure:** A is memory, then all the laps of the road, then the teacher and `encode`, then the network. The reward and the v2 keyboard teacher don't read the cards. No request can be verified from the memory of the previous decision.
- **Circles:** 34 requests for agent per circle cover 32 start nodes, projection and catch-up `KnownRoads`. A response-dependent request can be postponed until the next `finish`; up to four laps are allowed, then the cycle clearly stops with an error. Repeat pre-represents all 34 in one circle in 2% solutions, in the rest — 0–1.
- **Layout:** fields A, requests and B lie in separate fixed buffers; fields aligned on 256 byte. Only valid requests are copied. CPU receives bytes on request, full near/far is not downloaded.
- **Coverage:** two halves retain their own memory, GRU and flow CUDA. A is executed through the coordinator parallel to the GPU of the other half; B it overlaps with the reading of the cards of its half. The network waits for the final B, and the GPU pass is passed to the other half after the network is set.

### Engine contracts that the test bench repeats

Removed by 4 code reconnaissance in November; references to engine code.
- **Eyes eye.** 238 rays: 17 at the rate × 14 inclination ([navdemos.cpp:154](../Jivat/common/navdemos.cpp#L154), [navigationeye.cpp:37](../Jivat/common/game/navigationeye.cpp#L37)).
  - Each 100 ms is updated to all rays at a range of 10 m. The rays that did not touch anything there, once in 500 ms continue further. Memory is given to 476 slots: current rays plus the cache of the last full long-distance slots ([navigationeye.cpp:99](../Jivat/common/game/navigationeye.cpp#L99)).
  - Eye position - head bone. If NPC moves, the slope is added −27° ([navigationeye.cpp:104](../Jivat/common/game/navigationeye.cpp#L104)).
  - The beam takes the nearest hit without the back edges ([navigationeyeworld.cpp:58](../Jivat/common/game/navigationeyeworld.cpp#L58)).
- **Entrance to the network.**  2 166 values: eye 238×9, road 10, body 14.  v5 adds pace to them ([navpolicy.cpp:538](../Jivat/common/navpolicy.cpp#L538)).  near and far cards are written separately.
- **Actions and movement.**
  - **Action heads:** forward, strafe  turn is accepted −1/0/+1; maneuver — no, jump or climb ([navpolicy.cpp:699](../Jivat/common/navpolicy.cpp#L699)).
  - **Turn** — 90°/C without weapons and 180°/s with weapons ([npckeys.cpp:65](../Jivat/common/game/npckeys.cpp#L65)).
  - **CharacterVirtual** only runs, slides and walks in the water. Jumping, falling, climbing and swimming all go their own ways ([movealgo.cpp:698](../Jivat/common/game/movealgo.cpp#L698)), and the motion tables do not cover them.
- **Episodes.** Population now only point can: pairs of seats, checked Detour ([navdemos.cpp:1954](../Jivat/common/navdemos.cpp#L1954)). Follow, approach, object, water  jump is only available in `drive` and in the case.
- **Award:** `0,01·ΔDetour_см + 10·прибыл − 0,05·упёрся − 0,1·урон от падения − 10·смерть − 0,1·прыжок − 0,1·лазание − 0,01` ([nav_ppo.py:56](../scripts/nav_ppo.py#L56)). Components writes C++ ([navdemos.cpp:359](../Jivat/common/navdemos.cpp#L359)).
- **Teachers.**
  - **Keyboard teacher** no state: posture, speed and path Detour give keys ([navkeyteacher.h:6](../Jivat/common/navkeyteacher.h#L6)).
  - **Memory teacher** keeps a fortune and reads quantized cards near 64² and far 100² ([navmemoryteacher.h:21](../Jivat/common/navmemoryteacher.h#L21)). That's ≈0,2 MB for a solution; at 25 000/s comes out ≈5 GB/s, about 40% bus. Therefore, the cards for it swing with GPU only in DAgger.
- **Training.** BC  DAgger reads HD input ([nav_bc_data.py:566](../scripts/nav_bc_data.py#L566)). PPO it only accepts a compact entrance v2 ([nav_ppo.py:287](../scripts/nav_ppo.py#L287)).

### Challenges

Each end with a verified result. Acceptance thresholds - §5 study.

1. **S1. Library, world and eye.**
   -  `navsim` (C++, C ABI), loading `static.bin` into Embree and Jolt.
   -  `NavigationEye` core behind `RayCaster` interface: engine gives the previous way, test bench — Embree.
   - Bottom line: `navigation_eye_contract` passes;  `rays.bin` from the same posture ≥ 99,9% rays World, StaticVob and Water give the same result acceptance (of the rays 2).
2. **S3. Cycle on GPU.**
   - Python-orchestrator: fixed buffers, `gpumem` cores on the beams of the test bench, v5 network, back-up actions, two halves of agents.
   - While S1 is not ready, the CPU part replaces the replay of the records `memory-cost.bin`.
   - Bottom line: solutions/s for 2 048–3 072 agents on Ryzen; GPU-part ≤ 25 μs per solution.
3. **S2. Movement on the ground.** Keys, root motion tables, rotation, CharacterVirtual with NPC capsule on threads. The result is the acceptance of 1 on earth episodes of the hull:
   - free pitch p90 ≤ 5 cm;
   -  10 window with p90 ≤ 1 m;
   - double-point.

    5 made November: free step, free step window and turn taken; ground (18,5 cm) and window on all earth steps (2,1 m) - no, parsing in the journal.
4. **S4. Episodes, awards, teachers.**
   - Unloading from the engine: navmesh Detour, road graph, seats.
   -  point, Detour pairs per stream, reward components as in C++, keyboard teacher v2/v3.
   - After the infusion #878 — follow and approach with a goal that goes along the way Detour.
   - Bottom line: reward components and teacher tags match runner entries in the same poses.
5. **S5. Jump, climb, fall, water.** Transferring their machines from `movealgo`. The result is the acceptance of 1 on baskets of jump, climb and fall.
6. **S6. Training at the test environment.** BC/DAgger from video memory, HD input to PPO, round entirely in the test bench. Bottom line: ≥ 25 000 solutions/s with training, and live set in the engine is not worse (acceptance 3).

 S1 and S3 go in parallel, then S2, later S4 (unloading touches `navdemos.cpp`So after #878)then S5 and S6.

### Log

- 2026-11-04: [research](../reports/navigation/2026-11-04-nav-sim-research/README.md), memory GPU (#880, #887), the choice of hybrid and this plan.
- 2026-11-05: S1 — kernel of the eye behind `RayCaster`, library test bench with world on Embree and eye engine.  2 acceptance passed. Jolt I didn't go into the library, I need him (S2). Price on 28 streams was removed on a busy machine: 18 streams of other people’s applications were nearby.
- 2026-11-05: S3 —  GPU cycle and CPU contract. Parity with the engine on repeat recordings full 5 653 from 5 653 readings fp16 is the same as fp32 on the 99,77%.  2 048 agents on RTX 3080 GPU part costs 23,1 μs per solution. The first run counted both halves on GPU simultaneously, and the CPU 200 μs delay on the solution shortened the cycle from 44,4 to 36,6 thousand solutions/s. After the queue of halves – 46,9 thousand without delay and 46,3 thousand with her;  3 072 agents – 47,6 and 47,7 thousand. The 2 048 and 3 072 runs of the new code were `quick`:  `quiet` queue did not open in the allotted time.
- 2026-11-05: S2 — movement on the ground in the library of the test bench: table of root movement, rotation by code, CharacterVirtual on 112 groups with its own `PhysicsSystem`. The first circle was on the study table: free pitch 4,5 cm, but the 10 window with free steps 2,1 m and the emphasis on the ground 29 cm - as in the table itself. Discussion: windows are slowing down NPC - walking NPC differs to ±20%inside NPC hold on 2–3%. Emphasis - slow transitions of animation, which the sign of emphasis excluded from learning tables; emphasis in static physics test bench repeats to 1,6 cm. One round of editing: table test bench on all steps of flat ground, where the test bench itself does not rest, and the pace of NPC, both - with training episodes. The window on free steps became 0,80 m, the stop - 18,5 cm, the window on all earth steps - 2,1 m (was 3,4). Individually, the table of the test bench gives an emphasis 18,3 cm, and the tempo – a window 1,04 m. Next did not pick up: the remainder is the transition phase of animation after changing the keys (61% stops) and obstacles that are not in the dump: NPC and moving objects. Repeat the engine more accurately can transfer the transitions of animation instead of the table and capsule NPC in the world of the test bench (S4).

- 2026-11-05: S4a — reward and thrust detector are placed in the common engine module with a synthetic contract; added the episode pack command, its reader and path comparison of the original Detour outside the engine, the full PassageCheck footprint on solutions.  NEWWORLD unloading and benchmark not executed: contract applications (12 streams) and package (4 stream / 6) GB received 88 200 and 91 800 queue ratings and cancelled prior to launch; v5 population blocked by a previous apparent rejection of pace-input weights.

- 2026-11-05: S4a — by the user's decision v5 population gets the tempo of the episode (team → pair → run), v2 keeps the same path. Guidance  population is tied to tracing. The launcher passes all the remote stages through `gq submit` no waiting: package/parity, two identical runs and conditional comparison baselinestandard 60 point with v5. Verification of results and addition of measured numbers - after completion of the application; saved check engine before the Merge is started by the user.

- 2026-11-05: S4a —  `f192165a80d9` application is accepted without waiting for the start source `e1fee1b6`, baseline `2cb385fc`, batch 4 stream / 6 GB / 2 h. All three deleted stages in one application; results not yet verified. Local: build the game and navpolicy contract, v2/v5 on 3 step, 3 Python test.

- 2026-11-05: S4a,  F1/F2 Review – Each Submission Has Its Own raw/--archive; the standard is published in `stand/reference/<ревизия>/`, the presence of all three goals is checked before submission. `f192165a80d9`  running: not canceled, the replacement was not submitted, its previous paths are saved higher. Results are not yet verified.

- 2026-11-05: S4a —  `f192165a80d9` (0, 2217 s) results are checked NAS. Package: manifest//SHA **10/10**, train/validation/test **2400/60/60** bytes as sources;  **2520** parity of total pairs, **0** discrepancies, max **4,990234288×10⁻⁷ m**. Two identical runs and baseline before/after: each **12 episodes / 8104 decision**, **0** award difference, `path_*`, completion, time, action and trajectory.  v5/run: **60 episodes / 33196 decisions**, **55/60 (91,67%)** arrivals **5** `path_timeout` with 240; NAVDEMO v2 / memory 3. Comparison of all **33196** records of four files, **139253** PassageCheck verified and complete NAVDEMO; README and **515/515 SHA-256** confirmed, inventory **516 files / 489198081 byte**. The non-zero difference `remaining_known_cm` (max **0,001675 cm**) is explained by the independent rounding of double into text (9 digits) and float32; rounding intervals are compatible. Comparisons and File Verifications Re-Office Locally, with No New Applications Ryzen; arch-standard `stand/reference/`.

- 2026-11-05: S4b — full memory pass validation on GPU in a separate core, unchanged `NavigationPassage::check` standard, two-phase A/B contract with additional circles and two overlapping halves. CPU- 6 passed, 4 skipped (CUDA and unassembled eye library). Parity and speed on RTX 3080 are blocked by `gq`: 3 feed, 0 launches, wait is limited by the common 07:00–07:30 window of the MSK. The last `94201e0959f5` application is cancelled, assemblies and venv are removed. ≥1 million comparisons 5 653 Actions and Price/Speed for N=2 048/3 072 not yet tested; `passage.json` and no raw S4b results. The previous S3 numbers are not measurements S4b.

- 2026-11-05: S4b, revision corrections – explicit ban of FMA from the reference eliminated 6 discrepancies in cell boundaries; host-parity is now mandatory without CUDA. The original synthetic record is saved (1 536 checks) gradient entry adds another 192: 1 728/1 728, full category coverage.  far selection takes into account the cell's own free land; near-cliff and ledge are checked by heights. Launcher saves venv, writes only to the task folder, publishes raw data and a compact result through nas_archive with a clear purpose; gq submit  id returns without waiting.  py_compile and check.py run — 8 passed, 4 skipped (CUDA only and unassembled eye library).

  GPU-acceptance of corrected S4b is filed without waiting: `f3019e32b709`,  `quiet`, 26 streams RAM 6 GiB, GPU 8 GiB. Application code - commit `8a3ad58a`. Entrances and temporary files — `~/gothic-ai/nav-sim-stand-passage/runs/20261105T045840Z_0a78bc/`; after successful gates on NAS in `/mnt/shared/gothic-ai/nav-sim-research/stand/passage/20261105T045840Z_0a78bc/` will be `passage-parity.json`, `parity.json`, `speed.json`, two `cell-fp16-n*.json`, `metadata.json`, `reference-build.txt`, `vram-after.txt`, `SHA256SUMS` and Compact `passage.json`. N = 2 048  3 072, 3 Warm-up and 20 repeats; GPU-results not yet verified.

- 2026-11-05: S4b,  `f3019e32b709` application result moved from NAS unchanged (11 799 byte, SHA-256 `83b75e360c76a08786b1beeaf1d0db7120d54e91a265119cf4907b467028914d`). All eight raw files have passed their `SHA256SUMS`. Passage - 1 085 376/1 085 376, maps and actions fp32 — 5 653/5 653; mistake no-no. Synthetic roads required 1,18 query to solve, all solutions passed in one circle. The target speed ≥40 thousand / s did not reach.

  | N | GPU S3 / S4b, μx/decision | S3 repeat/delay, thousand/s | S4b repeat/delay, thousand/s |  VRAM Reserve/process, S4b |
  |---:|---:|---:|---:|---:|
  | 2 048 | 23,142 / 33,732 | 46,871 / 46,312 | 27,232 / 23,217 | 4,271 GIB/ 4 666 MiB |
  | 3 072 | 22,670 / 30,160 | 47,621 / 47,702 | 30,601 / 25,599 | 6,395 GIB/ 6 840 MiB |

  Decomposition of CUDA intervals S4b, μx to solution (medians 20 repeats after three warming-ups). Passage interval includes the supply of the core; the kernel/host-submit was not recorded separately:

  | Part part | N=2 048 | N=3 072 |
  |---|---:|---:|
  | H2D: A, requests and B | 2,165 | 2,132 |
  | Memory update and card reading | 17,649 | 17,482 |
  | Passage | 10,647 | 7,287 |
  | Network | 3,260 | 3,254 |
  | D2H: verdicts and actions | 0,0147 | 0,0095 |
  | No way through | 23,085 | 22,874 |

  **Measured.** Almost all the addition of the GPU part is a passage: +10,590/+7,490 μs relative to S3 at the pass price 10,647/7,287.  memory+net — 20,908/20,736 vs. 20,974/20,569 for a single graph S3. There is no significant increase in memory/net in this data. The net price of the second `cudaGraphLaunch` between intervals was not measured; you can't attribute all the height to it. Passage takes almost constant 10,90/11,19 ms by half, although the requests have become one and a half times more.

  **Coded.** One thread consistently checks the entire segment; each near- Samples again corridor → splat → classify with `exp(double)`. At half 1 024/1 536 agents and 1,18 agent request  128 blocks only give about 10/14–15 CTA on the RTX 3080. Reconstructions give long multidirectional passages and divergent branches warp. This launch is limited to a small number of independent units; this is the reason for one architectural transition to one warp on CTA, rather than a series of size picks.

  **Phase two back.** D2H the table includes both copies and costs less than 0,015 μs/solution; it's not the cause of +10 µs. Additional byte response to the circle is needed by CPU-roads.  event/future and B host expectations GPU table does not include: `serial()` causes `finish()` between intervals. On the wall, CPU delay adds 6,350/6,385 μs to the decision regarding repetition. Beyond the sum of compute remain 5,169/4,660 μs in repeat and 11,518/11,045 with delay: these are together copies, unoverlapped CPU work and dispatching, rather than a separate measurement B.  replay itself was worth 7,06/9,57 ms by half against 3,44/4,52 ms S3; the engine does not separate A, B and the competition of two CPU-halfs.

  **Dependency overlap.** Previous S4b Allows Order `memory+passage₀ → memory+passage₁ → net₀ → net₁`. B₀ long-covered memory₁, B₁ — only net₀; next A₀ hide short-lived net₁. So the halves still overlap, but the long A and sometimes B get on a critical path.  future poll has a 200 μs interval, it is not an expectation of all B. Older data do not contain stages or separate A/B times, so there are no exact individual prices for these expectations.

  **One round of editing.** Passage is launched by one warp on CTA (expected around 38–39/56–57 block-in 10/14–15; arithmetic). GPU-the course of the half is held until the setting of its network; card reading postponed after sending verdicts, under CPU B. This allows you to hide B behind useful GPU work and again hide the long A behind the whole solution of the other half. In the repeat added individual A/B times and short four-step CUDA-track outside the speed measurement: update, passage, D2H, reading, H2D vector, network and gaps. If B is longer than the readout, the remaining wait will still delay the GPU move of the other half; the track will separate it from the vector copy. Acceleration and achievement of 40 thousand / s is not yet approved; the upper reference point without the pass price is about 43–44 thousand / s by the sum of CUDA intervals, the actual price will be confirmed by one repeat run.

  CPU-check this circle `python3 -m py_compile scripts/navsim/stand/*.py scripts/navsim/gpumem/*.py && python3 scripts/check.py run` — 8 passed, 4 skipped for 8,11 s; host-parity 1 728/1 728. Separate `vector_copy` and `verdict_copy` are already included in the `copy_in` and `copy_out` units, they can not be refolded.

  The only repeat run of this lap is through `gq submit` without waiting `3d01ef990bd6`, code `6f475a16`, `quiet`, 26 streams RAM 6 GiB, GPU 8 GiB. Same ones N=2 048/3 072, 3 Warm-up and 20 Repetitions; after them - separate 4 steps of the track with a delay. Raw data – `~/gothic-ai/nav-sim-stand-passage/runs/20261105T054544Z_5b6795/raw/`, total and raw files on NAS — `/mnt/shared/gothic-ai/nav-sim-research/stand/passage/20261105T054544Z_5b6795/`. V `cell-*.json` compact `passage.json` time will come CPU A/Bindividual copies and `gpu_timeline`. New GPU parity and speed untested; the first result is not replaced by.

- 2026-11-05: S4b received as a result of a single repetition `3d01ef990bd6` (`6f475a16`).  `passage.json` is replaced by an exact copy with NAS `nav-sim-research/stand/passage/20261105T054544Z_5b6795/`: 61 407 byte, SHA-256 `465368d6c067e339f08e099c197a2ae441eb6cb493ff3918b944b6e7761d72f1`; all eight raw files have gone through `SHA256SUMS`. Pass parity - 1 085 376/1 085 376,  fp32 — 5 653/5 653, no state errors; fp16/fp32 — 5 640/5 653 (99,77%). Full, medium – 1,18 of the solution request, all solutions in one circle.

   20 medians repeat after three warm-ups on RTX 3080, class `quiet`; delay – 180/20 μx of A/B stream on 24 streams:

  | N | GPU, μx/decision | Passage, μx/solution | Repeat/delay, thousand/s |  VRAM Reserve/process |
  |---:|---:|---:|---:|---:|
  | 2 048 | 32,427 | 9,551 | 31,513 / 30,815 | 4,271 GIB/ 4 666 MiB |
  | 3 072 | 29,583 | 6,646 | 35,098 / 34,649 | 6,395 GIB/ 6 840 MiB |

  **Outcome of the review.** Compared to the first S4b, the delayed cycle has increased from 23,22 to 30,82 thousand/s N=2 048 and from 25,60 to 34,65 thousand/sec at N=3 072. Overlap restored: delay now adds only 0,718/0,370 μs on the wall to the solution, reducing speed relative to repetition — 2,2%/1,3%. The track confirms the alternation of entire GPU-moves halves `memory → passage → read → net`; CPU B starts after sending verdicts and overlaps with card reading. A small wait after reading remains: the total read-to-vector intervals for eight moves - 8,44/9,19 ms (include B and scheduling, this is not a net price B).

  The pass costs 9,551/6,646 μs to solve against 10,647/7,287 in the first S4b. Everything else in the sum of CUDA intervals is 22,876/22,937 μs, close to S3 (23,142/22,670); the remaining loss relative to S3 is concentrated in the core of the passageway. Passage interval still includes the supply of the core. D2H verdicts - only 0,0073/0,0049 µs; network – 3,199/3,242, memory update – 5,213/4,938, readout — 12,348/12,644. Thus, the restoration of the overlap does not eliminate approximately 10 μs of the passageway at N=2 048. **≥40 thousand decisions / s not taken** (S3 with delay - 46,31/47,70 thousand / s); the user has received the result, further acceleration — [debt #929](https://github.com/kaifaty/GothicAI/issues/929). No new applications or code edits.

  **Completion code.** `gq wait` returns the saved application code 1 (`failed`);  systemd confirms `status=1/FAILURE`, OOM does not. This is not a speed gate: `speed` only checks the status of the cell and memory errors, both cells `ok`. Log confirms successful parity, report recording, `nas_archive: moved and verified` (169 645 byte) and backup gq (archiving empty folder). The reason is the output of `bash -lc` with `set -e`:  `SHLVL=1` `~/.bash_logout` Ryzen files call `clear_console -q` without terminal. A short reproduction without a request completes the body and EXIT-worker 0but the shell is with 1; in `SHLVL=2`, when this logout branch is not executed, the code 0. The booth code and host settings are left unchanged.

- 2026-11-18: [#929](https://github.com/kaifaty/GothicAI/issues/929). On fresh `main` (`5dea5dd0b`) Nsight Systems showed a median of 10,65 ms within `passageKernel` by half of 1 024 agents (`5ddb60d1de0d`). The parallel passage with the cache of cells reduced the interval CUDA Events to 1,13 μs per solution, then the entire cycle gave 37,64 thousand / s with a delay CPU. Then they accelerated the reading of the map and blocked it with the transmission of the vector CPU B.

  Median 20 repeats after three warm-ups on RTX 3080, `quiet`, 2 048 agents, fp16,  180/20 μs delay in A/B on 24 streams:

  | Code | Passage, μx/solution | Delayed cycle, thousands of decisions/s |
  | --- | ---: | ---: |
  | `main` (`ea407324998f`) | 10,94 | 27,30 |
  | #929 (`81ef07bf4325`) | 0,94 | 46,25 |

  The slowest 20 repeat of the final run is 45,67 thousand decisions / s.  `d342c2a81d0d` 's application matched all 1 085 376 's pass-through verdicts all 5 653 cards and actions fp32. No state errors.
