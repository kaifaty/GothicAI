# Light behind partitions

[Study #3144](https://github.com/kaifaty/GothicAI/issues/3144), 3f722ce28287b8024d6e2f07c79378f2d484b39b. With a lamp behind a closed 4 cm partition the visible ceiling seam brightens by up to 22.38 code values out of 255, averaged over 8×8 pixels. The local direct pass is zero at that peak. Even after accounting for the response of the indirect reference, the excess is 0.00952 linear Y. The largest errors occur near the edges. The middle of the same view shows little change.

## Reproduction

Apply [leak.patch](leak.patch) to the above revision and build Gothic2Notr on Windows with benchmark support. Use RTX 3080, Vulkan, native scale, sound and music off, JIVAT_RT=1, JIVAT_EYE=0, JIVAT_GI_JUMP_RESET=1, JIVAT_RENDER_PIPELINE=0, JIVAT_BENCH_VISIBLE=1 and JIVAT_LINEAR_SHOT=1. Use the default GI contact AO. Set JIVAT_GI=1 for GI and 0 for PT. Every PT script toggles path tracing and each shot resets accumulation for the next measurement. PT omits the direct term at the first hit. Only the GI PNG records the regular final picture. The linear ambient target includes contact AO and the local lamp target excludes sunlight. These targets do not sum to the final display.

Use the [Windows launcher procedure](../2026-12-26-gi-baseline/README.md#windows-performance-rtx-3080) with an empty content directory and profiling disabled. Start a fresh process in each output's run directory. Keep log.txt, bench.log and PNGs in its parent, raw RGBA16F files in run. Check the final drawable, errors and shot counts. Full frames stay outside Git.

- Generate the standalone package with `python rooms.py rooms` using [the generator](rooms.py). Use [the room setup](../2026-12-29-gi-response/README.md#reproduction), --game rooms/empty_game, engine-core, 800×600, LAMP_EVENTS=1 and the generated gi.bench and pt.bench in fixed-room-gi and fixed-room-pt. The lamp handle is only valid for a single world. Verify 32 lamp events per run. In a preliminary pair the camera changed in the same step as a screenshot and some PT shots had one sample. The final scripts wait 300 ms before the next cut. Only the corrected pair is used.
- Use [game-gi.bench](game-gi.bench) and [game-pt.bench](game-pt.bench) with NEWWORLD.ZEN and no lamp events, 1920×1080, in leak-game-gi and leak-game-pt. Keep the hero near each target and hide animated, morph and particle draws. The second sample follows 10 seconds later. Lamps can flicker. This is a within-run repeat.
- Run `python measure.py fixed room` and `python measure.py leak game` with NumPy and Pillow. The [reader](measure.py) checks dimensions, finite samples, matched names and PT counts. [Room measurements](fixed-room.csv), [paired regions](fixed-diff.csv) and [game masks](leak-game.csv) use Rec.709 Y. Display uses the same weights on 8-bit RGB. Coordinates start at the upper left.

## Closed side

The four chambers have centers at X = 0, 800, 1600 and 2400 cm after import. A divider at Z = 12.5 cm spans the walls, floor and ceiling. The first two rooms have 20 and 4 cm solid walls. The third has a 120 cm wide opening. The last has a 10 cm slab centered at Y = 312.5 cm instead of a vertical wall. The walls overlap at the joints. The neutral and red sides use constant textures. There is one lamp of range 550 cm. Within each chamber it starts at local (0,150,125) and moves to (220,245,80), or (0,430,100) and (220,380,220) above the slab. The light is farther from the divider than the 20.625 cm shadow endpoint allowance.

In the vertical cases the closed-side camera looks from local (0,145,−239) to (122,205,0). Below the slab it looks from (0,115,−170) to (155,305,150). Each sequence starts on the lit side, cuts to the other side, shifts the camera over 800 ms, moves the source, returns the camera, then disables the source. Shots are at rest. The two samples per main condition are averaged. Subtract the disabled mean from each enabled mean. Screen the 7,500 disjoint 8×8 cells for GI change minus PT change above the larger of 0.0004 and three times the sum of the two repeat ranges (for each method, the larger range across on and off). Require at least 2 display levels and less than 0.0004 absolute lamp-pass change. This threshold screens for visible effects. Two samples cannot establish statistical significance.

| Barrier | Lamp | Peak excess at (x,y) | GI change | PT change | Display change there | Cells passing |
|---|---|---|---:|---:|---:|---:|
| 20 cm | Center | (120,80) | 0.000635 | 0.000097 | 1.37 | 0 |
| 20 cm | Moved | (512,184) | 0.001544 | 0.000341 | 3.51 | 3 |
| 4 cm | Center | (184,104) | 0.003382 | 0.000024 | 8.16 | 105 |
| 4 cm | Moved | (520,192) | 0.009886 | 0.000364 | 22.38 | 97 |
| Slab | Center | (96,304) | 0.000447 | 0.000017 | 0.99 | 0 |
| Slab | Moved | (392,352) | 0.002101 | 0.000619 | 4.74 | 8 |

The opening is a positive control. Its mean indirect Y is 0.00280 versus PT 0.00271 with the centered lamp. The displayed change peaks at 70.90. Cells in this room are allowed to brighten. The other three rooms have mean lit-side GI / PT of 0.00981 / 0.00977, 0.00947 / 0.00957 and 0.00552 / 0.00559. In the closed views the final disabled mean ambient Y is below 0.000001. Even PT has a small repeatable response near a junction ([#3209](https://github.com/kaifaty/GothicAI/issues/3209)). Shadow queries start 1 cm along the ray and cull back faces. That is a possible source of bias. The measurements alone cannot identify its cause.

## The reference at the joints

[Issue #3209](https://github.com/kaifaty/GothicAI/issues/3209), 2026-12-30. The response of PT behind the sealed walls was an error of its shadow ray. The ray started 1 cm along its way. On the ceiling closer than that to the wall it started inside the wall, and the far face it left through is culled. The values above were taken with that ray.

Rooms with pt.bench on RTX 3090, Vulkan, Linux. Peak of the 8×8 cells, lamp on minus lamp off, moved lamp. Two samples of the same condition differ by up to 0.00015 there with the old ray and by up to 0.000008 with the new one.

| Shadow ray | 20 cm | 4 cm | Slab | Opening, mean, centered lamp |
|---|---:|---:|---:|---:|
| 1 cm skipped, as before | 0.00145 | 0.00174 | 0.00062 | 0.002710 |
| 0.1 cm skipped | 0.00017 | 0.00021 | 0.00008 | 0.002705 |
| 1 cm skipped, back faces stop the ray | 0.000003 | 0.000003 | 0.000005 | 0.002704 |
| Nothing skipped, start off the triangle (now) | 0.000003 | 0.000002 | 0.000005 | 0.002704 |

The peak follows the skipped distance and goes with the culling, so it is this pair and not the geometry, the end of the ray, the alpha test or other bounces. The lit sides keep their means to the sixth decimal. Letting back faces stop the ray would close one-sided surfaces of the game as well, so the culling stays.

The start is 0.01 cm (0.1 cm at 1 km from the origin) off the plane of the hit triangle, on the side the ray leaves to. Always taking the camera's side is wrong: smooth normals and two-sided materials take light from behind that plane, the ray hits its own triangle, and the hut by day lost 1.9 % of its displayed brightness, the market 0.7 %, with a round tower darkened in broad patches. On the light's side six game views (candle-lit house, hut, stable, harbour at night, forest, market; 640×480) keep their mean linear light within 0.2 %, below the difference of two samples, except the candle-lit house, which loses 0.6 % with its many contacts. 17 of 28,800 cells are darker by more than 5 %, none brighter. They are lines in creases and along joints, the contacts under 1 cm that the old ray lost.

PT can now be used as the reference at joints. It still lets light through a one-sided surface that faces the lamp. The probes and the reflections skip 1 cm too, after a step of 0.5 and 1.5 cm along the normal. That belongs to #3144 and is not changed here.

## Game views

The [sampling study](../2026-12-28-probe-sampling/README.md) provides the masks. The shelf at night gives GI 0.00437 and 0.00399 against PT 0.00333 and 0.00334. The wall under the wheel gives 0.00655 and 0.00672 against 0.00492 and 0.00496. The upper board is slightly brighter and the lower board darker than PT in both samples. The geometry, material, illumination and camera framing differ between views. These regions establish brightness differences. None isolates transport through a sealed wall.

## Splitting the shelf and the wheel (#3366)

[Issue #3366](https://github.com/kaifaty/GothicAI/issues/3366), first step on the saved frames of leak-game-gi and leak-game-pt, no new launches. These are variant A on 3f722ce28 with the shadow ray of PT before #3209. Variant C and the corrected PT were not kept as frames. Their mask errors are close ([motion.md](motion.md#matched-pt-after-the-shadow-ray-correction)), so the split is expected to hold for them, but it was not measured. Run `python split.py > split.csv` with the [reader](split.py) next to the two captures. All regions are in [split.csv](split.csv).

**Part of the shelf excess is not light.** Movable objects are not in the ray scene, so PT shows bare wall where the frame has a flask and a bowl. These 8 % of the mask give 33 and 41 % of its excess in the two samples. A strip of wall above the top board, 5 % of the mask, gives another 12 and 15 %. Do not use the whole shelf mask as a measure of GI. PT also lacks the chest and the saw of the night view and the small chest beside the bed in leak-sun-day.

**The rest is a real difference on static walls, and it follows occlusion.** Open wall is close to PT or darker. Wall behind the boards or the wheel is brighter.

| Region | Error of indirect Y, two samples | Excess against direct + PT |
|---|---:|---:|
| Shelf, wall in the open bay | +12.9 / +3.8 % | +9.6 / +2.8 % |
| Shelf, lower left | +3.1 / −6.9 % | +2.1 / −4.6 % |
| Shelf, lower right | +91.0 / +77.2 % | +68.5 / +58.7 % |
| Shelf, second bay | +54.4 / +45.6 % | +52.0 / +43.6 % |
| Wall above the top board | +204.8 / +180.2 % | +191.1 / +168.6 % |
| Wheel, open wall | −9.5 / −7.5 % | −4.7 / −3.6 % |
| Wheel, wall beside it | −7.6 / −10.5 % | −3.2 / −4.5 % |
| Wheel, detail of the issue | +33.1 / +35.5 % | +14.6 / +15.8 % |
| Wheel, wall inside the rim | +80.1 / +78.5 % | +36.1 / +35.9 % |

The last column divides the excess by the local lamps' direct target plus indirect PT. It has no sunlight, exposure or tone mapping in it, so it is not a change of the displayed picture.

**The spread between the shelf samples is one factor, not noise of the spot.** Over 10 s the whole ambient target of the night view fell to 0.925 and the direct one to 0.978. The middle 80 % of the 12×12 cells lie within 0.887–0.956. In the day views the ratio is 1.010 and 1.005. The lamps' flicker or a history that is still settling could do this. The frames do not tell which.

**Hypothesis, not tested.** Near the camera the probes stand 25 cm apart, and a pixel blends the probes on its side of the surface without asking whether a board or a rim stands between them. The visibility test of C removes solid planes and leaves both errors, which fits thin and interrupted occluders. The same pattern could come from the probes' own light, the bounce or contact AO. To separate them, compare on the wall regions above, without the objects: one reflection against all, the lamps without the sky, C without its planes, without AO and at full resolution on the same probes, and a 12.5 cm grid.
