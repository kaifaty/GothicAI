# city-3

The set is packed in `~/.local/share/gothic-ai/content-staging/city-3/`; workplace Content Has Not Changed.  **58  58 materials** processed: 10/10/10/8/8/7 batches and five carried over from comparison. Total for city-3 saved **90 challenge image_gen**; there are no errors in the instrument.

All previous FLUX materials of the pilot replaced by new imagegen. The comparison is only transferred `DIRTYGROUND_02`, `DUNGEONFLOOR_02/03`, `HAFENKAI_BODEN_01`, `HAFEN_HOLZWAND_01`. The other seven are regenerated: when viewed, they found a blackout under beams, bandages or overflows. The generator receives only text, including a complete ban of baked light from the [grammar](../../../docs/content-style.md#prompt).

Brightness is taking on `target_luminance`; the saturation is limited to 0,30, and `roof_tiles` — 0,25. Modules, panels and bands save scale 1 and antitile off; homogeneous surfaces - table scale and class mode. Seam fix: tiled on both axes (128 px at the surface, 32 px at the module) strip only along the measured axis, panel without a circuit. All attempts, choices and observations in [register](../../../data/content/registry.jsonl).  `ROOF_01` and `ROOF_04` have three attempts left the best variants with marks: dark line overlapping still visible.

**Missing:** `NW_HARBOUR_CANONHOLE.TGA` and `NW_HARBOUR_CANON_01.TGA` — **object, 2 step, metal parameters will be set in the Bible together with objects**. There are no other separate metal classes in the coverage. The remaining 11 `exclude` strings remain outside the set, including the network;  CSV solutions are saved.

Coverage: **55 opaque materials and three panels with alpha**. Ropes included as opaque strip. For flag and ivy, the brightness of visible pixels and `target_coverage` at the engine threshold are measured 0,5 (PNG ≥128); the original pixels remain in the decoder’s memory and are not transmitted to the generator.  CSV ’s solutions and ideas have not changed.

**alpha:** selected flag/edge ivy/solid ivy have a 82,75 / 44,79 / 87,64% coating at the original 86,46 / 50,04 / 94,54%; all in tolerance ±10 p.p. Edge is hard, RGB under the cutouts is filled with the nearest color. Packer retains the coverage of mips not lower than mip0 −10 p.; albedo DXT5 only with real cutouts, otherwise DXT1. Three cards are saved, but these panels only use color. Both the spit and three ropes after three attempts still noticeably painted darkening between the leaves / rows; the best ones with notes. In close and distant frames, the flag and ivy are carved in silhouette, solid squares and obvious light / dark halos are not visible. In all 33 decoded alpha-mips, the value of only 0/255 is not lost relative to mip 0.

**Sources:** permanent seat on Mac `~/.local/share/gothic-ai/content-sources/`, copy `dev-ubuntu:~/gothic-ai/content-backup/sources/`.  **238 PNG, 698 748 841 byte** is now checked on both machines.  staging and previous time locations – relative references; in the register, the relative paths and SHA-256. CLI importation causes copying after batch; all unselected attempts remain.

**Checks:** `scripts/content/` — **422 passed**; register — **188 recipes/ 238 source**; table — **71 line**; backup — exit 0.  58 records/ 174 DDS, created by [sheet](materials.jpg), filmed 19 pairs on Ryzen via gq. Both exit 0, 98/116 s, 21 original PNG, event errors 0. A strict census does not take place for reasons below. Enabling the set - behind the user.

Party of Eight: 12 Challenges.  `HAFENKAI_MAUER_01`, `INSIDEWALL_11/12/13` and after the second attempt remained thin dark lines under the ledge / beam; the best ones were selected with marks, there were no third calls.

Next eight: 14 calls.  `RICH_WALL_HALF_01`, `ROOF_INSIDE_01`, `WALL_04/05`, `WOODBEAM_01/03` have two attempts to blacken the bandages.  `WOODBEAM_03` has chosen the first: the second added extra plaster filling.

Last seven: one call, no replays by brief. `WOOD_ORNAMENT_01` — painted relief and dark contacts of carving; `WOOD_ORNAMENT_02` — regular boards instead of the expected ornament; `STAIRS_01/03` — edge-line; `WOODCRATE_01/02` — blackout; `WOOD_IRON_01` — black-line. Flaws retained in the registry.

## Pictures

Original left, right city-3. [List of all 58 materials](materials.jpg).

Street:

![Street: original and city-3](city.jpg)

Market:

![Market: Original and city-3](market.jpg)

Port port:

![Port: Original and city-3](harbour.jpg)

Interior:

![Interior: original and city-3](interior_modules.jpg)

Other points: [upper-quarter](upper.jpg), [house](house.jpg), house by market [near-in](facade_close.jpg), [angle](facade_corner.jpg), [whole](facade_full.jpg); [top-quarter modules](upper_modules.jpg), [harbor-modules](harbour_modules.jpg); 23:00 — [market](market_night.jpg), [facade](facade_close_night.jpg).

Alpha near/away: flag [near](alpha_flag_close.jpg) / [farther](alpha_flag_far.jpg), edge ivy [near](alpha_ivy_border_close.jpg) / [farther](alpha_ivy_border_far.jpg), solid ivy [near](alpha_ivy_full_close.jpg) / [farther](alpha_ivy_full_far.jpg).

## Census: rejection

 Ryzen confirmed **58/58 substitution**, but the original was opened once `NW_CITY_ROPE_01-C.TEX`.  Mac is also open `NW_CITY_WOOD_01`, `NW_HARBOUR_WOODCRATE_01/02`. These are two failures of rigorous testing with proper preparation; further game runs are stopped. All four records are in `materials.json`, their own DDS is intact. Three alpha materials did not open their originals.

Square 58 texture of the geometry census **122 319,713 m² from 130 704,102 m² (93,585%)**including 1 051,572 m² three-three alpha- Texture; it's the sum of the surface area, not the area of the city on the map. Albedo packaged as 55 DXT1 and 3 DXT5; no actual AlphaFunc instances are printed by game magazines, and no separate Solid/AlphaTest classification confirmation is available.

**Rope, both machines.** Both census open-door `ITMI_POCKET.MRM`his submaterial — `NW_CITY_ROPE_01.TGA`.  `GOTHIC.DAT` Decoding Confirms `visual=ItMi_Pocket.3ds`, `material=3` for Wallet and its Money Options. [world.cpp:558](../../../Jivat/common/world/world.cpp#L558) transmits `material` as `texVar` and `bodyColor`; [meshobjects.cpp:23](../../../Jivat/common/graphics/meshobjects.cpp#L23) includes a choice of variation. Conditions [meshobjects.cpp:30](../../../Jivat/common/graphics/meshobjects.cpp#L30) letter-find `C` in `CITY`then [solveTex, line 45](../../../Jivat/common/graphics/meshobjects.cpp#L45) common `Resources::loadTexture(format,v,c)`. There are no `_V0`/`_C0` tags in the name: after the [resources.cpp:1170](../../../Jivat/common/resources.cpp#L1170)–1176 substitutions, the former name is downloaded directly, past the name `loadMaterialMaps`. So your wallet albedo is overwritten in the original. It's not a wave, texture animation or decal.

**Tree, Mac.** `NW_NATURE_FENCE_01.fracture` contain `NW_CITY_WOOD_01`; `NW_HARBOUR_CRATE_01.fracture`  `AW_CRATE_01.fracture` contains both `WOODCRATE_01/02`. [staticobj.cpp:29](../../../Jivat/common/world/objects/staticobj.cpp#L29) prepares the fragments, [objvisual.cpp:365](../../../Jivat/common/graphics/objvisual.cpp#L365) causes `FractureView::load`. V [objvisual.cpp:50](../../../Jivat/common/graphics/objvisual.cpp#L50) hollow `Material`, and a line 51 direct-result `Resources::loadTexture(texture)` without `materials.json`; shards are still hidden.  Ryzen fracture cache is not available from the journal, so these three discoveries are not there. The tested conventional ZEN/MRM materials of the four textures `clrAlpha=255`, `alpha_func=NONE`, wave/UV/frame-animation is not: a conventional designer passes the conditions `loadMaterialMaps`.

Correct editing is a separate task of the engine: direct downloads to `texVar` and the preparation of fragments should take their albedo from the engine `materials.json`. The engine in this PR hasn't changed. Trial uncommitted DDS-aliases and test bench changes returned to the HEAD; there is no hard list of rounds in the packer.

Raw journals and PNG saved outside git: `~/.local/share/gothic-ai/content-staging/city-3-captures/ryzen/20261020T033124Z-BxVom2tF/` and `.../mac/20261020T034643Z-wVoLg9bm/`, census — `captures/{before,after}/census.json`.

## FPS on Mac

One previous measurement of the `city`: **59,2997 → 59,0027 FPS (−0,501%)**, original → city-3. Presented 313/310 frames for 5 278,270/5 254,000 ms real-time; both windows – 19 967 ms game time, overflow 0, both games exit 0.  `pgrep -fl Gothic2Notr` didn’t find a busy game before launch. The final team refused a rigorous census, so FPS is saved as a measurement result, not as a successful recruitment acceptance.
