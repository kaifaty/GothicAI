#  CPU architecture: where the big invisible gain sits

Date: 2026-11-26. Status: Research, plan awaits user decision. Budget run- 0: numbers from [november 25 measurement](../../performance/2026-11-25-cpu-city-wild/README.md) and code `main` `f6b8b37b2`. Continues [CPU-optimization of 25 in November](../2026-11-25-cpu-optimisations/README.md).

The User Principle (26 November): Optimization under the player’s eye should not be noticeable. Visible LOD Position (N4) Rejected; the levers below are invisible (behavior and picture do not change).

## Where it is now

The main stream of the frame is consistent (`MainWindow::render`, `mainwindow.cpp:1589`): `fence.wait` → `tick` → `finishStep` → `encode` → `submit`. Parallel only the passage of the NPC postures inside `finishStep`. Market, MS/frame:

| Stage | ms | Streams |
|---|---:|---|
| tick (world_logic 2,6 + prepare 0,45 + physics 0,5) | 3,7 | 1 |
| finishStep (posture 1,1 wall; staff 4,6–5,7) | 1,2 | pool + 1 |
| encode (encode_main 1,6–1,7) | 2,0 | 1 |
| **critical CPU** | **~6,9** | |
| GPU | 4,3 | stockpile |

 NPC (1,9 ms) and command recording (1,6–2,0 ms) are on the same thread. Pool `Workers` (up to 16, `workers.cpp:166`) already counts poses - parallelism infrastructure is there.

## Leverages (invisible, by impact/effort)

### A. LTO — solved, ~0,5–0,75 ms invisible

LTO the engine was not enabled (`CMAKE_INTERPROCEDURAL_OPTIMIZATION` not specified;  `INTERPROCEDURAL_OPTIMIZATION OFF` string in `CMakeLists.txt:310` is IPO Jolt, not an engine). First sample of inclusion on Ryzen (GCC 15.2, `-flto`) gave **drop-binar** (SIGSEGV/SIGABRT at launch, "corrupted double-linked list"). Diagnosis (`addr2line`): a drop in the **audio OpenAL Soft** — `MixHrtfBlend`/`Voice::mix`/`DeviceBase::renderSamples`; GCC LTO miscompiles SIMD-mixer HRTF (type-punning/alignment). Treatment: eliminate OpenAL from LTO (`set_target_properties(OpenAL alcommon PROPERTIES INTERPROCEDURAL_OPTIMIZATION OFF)`), the engine remains with LTO.

After fixing, the binar is stable. Measurement OFF→ON (Ryzen, offscreen, 2560×1440, one base `d2b4bc688`, `perf-20261126T040012Z-24452` / `perf-20261126T035613Z-19040`):

| Zone, MS/frame | The OFF Market → ON | The forest OFF → ON |
|---|---:|---:|
| tick | 3,715 → 3,263 (−0,45) | 3,261 → 2,794 (−0,47) |
| world_logic | 2,639 → 2,304 (−0,34) | 2,338 → 1,995 (−0,34) |
| npc_full_tick | 1,135 → 1,003 | 0,834 → 0,703 |
| npc_simplified_tick | 0,805 → 0,666 | 0,840 → 0,699 |
| prepare | 0,449 → 0,375 | 0,415 → 0,331 |
| frame p50 | 6,892 → 6,365 (−0,53) | 6,708 → 5,953 (−0,76) |

Daily parity ON vs OFF: 304 028 samples, journal is byte identical, all tolerances of pass - behavior does not change (LTO - net optimization). The winnings are concentrated in `world_logic` (NPC tics) and `prepare` – a serial CPU code that LTO is well inline/devitalizes.

File: `JIVAT_ENABLE_LTO` option (default OFF, so as not to change untested platforms and fast Debug iteration), IPO option for Release/RelWithDebInfo; included in `scripts/ryzen-build.sh` (perf/e2e/benches Ryzen and dev-ubuntu, GCC verified) and `scripts/linux/build.sh` (player release). OpenAL always excluded. Mac/Windows LTO — later, after the inspection Clang/MSVC.  `stringop-overflow` warning in `gameplaydefinitions.cpp` remains (latent UB, not falling) - separate debt.

### B.  NPC parallel tics – checked, blocked by dependencies

Code Diagnostics (26 November): `Npc::tick` is not a pure function, but an order-dependent mutation. Barriers to parallel-for:
- **tick `npcArr`** — "Scripts in a tick may add and remove NPCs; the loop keeps indices, never iterators" (`worldobjects_npctick.cpp:198`); parallel bypass of the array that tics change is unsafe;
- **combat pairs and `currentTarget`** read/write NPC (`implAttack`, `nonlethalTarget`, meleewindow);
- **yard-plate** `currentFpLock` (`npc_routine.cpp`) — the overall resource, the order of conflict resolution affects the result;
- **perception** (`implLookAtNpc`, `attention.tick`) general mutations (`BloodSpawn::onDead`, `BodyController::takeover`).

Passing poses is safe because posture is a function of the clock of the world; tick-no. Simple parallel-for will give races and non-determinism (daily parity will not pass). The safe parallel slice is small (true idle without a routine/fight/look) and the expensive `implAiTick`/`tickRoutine` is about-dependent. B  Mass redesign: Deferred structural changes (command buffer), splitting into independent archetypes/cells, dependency graph. This is a big project, not a quick win.  ~1–1,4 ms score remains, but effort/risk is high.

### C. Parallel command recording (encode)

`encode_main` 1,6–2,0 single-flow. Vulkan multithreaded (secondary command buffers); Tempest there's one buffer with shared caches. Recording factor by passageways/groups of objects. Potential **~1 ms**. Effort high (Tempest), risk medium.

### D. Event simulation of NPC (Society by default)

Full tics 1,1 ms - mostly standing idle NPC.  [ 24 in November](../2026-11-24-npc-cpu-research.md) strategy: ticking by schedule/event/perception, not every frame. Potential **~0,8–1 ms**. Invisible at proven parity. Already designed; fully signed awakening contracts are required.

### E. General posture (animation sharing)

Same skeleton + animation + phase in the crowd → one posture rating per group (UE Animation Sharing). The amount of workers 4,6–5,7 ms falling; winning a wall is only if it is a critical path. Invisible in identical postures. The force is medium, the return of the wall is unclear - after A–D.

## Procedure

1. **A (LTO)** — solved and infused: ~0,5–0,75 ms invisible, parity byte. OpenAL excluded LTO. PGO — continuation.
2. **B (parallel-tic)** — blocked dependencies: tick mutates `npcArr`, combat pairs, armor points; you need a Mass redesign. Big project.
3. **D (event-simulation)** — checked by [D1](../2026-11-26-society-idle/README.md), [D2](../2026-11-26-society-pose/README.md), [D3](../2026-11-26-society-fix/README.md), [D4](../2026-11-26-society-profile/README.md):  Society constant pilot is by-byte parity (−8,5% ticks per day) but the price of **negatively** zones in all combinations of barriers removed (city +0,059 ms, forest +0,030).  D4: overhead is native binding (eligibility+bridge sleep + interest ~0,093 ms/frame), not shadow simulation (advance 0,0004); savings in the city ~0,008 ms (1,66 pass / frame cheap long-distance). The barrier is a mismatch of purpose: D only lulls cheap long-range idle, and CPU cities eat near active Full-tier, inaccessible to D without violating invisibility/parity. **D not a lever for the city/market**, edifications rejected.
4. **C (parallel encode)** — priority following lever encode_main ~1,6–2,0 ms on a single stream Vulkan secondary command buffers, refactor Tempest. Does not affect the behavior of NPC (recording commands is independent of simulation in a deterministic order), addresses the value actually present in the frame. Separate large project.

The Big Unseen Win is Real, but Requires Diging Beyond the Diagnosis. A (LTO) solved and merged (~0,5–0,75 ms). B based on the fundamental dependencies of the tick (needs a Mass-redesign). D tested in two batches and turned out to be a small/negative lever - the ceiling estimate was overestimated; priority shifted to C (parallel encode). Each step is a separate batch with its own switch/parity and a general run of the price after the merger; ceiling the goal to measure before implementation.

## Limitations

- A-E scores – order by article and experience of other engines, not measured; real numbers will give a diagnosis and pairs.
-  B/C parallelism requires determinism: Daily parity and e2e are mandatory gates.
- Mac (M1 Pro, 10 kernels)  Ryzen (16) give different parallel winnings; prices are measured on both if the decision depends on the platform.
- N4 (visible LOD postures) rejected by the principle of "invisible" and removed (revert #1819, #1822).