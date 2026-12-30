# Seamless world: measurements and streaming plan

Research from 2026-10-30. Question: Is it possible to Jivat hold Khorinis (`NEWWORLD`), Mine Valley (`OLDWORLD`) and Yarkendar (`ADDONWORLD`) in one space, without loading screens, and load the world in a stream, not the whole. Irdorat (`DRAGONISLAND`) remains a separate world, there sail on a ship. The game code in this PR does not change: here only measurements, analysis and plan.

## Summary

- **It's possible, and the shape of the landscape has nothing to do with it.** Landscape Mesh – The Cheapest Part of Loading. The 64 m (`chunks/<x>_<z>.glb`) pieces read are packaged for GPU and are converted into a Jolt collision over ~1,2 with Mac and ~1 with on Ryzen. Khorinis loads ~10 with Mac and ~5 with Ryzen. The rest of the time is spent on objects of the world, starting scripts with the insertion of ~1050 NPC and (on Mac) textures.
- **Streaming objects, NPC and textures, not just the earth.** Textures of the remaster working set in Khorinis already occupy 302 MB against 92 MB of the original, ×3,3, and this is the main growing memory item.
- **Worlds are built around a single origin of coordinates** and overlap by ±450–900 m. The valley can be placed south of Khorinis along the pass so that dense pieces do not intersect: shift (+240, −15, −872) m. Only the backs of mountains, 57 pieces, ~22 thousand triangles intersect, and the heights at the junction diverge by ~15 m. Pass will have to be stitched: this is the main detail of the world, you need the consent of the user (questions below). The portal’s fairground is blocked by Khorinis, it is placed separately, ≥1,3 km to the east, and the portal remains a teleport within the world.
- **The main blockers are not graphics, but the logic of "entry into the world".** These are `STARTUP_*`/`INIT_*`/`B_ENTER_*`, dubbed characters on worlds (`DIEGOOW`/`DIEGONW`, 37 instances `*_NW`), save format with one world name and NPC, which only go on a loaded collision.
- **The first step is streaming one `NEWWORLD` piece by piece, without merging worlds.** Logic (vob's, objects, NPC, plot) remains in the memory as a whole, only heavy representation is streamed: the landscape interferes with GPU, collision, visuals of objects and NPC, textures. Then the first step does not affect the save, scripts, or protocol.
- **Evaluation:**  1 step (Khorinis streaming) – ~40–60 person-days; the merging of three worlds on top of it is ~35–60, plus crosslinking (5–15 days of visual work) and run-through of chapters. This is the sum of the rows of the blocker table, the uncertainty is big.

## Regional stage 1

On 2026-12-20 we aligned the two Gothic II regions at the ore trail. The goal
is to locate a point or terrain tile on either side of the pass without opening
another scene. Coordinates are in Gothic centimetres with Y up.

| Region | Translation in metres (X, Y, Z) | Tiles | Vertices | Waypoints | VOBs |
|---|---|---:|---:|---:|---:|
| Khorinis (`NEWWORLD.ZEN`) | 0, 0, 0 | 403 | 260,696 | 2,959 | 23,288 |
| Valley of Mines (`OLDWORLD.ZEN`) | +240.358, −14.767, −871.738 | 429 | 48,332 | 1,408 | 7,971 |

[WorldRegions](../../../Jivat/common/worldbase.cpp) subtracts the original
`START_OW_ORETRAIL` coordinates from `NW_2_OW_ORETRAIL`. Both project to
(306.964, 50.425, −461.016) m. These constants keep the frame stable across
edits to a trigger. Add the origin to points and subtract it for the inverse.
Directions, rotations and relative offsets stay unchanged.

The [game session](../../../Jivat/common/game/gamesession.cpp) reads the
two `world.json` manifests on the first shared query and retains the index across
level changes. It does not open the neighbouring mesh or instantiate its NPCs.
The 64 m grid uses half-open XZ intervals and floor division for negative positions.
The fractional translation puts each Valley tile in four global cells. The
832 source tiles produce 2,119 references in 811 global cells, 83 of which
include both regions. The earlier estimate of 57 used a rounded tile shift.
Large triangles can extend beyond their source tile. These counts describe
ownership only. A collision query must use the geometry bounds.

For example, the pass lies in global cell (4, −8). `sources` returns the
Khorinis tile (4, −8) and four Valley tiles (0 or 1, 5 or 6). `sourceAt`
uses the region and the exact global position to select the original local
ID and manifest slot. The pass resolves to Khorinis slot 236 and Valley slot 195.
In the Marvin console, `toggle chunks` shows local residency on the left and
global coverage on the right. Cyan marks Khorinis, orange the Valley, violet
both and white the player. Repeat the command to close the overlay.

**Verification.** Run `gothic-worldbase-contract` on a Gothic II base. It checks
all vertices, waypoints, nested VOBs and both pass anchors within 0.02 cm, plus
four corner probes per source tile including exact lower boundaries. On Mac,
the [bench](../../../scripts/bench/README.md) with `WORLD=NEWWORLD.ZEN` checked
the current hero against the live chunk table on arrival, in the Valley and
on return. The approach is one cell north of the trigger. The three observed
slots were 237, 195 and 237. Local logs and captures are in `.bench-out/regions/`.

```text
goto pos 30602 4845 -44545
wait 1000
world-check NEWWORLD.ZEN regions
world OLDWORLD.ZEN START_OW_ORETRAIL
wait 1000
world-check OLDWORLD.ZEN regions
world NEWWORLD.ZEN START_NW_ORETRAIL_OW
wait 1000
world-check NEWWORLD.ZEN regions
```

**Limitations.** The active scene, physics, scripts and save files still use
regional positions. The route uses the existing loading transition. The
reverse trigger and its return point are 6.96 m apart horizontally and 3.45 m
apart vertically. The two abandoned mine markers are 251.35 m apart horizontally
with a drop of 11.92 m towards the Valley. These are marker distances. Measuring
and stitching the actual terrain and building the tunnel are separate tasks.
Other worlds and standalone content remain outside this frame.

## Regional stage 2

Stage 2 rendered nearby terrain from both regions and registered its
collisions while one Gothic world owned game logic. The pass was still
under construction. For current builds, follow the
[automatic selection rules](#automatic-regional-streaming).

**Setup.** Both worlds require matching `chunks.wci`, cell WCBs, `cloth.wcl`,
`collision.wcol` and `collision.wcp`. Use a task-local content directory.
For each of `NEWWORLD` and `OLDWORLD`, set `source` to the corresponding
`<base>/content/worlds/<name>` and `out` to `<content>/worlds/<name>`.
Place the unmodified GLBs in the same relative paths as the WCB files.
The loader looks for each WCB beside the selected GLB. The local test used
links in an empty output directory and retained the original game data.

```sh
mkdir -p "$out/chunks"
for file in "$source"/chunks/*.glb; do ln -s "$file" "$out/chunks/"; done
content-convert cook-world "$source" --out "$out"
content-convert build-collision "$source" --out "$out" --same
```

Set `JIVAT_CONTENT` to the content root. Use a graphical session with
landscape streaming, collision meshes and NPC tiers compatible with moving
physics. Stage 2 required moving physics in both directions. An incompatible
configuration or missing second catalogue failed that test explicitly.
Standalone content, other ZENs and normal single-region play retain their
existing loading paths.

**Runtime.** [WorldRegions](../../../Jivat/common/worldbase.cpp) validates
the second catalogue against the shared grid without loading its VOB tree,
scripts, NPCs or a stitched world mesh. The translation is the neighbouring
origin minus the active origin. This keeps the hero, saved positions and
script coordinates in the active world's frame.

- [WorldView](../../../Jivat/common/graphics/worldview.cpp) uses one
  scene and two source grids. The second grid follows the hero and camera
  in its own coordinates. A worker packs detail cells and far tiles.
  Publication and release share the active grid's frame budget. Near cells
  from both sides participate in arrival readiness. The view waits for
  both grids before reporting a settled scene.
- [PackedMesh](../../../Jivat/common/graphics/mesh/submesh/packedmesh.cpp)
  translates vertices, meshlet and LOD spheres, texture bounds and ray proxy
  geometry. Translated cells retain their packed LOD hierarchy locally because
  the on-disk cluster pages contain source coordinates.
- [CollisionPages](../../../Jivat/common/physics/worldcollisionpages.cpp)
  indexes translated block bounds and keeps independent file offsets and
  checksums. Vertices, faces and materials use disjoint ID ranges. The cache
  identity includes both catalogues and the translation. A single moving
  window selects blocks, reads them asynchronously and publishes a complete
  Jolt surface between steps. Startup and save restoration still use the
  active region's original collision until placement finishes.

**Acceptance.** The collision contract puts two surfaces with identical local
IDs in different files. It checks a negative boundary, reads both catalogues
and casts through both floors after the moving window is installed.
For the in-game check, run this route with `WORLD=NEWWORLD.ZEN` and
`JIVAT_PHYSICS_STREAMING=1` with the [paired pass](#regional-stage-3).
For the control, use unpaired content and replace `both` with `local`.

```text
seed 73028
cheat god
set time 12 0
rec territory novideo
goto pos 30602 4845 -44545
wait 1600
world-check NEWWORLD.ZEN both
goto NW_CITY_MERCHANT_TRADE_04
wait 1400
world-check NEWWORLD.ZEN local
goto pos 30602 4845 -44545
wait 1400
world-check NEWWORLD.ZEN both
world OLDWORLD.ZEN START_OW_ORETRAIL
wait 1800
world-check OLDWORLD.ZEN both
world NEWWORLD.ZEN START_NW_ORETRAIL_OW
wait 1600
world-check NEWWORLD.ZEN both
stop
```

Mac, 2026-12-21. Each probe checks published Near cells, then casts up to
81 vertical rays in covered terrain and classifies every landscape hit by
source face. One ray can hit several surfaces. Logs and captures are local
under `.bench-out/regions2/`.

| Probe | Near cells, active / adjacent | Ray hits, active / adjacent | Active collision blocks |
|---|---:|---:|---:|
| Pass from Khorinis, regional mode off | 28 / 0 | 83 / 0 | 116 |
| Pass from Khorinis, regional mode on | 28 / 19 | 83 / 87 | 236 |
| Market, regional mode on | 28 / 0 | 127 / 0 | 169 |
| Back at the pass, regional mode on | 26 / 19 | 83 / 87 | 236 |
| Valley side, regional mode on | 19 / 20 | 91 / 81 | 212 |

**Limitations at stage 2.** The two original mountain backs overlap.
Level-change triggers still load the destination world. Only terrain is shared. Objects, characters,
cloth, grass, shoreline effects, material seam blending and regional atmosphere
still belong to the active world. The figures verify residency and collision
coverage. They do not establish frame-time or memory budgets.

## Regional stage 3

The goal is to walk across the ore trail in both directions with one initial
world load. The original cliffs overlap behind the level-change volumes.
Disabling those volumes alone leaves the player facing a wall.

**Build the pair.** The current tool includes the [mine](#regional-stage-4).
Use Python with NumPy, the converted Gothic II base
and a fresh local output directory. Both original terrain CRCs must match
the surveyed maps. The working installation stays unchanged.

```sh
export JIVAT_CONTENT="$PWD/.bench-out/regions3/paired-content"
python3 scripts/content/world/oretrail.py "$JIVAT_BASE" "$JIVAT_CONTENT" \
  "$PWD/Jivat/build/jivat/content-convert"
export JIVAT_PHYSICS_STREAMING=1
```

[oretrail.py](../../../scripts/content/world/oretrail.py) cuts the two rear
shells between X 269 and 341 m in the shared frame. It follows connected
edges to retain overhangs, matches both edges of the gravel separately and
joins the contours at Z −455 m. The 12 m strip runs from −449 to −461 m.
Both sides use the same middle vertices after float32 translation in either
direction. Road UVs continue at the measured scale even where the tracks
have different widths. The flanks turn down under the adjoining mountains.
Six Khorinis cells and four Valley cells change, with 95 and 106 new faces
respectively. The same geometry feeds rendering and collision.

The tool cooks and verifies both catalogues and builds both collision sets
before writing `worlds/oretrail/pair.sha256`. The stage 3 record holds the two
32-byte index digests in Khorinis, Valley order.
[WorldRegions](../../../Jivat/common/worldbase.cpp) checks the selected
catalogues against this record. An incomplete pair fails to open.
[ZoneTrigger](../../../Jivat/common/world/triggers/zonetrigger.cpp)
suppresses only the two matching ore trail exits for this pair. Without the
pair, the original exits remain active. The startup
collision and waypoint caches track the selected terrain so switching modes
cannot leave the original wall in the new passage.

**Acceptance on Mac, 2026-12-21.** Start one game per direction with
`WORLD` set to the starting ZEN. Position once, use `clear 5000` to keep
nearby NPCs out of the test, wait 1600 ms, run `streaming wait 60000` and
`world-check <ZEN> both`. Face along the road, press forward for 7100 ms,
release, wait 1000 ms and run `world-check <ZEN> trail`. Each check requires
the hero beyond the opposite exit in the starting world, both grids visible
to the renderer and 315 vertical Jolt probes across seven lanes. Require one
floor within 0.5 cm, upward normal Y ≥ 0.9, consecutive height changes ≤ 12 cm
per 50 cm and the expected source on each side of the shared row.

| Start | Initial command | Facing | Final global Z | World loads |
|---|---|---:|---:|---:|
| NEWWORLD.ZEN | `goto pos 30650 4860 -44450` | −90° | −468.51 m | 1 |
| OLDWORLD.ZEN | `goto pos 6614 6505 40224` | 90° | −445.30 m | 1 |
| NEWWORLD.ZEN, round trip | `goto pos 30560 4870 -44450` | −90°, then 90° | −468.50 m, then −444.43 m | 1 |

The round trip covered 48 m along Z without a second placement. All four
crossings stayed in the running state on the strip. The largest vertical
step there was 2.11 cm per recorded frame at 30 Hz. A separate mesh scan
found one floor at all 8,370 samples on a 10 cm grid across the 3 m corridor.
All 65 interior edges checked above 24 m had two incident faces. The back
panels still have open ends under the slopes. This check covers the road.

With the same content and regional streaming disabled, the original exit
loaded OLDWORLD. With the pair enabled the abandoned mine also loaded
OLDWORLD. Test data, exact routes, captures and the interactive comparison
are local in `.bench-out/regions3/` (`pair5`, runs 8–12).

**Limitations.** The two road materials still meet along a visible line.
The distant ridge silhouette remains angular. An existing rock on the
Khorinis approach near Z −446.8 m raises the hero by 30 cm on the centre
line before the new strip. The starting world still owns objects, NPCs,
scripts, quests and save coordinates. The mine tunnel and transferring
gameplay between regions remain separate work. These are traversal checks,
without a frame-time or memory comparison.

## Regional stage 4

The second route crosses the abandoned mine on foot. Keep the existing
entrances, connect their two blind ends with a dark gallery, and verify
that a running hero reaches the opposite floor without changing worlds.

**Survey and construction.** The two spawn points are 251 m apart. The
drifts turn away from the straight line between them. The original north
adit ends in nine triangles that meet at a point. The south adit has a
six-sided end across two cells. [abandoned_mine.py](../../../scripts/content/world/abandoned_mine.py)
removes the two ends and reuses their exact boundary vertices. The measured
floor centres are (275.97, 54.04, −375.60) m and (299.56, 43.30, −613.15) m.
The new centreline runs 250.60 m under the ridge west of the lake, descends
to 37.08 m and turns back into the Valley adit. A shared cross section under
the pass at Z −455 m survives float32 translation in both directions.

The track bed, recessed sleepers and bevelled rails form one continuous
collision surface. Timber frames use the existing wood material. Rock and
ground use the colours and texture scale of the two caves. A 19 cm fall
across the Valley opening initially caused a 5.67 cm height change in one
recorded frame. The cross slope now eases out over six metres.

**Build and rollback.** Run the [paired cook](#regional-stage-3) in a
fresh directory with both original maps. The current tool writes `MINE`
before the two index digests after both worlds pass verification. The original
64-byte pair still opens just the ore trail. [WorldRegions](../../../Jivat/common/worldbase.cpp)
checks both digests before [ZoneTrigger](../../../Jivat/common/world/triggers/zonetrigger.cpp)
can ignore either mine exit. An unrelated trigger keeps its destination.
Use unpaired content for a new game with the original level changes.

**Acceptance on Mac, 2026-12-21.** The local candidate is
`.bench-out/regions4/pair3/`. Use that directory as `JIVAT_CONTENT`.
The repro below uses the recorded [bench](../../../scripts/bench/README.md)
inputs from the same directory tree. Each file places the hero once, clears
nearby actors for repeatability and holds forward through the entire turn.
`face pos` follows samples of the centreline at three-frame intervals.
`world-check <ZEN> both` verifies both landscapes near the join.
`world-check <ZEN> mine` requires the original world, an exit within 3 m
of the opposite approach and a Jolt hit on the neighbour's floor within
15 cm of the hero's feet.

```sh
export JIVAT_PHYSICS_STREAMING=1
export JIVAT_CONTENT="$PWD/.bench-out/regions4/pair3"
BENCH_HOST=local WORLD=NEWWORLD.ZEN scripts/bench.sh .bench-out/regions4/path5.bench .bench-out/regions4/replay-north
BENCH_HOST=local WORLD=OLDWORLD.ZEN scripts/bench.sh .bench-out/regions4/path6.bench .bench-out/regions4/replay-south
```

| Start | Initial local position (cm) | Near cells, active / adjacent | Jolt hits, active / adjacent | Largest vertical step in the gallery at 30 Hz | World loads |
|---|---|---:|---:|---:|---:|
| NEWWORLD.ZEN | 28850, 5433, −35620 | 25 / 19 | 66 / 77 | 2.63 cm | 1 |
| OLDWORLD.ZEN | 5074.2, 5844.7, 26163.8 | 28 / 20 | 63 / 72 | 2.52 cm | 1 |

Both crossings stayed in the running state. The recordings include the
original approaches. The 2 m wide corridor had exactly one floor at all
253,106 samples spaced 10 cm longitudinally and 2 cm across. Minimum headroom
including the braces was 2.44 m. The largest floor change over 10 cm was
1.80 cm. The ore trail round trip still took one world load. The older pair
loaded OLDWORLD at the mine as before. Mixing one old and one new catalogue
raised a load error before play. The bench ended that negative run after
its 40 s timeout. The local `.bench-out/regions4/passage.html` compares the
two videos with the recorded height profiles.

**Limitations.** The material change between the two caves is visible.
The motion analyser flagged a left leg IK correction on the original Valley
approach and a planted toe turning 12.1° on the reverse bend. Neither occurred
at the shared ring. The mine shares terrain and static collision. NPCs, placed
objects, scripts, AI paths and saves still belong to the starting world.
The test installation is separate from the working game. These checks cover
traversal on Mac, without a performance or memory comparison.

## Regional stage 5

**Goal.** Walk up to a building on the other map with its trees, furniture,
door, chest and pickups in place. Leave the area and return to the same door
state. Keep one game session, one renderer and one moving collision window.

**Loading.** Start a fresh game with the [paired maps](#regional-stage-4).
The normal launcher prepares the matching base after a converter revision.
The terrain pair does not encode the object tree.

[WorldRegions](../../../Jivat/common/worldbase.cpp) checks the source
name, size and CRC before applying each world's own content layers. The
second region reads only its object file. Its static meshes, fixed decals,
movable props, interactives, gates and placed items follow the original
objects in the starting world's arrays. All ZEN positions are absolute,
including child nodes. The same translation applies once to each object,
both bounds and every mover keyframe. Filtering an ambient or script node
keeps its eligible descendants.

The starting world's IDs stay unchanged. Bit 30 distinguishes neighbouring
base records. Layer additions have even high-bit IDs and the neighbouring
layer uses odd IDs. Duplicate translated IDs fail the load. A direct switch
and its mover use the same region prefix. Placement overrides match the
source world and local ID before applying the translation. Height and item
caches include the regional mode and neighbouring edits.

**Lifetime.** [WorldObjects](../../../Jivat/common/world/worldobjects.cpp)
owns logical state across eviction. The existing VOB streamer publishes and
releases draw instances by distance in the starting frame, even outside the
starting terrain. Jolt uses the transformed bounds. Items participate in the
same placement census as local items. A time change applies the starting
region's daily routines only to its own objects. The loader checks the
regional save marker before restoring items and interactives. Keep the
matching pair for reloads. A single-region save retains its original layout.

**Reproduce.** Run `gothic-worldbase-contract` on a stock base. For each
row start the game in the first column. Use `goto pos` with the listed
centimetres, wait for the player to settle, then run `streaming wait 60000`
at every stop. Use the [bench commands](../../../scripts/bench/README.md)
in this order.

| Start | Opposite door | Away | Door / chest / item / prop / tree IDs in the source |
|---|---|---|---|
| NEWWORLD.ZEN | 21984 -706 -89909 | 65452 6800 47137 | 977 / 232 / 63 / 720 / 143 |
| OLDWORLD.ZEN | -16669 1850 81518 | 24141 9660 -42060 | 22868 / 20935 / 20034 / 20933 / 19802 |

1. At the opposite door, `world-data neighbour prepare` checks the five
   views and the door's position within 1 cm, hits the closed door in
   Jolt, then opens and unlocks it through the interactive state API.
2. At the away point, `world-data neighbour away` checks that all five
   views are absent and the door retains its state.
3. Back at the same door, `world-data neighbour check` requires all five
   views and an open, unlocked door that no longer blocks the probe.
4. Use `character save regional` and restart from `session-regional.sav`.
   Repeat the check before and after `set time 12 0`.
5. At the ore trail use `world-check <ZEN> both` and `world-data neighbour pass`.
   The latter checks both rendered tree positions within 1 cm in the same frame.

**Results on 2026-12-21.** The native contract matched 5,832 Valley records
and 15,818 Khorinis records to their sources, including translated bounds
and mover keyframes. The Mac routes used the same paired terrain as stage 4.
The item and interactive columns below count logical instances at startup.

| Starting world | Stage 4 items | Stage 4 interactives | Stage 5 items | Stage 5 interactives |
|---|---:|---:|---:|---:|
| NEWWORLD.ZEN | 2,331 | 996 | 3,271 | 1,273 |
| OLDWORLD.ZEN | 940 | 277 | 3,271 | 1,273 |

The renderer released and recreated all five views on each route. The first attempt to
evict the castle from the market left it within the 1 km far plane. The
final routes travelled 1.44 km and 1.30 km respectively. Reloading exposed
a second issue when the starting region reset every interactive at noon.
With that reset scoped to the starting region, both doors stayed open
through reload and a time change. The Jolt probe cleared each doorway.
Both trees passed the same-frame check. The hero crossed the ore trail
twice from a Khorinis session and once from a Valley session, with one
world load per session. A fresh game also passed the door cycle and
the 2,540-frame mine crossing from Khorinis without another world load.
The standalone island on Windows passed all 835
program assertions and 900 frames without a forbidden file access.

Local evidence is in `.bench-out/regions5/`. See `base1.log`, the stage 4
controls in `run3` and `run4`, the object and save routes in `run7` and
`run8`, the two reloads in `run10` and `run11`, the comparison in
`comparison.html`, the mine in `run12` and the island result in
`island1/report.json`. The 12 Mac launches include two initial camera
checks, an outdated base rejected at startup, the short eviction route
and the first reload that exposed the time reset.

**Limitations.** The object descriptions and shared mesh resources stay
resident. The starting map owns the NPCs, quest and level triggers, routes,
rooms, ambient sound and lights. Cross-region quest chains and merging
independently played saves are outside this stage. This is a functional
check without a frame-time or memory comparison.

## Regional stage 6

**Goal.** A resident of either region can follow a daily routine, cross
the pass and keep the same identity through a save. Test both starting
maps with the [paired cook](#regional-stage-4).
Keep the stock content outside the repository. No new cook is required.

**One clock.** [RpgWorldStartup](../../../Jivat/common/modkit/rpg_world_startup.cpp)
adds the neighbouring NPC placements once on first creation. Each map supplies
its own initial deaths, chapter and guild filters, and spawn coordinates.
The starting map supplies the clock, hero, global startup, world-enter hook,
scripted item placements, rooms and object schedules. NPCs on both sides use
the same AI, perception, interactions and physics tiers. On a clock reset,
distant NPCs use their adjusted support points. During normal play they
continue moving on the graph outside the 128 m physics radius.

**Identity.** The [stock package](../../../Jivat/data/base_gothic/regional-npcs.json)
supplies the defaults even for existing cooked pairs. A [terrain package](../../../docs/modding.md#paired-world-npc-identities)
can replace the list and choose the routine per group. The ten groups of stock variants are Diego, Milten, Gorn,
Angar, Biff, Talbin, Sylvio, Bullco, Rod and Cipher. Instance lookup also
resolves their other regional IDs. Inserting a variant of a living person
changes the routine on the same actor. Death, inventory and the original
entity survive. A repeated monster or guard template still creates an
individual actor for each placement. The table excludes ship and addon worlds.

The active variant owns dialogue choices even when the actor keeps its original
instance. Rules state v2 stores that mapping when needed. Older slots without it
use the original actor until the next transfer. The bridge sends the story
region on connection and updates it with a hero snapshot at the crossing.
The server retains the session, NPC roster and world generation.

**Routes.** [Package routes](../../../docs/modding.md#paired-world-routes)
supply both endpoints and the ground samples. [WorldRegions](../../../Jivat/common/worldbase.cpp) translates
the neighbouring waynet and free points. The active start point and `TOT`
remain local. The adjacent waypoints named `START` and `TOT` have their
ZEN prefix. New links use global centimetres on the cooked track.

| Route | Khorinis endpoint | Valley endpoint | Intermediate points |
|---|---|---|---:|
| Ore trail | `NW_PASS_ORKS_12` | `WP_INTRO03` | 3 |
| Abandoned mine | `NW_PASS_SECRET_17` | `OW_VM_ENTRANCE` | 24 |

The closest intro point `WP_INTRO_WI14` has no connections. Connected
approaches lead into the castle network. The mine follows the bends of the
[rail bed](../../../scripts/content/world/abandoned_mine.py) and the two
curved approaches measured in stage 4. A pass-only pair has no mine links.
Without a cooked pass, the original single-map population remains in effect.

[WayMatrix](../../../Jivat/common/world/waymatrix.cpp) indexes edges by
point address. Startup initially has collision for the starting terrain
alone. For uncached heights it temporarily adds the adjacent collision pages
covering those points, then releases the shape before the first physics
step. The height cache includes the paired terrain digest and layout.
Ordinary routes need no remote page loads.

**Save compatibility.** The regional marker records the object-only layout,
the shared pass or the shared pass with the mine. A different layout is
rejected before restoring NPCs or saved paths. Start a fresh paired session
for stage 6. Load a single-map save to resume a separate playthrough.

**Checks.** Run `gothic-worldbase-contract` and start each map on the Mac
bench with the same base. Before clearing nearby enemies, run
`world-data population check` at noon and 02:00. At noon run
`world-data population transfer`, wait for Diego to move and use
`character save regional`. Reload and run `world-data population restore`.
Use `where PC_THIEFOW NW_CITY_MERCHANT_TRADE_02` twice before changing
time to distinguish ongoing travel from an explicit clock reset.

For each crossing put a test actor at one endpoint with `put-at`, clear
nearby enemies before placing the actor and send it to the other endpoint
with `npcgo`. Check the position and empty queue using `where`. The hero
stays near the seam. Measure horizontal arrival against the destination
as authored waypoints sit above ground. Use a pair of frames on the pass.

**Mac results, 2026-12-21.** The contract checked every translated waypoint,
both edge counts and 7,025 Valley and 18,107 Khorinis objects including
spots. Both starts had 4,394 waypoints, 5,202 edges and 3,482 free points.
Khorinis also has a separate player start.
The single-map controls had 1,053 and 714 actors including the player.
Both combined starts and both reloads had 1,766, with one player.
The older pass-only pair also passed the route check with no mine edges.

| Test | Observed result |
|---|---|
| Clock reset at noon and 02:00 | Bosper guarded his shop and Oric talked in the hall. Both slept at night. |
| Story insertion and reload | Diego kept his position and HP on insertion. He continued walking after reload. In the Khorinis save his distance to the market fell from 958.06 to 955.83 m over 6.3 s before the next clock reset. |
| Routine across the pass | Place Diego at `WP_INTRO03`, release external control and assign the Khorinis routine. With nearby enemies cleared he walked from global Z −470.77 to −431.14 m in 34.9 s without `npcgo`. |
| AI command across the pass | Bosper southbound and Oric northbound finished about 8 and 10 cm from their targets horizontally. Both queues emptied. |
| AI command through the mine | Both queues emptied within 90 s. Bosper finished 0.16 m from the Valley endpoint horizontally. Oric stopped 1.55 m from the Khorinis endpoint, within the 1.65 m shared-point radius. The stock young wolf uses that point. |
| Visit the opposite region | Oric entered normal AI at the castle and Bosper at the market. The actor across the pass stayed in far AI. Both stage 5 door probes hit before opening and cleared afterward. |

Two early runs exposed missing ground on the adjacent side. The first
stopped at the last road link. In the second, startup spent 36.37 s
in the script stage. With both floors available for height adjustment and
distant actors placed on their support points, script startup took 1.30 s
from Khorinis and 1.41 s from the Valley. The Khorinis reload reused all
7,877 cached heights. These timings cover startup only.
Local logs, bench routes, saves and frame pairs are in
`.bench-out/regions6/` (runs 3–13, including the two single-map controls).
The Mac ran 13 of 14 planned game launches, including two diagnostic
runs before the height fix, and two of three planned native contracts.
No shared machine or queue was used.

**Limitations.** This stage covers the engine roster, navigation and
routine changes. Triggering new chapter events at borders, dialogue and
quest selection for alternate instances, server memory migration and merging
independently played saves remain separate work. The original source has two
guards with missing `NW_CITY_GUARDOFFICE_GUARD_*` points and a skeleton
placement at the missing `OW_PATH_35`. The same placements are absent in
single-map play. The comparison uses those original populations.

## Regional stage 7

**Goal.** Crossing the ore trail or the mine should produce the same story
entry as a level change while keeping one hero, roster, clock, chapter
and quest journal. Use the [stage 4 pair](#regional-stage-4). No new conversion is needed.

**Entry.** [GameSession](../../../Jivat/common/game/gamesession.cpp)
checks the hero after physics preparation and before the next rules tick.
A transfer in progress has no new visit. The [game package](../../../Jivat/data/base_gothic/regional-routes.json) defines the boundary and entry waypoints. The two paths cross global
Z = −455 m. Inside a band of one metre on each side the last region wins.
The threshold lies between the two stock ore trail starts. The mine passes
under the same row. The entry hook gets the original route waypoint near
each crossing and the closest waypoint for a remote jump.

The old region gets `world.leave`. The new region gets `world.enter`,
then its own start triggers. The converted `B_ENTER_*` programs select
`CURRENTLEVEL` and the chapter scripts. Declarative triggers see the same
level. A cancelled chapter announcement restores the previous chapter in
both script and mod state. The [stage 6 population](#regional-stage-6)
stays in place. Crossings skip population startup and routine placement.

**Event ownership.** [WorldRegions](../../../Jivat/common/worldbase.cpp)
translates the other region's event volumes and camera paths. Trigger
lists, switches, code masters and script messages resolve to the original
region's targets. The native function names stay unchanged. Triggered
one-shot sounds, effects and damage volumes follow their sources. An
inactive script volume cannot be fired by a wandering NPC. A delayed
script waits for the hero to return. External level exits still work.

[Bridge triggers](../../../Jivat/ai_bridge/storytriggers.cpp) use the
hero's region for state and dialogue and the victim's region for death.
The waypoint query keeps all links, counts confirmed roof hits inside the
physics window and uses the BSP room where the floor is absent. Unloaded
roof geometry contributes no hits. The server still receives positions in
the starting map's coordinate frame.

`GameSession::dialogExec` emits `onDialogChosen` after executing the
selected stock or custom reply. The bridge can then attribute a quest
change to the speaker and the chosen script function. Changes outside
dialogue still use the periodic quest check.

The [native XP handler](../../../Jivat/common/modkit/rpg_story_externals.cpp)
also runs `B_CHECKLOG` when the original `B_GIVEPLAYERXP` calls it. This
lets the stock scripts close the corresponding journal topic after the
mission variable changes, even when the hero stays at the same level.

**Saves.** [World](../../../Jivat/common/world/world.cpp) keeps the
starting ZEN as archive key. The active side and prior visit survive reload
without a new entry. Returning from a third map also finds the archive under
the paired name. Loading merges mod notes into the saved native journal
without clearing script-only entries. Joined layouts 4 (road) and 5 (road
and mine) require the matching links and event tree. Start a new game for
this stage. Layouts 2 and 3 lack the visit state and are rejected.

**Checks on Mac, 2026-12-21.** Use the [story commands](../../../scripts/bench/README.md)
and `JIVAT_LOADPROBE=1`. The runs and fixture saves are in
`.bench-out/regions7/`. They use a separate cache and the stage 4 pair.

| Run | Evidence |
|---|---|
| 1–3 | Initial entry, journal reload and a fresh bridge fixture |
| 4–5 | The first waypoint survey hit a nonresident cell. After the coverage fix, the same `trigger` scenario passed 8/8 checks including save and reload |
| 6–7 | On separate maps, Cavalorn's volume spawned three goblins and the Valley first-visit flag changed from 0 to 1 |
| 8–9 | Walking north from the Valley selected Khorinis. The goblin event added three NPCs once. Reload, a return trip and a visit to Jharkendar preserved both journal entries and the original archive |
| 10–11 | Road traversal and scripted readiness flags advanced to chapter 3 in Khorinis and 4 in the Valley. Reload restored 2,159 NPCs, chapter 4 and its one-time flag. Offsets of ±35 cm around the boundary did not replay entry. A portal to the Valley used the existing session |
| 12–13 | Full mine runs in opposite directions took 2,540 and 2,564 recorded frames. Each logged one first entry through the correct mine endpoint, one world load and unchanged journal entries |
| 14 | `questlog` moved the hero towards Lobart. The camera probed a released cell and the game aborted before the dialogue. The debug jump now primes the destination and resets the camera |
| 15 | The same jump reached the farm. `questlog` passed 4/5 checks. The stock reply bypassed the choice signal, so the poll recorded acceptance without a speaker or reply. The scenario also executed the offer twice, duplicating the clothing note |
| 16 | `questlog` passed 5/5 after restoring the signal and selecting the offer once in the open menu. The native reply `DIA_LOBART_WORKNOW_OK` started the quest. The 30-second poll detected scripted completion. Reload and the next poll kept exactly two quest events |
| 17 | `vanilla_line` passed 12/12, including the native turn-in and Maleth's follow-up. However, the saved journal still listed the turnip quest as running (1) while `MIS_LOBART_RUEBEN` reported success (2) |
| 18 | After restoring `B_CHECKLOG`, `vanilla_line` passed 12/12 again. Only the turnip status byte changed in the 18,922-byte `game/quests` entry (1 → 2). Hilda's errand was active, Maleth's was complete and the two earlier topics were intact |

The two controls and six paired routes produced 34 story samples. Each
sample matched the expected native level and retained one native entry and
one mod note. Both regional saves have layout 5 and contain the neighbour
visit flag. The original 14 launches included both diagnostic failures.
The three follow-ups and one additional verification used byte-identical
copies of the run 8 save. All four reached Lobart without the camera crash.
For the hand-in, compare `game/quests` in `run17/save_slot_7.sav` and
`run18/save_slot_7.sav` using [QuestLog::save](../../../Jivat/common/game/questlog.cpp).
The scenario checks the mission variable and reloads the follow-up quest.
The archive comparison separately verifies the native journal status.

The two Lobart scenarios select the work offer once in the dialogue menu.
For `vanilla_line`, the test supplies enough turnips for the native hand-in
and invokes `DIA_LOBART_RUEBENRUNNING` directly. It skips manual harvesting
and the reward choice. The direct invocation logs an unexpected
`aiOutput` outside the dialogue window. Speech playback is unverified.

The world-base test compared 7,096 translated Valley objects and 18,230
Khorinis objects, including script functions, event targets and delays.
The M8a contract passed. The first M5d run exposed a chapter veto restoring
the newly assigned number. The live Gothic II version of the contract
passed after the fix. Four native invocations used the planned allowance.
Linux Ryzen was unreachable while the host was running Windows. No job
entered the shared queue.

**Limitations.** The checks exercise selected story branches with fixture
flags. A full campaign, alternate dialogue for every shared NPC, migration
of server memories and merging separately played saves remain unverified.
The stock chapter script references the absent `FP_STAND_DEMENTOR_15`.
The original guard placement warnings also occur with streaming off. The
bench reports isolated foot IK corrections on the routes. The story checks
do not certify animation quality.

## Regional stage 8

**Goal.** A slot should return the hero to the same side of the pass,
even inside the band where the last crossing determines the current side.
Both regions must keep one roster, journal and set of object states through
reloads and a visit to a separate world.

**Slot identity.** With the cooked pass,
[GameSession](../../../Jivat/common/game/gamesession.cpp)
writes the current story region to `header`. The starting map in
`game/session` owns the coordinate frame, objects, NPC indices and paths.
Crossing the pass leaves those coordinates intact. On a trip to Jharkendar,
[WorldStateStorage](../../../Jivat/common/game/worldstatestorage.cpp)
parks one snapshot under the frame name. Both regional names resolve to
that snapshot. On return, only Jharkendar stays in the visited list.

**Compatibility.** The entry `worlds/<frame>/regional-story` keeps the
two stage 7 bytes for the current side and whether the neighbour has been
visited. Version 1 adds a version byte, the mine flag and two 32-byte
terrain index hashes in Khorinis then Valley order. The record is 68 bytes.
A parked snapshot also exposes this record outside its nested archive.
[SaveGameHeader](../../../Jivat/common/game/savegameheader.cpp)
can check the mode, layout, owner and installed pair before loading or
replacing a slot without opening nested archives. A full load compares
the inner and outer records and checks for duplicate worlds. Opening the
terrain verifies both loaded indices against the installed pair.
[MainWindow](../../../Jivat/common/mainwindow.cpp) writes a temporary
file in the slot directory, finalizes the archive, checks the destination
again and renames the file over the slot.

Keep the same pair when loading a stage 7 save. Its two-byte record
identifies visits but lacks hashes. A legacy parked record is checked on
full load. Saving the active pair writes the new record. The global save
version is unchanged. Single-region saves retain their own layout.
Separate playthroughs cannot be combined automatically.

**Checks on 2026-12-21.** MacBook Pro M1 Pro, local execution, no queue.
The budget covered 12 game starts and three native slot checks. All were
used. The run numbers below identify the directories in
`.bench-out/regions8/`. See the [bench procedure](../../../scripts/bench/README.md)
for the commands. All nine comparisons of `character initial` against the
source snapshot gave a distance of 0 cm before the first tick.

| Runs | Result |
|---|---|
| 1, 3 | Loaded a stage 7 Valley session in Khorinis, opened the market door and saved in Jharkendar. Reload and return to Khorinis kept 1,762 NPCs, the Cavalorn flag, the open door and one copy of each journal entry. The parked record matched the inner copy. |
| 2, 12, 10 | Run 2 restored the door but the pass was too close to test unloading. Run 12 repeated the route to a distant Valley cell and saved there. Run 10 reloaded with the market out of range and returned to the open door. The ray passed through the doorway. |
| 4, 5 | Loaded a stage 7 Khorinis session in the Valley and saved inside the boundary band. Reload kept the Valley, 2,159 NPCs, chapter 4 and its one-time flag. Crossing back and forth retained that flag. |
| 6, 7 | A fresh Khorinis session restored 1,766 NPCs, Diego's transferred routine, the shared clock, both routes and door 427. The visit bytes went from 0,0 to 0,1 after a round trip. |
| 8, 9 | With streaming off, the ordinary save had no regional record. Reload restored 1,053 NPCs and both journal entries. |
| 11 | `SCENARIO=trigger` passed 8/8 including save and reload. Slot 7 held a single regional record and no temporary file remained. |

Three runs of a local native driver called `SaveGameHeader::load` and
`requireWritable` on 20 cases. Five compatible cases passed. Both checks
rejected eight inconsistent fixtures and seven mode or map mismatches.
The latter checks covered an active pair, a parked pair, a boundary save
and a single map. The four input file hashes stayed unchanged.

**Limitations.** The slot list checks metadata. It cannot certify every
entry inside an archive. The checks cover selected story states on macOS.
They do not cover a full campaign, Windows file replacement, interrupted
writes or moving external server memory between installations.

## Regional stage 9

**Question.** How much frame time and memory does the second region cost
at the same location? Can the hero cross both ways and reload a shared
slot without losing the world state? The frame target is 120 FPS, or
8.33 ms for all work in a frame.

**Method on 2026-12-21.** Windows, Ryzen 9 3950X, RTX 3080 10 GiB, Vulkan,
800 × 600, RelWithDebInfo with frame profiling and app cadence enabled.
Use one binary and an isolated base cache. Cook and verify both stock
maps with full collision geometry. Verify the stage 4 pair against the
same installation. The slot and both joined routes use this pair.
Run with `JIVAT_STREAMING=1`, `JIVAT_PHYSICS_STREAMING=1`,
four physics threads and automatic NPC tiers. The original measurements
switched modes in the same content root. To repeat the comparison, use
a second root with the same stock catalogues and no `worlds/oretrail/`.
Forcing moving physics in both cases keeps the Valley control comparable.

Use the [streaming benchmark](../../../scripts/bench/README.md)
with a normal clock, seed 73030, noon, no video, AI server, music or
audio device. Start a new process for each sample. Wait 10 seconds at the
first waypoint and for streaming readiness, measure only the moving
segment, then return to the start and wait another 10 seconds.

| Start | Single / joined | Waypoints in order at 2,000 cm/s |
|---|---|---|
| Khorinis | A / B | `NW_CITY_MERCHANT_TRADE_04`, `NW_CITY_HABOUR_BENCH_01`, `NW_FOREST_PATH_16` |
| Valley | C / D | `OC_GATE_GUARD_01`, `OW_VM_ENTRANCE` |

The original budget was 16 game starts. After extensions of 9, 5 and
3, the final approval at 32 actual starts allowed three further starts,
for a maximum of 35 including retries and the island.
Windows has no Linux queue. Use an exclusive worktree lock
and 12 consecutive three-second samples below 4% CPU and 10% GPU with
no other games or builds. Sample background CPU about once a second
through exit, subtracting game time. Exclude a run with a competing
game or build, median background CPU at least 5%, p99 at least 10% or
maximum above 10%.

Measure frame intervals between submitted frames, including skipped
attempts. Calculate FPS from the mean interval and percentiles within
each run, then take medians across clean runs. Peak working set comes
from Windows. Peak private bytes are the largest process sample at
roughly 50 ms intervals. Compare the same stop before and after each
trip using the median from 4.2 to 1.2 seconds before the end of each
wait. Vulkan allocations are the engine counter at segment end. The
three memory figures overlap and cannot be added.

**Windows save and traversal.** S1 started in Khorinis. The hero walked
south across the pass, passed the paired floor and residency probes,
opened the castle door in the Valley and saved there. L1 loaded the
same 16,939,847-byte file in a new process. The archive passed CRC
checks. Its header named the Valley and its session still used Khorinis
coordinates. The hero's position before the first tick matched the
saved coordinates exactly. Both sides of the reload had 1,753 NPCs
after clearing the approach for the walking test. L1 cleared two orcs
before the walk north. Both later entries reported a repeat visit.
The journal held one native entry and one mod note throughout. After
leaving the castle far behind and returning, the door stayed open and
the Jolt ray passed through it. Each process loaded one world, with
zero level changes and zero physics window stalls. Both exited with
code 0. L1 reached 12.82% background CPU and supplies functional evidence
only. This check covers the benchmark save path on Windows.

**Geometry check.** The first controls A1 and C1 read 211 and 171 GLBs
respectively. The converter had verified WCBs in the output directory.
At runtime [cookedChunkPath](../../../Jivat/common/worldchunkcook.cpp)
looks beside the selected GLB, which was still in the base. Exclude both
controls. Copy the original GLBs beside the WCBs in the test content
directory, compare their SHA-256 hashes with the base and verify all
403 and 429 pairs again. Require the expected number of loaded catalogues
and zero GLB reads in measured segments.

**Crashes before the comparison.** The original executable started
with SHA-256 `DE69AAA7E861`. Both stacks were resolved with its Windows
symbols. The original measurements are kept separately.

- In C2, a blocked NPC in the Valley tested an absolute destination
  near the map origin. The capsule swept outside the prepared terrain
  and `TerrainQueries::requireReady` raised an exception.
  [MoveAlgo](../../../Jivat/common/game/movealgo.cpp) now adds the
  rotated horizontal displacement to the current position for both
  side probe algorithms. The synchronous coverage check still applies.
- In T1, the hero crossed the pass south and returned through the mine.
  On the southbound mine leg, `Renderer::drawShadowResolve` tried to
  bind an empty material attachment at slot 12. Frame preparation had
  already selected the wet lighting path. The environment field can
  go inactive during `WorldView::preFrameUpdate`. A second activity
  check in [drawWetSurfaces](../../../Jivat/common/graphics/renderer_post.cpp)
  could then skip producing the promised outputs. The pass now follows
  the frame decision and uses the existing neutral input for an empty
  field. Dry frames that never scheduled the pass still skip it.

**Replay with both fixes.** All subsequent game runs used executable
SHA-256 `730E1A8A35027284A30B3C0E9427590DBC893D45206A50684C61B3D1A520D6FE`.
C3 completed the Valley route with 208 physics installs and no stalls.
Background CPU reached 24.44% at 2.07 s, so C3 contributes no timing
or memory results.

S2 and L2 repeated the save and reload on the corrected executable.
The 16,921,294-byte slot passed CRC checks on all 38,479 entries and
the recorded pair digest matched. The first snapshot at time zero matched
the saved position exactly. Both snapshots had 1,753 NPCs. After the
two orcs were cleared, the northbound crossing and subsequent return
had 1,751 NPCs. Both journal entries survived. The castle door stayed
open with no ray hit after reload and after eviction and return.

The walking test used forward input at a fixed 30 Hz. In the two frames
straddling global Z = −455 m the right foot was planted, and the root
matched the recorded floor. The height changed by +1.00 cm southbound
(S2 frames 105–106) and −1.28 cm northbound (L2 frames 187–188).
These frames are independent of the normal-clock timing samples below.

The fast route T2 passed the former renderer crash and reached three
of eight endpoints. Its check for a walkable floor at the opposite mine
exit failed. The benchmark process still returned 0 and wrote `done`.
Require the expected route, world, story and checkpoint counts as well
as no error events. Exclude T2 from the results.

T3 repeated the same route with position snapshots. The 20 m/s
[route driver](../../../Jivat/common/testbench_control.cpp) follows
the authored positions. The [mine waypoints](../../../Jivat/common/worldbase.cpp)
are 85 cm above the intended floor for downward queries. The last
position was (29028, 4463, −60935) cm. A high fall was already in
progress. The game logged a 33.34 m/s landing 43 ms after route end.
The hero moved 6.04 m horizontally over the next 1.2 s. After 4.5 s
the hero was 7.90 m from the target, outside the 3 m test radius.
Waiting longer did not solve it. T3 also failed. Keep the original
floor and distance checks. Treat this as a failed forced-motion test
and check the continuous path separately using normal input.

**Running across both boundaries.** W1 used the steering samples from
stage 4 in both directions. Each leg starts with a placement inside
the current region. Forward input drives the entire crossing. At 30 Hz
the first circuit finished all four legs. The hero stopped 1.00 m from
the southern mine target and 1.78 m from the northern target. Both
mine legs, followed by the southbound and northbound ore trail, crossed
Z = −455 m exactly once each. The two adjoining frames at each crossing
showed a planted right foot with the root at floor height. The largest
vertical change across those four pairs was 2.11 cm.

On the second circuit a roaming orc hit the hero repeatedly from frame
2,378 of the southbound mine leg. The hero stopped 10.19 m from the
target. The exit check correctly rejected the run. The world loaded once,
with no level change or physics stall. This is separate from the
high-speed landing in T3.

W2 repeated both circuits with an extra 50 m NPC clear on approach to
the south exit on each lap. Each extra clear removed one roaming orc.
This only affects the walking test. All timing runs kept the full
population. The two circuits had 11,227 recorded frames, eight physical
crossings, one world load, no level changes and no physics stalls. All
14 streaming waits succeeded. The first entry into the Valley was a
first visit. All seven subsequent entries were repeat visits. The
story region and both journal entries matched at all 14 story checks.
The mine exits ended within 1.01 m southbound and 1.78 m northbound of
the targets. The maximum vertical step across the eight boundary frame
pairs was 2.11 cm. See `W2/support.tsv` for the individual frames.

**Independent checks.** The macOS physics contracts and all 96
environment tests passed. The first incremental Windows island link
lacked the map records required by the layer check. No game started.
A clean build passed the same guard, all 835 program assertions and
the 900-frame island run. None of the 1,102 traced paths accessed
forbidden assets. See `island-fresh/report.json` in the replay directory.

**Khorinis.** All six runs followed the same 84 points over 634.61 m.
Each read 211 cooked cells. Each mode had two collision cache rebuilds
and one cache hit. The first frame took 8.50 s and 10.77 s respectively
on the medians, or 6.13 s and 7.11 s on the individual cache hits.

| Map | Runs | FPS | Frame p50 / p95 / p99 (ms) | Over 8.33 ms | Physics p99 (ms) | Peak working / private (MiB) | Vulkan end (MiB) |
|---|---|---:|---|---:|---:|---|---:|
| Khorinis | A3, A4, A5 | 131.01 | 7.54 / 9.49 / 11.37 | 26.60% | 0.78 | 1,234 / 2,553 | 1,238 |
| Joined | B2, B3, B4 | 115.87 | 8.52 / 10.56 / 13.64 | 54.69% | 1.39 | 1,335 / 2,672 | 1,240 |

Joining the Valley cost 11.6% of throughput, about 1.00 ms per frame.
The [NPC tick](../../../Jivat/common/world/worldobjects_npctick.cpp)
accounts for much of the difference. Total population rose from 1,053
to 1,766, while the median full tier went from 155 to 159. Simplified
NPCs took 1.414 → 2.011 ms per rendered frame. The full tier took
0.965 → 0.973 ms. Both sit inside world logic, which rose from 2.566
to 3.193 ms. Physics took 0.265 → 0.314 ms and parallel animation took
1.550 → 1.650 ms. These are medians of run means. The p99 columns
measure different distributions and must be read separately.

The second map added 100.6 MiB to peak working set and 119.4 MiB to
peak private bytes. At the market after the trip, working set was
1,201 → 1,311 MiB. Peak tracked geometry page use rose from 53.37 to
54.34 MiB and live textures from 70.81 to 76.54 MiB. A single return
per process cannot establish a leak or a steady-state memory bound.

**Valley of Mines.** Every route followed the same 57
points over 602.80 m and read 171 cooked cells. C4 overlapped a build
in 47 of 60 probes. D3 hit 66.22% background CPU on return. C7, D5
and D6 hit 23.79%, 25.70% and 27.07% respectively during startup.
Together with C3 that leaves three clean samples in each mode.
C5 hit the collision cache and reached the first frame in 4.38 s.
With a rebuild, C6 and C8 took 5.10 and 5.18 s. Joined runs rebuilt
the cache and took 10.20 to 10.38 s.

| Map | Runs | FPS | Frame p50 / p95 / p99 (ms) | Over 8.33 ms | Physics p99 (ms) | Peak working / private (MiB) | Vulkan end (MiB) |
|---|---|---:|---|---:|---:|---|---:|
| Valley | C5, C6, C8 | 227.80 | 4.79 / 7.47 / 8.55 | 1.15% | 0.64 | 1,099 / 2,250 | 947 |
| Joined | D2, D4, D7 | 165.06 | 5.96 / 7.87 / 11.30 | 3.46% | 0.73 | 1,304 / 2,627 | 1,111 |

Joining Khorinis reduced throughput by 27.5%, about 1.67 ms extra per
frame. The median peak working set increased by 204.7 MiB and peak
private bytes by 377.5 MiB. Joined working set peaks ranged from 1,178
to 1,308 MiB. Vulkan ended at 1,111 to 1,237 MiB. The CPU and GPU
memory ranges do not track each other run by run. Population rose from
714 to 1,766, with 106 to 109 NPCs in the full tier. Mean time in
the simplified tier rose from 0.470 to 1.308 ms per frame, world logic
from 1.145 to 2.242 ms, physics from 0.125 to 0.190 ms and parallel
animation from 0.270 to 0.643 ms.

**Spawn positions.** Match the startup floor records by index, symbol,
waypoint and routine. All positions were reproducible within a given
configuration. Relative to the single-map hero spawn, every record within
128 m horizontally matched exactly across modes, including the hero
(67 in Khorinis, 14 in the Valley). Farther out, 962 of the 1,053
Khorinis records and 693 of the 714 Valley records differed by more
than 1 cm in 3D. A horizontal offset within 1 cm of one metre accounted
for 848 and 676 records respectively. The largest 3D difference was
3.99 m for a snapper about 354 m away in the Valley.

In the joined mode [routine placement](../../../Jivat/common/world/objects/npc_motion.cpp)
uses the calculated waypoint floor for distant NPCs. The ordinary
[placement search](../../../Jivat/common/world/startupfloor.cpp)
starts at a 100 cm horizontal offset. The runs compare the two playable
configurations with the same route, without assuming identical distant
poses. Check the transition to full physics for the outliers before
claiming placement equivalence.

**Stage 9 decision.** The paired mode remained opt-in at this stage. Both
boundaries work on foot in the controlled traversal. The joined
Khorinis route misses the whole-frame target. The normal-clock benchmark
drives the hero along authored waypoints. The fast mine exit remains
unverified under that method. The walking test does not cover combat
on the approach, or a full campaign.
The next performance target is the simplified NPC tick. Verify that
distant events and routines still advance before accepting a speedup.

The fixed build exited normally in all 24 game runs, 0.66 to 1.44 s
after the last benchmark message. The twelve clean
performance runs each had one world load, zero level changes, zero
physics stalls and zero missing near VOBs. Maximum sampled background
CPU across those twelve runs was 8.24%. The original nine starts,
24 on the corrected build and the island used 34 of 35 approved starts.
Successful idle checks for the 33 game starts took 13,968.31 s.
This excludes a 90-minute wait that expired without starting the game,
a stalled launch helper, builds and island checks. An idle modification
launcher alone did not count as a game. The load limits still applied.
Local evidence lives in `.bench-out/regions9/` for the
original runs and `.bench-out/regions9/fixed/` for the replay. The
latter contains the benchmark inputs, individual logs, `results.tsv`,
`mean-ms.tsv` and the interactive `comparison.html`.

## Regional NPC cost

**Goal.** Reduce the CPU cost of distant actors on the two stage 9
routes while preserving their schedules, combat and animation. Check
where the second region consumes memory and whether live allocations
grow when the player revisits the same location.

**Profile and fix.** A 21 s sample of the macOS game on the market to
forest route showed repeated calls from the idle checks and normal NPC
ticks into `ModGameRules::isDead` and `isUnconscious`. A negative test
could search NPC, item, dialogue, state and routine names in the story
catalogue. The predicates for death, unconsciousness, conversation and
attack depend on the current AI state and the bound rules.
[ModGameRules](../../../Jivat/common/modkit/modgamerules.h) now
opts into the existing four flags on each NPC. The NPC updates them on
[entry and exit](../../../Jivat/common/world/objects/npc_routine.cpp)
and [load](../../../Jivat/common/world/objects/npc_save.cpp).
[Rebinding rules](../../../Jivat/common/world/worldobjects_status.cpp)
refreshes them even for actors held outside the active array. No new
per-actor storage, save fields or settings are required. Other rules
implementations retain direct queries unless they opt in. Both simulation
tiers retain their original cadence.

**Local check.** The first Mac launch stopped at the app cadence command
because the local binary lacked that build option. The two samples used
the same 84-point route without the Windows timing commands. On return
from the forest, the test camera at the market cast a ray to an ankle
still at the previous pose, beyond prepared terrain. The
[bench visibility test](../../../Jivat/common/testbench.cpp)
now considers an uncovered segment occluded and tries again on the next
frame. The third launch reached the market again and exited normally,
with zero physics stalls. Neither repeated status lookup appeared in
the second sample. The Mac samples locate CPU work only. The standalone
phase 4, M5A, M5B and physics contracts passed.

**Windows replay, 21–22 December 2026.** The stage 9 routes used the
same seed (73030), noon, 20 m/s, 800 × 600 Vulkan, four physics threads
and automatic NPC tiers on a Ryzen 9 3950X and RTX 3080. Physics
streaming stayed on. The regional switch selects the single or joined
mode. Before each launch we required 12 consecutive three-second
probes below 4% CPU and 10% GPU with no game or build running.
Two idle launcher processes were identified by PID, creation time and
unchanged CPU time. No other user's processes were stopped.

The arrows compare the three clean runs per mode in [stage 9](#regional-stage-9)
with three clean runs per mode after the fix (A1–A3, B1–B3, C1–C3,
D2–D4). Each row gives the median of each run's FPS, mean simplified
tick time per rendered frame, p99 frame interval and fraction of frames
over budget. Routes and startup floor records matched byte for byte
within each configuration. Separate controls used the preserved stage 9
binary (SHA-256 prefix `730E1A8A3502`, candidate `35A4825C94F3`).
These fresh controls A8, B8, C8 and D8 yielded 129.98, 114.56,
218.23 and 160.81 FPS in table order. They are separate from the
three-run medians.

| Route | FPS | Simplified (ms/frame) | Frame p99 (ms) | Over 8.33 ms |
|---|---:|---:|---:|---:|
| Khorinis alone | 131.01 → 160.89 | 1.414 → 0.594 | 11.37 → 9.19 | 26.60% → 2.01% |
| Khorinis joined | 115.87 → 146.79 | 2.011 → 0.821 | 13.64 → 10.72 | 54.69% → 4.85% |
| Valley alone | 227.80 → 257.39 | 0.470 → 0.197 | 8.55 → 7.95 | 1.15% → 0.84% |
| Valley joined | 165.06 → 212.74 | 1.308 → 0.491 | 11.30 → 9.71 | 3.46% → 1.85% |

With more frames in the same trip, fewer NPC updates fall in each
frame. Dividing the entire simplified tier time by updates dispatched
also shows a saving. The joined routes went from 4.80 to 2.24 µs per
update in Khorinis and 4.69 to 2.27 µs in the Valley, including
scheduling. Full tier time fell from 0.973 to 0.639 and 0.797 to
0.423 ms/frame respectively. Physics time per frame at p99 fell from 1.39 to
0.81 and 0.73 to 0.65 ms. Both joined routes still miss the 8.33 ms
whole-frame target at p99. Regional streaming was still opt-in at this stage.

**Memory.** The OS reports the working set high-water mark. Private
bytes are the highest sample at 50 ms intervals. Vulkan shows live
allocator pages at the end of movement. These measures overlap and
have different time bases. All values are medians in MiB.

| Route | Peak working set | Peak private bytes | Vulkan end |
|---|---:|---:|---:|
| Khorinis alone | 1,234.20 → 1,235.85 | 2,552.82 → 2,545.00 | 1,237.64 → 1,237.61 |
| Khorinis joined | 1,334.80 → 1,339.93 | 2,672.18 → 2,658.80 | 1,240.00 → 1,238.99 |
| Valley alone | 1,099.05 → 1,191.94 | 2,249.69 → 2,331.22 | 946.55 → 1,071.55 |
| Valley joined | 1,303.72 → 1,314.80 | 2,627.14 → 2,643.96 | 1,111.35 → 1,236.51 |

Joining the maps on the new binary adds 104.08 MiB working set and
113.80 MiB private bytes in Khorinis, 122.86 and 312.74 MiB in the
Valley. The largest change between binaries is in the single Valley.
The fresh old control C8 and all three new runs ended with
1,071.54–1,071.55 MiB of Vulkan pages. The new median exceeded C8
by 67.12 MiB in peak working set and 68.71 MiB in peak private bytes.
The frame log crossed the 12,288 record boundary on all three new
runs. One extra 11.09 MiB block alone cannot account for this difference.

**Allocation traces.** A separate candidate build (`296537D3F5B9`)
recorded live C++ and Jolt allocations, stacks for requests of at
least 64 KiB, and successful Vulkan page allocations and frees. A9
made one trip in Khorinis alone. B9, C9 and D9 made three trips in one
process per configuration. Each return includes ten seconds at the
start and a streaming readiness check. The trace build's times and
process peaks are excluded above. Background CPU reached 21.29% in C9
and 14.27% in D9. Their allocation counts describe those processes only.

**Cost of the second region.** At the first return, joining the maps
added 98.81 MiB of live C++ allocations and 1.24 MiB of Jolt allocations
in Khorinis. In the Valley the differences were 161.01 and 1.53 MiB.
Most of that gap was already present before rendering. The table shows
the increase in the joined-minus-single gap in live C++ and Jolt
allocations during selected startup phases. Values are in MiB.

| Phase | Khorinis | Valley |
|---|---:|---:|
| Waypoint network | 3.95 | 10.24 |
| World objects | 18.61 | 40.02 |
| Script startup including NPC creation | 58.04 | 71.80 |

Large allocations under `VisualObjects::implAlloc` and
`InstanceStorage::alloc` accounted for 18.29 and 38.62 MiB of the
respective gaps at the first return. These owners overlap the phases.
The Valley trace also held one more 128 MiB and one more 32 MiB
device-local Vulkan page with both maps loaded. That accounts for
160 MiB of the 164.22 MiB difference in the engine's allocation counter.

**Single Valley.** From the initial castle stop to the first return
in C9, committed private regions reported by `VirtualQuery` grew
186.54 MiB. Windows heap commitment grew 60.80 MiB. Two pre-existing
1 GiB reservations outside the identified heap regions committed an
additional 51.25 and 39.06 MiB. Together they gave back 50.19 MiB
between the second and third returns. Their owner is unknown. The
allocation trace covers the engine and Vulkan pages, but has no
stacks for individual Windows virtual memory commits. Attributing the
whole peak to NPC state, Jolt or a driver would require more evidence.

**Repeated trips.** Changes from the first to the third return in MiB
include allocations held for diagnostics.

| Joined route | Live C++ change | Frame records | Streaming samples | Remaining change | Live Jolt |
|---|---:|---:|---:|---:|---:|
| Khorinis | +50.60 | +33.28 | +14.47 | +2.85 | 64.65 → 64.65 |
| Valley | +78.77 | +55.47 | +21.70 | +1.60 | 60.42 → 60.39 |

[FrameProfile](../../../Jivat/common/frameprofile.cpp) keeps
4,096-record blocks alive for late GPU callbacks.
[TestBench](../../../Jivat/common/testbench.cpp) retains streaming
samples for CSV export. Their two backing stores explain 94% and 98%
of the live C++ increase. The remainder includes sound buffers. Vulkan
grew by 0.60 and 0.00 MiB across those returns. In C9 the two buffers
accounted for 72.60 of 74.45 MiB. Jolt fell by 0.05 MiB. Three trips
cannot rule out a slower leak or explain a process peak by themselves.

**State checks.** At 24 stops the trace compared all four cached
answers against direct calls for every NPC. All 32,881 sets matched.
The sample covered positive death and attack states. Unconsciousness
and conversation had only negative observations. Each trace reported
zero missed allocations and zero unknown frees.

**Crossings and run accounting.** W1 repeated the controlled stage 9
walk with the approaches cleared. Two round trips on each path gave
eight crossings, one first visit, 14 successful streaming waits and
14 matching story and journal checks. Each of the 16 frames straddling
the boundary had valid foot IK and floor contact. The largest vertical
step was 2.11 cm. Background CPU peaked at 10.80% in W1, so only its
gameplay checks count. The forced-speed mine exit from stage 9 remains
outside this test.

All 26 budgeted Windows launches finished with one world load, zero
level changes, zero physics stalls and a normal exit. Five timing runs
(A0–D0 and D1) exceeded the 10% background CPU limit. D0 also overlapped
a build. The 12 accepted candidate runs and four fresh controls peaked
at 8.03% background CPU. The four traces and W1 are separate. Windows
used a worktree lock without the Linux queue. Idle checks leading to
launches took 5,311 s in total. Two interrupted waits logged at least
1,980 and 5,400 additional seconds without launching the game.

Local evidence is in `.bench-out/regions10/`. See `comparison.html`
and `comparison.tsv` for clean runs, `heaps.log`, `details.log`,
`reservations.tsv` and `vulkan.log` for allocation traces and
`W1/support.tsv` for the boundary frames.

## Regional frame profile

**Goal.** Limit memory held by the two recorders identified in the
[NPC measurements](#regional-npc-cost), identify the Windows virtual
memory owners and localize the slowest frames. Keep the routes, output
columns, absolute timestamps, GPU attribution and 262,144 attempt limit.
Discard runs with missing samples, overflow or background interference.

**Record lifetime.** [FrameProfile](../../../Jivat/common/frameprofile.cpp)
previously kept an entire block of 4,096 attempts for each new block of
frames. A callback can outlive many later submissions, so recycling by
frame number alone would corrupt data. The recorder now gives a slot to
one attempt at a time. Worker scopes, handoffs and GPU operations hold
references. If all 512 slots are busy, the next attempt counts as
overflow. [Metal](../../../Jivat/lib/Tempest/Engine/gapi/metal/mtcommandbuffer.cpp)
checks for a pass profile before acquiring a slot.

Before reusing a slot, the render thread writes a binary snapshot to
buffered temporary storage. A position index preserves order. Shutdown
writes the same CSV columns for resident and stored records. The
[bench](../../../Jivat/common/testbench_report.cpp) formats each
residency sample directly into a buffered CSV. The two changes trade
memory for extra work during capture. The recorder can be disabled by
unsetting `JIVAT_FRAME_PROFILE`. Details and limits are in
[performance measurements](../../../docs/performance.md).

**Local checks.** The [standalone test](../../../Jivat/tests/frame_profile_test.cpp)
passed at 25,000 and 262,145 attempts. The longer run reported exactly
one overflow. It exercised an early GPU pass stored on disk, a delayed
worker context, delayed GPU and geometry completions and callbacks after
shutdown. A separate saturation test pinned all slots, observed one
dropped attempt and verified 25,512 ordered rows with four late workers.

Using one process per binary on macOS, the same 262,145-attempt test
took 7.59 s before and 9.74 s after the change. Peak resident memory
fell from 711.02 to 13.06 MiB. This includes CSV output and validation.
It measures recorder cost in isolation. On this build one slot occupies
2,848 bytes, an index entry 16 bytes and a binary snapshot 4,248 bytes
before optional GPU passes.

**Windows comparison, 2026-12-22.** Ryzen 9 3950X, RTX 3080, Vulkan,
800 × 600, four physics threads, normal cadence, noon, seed 73030.
Physics streaming and frame capture were on throughout. The two
Khorinis routes used the same 84 points over 634.61 m from the market
via the port to the forest. The Valley routes used 57 points over
602.80 m from the castle to the mine. Both ran at 20 m/s.

Each cell below shows the previous three-run median, one fresh control
on the same executable (`35A4825C94F3`) and the new three-run median
(`46F9915C0E71`). Each launch required 12 consecutive three-second
probes below 4% CPU and 10% GPU with no competing game or build.
During capture, reject competing processes and background CPU at or
above 5% median or 10% p99, or above 10% in any sample. Route scripts
and NPC floor digests matched byte for byte within each configuration.
All runs in the table loaded once with no physics stalls, world changes,
missing nearby objects or failed readiness checks.

| Route | FPS | Frame p99, ms | Peak working set, MiB | Peak private bytes, MiB |
|---|---:|---:|---:|---:|
| Khorinis alone | 160.89 / 163.97 / 157.24 | 9.19 / 8.87 / 9.32 | 1236 / 1239 / 1215 | 2545 / 2542 / 2524 |
| Khorinis joined | 146.79 / 148.50 / 142.85 | 10.72 / 10.27 / 10.79 | 1340 / 1338 / 1316 | 2659 / 2659 / 2636 |
| Valley alone | 257.39 / 256.65 / 255.55 | 7.95 / 7.78 / 7.80 | 1192 / 1178 / 1079 | 2331 / 2310 / 2215 |
| Valley joined | 212.74 / 203.43 / 201.33 | 9.71 / 11.18 / 10.35 | 1315 / 1300 / 1278 | 2644 / 2626 / 2597 |

Intervals run from one presented attempt's start to the next in motion.
Working set uses the Windows high-water mark. Private bytes use the
highest 50 ms sample over the full process. Live Vulkan page totals
overlap process memory. The single Valley's end total changed from
1,071.55 to 946.55 MiB. Even the three new runs at 946.55 MiB span
1,012–1,127 MiB in peak working set. The recorder alone cannot explain
the 113 MiB median reduction.

**Capture cost.** Median FPS fell by 0.7–5.4% versus the prior series.
The gap between the last timestamp of one attempt and the next start
includes the spill. Its per-run median rose from 2.7–3.5 µs in the
fresh controls to 7.6–9.5 µs, and p99 from 18–23 µs to 119–138 µs.
The mean gap increased by 6–7 µs per frame. The total mean frame
interval increased by 28–267 µs per route versus the previous series.
The gap excludes slot pinning and formatting residency rows inside
the frame. The between-run comparison cannot isolate those costs.
Both joined routes still miss the 8.33 ms frame budget at p99.

**Slow frames.** Pool the three new runs for each route, rank
begin-to-begin times and inspect the slowest 1%. Match residency rows
by order within each segment because simulation frame numbers can
repeat. The next table counts distinct frames. The last three columns
classify the frames over 16.67 ms by the longest CPU phase.

| Route | Intervals | Resource table updates in slowest 1% | Over 16.67 ms | Render encoding | NPC animation during step completion | Full NPC tick |
|---|---:|---:|---:|---:|---:|---:|
| Khorinis alone | 14,832 | 98 / 149 | 41 | 29 | 10 | 2 |
| Khorinis joined | 13,615 | 108 / 137 | 34 | 28 | 2 | 4 |
| Valley alone | 23,319 | 79 / 234 | 0 | 0 | 0 | 0 |
| Valley joined | 18,164 | 148 / 182 | 20 | 8 | 10 | 2 |

In the joined runs, all 70 Khorinis terrain publication frames and
67 of 69 in the Valley landed in the slowest 1%. Each publication
coincided with a [resource table update](../../../Jivat/common/graphics/drawbuckets.cpp).
Mean CPU encoding rose from 1.89 to 6.57 ms in the Khorinis tail
and from 1.69 to 6.77 ms in the Valley tail. The table update scope
itself averaged only 0.72 and 0.66 ms there. Command recording took
3.47 and 3.74 ms. These timings are nested. The overlap warrants
profiling [frame preparation and recording](../../../Jivat/common/graphics/renderer.cpp)
around tile publication before attributing the delay to descriptors.

The worst joined frames lasted 35.07 and 36.05 ms. The
[NPC animation pass](../../../Jivat/common/world/worldobjects.cpp)
took 30.17 and 29.79 ms respectively, with no table update. All ten
long Valley animation frames occurred in D2. The pass includes
waiting for workers, so its elapsed time cannot identify an expensive
actor. In the other six joined frames dominated by the simulation
tick, full NPC work took 9.48–18.11 ms and simplified NPC work took
0.64–1.00 ms. No physics step exceeded 2.03 ms on the joined routes.
No measured GPU duration exceeded 16.67 ms on any route.

**Five consecutive Valley trips.** D7 used the timing executable and
both regions. All 41,890 attempts survived shutdown in order, with
29,623 matching residency samples and completed GPU times. The process
exited 3.24 s after the bench finished. At successive returns the
working set was 1,149 / 1,285 / 1,269 / 1,294 / 1,293 MiB and private
bytes were 2,463 / 2,598 / 2,553 / 2,580 / 2,579 MiB. These are medians
over the last 4.2 to 1.2 seconds before each return marker. At the ends
of the five outbound trips Vulkan held 1,111 / 1,111 / 1,239 / 1,239 /
1,239 MiB. The step size matches one 128 MiB allocator page. The last
two returns were stable. Five trips cannot exclude a slower leak.

**Windows allocation owners.** A separate diagnostic executable
(`ECBB6B89FDC4`) recorded virtual allocation events and stacks with
ETW. Keep only the test process and join events to user stacks by
thread and performance counter timestamp. Match the addresses to
the allocation bases from `VirtualQuery` at each stop. Identify
the caller by its offset in the loaded module after the Windows
system calls. The following offsets apply to this driver build.

| First caller on commit | First single-Valley trip, committed MiB at castle → first return | Change, MiB |
|---|---:|---:|
| `nvoglv64.dll+0xaa3cea` | 194.38 → 243.12 | +48.75 |
| `nvgpucomp64.dll+0x6029f1` | 33.31 → 70.88 | +37.56 |
| `nvwgf2umx.dll+0x1dd73a` | 14.31 → 14.31 | 0.00 |

These are three 1 GiB address reservations in the NVIDIA driver.
The first two explain 86.31 MiB of added commit in this reproduction
(C9). Deltas use unrounded page counts. All 6,063 commits in the
three ranges across C9, D9 and B9 had stacks and matched the module
that reserved the range. ETW reported zero lost events and buffers.
Some decommit stacks were incomplete. Compute the net changes from
page states at the markers. The stacks establish ownership in these
runs, without identifying internal driver functions or proving why
the driver kept the pages. The previous series had no ETW stacks.
Separately, a 128 MiB device-local Vulkan allocation can raise process
private bytes by 128.25 MiB in the instrumented allocator. That is a
different measurement from commit within these reservations.

C9, D9 and B9 started on an idle host but reached 28.53%, 98.92% and
10.08% background CPU. Use their stacks for attribution only. No
diagnostic launch contributes to the timing or peak comparisons.

**Memory retained between returns.** The same three diagnostic
processes give the following changes in live allocations from the
first to the third return. The recorder column uses stacks for live
allocations of at least 64 KiB. It is included in the live C++ total.
The former streaming sample vector is absent. Only the small position
index grew at the frame recorder's allocation site.

| Route | Previous recorder growth, MiB | Recorder growth, MiB | All live C++ growth, MiB | Jolt change, MiB |
|---|---:|---:|---:|---:|
| B9, Khorinis joined | 47.75 | 0.23 | 3.22 | 0.00 |
| C9, Valley alone | 72.60 | 0.35 | 0.86 | +0.01 |
| D9, Valley joined | 77.17 | 0.35 | 1.42 | <0.01 |

**Validation.** The standalone Windows island passed 835 program
assertions and the 900-frame acceptance run with four crossings,
one jump and landing and no forbidden paths. The incremental link
log lacked the archive extraction records needed by the layer check.
A fresh build passed the standard check without changing its rules.

The first 28 launches included four controls, 12 clean candidate
measurements, seven rejected timing attempts, three allocation traces,
the five-trip check and the island. Recorded idle checks before the 27
regional launches took 8,681 s, excluding time waiting to build and
one interrupted preflight. There was no compute queue. All 27 exited
normally. The 12 clean candidate CSV files contained 124,349 ordered
records with no overflow. All 69,930 timed intervals had GPU results.
The local evidence under `.bench-out/regions11/` includes
`comparison.html`, `comparison.tsv`, `slow-frames.tsv`,
`vm-summary.tsv`, `ownership.log`, `csv-check.log` and
`island/report.json`. Each trace directory contains `vm-owners.tsv`
and `vk-pages.tsv` for the individual stacks.

## Physics cost on the regional routes

**What the benchmark measures.** Reuse the 12 clean Windows runs above
(`46F9915C0E71`, four workers, 69,930 timed intervals). Both map modes
stream physics. The [Physics scope](../../../Jivat/common/world/world.cpp)
times [DynamicWorld::tick](../../../Jivat/common/physics/dynamicworld.cpp),
including item queries, cloth preparation, fixed steps and synchronization.
[Window installation](../../../Jivat/common/game/gamesession.cpp),
most character movement and deferred cloth completion are separate.
[Jolt 5.6.0 Update](https://jrouwe.github.io/JoltPhysicsDocs/5.6.0/class_physics_system.html)
waits for its worker jobs. Report elapsed time and avoid adding nested
zones, worker time or the overlapping `step_ms` diagnostic.

| Route | Physics per frame, ms | Per call, ms | Frame time share | Physics p99, ms | With / without a fixed step per call, ms |
|---|---:|---:|---:|---:|---:|
| Khorinis alone | 0.241 | 0.243 | 3.75% | 0.778 | 0.496 / 0.082 |
| Khorinis joined | 0.269 | 0.269 | 3.85% | 0.835 | 0.512 / 0.093 |
| Valley alone | 0.110 | 0.196 | 2.84% | 0.639 | 0.426 / 0.041 |
| Valley joined | 0.168 | 0.202 | 3.38% | 0.807 | 0.464 / 0.059 |

Pool means and divide total Physics time by total begin-to-begin time.
Use the median of three per-run p99 values. The [game clock](../../../Jivat/common/mainwindow.cpp)
skips short ticks. In the Valley, 43.7% of frames alone and 16.7% joined
had no Physics call. With buoyancy enabled, the first
[Water scope](../../../Jivat/common/physics/collisionworld_water.cpp)
marks an advancing step. This agreed with all 3,926 matched `advanced`
flags. It cannot count substeps. Advancing frames accounted for 79.8%
and 81.0% of joined Physics time. Across the 54 joined frames longer
than 16.67 ms, Physics peaked at 0.779 ms.

**Repeated falls inflate the baseline.** The 20 m/s
[route](../../../Jivat/common/testbench_control.cpp) uses authored
waypoint positions. The [driver](../../../Jivat/common/testbench_loop.cpp)
sets the hero's position every tick. [Gravity](../../../Jivat/common/game/movealgo.cpp)
can still accumulate fall speed. [High fall](../../../Jivat/common/world/objects/npc_ragdoll.cpp)
creates a dynamic ragdoll. Subsequent position changes
[relocate the rig](../../../Jivat/common/world/objects/npc_motion.cpp).
While a dynamic ragdoll is awake, [CollisionWorld](../../../Jivat/common/physics/collisionworld.cpp)
requests two collision substeps for the whole Jolt system to protect limb
contacts. The fixed clock stays at 60 Hz. The joined routes logged 10
hero falls in 95.22 s and 11 in 90.45 s. Time between start and landing,
clipped at route end, covered 44.5% and 33.1% of game time respectively.

| Joined route | Physics mean during fall / reference, ms | Jolt mean during fall / reference, ms | Jolt sample counts | Matched 100 ms bins | Median paired Physics increase, ms |
|---|---:|---:|---:|---:|---:|
| Khorinis | 0.642 / 0.283 | 0.432 / 0.144 | 274 / 194 | 40 | +0.340 |
| Valley | 0.575 / 0.241 | 0.423 / 0.117 | 175 / 184 | 78 | +0.326 |

Use advancing frames only. Trim 50 ms inside both fall markers. The
reference excludes 50 ms before entry through 2.6 s after landing for
recovery. Stop both samples 400 ms before the first other actor's
`ragdoll_birth_peak`. Jolt timing comes only from post-install probes.
For each elapsed route bin containing both states across runs, subtract
the reference median from the falling median. All 118 differences were
positive. The bins share runs and are correlated. On five further trips
in the existing D7 capture, Physics medians were 0.526–0.582 ms during
falls and 0.184–0.222 ms in the reference. Earlier ordinary movement
checks (stage 9 W2 and regional NPC W1) recorded zero hero high falls.
They used different paths and builds. They provide no timing control.

**Direct check.** Five local Metal launches passed without a queue.
Use instrumented copies of the sources, one per configuration plus a
second joined Khorinis run counting active layers. The Mac used 33–34 ms
ticks with frame capture off. Compare states within each platform.
On the last run 1,148 of 1,906 fixed steps had 17 active ragdoll bodies
and two collision substeps. These averaged 0.414 ms in Update versus
0.082 ms on the remaining 758 steps and accounted for 88.4% of Update
time. All 676 sampled steps inside falls used two substeps, all 728
reference steps used one. Kinematic living bodies accounted for 80.5%
of active rigid-body observations across the route. Counts alone give
no estimate of solver time per layer.

**A different cause of spikes.** In 111 of 117 joined Khorinis frames
and 46 of 59 joined Valley frames with Physics above 1 ms, more than
0.5 ms elapsed before the first buoyancy pass even after subtracting
all recorded cloth time from the interval starting at cloth preparation.
This lower bound includes scheduling delays. Only 14 and four of the
slow frames coincided with installation. Across all installs, joined
installation p99 was 0.229 and 0.153 ms. The two 6.6 ms outliers in
Khorinis alone were later in the tick and lack direct Jolt samples.

In the original build, [item activation, retirement and movement](../../../Jivat/common/world/objects/item.cpp)
invalidated the [world indices](../../../Jivat/common/world/worldobjects.cpp).
The next [wake query](../../../Jivat/common/world/worldphysics.cpp)
could [rebuild the entire item tree](../../../Jivat/common/world/spaceindex.cpp)
before integration. Direct timers inside `CollisionWorld::wakeItems` on
the Mac measured the following work on the four primary runs.

| Route | Items scanned per rebuild | Rebuilds | Median build, ms | Mean wake with / without rebuild, ms |
|---|---:|---:|---:|---:|
| Khorinis alone | 2,461 | 34 | 0.538 | 0.588 / 0.015 |
| Khorinis joined | 3,401 | 33 | 0.632 | 0.753 / 0.016 |
| Valley alone | 964 | 9 | 0.156 | 0.170 / 0.010 |
| Valley joined | 3,295 | 14 | 0.586 | 0.616 / 0.009 |

In the first joined Khorinis run, disabling physics dirtied the index
first 18 times, enabling it 13 times and moving an item twice. The
joined Valley counts were six, four and four. Windows spikes recur near
the same positions (4.063–4.066 s versus 4.067 s on Mac in Khorinis,
3.760–3.763 s versus 3.800 s in the Valley). Windows lacks a direct
index timer, so the attribution there remains provisional.

**Next checks.** Keep the forced route as a stress case. Measure normal
input separately with zero unintended falls. Record active ragdolls,
collision substeps, Update and item rebuilds on Windows. Test incremental
changes to item membership with the same query order, wake budgets,
sleep, save and reload behavior. Preserve the contact safeguards. For
frames above 16.67 ms prioritize the encoding and NPC work identified
above. Local evidence in `.bench-out/regions11/physics-study/` includes
`summary.tsv`, `falls.tsv`, `B-matched.tsv`, `D-matched.tsv`, `repeat.tsv`,
`layers-route.tsv`, the diagnostic scripts and per-tick captures.

## Regional running and item updates

**2026-12-22.** Measure normal movement separately from the waypoint
stress test. Both [Khorinis](../../../scripts/bench/streaming-physics-khorinis.bench)
and the [Valley](../../../scripts/bench/streaming-physics-valley.bench)
hold forward and steer the hero using the normal character controller.
Check the world, controller, start and finish, horizontal speed between
checkpoints and absence of hero high falls. Reset the position outside
the timed interval, settle for ten seconds and wait for residency before
the 20 m/s forced path. The historical 5 m/s `run` is also forced.
Compare each path with itself using [per-pass reports](../../../scripts/bench/README.md#regional-physics).

**Index.** [Registered items](../../../Jivat/common/world/worldobjects.cpp)
now update their own [index entry](../../../Jivat/common/world/spaceindex.cpp)
on insertion, wake, sleep and static movement. Retain the original split
coordinates when reusing an empty node inside its ancestors' bounds.
New static entries without a suitable node share the end of the dynamic
list, with the same radius test as the tree. The 64th requests a lazy
rebuild. Bulk load, global invalidation and deletion compaction at 25%
remain available. Moving across a split can require a linear pointer
search. No new per-item storage or runtime switch.

The [headless contract](../../../Jivat/tests/world_spaceindex_contract.cpp)
on Mac checked split reuse, moving across the root, tail compaction and
the 120-byte index layout. A budget of eight woke the same subset of 16
items as the reference. Repeated wake, sleep and wake needed zero further
builds. Equal-distance ties after changes are not guaranteed to follow
the order of a freshly partitioned tree.

An isolated Mac probe alternated invalidation and incremental updates
on the same synthetic positions. Flip one object's dynamic flag and time
the index change plus a 450 cm query. After 16 warmups per population,
all 512 paired result multisets matched. At 3,401 and 3,295 objects the
median fell from 633 and 685 µs to 1.29 and 1.42 µs respectively, with
256 versus zero rebuilds per population. These are operation timings.
Only the regional trials measure end-to-end frame effects.

**Windows measurements.** On the Ryzen / RTX 3080 stand, compare
`46F9915C0E71` with `4710D8B281E4` (SHA-256 prefixes). Same content,
Vulkan 800 × 600, four Jolt workers, automatic NPC tiers, no audio,
both catalogues and both streaming flags on in each version. Record
the two segments in the same process, in that order. Alternate builds
and reverse the order for the middle repetition. Use the median of
three clean runs per build and region. Each row reads old → incremental.

| Route | Physics p99, ms | Frame p99, ms | Mean FPS | Physics > 1 ms per 10,000 frames | Hero high falls, total |
|---|---:|---:|---:|---:|---:|
| Khorinis, input 61.8–61.9 m | 0.393 → 0.388 | 8.738 → 8.262 | 138.8 → 144.2 | 2.67 → 0 | 0 → 0 |
| Valley, input 52.1 m | 0.192 → 0.195 | 7.018 → 6.840 | 248.0 → 255.0 | 0 → 0 | 0 → 0 |
| Khorinis, forced 634.6 m | 1.013 → 0.734 | 10.833 → 10.487 | 142.6 → 147.3 | 100.98 → 7.83 | 10 → 11 |
| Valley, forced 602.8 m | 0.728 → 0.664 | 9.298 → 9.071 | 206.2 → 219.5 | 30.28 → 4.07 | 10 → 10 |

Across 106,993 submitted intervals, forced Physics p99 fell 27.5% and
8.7%. The run-to-run ranges overlap for input in both regions. The
3 µs rise in the Valley fits within the 183–205 µs control range.
Of 137 and 57 forced control frames above 1 ms, 129 and 48 respectively
also exceeded the 0.5 ms lower bound before buoyancy described above.
None of the 11 and eight remaining slow frames exceeded it. The timing
is indirect on Windows. The synthetic probe isolates index maintenance.
Frame times also reflect NPCs, rendering, fall recovery and scheduling.

All four frame p99 comparisons passed the series tolerance of the larger
of 1 ms and the control spread. The 8.33 ms target applies to the whole
frame. Both input medians meet it in this sample. Forced p99 still exceeds
it, and forced Valley frames above 16.67 ms increased from 11 to 14.
The worst such frame rose from 22.02 to 27.24 ms. Khorinis fell from
38 to 25 frames above 16.67 ms on the forced route.

Median peak working set and peak sampled private bytes in MiB cover the
entire process, including startup, both paths and return. Khorinis
measured 1,334.5 → 1,318.7 and 2,650.1 → 2,630.9 respectively. The
Valley measured 1,304.3 → 1,284.4 and 2,610.8 → 2,596.0. These small
differences do not isolate the index's contribution to memory.

Require 12 consecutive three-second samples below 4% CPU and 10% GPU
with no active competing job. Reject launches with a competing process,
median background CPU ≥ 5%, p99 ≥ 10% or any sample above 10%.
Of 20 timing launches, two preliminary forced-only controls and six
paired attempts were excluded for background work. Accepted Khorinis
controls BPa4–6 and candidates BPb2–4, Valley controls DPa1/2/4 and
candidates DPb2–4 each loaded one world, changed none and recorded zero
physics stalls, missing near VOBs or raw geometry reads. All exited with
code zero within 1.8 s after completion.

**Interaction and persistence checks.** Use the same candidate without
the frame profiler. With both regions active, go to `NW_TAVERNE_IN_05`
and wait for residency before the tavern steps of `placed-items`. Four
items moved with the table, no excluded items moved. Both cold reloads
passed [the save comparison](../../../scripts/placed_items_report.py)
for 3,401 items including 3,271 linked to the source scene. Maximum
position difference was 0 cm. Identity, ownership, body and sleep state,
velocity and transform passed the verifier's tolerances.

The legacy floor search and arena selector cast rays at distant
candidates before the window is ready. Two separate diagnostic launches
stopped at `TerrainQueries::requireReady`, one in `placedItemsFloor`
and one in `chooseRagdollArena`. Use full collision in standalone
Khorinis for those fixtures. Walking, arrow contact and the tavern
table passed. The private-table fixture found no suitable combination,
as in [stage 6](../2026-12-18-physics-streaming/stage-6.md). Its earlier
save restored 2,461 items twice. In a separate run, `placed-items npc-take`
removed one retired item and increased the recipient's count from zero
to one. Both cold reloads preserved that inventory and 2,460 remaining
objects with zero position difference. The theft test remains open.

With full collision, `item-wake` passed the ragdoll checkpoint (four
new bodies, no falls through the floor). The debris setup then failed
to break the crate. The log reported the missing destruction cache.
`meleeEligible` requires a fracture mesh. The remaining checkpoints
were not exercised in that run.

**Accounting.** 32 Windows launches, including 20 for timing and 12
for gameplay and diagnosis. No queue. Idle checks took 93 min 46 s
before the build and 94 min 3 s across the launches. Eight separate
Mac route-finding launches supplied no performance samples. A 500 m/s
Valley waypoint scout on the original code hit a camera terrain query
outside coverage on exit. The accepted 20 m/s paths and input passes
did not reproduce it. Both Mac and Windows passed the index contract.
Local captures, `runs.csv`, `medians.csv`, `compare.html`, `micro.log` and
the three save comparisons are in `.bench-out/regions12/`.

## Regional component streaming

**2026-12-25.** Reimport the installation with the matching converter and
select the native base with `scene.json` and `entities/` in each world.
Use the paired content with `JIVAT_STREAMING=1` and
`JIVAT_PHYSICS_STREAMING=1` for both runs. The measured build allowed a comparison
between the previous visual streaming path and the component queue.
[Current builds](../../../docs/world-streaming.md#how-it-works-now) use
the component queue for both regions whenever streaming is active.
The [object loader](../../../docs/world-streaming-vobs.md) keeps both
catalogues available to a single queue. A placement keeps its original
world key through translation, eviction and save/load. Existing rules
for selecting neighbouring sounds still apply.

On Mac the stock world contract verified 18,214 neighbouring Khorinis
objects and 7,093 Valley objects, both pass anchors and 17 cloth surfaces.
Use `JIVAT_CONTENT=""` for this comparison with the original archive.
The collision contract compared 10,746 rays and 6,127 queries.
The world data contract restored two sources with identical local names
and cell indices, activated independently, and loaded each clip from
its own catalogue. In a separate OpenAL loopback test, the control and
component stereo buffers for source 50 were byte-identical.
Bench runs use the simulation audio clock, so the frame samples do
not measure the live audio streaming path.

**Walking coverage.** The first Khorinis component run held 66 simulation
steps while static collision shapes were being prepared. The control
held none. The [terrain window](../../../Jivat/common/physics/terrainwindow.cpp)
now keeps the installed batch while the two outer placement cells
(8 m) load. Walking still requires full coverage of the 128 m interaction
radius by both terrain and placements. A request without an explicit
reserve needs all its placements. Teleport commits still require the
entire destination. On Mac all 60 moving crossings and the partial
door cell test passed. The moving collision contract checks coverage
on each accepted step.

**Windows measurements, 2026-12-26.** Ryzen and RTX 3080, Vulkan
800 × 600, four Jolt workers, automatic NPC tiers and sound disabled.
Verified the stock and pass indices against the new native base
(`2b7a2155a664`), 403 and 429 cells. Compare the same executable
(`F51B6FBEC3F6`, SHA-256 prefix) and the same warmed collision cache
with both regions active. Each row gives the median of three clean
runs per mode, standard → components. Each process runs the input
route and then the forced route. Frame intervals follow
[`perf_report.py`](../../../scripts/perf_report.py). Physics p99 below
uses only frames with a physics call. The game can submit additional
frames between simulation steps.

| Route | Frame p99, ms | Submitted FPS | Physics steps/s | Physics step p99, ms |
|---|---:|---:|---:|---:|
| Khorinis, input 61.9 m | 6.185 → 6.234 | 270.6 → 268.4 | 136.1 → 135.3 | 0.340 → 0.342 |
| Khorinis, forced 634.6 m | 7.509 → 7.461 | 262.0 → 259.6 | 136.8 → 137.1 | 0.691 → 0.688 |
| Valley, input 52.1 m | 4.320 → 4.323 | 382.5 → 378.6 | 189.1 → 187.7 | 0.180 → 0.179 |
| Valley, forced 602.8 m | 5.940 → 6.311 | 319.6 → 304.4 | 161.5 → 154.3 | 0.589 → 0.645 |

| Region | Peak working set, MiB | Sampled peak private bytes, MiB | Working set after return, MiB | Peak device usage on route, MiB |
|---|---:|---:|---:|---:|
| Khorinis | 1312.6 → 1313.4 | 2671.9 → 2669.0 | 1283.8 → 1283.0 | 1499.3 → 1499.3 |
| Valley | 1260.3 → 1278.3 | 2617.3 → 2633.8 | 1233.9 → 1241.0 | 1498.2 → 1498.2 |

All 12 accepted runs used two catalogues, one world load, zero world
changes, zero terrain holds, no missing nearby visuals and no GLB reads.
Each process exited within 2.53 s of bench completion. Component runs
prepared and released 346 models in Khorinis and 363 in the Valley,
with zero live at shutdown. They evicted 306 and 366 collision shapes.
The forced Valley route lost 4.7% of submitted FPS. Its median per-run
mean increased by 0.062 ms in `record_join`, 0.052 ms in
`landscape_update` and 0.014 ms in `physics`. These timings can overlap.
These results predate the change to component streaming by default.
The cost on the forced Valley route remains open.

Of 19 regional launches, two were diagnostic runs of the initial build.
Four more exceeded the background CPU limit and one built the Valley
collision cache. The first launch waited about three hours for 12
consecutive quiet samples. Queue time across the regional jobs was
18 min 55 s, included in the wait. Accepted samples had no competing
builds or games and background CPU peaked at 9.56% or less. Local logs,
`runs.csv`, `medians.csv`, and both series reports are in
`.bench-out/regions13/`. A denotes standard, B denotes components.
Accepted runs were KA2/3/5, KB3/4/5, VA3/4/6 and VB2/3/5.

## Shared ocean

A swimmer can leave the original Khorinis sea, cross the open water north
of the headland and continue into the pirate bay without operating the gate.
The map's stock ocean faces are at −701.885 and −2124.352 cm. The new
layout raises the entire addon by 1422.467 cm, keeping local coordinates,
X/Z tile addresses and the mainland fixed. The same transform applies to
portal arrivals. The earlier origin below describes the pre-ocean layout.

The stock regional route table supplies rectangular extensions in global
centimetres. WorldRegions converts them to the session frame once. They
meet the existing water two centimetres below its nominal surface to
avoid coplanar faces. WorldView draws water and a bed in sections up to
64 m wide. DynamicWorld keeps two static meshes across terrain window
changes. A swimmer therefore retains water and a floor 40 m below it even
when neither coast has resident terrain. The first sea crossing enters
the regional story with the OCEAN entry and no portal activation.

Limitations. The open water is finite. The game has no new sailing,
weather or quest content. The new elevation requires a new three-region
game. Version 2 saves retain the original vertical frame and portal, and
two-region saves keep their original scene transitions. Version 3 records
the ocean layout. Use the same regional content on reload.
If you pin `JIVAT_BASE`, reimport it before starting a new regional game.
The package sets `ENTERED_ADDONWORLD` in the generated `world_transitions.luau`
on first entry. Older pinned packages lack that assignment.

Windows acceptance, 2026-12-30. An initial crossing entered the addon
twice because a gap between offshore cells was treated as mainland.
Empty ocean cells now retain the active island story until a mainland
source is reached. The corrected build passed all six swimming targets
outbound and six in reverse, with one OCEAN transition per direction
and no scene change. Reloading the bay save in separate processes
allowed both the return swim and a landing by the pirate camp fire.
The portal and its fresh-process return passed independently. These
are functional checks, not frame-time measurements.

## Shared Jharkendar grid

The origin of ADDONWORLD is (2176, 0, 320) m in the Khorinis frame.
The stock catalogues contain 403 Khorinis, 429 Valley and 371 Jharkendar
chunks. At Z +5 cells, X +21 cells leaves 108 shared cells and X +34 leaves
zero. This counts sparse terrain too, since its collision still matters.
WorldRegions indexes the complete 64 m cells of both mainland maps,
including every cell touched by a fractional Valley offset. It only joins
the third grid when both portal routes exist and no occupied cell overlaps.
The same origin relative to the session frame supplies the landscape,
collision, water, placements, waypoints and scripts. There is no land route.

With the joined layout, the two level triggers request an in-world teleport.
The shared clock and distant population continue while the destination streams.
Story entry waits for arrival. The regional save records the layout and the
active and visited regions separately, with room state per source. Old saves
keep their original layout and the scene-switching path below. Disabling the
portal routes before starting a new game prevents joining the third grid.
Restoring a joined save requires matching content.

### Shared-grid validation

On Windows the temple plate used its required ring and fired the portal
script once. With the destination view held, the character remained out of
the simulation. A forced preparation failure returned the hero. A separate
process restored the #2862 Jharkendar slot and travelled back to Khorinis.
Fresh processes also loaded new slots from all three regions. The walking
route crossed the ore trail and mine twice in each direction.

One repeat return exposed a camera collision ray into evicted terrain.
The camera now checks coverage even on scripted resets. Starting from the
same save, seven consecutive crossings completed in one world. All eight
checks (load and each arrival) found one activation, 37 arrows and a single
Saturas with the destination dialogue owner. The population rose from 2267
to 2268 on the first return and stayed there. The scenario supplies the
ring, so it does not exercise obtaining it through the quest chain.

### Portal timing

Each Windows pair ran #2862 then the shared grid inside one exclusive
reservation at 800×600, with the same game data and three round trips per
process. Times run from triggering travel through a 50 ms script delay,
streaming readiness and the arrival check. Frame p99 includes the waits
between crossings. Physics p99 uses only frames with physics work. Memory
is the Windows peak working set and the median working set and private
bytes 0.7–1.8 s before exit. These short sessions cannot establish a leak
or resolve the 120-round Linux RSS investigation in #2843.

The first two pairs exceeded 10% background CPU during play. They are
diagnostic only. Each cell gives the #2862 value followed by the shared grid.

| Pair | Median crossing (s) | Frame p99 (ms) | Physics p99 (ms) | Peak (MiB) | End (MiB) | End private (MiB) |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | 3.81 → 1.38 | 16.52 → 12.40 | 0.176 → 0.129 | 1280 → 1268 | 1234 → 1235 | 2598 → 2720 |
| 2 | 3.93 → 1.46 | 16.71 → 13.19 | 0.176 → 0.131 | 1396 → 1436 | 1339 → 1386 | 2693 → 2849 |

## Jharkendar portal

Stage 3 uses the original temple triggers. The package associates each direction
with its destination and entry point in [regional routes](../../../Jivat/data/base_gothic/regional-routes.json).
Older route overrides inherit the stock list. An explicit empty list restores
the regular level transition. Other destinations, headless runs and benchmark
mode retain their existing handling.

Within 30 m of an enabled portal, the session starts reading the scene and
terrain catalogue for the destination frame, including the Valley when paired.
It releases a completed request beyond 45 m. Only entering the trigger starts
travel. The portal effect runs on the application clock while the loader parks
the old frame, binds the new scene and runs the normal entry scripts. The
arrival gate checks collision coverage, the view and a safe floor before
returning control. An in-memory checkpoint preserves the departure session
until arrival succeeds. Saving is blocked during this handoff because a
normal save does not contain the departure checkpoint.

### Limitations

Jharkendar retains its own coordinates. The parked frame is saved and inactive.
The two sides cannot see or simulate each other across the portal. Preparing
data and keeping a checkpoint temporarily cost memory. The effect can last
longer on a cold visit. The [bench pair](../../../scripts/bench/README.md#how-it-works-now)
targets travel behind the gate, save continuity and repeat visits. A full
chapter playthrough and the temple puzzle require separate coverage.

### Windows verification, 2026-12-28

The first startup rejected an older importer fingerprint. Resolving a fresh
base with the matching converter and checking both cooked maps and the pass
pair allowed all three game processes to finish successfully.

- Outbound travel reused prepared data. During the 500 ms view hold the hero
  had no body or spatial presence. The hero landed at `START_ADDON` with 40 HP.
- A new process loaded the save in Jharkendar, returned to `EXIT_ADDON` with
  both journal entries and 1,766 NPCs in the paired world, then revisited
  `START_ADDON`. The loader reused prepared data for both transitions.
- For recovery, replace `teleport gate view` with `teleport gate failure` and
  after the trigger wait 2,300 ms, open the gate and wait for streaming.
  `world-check NEWWORLD.ZEN`, `teleport check here` and
  `world-data story NEWWORLD.ZEN check` passed after checkpoint restoration.

The load probe recorded 5.00 s on the first visit, 2.88 s returning and
1.39 s on re-entry between `change_begin` and `change_end`. These single
functional samples exclude preparation, checkpoint creation and final
readiness. No video or frame pacing measurement was taken.

## Automatic regional streaming

**2026-12-27.** New Gothic II sessions in Khorinis and the Valley use the
[paired pass](#regional-stage-3) automatically with compatible terrain and
physics streaming. Select the content root containing `worlds/oretrail/`,
both cooked catalogues and their `pair.sha256`. Disabling either the catalogue or WCB keeps new sessions on one map. The current cook opens both
routes. Older road-only pairs retain the level change at the mine.

The [world loader](../../../Jivat/common/world/world.cpp) enables moving
physics on either starting map in a paired session. New games stay on one
map in headless mode, in the built-in benchmark, with a fixed terrain query
cell, with an NPC tier other than `auto` or `physics`, or with collision meshes,
landscape streaming or physics streaming disabled. Once the loader selects
the pass directory, a missing or invalid pair record or mismatched catalogues
cause a load error.

For a single-region control, select a separate content root with the stock
catalogues and no pass directory. Existing single-region saves stay separate
when the pair is installed. Regional saves require the matching pair.
Check a new game from either side with `world-check <ZEN> both` at the pass,
then [save in the other region and reload](#regional-stage-8) in a new
process. Check an existing single-region save with `world-check <ZEN> local`
at the same approach. The [stage 9](#regional-stage-9) limitations on
combat and the forced mine crossing still apply.

The two maps retain separate BSP trees and room guilds. The optional
`regional-rooms` save entry stores ownership on the neighbouring side.
Earlier paired slots rebuild that side from the game’s room assignments.
Map markers use the current story region and convert positions to its local
frame. Returning from a third world uses the destination's scoped start.

Swim queries in neighbouring cells also cast against translated water
collision. Flow data still comes from the starting map. Test the same lake
from each starting side before relying on equivalent current behavior.

## Measurement method

 [`load-probe.patch`](load-probe.patch) is not included in `main`. He writes the `[loadprobe]` line to the game log at each loading stage. In the line - stage time, time from the beginning of the session, process memory (`resident`, and on Mac `phys_footprint`, which includes Metal memory), GPU memory and texture (counters number, bytes in format and mipam, load time).

- **Memory GPU.** On Mac, it's `MTLDevice::currentAllocatedSize`. On Linux, this is the sum of the `vkAllocateMemory` allocator's live Tempest: allocator pages, not exact bytes of resources. Therefore, the absolute GPU numbers on two machines are not compared, only sets and worlds on the same machine are compared.
- **Stages.** `GameScript` (VM and `GOTHIC.DAT`), reading the world data (`vobs/waynet/bsp/rooms`), reading pieces of mesh, packaging the landscape for GPU and creating `WorldView`, static Jolt physics, fabric creation of vob's, `WayMatrix::buildIndex`, dialogues, player `initScripts` (`STARTUP_*`/`INIT_*`, NPC), a in the change of the world - preservation of the departing world and restoration of the visited.
- **Regimes.** Normal Mode: Landscape and physics are built in two streams in parallel, as in a game.  `JIVAT_LOADPROBE_SERIAL=1` mode builds them in turn to spread memory through stages.
- **Scripts.** [`loadprobe-idle.bench`](loadprobe-idle.bench): new game in the world of `WORLD=…` and 5 with standing. [`loadprobe-chain.bench`](loadprobe-chain.bench): Khorinis → Yarkendar → Valley → Khorinis regular change of the world.
- **Sets.** "The" original runs with `JIVAT_CONTENT=` and `JIVAT_TEXTURES=`. "The" remaster is a `working-8`: 30 of its materials (105 MB) and 394 textures of `hd-textures` (224 MB on disk).
- **Machines.** Mac — M1 Pro, Metal, `BENCH_HOST=local`. Ryzen — 3950X and RTX 3080, Vulkan, `BENCH_HOST=ryzen RYZEN_BENCH_CLASS=quiet`.  `RelWithDebInfo` build, 800×600 window, single-print base.
- **Repeats.** One round at a time, after the heat. The first run after assembly on Mac is called "cold" and shown separately. The probe's raw lines and summary CSV lie in [`measurements/`](measurements/).

## Measurements

### Part-time loading, warm start, MS

New game, normal (parallel) mode. Landscape view packaging and physics are two streams in parallel, " so the total is less "than" the sum of the columns `initScripts`. The column "view of the landscape" includes loading the textures of the landscape, the column "vob's" - the creation of objects and the finalization of movable objects.

**Mac.**

| Peace, set | VM | world-wide | sack-piece | packaging | landscape | physics | fabric | vob'you | pathologic | dialogue, player | starter | **total** |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Khorinis, original | 190 | 366 | 661 | 202 | 718 | 344 | 115 | 2 232 | 1 040 | 406 | 3 318 | **9,1** |
| Khorinis, remaster | 196 | 574 | 672 | 158 | 1 895 | 275 | 114 | 2 562 | 710 | 329 | 3 191 | **10,3** |
| The Valley, the original | 253 | 94 | 248 | 28 | 459 | 61 | 0 | 1 688 | 137 | 378 | 2 259 | **5,5** |
| Valley, remaster | 486 | 76 | 210 | 28 | 584 | 62 | 0 | 2 484 | 141 | 349 | 2 248 | **6,6** |
| Yarkendar, original | 126 | 146 | 540 | 154 | 508 | 295 | 0 | 1 768 | 116 | 340 | 1 734 | **5,3** |
| Yarkendar, remaster | 192 | 194 | 443 | 110 | 725 | 241 | 0 | 2 132 | 148 | 367 | 1 844 | **6,1** |

**Ryzen.**

| Peace, set | VM | world-wide | sack-piece | packaging | landscape | physics | fabric | vob'you | pathologic | dialogue, player | starter | **total** |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Khorinis, original | 106 | 299 | 508 | 222 | 272 | 324 | 33 | 700 | 796 | 210 | 1 878 | **4,9** |
| Khorinis, remaster | 115 | 302 | 537 | 222 | 297 | 335 | 35 | 722 | 794 | 207 | 1 896 | **5,0** |
| The Valley, the original | 110 | 90 | 165 | 41 | 150 | 75 | 0 | 396 | 136 | 212 | 1 095 | **2,4** |
| Valley, remaster | 111 | 80 | 110 | 40 | 92 | 76 | 0 | 366 | 135 | 211 | 1 038 | **2,1** |
| Yarkendar, original | 110 | 146 | 439 | 150 | 263 | 282 | 0 | 453 | 116 | 210 | 851 | **2,6** |
| Yarkendar, remaster | 106 | 132 | 376 | 145 | 192 | 280 | 0 | 437 | 116 | 209 | 779 | **2,5** |

- **Khorinis loads ~9–10 with Mac and ~5 with Ryzen.** Valley and Yarkendar - 5–6,5 with Mac and 2,1–2,6 with Ryzen.  Mac adds 0,6–1,2 (with texture,) Ryzen adds nothing noticeable.
- **Pieces of Mush, Packaging and Physics** are occupied by Mac 1,2–1,4 s, by Ryzen ~1 s The rest is divided (Mac, Khorinis figures):
  - creation of vob's: 2,1–2,5 s  2331 subject, 996 interactive objects, static mesh, light, sound and fabric;
  - starting scripts: 2,5–3,3 s This is the 1053 NPC insert with their models and textures;
  - textures: 0,9–2,5 with totality at all stages;
  - `WayMatrix::buildIndex`: 0,7–1,0 s Time goes down for each ~3000 point (`adjustWaypoints`) and can be counted once in the database.
- **Cold start** — first launch after assembly, Mac, original, Khorinis: **17,1 with**, of which 7,8 s - landscape view creation. It never happened again. Most likely, this is a compilation of Metal pipelines with an empty cache **(guess, profile not taken)**.

### Partial memory

Mode in turn (`SERIAL`): process memory and GPU increase at each stage, MB. Footprint  Mac includes both CPU and GPU because the memory is shared. Before the world loads, the process already takes ~130 MB footprint, VM scripts add ~78 MB.

**Mac**, growth stage, MB (footprint / Metal):

| Peace, set | world-wide | sack-piece | packaging | landscape | physics | vob'you | slug-free | starter (NPC) | **ending** | **peak** |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Khorinis, original | +79 | +102 | +72 | +102 / +99 | +28 | +178 / +33 | -244 | +152 / +24 | **712 / 225** | 776 |
| Khorinis, remaster | +76 | +133 | +73 | +203 / +201 | +28 | +190 / +59 | -231 | +229 / +105 | **946 / 437** | 946 |
| Valley, remaster | +7 | +54 | +4 | +79 / +72 | +6 | +102 / +37 | -66 | +191 / +71 | **619 / 252** | 619 |
| Yarkendar, remaster | +19 | +84 | +45 | +161 / +150 | +28 | +107 / +48 | 0 | +154 / +69 | **840 / 337** | 840 |

**Ryzen**, growth stage, MB (footprint / Vulkan):

| Peace, set | world-wide | sack-piece | packaging | landscape | physics | vob'you | slug-free | starter (NPC) | **ending** | **peak** |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Khorinis, original | +45 | +31 | +51 | +67 / +128 | +28 | +111 / +0 | 0 | +69 / +128 | **982 / 788** | 982 |
| Khorinis, remaster | +45 | +48 | +42 | +58 / +128 | +23 | +121 / +128 | 0 | +78 / +128 | **970 / 916** | 970 |
| Valley, remaster | +9 | +10 | +2 | +24 / +0 | +8 | +70 / +0 | 0 | +100 / +128 | **820 / 660** | 820 |
| Yarkendar, remaster | +16 | +38 | +37 | +43 / +0 | +35 | +44 / +128 | 0 | +66 / +0 | **876 / 660** | 876 |

On Ryzen, the numbers are rougher. The allocator Vulkan takes memory pages over 128 MB, so the GPU column is stepwise. RSS  Linux does not drop when the whole block is released: glibc holds the released block. The memory separation is therefore taken with Mac, and Ryzen confirms the order of values.

- **A complete disturbance of the world in memory is temporary.** It is read in its entirety, then it is built from a GPU package and collision, and at the end of `World::World` is released: in Khorinis −230…−245 MB. The loading peak is therefore higher than the desired. When streaming pieces of this stage will not be.
- **Landscape on GPU in Khorinis:** 36 MB of slugs (747 200 vertices, 2,24 million indices) and 60 MB of textures in the original or 160 MB in the working set.
- **Static collision Jolt cheap:** +28 MB in Khorinis, 0,25–0,36 s
- **NPC.** Starter scripts add +150 MB in the original and +230 MB in the workset. Differences - textures NPC: 13 MB vs. 94 MB.

### Original and working set of remaster

New game, normal mode. Textures – Everything that the texture cache uploaded per session.

**Mac.**

| Peace | setup | texture | textures, MB | loading of textures, with | footprint finally, MB | GPU finally, MB | total loading, with |
|---|---|---:|---:|---:|---:|---:|---:|
| Khorinis | original | 925 | 92 | 0,9 | 687 | 225 | 9,1 |
| Khorinis | master-master | 986 | 302 | 2,5 | 890 | 437 | 10,3 |
| valley | original | 748 | 68 | 0,8 | 521 | 162 | 5,5 |
| valley | master-master | 754 | 157 | 1,3 | 629 | 252 | 6,6 |
| jorkendar | original | 692 | 96 | 0,7 | 748 | 216 | 5,3 |
| jorkendar | master-master | 715 | 224 | 1,3 | 896 | 337 | 6,1 |

**Ryzen.**

| Peace | setup | texture | textures, MB | loading of textures, with | footprint finally, MB | GPU finally, MB | total loading, with |
|---|---|---:|---:|---:|---:|---:|---:|
| Khorinis | original | 925 | 92 | 0,1 | 1 016 | 660 | 4,9 |
| Khorinis | master-master | 986 | 302 | 0,2 | 1 049 | 916 | 5,0 |
| valley | original | 748 | 68 | 0,2 | 823 | 660 | 2,4 |
| valley | master-master | 754 | 157 | 0,2 | 830 | 788 | 2,1 |
| jorkendar | original | 692 | 96 | 0,2 | 905 | 660 | 2,6 |
| jorkendar | master-master | 715 | 224 | 0,2 | 906 | 788 | 2,5 |

- The working set covers mainly the city of Khorinis and 394 textures `hd-textures`. But he already triples the memory of the textures of Khorinis and doubles it in the Valley and Yarkendar.
- Texture loading time on Mac increases from 0,7–0,9 to 1,3–2,5 s On Ryzen, textures for any set are loaded for 0,1–0,2 s, and the load time from the set does not change.
- If the remaster goes worldwide with the same density of textures, their volume will become the main memory item. Then streaming textures (visibility in pieces plus distance mipas) will be needed even without the merger of worlds.

### Three worlds in a row in one session

Working set, `loadprobe-chain`: Khorinis → Yarkendar → Valley → Khorinis again with a regular shift of the world. "Download" - from shift request to the end `initScripts`.

**Mac.**

| Step | world | loading, with | preservation of the departed, MS | recovery, MS | starter scripts, MS | new textures, MB | footprint, MB | GPU, MB | NPC |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | Khorinis | 9,7 | 0 | 0 | 3 426 | 302 | 943 | 437 | 1053 |
| 2 | jorkendar | 6,4 | 671 | 0 | 1 308 | 67 | 1 337 | 541 | 512 |
| 3 | valley | 5,0 | 300 | 0 | 1 561 | 37 | 1 408 | 566 | 714 |
| 4 | Khorinis | 6,6 | 195 | 537 | 857 | 0 | 1 598 | 597 | 1047 |

**Ryzen.**

| Step | world | loading, with | preservation of the departed, MS | recovery, MS | starter scripts, MS | new textures, MB | footprint, MB | GPU, MB | NPC |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | Khorinis | 5,0 | 0 | 0 | 1 923 | 302 | 1 013 | 916 | 1053 |
| 2 | jorkendar | 2,0 | 221 | 0 | 538 | 67 | 1 233 | 1 044 | 512 |
| 3 | valley | 1,4 | 98 | 0 | 756 | 37 | 1 154 | 1 044 | 714 |
| 4 | Khorinis | 3,6 | 108 | 572 | 649 | 0 | 1 351 | 1 044 | 1047 |

- **Cash texture is never released.** After the three worlds, all three are in memory: +302, +67, +37 MB. The game already seems to live in a common world.
- **The Abandoned World is Keeping a Serialized Block** in memory: Khorinis 9,75 MB, Yarkendar and Valley by ~4,6–4,7 MB. Khorinis' block record takes 0,67 s, freeing the world 0,2 s. Return to Khorinis: Restoration of 0,54 s, repeat `initScripts` without `STARTUP` 0,86 s
- **Footprint after the circle, 1,6 GB on Mac and 1,35 GB on Ryzen.** The change of the world to Ryzen takes 1,4–3,6 s, to Mac — 5–6,6 s. Memory growth is a consequence of the cache of textures and the fact that the allocator holds the released (the same phenomenon as in the case of the [growth-report RSS](../2026-10-19-rss-growth/README.md)).

### What does it mean for "all loaded at once"

If you just glue the three worlds together and load them whole, you get the sum of the stages ~21–23 with Mac (workset, warm start) and ~9–10 with on the first stage Ryzen. Footprint  Mac – around 2 GB, peak higher due to temporary wholemesh. On machines with 16 GB, this fits, but the load is twice as long as the current one, and each next quarter the remaster adds memory. So the plan starts with streaming.

## What's stopping me from merging worlds

Detailed analysis with references to lines - in [`blockers.md`](blockers.md). Dimensions and intersections count [`tools/`](tools/) scripts by world base: `ext2.py` writes triangles by pieces in [`measurements/*_tric.json`](measurements/), `overlap.py` looks for shifts without intersections.

**Coordinators.**

| Peace | piece | triangle | X, m (p1.p99) | Z, m (p1.p99) | point-of-way |
|---|---:|---:|---|---|---:|
| NEWWORLD | 403 | 473 502 | −135..868 | −361..435 | 2959 |
| OLDWORLD | 429 | 87 963 | −619..588 | −415..402 | 1408 |
| ADDONWORLD | 371 | 331 888 | −462..355 | −297..358 | 1510 |

- **Passage.** The original estimate rounded the Valley translation to (+4, −14) whole tiles and found 57 common cells. See [regional stage 1](#regional-stage-1) for the actual grid and the limits of this estimate.
- **Abandoned mine** — second-entry. Its points give a shift, which on 250 m over Z diverges with the shift of the pass: there is a teleport or ~250 m of tunnel.
- **jorkendar.** Shifting the portal (+779, +48, +315) m gives 51 the intersection of dense pieces, so you can not put it. Without intersections, the Yarkendar stands at +1344 m by X (on dense chunks) or at +2176 m (on all) when the Z shift to +5 chunks. Portal on the plot of the magical, geometric connection is not needed.
- **Dimension of the common world** —  X −0,8…+3,3  Z −1,5…+1,35 km. The accuracy of float does not interfere: at 3 km, the step of float32 in centimeters ~0,03 cm  Jolt ~0,24 mm, and the render is already counting relative to the camera.
- **Names** hardly conflict.  waypoint's are only `TOT` and `START`. The triggers, the muvers, the interactive objects and the BSP sectors have no matches.

**Blockers and evaluation.** Assessments – in man-days for an engineer who knows the code. Phase " C – One World Streaming, 1 Step. Phase "M:" The merging of worlds.

| Blocker | Where in the code | What to change | Phase | Evaluation |
|---|---|---|---|---|
| The world lives as one solid mesh: the pieces stick together when reading | `worldbase.cpp:13-76`, `worldchunks.cpp:614`, `world.cpp:116-189` | Pieces as a unit in a random: table of pieces, residentity manager | S | M, 5–8 |
| GPU-landscape – one `PackedMesh` with common SSBO meshlets and BVH | `graphics/mesh/landscape.cpp:11-38`, `worldview.cpp:12-16` | Package per piece, two-level BVH or list reassembly; frame-up | S | L, 8–12 |
| Static collision is one `landscape` body with global triangle numbering | `physics/dynamicworld.cpp:749-805`, `physicvbo.cpp:430-462` | Body on a piece, material and sector by pair (body, triangle), water and fabric by pieces | S | L, 8–12 |
| Vob'everything is created, with light, sound, particles and messes | `worldobjects.cpp`, `world.cpp:177-178` | Logic is resident, visuals and light streamed in a piece; objects and movable objects in the unloaded piece sleep | S | L, 8–12 |
| Faraway NPC walk full `MoveAlgo` radiantly Jolt | `worldobjects.cpp:256-325`, `movealgo.cpp:1093,1579-1594` | Out-of-zone "level:"jumping routinely without physics like `resetPositionToTA`, landing on the floor when loading a piece | S | L, 8–12 |
| Cash texture without displacement | `resources.cpp:728-746` | Counter links by pieces, LRU with a budget; then-mips by distance | S | M, 4–6 |
| Network of tracks corrects altitudes with rays in living physics | `waymatrix.cpp:33-60,194-196` | Calculate the heights of points in the database when converting | S | S, 1–2 |
| Worlds overlap, common center | database | Transformation to region in manifest | M | S, 1–2 |
| Seam at the pass: backs of mountains, 15 m difference | chunks of NW `-1..1_-8..-7` and OW | Cut backs, sew geometry (visual work, with consent) | M | M–L, 5–15 |
| The bootloader knows one world | `resources.cpp:375`, `worldbase.cpp` | Composite: three bases, transforms, materials fusion, id triangle spaces, vob trees by region | M | M, 5–8 |
| Singles of the world: sky, fog, far plane, music, BSP and rooms, `TOT`/`START` | `world.h:236-286`, `world.cpp:612-680,1484-1489`, `sky.cpp:48` | Region as an entity, choice by position | M | M, 4–6 |
| "Entering the world" in scripts: `STARTUP_*`, `INIT_*`, `B_ENTER_*`, `CurrentLevel`, `B_NPC_IsAliveCheck`, chapters | `gamesession.cpp:404-462,530-552` | Emulation of the entrance at the border of the region: `STARTUP` lazy at the first entrance, `INIT` at each;  `oCTriggerChangeLevel` transitions as regional events | M | L, 8–12 |
| Characters-doubles and direct checks NPC "alien" world | `GOTHIC.DAT` (`DIEGOOW`/`DIEGONW`, `*_NW`, `*_IS_ALIVE`), `gamescript.cpp:1562-1580` | Inventory; hide duplicates of the "not your" region by head or patch checks | M | M–L, 5–10 + chapter-run |
| Conservation: One name of the world, blocks of other worlds, local coordinates | `gamesession.cpp:125-246`, `worldstatestorage.cpp`, `worldobjects.cpp:75-160`, `serialize.h:35` | Keys by region, objects in the coordinates of the region with transformation; older saves (55 version) are read by the same functions | M | M–L, 6–10 |
| Our systems are called world | `ai_bridge` (`aibridge.cpp:2089`, `storytriggers.cpp:152`), server (`bounty.py:68`, `knowledge.py`, `places.py`, `lore.py`, `triggers.py`, `occasions.py`), `voblayer.cpp:252` | The field "region" in the protocol and data; contents in region coordinates | M | S–M, 3–5 |
| Forever | `physics/navmesh.cpp` | It's tiled; assembly and cache in the region, while only the test bench | M | S–M, 2–4 |
| The Irdorate remains separate | `gamesession.cpp:373-462` | The old way of changing the world next to a composite | M | S, 1–2 |

## Streaming scheme

### What's streaming and what's left

Proposed rule: **logic is resident, the show streams.** It can be entered without touching saves, scripts and protocol.

| It's always in your mind | Streaming through pieces |
|---|---|
| World data: tree vobF's, the network of paths BSP and rooms (all Khorinis ~20 MB in JSON) | Landscape Package on GPU (Mashlets and BVH piece) |
| Logical vob's: triggers, moovers, state of interactive objects and chests | Static collision of the piece (body Jolt) |
| Objects and NPC as objects of logic: inventory, routine, perception, plot |  vob visuals: static mixes, light, particles, sounds, fabric |
| VM, quests, relationships | Models, animation and physics of NPC and objects |
| Heights of the track network points (from the base) | Textures with counting references by pieces |

### Rings around the hero

- **Near Ring: 3×3 or 5×5 pieces**, radius ~100–160 m. Everything is loaded full: collision, visuals, NPC with full simulation. The running hero (of the order of 4–5 m/s, score) crosses the piece behind the ~13–16 with the. The middle piece of Khorinis is worth it ~25 ms loading work (10,3 with / 403). A dense piece of city is larger, by eye ×5–10, that is, 0,1–0,25 from background work. I'm running out of stock. Bottlenecks – what to do in the main stream: adding Jolt bodies, registering visuals, unloading on the main stream GPU. Need a budget for the staff, for example ≤2 ms and queue.
- **The far ring - to the far plane 1 km** (`Camera::zFar` = 100 000 cm). Now the engine draws up to 1 km full bag, and LOD does not. The Gothic fog hides the far, so for one Khorinis HLOD is not needed: it is enough to hold a full landscape mesh (36 MB) and unload only objects. HLOD need when the frame will be neighboring regions: Valley from the pass, distant views.
- **HLOD.** Prepared by base conversion (`content-convert`) tiles 4×4 piece (256 m): simplified earth, merged large static mesh, one satin texture. Tile replaces the near pieces in distance with hysteresis.
- **Textures.** First counting links by chunks and crowding out by LRU with a budget. Then the meeps by distance: keep the tail of the meeps always, the upper levels - only for the near ring. For a complete remaster, it is a must.

### NPC off-load

Now the engine is ticking every frame NPC world. Closer 30 I'm working `AiNormal`before 60 m- `AiFar`further — `AiFar2`. But they all go through `MoveAlgo` with rays Jolt. The abandoned world is frozen, and when returned, `resetPositionToTA` teleports everyone to their routine. Proposed levels:

1. **Complete** — near ring, as it is now.
2. **Without physics** — NPC loose-block. Logic, routine and perception work. Motion is a jump to the point of order when it changes: the same as `resetPositionToTA`, only one at a time NPC. Position held at the heights of the network of paths from the base. No animations and no model.
3. **Landing** — when the piece is loaded, NPC is placed on the floor by collision, as `fixNpcPosition`.

At the level of "no physics" fights are not simulated; in the original, the abandoned world is worth it. If later events are needed in the distance (a wolf raid on a farm), they can be solved abstractly, throwing. This is a separate solution, 7 question below.

### Where to find a new geometry of joints

Down below is the main detail of the world. We do not change it without the user’s consent, decisions are made in questions.

- **Khorinis Pass, the Valley:** the back of the mountains on 57 pieces on both sides and the elevation difference of ~15 m at the gate.
- **Abandoned mine:** second entrance to the Valley at 250 m diverges from the pass. Need a tunnel or teleport inside the mine.
- **jorkendar:** no geometrical connection. The Adanos portal remains a teleporter within the shared world, without a download screen.
- **irdorat:** it is a separate world, the ship is operating as it is now.

### Order of steps

** 1 Step – streaming one `NEWWORLD` piece by piece, without merging worlds** (~40–60 days). The saves, scripts and protocols are not changed.

1. The heights of the track network points in the database (S). Remove 0,7–1,0 from download and the dependence of the track network on the loaded physics.
2. Pieces as a unit in the runtime and residentity manager with debugging overlay and flyby test bench (M). The test bench runs the route through the city, harbor and forest and measures the p99 frame delays and loading.
3. Landscape on GPU by chunks (L).
4.  Jolt collision over pieces; objects and movable objects of the unloaded piece sleep (L).
5.  vob's visuals are chunked, logic remains (L).
6. NPC without physics outside the near ring and landing at loading (L).
7. Textures on budgeted chunks (M), then mips on distance.

Ready when:
- Khorinis starts by loading only the near ring synchronously;
- footprint  Mac is well below current ~950 MB;
- flyby of the test bench without NPC failures and without visible objects near;
- regression e2e green;
- old preservations loaded.

The download target is ≤4 s on Mac vs. ~10 from now. This figure is not yet: it must be confirmed by measuring after points 2–5.

** 2 Step: Region as Essence and Valley near Khorinis** (~30–45 days plus 5–15 for crosslinking):
- transformer;
- sky, fog and music across the region;
- squirrel-in-the-region "entry" at the border;
- double-record;
- maintaining the keys of the regions;
- crosslinking of the pass - visual work Claude on the pipeline of the remaster, after the user's response.

** 3 Step: Yarkendar and Portal as a Teleporter within the World** (~5–15 days). Plus run 1–6 chapters on save.

** 4 — HLOD of the far ring** (~10–15 days). It is necessary when from one region it becomes visible to another.

## Role of the role SDF

SDF we do not consider it as a substitute for a landscape meddling, it has already been rejected. Where SDF gives something:

- **Generation HLOD.** The 4×4 piece tile is voxelized in the distance field, a waterproof simplified surface (dual contouring) is removed from it, which is sewn together with neighbors without cracks. It's an offline converter step on Ryzen. The game is a regular mesh, there is no random price.
- **Lighting by bit.** Rough field of distances per piece (64 m for example 64³ × 8 bit = 256 The CB) gives soft shadows of the sky and AO distance.  RT rays on M1 Pro are off and the field is a cheap replacement. Streaming with a piece. This study and a separate task, it does not apply to seamlessness.
- **Destruction.** Local field is needed only where the ground is damaged: a funnel from a fireball rebuilds the mesh of one piece. Pieces as a unit in the 1 step are exactly the boundary that is needed for this.

## Questions to the user

**User responses from 2026-10-30** — in [document](../../../docs/world-streaming.md#user-decisions). In short: we re-stitch the pass; shaft - tunnel ~250 m (user clarification, replaced the "hidden teleport"); Yarkendar separately, ≥1,3 km east, portal without loading screen; each character is one, the world takes merge into a (persona user clarification, replaced "by double only in its region"); first streaming Khorinis; the long-distance panoramas remain, but are optimized, so HLOD moved 1 (User specification, replaced by fog "and fog 1 mile"); NPC in the distance, they continue to live according to the same logic in a (simplified world the user's clarification, "replaced by jumping over the schedule").

1. **Passage.** The valley rises south of Khorinis without intersections of dense geometry, but at the junction the backs of the mountains on both sides will overlap, and the heights will diverge to ~15 m. Sewing the pass again, preserving its appearance (gates, trails, rocks), or leaving a short dark passage at the gate that hides the joint?
2. **Abandoned mine.** This is the second entrance to the Valley, and it's 250 m away from the pass. Tunnel or teleport inside a mine?
3. **jorkendar.** We set it separately, ≥1,3 km to the east, and the Adanos portal is left with a teleport without a download screen. It fits?
4. **Duals of characters by chapter** (Diego, Horn, magicians and pirates `*_NW`). Keep vanilla logic and show the take only in "his" region, or rewrite the checks so that the character is one?
5. **Procedure.** Start with Khorinis streaming as in the task, or first a quick prototype of the "three worlds loaded at once" to feel seamless beforehand? The price of the prototype is the download of ~21–23 with Mac.
6. **Distant species.** Leave Gothic fog and 1 km of visibility (HLOD will be needed later) or want to see the Valley from the pass and distant panoramas (HLOD earlier)?
7. **NPC far away.** It is arranged that outside the near ring NPC "jump" according to the routine, as in the original when returning to the world, and not go with their feet?

The permanent probe is now in `main`: `JIVAT_LOADPROBE=1`, launch - `scripts/loadprobe.sh`, CSV — `scripts/loadprobe_summary.py` (see below. [how it works now](../../../docs/world-streaming.md#how-it-works-now)).
