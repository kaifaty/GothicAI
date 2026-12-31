# Jivat V4.5 and Unreal Engine 5.9 forest benchmark

## How it works now

This opt-in Windows benchmark renders 1,024 instances of spruce A and the same terrain without trees. Both applications read the same five static views and 121 camera poses along a 19.2 m flight. It runs separately from the game and from the `.bench` dispatcher. No game settings or installed assets change.

- [prepare.py](prepare.py) fits rotation and positive scales to each original shoot matrix. It preserves the attachment point and minimises vertex displacement because UE transforms cannot store shear. Both paths use this fitted tree. The script checks the packed placements, fits the terrain through the trunk bases and validates 26 UE inputs.
- [Forest.cpp](Native/Forest.cpp) links the V4.5 island services and renderer through [Forest.cmake](Native/Forest.cmake). It uses Vulkan, adaptive needle thinning and five voxel levels. The measured tree has 584 pages and 17,897 clusters.
- [BuildForest.py](Forest59/BuildForest.py) builds a trunk and 15 opaque shoot meshes in UE. [ForestMode](Forest59/Source/Forest59/ForestMode.cpp) places 7,175 shoots per tree as a [Nanite Assembly](https://dev.epicgames.com/documentation/en-us/unreal-engine/nanite-assemblies) with [Voxelize](https://dev.epicgames.com/documentation/en-us/unreal-engine/nanite-foliage), then instances the tree with one ISM component. The measured assembly has 643 pages and 35,748 clusters. The editor checks assembly structure and the standalone DX12 game checks the active Nanite proxy on every view.
- [BuildWind.py](Forest59/BuildWind.py) builds the same tree a second time as a skeletal Nanite Assembly on the game's 274 bones. The Dynamic Wind plugin poses it.
- [ForestPass.ps1](ForestPass.ps1) separates timing from readback, validates the application receipts and collects NVIDIA telemetry. The [viewer](viewer.html) compares full-resolution captures offline.

Both paths use 2560 × 1440 at 100% scale, 67.5° vertical FOV, a 10 cm near plane, a 384 MiB geometry streaming budget and virtual sun shadows. Wind is off unless [requested](#wind). Frame caps, VSync, upscaling, AA, GI, hardware ray tracing, screen-space reflections, SSAO, motion blur and bloom are off. The scene contains no foliage cards. Each renderer applies its own one-pixel detail criterion.

## Crown sectors

The native Forest59 probe groups hybrid spruces into sectors of 4 × 4
or, for split sectors, 2 × 2. Each sector has a voxel crown and a separate
opaque wood mesh with the same ground anchor. The game and UE scenes keep
their existing representations. Use the fixed hybrid spruce and the
`tree-cost-X-Y` placement keys from the 32 × 32 comparison scene.
With NumPy installed, run the offline packer once for this scene.

```powershell
python scripts/bench/forest59/pack_sectors.py fir.clod range.json sectors.gpu
.\Forest.exe cook-wood fir.glb range.json sectors.gpu
if ($LASTEXITCODE) { throw "Wood conversion failed" }
$env:FIR_SECTORS = (Resolve-Path sectors.gpu).Path
```

The packer writes 64 sectors. The measured 175-sector layout requires
the separate adaptive FGP2 cache and its matching `split.json`. Every
repeated tile must use the same tree rotations and translated positions.
Set `FIR_PLAN=1` to reserve pending payload for predicted crown demand.

The standard six views use `Forest59/SourceData/Ground.bin` and 180
timed frames per static view. Setting `FOREST_SCENE` to `sceneN.json`
(N = 1024, 4096 or 16384) explicitly selects the scaled comparison.
Provide matching `groundN.bin` and `cutN.json` beside it. This adds
a seventh camera track and uses 72 timed frames per static view.
In this mode `FOREST_FRAMES` adds selected transition frames only.

Pass the same scene through `FOREST_SCENE`. Without `FIR_SECTORS` the
native probe uses individual firs throughout. FGP2 contains per-material
cluster counts and the baked page data. Use a matching cache from trusted
local output. Regenerate it after changing placements. FGP1 lacks the
material counts and ground anchors and is incompatible.

Run `cook-wood` once before rendering. It runs without a graphics device.
Use the 1,024-tree tile even for the 4,096 and 16,384 scenes made by
repeating it. For the 175-sector adaptive cache, keep `split.json` next
to the scene. The command consumes the GLB and adjacent hybrid CLOD.
It writes the shared rigged `individual.clod` and one static CLOD per
sector in a fresh `sectors.gpu.wood/` directory. Keep it alongside
`sectors.gpu`. Rebuild into a fresh path after a recipe, source or
layout change. The reader checks the GLB and source CLOD identity,
recipe version, first tile transforms, sector anchors and CLOD payload
checksums. Missing or stale geometry stops the probe. There is no
runtime simplifier fallback.

Material 0 must contain only LOD0 triangles.
The meshoptimizer simplifier selects original vertices, retaining the
skin, normals and UVs. Four cuts share the whole-tree bounds and rig.
At a one-pixel error threshold, the 2.5, 7 and 13.5 cm selection constants
switch cuts approximately 27, 75 and 146 m beyond the near side of the
bounding sphere at 1440p. These constants tune the probe for this tree.
They do not bound geometric error on arbitrary assets.

At the far end of the crown blend the sector draws a single mesh with
128 triangles per stem on the reference spruce. Opaque wood switches
discretely. Overlap would draw both surfaces without a coverage mask.
The sector remains visible until all individual members are ready.
The same shadow invalidation region covers both exchanges. Repeated tiles
share both proxy assets under `FIR_SHARE`. The converter prints triangle counts.
The runtime loads all wood cuts into the existing resident page pool.
These settings apply to the Forest59 spruce only.

At 1440p the 40 cm grid reaches 2.5 pixels at about 172 m from the nearest
point of the sector envelope. A 32 m band centred there uses complementary
pixel masks in the voxel visibility passes. Individual crowns cast shadows
through the overlap. At its far edge the owners release their draw
reservations and instance slots. On approach, restore them from saved
transforms up to three updates ahead, limited to 18 m of predicted camera
travel. A hidden group reserves instance and draw storage without replacing
its proxy or casting shadows. Stopping, reversing or cutting the camera
cancels the prediction. Rebuild the sector priorities every frame. Update
resident groups first, then restore missing groups in the camera cone
nearest first, other demanded groups and finally speculative groups.
Keep a whole unmasked proxy for a delayed group. Stop starting releases
after 250 µs and creations after 520 µs from the start of the update.
These are soft limits. A group of 16 is indivisible and its final cost
can exceed the remaining time. Hide deferred releases immediately.

During a handoff, the last valid sun shadow can stay until the page's
refresh turn. `VisualObjects::Item::updateCrownSector` checks the exact
static revision and records the bounds when the caster changes.
`vsm_cache_crowns.comp` remembers individual sector membership in the
existing history key so that removing a GPU job, even at the tail of a
repacked list, no longer forces an immediate redraw. This applies only
during a tracked spatial update with gradual near-crown caching active.
A simultaneous wind, fatness or deformation eligibility edit disables
this shortcut for the frame. A camera cut signalled by `Camera::markCut`
disables it for the first two rendered VSM frames of the new shot. Fast
flight alone can break TAA history without changing the shadow policy.
On a protected frame with a tracked exchange, no simultaneous crown
edit and a sun elevation of at least 30 degrees, the near cache can
admit 512 pages instead of 256. Pair-list backoff takes precedence.
If the pool is full and fewer than 256 slots remain free, one quarter
of the current offscreen pages can return their slots for the next
frame instead of one sixteenth. Lower sun keeps both original rates
because a shadow page projects onto more than twice its area on level
ground. BVH traversal keeps up to 640 intersections per instance in
workgroup memory before falling back to a scan.

The solar caster can use a different geometry level from the camera.
For each cache-eligible crown, `vsm_cache_crowns.comp` measures the
distance from the eye to the crown sphere swept away from the sun.
This protects a nearby receiver even when the tree is far away.
Beyond two centimetres per pixel of radial distance, allow twice the
geometric error on sun mip 2 and above, capped at eight texels.
At default settings this gives 1, 1 and 8 texels on mips 0, 1 and 2+
respectively, versus 1, 1 and 4 nearby. All nodes of a crown use the
same tier for parent and child tests. Lamp shadows, the two finest sun
mips and the visible tree keep their original selection. A spare bit in
the instance flags controls the cut for new draws. Moving the eye does
not invalidate world-space pages. Existing pages can keep the previous
silhouette until the next regular refresh, including in still weather.

Compare the same placements at 5, 15, 30, 100 and 300 m, in flight and
across camera cuts. Check both calm and wind at high and low sun.
Use `JIVAT_VSM_STATS=frames` outside timing runs for per-mip pairs and
dropped work. `JIVAT_VSM_CROWN_TEXELS=1` forces one texel throughout.
With `JIVAT_VSM_CACHE=0` the full redraw uses the original mip rules.

Missing pages, hard resets and urgent invalidations still require fresh
shadows. The cached silhouette can briefly show the previous
representation. The default cycle takes 16 frames and hidden or
budget-limited pages can take longer. Use
`JIVAT_VSM_LATE_TURNS=0` to disable gradual refresh across the cache.

Compare matching `pass` and `cut` tracks. Collect `JIVAT_VSM_STATS=frames`
separately from timings. Check `changed`, `dirty`, `uncached` and voxel
pairs against the sector log. The difference between `active` and
`overlap` counts proxies casting shadows. Its net change misses exchanges
in opposite directions. Compare the creation and release schedules before
attributing image differences to shadows. The soft time limits can change
which groups are visible on the first frame after a cut.

#### Visibility memory

`DrawCommands` reserves 16 MiB for streaming sets between 4 and 16 MiB.
Larger sets keep the existing 32 MiB step. Above 12 MiB the tree pose
buffer grows by 524,288 bones (24 MiB) at a time. When both required
wind samples are calm the buffer does not grow. The pose dispatch still
writes metadata for visibility and shadows. Without motion vectors
only slot zero is used. A frame in this mode invalidates previous pose
reuse so enabling motion vectors again computes both poses.

The main VisBuffer uses six 32-bit words per payload slot for index lists
and deferred Hi-Z records, down from twelve. The payload itself is unchanged.
Four ranges each hold two queues growing from opposite ends. They pair
one-sided HW with SW, one-sided alpha with SW alpha, two-sided alpha
with displacement, and two-sided HW with voxels. Each admitted payload
takes one raster route. Displacement fallback adds a regular HW entry
only once for that payload. The second pass appends alpha entries and
uses fresh opaque counters within the same overall payload capacity.
The last range stores two words per rejected cluster. The paged ID
identifies the resident header, so the retest can derive the word offset
and debug level. The page flag temporarily carries the debug switch.

These are automatic storage choices. For a renderer change, check both
producers, shoot ordering, alpha, displacement, voxel and HW/SW consumers
against `vis_queue.glsl`. The spruce replay covers opaque wood, shoots
and voxel crowns. It does not validate all material or device paths.

Size the visibility buffers for resident crowns, wood and queued demand.
Count retiring storage once, since new groups can reuse its capacity.
While releases are pending, keep the previous capacity if it is larger.
Once the queue drains, let the allocator shrink the buffers. The hint is
part of the draw snapshot and never adds draw commands or instances.
This avoids holding several generations of large buffers while the GPU
finishes the previous two frames.

Shared model pages, transform records and sector hierarchies stay resident.
Individual stems follow crown residency. The page pool and instance allocators can
retain capacity. A single GPU shear per sector follows the world wind
around the mean ground height. It cannot reproduce independent branch
motion or the elevation of every root.

Use `check` to capture matching poses with and without wind. The probe
reports live individual crowns, overlap, allocations and releases.
Check that every resident crown has a stem. Count the trees in each
resident sector, including hidden groups, to validate the live count.
Across frames, prepared minus used and cancelled equals predicted hidden
groups. Hidden also counts groups awaiting release (retiring).
The waiting counter tracks demanded groups still drawn as proxies.
The lead counter sums frames between preparation and use.
The prepareUs counter sums CPU microseconds spent on new reservations.
Count cold arrivals separately on cuts and during continuous travel.
Inspect the incoming and outgoing switch. Use separate interleaved `run` launches
for GPU time, frame intervals and board memory. See the [experiment
log](../../../docs/trees-plan.md#log).

## Wind LOD study

The native scaled probe uses `FOREST_WIND_LOD` with `FOREST_WIND=1`.
Use 0 for the existing algorithm, 1 for the rig and sector front, 2 for
cached sun-page updates and 3 for both. The fifth control uses 0 with
`FOREST_WIND=0`. The probe rejects other LOD values. The selector defaults
to 0 and does not change player settings.

Projected tree height controls local rotations. Shoots fade from full at
1200 pixels to inherited motion at 500. Whorls fade from 500 to 200.
The trunk keeps the normal screen-space rest threshold. The solver uses
the corresponding view for each pose and keeps all skin indices. This
saves local rotation and composition work, but still writes the active
palette each frame. Sector up axes lean with the travelling pressure
front at the group anchor. Trees within one sector share that response.

For cached moving crowns, multiply the sun refresh period by two or four
when the smaller of the camera and sun footprints exceeds 0.5 or 1 local
cm. Keep the 64-frame limit, the fastest overlapping request and the
existing handling of new or removed casters. Refresh with the actual
pose. This estimate does not bound motion over the entire interval.

For video, set `FOREST_WIND_MOTION=1` and `FOREST_TAA=1` only in check
mode. After the ordinary samples the probe emits 61 PNGs per segment
at two ticks per capture. The 5, 30, 100 and 300 m cameras ramp the
wind scale from zero to one and back over 120 ticks. The final segment
uses the normal flight with steady wind settings. Compare the same
ticks and keep captures out of timing runs.

## Wind

`FOREST_WIND=1` turns on the game's wind in Jivat, `-ForestWind` plants the swaying spruce in UE. Both clocks advance 33 ms a frame, whatever the frame costs, so a slow frame does not make the crowns jump further.

- **Jivat** poses 274 bones per tree on the GPU: trunk, whorls and branches, with the game's gusts. Distant trees come to rest.
- **UE** uses its own path for Nanite foliage: an instanced skinned mesh with the experimental Dynamic Wind plugin and its default simulation. Every trunk vertex and shoot has the same two bones and weights as in the game. By default UE stops posing trees below 10% of the screen (`r.Skinning.DefaultAnimationMinScreenSize`), and that default stays.
- `-ForestWindSpeed=` and `-ForestWindAmplitude=` set the UE wind. The two wind laws differ, so match the travel of the crowns in captures of a held camera, not the metres per second. With `-ForestWindAmplitude=4` at the default speed most of the frame travels as far as in the game (1–8 px of 2560 from the `close` view). At the default amplitude of 1 the UE crowns move about a third of that. A shoot right in front of the camera still swings about three times further in the game.

Measured on 2026-12-25, frame time in ms, 2560×1440, RTX 3080, medians of the runs. The engines took turns on the same PC:

| View | Jivat calm | Jivat wind | UE calm | UE wind |
|---|---:|---:|---:|---:|
| Inside | 8.1 | 11.5 | 9.4 | 45.1 |
| Near 30 | 6.4 | 7.8 | 5.7 | 13.6 |
| Far 100 | 3.7 | 4.7 | 4.0 | 6.6 |
| Far 300 | 3.9 | 3.9 | 4.1 | 4.5 |
| Close | 8.0 | 10.1 | 8.7 | 36.9 |
| Flight | 9.4 | 11.8 | 15.0 | 49.0 |

- **Where the difference comes from:** UE redraws the shadows of every swaying tree each frame, 34.5 of 46.2 ms of its GPU time inside the forest. Jivat redraws a page under a swaying crown once in 16 frames, so a shadow can lag behind its branch by that much. With `JIVAT_VSM_WIND_TURNS=1` it redraws them each frame as well and takes 39.9 ms inside, 30.5 close and 41.3 in flight.
- **UE settings tried in the wind:** `r.Shadow.Virtual.DynamicHZB=1`, `r.Shadow.Virtual.Cache.ForceInvalidateDirectional=1` and `r.Shadow.Virtual.DeferredInvalidationBudget=256` left the inside view at 39–53 ms. Shadows that ignore the wind were not measured.
- UE calm is its last run: two earlier ones shared the PC with other load. Its wind figures are medians of three runs, Jivat's of two.

`FOREST_SCENE` and `-ForestScene=` select another camera path. `FOREST_FRAMES=1` and `-ForestFrames` save every pose of the flight.

## Reproduce the comparison

### Prepare the inputs

Use a **separate checkout** of the [measured renderer](https://github.com/kaifaty/GothicAI/commit/c2b5822cbcb48bd1849ff98590454903644a4fa6) on the preparation host and on Windows. The main branch can evolve independently. The native build requires the V4.5 shoot renderer, converter and exporter from this revision.

The V4.5 pilot input directory is external to Git. The local run used `.bench-out/v45/base` in the renderer checkout. Supply the original `worlds/NEWWORLD/vobs.d/tree-cost.json`, `meshes/trees_fir/OWN_TREE_FIR_A.glb`, `materials/materials.json` and six DDS files under `materials/trees_fir` for the bark and boughs (albedo, normal, ORM). The exporter checks the layout, GLB and albedo against their reference hashes. Keep the requested output directory fresh. The script writes only there.

From the checkout containing this benchmark, with `RENDERER` and `BASE` pointing to those directories, use the [engine build prerequisites](../../../docs/development.md) and Python 3.12. The reference preparation used macOS.

```sh
git -C "$RENDERER" rev-parse HEAD  # c2b5822cbcb48bd1849ff98590454903644a4fa6
cmake -S "$RENDERER/Jivat" -B "$RENDERER/.bench-out/forest-tools" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$RENDERER/.bench-out/forest-tools" --target content-convert
uv run --no-project --python 3.12 --with numpy==2.5.5 --with scipy==1.18.1 --with pillow==13.0.0 \
  --with shapely==2.2.0 --with contourpy==1.4.0 \
  python -B scripts/bench/forest59/prepare.py "$RENDERER" "$BASE" \
  "$RENDERER/.bench-out/forest-tools/jivat/content-convert" .bench-out/forest59
```

Copy only `.bench-out/forest59/bench` to a fresh Windows directory without spaces. Keep the generated inputs, binaries, editor files, logs and captures outside Git. The reference SHA-256 of `Forest59/SourceData/forest.json` is `7003a43f22a3b9db32b8677de1f10446fca395f25ddf76869d0ff88f483a8f6f`. Check it before comparing to the table below. Floating-point libraries can change the fitted transforms.

### Build and capture on Windows

Use Visual Studio with x64 C++, Windows SDK, Git, Ninja, CMake, Vulkan SDK, one NVIDIA GPU with at least 7,200 MiB free and UE 5.9 with the editor plugins listed in [Forest59.uproject](Forest59/Forest59.uproject). On the shared machine, hold the worktree lock using [RemoteWinLock](../../ryzen_win.py) during builds and runs. Use the desktop GPU only while it is free. From the copied `bench` directory, set `$Renderer` to the reference checkout and `$Engine` to the UE installation root. Use Windows PowerShell.

```powershell
$ErrorActionPreference = 'Stop'
.\Native\Build.ps1 -Renderer $Renderer
.\Forest59\BuildForest.ps1 -Engine $Engine
.\ForestPass.ps1 -Tag check -App editor -Scene forest -Engine $Engine
.\ForestPass.ps1 -Tag prime -App game -Scene forest
foreach ($app in 'native','game') {
    foreach ($scene in 'empty','forest') {
        .\ForestPass.ps1 -Tag vis -App $app -Scene $scene
    }
}
.\ForestPass.ps1 -Tag repeat -App game -Scene forest
foreach ($app in 'native','game') {
    foreach ($scene in 'empty','forest') {
        .\ForestPass.ps1 -Tag test1 -App $app -Scene $scene -Timing
    }
}
foreach ($app in 'game','native') {
    foreach ($scene in 'forest','empty') {
        .\ForestPass.ps1 -Tag test2 -App $app -Scene $scene -Timing
    }
}
```

[BuildForest.ps1](Forest59/BuildForest.ps1) builds the editor module, imports into an empty project and packages a Development game. A repeated import or an existing pass directory stops the script. Use a fresh output for a new series. Timing uses the two standalone executables. The editor pass only checks the assembly.

### Validate results

Copy `passes/` back into the prepared `bench/` folder. Run these commands there with Python, NumPy and Pillow. Open `viewer.html` locally for the eight matched views. The checkbox switches to the empty controls.

```sh
python3 -B measure.py passes/test[12]-*
python3 -B series.py
python3 -B compare.py vis-native vis-game repeat-game
python3 -B ridge.py passes/vis-native-empty passes/vis-game-empty
```

[measure.py](measure.py) writes per-run `intervals.csv` with temperature, clock, power and whole-board memory samples. Short views can have no sensor sample. [series.py](series.py) validates all eight runs and writes `comparison.csv`. It checks timestamps, shot order, device name, GPU history and foliage paths before pooling the two repeats. UE GPU timestamps arrive asynchronously. The table uses application frame-start intervals in both engines.

Capture passes warm up for exactly 95 frames on the first view and 30 on subsequent views. Jivat advances its sky with each draw. A wall-clock warmup shifted the clouds between populated and empty captures and corrupted the silhouette mask. The comparison stops if the top 280 rows of clear sky change by at least six levels in any channel, the lowest mask threshold.

A cold UE launch produced an unusually dark first view, even after 12 seconds. Exclude the separate `prime` process from comparison. Check the first view again in `repeat`. Warm reference medians were 17.91–18.57 on a 0–255 luma scale, compared with 7.01 in the dark capture. A difference above two levels between the two post-prime medians stops the comparison. This is a repeatability check within UE. It cannot establish lighting parity between engines.

Timed passes warm up for at least 95 frames and 12 seconds on the first view and 64 frames on subsequent views. Both applications allow two frames in flight. Each timed run has 180 marks per static view and 121 for the flight. Excluding cuts leaves 179 and 120 intervals per run. FPS is 1,000 divided by mean milliseconds. The forest increment subtracts the mean of the empty run on that engine and view. It includes changes in ground visibility and shadow work.

## Baseline and limitations

15 December 2026 · Ryzen 9 3950X · RTX 3080 10 GiB · driver 621.47 · Windows 11 · UE 5.9.0 CL 61469031. [Baseline CSV](baseline.csv) includes per-repeat means and empty controls. The original offline evidence is under `.bench-out/v45/ue59/` in the renderer checkout. Timings are in milliseconds.

| View | Jivat mean / p95 | UE mean / p95 | Jivat increment | UE increment |
|---|---:|---:|---:|---:|
| Inside | 36.05 / 38.07 | 9.64 / 10.27 | 34.62 | 7.17 |
| Overhead | 21.30 / 22.59 | 6.00 / 6.48 | 19.53 | 3.40 |
| Far 100 | 6.83 / 7.67 | 4.22 / 4.66 | 5.23 | 1.65 |
| Far 300 | 4.02 / 4.55 | 4.22 / 4.69 | 2.35 | 1.63 |
| Close | 20.55 / 22.00 | 9.04 / 9.72 | 18.95 | 6.43 |
| Flight | 34.02 / 36.76 | 15.57 / 17.93 | 32.43 | 12.91 |

**The Jivat column lacks the shadows of nearby trees.** Until 23 December 2026 the probe left the camera's target at the world's origin, 540 m from the trees, and the sun's page grid is centred on that target. The probe now moves the target with the camera, so compare new runs only with runs of the fixed probe.

`FOREST_TAA=1` turns on the game's TAA. Timed runs leave it unset.

The flight averaged 29.4 FPS in Jivat and 64.2 in UE. Both exceeded the 8.33 ms target. Only two repeats were taken, with varying clocks and temperatures. Recheck small differences, especially at 300 m. The results apply to these exact builds and settings.

The fitted rest pose differs from the original tree by 2.73 mm RMS and up to 101.68 mm. Some vertices on 71 shoots moved over 50 mm. The cross-engine input bound before UE import was 0.00067 mm. [ridge.py](ridge.py) checked the terrain skyline at `far-100` with p95 error at most one pixel. [compare.py](compare.py) measured 95.1% silhouette intersection over union above that ridge using filled versus empty frames with RGB thresholds 6–32. The lighting, sky, tone mapping and internal gaps still differ. Three flight snapshots cannot establish temporal stability, wind quality or close-range needle depth parity.
