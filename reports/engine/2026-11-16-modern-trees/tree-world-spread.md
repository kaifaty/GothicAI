# Price frame with 1 024 fir trees all over Khorinis

25 november 2026. Check how the price of the frame changes if the same 1 024 ate A moved from the forest square near the Akila farm throughout the whole world `NEWWORLD`.

## Placement

[Settings script](tree-world-spread/spread.py) takes height from the base triangles. It discards water, buildings, rocks, other unusable materials and roads (a `PATH` or `ROAD` sign in the name of the material or texture). At the base of each trunk, the ground is checked in the center and at a distance of 0,5 m in four directions. Five heights, he takes the lower. Sea boundary −7,02 m separate excludes sections of the bottom without a triangle of water on top.

On the raster 4 × 4 fitting 0,3387 km², density 30,23 ga. Grid of reference 32 × 32 step-by-step 6,6 m takes about 0,0446 km² density 229,57 ga. In the top layer, the raster counted 0,8428 km² water 0,4109 km² rock 0,0404 km² buildings other artificial surfaces 0,0213 km² road 0,0076 km² ground sea-level 0,0006 km² material. Raster estimates the area horizontally. Exact altitudes and exceptions at landing sites are checked by the intersection of the beam with triangles.

The 7 grain grid has a pitch of 16,88 m and a shift to ±4,22 m on each axis.  9 486 cells meet the landing conditions 1 092.  159 chunks are occupied by 64 × 64 m, the minimum gap between the barrels by XZ — 8,84 m. Multiple points reproduced by recalculation. All 403 chanks of the original geometry matched SHA-256 with the base Ryzen.

V `~/.local/share/gothic-ai/remaster/trees-fir/world-spread/` lay `forest-1024/`reference `content` on the same set `layout.json` and `SHA256SUMS`.  366 files have only changed `worlds/NEWWORLD/vobs.json`.  1 024 firs moved positions and limiting volumes, rotation and scale matrices coincided. The ×4 hierarchy, L1–L4 levels and imposter matched `crown-fix/forest-1024` by byte.

## Test setup

Ryzen 3950X, RTX 3080, Vulkan IMMEDIATE, TAAU 1280 × 720 → 2560 × 1440. Control Binary C `3af6f2c67`, regular VSM, GI, HiZ, tree shadows and wind attenuation. For new launches, `JIVAT_TREE_BOUGH_LOD=1`, `JIVAT_GPU_PASSES=1` and `JIVAT_VSM_STATS=frames`.  40 is scheduled from warming up in the first scene of each launch, to 26 from boot and to 80 from the process. The first 250 ms.

- **R1** — spruces, three cameras of the `perf-trees` archive route from [party 1](tree-8ms.md). The passage begins at the same position of the hero. For comparison, both archival shoulders are taken C.
- **R2 and R3** — the first `market` and `meadow` cameras from `perf.sh`, combined into a single scenario with the same shutter speeds. R2 using separated spruces, R3 - the original forest.  `streaming-flythrough.bench` flight is not on the list of places `perf.sh`. It wasn't filmed.

Archival C used the crown of variant B and `JIVAT_VSM_STATS=0`.  R1 windows are shorter and the shutter speed is longer before the first window. During this time, the playing hours continue to go. Comparison of R1 with C gives historical benchmark. The effect of the arrangement checks the pair R2/R3 with one version of the asset and one profiling mode.

## Result

The control shoulders of `01-control` and `04-control` are in the `/mnt/shared/gothic-ai/tree-8ms-batch1/result-20261125T135755Z/`.

The full frame time is taken from the intervals between the sent frames. FPS — number of intervals divided by their total time. SM — second-second average of the frequency inside the window. Differences in personnel shares are indicated in percentage points.

| Window | Run | Intervals | Frame P50 / P95, ms | FPS | ≤8 ms, % | SM, MHz |
|---|---|---:|---:|---:|---:|---:|
| Inside | 01-control | 287 | 12.384 / 15.358 | 76.78 | 0.00 | 1880 |
| Inside | 04-control | 282 | 12.548 / 15.433 | 75.46 | 0.00 | 1880 |
| Inside | R1 | 407 | 7.356 / 8.194 | 134.06 | 92.38 | 1890 |
| Passage | 01-control | 341 | 11.113 / 12.399 | 89.89 | 0.00 | 1845 |
| Passage | 04-control | 339 | 11.197 / 12.627 | 89.30 | 0.00 | 1826 |
| Passage | R1 | 340 | 8.724 / 10.516 | 111.72 | 0.00 | 1890 |
| Low sunshine | 01-control | 224 | 15.768 / 17.583 | 63.27 | 0.00 | 1882 |
| Low sunshine | 04-control | 223 | 15.884 / 17.423 | 63.14 | 0.00 | 1875 |
| Low sunshine | R1 | 306 | 8.763 / 10.134 | 111.44 | 0.00 | 1875 |
| Market | R3 | 587 | 7.948 / 9.295 | 123.91 | 54.34 | 1722 |
| Market | R2 | 607 | 7.726 / 8.517 | 128.00 | 74.63 | 1905 |
| Lug | R3 | 595 | 7.887 / 8.729 | 125.20 | 66.05 | 1905 |
| Lug | R2 | 601 | 7.811 / 8.509 | 126.53 | 75.54 | 1884 |
| Inside | R1 − mean C | — | -5.110 / -7.202 | +57.94 | +92.38 | +10 |
| Passage | R1 − mean C | — | -2.430 / -1.997 | +22.13 | +0.00 | +54 |
| Low sunshine | R1 − mean C | — | -7.063 / -7.369 | +48.24 | +0.00 | -4 |
| Market | R2 − R3 | — | -0.223 / -0.778 | +4.09 | +20.29 | +183 |
| Lug | R2 − R3 | — | -0.076 / -0.220 | +1.33 | +9.49 | -21 |

 GPU pass times are given as P50 / P95 in milliseconds.

| Window | Run | GBuffer | VSM-rendering | GI-Lighting | HiZ-history-depth | Bough-cut |
|---|---|---:|---:|---:|---:|---:|
| Inside | 01-control | 2.897 / 3.205 | 3.192 / 3.440 | 1.442 / 1.704 | 0.093 / 0.103 | 0.407 / 0.729 |
| Inside | 04-control | 2.918 / 3.177 | 3.224 / 3.354 | 1.444 / 1.690 | 0.093 / 0.105 | 0.393 / 0.705 |
| Inside | R1 | 1.436 / 1.455 | 0.922 / 0.950 | 0.488 / 0.519 | 0.110 / 0.111 | 0.318 / 0.321 |
| Passage | 01-control | 2.881 / 3.278 | 2.826 / 3.034 | 1.087 / 1.292 | 0.053 / 0.068 | 0.368 / 0.574 |
| Passage | 04-control | 2.896 / 3.295 | 2.840 / 3.043 | 1.225 / 1.305 | 0.052 / 0.068 | 0.361 / 0.566 |
| Passage | R1 | 1.529 / 1.674 | 0.742 / 0.814 | 0.794 / 0.896 | 0.077 / 0.088 | 0.310 / 0.313 |
| Low sunshine | 01-control | 2.910 / 2.964 | 7.148 / 7.987 | 1.776 / 2.008 | 0.057 / 0.067 | 0.385 / 0.626 |
| Low sunshine | 04-control | 2.918 / 3.129 | 7.201 / 8.029 | 1.773 / 2.017 | 0.057 / 0.069 | 0.377 / 0.584 |
| Low sunshine | R1 | 1.588 / 1.608 | 1.908 / 1.965 | 0.888 / 0.941 | 0.085 / 0.098 | 0.313 / 0.316 |
| Market | R3 | 0.141 / 0.147 | 0.267 / 0.284 | 0.323 / 0.343 | 0.027 / 0.028 | 0.009 / 0.010 |
| Market | R2 | 0.293 / 0.296 | 0.300 / 0.312 | 0.295 / 0.306 | 0.026 / 0.027 | 0.311 / 0.312 |
| Lug | R3 | 0.152 / 0.160 | 0.245 / 0.254 | 0.372 / 0.503 | 0.048 / 0.048 | 0.009 / 0.009 |
| Lug | R2 | 0.973 / 1.000 | 0.686 / 0.714 | 0.622 / 0.744 | 0.040 / 0.041 | 0.308 / 0.310 |
| Inside | R1 − mean C | -1.472 / -1.735 | -2.286 / -2.447 | -0.954 / -1.178 | +0.016 / +0.006 | -0.081 / -0.396 |
| Passage | R1 − mean C | -1.359 / -1.612 | -2.091 / -2.225 | -0.362 / -0.402 | +0.024 / +0.020 | -0.054 / -0.257 |
| Low sunshine | R1 − mean C | -1.326 / -1.438 | -5.266 / -6.043 | -0.886 / -1.072 | +0.028 / +0.030 | -0.068 / -0.288 |
| Market | R2 − R3 | +0.152 / +0.148 | +0.033 / +0.029 | -0.028 / -0.037 | -0.001 / -0.001 | +0.302 / +0.302 |
| Lug | R2 − R3 | +0.821 / +0.841 | +0.441 / +0.460 | +0.250 / +0.242 | -0.008 / -0.007 | +0.299 / +0.301 |

Medians of frame-by-frame meters of the submitted geometry.

| Window | Run | Clusters of crowns | Meshlets of crowns | Cut-off nodes | Needle triangles in slice | Eating, served by imposters | Imposter triangles |
|---|---|---:|---:|---:|---:|---:|---:|
| Inside | 01-control | 311 | 7 153 | 872 192 | 4 435 028 | 449 | 898 |
| Inside | 04-control | 311 | 7 153 | 872 192 | 4 435 028 | 449 | 898 |
| Inside | R1 | 103 | 2 472 | 415 199 | 2 086 066 | 171 | 342 |
| Passage | 01-control | 145 | 3 335 | 702 311 | 3 575 723 | 220 | 440 |
| Passage | 04-control | 145 | 3 335 | 702 537 | 3 575 399 | 220 | 440 |
| Passage | R1 | 72 | 1 728 | 372 059 | 1 862 813 | 450 | 900 |
| Low sunshine | 01-control | 98 | 2 254 | 746 067 | 3 812 607 | 163 | 326 |
| Low sunshine | 04-control | 98 | 2 254 | 746 067 | 3 812 607 | 163 | 326 |
| Low sunshine | R1 | 69 | 1 656 | 369 599 | 1 859 282 | 422 | 844 |
| Market | R3 | 0 | 0 | 0 | 0 | 0 | 0 |
| Market | R2 | 0 | 0 | 74 224 | 383 361 | 15 | 30 |
| Lug | R3 | 0 | 0 | 0 | 0 | 0 | 0 |
| Lug | R2 | 1 | 24 | 216 109 | 1 112 552 | 182 | 364 |

Clusters and mellets are all common GPU packages with material `BK_CANOPY`. The triangles of the slice cover the coniferous geometry of the hierarchical path, including a return to the full crown. The staff profile does not give the number of unique firs, fed by three-dimensional geometry or left pixels. In both new sets, the mix index contains an imposter only for spruce A. Therefore, 15 firs on the market and 182 on the meadow in R2 are actual instances filed by quick cards after checking the pyramid review.  R3 is served on both cameras 0. One imposter – two triangles without membranes. The transition between levels can feed one spruce in both ways.

### What changed

- **Market.** V R2 full shot was cheaper 0,223 p P50 on 0,778 p P95. The median of GPU has grown from 2,664 to 3,009 ms  SM frequency: 1 722 to 1 905 MHz. There are 15 imposters and 383 361 triangle needles in the slice. `Bough-cut`  0,302 ms added on P50, `GBuffer` — 0,152 ms. The frequency difference and one run of each layout limit the conclusion about winning the full frame.
- **Lug.** P50 full frame decreased by 0,076 ms, P95 - by 0,220 ms. On GPU, the median increased from 3,068 to 4,979 ms. In R2 here is a 182 imposter and 1 112 552 triangle needles in slice. The largest increases in P50 were in `GBuffer` (+0,821 ms) VSM (+0,441 ms) `Bough-cut` (+0,299 ms) and GI (+0,250 ms). On these cameras, dispersion added measurable GPU work, especially in the meadow. A small reduction in full frame time is obtained in one pair of short windows.
- **Forest route, historical comparison.** R1 cheaper C all three. Relative to the average C P50 lower at 5,110 ms from the inside, 2,430 ms on the pass and 7,063 ms at low sun. Needles in the cut served about half as much in all three species. On the pass and at low sun imposters became more. The greatest difference in low sun is in VSM (−5,266 ms over the Sun P50). The first C archive window was an update to TLAS and the publication of textures in approximately 14 % of frames after the cut-off.  R1 's first species has already warmed up by this point.

In the measured R2 and R3 windows, the TLAS reconfiguration and update counters and texture publications are zero. In these growth windows for these signs of streaming is not found. Output is limited to two cameras, one layout, a 7 grain and the pilot turned on.

## Archives and budget

The only `gq quiet` **`e71755b65c11`** window application waiting for 19,0  took 229,2 with (3 min 49,2 c) along with the verified archiving and came out with the code 0.  R1/R2/R3 — 75,99 / 74,70 / 73,09. Before the first scene was completed, 21,49 / 21,05 / 19,44 was completed with the corresponding. Each scenario withstood 40 with its first scene before measurement.

 `/mnt/shared/gothic-ai/tree-world-spread/20261125T190250Z/` contains scripts, magazines, frame-by-frame profiles, frequency counts, manifests and summary scripts `reduction/analysis.py`.  `/mnt/shared/gothic-ai/tree-8ms-batch1/result-20261125T135755Z/` retains the original profiles of the two shoulders C. The new application did not re-shoot them.
