# Mobility vob – step 4, point 1

2026-10-16, Apple M1 Pro. Build `Gothic2Notr`, `check-physics`, `check-ragdoll` — **PASS**. [Stand at Coragona](../../../scripts/bench/movable-vobs.bench): **18  60 s, maximum drift 0 cm**; jolt-out NPC — **0**. NPC I went **313,09 cm**, pushed the mug to **32,54 cm**; table covers the path equally ON/OFF. A real fireball moved **9 more than a 20 cm**, including the **25,66 cm** table and barrel **60,69 cm**; utensils up to **537,07 cm**, all 18 bodies sleep through **15 with**. First shot intercepted Coragon; after checking the free trajectory, the second run passed. One pair of ordinary 30-second measurements: **ON 80,45 FPS / p95 physics 0,360 ms**, **OFF 77,42 FPS / 0,292 ms**; no deterioration in FPS. World download **ON 2,51 s / OFF 4,58 with** (World Designer, without Deserialization `GameSession`; file cache not reset).  **9 750 883 byte** full save loaded with new process, **1000 ms** sequel error-free; the original old save is also loaded. Ordered targeting outcomes and hours of recordings coincided **47/47**: `aim` **4/4**, `manual-aim` **43/43**. `m5b` and the full regression didn't start.

Mass: volume of the shell × `materialDensity` × multiplier of [visual-sheet](../../../Jivat/data/movable-vobs.csv); the scale of the object is taken into account volumetrically.

| Class class | Visual example | kg |
|---|---|---:|
| Stand utensils | `ITFO_BEER.3DS` (test-circle) | 0,91 |
| Barrels | `NW_HARBOUR_BARREL_01.3DS` | 27,09 |
| Boxes | `NW_HARBOUR_CRATE_01.3DS` | 33,60 |
| Tables | `NW_CITY_TABLE_PEASANT_01.3DS` | 51,82 |
| Closets/shells | `NW_CITY_CUPBOARD_POOR_01.3DS` | 95,72 |
| Stools | No suitable mesh-visual was found; blank rules removed | measured |

Limitations of one shell: `NW_CITY_TABLE_PEASANT_01.3DS` and `DT_TABLE_01.3DS` fill the pillow;  `ITFO_BEER.3DS` closes the cavity and hole of the handle. The initial mesh is saved for walking and game rays only at objects with the original `cd_dynamic=1`. Additional 7 mugs of the test bench are temporary and not included in the map archive; card furniture after loading is returned to the original places, as allowed for the item 1. Raw data — `.bench/movable-functional-2/`, `.bench/movable-performance/`, `.bench/movable-reload/`, `.bench/movable-aim/`.

Review PR #88, 2026-10-16Bodies for gaming queries are now being created **only `legacyCollision`**.  NEWWORLD **13** Motile mesh-vob with `cd_dynamic=0`: ** 8 barrels, 1 tables, cabinets 4; boxes, utensils and stools 0**;  ZEN matched the image of the loaded world. They have a dynamic shell that is invisible to the game rays and walking. `check-physics` checks both collision flags for large furniture and utensils at OFF/ON/OFF/ON (**16 condition**) through true API rays, arrows, `landRay`, sweep and walking; separately checked contacts of two shells without bodies for queries. In four standard worlds, all the templates are checked: from the previous **56 removed 44 without matching**, two accurate visuals of free-standing cabinets are added;  **14 rules** is still available, comment on mods deleted.  `NW_CITY_CUPBOARD_POOR_01/02.3DS` convex shell covers open shelves. **Build, `check-physics`, `movable-vobs` — PASS**: 18 things (11 from card + 7 time mugs), drift **0 cm for 60 with**, exceptions NPC **0**;  **313,09 cm** walking, just like before the edit, the mug moved to **31,33 cm**; fireball shifted **9** of things by more than 20 cm (table **25,14 cm**, barrel **57,70 cm**), all sleeping through **15 with**.  `aim` — **4/4**, outcomes and clock matched. `manual-aim`  FPS was not measured again.

The counting of things from the card is performed equally in the spheres with a radius of **10 m** around the state points below; it's not a Coragon booth cylinder, where 11 things are. Coragon and Cardiff have no mesh-vob dishes or ZEN items in these areas `oCItem`. Orlan has dishes — **9 `oCItem`** (`ITFO_BEER` ×3, `ITFO_BOOZE`, `ITFO_FISHSOUP`, `ITFO_STEW`, `ITFO_WATER`, `ITFO_WINE`, `ITMI_FLASK` ×1); their visuals are checked with the standard `GOTHIC.DAT`, the physics of objects already exists. The seven mugs of the test bench are created only by the test bench, for them there is no longer a production rule in the field CSV.

| Tavern/centre of the sphere | The map was moving from the map to the | Composition after editing |
|---|---:|---|
| Coragon / `NW_CITY_MERCHANT_TAVERN01_IN` | 12 → 12 | 4 table, 8 barrels |
| cardifer / `NW_CITY_HABOUR_TAVERN01_01` | 4 → 5 | 2 table, 2 barrels, 1 cabinet |
| orlan / `NW_TAVERNE_IN_01` | 7 → 9 | 2 table, 5 barrels, 2 cabinet |

<details>
<summary>All visuals of conventional mesh-vob are outside the previous table in these areas</summary>

Numbers - copies; "+" notes two added visuals. The rest is left static: parts of buildings and furnishings, decor, fixtures (including those with daughter lights /PFX), compound groups, plants, and so on outside the classes of this stage.

| Visually | Coragon | cardifer | orlan |
|---|---:|---:|---:|
| `DT_LIGHTER_PENTAGRAMM.3DS` | 0 | 0 | 1 |
| `DT_SKELETON_V01_HEAD.3DS` | 0 | 0 | 2 |
| `MIN_LOB_HANDRAIL_3.3DS` | 0 | 0 | 2 |
| `NW_CITY_BEAMS_PUB_01.3DS` | 1 | 0 | 0 |
| `NW_CITY_CANDLE_01.3DS` | 5 | 3 | 7 |
| `NW_CITY_CARPET_02.3DS` | 0 | 0 | 1 |
| `NW_CITY_COUNTER_01.3DS` | 1 | 1 | 1 |
| `NW_CITY_CUPBOARD_POOR_01.3DS` **+** | 0 | 0 | 1 |
| `NW_CITY_CUPBOARD_POOR_02.3DS` **+** | 0 | 1 | 1 |
| `NW_CITY_DECO_PICTURE_01.3DS` | 0 | 0 | 1 |
| `NW_CITY_DECO_SHADOWHEAD_01.3DS` | 1 | 0 | 2 |
| `NW_CITY_DECO_SHIELD_01.3DS` | 1 | 0 | 0 |
| `NW_CITY_DECO_SWORDFISH_01.3DS` | 0 | 1 | 1 |
| `NW_CITY_DECO_WHEEL_01.3DS` | 1 | 1 | 3 |
| `NW_CITY_DECO_WOLFHEAD_01.3DS` | 1 | 0 | 2 |
| `NW_CITY_FIREPLACE_NORMAL_01.3DS` | 1 | 2 | 0 |
| `NW_CITY_MAP_WAR_CLOSED_01.3DS` | 0 | 6 | 0 |
| `NW_CITY_OILLAMP_01.3DS` | 2 | 1 | 5 |
| `NW_CITY_WINDOW_WOOD_IN_01.3DS` | 4 | 3 | 0 |
| `NW_CITY_WINDOW_WOOD_OUT_01.3DS` | 4 | 6 | 0 |
| `NW_HARBOUR_BARRELGROUP_02.3DS` | 0 | 1 | 1 |
| `NW_HARBOUR_CRATEPILE_01.3DS` | 0 | 1 | 0 |
| `NW_HARBOUR_FISHINGNETBIG.3DS` | 0 | 2 | 2 |
| `NW_HARBOUR_FISHINGNETSMALL.3DS` | 0 | 1 | 7 |
| `NW_HARBOUR_ROPE_01.3DS` | 0 | 1 | 0 |
| `NW_MISC_HARPIE_STANDY.3DS` | 0 | 0 | 1 |
| `NW_NATURE_BUSH_01.3DS` | 0 | 1 | 0 |
| `NW_NATURE_GRASSGROUP_01.3DS` | 0 | 0 | 1 |
| `NW_NATURE_SIDEPLANT_01.3DS` | 0 | 3 | 10 |
| `NW_NATURE_SIDEPLANT_BIG_01.3DS` | 0 | 3 | 0 |
| `NW_NATURE_SIDEPLANT_CORNER_01.3DS` | 0 | 2 | 1 |
| `NW_NATURE_WOODPIECE_01.3DS` | 0 | 0 | 4 |
| `OC_BARRELHOLDER_V01.3DS` | 3 | 2 | 3 |
| `OC_FIREWOOD_V2.3DS` | 3 | 0 | 0 |
| `OC_SAECKE_01.3DS` | 0 | 0 | 2 |
| `OW_MISC_WALL_TORCH_01.3DS` | 0 | 0 | 3 |

</details>

Data from the re-check: `.bench/review88-world-data.json`, `.bench/review88-movable/`, `.bench/review88-aim/`.

## Save

**PASS,  2 closed.** Build, `check-physics`, `check-ragdoll` — PASS; contracts checked posture, sleep, **30,6 driftless**, mismatched records and optional new records. The same archive continued **9 761 814 byte**from **566** vob shifted **3**of them **2** sleep; the speed of the third barrel **20954** — **0,000000426 sm**, which passes the specified condition sleep or speed "less than the speed of the second barrel **0,1 sm**". The new process has restored furniture to an error **0,002 cm / 0,000011°**;  **30 000 ms** drift to **0,0242 cm**, including first step.  **1  NPC and 2 arrows in the world** saved, bone and local mounts matched; erection **0,00097 cm**. Push after boot moved table to **19,420 cm**, arrow mounting error **0,000038 cm**. Old save from 11 October: **566** things, deviation from ZEN to **0,0079 cm**; both `0` flags on the new archive: **566** things exactly in ZEN, **0** arrows, continuation of **1033 ms**, error-free. In the test bench, external control of NPC is restored to the first step, without changing the condition of the corpse: this eliminated the difference in loading conditions. Data: `.bench/physics-save/source-2/`, `reload-2/`, `old/`, `off/` inside `.bench/physics-save/`.
