# The order of drawings and boundaries of grass links

Step 1 [grass-plane](../../../docs/grass-plan.md), 2026-11-18. Ryzen, RTX 3080, Vulkan, 2560×1440, content `working-34`. Build `f0d2c0549` for 1and `6f679b724` for 1b.

## Drawing order

Four runs `grass-frames.bench` calmly-1, off-1swell-2, off-2. It was used to turn off `JIVAT_GRASS_ORDER=0`. All runs ended with 0, and all 16 shooting points completed the ring. To the left of `/` is the average absolute difference on RGB channels from 255, to the right is the fraction of pixels with a difference greater than 8 over at least one channel.

| Type | Including -1 /inclusive-2 | Off -1 /off-2 | On--1 /off-1 | On--1 /off-2 | On--2 /off-1 | On--2 /off-2 |
|---|---:|---:|---:|---:|---:|---:|
| `meadow-1` | 1,2342 / 3,8666 % | 0,9350 / 2,0210 % | 1,0159 / 2,6306 % | 1,2343 / 3,8662 % | 0,9349 / 2,0209 % | 0,0049 / 0,0000 % |
| `far` | 0,9600 / 1,6384 % | 0,2063 / 0,2356 % | 1,1884 / 2,7222 % | 1,2128 / 2,8157 % | 1,1009 / 2,0242 % | 1,0636 / 1,8956 % |
| `game-verge-across` | 1,5705 / 6,2652 % | 1,3562 / 4,9947 % | 1,1813 / 4,9541 % | 1,6825 / 6,7732 % | 1,1735 / 3,9877 % | 0,8519 / 2,4728 % |
| `stone` | 0,7903 / 3,4535 % | 1,0273 / 3,8335 % | 1,2170 / 4,3192 % | 1,3934 / 5,4660 % | 1,1112 / 4,0209 % | 1,2216 / 4,7183 % |

**The host received 1a for all six pairs.** Two runs with the same order differ on average on 0,21–1,57 from 255, with different order - on the average 0,005–1,68. Initial comparison with one pair of on--1 /in--2 understated the spread. On the maps of the difference `far` and `stone`, which the presenter compared, the displacements of the blades of grass are distributed throughout the meadow equally in pairs with the same and different order.

On `meadow-1` at the coincident wind phase, the steam on -2 /off -2  0,005 from 255 and 0,00 % pixels with a difference of more 8. Exactly matched 3 638 975 from 3 686 400 pixels the biggest difference in the channel is 5  255. In the same phase, the order leaves the image almost the same.

On `stone` four `grass stats` showed 347 567 grass 1 467 015 triangles and 76 renderings. On `far`, ring readiness events were shown with 447 992 blade blades and 1 827 590 triangles, with 447 702 off and 1 826 720. Drawings in all four runs 93. On `far`, these counters are taken before the frame is waiting. Sorting is performed after assembling the list of drawings and the table of segments, each call carries its original `push.table`.

A normal `gothic-grass-test` run checks sorting by default and with `JIVAT_GRASS_ORDER=0` on CPU. In the fixture, two long-distance renderings and 40 at an equal distance, each with its own displacement. Separate launch of the same fixture with `std::sort` instead of `std::stable_sort` ended with the code 1. The call location in `GrassField::draw` checks the `grass-frames.bench` booth as this path requires buffers and commands GPU.

The footage lies in the `.bench/grass-order-links/` of this worktree. In each folder `order-on-1`, `order-off-1`, `order-on-2`, `order-off-2` eat `meadow-1.png`, `far.png`, `game-verge-across.png` and `stone.png`. The number of all pairs in `.bench/grass-order-links/order-comparison.txt`.

## Link boundaries

 `working-34` meadow uses the base length of a regular 20 cm. The vertical field of view of the test bench is 67,5° (`SystemPack.ini`), so the focal length of the projection in pixels is equal to `1440 / (2 × tan(67,5° / 2)) = 1077,56`. Near the center of the frame, a `L / n` link at a depth of `D` is projected into the `1077,56 × L / (n × D)` pixel when the link is perpendicular to the direction of view. For the two variants, the 9 and 12 pixels are taken on the **after** link to go to less detail, and the `D = 1077,56 × 20 / (n × 9)` or 12 is rounded to whole meters.

Bending loss estimated by `bladeDir` and `bladePoint` from `grass.vert` in calm. For all 16 encoded slopes, 8–48° was compared to broken `n` and `n−1` links on the same proportion of the length of the blade of grass. The maximum displacement of the center of the strip is measured at the tops of both broken and translated into pixels by the same projection. In the game, the threshold is taken at the near point of the cell, and the depth of the blade of grass and its inclination to the camera change.

| Variant | Border, see | Transition | Ring to → after, pixels, 20 cm | Max. shift of bending, pixels, 20 / 50 cm |
|---|---:|---:|---:|---:|
| The old one | 1000 | 4 → 3 | 5,39 → 7,18 | 0,18 / 0,45 |
| The old one | 2500 | 3 → 2 | 2,87 → 4,31 | 0,18 / 0,44 |
| The old one | 4500 | 2 → 1 | 2,39 → 4,79 | 0,38 / 0,95 |
| 9 pixel | 800 | 4 → 3 | 6,73 → 8,98 | 0,22 / 0,56 |
| 9 pixel | 1200 | 3 → 2 | 5,99 → 8,98 | 0,37 / 0,92 |
| 9 pixel | 2400 | 2 → 1 | 4,49 → 8,98 | 0,71 / 1,77 |
| 12 pixel | 600 | 4 → 3 | 8,98 → 11,97 | 0,30 / 0,75 |
| 12 pixel | 900 | 3 → 2 | 7,98 → 11,97 | 0,49 / 1,23 |
| 12 pixel | 1800 | 2 → 1 | 5,99 → 11,97 | 0,95 / 2,36 |

The [`grass-links.bench`](../../../scripts/bench/grass-links.bench) script shoots the four views above, adds `meadow-along` along the meadow, writes `grass stats` at each frame, and records about 18 from running in normal wind.

For `meadow-along`, the camera is in `(41100, 3900, −1600)` and is aimed at `(42350, 3300, 2150)` in centimeters of the world. From the 256×144 grid of rays within the frame 2560×1440, the first hits in the relief of `NEWWORLD` with the material of the `NW_NATURE_WALDBODEN_03.TGA` meadow on a slope less are counted 35°. In the horizontal bands 10–15, 15–20, 20–25, 25–30, 30–35, 35–40 and 40–45 m are obtained respectively by 3862, 1941, 1196, 587, 311, 575 and 433 hit. Examples of relief points on 10,00, 25,00 and 45,01 m — `(41014, 3406, −604)`, `(41309, 3309, 891)`, `(43750, 2940, 2038)`.

When calculated at the nearest point of the cell 8 m, as in the engine, in the bands 0–10, 10–25, 25–45 and 45–64 m hit 9537, 3020, 1545 and 400 of such rays respectively. Check covers the relief within the frame boundaries. The time of the graphics card refers to the step of the 5 plan.

### Account and materials for selection

One run to a set of thresholds. `grass stats` counts the applied blades of grass and triangles. On each species, the number of blades of grass coincided in all three variants.

| Type | Grass on the option | Triangles, 1000/2500/4500 | Triangles, 800/1200/2400 | Triangles, 600/900/1800 |
|---|---:|---:|---:|---:|
| `meadow-1` | 332 067 | 1 453 691 | 1 036 039 | 907 225 |
| `far` | 447 702 | 1 826 720 | 1 354 482 | 1 113 432 |
| `game-verge-across` | 335 111 | 1 456 147 | 1 035 487 | 901 135 |
| `stone` | 347 567 | 1 467 015 | 1 068 011 | 861 143 |
| `meadow-along` | 387 805 | 1 667 003 | 1 058 441 | 986 961 |

The first shorter version serves 25,9–36,5 % less triangles, the second - 37,6–41,3 % less. There's five in every folder PNG (`meadow-1.png`, `far.png`, `game-verge-across.png`, `stone.png`, `meadow-along.png`) and the counter log `events.jsonl`. Each clip contains a 534 frame in 2560×1440, lasts 17,8 with and shows a route around 58 m in the coordinates of the hero.

| Thresholds, cm | Folder with the footage in worktree | Clip in worktree |
|---|---|---|
| 1000/2500/4500 | `.bench/grass-order-links/links-default/` | `.bench/grass-order-links/links-default/meadow-run.mp4` |
| 800/1200/2400 | `.bench/grass-order-links/links-9px/` | `.bench/grass-order-links/links-9px/meadow-run.mp4` |
| 600/900/1800 | `.bench/grass-order-links/links-12px/` | `.bench/grass-order-links/links-12px/meadow-run.mp4` |
