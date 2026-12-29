# Custom materials, maps, sets and measurements

Render contract, materials registry, city kits and quality pilots. Summary - in the section ["How it works now"](own-content.md#how-it-works-now).

<a id="plan-and-log"></a>The history of the render changes remains in [journal parental document](own-content.md#plan-and-log).

## Maps and render

- Render: the meddling of the world and static vob read theirs DDS-card `JIVAT_CONTENT/materials/materials.json` (by default `~/.local/share/gothic-ai/content`). Key is the texture name of Gothic, fields are optional `albedo`, `normal`, `orm` (paths relative to `materials/`) and `scale` (UV multiplier, default 1). Color and ORM — DXT1/DXT5, normal is DXT5nm (X in alpha, Y in green). The tangential basis is built on derivatives; the finished normal falls into the previous `R32U`, AO / roughness / metallicity - into the additional `RGBA8`, which is allocated only when the cards are turned on. Your records are marked in alpha ORM, including records with `albedo` only or `scale`. Only for them the sun and spot lights get GGX (Trowbridge–Reitz), height-correlated Smith and Schlick F0=0,04 dielectric, color metal; the former Lambert is multiplied by (1 - metallicity). The glare of the sun, light fixtures and reflection of the sky are multiplied by the weight of `materialSpecularWeight`: in the dielectric it fades with roughness (1 to 0,5, 0 from 0,8), the metal receives a full glare. The rough wood, cloth and rope are therefore illuminated as originals – Lambert, diffuse light, AO and relief of the normal map, without gray film reflection ([report](../reports/engine/2026-10-21-rough-specular/README.md)). Shadows and attenuation common with scattered light. The reflection is taken from the LUT view of the sky in the reflected direction, with the growth of roughness mixed with the sky irradiance; split-sum — analytical approximation of Karis, without new pass or LUT and without compensation for multiple scattering. AO the maps extinguish only the scattered light of the sky, not the sun, lamps or reflection; the same SSAO is reflected as the previous ambient; without GI, this is the only additional cancellation. In GI Probes, reflection is added by a separate shader version of its materials: the visibility of the sky is taken from existing ones sky flags are sample tracing and stored by six 4 bit coefficients in free high bits of sample recording; closed spaces are covered by the same sample weights. RGB-diffuse GI integration, tracing and number of passes do not change. In the final GI Probes and surfle lighting, only the scattered portion of the pixels with its record is multiplied by AO × (1 − metallicity); reflection of samples is added after this multiplier, SSAO and exposure are retained. With `albedo`, color and transparency classification are determined by the map itself, the original texture is not loaded in (case of error DDS uses built-in stub with no mark of swaps), census notes `replaced`: source name → path from content catalog (`materials/…`). Previous textures are used without writing; remove the directory or ask `JIVAT_CONTENT=` to turn off your cards. /ORM and PBR are not supported for water, sky, forward materials, texture animations and morph models; skeletal models get them with 2026-11-08, and normal tops of their bones turn ([journal](#plan-and-log), 2026-11-08);  albedo is also valid for static forward material, and other cards are not applicable to it. Testing [fixture](../scripts/content/test-material.py) and [render-test bench](../reports/render-features/2026-10-18/tools/rf.bench) on Vulkan and Metal; DDS fixtures are created locally and are not stored in git.
- Direct albedo downloads in variations of static and skinned mesh and fragments pass through `Resources::loadMaterialAlbedo`: the final name is searched for in `materials.json`, a successful substitution is noted by ordinary `materialAlbedoReplaced`, in the absence of its albedo, the former bootloader is called. The error of own DDS gives a stub without opening the original and without marking the substitution. Variations include only `_V0`/`_C0` tags that the engine substitutes;  `V`/`C` letters do not include the words. The transparency classification is recalculated for the selected albedo by the original `alpha_func`, group, `color.a` and resolution of the alpha test, as in the constructor; the alpha test is turned off by default. Explicit redefinitions of the regime persist.  target `gothic-material-texture-test`: real Resources with temporary DDS/JSON, variant name census, blank index and skinned `ProtoMesh`/`MeshObjects::Mesh` creation with material verification draw bucket.

- Antirepeat of their cards is turned on at the `materials.json`: `antitile: "offset"` - random shift, `"rotate"` - also random rotation; `"off"` and the absence of a field retains the previous samples. `antitile_cell` — positive final cell size in units of scaled tile, by default 1,0.  [Mikkelsen, JCGT 2022](https://jcgt.org/published/0011/03/05/) Hex Tyling Mixes Three Neighboring Cells with Brightness Contrast albedo. Cell coordinates, rotated derivatives and luminance weights are counted once. Color takes three samples; at maximum weight ≥0,7, normal and ORM take one common dominant cell, otherwise three cells are used. Between 0,6 and 0,7 weights, the auxiliary weights converge smoothly to the dominant cell: there is no jump at the switching boundary. XY normal is translated from the rotated UV to the original tangent plane. It only works on `MATERIAL_MAPS` in static materials with their own record; flags and `antitileCell` are transmitted through `Material` / `DrawBuckets`. Shutdown — `antitile: "off"`; class-leading `offset` ([table](content-style.md#material-classes)). Synthetic testing – `scripts/content/test-material.py --pattern antitile --antitile off|offset|rotate`, `city` point of the test bench `rf.bench`; `--autocorrelation` measuring peak brightness during tile period, `--psnr` compares frames without content. Accepted thresholds: `offset` — ≥1,5× for `scale=2`, `rotate` — ≥2×. `--neutral-albedo --no-ao` with enhanced normality and `--flat-normal` control separate relief lighting from color.
- Projection on the world (rocks, [ 1 step B3](../reports/content/2026-11-landscape-pilot/b3-rock-material.md)): `"projection": {"tile_m": 5.75}` - recording cards are taken not by UV mesh, but by world position, `tile_m` meters of the world for repeat; `scale` it doesn't work. Double-plane projection (Quilez) — [`material_projection.glsl`](../Jivat/shader/materials/material_projection.glsl): the two planes that the face looks most at, selected by the normal vertex held within 20° of the normal facet; in the lateral planes v - the height of the world, the layers are horizontal, on top - the plane XZ. Derivatives - from position, from `mipGradScale`; normal rotates in each plane in the basis of `mappedNormal` of this flat sweep, then mixes. Price - up to two samples per map where both planes are visible, one in the rest.  G buffer of opaque materials that interfere with world and static interference; skeletal and morph models record works on UV. The incorrect type, `tile_m` ≤ 0 and the projection with a `antitile` other than `off`, reject the entire entry when read; alpha texture (record albedo or original not in DXT1) - when assembling material (`Resources::rejectMaterialMaps`, one line of the journal, then the original). Material that zen settings make transparent or alpha test in opaque texture is drawn in UV, the record for others remains.  `uvScale` bucket slot carries repeats per centimeter (`Material::projectionUvScale`); density for streaming textures - one repetition on `tile_m`, morph meshes - on UV. Tracing of samples and paths takes the color of the hit on the UV mesh (as with no projection, `scale` it also does not take into account). Check – `gothic-material-texture-test` (`projectionRecords`), `landscape-rock-material.bench` frames, price – `rock` booth seat `scripts/perf.sh`.
- Grass on the edge (rocks, [task 2 V3](../reports/content/2026-11-landscape-pilot/b3-rock-material.md#2-task-what-happened)): `"fringe": {"albedo", "normal", "orm", "tile_m": 2, "top": [0.2, 0.4], "bottom": [0.14, 0.26]}` field next to `projection` is the second layer on top of the stone where v messes ( `NW_NATURE_STEIN_02/04` bands have a fraction of the height from the top edge) not further than the proportion of `top` from v = 0 or `bottom` from v = 1: all the way to the first part, bundles to the second. Layer maps - on the world position in the same planes, its repetition; in the zone of beams, a pixel is a grass where the layer height (blue ORM, the grass has no metal; [build](../scripts/content/landscape_fringe.py) ranks it on each mepe) above the threshold rising from 0 to 1 by the end of the zone; the depth of the bands on the noise of the world only narrows to 0,55 recording. A pixel is a herb or a stone in its entirety: color, normal, ORM. Without `projection`, with a band outside 0.1 or vice versa, without one of the cards, without both bands - the record is rejected in its entirety; A card that is not loaded is a stone without a layer and a line of a journal. Layer maps in bindless go to the same three arrays after buckets and their frames (`DrawBuckets::fringeMaps`, `fringeTex` bucket), without bindless - slots 23–25; bucket 128 byte; streaming asks them for the density of the stone. Checking – `gothic-material-texture-test` (`fringeRecords`), frames and price – as in the projection. Layer maps with depth (baking with 3D grass, repeating 4 m) collects [`landscape_grass_layer.py`](../scripts/content/landscape_grass_layer.py); grazing in cards should be matte — [came out](../reports/content/2026-11-landscape-pilot/b3-rock-material.md#grass-layer-material-with-depth).
- Live foliage ([came out](../reports/engine/2026-11-14-living-foliage/README.md#outcome)): `"foliage": {"wind": 1, "flutter": 1, "translucency": 0.6, "anchor": "line"}` field records with its maps; `{}` — quiescence.  `"field"` anchor – a row of bread fields ([came out](../reports/content/2026-11-19-crop-fields/alive.md#8-step-b-what-happened)): swings like `line` with deeper ripples, gets a depth shading on the alpha `COLOR_0` like a crown, and lightens on the crest of the wave the (slope of normal and the increase in the openness of the top). The wind of the world swings the tops around the local axis of the X mesh (the roots of the leaves lie on it): tilting along the wind with the ripples of the traveling waves, the leaf's own swing with the pendulum of its length and shivering; shoulder length; the same thing in the shadows and in the past frame for TAA. `"anchor": "tree"` — tree mode ([built](../reports/engine/2026-11-16-modern-trees/tree-wind.md#2-what-was-built)): root at the beginning of the coordinates of the mesh, trunk along +Y; the barrel is leaning at the head and swings at the frequency from the height of the entire mesh (0,56 Hz at 12 m); the gust goes along the crown from the windward side and squeezes the branches on the wind, the scope and the frequency - along the length of the branch; the needle trembles with spots behind its front, in the lull of the crown almost test benchs - what the top says its color in its GLB (`COLOR_0`: R - the weight of the branch, G - its phase, B - the weight of the leaf tremors); the field is placed both bark and foliage with one `wind`, the old shift of the whole object from the wind such a mesh is not given. In the distance, the tree wind goes out in size on the screen: first the needles, then the paws, the last trunk, then the tree is drawn without wind ([effacement](../reports/engine/2026-11-16-modern-trees/tree-wind.md#4-distance-attenuation), switch `JIVAT_TREE_WIND_FADE=0`). The low sun behind the leaf shines through it (`translucency` - fraction);  `"anchor": "tree"` has a sky and lamps going through the sheet, and the crown depth is darker on A from `COLOR_0` — [crownlight](../reports/engine/2026-11-16-modern-trees/crown-light.md), switch `JIVAT_CROWN_LIGHT=0`. `wind` and `flutter` are multipliers 0–4, `translucency` — 0–1; a number outside the boundaries, unknown `anchor` or non-object - the record is rejected in its entirety. Switch - `[INTERNAL] foliage=0`, for test benchs `JIVAT_FOLIAGE=0|wind|light`. Tracing and GI see the sheet still and without a lumen. Verification - `gothic-material-texture-test` (`foliageRecords`, `foliageWindMaths`, `foliageTreeRecords`, `foliageTreeMaths`, `foliageTreeFadeMaths`),  `tree-wind-probe` footage, clips `ledge-wind`, `ledge-steady`, `walk-ledge`, `eve-backlit` rock shooting; field to the finished set of beams gives `landscape_grass_tufts.py --living`.
- Two sides of the material ([built](../reports/engine/2026-11-16-modern-trees/two-sided.md)): `"two_sided": "same" | "flip"` field recording - the mesh of the object with this material is drawn without cutting off the faces in the main passage, depth passage and all shadows (cascades, VSM, lamps; with and without meslets,)and shadow rays and GI fall into it on both sides. The foliage card is then written in GLB once, without a reverse-circuiting copy. `"same"` — side against the bypass is illuminated by the same normal of the top as the double of the card was illuminated (so writes spruce: its normal - from the shell of the crown); `"flip"` — the normal of this side is turned to the eye, like a couple with their normals on each side. `"off"` and the lack of a field is one side, as before; not a line or other word, the record is rejected in its entirety. The light of the foliage (`translucency`) comes from both sides. `doubleSided` the engine does not read from glTF: the bootloader is included in the base print, and the ready-made GLB flag already bears this flag. Only mix objects: the world's mesh, skins, morphs and particles field do not read; the hair, strands and eyes do not turn normally. Materials without field pipelines and drawing calls the former; bilaterally receives its pipeline on the passage. Verification – `gothic-material-texture-test` (`twoSidedRecords`), `own-glb-probe` (`sides-sun`, `sides-lee`, `sides-through`) and frame pairs `fir-probe`.
- Grass around the camera ([came out](../reports/engine/2026-11-14-grass-system/README.md#outcome)): `"grass": {"density": 1, "height": 20, "clumps": 1, "slope": 35, "edge": 150, "wind": 1, "translucency": 0.6}` field recording the texture of the earth; `{}` — quiescence. On the ground of this texture in the ring 64 m at the camera grow blades of grass geometry: spots and bumps, with the color of the root from the earth itself, under the wind of the world and with the lumen of the low sun; the earth takes the form of grass from afar. Recording from one `grass` map of the earth does not change: the material does not "become with its maps". `density` — 0–2 (fraction 320 grass-block on m²) `height` — 5–60 see `clumps` — 0–1, `slope` — 0–60° (the grass thins on the last 10° ), `edge` — 0–400 cm (the strip at the edge of someone else's material), `wind` — 0–4, `translucency` — 0–1; a number outside the boundary, not an object, `grass` with `foliage` or with `antitile` - the record is rejected in its entirety. The switch is `[INTERNAL] grass=0|1|2` (2 by default 1 ring 40 m 200 grass-block on m²)  `JIVAT_GRASS=0|1|2|ground` (`ground` - ground under grass without grass grass). There is no grass in the world with one mesh (built-in `-benchmark`) and with your cards turned off; she doesn't cast shadows, tracing and GI don't see her. Checking – `gothic-grass-test`, `grassRecords` in `gothic-material-texture-test`, shooting `landscape-meadow.bench`, `meadow` booth location `perf.sh`.
- Meadow land and its border with the road ([came out](../reports/engine/2026-11-14-meadow-ground/README.md#outcome)): `"ground": {"sward": {"albedo", "normal", "orm", "tile_m": 4}, "earth": {"albedo", "normal", "orm", "tile_m": 2}, "far": 5.3}` field of texture recording with `grass` - two layers on the world x and z instead of the painted earth: sod and earth, layer height - blue ORM. Where the layer and where the blades of grass are, one rule counts (`graphics/grass/grasscover.h` and `shader/grass/grass_cover.glsl`): bald spots and the edge of a meadow with an uneven line, which is moved by the heights of the layers. `tile_m` — 0,25–64 m; `far` — 0  2–16: from 15 to 40 m, the color of the sod is taken with repetition many times larger. The `"verge": {"of": "<текстура луга>", "reach": 90, "margin": 50}` field records the texture of the road lets layers of this meadow into its strip at the common edge: the turf tongues up to `reach` cm (0–120), the meadow land up to `margin` cm (0–100); the edge distance is considered when loading from the triangles of the piece (`graphics/grass/grassborder.*`), the base does not change. `"fine": 1` inside `grass` are small grasses of low sod: each node of the lattice, three times narrower, full density to 4 m, to 20 m thinner. `"broad"` (0.1 Qualification 1) – the proportion of broad grass grasses of short sods that stand among small; without `fine`, nothing is worth it; wide is not on the side of the road, closer to 25 cm to the border, on the baldness and its thinning sod ([fourth-round](../reports/engine/2026-11-14-meadow-ground/README.md#fourth-lap)).  `ground` and `verge` are not substitutes for the texture of the earth. `ground` without `grass`, with `projection`, without layer or with a number outside the boundaries `verge` without `of` or with `grass`, `foliage`, `window`, `projection` – the entire entry is rejected; `verge`, whose `of` is not a meadow with `ground` is not effective; map of the layer that is not loaded - the earth without layers and a line of a journal. Only in bindless: layer maps go to the same three arrays (`fringeTex` buckets), boundary - buffer `L_GrassBorder`;  bindless -free land former. The switch is the same as the grass.  `gothic-grass-test` (`grass_cover_test.cpp`), `groundRecords` in `gothic-material-texture-test`,  `game-verge-*`, `bare-low` and `meadow-verge` video `landscape-meadow.bench`; collector [`landscape_meadow_ground.py`](../scripts/content/landscape_meadow_ground.py).
- Rug: its material road ([came out](../reports/engine/2026-11-15-meadow-road/README.md#outcome)): `"track": {"crust": {"albedo", "normal", "orm", "tile_m": 4}, "loose": {"albedo", "normal", "orm", "tile_m": 3}, "ribbon": {"tint", "normal", "mask"}, "wander": 9, "fade": 0.6, "ragged": 1}` field recording road texture - instead of the painted road two layers on the world x and z, dry crust and loose earth (layer height - blue ORM), and three cards in the sweep of the grid itself, tape: tone, normal ruts (and mask red - shading, green - wear, blue - a fraction of its material). Near the pixel - crust or loose earth in wear, noise of the world and heights of layers; with 12–15 m layers mixed. `tile_m` — 0,25–64 m; `wander` — 0–30 see, that's how much tape pattern wanders through the noise of the world; `fade` — 0–1, how much depth and tone does the track lose where it goes out; `ragged` — 0–2, weariness. All three parts with all the maps needed; with `projection`, `foliage`, `grass`, `window` and repeat breakdown (`antitile`) the record is rejected with and without `verge` – permissible (without `verge`, the edge of the tape remains drawn).  `"border": {"albedo", "normal", "orm", "tile_m": 3}` field inside `ground` meadow is the land of its notches near the border with the road: a loose layer of road is put there, and on either side of the rib of the grid there is one land; the same land falls on the `verge` lane of the road with `track`. A value of incorrect type or off limits rejects the entire entry; `track`  `border`, whose card is not loaded, is considered missing - the road remains with one `verge`. Only the bindless path, the switch is the same as the grass; `grass parts 16384` in the test environment draws the road as one `verge`. Checking – `trackRecords` in `gothic-material-texture-test`, shooting `landscape-meadow-road.bench`; the set collects [`landscape_meadow_road.py`](../scripts/content/landscape_meadow_road.py), the numbers of material in it repeat the constants `grass_track.glsl` (#1478).
- Evening windows ([came out](../reports/render-features/2026-11-15-night-interiors/README.md#step-1-windows-pilot-on-the-house-near-the-market)): `"window": {"lit": 0.6, "until": 23.5}` recording field with glow (`"emissive"` greater than zero, mask alpha ORM); `{}` — quiescence. `lit` — the number of windows that are lit at night; `until` — the hour by which half goes out (24 - midnight, from 28,75 - burn until dawn). One repeat of texture – one window: the first candles light up in 21:15, the last – an hour later, extinguished within an hour around `until`. Light is the warm light of a candle, albedo does not darken. With `foliage` or `grass`, the entry is rejected. Masks of two textures at home by the market and a pilot copy of the content makes `scripts/content/window_glow.py pilot`; the field is not included in the work set.
- Home with Windows Extinguishing ([came out](../reports/render-features/2026-11-15-night-interiors/README.md#step-2-one-state-of-the-house)): `worlds/<МИР>/houses.d/*.json` files, one per piece of content, are read in order of names — `{"format": 1, "houses": [{"key": "market-inn", "center": [x, y, z], "size": [x, y, z], "yaw_deg": 24.5, "until": 24.5}]}`, centimeters of the world. The box is turned around vertically on `yaw_deg`; `until` — (18–36, 24 – midnight, from 28,75 – no break,)without it the house lies between 23:00 and 00:30 on its key. The lamps of the world deeper than 20 cm inside the box go out one after another nine game minutes before the end and return between 05:30 and the rest of the game 06:30; windows with `window` field on the walls of the house (up to 50 cm outside the box) go out with them. The dot takes the first house in order of files and records, so the smaller box is worth more than the larger one. Home keys don’t repeat between files, houses are nothing more 32; the file that violates this is rejected entirely. The set transfers the home files along with a part (`building_set.py compose`). What lamps of the base fall into the pilot's home, prints `scripts/content/window_glow.py lamps --base <база>`.

### Projected geometric displacement

**Experimental, opt in only.** The close views exceeded the 0.20 ms
incremental surface budget in the [rock comparison](#rock-projection-cost).

The [SDK panel example](../sdk/v4/llms.txt) under “World-projected relief on a static mesh”
uses one material across a UV seam and two repeat periods in the same scene.
For a standalone game, put the table under `content/materials/materials.json`.
Keys match mesh texture names case-insensitively. All map paths are relative
to the table directory and must point to DDS files inside it.

Combine `projection` and `displacement` on opaque static surfaces with
material maps and the visibility buffer active. Enable geometric displacement
with `JIVAT_DISPLACEMENT=1` for the preview. World position sets the
pattern for height and shading. Each material's `projection.tile_m` sets
its repeat distance in metres (positive, at most 10,000). Mesh UV `scale`
does not set that distance. Keep shared edge positions and smooth normals
consistent across UV islands. Different materials or hard normals can
produce different offsets on opposite sides of an edge.

| Height input | Authoring contract |
|---|---|
| `alpha` or `orm_a` (default) | Pack linear height into the alpha of a DXT5/BC3 `orm` map. |
| `ao` or `orm_r` | Use the red channel of `orm`. This also drives ambient occlusion. |
| `height` or `map` | Set `displacement.height` to a linear DDS. Height comes from red. Omit this path for either ORM source. |

The full offset is `(height - center) * scale_cm` centimetres. Use
`center` in [0, 1], `scale_cm` in [0, 50] and integer `max_subdiv` in
[1, 8]. The default fade runs from 800 to 1600 cm. Set `fade_end_cm`
above `fade_start_cm`. These offsets affect rendering only.

The visibility buffer samples the original position in the Z/−Y, X/Z and
X/−Y planes. Each axis contributes in proportion to the fourth power of the
smooth displacement normal component. Shares below 0.1% are skipped.
Between 0.1% and 1% each share fades in smoothly before renormalization.
An equal three-way blend keeps all planes. Raster, resolve and virtual shadow
passes use the same height mip based on camera distance and repeat period.
The mesh, meshlet and cluster bounds allow for both signs of the offset.

The resolve shader interpolates the original position and smooth normal
using the displaced triangle. Albedo, normal and ORM share the height planes,
weights and period. Each plane receives its own analytic texture gradients.
DXT5nm slopes follow increasing U and V in world space on either side of
a plane. Geometry fades with distance while this mapping remains active.
Projection without displacement keeps its biplanar mapping.

With `JIVAT_DISPLACEMENT=0` the visibility buffer keeps the same three
planes on the base mesh. The ordinary G-buffer uses the existing two-plane
projection. A projected surface owns its maps even with landscape blending
enabled. Neighbouring terrain can blend as usual. A grass `fringe` replaces
the rock shading in a strip selected by mesh V. Pack height in ORM alpha
or red because the strip uses the separate height slot. The rock height
continues under the strip. Different height fields across a mesh boundary
can still separate.

Near sun VSM pages (mips 0–2) can rasterize displaced geometry. Coarser
pages and local lights use the base mesh. Screen-space reflections reuse
the rendered image. Ray-query reflections and GI probes intersect base
triangles (proxy cut where enabled and available, otherwise L0 or source).
They interpolate mesh UV and vertex normals without projection or normal
maps. Reflections use a ray-cone mip and probes use mip 0. Expect a possible
change in appearance where reflections leave the screen.

**Limitations.** Leave `antitile` off and omit `wrinkle`,
`detail_normal` and emissive lighting. Incompatible records are logged
and skipped. A missing separate height texture or a projected ORM alpha
source without DXT5 disables displacement for that material. Inspect the
`materials:` log lines if the surface stays flat. Removing `projection`
restores mesh UV displacement. Removing `displacement` keeps the existing
projected surface shading.

#### Contacts between projected terrain and its neighbours

On opaque landscape geometry, the loaded material determines the height
field. The colour-blend class alone cannot identify displaced cliffs.
The packing worker records candidate L0 edges when the package contains
projected relief. At publication, `LandscapeSeamField` compares the actual
height texture, displacement parameters and world repeat. An identical
field keeps its relief across UV islands. At a shared edge with a static
flat neighbour (including POM) or a different projected field, both sides
must meet at the original mesh. The contact does not opt either surface
into colour blending.

`vis_displacement.glsl` evaluates distance in 3D from the original sample
to nearby segments of that field. Offset is zero within 4 cm to cover edge
quantization and returns smoothly to full strength at 24 cm. Hardware,
software, visibility resolve and virtual shadow passes share this rule.
The wrapped 4 m bins keep contact ranges separate from the 63 colour seams
per bin. An empty table leaves displacement unchanged. No per-site settings
are required. Remove the material's displacement entry to restore a flat
surface. Restore the original material table for a complete rollback.

This requires two resident matching edges. It does not repair open meshes,
T-junctions, sub-4 cm edges, independent object meshes or inconsistent
displacement normals. At a non-manifold edge the first pair can hide a
third owner. Inspect these sites before accepting a material assignment.
The [inventory](../reports/engine/2026-12-28-world-relief/README.md#boundaries-to-protect)
counts 75 / 55 / 219 such edges across the three regions.

The CPU check in `landscapeBlendMath` covers flat and
unclassified surfaces, identical and different fields and 64 contacts
sharing a bin with ordinary colour seams.

The 1440p comparison in the [arch run](../reports/engine/2026-12-28-world-relief/profile.md#in-game-with-height)
uses the same scan for all three rock keys. To isolate actual gaps,
unproject every second pixel along both axes from the previous-frame
depth and VP, then intersect its ray with the original opaque L0.
Count distances over 1 m behind a first rock hit within 15 m. Compare
counts per camera because TAA shifts the projection between captures.

| View | Before | With contacts |
|---|---:|---:|
| Wall | 1,307 | 5 |
| Road | 738 | 0 |
| Ledge | 509 | 10 |
| End of lateral move | 148 | 11 |

Of the 738 road hits, 590 were within 4 cm of a contact and another
138 within 4–24 cm. The original black strip samples background depth,
ruling out dark albedo or an inverted normal as the sole cause.
The 5th and 95th percentiles of front-facing road rock depth offsets
are −5.93 / +3.40 cm before and −5.93 / +3.38 after. The lip closes
without flattening the wall. The low-sun shoulder pan keeps the ruts
and grass and shows no continuous strip. The interior grass wedge
persists independently (#2943).

These counts include silhouette changes. On the flat side of the road
there are still 18 isolated samples over 1 m behind the mesh, down from
24, mostly on the left at faces 197252 / 228490. Do not infer a watertight
mesh from the right wall. The different-field case is covered by the
CPU contract. Check actual multi-scan transitions during regional staging.
Local evidence under `~/.local/share/gothic-ai/relief2938/2941/` includes
`shape.bench`, `base.log`, `fixed.log` and `pair0.jpg` through `pair4.jpg`.


#### Choosing relief by surface

| Surface | Coordinates and height | What to check |
|---|---|---|
| Opaque static rock | World planes and one shared height field | Match tile, normals, source, amplitude and center on adjoining pieces. |
| Meadow and track | World XZ for soil layers, mesh UV for the track ribbon. ORM blue controls layer blending. | Preserve grass, the verge and wheel ruts. These layers exclude displacement. Keep the adjoining rock flat if its edge opens. |
| Paving and masonry | Authored UV and ORM alpha or red | Align mortar in all maps. Match the POM source to displacement for handoff. |
| Small trim | UV and POM alone | No silhouette change. Use `JIVAT_PARALLAX=0` for comparison. |
| Moving prop and skinned character | Mesh UV and tangent-space normals | Turn the object or pose the arm. A landmark should stay on its vertex. Give each a UV material. |

For a rigid movable copy of a projected mesh, `VisualObjects::get` uses
`Material::forMovable` before bucket lookup. This keeps the original UV
scale and maps and drops projection, its fringe and projected height.
A static instance can still use the same source record. Skinning transforms
normals with the pose. World projection is unavailable on the skin path.

With a 4 m source UV repeat and `scale: 2`, a repeat covers 200 cm.
A 4 cm recess corresponds to POM scale 4/200 = 0.02 at unit global gain.
Use `center: 1` so white is the unshifted crest. This matches the nominal
range on a square UV grid. Stretch, angle limiting and mip filtering
affect the apparent depth. A separate height texture cannot supply POM.
With both effects enabled in visibility resolve, geometry fades from 8 to
16 m by default. POM ramps up with the missing geometry weight and fades
out from 12 to 20 m. POM alone fades from 8 to 16 m.

See [package examples](../sdk/v4/llms.txt#surface-examples).
Check `gothic-material-texture-test --projected-height` for material
selection, `gothic-cluster-lod-test` for handoff, `gothic-grass-test` for
ground cover and `gothic-skin-normal-test` for skinned normals.

For a projected rock with a grass strip, visibility resolve checks the
repeated mesh V against both outer limits before evaluating edge noise.
The limits include the shader's minimum transition width even on a hard
edge. Only pixels inside the resulting noisy band need both grass planes.
Ordinary biplanar rock still uses its two planes outside the band.

#### Active planes in visibility resolve

Resolve builds a three-bit mask from positive weights **after** the fade.
It takes the lowest set bit first to keep XYZ accumulation order. With
one plane it copies the samples directly. A rounded weight of one alone
cannot identify this case because another axis may still contribute.

In the #2855 heavy material variant (`glslangValidator -V -H
-DVIS_RESOLVE_HEAVY -DMATERIAL_MAPS`), SPIR-V replaced the three-index
scan with `FindILsb` and a mask loop. The single-plane branch exits before
the three vector multiplies and adds for color, ORM and normal. With all
maps present, one, two and three active axes still require 3, 6 and 9
gradient samples respectively. The mask adds integer work. Driver
optimization and divergence determine the net cost. Projected rock and grass fringe
share the original position and both gradients. With this change the
[8K pilot](../reports/content/2026-11-landscape-pilot/b3-rock-material.md#shared-projection-gradients-2857)
met the +0.20 ms surface limit on all three views. The slide added
0.164 ms and reached 8.653 ms for full GPU p95. Keep projected relief
opt-in while the road contact line remains visible.

#### Rock projection cost

The [joint pilot](../reports/content/2026-11-landscape-pilot/b3-rock-material.md#joint-pilot-2764)
kept the existing package. Check for an open edge against adjacent flat
ground before enabling relief. Restore the original material records and
restart to roll back both mapping and geometry.

One exclusive RTX 3080 run (#2760), Vulkan, TAA, 2560×1440. Three modes
used the same executable, route and 4K rock maps. Each used a 5.75 m period,
24 cm displacement range, 0.5 center and subdivision cap 8. The temporary
benchmark preserved UV scales 2/2/1 for A and B. A used distance-aware
routing with projected height and UV shading. B forced the projected
material's heavy tiles but kept UV shading. C used the same routing and
projected all maps. The benchmark controls are absent from game builds.

Times in ms. Surface is the median of the per-frame sum of all
`VisBuffer-Disp*` and `VisBuffer-Resolve*` GPU labels. The frame columns
give full GPU p50/p95. VRAM is peak device use in MiB across the mode.

| Mode | Road surface | Ledge surface | Slide surface | Road frame | Ledge frame | Slide frame | VRAM |
|---|---:|---:|---:|---:|---:|---:|---:|
| A | 0.831 | 1.239 | 1.224 | 6.816 / 7.193 | 7.314 / 7.536 | 7.517 / 7.760 | 3735 |
| B | 0.889 | 1.235 | 1.263 | 7.328 / 7.564 | 7.375 / 7.778 | 7.798 / 8.013 | 3733 |
| C | 0.981 | 1.532 | 1.506 | 7.575 / 7.775 | 7.669 / 8.054 | 8.004 / 8.340 | 3735 |

In road, ledge and slide order, routing (B−A) cost +0.058, −0.004 and
+0.039 ms. Shading including sampling and arithmetic (C−B) cost +0.092,
+0.297 and +0.243 ms. Total increments were +0.151, +0.293 and +0.282 ms.
Only the road met the target. Treat small differences as noise. This
single ordered run does not isolate a speedup from dropping weak planes.

The oblique view, grass edge, two-centimetre camera shift and end of the
slide retained fine cracks without an obvious new UV seam. A triangular
shadow under the grass was visible in all three modes. Still frames cannot
rule out transient shimmer. The GPU probe checks continuity at both weight
thresholds and symmetric three-axis blends. Keep the feature opt-in until
all three views meet the target with stable shading in motion.

## Register and city sets

- Register of its materials - `data/content/registry.jsonl`: rough comparison recipes (10 surfaces × 5 pipelines) and sets on a table, fixed HF revisions, licenses, English prompts, sids, parameters and map paths. `scripts/content/registry.py check [--content-root <каталог контента>] [--source-root <исходники>]` checks the schema, uniqueness, SHA-256 of each registered source and, when requested, external maps; `scripts/content/test_registry.py` — register-contract. The constants are in `~/.local/share/gothic-ai/content-sources/`, the `source_png` paths in the registry are relative to this directory and are accompanied by `source_sha256`. Staging retains relative references. `scripts/content/backup-sources.sh` checks local bytes, copies only this folder through rsync to `dev-ubuntu:~/gothic-ai/content-backup/sources/` and repeats the registry reconciliation there; for any exit error, the error is non-zero. CLI `import_imagegen.py import` causes copying after batch recording, library imports do not access the network. `scripts/content/bakeoff.py` generates only from text; Marigold  CPU filters are only available for the created tiles. Binary comparisons - outside git, in `~/gothic-ai/materials/out/` on dev-ubuntu and `~/.local/share/gothic-ai/content/bakeoff/` on Mac; `material_preview.py` makes reduced JPG with 2×2 repeat and CPU previews Lambert + GGX. `pack_materials.py` and `capture-materials.sh` pack DDS and film the city during the day via the original `rf.bench` runner on Ryzen with the `gq`. Before the queue, each run saves its copy of the binary, save and scripts in the `inputs/$RUN/runtime`; waiting applications do not overwrite each other's inputs. This test is `scripts/content/test_capture_materials.py` without SSH and games; nothing is switched on by default.
- [Comparison of material generators](../reports/content/2026-10-material-bakeoff/README.md): ready 50 card sets 10 JPG-leafs and 10 daytime pictures of the city Ryzen via `gq`. Users choose FLUX.1-schnell + filter; all resources remain `draft`. When packing DDS negative Z is pressed against 1e-6 with normalization: 2 pixel wall SDXL+Marigold is affected, in four variants FLUX 0; the original PNG does not change.
-  FLUX.1-schnell: 1024×1024, 4 Step, guidance 0, NF4 s double quantization and BF16 for T5 and transformer. T5 first counts text emblems and is released, then downloaded transformer; VAE  circular padding, denoiser – periodic latent shift. Once the agreement is accepted, `bakeoff.py enable-flux` only includes 20 recipes FLUX; `run-materials.sh flux`,  `normals --base flux` and `appearance --base flux` receive cards. Implicit HF authorization disabled; credentials from an external file are clearly transmitted only to downloaders FLUX. Before the unit stops, the runner determines the actual port address and checks the response; the same address is checked after restoration.
-  `generate.py prepare --set city-2` selects all 16 `include` and six additional composite home textures by the market (22 unique replacements). Prompt homogeneous surface - class core and state; module - the core of its class, `depicts` and the overall tail of the palette / light without the requirement of uniform wear. The physical proportions from the analysis of the idea set the rectangular generation of FLUX, then the map is brought to the square under the original UV. `tiled`  `strip` only closes both axes, `panel` does not close; the filter will follow the same boundaries. Modules save scale 1 and antirepeat off, `include` receive class mode and cell 1. The average linear brightness of its albedo is given by a common multiplier to the `target_luminance` of the original; `texture-luminance.cpp`  mip 0 decodes as `texdump.cpp`, takes alpha into account and outputs only a number, `measure_luminance.py --write` fills only a new column. Class range - landmark, exit marked.  HSV S saturation is limited to 0,30 ( `roof_tiles` 0,25) while maintaining linear brightness; roughness - by class, metallicity 0. Up to three attempts, all are saved in the registry with the seats, parameters, maps and reasons; the best is the one with the mark. Old `city-1` recipes are not rewritten. `run-materials.sh city --set city-2` only works on dev-ubuntu in the previous directory and general service stop budget. `pack_materials.py --set city-2` checks completeness, class, scale, brightness and antirepeat, writes DDS in the staging; including in the working catalog is prohibited. `material_preview.py --set city-2` shows albedo, normal and oblique light in the physical proportions of the module. `capture-city.sh --set city-2` via `gq` shoots blank set and staging: city/harbour during the day, market and two facade angles in the 12:00/23:00; census requires all 22 substitutions and zero discoveries of their originals. `--mac-city-fps` retain city-camera and window 6+20 from game time, waiting for free play to 40 minutes and checks the profile of the staff. Nothing is connected by default. Checks — `scripts/content/test_*.py`, `registry.py check`, `map_textures.py check`.
- [First city set `city-1`](../reports/content/2026-10-city-set-1/README.md) not accepted: Component walls were mistakenly replaced by homogeneous plaster. Historical result: 36 `draft` materials, 74 attempts in the registry 108 DDS in staging, sheet and 10 pairs of five 12:00/23:00 points on Ryzen.  11 materials are regenerated by the user's edits, only the saturation of 25 has been changed; everything albedo pass through HSV S 0,30/0,40. After three new attempts, one soil and five plasters are left as `best_available` with comments about paving/large spots. Census with set: 36 substitution and 0 discoveries of target originals. Mac, point "city": 55,74 → 54,14 FPS (−2,87%) by the method of the test bench. Set not on by default.
- [Second pilot of the city `city-2`](../reports/content/2026-10-city-set-2/README.md)  22 unique materials (16 `include` and six additional modules at home) 41 image in 42 attempts, 66 DDS in staging, sheet and eight pairs of shots. Seven options left as `best_available` with specific remarks; no more than three attempts anywhere. Brightness - by average original; maximum error PNG 0,0000422, DDS 0,001326. Ryzen via `gq`: Final 44/44 games with, both exit 0, 22 Substitutes and 0 Openings of Target Originals. Mac city: 59,168 → 57,676 FPS (−2,52%), overflow 0. Work content has not changed, the set is not enabled by default.
- [Comparison `city-2-imagegen`](../reports/content/2026-10-imagegen-ab/README.md): 12 new materials for 13 calls, a sheet of 12 pairs and five game threes; the choice remains with the user. It uses built-in `image_gen.imagegen` in text only, with no API key and input images. `import_imagegen.py import` accepts the original PNG and call recipes, retains all variants (up to three) and ten previous FLUX materials, applies the same brightness, saturation and map filter. Before processing, the selection of attempts and the axis of the entire set are checked. New maps are written into directories according to SHA-256 of their content: the modified processing receives new paths, the same result is reused.  FLUX source and copy are not overwritten; the mismatch of saved bytes causes an error. In case of unsuccessful re-imports, the previous registered PNG remain unchanged. `seam_fix.py` corrects only the seams viewed with a minimum incision in the overlap; panels don't close. Internal model, revision and seed tool not disclosed; in the register the name of the instrument, the audit and seed `null`. `pack_materials.py --set city-2-imagegen` retains the pilot's scale/antitile. `capture-city.sh --set city-2-imagegen --flux-root <city-2>` shoot through `gq` three sets with previous cameras `city-2.bench` and it collects five triples: the original, FLUX, imagegen. Results remain `draft` in separate staging; disconnect – Do not connect this directory. Checks – `scripts/content/` tests, registry, table and game census.
- The `scripts/content-textures.sh` offline census counts the area, scale of UV and tile textures of the mesh and static vob of the four worlds without running the game; [CSV check-up](../reports/content/2026-10-world-textures/README.md).

- [The 71 Urban Texture Design](../reports/content/2026-10-city-intent/README.md) contains places on the world mix and vob visuals, layout shares on UV and geometry, descriptions of purpose, 71 day JPG and a separate analysis of the wall near the market. For all 27 solutions, `module` shows the number of modules on a typical edge and proportion. `scripts/content-textures.sh --intent <JSON вне репозитория>` saves triangles, UV-sections, up to three clusters and top -5 visuals with number of instances; next Next post: `context.json` helps check camera overshooting. Partial UV site is only a `atlas` candidate: cropped tiles alone do not prove satin.  `scripts/content/city-intent.bench` cameras choose `intent_cameras.py` by area, normality and obscurity geometry of the world and the world vob. `capture-intent.sh --scenario <bench> --output <каталог вне git>` shoots originals on Ryzen via `gq`, with an empty materials index and HD catalogue; `--check <capture> <bench>` checks the completeness, order of commands and successful completion. Tool checks - `--self-test`, runner — `test_capture_intent.py`. View all 71 reduced original and 71 game shot; the best shots are selected from 89 main aisle shots and refinements. Restrictions of individual places are indicated in the cards: degenerate UV `STONEWALL_02`, blurring of a large module of the embankment near, overlapping the stellar background of the portal and dark soil. No uncut textures. Source textures, miniatures, geometry and PNG remain outside git in `~/.local/share/gothic-ai/texture-intent/`.

- Table `data/content/city-materials.csv` describes the purpose of 78 textures  71 `NW_CITY_*` / `NW_HARBOUR_*` and seven explicitly listed `NW_MISC_*` market and gate. Fields: `object`, `role`, `depicts`, `colour`, `weathering`, `orientation`, `layout` and four parts of the area in the `layout_share`. Solutions: `include` for homogeneous tile, `panel` for limited area, `strip` for strip, `module` for composite repeat, `exclude` for satin or unsupported material. `target_luminance` filled 65 objectives `target_coverage` - for three alpha panels; `map_textures.py check` requires finite numbers from 0 to 1, checks the previous fields, classes, fractions and scale. `update` retains the descriptions, solutions, brightness, coating and numerical measurements described below. Previous `city-1/2/3` sets don’t pick new ones `NW_MISC_*`;  `city-2` pilots' explicit anti-repeat `include` policy is taken from Bible classes; modules are always off.

- [Set `city-3`](../reports/content/2026-10-city-set-3/README.md)  `city_set.py prepare/import/reuse` selects 58 materials – all 60 solutions of `include/module/panel/strip`, except for the two metal textures of guns left for stage items 2. The set includes 55 opaque materials, including three ropes, and three alpha panels: a flag and two ivy;  CSV solutions are not changed. Up to three built-in text calls and immutable maps of each attempt are saved; CLI after the batch calls backup copy. Numerical parameters of composite materials inherit the class of the base (wood, plaster, stone or earth), metallicity 0. Proportions are taken from the analysis of modules and geometry of panels; tiled corrects on two axes, strip only on the measured axis, panel does not close. `texture-luminance.cpp --properties` it produces dimensions, brightness of visible pixels and scalar coating at alpha ≥0,5 without exporting the original; `measure_luminance.py --set city-3 --write`  `target_luminance` fills all 58 and `target_coverage` three alpha panels. `alpha_material.py` checks the coating with a tolerance of ±10 percentage points and the brightness / saturation of the visible part, makes a rigid mask and RGB dilation. `alpha_mips.py` keeps mip coverage below mip 0 coverage minus 10 percentage points; DXT5 used only albedo with actual cutouts, opaque RGBA remains DXT1. The current alpha pass applies only to three panels albedo; normal  ORM is stored in maps and DDS. [Alpha Rules](content-style.md#alpha-materials). `pack_materials.py --set city-3` requires the entire set and only `imagegen-filter`, `material_preview.py --set city-3` builds the sheet, `capture-city.sh --set city-3` shoots through gq 19 pairs and bypasses all substitutions for the census, `--mac-city-fps` retains the previous city measurement and the waiting limit of 40 minutes. Ready 58 records / 174 DDS, sheet and 19 pairs of images. Strict city-3 Census takes place on Mac and Ryzen: 58/58 Substitution, 0 Openings of the Originals Set. Selection of variations and preparation of fragments use common `Resources::loadMaterialAlbedo`; DDS-there are no aliases in the package. Work Content Has Not Changed; user-induction.

See [world relief map selection](../reports/engine/2026-12-28-world-relief/materials.md) for scan controls, height calibration and the limits of single-image reconstruction.

### Numerical measurements of material quality

 [2026-10-pilot-measures](../reports/content/2026-10-pilot-measures/README.md) pilot introduces 71 measurements of original; the current table contains **78** rows with seven added lines `NW_MISC_*`. `scripts/content/measure-originals.sh <game> --write` measures all lines: a separate build of ZenKit and decoder is in the temporary directory outside the engine. `texture-luminance.cpp --measurements` keeps RGBA in memory only and displays scalars. `measure_luminance.py --materials --write` atomically rewrites all 13 `MEASUREMENT_FIELDS` with new measurements, including previous non-empty targets; the remaining fields of the table, including brightness and coverage, are retained. `map_textures.py check` it requires a goal for all lines; old headlines continue to read. `update` save goals and recalculate meters when updating UV media.

| Fields CSV | Value |
|---|---|
| `target_period_u_uv`, `target_period_v_uv` | Dominant local peak of U/V spectrum, proportion of UV unit; 0 — no reliable peak. |
| `target_period_u_m`, `target_period_v_m` | Period UV × `uv_m_per_unit_median`, meters; this is a median estimate, not an exact individual length of the U/V panel. |
| `target_direction` | `U`, `V`, `none`; long axis of parts, U to the right, V down. |
| `target_direction_confidence` | Axial predominance of gradients, 0–1; diagonal/undirectional patterns may be low. |
| `target_oklab_l`, `target_oklab_a`, `target_oklab_b` | D65 OKLab **linear RGB** pixel alpha ≥128; L in [0,1], a/b final [−0,5;0,5]. |
| `target_log_spread` | p90 − p10  `ln(Y + 0.001)` on a fixed UV grid 256×256; linearity Y — Rec.709. A finite nonnegative number. |
| `target_detail_k3`, `target_detail_k9`, `target_detail_k27` | Average `abs(L − box_k(L))` on the same grid, k = 3/9/27 cells, rotating on both axes; finite-negative. |

`scripts/content/material-measures.h` contains a single metering function: it is called by the original decoder, and `material_measures.py` - through a small C ABI library in the temporary directory for our users PNG. Previous periods and directions use a maximum 128 of references on each axis; sum up the spectra of lines so that the shifted rows of masonry do not extinguish each other. Direction gives gradient tensor. Those calculations haven't changed.

For contrast and detail, the grid is always 256×256 by UV. The cell averages the linear Y of visible pixels (alpha ≥128) whose centers fall into it; on an axis less than 256 is taken pixel, covering the center of the cell. Empty cells are excluded from statistics; for the filter their Y is filled with the average Y of the non-empty cells to the logarithm. Percentyls are linearly interpolated between adjacent ordinal values. C ABI and `measure_material` is returned `log_spread`, `detail_k3`, `detail_k9`, `detail_k27`. Synthetics checks zero casting detail, doubling amplitude LInvisible pixels and the same result 64²/512² with neighbourhood.

`detail_gap.py OUTPUT.csv` measures seven prepared and seven final pilot-2 albedoes, as well as 58 selected PNG city-3 from the registry: goal, value and ratio across four metrics. `capture-quality-pilot.py detail CAPTURES OUTPUT.csv VARIANT...` counts the 1280×720 average Y, p90−p10 L and local detail with box9/reflection at the edges, then the ratio to `original` at each point. Both teams are launched through `uv run --no-project --with numpy --with pillow --with scipy python`. [Iteration measurements 3](../reports/content/2026-10-quality-pilot-3/README.md):  city-3 is below 0,9 by k3 — 54/58 k9 — 57/58;  pilot-2 in the frame facade 0,7444 and steps 0,8093. The new targets are only used in the separate 3 iteration pilot below;  city-3 processing is unchanged.

`material_scale.py` computes **plan** without rewriting the scale of the already assembled city-3: an integer number of parts, one total scale and a size error ≤15% over the measured axes. In modules, panels and bands scale 1, the number of parts is equal to `1/target_period_uv`. `measure_city.py --content-root <sources> --output <report>` writes a 71 line plan and measures the 58 of the selected albedo; the inability to correct both axes with one scale or the mismatch of direction is marked for a new drawing. For ROOF_INSIDE canvas 1536×681 three overlapping square modules; [proportionalism](content-style.md#size-of-details-and-direction).

New `city_set.py` recipes in the presence of `target_oklab` use `material_colour.correct_mean_colour`: three uniform linear gain clipping control of the saved 8-bit result with 0,005 tolerance on the RGB channel. The target color takes precedence over the previous brightness; the 0,30/0,25 saturation ceiling is not applicable. Old recipes retain the same processing. For alpha, the mean and tolerance are considered on the visible part. When `generate.py` attempts are exhausted, it ranks the target color by the maximum error of the average linear RGB relative to the current color `target_oklab`; separate brightness target is not required. `city_set.py reuse` applies a new color purpose to the selected albedo and all saved attempts, writes new immutables PNG and updates their numerical estimates. The remaining maps and source history are preserved. The selected result outside the current tolerance is rejected until the registry is updated.

`material_lighting.py` checks our images: one-way dark bands by H/V, Gaussian blur log-linear brightness with σ= type /8,  p90−p10 and plane with direction to the light side. Calibration on 11 given examples: 8/8 bad marked, 3/3 good missed; 40/58 picture-showing. This is a signal to view, color / wear can mimic light. `marigold_iid.py` it runs the Linux/CUDA -only local `prs-eth/marigold-iid-lighting-v1-1` fixed model, returns the sRGB PNG albedo, and does not overwrite inputs. Installation to dev-ubuntu: `~/gothic-ai/materials/marigold/.venv`, license CreativeML Open RAIL++-M. Three runs and color corrections recorded in the report. The tools only work on explicit launch;  `pytest scripts/content/`, `map_textures.py check`, self-test decoder and three actual IID runs.

### City-4: thought-out

[Step 1 city-4](../reports/content/2026-10-city-4-prep/README.md)  58 prepares new targets: 51 remaining city-3 material and seven market materials and fortification walls. Another seven lines retain the count, physical dimensions and centimeters of the `data/content/quality-pilot-2.jsonl`; parts of them are transferred from the text of the prompts. Totally filled with 65 lines;  11 's former `exclude` and two gun textures have new fields empty.

| Fields CSV | Value |
|---|---|
| `count_u`, `count_v` | Approximate integer number of distinguishable parts per source UV unit, U to the right, V down. Empty if there is no repeatable part on the axis. Saved pilot exceptions: one full board length, 1×1 module and average 2,5 plate STAIRS_01. |
| `counted` | What was considered by the reduced original: stones, rows, boards, leaves, spans or different details on the U/V. For a partially closed surface, an apparent step is indicated, resulting in an entire UV unit; for the uncountable, the reason for the empty account. |
| `count_direction` | Long axis of the parts considered: `U`, `V`, `none`; this is a manual observation separate from the spectral `target_direction`. |
| `parts` | Observed parts and their position in `module/panel/strip`: struts, bandages, slashes, openings, ledges, soil boundaries and other real parts. Empty at homogeneous `include`. |
| `uv_m_u`, `uv_m_v` | Meters per UV unit separately along the axes: weighted by the area of the median `uv_axis_span_cm / (uv_max − uv_min) / 100` for all sections of the accepted layout. Partial areas belong to it as before manual analysis `layout_share`; seven pilot lines have the registry sizes saved. |
| `element_cm_u`, `element_cm_v` | `100 × uv_m / count`, centimeters. Empty with the axis score; it is an estimate of the step, not a measurement of each stone. |

The score is given by the original, the spectrum remains the reference. For the next generation of city-4, these numbers are **scale 1**;  `scale` CSV and saved sets are not counted. The pilot method keeps the dimensions in centimeters, the correction of the middle color, Marigold only on the detector flag and the mixture of 50/50 in the linear RGB. The city-4 generator is not added by this step. Checking the table controls the score, the presence of parts, individual dimensions of U/V and the formula of centimeters; the old CSV titles are still being read.

All 58 new targets are viewed in reduced originals. Local 65 line sheet: `~/.local/share/gothic-ai/city-materials-review/2026-10-20/index.html`; next to only outside git lie the original previews and raw geometry. Limitations: manual counting is approximate, leaves overlap, solution and dirt hide the seams; physical medians do not guarantee the same scale in all places of the world. This is the preparation data, the game does not automatically apply them; no separate switch. Checks – `pytest scripts/content/`, `map_textures.py check` and offline `world-textures --self-test`.

### Quality pilot: B and C

[Step 2](../reports/content/2026-10-quality-pilot/README.md) saves the new prompt as an experimental [pilot-pattern](content-style.md#pilot-pattern) without changing the accepted template until the user decides. Seven selected materials have B (new text, scale/number of details according to plan, etc. middle color) and C (prepared B → Marigold IID on dev-ubuntu → middle color). `scripts/content/quality_pilot.py prepare` cook B, `build --marigold-log` check-in IID by SHA and it assembles two separate sets `~/.local/share/gothic-ai/content-staging/pilot-b/` and `pilot-c/`. Everyone 58 replacement of seven pilots, the rest 51 record 153 DDS squatting city-3. Shutdown – Do not connect these directories;  content working class does not change.

A separate registry is `data/content/quality-pilot.jsonl`, cards are `content-staging/quality-pilot-sources/`, immutable source of all attempts and IID — `content-sources/quality-pilot/` with a backup on the computer dev-ubuntu. ROOF_INSIDE assembled from three square modules with overlap in 1536×681 and single stretching to square UV storage. `capture-quality-pilot.sh` builds the current unmodified engine in its Ryzen folder and through `gq` shoots original/city-3/B/C on seven cameras `quality-pilot.bench`; checks completion, frames and all seven substitutions. Checks: `pytest scripts/content/`, `map_textures.py check`, both `--source-root` registries and game censuses.

Limitations of the current result: three B they do not pass the spectral size/direction; the other two have no known axes for physical warranty. All seven B/C average RGB ≤0,005. The light detector marks A/B/C as 5/4/1 from 7, but IID can erase structural seams: it is the reason for viewing each material, not automatic acceptance C. Prompt, scale and detector are not a substitute for visual in-game testing.

### Quality pilot: iteration 2

[Iteration 2](../reports/content/2026-10-quality-pilot-2/README.md) it also contains the same seven materials and scale 1. `quality_pilot_2.py prepare/build` takes the given number of details to the original UV-units, centimeters from individual sizes U/V and manual counting only our picture (±20%); spectrum is retained by reference. `prepare` corrects the middle color and adds only the PNG detector `prepared/flagged`. `build` check-in SHA exit IIDmixing them up 50/50 linearly RGB and recolor. Without the flag, IID is not called, the prepared albedo is saved byte. Normal/ORM it is the same as the previous CPU filter.

Register – `data/content/quality-pilot-2.jsonl`, the source of eight attempts and four IID — `content-sources/quality-pilot-2/` with a verified backup on the dev-ubuntu; cards - `content-staging/quality-pilot-2-sources/`, set — `content-staging/pilot-2/`. In it 58 records: seven substitutions, the rest 51 record 153 DDS coincide city-3. ROOF_INSIDE retains a 1536×681 composition of three square modules. Shutdown - don't plug in `pilot-2`. The shooting uses `QUALITY_PILOT_TASK=gothic-ai/quality-pilot-2` and `--compose-2`: seven PNG original/city-3/B/2. Checks – `pytest scripts/content/`, table, registry with source codes and four game censuses through gq.

The count and the middle color pass 7/7; maximum error RGB 0,00009043. Before/after flags 4/4 from 7half-strong IID weakens the stripes and preserves six stubbles, but does not guarantee the removal of light. Dimensions are the medians of geometry, and the manual count is approximate; it's a separate set to watch.

### Quality pilot: iteration 3

[Iteration 3](../reports/content/2026-10-quality-pilot-3/README.md) compares the previous source with new processing (`pilot-3a`) and six new images plus the old boards / embankment (`pilot-3b`). `quality_pilot_3.py prepare/build` linen ROOF_INSIDE, 1024², narrow joints middle-colored scale 1. The IID detector flag only corrects low frequencies in linear RGB `in × clamp(G(IID)/G(in),0.25,4)^0.5`, Gaussian σ=32 px twisted. Four iteration results 2 reused by exact SHAFive new ones received one run on the dev-ubuntu; both window flags – separate common run with the same settings. Repeated flags are only recorded.

`material_detail.py` pick up g0…g3 four numerical goals for the final PNG: log-strips B4/12/36/108 with a twist the small band is limited to 1,5, g0 — [0,8;1,6], the rest [0,5;3], tolerance ±3% or eight updates. After strengthening, the soft shoulder `M=max(R,G,B)>0.7 → 0.7+0.3*tanh((M−0.7)/0.3)` with a common RGB multiplier acts, then pruning, channel color and measurement. Normal/ORM the same CPU filter is obtained from the final albedo. Register — `data/content/quality-pilot-3.jsonl`; map — `content-staging/quality-pilot-3-sources/`; two sets contain 58 records, eight substitutions and previous 50 records / 150 DDS. The eighth material is `NW_CITY_WINDOW_03.TGA`: in 3a the input is the selected final albedo city-3 from the registry, in 3b - a new attempt 2. This panel module 1×1, scale 1, antirepeat off, physical canvas 193×214 cm; U-the joint is cut on the original canvas to a single resemblance in 1024². Parts of the new picture are manually checked with CSV. `build` it maintains `shoulder_pixel_fraction` to the shoulder in `material-metrics.csv` and JPEG-list width 1200 px ≤1 MB. Shutdown - don't plug in `pilot-3a` / `pilot-3b`;  content and previous sets are unchanged.

Color and visible score are 8/8 in both sets; maximum error RGB 0,00002784 / 0,00011938. Zero trimming in all 16 albedoes, including color; all four texture targets in ±3% at 2/8 and 5/8. The previous seven albedoes matched the SHA of the previous CSV in 14/14 lines; their treatment hasn't changed. The `QUALITY_PILOT_TASK=gothic-ai/quality-pilot-3` booth reshot 3a/3b via gq: 2/2 exit 0, 14 new staff. Original/2 reused with the same SHA binary `35d790b9…`; `detail`  28 frames measured, `--compose-3` reassembled seven frames JPEG. The facade with three window sections – main frame: **1,0472 / 1,0533** on the local part to original, the threshold ≥0,90 passed; stage — 0,9480 / 0,9788.  8/8 sub-sets and 0 open target originals, original open 8/8.  799 tests on Mac, 51 test module after refining metadata  78 rows, 16 recipes/ 32 PNG registry, invariants 58/8/50/150. The detector remains the signal to view, the sets – a separate pilot.
