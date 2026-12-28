# Non-standard optimizations of CPU and the whole frame (except for SSAO and fog)

 2026-11-07/08 study, only reading code and data already taken; game and assembly did not start.

Reference data (outside git, read only CSV and reports):
- **Ryzen**, Vulkan, 1728×1117,  `be62e3af` committ, build with profiler: `/Volumes/DevSSD/Dev/projects/gothic/.claude/worktrees/engine-shader-usage-68d185/.bench/perf-20261107T203338Z-34985/` (market, forest, interior × 2 repeat).
- **Mac M1 Pro**, Metal, 100 %, same commit, `JIVAT_GPU_PASSES=1`: `.../engine-shader-usage-68d185/.bench/perf-20261107T201323Z-25682/` and `perf-20261107T092943Z-22807/` (with night harbor).
- Reports in git: [docs/performance.md](../../../../docs/performance.md), [anim-lod.md](../../../../reports/engine/2026-11-03-streaming-optimisation/anim-lod.md), [baseline.md](../../../../reports/engine/2026-11-03-streaming-optimisation/baseline.md), [shader price list](../../../../reports/engine/2026-11-07-shader-optimisation/README.md).
- My CSV parsing scripts are in the session time folder: `/private/tmp/claude-501/-Volumes-DevSSD-Dev-projects-gothic--claude-worktrees-affectionate-bhaskara-120f11/4957e2e2-1d15-442e-802b-35c51681f86b/scratchpad/` (`seg.py` spreads the frame by `*_first_ns/*_last_ns`, `anim2.py` builds `parallel_animation` regression by the amount of thread work, `gpu.py` reduces GPU intervals Metal).

The paths to the code below are from the root of the repository (`Jivat/...`), the lines are from `main` to the root of the repository `76606ebf`.

## Summary rating: what will give the most

### Takeaway
Two big wins are visible right from the data, and both are — **not computation, but organization of the frame**. First: on Ryzen ~3,4 ms from 9,9 ms frame (~35 %) – a consecutive "tail" inside `parallel_animation`. It does not depend on the number of animated NPC. Second: on Mac in the interior, the ~12,5 frame recording MS is synchronously waiting for GPU, and CPU with GPU are strictly in turn. The assembly flags (PGO, ThinLTO, `-fno-semantic-interposition`) are not included anywhere in the repository – it is the third largest and cheapest item.

### Cited Findings
Rating: win × confidence / price. My scores, according to the data below.

| # | Location | What now | Reception | Valuation of winnings | Based on what |
|---|---|---|---|---|---|
| 1 | `WorldObjects::updateAnimation`, [worldobjects.cpp:1043–1083](../../../../Jivat/common/world/worldobjects.cpp) | After parallel passage, consecutive cycles are followed over all 1053 NPC: `updateMeleeShadow` (pc. 1049), `resolveMeleeContacts` (1061), `syncLogicalBodyState` (1081). Inside `updateMeleeShadow` are two heap vectors and linear `find_if` on the common vector of shadow bodies under mutex, total O(N²) | Transfer work to NPC to parallel passage, same stream, data in its cache. Body Slot on NPC Index instead of `find_if`. The body counts only at NPC next to the active blade. Vectors – Reusable or personnel arena | Ryzen −1,5…−3 ms (15–30 % CPU frame); Mac −1…−2 ms CPU | Regression on 3237 frames: `wall = 3,37 + 0,124·worker_sum`, r = 0,89 (market); code |
| 2 | Metal, the window between the beginning of `Renderer::draw` and `InstanceStorage::commit` | In the interior, `storage_commit` begins on average through 12,5 ms after `encode_main` (outdoors via 0,55–0,63 ms). `fence_poll` = 0: waiting moved from the fence inside the footage. The only Tempest Metal path with synchronous waiting in this window — `MtBuffer::update` → `uploadBuffer(…, wait=true)` → `waitUntilCompleted` | Remove synchronous upload from the frame: PFX decal buffer in `Upload` heap for each `fId` or `updateAsync`. In the build with a profiler - assert on `update()` private buffer in the frame | Mac, interior ≈ max(GPU 17,9; CPU ≈ 7,5) → −2 ms (−10 %) at 100 %; at 75 % of the same order | Breakdown of CSV by label; code Tempest |
| 3 | Build: [CMakeLists.txt](../../../../Jivat/CMakeLists.txt), [scripts/perf.sh:27](../../../../scripts/perf.sh), [scripts/ryzen-build.sh:4–7](../../../../scripts/ryzen-build.sh) | `RelWithDebInfo`, on Ryzen GCC `-O2 -g1`; no LTO, no PGO, no `-march`; `CMAKE_POSITION_INDEPENDENT_CODE ON` (strap. 15)  `-fPIC` gives static libraries a | ThinLTO + PGO (stage-training `perf.sh`);  GCC — `-fno-semantic-interposition` or PIC for shared purposes only | 5–15 % CPU- Ryzen −0,5…−1,4 ms | Chromium, Python/Fedora, BOLT (below); there's a mechanism in our code |
| 4 | Shadow maps, [renderer.cpp:2306](../../../../Jivat/common/graphics/renderer.cpp), [camera.cpp:504–545](../../../../Jivat/common/camera.cpp) | Both cascades are redrawn each frame. The projection is rotated by the camera yaw (`view.rotate(rotation…)`, p. 545) and not texel-bound | The far cascade #1 - through the frame, with its own matrix. Then a static cache with a world orientation and scrolling like the one in the box Insomniac | GPU Mac −0,5…−1 ms in the market and in the (forest via frame); cache | Top interval #1: 1,77 sms |
| 5 | `WorldObjects::tick`, [worldobjects.cpp:567–700](../../../../Jivat/common/world/worldobjects.cpp) | Every frame ticks everything 728 Simplified NPC (1,28 ms) and 325 Full (0,94 ms) consistently;  `npcArr` ~13 full passes per frame | Tick Simplified in a circle with a budget and accumulated dt;  NPC hot fields (position, policy, level, flags) in the SoA array | Ryzen −0,6…−1 ms | Zones `npc_simplified_tick`/`npc_full_tick`;  `npc-day-parity` as a day of acceptance |
| 6 | `WorldView::preFrameUpdate` neighbours, [worldview.cpp:590–611](../../../../Jivat/common/graphics/worldview.cpp) | Up to `storage_commit` 0,84 ms main stream on Ryzen: CPU particles (`pfxGroup.tick` + `buildSsbo`), wind (`updateInstance` per object from `std::unordered_set`), morphs, light | Wind – function (position, time, parameters) – in the top shader; particles: a problem parallel to logic; `unordered_set` → lens-vector | Ryzen −0,3…−0,6 ms | Breakdown CSV; code |
| 7 | Position core: [pose.cpp:539–590, 861–880](../../../../Jivat/common/graphics/mesh/pose.cpp), [animmath.cpp:9–40](../../../../Jivat/common/graphics/mesh/animmath.cpp), Tempest [matrix.cpp:229–270, 540–555](../../../../Jivat/lib/Tempest/Engine/math/matrix.cpp) | slerp  `acos` + 3 `sin` + 4 division by bone; 4×4 multiplication outside the line, in another's static library; "fast" branch for affinity matrices is dead due to a typo | nlerp, affinity 4×3 in SIMD, branch repair refresh rate for visible long-range (as in UE Animation Budget Allocator), later ACL | Amdal is not enough: the parallel part of the entire ~0,76 ms at Ryzen → −0,2…−0,4 ms | Regression; `anim-lod.md` |
| 8 | Memory allocator | Systemic malloc; in hot cycles there are allocations on NPC per frame | Experience without code: `LD_PRELOAD`/`DYLD_INSERT_LIBRARIES` with mimalloc | 0–3 %, after the 1 point is less | README mimalloc; code |
| 9 | `Workers`, [workers.h/.cpp](../../../../Jivat/common/utils/workers.cpp) | No more than `ceil(N/128)−1` = 8 of employees + main stream; waiting through mutex and condvar; QoS  Mac is not given | QoS user-interactive worker-on Mac; keep NPC on one CCD/CCX on one Ryzen; short-back | ≤0,1–0,3 ms | Secondary sources for QoS and delays Zen 2 |
| 10 | Little things GPU | Sky LUT each frame (fragments of ~0,2 ms on the market); two blank sweeps of shadow maps at night; Bloom — 12 passages (~0,65 ms fragments) | LUT sky once in N frames; sniff out; single-pass downsampler | ≤0,1–0,3 ms | GPU-interval Mac |

Discarded because code or data issues do not show:
- **Parallel command recording, command cache between frames, descriptor updates.** Render GPU-driven: indirect, bindless, cut-off GPU. On Vulkan 69,3 graphical commands per frame (`draw_calls` in the report Ryzen).  `encode_main` Time is in CPU Work before Recording, Not Calls API.
- ** GBuffer vertices and occluders HiZ.** GBuffer: vertices of 0,20–0,24 ms vs. fragments of 1,47–2,38 ms. HiZ: vertices of 0,08–0,09 ms, fragments of 0,22–0,49 ms.
- **O(N²) attentively NPC.** `Attention::tick` limited by the period and radius of the hero ([attention.cpp:108–118](../../../../Jivat/common/world/objects/attention.cpp)).
- **Radix-sorting package.** `DrawCommands::commit` it only sorts when it changes (`cmdDurtyBit`, [drawcommands.cpp](../../../../Jivat/common/graphics/drawcommands.cpp)).
- **Huge pages.** There are no signs of TLB in the data.

### Inferences
- Amdal's order is more important than "accelerating the core of animation". The parallel part of the animation is already cheap (0,76 ms on Ryzen at 8 streams). Neither the SIMD nor ACL frame is noticeably shifted as long as the 3,4 ms sequential tail remains on the main stream.
-  1 and 3 are only partially folded: LTO and PGO accelerate the same tail.
- On Mac, CPU gains are only visible in FPS interiors (2) and where GPU will become shorter CPU.  1, 5, 6 on Mac basically shorten the "attempt" of the frame.
- Item 2 The only one who is on Mac straight-up FPSHe's filming serialization CPU and GPU.

### Gaps
- The distribution of 3,4 ms between `updateMeleeShadow`, `syncLogicalBodyState`, `pinAnimationLodTargets` and the awakening of the streams is not measured: these cycles do not have their own profiler zones. The first step is four tags `FrameProfile::Scope`.
- The culprit of waiting in the interior is set by exception. It is confirmed by one label around `pfxGroup.preFrameUpdate` or Time Profiler with blocked stacks.

## Animation: how skeletons are considered, what can SoA/SIMD/ACL/LOD, who is animated outside the frame

### Takeaway
The position of each NPC is considered completely on CPU: a sample of two keys, slerp per bone  4×4 hierarchy, filters (tilt, foot IK, sight, look), palette in `InstanceStorage`. LOD  NPC frequencies outside frustum are already there (once in a 4 frame), and it has postponed ~533–545 NPC per frame. The main reserve is not in the core of the posture, but in **post-stop-shop 1053 NPC**there O(N²) shadow-finding bodies, allocations and reading of poses just written by other nuclei.

### Cited Findings
- **pipeline.** `WorldObjects::updateAnimation` ([worldobjects.cpp:988](../../../../Jivat/common/world/worldobjects.cpp)):
  1. `pinAnimationLodTargets()` (strap. 1011) — two passes on `npcArr` plus "fighters × N".
  2. `Workers::parallelTasks(npcArr, …)` (strap. 1014) — `Npc::updateAnimation` → `MdlVisual::updateAnimation` → `Pose::update` → `view.setPose`.
  3.  `npc->updateMeleeShadow()` sequential cycle over all NPC (pc. 1043–1056).
  4. `flushShadowBlades()` (1058).
  5. Consistent `resolveMeleeContacts()` (1059–1066).
  6. `interactiveObj.parallelFor` (1069).
  7. Consistent `syncLogicalBodyState()` for all NPC (1080–1081).
- **Position core.** `Pose::updateFrame` ([pose.cpp:539–590](../../../../Jivat/common/graphics/mesh/pose.cpp)) each of the bones of each layer is `mix` → `slerp`. V `slerp` — `std::acos`three `std::sin` and four divisions ([animmath.cpp:9–40](../../../../Jivat/common/graphics/mesh/animmath.cpp)). Then `blend.drive`. `Pose::implMkSkeleton` (pose.cpp:861–880) make-up `tr[parent]*mat` bone-bone.
- **Matrixes Tempest.** `Matrix4x4::operator*` defined outside the line in another static library ([matrix.cpp:540](../../../../Jivat/lib/Tempest/Engine/math/matrix.cpp)). Without LTO, it doesn't fit in.
- **Dead fast branch.**  `NvMultMatf` affinity testing requires `a[2][3]==0.0f` and `a[2][3]==1.0f` ([matrix.cpp:241–248](../../../../Jivat/lib/Tempest/Engine/math/matrix.cpp); same typo in `operator*`, p. 549–553).  3×3 and 4×3 branches are never executed, there is always a full 4×4 plus `memcpy`.
- **Size of data.** `Pose` holds `tr[96]` (Matrix4x4), `base[96]`, `raw[96]` (`AnimationSample`) and flags ([pose.h, finish](../../../../Jivat/common/graphics/mesh/pose.h); `MAX_NUM_SKELETAL_NODES = 96`, [resources.h:74](../../../../Jivat/common/resources.h)).  `Npc` — 7424 byte 7 824 896 byte by 1054 creation by [baseline.md](../../../../reports/engine/2026-11-03-streaming-optimisation/baseline.md). Animated data when downloading - 42,9 MB (ibid., line `animation`).
- **Cost NPC.** 11,3–13,8 µs challenge `updateAnimation`. NPC  60 m (`far2`) — 1006 from 1053, ~11,8 µs ([baseline.md, "Animation NPC: run / fly"](../../../../reports/engine/2026-11-03-streaming-optimisation/baseline.md)).
- **LOD already.** NPC outside frustum and Outside of Shadow Updates Once in `N=4` Frames ([animationlod.h](../../../../Jivat/common/world/animationlod.h)). On Ryzen, this gave `parallel_animation` 5,135 → 4,631 ms at 343 delayed NPC ([anim-lod.md](../../../../reports/engine/2026-11-03-streaming-optimisation/anim-lod.md)). Hence ~1,47 μx wall on deferred NPC at 12 μx work, i.e. ~8 parallel tracks.
- **Fresh Ryzen (data market, 2026-11-07).**
  - `parallel_animation` 4,17 ms, the sum of the NPC 6,15 ms;  508 Updated, 545 NPC Delayed Per Frame.
  - Regression by personnel: `wall = 3,373 + 0,1237·worker_sum` (r = 0,89, forest 3,389 + 0,126, r = 0,90; interior 3,378 + 0,122, r = 0,96). My parsing: `scratchpad/anim2.py` over `perf-20261107T203338Z-34985/*/repeat-1/frameprofile.csv`.
  - Bottom line: ~3,4 ms is independent of the number of animated NPC, parallel to ~0,76 ms.
- **Same thing Mac** (`perf-20261107T201323Z-25682`): `wall = 2,251 + 0,110·worker_sum` (r = 0,56), `2,300 + 0,125·worker_sum` (Forest, r = 0,69).
- **What's inside `updateMeleeShadow`** ([npc.cpp:2378–2400](../../../../Jivat/common/world/objects/npc.cpp)):
  - creates `std::vector<HitZones::Posed> zones` and fills it with `push_back` without `reserve` ([hitzones.cpp:382–389](../../../../Jivat/common/graphics/mesh/hitzones.cpp));
  - creates a second vector `body`;
  - trigger `CollisionWorld::updateShadowBody`. The `std::lock_guard` is taken and searches for the body with a linear `std::find_if` over `impl->shadowBodies` ([collisionworld.cpp:2574–2582](../../../../Jivat/common/physics/collisionworld.cpp)) and then copies the capsule vector;
  - it works with `meleeBladeShadow = true` and `meleePhysicsHits = true` ([gothic.h:65–66](../../../../Jivat/common/gothic.h)) enabled by default, and `Npc::tick` resets each frame `meleeShadowSuspended = false` ([npc.cpp:6943](../../../../Jivat/common/world/objects/npc.cpp)). So the cycle goes on all living things NPCincluding 545 postponed: their posture is outdated, and the body is still recalculated.
- **Who reads shadow bodies.** Only the step of the blades `stepShadowBlades`, and only when the blade is active ([collisionworld.cpp:2708–2709, 2851](../../../../Jivat/common/physics/collisionworld.cpp): early exit on the road `hasShadowBlades`).
- **Logical body.** `NpcLogicalState::sync` for each NPC ([npclogicalstate.cpp:359–](../../../../Jivat/common/world/npclogicalstate.cpp)) there are layers, `std::map<std::string,float> speeds` and `externalBody`.
- **Invisible NPC.** They still go through `view.visible()` in parallel passage, through consecutive `updateMeleeShadow`/`syncLogicalBodyState`, and every 4 frame is a complete update. Passing long-distance is only in screenless mode `JIVAT_ANIM_SKIP_FAR` (worldobjects.cpp:998–1002).
- **Receptions from other engines.** UE Animation Budget Allocator keeps the budget in milliseconds (by default 1,0 ms). It reduces the frequency of tics of skeletons and, optionally, interpolates between updates;  5 frequency means updating once in 5 frames ([Epic](https://dev.epicgames.com/documentation/en-us/unreal-engine/animation-budget-allocator-in-unreal-engine)).
- **ACL.** The goal of the project is to quickly unpack all the supported iron, and in exchange for memory, it is not sacrificed. In v1.0, the unpacking speed was higher, lower, then on par with the comparison engine ([ACL 1.0](https://nfrechette.github.io/2018/07/21/acl_v1.0.0)). The author separately analyzes that the removal of keys for the sake of linear interpolation makes unpacking dependent on the playback speed ([Pitfalls of linear sample reduction, part 2](https://nfrechette.github.io/2019/07/25/pitfalls_linear_reduction_part2)).

### Inferences
- **O(N²).** The bodies in `shadowBodies` are in the order of the first insertion, which coincides with the order of the `npcArr`. Then the search for i NPC goes through ~i elements: ~554 thousand comparisons per frame on ~67 KB (Element `ShadowBody` ≈ 64 byte: pointer, vector, `JPH::AABox` with alignment 16). On Zen 2 L1D 32 KB such an array does not fit - estimated 0,2–0,5 ms on one core. Plus 5–6 allolocations and releases on NPC (growth 1→2→4→8→16 at ~15 capsules) mutex copying.
- **Coherence.** The main stream in the successive cycles reads `skInst->transform()` (up to 96 × 64 byte) and NPC fields that have just recorded 8 workers, some of them on other CCX. Each line of cache is inter-core transmission ~25 ns inside CCX and 70–90 ns between CCX  Zen 2 (memory section below). It's also an argument to count body capsules in the same worker who thought the pose was.
- **Expected gain of the item 1** — three-part:
  - body capsules and logical body in parallel passage: they depend only on their own NPC; make the auditor's account stream;
  - `O(1)` slot instead of `find_if`: `Npc` stores its `ShadowBody` index, deleting through swap-and-pop;
  - the body is only within the blade radius: `pinAnimationLodTargets` is already collecting `fighters`, worldobjects.cpp:953–979.

  Realistically −1,5…−3 ms per Ryzen. Risk - order of side effects: removing the blade window can cause damage scripts (commentary worldobjects.cpp:1040–1042). The part with the blades remains consistent, only the part with the bodies becomes parallel.
- **Position core.** Below are my estimates of the number of transactions, not my measurements.
  - nlerp  slerp between adjacent keys: neighboring keys are close, the error is small, and `acos` and `sin` go away. On the bone ~80–150 bars → ~20.
  -  4×3 Affinity Hierarchy in NEON/AVX2 instead of External 4×4 plus `memcpy`: ~3–4× by a step hierarchy.
  - Together, this will remove, in my estimation, 25–40 % of 12 µs. But the regression parallel part of the entire 0,76 ms wall, hence −0,2…−0,3 ms. ACL it will reduce memory traffic (42,9 MB raw `AnimationSample` by 28 bytes), but its price is a new database format. It's a step after a point 1.
- **LOD distant.**  `far2` ~244 per frame (69 + 175 on market meters Ryzen). Updating once in 2–4 frame gives −2…−2,7 ms of the sum of streams  −0,25…−0,35 ms wall with 8 tracks. Take by clip (project rule for movement).
- **SoA whole-posture** (bone-oriented arrays for all NPC) – large rearrangement for the parallel portion in 0,76 ms. It's not paying off now.

### Gaps
- The proportion of each successive cycle is not measured (no zones).
- The number of capsules `HitZones` in humans and monsters is not counted: it is found out during the execution of the capsules `setSkeleton`.
- Published absolute ACL numbers for skeletons on ~60 bones (μx per pose) I did not find in the original source. The search summary mentioned "unpacking in the 1,6× faster on the desktop in Fortnite"But I didn't find it on my blog page -- don't use it without checking.

## The logic of world: tick NPCperception, "who's next," O(N²), budget staffed

### Takeaway
The logic is already divided into simulation (Full/Simplified) and policy levels (`AiNormal`/`AiFar`/`AiFar2`). Perception is processed only in NPC in 30 m from the hero. Spatial index for NPC no: "Who's next" - linear bypass `npcArr`However, frequent users are either limited in time or work with the `npcNear`. The most notable price is the consecutive 1053 NPC (~2,2 ms per unit Ryzen). It is reduced by the frequency of long-range ticks and hot NPC fields in a dense array.

### Cited Findings
- **Where's the time.** Ryzen, market: `world_logic` 2,89 ms  `npc_simplified_tick` 1,28 ms (728 NPC, ~1,76 μx on NPC) and `npc_full_tick` 0,94 ms (325 NPC, ~2,9 µs);  ~0,67 ms residue – objects, mobsi, triggers, effects, perception. `physics` 0,49 ms, `prepare` 0,29 ms (report `perf-20261107T203338Z-34985/report.md`;  NPC by level - counters `npc_full`/`npc_simplified`).
- **Tick cycle.** `WorldObjects::tick` trigger `npc.tick(d)` all NPC in a row, on the main stream ([worldobjects.cpp:567–651](../../../../Jivat/common/world/worldobjects.cpp)). Then a separate pass assigns a distance policy: 30 m → `AiNormal`, 60 m → `AiFar`, then `AiFar2` (page. 702–726). Perception - only in `npcNear` and `percNextTime` (p. 730–744).
- **`Npc::tick`** ([npc.cpp:6924–](../../../../Jivat/common/world/objects/npc.cpp)) each NPC it's got a dozen subticks `tickBodyImpact`, `tickFoodPool`, `tickMeleeParry`, `tickMeleeStamina`, `tickMeleeBarge`, `tickMeleeCharge`, `tickMeleeRiposte`, `tickMeleeAiSpecial`, `tickAnimationTags`, face and mouth. These are the member functions outside the line in the file on 12 405 lines.
- **Searching for neighbors.** `WorldObjects::detectNpc` —  `npcArr` linear pass with `std::function` call for each found ([worldobjects.cpp:1180–1188](../../../../Jivat/common/world/worldobjects.cpp)). The `SpaceIndex` spatial index is only for `Interactive` and `Item` ([worldobjects.h:243–244](../../../../Jivat/common/world/worldobjects.h)). Call `detectNpc` scripts (`gamescript.cpp:1877, 1902, 2578`), `AI_SetNpcsToState` (npc.cpp:7612), spell fields (world.cpp:1505, 1606), `npc.cpp:9593` and `Attention`.
- **`Attention::tick`** it is released earlier on `nextCheck` and in the range of the hero ([attention.cpp:108–118](../../../../Jivat/common/world/objects/attention.cpp)). O(N²) every frame is not there.
- **Full passes on `npcArr` per frame:** `updateSimTiers`, `refreshMeleeFighter`, tick, Politics, `prepareRagdolls`, `syncRagdolls`, two passes in `pinAnimationLodTargets`, parallel animation, `updateMeleeShadow`, `resolveMeleeContacts`, `syncLogicalBodyState`, Dogon animation – all ~13 ([worldobjects.cpp](../../../../Jivat/common/world/worldobjects.cpp), [world.cpp:1189–1203](../../../../Jivat/common/world/world.cpp)). `npcArr` — `std::vector<std::unique_ptr<Npc>>`, facility 7424 byte.
- **The price of an "empty" passage.** `prepare` (`prepareRagdoll` + `prepareLivingBody`;  728 Simplified both go straight to `usesSimplifiedMovement()`, [npc.cpp:1778–1780, 3013–3017](../../../../Jivat/common/world/objects/npc.cpp)) is 0,29 ms on 1053 NPC — ~0,27 μs per NPC.
- **Alien experience.** The streaming study lists long-distance NPC others Oblivion - four levels of processing Kingdom Come 2 - AI-LOD (both in annotations) ([streaming README](../../../../reports/engine/2026-11-03-streaming-optimisation/README.md)). UE Animation Budget Allocator — the same idea of budget for animation ([Epic](https://dev.epicgames.com/documentation/en-us/unreal-engine/animation-budget-allocator-in-unreal-engine)).

### Inferences
- **Tick on budget.** Simplified NPC tick in a circle: ~1/2 or 1/4 per frame, the rest accumulate `dt`. Budget in MT (for example, 400 μs on Simplified) with the order "long since ticked – first". Savings on Ryzen −0,6…−1,0 ms. Risk: Logic Dependence on `dt` (Expectations, Routes, Scripts). Acceptance – `npc-day-parity` day with tolerances; for LOD animation, this has already happened.
- **Hot and cold fields.** Dense array `struct NpcHot { Vec3 pos; uint8_t policy, tier, weaponState, flags; }` in order `npcArr`, updated in tick. Dayet:
  - policies, levels and fighters selection passes as a flow of multiple KBs instead of 1053 misses into 7,4 KB facilities;
  - `detectNpc` on this array without any name. And with a uniform grid on 64-meter pieces, which is already in streaming (`ChunkId::fromPosition`), – also with a search of only neighboring cells.

   −0,2…−0,5 ms at ~0,1–0,3 ms. Lower border – if the "empty" passage is cheaper than `prepare`.
- **It is impossible to parallel the `Npc::tick` itself:**  VM Daedalus script and mutations of the world are single-threaded. This is not the way I'm offering.
- **LTO and PGO.** External short subtices in one TU (`tickMeleeParry` and the like) and `owner.tickCount()` calls through off-line `World::tickCount()` ([world.cpp:1205](../../../../Jivat/common/world/world.cpp); 211  npc.cpp) calls are the branching logic where PGO (hot and cold block layout) and LTO (embedding via TU) give the most.

### Gaps
- How many times a frame is called `detectNpc` and with what radius is not measured. The net gain is therefore unknown. I need a meter `FrameProfile::Amount`.
- How sensitive Simplified logic is to `dt` in a circle will be decided only by the reconciliation of the day.

## Recording rendering commands, calls, descriptors, allocations, Metal cost per call and waits in `encode_main`

### Takeaway
Recording commands cheap: render GPU-driven, on Vulkan ~69 graphical commands per frame.  `encode_main` time on Ryzen (1,37 ms) – CPU work before writing: particles, wind, morphs, light, `InstanceStorage`. "Unexplained Waiting" in the interior on Mac – synchronized waiting for GPU inside the window `preFrameUpdate…prepareGlobals`.  Tempest Metal code says the only way to expect this is `MtBuffer::update()` for a private buffer. In this window, each frame is updated only by the decal buffer PFX.

### Cited Findings
- **Order of frame.** `Renderer::draw` ([renderer.cpp:843–1039](../../../../Jivat/common/graphics/renderer.cpp)): `waitCompiler`, `updateLights` (869), camera TAA, `prepareUniforms`, `wview.preFrameUpdate` (901), `wview.prepareGlobals` (902). Next visibility → HiZ → GBuffer → SSAO → shadows → lighting → water, clear, post.
- **`WorldView::preFrameUpdate`** ([worldview.cpp:590–611](../../../../Jivat/common/graphics/worldview.cpp)): `pfxGroup.tick`, `gLights.tick`, `sGlobal.commitUbo` (607), `pfxGroup.preFrameUpdate` (609), `visuals.preFrameUpdate` (610: wind and morph). `prepareGlobals` → `instanceMem.commit` (zone `storage_commit`).
- **Breakdown of CSV Ryzen, market** (3237 from the beginning of `encode`): `encode_main` with 0,044, `storage_commit` 0,886–1,100, `encode_shadows` 1,377, `submit` 1,645. From start to `storage_commit` — 0,84 ms (`scratchpad/seg.py`).
- **Breakdown of CSV Mac, interior** (1605) `storage_commit` begins with 12,52 ms (p5 10,75; p50 12,51; p95 14,11), `fence_poll` = 0,000 ms. For comparison: 0,59 ms market (`fence_poll` 8,1 ms), 0,55 forest, night harbor 0,63 (`perf-20261107T092943Z-22807`). GPU  17,92 ms "interior," CPU 19,93 ms attempt frame interval 31,96 s / 1601 = 19,96 ms.
- **Ryzen, interior:** `encode_main` 1,41 ms street-like. The only thing waiting is Metal.
- **The way with waiting in Tempest Metal.** `MtBuffer::update`  `StorageModePrivate` calls for `dev->uploadBuffer(…, true)` ([mtbuffer.cpp:58–64](../../../../Jivat/lib/Tempest/Engine/gapi/metal/mtbuffer.cpp)). `uploadBuffer` takes the new command buffer **same-ranking** (`queue->commandBuffer()`),  blit commititis and `wait` causes `cmd->waitUntilCompleted()` (pc. 74–99). `updateAsync` it won't (wait. 66–72). On Vulkan `VBuffer::update` for non-display memory sends a copy asynchronously, without waiting ([vbuffer.cpp:34–](../../../../Jivat/lib/Tempest/Engine/gapi/vulkan/vbuffer.cpp)).
- **Candidate.** `PfxBucket::preFrameUpdate` creates a decal buffer in the `Device` heap and at `forceUpdate[fId]` causes `ssbo.update(pfxCpu)` ([pfxbucket.cpp:864–889](../../../../Jivat/common/graphics/pfx/pfxbucket.cpp)). For particles, not decals, the buffer in `Upload`, and `update` is just `memcpy`. `forceUpdate` put on `allocEmitter`/`freeEmitter`/`allocBlock` and `invalidateDecal` (pfxbucket.cpp:147–156, 205–245),  `invalidateDecal` causes `PfxEmitter::setPosition` at any decal emitter shift ([pfxemitter.cpp:101–125](../../../../Jivat/common/world/objects/pfxemitter.cpp), call to page. 124). `setObjMatrix` → `setPosition` it comes from `ObjVisual::setObjMatrix` (`M_Pfx`, [objvisual.cpp:395–426](../../../../Jivat/common/graphics/objvisual.cpp)), `Interactive::moveEvent`, `FirePlace::moveEvent` and others.
- **The rest of the window can't wait:** UBO and patches of light -- `Upload` heap, `memcpy` ([lightgroup.cpp:446–480](../../../../Jivat/common/graphics/lightgroup.cpp); `Device::ubo` → `BufferHeap::Upload`, [device.h:102–104](../../../../Jivat/lib/Tempest/Engine/graphics/device.h)).
- **Figures by API.** Vulkan, market: `draw_calls` 69,3 per frame. Palettes: 866 calls and 1,74 MB per frame, of which 366 calls (0,74 MB) - unchanged (`memcmp` cuts off).  `InstanceStorage` — 1,42 MB in 6319 blocks per frame, `storage_pack` 0,21 ms ([instancestorage.cpp:149–237](../../../../Jivat/common/graphics/instancestorage.cpp)).
- **Wind.** `VisualObjects::preFrameUpdateWind` each frame bypasses `std::unordered_set<size_t> objectsWind` and causes a call for each object `updateInstance` ([visualobjects.cpp:917–925](../../../../Jivat/common/graphics/visualobjects.cpp); [visualobjects.h:210](../../../../Jivat/common/graphics/visualobjects.h)). Matrix – function (position, `tickCount`, period, mode, force, scale): `WorldWind::shaderMatrix`. The same function is used in tissue ([clothvisual.cpp](../../../../Jivat/common/graphics/clothvisual.cpp)). In the previous analysis of VSM, `updateInstance` is called ≈4800 times per frame, `commitVsmChanges` cost 0,48–0,64 ms ([why-slower.md](../../../../reports/render-features/2026-11-04-vsm-cache/why-slower.md)).
- **Metal challenge.** `MtCommandBuffer::implSetUniforms` passes the layout of the pipeline and for bindless-arrays causes `useResources` ([mtcommandbuffer.cpp:470–540](../../../../Jivat/lib/Tempest/Engine/gapi/metal/mtcommandbuffer.cpp)). `MtCommandBuffer::barrier` hollow. Command buffer — with `setRetainedReferences(false)` (. 230–235).
- **Present on Metal.** Each frame is a separate command buffer with a blit of the entire frame from its texture in the frame drawable ([mtswapchain.mm:163–213](../../../../Jivat/lib/Tempest/Engine/gapi/metal/mtswapchain.mm)). This is what the magazine calls " MetalFX output straight to drawable without a copy.".

### Inferences
- **Waiting mechanism in the interior.** Record window ≈ GPU-frame (17,9 ms) - tick and animation (~6,1 ms) = 11,8 ms a measured 12,5 ms. So the wait ends when GPU has finished the previous frame: this is how `waitUntilCompleted` behaves on command buffer, put at the end of the same queue. After that, GPU idle while CPU writes the rest of the frame (~1,2 ms) and sends it. Hence the 20 ms interval at GPU 17,9 ms.
- **After the repair** interval ≈ max(GPU, CPU without expectation ≈ 7,5–8 ms) ≈ GPU → −2 ms (−10 %) at 100 %.  75 % by Interior Magazine 56 FPS; there's a gain of the same order.
- **Fixing:**
  - decal-buffer `Upload` each `fId` — `item[fId]` they are separated in flight, and after waiting `fence[cmdId]` GPU he doesn't read; or `updateAsync`;
  - general rule: in the frame do not call `update()` private buffers. In the build with a profiler – counter or assert in `MtDevice::uploadBuffer(wait=true)` offload.
- **Write commands in parallel or cache them do not need to:** 69 team. Reserve – transfer CPU work before recording from the main stream:
  - **Wind on GPU:** the top shader considers the same function from position, time and parameters; sideways CPU every frame leaves thousands `updateInstance` and their share in the patch on 1,42 MB.
  - **Particles are a task:** `pfxGroup.tick` + `buildSsbo` parallel `world_logic`; the position of the observer of the previous frame for LOD particles is permissible.
  - **Wind bypass:** `unordered_set` → dense `std::vector` remove swap-and-pop. Node bypass ~5 thousand elements – thousands of cache misses.

  Total −0,3…−0,6 ms main stream on Ryzen.
- **A more distant thought is the "pipeline game stream / render stream":**  N is parallel to the tick N+1. This would remove ~1,6 ms `encode` from the critical Ryzen pathway, but requires double state buffering `VisualObjects`. A lot of work, only after the points 1–3.

### Gaps
- Which emitter of decals in the `perf-interior` scene shifts each frame (candle, mobsi, attachment NPC), from the code is not visible. Need a tag around `pfxGroup.preFrameUpdate` or Time Profiler. If the wait is not there, the other candidates in the window – `pfxGroup.tick`, `visuals.preFrameUpdate`, `gLights` – have no synchronous expectations in the code. Then look for an implicit driver wait.
- How much the wind and particles cost separately is unknown: inside `encode_main` they have no zones.

## Build: LTO, PGO, BOLT, `-march`, unity, mimalloc, `-fno-semantic-interposition`

### Takeaway
The repository does not have LTO, PGO, BOLT, `-march`, or a third-party allocator. Mac  Ryzen is assembled as `RelWithDebInfo` (`-O2`), Windows release — MSVC `Release`. There are specific reasons why LTO and PGO will help: hot math lies in a separate static Tempest library, getter calls go through TU, the logic of NPC branched. Published PGO wins from large C++ projects – up to 15 %. I didn't find any primary number engines for game engines.

### Cited Findings
- **Flags.**
  - `CMAKE_POSITION_INDEPENDENT_CODE ON` ([CMakeLists.txt:15](../../../../Jivat/CMakeLists.txt)); `-Wall -Wconversion -Wno-strict-aliasing -Werror` (strap. 43).
  - Jolt: `JIVAT_JOLT_X86 "portable"` by default, (p. 216), `CROSS_PLATFORM_DETERMINISTIC ON` (227), his `INTERPROCEDURAL_OPTIMIZATION OFF` (229), `-ffp-contract=off` (264).
  - Test setup: `-DCMAKE_BUILD_TYPE=RelWithDebInfo` ([perf.sh:27](../../../../scripts/perf.sh)).
  - Ryzen: `-O2 -g1 -DNDEBUG`; `-O3` therein gives falsehood `-Werror=stringop-overflow` ([ryzen-build.sh:2–7](../../../../scripts/ryzen-build.sh); [docs/compute.md:11](../../../../docs/compute.md)).
  - Mac and Linux: `scripts/build-engine.sh` by default `RelWithDebInfo` (pc. 14). Windows-release: `BUILD_TYPE: Release` ([windows-release.yml:28](../../../../.github/workflows/windows-release.yml)).
  - Search by `-flto`, `INTERPROCEDURAL`, `-fprofile`, `march`, `mimalloc` in CMake and scripts gave nothing but turned off `INTERPROCEDURAL_OPTIMIZATION`  Jolt.
- **Where LTO will give embedding.**
  - `Matrix4x4::operator*`, `project` and `mul` - outside the line in `lib/Tempest/Engine/math/matrix.cpp` (p. 467, 497–505, 540); are called upon on every bone in `Pose::implMkSkeleton` and for each capsule in `HitZones::posed`.
  - `slerp`, `mix`, `mkMatrix` —  `animmath.cpp`, and are called from `pose.cpp` and `animblend`.
  - `World::tickCount()` line-out ([world.cpp:1205](../../../../Jivat/common/world/world.cpp));  `npc.cpp` 211 calls `owner.tickCount()`/`world().tickCount()`.
- **PGO, stranger.** Chrome  Windows with PGO MSVC is "faster than 15 " %  53 (64 bit) and 54 (32 bit) ([Chromium Blog, 2016-10](https://blog.chromium.org/2016/10)). Retelling the same post: new tab −14,8 %, launch −16,8 %, load pages −5,9 % ([Gigazine](https://gigazine.net/gsc_news/en/20161101-chrome-windows-faster-pgo)).
- **PGO document LLVM:** the application of PGO to Clang and LLVM, users say, reduces the total compilation time of the data 20 % ([LLVM: How to build with PGO](https://llvm.org/docs/HowToBuildWithPGO.html)).
- **BOLT.**
  - According to Phoronix,  CGO 2019 reports ~7 % over FDO and LTO for data center applications Facebook and up to ~20 % in some cases ([Phoronix](https://www.phoronix.com/news/BOLT-Nearing-LLVM-Monorepo); [article BOLT](https://research.facebook.com/file/534990324471927/BOLT-A-Practical-Binary-Optimizer-for-Data-Centers-and-Beyond.pdf)).
  -  LLVM: BOLT documentation on top of Clang assembled with PGO and LTO reduced build to ~12 % ([OptimizingClang.md](https://llvm.googlesource.com/llvm-project.git/+show/refs/heads/main/bolt/docs/OptimizingClang.md)).
- **`-fno-semantic-interposition`.** Python  Fedora assembled with this flag is faster by 5–27 % depending on the load. Price – you cannot replace the libpython symbols with a `LD_PRELOAD` ([Fedora Change](https://fedoraproject.org/wiki/Changes/PythonNoSemanticInterpositionSpeedup)). Independent measurement of Arch by pyperformance — ~20 % ([Arch FS#65151](https://bugs.archlinux.org/task/65151)).
- **mimalloc.**
  - Connected without recompilation `LD_PRELOAD=/usr/lib/libmimalloc.so` on Linux, `DYLD_INSERT_LIBRARIES=…/libmimalloc.dylib` on macOS;  macOS is subject to security restrictions.
  - Project states: at Lean +13 % load to tcmalloc, at sh6bench more than 2,5× faster jemalloc. Measurement 2021 yearly 16-nuclear AMD 5950Xwith the reservation that other loads may differ ([mimalloc](https://github.com/microsoft/mimalloc)).
- **Allocations to frame in hot cycles:** `updateMeleeShadow` (two vectors on NPC, npc.cpp:2384–2389), `Pose::combatLayers` returns `std::vector` (from `syncMeleeShadowSwing`, npc.cpp:2235), `LightGroup::prepareGlobals` – two vectors per frame (lightgroup.cpp:418–419).

### Inferences
- **`-fPIC` on GCC.**  `Jivat` Static Library with `-fPIC` (as CMake understands `POSITION_INDEPENDENT_CODE` for libraries)  GCC makes the external functions of one TU substitutable. It does not build or optimize inter-procedural challenges such as `Npc::tick` → `Npc::tickMeleeParry`. The same mechanism as in Fedora. The executable file is static, we do not need a replacement.  `-fno-semantic-interposition` for GCC or PIC for `SHARED` targets only. Winning unknown, 0–5 %, verification - one flag. On Mac (Mach-O, Apple clang) this does not work.
- **PGO + ThinLTO** — the cheapest "free" item for CPU frame. Training run is ready: `perf.sh` (market, forest, interior, combat) and screenless day. Mack: Apple clang `-fprofile-instr-generate` → `llvm-profdata merge` → `-fprofile-instr-use`, along with `-flto=thin`. Ryzen: GCC `-flto=auto -fprofile-generate/-use` or clang. Windows: MSVC `/GL /LTCG` plus PGO.  5–15 % CPU frame, Ryzen −0,5…−1,4 ms.
- **The risks of assembly:**
  - `-Werror`  GCC LTO can give new warnings when layout;
  - PGO-profile becomes obsolete with code: CI requires a step "push test bench, collect with profile" or a profile that is updated once a week;
  - the determinism of physics is not affected: Jolt has its own flags and `CROSS_PLATFORM_DETERMINISTIC`. But you can't have `-ffast-math`.
- **BOLT** it only makes sense after PGO+LTO  Linux; ~5–7 % falsely;  Mach-O is not applicable to.
- **`-march`/`x86-64-v3`.** Only for your own collections, and Ryzen. The distributed assembly must remain portable: for it - multiversions of functions, and only for the core of the pose.
- **Unity-build** — cheap replacement of the LTO part by embedding inside the module, but smaller. Only if LTO is in the position of `-Werror`.
- **mimalloc** — experience without code, half an hour. Expectation modest (0–3 %): according to the code of allocations in the frame of about several thousand, and most of them are removed by the item 1.

### Gaps
- I did not find the primary published PGO and LTO measurements for game engines (UE, Godot, Jivat). Other people's numerals - browser, interpreter, compiler.
- Which `-mcpu` Apple clang chooses as default for arm64 macOS, I didn't check.
- Will it GCC `-O2` with `-fPIC` hot-dock `Npc::tick`without reading the assembler is not established. Check through `-fopt-info-inline-missed` on `npc.cpp`.

## Cache and memory: layout of structures, prefetch, huge pages, threads on P/E cores and M1  CCX Ryzen

### Takeaway
The main memory problem is the passages of the main 1053 flow through `Npc` objects over 7,4 KB immediately after workers on other cores recorded their poses. It is treated by locality: work on NPC to do where his posture is still in the cache, and keep hot fields in a dense array. Fixing streams to macOS is impossible, on Mac the lever — QoS.  Ryzen has a delay between CCX three times higher than inside.

### Cited Findings
- **Sizes:** `Npc` — 7424 byte, 1053 NPC ≈ 7,8 MB ([baseline.md](../../../../reports/engine/2026-11-03-streaming-optimisation/baseline.md));  `Pose` – arrays on 96 bones (`tr` by 64 byte, `base`, `raw`) ([pose.h](../../../../Jivat/common/graphics/mesh/pose.h); [resources.h:74](../../../../Jivat/common/resources.h)).
- **Pool of flows.** `Workers`: `MAX_THREADS = 16`, `taskPerThread = 128`, `taskPerStep = 16` ([workers.h](../../../../Jivat/common/utils/workers.h), [workers.cpp:78–79](../../../../Jivat/common/utils/workers.cpp)).
  -  `npcArr` of 1053 elements number of tasks `ceil(1053/128)−1 = 8`; main stream.
  - Awakening – `notify_all` on condvar, waiting — `workDone.wait` (workers.cpp:196–235).
  - Streams - `std::thread`, without QoS and without core binding.
  - Regression gives ~8 effective tracks on Ryzen (tilt 0,124) and 8–9 on Mac.
- **False separation**  `progressIt`, `taskDone`, `workTbd` are all in the same object (workers.h), but for one hand ~66 portions.
- **Ryzen 3950X:** four CCX over 4 cores on two chiplets. Latency of ~25 core ns inside CCX and ~70–90 ns between CCX ([Mynavi](https://news.mynavi.jp/article/20190808-874103/6); [Igor's Lab, 3900X: ~70 between CCX](https://igorslab.de/en/amd-ryzen-3900x-and-3700x-in-test-igorslab/5); [UNIKO's Hardware, 3950X](https://unikoshardware.com/2020/02/cpu-ryzen-9-3950x-best-review-english.html)). Sources diverge in detail; primary measurement AnandTech for 3950X I didn't open it.
- **macOS.** Direct fixation of threads on Apple Silicon kernel does not support; the type of nucleus is affected by QoS (`pthread_set_qos_class_self_np`) ([gdt-cpus, source](https://docs.rs/crate/gdt-cpus/latest/source/src/platform/macos/affinity.rs)).  QoS background (9) streams only work on E cores. S QoS 17–33 - preferably on P- kernels, but with busy P- The cores can go on E ([Eclectic Light: QoS](https://eclecticlight.co/2025/05/09/what-is-quality-of-service-and-how-does-it-matter/); [Eclectic Light: multithreading](https://eclecticlight.co/2024/06/20/making-apple-silicon-faster-2-multithreading/)). Secondary sources  Apple "Tuning your code's performance for Apple silicon"cannot be downloaded.
- **In the interior on Mac** free CPU is still a lot: "try" without waiting for ~7,5 ms at GPU 17,9 ms (CSV above).

### Inferences
- **Locality is more important than fixing.** Post-pass with capsules and a logical body in the same worker who considered the pose removes inter-core transmissions of the lines of poses (up to 96 × 64 bytes per posture NPC). On Ryzen, each such transmission between CCX is ~70–90 ns vs. ~25 ns inside.
- **Put the 8 of animation workers on one CCD** (2 CCX) — cheap Ryzen experience through `pthread_setaffinity_np`. Benefits are not proven, and `gq` already limits the CPU application set. Low priority.
- **QoS on Mac.** Clearly ask `QOS_CLASS_USER_INTERACTIVE` workers as the main stream – protection from the "tail" on the E core, when a portion of 16 NPC (~200 μs) falls on the slow core.  Mac (r = 0,56–0,69) regression effect is small or hidden by noise. First, pledge `qos_class_self()` employees.
- **Prefetch.** The obvious `__builtin_prefetch` of the next `Npc` in sequential passes is a cheap trick "from Olympiad programming", if the 1 point for some reason is impossible. In the pointer pass (`unique_ptr`), objects are independent, and the level of memory parallelism is already there. I don't expect much.
- **Huge pages.** There are no signs of emphasis in TLB. On macOS, the application does not have any control over them;  Linux THP for an animation data pool (42,9 MB) is possible, but without measurement I do not suggest.

### Gaps
- What QoS workers are on Mac now and how the OS distributes them over 8P + 2E is not measured.
- There are no cache miss counters for consecutive passes (perf c2c on Ryzen). It would confirm the proportion of coherent traffic.

## Other GPU passes off the price list: GBuffer, shadows, HiZ, Sky LUT, Bloom, TAA; static shadow cache

### Takeaway
After SSAO and fog, the largest undeducted GPU item on Mac is shadow maps top-stage far-cascade #1 1,77 the market, both cascades in the forest 1,2–1,4 scatter. There is no shadow cache, and in its current form it is impossible: the projection spins with the camera. Cheap step - update the long-range cascade through the frame. Real cache requires world orientation and texel binding. GBuffer, HiZ, Sky LUT and Bloom is small.

### Cited Findings
- **GPU-interval Metal**, `perf-20261107T201323Z-25682`, frame average, ms; intervals of stages of vertices and fragments, overlap and do not add up - so requires [docs/performance.md](../../../../docs/performance.md):

  | Passage | Market: Tops/Fragments | Forest: peaks/fragments | Interior |
  |---|---|---|---|
  | ShadowMap #1 | 1,77 / 0,55 | 0,87 / 1,23 | at night without drawings (two empty cleanings) |
  | ShadowMap #0 | 0,32 / 0,33 | 0,21 / 1,44 | — |
  | GBuffer | 0,24 / 1,47 | 0,20 / 2,38 | 0,08 / 1,10 |
  | HiZ-occluders | 0,08 / 0,22 | 0,09 / 0,49 | 0,05 / 0,10 |
  | Sky LUT (2 passageway) | — / 0,21 | — / 0,21 | — / 0,14 |
  | Bloom (12 passageways) | — / 0,65 | — / 0,63 | — / 0,65 |
  | TAA / TAA-sharpen | 1,61 / 0,63 | 1,60 / 0,62 | 1,57 / 0,64 |
  | Lighting (sun, environment, lamps, sky) | 0,07 / 2,70 | 0,04 / 1,82 | 0,09 / 3,40 |

  Discussion: `scratchpad/gpu.py`. In this assembly `TAA-sharpen` separate: merging into #984 came in `be62e3af`.
- **Shadow maps.** `Renderer::drawShadowMap` each frame cleans and draws both cascades ([renderer.cpp:2306–2316](../../../../Jivat/common/graphics/renderer.cpp)): 2048² (`shadowResolution`, [renderer.h:138](../../../../Jivat/common/graphics/renderer.h)), `ShadowLayers = 2` ([resources.h:71](../../../../Jivat/common/resources.h)). Below the horizon (`dir().y <= minShadowY`) the frame still opens and clears both cards: in the interior, these are encoders 6 and 7 without renderings.
- **Shadow projection.** `Camera::mkViewShadow`: center - the target of the camera, the base is rotated by the camera yaw (`view.rotate(rotation, 0, 1, 0)`, [camera.cpp:545](../../../../Jivat/common/camera.cpp)), without being tied to the grid of teksels. cascade #0 width ≥1024 see cascade #1 — 5120 centimeter 25 600 cm (camera.cpp:525–536). texel #1 ≈ 2,5 cm.
- **How others cache.**
  - Insomniac: the CSM cache is scrolled along with the smoothly moving camera, only the opening edges are redrawn, then a non-static geometry is drawn over "the" copy. An object that has not moved a given time, such as 5 s a fixed time, is considered static. ([Acton, SIGGRAPH 2012](https://advances.realtimerendering.com/s2012/insomniac/Acton-CSM_Scrolling(Siggraph2012).pdf)).
  - Flax: static geometry is drawn in advance in an intermediate map, the cache is copied, only dynamic objects are drawn on top of it ([Flax docs](https://docs.flaxengine.com/manual/graphics/lighting/shadows.html)).
  - CryEngine: cached cascades refocus when the camera approaches the boundary. Dynamic objects are not updated without a separate option ([CryEngine: Cached Shadows](https://www.cryengine.com/docs/static/engines/cryengine-3/categories/1114113/pages/21267738)).
  - In UE, the cascade cache is scrolled to the overlap threshold, then redrawn entirely ([forum UE](https://forums.unrealengine.com/t/csm-caching-and-objects-culling-questions/2684008)).
  - Updating the cascade through the frame in the found sources is not directly described.
- **In the magazine** "the cache of static shadows is in "Milk" ([docs/performance.md, "Next steps,"p. 5](../../../../docs/performance.md)).  VSM cache for lamps has already been tried: on Ryzen it became more expensive due to mutex in the market `updateInstance` ([why-slower.md](../../../../reports/render-features/2026-11-04-vsm-cache/why-slower.md)).

### Inferences
- **cascade #1 frame.** Store the matrix with which it is drawn and give it to the shader in `uboGlobal.viewShadow[1]` until the next update. Then the old card is read with its own matrix and there is no break; shadows of moving objects in the far cascade lag behind by frame. Expected −0,5…−1 ms GPU on Mac market and forest (half stages #1). Reception by camera turn clip and running NPC. This is the shortest way to save on shadows.
- **Static cache** first requires a rearrangement of the projection: the basis of the world (not by the traversing of the camera) and the binding of the center to the teksels. Otherwise, any camera turn will invalidate the cache. Then:
  - static is drawn into cache when the center shifts to N texels (scrolling in copy) or when the sun turns more than a threshold;
  - each frame is a copy of the cache and rendering only the dynamics: NPC, mobile vob's, fabric.

  The sun in Gothic moves continuously, so the cache is refreshed by the angle of the sun. My estimate on geometry: at 0,06° / s shift shadow 10-meter object ~1 cm / s - for the 2,5 texel see this update once in 1–2 s It's not tested in our time.
- **Night cleanings.** If the sun is below the horizon, clear the map once, not every frame: two encoders in the interior. Small 2048² D32 — 16 MB of card records.
- **Sky LUT** (~0,2 ms outside) depends on the sun and time. Recalculation of times in N frames or when the sun shifts more than a threshold is a small but sure win.
- **Bloom** already 0,65 ms fragments on 12 passes; single-pass downsampler (FidelityFX SPD approach) will save a constant portion of passes, of the order of 0,05–0,1 ms. Low priority.
- **GBuffer top-to-top** (0,2 ms) and **HiZ** (≤0,6 ms) of reserve do not show.
- **TAA** (1,6 ms fragments) already in the price list of shaders. No need to repeat.

### Gaps
- There is no exact price for shadows (`JIVAT_GPU_SKIP="ShadowMap #1"`). Table above – stage intervals that may overlap with compute (SSAO now goes before shadows).
- How fast the sun moves during our game time and what threshold of turn is invisible, we need to measure the clip.
- Cutting off shadow casters by their apparent shadow in the camera frame (receiver-aware caster culling) is a well-known idea, but I wasn’t looking for a source with numbers.

## Olympic techniques: arenas, personnel allocators, branchless cycles, radix sorting, bit flags, hash tables, lock-free queues

### Takeaway
The code in some places already follows these techniques: bitmasks of dirty blocks in `InstanceStorage`, `memcmp` against unnecessary unloadings, splitmix phase LOD. There are three places where the Olympics take the price directly off the scale:
- **O(N²) linear** shadow body index slot;
- **hub-container** in the hot rounds of the frame → dense arrays;
- **time-vector NPC** → reused buffers or personnel arena.

Radix sorting and lock-free queues are not needed here: sorting is rare, there is no content.

### Cited Findings
- **Linear search for the owner:**
  - `CollisionWorld::updateShadowBody` — `std::find_if` by `shadowBodies` (collisionworld.cpp:2575);
  - `removeShadowBody` — `std::erase_if` (2587);
  - `takeShadowBladeContacts` and `updateShadowBlade` - linearly `shadowBlades` (2606–2615, 2641–2648).
- **More linear searches:** `WorldObjects::npcId` (worldobjects.cpp:751–758) is called in `updateAnimation` cycles when the array has changed (1052–1055, 1062–1065); `InstanceStorage::alloc`  `free` - by vector of free regions (instancestorage.cpp:252–340).
- **Node containers in frame:**
  - `std::unordered_set<size_t> objectsWind`/`objectsMorph` (visualobjects.h:210–211) every frame (visualobjects.cpp:918, 928);
  - `std::map<std::pair<int32_t,int32_t>, std::unordered_set<size_t>> textureChunks` (visualobjects.h:217);
  - the logical body `std::map<std::string,float> speeds` and `find(next->name)` in `advance` (npclogicalstate.h:81; npclogicalstate.cpp:307–340).
- **I'm in the mood DOD:** batmask `fetch_or` and omitting empty words in `InstanceStorage::commit` (instancestorage.cpp:31–47, 170–200); `memcmp` before copying the palette (366 from 866 calls are cut off, report Ryzen); packaging SSAO in `packHalf2x16` ([docs/performance.md](../../../../docs/performance.md)).
- **Sorting teams** `std::sort` it only comes when you change the set (`cmdDurtyBit`, drawcommands.cpp:219–234).

### Inferences
- **Slot index:** `Npc` stores `uint32_t shadowBodySlot`, deletes swap-and-pop with the slot update from the reset. Search becomes O(1). Mutex can be removed in the phase, where only the owners of slots write. It's part of the clause 1.
- **Staffing arena** (bump-allocator, reset at the beginning of the frame) or `thread_local` reused vectors for `zones`, `body` and `combatLayers` remove thousands of `malloc`/`free` per frame. On macOS, where system malloc is more expensive, the effect is greater. The same result is obtained by `out.clear()` in the vector member without release.
- **Dense arrays with bit flags**  `unordered_set` for wind and morphs: `std::vector<uint32_t>` plus "bitset". Bypass becomes streaming.
- **Branchless cycles** are appropriate in the selection of animation keys (`updateFrame`) only together with SoA. Ranking low (parallel part of 0,76 ms).
- **Hash tables (Swiss or robin hood)** it is only needed where the key is not positional.  NPC points are better indexed than hash.
- **Lock-free turn**  `Workers` is not required: one `fetch_add` per serving is given out 16.

### Gaps
- How much `npcId` and `InstanceStorage` searches cost in real frames, not measured. By code, they are rarely called: when changing arrays or growing.
- How much more expensive malloc system on macOS than glibc is on our alloca profile, without experience with `DYLD_INSERT_LIBRARIES` I don't know.
