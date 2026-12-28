# World relief inventory (#2940)

## How it works now

Start with the three largest cliff families and the silhouettes below.
Count every candidate, including keys held back for safety. The pilot #2756
covers only three keys in a staging package. None of the counts below imply
installation. This offline survey has no runtime switch. Drop its output
directory to discard the analysis.

### Reproduce

Use the original Gothic II expansion conversion (content ID
`7d26ebf969c1aec0e2ed7c7ed4aa1bb8f99ec796b8cc20f8ecc1243e50f9e96c`).
From the repository root set BASE to its content directory. Use Python 3.11+
with NumPy, Pillow, scipy, trimesh and embreex.

```sh
out=.bench-out/relief-inventory
for world in NEWWORLD OLDWORLD ADDONWORLD; do
  python3 scripts/content/world/relief_inventory.py "$BASE" "$world" "$out" &&
  python3 scripts/content/world/relief_visibility.py "$out" "$world" || exit 1
done
```

- `*_materials.csv` lists the original material index, key, family, collision
  flag, triangle count, area, bounds, UV scale percentiles and portal room.
  Equivalent repeat in metres is the square root of surface area divided
  by absolute UV area, per triangle. Degenerate faces have no vote.
  Large or skewed faces can have different periods along each axis.
- `*_edges.csv` joins exact positions across cells. Two owners allow
  comparison of normals and endpoint UVs. A common whole-tile shift
  preserves the pattern. Different keys need their own height check.
  One owner may mean a T-junction or a deliberate boundary. Three or more
  owners require inspection. Never weld surfaces solely by this count.
- `*_objects.csv` cross-references shared texture keys and likely natural
  boulders by visual, role and motion risk. Counts repeat for multi-map
  objects. Use `*_objects.json` for placement totals and
  `*_object_gaps.csv` to investigate unresolved visuals. Level components
  are static anchors. Runtime scripts and mod overrides may change motion.
- `*.npz` holds the local face index in manifest order, vertices in game cm,
  original UVs, flags and keys. `*_views.csv` reports nearest-hit pixels
  and depth breaks from [fixed views](../../../scripts/content/relief_views.json).
  For each key and family, peak face means the face with the most marked
  pixels. Depth is median camera-space Z along that face's marked pixels.
  Local PNGs show nearer surfaces brighter, rock in yellow and depth
  breaks in red. Keep all exports outside Git.

### Coverage baseline

Use the sum of L0 draw areas in m², including steep and hidden faces.
These are surface areas. They cannot be treated as map footprints.
Each cell below gives area / sampled pixels across all views in the region.
The same face can contribute pixels on several views. Pixels in different
regions carry different camera weights.

| Family | Khorinis (8 views) | Valley of Mines (6) | Jharkendar (4) |
|---|---:|---:|---:|
| Rock | 1,621,711 / 1,146,235 | 1,062,677 / 414,858 | 1,592,260 / 642,942 |
| Cave | 50,836 / 47,076 | 33,773 / 0 | 4,305 / 0 |
| Boulder texture in world mesh | 33 / 0 | 0 / 0 | 49 / 0 |
| Soil | 957,376 / 181,941 | 617,525 / 549,921 | 831,797 / 48,866 |
| Road | 25,217 / 50,693 | 19,089 / 173,354 | 6,568 / 0 |
| Masonry | 67,334 / 110 | 40,129 / 2,508 | 66,354 / 112,393 |
| Paving | 18,510 / 0 | 106 / 0 | 384 / 0 |
| Mixed transition, hold | 27,016 / 5,543 | 59,656 / 18,735 | 46,724 / 0 |

Use the same face set for the numerator after migration. Report both
area and pixels on accepted faces, plus excluded faces and reasons.
Zero sampled pixels means unsampled, so add targeted checks before
accepting that family. Count separate boulders by placement.
The arch shares a rock key. Do not count it twice.

| Region | L0 triangles | Rock + cave keys | Share of their area in top five | Static boulder candidates |
|---|---:|---:|---:|---:|
| NEWWORLD | 473,502 | 20 | 95.48% | 451 |
| OLDWORLD | 87,963 | 31 | 88.75% | 729 |
| ADDONWORLD | 331,888 | 23 | 90.29% | 261 |

### Migration order and material brief for #2939 and #2944

Use the CSV family and original key together. A record's name can carry a
room prefix while its texture is also used outdoors. Candidate families
share 45 of 228 unique keys between at least two regions.

1. **Khorinis.** Start with warm layered `NW_NATURE_STEIN_07/03/02/06/01`.
   The three pilot keys 02/03/04 address 550,257 m² of the 1,672,547 m²
   rock and cave set. The largest key 07 alone covers 977,368 m².
   Median equivalent UV repeats of the main 07 and 03 records are
   26.61 and 12.45 m. Match adjacent beds to a common physical scale.
   Check cave stone separately under low light.
2. **Valley of Mines.** Start with `OW_SURFACE_MOUNTAIN_01`,
   `OW_SURFACE_MOUNTAINDARK_02`, `OW_ICEDRAGON_MOUNTAIN_04/05` and
   `OW_SURFACE_ROCK_02`. Keep dark, ice and volcanic variants distinct.
   The first two repeats measure 13.91 and 25.45 m.
3. **Jharkendar.** Start with `NW_SEQ_CANYONWALL_10`,
   `NW_SEQ_MOUNTAIN_03_XL/02_XL`, `NW_SEQ_MAYA_NATURESTONE_04_XL` and
   `NW_SEQ_CANYONWALL_09`. Preserve the canyon strata and the contrast
   with dressed temple blocks. The first three repeats measure 11.98,
   16.61 and 46.94 m. Check distant repetition before copying the pilot.

Cover the remaining compatible rock, cave, arch and natural boulder
records after these priorities. Screen key collisions first.
Retain world-space layers and rut UVs for soil and roads, authored UVs
for masonry and paving, POM on compatible trim and object-local mapping
on moving meshes per [the surface rules](../../../docs/own-content-textures.md#choosing-relief-by-surface).
Keep mixed transitions, vegetation, water, untextured faces and
unclassified geometry out of automatic displacement.

### Boundaries to protect

Counts include edges incident to a rock, cave or boulder candidate.
Categories overlap. Change of key below requires rock on both sides.

| Region | UV split | ≥45° | One owner | >2 owners | Change of key | Soil | Road | Water | Masonry | Transition |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| NEWWORLD | 30,038 | 28,323 | 4,299 | 75 | 4,748 | 8,790 | 389 | 78 | 304 | 450 |
| OLDWORLD | 10,751 | 12,216 | 1,446 | 55 | 1,171 | 3,793 | 266 | 16 | 143 | 594 |
| ADDONWORLD | 38,009 | 24,289 | 5,931 | 219 | 5,040 | 1,656 | 156 | 70 | 1,934 | 1,432 |

No draw face in this conversion carries portal bits. Room names linked
to sectors with portal polygons flag 26 / 4 / 34 rooms with rock or cave
surfaces. Protect openings and adjoining thresholds, including the arch
at the bandit camp. This is a conservative room check. Before moving a
face inspect the actual opening, WayNet path, supports, waterline and
collision on both sides. Freeze the foot of the Akil wall until #2942.

Of 23,288 / 7,971 / 10,134 placements, 8,320 / 2,334 / 3,548 have at
least one texture in common with the world mesh. Of those, 855 / 302 /
78 carry a motion risk. Missing mesh files affect 931 / 376 / 298
placements, including interactive visuals. Do not assume those are safe.
`NW_NATURE_STEIN_06` covers 46 fireplaces in Khorinis and 8 in the valley.
`NW_NATURE_STEIN_03` covers 23 stalagmites in Khorinis. Check the support
and base of each type. `OBJ_CITY_BOULDER*` also appears on windows and
hearths. Exclude these props from natural boulder replacement. Inspect
`NW_MISC_CAVEWALL_01` on carved objects and `OMWABROWN05` on attached
meshes before any global assignment.

### Silhouette shortlist for #2941

At 640×360 and 60° vertical FOV mark a foreground pixel if any of its
four neighbours is sky or at least 2 m behind. Coordinates below are
centroids of the source faces in cm. Use the fixed eye and target in the
view list to reproduce the mask. Counts refer to pixels on a single
triangle, not continuous line lengths. Inspect the mask before edits.

| View | Face | Centre X Y Z | Depth m | Pixels | Action |
|---|---:|---|---:|---:|---|
| akil-ledge-near | 226352 | 34878 4688 1936 | 11.42 | 147 | Break the straight lip locally. Keep the ledge and grass line. |
| bandit-arch | 195424 | 29994 5151 −1612 | 16.68 | 81 | Protect the opening and head clearance. |
| outer-ridge | 300618 | 49683 8128 37315 | 5.73 | 114 | Soften the angular fold while preserving the overhang. |
| cave | 241894 | 36942 7302 32591 | 8.23 | 75 | Check the interior step against collision. |
| dark-ridge | 67301 | 16907 5920 −36358 | 8.02 | 206 | Review the long straight side against sky. |
| ice | 17953 | −31060 953 4205 | 11.30 | 184 | Hold out the peak. Preserve its apex. |
| canyon-wide | 10734 | −33834 −809 13747 | 11.26 | 134 | Preserve horizontal strata on the crest. |
| east-slope-7707 | 314209 | 32319 −5066 −5671 | 10.46 | 55 | Hold out the stone-to-masonry boundary. |

### Limitations

This is a two-sided geometric visibility estimate. It omits VOB occlusion,
alpha cutouts, animation, lighting and displacement. The masks cannot
establish a lighting defect or an actual leak. The crossing at the
arch and the narrow contact at the road need in-game checks. Keep
`xardas-valley`, `valley-north-2427`, `ice` and `east-slope-7707`
outside tuning. The valley north view covers road and soil.

## Plan and log

2026-12-28 — #2940. Surveyed all three original L0 manifests and scene
placements. Used 18 fixed cameras, including waypoints 503 and 330 in
NEWWORLD, 925, 555 and 902 in OLDWORLD and 309 in ADDONWORLD. Waypoint
indices are zero-based. The eye is 150 cm above the point. Review
material assignments in #2944 and rerun the same coverage accounting
in #2946 and #2947.
