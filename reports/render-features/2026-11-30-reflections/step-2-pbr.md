#  2 step: environmental reflections for PBR surfaces (metal, armor, glass, wet stone)

2026-11-30. Continuation of [`README.md`](README.md) after taking the 1 (4-pass RT-reflection water, PR #1912).

## 1. The problem is `main`

Now in `probe_ambient.frag:259–270` all PBR-materials arts (`ownMaterial`) are reflected only from the environment `skyViewLut` and `probe 0` (The sky is)multiplied by `skyVisibilitySum`:

1. **Indoors and under roofs (`skyVisibilitySum ≈ 0`):** in metal (`metallic = 0.5–0.85`), the diffuse part of `(1 − metallic)` is small, and the speculator is reset - blades, shields, chest hulls and brass in houses / under canopies fall into a black silhouette.
2. **Outside (`skyVisibilitySum = 1`):** metal, window and lamp glass (`roughness = 0.22–0.68`) reflect only a flat blue sky, even when looking at walls, counters, earth or torches.
3. **Rough tree invariant ([`2026-10-21-rough-specular`](../../engine/2026-10-21-rough-specular/README.md)):**  `roughness ≥ 0.8, metallic = 0` weight `materialSpecularWeight(roughness, metallic) = 0.0` - such surfaces should not be changed by the weight of the 0,0 %.

## 2. Architecture (2a 2b without double addition)

Use two roughness levels with smooth `surfaceReflWeight(roughness, metallic) = 1.0 - smoothstep(0.30, 0.45, roughness)` (transmission threshold UE5 Lumen Reflections; `0`  `hair`, `eye`, `foliage`, `crown`, `water`, originals and `materialSpecularWeight <= 0`):

- **2a - directional L2 harmonics GI samples in `probe_ambient.frag` (0 rays, 0 additional texture readings):**
  - In `addProbe()` 7, L2 SH Texels are read once per sample and calculated simultaneously  `pixelNorm` (diffuse light) and `reflect(-view, pixelNorm)` (directed speculator `reflSum`), and `crownThrough` – and on `throughDir`.
  - Indoors (`skyVis → 0`) and matted/surfed metal (`roughness ≥ 0.45` - buckles, rivets, blades, wrought iron) metal immediately reflects warm walls, torches and surroundings from samples without 1-spp spot fine-tuning; outside, when looking down, the ground/buildings are reflected instead of the blue sky.
  -  `VF_PROBE_SPECULAR = 0x4000` flag (turns off in `reflections sky` mode for clean A/B"control").

- **2b-before-TAA 3-passing tiles `SurfaceRefl` (`SSR → RT` / `RT`before `drawGWater`):**
  - Starts immediately after `stashSceneAux` (when `sceneOpaque`/`sceneDepth` is already saved  `gbufDiffuse`, `gbufNormal`, `gbufOrm`, `gbufMotion`, `zbuffer` have not yet been cleared by water passage).
  - It is controlled by the `VF_SURFACE_REFL = 0x8000` flag (the single `prepSurfaceRefl` boolean in `prepareFrame`, so that `probe_ambient.frag` always multiplies its speculator by exactly `1 - surfaceReflWeight`,  `surface_reflection_apply.frag` adds exactly `surfaceReflWeight` → strict energy save `1.0`, zero double-addition).
  - **Tail cutoff 8×8 (`surface_reflection.mesh`):** emits a quad only on tiles where there is `ownMaterial` with `materialSpecularWeight * surfaceReflWeight > 0.005` (`roughness < 0.45`: glass, wet stone, polished metal, puddles/buckets; in the forest/stage without smooth PBR, 0 fragments are executed).
  - **General helper RT-lighting hits (`shader/lighting/rt/rt_reflection.glsl`):** removed from `water_reflection.frag` without duplication; it is used by both water and PBR surfaces.
  - ** 1 (`surface_reflection_trace.frag` → `waterRefl.raw`, reused before water passage!):** 1 /px, GGX VNDF with tail truncation (`u1 *= 0.70`)  16 phase Halton + R2 sequence;  `roughness < 0.10` - accurate mirror beam;  `geomN` normal restoring to 4 neighbors `zbuffer`, `origin` shift over `geomN` and soft lift sliding normal-mapped rays to geometric reflection (`minRg = 0.22`) against self-intersection of walls and backface breakdown; trace with a `CM_Opaque | CM_Transparent | CM_Water` mask (infections in the water are walking along the flat normal of the water mirror through the Fresnel of the sky and the water column); the beam cone scales from the roughness of `0.5 * r * r` to the auto-mip texture at the point of hitting; soft-limit firefly (`24.0`); writer `vec4(radiancePostExp, rayT_cm)`.
  - **Passage 2 (`surface_reflection_taa.frag` → `surfaceRefl.history[cur]`):**  `gbufMotion` re-projection (dynamic objects) and virtual `start + viewDir * rayT` reflection point (smooth surfaces), with normal-and-deep-weighted 3×3 YCoCg clipping and `textureGather` border protection (`a >= 0.5`). Up to `maxWeight = 16` at rest and `7` in motion.
  - ** 3 (`surface_reflection_apply.frag` → additively `sceneLinear`):** 13-selective double-sided filter with radius from roughness (0 blur at `roughness ≤ 0.08`, smooth input `smoothstep(0.08, 0.28, rough0)` with overlapping threshold VNDF `0.10`,  `pow(ndot, 48)` weight, depth and roughness, missing non-reflective `a < 0.5`) pixels + multiplication by `materialEnvBrdf * materialSpecularWeight * ao * surfaceReflWeight`.

## 3. Modes and reception

- `reflections sky` — old Way ( `skyViewLut`, `VF_PROBE_SPECULAR = 0`, `VF_SURFACE_REFL = 0`) only – control "was".
- `reflections ssr` — step 2a (`VF_PROBE_SPECULAR = 1`, `VF_SURFACE_REFL = 0`) - contribution control L2 GI-samples without surface traceability.
- `reflections rt` (silence RTX Vulkan) / `reflections hybrid` - full 2a 2b.
- **Acceptance scenes (RTX 3080, 1920×1080):** gun barrel (`NW_CITY_WEAPON_BARREL_01`), shield (`NW_CITY_DECO_SHIELD_01`), lamp (`NW_CITY_OILLAMP_01`), window (`NW_CITY_WINDOW_WOOD_OUT_01`), counter with iron (`NW_CITY_COUNTER_01`), interior with metal/wareware at night, control of a pile of wooden boxes (`NW_HARBOUR_CRATEPILE_01` — 0,0 % of changes).
- **Budget GPU (RTX 3080, 2560×1440, `scripts/perf.sh market interior harbour`):** ≤ `1,5 мс` in scenes with PBR metal and ≈ `0,0 мс` without it.

## 4. Measurement and verification (2026-11-30)

### Measurement of price (RTX 3080, 2560×1440, `scripts/perf.sh market`, ABBA)

| Variant | FPS (ABBA mean) | Frame mean ms | GPU p50 ms (r1 / r2 / mean) | SM MHz (mean) |
|---|---:|---:|---:|---:|
| `JIVAT_REFLECTIONS=sky` (legacy) | `159.6` | `6.268` | `4.855 / 4.930 / 4.893` | `1742.0` |
| **`JIVAT_REFLECTIONS=rt` (2a + 2b)** | **`160.6`** | **`6.227`** | **`4.896 / 4.940 / 4.918`** | **`1745.0`** |
| **Difference (`rt − sky`)** | `+1.0` | `-0.041` | **`+0.025 мс` (+0,5 %, noiselessly)** | `+3.0` |

### Visual inspection observations (`pbr-shots.bench`, RTX 3080 1920×1080)
- **Circle 1 (threshold `0.58..0.72`):** on a thin 3-pixel buckle of the hero's belt in the hut at night (`own-hero-buckle`, `roughness = 0.50–0.65`) 1-spp VNDF- the rays gave spots from the contrasting doorway while L2 GI samples (`2a`) on the same surfaces gave a smooth metallic shine without noise.
- **Circle 2 (threshold UE5 Lumen `0.30..0.45`):** the spots are gone; indoors at night (`skyVis = 0`) metal buckle and belt rivets no longer fall into the black silhouette, but catch simultaneously the light from the door and the warm glow of the torch; in the street during the day, black rivets are removed in the shade; the roughwood (`pbr-wood-ctrl`) remains unchanged (`materialSpecularWeight = 0`).
- ** 3 Circle (stress test on heavy armor paladin `ITAR_PAL_H` and mirror wall with map of normals `r = 0.06`):** three shader bugs were identified and corrected - (1) self-intersection of steep normal-mapped rays with a wall (removed by restoration `geomN` from `zbuffer`, shifting `origin` over `geomN` and rising `refl` at `dot(refl, geomN) < 0.22`), (2) span PBR-Ray through the sea into the void due to absence `CM_Water` in mask (fixed with `cullMask` and Fresnel-shading `hit.water`), (3) mixing `sharpSky` in `2a` with `refl.y < 0` and "the dead zone" `r ∈ [0.08, 0.16]` between the mirror and the bilateral filter. After fixings, paladin armor during the day, in the harbor and in a dark hut with torches are clean at 1:1 (both with a flat and relief map of the normals).
- **Tests:** `gothic-taa-test` (`12 703` inspections, including `surfaceReflWeight` on `0.30..0.45`), `scripts/island.sh` on Ryzen.
