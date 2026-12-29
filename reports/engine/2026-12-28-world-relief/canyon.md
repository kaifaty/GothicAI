# Jharkendar canyon beds (#3141)

Keep [regional-52](regions.md). The trial weakens the grid of matching
blocks but introduces a common fold. The open question is how to break
the repeated protrusion without bending the whole column of rock.

## Local trial

In a fresh uncooked regional copy run
`PYTHONPATH=scripts/content:scripts/content/mesh3d python scripts/content/world/canyon_beds.py BASE COPY`
with the [regional bake dependencies](staging.md#recipe). Cook and verify ADDONWORLD
and its collision in separate control and candidate copies. Select the
control to undo. No installed data changed.

The trial uses the existing 2K cliff_side DDS set, including both ochre
and canyon palettes. The 4K repeat covers 7.32 m instead of 3.66 m at
the same density and 10 cm range. Two periodic shears move every map
together. The normal slopes follow their derivatives. This entails
another compression pass and about 64 MiB of new DDS data with mips.
The test gives no GPU cost estimate.

| NW_SEQ_CANYONWALL suffix | Inventory centres | Radius | Faces with local BEDS_ key |
|---|---|---:|---:|
| 10 | 10734 | 20 m | 272 / 10477 |
| 06 | 142842, 142874 | 9 m | 65 / 3339 |
| 05 | 143897, 143921 | 9 m | 32 / 2796 |

The selection uses centroid distance and the original texture key.
Other uses keep the original mapping. Only cells `-6_1`, `-6_2`,
`-2_4`, `-1_3` and `-1_4` changed. All 17,024 source triangles matched
without new open edges or vertex light changes. The two 371-cell cooks
each loaded 331,888 collision triangles and 178,074 vertices with zero
reported position error. Material identities differ. No edit to props,
step geometry, water, plants, the east slope's NW_SEQ_MOUNTAIN_03_XL
or the UVs of NW_CITY_BROKENSTONE_01 and NW_MISC_MAYA_WALL_03.

## What the game showed

One paired route in `scripts/bench/canyon-relief.bench` with displacement
on at 640×480. Local evidence in `~/.local/share/gothic-ai/relief3137/3141/`
under `beds-regional` and `beds-canyon`. The control yielded the GPU
during the masonry move. Only the unstarted candidate was then run.
Both skipped `brazier.json` because the older build expected a light key.
The pair cannot validate the missing local lighting.

- In the [original comparison](regions.md) the sharp undercut and straight
  skyline already exist. In `canyon-wide` the repeated light blocks near
  x=190, 265 and 335 form two rows. Their regular spacing is less visible
  after the edit. The side view and noon light expose a new repeated bend
  above the timber post. A fine bright line under the overhang persists
  in both. The distant crests still have regular stripes. Keep the outline.
- Both copies recorded the lateral moves `strata` (147 frames) and
  `layers` (126). Foliage dominates 6895-left. The right view shows the
  same warm palette but a different crack pattern. Views at 6894 about
  40 m away show the broader canyon, partly clipped by the hero.
  Exact visible key coverage there remains unconfirmed.
- `east-slope-7707` shows the same stone contact behind the woodwork.
  Only the candidate completed the wider masonry move and the gate
  passage (90 frames, 264 cm/s, two toe twist flags). This does not
  prove paired traversal on the temple steps or every object support.
  Avoid promoting this result or extrapolating its alias LOD behaviour.
