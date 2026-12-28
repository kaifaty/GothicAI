# Correcting a rock profile (#2941)

## How it works now

Preserve the [inventory](README.md#silhouette-shortlist-for-2941) except
for a single interior edge of the bandit arch in NEWWORLD. This is a package
edit. Remove the overlay and its cooked companions to return to the base.
Keep the opening's apex and support faces. Where collision follows L0,
the altered wall also changes by up to 4 cm. The downward walk check below
measures support and navigation, not clearance above the player.
The original cell is 234,820 bytes. The new GLB is 237,544 bytes (+1.16%),
with two extra triangles. The inserted point is inside the original cell
bounds. No extra culling margin is required. Height still uses the normal
displacement budget at draw time.

Use [relief_shape.py](../../../scripts/content/world/relief_shape.py) on
a fresh staging path. Verify the base IDs, positions, flags, material and
global edge incidence. Move one midpoint towards the bisector of the two
face interiors in the plane perpendicular to the chord. The sagitta is
6% of chord length times the sine of half the fold angle, capped at 4 cm.
For a straight surface this would add no curvature. Preserve sharp folds
(60° and above), sector walls, portals, occluders, support and walkable
faces. The method is deliberately local. Do not run a smoothing pass on
the entire mesh.

[relief_profile.py](../../../scripts/content/world/relief_profile.py)
uses one position for both sides with separate UV interpolation, checks
winding and normals, and verifies all untouched source records with the
chunk checker. The only selected pair is 195293 / 195294 on STEIN_03,
in cell `4_-1`. Its chord is 395.69 cm. The new point in game centimetres
is (31304.716, 4985.493, −1811.583). Both endpoints are fixed. Each
additional hand edit costs a pair selection, clearance check, recook
and visual review. No automatic propagation to other cliffs.

```sh
python3 scripts/content/world/relief_shape.py "$BASE" "$OVERLAY"
python3 scripts/content/world/world_walk_check.py NEWWORLD --base "$BASE" --content "$OVERLAY" --chunks 4_-1 --out "$OUT"
python3 scripts/content/world/relief_contours.py "$INVENTORY" "$OVERLAY" "$OUT"
```

Use the same Python environment as the inventory. Publish a cooked staging
copy with the standard [world cooker](../../../scripts/content/world/world_cook.py).
Never replace a live indexed cell with a loose GLB.

## Plan and log

2026-12-28. Before comparison, fix the original silhouette as the protected
envelope. Target the shallow arc above, no new hole or bend of 10° or more,
a shorter visible straight run and at most 16 px silhouette deviation at
1440p. A planar subdivision cannot move the edge. Height alone depends
on the texture and fades at distance. Evaluate the shape separately on
a constant matte surface with height disabled.

Screened 143 possible splits across 15 cells. Reject the broad edit.
In the arch approach an unrelated face at x≈2079 changed which pixels
belonged to the candidate set. Measuring only the edited faces also
reported apparent large jumps as neighbouring faces occluded them.
Measure symmetric distance from changed contour pixels to the complete
opposite silhouette. Still measure run length on the selected faces
only, using 2 px line simplification. The orange overlay marks those
faces' contour. The 60° vertical field of view is fixed.

| View | Median visible depth | Longest straight px before / after | p95 / max contour shift px |
|---|---:|---:|---:|
| Arch source | 18.89 m | 234 / 122 | 2.24 / 2.83 |
| Arch approach | 16.05 m | 297 / 157 | 2.83 / 3.16 |
| Arch approach | 12.13 m | 188 / 186 | 4 / 5 |
| Approach to original camera target +12 m | 22.66 m | 58 / 2 (occlusion) | 1 / 1.41 |

No new qualifying bends or unmatched contour samples. At 8 m the chosen
edge is out of frame. Do not count occlusion as improvement. Akil's ledge
and the independent Xardas valley view have zero changed pixels. Keep
the protected ledge and ice faces. Reject the valley extension that put
the camera under the ground. Keep the outer ridge (86 px unchanged) and
the canyon (96 to 97 px) as authored.

The cell walk check found zero changes at 16 waypoints and 1,178 samples
on 25 edges. Ground heights under 157 of 162 placements matched. The
remaining five had no baseline ground hit. There were no support losses
or slope class changes reported. This offline check does not evaluate
in-game streaming, shadows or microdisplacement.

### In game with height

Compare the same scan on original and edited geometry, using the
[1K material control](materials.md#game-comparison) on both sides.
Both worlds passed cook and verification for all 403 cells. Rebuild
collision from each L0 with `build-collision --same`. The two game logs
show 473,502 and 473,504 triangles at catalogue load. Streamed collision
listed 1,441 catalogue blocks in each, with 472,222 and 472,224 triangles respectively.
No level geometry was changed in the working installation.

At the source camera, threshold previous frame depth at 23 m to separate
the near wall (around 19 m) from the opening (over 50 m). Select contour
pixels within 15 px of the projected chord, excluding 5% at each end.
For the 180 samples in each direction the median / p95 / max distance to
the opposite contour is 1.41 / 2.24 / 2.83 px. The matrices differ by
0.38 px horizontally at the endpoints. The 65 half-grid rays now reaching
the background along this edge track the enlarged opening. The adjoining
rock stays closed. The change is subtle under the scan. Use it only at
this edge.

Review the original L0 and normal LOD views, the approach past 16, 12
and 8 m, and the passage. No visible new shadow break or projecting lip
in the sampled frames. The lateral move at Akil and the rising camera at
the valley show no profile change. The valley camera is close to the wall,
so use the offline mask for its distant contour. The paired run also
includes the contact fix (#2942) away from the edited edge. It tests
loading and rendering, with walkability measured separately above.
Snapshots cannot exclude a one-frame flicker.

Local evidence in `~/.local/share/gothic-ai/relief2938/2941/` includes
`shape.bench`, `result-base/`, `result-fixed/`, `profileEval.py`,
`profile-{base,fixed}.png`, `contours.csv` and the walk check.
