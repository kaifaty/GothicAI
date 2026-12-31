# Preparing a regional world

## How it works now

Place `regions.json` beside the source world directories. The native SDK reads a list of regional frames and links. Region names do not need an archive extension or a corresponding Gothic world. The preparation tool validates and cooks this graph.

For standalone runtime discovery, stage the successful output alongside the source data in a separate package copy under `content/worlds/`. Each region needs its `world.json` and matching `chunks.wci` in the same folder. The entry world must belong to the graph. Multi-region sessions require prepared terrain, moving physics and compatible NPC simulation. Stage the collision pages (`collision.wcp`) from the same cook for every region. Missing peer catalogues fail startup.

Client and server translate peer collision into the entry frame and read blocks around players on demand. A continuous floor allows walking across a cell boundary and back without replacing the world, session or Luau VM. A seam link does not build a bridge or restrict movement. Region lookup uses the horizontal cell at each position. The entry scene still owns rendering and gameplay objects. Portal activation is separate from physical traversal.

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

### Limitations

Version 1 accepts only draw level 0 meshes. It derives collision from these meshes and rejects separate collision meshes and additional draw levels. It checks cell ownership and endpoint coverage. It does not test walkable floor or navigation. Existing single-world preparation and the stock regional pair keep their original inputs and fractional offsets.

## Plan and log

[S1](https://github.com/kaifaty/GothicAI/issues/3224) adds the [shared frame and layout reader](../../Jivat/common/worldregionlayout.h) and [regional preparation](../../Jivat/tools/prepare/worldcook.cpp).
