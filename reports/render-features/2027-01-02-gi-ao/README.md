# Which contacts should a plant cast?

[Issue #3501](https://github.com/kaifaty/GothicAI/issues/3501) starts with Q, the foliage plane fix (#3493) and [the aligned reference](../2027-01-02-gi-card/README.md). Probe visibility already includes alpha-tested plants. A short screen-space trace can darken a patch of grain or the soil underneath it again. The same trace supplies contacts missing from the probe field, including boots on paving.

## Method

The baseline already ignores world hits on world receivers. For the experiment, treat a hit on an alpha-tested foliage instance as a miss only for world and alpha-tested foliage receivers. Leave other pairs alone. This intervention measures how much of the residual we can remove by changing these hits. It cannot prove that two different estimators used the same blocker along the same ray.

The depth cache stores window depth in [0,1] as float bits. Its high two bits are free. Keep bit 31 for world geometry and set bit 30 for diffuse hint 68 (foliage plus alpha test). Clear both before decoding depth. Preserve the existing separate texel lookup for class at sample boundaries. This needs no texture names or additional buffer. The cache cannot distinguish authored ORM surfaces with the same diffuse hint. The final apply already bypasses AO on authored foliage. History, half-resolution sampling and blur can spread changes onto nearby objects.

## Reproduction

Copy this report directory into the same location in a disposable checkout of `600b8cecb`. Follow [#3496](../2027-01-02-gi-card/README.md#reproduction) through card.patch and keep that full baseline capture. Apply [plant.patch](plant.patch) on top of that stack and rebuild the benchmark. Keep the same settings, seed, 1280×720 resolution, frozen lighting, wind and half-resolution GI. The diagnostic reads modes 1, 2, 4, 10, 12 and 26 at shots 1–9 and 43–48. Set JIVAT_SCENE_PT=1 without toggling PT.

1. Run the survey with JIVAT_SSAO_STUDY=4. Use `python score.py BASE/run FIELD/run` with NumPy. BASE and FIELD contain the game log and raw buffers. Omit FIELD/run to screen the recorded baseline alone.
2. Run [the contact sequence](../2026-12-29-gi-response/ao-game-gi.bench) with JIVAT_SSAO_STUDY=0 and 4 in separate processes. Use `python contacts.py CONTROL FILTER` with NumPy and Pillow. Use the same folder structure as above.

## Measures

Compare mean linear luminance, signed bias, mean absolute error and P95 absolute error to aligned PT. Use the matched grain, tile and soil masks of #3496. Other tag-68 pixels use the old raster PT as a sensitivity check only. The half column blends baseline and unit AO equally at the receiver. Off uses unit AO. Neither offline estimate knows what cast the shadow. Compare the change in signed error on the intersection of two screen masks, including its mean absolute value and P95. This includes PT sampling noise, wind and disocclusion. Two frames cannot establish long-term flicker.

Require at least 10% lower grain MAE on both Lobart frames, preserve the tile gain over Q, and limit regressions in grain MAE, P95 and mean absolute change on the other fields to 5%. Require at least 90% of the original attenuation on each of the 18 [contact strips](../2026-12-29-gi-response/pair.py), with no new shadow on open paving. Attenuation is 100 × (1 − mean indirect luminance / mean with AO bypassed).

## Field results

[All measurements](fields.txt) use the same cameras, frame numbers, time, raster tags, decoded grain and matched opaque masks, and mode 26 orientation and validity data. Decode RT bucket IDs from each log because numbering can change. Probe light is not bit-identical across processes. Drift rows give mean and maximum absolute unit-AO luminance differences. The fixed variant adds the change in AO factor times baseline unit-AO light to baseline GI. It is a sensitivity check on the diffuse receivers, with half-float rounding.

| Matched grain | Bias, base → plant | MAE, base → plant | P95, base → plant |
|---|---:|---:|---:|
| Lobart A | −.003941 → −.001425 | .005778 → .004447 | .018274 → .014011 |
| Lobart B | −.004016 → −.001490 | .005804 → .004436 | .018068 → .013749 |
| Onar A | −.000684 → −.000360 | .003052 → .002946 | .008829 → .008550 |
| Onar B | −.000863 → −.000565 | .002919 → .002840 | .008140 → .007892 |
| Sekob A | −.001103 → −.000309 | .003721 → .003572 | .010993 → .010350 |
| Sekob B | −.001230 → −.000384 | .003794 → .003617 | .011218 → .010612 |

Lobart grain MAE falls 23.0/23.6%, compared with about 15% for the half blend and 24% for no AO. The fixed check gives .004447/.004436. Mean absolute light drift is below .000002 on matched grain. The plant rule removes about 64/63% of the remaining mean deficit. On the Lobart tile, Q before #3493 gave .01815/.01654. The current base gives .02944/.02856 and plant .03099/.02987 against .03170/.03037 aligned PT. Tile MAE falls from .005340/.005076 to .004804/.004735.

Lobart soil MAE falls from .002244/.002281 to .001590/.001613, about 29%. Onar soil changes little. Sekob soil keeps a small positive bias that increases by about .00003. On excluded Lobart foliage the mean rises from .01714/.01726 to .02054/.02064. Error against raster PT decreases there, but that reference can be too bright. Keep these pixels out of the acceptance mask.

Mean absolute change in grain error over two frames falls from .006062 to .005787 on Lobart, .002943 to .002910 on Onar and .004555 to .004483 on Sekob. The three intersections contain 53507, 581 and 10258 pixels. The small Onar subset limits precision.

## Contact controls and decision

[Contact results](contacts.txt) compare two runs on the same build with matching shot names, camera records and diffuse tags in the sampled views. Compare each run to its own unit-AO image. The AO factors in mode 12 were identical at every pixel of the 18 contact strips and the open strip. Weighted attenuation retention ranges from 99.9349% to 100.0303%. Light without AO varies by up to 1.455% in strip means. Small differences in weighted attenuation can arise from changing light even with the same factors. The open strip stays at 0% attenuation.

Keep plant as the candidate. It recovers most of the benefit of unit AO on Lobart while preserving the measured contacts through four turns, at the tower and under the mug, cup and candles. This took three processes, including the field capture. No production shader changes are included. [#3503](https://github.com/kaifaty/GothicAI/issues/3503) continues with the two SSAO shader changes in plant.patch, removing the study-bit condition while keeping short AO gating. Check feet among plants, silhouettes in motion, partitions, fallback modes and GPU cost before shipping. The paving controls cannot establish how blur and history affect a boot next to a plant.
