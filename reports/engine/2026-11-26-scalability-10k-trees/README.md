# 10 000 oils throughout NEWWORLD with ray tracing

26 november 2026. RTX 3080 10 GB, Ryzen 3950X. The engine downloaded all 10 000 placements. On a deck overlooking the sea, a P50 frame took **10,90 ms**, among the fir trees on the farm alley — **12,32 ms**. The distance frame limited CPU. Near active time, CPU is still close to the full frame, and GPU occupied 11,54 ms when booting 97%. The stock up to 8 ms is exhausted in both types.

## Two fixed species

| Type | Frame P50 / P95, ms | GPU P50, ms | Active CPU P50, ms | SM P50, MHz | GPU utilization P50 | Staffing |
|---|---:|---:|---:|---:|---:|---:|
| Deck, look at the sea | 10,90 / 12,85 | 3,52 | 10,87 | 1590 | 38% | 909 |
| Alley, look along the forest | 12,32 / 13,71 | 11,54 | 12,23 | 1830 | 97% | 804 |

Warming up 52 from the ship, after teleporting another 32 from the farm. Each species is given a 10,25 s. First 250 ms of each window are cut off. The frame is measured between the beginnings of neighboring sent frames, active CPU is the sum of the intervals of attempts per frame minus fence poll, limiter and upload wait. This interval may include crowding out the flow and other expectations. Each frame has a GPU measurement. Each window had a 10 frequency reading SM.  FPS is off and its median time is zero.

| Counter | Away | Closer |
|---|---:|---:|
| Main type clusters/mullets after cut-off, P50 | 157 / 285 | 4 396,5 / 26 176 |
| Of these, clusters/mellets of crowns with a flag BK_CANOPY, P50 | 1 / 24 | 394 / 9 456 |
| Hierarchy of firs, nodes / triangles of branches, P50 | 40 896 / 196 232 | 834 277,5 / 4 416 620,5 |
| Objects with selected geometrical L0 / L1 / L2 / L3 / L4, P50 | 0 / 0 / 59 / 381 / 13 | 34 / 94 / 348 / 1 435 / 69 |
| Impostors filed after a frustum test, P50 | 10 | 804 |
| Vulkan draw / compute dispatch framed, P50 | 103 / 83 | 161 / 84 |
| New TLAS builds/dirty RT slots, the amount per window | 0 / 0 | 0 / 0 |
| VSM, occupied pages from 4 096, two pictures | 269, 269 | 434, 423 |
| VSM, posted page records, two pictures | 95, 95 | 152, 153 |
| VSM, pairs of meslet-page from 524 288, two pictures | 8 196, 8 201 | 222 010, 215 821 |
| Transfer of changes to the total instance storage, byte/frame, P50 | 209 328 | 477 218 |
|  instance storage growth / modified bindless slots, amount | 0 / 0 | 0 / 0 |
| Reading/uploading/posting textures, amount | 0 / 0 / 0 | 0 / 0 / 0 |

For draw and dispatch, the valid areas of each frame in the Vulkan GPU CSV. The total column of the CPU profile for dispatch in this build is always zero.  BK_CANOPY groups and separate rendering of branch hierarchy have their own counters. Number of submitted impostors and number of objects by geometric LOD measured at different stages. The exact number of unique firs that fell into the final pixels, the profile does not record.

**Cost of sustainable staff.** When moving from deck to forest, GPU added 8,02 ms.  G-buffer had 0,15 → 3,41 ms to render VSM — 0,14 → 2,70 ms  GI — 0,39 → 1,41 ms. Number of triangles of branches increased by 22,5 times. On CPU geometric levels have been prepared 3,03 → 3,44 ms, all preparation of the world in front of the cadre, including this work 5,91 → 6,39 ms. Near load GPU is almost complete, active CPU is longer than GPU at approximately 0,69 ms. The contribution of the trees itself to the CPU of the frame cannot be distinguished from comparing two different places without a control run with the same cameras.

**When loading and moving.** Before the first window, 338 assemblies of TLAS, 117 895 changes in RT slots and 138 magnifications instance storage. As the engine grows, it sends the entire CPU buffer every time. The total growth counter was 1 197 425 600 byte at a maximum size of one copy of 11 449 600 byte. Total growth zone time 357 ms, maximum 6,05 ms per attempt. For the transition between the windows, 15 assemblies of TLAS, 1 274 changes RT slots 83 Texture Publishing and 8 024 Corrected Slot bindless. By the end of the second type of warming up, this work was completed. In the cold part of the magazine, video memory usage reached 7 094 MiB with a budget of a 8 902 MiB. This is a separate indication for the entire process.

**Capacity.** InstanceStorage outputs blocks with 64 byte alignment and rounds the GPU buffer to 4 KIB. One spruce has two initial mixings. For their two base InstanceDesc on 10 000 resident fir trees, you need 1 280 000 bytes before taking into account transition levels and other objects. Team identifiers and bucket have 16 bit. The same mix and materials use common commands. For RT, slots grow dynamically, BLAS initial mixes are reused. The latest RT scenes in front of the windows contain 41 288 and 40 987 occupied slots of the whole scene, size TLAS 16 823 424 byte. In VSM, the worst picture inside the windows was taken by 42,35% of the pair capacity. In all four images, the number of pages and pairs that were pushed out is zero. Observations confirm operation with 10 000 placements on this route. The upper limit of the number of trees and the case of simultaneous visibility of all 10 000 remain open. [InstanceStorage](https://github.com/kaifaty/GothicAI/blob/8fe6f60391d26cef32ee4bed393e176cd0a7c97d/OpenGothic/common/graphics/instancestorage.cpp) · [RT-scene](https://github.com/kaifaty/GothicAI/blob/8fe6f60391d26cef32ee4bed393e176cd0a7c97d/OpenGothic/common/graphics/rtscene.cpp)

**Publication of the composition.**  4 × uint32 per instance gives 160 000 bytes in one publication of 10 000 records in the experimental branch Tree Nanite. The measured assembly uses coverage LOD and TreeBoughRender. He's eight uint32 in the main record of the resident crown, additional tables, history coverage and aggregate data. When changing the composition, it overspends and sends data. The separate time and number of bytes of this operation, as well as the frame-by-frame transitions of VOB residency, are not in the recorded profile. Therefore, the 209/477 KB in the table refers only to the general instance storage. [Implementation of the measured version](https://github.com/kaifaty/GothicAI/blob/8fe6f60391d26cef32ee4bed393e176cd0a7c97d/OpenGothic/common/graphics/treeboughrender.cpp#L188)

## Location and conditions

All 403 GLB baseline used NEWWORLD. Their hashes matched Mac and Ryzen. For five chunks, the content layer provided a replacement. The boundaries of effective mix horizontally in meters were X −559…996, Z −820…886. The 2 959 rectangle of dry waypoints occupies only 985 × 911 m and covers part of the island. For trees, all open land was taken into account, including slopes behind routes NPC.

The generator searches for the upper surface in XZ by the triangles of all chunks crossing the point. It skips vegetation geometry and only accepts the top material ground or rock. Water, roofs and other overlapping surfaces exclude space. As in fir_set, the barrel is the lowest of the permissible heights in the center and four points in 50 cm around. For dry points, the area estimate is equal to 0,78 km². On the square grid with jitter at step 15 / 10 / 9 / 8 m obtained respectively 3 461 / 7 772 / 9 635 / 12 144 dry points to slope filter.

In agreement with the leading used triangular grid with a step 8,5 m and displacement to 15,3 cm on each axis, seed 26112026. From 12 447 dry points selected 10 000 with the lowest slope, maximum slope 50,0°. From the nearest neighbor at least 8,13 m, median 8,35 m. Busy 268 chunks on 64 m. Landing limits X −425…978, Z −681…865 m. An open dry surface serves as a geometric assessment of suitability. The passability and accessibility of each slope for the hero were not separately checked. [Generator](scatter.py)

The content copy is replaced 1 024 test-tree 10 000 oil OWN_TREE_FIR_A_4 non-collision. The original GLB crown-fix, four geometric LOD,  X4 impostore and hierarchy of 8 848 nodes and 7 175 source cards. Complete GLB contains 6 422 of the cortical triangle and 38 745 of the branch triangles. SHA-256 meshes.json equal to `56a9984155d87251d03e285b1ed21fe300007980743b307bd67c9a89b91a4b42`, the landing layer — `c5452369223ede5c272f193e0232e76e7f7cc74e491bab7ff390f88a848a3b3d`.

The distant camera in engine coordinates (cm) - (−10731, 1194, −19296), the near — (57109, 2114, −11889). From the hero on the ship to the nearest spruce about 61 m, in a radius of 60 m near the alley 173 spruce. Both the hero and the camera positions are confirmed by the events of the test bench.  RT, GI, coverage LOD, HiZ history, tree bough LOD, VSM and VSM_STATS=1. When reading VSM meters, the engine waits every five seconds GPU. Mode Vulkan, IMMEDIATE, TAAU 1280×720 → 2560×1440, GOTHIC_AI=0, JIVAT_RENDER_PIPELINE=0. A ready-made profiled Linux assembly of the main 8fe6f6039 commit from the previous measurement was used coverage LOD. SHA-256 binary `37950b4cbafb9df15ad1155e0d0d2cfd65b419f1c478caac4d6a7a5a31021335`.

## Verification and archive

| Application gq quiet | ID | Waiting | Busy with archiving | Outcome |
|---|---|---:|---:|---|
| Smoak in the woods | `870104b5bf19` | 0,24 s | 35,08 s | Code 0, layer added 10 000, 87 sent frames in the control window |
| Two measuring windows | `86b06db1b881` | 0,26 s | 117,32 s |  0 code, both windows complete, OOM 0 |

Total 2 min 32,41 with a busy resource and about 0,50 with a wait. No reassembly required. Game copy and separate catalogs cache and base-store are on Ryzen in `~/gothic-ai/scalability-10k-trees/`. Archives in the vault — `/mnt/shared/gothic-ai/scalability-10k-trees/`.  `smoke/tree-cost.json` contains all positions and turns, `measure/` - route, frame-by-frame profile and measurements GPU, `queue.jsonl` - receipts, `summary.json` - numerical summaries. Engine warnings about missing source world resources encountered when booting. The layer and hierarchy of the studied spruce successfully loaded.
