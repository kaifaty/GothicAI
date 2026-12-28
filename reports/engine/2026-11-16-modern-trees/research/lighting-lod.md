# LOD lighting for Forests and the Open World

25 november 2026. The goal is to reduce the cost of indirect scattered light (GI) on a budget
full-frame 8 ms. For distant surfaces, the density of samples can be changed,
number of directions and frequency of updates independently. Inside the forest, there's more
it makes sense to reduce the work of each sample and hit its rays. Distribution
distance samples counted on a saved run with a fixed camera.

## What the engine is already doing

-  GBuffer pixels request samples in the sparse world grid. Basic
   25 cm step, the next level doubles the step. The level selection depends on
  distance to the camera, internal resolution and viewing angle.
  The beam may request a new sample within a radius of 10 m from the camera.
  [Sample grid](../../../../Jivat/shader/lighting/rt/probe_common.glsl#L167) ·
  [Selection of scale](../../../../Jivat/common/graphics/sceneglobals.cpp#L351) ·
  [Request at the point of hit](../../../../Jivat/shader/lighting/rt/probe_lighting.comp#L432)
- The new sample traces 256 directions and retains the geometry of hits.
  The old one counts the light in part of these directions per frame. point
  the sun and the lamps are considered to be the rays of shadow and the reflected light is taken
  past-sample. Integration then re-curtails everything 256
  directions of nine coefficients per color channel. Outside-frame samples
  less frequently served. [Tracing](../../../../Jivat/shader/lighting/rt/probe_trace.comp#L61) ·
  [Re-lighting and integration](../../../../Jivat/shader/lighting/rt/probe_lighting.comp#L465) ·
  [Recording of passages](../../../../Jivat/common/graphics/renderer_gi.cpp#L592)
- The ray scene is already taking the roughest loaded spruce mesh. The cards
  the needle crossover candidate still requires reading indexes, UV and
  alpha. Primary beam of the sample is limited to 200 m, sunlight
  from the point of impact - 500 m. A tree in the distance or out of the frame may close
  sun for the near point at low sun.
  [Mesh of the beam scene](../../../../Jivat/common/graphics/mesh/submesh/staticmesh.cpp#L274) ·
  [Alpha test](../../../../Jivat/shader/lighting/rt/rt_common.glsl#L120) ·
  [Ray to the sun](../../../../Jivat/shader/lighting/rt/probe_lighting.comp#L110)

## What the archive showed Ryzen

Two control windows A1 and A2 from 25 november. RTX 3080, 1 024 fir,
TAAU 1280×720 → 2560×1440. In the median table in MS, for the full frame
also P95. GPU-tags are connected to frame intervals on attempt,
command buffer, scene and frame number. The amount is counted in each frame
before taking the median. The script and profiles are in
`/mnt/shared/gothic-ai/sun-crown-compact-20261125/result/`.

| Scene | Staffing | GI-Trace | GI-Lighting | Both passes | Full frame P50 / P95 |
|---|---:|---:|---:|---:|---:|
| Inside the woods | 647 | 0,774 | 1,096 | 2,053 | 11,471 / 12,546 |
| The hero's passage | 679 | 0,681 | 1,236 | 1,915 | 11,031 / 12,903 |
| Under the spruce in the low sun | 480 | 0,191 | 1,854 | 2,049 | 14,624 / 16,127 |

In these windows, the application of GI to pixels (`AmbientLight`) took
0,15–0,19 ms. In a separate profile from 24 November re-light of old directions
gave P50 0,87 ms in the forest and 0,81 ms in the aisle, a convolution of samples - 0,42 and
0,45 ms. The breakdown data are in
`/mnt/shared/gothic-ai/gi-sun-vsm-20261124/analysis/replay-summary.json`.

In a checkup from 23 November with a still camera in the same place
restored set of live samples from the events of isolation and release.
Records of relighting in case of time reset and service sample are excluded from
discharge. The number of live samples coincided with the GPU counter in all 1 256
tape-frame. Distance from camera to sample point. For 273 personnel
the heated window shows the median of the living and the amount of new samples by personnel.
Source — `/mnt/shared/gothic-ai/gi-probe-retention-20261123/diagnostic/d0/`,
 `events.bin`, `frameprofile.csv` files and `events.jsonl`.

| Distance from camera | Live sample, median | New samples per 273 frame |
|---|---:|---:|
| All right | 65 535 | 46 904 |
|  10 m | 11 430 (17,44%) | 14 192 (30,26%) |
|  20 m | 3 008 (4,59%) | 5 942 (12,67%) |
|  30 m | 1 154 (1,76%) | 3 630 (7,74%) |
|  50 m | 206 (0,31%) | 1 041 (2,22%) |

If this record reduces 256 directions to 64 all new samples
 20 m, the number of primary rays will decrease by 9,5%.
The distribution of the cost of trace depends on the length of the beam and the amount
candidate. For hero passage, open view, dots
hits and really processed old directions need your own counter.
A quarter of the cost of two GI passes in a fresh profile is about 0,5 ms GPU.
To the budget 8 ms in the forest on the median of the full frame remains 3,47 ms.

## What works in other engines

| Engine | Reception | What is applicable GothicAI |
|---|---|---|
| Assassin’s Creed Shadows | Cascades of world samples with less spatial density in the distance. Budget 512 or 1 024 per frame updates depending on mode. There is an update of hits with a quarter of samples and relight on saved hits. Solar visibility is updated along with the geometry of samples, taking advantage of the slow course of the sun. | Separately limit new rays and relight. Rapid changes in light and displacement of samples require separate inspection. [ Ubisoft report, slides 35–42](https://advances.realtimerendering.com/s2025/content/Advances%202025%20-%20Raytracing%20the%20world%20of%20Assassin%27s%20Creed%20Shadows.pdf#page=35) |
| Unreal Engine Lumen | Near-by samples could end short track and take high beams from rarer world cache. For far-field hardware beams, there is a HLOD representation of the world. | Distinguish the distance of the sample to the camera and the length of the path from the sample. The distant cache should keep the visibility and direction of light, especially at exits from the premises. [ Epic report, world cache](https://advances.realtimerendering.com/s2022/SIGGRAPH2022-Advances-Lumen-Wright%20et%20al.pdf) · [Far Field](https://dev.epicgames.com/documentation/en-us/unreal-engine/lumen-technical-details-in-unreal-engine#farfield) |
| Avatar: Frontiers of Pandora | Snowdrop stores the approximate opacity of the foliage for the beam scene and receives a hit on this fraction of the coating with dithering. | Keep the average permeability of needles and remove the reading of its texture on the part of candidates GI. Check the lumens and direction of light under the crown. [ Massive report, materials of the beam scene](https://media.gdcvault.com/gdc2024/Slides/GDC%2Bslide%2Bpresentations/Koshlo_Oleksandr_Snowdrop_Custom_BVH.pdf) |
| Unity Adaptive Probe Volumes | The sky is baked, its lighting changes during the game. | Cheap long-range mode for static quarters and slopes. Directed sun bounce and the contribution of moving sources will require their own data. [Documentation Unity](https://docs.unity.com/en-us/engine/6000.0/manual/lighting-overview/lighting/probevolumes/probe-volumes-change-lighting-at-runtime/skyocclusion) |

## What order to check

1. **Reduce the alpha test needles in the rays GI.** Start with one option
   cross-section. The stable world key sets
   the sample, the proportion of the coverage is taken from the same mask and threshold as now.
   In control capture, count alpha readings at the distance from the beginning
   beam to candidate separately for primary and shadow rays. It's
   it will show you what range threshold leaves tangible savings and how much
   even the near-tests are being run. Compare the brightness and proportion of visible
   sky under the crown, edges of the lumens and flickering when the camera moves.
2. **Incrementally integrate the light of old samples.** Old and new
   the values of the updated direction give a delta for nine coefficients.
   The number of valid directions is stored together with the amounts. Primary 65 536
    27 slots float32 numbers and the test counter will take 7 MIB before alignment.
   In the measurement, we take into account the price of reading and writing these amounts. Complete
   convolution is needed when creating, re-occupying the slot and resetting the sample.
   Compare the result with the full convolution at the same inputs, including
   change of exposure, time of day jump and switch off the torch.
3. **Check the long-range budget in the open.** First, collect a share
   new and overlit directions in distance to the camera in the forest,
   as you walk through the forest and the future world from afar. If the share
   substantially, check the 64 uniform directions for long-range sample
   against 256 and moving to near-level with smooth substitution. Consider
   contribution of long-distance samples to near bounces and fresh sample stock at the turn.
   Next level of savings - a rare world high-beam cache,
   from which the short near ray takes a distant contribution.

Trial slowdown of updates in the last branch increased the number of new
tracings in the forest from 134 to 302 per frame and worsened the response to the change
day-day. In the implementation of the treatment from the light simultaneously extend
test-life. Separation of the schedule of light and sign
requirements to be checked for exemptions and new tracing.
The previous substitution of the sun's rays for GI with a ready-made atlas also gave
errors, including in the lighted lumens of the forest. Archives of experience —
`/mnt/shared/gothic-ai/gi-stable-20261123-step4/results/` and
`/mnt/shared/gothic-ai/gi-sun-vsm-20261124/analysis/`.

For the first pilot, one `gq quiet` application to 5 minutes, one
diagnostic run with pairs A/A and A/B on the same clock and
four consecutive game launches A/B/B/A. Measure `GI-Trace`,
old and new relight, integration, full frame P50/P95 and midframe FPS
in the forest, on the aisle and in low sun. Collect from the control personnel
linear GI before exposure, motion, contribution of the sky and light separately on
land and hero. The jump of the day and the entrance from the lights to the hut are checked
history-steadiness. The time in this note is taken from saved profiles.

## Results of 25 implementation and verification in November 2026

Applicants are collected and tested separately RTX 3080. General control —
two quiet A1 launches and A2. Scenes, 1 024 firs set, wind, VSM and TAAU
1280×720 → 2560×1440 equally. Tags `GI-Trace`, old and new
relight and convolution connected to the full frame on attempt, command
buffer, stage and frame. First 250 ms.

### Alpha-test needles

The counters checked five frames on each view. Threshold measured
beam-beam. For spruce A pre-calculated
**41,62%** coatings on 1 180 triangles of radial L4, with weight on their
A bilinear test of alpha of the same texture. In the prototype
coverage applies to marked candidates at the selected range
stable-key world coordinates.

| Type | All alpha readings for 5 frames | Proportion of substituted readings from 5 m |  10 m |  20 m |
|---|---:|---:|---:|---:|
| Inside the woods | 6 485 036 | 19,81% | 5,97% | 0,43% |
| The hero's passage | 6 659 378 | 16,96% | 4,82% | 0,82% |
| Under the spruce in the low sun | 8 508 332 | 37,72% | 14,56% | 4,85% |
| With 100 m | 1 187 243 | 2,86% | 0,92% | 0,11% |

 1 284 705 suitable readings in the forest  5 m 790 850 is emitted by rays
 493 828 on primary rays of samples and 27 on lamp rays.
The threshold of the plan required 20% inside the forest. Therefore, the diagnosis was removed on Ryzen
and general control, and the price and color of the candidate with the coating were left unmeasured.

### Incremental bundle

The prototype uses old and new packaged values from the same set
directions. Valid directions and coefficients were checked
full-convolution at the same entrances. The first pass found ten
long-range exits. Number of valid destinations everywhere
coincidentally. A strong drop in energy made a residual error
subtraction new-light.

The second version re-collects the amount when the energy drops below 1/16 from the
maximum from the last full convolution. Sample-squandered complete
update is also performed every 256 processing. This version passed
**794 537 parcel** without permission or discrepancy
counter. Maximum error of the coefficient relative to the largest
harmonica-channel — **0,00137%**. Permanent sums borrowed
7,25 MMB, temporary buffer of previous samples - 16 MiB.

Separately checked the full convolution with the table of basic coefficients
 12 kib.  203 776 is the maximum absolute direction
the difference in the calculation on the spot was 2,82·10⁻⁸. Median of one
convolutions in the forest grew from 0,437 to 0,502 ms. Sample from the table
in this case, I spent more time.

### 64 long-range

Diagnosis showed that 20 m accounted for **4,53%** really
the treated areas within the forest, **5,25%** on the passageway and **25,47%**
silk-eyed 100 m. For 40 m in the distant view had to 18,69%. Candidate
selected at the threshold of 20 m. New samples beyond 25 m took 64 direction.
When approaching, the samples were transferred to 256 directions, to 128 increases
over-screen, with the mixing of the former light during the transition.

Compared 15 frames on matching bars, including hero pass, shift
when the sun is coming, the sun is coming and the sun is coming,
shifting.  A/B pair has depth and direct solar
contributions to saved counts matched in 14 frames. On a view of 100 m
it's a pixel of depth and direct light. Repeat A/A to
the geometry changes, so these numbers are
used together with the comparison of the same angle.

| Frame | P95 linear brightness difference GI A/A | P95 A/B | Admission |
|---|---:|---:|---:|
| Inside the woods | 0,26% | 0,48% | 2% |
| With 100 m | 0,02% | 3,89% | 2% |
| First angle of approximation | 0,22% | 4,43% | 2% |
| Second approximation | 0,59% | 23,41% | 2% |

Brightness was compared over the 8×4 grid with the measurement threshold 0,002. Second
the depth and direct light coincide in all 921 600
pixels in A/A and in A/B. The difference is in the case of indirect lighting.

### Frame time and decision

In every cell **P50 / P95 full frame in ms · average FPS**.
General control and convolution option combine two launches, the rest
candidates are represented by one launch. Number of tracing and exemptions
and individual stages are saved in profiles.

| Variant | Inside the woods | The hero's passage | Low sunshine | With 100 m |
|---|---:|---:|---:|---:|
| Staffed | 11,157 / 12,331 · 89,19 | 10,736 / 12,694 · 92,35 | 14,066 / 15,708 · 70,50 | 8,082 / 8,802 · 122,47 |
| Incremental bundle | 11,290 / 12,128 · 88,13 | 10,894 / 12,866 · 90,48 | 14,379 / 15,978 · 69,02 | 8,206 / 9,032 · 120,25 |
| 64 long-range | 11,378 / 12,121 · 87,70 | 10,955 / 12,924 · 90,30 | 14,677 / 17,408 · 67,07 | 8,136 / 8,980 · 121,37 |
| Table of reference factors | 11,581 / 12,484 · 85,98 | 11,115 / 12,867 · 89,58 | 15,061 / 18,380 · 65,70 | 8,318 / 9,449 · 118,46 |

Total median of tracing, re-lighting and convolution in the forest —
**2,030 → 2,028 ms** incremental-convolution. In the open view with
64 she was in the direction **0,785 → 0,800 ms**. Re-lighting old samples
 0,295 → 0,270 ms and 0,381 → 0,427 ms. Every one of us
candidate left in the poster assembly following his verification.

 Ryzen time with preparation and transfer of artifacts — **2:14**
for diagnosis and general control, **4:33** for reconvolution
check and table of coefficients, **3:18** for long-range LOD and A/A.
Original profiles and captures lie on the storage in folders
`gi-lod-20261125/result`, `gi-delta-20261125/{result,result-guarded}`,
`gi-basis-20261125/result` and `gi-far-20261125/{result,quality-control}`.
Prototypes, summaries and a video of pairs of fixed frames lie in
`.bench-out/gi-lod-20261125/`. In the video on the left, the light is normal, on the right
 64 variant.

## Checking the proportion of needle coverage from 5 m

25 november 2026. At the request of the user, the previously prepared
variant. After the first 5 m of GI beam, a hit in the fir A card is accepted
its average 41,62% coverage and stable key to a point in the world.
The condition applies to primary sample beams and to shadow rays at
light-up. Outside the approximation branch, the initial
cross-sections. Both regimes used a single binary,
the same set of 1 024 firs and TAAU 720p → 1440p.

### Time

Quiet A1/B1/B2/A2 on Ryzen with RTX 3080. Full frame time - interval
between the beginnings of the neighboring sent personnel. Every window is cleaned
first 250 ms. The median of GI is calculated by the sum of the trace,
both lights and convolutions in one frame.

| Scene | Intervals A / B | Full frame P50 A → B, MS | P95 A → B, ms | Average FPS A → B | GI P50 A → B, ms | Δ P95 of the B−A frame in two pairs, ms |
|---|---:|---:|---:|---:|---:|---:|
| Inside the woods | 660 / 668 | 11,250 → 11,163 | 12,558 → 11,846 | 88,31 → 89,29 | 2,020 → 1,943 | −0,354 / −0,935 |
| The hero's passage | 693 / 695 | 10,882 → 10,771 | 12,266 → 12,630 | 91,31 → 91,69 | 1,923 → 1,822 | +0,249 / +0,463 |
| Under the spruce in the low sun | 491 / 490 | 14,250 → 14,284 | 16,017 → 16,118 | 69,42 → 69,24 | 1,982 → 1,980 | +0,231 / +0,335 |

The median tracing and relighting in two pairs decreased by
0,075 and 0,081 ms in the forest, on 0,067 and 0,129 ms on the aisle. Low on the ground
sunshine made the difference −0,040 and +0,153 ms. In the measuring windows
 GPU temperature increased from 74 to 85 °C, frequency was 1 710–1 875 MHz.
The direction of the change in P95 of the full frame coincided in both pairs for
scene.

### Light

In two regular launches and in the variant, eight pictures were compared
equal-stroke. Removed linear contribution of passage `AmbientLight`
post-processing. For the 8×4 grid, brightness was compared on pixels
with the same depth in all three images. We took into account areas
with the brightness of the standard light from 2% the brightest area of the frame. For A/B
the average light of the two controls. The tolerance is greater than 2% and
double the gap between staff.

| Scene | Personnel pair | P95 A/A | P95 A/B | Admission | Different pixels of depth A/A → A/B | Different Direct Sun Pixels A/A → A/B |
|---|---:|---:|---:|---:|---:|---:|
| Inside the woods | 1 | 0,09% | 18,34% | 2,00% | 307 → 338 | 292 → 312 |
| The hero's passage | 3 | 1,34% | 44,74% | 2,69% | 710 → 686 | 372 → 359 |
| Under the spruce in the low sun | 4 | 5,72% | 15,67% | 11,43% | 3 502 → 3 583 | 5 → 4 |

Percentage refers to indirect light, including very dark areas
passway. In the frame of a still camera inside the forest, the average linear
the brightness of this contribution has fallen on 6,35%. On a still frame with a low
sun `05-under-low` it fell to 7,01%, and P95 by area was
17,47% standard-scatter 0,61%.

The option left in the poster assembly. He improved P95 inside the forest,
he was in the midst of the sun and the sun was low
indirect light in all three scenes.

For the following GI optimizations, keep one work path. Copy that
supplant replaces the corresponding section of the state passage. For A/B
two assemblies or shader substitution in the test environment are enough.

Ryzen  **3 min 56,4 ** is taken with the input files and
transference. Profiles, GPU tags and pairs of frames lie in
`/mnt/shared/gothic-ai/gi-crown-5-20261125/result-timed/`.
Local summary and frame sheet are in `.bench-out/gi-crown-5-20261125/`.
