# Rock construction study (#3185)

## How it works now

**Keep the Akil mesh.** A passes the numerical test but leaves the long
grass line and the distant profile intact. The original occluder is
protected. **For new rocks, develop E further.** Its cross joints break
up B's continuous bands. The tapered outline still looks manufactured.
Neither recommendation adds a runtime path or changes collision.
See the [budget and transfer study](rock-budget.md) for the later
exterior meshes, local wall replacement and final placement decision.

Run [rock_study.py](../../../scripts/content/world/rock_study.py) on
Linux in fresh private directories. For an independent rock omit both
input options. Use the same L0 content as [#3184](akil.md) and the
[regional-52](regions.md) STEIN_02 colour map for terrain.

```sh
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=2
export PYTHONPATH=$PWD/scripts/content/world:$PWD/scripts/content/mesh3d
study=scripts/content/world/rock_study.py
tile="$REGIONAL/materials/landscape_rock/albedo.dds"
python3 "$study" "$OUT" --base "$BASE" --albedo "$tile"
python3 "$study" "$OUT" --base "$BASE" --albedo "$tile" --ridge A
```

Python 3.12, numpy 2.6.0, scipy 1.18.1, trimesh 5.2.6, pillow 13.0.0,
scikit-image 0.26.0, fast-simplification 0.2.0, embreex 4.4.0.post1,
networkx 3.7. Each subdirectory contains a sheet, individual PNGs,
float64 triangles in metres (local to the first face centroid for terrain),
terrain UVs and JSON including hashes and topology diagnostics.
Keep these private. Rows are control then A–E. Read matte views from
left to right, then the highlighted depth contour or object mask, wire
and triplanar colour. The ridge sheet has only the control and A.

## Plan and log

### Fixed brief

- Maximum 4,000 triangles per patch or rock. No hand edits or seed selection.
  Seed 17 throughout, plus 43 for shape variation and a repeat of 17 for
  the independent rock. Same 60° vertical FOV, 640×360, camera-relative
  key (left, .85 up, .55 towards eye), ambient fill and hard shadows.
  Colour uses an 11.5 m period and zero displacement to isolate geometry.
  Use the 1024 px reduction of the regional albedo across the preview,
  including context, or independent warm sine bands for the new rock.
  This omits the game's grass, normals, 24 cm displacement and props.
- Akil uses [fixed cameras](../../../scripts/content/relief_views.json)
  near, slide-end and far plus a side view from (342,46,15) towards
  (348,46,19) m. Preview context extends 45 m. Measure the full scene
  at 2560×1440 with the [original thresholds](akil.md). Keep faces
  226352, 226351, 226342, 226341, 226340, 226354, 226361 and 226380
  within ±8 cm normal distance. Fix every original edge. Project
  per-corner UVs onto each parent independently. Leave road, supports,
  grass, shadow face 226357, adjacent UVs and cell boundaries untouched.
- Independent solid on Y=0, nominal 5.7 × 4 × 3.72 m, broad rectangular
  foot, tapered sedimentary mass with a front shoulder between 1.25
  and 2.5 m high, 18 cm forward relative to taper. Bed coordinate
  y − .14x + .06z, nominal spacing 1.1 m. Look at (0,1.65,0) from
  (3,2,−7.3), (6,2.4,−3.9) and (4,4,−12). The entire input is analytic.

### Constructions

[Model](../../../scripts/content/world/rock_model.py) and
[fields](../../../scripts/content/world/rock_fields.py) are reduced
experiments inspired by the references. For the new rock sample a tapered
rounded box on a 6 cm grid, extract by marching cubes, keep the largest
surface, simplify, snap the bottom 12 mm to ground. Aim for 160 faces for
the blank and 4,000 for B–E. The simplifier stops early on the blank.
B–E use the same analytic envelope before extraction. On terrain B–E
triangulate interior barycentric samples at 1/22 intervals with edge fade.

- A uses the 4 cm inset profile of #3184. On the blank, bisect shared
  edges over 85 cm twice, projecting new points by up to 8 cm.
- B approximates [GROT](https://www.sidefx.com/tutorials/project-grot-rocks-tool/)
  with tilted facet cuts, an oblique chip mask and exposure by orientation
  on terrain or height on the blank. No Houdini dependency.
- C uses [Implicit Blocks](https://aparis69.github.io/public_html/projects/paris2020_Blocks.html)
  half-space intersections and unions. Vary bed limits and both joint
  families (1.85 and 1.54 m pitch, ±18%). Taper apertures along strike
  and end some inside beds. Evaluate a bounded surface offset, without
  simulating detached blocks.
- D subtracts five families of sloped wedges and cross cuts from a signed
  field. This approximates mechanical erosion with constructive geometry.
  On terrain, use a temporary 40 cm triangular slab, sample inward at 2 mm
  and refine the first occupied interval five times. Restoring one skin
  loses hidden undercuts. The independent volume can retain through cuts.
- E adds B's masked cuts to C with identical seeds before meshing.
  This avoids a second remesh. Neither field is an exact distance metric.

### Akil

Costs below are single CPU observations. Generation in ms includes lazy
imports and blank construction. Peak RSS in KiB includes the isolated
generator interpreter. Bytes count raw triangle positions. Render seconds
cover the preview set excluding contour analysis and file writes.
These values cannot estimate measured game GPU time.

| Case | Faces / per m² | ms / KiB / bytes / render s | Near / slide chord px | Peak shift px near / slide | Bends near / slide | Max cm | Thin faces |
|---|---|---|---|---|---|---|---|
| Original | 8 / .16 | <.01 / 99440 / 576 / .514 | 470 / 583 | 0 / 0 | 0 / 0 | 0 | 0 |
| A | 10 / .20 | 5.1 / 99984 / 720 / .509 | 318 / 311 | 2.24 / 3 | 0 / 0 | 4 | 1 |
| B | 3368 / 66.41 | 6.5 / 101384 / 242496 / .577 | 592 / 583 | 2 / 1 | 0 / 0 | 7.43 | 404 |
| C | 3368 / 64.37 | 14.7 / 101540 / 242496 / .590 | 331 / 286 | 8 / 7.07 | 2 / 2 | 8 | 397 |
| D | 3368 / 65.69 | 29.8 / 105904 / 242496 / .588 | 592 / 583 | 0 / 0 | 0 / 0 | 8 | 404 |
| E | 3368 / 64.07 | 14.2 / 101904 / 242496 / .596 | 200 / 184 | 8.94 / 7.62 | 4 / 6 | 8 | 397 |

All far chords remain 413 px. No unmatched contours. Chords depend on
which face owns an edge pixel. D changes no depth contour yet increases
the measured near chord. A makes a broad planar highlight with no chips.
B adds regular shallow grooves, C introduces angular rectangular joints,
D leaves rows of pits, E breaks up the slabs but adds too many abrupt
bends. None rounds away the protected outline or removes the repeated
colour motif. The unsplit edges constrain every treatment.

Only A meets the 25% reduction, 16 px shift and zero new bends test.
On unseen face 300618 in outer-ridge it reduces 469 to 242 px, shifting
at most 3.16 px without a bend. It still leaves the straight grass seam
at Akil. All patches preserve directed borders and pass internal topology
checks. A is cheap to collapse. B–E have many triangles below 5° and
fragile small features. No patch is eligible for collision or LOD export
over the flag-148 occluder. No surrounding collision test was performed.

### Independent rock

| Case | Faces / per m² | ms / KiB / bytes / render s | Foot m² / margin m | Thin faces | Valid 17 / 43 | Reading |
|---|---|---|---|---|---|---|
| Blank | 1224 / 15.40 | 182 / 200000 / 88128 / .143 | 0 / – | 292 | no / yes | Trapezoidal mass, shoulder lost |
| A | 1664 / 20.60 | 243 / 200576 / 119808 / .126 | 2.88 / −.02 | 344 | no / yes | Faceted fan, weak shoulder, no bedding |
| B | 4000 / 44.80 | 205 / 202916 / 288000 / .146 | 17.38 / 1.77 | 287 | yes / yes | Rounded corners, repetitive wraparound cuts |
| C | 4000 / 43.75 | 489 / 205464 / 288000 / .143 | 17.19 / – | 376 | no / yes | Clear tilted beds and joints, masonry rhythm |
| D | 4000 / 28.05 | 327 / 247848 / 288000 / .143 | 15.93 / – | 321 | no / no | Deep diagonal slices, daylight through shoulder |
| E | 4000 / 42.82 | 565 / 219816 / 288000 / .144 | 17.67 / 1.80 | 193 | yes / yes | Secondary chips interrupt C's grid, rounded crown |

At 17 the dimensions span 5.58–5.70 × 3.95–4.00 × 3.61–3.84 m.
E retains a ledge but the envelope dominates the silhouette even at 43.
All six repeat hashes match at 17. Changing seed varies lean and fracture
layout. At 43 B and E retain margins of 1.78 m, the blank and A only
.02–.03 m. E is the better starting point for controlled jointed rock.
B is simpler for rounded layered faces. Both need an authored macro
profile, tested decimation and separate simplified collision before use.

[Audit](../../../scripts/content/world/rock_audit.py) welds exact positions,
tests edge ownership, winding, vertex fans, T-junctions and triangle
intersections numerically. Support assumes uniform density and a convex
contact hull. At 17 C has one nonmanifold edge, two directed edge conflicts,
one duplicate and 14 intersections. D has 86 conflicts, 32 intersections
and three components. At 43 D still has 120 conflicts and 29 intersections.
Other cases have no detected intersections or winding conflicts. No
degenerates or T-junctions were detected. Reject C and D for general LOD
or physics use. Failures apply to these sampled and simplified meshes.

### Evidence limits

Two CPU submissions. The second isolated generation costs, checked the
ridge and corrected D's terrain search to avoid skipping outer layers.
The queue returned 1 for that submission without a traceback. Both ridge
records, the corrected pair and their frames were present. All eleven
unchanged generation hashes agreed with the first batch. Use the corrected
D row. No game, installation, or additional submission.
