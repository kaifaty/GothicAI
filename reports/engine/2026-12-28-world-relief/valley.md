# Valley of Mines local snow test (#3140)

Keep [regional-52](regions.md#accepted-technical-baseline). Neither the
previous five-key experiment nor this local correction clears the side
view. Do not install the experiment.

## Reproduction

In a fresh uncooked copy of regional-52 run
`PYTHONPATH=scripts/content:scripts/content/mesh3d python scripts/content/world/ice_wedge.py BASE COPY`
with the same converted base and Python dependencies as the regional bake.
The inventory numbers refer to the unmodified L0 mesh. The connected
component within 18 m of face 17953 contains 36 faces in OLDWORLD
`-5_0`. Only these uses of `OW_ICEDRAGON_MOUNTAIN_05.TGA` get the
`WEDGE_` prefix. The other four snow keys, caves, ground, VOBs and remote
uses stay original. The maps use the grey marble set at 8.6 m and 18 cm
with a new colour map targeting 75% of the linear mean of the original
_05 texture. The BC1 endpoint estimate was (0.118, 0.121, 0.101). The normal and
packed height remain registered.

Follow the [regional cook](regions.md) on separate copies, including collision,
and run `scripts/bench/mines-relief.bench` on each with displacement on.
Revert by switching back to the untouched control. A new texture key
outside the base texture catalogue can restrict simplification. Do not
reuse these exploratory aliases for production without a LOD and cost check.

## Evidence and limits

One 640×480 pair with the #2946 build. Local archive under
`~/.local/share/gothic-ai/relief3137/3140/` includes `mines-regional`,
`mines-wedge`, the candidate delta and preparation log. Both loaded 429
indexed cells and 87,963 collision triangles with 48,332 vertices and
zero reported positional error. Material identities differ. All 337
source triangles in the edited cell matched, including 1,011 light
samples, 61 border vertices and no new open edges. The final script
adds staging and selection guards after the bake. An auxiliary camera
search failed to fetch a dependency after verification. The game used
fixed views by the dragon and plateau waypoints.
Both runs skipped incompatible entries in `campfire.json` and `fire-rest.json`
on the older build. These checks cover the terrain only.

- At 16:30 the original front smears diagonally. The replacement sharpens
  the front but reads as beige stone. Right-hand veins run almost the
  full height of the multi-storey wedge and converge at its tip. See
  `ice-start`, `ice-slide` (162 frames), `ice` and forced `ice-l0`.
  Noon shadow hides part of the face without removing the streaks.
  `ice-wide` includes the hero. The tip belongs to the source mesh.
  The bands depend on mapping and orientation and survive forcing L0.
  Colour calibration alone cannot repair them.
- Dark ridge keeps fine fractures and a sharp straight edge through
  `panorama` (108 frames). The longer `mountain` wall has broad regular
  beds and repeated narrow vertical cracks. No new change was visible
  here. Smoke partly covers `volcano`, branches obscure the plateau.
  These views support retaining the existing slopes, with limited
  coverage of lava. No change to scree or snow outline.
- The Khorinis `valley-control` view of the shared
  `OW_SURFACE_MOUNTAIN_03.TGA` area is partly obstructed. The control
  remains on the original registry entry and the same 403 cooked cells.
  Ground under nearby objects 5238, 5386 and 5419 remains
  `OW_ICEDRAGON_GROUND_02.TGA`. No placement edits or new support claims
  for the 24 unresolved boulders in #2947. No timing comparison.
