# Price of strands in the frame

2026-11-11.  3 Step from [parsing](quality.md#what-do-i-suggest): Measuring. The user looked at [skin](skin.md) and said, "OK, let’s measure it.". Here is how much a head with [strand](strands.md) costs a graphics card and memory, what the price depends on and what it follows for detail levels. Levels and rare shadows are taken the next step: [level of detail](lod.md).

## Goal

Know the price of one head with strands near the face and far on RTX 3080 and Mac, and find where it sits: in pixels, in tops or in shadows. This determines what levels of detail are needed and where the cap boundary is far away.

## Measurement method

- **Test setup** `scripts/perf.sh`:  `face` - the face of the hero is large, 38–60 cm, four angles;  `face-far` ([`perf-face-far.bench`](../../../scripts/bench/perf-face-far.bench)) is the same market point at noon with 1,2, 3 and 7 m front sideways and with 15 m back. In the frame with 15 m hero closes the canopy pole.
- **Ryzen**: RTX 3080, 1920×1080, permission, VSM. All options - on one binary, each start of the game is fresh, two repetitions; bidder `gq quiet`.
- **Options**: head original; strandless head; it's not like it's normal maps and skin roughness; card-cut; whole strands and the proportion of 0,5, 0,25 and 0,1 (`JIVAT_GROOM_SHARE`: smaller strands, each wider).
- **We believe.** On the market, the frame rests on the processor: 8,5 ms at 2,7 ms of video card operation. The frame rate from strands on Ryzen does not change, so the measure is the time of the graphics card per frame (`gpu_ns`) and the time on the passes (`JIVAT_GPU_PASSES=1`, one repeat).
- **Mac**: M1 Pro,  1728×1117 window (3456×1918 frame), one repeat, with default game resolution and full gameplay. The machine was under someone else's load (18–40 average load), the numbers are rough.

![Types of test bench face-far: 1,2, 3, 7 and 15 m](cost-3a-views.jpg)

## Figures, Ryzen

Time of graphics card per frame, MS, average for two to six launches. The spread between launches of one option - up to 0,07 ms.

| Variant | Face big | 1,2 m | 3 m | 7 m | 15 m |
|---|---|---|---|---|---|
| Original head | 2,74 | 2,77 | 2,77 | 2,81 | — |
| Your head without strands | 2,75 | 2,77 | 2,75 | 2,71 | 2,71 |
| She's not a skin map | 2,78 | 2,82 | 2,81 | 2,78 | — |
| Cards | 2,78 | 2,82 | 2,80 | 2,77 | — |
| Come on, share 0,1 | 2,84 | 2,86 | 2,83 | 2,79 | 2,77 |
| Come on, share 0,25 | 2,86 | 2,83 | 2,83 | 2,81 | 2,81 |
| Come on, share 0,5 | 3,12 | 2,98 | 2,96 | 2,91 | 2,90 |
| Stick it all together | 4,23 | 3,92 | 3,92 | 3,54 | 3,39 |

This meter is underpriced. Here's the time of the passages that draw and weed out geometry -- a strandless addition to the head, MS:

| Passage | What it does | Side face | 3 m | 7 m | 15 m |
|---|---|---|---|---|---|
| `GBuffer` | framer | 0,96 | 0,27 | 0,30 | 0,26 |
| `Visibility` | screening | 0,57 | 0,57 | 0,28 | 0,28 |
| `VSM-visibility` | sunshine | 0,64 | 0,64 | 0,61 | 0,64 |
| `VSM-rendering` | shadow-drawn | 0,41 | 0,40 | 0,37 | 0,36 |
| **All right, strands** | | **2,56** | **1,85** | **1,55** | **1,52** |
| Share 0,5 | | 1,16 | 0,87 | 0,82 | 0,92 |
| Share 0,25 | | 0,65 | 0,51 | 0,45 | 0,52 |

The remaining frame passes (light, fog, TAA, Bloom) with strands become shorter: 1,90 ms without strands, 1,25 ms with strands. The scene and resolution are the same.

Triangles in the frame: without strands – 0,6–1,5 million, with strands – 5,5 million more at any distance.  1,37 file has millions of triangles: strands pass the pipeline four times per frame.

Memory of the video card on the head, by the bootloader (not measured): 23 422 sluglet - 54 MB of vertices and 24 MB of indices. Skin maps – 34 MB (color 11, normal 22, roughness 0,7).

## Figures, Mac

The frame on Mac rests on the video card, so the measure is the frame time, median, MS (in brackets - frames per second). Two resolutions: by default, the game on Mac draws 75 % of the frame and stretches it MetalFX.

| Variant | 75 %, facet | 75 %, far away (1,2–15 m) | Full, big face | Full, far away |
|---|---|---|---|---|
| Your head without strands | 10,8 (93) | 11,0 | 13,9 (72) | 14,3 |
| Come on, share 0,1 | 12,9 (78) | 14,2 | — | — |
| Come on, share 0,25 | 14,4 (69) | 16,1 | 18,4 (54) | 19,3 |
| Stick it all together | 26,4 (38) | 25,7 | 32,8 (30) | 27,2 |

Line "share 0,25"at 75 % removed when downloading Mac jumped up 230; she agrees with her neighbors, but she has less faith.

On the passes on Mac, the price sits there: `GBuffer` and two maps of the sun's shadows (`ShadowMap #0`, `#1`), then screened out. There are no exact numbers on the aisles: on Metal their intervals overlap.

The lines on Metal are drawn correctly: hairstyle, beard and bristles in place.

![Mac, 1,2 m the whole strand and a quarter of strands four times wider](cost-3a-share.jpg)

## Findings

- **Your head, skin maps and cards in the frame are worth nothing**: the difference with the head of the original - within the range.
- **Whole - 1,5–2,6 ms 3080 graphics card on one head.** On Mac, one head drops the frequency from 93 to 38 frames per second; the price does not fall there either.
- **The price almost does not fall with distance.** The face has a 2,6 ms, with a 15 m, where the head is smaller than 20 pixels and is closed by a column, - 1,5 ms. Pixels only give a third of the price on the face; the rest is sifting out 23 thousand medlets and vertices, and their number does not depend on the distance.
- **Shadows are 1,0 ms at any distance** — halfway. The top shader chooses the share of strands for shadow: the rest of the tapes he claps, but the screening and tops have already been paid for all.
- **The price is approximately proportional to the number of strands**: A quarter of the strands - a quarter of the price at the face and a third in the distance.
- **The common counter of the video card understates the price at light load.** According to him, half of the strands are 0,37 ms, all - 1,5 ms; on the aisles - 1,2 and 2,6 ms. The rest of the passages under load go one and a half times faster. It seems that the card at low load resets the frequency; it's not tested.  `gpu_ns` light scene measurements should be read with this amendment.
- ** `cam face` for 7 m and further rests on the walls of the market.** The first version of the test bench measured with 15 m wall: the price of strands there is zero, screening out on the screens works. The view is rearranged behind the hero's back.

## What does this mean

Proposal, decision by the user:

1. **Shadows - with a small proportion of strands selected by the list, not by the shader.** The strands in the file are mixed, the first N % is the ready-made rare level. He's the only one who walks through the shadows. Waiting: shadows of 1,0 → about 0,1 ms per head.
2. **Levels by head size on the screen - the beginning of the list**, as in idTech: closer to 1,5 m - all strands, up to 4 m - half, up to 10 m - a quarter or a tenth. It doesn't add to memory. Waiting with the first item: 1,6 ms at the face, 0,5 ms in conversation from two to three meters, 0,1–0,2 ms away.
3. **Further 10–15 m - cap**: strandless. She's not yet.
4. **Mac**: even a tenth of the strands costs 2–3 ms per head. By default - no more than a quarter of strands at the face, shadows from the hat, strands only at the near heads.

Crowd of the market in 20 heads even on the tenth share of strands - 2–4 ms on 3080. For NPC in the distance you need a hat, strands - the heroes of the conversation and the inner circle.

## Outstanding work

- Levels of detail and rare shadow are made the next step, their price is in the form of a [level-note](lod.md#cost).
- A small fraction of the strands in the eye of the user is not accepted; a couple of frames above - one angle on Mac, no clips.
- Several heads with strands in the frame were not measured: one head, a hero.
- The scene where the frame rests on the 3080 graphics card was not measured. The reason for acceleration of the remaining passages under load is not checked.
- Video card memory counted by downloader, not measured.
- Mac he was under a different load, one repetition; there are no exact numbers in the aisles.

## Commands

```
# one head, one option (Ryzen; for Mac — BENCH_HOST=local)
BENCH_HOST=ryzen PERF_WINDOW=1920x1080 PERF_REPEAT=2 \
  PERF_ENV='JIVAT_CONTENT=<корень контента> JIVAT_GROOM_SHARE=0.25' scripts/perf.sh face face-far
# time on passages: add to PERF_ENV JIVAT_GPU_PASSES=1
```

Content variants – copies of `hero-head-3a-skin6`: without `groom` in `characters.json`, without `normal` and `orm` in skin recording. Reports of runs outside git: `/mnt/shared/gothic-ai/busy-euclid-ac58db/perf-hair/runs/` on storage Ryzen.
