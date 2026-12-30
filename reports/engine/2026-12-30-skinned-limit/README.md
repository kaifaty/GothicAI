# Animated crowd at the cluster limit of the visibility buffer

2026-12-30, issue #2394. Revision `5f7fb8d4d`.

People and monsters are drawn by one of two paths. The visibility buffer path (Stage A2) skins their clusters
on the GPU and has room for `MaxSkinnedClusters` = 16,384 of them. What does not fit goes to the regular
`drawGBuffer`. The question was whether somebody disappears or is drawn twice when the limit is crossed.

**Answer.** Nobody does. The switch is safe, but it is not gradual: every eligible material shares one pipeline,
so the whole crowd is one draw command, and that command fits or does not. One person over the limit sends
everybody to the regular path. The limit counts all loaded people of the world, seen or not.

## Scene

[`skin-limit.bench`](../../../scripts/bench/skin-limit.bench) puts 192 people in front of the camera and adds 240
twice. Clusters are those of all loaded bodies. The engine passes the limit between the second and the third step.

| Step | Clusters of 16,384 | Commands: visibility buffer | Commands: regular |
|---|---|---|---|
| `below` | 12,177 | 1 | 0 |
| `near` | 15,585 | 1 | 0 |
| `above` | 18,993 | 0 | 1 |
| Market | 9,681 | 1 | 0 |
| Combat | 9,793 | 1 | 0 |

At most 205 clusters are visible in the market and 548 in combat. The rest of the ~9,700 belongs to people
elsewhere: about 730 are loaded, roughly 13 clusters each. About 500 more loaded people reach the limit, while the densest view
of the test had 7,645 visible clusters.

## Everybody is drawn once

A temporary probe (not in the repository) froze the poses, drew the same frame through both paths and compared
depth, normals, materials and motion vectors before lighting. It repeated this with the limit lowered to 75, 50 and 25 % of the
clusters, to the exact number, one less, and one. Every pixel of the frame was compared, so weapons and other
equipment drawn by other commands are included. Offscreen 640×480, RTX 3090, TAA off.

| View | Clusters: all / visible | Path at the real limit | Person pixels | Lost | Extra |
|---|---|---|---|---|---|
| Market, camera at 0/90/180/270° | 9,681 / up to 205 | visibility buffer | 3,843, 0, 3,621, 34 | 0 | 1 |
| Combat, three views | 9,793 / up to 548 | visibility buffer | 2,359, 2,522, 0 | 0 | 0 |
| Crowd of 192 | 12,337 / 2,649 | visibility buffer | 27,500 | 8 | 7 |
| Crowd of 480 | 16,153 / 6,403 | visibility buffer | 62,673 | 14 | 13 |
| Crowd of 576, camera 0 → 90 → 180 → 0° | 17,425 / 7,645 | regular | 87,509–119,046 | 0 | 0 |

- The lost and extra pixels are single ones on outlines, where two rasterizers round an edge differently.
- With the limit below the size of the command, everything went to the regular path and depth was identical.
- **A partial split** cannot happen today. To test it, the probe cut the crowd into 8 commands. Both paths together
  always held exactly 8 (7+1, 5+3, 3+5, 2+6 and 0+8), with at most 12 lost and 5 extra pixels per frame.
- **Depth** differs by at most 4.4e-6. **Normals** differ by about 0.01° in the median and 0.2° at the 99th percentile, by
  more than 1° in up to 140 pixels of the densest crowd.
- **Motion vectors**: 99 % of the differences are below 0.01 px (0.03 px in one crowd view). Up to 24 pixels per frame
  differ by more than 0.05 px, where the other of two surfaces won.
- **Diffuse** differs by more than 16/255 in up to 180 pixels of the densest crowd. Two runs of the regular path alone
  give up to 325 there: people inserted at one place stand inside each other, and either surface may win.

The scene ran without our content, so roughness and metalness maps were off and were not compared.

## Timings

Clean build without the probe on `ryzen-win`: RTX 3080 (clock capped by its owner), 2560×1440, TAA off, physics streaming off, original
game base without our content, one `quiet` job. The limit scene ran in the order on, off, off, on, and the table shows
the mean of the two medians and both p99 values. Market and combat ran once per path. Milliseconds.

"People" is the sum of `VisBuffer-Skin-Deform`, `-HW`, `-SW`, `VisBuffer-Resolve-Skinned` and `GBuffer`. The last one also
draws the rest of the world. The skinned resolve and `GBuffer` have separate timers, as the issue asked to check.

| View | People, GPU: buffer | regular | Whole GPU frame: buffer | regular | Poses, CPU: buffer | regular | p99 frame: buffer | regular |
|---|---|---|---|---|---|---|---|---|
| `below-1` | 0.72 | 0.53 | 10.35 | 9.92 | 1.89 | 1.85 | 13.9 / 15.0 | 14.4 / 13.9 |
| `below-2` | 0.69 | 0.51 | 9.29 | 8.90 | 1.72 | 1.71 | 13.1 / 13.0 | 12.7 / 13.1 |
| `near-1` | 0.72 | 0.53 | 10.54 | 9.85 | 2.04 | 2.03 | 16.2 / 16.6 | 15.7 / 15.7 |
| `near-2` | 0.67 | 0.51 | 9.20 | 8.95 | 2.04 | 2.04 | 14.8 / 14.7 | 14.2 / 14.4 |
| `above-1` | 0.54 | 0.54 | 10.19 | 10.14 | 2.33 | 2.33 | 16.0 / 16.6 | 16.1 / 16.2 |
| `above-2` | 0.50 | 0.50 | 8.97 | 8.89 | 2.35 | 2.34 | 14.1 / 14.5 | 14.5 / 13.9 |
| Market, 4 views | 0.22–0.35 | 0.20–0.28 | 6.24–10.13 | 5.86–10.06 | 0.38–2.27 | 0.37–2.27 | 7.3–11.5 | 7.0–11.3 |
| Combat, 4 views | 0.60–0.69 | 0.47–0.57 | 6.74–7.57 | 6.51–7.60 | 0.41–1.70 | 0.40–1.72 | 8.1–9.5 | 7.7–9.0 |

"Poses" is the time the main thread spends in the parallel animation pass (`animation_npc_pass`). In the crowd the worker
threads together spend 22–31 ms per frame on it.

| Peak video memory of the card, MiB | Buffer | Regular |
|---|---|---|
| Limit scene, two runs | 2,434 / 2,447 | 2,399 / 2,296 |
| Market | 2,309 | 2,276 |
| Combat | 2,272 | 2,277 |

**The visibility buffer path costs time here instead of saving it.**

- In the crowd below the limit it takes 0.05–0.10 ms off `GBuffer` and spends 0.20–0.28 ms in its own four passes.
- It also turns on `VisBuffer-Clear` and `VisBuffer-TileClassify`, 0.16–0.17 ms more. Nothing else in these scenes used
  the visibility buffer. Where other geometry is drawn through it, these two are paid anyway.
- Recording the G-buffer takes about 0.08 ms more on the CPU.
- The whole GPU frame is 0.25–0.69 ms longer below the limit and equal above it, where both settings draw the same way.
  In the market it is 0.07–0.38 ms longer. In combat two views are 0.25–0.28 ms longer, one is equal and one is 0.64 ms
  shorter. The fight goes differently in every run, so that view shows noise and not a gain.
- The measurement in #2235 counted the gain in `GBuffer` and the four new passes, but not the clear and the classification.

So a crowd over the limit loses nothing by taking the regular path. Whether the visibility buffer path should stay
the default for people is a separate decision. A run on Metal and on a base with other geometry in the visibility buffer
should come first.

## Limits of this check

- The probe ran on Vulkan. Metal was not checked.
- People walk away during the scene, so compare the two paths at one step, not the steps with each other.

## Repeat

Choose the path with `JIVAT_SKIN_VISBUFFER=0|1`. For timings run
[`run_perf_1440p.ps1`](../../../scripts/windows/run_perf_1440p.ps1) with `skin-limit.bench` in one `quiet` job. Over SSH
the script cannot see the game window to resize it, so also set `TEMPEST_WINDOW_SIZE=2560x1440` and check that the log says
`[bench] drawable 2560x1440`. The scene needs a build with the frame profiler.
