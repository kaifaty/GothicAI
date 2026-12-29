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

## Game views

The [sampling study](../2026-12-28-probe-sampling/README.md) provides the masks. The shelf at night gives GI 0.00437 and 0.00399 against PT 0.00333 and 0.00334. The wall under the wheel gives 0.00655 and 0.00672 against 0.00492 and 0.00496. The upper board is slightly brighter and the lower board darker than PT in both samples. The geometry, material, illumination and camera framing differ between views. These regions establish brightness differences. None isolates transport through a sealed wall.
