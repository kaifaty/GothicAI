# Automatic head similarity verifier NPC (issue #2071)

## Diego's assemblage problem and lessons (v1–v10)

Diego head assembly (`PC_THIEFOW` / `PC_THIEF_NW` / `PC_THIEF_DI`, PR #2079) gone 10 manual iterations because one averaged geometric metric (`Chamfer mm`) doesn't capture visual and anatomical regressions:

| Iteration of Diego | The real defect | What should be caught automatically |
|---|---|---|
| v1–v5 | Facial type shift/skin discoloration | `ArcFace` identity cosine + `CIELAB ΔE` zone `skin` |
| v7 | "Exploded" Cycles normals on closed lips (`14,9% > 0,5`), shift of `skin_orm.png` (`y=251` vs `289`), washing out of nasolabial folds moustache-point | Sanitizer `skin_normal.png` / `skin_orm.png` + check the groom in the forbidden area of the cheeks + `DINOv2` `nasolabial` / `lips` |
| v8 | Shift of the pupils to the nose, asymmetry of the eye slit, red "crust" of the eyelashes | `eye_lines.fit_iris` + 3D/2D `IrisX/Y`, slit-symmetry, `DINOv2` `eyes` |
| v9 | Single protruding top of right upper eyelid (`glb_vi=1544`), narrow skull (`parietal 14,78 см`), lower jaw failure (`−16,4 мм`), tail knot in the middle of the nape (`z=+3,11 см`) | 3D-laplasian of the edge of the century + 3D `parietal`/`jaw` ratio + `tie_z` relative `ear_bot_z` |

## References and selected models

According to `AGENTS.md` and `docs/compute.md`, all neural networks are connected to the network models run on `dev-ubuntu` (RTX 3090, 24 GB; free ~7–21 GB VRAM) in a separate HTTP microservice **`likeness-service`** ( `gothic-likeness`, port `47836`, `CPUAffinity=2-11`, installation via `scripts/deploy-gpu.sh likeness`). On MacBook it's only thin CLI- Client `verify_likeness.py`, 3D-geometry and texture/groom sanitizer on CPU.

| Layer | Model/module | Where do we count | VRAM | What measures |
|---|---|---|---|---|
| 1. Face Identity + 106-pt Landmarks | `InsightFace buffalo_l` (`det_10g` + `w600k_r50` ArcFace + `2d106det`, ONNX Runtime CUDA) | `dev-ubuntu` | ~300 MB | Cosine proximity of identity (`512d`, WebFace600K), 106 point contours of eyes/lip/nose/jaw, IPD alignment |
| 2. Semantic Face Parsing + Colour | `jonathandinu/face-parsing` (SegFormer CelebAMask-HQ, 19 class, `fp16`) | `dev-ubuntu` | ~350 MB | Per-part IoU (`hair`, `eyes`, `brows`, `lips`, `nose`, `skin`), translucent forehead, parasitic cheek hair, CIELAB ΔE by zone |
| 3. Local relief and details | `facebook/dinov2-small` (`fp16`, `448×448` → patch-token `32×32`) | `dev-ubuntu` | ~150 MB | Local patch cosine by zone (`eyes`, `nasolabial`, `lips_mustache`, `forehead_hairline`, `global`) |
| 4. 3D-geometry, textures, groam | `ict_verify_geom.py` + reuse of `eye_lines.fit_iris` and proportions `skull_check` / `head_measures` | Mac / CPU | 0 | `parietal`/`bizygomatic`/`jaw` 3D, surge of the tops of the eyelids 0-penetration eye `IrisX/Y`, `skin_normal`/`skin_orm` sanitizer, `tie_z`, parasitic strands |
| 5. Grounded VLM-report | `verify_likeness.py` (`likeness_report.json`, `likeness_report.md`, `likeness_audit_sheet.jpg`) | Mac / CPU | 0 | Table `PASS / WARN / FAIL` + visual overlay sheet (concept / 50-50 / render / face-parsing / 3 enlarged zones) |

Total measured video memory budget of the service on `dev-ubuntu`: **`1 234 МиБ` (`1,20 ГиБ` VRAM)**, time of inferencing of a pair of images — **`162–360 мс`**.

## Two gates of verification

1. **`--stage pre-game`** (immediately after `build_ict_head.py`, without starting the game, ~2–3 s):
   - 3D-geometry `ict_fitted.npz` / `head_rest_skin.npz`;
   - sanitizer `bake/skin_normal.png`, `bake/skin_orm.png`, `bake/eye.png`;
   - sanitizer `groom/master_guides.npz`, `groom/hair_groom.npz` and `groom/beard_groom.npz` (tail knot `tie_z`, collisions with the ears, parasitic strands in the nasolabial zone);
   - optional: 2D comparison via `GOTHIC_LIKENESS_URL` only if explicitly transmitted by `--render <портрет готовой головы>` (the `fit_verify.jpg` diagnostic collage is not automatically sent).
2. **`--stage in-game`** (after `scripts/bench.sh`, ~3–5 s):
   - neural network score of `concept_front.png` vs. game frame (`front`, optionally `3/4`, `profile`, `back`, `dusk`, `angry`);
   - 2D-geometry of the eyes through `eye_lines.fit_iris` over 106 points (disclosure, `IrisX/Y`, symmetry L/R, iris color);
   - the total `likeness_report.json`, `likeness_report.md` and `likeness_audit_sheet.jpg`.

## Acceptance criteria

- [x] `likeness-service/` the test is based on `laughter-service/` (contract tests without any GPU, `deploy/`, `scripts/deploy-gpu.sh likeness`, `scripts/check.py`).
- [x]  `gothic-likeness` service deployed on `dev-ubuntu`, `/health` responds, `nvidia-smi` and latency measurement recorded in the report and `docs/compute.md`.
- [x] CLI `verify_likeness.py` it operates in `--stage pre-game`, `--stage in-game` and `--stage both` modes, reuses `eye_lines.fit_iris` and the proportions of `skull_check` from the `character-tool/src/character_tool/head/`.
- [x] Calibration was carried out on **Hero**, **xardas** and **Diego v10**; diego's historical regression (**v6/v7/v8/v9**) and cross-character negatives are confidently getting `FAIL`.
- [x] Targeted analysis and dotting of Diego according to the testimony of the verifier (v10 → v11 → v11b).

## Measurement and calibration results

### 1. Deploying `gothic-likeness` to `dev-ubuntu`

- Unit `gothic-likeness.service` (systemd user, `CPUAffinity=2-11`, port `47836`, DEPLAY via `scripts/deploy-gpu.sh likeness`) raised and responds to `200 OK`  `GET /health`.
- The ONNX Runtime (`CUDAExecutionProvider`) Pipeline uses `InsightFace buffalo_l` (`det_10g.onnx`, `w600k_r50.onnx`, `2d106det.onnx`) directly without compiling the Cython wrapper; parsing (`jonathandinu/face-parsing`, explicit `SegformerImageProcessor`) and patch features (`facebook/dinov2-small`,  `32×32` grid after masking `mask_head_foreground()` background into studio grey `(96, 96, 96)`) work in `fp16` on CUDA.
- **Actual consumption of VRAM (`nvidia-smi` per RTX 3090):** **`1 234 МиБ` (`1,20 ГиБ`)** totally on all 5 models.
- ** `POST /compare` Latency with MacBook over Tailscale (including overlay rendering):** **`162–203 мс`** on standard frames (`1600×1200`), **`~360 мс`** on Retina frames (`2560×1920`).

### 2. Calibration on Hero, Xardas, Diego (v6–v10) and negatives

| Case | Mode | Verdict | `ArcFace` | `DINOv2 CLS` | `DINO eyes/nl/lips/hair` | `Parsing hair/eyes/lips` | `Skin chroma ΔE` | `Iris X / L-R` | What the verifier caught |
|---|---|---|---:|---:|---|---|---:|---|---|
| **Diego v10** (`PC_THIEFOW`) | `both` | **WARN** (`0 FAIL`) | `0.448` | `0.755` | `0.928 / 0.899 / 0.878 / 0.859` | `0.603 / 0.757 / 0.440` | `5.33` | `0.007 / 0.001` | `13/13` pre-game `PASS`;  2 soft `WARN` (`identity_cosine`, `parsing_lips_iou` under a thick mustache) |
| **Xardas v4** (`NONE_100_XARDAS`, `--eye-style pale`) | `both` | **FAIL** (pre-game) | **`0.679`** | `0.758` | `0.895 / 0.867 / 0.884 / 0.608` | `0.143* / 0.541 / 0.672` | **`0.92`** | `0.006 / 0.059` | Neurometrics of identity/color/eye are excellent; pre-game caught real tech debt build to v8: shift `skin_orm_lip_y_err_px=39.2` and narrow skull `13.94 см` |
| **Hero v29** (`PC_HERO`, shadow-frame `01-sun-front`) | `both` | **FAIL** (pre-game + light) | `0.228†` | **`0.815`** | `0.872 / 0.888 / 0.915 / 0.716` | `0.219 / 0.421 / 0.856` | `19.5†` | `0.025 / 0.038` | `DINOv2` and 106-pt geometry (`NME=0.069`) green; pre-game caught up-v8 bug `skin_orm_lip_y_err_px=39.2`; strong shadow (`dL=-37`) dropped `ArcFace` and color |
| Diego **v9** (historical) | `in-game` | **WARN** (pre-game `FAIL`) | `0.469` | `0.750` | `0.933 / 0.893 / 0.867 / 0.851` | `0.510 / 0.804 / 0.376` | `5.51` | `0.014 / 0.014` | Drawdown `parsing_hair_iou` (`−0.093` to v10);  pre-game guaranteed `FAIL` by `parietal=14.78 см`, `jaw_err=16.4 мм`, `tie_z=+3.5 см` |
| Diego **v8** (historical) | `in-game` | **FAIL** | `0.495` | `0.705` | `0.924 / 0.904 / 0.890 / 0.841` | `0.519 / 0.758 / 0.423` | `5.32` | **`0.070 / 0.074`** | `FAIL` pupil shifting and asymmetry (`eye_iris_x_shift`, `eye_iris_lr_asym`) |
| Diego **v7** (historical) | `in-game` | **FAIL** | `0.484` | `0.719` | `0.919 / 0.885 / 0.861 / 0.848` | `0.519 / 0.768 / 0.418` | `5.07` | **`0.054 / 0.005`** | `FAIL` pupil-wise (`0.054`);  pre-game also has `FAIL` over `lip_normal_exploded_pct=14.9%` and `skin_orm_lip_y_err_px=38` |
| Diego **v6** (historical) | `in-game` | **FAIL** | `0.453` | `0.800` | `0.911 / 0.860 / 0.856 / 0.862` | `0.570 / 0.782 / 0.571` | `4.60` | **`0.070 / 0.035`** | `FAIL` pupil-wise (`0.070`) |
| Negative: **Diego vs Hero** | `in-game` | **FAIL** | **`0.062`** | **`0.682`** | `0.844 / 0.837 / 0.860 / 0.713` | **`0.267`** `/ 0.426 / 0.693` | **`19.80`** | `0.026 / 0.038` | 5 independent `FAIL`: `ArcFace`, `DINOv2 CLS`, `DINO eyes`, `hair IoU`, `skin chroma ΔE` |
| Negative: **Diego vs Xardas** | `in-game` | **FAIL** | **`0.187`** | **`0.675`** | `0.862 / 0.794 / 0.802 / 0.578` | **`0.121`** `/ 0.593 / 0.749` | `8.79` | `0.046 / 0.059` | 8 independent `FAIL`: `ArcFace`, `DINOv2 CLS/nl/lips`, `hair IoU`, `hair ΔE=56.0`, `iris sRGB=138.6` |

*\* Comments on calibration:*
- `SegFormer` (CelebAMask-HQ) lowers `parsing_hair_iou` on gray strands over a dark background (Xardas) and lowers `parsing_lips_iou` when the upper lip is covered with thick mustaches – for `--beard-style mustache|full|beard`, the `parsing_lips_iou` threshold is automatically adapted (`>= 0.35`, `FAIL < 0.22`), and the control of the mustache and lips is based on the `dinov2_lips_mustache`.
- `†` In test frames for `in-game` verification, it is important to disable the engine debugging overlay (`overlay off` in the `.bench` scenario) and shoot when direct sunlight (`set time 12 0`): A yellow `gaze` ray over the lower lip or a strong shadow on the face noticeably distorts `SegFormer` and `ArcFace`.
- For pale-eyed necromancers (`--eye-style pale`), `eye_pupil_center_lum` dark pupil check is skipped.

### 3. Targeted Dotting Diego on Verifier Evidence (v10 → v11 → v11b)

On the `PARSING DIFF` card and Diego v10 metrics, spot corrections were made to `groom_shell.py` (the edge of the forehead `front_forehead 0.0068 → 0.0052`,  `front_temple 0.0072 → 0.0076` temple strengthening) and `hair_curves_groom.py` (more voluminous whiskey/tip `side_loft 0.0074 → 0.0090`, more compact and clean inclined tail).

The first sample (**v11**) also raised the lower bound of `pad_z` 's mustache in `facial_hair.py` (`0.0005 → 0.0012`):  **I caught regression instantly** (`dinov2_lips_mustache` dropped from `0.8785` to `0.8435 WARN`, `parsing_lips_iou` from `0.440` to `0.378`), and on the `LIPS / MUSTACHE` increase of the audit sheet, a light stripe of skin under the moustache was visible. After the `facial_hair.py` (**v11b**) rollback, `groom_shell.py` + `hair_curves_groom.py` edits yielded net gains without regression:

| Metric | Diego v10 | Diego v11 (rejected by verifier) | Diego v11b (net win, `overlay off`) |
|---|---:|---:|---:|
| Pre-game (13 check-up) | `13/13 PASS` | `13/13 PASS` | **`13/13 PASS`** |
| `identity_cosine` (`ArcFace`) | `0.4482` | `0.4477` | **`0.4514`** |
| `dinov2_global_cls` | `0.7547` | `0.7367 (WARN)` | **`0.8445 (+0.090)`** |
| `dinov2_forehead_hairline` | `0.8591` | `0.8761` | **`0.8870 (+0.028)`** |
| `dinov2_lips_mustache` | `0.8785` | `0.8435 (WARN — регрессия!)` | **`0.8782 (PASS)`** |
| `parsing_hair_iou` | `0.6025` | `0.6188` | **`0.6701 (+0.068)`** |
| `parsing_eyes_iou` | `0.7566` | `0.7639` | **`0.7843 (+0.028)`** |
| `color_skin_chroma_de` | `5.33` | `5.45` | **`2.95`** |
| `color_hair_delta_e` | `10.47` | `10.09` | **`1.40`** |
| Final verdict | `WARN (0 FAIL)` | `WARN (регрессия усов)` | **`WARN (0 FAIL, 32/35 PASS)`** |

![Audit list of calibration: Diego v10 vs Concept A](img/diego-v10-audit-sheet.jpg)

![Audit list after target dotuning: Diego v11b vs Concept A](img/diego-v11b-audit-sheet.jpg)

![Audit list of calibration: Xardas v4 vs Concept A](img/xardas-v4-audit-sheet.jpg)

### 4. Closing false `PASS` and fine-tuning Diego to v14c (2026-12-06)

- **Accurate eye alignment (`2d106det`):** `likeness-service/src/gothic_likeness/engine.py` transferred from the rough SCRFD `kps5` (which gave `+6,7 %` an error IPD on game frames) to the middle centers of the eyes `lm106[33:43]` and `lm106[87:97]`.
- **New proportions and purity of the mustache:**  `metrics.py` added `head_area_ratio`, `head_width_ratio`, `eye_to_chin_ratio`, `eye_to_lip_ratio`; gates added to `verify_likeness.py`  `parsing_head_area_ratio_dev`, `parsing_head_width_ratio_dev`, `lm_jaw_nme_ipd`, `lm_chin_height_ratio_dev`;  `ict_verify_geom.py` added `mustache_stray_island_pct` (`cKDTree` + connected components `1,8 мм`).
- **Fixing the 3D Pipeline and the Diego Engine v14c:**
  - `Jivat` (`MdlVisualInternal::uniformHeadFrame`): removed lateral stretching/compression of custom glTF heads from `B_SetNpcVisual` `Mdl_SetModelScale(1.1/0.9, 1.0, 1.0)` (giving `−10 %` flattening of the chin on strong NPC like `PC_THIEFOW`).
  - `ict_fit.py`: bug-fix `lm[8]` (silhouette Z chin `7,72 → 10,18 см`), reduced rigidity NRICP (jaw-dump `0,05 мм`), added a strict verification of the existence of `--concept` (`FileNotFoundError`) and a point sculpt of cheekbone / jaw / chin on the concept (`99,0–100,2 %` matching silhouette on a 50% overlay when `180 см`).
  - `ict_bake.py`: 2- RNM-banded micro-relief wrinkles/pore from the concept in `4096×2048` `skin_normal.png` translation `skin_orm.png` on `2048×1024` micro-AO and modulation of roughness.
  - `facial_hair.py`: 3D-morphological cleaning and filter of `1,4 мм` bonding components for `is_mustache_only` (`0,0 %` islets, `0,151 %` cheek stray).
- **The score on Diego v14c (`cam face 180 0 -1`):** `13/13` pre-game `PASS`, `lm_nme_all = 0.0246`, `lm_jaw_nme = 0.0203`, `head_area = 1.002`, `head_width = 0.989`, `jaw_width = 1.010`, `eye_to_chin = 1.000`, `hair_iou = 0.851`, `identity_cosine = 0.577`.

### Artifacts out git

- Isolated staging- Diego assembly v14c and active play set `working-44`: `~/.local/share/gothic-ai/content-staging/diego-head-v14c/`.
- Cash scales `InsightFace buffalo_l` and HuggingFace-models `gothic-likeness` on `dev-ubuntu`: `~/.cache/gothic-ai/likeness/` and `~/.cache/huggingface/`.
