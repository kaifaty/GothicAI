# Lobart field lighting

[Issue #3486](https://github.com/kaifaty/GothicAI/issues/3486) follows the [24-view survey](../2027-01-01-gi-scenes/README.md). In the 32×32 tile starting at (480,384), the original display difference was −21.61 levels out of 255. Before TAA the mean linear ambient luminance was 0.01662 against 0.04954 and 0.01572 against 0.04663. The common GI history can affect the displayed contrast but cannot cause this linear deficit.

## Reproduction

Apply [grain.patch](grain.patch) by itself to `813efc168` in a disposable checkout. Build and run the [survey](../2027-01-01-gi-scenes/README.md#reproduction) once with its PT environment including `JIVAT_SCENE_PT=1`. Keep the entire sequence for timing and seeds. Do not toggle path tracing. The patch replaces the diagnostic pipeline and leaves the normal GI image on screen.

Run `python score.py RUN grain` with NumPy in an environment where RUN contains the raw files. Each `indirect-S-M.rgba16f` stores a 1280×720 RGBA16F pass. S is the one-based survey shot, 1–2 for the night interior and 43–48 for Lobart, Onar and Sekob. M selects the following measurements on the same G-buffer and probe state.

| M | Measurement |
|---|---|
| 1, 2 | Production GI and the same pass without contact AO |
| 3, 4, 5 | Full gather, full without plane rejection, full without contact AO |
| 6 | Survey PT with 32 samples and seed index (S−1)×32+i |
| 7, 8, 9 | PT changing one factor at a time. Force secondary mip zero, face shading normals toward the incoming ray, or increase the minimum receiver offset from 0.01 to 0.5 cm |
| 10 | Camera ray through the raster receiver. Record bucket, signed depth difference and RT flags |
| 11 | PT paths escaping directly to sky at the receiver, with common material terms |
| 12 | Packed diffuse flags and ORM alpha test, applied AO and world normal Y |

Call a factor dominant if it explains at least half the signed difference in both repeats and the effect extends to plants around the tile. Use the horizontal band 352 ≤ y < 544 for context. The controls have much sparser plantings [by design](../../content/2026-11-19-crop-fields/README.md).

## Which pixels are grain?

Use `python score.py RUN grain` with the game log in RUN's parent. See [measurements](grain.txt). Two buckets logged `NW_NATURE_PLANT_03.TGA` with wind and RT enabled and two-sided off. The alpha-tested geometry enters the TLAS. Both tracers reject a back face of this material and require sampled alpha above 0.5. The texture appears on groups of crossed triangles. Wind deformation and raster filtering need not agree with the RT cutout. Count a strict match only for a front alpha hit on that texture within 2 cm of raster depth and G-buffer tag 68 (foliage bit, no own ORM). The foliage AO exemption requires own ORM too. “Soil” is a proxy using opaque front hits with tag 10, not a texture classification. The wider foliage subset includes tag 68 even without an RT match.

| Band | Matched grain pixels A / B | GI A / B | PT A / B |
|---|---:|---:|---:|
| Lobart | 80768 / 78829 | .02163 / .02153 | .03334 / .03277 |
| Onar | 823 / 1083 | .01201 / .01201 | .03449 / .03319 |
| Sekob | 17535 / 14350 | .02172 / .02174 | .02543 / .02571 |

The crop deficit also exists at Onar where the band contains mostly ground. Moving the PT start there changes the first result to .02268, so the exact magnitude is uncertain. Lobart's ground proxy differs by about .002 in both repeats.

The whole Lobart tile reproduces the survey to rounding. Strict matches cover 628 and 623 pixels and account for about 89% and 87% of the signed sum. Their GI is .01815 / .01654 against .06594 / .06089. Without contact AO it rises to .01945 / .01758. Full gather gives .01755 / .01641. Removing planes there raises it to .02939 / .02856 but barely affects the band. Secondary mip zero, flipping shading normals toward the previous ray and increasing receiver offset each change PT by less than .0032 here. Direct escape to sky accounts for less than .001. The missing energy involves paths hitting geometry.

## Moving the ray origin

Apply [origin.patch](origin.patch) on top of grain.patch and repeat with `python score.py RUN origin`. M4 now records a full-resolution probe location sampled with probability proportional to the actual post-rejection weight. The reservoir draws one corner per pixel, shared by its 32 rays and correlated across repeats. Coordinates are relative to the camera's nearest 25 cm grid node. A sentinel excludes pixels with no selected probe from all columns. Compare M5 (full no AO) with M7 (PT at that corner) and M6 (PT at the receiver), keeping the receiver normal, albedo and directions fixed. M8 and M9 stop after the first intersection or sky miss for each origin. M11 measures immediate sky at the probe. Interpret group averages, not individual samples.

[Results](origin.txt) show two distinct losses. In the peak, only 338 / 319 of the 628 / 623 matched grain pixels select a full-resolution probe. Among those that do, PT at the surface gives .07463 / .06838. At the sampled corners it gives .03547 / .03529, close to full GI without AO (.03498 / .03405). The first intersection and immediate sky alone fall from .04571 / .04472 to .02577 / .02634. Later bounces explain the remaining drop.

Across the band the receiver-to-corner change is .03324 → .02566 and .03267 → .02567 on matched grain. This accounts for about two thirds of the Q deficit on those pixels. Here most of the change comes after the first intersection. At Onar the corner estimates .01172 / .01181 also track full GI without AO (.01227 / .01228). At Sekob the net change is smaller and the first intersection actually gets brighter. A constant gain would conflate these effects.

The location test conditions on surviving corners. It cannot assign an origin to the rejected pixels. Test their separate contribution by excluding alpha-tested foliage from plane votes while preserving actual ray hits, including tested walls. Require lower absolute error at Lobart in both repeats and no material regression on the controls. Keep the receiver-to-probe loss as a separate problem.

## Foliage plane votes

In the RT descriptor for an individual mesh, bit 0x20 of the flags marks alpha-tested foliage. Only the vote in `probe_trace.comp` changes. Rays still see the cutout. An alpha-tested wall still votes. The rule covers the separate instances measured here, not geometry baked into the merged landscape. Wind animation, normals, ray counts, probe storage and AO stay unchanged.

For the candidate, apply the four production source changes from this PR to `813efc168`, then `git apply -C1` the grain patch to allow for the changed geometry initializer. Repeat the grain run. Use [score.py](score.py) with the grain argument for [linear measurements](foliage.txt). The texture logger records the first visible alpha texture per bucket, so recheck IDs if meshes unload and bucket IDs are recycled. The counts and PT values agree between the base and candidate at the tile.

| Lobart tile Y | Baseline | Foliage change | PT |
|---|---:|---:|---:|
| A | .016625 | .023675 | .049540 |
| B | .015723 | .023131 | .046632 |
| A, matched grain | .018154 | .029442 | .065936 |
| B, matched grain | .016538 | .028564 | .060892 |

Full gather after the change matches the no-planes counterfactual at the peak to .000001. Foliage was certifying false partitions. This result identifies the net effect of the votes, not the reason for every individual missing probe. On matched grain over the band the improvement is only .00009 / .00011. [#3490](https://github.com/kaifaty/GothicAI/issues/3490) tracks the remaining spatial error.

Run `python display.py BASE CANDIDATE PT` with the origin and foliage capture directories and the original survey PT directory, all containing PNGs and logs. [Display results](display.txt) use the survey's 880 cells per view. MAE averages absolute differences after averaging the repeats. Peak columns always refer to (480,384). Large counts require at least ten levels and over three times the summed repeat spreads. The Lobart peak drops from −21.61 to −9.64 and the large count falls from nine to seven. The mean absolute difference moves from 1.391 to 1.371. The greatest absolute cell change outside Lobart is 0.79349 in the second night interior. Retain the survey's exclusion of low-sun forest from quality conclusions. Static comparisons share GI history within each process and do not test motion.

## Timing

Run production baseline then production foliage change without either diagnostic patch on the [seven-segment route](../2026-12-29-gi-cost/perf.bench) in one exclusive RTX 3080 reservation at 1920×1080. Both covered 546.18 m in 27.317 s. Median segment deltas in ms (p50 / p95) were −.030 / −.234 for frame, −.044 / −.067 for GPU, .000 / +.004 for GI trace and −.013 / −.003 for GI integration. The largest frame increases were +.022 / +.015 in the forest. One pair shows no substantial slowdown on this route. It does not establish a speedup or measure field-specific cost.
