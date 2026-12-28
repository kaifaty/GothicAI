# Study: "Dense sea of grass" without drawdown FPS (budget ≤ 1,5 ms)

Date: 2026-12-06<br>
Branch `feat/grass-lush-sea` (from `origin/main` `19252287f`after PR #2087)<br>
User reference: dense wavy green clearing, smoothly going into green hills and a dense edge of the forest with soft shadows (level *Ghost of Tsushima* / *Horizon Forbidden West* / *KCD II* / *UE5 Foliage*).

---

## 1. How it looks and works in practice - a standard with numbers

"The effect of a solid living sea of grass is not" made up of millions of identical "sticks to the horizon, but of millions of identical sticks to"the horizon **four synchronous layers at distance**:

| Zone from the camera | What the eye sees in the standard | Effective density | Share of visible bare earth | What's really drawing GPU |
|---|---|---:|---:|---|
| **Nearby (`0 – 5 м`)** | A solid, voluminous carpet of beams, through which almost no earth can be seen; squirt, veins, grass | **700 – 1 200** stems² | **5 – 15%** (mostly in the shadow of the roots) | Dense 3D bundles of 2–3 curved opaque grass without `discard` + 3D grass |
| **Mid-near-middle (`5 – 14 м`)** | Solid green "coat", single waveling wind, soft golden-green lumen | **450 – 700** stems² | **< 10%** flat-eyed | 2-stem beams/slightly extended bands (2–3 segment), synchronous 2D wind waves |
| **Medium (`14 – 35 м`)** | A single soft green surface with noticeable waves of gusts, without lumens of brown soil | ~150 – 300 widening² | **0%** (earth = tone of grass) | Extended 1–2-segment bands + smooth transition to color and normal soil |
| **Far hills (`35 – 200+ м`)** | Velvet sunny green slopes with soft tree shadows and running ripples of wind as (in the reference!) | **0 grass-geometry** | — | **A velvet turf shader in the landscape**: color in tone of medium grass + 2D-waves of wind + sliding "plus" rim/sheen + dense edge of bushes / trees |

**Key visual numbers of the standard:**
- **The contrast "land grass" (`ΔL`):** in successful demos and AAA meadows, the brightness and shade of the ground under the grass differ from the average **more 15–25%** grass and go into **warm chlorophyll green-olive** rather than dark brown mud. In brown soil, even `1 000` stems/m² "smack-leak".
- **The area of the near circle is tiny!**  FOV 90° (`~1/4` circle):
  - `0 – 5 м` = everything **`19,6 м²`**;
  - `5 – 12 м` = **`93,5 м²`**;
  - `12 – 64 м` = **`3 104 м²`** (in **27× more** area than the entire near zone!).
  Therefore, 90% sensations of "bundness as in life" are created only on the first **`~113 м²`** in front of the camera!

---

## 2. How to solve it in modern engines and what traps they have

### Reference architectures
1. ***Ghost of Tsushima* (Sucker Punch, GDC 2021, Eric Wohllaib — ~2,5 ms basic PS4):**
   - **Zero grass cards / zero `discard`:** opaque geometry of grass blades (hardware Early-Z, zero alpha overdrow).
   - **Short-Grass Folding (multi-stem):** one instance/record of a blade of grass on the nearby LOD by `gl_VertexIndex` is decomposed immediately into **2–3 grass-fan** - doubles / triples the density without growth of buffers, CPU placement and number of instances!
   - **GPU-bunch (Voronoi clumping)** + **color inheritance and normal relief at the root** ("junction slope" disappears completely).
   - **Aggressive LOD:** near ~15 vertices (7–6 segments), at the middle distance of 7 vertices + discarding 3 from 4 grass blades with the extension of the remaining ones, then only the relief.
2. ***Horizon Forbidden West* (Guerrilla Decima) and *KCD II* / *UE5*:**
   - **Multi-stem bundles (clumps)** instead of single stems: one instance carries a ready-made fan of 3–5 grass with different inclination and height.
   - **The Hard Rule of Albedo Consent (Color Matching / RVT):** the color of the earth under the grass is adjusted to the average tone of the grass carpet, and on the far slopes (`> 30–40 м`) geometry gives way to the "velvet" shader of the earth with the synchronized brilliance of wind waves.
   - **Connected wind waves (`10–25 м` + `4–8 м`):** visually "stitch" thousands of individual blades of grass into a single living field.

### The main traps (what not to step on)
1. **Raise `BladesPerM2` globally across the ring `64 м`:** increases the time of CPU `buildCell` in 3×, blows SSBO cells from `25 МБ` to `75+ МБ`, breaks the gold-test `placementKept` and throw away ~500k of the distant grasses which 30–60 I'm still making noise.
2. **Alpha test cards (`discard`) instead of opaque geometry for the main grass:** they turn off `early_fragment_tests`, explode quad overdraw in 4–8× and break through `1,5 мс` budget in 2–3 times.
3. **Increase the density of grass without working with the ground (`grass_ground.glsl`):** if the grass remains dark brown texture with `GrassGroundShade = 0,72`, the gaps still look dirty ground, and the distant hills look "bald" in contrast to the dense foreground.
4. **Too thin long stripes or too glossy specular:** at high density cause TAA flickering and "silvery flare waves".

---

## 3.  Jivat audit ( `main` `19252287f` code) and gaps

Code `grassparams.h`, `grassplace.cpp`, `grasspack.h`, `grassdraw.cpp`, `grass.vert`, `grass_ground.glsl` and `grass_pbr_v6` (`meadow_dense`: `362 047` of grass grass blades, `1 040 645` triangles, `194` draw calls, `25,4 МБ` SSBO):

### Where are our `362 047` grass grasses sitting now?
 `BladesPerM2 = 320`, `Ring::full = 10 м`, `fadeFrom = 48 м`, `radius = 64 м` (in the camera cone ~90°):

| Distance lane | Square in the frame | Entries in SSBO (now) | Proportion of all files | The problem is now |
|---|---:|---:|---:|---|
| **`0 – 5 м`** | `~19,6 м²` | **~6 300** | **1,7% (!)** | Totally 320 stems/m² — squirrel-shaped 30–40% dark-land |
| **`5 – 12 м`** | `~93,5 м²` | **~29 000** | **8,0%** | 260–320 stems/m² - Not enough sea " |
| **`12 – 24 м`** | `~340 м²` | **~62 000** | **17,1%** | Average density, widening begins to close the gaps |
| **`24 – 64 м`** | `~2 760 м²` | **~265 000** | **73,2% (!)** | **Nearly three-quarters of all grass and top budget is spent beyond 24 m**, where the detail is no longer visible! |

**Main conclusion of the audit:** our engine spends **73% highest budget for the far ring `24–64 м`** and all the **9,7% — the first `12 м` in front of the camera** that it takes up **60%+ screen**!

### What else is in the way of `grass_ground.glsl` (a string audit 63–84)
1. **No 2D wind waves on the far hills:** in `grass_ground.glsl:74`, the ground reads only the 1D front of `foliageFrontAt(pos.z, ...)` and does not cause `foliageWaves(pos, scene.foliagePhase)` – the running waves of gusts "break off" at the grass border!
2. **There is no "velvet" effect of turf on the hills (`far > 0`):** at 25–150 m, the landscape receives only light `GrassFarTint = (1.00, 1.10, 0.74)` and `GrassLeanSheen = 0.16`. Without micro-infection of turf and soft sliding sublight-silky response (velvet rim), the far-flung hills look like a smooth painted texture rather than an extension of a sea of grass.
3. **Too dark brown shadow between grass blades near:** `GrassGroundShade = 0,72` multiply the already dark brown-olive texture of the earth evenly by RGB (without the green bounce of chlorophyll), emphasizing each gap between the heaps.

---

## 4. Proposed architecture of the "Dense Sea of Grass" in Jivat (budget ≤ 1,5 ms)

All 4 levers are placed on our existing pipeline (`GRASS_PLAIN` with a s `early_fragment_tests`, `packIndices`, `grass_ground.glsl`) ** `0` byte-dope. RAM, `0` MS CPU `buildCell`, `0` extra draw calls and bit saving `placementKept`**:

### The 1 — GPU Multi-Blade Clump Folding in the near circle (`0 – 12 м`, without `discard`!)
The exact analogue of **Sucker Punch *Ghost of Tsushima* Short-Grass Folding** built right into `packIndices(pack)` (as we just did for 3D bouquets and 6 segment grasses!):
- **`0 – 5 м` ( `Clump3Near`, ~6 300 recordings):** each 16 byte `Grass::Blade` record on GPU is disclosed  **fan-bustle 3 grass-block** (1 main `5` segment + 2 neighboring `±1,5..3,5 см` `3`-segment with different height, bending and hue) = `25` vertices / **`19` triangle**.
  - **Density in `0 – 5 м`: `320 → 960` stems/m² (×3!)**
  - Price: `6 300 × (19 - 11) = +50k` triangles!
- **`5 – 12 м` ( `Clump2Mid`, ~29 000 recordings):** each record is disclosed in **grass-coat** (`2 × 3` of the = `14` vertices / **`10` triangle**).
  - **Density in `5 – 12 м`: `320 → 640` stems/m² (×2!)**
  - Price: `29 000 × (10 - 6) = +116k` triangles!
- **Price compensation (to meet net `0,00 мс`  RTX 3080!):**
  - Total gain in `0–12 м` – total **`+166k` triangle** (`1,04M → 1,21M`, `+16%`),  `GRASS_PLAIN` with `early_fragment_tests` front-back dense foreground **before throwing off closed ground and back blades of grass**.
  - Additionally (under the switch/setting) you can slightly press the tail ring `fadeFrom/radius` (`48/64 м → 38/52 м`), removed ~80–100k squashing of useless sub-pixel grasses on 45–64 i the total budget will be **it is not more expensive (or even cheaper!) than the current one**!
- **Biomic differentiation:** 3×/2× the bush works at full strength in a sun meadow (`Meadow`), softer in the forest (`Forest` – to preserve natural islets-curtinas, not to make lawn in more often!) and does not touch the rare steppe (`Dry`).

### The 2 lever is the "Velvet Soot" on the ground under the grass and on the far hills (`grass_ground.glsl`)
- **Close to the grasses (`0 – 12 м`):** soft chlorophilic rebound in the shadow of the roots (instead of gray-brown `0,72` - slightly green scattered rebound `vec3(0.68, 0.78, 0.62)`), visually "stitching" the base of the beams with the ground.
- **On the middle and far hills (`18 – 200 м`):**
  1. Synchronize `grass_ground.glsl` with **2D-wind-wave `foliageWaves(pos, scene.foliagePhase)`** (the same as in `grass.vert`) – the running wind waves will go in a single stream from the hero’s boots to the horizon!
  2. Add cheap **velvet-sheen** (1 procedural noise of the bumps + sliding warm green grazing rim on sunny slopes `~0,01 мс` GPU) – distant meadow hills will become soft "velvet", as in the reference demo!

### Lever 3 - Live Running Wind Waves (Coherent Meadow Waves)
- Intensify the 2D coherent gust wave (`FoliageWaveSwing` + `GrassLeanSheen` on the crest of the wave with a soft warm green clearance `through`) in open meadows so that the field is read by a living "breathing sea" in motion, not just chaotic trembling.

### Lever 4 - The edge of the bushes on the edge of the meadow (synergy with `ForestField`, optionally second step)
- In the ~30% reference picture, the depth of the frame is given by **thick cascade of bushes and undergrowth on the border of clearing and forest**, casting soft shadows on green hills. Our `ForestField` (12 Blender 3D species) already knows how to plant bushes without collisions - expanding its veil belt at the junction of `Meadow ↔ Forest` will increase the similarity with the reference without changes in the render of grass.

---

## 5. Implementation and results (`grass_lush_sea_v2` → `v5`, 4K Retina + TAA + clip)

- **Implemented features:**
  - `grasspack.h`, `grassdraw.cpp`, `grass.vert`, `grass.frag`, `grassbladeatlas.cpp`, `grass_cull.comp`: multi-stage GPU clump folding and smooth macro-geometry (detailed study: `smooth-blade-research.md`):
    - `Clump3MacroLink = 12` (`3 × 14`- = 87 vertices / 81 triangle on `< 0,6 м` square → `0–2,6 м` meadow/swamp – Subpixel accuracy of `0,40 px` arc on a 400 pixel stalk);
    - `Clump3UltraLink = 10` (`3 × 7`- = 45 vertices/ 39 triangles on `0,6–1,8 м` meadow/swamp);
    - `Clump3NearLink = 8` (`5+4+4`  = 29 vertices/ 23 triangle on `1,8–5,5 м` meadow/swamp, **960 stems²**);
    - `Clump2MacroLink = 13` (`2 × 12`- = 50 vertices / 46 triangles  `< 0,6 м` forests) and `Clump2NearLink = 11` (`2 × 6`-segm on `0,6–2,4 м` forests);
    - `Clump2MidLink = 9` (`2 × 2`- = 10 vertices/ 6 triangles on `5,5–14 м` meadows and `2,4–14 м` forests **640 stems²**, smooth care of the second stem on `10,2–13,9 м`);
    -  `fine` (`kind == 1`): `6` segments (`< 0,8 м`) → `4` segment (`< 2,2 м`) → `2` / `1`;
    - **projective (uniform) UV-interpolation of trapezoids** (`side * uvW, uvW`  `grass.vert` → `inBlade.x / inBlade.z` in `grass.frag`) removes diagonal fracture of the veins on tapering and twisted quads (`0` additional triangles) + soft natural contrast of secondary veins in `grassbladeatlas.cpp` (the central keel and texture of the sheet are preserved), + accurate `sideVPrev` in motion vectors. Disable switch: `JIVAT_GRASS_CLUMP_FOLD=0`.
  - `grass_ground.glsl`, `grass_common.glsl`, `grassfield.cpp`, `grassdiag.h`: chlorophilic green bounce in the shadow of the roots (`GrassGroundChlorophyll`) + `grass.vert` 2D-synchronous wind waves `foliageWaves`, two-scale noise of bumps (`grassValueNoise / 65280.0`) and sliding velvet rim on distant hills (`GrassVelvetFarTint`). Disable switch: `JIVAT_GRASS_VELVET_GROUND=0`.
  - Enhanced coherent 2D wind wave (`waveAmp` to `0,34`) and crest lighting (`waveCrest`) in `grass.vert` and `grass_ground.glsl`.
- **Numbers and checks (`v5`):**
  - `gothic-grass-test`: **23 104 301** (`placementKept`, `packIndices` modes 1.13, switches) - passed; `engine-platform-link`, `engine-rpg-link`, `engine_layers.py check`, `debt.py check`, `check.py run --all` — green.
  - Budget for `meadow_dense` (`v5`): `1 741 261` triangles (`205` draw calls, **`0 Б` supplement. RAM** `25 429 616 Б`, **`0 мс` supplement. CPU**, `0` `discard`  `GRASS_PLAIN`); on `east_forest_low`: `1 153 216` triangles (`317` draw calls).
  - On `meadow_far`: `649k` triangles (`+6%`), distant hills soft velvet green without overlights; 90- 4K-clip `meadow_wind_waves.mp4`: smooth wind waves without flickering and pop-in; on 2× macro-crope `blade_zoom2x_v2_v4_v5.png` geometric steps and diagonal zigzag veins completely removed.
