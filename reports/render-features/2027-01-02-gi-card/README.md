# Where should a path start on moving grain?

[Issue #3496](https://github.com/kaifaty/GothicAI/issues/3496) tests the reference used to evaluate Q and [the foliage fix](../2027-01-01-gi-grain/README.md). [The interpolation study](../2027-01-02-gi-crop/README.md) found that even selecting the brightest available probe usually fell short on the Lobart tile. A raster surface behind its ray-traced counterpart could let the first indirect ray cross the plant itself.

## Reproduction

Copy this directory into a disposable checkout of `c186ae0a7`. From its root run

```sh
d=reports/render-features
git apply -C1 "$d/2027-01-01-gi-grain/grain.patch"
git apply "$d/2027-01-01-gi-grain/origin.patch"
for p in crop fixed align; do git apply "$d/2027-01-02-gi-crop/$p.patch"; done
git apply "$d/2027-01-02-gi-card/card.patch"
```

Build the benchmark from this patch stack alone. Reuse only the scenario and PT settings from [the survey](../2027-01-01-gi-scenes/README.md#reproduction). Run once with wind, GI and half-resolution ambient enabled in the PT environment (`JIVAT_SCENE_PT=1`, no PT toggle). Use NumPy and `python score.py RUN` on 216 RGBA16F files with log.txt in the parent directory. Shots 1–2 cover the night interior, 43–44 Lobart, 45–46 Onar and 47–48 Sekob. Values are mean linear Rec.709 luminance before TAA. Each start uses the same raster shading normal, 32 cosine directions and seeds per pixel.

Use rows 352–543 of 1280×720. The Lobart tile is the 32×32 square at (480,384). Require raster tag 68, front cutout with NW_NATURE_PLANT_03.TGA, absolute camera depth error below 2 cm, valid PT camera hit within that tolerance and a sampled full-resolution corner. This matches materials and depth approximately. It cannot establish the exact raster triangle. Excluded rows cover remaining tag-68 pixels. Soil uses tag 10 and opaque front hits. Pair rows intersect screen masks across repeats without tracking blades.

| Modes | Measurement |
|---|---|
| 1–5 | Current GI, current GI without AO, full gather, sampled corner position, full gather without AO |
| 6–9, 25 | Raster start with shading offset, RT camera hit with geometric offset towards camera, same with 0.1 cm, sampled corner, RT hit with shading offset |
| 10, 12, 24, 26 | Camera texture/depth/flags, raster attributes, corner support, shading dot camera-facing normal / signed raster start distance to plane / camera hit valid |
| 11, 13, 14 | Raster, aligned and corner ray fractions with valid camera match, same instance within 2 cm and same plane within 2 cm |
| 15–17 | Same starts, fractions hitting same instance and primitive, same plane, any surface within 2 cm |
| 18, 23 | Brightest accepted full-resolution corner with and without AO |
| 19, 20, 27 | All light on paths with first hit within 2 cm from raster, aligned and corner starts |
| 21, 22 | Subset of 19 and 20 on the same plane |

Default offset is max(0.01 cm, length of reconstructed position × 10⁻⁶). Plane agreement requires the same RT instance, absolute geometric normal dot above .999 and point-to-plane distance below .05 cm. Coplanar triangles can differ. Behind counts starts on the far side of the camera plane. Flipped counts shading normals pointing away from its front hemisphere.

Count alignment as dominant if it removes at least half the raster PT minus GI gap in both Lobart repeats for a region. At 10% or more near energy in both aligned repeats, test a local replacement. The replaced column keeps corner PT paths beyond 2 cm and substitutes aligned near paths for corner near paths. This isolates energy by first-hit distance in a sampled PT estimate. Production probes have no such split.

## Results

One RTX 3080 run with wind produced [both repeats](results.txt). Q is historical [matched grain](../2027-01-01-gi-grain/grain.txt) before #3493. All other columns share the current capture. Cap is the mean of per-pixel full-resolution maxima with AO, including accepted corners marked bad. It bounds convex reweighting at full resolution only. Above counts pixels with aligned PT over that cap. At 32 samples the comparison includes PT noise.

| Region | Pixels | Q | GI | Raster PT | Aligned PT | Corner PT | Cap | Above |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Lobart tile A | 628 | .01815 | .02944 | .06594 | .03170 | .03208 | .03224 | 49% |
| Lobart tile B | 623 | .01654 | .02856 | .06089 | .03037 | .03099 | .03137 | 47% |
| Lobart A | 80768 | .02163 | .02172 | .03334 | .02567 | .02561 | .02432 | 56% |
| Lobart B | 78829 | .02153 | .02164 | .03277 | .02565 | .02563 | .02413 | 57% |
| Onar A | 823 | .01201 | .01201 | .03449 | .01270 | .01172 | .01561 | 19% |
| Onar B | 1083 | .01201 | .01201 | .03319 | .01287 | .01181 | .01574 | 20% |
| Sekob A | 17535 | .02172 | .02171 | .02543 | .02282 | .02199 | .02416 | 36% |
| Sekob B | 14350 | .02174 | .02173 | .02571 | .02296 | .02214 | .02411 | 39% |

Alignment removes 93.8/94.4% of the original Lobart tile gap and 66.1/63.9% across its matched grain. The previous finding that 96–97% of tile pixels exceed the cap depends on the raster start. The mean cap now exceeds aligned PT there. Across Lobart grain the mean cap still falls short, while PT at one weighted corner nearly matches the aligned mean. Corner PT uses the receiver normal and fresh paths. It does not reproduce stored probe irradiance.

### Why the start matters

On the tile, 97.8/99.5% of raster starts lie behind the camera plane. Within 2 cm, 54.20/41.47% of all raster rays hit that same plane in the same instance, contributing .041079/.028099 of .041085/.028115 near light. Only .005/0% of rays hit the original primitive at any distance. These are overwhelmingly other coplanar triangles. The start side and intersection imply crossing from behind. This does not identify a unique paired triangle or directly measure a hardware back-face flag.

For Lobart grain behind the plane, near same-plane hits occur on 50.2/43.5% of rays and moving to the plane changes .03433/.03386 to .02585/.02595. In front the rate is .60/.88% and the mean change is below .00006. Under .15% of Lobart grain shading normals oppose the camera-facing geometric normal. Switching the aligned offset to the shading normal changes tile means by less than .00001. The 0.1 cm offset changes them by under .00024. Use mode 7 for this matched subset. It leaves some self-hits and retains raster shading. It is an approximate reference.

Near paths fall below 1.2% of aligned PT across all three grain bands and below .1% on the Lobart tile. The replacement gives .03209/.03101 on that tile versus corner .03208/.03099. Near light alone cannot explain the residual. Simply adding the original near estimate would also retain light from paths it displaced.

### Coverage and next step

The two Lobart masks share 537 of 714 tile pixels in their union and 53507 of 106090 across the band. On common tile pixels raster PT is .06941/.06674 and aligned PT .03251/.03227. The effect survives selection changes. Onar and Sekob grain masks overlap by 44% and 47% of their unions. Lobart excludes 119133/120218 tag-68 pixels with GI .01714/.01726 and raster PT .02426/.02461. These can include different plants and lack a trusted reference. Neither the two repeats nor their intersection validates motion. Interior means here use a restricted mask and do not resolve [#3495](https://github.com/kaifaty/GothicAI/issues/3495).

Keep Q and #3493. On Lobart grain, bypassing AO in the half-resolution apply raises GI to .02436/.02430 and reduces mean absolute error by 24% in both repeats. P95 absolute error drops from .01827/.01807 to .01387/.01361. Soil also improves, but fewer than half of Sekob grain pixels improve. [#3501](https://github.com/kaifaty/GothicAI/issues/3501) tests selective AO with contact controls before considering denser probes. No production change or frame-time claim.
