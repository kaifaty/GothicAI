# nav-sim: fast-paced

The goal is to gather experience and learn navigation NPC at least 10 faster than the current path through `gothic-body-runner`. Here are three answers to the questions of "the rule New - first study":
- how others do it;
- what our engine and code can do;
- what was measured on Ryzen and on RTX 3090.

Then options, acceptance method, plan and risks. There's no test bench in this job. Only memory is transferred to GPU to measure it (§3.6). The user has selected a hybrid (option 2b) 4 november 2026 year-end.

## Summary

- **Current** one HD policy solution in runner costs ≈5,9 ms of one thread  2,35 ms network, 1,95 world, 0,72 memory, eyes 0,54, encode 0,23 (N=50, 1 runner). This is 170–196 decisions/s per stream. The profile that the task was assigned to was taken on the old network of the round 2. In it, the network cost 0,26 ms, and HD-network in runner is worth 9 times more expensive.
- **Acceleration inside runner** remove ≈2–2,9 ms from 5,9: output by a packet, memory immediately into network inputs, Embree. It works 1,5–2×. Engine world (1,95 ms) remains, therefore 10× so not to get.
- **Separate CPU test bench** without the engine costs ≈0,8–0,9 ms flow to the solution: an eye on Embree 43 μs  650, CharacterVirtual 45, roads and 76 reward, and the network counts as a GPU. On 28 threads, the total Ryzen is ≈13–24 thousand solutions/s, 8–15× from the current HD path. Limit: Memory (80% ) and not rays or network. To 25 000 / s, you need to double it.
- **Memory on GPU** (§3.6) it is similar to the engine for all 5 653 readings, and RTX 3090and RTX 3080.  3080 Ryzen with 2 048–4 096 agents it costs 17–18 μs to solve  3090 with 2 048–8 192 agents - 12–14 µs. On CPU, the same work costs ≈650 μx of flow. Video memory is required ≈1,7 MB per agent 2 048 agents 3,7 GB and even fit into the RTX 3080 on Ryzen.
- **hybrid** — CPU-a system where the memory and network are GPU (§4variant 2b).  CPU has an eye on Embree, CharacterVirtual, roads and reward: ≈170–250 μx of flow per solution.  GPU – memory and network, ≈20–21 μs per solution RTX 3080. Estimated collection - ≈45–50 thousand solutions / s on one Ryzen, ≈30× from the current HD path. If you're learning on the same card, it shares GPU with it, and you get ≈24–28 thousand/sec, which is the goal.
- **Full GPU test bench** no need: memory is no longer the limit, and the motion controller on GPU is no longer.
- **User solution (2026-11-04): Hybrid.** The CPU is the same as the 2, and the hardest part of GPU, the broken match memory, is already there. The first step is the same: batch output and the merged memory record in runner, they accelerate the current collection even before the test environment.

## 0. Purpose and calculation

| What | Decisions/c | 10⁸ decision-making | 10⁹ decision-making |
|---|---|---|---|
| All Ryzen now (8 runner × 100 NPC, lead session estimate; net) | ≈2 500 | 11,1 h | 4,6 slush |
| All Ryzen now, HD (8 runner × 100 NPC) | ≤ 1 570  runner (8 runner is not allowed in line, §3.1) | ≥ 17,7 h | ≥ 7,4 slush |
| Learning BC now (B8×T64, Disk case) | ≈1 300 | 21 h | 8,9 slush |
| **Goal** | **25 000** | **1,1 h** | **11 h** |

25 000 decisions/c are 10× from the estimate 2 500. Below is the same calculation in the budget of one solution:
-  `gq` on Ryzen 28 streams: 32 minus four that queue keeps free;
- if all the collection goes to CPU, one 28 / 25 000 solution with = **1,12 stream**, a if four streams are given to training - 0,96 ms;
- now one HD solution costs 5,9 ms, 5–6 times the budget;
-  GPU network pulls 328 thousand solutions / s (fp16,  4 096)pack, GPU — 47–68 thousand solutions / s (§3.3). So 25 000 leans in CPU- Part, not part GPU.

## 1. How other projects do it

Numbers taken from the text of articles and official documentation; "deduced" - my arithmetic. Units are different. Atari, VizDoom and DMLab count frames of the 4 frame skip environment, Habitat, BPS and Megaverse are the steps that learning sees. "Simulator only" means no policy output and no learning.

| System system | Speed | Iron | What's in | Source |
|---|---|---|---|---|
| Habitat 2.0 | 1 191 step/s on the 1 process 8 186 on 1 GPU (16 processes) 25 734 on 8 GPU | 2× Xeon Gold 6226R, 8× RTX 2080 Ti | rendering RGBD 128² physics 1/30 s; simulator | [Habitat 2.0](https://arxiv.org/abs/2106.14405) |
| DD-PPO | 2,5 billion steps per 2,75 day on 64 GPU ≈ 10,5 thousand / s ≈164 on GPU (inferred) | V100 | learning, ResNet50 + LSTM | [DD-PPO](https://arxiv.org/abs/1911.00357) |
| BPS (batch Habitat) | 19 900 frames/deepness (N=1024) against 180 down-and-out; 72 000 on 8 GPU | 1× RTX 3090; 8× RTX 2080 Ti | all learning: render, output, learning | [BPS](https://arxiv.org/abs/2103.07013) |
| EnvPool | 200 thousand steps/s Atari and 582 thousand. MuJoCo, asynchronously;  Python — 48 thousand and 105 thousand. | Ryzen 9 5950X, 32 flow | just a simulator, random actions | [EnvPool](https://arxiv.org/abs/2206.10558) |
| Sample Factory | 135 893 frame/s Atari, 146 551 VizDoom (Simulator ceiling 181 740 and 322 907) | 36 nuclei + RTX 2080 Ti | learning, APPO | [Sample Factory](https://arxiv.org/abs/2006.11751) |
| Megaverse | collection of 327 thousand observations / s, training 42,7 thousand / s (GRU) | Ryzen 9 3900X + RTX 3090 | tuition-free | [Megaverse](https://arxiv.org/abs/2107.08170) |
| Madrona | 1,9 million steps/s of HideSeek (32 thousand worlds); CPU-version of the same engine - 160 thousand.;  CPU simulator – 6,9 thousand. | RTX 4090; i9-13900K | solid physics, LIDAR 360° rays, visibility; policy-free | [Madrona](https://madrona-engine.github.io/shacklett_siggraph23.pdf) |
| GPUDrive (on Madrona) | up to 2,3 million agent steps; with PPO 200–500 thousand/sec | RTX 4080 / A100 | LIDAR 3 000 rays | [GPUDrive](https://arxiv.org/abs/2408.01584) |
| Isaac Gym | Ant: 540 thousands of steps/s on average during training (4 096 media) | A100 | physics, Observations and the Rewards of GPU | [Isaac Gym](https://arxiv.org/abs/2108.10470) |
| legged_gym | 4 096 robots, uneven terrain learns in ≈20 min | RTX A6000 | learning; relief - sample from the altitude map, not rays | [Rudin 2021](https://arxiv.org/abs/2109.11978) |
| Rmagine (Embree / OptiX) | CPU ≈29–92 million rays / s (19,7 million and 55 thousand faces, derived); GPU 1,6–3,4 billion rays/s | Ryzen 7 3800X (8C/16T); RTX 3070 Laptop | rays | [Rmagine](https://arxiv.org/abs/2209.13397) |

How they're arranged:

1. **One pack instead of N processes.** BPS squawks N environments with one simulator call, draws N frames with one render call directly into GPU memory, and the network sees one tensor. On the same RTX 3090 is 19 900 frames / s vs 180.  EnvPool ’s "process-to-next path" barely grows with the number of cores, and the C++ stream pool grows.
2. **Observations are right where they are read by the training.** Isaac Gym, Madrona and BPS tensorize GPU, EnvPool and Sample Factory In a pre-dedicated shared memory. The queues are only indexes. No one has a body on the disc.
3. **Coverage.**  Sample Factory has two sets of environments for each worker: one is walking, the other is waiting for action. EnvPool asynchronously gives the first ready-made environments; recommended number of media – 2–3 times more streams. DD-PPO the workers are left behind when 60% workers have finished collecting.
4. **When the simulator is fast, it comes down to learning.** BPS: ≈60% time-network. Madrona: simulator – 54% of the pre-training time. Megaverse: learning 7,7 times slower than collecting, networking with GRU. Hence the half-accuracy of output and training BPS.
5. **Synchronously, if the environment is on GPU.**  Sample Factory 2 documentation advises synchronous mode for GPU environments, asynchronous mode for CPU, with policy lag limitation: usually up to 20–30 steps SGD, and for GRU and LSTM less.
6. **The world's under sensor.** legged_gym reads the relief from the elevation map, GPUDrive thins the road lines by 10–15 times Madrona builds its BVH on GPU for every world RayCaster Isaac Lab only throws Warp rays at static interferences.

For our case: 25 000 solutions/s × 238 rays ≈ 6 million rays/s. This is below the 29–92 million rays/s that Rmagine received on Embree on 8 cores, so the rays should not be the limit of a single test bench. The limit will be memory cards (≈91 thousand numbers per solution) and training GRU. No ray numbers/s for RTX 3080 and Warp `mesh_query_ray` were found in the sources; below is our measurement.

### The Traps of Transferring Politics Back

| Trap | What did you see | What do they do |
|---|---|---|
| Sliding along the walls | In Habitat, agents cut the path along walls where the robot could not pass; rank correlation of the simulator with reality by success (SRCC) — 0,18. After the ban of slipping and other edits – 0,844, and cases when the simulator put politics in places against reality, became 5 instead of the simulator 9 ([Kadian 2020](https://arxiv.org/abs/1912.06321)). | Collisions as in the target environment; comparing the ranks of several politicians, not one. |
| Geometry accuracy | Ibid.: Without the 5% triangles, the SRCC mesh fell on the 23%. | The same geometry of collision in both environments. |
| Delay and frequency of decisions | Peng: in a rigidly defined step, robot success fell from 0,89 to 0,29 ([Peng 2018](https://arxiv.org/abs/1710.06537)); Tan accidentally changed the 0–40 ms ([Tan 2018](https://arxiv.org/abs/1804.10332)). | Decision Frequency and Displacement for Decision – as in an Engine. |
| Noise of observations | Peng: no Noise of Observations – 0,25 Success on the Robot. Rudin added ±0,1 m to the heights of the relief. | Noise or accident in rays and memory. |
| Simulator errors as a loophole | Creatures in simulations exploited integration errors;  hide-and-seek searchers were "rolling" on boxes ([Lehman 2018](https://arxiv.org/abs/1803.03453), [Baker 2019](https://arxiv.org/abs/1909.07528)). | Actions are only those that the engine allows; trajectories from the test bench to lose in the engine. |
| No other agents | RayCaster Isaac Lab by default, it only sees static disturbances; politics trained without moving bodies fails to notice them my (conclusion). Crowd-Steer taught with crowd, noise and delay. | Others NPC at least in the capsules or at least in the. |
| No environmental randomness | Peng: without randomization – 0,0 on the robot vs. 0,89 s 95 parameters and LSTM. | Spread of speed, delay, noise. |
| Policies lagging behind | Sample Factory:  5–10 steps of SGD on average VizDoom; GRU more sensitive. DD-PPO bypasses it synchronicity. | Synchronous collection or limitation of delay. |
| Time cliff | Rudin: bootstrap on cliff over time gave +10–20% awards. | The cliff on the limit is not the end of the episode. |
| How to measure a gap without a live run | Repeat error: actions recorded in the target environment are played in the simulator without feedback, positions are compared in steps ([Aljalbout 2025](https://arxiv.org/abs/2510.20808)). | We have: repeating actions from engine records + comparing the ranks of several checkpoints. |

## 2. What our engine and code can do

### How is the gathering now

In `population` runner goes like this: step the world and animations, then test bench, then take turns `tickEpisode` of each slot. `observe()`  `decide()` is used every time in 100 ms ([navdemos.cpp:2128](../../../Jivat/common/navdemos.cpp#L2128)). Inside the solution: reward for past action → roads and teacher Detour → snapshot and `view()` memory → `encode` → `step` → recording and keys ([navdemos.cpp:1717](../../../Jivat/common/navdemos.cpp#L1717)). All of this is consistent in one stream runner; the network is considered to be one NPC, there are no packs and streams ([navdemos.cpp:2131](../../../Jivat/common/navdemos.cpp#L2131), [bodyrunner.cpp:1469](../../../Jivat/game/bodyrunner.cpp#L1469)). Slots `phaseUs`: eye, memory (update+view), roads_teacher, encode, policy, reward, record; `world_and_other` — the rest of the wall time, it is not measured separately ([navdemos.cpp:1925](../../../Jivat/common/navdemos.cpp#L1925)).

 `population` mode does not accept v5 weight with tempo input ([navdemos.cpp:1943](../../../Jivat/common/navdemos.cpp#L1943)). Therefore, the current profile is taken on HD scales: the inputs and network are the same, there is only an input tempo.

### Modules and what you need for a shared library

| Module | Depends on the engine | It's already going without an engine | What you need for the library |
|---|---|---|---|
| Eyes eye `game/navigationeye.*` | `DynamicWorld::navigationRay` → `CollisionWorld::rayCast`; wrapper over `Npc` takes a head posture | no | The nucleus is already receiving `Pose` ([navigationeye.h:35](../../../Jivat/common/game/navigationeye.h#L35)). We need an interface `RayCaster(from,to,except) → hit, point, normal, kind`; implementation of the engine - the current path, test bench - Embree/Jolt on statics. Status of agent ≈89 KB. |
| Memory `game/navigationmemory.*` | no: only rays and `Pose`, the guild limits transmits the caller | yes (`gothic-navpolicy-contract`, `tests/navmemory_cost.cpp`) | Nothing but file transfer. The state of the agent ≈2,5 MB of nets + 0,5 MB `View`. |
| Familiar roads `game/knownroads.*` | kernel, no;  `knownroadsbench.cpp` adapter takes waynet, `road/street` locations, routines NPC | yes (contract roads, CMakeLists.txt:651) | Unload the graph, road markings, routine and the resident's house in the file. Don't do this work: it's going `codex/nav-carrot`. |
| Teachers `navkeyteacher.*`, `navmemoryteacher.*`; Detour `physics/navmesh.*` | glue in `navdemos.cpp` (postures, paths, transitions) | yes, (three contracts) | Teacher without condition, the way holds the defiant. For streams, your `dtNavMeshQuery` per stream ([navmesh.cpp:160](../../../Jivat/common/physics/navmesh.cpp#L160)). |
| Coding and networking `navpolicy.*` | no | yes | Packet input: write planes directly from memory (measurement below), packet step network. |
| Keyboards `game/npckeys.*` | performer climbs into the inside of `Npc`: animation, jump, climbing, water | no | Motion controller port: root motion tables + rotation + CharacterVirtual. |
| Clay test bench `navdemos.cpp` | whole | no | I don't go to the library. The general part is observation interfaces, body postures, clocks, roads and paths. |

### Movement

- **Turn** keys are coded, not animation: 90°/s without weapons, 180°/s with weapons, by input sign, each bar ([npckeys.cpp:62–85](../../../Jivat/common/game/npckeys.cpp#L62)). Native AI turns differently, according to `turn_speed` Guild; it is not used for navigation.
- **Onward movement** — animation. `Animation::speed(t,dt)` returns the displacement of the 0 bone between two moments of the clip ([animation.cpp:621–657](../../../Jivat/common/graphics/mesh/animation.cpp#L621)). Walking, running and sneaking - different clips (`S_WALKL`, `S_RUNL`, `S_SNEAKL`), streif — `T_*STRAFE*` ([animationsolver.cpp:204–262](../../../Jivat/common/graphics/mesh/animationsolver.cpp#L204)). MoveAlgo it brings the shift into the world and multiplies the `mulSpeed` ([movealgo.cpp:978–1005](../../../Jivat/common/game/movealgo.cpp#L978)).
- **Acceleration, stop, step change** — individual `T_<a>_2_<b>` clips with their curves; regular transition is not interrupted ([pose.cpp:340–380](../../../Jivat/common/graphics/mesh/pose.cpp#L340)). So the table should know the history of the keys, not just the current ones.
- **Order of tact:** solution once in 100 ms, keys hold to 1000 ms, world goes 30 Hz (33/34 ms). At each stroke, the previous movement first goes, then the step, animation and course change ([npckeys.cpp:42–162](../../../Jivat/common/game/npckeys.cpp#L42)).
- **Physics:** displacement goes into Jolt CharacterVirtual as `displacement/dt` with 9,8 m/s gravity²; step of the step from `step_height` (spare 50 cm), slope from `slide_angle`, water on `water_depth_knee/chest` ([movealgo.cpp:327–340](../../../Jivat/common/game/movealgo.cpp#L327), [collisionworld.cpp:1214–1261](../../../Jivat/common/physics/collisionworld.cpp#L1214)). Walls redirect movement, steep slope gives slip, without support - fall.
- **Jumping and climbing:**  55 cm forward (capsule, beam, slope, guild height) sample selects a jump or one of three climbs; the ascent goes by the root movement past the collision and then rules the posture ([npc.cpp:11515–11606](../../../Jivat/common/world/objects/npc.cpp#L11515)).

### Peace

| What | In collision | How many | Source |
|---|---|---|---|
| Landscape NEWWORLD | `C_Landscape`, static MeshShape | 352 641 triangle ZEN; 1 565 364 after division of faces to 4 m | [item-fixes](../../physics/2026-10-31-item-fixes/README.md) |
| Water | `C_Water`, static sensor, only the surface | 10 530 | there |
| Static wobble | `C_Object`, static | ≈1,04 (inferior: 1 395 670 − 352 641 by 2026-10-16) | [navmesh](../2026-10-16-navmesh/README.md) |
| Doors, chests, stairs, mobsi | kinematic `C_Object` in the position of animation | class-dump | [objvisual.cpp:355](../../../Jivat/common/graphics/objvisual.cpp#L355) |
| Moving objects, objects | `C_MovableVob`, `C_Item`: lip-shell | — | [dynamicworld.cpp:1682](../../../Jivat/common/physics/dynamicworld.cpp#L1682) |
| NPC | live `C_LivingBody` rigs, bodies `C_Ragdoll`; eye sees | — | [navigationeye.cpp:44](../../../Jivat/common/game/navigationeye.cpp#L44) |

## 3. Measurements

§3.1–3.5 runs were run through `scripts/gq` on Ryzen 3950X + RTX 3080, §3.6 - on RTX 3090 dev-ubuntu. The machine was shared: there were applications in parallel `nav-follow-trail`, load average 7–30. Single-threaded measurements are fixed to the core. Each number is the median of repetitions, p90 and the number of repetitions are in the JSON part.

### 3.1. Current profile runner

Profile taken by `scripts/nav_rl.py population`: pairs of places from `reports/navigation/2026-10-18-rl-env/train-pairs.jsonl`, CharacterVirtual, action sampling without writing, 1 runner on one fixed stream, 20 s, 3 repeat. Population the network does not take on v5 ([navdemos.cpp:1943](../../../Jivat/common/navdemos.cpp#L1943)) weight, so the network is HD (format 3):  10×64×64 and 10×50×100 cards, CNN and GRU cards, no tempo input. Summary — [`data/memory/results.json`](data/memory/results.json).

| Part of the solution | µs decision, N=50, HD | Old profile, round network 2 |
|---|---|---|
| network (`NavPolicy::step`, scalar) | **2 354** | 260 |
| world and other (step of world, animation, physics, test bench) | **1 951** | 650 |
| memory (`update` + `view`) | 722 | 490 |
| eye-opener | 539 | 720 |
| encode | 230 | 370 |
| reward | 45 | — |
| roadways | 31 | — |
| record | 0,6 | — |
| **everything** | **5 873** | 2 490 |

- One runner grant 170 decisions with N=50 and 196 with N=100.
- Eight runner `gq` queues in an hour were not allowed. Without the thrust, this would be ≤ 8 × 196 ≈ 1 570 solutions/sec HD.  2 500/s score, which was used to set the task, is shot on the old round network 2.
- A network in runner is 2 times more expensive than the same network in a separate bench (1,14 ms, §3.4). Apparently, between NPC, the world's step displaces the network weights (≈3 million MAC) from the cache. Packet conclusion solves this: weights are read once per pack.

### 3.2. Eye rays

**Engine benchmark.** `navdemos perception-replay dump-static` the static collision of NEWWORLD in `static.bin`. `perception-replay POSES gaze RAYS.bin` he repeats postures and writes all the rays of the eye in `rays.bin`. Reader - [`scripts/navsim/formats.py`](../../../scripts/navsim/formats.py), results — [`data/rays/engine.json`](data/rays/engine.json).

| What's in the dump | Triangles | Tel |
|---|---|---|
| landscape | 1 564 611 | 1 |
| static | 1 124 061 | 5 694 |
| kinematic objects (doors, mobsi) in the dump position | 139 632 | 1 297 |
| water | 10 530 | 1 |
| **everything** | **2 838 834** (105 MB) | 6 993 |

Poses – 48 successful point teacher episodes from `nav-demos-v5`, by 8 on six boroughs (harbour, Lobart, market, Onar, port and upper streets), by 500 updates in a row. Total 24 000 updates, including 4 800 s far-rays.  5,71 million near casts and 0,29 million far casts. Where do the rays fall: the 73,6% landscape, past 22,9%, static 2,4% objects, movable 1,0% objects, water and NPC are almost 0. The interference on this build is unchanged: 2 688 672 triangle, same key.

The price of the eye in this repeat is 9,05 ms for the update (p90 11,3), 37,5 μs per caste. This is 17 times more expensive than an eye in runner (0,54 ms per solution, §3.1).

**Separate bench.** Code - [`scripts/navsim/raybench/`](../../../scripts/navsim/raybench/), results — [`data/rays/standalone.json`](data/rays/standalone.json). Bench takes the same dump and the same near and far segments as the eye, the inverse edges are not visible. Versions: Jolt 5.6.0 from `Jivat/lib`, Embree 4.4.0, Warp 1.19.0. Build `-O3 -march=x86-64-v3`, 3 repeat, one thread fixed.

| Path | Eye, Mx for update (p50 / p90) | caste |
|---|---|---|
| perception-replay engine | 9 049 / 11 334 | 37,5 |
| eye runner (§3.1) | 539 | ≈2,2 |
| Jolt separately, same geometry | 298 / 392 | 1,19 |
| **Embree, single-beam** | **43 / 59** | **0,17** |
| Embree, pack-by 4 / 8 / 16 | 46 / 50 / 46 | 0,19–0,20 |

- The packs do not help: the 238 rays of the eyes fan out, and the neighboring rays go along BVH in different ways.
- Embree  7 times faster than Jolt at the same geometry and 12 times faster than the eye runner. The eye in runner is more expensive than an individual Jolt for four reasons: original plane refinement, rib cast repetition, 6 993 body in broadphase and head posture. You can't divide them by this dump: it has four mesh categories, not the original bodies.
- Why 17 engine replay is more expensive than runner is not split. In the repetition, the world does not walk, and the timer includes a head posture and clarifications. We take the price of the eye from the runner.

Matching the engine on the same segments same `hit`, |Δdistance| < 1 see same `kind`, |ΔnormalY| < 0,01.

| Where did the ray hit the engine | Rays | Embree | Jolt separately | Embree drop-out |
|---|---|---|---|---|
| landscape | 4 206 098 | 99,996% | 99,986% | 99,90% |
| static | 139 331 | 99,97% | 99,91% | 99,72% |
| water | 65 | 100% | 100% | 60% |
| past | 1 307 033 | 100% | 99,998% | 99,99% |
| moveable | 59 473 | 0%: they're not in the dump | 0% | 0% |

Embree with screening of back faces diverges from the engine on the 0,004% of the rays of the landscape and on the 0,03% of the rays of static objects. We need to weed out: without it, water breaks down. Moving objects - 1% rays; the test bench needs to be added separately.

**GPU, Warp `mesh_query_ray` on RTX 3080**, all 238 of the eye rays, data already in video memory:

| Agents in a pack | pile | Ray/s | Eye/s updates |
|---|---|---|---|
| 64 | 1,26 | 12 million | 51 thousand. |
| 1 024 | 3,25 | 75 million | 315 thousand. |
| 4 096 | 5,14 | 190 million | 797 thousand. |

BVH is built in 17 ms, the process takes 722 Mb of video memory. Distances with Embree without dropout are equal to 100%. There are no back-ends in Warp. It is replaced by a repeated caste behind the plane, and then the match falls to 99,88% on the plane `hit`.

**Streams.** Different agents on different streams. The machine was shared with `nav-follow-trail`, load average was 9–30.

| Flows | Embree, eye renewal/s | Jolt separately, eye updates/s | CharacterVirtual,  PhysicsSystem on stream, steps/s | CharacterVirtual, total PhysicsSystem, steps/s |
|---|---|---|---|---|
| 1 | 24 900 | 3 300 | 67 000 | 67 900 |
| 4 | 92 400 | 9 600 | 226 000 | 199 000 |
| 8 | 166 000 | 14 900 | 440 000 | 226 000 |
| 16 | 293 000 | 22 200 | 624 000 | 137 000 |
| 28 | 277 000–322 000 | 28 400 | 877 000 | 94 700 |

**CharacterVirtual.** Thousand characters run with capsule and NPC settings in 30 Hz:
- capsule - radius 8,2 cm, height 125 cm, as `DynamicWorld` takes it from the bbox HUMANS ([dynamicworld.cpp:419](../../../Jivat/common/physics/dynamicworld.cpp#L419));
- step 60 cm, slope 50°, run 3,45 m / s from the root movement `S_RUNL`.

In one thread, the character's step is 14,9 µs.

On general `PhysicsSystem`, characters don't scale across threads, and there's a lesson here for the test environment. Standing on the ground, CharacterVirtual transfers its weight to the support through the `BodyInterface::AddImpulse` ([CharacterVirtual.cpp:1474](../../../Jivat/lib/JoltPhysics/Jolt/Physics/Character/CharacterVirtual.cpp#L1474)). And he takes the lock on the body record before he checks that the body is dynamic ([BodyInterface.cpp:780](../../../Jivat/lib/JoltPhysics/Jolt/Physics/Body/BodyInterface.cpp#L780)). All characters in one landscape are waiting for one lock.

There are two ways:
- his `PhysicsSystem` on the flow with general forms of statics 13× on 28 flow, ≈470 CB copy;
- zero mass of a character in a common world: 9,8×.

The checksums of positions in all three variants are the same.

 25 000 solutions/s require 25 000 updates  75 000 steps of the character per second the solution is once 100 ms, the step of the world - 30 Hz. It is about one Embree stream and one stream CharacterVirtual. The rays and the movement of the test bench will not be.

### 3.3. Network: output and training by pack

Script - [`scripts/navsim/infer_bench.py`](../../../scripts/navsim/infer_bench.py), results — [`data/inference/results.json`](data/inference/results.json). Network – v5 (`/mnt/shared/gothic-ai/nav-pace-v5/run/last.pt`), PyTorch, 30 repeats after 5 warm-ups. Parity on 4 096 agents with non-zero latent state logiter 1,6·10⁻⁵ on CPU and 1,3·10⁻⁵ on CUDA (admission 10⁻⁴).

Withdrawal, decisions/s in the pack B:

| Path | B=1 | B=64 | B=1 024 | B=4 096 |
|---|---|---|---|---|
| C++ `NavPolicy::step`, scalar 1 flow (3.4 and §3.1) | 880 in a separate bench, 425 in runner | — | — | — |
| CPU, PyTorch fp32, 1 flow | 1 487 | 1 761 | 707 | 1 079 |
| CPU, PyTorch fp32, 8 flow ¹ | 12 | 327 | 1 854 | 3 018 |
| RTX 3080, CUDA Graph, fp32 | 12 700 | 139 000 | 161 000 | 170 000 |
| RTX 3080, CUDA Graph, fp16 | 10 000 | 208 000 | 289 000 | **328 000** (12,5 ms, 2,3 GB) |
| RTX 3080, CUDA Graph, bf16 | — | — | — | 273 000 |

¹ Eight threads shared kernels with neighboring applications, these cells are understated; they didn't measure them again.

- Bundle on GPU in fp16 pull-out 13× from the target. Already B=64 it 208 thousand decisions/c 8× objectives.
- The next limit is the transfer of inputs to GPU. The fixed memory gives ≈13 GB / s. The input of one agent in fp32 weighs ≈372 KB, it is ≈35 thousand agents/s. The packaged input (uint8 probabilities, fp16 height) weighs ≈113 KB, it is ≈115 thousand / s.  25 000 solutions/s fp32 eats 71% tires packed — 22%. So, the inputs should be packed on CPU or keep the memory on the GPU.
- On CPU the pack doesn't scale B=64 in the same stream 0,57 prank-up. But that’s twice as fast as scalar C++ in a single bench (1,14 ms) and four times faster than runner (2,35 ms). For HD network, packet output pays off without GPU.

Training: simplified loss of BC, AdamW, budget 6 GB of video memory.

| Data | Pack × length | Step | Decisions/c |
|---|---|---|---|
| video-memory | 8 × 64 | 10,8 ms | 47 000 |
| video-memory | 64 × 64 | 60 ms (2,5 GB) | 68 000 |
| uint8 on CPU, copy at every step | 8 × 64 | 143 ms | 3 600 |
| uint8 on CPU, copy at every step | 64 × 64 | 152 ms | 27 000 |
| video-memory | 256 × 64 | not fit: one fp32 input 6,1 GB | — |

Current BC gives ≈1 300 solutions/s. The net itself GPU learn 36–52 faster. So learning comes down to reading the case from the disk and copying, not counting. A test bench that writes experiences directly to memory of learning removes this limit in the same way as Isaac Gym and the QQ Madrona (§1).

### 3.4. Memory directly into the network inputs

Code: [`Jivat/tests/navsim_memory_bench.cpp`](../../../Jivat/tests/navsim_memory_bench.cpp), target `gothic-navsim-memory-bench`. Bench repeats the 24 memory track (`JIVAT_NAV_MEMORY_TRACE` from `nav_rl.py drive` to v5 s `--force-pace run`, 5 653 per pass readouts,) 6 replays after heating, one fixed stream. The merged path lives only in the bench: the classification of the cell and the rotation into the frame of the body are written immediately in the pre-determined planes of the input `[C][H][W]`, without `Layer`, `Cell` and separate `encode`. The engine didn't change.

| Part, MC on the decision | The current path | Fused float32 |
|---|---|---|
| `update` (grid-recording) | 146 | 146 (change) |
| `view` near + encode near | 232 + 110 | 308 |
| `view` far + encode far | 192 + 116 | 194 |
| eye, road and body vector | 3 | 3 |
| **memory** | **≈799** | **≈651** |
| for comparison: step of the network, scalar C++ | 1 142 | — |

- Savings on `view` and card encoding – 148 μx 650 (22,7%). The far fused reads only the front rows of 50–99, which takes the HD input, so it is 1,6 times cheaper than the previous ones view far + encode far; near cheapened 10%. Run with inlineCopies of the supporting functions 307 μc (34,7%) but was on a busy core: unchanged `update` he stood 245 µs instead 146. So here's a careful run.
- Equality: The planes of the fused path are bitwise equal to `encode(view())` on all 39 571 readouts; uint8 equal to `lround(·255)`, fp16 equals `(half)float32`.
- Packaged input – probabilities and validity in uint8, heights ( −10 to 10) in fp16. It weighs 113 486 bytes per agent instead of 372 508 in float32,  3,3 times less. On CPU, it costs ≈18 μx more: without `-mf16c` GCC translates to fp16 call libgcc. It is three times cheaper to transfer to GPU  (§3.3).
- Even after the merger, memory remains the most expensive part of the solution without the engine: ≈0,65 ms.

### 3.5. Root movement tables

Script - [`scripts/navsim/motion_table.py`](../../../scripts/navsim/motion_table.py), results - [`data/motion/results.json`](data/motion/results.json), full table - on NAS (`/mnt/shared/gothic-ai/nav-sim-research/motion/final/table-full.json`, SHA-256 174b661c…). Teacher's Corpus `nav-demos-v5`: 939 episodes, 906 332 step over 100 ms six families, 750 episodes for fit and 189 for check. Table - Component median of shift per step (forward, right, up, turn) on the key from current keys and 0–3 of past decisions with age in baskets. Learns only on free steps: there is a support, a slope to 10°, without a stop, water, jump and climbing.

Position error on one step 100 ms, test episodes:

| The history of keyboards | p90, footsteps | p90, footsteps |
|---|---|---|
| 0 decision-making | 6,8 cm | 10,2 cm |
| 1 | 5,6 cm | 8,4 cm |
| 2 | 5,2 cm | 7,5 cm |
| 3 | 4,8 cm | 7,0 cm |

Open windows when moving (3, p50 / p90): 1 c – 13 / 33 cm; 3 c - 35 / 72 cm; 10 c - 1,1 / 2,1 m. Without a history of 10 with 1,2 / 2,5 m out.

By baskets, history 3:

| Basket | Share of the hull | Mistake p50 / p90 |
|---|---|---|
| step | 73,3% | 0,5 / 4,8 cm |
| obstruction | 10,6% | 10 / 34 cm |
| slope 10–20° | 9,3% | 2,9 / 9,2 cm |
| slope 20–30° | 3,7% | 5,5 / 12,4 cm |
| slope > 30° | 5,6% | 0 / 10,8 cm |
| water | 1,0% | 10 / 10 cm |
| ±0,5 jump-off | 1,3% | 32 / 50 cm |
| climbing | 0,2% | 25 / 52 cm |
| supportless | 2,3% | 10 / 45 cm |

For p90 families of free pitch: point 3,3 cm, jump 3,9, water 4,4, approach 4,7, follow 5,8, object 10,6. Turning in place - 9,0° per 100 ms (90°/s, without weapons), 18° is only in ≈5% steps.

Outcome:
- free step table repeats to ≈5 cm per solution, and this is enough;
- stop, jump, climb and fall (≈15% steps) table without collision does not repeat - there you need CharacterVirtual and your own sample jump and rise;
- demolition to 1–2 m per 10 with no feedback expected; in a closed cycle, politics itself corrects the course, so it is necessary to measure both the open repetition and the closed cycle (§5).

### 3.6. Memory on GPU (RTX 3090 and 3080)

Code - [`scripts/navsim/gpumem/`](../../../scripts/navsim/gpumem/), results — [`data/gpumem/results.json`](data/gpumem/results.json). Memory transferred to GPU by a pack of N agents as CUDA C++ via extension PyTorch. Warp the broken match requires compiler flags (`--fmad=false`, exact division and root), and the order of the rays is kept by warp synchronization, which is not present in Warp.
- **Recording of rays:** one warp CUDA per agent and grid. The rays go by the slot number, between them stands `__syncwarp`. 32 the filaments divide the cells of the same beam: inside the beam, the cells are different, so the order between the beams is the same as in the engine ([navigationmemory.cpp:235](../../../Jivat/common/game/navigationmemory.cpp#L235)).
- **Reading:** gate-cage.  near and far planes are written directly into the HD network input tensor (CHW, float32), without a separate input `View`.

**Engine parity.** Reference: `NavigationMemory` and `NavPolicy::encode` engines, assembled by a separate library from the same branch ([`navsim_memory_ref.cpp`](../../../Jivat/tests/navsim_memory_ref.cpp)). Checked all 24 records §3.4: 16 950 updates 5 653 reading, 514 million input values.
- Differences in 0: all values are bitwise equal.
- The HD network’s actions on all four heads coincided with 5 653 from 5 653 reads.
- Track memory (`journey`) in v5 scales is turned off. It's being checked by a synthetic `journey=1` record, also broken.

**Volume.** Agent status on GPU — 1,59 MB:
- near- 0,45 MB grid and far 1,09 MB grid, by 109 bytes per cell vs. 176 bytes per cell CPU;
- path history, ray stamps and window of a familiar map - ≈0,05 MB.

Network input adds 0,36 MB. The process is measured at ≈1,7 MB per agent, not 3 MB as estimated by layout CPU.

**Cost.** One solution is 3 memory update and 1 readout. Median – by 20 repetitions after warming up:

| N | update, MT on agent | readout, μx to agent | memory, μx on the decision | decisions/with one memory | process-memory |
|---|---|---|---|---|---|
| 64 | 23,2 | 11,8 | 81,2 | 12 300 | 0,5 GiB |
| 256 | 6,78 | 9,57 | 29,9 | 33 500 | 0,8 GiB |
| 1 024 | 2,17 | 9,13 | 15,6 | 64 000 | 2,1 GiB |
| 2 048 | 1,54 | 9,02 | 13,6 | 73 300 | 3,7 GiB |
| 4 096 | 1,22 | 8,91 | 12,6 | 79 600 | 7,1 GiB |
| 6 144 | 1,14 | 8,95 | 12,4 | 80 800 | 10,4 GiB |
| 8 192 | 1,09 | 8,95 | 12,2 | 81 900 | 13,7 GiB |

Lines to 2 048 are removed next to the dev-ubuntu,  4 096–8 192 strings in the window where services (Gemma, Strands, FRIDA, laugh detector) are stopped at ≈2,5 minutes. In both cases, the map counted only this work.

What does it mean:
- On CPU, the same work costs ≈651 μx of flow per solution (§3.4),  GPU — 12,6 μx with 4 096 agents. One card replaces ≈50 streams CPU.
- Above 4 096 agents, the gain is almost over. Upgrade is almost free (1,1–1,5 μs), the main price is reading (9 μs): classification and reduction to 3×3 of the world cells into the entry cell. It is about 5 times slower than the bandwidth limit of the memory of the video card, so if necessary, accelerate it first.

**RTX 3080 on Ryzen** — same `bench.py remote --host ryzen`class `quick`There were two applications next to each other `nav-follow-trail` without GPU. Match with the engine and there is broken: 5 653 reading, actions 100%.

| N | update, MT on agent | readout, μx to agent | memory, μx on the decision | decisions/with one memory | process-memory |
|---|---|---|---|---|---|
| 64 | 25,9 | 14,6 | 92,2 | 10 800 | 0,5 GiB |
| 256 | 7,75 | 13,3 | 36,5 | 27 400 | 0,8 GiB |
| 1 024 | 2,52 | 12,1 | 19,7 | 50 800 | 2,0 GiB |
| 2 048 | 1,91 | 12,2 | 17,9 | 55 800 | 3,7 GiB |
| 3 072 | 1,67 | 12,0 | 17,1 | 58 700 | 5,4 GiB |
| 4 096 | 1,58 | 12,1 | 16,9 | 59 200 | 7,0 GiB |

 3080 memory is more expensive than 1,3 memory 3090.  SM and memory bandwidth were expected 1,2. The most lagging reading: 12,1 μx vs 8,9.  Ryzen desktop occupies 1,4 GB from 10, therefore, it is reasonable to hold a 2 048–3 072 agent next to the network.

## 4. Options

The scores are collected from §3: μx flow per solution. "Now" - profile §3.1 (HD, N=50, 1 runner).

### Variant 1. Acceleration inside runner

The world, animation and physics remain engine-driven, only the way of solving changes.

| Part part | Current | After | Than |
|---|---|---|---|
| network | 2 354 | 570 on CPU / ≈50 s GPU | pack on all NPC runner: PyTorch on 1 stream at B=64 — 0,57 prank-up (§3.3);  GPU servers with CPU servers are packing and transferring |
| memory + encode | 952 | ≈800 | leaked (§3.4) |
| eye-opener | 539 | ≈150? | Embree static + Jolt for mobile bodies only; not measured, graded by §3.2 |
| world and so forth | 1 951 | 1 951 | change |
| reward, roads, record | 77 | 77 | — |
| **everything** | **5 873** | **≈3 900 / ≈3 400 / ≈3 000** | network on CPU /network on GPU /plus Embree |

Winning — 1,5–2×.  10× is lacking: engine world (1,95 ms) most budget solution (1,12 ms). But the first two lines - a small edit, which is needed and the test bench.

### Variant 2. CPU-engineless

A separate process per thousands of agents, a pool of C++ streams (as in the EnvPool):
- statical `static.bin`;
- eye Embree;
- CharacterVirtual capsule-wise NPC;
- translational movement on the tables of root movement, rotation of the code;
- memory is written directly into the network;
-  GPU packet network, GPU training close by.

| Part part | max-flow | Wherefore |
|---|---|---|
| eye-opener, Embree | 43 | §3.2 |
| memory: `update` + fused `view` and cards | ≈650 | §3.4 |
| entries | 3 | §3.4 |
| CharacterVirtual, 3 step of the world 30 Hz on the solution 10 Hz | 45 | §3.2 |
| roads and teacher, reward | 76 | §3.1 |
| network | ≈0 on CPU | GPU, 328 thousand decisions/s (§3.3) |
| **everything** | **≈820**, ligature ≈900 | |

One thread gives ≈1 100–1 200 solutions/s, 6–7 times more runner (170–196).  28 streams of Ryzen Embree and CharacterVirtual accelerated by 11–13 times. Memory scaling is not measured, it itself appeals to memory more than any other memory. At the same 12–13× is ≈13–16 thousand solutions / s, and on a quiet machine at 16–20× — ≈18–24 thousand.

The 2 variant gives 8–15× from the current HD path and reaches 25 000/s only if the memory is cheaper by half, up to ≈0,3 ms. Memory – 80% solutions. It can be accelerated by SIMD in the merged path, grids in uint8 and the recalculation of the far-view less often, following far-rays. Memory transfer to GPU this limit is removed entirely (option 2b).

### Variant 2b. Hybrid: memory and network on GPU

The same CPU booth as the 2, but the memory lives in video memory and is written directly into the network input (§3.6). Eye rays go from CPU to GPU: ≈10 KB to solution, together with the input vector ≈18 KB. At 50 000 solutions/s, it is ≈0,9 GB/s, near the 7% fixed bus (§3.3). Only action goes back.

| Part part | µs decision | Location |
|---|---|---|
| eye-opener, Embree | 43 | CPU, flow (§3.2) |
| entries | 3 | CPU, flow (§3.4) |
| CharacterVirtual, 3 step | 45 | CPU, flow (§3.2) |
| roads and teacher, reward | 76 | CPU, flow (§3.1) |
| garment (not measured) | ≈0–80 | CPU, flow |
| **CPU everything** | **≈170–250** | |
| memory: 3 Updates and Reads | 17–18 (RTX 3080, N=2 048–3 072); 12,6 on RTX 3090 | GPU (§3.6) |
| network, fp16, pack | ≈3 | GPU (§3.3, RTX 3080) |
| **GPU everything** | **≈20–21** on RTX 3080 | |

CPU-part: one thread gives 4–6 thousand solutions / s, 28 threads at 12–13× — ≈50–75 thousand. GPU-part on RTX 3080: ≈48–50 thousand solutions / s. CPU and GPU work on the pipeline over neighboring packs, so the collection rests on the slower part: **≈45–50 thousand decisions/s on one Ryzen**, ≈30× from the current HD path.  RTX 3080 is placed on the 2 048–3 072 agent 3,7–5,4 GB of memory, ≈1–1,5 GB of network and 1,4 GB of desktop.  RTX 3090 is placed next to the working services 2 048, and with the services stopped — 8 192.

Learning shares the same map. A learning step on GPU costs ≈15–21 μs per solution (47–68 thousand/s, §3.3). If each solution is trained once, the solution takes ≈36–42 µs GPU on RTX 3080, it is ≈24–28 thousand solutions / s: exactly the goal. More passes per solution - proportionally less collection.

Memory teacher. `NavMemoryTeacher` quantize near 64² and far 100², collected `View` on CPU ([navmemoryteacher.h:21](../../../Jivat/common/navmemoryteacher.h#L21)). Copy them with GPU — ≈0,2 MB for the solution  25 000/s is ≈5 GB/s, about 40% tires. Therefore, the cards for it are swinging only in DAgger, and the PPO teacher is not needed.

### Variant 3. Full GPU test bench

Eye, memory, movement and network – on GPU, as in Madrona and Isaac Gym. Memory on GPU is already there (§3.6), Warp rays give ≈800 thousand eye/s updates with 4 096 agents (RTX 3080). But:
- CharacterVirtual no GPU, the motion controller would have to write again and prove it matches the engine;
-  Detour teacher and roads are written to CUDA;
- Warp it does not cut back the edges, its replacement gives 99,88% matches instead of 99,996%.

It would remove the limit of the CPU part of the hybrid (≈50 thousand / s), but the same GPU part (≈16 μs per solution on 3090, ≈20 on 3080) holds it around 50–60 thousand/sec until memory readout is accelerated. The win against the hybrid is small, and the work is an order of magnitude more. No taking.

### Comparison

| | Variant 1 | Variant 2 | Variant 2b. hybrid | Variant 3 |
|---|---|---|---|---|
| decisions/s Ryzen | ≈2 400–3 100 (8 runner) | ≈13 000–24 000 | ≈45 000–50 000 collecting; ≈24 000–28 000 with the same map of learning | ≈60 000, memory reading is not accelerated (assessment) |
| current ≤1 570 (HD) | 1,5–2× | 8–15× | ≈30×  15–18 x with training | ≈40× |
| write | packet output, memory fused | navigation library, test bench, pool of threads, GPU output | variant 2;  GPU memory already exists (§3.6) | all on GPU, its own motion controller |
| engine-likeness | same-world | same collision and CharacterVirtual, rays 99,97–99,996% | variant 2; memory is bitwise the engine | your movement, your rays 99,88% |

## 5. How to take the test bench

The test bench is accepted by three checks, from simple to main. Thresholds below - proposal; the first two checks are first removed in the test environmentard, then the thresholds are fixed.

1. **Same input -- close trajectory.** Take the teacher's episodes from the engine ( `nav-demos-v5` case, 189 delayed episodes from §3.5): starting position and keys of each decision. The test bench loses the keys without feedback, the positions are compared in steps this is how the gap is measured by the (distance between the two sides [Aljalbout 2025](https://arxiv.org/abs/2510.20808)). Acceptance:
   - free pitch p90 ≤ 5 cm (tables already given 4,8);
   - window 10 with motion p90 ≤ 1 m (the tables without collision give the 2,1);
   - stop, jump, climb and steps without support - p90 is at least half as small as that of tables (34 / 50 / 52 / 45 cm), because it is for them that the test bench has a CharacterVirtual;
   - turn in place - the same 90° / s and 180° / s.
2. **The same posture, the same rays and the same memory.** On 24 000 updates `rays.bin` (§3.2), the same posture displays the same `hit`, |Δdistance| < 1 see same `kind` and |ΔnormalY| < 0,01 y ≥ 99,9% rays World, StaticVob and Water (Embree already gives you a good idea 99,97–99,996%, §3.2). Rays on NPC and moving objects are considered separately: in a static dump they are not. Memory from the same rays gives bitwise the same network input plane, this has already been tested on 39 571 reading (§3.4).
3. **A closed cycle is no worse than an engine.** Same HD and v5 weights, same seat pairs and same seeds by family (point, approach, follow, object, water, jump). In the engine and in the test bench - by the same number of episodes. For each family, the difference in success and the share of bypasses of the test bench and engine is no more than 2 paired SE. Additionally, the 3–5 ranks of checkpoints of different quality coincide: rank correlation ≥ 0,8. This is a lesson of Habitat: before the collision edits, the simulation's correlation with reality was 0,18, after which it was a very simple game — 0,84 ([Kadian 2020](https://arxiv.org/abs/1912.06321)).

The policy trained in the test environment is accepted as it is now: live dial in the engine after each round. The test bench only teaches it, the final exam remains with the engine.

## 6. Plan

Steps - proposal; each ends with a verified result.

1. **Packet conclusion and memory-record runner.** Population-the regime considers the network to be a bundle of all NPC runner (C++ GEMM or libtorch on CPU; later, the general GPU server). Memory is written directly in the plane of the entrance (§3.4). SIMD-we no longer measure the merged path version: in the test bench, memory goes to the GPU.  `world_and_other` profile is broken down in parts. Bottom line: same profile §3.1, network ≤ 0,6 ms and memory + encode ≤ 0,8 ms per solution; parity of actions with the current path on recorded inputs. This accelerates the current collection of ≈1,5× on CPU and ≈1,7× with the network on GPU even before the test environment.
2. **General Library of Navigation.** Memory, coding, networking, familiar roads and teachers are already being assembled without the engine (§2). They are taken to the library with `RayCaster` interfaces, body postures, clocks, roads and paths. The bottom line: `gothic-navpolicy-contract` contracts and roads run in the library, game behaviors remain unchanged.
3. **Stand v0, one agent.** Static collision from the dump (`static.bin`), eyes on Embree, CharacterVirtual with NPC settings, translational movement - root motion tables §3.5, rotation - code as in `npckeys.cpp`. Memory - §3.6 cores on GPU. Bottom line: acceptance of 1 and 2 (§5).
4. ** v1 test bench, thousands of agents.** Pool of C++ streams on the model of EnvPool: one pack, pre-dedicated buffers. The rays and input vector go to GPU, the memory and network are counted there, the observations remain in the learning memory.  Detour Teacher – Your `dtNavMeshQuery` on Stream. Bottom line: ≥ 40 000 solutions/with Ryzen collection and ≥ 25 000 together with learning on the same card; acceptance 3.
5. **Training at the test environment.** A round of DAgger or PPO is entirely in the test bench, the score is a live set in the engine, as it is now after each round. The result: the round, which in runner was a day, goes in hours, and the live set is not worse.

## 7. Risks

| Risk | What's the threat | Action |
|---|---|---|
| `world_and_other` (1,95 ms) not disassembled in parts | the winnings of 1 may be less | the first step of the plan takes the profile of the world piece by piece |
| Stress, jump, climb, fall - ≈15% steps | the policy from the test bench rests or jumps differently than in the engine | CharacterVirtual guild-set; jump-and-lift `npc.cpp`; acceptance 1 basket-basket |
| In a static dump there are no NPC and moving objects, the doors are in the dump position | politics does not learn to bypass others and open doors (lesson Isaac Lab, §1) | capsules of other agents in the test bench BVH; doorway;  NPC Eye – in 2 Acceptance Separately |
| Politics finds test bench errors (sliding along walls, cuts) | in the test environment, success grows, in the engine, no | geometry of collision in both worlds; final evaluation only in the engine; checkpoint 3 |
| Teacher and roads require world data: waynet, places, routines | the test bench will not repeat the follow family without them object | upload graph and tags to file (§2); we don't touch the roads while it's going `codex/nav-carrot` |
| Collection and training share one card | learning with multiple passes on each solution eats up the collection | GPU-part of the collection ≈16 μs for the solution; if not enough, speed up the reading of memory (§3.6, ≈5× to the bandwidth limit) or learn on the second card |
| Ryzen  `gq` is usually occupied for hours | booth and training waiting | test bench measured in class `quiet`; teaching — `batch` |
| The memory teacher reads the cards CPU | for DAgger they have to be pumped with GPU, ≈5 GB / s at 25 000 / s | cards only swing in DAgger; if the tires are not enough – memory teacher on GPU or keyboard teacher; PPO teacher not |

## Data

| Part part | Code | Results in git | Raw data on NAS |
|---|---|---|---|
| Engine rays: collision dump, eye rays, eye price | `navperceptionbench.cpp`, [`scripts/navsim/formats.py`](../../../scripts/navsim/formats.py) | [`data/rays/engine.json`](data/rays/engine.json) | `/mnt/shared/gothic-ai/nav-sim-research/rays/` |
| Separate bench of rays and CharacterVirtual | [`scripts/navsim/raybench/`](../../../scripts/navsim/raybench/) | [`data/rays/standalone.json`](data/rays/standalone.json) | `/mnt/shared/gothic-ai/nav-sim-research/raybench/` |
| Output and network training | [`scripts/navsim/infer_bench.py`](../../../scripts/navsim/infer_bench.py) | [`data/inference/results.json`](data/inference/results.json) | `/mnt/shared/gothic-ai/nav-sim-research/inference/` |
|  runner Profile, Memory and encode | [`Jivat/tests/navsim_memory_bench.cpp`](../../../Jivat/tests/navsim_memory_bench.cpp) | [`data/memory/results.json`](data/memory/results.json) | `/mnt/shared/gothic-ai/nav-sim-research/memory/` |
| Traffic tables | [`scripts/navsim/motion_table.py`](../../../scripts/navsim/motion_table.py) | [`data/motion/results.json`](data/motion/results.json) | `/mnt/shared/gothic-ai/nav-sim-research/motion/` |
| Memory on GPU: parity and price | [`scripts/navsim/gpumem/`](../../../scripts/navsim/gpumem/), [`navsim_memory_ref.cpp`](../../../Jivat/tests/navsim_memory_ref.cpp) | [`data/gpumem/results.json`](data/gpumem/results.json) | `/mnt/shared/gothic-ai/nav-sim-research/gpumem/` |

Web sources of 1 section - by links in tables; numbers taken from the text of articles and documentation, derived by me marked.
