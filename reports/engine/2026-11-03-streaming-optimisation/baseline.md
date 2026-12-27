# Streaming base after 6in — 2026-11-03

 Ryzen measurements completed, including a new subdivision of placed items (5 repeats). By the decision of the user 2026-11-03, the tolerance of Mac is raised to LA1 ≤8, but for 3616, the overall expectation of suitable windows was 0: Metal game measurements, memory and animations were missed (n=0).  Mac ≤4 s and footprint below ~950 MIB are not confirmed by this work.

## Conditions and definitions

Ryzen 3950X / RTX 3080 10 GB, Vulkan; `BENCH_HOST=ryzen RYZEN_BENCH_CLASS=quiet`,  `gq` window applications for 4 stream, window 800×600. `RelWithDebInfo`, Khorinis / NEWWORLD, original: `JIVAT_CONTENT=` and `JIVAT_TEXTURES=`. `working-8` taken from existing staging set: journal confirms 30 materials and 394 HD texture.  Mac — Apple M1 Pro / Metal,  2 compiler tasks. Game logic, download order and caches formats have not changed.

Base at all points of reference: `032e902aee6fef6ccc54fd01fdc4f018e0a2cb80ed470cdae2e79d5ee150b14b`. On Ryzen read local ready base, derivative caches isolated in `/home/kaifaty/gothic-ai/stream-baseline/cache-final-1` … `cache-final-5`. Cold — hollow `derived/`; warm — next run with previous files. After each pair, serial with the same warm cache. OS file cache and driver caches were not cleared: cold here means cold **derivative** caches.

In all tables, the median [ is the minimum-maximum ] between launches. LA1 — 1- load average at the beginning of the session. The Linux values, called the footprint probe, are equal to RSS and are not `phys_footprint` macOS. Time load — `session_begin` → `session_end`; the time of the first frame is considered separately. Parallel stages cannot be summed up.  `total_s` CSV column rounded to 0,01 s, old stage columns to 1 ms.

Initial diagnostic series `rep1-*`, `final-rep*`, `baseline-*`, `serial-*` are not included in the download tables the first database read with NAS, then revealed the cost of malloc images inside STARTUP. Now, these pictures are only in serial; their value is measured separately. The final breakdown also highlights `resetPositionToTA` so as not to be attributed to it VM. `engine_cache_prefix`  CSV maintains the actual assembly; after the first cold, only unused Scope diagnostic method announcements are deleted, without changing its fields or executable logic. The profile is assembled separately with `JIVAT_ENABLE_FRAME_PROFILE=ON`.

## Downloading Ryzen

Cold: n=5; LA1 2.85 [1.57–3.64]. Warm: n=5; LA1 2.05 [1.48–7.24]. All 10 test launches — exit 0.

| Stage (MS, except total) | Cold | Warm |
|---|---|---|
| So, with | 6.46 [6.43–6.98] | 5.01 [4.99–5.27] |
| VM / GOTHIC.DAT | 106 [102–108] | 105 [104–108] |
| World data | 306 [301–308] | 311 [302–313] |
| Reading the pieces | 554 [546–565] | 564 [549–568] |
| Packaging Near | 94 [92–97] | 93 [91–101] |
| Landscape view | 320 [292–365] | 335 [300–379] |
| Static physics | 795 [782–804] | 214 [211–229] |
| Fabric | 26 [25–28] | 26 [25–26] |
| Vob | 426 [374–474] | 367 [358–441] |
| Movable vob | 141 [139–142] | 144 [140–146] |
| Placed items | 848.6 [842.3–863.9] | 846.0 [841.0–859.5] |
| Waynet (creation) | 5.3 [5.2–5.5] | 5.3 [5.2–5.7] |
| Waynet index | 796 [794–799] | 4 [4–4] |
| Dialogues + player | 206 [204–266] | 206 [201–209] |
| STARTUP + INIT | 2084 [2022–2362] | 2008 [1962–2151] |
| Trigger start | 0.1 [0.1–0.1] | 0.1 [0.1–0.1] |

### STARTUP piecewise

Detailed [scripting and layout NPC](startup-profile.md) from 2026-11-05: sampling Ryzendistributions NPCRepeated keys and evaluations of possible fixes without optimizations.

Same parallel series, 5 launches per column; LA1 above. Time - own, the invested transactions are deducted. `script` — STARTUP/INIT and VM initialization NPC; `npc` — create/insert without dedicated subsidiaries; `npc_placement` — `resetPositionToTA` scripted. Count — number of diagnostic scopeNot the number of unique resources.  skeleton also includes reading hierarchy and construction; script includes root scope and instantization. The final world contains 1053 NPC; the counter also sees the NPCwhich do not remain in the active array.

| Group | Cold, ms | Warm, ms | Count warm | Bytes warm |
|---|---|---|---|---|
| script | 937.62 [927.10–940.20] | 931.79 [921.67–939.90] | 1055 [1055–1055] | 0 [0–0] |
| npc | 84.83 [84.07–85.59] | 84.58 [81.79–86.28] | 1054 [1054–1054] | 7824896 [7824896–7824896] |
| model | 109.44 [103.91–123.46] | 98.72 [94.50–106.92] | 168 [168–168] | 6991824 [6991824–6991824] |
| skeleton | 3.66 [3.61–3.77] | 3.70 [3.58–3.72] | 90 [90–90] | 263184 [263184–263184] |
| animation | 180.43 [177.52–317.12] | 180.20 [177.31–279.98] | 45 [45–45] | 42889660 [42889660–42889660] |
| texture | 147.19 [83.11–258.34] | 81.74 [17.75–96.49] | 241 [241–241] | 1454112 [1454112–1454112] |
| item | 8.74 [8.42–8.77] | 8.65 [8.28–8.85] | 2620 [2620–2620] | 8887040 [8887040–8887040] |
| npc_placement | 627.51 [625.27–638.55] | 628.97 [622.97–635.42] | 1 [1–1] | 0 [0–0] |

Bytes  STARTUP is the counter of payload: sizeof NPC/Item, CPU payload new proto/skeleton/animation, GPU payload loaded textures. For script and npc_placement, zero means that a separate payload meter is not maintained; it's not zero allocation VM. It's not a single metric of retention malloc. The retained owners are listed separately.

Requests for the entire initial load, warm, n=5; LA1 2.05 [1.48–7.24]:

| Keys API | Totally | Unique | Repeated |
|---|---|---|---|
| model | 27488 [27488–27488] | 701 [701–701] | 26787 [26787–26787] |
| animation | 3488 [3488–3488] | 3488 [3488–3488] | 0 [0–0] |
| texture | 10169 [10169–10169] | 903 [903–903] | 9266 [9266–9266] |

The exact names of the requests are considered, not the contents of the files and not cache hit/miss. Animation  script/MAN requests are combined: there may be no repetition of these calls, since the general animation already belongs to the cached mesh/skeleton and the model’s requery is not caused by its loader. Zero animation repeats do not mean no shared ownership NPC. For textures, named material maps queries and paths are taken into account, without generated color pixmap.

## Placed items by chunk (additional Ryzen runs)

Warm derived, original, same local base, `gq quiet`: **n=5**, LA1 **2.79 [2.05–3.99]**. All right 5 finished exit 0; collision=cache and 5249 waypoint hits / 0 rays — 5/5. Stage **848.6 [844.7–871.8] ms**; general load extra-series 5.21 [5.07–5.43] with. It does not replace the original cold/warm series. Your own time subtracts the invested scope;  `placed-items.csv` and new `placed-split-*` strings in `baseline.csv`.

| Operation | Own time, ms | Count |
|---|---|---|
| Physics preparation (without native body) | 253.400 [250.357–267.484] | 2331 [2331–2331] |
| Creating a native body with a binding | 3.107 [2.915–3.259] | 2331 [2331–2331] |
| Placement census | 586.009 [580.271–593.244] | 1 [1–1] |
| Removal of temporary bodies | 7.577 [7.543–8.134] | 2331 [2331–2331] |
| Remainder finalizePlacedItems | 0.269 [0.253–0.276] | 1 [1–1] |
| Creating Item /scripting calls | 0 [0–0] / 0 [0–0] | 0 [0–0] / 0 [0–0] |
| Model / skeleton / animation / texture loads | 0 [0–0] | 0 [0–0] |

Item and his VM instance created earlier, while reading vob; finalizePlacedItems they don't recreate. Physics training includes obtaining/constructing item hull, form/mass/transform, other `setPhysicsEnable` binding and filling candidates. Native body — nested scope of the entire `CollisionWorld::addDynamicBody`/`addCollisionBody` shell, including CreateBody/AddBody, C++ object and body registration. Placement census it covers all `placedItemCensus`: overlap/support, lowest point, rays, arrays/index and classification, not just pure time raycast.  payload bytes counters here are 0: the separate capacity of these temporary /Jolt objects is not computed.  par allocator sampling is not available; new memory-delta columns are empty. Serial it uses the same image mechanism as STARTUP and writes separately `placed_items_memory_ns` / `placed_items_memory_samples`.

## Derivative caches

Up to each of 5 cold — 0 files in an isolated derived; before warm — collision, wayheights and profiles. In 5/5 warm, the journal reports `collision=cache`, a waypoints — 5249 hits and 0 rays; cold builds collision and makes beam requests. There is no waynet index disc file: the index is built in RAM, the heights of the points are saved. Height profiles — a separate `.wayheights.profiles` read lazily.

| File before warm | Bytes | Repeats and loads |
|---|---|---|
| NEWWORLD.collision | 31433480 [31433480–31433480] | 5; LA1 2.05 [1.48–7.24] |
| NEWWORLD.wayheights | 277615 [277615–277615] | 5; LA1 2.05 [1.48–7.24] |
| NEWWORLD.wayheights.profiles | 46116 [46116–46116] | 5; LA1 2.05 [1.48–7.24] |

Difference cold − warm for pairs: **1.44 [1.28–1.97] with**, n=5; LA1 cold/warm — load-table.  physics and waynet differences cannot be easily put to gain by load: physics overlaps with other work.

The state of 2026-11-01 sample caches cannot be confirmed according to the preserved data; new controlled cold/warm pairs answer the question about the price of caches.

Mac: in the standard derived of the selected fingerprint is a collision **31516389** byte wayheights **277615** byte and profiles **57172** byte. It's stat-only inventory, n=1, spread not assessed, LA1=186.60; not a game launch or measurement warm. Isolated cold/warm points require separate game launches. Paths and time of the picture — `mac-cache-inventory.csv`; existing files have not been changed.

## First frame and pipleines

`first_frame` — return of the first `device.present` game after session_end; physical screen scanning was not measured. Post-load the counters include calls started in the first 10 with load; log: The first present outside this boundary. Count/ms without post_load, from the beginning of the process, including preparation to session_begin, so this time cannot be attributed to the entire process load.

The first pair after the probe assembly and the second start on the same `b02646c9d318` binary (this is the source cache key, not the SHA binary). Couple taken off before allocation npc_placement; the graphic timers have not changed. n=1 on the line, spread is not evaluated; driver caches saved. Data — `pipeline-fresh-pair.csv`.

| Start | LA1 | Until the end load: graphics / compute (count; ms) | First present, ms | Graphics first 10 s (count; ms) | Compute first 10 s (count; ms) |
|---|---|---|---|---|---|
| first_after_build | 3.89 | 2; 0.37 / 97; 2679.89 | 1208.4 | 50; 1224.87 | 0; 0.00 |
| second_start | 2.24 | 2; 0.14 / 97; 2648.13 | 1185.6 | 50; 1208.02 | 0; 0.00 |

The final series n=5 conditionally; LA1 — load-table:

| Conditions | First present, ms | Graphics post-load count | Graphics post-load ms | Compute post-load count |
|---|---|---|---|---|
| cold | 1186.9 [1132.7–1202.3] | 50 [50–50] | 1210.1 [1206.2–1223.1] | 0 [0–0] |
| warm | 1182.2 [1178.6–1194.1] | 50 [50–50] | 1207.1 [1202.3–1215.6] | 0 [0–0] |

Metal newLibrary / render  compute PSO is instrumented, but launches are Mac 0; the cost and difference between the first and second start are unknown. Vulkan cause newLibrary.

## Memory of Ryzen by stages

Serial: n=5; LA1 2.60 [1.57–4.93]. Images in the actual order of the first launch marks; landscape pack/view posted late, after the scripts.  serial is not a speed reference the attached memory pictures are 4.694 [4.373–4.788] with on 10548 [10548–10548] snapshot STARTUP (n=5). In par, their number and time are equal 0.

| Mark | n | malloc in use, MiB | RSS (footprint)field, MiB | GPU pages, MiB |
|---|---|---|---|---|
| session_begin | 5 | 108.52 [101.57–108.59] | 542.40 [542.00–547.20] | 532.00 [532.00–532.00] |
| scripts_vm | 5 | 144.49 [143.49–144.58] | 595.20 [594.10–597.40] | 532.00 [532.00–532.00] |
| world_begin | 5 | 144.50 [143.50–144.59] | 595.40 [594.30–597.50] | 532.00 [532.00–532.00] |
| world_index | 5 | 147.83 [147.82–149.82] | 596.30 [594.70–598.10] | 532.00 [532.00–532.00] |
| world_data_read | 5 | 172.84 [169.05–172.94] | 645.10 [643.60–646.70] | 532.00 [532.00–532.00] |
| voblayer | 5 | 172.84 [168.45–172.94] | 645.10 [643.60–646.70] | 532.00 [532.00–532.00] |
| mesh_chunks_read | 5 | 216.22 [212.86–218.31] | 685.20 [684.00–687.20] | 532.00 [532.00–532.00] |
| world_read_total | 5 | 212.93 [210.10–215.03] | 685.20 [684.00–687.60] | 532.00 [532.00–532.00] |
| physics_static | 5 | 275.97 [275.79–276.16] | 748.70 [746.60–751.70] | 660.00 [532.00–788.00] |
| cloth_surfaces | 5 | 279.48 [279.39–279.56] | 749.90 [749.80–753.30] | 660.00 [532.00–788.00] |
| waynet | 5 | 241.45 [241.37–241.53] | 749.90 [749.80–753.40] | 660.00 [532.00–788.00] |
| vobs | 5 | 369.34 [369.22–369.35] | 831.50 [830.20–835.00] | 660.00 [660.00–788.00] |
| movable_vobs | 5 | 369.69 [369.57–369.70] | 832.60 [831.30–836.10] | 660.00 [660.00–788.00] |
| placed_items | 5 | 371.74 [371.61–371.75] | 838.20 [837.00–841.70] | 660.00 [660.00–788.00] |
| waynet_index | 5 | 372.00 [371.87–372.00] | 838.20 [837.00–841.70] | 660.00 [660.00–788.00] |
| world_end | 5 | 358.15 [358.02–358.15] | 838.20 [837.00–841.70] | 660.00 [660.00–788.00] |
| dialogs | 5 | 368.92 [368.80–368.93] | 856.70 [855.40–860.20] | 660.00 [660.00–788.00] |
| player_postinit | 5 | 383.07 [382.97–383.12] | 857.10 [855.80–860.60] | 660.00 [660.00–788.00] |
| scripts_startup | 5 | 531.53 [531.53–531.57] | 987.10 [985.20–992.30] | 660.00 [660.00–788.00] |
| trigger_start | 5 | 531.53 [531.53–531.57] | 987.10 [985.20–992.30] | 660.00 [660.00–788.00] |
| landscape_pack | 5 | 535.12 [535.12–535.15] | 1000.50 [998.30–1005.60] | 660.00 [660.00–788.00] |
| landscape_view | 5 | 535.12 [535.12–535.15] | 1000.50 [998.30–1005.60] | 660.00 [660.00–788.00] |
| session_end | 5 | 536.66 [534.81–537.42] | 1011.10 [1008.40–1016.40] | 660.00 [660.00–788.00] |
| first_frame | 5 | 546.22 [545.66–546.27] | 1038.50 [1034.90–1042.40] | 788.00 [787.90–915.90] |
| stream_warm | 5 | 595.26 [595.23–595.36] | 1187.70 [1176.10–1195.30] | 788.00 [787.90–915.90] |
| stream_warm_5s | 5 | 587.25 [587.23–587.35] | 1180.90 [1176.10–1191.20] | 788.00 [787.90–915.90] |

Serial, sculptural STARTUP; same n=5 and LA1. Negative value – net release, not negative owner size. Process shots and background releases do not give an accurate attribution of each operation.

| Group | Δ malloc, MiB | Δ RSS, MiB |
|---|---|---|
| script | 67.70 [67.64–67.74] | 60.32 [59.64–60.37] |
| npc | 27.14 [27.11–27.16] | 9.04 [8.89–9.25] |
| model | 17.49 [14.96–21.51] | 20.11 [19.11–28.00] |
| skeleton | 0.36 [0.36–0.36] | 0.10 [0.08–0.14] |
| animation | 41.24 [41.21–41.25] | 38.45 [38.24–38.97] |
| texture | -7.45 [-11.47–-5.19] | 1.09 [1.06–1.12] |
| item | 2.02 [1.99–2.03] | 0.20 [-1.20–0.25] |
| npc_placement | 0.12 [0.11–0.12] | 0.23 [0.22–0.29] |

## Holding CPU Owners

Point stream_warm_5s, serial, n=5; LA1 2.60 [1.57–4.93]. Capacity CPU payload; for runtime Vob — usable size of the dedicated unit of the object itself (includes inline data of the derivative class) plus child-pointer arrays. GPU-buffers/textures are not included here. Alias AnimData count. NPC-model — non-additive subset of all models requested in STARTUP: proxy NPC along with gear and scripting items; it is not an accurate census of only bodies.

| Owner | MiB |
|---|---|
| All right proto/model CPU | 11.774 [11.774–11.774] |
| Among them, those requested in STARTUP | 6.890 [6.890–6.890] |
| Skeletons | 0.338 [0.338–0.338] |
| Animation cache (NPC other models) | 55.160 [55.160–55.160] |
| Runtime Vob object blocks + child arrays | 49.854 [49.854–49.854] |
| PhysicMesh sub Item arrays registered visual | 0.093 [0.093–0.093] |
| Waynet + height/profile payload | 1.513 [1.513–1.513] |
| Visual world source after packing | 2.281 [2.281–2.281] |
| VM: facility, capacity symbols, bytecode | 11.492 [11.492–11.492] |

The sum of non-overlapping meters: **132.50 [132.50–132.51] MiB**, malloc in use: **587.25 [587.23–587.35] MiB**, difference **454.75 [454.72–454.85] MiB** (n=5, LA1 serial higher). The difference is not the exact size of the unknown owners payload and allocator statistics have different boundaries glibc uordblks does not include mmap blocks.

Not fully calculated: dynamic pose/solver and NPC/INpc/inventory allocations, nested strings and maps, values/indices/bounds of VM, internal physics arrays and Jolt BVH/bodies, CPU driver memory and time/background buffers. PhysicMesh-the string counts only sub arrays registered by visual, without movers and Jolt shapes. Vector payload does not include allocator/container overhead. There are no Mac images or footprint/vmmap categories:  ~575 MiB malloc and the path to the footprint goal are not yet closed.

## Animation NPC: run / fly

`streaming-flythrough`: n=5 for each segment, LA1 2.63 [1.71–5.27]. Profile overflow – 0 in all 5.  NPC Cost – elapsed ns employee sum/number of calls updateAnimation; frustum — conservative model sphere in the current camera, without occlusion. Time of verification frustum and the recording of the counters is excluded from the interval NPCbut enters enclosing parallel_animation. This zone also includes melee contacts, interactive animations and logical-body sync,  worker sum and wall are not equal to.

| Segment | Launch animation footage | parallel_animation p50, ms | p99, ms |
|---|---|---|---|
| run | 10125 [10065–10181] | 5.065 [5.030–5.078] | 5.831 [5.668–5.890] |
| fly | 2483 [2459–2495] | 5.062 [5.028–5.092] | 5.697 [5.675–5.891] |

n=5 line-by-line;  LA1, the difference between the averages of individual launches. in/out signifies frustum.

| Segment | Tier | Frustum | NPC cartoon | μm/call NPC |
|---|---|---|---|---|
| run | full | in | 76.72 [76.55–76.82] | 13.786 [13.565–13.919] |
| run | full | out | 260.44 [260.34–260.73] | 13.284 [13.100–13.319] |
| run | simplified | in | 470.79 [470.20–471.03] | 11.918 [11.680–11.967] |
| run | simplified | out | 245.05 [244.62–245.60] | 11.359 [11.192–11.391] |
| fly | full | in | 75.94 [75.72–76.50] | 13.601 [13.401–13.763] |
| fly | full | out | 273.31 [273.22–273.47] | 13.013 [12.854–13.245] |
| fly | simplified | in | 469.90 [468.93–470.23] | 11.880 [11.658–12.073] |
| fly | simplified | out | 233.93 [233.16–234.99] | 11.289 [11.042–11.478] |

ProcessPolicy (n=5 same LA1); complete joint section tier × policy × frustum is stored in `animation.csv`.

| Segment | Policy | NPC framed | μm/call |
|---|---|---|---|
| run | player | 1.00 [1.00–1.00] | 26.773 [26.152–27.382] |
| run | normal | 11.78 [11.39–11.89] | 34.390 [34.009–35.648] |
| run | far | 33.88 [33.60–33.95] | 17.060 [16.848–17.231] |
| run | far2 | 1006.47 [1006.34–1006.66] | 11.821 [11.622–11.860] |
| fly | player | 1.00 [1.00–1.00] | 25.785 [24.979–26.408] |
| fly | normal | 10.58 [10.42–10.88] | 30.706 [30.490–31.309] |
| fly | far | 33.50 [33.27–33.82] | 17.189 [17.118–17.559] |
| fly | far2 | 1007.92 [1007.61–1008.31] | 11.796 [11.573–11.983] |

## Working-8 on Ryzen

Working-8 on Ryzen: n=1; LA1 4.30 [4.30–4.30], one launch, spread not evaluated; cold derived. Geometry/materials are different from orig, so the difference between one working-8 and the median orig is not declared a set effect.

| Load, with | STARTUP, ms | View, ms | Physics, ms | Waynet index, ms | First present, ms |
|---|---|---|---|---|---|
| 7.26 | 1974 | 1671 | 818 | 806 | 1673.1 |

## Mac / Metal

User's admission from 2026-11-03 — LA1 ≤8; before each game, an empty one is required `pgrep -fl Gothic2Notr`.  121 control images, duration of 3616 s; LA1 99.83 [22.34–390.76]. A single tolerance check was performed every 30 s each point. The processes didn't stop. Data: `mac-windows-la8.csv`.

| Point | n | Value / spread |
|---|---|---|
| Cold / warm load and STARTUP | 0 | — |
| First/second Metal start: present, newLibrary, PSO | 0 | — |
| Serial malloc / footprint / proprietorship | 0 | — |
| Warm footprint / vmmap categories | 0 | — |
| Run / fly: tier × policy × frustum | 0 | — |
| Working-8 (disk) | 0 | — |

There was no LA1 ≤8 with an empty one hour pgrep. The games in this series were not launched; n=0 means no measurement, median and spread, not zero cost.

## Tests and unstable launch

- Mac `Gothic2Notr`: conventional assembly and separate binary FRAME_PROFILE + APP_CADENCE — exit 0; conventional binary is restored for load, profile is left for run/fly.
- `python3 scripts/check.py run`: 104 server + 6 scripts = 110 passed, exit 0. New fields, old logs, lack of memory deltas in par and post-load tags in the segment.
- Ryzen `REMOTE_ENV=GOTHIC_DIR=/home/kaifaty/gothic-ai/game ~/.codex/checks/gothic/engine-targets.sh . gothic-worldbase-contract` (separate Mac build, `MAC_BUILD=0`): target passed, exit 0.
- `SCENARIO=load_rewind scripts/ryzen.sh e2e`: repeat after a new partition - 4 checks, 0 failed, exit 0, 46 from the test environment; line loadprobe in game.log — 0. The first run of this test gave timeout (107 c, ~0.98 FPS while waiting for 30 game seconds); one repeat without changing the code. It's excluded from the failures of the temporary failure rule problem. Save Logs – `checks/followup-e2e-{failed,passed}/` under the common NAS root.
- Mac preflight: 121 control shot for 3616 s, exit 75 (allowed pass without playing); LA1 in all the shots above 8. `footprint`  `vmmap --summary` is available: teams have passed on their own support process, but this is not a play point.
- Final Ryzen series 15/15 load probes, 5/5 run/fly, 1/1 working-8 and additional 5/5 placed-items warm completed exit 0. There was no complete e2e regression.

One previous cold (`raw/release-1-cold`) completed the streaming wait timeout: 271 frame per 74 s, exit 1, LA1=3,23 (n=1, spread no). One repeat without changing the code on the same empty derived (`raw/final-1-cold`) passed after 26 s a single replay, exit 0, LA1=2,85 (n=1); he's in the graduation 5 cold. First refusal ruled out as unstable by the rule of the task. The reason for the low staff frequency has not been established and has not been corrected here.

## Data

Nearby [baseline.csv](baseline.csv) (15 of the original orig + 5 placed-items warm + 1 working-8), [placed-items.csv](placed-items.csv) (65 of the subdivision strings) [animation.csv](animation.csv) (160 joint groups), [pipeline-fresh-pair.csv](pipeline-fresh-pair.csv), [cache-files.csv](cache-files.csv), [mac-cache-inventory.csv](mac-cache-inventory.csv), [mac-quiet-windows.csv](mac-quiet-windows.csv) (Early 4), [mac-windows-la8.csv](mac-windows-la8.csv) (New Threshold Watch Hour 8). Zero counts means no calls, empty group cost - no NPC samples, empty field of old magazine - no measurement.

Raw tracks (text):

- `/mnt/shared/gothic-ai/stream-baseline/raw/final-{1..5}-{cold,warm,serial}/game.log` — all lines of the probe, next to events/metrics and test bench parameters;
- `/mnt/shared/gothic-ai/stream-baseline/raw/animation-{1..5}/frameprofile.csv` — each personnel measurement, including joint n/ns;
- `/mnt/shared/gothic-ai/stream-baseline/animation-frame-means.csv` —  mean costs derivatives of each frame;
- `/mnt/shared/gothic-ai/stream-baseline/raw/working-8/game.log`;
- `/mnt/shared/gothic-ai/stream-baseline/raw/placed-split-{1..5}/game.log` — additional warm series with subdivision placed items;
- `/mnt/shared/gothic-ai/stream-baseline/raw/baseline-1-{cold,warm}/game.log` — first pair after assembling a graphic probe;
- `/mnt/shared/gothic-ai/stream-baseline/tables/mac-windows-la8.csv` — logbook Mac;
- `/mnt/shared/gothic-ai/stream-baseline/tables/` — A copy of the small CSV and this report. Diagnostic non-credit series remain in raw with other names.

## Where to find a win

Each prospect is below – **measurement-assessment**, untested win. Ryzen n=5 and LA1 in the respective tables. Mac it only uses new launches with LA1 ≤8; the absence of tolerance is not replaced by old noisy numbers.

| Priority/budget | Ryzen | Mac / Metal | Assumption |
|---|---|---|---|
| 1. Start NPC | VM 931.8 [921.7–939.9] + placement 629.0 [623.0–635.4] ms | VM — (n=0); placement — (n=0) | First, explore VM and placement: lazy resource loading doesn’t take all of it away STARTUP. |
| 2. Placed items | 848.6 [844.7–871.8] MS census 586.0 [580.3–593.2]preparation 253.4 [250.4–267.5] | Stage-- (n=0) ms; squabbling within Ryzen | The basic budget is census/training not adding native body with bandage (3.1 [2.9–3.3] ms). |
| 3. Cache/pipeline | Cold−warm load 1.44 [1.28–1.97] with; graphics post-load 1207.1 [1202.3–1215.6] ms | Cold−warm — (n=0); present — (n=0) ms; render PSO post-load — (n=0) ms | Preserving derivative caches is important for comparison; pipeline cache can speed up the first frame. Post-load time is not included in the objective load ≤4 s |
| 4. Landscape/memory | View 335 [300–379] ms; animation 55.16 and Vob blocks 49.85 MiB | View — (n=0) ms; owners and footprint in the Mac Table | Postponed materials - candidate for time; footprint you should rank for allocator/VM categories, not GPU and malloc separately. |
| 5. Animation of the frame | Run parallel p50 5.065 [5.030–5.078] ms; Full in 13.786 [13.565–13.919], Simplified in 11.918 [11.680–11.967] µs/NPC | Run/fly —  Mac table; with n=0 cost unknown | LOD may reduce the work outside frustumbut worker sum and wall parallel_animation equal; it's a frame budget, not load/footprint. |

CPU payload startup-model 6.89 [6.89–6.89] MiB and all animation cache 55.16 [55.16–55.16] MBS are not promised savings Mac footprint. On Ryzen difference malloc/payload 454.75 [454.72–454.85] MIB stays undisassembled and not equal to the exact amount of unknown owners. Limitations of the logical body 6e remain in force. No optimizations from the study are included in this PR.

Open: Mac and its allocator categories play numbers after admission LA1 ≤8; further attribution CPU/driver/Jolt allocations.

## Census cache (line 2)

The result of the census of placed items is made in a derivative cache at Ryzen stage placed items **847,9 [843,4–862,3] → 273,3 [270,5–277,2] ms**, load **6,38 → 5,78 with** (n=5, off → warm). Key, reconciliation, save and Mac - in [census-cache.md](census-cache.md).

## Cash piplins

Item 2 of the study table is done, details and all launches are in [pipeline-cache.md](pipeline-cache.md). Ryzen, `orig:NEWWORLD:par`, the warm derivatives of the world's caches n=5 on condition, median [min-max]:

| | Off | Cold | Warm |
|---|---|---|---|
| First present after load, MS | 1193.6 [1135.1–1213.6] | 1211.7 [1202.6–1226.6] | 149.3 [148.1–153.0] |
| Load, with | 6.45 [6.38–6.85] | 6.45 [6.35–6.87] | 5.23 [5.05–5.53] |
| Graphics  10 after load, ms (50 pc.) | 1218.6 [1205.0–1236.5] | 1234.7 [1226.1–1249.5] | 62.5 [60.8–63.0] |
| Compute end of load, ms (97 pc.) | 2703.5 [2681.2–2734.4] | 2700.5 [2693.7–2783.7] | 175.2 [170.5–179.2] |

Load the world loading is reduced because the background compilation of compute shaders is waiting for the world to load. On Mac with a warm Metal system cache, piplins and so are tens of milliseconds; main article there translation SPIR-V → MSL, ~0,3 from start to start. The archive doesn't take it down.

## LOD animations outside the frame (line 1, part 1)

NPC outside frustum and shadow solve pose once in 4 frame; delayed ~344 NPC per frame. Ryzen 5+5: `parallel_animation` mean run 5,14 → 4,63 ms, p99 frame run 15,49 → 14,37 ms fly 16,12 → 15,49 ms. The day without a window coincided with the whole off. Measurements, readers of postures and view - in [anim-lod.md](anim-lod.md).
