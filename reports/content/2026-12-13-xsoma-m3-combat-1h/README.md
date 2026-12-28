# Stage M3: Native X-SOMA Wave 3 (1H Melee Combat across All 3 Skill Tiers)

Date: 2026-12-14 · Status: **Accepted & installed (2026-12-14)** (installed in `~/.local/share/gothic-ai/content/animations/xsoma/`, layered on top of accepted Wave M2 `33` clips = `68` total clips; registered in [`data/content/manifest.json`](../../../data/content/manifest.json) under `components.xsoma-animations-wave-m3`, `compare_install.py` exit `0`).

## Approach: Video-Reference RGB MoCap (`GEM-X` → `SOMA-77`)

An earlier pure text-to-motion Kimodo Wave M3 candidate diverged too far from original Gothic stances and sword choreography. To preserve unmistakable Novice / Fighter / Master silhouettes and strike trajectories without manual per-frame keyframing, Wave M3 uses an offline **video-reference RGB MoCap** pipeline on `ryzen-win` (`RTX 3080`, `toyxyz_RGBMocap` + NVIDIA `GEM-X` → `SOMA-77`):

1. **Reference capture (angle matched to motion axis):**
   - Stationary stances, slashes, parries, and combat strafes (`T_1HRUNSTRAFEL/R` across all 3 tiers) were recorded from a sunlit sword-side front-3/4 fixed camera (`-35°`, constant `--yaw-deg 162.0`).
   - Forward/backward traveling animations (`S_1HATTACK` × 3 tiers, `T_1HJUMPB` × 3 tiers) were recorded from a **lateral side-3/4 camera (`-75°`, constant `--yaw-deg 122.0`)** on open harbour pier `NW_CITY_HABOUR_12` so longitudinal travel moves across screen-X rather than compressing into monocular depth.
   - `HUMANS:T_1HSFREE` (sword training kata) was recorded for its **full `30.1 s` duration** on `NW_CITY_HABOUR_12` (`cam follow 430 135 -35`, `cam hold`).
2. **3D human reconstruction (`GEM-X` → `SOMA-77`):**
   - Stationary clips and strafes use `GEM-X` with motion correction (`--gemx-smoothing normal --correction --preset normal --mode flat --auto-floor --foot-lock --knee-pin`).
   - Airborne jump-backs (`T_1HJUMPB`), forward combo chains (`S_1HATTACK`), and full-body `T_1HSFREE` use raw uncorrected `GEM-X` SOMA-77 output (`gemx-v4-raw`) so `--auto-floor` does not flatten genuine foot lift (`12–23 cm` airborne hop on `T_1HJUMPB`, `20–23 cm` steps on `T_1HSFREE`).
3. **Direct `HUM_RIG_SOMA` export with zero-slide grounding & exact weapon alignment (`xsoma_export.py`, zero `BIP01`):**
   - **Zero-slide stationary grounding (`--stabilize-stance --root-motion hips` + manifest `root_motion.enabled: false`):** removes monocular rigid-body planted-foot XZ drift (`cumsum` of contact-weighted support-foot velocity) and keeps `Root XZ = 0.0 cm` while moving authentic pelvis weight transfer into `Hips` local XZ. Eliminates `hasMoveTr` floor sliding on all stances, slashes, and parries.
   - **Full-body `layer > 1` X-SOMA support (`mdlvisual_xsoma.cpp`, `pose.cpp`):** `HUMANS:T_1HSFREE` is `layer=2` full-body (`33` nodes including `BIP01` + legs) in `HUMANS.MSB`. Extending `MdlVisual` and `Pose` to allow `layer > 1` `FullBody` X-SOMA sidecars restores full-body lunges, wide stances, pivots, and `127 cm` footwork in `T_1HSFREE` (`plant_slide = 0.37 cm/frame` after `--stabilize-stance`).
   - **Exact grip & blade alignment (`--grip-right-hand --relax-left-hand --match-weapon-ref`):** anatomical closed-fist sword grip + `65%` forearm pronation twist split onto `RightForeArm` around the exact `RightForeArm→RightHand` axis (`0.0 mm` wrist/elbow drift, `<0.01°` `ZS_RIGHTHAND` blade match).
   - **Matched root travel:** airborne `T_1HJUMPB` / `T_1HPARADEJUMPB` preserve Gothic's exact `-124..127 cm` dodge distance (`--match-root-ref`) while feet are off the ground; `T_1HSFREE`, `S_1HATTACK`, and `T_1HRUNSTRAFEL/R` keep their own 1:1 `GEM-X` stride travel (no artificial root stretching).

## Scope (35 Native X-SOMA 1H Clips on `HUM_RIG_SOMA.MDH`)

Covers core 1H melee combat across all three Gothic skill overlays (`HUMANS` Novice, `HUMANS_1HST1` Fighter, `HUMANS_1HST2` Master) while preserving the already-accepted `one-handed-dodges` (`T_1HDASH*`, `T_1HROLL*`, `T_1HROLLHEAVY*`). Packed via `xsoma_pack.py --strict-keys` over Wave M2 (`68` total clips, `0` warnings):

1. **Idle Ready Stances (3 looping clips; also cover `S_1HWALK` aliases via `HUMANS*.MSB`):**
   - `HUMANS:S_1HRUN` (`1.97 s`), `HUMANS_1HST1:S_1HRUN` (`4.50 s`), `HUMANS_1HST2:S_1HRUN` (`2.07 s`) — `full_body`, `loop: true`, `root_motion.enabled: false`, `seam: 0.00°`.
2. **Full-Body Sword Training Drill (1 clip):**
   - `HUMANS:T_1HSFREE` (`full_body` on `layer=2`, `loop: false`, `30.07 s` / `903` frames, matching `HUMANS.MSB` `30.1 s` `next=""` with full leg work & `--stabilize-stance`) — `#7` overall legacy human clip in Khorinis (`198.96 s`).
3. **Left/Right Directional Slashes (6 clips, `root_motion.enabled: false`):**
   - Novice: `HUMANS:T_1HATTACKL`, `HUMANS:T_1HATTACKR` (`1.17 s`).
   - Fighter: `HUMANS_1HST1:T_1HATTACKL`, `HUMANS_1HST1:T_1HATTACKR` (`0.93–0.97 s`).
   - Master: `HUMANS_1HST2:T_1HATTACKL`, `HUMANS_1HST2:T_1HATTACKR` (`0.73–0.77 s`).
4. **Forward Combo Chains & Running Slash (4 clips):**
   - `HUMANS:S_1HATTACK` (`1.57 s`), `HUMANS_1HST1:S_1HATTACK` (`5.57 s`), `HUMANS_1HST2:S_1HATTACK` (`4.53 s`) — `full_body`, lateral `-75°` capture + `--stabilize-stance`.
   - `HUMANS:T_1HATTACKMOVE` (`upper_body`, `Spine1`, `1.13 s`).
5. **Parries (9 clips = 3 variants × 3 tiers, `root_motion.enabled: false`):**
   - `{HUMANS,HUMANS_1HST1,HUMANS_1HST2}:T_1HPARADE_0`, `T_1HPARADE_0_A2`, `T_1HPARADE_0_A3` (`0.57 s`).
6. **Airborne Jump-Back & Parry Jump-Back (6 clips, `-124.4..127.1 cm` backward dodge):**
   - `{HUMANS,HUMANS_1HST1,HUMANS_1HST2}:T_1HJUMPB`, `T_1HPARADEJUMPB` (`0.57 s`, lateral `-75°` raw airborne hop).
7. **Combat Strafes across All 3 Tiers (6 clips, `loop: true` matching `MSB` `next`, `182–200 cm` 1:1 lateral stride):**
   - `{HUMANS,HUMANS_1HST1,HUMANS_1HST2}:T_1HRUNSTRAFEL`, `T_1HRUNSTRAFER` (`0.73 s`; also cover `T_1HWALKSTRAFEL/R` aliases).

## Engine, Tooling & Bench Updates

- [`Jivat/common/graphics/mdlvisual_xsoma.cpp`](../../../Jivat/common/graphics/mdlvisual_xsoma.cpp) & [`Jivat/common/graphics/mesh/pose.cpp`](../../../Jivat/common/graphics/mesh/pose.cpp): support `layer > 1` `FullBody` X-SOMA sidecars (such as `HUMANS:T_1HSFREE`) overriding the lower base layer instead of forcing `upper_body` truncation.
- [`Jivat/common/graphics/mesh/xsoma_pose.cpp`](../../../Jivat/common/graphics/mesh/xsoma_pose.cpp): strip already-consumed root motion (`hasMoveTr` / `cancelVerticalRootMotion`) *before* `blend.drive()` in `XsomaPose::evaluateXsomaClip`, eliminating the `127 cm` backward teleport / forward slide and `IK=0` dropout that previously occurred during blend-in when transitioning from a root-motion clip (`T_1HJUMPB`, `T_1HRUNSTRAFEL/R`, `S_1HATTACK`, `T_1HSFREE`) back into a stationary clip (`S_1HRUN`).
- [`character-tool/src/character_tool/anim/xsoma_export.py`](../../../character-tool/src/character_tool/anim/xsoma_export.py): added direct `GEM-X` loader (`_load_gemx_soma`), `--yaw-deg`, `--grip-right-hand`, `--relax-left-hand`, `--match-weapon-ref`, `--match-root-ref`, `--stabilize-stance`, and `--root-motion hips`.
- [`character-tool/src/character_tool/anim/xsoma_pack.py`](../../../character-tool/src/character_tool/anim/xsoma_pack.py): skip macOS AppleDouble `._*.MSB.json` metadata files when scanning `_load_msb_keys`.
- [`scripts/tests/test_xsoma_anim_tools.py`](../../../scripts/tests/test_xsoma_anim_tools.py): added unit tests for GEM-X yaw + grip, `ZS_RIGHTHAND` weapon-socket matching with 0 mm wrist drift, and `--stabilize-stance` + `--root-motion hips` (`7/7` passing).
- [`scripts/bench/xsoma-m3-combat-1h.bench`](../../../scripts/bench/xsoma-m3-combat-1h.bench): Wave M3 A/B 1H combat showcase bench covering Novice, Fighter (with held-key strafes), Master, dedicated `m3_1h_sfree` (`11.6 s` sword drill), and live duel.

## Verification Results

### 1. Paired Showcase A/B (`xsoma-m3-combat-1h.bench`, `MOTION_MATCHING=0`, 1280×720)

All `68` sidecars (Wave M2 `33` + Wave M3 `35`) loaded with zero warnings; `22` distinct 1H clips switched directly to `xsoma-native` (`HUMANS*` visible X-SOMA clip-layer share rose `+1.12 pp`: `0.84%` → `1.96%`). **`Worst events: none` across all 5 segments**, **`IK on 100%`** across Novice, Fighter, Master, and `T_1HSFREE`, zero world sliding during all stationary stances/slashes/parries, and zero post-jump-back teleportation:

| Segment | Old (`legacy-bip01`) `anim pop` p99 / max | New (`xsoma-native` GEM-X v5) `anim pop` p99 / max | New `IK on %` | New `contact` p90 / max | Old events | New events |
| --- | ---: | ---: | ---: | ---: | --- | --- |
| `m3_1h_novice` | 24.6 / 64.8 cm | **0.0 / 0.0 cm** | **100%** | 0.0 / 0.1 cm | `anim_pop 2` | **none** |
| `m3_1h_fighter` | 50.9 / 88.9 cm | **0.0 / 0.0 cm** | **100%** | 0.0 / 0.0 cm | `anim_pop 7` | **none** |
| `m3_1h_master` | 68.9 / 85.8 cm | **0.0 / 0.0 cm** | **100%** | 0.0 / 0.1 cm | `anim_pop 7` | **none** |
| `m3_1h_sfree` | 16.9 / 18.7 cm | **0.0 / 0.0 cm** | **100%** | 0.0 / 0.1 cm | none | **none** |
| `m3_1h_duel` | 31.0 / 34.6 cm | **0.0 / 0.1 cm** | 90% | 0.0 / 0.0 cm | `anim_pop 6` | **none** |

### 2. Live Khorinis Coverage (`xsoma-anim-coverage.bench`, `MOTION_MATCHING=1`, `NEWWORLD.ZEN`)

Compared against [M1 baseline](../2026-12-09-xsoma-m1-coverage/README.md) (`baseline-mm1-full` vs `khorinis-gemx-v4`, **`Worst events: none`**):

- **Cumulative X-SOMA human clip-layer coverage:** `0.69%` → **`2.98%`** (`2.39%` `xsoma-native` clip-layer + `0.60%` `motionmatch`; `2.69%` frame-deduplicated).
- **Newly active native 1H clips in Khorinis:** `HUMANS:T_1HRUNSTRAFEL` (`2.33 s`), `HUMANS:S_1HATTACK` (`1.60 s`), `HUMANS:S_1HRUN` (`1.37 s`), `HUMANS:T_1HATTACKMOVE` (`1.20 s`), alongside live melee hit registration (`BDT_1013_BANDIT_L` → `PC_HERO`, `1` hit, `8.0` net damage) and all Wave M2 clips.

### 3. Visual Review (`move-principles` Checklist)

Reviewed 12 fps jump-back landing filmstrips (`compare-m3-v5/jumpb_m3_1h_{novice,fighter,master}_v5.jpg`), dense 1.8 fps side-by-side contact sheets, and the full `1920×540` Before/After comparison video (`xsoma_m3_gemx_v5_before_after.mp4`, `36.2 s`, `18.8 MB`):

| # | Principle | Verdict | Notes |
| ---: | --- | --- | --- |
| 1 | Support & Foot stability | Yes | Zero world sliding during all stationary stances, slashes, and parries; smooth airborne hop and rock-solid teleport-free landing on `T_1HJUMPB`/`T_1HPARADEJUMPB`; athletic running strides on Fighter `T_1HRUNSTRAFEL/R` (`contact p90/max = 0.0 / 0.0–0.1 cm`, **`IK on 100%`** on all 4 showcase segments). |
| 2 | Weight & Arcs | Yes | Frame-for-frame synchronized Gothic skill-tier tempo across Novice, Fighter, and Master; `T_1HSFREE` now has full-body lunges, wide leg stances, pivots, and overhead cuts matching original Gothic (`speed 45 cm/s` vs legacy `42 cm/s`). |
| 3 | Silhouette, Grip & Gothic fidelity | Yes | Recognizable Novice squared guard, Fighter mid guard, and Master sideways low-sword stance; closed-fist grip and exact `ZS_RIGHTHAND` blade orientation across all clips with zero floor clipping. |
| 4 | Loop seams & Repeatability | Yes | All 3 looping stances (`S_1HRUN` × 3 tiers) have `0.00°` seam; `T_1HSFREE` is full `30.07 s` `loop: false` (`full_body`), matching `HUMANS.MSB`. |

## Local Artifacts (Outside Git)

- Full 4-segment side-by-side comparison video (`1920×540`, `36.2 s`, `18.8 MB`): `~/.local/share/gothic-ai/xsoma-m3-gemx/compare-m3-v5/xsoma_m3_gemx_v5_before_after.mp4`, plus per-segment `m3_1h_{novice,fighter,master,sfree}_ba.mp4`.
- Staged candidate content package: `~/.local/share/gothic-ai/xsoma-m3-gemx/content-v4/animations/xsoma/` (`68` clips = M2 `33` + M3 `35` + `manifest.json`).
- Raw & corrected `GEM-X` `SOMA-77` outputs: `~/.local/share/gothic-ai/xsoma-m3-gemx/{gemx-out-v2,gemx-m3,gemx-v4,gemx-v4-raw}/` (mirrors on `ryzen-win:D:\gothic-ai\xsoma-m3-gemx\{proj-v2,proj-m3,proj-v4}\`).
- Bench captures & sheets: `~/.local/share/gothic-ai/xsoma-m3-gemx/{showcase-old-v4,showcase-gemx-v5,khorinis-gemx-v4}/`.
