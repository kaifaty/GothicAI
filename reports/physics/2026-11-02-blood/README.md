# Blood: Investigation, Purpose and Acceptance (8 step, 4 step)

 2026-11-01 user decisions: Blood is needed and she's evidence - NPC notices her. Rules of traces and deadlines - in [trace](../2026-11-01-traces/README.md). Here is what we found before the first attempt (the rule of "new - first research"): how blood looks in fact, how others make it, what our engine knows how to do. Hence the purpose of the step and the method of acceptance.

## How this works in practice

- **Colour and drying.** Fresh blood - a rich dark red, wet shine. Oxyhemoglobin is oxidized in methemoglobin in two phases: quickly in the first hours, then slowly;  12–24 h dark brown spot ([PLoS ONE 2011](https://pmc.ncbi.nlm.nih.gov/articles/PMC3137592), [Kearse](https://www.shroud.com/pdfs/kearse5.pdf)). Speed is highly dependent on temperature.
- **plough.** The size of the puddle is determined by the volume and wettability of the surface ([Laan et al. 2016](https://pubmed.ncbi.nlm.nih.gov/27592141/)).  15 ml meadow on ceramics: clotting 0–4,5 h, gel to 20 h, solid to 37–40 h ([PMC7248111](https://pmc.ncbi.nlm.nih.gov/articles/PMC7248111)). The edges dry first, the puddle cracks. Fatal blood loss - 1,5–2 l; flat-floor 1–3 mm, that's about the order 0,5 m² litre. Earth soaks up: the spot is smaller, darker and without shine.
- **Drops.** Passive drop in the first 1,5 m of fall is almost not slowed down; the higher the drop, the larger the spot, to the terminal speed ([Williams et al. 2014](https://cronfa.swan.ac.uk/Record/cronfa32277/Details)). The smudges are placed in the direction of impact.

## How other projects handle this

- **Deferred decals (deferred decals).** The box projects the texture to the depth of the scene already drawn and rules the albedo and roughness in the scene GBuffer. This is the standard for deferred renderers: Unreal, Frostbite. Pitfalls:
  - stretching on steep edges - it is treated with angular attenuation ([bugnet](https://bugnet.io/blog/how-to-fix-decals-stretching-on-curved-surfaces), [UE forum](https://forums.unrealengine.com/t/decal-alignment/326732));
  - decal falls on characters and moving objects, if not to divide the passages;
  - re-drawing (overdraw) with large boxes.
- **Grid decals.** The triangles of the world are cut off by a box at the moment of its appearance. The shape of the surface repeats exactly, but pays CPU when appearing and memory.
- **A meadow growing on the threshold.** Gray map of spill; and then the threshold comes down, and the edge flows unevenly. This is how puddles grow in Hitman and The Last of Us. In TLOU2, the blood on the characters is a separate render target ([SIGGRAPH 2020](https://history.siggraph.org/?p=76957)).
- **Limits.** Limits are put everywhere: Fallout 3 holds the decal 10 s Dying Light 2 is about 60 s Bannerlord — 150 tel.  Hitman Trap – Blood without NPC reaction, empty decoration.
- **Original Gothic 2.**  `Gothic2.exe` has a `zCAIPlayer::AddBlood`, "Blood Decals Emitter", "Blood Trail Emitter"and option `bloodDetail`. So particles, spots on the floor and traces. Jivat nothing does that.

## Our engine's capabilities

Code analysis - by `Jivat` on `main` (a784b69cb).

- **renderer.** Order: `drawGBuffer` → shadows → lighting → water → `Multiply` → fog → `Translucent` (`common/graphics/renderer.cpp:634-795`).
  - GBuffer:
    - `gbufDiffuse` RGBA8 — alpha bits of `encodeHintBits` (prompts plane, alpha test, water);
    - `gbufNormal` R32U — packed normal, you can not mix;
    - `gbufOrm` RGBA8 — roughness;
    - depth `Depth16`.
  - The depth can be read with texture during the passage: so does it `drawShadowResolve`.
  - World position re-established through `viewProjectInv`, given shift in world start `originLwc`.
- **There are no projected decals.** ZEN-decals are flat quadrangles or sprites of particles (`common/resources.cpp:2226`, `common/graphics/objvisual.cpp:361`). There is no depth shift in `RenderState`. There is no separate mask for recording color or mixing alpha. Without them, the box will ruin the bits of hints in alpha albedo, so you need edits Tempest.
- **Guild blood fields.** Readable (`common/game/gamescript.cpp:399-432`) but not used by anyone.  G2 scripts only contain monster blood (data from the `GOTHIC.DAT`); the people are taking the `PFX_BLOOD` engine and `ZBLOODSPLAT2`.
  - Meat beetle and liar - `BQM_Meatbug`, yellow-green.
  - Scatterer, wolf, rats, beetles, snapper, mole rat - `BQM_Scavenger2`, dark red.
  - Zombies - `BQM_Zombie`, rags.
  - Golems - `BQM_Golem`, stone crumb.
  - Skeletons are only emitters, no spots.
  - Undead orc — `blood_disabled`.
- **Textures of the original:** `ZBLOODSPLAT0..10`, `ZBLOODPOOL`, `ZBLOODSPOT`, `BQM_*`, particle `PFX_BLOOD` (`BLOOD1`), `BLOODWATER`. Low resolution (32–256 px). We take the idea, we draw our textures.
- **Where blood is born.** The blow is counted in `Npc::takeDamage` near `addWeaponHitEffect` (`npc.cpp:5418`), before HP is written off, so the fatal blow also gives blood.
  - Point of impact: `MeleeBladeContact::point` in close combat, `Bullet::impactPoint()` in the arrow.
  - Direction: blade speed or arrow speed.
- **Surface.** `DynamicWorld::ray` gives the point, the triangle material (`STONE`, `WOOD`, `EARTH`, `SNOW`, `METAL`) and the sector.
  - Normal is filled only by the landscape.
  - Water - separate request.
  - `World::isIndoor(pos)` there is, but not free: we call once when you appear.
- **There's no rain in the engine.** `wld_israining` not implemented. The rule "in rain 4 times faster" will not be turned on until the weather is out.
- **Traces.** `World::PhysicsTrace` and `body` (`common/world/bodytraces.h`, save records with magic and circuit) - a ready-made sample for the `blood`.
- **Measurement of price.**  Metal has a `JIVAT_GPU_PASSES=1` and a pass mark `setDebugMarker`; `JIVAT_GPU_SKIP` switch off the passage for comparison (`docs/performance.md`).

## User decisions 2026-11-02

- **Number - as in life:** puddle 0,3–0,6 m² bottom dead man, splashes 10–40 cm.
- **Blood on the characters themselves** (wounds, clothing, blades) – a separate step after 4e 4in.

## Purpose of step

Blood shows where the person or beast died and lives by game time like a real one. Made Modern: Decal on the Surface, Not the Original Sprit.

1. **Spraying when hit.**
   - When: A flesh hit with more 0 if the guild's blood is not turned off.
   -  `PFX_BLOOD` particles at the wound.
   - Spot on the ground or wall behind the wounded in the direction of impact, within the `blood_max_distance` guild.
   - Size grows with damage, to the ceiling.
2. **The meadow under the dead.**
   - The first minutes grow: fast at the beginning, then slower.
   - Size by body weight.
   - Uneven edge on spill map.
3. **Surface view.**
   - Stone, wood, metal: a puddle with shine.
   - Earth: the spot is smaller, darker and matte - absorbed.
   - Snow: brighter.
   - Water: no decals, just a cloud `BLOODWATER`.
4. **Ageing.**
   - The wet shine goes away in tens of minutes.
   -  12–24 h color brown.
   - Then the spot thins until the end of the term: on 24 h street, in 3 room of the day.
   - Rain - when the weather will appear.
5. **The blood of the guilds - according to the original plan.**
   - People and animals are red.
   - Beetle and dragon are yellow-green.
   - Zombies are dark with scum.
   - Golems are a stone crumb.
   - Skeletons without spots.
6. **Limit** — 256 decade. The first to leave the old splashes, and the puddle under the body-footprint holds as long as the body lives.
7. **Trailing by drag** — step-by-step 4d. along with the dragging. There's only the entry point: "Put a blood smear on the way.".
8. **Evidence.**  `blood` trail (v60 protocol, reservation worth it).
   - NPC notices blood in 15 m with visibility check, once per pair of NPC-track. Stimulus — `trace_found`.
   - Suspicion is the rule of the chest, like the body.
   - The meadow under the body does not give a second finding: the body is already traced.
   - Blood without a body - the wounded left, the body was dragged - separate evidence "someone was injured here".
   - Blood enters the save with age.

## Approach

- **Delayed decal boxes.**
  - "Blood decals"– just after GBuffer statics (landscape and static meds), to characters and moving objects. That's not how blood falls on people.
  - Passage writes albedo (RGB) and roughness (ORM); normal. The gloss gives you low roughness.
  - Angular attenuation versus stretching.
  - Range - up to 40 m.
  - In Tempest add a color recording mask to avoid spoiling bits of hints in alpha albedo.
- **Accuracy of depth.** `Depth16` rough-forward distance-restoration. Check for 40 m. Precise `sceneDepth` (R32F) only appears after lighting, so if the spots float, shorter range or grid decals remain.
- **Textures of their own.**
  - Atlas of splashes and drops, map of puddle spill, monster variations.
  - Channels: alpha coating, thickness (darker and shinier), spill threshold.
  - I draw by `image_gen`-concepts and procedurally.
- **Blood records** —  `World`: position, normal, size, appearance, guild, time of appearance, `isIndoor`, material. Your save, like `stuck-arrows`.
- **Flag** `[GAME] blood=1`; `=0` — like main.

## Acceptance

- **View takes the user's eyes on the video in the game.** The numbers below are limiting only. The test bench shoots clips and couples of frames:
  - the battle on the stone of the city and on the ground: splashes on blows, death, puddle grows;
  - same place 1 h through 12 game-time;
  - wolf, meat beetle, zombie, golem, skeleton;
  - wall-blood;
  - water.
- **Restrictions:**
  - the adult man's pool on a rock 0,3–0,6 m² via 3–5 play-minute;
  - on the ground, 50–70 % of this area;
  - spray-spot - 10–40 cm;
  - there is no blood on the characters or objects;
  - there is no stretching on slopes steeper than 60°.
- **Price for Mac:**
  - 256 decals in the frame - p95 frame +0,2 ms or less, a pair ON/OFF;
  - diagnostic run with `JIVAT_GPU_PASSES=1`, pass "Blood decals" separately.
- **Evidence:**
  - e2e — the guard finds blood without a body and suspects only the one he saw next to him;
  - with a body, one find, not two;
  - the save in the middle of drying loaded with the same age.
- **Native contract:** ageing and timelines (street and room), limit and order of displacement, `blood_disabled`, flag switched off.

## Who's doing it

- **Claude:**
  - view: textures, shader and passage decals, editing Tempest;
  - user-slip.
  - The code for these steps (is mine visual work rule).
- **Executor (Codex or Subagent):**
  - blood records and their timing, save;
  -  `blood` v60 track and server;
  -  e2e scenario and contract.
  - It's without a view: the position and size of the spot it gets from my appearance code.

## View: How it's done

- **Passage.** Boxes-decals instans after GBuffer and to shadows and light, without its depth: fragment
  takes the depth of the scene, restores the point, and throws everything out of the box. Half-thickness of the 6–14 cm
  and fading away at the angle between normal scene and normal spot (`smoothstep(0.45, 0.75)`) do not give blood
  lie down on the characters and stretch out on the slopes steeper ~60°.
- **Color is a multiplier, not a paint.** The first variant mixed the color of blood with albedo alpha and gave
  flat-robe. Now one mix of `dst·(1 − a + a·k)` for both purposes:
  albedo is multiplied by the color (of blood thin - red, thick - almost black and red, dried - brown,
  the earth is darker and deafer,)so that the earth and stone are visible through the spot;  ORM is written only in the G —
  roughness falls to ~0,06 in fresh thick puddle. Alpha albedo (bits of clues) and R/B/A ORM
  closed recording mask: added to Tempest  `RenderState::setColorWriteMask` (Metal, Vulkan, DX12).
- **Forms.**  4×4 Atlas is built in code (`BloodDecals::buildAtlas`): 12 splash (core, spikes, drops with
  tails, three spans) and 4 puddles with a map of the time of arrival of the front (B), on which the puddle spreads.
- **Where to lie.** Sprays - along the beam from the wound along the impact: wall (|n.y| < 0,7) or land below the point in
  0,6 guild-range. Meadow – via 1,5 after death if the body has bleeded in the last 30 game
  minute; center - side of the spine on the side of the wound (bone closest to the last wound), 25 cm +
  0,65 radius from the axis: the puddle under the center of the body was completely hidden under the body. One death, one
  puddle: the launch is tied to a one-time mark of the body trace, blows to the body in the ragdoll do not repeat it.
- **Curves** (`BloodDecals::look`,  t)game minutes: Spreading out `1 − e^(−t/1,15)`; glitter
  ~8 mine and go by the hour; darkening `1 − e^(−t/300)`; the last fifth of the term is pale.

### Species checks

- `blood-probe`: puddle laid in 06:00, at noon - brown dried spot, in 18:00 in place.
  Past "'disappearance'" puddle through 12 - I was wrong in the test environment `shot` it is written at the end of the frame and the next one is
  the team in the same frame already moved the clock - each frame is now waiting.
- `blood-look`: paladin kills bandit on Onara field and harbor pier. At the pier, a puddle comes out from under
  body, spreads beyond ~15 with and beyond 10 h darkens to brown; the earth is very heavy in blood, the puddle is visible
  weakly. Stand recordings: two splashes and puddles to death (36 cm on the ground, 45 cm on the pier tree).
- Debugging of boxes (temporary shader, not in code) showed that the box of puddles is on the side of the
  body, and atlas (dump from the engine) - that the front map reaches the edge of the puddle.

### Cost

Mac M1 Pro, 1600×1200, Metal; 256 stains with a 20 mesh around the hero, almost all in the (frame worst case).

| Variant | "Blood decals"Pass, vertices + fragments, median | p95 ON − OFF (by 2 pair) |
|---|---|---|
| Two passes (albedo, ORM), 256 spots | 0,18 + 0,28 ms | +6,9 ms – noise: OFF runs diverge on 4 ms |
| One pass, 256 | 0,17 + 0,24 ms | — |
| One pass, without a ORM (goal experience) | 0,17 + 0,24 ms | — |
| One pass, drawn 128 of the nearest | 0,13 + 0,19 ms | −1,6 ms (31,3 vs. 32,9) – within noise |

His work of passing in the worst frame - ~0,3 ms; the entire pass interval (0,66 ms median) includes
overhead of a separate passage on the tiled GPU and overlaps with neighbors, it is not summed up.
 2026-11-02 user decision: Draw no more than 128 of the nearest spots in 40 m (`BloodStains::DrawLimit`);
in the world they are still up to 256, all remain evidence.

## The evidence: how it was done

Records, deadline, save and trail `blood` (v60) - no view: decals and spot spots on impact and death makes render part of step.

- **Records.** `World::addBloodStain` gives out a number that is not reused and puts a `bornAt` on the game clock if it is 0. `World::bloodStains()` render. Rules - net functions in `common/world/bloodstains.h`:
  - `add` —  256 (`evictIndex`: first to leave oldest spot; the body puddle that is still in the world is the last);
  - `sweep` — once-game-minute `sweepBodies`outside 24 h, indoors 3 the day is when the body is gone with the (body `bodyId` - body trace number from 4b);
  - `evidenceGroups` / `traceGroups` — spot-indications in 200 cm from each other (single link) - one trace; the group with the puddle of the body in the world does not give;
  - `sightPoints` — center and 4 points at the edge of the radius, at 5 cm above the surface at normal.
- **Track.** `id` — `<мир>:blood:<номер самого старого пятна>`, position and points of view - from the largest, `age` - from the freshest; "name" "orpool". No culprit.
- **Save.** Optional `worlds/<мир>/blood-stains` recording, `BLD1` magic, circuit 1; the format of the save has not changed, old saves are loaded without blood.
- **Flag.** `[GAME] blood=1`; `=0`, Marvin `toggle blood`, `BLOOD=0` in test benchs: spots are not added, existing ones leave in the next minute, there are no traces. Place the spot with your hands - Marvin `blood <waypoint> [pool|splash] [radius_cm]`, bridge - `debug blood` (`waypoint`, `near`+`distance` or `npc` – puddle under the dead).
- **Server.** The first sighting was the same `trace_found` with the words, "found blood... here someone was injured.". Suspicion of Assault (`crime: "attack"`) - according to the Chest Rule near the freshest spot: hero through `Crimes.suspect_blood`, people through `NpcCrimes.suspect_blood`. Anyone who saw the attack or murder within ±30 minutes does not suspect it; I didn’t see anyone, "you don’t know who or who".

Checks 2026-11-02:

| Verification | Outcome |
|---|---|
| `gothic-physics-contract` (Ryzen, `testBloodStains`: timing, displacement, `isEvidence`, flag, groups and body puddle skip, points of view) | passed |
| Gathering a game Mac (`-Wall -Wconversion -Werror`) | assembled |
| The `blood-stains` ON (Mac, Ryzen test bench was occupied by the queue) | 8 stains → 4 trace;  17 min age 17–18; the body went → the puddle went, the spot next to it became the fifth after;  1 (indoors) remains after a day, through 3 of days — 0 |
| OFF test bench (`BLOOD=0`) | 0 stains and 0 marks at all steps |
| Save: `blood-stains-reload` + `scripts/blood_stains_compare.py` | 8 spots: same numbers, positions, `bornAt`, view, `bodyId`; 4 same-footprint id; minute 738 → 738, age 18 → 18 |
| `test_found_blood.py` | 14 tests, passed |
| e2e `blood_found` (Mac, Ryzen busy) | 21  0 checks: (a) the hero seen 12 minutes before blood is suspected of assault, Wine (2 hours) is not; () no one saw the hero, no suspicion; (c) a puddle under the body of Malet - one body find, no blood found |
| `scripts/check.py run` | launcher 38, scripts 179, content 2 — passed; server under load Mac (load ≈ 500–880) gave temporary failures `test_bodypilot`, `test_fates`, etc.; under normal load, these 8 files are passed – 949  |
