# Their materials are grayer and lighter than the originals: the glare of a rough tree

21 october 2026. Ryzen (RTX 3080, Vulkan, GI Probes) and Mac (M1 Pro, Metal, without GI).

## Symptoms

Our dark tree in the game looked gray and light next to the originals, even when the average color of the atlas matched the measurement of the original. The port boxes ([report](../../content/2026-10-crates-redesign/README.md)) had to lower the target by a third, and the top of the pile still remained lighter. The ([#347](https://github.com/kaifaty/GothicAI/pull/347)) session explained this by the blue reflection of the sky: the engine adds it only to materials with a lighter light ORM. She estimated that the upper edges were lighter from him twice.

## What the engine does

Your entry in `materials.json` puts a sign in alpha ORM. Only these pixels get PBR, the originals are illuminated in the old way.

| Light | Original | Your material before editing |
|---|---|---|
| sunshine | Lambert | Lambert × (1 − metallicity) + GGX, F0 = 0,04 |
| spotlight | Lambert | same, `light.frag` |
| scattered | sky and ambient (without GI) or sample GI |  AO maps extinguish the sky |
| sky-flop | no | LUT the sky is reflected split-sum Karis: `ambient_light.frag` without GI (Mac), `probe_ambient.frag` with GI Probes (Ryzen) |

The color of the texture is the original, and we have it through `textureAlbedo()`: `ACESinv(texel·0,78 + 0,001)·5`. Texel 0,057 becomes albedo 0,25, texel 0,015 — 0,11. This stretches the dark tones 4–7 times. The glare with F0 = 0,04 does not grow, so it is noticeably weaker on the tree than in the physical render. At 0,88 roughness, the reflection of the sky gives 0,02 from the light of the sky. Scattered skylight on a dark tree - 0,09–0,2 from it (0,8 × albedo). Calculation: Shader formulas.

## How much did the render give: control on the same texel

To separate the render from the content, the original drawer is passed through the path of its materials.  `materials.json` for `NW_HARBOUR_WOODCRATE_01/02` contains only `scale` or a rough ORM constant 0,88. Mesh and texture - original, only the path of lighting changes. Stand - `own-mesh-market`, frame of pile of boxes in the shadow of a corner of the yard, Ryzen.

Median brightness of faces, linear RGB of the frame after tonmapping:

| Fringe | The Old Way (original) | The way to the right | The way of his own, after the editing |
|---|---:|---:|---:|
| top, front | 0,0457 | 0,0508 | 0,0456 |
| top, small | 0,0416 | 0,0460 | 0,0416 |
| top upper | 0,0457 | 0,0516 | 0,0456 |
| top, right | 0,0331 | 0,0380 | 0,0331 |
| sideways | 0,0344 | 0,0376 | 0,0343 |
| sideways | 0,0312 | 0,0347 | 0,0314 |
| B/R facet | 0,30–0,33 | 0,32–0,37 | 0,30–0,33 |

Before editing, the path of their materials gave +11–12% brightness and blueness. That's the gray film. With 1 roughness, without a ORM card, the add-on is the same: +11%. After the edit, the edges coincide with the old path. Other differences in frames - shadows of foliage in the wind.

## What the render doesn't explain: Atlas heaps

Our heap is lighter than the original 2,6 times on the upper edges (0,108 vs. 0,042) and 1,5 times on the sidelines. The render from this gives only 6–7%: on our pile of edits takes −6% from the top and −6…−9% from the sides. The rest is content. This was shown by three control runs on Ryzen with corrected assembly.

![Original; our mix with an even albedo equal to the average texel of the original; our insect with our atlas](content.jpg)

- **Geometry.** Our mix with a flat albedo equal to the average Texel of the original (0,057 / 0,047 / 0,024) almost matches the original in tone. Side edges: 0,034 vs. 0,033, upper 0,057 vs 0,042. The top is open, and the cubes of the original are pressed into each other. Norms of the original are rigid, as we have: the top deviates from the faces on average by 1°. So his dim top isn't from smoothing.
- **Map of normals and ORM.** The atlas without them gives the same shot as with them.
- **atlas.** With our atlas, the same mesh is lighter even 1,8 times on the upper edges and 1,3 times on the lateral edges. The average atlas texel across the entire sweep is 0,036 / 0,030 / 0,016, a target a "third darker than the original.". But the 53% of the sweep area is occupied by a dark box behind the slits and joints, their texel near 0,012. Visible boards — 0,069 / 0,057 / 0,030. This is 1,9 times lighter than the target and 1,2 times lighter than the original. The goal matched the average only due to the edges that are not visible in the game. The chest has internal faces in its `INNER` zone, the boxes do not.
- **Why are they grey.** Sinev gave and render, but on the frame B/R grew only by 0,01–0,03. The smooth albedo with the color of the original on our mix also gives B/R 0,41–0,43, and the original itself — 0,30–0,33. The brown color of the original gives the color distribution in its texture: dark dirt and moss. The middle doesn't tell you that.

Atlases of boxes are adjusted to the old render, their reworking is the user’s decision. If you redo, the goal must be measured on the visible edges. Box by slit - a separate zone, like the `INNER` of a chest.

## Change

`materialSpecularWeight(roughness, metallic)` in `shader/lighting/material_brdf.glsl`:

```glsl
return mix(1.0 - smoothstep(0.5, 0.8, roughness), 1.0, metallic);
```

Weight multiplies the GGX of the sun and light fixtures (`materialBrdf`) and the reflection of the sky in both ways: `ambient_light.frag` without GI and `probe_ambient.frag` with GI Probes. Metal gets full glare. The rough dielectric is illuminated in the same way as the original: Lambert, scattered light, AO and relief of the normal map.

Why 0,5 and why 0,8. Calculation according to shader formulas, Texel 0,015, sun on 57°:

| Roughness | Peak GGX of the Sun / Lambert | The reflection of the sky / sky in the scattered, looking at the forehead 73° |
|---:|---:|---|
| 0,3 | 14,5 | 0,40 → 1,50 |
| 0,5 | 2,0 | 0,34 → 1,12 |
| 0,6 | 1,1 | 0,30 → 0,93 |
| 0,7 | 0,9 | 0,27 → 0,56 |
| 0,8 | 0,7 | 0,24 → 0,32 |
| 0,88 | 0,5 | 0,21 → 0,23 |

Before 0,5, glare has a peak in the mirrored direction and a rise to sliding angles. It is visible as a glare, it must be left: glass, wax, polished stone. From 0,8, the reflection is almost independent of the angle and lies flat gray film, which the originals do not have.

Weight by market set zones (medians of roughness and metallicity by sweep):

| Zone | Roughness | Metallicity | The weight of glare |
|---|---:|---:|---:|
| windowglass, lamps | 0,22–0,35 | 0 | 1 |
| candlewax | 0,56 | 0 | 0,90 |
| sack-skin | 0,70 | 0 | 0,26 |
| wood, rope, cloth, bag, fur | 0,82–0,95 | 0 | 0 |
| blades, shields, brass | 0,55–0,57 | 0,78–0,84 | 0,97–0,99 |
| iron trolleys, counter, windows | 0,61–0,68 | 0,48–0,65 | 0,66–0,89 |
| sign-iron | 0,88 | 0,17 | 0,17 |

The sign iron in its ORM is rough rust, almost no metal, and there is almost no glare left for it. That's what it says in the atlas.

Options rejected:
- **Less F0 for the rough.** It does not extinguish the growth along the Schlick to the sliding corners at the glare of the sun: the same gray edge remains.
- **Remove only the reflection of the sky.**  GGX of the sun and lights remain. When 0,88 is rough at sliding corners, it gives up to half of Lambert (table above).

## In-game verification

Ryzen, `own-mesh-market` and `own-mesh-relief` with the root of the market set, before and after editing, and with `JIVAT_CONTENT=` for the originals.

![Lots of boxes: original, before editing, after](crate-pile.jpg)

![The counter under the lamp: the original, before editing, after](counter.jpg)

![Box near: before editing and after](crate-close.jpg)

![Metal: barrel with weapons, original, before editing, after](metal.jpg)

Brightness of pixels that have changed more than 3 from 255 (median after/up):

| Frame | The pixels have changed | Brightness |
|---|---:|---:|
| lamp-stand | 8,6% | 0,85 |
| spot (relief) | 22,9% | 0,77 |
| sun-cart | 3,6% | 0,92 |
| pile | 6,6% | 0,93 |
| gunbag | 8,7% | 0,93 |
| rooftop counter, fabric | 5,8% | 0,93 |
| shield on the (wall metal) | 0,3% | 0,88 |
| barrel with weapons (blades, hoops) | 1,5% | 0,91 |

Metal objects change only the tree: poles, rivets, boards barrels. On blades and hoops, the difference is less than 3 from 255. Synthetic fixture `scripts/content/test-material.py` (the roughness band from smooth to matte and metal strip on the pavement at the lamp) varies little: 0,6% pixels during the day, 0,1% at night. The smooth part and the metal according to the formula do not change.

### Mac

Mac M1 Pro, Metal. GI  Mac is off (`gi = 0`), so the reflection of the sky is through `ambient_light.frag`, not through samples. Local runs with the same points and roots. Before each run, it was checked that there was no other game on Mac.

![Mac: a lot of boxes, original, before editing, after](mac-crate-pile.jpg)

| Fringe | The Old Way (original) | The way to the right | The way of his own, after the editing |
|---|---:|---:|---:|
| top, front | 0,0467 | 0,0524 | 0,0467 |
| top, small | 0,0406 | 0,0459 | 0,0406 |
| top, right | 0,0337 | 0,0392 | 0,0337 |
| sideways | 0,0315 | 0,0350 | 0,0315 |
| B/R facet | 0,34–0,44 | 0,38–0,46 | 0,34–0,44 |

- **Controlling.** No GI swelling up to more than Ryzen: +11–16% and B/R +0,03–0,04. Reflection takes the open sky without visibility of samples. Once edited, the frames of the heap, drawer and counter match the old path to 1 from 255 (PSNR 84–91 dB).
- **Our set.**  −15% counter on 10% pixels, −9% trolley, heap of −7% (B/R faces −0,02…−0,04). The shield and barrel of the gun are changed only in the tree.

## Limitations

- Market and Box Atlases Have Not Changed. They are adjusted to the old render, and after editing the subjects in the frame on 6–15% darker than the previous one.
- The reflection of the sky in its smooth materials without GI (Mac) is still unaware of enclosed spaces: it extinguishes only SSAO.
- Threshold is set in shader, no flag. Turn off your cards completely — `JIVAT_CONTENT=`.

## How to reproduce

- Assembling before editing – `main` to PR, after – branch PR. On Mac — `BENCH_HOST=local`. The test benchs are running like this:
  - `BENCH_HOST=ryzen JIVAT_CONTENT=~/.local/share/gothic-ai/content-staging/market-set/content scripts/bench.sh own-mesh-market`;
  - `own-mesh-relief` — equally;
  - originals - c `JIVAT_CONTENT=`.
- Control on the same texel - the root with one `materials/materials.json`:
  `{"NW_HARBOUR_WOODCRATE_01.TGA": {"scale": 1.0}, "NW_HARBOUR_WOODCRATE_02.TGA": {"scale": 1.0}}`. The roughness variant adds `"orm"` with a permanent card (1, 0,88, 0) from `write_dds` to the QQ `scripts/content/test-material.py`.
- Controls and runs on Mac went through seven points `own-mesh-market`: barrel with weapons, heap, shield, trolley, counter, barrel and box. The dot blocks are copied unchanged.
- Medians of faces - rectangles on the faces of the frame 800×600, the median of the linear RGB.
