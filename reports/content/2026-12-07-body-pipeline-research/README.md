# Research: Creating AAA-quality bodies, clothing and armor GothicAI

2026-12-07. Research before the next stage creating (the bodies and armor of the hero and key elements NPC head-level `hero-head-v2`, `diego-head-v16`, `xardas-head-1`). Based on the 2025–2026 practical standards (Kingdom Come: Deliverance 2, The Witcher 4 / UE5 MetaHuman, SMPL-X, Marvelous Designer / Blender Cloth) and audit of current Jivat code and `character-tool/src/character_tool/body/`.

---

## 1. Purpose and criteria for acceptance of the body stage

**Goal:** lift the bodies, brushes, clothes and armor of the hero and key NPC (Diego, Xardas, the Khorinis faction) to the same photorealistic level as well as new ICT heads (`hero-head-v2`, `diego-head-v16`), without loss of spirit and range Gothic 2 and without a drawdown.

**Acceptance criteria for the first reference set (for example, the starting image of the `hero-outfit-6` hero or the armor of the Ghost Diego `ITAR_DIEGO`):**
1. **Visual level next to 4K ICT head:** in the close-up of the belt and in the dialogue (`145–220 см`, 1080p/1440p) the fabric, leather, belts, metal and exposed skin of the neck/forearm do not appear to be "procedural tiles" next to the 4Khead-on; on clothes read cut, seams, folds of tension, edge thickness (`2–4 мм`), rubbing and dirt in folds.
2. **Seamless junction of head and body:** the difference in linear brightness and hue between the neck of the ICT head and the body of the `<= 4%` in the shadow and on the straight sun (09:30 / 12:00 / 15:30 / 17:00), without gap and normal steps when turning the head and at the end of the day `Mdl_SetModelScale(1.1, 1.0, 1.0)`.
3. **Anatomy and deformation in motion:**  81 video audit by Gothic (`rig_audit.py` + game benchmark):
   - `0` "candy rolls on" the wrists (`120°`) and shoulders (`134°`);
   - without armpit/chest clatter when lifting hands and shooting archery;
   - `0%` lumens of bare skin through clothing/armor and `0` "rubber" curves of rigid steel plates kirass, (shoulder pads, hoops, buckles);
   - natural hands and fingers (sword grip/bow/torch grip + palm opening on the `Reach IK`).
4. **Geometry budget, draw calls and VRAM:**
   - Hero/key NPC (`LOD0`): **`45 000–65 000` triangle**, **`2–4` draw calls** (against current ones `14` at `hero-outfit-5`), **`1× 4K` atlas of armor/clothing + `1× 2K/4K` skin map** (`~22–30 МБ` DDS VRAM).
   -  NPC (`LOD0 / LOD1 / LOD2`): `20 000–30 000` / `8 000–12 000` / `3 000–5 000` triangles common body archetypes and reuse of PBR variants.
   - Frame price (`scripts/perf.sh market`, ABBA): GPU gain per character in the frame `< 0.10 мс`.

---

## 2. How to do in the industry (2025–2026) – the standard and numbers

### 2.1. Basic body: parametric archetypes instead of sculpting from scratch
- V AAA-pipelineach (UE5 MetaHuman DNA, SMPL-X, KCD2, Witcher 4): Basic bodies are no longer sculpted for each character: they build **parametric topology** and **3–5 addition-archetype** (massive fighter, dry old man, stocky peasant, female archetype, so that)animation, retargeting, clothing and neck joint are guaranteed to be compatible.
- **Comparison of approaches to bodies and armor:**

| Approach | Quality of silhouette and details | Suitability for animation / armor | Speed on 1 armor | License and rules `AGENTS.md` | Verdict |
|---|---|---|---|---|---|
| **Pure AI 3D Whole Body (Tripo/Meshy)** | Medium (good overall silhouette, weak brushes, washed joints of layers) | Bad: single fused shell, dirty net in joints, no body under clothing, you can not reuse layers | 10 min + days of cleaning | **Forbidden**  `AGENTS.md` (3D generators only urban furniture and head shape) | **Overruled** (confirmed by the November breakout `ARMOR_PRISONER.MDM`) |
| **Procedural tiles in Blender (current `hero-outfit-5`)** | Mid-low close: repetitive `0.35 м` tiles, no cuts, seams, tension folds and dirt on edges | Good: purely `HUM_RIG_MPFB`, `56.5k` tris, but `14` draw calls | Quickly after writing the script | 100% CC0 / purely | **Base and prototype only** |
| **Hybrid AAA-pipeline: MPFB2-archetype + fabric patterns (Blender Cloth / Marvelous Designer) + hard-surface armor + baking 4K-atlas** | **Maximum (level KCD2 / Witcher 4):** real cut folds, seams, skin thickness, forged metal, mail from 3D rings, edge-wear and dirt | **Great:** pure quads along fold lines, hard weights for plates, `2–4` draw calls, hiding skin under clothing | 1–2 days for unique armor, watches on PBR-variation | **100% CC0 / MIT**, fully correspondently `AGENTS.md` | **Recommended standard** |

### 2.2. Reference budgets (2025–2026)
- **Triangles:** main character/key story NPC — `60 000–100 000` tris (including head and layers of clothing; one body + armour without head and groom optimally **`45 000–65 000` tris**);  NPC — `15 000–30 000` tris with rigid LOD.
- **Texel density (Texel Density):**
  - face and hands: **`10.24–20.48 px/cm`**;
  - torso, shoulders, outerwear and armour: **`5.12–10.24 px/cm`** (one `4096×4096` satin gives `~8–10 px/cm` on the entire hero's armor);
  - boots, hidden inner parts, extras: **`2.56–5.12 px/cm`**.
- **Medieval armor layers (KCD2 method, strict radial tolerances from the skin):**
  -  `0 мм` skin → `+2 мм` shirt/highways → `+6 мм` quilt/gambeson → `+12 мм` chain mail → leather belts/plates `+18–25 мм`;
  - closed sections of the lower layers of **removed/masked**, and not rendered under each other (removes clipping in heavy combat animations and saves the tops).
- **Skinning and deformation:**
  - **Dual Quaternion Skinning (DQS)** + **twist-bone** remove the "candy twist" on the wrists and shoulders;
  - **RBF / Pose-Space Corrective Blendshapes** or **2–4 arches** (deltoid/thorax/buttock) covers the last hall of the armpit and groin, where one LBS compresses volume;
  - **Hard plates kirass, (shoulder pads, knives, buckles):** attached to **weight-weight** (1 lead bone or smooth hard pivot on the shoulder), never blurred through 4 bones with a soft gradient - otherwise the steel bends like rubber.
- **Materials and (shaders main visual jump near heads):**
  - **Contrast of textures (the main difference between realistic medieval "and plastic"):** matte woolly wool/linen (with **Charlie/Velvet Fabric Sheen** at sliding corners) vs oily leather with worn edges vs wrought steel with directional scratches and traces of vs mail hammer baked from real 3D rings;
  - **Two-tiered normals:** unique `4K` card (macro folds cut, seams, belts, dents, cavity AO, dirt) + **tiled micronormal** weaves of tissue / skin grain / skin pores - gives razor clarity in dialogues without 8K texts.
- **Seamless neck joint:**
  - matching the neck border ring in the resting position + **Normal Transfer** of the normal neck with the common master body + the consistent linear albedo /SSS (as already proven on `hero-head-v2`, even `8%` warm breast shift `hero-outfit-5` is immediately noticeable at the junction).

---

## 3. Project status audit: what is already there and where are the gaps

### 3.1. What already works in Jivat and `character-tool/body/` (strong base!)
- **Modern skeleton `HUM_RIG_MPFB` (`65` bones, `character-tool/src/character_tool/body/rig_parts.py`, `common/graphics/mesh/renderrig.*`):**
  - 53  MPFB `game_engine` + **12 twist-bone** (`upperarm/lowerarm/thigh_twist_01/02` × L/R) bones the Wrist Curls (`120°`) and Shoulders (`134°`);
  - shoulder-scapula rhythm (`share=0.33, from=45°, max=30°`), alignment of back/key posture, 2-bone soft IK of the legs and arms, gait hysteresis (`RenderRig::Gait`), mixing of the fist and open palm (`RenderRig::Hands`);
  - the engine supports up to **`255` bone** (`Resources::MAX_NUM_SKELETAL_NODES = 255`), `4` weights on top and **bone-turned octahedral normals** (`packedmesh.cpp`, `vertex_process.glsl:292`).
- **Rendering materials on `BK_SKIN`:**
  -  PBR (Albedo + DXT5nm Normal + ORM + `specularAaScreen` + RT reflections on metal);
  - **Skin SSS (`BK_SSS`)** calibrated `skin_brdf.glsl` and `ambient_light.frag` (`skinAo`) are already working on bodies (`"skin": true` in the body `hero-outfit-5`);
  - screen wetness in the rain (`wet_surface.frag`) works on armor and clothing;
  - **GPU XPBD-raincoat (`ClothGpu`, `cloth_gpu_sim.comp`)** already running on 128 live NPC with 8 collision capsules;
  - **skinning `.glb`** (`gltfskin.cpp`,  255 bones, `ZS_*`) + `AnimRetarget` already in the engine;
  - **autohiding (`HairHelmet`, `mdlvisual.cpp:589`)** it's already working on tops `BIP01 HEAD > 26.5 см`;
  - **`uniformHeadFrame`** (`mdlvisual_pose.cpp:646`) correctly maintains the proportions of the heads on wide/narrow bodies (`Mdl_SetModelScale`).
- **Pilot `hero-outfit-5` (`HUM_BODY_HERO.MDM`):** `56 460` tris, `< 0.01 мс` animation load – proved that `HUM_RIG_MPFB` quickly and stably works on top of all clips `HUMANS.MDS`.

### 3.2. The Biggest Gaps That Are Limiting Quality and (How to Close Them)

| № | Space (exact code) | Impact on visual/scale | Solution |
|---|---|---|---|
| **1** | **Only `HUM_BODY_NAKED0` (9 variant) uses the `HUM_RIG_MPFB`.** Any armor you wear `ITAR_*` (`Npc::updateArmor` → `MdlVisual::setArmor`, `mdlvisual.cpp:552`) and all NPC (Diego Xardas, guards) roll back on 2002 nets of the year `HUMANS.MDH`. | New 4K heads sit on angular 2002 year bodies with flat texture. | Connect `ITAR_*` armor (starting with Diego armor, Xardas robe and early hero armor) via `models.json` + `render-rigs.json` on common archetypes `HUM_RIG_MPFB`. |
| **2** | **Procedural tiles and `14` draw calls in `hero-outfit-5`** (`outfit_tiles.py`, `mpfb_write.py`): there are no uniquely baked folds, seams, scuffs, dirt and a single UV atlas. | Clothing looks "'toy/tiled'" next to 4K head `hero-head-v2`. | Go to **satin-baked pipeline**: `1` skin material + `1–2` unique `4K` PBR atlas (`2–4` draw calls) with high-poly baking (patterns + sculpt + 3D pedging + cage bake AO/curvature/dirt). |
| **3** | **No Fabric Sheen (tissue piles) and tiles micro-normals (`detail normal`) on `BK_SKIN`** (`drawbuckets.cpp:703`, `material_brdf.glsl`). | Wool, linen and velvet reflect light like matte plastic; near the loss of texture of weaving tissue and grains of skin. | **Small edits of the render (stage B1):** add a lightweight lobe Charlie Sheen (`"sheen"` in `materials.json`) and an optional tiled `detail_normal` on `BK_SKIN`. |
| **4** | **No `two_sided` on skinning bags `BK_SKIN`** (`drawbuckets.cpp:703`, `shaders.cpp:693` permit only `staticMesh`). | The thin edges of tunics, collars, skirts and belt valves shine through the inside without doubling the geometry. | Either simulate the actual edge thickness (`2–3 мм`, preferably for visible gates/cuffs), or enable `two_sided` for the `BK_SKIN`. |
| **5** | **Only LBS on bodies (`vertex_process.glsl:276`), no DQS and no corrective morphs on the body `T_SKINING`.** | Light armpit/chest room when lifting hands and pulling onions. | Or add **2–4 arches** (pectoral/deltoid/glute) to `HUM_RIG_MPFB` (works already in `RenderRig` without changing the format of the vertices!)  DQS optional `vertex_process.glsl` (for 4 scales, minimum price). |
| **6** | **Neck joint and mismatch of chest tone (`hero-head-v2` vs `hero-outfit-5`) + weak anatomy of the hands/arms.** | A tone difference on the lower neck body warmer (than the face is visible); the brushes are visible in dialogues and from the 1 face. | Lock **neck-contract** (master ring, Normal Transfer, transfer of accurate `--body-tex` to `ict_bake.py` or reverse alignment neck to head map) + separate brush/nail/vein work and `4K` skin bake body. |
| **7** | **Clothing Physics (`ClothGpu`) only works with procedural trapezoids (`16×16`).** | Robe floors (Xardas), armor skirts, leather valves and bags remain "glued" to the hips. | **Stage B2:** expand `ClothGpu` to author's paintings with `maxDistance` / backstop-capsules (on the same GPU XPBD-solver). |
| **8** | **There is no automatic body/clothing verifier (similar to the `verify_likeness.py`) and the export of bodies goes to `.MDM`not in `.glb`.** | Risk of skipping a clipping in a 81 clip, rubber metal, neck seam or head-to-shoulder skew. | Write `verify_body.py`: Checking skin/layer clipping on 12 key poses (stand, sprint, bow, two-handed, squat, seat), checking the stiffness of metal plates, checking the neck seam (`ΔE`) and the number draw calls / tris. |

---

## 4. Recommended pipeline of maximum quality for GothicAI

### Step 1. Basic body library once (in the whole game)
1. **4 parametric MPFB 2.0 (CC0)** on a single `HUM_RIG_MPFB` (65 bones + optionally 2–4 corrective shoulder/chest bones):
   - `archetype_hero` (athletic, ~180 cm, under Nameless and slender fighters);
   - `archetype_heavy` (broad shoulders and chests, under Diego, mercenaries, paladins, guards);
   - `archetype_elder` (dry-skinned, under Xardas, magicians and old men);
   - `archetype_common` (town-dweller/peasant).
2. **Improved baking of body skin (`4K` with UV priority on neck, forearms and hands):**
   - sculpt of hands (bone, tendon, nails), forearms, collarbone and muscle + **reverse `Y` normal** (already in `mpfb_write.py`, recheck strictly in the angular sun!) + **Toksvig Specular AA** in the angular sun `body_orm.dds` + `"skin": true` (`BK_SSS`);
   - **neck-contract:** general cut, normal transfer (`Normal Transfer`) along the junction ring and automatic alignment of linear albedo between the head and body (`--body-tex`).

### Step 2. Armor/Clothing Manufacture (1 set)
1. **Concept (2D sheet front/back/side + callout materials):** we keep the silhouette and color scheme of the original Gothic 2 (for example, the Ghost Diego armor, the hero’s starting clothes, Xardas’)robe, spread out over historical layers (cloth → quilt / leather → mail → plates / belts / buckles).
2. **Fabric by real patterns:**  Blender (Cloth Sewing + Subdiv + Sculpt) or Marvelous Designer sewing patterns over the desired `HUM_RIG_MPFB` in A-pose -> gravity simulation + strap pressing (to under the belt and wrists were live folds of tension!) -> real edge thickness `2–3 мм` (Solidify on gates/cuffs/floors) -> pure quadrad retologia with elbow/knee/shoulder magnifications.
3. **Hard armor, leather and mail:**
   - modeling in Blender SubD (fascists, rivets, buckles, belts, stitching);
   - high-poly sculpt of details hammer (strikes, scratches, skin folds, seams);
   - **mail:** baking a normal, AO, metal mask and alpha (where the edge) map from a real 3D ring web rather than flat noise!
4. **A single UV layout and Cage Bake (`4096×4096`, `2–4` draw calls):**
   - `Material 0`: archetype (`BK_SSS`);
   - `Material 1` (and optionally `Material 2` for metal/transparent edges:)a single `4K` PBR atlas of the entire set with `Cage Bake` in Cycles (Normal + AO + Curvature + Material ID), then build Albedo + Roughness + Metallic + AO with **bottom-up**, **metal-brain (curvature)**, **occluding (AO)** and **Toksvig Specular AA**.
5. **Skinning and clipping protection:**
   - removal of hidden skin under clothing (with `1–2 см` under the collar and cuffs);
   - soft transfer of scales to the tissue and skin from the nearest peaks of `HUM_RIG_MPFB` + shoulder/elbow/knee smoothing;
   - **steel-buckle** (strong binding to 1 bone: `spine_03` for cuirass, `upperarm_twist_01` for shoulder pad, `lowerarm_twist_02` for handbag, `calf` for stabbing);
   - automatic `verify_body.py` run through 12 critical poses from `HUMANS.MDS` (checking clipping, stretching plates, neck seam).

### Step 3. Step-by-step implementation (plan from quick output to scale)

| Stage | Action | Dependence on the engine | Main result |
|---|---|---|---|
| **B0 — Pilot on the current engine** | Update the starting image of the hero (`hero-outfit-6`) **or** armor Diego (Ghost) on the new satin high-to-low Pipeline (`2–4` draw calls, `4K` baked atlas, perfect neck joint with `hero-head-v2` / `diego-head-v16`, `verify_body.py`) + bring `ITAR_*` support through `render-rigs.json` | Minimum (if Diego/armor is `ITAR_*` binding `render-rigs.json`) | Live reference body in the game next to the new 4K head – quality and price check before scaling |
| **B1 — Shaders of fabric and detail** | Add in Jivat **Charlie Fabric Sheen**, **tiled `detail_normal`** on `BK_SKIN` optional `two_sided` on `BK_SKIN` | A little PR in `Jivat/shader/` + `drawbuckets.cpp` | A sharp leap in the realism of wool, linen, leather and mail near and in the angular sun |
| **B2 — Deformations and physics of sex** | Add 2–4 corrective shoulder/chest bones (or DQS) to `HUM_RIG_SOMA` + author skirts/floors/valves in `ClothGpu` (under Xardas' robe and tunics) | Average PR in `renderrig.*` + `clothgpu.*` | The last armpit crevices and "glued" robe/tunic floors leave |
| **B3 — Khorinis replication** | 4 body archetype + modular library of armor/clothing + full replacement of PBR-versions (`albedo+normal+orm`) for mass NPC | Expansion `materials.json` / `building_set.py` | A single modern view of all heroes and townspeople under the control of FPS and VRAM |

### Decision taken (2026-12-07)

1. **Body and skeleton base — NVIDIA SOMA-X (`Apache 2.0`):** `18 054` pure quads (`36 108` tr., `LOD1 9 006` tr.), 128-dimensional PCA-model of physiques a single UV game development `uv_coord_st2` in `[0..1]`, 110-bone skeleton `SOMA` (78 basic + 32 production twist bone + `Neck2` as 33-I twistbone 50% post-binding `Head -> Neck1`), without dependence on `HUM_RIG_MPFB`.
2. **Geometry and 4K PBR — Tripo 3.5 (`v3.5-20261108`, multiview) → SOMA-X:** similar to the `Tripo 3.5 → ICT-FaceKit`, Tripo 3.5 gives a high-poly scan of the body and the starting line dress (`HUM_BODY_NAKED_V9`) s 4K PBRmaps that are transferred to a pure topology and rig SOMA-X via PCA+LBS and Cycles 4K Cage Bake.
3. **Pilot and engine upgrades:** the first to assemble **hero (`PC_HERO`)** (naked SOMA-X + authentic Gothic 2 `V9`), stage **B1** (PR #2109: `sheen` + `detail_normal` + `two_sided` on `BK_SKIN`) and **DQS** in Jivat (PR #2119).

---

## How it works now

- **Purpose:** build game bodies and clothing on a 110-bone render skeleton `HUM_RIG_SOMA` (`2` draw calls: skin + 4K atlas of the outfit) with seamless docking to 4K ICT heads and without the "fantique effect" on the joints.
- **Modules (`character-tool/src/character_tool/body/soma/`):**
  - `soma_io.py` — download `SOMA_neutral.npz`, `SOMA_template_rig.usda`, `SOMA_procedural_transforms.json` (from the `~/.local/share/gothic-ai/soma-x/assets/`).
  - `soma_archetype.py` — overused archetypes (`gothic_male_hero`: `build_scale=(1.08, 1.032, 1.00)`, natural `25,5 см` breasts without bloating, alignment of the kyphotic bump of the upper  `upper_back_flatten_cm=3.2` backs with smooth `146 → 158,5 см` attenuation and separation from the occipital junction `nape_back_cm=1.0` strictly with `y ≥ 158,5 см` without bump and dent C7; `gothic_male_standard`, `gothic_male_heavy`), proportional shrinkage of the depth of clothing Tripo to the body (`fit_garment_torso_depth`) and draping of the upper shoulder/back edge of the gate along the crest of trapezoids (`fit_garment_shoulder_drape`), normalization of arm length `0,91×` (`55,8 см`),  `Head -> Neck1` (`Neck2` 50% twist) and base maintenance `soma_gothic_male_base.npz`.
  - `soma_fit.py` — alignment of Tripo 3.5 scans (`naked/model.glb`, `outfit/model.glb`), PCA+LBS fitting and automatic application of `--archetype` (with `fitted_soma_pre_sculpt.npz` update on each new fit).
  - `soma_blender_bake.py` — extraction of clothing by cylindrical coordinates of the forearm (`--sleeves short|long`: short sleeves with open forearms or long sleeves / armor with pruning of hidden skin strictly to the wrists and 5-toed hands) pre-rethopology ~40k tr., transfer to 8 raw- Libra 4K Cycles PBR baking (`albedo/normal/roughness/metallic/ao`), inpayment of ray misses and removal of deeply hidden skin + own jaw / lips SOMA-X (`Jaw > 0.15`) while preserving the occipital zone to the occipital zone `y = 165 см`.
  - `soma_garment_fit.py` — automated 4-stage fitting of clothing and armor under any SOMA-X (`BodySurfaceSDF`, multilayer profiles of gaps `cloth`/`leather`/`armor`, 3D k-NN transfers `cage_warp_garment` cells between `fitted_soma_pre_sculpt.npz` and target body, preserving high-frequency folds and laces through Laplace decomposition, SDF-pushing of penetrations + "shrinkage of" Tripo bubbles + landing of the rear gate / shoulders, rigid translational locking of metal buckles / plates of `0,0%` deformation, optional Blender Cloth/XPBD drape `drape_garment_blender`).
  - `verify_garment.py` — automatic pass/fail landing verifier (`garment_verify.json`, CLI `--fail-on-error`): checks gaps at rest, chest depth deformation of metal clusters (`≤ 2%`), 6 postural DQS audit and mesh budgets (`≤ 45k` tr., `≤ 65 535` versh., `≤ 4` draw calls).
  - `soma_skin_transfer.py` — semantic masks (`Head/Neck1/Neck2 -> Chest`, prohibition of `Left* ↔ Right*` cross-mixing), topological smoothing of folds, auto-locking of metal buckles / rivets on `outfit_metallic.png`, quadratic Bernstein-gradient of neck twisting (`smooth_neck_twist_weights`: `Neck1 -> Neck2 -> Head`, cleaning `Jaw`) and hierarchical convolution of scales in the top-4 (`fold_top4_weights`).
  - `soma_pose_audit.py` — 6-postural DQS-validator (`Idle`, `HeadTurn60`, `ArmsUp2H`, `CombatHunch1H`, `DeepCrouchSit`, `FullSprint`), synchronized with `shader/materials/skin_dqs.glsl`, with monotonous multi-pose auto-bending of hidden skin (`pose_audit.json`, rollback of peaks with growth of penetration).
  - `soma_head_stitch.py` — seamless 1-in -1 gluing of a modular glTF head (`head.glb`) and a SOMA-X body: for heads exported with `ict_export.py --soma-neck` (smooth planar cut along the bare neck of `13,4×12,0 см` below the bristles and above the trapezoids) retains the 100% of the head triangles (`0` remote, `0` cropped bristles pixels, angle of rotation of the edge of `~4,9°`), for legacy heads opens the bottom of the skull; extracts the boundary by precision welding `0,05 мм`, builds a topologically ordered bridge belt (`0,0 мм` gap) and records identical welded normals and CPU-DQS weights `Chest/Neck1/Neck2/Head`.
  - `soma_skin_textures.py` — synthesizer of anatomically zoned 4K-texts of the skin of the body 3D→UV zoning 110 bone SOMA-X (`neck`, `nape`, `clavicle`, `forearm`, `hand`, `fingers_thin`, `elbow_knee`, `sun_exposed`) s Voronoi- dilation UV-fields, two-band deliteration of baked shadows and spots Tripo linearly RGBAccurate sampling of albedo and roughness directly through  `--soma-neck` ring from `head.glb` (without yellow V8 shift at `v > 0.86`), multiscale variation of melanin/hemoglobin/ven/forearm hair RNM superposition of concave pores and diagonal lines of Langer (`body_normal.dds` + `skin_detail_normal.dds`) and zonal `ORM` (`R=AO × полости пор`, `G=шероховатость с привязкой к кромке головы ~0,66 + Toksvig AA`, `B=биология/толщина кожи` `0,50` body / `0,88..0,96` thin fingers / `0,28..0,36` elbows and knuckles for `skin_brdf.glsl`).
  - `soma_export.py` — export of bodies (`HUM_BODY_HERO.MDM`) and any worn armor `ITAR_*` (`--mesh-name ARMOR_*.MDM --outfit-mat OWN_ARMOR_* --mat-folder own-armor-* --is-armor --shared-skin --sheen --detail-strength`), `HUM_RIG_SOMA.MDH`, `render-rigs.json` (natural straight posture `Spine1/Spine2/Chest`, 33 twist bone, 30 bone anatomical fist, etc.  `ZS_RIGHTHAND` Socket on `RightHandMiddle2`, optional gluing of `--head-glb`) and 4K PBR DDS via `soma_skin_textures.py` (when `--shared-skin` armor reuses already installed `OWN_HERO_BODY_SOMA.TGA` without duplication of 4K skin cards).
- **Launch order:** `python3 -m character_tool.body.soma.soma_fit ...` → `blender -b --python .../soma_blender_bake.py -- <run_dir> [--sleeves long]` → `python3 -m character_tool.body.soma.soma_export ... [--is-armor --shared-skin --mesh-name ARMOR_LEATHER_L.MDM ...]` → `character-tool body install <staged> <test_content>` (full-time [`character-tool/README.md`](../../../character-tool/README.md#pipeline-of-bodies-of-a-new-generation-nvidia-soma-x--tripo-35)).
- **Switches:** `--archetype <имя|none>` ( `soma_fit` and `soma_export`, check for body-clothing matching,) `--sleeves short|long` ( `soma_blender_bake.py`, `short`), `--garment-fit auto|legacy` (silence `auto` via `soma_garment_fit.py`, `legacy` - old heuristics) `--garment-layer cloth|leather|armor` (silence `leather`), `--mesh-name`, `--outfit-mat`, `--mat-folder`, `--shared-skin`, `--is-armor`, `--sheen`, `--detail-strength`, `--head-glb <путь>`, `--no-auto-tuck`, `--skip-skin-bake`, `--reuse-outfit`, `--skip-dds`; in the `--no-render-rig` engine and `JIVAT_SKIN_DQS=0`.
- **Checks:** `pytest character-tool/src/character_tool/body/soma/test_soma.py` (20 test); `python3 -m character_tool.body.soma.verify_garment --run <run> --fail-on-error`; engined — `gothic-facerig-test`, `gothic-render-rig-test`; in play 1080p test benchs (`hero_full_verify.bench`, `hero_armor_leather_verify.bench`) in isolated roots `~/.local/share/gothic-ai/content-tests/{hero-soma-naked,hero-soma-v1,hero-armor-leather-l}`.
- **Limitations:** escapade SOMA-X and Tripo GLB/4K- Textures are kept out git (`~/.local/share/gothic-ai/soma-x/`); `hero-soma-v1` (`v9`: `--soma-neck` + 4K realistic leather + automatic skin SDF-landing V9) and cross-linked `hero-head-v2` installed in working content `~/.local/share/gothic-ai/content` (copy in `content-staging/hero-soma-v1`) and published on NAS (`play-content/current.json`, SHA `060b91ee…`);  `HUM_BODY_NAKED0` (`variant 9`) launcher is now supported, `ITAR_*` armor and NPC mass-produced vehicles remain in the next stages (`B3`).

## Plan and log

- **2026-12-07 — stage B1 (`BK_SKIN` shaders, PR #2109):**  Charlie Fabric Sheen, `detail_normal` and `two_sided` added to the `BK_SKIN`.
- **2026-12-07 — Dual-Quaternion Skinning in Jivat (PR #2119):**  vertex-origin-shifted DQS (Kavan 2008) is added to `skin_dqs.glsl`, `vertex_process.glsl`, `vsm_rendering.comp` and `RenderRig::encodeDqsPalette` (`JIVAT_SKIN_DQS=0` for rollback).
- **2026-12-07 —  SOMA-X + 5 pipeline of skinning improvements (PR #2120):** implemented `soma_io`, `soma_archetype`, `soma_fit`, `soma_blender_bake`, `soma_skin_transfer`, `soma_pose_audit`, `soma_export`;  `PC_HERO` (Nude and `V9`) checked 1080p with DQS (`0` sleeve/gate piercing, clean 60° neck turn and sword grip; run-off — `~/.local/share/gothic-ai/soma-x/hero-run-1/`).
- **2026-12-07 — neck-finishing, gate and jaw-cutting SOMA-X (PR #2123):** removed excess pumping of the neck and trapezoid shelf in `gothic_male_hero`, removed own chin / lips SOMA-X (`Jaw > 0.15`), added Bernstein-gradient of neck twisting `smooth_neck_twist_weights`.
- **2026-12-07 — breast/slip correction and seamless AAA-slide of the head with the body (PR #2130, PR #2131):** double breast pumping (`38,0 → 27,7 см` in clothing, `25,5 см` without clothing) and hyperlordosis of the spine were removed (`Spine1/Spine2/Chest` `align=identity`);  Jivat added CPU-DQS/LBS screening of glTF heads (`HeadSkin` + `JOINTS_0`/`WEIGHTS_0` in  `gltfmesh.cpp` + `mapEyes/updateEyes` on `attachMatrix`),  `character-tool` added `soma_head_stitch.py` (`0,0 мм` gap and general normals).
- **2026-12-08 — neck proportions, upper back alignment, head landing and draping gate V9 (PR #2137):** on the analysis of 60°-turn `T_SEARCH` and the battle rack `S_1HRUN` head lowered on `1,9 см` to the MPFB (`185,7 см` total height, chin `158,4 см`) and shifted to `+0,6 см Z`, removed the upper back kyphose bump from the Tripo (`upper_back_flatten_cm=3.4`), the neck column proportionally to the `19,8 см` head is extended to `15,2×15,7 см` with smooth filling of the back of the head above C7 (`nape_back_cm=1.0`),  `soma_head_stitch.py` added a coherent opening of the skull floor, topological bypass of the seam ring and strict CCW bypass of the bridge (`0,0 мм` gap)? `fit_garment_shoulder_drape` - smooth covering of the trapezoid crest and the back gate of the tunic V9 - confirmed in 1080p dressed and naked.
- **2026-12-08 — smooth line of the back of the neck/vertebral surface and accurate `0,05 мм` ring of the head seam (PR #2139):** in `soma_archetype.py` are diluted in height upper back alignment (`upper_back_flatten_cm=3.2`, `146 → 158,5 см` attenuation), anterior neck thickening (`neck_depth_gain` only at `dz_rel ≥ 0`) and occipital junction (`nape_back_cm=1.0` strictly at `y ≥ 158,5 см`), which removed the bump on the back of the neck and a dent in the neck C7; in `soma_head_stitch.py`, welding boundary extraction is translated to precise welding `0,05 мм` (`exact_roots`, fallback on `0,28 см` only when the shells are broken) and the cut is lowered under the beard line (`109` vertices of the seam max gap `0,0001 мм`, `0` triangular slits under the) jaw confirmed 1080p dressed `V9` and a naked hero (`hero_neck_v6_{clothed,naked}`).
- **2026-12-08 — accepting and Installing `hero-soma-v1` in Work Content (PR #2140):** by the user's decision `hero-soma-v1` (`v6`, `HUM_RIG_SOMA`, 2 draw calls) and crosslinked `characters/hero/head.glb` installed  `~/.local/share/gothic-ai/content` (reproduced staging — `~/.local/share/gothic-ai/content-staging/hero-soma-v1`),  42 DDS and `HUM_RIG_MPFB` removed from `hero-outfit-5`, published by the NAS (`play-content/current.json`, SHA `ab23cec6…`) and updated `data/content/manifest.json` (`compare_install.py` - code 0).
- **2026-12-08 — neck-stitch (`ict_export.py --soma-neck` + `soma_head_stitch.py`, PR #2142):**  `--soma-neck` mode added to `ict_export.py` (inclination plane `chin_up - 3.20`, slope `-0.40`, without neck narrowing legacypipe `9 см`), leaving the entire jaw and bristles and bringing a smooth cut of `13,4×12,0 см` to the clean bare skin of the neck (`H = 157,4..162,2 см`, `0/270` dark pixels);  `soma_head_stitch.py` for such heads completely skip the removal of triangles (`head_tris_dropped = 0`), added elliptical trimming  SOMA-X neck and topological bypass `soma_loop` (`max_seam_gap_mm = 0.0`) — confirmed 1080p profiled and 60°- head-turn (`hero_stubble_v8_clothed`).
- **2026-12-08 — realistic 4K- body skin (`soma_skin_textures.py`, PR #2144 + shaders PR #2145):** added anatomically zoned synthesizer 4K-cards of the skin (`rasterize_skin_zones`, two-band `delight_skin_albedo`, `sample_head_seam_reference` on real `--soma-neck` ring in `head.glb`, RNM concave pores and Langer lines, zonal roughness of `0,659` on neck / `0,705` median + `ORM.b` mask of biology `0,50` body / `0,92` p95 fingers) in conjunction with the shader update Jivat (`skinMultiScatterAo`, `gbufOrm.b`, abdominal speculator vellus) - checked in 1080p (`hero_skin_v9b`, `18/18` test).
- **2026-12-08 — automatic Clothing Landing and Gate Verification (`soma_garment_fit.py`, `verify_garment.py`, PR #2146):** universal 4-stage pipeline for the planting of clothes for any SOMA-X (`--garment-fit auto|legacy`, `--garment-layer cloth|leather|armor`), including `BodySurfaceSDF`, 3D k-NN cell transfer preservation of high-frequency folds, SDF gaps, rigid locking of metal buckles (`0,0%` deformation) and monotonous rollback of auto-bending in the `soma_pose_audit.py`.  V9 resting penetration reduced `1 340 → 15` (`0,034%`), in 6 poses DQS — `0,0 мм` on `Idle`/`HeadTurn60`/`ArmsUp2H`, `0,83 мм` on `CombatHunch1H`, `4,57 мм` on `DeepCrouchSit`, `6,28 мм` on `FullSprint` (against `14,96 мм` previously) `verify_garment` — `passed=True`, tested 1080p (`hero_garment_v9c`, `19/19` test).
- **2026-12-08 — installation of `hero-soma-v1` (`v9`) in Work Content (PR #2148):** by the user's decision, the `v9` (`--soma-neck`, realistic 4K skin with `ORM.b`, automatic SDF-landing V9) is installed in `~/.local/share/gothic-ai/content` (reproduced copy in `~/.local/share/gothic-ai/content-staging/hero-soma-v1`), checked 1080p (`hero_active_v9_smoke2`), published on NAS (`play-content/current.json`, SHA `060b91ee…`, 935 files `matches_feed: true`) and fixed in `data/content/manifest.json` (`compare_install.py` - code 0).
- **2026-12-08 — first `ITAR_LEATHER_L` (`ARMOR_LEATHER_L.MDM`) Wearable Armor and Universal Armour Export `ITAR_*` (PR #2153):**  `--sleeves short|long` and `--collar-mode open|high` added to `soma_blender_bake.py`, cross-checking of foot and nose orientation in `soma_fit.py`, open neck cylinder protection (`y > 151,5`, `|x| < 9,5`) and high gate (`signed_rest < -0,15`) in `soma_pose_audit.py` and `--mesh-name`, `--outfit-mat`, `--mat-folder`, `--shared-skin`, `--is-armor`, `--rig-name`, `--shared-rig-mdh`, `--sheen`, `--detail-strength`  `soma_export.py`; assembled leather armor from Matteo (`ARMOR_LEATHER_L.MDM`, 40k tra 2 draw calls, total `HUM_RIG_SOMA.MDH` and total 4K skin `OWN_HERO_BODY_SOMA.TGA`, head-joint `0,0 мм`), checked in 1080p horinis (`hero_armor_leather_v2b`).
- **2026-12-08 — zone-wise radial fitting of the silhouette and re-centering of the limbs of armor (`soma_fit.py`, `soma_garment_fit.py`, `soma_export.py`, PR #2157):** on the user's note about the bagginess of `v2b`, a fitting of the posture of the hands and feet (`lbs_pose_arms(..., include_legs=True)`, `--canonical-run` / `--include-legs`) for the exact original `body_src`, weight update after cell transfer (`_resample_weights_from_body`), hard Kabsch `(R, t)` for metal clusters 3-step retracement of the inflection direction in `soma_pose_audit.py` and zone radial deflation of Tripo bubbles throughout the body (chest, V waist, hips, sleeves, pants and boots with pocket mobility in the armpit and saving 100% rivets / seams). On `ITAR_LEATHER_L` (`v3`), the waist is narrowed by `39,1 → 34,4 см`,  Z `32,9 → 25,8 см` chest, `+43,6 → +21,1 мм` sleeve, `+33,9 → +16,8 мм`,  `+27,6 → +13,6 мм`, `verify_garment` — `passed=True` (`rest_penetration_pct = 0,265%`, `Idle/HeadTurn60 = 0,21 мм`, `CombatHunch1H = 0,51 мм`, `FullSprint = 0,0 мм`, `max по 6 позам = 5,59 мм`), confirmed in 1080p (`hero_armor_leather_v3`).
- **2026-12-08 — installation of `hero-armor-leather-l` (`ITAR_LEATHER_L`, `v3`) into working content:** by the user's solution `ARMOR_LEATHER_L.MDM` and 4K PBR material `OWN_ARMOR_LEATHER_L.TGA` is installed from `content-staging/hero-armor-leather-l` to `~/.local/share/gothic-ai/content`, published on NAS (`play-content/current.json`, SHA `abb5d3c7…`, `849` files `matches_feed: true`) and recorded in `data/content/manifest.json` (`compare_install.py` code 0).

---

## 5. Sources and links within the project

- Current reports on bodies, clothing and skeleton:
  - [`reports/content/2026-11-hero-body/README.md`](../2026-11-hero-body/README.md) (`anatomy.md`, `naked-body.md`, `tripo.md`)
  - [`reports/engine/2026-11-modern-skeleton/README.md`](../../engine/2026-11-modern-skeleton/README.md)
  - [`reports/content/2026-11-clothing/README.md`](../2026-11-clothing/README.md) (`outfit-pilot.md`)
  - [`reports/content/2026-11-equipment-slots/README.md`](../2026-11-equipment-slots/README.md) (`fabrics-leathers.md`)
- Tool and engine code:
  - `character-tool/src/character_tool/body/{mpfb_body,mpfb_bake,outfit_build,rig_parts,twist_bones,mpfb_export,outfit_tiles,mpfb_write,rig_audit}.py`
  - `Jivat/common/graphics/mesh/{renderrig.h,renderrig.cpp,gltfskin.cpp,animretarget.h}`
  - `Jivat/common/graphics/{mdlvisual.cpp,drawbuckets.cpp,clothgpu.cpp}`
  - `Jivat/shader/materials/{vertex_process.glsl,main_gbuffer.frag}` and `Jivat/shader/lighting/{material_brdf.glsl,skin_brdf.glsl,wet_surface.frag}`
- External reference points (2025–2026): UE5 MetaHuman / DNA & RBF Pose-Space Correctives, SMPL-X, Kingdom Come: Deliverance 2 (Multi-layered armor and concealment masks), Marvelous Designer / CLO + Blender Cage Baking, Dual Quaternion Skinning (Kavan et al.), Charlie Sheen BRDF (Estevez & Kulla).
