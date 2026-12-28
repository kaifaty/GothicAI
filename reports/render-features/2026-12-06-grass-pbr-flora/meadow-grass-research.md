# Study: shape, height, density and composition of grass in the clearing and in the forest

Date: 2026-12-06<br>
Branch: `feat/grass-pbr-flora`

## 1. Botanical standard (Central European nature, numbers)

| Parameter | Solar unstripped clearing/meadow | Trail/grazing/sideway | Shady forest (under the canopy) |
|---|---:|---:|---:|
| **Escape density at 1 m²** | **1 000 – 4 500** (*Poa pratensis* 2–5k, *Festuca* 1,5–4k, *Dactylis* 1–3k) | **800 – 2 500** | **10 – 150** thick-crown; **300 – 1 000** window-light |
| **Root grouping** | Micro-kids / sockets on **5–25 single-point `Ø 3–12 см`**, fan out | Tight little jackets | Separate loose islets-curtinas, between them moss / fall |
| **Breadth of sheet (mm)** | **1,5 – 6,0 mm** (*F. rubra* 0,5–1,5; *P. pratensis* 1,5–4; *F. pratensis* 3–6; *D. glomerata* 4–10) | **1,5 – 4,0 mm** | **3 – 10 mm** (the stains and sedges are wider, softer and more staining) |
| **Height of tiers (see para)** | 1) Rattle/moss **0–4 cm**<br>2) Undercoat, clover, sockets **5–15 cm**<br>3) Primary grass canopy **20–45 cm**<br>4) Flowering stalks/broomstick: **45–90 cm** | **5 – 20 cm** | **5 – 25 cm** shadowy; **40–100 cm** sun-light |
| **Height: width** | **40:1 – 120:1** | **25:1 – 60:1** | **20:1 – 45:1** |
| **Consistency composition** | **60–75% cereal** (3–5 species + broomsticks) + **25–40% grass-fed** (clover, plantain, yarrow, chamomile, buttercup, dry rags) | 50% grains + 50% clover/earth | 20–40% soft cereals + 60–80% ferns, moss, broadleaf grasses, plough |

## 2. How to solve this problem in modern AAA (KCD II, RDR2, UE5, Ghost of Tsushima)

- **Density gap (`320/м²` vs `3 000/м²`):** render 3 000 single-piece m² impossible budgeted `< 1,5 мс`. AAA so we solve it in three ways:
  1. **Micro-kidneys (clumping/rosettes):** stems do not stand alone every 4–6 cm, and gather in **lens-bundles 5–12 stem** from a compact root (`Ø 3–8 см`) fan outwards - between the bundles remain natural lumens, closed by a substrate and grass.
  2. **Multilayer (grains + broad-leaved lower tier + 3D flowers + rare high broomsticks):** in KCD II / RDR2 ~30–40% visual realism of the field is **broadleaf** (clover plantain) + **3D-flower-florescence** + **rare high cereal broomsticks (45–75 cm)**, catching the golden counterlight over the grass carpet.
  3. **The compromise of width:** density ~300–500 single-handed stems/m² play-width form **4–10 mm** (iv *Ghost of Tsushima* 5–15 mm 83k grass-film;  UE5 8–20 mm on cards).

## 3. Audit of our engine (`Jivat`) against the benchmark

Coded `grassplace.h`, `grassparams.h`, `grassauto.h`, `grasspatch.cpp`, `grass_blade.glsl`, `grass.vert`:

| Indicator | Now in Jivat | Conclusion / What is hindering photorealism |
|---|---|---|
| **Grid and density** | `NodeStep = 4 см` (`625 узлов/м²`), `BladesPerM2 = 320`. Meadow: **~240–400/m²** (in heaps up to ~550), forest: **~180–260/m²**. | V 4–10less than reality; single blades of grass every 4–6 cm without micro-bundles read like "a rare brush". |
| **Bundling in bundles** | `TuftStep = 75 см` (large curtains 0,75 m), maximum tightening `pull` ~65% (on the `fine` ~30%). **No `Ø 3–8 см` micro sockets.** | **Gap №1:** on macro frames (`east_forest_low`, `meadow_macro_close`) blades of grass stand single stems in 4–6 cm from each other, and not bundles of fans from one stone. |
| **Height** | `Meadow`:  `22 см` base (basic weight `12–28 см`, with 4-tiered `grass_blade.glsl` `6–38 см`, in rare bumps up to `55 см`). `Forest`: base `17 см` (`5–30 см`). | The range is already close, but the open glade lacks **upper tier of high cereal stalks/flashers `45–70 см`**, and in the forest the grass is too evenly distributed instead of islets-curtines. |
| **Width** | Near `3,5–13 мм` (proportional to height), far away `10,4–23,1 мм`. | Close to the healthy AAA corridor (4–9 mm), well balanced under the `320/м²`. |
| **Composition of the glade** | 98,5% — single strips of cereal, 1,5% - flat 2D flowers. **There is no broad-leaved lower grass (clover/plantain) and no cereal broomsticks.** | **Gap №2:** the clearing looks like a monoculture of one grain + flat rubbish stickers. |

## 4. Specific levers of improvement (within the current budget GPU)

1. **Micro sockets (4–7 bundles of grass from one point `Ø 4–8 см`) in `grass.vert`** (with the projection of the shift on the plane of the earth `dy = -dot(dxz, gn.xz)/gn.y` — 0 extra triangles, `placementKept` does not break, the "rare brush" immediately turns into live bushes, fanning from the roots!).
2. **More natural height of the glade:** slightly raise the upper tier of wild stems in an open meadow (separate "arrows" to `45–60 см`) + make the forest grass more islet and gently drooping.
3. **3D-grass and flowers from Blender (`KindFlower` + `KindBroadleaf` / clover-plant + rare cereal brooms):** 2–3 cross-breeded 3D cards with baked  Blender 5.3.0 PBR atlas `1024×1024` (Albedo + Tangent Normal + ORM + Alpha with dilatation,)covering voids at the roots and replacing flat 2D-chamomiles.
