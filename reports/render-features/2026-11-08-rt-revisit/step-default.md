# Default rays on PC: the plan (14.11.2026)

Next step [tracing](README.md#steps) after GI (taken by 12.11.2026) and ray-based landscape loading ([step 1](step-1c.md#step-1c-done)).  14.11.2026 user told to prepare to turn on `-rt 1` by default on PC. Here - what exactly will turn on, who, what it costs, what will move on our test bench and how to take it. No code in this note: silence changes a separate PR after selecting a rule in the section ["Decisions"](#decisions).

## Summary

- **Not one flag, but a bundle.** With the rays on the discrete graphics card, GI tests and the eye addiction are turned on themselves, and the haze in the shade extinguishes across the sky near the camera. The shadows of the sun and lamps remain on VSM. The player on the PC will receive a picture that the user took on the clips "without GI | GI | GI + addictive".
- **Whom to give the rays is the main question.** Now the condition is one: the video card announced ray query. This is not enough: part of the drivers declares it without hardware acceleration, and our shaders GI merely launched RTX 3080 and M1 Pro.
- **Rule (selected by the user 14.11.2026):** the default rays receive a discrete NVIDIA RTX on Vulkan. The rest of us, like now, off; `-rt 1` manually. Mac change.
- **Price for 3080 in 1440p:** frame the same (test bench rests on the processor), GPU +0,24…0,84 ms, memory of the +390 MiB ([table](#price-for-3080)).
- **On the test bench will move everything that takes a shot on Ryzen without explicit `-rt`.** List - in section ["What's gonna move here"](#whats-gonna-move-here).
- ** [#1281](https://github.com/kaifaty/GothicAI/issues/1281) debt does not prevent inclusion:** worst frame of the ray scene update - 0,26 ms from 16,6.

## What's going on

Code-checked `main` `a75591ef3`.

| What | Current | Wherefore |
|---|---|---|
| Scene of Rays (BLAS statics and pieces of landscape, TLAS) |  `-rt 1` or `JIVAT_RT=1` only if the card is declared ray query | `CommandLine::isRQuery = false`, `Shaders::setupOptions`: `doRtScene = rayQuery && isRayQuery()` |
| GI-sample `-gi 1` | enable yourself on a discrete card with ray query if `-gi` is not specified; without a scene of rays render them throws them away | `Settings::setupOptions`, `Renderer` (`giMethod`) |
| Eye habituation | included, only working under `-gi 1`; `-eye 0` switch off | `CommandLine::isEye = true` |
| Smoke in the shadows across the sky by camera | only GI | [shadow-scanning](step-2-shade.md) |
| Shadows of the sun and lamps | VSM; the rays are only taken where VSM is not supported | `Renderer`: `directLightPso`, `lights.directLightPso` |
| Landscape chunk loading | ray-and-no | [step 1](step-1c.md#step-1c-done) |

Conclusion: without GI, the ray scene on the VSM map doesn’t draw anything, just worth the memory and build TLAS. Therefore, the rule is one for the whole bunch: the rays by default are the same where GI.

DX12 (`-dx12`) it has no rays at all: backend Tempest does not announce ray query. Builds for Windows by default go to Vulkan.

## Who's gonna give the beams

### What do we know

- ** ray query is not a hardware.** NVIDIA  2020 drivers of the year announced Vulkan  GTX 1060 6 GB and GTX 1660 without blocks RT ([NVIDIA](https://developer.nvidia.com/blog/vulkan-ray-tracing-production-drivers-and-quake-ii-rtx-cross-vendor-extensions)). In new drivers, the extension on these maps is not ([forum NVIDIA](https://forums.developer.nvidia.com/t/combining-vulkan-extensions-from-different-drivers-on-gtx-1660ti/316169)). There is no sign of "hardware" in Vulkan.
- **Alien trap.** Space Engineers 2 included the beams of the preset "High" on cards without support and lost the device on the GTX 1080 Ti ([error-report](https://support.keenswh.com/spaceengineers2/pc/topic/46127-setting-graphics-to-high-enables-ray-tracing-on-unsupported-gpus-causing-crashes)). Games usually tie the rays to the preset of quality, and presets to the list of cards; there is no general auto-choice recipe in open sources.
- **Our GI shaders are checked on two graphics cards.** `Shaders::isGi1Supported` does not check for subgroups in the fragmentary stage (`probe_ambient.frag`): Tempest does not tell which stages are capable of performing them. It was run on RTX 3080 (Vulkan) and M1 Pro (Metal). On AMD RX 6000+ and Intel Arc hardware beams are but our GI never went there: the failure of the pipeline there is a drop at launch.
- **Memory.** The texture budget itself follows the device’s free memory (`Resources::updateTextureBudget`), so that the ray memory on a smaller map will displace texture levels rather than drop the game. Measurement on the card is less than 10 GB.
- **Purpose of the engine — RTX 3080** ([schedule](../../../docs/graphics-plan.md)). Weaker than she was measured.

### Options

| | Rule | Za | Against |
|---|---|---|---|
| And | any discrete card with ray query (as it is now GI) | line-of-code; AMD  Intel gets GI immediately | GTX program-beamed; untested GI shaders on AMD and Intel – drop in the player instead "of off" |
| **B (selected)** | Vulkan, discrete card, in the name of the device is "RTX"; not Apple | the family in which GI is accepted; GTX name-cut; AMD, Intel and Mac, like today | RX 6800  Arc without GI until someone checks it `-rt 1` |
| V | include ray queryprice GI first Seconds and Turn Off When Exceeded | no list | new system; the picture changes in the middle of the game; falling on untested shaders does not catch |

The name "RTX" covers GeForce RTX, Quadro RTX, RTX A-series and TITAN RTX;  AMD in the name "RX", and Intel — "Arc". The threshold for memory is not included in the rule: the texture budget is responsible for memory, and we have nothing to measure 6–8 GB. Extend the rule to AMD and Intel in one line after the first successful launch with `-rt 1` on such a map.

### Switches

- `-rt 0|1`  `JIVAT_RT=0|1` is still being decided explicitly; without them, the rule.
- New key `[INTERNAL] rayTracing=0|1` in `Gothic.ini` for a player without a command line, as `taa` and `motionVectors`. No key - rule.
- Log string at launch: what decided the rule and why ("Rays: On - NVIDIA GeForce RTX 3080, discrete" or "off - no "RTX"in the name").

## Price for 3080

Ryzen, RTX 3080, Vulkan, `main` `a75591ef3`,  2560×1440, `scripts/perf.sh`, four four-point windows, two repetitions. On the left, `-rt 0` (current silence), on the right, `-rt 1` without other flags is exactly what the rule will give `ray query = 1, gi = 1`. The series went on in a row, not through one; frame difference less than 0,1 ms - test bench noise.

| Place | Scene, Ms | p99 frame, ms | GPU medium, ms | GPU p95, ms |
|---|---|---|---|---|
| market | 8,89 → 8,90 | 11,55 → 11,73 | 2,86 → 3,42 | 3,49 → 4,36 |
| harbor | 8,57 → 8,57 | 11,29 → 11,04 | 2,64 → 2,87 | 3,01 → 3,30 |
| forest | 8,42 → 8,39 | 10,63 → 10,66 | 2,75 → 3,37 | 3,03 → 3,75 |
| interior | 8,43 → 8,54 | 10,82 → 10,81 | 3,17 → 4,01 | 3,94 → 5,11 |

- **The frame doesn't change:** the test bench rests on the processor (8,4–8,9 ms), and on CPU the rays cost nothing.
- **GPU +0,24…0,84 ms**, frame of the video card with 2,9–4,0 ms beams from 16,6 ms at 60 Hz.
- **Video card memory** ( `nvidia-smi` sample by gameplay every 2 s, market and forest:) 842 MMB → 1232 MMB, +390 MiB. Three games at once with the rays in 1440p — ≈3,7 GIB 10.
- Not measured: start time (more pipelines are compiled with beams) and memory in the e2e 640×360 window - both in the [reception](#acceptance).

Reports: `/mnt/shared/gothic-ai/perf-stand/runs/perf-20261114T080734Z-27591` (`-rt 0`) and `perf-20261114T081932Z-50328` (`-rt 1`).

## What's gonna move here

Ryzen —  RTX 3080 on Vulkan: under any of the rules it receives rays. Census on `scripts/` and `docs/`  `main` `a75591ef3`.

**Launches without explicit `-rt` will move:**

| What | How to launch the game | What's gonna change |
|---|---|---|
| Window benches `scripts/bench.sh` (via `ryzen.sh bench`) | without graphical flags, 800×600, by default without a window on the screen; the `JIVAT_*` variables of the caller are | videos and videos - with GI and habituation;  GPU time and memory increase |
| `scripts/perf.sh` | `PERF_ARGS` and `PERF_ENV`; naked `JIVAT_RT` calling to Ryzen does not reach | measurement of "what the player will get" - with rays; A/B comparisons within a series do not suffer |
| e2e (`scripts/e2e.sh`, `ryzen.sh e2e`, `e2e-regression.sh`, `ryzen-round.sh`) | without graphic flags, 640×360, 30 frames / s, up to three games at once | same logic;  GPU memory and time increase |
| Photography: `scripts/content/capture-{city,intent,materials}.sh`, `capture-quality-pilot.sh`, pairs of "original \| our" remaster | lines without flags – silence of the engine | both halves of the pair are filmed with GI: the comparison is honest, but the new footage is not comparable to the old sheets in the film git |
| Bridges of tracks and samples: `physics_noise_bridge.py`, `physics_traces_bridge.py`, `destruction_traces_bridge.py`, `body_live_capture.py`, `body_replay_film.py`, `ragdoll_session_probe.py`, live navigation steps `bench.sh` | flagless | price; look is irrelevant |

**They won't move:**

- `physics-e2e-remote.sh` and `physics-e2e-front-diagnostic.sh`, already with `-gi 0 -rt 0`.
- `body-baseline-remote.sh`, `body_headless_suite.py` —  Vulkan (lavapipe), ray query are not available.
- Screenless benches (`# @headless`) and body and navigation runners – no graphics card.
-  `gi-*.bench`, `streaming-shots-low-sun.bench`, `gi-eye-check.sh` scripts – set `JIVAT_RT` and `JIVAT_GI` by themselves.
- CI on GitHub - without a graphics card.

**Thresholds and bases:**

- There are no stored reference frames in `scripts/` and server tests. Comparisons of performance (`perf_report.py compare`, `perf_content.py`, paired `*_compare.py` with the threshold "fall FPS ≤ 5 %") are relative, both halves go under the same silence.
- Absolute thresholds that rays can touch: `destruction_compare.py` (fault frame ≤ 50 ms), `neural_soak_metrics.py` (grab proportion ≥ 95 %, time sensitive).
- Graphics card memory queue applications: bench without 2 GB window (measurement ≈0,7 GB) window 3 GB (≈1,4 GB) e2e 2 GB, `perf.sh` 4 GB; "three games fit in 10 GB" (`ryzen.sh`, [`docs/ryzen-queue.md`](../../../docs/ryzen-queue.md)). With the rays, these numbers need to be measured.
- The `.bench` script does not have a directive for environmental variables (there are only `# @timeout` and `# @headless`): there is nothing to fix the rays in the script itself, only from the outside.
- There is no common place where you can specify `JIVAT_RT=0` and e2e with one line, and there is no training. For e2e on any host, it is `GAME_ENV` in `scripts/e2e.sh`; bridges and body photography gather the environment each.

**Documents that will become obsolete when switching:** `docs/graphics-plan.md` (the lines "Raytrapping is off" and "No `-rt` GI are not")included `docs/features/engine-render.md` (ray query and GI tests) `docs/performance.md` (28.10), `docs/landscape-plan.md` (D7 task 9 D3 - about streaming rays; step-by-step 1)c Commentary in `commandline.h`.

## Duty 1281

`RtScene::refreshTextures` recreates the entire array of ray scene textures when any texture changes level. On flyby, this 22–24 frame from 13 300 is more expensive than 0,1 ms, the worst is 0,26 ms ([step 1c, "What did not fit together"](step-1c.md#step-1c-done)). This is 1,6 % of the 60 Hz frame at worst, the eye and p99 flyby are not caught. It's not a problem; task-squash.

## Risks

1. **The PC and Mac picture diverge.** GI and eye habituation - only on PC, until there is no baking for Mac (2 step in). View taken on staff without GI, on PC will change in the shadows and indoors.
2. **Windows untested.** The rays were only launched on Linux.  Windows assembly - draft pre-release; first launch with beams out there - separate check.
3. **The long game.** BLAS the pieces are built and given away when loading, there is no compression. Flyovers of 1 step in short; the memory growth of the device for a long flight did not measure.
4. **Three games at once Ryzen.** Up to three e2e windows share a single video card. In memory, the stock is large (1,2 Gib for the game 1440p)by time GPU less 1 play-off; the stability of e2e under the rays was not checked.

## Steps

1. **Engine.** Three-state `-rt` flag (not specified, 0, 1), separate function rule from device properties, `[INTERNAL] rayTracing` key, log line. Rule test on the device table (RTX 3080, GTX 1660, RX 6800, Arc, M1 Pro, DX12). Silence at this step is still off behind the assembly variable or constant - to prepare the test bench before switching.
2. **Test setup.** e2e, benches and bridges remain under the rule, as a player: the price is low, and the path of the rays so gets daily run-in. If the stability of e2e falls, fix `JIVAT_RT=0` in `GAME_ENV`  `scripts/e2e.sh`. Remembrance queue requests to measure and correct if the game goes beyond them. New sheets of the species are removed under silence; older git pages are not reshooted.
3. **Acceptance** (below).
4. **Switching** one PR: silence, feature registry, "How it works now", map, graphics and landscape plan logs.

## Acceptance

View is received by the user with the eye; number-fence.

- **The sheet "was | became"** species previously adopted without GI: torch at the "Red Lantern", live foliage, pilot grass, rock material, hero's face close, market by day, harbor at night, interior of the tavern. On the left is the current silence, on the right is the rule. It's being watched by a user.
- **Cost:** table from the section above on the switching branch, series through one: frame and p99 is no worse than without rays, more than the noise of the test bench; average GPU of a frame with rays no greater than 5 ms in 1440p.
- **Long flyby** 20 minutes with rays: the device memory by the end is no higher than after the first round, more than by 5 %; the number of living acceleration structures is returning.
- **Test setup:**  e2e and `streaming-shots` scenarios are being re-silent; `gi-eye-check.sh` pass; game memory in the e2e window is not higher than the queue request (2 GB); start time to the first frame with a warm pipeline cache is no more than without rays, on 2 s
- **Rule:**  Ryzen magazine says "on", Mac "says off"; `-rt 0`  Ryzen gives you the current frame.

## Decisions

**Rule - B:** the default rays receive a discrete NVIDIA RTX on Vulkan (User 14.11.2026"solution, Only NVIDIA RTX"). The rest is switched off, `-rt 1` is manually switched on.

Selecting a host until the user says otherwise:
- e2e, benches and bridges on Ryzen remain under the rule; fastening without rays - spare movement when stability is lost;
-  1281 debt is extinguished after inclusion;
- the "Was | Became" page is viewed by the user before switching.

## Done (14–15.11.2026)

Branch `codex/rt-default`, PR #1377swell 15.11.2026. **View of the sheets "was | became" accepted by the user 15.11.2026.** The default rays receive a discrete NVIDIA RTX on Vulkan (rule B). Others, including Mac, are off as before.

### How the rays are selected

- **Rule** — net function of `RayTracingRule::byDevice` in `common/graphics/raytracingrule.*`. At the entrance backend, device type, name and sign ray query. The rays are turned on only if all is correct immediately: Vulkan, no name "Apple", discrete card, name has "RTX", ray query declared. Reason for refusal – the first unexecuted inspection.
- **Stronger** (`RayTracingRule::choose`):  `-rt 0|1` flag → `JIVAT_RT=0|1` variable (empty means "not specified") → `[INTERNAL] rayTracing=0|1` key in `Gothic.ini` → rule. The explicit "1" on a map without ray query does not include rays and writes the cause. `-rt 1` on a map outside the rule (AMD, Intel, GTX with ray query, Mac) includes beams as before.
- **Where to decide:** `Shaders::setupOptions` → `chooseRayTracing` in `graphics/shaders.cpp`. `CommandLine` stores `-rt` and `JIVAT_RT` in three states (`rayTracingArg`, `rayTracingEnv`, −1 - not specified). GI  `Settings::setupOptions` does not change in meaning: samples are included on a discrete map, and without a scene of rays render them discarded.
- ** ini key manages without order correction.**  `main.cpp` first creates `Gothic`, its designer reads `Gothic.ini` (`settings.load`). `Shaders` —  `MainWindow` is a member that is created later, so `Settings::has("INTERNAL","rayTracing")` in `setupOptions` already sees the key. Checked by code: the order of designers in `main.cpp`, `gothic.cpp`, `mainwindow.h`. Source seniority is checked by test and live launches (below, "Rule"). The key is not silent on purpose: without the key, the rule decides.
- **Log line at launch:** `render: ray tracing on|off - <что решило> (<имя карты>)`. Examples: `on - rule: a discrete RTX on Vulkan with ray query (NVIDIA GeForce RTX 3080)`, `off - JIVAT_RT=0 (NVIDIA GeForce RTX 3080)`, `off - rule: Metal, not Vulkan (Apple M1 Pro)`.
- **Test** `gothic-raytracing-rule-test` (31 statement, without graphics card). Yes: RTX 3080, RTX A4000, Quadro RTX 5000, TITAN RTX. No: GTX 1660 Ti with ray query, RX 6800 XT, Arc A770, built-in card, Apple, DX12, RTX without ray query. Plus the seniority of the flag, variable and key. Passes on Ryzen and Mac. `gothic-mesh-gltf-test` the toy world was fixed on `-rt 0`: on RTX, the rule included a ray scene and broke the counting of the landscape pages. The ray scene there is `landscapeRtLifetime` checking with its `-rt 1`.

### Acceptance

Ryzen, RTX 3080, Vulkan, branch-assembly. The data and the original PNG are in `/mnt/shared/gothic-ai/rt-default/2026-11-14/` (`sheet-src/`, `runs/`, `gi-eye-check-cause/`).

**Rule.**
- Ryzen: `render: ray tracing on - rule: a discrete RTX on Vulkan with ray query (NVIDIA GeForce RTX 3080)`, further `ray query = 1, … gi = 1`.  `-rt 0` or `JIVAT_RT=0` — `ray query = 0, gi = 0`.
- Ryzen, key and seniority live (checked the host 15.11.2026): the key `[INTERNAL] rayTracing=0` in `Gothic.ini` - the rays are turned off, the key was decided; `-rt 1`  `JIVAT_RT=0` included, flag decided;  `rayTracing=0` key with `JIVAT_RT=1` – included, variable decided.
- Mac (checked lead:)Branch assembly and `streaming-shots` in 800×600 window pass. In the magazine `render: ray tracing off - rule: Metal, not Vulkan (Apple M1 Pro)`, `ray query = 0, gi = 0`.

**The sheet "was | became"** — `step-default/`, 2560×1440, left `JIVAT_RT=0`, right silence by rule. The types are taken from the reports on which they were received:

| List | Couples |
|---|---|
| [`1-torch-night.jpg`](step-default/1-torch-night.jpg) | red "Lantern torch at" midnight: front with 1 m, three-quarters with 3 m |
| [`2-harbour-night.jpg`](step-default/2-harbour-night.jpg) | harbour at midnight (`perf-harbour-night`), poor neighborhood street (`gi-accept`), harbour house in the city 22:00 (`perf-interior`, `gi-accept`) |
| [`3-market-day.jpg`](step-default/3-market-day.jpg) | midday Market (`perf-market`), Near Market and Poor Quarter Hut (`gi-accept`) |
| [`4-face.jpg`](step-default/4-face.jpg) | hero's face on the market at noon, front and side (`perf-face`) |
| [`5-rock-grass.jpg`](step-default/5-rock-grass.jpg) | landscape pilot (`landscape-rock-material`, set `rock-grass-tufts-3`): ledge with 14 m, grass strip with 5 m, stone arch |
| [`6-rock-road-eve.jpg`](step-default/6-rock-road-eve.jpg) | wall by the road (1 and 3), wall in the low sun, beams against the sun |

Staffing scenario — `scripts/bench/rt-default-sheet.bench`. Rock, grass and foliage removed by `landscape-rock-material.bench`. The interior of the tavern among the accepted angles is not, instead of it, a house in the harbor is rented. Accepted angle of live leaf crowns (#1343) no. Its beams on the ledge are on 5 sheets and 6. The performer did not evaluate the view: the sheets were viewed by the user and took the form 15.11.2026.

**Cost.** `scripts/perf.sh`, 2560×1440, five seats, series through one (`-rt 0`, silence, `-rt 0`, silence). Number - the average of two circles, left without rays, right by default:

| Place | Scene, Ms | p99, ms | GPU medium, ms |
|---|---|---|---|
| market | 8,74 → 8,86 | 11,40 → 11,38 | 2,91 → 3,54 |
| harbor | 8,47 → 8,56 | 11,32 → 11,04 | 2,63 → 3,10 |
| forest | 8,39 → 8,42 | 10,35 → 10,93 (11,62 and 10,24) | 2,74 → 3,46 |
| interior | 8,32 → 8,56 | 10,47 → 10,77 | 3,28 → 4,14 |
| fight | 8,77 → 8,82 | 12,99 → 11,58 | 2,71 → 3,36 |

Average GPU with rays – no more than 5 ms everywhere, maximum 4,16. Frame and p99 - within the scatter between circles, except for the interior below, (What "didn't fit together").  p99 forest by default diverged between the circles on 1,4 ms.

**Process graphics card memory** (`nvidia-smi --query-compute-apps` by pid game):

| Location | No rays | Default | Application for queue |
|---|---|---|---|
| window e2e 640×360 | — | 981 MIB (peak) | 2 GB |
| windowless 800×600 | 580 MiB | 993 MIB (peak) | 2 GB |
| `perf.sh`, 2560×1440 | 842 MiB | 1232 MiB | 4 GB |

All applications are kept, they are not ruled. Peak ≈1 GB recorded in `docs/ryzen-queue.md` and in comments `ryzen.sh`.

**Running.** Warm pipeline cache, three runs to the side. Time – "window ready + `first_frame`": there is no exact start mark in the journal.  `-rt 0` — 4,68 s, default – 4,87 s. Difference of +0,19 with 2 s.

**Test setup.** e2e `m0` (group `OFF`) passed by in silence 3 time-wise 3, `streaming-shots` — 3 from 3. `gi-eye-check.sh` falls, but also falls on `main` (below).

**Long flyby.**
- `rt-default-soak.bench`: 10 rounds of the flyby route (market → harbor → forest and back, 10 m / s), 1344 s
  - Memory of the sample at the end of each circle – 1651,8 MiB.
  - The ray scene at the ends of the circles is the same: `instances=21717 blas=1439 landscape_slots=596`.
  - The catch: the route does not go beyond the Far of the city (1 km), after the first round the pieces were not unloaded (`glb_reads` = 403 per circle). The unloading of this flyby didn't check.
- **`rt-default-unload.bench`** — fly-over. 18 cycles → Market → 2 km beyond the edge of the world (all unloaded) → Xardas Valley → Over the edge → Big Farm → Over the edge → The same kind of market, 15 with to calm down. Without windows (`TEMPEST_OFFSCREEN=1`), 800×600, 1256. Process memory – sampling `nvidia-smi` each ≈6 s, 198 points.

| | Cycle 1 | Cycles 2–18 |
|---|---|---|
| landscape slots in the ray scene in the market | 612 | 612 each |
| triangles/bytes of BLAS landscape | 869 888 / 62 178 816 | same |
| quotes in the scene / TLAS, byte | 21 735 / 7 953 408 | same |
| the least slots per cycle beyond the (edge of the world) | 2 | 2 each |
| readings of `glb_reads` pieces, all | 1575 | +1172 per cycle, 21 499 to end |
| sample-memory (`streaming_end`) | 1651,6 MiB | 1651,6 each |
| memory (`nvidia-smi`) | 988 MiB | 988 each; from 17 from run to finish - exactly 988 |

Acceleration structures return to the values of the first cycle, the memory of the process does not grow (0 % at the threshold 5 %).  `tempestProbeAccelerationStructureCount` is only available in the engine test (`landscapeRtLifetime`). The number of the living in the game BLAS line-by-line `render: rt landscape` and `render: rt scene`.

Two more full runs of the same scenario in the window (18 cycles, 1245 and 1241 s) gave the same structures on each cycle, the sample memory is 1779,7 MIB at all ends of the cycles. Three runs in the window fell on `streaming wait` (75, 220 and 1089 s the s). In them, the game was exactly 1 frame / s (in successful - about 105), and Far publishes no more than a piece per frame, so the world did not have time to boot. This is a test bench, not a beam: the closed Xwayland window on Ryzen drops to ≈1 frame/s (as recorded in `bench_display_exclusive` in `ryzen.sh`), and on the desktop Ryzen open other people's windows. Without a window, there's no such thing.

### What didn't fit

- **The interior is more expensive CPU:** frame +0,24 ms, p99 +0,30 ms at a spread between circles 0,07–0,18 ms. Reason by Profile Zones: Command (`encode`) +0,115 ms recording - GI passes and rays; `rt_scene` +0,03 ms; world-time +0,07 ms. The test bench rests on the processor, so these increases fall into the frame. The presenter considered the price acceptable: it is within the acceptance of the 1 (step interior `-rt 1` vs. `-rt 0` — ±0,3 ms CPU, [step 1](step-1.md)) and is 1,4 % of the 60 Hz. The threshold of "no more scatter" in the plan is stricter than the necessary one. Constants haven't moved.
- **`gi-eye-check.sh` falls on `main` `664d55ab9` with the same numbers as the branch.** 13.11 it was on `3cff55712`.
  - Fall numbers: in shaded interiors, 77 % of cells within ±15 % at the threshold 80 %. Hot cells: `harbour-night-1` 2,10 > 1,89, `harbour-night-2` 1,87 > 1,80, `cave-night-2` 2,43 > 2,41.
  - The benchmark of the track tracer (key `2d400dfd40d0`), `gi-clips.bench` and `gi_compare.py` between these commits did not change: shifted the engine.
  - Analysis - step `gi-clips` verification with the same limits, on the branch flash-toggle PR #1326 (stepping 3and 3b):

| Run | Interiors, % in ±15 % | `harbour-night-1` | `harbour-night-2` | `cave-night-2` | `hut-day-1` / `hut-night-1`, celluloid | Outcome |
|---|---|---|---|---|---|---|
| base `main` (to fire) | 80 | 1,84 | 1,75 | 2,36 | 3 / 3 | — |
| branch | 77 | 2,10 | 1,87 | 2,43 | 3 / 3 | fails |
| `JIVAT_LAMP_KNEE=0` | **80** | 2,10 | 1,96 | 2,45 | 3 / 3 | it does not (pass hot cells) |
| `JIVAT_BLOOM_GLARE=0` | 77 | **1,84** | **1,65** | **2,35** | 6 / 6 | it does not pass (interiors, cages of the hut) |
| both `=0` | **80** | **1,84** | **1,75** | **2,36** | 3 / 3 | **pass**, base |

  - **Limit of light of the lamp near** (3 `0becfa4e5`) has withdrawn its share of interiors from 80 to 77 %. The limit is applied only in `light.frag` (direct light of the lamp), the path tracer (`lighting/pt/`) does not apply it: the lamp frame is darker than the standard.
  - **Bloom glow** (3b, `68ad18730`) raised hot nocturnal-view cells on 0,07–0,26: glow from places brighter than 2–6 whites falls into a frame that the benchmark does not have.
  - Together, they give the whole fall. Change SSAO (#1323) and live foliage (#1343) these numbers are not moved: with switches off, the numbers match the base.
  - The remaining steps of `gi-eye-check` (turn, fade, watchdog, price) in parsing were not pursued: the check stops at the end of the day `gi-clips`.
  - The solution of the leading 15.11.2026: the `gi-clips` step check goes with `JIVAT_LAMP_KNEE=0 JIVAT_BLOOM_GLARE=0` - the check compares GI with a reference that does not have these edits of the frame. Thresholds and code untouched. The entire check after this edit was not raced, only a step `gi-clips`.

### Limitations

- Windows slug-in. AMD  Intel is out of the rule: GI has never been used.
- The "Apple"branch of the rule is not separately guarded by the test: the Apple devices from the test table cut off other checks (Metal backend, no "RTX"in name,)without this branch the test remains green. Behavior is not affected.
- The launch time was considered without a start mark: window "is ready + first frame of the world".
- Overflight with unloading without window: 800×600 without display. Memory in the window 1440p after a long game, they did not measure, only in `perf.sh` (1232 MiB).
- The Ryzen test bench now shoots frames with rays: the new sheets of the view are not comparable to the old sheets in git, shot without the help of the camera GI.
