# Adding detail to the world of Khorinis

Status: plan, 2026-10-24. The user asked to think about which models to make better and more modern and how to make the world "livelier: The same staircase has no steps, just texture. Or make the market more detailed". When asked how far away from the original, he replied, We can "improve on different aspects while preserving the atmosphere. We can add various details and improvements freely".

The city's textures are being reworked [pipeline](remaster-pipeline.md). This plan is about what texture can't do: volume, objects, traces of life, movement, light.

## How it works now

What the engine already knows and what this plan will need.

| Possibility | There is | Location |
|---|---|---|
| Textures and maps on the world and on objects | yes | [own-content.md](own-content.md), `materials.json` |
| His model instead of the object of the world by the name of visual: static mesh, emitter, fabric | yes | `meshes/meshes.json`, [features.md](features.md) |
| Fabric of flags, banners and sails in 40 m from the hero (135 m for flags and sails of the ship) | yes; ship flags and both upper sails are active from the port embankment (up to 135 m) and react to the sea `ElementalField` | `common/physics/cloth.*`, `clothvisual.cpp`, [asset `harbour-motion`](../reports/content/remaster/harbour-motion/README.md#fabric), [report](../reports/render-features/2026-12-03-world-cloth-fire/README.md) |
| Shadows of spotlights, light does not pass through walls | yes | [features.md](features.md) |
| Put a new static mix, light or PFX base/content, remove/shift the base item over ID, correct the base lamp in place | yes: `worlds/<МИР>/vobs.d/*.json`, `JIVAT_VOB_LAYERS=0`; remove/move — unsaved static `zCVob` emitters are ordinary `zCVob` with PFX without collision and save writing; light — color, range, near limit and flickering base lamp without changing ID and place | [layer](asset-migration.md#world-data), `gothic-vob-layer-test`, `check-vob-layer`, bench `vob-layer` |
|  PFX descriptions without reassembling programs |  `particles.d/*.json`, the inheritance of `C_PARTICLEFX` fields from the base effect or its previously announced effect; loader-validator | [particle-like](asset-migration.md#world-data), `check-particles`, `gothic-vob-layer-test` |
| Replace the geometry of the world's (mesh staircase, roofing edge) | yes, the [`world_edit.py`](remaster-pipeline.md#editing-the-geometry-of-the-world) tool: editing is a function above the piece, several edits in one piece are folded, reconciliation of borders, ribs and materials. Edit: Port staircase (`stairs-3`, included) and hut roof failures (`roofholes-2`, included in the `working-8`); dips and edges on all roofs of the city's shingle (`cityroofs-1`, [asset `city-roof-volume`](../reports/content/remaster/city-roof-volume/README.md), included in `working-10` along with the staircase to the barracks) | `content/worlds/<МИР>/chunks/*.glb`, `scripts/content/world/`, `data/content/world-edits.jsonl` |
| Place the additives layer on the ground and walls: the height on the spot of the dimensions on the world's mesh, the floor - under the nearest point of the way, binding to the nearest wall, a box on a box | yes, [`harbour_life.py`](../scripts/content/harbour_life.py); traces of port life (M4) - layer `vobs.d/harbour-life.json`, 20 supplements, not included | `data/content/world/harbour-life-placements.json`, [asset `harbour-life`](../reports/content/remaster/harbour-life/README.md) |
| Smoke and light are a layer with reference to the object: fire, smoke and light roasting in the axes of its pole; port smoke (M5) - from the roof failures over two burning hearths, the brazier - along the road to the ship; off-board | yes, [`harbour_motion.py`](../scripts/content/harbour_motion.py); light and emitters of the layer burn around the clock, there are no shadows of spot light without `-rt 1`; smoke is its own PFX `OWN_HUT_SMOKE_04`/`_06` (D2)b the emitter to fail with its `OWN_HUT_SMOKE` sprit from `content/materials` (needs engine with E4, [#695](https://github.com/kaifaty/GothicAI/pull/695)); sprit collects `harbour_motion.py texture` from the player's base;  r7 d4 — 8 particles/s at alpha 104, read during the day ([r7](../reports/content/remaster/harbour-motion/README.md#r7-thicker-to-read-during-the-day---d4-in-the-layer)); the emitter of the layer can be tilted in the wind (`tilt`) | `data/content/world/harbour-motion-placements.json`, `vobs.d/harbour-motion.json`, `data/content/particles.d/harbour-smoke.json` |
| Glowing windows at night from a map of material | no | step3 |
| Parallax on the elevation map | yeah `parallax` in `materials.json` (`orm.a` DXT5 or `source: "ao"`), `JIVAT_PARALLAX=0` | step4, [report](../reports/render-features/2026-12-01-wet-pom/README.md) |
| Spots of dampness and dirt over the mesh (decals) | yes: `worlds/<МИР>/decals.d/*.json`, `JIVAT_WORLD_DECALS=0` / `[INTERNAL] worldDecals=0` | step5, [report](../reports/render-features/2026-12-01-pbr-decals/README.md), `gothic-world-decals-test` |
| The price of two sets of content on one Ryzen-test bench: p50/p95, Δ, scatter, triangles and draw calls | `scripts/perf-content.sh <A> <B> [места]`, order A B B A by default port and market | [performance.md](performance.md#price-of-content-set-c1) |

Port staircase `HARBOUR_STAIRS_01` Part of the world's sway: the sloping plane on 1 261 m², stage painted on. Market shelves (`NW_CITY_MARKETSTALL_*`) are items of the world, they can be replaced now. 21 the market model is built by 2026-10-20, but it did not pass the pipeline and is not included ([market-set](../reports/content/2026-10-market-set/README.md)).

## Rules

- **The atmosphere of the quarter - from [art-bible](khorinis-art-bible.md).** Add and improve without separate consent, as long as it keeps the mood of the quarter and its rules. The port remains damp and poor, the upper quarter is clean and closed: there is little junk there.
- **The main detail of the original remains.** Remove it or replace it with another is still a question for the user.
- **Each item is designed first.** Whose he is, why he stands here, how he grows old, according to the skill [`object-design`](../.agents/skills/object-design/SKILL.md). The model is built in Blender on a skill [`blender-3d`](../.agents/skills/blender-3d/SKILL.md). The typical Asset without design is [default 4](remaster-defaults.md#shape-and-main-feature), "boxes of Counter-Strike".
- **Testing is in play.** Couples "original | is ours" and a blind reviewer, like textures. There is no "original" for added items, so the whole frame is compared: is the block read by the same place.
- **The number of things is limited.** Each supplement is worth the staff and memory. The density and budget of triangles are set per quarter and measured.

## Engine steps

| Step | What | What's opening |
|---|---|---|
| D1 | Placement of its objects: a file in the content directory ( `.glb` visual, position, turn, collision "no" or "mesh"), loaded with the world; it is turned off if you delete the file | overhead steps and edges, beams, traces of life, new emitters and lamps |
| D2 | New emitters through D1: smoke from pipes, steam, sparks of forge, flies | movement |
| D3 | Map of glow at their materials: windows glow at night by the time of day | night-town |
| D4 | Parallax on the elevation map for its materials | depth of steps and paving stones without new geometry; edge remains flat |
| D5 | Decals: dampness under drains, mud at walls, paths | life-size |
| D6 | The state of objects from life NPC: the counter is open or covered, the goods sold out | living world, a connection with [NPC](npc-scheduler.md) |

D1 The main thing for new things: without it there will be nothing but the replacement of existing objects. The geometry of the world itself (steps, edges) is now governed by a converted mesh rather than an overhead model ([transfer](asset-migration.md), user decision 2026-10-24).

## By blocks

### Port and Poor Quarter

Mood – dampness, work, poverty without desolation ([P1-P4](khorinis-art-bible.md#port-and-poor-quarter)).

- **Volume.** Steps of the port staircase over the ramp (D1). The edge of the decking of port cranes with the ends of boards and linings (there are no wooden berths in the port). Crop of the shingle roofs `ROOF_01`: thickness is visible, ends of the danks.
- **Substitution.** Port boxes and barrels (barrel already included), cranes, cannons on the embankment, nets, coves of ropes (`harbour-rigging`).
- **Traces of life (D1).** The nets are dried on the racks of fishermen. The warehouses have stacks of boxes, the fishermen have baskets of fish and buckets. In a poor neighborhood, wood by the walls, linen on ropes, garbage in the corners of the alleys. All is laid, not set (P4).
- **Movement.** The sails of the Paladin ship and the flags - the fabric is already there, you need to check that it is included on these items. Smoke from the pipes of the tavern and huts (D2), seagulls above the water, splashing at the embankment.
- **Light.** Lanterns along the embankment and light from the doors of the tavern at night (D3).

### Lower town and market

Mood – close and businesslike, trading, but not a rich city. Bright - only small spots on the product and fabric.

- **Counters** — the first pilot of this plan, the engine is not needed. Every counter about its owner:
  - fish - fish on wet boards, baskets, nets;
  - gun-blade;
  - alchemical – vial with different levels;
  - the junk shop is a bunch of different sizes.

  The canopy of ochre fabric sags, stitches along the edge. Now on the site of the counters `MARKETSTALL_ROOF_01` (7 pieces), `_FOOD_01` (5), `_JUNKSHOP_01`, `_WEAPONS_01`, `_ALCHEMY_01`.
- **Signage** (`NW_CITY_SIGN_*`) and the sleeves are slender, slender, and slender.
- **Volume.** Top floor takeaway consoles are protruding beams, not just painted ones.
- **Traces of life.** Carts with goods, a barrel of water at the well, a broom and a bucket at the door of the bench, pots on window sills.
- **Light.** Hotel and tavern windows at night, lanterns.

### Temple Square

Mood - quiet, cool, shadow, ivy; the temple is lighter and older than all around.

- **Volume.** Rotunda of the temple: columns round, carved belts, steps of the foundation with ledges. Ivy is voluminous, leaves on top of a wall, not just texture `IVY_*`.
- **Traces of life.** Candles and offerings at the temple, a bench by the wall.
- **Light.** Bright temple in the shadow of the walls - to keep the contrast, nothing brighter than the temple to put.

### Upper quarter

Mood - order, prosperity, closure. Little rubbish ([grammar](khorinis-art-bible.md#upper-quarter)).

- **Volume.** The `GITTERZAUN_01` Gardens' Forged Grids Are Real Tips. Fountain and statue. Lucarnas and bay windows.
- **Objects.** Blooms with flowers, flags with coat of arms on towers (fabric).
- **Traces of life** — small and neat: barrels and boxes only near the walls, not one in the square.
- **Movement.** Water fountain: water does not take its maps, need a separate check.
- **Light.** The windows with lead binding glow at night (D3) - stronger than in the lower city.

### barracks

Mood - a fortress in the city, severity and fatigue, only the service is necessary.

- **Objects.** Gun racks with weapons, straw stuffed and targets in the yard, chests.
- **Volume.** Heavy galleries running on oak racks.
- **Light.** Warm light of rooms in the gallery openings.

### City wall and gate

Mood - border, old heavy wall, it is not decorated.

- **Volume.** Teeth and loopholes with depth.
- **Movement and light.** Torches at the gate with fire and smoke (D2), dark gate failure.

### Lighthouse

Mood - lonely tower, wind, pine trees.

- **Movement.** Fire of the brazier at night, smoke in the wind (D2).
- **Objects.** The annex is like the port huts. Bandits in the tower - their camp: fire, couches.

## Implementation plan

 2026-10-30"user decision: Make a plan to implement all the items you propose...You will be the orchestrator... you will hire reviewers to perform the process of accepting the result.". Resource Transfer is Over ([P19](asset-migration.md)): The World is in Our Files, and Editing the World Becomes a Normal Job.

### Who's doing what

- **Orchestra** — lead-session. Writes briefs, runs performers one by one per stream, takes the result, blinks, keeps this magazine and asks the user on his gate.
- **Engine and test bench code executor** works with loaders, formats, tests and measurements. To implement and review, tools that can verify these changes are suitable.
- **Performer** works with models, textures, particles, light, shaders, geometry of the world and the code of these steps [AGENTS.md](../AGENTS.md).
- **Acceptance** every time he gets a fresh agent who hasn't seen a job:
  - code – Diff review for obvious `AGENTS.md` failures, step tests and one scenario e2e;
  - look `remaster-reviewer` in both blind pairs in both orders (R1-R3 [pipeline](remaster-pipeline.md)). For added things, the whole frame is compared: is the block read by the same place;
  - price - the frame measurement in the test environment of the quarter before and after.

### User gate

User decision 2026-10-30 - take by "quarter: concepts"and frames from the game of each step (B2B3) receives the reception, the user looks at the entire quarter before turning on. It's still his gate:

- **Main feature** original: Remove or replace it – only with the consent of the user.
- **Preservation checklist** for the first construction of a new type (B1).
- **Enabling**  Mac (`enable`) Work Content – quarter or package in whole, with one question.
- The rest is accepted: additives that preserve the atmosphere of the quarter do not require consent (solution 2026-10-24).

### Streams

The work is carried out in two threads (user decision 2026-10-30), inside the stream – strictly in turn. Streams don't touch files alone.  Mac – one game at a time, heavy runs – through `gq`  Ryzen.

**Engine**

| Step | What | Ready when |
|---|---|---|
| D1 | Item layer: `content/worlds/<МИР>/vobs.d/*.json` files add vob on top of the base ( `.glb` visual via `meshes.json` or existing position, rotation, collision `none`/`mesh`) and remove or move existing `id`. Without files, the world is the same byte in byte | contract: a world with and without layers; back-and-forth; e2e `graph`; line [features.md](features.md) |
| D2 | Emitters in layer: existing PFX (smoke, fire) is set by vob layers | smoke from test tube in the test environment, no leaks when changing the world |
| D2b | Descriptions of particles in content (`particles.d/*.json`) next to PFX from programs – the mechanism is ready, the smoke parameters are selected by the performer of the form | description without reassembling programs, checking the format |
| C.C1 | Quarter price test bench: `scripts/perf-content.sh <A> <B> [места]`, p50/p95, triangles and drawing calls; port and market |  `report.md` and `report.json` reports on Ryzen, A B B A; initial threshold **Δ p95 ≤ +5 %** at the site of the quarter |

**Type**

| Step | What | Ready when |
|---|---|---|
| M1 | World editing tool: generalize `harbour_stairs.py` and `roof_holes.py` - take a piece, put the original in Blender, return the piece with reconciliation (piece boundaries, connectivity, collision, area), write to the `world-edits.jsonl` | the ladder and the sinkholes are reassembled by the tool into the same pieces |
| M2 | Port size by instrument M1: edges of crane decks (`HARBOUR_WOOD_IRON_01`) with board ends, apparent edge thickness `ROOF_01`- Stairs to the barracks (`HARBOUR_STAIRS_01`piece 0_0) | RR3 PASS in both orders, the price is at the threshold of C1 |
| M3 | Equipment of the `harbour-rigging` port (queue No 10): rope coves, guns, boxes, coffins, rack for networks - models; paladin ship (a mixture of the world with the same textures) – not in this step; the net, a separate line below | RR3 PASS |
| M4 | The traces of the life of the port - after D1: nets on racks, stacks of boxes, baskets of fish, firewood, linen; all are laid, not laid (P4) | layer `vobs.d/harbour-life.json`R3 all over the frame, price is in the threshold |
| M5 | Traffic and night port: check the fabric on the ship's sails and flags, smoke from the pipes of the tavern and huts (after D2), embankment lamps | day and night, R3 |
| M6 | The glow of the windows at night (D3): light map in `materials.json` time-of-day; shader enters this step | night-time shot of the port and market, without daylight |
| M7 | Market: Retails by hosts (fish first), then the rest of the 21 market model through the pipeline line; signage | RR3 PASS counter-by-count |
| M8 | The next quarters are in turn remaster: temple square, upper quarter, barracks, wall, lighthouse - each in the same way as the port | each quarter its own acceptance package |
| — | The ship of the paladins: the rigging and cannons of the ship are its main detail, they are in the midst of the world, not objects. Work - editing the world M1 piecewise `-2_-2` and `-2_-3`Start only with the consent of the user to the intent. Census of the pieces (m², triangles) rigging `ROPE_01` 1 230 m² 1 160 (496 and 734 m²); `SHIP_ROPES_01` 830 m², 288; cable walls `HARBOUR_ROPEWALL_01` 169 m², 1 504;  `HARBOUR_CANON_01` 65 m cannons², 1 496 (`-2_-3`);  `HARBOUR_CANONHOLE` 26 ports m², 235; boxes `HARBOUR_WOODCRATE_01` 299 m², 339 and `_02` 143 m², 181. The same textures are worn by candles (`CANON_01`), boats and tents (`ROPE_01`), so swapping textures for the name is not good. Grills from `CANONHOLE` piecewise `0_0`, `0_1`, `1_0` (≈15 m²) — original | the user has received the plan, then R3 PASS and the price at the C threshold1 |
| — | The heap of the net: redo later. `NW_HARBOUR_FISHINGNETBIG` and `_SMALL` after six rounds3 the original the (user's decision 2026-10-30, [journal](../reports/content/remaster/harbour-rigging/decisions.md)). The last circle of material on the texture of the original (24 cell, twisted cord with a dark border) brought the cord closer, but the size in the frame and the cell they differ from the original in different ways in different places: in `broken-close`, the cell is twice smaller, in `fishers-mid`, the small heap is twice larger, in `net-close`, the heap is already 17 %. It looks like a confused or incorrect scale between the two visuals: start by measuring every vob heap in the world (scale, visual) and sweeping every mesh. Code and tile remain: [`net_heap.py`](../scripts/content/mesh3d/blender/net_heap.py), `draw_twisted` in [`net_tiles.py`](../scripts/content/mesh3d/net_tiles.py), `EXCLUDED` in [`rigging_set.py`](../scripts/content/mesh3d/rigging_set.py) | RR3 PASS in `hut-yard`, `net-close`, `fishers-mid`, `broken-close` |

D4 (parallax) and D5 (decals) are decided after M4 and5If the frames of the port and the market show flat steps and pavers or clear walls where geometry cannot make them, a separate step of the type of. D6 (status of counters from NPC) - after M7.

### 1 - the threshold of the quarter price

Each step of the species compares the B set to the previous set A at the same location
single-assembly Ryzen: **Δ p95 ≤ +5 %**. `none` — play-off.
 p95 — **2 %** by calibration of the same set. Script parameters:
`--noise-pct 2 --threshold-pct 5` (default). Verdict:
"noiselessly"  |Δ p95| ≤ 2 %, "at the threshold" at Δ p95 ≤ +5 % outside noise,
"above the threshold" at Δ p95 > +5 %. The difference between the two repetitions is maintained as
narrative; compare |Δ p50| no more need for admission.

**2026-10-30: C.C1 received, the noise is specified by the user's decision on two calibrations.**
[`none → working-8`](../reports/performance/2026-10-30-content-cost/none-vs-working-8/report.md)
Δ p95 of −1,07 % port, −0,18 % market, both places in noise 2 %.
Two `working-8 working-8 harbour market` launches on the same binary have been released:

| Running | Place | Δ p50 | Δ p95 | Verdict p95 |
|---|---|---:|---:|---|
| 1 | harbour | +0,272 % | +0,004 % | noiselessly |
| 1 | market | +0,554 % | +1,918 % | noiselessly |
| 2, changeless | harbour | +0,377 % | +0,555 % | noiselessly |
| 2, changeless | market | −0,866 % | −1,454 % | noiselessly |

Totally |Δ p50| ≤ 0,9 %, |Δ p95| ≤ 2 %. In second launch |Δ p95| ≤ 1,5 %,
but the first market gave 1,918 % - the selected 2 % covers this measurement.
The criterion for comparing the spread of two repetitions is canceled: with two repetitions
scattering. No new game runs are needed.
[Recalibration report](../reports/performance/2026-10-30-content-cost/working-8-vs-working-8/report.md)
 JSON is next to the main report. First launch saved through `gq --archive`:
`/mnt/shared/gothic-ai/perf-content-claude-c1-content-perf/runs/perf-content-20261030T011137Z-72627/`.
Both attached reports are recalculated from CSV under the new rule. Conclusion
`none → working-8` at the port **+142 thousand triangles thousands of triangles (+12,7 per) cent and +1 challenge
drawing - frame time in noise**.

### Procedure

1. D1 and1 - right away, parallel.
2. Then M2M3; engine-driven2ah, c1.
3. After D1 CC1 M-4; post-2? M-5; D2b-when M5 rest in existing PFX.
4. Port as a whole - gate of inclusion. Then M6 and7.
5. M8 - quarter by quarter.

## Plan and log

**2026-12-01 — D5: projection PBR- Decals over the world** ([research report](../reports/render-features/2026-12-01-pbr-decals/README.md)). In the `platform` layer, a `content/worlds/<МИР>/decals.d/*.json` (`common/graphics/worlddecaldata.*`, atomic failure of an erroneous file is added presto `damp`/`grime`/`soot`/`moss`/`mud`/`wear`/`puddle` + customized `.dds`/`.png`/`.tga` cards) and two-pass cards DBuffer + Composite renderer (`common/graphics/worlddecals.*`, `shader/decals/world_decal*.{glsl,vert,frag}`), modifying albedo (`blend` and `stain`), ORM (with an increase in vanilla surfaces to `orm.a = 1.0`) and  `R32U` normal G buffer to `drawWetSurfaces`, shadows GI and reflections (`0,000 мс` at 0 visible decals, `JIVAT_WORLD_DECALS=0` / `[INTERNAL] worldDecals=0`). Excluded are water, skin, hair, eyes, foliage, crowns, windows and emissions.  `gothic-world-decals-test` (56 checks Apple Metal and RTX 3080 Vulkan), 7 decals in `ashvale_demo` (`scripts/check_ashvale_visual.py`), `scripts/island.sh` (835 checks).

**2026-11-02 — squats and edges on all roofs of the city** ([asset `city-roof-volume`](../reports/content/remaster/city-roof-volume/README.md)). The user asked why the roof runs are flat. Reasons e2e on Ryzen we do not have a map of the heights in the engine (D4) and the real geometry was only on the pilot's cabins. When asked if the dips and edges should be transferred to all the roofs of the shingle, he replied: "Yes, we transfer them". `city_roof_holes.py`  `city_roof_edge.py` – pilot edits with the city frame and new modes; pilot and M-piece2 byte-to-byte.  `cityroofs-1` set: five chunks, 226 dips, edge on 107 eaves and 75 pediments. Lessons for editing large panels: a new top needs light and a smoothed normal of the original surface at its point (`world_bpy.SurfaceLight`), not the light of the nearest vertices of the base. Otherwise, the shingle came out darker at 7–42 %, and the gut of the sinks took a warm light of the hearth. The neighbor of the panel is considered only a triangle in the same plane: through the ridge and fracture, the failure broke. Two receptions of reviewers: huts and warehouse accepted, brothel and tavern rested on the warm gut of failures. The user decided to leave the bowel illuminated: "In the original it is dark in texture ... we do as logically correct". The result in the game was accepted ("Accept"), the set is included in `working-10` ("Enable").

**2026-11-01 — M5: smoke r7 - thicker d4 layered.** User watched the video r6: "Make thicker, so that the day reads". It's his decision over the stop rule. One run of the calculation ([asset](../reports/content/remaster/harbour-motion/README.md#r7-thicker-to-read-during-the-day---d4-in-the-layer)): 8 particles / s instead of 4 at alpha 52, 78 and 104, i.e. optical thicknesses r6 ×2, ×3 and ×4. Selected d4: to the sky −4,0 and −2,4, to the crown +7,8, the coverage is about 0,33–0,35. During the day, smoke is read in both angles and in the player's frame. At night to the sky +2,2, no glow, no flashing in the clip. Layer — `motion-5`, `harbour-motion-5`. The user took the smoke from the clip ("Yes, I accept"); layer is poured, not included in the working set.

**2026-11-01 — M5: smoke r6 variant g75 a52 layered, clip-reception.** User: The smoke on r5 "is quite good and"the brute force is in the number (acceptance"It seems like we’re getting a lot of trouble."). That's how it was ([asset](../reports/content/remaster/harbour-motion/README.md#r6--g75-a52-layer-video-acceptance)):
- the smoke is taken by the user himself by the video, with the eye; number of cards remain limiters at (night does not glow, no solid column, gray ≤ 128); there is no reviewer package and selection circles;
- the unedited layer carries a gray 75 with alpha 52, the only r5 variant with a true sign to the sky and to the crown in both angles;
- to get your sprites to come with content, particles take texture from `content/materials` (E4, [#695](https://github.com/kaifaty/GothicAI/pull/695)); A sprit collects `harbour_motion.py texture` from a player's `FIRESMOKE` base, but there is no git.

Video of `huts` and `huts-north`, noon and midnight by 15 s, on assembly `main` er4 without `JIVAT_TEXTURES`: census shows sprite replacement from content, ΔY to A matches r5 g75 a52 to 0,4 level, no jumps and blinks. During the day, a thin dark trickle over the pediment is visible in `huts-north`, in `huts` smoke is almost not readable, at night it is not visible. Waiting for the user's words.

**2026-11-01 — M5: engine fog corrected r5 repeated unchanged – stopped again on daily numbers.** By user decision Let's ("start with the point 1. Fix our engine.") Fog for particles corrected in [#678](https://github.com/kaifaty/GothicAI/pull/678): mixing and luminous particles take the fog of their depth, multiplying decals remain under the fog ([report](../reports/render-features/2026-11-01-translucent-fog/README.md)). Black probe in the daytime against the sky takes 0,79–0,88 from the night instead of the night 0,10–0,22.  r5 is then repeated with the same application on the assembly with editing ([asset](../reports/content/remaster/harbour-motion/README.md#r5-fog-correct)):
- **day-cover**  52 — 0,13 in `huts` and 0,12 in `huts-north` (was 0,06 and 0,03), goal 0,15;
- **skyward** −1,6…+0,8 ( +0,6…+3,6), the gray 75 and 95 sign is correct, the target is −8…−20;
- **crowned** +1,0…+4,9 — almost as it was +10…+20; the score of "about +14 without fog error" was not confirmed;
- **night** former passes.

The main thing: even a black probe darkens the midday sky in the plume body only at 3,4 level (alpha 52). The goal of the card is "darker than the sky on 8–20" with its alphas is unattainable – neither data nor particle illumination. There are no stoppages and reviewers, the layer in git — r4. Next – review the goals of the card or allow greater density; user-decision.

**2026-11-01 — M5: smoke r5 on the study card, stopped on daily numbers.** One run on a card from the study ["Smoke in the game world"](../reports/Дым%20очага%20в%20игровом%20мире.md) ([asset](../reports/content/remaster/harbour-motion/README.md#r5-one-time-attempt-on-a-study-card)). What's in it:
- **Options:** 3 gray × 2 alpha, side A and two black probes. All filmed with one application `gq`.
- **Source:** one emitter for failure, the size of a failure.
- **Texture** `OWN_HUT_SMOKE`: alpha `FIRESMOKE` in soft round window, white texel, connected via `JIVAT_TEXTURES`. Ready textures did not fit: `FIRESMOKE` texel is dark, and with gray ≤ 128, the smoke comes out darker than the crown.
- **Foresights:** `huts`, `huts-north`, `hole` and `backlit`. Noon and midnight, shot via 13 with after camera setting.

Result:
- **Night passes.** The night sky is no more than +1,9 (target ≤ +4). Coverage on the night probe at alpha 52 — 0,16 and 0,30, in target.
- **The day does not pass by any option.** Coverage on the frame 0,02–0,06. To the sky "+1…+4"instead of "−8…−20", no more to the crown +5,2 instead +10…+20.

The reason is found in the engine: fog (`drawFog`) is drawn after particles in the depth of the background and puts on top of the smoke all the haze of the sky. During the day, the black probe absorbs 0,10–0,24 from the night sky and 0,65 against the background of roofs in 30 m. Even an opaque black particle would darken the midday sky in `huts-north` at 2–3 level.

There are no packages stopping and no reviewers. The layer in git is still r4. Next, you need the steps of the engine: E1 and fog for particles by their depth. Decision by the user.

**2026-10-31 — M5: your own smoke (D2b), r4.** Smoke from roof hollows - its description of `OWN_HARBOUR_SMOKE` particles based on `LIGHTSMOKE` ([asset](../reports/content/remaster/harbour-motion/README.md#your-smoke-d2b-r4)), 3 + 2 emitter with tilt 25° over wind. What's changed:
- dense gray texture of `SMK_16BIT_A0` instead of `GROUNDFOG`, which is opaque at 4 % and greenish;
- light-gray 170 → 190;
- growth of the particle ×6 instead of ×30, life 13,5 s, cone ±20°.

Selection: 26 variants in five circles, side A on the same build from main with the base of the new format. Its import is made into cache tasks on Ryzen and storage on NAS, common untouched. Dark gray, proposed after r3, coincided in brightness with the sky. Need a color lighter than the sky and crowns, but darker than the shingle in the sun.

 r4 vs. r3 (pair wide area around plumes):
- `huts`: to the crown +36 vs +6;
- `huts-north`:  +25,5 vs. +0,6, visible 56 % vs 2 %;
- above: 5,8 % vs. 0,1 %, at night 7,5 % vs 0 %.

 `r4-{huts,huts-north,overhead}{,-night}` packets, both orders. C.C1 not measured: emitters 5particle 540 against 200. `harbour_motion.py layer` writes `particles.d` and a copy in git, the emitter accepts `tilt`. Not included.

**2026-10-31 — D2b.**  `particles.d/*.json` descriptions are loaded next to PFX base programs: mandatory `base` typed by `set` from `C_PARTICLEFX` source fields, chains in order of files/ads, atomic failure of an erroneous file. `Gothic::loadParticleFx` and the emitters of the layer see their names; the scaling up of the previous `ParticleFx`. The loader is used in `check-particles` and `check-vob-layer`. `compose` transfers descriptions, allows part with them only and rejects duplicate files/effects. `particles.d` included in the path height key: PFX error can reject the mixed layer along with the collision mix. The format of the database and the program have not changed; the parameters of the port smoke were not selected.

Ordinary `gothic-vob-layer-test` on Mac — **1483/1483**, **0**: 57 source fields, derivative settings, two chains nine separate erroneous cases (including each type), atomicity, its emitter, saves, NEWWORLD → OLDWORLD → NEWWORLD, switches and print. One-time check of the shielded amount of the format from D1 removed; the contract works as a conventional binary.  `bash ~/.codex/checks/gothic/engine-targets.sh . gothic-vob-layer-test` with `REMOTE_ENV` indicating the base of the `/mnt/shared/gothic-ai/d2b-particles/review-base`,  Ryzen: **1483/1483**, **0** code, application **`6b47a2a82053`**; then I went to the game assembly Mac. Without a base of task, the staff check falls from `base importer format differs`: pointer `~/gothic-ai/game-base.json` on Ryzen stayed `ea8c…` three-way `ZenKit/src/archive/Archive*.cc` in Windows PR #548. Previous `check-particles` / `check-vob-layer` checks with correct and erroneous content yielded expected codes 0/1; `pytest scripts/content/test_building_set.py` — **15 passed**  2,18 s

After synchronizing the branch with `origin/main` (`5040e23be`), both assemblies of the converter on Mac passed with the code **0**. The `BASE_FORMAT_SHA256` values of the corresponding `build/baseimport-generated/baseformat.h` are equal:

```text
branch:      a18b6aff77ad61a83d4ae6250d8111b271b21437de293ba513459682746b5e67
origin/main: a18b6aff77ad61a83d4ae6250d8111b271b21437de293ba513459682746b5e67
```

`particlecontent.cpp` not included in **304** entry `BASE_FORMAT_INPUTS`; D2b the format of the database does not change. Equality checked for generated branch headers and separate image assembly `origin/main`.

Bench `vob-layer` time-fixed `--collision mesh --emitters` and `OWN_VOB_LAYER_SMOKE` from `FIRE_SMOKE` passed on the same base of the problem through `gq`: preparation of **`4405a09ba7eb`** — **169 with**, code **0**;  **`814eeb29c008`** — **45 with**, `[bench] done`, code **0**. Save PNG **800×600**: [daytime](../.bench/d2b-particles/review-emitters/vob-layer-day.png) and [night-time](../.bench/d2b-particles/review-emitters/vob-layer-night.png). Workable content and real base cache/storage have not changed.

**2026-10-31 — M5: smoke circle after r3stopped at decision D2b.**  r3 acceptance: braziers, light and save list are accepted in all angles, and smoke is not. P1 "call it hut smoke in a second" — "no" in `huts` day, day and night, and `huts-north` night. Selection of ready-made PFX ([asset](../reports/content/remaster/harbour-motion/README.md#selection-after-r3-ready-made-pfx-hit-the-limit)): 12 variants, A side and all variants on one `remaster-engine` build from main with #620. Options:
- 5–40  `LIGHTSMOKE` emitters in gaps;
- base `FIRE_SMOKE`, `WATERVAPOUR`, `SMOKE1`;
- the slope of the plume on the wind of the world by the turn of the emitter (40° and 60°).

Outcome:
- best option (40 emitters 40°) raises the apparent proportion of the plume in `huts-north` with 6 up to 32 %;
- contrast to the sky is no higher than +7,5 from 255: particles illuminated by ambient light, and dense smoke converges to the brightness of the sky;
- in `huts`, smoke is gray on the crown, visible on the top of the 2,3 % area, at night from above is not visible at all;
- `SMOKE1` (`MUL`) engine draws with black rectangles;
- wind Demolition (`flock_mode`) engine does not apply.  r3 recorded the opposite.

 r4 packets were not assembled, the layer remained as in the r3. I need my own PFX smoke (D2b): gray is darker than the sky, denser, the growth of a particle in 4–6 once 30life longer 8 s The solution is for the lead reception. Added: `harbour_motion.py bench --only/--name` to reshoot part of the angles.

**2026-10-31 — M5: traffic and night port, ready to be received.** [Asset `harbour-motion`](../reports/content/remaster/harbour-motion/README.md):  `vobs.d/harbour-motion.json`, 13 records layer, no new models. The setting collects [`harbour_motion.py`](../scripts/content/harbour_motion.py) by `harbour-motion-placements.json`.

- **Fabric.** All 17 fabrics NEWWORLD - fabric (`cloth tessellation`). In the game, the banners of the poor quarter and the 2–3 lower sails from the deck become fabric, 2–8 cm / s. Four flags of ship and sail No2, №5 Never: Their centers at altitude 45–62 m the nearest point of the road is in 40,6–59,4 m at the radius of the fabric 40 m straight. The `wave_mode` engine applies the wobble of the material only to water, so these flags are quite high. It's an engine edit, you can't make it data.
- **Smoke.** There are no pipes on the roofs of the port.  `LIGHTSMOKE` (3 + 2 emitter) smoke comes from real `roofholes-2` the two huts (`HAFEN04`, `HAFEN06`) are burning, the rest of the 11 are not smoked. The tavern does not smoke: the hearth under a solid roof. D2b not needed `LIGHTSMOKE` it is blown by the wind and disperses, it does not shine at night.
- **Light.** The original lanterns (17 `oCMobFire` on the square and at the northern pier) burn at night. West Promenade from the C crane to fishermen - 65 m of darkness. It has two braziers in the device roasted fishermen and a mole: a pole, fire, smoke, light 5 m. They stand at the foot of the wall of the Paladin camp along the road to the ship. There are no new lamps on the poles: the light and emitters of the layer burn around the clock, the `oCMobFire` layer does not put, there is no small flame among the PFX. There are no spotlight shadows without `-rt 1`.

 `harbour-life-8 | harbour-motion-2`: 8 pairs are day and night, both of order (`r3-*`). Moving in pairs of frames through 0,7 s: 0,5–2,1 smoke from 255 vs. 0,005–0,3 smoke in the same smoke-free area. C.C1: port at noon Δ p95 −2,35 % (at threshold, noise A), at midnight +0,96 % (in noise). New test bench space — `harbour-night`.

Along the way found: vertical stripes with 5 px pitch in all Ryzen shootings with 30.10. The reason is SSAO in half resolution (`fba25927b`): with `halfResAoFog=0` and without SSAO there are no bands, fog has nothing to do with it. Fixed in [#620](https://github.com/kaifaty/GothicAI/pull/620): SSAO traces from the pixel depth of its block, not from the boundary between them.  `~/gothic-ai/remaster-engine` directory on Ryzen 31.10 has been deleted; the set is reassembled, both sides of the pair are filmed on it. Not included.

**2026-10-30 — M4: third round after second reception.** r4: 10 from 12 PASS; the alley is deflected in both orders - two identical piles of firewood `OC_FIREWOOD_V2` in one pose, the second narrowed the passage to the door by the tower; at the bottom right, we cut our broken barrel. The pile at the tower is removed, the remaining one is turned and tilted, the barrel is moved to the corner to the broken box; in the east, a box of wood was removed, merged in the shade.  `life-8` kit, B `harbour-life-8`, 20 supplements; packet `r5-alley`, `r5-poor-east`. C.C1 `life-base-1 → harbour-life-8` in port: Δ p95 −0,29 %, "in the noise," +20,8 thousands of triangles per frame ([report](../reports/performance/2026-10-30-content-cost/life-base-1-vs-harbour-life-8/report.md)).

**2026-10-30 — M4: second round after the first reception.**  r3: fishers and poor-east are accepted in both orders werft, alley, poor-yard, crane, No. Additives closed windows, door, goats, boat skeletons and passageway; the boxes stood in rows of copies, the lapidary - a box; the straw was read with new yellow boards; the underwear was the brightest spot in the shadow. Done: Stacks, bay, straw, `V3` pile and `V1` logs removed. Wood - heaps of `V2` with different twists. Linen - one, along a blank city wall in the alley; fabric is three times darker, with a damp hem wave. Fish muted, kelp removed.  22 Supplement (was 30), `life-7` Set, side B `harbour-life-7`;  `r4-*` packets – all six angles, both orders. The rule for all seats is included in the plan sheet: no additive enters the frame on the windows, doors, openings, the frame of the boat and the racks of networks. The shadows of the layer are not turned off: the layer is the usual static `zCVob`, at noon the shadows of the low things are short. C.C1 `life-base-1 → harbour-life-7` in port: Δ p95 −0,09 %, "in the noise," +18,6 thousands of triangles per frame.

**2026-10-30 — M4: traces of port life, ready for acceptance.** [Asset `harbour-life`](../reports/content/remaster/harbour-life/README.md): 30  `worlds/NEWWORLD/vobs.d/harbour-life.json` layer in six places of the port - fishing corner, yard by the C crane, shipyard, yard of a poor quarter, alley by the city wall, east courtyard. Three new models on concepts `image_gen` (basket with fish, bucket, rope with linen, set `life-4`), the rest - boxes, heap and bay M3 and visuals of (the game wood, broken barrel, straw). The arrangement collects [`harbour_life.py`](../scripts/content/harbour_life.py): height in the smack of the world, the floor under the nearest point of the path, things near the walls - along the wall with a gap. `building_set.py compose` now transfer files `vobs.d`. Pairs – `harbour-life-4` vs `life-base-1` (`lightfix-2` + `rigging-26`), six angles, both orders. C.C1 `life-base-1 → harbour-life-4` in port: Δ p95 −0,32 %, "in the noise," +26,9 thousands of triangles per frame. Not included: waiting for the reception and gate of the user on the block.

**2026-10-30 — 1: why the number of triangles per frame.** Counter C1 — Vulkan `CLIPPING_INVOCATIONS`: triangles that have been cut off by the slugs GPU, in all frame aisles. The engine packs the earth’s meslets in a single chain per material worldwide (`PackedMesh::packMeshletsLnd`) using the keys "top + feature" and the order of triangles. The piece reassembled in Blender loses the bit match at the original angles normal 98 % of angles (median divergence 4·10⁻⁵), light in 6,6 % (±1/255), and the order of triangles (`order`) does not write. `readWorldChunks` it gives these angles new feature and puts the triangles of the piece at the end, and the meslets of all the materials of the piece are transferred around the world. Packaging emulator: one reassembled `0_0` moves 20 % of 78 triangles of materials in intact pieces; with beaten corners of the base and the previous order - 0,1 %, only the material of the stairs. Hence deterministic counter jumps in angles by ± 100–200 thousand. Against `working-8`: −14 thousand cranes, roof −24 thousand, ladder (+92 triangle in the world) −26 thousand all three +68 thousand, `lightfix-1` (the same reassembled pieces as in the `working-8`) — ±0; replays converge 0,1 %. Frame time is everywhere in the noise. The triangle counter in 1 is therefore not a measure of added geometry until `world_edit` returns angles and base order to the original triangles.

Corrected in M1 ([`chunk_canon.py`](../scripts/content/world/chunk_canon.py)): after Blender the piece is copied as a converter, the original triangles the ones that were not touched by the edits were bytes per byte from the base, with `order`, `flags` and `lightmap` (their exports also lost); check-in. In degenerate triangles of the base (corners on one straight line), Blender writes its normal - their normal is not compared.  Ryzen vs. `lightfix-2` (parts of `working-8`, `stairs-3` and `roofholes-2` rewritten as well) A piece of `0_0` after empty editing in the old form - −26 thousand triangles per frame (in one angle −126 thousand), in the new - +0,7 thousand (0,05 %, repetition spread). But the real edits and after correction move individual angles on tens to hundreds of thousands: cranes on average +5,8 thousand at −53…+185 thousand in angles roofing −43 thousand, all three −53 thousand, although the emulator packaging the barriers of untouched geometry at the cranes do not change at all (added 38 new). The second amplifier was not found: NPC lines are random and between repetitions of one set, and the counter there coincides. The leading session decided not to look for it: the price of editing is the frame time, triangles per frame in 1 - reference ([performance.md](performance.md#price-of-content-set-c1)). Time measurement on a quiet machine ( `gq quiet` applications without strangers in line `main` with `ea8c…`), `lightfix-2 →`: roof Δ p95 +1,08 %, in noise; faucets +2,35 %, at the threshold (Δ p50 +0,31 %); all three edits together +0,54 %, in noise ([report](../reports/performance/2026-10-30-content-cost/lightfix-2-vs-harbour-volume-4/report.md)). The first measurement was next to other people's applications (scatter A about 1 ms): faucets p95 +0,37 %, roof +4,2 %, all three +2,5 %. Measurements - on base `3436f2b…`. In the new importer’s `ea8c…` database (`main` after `d77df9b81`), the edit pieces, `world.json` and `unreferenced.bin` are by bypass the same, the edit records are correct and for it.

**2026-10-30 — M3: acceptance result.** The lead session took a box, a pile, a broken box, a bay, a cannon, a knuckle and a rack: all 14 angles passed in both orders or refused only by the original. The last attempt (`r10`) failed `hut-yard` and `broken-close` – failure in both orders `net-close`/o2 and `fishers-mid`/o1 refusal. By user decision, NETBIG and NETSMALL are removed from the set and remain the original; scattering--a separate line of plan.  `main` Infused, Engine Reassembled to Base `ea8c…`. Final set `rigging-26` (`harbour-rigging-26`): in the control frames of the heap - the original, the final C1 Δ p95 +0,92 %, in noise.

**2026-10-30 — M3: sixth round.** Fifth acceptance: rack, bucket and pile accepted; the worm waits for the user’s decision and does not touch it. Done:
- `seam`  `bake_atlas.py` is placed after bringing the zones to the average: before it illuminated the sidewalls of the boxes and washed away the dampness;
- moss drawers less reaches to the edges and goes in tone along the boards;
- box-cores compressed in satin (`island_scale`);
- box has no nails on the lid, tile bitches softened (`despeckle`);
- normal bays tilted upwards when packing (`lift_normals`): no dark stripes between turns, bay in the frame as the original;
- on the upper beams of the rack four coils in the places of the original, the rollers hang on the rope, the `lashings` rings removed.

User Solutions: A Pile of Original; the pile is the last attempt through the material, otherwise NETBIG and NETSMALL leave the set. Stoop: tiles on the device of the original network (24 cells, twisted cord with a dark border), density as the original, the network under the cover is almost black, the layers are almost parallel. The black spot on the heap in `hut-yard` and the dots on the cover in `crates-path` are not solved: in textures they are not moved in the frame. Set `rigging-25`, pairs `r10-*` in seven angles (`r9-*` - without a heap).

**2026-10-30 — M3: fifth circle.** The fourth technique: boxes, heap, gun, bay and covet are essentially accepted, holding a heap and a rack. Checked that shot collected (SHA GLB in the Assembly, set and Ryzen are the same, `census.json` opens our GLB): the core of the heap was in the frame smooth shell, the beams of the rack – above the frame. Done:
- a heap again: five layers on the profile of the original, a polar grid with a soft contour, the network under the cover is darker, the cell is by the period of the pattern in the frames (5,3 / 4 cm);
- the slant on the bars of the racks came from the tone of moss from one flat wave (`bake_atlas.py`); moss now holds the tree fibre;
- right skating sliding - spindle, the bay tail descends on -y, like the original;
- boxes have a new `seam` pass: the seam of the cover does not break into the dotted line, moss at the edges;
- 1 on `harbour-rigging-16` (+13 % of set triangles): Δ p95 −0,49 %, in noise; `perf_content.py` transmits the selected base to Ryzen.

Set `rigging-17`, pairs `r8-*` across all 14 angles.

**2026-10-30 — M3: fourth round.**  `crane-yard` and `quay-far` were both in both orders. The gun, the cove and the bay in shape pass. The heap in the original place left, the decision went to the user. Done:
- the heap boxes are turned like the original - the rectangle of the smallest area on the tops of each box (the axial dimensions of the turned boxes gave "expanded" small boxes); pens removed;
- broken box - according to the heights of the original (walls key `cuts`);
- carriage - according to the profile of the cheek of the original, with decking;
- a heap - a cell of each visual by the scan of the original, a core from a rolled net, darker;
- bay darker than pavement, the 6 point of the plan sheet rewritten;
- moss squirrel (`detail`);
- the slings are hanging, with a blunt bottom and no twisting; lantern joists.

 `rigging-13` set, pairs `r7-*`.

**2026-10-30 — M3third circle.** Second take: PASS in three 27 verdicts, knecht passed everywhere, bay near - in both orders. Done:
- a bunch of original boxes in place without reflection (reflected led away boxes that the player sees);
- V-A broken box in the end, which the cameras see the box (in the world lies inclined);
- moss stripes along the fiber (`grain` in `moss`), wet streams and dark mud in the crevices;
- jack-box 4 cm;
- core cove;
- gun on the substrate: treasury cone, barrel is thinner, a wall with one ledge and a wedge tail;
- slats instead of slats on the rack.

After the `main` merger, the camera engine was reassembled, the base on Ryzen was chosen explicitly (`3436f2…`): the fingerprint in `game-base.json` indicates the base of the old format.  `rigging-12` set, pairs `r6-*`.

**2026-10-30 — M3: second round after admission.** The first reception returned the crates, the pile, the broken box, the bay, the pile and the rack; gun and shellfish in shape passed. Done:
- the plot is aligned with the frames the (bay and the heap are hills; default 14);
- a heap - ten boxes of three sizes on the original substrate;
- A broken box is one V break at the end;
- harbour;
- squirrel 8,3 cm;
- the rack is rebuilt according to the original design: four racks, paired beams with clamps, canvases with folds, spindle rolls and a column;
- moss Spots - the new key `moss` in `bake_atlas.py`;
- the tone of the boxes is olive-brown, the handles are in two boxes of the heap (retreat according to the plan 2026-10-21).

Substrate (`underlay_check.py`) compares dimensions: all ten visuals - in ±5 %.  `rigging-7` set, pairs `r5-*`. C.C1 at the port `lightfix-1 → harbour-rigging-7`: Δ p95 +1,00 %, Δ p50 +0,03 %, "in noise"; the same number of drawing calls, triangles per frame +304 thousand. (+24 %) ([report](../reports/performance/2026-10-30-content-cost/lightfix-1-vs-harbour-rigging-7/report.md)). First round (`harbour-rigging-5`): +2,75 %, "on the threshold", +328 thousand.

**2026-10-30 — M3: port gear, ready for reception.** [Asset `harbour-rigging`](../reports/content/remaster/harbour-rigging/README.md), setup `rigging-5`For couples and measurements `harbour-rigging-5`: part `lightfix-1` and `rigging-5`, other by-bye like in `lightfix-1`. Nine port visuals that wear 10 string textures are their Blender models based on `image_gen` concepts and original measurements:
- box, a bunch of boxes - reassembled according to the adopted 2026-10-21 plan;
- smashed-box;
- the bay is a new one, like the original, not two, like the market model;
- gun carriage;
- rope-and-nothing;
- net-wire;
- net-dryer.

Goals - from the converted base (`rigging_targets.py`). Network – procedural tile with alpha (`net_tiles.py`): the generator does not give a network with a clean cutout.  GLB has `alphaMode: MASK`, the edges are duplicated because the `doubleSided` engine doesn't read. Assembly, baking on Ryzen with one `gq batch` application and packaging – `rigging_set.py`, Registry of Models — `data/content/prop-models.jsonl`.

Paladin ship carries the same textures in the world's mesh (rigging `ROPE_01` 1 230 m², guns portages, crates). The moderation agreed: in M3 only objects, visual substitution; textures by name are not replaced, the ship and the grates with `CANONHOLE` remain the original. Ship – a separate line "Paladin ship" in the plan, starting with the consent of the user to the plan.

Four rounds of fitting by measurement of personnel:
- the nets were almost invisible;
- the boxes were cleaner and yellower than the original;
- the sleeves were four times lighter;
- box came out purple.

Blind pairs `r3-*` on 14 angles in both orders and `r1-*` on concepts lie outside the box git.

**2026-10-30 — M2 done** ([PR #572](https://github.com/kaifaty/GothicAI/pull/572)). Three blind-acceptance laps; the leading session took the roof (`r4-huts-east` PASS, REJECT in `r4-front/order-2` – on the frame `lightfix-1`) and the decking of the cranes (points  PASS is preserved in all four `r4` verdicts, the ends of the boards are read in one order of two). The staircase from the yard is darker than `lightfix-1` at 13–16 % (`r4-stairs-yard` REJECT in both orders of magnitude); the user accepted as is: "Accept as is (recommended)". Shadow on the steps - an honest consequence of the volume, the threshold ±10 % in tone for the real steps in place of the drawn is not applied. Known remains recorded in README Assets. C.C1 noiselessly; jumping of triangles per frame (+16 thousand +68 thousand +1,1 thousands in) the world - the transfer of meslets, analysis - in the entry "C1Why does the number of triangles per frame jump". Workable content untouched: `working-9` is turned on after the entire quarter, the user decides.

**2026-10-30 — M2: port volume, three edits ready for acceptance.** Instrument M1 three edits of the world, each in its own set over parts `working-8`with the blind, the blind, the blind, the Ryzen and reviewer packages:
- [shackle-edge](../reports/content/remaster/harbour-roof-edge/README.md) — `roof_edge.py`, `harbour-volume-2`: end of the gontins of the lower row at the seams `roofs-8` with the starting row, the steps of the rows on the pediments; +12 260 quadrants (`0_-1` +4 424 on top of dips, `0_0` +7 836);
- [crane-flooring](../reports/content/remaster/harbour-crane-deck/README.md) — `crane_deck.py`, `harbour-volume-1`: edge of boards 8 cm, on the ends - the ends of boards with end rings and slits, linings in volume on four cranes; +1 176;
- [barracks](../reports/content/remaster/harbour-stairs-kasern/README.md) — `harbour_stairs_kasern.py`, `harbour-volume-3`: two marches on the 8 steps as high as the first ladder (28,1 cm vs. 26,7), each step has its own painted period, the steps with the slope of 25°, they walk on them; +92.

The two points of the plan did not coincide with the world. No wooden berths in port: `HARBOUR_WOOD_IRON_01` lies on cranes. `HARBOUR_STAIRS_03` it stands only at the portal of the temple in the lands of the trolls, outside the quarter. The leading session decided: the decking of cranes, silhouette and size of cranes do not change; ladder barracks. Line M2 higher-than-than-tightened. In M1 added `ctx.chunk` (Previously, the name of the working copy was there. `base`) and `ctx.base_chunks`flooring A and B cross-border. Roof lesson: `roofs-8` square ends with a skateboard, and on the eaves its strip is visible on 5–9 cm. In the first shoot, it was read with a bright new bar along the edge. All three edits together - set `harbour-volume-4`. C.C1 at the port `working-8 → harbour-volume-4`: Δ p95 −0,05 %, Δ p50 +0,04 %, verdict "in noise"; +16 thousand triangles per frame (+1,3 %), drawing calls the same number ([report](../reports/performance/2026-10-30-content-cost/working-8-vs-harbour-volume-4/report.md)).

Build lesson: first measurement yielded −44 thousand triangles per frame with one additive. The reason is that `working-8` cannot be reassembled from its `composition.json`: the materials of the `OWN_ROOF_HOLE_SHADE` and `OWN_ROOF_HOLE_WALL` failures lie in it but not in any of its parts (`roofholes-2` in staging - only `worlds/`). The sets assembled from the parts were left without them, and the engine did not draw the edges of dips and ends. Now the materials are part `roofhole-materials-1` (`roof_hole_shade.py`files casually `working-8`).  `harbour-volume-1…4` Comparisoned with `working-8` over SHA: Only M-Slices Differ2. In `working-8`, the counter between the two measurements diverged to the 703 triangle (0,06 %), the counter itself does not float. Reviewer’s frames and packages reshot on corrected sets.

Refinement after the first admission: pairs removed against `working-8` (it already accepted `roofs-8` and dips), stairs - with steps inclined to 25° (vertical in the shadow of the walls came out almost black), the edge of the decking - with its sweep of the ends, the steps of the gable do not go to the wind beam. **M1vertex.**  glTF 's export from Blender 5.2 wrote `COLOR_0`, the baked light of the Gothic vertices that reads the engine - only for the primitive of the first material of the piece, the rest have white 1,0, without alpha. So all the right pieces were given, including `stairs-3` and `roofholes-2` from `working-8`: light 25 680 from 25 758 starting angles were 1,0 instead ~0,34. The reason is an error in the `manage_material_info` of the exporter: the second and further materials received the layer key instead of the name `COLOR_0`. `world_bpy.keep_vertex_light` corrects this before filling in the color and writes RGBA; `bake_light` it sets the base light to the original tops, the new one from the four neighboring tops of the base.  `chunk_glb.check` compares light from each angle of the original geometry to the base; test-piece. `stairs-3`, `roofholes-2` and all the edits M2 reassembled, all of them "0 change-light". The `stairs-3` and `roofholes-2` patches will go to the next workset, the user includes it; work Content Not Touched. For pairs after correction side A - `lightfix-1`: `working-8` with corrected pieces, without edits M2. The frame fix is not visible: the frames `working-8` and `lightfix-1` `stairs-3` (from the square) and dips (from the inside of the hut) coincide pixelally, the front hut differ 4 pixel - outside the day the engine, apparently, does not use this light. Tone of editing M2 I have not been judged by the wrong light;  `reports/content/2026-10-harbour-stairs/vertex-light.jpg`, `reports/content/remaster/harbour-roof-holes/vertex-light.jpg` (original | `working-8` | `lightfix-1`).

**2026-10-30 — C.C1.**  `scripts/perf-content.sh` and Vulkan profile meters added
triangle/draw calls. SHA-256  `working-8` set verified during transfer;
all 24 attempts on Ryzen have passed four angles, results and CSV archived.
The main comparison and both calibrations are in the noise p95 2 %; step-step +5 %.
Previous criterion for the spread of two repetitions is canceled by the user,
reports recalculated without new games. Numbers and rule - in section C1 higher.

**2026-10-30 — D1.** Static mixes and light, removal and shift of unsaved static `zCVob` over ID, layer recovery when loading the preservation. User solution: Saved classes (including items, NPC, chests, and doors) are explicitly rejected. The layer code is separated from the base format; previous SHA retained. Format, `content-convert check-vob-layer` check and switch - in [world-view](asset-migration.md#world-data). No scale: models are created in the present size. Proven: `gothic-vob-layer-test` — 1038 checks, Mac build, fake `graph` — 13/13; in NEWWORLD the hero stops in front of the test cube with `mesh` and he goes through it with `none`.

**2026-10-30 — D2.** Layer supports `kind: "emitter"` with the name `pfx` from the base programs: register is not important, `.pfx` is optional; unknown name rejects the entire file. The emitter is a regular `zCVob` with a PFX visual, without collision and recording in save; regular visibility, range and sound are preserved. Contract – **1057 check-up**: four effects, file error, switch, save and NEWWORLD → OLDWORLD → NEWWORLD without take. `engine-targets.sh` (Ryzen + Mac)  fake `graph` **13/13** passed; SHA base. `vob-layer`  Ryzen with a time fixture `--collision mesh --emitters` applied 4 recording, reached `[bench] done`, code 0. Day and night frames and magazine: `.bench/d2a-emitters/emitters/{vob-layer-day.png,vob-layer-night.png,game.log}`; proof-copy SHA-256 — `/mnt/shared/gothic-ai/d2a-emitters/evidence/`. The work content and the source base have not changed.

Refinement after second reception. Roof accepted (6 PASS, both REJECT - by frame `lightfix-1`); trifles corrected: the black seam at the wind beam was the side of the wedge of the row in the shade - the wedge now comes to naught, the side in the tone of the shingle dark (columns along the seam of the seam 80 percentage 95 %, the longest period 56 px instead 97); light thread above the ends - painted skateboard, covering now from V 0,994 on all eaves; the slits were in the open, and the starting line had no top; dotted at the beam - new tops lay over the ramp at 3 mm and twinkled with it, now come out of it. Flooring of cranes: on the ends and cut corners - the ends of the boards in 26–30 cm with slits 2–3 cm, its take-out to 4 cm and its end rings (`NW_NATURE_BARKRINGS_02` of the original), the bends of the linings are removed, the angle converges. Staircase: the step was taken a light strip of the period, its strokes without seams in the shade were read with wet marble; now each step takes its entire period, the step is a stone with seams. Vertical steps at the request of the leading session are checked by five samples and did not pass in tone: the sun behind the stairs, the steps of the lower march lie in the shadow of the step above them, the normal and the band of texture do not change this. Issued: slope 25°, normal ramp; from the courtyard, the lower march 47,0 vs 51,1 at `lightfix-1` (−8 %), the upper 47,7 vs 47,2. C.C1 port `working-8 → harbour-volume-4`: Δ p95 −0,80 %, Δ p50 −0,07 %, in noise ([report](../reports/performance/2026-10-30-content-cost/working-8-vs-harbour-volume-4-round3/report.md)). Triangles per frame +68 thousand (+5,4 %): in the past, the measurement was +16 thousand, although in the world only 1,1 thousand (total +13,5 thousand was added.).

**2026-10-30 — M1: the tool of editing the world is made.** [`world_edit.py`](../scripts/content/world/world_edit.py) squirrel. `harbour_stairs.py`  `roof_holes.py` became edits: `edit(ctx)` function over the piece mesh. The registry keeps a list of edits to the piece. `build` applies it to the original base, so that the edits M2 piecewise `NEWWORLD/0_-1` lay over the sinkholes. Before the issuance there is a reconciliation: borders with neighboring pieces, new open edges (the edit announces its own), materials, triangles and area according to materials. Reassembly gave `stairs-3` bytes per byte, and `roofholes-2` the same triangles, UV, normals and materials: the order of the vertices after the exact boolean from launch to launch is different, so the issued file is not rewritten. The notes of both edits in `world-edits.jsonl`. The Contours of `roof01-holes.json` Failures Now in git. The reconciliation collision is not separately checked: the report shows the area of materials without collision, and the walking checks the test bench in the game.

**2026-10-30 — plan.** The user asked for a plan for all points and execution in a row: the leading session orchestrates, performers and receivers are launched step by step. Plan - section above. Port Hut (`hut-10`), House by Market (`market-15`), Promenade (`quay-4`) and Staircase (`stairs-3`) are already in the city `working-7`; hut roof failures taken in the game 2026-10-26; the user decided to include them now.

**2026-10-24 — port-staircase.** First edit of the geometry of the world: [12 stage-level](../reports/content/2026-10-harbour-stairs/README.md) instead of drawn on the ramp, they walk on. Not included, waiting for the user.

**2026-10-24 — plan.** User: We would "still have to think about what models we could make better and more modern... to reflect on how we could improve the way the world works to make it feel more alive". Border Decision: We "can improve on different aspects of preserving the atmosphere. We can add various details and improvements freely".
