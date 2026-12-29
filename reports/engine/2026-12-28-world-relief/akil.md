# Akil ledge profile (#3184)

## How it works now

This is an offline shape study on original NEWWORLD L0. It produces
diagnostic images and contour measurements only. [Regional-52](regions.md)
keeps the original ledge and its collision. The arch edit is in another
cell. No player switch or rollback is necessary.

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
