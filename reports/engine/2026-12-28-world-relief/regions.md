# Three-world relief overlay (#2947)

## How it works now

Start with an untouched snapshot of installed content and the
[regional bake](staging.md) including the [carpet fix](khorinis.md).
Use the same converted base and converter as the inventory. Run with
Python 3.11+ and NumPy. Keep both inputs for rollback.

```sh
set -eu
python3 scripts/content/world/region_relief.py "$BASE" "$INSTALLED" "$REGIONAL" "$OUT"
for world in NEWWORLD ADDONWORLD OLDWORLD; do
    B="$BASE/worlds/$world"
    S="$OUT/worlds/$world"
    mkdir -p "$S/chunks"
    for chunk in "$B"/chunks/*.glb; do
        dest="$S/chunks/${chunk##*/}"
        test -f "$dest" || cp "$chunk" "$dest"
    done
    "$CONVERTER" cook-world "$B" --content "$S" --out "$S"
    "$CONVERTER" verify-cooked-world "$B" --content "$S" --out "$S"
    "$CONVERTER" build-collision "$B" --content "$S" --out "$S" --same
done
```

Use a fresh output directory. Discard partial output on error. The
[assembler](../../../scripts/content/world/region_relief.py) scans all
three original scene inventories for movement risks and rejects conflicts
with installed material records, maps or the arch. It keeps existing
world edits, including seven Khorinis chunks. Only the bandit arch adds
geometry (two triangles). The other two regions use newly cooked catalogues
and full-resolution collision from unchanged base geometry. No region moves.

Select the finished root with `JIVAT_CONTENT`. To revert, select the
untouched installation again. Switching off `JIVAT_DISPLACEMENT` alone
keeps projected colour and the edited arch. No engine comparison switch
is needed. The working installation and distribution feed are unchanged.

## Material coverage

| World | Selected / inventory m² | Selected / sampled pixels | Static boulders |
|---|---:|---:|---:|
| Khorinis | 1,615,422 / 1,672,579 | 1,193,230 / 1,193,311 | 451 / 451 |
| Valley of Mines | 830,940 / 1,096,450 | 337,161 / 414,858 | 729 / 729 |
| Jharkendar | 1,595,958 / 1,596,615 | 642,942 / 642,942 | 261 / 261 |

The [inventory](README.md) counts L0 rock, cave, arch and boulder
surfaces, including excluded fixtures. Of the missed pixels, 77,695 are snow. The other 83
belong to STEIN_06 at the arch and STONEDRAGON_RELIEF_02. Coverage
measures key assignment, not visible depth or contact.

The [57 assignments](../../../scripts/content/world/relief_sets.py)
are global. Shared keys retain a single palette across regions.
The Valley uses 8.60 m grey beds, 13.60 m brown rock and
4.76 m volcanic detail. Jharkendar uses 3.66 m canyon beds, 5.40 m
temple stone and 16.28 m mossy slopes. Keep carved relief, ice cave
walls, shared fixtures and unapproved transitions on their original
materials. The six overlapping pilot records match the installation,
including road UVs, soil and all twelve carpet slices. Existing masonry,
paving, water, plants and moving meshes retain their own rules.

## Plan and log

### Accepted technical baseline

The owner accepted `regional-52` as a staging baseline with the frame
budget exceptions and the 24 unresolved original contacts described
below. No installation or feed change. Keep the twelve [original
exclusions](staging.md) and retain the original snow for
`OW_ICEDRAGON_MOUNTAIN_02.TGA` through `_06.TGA` as decided in #3140.
This leaves 52 new rock keys. The local pre-cook snapshot is
`~/.local/share/gothic-ai/relief2938/2947/accepted/`. Use the cook
steps above on a copy before launching it.

Offline verification found 206 material records, 69 verified regional
maps and 1,110 files. The material index SHA-256 is
`54cdb45b4d59877220da33018e8994515b90492664bac3cc432748432d63c706`.
It matches the measured index after removing only the five snow records.
All 154 installed records and all other original files were preserved.
The arch matches the measured version. The grass strip was visible at
both ends of the ledge pan with the restored carpet layers.

All GPU and visual observations below concern the **57-key** build.
The accepted subset was not timed again. The earlier Valley coverage
was 1,086,518 m² and 414,856 sampled pixels. No static boulder uses
a held snow key.


The installed snapshot has 154 records and 1,079 files. It includes
16 additional `sfx/SCA_*.WAV` files outside the recorded installation.
Preserve those files on both sides. Before cooking, the measured candidate has
211 records and 1,114 files. All original files except the material index
match byte for byte. All 73 regional map references passed size and SHA-256
checks. The extra 35 files are 34 maps and the same arch chunk as #2946.

### Checks and limits

Both Khorinis copies passed the converter check for 403 cells. The
cooked count went from 568,213 to 568,215 triangles. After cloth
extraction, collision retained 566,933 and 566,935 triangles respectively
with zero simplification error. See the [arch walk and support checks](khorinis.md).
No waypoints or static transforms changed.

On the original visible L0 mesh, all 261 Jharkendar stones intersect
terrain. In the Valley, 682 intersect terrain directly, 17 via other
stones and six more touch other static objects. The remaining 24 have
terrain above them and no confirmed external support. These are existing
placements. The check used triangle crossings in both directions followed
by vertical separation over overlapping triangle projections for uncertain
cases. It cannot certify in-game foot contact or distinguish buried stones
from stones under overhangs.

### Matched route

Use [world-relief.bench](../../../scripts/bench/world-relief.bench) on
separate copies of the installed and candidate roots in one quiet
reservation with frame profiling and app cadence enabled. Cook and verify
all three regions on both sides before running. Require cooked reads and
a landscape displacement pass in each region. A changed texture alone
does not demonstrate geometry. The route switches worlds directly and
does not test walking through portals.

On the Windows runner build once with
`scripts/ryzen-run windows-build Gothic2Notr --benchmark --host ryzen-win`.
The generic Linux bench selection does not enable frame profiling for
this scenario. Within the quiet job, set the two content paths to
separate prepared copies. Use the same binary and converted base.

```powershell
foreach ($key in 'TAA','VISBUFFER','LANDSCAPE_VISBUFFER','LANDSCAPE_BLEND',
         'CLUSTER_STREAMING','CLUSTER_BVH','DISP_MULTIPATCH','VIS_TILE_BINNING',
         'PARALLAX','DISPLACEMENT') {
    Set-Item "Env:JIVAT_$key" '1'
}
$env:JIVAT_GRASS='2'
$env:JIVAT_GRASS_AUTO='0'
foreach ($name in 'installed','candidate') {
    & powershell -NoProfile -File scripts/windows/run_perf_1440p.ps1 `
        -ExePath $exe -GothicDir $game -BaseDir $baseDir -World NEWWORLD.ZEN `
        -ContentDir "$copies/$name" -BenchPath scripts/bench/world-relief.bench `
        -OutDir "$results/$name" -TimeoutSec 1200
    if ($LASTEXITCODE) { throw "Failed $name" }
}
```

Check the actual drawable in the game log. The measured runs used a
local launcher copy with thread-window enumeration for remote window
sizing. There was no renderer override in the executable.

One quiet reservation, RTX 3080, Vulkan 2560×1440, build `be961894a`,
TAA, parallax, displacement, landscape blend and visibility buffer on,
grass 2. Both runs completed with matching camera coordinates. Each
sample follows streaming readiness and 20 s warm-up at 16:30 game time.
Durations below are GPU milliseconds. Surface is the median per-frame
sum of VisBuffer Disp and Resolve passes, including skinned resolve.
Travel, world loads and screenshots are outside the five-second windows.
Headroom is 8.33 minus candidate p95. The isolated projection budget
from [#2945](projection.md) does not apply to this package comparison.

| View | Frames A/B | Installed p50/95/99 | Candidate p50/95/99 | Headroom | Surface A/B |
|---|---:|---|---|---:|---|
| Dense | 515/489 | 8.52/9.01/9.13 | 9.55/9.89/10.04 | −1.56 | 1.00/1.61 |
| Ledge pan | 467/466 | 7.99/8.61/8.96 | 9.28/9.70/9.96 | −1.37 | 0.84/1.93 |
| Arch | 429/477 | 10.20/10.84/11.08 | 10.13/10.56/10.69 | −2.23 | 1.36/1.28 |
| Valley pan | 340/399 | 11.50/14.94/15.43 | 12.14/15.39/15.99 | −7.06 | 0.81/1.21 |
| Dense revisit | 542/469 | 8.98/9.11/9.25 | 9.74/10.17/10.38 | −1.84 | 0.94/1.62 |

Both versions exceed the frame target in all five Khorinis windows at
p95. The ledge shows the largest surface increase. The layered rock
and grass strip are clearer but the repeated plates and hard grass edge
remain visible. The arch keeps its opening and angular skyline. The
valley control is partly obscured by foliage. Art follow-up is #3137.

GPU maxima during the ledge and valley pans were 138.17/10.09 and
15.94/16.28 ms (A/B). The longest gaps between frame starts were
8,701/96 and 68/20 ms respectively. The candidate also had 883 and
663 ms gaps in the dense and revisit windows. GPU percentiles do not
describe these stalls. One pair cannot establish their cause.

The initial series cooked only Khorinis. The other regions read 371
and 428 GLBs with zero cooked reads on both sides. No Disp pass ran
in those six windows. Exclude them from geometric performance results.
The global material index loaded 154/211 entries. Peak device memory
was 5,070/5,401 MiB for that mixed route. Session load was 42.54/36.55 s.
Change begin to end took 37.57/19.14 s into Jharkendar, 34.17/17.44 s
into the Valley and 31.14/17.18 s on return. These exclude subsequent
streaming waits. The installed version ran first, so cache warming
prevents attributing faster loads to the candidate.

Prepared the two missing catalogues offline and verified both copies.
Jharkendar has 371 cells and 331,888 collision triangles. The Valley
has 429 cells and 87,963 collision triangles. The index and collision
SHA-256 values match across packages for each region. Neither collision
mesh was simplified.

The original canyon and east shots started inside the player model.
The committed route moves the player 4 m along both negative horizontal
axes at those stops and leaves the camera and its path unchanged.

### Cooked regional comparison

The owner authorized one additional quiet comparison for the two
missing regions. It used the same executable and settings. Start in
ADDONWORLD.ZEN with the initial setup through `watch player`, check
that world, use the game camera and allow 500 ms after positioning
the first camera before tagging. Use the six consecutive windows from
canyon-wide through ice, then finish cadence and stop. Khorinis was
not repeated. Both runs reported cooked reads with zero GLB reads,
matching camera coordinates and Disp samples on every timed frame.

| View | Frames A/B | Installed p50/95/99 | Candidate p50/95/99 | Headroom | Surface A/B |
|---|---:|---|---|---:|---|
| Canyon wide | 670/594 | 7.23/7.44/7.53 | 7.63/8.06/8.25 | +0.27 | 0.48/1.00 |
| Canyon pan | 708/551 | 6.87/7.09/7.16 | 7.54/8.17/8.37 | +0.16 | 1.04/1.80 |
| East pan | 700/646 | 6.84/7.48/7.65 | 7.59/8.05/8.19 | +0.28 | 0.59/1.09 |
| Ridge | 652/615 | 7.02/7.25/7.37 | 7.90/8.10/8.27 | +0.23 | 0.58/1.29 |
| Mountain | 225/540 | 8.14/10.67/11.88 | 8.99/9.30/9.51 | −0.97 | 0.61/1.13 |
| Ice pan | 505/580 | 7.39/7.83/8.34 | 8.05/8.49/8.73 | −0.16 | 0.51/0.98 |

The candidate meets 8.33 ms at p95 in four of six regional windows.
Ice crosses the target. Mountain already missed it. The installed
mountain sample has a 149 ms frame-start gap and many fewer frames.
Do not infer a speedup there. GPU maxima during canyon, east and ice
pans were 7.31/13.69, 7.84/8.24 and 8.47/35.41 ms. Corresponding
frame-start gaps reached 8/41, 10/11 and 54/36 ms.

Session load took 16.26/15.04 s and the change to the Valley took
5.69/6.18 s. Device memory peaked at 4,389/4,804 MiB. Keep these
peaks separate from the initial route. There is no single peak for
a continuous, fully cooked three-world run.

The paired endpoints show warmer layered beds by the fence and finer
relief at the canyon wall base. Foliage still occludes the first canyon
shot. At the eastern control the chest, stone columns and ground keep
their position against the new cracked wall. The ridge loses the broad
blurred stripes. The boulder against the mountain shifts from green to
beige. A dark triangular patch remains at its base. The ice control
shows a much brighter wedge and conspicuous vertical streaks on the
side face. No large open seam is visible in the paired views. Endpoints
cannot rule out transient popping. Keep the snow treatment under #3140.

### Artistic review outcome (#3137)

Keep the same regional-52 staging files and material index. The art pass
did not replace any installed asset. These decisions are specific to
the sampled sites.

| Site | Retained result and limitation |
|---|---|
| [Akil](akil.md#accepted-layout-and-rollback-3138) | Accept the repeated motif at 11.5 m. The [hybrid](rock-budget.md) retains the distant straight edge and has residual support errors. |
| [Khorinis transitions](khorinis.md) | Keep the 4 cm arch correction, road supports, waterfall and soil contacts. |
| [Valley of Mines](valley.md) | Keep the five original snow keys. The local correction did not resolve the side view. |
| [Jharkendar](canyon.md) | Keep the current canyon materials and temple UVs. The alternative added a common fold. |

The [independent rock](rock-budget.md) is an offline reference for new
content. No bulk migration, additional runtime path or performance claim
follows from this review.
