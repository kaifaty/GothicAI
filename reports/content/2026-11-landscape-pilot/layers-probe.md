# Layer test: light, material, stones

Note to review the order of steps of the form [landscape-plan](../../../docs/landscape-plan.md) after [rock-sampling](b2-geometry.md#user-verdict-and-reason-analysis-2026-11-13). Users have allowed the download of CC0 sets with Poly Haven 2026-11-13 ("Yes, download").

**State (2026-11-13):** shot. The rock material gives a clear difference on each frame with the rock; the reflected light in this open space changes only the shadows; the stones on this wall have nowhere to stand, they are not appreciated. Along with the old texture, the painted grass disappears along the edges - the layout shows that it must be returned in a separate layer. **The user by frames and clip chose the material of the rocks the first step of the view (2026-11-13, "Yes, the material first");** step-in [note B3](b3-rock-material.md).

## Goal

Three samples of the form in a row, the user did not distinguish from the original. The study called the order of return "light → vegetation → materials → rocks by meds → land density". The test test checks this in the game: in the same place (boulder and wall by the road, `NW_FARM2_TO_TAVERN_02` point) and with the same frames, each layer is shot separately so that it is visible which one makes the difference before the system is built under it.

Vegetation is not included in the sample: it needs a system of specimens (step B5).

## Standard and numbers

| What | Current | In the sample | Wherefore |
|---|---|---|---|
| Density of rock texture | 43–58 pixels per meter (512 px per 9–12 m) | 680–920 (4096 px  4,5–6 m) | scattering `4_0`, `5_0`; camera-standard 500–1000 |
| Material maps | colour; light | color, Normal, AO and Roughness; GGX | [schedule](../../../docs/graphics-plan.md), line "Materials" |
| Foot walls | line | slab-block | reference `02` [pilot's notes](README.md#the-standard-of-life) |
| Reflected light | switched off | enabled single-frame |  2 step of revising the tracing, adopted 2026-11-12 |

 `NW_NATURE_STEIN_03` – Laminated Rock, Repeated in Both Sides. `NW_NATURE_STEIN_02`  `_04` is lined with a strip (v from 0 to 1 in height of the wall) with painted grass on the upper edge.

## How others decide and what we have tried

- **Bluepoint** (Shadow  Colossus, Demon's Souls): Old geometry is a bar with previous collision; the picture is made by materials, specimens of rocks, decals ([research](../../engine/2026-11-12-world-detail/README.md), 2.6).
- **Rocks in modern games are mostly separate meddles**, not stretched land; the junction is hidden by the attraction of the tops to the ground and mixing its color ([note-book](../../engine/2026-11-12-world-detail/research/terrain_materials.md)).
- **Our scan pilot 2026-11-06** ([report](../remaster/megascans-pilot/README.md)): the smudge on the original site worked; flat scan of forest land near convincing, from afar lost to the original with painted grass. So the ground in this sample doesn't change: it needs real grass.
- **Traps are from there:** the middle color count only on baked atlas texels;  GLB 65 535 vertex limit; the increase in scanning makes cracks large.

## Engine capabilities

- **Materials** (`materials/materials.json`): color, normal and ORM maps by texture name, `scale` scan scale, stacking against `antitile` (`offset` or `rotate`: random-shift hexagonal cells, `Jivat/shader/materials/main.frag`). What's not: projections across the world, parallax, mixing materials, your sweep for the strip.
- **Objects** (`worlds/<МИР>/vobs.d/*.json`): mix-c turn collisionally; no scale, no level of detail.
- **Reflected light:** `JIVAT_RT=1 JIVAT_GI=1`; probes need about 10 c after transfer of the chamber.

## Approach

1. **Light.** Same frames with reflected light, content empty.
2. **Materials.** Three wall textures take maps of one layered cliff scan `marble_cliff_03` (Poly Haven, CC0; 5,75 m, 4096 px). The scale of the 2 deployment in `STEIN_02/03` and 1 in `STEIN_04`: the whole scale retains all the seams of the original scan. Color is reduced to the average `NW_NATURE_STEIN_03` and corrected by game frames (below). The painted grass on the top edge of `STEIN_02/04` disappears;  `--fringe` key collects a layout that returns it on top of the scan.
3. **Stones.** Six moistened boulders of the `rock_moss_set_01` (Poly Haven, CC0) in three dimensions: 2–3 m, 1,2–2 m and 0,6–1 m; kit-piece. Places count [`landscape_rock_spots.py`](../../../scripts/content/world/landscape_rock_spots.py): the edge where the steep rock meets the ground, no closer to its limit to the edges of the network of paths and 3 m to the objects of the base. 56 rocks, grid collision.

```sh
blender -b -P scripts/content/mesh3d/blender/rock_set.py -- --source <источники>/rock_moss_set_01/rock_moss_set_01_4k.gltf \
    --out <источники>/work/rocks --material OWN_LANDSCAPE_ROCKSET_01 --prefix OWN_LANDSCAPE_ROCK --scales 1 0.6 0.3
python3 scripts/content/world/landscape_rock_spots.py NEWWORLD --rect 4,-1,5,0 \
    --near NW_FARM2_TO_TAVERN_01,NW_FARM2_TO_TAVERN_02,NW_FARM2_TO_TAVERN_03,NW_FARM2_TO_TAVERN_04,NW_FARM2_TO_TAVERN_05 \
    --rocks <источники>/work/rocks/rocks.json --count 8 12 36 --out <источники>/work/spots.json
uv run --no-project --with numpy --with pillow --with scipy python scripts/content/landscape_probe.py <набор> \
    [--layers material] [--antitile off] [--fringe]
TEMPEST_WINDOW_SIZE=2560x1440 BENCH_HOST=ryzen JIVAT_CONTENT=<набор> [JIVAT_RT=1 JIVAT_GI=1] scripts/bench.sh <сценарий> <папка>
```

Sources lie outside git: `~/.local/share/gothic-ai/content-sources/landscape-probe/` (336 MB, list - `credits.json` ). The shooting scenario is temporary, like a rock sample, with 10 waiting before the frames.

## Acceptance

User on the frame sheets "now | light | material | material and | stones all together" and clip of the passage along the wall. My assessment of the personnel is recorded separately and the verdict is not considered.

## Outcome

Shooting: Ryzen, 2560×1440, Noon and 17:30, sets over empty content. The scores below are mine, not the verdict.

| Layer | What do you see | Footage |
|---|---|---|
| Light | The wall doesn't change in the sun. Shadows are lighter: under the spruce, the shadow side of the boulder; the picture is generally brighter due to the habituation of the eye | [light](shots/layers-light.jpg) |
| Materials | The main difference is the sample. The wall and boulder read like a stone: layers, ledges and cracks are voluminous, near sharply. When the sun is low, the relief gives shadows, the difference is strongest | [wall](shots/layers-road-3.jpg), [boulder](shots/layers-road-4.jpg), [evening](shots/layers-eve-3.jpg) |
| Grass on the edge (makeup) | Returns the place character: without it ledges naked, with it "- the same place, better done." | [ledge](shots/layers-ledge.jpg), right-third |
| Stones | Not estimated: the removed path stood three small stones from the 56 | [stone-head](shots/layers-kit.jpg) |

### What I had to fix in the material

1. **Color by game footage.** The magnification to the middle original (0,46 / 0,59 / 0,73) gave the sun a wall in 1,4–1,5 times brighter than the original and paler: "the original/new" ratio on the same pixels 0,74 / 0,68 / 0,52. The reason: the original texture of the engine shows through its curve and shines on Lambert, so equal average textures do not give equal walls on the screen. Amendment 0,78 / 0,72 / 0,56 (Finding 0,36 / 0,42 / 0,41) divergent brightness in the sun 6–12 %, in the shadow of the new darker 9 %.
2. **Stitches.**  `offset` laying cuts layers with straight seams along the boundaries of the cells ([pair](shots/layers-seam.jpg)). Without it, strata and ledges are continuous. Price: on a large surface in the distance (arch at the gangster camp) reads a repetition of the picture with a step 4,5–6 m.
3. **Grass on the edge.** `NW_NATURE_STEIN_02/04` carry painted grass along the upper edge; she disappears with the scan, and the ledge looks naked from a distance.  `--fringe` layout: these two textures are assembled in the original layout (1, 455 pixels per meter), the grass of the original mask lies on top of the scan. This texture does not go into the game: it contains the pixels of the original.

### Findings

- **The foot of this wall is the road itself.** The edges of the track network go in 0–2,5 m from the junction of the rock with the ground, a corridor with a width of 3–5 m. There's no room for big stones; most of them stood in 15–35 m from the path, at other walls of the site, and on ledges above the road, where it looks random.
- **Stones cannot be lightened under the wall.** Bringing the set brightness to the wall (×1,57) gave pale red boulders; the assembly leaves the set its own color with the same screen correction.
- **56 stones - 615 thousand triangles:** small stones have a large grid, there are no levels of detail in additives.
- **The three textures are the rocks of the whole island.** The set changes and distant mountains; they don't read.
- **Sharp material shows flaws in the original's mix:** flat edges of the boulder and the seams of its sweep (dark rectangle on the edge) are more noticeable than under a blurred texture. It's a work to round up variant A and project the world.
- **The elevation map of the scan - 16-bit PNG;** `convert('L')`  Pillow cuts it to white.
- **Price is not measured:**  4096 — 44 MB of three cards; the frame and memory are not compared.

### Conclusion and what's next

My conclusion, the decision is up to the user.

- **The order of return from the study is confirmed for the material.** The shape (three samples) is not visible to the user, the material is visible immediately. Light in the open space gives little, its place is forest and spaces. Stones should be tried with bags where the rock has an open foot.
- **The rock material is really three things in the engine** (step3, render code:)a layer of grass and moss on the edges and (on top mixing by weight at the top or decals); variation against repetitions that does not tear the (layers shift along the formation or large hue map); projection across the world for faces where the original's sweep is stretched or torn.
- **The form remains auxiliary:** rounding of the faces of variant A under the new material; relief from the elevation map of the same scan.
