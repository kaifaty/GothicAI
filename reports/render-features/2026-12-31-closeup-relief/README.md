# What stone with relief costs up close

[Task #2393](https://github.com/kaifaty/GothicAI/issues/2393). Stone with relief now has a material shader of its own. The
picture did not change.

**The most expensive shader drew the simplest stone.** Displaced geometry and projected relief went to the tile bin that
also holds the code of swaying trees, voxels and crowns. Stone uses none of it but paid for its size. Without it the
material pass of the close-up takes 1.81 ms instead of 2.30, and that of the Akil ledge 1.14 instead of 1.77.

**The default game does not gain yet.** There the rock of the world is drawn in the `GBuffer` pass, and no object of the
measured views reaches the new shader. The gain comes with `JIVAT_LANDSCAPE_VISBUFFER=1` or `JIVAT_DISPLACEMENT=1`, both
off by default.

## Protocol

- Engine 38cbe6a76 with the change of this task. Both sides come from one build in which a temporary switch sent the stone
  to the old bin, with a label of its own for each bin. The switch and the labels are not in the change.
- Windows, Vulkan, RTX 3080 held at 1365 MHz, a 2560×1440 window, default settings except those named.
- Close-up, flight and city: [`highpoly-nanite.bench`](../../../scripts/bench/highpoly-nanite.bench) with
  `highpoly_bench_assets.py --seed 73013 --tile-grid 250 --tex-size 512 --instances 12 --cook-lod`. The generator writes
  parallax only. For this task each of its three materials also got
  `"displacement": {"source": "alpha", "scale_cm": 4, "center": 0.5, "max_subdiv": 4}`. The height of the December runs was
  not recorded, so their milliseconds are not comparable. The camera is 3–4 m from the paving and the wall.
- Rock: the views `dense` and `ledge` of [`world-relief.bench`](../../../scripts/bench/world-relief.bench), which #2945
  measured, with the materials of that task, 6 s each after 15 s of standing. The eight edited world cells of that set were
  left out. With them the engine assembles the world from GLB instead of the cooked pages, and no rock reaches the
  visibility buffer.
- Time: `quiet` jobs, `JIVAT_GPU_PASSES=1`, three runs a side in alternating order. The two runs without displacement in the
  next table are single.

## Relief and materials apart

GPU ms of the close-up:

| | Materials | Building the relief | Median frame |
|---|---:|---:|---:|
| Flat, `JIVAT_DISPLACEMENT=0 JIVAT_PARALLAX=0` | 0.59 | – | 10.87 |
| Parallax, `JIVAT_DISPLACEMENT=0` | 1.15 | – | 11.25 |
| Displaced, old | 2.30 | 1.35 | 13.90 |
| Displaced, new | **1.81** | 1.35 | **13.40** |

"Materials" is `VisBuffer-Resolve`, "building" is `VisBuffer-Disp-HW` (1.24) and `VisBuffer-Disp-Split` (0.11). `GBuffer`
is a separate pass after them, 0.54 ms in every row, so the border between the two is clean. The material pass was the
largest part of the displaced stone, and it was the part to cut.

## What changed

- `vis_tile_classify.comp` sends displaced geometry and projected relief to Bin 6. A tile of 16×16 pixels where a tree
  stands before the stone is drawn by both bins, each its own pixels.
- `VIS_RESOLVE_RELIEF` of `vis_resolve.frag` is the surface shader plus displacement. Its SPIR-V is 219 KB against 365 KB
  of `VIS_RESOLVE_HEAVY`.
- `VIS_RESOLVE_HEAVY` remains for materials that need the tree code together with the surface or displacement code, such as
  a displaced material with an alpha test.

## Time of the frame, ms

Mean of three runs and, in brackets, their range.

| View | | Old | New |
|---|---|---:|---:|
| Close-up, displaced | materials | 2.30 (2.29–2.31) | **1.81** (1.79–1.82) |
| | p50 | 13.90 (13.80–14.01) | **13.40** (13.36–13.44) |
| | p99 | 15.88 (14.82–16.44) | 14.90 (14.49–15.12) |
| Flight, displaced | p50 | 11.36 (11.20–11.49) | 11.32 (11.28–11.38) |
| | p99 | 12.64 (12.50–12.77) | 12.77 (12.40–13.26) |
| City, displaced | p50 | 12.01 (11.93–12.07) | 12.01 (11.99–12.04) |
| | p99 | 12.92 (12.88–12.96) | 12.82 (12.79–12.84) |
| Rock `ledge`, displaced | stone | 2.35 (2.34–2.35) | **1.95** (1.94–1.97) |
| | p50 | 12.10 (11.97–12.18) | 11.82 (11.54–12.06) |
| | p99 | 13.39 (13.06–13.84) | 13.09 (12.72–13.42) |
| Rock `ledge`, flat | stone | 1.77 (1.76–1.79) | **1.14** (1.13–1.15) |
| | p50 | 11.37 (11.30–11.49) | **10.76** (10.74–10.78) |
| | p99 | 12.58 (12.29–12.99) | **11.77** (11.70–11.83) |
| Rock `dense`, displaced | stone | 1.51 (1.50–1.52) | **1.21** (1.21–1.21) |
| | p50 | 12.75 (12.74–12.75) | **12.55** (12.45–12.70) |
| | p99 | 14.22 (14.12–14.40) | 14.36 (14.10–14.67) |
| Rock `dense`, flat | stone | 1.17 (1.17–1.18) | **0.73** (0.73–0.74) |
| | p50 | 12.33 (12.28–12.38) | **11.92** (11.88–11.97) |
| | p99 | 13.52 (13.32–13.83) | **13.05** (12.93–13.20) |

Bold marks results whose ranges do not touch. The rock runs use `JIVAT_LANDSCAPE_VISBUFFER=1`; "flat" is without
displacement, "stone" is the bin of the stone alone. The flight and the city have almost no stone near the camera. Peak video
memory of the card is 3.3–3.5 GiB in the generated scene and 3.7–3.9 GiB at the rock on both sides.

With the default settings the two rock views were measured too. No stone reached the bin, and the frame did not change.

## Does it look the same

![Left the old shader, right the new. Above the generated paving and wall in low sun, below the Akil ledge](old-new.jpg)

Left the old shader, right the new. Separate runs filmed an approach, a retreat to 22 m and a slow pass in low sun, once with
each shader.

- Generated close-up, 315 and 150 frames: no pixel differs by more than 16 of 255 in any frame at the size of the clip. In
  the full-size stills at most 0.0003 % do.
- Rock with the visibility buffer, displaced and flat: on the stone 0.004–0.005 % of the pixels of the stills differ by more
  than 16, and at most 0.001 % during the retreat.
- Around the stone the spruce branches near the camera and the grass do differ, by more than 16 in 2.5 % and 1.9 % of their
  pixels with displacement. Two runs of the old shader, with and without displacement, differ there by 4.2 % and 3.6 %. This
  is the spread between runs.
- The frames were looked at as well. Seams, highlights, outline, shadows and the change from displaced to textured relief are
  the same.
- `gothic-mesh-impostor-test --gpu` on a second NVIDIA card with Linux: the tiles match the full-screen shader within 1 of
  255 on displaced stone, and displacement leaves no holes.

## Limits

- Timed on one card. Metal and AMD were not run. Metal uses the same shaders through the `VISBUF_ATT` variants.
- Without material maps there is no Bin 6, and such stone goes to `VIS_RESOLVE_HEAVY` as before.
- What is left of the close-up: 1.24 ms of `VisBuffer-Disp-HW`. Leaving flat patches without subdivision (stage 7.2a of the
  [plan](../../../docs/render-opt-phase7-plan.md)) is the next step there.
