# Hero Head on ICT-FaceKit (100% MIT) + 3 system groom Blender 5.3 Hair Curves

Completely NVIDIA Mark data-free `Concept + Tripo 3.5 -> ICT-FaceKit (MIT) -> Blender 5.3 Hair Curves -> Jivat GRM2` head-mounted pipeline (Option A) brought to a live test in Khorinis (Audio2Face v3.0, 6 emotions, blinking, wet eyes and tooth enamel, tail physics).

## Goal and acceptance criteria

- **Licensed cleanliness:** 0 tops/blendshapes NVIDIA Mark;  ICT-FaceKit (MIT) only, procedural 3D assets in Blender and generative form reference.
- **Similarity to Concept A:** face, nose, jaw, eyebrows, mustache/beard, continuous bristles across the cheeks and characteristic Gothic tail with expansion after a tissue dressing.
- **Speech, facial expressions and teeth:** live speech Audio2Face v3.0 (`lips corr >= 0.90`, `0%` of the lower lip cover), clear eyelid closure (`0.00°` of eye-out-of-the-box) natural wet teeth of clinical proportions (`~8.1 мм` upper central incisors, `5.1 мм` beyond the inner surface of the lips).
- **Hair and Physics in Motion:** absence of punctures of the ears / rubber band, 16 coherent guides on the tail, without "lubricated broom" and covering the rubber band when cornering, sprinting and jumping.

## Pipeline modules (`character-tool/src/character_tool/head/ict/`)

| Module | Purpose |
|---|---|
| `ict_io.py` | Download the basic topology of ICT-FaceKit, 51 ARKit blendscape and semantic masks (`M_Face`, `M_BackHead`, `M_Teeth`, `M_GumsTongue`, `M_EyeLashes`). |
| `ict_fit.py` |  ICT head registration by 3D scan, transfer of Sumner–Popovic deformities strictly to the cohesive skin (`M_Face \| M_BackHead`) without drifting zero space on the teeth / gums / eyelashes; hard-landing mouth-to-mouth. |
| `ict_bake.py` | Burning `skin`, `skin_normal`, `skin_orm`, eye (`eye_orm`) and 3D-controlled PBR oral cards (`teeth`, `teeth_orm`, `tongue`, `tongue_orm` with dentin/enamel gradient and wet roughness `0.045–0.095`). |
| `ict_export.py` |  `head.glb` (24 641 vertex, 7 parts, 51 target) calibration `head.face.json` (`eyes.lid_shade`, ARKit fallback `VISEME`, `speech_face.scale`), DDS packaging and `materials.json`. |
| `groom_shell.py` | Excretion of 3D-shell hairstyle, anatomical zones of the scalp / back of the head and SDF-control of punctures of the head and ears. |
| `hair_curves_groom.py` | 3-system groom in Blender 5.3 Hair Curves (`HeroScalp` + `HeroNape` are static `HeroPonytail` on 7 discs in 3×3 UV = 9 421 dynamic strand with a common stiffness profile and 16 mm fixation at the output of the rubber band) + 3D fabric dressing. |
| `facial_hair.py` | Procedural mustache, beard, continuous bristles across the cheeks and eyebrows in the style of the concept A (binding `SkinAttached` to deformities `FaceRig`). |
| `build_ict_head.py` | Through orchestrator assembly from `ict_fit` to `head.groom` and `head.glb`. |

Also updated is `hair/groom_export.py` (explicit separation of `kind=0` static scalp/back of the head and `kind=1` dynamic tail exports of `per_pt_stiff` and coherent guides,) `hair/groom_render.py` (`--denoise`) and `concept_colours.py`.

## The results of the check in live Khorinis

- **Geometry and grooming (`v42`):** `106 758` strands (`44 200` long in 1.00× width + `4 212` fluff + `58 346` front) `23.3 МБ` GRM2, `0.00%` tails outwards the inner gum radius (`r_max = 7.0 мм < 9.6 мм`).
- **Speech, Emotions and Teeth (`v11`, Default TAAU + RCAS + anti-flicker):**
  - `lips corr = 0.91`, `FaceRig` 31 target (`1.03 мс` median), eye outflow beyond `0.00°`, fixation error `0.00°`.
  - Lower lip cover reduced from `35.6% (-4.5 мм)` to `0.0% (-1.7 мм)`.
  - After editing small disocclusions in `taau_prepare.frag` and soft enamel glare (`ambient_light.frag`, `probe_ambient.frag`), the teeth are clean on 800% magnification - without dark spots, seams and chess.
- **Physics and tail movement (`tail-motion-v2`):**
  - After correction of `k=24 -> k0=16` (`hair_strand.vert`), coriolis formula and `capEffR` (`hair_sim.comp`), OIT hair speed recording in `taa.reactive` (`hair_oit*.frag`) and transition to 16 coherent guides tail retains a solid shape and clarity on sharp turns, sprint and jump.

![Tail and bandage v42](hero_ponytail_v42.jpg)
![Emotions and the closing of the eyelids v11](hero_expressions_v11.jpg)
![Macro wet teeth in speech and grimace v11](hero_teeth_macro_v11.jpg)
![The Physics of the Tail in Motion tail-motion-v2](hero_tail_motion_v2.jpg)

## Artifacts out git

- Game Test Catalog of Content (`.glb`, `.dds`, `head.groom`, Tracks Audio2Face): `~/.local/share/gothic-ai/content-tests/hero-head-ict-tripo35/`
- Working runs and full staff/video checks (`khorinis-full-v42`, `step3-motion-speech-v11`, `tail-motion-v2`): `~/.local/share/gothic-ai/mpfb/work/ict-variant-a-35/`

---

## Update: B (`hero-head-v2`, working set `working-47`, 2026-12-07)

Reassembled a new concept Nameless (** B variant – a harsh canonical image "after the Valley of the Mines"**, ~35–37 years, closer to the backbone of the original head Gothic 2 `HUM_HEAD_V18_C0`): wide-square face, heavy eyebrows, calm squint of gray-blue eyes cold dark blond/olive-ash hair tone without red, short low tail on thin lace and classic beard with mustache + 3-day bristles over jaw.

- ** Tripo 3.5 (`v3.5-20261108`, 4 aligned ortho-species `full` + 4 `bald`):** `130 cr` (`~$1.30`, `full/model.glb` `4.91M` quadrants, `bald/model.glb` `4.94M` triangles).
- **Build:** `build_ict_head.py --instance PC_HERO --slug hero --beard-style full --wrinkle-age 1.15 --head-scale 1.16` on updated `ict_bake.py` (with corrected inversion of the `Y` normal axis from Cycles and Toksvig Specular AA to `skin_orm.png`) and calibrated shaders `skin_brdf.glsl` / `ambient_light.frag`.
- **Metrics:**
  -  `BALD->FULL` `0.45 мм` fit, final face error `0.05 мм`, `jaw_angle_width_err_mm = 0.33 мм`, `eyelid_opening_lr_asym_mm = 0.0 мм`, `eyeball_lr_radius_diff_mm = 0.001 мм`, `lip_normal_exploded_pct = 0.0%`, `skin_orm_lip_y_err_px = 0.7 px`;
  -  `head.groom`: `105 616` strands (`41 824` scalp + `2 376` tail with 16 guides + `3 017` fur + `26 424` mustache/beard/eyebrows + `31 975` bristles `0` discarded, `23.2 МБ`), ramp `[ASH-BROWN]`, tail `tie_z - ear_bot_z = -0.80 см`, penetration into the ears `0.01%`;
  - `head.glb`: `23.61 МБ`, 51 ARKit blendshape, cornea `LidShade`.
- **Exposition and archive:** `hero-head-v2` included in `working-47` (`~/.local/share/gothic-ai/content/`), published in `/Volumes/shared/gothic-ai/play-content/`, backup in `/Volumes/shared/gothic-ai/content-staging-mac/{hero-head-v2,working-47}`, and `/Volumes/shared/gothic-ai/npc-heads-backup/hero-v2-{ict,build}/`.

![ v2 (B) Hero vs. B — 6 foresights and full growth](hero_v2_angles.jpg)

![ v2 Hero’s skin and textures at 09:30, 12:00, 15:30 and 17:00 + macro 1:1](hero_v2_sun.jpg)
