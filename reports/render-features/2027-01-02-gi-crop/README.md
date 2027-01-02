# How far can crop lighting travel?

[Issue #3490](https://github.com/kaifaty/GothicAI/issues/3490) starts from [the foliage plane fix](../2027-01-01-gi-grain/README.md). Keep Q and the fix. Test whether the existing samples can recover the light before changing probe count or tracing new directions.

## Reproduction

Copy this report directory into the same location in a disposable checkout of `3b1ae268f`. Run from the checkout root.

```sh
d=reports/render-features
git apply -C1 "$d/2027-01-01-gi-grain/grain.patch"
git apply "$d/2027-01-01-gi-grain/origin.patch"
git apply "$d/2027-01-02-gi-crop/crop.patch"
```

Build the benchmark and run [the survey](../2027-01-01-gi-scenes/README.md#reproduction) once in the PT environment with GI enabled and `JIVAT_SCENE_PT=1`. Do not toggle path tracing. Require half-resolution ambient (check `gi ambient half res = on` in the log). Only its apply shader passes through the raw counters. Reject fractional counts that are not multiples of 1/32. Run `python score.py RUN fraction` with NumPy on the 192 raw files and the game log in RUN's parent. All measurements use 352 ≤ y < 544. Shots 1–2 are the night interior, 43–44 Lobart, 45–46 Onar and 47–48 Sekob.

The same receiver, 32 cosine directions and random seeds serve all origins. At full resolution draw one surviving corner per pixel with probability proportional to its gather weight. Reuse this corner throughout the sweep. The start moves from the offset receiver to that grid point. A quarter and halfway are diagnostic samples in space. They can lie inside other geometry. They do not model an actual finer grid. Repeats share the corner hash and vary the PT seed.

| Mode | Output |
|---|---|
| 1–5 | Half, half without AO, full, sampled corner, full without AO |
| 6–9 | PT at 0, 25, 50 and 100% of the displacement |
| 10, 12 | Camera ray and raster tags as in the previous study |
| 11, 13, 14 | Fractions changing RT bucket, distance by over 5 cm, or direct sun visibility at the first hit |
| 15–17 | Fractions losing sun visibility, gaining it, or switching between hit and miss |
| 18, 23 | Brightest accepted corner after receiver tint, with and without AO |
| 19, 20 | First intersection lighting or immediate sky at the receiver and corner |
| 21, 22 | Stronger distance weighting and preference for the receiver plane |
| 24 | Accepted corner count, count marked bad, grid step in cm |

A bucket identifies a texture and geometry buffers. It can change without a texture change. To measure changes in surface identity conservatively, interpret that statistic alongside distance. Sun visibility counts a geometric hit with an unblocked shadow ray. Misses count as unlit. This binary test uses a shared sun direction sample without the cosine factor. It does not measure reflected energy.

## Selection and limits

Use `python score.py RUN fraction` for the first capture. “Lobart band” in the analysis refers to matched grain (row grain in score.py, band in depth.py). The grain subset requires the [same front cutout, texture, depth match and tag](../2027-01-01-gi-grain/README.md#which-pixels-are-grain) as #3486. Tile means those same pixels in the (480,384) square. Peak means all pixels there. Soil is an opaque ground proxy. Loose includes remaining tag-68 pixels where wind or sampling can move a visible blade away from the traced surface. Band includes all tag-68 pixels. Interior uses nonzero tags in the same rows. Report unsupported receivers separately. Do not extrapolate matched grain to every plant or compare the full tile directly with its matched subset.

For each accepted corner evaluate its spherical harmonics with the actual normal. Pick the maximum Rec.709 luminance after linear receiver tint. Even downweighted bad corners participate. On these non-ORM grain pixels, exposure, tint and scalar AO are fixed and common to all corners. A nonnegative normalized mix cannot exceed this maximum. This bounds the full gather on the current accepted set. It does not bound half-resolution reconstruction, new positions, new directions or other material paths. Per-pixel PT is noisy at 32 samples, so use mean energy in both repeats for the decision. Above and excess are the fraction above the ceiling and the mean positive excess.

Two counterfactuals reuse the full gather. For offset d to the corner, grid step h and normal n, divide the weight by `dot(d,d)+h²/16` (near) or multiply by `1−0.875 clamp(dot(d,n)/h,0,1)` (tangent), then normalize. Proceed to production only for at least 10% lower absolute mean error in both matched grain regions in both repeats, with no material control regression.

## Results

[Fraction sweep](fraction.txt), mean linear Y before TAA. A and B use separate shots. Full includes contact AO.

| Matched grain | Production | Full | Near | Tangent | Ceiling | PT receiver | Quarter | Halfway | Corner |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Lobart tile A | .02944 | .02939 | .02928 | .02909 | .03224 | .06594 | .04852 | .03156 | .03208 |
| Lobart tile B | .02856 | .02856 | .02845 | .02820 | .03137 | .06089 | .04809 | .03052 | .03099 |
| Lobart band A | .02172 | .02171 | .02174 | .02172 | .02432 | .03334 | .02596 | .02573 | .02561 |
| Lobart band B | .02164 | .02162 | .02165 | .02162 | .02413 | .03277 | .02601 | .02568 | .02563 |

The [old Q tile](../2027-01-01-gi-grain/grain.txt) gave .01815 / .01654 on the same matched subset. The new baseline reproduces [#3486](../2027-01-01-gi-grain/foliage.txt) within .000002 here. All 628 / 623 matched receivers now have corners, as do all 80768 / 78829 in the band. Even the brightest accepted corner can close only about 8–9% of the tile's mean production deficit. Removing AO too leaves the ceiling at .03395 / .03283. Neither weight passes the gate. Keep #3493 and stop before production timing.

In the tile, moving halfway loses essentially the entire receiver advantage. At the corner, 94–95% of paths change first distance by over 5 cm. Around 32% lose sun visibility and 4% gain it. The first intersection and immediate sky account for .01818 / .01727 of the .03385 / .02990 drop. In the band, 95–96% of the drop already occurs at a quarter. The first term loses only .00075 / .00092 by the corner. Most of the net loss there comes from subsequent bounces. Visibility alone does not predict energy.

On Lobart soil, losses and gains in sun visibility are close (15% and 13%). PT changes by under .00006. At Onar the grid step averages about 66 cm on matched grain. The receiver-to-corner change is .03449 → .01172 and .03319 → .01181. The small sample and known sensitivity to start offset limit this control. At Sekob the first term rises by .01211 / .01105 but later bounces fall more. Net PT drops by .00344 / .00357. In the second interior shot the net change is +.00007.

## Short paths and camera alignment

Apply [fixed.patch](fixed.patch) after crop.patch, build again and repeat. Use `python score.py RUN cm` and `python depth.py RUN`. [Centimetre results](cm.txt) replace M7–9 with 1, 2 and 4 cm travel toward the corner, stopping at it if closer. M19–20 retain the complete paths whose first intersection is within 2 cm, divided by all 32 samples. M11/13/14 count hits within 0.5, 2 and 5 cm at the receiver, 4 cm and corner respectively. M15–17 count foliage, opaque hits and changes among foliage, opaque, other and miss at those origins. These classes come from the RT descriptor. They complement the bucket test.

At 1 cm the tile still gives .06607 / .06398. At 2 cm it falls to .04509 / .04812 and by 4 cm to .03438 / .03479. Paths starting with a hit within 2 cm contribute .04109 / .02812 at the receiver and zero at the corner. They account for 54% / 42% of receiver rays there. In the band 40–46% hit within 2 cm at the receiver against about 0.11% at the corner. The first material class changes on 52% of tile paths and 42–43% of band paths at the corner. The contribution from short paths can exceed the net difference because they displace other paths.

[Signed camera depth bins](depth.txt) use traced minus raster distance. A negative value puts the raster start behind the first traced card. In shot 43, 582 of 628 tile matches lie 1–2 cm behind it. In shot 44, 561 of 623 do. In the first band, 83% of paths hit within 2 cm for offsets from −0.5 to −0.1 cm, against 4% for +0.1 to +0.5 cm. The two-centimetre match alone does not establish a common starting surface.

Exclude shot 1 of the centimetre capture. Its unshifted PT is .000016 against .009599 in the fraction capture despite matching frame 272, time, camera and supported pixel count. The cause is tracked in [#3495](https://github.com/kaifaty/GothicAI/issues/3495). Shot 2 gives .009780 in both, as do the respective unshifted field controls to reported precision. Do not use this experiment for interior acceptance.

## Wind control

Repeat the fraction build with `JIVAT_FOLIAGE=light` (log value 2 instead of 3). The [wind switch](../../../Jivat/common/graphics/foliagewind.h) removes wind and flutter while retaining foliage lighting. [Results](still.txt) show 179958 / 182752 matched grain pixels in the band, up from 80768 / 78829. The matched subsets change, so also compare the fixed 32×32 tile including every pixel.

| Whole tile | GI | PT | PT at corner |
|---|---:|---:|---:|
| Wind A | .02367 | .04954 | .02747 |
| Still A | .02320 | .02703 | .02632 |
| Wind B | .02313 | .04663 | .02690 |
| Still B | .02303 | .04514 | .02672 |

The raster receiver estimate changes far more than either GI or the corner estimate. Turning off wind does not remove the discrepancy consistently. It also changes the raster sample set. Keep wind on in production.

## Decision and next measurement

The measured production gap cannot be closed by reweighting the available full-resolution corners. Its magnitude depends on where PT starts. The centimetre-scale effect and the signed depth asymmetry make a second hit on the same card plausible. They do not prove it. Do not treat the original PT difference as a physical correction to add to GI.

[Issue #3496](https://github.com/kaifaty/GothicAI/issues/3496) has a prepared [alignment diagnostic](align.patch) on top of fixed.patch. The patch applies to the measured sources. Its GPU build and capture are pending. With wind enabled, run `python score.py RUN align`. M6 keeps the raster start, M7 moves the start to the camera hit within 2 cm plus a camera-facing geometric offset, M8 uses a 0.1 cm offset and M9 starts at the probe. M19–20 select paths starting with a hit within 2 cm at raster and aligned origins. The sampling normal is unchanged. For unmatched depths the aligned start falls back to raster. Use the valid fraction and the matched subsets. M11/13/14 and M15–17 report instance and plane agreement at raster, aligned and corner origins. Plane means the same instance, absolute geometric normal dot above .999 and point-to-plane distance below .05 cm. It need not be the same primitive.
