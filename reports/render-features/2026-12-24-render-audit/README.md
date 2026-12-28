# Renderer audit and removal plan

2026-12-24 · Jivat working tree at `dcf16a0ef` plus local changes including the compact fog default. The original inventory and numbered plan describe the pre-cleanup tree. [Implementation and checks](#implementation-and-checks) track subsequent changes.

Start with the retired lamp sampling experiment. Then freeze the validated temporal coefficients and retire individual optimization switches. Leave hardware fallbacks in place. The greatest risk is removing a path that covers a different device, material or history state.

## How it works now

[Control inventory](inventory.csv) lists 403 names and their source locations. The same choice can appear several times across interfaces.

| Surface | Count | Interpretation |
|---|---:|---|
| Environment | 252 | Includes developer tools, profiling and 28 adjacent animation or pose names kept for scope review. 124 of 252 have no exact-name hit in the three consumer roots below. |
| INI | 120 | Section and key pairs read in graphics, including internal tuning and original game settings. |
| CLI | 13 | Selected backend, validation and rendering arguments, including both validation spellings. |
| Bench | 18 | Selected camera bench command families, including live overrides. |

The local native build graph lists 933 SPIR-V outputs (`grep -c '^build shader/sprv/.*\.sprv:' .bench-out/grid/native/build.ninja`). A pass can require several stages and material permutations. Count the outputs and pipelines actually eliminated per change. Removing a runtime override alone may save zero shaders or GPU time.

### Decisions by subsystem

Source names below are relative to [common/graphics](../../../Jivat/common/graphics/) unless qualified. Rows point to the first relevant cleanup step.

| Area and evidence | Decision and boundary | Step |
|---|---|---|
| Device and frame scheduling · [commandline.cpp](../../../Jivat/common/commandline.cpp), mainwindow.cpp, shaders.cpp, rendergraph.cpp | Preserve backend choice, validation, pipeline caches and capture synchronization. The pipelined frame has capture and world guards. Evaluate async compute, heap aliasing, parallel preparation and batching independently with GPU timestamps, CPU submit time and memory. Remove forced slow paths only after checking resource lifetimes. | 3 |
| Visibility and geometry · visbuffer.cpp, visbuffer_skin.cpp, clusterpagepool.cpp, renderer_settings.cpp around line 670 | Landscape visibility buffer defaults off, movable and tree on. The extra environment reads here identify the setting source for logging. Reuse the resolved source if changing this code. Preserve alpha-tested leaves, skin, landscape and non-mesh-shader draws until coverage matches. Compare software thresholds, Hi-Z, binning and BVH separately. | 3–4 |
| Streaming and LOD · [resources_textures.cpp](../../../Jivat/common/resources_textures.cpp), meshlevels.h, clusterpagepool.cpp | Keep memory budgets, missing mip handling, cold starts and recovery after a teleport. Consolidate heuristic overrides only after comparing peak VRAM, mip arrival and stalls. A low-memory device can require different limits. | 4 |
| Sun and local shadows · [renderer_settings.cpp](../../../Jivat/common/graphics/renderer_settings.cpp#L372), vsmlampshadow.h | VSM, ray queries and conventional shadow maps have different prerequisites. Metal starts with VSM off. Preserve real lamp hard, PCSS and stochastic modes during study cleanup. The stochastic override has precedence over the soft selector and can also disable a selected mode. Migrate those cases before consolidating selectors. | 1, 4 |
| Fog and sky · [volumetriclights.h](../../../Jivat/common/graphics/volumetriclights.h#L26), renderer_sky.cpp, renderer_fogsky.cpp | Compact selects width 160 with VSM, radial fog, RGBA16F storage and 16 KiB shared memory. Quality selects 256 in the same algorithm. Retire that forced size if matched views show no useful gain. Keep automatic non-grid fog and instanced lamps where prerequisites fail. Preserve explicit failure for unsupported forced modes. Grid 0, local lamp participation, cloud rendering and bench density are distinct controls. | 4 |
| GI, ambient occlusion and reference rendering · [settings.cpp](../../../Jivat/common/settings.cpp#L52), shaders.cpp lines 725–750, renderer_gi.cpp, renderer_eye.cpp | Probes are requested by default on discrete ray-query devices. Both GI paths need an RT scene. IrrC has less restrictive format and texture requirements. Consider removing IrrC only after mapping devices unique to it and comparing interior leakage, exposure, specular and cost. Preserve GI off, contact AO and reference captures. Test cloud shadows and path tracing separately. | 5 |
| Reflections · [reflections.h](../../../Jivat/common/graphics/reflections.h#L199), renderer_reflections.cpp | Keep automatic selection and SSR or sky for missing ray queries or environment settings. Compare forced hybrid against automatic on off-screen objects, wet floors and water. Retire hybrid only if no distinct benefit survives, including with probe GI. | 5 |
| Temporal resolve and AA · renderer.cpp, renderer_post.cpp, taa.cpp | Native TAA and reduced resolution TAAU share controls. Device temporal upscale requires device support. Preserve non-temporal CMAA2 while non-TAA configurations depend on it. Audit MetalFX spatial and temporal separately at equal internal resolution. | 2, 5 |
| Post and display · renderer_post.cpp, grading.h, tonemapping.h, motionblur.h | Keep display calibration, readable UI, motion comfort and deliberate art choices. Move look development and exposure diagnostics to bench use where needed. Check bloom, HDR precision, DOF, blur, grading and adaptation together in dark-to-bright transitions. | 2–3 |
| Terrain, surface shading and water · parallax.h, displacement.h, watermaterial.h, riverflow.cpp, waterfalls.cpp | Displacement affects geometry and silhouette. Parallax can cover other materials. Separate water shading from river flow, shore masks and flipbooks. WATER_V2 appears in one test and two scripts. Verify old assets, missing maps, underwater views, seams and reflections before retiring a material branch. | 4 |
| Vegetation · grass/grassdiag.h, foliageauto.h, treeboughrender.cpp | Separate diagnostic masks from content and distance bands. Compare old draw ordering, whole cells and unsplit blade shading against current draws. GRASS_ORDER and GRASS_PLAIN have test references. Preserve wind, interaction, LOD transitions and authored species. | 3–4 |
| Characters · hair/hairlod.h, hair/hairrenderer.cpp, clothgpu.cpp, skinsss.h | HAIR_V2 appears in two tests. Verify legacy heads, attachment, wetness, OIT, motion and beard color in fog before removing old coverage. Cloth simulation and skin deformation need separate compatibility checks. Exclude animation behavior from this cleanup. | 4 |
| Effects and overlays · pfx/, worlddecals.cpp, hearthfire.h, inventoryrenderer.cpp, itemview.cpp | Trace actual emitter and asset support before retiring a CPU or GPU route. Preserve transparent sorting, decals, window glow, inventory previews and overlays. Check particles through fog and preview rendering without a world camera. | 4 |
| Diagnostics · [testbench_camera.cpp](../../../Jivat/common/testbench_camera.cpp), phase7opt.h, giopt.h, grass/grassdiag.h | Keep counters, dumps, reproducible camera controls and live isolation used by tests. Prefer one existing bench command for a recurring experiment. Remove stale study logic and distinguish run-time overrides from cached startup values. | 1–3 |

## Plan and log

Each step can span several independent PRs. Keep each PR to one decision. A negative comparison ends that removal proposal.

1. **Remove five lamp study overrides first.** Target `JIVAT_VSM_LAMP_{TAA,TAPS,FLOOR,CENTRE,EXP}`. The [original study](../2026-11-04-lamp-pcss/step-2d-why.md) documents leakage and residual noise. None of the five has an exact test, script or workflow hit in the inventory. Preserve the historical recipe with its revision. Check private bench callers before removal. Trace [initialization](../../../Jivat/common/graphics/renderer.cpp#L108), renderer.h, renderer_lighting.cpp push layout, renderer_post.cpp history and [light.frag](../../../Jivat/shader/lighting/light.frag#L284) together. TAA alone requests lamp sample rotation through setTaaFrame. The other four can force the study pipeline. Preserve the independent frame counter for hashed alpha on hair. Update the [character](../../../docs/features/engine-characters.md#L19) and [shadow](../../../docs/features/engine-physics.md#L79) entries plus the [current graphics plan](../../../docs/graphics-plan.md#L20). The historical EXP=still,own combination includes an own token absent from the current six-token parser. Keep stochastic sampling, stats, narrow threshold and reference modes intact. Verify identical default contact shadows, probe counters and movement under a lamp with TAA on and off.
2. **Reduce temporal tuning.** All 14 `JIVAT_TAAU_*` names lack exact hits in the scanned consumers. Start with the 13 numeric overrides other than ANTI_FLICKER. Preserve current coefficients and clamps for supported inputs. Keep the existing INI anti-flicker control pending a separate decision. [Resolve inputs](../../../Jivat/common/graphics/renderer_post.cpp#L909) include native TAA users of clip trust and movement speed. Test native and reduced resolution, disocclusion, foliage, thin edges, camera cuts and still frames. Treat UPSCALE_JITTER_SIGN as a separate Metal-only study. Confirm the convention on Metal before removing it.
3. **Retire proven slow branches individually.** Start with GRASS_OPT, VSM_SUN_EARLY_OUT and MOTION_BLUR_ADAPTIVE in phase7opt.h. All three default on in the helper. Check live setters and INI consumers even though all three environment names have zero inventory hits. [mesh_impostor_test.cpp](../../../Jivat/tests/mesh_impostor_test.cpp#L1757) exercises all three setters and [compares sun early-out](../../../Jivat/tests/mesh_impostor_test.cpp#L6235). Retain that comparison until an equivalent reference check exists. Compare each off path with the default on dense grass, sun shadow boundaries or a fast pan respectively. Then assess grass draw studies, GI dispatch, visibility optimizations and frame scheduling. Keep a variant with a reproducible supported-device win.
4. **Collapse selectors and compatibility paths only where coverage matches.** First compare automatic compact, forced compact and grid off on the port and dawn views. Verify the default without overrides and the non-VSM route before retiring any forcing option. Next handle lamp selector precedence, geometry, material generations, vegetation, streaming and character paths in separate changes. Migrate scripts and saved settings first. Keep capability checks when a forced selector disappears.
5. **Decide large alternatives last.** For IrrC, hybrid reflections and device upscalers, document supported devices, unique content, visual failures, timings and memory versus automatic selection. Keep the alternative if evidence is missing or it serves an uncovered case. Remove an obsolete path through settings, allocation, dispatch, shader registration, build targets and tests in the same change. Recount the clean build outputs.

### Acceptance for each removal

- Record effective settings, source revision, device, backend, resolution, scene, weather, camera route, warm-up and run budget before measurement. Check CLI, INI, environment, menu, dynamic bench setters and external launch scripts. Preserve documented precedence or agree on a migration. Avoid reassigning saved enum numbers.
- Compare matching stills and moving sequences. A settings-only change should preserve the default output under deterministic inputs. For noisy effects compare repeated baselines. Reject new leaks, missing geometry, ghosting, flicker, color shifts or stalls.
- Time without capture on the same route in both orders. Record frame and affected GPU pass median, p95 and peaks, CPU time and peak memory. Investigate differences beyond repeat variation. The 8.33 ms goal covers the entire frame. Include Windows Vulkan and Mac Metal when selection differs and exercise affected DX12 or unsupported-feature cases where relevant.
- Run the project checks, relevant scenario and standalone island for platform changes under approved budgets. Update the [registry](../../../docs/features.md), [map](../../../docs/map/engine-render.md) and current instructions. Retain historical reports. Revert the isolated change if a required use case regresses.

## Limitations and inventory method

The inventory is a snapshot, not an execution trace. Count distinct quoted JIVAT names in C++ sources and headers under common/graphics, common/resources_texture* and selected device, profiling, command-line and resource controls in common and game. Ignore text after double slashes. Group by primary topic. Include direct literal Settings::get calls and paired envOrIni helpers in graphics, the listed commandline.cpp arguments and selected testbench_camera.cpp commands. Locations include logging, repeated reads and helper arguments. For each environment name count distinct text files with a whole-word match in Jivat/tests, scripts and .github respectively. Blank columns are unmeasured.

This excludes dynamically constructed names, other configuration readers, some bench families, external launchers, driver internals and indirect references through C++ identifiers. Historical reports can contain old commands. No hit proves only absence of a literal in the scanned roots. The review does not certify device parity, runtime reachability of every shader, or performance savings. The original inventory used no game runs.

## Implementation and checks

### Steps 1 and 2, 2026-12-24

Removed the five lamp study options and 13 numeric TAAU overrides listed above. Old overrides are ignored. Default PCSS retains its per-pixel pattern. The stochastic shader still rotates samples with TAA. The probe now measures the fixed pattern even if the configured production mode is stochastic. Its push block ends at byte 24 after origin, mode, stamp and narrow threshold. VSM statistics, the truth reference and the hard and flat study modes remain available.

Native TAA and TAAU use their push defaults in renderer_post.cpp. The upscaler keeps a 20% full-history sample share, static and motion box scales of 3 and 20, and a depth tolerance of 0.01 only with valid history. History sharpening still varies with resolution. Keep `[INTERNAL] taauAntiFlicker`, `JIVAT_TAAU_ANTI_FLICKER`, scale, mip bias and AA selection. The inventory is historical. Subtract 18 environment names to compare this change against that snapshot.

- Mac M1 Pro build, gothic-taa-test (16,436 assertions) and gothic-material-texture-test --vsm (824 assertions) passed. All eight VSM lamp SPIR-V modules validated. Compared hard, stochastic and PCSS with and without material maps using spirv-diff after dead-code cleanup, specializing the old PCSS lamp rotation input to its production value of false. All six matched. The two diagnostic modules intentionally changed.
- A local C++ comparison extracted scalar parameter initialization from both versions of drawTaa and drawTaau. The native, prepare and upscale blocks matched byte for byte across 96 combinations of input width, history validity, anti-flicker and reactive mask. Unchanged matrices, jitter and projection offset were excluded.
- Reproduction artifacts stay under `.bench-out/render-audit/` in the task worktree. The baseline uses the same local fog and hair changes as the candidate. Keep the two builds separate from main when interpreting results.

### Windows comparison

RTX 3080, Vulkan, 2560×1440, stock PCSS, VSM, compact fog, ray queries and async compute off, 120 FPS cap. Baseline native, baseline upscale, candidate upscale, candidate native. Four views (harbour wall, hero by the harbour lamp, iron bars, backlit pines) in both directions. Each stop had 8 seconds of warm-up and a 5.5 second sample. Captures followed the samples. Each timing below is the unweighted mean of eight segment medians or eight segment p95s in milliseconds. Use GPU timestamps for the rendering cost. Frame intervals also include game simulation, scheduling and pacing.

| Mode | Valid intervals before / after | GPU | GPU p95 | Point lights | AA including prepare | Frame interval p95 |
|---|---:|---:|---:|---:|---:|---:|
| Native TAA | 4318 / 4963 | 7.038 → 7.250 | 7.909 → 7.559 | 0.935 → 0.868 | 0.167 → 0.170 | 14.967 → 10.584 |
| TAAU from 1920×1080 | 5272 / 5273 | 5.377 → 5.300 | 5.710 → 5.629 | 0.580 → 0.527 | 0.275 → 0.275 | 9.268 → 9.163 |

The first native pair showed a 3.0% GPU increase. In the pines the GPU median rose from 8.83 to 9.36 ms while the pooled grass pass rose from 2.38 to 2.70 ms. The candidate ran hotter and at lower clocks. A cluster of long CPU frames in the first forest sample included a 324 ms interval with 8.73 ms of GPU work. This distorts FPS. In the first TAAU hero sample the point-light p95 rose from 0.512 to 0.866 ms, concentrated near the end. On return it fell from 0.513 to 0.466 ms. Neither native hero sample repeated that increase.

Compared 13 pairs per mode including three camera angles and a cut followed by a settled view. Mean absolute RGB differences were 0.56 and 0.57 on an 8-bit scale for native and upscale. Full-size crops and paired views showed no new visible shadow leaks or loss of hair, chain or foliage detail. Flame and sky motion vary between runs. The optional harbourtorch command from an earlier capture fixture was unavailable on both builds. The hero views use the lit wall-side lamp without a separate handheld torch. The sampled frames cannot rule out brief flicker. No TAA-off gameplay or Metal performance claim is made.

Local evidence under `.bench-out/render-audit/` includes audit.bench, series.log, per-run frameprofile CSV files, summary.json, N-views.jpg, U-views.jpg, paired motion sheets and full-size detail crops. Raw outputs stay out of Git.

### Reverse-order native control and conclusion

Repeated native resolution without captures, candidate first at 38.09 °C, then baseline at 47.38 °C after 78 seconds of cooling. Same binaries, views, waits and sampling windows. The unavailable handheld torch command was omitted. The two approved extra runs brought the total to six comparison launches and one standalone island. Initial handoffs in the Windows queue failed before launching the game. The successful series waited 266 seconds for a free stand before the first launch, then started each following step without an additional queue wait.

| Mean of eight segments | Baseline | Candidate |
|---|---:|---:|
| Valid consecutive frame intervals | 4569 | 5111 |
| GPU median, ms | 7.105 | 7.126 |
| GPU p95, ms | 7.501 | 7.441 |
| Point lights median, ms | 0.940 | 0.848 |
| Native TAA median, ms | 0.168 | 0.168 |
| CPU encode median, ms | 2.482 | 2.134 |
| Frame interval p95, ms | 12.479 | 9.402 |

Across the control route the 0.3% GPU difference is smaller than the typical 1.3–1.5% forward-to-return variation. The maximum frame interval was 31.54 ms before and 22.64 ms after. The 324 ms stall did not recur. CPU load differed between runs, so these results do not establish an FPS improvement.

The forest remains an exception. Its GPU median averaged 8.906 → 9.146 ms, above the 8.33 ms frame target on both builds. The grass pass alone averaged 2.397 → 2.645 ms across the two medians at 200 median draws each. It increased in both native pairs. The TAAU pair did not reproduce that increase. The Windows executables contained byte-identical copies of all 17 grass and six TAA-prefixed shader modules. Of 933 current modules, 927 matched both executables and the remaining six were lamp shaders. This rules out changed grass bytecode but does not explain the timing difference. Track the forest separately before making a broader performance claim. Raw control inputs and measurements are in repeat.bench, control.log, AuditAR and AuditBR under the same evidence directory.

Project checks passed (183 tests). The standalone island passed 835 program assertions and 900 frames without forbidden paths or failures.

## Forest grass cost

### How it works now

The GPU label `Grass` includes blades, flower meshes, ferns, cattails and distant cards. Placement groups plants by mesh before square and rank so each draw has a single topology per LOD. At load time [FloraMeshIndices](../../../Jivat/common/graphics/grass/grassfloramesh.cpp) copies original vertex indices in triangle order and skips whole padding triangles. Direct and indirect draws use the same range. The upper bits of each index identify the packed plant. The lower 21 bits address the original vertex directly, within the loader limit of two million vertices. The shader receives the mesh number in the draw constants. Plant placement, distance thresholds, triangle winding, wind and shading are unchanged.

The old sequential index buffer gave every triangle corner a distinct vertex ID. On the local pack the second fern LOD had 12,282 slots including 6,960 padding entries and 5,322 real corners referencing 1,714 distinct vertices. The GPU can now reuse transformed vertices within its cache. The triangle counter excludes omitted padding for all ten meshes. Splitting flowers by mesh can increase the draw count, including for distant cards. There is no separate runtime toggle. Use `grass flora off` to isolate all botanical plants and `grass flora default` to restore them. The existing `gothic-grass-test` checks both LODs across all pack sizes.

### Plan and log

Compare the pre-cleanup binary A, cleaned binary B, fern and cattail trial C and fully indexed binary D on the same RTX 3080 with native 2560×1440 TAA. Start each run at or below 48 °C, wait for the full grass ring and hold the forest camera. Capture outside timing windows. Use the same seed and clock, with a second view and a return to the original camera. The two pine samples bracket the diagnostic switches. Compare per-window medians in milliseconds and inspect both stationary and moving images. Local evidence lives in `.bench-out/grass-cost/`.

| Build | Pines Grass | Pines GPU | Spruce Grass | Spruce GPU |
| --- | ---: | ---: | ---: | ---: |
| A · before renderer cleanup | 2.664 | 9.064 | 3.070 | 8.969 |
| B · after cleanup | 2.686 | 9.123 | 3.130 | 9.166 |
| C · index ferns and cattails only | 2.642 | 8.998 | 3.066 | 8.974 |
| D · index all ten species | 1.199 | 7.413 | 1.357 | 7.062 |

Pines values average the medians of both visits. The earlier 0.247 ms difference shrank to 0.022 ms in the isolated A/B comparison. Even A exhibited the higher timing on this route. The cause of the earlier gap remains unresolved. Several unrelated passes also showed jumps of about 0.28 ms. GPU timestamps alone do not identify their source.

B spent 2.571 ms on grass with rasterization suppressed and 0.694 ms with botanical flora removed. C still submitted the same nominal 5,886,418 triangles in the pines. The large cost was in the flower batches that shared a padded stride across different meshes. D brought the rasterization-suppressed time down to 1.105 ms and the flora-off control stayed at 0.692 ms. The pines retained 364,227 plants and blades with 3,619,203 nominal triangles. Spruce retained 353,465 with 4,247,501 triangles instead of 7,037,061. These counters omit partial-pack tails.

In the pines, B → D increased draw calls from 200 to 463. Median CPU encoding time went from 2.637 to 2.325 ms. Grass p95 fell from 2.997 to 1.461 ms and GPU p95 from 9.486 to 8.025 ms. The mean frame rate measured from frame starts rose from 110.0 and 107.9 FPS to 120.0 on both visits. Spruce rose from 108.2 to 120.0 FPS. The frame limiter caps throughput. The p95 frame interval still reached 9.06 ms in the pines, above the 8.33 ms frame budget. These results cover native TAA on one device. The indirect path shares range selection and compiled, but the game used direct draws.

Reviewed six paired captures including a camera pan and full-resolution foreground crops. No obvious missing vegetation, broken triangles or density loss. Images differ slightly with motion and TAA history. Mean absolute RGB differences were 0.72–1.28 on a 0–255 scale. See `compare-WoodD1.jpg` and `detail.png` in the local evidence directory, with B on the left and D on the right. The four runs used `wood.bench` and separate directories `WoodA1` through `WoodD1`. The start waits including cooling were 1, 90, 1 and 460 seconds. The C and D build slots took 10.6 and 93.2 seconds to acquire.

## Stage 3

### How it works now

Retired the three phase 7.1 environment overrides and their matching INI keys. The old settings are ignored. The numbered plan and inventory above remain a historical snapshot.

| Retired suffix after `JIVAT_` | Retired INTERNAL key | Production behavior and check |
| --- | --- | --- |
| `GRASS_OPT` | `grassOpt` | Grass shaders always use the validated integration and motion shortcuts. The CPU test still compares blade integration with a midpoint reference. |
| `VSM_SUN_EARLY_OUT` | `vsmSunEarlyOut` | Scene globals default to same-page reuse and the five-tap early exit. A dedicated GPU test scene clears the bit for its full 16-tap reference. |
| `MOTION_BLUR_ADAPTIVE` | `motionBlurAdaptive` | The gather uses 2–8 pairs based on speed. Only the GPU parity test forces eight pairs. Mode and strength are unchanged. |

Removed `phase7opt.h`, its startup log and per-frame overrides. The sun and blur references remain in the existing shaders so parity tests exercise the production pipelines. The grass flag and its shader branches are gone. The next group in the plan (vegetation studies, GI dispatch, visibility and scheduling) still needs individual evidence.

### Plan and log

Use the indexed-flora build D from the forest study as the baseline. Compare one disabled optimization at a time against the baseline. Then compare the cleaned binary to the same baseline. The route covers dense forest, a second patch of vegetation, a sunlit wall and two pans. Time each segment separately from image capture. Check the original forest again after the pan. Scripts and raw evidence stay in `.bench-out/stage3/`.

The Apple M1 Pro run of `gothic-mesh-impostor-test --gpu` passed 92,772 assertions. Sun MAE and maximum error were both zero. Blur maximum error was zero for still and fast pixels, with 0.0982/255 mean absolute error for slow pixels. The grass test passed 23,157,301 assertions. The selected project checks passed in groups of 79, 67 and 37.

### Remaining candidates

- Grass ordering and split blade shading have explicit fallback checks in `grass_test.cpp`. Retain them pending a separate comparison of overdraw and coverage with the newly indexed plants.
- `renderer_gi.cpp` uses direct dispatch when the active-probe buffer is empty. A run with ray queries off cannot validate that fallback or prove indirect dispatch always wins.
- `renderer.cpp` gates two-pass Hi-Z on paged visibility and disables it for a tree history request. Keep the single-pass route for that use case.
- Async compute requires a device queue, cloud shadows and a compatible capture mode. Keep serial scheduling for devices and modes that lack those prerequisites.

### Windows comparison, 2026-12-25

Budget of six launches on the RTX 3080 with Vulkan. Runs 1–4 use the same pre-cleanup binary, run 5 uses the cleaned worktree on `dcf16a0ef`, and run 6 checks the standalone island. Each game run uses the same fixed content, native 2560×1440 TAA, VSM, motion blur strength 1, no ray tracing, no async compute, no dynamic scaling, dry weather and seed 73013. The route in `stage.bench` warms up for 12 seconds and waits for the grass ring. It visits the pines at 19:30, a second forest view, the grille interior at 15:00, a pan in both directions, the grille again and finally the pines. Screenshots are outside timing windows.

| Scene | GPU ms before → after | GPU p95 ms | Frame interval p95 ms | CPU encode ms | FPS |
| --- | ---: | ---: | ---: | ---: | ---: |
| Pines | 7.378 → 7.394 | 7.807 → 7.771 | 9.040 → 8.954 | 2.243 → 2.244 | 120.0 → 120.0 |
| Second forest view | 6.992 → 7.001 | 7.181 → 7.187 | 8.922 → 8.948 | 2.230 → 2.244 | 120.0 → 120.0 |
| Grille | 8.933 → 9.023 | 9.232 → 9.217 | 10.428 → 10.507 | 2.413 → 2.576 | 109.9 → 109.8 |
| Pan | 8.891 → 8.908 | 9.592 → 9.519 | 10.470 → 10.623 | 2.518 → 2.671 | 110.2 → 108.5 |

Times are per-window medians unless marked p95. Repeated visits have equal weight. FPS comes from frame start timestamps. The mean of six GPU medians rose 0.48% (8.085 → 8.124 ms), with mean GPU p95 8.475 → 8.447 ms. Peak GPU time fell from 10.602 to 10.228 ms and peak frame interval from 24.048 to 21.443 ms. Both runs reported 3,865 MiB peak device memory and 1,905 MHz median active SM clock. The grille and pan already exceeded the 8.33 ms target before cleanup. There was one run per configuration, with no reverse binary order. A small performance change cannot be ruled out.

| Individual pass, ms | Baseline | Optimization off | Cleaned | Baseline → cleaned p95 | Baseline → cleaned peak |
| --- | ---: | ---: | ---: | ---: | ---: |
| Grass, pines | 1.169 | 1.184 | 1.167 | 1.178 → 1.176 | 1.480 → 1.475 |
| DirectSunLight-VSM, grille | 0.302 | 0.435 | 0.303 | 0.308 → 0.306 | 0.762 → 0.552 |
| MotionBlur-gather, pan | 0.237 | 0.493 | 0.239 | 0.257 → 0.258 | 0.259 → 0.513 |

The log confirmed each disabled setting independently. The older grass path showed little difference. Full sun filtering also cost more outdoors (0.261 → 0.346 ms in the pines). The cleaned pan had one gather sample above 0.3 ms out of 369. Its median GPU frame rose 0.017 ms while CPU encoding rose 0.153 ms. This does not isolate a cause for the 1.7 FPS change. On the second grille visit GBuffer rose 0.240 ms while the sun pass rose 0.001 ms.

Five stationary image pairs differed by 0.033–0.463/255 mean absolute RGB error. Plant counts, triangles and draws matched exactly. No visible loss of vegetation, shadow detail or grille edges in seven pairs and native crops. The two pan frames differed by 1.896 and 7.322/255. The latter was offset by 4–5 pixels in three sampled regions. These captures support visual inspection only. The Mac fixture provides aligned motion blur comparisons. Two frames cannot exclude intermittent flicker.

Evidence in `.bench-out/stage3/` includes CleanA3 (baseline), CleanG3, CleanS3, CleanM3 and CleanZ3 (cleaned), matching JSON summaries, `compare-CleanZ3.jpg` and `detail-CleanZ3.jpg`. The control waited 104 seconds. Contention and cooling delayed the second launch by about 13 minutes. The last four cooldowns inside the queue slot took 61, 73, 91 and under one second. Build and island slots each took about 11 seconds to acquire.

The sixth launch passed the standalone island with 835 program assertions and 900 frames, exit 0 and no failures. Evidence is in `.bench-out/grid/island-stage3/` and `.bench-out/stage3/island.log`. The final worktree test selection passed all 196 tests (79, 67, 50).
