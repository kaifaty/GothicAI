# Reproducible performance measurements

## How it works now

`scripts/perf.sh` collects a separate `Jivat/build-perf` with optimization
`RelWithDebInfo`, `JIVAT_ENABLE_FRAME_PROFILE=ON` and
`JIVAT_ENABLE_APP_CADENCE=ON`. The usual build of the game does not change.
The test bench starts fresh `NEWWORLD.ZEN`, sets seed and time of day, turns off
 `zMaxFps` limiter, leaves `view full` and turns off overlay. Video,
screenshots and time-lapse unloading of the interferences are not recorded.

The frame cycle in `MainWindow::render()` is first blocking waiting `fence[cmdId]`,
then, once, call `tick()` → `SimulationStep::finishStep()` and record it,
send and show the frame. Only reused slots are expected:
 `Resources::MaxFramesInFlight` pipeline is saved, CPU is preparing the next one
parallel GPU.  `fence_poll` zone now includes this waiting;
occupied fence no longer causes idle tics and `finish_step` with output
`FenceBusy`. `dt` calculated after waiting as time from past tick,
with the same 5 and 50 ms. The shooting is still done immediately after
`finishStep`, before the slot resources are released; `filming()` finish
 `Outcome::Capture` without sending a frame through the window.  `cadence` watch and fixed watch
 `TestBench::frameDt` step does not change.

Set `JIVAT_FRAME_PROFILE` to an output path to enable the [frame recorder](../Jivat/common/frameprofile.cpp).
Leave it unset to disable recording. The recorder reuses 512 slots. A worker scope,
recording context or GPU submission holds its slot until completion. Callbacks after
shutdown are safe. Before reuse, the render thread writes a completed snapshot to
a buffered temporary file. An index keeps the output in attempt order even if
callbacks finish out of order. The main and GPU CSV files are written at shutdown.
[Streaming samples](../Jivat/common/testbench_report.cpp) go directly to a
buffered `streaming.csv` while the bench runs. Paired worlds sum landscape
cells, transitions, publications, releases and page pools across both maps.
The shared queue, VOBs and textures count once. Earlier paired captures
reported only the starting map for the landscape columns.

Allow temporary space for snapshots alongside the output on Windows and in the
system temporary directory on Unix. A long run can use about 1 GiB for 262,144
attempts plus any GPU pass labels. Disk stalls can affect frame intervals. The
recorder increments `overflow` if all slots are busy, a scratch operation fails
or the attempt limit is reached. Discard incomplete profiles.

GPU callbacks store one copy of each distinct pass type and label per recording.
The CSV retains the original strings, submission order and 64-bit counters.
Each recorded pass still consumes memory until exit. When comparing working sets,
match the number of captured passes and separate profiling overhead from game data.

Each timing zone uses two 32-bit atomic counters for elapsed time and calls.
One 64-bit atomic stores both time bounds as 32-bit nanosecond offsets from the
attempt's start. For long intervals or sums that wrap,
the recorder allocates extra storage for that attempt. CSV timestamps stay absolute
and elapsed sums include overlapping workers. NPC animation counters store only calls
and elapsed time. The standalone `gothic-frame-profile-test` checks timestamps, overflow
and late callbacks in separate runs of 25,000 and 262,145 attempts.

The `parallel_animation` zone is divided into postures NPC (`animation_npc_pass`)
then the scorching of the head, and the scorching of the (head
zone), `melee_shadow`, `melee_contacts`, `interactive_animation`,
`logical_body_sync`. Passage is on a `Workers` bullet: the flow takes on the
`JIVAT_WORKERS_GRAIN` elements (by default 64, permissible 16…1024;
128 gives the same number of)streams, flows no more `Workers::maxThreads()`,
arrays up to 128 of elements are considered on the caller stream. Passage leaves
 NPC cycle plan (`common/world/animationtail.h`): cycles do not read NPC,
do-nothing.  `npc_tail_shadow` and `npc_tail_logic` counters – how many
NPC passed the cycle of shadow bodies and reconciliation of logical bodies, `npc_tail_full` — 1, if
plan in the frame is outdated (impact window, animation NPC on the main stream after the
the cycles) to the end of the frame went on all NPC.

Inside `world_logic` cycles outside NPC ticks have zones `npc_pre_tick`
(simulation levels, order checks and fighters tags in one aisle), `npc_sort`
(only in case of violation of order,) `npc_policy` (policy and `npcNear`),
`collision_zones`, `interactive_tick`, `triggers_tick`, `npc_tick_near` and
`npc_perception`. Zones `npc_full_tick`, `npc_simplified_tick`, `prepare`, `sync`
persist. The clock is around cycles, not every cycle NPC. Counters
`npc_simplified_ticked`  `npc_simplified_deferred` — NPC level Simplified,
squabbling and squandering in the frame of the distant NPC
([rule](world-streaming-npc.md#long-distance-tick-frequency-npc)),
`npc_simplified_native` — NPC  Simplified level on the native path
(`usesSimplifiedMovement()` falsely).

Simulation levels, array order checks and fighters tags are performed by one
pass-through NPC. Levels are assigned according to the previous rules;
`refreshMeleeFighter` both parties are involved before any movement.
Politics and `npcNear` are calculated after tics and triggers: they can change
 NPC and the position of the hero. Preparation and synchronization of physical bodies
they are all over NPC as before. The order of the drained passage shall be checked on
actual NPC in the `gothic-body-watch-test` (`preTickOrder`).

| Place | Scenario | The load |
|---|---|---|
| `market` | `scripts/bench/perf-market.bench` | horinis market by day, traders and passers-by |
| `market-walk` | `scripts/bench/perf-market-walk.bench` | same market on the move: hero comes, camera follows; single-place with a moving camera |
| `harbour` | `scripts/bench/perf-harbour.bench` | harbor, water, ship and city |
| `harbour-night` | `scripts/bench/perf-harbour-night.bench` | the same place of the harbor at midnight: lights, braziers and light layer of objects |
| `house-night` | `scripts/bench/perf-house-night.bench` | house at the market in 22:05: facade from the square, openings of the basement large, shop and hotel floor from the inside; the price of window glow and the condition of houses – the difference between content with and without masks and records at home |
| `forest` | `scripts/bench/perf-forest.bench` | road outside the city, long-distance drawing and vegetation |
| `interior` | `scripts/bench/perf-interior.bench` | interior with local light sources |
| `combat` | `scripts/bench/perf-combat.bench` | eight fighters next to the hero, physics and animation |
| `player` | `scripts/bench/perf-player.bench` | market, a lit harbour street at midnight, forest road and a fight as the game's own camera behind the hero sees them; the orbits of the rows above can put the camera in a bush, a house or behind a wall |
| `shot` | `scripts/bench/perf-shot.bench` | frames for comparison of settings: two perspectives of the market, forest, interior |
| `face` | `scripts/bench/perf-face.bench` | the hero’s face is large on the market during the day: the price of hair, eyebrows and eyelashes of your head, run with its content (`PERF_ENV='JIVAT_CONTENT=…'`) |
| `face-far` | `scripts/bench/perf-face-far.bench` | head of the hero with 1,2, 3, 7 and 15 m ibid.: the price of strands when the head is small in the frame; after each view |
| `grass` | `scripts/bench/perf-grass.bench` | the price of the blades themselves piece by piece on four standing meadow species: the view as is, then `view-N-vertex` (`grass parts 32768`: grass blades pass the top stage and go beyond the screen) and `view-N-hidden` (`grass parts 128`: discarded at the beginning of the top stage); read `Grass` in `gpu_passes`, run with meadow content and `JIVAT_GPU_PASSES=1` |
| `grass-track` | `scripts/bench/perf-grass-track.bench` | price of 5 and 1 track material from `perf-meadow`: read `GBuffer.mean_ms` in `gpu_passes`, from the full view subtract `-noroad` for the price of the material or a sample with one part off for its contribution; run the road with content and `JIVAT_GPU_PASSES=1` |
| `trees` | `scripts/bench/perf-trees.bench` | price of forest from spruce A: inside, with 30, 100 and 300 m and passage through the forest; run with `scripts/content/fir_set.py forest` (`PERF_ENV='JIVAT_CONTENT=… JIVAT_GPU_PASSES=1'`) set, all variants with one application — [`tree-cost/run.sh`](../reports/engine/2026-11-16-modern-trees/tree-cost/run.sh), [note](../reports/engine/2026-11-16-modern-trees/tree-cost.md) |
| `rock` | `scripts/bench/perf-rock.bench` | wall by the road south of Akila Farm, `road-3` view of rock material, and bundles of grass by the camera, `ledge-near` view: the price of its material rocks and living foliage, run with a set (`PERF_ENV='JIVAT_CONTENT=…'`) |
| `temple` | `scripts/bench/perf-temple.bench` | temple in the troll lands at midnight, 48 wall torches with a static 700–900 lamp: hall, torch in 3 m, torch with two behind the opening, torch on the frieze; kit-comparison — `scripts/perf-content.sh A B temple` |
| `xardas` | `scripts/bench/perf-xardas.bench` | xardas Tower at midnight, 23 wall torches of the first scene: start room with two torches in 5 m, entrance passage with three, lower hall, staircase torch in 1,3 m; price of the model and the torch fire, comparison of sets — `scripts/perf-content.sh A B xardas` |
| `fires` | `scripts/bench/perf-fires.bench` | fire of fires, roasting and hearths: fire of the port at midnight with 4 m (flame, smoke, marsh), it is also at noon with 2 m, the brazier of the city at midnight, a wide fireplace of the upper quarter with five lights; kit-comparison — `scripts/perf-content.sh A B fires` |
| `firerain` | `scripts/bench/perf-firerain.bench` | fire rain in the meadow east of the tavern, four 8 drops with impacts and fire on the grass: all the rain with 18 at night, the hero at night, all the rain during the day, camera inside the rain with a look up; kit-comparison — `scripts/perf-content.sh A B firerain` ([note](../reports/content/remaster/magic-fire/rain.md)) |
| `crops` | `scripts/bench/perf-crops.bench` | lobart field bread at noon: from the edge of the field, with 15 m on top, inside the rye and at the edge of the strip;  `scripts/content/crop_field_set.py` set price, comparison of sets — `scripts/perf-content.sh A B crops` ([note](../reports/content/2026-11-19-crop-fields/README.md)) |
| `itemfx` | `scripts/bench/perf-itemfx.bench` | effects of objects at midnight: Xardas's launch room (7 live effects closer to 40 m), slope at the exit of the city to the forest (10), stress from 24 objects with an effect in 3 m from the hero at the tavern, the hero with a strained fire bow at three stuck fire arrows; price — `PERF_ENV_A='JIVAT_ITEM_EFFECTS=0' scripts/perf-content.sh S S itemfx` ([note](../reports/engine/2026-11-19-item-effects/README.md)) |
| `crops-onar` | `scripts/bench/perf-crops-onar.bench` | bread of the northern field of Onar, 12 thousand items set: southern edge, with 15 m, inside the rye, the whole field from the upper edge; kit-comparison — `scripts/perf-content.sh A B crops-onar` |
| `crops-game` | `scripts/bench/perf-crops-game.bench` | rye of the northern field of Onar with the game camera behind the hero: the middle of the field in both directions, the western and upper eastern edges; run with a set where rye stems (`PERF_ENV='JIVAT_CONTENT=… JIVAT_GPU_PASSES=1'`), a pair - with `JIVAT_GRASS_GPU_CULL=0` |

`player`, `shot`, `face`, `face-far`  `rock` is not included in the default run. `shot` shoot off PNG `market-a`, `market-b`,
`forest`, `interior` to the replay folder with `ui on`: the frame goes to the screen,
so at a reduced resolution, it's already stretched with an apskayler. Foresights
 8 seconds give the same kind of frame time.

After teleport, the world warms up 10 seconds on the usual hours of play
(`cadence normal`). Then there are four fixed angles on 8 seconds.
 `perf sample perf-<место>/view-<номер>` command marks frame attempts through
`FrameProfile::sample`, `perf stop` finish. Teams available in
`common/testbench.cpp`; the work of the profiler and the usual scripts does not change.

### Water and actor timings

For the [whole-water budget](../reports/engine/2026-12-water-architecture/gpu-plan.md), sum `water_contacts`, `water`, `water_setup`, `water_prepare` and `water_record` in each frame before taking percentiles. This is a conservative sum of timed CPU scopes. It includes waits inside them but does not measure total worker CPU time. The nested `water_visual`, `water_foam`, `falls_skin`, `shore_map` and `river_map` timers explain the cost. Within `water_setup`, `water_basins` isolates the waterfall system update from scene bindings. Within `water`, `water_impact_jobs` measures wall time from dispatch through the join of ray and drift jobs, including caller work. The `water_task_ns` counter sums elapsed times of drift and static ray tasks, including caller participation. This work overlaps and is already included in `water`. Use `water_hits`, `water_flying` and `water_steps` to separate impacts, continued flight and double steps. GPU timing includes the three particle dispatches, all draws, underwater effects and the reflection filter. Compare shared depth and scene passes separately against a dry control.

For the GPU particle path, `falls_sources` counts input records. `falls_scratch_bytes` and `falls_output_bytes` report the allocated capacities of the current `falls_slot` before the three dispatches. For a peak estimate sum the high-water marks by slot, keeping geometry, profiles, upload buffers and render targets separate. An absent dispatch does not free the slot.

The prefix pass records the actual layer starts in the last scan entry. Scatter writes the live particles consecutively in stable order. Each indirect draw starts at six times its particle offset, so the vertex shader can recover the base without a nonzero indirect first instance. Scratch and output each need at most four records per parcel, two per impact and one per patch or spray sample before allocation rounding. Compare the three layers in motion and check the slot peaks on both approaches to Bengar.

The river map worker returns the geometry revision used for rasterization. When the tile origin and revision still match, the renderer accepts that snapshot without collecting triangles again. A changed revision or another tile still requires the geometry comparison. Check `river_map_ns` during the return over the bridge with streaming enabled.

[Format 2 particles](../Jivat/shader/water/waterfall_expand.comp) use a shared read-only profile table, a frame-local snapshot and a stable three-layer prefix scan. The renderer issues three indirect draws without reading back the counts. Conservative lane and particle bounds exclude offscreen volumes. On mesh shader devices a [tile test](../Jivat/shader/water/waterfall_resolve.mesh) skips empty 32×32 regions with a one-cell halo for both filter footprints. Other devices use the full resolve triangle. Set `JIVAT_WATER_GPU=0` before world load to reconstruct particles on CPU. The CPU path also handles mixed or older formats, profile tables above 64 MiB and batches above 262144 inputs. The [reflection mask](../Jivat/shader/water/water_reflection_mask.glsl) selects the same representative pixel for tracing and reprojection using a single gather. Each mesh thread gathers a 2×2 mask block. A 4×4 group at full resolution and an 8×8 group at half resolution both emit an 8×8 target tile. Edge gathers clamp to the last texel. The trace skips sky evaluation for opaque screen hits, and temporal filtering reuses the centre tap. The fullscreen triangle remains available without mesh shading. The two raster levels retain the Karis filter and have separate timers. The switch affects particles only.

A world whose full surface loops fit within 192 MiB retains frames on first use. Bigger worlds and the 24-frame streaming mode still evict unreferenced frames. Clean slots upload only the surface header until the site changes or a contact modifies the coverage mask.

The [waterfall solver](../Jivat/common/graphics/waterfallstream.cpp) advances format 2 releases on a 120 Hz lane clock. It restores the full state for possible collisions, lake arrivals and visible particles. Redirected water stays in the simulation until it lands or settles. Independent rock queries and foam advection share the engine worker pool. Both finish before applying new impulses. Contact events and wave impulses still run in release order. Format 1 retains the original stepper.

For the [water CPU benchmark](../reports/engine/2026-12-water-architecture/cpu-plan.md), time obstacle collection, the complete stream update and buoyancy once per frame. Include wake time outside the update exactly once. The `water_ns` counter includes simulation and buoyancy. Obstacle collection has its own timer. Buoyancy is also part of physics. Report particle preparation separately and check the combined cost before accepting a speedup.

With Water V2 enabled, the engine keeps every fifth surface phase resident and reads up to 16 consecutive phases per background request. The 192 MiB per-world limit covers vertex and index payloads, including buffers still referenced by submitted frames. It excludes alignment, driver overhead, CPU pages, flow, spray and shared textures. Headless simulation skips graphics residency. `JIVAT_WATER_PRELOAD=0` caps the window at 24 phases. During frame profiling set `JIVAT_WATER_DELAY_READ=1` to delay each background request by 250 ms. Leave it unset for timing runs.

`falls_skin` includes surface preparation. `falls_upload` includes buffer allocation. `falls_read_ns` and `falls_check_ns` belong to a completed background page and can overlap other frames. `falls_wait` and `falls_miss` are legacy counters. Check actual frame intervals, uploads, wake and memory even when both are zero. `falls_resident_bytes` counts resident geometry and `falls_bytes` counts newly uploaded payload.

`falls_site_mask` marks candidate surfaces in range before frustum rejection. `falls_detail_mask` marks those at full temporal detail. `falls_phase` packs two 32-bit indices, first site low, second high. `falls_phase_extra` covers the third and fourth. With all three sites installed the order is Xardas, Greg, Bengar. Sum GPU passes by attempt before taking percentiles separately for each [route segment](../scripts/bench/water-bengar.bench). Keep the sampling runs separate from screenshots and video.

`falls_wake` measures historical replay at activation or a clock reset. A flat pool without historical collisions needs trajectory samples only at arrival and the final step. `shore_map` and `river_map` time the foreground updates. Each map allows one background rasterization using its own triangle snapshot. The foreground rechecks the tile and its geometry before publishing. Until then, the last published map remains in world coordinates. On first entry there may be several frames without a map.

`npc_faces` times the face pass. The `npc_far_*` counts classify Far2 actors reaching the pose update by forced update or estimated screen height (below 1%, 1–2.5%, larger). The frustum test does not measure occlusion. `pipe_frame` identifies actual parallel recording. Compare `record_join`, `landscape_update`, `pipe_prepare`, `encode_record`, `pipe_submit` and `pipe_present` against frame intervals. Recording overlaps simulation. A present call alone cannot verify display cadence.

For the four waterfall views, match rows in the Vulkan pass CSV by attempt, command buffer and frame. Reject a sample with missing or duplicate markers, invalid queries, overflow or incomplete GPU work. Add the durations of `GWater`, water `Reflections-*`, `RiverSim`, `WaterfallMist`, `WaterfallSim` where active, and all stream intervals (spray, streams, skin, transition, detail, resolve and finish) within each submitted frame. Include clears and attachment transitions. The finish interval extends through the next GPU marker, so it can include a wait. Compute P95 on these sums separately for each run and camera. Keep the 1 ms water target separate from the 8.33 ms frame budget. No capture, recording or diagnostic overrides belong in the acceptance runs.

### Launch on Mac

Close your game before launch. Before each script, the script waits until
`pgrep -x Gothic2Notr` it will stop finding the process, up to `PERF_WAIT=600` seconds.
He doesn't complete the processes of others. While it's freezing, leave the window visible,
foreground and same display.

```bash
BENCH_HOST=local scripts/perf.sh
BENCH_HOST=local PERF_REPEAT=3 scripts/perf.sh market harbour
BENCH_HOST=local NO_BUILD=1 PERF_WINDOW=1728x1117 scripts/perf.sh forest
```

`PERF_WINDOW` — the size of the client window at points on Mac, by default
`1728x1117` for Retina 3456×2234. The actual drawable in pixels is taken from
`swapchain.w()/h()`  `[bench] drawable WxH` messages and recorded
 metadata and report separately from the requested window size. Installation
`TEMPEST_BACKGROUND=1` in ordinary `bench.sh` chooses to AppKit activation policy
Accessory and does not activate the application. Here's the normal activation
`TEMPEST_BACKGROUND=0`  `JIVAT_BENCH_VISIBLE=1`: `MainWindow` is creating
window-surface. Without this variable behavior
existing benches are retained.

`PERF_ARGS` it transmits additional arguments of the game, `PERF_ENV` - variables
surroundings. Both meanings are understood as shell words with quotation marks, without execution
shell-code; put the paths in the spaces in quotes inside the meaning.

```bash
PERF_ARGS='-rt 0' PERF_ENV='JIVAT_FOOTIK=0' scripts/perf.sh market
```

Switch specific features check in [register](features.md), and the arguments of the game —
in her reference: the test bench does not invent a universal switch.

`PERF_VID_RES` set the internal resolution of the render as a menu item
"resolution:" `0` – full (default at the test bench), `1` – middle stage, `2` — 50 %
drawable, stretchy. In the game itself, Metal defaults the middle stage
(`vidResIndex=1`, if there is no key in `Gothic.ini`, the)other backends — 100 %.
`PERF_VID_RES=game` he does not write the key and measures what the player will receive. Meaning is written in `metadata.json` (`vid_res`).
On Metal, a reduced frame with 2026-11-15 collects its temporary upscale TAAU
(`[INTERNAL] temporalUpscale`,  1 on Metal)is the default, and the middle stage is 2/3 of the frame.
`PERF_ENV='JIVAT_UPSCALE=off'` or `PERF_INI='INTERNAL.temporalUpscale=0'` is returned
previous path: TAA in internal resolution, middle stage 75 %, stretches MetalFX Spatial;
on the other backends and with `PERF_INI='INTERNAL.spatialUpscale=0'` — Lanczos in tonmapping.

```bash
NO_BUILD=1 PERF_VID_RES=1 scripts/perf.sh market forest interior
```

`PERF_INI` it sets any `Gothic.ini` keys on top of the ini booth, in words
`СЕКЦИЯ.ключ=значение`, for example, comparison with SSAO and fog in full resolution:

```bash
NO_BUILD=1 PERF_INI='INTERNAL.halfResAoFog=0' scripts/perf.sh market
```

**Native GPU Intervals Metal.** With FrameProfile enabled and explicit
`JIVAT_GPU_PASSES=1` near-main
CSV spelled `<frameprofile.csv>.gpu.csv`: intervals render/compute/blit encoder,
VS/FS-time draw/dispatch. Tags of passages that divide one encoder,
remain united. Timestamp it is removed at the boundaries of the stages, the result
read after completion GPU; additional encoder, Barriers and Expectations
no-add. The stages may overlap, so they cannot be
common `gpu_ns`. `valid=0` means that there is no reliable measurement.
 MetalFX Temporal (`JIVAT_UPSCALE=temporal`) encoders do not accept meters: their string
 `metalfx` receives a period from the end of the previous measured line to the beginning of the next,
 render encoder - before the beginning of its fragments: the top it starts earlier, without waiting for MetalFX.
The gap includes a simple GPUif MetalFX waiting for a job outside GPU.
The total `gpu_ns` of the core CSV is still taken from time command buffer.
Detailed samples increase the cost of the frame; checking the normal GPU threshold
this mode is turned off, and for breakdown include in a separate diagnostic run.

**GPU-time Vulkan.** In the build with a profiler, each command buffer receives a
 timestamp Queries (beginning and end, `BOTTOM_OF_PIPE`)
with a standard fence check, as `triangles` statistics, without expectations and unnecessary
shipment. Tics are translated into nanoseconds by `timestampPeriod`; line
`timestampValidBits` grant `gpu_done=0`.  `JIVAT_GPU_PASSES=1` paired
timestamp is placed on each area of `setDebugMarker` (until the next label or
at the end of the)buffer, Vulkan writes the same `.gpu.csv`: line is a domain, type `render`
or `compute` by presence draw, `vertex_ns`/`fragment_ns` = 0. The line goes from
the end of the previous work until the end of the; barrierless work overlaps,
so the lines are not stacked in `gpu_ns`. `perf_report.py run` drags them down
marker `gpu_passes` (`frames`, `mean_ms`, `p95_ms`; per frame - sum of lines
 `valid=1` tags) and the passage table in `report.md`. Grass grasses of the meadow go in the aisle
G-buffer-first marking `Grass`;  `GBuffer` - The rest of the world.

**Async compute on Vulkan.** SSAO and GI go to a second queue unless `JIVAT_ASYNC_COMPUTE=0`. Its buffer has its
own timestamps and is read after the frame's fence, without a wait or a submit of its own.

- `gpu_ns` stays the span of the frame on the graphics queue. It contains the async work and the wait for it.
- `async_ns`, `async_done` and `async_buffers` describe the second queue. `async_buffers=0` is a frame without it.
  `async_done=0` next to buffers is a gap in the data. `gpu_timestamp_bits` and `async_timestamp_bits` are the
  `timestampValidBits` of the queues, 0 means that a queue has no timestamps. On Metal all five are 0.
- `.gpu.csv` has the `queue` of a pass (`graphics` or `async`) and `begin_ns`, its start from the start of the frame.
  `begin_ns` is empty when the place is unknown. That covers queues with different bits and an async span that starts
  before its frame or ends after the graphics queue has stopped waiting for it.
- `Async-wait` is the time from the end of the graphics work before the join to the end of the async buffer. The queue
  has nothing to do in it. `Swapchain-wait` is the same for the image of the window.

`perf_report.py` writes `gpu_queues` and a table for each view: frames with async compute, timestamp bits, the async
buffer, the time both queues worked and the wait, each with its number of measured frames. Passes of the async queue
are marked `(async)`. Frames whose buffers did not reach the profile are not counted. Overlap and wait need
`JIVAT_GPU_PASSES=1`. Profiles without the new columns read as before.

The `rt_scene` zone is
`WorldView::updateRtScene`: objects changed over the frame, move to their slots
scenes of rays, and in the frame with changes, a patch of slots and assembly are recorded TLAS
(passageway `RT-TLAS`). The picture without changes does not write anything. Counters
`rt_tlas_builds`  `rt_dirty_slots` – TLAS builds in the frame and recorded slots.
Line `render: rt scene reason=landscape|bucket instances=… blas=… triangles=…
tlas_bytes=… blas_bytes=… build_ms=… slots=… buckets=…` they only write heavy
events: landscape assembly and new arrays of descriptors (bytes on the Metal — `-1`,
`build_ms` — CPU-stage-time). Details — `scripts/bench/README.md`.

**Price of a separate passage GPU.** The Apple driver glues adjacent compute encoders together, so
Metal System Trace (`xcrun xctrace record --template 'Metal System Trace'
--attach <pid>`, таблица `metal-gpu-intervals`) it shows SSAO, fog and
single-space exposure. The price of a separate passage is measured by subtraction:
in the build with the profiler `JIVAT_GPU_SKIP` skips the renderings and dispatch
under the comma-listed `setDebugMarker` tags (only Metal,
the picture is incorrect, and the)difference in `GPU mean` in the report is the pass price.
Label gaps are not counted: `ShadowMap#1` misses `ShadowMap #1`, and list
squabbles `PERF_ENV`. The fog is prepared with two tags: `Fog-LUTs` — LUT
 `Fog-occlusion` - mask of shadows on the map of the sun.
 `Exposure` skip breaks the brightness of the frame and changes the price of other passes,
therefore, the difference in price is not.

The encoder on the track is signed with a tag that was active when it was created:
glued compute block is visible as `Irradiance`, lighting passage in the
`sceneLinear` — as `Fog-LUTs`. Each track record leaves 3–10 GB
a raw `instruments*.ktrace` buffer in a temporary folder, and an internal disk
Mac nearly. So keep `TMPDIR` and the track on track `/Volumes/DevSSD`
(for example, `.bench/traces/`), write one place at a time - parallel recording
drops from `could not lock kperf` and remove the buffer after disassembly.

```bash
NO_BUILD=1 PERF_ENV='JIVAT_GPU_SKIP=SSAO' scripts/perf.sh market
```

### Ryzen

```bash
BENCH_HOST=ryzen PERF_REPEAT=2 scripts/perf.sh market harbour
```

Each checkout keeps sources under `~/gothic-ai/perf-stand/<checkout>/source/`.
The [Linux pool](ryzen-storage.md#linux-runner) publishes runtime files and build settings
to `Jivat/build-perf` before the measurement enters the queue.
`<checkout>` —  worktree folder name with the first 12 characters SHA-256 absolute
path `ROOT`different checkout they don’t change each other’s sources and binary.
The source is copied from the content and gets the copying time to
the modified file was reassembled even if it was older than the objects in the test environment.
The assembly passes through `gq quick`, successive game measurements through `gq quiet --display` with
exclusive window, Vulkan and custom desktop, as in the case of the e2e. There's no line
there is no backup launch on Mac. Results are transferred to the network
storage via `--archive` and copied back to the local run folder.
Vulkan-check confirms the test bench mechanics;  Mac diagnosis requires a separate
run-through Metal on Mac.

In all places, the test bench reads `heartbeat.json` during the measurement. If the pace is not higher
2 FPS two intervals in a row, the test bench stops the game, transfers its files to the game
`stalled-1/` inside the folder run and once starts the game again; number
the restarts are written in `metadata.json` as `stall_restarts`. Second failure in a row
test bench reports as test bench failure. The reason for such failures on Ryzen is the folded window
bottom Xwayland ([#1686](https://github.com/kaifaty/GothicAI/issues/1686),
[analysis](../reports/engine/2026-11-21-stand-stall-crop-layer/README.md)).

Before rsync, the test bench counts `source_fingerprint`: SHA-256 relative paths
and the contents of the `Jivat/` tree, including unaccounted files, without `.git`
and folders of assembly (`build*`, `cmake-build-*`).  Ryzen `__build` application first
remove the old `build-perf/source_fingerprint` and re-read the print
timber-water. If it is different from the launch print (e.g., the second one
 checkout has been edited,) CMake is not running.
Successful assembly prints in `build-perf/source_fingerprint`.
 `__run` 's application correlates it with the transmitted fingerprint
after waiting for the queue and when the discrepancy falls to the game.
`NO_BUILD=1`  Ryzen uses only the assembly of its checkout matching
print: before rsync and application, reads the build stamp with one
challenge SSH. For an outdated or missing assembly, it is required to
`rerun without NO_BUILD=1`. The `__run` reconciliation is maintained as a second
line.

Fly overhead. Different checkout they don’t bother each other; they all have their own folder
test bench, both go at once and share only the queue `gq`. Two launches of one checkout
 `perf.sh` takes the `.bench/perf-ryzen.lock` lock in its work
copy (`scripts/perf_lock.py`) for the entire time "rsync → assembly → measurement → copy
results». Second launch prints
`perf: another Ryzen run of this checkout is active (pid N); waiting for it to finish`
and waits without time limit. Source print, `PERF_COMMIT` and
`PERF_DIRTY` he counts after waiting, so they describe that tree,
which he pours and collects. The second rsync in the waiting period
the queue would replace the first run not only the engine (this catches the imprint), but
and booth files outside the print: `perf.sh`, scripts `perf-*.bench`,
`scripts/convert`. The lock holds the parent process and does not pass it on to the commands:
common SSH connection (`ControlMaster`) that survived launch, lock will not hold.
Local launches (`BENCH_HOST=local`) lock not taken and run on Ryzen not
wait. A branch in which `perf.sh` is older than 2026-11-15, fills the source into the old one
total `perf-stand/source` and not protected from the race: first enter it `main`.
 `scripts/tests/test_perf_stand_overlap.py`: two launches in the swing with
 `ssh`, `rsync` and queues.

 `~/gothic-ai/perf-stand/runs/` folder and storage
`/mnt/shared/gothic-ai/perf-stand/runs/` common: the names of the runs are unique.
`scripts/ryzen.sh clean` he also removes his own poster checkout; general
old `perf-stand/source` and run in `runs/` does not touch.

The base of the game is selected by the format of import of the assembled engine - its
reports `content-convert formats` from `build-perf`. If `~/gothic-ai/game-base.json`
calls a base of another format, takes the ready base of the same installation in the desired
cache or storage format, like `bench.sh`, without `scripts/ryzen.sh setup`.
If there is no such base, the application falls before the game starts. Clear
`JIVAT_BASE_FINGERPRINT` more important.

#### Video card heating and warming

 GPU time on Ryzen depends on how many minutes RTX 3080 is already under load. In a heavy scene, the card for 80 c reaches 82 °C, then the driver holds about 87 °C, reduces SM frequency (cause of `0x20`, SW Thermal Slowdown): from 1830 to 1600–1700 MHz. Almost all the passages go up the same share, 5–9 %; after 16 and more minutes without window measurements, the card is cold again. Without warming up, the second launch of the application is slower than the first to 0,8 ms per frame ([analysis](../reports/compute/2026-11-20-gpu-warmup/README.md)).

The launch phase on a `nvidia-smi` machine writes `gpu.csv` ([`scripts/perf_gpu_log.py`](../scripts/perf_gpu_log.py)) journal: once per second temperature, SM and memory frequencies, power, P state, fan, boot and reasons for the frequency decrease. Tag - `CLOCK_MONOTONIC`, like profile frames. Without counting down 5 with or at the magazine break, the test bench prints a warning and measures further.  `run` report gives the average frequencies, temperature and power (`gpu_clock` in `report.json`, table in `report.md`) and warns about the species without counting. `compare` it prints SM A → B and warns if the frequencies diverge more than one 1 %.

Before the first place, the test bench warms up the map: `PERF_WARMUP=auto`, by default where there is a card `nvidia-smi`. It plays the first place script in the `warmup/` folder, without a frame profile and without checking. Warming ends when the beginning of 90 with and temperature spread lately 60 no more 1 °Cbut not later `PERF_WARMUP_MAX` (300 s). In a heavy scene, the temperature at the limit fluctuates, and warming goes to the ceiling. If the game is less than 120 from the back ( `~/.cache/gothic-ai/perf-last-game` mark, age - at the entrance to `perf.sh`), there is no warming up. Therefore, the second and next launches of one application, including from `perf_content.py` and `tree-cost/run.sh`, go immediately. The result of warming up in `warmup.json` and the line of the report. `PERF_WARMUP=0` turns off the heat, the number sets its length in seconds; `PERF_WARMUP_MIN`  `PERF_WARMUP_WINDOW` shortens 90 and 60 with only test bench tests. Price - up to 5 min window on application with cold card and nothing with hot; `--max`  `perf.sh` and `perf_content.py` applications increased by 5 min. There is no Mac magazine or warm-up.

After warming up, the frequency still slides by about 1,4 % per 2,5 minute run  `TAA` and `SSAO-blur` passes of the two launches diverge by no more than 2,1 %, the frame outside the forest and on the aisle - on 0,14–0,25 ms. Inside the forest `GBuffer` two hot launches broke into 0,53 ms without difference of frequency: this passage there walks by itself. When comparing the variants of one application, see the SM frequencies by type. If the variants differ by more than 1 % ( `compare` warning) and the time difference is of the same order, take the second circle in reverse order as A B B A y `perf_content.py`.

#### Several options in one application

For one place on Ryzen, set `PERF_VARIANTS` with strings
`имя|PERF_ENV`. In the first round, the test bench passes the list in order, in
secondly. Each launch receives its `PERF_ENV` and writes a report
in `<имя>/round-<N>/`.  `${HOME}` is replaced with home value
file Ryzen. `PERF_COUNTERS` it takes the same format for individual runs
and then two rounds and put them in the `<имя>/round-1/`.

`PERF_ONLY` take names one by one and run them in the specified line
orderly. The first repeat of the variant goes to the circle 3, the second indication - to the circle 4,
selected start of meters - in a circle 1. The error of a separate run is marked
`FAILED` in the magazine, the rest of the runs continue.

Build, `NO_BUILD=1` and return results work through the same booth Ryzen.
`PERF_OUT` selects a local folder where, together with reports, it is saved `ryzen.log`.
The silent application limit is calculated by the number of scheduled launches and `PERF_REPEAT`.
With `PERF_DRY_RUN=1`, the test bench prints limit and body of the application to SSH, build and queue.

### Price of content set (C1)

```bash
scripts/perf-content.sh none working-8 harbour market
scripts/perf-content.sh working-8 working-8
scripts/perf-content.sh none working-8 harbour market --noise-pct 2 --threshold-pct 5
PERF_ENV_A='JIVAT_ITEM_EFFECTS=0' scripts/perf-content.sh working-34 working-34 itemfx
```

`scripts/perf-content.sh <A> <B> [места]` compares
`~/.local/share/gothic-ai/content-staging/<набор>/` on Mac; `none` target
play-in `JIVAT_CONTENT=`. Default seats — `harbour market`;
 `harbour-night` (Midnight port, night light), `forest`, `interior`, `combat`, `xardas` (Tower of Xardas at midnight, 23 wall torches), `temple` (temple in the lands of trolls, 48 torches) `fires` (fire, roasting and wide fireplace), `firerain` (fire rain in the meadow at night), `crops` (lobart field bread), `crops-onar` (northern field bread Onar), `itemfx` (object effects at night). Run only on Ryzen, no
automatic Mac. The window and settings are the same `PERF_WINDOW`,
`PERF_VID_RES`, `PERF_ARGS`, `PERF_ENV`, `PERF_INI`, what `perf.sh`;
`JIVAT_CONTENT` always determined by the argument A/B.
`PERF_ENV_A`  `PERF_ENV_B` adds variables only to its side: so the price
switch is measured in one set, for example, the effects of objects off (A) and on (B).

Script copies sets in `~/gothic-ai/perf-content-<worktree>/content/<набор>`
 SHA-256 compares the relative paths and contents of all files on both
sides. Working Content Directories are not used. Separate assembly
`RelWithDebInfo` pass through `gq quick`. After that, the base is selected by format
the importation, which reports the `content-convert` of this assembly, as `perf.sh`. Ready
A database from `~/.cache/gothic-ai/base` or `/mnt/shared/gothic-ai/base` is copied
in the task cache, `scripts/ryzen.sh setup` is not required. Clear `JIVAT_BASE_FINGERPRINT`
more important. Shared cache and database storage are not changed, video is disabled. Print
base `metadata.json`.  **single-handed `gq quiet --display`** then executes on each seat
**A B B A** single-binary. Each game launch is fresh, with the same four
and the warmth and the warmth that `perf.sh`. There's no additional switch:
the test environment only works on the explicit start of the team.

In stdout and `.bench/perf-content-<время>-<pid>/{report.md,report.json}` —
p50/p95 A and B, Δ % `(B/A − 1) × 100`, the max−min spread between two repeats
each side and the middle triangles /draw calls per frame. Percentils are joined together
double-repeat. The spread of two repetitions - descriptive statistics,
a the noise is determined by calibration of the same set as a percentage. Default
`--noise-pct 2` and `--threshold-pct 5`: **"noise" at |Δ p95| ≤ 2 %**,
**"at the threshold" at Δ p95 ≤ +5 % outside noise**, **"above the threshold" at Δ p95 > +5 %**.
Acceleration of more than 2 % refers "to the". The parameters are written in
JSON and Markdown; scattering does not determine the verdict.
Exceeding the threshold is the result of measurement, not a launch error.
CSV attempts and journals are transferred with reconciliation through `gq --archive` to
`/mnt/shared/gothic-ai/perf-content-<worktree>/runs/<запуск>/`;
only the final reports are copied back.
The saved CSV counts `perf_content.write_report(directory,
noise_pct=2, threshold_pct=5, output=...)`; the game and assembly are not started.

In the build with `JIVAT_ENABLE_FRAME_PROFILE=ON` Vulkan adds `draw_calls`,
`triangles`, `geometry_done`. Draw calls — number of graphical API commands,
including indirect/mesh and zero-work teams, without compute. Triangles —
GPU clipping-stage input primitives triangular pipeline: indirect/mesh,
 depth, post and UI included. That's the cost of all frame passes, not
number of unique triangles of content. Query post-staff fence,
without additional waiting; unfinished/unsupported results are
`geometry_done=0`. The averages use only the completed results, their
the amount indicated JSON. On Metal, these geometric meters are not available.
Po Po Po [specification Vulkan](https://docs.vulkan.org/refpages/latest/refpages/source/VkQueryPipelineStatisticFlagBits.html)
this is the relative statistics of one implementation: different GPU/drivers can
it is different, especially with mesh shaders.
**Triangles per frame - reference, not a measure of price.** The price of the set is time
frame. The counter depends on how the engine packed and cut off the meslets: editing
in several hundred triangles moves individual angles by ± 100–200 thousand.,
a on average, in either direction (M2, 2026-10-30, parsing
[world-planner](world-detail-plan.md#plan-and-log)).
The usual build and rendering does not change. Checking arguments, ABBA, recorded
CSV, Δ, the limits of +5 % and noise in `scripts/tests/test_perf_report.py`.

 2026-10-30 calibration is decided by the user: two runs are the same
set was given |Δ p50| ≤ 0,9 %. Maximum |Δ p95| preserved CSV — 1,918 %
(first-market; second-run maximum 1,454 %). Therefore, the selected noise
p95 **2 %** covers both launches, the step threshold of the species remains **+5 %**.
[Numbers of both launches](world-detail-plan.md#1---the-threshold-of-the-quarter-price).

### Results and frame time

Every launch creates a `.bench/perf-<время>/`. Inside `<место>/repeat-N/` lay
`frameprofile.csv`, `appcadence.csv`  JSON-recorded, `game.log`, `events.jsonl`
 metadata with Commite and Parameters. Root and nested `metadata.json`
contain `source_fingerprint` and `binary_sha256` — SHA-256 executable
`Gothic2Notr`, pre-game counting on the metering host (Ryzen or Mac).
And at the root, `report.md` and `report.json`. On Mac, the remaining behavior is retained.

```bash
python3 scripts/perf_report.py run .bench/perf-<время>
python3 scripts/perf_report.py compare .bench/perf-A .bench/perf-B
python3 scripts/perf_report.py compare .bench/perf-A/market/repeat-1 .bench/perf-A/market/repeat-2
```

The report is divided by location and `view-1`…`view-4` (there may be more at the place `view-N` and
remeasurement of the form `view-N-<метка>`, as in `meadow`), shows the number of frames, FPS,
mean/p50/p95/p99 milliseconds. Time Source: `begin_ns` of Neighboring
attempts of a profiler on a monotonous real watch. Intervals between sent
the frames include intermediate `FenceBusy` attempts: they cannot be considered new
staff. The edge of the angle breaks the chain; interval differentially
not included in statistics. CPU-part — `end_ns - begin_ns`.

`appcadence.csv` this is a validation of normal clocks
the assembler has one window of 30 seconds, while four angles take 32 seconds.
Therefore, it is the CSV profiler that determines the segments and final percentiles.
Percentiles are calculated by linear interpolation between adjacent sorted
meaning. FPS — number of completed intervals / their total real time.

Zones are defined by the names `*_ns`, without a list in the report code. Absolute clocks
`begin_ns`, `end_ns`, `observer_ns`, the boundaries of `*_first_ns`/`*_last_ns` and `gpu_ns`
don't become zones. The table is sorted by average time per frame, next to
shows the proportion of time frame and number of calls. Zones are nested together;
worker elapsed sums they may overlap with the main stream. Percentage amount
can exceed 100% and is not a critical path decomposition CPU.
Other numerical counters of the profiler (`Amount`, for example bytes palette)
show off separately.

If you have `gpu_ns`, `gpu_done`, `gpu_buffers`, the report only takes into account completed
GPU-measurement, shows mean/p95, number of measured frames and proportion,
where GPU is longer than the CPU portion of the corresponding frame. Absence of these columns
this is shown as a lack of data. GPU  CPU can be executed in parallel;
their times don't add up during the frame.

### Comparison of commissions

Take A, save his folder, go to the verifiable commit of the regular worker
process the project, then run `perf.sh` again with the assembly and the same places,
window size and surroundings. `NO_BUILD=1` use it only for repetitions
binary: The source commit itself does not prove its freshness.
Do not compare Metal to Vulkan, different drawable, resource sets and settings.

`compare A B`  `compare.md` and `compare.json` in B: FPS and p95 A→B for each
changes in each zone in MS and percentage, worst deterioration first.
The comparison clearly warns of different `binary_sha256` uniformly
`source_fingerprint` and the missing fields of the old run; it stays
accessible. Different source and binary for "before" and "after" are expected.
Where the graphics card has time on both sides, the `p50` string is added to this
time: in places where the frame is waiting for the processor (market), the aisle editing is visible
it is not the same as FPS and p95.
In `PERF_REPEAT>1`, the range of averages between repetitions is an estimate of noise;
changes no greater than this range are marked "within the noise". It's simple
empirical boundary, not statistical confidence interval. No replays
noise unknown.

### Limitations and verification

The battle scene uses native AI non-include P30. Its value is measured
separately in a live game with active management leases; AI stand-up server
fail;  `GOTHIC_AI=0` also shuts down the bridge by default.

Thin zones of animation of individual actors existing profiler collects only
for chosen `FrameProfile::setActors` NPC. The test bench is transferring fighters there `arc`;
the rest of the list is empty. The full time of the animation of the world remains
 `parallel_animation`, and the zeros in actor/pose/palette elapsed sums do not mean,
 NPC was not animated. `actors` in the `perf_segment` event, the size of this
the list, not the number of people around the hero.

Fixed seed, cameras and the initial world make the production repeatable,
 normal cadence retains a real dependence on the pace of the frames.
The order of flow, NPC and heating of the machine can vary. Before the comparison
let the load and the temperature stabilize;  Ryzen provides a class
`quiet`,  Mac - the conditions of the run itself. Profiler adds diagnostics
load. Overflowing his buffer makes running unusable.

Verification of the report:
`uv run --with pytest --no-project python -m pytest -q scripts/tests/test_perf_report.py`.
Game check-up test bench - two places with two replays through the queue Ryzen,
 `run` and `compare` between repetitions. Metal  Mac is checked by the user.

 28 Test October 2026 of the Year: `7199e40c2`, Vulkan, drawable 1728×1117,
`BENCH_HOST=ryzen PERF_REPEAT=2 scripts/perf.sh market harbour`. Assembly and all
four games ended with the 0 code `gq`; measured by 16 angles of duration
7,990–8,007 s, 12 441 personnel interval, overflows and warnings no.
The position of the cameras between the repeats differed no more than on 0,031 cm due to the fact that the camera was not in a position
accuracy of native physics. There are no GPU columns in this assembly yet; their parsing checked
synthetic. Macbook didn't start the game.

| Place | Intervals | FPS | Mean, ms | p95, ms |
|---|---:|---:|---:|---:|
| Market | 6119 | 95,64 | 10,456 | 11,436 |
| harbor | 6322 | 98,81 | 10,120 | 11,035 |

Report: `.bench/perf-20261028T191035Z-91780/report.md`;  CSV and the report
transpose
`/mnt/shared/gothic-ai/perf-stand/runs/perf-20261028T191035Z-91780/`.
`perf_report.py run`  repeat-1 → repeat-2 for both locations.
 `build-perf` build on Ryzen removed after check.

## Plan and log

- 2026-12-31. [#2396](https://github.com/kaifaty/GothicAI/issues/2396):
  [which scenes hold 120 FPS](../reports/performance/2026-12-31-frame-120/README.md) on the RTX 3080 at 2560×1440, against
  `main` before the rendering work of #2387–#2395. Through the game's own camera the market has a p99 of 7.9–8.4 ms, the
  forest road 8.6–10.2, a fight 9.4, a harbour street with lamps at midnight 9.7–10.2, the dense city 12.6–13.0. The card
  is the limit everywhere. New scene `perf-player`.

- 2026-12-26. [#2388](https://github.com/kaifaty/GothicAI/issues/2388): the profile of Vulkan shows async compute and
  what the graphics queue waits for it. Khorinis market at noon on the Windows Ryzen (RTX 3080, 800×600, because a game
  started over SSH has no desktop to size its window on), `perf-market.bench`, two rounds of the same build:

  | GPU mean, ms | view-1 | view-2 | view-3 | view-4 |
  |---|---:|---:|---:|---:|
  | `JIVAT_ASYNC_COMPUTE=0` | 1.826 / 1.850 | 1.977 / 1.990 | 2.382 / 2.365 | 2.393 / 2.396 |
  | `JIVAT_ASYNC_COMPUTE=1` | 1.770 / 1.709 | 1.847 / 1.876 | 2.260 / 2.295 | 2.248 / 2.223 |

  With async compute its buffer takes 0.76–0.78 ms, both queues work for 0.65 ms and the graphics queue waits 0.16–0.18 ms.
  The cost of measuring: the mean interval between frames of the whole second round was 2.783 ms with the profile and
  pass timestamps and 2.712 ms without a profile. The first round was too noisy for this: its run without pass
  timestamps was slower than the one with them. A few submitted frames have no GPU data in the profile (up to 7 of
  7487), with async compute off too. The cause is not known.

- 2026-12-21. [Whole-water budget](../reports/engine/2026-12-water-architecture/gpu-plan.md) adds per-frame accounting, GPU reconstruction of visual particles and shared reflection mask sampling.

- 2026-12-21. [Waterfall CPU measurements](../reports/engine/2026-12-water-architecture/README.md#физика-водопадов-на-cpu)
  cover the three-site route and collisions in two pools. The [water test](../Jivat/tests/water_material_test.cpp)
  checks delayed and early activation, overlap, rock bounces and retained flux.

- 2026-12-20. [Waterfall reconstruction](../Jivat/shader/water/waterfall_resolve.frag)
  reduced the 2×2 curtain and 4×4 spray grid patterns. Three 24 s repeats per
  view passed on an idle RTX 3080 at 1920×1080 with Vulkan and half-resolution
  RT reflections. Worst water GPU P95 was 0.975 / 0.952 ms at Xardas and
  0.963 / 0.727 ms at Greg (close / side). The smallest margin was 0.025 ms.
  At Xardas up close, up to 4.95% of frames still reached 1 ms, usually with
  a spike in the attachment transition interval.

- 2026-12-20. [Full-resolution foam and small drops](../reports/engine/2026-12-waterfall-st-flip/README.md)
  kept water GPU P95 below 1 ms in all four views on the same RTX 3080 at 1920×1080.
  The worst P95 across valid windows was 0.913 / 0.923 ms at Xardas and 0.899 / 0.697 ms
  at Greg (close / side). Up to 4.71% of close Xardas frames reached 1 ms. Only 11 of
  12 windows met the timing protocol. In the third Greg side view, CPU stalls stretched
  24 s of motion to 24.846 s. Water GPU P95 was 0.703 ms in that excluded window.

- 2026-12-20. After the [pond and foam changes](../reports/content/remaster/xardas-waterfall/flow-and-optics-plan.md#пруд-грега-и-движение-пены)
  all 12 windows passed on an idle RTX 3080 at 1920×1080 with the same game settings.
  Worst water GPU P95 was 0.846 / 0.866 ms at Xardas and 0.819 / 0.648 ms at Greg
  (close / side). The close Xardas view still had up to 3.9% of frames at or above
  1 ms. The new markers separate attachment transitions from the resolve draw.
  The [isolated Niagara comparison](../scripts/bench/falls59/README.md) measures
  changes in whole-frame time with a different scene and settings.

- 2026-12-20. [Waterfall rendering](../reports/engine/2026-12-waterfall-st-flip/README.md)
  kept both surface phases and changed buffer residency, tessellation, fragment shading
  and reflection history. With Water V2, RT reflections at half resolution and Vulkan
  on an idle RTX 3080 at 1920×1080, the worst water GPU P95 across three 24 s repeats
  per camera was 1.009 / 0.817 ms at Xardas and 0.807 / 0.638 ms at Greg (close / side).
  Water passed 11 of 12 windows. The close view at Xardas took 1.008640, 0.996608 and
  0.821248 ms at P95. The slow tail includes intermittent stalls in the waterfall
  resolve interval. Coarse shading on particles passed all 12 windows but introduced
  blocky spray, so particles now shade every pixel of their reduced targets.
  Full frame P95 was 9.60–10.72 ms, above the 8.33 ms frame budget for stable 120 FPS.
  Other GPUs and resolutions need their own measurements.
- 2026-12-22. Bounded the number of live frame records and streamed the residency
  samples. See [recorder memory and frame times](../reports/engine/2026-10-seamless-world/README.md#regional-frame-profile).

- 2026-12-19. Reduced the per-attempt memory cost of CPU timing zones and NPC
  animation counters. See the [Khorinis allocation profiles](../reports/engine/2026-12-18-physics-streaming/stage-9.md#буферы-геометрии-и-кадровый-профиль).

- 2026-11-25, [#1544](https://github.com/kaifaty/GothicAI/issues/1544):
  the option mode is added to `perf.sh`, where synchronization is already available
  checkout, collection and return of results. `perf_content.py` retains ABBA for the purpose of
  two sets and their consolidated report. The starter of the price of the forest transmits
  measurement and Counter Startups. Order, environment and catalogs are checked
  dry-generation of the application in `test_perf_stand_overlap.py`.

- 2026-11-15,  Ryzen booth launches infused with one checkout: second launch
  the first one is under `.bench/perf-ryzen.lock` (`scripts/perf_lock.py`) lock and
  counts the print, `PERF_COMMIT` and `PERF_DIRTY` after waiting. The reason is the run
  `market-walk` from the old `perf.sh` branch (total `perf-stand/source`)
  queue time another session flooded its `perf.sh` and the application fell from
  `unknown place`. Between different checkout race-close #1361; inside
  the files were left outside the print (`perf.sh`, scripts, `scripts/convert`)
  and rsync during assembly.  `test_perf_stand_overlap.py` Test Drives Two Launches
  slack with `ssh`, `rsync` and queues; lockless and inheritable
  lock-in.
- 2026-11-15, [#1361](https://github.com/kaifaty/GothicAI/issues/1361): source
   Ryzen test bench assembly is divided by checkout (name worktree + hash path).
  The assembly and run verify the print of the source, including `NO_BUILD=1`;
  metadata  Ryzen and Mac contain a fingerprint and SHA-256 binary.
  `compare` warning of non-matched binary options with the same source
  and old runs without fields. `ryzen.sh clean` only removes his test bench.
  Review added matching of the poured tree before CMake and early failure
  `NO_BUILD=1` line. The reconciliation tests also check for matching and priority
  print-in; three mutations make sure these checks work.

- 2026-11-10, [#1154](https://github.com/kaifaty/GothicAI/issues/1154), [PR #1181](https://github.com/kaifaty/GothicAI/pull/1181): instead of 20 000 attempts, raw chunks of 4096 are the limit 262 144.
  Only the current recording is constructed in the frame; addresses are stable until the end of the process, including colbacks after `flush`.
   Mac/Ryzen: 25 000 strings with `overflow=0`; 262 145  262 144 strings are given by the `overflow=1`.  Mac ON/OFF builds are complete.
  Ryzen / Vulkan / 800×600, `quiet`, `TIMEOUT=600 BENCH_STALL=120`; control A/B: 106,32 → 106,57 FPS (+0,24 %). Successful runs - code 0.

  | Run | Attempts | overflow | FPS | Running p50 / p99, MS | Flight p50 / p99, MS |
  |---|---:|---:|---:|---:|---:|
  | main, control | 19 106 | 0 | 106,32 | 9,248 / 11,539 | 9,643 / 12,622 |
  | Branch, control | 19 035 | 0 | 106,57 | 9,264 / 11,853 | 9,371 / 12,330 |
  | `base-1` | 18 981 | 0 | 105,78 | 9,361 / 11,944 | 9,316 / 12,724 |
  | `base-2-retry-3` | 19 296 | 0 | 108,03 | 9,124 / 11,929 | 9,198 / 12,184 |
  | Copy `--subdivide 2` | 21 213 | 0 | 109,83 | 8,932 / 11,831 | 9,204 / 12,437 |

  On the Ryzen 2026-11-10 22:25–23:14 MSK, the window has folded or lost focus four times in a single game in line, no source found.

- 2026-10-30, C.C1: [comparison `none → working-8`](../reports/performance/2026-10-30-content-cost/none-vs-working-8/report.md)
  on Ryzen, Vulkan 1728×1117, eight attempts of A B B A Δ p95 port −1,07 %, market
  −0,18 %; 25 898/25 898 geometry measurements completed. Triangles/frames:
   1 123 291 → 1 265 446, market 1 057 692 → 1 163 902; draw calls —
  82,1 → 83,1 and 80,3 → 81,3. Port **+142 thousands of triangles (+12,7 %),
  +1 calling the drawing - frame time in noise 2 %**; market's in a buzz, too.
  [Recalibration of the same set](../reports/performance/2026-10-30-content-cost/working-8-vs-working-8/report.md)
  first launch received for fixed noise p95 2 %. Former comparison
  |Δ p50| with max−min two replays cancelled by the user's decision
  scattering. Reports recalculated from saved CSV, new game
  no launches. All previous 24 attempts ended with code 0.

- 2026-10-28: added five productions, separate build profiler, repeated
  runs and reports with dynamic zones and optional GPU time. Four
  synthetic tests passed. The user's decision is to fight native AI
  without P30; the window of the test bench is requested visible, the actual dimensions are taken from the
  swapchain outside `render()`. Build Ryzen, two places × two repeats, `run` and both
  comparisons; results are given above. Mac-run-through left to user.
- 2026-10-28, run-in Mac (M1 Pro, Metal, drawable 3456×1918,
  `0ae72fbb0`):  28,3 FPS (3 — 8 FPS),  39,6 harbor, forest 25,9,
   5,4 interior (3–4 — 240 ms frame angles), combat 38,0. `xctrace` Time Profiler
  interior: 42 % of the main stream — `VisualObjects::updateRtScene`. Anybody
  the object shift (`setObjMatrix` → `notifyTlas`) rearranges all TLAS and
  re-creates BLAS of glued statics;  18 % - Linear search
  `RtScene::aquireBucketId`. With `-rt 0` interior 20 FPS; `MOVABLE_VOBS=0`,
  `CLOTH=0`, `DESTRUCTION=0` individually, the frame does not save.
- 2026-10-28: by user decision, ray tracing is turned off by default
  all platforms (`-rt 1` includes experience; GI-the test is with her alone).
  Run all seats after that: 29,2 FPS (p99 122,7 ms), harbor 34,2,
   26,7 forest, 22,8 interior, battle 38,9. The rest of the drawdown — GPU (Retina
  3456×1918)  CPU work that the main cycle does on each shot attempt,
   GPU is busy (3–14 attempts).  GPU time - after the profiler branch.
- 2026-10-29:  fence reusable slot wait postponed before
  `tick`  `finishStep`, without changing the hours of the game or the way of shooting. Verification Ryzen:
  Vulkan, drawable 1728×1117,  `origin/main` = `3d4770d1b` base, editing code
  `2033c3f69`. Base - market, forest, interior × two repetitions (6 games, 24 angle),
  editing – all five places × two repetitions (10 games, 40 angles), all games with code 0.

  | Place | FPS before | p95 before, after, ms | Comparison with repeat noise |
  |---|---:|---:|---|
  | Market | 99,799 → 98,656 | 10,925 → 11,071 | both indices within noise |
  | Forest | 105,332 → 104,918 | 10,255 → 10,286 | FPS noise-free: −0,413 when dispersed 0,254 FPS |
  | Interior | 102,200 → 100,897 | 10,580 → 10,690 | both indices within noise |

  In all five places and in each of the 40 angles `finish_step / Submitted = 1,000`.
  Number of `finish_step`, non-zero tics and `Submitted` matched: market 6319,
   6719 forest, 6463 interior, 6540 harbor, battle 6315; everything 32 356. `FenceBusy`
  and no overflows. E2E `SCENARIO=m5e LLM=fake TTS=fake ASR=fake
  scripts/ryzen.sh e2e` passed: 7/7 checks, 35 s, 0 code including response NPC
  while walking.

  Repeating the forest on the same edit again gave −0,8 % FPS to the base (noise 0,55 FPS):
   Ryzen frame in GPU does not rest, and the test bench does not show the benefit of editing.
  It was tested by Claude on Mac (Metal, 3456×1918, build `build-perf`, base —
  `origin/main` 3d4770d1b at the same session):

  | Place | FPS before | p95 before, after, ms | tick + finish_step, ms/frame |
  |---|---:|---:|---:|
  | Market | 41,4 → 41,7 | 33,0 → 27,4 | ≈16 → 6,6 |
  | Forest | 27,4 → 28,0 | 49,6 → 43,0 | ≈20 → 6,2 |
  | Interior | 24,5 → 24,6 | 43,7 → 43,8 | ≈20 → 6,4 |
  | Market, render 75 % | 60,0 → 60,8 | 22,3 → 19,1 | — |
  | Les, render 75 % | 42,9 → 43,5 | 33,3 → 27,7 | — |
  | Interior, render 75 % | 35,2 → 36,7 | 39,0 → 29,5 | — |

  Tick and animation go exactly once per frame, free time CPU
  the fence is waiting for the fence (`fence_poll` 15–27 ms. outside). FPS barely
  it changes because the frame is in the GPU; slow-tail.
  The interior remains the focus in CPU: `fence_poll` 0, ~31 ms.

  Base: `.bench/perf-20261029T015001Z-18701/`; archives with reconciliation are in
  `/mnt/shared/gothic-ai/perf-stand/runs/`: `perf-20261029T015001Z-18701`,
  `perf-idle-ticks-2033c3f69-verified` (all five seats and `compare`),
  `perf-idle-ticks-2033c3f69-forest-repeat` (forest-repeat `compare`).
  First pre-launch "after" (10 games) ruled out: Ninja not
  reassembled the object because the mtime of the downloaded source was previously
  base-assembly. For the test run `mainwindow.cpp` reassembled,
  new `Fence::wait()` call confirmed in object file. First application
  the replay of the forest ended before the start of the game due to the lack of an output folder;
  after its creation, both games were played. The booth code hasn't changed.
- 2026-10-28,  GPU (Profiler Branch, Mac, 3456×1918): The street rests
   GPU — 25–41 ms per frame, GPU longer than CPU in 94–99 % of frames; interior CPU,
  recording of the main pass `encode_main` 31 ms at GPU 40 ms.
- 2026-10-29, GPU down-way (Mac, Metal, 3456×1918). Metal System Trace
  in the market, in the forest and interior: one compute-interval glued by a driver
  "Irradiance · Exposure · SSAO · Fog-LUTs" takes 65–76 % of the time GPU
  (21–25 pics); further illumination 2–4 ms, GBuffer 1–2,3, shadow map
  #1 1,9, transparent 1–1,4, CMAA2 and 1–1,7 ms. Subtraction
  (`JIVAT_GPU_SKIP`, market, one run per option):

  | Missed | FPS | GPU mean, ms |
  |---|---:|---:|
  | nothing | 38,3 | 27,2 |
  | Irradiance | 40,1 | 26,1 |
  | Exposure | 33,2 | 33,9 |
  | SSAO | 60,1 | 18,2 |
  | Fog-LUTs | 49,9 | 21,2 |
  | four | 60,6 | 17,4 |

  SSAO (`ssao.comp`, 32 sample per pixel) is ~9 ms, fog shading
  (`fogOcclusion`, VolumetricHQ) ~6 ms. Both count for each pixel
  full-frame. Irradiance and Exposure within the range of runs
  (the market runs from run to run ±3 FPS). 60 FPS — screen-ceiling.

  Render resolution (`PERF_VID_RES`, without tic editing):

  | Place | 100 % | 75 % | 50 % | GPU mean, ms: 100 → 75 → 50 % |
  |---|---:|---:|---:|---|
  | Market | 41,4 | 60,0 | 59,9 | 25,7 → 20,8 → 19,5 |
  | Forest | 27,4 | 42,9 | 61,2 | 37,9 → 27,1 → 18,9 |
  | Interior | 24,5 | 35,2 | 57,5 | 39,1 → 25,9 → 15,3 |

   CMAA2 Anti-Ambalming Works Only at Full Resolution
  (`aaEnabled`  `vidResIndex==0`)is required, so 75 % is less
  pixels, and no picture CMAA2; evaluate the type of user.
- 2026-10-29, SSAO and the shadowing of the mist in half resolution
  (`[INTERNAL] halfResAoFog`, default 1). SSAO trace net
  half as much on each axis, and the depth-based blur is in full
  and reads it bilinearly, that is, it serves as an apscale. Map
  shading of `occlusionLut` fog is also half as much; `fog.frag` I've read it before
  scaled. Mac side-worked (load average 50–130),
  so the options went alternately, 0-1-0-1:

  | Place | FPS, `halfResAoFog=0` | FPS, `=1` | GPU mean, ms: 0 → 1 |
  |---|---:|---:|---|
  | Market | 38,9 / 34,0 | 49,8 / 44,4 | 26,8–31,2 → 21,6–22,6 |
  | Forest | 21,8 / 22,4 | 40,2 / 40,9 | 46,5–47,7 → 25,6–26,7 |
  | Interior | 20,4 / 20,2 | 35,5 / 41,4 | 46,3–46,8 → 21,5–25,2 |

  Market Features (`shot`, `ui on`): Average Difference with Full Resolution
  0,15  255, while SSAO is the only 1,6–1,9. The shallow darkness in
  the seams of the paving stones are slightly softer, the halos of the silhouettes do not have. Render 75 % for
  the comparison is noticeably softer in textures (differences 1,2).
- 2026-10-29, breakdown of GPU after half SSAO and fog and upscale MetalFX
  (Mac, Metal, 3456×1918, Mac under a load, one run on the
  variant). Metal System Trace  GPU is occupied by 18,4 ms per frame; glued
  compute-block (Irradiance · Exposure · SSAO · Fog-LUTs) 7,2 ms, lighting
  3,6,  2,0, CMAA2 and 1,4, GBuffer 1,4 shadow cards, transparent
  1,2, the rest is up to 0,5 ms per pass. Subtraction with full resolution:

  | Missed | GPU mean, MS: market/forest/interior | FPS: market / forest / interior |
  |---|---|---|
  | nothing | 21,3 / 25,6 / 22,3 | 44,1 / 41,8 / 40,5 |
  | SSAO | 18,6 / 17,9 / 14,7 | 57,3 / 60,1 / 59,1 |
  | Fog-LUTs | 17,5 / 19,9 / 21,8 | 61,4 / 52,9 / 40,6 |
  | Irradiance | 17,6 / 21,9 / 22,9 | 62,1 / 48,0 / 39,3 |

  SSAO and in half resolution is 7,7 ms in the forest and interior vs
  2,7 in the market: probably the sample radius in pixels increases near the
  geometry camera and sampling misses past the cache. Shading of fog —
  4–6 ms outside, in the interior ~0. Irradiance at the market and in the forest −3,7 ms,
  but in the past, the run was within the noise range: you need to alternately repeat.

  Upscale: `vidResIndex` 1–2 on Metal tonmapping and CMAA2 go into
  in the interior resolution, then MetalFX Spatial stretches the frame to the screen
  (`[INTERNAL] spatialUpscale`, default 1; `=0` — former Lanczos
  smooth-out).

  | Variant | FPS: market / forest / interior | GPU mean, ms |
  |---|---|---|
  | 100 % | 44,1 / 41,8 / 40,5 | 21,3 / 25,6 / 22,3 |
  | 75 %, Lanczos | 58,3 / 55,9 / 45,6 | 21,1 / 21,2 / 18,5 |
  | 75 %, MetalFX | 61,0 / 60,1 / 48,0 | 19,1 / 19,1 / 18,6 |
  | 50 %, Lanczos | 56,6 / 59,9 / 59,1 | 20,1 / 19,5 / 14,5 |
  | 50 %, MetalFX | 58,3 / 59,6 / 58,6 | 19,9 / 19,4 / 14,8 |

  60 FPS — screen-ceiling; the `GPU mean` does not show any reserves, so
  the work of neighboring personnel on GPU overlaps. MetalFX together CMAA2
  more expensive Lanczos.  `shot` (1:1, market): MetalFX 75 % is almost
  distinguishable from full resolution and slightly (sharper gradient energy
  1,28–1,31 from the full, y Lanczos 0,85); Lanczos 75 % softer in texture;
  Lanczos 50 % — ladders at the edges, MetalFX 50 % - flat edges and soft
  texture. Footage lies in `.bench/upscale-frames/` outside git.

  In the interior, `encode_main` goes along with the load GPU: 17,3 ms at 100 %,
  12,6–13,3  75 %, 9,5–10,1 at 50 % and when omitted SSAO. So this is
  it's not CPU, it's waiting for GPU inside the frame.

- 2026-10-29, default. The user received 75 % with MetalFX
   `shot`: on Metal, a game without a `vidResIndex` key `Gothic.ini`
   75 %, Vulkan and DX12 – still 100 % there (stretches the weight of the weight Lanczos
  without CMAA2). The game itself used to incorporate `vidResIndex=0` into the game `Gothic.ini`,
  therefore, in already created files, the value should be changed in the menu or by hand.
  The test bench still measures 100 % if not specified `PERF_VID_RES`.

- 2026-10-30, SSAO memory.  `ssao.comp` 25 cells hitting
  flow was in a private array with a computable index; on a GPU Apple, it's like
  the array goes from registers to stack. Transfer to `shared` Group Array
  (`hitV[ячейка][поток]`) does not change formulas. Primary 75 % (`PERF_VID_RES=game`):

  | Place | FPS before | GPU mean, ms | GPU without SSAO, ms |
  |---|---:|---:|---:|
  | Interior | 47,1 → 56,4 | 18,4 → 15,6 | 14,9 |
  | Forest | 61,9 → 63,8 | 18,7 → 18,2 | 19,0 |

  SSAO in the interior, it fell from 3,5 to 0,7 ms.  `shot` footage before and
  after that, no more than two runs of one assembly folios, (torches differ,
  NPC). The depth pyramid for long-distance samples (as in SAO) has also been tested
  this edit is not winning (15,6 ms), the code is not included.

- 2026-10-31, half-lane SSAO. On the walls in the shade, every fifth column
  darker (Ryzen, 1280×720). Tex AO number x traced from NDC
  `(2x+1)/(W/2) − 1`, that is, right from the pixel-deep boundary 2x and 2x+1and
  next sample took a neighbor by mistake rounding; divider 640 = 5·128
  it repeats itself `x mod 5`. At the same time, the dot stood half a pixel from his
  the half-deep SSAO darkened the frame in 3–4 times stronger than the full one. Now
  texel traces from the top left pixel of its 2×2 block, blurring
  reads AO with the same shift, the fog mask reads the same pixel through `texelFetch`.
  Peak period 5 px (FFT, peak/median) in harbour footage: 23–63 → 3,0–3,3,
  with `halfResAoFog=0` 3,1–3,5;  SSAO 1,06–2,05 → 0,26–0,40 from dark 255
  (permission 0,24–0,39). Full permission has not changed.
  The price of the frame on Ryzen (Vulkan, 1728×1117, test bench `perf.sh`, binary before and
  then, alternately, there were other people's requests):

  | Place | FPS: before/after/before/after/after/after/ |
  |---|---|
  | Market | 85,2 / 85,2 / 96,8 / 87,6 |
  | Forest | 89,3 / 89,1 / 97,2 / 91,2 |
  | Interior | 89,8 / 88,7 / 91,1 / 89,9 |

  There, the frame rests on CPU (CPU 10,3–11,7 ms = frame time), and
  GPU-the Vulkan test bench does not write, so SSAO is not visible in these numbers;
  the spread of the second pair - from neighbors, it is also in the work CPU.

  Mac (Metal, 100 %, one launch site, before and after alternately; Mac
  loaded other people's sessions, load average 8–260, run with someone else's game next to them
  repeated):

  | Place | GPU mean, ms | after | FPS: before |
  |---|---|---|---|
  | Market | 20,4 / 18,8 | 18,1 | 52,2 / 54,5 → 59,2 |
  | Forest | 20,0 | 20,0 | 53,2 → 53,1 |
  | Interior | 21,0 | 20,6 | 42,1 → 44,8 |

  Four more market runs after editing were next to someone else's game: 17,5–18,0 ms.
  It's not expensive. On the market, it seems to be 1–2 ms cheaper: no false
   AO scores stop changing and `isSolved` cycles shorter,
  but with this Mac load, it's on the verge of noise. Shayder added a few more
  integer operations per AO texel and one multiplication per blur sample,
  the number of texture readings.
  [Report](../reports/render-features/2026-10-31-ssao-stripes/README.md).
- 2026-10-31, fog mask with `-vsm 1` in half resolution. S `fba25927b`
   `occlusionLut` card is half the size of the frame, and `fogEpipolarOcclusion` was still running
  by the size of the depth buffer and wrote by the coordinates of the full frame. In the card
  the left upper quarter of the screen was stretched over the entire frame. Now
  the passage is the size of the map, the texel traces from the pixel depth
  `texel·ceil(глубина/карта)`, as `fog.frag`. For `halfResAoFog=0`, the formula
  same. Ryzen (Vulkan, 1280×720), harbour in 17:00 and market in 9:00: on five quiet spots
  the difference between the full resolution and the 0,15–0,58 from 255 (one-in-one
  quarter to 1,94), became 0,06–0,09 at two run noises 0,02–0,07. V
  the odd 1279×719 window edges do not lose shadows. The price of the frame did not measure: VSM —
  the way to experiment, the passage now counts four times less Texel.
  [Report](../reports/render-features/2026-10-31-vsm-fog-lut/README.md).

- 2026-10-31, horizontal sluice SSAO (`ssao_blur.comp`).
  The 8×8 vertical passage reads 3 lines from above and below, and
  the horizontal blurred 0…14 instead of −3…10: the upper halo remained
  raw, the second circle took the center of the line on 8 above, the lines 12…14 read and
  they were written behind the `shared` array (in the upper halo of the neighboring column), and everything was —
  the next door, while the neighbors read the same line. Now every flow is blurring
   `y−3` and `y+5`, keeps the result in registers and writes after
  `barrier()`; lineage 14 instead 15. Harbor footage (Ryzen, 1280×720):
  two runs of one assembly coincide to a bit, it was → became 0,005–0,010 from 255
   SSAO 0,27–0,40 in dark, only in the 0–2 and 5–7 lines of each group, in the
  half and full resolution equally;  8 px peak vertically as without
  SSAO. The seam was not visible before: editing removes reading after array.
  Mac (Metal, 100 %, before and after alternately, load average 7–14):

  | Place | GPU mean, MS | became |
  |---|---|---|
  | Market | 17,47 / 17,61 | 17,58 / 17,61 |
  | Forest | 21,96 / 19,83 | 19,81 / 19,79 |
  | Interior | 20,69 / 20,70 | 20,58 / 20,71 |

  Price unchanged (21,96 - ejection from p95 26 ms).
  [Report](../reports/render-features/2026-10-31-ssao-stripes/README.md#halo-of-horizontal-passage-of-blur).

- 2026-11-07, shader layout: reflection Tempest took everything into the layout
  declared bindings, and 280 from 406 modules declared unused, in that
   VBO and IBO arrays in fragmentary shaders of materials. Now
  `ShaderReflection::getBindings` it only reads what the entry point reaches.
  Mac, midframe: 21,11 → 16,81 ms, interior 25,67 → 20,94, forest
  21,55 → 20,50. Vulkan  RTX 3080 unchanged. `spirv-opt -O` beyond
  it gives 0,1–0,2 ms and changes the pixels, so it didn't come into the assembly. Why
  it became faster, it is not clear: the work of passes on meters did not fall.
  [Note](../reports/engine/2026-11-05-shader-compile/README.md).

- 2026-11-07, fp16  SSAO packaging: the `ssao.comp` grid stores two cells in a word
  (`packHalf2x16`, 6400 → 3328 byte of shared memory per group) on both
  backend.  Mac TAA is going to `taa_resolve_h` variant: color, Catmull-Rom
  and trimming in `half`, moments, depth and re-projection in float. Vulkan stays
  float: Tempest includes `shaderFloat16`. Work of passes on M1 Pro: block
  compute  SSAO on the 5,17 → 4,84 ms, in the forest 7,27 → 6,55, in the interior
  7,60 → 6,84; TAA 1,95 → 1,62 ms in all three locations. Vulkan  RTX 3080 is not
  worse: 11,35 → 11,21, 10,85 → 10,78, 11,08 → 10,90 ms. View of the user accepted
  clip-on. Lighting remained in float: there are positions and depths of shadows.
  [Note](../reports/engine/2026-11-05-shader-compile/README.md#fp16-and-packaging-ssao-the-result-of-2026-11-07).

- 2026-11-07, first-round. Price Mac, 100 %, market /
  forest/interior: SSAO 3,7 / 5,7 / 6,0 ms of (which blurring is required 0,8 / 1,6 / 1,6),
  Fog-LUTs 2,0 / 1,7 / 1,2, Fog 0,6, Reflections 0,2, water 0–0,3, Irradiance 0.
  SSAO now considered before shadow maps, RCAS and mixing bloom infused into
  tonmapping (`tonemapping_taa`, only if the output is the same size), empty
  no pass before Underwater. Photo: 16,19 → 15,52 ms, Forest 20,02 → 19,49,
  interior 19,92 → 19,80. Vulkan  RTX 3080 unchanged: 9,91 → 9,94,
  9,52 → 9,53, 9,60 → 9,65 ms. Not given a win and not entered: the table of directions
  and one barrier in SSAO, grid in 8 bit, blurring in 16×16 groups, cycle reversal
  fog, encoder fusion. Four readings of depth in a pack made the frame worse
  0,4–1,8 ms. The `SSAO-blur` tag separates the blur in `JIVAT_GPU_SKIP`.
  [Note](../reports/engine/2026-11-07-shader-optimisation/README.md).

- 2026-11-08, second round: frame expectations and animation tail. Profiler divides
  `parallel_animation` on the NPC pass and successive cycles after it,
   `pfx_prepare` and `upload_wait` - waiting for synchronous buffer unloading
  on Metal. The mask of the shadows of the fog has its mark `Fog-occlusion`. In the interior on Mac
  particle decal buffer waited for GPU 11,3 ms per frame. Now it's updated without
  expectations: 19,77 → 16,44 ms, 15,43 → 15,24, in the night harbor
  13,60 → 13,20 ms. Close-knit shadow bodies pose in parallel passage
  and searched by slot (#986):  Ryzen `melee_shadow` 2,74 → 0,30 ms
  9,99 / 9,54 / 9,70 → 7,61 / 7,21 / 7,38 ms. Mask of fog with an empty map
  sun does not read map: night harbor 13,63 → 13,40 ms. Early release of blur
  SSAO on flat tiles gave on the market −0,15 ms. The SSAO variants showed that it was
  time goes into iterations after the first and different turns of neighboring pixels:
  one turn per group removes 35–51 % of the complete pass.  Ryzen test bench copies
  source materials on the content, otherwise the change of the working tree did not reassemble
  modified files. [Note](../reports/engine/2026-11-08-frame-waits/README.md).
- 2026-11-08,  SSAO 2×2 did not pass in appearance. I was setting the sample turn
  texel phase in 2×2 block, four phases were in different groups. SSAO blurry
   Mac fell from 4,35 / 7,82 / 5,92 to 3,18 / 5,23 / 2,94 ms more
  half of the winnings gave an early exit: with a general turn, the group maximum
   AO changes are less. In the forest, the group did 3,2 iterations instead of 6,2,
   2,2 instead of 6,8, and the average AO frame of the interior became lighter
  (0,45 → 0,77). No early AO output as base, but blocks visible 32×16
  pixels: blurring ±3 pixel does not smooth out the overall error of the SIMD group.
   4×4 's depth atlas did not accelerate. It didn't come in. `scripts/ryzen.sh` now
  copying the source from `--no-times`: the modified file was not reassembled, and the cache
  the engine saved a broken binary under the hash of new sources. Stand clips —
  `scripts/bench/ssao-clips.bench`.
  [Report](../reports/engine/2026-11-08-ssao-deinterleave/README.md).
- 2026-11-08, depth-mip SSAO. The `SSAO-mips` pass writes thinned
  depth: six levels, texel - depth of one buffer pixel without
  average. A sample further than 20 pixels from its point reads the level
  `floor(log2(d) − 3,3)`, nearest stored-pixel. Her depth is being transferred
  down lean receiving plane. SSAO market-pass
  4,34 → 4,12 ms, in the forest 7,69 → 6,99, in the interior 5,91 → 5,06. Footage in the woods
  19,59 → 19,02 ms, in the interior 16,64 → 15,79 ms. Average AO of a frame within
  0,004 base.  2,3 Threshold Hasn't Accelerated and Lightened the Forest.
  [Report](../reports/engine/2026-11-08-ssao-depth-mips/README.md).
- 2026-11-08, one copy of depth for all SSAO samples instead of a chain of MIPs.
  Analysis of diagnostic assemblies: the tracing step is about 1 ms, early
  the output stops it from 2,7 steps from 8 to the market and 5–6 to the forest and the forest
  interior. If the samples lie next to the pixel, the step is cheaper almost twice:
  floating readings of full-size Depth32F miss past cache.
   `SSAO-depth` (`ssao_depth.comp`) Pass writes depth as large as SSAO, one
  level, and it is read by all samples, without level selection and adjustment for tilt.
  The chain of mips for all samples was no faster than `main`: arithmetic level in
  each sample ate the winnings. Mac against #991: SSAO slurred
  4,14 / 7,16 / 5,11 → 3,73 / 6,31 / 4,30 ms 15,34 / 19,21 / 15,96 →
  15,05 / 18,62 / 15,31 ms. On Vulkan with RTX 3080, the frame rests on the CPU.
  [Note](../reports/engine/2026-11-07-shader-optimisation/README.md#ssao-time-lapse-2026-11-08).
- 2026-11-08, step 0 [tracing](../reports/render-features/2026-11-08-rt-revisit/README.md#steps):
  Vulkan writer `gpu_ns` and `.gpu.csv` by timestamp- Requests, report brings aisles to `gpu_passes`,
   `rt_scene` and `render: rt scene` line show price and size of ray scene. First run
  (Ryzen, RTX 3080,  1920×1080, `-rt 1 -gi 1`, `JIVAT_GPU_PASSES=1`): GPU 6,84 ms
  (p95 7,64), frame 20,11 ms; `rt_scene` 11,18 ms CPU per frame, the scene is reassembled each frame
  (1767 lines on the 1593 frame), at the end of the 20 937 instances 659 BLAS, 5,23 million triangles,
  TLAS 7,3 MB, BLAS 67,2 MB, `buildTlas` 6,7 ms.
- 2026-11-08, [step-step 0](../reports/render-features/2026-11-08-rt-revisit/step-0.md): Ryzen, 3080,
  2560×1440, five-place, `off` / `-rt 1` / `-rt 1 -vsm 0`. Without GPU 2,4–3,1 ms tracing, 7,3–8,0 ms
  (point-blank CPU). `-rt 1` (shadow lamps and GI samples) on +0,9…1,6 ms GPU and 0 CPU; interiors +12,6 ms CPU
  (`rt_scene` 11,3)  +4,2 ms GPU, of which ≈2,9 ms are extra reassembly buffers (5,9 per frame instead of frame 2).
  On the street 26–30 reassembly for a run on 6,7–40 ms. Light shadows with rays (1,87 ms) are not cheaper VSM (1,33).
- 2026-11-08, reason for reassembling the ray scene in the interior ([analysis](../reports/render-features/2026-11-08-rt-revisit/step-0.md#reassembly-of-the-scene)): the test bench puts the hero on the `NW_CITY_TABLE_PEASANT_01` table, and the table and candle on it are mobile vob. The hero's weight wakes up their island Jolt every step, the candle shifts to 0,0007 cm per frame, `syncMovableVob` → `setObjMatrix` → `updateRtAs` (`Static`). Ryzen, 1920×1080, `-rt 1`: 1751 reassembly, `rt_scene` 11,31 ms, frame 20,5 ms;  `movable_vobs=0` — 28, 0,0003 ms, 7,43 ms. It's not noise, it's body movement, so the code hasn't changed;  28.10 (Mac: `MOVABLE_VOBS=0` frame not saved) recording on current `main` and Ryzen is not repeated.
- 2026-11-09, step 1b-1 [tracing](../reports/render-features/2026-11-08-rt-revisit/step-1b.md#1b-1-done): TLAS in Tempest he keeps his memory and is going to in the command frame buffer ( `RT-TLAS`), Metal does not wait for BLAS builds and TLAS. Ryzen, 3080, interior 1920×1080, `-rt 1`, `JIVAT_GPU_PASSES=1`, scene still reassembled each frame  5,9 → 4,27, `RT-TLAS` – (single sending) → 0,28 ms GPU, `rt_scene` 11,18 → 4,42 ms `build_ms` 6,7 → 0,7–1,7 ms frame 20,11 → 13,13 ms GPU 6,84 → 4,87 ms (to – first run of the 0 step above, buffers – from the step series 0);  `shot` matched the `main` (standard average difference 0,03). Mac (M1 Pro under someone else’s)load: `rt_scene` 142,6 ms, frame 158 ms, of which 134,7 ms is synchronous loading arrays of descriptors `vbo`/`ibo`, it waits for the assembly of the BLAS landscape on the GPU; it's going away 1b-2.
- 2026-11-09, step 1b-2 [tracing](../reports/render-features/2026-11-08-rt-revisit/step-1b.md#1b-2-done): ray scene constant. The object has its own slot (the TLAS instance and the `rtDesc` record), the change only marks the object, and the slots take its state at the beginning of the frame. Landscape is built once, buckets are searched by hash. Modified slots leave a patch in the frame, TLAS is collected only in the frame with changes.  Metal has BLAS permanent numbers on the list TLAS. Ryzen, 3080, interior 1920×1080, `-rt 1`, `JIVAT_GPU_PASSES=1`, 1b-1 → 1b-2: cumulator 4,27 → 2,00, `rt_scene` 4,42 → 0,027 ms `RT-TLAS` 0,28 → 0,27 ms (44 % of frames) sum of passes / GPU frame 3,0 / 4,87 → 2,76 / 2,78 ms  13,13 → 7,49 ms (with `-rt 0` — 7,44 ms and 2,0 buffer), lines `render: rt scene` 2094 → 21. A frame of `shot` without frame limit gives 0,05–0,6 % of pixels against the `main` (standard threshold 0,1 %). The reason is not a scene: the `perf-shot` camera is tied to the hero, and he after `goto` settles down in physics with variable pitch, and with twice the shorter frame stands differently on 0,004–0,015 cm.  `ENGINE.zMaxFps=77` ( `main`) — 0,039 % against the benchmark and 0,03–0,05 % against two runs `main`. Mac (M1 Pro under someone else’s)load: `rt_scene` 142,6 → 0,38 ms, no loading expectations in it.
- 2026-11-09, the result of the 1 [tracing](../reports/render-features/2026-11-08-rt-revisit/step-1.md):  `main` `9b983390f`, Ryzen, 3080, 2560×1440, five seats, `-rt 0` and `-rt 1` through one, two laps. Interior: frame 7,39/7,50 → 7,52/7,63 ms (in step 0 s `-rt 1` — 20,06), `rt_scene` 0,027 ms  2,0 buffers as without tracing, the sum of passes converges from the GPU frame to 0,01 ms. Street: `rt_scene` 0,001 ms, no TLAS assembly, p99 market harbour and forest no worse than `-rt 0` more than 0,58 ms. GPU  `-rt 1` +0,65…1,4 ms, of which GI 0,52–1,2 ms. p99 combat – the noise of NPC logic in a fight (`npc_full_tick`, 25–80 ms) in both versions.
- 2026-11-09, step 2 [tracing](../reports/render-features/2026-11-08-rt-revisit/step-2.md#2a-done):
   `-gi 1` samples illuminate hits with all lamps in radius (frame tree, one ray of shadow) and the sun with a beam
  shadow, bounce back from samples of the past frame; samples are flashed in turn (all for ≈0,25 s) into cache RGB9E5,
  new samples - whole, flow to sample. Ryzen, 3080, 2560×1440, five seats: all GI 0,75–1,52 → 0,58–1,32 ms
  (1,32), GPU frame −0,5…0,7 ms,
  without `ShadowMap #1` and SSAO  `-gi 1`; `GI-Alloc` 0,31–0,41 → 0,18–0,25 (hash basket chain in voting, tiles without
  ) `GI-Trace` in 0,13 → 0,05 (new samples only, stream per beam), `LightsTree` 0,18 → 0,09
  (sorting). New `gi_probes_live` / `gi_probes_traced`: 2,2–24,0 thousand live,
  10–868 new-look. The first version with relight in the working group of the sample cost 1,08–4,83 ms.
- 2026-11-09, step 2-1 [tracing](../reports/render-features/2026-11-08-rt-revisit/step-2b.md#2b-1-done):
   `-gi 1` samples are not dependent on the view. lod — camera-distance; the sample lives as long as it is taken by pixels or
  samples of other samples (T 5 s, with a shortage of seats the first leaves the oldest); getting closer to 10 m without a sample
  it is turned on (512 applications per frame); search; samples off-screen are flashed once in the 2 frame. Ryzen, 3080,
  2560×1440, five seats, `main` `7053db46c` → branch: all GI 0,60–1,32 → 0,75–0,92 ms (fight 1,32 → 0,92),
  `GI-Trace` 0,05–0,32 → 0,01 (samples do not die in the frame, in the battle was 870 new per frame, became 5),
  `GI-Lighting` 0,09–0,41 → 0,27–0,38 (2,2–23,8 → 35,6–44,1 thousand.). New meters
  `gi_probes_from_hits` / `gi_probes_freed`: 4–13 / 3–14 framed.
- 2026-11-09, SSAO HR: frame traces 8 from 32 samples, score without
   `1,3·H / (1,3·H + M)` ’s grid of directions is piling up in its half-history
  cell-transferred ([note](../reports/engine/2026-11-08-ssao-temporal/README.md#history-2026-11-09)).
  Ryzen,  GPU: tracing 0,12 / 0,19 / 0,18 → 0,08 / 0,08 / 0,07 ms.
  Mac under someone else's load: SSAO 3,32 / 4,57 / 3,16 ms vs 3,58 / 6,22 / 4,14
  quietly `main`. View at rest within 0,004, clips - sharpness 1,00–1,02,
  flicker 1,00. Disable switch `JIVAT_SSAO_HISTORY=0`.
- 2026-11-10, revision of 2-1 ([analysis](../reports/render-features/2026-11-08-rt-revisit/step-2b.md#2b-1revision)):
  samples of samples are over-lighted by 0,125 with instead of 0,25 c – attenuation of light in the sample chains without resetting twice
  shorter (hut 1,93 → 1,07 s). At the test bench (Ryzen, 3080, 2560×1440, about 126 f/s) relight period 32 → 16 frames.
  Final run of the branch after `main` (`perf-20261110T065038Z-50528`): all GI battle 0,99, 0,96 forest, harbor 0,95,
   0,81 interior, 0,91 ms (market was 0,75–0,92, +0,06–0,09); `GI-Lighting` 0,33–0,47, `GI-Alloc` 0,20–0,24,
  `AmbientLight` 0,19–0,24, `GI-Trace` 0,01–0,02 ms. Scale of storage of sample light (2⁻⁸) and test-counter
  prices do not change.
- 2026-11-10, step 2-2 [tracing](../reports/render-features/2026-11-08-rt-revisit/step-2b.md#2b-2-done):
  irradiation of `-gi 1` samples - harmonics L2 (7 of RGBA16F texels per sample 4 MB) instead of a cube of six faces (3 MB and 3 MB
  backup); time-mixing in place, no copy. Ryzen, 3080, 2560×1440, five seats: all GI
  0,81–0,99 → 0,92–1,09 ms (+0,08–0,14): `AmbientLight` 0,19–0,24 → 0,24–0,31 (7 readings per angle instead of per angle 3),
  `GI-Lighting` 0,33–0,47 → 0,36–0,51. The 6×6 framed octahedron (DDGI) cost 1,09–1,32 ms: `GI-Lighting`
  0,58–0,80 (36 texels × 256 samples per sample,) 32 MB.
- 2026-11-10,  Ryzen: `perf.sh` took base from `game-base.json` as is. After the change of import format
   `main` has two consecutive measurements falling from "base importer format differs" before manual `scripts/ryzen.sh setup`, and after
  it would have fallen branches of the old format. Now the measurement application asks the format of the `content-convert` of its assembly
  and then you get the ready base of that format.  `harbour-night` without `setup`, `game-base.json` indicates format
  `cd97d8ff`: `main` — base `c885037e` (`perf-20261110T163528Z-15561`); `f12baf5b4`  `8bbae833` format - the base
  `600065e8` (`perf-20261110T162737Z-2457`).
- 2026-11-10, 1: `perf-content.sh` copied the `game-base.json` base into the task cache before assembly, without
  converter. On the branch of another import format, the drop fell from "no game base for this engine". Now copying
  is after the assembly of the test bench, and the base of this format is selected by `content-convert` build from a common cache or storage.
   `setup`, `game-base.json` indicates `c885037e` of `cd97d8ff`: `f12baf5b4` (format `8bbae833`)
   `perf-content.sh none none harbour` chose the `600065e8` base, all four attempts of the B B A were completed
  (`perf-content-20261110T173048Z-6067`). Total cache hasn't changed.
- 2026-11-10, step 2-3 [tracing](../reports/render-features/2026-11-08-rt-revisit/step-2b.md#2b-3-done):
  light bulbs in the hits of samples of samples `-gi 1` - the exact average of the cone spot (`spotLight`: integral around the
  lamp base, 8 directions) for each candidate lamp. Ryzen, 3080, 2560×1440, five seats: all GI
  0,92–1,09 → 1,00–1,16  `GI-Lighting` 0,36–0,50 → 0,44–0,58 (+0,02–0,08), other GI passes unchanged.
  Weight formula 2A. The exact average for the selected lamp alone cost the same amount (`GI-Lighting` 0,42–0,57).
- 2026-11-12, eye-adjustment GI ([ 2 step of revising the tracing](../reports/render-features/2026-11-08-rt-revisit/step-2-shade.md#eye-habituation-done-12112026)):
  Ryzen, RTX 3080, 2560×1440, `-rt 1 -gi 1`, `JIVAT_GPU_PASSES=1`, five-place `perf.sh`. Measurement passage `Eye-meter` —
  0,025 ms everywhere (one 16×16 group, grid 128×72). All GI 0,97–1,12 ms. Smoke after veil editing
  0,088–0,105 ms vs. 0,085–0,102 at the threshold base (`main` `8e59d13aa`). Without GI, no measurement pass is placed.
- 2026-11-12, haze under GI across the sky by the camera (D4, [circle 3](../reports/render-features/2026-11-08-rt-revisit/step-2-shade.md#smoke-in-the-shade-done-circle-3-12112026---d4-in-the-sky-by-camera)):
  same five-place.  `Fog-sky` (64 beam from alpha test chamber) - 0,023–0,026 ms, in the forest 0,064; `Fog`
  +0,013…0,027 ms ( `fogLutMs` sample at each cycle segment).  +0,039…+0,092 ms at +0,02 threshold is higher;
   GI 0,98–1,12 ms as before. Without GI, the passage is not put, the haze is the same.
- 2026-11-12, circle 4 ([the sky above and the lighting measurement](../reports/render-features/2026-11-08-rt-revisit/step-2-shade.md#circle-4-done-12112026)):
  `Fog-sky` with 16 rays in the cone - 0,009–0,012 ms, in the forest 0,042–0,044; the haze along with it against the 2 +0,018…+0,032 ms,
  in the +0,079 (forest threshold +0,03). Measurement of habituation with the sample of albedo `Eye-meter` — 0,040–0,042 ms (was 0,025). All right GI
  0,98–1,13 ms.
- 2026-11-12,  5 circle: repeating the `fogLutMs` sample at the beginning of the shaded segment (in the camera) - haze together with the `Fog-sky`
  against 2 +0,010…+0,023 ms in the market, in the port indoors and in combat, in the +0,069 (`Fog-sky` 0,044 - alpha test
  crown). All GI 1,00–1,12 ms.
- 2026-11-12, circle 6: haze transparent under GI by bits of the shadow of the beam - `Translucent` 0,004–0,011 ms  0…+0,001 ms,
  water and reflections unchanged (±0,004). All GI 0,97–1,12 ms.
- 2026-11-13, step 1 [tracing](../reports/render-features/2026-11-08-rt-revisit/step-1c.md#step-1c-done):
  with `-rt 1`, the landscape is loaded in pieces, the piece has two of its own BLAS. Ryzen, 2560×1440, `-rt 1 -gi 1`. Flying:
  p99  11,82–12,34 / 12,27–12,63 ms running/flight, all-terrain 11,93–12,14 / 12,34–12,75. Publication with BLAS —
  p99 ≈1,0 ms. maximum 1,23; `RT-TLAS` — 0,27–0,28 ms; all GI at five 0,96–1,13 ms (integral 0,98–1,13).
  `landscape_view` 210–234 opportunistic 470–489. BLAS landscape +11,6 %. Arrays of buckets of the ray scene are supplemented to 1024:
   10 after downloading 4 new computing pipeline, `main` was 96.
- 2026-11-14, default rays on discrete NVIDIA RTX  Vulkan ([done](../reports/render-features/2026-11-08-rt-revisit/step-default.md#done-1415112026)):
   2026-10-28 recording of the switched-off tracing is no longer about a RTX PC – there are rays, GI tests and the eye’s addictiveness
  included as per the rule, other cards and Mac unchanged. Ryzen, 2560×1440, five seats, series in one:
   GPU 2,63–3,28 → 3,10–4,16 ms, frame within the scatter between circles, except for the interior (+0,24 ms,
  p99 +0,30: `encode` +0,115 ms - passes GI and rays, `rt_scene` +0,03, the clock of the world +0,07). Video card memory:
  580 → 993 MMB without a window in 800×600, 842 → 1232 MIB in 1440p, 981 MMB in the window e2e. Running +0,19 s (4,68 medians and 4,87).

- 2026-11-15,  NPC animation pass to more cores and tail passage according to plan ([PR #1406](https://github.com/kaifaty/GothicAI/pull/1406)).
  On Ryzen, the frame rests on the processor (GPU 2,8–4,2 ms at a 8,3–8,7 ms frame), and about three-quarters of the frame was in one
  flow. Two zone changes `parallel_animation`. One: Pool grain `Workers` 128 → 64 (`JIVAT_WORKERS_GRAIN`),
  posture 1053 NPC goes 17 flow 9. Second: the pass leaves each NPC with a master flow cycle plan
  (face, shadow body, contacts, logical body reconciliation,)and cycles do not read NPC, which has nothing to do.
  Ryzen 3950X + RTX 3080, Vulkan, 2560×1440, 2 repetition, `quiet`. Order of runs: `main` → branch with grain 128 →
  64 → 32 → `main`; `main` in the table - the average of two controls, they diverge by 0,02–0,09 ms.

  | Place | Frame, MS: `main` → grain 128 → grain 64 | p95, ms | FPS | `parallel_animation`, ms |
  |---|---|---|---|---|
  | Market | 8,72 → 8,43 → 7,93 | 10,12 → 9,87 → 9,24 | 114,7 → 118,6 → 126,1 | 2,18 → 1,79 → 1,40 |
  | Forest | 8,35 → 8,05 → 7,77 | 9,50 → 9,22 → 9,02 | 119,8 → 124,2 → 128,7 | 2,24 → 1,85 → 1,51 |
  | Interior | 8,44 → 8,00 → 7,66 | 9,80 → 9,32 → 8,87 | 118,5 → 124,9 → 130,6 | 2,15 → 1,72 → 1,36 |
  | Night harbor | 8,46 → 8,10 → 7,80 | 9,94 → 9,56 → 9,27 | 118,2 → 123,4 → 128,2 | 2,19 → 1,78 → 1,45 |

  Market Zones, `main` → 128 grain → 64: `animation_npc_pass` 1,27 → 1,31 → 0,98 ms (plan is considered in the aisle);
  `logical_body_sync` 0,31 → 0,006 ms – the reconciliation is 2–3 NPC per frame instead of 1053; `melee_shadow` 0,32 → 0,21 ms —
  the body is re-posted around 520 NPC, whose posture in the frame has changed; `interactive_animation` 0,23 → 0,23 → 0,18 ms.
  The plan in these places was not outdated (`npc_tail_full` 0).  32 grains produce as many streams as 64 (limit
  `Workers::maxThreads()`), and it didn't get faster: silence — 64.
   `npc-day-parity` at `full` (dev-ubuntu) – `main` logs and branches coincide, 304 028
  sample; `JIVAT_ANIM_TAIL_CHECK=1` in the test environment - 17,2 million missed steps market, 17,8 million forest, 8,6 million battle,
  divergence 0; `JIVAT_MELEE_SHADOW_CHECK=1` — market and battle over 3,7–3,8 million bodies, discrepancies 0; island 0.
  Limitations: In an open-window shot, the plan becomes obsolete and cycles run throughout NPC, so the battle benefits the game
  only grain (in place of `combat`, the plan became obsolete in 8 frames from the 10).  Mac is not measured: there the frame rests on the GPU,
  a grain-passage 64 borrow 11 flow 10 nuclei M1 Pro instead 9.
- 2026-11-15, peacetime zone and fused NPC bypass before tics ([PR #1421](https://github.com/kaifaty/GothicAI/pull/1421)).
  No win in time: PR leaves the markup of the clock, not acceleration. The plan was to cut back on all rounds
  NPC round tic;  −0,4…−0,8 ms was based on the cost of bypassing the animation tail (0,3 ms), where the cycles were read by the NPC
  field. Here the bypass reads one or two fields and costs 0,02–0,09 ms.
  Measure Ryzen 3950X + RTX 3080, 2560×1440, 2 repeat first version of the branch (`ba31010e3`, with a merged bypass and plan
  missing Ragdoll preparations) against the nearest control `main` (`270dfe570`). Scene, Ms, `main` →
  branch 7,86 → 7,93; forest 7,43 → 7,37; interior 7,54 → 7,58; night Harbor 7,66 → 7,66 – within noise
  the (first control of the same `main` gave on the market 8,47). `world_logic` market 3,13 → 3,21, `prepare` 0,33 → 0,30.
  New Zones, Market, MS per frame: `npc_pre_tick` 0,23 (almost everything – simulation level calculation), `interactive_tick` 0,33
  (it bypasses all interactive objects, most of them are idle), `npc_policy` 0,09, `triggers_tick` 0,03,
  `npc_tick_near` 0,02, `npc_perception` 0,01, `collision_zones`  `npc_sort` is near zero; leftover
  `world_logic` — 0,08. The rest of the time `world_logic` - Ticks `npc_simplified_tick` 1,40 and `npc_full_tick` 1,02.
  The plan for skipping the preparation of ragdolls removed to the surge: it gave no more 0,05 ms, and required resets in scripting
  in ways where every forgotten reset is a silent misbehavior; the review found that the plan was outdated in almost every market
  frame. The final version (`42a0de880`, no plan) was not measured in the test environment.
  Checks of the final version: `npc-day-parity` day at `full` (dev-ubuntu) - `main` magazines and branches coincide
  by-byte, 304 028 sample; island 0; the order of the merged bypass keeps `preTickOrder` in `gothic-body-watch-test`,
   `refreshMeleeFighter` transfer by tick drops it.

- 2026-11-20, heating up the video card and the frequency log in the test environment ([PR #1670](https://github.com/kaifaty/GothicAI/pull/1670)).
  The second run in the window application was slower than the first: in pairs #1652 framed GPU +0,26…+0,83 five-species
  `perf-trees`. For raw CSV eight applications, the reason was RTX 3080 heating, not a place in the application. Almost all the passes of the second
  single-shoot, 5–9 %.  `TAA` Passage at first run after 16 and more than minutes without window measurements —
  0,159 ± 0,001 ms in six applications, the second – 0,167–0,170 ms. Two applications submitted with a gap 2 s, gave
  "slow first" launch of second application.  `nvidia-smi` log application (one `gq quiet`, 10,4 min
  the window, the `16340ba48`) committ, showed: 42 → 87 °C,  `0x20` (SW Thermal Slowdown) with 80 second, frequency SM
  1832 → 1600–1700 MHz. The heating reached the ceiling of 300 s After that, two launches of one binary diverged
  `TAA` and `SSAO-blur` at −0,2…+2,1 %, by frame outside the forest and on the aisle at +0,14 / +0,15 / +0,20 / +0,25 ms
  ( +0,83 / +0,43 / +0,26 / +0,43 ms)was the SM frequency was the −1,0…−1,4 %. Inside the −0,53 forest ms entirely
  gave `GBuffer` without frequency difference. Raw data — `/mnt/shared/gothic-ai/perf-stand/runs/perf-20261120T132526Z-25053/`
  on Ryzen, [analysis](../reports/compute/2026-11-20-gpu-warmup/README.md).
  Open: the frequency after warming up still slips (≈1,4 % per launch), and `GBuffer` inside the forest walks to 0,5 ms itself.
  Completely remove the slide can fix the frequency of SM (`nvidia-smi -lgc`, you need `sudo`) – the user’s decision.

- 2026-11-25, [ CPU loading of the city and the deserted place](../reports/performance/2026-11-25-cpu-city-wild/README.md):
  `market` and `forest` one run on the current `main` (`ebedc45b5`, native-base v3, catalogue 8),
  Ryzen, Vulkan, 2560×1440, permission. Both places rest on CPU: p50 7,01 ms
  (mean 7,27; `world_logic` 2,64, `npc_simplified_tick` 0,80, `parallel_animation` 1,13),
  forest p50 7,12 ms (species 1–3 mean 6,8–7,9). The city on the median is no longer more expensive than the forest
  (15 november: 7,86–7,93 Market vs. Forest 7,37–7,43). GPU 4,3–4,4 ms, `fence_poll` ≤ 0,04.
   `forest/view-4` has nine `present` failures over ~1 s (window system, p. #1686) —
  not the engine, the view is excluded from the comparison. The base of the new format has been prepared
  `content-convert resolve` from the combined database of the same installation and published in the repository.

- 2026-12-19. Split surface paging, wake, map, face and recording timings. Compare the same camera height changes, direction reversals, city walk and waterfall contacts with serial and parallel recording. The recording thread uses the sun decision prepared with the scene and no longer retains the simulation camera. Chunk destruction still waits for recording.

## Next steps

In order of expected winnings on Mac; every step, before and after
on this test bench.

1. SSAO (3,7–6,3 ms after copy of)depth: the trace step is ~0,6 ms,
   in the forest there are almost 6 steps 8; it's the iteration itself —
   projection, hit and hit grid.  2×2 's deinterly did not pass in appearance
   ([report](../reports/engine/2026-11-08-ssao-deinterleave/README.md)).
   Next – less pixels per frame with accumulation under TAA or visibility mask
   (Therrien 2023) instead of the grid; both changing appearances, override
   clip-on `ssao-clips.bench`. Accumulation disassembled in
   [study](../reports/engine/2026-11-08-ssao-temporal/README.md):
   8  32 saves 0,8 / 2,4 / 1,7 ms (market/forest/interior).
   With 2026-11-09 SSAO accumulates on personnel ([history](../reports/engine/2026-11-08-ssao-temporal/README.md#history-2026-11-09)):
   trace to Ryzen −33…−61 %, on Mac under load around −0,3 / −1,7 / −1,0 ms;
   quietly Mac. Next on SSAO – copy of depth and blur,
   it's more than half the price on the market.
2. Mask of shadows of fog (`Fog-occlusion`, 0,8–1 ms): cheaper during the day, about 0,6 ms
   it is also left with an empty map.
3. MetalFX Temporal: motion vectors and camera shaking instead CMAA2,
   basis for accumulation of SSAO and fog by personnel.
4. CPU: PC-only #986 frame 7,4 ms `world_logic` and `tick`
   (NPC logic by parts per frame, spatial grid for who is "next to you");
   assembly with `-fno-semantic-interposition`, ThinLTO and PGO.
5. Small: static shadow cache, MetalFX output immediately into drawable without a copy,
   GBuffer tiles; drawdown.
