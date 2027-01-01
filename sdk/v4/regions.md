# Preparing a regional world

## How it works now

Place `regions.json` beside the source world directories. The native SDK reads a list of regional frames and links. Region names do not need an archive extension or a corresponding Gothic world. The preparation tool validates and cooks this graph.

For standalone runtime discovery, stage the successful output alongside the source data in a separate package copy under `content/worlds/`. Each region needs its `world.json` and matching `chunks.wci` in the same folder. The entry world must belong to the graph. Multi-region sessions require prepared terrain, moving physics and compatible NPC simulation. Stage the collision pages (`collision.wcp`) from the same cook for every region. Missing peer catalogues fail startup.

Client and server translate peer collision into the entry frame and read blocks around players on demand. A continuous floor allows walking across a cell boundary and back without replacing the world, session or Luau VM. A seam link does not build a bridge or restrict movement. Region lookup uses the horizontal cell at each position. The built-in `-benchmark` mode requires a complete landscape and rejects multi-region games. Use the streaming scenario below for a graphical check. A graphical client requires the matching prepared landscape catalogues, cloth bundles and cell files. It translates the camera and hero into each region for tile selection. A headless server skips the visual catalogues. Gameplay objects and the sky preset still belong to the entry scene. Portal activation is separate from physical traversal.

### Three-region example

Each directory below contains a standard [chunk manifest](../../Jivat/common/worldchunkmanifest.h), `unreferenced.bin` and the referenced GLBs. In this example each region has cells (0,0) and (1,0). The [converter self-test](../../scripts/convert/convert.cpp) creates the meshes from triangles without game files.

```json
{
  "version": 1,
  "regions": [
    {"id": "demo:bay",   "world": "bay",   "origin": [-12800, 0, 0]},
    {"id": "demo:ridge", "world": "ridge", "origin": [0, 0, 0]},
    {"id": "demo:isle",  "world": "isle",  "origin": [64000, 0, 0]}
  ],
  "links": [
    {"id": "demo:road", "kind": "seam",
     "from": {"region": "demo:bay", "position": [12799, 0, 0]},
     "to": {"region": "demo:ridge", "position": [0, 0, 0]}},
    {"id": "demo:gate", "kind": "portal",
     "from": {"region": "demo:ridge", "position": [100, 0, 0]},
     "to": {"region": "demo:isle", "position": [100, 0, 0]}}
  ]
}
```

### Authoring rules

- Supply all shown fields. Version 1 accepts no additional fields or duplicate keys. Supply at least one region. An isolated map may have an empty link list.
- Region and link IDs must be unique and match `[a-z][a-z0-9_]*:[a-z][a-z0-9_]*`. Keep the same region ID when renaming a folder. A cell address combines region ID with local X and Z indices. An entity retains its own durable placement ID across cell moves. The graph never allocates entity IDs.
- The `world` directory name uses ASCII letters, digits, underscores or hyphens. Names must be unique ignoring ASCII case.
- Use signed 32-bit integer centimetres in X,Y,Z order. Add the origin to obtain a global position and subtract it to return. Both results must fit. Horizontal origins are multiples of 6400 cm. Cell indices round down. At global X = −1 cm the bay occupies cell −1. At X = 0 the ridge starts in cell 0. No two catalogues may occupy the same global XZ cell, even at different heights.
- Both link ends name distinct regions and positions in existing local cells. A seam joins adjacent centimetres at equal height across an X or Z boundary. A portal connects separate cells without requiring adjacent ground. Endpoints describe geometry only. Access, direction of travel and story effects belong to the game.

### Preparation and checks

```sh
content-convert --self-test
content-convert cook-regions game/worlds --out cache/worlds
content-convert cook-regions game/worlds --content mod/worlds --out cache/worlds
```

Use a separate output directory outside both inputs. Run only one writer per output directory. A mod may replace the whole graph with `mod/worlds/regions.json` and individual files such as `mod/worlds/bay/chunks/0_0.glb`. The base supplies the cell manifests and unreferenced data. Replacing either through this overlay is unsupported.

Preparation validates the graph against actual cells, cooks geometry and collision, and verifies each region. It rechecks all inputs and writes only changed files, including affected indexes and collision bundles. On success use the regions listed in the published `cache/worlds/regions.json`. A removed region can leave unused cache files. On failure discard the run and fix the reported input before using the cache. Individual writes can precede a later failure.

### Check a crossing

Run `gothic-world-npccells-contract --write-regions <new-directory>` to export the prepared three-region test game. The destination must be new. The contract walks across the seam and back locally, on a server and with the host and guest input bindings used by the cooperative session. It reconnects the guest while the host is across the boundary. This checks session behavior without a network transport.

For the [graphical round trip](../../scripts/bench/sdk-region-seam.bench), use a bench-enabled client. Set `JIVAT_BENCH` to the absolute path of the scenario and `JIVAT_BENCH_OUT` to an empty output directory. Launch `Gothic2Notr --game <new-directory> --engine-core <engine-core-directory> -nomenu -nointro -devmode`. The usual Gothic game data is unnecessary.

After one initial placement, the scenario uses forward input in each direction. In `metrics.csv`, Z must cross 19200 cm upwards in `crossing` and downwards in `returning`. Y must stay within 10 cm of zero on this route. Inspect the three captures for missing terrain on either side of the seam. The third region is separated by a gap.

### Crossing events

On each accepted simulation step the session checks the position of the local hero or each connected participant. A change emits `modkit:region_exit` followed immediately by `modkit:region_enter` for that actor. Both carry `prev_region`, `next_region` and `entity`. Use the graph IDs for a standalone package. Joined Gothic regions use story world names such as `OLDWORLD.ZEN`. Anonymous server controllers have no participant events.

The first position in a graph establishes a baseline. A reconnect starts from the body's current position. Missing graph cells keep the previous region. Warming and retiring pages emit nothing. Crossing back and forth gives real transitions in both directions. Use a saved guard for effects that must happen once.

```luau
events.on("modkit:region_enter", function(ev)
  if ev.next_region ~= "demo:ridge" then return end
  local c = query.participant()
  local actor = if c then c.actor else query.hero_id()
  world.transaction(function(tx)
    if c then tx:set_scoped("player", "visited_ridge", true) end
    tx:once("discover_ridge", function() tx:add_xp(actor, 20) end)
  end)
end)
```

The example marks each participant's visit and awards the discovery to one character per save. Use the [participant context](api.md#query) for server identity. Crossings have no request to reply to. Joining a region does not call world startup for each participant. Single-player Gothic keeps its existing story hooks and shared journal.

### Limitations

Version 1 accepts only draw level 0 meshes. It derives collision from these meshes and rejects separate collision meshes and additional draw levels. It checks cell ownership and endpoint coverage. It does not test walkable floor or navigation. Existing single-world preparation and the stock regional pair keep their original inputs and fractional offsets.

## Plan and log

[S7](https://github.com/kaifaty/GothicAI/issues/3230) extends the [Meadow contract](../../Jivat/tests/world_npccells_contract.cpp) with simultaneous opposite crossings, reconnection and one-time rewards.

[S1](https://github.com/kaifaty/GothicAI/issues/3224) adds the [shared frame and layout reader](../../Jivat/common/worldregionlayout.h) and [regional preparation](../../Jivat/tools/prepare/worldcook.cpp).
