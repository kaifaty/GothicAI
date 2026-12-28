# Automatic night windows around the world (`WindowGlowAuto`) and penumbra-shaded flame breathing VSM

Date: 2026-12-03<br>
Related documents: [`docs/graphics-plan.md`](../../../docs/graphics-plan.md) (line VSM and item 1 "Night and interiors"), [`reports/render-features/2026-11-15-night-interiors/README.md`](../2026-11-15-night-interiors/README.md).

## 1. Purpose and problem

1. **Night windows (`WindowGlowAuto`):** `window_glow.glsl`  `GBufWindowBit` is already working for single homes with handmade ORM masks in `materials.json` (`market-15-nw-city-window-03` and a pair of socks). The rest of **dozens of windows of Khorinis, Upper Quarter, port, paladin ship, monastery and Old Camp** remain black rectangles at night.
2. **The shaking of the penumbra of the flame (`VSM`):**  `docs/graphics-plan.md` marked the remainder – *"the softness of the flame does not tremble with the fire"*: `LightGroup::tick` updates the position, color and radius of flickering lights (`LightSource::update`),  `LightSsbo::sourceSize` (flame radius in cm for PCSS `omniShadow` and `light_vol.frag` surround light core) remained constant.

## 2. Audit of all 24 window textures and other traps

Visual analysis of all textures with `WINDOW`/`FENSTER` in the database Gothic II (`/Users/kaifat/.cache/gothic-ai/base/.../textures/`):

- **Closed wooden shutters crevices (around the center and perimeter of the frame, NOT a luminous tree!):**
  - `NW_CITY_WINDOW_01` (stone wall, shutters `u ∈ [0.38, 0.67]`, `v ∈ [0.20, 0.55]`, central slit `u = 0.525`);
  - `NW_CITY_WINDOW_02`, `NW_CITY_WINDOW_03` (half-timbered, shutters `u ∈ [0.23, 0.75]`, `v ∈ [0.17, 0.63]`, slit `u = 0.485`; if `materials.json` has already given `window.on`, the autolayer does not interfere);
  - `NW_CITY_STONEWALL_WINDOW_01` (one shutter in the stone wall `u ∈ [0.405, 0.58]`, `v ∈ [0.32, 0.61]`, narrow contour of slits around the perimeter).
- **Lead and stained glass the (glass itself glows, the dark lead binding is cut by the brightness of the texel):**
  - `NW_CITY_RICH_WINDOW_01` (Upper quarter: open shutter on the right, stained glass window `u ∈ [0.355, 0.635]`, `v ∈ [0.215, 0.610]`);
  - `OBJ_CITY_WINDOWSTONE_01` (diamond-shaped lead glass for the whole UV), `NW_MONASTERY_WINDOW_09` (matted glass of the monastery with a vertical imposture);
  - `NW_MONASTERY_WINDOW_01`, `_10` (lancet stained glass windows of the monastery - black background and binding are cut off in brightness);
  - `NW_MONASTERY_WINDOW_06`, `_11` (round window and Gothic stained glass rose of the monastery inside `r < 0.39`).
- **Paladin ship cabins (`NW_SHIP_WALLWINDOWS_01`):** 4 windows in the upper lane of the side (`v ∈ [0.19, 0.285]`, step `fract(u * 4.0) ∈ [0.27, 0.72]`), forged grille is retained by the silhouette, watch lamps burn until dawn (`until = 28.75`).
- **Cellars and the Old Camp:** `NW_CITY_FACHWERKBASEMENT_WINDOW_01` (square opening `u ∈ [0.415, 0.525], v ∈ [0.36, 0.475]`), `NW_CITY_WINDOW_SMALL_01` (romboid opening), `NW_CITY_WINDOW_SMALL_02` (romboid boards - light only through the dark slits between the boards,) `OW_OLDCAMP_WINDOW_01..03` and `OCODWATORFENSTER` (dark openings of `maxCh < 0.08` in the central band of the wall).
- **Strict exceptions (audit traps):**
  - `NW_MISC_WINDOW_01`, `NW_MISC_WINDOW_02` — wooden frames with alpha cutout (light out into a real 3D room);
  - `OBJ_CITY_WINDOWOODIN_01` — curtain, not glass;
  - `*INSIDE*` (`OCIDWASTONEINSIDEWINDOWS`, `OW_OLDCAMP_WINDOWINSIDE_01`) — wall-wall;
  - `*WINDFIST*`, `*WINDMILL*`, `*WHIRLWIND*`, `*WINGS*`.

## 3. Architecture and switches

- New `platform`: [`Jivat/common/graphics/windowauto.h`](../../../Jivat/common/graphics/windowauto.h) (`Style` 0.12, `classify`, `autoParams`, switch).
- `WindowGlow::Params::autoStyle` packs into free bits of `16..23` field `Bucket::foliage` (without changing the size of the structures `BucketGpu` / `UboGlobal`).
-  `VF2_WINDOW_AUTO = 0x80` live flag in `SceneDesc::viewFlags2` (`[INTERNAL] windowAuto=1`, `JIVAT_WINDOW_AUTO=0|1`, test bench command `window auto on|off|default`).
-  `windowLight(...)` is released in the first hour comparison (`0,000 мс`);  `windowAutoMask` at night in `shader/materials/window_glow.glsl` gives off the opening/slit/stained glass mask  `main.frag` sets `outOrm.a = 1 - EmissiveOrmCode * share` and `GBufWindowBit` (including `houses.d` homes via `windowHouse`, and `emissiveMeshGlow` in `ambient_light.frag` and `probe_ambient.frag`).
- `LightSource::baseSourceSize` / `currentSourceSize()`  `common/graphics/lightsource.{h,cpp}` + `lightgroup.cpp`: for dynamic flickering lights, `sourceSize` breathes smoothly in the `[0,72× .. 1,38×]` range in synchrony with the flickering energy of the flame, respecting the lights `JIVAT_LIGHT_FREEZE=1`.

## 4. Acceptance procedure

1. **Contracts (`gothic-taa-test`):** check-up 12 styles `WindowAuto::classify` and all exceptions (`NW_MISC_WINDOW_01/02`, `OBJ_CITY_WINDOWOODIN_01`, `*INSIDE*`, `WINDMILL`), `WindowGlow::pack`/`packedAutoStyle`, switch priority and `LightSource::currentSourceSize()` (static unchanged, dynamic fire breathes within range `[0,72..1,38]`).
2. **Live A/B frames in `NEWWORLD.ZEN` (Mac Metal):**
   -  `22:30` night in the Upper Quarter (`NW_CITY_RICH_WINDOW_01`), at the Market/Lower City (`NW_CITY_WINDOW_01/02`), at the harbor on the Paladin Ship (`NW_SHIP_WALLWINDOWS_01`) and at the monastery (`NW_MONASTERY_WINDOW_01/11`): `window auto off` vs `on`.
   -  `12:00` day control: 0 glowing windows (bit match off vs on).
3. **Integration:** `engine-platform-link`, `engine-rpg-link`, `scripts/check.py run`, 4 guard, Ryzen `scripts/island.sh`, Mac `load_rewind`, green CI.

## Results of the audit (2026-12-03)

- **Unit tests and assembly (Mac Metal):** `gothic-taa-test` (`windowAutoAndFlameMath` + TAA/movement) - **13 257/13 257** checks green (all 12 window styles, exceptions, `WindowGlow::pack`/`packedAutoStyle`, switch priority and `LightSource::currentSourceSize()` breathing within `[0,72× .. 1,38×]` with statics unchanged); `engine-platform-link` (25 objects) and `engine-rpg-link` (26 objects).
- **Live A/B frames `NEWWORLD.ZEN` (Mac Metal):**
  - **Upper quarter, `22:30` (`NW_CITY_UPTOWN_PATH_11`):** warm candlelight lights stained glass windows `NW_CITY_RICH_WINDOW_01` with clear dark lead binding, auditory window attic and distant mansion (`43 451` illuminated pixels `max ΔR = +248`), while the adjacent windows on an individual schedule remain dark, and the shutters and half-timbered – without lights.
  - **Daytime monitoring, `12:00`:** windows are completely off (natural dark glass during the day, early exit to the windows `windowLight`).
  - **Khorinis Market, `22:30`:**  `materials.json` (`market-15-nw-city-window-03` and cap) remain prioritized and do not break when `window auto off`.

![Upper Quarter at Night 22:30 — WindowGlowAuto is off](uptown-night-off.jpg)

![Upper quarter at night 22:30 — WindowGlowAuto included: warm candlelight stained glass and attic](uptown-night-on.jpg)

![ 12:00 day control – windows are completely off during the day](uptown-day-control.jpg)
