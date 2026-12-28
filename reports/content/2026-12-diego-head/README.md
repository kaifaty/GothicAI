# Diego's head and groom (`PC_THIEFOW`, `PC_THIEF_NW`, `PC_THIEF_DI`) on the piplin ICT-FaceKit

## Goal and acceptance criteria

- Transfer all three Diego game instances (`PC_THIEFOW`, `PC_THIEF_NW`, `PC_THIEF_DI`) on the 100% MIT-pipeline **Tripo 3.5 (`v3.5-20261108`, `full` + `bald`) → ICT-FaceKit (51 ARKit blendshape) → Blender 5.3 Hair Curves → GRM2 + dynamic 4-zone wrinkles**, retaining the recognizable appearance of the Gothic 2:
  - mediterranean/Iberian type of face with pronounced lower jaw, sharp nasolabial folds and age-related texture (`--wrinkle-age 1.2`, `--head-scale 1.18`);
  - deep dark brown eyes with anatomical pupil planting, corneal dome and upper eyelid shadow (`LidShade`);
  - blue-black (`JET-BLACK`) smoothly combed back hair with a tight forehead edge and a compact low tail at earlobe level with a thin dark bandage;
  - thick dark horseshoe mustaches, neat sideburns and eyebrows without parasitic hairs in nasolabial folds (`--beard-style mustache`).
- Check in the engine in the daytime sun and at dusk, in 6 angles (fas, 3/4, profile, rear, bust) and on facial expressions (`S_ANGRY`, `S_FRIGHTENED`, `S_FRIENDLY`).

## Result (v10, adopted 2026-12-06)

- Build: `diego-head-1` is connected to the `working-43` workset along with `PC_HERO` and `NONE_100_XARDAS` (`~/.local/share/gothic-ai/content/`). Corrected the `scripts/content/building_set.py` (`entry_maps` did not include the attached `wrinkle`),  `compose` lost `skin_wrinkle_{mask,normal}.dds` in all ICT heads.
- Assemblage parameters:
  `--instance PC_THIEFOW,PC_THIEF_NW,PC_THIEF_DI --slug diego --beard-style mustache --wrinkle-age 1.2 --head-scale 1.10`
- Generation budget Tripo 3.5: `130 cr` (~`$1.30`two-model `full` + `bald`).
- Key improvements to the `ict/` piplin for iterations v1–v10:
  - **Multi-instantia and scale of the head:** support for the comma list of instances (`--instance A,B,C`) and the `--head-scale` parameter in `build_ict_head.py` / `ict_export.py`.
  - **Anatomy of the skull, jaw and eye (`ict_fit.py`, `ict_export.py`):** 6-step NRICP with preservation of eye reference points (`36..47`), lip (`48..67`) and lower jaw (`Jaw Angle = 11.95` vs. `12.05 см`), protection of skull vault width (`parietal 14.77 → 15.45 см`), symmetrical anatomical eye fit (`IrisX = 0.558/0.556`, `IrisY = 0.409/0.407`), centre `eye_rim` with the skin and only the frontal (`Vn_y < -0.25`) 0-penetration guard century.
  - **Textures of the face, eyes and lips (`ict_bake.py`):** dark brown iris (`RICH DARK BROWN`), lash root without light "crust", cleaning of exploded Cycles-normals on closed lips, correction of UV-coordinates of lips in `skin_orm.png`, transfer of relief of nasolabial folds from `full`-mesh and wide high-pass (`sigma=64`).
  - **Groom and low tail (`groom_shell.py`, `hair_curves_groom.py`, `facial_hair.py`, `groom_export.py`):** ramp `JET-BLACK`, low tail node detector at earlobe level (`z = -0.37 см` instead of middle of the back of the head `+3.11 см`), compact inclined tail with thin 2-turn bandage o omitting empty groups of facial hair in `groom_export.py`, hard dark hair filter (`d_crisp > 0.78`) against parasitic points of mustache in nasolabial folds.
- Groom `head.groom`: `71 972` strands (`41 821` scalp + `2 379` compact low tail + `2 924` fluffy + `24 848` mustache/bowbards/eyebrows, `20.1 МБ VRAM`, `0` discarded), `head.glb` (`7 parts, 24 069 vertices, 51 targets`, `23.7 МБ`).
- The subsequent target dotuning (including tail and small parts) is planned after the implementation of an automatic similarity verifier - smd. [#2071](https://github.com/kaifaty/GothicAI/issues/2071).
- **2026-12-07 (v15b, work-piece `working-45`):** redesigned `is_mustache_only` moustache generator in `facial_hair.py`: 4-NN interpolation UV-map of darkness (removed 2–3 mm of the vertices)step short-term 1.2–3.2 mm dots on combed 5.5–8.8 mm strands (`72–104 мкм`, 16.6k strand micro-clamping 240 bundles, 11–18° lift, tone scattering within the black ramp), hairdressing the tips of `_barber_trim_mustache_strands` along the edge of the upper lip without root throwing and clean cutting of the wing tips at the bottom of the lower lip (`mustache_stray_cheek_pct = 0.0%`, `mustache_stray_island_pct = 0.0%`, 14/14 `pre-game PASS`).
- **2026-12-07 (v16, work-piece `working-46`):**
  - head scale increased from `--head-scale 1.10` to `1.18` (width in `~20.6 см` game with `uniformHeadFrame`, level with the original `HUM_HEAD_THIEF × 1.10 = 20.57 см` on the broad shoulders of `Mdl_SetModelScale(1.1, 1.0, 1.0)` in Ghost armor);
  - corrected inversion of `Y` normal axis from Blender Cycles (OpenGL `+Y` up Vulkan/DirectX `+Y` down under `mappedNormal()` Jivat) in `ict_bake.py`, added a slight smoothing of the faceted edges of Tripo (`sigma=1.0`), soft `tanh` compression of extreme benches (`b_cap=0.48`) and baked Toksvig Specular AA on the variance of the final map of normals in the `skin_orm.png` (`pre-game` 14/14 `PASS`, `lip_normal_exploded_pct = 0.0%`, `skin_orm_lip_y_err_px = 0.2 px`);
  -  `head_paths.py` supports new base cache layout (`<hash>/content/models`).

![Approved concept A](img/diego-concept-a.jpg)

![Forensic Comparison of v10 Face vs. Concept A (50/50 and Zone)](img/diego-v10-face-forensic.jpg)

![Audit of the skull, profile and low tail v10 1:1 vs. Concept A](img/diego-v10-skull-tail-audit.jpg)

![Six angles and bust v10 in Jivat](img/diego-v10-angles.jpg)

![Facilitation and twilight lighting v10](img/diego-v10-expr-light.jpg)

## Artifacts out git

- Working source (Tripo 3.5 `full/model.glb`, `bald/model.glb`, `raw.npz`, 4K bake, `hair_curves_groom.blend`): `~/.local/share/gothic-ai/mpfb/work/diego-ict/` (backup without a backup `*.npz`: `/mnt/shared/gothic-ai/npc-heads-backup/diego-ict/`).
- Staging-part: `~/.local/share/gothic-ai/content-staging/diego-head-1/` (backup copy: `/mnt/shared/gothic-ai/content-staging-mac/diego-head-1/`).
- Active Game Content: `~/.local/share/gothic-ai/content/` (`enabled.json` → `working-43`, `characters/diego/`, `materials/head_diego/`, set backup: `/mnt/shared/gothic-ai/content-staging-mac/working-43/`).
-  v9–v10 inspection personnel and live smoke: `.bench-out/diego-{v9,v10,live-smoke}/`.
