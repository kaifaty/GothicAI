# The world is a world of world, and the world is a (world of world)

Detailed analysis to [README.md](README.md). The ratings are given in two phases ("all downloaded at once" and streaming); the order of steps and summary estimates of the plan - in README, they are the main.  README load time measured, not estimated. The code is referred to by `main` = `13aba4226`, the path from `Jivat/`.
Data taken from the converted database `worlds/{NEWWORLD,OLDWORLD,ADDONWORLD,DRAGONISLAND}` (base cache on the Mac). The scoring and scoring of the scoring are in [`tools/`](tools/).
The guesses are marked **(guess)**.

---

## 1. Coordination systems

**How the chunks are made.** The triangle enters the chunk along its centroid in the plane Gothic X/Z, step 6400 cm (`common/worldchunks.cpp:373-383`). So the name of the Chunk `x_z` is an index in coordinates Gothic. In glb, the vertices lie in cm, the X axis is reflected (`gp = {-x, y, z}`, `worldchunks.cpp:407`), the node has a scale 0.01. Large triangles (sea, backs of mountains) go beyond their chunk. The following is a complete listing, and 1-/99- The tops.

| Peace | chanc | trio. | X, m (min / p1.p99 / max) | Z, m (min / p1.p99 / max) | Y, m (min / p1.p99 / max) | Waynet X / Z, m | point |
|---|---|---|---|---|---|---|---|
| NEWWORLD | 403 | 473 502 | −559 / −135..868 / 996 | −820 / −361..435 / 886 | −230 / −15..91 / 176 | −108..877 / −440..471 | 2959 |
| OLDWORLD | 429 | 87 963 | −768 / −619..588 / 1090 | −599 / −415..402 / 674 | −160 / −40..123 / 200 | −614..575 / −421..428 | 1408 |
| ADDONWORLD | 371 | 331 888 | −1188 / −462..355 / 450 | −384 / −297..358 / 1025 | −185 / −67..17 / 103 | −415..383 / −297..361 | 1510 |
| DRAGONISLAND | 290 | 93 002 | −756 / −395..336 / 617 | −1068 / −837..337 / 449 | −535 / −101..109 / 212 | −255..−91 / −196..364 | 315 |

**All three worlds are built around the same origin of coordinates and overlap strongly.** The dense core of each (Canks ≥200 triug.) occupies approximately ±450.900 m. Without shifts, they can't be merged.

**Transitions between worlds** (`oCTriggerChangeLevel` and points of origin from `vobs.json`, in meters, Gothic XYZ):

- Passage, NW → OW. The `NW_2_OW_ORETRAIL` trigger is on NW  (307, 50, −461).  OW hero appears on the `START_OW_ORETRAIL` (66.6, 65.2, 410.7). The shift of OW, where these points coincide: **(+240, −15, −872) m**, or (+4, −14) chunka. Directions agreed: from Khorinis to the pass go to −Z (south), in the Valley the hero appears at the northern edge (+Z).
  - With this shift **the thick chanks (≥200) do not overlap at all: 0**. At the threshold ≥100, 1 chunk crosses. At ≥50 — 7 chankov. Primary ≥10 — 27. Among all the non-empty chunks common 57;  12 002 of the NW triangle and 10 234 triangle OW. These are the backs of the mountains on both sides.
  - **Conclusion: The valley rises south of Khorinis with almost no conflict.** Cut and sew the mountain backs at the junction and the pass itself. Altitudes diverge by ~15 m; matching of relief at the junction is not checked **(I guess you need a hand-stitched stitch)**.
- Abandoned mine, NW → OW.  `NW_2_OW_ABANDONEDMINE` trigger in NW on (281, 56, −356), `START_OW_ABANDONEDMINE` output to OW  (49.4, 59.3, 264.1). Hence the shift (+232, −3, −620). He's ** 250 m is different from Z m** with a shift over the pass. The mine will remain a teleport, or it will have to complete the ~250 m tunnel.
- Portal to Yarkendar.  `NW_2_ADDON_CHANGELEVEL` trigger in NW on (826, 39, 299), `START_ADDON` input to ADDON  (47, −9, −16). If you dock on them, the shift will be (+779, +48, +315) m, and then ** 222 chanks intersect, of which 51 is dense**. You can't put it in. Portal on the plot of the magical, geometric worlds do not necessarily connect.
  - Without intersections, the Yarkendar stands up when the Z shift to the +5 of the chunks and X is not less than **+1344 m** (taking into account only dense chunks) or **+2176 m** (taking into account all of the chunks). You can put it the other way. Communication remains a portal-teleport within one world.

ASCII-map of dense chunks: NW = `N`, OW with shifted pass = `o`. Lines go on Z in metres.  z = 448.−128 is not available, only `N`.
```
-320 .....NNNNN.NNNNNNN..
-384 ..........NNNNNNN...
-448 ........N.NN........
-512 ..........oo........
-576 ..........oo........
-640 .....o.o.oo.........
-768 ooo.oooo.oooo.......
```

**Total dimensions.** If the valley is in the south and Yarkendar is in the east everything fits in roughly X −800.+3300 m and Z −1500.+1350 m.

**precision float.**
- In cm 3.3e5 cm < 2^19, step float32 = 2^(18−23) cm ≈ **0.03 cm**.
- In Jolt positions in metres (`CollisionWorld::toMeters`), `DOUBLE_PRECISION OFF` (`CMakeLists.txt:218`). At 3 km step ≈ 0.24 mm.
- Render is already working in coordinates relative to the camera (`camera.h:127-135`, `viewProjLwc`, `originLwc`).
- V Daedalus the positions are stored in whole cm 3.3e5 far 2^31.
- **Accuracy doesn't block anything.** The change: the constant `DynamicWorld::worldHeight = 20000` (`physics/dynamicworld.cpp:50`) and `setBBox` in `collisionworld.cpp:3441` are taken on the world bbox; they are sufficient to count for the total bbox.

**Name conflicts between NW, OW and ADDON:**
- **Waypoint'you:** the only two are `TOT` (in all three) and `START` (NW and Q OW).  5 870 names are unique.
- **Logical vob's** (`zCMover`, triggers, `oCMob*`, `zCCodeMaster`, `zCMessageFilter`, etc.): **0 coincidence**. `Wld_SendTrigger` nameless.
- ** BSP (Sectors Room Portals):** 154/38/74 name, 0 matches.
- **Freepoint'you:** OW  ADDON shares 22 with the name `FP_ROAM_BF_*` and `FP_ROAM_MC_*`.  FP search is prefixed and close, so it doesn’t interfere with that.
- **Names of objects** (`ITFO_*` and like that,) they match in hundreds, but they're not keys.
- NW  DRAGONISLAND shares 81 waypoint of the ship `SHIP_*`. DI remains separate.

---

## 2. The Life Cycle of the World in the Engine

**How the world loads.**
- The world is always full. `World::World` (`world/world.cpp:116-189`) trigger `Resources::loadWorld` (`world.cpp:122`, `resources.cpp:375`). The one with `tryWorldData` (`worldbase.cpp:13-76`) reads all the chunks in one `asset::WorldMesh` (`readWorldChunks`, `worldchunks.cpp:614`, `worldbase.cpp:62`). Chunky is only a storage format, they are not in the random.
- This whole mess is built right away:
  - `DynamicWorld` (Jolt) — `world.cpp:129`;
  - `PackedMesh(PK_VisualLnd)` → `WorldView`/`Landscape` — `world.cpp:135-136`;
  - BSP — `world.cpp:149-152`;
  - `GlobalEffects` — `world.cpp:175`;
  - `WayMatrix` — `world.cpp:176`;
  - all vob's — `world.cpp:177-178`, `wobj.addRoot(vob,startup)`.
- Downloading NEWWORLD to Ryzen takes **4084 ms** (`docs/asset-migration.md:1279`).

**What in `World` exists in one instance** (`world/world.h:236-286`):
- `wname`;
- `WayMatrix wmatrix`;
- `bsp` (nodes/sectors/sectorsData) and `windRooms`;
- `DynamicWorld wdynamic` (Jolt);
- `WorldView wview`: landscape, light, sky `Sky(wname)` (`graphics/worldview.cpp:12-16`, `sky/sky.cpp:48-55`; cloud textures are chosen by the name of the world);
- `GlobalEffects`;
- `WorldSound wsound` (musical zones and default zone);
- `WorldObjects wobj`: NPC, objects, interactives, triggers, space indices;
- stranded arrows and spellFields.
- `startPoint()`/`deadPoint()` — point-to-point (`world.cpp:1484-1489`).
- Each ZEN has its `zCZoneZFogDefault`, `zCZoneVobFarPlaneDefault` and QQ `oCZoneMusicDefault`.

**Changing the world.**
1. `World::triggerChangeWorld` (`world.cpp:881`)  `GameSession::changeWorld` (`gamesession.cpp:273`) is a memory that is only used `chWorld`.
2. `GameSession::tick` (`gamesession.cpp:373-397`) displays a `LOADING_<WORLD>.TGA` (`:389`) screen and runs through `Gothic::startLoad`  `implChangeWorld` (`:404-462`).
3. `implChangeWorld`:
   - `HeroStorage` hero (`:416`);
   - `clearWorld()` serializes the outgoing world in `WorldStateStorage` - byte blob in `visitedWorlds` (`gamesession.cpp:263-271`, `worldstatestorage.cpp`);
   - `vm->resetVarPointers()` (`:421`, `gamescript.cpp:657`);
   - builds a new `World` with `startup = wss.isEmpty()` (`:433`);
   - if the world has been visited, it causes `wrld->load` from the blob (`:436-440`);
   - puts the hero at the point of arrival (`:444`);
   - causes `initScripts(firstTime)` (`:449`) and `triggerOnStart` (`:450`);
   - removes the new current world from `visitedWorlds` (`:452-457`).
4. The Gone World of **freeze-freeze**: Time, NPC, Physics. On return `initScripts` → `wrld->resetPositionToTA()` (`gamesession.cpp:551`) teleports everyone NPC routinely.

**What to change for one world with several regions (without streaming):**
- **Composite loader.** Reads three databases, applies to each region transformation and merges into one `WorldData`/`WorldMesh`. Material tables (1400/543/898) are combined with index shift.  source triangular numbers and vertices (`order`, `_VERTEX`, `_FEATURE` in bunks) get their space for each region. Waynet blend shifty.
- **Three BSP and three sets of rooms** region-selected.  `World::roomAt`/`portalAt`/`guildOfRoom` is a single tree (`world.cpp:612-680`, `1586`).
- **The region as an entity** old-named ZEN. The region depends on the sky, fog, far plane, music by default, `deadPoint`/`startPoint`, save key and script entry point (section 3).
- `GameSession`: `changeWorld`  NW, OW and ADDON become teleporters within the world. The old way with the loading screen remains for DRAGONISLAND.

**What else is needed to load and unload on the buckets:** each subsystem in the list above must be able to add and remove a piece of. It is a landscape of GPU, Jolt, vob with light and sounds, objects and NPC. Detailed in 4 and 7.

---

## 3. Scripts (Daedalus)

**What's calling the engine.** `GameSession::initScripts(firstTime)` (`gamesession.cpp:530-552`):
- at the first entrance, `startup_global` and `startup_<world>`;
- each input is `init_global` and `init_<world>`;
- later `resetPositionToTA()`.

**Symbols in the established GOTHIC.DAT** (`programs/aceda…bin`, `strings`):
- `STARTUP_NEWWORLD`, `STARTUP_OLDWORLD`, `STARTUP_ADDONWORLD`, `STARTUP_DRAGONISLAND`, `INIT_*` them. Plus the parts: `STARTUP_/INIT_NEWWORLD_PART_{CITY,FARM,FOREST,GREATPEASANT,MONASTERY,PASS_TO_OW,TROLLAREA,XARDAS,…}_01`, `…ADDON_PART_{ADANOSTEMPLE,BANDITSCAMP,CANYON,ENTRANCE,GOLDMINE,PIRATESCAMP,VALLEY}_01`, `INIT_SUB_*`.
- `B_ENTER_{NEWWORLD,OLDWORLD,ADDONWORLD}` and `…_KAPITEL_1..6`, `ENTEROW_KAPITEL1..6`, `ENTER_OLDWORLD_FIRSTTIME_TRIGGER(_ONETIME)`.
- `B_KAPITELWECHSEL(NEUES_KAPITEL, AKTUELLES_LEVEL_ZEN)`, `CURRENTLEVEL`, constants `NEWWORLD_ZEN`/`OLDWORLD_ZEN`/`ADDONWORLD_ZEN`/`DRAGONISLAND_ZEN`.
- `B_NPC_ISALIVECHECK(ZEN)` local `…_OWCHECK`/`…_NWCHECK` and globals of the species `DIEGOOW_IS_ALIVE`, `GORNOW_IS_ALIVE`, `GORNDJG_IS_ALIVE`, `DJG_ANGAR_IS_ALIVE`, `MALAK_ISALIVE_KAP3`.
- **Character doubles by worlds** — individual instances: `DIEGOOW`/`DIEGONW`, `GORNOW`/`GORNDJG`/`GORNNW_*`, `PC_MAGE_OW`/`PC_MAGE_NW`, `PC_FIGHTER_OW`, `PC_THIEF_NW`, `KDW_1400_ADDON_SATURAS_NW` (and `_NW`), `PIR_1300_ADDON_GREG_NW`, `…SKIP_NW`, `ANGAR_NW`, `BIFF_NW`, etc. Name on `_NW` — 37.

**What do these functions do** (by `research_notes/…/gothic_scripts_and_engine_levers.md:51-94`; source-link 2.7):
- `Startup.d` contains 2356 `Wld_InsertNpc` and from init functions causes `B_ENTER_*`.
- `B_ENTER_NEWWORLD` at each input, accumulatively runs `KAPITEL_N` blocks for N ≤ Kapitel: puts and removes NPC, changes the routines. Repeats protected by flags `ENTER*_KAPITELn`.
- `B_Kapitelwechsel` calls `B_ENTER_OLDWORLD`/`B_ENTER_NEWWORLD` at the transmitted level.

**A hunch** () `INIT_<WORLD>` puts `CurrentLevel = <WORLD>_ZEN`, and `B_NPC_IsAliveCheck(zen)` at the entrance to the world records the "live" characters of the *other* world in the globals. They are used in the dialogues and insertions of the next chapter, for example, the appearance of Diego or Horn in Khorinis.

**How the story state is moving between worlds now.**
- VM one per session: globals, quests, knowledge of info and guild relations common.
-  NPC and vob are tied to the world and frozen in the world blob.
- Bridge between the worlds – `*_IS_ALIVE` globals and flags `ENTEROW_*`/`MIS_*`.

**What's breaking down in one world.**
1. **The "entry-in model".** It must be emulated at the border crossing of the region:
   - when you first enter the region, you're lazily calling out `STARTUP_<R>`, like you do now when you first enter the world;
   - each input is `INIT_<R>`, i.e. `B_ENTER_<R>`, `CurrentLevel` and `B_NPC_IsAliveCheck`.
   - If you run all three startupAnd at the new game NPC The Valleys will appear in the chapter 1. Vanilla does not do this: inserts are designed to enter the chapter ≥2 through `ENTEROW_KAPITELn`.
2. **Simultaneously live takes.** DiegoOW the Valley and the DiegoNW in Khorinis in vanilla also exist simultaneously, but in different frozen worlds.  `Hlp_IsValidNpc`/`Npc_IsDead`/`findNpcByInstance` will return a real living object to an instance in another region, rather than a "no-world object" (`GameScript::findNpc`, `gamescript.cpp:1562-1580`). It can change the lines of dialogue. **I need a census:** what are the checks in the two regions and what are the checks NPC the world of another directly, not through `*_IS_ALIVE`.
3. **`resetPositionToTA` entrance.** It's a teleporter now after freezing. In the general world, it is not necessary for living regions, but it is necessary for regions that have not been (simulated 4).
4. **Script passages.** `B_Kapitelwechsel(…, level_zen)`,  `oCTriggerChangeLevel` triggers (by 2 in NW and OW, 1 to ADDON) and `ENTER_OLDWORLD_FIRSTTIME_TRIGGER` to be rewritten as region events and teleport.
5. **Regularities.** `TA_*` with waypoint from another region, according to vanilla logic, they enter `npcInvalid` and go to the region `TOT` (`worldobjects.cpp:1175-1203`, `npc.cpp:861-899`, `6127`). In the world, all points are valid, and such a NPC "will come to life". **(quote: There are few cases, a census is needed)**.
6. `movetrigger.cpp:116` check-in `world.name()=="newworld.zen"`; it's a small thing.

---

## 4.  NPC lists and simulations out of sight

- **Every frame ticks everyone NPC current** (`WorldObjects::tick`, `worldobjects.cpp:256-265`).
- The policy is set by the distance to the hero (`worldobjects.cpp:305-325`): closer to 30 m - `AiNormal`, to 60 m - `AiFar`, further — `AiFar2`.
- The far-off save only small things:
  - SVM-line (`npc.cpp:812`);
  - sound (`gamescript.cpp:1718`, `3471`, `3481`);
  - "fast track" for NPC without a routine (`npc.cpp:6233`);
  - o omission of animation only in headless-learning (`JIVAT_ANIM_SKIP_FAR`, `worldobjects.cpp:539-547`).
- **Moving long-range NPC goes through full `MoveAlgo` with beams Jolt** (`landRay`/`waterRay`, `game/movealgo.cpp:1093`, `1135`, `1579`, `1594`). Without a loaded collision, such NPC will fail or get stuck.
- **NPC inactive world** frozen in blob `visitedWorlds`. When returned, they are teleported by `resetPositionToTA` (section 2).
- There is no abstract simulation where NPC goes by routine without physics.
- **Scope.** In the original 5 (`~/.local/share/gothic-ai/saves/original/ch5`) save of `oCNpc`: NW 529, OW 197, ADDON 125, total ~850. The world would tick ~850–1000 NPC instead ~500–600; rise ×1.5–2.
- **For the all "loaded option"**  CPU: P30, perception, `MoveAlgo`  1.6× NPC.
- **For streaming** "AiAbstract"level for NPC in unloaded buckets: change of routine puts NPC on `currentTaPoint` without `MoveAlgo`, as it does `resetPositionToTA`; when loading the chank - landing on the floor. Similar mechanisms are `fixNpcPosition` and `npcInvalid`.

---

## 5. Format of save

**What lies in save** (`gamesession.cpp:190-246`):
- `header` (`hdr.world = wrld->name()`, `:194`);
- list `visitedWorlds` and blob `worlds/<name>.zip` (`worldstatestorage.cpp:17-24`);
- `game/session` with `ticks, wrldTime, …, wrld->name()` (`:217`);
- `OwnSymbols`, `game/camera`;
- current world - `worlds/<name>/world`: BSP sector guilds, then `wobj.save`, vob driven and arrows (`world.cpp:260-271`).

**`WorldObjects::save`** (`worldobjects.cpp:139-160`) writer:
- `worlds/<w>/version`;
- `/npc/<i>/{data,visual,inventory,ragdoll,…}` (`npc.cpp:449-515`);
- `/npc_invalid/`, `/items`;
- `/mobsi/<vobObjectID>/…` (`vob.cpp:313`, `interactive.cpp:141-172`);
- `/triggerEvents`, `/routines`.
- Vob'you are identified by the order of the tree bypass (`loadVobTree`, `worldobjects.cpp:118`, `vob.cpp:299-307`). Trees of the three regions should be kept separately.

**Versions:** `Serialize::Version{Current=55, MinVersion=36}` (`game/serialize.h:35-44`). The world has its own version (`worlds/<w>/version`). The branch according to the version is already applied (`fin.version()>50`, `worldobjects.cpp:93`).

**What will break the world:**
- in the old preservations, the one name of the world and the frozen blob- Other worlds;
- all positions are recorded in the local coordinates of the world.

**Compatible path:** leave the `worlds/<REGION>.zen/…` keys as is and store objects in the **local coordinates of the region**.
- When saved, each NPC, subject, and vob is written to the region where it is currently standing, with a reverse transformation.
- When downloading, the old format (current world plus `.zip` of others) reads the same features: each region either loads or starts lazy.
- Work – go through all the places where coordinates are serialized:
  - NPC, objects, physics of objects;
  - moveable vob (`DynamicWorld::save/loadMovableVobs`);
  - stuck-arrow (`world.cpp:361`, `417-437`);
  - ragdoll;
  - camera;
  - `saveExtFn` bridge (`gamesession.cpp:243`).
- Alternative: new version of 56 with global coordinates and converter of old saves, shifting positions.

---

## 6. Waynet and our navigation

- In the database of your `waynet.json` on the world: NW 2959 points / 3402 edge, OW 1408 / 1771, ADDON 1510 / 1712.
- Names are unique except `TOT` and `START` (section 1).
- `WayMatrix` (`world/waymatrix.h`) — count:
  - the paths are searched by wave search throughout the graph (`wayTo`, `pathGen`, `stk[2]`);
  - single `startPoint`/`deadPoint`;
  -  FP index is based on the name prefix.
- Merge the graphs simply: shift, renaming `TOT`/`START` of the second and third regions, edge over the pass.
- **Dependence on physics:** `adjustWaypoints` rays down `world.physic()->landRay` (`waymatrix.cpp:194-196`). When streaming, the collision under the points may not be loaded. Need a single height from the base or delayed correction.
- **Navmesh** (`physics/navmesh.cpp`) already **tiled**:
  - Detour, `tileSize=128` cell (`navmesh.h:44`);
  - region-specific tiles (`navmesh.cpp:380-395`);
  - cache (`:53-78`);
  - is built on the collision of Jolt of the whole world, NEWWORLD is entirely 10.25 s (`docs/navigation.md:323`);
  - lives only in the test environment.
- Navigation Memory (`game/navigationmemory.h:19`, `47`) stores familiar 2 m tiles in world coordinates. There is no key to the world, so when regions shift, the old records of the test bench become obsolete. `knownroads` world is independent (`knownroads.h:12`). `knownroadsbench.cpp:225`, `707-710` name-mark.

---

## 7. Physics (Jolt) and all-in-one pieces

- Static conflict of the world — **body `landscape`** (`dynamicworld.cpp:749-797`).
  - One `PackedMesh(PK_Physic)` is being built around the world. `PhysicVbo` builds `StaticCompoundShape` from spatially broken `MeshShape` (`physicvbo.cpp:120-175`, `449-462`) and puts it in one body.
  - Water is a separate one body (`:799-805`).
  - The triangle number from Jolt leads to the material and sector through the global segments (`physicvbo.cpp:430-440`, `validateSectorName` `:465`). It's global numbering.
- **In a world without streaming**  ~893 thousand triangles versus 473 thousand. Compound it's already broken spatially, body limit 65536 (`collisionworld.cpp:379`).
- **By chunks** needle:
  - body (compound) per chank added and removed from `PhysicsSystem`;
  - transfer the map "triangle → material / sector" by a pair (body, triangle);
  - chunky;
  - the fabric of the world (`WorldCloth::extract` from the mesh, `world.cpp:125`), driven by vob's, the awakening of objects (`setItemWakeCallback`).
  - The code that references landscape/landMesh is many: `dynamicworld.cpp` 17 places, `collisionworld.cpp` 14, `worldcloth.cpp` 16.
- **GPU-landscape:** `Landscape` (`graphics/mesh/landscape.cpp:11-38`) — one `PackedMesh` with global SSBO meshlet's and BVH. For streaming you need a package for chunk and a two-level BVH or rebuilding. Bbox `VisualObjects` worldly (`worldview.cpp:13`).
- **Forever** already tile (section 6). Part-by-piece assembly is a matter of geometry for the tile, not format.

---

## 8. Our systems tied to world

- **Bridge (`Jivat/ai_bridge`):**
  - `aibridge.cpp:2089`  `world` sends to the server;
  - `npccontroller.cpp:1121` name-transmitter;
  - `storytriggers.cpp:152` filters out triggers by `t.world==upper(world.name())`;
  - `stucklogger.cpp:79`.
- **Server (`server/src/gothic_ai`):**
  - `bounty.py:68` only works when `NEWWORLD.ZEN`;
  - `knowledge.py:49-60`, `383-384` —  `AMBIENT` dictionary around the world;
  - `gamedata/places.json` and `lore.json` — `"world": "NEWWORLD.ZEN"`;
  - `places.py:93`, `332`, `606`, `lore.py:311`, `triggers.py:60` write and verify `world`;
  - `occasions.py:225`, `439`, `464` check out `link.world`.
  - In the general world, you need to transfer a region, for example, `world` plus `region`, and select data by region.
- **Contents:**
  - `content/worlds/<WORLD>/` — `vobs.d` (`world/voblayer.cpp:252`) and chunk-swapping (`worldOverrideDir`, `resources.cpp:886`).  Mac is only available `NEWWORLD`.
  - Base `worlds/<WORLD>/`.
  - All of this in the local coordinates of the world. It should be left as it is and applied to the region transformation when loading.
- **Preservations and test test bench:** keynote `worlds/<world>/…` everywhere (`testbench.cpp:2373`, `6617-6623` and others), and scenarios with `goto` by waypointum.
- **Sky:** `Sky(wname)` chooses the clouds for the world. The Valley has its own sky, the Yarkandar has its own.

---

## Summary table

Assessments given in man-days for engineer who knows the code. **Phase 1** — one world, all three regions are loaded, with no download screens and no streaming. **Phase 2** — chunk-streaming.

| blocker | code-wise | change | score |
|---|---|---|---|
| Worlds overlap, common center | database; `worldchunks.cpp:373-383` | Transforms to region: OW (+240, −15, −872) m by pass; ADDON ≥ +1.3 kilometre X; mine - teleport or tunnel ~250 m | S, 1–2 e (Numbers and manifest) |
| Seam at the pass: the backs of the mountains intersect (57 chankov, ~22 thousand triug.), the difference of 15 m | chunks NW `-1..1_-8..-7` and OW | Cut backs, sew the geometry of the (pass visual work) | M–L, 5–15 e. assessment uncertain |
| Downloading one whole world | `world.cpp:116-189`, `resources.cpp:375`, `worldbase.cpp:13-76`, `worldchunks.cpp:614` | Loader-composite: 3 base, transforms, fusion of materials, spaces id triangles, vob trees by region | M, 5–8 ed |
| Singles of the world: sky, fog, far plane, music by default, TOT/START, BSP, rooms, portals of guilds | `world.h:236-286`, `world.cpp:612-680`, `1484-1489`, `1586`; `sky.cpp:48`; `worldsound` | Region as entity, position choice, 3 BSP/rooms with transformation | M, 4–6 ed |
| Scripts for "entry into the world": STARTUP/INIT/B_ENTER/CurrentLevel/B_NPC_IsAliveCheck | `gamesession.cpp:530-552`, `404-462` | Emulation of the entrance at the border of the region (startup lazy, init every time), change of the head through the region, ChangeLevel triggers as teleport | L, 8–12 ed |
| Character doubles and direct NPC checks of an alien world | GOTHIC.DAT (`DIEGOOW`/`DIEGONW`, `*_NW`, `*_IS_ALIVE`); `gamescript.cpp:1562-1580` | Census of scripts, if necessary, patch checks or hiding instances of "not your" region | M–L, 5–10 e plus chapter run |
| All NPC tick, far walk with physics | `worldobjects.cpp:256-325`; `movealgo.cpp:1093`, `1579-1594`; `npc.cpp:6233` |  1 phase: Measurement and adjustment for ~850–1000 NPC.  2 phase: abstract simulation of routines without physics | F1 S–M, 3–5 ed; F2 L, 8–12 ed |
| Conservation: One name for world blobOther worlds, local coordinates | `gamesession.cpp:125-246`; `worldstatestorage.cpp`; `worldobjects.cpp:75-160`; `npc.cpp:449-660`; `serialize.h:35` | Keys by region, transformation of all positions, loading old saves (Current=55) | M–L, 6–10 ed |
| Merger waynet | `waymatrix.h`, `waymatrix.cpp:33`, `194-196` | Slake, renaming TOT/START, edge over pass; fore2 — `adjustWaypoints` physics | S, 2–3 ed |
| Jolt: landscape-body | `dynamicworld.cpp:749-805`; `physicvbo.cpp:430-462` | F1: nothing, more than a nuisance. F2: body per chunk, material and sector by (body, triug.), water, tissue, movable and objects | F1 0–1 ed; F2 L, 8–12 ed |
| GPU-landscape and vob's entirely | `landscape.cpp:11-38`; `worldview.cpp:12-16`; `world.cpp:135` | F1: nothing, check it out VRAM. F2: packets meshlet and BVH on chunk, streaming vob- ov, light, sounds, objects | F1 0–1 ed; F2 XL, 15–25 ed |
| Navmesh | `physics/navmesh.cpp:53-78`, `290-420` | It's tiled; assembly by region or tile, cache by region; so far only test bench | S–M, 2–4 ed |
| Our systems are called world | `ai_bridge/{aibridge.cpp:2089, storytriggers.cpp:152, npccontroller.cpp:1121}`; `server/…/{bounty.py:68, knowledge.py:49-60,383, places.py, lore.py, triggers.py, occasions.py}`; `voblayer.cpp:252`; `resources.cpp:886`; `movetrigger.cpp:116` | The field "region" in the protocol and data, contents in local coordinates of the region with the transformation | S–M, 3–5 ed |
| DRAGONISLAND remain separate | `gamesession.cpp:373-462` | Keep the old way of changing the world next to the composite | S, 1–2 ed |
|  float accuracy at ±3 km | `CMakeLists.txt:218`; `camera.h:127-135` | Nothing; count `worldHeight` and bbox | 0–0.5 ed |

**Totally.**  1 phase – one world without loading screens, everything is loaded at once – will take **≈40–65 man-day** plus visual crosslinking of the pass. The download will increase to about ×1.9 from NEWWORLD, that is, ~7–8 from the Ryzen **(quantity of triangles: 893 thousand vs. 473 thousand.)**.  2 phase, real streaming, will add **≈40–60 man-day**; the hardest things are the GPU landscape and vob, the physics of the bunks and the abstract NPC.
