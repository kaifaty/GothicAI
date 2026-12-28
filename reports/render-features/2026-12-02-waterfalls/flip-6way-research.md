# Research Blender Mantaflow FLIP → 6-Way Lighting + Optical Flow Flipbooks for waterfalls Jivat

Date: 2026-12-02<br>
Branch: `feat/waterfall-flip-6way`<br>
Base: [report Stage 1 (v1–v3.1)](README.md), [pipeline (`scripts/content/fire/`)](../../../scripts/content/fire/fire_flipbook.py)

---

## 1. Goal and quantitative reference

After the infusion PR #1987 (waterfalls v3.1) trajectory physics `rayQuery`- collisions with rocks and base volume work cleanly but the shape of individual falling comas, bursts and buroons is still drawn from procedural noise maps (6 144 particles, `WaterfallMist = 2,451 мс` on RTX 3080 in the silk 1440p).

**Goal:** replace the procedural form of the particles with **offline water simulation Blender Mantaflow FLIP** baked in **6-Way Lighting + Optical Flow (Motion Vector) flipbook** according to the standard AAA (*God of War*, *Uncharted*, *UE5 Niagara*):
- **Realistic plastic water:** live torn comas, heavy falling tongues, crown of bursts and boiling buroon from a real 3D FLIP solver with secondary particles `Spray / Foam / Bubbles`.
- **Real 3D volume and self-shading at any angle of the sun and at night:** 6 orthogonal directional lighting maps (`+X, +Y, +Z` and `-X, -Y, -Z`) from Cycles path-tracing through the volume of water including the real counter-light (`-Z` / back-scattering) and the upper-lower contrast of the sky and the lake reflections (`+Y` vs `-Y`).
- **Silky animation without a strobescope:** 2D Optical Flow (`cv2.DISOpticalFlow`) between adjacent frames of the flipbook (`8×8 = 64` frame `256×256` in `2048×2048`).
- **Hurry up GPU:** voluminous 6-way FLIPClusters allow for a reduction in the number of particles `6 144` up to `~2 560–3 072` (Goal `WaterfallMist` in 1440p `< 1,4 мс` instead `2,45 мс` with a more dramatic picture).

---

## 2. How the industry decides and what are the traps

| Trap | How do we decide in Jivat |
|---|---|
| Render 6 of individual light sources per each frame = 6 x render time in Cycles | **2- RGB-multiplex Cycles:** in Passage A, three pure monochrome sources are `R = +X`, `G = +Y`, `B = +Z` on pure white water/foam dispersing material gives 3 direction + Alpha for 1 render; in the B `R = -X`, `G = -Y`, `B = -Z` give 3 directions Normal/Spec mask-by 1 renderer (acceleration x3 on Apple Silicon Metal Cycles). |
| Hard "jump" at the junction of the loop or strobescope with slow playback | Automatic search for the best looping window with cross-face (`fade = 12` frames as `--search` in `fire_atlas.py`) + calculation of cyclic **DIS Optical Flow** (`frame[k] → frame[(k+1)%N]`) in `RG` channels of the third texture. |
| Trimming of the edges of the cell and artifacts of a bilinear filter at the boundary of the tile `8×8` | In each cell, leave a safe `6–8 %` field with a soft edge attenuation to `alpha = 0` and clamping UV strictly inside the `[0.5/256 .. 255.5/256]` cell + generate a mip chain by cell in the (cell DXT5/RGBA8). |
|  `.dds` and `.blend` are prohibited in the git (`scripts/large_files.py`) | Generation and packaging scripts live in git (`scripts/content/water/`), a ready-made DXT5-atlases (6 file `2048×2048` by `~2,7 МБ` for `surge` and `boil`) are set in `JIVAT_CONTENT/materials/own-waterfall/` from an exact fire pattern (`torch_fire_content.py`). |
| Starting a game without `JIVAT_CONTENT` (CI, `island.sh`, clean installation) | Engine lazily looking for 6 atlases in `JIVAT_CONTENT/materials/own-waterfall/`; if there are no or `JIVAT_WATERFALL_FLIPBOOK=0` / `waterfall flipbook off`, the previous procedural path works instantly and without errors v3.1. |

---

## 3. Checking tools and engine architecture

- **Blender:** `Blender 5.2.0 LTS` (`/opt/homebrew/bin/blender`, Metal Cycles + Mantaflow FLIP).
- **Python / OpenCV:** `uv run --offline --with numpy --with pillow --with opencv-python-headless` — `OpenCV 5.1.0`  `DISOpticalFlow_create` is offline.
- **Packaging DXT5:** quick BC3 encoder in `scripts/content/test-material.py` (already used in the `scripts/content/fire/fire_atlas.py`).
- **Engine (`Jivat`):**
  - `Resources::loadContentImage(relPath)` (modeled on `loadDecalTexture` in `resources_textures.cpp`) loads `.dds`/`.png` from `JIVAT_CONTENT/materials/own-waterfall/` to `Tempest::Texture2d` with Mip Maps.
  - Two sets of atlases (3 textures per set, `RGBA8` / `DXT5`, `2048×2048`, `8×8 = 64` cells):
    1. **`wf_surge_{pos,neg,mv}.dds`** — heavy falling comas and ragged jets (`Kind 0` and `Kind 1`).
    2. **`wf_boil_{pos,neg,mv}.dds`** — boiling 3D-burun of the impact bowl and volumetric haze (`Kind 2` and `Kind 3`).
  - In `Renderer::drawWaterfallMist` (`renderer_post.cpp`), we connect 6 textures to `binding = 11..16` (in the absence of `Resources::fallbackBlack()`), and we're going to send 16 bytes push (`uint useFlipbook`, `float mvScale`, `uint gridCols`, `uint gridRows`).
  -  `waterfall_particles.frag`: `useFlipbook != 0` performs **2-phase Optical Flow lookup** + **precise 6-Way lighting-formula** from the sun (with VSM shadow) directional sky (`+Y`), reflection of the lake (`-Y`) and counter SSS (`-Z`), plus GGX-sparks by normal from the `mv.ba`!
  - Control: `[INTERNAL] waterfallFlipbook=1|0`, `JIVAT_WATERFALL_FLIPBOOK=1|0`, test bench team `waterfall flipbook on|off|default`.

---

## 4. Acceptance procedure

1. **Offline acceptance of atlases before integration:** visual check of contact lists (`pos`, `neg`, `alpha`, `optical flow`) and preview videos of looped 64 frames clip `surge` and `boil` (A test of living water physics, clear water physics 6-way relief and lack of a loop seam).
2. **Game-playing 1080p A/B acceptance RTX 3080 (`v3.1 procedural` vs `v4 FLIP 6-Way`):**
   - Xardas Falls (broad plan, close-up, bowl of impact, night `23:00`) + second waterfall `NEWWORLD`.
   - **Two alive 1080p MP4- clip** (`xardas_live.mp4`, `second_live.mp4`) to assess Optical Flow smoothness and mass in motion.
3. **Measurement of GPU in 2560×1440 (`quiet` exclusive, `JIVAT_GPU_PASSES=1`):** check that `WaterfallMist` became **faster** v3.1 (`< 1,5 мс`) at a noticeably more cinematic quality, and in the distance (`> 140 м`) remains `0,000 мс`.
4. **Tests and platform:** `gothic-taa-test` (CPU-mirror 6-way weights Optical Flow UV-Clamp Mac + Linux), `scripts/island.sh` (work without atlases on the fallback), `check.py`, `debt.py`, `engine_layers.py`, `large_files.py`.
