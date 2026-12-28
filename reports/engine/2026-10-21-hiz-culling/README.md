# The items were missing from the frames of the test bench on Mac: Hi-Z

21 october 2026. Mac, Apple M1 Pro, Metal.

## Symptoms

When shooting close-ups of objects (test bench [`own-mesh-relief`](../../../scripts/bench/own-mesh-relief.bench), [relief-record](../../content/2026-10-prop-relief/README.md)), individual objects were in the frame, then no. Lost the cabinet `NW_CITY_CUPBOARD_POOR_02`, ropes `NW_HARBOUR_ROPE_01` at the trolley, lamppost, shop, bookcase. It was with ours GLB, and with the originals. The census in each run showed that the interferences were open and replaced.  4–6 waiting after `cam hold` didn't help. In the same frames sometimes disappeared the outer walls of houses and the top of the city wall. Through them were visible illuminated rooms and distance, so it seemed that the time of day and the sky had changed.

![Left frames before repair, right after, the root of the content is the same](before-after.jpg)

Left frames run before repair, right - after, the root of the content is the same.
- The wardrobe is not painted, and its shadow on the wall remains.
- The trolley has no pole, ropes and the outer wall of the house.
- No shop.
- The ropes of the barrels are not even in the run, which was then considered successful.

## Reason

A shadow without an object shows that the object is loaded and is in the scene. It was rejected by the basic view visibility check, and shadows are considered their passages without this check.

Visibility in Jivat counts GPU, `shader/materials/visibility_pass.comp`.
1. The frame draws large static objects in the depth buffer.
2.  Hi-Z is built on it: the pyramid 64×64 → 1×1, in each cell the furthest depth is.
3. Every cluster in the world and every vob is checked with Hi-Z. If the near point of its frame is further than the cell, it does not draw. The meter to check is selected by the size of the frame on the screen: the frame is wider or higher than the 16 cells (in the 800×600 frame it is 256 pixels) is checked by the 5 mipe or 6.

Mipa builds `shader/hiz/hiz_mip.comp`.  1–4 MAPs are built by each working group. Mips 5–6 the last group of the same group should have been built dispatch: groups were considered atomic meters, override AMD SPD. The last group reads the 4 meep that other bands recorded. In Metal, a texture entry by one group does not have to be visible to another group of the same group dispatch. `coherent`  `memoryBarrierImage()` only gives a barrier within the group. So the last group read zeros or old values.

Zero in Hi-Z means "wall in front of camera". Everything that was tested by the 5–6 mipas behind such a cell was cut off. Which texels are damaged depends on the GPU schedule, so the missing ones changed from frame to frame and from run to run.

Example from sample log, frame 225 run `base2`.  4 — 4×4 by row, 5 — 2×2, values R16:

```
мип 4:  22324 22321 22322 22323 / 24193 24190 24191 23566 / 0 0 0 0 / 0 0 0 0
мип 5:  должно 24193 24191 0 0, записано 0 0 0 0
```

## Reproduction

The [`own-mesh-culling.bench`](../../../scripts/bench/own-mesh-culling.bench) test bench takes four dots from `own-mesh-relief`:
- table-room;
- shop;
- pole-cart;
- cabinet.

At each point, there are three frames: through 1 c, 2,5 c and 4 c after transfer. Runs took turns on Mac with original jamming: `WORLD=NEWWORLD.ZEN GOTHIC_AI=0 MOVABLE_VOBS=0 JIVAT_CONTENT=`.

A frame is considered incomplete if more 0,3 % of the pixels differ from the frame of the corrected build more than on 40 from the frame of the corrected build 255. The full frames match it to the pixel (0,00 %). Incomplete is 0,37–4,7 %, and it is always a missing object or wall.

| Build | Run | Incomplete staff from 12 |  Hi-Z checks with a spoiled mip 5 |
|---|---|---:|---:|
| up to | base1, broken | 10 | 2 from 18 |
| up to | base2, broken | 6 | 3 from 18 |
| up to | base3 | 10 | — |
| up to | base4 | 12 | — |
| after | fix1, broken | 0 | 0 from 18 |
| after | fix2 | 0 | — |
| after | fix3 | 0 | — |
| after | final1, final | 0 | — |

Before the repair was incomplete 38 frames from 48:
- shop - 9 from 12;
- trolley - 9 from 12;
- cupboard 10 from 12;
- bookcase - 10 from 12.

After repairing incomplete 0 frames from 48, all runs matched to pixel. The full `own-mesh-relief` with the root of our GLB after repair gave all 16 frames with all the items pictures (on the right in the picture above).

 [`hiz-check.patch`](hiz-check.patch) sample is temporary, not included in the code. S `JIVAT_HIZ_CHECK=15` once 15 the staff reads all the mips Hi-Z and he writes to the journal how many Texels of each mip are closer or further than the maximum of its four sources. Before reading, the sample waits for GPU downtime, and this changes the frame schedule. Therefore, the damaged 5 mipe she catches less often than the missing are visible in the frames.  1–4 and 6 Mipes relative to 5 Mipes were correct in all tests.

## Fixing

- `hiz_mip.comp`:  5–6 chips are built by a separate dispatch from one group (`baseMip = 4`), the counter is removed.
- `Renderer::buildHiZ`: second dispatch, when the MIPs are greater than five. Between the two dispatch Metal itself puts the dependence on texture: resources trackable, encoder sequential.  Vulkan barrier puts resources tracking Tempest.
- The `processTile` entry limit is now different for each level. The tail used to write 6 mip beyond texture 1×1.

Price: One dispatch per 64 stream over 4×4 texture per frame.

## What does that mean for the test bench

No separate waiting rule after `goto pos` is required. After repairing the frames through 1 with after transfer are complete, and the previous expectations of scenarios are enough. The was/steel "comparisons"taken on Mac before this repair could have lost items in either of the two runs. Therefore, the difference in the presence of the subject in such frames cannot be considered the result of editing.

## Ryzen

21  RTX 3080, Linux, Vulkan, `main` after repair, `BENCH_HOST=ryzen` with the same settings. Two `own-mesh-culling` runs gave 12 full frames of the 12. Seven pairs matched to a pixel, the other five differ in 4–12 of disparate pixels, of which more 40 from 255 - one. In all the shots on the spot, the bookcase, the bench, the lamppost and the ropes at the trolley, the closet. The third run with the breakdown and `JIVAT_HIZ_CHECK=15` made 35 Hi-Z:  1–6 is equal to `0/0`, all 12 frames are complete. So, on Vulkan barrier Tempest two-way dispatch work. The assembly before repair on Ryzen was not driven, so whether there was a missing, it is unknown.

## Repeat

```sh
# two-run; PNG should match to a pixel
BENCH_HOST=local WORLD=NEWWORLD.ZEN GOTHIC_AI=0 MOVABLE_VOBS=0 JIVAT_CONTENT= \
  scripts/bench.sh own-mesh-culling <absolute out>
#  git apply reports/engine/2026-10-21-hiz-culling/hiz-check.patch, assembly, then JIVAT_HIZ_CHECK=15
```
