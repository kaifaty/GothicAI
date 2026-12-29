# Convex parts of furniture: step 8 3

**Diagnosis complete, acceptance passed with PR #599.** The apple went through the triangle of the floor with the edge of 14,045 m: without a collision of the table, its step-by-step route completely coincides with ON.  merge `origin/codex/item-fixes` (`4299420a1f2fa70e77532f55ae0fda455534e0d3`) eliminates the failure; on fulfilled OFF/ON and 3+3 load. Merge code canceled #599 it's not on or off this branch. For integration #594 need #599.

Cash and quality rules are accepted by the user and have not changed. No pictures, renders and assessment of the species. All the numbers below are only available for Mac M1 Pro, 32 GiB; Ryzen not used.

## How it works now

Offline `scripts/convex-parts.sh all|verify` reads the selected database through a staffing resolver; `content <каталог> [--verify]` it handles its own indexed GLB.  `table` and `cupboard` classes are broken down. `barrel`, `crate`, `candle`, `books` and static `fence` retains one shell regardless of cache; there is no 15% threshold.

Reference: surface voxels and internal cells not reached by a six-linked pouring outside. For conventional interstitials, the actual voxel model V-HACD is used after the same welding of the input, with the `FLOOD_FILL`; for a size less than 32 cm - the same upstream triangle/box predicate and explicit pouring, so as not to violate the minimum pitch of 1 cm. In the original 30 visuals, the step 1,004383–2,209216 cm, the longest axis is the 253 cell (limit 256).

Main gate: no more than 16 parts, each reference vertex no further than 2 cm from the uniting of parts, the sphere of radius 10 cm under the countertop and on each open shelf. A hole where the sphere does not enter even in the initial mesh it is considered closed and does not go through the gate (with 2026-11-05, #940So closet Omni slot 6,4 cm and niche 11 cm). The failure of these gates preserves one shell and cause. Exceeding the sum of the volumes of parts over the 1,25× voxel standard is only a warning if the main gate is passed.

Runtime loads the finished convex parts and builds Jolt StaticCompoundShape. There is no shattering during the game. The former shell remains the source of mass and form of buoyancy; mass is defined explicitly, the center of mass and inertia are taken from the composite form. The shift of the center of mass of the buoyancy form is coordinated with the composite form. Fracture and his balance doesn't change.

`[GAME] furniture_parts=1` default. `=0`, Marvin `toggle furniture_parts`  `FURNITURE_PARTS=0` selects the former shell; switching saves posture, speed and sleep of the whole body. Without a valid cache – shell and one message per visual. Launcher, `bench.sh` and `ryzen.sh` transmit `JIVAT_CONVEX_PARTS`.

Default directory — `~/.local/share/gothic-ai/convex-parts/`. It contains 30 files `<VISUAL>.convex-parts` and `report.json`; cache and geometry are not included in the git. Own GLB squat `.convex-parts`, size-testable and CRC32 real-loaded bytes. For its furniture, working content is built by `scripts/convex-parts.sh content <staging-набор>` to `building_set.py enable`; without fresh cache at the table or closet `enable` refuses.

## Cache quality

[All 30 visuals: parts, voxel standard, volumes, coverage and solution](visuals.csv). Result: **15 composite forms of 16 parts, 7 returns to shells by void, 8 shells by class**. Cache is available for all 20 tables and both cabinets, including allowed single-component results. Error of covering all the initial vertices - 0 cm.

V-HACD 4.1 the 15 visuals pass the main criteria, the other seven tables receive a user-approved shell with the cause. CoACD never-start. The title is fixed to `f900e42361491f525262d4825e758845e4969897`, SHA-256 `c2b750a41bc6044457c79dc51d196b7bbe5e24bfaec72d409a065434d9651ff2`; the real upstream — BSD-3-Clause, stored in the title. [Source](https://github.com/kmammou/v-hacd/blob/f900e42361491f525262d4825e758845e4969897/include/VHACD.h).

 30 visual generation: exit 0, the sum of 226,868 processing time with. Final test without re-partitioning: exit 0, 30/30, 19,082 s V-HACD is performed sequentially with `async=false`; resolution is determined by the physical step of the voxels, the target error is 0,1%, depth — 12.  GLB source takes up 421 888 bytes; base `ea8c24940fb0ddcaf787e842f96babea96a5d639086fda0b69ceb4f765f77220`.

Return to the shell: each attempt has a 0 cm coating, but the gap to parts is less than the required radius of 10 cm. Negative value means the center within the part.

| Visually | Parts in an attempt | The gap of the centre of the sphere, see | Parts retained |
|---|---:|---:|---:|
| DT_TABLE_01 | 16 | 3.558 | 1 |
| NW_CITY_TABLE_PEASANT_01 | 16 | -6.010 | 1 |
| NW_CITY_TABLE_PEASANT_02 | 16 | -10.858 | 1 |
| NW_CITY_TABLE_RICH_01 | 16 | 9.062 | 1 |
| OC_LOB_TABLE_EBA | 16 | -0.986 | 1 |
| OC_MOB_TABLE_NORMAL_DEFECT | 16 | 5.608 | 1 |
| OC_TABLE_V1 | 16 | 5.214 | 1 |

Compound forms with authorized volume warning:

| Visually | Exceeding the sum of volumes over the voxel standard |
|---|---:|
| DT_TABLE_V2 | +28.038% |
| DT_TABLE_V3 | +28.038% |
| NC_LOB_TABLE1 | +136.817% |
| NC_LOB_TABLE2 | +136.817% |
| OC_TABLE_V3 | +30.405% |
| PC_LOB_TABLE1 | +37.513% |

The internal sections of both source cabinets are closed: inside the cross-section of the case, 184 points of the 01 and 118 cabinets of 02 are checked, horizontal directions are blocked by the original surfaces. The outer edge of the base is excluded by cross-section, regardless of the radius of the sphere. The 01 cabinet has separately checked the available upper outer shelf: the center of `[0; 57,497288; −27,5]` cm, the gap of the original surface of 15,001 cm, the composite shape - 14,819 cm. The test bench uses this column of X/Z of the outer shelf.

## Diagnostics of apple failure

### Geometry frame

Checked the real table port tavern `21150`, `NW_CITY_TABLE_NORMAL_01.3DS`, with its ZEN-matrix. Native probe builds a shell out of actual `PhysicVbo::appendVertices(part.local)` and loads the finished cache. The model has one attach and one node with a single matrix. The maximum error of the initial points and `appendVertices` — **0,000007689 cm**.

| Native value | Shell | Composite form |
|---|---|---|
| World AABB min, see | 1996.08350; −187.34285; −742.232239 | 1995.77271; −187.84790; −742.630127 |
| World AABB max, see | 2213.77710; −97.3428574; −510.750671 | 2214.64526; −97.3428497; −509.917358 |
| Local COM, cm | 0.00100014; 1.70819056; 0.00100055 | 1.58208966; 28.1364956; 0.574926674 |
| Weight probe, kg | 55.2719917 | 55.2719917 |

Maximum difference of AABB **0,868164 cm** faces, less than 2 cm. These are native AABB already counted COM: there is no change in shape by difference in centers of mass. No `extract.cpp` / `part.local` / vob frame errors detected.

**There is no strict attachment of parts to the old shell:** 12 from 221 points extend beyond its plane more than 0,01 cm, maximum **0,977415 cm**. Worst point: child 14, point 0, `[-93.433342; −45.5040512; −53.4333534]` cm at the lower edge of the leg. It's a small extension of the approximation, not a frame transfer. Cash saved by direct instruction of the user. Probe the 1 code ends with a strict attachment;  AABB check is in progress. Source and conclusion: `.bench/furniture-parts-checks/geometry-probe.cpp`, `geometry-probe.log`.

### Road and control without furniture

[All native apple states and contacts](apple-trace.csv): position, COM, speed, AABB, active/sleeping, contact body, category, depth, normal and points. These are geometric narrow-phase contacts of the standard form with a 2 search reserve cm, shot before / after a regular tick; solver callbacks not replaced. Diagnostic `slowmo 3` reduces frame packing while maintaining the native 1/60 step with. No Native Steps Missing: Maximum Gap 1.

The throw was not selected: seed `73013`, 200 speed cm / s, the same release points as in the full test bench. The initial position of the native apple `[2017.75610; −152.090485; −669.218994]` cm, speed `[157.60228; 0; 123.132233]` cm / s; no initial contact.

In the control OFF, after the release of items, before the first step, the table is moved to 100 000 cm down; floor and throw saved. ON with a table and OFF without its collision gave **bit-like JSONL**: 1083 recording, 362 state after steps, SHA-256 `e473fb4172bf8be58f7436605ad9ffe58ffba392d8e1dabf9aab0680ac4dcf5f`. At step 360 repeated the previous exact position of failure `[2342.07886; −14688.7393; −458.194336]` cm.

Before the failure of the 19 Native steps with contacts only `landscape`, body `8388608`, category `2`; maximum **0,101394 cm** penetration, normal approximately `[-0.0000388; 1; 0]`. No contact with the parts of the table. Control without furniture eliminates throwing down from the table regardless of contact shots.

Between the steps of 33 and 34 COM crosses the floor near **0,548415 with**, in `[2078.73014; −185.772918; −625.497999]` cm. The point and velocity are linearly interpolated between two native states. Speed at `[48.6769; −1.6944; 30.9457]` intersection cm/s, module **57,706 sm**. Before/after step vertical speed `+8,77682 / −2,79516` cm/s: no quick down throw.

The Native Export Triangle `289343`:

- `[1484.30823; −185.795975; −1398.15674]` cm;
- `[1484.30823; −185.795975; −1066.45581]` cm;
- `[2359.58057; −185.762024; −299.768066]` cm.

Maximum rib **1404,47827 cm**. The failure is about gender and PR #599; his code hasn't been fixed here.

### Checking with item-fixes

Temporary merge #599 same-shot. At the former intersection of the edge of the native triangle is now **351,118164 cm**, the maximum in the exported neighborhood is 379,852509 cm. The apple stays under the table in `[2077.38013; −179.785904; −599.921631]` cm and falls asleep through 4,333 cm; floor-gap `+0,000320 см`. No `item recovered` messages: the item is held by the floor without return.

Original tracks: `.bench/furniture-parts-diagnosis/on/`, `off-empty/`, `item-fixes-on/`; catalogue `furniture-parts-apple-trace.jsonl`, `furniture-parts-floor.csv`, `events.jsonl`. To repeat the diagnosis in the scenario used `furniture-parts setup`, `trace`, `slowmo 3`, `table-items`, `wait 6000`, `trace-report`; control adds `remove-table` immediately after release.

## Acceptance of NEWWORLD on Mac with #599

Tablet `21150`; door-shelf `24003`, `NW_CITY_CUPBOARD_POOR_01`.  `25787` candidate is static with census `floor` cause, so not used. Mobility table and census unchanged. Items are released outside in 35 cm in front of the table at a speed of 200 cm / s. Positions, pulses, cache and Item forms remained unchanged after diagnosis.

All six measured launches are exit 0, and the results of the mechanics are repeated in all three launches on each side:

| Verification | OFF | ON |
|---|---|---|
| Apple under the table | push out, out of projection | lies on the floor inside the projection, the gap +0,000320 cm |
| Bottle under the table | pushed out, out of projection | lies on the floor inside the projection, the gap −1,143173 cm |
| Item on the countertop | supported, gap −0,004715 cm | supported, gap −0,030495 cm |
| Item on the outside shelf | out-of-projection, below the shelf | supported, inside the projection, the gap +0,006439 cm |
| Body NPC | 0  24 parts under the countertop | 2 from 24, center to 2,872780 cm inside edge |
| NPC: passtime | 4533 ms | 4533 ms, Δ 0% |
| Hero: time of passage | 1267 ms | 1267 ms, Δ 0% |

Gaps - from the regular physical form to the current initial support;  3 cm. The NPC contacts with the 0 table have penetration 0. Previous extra indentation of the body detector on 5 cm rejected the real centers of the feet inside the projection; it was removed, the position of NPC and the momentum of 35 Ns were retained. For the passage NPC is used standard `aiGoToPoint`, for the hero - standard input; one route 400 cm, time in game milliseconds to a point beyond 25 cm before the end. Maximum transverse deviation 3,479 cm, vertical jump 0,0091 cm; no stuckness. `CharacterVirtual` hero included. The weight of the table in both versions **55,2720871 kg**.

### The price of a full native step

On the `NW_CITY_HABOUR_POOR_AREA_PATH_04` site ten copies of the same model; whole NEWWORLD scene loaded. Source: `DynamicWorld::physicsStats`, including all native bodies, contacts, CharacterVirtual and physical callbacks. Warming up 2 s, writing 10 s. In each of the six launches **601  601 native step, all ten copies active**; one-step. Total 3606 samples, no filtering. [Steps](physics-mac.csv).

| p95, ms | OFF | ON |
|---|---:|---:|
| Running 1 | 0.691500 | 0.752668 |
| Running 2 | 0.675916 | 0.694583 |
| Running 3 | 0.725792 | 0.705459 |
| Combined 1803 steps | **0.697917** | **0.721332** |

**Δ ON−OFF = +0,023415 ms**, less than +0,2 ms; the total p95 of both sides is less than 2 ms. p95 — rank-in `ceil(0.95*N)`. Range of total number of native bodies: OFF 8001–8049, ON 7992–8040; ten additional active copies are present on both sides, composite copies are 0/10, respectively.

The engine has a sleep threshold of 0,8 m/s during 2 s, so limited small movement alone does not keep the bodies active. The test bench once a second with a regular `restorePhysics` resets a sleep timer of only ten copies, maintaining a pose and both speeds; additionally remains horizontal drive ±0,2 m / s with a change of direction every 500 ms. For launching 110 resets. Maximum error of the pose at eight corners - **0,000546 cm**, speed **9,56e−7 sm**, angular speed 0. Sleep Thresholds and Vertical Physics Haven't Changed. Previous 599/601 active sample records are not accepted as budget measurements.

### Three loads of side and memory

First full launch of each flag is ruled out: `.bench/furniture-parts-final-mac-v3-{off,on}-cold/`. Below are only the three subsequent measured downloads of each side. `world_load_ms` —  NEWWORLD constructor, full load — `LoadProbe session_begin → session_end`; RSS and footprint removed at `session_end`. MiB = 1048576  footprint on Mac takes into account bytes Metal.

| Metric | OFF: Three meanings, median | ON: three meanings → median | Δ median ON-OFF |
|---|---|---|---:|
| NEWWORLD, ms | 3422.564; 3199.261; 3273.962 → **3273.962** | 3158.567; 3192.255; 3145.405 → **3158.567** | −115.395 ms |
| Full session, MS | 5975.6; 5909.5; 5803.6 → **5909.5** | 5381.2; 5493.5; 5401.0 → **5401.0** | −508.5 ms |
| RSS, MiB | 935.7; 922.5; 885.8 → **922.5** | 922.0; 846.5; 905.8 → **905.8** | −16.7 MiB |
| Footprint, MiB | 930.1; 928.5; 884.8 → **928.5** | 910.5; 850.2; 900.9 → **900.9** | −27.6 MiB |

The median of the initial peak RSS: OFF 967 409 664 byte ON 949 829 632 byte. This is the measurement of the whole process n=3, not allocated collision memory. [Six boots, memory, steps and mechanics](measurements-mac.csv).

Adopted outputs: `.bench/furniture-parts-final-mac-v4-off-warm1/` and `.bench/furniture-parts-final-mac-v6-{on-warm1,off-warm2,on-warm2,off-warm3,on-warm3}/`. Process monitoring started before each launch is prepared: **159 checks of active play, 0 intersections with another game or build Gothic**. Before each launch, completed `LC_ALL=C pgrep -fl '[G]othic2Notr' || echo absent`;  `base-ensure` is followed by a recheck immediately before the game. The v6 series required a minute of continuous downtime.

Four attempts are completely excluded: `v3-off-warm1` (the start of the download is not covered by the monitor), `v3-on-warm1` (the launch race, only our game is stopped), `v4-on-warm1` and `v5-on-warm1` (an alien build during the measurement). Their data is stored in `.bench/`; separate physical samples from the received launches were not removed. Monitors and summary: `.bench/furniture-parts-checks/final-mac-{v4,v6}-process-overlap.jsonl`, `final-mac-summary.json`.

Measured SHA-256 `78dd94ba0a017327d7ac450021edd0dbc59e8ccf3858aa92d0f3671c8fc44d54` stack binary, script `dd42c28003a1981259862c7eac737398ea686f7041247ff4be410240464ffe68`. The environment is the same, differs only `FURNITURE_PARTS=0|1`: `BENCH_HOST=local NO_BUILD=1 WORLD=NEWWORLD.ZEN JIVAT_LOADPROBE=1 GOTHIC_AI=0 TEMPEST_WINDOW_SIZE=640x360`, empty `JIVAT_CONTENT`, `JIVAT_TEXTURES`, `JIVAT_FRACTURE`, standard `JIVAT_CONVEX_PARTS`. `RYZEN_CLEAN_IDLE_HOURS=0` preserved. Team team: `scripts/bench.sh furniture-parts <абсолютный каталог>`.

## Contracts and boundaries PR

Mac-the game and four goals were completed with a temporary #599and after its cancellation. `gothic-physics-contract`, `gothic-ragdoll-contract`, `gothic-ragdoll-save-contract`, `gothic-furniture-parts-contract` — **4/4 exit 0 both-state**. Logs of a self-branch: `.bench/furniture-parts-checks/final-pure-build.log`, `*-final-pure.log`. External fracture cache missing: corresponding outer portion of old physics-contract skipped, result exit 0.

The new contract uses a synthetic table made of disk cache (table and four legs): the bottom object with ON remains under it, with OFF is pushed out; the upper is supported in both modes. Weight 45,780003 kg. Checked switching with posture, speed and sleep, old save schema 1 and current schema 2, deviation of non-matched size/CRC32, preservation of one shell in barrel even with a five-part cache. Forms in save are not recorded.

Launcher-check this branch earlier 38/38 exit 0; shell syntax and diff check — exit 0. Cache and quality rules, `docs/physics.md`, mobility table, Interactive, Item, fracture, `physicvbo.*`, `collisionworld.*`, P30, navigation and combat are unchanged. Temporary merge #599 cancelled; own changes of the test bench are restored separately, the coincidence of their fields and functions before / after cancellation is checked by SHA-256. #599 integration should be done before #594: without gender correction, there is a reproducible independent failure Item.

## My furniture `working-11` (2026-11-05, #940)

Cash built by `scripts/convex-parts.sh content` for `working-11` set (Omni tables and cabinet, port barrel and box):

| Visually | Parts | Deflection of the summits, see | The void |
|---|---:|---:|---|
| NW_CITY_TABLE_NORMAL_01 | 16 | 0 | sphere under the countertop, gap 26,8 cm |
| NW_CITY_TABLE_RICH_02 | 16 | 0 | sphere under the countertop, gap 34,1 cm |
| NW_CITY_CUPBOARD_POOR_01 | 16 | 0 | `closed-cupboard`;  6,4 cm gap and 11 cm niche with a gap in the source 1,6 and 3,0 cm - closed openings |
| NW_HARBOUR_BARREL_01, NW_HARBOUR_CRATE_01 | 1 | 0 | class-shell |

Before the rule was clarified, the cabinet rolled back on the shell. The sphere was not included in these openings even in the source, and the previous `passed = … and source_clearance >= 10` line fell the gate on any break. Rerun 30 originals with the new rule in a separate catalog gave the same solutions and the same number of parts, all 30 caches matched by byte.

 Mac booth with working content, `FURNITURE_PARTS=1`.  21150 table and 24003 cabinet received 16 parts. Passing:
- apple and bottle under the table (gap of support −0,82 cm);
- apple on a tabletop (+1,09 cm);
-  NPC and Hero passes (4533 and 1267 ms, like the original);
- bottle on the cabinet counter (+1,66 cm, support `[0; 1,73; −27,5]`);
- performance (p95 1,42 ms, 601 step, 10 active).

Step `ragdoll` does not pass: 0 parts under the countertop in two runs, feet in 2,8–11,7 cm to the edge. The original table on the same machine in two runs is the same: 2 part, feet on 2,37 cm inside.

The reason is the wedge. The 0 portion of the Omni table covers the end tsarga (bottom y≈14) and the edge of the countertop (bottom y≈32,5) at the end −x. Under the overhang, parts fall below the mesh with x=−89 up to y=14 instead 32,7, with x=−93 up to 18–21, with x=−97 up to 27–29. The gates do not catch this: the coating checks only the tops, the sphere stands in the center. Experience: the same part is cut into a tabletop and tsarga, 16 parts, deviation 0, sphere 26,8 cm. With this cache, the body lies under the table: 3 parts, feet on 12,5 cm inside. Repairing the breakup is recorded as debt.
