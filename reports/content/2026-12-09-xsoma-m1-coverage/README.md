# Stage M1: X-SOMA Animation Pipeline & Khorinis Coverage Baseline

Date: 2026-12-13 (Stage M1 of the X-SOMA animation migration following M0 `PR #2169`).

## Goal

1. Measure real visible screen time of human animations in Khorinis (`NEWWORLD.ZEN`) via `JIVAT_ANIM_COVERAGE` to prioritize migration waves by actual player-visible impact rather than raw clip count (`1,035` clips in `HUMANS*.MSB`).
2. Establish a zero-`BIP01` offline export and packaging pipeline (`xsoma_export.py` + `xsoma_pack.py` + `xsoma_anim_coverage.py`) that converts Kimodo SOMA (`somaskel77` and `somaskel30` `.npz`) and BVH (100STYLE/LAFAN1) directly onto `HUM_RIG_SOMA.MDH` as native `animations/xsoma/*.json` / `.glb` sidecars.
3. Verify end-to-end in live Khorinis (`scripts/bench/xsoma-anim-coverage.bench`) that exported and packed native sidecars (`full_body` and `upper_body`) load cleanly without errors and shift telemetry from `legacy-bip01` to `xsoma-native`.

## Offline Pipeline (Stage M1)

- [`character-tool/src/character_tool/anim/xsoma_export.py`](../../../character-tool/src/character_tool/anim/xsoma_export.py) (symlinked at [`scripts/content/anim/xsoma_export.py`](../../../scripts/content/anim/xsoma_export.py)):
  - Accepts Kimodo `somaskel77` (77 joints), `somaskel30` (30 joints), and BVH (100STYLE/LAFAN1 via `bvh_to_soma.py`).
  - Solves directly onto `HUM_RIG_SOMA.MDH.json` with 2-bone ankle IK, Fritsch–Carlson monotone cubic time-warping (`--warp`), `--trim`, `--fps`, `--mirror`, `--root-motion keep|zero`, and subtree masking (`--mask upper_body --mask-root Spine1`).
  - Exports using the exact inverse of `gltf_skin_internal::gltfTrsToSample` (`t_m = [-px/100, py/100, pz/100]`, `q_xyzw = [-ax, ay, az, aw]`) into native format-1 `.json` (preserving arbitrary fps such as 30/60) or glTF 2.0 `.glb` (baked at 30 fps by `AnimRetarget::loadLibrary`), with end-timestamp nudging so `ceil(duration * fps) + 1 == frames`.
- [`character-tool/src/character_tool/anim/xsoma_pack.py`](../../../character-tool/src/character_tool/anim/xsoma_pack.py) (symlinked at [`scripts/content/anim/xsoma_pack.py`](../../../scripts/content/anim/xsoma_pack.py)):
  - Validates path safety (blocks path traversal), rejects any `BIP01*` tracks, validates bone names against `HUM_RIG_SOMA.MDH.json`, validates `STEM:ANI` keys against native base `*.MSB.json` (`--strict-keys`), copies clip files into `<content>/animations/xsoma/`, deterministically merges `gothic-xsoma-animations` v1 manifests, and supports `--remove` rollback.
- [`scripts/xsoma_anim_coverage.py`](../../../scripts/xsoma_anim_coverage.py):
  - Aggregates one or more `gothic-anim-coverage` v1 JSON dumps, filters human clips (`--humans-only`), classifies non-human skeletons as `monster` and human clips into migration waves, computes cumulative `legacy-bip01` coverage, and computes before/after diffs (`--compare`).
- Unit tests: [`scripts/tests/test_xsoma_anim_tools.py`](../../../scripts/tests/test_xsoma_anim_tools.py) (`4 passed`: `gltfTrsToSample` inverse roundtrip, `somaskel77`/`somaskel30`/GLB/warp/mask/timestamp rounding, pack/validate/BIP01/strict-keys/remove, coverage merge/classify/diff).

## Khorinis Coverage Baseline (`NEWWORLD.ZEN`)

Measured with [`scripts/bench/xsoma-anim-coverage.bench`](../../../scripts/bench/xsoma-anim-coverage.bench) on Mac (`BENCH_HOST=local`, `MOTION_MATCHING=1`, commit `dd9e549d5`, wall time `81 s`, `Worst events: none`). The route walks Market Square (including `T_DIALOGGESTURE_01`), Craftsmen Street, Harbour District, and a 1H melee skirmish against a bandit (`BDT_1013_BANDIT_L`). Raw outputs are stored locally outside git in `~/.local/share/gothic-ai/xsoma-m1-coverage/{baseline-mm1-full,pilot-mm1-full}/`.

- **Total visible time (all skeletons, 268 entries):** `19,226.11 s` (`165` human clips + `103` non-human/monster clips).
- **Total visible human time (`--humans-only`):** `8,146.64 s` (`244,397` visible frames) across `165` unique human clips (`164` `legacy-bip01` + `LOCOMATCH:locomatch`).

### Backend Breakdown (Humans)

| Backend | Visible time, s | Active time, s | Visible frames | Share, % |
| --- | ---: | ---: | ---: | ---: |
| `motionmatch` (Layer 2A, hero) | 55.868 | 55.868 | 1,676 | 0.69% |
| `xsoma-native` (Layer 2B) | 0.000 | 0.000 | 0 | 0.00% |
| `legacy-bip01` | 8,090.771 | 24,374.720 | 242,721 | 99.31% |

### Remaining `legacy-bip01` by Category (Humans)

| Category | Unique clips | Visible time, s | Share of legacy, % | Share of total, % |
| --- | ---: | ---: | ---: | ---: |
| `mobsi-routine` | 77 | 4,320.538 | 53.40% | 53.03% |
| `locomotion-legacy` | 23 | 2,579.883 | 31.89% | 31.67% |
| `item-overlay` | 22 | 731.373 | 9.04% | 8.98% |
| `combat-1h` | 22 | 390.574 | 4.83% | 4.79% |
| `other` | 4 | 35.802 | 0.44% | 0.44% |
| `combat-2h` | 7 | 18.601 | 0.23% | 0.23% |
| `dialog-gesture` | 4 | 9.034 | 0.11% | 0.11% |
| `reactions-acrobatics` | 3 | 3.199 | 0.04% | 0.04% |
| `combat-magic` | 2 | 1.767 | 0.02% | 0.02% |

### Top-35 Human `legacy-bip01` Clips (Pareto Distribution)

Strong Pareto concentration:
- **Top-4 clips** (`S_WALK`, `S_HGUARD`, `S_RUN`, `S_LGUARD`) = **53.43%** of all visible human legacy time.
- **Top-17 clips** = **80.24%**.
- **Top-30 clips** = **90.42%**.
- **Top-35 clips** = **92.79%** (Top-40 = **94.75%**).

| # | Key | Category | Visible, s | Evals | Share total, % | Cumul. legacy, % |
| ---: | --- | --- | ---: | ---: | ---: | ---: |
| 1 | `HUMANS:S_WALK` | `locomotion-legacy` | 1,401.744 | 46,660 | 17.21% | 17.33% |
| 2 | `HUMANS:S_HGUARD` | `mobsi-routine` | 1,093.750 | 39,926 | 13.43% | 30.84% |
| 3 | `HUMANS:S_RUN` | `locomotion-legacy` | 943.403 | 29,691 | 11.58% | 42.50% |
| 4 | `HUMANS:S_LGUARD` | `mobsi-routine` | 884.008 | 33,405 | 10.85% | 53.43% |
| 5 | `HUMANS:S_BENCH_S1` | `mobsi-routine` | 403.238 | 22,699 | 4.95% | 58.41% |
| 6 | `HUMANS:S_POTION_S0` | `item-overlay` | 212.668 | 8,229 | 2.61% | 61.04% |
| 7 | `HUMANS:T_1HSFREE` | `combat-1h` | 198.671 | 9,971 | 2.44% | 63.50% |
| 8 | `HUMANS:S_THRONE_S1` | `mobsi-routine` | 194.302 | 6,839 | 2.39% | 65.90% |
| 9 | `HUMANS:S_SIT` | `mobsi-routine` | 182.372 | 5,733 | 2.24% | 68.15% |
| 10 | `HUMANS:S_BAUMSAEGE_S1` | `mobsi-routine` | 142.301 | 7,140 | 1.75% | 69.91% |
| 11 | `HUMANS:S_RAKE_S1` | `mobsi-routine` | 138.834 | 4,340 | 1.70% | 71.63% |
| 12 | `HUMANS:T_PLUNDER` | `mobsi-routine` | 124.998 | 5,435 | 1.53% | 73.17% |
| 13 | `HUMANS:S_STOVE_S1` | `mobsi-routine` | 123.702 | 5,214 | 1.52% | 74.70% |
| 14 | `HUMANS:S_CHAIR_S1` | `mobsi-routine` | 120.431 | 7,835 | 1.48% | 76.19% |
| 15 | `HUMANS:S_BOOK_S1` | `mobsi-routine` | 115.736 | 10,294 | 1.42% | 77.62% |
| 16 | `HUMANS:T_POTION_RANDOM_1` | `item-overlay` | 111.265 | 4,829 | 1.37% | 79.00% |
| 17 | `HUMANS:S_MEAT_S0` | `item-overlay` | 100.869 | 3,481 | 1.24% | 80.24% |
| 18 | `HUMANS:S_REPAIR_S1` | `mobsi-routine` | 96.002 | 6,341 | 1.18% | 81.43% |
| 19 | `HUMANS_1HST2:S_1HWALK` | `combat-1h` | 87.269 | 3,372 | 1.07% | 82.51% |
| 20 | `HUMANS_RELAXED:S_WALKL` | `locomotion-legacy` | 73.269 | 2,857 | 0.90% | 83.41% |
| 21 | `HUMANS:S_FOODHUGE_S0` | `item-overlay` | 65.966 | 2,466 | 0.81% | 84.23% |
| 22 | `HUMANS_BABE:S_WALKL` | `locomotion-legacy` | 65.799 | 2,375 | 0.81% | 85.04% |
| 23 | `HUMANS:R_CHAIR_RANDOM_3` | `mobsi-routine` | 65.764 | 6,121 | 0.81% | 85.86% |
| 24 | `HUMANS:R_CHAIR_RANDOM_4` | `mobsi-routine` | 62.904 | 5,422 | 0.77% | 86.63% |
| 25 | `HUMANS:S_BSSHARP_S1` | `mobsi-routine` | 61.467 | 4,597 | 0.75% | 87.39% |
| 26 | `HUMANS:S_JOINT_S0` | `item-overlay` | 53.366 | 2,370 | 0.66% | 88.05% |
| 27 | `HUMANS:S_BROOM_S1` | `mobsi-routine` | 52.035 | 2,764 | 0.64% | 88.70% |
| 28 | `HUMANS:S_BSFIRE_S1` | `mobsi-routine` | 48.000 | 4,860 | 0.59% | 89.29% |
| 29 | `HUMANS:T_LGUARD_CHANGELEG` | `mobsi-routine` | 47.134 | 2,162 | 0.58% | 89.87% |
| 30 | `HUMANS:T_MEAT_RANDOM_1` | `item-overlay` | 44.303 | 1,777 | 0.54% | 90.42% |
| 31 | `HUMANS_MILITIA:S_WALKL` | `locomotion-legacy` | 42.434 | 1,746 | 0.52% | 90.94% |
| 32 | `HUMANS:R_CHAIR_RANDOM_2` | `mobsi-routine` | 38.501 | 3,293 | 0.47% | 91.42% |
| 33 | `HUMANS_1HST2:S_1HRUN` | `combat-1h` | 37.900 | 1,994 | 0.47% | 91.89% |
| 34 | `HUMANS:T_HGUARD_LOOKAROUND` | `mobsi-routine` | 37.295 | 1,978 | 0.46% | 92.35% |
| 35 | `HUMANS:T_JOINT_RANDOM_1` | `item-overlay` | 35.966 | 1,629 | 0.44% | 92.79% |

## Live End-to-End Pilot Verification

Two test clips were exported directly from real Kimodo `.npz` samples (`somaskel77` and `somaskel30`) without `BIP01` retargeting, packed with `xsoma_pack.py --strict-keys`, and run through `xsoma-anim-coverage.bench` (`pilot-mm1-full`, wall time `118 s`, `Worst events: none`):

1. `HUMANS:T_DIALOGGESTURE_01` (`upper_body`, `mask_root: Spine1`, 54 bones, 30 fps, exported from 77-joint `somaskel77`).
2. `HUMANS:S_HGUARD` (`full_body`, `loop: true`, `root-motion: zero`, 66 bones, 30 fps, exported from 30-joint `somaskel30`).

### Before vs. After (`xsoma_anim_coverage.py --humans-only --compare`)

| Metric | Baseline (`baseline-mm1-full`) | Pilot (`pilot-mm1-full`) | Delta |
| --- | ---: | ---: | ---: |
| `motionmatch` share | 0.69% | 0.67% | -0.02% |
| `xsoma-native` share | 0.00% | **0.76%** | **+0.76%** |
| `legacy-bip01` share | 99.31% | 98.58% | -0.73% |
| `HUMANS:S_HGUARD` (`xsoma-native`) | 0 evals (0.000 s) | **2,896 evals (60.727 s visible / 211.795 s active)** | switched on X-SOMA rigs |
| `HUMANS:T_DIALOGGESTURE_01` (`xsoma-native`) | 0 evals (0.000 s) | **30 evals (1.000 s visible)** | switched on hero over Layer 2A |
| Runtime load errors / warnings | 0 | 0 (`loaded 1 clips` × 2) | clean |

### Key Architectural Finding for M2+

In `pilot-mm1-full`, `HUMANS:S_HGUARD` split into `60.727 s` (`xsoma-native`) and `1,034.487 s` (`legacy-bip01`), and `HUMANS:T_DIALOGGESTURE_01` split into `1.000 s` (`xsoma-native`, hero) and `2.234 s` (`legacy-bip01`, other NPCs). This reflects the active `render-rigs.json` roster: only actors wearing `HUM_RIG_SOMA.MDH` bodies/armors execute `xsoma-native`, while NPCs still on original `BIP01` meshes seamlessly stay on `legacy-bip01`. As SOMA-X body/armor remasters expand to more NPC guilds (and as NPC locomotion adopts Layer 2A), every migrated `animations/xsoma/` sidecar activates automatically with zero re-export.

## Recommended Migration Waves (M2–M4)

1. **Wave M2 — Hero & Guard Core + Idle/Standing/Overlays (~55% of legacy screen time once rigs are SOMA-X):**
   - Stationary idles & guards: `S_WALK`, `S_RUN`, `S_HGUARD`, `S_LGUARD`, `T_HGUARD_LOOKAROUND`, `T_LGUARD_CHANGELEG`, `T_STAND_2_HGUARD`, `T_HGUARD_2_STAND`.
   - `upper_body` dialog gestures (`T_DIALOGGESTURE_01..20`) and item overlays (`S_POTION_S0`, `T_POTION_RANDOM_1`, `S_MEAT_S0`, `T_MEAT_RANDOM_1`, `S_FOODHUGE_S0`, `S_JOINT_S0`, `S_TORCH`).
2. **Wave M3 — Combat (`1H` / `2H` / Bow / Magic):**
   - `HUMANS`, `HUMANS_1HST1`, `HUMANS_1HST2` stances, combos, parries, dodges (`T_1HSFREE`, `S_1HWALK`, `S_1HRUN`, `T_1HATTACKL/R`, `T_1HPARADE_*`, `T_1HROLL*`), then `2H` and ranged/magic.
3. **Wave M4 — MobSI Routines & Sitting/Workstations (~25% of city screen time):**
   - Seating (`S_BENCH_S1`, `S_CHAIR_S1`, `R_CHAIR_RANDOM_2..4`, `S_THRONE_S1`, `S_SIT`) and workshops (`S_BAUMSAEGE_S1`, `S_RAKE_S1`, `S_STOVE_S1`, `S_BOOK_S1`, `S_REPAIR_S1`, `S_BSSHARP_S1`, `S_BROOM_S1`, `S_BSFIRE_S1`, `S_CAULDRON_S1`, `S_BSANVIL_S1`, `T_PLUNDER`).
