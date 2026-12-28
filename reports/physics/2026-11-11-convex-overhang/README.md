# Overhangs in convex furniture breakup - study #958

## State

**Standard - 30 of the originals.** The user confirmed to 2026-11-11 that the number
34 in the initial brief, it was a counting error: together with the cache, the count was counted
`build` and service files. Catalogue, issue and current index aligned:
30 file `.convex-parts`. Five static `fence` fences remain
outside of the existing rule.

**BLOCKED — last allowed lap stopped at the test bench.**
Separation of finished parts on tops reduced the output of NORMAL_01 to
**2,174 cm**, but lost coverage: **8,432 cm** at 2 cm.
The allowed addition of rib intersections returned the coverage of 0 cm and the previous
 **19,726 cm** wedge, above stop threshold 9 cm.  RICH_02 has a lower half
the 13 part contains only three points and does not form a bulk shell.
Stand with this way **never-start**; two failures of `ragdoll` of the previous
the circle remains below the history.

By user decision, all changes in the partition, native parameters,
cut-test and behavioral documents **branched**. `parts.py`,
`vhacd.cpp`, `test_quality.py` and `docs/physics-world.md` is the same as `main`.
In PR, only this note with the sum of all circles remains; #958 **unredeemable**.
Geometry, cache format, physics, masses and materials did not change.

**User solution: fix only the tables of your own set.**
The originals and the originals are in
[debt #1209](https://github.com/kaifaty/GothicAI/issues/1209), which
it hasn't changed here. No proven method has passed all the conditions
even in this narrow space. There are no new mandatory gates on the overhang.

## Purpose of the study and criteria for attempts

Remove the wedge under the overhang of your own tables, maintaining the limit of 16 and the previous ones
gateway. Acceptance: pure Python incision test (area, rib intersections,
determinism without native V-HACD);  30 generation of originals byte former;
two consecutive content generations produce the same caches; cabinet,
barrel and box byte the former; full `furniture-parts` with working content
 `FURNITURE_PARTS=1` is also used, including `ragdoll`. After the bybyte
equality of originals their test bench is not required to repeat a new brief.

All experiments and generation - in `.bench/convex-overhang/` of this worktree,
live caches and GLB are not overwritten. Geometry, caches and experimental
executable files are not included in git.

## Standard with numbers

Extract - standard `convex-parts-extract`, in local centimeters of the engine,
matching — `parts.read_mesh`. Existing gateway
 `convex-parts.sh verify` verified on copies: **30/30**, total 255 parts,
maximum coverage error **0 cm**. Solutions: 15 Compound Forms, Seven
recoils per shell and eight shells per class.

Workable content is checked by existing gates separately: **5/5**, 50 parts,
 **0 cm** coverage for all five. This is not testing a new gate overhang.

### Cross section of the problem overhang

Vertical rays at `z=0,123 см`, without rounding the input geometry:

| Mesh/ x, see | Lower horizontal surface, y | Lower parts, y | Exit down, cm |
|---|---:|---:|---:|
| original / −97 | 35,001 | 32,976 | 2,025 |
| original / −93 | 35,001 | 31,077 | 3,924 |
| original / −89 | 15,001 — zargah | 14,464 | 0,537 |
| his / −97 | 32,605 | 26,678 | 5,927 |
| his / −93 | 32,583 | 19,442 | 13,141 |
| his / −89 | 32,792 | 13,478 | **19,314** |

This reproduces the table [issue #958](https://github.com/kaifaty/GothicAI/issues/958).
Important difference: on the third ray, the original already contains a tsarga, its own model —
not yet. You cannot compare only the lower y parts without ignoring the original mix.

### First measure to lateral tolerance

Research measure, **not yet**:

1. Centers of X/Z cells with 1 cm increments, tied to whole centimeters AABB.
2. Vertical intersections with the original triangles; horizontal
   are considered to be `abs(n.y)/length(n) ≥ 0,98`.
3. Under each such facet, the interval until the next
   cross-section. It does not include the material of the following board.
4. In the semispaces of convex parts is their continuous
   downward. In it, the step 1 cm selected points,
   from the initial confusion more than on 2 cm and having at least one
   horizontal-beam ±X/±Z. It excludes board material,
   closed cavity and small lateral expansion at the leg.
5. The vertical distance from the edge to the deepest such
   point. This is the maximum on the grid, not the analytical upper limit.

Without 3–4 points, the lateral exit of the membrane at the leg is less than a centimeter
false vertical depth of the order of 80 cm.  2 cm tolerance here - parameter
research classification of void, not weakening of old gates.
Thin or exposed surfaces require separate detection checks:
 `NC_LOB_TABLE1/2` has only a horizontal upper side and a zero side
the result of this measure does not prove that there is no exit from the table.

Even with these exceptions, the standard is significantly wider than 2–4 cm from the central
section: The original `NORMAL_01` has a maximum **12,397 cm**
in `(x,z)=(-92,5; -34,5)`, y `DT_TABLE_V2/V3` — **65,550 cm**
 `(-185,5; 41,5)`, closet `NW_CITY_CUPBOARD_POOR_01` — **45,287 cm**
in `(-63,5; -12,5)`. The `NORMAL_01` has been pre-measured
**20,242 cm** in `(76,5; -33,5)`; this is an extra area to the wedge from issue.
These extremes require a void classification check before being transformed
measure gateway. Select the threshold 4 cm on two rays of the original
the table and declare the other originals past would be wrong.
The maximum of the originals in this respect — **65,719 cm**
(`OC_TABLE_V3`): a threshold that keeps them all intact without changing the partition,
I would have missed my own 20,242 cm. So, one new numerical
the threshold is not enough: the correct classification of the void and change is necessary
the originals are checked with each original.

Testing of proximity in extremes emphasizes the limitation of the measure
`NORMAL_01` the distance to the reference surface **2,501 cm**, for
`OC_TABLE_V3` — **2,243 cm**, but `DT_TABLE_V2` — **8,288 cm**.
Part of the large vertical numbers is associated with close supports; explain
all extremes with one side tolerance of 2–3 cm are also not allowed.

## Corrected measure: circle 2

### Empty projection and single lateral tolerance

 X/Z — **1 cm** grid, centers in whole centimeters +0,5; horizontality —
`abs(n.y)/length(n) ≥ 0,98`. The lower bounds are defined relative to
orientation of the wide upper surface, close faces are combined along
height; for a slightly uneven board, the barrier check limit is a minimum
highland. The height of the output is considered to be from the actual
cross-beam with lower edge in this cell.

Under the cell is taken the interval until the next intersection of the original mix
below the lower group, and if not, up to the lower y model. All the originals
triangle **intersect with this vertical gap**; later
the exact distance of X/Z to the projection of the resulting polygons is considered,
including degenerate vertical faces. The cell is only permissible if
in this space, the original geometry is not in the horizontal radius
`r_lat`. The geometry of the support is taken into account at the entire height of the gap: therefore
the sloping leg excludes the column even where at the maximum point of the leg
three-dimensionally. For starting material and closed
the cavity remains a beam filter: from the middle of the gap should be
exit one-way ±X/±Z.

Initial `r_lat=2+1=3 см` counted across the entire sample. Final radius
chosen **once for all models – 4 cm**. Rationale: a real step
V-HACD the originals reach **2,20921555952 cm** (`WAR_01`), which is more than
coverage tolerance of 2 cm. Adding one grid cell and rounding up
grant `ceil(max(2; 2,20921555952)+1)=4 см`. The initial radius left
columns with a gap before the projection of 3,2–3,9 cm; final rule excludes them.
No further increase in radius for the sake of separation of sets was made.

Depth - lower end **continuous joining of parts from the board down**,
bounded by the following reference surface/floor of the model. Separate
touching the bottom shelf is not considered to be an exit to the entire height of the gap.
Distance to the initial mix in the diagnostic table - a separate exact
triangularity; it does not replace the side filter.
`NC_LOB_TABLE1/2` no lower side: **n**, outside the gate and maximum.
Zero suitable columns are also not given as a proven zero output.

Measurement performed via `gq quick` on CPU `dev-ubuntu`: 1 stream, 2 GiB,
GPU 0, play-off.  Ryzen was being applied for `quiet`; Mac used
check-up. Both the (`r_lat=3` and `4`) calculations have been completed
 0, **35 line**: 30 originals and five content models.
The original caches were not regenerated.

### What's gone and what's left

In the first measure, the **17** of the originals was higher than 5 cm, of which **11**
composite. **All right 17 former column** side-filter:
minimum distances to the projection of the original geometry - 0,038–2,972 cm.
They are excluded at a radius of 3 cm. In particular, the previous highs
`DT_TABLE_V2/V3` they had a projection gap of everything **0,158 cm**, `OC_TABLE_V3`
— **0,603 cm**. These were artifacts of vertical measure near the supports.

Repeated search throughout the projection finds maximums **columned**.
At the final radius of 4 cm above 5 cm, **16 model** remains, of which
**10 composite** and six permitted single kickbacks. The composite
`PC_LOB_TABLE2` maximum decrease from 12,693 to **3,270 cm**. Thus,
cutting off old coordinates does not mean the disappearance of all outputs of the model.

### All 30 originals: comparison of measures

Parts and coverage are the same: there are no new caches in this circle. `—` — class,
which, according to the existing rules, uses one shell and does not break;
`н/о` — no suitable lower surface/free columns. U
`OC_MOB_TABLE_NORMAL_DEFECT` no suitable columns. Single kickbacks
clearly shown; the inseparable conclusion remains true without them.

| Model | Parts | Coverage, cm | First measure, see | Lateral radius 3 cm | Lateral radius 4 cm |
|---|---:|---:|---:|---:|---:|
| AW_CRATE_01 | 1 | 0 | — | — | — |
| DT_BOOKS_01 | 1 | 0 | — | — | — |
| DT_TABLE_01 | 1 | 0 | 67.187 | 65.923 | 64.815 |
| DT_TABLE_V2 | 16 | 0 | 65.550 | 8.577 | 8.547 |
| DT_TABLE_V3 | 16 | 0 | 65.550 | 8.577 | 8.547 |
| NC_LOB_TABLE1 | 16 | 0 | n | n | n |
| NC_LOB_TABLE2 | 16 | 0 | n | n | n |
| NW_CITY_CANDLE_01 | 1 | 0 | — | — | — |
| NW_CITY_CUPBOARD_POOR_01 | 16 | 0 | 45.287 | 16.149 | 14.279 |
| NW_CITY_CUPBOARD_POOR_02 | 16 | 0 | 10.417 | 10.014 | 10.014 |
| NW_CITY_TABLE_NORMAL_01 | 16 | 0 | 12.397 | 10.249 | 7.927 |
| NW_CITY_TABLE_PEASANT_01 | 1 | 0 | 74.900 | 75.000 | 75.000 |
| NW_CITY_TABLE_PEASANT_02 | 1 | 0 | 74.900 | 75.000 | 75.000 |
| NW_CITY_TABLE_RICH_01 | 1 | 0 | 59.900 | 60.000 | 60.000 |
| NW_CITY_TABLE_RICH_02 | 16 | 0 | 12.397 | 10.249 | 7.927 |
| NW_CITY_TABLE_WAR_01 | 16 | 0 | 63.400 | 62.500 | 62.500 |
| NW_CITY_WEAPON_BARREL_01 | 1 | 0 | — | — | — |
| NW_HARBOUR_BARREL_01 | 1 | 0 | — | — | — |
| NW_HARBOUR_CRATE_01 | 1 | 0 | — | — | — |
| OC_BARREL_V1 | 1 | 0 | — | — | — |
| OC_BARREL_V2 | 1 | 0 | — | — | — |
| OC_LOB_TABLE_EBA | 1 | 0 | 80.792 | 80.892 | 80.892 |
| OC_LOB_TABLE_HEAVY | 16 | 0 | 10.220 | 8.369 | 7.881 |
| OC_LOB_TABLE_HEAVY_LONG | 16 | 0 | 61.668 | 12.706 | 12.357 |
| OC_MOB_TABLE_NORMAL_DEFECT | 1 | 0 | n | n | n |
| OC_TABLE_V1 | 1 | 0 | 71.039 | 71.139 | 71.139 |
| OC_TABLE_V2 | 16 | 0 | 4.930 | 4.707 | 4.384 |
| OC_TABLE_V3 | 16 | 0 | 65.719 | 50.864 | 30.831 |
| PC_LOB_TABLE1 | 16 | 0 | 3.250 | 3.498 | 3.498 |
| PC_LOB_TABLE2 | 16 | 0 | 12.693 | 7.087 | 3.270 |

### The remaining extremes of the originals above 5 cm

 `(x; y; z)` coordinate is the lowest point of the parts in the empty space where
reach the specified depth. `d3` — distance reference triangles;
`dXZ` — at least to the projection of geometry in the entire space. All lines
`dXZ > 4 см`, the radiant filter confirms the free area and the parts
continuously from the board to the specified point. So it's **'s real
geometric outputs according to the given criterion **, not the previous artifacts
near-leg. The side output on 4–5 cm can still give a big
vertical depth: numbers do not mean the same width of the wedge.

| Model | Depth, cm | Coordinate, see | d3, cm | dXZ, cm | Classification |
|---|---:|---|---:|---:|---|
| DT_TABLE_01 | 64.815 | (-22.500; -34.260; -46.500) | 4.640 | 4.065 | The real filling of the void with a permitted solid shell. |
| DT_TABLE_V2 | 8.547 | (175.500; 28.022; 28.500) | 4.353 | 4.026 | A real wedge under the countertop. |
| DT_TABLE_V3 | 8.547 | (175.500; 28.022; 28.500) | 4.353 | 4.026 | A real wedge under the countertop. |
| NW_CITY_CUPBOARD_POOR_01 | 14.279 | (73.500; -22.797; -35.500) | 4.596 | 4.596 | Real exit under the shelf. |
| NW_CITY_CUPBOARD_POOR_02 | 10.014 | (-83.500; -123.538; -10.500) | 4.609 | 4.609 | A real wedge under the base up to the model floor. |
| NW_CITY_TABLE_NORMAL_01 | 7.927 | (94.500; 27.074; 12.500) | 4.499 | 4.499 | A real wedge under the top of the countertop. |
| NW_CITY_TABLE_PEASANT_01 | 75.000 | (-57.500; -44.999; -49.500) | 4.999 | 4.999 | The real filling of the void with a permitted solid shell. |
| NW_CITY_TABLE_PEASANT_02 | 75.000 | (-189.500; -44.999; -76.500) | 4.361 | 4.361 | The real filling of the void with a permitted solid shell. |
| NW_CITY_TABLE_RICH_01 | 60.000 | (-79.500; -45.000; -9.500) | 5.229 | 4.579 | The real filling of the void with a permitted solid shell. |
| NW_CITY_TABLE_RICH_02 | 7.927 | (94.500; 27.074; 12.500) | 4.499 | 4.499 | A real wedge under the top of the countertop. |
| NW_CITY_TABLE_WAR_01 | 62.500 | (-256.500; -41.407; -78.500) | 4.754 | 4.592 | A real side wedge at the support to the floor of the model. |
| OC_LOB_TABLE_EBA | 80.892 | (-168.500; 3.048; -42.500) | 4.692 | 4.692 | The real filling of the void with a permitted solid shell. |
| OC_LOB_TABLE_HEAVY | 7.881 | (-95.500; 72.119; -54.500) | 6.499 | 4.510 | A real wedge under the edge of the countertop. |
| OC_LOB_TABLE_HEAVY_LONG | 12.357 | (-200.500; 67.643; -54.500) | 7.738 | 4.528 | A real wedge under a long countertop. |
| OC_TABLE_V1 | 71.139 | (-68.500; 1.576; -39.500) | 4.226 | 4.226 | The real filling of the void with a permitted solid shell. |
| OC_TABLE_V3 | 30.831 | (-98.500; 23.535; 32.500) | 4.895 | 4.115 | The real exit under the horizontal tsarga (y=54,366). |

### Working content

Source caches, 0 cm coverage for all five models. First measure below —
previous X/Z 2 cm; corrected - grid 1 cm, `r_lat=4 см`.

| Model | Parts | First measure, see | Corrected measure, see para |
|---|---:|---:|---:|
| NW_CITY_CUPBOARD_POOR_01 | 16 | 63.300 | 13.551 |
| NW_CITY_TABLE_NORMAL_01 | 16 | 19.416 | 19.726 |
| NW_CITY_TABLE_RICH_02 | 16 | 19.796 | 20.677 |
| NW_HARBOUR_BARREL_01 | 1 | — | — |
| NW_HARBOUR_CRATE_01 | 1 | — | — |

### Stop condition and cabinets: the result of the second round

Maximum of all applicable originals – **80,892 cm** allowed
kickback `OC_LOB_TABLE_EBA`. If you exclude single kickbacks, maximum
the originals are still **62,500 cm**  `NW_CITY_TABLE_WAR_01`:
`(−256,5; −41,407139; −78,5)`, before the **4,754335 cm** intersection, before its projection
**4,592320 cm**. For my own `NORMAL_01` — **19,725963 cm**.
For example, `OC_TABLE_V3` also has **30,831190 cm**, already under the czarga,
projection-gap **4,115385 cm**.

Therefore, the measure after the single adjustment of the side tolerance does not
it shares a standard and its own wedge. Any threshold not below the maximum
composite originals will miss the old own cache; stock
boost gap. **In the second round, the p worked. 2 brief: NEEDS DECISION.** No threshold
appointed, to s. 3 (conditional incision) and acceptance did not pass. Question
the inclusion of single kickbacks in calibration does not change this conclusion.

The cabinets are checked by the same side rule. Previous column of the original
`CUPBOARD_POOR_01`  45,287 cm is excluded (0,038 cm);
maximum in another column — **14,279 cm**. The original `POOR_02` —
**10,014 cm**, at own `POOR_01` — **13,551 cm**. These are separate
observation for the future cabinet problem; third way to them in this circle
no, no, no threshold has been applied. The cabinets were not fixed, issue was not created.

## How Others Decide and Traps

### V-HACD 4.1

[Fixed source](https://github.com/kmammou/v-hacd/blob/f900e42361491f525262d4825e758845e4969897/include/VHACD.h)
coincides with ours `VHACD.h`; [version 4](https://github.com/kmammou/v-hacd)
the budget of the shells is set by the user, the minimum
the library is not looking for.

- `shrinkWrap=true` projecting the tops of the output shells on the original
  surface. The bulging line between these peaks still crosses
  emptyness. We have this **already on** mode by default.
- `fillMode=FLOOD_FILL` leaves the surface and a closed internal volume;
  `SURFACE_ONLY` it does not fill the inside, `RAYCAST_FILL` uses rays.
  Regime change on open-ended mesh changes the reference volume and partition,
  the local vertical output does not guarantee.
- `maxConvexHulls=16` limit result **merger**. Reduce
  local error and increased depth can give more intermediate
  parts that will then be combined again at a volumetric price. Increase
  this budget is not in the task.
- `minimumVolumePercentErrorAllowed=0.1` — volume-match
  shells and occupied voxels, not the distance to the mesh and not centimeters.
  A long narrow wedge may cost little volume.
- `maxRecursionDepth=12`, `minEdgeLength=1` permission is restricted
  cleavage; depth alone does not prohibit a bad merger.
  `findBestPlane` — experimental plane search, not warranty
  geometrical tolerance.
- `maxNumVerticesPerCH=64` limit the complexity of one shell.
  Increasing the number of peaks does not make the shell nonconvex.
- Asynchrony is off. Determinism of order does not replace the gate.

### CoACD

[Article by the authors](https://arxiv.org/abs/2205.02961) and
[page](https://colin97.github.io/CoACD/) measure,
the distance between the shape and the shell, both on the surface and
and within the volume; the sections are made by the planes of the original geometry,
the plane is searched for by a tree of options. This is closer to the problem of false collisions,
more than one-dimensional percentage.

V [implementation](https://github.com/SarahWeiii/CoACD/blob/main/src/cost.cpp)
`ComputeHCost = max(Hb, Rv)`: `Hb` — the Hausdorff sample distance between
surfaces, `Rv = k * (3 * abs(Vmesh - Vhull) / (4π))^(1/3)` is a volumetric
proxy of internal error in units of length, `k=0,3` by default. It's not
the upper limit of the vertical exit at each point; sampling
the subsequent merger still requires an independent gate.

Po Po Po [documentation](https://github.com/SarahWeiii/CoACD#parameters),
limiting the number of shells works through fusion and can disrupt a given
concaveness. You need a fixed `seed`, sequential execution,
check the final 16 limit and our centimeter gates. Pre-treatment
unclosed interstitials can remove a thin board or close a gap; turn it off
it can only be used for a closed entrance. Normal threshold normalized
model;  `real_metric` mode is of a different scale. CoACD in this experience
never-start; replacement of dependence without rechecking the standard is not selected.

### Preconception and connectivity

The separation of the original mix on the lower plane of the board prohibits combining
the sackboard itself before it was broken. It is important to cut **triangle** while maintaining
cross the edges with the plane, and not select only the original tops.
The bottom part can be opened, which changes the flood-fill. Need to be separate
distribute the budget between the top and bottom and check the results after
coating.

Connected parts are not identical to convex: the connected frame of the table remains
the GLB `NORMAL_01` is completely connected. On the contrary,
`DT_TABLE_V2/V3`  **17** of individual components – a simple rule
"one shell per component is" already above the limit.

### Cutting the finished shell

The intersection of the shell with the semispace remains convex and
deterministic. But the cut of the existing wedge is only flat y
and the lower part of the sleeve is the lower part
piece. It can only be removed by taking into account the original geometry. Every one of us
this cut also increases the number of parts unless the budget is released
fusion; the merger can create the next wedge.

## What our code does and what is missing

- `parts.py` reads the GLB index and mobility classes, welds positions,
   source size/CRC32 and serializes the format 1. Only `table` and
  `cupboard` go V-HACD; fences removed.
- `vhacd.cpp` triggers one V-HACD for the entire mesh: maximum 16 shells,
   0,1% volume error, 12, 64 vertices, minimum edge 1,
  `async=false`, `FLOOD_FILL`, `shrinkWrap=true` default.
  The mesh size is derived from the physical step ≥1 cm, the axis ≤256 of cells.
- After V-HACD `parts.decompose` attaches uncoated source vertices
  to the nearest shells and build again convex hull. Coverage is getting
  accurate, but the shell can expand into a void. Not established by experience,
  what proportion of the wedge appeared in V-HACD and what proportion appeared in this recovery.
- `quality.py` check the exact distance from the original vertices to the parts,
  table-sphere and open shelves of the cabinet. Reverse exit
  it is only a warning of the extent of the; there's no overhang gate.
- No cut of the original triangles, budget for mixing, restrictions
  merging through the void and checking the final shells for local output.
  The format and runtime for such offline fixes do not need to be changed.

## Numerical experiments of the first round with methods of partitioning

This is a comparison of the research algorithms, not two launches of the receiving test bench.
The `parts.py` worker didn't run out.  13 of the original tables that
they now have their own form, and `NORMAL_01`.

| Approach | Original: Old Gate and Limit | Yours NORMAL_01 |
|---|---|---|
| One shell per bonding component | 6/13;  DT V2/V3 17 parts;  NC 1/2, WAR and PC 1/2 do not pass the sphere | 1 part, the sphere −38,270 cm - does not pass |
| Upstairs unite; restore from the starting points in the old shells | 2/13; typical defect - loss of leg volume in a degenerate group of points | 14 parts, covering 0 cm, sphere 28,005 cm |
| The original triangles section and the new V-HACD bottom with a 15 + 1 budget top | The originals are unchecked | 16 parts, covering 0 cm, sphere 26,779 cm |

Depth control after experiments on your (desk same research measure,
 X/Z **2 cm**)grid: second method is **2,419 cm**, third — **42,169 cm**
in `(-73,5; 46,5)` under the horizontal surface of the czarga `y=15,048 см`.
Thus, the separation of the countertop does not guarantee the quality of the rest
horizontal surfaces in this respect. But in the extreme of the third
the distance to the original surface of all **2,229 cm** is free
±Z: This can also be a side exit next to the leg that
vertical measure turns into 42 cm. Call it a proven new
no-top-top-clothing. Before the final gate, a void check is required
c the projection of the underlying supports, taking into account the cell size and lateral tolerance.
These values are not proof of maximum on the 1 cm.

In the second method, the original `NORMAL_01` lost coverage before **60,930 cm**,
`WAR_01` — up to **14,750 cm**, `OC_TABLE_V3` before **27,806 cm**. It's
disqualifies the universal application of this simple restoration.
In a `PC_LOB_TABLE1` connected, the sphere in the shell of components receives
**−25,559 cm** instead of the required +10 cm. Checking your own desk only
would hide these regressions.

These failures refer to a universal partition replacement. They don't rule out
conditional correction only models that have not passed the future gate
preservation of the former and former areas; selection
not yet checked out. The experiment does not imply the impossibility of correcting V-HACD.

For two experiments with its own table, the plane is obtained from a wide lower
horizontal surface: minimum height of its group minus 2 cm,
**y=30,679932 cm**. In the third method, triangles are actually crossed
plane; the lower shells after the restoration of the coating are limited
flat.  V-HACD options are the same except for the 15 budget for bottom.
Pre-existence not yet proven by deterministic re-start; trial
the measure found him a large exit under another surface. He's not
corrected.

## Narrow implementation for `content`: third circle (removed)

Below are the results of the third round. Her code and test are deleted
after-experience; this is not a description of current behavior.

`split_mesh` — pure Python function: crosses triangles with a plane,
retains the intersection of the ribs and the area, does not add a cut cover. General
the ribs cross in one direction, the tops weld; repeat
returns. This test is a new test in the existing
`test_quality.py`, native-launched V-HACD. Totally **3/3 test-passed**.

The detector selects a wide lower group of the upper (board horizontality
0,98; height grouping 1 cm; area ≥25% of a broad group; opposite
top-orientation). Retreat down 2 cm saves experience of first
circle. The generation journal has `table_split.applied`, `cut_y_cm` and
 `no_wide_upper_board` cause when the rule does not apply.

### Why did you switch to the bottom `RAYCAST_FILL`

The first full test bench used `FLOOD_FILL` and failed `ragdoll`.
Diagnostics of cut-off bottom NORMAL_01: **37 075 superficial 0
oxide**volume 38 065,178 cm³. Complete starting table with
 `FLOOD_FILL` has **285 234 oxide**: the cut opened
the stains only kept the surface. Fixed `VHACD.h`
( `FillMode`) comment recommends `RAYCAST_FILL` for open-ended interference.

numerical experience with the same cut and `RAYCAST_FILL` gave **101 349 internal
voxel**, the bottom volume 142 120,948 cm³, 16 parts, covering 0 sphere
27,824 cm. This method is used only in internal operations `table-base`:
15 slab-shell plus one upper. The previous V-HACD mode is maintained
limit 16; he and `reference` are still using the same `FLOOD_FILL`.

After adjusting both `scripts/convex-parts.sh content` runs on one
copies of content ended with code 0 gave **5/5 bit-like
caches**. The NORMAL_01 is cut when the **y=30,6799316 cm**, RICH_02 - at
**y=31,3878021 cm**. Closet, barrel and drawer — **3/3 casually**.
After the last edit of the native instrument `scripts/convex-parts.sh all`
the copy ended with the code 0: **30/30 file-by-file**. Therefore
the test bench on the originals was not repeated as allowed by the new brief.

### Pre-/After-Secondary Models of the Third Round

Research measure - same grid 1 cm, `r_lat=4 см`; she's not
gateway. For the unaltered classes, the meaning after the
byte equality of cache and immutability GLB. The old gate passes
all five models have a coverage error of 0 cm.

| Model | Parts before and after | Coverage before → after, cm | Sphere/Away before → after | Measure before → after, see |
|---|---:|---:|---|---:|
| NW_CITY_CUPBOARD_POOR_01 | 16 → 16 | 0 → 0 | closed openings, pass → closed openings, pass | 13.551 → 13.551 |
| NW_CITY_TABLE_NORMAL_01 | 16 → 16 | 0 → 0 | 26.799 sm 27.824 cm | 19.726 → 9.216 |
| NW_CITY_TABLE_RICH_02 | 16 → 16 | 0 → 0 | 34.132 sm 32.215 cm | 20.677 → 4.715 |
| NW_HARBOUR_BARREL_01 | 1 → 1 | 0 → 0 | — → — | — |
| NW_HARBOUR_CRATE_01 | 1 → 1 | 0 → 0 | — → — | — |

### Two runs of the test bench Mac

The game is run from this worktree with `BENCH_HOST=local`, `NO_BUILD=1`,
`FURNITURE_PARTS=1`, `GOTHIC_AI=0`,  640×360 window, script
`scripts/bench/furniture-parts.bench`. Copies used:
`JIVAT_CONTENT=$PWD/.bench/convex-overhang/content-after` and
`JIVAT_CONVEX_PARTS=$PWD/.bench/convex-overhang/stock-after`.
The game confirmed the download of 25 own mixes from the copy, at the table 21150 —
16 native. Both runs have table mass **51,2665939 kg**, NPC
receives the previous pulse 35 N·s from the same position. Source caches on
no substitute for the living path; they didn't need to be rebuilt. Final
comparison: **35/35 the old squirrels of the old**
(30 original and 5 models of own content).

Before the launch, the absence of another game was checked. First attempt at a start
it was delayed with 75 code due to someone else's game; after the completion of the two
launch. This is not the third attempt at mechanics.

| Cash/source | Body parts under the table | Foot relative to edge, see |
|---|---:|---|
| Old working cache, issue #958 | 0 double-run | outside 2,8–11,7 |
| Hand cut, experience issue #958 | 3 | nearest on 12,5 inside |
| Original, experience issue #958 | 2 | nearest on 2,37 inside |
| Pre-incision + FLOOD_FILL, this circle | **0/24** | **9,338  14,443 outside** |
| Pre-incision + RAYCAST_FILL, this circle | **0/24** | **6,774  12,306 outside** |

Both new runs — **exit 1**. Preparation is correct, new caches are loaded.
There was an apple and a bottle under the table and an object on the tabletop; after
`ragdoll_error` script terminated, passes, shelves and performance
untested. At the end of the fall of contact with the 0 table, both;
this does not contradict collisions during movement.

Logs in this worktree: `.bench/convex-overhang/bench-content-after/` and
`.bench/convex-overhang/bench-content-raycast/`; mechanics —
`events.jsonl`, game-book — `game.log`. Original geometry, caches and
no full events were added to git.

## Last allowed circle: finished parts on tops

It's a different way, without a new V-HACD bottom. The full initial smack passes
 V-HACD 4.1 and previous recovery: maximum 16 parts,
`FLOOD_FILL`,  0,1% error, depth 12. Then each part that crosses the
the plane is divided by the tops: the upper ones are assembled with the entire upper ones
parts in a common shell, the lower ones give a separate shell of the same part.
The lower parts of the legs do not combine. Rib crosses are mostly
no-go. The old planes: NORMAL_01 **30,6799316 cm**, RICH_02
**31,3878021 cm**, minimum of the lower group of the broad board minus 2 cm.

### To the test bench: number of parts, coverage, sphere and measure

The research measure grid and lateral tolerance did not change: 1 cm and 4 cm.
For comparison, the corrected measure of the original NORMAL_01 — **7,927 cm**.

| NORMAL_01: method | Parts | Coverage, cm | Sphere, see | Exit under the surface, see | Acceptance to the test bench |
|---|---:|---:|---:|---:|---|
| Old working cache | 16 | 0 | 26,799 | 19,726 | lintel |
| Third round: new V-HACD bottom, RAYCAST_FILL | 16 | 0 | 27,824 | 9,216 | ragdoll failed |
| Last circle: only the tops of the finished parts | 14 | **8,432** | 26,799 | **2,174** | covering >2 cm |
| Last circle: with the intersections of ribs | 14 | 0 | 26,799 | **19,726** | exit >9 see, no test bench allowed |

Numbers of the last round are counted on serialized candidates, not on the number of candidates
one common shell that the regular generator saves when the failure.
Candidates – copies in `.bench/convex-overhang/`, live files are not changed.

**Why only the tops are not enough.** Previous re-covering
provides the original vertex with the volume of the part; it doesn't
each reference vertex. Worst lost peak
slug NORMAL_01 — **(−82,864151; 22,7305031; 51,5156136) cm**. Before separation
it is inside the 0 part, then in **8,432427 cm** from the merging of the parts.
Therefore, the surface of V-HACD vertices close to the source does not guarantee
after they are split into two sets of. Lesser measure of 2,174 cm obtained
the price of the defect of the original geometry and is not a correction.

**Why crossings bring back the wedge.** The diagnostic option uses
the same plane and the same finished parts, adds to both halves of the point
the intersection of their ribs with the plane. The coating becomes 0 cm,
but this lower half retains the previous convex volume below the plane.
The measure returns to **19,725963 cm** at the point
**(−75,5; 14,007526; 30,5) cm**, poke-drive **4,254225 cm**.
This is the option allowed in the brief, checked numerically without a test bench;
 V-HACD parameters and height of the plane were not selected.

 RICH_02 's main variant stops at parts of **13**: below the plane
 **3** top only vs. **39** top. Their coordinates, see:
`(88,9516144; 31,1273537; −35,983593)`,
`(89,2996216; 31,0768433; −36,5061455)`,
`(90,4420013; 31,0356293; −35,4055672)`.
You can't build a three-dimensional convex part of them; Qhull flatly
(`need 4`). The points were not thrown away and no other leg was joined.

Described in #958 the manual experience remains the standard **3 table-piece,
foot 12,5 inside**,  0 cm; original — **2 part 2,37 cm
inside**. The current algorithm according to the above rule of vertices did not reproduce
geometry. To assign these candidates a successful `ragdoll`
hand-cache is not allowed. In the final round of the game launches **0**.

### What's really tested

- `python3 scripts/check.py run` after triangular incision —
  **2 passed  2,63 with**, exit 0, past `test_quality.py`.
- The `content` generation on the copy is exit 0, but it's **opportunity**: both tables
   `main_gates_passed=false` and a regular return to one shell.
   NORMAL_01 has a 8,432 cm coverage, while RICH_02 has three lower points.
  The wardrobe, barrel and drawer are not affected. Second generation for determinism
  unsuitable result was not launched.
-  NORMAL_01 research candidates are saved only in the task folder;
   `vertices-diagnosis.json`, the causes of the generator —
  `content-vertices-report.json`. Diagnostic script after recording both
   NORMAL_01 results have been expected to fail Qhull on the RICH_02;
  there is no eligible candidate for him.
- After returning the working code to `main`: `python3 scripts/check.py run` —
  **2 passed  1,91 with**, exit 0.
- Repeated `scripts/convex-parts.sh all` on a copy with the previous native
  regime — **exit 0, 30/30 files by bytes former, 255 parts**.
  The path of the originals hasn't changed; their test bench never repeated in brief.
- Wardrobe, barrel and box after last generation — **3/3 casually**.
   **35/35 casually**: 30 originals and 5 models
  own-access. Nothing needed restoration.

### Findings of the revue

- **F3, F4 — corrected:** triangle-cutting function
  don't; she and her test are deleted, including untested facet cases
  planely rib-welding. The branch does not contain this function.
- **F5 — corrected by removing the different mode:** `table-base`, budget
  15 and `RAYCAST_FILL` removed. The final `parts.py` and `vhacd.cpp` match up
  with `main`; the report again describes the only previous regime, the maximum
  16 and `FLOOD_FILL`. No new parameters or special path for tables.

## The bottom line

**BLOCKED.** New mandatory gates not implemented: amended measure not implemented
shared 30 originals and its wedge; this part is given in #1209. Prejudice
the two original triangles failed to pass the `ragdoll` (0/24 in both).
The last permitted method has not passed the preconditions: or
 8,432 cm coverage, or 19,726 cm; second-table
lower-half. The last round of the test bench was not launched.

By the user's rule, selection is terminated. All changes in the worker
squashing, test and conduct documents returned to `main`; branch
it's just this note that remains. #958 it remains open, ready to be corrected
no-merger. Common gates and defects of originals - separate
[debt #1209](https://github.com/kaifaty/GothicAI/issues/1209), it hasn't been changed.

Team from brief for self-regeneration of live content after
future **corrective** and surf:

```sh
scripts/convex-parts.sh content "$HOME/.local/share/gothic-ai/content"
```

With the current code, it will return the previous partition and not extinguish #958. Agent
the team on live content did not perform. There was no replacement of live files for the game.

## Local correction 2026-11-18

Wedge is already present in cheese V-HACD. In section `z=0,123` cm for
`NORMAL_01` the resetting of the coating changes its lower bound less than
at 0,001 cm. The space beneath it is lost before the original is restored
top. The first sample with the combination of all the upper parts removed a wide
wedge, but raised the place of support of the central apple for the admission of the test bench
(3,074 cm at the limit of 3 cm).

Correction only rebuilds the problem shell. Plane of incision
lies on 2 cm below the wide lower surface of the countertop. Down is under construction
from the former lower vertices and the original geometry within the shell, including
places where the ribs of the mesh cross the plane. The top is cut in the same way
plane. With a completed budget of 16 parts, the assembler connects this
the top with the part of the table top for which the increase in convex volume
minimal.  `NORMAL_01` only changes the wedge part and its neighbor
same-side. Error coverage - 0 cm, the lumen for the sphere - 26,799 cm.

The test compares the first intersections of the original mix and each part
rays from both ends along a long axis. Step 1 cm, band height 15 cm
sub-plane of the cut in the middle third of the table. It is the rays that are taken into account
fall into geometry in the near quarter of the length of the table. For refusal, protrusion
shall be deeper than 5 cm along the beam on a continuous section of width from
10 cm. So deep, narrow ledge at the support does not give a conclusion about the barrier under
radius-width. The audit is designed for a wide range of
countertop bottom-surface.

The old `NORMAL_01` cache checks the bandwidth of 40 cm.
After the generation of this strip is not, on the other end the maximum area
 2 cm. `RICH_02` it is being checked with its previous cache.
Two generations gave bytes the same files of all five models.
Only change from one of them `NORMAL_01`. Regenerated caches 30
the original models matched the standard byte (255 parts).

 Mac with `FURNITURE_PARTS=1` all eight tests `furniture-parts`
they were on the cache that the collector recorded. The current engine misses out
`ragdoll` and with the old cache, even though the numerical check finds a wedge in it.
With the same assembly of the game under the table entered two parts of the body from 24,
maximum distance from edge increased from 3,79 to 7,38 cm. Apple
lies on a tabletop with a gap 1,10 cm from the original surface
collision shell of the object with a tolerance of 3 cm. The checks were on
copy-content. To regenerate the cache after the update
the team from the previous section is suitable.
