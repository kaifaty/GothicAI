#  `ClothGpu` live binding (in the world armor cloaks and robes NPC)

Development of the 2 phase from [`docs/physics-fx-architecture.md`](../../../docs/physics-fx-architecture.md).

## 1. Goal

Make sure that GPU-woven [`ClothGpu`](../../../Jivat/common/graphics/clothgpu.h) worked in a live game automatically, without poster teams:

- Paladins, Fire and Water magicians, Xardas, Seekers, militia officers, dragon hunters, guards of the Ring of Water, nobility (governor, judge, rich citizens), heavy mercenaries and hero in the wearing the appropriate armor automatically receive a physical GPU-coat, fixed on the shoulders and flowing 8 capsules of the skeleton (torso, pelvis, hips, shins, shoulders) + floor plane.
- Peasants, ordinary citizens, novices, bandits and characters without armor do not receive cloaks – the visual hierarchy and spirit are preserved Gothic 2.
- The flags and sails of the world from [`data/cloth-world.csv`](../../../Jivat/data/cloth-world.csv) and [`data/cloth-vobs.csv`](../../../Jivat/data/cloth-vobs.csv) are already served by the existing `ClothVisual` layer with their original textures – no need to duplicate them with synthetic rectangles.

## 2. Standards and engineering parameters

- **Orientation of anchorage:**  Gothic local axis `+Z` character after `rotateOY(90 - degrees)` looks at `fwd = (cos(yaw), 0, sin(yaw))`, `right = (sin(yaw), 0, -cos(yaw))`. If render shoulder bones (`LeftUpperArm`, `RightUpperArm`) are available, the base of the shoulder fastener is further aligned along the shoulder line so that the cloak does not lag behind when turning the body.
- **Profiles of armor (`common/graphics/clothgpu_armor.h`, layer `platform`):**
  Comparison by `visual_change` and armor symbol (`ITAR_*` / `ARMOR_*`, register independent):
  - `PAL_H` / `PAL_M` / `PAL_SKELETON` → purple-gold `HeroCape` (Paladin cloak);
  - `KDF_H` / `KDF_L` → alo-gold `SilkCape` (Fire Magician);
  - `KDW_H` / `KDW_L` → sapphire-Silver `SilkCape` (Water Magician);
  - `XARDAS` / `DEMENTOR` → coal-black `HeavyCape` with dark purple border;
  - `MIL_M` → dark red half-cloak of a militia officer (`HeroCape`, 96 cm);
  - `DJG_H` / `DJG_M` → dark Graphite `HeavyCape` of a Dragon Hunter;
  - `RANGER` → coniferous turquoise `HeavyCape` Water Rings;
  - `GOVERNOR` / `JUDGE` / `VLK_H` → burgundy-gold `SilkCape` nobility;
  - `SLD_H` → dark blue `HeavyCape` of a heavy mercenary.
- **Scaling and budgeting:**
  - Active zone around the observer (hero): `≤ 75 м` (`ClothGpuCfg::FadeEndM`), hard ceiling `128` car-cloaks at the same time (the rest of the slots from 512 are free for test benchs and mods).
  - Bypass only on the ready-made compact list `wobj.npcNearList()` + `player()` — O (near NPC), in Khorinis is usually 10–35 person, `< 20 мкс` CPU per frame.
  - When you die, ragdoll, swim, remove your armor, care for `75 м` or turn off the `[INTERNAL] clothGpu=0` / `JIVAT_CLOTH_GPU=0` slot is released automatically (`0 Б` and `0 мс` in simple).
  - Elemental connection: with active `ElementalField`, each live cloak receives `frost`/`burn` from a cell under NPC (in addition to pixel/top reading `EnvField` in shader `cloth_gpu_sim.comp`).

## 3. Acceptance procedure

1. **Contracts (`gothic-clothgpu-test`):**
   - Classification of `ClothGpuCfg::matchArmorCape` armor (all 9 factional profiles + exclusion of peasants, townspeople, novices, bandits and empty string).
   - Correctness of the base of the fastening on `yaw`  0°/90°/180°/270° (`fwd = (cos, 0, sin)`).
2. **Live visual check on the Mac Metal (`NEWWORLD.ZEN`):**
   - **Xardas Tower (`NEWWORLD.ZEN` start):** xardas automatically has a black cloak of necromancer without poster commands (`live_capes >= 1`).
   - **Upper Quarter / Khorinis Town Hall (Lord Hagen Paladins / Paladins at the Gate):** live purple-gold cloaks on paladins in motion and in the wind, checking the shutdown of `clothgpu off` → `0` cloaks, turning on → recovery.
   - **Hero in Armor Paladin (`ITAR_PAL_H`) / Fire Magician (`ITAR_KDF_H`):** automatic change of color and fabric of the cloak when changing equipment.
3. **Integration:** `engine-platform-link`, `engine-rpg-link`, `scripts/check.py run`, `debt.py check`, `engine_layers.py check`, `scripts/island.sh`  Ryzen, `SCENARIO=load_rewind` on Mac, green CI `tests`.

## 4. Results of the audits (2026-12-03)

- `gothic-clothgpu-test`: **147 passed, 0 failed** (all 9 factional profiles of armor/robe, exclusion of peasants/townsmen/obedients/bandits/dresses, orthogonal basis `basisFromYaw`).
- `engine-platform-link` (`25` objects) and `engine-rpg-link` (`26` objects) Engine layer guard (`504 platform / 319 RPG`): Pure.
- Live bench in `NEWWORLD.ZEN` on Mac Metal (`1280×720`, `.bench-out/clothgpu-live-run2/`):
  - Xardas Tower at Launch (`run1`): `live_capes = 1` (Xardas's car-cloak without test bench commands), `sim_us = 5 мкс`.
  - Khorinis Market: Hero in `ITAR_PAL_H` (paladin, running), `ITAR_KDF_H` (fire magician) and `ITAR_KDW_H` (water magician) - instant automatic change of cut and palette of the cloak, `sim_us = 4–6 мкс`.
  - Upper Quarter Town Hall (Lord Hagen): **`14` live-coat** (`1 712` vertices, `2 824` triangle) **`5–6 мкс` CPU**; hero in Peasant Clothes (`ITAR_BAU_L`) takes off clean.
  - Disable switch `clothgpu off` → `live_capes = 0`, `active_cloths = 0`, `sim_us = 0 мкс`; `clothgpu on` → instant `14` Recovery of Cloaks.

![Hero in heavy armor paladin running through the market Khorinis - automatic crimson-gold cloak](01_hero_paladin_cape.jpg)

![The hero in the highest robe of the fire magician is an automatic alo-gold silk cloak](02_hero_fire_mage_cape.jpg)

![The hero in the highest robe of the magician Water - automatic sapphire silk cloak](03_hero_water_mage_cape.jpg)
