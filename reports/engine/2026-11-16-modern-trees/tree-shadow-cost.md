# Why the Expensive Shadows of the Forest and What to Check Out

 2026-11-20 scouting for [step 1 tree plan](../../../docs/trees-plan.md#plan). Standard of view — [shadow-taken](tree-shadow-level.md#coupled-footage). Data — [variant 1 step-measurement 3](tree-optimization.md#total-step-measurement-3-2026-11-20). This study used code and archive, game budget and queues — 0.

From the forest the very passage of the depth of the sun. On the pass of the hero, the lamps give only 3,7 % of pairs. Outside, the atlas records are more, and the steam and time of drawing less. The first candidate is to check how much work is removed by lowering the boundary of the total GLB shadow, and in the same test to get a breakdown by geometry. If the near GLB is a narrow part of the load or the shift is visible, the next candidate is to cut down the depth of the receivers inside the light page. [Archival data](#baseline-data), [measure](#what-to-do-first).

## What is 4,70 and 3,66 ms

### Time GPU

Average in personnel, MS. Label times may overlap. The price of the forest is compared to the previous `C` control without an array of fir trees, as in the general measurement. [Initial CSV and control](#baseline-data).

| Mark | Inside | The hero's passage | What's being done |
|---|---:|---:|---|
| `VSM-rendering` | 4,697 | 3,660 | Cleaning the depth of the atlas and indirect renderings of solid and alpha test materials, sun and lamps in one aisle. |
| `VSM-visibility` | 0,333 | 0,359 | Selection of clusters, two-phase selection of mellets, packing pairs by command. |
| `VSM-pages` | 0,134 | 0,237 | Resetting tables, selecting lamps, marking receivers from G buffer. |
| `VSM-pages-epipolar` | 0,023 | 0,024 | Fog marks. |
| `VSM-pages-alloc` | 0,029 | 0,033 | Grouping, list and layout of the atlas, grouping in stripes. |
| `VSM-epipolar-fog` | 0,018 | 0,017 | Reading the finished shadow with fog. |
| `DirectSunLight-VSM` | 0,618 | 0,599 | Lighting with reading of the finished depth, separate label. |

Label and command code — [renderer_vsm.cpp](../../../Jivat/common/graphics/renderer_vsm.cpp#L105-L210), [drawcommands.cpp](../../../Jivat/common/graphics/drawcommands.cpp#L619-L717), [sunshine](../../../Jivat/common/graphics/renderer.cpp#L1384-L1387), [foglight](../../../Jivat/common/graphics/renderer_sky.cpp#L242-L256). In `VSM-rendering`, the wind deformation of the tree is counted anew at the tops of each pair if the wind weight is non-zero. Triangles are cut in a rectangle of recording, fragments of needles pass the alpha test. CSV does not divide the interval into cleaning, tops, cut-offs and pixels.  `vertex_ns` and `fragment_ns` are zero in measured strings, so the fractions of the operation of these stages are not calculated from them. [Atlas feed](../../../Jivat/shader/materials/main.vert#L129-L189), [wind](../../../Jivat/shader/materials/vertex_process.glsl#L248-L261), [alpha-test](../../../Jivat/shader/materials/main.frag#L1160-L1179), [archival GPU CSV](#baseline-data).

### Records and pairs off-screen

Records and pairs - average, in brackets minimum - maximum. Group pairs – average, rounded to a whole pair. `m` — MIP of the Sun Page, `L` in the Journal – a basket of lamp faces by the distance of the camera to the lamp.  GLB level of firs is a separate sign. [Couple classes in shader](../../../Jivat/shader/virtual_shadow/vsm_common.glsl#L28-L42), [choice GLB](../../../Jivat/common/graphics/meshlevels.h#L106-L115), [journal-line](#baseline-data).

| Type | Staffing | Sun recordings | Requested lamp faces |  = demand filed pairs | Sunshine m0–4 | Sun m5 and Coarser | Lamps |
|---|---:|---:|---:|---:|---:|---:|---:|
| Inside | 490 | 204,3 (193–216) | 0 | 382 607 (370 227–396 622) | 254 116 | 128 491 | 0 |
|  30 m | 780 | 159,4 (157–163) | 56,6 (52–62) | 70 302 (69 060–76 767) | 5 176 | 56 534 | 8 592 |
| With 100 m | 866 | 320,0 (314–327) | 18,3 (16–24) | 55 065 (52 837–65 324) | 23 551 | 28 158 | 3 356 |
|  300 m | 952 | 124,2 (122–127) | 101,1 (95–107) | 80 854 (79 643–82 299) | 5 521 | 64 210 | 11 122 |
| The hero's passage | 530 | 164,8 (74–228) | 8,4 (0–19) | 239 940 (143 148–317 899) | 170 346 | 60 767 | 8 827 |

- Inside, m0 and m1 dial **212 189 steam**, on the pass **126 495**. On average, the requested recording of the sun accounts for **1 873** solar pairs from the inside, **1 402** on the aisle and **162** with 100 m. It's the ratio of pairs and records. The price is related to how much geometry gets into each record, especially in the small mips that are needed, including near receivers. One tree is fed into each suitable entry. The frame correlation between the number of pairs and the `VSM-rendering` interval is 0,81 from the inside and 0,94 on the pass. This is a connection with the load, from it you can not derive the price of an individual pair. [CSV magazine](#baseline-data), [cluster-sheet](../../../Jivat/shader/virtual_shadow/vsm_visibility_pass.comp#L228-L283), [smack-off](../../../Jivat/shader/virtual_shadow/vsm_cull_meshlets.comp#L72-L140).
- The Sun m5 and coarser gives **33,6 %** of all pairs inside and **25,3 %** on the pass. Fog selects mip from m0–8 by position as sun. Surfaces also mark rough mips, by derivatives and position. The journal does not store the source of the mark. In the previous diagnosis in the full forest, the main share of m5–8 marks was fog. [CSV magazine](#baseline-data), [fog-page selection](../../../Jivat/shader/virtual_shadow/vsm_fog_shadow.comp#L33-L37), [page-size](../../../Jivat/shader/virtual_shadow/vsm_mark_pages.comp#L162-L177), [prediagnosis](shadow-flicker.md#view-and-price-in-full-forest).
- On all **3 618** frames, the amount of baskets is the same as `drawn`, and `drawn = demand = admitted`. No loss of candidates, basket cut or `spilled`. The peak from the inside is the **75,6 %** limit **524 288**. The former cause of black blinking – overflow, old pairs in slots and changing the tolerance of stripes – explains the requirements for stability, and the current price is paid by the real-fashioned geometry. The vapor counter is removed after packaging, before dawn. [Log](#baseline-data), [limit](../../../Jivat/common/graphics/drawcommands.h#L19-L22), [packaging](../../../Jivat/shader/virtual_shadow/vsm_pack_draws.comp#L60-L82), [blinking](shadow-flicker.md#third-circle-rhythm-in-4-frame).

### What you can't see in the archives

| Question | What is known and what kind of counter is needed |
|---|---|
| How many physical pages were requested, highlighted and rendered | In the table above `pageListCount − pageOmniCount` and `pageOmniCount`. This is a request for rectangles after the sun is grouped and a request for lamp faces. A rectangle may have several pages, the edge of its size. `pageCount` after posting - top index of the list, `pagePlaced` - number of posted records before the merger.  `frames` Archives do not display `pagePlaced` and sizes.  `JIVAT_VSM_STATS=1` displays posted and lost records, but reads them with waiting for GPU and without counting tiles. Consider unique virtual **up to** grouping marks, dedicated **with** allocaation physical tiles, valid **after** fusion rectangles. After packaging, mark the records with the served pairs and sum up their area in tiles separately from empty ones. For the actual recording of depth, you need a counter of empty tiles after raster. It's different. [List](../../../Jivat/shader/virtual_shadow/vsm_list_pages.comp#L42-L95), [placement](../../../Jivat/shader/virtual_shadow/vsm_alloc_pages.comp#L31-L54), [merger](../../../Jivat/shader/virtual_shadow/vsm_merge_pages.comp#L78-L107), [periodical](../../../Jivat/common/graphics/renderer_vsm.cpp#L214-L244), [frame-out](../../../Jivat/common/graphics/renderer_vsm.cpp#L359-L364). |
| How many triangles of shadow |  `frameprofile.csv` has **27,81 / 18,42 million** inside and out, it’s the `CLIPPING_INVOCATIONS` of the whole frame.  GPU CSV has a tag time, no number of primitives. Rough top for *primitives VSM* in the middle pairs is **24,49 / 15,36 million**, at the maximum **64** primitive per mellet. Summarize the actual number of primitives from packaged indices on served pairs, excluding finishing and omissions. To evaluate raster keep separate the number of primitives and coverage. [CSV](#baseline-data), [request Vulkan](../../../Jivat/lib/Tempest/Engine/gapi/vulkan/vcommandbuffer.cpp#L40-L50), [request-type](../../../Jivat/lib/Tempest/Engine/gapi/vulkan/vcommandbuffer.cpp#L96-L107), [smack-line](../../../Jivat/common/graphics/mesh/submesh/packedmesh.h#L24-L28), [number of primitives in indexes](../../../Jivat/shader/materials/main.vert#L242-L258). |
| How many pairs and triangles give near firs, the rest spruce, earth and other meddlings | Geometry shares unknown. `mesh_level0`…  `main_canopy_*` measures the main view. `BK_CANOPY` it's a needle marker, and the wood doesn't fit in that class. Mark spruce A by the initial mix together with wood, separately write the height in the norm 1080p, side of hysteresis and selected GLB. Relief to allocate in the cluster without an instance, the rest is left as a separate class. We need to break down pairs and primitives by these classes and by mip/light. The near branch takes GLB images, that is, L0 from nearby firs in the measurement. In the **800–880 px** band, one screen size allows two results depending on the past frame. [Selection and counters of the main type](../../../Jivat/common/graphics/visualobjects.cpp#L1023-L1112), [crown-counter](../../../Jivat/shader/materials/visibility_stats.comp#L57-L72), [hysteresis](../../../Jivat/common/graphics/meshlevels.h#L106-L115). |

This breakdown can be removed in **one-way**, along with the pilot threshold below. Save the class from the cluster selection to the pair deployment, sum up after `vsm_pack_draws.comp` by GPU groups, read along with `VsmHeader` by the frame slot. Intermediate counter mark as "from the surface / from the fog / both" before grouping. In the profile, use the total ID of the frame for tags and meters. Triangles to remove for diagnostic frames and output separately the time of diagnosis. For the number of useful pairs trace to the submitted list: one common atom for each pair will change the price. [Packaging point](../../../Jivat/shader/virtual_shadow/vsm_pack_draws.comp#L60-L82), [group-based](../../../Jivat/shader/materials/visibility_stats.comp#L53-L78), [post- fence](../../../Jivat/common/graphics/renderer_vsm.cpp#L290-L317).

## The sun is redrawn every frame

Each `drawVsm` call cleans the table, receiver depth and counters, queries and places records again, selects geometry. At the beginning of the passage, the raster atlas is cleaned in **0**. `Preserve` means saving the pass result for its consumers, and loading the depth is given as `Clear`. From the last frame is taken mask admission baskets for overflow hysteresis. The still scene has the same path. [Resetting the table and moving the mask](../../../Jivat/shader/virtual_shadow/vsm_clear.comp#L19-L54), [frameplay](../../../Jivat/common/graphics/renderer_vsm.cpp#L177-L210), [semantics](../../../Jivat/lib/Tempest/Engine/gapi/abstractgraphicsapi.h#L380-L387).

Future cache has three reasons for redrawing:

- **Camera and light.** `Camera::mkViewShadowVsm` subtracts the camera's unfixed target across all axes. The sun turns with game time. The stable address should be the world coordinate of the page of each mip, with a consistent depth matrix, including when the coordinates start shifting. The camera opens new pages and changes their set. The turn of the sun changes the depth of the entire grid. You can start with the exact coincidence of the direction, separately check the price of live watches. Quantization of turn requires checking the step movement of the shadow and peaks when changing the grid. [Matrix](../../../Jivat/common/camera.cpp#L441-L485), [time and light](../../../Jivat/common/graphics/sky/sky.cpp#L89-L123), [challenge](../../../Jivat/common/graphics/renderer.cpp#L568-L570).
- **Geometry.** Movement, appearance and disappearance require disabling old and new coatings. Even with a fixed matrix, the shader wind changes the depth of the tree. Attenuation is already common for the picture and shadow, depending on the main camera. When all weights are zero, the tree is in a resting position, but the transition to and exit from this area changes the depth.  GLB also changes depth without moving the matrix. The cache needs a separate sign of changing the shadow range: the generation of the history of the main species increases when the range of the picture changes, and the shadow range is recorded separately. [Weight of wind](../../../Jivat/shader/materials/foliage_tree.glsl#L59-L85), [shadow-top](../../../Jivat/shader/materials/main.vert#L158-L186), [level-up](../../../Jivat/common/graphics/visualobjects.cpp#L1077-L1104).
- **Receiving markings.** The old page could have missed the flap, which was completely behind the previous receivers. A new, more distant receiver on the same page needs its shadow. Cache statics should contain the full permissible depth of the page or be accompanied by a range for which it is full, with redrawing when it is expanded. Stripes and squares - the form of grouping the current frame. Reuse should be checked by individual pages, taking into account the neighbors of the filter, level change, upload and jump camera. [Depth of receiver](../../../Jivat/shader/virtual_shadow/vsm_mark_pages.comp#L34-L45), [cut-off](../../../Jivat/shader/virtual_shadow/vsm_visibility_pass.comp#L210-L225), [filter](../../../Jivat/shader/virtual_shadow/vsm_sun_shadow.glsl#L67-L92).

Lamp cache experience shows infrastructure price. The pilot didn't enter main. The `GPU_SKIP` subtraction attributed the rendering savings to PCSS because without a page the filter used to come out. On Mac, straight intervals gave **1,72 → 1,79 ms** for page passages, the second pass cost **0,73 ms**, of which about **0,45 ms** is the constant atlas operation. On Ryzen, total mutex and sphere collection yielded around **+1,6 ms** by frame. For the sun, we should separately consider overused, corrupted and re-painted *pair*, copy price and GPU selection and growth CPU. Collect changes from data already updated, without common mutex, complete bypassing trees on CPU for cache and copying the entire atlas. Cash lamps solved and his reason for the reset — animated radius of the face. [Why the lamp cache is not drained and where the numbers are taken](../../render-features/2026-11-04-vsm-cache/why-slower.md), [step 2b and magazines](../../render-features/2026-11-04-vsm-cache/step-2b.md), [first-hand](../../render-features/2026-11-04-vsm-cache/README.md).

## Measures

### Near-term boundary of the full GLB

> **Amendment 2026-11-20.** The direction in this section is confused. The rough shadow level enters below the threshold, so 600/660 px expands the full grid area and adds pairs, rather than removes them: +21,71 % score from the inside and +44,69 % score on the aisle. The job is only removed by a higher threshold. [Sample and counters](#600-px-threshold-sample-and-pair-breakdown).

- **Change of small size.** In `MeshLevels::pickShadow`, check **600/660 px** instead of **800/880 px**, keeping the rough scale steps and hysteresis **1,1**. To diagnose, record height and GLB at the selection point `visualobjects.cpp`. Sun, lamps and backup shadow path read the overall range. In the pilot with the hierarchy there is a transition to `visualobjects_levelband.cpp`, its effect is evaluated separately, in the measurement of the 3 step, the pilot is turned off. [Current choice](../../../Jivat/common/graphics/meshlevels.h#L106-L115), [filing-place](../../../Jivat/common/graphics/visualobjects.cpp#L1049-L1104), [pilot-lane](../../../Jivat/common/graphics/visualobjects_levelband.cpp#L48-L69), [measurement configuration](tree-optimization.md#total-step-measurement-3-2026-11-20).
- **Evaluation.** For A's fir L0 → L3 changer **882 → 111 smacklet** and **45 167 → 5 639 triangle** tree-cut. In the previous reprojection of the same depths, a complete rejection of the near-rule gave **83 414** pairs of savings from the inside and **43 421** on the pass (hybrid minus independent scale). This is an estimate for old frames without fog and lamps. A decrease in only part of the range will affect a smaller group of firs, and the shape of the spheres and the number of intersections change. The percentage of affected couples in this archive is unknown. [Level analysis and archival reprojection](tree-shadow-level.md#discussion), [geometry](../../../docs/trees-plan.md#numbers-on-2026-11-20).
- **View and reception.** Following the example of spruce A and the previous camera, the transition will shift from about **18,7 up to 24,9 m** to the center of its box when removed, when returned, from **17,0 up to 22,7 m** (estimated by the inverse proportion of the distance height). The user will see the difference in the gaps under the paws, on the ground, trunks and on the hero in the transition lane. When the sun is low, the shadow of the spruce from this band can lie at the feet. Check the pair on a fixed tick and move across both borders in both directions, with wind and low sun, plus a night at the lantern on a general scale. Accepts a host with a user. [Height formula](../../../Jivat/common/graphics/meshlevels.h#L88-L103), [fir-tree and the old threshold](tree-shadow-level.md#discussion), [past-pair](tree-shadow-level.md#coupled-footage).

### Sun-shaped cutting through the depth of the damper

- **Major change.** In `renderer_vsm.cpp`, first draw a steady early set to current pages. Build a pyramid of depth with the boundaries of tiles or rectangles, in `vsm_visibility_pass.comp` to check the projections of firs, and in `vsm_cull_meshlets.comp` - also the mellets of the remaining clusters. Use conservative whole rectangle coating and the nearest depth of candidate damper against the furthest depth of all coated texels (minimum for reverse depth). Background and needle holes are retained. Like in 3b the last winner only determines what to draw first, the current depth decides what to shoot.  `DrawCommands::visibilityVsm` order, early draw, pyramid construction, and later addition of the same wind, alpha test, and displacement rule. `pageHiZ` it's now storing the depth of the receivers from the camera and the fog, and it's not good for this test. [Current HiZ VSM](../../../Jivat/shader/virtual_shadow/vsm_visibility_pass.comp#L194-L225), [routine VSM](../../../Jivat/common/graphics/drawcommands.cpp#L619-L684), [main 3](tree-hidden.md#step-3a-whats-built), [main 3b](tree-hidden.md#step-3b-whats-built).
- **Evaluation.** If the pyramid sample shows overlapping of a quarter of solar pairs, it is about **96 thousand.** of the removed pairs from the inside and **58 thousand.** on the aisle before deducting the price of the early phase. The real share is unknown. The proportion of closed firs of the main chamber is not transferred here: the trunk closed for the hero casts a visible shadow. Adding depth throughout the atlas or early drawing of almost all fir trees can eat the winnings. [Number of solar pairs](#records-and-pairs-off-screen), [price-price](tree-hidden.md#the-price-of-a-step-3).
- **View and reception.** Compare the atlas in the coordinates of virtual pages with the standard of the full current frame with the same camera, wind, light and markup. No loss of conquering depth or shadow at the borders. The winnings are calculated by the sum of new early work, pyramid, late selection and drawing, as well as by frame. In the clip, go through the overlaps, turn and jump of the camera. Checking the entire area separately catches a false cut-off on the hole or on the next page. [Acceptance 3b](tree-hidden.md#verification-of-implementation), [UE 5.1](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-5.1-release-notes?application_version=5.1#:~:text=Implemented%20and%20enabled%20two%2Dpass), [UE 5.2](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-5.2-release-notes?application_version=5.2#:~:text=Improved%20the%20Virtual%20Shadow%20Map%20HZB).

### Static cache, moving eat separately

- **Major change.** In `camera.cpp`, `renderer_vsm.cpp` and placement shaders, anchor world pages and highlight redrawable tiles. Keep the static depth of land, buildings and distant fir trees in a resting position. Dynamic flaps on top of it update to the current depth. Need a separate classification of the coating of old and new frames from the layer of visual objects, cleaning of changed tiles, combining the back depth with a maximum and skipping selection for valid tiles. Start with an active attenuation. Earlier attenuation only for the shadow makes sense if the far branch and its receiver estimate of the shift is less than a noticeable fraction of the texel. Updating through the frame requires an already working cache and a stored far layer. Alternate *stable-page* groups so as not to drop half atlas synchronously. The movement in each second frame should be compared with smooth attenuation, which does not have a regular pause. [Current atlas](../../../Jivat/common/graphics/renderer_vsm.cpp#L88-L111), [team](../../../Jivat/common/graphics/drawcommands.cpp#L619-L717), [posture](tree-wind.md#4-distance-attenuation), [separate-cache UE5](https://dev.epicgames.com/documentation/en-us/unreal-engine/virtual-shadow-maps-in-unreal-engine#separate-static-caching).
- **Evaluation.** If half of *solarium* is a valid static, the **191 thousand/ 116 thousand.** pairs will be shot from inside and on the aisle. If the same group remains dynamic and updated through the frame, you get about **96 thousand/ 58 thousand.** pairs on average before copies and mergers. It's a conditional calculation. The proportion of suitable statics and hits in the cache when walking and living sun is unknown. Additional full-size D16 layer – **128 MiB** without metadata and compression (assessment by atlas size); the separate tile memory may be smaller, it must be counted. [Paired data](#records-and-pairs-off-screen), [format](../../../Jivat/common/graphics/renderer.cpp#L51-L61), [satin](../../../Jivat/common/graphics/renderer_vsm.cpp#L88-L95).
- **View and reception.** Precise reuse check pairwise with the current render, including the appearance of a distant receiver in an already known page, changing GLB, exiting the zero wind, removing the tree and changing the direction of the sun. When deferring dynamics, look for rhythmic tremors, seams between adjacent tiles, delaying a long shadow near the camera. Record hits and causes of reset by page and pair, p95 when updated, full CPU times and GPU. Without a net gain in continuous passage, the static cache is suitable only for standing species. [Lamp cache traps](../../render-features/2026-11-04-vsm-cache/why-slower.md), [strain-range UE5](https://dev.epicgames.com/documentation/en-us/unreal-engine/virtual-shadow-maps-in-unreal-engine#disabling-mesh-deformation-at-a-distance).

### Far L4 and Shadow Imposer

- **Change of change.** The shadow already takes L4 at the rough far threshold **400 px** with hysteresis and leaves the last GLB when the image became an imposter. So it makes sense to test L4 earlier in a limited range, for example only in rough sun records where the tree is small in shade texels. This is the middle edit: the range must be selected from the record in `vsm_visibility_pass.comp` and use the same in checking spheres, counting and recording pairs in `vsm_cull_meshlets.comp`. Imposter – a separate, larger editing of `DrawCommands`, packaging and shaders of materials. You need orientation to light, the choice of view in the direction of the sun relative to the tree, alpha and depth from the satin. The current imposter base faces the camera, although the depth is already baked and restored to the pixel. A simple camera-oriented card would give a shadow twist with a camera. [Scale](../../../Jivat/common/graphics/meshlevels.h#L106-L115), [GLB imposter](../../../Jivat/common/graphics/visualobjects.cpp#L1010-L1013), [base](../../../Jivat/shader/materials/impostor.vert#L14-L27), [depth-atlas](../../../Jivat/shader/materials/impostor.frag#L76-L105).
- **Evaluation.** L3 → L4 changes **111 → 26 smacklet** and **5 639 → 1 408 triangle** spruce A on the entire record, before checking the spheres. For an already distant L4, one card gives **2 triangle** instead of **1 408** before the cut-off, if it passes in its entirety, but can cover more pixels and read the depth atlas on each card. The proportion of such pairs will show the counter. On the outside, `VSM-rendering` already yields less **+1 ms**, so a purely long-range measure is hardly the first for an inside target. [Meshlets](tree-shadow-level.md#discussion), [triangle](../../../docs/trees-plan.md#numbers-on-2026-11-20), [square](../../../Jivat/shader/materials/impostor.vert#L13-L15), [measurement](#baseline-data).
- **View and reception.** Compare distant shadows on the slope, the lumens of the crowns, the shadow at different depths and the passage of a long shadow through the near receiver. When switching on the mipe, check the filter at the border and no jump when turning the sun; imposter still has a junction of atlas angles and the appearance near. Compare pure times and pairs by mip with the same alpha cover. [Guerrilla](https://media.gdcvault.com/gdc2018/presentations/gilbert_sanders_between_tech_and.pdf#page=83), [Croteam](https://media.gdcvault.com/gdc2019/presentations/Ladavac_Alen_Four_Million_Acres.pdf#page=32).

### Rough fog records

- **Change in average.** The reason for the request in `vsm_mark_pages.comp` and `vsm_fog_shadow.comp`. Measure the number and pairs of records only fog. On them, check the coarse GLB foliage for m5 and rougher on the pattern of restricting expensive flaps in rough pages UE5. Stripes with different requirements to divide or maintain the most stringent requirement for the entire band. Rough pages are also needed as spare pages for surfaces, water and transparency. Before simplifying the range, make sure that such readings, including neighboring Texels, are covered. [The fog mark](../../../Jivat/shader/virtual_shadow/vsm_fog_shadow.comp#L90-L111), [sun-light](../../../Jivat/shader/virtual_shadow/vsm_sun_shadow.glsl#L8-L14), [brute-page UE5](https://dev.epicgames.com/documentation/en-us/unreal-engine/virtual-shadow-maps-in-unreal-engine#coarse-pages).
- **Evaluation.** The top for the effect on pairs, if you cover all the rough m5+ and the entire geometry, is **128 491 / 60 767 pair** from the inside and on the aisle. At the proportional price of the pairs, it would be about **1,48 / 0,81 ms** of the measured forest surcharge. The real measure concerns the subset of these pairs and leaves geometry for fog, and the pair's price differs in mipam. Even this conditional scenario does not close the target gap. [Share of pairs](#records-and-pairs-off-screen), [surcharge](tree-optimization.md#total-step-measurement-3-2026-11-20).
- **View and reception.** Check the valley with fog, water and translucent particles at the transition of the mips and at the turn of the camera. Preserve the luminous lumens between the crowns, the continuous boundaries of the shadow and the constant close shadow. Pairs to watch separately by source of request and by the final table. [Morgania on rough mips](shadow-flicker.md#view-and-price-in-full-forest).

### Accurate selection of the meshlet by depth of receivers

- **Small or medium change.** After checking the sphere of the meshlet against the `meshletInEntry` record, return the receiver depth test, which is currently only done for the cluster. The depth of the meshlet should be limited with the supply of wind. Only shoot a pair if it interferes entirely behind all relevant receivers. The intersection is taken on all affected tiles, according to the model of the exact coating 3. For the edges of the recording, filter, spare mipe and fog, you need a conservative reserve or a regular cut-off pass. Use the same condition in both phases. Unlike a separate pyramid of flaps, here the source of depth is already in the current frame. [Current sphere test](../../../Jivat/shader/virtual_shadow/vsm_cull_meshlets.comp#L69-L84), [depth](../../../Jivat/shader/virtual_shadow/vsm_visibility_pass.comp#L210-L225), [covering 3](tree-hidden.md#step-3a-whats-built), [filter-line](../../../Jivat/shader/virtual_shadow/vsm_sun_shadow.glsl#L58-L91).
- **Evaluation.** If the farthest receivers are a tenth of the current solar pairs, about **38 thousand/ 23 thousand.** pairs will be shot. The proportion is unknown, and reading depth in two phases will add work to the `VSM-visibility`. Take the number of candidates before and after the test, both VSM tags and frame. Acceptance is a pairwise comparison of the final shadow on the surface, in the fog and on the border of the pages, including inclined receivers and a passage with the wind. [Initial number of solar pairs](#records-and-pairs-off-screen), [phase](../../../Jivat/common/graphics/drawcommands.cpp#L655-L666).

## How other projects solve this

- **Unreal Engine 5.** Stable pages remain between frames, the movement of geometry sheds the pages covered by it, the rotation of light resets its grid. The shift of the tops of WPO resets pages even with virtually unchanged displacement.  WPO is turned off, static and dynamic depth is stored separately. Rough pages leave a fog and transparency, but drawing them masses of common nuisances is expensive.  UE 5.1 adds two-phase HZB check to ensure previously closed shutters.  UE 5.2 has fixed the check of the entire projection area and the case when the WPO shutdown in the distance did not reach the shadow passage. [Cash and disability](https://dev.epicgames.com/documentation/en-us/unreal-engine/virtual-shadow-maps-in-unreal-engine#caching), [static](https://dev.epicgames.com/documentation/en-us/unreal-engine/virtual-shadow-maps-in-unreal-engine#separate-static-caching), [brute-page](https://dev.epicgames.com/documentation/en-us/unreal-engine/virtual-shadow-maps-in-unreal-engine#coarse-pages), [UE 5.1](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-5.1-release-notes?application_version=5.1#:~:text=Implemented%20and%20enabled%20two%2Dpass), [UE 5.2](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-5.2-release-notes?application_version=5.2#:~:text=Improved%20the%20Virtual%20Shadow%20Map%20HZB).
- **Guerrilla, Horizon Zero Dawn.** Near shadow takes visual LOD3 with alpha test and animation. The next cascade takes a separate grid with fewer triangles, solid material and no animation. Cascade transitions mix, long-range cascade uses the field of heights. For our fir solid material on the current L4 cards would change the lumen, here the experience of a separate far-miss and smooth joint is suitable. [Models of the dampers](https://media.gdcvault.com/gdc2018/presentations/gilbert_sanders_between_tech_and.pdf#page=83), [cascade](https://media.gdcvault.com/gdc2018/presentations/gilbert_sanders_between_tech_and.pdf#page=81), [ L4 restriction spruce](tree-shadow-level.md#discussion).
- **Unity HDRP.** Mixed cache redraws dynamic flaps and transfers static depth to working atlas. It's worth copying and memory of two atlases. For solar cascades, camera errors appear at the camera and at the cascade boundaries, so in the described mode they have to be updated upon request. [Mixed cache](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.0/manual/Shadows-in-HDRP.html#mixed-cached-shadow-maps), [sunshine](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.0/manual/Shadows-in-HDRP.html#directional-light-update).

## What to do first

> **Amendment 2026-11-20.** The first measure and the task outline below come from the confused direction of the threshold: 600/660 px adds pairs. The order of measures must be selected again by [pairing](#600-px-threshold-sample-and-pair-breakdown): about 80 % pairs inside and on the aisle give near fir with GLB pictures.

1. **The threshold of full GLB and the breakdown of measurements.** The narrowest edit is the estimate for the reprojection of previous frames and a specific risk on the ground near the ground. Data on affected couples will remain suitable for the next choice even if the new threshold is not met.
2. **Depth of receivers on the meshlet.** A small edit with the standard of the former shadow. If the new counters show few pairs behind the receivers, check the rough GLB only in those records where it affects a significant proportion of pairs and retains fog coverage.
3. **The Pyramid of a Sun-shaped Cover.** Build if after cheap selection a lot of work remains in tightly overlapping small solar records. This measure has short-term load coverage and the risk of additional rendering. Cash statics to put after the confirmed share of the repeatable work and taking into account the movement of the sun. Alternate update and shadow imposter leave after L4: the volume and risk are higher, and purely distant views are already at the goal. [Measured pairs](#records-and-pairs-off-screen), [old-fashioned cache experience](../../render-features/2026-11-04-vsm-cache/why-slower.md).

**Draft of the first task.** Check one **600/660 px** vs. the current **800/880 px**, keep the rough scale. In the diagnosis of the same start, remove the initial and trial selection on the same frame state, the classes of the valves, physical tiles, pairs and input triangles. Take from the existing scenario views from the inside, from the edge and the passage of the hero. Add a round-trip passage through the shift lane, a fixed pair under the spruce and a pair in low sunshine. For lamps check the night. Ready when you see which pairs are removed from the changed strip, in comparable frames there is no loss of pages and black blinking, and the presenter can take the continuity of shadows and gaps on the clip and pairs. Confirmation – **1 future window-launch**, ** 6 minutes** queue assessment on previous counter and paired frame launches. The cost of the party is removed by a general measurement of archival control. [Scenario](../../../scripts/bench/perf-trees.bench#L26-L76), [regularity](tree-shadow-level.md#acceptance), [measurement-budget](../../../AGENTS.md#tests).

To complete the **+1 ms** fence, you need to remove **3,40 ms** from the inside and **2,20 ms** on the aisle, that is, about the **77 % / 69 %** of the current surcharge `VSM-rendering`. None of the estimates due to minor edits of such a win has not yet confirmed. Even when the shadow fence is reached, the total frame for the arithmetic of the remaining previous marks will remain about **+7,99 / +7,80 ms** beyond control (estimation, passage times overlap). Achieving the overall goal of **+4 ms** checks the measurement of the entire frame, including the remaining price of `GBuffer`, GI and screens. [Purpose of the plan](../../../docs/trees-plan.md#goal), [measurement](tree-optimization.md#total-step-measurement-3-2026-11-20).

##  600 px threshold sample and pair breakdown

When moving away from spruce, coarse GLB enters the near-threshold **below**. Therefore 600/660 px extending GLB picture-off 800/880 px. For example, at the height of 700 px, the staff scale already takes a rough GLB, and the trial takes a GLB image in any direction of the camera movement. The lower step remains on 400 px.  `[INTERNAL] shadowLevelNearPx` sets the threshold, the value of `JIVAT_SHADOW_LEVEL_NEAR_PX` takes precedence. Silence — 800 px. The heights are compared in terms of 1080p. Ere with hierarchy for which `JIVAT_TREE_BOUGH_LOD` bands are included use a fixed boundary 800 px. The trial selection misses them.

`JIVAT_VSM_STATS=frames` writes the fed pairs and input triangles without finishing the smacks. Classification goes according to the original mix of spruce together with wood. The sun is broken in mipas, the lamps are brought together separately. The counter marks the initial pairs for which the trial threshold selects another GLB. `JIVAT_SHADOW_LEVEL_PROBE_PX` makes its own choice with hysteresis and counts spruces, mellets and triangles before selection by page. The number of new pairs is estimated by multiplying the number of tagged pairs by the ratio of the number of barlets of the test GLB to the original in the changed oils. In this assessment, the same proportion of mellets is selected. For the exact number of new pairs, a sample grid is needed by page.

The forest is taken from `/mnt/shared/gothic-ai/archive/tree-cost-step3-20261120/forest`. All 357 files matched SHA-256 with the original `tree-cost-batch3` copy and the local copy to run the file. SHA-256 A list of sums with relative paths — `85ac1723edd3c9a7aa56f41aebe56f4b4c0afd83a4fa57f5794d1286a247b26b`. [Scenario](../../../scripts/bench/tree-shadow-near.bench).

One window run of `gq quiet` (`c0d5d8142497`), Ryzen, RTX 3080, Vulkan, 2560×1440, standard tracing, GI and VSM, limit 524 288 pairs. The game worked **225 with** with warming up **90 with** in the first form. Exit code 0. On all **6 274** read frames, the sum of the pairs of three classes and all sources is equal to `drawn`. Loss of candidates thrown out of baskets and `spilled` — 0. The last two CPU countdowns were left without a GPU countdown to the end of the game.

| View 800 px | Staffing | Light | GLB pictures, pairs/triangles | Rough GLB, pairs/triangles | The rest, pairs/triangles | Total pairs/triangles |
|---|---:|---|---:|---:|---:|---:|
| Inside | 244 | Sunshine | 306 773 / 15 931 891 | 70 717 / 3 695 833 | 4 717 / 144 807 | 382 207 / 19 772 530 |
| Inside | 244 | Lamps | 0 / 0 | 0 / 0 | 0 / 0 | 0 / 0 |
|  30 m | 244 | Sunshine | 0 / 0 | 48 379 / 2 596 153 | 14 798 / 468 730 | 63 177 / 3 064 883 |
|  30 m | 244 | Lamps | 0 / 0 | 1 762 / 90 201 | 6 781 / 308 468 | 8 543 / 398 668 |
| The hero's passage | 270 | Sunshine | 180 604 / 9 384 322 | 39 379 / 2 026 720 | 5 830 / 190 479 | 225 813 / 11 601 521 |
| The hero's passage | 270 | Lamps | 7 581 / 395 878 | 1 023 / 51 832 | 551 / 22 764 | 9 155 / 470 473 |

In tables, average per frame. The rounding of individual averages can give a difference by one in the sum. The maximum on three types is 388 285, 72 939 and 300 785 pairs, respectively.

| Type | Trial rough step, spruce/mullets/triangles | The oils change GLB | Geometry affected before selection, medlets/triangles at 800 → 600 | The starting pairs are replaced | The other geometry and the same oil GLB | Estimation of the change in the number of pairs 600 px |
|---|---:|---:|---|---:|---:|---:|
| Inside | 986 / 29 376 / 1 574 452 | 17 | 1 887 / 95 863 → 14 994 / 767 839 | 11 947 (3,13 %) | 370 260 | +82 985 (+21,71 %) |
|  30 m | 1 024 / 26 624 / 1 441 792 | 0 | 0 / 0 → 0 / 0 | 0 | 71 720 | 0 |
| The hero's passage | 989,6 / 29 088 / 1 560 507 | 17,0 | 1 884 / 95 717 → 14 971 / 766 668 | 15 118 (6,43 %) | 219 850 | +105 005 (+44,69 %) |

 600 px threshold does not translate any spruce into a rougher grid. In the affected group changes about 17 firs per frame, and its geometry before cut-off grows about eight times. Estimated number of pairs after replacement - about 465 thousand inside and 340 thousand on the aisle. Measurement shows the volume of geometry and pairs, the passage time remains for the total measurement.

GLB the image gives about **80 %** of all pairs inside and out. The m0–1 mips of the sun in these two species give the **210 600** and **122 016** pairs including **199 166** and **110 403** with GLB images. These volumes justify testing the depth of the receivers in small solar records. Winning the pyramid of the valve depends on the still unknown proportion of the covered smorglets in the form of the sun. The remaining meds and relief give **1,23 %** and **2,72 %** pairs inside and on the aisle. This is the upper limit of cache coverage of one of these groups. To assess the cache, you still need a share of repeatable work from the oils themselves. With 30 m, the proportion of m5 and coarser reaches **80,48 %** of all pairs.

Footage, clip and magazines lie in `/mnt/shared/gothic-ai/tree-shadow-near/run-20261120T185459Z/`. All three pairs of `under-{800,600}.png`, `edge-{800,600}.png` and `lamp-{800,600}.png`. Inside each pair coincided the position of the camera on the script and the game tick and the time on the screen `events.jsonl`.  `threshold-600.mp4` clip contains **285 staff, 9,5 with** with TAA.  `vsm-geometry.csv` with mips and classes for each frame and `shadow-probe.csv` with a trial selection before selection.

## Selection of pairs by depth of receivers, 2026-11-23

On Ryzen with RTX 3080, 1 024 was tested with wind  1280×720 internal resolution and output 2560×1440. In each selected frame, GPU drew a state atlas and a second atlas with selection. Counters take into account only solar pairs that have already passed a standard check of the intersection of the mesh with the page. The difference in the number of instances in the two indirect drawing commands coincided with the number of pairs thrown away in all frames. The boundary of the meshlet took into account the deformation from the wind.

| A depth test | Type | Staffing | Steam before selection¹ | Cut off off-screen¹ | Share | Differences in shadows on surfaces² |
|---|---|---:|---:|---:|---:|---:|
| With a filter margin | Inside the forest | 9 | 336 806 | 0 | 0 % | 0 / 7 609 239 |
| With a filter margin | The hero's passage | 15 | 235 968 | 0 | 0 % | 0 / 12 181 138 |
| Direct test | Inside the forest | 9 | 337 429 | 6 576 | 1,95 % | 1 / 7 609 485 |
| Direct test | The hero's passage | 16 | 237 347 | 6 554 | 2,76 % | 1 / 12 813 452 |

¹ Average of diagnostic personnel of the segment, rounded up to whole ² Number of bit mismatches / number of readings of the solar shadow coefficient in delayed light, total per sample. Checked the result of the standard function with filtering and selection of available mip. The frame for the check was taken through each 41 update VSM. Double rendered frame time for acceleration evaluation is unsuitable.

In the conservative test, neighbors within the radius of two virtual texels and the maximum displacement of the depth in the tilt from the receiver shader were taken into account. In the absence of data, the couple was. Both 8192×8192 atlases matched in bitwise across all 24 frames. All the tested coefficients of solar shadow on surfaces and in volume fog also matched.

In the direct test, depth testing was applied to the sphere of the meshlet within the boundaries of the page without an additional filter reserve. They only discarded the pair if there was a marked tiles with a depth of the receiver. Total 59 184 pair in the forest and 104 862 on the aisle  58 328 and 103 187 were crowned. The pairs that fell only on unlabeled tiles were not included in these numbers. In the atlas changed the total 247 579 and 224 325 Texels, respectively. In the fog, everyone matched 18 874 368  33 554 432 values tested. One discrepancy on the surface in each form is enough to reject a direct test when requiring accurate shadow preservation. The depth of the receivers in the regular render did not include.

Script, diagnostic code, journals, frame-by-frame counters and reconciliation script are saved in `/mnt/shared/gothic-ai/solar-meshlet-receiver-20261123/{measure,raw,analysis}/`. Sample assembly and two runs took a total of 75,54 from the test bench on the magazine gq.

## L4 sun-paged m7–m8, 2026-11-24

The test bench tested the selection of a separate L4 spruce from `8cc98cf79` with a common wind boundary for bark and needles. If the diameter of spruce with a margin for the wind fits into the threshold of L4 in solar-level texels, `m7` or `m8` gets the whole L4. Standard A uses the staff selection, B includes the rule. Both options update the atlas of each frame. Assembling on `7c681a111`, Ryzen 3950X, RTX 3080, Vulkan, 1 024 Eat, Wind, GI, HiZ with History, TAAU 1280×720 → 2560×1440. All four runs were held on the same binary, with a difference of positions at the beginning and end of the pass to 5,1 cm.

| Type | Couples of all sun per frame A → B | Triangles of the whole sun A → B | Triangles m7–m8 A → B | Atlas, medium, ms | P50 frame, ms | P95 frame, ms | FPS |
|---|---:|---:|---:|---:|---:|---:|---:|
| Inside the forest | 335 244 → 290 705 | 17,303 → 15,000 million | 4,441 → 2,137 million | 3,814 → 3,410 | 12,929 → 12,461 | 16,348 → 16,167 | 74,81 → 76,30 |
| The hero's passage | 256 356 → 226 637 | 13,171 → 11,635 million | 2,628 → 1,091 million | 3,157 → 2,855 | 11,716 → 11,258 | 13,203 → 12,912 | 85,17 → 87,99 |

Pairs and triangles are counted from 8 and 12 frames of daily diagnosis, respectively. One smudge or triangle is counted on every page it is submitted to. All couples requested have passed the admission without overflow. Atlas time is tagged GPU `VSM-rendering`. The full frame time is calculated by 2 532 intervals between the beginnings of neighboring sent frames inside the A/B/B/A windows, geometry meters and re-drawing in these runs are turned off. P50, P95  FPS is calculated by combined intervals of two runs of the variant. The average atlas time decreased by 0,389 and 0,418 ms in two pairs from inside the forest, by 0,266 and 0,340 ms on the aisle. P95 full frame decreased on 0,141 and 0,114 ms from the inside, on 0,101 and 0,447 ms on the aisle. The P95 spread between the two controls was 0,180 and 0,593 ms. The average GPU frequency on the windows was in the 1 789–1 868 MHz range, temperature 74,5–83,5 °C.

In the diagnosis for 35 frames drew two atlases on one game tick. In daytime views, all 90 161 152 tested depth texels outside m7–m8 matched and all 16 524 268 direct solar shadow coefficients with accuracy of rounding the difference to 1/255. Under the spruce in daytime preserved all 5 107 brightly lit pixels from 21 403 in the area of the earth. In the area of the hull of the running hero matched 20 362 daily and 25 900 morning values.

 15 low sun shots compare 3 456 000 texels of volume fog mask. The difference occurred in 12 texels under spruce, each changing one of the 32 shading steps. In the area of the earth from 637 532, the values of the solar shadow coincided all. On the morning pass in full sunshade mask was the 14 discrepancy on the 5 441 571 tested value, all outside the hull and ground areas. The transitions between deep shadow below 25 % and bright light above 75 % were zero. In the rarefied control repeat under the spruce at low sun 6 from 6 frames rested on the admission of pairs, the candidate all pairs passed. On the morning pass, the admission accommodated all pairs of both options.

The final profiles, shaders, sample code, mask comparisons and `summary.json` lie in the `/mnt/shared/gothic-ai/sun-l4-m78-20261124/output-final/`. In paired masks on the left A, in the center of B, on the right marked differences. Light values show the proportion of direct sun. The SPIR-V assembly and verification process has been completed.  `d210fe82620a`, `84f38fccaf81` and `93032aa44846` orders total **3 min 23,26 ** with content recovery and archiving. At this time, the conflict of the first assembly headers and the stopped launch with the frozen saving of the frame entered. The final reconciliation was made on the buffers of two atlases.

## L4 fog-paper m5–m6

Ryzen 3950X, RTX 3080, Vulkan, 1 024 fir, TAAU 1280×720 → 2560×1440.
Candidate takes an existing whole L4 if the recording of the solar atlas
`m5–m6` and there's no one-page receiver in her stock GBuffer.
Stock covers the filter sample outside the page.
Expansion to m4 saves more geometry. In the woods, it changed 5,75%
 m5–m6 changed 1,80% and removed 2,17 million
triangle. The mask and geometry are in the
`/mnt/shared/gothic-ai/sun-fog-lod/`.

### Color in motion

For each tick, A and B were drawn from the same geometry, camera and phase
wind-wind. Two atlases gave independent fog masks. State passage
imposed each fog on the same copy of the illuminated scene,
then the staff tonmapper brought color into RGBA8. Reconciliation covers the outcome
mixing fog to translucent objects, TAAU and bloom.
The first scene of each scene was repeated as A/A. All three replays gave
zero differences in all channels.  A/B recorded one in twelve
shot while the hero was moving or the crowns moved.

| Scene | Coupled footage | Pixels with any distinction | Pixels with a difference greater than 4 from 255 in one channel | Maximum difference |
|---|---:|---:|---:|---:|
| Warmed forest | 23 | 284 954 from 21 196 800 | 2 743 (0,0129%) | 10 |
| The hero's passage | 23 | 216 967 from 21 196 800 | 5 353 (0,0253%) | 10 |
| Under the spruce in the low sun | 20 | 1 from 18 432 000 | 0 | 1 |

### Candidate price

Four normal A/B/B/A runs, after the first 250 ms of each window.
The option with a separate markup shot and the selection of records was measured.
The scoring is turned off in both versions.

| Scene | P50 / P95 atlas A → B, ms | P50 / P95 frame A → B, ms | Average FPS A → B | Change of P95 frame in two pairs, MS |
|---|---:|---:|---:|---:|
| Warmed forest | 3,393 / 3,494 → 2,963 / 3,048 | 11,804 / 13,062 → 11,431 / 12,671 | 84,67 → 87,37 | −0,369 / −0,518 |
| The hero's passage | 2,866 / 3,096 → 2,544 / 2,729 | 11,333 / 13,404 → 11,054 / 13,228 | 87,17 → 88,69 | −0,513 / +0,044 |
| Under the spruce in the low sun | 6,247 / 6,636 → 5,643 / 6,215 | 15,016 / 16,521 → 14,384 / 16,270 | 66,47 → 69,30 | −0,978 / +0,008 |

Color pairs, original profiles and track report GPU —
`/mnt/shared/gothic-ai/sun-fog-motion/result/`. Application
`52d626ca7b67` I took 185,59 with archiving.

### Working option

While the fog refines the depth at m5–m6, it retains the sign
 GBuffer receiver in free minor bit. Selection of candidates
reads it all over the record with a margin around and removes the sign
before-deepening. Costs of photographing markups and
the separate entry selection pass disappears. Selection `SunCaster` and
the supply of slugs uses the existing path of the whole L4.

In the repeat on the working shader coincided page marks, numerical
depth of receivers, forms of atlas records and sets of pairs on protected
note-book. The lowest bit in each cell of all six images was compared.
Direct Sun Coincided in All 4 833 466 Verified Pixels GBuffer.
Removed 2,169 million triangles in the forest, 1,326 million in the aisle and
2,571 millions in low sun. In the same time, the mask of the fog changed
in 8 365, 489 and 0 of 460 800 Texels, respectively.

| Scene | P50 / P95 satin, ms | P50 / P95 frame, ms | Medium FPS |
|---|---:|---:|---:|
| Warmed forest | 2,937 / 3,001 | 11,261 / 12,207 | 88,43 |
| The hero's passage | 2,524 / 2,710 | 10,864 / 13,033 | 90,72 |
| Under the spruce in the low sun | 5,621 / 6,117 | 14,246 / 15,778 | 69,83 |

This is one routine run of a working shader with the shutdown
reconciliation.  P50 of the visibility selection was 0,335,
0,293 and 0,379 ms. The first control was 0,337, 0,295 and 0,383 ms.
 P95 repeatability was assessed by the A/B/B/A series above.
Profiles, source shaders and paired pictures —
`/mnt/shared/gothic-ai/sun-fog-lod-depth/result/`. Application
`f97ed64e9c82` I've got 84,66 s  Ryzen was occupied by 4 min 30,25 s

## Four experiences with shadows and GBuffer, 2026-11-24–25

Measurements by Ryzen 3950X and RTX 3080 s Vulkan, 1 024 by spruce and TAAU
1280×720 → 2560×1440. A – control of experience, B – candidate.
For the deformation of m2 removed one pair of A/B, for the rest — A/B/B/A.
P95 the full frame is considered at intervals between the beginnings of neighboring
sent frames inside the window.

| Experience | P95 the image in the forest A → B, MS | On the hero's aisle, MS | In low sunshine, ms |
|---|---:|---:|---:|
| Cash of sun pages m4–m8 | 16,74 → 16,97 | 13,10 → 12,90 | — |
| Reuse of deformed peaks to m2 | 15,700 → 16,322 | 12,614 → 12,333 | 16,182 → 16,088 |
| Crohns without normal cards | 12,188 → 12,123 | 12,373 → 12,392 | 16,095 → 15,698 |
| Compact outputs of the solar mesh shader | 12,546 → 12,702 | 12,903 → 12,681 | 16,127 → 15,990 |

**Cash m4–m8.** Saving coarse pages between frames removed 0,25 ms
rasterization in the forest and 0,41 ms on the aisle. Cache maintenance took over
0,32 and 0,35 ms respectively. In both pairs, the time is only VSM in the woods
grew. In 19 frames matching masks in places differed, transitions between
no shadows below 25 % and no light above 75 %.
Archives `/mnt/shared/gothic-ai/solar-page-cache-20261124/output-final/`.

**Deformation m2.** Total buffer in 64 MB removed 32,6–34,1 thousand repeated deformations
meslets in the forest and 15,9–23,3 thousand on the aisle off-screen. P50 preparation
with rasterization grew by 0,120 / 0,163 / 0,157 ms in three types.
The depth and fog coincided, the direct light coincided when rounding the difference to the 1/255.
Archives `/mnt/shared/gothic-ai/sun-m2-vertices/result-compatible/`.

**Normal maps in GBuffer.** Disconnecting cards on crowns has reduced P50
 GBuffer Rasterization in both pairs. In the summary, the win was
0,130 / 0,270 / 0,216 ms. Coverage, depth and albedo matched, normal
the lighting input has changed. On the pass, change the P95 of the full frame
change-sign.
Archives `/mnt/shared/gothic-ai/tree-normal-cost-20261125/result-timed/`.

**Compacting exits.** After calculating the vertices, the shader allocated to
72,5–81,1 % fewer exits for crown triangles. Number of persons filed
the meslets are still there. The depth and fog coincided, direct light coincided with the
rounding-off 1/255. Changing the P95 of the full frame changed the sign
between pairs on all three species.
Archives `/mnt/shared/gothic-ai/sun-crown-compact-20261125/result/`.

## Baseline data

Catalogue of the option 1 — `/mnt/shared/gothic-ai/tree-cost-step3/runs/step3-20261119T222001Z/1-all/trees/repeat-1/`. Build `2d12a27270b9898594411d80d396c76a74034d4d`, Vulkan, RTX 3080, 2560×1440, 1 024 spruce. The total measurement and separate old `C` control are described in [step-report 3](tree-optimization.md#total-step-measurement-3-2026-11-20) and [price-stamp](tree-cost.md#video-card-time).  `VSM-rendering` on that control - **+4,40 / +3,20 ms** inside and on the pass, **+0,64–0,89 ms** on three appearances.

- `frameprofile.csv`  `attempt`, `outcome`, `segment` and `triangles`  `geometry_done=1`. Sent `outcome=1` attempts to the last in each continuous segment are taken as in the [profile-calculation](../../../scripts/perf_report.py#L168-L212). `frameprofile.csv.gpu.csv` gives intervals of `gpu_ns` on the labels `valid=1`. Tags are linked by `attempt`, the order of species is given in [scenario](../../../scripts/bench/perf-trees.bench#L9-L15).
- The `vsm frame` counter number corresponds to the `VSM-frame-stats` pass sequence number from the beginning GPU CSV.  `attempt,cmd_id,segment,frame` keys match with `VSM-rendering` on all **12 302** lines of each label. `game.log` contains **1–12 300** serial numbers, the last **2** still in the read slots at the end of the write, outside the samples. The long message strings are glued along the **255** boundary of the characters, then the sum of `L*` and `m*r*` is checked against `drawn` in each frame. Delayed output is described in [renderer_vsm.cpp](../../../Jivat/common/graphics/renderer_vsm.cpp#L290-L317), string partitioning is described in [Tempest Log](../../../Jivat/lib/Tempest/Engine/utility/log.h#L44-L48) and [buffer-record](../../../Jivat/lib/Tempest/Engine/utility/log.cpp#L86-L98).

| Segment `perf-trees/` | `attempt` CSV inclusively | `vsm frame` journal | First line of peak message in `game.log` |
|---|---:|---:|---:|
| `view-1` | 1720–2209 | 1184–1673 | 4954 |
| `view-2` | 4187–4966 | 3652–4431 | 12154 |
| `view-3` | 7158–8023 | 6624–7489 | 22568 |
| `view-4` | 10303–11254 | 9770–10721 | 32410 |
| `view-5` | 12272–12801 | 11740–12269 | 37379 |
