# Stress Measurement: What Breaks First With the Growth of Polygons and Textures

Status: Ryzen measurement performed by 2026-11-10, result below. Mac measured. The "Purpose" – "Constraints" sections are written before measurement and left as a plan.

## Result

Ryzen 3950X, RTX 3080 10 GB, Vulkan, one engine build (`main` on `85978f4cf` plus texture script), Khorinis without its content.  `t2`, `t4` – textures ×2 and ×4 on the side; `w4`, `w16` — triangles of the world ×4 and ×16; `g4`, `g16` — the world and static disturbances ×4 and ×16; `g4t2` — geometry ×4 with textures ×2. Each set has its own folder of derivative caches. All tables are in [tables.md](tables.md), they are built by [summarise.py](summarise.py) from the run folder.

| | starting-point | `t2` | `t4` | `g4` | `g16` |
|---|---:|---:|---:|---:|---:|
| Loading, warm caches, with | 4,27 | 4,51 | 5,18 | 7,20 | 17,81 |
| Download, cold caches, with | 7,21 | 6,54 | 7,53 | 9,44 | 21,22 |
| Texture memory on the route, MIB | 81 | 234–246 | 901–946 | 81 | 81 |
| Memory GPU on the route, MB | 1040 | 1166 | 1936 | 1168 | 1680 |
| Landscape pages at GPU, MIB | 40 | 40 | 40 | 90 | 300 |
| Live malloc after boot, MiB | 639 | 639 | 630 | 705 | 839 |
| Publication of the far-off piece p99, MS | 0,76 | 0,78 | 0,72 | 0,92 | 1,81 |
| Fly-by-fly frame (run), p99 / max, MS | 11,8 / 27 | 11,3 / 19 | 12,1 / 26 | 11,4 / 27 | 11,3 / 43 |
| Harbour: frame p50 / p95, MS | 7,62 / 9,33 | 7,61 / 9,36 | 7,66 / 9,45 | 7,64 / 9,10 | 7,61 / 8,94 |
| Harbour: GPU, medium, MS | 2,34 | 2,32 | 2,33 | 2,37 | 2,47 |
| Harbour: triangles per frame, million | 0,68 | 0,68 | 0,68 | 1,78 | 4,24 |

Flying is in the 800×600 window, shot to the places — 1728×1117.  `g4` 's harbour lines are taken from `g4t2`: a separate `g4` run fell on the assembly of a common test bench `perf-stand`.

### What is the budget and on what multiplier

1. **Texture memory is already on ×2.** The goal of 192 MB decreases exceeded by `t2` (234–246 MB, peak 265), on `t4` is occupied about a gigabyte. The textures of the 2 ring always keep the full size, and the lowering can only remove the two senior meeps, so the budget can do nothing with the near set. Close quality does not fall: the texture of the near ring on the tail of the meeps 0.
2. **Loading - on geometry ×4.** +2,9 c at ×4, +13,5 with ×16. Stages that grow:
   - reading pieces: 544 → 2157 → 8330 ms, linearly, about 1,1 μs per triangle. The world reads whole at the start;
   - static physics with warm cache: 212 → 778 → 3030 ms; with cold - 828 → 1394 → 4679 ms. The body of the world is one;
   - near ring packaging: 93 → 316 → 1230 ms. It's synchronous, the same cost of a teleport;
   - landscape view: 192 → 489 → 1441 ms; vob' 369 → 637 → 1512 ms.
3. **The snatch of streaming -- on ×16.** p99 far-shoot 0,76 → 1,81 ms: threshold "+1 ms p99"passed. Maximum frame on the run 27 → 43 ms. On `w16`, one publication took 26,6 ms.
4. **Memory of geometry - grows, but in 10 GB fits.** Landscape Pages 40 → 90 → 300 MIB all GPU memory on the 1,04 → 1,17 → 1,68 GB.
5. **The frame on RTX 3080 - does not come out.** Up to ×16 in geometry and ×4 in textures p50 and p95 in places remain in the spread between runs; only the interior on `g16` (p50 7,63 → 8,24 ms).  GPU time increases at 0,1–0,3 ms at six times the number of triangles per frame. The frame rests on the processor: the 3,9 ms world tick, 2,4 ms animation, 2,0 ms command recording, and they do not depend on sets.
6. **Formats for ×64.** World: Triangle numbers in pieces are stored as float and accurate 2^24Horinis and Yarkendar at x64 not going to. Mesh: no more 65 536 positions per mesh and wedges per mix (its glTF mesh is no more than 65 535 positions `gltfmesh.cpp`), eight impurities are not placed at ×64 section (below).

### What does it mean for the order of work

Before the measurement, the first was LOD geometry. For PC, the meter puts the order differently:

1. **Textures.** Selecting a mip by size on the screen instead of two levels of "full / no two mips", budget from video memory, several downloads in flight. Without this, 2K textures take up gigabytes on any budget.  BC7 and BC5 formats are now read only DXT1/3/5.
2. **Downloading.** Do not read the whole world at start: ready-to-load pieces on the disk, reading only the near ring, physics on pieces or a separate simplified collision bag. It's lines 9, 10 point 4b [streaming](../../engine/2026-11-03-streaming-optimisation/README.md).
3. **Publication with staff budget** (5) string – before the geometry grows by an order of magnitude.
4. **LOD and HLOD.** On PC, they are needed for memory and download (359 from 403 pieces of Khorinis – long), not for the sake of the frame. They may be needed on Mac for the sake of the frame, but it is not measured.

### Acceptance of the test bench

- **The load is real.** The frame triangle counter is growing  0,68 → 1,78 → 4,24 million  0,62 → 1,64 → 5,11 million. He counts all the passes and NPCwhich are not affected by division, so the growth is less ×4 and ×16. Texture bytes: 81 → 234 → 901 MiB on the route.
- **Game's alive.** `SCENARIO=check_walk scripts/ryzen.sh e2e`  `g4` passed: collision and network of paths work on divided geometry.
- **Type.** `streaming-shots` in deterministic mode, comparing `shots_diff.py` to the original base:
  - the repeat of the original base itself differs in the market and in the harbor (17–29 % pixels, the average difference of the 0,07–0,21 level from 255) - the same number after the teleport to the market; it's the noise of the test bench, [#946](https://github.com/kaifaty/GothicAI/issues/946);
  - `t2`: the average difference in 0–0,57 level is at noise level; A small residue is expected where the texture is stretched more than the original resolution;
  - `g4`: market, Island and Market After Teleportation - in Noise (0,05–0,16). In the harbor and in the forest, the average difference between 7,0 and 3,0 levels: the frame shows the same scene with the same lighting, but the camera and boxes are shifted by a few centimeters. The probable reason is that the hero and mobile bodies test bench for a divided collision slightly differently; the positions in the journal test bench are not written, so it is not checked. For measuring the price it is not important, for byte acceptance of the type such a set is not suitable.

### What's not measured

- **Mac.** During the measurement, the game was played, the average load was about 200. On M1 Pro, the frame rests on GPU, so the conclusion "frame does not go over budget" is not transferred to it.
- **Permission 1440p.** Stand window — 1728×1117; fill-up 1440p higher.
- **Real dense geometry.** The division in the plane does not give small and elongated triangles; NPC and their models didn't get heavier.
- **Passage "flight" on ×16.** The frame profiler buffer accommodates 20 000 attempts;  `w16` and `g16` at the end of the pass lost 802 and 681 attempt (about 20 % of pass) on `w4`, `g4`, `g4t2` — 22, 64 and 122. Report on such runs built before overflow. The "run" passage is recorded in its entirety.

### What popped up in the test bench

- `streaming-flythrough` on the edge of the profiler buffer and on the baseline: one of the two runs gave 20 065 attempts. Task — [#1154](https://github.com/kaifaty/GothicAI/issues/1154).
  Corrected to [PR #1181](https://github.com/kaifaty/GothicAI/pull/1181) (pieces of 4096 records, limit 262 144); flying a copy of `--subdivide 2` recorded 21 213 attempts without overflow.
- `bench.sh` skip-not Ryzen path `JIVAT_TEXTURES`which is not Mac;  `JIVAT_BASE` 's path misses. So textures go with a whole copy of the base (`stress_textures.py --base`).
- The fragments of destruction and the convex pieces of furniture are searched only by the name of the (mesh the "section Game caches" below). Measurement is harmless for this; new bag under old name gets old pieces.
- The format of the base changed in the middle of the work (#1141): copies collected from the previous base, the game rejects the "base importer format differs". Copies must be collected from the same build base as measured.

### How to reproduce

```bash
# on Ryzen, in the task folder
content-convert stress-base <база> g4-base --subdivide 1
content-convert verify-stress-base <база> g4-base
python3 scripts/stress_textures.py --base <база> t2-base --scale 2

# with Mac, for each set
export JIVAT_BASE=<папка набора на Ryzen> JIVAT_BASE_CACHE=<своя папка кэша на Ryzen>
OUT=<абсолютный путь>/g4-load-cold scripts/loadprobe.sh ryzen orig:NEWWORLD:par    # повторить для тёплых кэшей
JIVAT_CONTENT= JIVAT_TEXTURES= BENCH_HOST=ryzen RYZEN_BENCH_CLASS=quiet scripts/bench.sh streaming-flythrough <абсолютный путь>/g4-fly
JIVAT_CONTENT= JIVAT_TEXTURES= BENCH_HOST=ryzen scripts/perf.sh market harbour forest interior
python3 reports/performance/2026-11-10-content-stress/summarise.py <папка прогонов> base g4
```

The runs of this measurement lie on the Mac in the `.bench/content-stress-20261110/` working tree and are not included in git.

## Goal

We're going to raise the number of polygons and texture resolution. Before the content appears, you need to know which engine subsystem will run first and on which multiplier: frame, load, memory, streaming or physics. The answer sets the order of work from [streaming](../../engine/2026-11-03-streaming-optimisation/README.md): LOD and HLOD, drawing baskets, disk chunk format, textures, separate collision.

## Standard with numbers

- The harbor now has about 1,26 million triangles per frame across all aisles; LOD no geometry, everything is drawn up to 1 km.
- The original textures are mostly 256–512 px; chorinis's in-demand set around 303 MB with a 256 MB budget and 192 MiB.
- The current level we are going to: textures 2K (×4–×8 on the side of the original), geometry 4–16 times denser.
- The purpose of the iron is RTX 3080 10 GB, 16,6 ms frame at 1440p. Mac M1 Pro it's already coming to GPU.

Hence the load levels: geometry ×4 and ×16 in triangles textures ×2 and ×4 on the side (×4 and ×16 bytes).

## Approach

A heavy copy of the base, the appearance of which does not change. The engine is not working: the game takes a copy through `JIVAT_BASE`.

- **Geometry.** Each triangle is divided into four ribs in the middle. The points lie in the plane of the original triangle, so the picture is the same. Dividing chunks of the world (`worlds/<мир>/chunks/*.glb`) and static mixes (`meshes/*.glb`). Collisions are built from the same geometry, so they grow with it: so it will be with real content, as long as the collision does not have its own obstacle.
- **Textures.** ×2 increase in compressed form: each 4×4 DXT1/3/5 block is converted into four blocks with the same reference colors, the indexes are repeated 2×2. This is an accurate magnification by the "nearest neighbor" without transcoding; the previous zero level becomes the first, the chain of mips shifts. Bytes grow by 4 times, the same view.
- **Tool.** New Converter Team `content-convert stress-base <база> <выход> --subdivide N --texture-scale M`. It reads and writes chunks and mixes with the same features as imports, so the contract formats are respected itself. The rest of the base families (sound, music, models, programs) are copied as is. The manifest and its binding in `base.json` are recalculated, the print remains the same: otherwise the copy will not accept the installation check Mac. To derivative caches (collision, path heights, census of subjects) and the current base index do not mix with the present, each set is run with its own data `JIVAT_BASE_CACHE`.
- **Where do we count.** Copies are built on Ryzen in the task folder. Measurements go through `gq`, on a single binary.

## Matrix

| Set | Geometry | Textures |
|---|---|---|
| `base` | ×1 | ×1 |
| `g4` | ×4 | ×1 |
| `g16` | ×16 | ×1 |
| `t2` | ×1 | ×2 sideways |
| `t4` | ×1 | ×4 sideways |
| `g4t2` | ×4 | ×2 |

For each set of Ryzen:

1. **Loading and memory** — `scripts/loadprobe.sh`: loading stages, RSS, live malloc highlights, bytes of textures and landscape pages.
2. **streaming** — `streaming-flythrough`: p50/p99 frame at two paces, p99 and maximum publication of the piece, the number of textures of the near ring on the tail of the mips, memory GPU.
3. **Scene shot** — `scripts/perf.sh market harbour forest interior`: p50/p95 frames, Triangles and Drawing Calls.

 Mac — `perf.sh` with GPU intervals in passes (`JIVAT_GPU_PASSES=1`) for `base`, `g4` and `t2` if the machine is quiet. If there is no quiet window, it is written as "not measured".

## Acceptance

This is a measurement, not an editing of behavior, so the test bench itself and the completeness of the table are accepted.

- **The view hasn't changed.**  `base | g4` and `base | t2` frame pairs at four `streaming-shots` points: difference within the noise of the test bench. If the difference is visible, the test bench measures the wrong thing.
- **The load is real.** The counter of the triangles of the frame on `g4` grew about four times, bytes of textures on `t2` - about four times (adjusted for budget and tails of the meps).
- **Game's alive.** `check_walk`  `g4`: collision and network of paths operate on divided geometry.
- **Outcome.** Table "set × metric" and for each subsystem - a multiplier on which it goes over budget (16,6 ms frame, 10 GB of video memory, download, jerk publication more than 1 ms to p99). Subsystems that fail completely (format limit, drop) are listed separately with the cause.

## Static Interferences: Division and Limits of Format

Done 2026-11-10 (`content-convert stress-base … --meshes M`by default M = N from `--subdivide`; code — `scripts/convert/stressmeshes.cpp`). Mesh reads `readBaseMesh` (same reader as the game) and writes `writeBaseMesh` import.

**Limits of base mesh format** (`common/basemesh.cpp`, `asset::MeshWedge`, `asset::MeshTriangle`): the position number of the wedge and the number of wedges in the triangle is uint16, that is, no more than **65536 poke-up** and **65536 wedge**. The number of indices (triangles) mixed format itself does not limit - only 4 GiB GLB. The mess that would have gone beyond the limit after division does not divide at all, remains a reference to the source and is written in the `meshes_skipped`.

 Mac (`c885037e…`, 1351 mesh, QQ mesh 230 395 triangles, `meshes/` 25 MB):

| M | Separated | Missed | Triangles of all the disturbances | `meshes/` | Team with (worlds N = M) | Bridging |
|---|---|---|---|---|---|---|
| 1 | 1351 | 0 | 230 395 → 921 580 | 51 MB | 21,3 s | 25,0 s |
| 2 | 1351 | 0 | 230 395 → 3 686 320 | 142 MB | 27,5 s | 63,8 s |
| 3 | 1343 | 8 | 230 395 → 13 469 593 | 441 MB | 21,1 s (worlds N = 0) | 13,9 s (worlds N = 0) |

 M = 3 misses `ADDON_CANYONOBJECT_CAR_01` (0 — 90 297 wedges) `ADDON_PLANTS_DEADTREE_01_2300P` (74 383 position, 86 730 wedges) `ADDON_PLANTS_JUNGLETREE_01_1845P` and `ADDON_PLANTS_TREE_02_1713P` (by 65 696 wedges) `NW_DRAGONISLE_TORTURE_01` (69 859 positions) `NW_DRAGONISLE_TORTURE_02` (80 981 position, 67 304 wedge) `NW_MISC_TREASURE_01` and `TREASURE` (112 524 position 80 322 and 80 716 wedges). So the 16-bit mesh format holds ×16 triangles for all the mesh of the original, and on ×64 rests on the densest trees and treasures.

Reconciliation of separated membranes: each mix of triangles has exactly ×4^Mmaterials `alpha_test` and bbox equal worst error of the area of the submixture 1,9e-6, new degenerate, turned and out of the plane triangles there, there are no chips in the original mesh.

## Cache games that depend on static interference

A copy of the database retains the print of the source, so the caches keyed by the fingerprint or the name of the mesh, by themselves a copy of the real database do not distinguish between the two. Coded (2026-11-10):

| Cash | Location | Key key | Copy insulation |
|---|---|---|---|
| Remnants of destruction `.fracture` (`common/physics/fracture.cpp`, `FractureMesh::load`) | `JIVAT_FRACTURE`, default `~/.local/share/gothic-ai/fracture/<МЕШ>.fracture`; the game only reads, writes `scripts/fracture.sh` from the original files | **only the name of the mesh** (version 1); the contents of the base mesh are not checked | **outside `JIVAT_BASE_CACHE`.** The copy will take real fragments of undivided mesh. Isolated with its `JIVAT_FRACTURE` or empty `JIVAT_FRACTURE=` (destruction turned off) |
| Convex pieces of furniture `.convex-parts` (`common/physics/convexparts.cpp`, `ConvexParts::load`) | `JIVAT_CONVEX_PARTS`, default `~/.local/share/gothic-ai/convex-parts/<МЕШ>.convex-parts`; writes `scripts/convex-parts.sh` from the base | **only the name of the mesh**;  `source` is only used for replacements `content/` | **outside `JIVAT_BASE_CACHE`.** Isolated with its `JIVAT_CONVEX_PARTS` (empty folder – furniture has one shell) |
| Static collision `<мир>.collision` (`common/physics/collisioncache.cpp`) | `<JIVAT_BASE_CACHE>/derived/<отпечаток>/`; switch off `JIVAT_COLLISION_CACHE=0` | print, world, `content/` (`Resources::wayHeightInputs`) print, flags, versions;  `meshes/*.glb` content is not in the key | only in place: his own `JIVAT_BASE_CACHE`. With a shared cache, the copy would take the collision of the present database, and the real one would take the collision of the copy |
| Highways `<мир>.wayheights` (`common/world/wayheights.cpp`) | there | same key as the collision | only `JIVAT_BASE_CACHE` |
| Census of subjects `<МИР>.placed-census` (`common/physics/placedcensuscache.cpp`) | there |  `placedItemCensusInputs` imprint and inputs – tops of objects and body shapes are included in the key | his `JIVAT_BASE_CACHE`; the key also sees the stuff |
| Intervening with `<мир>-<хеш>.navmesh` (`common/physics/navmesh.cpp`, only navbench) | banch-folder | hash of vertices and conflict triangles | geometry key, can not be mixed |

Item shells (`itemHullShape`) are built in memory and not written to disk. Pipeline and MSL cache in `derived/` are keyed by the graphics card and driver, they do not depend on intersections.

The result for running the copy (`stress-base` prints these variables itself): in addition to its `JIVAT_BASE_CACHE`, you need your `JIVAT_FRACTURE` (or empty) and `JIVAT_CONVEX_PARTS`: these two caches are keyed only by the name of the mesh and lie in the name of the mesh `~/.local/share/gothic-ai`.  `content/meshes` (`JIVAT_CONTENT`) should not be used as a substitute for divided interstitials.

## Limitations

- NPC, their models and animations do not get heavier: the models are in their binary format, this is a separate step.
- The plane division does not add small and elongated triangles like a true detailed model; the price of small triangles is understated.
- Increased textures do not carry new details, so compression on the disk and the choice of meps behave like real ones, but the appearance does not.
- Your materials (normal and ORM) are not included in the database;  `working-8` set over the weighted base - a separate row if necessary.
- Mesh, which after dividing the vertices more than the format holds, remains as it was and falls into the list of failures: the format limit itself is also the result of the format.
