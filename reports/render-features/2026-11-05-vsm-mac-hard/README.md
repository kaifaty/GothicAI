# Hard shadows of lamps on Mac (5.11.2026)

 2026-11-05 user decision: "Hard shadows on the Mac". Continues [step 2](../2026-11-04-lamp-pcss/README.md) [schedule](../../../docs/graphics-plan.md):
- soft PCSS lamps is on M1 Pro ≈11 ms in the interior, and it did not become cheaper with the same look ([move 1](../2026-11-04-lamp-pcss/step-2c.md), [move 2](../2026-11-04-lamp-pcss/step-2d-why.md));
- the MetalFX temporary scale didn't pay for it ([1d 1](../2026-11-05-upscale/step-1g-0.md)).

## Goal

On Mac, the shadows of the VSM lamps are rigid by default, in one sample.  Unreal Engine is produced at zero rays SMRT ([how others do](../2026-11-04-lamp-pcss/README.md#how-other-projects-handle-this)). VSM  Mac is still off by default. It will be enabled by a separate small PR when the user takes a view of the clips. On 2026-11-12, it remains off on fresh `main` VSM on Mac more expensive than `-vsm 0` on 7–12 ms GPU, and the shadows of the nearby lamps don't change that ([section](#shadows-of-near-lamps)).

## Outcome

- **The setup is done.** `[INTERNAL] vsmLampSoft`: `0`  Metal, `1` on the remaining backends. There is `JIVAT_VSM_LAMP_SOFT=0|1` for the test benchs, it is the main one ini.  `1`, Vulkan and `-vsm 0` are the same frame.
- **The hard filter itself is cheap.** In the interior, lighting lamps with it costs ≈0,2–0,4 ms in excess of lamps without shadows. Soft PCSS more expensive on 5,0 ms on encoder lighting and on 4,5 ms on `GPU mean`. On the market, a hard filter saves 1,7 ms, in the forest and night harbor - nothing: there are few lamps there.
- **The fences don't pass at night. The reason is VSM itself, not the lamp filter.**
  -  VSM with hard shadows is more "expensive in" the 0,2 ms market and 0,3 ms in the forest: VSM pages replace the cascades.
  - At night, more expensive on 4,8 ms in the interior (3 threshold) and on 3,5 ms in the harbor (threshold 2).
  - At night, `-vsm 0` does not paint the shadow of the sun at all: cascades are skipped when the sun is below the horizon. VSM at night, he pays for pages, their rendering and the epipolar fog. Marking up fog pages doesn't check that the sun is under the horizon. At night, she gives most of the page records in the harbor, and in the interior, from a third to two-thirds. Another ≈1 ms is the passage of the sun: it restores the normal depth until early release.
  - In the section Why is it "more expensive at night". It wasn't a cure for picking.
- **Decision on the user or the leader** — options at the end of the report.

## Work completed

- **Shayder** `shader/lighting/light.frag`. With a `-DVSM_LAMP_HARD` `omniShadow` for each pixel, the lamp takes one sample of `textureGather` of its edge with a bilinear weight of four texels: `omniGatherFace(u, hf, …)`. This is the same logic as `faint` and the measurement mode `JIVAT_VSM_LAMP=hard`. The rest of the PCSS code is not compiled in this version.
- **Options** `light_vsm_hard.frag` and `light_vsm_hard_orm.frag` (`shader/CMakeLists.txt`). The `Shaders::lightsVsmHard` pipeline is a game shader, not a measurement shader: there are no meters and push constants in it.
- **Choice** (`Renderer::setupSettings`):
  - VSM switch on and set the measurement switch → `light_vsm_probe` as before;
  -  VSM is also included and `vsmLampSoft=0` → `light_vsm_hard`;
  - otherwise → `light_vsm`.

  The bindings and push constants of the rigid version are the same as that of the `light_vsm`.
- **Silence** — `Gothic::Gothic`: `defaults` `[INTERNAL] vsmLampSoft` = 0 bottom `__APPLE__` (always there Metal), 1 otherwise. `JIVAT_VSM_LAMP_SOFT` it is read in `setupSettings`, it is the most important ini.
- **Log.** When VSM is turned on, one line is `vsm: lamp shadows = hard (one gather) by [INTERNAL] vsmLampSoft` or `soft (pcss) by JIVAT_VSM_LAMP_SOFT`.
- **Measuring modes** `JIVAT_VSM_LAMP*`  `JIVAT_VSM_STATS` takes `light_vsm_probe` as before. Its filter is PCSS, if not given `JIVAT_VSM_LAMP=hard`, whichever `vsmLampSoft`.
- ** `-vsm` 's silence on Metal (0)**, soft PCSS, sun filter, page passages, TAA and upscale switch unaffected.

## The old shot is where he should stay

- **SPIR-V.** `light_vsm`, `light_vsm_orm`, `light_vsm_probe`  `light_vsm_probe_orm` branches coincide with main bytes per byte without debugging information (`spirv-opt --strip-debug --strip-nonsemantic`). It does not match: `-g` puts line numbers and source text in the module. The CPU path at `vsmLampSoft=1` is the same: the `lightsVsm` pipeline, the same bindings and push constants. Therefore, on Vulkan, where `1` is silent, the frame is the same.  Ryzen was not raced: Brief does not require it.
- **Immovable footage on Mac.** `scripts/bench/vsm-clips.bench`, window 960×540, `BENCH_VID_RES=1`, assembly `build-perf`:
  - main (`9b3c8d1f`) with `-vsm 1` branch-side `JIVAT_VSM_LAMP_SOFT=1`;
  - main with `-vsm 0` branch-side `-vsm 0`.

  The test bench on the loaded Mac is not deterministic: two runs of one branch binary also diverge. So, in the table next to the noise "the same binary twice". Numbers – different pixels and the greatest difference, 8 bit:

| Frame | main −vsm 1 ↔ branch, soft | the silk is soft and the silk is (soft) | main −vsm 0 ↔ branch −vsm 0 |
|---|---|---|---|
| interior-1 | 0 | 0 | 0 |
| interior-2 | 0 | 0 | 53 (2) |
| interior-3 | 2 (2) | 1 (1) | 6 (4) |
| interior-4 | 0 | 0 | 0 |
| harbour-night-1 | 402 (2) | 303 (2) | 505 (2) |
| harbour-night-2 | 2 (1) | 1 (1) | 0 |
| harbour-night-3 | 91 (9) | 35 (1) | 62 (9) |
| harbour-night-4 | 110 (7) | 65 (4) | 102 (6) |

- **Conclusion.** Differences with main of the same order as the noise of a single binary: up to 0,04 % of the frame, in places of flame and harbor water. The interior, where almost all the light from the lamps, coincides to 0–2 pixels.
- **There's no coincidence.** Deterministic test bench mode makes another session (`codex/det-shots`). Full Table – `identity.txt` on Storage.

## Cost

M1 Pro, `scripts/perf.sh` with `BENCH_HOST=local`, assembly of `build-perf` branch:
- default window: drawable 3456×1918 by default `metadata.json`;
- `PERF_VID_RES=1` — 75 %, playerlike;
- TAA default, `JIVAT_GPU_PASSES=1`.

Options:
- "Current" — `-vsm 0`;
- hard-line — `-vsm 1`;
- soft - `-vsm 1` and `JIVAT_VSM_LAMP_SOFT=1`.

Clean runs went fine off, hard, soft, soft, hard, off, and then the third round of hard and off. The third circle was removed after editing the magazine: the filter line is now printed only when VSM is turned on, the render is the same.

**How the runs were selected.** Mac  3–4 shared other sessions with their test benchs, average load — 86–650.
- Before the run, we wait for 20 with no other game. During the run time in 2 with a look `pgrep -x Gothic2Notr`.
- The place where the two games met does not count: it was repeated to the clean.
- In the test series came out clean 33 places from the 41 launch.
- The first two episodes are completely discarded. There, after checking `perf.sh`, 15 was preparing the base, and other people's games had time to start. In the test series, the base is set in advance (`JIVAT_BASE`), and the check is right before the launch.

Lighting, pages and cascades – average per frame of encoder intervals Metal ([`vsm_passes.py`](vsm_passes.py)):
- **lightning** —  `DirectSunLight(-VSM) | AmbientLight | Point lights | Sky` encoder: Sun, background, lamps and sky in one encoder;
- **page** — compute- `Fog-epipolar | VSM-pages | VSM-pages-epipolar | VSM-pages-alloc | VSM-visibility` encoder plus `VSM-rendering`;
- **cascade** — `ShadowMap #0`, `#1`.

The render encoder interval includes waiting, so the strings do not add up to each other. Numbers - MS per frame, average runs: three for "off" and hard, two for soft. In brackets - `GPU mean` of each run.

| Place | Variant | GPU mean | lightning | page VSM | sun-cascade |
|---|---|---:|---:|---:|---:|
| market | VSM out | 26,1 (25,2 / 26,6 / 26,5) | 1,75 | — | 2,99 |
| | hard-line | 26,4 (27,2 / 25,7 / 26,2) | 3,55 | 5,05 | — |
| | soft | 28,2 (28,3 / 28,1) | 5,26 | 4,85 | — |
| forest | VSM out | 27,5 (26,6 / 27,1 / 28,8) | 1,23 | — | 3,97 |
| | hard-line | 27,8 (28,7 / 28,0 / 26,8) | 2,46 | 5,42 | — |
| | soft | 27,1 (26,8 / 27,5) | 2,38 | 5,21 | — |
| interior | VSM out | 20,0 (18,4 / 20,5 / 21,0) | 2,15 | — | — |
| | hard-line | 24,8 (25,1 / 25,4 / 23,7) | 3,37 | 3,78 | — |
| | soft | 29,3 (29,4 / 29,2) | 8,42 | 3,67 | — |
| harbour-night | VSM out | 21,7 (20,8 / 22,8 / 21,5) | 1,36 | — | — |
| | hard-line | 25,3 (25,4 / 24,6 / 25,8) | 1,70 | 4,25 | — |
| | soft | 23,3 (23,5 / 23,1) | 1,69 | 3,94 | — |

- **Noise `GPU mean`** between runs of one option - up to 2,5 ms ("off" in the interior: 18,4 and 21,0; in the forest: 26,6 and 28,8).
- **Where soft is cheaper than hard** — harbour. The lighting encoder there is the same, and more expensive for rigid all the passes at once, by ≈10 %: TAA, reflections, pages. It's the state of the machine, not the filter.
- **`[INTERNAL] vsmLampSoft=1` work.** One run of the interior with ini instead of variable: 9,21 ms lighting, as in soft, and `soft (pcss) by [INTERNAL] vsmLampSoft` string in the magazine.
- **Time frame (CPU)** here is not the price: on Mac, loaded with other people's assemblies and test benchs, it jumps to 5–10 ms.

### Fences

| Place | hard-off, `GPU mean` | Threshold | |
|---|---:|---:|---|
| market | +0,2 | 2 | pass |
| forest | +0,3 | 2 | pass |
| interior | +4,8 | 3 | fails |
| harbour-night | +3,5 | 2 | fails |

Hard more expensive "off" in all three pairs of runs: in the interior at 2,7–6,7 ms, in the harbor at 1,8–4,6 ms. So it's not noise, although one pair at each place the threshold has formally passed.

### Why is it more expensive at night

**On encoders**, interior (hard - off):
-  +1,2 ms;
  - the sun is VSM ≈+0,9: without the passage of the sun (`JIVAT_GPU_SKIP=DirectSunLight-VSM`) worth 2,18 opportunistic 3,37on `-vsm 0` sunless 1,81 against 2,15;
  - lamps with one sample — ≈+0,3;
- page-marking ≈+2,1;
- rendering of ≈+1,7 (pages together with the line above - "column pages VSM", 3,8);
- epipolar fog VSM in the compute encoder `Irradiance` ≈+0,3.

The sum ≈5,3 ms versus +4,8 measured by `GPU mean`: encoder intervals partially go to GPU simultaneously.

In the harbor:
-  +0,4 lighting (the sun ≈+0,45, lamps ≈0);
- marking +1,4;
- rendering +2,9: tops of 1,8 ms, pages of sun in open frame more.

**Passages bypasses** (`JIVAT_GPU_SKIP`, one-way; difference from the average of three hard runs `GPU mean`). This is coarser than encoders: run noise to 2 ms. Runs "off" with the passage of the sun and lamps came out more expensive than the "off", so the table does not go.

| Missed | interior | harbour-night |
|---|---:|---:|
| `VSM-rendering` (rendering) | −3,6 | −5,2 |
| `DirectSunLight-VSM` (sunscreen) | −0,8 | −1,0 |
| epipolar fog VSM (`Fog-epipolar`, `VSM-pages-epipolar`, `VSM-epipolar-fog`, `VSM-trace`) | −0,3 | −4,3 |
| `Point lights` (lamp-lamp) | −2,1 | −1,0 |

**Pages of the sun at night.**  `JIVAT_VSM_STATS=1` counters (by type page list records, sun/lamps):
- interior — 11–19 / 9–28;
- harbor — 13–60 / 8–13; species — 16 / 99;
- day-time — 86–111 / 22–30.

**Reason** — coded:
- **Cascades don't draw at night.** `Renderer::drawShadowMap` and truncated pyramids of cascades let the sun pass when `mainLight().dir().y ≤ Camera::minShadowY`; nightly y < 0.
- ** VSM does not have such a frame-level check** (`Renderer::drawVsm`). The layout, layout and rendering of pages always go.
- **The pixel markings of the sun are empty at night.** `vsm_mark_pages.comp`  `planetOcclusion`: the ray to the sun under the horizon rests on the planet.
- **Fog markings** (`vsm_fog_mark_pages.comp`,  `VSM-pages-epipolar`): The sun below the horizon does not check. Nighttime sun meter recordings can only come from her, and `VSM-rendering` draws them. This is where the epipolar fog itself lies VSM. From here −4,3 ms from his pass in the open harbor.
- **Sun Passage** `direct_light.frag -DVIRTUAL_SHADOW` it goes `planetOcclusion` to the filter 4×4. But before that, it restores the geometric normal for each pixel at four adjacent depths (`depthNormal`). Hence ≈1,2 ms vs. 0,3 ms pass with cascades.

At night, this work does not give anything: there is no direct light of the sun under the horizon, the moon shines only in the background (`Sky::ambient`).

## What to look at with your eye

- **Edges of lamp shadows at the valve and in the distance.**
  - Hard shadow everywhere sharp, one texel of the edge, with a bilinear edge. Soft grows from the valve: at the foot of the table is sharp, blurred in the distance.
  - This is most clearly seen at the harbour brazier (`source_cm` 50). Hard shadow paints a clear grille of the rack on the wall behind the hero and a square on the pavement. Soft smears them almost to the spot (`crops/harbour-brazier.png`).
- **Shadows of the hero on the walls by candlelight** — interior, `interior-3`. The hard shadow of the hero on the far wall and beam - a clear dark silhouette. The soft one is wide and lighter: the wall is much further from the candle than the hero, and the penumbra grows as if it were a shadow w = S·(d₂ − d₁)/d₁ (`crops/interior-3-wall.png`, `interior-3-floor.png`).
- **Grain and flicker.** The pattern of samples in the hard shadow is not, so in motion it does not boil. The steps of the texels on the edges are also a subject of view: in the stop frame 75 % I do not see them.
- **Shadows of the Sun by Day: VSM vs Cascades.** `market-day-a/b`, the pair "VSM off | hard". With VSM, the sun's shadow is darker and more accurate: under the canopy on the left, under the counter, from the pole. This is a kind of VSM in general, not a lamp filter: the sun filter has not changed.

## Clips and footage

On the storage - `/Volumes/shared/gothic-ai/vsm-mac-hard/` (`/mnt/shared/…` on the Linux).

**User-friendly glues** — in `review/`:
- `off-vs-hard-{harbour-brazier,walk-brazier,interior-pan}.mp4` — "VSM  | out hard shadow lamps";
- `hard-vs-soft-{harbour-brazier,walk-brazier,interior-pan}.mp4` — "hard | soft";
- `off-vs-hard-<кадр>.png` and `hard-vs-soft-<кадр>.png` - frames `interior-1..4`, `harbour-night-1..4`, `market-day-a/b`;
- `crops/` — twice as large as VSM cuts: | cuts out hard | soft.

**How taken off.**
-  960×540, `BENCH_VID_RES=1` window: internal resolution 75 %, TAA.
- The test bench captures a frame of the internal resolution of 1440×810 - after TAA, to MetalFX Spatial (`Renderer::screenshoot` draws in the size target `zbuffer`). Therefore, each half of the gluing is stretched to 1920×1080 by Lantzos, the result is 3840×1080.
- Lanzosh - spare way engine without MetalFX, sharpness Spatial he does not repeat. Both halves are stretched equally, so the comparison is fair.

**Runs** — in `clips/`:
- `main-vsm1`, `main-vsm0` — binary main;
- `mine-soft`, `mine-soft2`, `mine-hard2`, `mine-off` — branch;
- `mine-hard` — first-run. During `interior-pan`, someone else's game was nearby, and Metal lost the device: `Impacting Interactivity` in the game `Fog-epipolar`.  `mine-hard2` repeat passed, glued from it.

**Measurements** — in `perf/`:
- folder `perf-*`;
-  `runs.txt` pointer: series, variant, location, folder, whether clean;
- `logs/` — run logs with intersection markers.

Launch scenarios (`guarded.sh`, `perf-series*.sh`, `clips.sh`, `overlap.py`) and SPIR-V (`sprv_check.py`) reconciliation lie at the root of the folder.

## Limitations

- **Mac splitting up other sessions.** Noise `GPU mean` - up to 2,5 ms, the difference between hard and soft in the forest and the harbor - within its limits. Discussion of the passages - one run each.
- **The tapes are not MetalFX Spatial**, a Lanzos from 75 % (section above).
- **Hard filter does not take into account the size of the flame.** In roasters (50 cm) this is the main difference from soft: the shadows of its own rack are visible, which the wide penumbra hid.
- **Ryzen raced.** Vulkan the same is true for `1` and the same SPIR-V.

## What to decide next

This is not my decision - the options for the host and the user.

1. **Do not count the sun VSM when it is below the horizon**, how the cascades do it. Primary `dir().y ≤ minShadowY`:
   - not mark the pages of the sun for fog;
   - fog-free VSM;
   - passway sunshine `depthNormal`.

   Expected at night, ≈1 ms of sun pass and the proportion of pages and fog that falls on the sun: according to meters, this is from a third of records in the interior to most of the harbour. The view at night doesn't change.

   It's a small step of the engine, meaning - like a cascade, but it touches the filter of the sun and the passages of the pages, and this brief to touch forbidden. You need to freeze, after it the fence of the night should be measured.
2. **Accept the night price** (+3…6 ms GPU) and enable VSM on Mac by the appearance of clips.
3. **Leave VSM on Mac off**, until the pages fall in price ( [step 2b](../2026-11-04-vsm-cache/step-2b.md) static cache awaits a dense remaster static).

## Checks

- `~/.codex/checks/gothic/mac-contract.sh "$PWD" gothic-taa-test gothic-vob-layer-test`: `taa` 11315  `vob_layer` 1609 statements – passed. Then `cmake --build Jivat/build --target Gothic2Notr` -- assembled.
- `python3 scripts/check.py plan` — Python-tests not selected.
- SPIR-V without debugging information coincides with main - section above.

## The sun below the horizon

> **Research, engine editing is not poured out of it.** Prices she did not give, and immediately under the threshold of `Camera::minShadowY` appeared a blue haze of fog, that is, a jump in brightness around 21:35 game time. Branch – `42c4e781` of the local branch `worktree-agent-a89dcac76c10a8685`. The conclusion of the section "night surcharge gives the drawing of pages of lamps" the following measurement was not confirmed: lamps account for ≈1 ms, the rest is the entire chain of lamps VSM (["Shadows of near lamps"](#shadows-of-near-lamps)).

 1 step from "What to decide next": VSM doesn't work in the sun when it's under the horizon like cascades. branch main `a5af869b`.

### Outcome

- **Rule one on the cascades and VSM.** Function `sunCastsShadow` in `renderer.cpp`: `mainLight().dir().y > Camera::minShadowY` (−0,025). It is taken by the pyramids of the cascades, `drawShadowMap` and all the places of VSM below.
- **The sun has no work at night VSM.** No pages, no epic polar path of fog, no map of shadows of the sun. Sun Page Records in All Night Views – 0, in main — 7–61.
- **Night and day view the same.** In the harbor and the day of difference with main - within the noise. In the interior there is a systematic difference: 200–530 pixels (up to 0,05 % of the frame), of which 90 % - on the 1 level of the frame 255.
- **Twilight over the threshold - as in main**: the same shadows of the sun, the same counters, the same differences within the noise.
- **Right under the threshold, the fog is now like `-vsm 0`.** This is ≈13 of playing minutes after sunset (up to ≈21:48) and the same before dawn (from ≈4:17), about a minute of present time. There was a blue haze that came from VSM in main no. This is the rule "of fog like cascades". You need a decision by the host or user below.
- **Prices were unchanged at night.** `GPU mean` interior: 25,6 ms vs. 25,7 y main. In the harbor - 26,0 vs 25,6. The spread of runs of one option - up to 2,7 ms.
  - Without the sun, the frame did not shorten. On the lines of encoders, it went to GPU at the same time as drawing pages of lamps.
  - Night VSM Supplement Gives Drawing of Lamp Pages. Without it (`JIVAT_GPU_SKIP=VSM-rendering`) the frame of the branch on 4,2 ms is shorter in the interior and at 4,8 ms in the harbor.
- **The fences don't pass:** +3,3 ms to `-vsm 0` in interior (3), +3,9 ms in harbour (threshold 2).

### Work completed

Below the threshold (`!sunCastsShadow`):
- **Marking up.** `drawVsm` it does not mark the pages of the sun: neither by pixels (`vsm_mark_pages`), nor by fog (`VSM-pages-epipolar`). Cleaning, marking, layout, visibility and rendering of lamp pages – as before.
- **The fog `VolumetricHQ`.** It takes the pass of `fog3d.comp` cascades like `-vsm 0` at night: `Fog-epipolar` and `VSM-epipolar-fog` do not start.
  - There are no Cascade Cards under VSM  (`resetShadowmap`). So the pass reads `Resources::fallbackBlack()`: 0 like a cleaned cascade map at night.
  - The result is fog without the shadow of the sun where `shPos.z > 0` is almost everywhere.
- **Sun Passage.**  `direct_light_vsm` is replaced by `direct_light` without a shadow map, so there is no `depthNormal` and no filter 4×4.
  - Sunlight at `y ≤ 0` and 0: `sunOcclusion` in `prepareExposure`. So the passageway says the same 0.
  - The old pass mark, `DirectSunLight-VSM`.
- **Shaders haven't changed,** SPIR-V same.
  - During the day and at dusk above the threshold, CPU follows the same branches as main.
  - RTSM experimental `Epipolar` is untouched.

### Type

**Footage.**
- **Night and day.** `vsm-night-sun.bench` — still `scripts/bench/vsm-clips.bench` views in the same steps, without clips: `interior-1..4` (22:00, y ≈ −0,31), `harbour-night-1..4` (0:00, y ≈ −0,87), `market-day-a/b`, `harbour-day-a..c`.
- **Twilight.** `vsm-dusk.bench`: look `market-day-b` sunset (21:33).
  - y I think the sun is `Sky::updateLight`: y = pulse/√(0,56² + pulse²).
  - Play time is ×14,5, waiting for 10 s is ≈2,4 game minute.

**Assemblies.** `build-perf` main and branches, window 960×540, `BENCH_VID_RES=1` (frame 1440×810), `-vsm 1`, `JIVAT_VSM_STATS=1`.

**The "noise same binary twice"** — two-run binary. First run main was loading Mac 600–900 took 832 instead ≈100. With the second run main, it coincided to noise, and in the table - the second, during normal loading. Cells have different pixels and the largest difference (8 bit).

| Frame | main ↔ branch | main ↔ main | branch |
|---|---|---|---|
| interior-1 | 0 | 0 | 0 |
| interior-2 | 212 (9) | 1 (1) | 0 |
| interior-3 | 527 (8) | 11 (3) | 0 |
| interior-4 | 297 (5) | 0 | 0 |
| harbour-night-1 | 10 (2) | 11 (1) | 12 (2) |
| harbour-night-2 | 398 (20) | 398 (20) | 0 |
| harbour-night-3 | 80 (8) | 63 (8) | 54 (5) |
| harbour-night-4 | 117 (7) | 105 (12) | 127 (7) |
| market-day-a | 118 (77) | 118 (77) | 0 |
| market-day-b | 270 (19) | 264 (19) | 24 (11) |
| harbour-day-a | 80 (68) | 155 (71) | 46 (71) |
| harbour-day-b | 0 | 22 (12) | 4 (11) |
| harbour-day-c | 54 (5) | 59 (5) | 34 (3) |

- **The harbor by night and day** — noiselessly.
- **Interior.** The difference is systematic: both runs of main coincide with each other, both runs of the branch - too.
  -  212–527 pixels 88–94 % differ in 1 level, 4 and higher - 2–6 pixels.
  - These are spots on candlelit surfaces, you can't see the eye.
  - Probable reason, untested: without sun pages, lamp pages fall in the atlas differently. Then `textureGather` hard shadow at the edge of the page reads other neighbors. Sunlight and direct light in the fog in 22:00 code give an accurate 0, they have nothing to do with it.

**Twilight**, main ↔ branch. Noise is the same type of `vsm-night-sun.bench` where the branch and main have two runs; they were shot on 1–2 minutes earlier.

| Type | y sun-light | main ↔ branch |  main noise/branch | sun recording, main /branch |
|---|---:|---|---|---|
| dusk-sun, ≈21:12 | +0,07 | 461 (5) | — | 34 / 34 |
| dusk-above, ≈21:26 | +0,02 | 242 (13) | 235 (5) / 10 (1) | 44 / 45 |
| dusk-band, ≈21:33 | −0,006 | 83 (2) | 116 (4) / 3 (1) | 41 / 41 |
| dusk-below, ≈21:36 | −0,04 | the entire frame, up to 90 on average 11,3 | 140 (4) / 8 (1) | 28…16 / 0 |

- **Over the threshold** branch coincides with main before noise, sun shadow in place (`dusk-sun`, `dusk-above`). In the band from −0,025 to 0, the sun is no longer light, but VSM does everything like in main: the sun’s pages are the same.
- **Below the threshold** branch fog - like a `-vsm 0`. Average brightness of the top third of the frame:
  - main with VSM — 10,5;
  - branch — 24,3;
  - `-vsm 0` — 24,9.

  Average difference from `-vsm 0`: 1,7 is like all twilights where VSM and cascades diverge in shadows; at main 12,9. The cleavage "main −vsm 1 | branch | main −vsm 0" — `review/dusk-compare.png`.
  - **Why.** Under the horizon, direct sunlight in the fog is still there: the high layers of the atmosphere are illuminated, and `fog_view_lut.comp` takes it from the transmission table with the shadow of the planet.
  - The map is empty at night and the fog is illuminated entirely. VSM  main painted the pages of the sun for fog and shaded it with the geometry of the scene from "below".
  - The smoke goes out when the planet's shadow covers the entire atmosphere (y ≈ −0,175): near 21:48 in the evening and 4:17 in the morning.
  - On the test bench views (22:00 and 0:00), the fog table gives an accurate 0, so there is the same view.

**Counters** `JIVAT_VSM_STATS=1`, sun Records and All Pages of the Atlas:
- interior: 7–24 → 0 pages 240–484 → 228–464;
- harbour at night: 14–61 → 0 pages 208–464 → 66–234;
-  45–51 for both of them.

### Cost

**Measurement.** M1 Pro, `scripts/perf.sh`, `BENCH_HOST=local`, default-box (drawable 3456×1918), `PERF_VID_RES=1`, `JIVAT_GPU_PASSES=1`. Shadows of lamps - silence Metal, hard. Options:
- `-vsm 0` — binary main;
- main — binary main with `-vsm 1`;
- branch — `-vsm 1`.

**Runs.** Three laps mixed up:
1. off, main, branch, branch, main, off;
2. off, branch, main;
3. page-line (`JIVAT_GPU_SKIP=VSM-rendering`).

Selection: by the method of this report (`guarded.sh`, `overlap.py`): the place where the two games met is not counted. The `-vsm 0` market gave one clean run of six in the second round, so it has two runs rather than three.

**Columns** ([`vsm_passes.py`](vsm_passes.py)) — pics:
- lighting, pages and cascades - as above;
- new **fog** — compute encoder with `Fog-LUTs`: irradiation, exposure SSAO, fog tables and sunshine fog (`VSM-epipolar-fog` with `fog_epipolar_occlusion.comp` or `fog3d.comp`).

In brackets - `GPU mean` of each run.

| Place | Variant | GPU mean | lightning | page VSM | fog |
|---|---|---:|---:|---:|---:|
| interior | `-vsm 0` | 22,4 (23,1 / 22,3 / 21,7) | 2,36 | — | 4,87 |
| | main | 25,7 (27,5 / 24,7 / 24,8) | 3,26 | 3,75 | 4,28 |
| | branch | 25,6 (25,4 / 25,5 / 26,0) | 2,77 | 4,19 | 4,85 |
| | page-line | 21,4 | 2,48 | 1,42 | 4,04 |
| harbour-night | `-vsm 0` | 22,2 (20,9 / 22,9 / 22,6) | 1,40 | — | 3,60 |
| | main | 25,6 (25,7 / 25,2 / 25,8) | 1,57 | 4,24 | 3,03 |
| | branch | 26,0 (26,7 / 24,9 / 26,4) | 1,48 | 3,61 | 4,16 |
| | page-line | 21,2 | 1,24 | 0,79 | 3,27 |
| market, day-day | `-vsm 0` | 28,0 (27,1 / 28,8) | 1,78 | — (cascade 3,06) | 3,17 |
| | main | 27,1 (29,3 / 26,0 / 26,0) | 3,38 | 4,99 | 3,03 |
| | branch | 25,8 (25,7 / 26,3 / 25,5) | 3,23 | 4,78 | 2,88 |

- **`GPU mean` branch main:** −0,05 ms in the interior, +0,4 in the harbor when spread to 2,7.
- **Market day.** Same code of the day. Difference −1,3 ms - from one run main (29,3); without him, the options are equal.
- **Encoders.**
  - The passage of the sun is gone: lighting in the interior −0,5 ms, in the harbor −0,1.
  - Compute-the encoder of pages without sun marking −0,7 and −0,45 ms (1,57 against 2,29, 0,92 against 1,37).
  - But the `VSM-rendering` string is longer, and fog is more expensive than main on 0,6 and 1,1 ms.
  - Encoder lines include waiting and total time GPU. `fog3d.comp` does not wait for VSM atlas and goes simultaneously with the drawing of lamp pages. Without this rendering, the line of fog of the branch in the harbor is 3,27 instead of 4,16.
  - So the lines show who's walking with whom at the same time, not the price of the pass. It's priced `GPU mean`.
- **What's left at night.** Drawing lamp pages. Without it, the branch is no more expensive than `-vsm 0`: 21,4 vs. 22,4 and 21,2 vs. 22,2, one run.

### Fences

| Place | branch − `-vsm 0`, `GPU mean` | Threshold | |
|---|---:|---:|---|
| interior | +3,3 | 3 | fails |
| harbour-night | +3,9 | 2 | fails |
| market, day-day | −2,2 | 2 | pass |

 main in this series: +3,3 in the interior, +3,4 in the harbor, −0,9 in the market.

### What to decide next

This is not my decision - the options for the host and the user.

1. **Twilight below the threshold.**
   - **) a Leave as done.** Fog like `-vsm 0`, haze on ≈13 game minutes at dusk and dawn.
   - **b) View main c VSM.** The path of the fog and the page of the sun from its markings leave to y ≈ −0,175: then the shadow of the planet covers the entire atmosphere. Sun transit and pixel markings should not be made below `minShadowY`, as now.

     The price on the types of test bench (22:00 and 0:00) is the same as that of a), the rule of fog is its own, not cascades.
2. **Infuse a step for the sake of the clarity of the frame or not pour.** He does not give prices, the view is night and day before.
3. **Night price - pages of lamps.** It could make them cheaper:
   - cache of [step 2b](../2026-11-04-vsm-cache/step-2b.md) lamp faces, branch `codex/vsm-cache`;
   - smaller or smaller than the pages of lamps on Mac.

   Without this, VSM night railings on Mac will not pass.

### Checks

- **`mac-contract.sh "$PWD" gothic-taa-test gothic-vob-layer-test`.**
  - `taa`: 11315 I've been through the claims.
  - `vob_layer`  `resolve-base` returned the temporary base of someone else’s contract (`gothic-basecontent-contract-…/audio-runtime-base`), its files were no longer.
  - Repeat with real cache database (`ccd39033…`): 1609 statements, passed.
  - Then `cmake --build Jivat/build --target Gothic2Notr` -- assembled.
- **Linux.** `~/.codex/checks/gothic/engine-targets.sh`  `RUN_TARGETS=0 MAC_BUILD=0`: `Gothic2Notr` assembled on Ryzen under `gq quick`, queue for ≈30 min.
- **Python.** `python3 scripts/check.py plan` — tests not selected.

### Data

On the vault — `/mnt/shared/gothic-ai/vsm-night-sun/`:
- **Scripts:** `vsm-night-sun.bench`, `vsm-dusk.bench`.
- **Running:** `shots*.sh`, `perf-series*.sh`, `round3.sh`, and `guarded.sh` and `overlap.py` from vsm-mac-hard.
- **Comparison and analysis:** `diff.py` — staff differences, `encoders.py` - encoders on tags.
- **Footage** — `shots/`: `main`, `main2`, `mine`, `mine2`, `dmain`, `dmine`, `doff`.
  -  main run when 600–900 boots broke down in silence 600 s, he `shots/failed/`.
  - Table of all comparisons — `identity.txt`.
- **Measurements** — `perf/`:  `perf-*` folders, `perf/runs/perf1.txt` and `perf2.txt` pointers, arch `vsm_passes-all.txt`.
- **Magazines** — `logs/`: assemblies, contract, Ryzen.

## Shadows of near lamps

> **Research, engine editing is not fed** (user-generated 2026-11-12). It saves ≈1 ms from 7–12 ms VSM premium on Mac. The code lies in the closed PR [kaifaty/GothicAI#1243](https://github.com/kaifaty/GothicAI/pull/1243), the `codex/vsm-near-lamps` branch, the committ `b17a74a0e`. It has `[INTERNAL] vsmLampShadows` and `JIVAT_VSM_LAMP_SHADOWS` setting, choice of `vsm_select_lamps.comp` lamps with shadow retention ≥1 with smooth input and output, and in `light.frag` - mixing shadow with its share.

User decision 2026-11-05on Metal shadow VSM throw only N the most important lamps in the camera, the rest shine without shadow. The goal is to ensure that VSM on Mac passes the fence at night and can be turned on by default. Branch moved to `main` `594424a28` from 2026-11-12.

### Outcome

- **The choice of lamps works.**
  - On Vulkan (Ryzen) under N=2 shadows are cast by 2 lamps instead of 6–50. Lamp page records – 0–10 instead 1–58 (`JIVAT_VSM_STATS=1`).
  - Primary N=0 frame coincides `main` within the noise "range of the same binary twice". Differences to 76 pixels and 5 levels – `main` with `main` have the same number of pixels.
- **No N passes the fence.** On the fresh `main` VSM on Mac is more expensive than `-vsm 0` on the 7–12 ms GPU at any N and during the day. N=2 cheaper than all lamps at ≈1 ms: so much loses a line of pages.
- **The price is the entire VSM chain, not the lamps.** If you miss all the passes of VSM, the frame is as `-vsm 0`. A pass on one aisle divides it between the passage of the sun, the epipolar fog, the drawing and marking of the pages (below).
- **Why the premium has increased from 3–5 ms to 7–12.** Since 5 November, the `-vsm 0` frame has fallen in price on 7–10 ms a frame with VSM is not (`GPU mean`, ms, with `JIVAT_GPU_PASSES=1` as 5 November; VSM — lamp-lamp):

  | Place | `-vsm 0`, 5 november now | VSM, 5 november now |
  |---|---|---|
  | interior | 20,0 → 13,1 | 24,8 → 25,0 |
  | harbor | 21,7 → 12,1 | 25,3 → 20,4 |
  | day-time | 26,1 → 16,0 | 26,4 → 24,4 |

  What is the cost of the scaling up, is not disassembled here. The tags show one part. encoder `Irradiance | Exposure | SSAO | Fog-LUTs` at `-vsm 0` worthless 3–4,5 ms. Now SSAO is a separate encoder (1,3–1,8 ms), fog tables - 0,4–0,6 ms.  VSM SSAO shares compute encoder with page markup.
- **Not a profiler.** Without `JIVAT_GPU_PASSES`, the picture is the (same table below).

### Cost

M1 Pro, `scripts/perf.sh`, `BENCH_HOST=local`, `PERF_VID_RES=1` (75 %), default window (drawable 3456×1918), `build-perf` assembly, lamp shadows are (rigid silence Metal). Selection of runs - `guarded.sh` and `overlap.py`: runs crossed with someone else's game, repeated.

**Po Po Po N**,  `JIVAT_GPU_PASSES=1`: `GPU mean`, the average of two (runs in brackets - page row VSM, [`vsm_passes.py`](vsm_passes.py)).

| N | interior | harbor | day-time |
|---|---:|---:|---:|
| `-vsm 0` | 13,1 | 12,1 | 16,0 |
| 2 | 24,5 (6,03) | 19,6 (4,94) | 24,0 (6,05) |
| 3 | 24,8 (6,51) | 19,4 (4,96) | 25,0 (6,24) |
| 4 | 26,1 (6,70) | 20,7 (5,16) | 25,3 (6,31) |
| 6 | 25,6 (6,76) | 20,0 (5,22) | 25,7 (6,66) |
| 0, lamp-lamp | 25,0 (6,78) | 20,4 (5,99) | 24,4 (6,96) |

Allowance N=2 to `-vsm 0`: +11,4 in the interior (3), +7,5 in the harbor (2), +8,0 in the market (threshold 2).  `GPU mean` noise between runs of one variant is up to 3,8 ms, so the N order over `GPU mean` is not significant. Page row grows with N monotonously.

**No pass profiler**, one-run:

| Variant | interior | harbor | day-time |
|---|---:|---:|---:|
| `-vsm 0` | 13,7 | 12,3 | 16,1 |
| N=2 | 25,2 | 20,6 | 25,1 |
| N=0 | 25,8 | 21,6 | 25,3 |

**Layout of passageways** (`JIVAT_GPU_SKIP`, N=2, one-run). The difference is with the average N=2 table-by-table N. Passes are partly going to GPU at the same time, so their shares in the sum are more than the premium.

| Missed | interior | harbor | day-time |
|---|---:|---:|---:|
| sun-light `DirectSunLight-VSM` | −2,5 | −1,1 | −4,2 |
| epipolar fog (`Fog-epipolar`, `VSM-pages-epipolar`, `VSM-epipolar-fog`) | −1,7 | −3,8 | −3,6 |
| page-drawing `VSM-rendering`, N=0 against N=0 | −2,7 | −3,7 | −3,7 |
| all VSM passes: frame, MS | 13,3 | 11,8 | 11,6 |

- **Page marking and layout** (`VSM-pages`, `-alloc`, `-visibility`) — the rest of the page line without rendering: 2,5–3,4 ms.
- **Page drawings in N=2 without `VSM-rendering`** bald 27,9 / 19,7 / 23,0. This run was on a loaded machine: a line of lighting in the interior of 5,46 ms vs. 4,1 in the rest. He's not on the table.
- **The pixel-level of the sun as before 2026-11-11** (`JIVAT_VSM_STUDY=3`): 23,4 / 19,0 / 23,4,  −1,1 / −0,6 / −0,6 – within noise limits.  [face-slide](../2026-11-11-facet-shards/README.md) editing the passage of the sun did not significantly increase the cost.
- **At night in the harbor, the passage of the sun** it still stands ≈1 ms, although the sun is below the horizon: it restores normal depth to early exit Section Why (it is "more expensive at night").

### Why not infused

The setting, selection passage and shadow transitions give ≈1 ms, and the thresholds lack 5–9 ms. VSM  Mac is left off by default. The target machine of this graphic is PC with RTX 3080, and Mac is the development machine. If VSM is needed on Mac, each part of the chain will have to be cheaper by a separate study:
- sun-light;
- epipolar fog at night;
- pagemarking;
- sun-spot.

The premise "the night price gives lamps" from the section above was not confirmed.

### Branch checks

- **Mac:** `mac-contract.sh "$PWD" gothic-taa-test gothic-vob-layer-test` passed. `cmake --build Jivat/build --target Gothic2Notr` — assembled.
- **Linux:** `engine-targets.sh`  `RUN_TARGETS=0 MAC_BUILD=0` to Ryzen under `gq quick` — `Gothic2Notr` collected.
- **Vulkan:**  `vsm-stills.bench` stop frames, ×2 branch vs. `main` ×2 - within noise (above).
- **Not done:**
  - reconciliation N=0 s `main` on Mac;
  - clips - they were not filmed by brief, since none of the N did not pass the fencing.

### Data

On the vault — `/mnt/shared/gothic-ai/vsm-near-lamps/`:
- **Measurements:** `perf/runs-data/perf-*`, binary `main` - in `perf/runs-data/main/`. The Quran is `perf/runs/*.txt`, the Quran N — `perf/vsm_passes-r1.txt`.
- **Running:** `perf-series.sh`, `perf-extra.sh`, `guarded.sh`, `overlap.py`, `build-perf.sh`.
- **Discussion:** `labels.py` — encoder lines on tags for any runs.
- **Stop frames Vulkan:** `shots/vk-*`, `vsm-stills.bench`, `ryzen-shots.sh`, `diff.py`.
