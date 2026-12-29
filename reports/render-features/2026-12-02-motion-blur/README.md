# Chamber and object Motion Blur (1 step of graphics plan)

**Date:** 2026-12-02
**Layer:** `platform` (`Jivat/common/graphics/`, `Jivat/shader/motionblur/`, `Jivat/common/testbench_camera.cpp`)
**Status:** implemented and verified (1 Circle → 2 Circle accepted)

## 1. Goal

Closing the last post-processing "gap" in [`docs/graphics-plan.md`](../../../docs/graphics-plan.md): add a physically plausible **chamber-and-object motion-lubrication (Motion Blur)** in linear HDR after TAA/TAAU/DoF and up to Bloom/AgX, without spoiling TAA history, without blurring still footage and giving artifacts on camera stickers and foreground silhouettes.

## 2. The standard with numbers and solutions of the industry

- **McGuire et al. 2012** (*A Reconstruction Filter for Plausible Motion Blur*, I3D 2012)  **Guertin et al. 2014** (*A Fast and Stable Feature-Aware Motion Blur Filter*, HPG 2014) and **UE5 Motion Blur**:
  - **Gate angle (shutter angle):** `180°` — movie and AAA game standard (half the `shutterScale = 0.5` frame interval, i.e. `8.33 мс` exposure at the time of the game 60 FPS).
  - **Independence from FPS:** scaling the vector to `fpsScale = clamp(TargetDt / dt, 0.25, 2.0)` at `TargetDt = 1/60 s` so that the 120 FPS lubrication does not disappear by half A drawdown to 20–30 FPS did not turn the screen into porridge.
  - **Maximum half radius of lubrication (`maxRadiusPx`):** `20 px` with 1080p (full plume to `40 px`, ~3.7% screen-height; in UE5 by default to 5%), scales linearly with output height `clamp(round(20 * H / 1080), 12, 40)` (`13 px` in 720p, `20 px` in 1080p, `27 px` in 1440p, `40 px` in 4K).
  - **Pipeline reconstruction by tiles (Tile-Max + Neighbor-Max + Depth-Aware Gather):**
    1. **Velocity (`RG16F`, permit G-buffer):** combines the chamber vector of `reproject` (`Taa::motionCamera`) and the proper residual vector of `gbufMotion` (`mv = mv_cam + mv_obj`) objects in a single screen space. Both terms are scaled **single** `shutterScale` (Galilean invariance: the 3 hero, accompanied by a camera, has `mv_cam + mv_obj ≈ 0` and remains perfectly sharp while the world around him is lubricated). The vector is translated into half radius in output pixels (`halfVel = 0.5 * shutterScale * mv * outSize`) and is limited by length `maxRadiusPx`.
    2. **Separable Tile-Max (`RG16F`, two cheap 1D passes H → V):** the same `motion_blur_tile_max.frag` shader finds the maximum length vector in each tile `K×K` (`K = clamp(round(20 * velH / 1080), 12, 32)`). Because `argmax ||v||²` is associative and separabelene, H+V gives a mathematically accurate 2D maximum at high ALU load and linear cache access.
    3. **Neighbor-Max (`RG16F`, `3×3` net-tile):** `motion_blur_neighbor_max.frag` extends the maximum to neighboring tiles so that fast foreground objects (sword, hammer, running NPC) smoothly lubricate beyond the boundary of their tiles on top of a static background.
    4. **Depth-Aware Dual-Axis Gather (`R11G11B10UF`, full-length):**
       - **Quick early exit (`maxSpeed < 0.5 px`):** 1 sample `neighborMax` + `rcas(hdrInput, px, rcasSharpness)`. In static images, the picture is bitwise identical to `motionblur off`.
       - **Two-seed sample Guertin 2014 (`12` symmetrical samples + center = `13` samples from the sample Interleaved Gradient Noise):** odd pairs follow the dominant `v_max` (transfer of the fast foreground to the background), even pairs follow their own `v_center` (corrects block tiles artifacts when the camera and object are oncoming motion).
       - **Soft depth comparison (`softZ = max(z_center * 0.08, 12.0)` cm) + weight `cone`/`cylinder`:** the background behind the fixed object (`f == 0`, `speed_X < 0.5`) gets the weight strictly `0`, so the background never flows on the sharp silhouette of the hero or column.

## 3. Traps and solutions for Jivat

| Trap | Decision in Jivat |
|---|---|
| The spoiling of history TAA/TAAU | The pass is **strictly** `drawTaa`/`drawTaau`/`drawTemporalUpscale` (and after `drawDof`), **up to** `drawBloom` and `drawTonemapping*`.  `taa.history` buffer remains intact. |
| Lubrication on 1 frame when teleporting / changing camera in dialogue | At `!camHistory.continuous` ( `Camera::cuts()`, `Taa::isCameraJump`, first frame) `motionBlur.activeThisFrame = false` — 0.000 ms GPU and 0 lubrication. |
| Different permissions for TAAU / MetalFX | `zbuffer`, `gbufMotion`  `velocity` live in internal resolution, `hdrInput` and `output` live in output resolution (`outSize`). Velocity the half-radius is stored in **output-pixel**, and `gather` maps `uv` into the `zbuffer`/`velocity` grid in a similar way `dof_composite.frag`. |
| Different scaling of `mv_cam` and `mv_obj` | Inadmissible in RPG from 3 person: violates `mv_cam + mv_obj = 0` compensation on hero's body. A single `shutterScale` is used for the amount of `mv_cam + mv_obj`. |
| Ring (ringing) from RCAS over the lubricant | V `fused`-ways (`drawTonemappingTaa`) when active Motion Blur and switched off DoF Sharpening RCAS is transferred to `motion_blur_gather.frag` and smoothly  `1 - smoothstep(0.35, 1.5, speed)` is extinguished – fixed areas retain full clarity RCAS, lubricated plumes without ringing. |
| Sticking of HDR fireflies with lubrication |  NaN/Inf protection and soft HDR (`32.0`) restriction in `gather` samples preserves juicy torch plumes for Bloom/AgX without point beads. |
| Hot file budget `renderer.cpp` | `renderer.cpp`  2 443 is now the line at the ceiling 2 500 (`scripts/debt.toml`). All the logic of settings, preparation and 4 passes is carried out in `motionblur.h` and `renderer_post.cpp`. |

## 4. Control and switches

- INI: `[INTERNAL] motionBlur=1` (`0`/`off` — off, `1`/`on` - on with standard `1.0` force, or fractional force `0.1..2.0`).
- Environment variable: `JIVAT_MOTION_BLUR=0|1|off|on|<strength>` (overlapping INI).
- Test test bench team: `motionblur off|on|default [strength]`.
- When switched off `0.000 мс` GPU and `0 Б` VRAM (all 4 the textures are created lazily through `usesAttachment`).

## 5. Acceptance criteria

1. **Modular tests (`gothic-taa-test`):** flag parsing, calculation of `shutterScale` on 15/30/60/120/240 FPS, `maxRadiusPx` and `tileSizePx` for 720p/1080p/1440p/4K, tile grid, CPU-mirror of `softDepthCompare`/`cone`/`cylinder` (scales checking zero background leakage to a sharp foreground and non-zero overlap of a fast foreground to a static background).
2. **Visual A/B check in Khorinis (frame pairs and 2× crops):**
   - Quick camera turn in the market / port (`motionblur off` vs `on`): smooth directional lubrication environment and HDR-glare without halos on the silhouette of the hero and pillars.
   - Setting camera + moving NPC /Smith Harad (`off` vs `on`): lubrication of moving body/hand/tool with perfectly sharp background.
   - Still camera + static scene (`off` vs `on`): early output yields zero loss of field (`mean_abs_diff ≈ 0`).
   - Shoot immediately after teleport/camera cut: zero lubrication on gluing.
3. **Platform and regression checks:**
   - `scripts/island.sh`  Ryzen: Exit `0`, `forbidden_paths: []`.
   - `SCENARIO=load_rewind`: `PASS`.
   - `scripts/debt.py check --base origin/main`, `scripts/engine_layers.py check --base origin/main`, CI `tests` green.

## 6. Journal of Visual Inspection (Khorinis, 2560×1440 TAAU, Mac M1 Pro)

Artifacts out git: `.bench-out/motion-blur-check/review/` (Circle 1) and `.bench-out/motion-blur-check/review_r2/` (Circle 2).

### Circle 1 (examination of 2× crops)
- **Success:** beat `0.0000` on `cut.png` gluing, full Galilean invariance on `run_follow` (the running hero in the center is completely sharp, the world around is blurred), pure object lubrication in `fight_obj` (sky / trees / hero black in diff, only the attack of the bandit and the blade are lubricated).
- **Defects found:**
  1. On sharp silhouettes of depth in `run_follow_crop2x.jpg` (`x = 1105`, `dx = 8.71`) with simultaneous movement of the foreground and background  `min(f, b)` multiplier on the `both` member gave a 6× weight jump and a hard step on the edge of the stone arch and buildings.
  2.  2× TAAU (`1280×720 → 2560×1440`) tile size (`13 × 2 = 26 px`) was on 1 px less than `maxRadiusPx = 27 px`, and the tile reading went without jitter Guertin 2014;  `R11G11B10UF` output gave a weak rounding error on statics.

### Circle 2 (adopted)
- **Editing:** returned formula McGuire 2012 Eq. 4 (`both = cylinder(d, spdS) * cylinder(d, spdC) * 2.0`, while saving `cylinder = 0` for fixed `< 0.5 px`), `tileSizePx(velH, outH)` guarantees `tilePx * scale > maxRadiusPx(outH)`, added 2D IGN jitter tai (Guertin 2014 Sec. 4.3), increased samples to `TAP_PAIRS = 8` (`17` samples) with smart dual-axis (`length(vMax - vCenter) > 1.5`), output buffer translated into `RGBA16F`.
- **Circle Metrics 2 (`review_r2/`):**
  - `static.png` (2560×1440 PNG): `mean_abs = 0.0786 / 255` (NPC light breathing on the market, still architecture is identical).
  - `cut.png` (2560×1440 PNG): `mean_abs = 0.00021`, `p99 = 0.0000` (zero-grease on camera gluing).
  - `pan_day` (`cam fly` day market, f017): `mean_abs = 6.47`, `p99 = 35.0` - smooth film grease without steps, tiles and halos RCAS.
  - `pan_night` (`cam fly` night market with torches, f016): `mean_abs = 4.26`, `p99 = 25.0`, `max = 197.0` - clean linear HDR plumes torch Bloom/AgX.
  - `run_follow` (hero's run f031): `mean_abs = 8.36`, `p99 = 38.0` - all the steps of the Circle 1 in `run_follow_crop2x.jpg` disappeared completely, the running hero remains perfectly sharp.
  - `fight_obj` (close-up still camera combat, f023): `mean_abs = 2.85`, `p99 = 17.0` - sky, trees and standing hero intact, only attacking bandits and sword blades smeared.
- **Modular tests:** `gothic-taa-test` — **12 886 / 12 886** check-up (`motionBlurMath`).
