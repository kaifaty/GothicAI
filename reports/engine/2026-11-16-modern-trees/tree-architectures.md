# Architectures capable of removing the ~11 ms limit in the forest from 1 024 firs

Date: 2026-11-25. Status: research on the user question "in which architecture can achieve 8 ms or more"; game budget and queues — 0. Continues [project 8 ms](tree-8ms.md) and relies on industry-specific recerch [opt_geometry.md](research/opt_geometry.md), [opt_far.md](research/opt_far.md), [opt_shadows_rt_wind.md](research/opt_shadows_rt_wind.md). Closed paths with numbers do not repeat: nodular and tiered screening at early depth, early crown depth, partial visibility buffer, cheap GI paths, cache pages in the living sun, lower resolution.

## Summary

1. The limit of ~11 ms is not set by the absence of measures, but by **three structural articles**: alpha-cards of needles (redrawing, re-submission to shadow pages, alpha-cycle in the rays) every-frame redrawing of all VSM pages without statics/dynamics, and single-threaded world tick plus command recording (~9 ms CPU) on one graphics queue.
2. **The only architecture that attacks the root (cards) is Nanite-like**: cluster DAG + visibility buffer + geometric/voxel foliage + bud wind + cache VSM. But Epic directly writes: aggregate foliage and hidden layers break occlusion culling Nanite ("draws all layers"), and masked cards remain cards. So the transition requires **leaf-shift** and a new render path: a program for months, new content of eight breeds and acceptance of the species. This is the path to a "8 ms or more" with a margin.
3. **Compatible with the current rendering architectural steps**:  VSM cache statics/dynamics + step sun + canopy map /SDF far shadows and sky (−2…−3,5 ms) async-compute frame graph (−1…−2 ms) data-oriented tick and record jobs (removes processor ceiling). Together they give ~8–9 ms from the inside without changing the foliage; each starts with a design phase without running.
4. The visibility buffer itself (Decima/HFW) is a component of a Nanite program, not a self-supporting card win;  PC HFW comes with a regular G buffer.

## 1. Where the Limit: Price Structure

Heated forest from inside, P50 by tags (1 batch and 24 profile November, [tree-8ms.md](tree-8ms.md)):

| Article | ms | Mechanism |
|---|---:|---|
| `VSM-rendering` | 2,5–3,2 | every page of the atlas strips its ponds over again every frame; the meshlet is fed to each hit record (3,45 feed per mesh on m2, up to 21 record) |
| `GBuffer` | 2,9 | 4,44 million needle triangles, 38–39 % is provably hidden, but safe screening is more expensive than saving; alpha test and redrawing |
| GI | 2,0–2,3 | tracing of samples and relighting with alpha cycle on card candidates |
| selection + HiZ + slice | 1,0 | cut-off and history; no-one-to-node/tier dropout pays off |
| light, sky, fast, etc | 1,4 | |
| **GPU everything** | **~11,3** | |
| CPU mainstream | ~9,0 |  3,75 (NPC logic), 1,4 animation, recording 2,7; one- graphics queue |

Three reasons that the measures do not remove:

- **Alpha-test cards** pay three times: redrawing in GBuffer, re-rasterization in each page of shadows, alpha reading in the rays GI. Thin screening in the depth of the past frame is unsafe (the barrier moves / changes the cut), according to the current one - requires a depth-pass of the crown, which eats the winnings ([tree-cull-granularity.md](tree-cull-granularity.md), [tree-early-crown-depth.md](tree-early-crown-depth.md)).
- **VSM residentless**: the atlas is cleaned and drawn in its entirety every frame ([renderer_vsm.cpp](../../../Jivat/common/graphics/renderer_vsm.cpp)); no cache structures and no disability. Wind and the sun make every page dynamic.
- **One queue and one-threaded tick**: Tempest only graphics and present queues ([vdevice.cpp](../../../Jivat/lib/Tempest/Engine/gapi/vulkan/vdevice.cpp), `createLogicalDevice`) are created, all compute is sequentially with the raster; world-tick is not parallel.

## 2. Architecture A: Nanite-like (cluster DAG + visibility buffer + geometric foliage)

**How it works.** Clusters of ~128 triangles in DAG; GPU-cutting off two passes of HZB in depth of the current (frame buffer visibility makes it safe); material is considered once per pixel postponed - no redrawing; shadow pages cut clusters by page depth; wind on the bones (skinning ~0,1 ms on 100 thousand bones), VSM requires off animation in the distance; far LOD - voxel briques.

**Industry numbers and warnings** ([opt_geometry.md §3](research/opt_geometry.md), primary Epic):
- Fortnite:  300–500 thousand triangles with Nanite vs. 10–20 thousand vertices; assemblies up to 65 thousand copies of parts; skinning 0,1 ms/100 thousands of bones, stop below 0,1 screen-size.
- **Epic: the aggregate geometry (folios) breaks LOD and occlusion culling Nanite** — when the hidden layers lie immediately below the visible layers, the system "paints all the layers"; masked-alpha "'works poorly due to overdrawing and expensive"masks' cards remain cards. Our 38 % hidden needles are just this case: Nanite on cards will not remove them.
- Voxel foliage gives bad ray-traced shadows in UE 5.7 (forum, secondary).

**Our code gaps:** mesh shaders, clusters and HiZ history are; there is no cluster DAG builder for foliage (`meshoptimizer clusterlod.h` - without API stability guarantee), no visibility buffer and delayed texturing (partial prototype rejected recovery of material per pixel is more expensive than)saving, there is no voxel raster, there is no bone wind of trees, VSM does not cut off clusters by depth of the page.

**Transition price:** render modernization program for months + content restructuring of eight breeds (geometric / voxel foliage instead of cards) + user acceptance + RT/GI path processing. Winnings attack all three structural items at once; plausibly 8 ms and below with internal 720p on RTX 3080but not proven on our content.

**Verdict:** the answer to "or more" is yes, but it’s a program, not a measure.

## 3.  B Architecture: Full Visibility Buffer / deferred texturing (Decima, HFW)

Rasterizes only the ID triangle and depth, the material is counted once in a row compute; two-phase HZB at current depth becomes safe. For opaque geometry removes redrawing; for cards, the same Epic warning as in A. HFW  PC came with a regular G buffer (evidence mixed). Our partial prototype (pigs only, restoration from the tops) rejected for price and quality. **Verdict:** program A component, not a self-supporting card win.

## 4.  C architecture: VSM cache + step sun + canopy map of distant shadows

**Cash pages.** UE5: static pages live between frames, dynamics invalidate covered pages, the turn of the sun resets the grid; disability GPU-driven. We have a cache of lamps given +1,6 ms due to collecting changes to CPU - you need a GPU path. Condition: long foliage is static for shadow (expand wind attenuation to the shadow passage,)the sun walks with quants (check the shadow step with a clip). Fortnite out without cache of sun pages - evidence of complexity. Waiting: `VSM-rendering` −1,5…−2,5 ms.

**Canopy card / heightfield.** Top-baked height and optical density of crowns in pieces (AC4 World Ambient Occlusion, CryEngine Height Map AO, long-range Horizon): sky visibility for samples and ambient (removes the alpha cycle of celestial rays), far shadow of the sun beyond VSM, fog, path Mac. Waiting: GI −0,5…−1,0 ms and removing long-distance page submissions. Design check: floor dimming error against 1–3 % light standard under canopy.

**Gaps:** no residency/disability pages, no canopy baking tool, no sky-visibility pathway in samples. **Verdict:** the largest compatible step, −2…−3,5 ms total; design phase offline (share of reuse of pages in the step sun, error canopy) before any runs.

## 5. Architecture D: async-compute frame graph

**Fact by code:** Tempest creates only graphics and present queues; all compute (GI, VSM-selection, HiZ) goes to graphics-queue sequentially with raster. RTX 3080 has a separate async-compute family. The graph of the frame dependencies would allow to block the tracing / re-lighting of GI and the selection of VSM with the GBuffer raster where the dependencies allow. The upper limit is the overlap of chains, the assessment of offline dependencies and time stamps of archives; expectation −1…−2 ms without changing appearance. **Gaps:** abstraction of queues, barrier model, frame graph – average engine project. **Verdict:** compatible step, design phase without runs.

## 6.  E: data-oriented Simulation and Recording Jobs

Tick of the world 3,75 ms single-threaded (NPC logic), 2,7 ms. ECS/job system and parallelization of the record reduce the main stream to ~4–5 ms (precedent in the repository: society-sim already data-oriented). It becomes a limiter only when GPU < 9 ms, i.e. after C/D or program A. **Verdict:** it removes the CPU ceiling, does not give GPU wins now; simulation.

## 7. What won’t work and why (don’t repeat)

- Closed paths of the project 8 ms with numbers - [tree-8ms.md](tree-8ms.md): node screening (+1,64 ms) tier/sector at early depth (≤0,33 ms), early crown depth (+0,13…0,35 ms) cheap GI (≤0,08 ms or out of tolerance), cache of pages in the live sun (0 % of reuse) CPU without logic (<0,5 ms), lowering the permit (prohibited).
- Nanite on cards and aggregate foliage - Epic (warning section 2); software rasterizer - [opt_geometry.md](research/opt_geometry.md) (LOD in size of a triangle is cheaper).
- OMM and RT-primary on RTX 3080: there is no hardware acceleration of microcards, primary rays on 720p more expensive ([opt_shadows_rt_wind.md §2](research/opt_shadows_rt_wind.md)).

## 8. The procedure if the user opens the program

1. **C-design (0 runs):** offline-share of reuse of pages in the step sun + error canopy map; then the prototype budget separately.
2. **D-design (0 runs):** graph of frame dependencies and upper boundary of overlap on archival timestamps; then-engine-project.
3. **E:** a separate simulation program, after C/D.
4. **A/B:** decision on the program of modernization of the render and change the presentation of foliage is the only way to "8 ms or more" with a margin; months, content, acceptance of the view.

Each design phase responds without queue costs; prototype only if net savings are above the 0,5 ms (threshold workspace lesson).

## Limitations

 A/B numbers are industry messages, not measurements on our content;  C/D/E ranges – ratings, design phase must confirm offline before runs. Mac measured; the path of the canopy map closes it. All shoulder comparisons are only one version of the crown and VSM_STATS, with SM (frequency fixation workspace lessons).