# Modern procedural HDR fire and smoldering coals (`HearthFireAuto`)

- **Date:** 2026-12-03
- **Branch:** `feat/modern-hearth-fire`
- **Goal:** translate all vanilla hearths, fires, braziers, fireplaces, stoves, torches, fire spells and lava in all Gothic (NewWorld, OldWorld, AddonWorld, mods and vanilla scenes without packages `particles.d`/`materials.json`) from pixel 32×32–64×64 sprites of 2002 year and flat coals to modern turbulent HDR flame and breathable smoldering coals at zero volume of binary assets in git.

## 1. Asset audit and reference numbers

Visual and pixel audit of the basic textures of fire and foci from the game’s cache (`/Users/kaifat/.cache/gothic-ai/base/*/textures/*.DDS`):

### Vanilla sprites of fire (`T_PFX` / `VisualDecal` -> `main_pfx_e.frag`)
- `FIRE_COMPLETE_A0..A9.DDS` — 64×64 DXT1 (2848 B): large-pixel, murky yellow flames of fires and fireplaces.
- `FLAME_A0.DDS` — 32×32 (800 B) and `FLAME.DDS` — 64×64 (2848 B): flat pale beige silhouettes without temperature gradient.
- `TORCHFLAME.DDS`, `TORCHFLAME2.DDS` — 64×64 (2848 B): step 10-pixel sprites of torches.
- `FIRE2_A0.DDS` (128×128), `FIRETEXTURE_A0..A12.DDS` (256×256), `HUMANBURN.DDS` (64×64), `COALGLOW.DDS` (64×64), `LAVAOUTBURST.DDS`, `MFX_FIREBALL*`, `MFX_FIRERAIN*`.
- **The main reason for the "2002-view" in the night:** `mainEmissive` (`main.frag`) multiply the entire sprit by a single night `gain`  `EmissiveMaxGain = 6.0`. The HDR curve of the core and edge separation (`pushPfx.hdrInvRange > 0`) is turned on by **only** at the explicit `"hdr"` block in the `particles.d`. All vanilla lights have `hdrInvRange == 0`, which causes them to burn out under AgX into a flat lemon-yellow rectangle, and their low resolution is noticeable near the surface.

### Vanilla mixes of hearths, roasters, stoves and lava (`GBUFFER` -> `emissiveMeshGlow`)
The 8×8 warm pixel heat map (`r > 0.28 && r > 1.45*g && r > 2.2*b`) measured the exact UV boundaries of the coal (layers without touching stone, wood and wrought iron):
- `MOSTFIREPLACE02` (256×256, stone fireplaces/forges) and `MOWOFIREPLACE01` (256×256, wood hearths): a coal layer with cracked heat lies strictly in the lower right quadrant of `u ∈ [0.50..1.00]`, `v ∈ [0.49..1.00]` (~5% of texture area).
- `MOMEBRAZIER` (256×256, iron braziers:)hot coal stove strictly in `u ∈ [0.00..0.28]`, `v ∈ [0.54..0.78]` (61–82% heat density); rusty metal strips in `u > 0.28` excluded.
- `OBJ_CITY_STOVE_01` (256×256, urban cast iron braziers/furnaces:)fire behind bars inside `length(uv - 0.5) < 0.35` circle, grille retains dark silhouette at the threshold of brightness/color.
- `OBJ_CITY_STOVE_02` (512×256, oven doors:)cut through the heat on the oval door strictly in `u ∈ [0.63..0.88]`, `v ∈ [0.27..0.73]`.
- `TPL_LAVA_A0..A15` (256×256, animated lava:)molten veins in brightness/warmth albedo, cooling crust remains dark.
- **Exceptions (confirmed visually):** `MOMESMELT01` (wood/messels), `NW_MISC_OILLAMP_01/02`, `OBJ_CITY_STREETLAMP_01/02`, `OW_FIREDRAGON_VOLCANO_*` / `OW_NEW_DRAGON_FIRE_ROCK*` / `OW_MISC_BURNED_WOOD_*` (cold stone and charred wood without open heat).

## 2. Architecture and traps

### How others decide and what traps are taken into account
1. **Do not break the copyright `particles.d` and `materials.json`:**
   - Effects with author `flipbook` (`decl.flipFrames > 0`) or explicit `hdr` (`decl.hdrTo > decl.hdrFrom`) or `hazeShift > 0` or non-additive mixing (`alpha != AdditiveLight`) **stay away** (`FlameStyle::None`).
   - Bags with explicit `materials.json` `emissive > 0` and `orm != nullptr` retain a handheld ORM mask (`emberAuto == 0`).
2. **Don't paint color magic:**
   - If `shInp.color` has a cold/magical hue (blue/green/purple), procedural turbulence and HDR curve retain the sprite hue without replacing it with orange Planck fire.
3. **Coherent 3D convection "without synchronous cards":**
   - V `main_pfx_e.frag` position `wpos` recover `scene.viewProjectInv` (as in `mainGhost`), no new varyings. The overlapping fire billboards share a single 3D field of ascending turbulence with a tilt along `scene.worldWind.xy`, remaining strictly within the soft radial/textural envelope sprite (zero quad boundaries).
4. **Zero growth of GPU structures and zero interference with the `renderer.cpp`:**
   - `Bucket::emberAuto` it occupies the existing `landscapePad0` (`sizeof(Bucket)` remains exactly 160 byte), new `BK_*` bits are not required.
   - `PushPfx` receives `uint fireStyle` (20 bytes, limit Vulkan/Metal — 128 bytes).
   - `VF2_HEARTH_FIRE = 0x100`  `SceneDesc::viewFlags2` allows you to instantly switch both flames and coals on the fly without reassembling the world.
   - Coal emissions are encoded through an existing channel `outOrm.a = 1.0 - EmissiveOrmCode * share` it automatically works as if it were in a raster `ambient_light.frag`both RT `probe_ambient.frag`.
   - During the day at `gain ≈ 1.0`, the flame remains saturated without light, and at night the hot core goes into white heat with a soft bloom, while the tongues on the edge hold a deep orange-scarlet color (`edgeGain ≈ 0.16..0.28`).

### Switches
- `Gothic.ini`: `[INTERNAL] hearthFire=1` (default-on).
- Circumstances: `JIVAT_HEARTH_FIRE=0|1|off|on`.
- Bench: `hearthfire on|off|default`.

## 3. Acceptance criteria
1.  `hearthFireMath()` Unit Tests in `gothic-taa-test`: Fire and Coal Style Classification, `particles.d` `flipbook`/`hdr` Priority, Smoke/Magic/Stone/Tree Switching `setSwitch`/`setBenchSwitch`.
2.  A/B on Mac Metal (`NEWWORLD.ZEN`, `22:30`) in vanilla mode (`JIVAT_CONTENT=`) on fires, braziers, torches and hearths (`MOSTFIREPLACE02`/`MOWOFIREPLACE01`/`MOMEBRAZIER`/`OBJ_CITY_STOVE_01`):
   - `hearthfire off` vs `hearthfire on` one-point + two consecutive frames (`t0` and `t0 + 400 ms`) to confirm live upward turbulence of the flames and the respiration of coals;
   - cleanliness control on non-fire sprites and stone/iron frames of foci (0 false glow).
3. Total `scripts/island.sh` on Ryzen (`passed: true`, 835/835, 900 frames,) `SCENARIO=load_rewind scripts/e2e.sh` on Mac and green CI.

## 4. Results of the audit (Mac Metal, `NEWWORLD.ZEN`, `22:30`, `JIVAT_CONTENT=`)

### Autotests and layer boundaries
- `gothic-taa-test` (`hearthFireMath()`): **13 292 / 13 292** check-up.
- `engine-platform-link` (25 objects) and `engine-rpg-link` (26 objects): all layer boundaries are clean, `sizeof(BucketGpu) == 160` without growth of structures.

### Visual A/B on pure vanilla (`hearthfire off` vs `hearthfire on`)
| Scene | Comparison | Altered pixels | Warm gains | max ΔR / ΔG | Visual assessment |
|---|---|---:|---:|---:|---|
| The fire under the boiler (`OC_FIREPLACE_V5`, `MOWOFIREPLACE01`) | `tripod-off` → `tripod-on-t0` | `117 111` (`6.10%`) | `18 902` | `+240 / +233` | Multi-layered clear orange-gold flames around the boiler, a dense core without relight, smoldering cracks of coals under the woods; logs, stones and a cauldron without artifacts |
| Dynamics of flames and coals (`+450 мс`) | `tripod-on-t0` → `tripod-on-t1` | `97 140` (`5.06%`) | `27 336` | `+245 / +231` | The clearly visible upward turbulence of flame tongues and the slow breathing of coals |
| Cast iron oven (`STOVE_NW_CITY_01`, `OBJ_CITY_STOVE_01/02`) | `stove-off` → `stove-on` | `20 474` (`1.07%`) | `5 219` | `+224 / +216` | The hot coals through the cast-iron grille under the pan; furnace case, hood, walls and curtains are clean |
| Wall torch (`FIRE_MEDIUM`, `2.4 м`) | `torch-off` → `torch-on` | `221 118` (`11.52%`) | `4 726` | `+233 / +237` | A clear core and living flames without pruning along the quad boundary |

### Footage A/B
![Fire under the boiler, hearthfire off](tripod-off.jpg)
![Fire under the boiler, hearthfire on (t0)](tripod-on-t0.jpg)
![Fire under the boiler, hearthfire on (t1, +450 ms)](tripod-on-t1.jpg)
![Cast iron stove, hearthfire on](stove-on.jpg)

## 5. Remastered flame (`FlipbookFlame`) and realistic sparks (`emitFireSparks`, 2026-12-04)

Two problems were identified and fixed in the analysis of the control video with full remastered content (`particles.d` + `materials.json`):

1. **Unrealistic "Bulgarian" GPU sparks made of fire and glass lanterns (`gpuparticles.{h,cpp}`, `pfxbucket.cpp`):**
   - `PfxBucket` trigger `emitFireGpuSparks()` on each layer of the author's remaster lights (`OWN_CAMP_FLAME`, `MID`, `SIDE`, `LICKS`, `OWN_TORCH_FLAME`, street lights,)dubbing `OWN_*_SPARKS`,  `GpuParticles::emitFireSparks` produced heavy metal `Kind::Sparks` (`gravity = -680 см/с²`, `115–285 см/с`, stretching to `7,5×`, `11–27/с`), flying down in straight lanes.
   - Correction: `shouldEmitAutoFireEmbers(name, isOwnContent, hasFlipbook)` skips `particles.d` (`decl.own`) and flipbook copyright effects, and `isFireEmitterName` eliminates `LAMP`/`LANTERN`/`CANDLE`; for the remaining vanilla open fires, `emitFireSparks` only releases calm rising wood charcoal `Kind::Embers` (`+45 см/с²` uplift, `24–68 см/с`, `0,45–0,95 см`, `~2,6/с`).
2. **Improvement of already remastered flipbook flame (`FlameStyle::FlipbookFlame = 4`):**
   -  `hearthfire.h` multi-frame remastered flipbooks of fire (`OWN_CAMP_FLAME*`, `OWN_TORCH_FLAME*`, `OWN_BRAZIER_*`, `OWN_HEARTH_*`, `OWN_LAMP_CANDLE`, `OWN_POT_FIRE_FB`,  `OWN_LAMP_GLOW` and smoke excluding) are classified as `FlipbookFlame` with packaging `flipCols`/`flipRows` in higher `PushPfx::fireStyle` bits (without 20 byte growth push).
   - `evalFlipbookFlameUv()`  `diffuseTex()` adds upward optical advection between `f0`/`f1` frames (removes double-digit 34–56 fps), 3D-turbulent convection with a slope over `scene.worldWind` (dilutes repetitive 64-frame cycle between the layers of the fire and neighboring torches) and strict clamp `[0.015..0.985]` inside the atlas cell without leaking neighboring frames number of (texture readings is the same as before — 2).
   - `evalFlipbookFlameDetail()` works on the `textureEmmisive()` **up to** linear curve `particles.d` `"hdr"` (`from/to/edge`), so the pockets that are cut out by 3D turbulence naturally go into the deep orange-scarlet edge hot ridges come out into a white-gold core (exposure-independently day and night, without greenish haze at the edges).

### Results of the verification (full remaster content, Mac Metal, `NEWWORLD.ZEN`, `22:30`)
- `gothic-taa-test` (`hearthFireMath`): **13 297 / 13 297** check-up; `gothic-gpuparticles-test`: **167 / 167** check-up.
- Honest A/B video with full content (`ДО | ПОСЛЕ` on the `OWN_CAMP_FLAME` fire, `OWN_TORCH_FLAME` wall torch, street lamp and Upper Quarter windows) street lamp completely cleared of "Bulgar" sparks, the flame of the remaster fire and torch became clearer, more contrast and livelier in motion.

![Fire OWN_CAMP_FLAME: the former remaster against FlipbookFlame](honest-camp-ab.jpg)
![Wall torch OWN_TORCH_FLAME: the former remaster against FlipbookFlame](honest-torch-ab.jpg)
![Streetlight: fixing the GPU spark](honest-lamp-sparks-ab.jpg)
