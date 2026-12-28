# Olympiad algorithms and data structures in render and engine Gothic AI (Jivat, Metal on M1 Pro and Vulkan on RTX 3080)

Symbols. "Fact" is from the source or code (path and strings). "Inference" is my reasoning, marked as inference. Frame numbers - from [report 2026-11-07](../../../../reports/engine/2026-11-07-shader-optimisation/README.md): Mac, 3456×1918, SSAO 3,7–6 ms (3,1 / 5,1 / 5,5,  0,8 / 1,6 / 1,6 blur in the market in the woods and interiors), Fog-LUTs 1,2–2 ms, Fog 0,6 ms. Half resolution of effects – 1728×959 = 1,66 MPix, full – 6,63 MPix. The `Jivat/game/...` path out of the task in this fork is outdated: the world, NPC and physics lie in `Jivat/common/world` and the world is a sleek way of doing it `Jivat/common/physics`.

## 1. What Olympic techniques are transferred and where exactly (summary map)

### Takeaway
Asymptotics on GPU are almost never the main lever: our passes are small on n (32 sampling, 7 tapping, 32 step) and rest on delay and employment. Three things are transferred. The first is bit masks as a compressed state: mask of sectors of visibility, mask of fog shadows, battered operations on them. The second is reordering requests for the sake of cache: deinterlying instead of randomly rotating each pixel and bypassing groups along the curve (Mo/Hilbert). The third is prefix sums as a standard form of integral. Trees (Fenwick, segments, wavelet) almost all lose on the GPU constant and divergence. The engine already uses several Olympiad techniques, and there are three specific defects in the SSAO code that should be removed before any "smart" structures are used.

### Cited Findings
- The engine is already using the Olympic techniques:
  - SSAO pixels 25-bit masks `hits`/`anySmp` and evaluates AO through `bitCount(anySmp & ~hits)` — [`Jivat/shader/ssao/ssao.comp:57-58, 122-125`](../../../../Jivat/shader/ssao/ssao.comp).
  - Shading of the fog – 32-bit mask on half pixel: each bit is one sample of the shadow map — [`Jivat/shader/sky/fog.frag:119-126`](../../../../Jivat/shader/sky/fog.frag).
  - `fog.frag` passes a series of identical bits through `findLSB` and takes the difference of cumulative 3D-LUT, that is, the difference of prefixes.  LUT readings are by number of series, not by number of series 32 — [`fog.frag:141-162`](../../../../Jivat/shader/sky/fog.frag).
  - Light bulbs are collected in BVH by Morton codes (`bvhMorton`) — [`Jivat/common/graphics/renderer.cpp:2622`](../../../../Jivat/common/graphics/renderer.cpp).
  - `SpaceIndex` — implicit kd tree on a sorted array with median partitioning — [`Jivat/common/world/spaceindex.cpp`](../../../../Jivat/common/world/spaceindex.cpp).
  - List of NPC bodies sorted by x (sweep and Q prune) — [`Jivat/common/physics/dynamicworld.cpp:406-500`](../../../../Jivat/common/physics/dynamicworld.cpp).
  - Free points are searched for by `lower_bound`  x — [`Jivat/common/world/waymatrix.cpp:314`](../../../../Jivat/common/world/waymatrix.cpp).
  - Animation of invisible NPC goes in a circle with a phase `(frame+phase)%rate` — [`Jivat/common/world/worldobjects.cpp:1014-1024`](../../../../Jivat/common/world/worldobjects.cpp).
- ** 1 SSAO defect: Early exit doesn't work as intended.** In `isSolved`, the `d` value is taken from the total memory after the barrier and is the same for all group threads. Therefore `atomicAdd(vCnt,1)` do or do 64 flow or none `vCnt` only 0 or 64.  `vCnt<4` is equal to `d < 0.1 + samples*0.005`, where `d` is the maximum change in the group. The criterion of "no more than three unresolved streams" is not realized: one noisy pixel holds the entire 8×8 group to the end — [`ssao.comp:89-105`](../../../../Jivat/shader/ssao/ssao.comp).
- ** 2 SSAO defect: cycle does not go out after solution.** No iterations in the cycle `break`. After the group is "solved,"it still passes `shMaxSteps` iterations: on each three barriers and two atoms, there are no samples — [`ssao.comp:260-274`](../../../../Jivat/shader/ssao/ssao.comp).
- ** 3 SSAO defect: race to the top `vCnt`.** There is no barrier between reading `vCnt` after the third barrier and writing `vCnt = 0` at the beginning of the next call. The second SIMD group stream can read the already zeroed counter and consider itself solved. It follows from the same piece of code, [`ssao.comp:89-105`](../../../../Jivat/shader/ssao/ssao.comp). Conclusion: effect - indeterministically fewer samples in half of the group, no hanging. But with this race, you can’t just add `break`: the exit from the cycle will no longer be a single group.
- The celestial pixels in SSAO also restore normal: the condition is only `valid`, that is, "inside the screen". This is 4 extra depth reading and 3 reverse projections — [`ssao.comp:238-247`](../../../../Jivat/shader/ssao/ssao.comp). `gbufNormal` connected to the shader, but not used — [`ssao.comp:22`](../../../../Jivat/shader/ssao/ssao.comp).
- Rotating SSAO samples is white `wangHash` noise per pixel — [`ssao.comp:250`](../../../../Jivat/shader/ssao/ssao.comp).  NVIDIA has deinterleaving (one low resolution picture per sample template up to) " 2.3x faster than a single pass with per-pixel randomization". To do this, the filter should be large, sparse, with a random shift and rest on the delay of textures — [Bavoil 2014, Deinterleaved Texturing](https://developer.nvidia.com/sites/default/files/akamai/gameworks/samples/DeinterleavedTexturing.pdf).
- HBAO+ "does not use any randomization texture to minimize cache trashing": AO is counted in several passes, each has its own shift — [NVIDIA HBAO+ docs](https://docs.nvidia.com/gameworks/content/gameworkslibrary/visualfx/hbao/product.html). Deinterlying allows you to count HBAO in full resolution — [nvpro-samples/gl_ssao](https://github.com/nvpro-samples/gl_ssao).
- Mosaic of ID groups (version of the circumvention curve): horizontal bands at N=16 gave +47 % on full screen compute-denoisere Battlefield V with 1440p on RTX 2080. The technique is useful when L2 hits are noticeably below 80 % and the prints of neighboring groups overlap. Morton's order is less successful than simple stripes — [Bavoil, NVIDIA blog](https://developer.nvidia.com/blog/optimizing-compute-shaders-for-l2-locality-using-thread-group-id-swizzling).
- Mo hilbert Curve: query order as a Manhattan distance route problem. On task 617E up to 7,7× faster than the classic Mo at n/q = 400 (4897 → 639 ms) — [gepardo, Codeforces](https://codeforces.com/blog/entry/61203).
- Sparse Table: O(1) on query only for idempotent operations (min/max), two overlapping blocks of degree two, memory O(n log n). It's not good for money — [cp-algorithms](https://cp-algorithms.com/data_structures/sparse-table.html). Two-dimensional analogue for depth - N-Buffers: "cube" of maps of local extremes instead of a pyramid, requesting a maximum depth in a rectangle. One of the applications is to accelerate shadow volumes — [Décoret 2005](https://diglib.eg.org/handle/10.2312/CGF.v24i3pp393-400).
- Blelloch's scan does O(n) work, naive Hillis–Steele — O(n log n). Table sums by area gives a box of variable width per 4 sample. On 8800 GTX construction 1024² worth 3,50 ms — [GPU Gems 3, slur. 39](https://developer.nvidia.com/gpugems/gpugems3/part-vi-gpu-computing/chapter-39-parallel-prefix-sum-scan-cuda).
- Onesweep: 29,4 billion keys/s A100 (256M 32- bit keys). About 2n readings and global memory records per bit versus about 3n, about 1,5× to CUB — [Adinets, Merrill 2022](https://arxiv.org/abs/2206.01784).
- Jump flooding: voronoy diagram and remote conversion for log n rounds with decreasing pitch. Approximate method, errors "hardly noticeable" — [Rong, Tan 2006](https://www.comp.nus.edu.sg/~tants/jfa/i3d06.pdf).
- Static B tree (S-tree) to 8× faster than `std::lower_bound`,  B+ variant – up to 15×, on arrays that do not fit in the bottom caches. on the land which is placed, "slightly worse" — [Algorithmica](https://en.algorithmica.org/hpc/data-structures/s-tree/).
-  SIMD width on M1 — 32: 64 group of = "stream only two SIMD" — [ 2026-11-07 report, paragraph 6](../../../../reports/engine/2026-11-07-shader-optimisation/README.md). MSL  `simd_prefix_inclusive_sum`/`_product` is given, and SPIR-V/WGSL compilers are given to subgroup scanners — [Dawn/Tint, test MSL](https://dawn.googlesource.com/dawn/+/b7fc9e7b8fd21f6a870b47e36d9694bf5205403c/test/tint/builtins/compute_subgroup_inclusive.wgsl.expected.msl).

### Inferences
Consolidated map. "GPU": My estimate of what a constant, a divergence, or a memory will eat.

| Reception | The exact location | What changes | Will GPU survive or will reality survive |
|---|---|---|---|
| Correct the exit criterion: quantile instead of maximum in the group, `subgroupBallot` and `bitCount` | `ssao.comp` `isSolved` | The band is currently waiting for the loudest of the 64 pixels. Quantile ("≤3 of") unsolved is what `vCnt<4` is supposed to be | Yes. The view changes: pixels with the remaining noise get fewer samples, blurring them smooths out. Take a clip |
| Uniform for the `break` group plus elimination of the race (double buffer `vCnt[2]` parity iteration or one `subgroup` call on SIMD and common flag after the barrier) | `ssao.comp:260-274` | Removes up to 24 barriers and 16 atoms per flow after solution | Yes, but the past experience of "one barrier instead of three" has not yielded anything. Expect little: ≤0,1–0,3 ms, hypothesis |
| Block decomposition (8×8 tile as a sqrt decomposition block): empty sky groups come out before clearing the total memory and restoring normal | `ssao.comp:213-247` | Celestial pixels stop making 5 depth readings and 3 projections | Yes, the exit is one, if you check `shMaxSteps==0`. The species doesn't change. Winning - the share of the (sky in the market is large, in the interior zero) |
| Deinterliving: Offline reordering of queries in the spirit Mo | turn `f0` in `ssao.comp:250`; fog-shading `fog.frag` main_comp | Neighboring streams read neighboring texels;  NVIDIA to 2,3× | Rather yes: pass on the grounds is limited by delay (employment 28 %, sample 17 %).  Apple not checked. The decisive measurement on the 1 line is below |
| Mosaic of ID Groups (Streams, Gilbert) | dispatching `ssao`, `ssaoBlur`, `fog3d`, TAA | Less cross-over L2/SLC between groups | Unknown: the order of starting groups on Apple is not documented. Edit 5 lines, check the measurement |
| Mask of sectors of visibility (bitset) instead of 5×5 of an octahedral grid with a maximum in the cell | `ssao.comp` whole | Horizon slice: one step depth reading and mask from 32 bit. No back projection of the matrix on each sample and no shared memory `hitV` |  +1–4 % to GTAO on RTX 2080 (section 2). It's rewriting, the view is changing |
| Monotone stack or convex shell (line sweep, Timonen) | SSAO whole | The price is not dependent on the radius | It works in compute, but it's difficult. Author: in some cases slower than popular SSAO (section 2) |
| Prefix sum on z in SIMD group: 32 step = 32 band | `fog_view_lut.comp` |  8192 stream with a series chain of 32 steps.  262 144 will be independent streams and two streams `subgroupInclusiveAdd` | Yes, if the width subgroup = 32 (M1, NVIDIA). The gain is limited to the LUT share within Fog-LUTs, and it is not measured |
| Differences in prefixes by series of bits | `fog.frag` | Already implemented | — |
| The beat morphology of the (mask closing single holes: `m \| ((m<<1)&(m>>1))`) | fog-mask `fog.frag` | Less series, less reading 3D-LUT | Cheap, 3 operations, but ceiling small: Fog 0,6 ms. The view changes a little bit |
| Alternating samples by bits: 4 neighbor by 8 bit, then OR | `fog.frag` main_comp | 32 → 8 stream-sampling | Yes, if the t parameter is independent of the pixel depth (partition 3). Risk of halos on silhouettes |
| Fenwick / partial-sum (Baran) | epipolar fog | O(log n) ray | No: sequential ray circumvention section is (required 3) |
| The tree of the segments → 1D min-max Mipmap (Chen) |  `epTrace` 1024×2048 strings in transit VSM | Exact illuminated segments for O(l0·log d) | Yes, but when we go to 32, the bit doesn't pay off (section 3) |
| Sparse table (N-Buffers) | HiZ (`hiz_mip.comp`, `hiZ` R16 mipa, `renderer.cpp:628`); early-out SSAO | Maximum in an arbitrary rectangle for 4 reading instead of conservative mip | Partially: for long-range samples SAO is better than the usual pyramid with hardware mipe. Memory ×log, no mip filtering |
| Runner min (vHGW) / separable min 3×3 | the nearest depth of 3×3 in TAA | 9  2 in total memory | Works, but TAA rests on ALU at 80 %, the gain is small |
| Stage sorting (Onesweep) | particle sorting, BVH lamps according to Morton | — |  GPU is working; we have few elements on CPU. Not a hot spot |
| JFA | future SDF craters of a crumbling world; half-resolve | log n passageways | Yes |
| Bentley-Sachs Logarithmic Method / "Buffer + Reconstruction" | `SpaceIndex` (`items`, `interactiveObj`) | Now, every insert or deletion erases the index, and it is rebuilt to read more O(n log² n) | CPU, yes, (section 5) |
| Uniform grid + sorting by counting | `tickNear` × `collisionZn`, `detectNpc` | O(N·Z) → O(N + crossing) | CPU, yes, if N·Z is large (section 5) |
| Annealing (SA) offline |  16 template of SSAO samples, thresholds, noise mask | Fewer samples with the same type | Offline to Ryzen. Risk of overtraining in 4 places (section 6) |

Not tolerated. In each case, I didn’t find a place where they paid off:
- **Four Russian.** `bitCount`  `findLSB` hardware, table on 8-bit pieces of mask slower.
- **Mo literally**, non-reorder.
- **Divide & conquer DP and meet in the middle.** There is no such optimization problem in the frame.
- **Persistent structures.** There are no versions in the frame that need to be stored. Except for world-keeping outside rendering.
- **Wavelet tree.** The query "how many illuminated samples to the depth of D on the θ beam" is essentially the dominance of the θ beam 2D. But on GPU it is log σ of rank levels with dependent readings, and in 32 samples it loses to direct brute force.
- **Binary skeletal climbs.** The depth of the bone hierarchy is near 10, sequential passage is cheaper.

Checking order, my inference from the numbers of the report:
1. **First the border, then the optimization** (Psyho board, section 6). Two `ssao.comp` variants per measurement: (a) output immediately after normal return, no cycle; (b) `f0` is the same per group: `wangHashNoise(gl_WorkGroupID.xy)`. View (b) is broken, but time will tell how much trace eating incoherence. The report's figures hint that the "permanent part" is large. 16 sample-in 32 removed 1,4–1,5 ms in the forest and interior, that is 32 sample ≈ 2,8–3,0 sm 5,1–5,5. On the market, they shot 0,25 ms from 3,1 ms. It's a hypothesis, it depends on how the samples were cut.
2. Precise edits without changing the view: celestial groups, early blur output for homogeneous tiles (section 4), race and `break`.
3. Deinterliving if (b) shows a larger proportion.
4. Mask sectors (GTAO-VB) as a rewriting, by clip.
5.  `Fog-occlusion` tag ahead of `fog3d` in `prepareFog` to separate LUT and shading. Both jobs are under the same label `Fog-LUTs` — [`renderer.cpp:2507-2557`](../../../../Jivat/common/graphics/renderer.cpp).

### Gaps
- The proportion of SSAO traces eaten by an incoherent turn on the M1.  NVIDIA (2,3×) — DX11 on GPU 2014 without model name in text. No one has been tested on Apple.
- The order of starting groups and the size of L2/SLC on M1 Pro Apple does not publish. Will the ID mosaic be useful - only freeze.
- The distribution of the number of iterations of SSAO by groups was not removed (debugging output of `dbg` in the shader was commented on).

## 2. Horizontal AO as sweep line problem: stack, running maximum, total pixel work of one line

### Takeaway
The horizon in the direction can be considered a covering of the line. Horizon of P - maximum inclination (z_Q − z_P)/|Q − P| past-point Q. It's tangent to the top convex shell of the profile you've walked, and it's supported by a monotonous stack that pushes out, like Andrew's monotonous chain, behind the cushioned shell O(1).  Line-Sweep AO Timonen: price does not depend on radius. But the implementation is difficult (shell in the common memory), there is an intermediate buffer and collection passage, and even the author writes that in some places the method is slower than popular ones SSAO. For us, a more practical GTAO slice with a sector mask: the same "running maximum" inside the pixel, without exchange between pixels, plus deinterliving.

### Cited Findings
- LSAO considers obscuration in discrete azimuth directions, sweeping lines through depth buffers in each direction. Line points are inserted into a structure where the request for "the greatest overshadowing among those passed" is depreciated O(1). The quadratic complexity per pixel of the previous methods is reduced to linear complexity. The radius of the obscuration does not affect time, the frame "- a few milliseconds". In some cases, the method is slower than the popular SSAO approximations, but remains in real time — [Timonen 2013, EG Digital Library](https://diglib.eg.org/items/15b59d27-b234-4406-a50a-f4031d335895); [Semantic Scholar](https://www.semanticscholar.org/paper/Line%E2%80%90Sweep-Ambient-Obscurance-Timonen/b0deed414350188572cca2d6b6f2713a737d53cb). Best student article EGSR 2013.
- Author of LSAO on implementation "much much more difficult to implement than your standard SSAO". The convex shell should be carefully placed in groupshared and limited to heuristics. You need a prepass on CPU when changing the resolution and searching for the near field. We need compute shaders — [GitHub, BabylonJS #4939](https://github.com/BabylonJS/Babylon.js/issues/4939).
- Mask of visibility (Therrien, Levesque, Gilet 2023) instead of the angles of the horizon:
  - Nb = 32 sector `uint`. For the sample, the front angle θf and the angle of the "back" point θb (shift along the beam of view to a constant thickness are considered). Sectors from min to max are filled with a continuous series of bits, the mask is updated via OR. AO = 1 − popcount/Nb.
  - The pass price on RTX 2080 at 1920×1080: 8 samples - GTAO 0,49 ms, 0,51 ms; 16 sample, radius 2–3 — 1,12 and 1,13 ms. Denoise 0,3 ms. Overhead around 15 instructions per sample, 128 sectors more expensive by 5–10 %.
  - [arXiv 2301.11376](https://arxiv.org/abs/2301.11376)
- In our `ssao.comp` for each of the 32 samples:
  - hammersley corner (`sqrt`, `sin`/`cos`);
  - projection, reading depth, when hit, inverse projection for attenuation over distance;
  -  5×5 cell of the octahedral grid and maximum cell weight in shared memory (`hitV`, two halves in word).
  - The `i = i0*numIter + iter` sample order gives each iteration all the radii: it is a progressive "anytime" ordering.
  - [`ssao.comp:139-181, 61-79, 146`](../../../../Jivat/shader/ssao/ssao.comp); [`common.glsl:227-233`](../../../../Jivat/shader/common.glsl)
- Report: reduction of arithmetic and total memory won not, and a pack of four readings of depth made the frame worse at 0,4–1,8 ms. Report hypothesis – emphasis on employment due to registers and in the constant part before the cycle — [report 2026-11-07](../../../../reports/engine/2026-11-07-shader-optimisation/README.md).
- Measured depth for long-distance samples tested 2026-10-30 at 75 % and the price of SSAO 0,7 ms - no gain, the report advises to repeat when 100 %.  Scalable AO has a total gain of all techniques – 7× 2560×1600 — [McGuire etc. 2012](https://research.nvidia.com/publication/2012-06_scalable-ambient-obscurance). Bavoil it calculates both mixed resolution and "sub-optimal"mips, while there is a rotation for each pixel — [Deinterleaved Texturing](https://developer.nvidia.com/sites/default/files/akamai/gameworks/samples/DeinterleavedTexturing.pdf).
- The hit check quantizes the depth to 1/32768 (`floor(z*32768)`), i.e. 15 bit — [`ssao.comp:157`](../../../../Jivat/shader/ssao/ssao.comp). The engine already has HiZ R16 with mips — [`renderer.cpp:628`](../../../../Jivat/common/graphics/renderer.cpp).

### Inferences
- **Olympic formulation LSAO** (abstraction and author's words). Let the slice plane (the screen line sets the plane through the eye) the depth profile - points (x_j, z_j), go along x. Horizon P_i = max_{j<i} slope(P_i, P_j). This is a tangent request from a new point to the upper shell, and the new point then enters the shell itself. So when you insert, you push the tops from the stack that are below the tangent, and the top on the stack after the push is the horizon. Each point enters and exits once: O(n). This is exactly convex hull trick / monotonous chain. For obscuration with a radius of R, you need a horizon only on points in the window R. The window with a convex shell is already deque with removals from the tail, and the shell will have to be restored when removing old points. Hence, perhaps, the author’s "heuristics". Conclusion, not verified by the text of the article.
- **Price in our configuration** (conclusion):
  - Half resolution of 1728×959, 8 directions: about 13 million points on all lines, per one depth reading and an average ≤2 stack operation.
  - Intermediate buffer R16: 8 × 1,66 million × 2 B ≈ 26,5 MB of recording and the same reading when collected, of the order of 0,25–0,3 ms of the M1 Pro (~200 GB / s).
  - In terms of the number of readings, this is no better than the current "up to 32 samples": we have less than the previous one because of the early release. But the price does not depend on the radius, and we have a forest and interior three times more expensive than the market, most likely due to the radius in pixels.
  - The stack in registers with a dynamic index on Apple goes to the stack, this is directly noted in the code (`ssao.comp:59`). So, the shell should be kept in threadgroup: 16 vertices × 8 B × 64 = 8 KB stream per the group is comparable to the previous 6400 B `hitV`, which already limited employment.
  - Verdict: postponed, but this is a rewriting for days with an unfamiliar look (horizon with infinite thickness), winning on M1 is not proven. Not a first step.
- **Practical form of "running maximum" – GTAO with a mask of sectors**:
  - On the pixel 1–2 slice, on the 8 steps in each direction, on the step one reading depth and updating the mask through OR. No matrix back projection per sample, no total `hitV` memory, no maximum cell size.
  - Rough transfer of numbers Therrien on M1 Pro (~in 2–2,5 is times slower than RTX 2080 over TFLOPS and bandwidth) 16 samples at 2 Mpx ≈ 2–2,5 ms → about 1,6–2 ms on our 1,66 Mpx vs 3,1–5,5 ms tracing now. This is a conclusion with a large margin of error.
  - The sector mask is conceptually closest to the current 25-bit cell mask, so the view can remain similar and the thickness of objects even better. Take a clip.
- **Deinterlying for slices** even more profitable than for the current hemispheric samples: all layer streams have the same cut direction, and the readings go along the neighboring layer texels. For half SSAO, it is the 2×2 or 4×4 layer (quarter and sixteenth resolutions). Before that, you need a passage of the depth layout: R16 on the 15-bit test is enough, 1,66 million × 2 B.
- **Mini-"sweep"without rewriting:** divide the normalization between neighbors. The four readings of ±2 pixel depth for adjacent streams in the shared memory overlap  8×8 with 2 = 12×12 = 144 reading on 64 stream  5 × 64 = 320 is now. Conclusion: Reading savings are around 55 %, but this is ALU and memory, which are not limited by the report. I don't expect much.

### Gaps
- Can't read the full LSAO: [wili.cc](http://wili.cc/research/lsao/EGSR13_LSAO.pdf) gives incorrect certificate, dissertation on doria.fi answers 403. Directions, resolution, GPU and milliseconds LSAO not confirmed. That the structure is a convex shell, follows from the words of the author in BabylonJS #4939not from the text of the article.
- No GTAO measurements or sector masks on the Apple GPU. Assessment above - transfer of c RTX 2080.
- Min-max 1D mipmap for shadow volumes (Chen 2011) - this is about fog, section 3. For AO, no such application was found in the primary sources.

## 3. Volume shadows of fog as a problem of prefixes and queries on a segment

### Takeaway
The integral itself in the engine is already reduced to the difference of prefixes: cumulative 3D-LUT plus a series of bits of the mask. Visibility is also a one-dimensional problem: in the epipolar plane with directional light, the beam P is illuminated at r, if tilted (S[r] − z0)/(r − r0) greater than tg φ. So, for all the rays of the slice is the threshold on the common array - that is, offline dominance (count sorting + Fenwick). Exactly this is what the tree of partial sums of the Baran does, but it requires a consistent ray evasion and falls poorly on the tree GPU. Chen it was replaced by a static 1D min-max Mipmap Tree (of the segments). For our 32 mask, both beat 32 to direct readings. Real leverage: fewer readings per stream through the exchange of bits between neighbors and through an already straightened line `epTrace`.

### Cited Findings
- Path VolumetricHQ: `fog_view_lut_sep.comp` build-up 3D-LUT 128×64×32one flow on (x, y) with a series cycle over 32 layers of z: step `exp`, two samples LUT, two records `imageStore` — [`fog_view_lut.comp:45-103`](../../../../Jivat/shader/sky/fog_view_lut.comp); size — [`renderer.cpp:704-713`](../../../../Jivat/common/graphics/renderer.cpp). Then the `fog3d.comp` (`fog.frag -S comp -DVOLUMETRIC`, [`shader/CMakeLists.txt:317`](../../../../Jivat/shader/CMakeLists.txt)): flow per half pixel (8×16), 32 sample `textureSm1` in a straight line space of the shadow map from the point at the camera to the surface, with a shift of IGN, the result is a 32-bit mask in the `occlusionLut` R32U — [`fog.frag:95-134, 206-223`](../../../../Jivat/shader/sky/fog.frag). Both jobs are under the mark `Fog-LUTs` — [`renderer.cpp:2503-2559`](../../../../Jivat/common/graphics/renderer.cpp).
- `fog.frag` reads the mask to the nearest neighbor, bypasses the series through `findLSB` and takes `textureLod(fogLut, uv, dd)` at each boundary of the series: light per segment is equal to the difference in the prefixes of the cumulative LUT — [`fog.frag:136-166`](../../../../Jivat/shader/sky/fog.frag).
- On the way VSM straightening already there is:
  - `fog_epipolar.comp` on the epipolar section (group on the cut) finds through the atoms of the general memory min. / max. t depths — [`Jivat/shader/epipolar/fog_epipolar.comp`](../../../../Jivat/shader/epipolar/fog_epipolar.comp).
  - `fog_epipolar_occlusion.comp` per pixel makes 32 `texelFetch` into the `rayData` string of its slice — [`fog_epipolar_occlusion.comp:47-75`](../../../../Jivat/shader/epipolar/fog_epipolar_occlusion.comp).
  - `epTrace` — R16 1024 × 2048 (sample) — [`renderer.cpp:2591`](../../../../Jivat/common/graphics/renderer.cpp).
  - Whether VSM is enabled on Mac by default, decides `CommandLine::isVirtualShadow()` — [`shaders.cpp:78`](../../../../Jivat/common/graphics/shaders.cpp).
- Baran et al. 2010:
  - In a suitable coordinate system, the visibility function has a regular structure. The integral of a homogeneous single-dispersing medium is considered to be partial sum trees;  CPU is 17–120 times faster than the march.
  - Errata compared to the epipolar sample (2264 cut) Sibenik — 31 ms vs. 39 ms scattering (1,25×), Trees — 43 ms vs. 78 ms (1,8×).
  - [MIT CSAIL, project](https://groups.csail.mit.edu/graphics/volumeshadows/)
- Chen, Baran, Durand, Jarosz 2011:
  - After the epipolar straightening of the shadow map, each camera beam follows one line. Above the row is built a complete binary tree min/max (log2 d ping-pong passes, layout by levels from the root in the 1), and bypass searches for illuminated segments beyond O(l0·log d), where l0 is the number of illuminated segments up to the first blocker.
  - Dr. Baran's method of "requires an incremental traversal of multiple camera rays in a particular order, making it difficult to utilize the full parallelism of a GPU". Chen remove the dynamic partial sum tree and straighten the camera.
  - GTX 480, 1280×960,  4K shadow map: complete 11 / 18 / 24 / 7 ms (Sibenik / Sibenik with texture light / Trees / Terrain). Baran  GPU: 31 / — / 43 / 29 ms, i.e 2,8× / — / 1,8× / 4,1×. BOTTOM: 113 / 144 / 286 / 43 ms, i.e 10× / 8× / 12× / 6×.
  - All intersections of the beam with the elevation field are needed, not just the first.
  - [Chen et al. 2011, PDF](https://cs.dartmouth.edu/wjarosz/publications/chen11realtime.pdf); [project](https://groups.csail.mit.edu/graphics/mmvs/)
- Yusov (Intel, GDC 2013) combined the epipolar sample with 1D min/max binary trees — [GDC Vault](https://gdcvault.com/play/1017716/Practical-Implementation-of-Light-Scattering). Taming behind closed access.

### Inferences
- **Reducing to Dominance** (my conclusion, geometry). Orthographic light, epipolar plane, coordinates r across the light rays and z along the. Camera beam from (r0, z0) at an angle φ z(r) = z0 + tg φ·(r − r0). It's covered in r, if z(r) < S[r], piece eat s[r] = (S[r] − z0)/(r − r0) > tg φ at r > r0. Massif s[] a cut-off common to all rays. "How much is illuminated to the depths R()φ" is number s > tg φ on prefix [r0, R()φ:)Two-dimensional dominance. Offline: sort the rays by φ insert r into Fenwick as the threshold passes — O((n + m) log n) per slice. This is, in fact, a tree of partial sums Baran (conclusion: their article about "partial sum tree" and the sequential circumvention of the rays converges with this formulation, but the calculations of their article I did not read – PDF is more than 10 MB, did not load). On GPU, this is a consistent relationship in φ, Chen explicitly calls it an obstacle.
- **Why min-max Mipmap is not paying off** (conclusion). Our output is 32 point samples, not exact segments. 32 `texelFetch` R16 line-by-line `epTrace` — it 64 B useful data, all in one line 2 KB, cache-friendly. Tree bypass in 10 levels with branching per stream more expensive. It pays off only if you raise the quality (exact boundaries instead of 32 bit and instead of IGN noise) at the same price. Then R16G16 1024 × 2048 × 2 level ≈ memory 8 MB and log2 1024 = 10 building passes.
- **What really cuts the sample into `fog3d`** (conclusion):
  1. * t, which is independent of depth*: bits over fixed distances [dFogMin, dFogMax] (preferably on a logarithmic scale) instead of [dFogMin, z pixel]. Then the mask is a function of the beam only, and the depth of the pixel selects the prefix of the mask: `mask & ((1u<<k(z))-1)`. It's exactly "a prefix request.".
  2. *Alternation of samples*: in 2×2, each stream counts 8 from 32 (bits i number squared mod 4), then OR via `subgroupQuad` or group memory 8×16. Samples of shadow map 32 → 8 per stream, that is, 53 million → 13 million per frame at 1,66 Mpix. The neighboring rays are almost parallel, the divergence is a subpixel. Depths of neighbors after p. 1 no one is in charge of each of them.
  3.  `fog.frag` must calculate `dd` from the new parameter. The view changes: near pixels get fewer bits per segment, if you do not take the logarithmic scale. Take a clip. Nope. 1 bit-exchange gives halos on silhouettes.
- **LUT scan** (conclusion). Recurrentness T_{i+1} = T_i·t_i, S_{i+1} = S_i + T_i·a_i — composition of affinity maps, monoid as in "Range Affine Range Sum". It does not need to be made monoid in the shader: the optical depth τ is the usual prefix sum, T = exp(−τ), and S is the prefix sum of the works T_{i−1}·a_i. Primary 32 layers = 32 stripes SIMD two `subgroupInclusiveAdd` (on vec3) instead of a chain of 32 dependent steps.  262 144 streams instead of 8192 — ≈512 per core M1 Pro. Survive GPU: Yes. We need a backup for this subgroup ≠ 32. Winning unknown: LUT ’s share in Fog-LUTs is not measured.
- **Amortized LUT** () LUT does not read depth and depends only on the camera, sun and sky matrixes. Parameterization relative to the sun and zenith (like Hiller’s sky-view LUT) would remove the dependence on camera rotation, and LUT could be updated in parts in a few frames. The remodeling is noticeable, the view must be checked.
- Prefix differences in `fog.frag` are already optimal in the number of LUT readings: one reading per boundary of the series. The bitwise "closing" of the mask (section 1) reduces the number of series, but the ceiling is 0,6 ms.

### Gaps
- What is the default Mac path (`fog3d.comp` with `shadowMap[1]` or `fog_epipolar_occlusion.comp` with VSM), the code is not clearly visible: it depends on `isVirtualShadow()` in the command line.
- The proportion of LUT and shading inside 1,2–2 ms Fog-LUTs is not measured: a separate label is needed.
- Full text Barana (vs.pdf greater than 10 MB not loaded) and Yusov GPU Pro 5 / GDC 2013 not read. The mechanics of the partial sum tree are derived by me.
- Hiller numbers (froxel 32³, sky-view 0,27 I) found it only in secondary sources, I do not quote it as a fact.

## 4. Separable filters and SSAO blur: which of "O(1) per pixel" works with depth in mind

### Takeaway
For a nonlinear (deep) filter with a radius of 3, no O(1) tricks win: running box, SAT, recursive filter, grid, domain conversion. Their constant is greater than seven withdrawals from the total memory. Other levers. Early output for a homogeneous tile: accurate, without changing the view - now there is "only for all"shaded, and you "need for all" (open sky, empty earth). Blurring in half resolution with upscale in depth: work is four times less, the view changes. O(1)-the filters are only useful at radius ~8–16.

### Cited Findings
- Blurring SSAO:
  - Operates in **full-fledged** resolution: `ssaoBlur` size `zbuffer`, full frame dispatch — [`renderer.cpp:2479, 2500`](../../../../Jivat/common/graphics/renderer.cpp). It's the upscale of half AO — [`docs/performance.md`, record 2026-10-29](../../../../docs/performance.md).
  -  8×8 loads the 15×15 rim (two texture readings per element: AO and depth). Horizontal passage goes on 14 lines, vertical - on the 8 — [`ssao_blur.comp:13, 71-84, 99-113`](../../../../Jivat/shader/ssao/ssao_blur.comp).
- The spatial weight of the blur is constant: `exp2(-R2*blurFalloff - ddiff*ddiff)`, where R2 = 9 is the square of the radius, not the square of the radius i². For = 1,5, the multiplier is exp2(−2) = 0,25 for all six neighbours. The core is a "box with a heavy center" × Gaussian in terms of the difference in linear depth — [`ssao_blur.comp:10-15, 37-55`](../../../../Jivat/shader/ssao/ssao_blur.comp).
- Early blur output: if the maximum AO in the tile is less than 0,001, the shader writes 0.  `ssao.comp` is stored in 1 − occlusion — [`ssao.comp:281`](../../../../Jivat/shader/ssao/ssao.comp); `ambient_light.frag` multiply by the value read, i.e. 1 = is openly — [`ambient_light.frag:42, 93`](../../../../Jivat/shader/lighting/ambient_light.frag). So the output only works for tiles that are completely shaded — [`ssao_blur.comp:86-96`](../../../../Jivat/shader/ssao/ssao_blur.comp). Sky pixels SSAO receiver occlusion = 0meaning 1,0 — [`ssao.comp:114-118`](../../../../Jivat/shader/ssao/ssao.comp).
- Report experience: 16×16 groups in blur did not change time — [report 2026-11-07](../../../../reports/engine/2026-11-07-shader-optimisation/README.md).
- Van Herk / Gil–Werman:  max/min running on a segment no more than 3 comparison per element at any window size; blocks of length L, forward and reverse running maximum — [Leptonica docs](https://tpgit.github.io/UnOfficialLeptDocs/leptonica/grayscale-morphology.html); [arXiv cs/0610046](https://arxiv.org/pdf/cs/0610046v3).
- SAT gives a box of variable width per 4 sample per pixel; construction - scans of rows and columns — [GPU Gems 3, slur. 39](https://developer.nvidia.com/gpugems/gpugems3/part-vi-gpu-computing/chapter-39-parallel-prefix-sum-scan-cuda).
- Domain Transform (Gastal, Oliveira 2011): isometry of image curves in 5D to straight lines. Edge-saving filtering – a sequence of one-dimensional passes beyond O(N), the first such filter for real-time color images on any scale — [project](https://www.inf.ufrgs.br/~eslgastal/DomainTransform/).
- The mask of visibility Therrien: denoising 0,3 pr 1080p and 0,1 HS in half-permit for RTX 2080 — [arXiv 2301.11376](https://arxiv.org/abs/2301.11376).

### Inferences
- **The work account is now** (code-out):
  - 6,63 Mpixel × (1,75 + 1) of passage × 6 of neighbors ≈ 109 million `exp2` per frame.
  - Rim 225 elements on 64 output × 2 reading ≈ 7 texture readings on output pixel, i.e. ≈ 46 million readings.
- **Precise early exit** (output). Add `atomicMin` to `atomicMax` in tiles. If max − min < ε, each output is equal to this value: the weights are normalized and all inputs are the same. Write the meaning and go out immediately, even before the horizontal passage. This sums up the current output of "all 0" to "all 1"(sky, open flat earth, where samples above the plane do not fall). Winnings - the proportion of such tiles; in the market and in the forest with the sky can be noticeable, in the interior near zero. Editing 5 lines.
- **Half-permission** (conclusion). Blurring on 1,66 Mpix, then upscale 2×2 at the nearest depth (4  AO and 4 depth readings) in `ambient_light.frag` or separate easy pass. The blur job drops by about a 4 -fold (0,8–1,6 → ~0,2–0,4 ms plus ~0,1–0,2 ms apscale). The view on the silhouettes changes, take the video.  2026-10-29 's solution deliberately combined blur and upscale - to revisit with measurement.
- **What doesn't work and why** (conclusion):
  - Running boxing or SAT. Weight depends on the pair (center, neighbor), the amount does not decompose into the difference in prefixes. The center can be quantized by K levels (bilateral grid / Porikli–Yang: K boxes), but with K ≥ 4 and seven drawbacks, it is more expensive than a straight cycle.
  - Domain transform. Prefixes with two pointers in the converted coordinates of the line are also prefixes – sequence along the line and extra passage, with a radius of 3 does not pay off. Disclaimer: This is the same "prefix + two pointers", only for large radii. If AO goes on frames with wide blur (8–16), it should be returned to it.
  - Segmented scan (resetting the amount at depth breaks) gives hard edges instead of soft weight: another kind of scan.
- **Symmetry of scales**: w(x, x+i) = w(x+i, x) counts twice in adjacent streams. Keeping it in shared memory is more traffic than saving `exp2`. Don't.
- **Little change**: `exp2(-R2*blurFalloff)` —  0,25 constant, it should be removed from the cycle; the compiler is probably already doing this. The species doesn't change.

### Gaps
- The share of homogeneous tiles (all 1,0) in four places is not measured; it's coming from a debugging output or a counter in a shader.
- I did not find the source with the measurement of O(1) filters with the depth against the straight core at a radius of 3 on the surface of the surface GPU. The withdrawal of "losing" from the account of transactions.

## 5. CPU: "who is nearby", visibility, sorting and selection, order of operation for caches

### Takeaway
On CPU with our N (hundreds of NPC nearby, thousands of items and vapoints) asymptotics are rarely the main focus. `world_logic` (3–4) `parallel_animation` (4–6,5 ms) is a job for every NPC, not a search. But there are places in the code where the Olympiad structure removes peaks and squares:
- `SpaceIndex` re-organize entirely for O(n log² n) after each insertion or removal of the object; treated with `nth_element` and "buffer + rearrangement" by Bentley-Sax.
- The nearest enemy and body are looking for all the neighbors NPC, O(K²) on perception.
- Collision zones are checked by complete enumeration, O(K·Z) on tick.
- The nearest vapoint is searched for a complete brute force.

The first thing you need is the counters of these places, not the rewriting.

### Cited Findings
- Magazine: The next step on CPU is animation of far and unseen NPC less frequently (`parallel_animation` 4–6,5 ms)  NPC logic by parts per frame and spatial grid for "who is next" (`tick`, `world_logic` 3–4 ms). On Vulkan, the frame rests on CPU (~10 ms) — [`docs/performance.md:641-643`](../../../../docs/performance.md); [report 2026-11-07](../../../../reports/engine/2026-11-07-shader-optimisation/README.md).
- `SpaceIndex`:
  - `add` and `del` clears the index; next `find` rearrange it `buildIndex`where at each level the recursion is complete `std::sort` axisally, that is O(n log² n).
  - `del`  `hasObject` – Linear Search.
  - Dynamic objects (the subject has physics: `Item::isDynamic() = !physic.isEmpty()`) are in a separate list of `dynamic` and moved to the field of physics **each** `find`.
  - The request extends the radius by constant 675 units.
  - Indices two: `interactiveObj` and `items`.
  - [`spaceindex.cpp`](../../../../Jivat/common/world/spaceindex.cpp); [`worldobjects.h:243-244`](../../../../Jivat/common/world/worldobjects.h); [`item.cpp:307-309`](../../../../Jivat/common/world/objects/item.cpp)
- `WorldObjects::tick`:  `npcNear` is going to cross all NPC squared distance of the hero (up to 30 m - `AiNormal`, up to 60 m - `AiFar`, further `AiFar2`). `tickNear` checks every NPC against every other `collisionZn` — [`worldobjects.cpp:702-726, 873-881`](../../../../Jivat/common/world/worldobjects.cpp).
- `detectNpc(x, y, z, r)` — squash NPC world — [`worldobjects.cpp:1180-1188`](../../../../Jivat/common/world/worldobjects.cpp).
- `updateNearestEnemy` and `updateNearestBody` for every challenge of perception, we take the whole thing `npcNear` name `canSenseNpc` each candidate is closer to the current best — [`npc.cpp:6720-6764`](../../../../Jivat/common/world/objects/npc.cpp).
- `WayMatrix::findWayPoint(at, filter)`  `findNextPoint` – search all points, for each closer point – call `std::function`. Search by name and `findFreePoint` — `lower_bound` by sorted array — [`waymatrix.cpp:113-150, 184-206, 314`](../../../../Jivat/common/world/waymatrix.cpp).
- List of NPC bodies for rays and collisions: `frozen` sorted by x, moving in `body` without order. `onMove` checks whether the element is left between neighbors, and only if not - transfers it to the unsorted part; periodically `std::sort` — [`dynamicworld.cpp:406-500, 725`](../../../../Jivat/common/physics/dynamicworld.cpp).
- `updateAnimation` parallel (`Workers::parallelTasks`). Invisible NPC outside the frame and its shadow are updated once in `rate` frames with their phase and save up `dt` — [`worldobjects.cpp:988-1040`](../../../../Jivat/common/world/worldobjects.cpp).
- Static B tree or Eytzinger wins `lower_bound` at times only on arrays more cache, and on small arrays more cache — "slightly worse" — [Algorithmica](https://en.algorithmica.org/hpc/data-structures/s-tree/).

### Inferences
- **`SpaceIndex`** (output, CPU, will survive):
  1. `nth_element` instead of `sort` at each level, the O(n log n) is constructed. Editing one line of meaning.
  2. Bentley-Sachs logarithmic method or more "simply: static tree + small buffer". New objects go into a buffer that moves linearly; so already done `dynamic`. Deletions are marked with a flag. Perestroika – when the buffer is greater than √n or times in N frames. Depreciated O(log n) on insertion instead of O(n log² n) first `find` after.
  3. Dynamic objects (falling weapons, arrows with physics) to keep in a uniform grid, updated when moving, and not to go through each of them `find`.

  Benefits - frame peaks when objects fall out in battle, not the average frame. I need a `buildIndex` counter in FrameProfile.
- **The nearest enemy and body** (conclusion) O(K²) on perception.  K = 150 is ~22 thousand squares of distance, spread over the period of perception – microseconds. Expensive here `canSenseNpc` (visibility). Olympic reception – bypassing candidates by increasing distance (sorting K or grid rings) and stopping at the first visible. In the current arbitrary order, `canSenseNpc` is called for the closest answer plus for the "records" among the far-flung ones. Expected number of records in random permutation is the harmonic number H_K ≈ ln K + 0,58, about 5–6 at K = 150. There are no extra calls in order of distance. Savings – about H_K visibility calls per NPC lap; you only need to use `canSenseNpc` if you see it in your profile.
- **Collision zones** (output:) O(K·Z) per tick. Sorting zones by x with two pointers (sweep and prune, as already done for NPC bodies) or a network with a ~ zone-size cell give O(K + Z + intersections). Pays off at Z in the hundreds; number of zones in the world not checked.
- **Nearest vapoint** (conclusion:)points are static.  XZ bypassing rings: O(1) on average instead of O(W) with call `std::function`. Or the kd tree is the same implicit tree `SpaceIndex`.  W in thousands is 10–30 μs per call; it is important only if there are many challenges (seeking a way for many people NPC immediately).
- **"Who's Near" for everyone** ()conclusion N ≈ 10³ plethora posture SoA-massive `float` - units of microseconds. The problem is not O(N), but the scattering of `Npc` objects over memory: `unique_ptr`, a huge class. Lesson Algorithmica: with n ~ 10³ layout memory more important than asymptotic. A separate array of positions and flags, updated once per tick, cheaper than any grid.
- **Animation budget as anytime** (conclusion:)There is already a roundabout with phase. The next step in the spirit of heuristic contests is to prioritize the accumulated error (delayed `dt` × screen size or importance) and budget microseconds per frame: update NPC first with the biggest error until the budget runs out. Greed for a "price mistake" as in the backpack problem. Price: One pile or `nth_element` by N.
- **Connectivity for finding a path** (output:)if `wayTo` often searches for unattainable goals, markup the component of a static vapoint graph (BFS once; DSU — if the graph is completed,) O(1) cuts off the obviously empty search. How often this happens, I didn’t check.
- **Almost sorted**:  NPC bodies after small shifts sorted by inserts  O(n + inversion) vs. O(n log n) y `std::sort`. Classic sweep and prune. The win is small at n in the hundreds.

### Gaps
- No profile: how much are `buildIndex`, search `dynamic`, `tickNear` and `canSenseNpc` in the frame. I don't know the number of collision zones and vapoints in the world.
- I didn't check how it worked `wayTo` (A* or Dijkstra,) and how often he doesn't find his way.
-  Jolt 's wide phase is not explored: it's a third-party library with its own trees.

## 6. What do heuristic contests (AHC, Hash Code, Marathon Match) teach with a frame budget

### Takeaway
The frame is a heuristic Contest with a limit of 16 ms: the solution "anytime", delta evaluation, honest local tester and offline constant selection. Direct transfers:
- progressive samples with the correct stopping criterion we (have broken the criterion, section 1);
- budget instead of a fixed number of steps;
- offline annealing of SSAO sample template and noise against the benchmark on captured footage, with checks on deferred places;
- measurement discipline (A B B A, noise testing, first win boundary).

Ready-made blue noise masks (STBN) are better than your own annealing.

### Cited Findings
- Psyho, winner of the AtCoder World Tour 2025 finals in heuristics:
  - Local search is sufficient to anneal and beam search.
  - Temperature schedule t = t0·(t1/t0)^.
  - The score must be dynamic: each change is O(1), only delta is considered (#66).
  - Road time challenges: 1 thousand calls once cost more than a second (#67).
  - Keeping the best, not the last, solution (#18).
  - Local tester with multithreading and relative score, 2–5 thousand tests for running at a spread of results (#53).
  - Fixing bugs first, they ruin feedback (#30).
  - Before optimizing, extend the time limit to see if winning the job is worth it (#28).
  - [Psyho, thread](https://threadreaderapp.com/scrolly/1605570944537280512)
- Spatiotemporal Blue Noise Masks (Wolfe  EGSR 2022): A separate blue noise mask per frame gives white noise over time, slow convergence and instability under the time filter. STBN blue in space and time; mask and code NVIDIAGameWorks SpatiotemporalBlueNoiseSDK — [NVIDIA Research](https://research.nvidia.com/publication/2022-07_spatiotemporal-blue-noise-masks).
- Georgiev, Fajardo 2016: blue noise masks correlate samples of neighboring pixels, the error becomes blue noise — [SIGGRAPH history](https://history.siggraph.org/?p=87585). The procedure for optimizing the mask (annealing, exchanges) in the sources was not confirmed.
- Our SSAO takes white `wangHash` noise per pixel, IGN commented — [`ssao.comp:249-250`](../../../../Jivat/shader/ssao/ssao.comp). 16  32 was replaced by −0,25 / −1,4 / −1,5 ms, but the type changed — [report 2026-11-07](../../../../reports/engine/2026-11-07-shader-optimisation/README.md). The lamps were not sampled (the#897) - in the same place.
- The measurement test bench already works as a local tester: order A B B A, `PERF_REPEAT` and repeat scatter as noise estimation ("within noise"). The Mac series waited for GPU to load below 30 % because load average doesn’t show anyone else’s load — [`docs/performance.md`](../../../../docs/performance.md); [report 2026-11-07](../../../../reports/engine/2026-11-07-shader-optimisation/README.md).

### Inferences
- **Anytime stop-and-stop** (conclusion). SSAO it is progressive: each iteration takes a sample of all radii. He misses it:
  - (a) the criterion by quantile rather than by group maximum (section 1);
  - () budget: maximum iterations from the time of the (previous frame `GPU mean` feedback), not the constant 8.

   Psyho Lesson on Expensive Time Challenges: The decision to take once per frame on CPU, and to transfer the number of iterations to the shader by constant.
- **Offline annealing of sample template** (conclusion):
  - Capture depth and normals with 4 bench locations (market, forest, interior, harbor) plus 2–3 deferred.
  -  AO from the same `ssao.comp` in 1024 samples, after the same blur 7×7.
  - Variables: 16 directions and radii, the law of rotation (or index in the mask STBN), thresholds `isSolved`, `sphereLen`, `blurSharpness`.
  - Annealing progress - shifting one sample. Delta score: store the sample contributions per pixel, and for the maximum cell - the two best values in the cell, then the change in one sample is recalculated for O(1) per pixel instead of the pixel O(S).
  - Target: MSE after blur (sees the user exactly that) plus a penalty for the number of iterations.
  - Count on Ryzen (CPU, `gq batch`) Mac.
  - Risk of retraining in four places. The same lesson was already with the calibration of the fights, rejected on the delayed sample. Therefore, the delayed sample is decided, and the view is taken by the user via the clip.
- **First, ready**: STBN instead `wangHash`. One 64×64×64 texture and one reading instead of a hash – it is likely to give a "16 sample with the view of 32" under TAA and blur. Cheaper than your own annealing. Annealing is the second step if STBN is not enough.
- **Selection of fog constants** (output:)number of steps (32), scale t (linear or logarithmic, partition 3), resolution LUT (128×64×32 vs 64×32×32). Black box paired with "MS + error against the benchmark on 128 steps", then A B B A in the test environment.
- **"Extend the limit of" = to the limit**: before each edit - an option that throws away the work entirely. How `JIVAT_GPU_SKIP` for the passages, so inside SSAO - "no cycle" and "`f0` by group" (section 1). It immediately shows the ceiling as advice Psyho #28.
- **Staff budget for CPU** — "anytime": NPC logic in parts, as the magazine already plans, and priority animation (section 5).

### Gaps
- I did not find a published AHC analysis, where the time limit is transferred to the render. Analogy is my conclusion.
- How Georgiev and Fajardo optimized the mask (annealing or void-and-cluster), according to available sources, has not been confirmed.
- There is no STBN measurement against white noise on our 7×7 blur and TAA. Winning "16 samples with the view of 32" - hypothesis, check with a clip.
