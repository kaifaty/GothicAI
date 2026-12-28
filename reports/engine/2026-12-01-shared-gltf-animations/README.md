# Shared glTF animations, `BoneRole` retargeting and basic package `engine-core`

Date: 2026-12-01<br>
Layer: `platform` (`Jivat/common/graphics/mesh/animretarget.{h,cpp}`, `gltfskin.{h,cpp}`, `skeletonprofile.{h,cpp}`, `resources*.cpp`),  `assets/engine-core/animations/humanoid_base.json` package, `scripts/build_engine_core_assets.py` generators and `scripts/build_ashvale_world.py`.<br>
Related documents: [Architectural plan of RPG engine](../2026-11-30-standalone-rpg-engine/README.md#7-decisions-taken-2026-11-30-updated-2026-12-01), [Skeletal investigation](../2026-11-modern-skeleton/README.md), [Their characters](../../../docs/own-content-characters.md).

---

## 1. Goal

Complete the character stack Phase R5:
1. Give the engine native **retargeting animations between different skeletons `BoneRole`** to any skinning humanoid `.glb` (UE/MPFB, Mixamo, VRM/Godot, Blender, Quaternius – with any bone names, local axes, and the height and number of spinal bones of) the spine could play common clips from the external library (`.glb` or compact `.json`) without duplication of tracks in each model.
2. Put in an open system package [`assets/engine-core/animations/humanoid_base.json`](../../../assets/engine-core/animations/humanoid_base.json) (CC0 1.0, without binary `.glb` in git) **basic humanoid set of Action-RPG animations** (quiet step, run, jump/fall, 1H combo and side impacts with `DEF_OPT_FRAME`/`DEF_HIT_END`/`DEF_WINDOW`,  `T_1HPARADE_0` parrying, `T_1HJUMPB`/`T_1HDASH{B,L,R,F}` rebound/evasion, `T_STUMBLE*`,  `T_DEAD`/`S_DEAD` death, `T_DIALOGGESTURE_01`/`02` speech gestures on the layer 2).
3. Translate humanoids `ashvale_demo` to the general library `engine-core` (0 duplicate embedded clips in 6 models of people;  `ash_wolf.glb` four-legged wolf keeps his own clips and doesn't get humanoids).

---

## 2. Standard with numbers and other people's decisions

| System system | How retargeting decides | Principal numbers/formulas | Pitfalls |
|---|---|---|---|
| **Godot 4** (`SkeletonProfileHumanoid` + `RetargetModifier3D`) | Normalizes the initial and target postures to the overall semantic table of roles; transfers rotation through the global delta from the rest posture (`global_rest`) | Accuracy of matching bone orientation in identical rig `< 1e-4`; pelvic displacement `target_hip_h / source_hip_h` | Without alignment of the rest posture (`T-pose` vs `A-pose`, shoulder angle `35–45°`), the arms either stick out to the sides or fall into the chest |
| **VRM 1.0 (`VRMA`)** | Canonical T-position with world axes (`+Y` up, `+Z` forward), rotation transfer in character space + scaled vector `hips` | 15 mandatory + up to 40 optional bones; 0 copying raw translations of limbs | Copying local translations of non-pelvic bones breaks proportions (stretching arms/legs) |
| **UE5 IK Retargeter** | Transfer FK chains in character space + scaling root motion and pelvis by foot height | Bone length threshold for alignment of `> 1 см` direction, growth coefficient limitation `[0.4, 2.5]` | Missed intermediate bones (`clavicle`, `spine_02`, `twist`) break the child local rotation, if not to calculate the local matrix from the already retargeted world matrix of the target parent |

### Selected mathematics (in left-hand centimeter system Jivat)

All calculations are performed in the already given space `asset::ModelHierarchy` (left-sided system, centimeters;  `mkMatrix` conversion takes into account conjugation `asset::Quat(w, -x, -y, -z)`):

1. **Alignment of rest posture of the limbs (`T-pose` ↔ `A-pose`):**<br>
   For canonical segments with known offspring (`Left/RightUpperArm → LowerArm → Hand`, `Left/RightThigh → Calf → Foot`), single world bone vectors in bind position are calculated:
   $$\hat{d}_S[b] = \operatorname{norm}(p_S^{\text{bind}}[\text{child}] - p_S^{\text{bind}}[b]), \qquad \hat{d}_T[b] = \operatorname{norm}(p_T^{\text{bind}}[\text{child}] - p_T^{\text{bind}}[b])$$
   At non-degenerate length (`> 1 см`) and coal `< 95°` (`dot > -0.1`) the shortest world-wide turn $A[b] = \operatorname{shortestArc}(\hat{d}_T[b] \to \hat{d}_S[b])$. When matching rest- Pose $A[b] = I$.
2. **The world's delta of source rotation:**
   $$\Delta R_W[b](t) = G_S^{\text{anim}}[b](t) \cdot \left(G_S^{\text{bind}}[b]\right)^{-1}$$
3. **Topological bypass of the target skeleton (parent before offspring):**
   - For `BoneRole` matched bone $G_T^{\text{anim}}[b](t) = \Delta R_W[b](t) \cdot A[b] \cdot G_T^{\text{bind}}[b]$, local rotation relative to the parent's **calculated**:
     $$L_T^{\text{anim}}[b](t) = \left(G_T^{\text{anim}}[\text{parent}_T(b)](t)\right)^{-1} \cdot G_T^{\text{anim}}[b](t)$$
   - For unmatched intermediate bone (`clavicle`, `twist`, additional vertebra) $L_T^{\text{anim}}[u] = L_T^{\text{bind}}[u]$, and the world matrix is accumulating $G_T^{\text{anim}}[u] = G_T^{\text{anim}}[\text{parent}_T(u)] \cdot L_T^{\text{bind}}[u]$, so her descendant automatically compensates for the missing segment.
4. **Translational scale (`Root` and `Pelvis`):**
   - Coefficient of proportions $s_{\text{leg}} = \operatorname{clamp}(h_T^{\text{pelvis}} / h_S^{\text{pelvis}}, 0.4, 2.5)$ (at $h_S^{\text{pelvis}} < 5\text{ cm}$ take $1.0$).
   - Bones other than `Root` and `Pelvis` **always keep the target local bind broadcast** $t_T^{\text{bind}}[b]$ (no stretching of limbs).
   - For `Root` scaling up bind-positions (retains root motion step/run/avoidance proportional to leg length).
   - For `Pelvis`, the world delta is scaled relative to the bind posture and translated into the local space of the parent `Pelvis` (correctly transfers squat, breath and fall at the death of `T_DEAD` to the floor for a character of any height).

---

## 3. Engine audit and gaps

Checked against current code `origin/main`:
- **`SkeletonProfile` (`Jivat/common/graphics/mesh/skeletonprofile.{h,cpp}`):** already recognizes 46 roles (BIP01, UE/MPFB, Mixamo, VRM/Godot, quadrupeds,)but **trap**: `hasHumanoidLegs()` returns `true` and for the `ash_wolf.glb` (wolf his hind legs fall on the back of the wolf `Left/RightThigh..Foot`). A clear predicate of `SkeletonProfile::isHumanoid()` (`Pelvis + Head + hasHumanoidLegs() + Left/RightUpperArm + Left/RightLowerArm`) is needed to ensure that quadrupeds never pick up a humanoid packet.
- **`gltfskin.{h,cpp}`:** now can only read `.glb` with `skin` and mesh (`loadGltfSkinnedModel`), and sew aliases for 4 base states (`S_RUN`, `S_WALKL`, `S_RUNL`, `T_1HATTACK`). No animation-only `.glb` download (no smudge/skin), no download of a compact JSON animation package, and no retargeting between skeletons.
- **`AnimationSolver` + `MeleeDodge` + `TalkGestures`:**
  - close combat searches for `S_1HATTACK` / `T_1HATTACK` / `T_1HATTACKL` / `T_1HATTACKR` (with `OPTIMAL_FRAME`, `HIT_END`, `COMBO_WINDOW`), paring – `T_1HPARADE_0` (with `COMBO_WINDOW` = `defWindow`), rebound/evasion - `T_1HJUMPB`, `T_1HDASH{B,L,R,F}`, shaking - `T_STUMBLE`/`T_STUMBLEB`, death - `T_DEAD` → `S_DEAD`,  `T_DIALOGGESTURE_01`, `T_DIALOGGESTURE_02` (the 2 layer to keep your feet in the rack).
- **Rule git (`scripts/large_files.py`):**  `.glb` files are prohibited in git. The basic package in `assets/engine-core/animations/humanoid_base.json` is stored in the deterministically readable JSON (`format: 1`, `< 100 КиБ`, CC0 1.0,  `scripts/build_engine_core_assets.py`)is going to be built, and the engine itself supports **both-format** — `.json` and external `.glb` (for mods, Blender, Quaternius, Mixamo).
- **Switch and cache:**
  - `JIVAT_ANIM_RETARGET=0` (`AnimRetarget::setEnabled`) completely disables mixing and retargeting of shared libraries (return to embedded clips `.glb`).
  -  `meshes.json` adds an optional `"animations"` field: a string (path to `.glb`/`.json`), a path array, or `false` (rejection of a default library `engine-core`).
  - Libraries are cached in `Resources::animLibCache` – one parsing from disk on all NPC.

---

## 4. Acceptance criteria

1. **Mathematical and Cross-Skeleton Contracts (`gothic-gltf-skin-test`):**
   - Identical skeleton: retargeting reproduces original `mkMatrix(sample)` matrices with error `< 1e-4`.
   - Cross skeleton (Mixamo rotated and 2 vertebrae UE/MPFB 24 collarbone 3 vertebrae) `Head`, `LeftUpperArm`, `RightUpperArm`, `LeftThigh` reach the world’s target orientations with a `< 1e-3` error, bone lengths are not stretched.
   - `T-pose` ↔ `A-pose`: arm alignment translates T posture into a natural stand and does not wrap your hands in your chest.
   - Growth scale (`1.80 м` → `1.44 м`, $s = 0.80$): `Pelvis` and `Root` scale exactly in `0.80×`, local translations of the remaining bones preserve the bind length of the target skeleton.
   - Download both library formats: animation-only `.glb` (without mess/skin) and real-world `assets/engine-core/animations/humanoid_base.json`.
   -  `JIVAT_ANIM_RETARGET=0` switch, Failure on Broken Files, `SkeletonProfile::isHumanoid()` (`true` for BIP01/UE/Mixamo/VRM, `false` for Wolf).
2. **Live standalone game (`gothic-ashvale-demo-contract` + `scripts/check_ashvale_visual.py`):**
   - All 6 humanoids `ashvale_demo` are collected without built-in clips and automatically receive a full repertoire (`S_RUN`, `S_WALKL`, `S_RUNL`, `S_1HATTACK`, `T_1HATTACK`, `T_1HATTACKL`, `T_1HATTACKR`, `T_1HPARADE_0`, `T_1HJUMPB`, `T_1HDASHB/L/R/F`, `T_STUMBLE`, `T_DEAD`, `S_DEAD`, `T_DIALOGGESTURE_01/02`) from `assets/engine-core/animations/humanoid_base.json`, with active combat windows (`isAttackAnim()`, `isDefWindow()`).
   -  `ash_wolf.glb` wolf retains its 2 clip and doesn't get humanoids (`T_1HPARADE_0 == nullptr`).
   -  `strace` run on Ryzen (`0` calls to the  Gothic II) + `scripts/island.sh` (required for use  `platform`) + `scripts/check_ashvale_visual.py` (9/9 frames with visual posture check) + `SCENARIO=load_rewind` (0 regressions Gothic II).
3. **garda CI:** `large_files.py check` (0 `.glb`  git), `debt.py check` (0 growth) `engine_layers.py check` (0 violations), `scripts/check.py run`, green `tests`.
