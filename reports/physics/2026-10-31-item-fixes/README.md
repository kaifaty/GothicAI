# Item physics fixes — 2026-10-31

Status: **done upload limit +10%**. Total medians on Mac: net `main` **2565,6604 ms**, **2712,1333 ms** branch, increase **146,4729 ms / +5,70897%**. `giant_quad`  0/150 re-gained and 0 refunds, `character-virtual` — 8/8, three native contracts passed. Mechanics, weapons, `pile` return and p95 pairs accepted by the user. The initial limit of +5% is slightly exceeded; narrow-course agreed limit +10% is met. No disk cache added.

The first move ended on time limit. The second move stopped **repeater**, not the user: three expected results of `pgrep` with 1 code and empty output he mistook for the same failure. It's not the fall of physics. The work was then checked by the `pgrep -fl '[G]othic2Notr' || echo absent` team `LC_ALL=C`; when playing a game, they expected, other people's processes did not stop.

Base - net `main` on `a42e36086`. The Mac and Ryzen data are separated below. The behavior of the three adopted corrections is preserved; in the continuations added diagnostics of return, corrections of the test bench preparation and parallel construction of independent chunks of static collision. Furniture, `convexparts`, `movable-vobs.csv`, `item_hulls`, P30, navigation, damage/window/combo and `docs/physics.md` remained unchanged.

## Before/after summarizing

| Verification | The machine | Do | After | Result |
|---|---|---|---|---|
| `giant_quad`, starting-point 3 × 50 | Ryzen | Failures 2/50, 1/50, 1/50 | 0/50, 0/50, 0/50; return 0 | Passed |
| `giant_quad` optimisation, 3 × 50 | Mac | The initial problem is confirmed by Ryzen | 0/50, 0/50, 0/50; return 0; everything 150 sleep | Passed |
| Static Jolt shapes NEWWORLD | Ryzen | 8 863 456 byte; 1 344 396 triangle-piece | 32 991 816 byte; 2 638 680 triangle-piece | Measured |
| `character-virtual`, 8 route | Mac | 8/8, fall 0 | 8/8, fall 0; times equal to base, tavern on 33 ms faster | Passed |
| `npc-character-virtual`, staircase/door/tavern/landing | Ryzen | 4/4, stopover 0; 600/1100/900/7133 ms | 4/4, stopover 0; 600/1100/900/7133 ms | Passed |
| Returning across the fine line | Native-contract | Insurance at 100 m below the world | Return in the same step; the hole, cliff and back crossing are not returned Item; maximum 32 beam | Passed in the first course |
| Specific refunds `pile` | Mac | On the base, the same item returned with about −330 m | New beam: center crossed the line from top to bottom; point-and-normal | Real return confirmed |
| Final `item-wake`, 7 source + 2 weapon phases | Mac | With OFF, objects don't move | ON 9/9, OFF 9/9;  0 returns in both final processes | Passed |
| Arrow at the apple on the table | Mac | OFF: 0 cm, new bodies 0 | ON: 293,000641 cm, new body 1 | Passed |
| Real NPC swing through 3 item on the table | Mac | OFF: 0/0/0 cm, new bodies 0 | ON: 311,584137 / 338,519928 / 481,247070 cm, new bodies 3 | Passed |
| p95 physical step, 3 is the same phase | Ryzen, `gq quiet` | 1,412390 / 0,834982 / 1,369839 ms | 1,443639 / 0,884385 / 1,402661 ms; maximum +0,049403 ms | Passed, limit +0,1 ms |
|  NEWWORLD download, final medians 3 + 3 | Mac | Pure main: 2565,6604 ms | 2712,1333 ms; +146,4729 ms / **+5,70897%** | Passed the specified limit +10%; baseline +5% exceeded |

Memory is the result of Jolt `Shape::GetStats` for static bodies: total shapes is counted once bytes, triangles are counted with instances. This is the native shapes size, not the RSS game, and not the peak of time buffers.

In the first course, `giant_quad` diagnosed 47 reverse EPA-axes of contact at the center of the object before the face at 0,03–0,134 m. `mEnhancedInternalEdgeRemoval` not fixed defect: 4 returns in 150 throws.  Jolt setting and temporary diagnosis removed. Remains provided by the brief division of **physical statics alone** to the edge ≤4 m: `[GAME] static_collision_split=1`, disabling `=0` before loading the world. Visual mesh and reference planes/materials/sectors retained. In the final version, the independent branches of the existing `addMeshChunks` are built in parallel: two upper levels, a maximum of four threads, only for the path `static_collision_split`. Each stream has its own range of triangles and a list of shapes; merger retains the previous order of daughter forms. The path without division, including the shapes of furniture, remains consistent. Threshold **4 I didn't get up**.

## Final item-wake ON/OFF

Two fresh trials with current `scripts/bench/item-wake.bench`, `ITEM_HULLS=1`, `STATIC_COLLISION_SPLIT=1`. All right **18 checkpoint** have `pass=true`Both processes have been completed with code 0 and `[bench] done`.

| Phase | ON: Moved >5 cm/new bodies | OFF: Moved >5 cm/new bodies | ON/OFF returns |
|---|---|---|---|
| ragdoll | 2 / 4 | 0 / 0 | 0 / 0 |
| debris | 1 / 4 | 0 / 0 | 0 / 0 |
| item | 1 / 4 | 0 / 0 | 0 / 0 |
| arrow | 1 / 1 | 0 / 0 | 0 / 0 |
| sword | 3 / 3 | 0 / 0 | 0 / 0 |
| pile-far | 0 / 0 | 0 / 0 | 0 / 0 |
| event-ragdoll | 2 / 7 | 0 / 0 | 0 / 0 |
| event-debris | 3 / 6 | 0 / 0 | 0 / 0 |
| pile (`report_only`) | 11 / 26 | 0 / 0 | 0 / 0 |

Outside of correction criteria: Diagnostic ON phase `pile` marked 1 `floor_fall`, maximum bounds 9,796875 penetration see `below_world=0`, returns 0; this artificial phase remains `report_only`. In the remaining eight phases of falls 0;  0 drops in all nine phases. It wasn't fixed.

Preparation of weapons selects the support **rays on the real countertop**, checks the trace of the object and moves to the next available table in the absence of support. The apple is on `DT_TABLE_V2.3DS`, three mugs on `OC_TABLE_V3.3DS`; the normal values of the selected `(0,1,0)` surfaces are recorded in `item_wake_table`.

The original root/direction NPC is retained for the sword, and a separate dry swing is performed after the first animation request is completed. The flattest fast enough position is selected inside the `[2,6)` (80–240 ms), **inside the existing 0–400 ms**. The window doesn't change. The table is located at the entrance corner: it does not block the dry trajectory and does not force NPC to climb the countertop. `item_wake_sword_path` confirms the actual crossing of all three bounds.

In the weapon phase of the sword, the test bench temporarily shuts down `npccharacter` and restores it after the sword has been removed checkpoint. This eliminates the independent path of the former `MoveAlgo::tickCharacterVirtual`creating bodies of the nearest Item even `item_wake=0`; OFF test remains strict – both displacement and number of new bodies are zero.  NPC routes were checked separately with the `NPC_CHARACTER_VIRTUAL=1`. The code of this previous awakening has not changed.

## The only return pile: the path and the edge

Precise replay of the previous context on Mac: `mac-recovery-proof`, four NPC routes, and the original seven phases. All seven checkpoint passed. The only return is in the artificial `pile`; in the first six phases of returns 0.

| The magnitude | Value |
|---|---|
| Body | `50339350` |
| Worked the way | **`path=ray`**, not the limit of 100 m |
| Centre to step, see | `(39182,953125; 4298,140625; 12447,422852)` |
| Centre after step, see | `(39183,628906; 4296,138184; 12447,814453)` |
| Point of intersection, see | `(39183,507812; 4296,486816; 12447,746094)` |
| Normal | `(-0,001471; 0,999999; -0,000551)` |
| Sign distance to the plane before / after | approximately `+1,655 / −0,349 см`, calculated from the recorded point and normal |
|  Item position before recovery, see | `(39204,472656; 4294,535645; 12434,248047)` |
| Restored resting place Item, see | `(39201,250000; 4316,926758; 12432,166016)` |

Center moved down: `4298,140625 > 4296,486816 > 4296,138184`, normal directed up. It is **return after crossing the border**, not a return from the surface. The predicate of the correction has not changed. Diagnosis now separately writes the intersection/boundary and path `underworld`/`nonfinite`; long line divided into two so as not to be cut off by the logger limit.

## Couples p95 - only Ryzen

The same narrow scenario from existing `pile-far`, `event-ragdoll`, `event-debris`, selected fresh processes main/branches, `ITEM_WAKE=1`, `gq quiet` (requirement resource 4t/5G). The weapon phases were not included in this scenario. All six checkpoint passed, returns 0.

| Phase | Native-side-step | main, ms | Branch, Ms | Addition, Ms |
|---|---:|---:|---:|---:|
| pile-far | 720 | 1,41238999 | 1,44363892 | +0,03124893 |
| event-ragdoll | 180 | 0,834981978 | 0,884384990 | +0,049403012 |
| event-debris | 180 | 1,36983907 | 1,40266097 | +0,03282190 |

No `prepareItemSweeps` or ray optimization needed. Accepted code and limits of 32 beam / 32 awakening request / 8 new bodies saved.

On pure main, the two launches of the full NPC + prefix stopped before measurements: in both `debris` apple went under the world, according to 1 `floor_fall` and the original seven phases stopped before measurements `below_world`. This reproducible base fault was not considered an attempt at fixes and was not fixed. For honest p95 pairing, both sides were launched with the same narrow three-phase scenario.

## The narrow loading move - only Mac

In the former course of the median 3 + 3 were `2601,61548 → 3462,85352 мс`that is **+861,23804 ms / +33,10397%**. First, excluded downloads: `69471,6328 / 3239,89648 мс` (main /branch). The new profiling separately reproduces the price of division and construction, and the final acceptance series below again compares pure main with the final branch.

**Disparity with Ryzen:** former +4,85% received one warm pair on the other CPUeh +33,10% on Mac - median 3 + 3; these are different samples and platforms, so they don't prove the same price on a critical path.

On Ryzen, an active foreign `quiet` task had a 7200 s ceiling, and our short build stayed in line. Only cancelled their `5367830a3eab` application (cancellation: 0 output, waiting runner: 143, it didn't get to the check) and used it Mac. No actual 30 minute wait is stated. Before each test bench, `pgrep -fl '[G]othic2Notr' || echo absent` was checked at `LC_ALL=C`, someone else's game / build was expected.

### Cost breakdown: three downloads per option

Timers in `PhysicVbo::shape` measured division, tree construction with preparation and actual Jolt `Create`. Existing `JIVAT_LOADPROBE=1`, conventional parallel `wdynamicFut` (`JIVAT_LOADPROBE_SERIAL=0`). Control – **the same instrumental binary with `STATIC_COLLISION_SPLIT=0`**, not replacing pure main in the final series. Separately measured sequential division to 4 m and the final parallel construction. The option is the first excluded download and three considered, medians of each metric.

The landscape includes the main mesh of the `352641 → 1565364` triangle and the unchanged water mesh of the 10530 triangles. Object string – sum of interference construction calls within the vob boot, without landscape and without substituting the entire vob load time for physics.

| Metrica, Ms | No divisions | Dividing 4 m, sequentially | Division 4 m, parallel chunks |
|---|---:|---:|---:|
| Landscape: `splitTriangles` with copying tops | 0,000 | 217,259 | 223,018 |
| Landscape: Jolt `Create`, sum of durations | 134,218 | 576,659 | 589,194 |
| Landscape: the whole tree including partition/remap/sort and Jolt | 193,931 | 820,468 | 237,265 |
| Landscape: full `shape` including preparation | 231,192 | 1068,912 | 496,871 |
| Mesh objects: division | 0,012 | 0,619 | 0,658 |
| Facilities' mesh: Jolt `Create` | 25,522 | 27,649 | 27,070 |
| Facilities' bags: full `shape` | 45,189 | 48,776 | 47,830 |
| All vob downloads, including other work | 1482,1 | 1480,1 | 1421,6 |
| Full time `wdynamicFut` | 252,6 | 1090,0 | 521,2 |
|  `wdynamicFut` work hidden by parallel boot | 252,599 | 381,859 | 391,769 |
| ** `wdynamicFut.get()` on the critical path** | **0,001** | **708,141** | **125,931** |
| `worldLoadMs` this diagnostic series | 2677,1 | 3390,1 | 2751,0 |

"Jolt `Create`"does not add up to the tree "line:" Jolt is already included in the line. For parallel, the sum of the durations of the independent `Create` exceeds the actual time of the tree – these calls overlap. All strings are separate medians, so their arithmetic sums may vary slightly.

Decomposition of repeated sequential addition: **+217,259 ms** division, **+626,537 ms** landscape tree, **−6,075 ms** rest of mesh preparation; full-scale **837,721 ms**. The additional overlap in `wdynamicFut` hides **129,259 ms**, so its critical path is lengthened by a long distance **708,141 ms**. Synchronous construction of object meddlings adds **3,587 ms**. The obtained approximately **711,7 ms** almost coincide with the measured load gain **713,0 ms**; the remaining 1,3 ms are other stages and independent medians. The previous additional **148,2 ms** to +861,2 ms in the new series did not reproduce, they are not attributed to the division.

### Final load: net main /branch

One Apple M1 Pro machine, the same `RelWithDebInfo`/`-O2`, base and flags, one game, without parallel build. Pure main — `a42e36086`, separate temporary worktree; the source is clean, after worktree is removed. Timers removed from **up to** final build; `JIVAT_LOADPROBE` switched off. After the first excluded launches, the sides alternate main/branch.

| Running | main, ms | Final branch, MS |
|---|---:|---:|
| First in the series, **excluded** | 2542,4812 | 2632,15356 |
| 1 | 2566,46704 | 2691,19751 |
| 2 | 2565,6604 | 2712,1333 |
| 3 | 2517,71118 | 2727,2583 |
| **Median of three** | **2565,6604** | **2712,1333** |

System cache hasn't been cleared; the first launch of each side is excluded regardless of the duration of the flight. All eight processes were completed with 0 code and `[bench] done`. Result: **+146,4729 ms / +5,7089746%**, the specified limit **+10% done**. There are no separate disk cache, threshold changes, new flags, Jolt quality settings or furniture changes. Only limited parallel assembly of existing independent chunks left.

### Checks on the final version

Mac, fresh build without timers: `giant_quad` **0/50 + 0/50 + 0/50**, **0** returns, all 150 items asleep. `character-virtual` — **8/8**, fall **0**. Route times Staircase up/down, slope, edge of the port, door, tavern, jump, water: **1267/1200/200/1800/1067/1900/933/4733 ms**. They are equal to the previous Mac base, except for the tavern: **1933 → 1900 ms**.

Three native contracts were re-run on the first attempt on Mac: physics — **2,079 with**, ragdoll — **2,376 with**, ragdoll-save — **0,550 with**, each with an output **0**. The game and contracts were also completed with code 0. The adopted gun, return and p95 checks were not repeated without changes to their code.

## Audit corrections F1–F3

All three findings are code-confirmed and corrected without new flags or mechanisms.

| Finding | Minimum correction | Verification |
|---|---|---|
| F1: placing an arrow in the world after being hit by a moving Item | `C_Item` excluded from `onWorldHit` call for anchoring. Impulse, collision and normal `onStop` are saved; the furniture position has not changed | The existing `testItemWeaponWake` includes this anchor request through callback. The contract ended with exit 1 on this assert; after - exit 0: pulse 3,6 N·s, shift 16,743284 cm, one collision / stop, fixings 0 |
| F2: exhaustion of budget in a world without dynamic bodies | At the end of the frame without a native step, the 32/8 budget is updated only if there are no `rigid`, ragdolls, and melee steppings. With existing bodies, frames shorter than 1/60 c keep the previous budget to a step | Empty world: the first 33 appeals give exactly 32 callback; after `tick(17)`, the following gives 33. Creation limit: 8 before the frame and 8 after it |
| F3: two-square | Repeated `wakeShadowItems()` removed from `wakeItems()`. Preliminary `tick()` survey saved so that disembodied Item could become the first dynamic body | One active blade and one sleeping distant body: `tick(17)` performs one native step and exactly one callback awakening |

Clarification of the example F1: in the game test bench, the apple has `noiseSurface=STONE`, so the arrow from it ricochets. The previously recorded `(37563,4883; 4308,43604; 12841,6738)` fixation is far from the original `(39175,4102; 4387,82812; 12352,0283)` apple, not in its resting place. Common defect for soft/wood Item is real and reproduced by native contract. The creation of a separate mechanism for binding arrows to Item was not required.

After fixes, the game and three contracts are assembled on Mac, output 0.  **3/3 first-time** contracts, exits 0: physics **1,885 with**, ragdoll **2,238 with**, save **0,546 with**. Preliminary expected red F1 launch was a replay of the defect before it was fixed.

The narrow test bench uses only existing `arrow`/`sword` phases, two fresh processes: `MOVABLE_VOBS=0`, the team `movable off`, `ARROW_STICKING=1`, `ITEM_WAKE=1|0`. All right **4/4 checkpoint** passed. ON: apple **443,536163 cm**, three objects after swing **311,771088 / 365,295380 / 462,107697 cm**. OFF: All displacements and new bodies **0**. Falls and returns **0**.

ON track confirms ricochet from apple: category `C_Item`, material STONE, point approximately **7,51 cm** from its initial position. Subsequent anchorage in the ground - in **16,87 m** from the apple; apple's not fixed. It's a allowed static hit, it wasn't turned off.

Baseline data: `.bench/item-fixes/review-contract-red.log`, `review-contract-results.json`, `review-gothic-*-contract.log`, `review-final-build.log`, `review-weapons-mac-{on,off}/`. The loading, p95 and routes from the previous move were not repeated: only the fixing decision and the wake-up budget expenditure were changed.

## Commands and inputs

First move: `gothic-physics-contract`, `gothic-ragdoll-contract`, `gothic-ragdoll-save-contract` through `~/.codex/checks/gothic/engine-targets.sh` — **3/3, exit 0**, Mac-assembly. Contracts include 128 child triangles with a maximum edge of 3,750003 m, immediate return/negative controls and arrow/blade/fist ON/OFF. Next, the updated test bench and diagnostics assembled Apple Clang, output 0. In a narrow course of downloading the game and all three contracts are again assembled and passed on Mac with the final parallel construction.

 ON/OFF: `scripts/bench.sh scripts/bench/item-wake.bench <абсолютный OUT>` in fresh processes with `BENCH_HOST=local NO_BUILD=1 WORLD=NEWWORLD.ZEN GOTHIC_AI=0 ITEM_WAKE=1|0 ITEM_HULLS=1 STATIC_COLLISION_SPLIT=1 CHARACTER_VIRTUAL=1 NPC_CHARACTER_VIRTUAL=1`. Base: `ea8c24940fb0ddcaf787e842f96babea96a5d639086fda0b69ceb4f765f77220` print, cache/storage inside `.bench/item-fixes/mac-base-{cache,store}`, texture/content swaps turned off.

 Ryzen used `RYZEN_CLEAN_IDLE_HOURS=0 RYZEN_BENCH_CLASS=quiet RYZEN_LOCK_WAIT=1800`, its own cache/base storage. Precise local commands are kept in the ignored `.bench/item-fixes/{mac,remote}-bench.sh`; three-phase scenario – `perf-input/item-wake.bench`, downloads — `load-input/own-mesh-movable-vobs-load.bench`.

Accurate final assembly: `cmake --build Jivat/build --parallel 4 --target Gothic2Notr gothic-physics-contract gothic-ragdoll-contract gothic-ragdoll-save-contract`; three binaries launched from `Jivat/build`. Narrow booth – existing phases of three `item-hulls setup giant_quad` and eight `character route`, without new production mechanisms.

The magazines inside `.bench/item-fixes/`:

- `giant-split/`, `main-ready/`, `contracts-final-v2.log` — first-motion;
- `complete-ryzen-on/`, `pair-ryzen-main{,-repeat}/` — routing and reproduction of base defect;
- `perf-ryzen-main/`, `perf-ryzen-branch-final/` — paired p95;
- `mac-recovery-proof/` — true return across the verge;
- `item-wake-mac-isolated-{on,off}/` — final 18 checkpoint;
- `load-mac-{main,branch}-{cold,1,2,3}/` — load;
- `load-mac-branch-timers/`, `load-mac-fast-timers/` — past-turn;
- `profile4-{raw,split}-{cold,1,2,3}/`, `profile-parallel-{cold,1,2,3}/`, `load-profile-summary.json` — stageization;
- `load-final-mac-{main,branch}-{cold,1,2,3}/` — final-pair loading;
- `load-validation-mac-parallel/` — final 0/150 and 8/8;
- `load-final-mac-build-contracts.log`, `load-final-mac-contract-results.json`, `load-final-mac-gothic-*.log` — final assembly and 3/3 contracts;
- `mac-accepted-physics-fixture-build.log`, `mac-table-corner-build.log` — successful assembly of accepted mechanics and test bench.

Outside of the problem: Old source time stored at rsync may leave an outdated incremental build object; ranner didn't change.

## It's left

For the specified task, nothing. The initial download budget of +5% remains exceeded by **0,709 percentage point**; new agreed +10% budget met. Further optimization and disk cache are not included in this move.
