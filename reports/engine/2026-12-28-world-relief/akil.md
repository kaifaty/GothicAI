# Akil ledge profile (#3184)

## How it works now

The owner kept the original 11.5 m period on both courses and accepted
the repeated cracks as a limitation of regional-52 (#3138). The
[geometry comparison](rock-budget.md) also retained the original mesh.
The 12 m upper-course alias remains a private trial.

The original profile probe below produces diagnostic images and contour
measurements on NEWWORLD L0. It has no player switch.

Use Python 3.11+, NumPy, trimesh, embreex, Pillow and SciPy with the
converted base content directory. Use a fresh private output directory.

```sh
python3 scripts/content/world/akil_profile.py "$BASE" "$OUT"
```

The [script](../../../scripts/content/world/akil_profile.py) verifies L0
positions by SHA-256 and renders a constant matte surface with geometric
normals, no displacement, props, texture maps or shadows. Orange marks
the near side of a depth step over 2 m on the selected face or its
children. Use the same [contour definition](profile.md) at 2560×1440
with 60° vertical FOV. Measure the longest straight chord within 2 px on
the selected faces. Compare changed contour pixels to the entire opposite
contour in both directions. Reject unmatched samples beyond 32 px.
The target is at least 25% shorter in both views, at most 16 px shift
and no new bend of 10° or more.

## Plan and log

The [inventory](README.md#silhouette-shortlist-for-2941) face 226352
in `5_0` contributes 147 contour pixels at 640×360. The independent
`outer-ridge` control in `7_5` is face 300618 (114 pixels). These are
pixel counts, not chord lengths. Keep that control out of parameter selection.

| View | Eye in cm | Target in cm |
|---|---|---|
| akil-ledge-near | 34800 3990 900 | 34800 4040 1390 |
| akil-ledge-slide-end | 35102 3990 900 | 35102 4040 1390 |
| outer-ridge | 50329 7899 37200 | 49593 8137 36775 |

### Boundary map

Let A, P, Q be the three corners in original triangle order. The
rock uses STEIN_02 with grass fringe. Polygon flags 148 include
the occluder bit (4). The [world editor](../../../scripts/content/world/relief_profile.py)
rejects splitting this polygon. Do not clear the flag to force an export.

| Edge | Other L0 face | Protection |
|---|---:|---|
| P–Q | 226612 | WALDBODEN_03 ground, separate UVs and support surface |
| A–P | 226342 | STEIN_02, UV seam and occluder |
| Q–A | 226351 | STEIN_02, occluder |

Freeze all three edges. Preserve the grass band, [shadow face 226357](shadow.md),
road, foot of the wall, support surfaces, all neighbouring cells and props.
For an in-memory sensitivity check, split only the interior into three
triangles around a point 10% of the altitude from P–Q. Offset that point
4 or 8 cm along the outward face normal. This tests whether adding shape
behind the protected lip can improve its silhouette. It does not move
the shared soil edge or authorize changes to an occluder.

### Decision

| Camera | Offset cm | Longest chord px | Edge samples | Shift p95 / max px |
|---|---:|---:|---:|---:|
| Near | 0 | 469.69 | 592 | 0 / 0 |
| Near | 4 | 317.97 | 594 | 2 / 2.24 |
| Near | 8 | 325.95 | 595 | 6.32 / 7 |
| Slide end | 0 | 583.12 | 587 | 0 / 0 |
| Slide end | 4 | 310.90 | 590 | 3 / 3 |
| Slide end | 8 | 323.01 | 593 | 7.28 / 8.06 |

No unmatched pixels or qualifying bends. The 4 cm trial reduces the
longest fitted chord by 32% and 47%. The edge still reads as a long
straight lip in both views. The 2 px fit tolerance makes the result
sensitive to a small change in curvature. Doubling the offset increases
the displacement without further shortening the fitted chord.

The matte views show two broad planes separated by a shelf. The
repeating rectangular fractures across the two tiers are absent.
Compare to the saved #2947 candidate frames `ledge-start` and `ledge`
at the same camera positions. That 57-key run includes props, lighting,
grass, maps and displacement. The five removed snow keys do not affect
the ledge. This comparison separates the base shape from the combined
surface treatment, without isolating individual shader contributions.

Keep the original cell. The protected edge and weak visible change
outweigh the numeric gain. Use the 4 cm trial as the adaptive reference
in #3185 and test the repeating material separately in #3138. No game
run, new collision, or installation change. The local comparison sheet
and CSV are in `~/.local/share/gothic-ai/relief3137/3184/result/`.

### Scope after the five-way comparison (#3186)

Keep regional-52 unchanged at Akil. In the [comparison](rocks.md), only
A shortened both fitted chords without sharp new bends. Its 4 cm offset
also shortened the independent ridge chord from 469 to 242 px. The
visible grass edge stayed straight and all five far chords stayed at
413 px. C and E broke the near line at the cost of abrupt corners.
Splitting the flag-148 occluder in cell `5_0` would still violate the
[editor's protection](../../../scripts/content/world/relief_profile.py).

No candidate advances to a game pair. There is no new overlay to remove,
recook or install. Collision, supports, passage, grass and the physical
[shadow](shadow.md) remain as in [regional-52](regions.md). No new
GPU, memory, movement or LOD measurements were taken. The 57-key runs
cannot establish a performance delta for this decision.

| Follow-up | What to check |
|---|---|
| #3139 | Retain the [arch correction](profile.md) in `4_-1`. Inspect the arch, waterfall and shoulder against sky and water before considering another local edit. Protect the opening, channel and ground contacts. |
| #3138 | Trace repeated rectangular fractures across the two tiers in ledge-fade and ledge-far. Vary placement of the existing maps together and check another STEIN_02/03 site. |
| #3140 | Separate snow projection and brightness from the wedge silhouette. Keep the five original snow keys and the 24 unresolved boulders in the control. |
| #3141 | Check the repeated canyon ledge in matte and colour before changing any rock. Protect temple masonry UVs and steps. |

The independent hybrid is a candidate for new assets only. Its shape
and topology checks do not authorize replacing existing world geometry.

### Upper shelf layout trial (#3138)

Reject the first layout. In the 640×480 `ledge-fade` frame a vertical
pair of cracks around x=300–320 meets a horizontal break on both courses
(around y=165 and 295). The block to their right has the same rounded
lower corner. The same sequence is visible behind the hero in
`ledge-far`. Both versions retain this motif. The unchanged grass lip
separates the two courses.

The test used a private copy of [regional-52](regions.md). In NEWWORLD
`5_0` it varied the world period from 11.5 to 12.1 m for the full map
set, keeping the fringe and original UV. The selected source orders were
166346, 166366, 166367, 166376 on `NW_NATURE_STEIN_02.TGA` and 166245,
166251–166255, 166721 on `NW_NATURE_STEIN_03.TGA`. The selection required
centroids above 48 m and excluded the protected lip. It did not establish
coverage of the visible upper blocks. Use camera hits on the actual
faces before judging whether a different period can solve the repetition.

All 3,194 triangles matched, with no new open edges or vertex light
changes. Both copies used 403 indexed cells. The candidate loaded 208
material records against 206. Registry counts alone cannot establish
which face covered a pixel. Revert by selecting the control copy.

`scripts/bench/akil-layout.bench` records approach, lateral movement,
forced L0, low light, the road and independent arch and shoulder controls.
The final walk checks the retained arch in #3139. The 105-frame control
covers about 10.4 m. Archive under `~/.local/share/gothic-ai/relief3137/3138/`
includes the rejected recipe, logs, `akil-regional` and `akil-layout`.
No installation or performance change was evaluated.

### Upper course with camera coverage (#3138)

The first selection missed the marked blocks. The eight rock triangles
around 226352 in the #3184 probe have no vertex above 47.84 m.
The new selection follows shared edges from 226352 on STEIN_02 between
42 and 48 m centroid height, with a local XZ bound. It changes 33 faces
in `5_0` only. Keep the 11.5 m period on the lower course, including
226373 and the protected 226357. The upper course gets the local alias
`AKIL_NW_NATURE_STEIN_02.TGA` at 12 m. At X = 348 m the change in
world phase is about 1.26 turns of the two-repeat tile. The same
colour, normal and packed height move together. The 4 m grass mapping,
24 cm displacement range, authored UVs and soil remain unchanged.

On a separate uncooked [regional-52](regions.md) copy run
`PYTHONPATH=scripts/content:scripts/content/mesh3d python scripts/content/world/akil_course.py BASE COPY`
with NumPy. Cook, verify and rebuild NEWWORLD collision as in the
[regional recipe](regions.md). Revert by switching to the control copy.
The final selection guard pins the face set logged by the bake.

The check traces two 21×11 windows per view at x=300–320. It assumes
67.5° vertical FOV, 640×480 and a halfway camera for fade. The results
describe source L0 without props, grass or displacement. Use the game
frames to judge actual appearance.

| View | Upper window centre y and hits | Lower window centre y and hits |
|---|---|---|
| ledge-fade | 165 → 226380 (231) | 295 → 226373 (231) |
| ledge-far | 207 → 226380 (124), 226381 (107) | 302 → 226373 (231) |

All 3,194 triangles and 9,582 vertex light samples matched with no new
open edges. All 403 cells verified. The collision bundle has 566,935
triangles and 327,423 vertices with zero reported position error.
Material IDs changed. The 207-record overlay ran once through the
`arch` shot of the same route as the archived control. Both runs used
the #2946 build and skipped the incompatible brazier lighting layer.

The two aligned sets of cracks no longer read as copies at noon or
17:30. The far and forced L0 shots agree visually. No obvious sliding
in the sampled approach (132 frames) or side move (108 frames). The
upper right corner now shows conspicuous stair-shaped light and dark
patches up close, especially at the end of the slide. Their cause is
unconfirmed. The older shadow on the grass remains in both copies.
Road, shoulder and arch controls show no obvious colour or scale change.
This comparison does not measure performance or certify alias LOD cost.

Private evidence under `~/.local/share/gothic-ai/relief3137/3138/` includes
`prep38b.log`, the `course/` delta (cell and registry), `akil-course/`
frames and clips and `akil-regional/` controls. No installation change.

### Accepted layout and rollback (#3138)

The decision applies to NEWWORLD cell `5_0` in the regional-52 staging
copy. Keep the matching upper and lower motifs seen in `ledge-fade` and
`ledge-far`. The 12 m mapping in #3214 removed the repeat, but the
stair-shaped lighting at the right corner was more distracting during
the close approach and lateral move. The first 12.1 m trial also stays
out. No new texture set was commissioned.

The `akil-regional/` frames and logs document the accepted appearance.
To roll back the trial, cook a copy of
`~/.local/share/gothic-ai/relief2938/2947/accepted/` as described in
[regions.md](regions.md#accepted-technical-baseline). Use the original
cell and its matching material index together. Do not copy the alias or
a single cooked cell into another build. The shared STEIN_02 and STEIN_03 sets,
grass edge, original collision and independent shoulder and arch remain
as in the [technical baseline](regions.md#accepted-technical-baseline).
The decision reused the existing paired frames and motion checks.
It changes neither the installed game nor the distribution feed.
