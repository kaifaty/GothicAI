# Stepping 1a TAA camera-movement (3.11.2026)

Stepping 1? [research TAA](README.md#how-to-do-it---stepping)stage 1 [schedule](../../../docs/graphics-plan.md). View is taken by the user on clips "CMAA2 | TAA". There's no view in this report.

## Work completed

- **Flag.** TAA switched on by default and replaced CMAA2. `-taa 0`  `[INTERNAL] taa=0` turns it off, `JIVAT_TAA=0|1` is more important than both. In the log one line `render: taa = 0|1`, when changing the value. Without TAA, the render goes the same way: there is no displacement, the resolution pass does not start, CMAA2 works as before. Tracing path (`toggle pathtrace`) TAA it does not touch: there is no displacement, no history.
- **Displacement** (`common/graphics/taa.*`). Holton (2, 3) with 1, 8 phase, in internal resolution pixels, within ±0,5 px.  `J` Matrix Shifts Clip Coordinates, `J*proj` Gets Only Main Frame Projection:
  - `Renderer::proj`, `viewProj`, `viewProjLwc` — cut-off, SSAO;
  - `SceneGlobals` — `viewProject`, `viewProjectInv`, `viewProjectLwcInv`, `project`, `projectInv`. They are read by G buffer, HiZ, lighting, sky, sun, fog, blood, water reflections and VSM screen projection.
  
  Shadows (`Camera::viewShadow*`), VSM/RTSM, UI and inventory (its `SceneGlobals`) do not shift. The orientation of the particles (`pfxLeft/Top/Depth`) is taken without displacement. The cut-off is built on the same offset matrix, on which the frame is drawn, so the object at the edge of the frame is not lost.
- **The past camera.** Stored without bias: `proj`, `viewLwc` (turn only) and position. Reprojection is considered to be a single matrix in double and coordinates from the camera:

  `J·P_prev·V_prev,lwc · T(o_cur − o_prev) · (J·P_cur·V_cur,lwc)⁻¹`.

  Large world coordinates are not included in it, so the accuracy does not depend on the place in the world. For a fixed camera, the matrix is single, the story does not shift.
- **Resolution** (`shader/antialiasing/taa_resolve.frag`, `Renderer::drawTaa`). The passage goes in linear HDR after a translucent and underwater passage, to the bloom and tonnupping, in internal resolution. The previous version is MetalFX Spatial or Lanczos.
  - The vector is taken at the nearest pixel depth window 3×3.
  - History is read by Catmull-Rom (5 bilinear samples).
  - History is cut in variance in YCoCg (γ = 1, inside min-max neighborhood).
  - Weight - in reverse brightness, the proportion of a new frame 0,1.
  - Story behind the screen and NaN replaced by current frame.
  
  History is two RGBA16F turn-on. Resolve only writes history. CMAA2  TAA does not start.
- **Sharpness after the resolute** (`shader/antialiasing/taa_sharpen.frag`, `Renderer::drawTaaSharpen`, marker `TAA-sharpen`). RCAS from AMD FidelityFX FSR 1 (MIT license), no noise suppression. The passage is in linear HDR through the Reinhard reversible through the maximum channel. Negative petal is limited to the minimum and maximum of the cross 3×3, so there are no halos on the contrasting edges of the halos. Sharp reads history and writes in R11G11B10, which then swaps places with the `sceneLinear`; the story itself remains without sharpness, otherwise sharpness would accumulate from frame to frame. The force is `[INTERNAL] taaSharpness` (0…1, by default 0,75), for the test benchs it overlaps `JIVAT_TAA_SHARPNESS`.
- **Shifting the mips** texture of materials: −0,5 at TAA, only the main type. Field `mipBias`/`mipGradScale` in `SceneGlobals`, in a shader `main.frag` - offset y `texture()` and gradient multiplier `textureGrad()`. In shadow species and VSM, it is 0. Without TAA it is 0 and the sample is the same. For the test benchs — `JIVAT_TAA_MIP_BIAS`. Other values were not overstated: −0,5 is taken from the study, sharpness reaches the threshold RCAS.
- **Pictures don't throw off history.** `shot` and each `rec` frame goes through `Renderer::screenshoot()` into an internal-size picture. With `vidResIndex>0`, its internal size is even smaller, and `draw()` recreated buffers and history with them. On Mac (test bench puts `vidResIndex=2`) because of this, the TAA clips flickered with a period of displacement. Now, with TAA, the picture is drawn in the current internal resolution and toned directly into the picture. Without TAA, the way is the same.
- **Resetting history:**
  - frame-size (`resetViewport`);
  - world-changing and loading (`onWorldChanged`, `Camera::load`);
  - A picture without (world video);
  - `Camera::reset`:  Marvin teleport, death, loading;
  - changing the camera mode that resets it: entry into the dialogue and the cutscene;
  - switch-over (`DialogMenu::dialogCamera`);
  - `cam cut` in the test bench: cut at the next camera arrangement;
  - jumping more than 5 m or turning more than 30° per frame.
  
  All the slices go through the counter `Camera::markCut()`/`cuts()`.
- **Test** `gothic-taa-test` (`Jivat/tests/taa_test.cpp`, only CPU):
  - 8 phase-free, all in ±0,5 px;  −0,055 / 0,000 px mean (Halton has 2 at 8 points not zero);
  - fixed camera in four locations to (−250 000, −8 000, 310 000) cm gives 0,000000 px on the 9×9×4 grid and all phases;
  - moving camera (35 cm shift and 2,7°): 124 dot, 0,001 px error vs. accurate projection;
  - rule of jump: 4,9 m - no, 5,1 m - yes; 29° — no, 31° - yes, in yaw and pitching.
- **Stand clips** `scripts/bench/taa-clips.bench`,  7 s `rec` per video, in 1920×1080:
  - `taa-market` — the market by day, the hero goes `walkto` with `cam follow`;
  - `taa-forest` —  `NW_FOREST_PATH_16` forest road, camera standing; dark, foliage barely visible;
  - `taa-roofs-turn` — the camera stands at the market and slowly turns for the departing hero, in the frame of the roof;
  - `taa-flicker` — camera stands during the day on the road from the city to the farms (`NW_FARM1_PATH_CITY_13`): a tree in the wind, a fence and tall grass against the sky;
  - `taa-harbour-night` — midnight in the angle of fishermen, angle from `harbour-motion-night.bench`: in the frame two burning braziers out of three.

  Measurement – `metrics.py` next to the report, according to the script of the presenter: the average module of the brightness gradient of frames 15 and further, the difference of neighboring frames. V `bench.sh` added `BENCH_VID_RES`:  `BENCH_VID_RES=0` and 960×540 Mac captures 1920×1080 in full resolution.

## Sharp: Measured by clips

The first circle (800×600, Ryzen, no sharpness) gave `sharp(TAA)/sharp(CMAA2)` 0,69–0,80 at the threshold 0,9.

Second round, on Mac, Metal, 1920×1080, `BENCH_VID_RES=0`. CMAA2 — `/Users/kaifat/.codex/worktrees/claude-taa-1a/gothic/.bench/taa-clips-20261104-031929`. Selection of the force RCAS at displacement of the mips −0,5 (`sharp` TAA/CMAA2):

| clip | 0,5 | 0,65 | **0,75** | 1,0 |
|---|---|---|---|---|
| market | 0,82 | 0,88 | **0,93** | 1,20 |
| forest | 0,84 | 0,93 | **1,01** | 1,39 |
| roofs-turn | 0,88 | 0,94 | **0,99** | 1,24 |
| flicker | 0,89 | 0,97 | **1,05** | 1,37 |
| harbour-night | 0,90 | 0,97 | **1,05** | 1,36 |

By default, 0,75 is the smallest of the tested forces at which all clips are ≥ 0,9. At 1,0, the difference in neighboring frames in TAA grows to the level of CMAA2 and above: sharpness raises the flicker of the displacement. On the frames at 0,75 at the edge of the tower and the crown against the background of the sky halos are not visible.

**Twinkle** at 0,75 (fixed camera, difference of adjacent frames, CMAA2 → TAA):
- `taa-flicker`: 0,35 → 0,26 (−26 %);
- `taa-harbour-night`: 0,23 → 0,17 (−26 %);
- `taa-forest`: 0,04 → 0,04 (clap and almost motionless).

Most of the difference in `taa-flicker` is from moving NPC and animals, and it is the same in both modes. The edges of this average are not fully visible.

Clips for viewing, Mac, 1920×1080:
- **TAA**, force 0,75 (in the log `render: taa = 1, sharpness = 0.75, mip bias = -0.5`): `/Users/kaifat/.codex/worktrees/claude-taa-1a/gothic/.bench/taa-clips-20261104-032931/`
- **CMAA2** (`render: taa = 0`): `/Users/kaifat/.codex/worktrees/claude-taa-1a/gothic/.bench/taa-clips-20261104-031929/`

In both folders `taa-market.mp4`, `taa-forest.mp4`, `taa-roofs-turn.mp4`, `taa-flicker.mp4`, `taa-harbour-night.mp4`, 16 frame sheets - in `sheets/`.  Ryzen in 1920×1080 (4 November) failed to run. Assembling on the `531ad304e` commite was completed (GCC, 154 c)  902 was waiting for the window in the `gq` queue and came out with the code 75, "Ryzen is busy".

## Cost

**Passage of sharpness, Mac**, M1 Pro, Metal, 3456×1918, `perf.sh shot`, subtract `JIVAT_GPU_SKIP=TAA-sharpen`:
- TAA — GPU 26,09 ms, p95 29,78 (`perf-20261104T003722Z-63193`);
- no field pass - 25,48 ms, p95 29,19 (`perf-20261104T003952Z-65365`).

Price of sharpness - about 0,6 ms GPU. The repetition of the same pair through 5 minutes gave 32,0 and 36,9 ms: on Mac, then there were measurements of another session, the spread is greater than the price itself.  0,6 ms number - estimate for one net pair.

Next – **first-round**, without sharpness and displacement of the MIPs.

**Ryzen**, RTX 3080, Vulkan, window 1728×1117: `BENCH_HOST=ryzen PERF_ENV=JIVAT_TAA=1|0 scripts/perf.sh market forest interior`, commit `ef4a3cd8e`.

 Vulkan `perf.sh` does not take GPU: `GPU mean` — `n/a`, counted by 0 frames. So below the frame time. The Ryzen frame in GPU does not rest ([performance.md](../../../docs/performance.md)), and the difference is the upper limit of the price, not its measurement.

| Place | Frame mean, ms: TAA / CMAA2 | p95, ms: TAA / CMAA2 | FPS: TAA / CMAA2 |
|---|---|---|---|
| market | 12,70 / 12,54 | 13,65 / 13,44 | 78,7 / 79,8 |
| forest | 12,12 / 12,01 | 12,97 / 12,87 | 82,5 / 83,3 |
| interior | 12,37 / 12,28 | 13,35 / 13,47 | 80,8 / 81,4 |

Launches: TAA — `/Users/kaifat/.codex/worktrees/claude-taa-1a/gothic/.bench/perf-20261103T210957Z-22176`, CMAA2 — `/Users/kaifat/.codex/worktrees/claude-taa-1a/gothic/.bench/perf-20261103T211746Z-37877`. All three places have `render: taa = 1` and `= 0`, respectively.

**Mac**, M1 Pro, Metal, 3456×1918, full resolution, `scripts/perf.sh shot` in the background (`TEMPEST_BACKGROUND=1`). There's a GPU time here. Runs in a row:

| Variant | GPU mean, ms | GPU p95, ms | Running |
|---|---|---|---|
| TAA | 26,08 | 28,67 | `perf-20261103T212600Z-57514` |
| TAA, pass (`JIVAT_GPU_SKIP=TAA`) | 24,47 | 28,35 | `perf-20261103T212754Z-59515` |
| CMAA2 (`JIVAT_TAA=0`) | 24,64 | 27,84 | `perf-20261103T212939Z-61931` |

The price of passing the resol by subtraction is about 1,6 ms GPU. Against CMAA2 frame more expensive 1,4 ms. Noise between runs on Mac of the same order: two runs of CMAA2 gave 23,11 and 24,64 ms (`perf-20261103T212324Z-53705`), first run of TAA — 29,28 ms (`perf-20261103T203335Z-48784`, immediately after assembly). Therefore, the number of 1,4–1,6 ms is an estimate, not a measurement with repetitions.

## First-circle clips

Outdated: 800×600 and no sharpness. Clips of the second circle - in the section about sharpness above. `scripts/bench/taa-clips.bench`  Ryzen, Vulkan, 800×600 window, 7. Both runs gave the code 0, according to the 4 clip.

- **TAA** (`JIVAT_TAA=1`, log `render: taa = 1`): `/Users/kaifat/.codex/worktrees/claude-taa-1a/gothic/.bench/taa-clips-20261104-000952/`
  - `taa-market.mp4`, `taa-forest.mp4`, `taa-roofs-turn.mp4`, `taa-harbour-night.mp4`
- **CMAA2** (`JIVAT_TAA=0`, log `render: taa = 0`, `aa = 1`): `/Users/kaifat/.codex/worktrees/claude-taa-1a/gothic/.bench/taa-clips-20261104-001205/`
  - same four files

Lists on 16 frames - in `sheets/` next to clips. The first run of CMAA2 (`taa-clips-20261103-233340`) was shot on the old version of the test bench: with the `cadence normal` string (1 code, time measurement is not needed) and with a turn from under the canopy. It's not a good comparison.

## Mac

The game and shaders are assembled on Mac (`scripts/build-engine.sh`, build `build-perf`). `perf-shot`  TAA (`TEMPEST_BACKGROUND=1 BENCH_HOST=local`) has passed twice. These are 4 angles, frames `market-a`, `market-b`, `forest`, `interior`, code 0. In the `render: taa = 1` log, there are no Metal errors. Numbers in the table above.

## Limitations

- **The trail behind NPC and everything that moves itself** (people, animals, cloth, foliage in the wind, water). The vector is counted only by camera, the story is held back only by pruning in the vicinity. chinite 1b: vectors of movement of objects.
- **Semi-transparent** (fire, smoke, particles, water, go) into the resolute without a mask. It has no depth, so the vector is taken from the background behind it. chinite 1c: reactivity mask.
- **Sharpness** — RCAS with one force on the whole frame, without adapting to the movement. MetalFX Temporal his TAAU — 1s.
- **Shifting the mips** −0,5 it is also under reduced resolution. Sub-apscaling displacement (log2 share of the) permit 1s.
- **HiZ-cut-off** the on-screen rectangle of the object without displacement, the divergence 0,5 px.  HiZ pyramid is rough, it does not affect visibility.
