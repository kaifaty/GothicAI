# World streaming and seamless traversal

Status: step 1 (streaming one `NEWWORLD` over pieces 64 m) started 2026-10-30. [Item 3, #581](https://github.com/kaifaty/GothicAI/pull/581) pour `main` (`d98dae1b1`): GPU-threshold Mac memory accepted; both e2e `load_rewind`/`check_walk` Ryzen and Mac builds have passed footprint reference. Full collision is loaded for startup. Compatible NEWWORLD gameplay then switches to local physics. Static and the usual decals vobThey are streamed by residency (5ed); the world's objects are connected to the same mechanism (5her). Productivity and kind 7? [PR #606](https://github.com/kaifaty/GothicAI/pull/606) accepted Claude:  run is not passed on noise, fly passes, the OFF/ON is the same. 7a on Khorinis almost nothing saves: demand for about 303 MIB with a budget 256 MiB. 7b-2 implemented [PR #614](https://github.com/kaifaty/GothicAI/pull/614).  1 Claude took the previous +0,1134 from download as noise; Full narrowed to the ring 2, hysteresis to the ring 3, Near to Tail - radius 1. NPC and items in the world are leveled by the owner's position. In the 2 Claude received **164,02 MiB** memory, boot, and Near on Tail **0**, contracts, e2e and four pairs OFF/ON.  p99 **+3,86/+4,32 ms** growth not accepted; full bindless reassemblies when payload is replaced by an update of individual slots. Two series completed p99 run/fly +3,44/+2,86 ms and +3,29/+8,35 ms;  OFF+1 ms target not passed, data and profile transmitted to Claude for solution. In the 3 round, reductions in pressure to the 192 MIB target and a separate queue were implemented upload Metal; Mac-build, three contracts and e2e completed. Updated probe plan mainbranch 3+3 series 0,1,0,1,0,1 completed Ryzen/Vulkan: 164,332 MB, download +0,029 C p99 run −0,140 ms/ fly +0,102 ms; Near on Tail 0. Malloc +8,280 MiB exceeds +8 MB target at 0,280 MiB. Ryzen-part-accepted Claude. Metal 0,1,0,1 and each pair is completed without falling p99 run −0,884 ms / fly +0,785 ms Near on Tail 0; all attempts marked load average >12; Metal-series and malloc +8,280 MIB accepted Claude. Basis 7b-1 plug-in [#610](https://github.com/kaifaty/GothicAI/pull/610)Both parties are united with `main`. Checks of the combined 7 to this branch - `gothic-material-texture-test` on Ryzen, Mac build, e2e `check_walk` and `load_rewind` with both streaming flags = 1. Measurements, decisions and diagrams - in [study](../reports/engine/2026-10-seamless-world/README.md). [Plan and log](#plan-and-log).

## How it works now

- **Participant crossings.** [GameSession](../Jivat/common/game/gamesession.cpp) dispatches [exit and entry events](../sdk/v4/regions.md#crossing-events) to packages from actor positions. The local Gothic story keeps its shared startup and chapter hooks. Each server input tracks its own region. Packages can omit both handlers. The Meadow contract covers opposite crossings and reconnection. The [ore trail scenario](../scripts/bench/streaming-physics-pass.bench) checks the original single-player story.

- **Standalone region catalogues.** [World loading](../Jivat/common/worldbase.cpp) opens the [package graph](../sdk/v4/regions.md) before constructing the entry scene. The simulation owns the graph with or without a camera. The moving physics window reads collision blocks from every intersecting region in entry coordinates. Cell ownership is evaluated per position. Crossing a continuous floor keeps the world, session and package VM alive. A graphical client also opens each peer’s prepared landscape catalogue and streams tiles around the translated camera and hero. Gameplay objects still belong to the entry scene. Omit `regions.json` for one-map loading. The Meadow contract covers both paths.

- **Actors.** [Simulation and animation](../Jivat/common/world/actorcomponents.h) share the actor's entity ID. Changing tiers retains the same action, route and accumulated time. A camera can request a logical fighter's pose without restoring its body. A detached swing can finish along the last clear segment while the target remains in place. Live collision takes priority. Before the first physics window replaces the startup scene, the game records the floor under fixed interaction anchors and clear sight lines from initial actor positions to posts across room boundaries. The RPG v65 actor table binds action targets after the roster loads. Start a new game. For full simulation use `JIVAT_NPC_SIM_TIER=full`. See [stage 9 checks and limits](../reports/engine/2026-12-20-world-components/stage-9.md).

- **Pickups and dynamic groups.** Picking up a stack retires the world entity. A drop uses a fresh entity at its release pose and keeps the inventory UID for a whole stack. [Physics](../Jivat/common/physics/dynamicworld_stream.cpp) retains sleeping cargo relative to the mover part. Streamed ground uses the same friction as resident terrain. When a fixed fence breaks, buried posts and rails are released together above the ground. Loading debris preserves the saved pose. When a dormant NPC resumes full physics, its saved pose is restored before the first frame so attached arrows keep their positions. [Dynamic groups](../Jivat/common/physics/dynamicworld_fragments.cpp) restore motion, damage, bonds and pending strikes together. Use `JIVAT_NPC_SIM_TIER=full` to keep physics resident. Both modes require [v65](development.md). See [stage 8 checks and limits](../reports/engine/2026-12-20-world-components/stage-8.md).

- **Scripted object behavior.** [The session](../Jivat/common/world/world.cpp) binds [Luau components](../Jivat/common/world/entitybehavior.cpp) after native IDs are assigned or restored. Target the full placement key with `trigger` or `untrigger`. Named receivers keep priority. A handler can update its fields, open the receiving door and schedule a timer. The [Ashvale contract](../Jivat/tests/ashvale_demo_contract.cpp) checks delivery across a save and reload.

- **Doors, movers and triggers.** [Mechanisms](../Jivat/common/world/mechanism.h) keep interaction, signal and motion state independently of camera draws and Jolt bodies. [World slots](../Jivat/common/world/entityslot.cpp) save the phase and pending events. RPG v65 requires a separate section keyed by placement in every world. Set `JIVAT_STREAMING=0` for a resident world. Both modes use the [same slots](development.md) and require a new game when upgrading to v65. Named script functions and character animation still use RPG adapters. See [Stage 6 checks and limits](../reports/engine/2026-12-20-world-components/stage-6.md).

<a id="offline-preparation"></a>
- **Prepare an existing base.** Run `content-convert prepare <base>` from the engine build on a complete combined Gothic II base. The Jivat preparation tools validate the package and build terrain, collision and static mesh caches without the original installation. Set `JIVAT_BASE_CACHE` to a directory outside the package. The input must contain uncooked world cells and static meshes. Missing inputs or a build without mesh packing support cause an error. The launcher continues to use `resolve`. Video selection stays separate through `resolve-videos`.
  - For a reuse check, start with an empty cache and leave `JIVAT_PACKED_MESHES` unset. Repeat the command and compare the D4 and GPA modification times. Remove one generated cache in a test directory and repeat. Only the missing cache should change. The base manifest and payload hashes must remain identical.
  - The importer owns the portable records. Jivat owns derived files and can recreate them from the package. [Entity paging #2864](https://github.com/kaifaty/GothicAI/issues/2864) and [incremental page builds #2871](https://github.com/kaifaty/GothicAI/issues/2871) own the page format and page-level invalidation. Preparation here retains the existing world and archive boundaries.

<a id="prepared-worlds"></a>
- **Prepared terrain and physics.** The launcher's `content-convert resolve` calls [WorldCook](../Jivat/tools/prepare/worldcook.cpp) for each imported chunked world without a built-in index. [BaseStore](../Jivat/common/basestore.cpp) stages a complete world under a lock and publishes it at `<base cache>/worlds/<base fingerprint>/d4-v1/<world>`. Base eviction removes this local cache. The verified source and shared store stay unchanged.
  - The index binds the WCB cells, cloth, far tiles and collision mesh. The collision pages also identify the exact collision mesh. Preparation checks these bindings before reuse. Newly prepared worlds also carry `d4.sha256`, an aggregate of the named derived files and their SHA-256 digests. Older worlds without this file get structural cell checks without an upgrade write. The reader validates individual cells on demand. A failed check during preparation rebuilds just that world. A failed cook stops preparation. To compare all cells with the original use `content-convert verify-cooked-world <base>/content/worlds/<world> --out <cached world>`.
  - [World loading](../Jivat/common/worldbase.cpp) uses the cache for base geometry. A mod supplying a chunk or index keeps its own selection. Placement-only layers can share the cache. Standalone worlds and `resolve-base` keep their existing workflows. `JIVAT_WCB=0` selects source geometry. Automatic physics streaming requires the `physics_streaming` hint in `world-preparation.json`, written by the importer for NEWWORLD. Older bases without the hint retain resident physics. Independent object streaming follows the policy below.

- **Animation poses.** [JCA1 archives](asset-migration-converter.md#animation-pose-archives) keep root travel and timing available to logical actors. Visible layers share verified blocks and keep their last pose during a cold read.
<a id="packed-static-models"></a>
- **Incremental preparation.** [ResourceCook](asset-migration-converter.md#incremental-resource-compilation) reuses verified GPM1 blocks when assembling a new base archive. Mod Kit projects can prepare their own static GLBs with `build-meshes`. Runtime archive selection is unchanged.
- **Prepared static models.** The launcher's engine build of `content-convert resolve <game directory>` prepares a local meshopt archive at `<base cache>/packed/<base fingerprint>.gpa`. The archive contains static geometry and initial DDS mip chains. It stays outside the immutable base and the shared store. The game opens the matching archive automatically in both resident and streamed paths.
  - Preparation checks the index and scans record checksums and source digests under a lock. Runtime keeps its on-demand payload checks. On first use or verification failure it stages a new archive, compares each decoded pack with the original and validates texture tails before renaming the file. The result path is the only output on stdout. If mesh preparation fails, `resolve` warns and leaves the source assets usable. Explicit `prepare` reports a failure. Local base eviction also removes its derived archive.
  - Bump `packingRevision` when mesh packing, the vertex layout or the archive payload set changes. The same revision marks the GPA footer and each GPM header. A stale footer triggers a rebuild of this archive alone on the next automatic preparation. The base fingerprint and the separate `d4-v1` world cache stay valid. Run `content-convert --self-test` in the engine build to check reuse and replacement. Explicit overrides require manual regeneration.
  - Set `JIVAT_PACKED_MESHES=0` or an empty value to use sources. An explicit archive or directory takes precedence and disables automatic cooking. The standalone converter without Tempest and the offline `resolve-base` command do not cook archives. Manual comparisons still use `content-convert pack-meshes <base>/content/meshes <new-file.gpa> meshopt` or `raw`. A directory output keeps individual GPM1 files.
  - [GPA1](../Jivat/common/graphics/mesh/submesh/packedmeshcache.cpp) stores contiguous GPM1 mesh and DDT1 texture records, a table of 64-byte ASCII source SHA-256 keys and 32-bit record sizes, then a 12-byte footer (magic, count, table CRC32). Integers are little-endian. Identical sources share a record. The loader validates the index once and builds 64-bit offsets. Only the index and one open stream persist. Workers serialize seek/read, then validate the record CRC and manifest digest and decode independently. A bad index disables the cache. Missing, stale or damaged records fall back to the base GLB. Keep the archive unchanged while in use. Replacements, skinned meshes and custom LODs retain their existing paths.
  - For a base with a sibling `textures` directory, the converter adds the initial DDS chains of native static materials to the archive. It deduplicates by source SHA-256. A DDT1 record has a CRC32, magic, 64-byte digest, original width, height and mip count, then a DDS with unchanged DXT blocks. The converter skips up to two levels while both sides stay at least 64 pixels. It verifies the default and coarsest reads against the original. A directory cache only holds meshes.
  - During initial tail loads, [Resources](../Jivat/common/resources_textures.cpp) uses matching records for requests to skip two or more levels. It keeps the original dimensions and file path for texture demand and later promotion. Replacements, finer requests, pinning and reloads use the existing texture path. Missing or corrupt records fall back to source. Rebuild an older archive to include textures. Unset `JIVAT_PACKED_MESHES` to disable the archive. Check `[publication-dds]` with the load probe for file opens, reads, archive hits and upload time on the calling thread. See the [DDS comparison](../reports/engine/2026-12-20-world-components/implementation.md#component-publication-dds).
  - Check with `gothic-world-catalogue-contract` and `streaming-shots`. With `JIVAT_LOADPROBE=1`, inspect `[static-cache]` for initialization, `[static-pack]` for whole preparation by phase and `[static-io]` for hits. Directory open includes metadata checks. Read includes buffer allocation, closing the individual file or waiting for the archive cursor. Decode includes validation. These are elapsed times on the requesting threads. See the [archive comparison](../reports/engine/2026-12-20-world-components/implementation.md#component-packed-archive).

- **Vulkan mesh upload.** [StaticMesh](../Jivat/common/graphics/mesh/submesh/staticmesh.cpp) resolves materials before recording new buffers and per-slice BLAS in one [upload](../Jivat/lib/Tempest/Engine/gapi/vulkan/vdevice.cpp). The scope belongs to the calling thread and device. Aligned device-local writes share a command buffer with the builds. Host-visible memory keeps direct writes and unaligned copies keep their staging path. Each build has its own scratch space. The transfer fence retains inputs and outputs. This applies automatically to standalone static meshes, independently of GPA1. Landscape pages and other backends keep their previous upload paths. There is no separate switch. In `[publication-detail]`, `buffers_ms` includes the shared submission and `blas_ms` covers build recording and allocation. Compare their sum and check the market, teleport and return shots.

- **Repeated static draws.** For a placed static draw, [VisualObjects](../Jivat/common/graphics/visualobjects.cpp) can reuse the draw bucket and local texel density of the same immutable submesh material in the current batch. A different material instance, a different slice or a cache collision goes through the normal lookup. Each draw keeps its own transform, texture request and expiry. Activation clears the lookup before any slot can be reused. This runs automatically in static batches. Check the texture residency cases in `gothic-material-texture-test` and compare the market and return frames in `streaming-shots`. See [texture owners](world-streaming-textures.md).

- **Draw storage and publication timing.** [VisualObjects](../Jivat/common/graphics/visualobjects.h) stores draws in pages of 256 slots. Existing IDs and GPU descriptors keep their meaning as the table grows. A freed interior slot goes on the free list. Empty trailing pages are released. This applies to every draw, with no switch. Check page growth and reuse with `gothic-material-texture-test`. With `JIVAT_LOADPROBE=1`, [publication timers](../Jivat/common/loadprobe.h) report updates of at least 5 ms in `[publication]` and `[publication-detail]`. Buffer, material and BLAS timings are part of model creation. Page growth occurs inside draw creation. Activation includes texture demand and can overlap draw creation when a batch fills. These CPU intervals do not measure GPU execution. Unset the probe to disable timing.
- **GPU tables of a publication.** The bucket records, tree bounds and water parameters of [DrawBuckets](../Jivat/common/graphics/drawbuckets.cpp) and the [landscape seam grid](../Jivat/common/graphics/landscapeseamfield.cpp) stay in one buffer each. [GpuTable](../Jivat/common/graphics/gputable.h) compares the new table with the last one and copies the changed 4 KiB blocks in the frame's own commands. A table replaces its buffer only when it outgrows it, by half, so the cached descriptor sets of all passes stay valid. The seam grid is packed on a worker beside the rest of the frame's preparation and is taken before recording starts. On Vulkan a thread that waits for a fence does not hold the submission lock, and the pool has room for 256 submissions in flight. `gothic-material-texture-test --d5-buckets` compares the table on the GPU with the CPU after every edit. [Measurements](../reports/performance/2026-12-30-chunk-frame-peaks/README.md).
- **Only the changed buckets of a publication.** `DrawBuckets::updateRecords` rewrites the records, tree bounds and water rows of the buckets that were taken or freed; the others keep their place. Tree bounds and water rows come from a [RangeAllocator](../Jivat/common/graphics/rangeallocator.h). Everything is written again when the texture arrays grow, or at the next publication after one of the switches a record is packed with has changed (foliage, grass, displacement, wrinkles). There is no switch for it. `gothic-material-texture-test --d5-buckets` compares the kept records with rebuilt ones.

- **Object streaming.** [World](../Jivat/common/world/world.cpp) creates one component queue when landscape streaming is active. Headless sessions with chunk residency also use the queue for simulation work. [VisualStreaming](../Jivat/common/graphics/worldview_visuals.cpp) submits visual work to that queue, including in standalone worlds. The built-in benchmark and `JIVAT_STREAMING=0` load resident views from the same descriptors. There is no separate object streaming switch.
- **Independent static objects.** In both modes, [StaticObjects](../Jivat/common/world/staticobjects.cpp) registers static meshes, vegetation and ordinary decals by key. [WorldView](../Jivat/common/graphics/worldview.cpp) streams draws and texture demand around the camera. [TerrainObjects](../Jivat/common/physics/terrainobjects.cpp) streams Jolt bodies by transformed bounds around the player. The first draw can reuse the visual pack built during collision registration. Physics keeps its own reversed indices. The worker reads and packs missing models. [Static draws](../Jivat/common/graphics/visualobjects.cpp) share a command per material bucket and register texture demand at their actual position. Moving the camera away releases draw instances. The hero's Near cells can still hold their prepared models for a camera return. When both demands end, the renderer removes the model from draw and ray tracing tables and retires it behind the GPU fence. The moving physics window prepares cold collision shapes with its page workers and keeps the previous support until commit. Geometry can leave memory once neither a body nor a pending window needs it. Indexed placements survive for re-entry and navigation. See [Stage 5 checks and limits](../reports/engine/2026-12-20-world-components/stage-5.md).

- **Listener-driven audio.** In rendered play with component streaming, [WorldSound::Components](../Jivat/common/world/worldsoundcomponents.cpp) requests nearby source blocks, decodes samples in the background and uses the session device. Disabling world sounds cancels requests. Headless runs, simulation-clock benchmarks and `JIVAT_LAZY_VOB_SOUNDS=0` retain the ordinary source path. [Audio checks](../reports/engine/2026-12-20-world-components/stage-4.md) cover last-use release.

- **Component streaming.** A streaming world owns one [queue](../Jivat/common/componentqueue.h) even without audio. [ComponentStream](../Jivat/common/world/componentstream.cpp) orders catalogue reads and publication. Ordinary cells yield during preparation. A jump waits for required nearby models. [Static batches](../reports/engine/2026-12-20-world-components/implementation.md#component-static-batches) allocate instance ranges and combine identical texture requests within each required cell. Ordinary slices retain their deadlines. Reads and prepared meshes awaiting their first draw share 8 MiB, including 1 MiB reserved for required work. After rendering joins, camera cells, socket effects and positional sound share publication time. Required collision batches finish synchronously before physics advances. See [checks and limits](../reports/engine/2026-12-20-world-components/implementation.md#component-retirement).

- **Session component runtime.** Each [World](../Jivat/common/world/world.cpp) has one [Simulation](../Jivat/common/world/entitysimulation.h) with the session’s ID generator, clock and script host. It owns the catalogue, mechanisms, routes and pending deliveries. [RPG v65](../Jivat/common/world/entityslot.cpp) saves fields, schema signatures and deadlines in the world archive. The offline [WECS v7](#offline-component-slots) contract shares the state codec and uses its own files. See [stage 14](../reports/engine/2026-12-20-world-components/implementation.md#component-runtime).

- **World entity catalogue.** [WCA1](asset-migration-converter.md#component-archives) serves pages and typed blocks through one open handle per prepared world. Sparse WCL1 overrides bind to the original index. Worlds without an archive use the loose catalogue. Selection is automatic. [Base import](../converters/zengin/baseimport.cpp) writes start points, lights, sounds, static model and collision descriptions, interactions, signals, motion tracks and parent transforms alongside the existing game data. [WorldEntities](../Jivat/common/worldentities.h) reads one component kind and 64 m cell at a time. Standalone worlds can use `content-convert world-entities`. WENT v9 keeps stable keys, parent indices, component membership and simulation defaults in `index.bin`. The converter writes the block directory once. `pages.bin` contains separately checksummed local poses, attachment sockets and bounds. Each placement belongs to its world origin cell, even when its bounds span several cells. Resolving a parent key never requires reading its page. A request owns the returned records until it drops them. Standalone simulation consumes one page at a time to initialize persistent transforms. The game uses the layered scene for transforms and bounds. Navigation and static registrations still read their descriptors independently. The catalogue has no runtime switch. See [format, limits and contracts](../reports/engine/2026-12-20-world-components/stage-1.md).
- **At the terrain boundary.** [MoveAlgo](../Jivat/common/game/movealgo.cpp) tests detours from the NPC's world position. [Wet surfaces](../Jivat/common/graphics/renderer_post.cpp) keep the selected material buffers through drawing. The test camera treats rays outside prepared physics as occluded. See [stage 9](../reports/engine/2026-10-seamless-world/README.md#regional-stage-9).

- **Jharkendar.** In a new three-region session, swim north around the Khorinis headland and east to the pirate coast. [Open water](../reports/engine/2026-10-seamless-world/README.md#shared-ocean) uses the same regional frame as the portal. With both stock portal routes, a paired pass and a disjoint [third grid](../reports/engine/2026-10-seamless-world/README.md#shared-jharkendar-grid), the Adanos portal teleports the hero inside one world. The hero remains absent until the destination floor and view are ready. See the [outbound and return checks](../scripts/bench/README.md#how-it-works-now).

- **Automatic pairing.** New Gothic II sessions in Khorinis or the Valley use one world when the selected content includes the [cooked pass](../reports/engine/2026-10-seamless-world/README.md#regional-stage-3) under `worlds/oretrail/` and the session supports terrain and physics streaming. Without the pair, each map keeps its original level changes. An incomplete or mismatched pair fails to load. Other maps and standalone projects are unaffected. The AI bridge sends NPC and player positions in the shared Khorinis frame and converts place commands back to session coordinates, including when starting in the Valley.

- **One save for joined regions.** [GameSession](../Jivat/common/game/gamesession.cpp) keeps joined maps in one coordinate frame. Regional record v4 stores the mine, addon and ocean layout, visit flags and both terrain hashes in 72 bytes. Earlier regional records require a new game. Rooms and routines must be present in the snapshot. The slot shows the hero's current region. [RegionalSave](../Jivat/common/game/worldstatestorage.cpp) checks the visit and the paired terrain catalogues before loading or replacing a slot. Use the same cooked pair for reloads. Single-region saves keep their original layout even when the pair is installed. See [regional stage 8](../reports/engine/2026-10-seamless-world/README.md#regional-stage-8).

- **Story in both regions.** [GameSession](../Jivat/common/game/gamesession.cpp) dispatches leave and entry hooks as the hero crosses. Both regions share a journal and chapter. Stock replies report the speaker and the chosen script to the quest tracker on all maps. [World](../Jivat/common/world/world.cpp) saves the current visit in the starting coordinate frame. See [checks and limits](../reports/engine/2026-10-seamless-world/README.md#regional-stage-7).

- **People in both regions.** With the [paired pass](../reports/engine/2026-10-seamless-world/README.md#regional-stage-6), [startup](../Jivat/common/modkit/rpg_world_startup.cpp) runs both populations on one clock. It places items from both maps on the first visit and keeps scheduled object states separate by region, even for matching scheme names. [WayMatrix](../Jivat/common/world/waymatrix.cpp) links the road and, when open, the mine. In both modes [NPCs cache four AI state checks](../reports/engine/2026-10-seamless-world/README.md#regional-npc-cost) until a state change, load or rules refresh.

- **Objects in both regions.** [WorldRegions](../Jivat/common/worldbase.cpp) adds the neighbouring buildings, trees, furniture, doors, movers and placed items to the same view and collision window. Object state survives eviction. See [object lifetime and checks](world-streaming-vobs.md#objects-in-two-regions) and [regional stage 5](../reports/engine/2026-10-seamless-world/README.md#regional-stage-5).

- **Two-region terrain.** [World](../Jivat/common/world/world.cpp) streams both regions into one view and Jolt window. The [paired maps](../reports/engine/2026-10-seamless-world/README.md#regional-stage-4) connect the ore trail and abandoned mine. Older pass-only pairs keep the mine exit. [Landscape publication](../Jivat/common/graphics/worldview_landscape_tiles.cpp) skips the search for ready packs when the queue is empty and avoids repeated cancellation of inactive tiles.

- **Shared coordinates.** [WorldRegions](../Jivat/common/worldbase.h) places the Valley of Mines south of Khorinis. `toggle chunks` shows their grid next to the active world's residency map. The overlay and `world-check <ZEN> regions` request the index on demand. Gameplay and saves use the starting map’s coordinate frame. See [regional stage 1](../reports/engine/2026-10-seamless-world/README.md#regional-stage-1).

- **Vulkan startup memory.** [VAllocator](../Jivat/lib/Tempest/Engine/gapi/vulkan/vallocator.cpp) starts shared pages at 1 MiB for readbacks, transfer-only uploads such as texture staging, and the preferred upload path to host-visible device-local memory. Larger requests still fit in one allocation. Dedicated buffers and the images themselves keep their existing sizing rules. Device buffers on non-host-visible memory with separate image and buffer groups fill older pages first to preserve contiguous space for landscape uploads. Shared groups retain their original order. This is automatic on Vulkan. Compare `JIVAT_LOADPROBE=1` at the first frame and after warm-up with OS memory samples. The Vulkan counter includes memory visible to the CPU and cannot be added to process memory.

- **Ground checks during teleportation.** [FootIk](../Jivat/common/graphics/mesh/footik.cpp) checks coverage before casting vertical rays for a pose. An uncovered ankle defers ground correction until the next pose. An uncovered toe or stance point skips only the corresponding adjustment. This also applies when NPC animation catches up after the physics window moves. During the camera transition, `World::updateLandscape` skips wake effects for actors outside the prepared physics window. Synchronous collision queries still require coverage.

- **Landscape source lifetime.** After [WorldView](../Jivat/common/graphics/worldview.cpp) publishes a detail mesh, it releases the source cache's reference to the full WCB file. The cell stays resident. Readers can finish with their own references. The page pool owns its metadata and reads additional pages from the file. This applies with landscape streaming and cluster hierarchies enabled. Use `JIVAT_CLUSTER_LOD=0` for the base mesh path. Check both WCB contracts and the [market return route](../reports/engine/2026-12-18-physics-streaming/stage-9.md#телепортация-память-wcb-и-vulkan).

- **Memory during traversal.** [TerrainWindow](../Jivat/common/physics/terrainwindow.cpp) reuses one table for welding and splitting, index scratch and up to 6 MiB of arrays from one retired surface. Workers discard the old shapes and query data before reuse. With `JIVAT_LOADPROBE=1`, `[physics-reuse]` reports the supplied array capacity in bytes and the split buffer capacity in 20-byte triangles. The [sound effect cache](world-streaming-vobs.md) has its own 16 MiB limit in both physics modes.

- **Physics streaming.** [World](../Jivat/common/world/world.cpp) requires moving collision for joined regions. Single maps, including standalone packages, opt in through `physics_streaming` in the validated `world-preparation.json`. This requires landscape streaming or server physics, a compatible collision bundle and the `auto` or `physics` NPC tier. Unprepared single maps keep resident terrain. Use `JIVAT_NPC_SIM_TIER=full` for full simulation or `JIVAT_STREAMING=0` to disable streaming globally. Both prevent regional pairing.

- **Collision data.** [TerrainQueries](../Jivat/common/physics/terrainqueries.cpp) verifies the D4 cloth input, the collision bundle and the source digest in the page catalogue before replacing resident physics. In single-region automatic mode, missing or incompatible data leaves collision resident and logs the reason. Paired sessions require both collision sets. A compatible installation needs `collision.wcol` and `collision.wcp` from the same cook alongside the loaded index. Startup keeps the full terrain, NPC bodies and the hulls needed for the furniture and item census. [TerrainObjects](../Jivat/common/physics/terrainobjects.cpp) indexes static and kinematic placements in 4 m cells. Queries test nearby shapes without registering them in Jolt. The first step waits for the local window, which installs nearby placements and releases the startup query cache and global surfaces. During play, a read failure cannot switch back to a full map mid-step. Check `physics_streaming=1` in the `physics_static` load mark with `JIVAT_LOADPROBE=1`. See [stage 9](../reports/engine/2026-12-18-physics-streaming/stage-9.md#расстановка-и-границы-объектов) for the Khorinis measurements and open limits.

- **Same-world teleportation.** [World](../Jivat/common/world/worldteleport.cpp) detaches the player on departure. The world keeps ticking under an animated effect until collision and the near view are ready. Arrival and fallback positions require support, clearance and the interaction radius. A saved transfer retains the actor, phase, payment and both endpoints. On failure the player returns and recovers the payment. Transfers are always active, including with resource streaming disabled. Other worlds still load separately. Run [teleport-streaming](../scripts/bench/teleport-streaming.bench) then [reload its rune save](../scripts/bench/teleport-streaming-reload.bench) and run the [stage 8 contracts](../reports/engine/2026-12-18-physics-streaming/stage-8.md).

- **NPC collision.** With `JIVAT_NPC_SIM_TIER=physics`, [WorldObjects](../Jivat/common/world/worldobjects_walk.cpp) keeps physical actors within 128 m of the hero. The camera can update poses without activating distant collision. NPCs retain their scripts, paths and combat state. The moving window also enables this policy in `auto`. Use `full` on resident terrain to disable it. The radius is experimental. Check `gothic-physics-contract`, `far-fight` and `npc-day-parity`. See [stage 7](../reports/engine/2026-12-18-physics-streaming/stage-7.md) for flight and save limitations.
- **Arrows in flight.** Before replacing collision tiles, [Bullet](../Jivat/common/world/bullet.cpp) checks the projected body contact against the outgoing static geometry. A precise shot can carry that contact into logical simulation only for the same trajectory and target position. Resident geometry takes precedence. A moved target needs fresh collision coverage. Check [ranged handoff](../scripts/bench/society-ranged-handoff.bench) on prepared and resident terrain with NPC tier `physics`.

- **Items, furniture and debris.** [DynamicWorld](../Jivat/common/physics/dynamicworld_stream.cpp) retains overlapping groups across the window boundary and saves motion on eviction. It samples furniture bounds through the last pose before sleep and resumes updates on wake, explicit changes or re-entry. Loose items still update each tick. Changes to membership or boundary contacts trigger a full selection in the window. Cold loads resolve the item roster before applying physical state. Shapes and object records stay in memory. With or without streaming, [SpaceIndex](../Jivat/common/world/spaceindex.cpp) sorts by one transform component per split to preserve candidate order for bounded wake queries. Run `gothic-physics-contract`, `gothic-world-placed-items-load-contract` and the [save cycle](../reports/engine/2026-12-18-physics-streaming/stage-6.md).

- **World cloth.** [Cloth](../Jivat/common/physics/cloth.cpp) releases the native body after it fades out. Each instance retains its rest shape and Jolt constraints until its transform changes or the instance is destroyed. Re-entry seeds new particles from the current shader pose. This also applies on resident terrain. Use `[GAME] cloth=0` for the shader fallback. Check re-entry, rescaling and anchor drift with `gothic-cloth-contract`.

- **Buildings, doors, platforms and water.** [TerrainObjects](../Jivat/common/physics/terrainobjects.h) selects collision by transformed bounds. It adds entering bodies to Jolt's broad phase in one batch. The previous window stays live until the surface and dynamic bodies commit. It then removes departing bodies in a batch and frees their slots in placement order. A platform keeps its body while it overlaps the window. Water sensors and the rigid cloth fallback follow the same publication as land. The water height comes from the whole-world [WaterMap](../Jivat/common/graphics/watermap.h) and does not depend on the window. Ice uses the latest frost cells. Check with `gothic-physics-contract` and `gothic-worldcollision-chunks-contract`. Shared model shapes remain cached. See [stage 5](../reports/engine/2026-12-18-physics-streaming/stage-5.md).

- **Terrain read failures.** A worker retries a failed file open, seek or hard read once while the same block is still pending. Both attempts share one reservation and count as separate reads. Truncated data and checksum failures skip this immediate retry. If data remains unavailable or mandatory pages exceed the block or byte budget, walking drops the incomplete batch and keeps the installed surface. The same page range can be requested again after two seconds of real time. Changing the range allows an immediate request.
- **Retreat at the edge.** [World::preparePhysicsStep](../Jivat/common/world/world.cpp) allows movement inside the published terrain and placement coverage. If a failed request leaves the next step outside either range, the hero returns to the previous covered position, retaining airborne vertical motion. This keeps input and simulation running. The recovery requires an installed window and a covered pose. The initial window still requires valid terrain. Teleportation uses its own return path.
- **Changing the controlled NPC.** If the target needs additional coverage, local control waits for the physics window to be ready before releasing the previous actor. A failed preparation keeps control with the original actor.
- **Level changes.** [World](../Jivat/common/world/world.cpp) stops its terrain window before disconnecting the component queue. Workers finish any read or shape build already in progress, discard late results and join before their dependencies are destroyed. The old surface remains available during teardown. This barrier applies whenever the moving window is active. Saving a continuing session does not close it. A blocked file operation can delay the transition.
- **Moving physics window.** [Predictive reads](#predictive-reads) warm upcoming terrain and static models. [World::terrainDemand](../Jivat/common/world/worldphysics.cpp) keeps the 128 m interaction radius. Two workers read terrain in 64 m cells with at least 16 m of prefetch. Placements follow a 4 m grid with 8 m of reserve. [TerrainWindow](../Jivat/common/physics/terrainwindow.cpp) clips placements to the installed terrain. While walking, the current surface can accept updated placements. If collision shapes in the reserve are still loading, a step can use the installed batch only while both the surface and placements cover the entire interaction radius. Teleports wait for the full destination batch and publish both together. Queries wait for placement coverage even when the terrain page is present. If mandatory terrain is late, the session clock, rules, movement and animation wait together. Rendering continues and the next frame retries. See the [stage 4 checks and limits](../reports/engine/2026-12-18-physics-streaming/stage-4.md).

- **Block read timing.** With `JIVAT_LOADPROBE=1`, [TerrainWindow](../Jivat/common/physics/terrainwindow.cpp) logs `[physics-read]` for each newly decoded block accepted by a pending window. Workers buffer up to 256 samples each. The [S0 route](../reports/engine/2026-10-seamless-world/s0.md) separates read and decode time from total wait until the block is available for surface construction. Publication has its own `[physics-install]` timer.

- **Terrain mesh buffers.** The worker building the surface has exclusive use of one [triangle, vertex and edge buffer set](../Jivat/common/physics/physicvbo.cpp) per moving window. Each build starts with fresh indices. Jolt owns the finished shape. The buffers retain capacity up to the largest build until the window closes. This scratch memory is separate from the page budget and the published surface sizes.

- **Child meshes.** Each parallel task building a compound mesh reuses its own local vertex indices, vertices and triangles across children. It discards the previous cached Jolt result and sanitizes each new mesh before building it. This also applies to resident collision meshes. These buffers are released when the task ends.

- **Jolt mesh construction.** The [tree builder](../Jivat/lib/JoltPhysics/Jolt/AABBTree/AABBTreeBuilder.cpp) reserves space for half-full leaves and collects statistics only on request. [MeshShape](../Jivat/lib/JoltPhysics/Jolt/Physics/Collision/Shape/MeshShape.cpp) estimates the number of unique edges from the vertex and triangle counts and keeps each edge's local index. Uneven splits and meshes with holes can require extra allocations. These changes apply to all meshes without a runtime switch.

- **Jolt workers.** When a moving window starts, [TerrainQueries](../Jivat/common/physics/terrainqueries.cpp) limits Jolt's automatic pool to four workers plus the stepping thread. An explicit `JIVAT_PHYSICS_THREADS` setting takes precedence. Resident worlds keep their usual pool. The fixed step and collision settings are unchanged. Cloth shares the pool. Check the streamed water and seam cases in `gothic-physics-contract`. The [Khorinis measurements](../reports/engine/2026-12-18-physics-streaming/stage-9.md) cover normal travel and do not predict performance during large battles.

- **Queries beyond the active terrain.** The headless D4 bench accepts `JIVAT_TERRAIN_QUERY_CELL=3,-2` for a fixed window in NEWWORLD. Leave it unset when using the moving window. [TerrainQueries](../Jivat/common/physics/terrainqueries.h) combines detached terrain shapes with live objects. Missing coverage queues a request. Synchronous actions require preparation. The bench keeps a full CPU query snapshot for gameplay and registers a subset of landscape collision with the solver. Check with `gothic-worldcollision-chunks-contract --d4` and `gothic-wayheights-contract --terrain`. See [results and limitations](../reports/engine/2026-12-18-physics-streaming/stage-3.md).

- **Collision geometry on disk.** `content-convert build-collision` writes `collision.wcp` alongside `collision.wcol`. [CollisionPages](../Jivat/common/physics/worldcollisionpages.h) reads the catalogue and the blocks covering requested cells. `StaticCollision::fromPages` prepares one region synchronously. `JIVAT_COLLISION_CACHE=0` turns off its shape cache. The moving window reads selected pages after startup. Run `gothic-worldcollision-chunks-contract --d4` for the file checks and omit the argument for the [NEWWORLD comparison](../reports/engine/2026-12-18-physics-streaming/stage-2.md).

- **Terrain seams** are checked by `gothic-physics-contract`. Its [stage 1 fixture](../reports/engine/2026-12-18-physics-streaming/stage-1.md) uses `CollisionWorld::addChunkedLandscape` to replace the shape of one static body between steps. The moving window uses the same contact policy.

- **Physics demand** is opt-in. Set `JIVAT_PHYSICS_DEMAND=1` to measure the cells touched by collision queries in `DynamicWorld` and `CollisionWorld`. Unset it to disable observation. All terrain remains resident. The 128 m reference circle is diagnostic. See [measurements, checks and limitations](../reports/engine/2026-12-18-physics-streaming/stage-0.md).

- **Peace and landscape:** logic, the Original World and Physics are loaded; changing the world requires a loading screen. `common/worldchunks.*`, `common/world/chunkresidency.*`, `worldbase.cpp`, `worldchunksruntime.cpp` and `WorldView` divides the GPU landscape into chunks of 64 m: Near around the hero/camera is published synchronously Far – in the background, Outside returns ranges after fence. The queue gets to 2 ms per frame, publishes up to one Far;  Near 2/3, Far to `zFar` rings with 64 m hysteresis. `JIVAT_STREAMING=0` turns off the manager and returns the whole path; integrated `-benchmark` uses a solid landscape. With `-rt 1`, pieces enter the ray scene with their BLAS at publication and leave when unloaded. Checks — `gothic-worldbase-contract`, `gothic-mesh-gltf-test`, `check_walk`, `load_rewind`, `streaming-flythrough`; `toggle chunks`  `streaming wait` shows state and waiting for readiness. [Residence contracts and restrictions](world-streaming-residency.md).
- **Baked chunks:** the piece that enters the ring, `ChunkMeshSource::read` builds without cgltf from its `.wcb` next to GLB and the `chunks.wci`, if the index coincided with the world when loading the world (the same `.ZEN`, cells and results of `readWorldChunks`), and `.wcb` with the index record (`common/worldchunkcookedsource.*`); otherwise, the piece is read from GLB with the same result, and the bad index or `.wcb` writes one line of `[world-chunks]` in the journal. In a edited set, one GLB of a different length than the index rejects the entire index: editing a piece can renumber copies of neighbors. Next to the index, baking writes a ready-made set of fabric of the world `cloth.wcl`: according to it, `WorldCloth::extract` removes cloths from pieces without searching for islands by glued bag, and static collision takes the entrance from the records of pieces ([physics](physics.md#how-it-works-now)); one folder is baked at a time, under the index folder lock. Baking removes the index before the first record of a piece or set of fabric and writes it last, so interrupted baking leaves the set without an index; old index, hand-laid next to newer pieces, out of contract, it is found by `content-convert verify-cooked-world` (compares SHA-256 GLB from a piece with an index record). `JIVAT_WCB=0` shut off; game and import baked files do not write, the base is not baked when imported - baked sets give `content-convert cook-world`, `stress-base` and `world_edit.py`. Checking – `gothic-wcb-source-contract`, number of track readings – `[world-chunks]` bench string `streaming-flythrough`.
- **Hierarchy of clusters D6** `cook-world` writes in `.wcb` v6 with texture input and contacts between pieces (contradicts `verify-cooked-world`). Bilateral edges, non-manifold joints, alpha test and cards protected; error accounts for folds. `cluster_lod_cut.comp` once a frame selects a cut by `|projection[1][1]|` (in degenerate form - L0) in a common buffer for GBuffer, HiZ, cascades and VSM; the distances are being clarified. Rays, collision, navigation and fabric - on L0. `.wcb` v2–v5  GLB is the normal way. `[INTERNAL] clusterLod` (1), `JIVAT_CLUSTER_LOD=0|1|levels`, `JIVAT_CLUSTER_LOD_PX` (1 px). Verification - `gothic-wcb-contract` and `cluster-lod`. [Design](../reports/engine/2026-11-18-cluster-lod/README.md#3-task-what-is-built)
- **Catalogue start** ([ 8 D3](landscape-plan.md#d3-task-wise), `common/worldchunkcatalogue.*`): with streaming and baked set, downloading the world doesn't read or glue GLB or build a whole mess. Table of pieces (cells, boundaries and number of triangles after the fabric), table of materials, order of materials for the first loading, boundaries of the landscape, cloth and the original fabric mix are taken from the index and set of the `cloth.wcl` version of the fabric 2; the geometry of a piece is read only when asked by the ring (`ChunkMeshSource::readLandscape`: triangles of the piece in the order of the glued mix by index ranks, without triangles of fabric). The start is taken if the index is in place and called the world and cells `world.json`, the length of each GLB coincided with the index, each `.wcb` lies next to each other, and the set of tissue called the same index, rules and algorithm; or, as before, with the same result and one line `[world-catalogue] … not used`. When `.wcb` fails, the ring and the collision builder recover one piece of memory from GLB, which coincides with the index in length and length SHA-256. The order of first use in baking gives local numbers, the exceptions to `chunks.wci` return the ID set, and the set of fabric excludes the previous triangles. If GLB has changed and the index recovery is not possible, the previous gluing with the string is valid `[world-catalogue] … for a fallback`. If a set of fabric does not fit into the gluing, it is looking for islands as at the start without a set. Failed gluing is remembered and not repeated. Without streaming (`JIVAT_STREAMING=0`) and in the built-in benchmark, the world still sticks together (task 9). The switches are `JIVAT_WORLD_CATALOGUE=0` (start only) and `JIVAT_WCB=0` (all baked path).  `mesh_chunks_read` tag writes `start=catalogue|stitched`, `landscape_pack` - reading time of pieces of the initial ring (`read_ms`). Checking – `gothic-world-catalogue-contract` and the case of starting from the catalog in `gothic-mesh-gltf-test`.
- **Visuals and sounds.** `WorldView::VisualStreaming` streams static visuals, ordinary decals, items and mobsi by distance. Logical objects stay in the world. [WorldSound](world-streaming-vobs.md#vob-sounds) starts reading and verifying base audio before a source becomes audible. Use `JIVAT_STREAMING=0` for resident visuals or `JIVAT_LAZY_VOB_SOUNDS=0` for eager audio. Initial Metal uploads run asynchronously unless `JIVAT_METAL_SYNC_UPLOAD=1` or, for textures only, `JIVAT_METAL_SYNC_TEXTURE_UPLOAD=1`.
- **Tact of interactive objects:** `WorldObjects` bypasses `interactiveObj` each frame and calls `Interactive::tick` – the mobsi state machine (input/output animations, users, rewind, cyclic effects). The object without a user, in the state of −1, with the outgoing animation (`waitAnim`) and only idle animation visual parks and skips bypass; the visual passage of `updateAnimationTail` still draws it, and the change of posture synchronizes the physics and parking lot. All mutators wake up the object: attach/detach, key `setMobState`, `resetPositionToTA`, `setState`/`setAnim`, `moveEvent` and the Event of Sound; parking flag is atomic, the event may come from an animation worker.  `interactive_parked` counter - missed per frame. `JIVAT_INTERACTIVE_LOD=0` returns the round-trip. Checks - e2e `chests`, daily `npc-day-parity`; [CPU-optimization](../reports/engine/2026-11-25-cpu-optimisations/README.md).
- **Textures:** `Resources`, `DrawBuckets`  `ChunkResidency` retains identity textures, takes into account the demand of visuals and pieces, displaces unclaimed payload over LRU and keeps the level of the mip: landscape, statics NPC, objects and interactive objects – in size on the screen (`texture_screen_mips`), the world loads at the grossest level, the jump of the view loads the gap synchronously; other spatial owners - Full in the ring 2 (holding to 3 and 5 s) and Tail without two senior mips further; target from the budget of video memory, LRU budget - by goal; beyond the target - the coarseness; up to four downloads in flight, ready-made are published in the same frame, the owner level is taken with preemption on the speed of the view (`texture_lookahead`). `[GAME] texture_target_mb`, `texture_budget_mb`, `texture_far_skip_mips`, `texture_screen_mips` redefine `JIVAT_TEXTURE_TARGET_MB`, `JIVAT_TEXTURE_BUDGET_MB`, `JIVAT_TEXTURE_FAR_SKIP_MIPS`, `JIVAT_TEXTURE_SCREEN_MIPS`; `JIVAT_TEXTURE_STREAMING=0` turns off residency, `JIVAT_TEXTURE_MIPS=0` – Mip levels, `texture_far_skip_mips=0` – tails. Old ones payload release after fence;  bindless slots do not require a complete reassembly, RT keeps it.  DDS, demand, live/retired/peak metrics, profiling and verification [texture-details](world-streaming-textures.md).
- **Derivative caches:**  `<JIVAT_BASE_CACHE>/derived/` contains a complete collision of Jolt with the data of its requests (when hit, the collision input is not built), path heights, census of objects, piplins and translation SPIR-V → MSL. The floor profile for NPC graph motion takes X/Z from the track and maintains the height and normal beam hit. This gives the same reference points at the first calculation and after loading. Modules – `wayheights.*`, `dynamicworld_items.cpp`, `game/main.cpp`, Tempest (`mtshadercache.*` and device caches); formats of base and saves are the same, miss returns calculation. Read/write switches — `JIVAT_COLLISION_CACHE=0`, `JIVAT_WAYHEIGHT_CACHE=0`, `JIVAT_PLACED_CENSUS_CACHE=0`, `JIVAT_PIPELINE_CACHE=0`, `JIVAT_MSL_CACHE=0`; reconciliation — `JIVAT_PLACED_CENSUS_CHECK=1`, `JIVAT_MSL_CACHE_CHECK=1`.  `gothic-wayheights-contract` Contract (Collision – `--collision`), `check_walk` and `load_rewind` Check the World Caches; probe off/cold/warm. Physics is solid; keys, damages, recording and restrictions in [caches](world-streaming-base.md).
- **NPC:** `common/world/npcsimtier.*`  Full is assigned to Near and Simplified outside; `npclogicalstate.*` leads the logical body and clock, Simplified performs routine movement / rotations on `WayPath` with Sequence speed and altitude profile. Combat and other body activities keep native performer alive; unsupported sex/segment ends the action natively. `JIVAT_NPC_SIM_TIER=full`, `JIVAT_NPC_SIMPLE_MOVE=0`  `JIVAT_STREAMING=0` returns the corresponding path; `JIVAT_NPC_LOGIC_AUDIT=1` includes shadow audit. `common/world/animationlod.*` puts the established postures outside the frame for 60 m on pause, for the rest of the invisible NPC includes the usual frequency once in the 4 frame and catches up with the posture before reading bones, visibility and preservation; `JIVAT_ANIM_LOD=0` or `JIVAT_ANIM_LOD_RATE=1` turns off the omissions.  `npc-day-parity`, `npc-tier-transitions`, `npcday` logs and 6 tolerances. Graphic motion is taken as a measured approximation;  tier mixed in native battle remains 6. Suitable Simplified NPC gets `Npc::tick` times in 33 ms of the world time with accumulated time (`common/world/npcsimtick.*`, `JIVAT_NPC_SIM_TICK_MS=0` - each frame). At the start of the new world, NPC checks the floor once, in the final arrangement (`game/gamescript_startupfloor.*`, `JIVAT_STARTUP_FLOOR_DEFER=0` - the former double check). Exceptions, counters, saves and references to the matrix [detail NPC](world-streaming-npc.md).
- **Measurement and acceptance:** `JIVAT_LOADPROBE=1` includes `common/loadprobe.h`, `scripts/loadprobe.sh` and `loadprobe_summary.py` for boot stages, warm points, CPU/GPU and memory owners; the profile of the staff – `JIVAT_ENABLE_FRAME_PROFILE=ON` together with `JIVAT_FRAME_PROFILE`. Without flags, probe/profile is off. `streaming-flythrough` double-track; `streaming-shots` pair up Claude. Footprint reference; memory Acceptance distinguishes between GPU and live malloc allocations. Commands, baseline and all numerical results/solutions [detailing](world-streaming-measurements.md).

References to measurements from an unchanged journal:

- <a id="базовая-линия-до-стриминга"></a>[The baseline before streaming](world-streaming-measurements.md#the-baseline-before-streaming).
- <a id="замеры-пункта-3--ландшафт-на-gpu-по-кускам"></a>[Measurements of 3 - landscape on GPU by chunks](world-streaming-measurements.md#measurements-of-3---landscape-on-gpu-by-chunks).
- <a id="ревью-581--gpu-и-память-на-mac"></a>[Review #581 — GPU and memory Mac](world-streaming-measurements.md#review-581--gpu-and-memory-mac).
- <a id="повторная-gpu-проверка-и-тёплая-точка-памяти"></a>[ GPU recheck and warm memory point](world-streaming-measurements.md#gpu-recheck-and-warm-memory-point).
- <a id="три-тёплых-зонда-каждой-версии-после-gpu-приёмки"></a>[Three warm probes of each version after GPU acceptance](world-streaming-measurements.md#three-warm-probes-of-each-version-after-gpu-acceptance).
- <a id="категории-macos-и-проверка-причин-роста-памяти"></a>[ macOS Categories and Checking for Causes of Memory Growth](world-streaming-measurements.md#macos-categories-and-checking-for-causes-of-memory-growth).
- <a id="живые-malloc-выделения-вместо-footprint"></a>[Live malloc allocations instead of footprint](world-streaming-measurements.md#live-malloc-allocations-instead-of-footprint).

## User decisions

Answers to research questions, 2026-10-30. The user accepted the proposed options.

1. **Passage** we re-stitch it, preserving its appearance (user confirmed 2026-10-30: "Sew the pass"). The dark passage at the gate that hides the joint, do not do.
2. **Abandoned mine** — second entrance to the Valley - connected by a real tunnel (quote by 2026-10-30 user, replaces the previous "answer hidden teleport"). Its entry and exit points diverge from the valley's shift over the pass by ~250 m to Z, so the mine moves are extended under the mountains by about 250 m until the exit in the valley. The tunnel is built in the spirit of the mine itself: the rod, the rails, the darkness.
3. **jorkendar** it is located separately, no closer than 1,3 km east of Khorinis. Adanos portal – teleport without loading (screen user confirmed 2026-10-30).
4. **Every character is one** (2026-10-30 user update replaces the previous "answer double is only visible in its region"). Original duplicates by worlds and chapters (`DIEGOOW`/`DIEGONW`, `GORNOW`/`GORNDJG`/`GORNNW_*`, 37 Instances `*_NW`) becomes one person who crosses regions. Details - below, in step 2.
5. **Procedure:** first streaming Khorinis, it is already (coming user confirmed 2026-10-30). We do not make the prototype of "three worlds loaded at once".
6. **The far-flung panoramas remain, but optimized** (2026-10-30 replaces the previous answer "Fog and 1 km until, HLOD later"). Views from towers, passes and shores are not cut by fog or distance for the sake of speed. The far-range plan is drawn by a cheap view (HLOD), not a complete mess and all objects. So HLOD is stepping in 1.
7. **NPC far away, live in world** (2026-10-30 user clarification replaces the "previous answer jumping over the schedule"). When the player cannot see, the world becomes as simplified as possible, but the logic of life remains the same. NPC they don't teleport to their routines: they walk on a network of paths, work, eat, sleep, fight and die by the same rules, except without modeling, animation and physics.

Irdorat remains a separate world, there they sail on a ship. Degradability in the future – hybrid: the original mesh until the place was hit, local SDF for funnels, pre-cut buildings. Streaming solutions should not close this path: a piece of 64 m remains a unit that can be rebuilt.

## Static component storage

[StaticObjects](../Jivat/common/world/staticobjects.cpp) groups model and collision
descriptors by value for the lifetime of the world. The registration owns its key
and two references. Each reference keeps its own layer override policy. A scene
swap selects another immutable descriptor for that placement. Variants with
different wind, decal or mass properties stay distinct. The temporary row lookup
lasts only for one catalogue install. GPU resources and physics shapes still
retire independently.

[WorldView](../Jivat/common/graphics/worldview_visuals.cpp) queues the cell key.
Publication walks the current dense array of visuals. Removing an entry moves
the tail into its slot and updates the index for the moved key. Moving the C++
owner replaces the pointer in that slot. Empty cells cancel pending work.
Only stable identities cross a save or package boundary. All indices are local
to the view. This is automatic with landscape streaming. Use
`JIVAT_STREAMING=0` for resident views. Unique descriptors stay until world
exit, so scenes with mostly unique assets benefit less from sharing.

Check descriptor variants, independent overrides and page retirement with
`gothic-world-catalogue-contract`, queued compaction with `gothic-mesh-gltf-test`
and restored ownership and transforms with `gothic-worlddata-contract`.

## Predictive reads

[World](../Jivat/common/world/worldphysics.cpp) samples each player's horizontal displacement over the previous completed step. It projects 800 ms ahead, capped at one 64 m cell. Jumps over 50 m reset the direction. When the player can reach a seam within 1.6 seconds, the forecast uses that longer horizon along the current heading, still capped at 64 m. SDK links use the signed crossing direction. Paired worlds compare the current and projected regions. An approached or stationary portal within 30 m takes precedence. SDK endpoints work in either direction in the entry map's frame. Joined games use enabled triggers and their actual destination waypoints. Activation and teleport readiness stay with the transfer.

[TerrainWindow](../Jivat/common/physics/terrainwindow.cpp) spends spare page capacity on this union after walking. One reader can fetch ahead. A walking request takes over matching reads. Already started reads for later steps can stay in the space left after reserving both the current and incoming windows. The next forecast drops obsolete pages and admits new work after publication. Turning away or dropping the last observer removes demand on the next step. Prediction never publishes collision. Budget pressure or an explicit transfer can still evict unrelated predictions. The local view also offers these cells to the existing static model queue without changing residency. This follows the moving window automatically, with no separate switch.

Check `prefetch_reads` and `prefetch_hits` in the physics window probe. Hits include in-flight reads. Run `gothic-worldcollision-chunks-contract --d4`, `gothic-chunkresidency-contract`, `gothic-world-npccells-contract` and `sdk-region-seam`.

## Animation sound prefetch

Before the parallel NPC pass, [WorldObjects](../Jivat/common/world/worldobjects_animation.cpp) checks one eighth of the active dispatch set per frame. Within 7 m of the normal listening boundary, [NPCs](../Jivat/common/world/objects/npc_output.cpp) preview the next 350 ms of active layers through the existing sound event traversal. The preview uses the current ground material. It cannot play sounds, reserve voices or advance the playback cursor.

The host submits one group of up to eight uncached WAV or scripted variant reads at a time. [SoundFx](../Jivat/common/sound/soundfx.cpp) resolves providers on the caller, decodes copied inputs in the background and inserts samples into the existing 16 MiB, 256-entry LRU. The real event still checks range, slots and playable variants and makes the random choice. A late prediction falls back to the regular load and can duplicate an in-flight read. [Resources](../Jivat/common/resources_media.cpp) keeps the VOB preparation slot separate and releases the shared resource lock before file reads and decoding.

There is no independent player switch. Content census runs skip prediction to preserve the record of actual reads. With `JIVAT_LOADPROBE=1`, compare `warmed` (predicted insertions) and `used` (first subsequent cache hits) in `[sound-cache]`. Hits include variant validation. Changed animation layers, ground or direction can invalidate a prediction. Check the asset and base audio contracts and the Khorinis route below.

## Streaming resource timings

[MainWindow](../Jivat/common/mainwindow.cpp) advances the world whenever at least one whole millisecond has elapsed, as in [#3349](https://github.com/kaifaty/GothicAI/pull/3349). Deterministic benchmarks use their fixed step. The earlier 5 ms sleep experiment below is not active.

[NpcSimTick](../Jivat/common/world/npcsimtick.cpp) tests the age of the latest scheduled step against the frame duration. A deferred simplified NPC reuses its eligibility for idle parking unless a Society callback could have changed it. Tick periods and accumulated time are unchanged.

Landscape packing workers resolve the material for each submesh of a streamed cell or far tile in the same texture-tail mode used at publication. The packed result owns the ordered material list until publication or cancellation. Synchronous loads still resolve materials inline. Page allocation, draw registration, texture demand and seam swaps stay on the publishing thread. This shifts CPU work and may load texture metadata for cancelled jobs. There is no separate runtime switch.

To investigate NPC spikes, compare `animation_npc_pass_ns` with `animation_dispatch_ns` around the parallel loop. For a single dispatch with updates, subtract `npc_update_last_ns` from `animation_dispatch_last_ns` to bound the tail after the last timed update. This includes remaining callback work and scheduling. `npc_update_max_ns` is the longest individual update. The `npc_update`, `npc_sfx`, `npc_pfx` and `sound_buffer_load` zones sum overlapping worker intervals. The last zone measures [sound cache misses](../Jivat/common/sound/soundfx.cpp) across the frame, including resource lock acquisition, reads and decoding. Sound events still run with audio output disabled.

Use a frame-profile build and [the Khorinis route](../scripts/bench/streaming-physics-khorinis.bench). Set `JIVAT_FRAME_PROFILE` to an output CSV and enable `JIVAT_LOADPROBE=1` for the terrain counters. Leave the profiler unset to disable capture. Keep ordinary running separate from the forced 20 m/s route.

- [Landscape cells and tiles](../Jivat/common/graphics/worldview_landscape.cpp) use `land_publish_ns` and `land_release_ns`. A tile replacement ends publication before releasing the old cells.
- [Visual cells](../Jivat/common/graphics/worldview_visuals.cpp) use `vob_publish_ns` and `vob_release_ns`. These CPU intervals include resumable work and batch activation. A call may process multiple objects or yield before creating one. Count completed objects with `streaming.csv`.
- `recycle_ns` covers the frame's CPU cleanup after the fence, including unrelated objects. A release can defer destruction.
- `fence_poll_ns` covers the blocking wait before reusing a frame slot. In Vulkan, `vk_frame_wait_ns` measures the driver wait and `vk_frame_retire_ns` covers reacquiring the timeline lock and retiring completed submissions. The initial lookup and already-complete fast path belong only to the outer interval. Other threads' uploads are excluded from these nested timings.
- Compare `npc_simplified_tick_ns` with `npc_simplified_ticked`, `npc_simplified_deferred` and `npc_simplified_max_ns`. The last counter measures the longest individual simplified NPC step in the frame. The tier interval also includes dispatch and eligibility checks.
- For a separate diagnostic capture, enable `JIVAT_GPU_PASSES=1` and `JIVAT_GLOBALS_PROFILE_MARKERS=1`. Inspect valid `Globals-*` intervals in the [GPU profile](performance.md). These cover scene-wide GPU updates. They can overlap and include updates unrelated to streaming. GPU frame time requires `gpu_done=1`. There is no dedicated GPU pass for destroying a resource.

## Component range reads

[ComponentStream](../Jivat/common/world/componentstream.cpp) shares a single decoded
job across subscribers to one source block. At the frame boundary it extends the
highest eligible request in both directions across contiguous blocks of the same
priority tier and file generation, within the read and memory budgets. A missing
request breaks the range. Separate lazy workers handle mandatory collision,
ordinary reads and CPU model preparation. The collision reserve applies to file
demand even for nearby views. Already scheduled cell work follows the normal
publication order. Each prediction has a consumer ID and deadline. Updating the
same consumer refreshes its ticket. Other consumers can cancel or expire
independently. The first actual demand takes over the read and retires all
prediction tickets for that component. A later prediction cannot pin it.

[ComponentStream](../Jivat/common/world/componentstream.cpp) serves support and collision before view work. A dense near cell can use the entire remaining deadline, including the time needed to release distant models. Every eighth ordinary pass reaching view work gives one admitted view, listener or animation ticket a turn before the near cells. The rotation finishes the current set of ticket numbers before including new arrivals. It shares the frame deadline and byte limits, skips speculative reads and never overrides a forced near update. An unfinished callback can run only once in the pass. There is no separate switch. Progress still requires time after mandatory work and enough space for the requested block. Check `PROBE component_queue` in `gothic-world-catalogue-contract`.

[Archive reads](../sdk/content/native/common/worldentityarchive.cpp) use independent offsets
and at most 1 MiB per transfer. A short response can only supply fully received,
CRC-checked blocks. Removing the last subscriber cancels that block. The owner
checks the world epoch and subscription before publication. Shutdown drains
workers before reporting totals. Each reader retains one reusable encoded buffer.
Its capacity is at most half the stream byte limit because the reservation also
charges decoded storage. Idle buffers yield to new reservations and world changes.
Device fences can keep decoded data alive without pinning a buffer or file.

**Encoding.** WCA1 archives and WCL1 layers store independent raw records.
The footer magic selects the format. There is no per-block codec byte or switch.
The reader rejects unknown formats, unequal stored and decoded lengths, and
records larger than 256 MiB before allocating a payload. It checks the directory
CRC32 and each requested block's CRC32. A stream job reserves twice the block
length plus one `Entry` per owner for the input and decoded data.
The [codec comparison](https://github.com/kaifaty/GothicAI/issues/2870)
found insufficient latency savings to justify compressed blocks.

**Checks and limits.** The world catalogue contract covers sharing, cancellation,
split frame budgets, CRC failure, short reads and delayed completion across worlds.
The process accepts up to 128 simultaneous component file handles, including
temporary loose reads. Exhaustion fails explicitly to avoid reopening a different
generation by name. Batching follows component streaming automatically.
`JIVAT_LOADPROBE=1` reports requests, transfers, cancelled bytes and publication
samples. In game, sound uses this file queue. Prepared mesh and terrain callbacks
are separate from file reads.

## Offline component slots

The standalone [simulation](../Jivat/common/world/entityslot.cpp) saves a WECS v7
manifest in `world-components/slot_N.wcs`. Copy it together with its private
`slot_N.wcs.regions` directory. Access a slot from one process at a time.
The manifest pins the edition, gameplay packages and world dependencies,
inventory, clock, counters and one SHA-256 digest and size per world. On restore,
world and source key order reproduce the base IDs. Each block contains changes
relative to that base, removals, new objects, mechanism phases and pending events.
A carried pickup retains its item UID and source catalogue. Pickups with world-local
behavior cannot be dropped in a different world.

A save verifies new blocks before replacing the manifest, then reclaims obsolete
blocks. Each block stands alone. No incremental chain or migration from v6 is
supported. An OS lock protects publication. If the writer dies, the next save
discards incomplete staging files. The offline simulation still builds the full
logical roster.

## Installed slots and portable exports

The game saves active state and global data in `world-components/save_slot_N.sav`.
Each parked world has a `worlds/<world>.zip.ref` entry containing the 64 lowercase
ASCII hex digits of its block SHA-256. The matching ZIP block lives in
`save_slot_N.sav.regions/<digest>`. Keep these together. Save from one process
at a time and finish writing before copying. The slot browser checks presence
and the game verifies checksums before releasing the running session.
Publication replaces the manifest only after verifying the blocks. A successful
commit removes obsolete blocks from that slot's private directory.

To transfer a single file, run the [exporter](../scripts/export_save.py) with
Python 3.10+ and a new output path on a filesystem with hard links.

```sh
python3 scripts/export_save.py world-components/save_slot_1.sav portable.sav
```

Copy the result to an unused slot name on the destination. It loads as a
self-contained RPG v65 archive with the same base and package requirements.
The next ordinary save writes regional blocks again. Portal rollback and
in-memory checkpoints stay self-contained.

[WorldStateStorage](../Jivat/common/game/worldstatestorage.cpp) keeps each visited
world as one compressed ZIP member. A paired story region retains one shared
snapshot. On load the engine checks the outer checksum and opens each inner
world record in turn before retaining it. Only the destination is restored into
live objects. Repeated installed saves reuse unchanged blocks.
A portable ZIP64 input is repacked once when entering the ZIP32 cache.
The active world still uses a full snapshot.
Neither format has a runtime switch. Run `gothic-worlddata-contract` against
a prepared base to exercise both codecs.

## Plan and log

### Vulkan buffer placement (2027-01-01)

Four Khorinis traces opened a fourth 128 MiB page despite 40–53 MiB free across three pages. The triggering requests came from landscape vertices or visible clusters. Replaying the same lifetimes oldest first fit in three pages. Check placement with `gothic-taa-test` and compare load probes, process CPU and frame tails on both walking and forced travel routes.

2027-01-01 — [S7](https://github.com/kaifaty/GothicAI/issues/3230) separates player crossings from page residency. Network notification routing and party policy remain outside these events.

2027-01-01 — [S3](https://github.com/kaifaty/GothicAI/issues/3226) memory follow-up on the two pairs below. In A16 and B14, Vulkan allocations were 459 MiB at the first frame and 1,132.1 versus 1,258.0 MiB at the ten-second pipeline probe. Live textures were 66.4 MiB in both. At the end of forced travel the gap was 127.84 MiB. Two earlier runs of the same control executable (B3 and B5 in the sound experiment) differed by 127.64 MiB at that point. This is consistent with the allocator's 128 MiB page size. The totals include memory held for reuse and do not establish which allocation occupied the page. A repeated-route plateau still needs verification.

2027-01-01 — The second Windows pair used the same binaries in reverse order. B14 (`1fbb45a88`, 9.97% maximum background CPU) and A16 (`d388c8024`, 9.31%) qualified. B13 and A15 exceeded 10%. Forced movement frame p99 fell from 8.85 to 7.61 ms, with 23/5,595 intervals over 8.33 ms versus 152/5,718. Mean frame time rose from 5.55 to 5.67 ms. Running p99 was 6.67 ms in A16 and 6.69 ms in B14. Peak working set rose from 1,339 to 1,343 MiB and peak private bytes from 2,733 to 2,864 MiB. Both runs completed 634.61 m without physics stalls or missing near visuals. The Windows standalone island passed 835 assertions and 900 frames with no forbidden paths. These measurements predate integration of #3349 and do not establish performance of the combined build.

2027-01-01 — [S3](https://github.com/kaifaty/GothicAI/issues/3226) compared frame pacing and simplified NPC scheduling with `d388c8024` on the same Windows Khorinis route below. In the previous B3 and B5 traces, 307/323 and 137/163 forced intervals over 8.33 ms followed a zero-step frame. The new build waits for the next permitted simulation step instead of submitting another scene during that gap.

Two quiet reservations, 12 launches. Background CPU exceeded 10% in the first ten. The second reservation required 12 idle samples below 4.5% CPU. Only A11 and B12 qualified, with peak background CPU of 8.95% and 9.11%. This is one pair and cannot establish a repeatable gain.

| Metric (ms unless noted) | A11 control | B12 paced |
|---|---:|---:|
| Running frame mean / p99 | 5.72 / 6.94 | 5.72 / 6.74 |
| Forced frame mean / p95 / p99 | 5.56 / 8.03 / 8.87 | 5.69 / 6.84 / 7.64 |
| Forced intervals over 8.33 ms with slot history | 158 / 5,704 | 40 / 5,579 |
| Forced frame slot wait p99 | 3.48 | 1.12 |
| Forced GPU p99 | 5.27 | 5.29 |
| Forced simplified NPC tier p99 / max | 1.09 / 1.72 | 1.05 / 5.00 |
| Forced animation pass max | 2.94 | 2.81 |
| Running / forced synchronous audio sums | 3.38 / 2.92 | 3.43 / 2.99 |
| Peak working set / private MiB | 1,351 / 2,863 | 1,335 / 2,850 |

The slot comparison requires two earlier submissions and a following timestamp in the segment. A11 had 344 zero-step frames in that sample, followed by 131 over-budget intervals. B12 had none. B12 waited for the simulation deadline 412 times during forced travel (mean 1.53 ms). Vulkan driver wait p99 was 1.09 ms and retirement p99 was 0.041 ms. Smoother intervals cost some mean throughput. GPU work per frame stayed similar. One simplified NPC step reached 4.23 ms, so the tier still needs investigation. Both runs completed 634.61 m with both neighbours, no world reloads, 89 terrain publications, 87 releases, 289 hits from 482 predicted reads, zero missing near visuals and zero physics stalls.

2027-01-01 — [S3](https://github.com/kaifaty/GothicAI/issues/3226) tested [animation sound prefetch](#animation-sound-prefetch) against `048e0ff5f` on the same Khorinis route and Windows settings below. One quiet reservation, six processes. A1 and B4 exceeded 10% background CPU. The four accepted runs appear in execution order. Both builds recorded sound timers. Playback output was disabled while events and decoding remained active.

| Metric (ms unless noted) | A2 control | B3 prefetch | B5 prefetch | A6 control |
|---|---:|---:|---:|---:|
| Running synchronous buffer load sum | 10.40 | 3.32 | 3.44 | 10.11 |
| Running NPC pass max | 3.96 | 1.97 | 2.73 | 3.88 |
| Running frame p99 | 7.11 | 8.62 | 6.48 | 6.55 |
| Forced synchronous buffer load sum | 41.35 | 2.63 | 3.21 | 26.57 |
| Forced frames with synchronous loads | 27 | 9 | 10 | 25 |
| Forced NPC pass p99 / max | 2.62 / 7.57 | 1.72 / 1.98 | 2.61 / 2.85 | 2.68 / 5.21 |
| Forced terrain publish p95 | 2.29 | 2.35 | 2.26 | 2.30 |
| Forced frame p95 / p99 | 7.96 / 8.86 | 8.36 / 9.04 | 7.99 / 8.88 | 7.90 / 8.83 |
| Peak decoded cache (MiB) | 11.71 | 14.34 | 14.52 | 11.19 |
| Peak working set (MiB) | 1,324 | 1,342 | 1,346 | 1,343 |

The synchronous sums include all cache misses in each segment and exclude background work. Both B runs kept the worst NPC pass below 3 ms, down from 6.68 and 7.16 ms in the previous series. Cache hits consumed 70 of 93 and 73 of 97 predicted buffers, including variant validation. No cache eviction or bypass occurred. Every accepted run finished 634.61 m with 89 terrain publications, 87 releases, zero missing near visuals and zero physics stalls. Forced frame p99 still exceeded 8.33 ms. The two pairs establish a reduction in synchronous audio work but do not establish an overall frame time improvement.

In B3, 323 of 6,226 forced frame intervals exceeded 8.33 ms. The longest interval (23.19 ms) included 17.96 ms in the simplified NPC simulation tick. In B5, 163 of 5,750 exceeded budget. The longest interval (13.71 ms) included 8.17 ms of bench processing. Controls had 155 of 5,753 and 140 of 5,736 over budget. On these slow frames median fence polling took 3.31–3.49 ms across all four runs. Animation time outside the NPC pass, including prediction, was 0.195–0.196 ms at p99 versus 0.176–0.178 ms in the controls. Next, isolate the simplified simulation tick and fence waits while retaining the reduced synchronous sound cost.

2027-01-01 — [S3](https://github.com/kaifaty/GothicAI/issues/3226) moved terrain material resolution to the packing workers and added [NPC timing probes](#streaming-resource-timings). Repeated the Windows route below with the same base, settings, profiler and idle criteria. Control A used `32d266b45`. B included the new probes, so small changes in frame timing also include instrumentation overhead. Five attempts exceeded 10% background CPU and were excluded.

| Metric (ms unless noted) | A3 | B5 | B7 |
|---|---:|---:|---:|
| Running frame p95 / p99 | 6.26 / 6.67 | 6.28 / 6.70 | 6.30 / 6.66 |
| Forced frame p95 / p99 | 7.94 / 8.84 | 7.84 / 8.84 | 7.86 / 8.78 |
| Forced NPC pass p99 / max | 2.71 / 7.28 | 2.71 / 6.68 | 2.73 / 7.16 |
| Forced terrain publish p95 | 2.386 | 2.205 | 2.204 |
| Forced terrain publish total | 42.72 | 37.92 | 39.23 |
| Forced terrain release p95 | 0.320 | 0.325 | 0.323 |
| Forced GPU p95 | 4.68 | 4.72 | 4.69 |
| Peak working set (MiB) | 1,345 | 1,326 | 1,341 |

Both B runs also improved on the previous 2.42 ms publication p95. Each accepted forced segment published 89 terrain cells and released 87. No near visuals were missing. The final probes showed 482 prefetch reads, 289 hits and zero stalls. Keep worker preparation for the reduction in publication time. The frame p99 still exceeds 8.33 ms on forced movement.

On the longest NPC passes in B5 and B7, the slowest individual update took 6.46 and 6.37 ms, animation sound events summed to 6.40 and 6.31 ms, and sound buffer loads summed to 6.35 and 6.24 ms. Only 0.018 and 0.011 ms remained after the last update. A 32.61 ms pass with 31.55 ms of buffer loading appeared in an excluded run. The large spike needs confirmation under clean conditions. The [sound effect cache](../Jivat/common/sound/soundfx.cpp) validates variants synchronously, including reads and decoding under the resource lock. Next, measure lock wait separately and prepare upcoming animation sounds without changing playback timing, random selection or cache bounds.

2027-01-01 — [S3](https://github.com/kaifaty/GothicAI/issues/3226) measured [resource timings](#streaming-resource-timings) on Windows with an RTX 3080, Vulkan at 800×600, four physics threads, automatic NPC tiers, sound, music and external AI off. Use the linked route with seed 73030. Each process loaded Khorinis once with both neighbouring regions. A dedicated reservation required 12 consecutive three-second probes below 6% CPU and either below 10% GPU or P8 at up to 25 W, with no competing game or build. Discarded the first run at 24.03% background CPU. The next two peaked at 7.16% and 7.47% against a 10% cutoff.

Times in ms, one column per accepted ordinary capture. Frame intervals use consecutive submitted frame starts within a segment. CPU cell statistics include only frames with calls to the specified operation, summed per frame. GPU times cover the graphics queue.

| Metric | Run 1 | Run 2 |
|---|---:|---:|
| Running, frame p95 / p99 | 8.30 / 8.70 | 6.11 / 6.57 |
| Running, cell CPU p95 (9 frames each) | 0.191 | 0.157 |
| Running, GPU p95 | 4.18 | 4.12 |
| Forced, frame p95 / p99 | 8.33 / 9.01 | 7.96 / 8.83 |
| Forced, terrain publish CPU p95 (27 frames each) | 2.417 | 2.423 |
| Forced, terrain release CPU p95 (12 frames each) | 0.319 | 0.311 |
| Forced, visual publish CPU p95 (12 frames each) | 0.190 | 0.187 |
| Forced, visual release CPU p95 (57 / 55 frames) | 0.220 | 0.213 |
| Forced, recycle CPU p95 / max, all frames | 0.0008 / 2.685 | 0.0009 / 2.363 |
| Forced, GPU p95 with / without cell work | 6.70 / 4.44 | 6.68 / 4.64 |

Both runs released one terrain cell and 154 visuals while running, then published 89 terrain cells and released 87 cells and 1,240 visuals at 20 m/s. Neither segment recorded new visual creations, pending visuals or missing near visuals. Visual publication therefore measures processing already warm cells. Peak retired page storage reached 4,113,408 bytes on the forced route. Peak process working sets were 1,357 and 1,348 MiB. Both final physics probes reported 482 prefetch reads, 289 hits, one cancellation and zero stalls. The two repositionings and settlement periods are outside the timed segments.

The separate GPU marker capture peaked at 8.97% background CPU. Join valid GPU samples to the forced segment by `attempt`, grouping by the four nonzero CPU call counts. Each row gives p95 in ms, except for the two release-only terrain frames where it gives maxima. The graphics column includes rendering the whole scene. The sample groups differ in view and workload, so their differences cannot isolate driver retirement cost.

| Cell work | Frames | Graphics | Clusters | Instances | Draw commands | Buckets |
|---|---:|---:|---:|---:|---:|---:|
| Terrain publish | 17 | 7.405 | 0.026 | 0.035 | 0.005 | 0.016 |
| Terrain publish and release | 10 | 6.108 | 0.022 | 0.033 | 0.004 | 0.030 |
| Terrain release, max | 2 | 4.734 | 0.001 | 0.027 | 0.000 | 0.016 |
| Visual publish | 12 | 4.313 | <0.001 | 0.039 | 0.001 | 0.001 |
| Visual release | 56 | 5.652 | 0.001 | 0.043 | 0.001 | 0.017 |
| None | 5,600 | 4.700 | 0.001 | 0.042 | 0.001 | 0.001 |

Both ordinary runs completed the same 634.61 m forced route. Their longest submitted frame intervals (27.76 and 43.16 ms) included 23.75 and 39.25 ms in `animation_npc_pass`. The diagnostic run reproduced this pattern (21.49 of 24.67 ms). The longest running intervals included 7.98 and 8.31 ms in the bench itself. Next, separate NPC worker execution from waiting at the animation join and recheck terrain publication against the same route. These samples cover warm traversal and leave cold visual creation and isolated device memory retirement unmeasured.

2026-12-31 — [S3](https://github.com/kaifaty/GothicAI/issues/3226) tested [queue progress](#component-range-reads) and shared terrain under repeated player joins and departures. Saturating each frame with near work previously left both far callbacks at zero after 40 passes. With rotation the same 40 passes served the far cell three times and the release twice, with 40 collision and 40 near calls. Adding an asynchronous listener took one read and reached publication. Both callbacks got two turns in 48 passes.

For `PROBE terrain_players` run `gothic-worldcollision-chunks-contract --d4`. Two pairs of demands share two zones, dropping to three, two and one consumer. Two warmups and 12 measured rounds used a hard limit of 14 blocks (24,752 bytes). Each round read the seven returning blocks exactly once. Across the 12 rounds that was 84 reads and 148,512 bytes. At home the same seven blocks held 12,376 reserved bytes, 12,320 decoded bytes and 16,184 bytes of collision shapes. These are separate counters, not total process memory.

In one offscreen process with `JIVAT_LOADPROBE=1`, run the [Meadow scenario](../sdk/v4/regions.md) with the long holds below. Append five more round trips without repositioning. For each leg face X 2 and Z 26,000 outbound or 12,000 returning. Wait 400 ms, start a new metrics-only segment, wait 100 ms, hold forward for 33,000 ms, release, wait 250 ms and stop recording. Compare the last physics sample before each return segment ends.

All 12 legs crossed Z 19,200 on supported ground. The first round matched the previous 72 promotions and 292,036 bytes. Each subsequent round added 96 reads and 96,396 bytes. All 552 speculative reads were promoted. No terrain stalls occurred. The largest pending batch held 156 blocks. Peak reserved page bytes stayed at 219,980 and the surface pair at 3,254,376 bytes. At each return the decoded blocks occupied 148,952 bytes. Process RSS at return was 542.32, 542.79, 543.07, 543.23, 543.05 and 543.05 MiB. This is a short single-player plateau observation. The four-consumer fixture tests shared terrain separately. Neither run measures GPU retirement cost or rules out slower growth.

2026-12-31 — [S3](https://github.com/kaifaty/GothicAI/issues/3226) limited seam prediction by speed and preserved started reads across walking window changes. The D4 contract now passes through an intermediate window that consumes only part of the forecast. It checks that the remaining blocks are reused without a second read.

Offscreen Meadow with `JIVAT_LOADPROBE=1`, compared with `d069c097d`. Use `sdk-region-seam` unchanged for short and extend the two forward holds to 16,500 and 33,000 ms for long. Each row compares one completed run per version. A GPU interruption was excluded.

| Route | Forecast reads | Promoted reads | Total block reads | Terrain bytes read | Matching XYZ samples |
| --- | ---: | ---: | ---: | ---: | ---: |
| Short | 48 → 0 | 0 → 0 | 264 → 216 | 267,332 → 219,980 | 136/136 |
| Long | 192 → 72 | 72 → 72 | 408 → 288 | 410,756 → 292,036 | 1,507/1,507 |

All four runs recorded zero terrain stalls, 219,980 peak reserved page bytes and 3,254,376 peak surface pair bytes. These counters cover terrain only. The routes do not establish frame-time gains or prediction accuracy for other worlds.

2026-12-31 — [S3](https://github.com/kaifaty/GothicAI/issues/3226) added [predictive reads](#predictive-reads) to the walking window and static model preparation. The Meadow contract covers both directions at the seam, the offset island gate and turning away before transfer.

In the offscreen Meadow run, `sdk-region-seam` crossed and returned in 59 and 77 samples with zero terrain stalls. The player turned back before needing any of 48 speculative reads. With only the forward holds extended to 16,500 and 33,000 ms, the route went from Z 19,000 to 24,692 and back to 13,307 cm. The window took over 72 of 192 speculative reads with zero stalls. The next experiment should track unused reads across the seam and avoid dropping still-relevant blocks on window changes. These are functional probes, not a frame-time comparison.

2026-12-31 — [S3](https://github.com/kaifaty/GothicAI/issues/3226) starts with independent prediction tickets in the existing component queue. Run `gothic-world-catalogue-contract` to check shared reads, expiry, cancellation and promotion. No new switch. Route and portal prediction are not wired into gameplay yet.

2026-12-31 — SDK peers share the landscape renderer with the stock regions. The [Meadow contract](../Jivat/tests/world_npccells_contract.cpp) also exercises host and guest input bindings, including a guest reconnect while the host is on Ridge.

2026-12-31 — The Meadow contract walks across the Ridge seam and back in local and server sessions. It checks floor contact, player identity, elapsed time and a Luau closure counter.

2026-12-31 — [S2](https://github.com/kaifaty/GothicAI/issues/3225) starts with shared catalogue loading and prepared headless physics in the [Meadow contract](../Jivat/tests/world_npccells_contract.cpp).

2026-12-30 — [S0 regional baseline](../reports/engine/2026-10-seamless-world/s0.md) records active paths by mode, route fixtures, investigation thresholds and the first measurements on merged main.

2026-12-31 — [Only the changed buckets](../reports/performance/2026-12-30-chunk-frame-peaks/README.md#only-the-changed-buckets-2959) (#2959): a publication no longer packs every bucket again or compares whole texture arrays.

2026-12-30 — [Frame peaks at chunk borders](../reports/performance/2026-12-30-chunk-frame-peaks/README.md) (#2387): publication no longer waits for a fence, replaces whole GPU tables or resizes the texture arrays.

2026-12-30 — [Stage 21.2](https://github.com/kaifaty/GothicAI/issues/3300) added indexed base animation blocks and a shared pose cache with cancellation on world and package changes.

2026-12-30 — Removed the separate physics override. Joined mainland maps require matching ore trail catalogues and always include navigation and regional events. Regional record v4 replaces the two-byte and v1–v3 records. Loading no longer lowers Jharkendar or rebuilds missing regional rooms and routines. The regional running scenarios check the moving window and `check-world-npccells` exercises both resident and prepared server terrain.

2026-12-30 — [Stage 21.1](https://github.com/kaifaty/GothicAI/issues/3299) introduced the offline dependency graph, versioned resource keys and immutable mesh blocks for the converter and Mod Kit.

2026-12-29 — [Stage 20.8](https://github.com/kaifaty/GothicAI/issues/3212) added a portal before the regional save and restore check. The original departure view could query an unloaded cell.

2026-12-29 — [Stage 20.7](https://github.com/kaifaty/GothicAI/issues/2871)
added [incremental component conversion](asset-migration-converter.md#incremental-component-conversion)
for installation imports and standalone worlds.

2026-12-29 — [Stage 20.6](https://github.com/kaifaty/GothicAI/issues/2870)
retained raw records after comparing cold and warm publication latency.
The [measurement log](../reports/engine/2026-12-20-world-components/implementation.md#206-стоимость-сжатия-блоков-компонентов)
covers linear and random access.

2026-12-29 — [Stage 20.5](https://github.com/kaifaty/GothicAI/issues/2869)
introduced offline regional deltas, cross-world pickup identity and ZIP integrity
checks. Installed RPG slots now reuse separate visited-world ZIP blocks and
[export a single portable archive](#installed-slots-and-portable-exports).

2026-12-28 — [Stage 20.4](https://github.com/kaifaty/GothicAI/issues/2868) introduced
[shared descriptors and dense visual cells](#static-component-storage). A Linux
allocation probe used the 12,386 static registrations of NEWWORLD and ten copies
with distinct placement keys. Across 17,989 asset references the source had 310
names but 412 model and 236 collision variants. Allocator capacity per registration
fell from 271.5 to 134.2 bytes at original density and 128.6 bytes at tenfold
density. Storing separate full descriptors behind a dense index cost 284.8 and
286.8 bytes respectively. These figures cover registration containers and owned
strings, excluding the source catalogue, models, shapes and allocator metadata.

2026-12-28 — [Stage 20.3](https://github.com/kaifaty/GothicAI/issues/2867) introduced [component range reads](#component-range-reads) and bounded buffer reuse.

2026-12-28 — [Stage 20.2](https://github.com/kaifaty/GothicAI/issues/2866) added indexed component archives and validated package layers. The world catalogue and world base contracts check range isolation, damaged records and round trips.

2026-12-28 — [Offline preparation #2907](https://github.com/kaifaty/GothicAI/issues/2907) moved world cooking into Jivat tools and added `prepare` for installations with a complete base and no original game files.

2026-12-28 — [Import compatibility #2906](https://github.com/kaifaty/GothicAI/issues/2906) ties the archive and mesh tags to a single packing revision. Existing GPA1 and GPM1 data retain the same tags.

2026-12-29 — Added the [shared ocean](../reports/engine/2026-10-seamless-world/README.md#shared-ocean) and a swimming route independent of the portal.

2026-12-28 — Joined the portal destination to the shared terrain and versioned the regional visit record.

2026-12-27 — Added [Jharkendar portal travel](../reports/engine/2026-10-seamless-world/README.md#jharkendar-portal) and fresh-process return coverage.

2026-12-27 — [Walking recovery](../reports/engine/2026-12-20-world-components/implementation.md#walking-recovery). Run `gothic-worldcollision-chunks-contract --d4` to check failed page reads, corrupt geometry, budget limits and re-entry after repair.

2026-12-27 — [Level changes during terrain reads](../reports/engine/2026-12-20-world-components/implementation.md#terrain-level-change). The D4 contract holds a read until cancellation. The headless runner now completes native level loading before sampling the next world.

2026-12-27 — The [D4 contract](../Jivat/tests/worldcollision_chunks_contract.cpp) checks a walking retry, persistent failure and cancellation during a read. Run `gothic-worldcollision-chunks-contract --d4` without game data.

2026-12-27 — [PR #2766](https://github.com/kaifaty/GothicAI/pull/2766) enables automatic pairing for compatible content. [Protocol v69](protocol.md#game--server) reports crossings without restarting the server session. The neighbouring region uses collision data for water detection. Current vectors still come from the starting map.

2026-12-26 — The ranged handoff checks the departing archer and requires exactly one impact before Society takes control. The scripted exchange reserves both participants against concurrent far strikes.

2026-12-26 — [Seam matrix control](../reports/engine/2026-12-18-physics-streaming/stage-1.md#поправка-контроля-26-декабря-2026). The control box on the uncut mesh sank on internal edges and failed the return matrix on Linux. The control now uses the same edge filter as chunked terrain. Tolerances are unchanged.

2026-12-27 — [Automatic regional streaming](../reports/engine/2026-10-seamless-world/README.md#automatic-regional-streaming) selects the paired maps for compatible new sessions. Existing single-region saves retain their own objects and story state. The landscape update skips empty publication queues and redundant tile cancellation.

2026-12-25 — [Texture demand by cell and material](../reports/engine/2026-12-20-world-components/implementation.md#component-cell-demand) groups additions, removals and mip changes under one resource lock per batch.

2026-12-25 — [Static draws and texture owners](../reports/engine/2026-12-20-world-components/implementation.md#component-texture-owners) reuse material lookups within batches and reduce queue updates when owners move or leave.

2026-12-25 — [Vulkan mesh uploads](../reports/engine/2026-12-20-world-components/implementation.md#component-mesh-upload) batch geometry transfers and BLAS builds per static model.

2026-12-26 — [Stage 18](../reports/engine/2026-12-20-world-components/implementation.md#component-single-queue) removed the separate visual scheduler and object streaming switch.

2026-12-26 — Enabled independent object streaming by default for rendered imported worlds with landscape streaming.

2026-12-26 — [World preparation](../reports/engine/2026-12-20-world-components/implementation.md#component-world-install) adds a local terrain and D4 cache to normal installation.

2026-12-25 — [Launcher integration](../reports/engine/2026-12-20-world-components/implementation.md#component-packed-install) prepares and selects the local GPA1 archive by base fingerprint.

2026-12-25 — [Material preparation and DDS](../reports/engine/2026-12-20-world-components/implementation.md#component-publication-dds) share initial mip chains across static models in GPA1.

2026-12-24 — [First publication in Khorinis](../reports/engine/2026-12-20-world-components/implementation.md#component-publication-pages) profiles model creation and replaces relocation of live draws with paged storage.

2026-12-24 — [Stage 17.3](../reports/engine/2026-12-20-world-components/implementation.md#component-packed-cache) adds optional offline packing of native static meshes.

2026-12-24 — [Stages 17.1 and 17.2](../reports/engine/2026-12-20-world-components/implementation.md#component-static-batches) batch static instances and texture demand on camera jumps.

2026-12-24 — [First draws and camera cuts](../reports/engine/2026-12-20-world-components/implementation.md#component-first-draw) reuse packed meshes and draw commands. The existing camera coverage and memory limit still apply.

2026-12-23 — [Camera return](../reports/engine/2026-12-20-world-components/implementation.md#component-camera-return) reuses models around the hero after a camera cut. The view and physics still stream independently.

2026-12-23 — [Stage 16.2](../reports/engine/2026-12-20-world-components/implementation.md#component-retirement) added asynchronous model preparation and independent eviction of graphics and physics resources.

2026-12-23 — [Stage 16.1](../reports/engine/2026-12-20-world-components/implementation.md#component-meshes) moved static mesh creation to first camera demand. The stream can discard a decoded mesh to admit a catalogue read.

2026-12-23 — [Stage 15](../reports/engine/2026-12-20-world-components/implementation.md#component-queue) connected camera cells, collision transactions and attached models, lights, particles and voices to the active world's queue. The loading thread hands ownership back before the first rendered frame.

2026-12-23 — [Stage 14](../reports/engine/2026-12-20-world-components/implementation.md#component-runtime) moved native signal routes and component timers into one runtime for the active RPG world. The first client of its resource queue is positional audio.

2026-12-21 — The [Khorinis day and melee replay](../reports/engine/2026-12-20-world-components/stage-9.md) exposed a side probe aimed near the world origin and a lost strike during a lunge. Both side probe modes now use the same world destination. Logical actors retain support under static seats and can reach a post across an open portal.

2026-12-21 — [Stage 9](../reports/engine/2026-12-20-world-components/stage-9.md) keyed action links, resident bodies, projectiles, far combat and teleportation by actor ID. The transfer waits for required local views independently of background texture requests.

2026-12-21 — [Stage 8](../reports/engine/2026-12-20-world-components/stage-8.md) introduced WENT v6 pickups, WECS v5 inventory and RPG v62 keyed motion and fracture snapshots. Start a new game with the updated launcher and engine.

2026-12-21 — [Stage 7](../reports/engine/2026-12-20-world-components/stage-7.md) adds event-driven object behavior, atomic commands and named timers. The importer and SDK distinguish exact trigger IDs from shared handlers.

2026-12-21 — [Stage 6 save cutover](../reports/engine/2026-12-20-world-components/stage-6.md) moved all RPG slots to `world-components/`. The game and launcher accept only v61. Removed the old readers and duplicate mechanism state in the object tree.

2026-12-21 — [Stage 6 of world components](../reports/engine/2026-12-20-world-components/stage-6.md) adds persistent mechanism state, ordered signal routing, stable interaction queries and mover reversal within a segment.

2026-12-21 — [Stage 5 of world components](../reports/engine/2026-12-20-world-components/stage-5.md) separates camera demand from static collision and keeps a single body across cell boundaries.

2026-12-21 — [Stage 4 of world components](../reports/engine/2026-12-20-world-components/stage-4.md) uses listener demand to load and retire audio data independently of the view.

2026-12-21 — [Stage 3 of world components](../reports/engine/2026-12-20-world-components/stage-3.md) checks independent requests, delayed reads, support handoff and release after device use.

2026-12-21 — [Stage 2 of world components](../reports/engine/2026-12-20-world-components/stage-2.md) restores two logical worlds and ordered events on either side of a delivery tick.

2026-12-21 — [Stage 1 of world components](../reports/engine/2026-12-20-world-components/stage-1.md) adds stable placement keys, local parent transforms and separate component blocks to prepared worlds.
2026-12-22 — [Regional NPC cost](../reports/engine/2026-10-seamless-world/README.md#regional-npc-cost) fell from 2.01 to 0.82 ms/frame in joined Khorinis and 1.31 to 0.49 in the joined Valley for simplified ticks. The report covers the test camera fix, the second region's memory cost and repeated trips.

2026-12-21 — [Regional stage 9](../reports/engine/2026-10-seamless-world/README.md#regional-stage-9) fixed an NPC side probe aimed near the map origin and a missing material buffer in direct lighting. On Windows, eight controlled crossings on foot and a shared save passed. The forced 20 m/s mine exit failed. Across three clean runs per mode, joining the maps reduced Khorinis from 131 to 116 FPS and the Valley from 228 to 165 FPS. The pair remained opt-in at that stage.

2026-12-21 — [Regional stage 8](../reports/engine/2026-10-seamless-world/README.md#regional-stage-8) adds a versioned regional record, shared lookup on return from another map and replacement of a slot after the new archive closes. Checks include stage 7 saves, a reload at the boundary, a trip through Jharkendar and the stock single-map path.

2026-12-21 — [Regional stage 7](../reports/engine/2026-10-seamless-world/README.md#regional-stage-7) links story triggers, entry scripts, chapter transitions and the saved quest log. Check each region with `world-data story <ZEN>`. The Lobart scenarios used a Valley save after crossing into Khorinis. The native XP handler now runs the original journal check when the stock script calls for it.

2026-12-21 — [Regional stage 6](../reports/engine/2026-10-seamless-world/README.md#regional-stage-6) joins the NPC rosters and waynets. Use `world-data population` to check schedules, identity and cross-region paths.

2026-12-21 — [Regional stage 5](../reports/engine/2026-10-seamless-world/README.md#regional-stage-5) adds neighbouring objects and isolates their IDs and mover targets. Check the market and castle with `world-data neighbour`.

2026-12-21 — [Regional stage 4](../reports/engine/2026-10-seamless-world/README.md#regional-stage-4) extends the abandoned mine through the ridge. Check both directions with `world-check <ZEN> mine` and the older pair with its regular level change.

2026-12-21 — [Regional stage 3](../reports/engine/2026-10-seamless-world/README.md#regional-stage-3) cuts the two rear mountain shells and connects the tracks with a shared boundary. Verify both directions with normal forward input and `world-check <ZEN> trail`.

2026-12-21 — [Regional stage 2](../reports/engine/2026-10-seamless-world/README.md#regional-stage-2) streams Khorinis and the Valley together. Compare GPU cells and Jolt hits at the pass, at the market and after changing the active world.

2026-12-20 — [Regional stage 1](../reports/engine/2026-10-seamless-world/README.md#regional-stage-1) aligns the pass and indexes both source grids. The next step is to stream cells from both regions around a single focus.

2026-12-20 — [VOB sounds and frame spikes in Khorinis](../reports/engine/2026-12-18-physics-streaming/stage-9.md#звуки-vob-и-пики-времени-кадра). Compare main-thread sound loads on the same route and trace slow NPC updates and Vulkan pipeline creation separately.

2026-12-20 — [Windows working set during texture uploads](../reports/engine/2026-12-18-physics-streaming/stage-9.md#рабочий-набор-windows-при-загрузке-текстур). Isolate readback and upload page sizes, check the residency of mapped memory and reduce the minimum allocation for transfer-only uploads.

2026-12-20 — [Teleportation, WCB and Vulkan](../reports/engine/2026-12-18-physics-streaming/stage-9.md#телепортация-память-wcb-и-vulkan). Reproduce the delayed transfer, guard foot placement rays and release the cached source after publishing the landscape. Compare process peaks and trace Vulkan allocations separately.

2026-12-20 — [Terrain buffers and sound effects](../reports/engine/2026-12-18-physics-streaming/stage-9.md#буферы-участков-и-звуковой-кэш). Reuse retired geometry arrays and bound decoded PCM. Compare the same streamed route before and after the change.

2026-12-20 — [Enable physics streaming for compatible NEWWORLD gameplay](../reports/engine/2026-12-18-physics-streaming/stage-9.md#выбор-режима). Check the collision bundle and catalogue before enabling the window. Keep melee visibility checks inside current coverage. Use `JIVAT_PHYSICS_STREAMING=0` for the resident path. Process peaks, the following physics step and larger worlds still need work.

2026-12-20 — [NPC placement and smaller updates](../reports/engine/2026-12-18-physics-streaming/stage-9.md#расстановка-и-границы-объектов). Keep the whole roster physical through initial placement. Check coverage before sampling ground for a quiver during a teleport. Count both placement-only and surface changes in the publication timings.

2026-12-20 — [Stage 9 acceptance in Khorinis](../reports/engine/2026-12-18-physics-streaming/stage-9.md#повторная-приёмка-в-хоринисе-на-ryzen-win). Three paired runs with the default NPC policy compared frame times, collision data, process peaks and startup positions. Physics streaming stays opt-in.

2026-12-20 — [Memory across repeated Khorinis routes](../reports/engine/2026-12-18-physics-streaming/stage-9.md#проверка-удержания-памяти-в-хоринисе). Compare live Jolt and C++ allocations, sound buffers and Windows heap usage at the market after each return.

2026-12-19 — [Cloth preparation and process memory in Khorinis](../reports/engine/2026-12-18-physics-streaming/stage-9.md#подготовка-ткани-и-пики-памяти). Compare first activation and re-entry separately, then check frame and physics times on both legs of `streaming-flythrough`.

2026-12-19 — [Physics p99 during fast travel](../reports/engine/2026-12-18-physics-streaming/stage-9.md#дорогие-такты-физики-в-хоринисе). Check furniture waking across a stationary seam and compare physics and frame times separately on both legs of `streaming-flythrough`.

2026-12-19 — [AABB tree construction and active edges](../reports/engine/2026-12-18-physics-streaming/stage-9.md#дерево-aabb-и-активные-рёбра-jolt). Check the serialized shapes, seam matrices and NEWWORLD collision contract.

2026-12-19 — [Child mesh allocations](../reports/engine/2026-12-18-physics-streaming/stage-9.md#построение-дочерних-сеток). Check the seam matrices and NEWWORLD ray, query and navigation results with `gothic-physics-contract` and `gothic-worldcollision-chunks-contract`.

2026-12-21 — Saving before a [world change](../scripts/bench/water-bengar-streaming.bench) synchronizes deferred animations of distant NPCs. With physics streaming enabled, a quiver could request ground outside the window and abort the save. Check the trip from Greg to the Valley of Mines and back with cooked terrain in both worlds.

2026-12-21 — The last transfer in [water-bengar](../scripts/bench/water-bengar.bench) exposed an out-of-window foot probe on an animation worker. Check the move to `NW_CITY_MERCHANT_PATH_09` and return to Xardas with `JIVAT_PHYSICS_STREAMING=1` on a cooked world, then compare with `0` on the same data. The run must finish all 14 segments.

2026-12-19 — [Reused mesh buffers and reduced frame recorder memory in Khorinis](../reports/engine/2026-12-18-physics-streaming/stage-9.md#буферы-геометрии-и-кадровый-профиль). Check `gothic-physics-contract` and `gothic-worldcollision-chunks-contract` for repeated builds, seam crossings and full-world query parity.

2026-12-19 — [First Jolt update and allocation stacks in Khorinis](../reports/engine/2026-12-18-physics-streaming/stage-9.md). With `JIVAT_LOADPROBE=1`, match `[physics-jolt]` to the window installation ID. `first=1` identifies the installation tick. If that tick only maintains the broad phase, a second record marks the first tick with `advanced=1`. `jolt_ms` covers the native updates in that tick, `step_ms` also includes character work and the rest of the physics tick.

2026-12-19 — [Placement removal and dynamic groups in Khorinis](../reports/engine/2026-12-18-physics-streaming/stage-9.md). Batch departures and reuse the overlap of successive windows. With `JIVAT_LOADPROBE=1`, `[physics-placements]` separates `remove_ms` from `dynamic_ms`. The latter includes the dynamic group callback and its overhead, excluding surface replacement. Compare process peaks with and without frame profiling.

2026-12-19 — [Placement cost in Khorinis](../reports/engine/2026-12-18-physics-streaming/stage-9.md). Batch static and kinematic placements on window changes. With `JIVAT_LOADPROBE=1`, match `[physics-placements]` to `[physics-install]` by ID for counts and time spent selecting, creating, registering and removing bodies. The remaining object time includes dynamic groups. The resident world and individual mover updates use the existing single-body path.

2026-12-19 — [Physics streaming in Khorinis](../reports/engine/2026-12-18-physics-streaming/stage-9.md). Check terrain readiness before the session advances time. Both the windowed client and headless runner skip the rest of a stalled step. Teleportation keeps ticking during transit. Test the actual slope of static objects and platforms at arrival. Scripted NPC relocations switch collision in both directions before the next support query.

2026-12-18 — [Khorinis on Windows](../reports/engine/2026-12-18-physics-streaming/stage-9.md#повторный-замер-на-windows). Batched placement removal, reduced mesh scratch allocations and shared the coverage camera across the NPC pass. With `JIVAT_LOADPROBE=1`, match `[physics-install]` to `[physics-after-install]` by ID for ordinary movement. The latter reports the whole following step.

2026-12-18 — [Physics streaming in Khorinis](../reports/engine/2026-12-18-physics-streaming/stage-9.md). Connected startup, local collision, NPC activation and teleportation. Added memory counters and compared both modes on the market, harbour and forest route. Resident terrain remains the default.

2026-12-18 — [Same-world teleportation](../reports/engine/2026-12-18-physics-streaming/stage-8.md). Added shared readiness checks for runes, portals and player AI commands. A saved transfer resumes without repeating the cast.

2026-12-18 — [NPC physics](../reports/engine/2026-12-18-physics-streaming/stage-7.md). Added player-centered body selection, logical movement and a separate save entry for pending shots.

2026-12-18 — [Dynamic objects and saves](../reports/engine/2026-12-18-physics-streaming/stage-6.md). Added support for unloading movable groups, resuming pending damage and restoring velocity, sleep and attribution.

2026-12-18 — [Buildings, movers and water](../reports/engine/2026-12-18-physics-streaming/stage-5.md). The window now covers cells without terrain, observes door changes during loading and preserves platform support across cells.

2026-12-18 — [Moving terrain window](../reports/engine/2026-12-18-physics-streaming/stage-4.md). The physics and D4 contracts exercise crossings, eviction, cancellation and recovery independently of render residency.

2026-12-18 — [Queries in a partially loaded world](../reports/engine/2026-12-18-physics-streaming/stage-3.md). Checked placement, waypoint heights, remote routes and sector lifetime with a fixed physics window. Moving the window belongs to stage 4.

2026-12-18 — [Independent reads of terrain collision](../reports/engine/2026-12-18-physics-streaming/stage-2.md). Separate blocks for shared edges keep a border query from loading neighbouring interiors.

2026-12-18 — [Physics continuity at cell boundaries](../reports/engine/2026-12-18-physics-streaming/stage-1.md). Five mandatory matrices cover a static surface, neighbour changes and a return trip. A failed crossing now fails the contract.

2026-12-18 — [Physics streaming plan](../reports/engine/2026-12-18-physics-streaming/README.md) and [initial measurements](../reports/engine/2026-12-18-physics-streaming/stage-0.md). The first stage measures demand before changing collision residency.

### Step 1 - streaming one `NEWWORLD`

Rule of step: **logic remains in the memory as a whole, only the presentation is streamed by pieces.** Save, scripts and protocol do not change. Each item is a separate item PR. According to the decision of the user from 2026-10-30 after the point 3, the order is as follows: **7 → 4a 5 → 6 → 4b → 8**; textures raised in front of other memory consumers.

| # | Item | State |
|---|---|---|
| 1 | Elevations of the track network points in a separate derivative cache | [#580](https://github.com/kaifaty/GothicAI/pull/580) |
| 2 | Pieces as a unit of rentime, residentity manager, debugging overlay, flyby test bench (city, harbor, forest: p99 frame, change of desired state) | implemented [#579](https://github.com/kaifaty/GothicAI/pull/579); consumer-base |
| 3 | Landscape on GPU by chunks | [#581](https://github.com/kaifaty/GothicAI/pull/581),  `main`: GPU Mac and memory accepted;  `load_rewind`/`check_walk` contracts and Mac build green |
| 7 | Textures 7a identityDemand by owners/pieces LRU- Budget and metrics; 7b - distance-by-distance mips; 7c Liberation in the change of the world, if necessary | 7a implemented, performance and view accepted Claude;  run threshold not passed on noise, fly passes; there is almost no savings on the Khorinis until 7b-2; [PR #606](https://github.com/kaifaty/GothicAI/pull/606); 7b-1 pour #610, 7b-2 — #614, rules clarified in round review 1; 7left-handed |
| 7b-1 | Partial reading of the DDS tail and the Khorinis workset memory census | [PR #610](https://github.com/kaifaty/GothicAI/pull/610); used 7b-2 |
| 7b-2 | Full near tail DDS on Far; substitution of payload without rearrangement of buckets, hysteresis and Near metrics Tail | [PR #614](https://github.com/kaifaty/GothicAI/pull/614); view Claude;  3 round – memory pressure 192 MiB, async-upload Metal; Ryzen: 164,332 MB, p99 −0,140/+0,102 ms, /e2e contracts passed; Ryzen accepted Claude; Metal 0,1,0,1 with the repetition of the pair adopted Claude: p99 −0,884/+0,785 ms, Near on Tail 0; malloc +8,280 IBL adopted |
| 4? | Cash single collision Jolt | [#623](https://github.com/kaifaty/GothicAI/pull/623) |
| 4b | Bodies in pieces after the point 6; objects unloaded piece sleep | [#616](https://github.com/kaifaty/GothicAI/pull/616) closed: seams, synchronous additions |
| 5 | Visuals of vob's by bits | 5a - breakdown of the probe, PR #652; 5b - asynchronous loading of buffers Metal, PR #656; 5c - lazy vob sounds, PR #659; 5d - asynchronous loading of textures Metal, PR #661; 5d - static mixes and decals in pieces, PR #683; [5e. objects in the world](#step-1paragraph-5e-objects-in-the-world), PR [#698](https://github.com/kaifaty/GothicAI/pull/698), p99 received quietly Ryzen; 5g-drawing mobsi, [PR #700](https://github.com/kaifaty/GothicAI/pull/700). **Closed**: moovers and PFX remain on the same path ([paragraph 5](#step-1-summary-of-paragraph-5)) |
| 6 | Simplified NPC simulation outside the near ring with the same logic of life; body returns when loading a piece without a teleporter (details below) | [6?](#step-1paragraph-6a---simulation-levels-npc-day-test-bench) — level, switch, counters and test bench of the day; behavior of the former, the baseline coincides by byte |
| 8 | Far ring via HLOD: panoramas without full mess and objects (detailed below) | I'm going to step D6 [landscape-plan](landscape-plan.md): far ring - rough levels of cluster hierarchy |

Step 1 is ready when:
- start Khorinis synchronously loads only the near ring;
- footprint  Mac well below ~950 MB;
- the flyby of the test bench takes place without NPC failures and without visible appearance of objects near the ground;
- NPC outside the near ring live according to the same logic: in the test environment the order, place and state of NPC through the game day coincide with a full simulation with admission to the path;
- regression e2e green;
- old preservations loaded;
- loading on Mac confirmed by measurement, target ≤4 versus ~10 s;
- panoramas from checkpoints look like now (the pairs of frames "now | HLOD" are accepted), and triangles and frame time on them are noticeably less.

Before and after measurements – permanent probe and `scripts/loadprobe.sh` (see "How it works now").

[Clean base after 6in](../reports/engine/2026-11-03-streaming-optimisation/baseline.md) —  0 line of study. What else will give a win after 6 c (animation of all NPC each frame, download NPC, piplin cache, landscape materials, bursts of publication, textures, HLOD, format on disk) and how other engines do it — [research 2026-11-03](../reports/engine/2026-11-03-streaming-optimisation/README.md).

[Cash of the census of placed items](../reports/engine/2026-11-03-streaming-optimisation/census-cache.md) —  2 study string, 2026-11-04: at Ryzen stage `placed_items` 847,9 → 273,3 ms download NEWWORLD 6,38 → 5,78 s (n=5); converting with the live 2331/2331 census at a new start and after downloading the save. Mac not measured: windows with LA1 ≤8 were not.

[Getting into the census cache without temporary bodies](../reports/engine/2026-11-03-streaming-optimisation/census-bodies.md) — 2026-11-05: when hit there are no temporary census bodies, shells only admitted, ID bodies Jolt are the same. Ryzen:  `placed_items` off 861,1 → warm 124,0 ms (former warm 273,3), download NEWWORLD 5,25 → 4,68 s (n=5);  `placed-items-census` off/warm test bench by byte, including all body prints. Mac measured (LA1 230–695).

### Item 4: closed-door attempt #616 and cache

[#616](https://github.com/kaifaty/GothicAI/pull/616),  `codex/sw-phys-chunks` branch, closed without merger. Individual bodies in pieces passed **2/12** lines of the matrix of seams: CV to **8 mm** and **1,3 m/s**, box to **85 mm**; `mEnhancedInternalEdgeRemoval` and the doubles of the triangles at the seam did not eliminate the problem. **335 312 rays** match. Download increased on **1,16 with**, memory – on **49 MiB**: **201 from 403** pieces were completed synchronously, since the full logic of long-distance NPC so far requests almost the entire island. Bodies in pieces are laid to a point 6. Item 4a removes the cost of assembly of the whole shape (**0,25–0,36 with**) disk cache; A single experience checks the sutures of one body's subforms and does not change the game.

### Item 4a. contract of reinstatement

Mac:  `scripts/build-engine.sh` and three contract targets completed, exit **0**. `gothic-wayheights-contract --collision` performed three real NEWWORLD downloads: turned off → cold cache → hit. On each pass **356 284 ray**: **41 944** on the 16 mesh (landscape and water) **314 340** along the 64 m boundaries with 1 m increments and −1/0/+1 mm; both slopes retained from #616. When comparing the cold and warm passage with the **279 769 hit** cache turned off, the maximum difference between the **0 cm** point and the normal/material/sector matched exactly. Six CV routes (market, harbor, forest, 180/400 cm/s) – **1080/1080 staff** with bitwise identical states. The geometry of navigation (**2 754 318** of solid and **10 530** water triangles), the order and key of **8866226829582751047** are identical; `NavMesh::buildOrLoad` selects the same serialized navmesh. Repeated full Recast bake was not executed: exact inputs and key were checked. The small contract confirmed the restoration of both forms, reassembly under a false key, change of the content file, flag/version of bake, damage to the header /payload, as well as no read/create/rewrite when the new version is released `=0`. When hit `build_ms=write_ms=0`.

 `gothic-physics-contract` on Mac passed on first attempt, exit **0**. `gothic-worldbase-contract`  `JIVAT_CONTENT=` also passed: **473 502 triangle, 403 piece, 17 surfaces of tissue**. Two launches with current substitutions have stopped before the physics test: `cloth surface 2 (NW_CITY_FLAG_01:3) id or name differs`, **478 472** effective against **473 502** original triangles. Clean `main` (`f55d5fb46`) temporarily worktree reproduced the same exit **1** went with `JIVAT_CONTENT=` (exit **0**); temporary worktree removed. Behavior outside the task was not corrected.

On Ryzen `engine-targets.sh` collected and completed **3/3** objectives `gothic-physics-contract`, `gothic-worldbase-contract`, `gothic-wayheights-contract` with `JIVAT_COLLISION_CONTRACT_ONLY=1`.  `gq c16480831488` remote application ended with **exit 0**, re-reading its result via `scripts/gq wait`  **0**. The external local wrapper after these checks stopped at `cd build` (exit **1**);  Mac-assembly itself was performed separately successfully, the wrapper outside the repository did not change. Cache contract on source content Ryzen: **356 284  279 769 hits, 0 cm difference**, **1080/1080 staff CV**, navigation geometry **2 638 676 + 10 530** triangles, **10730357322897728251** key are the same between build and restore.  Recast bake has not been repeated.  compound 's Ryzen experience also gave **CV 12/12, standard 1/12**, the box maximum **171,743347 mm**. Final contract with independent checks of the flag and bake-version is repeated on Mac: the same **356 284 ray**, **1080 staff** and **0 cm** differences, exit **0**.

Final game check on Ryzen, `JIVAT_COLLISION_CACHE=1`, `LLM=ASR=TTS=fake`: `check_walk` — **3/3**, **141 with**, `load_rewind` — **4/4**, **47 with**, `wolf` — **12/12**, **62 with**, all of them at the first game try, exit **0**. `scripts/bench.sh movable-vobs` ended at Ryzen for **50 with**, exit **0**: three control points (`untouched` 60 000 ms `walk` 6000 ms, `blast` 15 000 ms game time)  **450 staff** recording, saving `session-scattered.sav` **10 085 707 byte**. Preparation and waiting for the queue are not included in these game durations. Benchy `item-wake` and `water` did not start (**0 launches**): according to the condition of the problem, they fall and on a net basis `main`.

### Item 4a Macprobe 3+3 single-binar

`NO_BUILD=1 scripts/loadprobe.sh local work:NEWWORLD:par`, routine `JIVAT_COLLISION_CACHE=0,1,0,1,0,1`; before the series a separate warm-up was made `=1`. Mac M1 Pro, SHA-256 pre-/after-series **`f2e28a16e7bc58509ec1c6bca4101c60d549f7bf33aa0689945a806d9c254644`**. Base fixed to `ea8c24940fb0ddcaf787e842f96babea96a5d639086fda0b69ceb4f765f77220`, working content/HD former; cache and experience storage isolated.  `pgrep -x Gothic2Notr` is checked before each launch and `ps -Ao pcpu,comm -r | head`; before the second launch, the script waited for the completion of the game of another session. There were no assemblies during the series. All right **6/6** scenarios `session_end`, `stream_warm_5s` and `rec_stop`, exit **0**; three `=1` confirmed `collision=cache`, `build_ms=write_ms=0`ooh `=0` `read_ms=write_ms=0`.

| Procedure | Cash | To session_end, with | physics_static, ms | read_ms | build_ms | malloc_in_use at stream_warm_5s, MiB |
|---|---:|---:|---:|---:|---:|---:|
| 1 | 0 | 6.3606 | 547.3 | 0.000000 | 526.553375 | 572.458 |
| 2 | 1 | 6.5416 | 167.0 | 98.694459 | 0.000000 | 576.128 |
| 3 | 0 | 5.6943 | 530.2 | 0.000000 | 507.967208 | 573.014 |
| 4 | 1 | 4.9028 | 171.4 | 97.612875 | 0.000000 | 576.221 |
| 5 | 0 | 5.1669 | 536.3 | 0.000000 | 514.701000 | 573.986 |
| 6 | 1 | 5.4762 | 157.3 | 98.401333 | 0.000000 | 562.068 |
| median | 0 | 5.6943 | 536.3 | 0.000000 | 514.701000 | 573.014 |
| median | 1 | 5.4762 | 167.0 | 98.401333 | 0.000000 | 576.128 |

Media download **5,6943 → 5,4762 c (−0,2181 s)**; stage **536,3 → 167,0 ms (−369,3 ms)**. The spread of total time is greater than the gain: other stages and overlapping of background work remain; step-goal 1 **≤4 c until achieved**. Warm `malloc_in_use` **573,014 → 576,128 MiB**, **+3,114 MiB**, threshold **+8 MiB passed**. File NEWWORLD — **31 516 389 byte (30,056 MiB)**. CPU- triangle metadata tables and mesh are saved; restoration prepares them before the bodies are published to contact callback they didn't build lazy tables in parallel. Sources of the database format, textures, render, saves, protocol and NPC logic did not change.

### Item 4A: Experience "of pieces as parts of one body"

The table below records the original experiment. The [stage 1 follow-up](../reports/engine/2026-12-18-physics-streaming/stage-1.md) keeps it as the `legacy` baseline. The new contact policy passed all 12 combinations on Mac and Windows Ryzen, including four additional matrices with neighbour changes and a return trip.

Mac M1 Pro, `JIVAT_COMPOUND_SEAMS_ONLY=1 gothic-physics-contract`, exit **0**. Matrix #616: rib of two and angle of four pieces, walking 180 and run 400 cm/s approaches 90°/45°/10°. Four `MeshShape` 64×64 m make up one `StaticCompoundShape` and one static body; control `PhysicVbo::shape(true)`. Source triangle userdata and the division of long diagonals is preserved. Box - 20 cm, without friction; measurement includes absolute rise over the settled position and difference from the integral control. Criteria: CV ≤5 mm, vertical speed ≤0,1 m/s, ground each frame, loss of speed ≤5%; box ≤5 mm.

| Seam | Speed, cm/s | Corner | CV Δh, mm | CV max vy, m/s | Footage without land | Loss of speed, % | Box, mm | Outcome |
|---|---:|---:|---:|---:|---:|---:|---:|---|
| rib | 180 | 90° | 0.003299 | 0.016545 | 0 | 0.000501 | 39.174805 | FAIL |
| rib | 180 | 45° | 0.004954 | 0.016833 | 0 | 0.004941 | 18.381920 | FAIL |
| rib | 180 | 10° | 0.100702 | 0.017778 | 0 | 0.003976 | 4.519672 | PASS |
| rib | 400 | 90° | 0.007089 | 0.061528 | 0 | 0.000000 | 60.451439 | FAIL |
| rib | 400 | 45° | 0.010773 | 0.048231 | 0 | 0.002855 | 100.547668 | FAIL |
| rib | 400 | 10° | 0.009069 | 0.008848 | 0 | 0.000024 | 50.922470 | FAIL |
| angle | 180 | 90° | 0.003318 | 0.016545 | 0 | 0.001997 | 30.671873 | FAIL |
| angle | 180 | 45° | 0.004722 | 0.016644 | 0 | 0.000709 | 18.479109 | FAIL |
| angle | 180 | 10° | 0.003289 | 0.016560 | 0 | 0.000125 | 38.413841 | FAIL |
| angle | 400 | 90° | 0.007122 | 0.061528 | 0 | 0.000000 | 163.251419 | FAIL |
| angle | 400 | 45° | 0.012154 | 0.048273 | 0 | 0.000316 | 171.743347 | FAIL |
| angle | 400 | 10° | 0.008888 | 0.008968 | 0 | 0.000113 | 67.543991 | FAIL |

CV  **12/12**, box and general criteria — **1/12**.  CV: **0,100702 mm**, **0,061528 m/s**, Loss of Speed **0,004941%**; landless personnel and attempts to climb stairs — **0**. Maximum box jump **171,743347 mm**. One body fixed the CV failure of this flat test bench, but not the box bounce; this is a measurement, the mode is not included in the game and the cache acceptance does not block.


** 6: Simulation levels NPC.** Logic is the same at all levels: routine, `ZS_*` states, `AI_*` commands, perception, relationships, trade, combat, plot. It only changes how the teams are executed.

| Level | Location | Enforcement |
|---|---|---|
| Complete | near-ring | as it is now: model, animation, physics, `MoveAlgo` |
| Simplified | near-ring | without model, animation and physics; budget-short |

Simplified performer:
- `AI_GotoWP`/`AI_GotoFP`/`AI_GotoNpc` — movement on the graph of the network of paths with the speed of a step or running on game time; position interpolated by the ribs, height from the cache of heights;
- `AI_PlayAni`,  mobsi - Timer of animation duration, mobsi state changes as usual;
- perception – by distance and rooms, without rays of visibility;
- combat: Same rules of damage (`damagecalculator`) with the pace of weapons, no hit physics; death and prey - as usual.

When loaded, a piece of NPC gets the body at its current point of path or action and continues from the same place, without teleporting. When the piece is unloaded, NPC gives up the body and moves to a simplified level in the middle of the action.  XL, 15–25 days: The performer covers all `AI_*` commands used by the routines. Check – a day of game time in the test environment in two modes (all complete and all simplified), a comparison of the schedule, place and state NPC.

**Item 8: panoramas through HLOD.**  2026-11-12 point leads to step D6 [landscape-plan](landscape-plan.md); tiles with the ground through the distance field below - the previous plan, goal and control points to the panoramas remain. Now the engine draws up to `Camera::zFar` (1 km) full mix of landscape and all objects, LOD no. The harbor has ~1,26 million triangles per frame ([content-price](../reports/performance/2026-10-30-content-cost/none-vs-working-8/report.md)).
- ** HLOD 4×4 tiles piece (256 m)** prepare for conversion of the base: simplified land, merged large static mesh (houses, walls, rocks, trees in large forms), one atlas. Small objects do not fall into the far-field. Tiles replace their pieces outside the near ring with hysteresis so as not to blink at the border.
- **Earth HLOD** it is removed through a distance field (dual contouring) and crosslinked with neighbors without cracks – this is the place of SDF from the study.  SDF has no time-price, the game is a common meddling.
- **Further 1 km** — second, even rougher level of tiles, if the measurement shows that panoramas need a longer range. The atmosphere is given by the fog of Gothic, but the range for the sake of speed is not cut.
- **Panorama checkpoints:** xardas Tower, lighthouse, monastery, view of the city from the road from Onar; in step 2 - view of the Valley from the pass. Each frame has a pair of "now | HLOD" frames, triangles per frame, p50/p99 frames on Mac and Ryzen.
-  HLOD generation, its view and shooting of pairs go along the pipeline line of the remaster. Level selection and hysteresis are checked in the engine.

** 2 step, 4 solution: one character instead of takes.**
- **Persona.** Table associates instance-doubles with one person (e.g., `DIEGOOW` and `DIEGONW` → Diego). It is collected by the `GOTHIC.DAT` census: duplicates by name, guild, voice and visual, plus manual check.
- **Insertion.** When the chapter script inserts a double (`Wld_InsertNpc` in `B_ENTER_*`/`STARTUP_*`), the engine does not create a second NPC. He gives a living person a new routine and dialogues of this instance. The persona goes to a new place by herself, according to the rule "NPC in the distance continue to" live (solution 7).
- **General condition of the person:** life and death, inventory, attitude to the hero. `*_IS_ALIVE`  `B_NPC_IsAliveCheck` reads the persona, not the instance. Diego's death in the Valley means he's not in Khorinis.
- **Memory on the server** it is now stored by the name of the instance (`dialogue.py`, `memory.load(branch, npc)`), that is, `DIEGOOW` and `DIEGONW` have different names. The key changes to persona to make Diego remember the hero in both regions. This is the transfer of keys in the branches of memory of saves.
- **Dialogues and quests** both instances remain available to the person under the terms of the chapters, as in the original. The story is checked by running chapters 1–6.
- **Evaluation:** L, 10–15 days instead of the previous 5–10 on "hide doubles", plus run chapters.

Steps 2–3 (Valley near Khorinis, Yarkendar) [study](../reports/engine/2026-10-seamless-world/README.md#order-of-steps). The stitching of the pass and the tunnel of the abandoned mine go along the pipeline of the remaster, in step 2.

### Log

- **2026-10-30.** Research into the squash (#575). The user answered seven questions (above). Step on 1.
- **2026-10-30.** The user confirmed the 3 and 5 solutions and clarified the 4 solution: each character is one, the world takes merge into a person with a common state and memory.
- **2026-10-30.** The user clarified the solution 2: the abandoned mine is connected by a ~250 tunnel, not a teleport.
- **2026-10-30.** The user confirmed the decision of 1: cross-stitch, there is no temporary dark passage.
- **2026-10-30.** Users have clarified the solution 6: panoramas remain, but optimized. HLOD moved from step 4 to step 1 by step 8.
- **2026-10-30.** The user clarified the solution 7: NPC in the distance continue to live according to the same logic in a simplified world, and not jumping on schedule.  6 rewritten as simulation levels, score XL.
- **2026-10-30.**  1 ([#580](https://github.com/kaifaty/GothicAI/pull/580)): separate elevation cache of points on the base and collision inputs, partial misses, atomic record and switch. The contract compares the small world and all the points of the present `NEWWORLD`;  `buildIndex` steps measurements write a string `waypoints:`.
- **2026-10-30.** Boot Probe Moved From Temporary Patch to Engine, Shut Down by Default; scripts and CSV summary - in `scripts/`.
- **2026-10-30, point 2 ([#579](https://github.com/kaifaty/GothicAI/pull/579)).** Added a table of pieces with the triangles belonging, the manager of the desired residence, events / queue, `toggle chunks` and `route`.  Ryzen first tried the extended `gothic-worldbase-contract`, the former `gothic-worlddata-contract` for four worlds both flybys and e2e `check_walk` (3 check, 0 drops; 158 s, exit 0).  macOS assembly passed. [The baseline before streaming](world-streaming-measurements.md#the-baseline-before-streaming): update p99 0,006107 / 0,006173 ms at 0,05 ms. In this PR, everything remained loaded; the first consumer was the landscape (item 3).

- **2026-10-30, point 3 ([#581](https://github.com/kaifaty/GothicAI/pull/581)).** GPU-landscape is converted to 64 m packets with the preservation of the original id, global choice of materials and type Landscape. Near is built after the recovery of positions, Far is packaged in the background and published one per frame; Outside releases Items and buckets, buffers - after the frames in flight. RT/GI/SWRT  `JIVAT_STREAMING=0` maintains a solid path. Added triangle filtering contract with affiliation, GPU re-publishing contract, asynchronous initial loading of private buffers Metal, `streaming-shots`, publication metrics and local profiling validation. [Measurements and checks](world-streaming-measurements.md#measurements-of-3---landscape-on-gpu-by-chunks).
- **2026-10-30, revue #581.** Fixed the integral path of built-in `-benchmark`, single-handed handling of packing error, real Outside contract and unmanagered personnel report. Limited stock of ready-made CPU packets, freed unnecessary source fields; animated Landscape combined into bindless commands. GPU- Mac regression is localized in individual packet buffers, CPU memory gain is localized in the stored source mix. [Results of the review](world-streaming-measurements.md#review-581--gpu-and-memory-mac);  Mac acceptance is not completed.
- **2026-10-30, follow-up #581.** The user allowed shared GPU pages with reusable ranges and disk reading of the source piece. Both mechanisms are implemented, page counters are added to the overlay and report. Acceptance halted: final footprint **940,5 / 936,0 MiB** in two consecutive probes, above the 920 MiB.  Mac assembly passed; extended contracts compiled, execution after correction of preparation cancelled. Flying the new path and e2e did not start; [results](world-streaming-measurements.md#review-581--gpu-and-memory-mac).
- **2026-10-30, check-up #581.** Memory threshold moved from midload to `stream_warm_5s`, median of three runs;  `session_end` accepted `main + 15 МиБ`. Readiness now includes empty queues and packaging completion. Four Mac flybys of one binary were performed run ΔGPU **−0,038938 ms**, fly **+0,513001 ms** by combined personnel. Native breakdown of stages with draw/dispatch in a separate mode `JIVAT_GPU_PASSES=1`. Application of GPU threshold awaits user decision; memory and Ryzen tests are not running. [Full table](world-streaming-measurements.md#gpu-recheck-and-warm-memory-point).
- **2026-10-30, warmth #581.** User received GPU on medians of runs (run **−0,017781 ms**, fly **+0,485406 ms**). Three `main` probes and three branches gave footprint **907,9 → 964,1 MiB** on `session_end` and **1035,4 → 1134,7 MiB** at the warm point; both thresholds not passed. Tags supplemented with used/free/retired pages, INTRO in probes disabled. Both Ryzen and `check_walk` contracts are green; `load_rewind` cancelled in line under the condition of stopping. [Memory break-up](world-streaming-measurements.md#three-warm-probes-of-each-version-after-gpu-acceptance).
- **2026-10-30, memory-diagnosis #581.** Categories removed footprint/vmmap. Staging  **0/0**, pressure relief returns **0 byte**. Reduced cache of initial Metal uploads, sparse ID cards compacted; persistence **3 615 265 byte**. Two warm memory checks failed after editing (**+82,7 / +99,8 MiB**); work stopped.  Ryzen contracts are green, `load_rewind` contracts are not launched. [Categories and experiences](world-streaming-measurements.md#macos-categories-and-checking-for-causes-of-memory-growth).

- **2026-10-30, live malloc discharge #581.** The probe sums up all malloc zones of macOS and writes in_use/allocated with 0,001 MiB; CSV and its existing test is extended. Heap-profile revealed excess arrays after destruction of CPU-mesh, capacity of bit lists, copies of SubMesh and metadata of the most diagnostic tracker - retention reduced. The final three pairs gave `malloc_in_use` **538,450 → 550,591 MMB (+12,141 at tolerance +8)**, GPU **503,5 → 506,4 (+2,9 admittance +12)**. After a second failed memory check, work is stopped; contracts cancelled in line (0 performances), `load_rewind` not launched. [Metric, Top-10 and both tables](world-streaming-measurements.md#live-malloc-allocations-instead-of-footprint).

- **2026-10-30, finalization #581.** Influences `origin/main` with saving solutions #583–#587. Both contracts on the fixed base of the branch passed on the first attempt, e2e with streaming `load_rewind` **4/4 (44 s)** and `check_walk` **3/3 (132 s)** green;  Mac assembly passed. [Results and decision made on memory](world-streaming-measurements.md#live-malloc-allocations-instead-of-footprint).

- **2026-10-31, revue F1–F4 #581.** Failing Far no longer blocks readiness, and the request for a failed Near or the first error of its packaging is transmitted to the calling code instead of continuing with the hole; the hot replacement of the active world's GLB remains unsupported.  occupied/retired counters of atomic pages at the intersection of the destruction of the old world and personnel recycle. The contract compares live buffers after release in two cycles with still-living WorldView and checks for Far/Near errors after changing GLB: **8686 assertions**, first attempt, exit 0;  Mac assembly passed. E2E `load_rewind` with streaming and fixed base of the branch passed **4/4  44 with** on the first attempt, exit 0; waiting for the **589,708 with** window without restarting. TSan never-start.

- **2026-10-31, clarification F2 #581.** Exceptions to the Near frame are removed: after a packing error or failed Far, one attempt is made to reread the current frame GLB. Compatible file is published; damaged remains failed without exception and repeated errors in the log, including re-entry Near. Source id/material maps are not reconfigured, ready still skips failed. lt `origin/main` (`15569b3d4`, merge `6db2d7ce`); project map and `bench.sh` conflicts resolved with both sides saved. Contract `gothic-mesh-gltf-test` on Ryzen he was on the same base as before on his first attempt **8688 assertions**two Near → Outside, `live_buffers=22`; restore the changed GLB and have one error for the corrupted file without exceptions or repeated attempts. E2E `load_rewind`  `JIVAT_STREAMING=1` passed **4/4  52 with**, first attempt, exit 0; build `Gothic2Notr` on Mac — exit 0. Memory and GPU were not measured again.

- **2026-10-31, point 7.** In [PR #606](https://github.com/kaifaty/GothicAI/pull/606) added stable texture objects, demand for visuals and pieces, LRU without demand, neutral plugs, background loading, update descriptors and release after fence. Budget 256 MiB, switch `JIVAT_TEXTURE_STREAMING=0`; live/retired/peak and category added to probe, overlay and flyby report. Readiness also awaits the loading of demanded textures, failed reload does not block it. Order of points - 3 → 7 → 4 → 5 → 6 → 8. supplication and individual liberation in the change of the world 7not in.

  **Verified:** Ryzen `gothic-worldbase-contract` passed, `gothic-mesh-gltf-test` — **8688 assertions**, `gothic-material-texture-test` — **165 assertions**. E2E streamed: `check_walk` **3/3  142 with**, `load_rewind` **4/4  48 with**, both on first attempt.  Mac assembly passed; existing Python tests of CSV/report — **12/12  1,55 with**. Old material fixture fell and on clean `main` (exit 1);  HD index and a complete chain of mips in test data were added for correct preparation. The 165 assertions was completed, production DDS and mips did not change.

  **Mac, `work:NEWWORLD:par`, `stream_warm_5s`, median 3+3:**  `main` `d98dae1b1` with the same Tempest logic counters temporarily added without superseding; branch - the usual budget 256 MiB.

  | Version | Live, byte | Retired, byte | Peak, byte | Number | Malloc in use, MiB | GPU, MiB |
  |---|---:|---:|---:|---:|---:|---:|
  | main | 317 337 568 | 0 | 317 730 784 | 974 | 571,122 | 506,4 |
  | 7? | 317 337 028 | 0 | 317 730 788 | 975 | 572,797 | 506,4 |

  Live **−540 byte**, malloc **+1,675 MiB**  +8, GPU **+0 MiB** with +12: Memory thresholds passed. In three runs of the evicted/reloaded — **174/172, 164/162, 171/169** branch, one line on budget exceedance.  **302,64 MiB** is in demand, so the excess of 256 MB is expected; noticeable reduction of warm working set this measurement does not show. ** 7 Acceptance Stopped (`blocked`) After Two Failed Performance Tests.** All four `streaming-flythrough` processes completed exit 0 and completed both routes, but both ON runs breached numerical thresholds. Mac,  SHA-256 `b8e09430466a9280d8b35cf1badf720a4b5de234908c12794a0a544e2ee8e46f`, APP_CADENCE and FRAME_PROFILE binar included, `JIVAT_GPU_PASSES=0`; routine `0, 1, 1, 0`. Below GPU is the median of valid `gpu_ns`, p99 is the frame interval; texture counters, by the end fly.

  | Mode/repeat | GPU run / fly, ms | p99 frame run / fly, MS | Valid GPU run / fly | Evicted / reloaded | Peak live, byte |
  |---|---:|---:|---:|---:|---:|
  | OFF, 1 | 19,508936 / 20,090791 | 36,105585 / 36,564755 | 6678 / 1632 | 0 / 0 | 317 730 784 |
  | ON, 1 | 21,394540 / 21,1958115 | 41,814008 / 43,911325 | 5979 / 1490 | 190 / 184 | 317 730 788 |
  | ON, 2 | 19,7322075 / 20,059666 | 66,611515 / 59,917923 | 6194 / 1567 | 242 / 237 | 317 730 788 |
  | OFF, 2 | 19,560541 / 20,0379365 | 32,808575 / 65,731817 | 6715 / 1582 | 0 / 0 | 317 730 784 |

  Median of two results of each mode: **run GPU 19,5347385 → 20,56337375 ms (+1,02863525, if allowed +0,5)**, p99 frame **34,45707967 → 54,21276127 ms (+19,7556816, if allowed 0)**; **fly GPU 20,06436375 → 20,62773875 ms (+0,563375, if allowed +0,5)**, p99 **51,1482857 → 51,914624075 ms (+0,766338375, if allowed 0)**. Run p99 above control in both repetitions: **41,81400782 > 36,10558484**, **66,61151472 > 32,8085745 ms**. The productivity threshold has not been passed; no exact cause established. After the second failure, new tests were not launched: `streaming-shots` — **0 launches, 0/6 frames**, comparison of the Claude species was not performed. Contracts, e2e, build and memory validation above remain passed.

- **2026-10-31, re-admission #606.** Budget and switch removed from frame; live bytes read by Tempest, LRU and the loading queue are updated when demand changes. Decals signed to the state of the piece, ChunkId searched by index. Limit – 16 of displacements and one publication of epoch per frame. Removing the missing demand writes one line and debug assert, there are no exceptions to destructors.

  After the first optimization, `check_walk` fell from SIGSEGV via **81 with**: animation streams simultaneously changed the table of owners. In `9c06d1ad0`, the table is protected mutex; the attachments immediately receive the position vob, the unchanged piece is not re-registered.  `check_walk` passed **3/3  133 with**, `load_rewind` — **4/4  48 with**, first attempts, both streaming flags = 1. The old two completed and one begun flyby before this edit are excluded from acceptance.

  **Memory replay, three branch runs:** `work:NEWWORLD:par`, `stream_warm_5s`; control - the previous three `main` `d98dae1b1` same-metered Tempest free-ridden. Median:

  | Version | Live / retired / pike, byte | Number | Malloc in use, MiB | GPU, MiB |
  |---|---:|---:|---:|---:|
  | main | 317 337 568 / 0 / 317 730 784 | 974 | 571,122 | 506,4 |
  | 9c06d1ad0 | 317 337 028 / 0 / 317 730 788 | 975 | 572,818 | 513,7 |

  Live **−540 byte**, malloc **+1,696 MiB**, GPU **+7,3 MiB**: memory thresholds passed. Evicted/reloaded — **154/152, 144/142, 153/151**. CSV the probe gave three lines on **91 field**, with the same live and counters. These measurements were made until subsequent changes in mutex fast path and diagnostic zones only.

  **First rerun of the series:** one- Mac binary `9c06d1ad0`, SHA-256 `813e87880a60071893df33bd8b7e76a89e30650fc16fc54aed616ea8d784666a`; APP_CADENCE  FRAME_PROFILE included, `JIVAT_GPU_PASSES=0`, `JIVAT_STREAMING=1`, budget 256 MiB. Six runs in **0,1,0,1,0,1** order, all exit 0 processes, both routes completed. GPU — median of valid `gpu_ns`, p99 – the interval between submitted frames.

  | № / regime | GPU run / fly, ms | p99 frame run / fly, MS | Valid GPU run / fly | Evicted / reloaded late fly | Peak live, byte |
  |---|---:|---:|---:|---:|---:|
  | 1 / OFF | 18,230665 / 19,056978 | 35,438875 / 29,107882 | 7232 / 1764 | 0 / 0 | 317 730 784 |
  | 2 / ON | 18,884873 / 19,534665 | 30,753736 / 83,773422 | 7001 / 1409 | 190 / 185 | 317 730 788 |
  | 3 / OFF | 18,282208 / 19,065520 | 26,258486 / 28,038034 | 7341 / 1748 | 0 / 0 | 317 730 784 |
  | 4 / ON | 19,302208 / 20,475416 | 33,683049 / 33,556019 | 6776 / 1591 | 171 / 166 | 317 730 788 |
  | 5 / OFF | 19,771374 / 19,356540 | 35,787731 / 29,274073 | 6607 / 1725 | 0 / 0 | 317 730 784 |
  | 6 / ON | 19,613749 / 20,356270 | 33,478077 / 41,077326 | 6690 / 1500 | 194 / 189 | 317 730 788 |

  Median of the Three OFFs: **run GPU 18,282208 → 19,302208 ms (+1,020000)**, p99 **35,438875 → 33,478077 ms (−1,960798)**; **fly GPU 19,065520 → 20,356270 ms (+1,290751)**, p99 **29,107882 → 41,077326 ms (+11,969444)**. The first re-admission failed. Preparation stopped before the start of the game before the fifth launch: `content-convert resolve` waited for lock storage. The fifth and sixth were the same fingerprint `ea8c24940fb0ddcaf787e842f96babea96a5d639086fda0b69ceb4f765f77220`; interrupted training in six is not included. Before each launch, there was no other game on the game Mac.

  **Diagnostics:** the two completed `476de0b0` records showed about **8960–8970 call-up** and **18,6–22,2 ms/frame** the elapsed sum over the streams to account for demand, including the clock and mutex in the unaltered path. Third diagnostic run stopped for correction; these records are not included in the acceptance series. In `228cbba30`, dynamic and immutable static owners return to mutex and clocks. The entry/category record and the general table remain under mutex. /fracture/cloth physics completes before parallel animation; one Item belongs to one stream, the callbacks pieces change only demand after join.

  **Final series:** one- Mac binary `228cbba30`, SHA-256 `cc60d7df85b842ed98eaaf8ea9bcbcd8a8eda756faa4842776e5b5d0e50dc46a`; the same flags, budget and fingerprint, again **0,1,0,1,0,1**. All six exit 0 processes, both routes completed.

  | № / regime | GPU run / fly, ms | p99 frame run / fly, MS | Valid GPU run / fly | Evicted / reloaded late fly | Peak live, byte |
  |---|---:|---:|---:|---:|---:|
  | 1 / OFF | 19,109228 / 19,497208 | 64,561326 / 34,309000 | 6350 / 1669 | 0 / 0 | 317 730 784 |
  | 2 / ON | 19,893499 / 17,863457 | 30,776487 / 26,931713 | 6693 / 1892 | 190 / 184 | 317 730 788 |
  | 3 / OFF | 18,928269 / 19,490165 | 27,420150 / 31,495089 | 7134 / 1683 | 0 / 0 | 317 730 784 |
  | 4 / ON | 19,707937 / 19,194332 | 31,437965 / 29,014994 | 6678 / 1737 | 193 / 188 | 317 730 788 |
  | 5 / OFF | 18,835791 / 19,803123 | 30,011622 / 32,740110 | 7079 / 1650 | 0 / 0 | 317 730 784 |
  | 6 / ON | 18,256249 / 17,830019 | 28,540428 / 28,697538 | 7343 / 1888 | 171 / 166 | 317 730 788 |

  Median of the Three OFFs: **run GPU 18,928270 → 19,707937 ms (+0,779667, if allowed +0,5)**, p99 **30,011622 → 30,776487 ms (+0,764865, if allowed 0)**; **fly GPU 19,497208 → 17,863458 ms (−1,633751)**, p99 **32,740110 → 28,697538 ms (−4,042572)**. Fly  run does not pass both thresholds. **The second re-admission failed: blocked; new checks and further diagnosis stopped under two failures rule.**

  **Time of the final profile:** mean  p99 is the median of the three values of the corresponding mode, max is the largest single call/frame among the three. Demand — sum of elapsed of different streams, it overlaps other zones and does not add up to the wall time frame. Number of registered persons measured – approximately **0,12–0,34/frame**.

  | Route/regime | update mean / p99 / max, ms | demand elapsed sum mean / p99 / max, ms |
  |---|---:|---:|
  | run / OFF | 0,000349 / 0,000819 / 1,123250 | 0,000462 / 0,003403 / 0,497128 |
  | run / ON | 0,000692 / 0,004587 / 6,297417 | 0,000573 / 0,003000 / 4,390332 |
  | fly / OFF | 0,000282 / 0,000805 / 0,004208 | 0,001843 / 0,005382 / 0,722788 |
  | fly / ON | 0,000670 / 0,004458 / 0,053958 | 0,001200 / 0,004095 / 0,524752 |

  The measured CPU flow rate of the two new zones is small relative to the GPU delta p99 `texture_update` in ON about **0,0045 ms**, p99 sum demand — **0,003–0,0041 ms**. In run, mean medians `parallel_animation` **4,951744 → 5,685942 ms**, `encode` **2,179147 → 2,588158 ms**, `fence_poll` **7,237237 → 7,038380 ms**, `recycle` **0,000625 → 0,001908 ms**. These wide zones do not establish the cause of the GPU difference. Two new timers do not include /upload background decoding, delayed publication and descriptor updates; the exact cause of the remaining GPU exceedance is not identified.

  **Final inspections:** Mac-assembly passed.  `228cbba30` Ryzen contracts were awarded on first attempt: `gothic-worldbase-contract`, `gothic-mesh-gltf-test` **8688 assertions**, `gothic-material-texture-test` **190 assertions**;  gq, 4 stream / 4 GiB. The most recent successful e2e is higher than the `9c06d1ad0`. The e2e replay of the final code is cancelled after the second overflight failure **1321,872 with** queue, **27,359 with** build cancel exit **0**, launcher **143**, guard completed; **0 game launches, 0 attempts e2e**, `load_rewind` never started.

  **Footage for Claude:** `streaming-shots`  `813e8788…` binar, two texture streaming 0/1 modes, both exit 0, **6/6 PNG**. Local: `.bench/sw-tex-a/review-606-final/shots-mode-0/` and `shots-mode-1/`, in each folder `perf-market.png`, `perf-harbour.png`, `perf-forest.png`. Species comparison left Claude. Raw reception records - there in `fly-{1..6}-mode-*` and `fast-{1..6}-mode-*`.

#### 2026-10-31, 7b-1: tail-reading DDS and the Khorinis census

`Pixmap::loadDdsMipTail` it covers all formats of the current DDS codec — BC1/2/3 (`DXT1/3/5`). BC4/5/7 and uncompressed DDS this Tempest does not read. The tail retains the initial blocks and lower levels; upper bytes are passed through seek. Default limit of 64, absolute minimum BC — 4. A single-level file or the impossibility of omission at this limit gives an empty result. The game is not yet called API; the format of the database and its textures have not changed.

Census taken on Mac, Metal, `scripts/loadprobe.sh local work:NEWWORLD:par`,  `ea8c24940fb0ddcaf787e842f96babea96a5d639086fda0b69ceb4f765f77220` fixed base, content working base and HD default. The game itself chose the paths, normal/ORM is highlighted by the current one `materials.json`. The successful scenario is completed with `session_end`, waiting for all the pieces and `stream_warm_5s`; first prep run stopped by its SIGTERM in **10:15:45 MSK** when another session launched the second game. He's not on the census. Loading time is not compared here.

[CSV: 963 file / 964 download](../reports/engine/2026-10-seamless-world/measurements/texture-mip-census.csv). List boundary - `session_end`: the subsequent font of the test bench is not included. Full chain means levels up to 1×1, incomplete – more than one level without the end of 1×1, without chain – one initial level. The shares below are weighted bytes of the actual GPU format, taking into account the `load_count`.

| Source | Files/downloads | Full payload, byte | Full chain, byte (%) | Incomplete chain, byte (%) | No chain, byte (%) |
|---|---:|---:|---:|---:|---:|
| Base | 584 / 585 | 75 180 240 | 0 (0,00%) | 68 409 904 (90,99%) | 6 770 336 (9,01%) |
| Content: albedo | 29 / 29 | 27 438 296 | 27 438 296 (100,00%) | 0 | 0 |
| HD | 292 / 292 | 132 797 320 | 132 797 320 (100,00%) | 0 | 0 |
| Material maps: normal/ORM | 58 / 58 | 82 314 888 | 82 314 888 (100,00%) | 0 | 0 |
| **Totally** | **963 / 964** | **317 730 744** | **242 550 504 (76,34%)** | **68 409 904 (21,53%)** | **6 770 336 (2,13%)** |

Prediction with the same pass for all files, with restriction of both sides of **64** and saving the source if there is no tail:

| Source |  1 pass, byte |  2 pass, byte |  3 pass, byte |
|---|---:|---:|---:|
| Base | 23 988 432 | 11 503 824 | 8 939 728 |
| Content: albedo | 6 859 992 | 1 715 416 | 429 272 |
| HD | 33 207 176 | 8 319 880 | 2 151 304 |
| Material maps: normal/ORM | 20 579 976 | 5 146 248 | 1 287 816 |
| **Totally** | **84 635 576** | **26 685 368** | **12 808 120** |
| **All right, MiB** | **80,715** | **25,449** | **12,215** |
| **Savings from 303,012 MiB** | **222,297 MiB (73,36%)** | **277,562 MiB (91,60%)** | **290,797 MiB (95,97%)** |

It is the tail potential, not the game savings already gained or the result of distance selection: close textures in the game 7b-2 will remain full. Accumulated downloads include rebooting `base/textures/HUMANBURN.dds` (2720 bytes); unique file/layout give **317 728 024 byte**. Decoded source with repetitions — **314 305 128 byte**;  GPU differs from a separate format/level number CSV. Without a file source, excluded **10 downloads / 40 byte**. Padding GPU, render targets the time of the census does not measure the; single-level CPU scaling sources are not attributed.

 `gothic-material-texture-test --dds-mip-tail` on Ryzen via `gq quick` — **91 assertion, exit 0**, first attempt; BC1/2/3, bytes of tails vs. full load, sizes/levels, `IDevice::read`/`seek`, side limit, incomplete chain with odd sides, single-level and damaged/short DDS. `scripts/build-engine.sh` on Mac — **exit 0**. Full `gothic-material-texture-test` stopped at the previous `an unlisted texture must use the original loader`: **1/1 on the branch and 1/1 on the pure main `d87548441`, both exit 1**, the same environment and fixed base. Its fixture writes originals in `_work`, which the current database loader doesn't read; problem outside 7b-1 unchanged. To independently execute the new contract, only the existing test mode has been added, with no new goal or game flag added. probe `work:NEWWORLD:par` — **1 finished-screenplay, exit 0**;  **1 interruption** due to second game, no code change between launches.

#### 2026-10-31,  7 auditor decision and combination with main

Claude took over [PR #606](https://github.com/kaifaty/GothicAI/pull/606). The reason for the first failure is found and fixed in `228cbba30`: demand accounting no longer gives **18–22 ms/frame** the sum of elapsed over animation streams. The run threshold is not formally passed (**GPU +0,779667 ms**, p99 frame **+0,764865 ms**), but the result is accepted by Claude as noise fly passes (**GPU −1,633751 ms**, p99 **−4,042572 ms**), the spread of one mode reaches about **1,6 ms**, p99 new CPU-zone - about **0,005 ms**. This is a reviewer's decision, not a change in measured results or thresholds. The previous `blocked` status above describes the stop before this decision; performance acceptance closed.

Claude compared **6/6** frames `streaming-shots` OFF/ON: the view is the same, the camera in pairs is slightly shifted, plugs and soaps are not. View acceptance closed. Flying and shooting never started again.

On Khorinis 7it saves almost nothing: it is in demand **303 MiB** budgeted **256 MiB**Only the unclaimed are removed. 7a provides demand, safe release and metrics; saving the demanded working set should give **7b-2**, with the choice of distance MIPs. Inventory 7b-1 the above shows the potential of the tails, not the already obtained game savings.

In the branch 7and it's united `origin/main` (`c1895732a`)including [7b-1, PR #610](https://github.com/kaifaty/GothicAI/pull/610). Save DDS mip-tail API and its amended contracts fixture/residentship contracts 7a, both lines of feature and both magazines. The order of the 1 step remains **3 → 7 → 4 → 5 → 6 → 8**; line 7b-1 near the point 7. Combined code checks: full `gothic-material-texture-test` on Ryzen, `Gothic2Notr` on Mac, `check_walk` and `load_rewind` on Ryzen  `JIVAT_STREAMING=1 JIVAT_TEXTURE_STREAMING=1`.


#### 2026-10-31, 7b-2: Full/Tail, stop at loading

[PR #614](https://github.com/kaifaty/GothicAI/pull/614). Two levels are implemented according to the demand of owners, rings 3/4 hysteresis 5 s, background substitution payload line 7and telemetry.  `streaming-shots` scenario complemented by `perf-island`: camera above lighthouse, pointing deep into the island; PNG not yet filmed, the view checks Claude.

**Acceptance stopped (`blocked`) under the two failed checks rule:** load time twice above control.  `scripts/loadprobe.sh local work:NEWWORLD:par`, Mac, APP_CADENCE/FRAME_PROFILE ON probe, one game at a time with verification `pgrep -x Gothic2Notr`, `NO_BUILD=1 JIVAT_STREAMING=1 JIVAT_TEXTURE_STREAMING=1 JIVAT_GPU_PASSES=0`. Each series is one binar, order `JIVAT_TEXTURE_MIPS=0,1,0,1,0,1`. The base is fixed to `JIVAT_BASE_FINGERPRINT=ea8c24940fb0ddcaf787e842f96babea96a5d639086fda0b69ceb4f765f77220`, the usual HD/content. All **12 scenario exit 0**, `session_end` and `stream_warm_5s` markings completed on-site recording. Time is lower from the start of the session to `session_end`, seconds.

| Series | `MIPS=0`, three-load | `MIPS=1`, three-load | median 0 → 1 | Δ |
|---|---|---|---:|---:|
| First, consecutive initial adjustment Full | 21,1038 / 5,4241 / 5,7672 | 6,9715 / 5,8822 / 6,7418 | 5,7672 → 6,7418 | +0,9746 s / +16,90% |
| Final, no more than two initial readings of /upload at the same time | 6,5851 / 5,1570 / 5,1272 | 5,3273 / 5,2704 / 5,1954 | 5,1570 → 5,2704 | **+0,1134 s / +2,20%** |

The second edit leaves the initial fine-tuning synchronous for the caller stream: it waits for both downloads, changes payload itself and changes the flow retired; workflows only read DDS and load GPU texture. In the frame, the way to increase the former: one ready-made publication through the queue. SHA-256 binary: first series of `494975213a1af3d3f4a308d7cffd1a15a724fdaf83f7c22cbe01d18771d6274f`, final `e571ce27f0a7c5c6ea9464baf1127aa8e5b8d28d4fa179db905007fde4d24e67`.

The final warm spot `stream_warm_5s`:

| Metric | `MIPS=0` | `MIPS=1` |
|---|---:|---:|
| Live textures, byte (the same in all three) | 317 337 028 | 269 626 820 |
| Live textures, MiB | 302,6362 | 257,1362 |
| Full / Tail, MiB | 302,6362 / 0 | 254,0749 / 3,0612 |
| Malloc in use, three values, MMB | 573,235 / 574,195 / 574,217 | 574,196 / 574,204 / 574,198 |
| Malloc in use, median, MMB | 574,195 | 574,198 |
| GPU, three values, M.I.B | 506,4 / 506,4 / 506,4 | 462,7 / 462,8 / 462,8 |
| GPU, median, MiB | 506,4 | 462,8 |
| Near on Tail, texture at warm point | 0 / 0 / 0 | 0 / 0 / 0 |

Saving textures **45,50 MiB**, malloc **+0,003 MiB** at tolerance +8; GPU **−43,60 MiB**, after subtracting texture economy, the remaining **+1,90 MiB** at tolerance +12. Memory thresholds passed.  **192 MiB** goal not achieved: exceeding **65,14 MiB**, by itself it does not block PR. In each final ON to the warm point recorded **476 elevations, 0 decreases**, the queue of elevations empty; this involves loading and warming up, not the route. Zero Near on Tail at one point **proverb** zero texture-second on run: flyby not launched.

Breakdown of live bytes in a warm point (MiB); category 7a are assigned according to the first active type of demand, so the texture with several types of owners is counted once:

| Category | `MIPS=0` | `MIPS=1` |
|---|---:|---:|
| Landscape | 156,0854 | 115,7338 |
| Static | 40,8517 | 35,7032 |
| Dynamic | 100,6435 | 100,6435 |
| Other | 5,0556 | 5,0556 |

| Source | `MIPS=0`, everything MiB | `MIPS=1`, everything MiB | From ON - Full, MiB |
|---|---:|---:|---:|
| Base | 71,3225 | 51,0256 | 49,6471 |
| HD | 126,6454 | 124,5673 | 124,4265 |
| Material maps | 104,6683 | 81,5433 | 80,0012 |
| Other | 52 byte | 52 byte | 52 byte |

Isa Full **135 055 584 byte/ 128,7990 MiB** ring-hold 3 without a fixed or dynamic owner; this eliminates sources without an available tail. The rest of it Full — **125,2759 MiB**. Mandatory Full in speakers, fixed textures and DDS without tail plus sharing by close owners leave most of the set full; the limit of 192 MB is not obtained under these rules.

**Checks:**  Mac-assembly of `Gothic2Notr` was completed, exit 0; existing Python checks of reports **12/12  0,63 with**, exit 0.  `gothic-material-texture-test` contract is supplemented by Tail→Full→Tail, the stability of /bindless,  Tail retention at rise, 4 ring and 4,9/5,1 boundaries with, retired/fence, single-level DDS and `MIPS=0`; execution not completed. Ryzen-the three-goal command was filed via gq, then its application was reduced to 4 streams / 4 GiB to fit next to batch on the 16 GiB in the overall 20 GiB.  GCC return type output error detected and corrected `strtoll`; it's an assembly error, not a test attempt. Final assembly cancelled after second download failure: `gq cancel 08ba1af8845d` exit **0**, launcher **143**, **0 contract-launch**. Intermediate `gothic-material-texture-test` managed to link, but did not perform.

E2E `check_walk` with both streaming flags, = 1 is prepared, but after the second failure of the probe, its `71469eaa77a8` application is canceled around **158 with** queue and **20 with** assembly cancel **0**, launcher **143**, guard completed; **0 games / 0 attempts**. `load_rewind` never started.  76 code and game killings did not occur. The initial Mac resolve base stopped before the game due to the expectation of publication in the network storage; then all the measurements came with a fixed cache.

**Not completed after the stop:** execution of three contracts Ryzen, `check_walk`/`load_rewind`, `streaming-flythrough` (GPU/p99, zone profile up/down and texture-second run/fly), `streaming-shots` in two modes and PNG long-range. The raw probes lie locally in `.bench/sw-tex-b2/load-{1..6}-mode-*` and `.bench/sw-tex-b2/load-final-{1..6}-mode-*`; first-hand — `load-1-mode-0-pinned`. No new reports or manifestos have been created.


#### 2026-10-31, #614,  1 round: 2/3 rings and spatial dynamics

Claude took the previous **+0,1134 s / +2,20%** downloads as noise, removing the stop on this number. According to his decision, Full is now required to the **2**, lowering allowed beyond the **3** ring after **5 with**, Near on Tail measured in radius **1**. NPC and items in the world choose the level by the cell of the owner; visuals of the hero and his objects, UI, particles and the sky remain mandatory Full. The immutable cell returns control to mutex and clock. NPC transmits one root position to body, head and equipment; bone matrices don't change demand. Long-range demand for dynamics is maintained beyond Outside, without unloading visuals from points 5/6.

**Full series of checks completed; GPU/p99  PNG is submitted for evaluation Claude.** All Mac runs are one SHA-256 `5f5e2b7d5d6e1e28a4d46297815603532b7e2b1baf1f988f154ba8a6d715a143`, APP_CADENCE/FRAME_PROFILE ON, native Metal, one game at a time `pgrep -x Gothic2Notr`. `NO_BUILD=1`, both streaming flags = 1, `JIVAT_GPU_PASSES=0`, the same HD/content and a fixed base `ea8c24940fb0ddcaf787e842f96babea96a5d639086fda0b69ceb4f765f77220`. The source after the beginning of the series has not changed; the assessment of the Codex did not.

**probe 3+3**, `scripts/loadprobe.sh local work:NEWWORLD:par`,  `MIPS=0,1,0,1,0,1`: **6/6 exit 0**, all warm labels and recording completions are.

| Metric | `MIPS=0` | `MIPS=1` |
|---|---:|---:|
| Download to session_end, three values, with | 6,6290 / 5,1824 / 5,1154 | 5,2018 / 5,2107 / 5,1318 |
| Malloc in use warm +5 s, three values, MMB | 573,837 / 574,820 / 574,819 | 575,241 / 574,817 / 574,855 |
| GPU warm +5 s, three meanings, M.I.B | 506,4 / 506,4 / 506,4 | 368,8 / 368,8 / 368,8 |
| Median download, with | 5,1824 | 5,2018 |
| Median malloc in use, MiB | 574,819 | 574,855 |
| Median GPU, MIB | 506,4 | 368,8 |
| Living textures in all three warm spots, MiB | 302,6362 | 164,0195 |
| Full, MiB | 302,6362 | 154,6984 |
| Tail, MiB | 0,0000 | 9,3211 |
| Full it's just because of the 2 ring, the MiB | 0,0000 | 139,7588 |

 **≤192 MiB passed in all 3/3 ON**’s goal: live **171 986 912 byte/ 164,0195 MiB** textures, savings **138,6167 MiB**. Malloc **+0,036 MiB** admittance +8; GPU **-137,60 MiB**, after taking into account texture savings, the remaining **+1,0167 MiB** at the tolerance +12.  **+0,0194 s / +0,37%** download – number given for Claude, no stop on it. At each ON-warm point, the queue is empty, Near on Tail — **0 texture**, up/down with loading and warming up — **449/1**.

Breaking the warm ON for comparison with the previous 257,14 MB (each line is the same in three runs):

| Category | MiB |
|---|---:|
| landscape | 87,8432 |
| static | 29,9610 |
| dynamic | 41,1592 |
| other | 5,0561 |

| Source | All right, MiB | Full, MiB |
|---|---:|---:|
| base | 42,9240 | 40,9605 |
| hd | 59,5516 | 55,0697 |
| material | 61,5438 | 58,6682 |
| other | 40 byte | 40 byte |

**Flying**, `streaming-flythrough`,  **6 run-off 0,1,0,1,0,1**, **6/6 exit 0**, both routes completed in all six. GPU — p50 valid `gpu_ns`; p99 frame - the interval between sent frames, including intermediate FenceBusy.

| Run / MIPS | GPU run, ms | p99 run, ms | GPU fly, ms | p99 fly, ms | Increases/decreases run; fly | Near Tail, texture-second run; fly | Peak texture, MiB |
|---|---:|---:|---:|---:|---|---:|---:|
| 1-mode-0 | 17,818541 | 26,435250 | 17,776061 | 26,472985 | 0/0; 0/0 | 0,000000000; 0,000000000 | 303,011692 |
| 2-mode-1 | 17,797124 | 30,038457 | 17,868249 | 31,317273 | 107/187; 65/57 | 0,000000000; 0,000000000 | 254,362030 |
| 3-mode-0 | 17,868228 | 26,988666 | 17,953207 | 27,583148 | 0/0; 0/0 | 0,000000000; 0,000000000 | 303,011692 |
| 4-mode-1 | 17,910874 | 30,843819 | 17,944811 | 31,570125 | 106/179; 65/57 | 0,000000000; 0,000000000 | 254,362030 |
| 5-mode-0 | 17,898248 | 27,346465 | 17,874124 | 27,254528 | 0/0; 0/0 | 0,000000000; 0,000000000 | 303,011692 |
| 6-mode-1 | 17,842708 | 30,992658 | 18,007249 | 31,661916 | 104/184; 64/56 | 0,000000000; 0,000000000 | 254,362030 |

| Medians of three separate runs | GPU 0 → 1, ms | Δ GPU, ms | p99 0 → 1, ms | Δ p99, ms |
|---|---:|---:|---:|---:|
| run | 17,868228 → 17,842708 | -0,025520 | 26,988666 → 30,843819 | +3,855153 |
| fly | 17,874124 → 17,944811 | 0,070687 | 27,254528 → 31,570125 | +4,315597 |

On **run Near  Tail = 0 texture-second in 3/3 ON**, requirement passed; on **fly also 0 in 3/3**.  Near Tail — 0 in all counts. Maximum ON: **23/23/22** on run, **15/15/15** on fly. Together, the three ON routes yielded **317/550** increases/decreases to run and **194/170** on the two routes fly. Peak Texture Counter for the Session to the End of the Route – **254,362030 MiB** ON vs. **303,011692 MiB** OFF; this is a separate number from the target of the warm probe 192 MiB.

**Profile of CPU Zones**, combined intervals of three repetitions of each mode. In cells, `mean / p99`, ms. Zones are nested and can overlap, they can not be folded; `texture_demand_elapsed_sum` summarises elapsed workflows.  GPU encoder timestamps is turned off in both modes; the table does not set the cost of individual GPU passes.

| Zone | run OFF | run ON | fly OFF | fly ON |
|---|---:|---:|---:|---:|
| fence_poll | 8,716713 / 12,692430 | 8,487870 / 12,638790 | 8,666353 / 12,785412 | 8,318218 / 12,807656 |
| finish_step | 3,042578 / 5,031652 | 3,066677 / 5,347897 | 3,037995 / 4,878513 | 3,068591 / 5,301077 |
| parallel_animation | 2,994308 / 4,978603 | 3,018537 / 5,288911 | 2,988855 / 4,823783 | 3,019053 / 5,246092 |
| tick | 2,538641 / 3,982328 | 2,598688 / 4,067807 | 2,559805 / 4,076605 | 2,596279 / 4,118580 |
| world_logic | 1,579816 / 2,613248 | 1,606314 / 2,666510 | 1,577492 / 2,237765 | 1,609943 / 2,624702 |
| encode | 1,808905 / 12,505507 | 2,079849 / 13,814540 | 1,837749 / 12,568931 | 2,400683 / 14,412719 |
| encode_main | 1,352053 / 12,058161 | 1,625208 / 13,379334 | 1,374834 / 12,132368 | 1,943098 / 13,947793 |
| present | 0,420827 / 2,684772 | 0,382834 / 2,601169 | 0,401099 / 2,700915 | 0,368493 / 2,656710 |
| prepare | 0,294861 / 1,083188 | 0,297346 / 1,092348 | 0,299942 / 1,104250 | 0,301429 / 1,102181 |
| storage_commit | 0,240199 / 0,301730 | 0,240092 / 0,300991 | 0,240035 / 0,301271 | 0,240837 / 0,300689 |
| storage_upload_execution_elapsed | 0,065834 / 0,115500 | 0,065902 / 0,116616 | 0,066160 / 0,114050 | 0,066395 / 0,127281 |
| texture_demand_elapsed_sum | 0,007306 / 0,010438 | 0,007935 / 0,011376 | 0,028899 / 0,033537 | 0,031005 / 0,752228 |
| texture_update | 0,000978 / 0,004438 | 0,002637 / 0,052907 | 0,000981 / 0,004368 | 0,004046 / 0,056333 |
| recycle | 0,001496 / 0,042750 | 0,003783 / 0,050458 | 0,001496 / 0,043477 | 0,005899 / 0,054655 |

The profile contains run **22850 / 22723** and fly **5719 / 5627** intervals OFF/ON. The highest average growth is shown in `encode_main`: run is about **+0,273 ms**, fly **+0,568 ms**. His p99 is growing by about a quarter **1,321/1,815 ms**; p99 `texture_demand_elapsed_sum` on fly — **0,033537 → 0,752228 ms**. The average cost of `texture_update` remains **0,002637/0,004046 ms** ON (run/fly), but this timer does not include background readings of /upload, publication and updating of descriptors. The cause of the entire p99 delta by these wide zones is not separately proven.

**Footage for Claude:** `streaming-shots` OFF/ON, both exit **0**, **8/8 PNG by 800×600**. In every folder `perf-market.png`, `perf-harbour.png`, `perf-forest.png`, `perf-island.png`:

- OFF: [shots-mode-0](../.bench/sw-tex-b2/review-614-r1/shots-mode-0/), [far-island](../.bench/sw-tex-b2/review-614-r1/shots-mode-0/perf-island.png).
- ON: [shots-mode-1](../.bench/sw-tex-b2/review-614-r1/shots-mode-1/), [far-island](../.bench/sw-tex-b2/review-614-r1/shots-mode-1/perf-island.png).

**Contracts and e2e:** Mac-build `Gothic2Notr` exit **0**; Python-summary **12/12  0,28 with**, exit **0**. Ryzen via gq quick, 4 stream / 4 GiB: `gothic-worldbase-contract` — **473 502 triangle, 403 piece, CRC32 c6175151**, mesh/glTF — **8688 assertions**, material — **441 assertions**, final team exit **0**. The existing material contract verifies Tail→Full→Tail, the identity of the /bindless, absence of plug, 3 ring and 4,9/5,1 boundary with, retired/fence, taillessness MIPS=0border Near 1/2 and dynamic owner with an unchanging cell bone and switch to the mandatory Full hero.

Before the final result, **1 material fail**, worldbase and mesh were already held. GDB stopped before assert: the size of the **64/64/64**, but Dynamic received a **(0,0)** cell and **3** queue from a call that the current Static-only source prohibits. Disassembly confirmed the old `Static || textureWorldOwner` branch in the native object left over from preparation with a change in source during assembly. After the forced reassembly `visualobjects.cpp` **sourceless** was repeated, the final team of three contracts ended with the completion of the new model exit 0. The new version of Mac was completed after the fix;  SHA-256 is unchanged in all dimensions.

E2E with all three flags `JIVAT_STREAMING=1 JIVAT_TEXTURE_STREAMING=1 JIVAT_TEXTURE_MIPS=1` and `LLM/ASR/TTS=fake`: `check_walk` **3/3  140 with**, `load_rewind` **4/4  47 with**,  exit **0** on the first actual attempt, without OOM and code 76. After assembly under 2 threads / 4 GiB (**824 with**, game and storygraph) game applications are submitted via gq with **4 stream / 4 GiB**, to fit next to someone else's batch application on a 16 GB in the general limit 20; the line was not bypassed, other people's processes were not affected. Old pre-game preparation/wait-for-play orders cancelled before the game, **0 scenario**.

Raw data, full-time flyby reports and PNG – locally in `.bench/sw-tex-b2/review-614-r1/`. [PR #614](https://github.com/kaifaty/GothicAI/pull/614).


#### 2026-10-31, #614,  2 round: individual slots bindless

Claude it has adopted memory, boot, Near on Tail, /e2e contracts, and the four pairs of OFF/ON, including `perf-island`. p99  1 **+3,855/+4,316 ms** rejected: in all ON it is above OFF, growth falls on the `encode_main`.

**Before correction:** one Mac flyby with previous behavior and added timers, SHA-256 `89fb552d521d69804f5a3aaadc361de238cf0ee450f3105f5473ff4a401d9098`, exit **0**, both routes completed, CSV overflows/alerts no. `bindless_rebuild` spanning `updateBindlessArrays`; the sum of all `DrawBuckets` and attempts between neighboring sent frames gives the cost of reassemblies per frame. Conditions: former APP_CADENCE/FRAME_PROFILE, native Metal, both streaming flags = 1, MIPS=1, GPU_PASSES=0one game.

| Route | Reassembly frames/all | Share | Reassembly cost: mean / p50 / p99 / max, ms | Mean by all means, ms | Recreated texture slots | Buffer-slots |
|---|---:|---:|---:|---:|---:|---:|
| run | 283 / 6967 | 4,062% | 10,681 / 11,049 / 14,999 / 16,907 | 0,434 | 5 795 840 | 24 576 |
| fly | 122 / 1591 | 7,668% | 10,920 / 11,051 / 17,371 / 19,442 | 0,837 | 2 498 560 | 24 576 |

Of these, **282/121** frames are only payload, without buffer slots  **10,704/10,973 ms**, p99 **15,004/17,373 ms** (run/fly), **5 775 360/2 478 080** texture slots. One structural frame per route is **4,227/4,448 ms**. This is a direct measurement of the full function; the `encode_main` wide zone did not allocate such a value by itself. Data: [baseline-mode-1](../.bench/sw-tex-b2/review-614-r2/baseline-mode-1/).

**Correction:** posting and downloading continue at the same pace. Instead of a complete reassembly after epoch – reverse card identity → slots and writing only the affected indices to the bank of the completed frame. Other banks are being restructured after their fence; old-fashioned images remain in the same retired-mechanism. Initial reading and synchronized presentation Full they have not changed, so the probe has been adopted 3+3 repeatless. RT keep up.

**Two series of flybys after correction:**  **6 validation** in order of **0,1,0,1,0,1**, **12/12 exit 0**, **24/24 route completed**, without warning of the report. Within each series, one binar, SHA tested before each launch:

- Series 1: `fea433b944a0f1573f6d7d80015951c40ff35652a45493e93832a577fdafccc4`.
-  2 series, final code: `58831fb300ab352e02215c20ef879d8e18dcee098411950ffe51dff14b204aa1`.

Only guard zero slots are added between series modern Vulkan;  native Metal does not execute it. APP_CADENCE/FRAME_PROFILE ON, `NO_BUILD=1`both streamingflag = 1, `JIVAT_GPU_PASSES=0`, former HD/content, base and window 800×600. Every launch — `pgrep -x Gothic2Notr`.

One initial ON No4 series 2 **excluded**: another session launched PID **79782** in **15:01:08 MSK** before we finished our process **15:02:33**. Data stored in [overlap/fly-4-mode-1](../.bench/sw-tex-b2/review-614-r2/overlap/fly-4-mode-1/). Two more guard finished **75 play-off**, **0 new-look**. Alien trials were unaffected; post-release Mac ON №4 repeated, then completed OFF/ON. In tables and medians only valid runs. Total **13 completed overflights, 1 excluded**, plus separate baseline until corrected.

During the first series, there was a third party Simulator near **100% CPU**compilers around **34–38% each** and WindowServer near **39%**; `pmset` didn't show up thermal/performance warning. These are measurement conditions, not proof that the remaining delta is noise.

| Series/run / MIPS | GPU run, ms | p99 run, ms | GPU fly, ms | p99 fly, ms | Increases/decreases run; fly | Near Tail, texture-second run; fly | Peak texture, MiB |
|---|---:|---:|---:|---:|---|---:|---:|
| 1 / 1 / 0 | 19,919082 | 35,131090 | 20,296832 | 32,721604 | 0/0; 0/0 | 0; 0 | 303,011692 |
| 1 / 2 / 1 | 20,139124 | 41,430135 | 20,191582 | 35,579833 | 93/170; 64/58 | 0; 0 | 254,362030 |
| 1 / 3 / 0 | 18,343749 | 25,050270 | 19,458374 | 30,441563 | 0/0; 0/0 | 0; 0 | 303,011692 |
| 1 / 4 / 1 | 19,925457 | 34,283619 | 20,861332 | 44,761708 | 94/175; 64/55 | 0; 0 | 254,362030 |
| 1 / 5 / 0 | 18,967624 | 30,848420 | 19,598250 | 36,597563 | 0/0; 0/0 | 0; 0 | 303,011692 |
| 1 / 6 / 1 | 18,974083 | 28,301879 | 20,108853 | 31,820061 | 100/182; 64/54 | 0; 0 | 254,362030 |
| 2 / 1 / 0 | 19,509790 | 29,351081 | 17,650540 | 24,649919 | 0/0; 0/0 | 0; 0 | 303,011692 |
| 2 / 2 / 1 | 20,253729 | 31,957447 | 19,953123 | 32,988162 | 95/169; 64/55 | 0; 0 | 254,362030 |
| 2 / 3 / 0 | 18,477666 | 27,417563 | 18,070999 | 24,127258 | 0/0; 0/0 | 0; 0 | 303,761692 |
| 2 / 4 / 1 | 19,607375 | 34,034358 | 21,391541 | 37,371914 | 103/181; 64/57 | 0; 0 | 254,362030 |
| 2 / 5 / 0 | 19,966936 | 34,245814 | 18,210332 | 24,637201 | 0/0; 0/0 | 0; 0 | 303,011692 |
| 2 / 6 / 1 | 20,001249 | 32,642410 | 20,393875 | 32,835342 | 100/177; 64/58 | 0; 0 | 254,362030 |

GPU — p50 valid `gpu_ns`; p99 frames - intervals between sent frames with account FenceBusy. The following table is **medians of three separate runs**, not p99 of the combined sample.

| Series/route | GPU OFF → ON, MS | Δ GPU, ms | p99 OFF → ON, MS | Δ p99, ms | OFF +1 ms |
|---|---:|---:|---:|---:|---|
| 1 / run | 18,967624 → 19,925457 | +0,957833 | 30,848420 → 34,283619 | +3,435199 | passed |
| 1 / fly | 19,598250 → 20,191582 | +0,593332 | 32,721604 → 35,579833 | +2,858229 | passed |
| 2 / run | 19,509790 → 20,001249 | +0,491459 | 29,351081 → 32,642410 | +3,291329 | passed |
| 2 / fly | 18,070999 → 20,393875 | +2,322876 | 24,637201 → 32,988162 | +8,350961 | passed |

** p99 OFF +1 ms target not completed on both routes in both series.** GPU also included for Claude: in the second series run **+0,491459 ms**, fly **+2,322876 ms**. The results are not automatically accepted as noise. By order of Claude, both series are completed; further decision - after these tables and profile.

**Near  Tail — 0 texture-seconds on run and fly in all 6/6 valid ONs**, peak — 0. Peak bytes ON – **254,362030 MiB**, OFF – to **303,761692 MiB**; this is the session peak of the route not received by the **164,0195 MiB** warm probe. Initial reading/downloading has not changed, probe 3+3 never repeated.

**The cost of updating slots, the amount of all DrawBuckets:** the sample size is only the frames with `bindless_patched_slots > 0`. Full-reassemblies after the change in the structure and warming up of the second personnel bank remain; payload they don't just start them off.

| Series/Itinerary ON | Recorded footage/all | Slots recorded | Patch mean / p50 / p99 / max, ms | Full-rebuild staff OFF/ON |
|---|---:|---:|---:|---:|
| 1 / run | 1628 / 20019 | 8305 | 0,008196 / 0,005708 / 0,042392 / 0,239083 | 6 / 6 |
| 1 / fly | 715 / 4831 | 4690 | 0,008279 / 0,005792 / 0,037793 / 0,129708 | 6 / 6 |
| 2 / run | 1649 / 19973 | 8120 | 0,009673 / 0,005875 / 0,049237 / 1,805417 | 6 / 6 |
| 2 / fly | 724 / 4824 | 4732 | 0,008453 / 0,005917 / 0,037773 / 0,349584 | 6 / 6 |

Previous payload-only complete reassemblies cost on average **10,704/10,973 ms** (run/fly baseline). On the final code, the recording of the desired slots — **0,009673/0,008453 ms**. This eliminates the measured cost of reassembly; the number alone does not prove the passage of the total p99.

**Profile of CPU Zones:** combined intervals of three repetitions of each mode; `mean / p99`, ms. Zones are nested/overlapped, they can not be folded; `texture_demand_elapsed_sum` includes elapsed workflows. Detailed GPU encoder timestamps is turned off in both modes, GPU passes separately are not measured by this table.

 **1**: run OFF/ON **20957/20019**, fly **5010/4831** intervals.

| Zone | run OFF | run ON | fly OFF | fly ON |
|---|---:|---:|---:|---:|
| encode_main | 1,383095 / 2,428565 | 1,438133 / 2,767533 | 1,457727 / 2,661283 | 1,500933 / 2,708187 |
| encode | 2,256670 / 9,484202 | 2,558222 / 12,315171 | 2,511134 / 11,300843 | 2,772835 / 13,415337 |
| bindless_rebuild | 0,000698 / 0,000000 | 0,000798 / 0,000000 | 0,002996 / 0,000000 | 0,004015 / 0,000000 |
| bindless_patch | 0,000034 / 0,001792 | 0,000667 / 0,011429 | 0,000042 / 0,002079 | 0,001226 / 0,020654 |
| fence_poll | 7,631700 / 12,462985 | 7,481056 / 13,042907 | 7,408091 / 12,671040 | 7,432904 / 13,661354 |
| finish_step | 4,949561 / 14,287608 | 5,518853 / 17,295872 | 5,526698 / 15,131144 | 5,874891 / 16,813816 |
| parallel_animation | 4,889465 / 14,209142 | 5,454211 / 17,215470 | 5,461137 / 15,064141 | 5,808454 / 16,752254 |
| tick | 3,007131 / 5,681241 | 3,132463 / 6,309455 | 3,204630 / 5,975370 | 3,270526 / 6,284721 |
| world_logic | 1,790022 / 3,684838 | 1,839308 / 3,926599 | 1,857388 / 3,622894 | 1,910200 / 4,141663 |
| prepare | 0,386293 / 1,369471 | 0,412037 / 1,386129 | 0,431889 / 1,462064 | 0,450476 / 1,432159 |
| texture_update | 0,000956 / 0,005333 | 0,002645 / 0,044334 | 0,000984 / 0,005742 | 0,004251 / 0,048766 |
| texture_demand_elapsed_sum | 0,010027 / 0,014309 | 0,011529 / 0,016527 | 0,039891 / 1,748503 | 0,046199 / 2,056837 |
| recycle | 0,001025 / 0,033662 | 0,002707 / 0,048470 | 0,001186 / 0,034413 | 0,004687 / 0,060034 |
| present | 0,198242 / 1,599713 | 0,406827 / 0,264228 | 0,508676 / 0,384261 | 0,137112 / 0,283837 |

 **2**: run OFF/ON **20682/19973**, fly **5642/4824** intervals.

| Zone | run OFF | run ON | fly OFF | fly ON |
|---|---:|---:|---:|---:|
| encode_main | 1,348117 / 2,336746 | 1,398258 / 2,618211 | 1,254277 / 1,649284 | 1,458159 / 3,130643 |
| encode | 2,057845 / 7,370074 | 2,297182 / 9,546538 | 1,785658 / 3,450918 | 2,585450 / 11,314414 |
| bindless_rebuild | 0,000826 / 0,000000 | 0,000985 / 0,000000 | 0,002652 / 0,000000 | 0,003369 / 0,000000 |
| bindless_patch | 0,000033 / 0,001625 | 0,000799 / 0,013065 | 0,000037 / 0,001375 | 0,001269 / 0,019157 |
| fence_poll | 8,316015 / 13,189384 | 7,968881 / 13,452183 | 8,465604 / 12,459739 | 7,629082 / 13,357669 |
| finish_step | 4,663413 / 13,454838 | 5,279674 / 15,048378 | 3,513910 / 8,359317 | 5,884343 / 15,900675 |
| parallel_animation | 4,603775 / 13,370241 | 5,216117 / 14,976383 | 3,460969 / 8,302929 | 5,816272 / 15,827158 |
| tick | 3,017905 / 5,716832 | 3,159070 / 6,326676 | 2,712775 / 4,712597 | 3,232378 / 6,414033 |
| world_logic | 1,801501 / 3,617015 | 1,862398 / 4,035648 | 1,644800 / 2,726814 | 1,912091 / 4,092286 |
| prepare | 0,403641 / 1,383730 | 0,423882 / 1,446020 | 0,335458 / 1,220259 | 0,455469 / 1,511407 |
| texture_update | 0,000954 / 0,005334 | 0,002509 / 0,045970 | 0,000886 / 0,004792 | 0,004233 / 0,050087 |
| texture_demand_elapsed_sum | 0,010139 / 0,015124 | 0,011723 / 0,017826 | 0,031048 / 0,601344 | 0,045490 / 1,929573 |
| recycle | 0,001006 / 0,032149 | 0,002563 / 0,049470 | 0,000989 / 0,032542 | 0,004376 / 0,055083 |
| present | 0,342952 / 1,415437 | 0,152913 / 1,108063 | 0,404588 / 2,518371 | 0,121013 / 0,688462 |

After fixing p99 `encode_main` in the second series, **2,336746 → 2,618211 ms** run (**+0,281465**) and **1,649284 → 3,130643 ms** fly (**+1,481359**). The common zone of `encode` delta p99 **+2,176465/+7,863496 ms**;  `finish_step` — **+1,593540/+7,541358 ms**, parallel animation — **+1,606142/+7,524229 ms**. `bindless_patch` all the staff - p99 **0,013065/0,019157 ms** ON, `texture_update` — **0,045970/0,050087 ms**. Previous complete reassembly no longer explains the remaining delta. The source of the delta of the wide CPU zones and GPU is not established by this profile; next measurement, including upload background and GPU passes, remains a solution Claude. There is no reason to declare the remainder noise. RT/GI switched off.

Raw data and staffing reports: [series 1](../.bench/sw-tex-b2/review-614-r2/series-1/), [series 2](../.bench/sw-tex-b2/review-614-r2/series-2/). [PR #614](https://github.com/kaifaty/GothicAI/pull/614).

**Reviews of the round final code 2:** Mac `Gothic2Notr`, APP_CADENCE/FRAME_PROFILE ON, exit **0**, SHA-256 `58831fb300ab352e02215c20ef879d8e18dcee098411950ffe51dff14b204aa1`. Ryzen, gq quick **4 stream / 4 GiB**, three-point exit **0**: worldbase **473 502 triangle/ 403 piece / CRC32 c6175151**, mesh/glTF **8688 assertions**, material/texture **434 assertions**. The existing material contract reads different colors of the two slots via GPU: the modified gets a new payload, the neighboring one retains its native handle and the color; the previously recorded bank reads the old payload before fence.  Tail→Full→Tail, identity materials/bakes tested and no premature release. The first run to the last guard also passed (**446 assertions** material); difference of number - iterations of expectation, not coverage. Before the final run of `vdescriptorarray.cpp.o` reassembled, SHA-256 local and remote file matched. New API modern Vulkan flatly reject `set(nullptr)` instead of silently preserving the former handle;  Full/Tail substitutions are not empty payload. There was no Windows test for DX12.

E2E on the same final code, cache `1b5a8a4d490c`,  streaming flag and MIPS = **1**, `LLM/ASR/TTS=fake`: `check_walk` **3/3  134 with**, `load_rewind` **4/4  48 with**, first actual attempts exit **0**, without OOM/code 76. gq **4 stream / 4 GiB**, waiting for the **224/21 with** window, preparation **474 with**. Previous preparations cancelled before game only to include two-line guard;  Ninja completed objects saved, **0 scenario** until final launch. The queue was not complete, other people's processes did not touch.


#### 2026-10-31, #614,  3 round: memory pressure and asynchronous upload

By decision Claude partial bindless- round slots 2 persistence. To test the hypothesis about runtime-upload, read intervals /upload and Complete/Ready/Publish events on the frame profile clock were added. The binary of previous behavior with these tags is saved separately: SHA-256 `df7111cb41cdef5b79a162f20a36323f210707476dbedeb323e14bbac851d8ba`; changes to the code don't change this baseline.

The downgrade is now launched only above the 192 MB target, by LRU among the permissible Far;  3 and 5 rings remain valid. No longer extended-distance bypass for precise distance: the previous Far-band 4 is saved. Runtime-upload Metal is sent to a separate queue with completion fence; posting is ready without blocking CPU.

**Round code checks 3:** Mac `Gothic2Notr`, APP_CADENCE/FRAME_PROFILE ON, exit **0**, SHA-256 `34eba7b79fab5a687b1a4ddb3b85b8775e36e43aba6f36e81b744ad77c6aad1c`. Profile summary: **11/11  0,22 with**, including multiple frame crossings, FenceBusy, `[left,right)` border events and sidecar exclusion from the main inputs CSV. Without sidecar, previous reports do not change.

Ryzen  gq **4 stream / 4 GiB**: Three **3/3, exit 0** contracts, first attempt. Worldbase — **473 502 triangle/ 403 piece / CRC32 c6175151**, mesh/glTF — **8688 assertions**, material/texture — **407 assertions**. Added to keep Full below target env target=192 top-up config=0,  3 ring under pressure LRU last Full demand, Near protection and new 5 delay after it is withdrawn, `uploadReady` before binding; previous GPU Slots and fence Checks are saved. Source hashes locally and on Ryzen matched.

E2E on the final `2e255006f9a3…` engine, all three streaming/mips = **1**, `LLM/ASR/TTS=fake`: `check_walk` **3/3  133 with**, `load_rewind` **4/4  46 with**, first actual attempts, exit **0**. Preparation of **547 with**, waiting for the window **51/2 with**, gq **4 stream / 4 GiB**. Errors, OOM, exit 76 and cancellations of their applications in the round; applications are completed Ryzen left **22,5 GiB** freely.

**Mac-measurements are blocked by the test bench conditions.**  `ps -Ao pcpu,comm -r | head` was tested before the launch and `pgrep -x Gothic2Notr`. The quiet window with one of our processes did not work out; other people's processes didn't stop. Examples of pre-launch observations (MSK):

| Time | Gothic2Notr | High third-party load, CPU |
|---|---|---|
| 15:57:50 | play-off, 193% | Android Emulator 28% |
| 16:01:13 | play-off, 177% | Android Emulator 63%, iOS Simulator 43%, Chrome 59% |
| 16:12:18 | play-off | clang 86/84/80%, Node 176% |
| 16:19:43 | play-off, 196% | WindowServer 39% |
| 16:30:15 | absent | Blender 646%, VM 38% |
| 16:36:29 | play-off | Blender 681%, MTLCompilerService 44% |

First move to 16:36 MSK ends without launches Mac. After resuming, eight attempts of saved baseline tagged are ruled out due to someone else's game or third-party process above 100% CPU; there is no net result of the previous synchronous path. According to the updated Claude solution, the main probe and flyby were transferred to Ryzen, and Mac was left for four launches of the final Metal path. Save baseline: [baseline-bin/Gothic2Notr](../.bench/sw-tex-b2/review-614-r3/baseline-bin/Gothic2Notr). [PR #614](https://github.com/kaifaty/GothicAI/pull/614).

##### Continuation: Ryzen / Vulkan

 **3 main + 3 branch**, `scripts/loadprobe.sh ryzen work:NEWWORLD:par`, `gq quiet`, **4 stream / 4 GiB**, all streaming/mips flags **1**. Export main — `bdd029659adc0462e425ad114a2989eadfbddad7`, branch - unchanged code `e4c8cc6d4`.  content/HD workers are the same; base `ea8c24940fb0ddcaf787e842f96babea96a5d639086fda0b69ceb4f765f77220`. APP_CADENCE ON, FRAME_PROFILE OFF. SHA-256 binarium: main `0ddab0965e5316cbb127d1301315ca35254375abff2a068303a368b858609e92`, branch `22da5904318249f01daa0225a3b440552ef9558a3444279da09d165eab9e4842`. Assemblies taken from the finished cache; all six game launches exit **0**.

Memory is a `stream_warm_5s` point, MIB. Time – from the beginning of the session to `session_end` on exact `t_ms`, without rounding CSV to hundredths. GPU herein means the allocation of Vulkan, without comparing with Metal shared/private.

| Version/repeat | Download, with | Live textures, MiB | Malloc in use, MiB | GPU, MiB |
|---|---:|---:|---:|---:|
| main, 1 | 5,4332 | 302,636 | 572,647 | 1040,800 |
| main, 2 | 5,7743 | 302,636 | 571,171 | 1043,600 |
| main, 3 | 5,7414 | 302,636 | 571,074 | 915,800 |
| branch, 1 | 5,8110 | 164,332 | 580,058 | 915,700 |
| branch, 2 | 5,7042 | 164,332 | 579,451 | 1043,900 |
| branch, 3 | 5,7704 | 164,332 | 579,260 | 915,900 |
| **median main** | 5,7414 | 302,636 | 571,171 | 1040,800 |
| **Median branch** | 5,7704 | 164,332 | 579,451 | 915,900 |

The purpose of living textures **≤192 MB passed in all 3/3**: **164,332 MiB**,  Full **155,032**, Tail **9,300**, Full due to ring 2 **139,759 MiB**. Savings to main **138,304 MiB**. Median download **5,7414 → 5,7704 with**, **+0,0290 s ≤0,1 with**, goal passed. Malloc **571,171 → 579,451 MiB**, **+8,280 MiB**:  **+8 MBA not passed** target, exceeding **0,280 MiB**. GPU **1040,8 → 915,9 MiB**; the individual values are in the range **915,7–1043,9 MiB**. Claude I took the Ryzen part after receiving these numbers.

Before the third probe branch one preparation broke off SSH/rsync (`Broken pipe`), **32,621  0 games / 0 gq launches**. The unaltered replay went with exit **0**; transportation training excluded from game attempts. Data: [main 1–3](../.bench/sw-tex-b2/review-614-r3/ryzen/main-load-1/), [branch 1–3](../.bench/sw-tex-b2/review-614-r3/ryzen/branch-load-1/); the neighboring directories have `-2` suffixes and `-3`.

**Flying Ryzen 3950X / RTX 3080, Vulkan:** six launches of `scripts/bench.sh streaming-flythrough`, `gq quiet`, **4 stream / 4 GB / 4 GiB VRAM**, visible window **800×600**, APP_CADENCE/FRAME_PROFILE ON, both streaming flags **1**, MIPS strictly **0,1,0,1,0,1**. One binar SHA-256 `cfe0d191a9fb84d48f4ef000a860d4c2ebf2b5ac10ae43cc1f326b6e6334a3af`; profile **953 with**, `gq fd4d3c843297`, exit **0**. All **6/6** launches and **12/12** routes completed, overflow **0** alerts report **0**. GPU timestamps  Vulkan CSV is not filled in; the table contains frame intervals, MS. Vulkan uses the old asynchronous upload; the Metal queue is checked by Mac.

| Running / MIPS | run p50 | run p99 | run max | fly p50 | fly p99 | fly max |
|---|---:|---:|---:|---:|---:|---:|
| 1 / 0 | 10,399 | 12,979 | 25,728 | 10,468 | 13,289 | 26,511 |
| 2 / 1 | 10,475 | 13,139 | 24,593 | 10,506 | 13,259 | 28,763 |
| 3 / 0 | 10,489 | 13,571 | 27,869 | 10,677 | 14,637 | 26,524 |
| 4 / 1 | 10,393 | 12,840 | 21,772 | 10,421 | 13,391 | 26,318 |
| 5 / 0 | 10,396 | 12,695 | 29,344 | 10,454 | 12,961 | 19,296 |
| 6 / 1 | 10,469 | 12,801 | 22,326 | 10,437 | 14,569 | 19,756 |
| **Summary 0** | 10,399 | 12,979 | 29,344 | 10,468 | 13,289 | 26,524 |
| **Summary 1** | 10,469 | 12,840 | 24,593 | 10,437 | 13,391 | 28,763 |

 p50/p99 is the median of three mode runs, max is the largest frame among the three. Median p99: run **12,979408 → 12,839719 ms (−0,139689)**, fly **13,288871 → 13,390869 ms (+0,101998)**. Goal **ON ≤ OFF +1 ms covered on both routes**. Individual staff maxims do not replace this check.

| Mode/route | Elevations | Downgrades | Upload pass-through | Near at Tail, peak/texturosecond |
|---|---:|---:|---|---|
| OFF / run | 0 | 0 | 34 / 37 / 33 | 0 / 0 |
| OFF / fly | 0 | 0 | 10 / 11 / 11 | 0 / 0 |
| ON / run | 136 | 208 | 344 / 344 / 344 | 0 / 0 |
| ON / fly | 66 | 56 | 122 / 122 / 122 | 0 / 0 |

The ON increases/decreases are the same in all three runs; Near on Tail **0 texture-seconds on all 6 ON routes**. Upload includes the usual reboots 7? Missing→Full in OFF: for example, the first OFF/run has **34 reload / 38 evict**, OFF/fly — **10/10**. Session peak: OFF **303,012 MiB**, ON **254,362 MiB**. On the end run Full/Tail **230,004/4,564 MiB**, fly **240,171/3,929 MiB**. In the first ON pass, the current live bytes run **214,716–254,362 MiB**, fly **244,099–254,159 MiB**: pressure condition above 192 MB is true on **100%** of both routes. This goal does not limit protected/hold Full, and on this track does not turn off most of the downgrades run.

**Comparison of upload and Worst Staff Vulkan.** Below are combined the full intervals of the three runs of each mode; p99 s/no event calculated by combined groups. The last column is the 1% matching of the longest intervals of each individual pass, with the number of frames rounded up. This is a temporal connection: a long interval itself often intersects with the work of the flow, the causality of such a table is not established. Read/Upload are carried out in the working stream; Complete — return; Ready/Publish marked mainstream. Complete in this sample, it falls within the same ranges as Upload.  Vulkan Ready indicates API ’s readiness to use the resource; the completion of a Metal-copy queue is only checked by Mac. Boundaries are full intervals of sent `[left,right)` frames, so edge publications may differ from route counters per unit.

| Mode/route | Event | S/no footage | p99 s, ms | p99 without, miss | In 1%, the worst |
|---|---|---:|---:|---:|---:|
| OFF/run | Upload | 104 / 35945 | 12,990 | 13,081 | 1/362 |
| OFF/fly | Upload | 32 / 8864 | 13,209 | 13,647 | 0/90 |
| ON/run | Read or Upload | 1046 / 35018 | 15,813 | 12,895 | 24/362 |
| ON/run | Upload / Complete | 1032 / 35032 | 13,943 | 12,902 | 19/362 |
| ON/run | Ready | 1032 / 35032 | 12,652 | 12,930 | 7/362 |
| ON/run | Publish | 1031 / 35033 | 12,521 | 12,939 | 5/362 |
| ON/fly | Read / Upload / Complete | 366 / 8608 | 17,254 | 13,616 | 14/91 |
| ON/fly | Ready | 366 / 8608 | 13,499 | 13,888 | 3/91 |
| ON/fly | Publish | 366 / 8608 | 15,317 | 13,820 | 4/91 |

**Zone profile Vulkan:** p99 each zone, then the median of three runs, MS. Contributed and parallel elapsed they do not add up to the duration of the frame.

| Zone | run OFF | run ON | fly OFF | fly ON |
|---|---:|---:|---:|---:|
| `encode` | 2,4452 | 2,4709 | 2,4668 | 2,5572 |
| `encode_main` | 2,2010 | 2,2104 | 2,2045 | 2,2865 |
| `finish_step` | 5,6032 | 5,5325 | 5,5249 | 5,5329 |
| `parallel_animation` | 5,5386 | 5,4739 | 5,4668 | 5,4646 |
| `fence_poll` | 0,0150 | 0,0155 | 0,0150 | 0,0148 |
| `texture_update` | 0,0017 | 0,0525 | 0,0061 | 0,0546 |
| `bindless_patch` | 0,0000 | 0,0040 | 0,0000 | 0,0041 |
| `bindless_rebuild` | 0,0000 | 0,0000 | 0,0000 | 0,0000 |

Data and staff reports of all six runs: [Ryzen series-1](../.bench/sw-tex-b2/review-614-r3/ryzen/series-1/). Correlation is calculated from the same `frameprofile.csv` and `.texture.csv`, without additional games, script changes, speed, window or 20 000 record limit.

**Repeat e2e on the final code `e4c8cc6d4`:** `scripts/ryzen.sh e2e`, `check_walk` **3/3  134 with**, `load_rewind` **4/4  46 with**, exit **0**, first attempts, both streaming flags and MIPS **1**, `LLM/ASR/TTS=fake`. Cache `2e255006f9a3…`, factually linarian SHA-256 `22da5904318249f01daa0225a3b440552ef9558a3444279da09d165eab9e4842`. gq **4 stream / 4 GB / 2 GiB VRAM**, window-stop **306/182 with**; preparation from **0 with** cache, no /OOM/76 errors.

##### Continuation: Mac / Metal

Claude received the Ryzen part: memory, p99, Near on Tail and e2e. For Metal, the starting criterion has been changed: no alien `Gothic2Notr` and no process above it **300% CPU**; compilers, Claude and WindowServer do not exclude the launch of the. `pgrep -x Gothic2Notr`, `ps -Ao pcpu,comm -r | head`  `sysctl -n vm.loadavg` is checked before launch; during the game, every **5 with**.  load average splash per 1 minute **>12** or someone else's game tags the entire 0,1 pair for replay. Busy pre-launch is checked via **3 minute**, the waiting limit — **2 hour**. The alien processes did not stop.

The final final criteria is still very strict Metal-ways **17 actual launches** between **19:58:13–21:46:32 MSK** they were removed, and the pure completed **0**; **12** exceptions include other people's play. Eight separate attempts of the old baseline are described above. After changing the criterion, two pairs are performed and each pair affected by the background is repeated; the first pair did not re-run the second.

**MacBook Pro / Apple M1 Pro, Metal**,  SHA-256 `34eba7b79fab5a687b1a4ddb3b85b8775e36e43aba6f36e81b744ad77c6aad1c` binar, unchanged code `e4c8cc6d4`, APP_CADENCE/FRAME_PROFILE ON, **800×600** window, both streaming flags **1**. `BENCH_HOST=local NO_BUILD=1 scripts/bench.sh streaming-flythrough`, MIPS  **0,1** is alternated in each pair, `texture_target_mb=192`. All **8/8** completed launches, **16/16** routes have exit **0** warnings report **0**. No alien game was found in these launches.

**The load Mac.**  `1.2 / 0` is the first pair, the second attempt, MIPS=0. Load average written down **1 / 5 / 15 minute**. All attempts remain in the table; the last complete pair attempts (`1.2`, `2.3`) are used in the summary. They are also marked with background, so their numerical comparison is not declared a pure acceptance.  `2.2` catalog contains only pre-launch waiting; it's not a game. Expectation of process above 300% CPU before replay — **247 with**.

| Couple. Attempt / MIPS | Beginning and ending, MSK | Load up to: 1/5/15 | Load after: 1/5/15 | Peak load 1 min | Status |
|---|---|---:|---:|---:|---|
| 1.1 / 0 | 21:57:06–22:00:22 | 11,89 / 20,07 / 19,91 | 30,36 / 23,18 / 21,02 | 44,04 | load >12 |
| 1.1 / 1 | 22:00:23–22:03:34 | 30,36 / 23,18 / 21,02 | 15,12 / 18,04 / 19,17 | 30,36 | load >12 |
| 1.2 / 0 | 22:03:44–22:06:59 | 14,36 / 17,79 / 19,07 | 10,81 / 14,87 / 17,57 | 15,25 | load >12 |
| 1.2 / 1 | 22:06:59–22:10:14 | 10,81 / 14,87 / 17,57 | 14,38 / 15,76 / 17,49 | 19,47 | load >12 |
| 2.1 / 0 | 22:10:15–22:13:30 | 14,38 / 15,76 / 17,49 | 91,67 / 42,12 / 27,31 | 106,88 | load >12 |
| 2.1 / 1 | 22:13:30–22:16:46 | 91,67 / 42,12 / 27,31 | 14,95 / 27,63 / 24,16 | 91,67 | load >12 |
| 2.3 / 0 | 22:21:02–22:24:19 | 13,03 / 19,89 / 21,60 | 17,03 / 23,82 / 23,33 | 44,51 | load >12 |
| 2.3 / 1 | 22:24:19–22:27:35 | 17,03 / 23,82 / 23,33 | 12,70 / 18,65 / 21,25 | 20,47 | load >12 |

The first OFF of the second pair crossed with Blender around **656% CPU**: load average in 1 minute reached **106,88**. Before the next start of the processes above 300% was not or was fulfilled the wait. Background and load drop make a direct comparison of the original OFF/ON matchless; the second pairs also failed to pass the restriction load >12. After replays, the data is left as is for Claude solution, without further waiting for quiet Mac.

**Staff intervals Metal, MS:**

| Couple. Attempt / MIPS | run p50 | run p99 | run max | fly p50 | fly p99 | fly max |
|---|---:|---:|---:|---:|---:|---:|
| 1.1 / 0 | 17,711 | 28,065 | 1014,628 | 17,033 | 26,187 | 42,484 |
| 1.1 / 1 | 16,813 | 22,164 | 34,976 | 16,683 | 22,132 | 40,358 |
| 1.2 / 0 | 16,983 | 23,472 | 98,136 | 16,884 | 23,539 | 45,779 |
| 1.2 / 1 | 17,184 | 23,941 | 75,025 | 16,944 | 23,944 | 37,380 |
| 2.1 / 0 | 16,616 | 28,548 | 81,732 | 16,695 | 31,521 | 50,631 |
| 2.1 / 1 | 16,990 | 23,550 | 85,893 | 17,556 | 28,437 | 87,861 |
| 2.3 / 0 | 17,717 | 26,029 | 59,458 | 16,769 | 22,874 | 35,586 |
| 2.3 / 1 | 17,035 | 23,792 | 1093,196 | 17,437 | 24,038 | 37,744 |

Summary of each pair’s last full attempt: p50/p99 – the median of **two-way** mode launches, max – the largest frame among the two; GPU p50 — median of two report values.

| Route / MIPS | p50, ms | p99, ms | max, ms | GPU p50, ms |
|---|---:|---:|---:|---:|
| run / 0 | 17,350 | 24,751 | 98,136 | 18,604 |
| run / 1 | 17,109 | 23,867 | 1093,196 | 18,312 |
| fly / 0 | 16,827 | 23,206 | 45,779 | 17,968 |
| fly / 1 | 17,191 | 23,991 | 37,744 | 18,387 |

Difference in median p99 ON−OFF: run **−0,884 ms**, fly **+0,785 ms**. The goal is **≤+1 ms** for each route. Numerically both routes in admission; Claude takes the Metal series with marked background, Near on Tail 0 and 8/8 launches without drops.

Second highs saved: **1014,628 ms** in OFF `1.1/run` and **1093,196 ms** in ON `2.3/run`.  `present` is **1001,645/1076,282 ms** in these intervals, and all five texture markers and workflow activity are absent. The reason for the pause in `present` is not established by this profile; these images are included in the table and the percentiles.

**Residence and upload in the last couples attempts.** Near  Tail is indicated as the peak number of textures/texture-seconds, separately run and fly. Upload — the number of start CPU loading calls on the sidecar route, not the duration of the work GPU. Peak bytes is the largest of both routes.

| Couple. Attempt / MIPS | run ↑ / ↓ | fly ↑ / ↓ | Upload run / fly | Near run: peak | Near fly: peak | Peak texture, MiB |
|---|---:|---:|---:|---:|---:|---:|
| 1.2 / 0 | 0 / 0 | 0 / 0 | 52 / 13 | 0 / 0,000 | 0 / 0,000 | 303,012 |
| 1.2 / 1 | 108 / 188 | 65 / 58 | 296 / 124 | 0 / 0,000 | 0 / 0,000 | 254,362 |
| 2.3 / 0 | 0 / 0 | 0 / 0 | 54 / 13 | 0 / 0,000 | 0 / 0,000 | 303,012 |
| 2.3 / 1 | 109 / 189 | 65 / 58 | 298 / 124 | 0 / 0,000 | 0 / 0,000 | 254,362 |

**Async Metal:** both ON-repeated completed run and fly, downloads, wait for availability and publication; falls, freezes before timeout and errors report no. This checks the execution of the separate blit and completion fence queues under real load. The Ready strings in correlation below mark the observation of completed Metal fence before publication; Complete —  CPU returns that GPU itself does not expect.

**Correlation Metal.** Full intervals of the last two launches of each mode are combined. p99 s/no event calculated for these groups; last column - intersections with 1% of the worst frames of each individual pass (number of frames rounded up). Long intervals are often crossed with flow; time coincidence does not establish causality. Here is a measured Metal path with a separate queue upload; Vulkan-numbers above are not included here.

| Mode/route | Event | Events | S/no footage | p99 s/no, ms | In 1%, the worst |
|---|---|---:|---:|---:|---:|
| OFF/run | Upload | 106 | 106 / 14444 | 24,634 / 24,890 | 1/146 |
| OFF/fly | Upload | 26 | 27 / 3738 | 21,046 / 23,377 | 0/38 |
| ON/run | Read or Upload | — | 749 / 14004 | 24,898 / 23,746 | 11/149 |
| ON/run | Upload | 594 | 643 / 14110 | 24,076 / 23,819 | 7/149 |
| ON/run | Complete | 594 | 594 / 14159 | 23,848 / 23,831 | 6/149 |
| ON/run | Ready | 596 | 596 / 14157 | 24,735 / 23,772 | 8/149 |
| ON/run | Publish | 592 | 592 / 14161 | 23,399 / 23,846 | 4/149 |
| ON/fly | Read or Upload | — | 635 / 3048 | 24,238 / 23,946 | 7/38 |
| ON/fly | Upload | 248 | 266 / 3417 | 24,067 / 24,023 | 3/38 |
| ON/fly | Complete | 248 | 248 / 3435 | 24,166 / 23,978 | 3/38 |
| ON/fly | Ready | 248 | 248 / 3435 | 24,828 / 23,793 | 5/38 |
| ON/fly | Publish | 246 | 246 / 3437 | 23,399 / 24,132 | 2/38 |

**Zone profile Metal:** p99 zone, then the median of the last two launches of the mode, MS. Contributed and parallel elapsed they do not add up to the duration of the frame.

| Zone | run OFF | run ON | fly OFF | fly ON |
|---|---:|---:|---:|---:|
| `encode` | 2,9412 | 2,5490 | 2,8023 | 2,4747 |
| `encode_main` | 1,8113 | 1,6331 | 1,7335 | 1,6425 |
| `finish_step` | 8,4390 | 7,6459 | 6,5597 | 6,9340 |
| `parallel_animation` | 8,3697 | 7,5817 | 6,4975 | 6,8697 |
| `fence_poll` | 13,0120 | 12,9550 | 13,0782 | 13,4065 |
| `texture_update` | 0,0107 | 0,0464 | 0,0058 | 0,0483 |
| `bindless_patch` | 0,0014 | 0,0093 | 0,0012 | 0,0096 |
| `bindless_rebuild` | 0,0000 | 0,0000 | 0,0000 | 0,0000 |

Staff reports, load average, CPU images and sidecar: [Metal relaxed](../.bench/sw-tex-b2/review-614-r3/metal-relaxed/), [launcher](../.bench/sw-tex-b2/review-614-r3/metal-relaxed-orchestration.log). Previous excluded attempts: [orchestration.log](../.bench/sw-tex-b2/review-614-r3/orchestration.log). Script, speed, window size and profile limit were unchanged. After the final measurements, the engine code is unchanged; Ryzen-/e2e and Mac build contracts are code-related.

#### 2026-10-31, 7b-2: Acceptance and Combination with the Cache of Conflict

Claude the final Metal series was **8/8** without falls p99 run **−0,884 ms** / fly **+0,785 ms**, Near on Tail **0**; Ryzen-part previously accepted. Malloc **+8,280 MiB** adopted with texture economy **138,304 MiB**. External `base importer format differs` check recognized as test bench preparation failure, not defect PR. No new performance measurements are required.

Combined `origin/main` (`5e938309b`), including the solid collision cache [#623](https://github.com/kaifaty/GothicAI/pull/623). Documentation conflicts are resolved by saving **4?/4b** and **7b** lines, both descriptions of current behavior, and both journals.

Checks of the combined code `ccb188030`: `Gothic2Notr` on Mac — **exit 0**, `RelWithDebInfo`, APP_CADENCE/FRAME_PROFILE ON.  Ryzen has prepared and tested a new base print **`15cdc40c93c19f3287ef0495111ecb098a556ad2d822f633accceac04bd9bae5`**, the format of the importer **`a18b6aff77ad61a83d4ae6250d8111b271b21437de293ba513459682746b5e67`**; fresh `build/jivat/content-convert`, individual task caches and its storage. Preparation of the **321,41 with** base: import of **103,775 with**, publication **217,582 with**, exit **0**.

`gothic-material-texture-test` — **523 assertions / 16,99 with**, `gothic-worldbase-contract` — **473 502 triangle / 403 piece / CRC32 c6175151 / 10,70 with**, both **exit 0**First actual attempts. Fixtures run with `JIVAT_CONTENT=` and clearly fixed verified base; the old base did not get into these checks. New productivity measurements after consolidation — **0**.

The final `SCENARIO=check_walk scripts/ryzen.sh e2e` on the combined code is **3/3**,  **0**, **141 with**, exit **0** errors, first game attempt. `JIVAT_STREAMING=1 JIVAT_TEXTURE_STREAMING=1 JIVAT_TEXTURE_MIPS=1`, `LLM/ASR/TTS=fake`; A tested new `15cdc40c…` database is selected from a separate cache e2e. gq `c7eb4964df5d`, waiting for **2148 with** queue separately from the script. Preparation of the engine and story tool **852 with** ( **733/116 with**), cache `28d08507db90…`, binar SHA-256 `4cfa9b2c5e7ab43eb2c24c91d984853508201f52182ee55bdc9b42c9fdb1c8b5`. After the inspection, only the documentation was changed.


### Step 1paragraph 5a - breakdown of loading vobow

2026-11-01. Measurement only, without changing the creation/order vobs, representations, physics and scripts. `work:NEWWORLD:par`, three new processes in each machine; main for comparison, `a26454543`, the final implementation of meters — `6f95b11d6d`.  fingerprint `7d2c94ec6ffd4acf53f7c78db00f390b92298c0013fc1f90d52155fb7b3ee3e4` is the same as the current importer main (`a18b6aff77ad61a83d4ae6250d8111b271b21437de293ba513459682746b5e67`);  `work` set, staffed content substitutions/HD/fracture. Mac — Apple M1 Pro, Metal; Ryzen — 3950X / RTX 3080, Vulkan, via `gq quiet`. Ryzen failed to get a queue clearance; the fields below are not the results of measurement.

Mac before each actual launch, verified through `pgrep -x Gothic2Notr` and process list: no other game or process above 300% CPU. The release of someone else’s game was waiting with verification once in 3 minutes; race between check and launch caught by built-in wait, your launcher stopped before the game launches. Final runs of `vobs`: **3792,4 / 4497,6 / 2237,7 ms**, median **3792,4 ms**. The total Mac spread is stored in the data, no runs were selected; 3% control is required on Ryzen, Mac comparison with main is not available here.

Type counts in the `Vob::load` factory: own time without nested `Vob::load`, including ignored/empty objects in the factory Other. Substages use a separate stack: `ms` eliminates nested substages, `inclusive_ms` retains full time. `kind=miss_part` — an additional slice of only operations within `loadMesh miss`, since the common substages also include decals and PFX. Atomic counters, unique keys protected mutex. Prototype loading synchronously under existing recursive mutex; Jolt waiting for internal workers inside an external timer. The background Far landscape packaging, already running at the same time as `vobs`, is not instrumented with these hooks. The output of lines is after the stop of the stage timer. When the flag is off, hooks return control to hours, classification, TLS, locks and accumulations.

In the tables - medians of the number of calls, own time and the proportions of individual runs (`--vobs --median`). The median fraction may differ from the median time ratio. Number of substages – number of operations at the measuring point: draw-instance — `VisualObjects::get` with buckets/clusters; GPU — buffering/recording groups, not the number of interferences; read — reading/decoding and finding substitutions; shape — preparation of the shell, cook – only cold cooking Jolt. `movable_vobs`, `placed_items` world-wide STARTUP they are separate stages outside of the division; Item instance world items and chest contents caused within `vobs` are counted herein.

| Type | Mac: number | Mac: ms | Mac: % stage | Ryzen: number | Ryzen: ms | Ryzen: % stage |
|---|---:|---:|---:|---:|---:|---:|
| Static mesh | 11431 | 1977.022 | 51.849 | — | — | — |
| Decal | 1405 | 202.808 | 5.510 | — | — | — |
| PFX | 672 | 42.781 | 1.724 | — | — | — |
| Light | 3401 | 2.113 | 0.065 | — | — | — |
| Sound | 540 | 368.025 | 10.701 | — | — | — |
| Mover | 56 | 76.040 | 2.005 | — | — | — |
| Mobsi: container | 159 | 124.516 | 3.324 | — | — | — |
| Mobsi: door | 190 | 65.024 | 1.457 | — | — | — |
| Mobsi: other | 647 | 295.560 | 7.793 | — | — | — |
| Item | 2331 | 630.692 | 15.324 | — | — | — |
| Trigger | 78 | 0.291 | 0.012 | — | — | — |
| Zone | 46 | 0.026 | 0.001 | — | — | — |
| Other | 2332 | 5.428 | 0.185 | — | — | — |

Sum of median types - **3790.324 ms (99.945%)** stage medians. Convergence in individual runs — **99.998868% / 99.994221% / 99.996916%**. Threshold ±5% met. Median sums are not required to add up to the median sum; residue of separate run - root bypass / tree registration and rounding `stage_ms`.

| Substage in all vob's | Mac: number | Mac: ms | Mac: % stage | Ryzen: number | Ryzen: ms | Ryzen: % stage |
|---|---:|---:|---:|---:|---:|---:|
| `mesh_hit` | 14290 | 5.854 | 0.186 | — | — | — |
| `mesh_miss` | 530 | 7.718 | 0.209 | — | — | — |
| `mesh_read` | 778 | 460.409 | 12.140 | — | — | — |
| `mesh_pack` | 572 | 50.059 | 1.320 | — | — | — |
| `mesh_gpu` | 1213 | 1959.878 | 45.957 | — | — | — |
| `mesh_shape` | 560 | 1.710 | 0.045 | — | — | — |
| `mesh_shape_cook` | 348 | 79.592 | 2.220 | — | — | — |
| `mesh_proto_cpu` | 838 | 16.800 | 0.455 | — | — | — |
| `texture_request` | 5210 | 4.907 | 0.129 | — | — | — |
| `texture_load` | 299 | 425.250 | 13.898 | — | — | — |
| `texture_demand` | 36603 | 12.979 | 0.395 | — | — | — |
| `draw_instance` | 35289 | 139.469 | 3.838 | — | — | — |
| `physics_mesh` | 5713 | 3.331 | 0.092 | — | — | — |
| `physics_body` | 8059 | 8.993 | 0.267 | — | — | — |
| `script_item` | 2769 | 10.947 | 0.278 | — | — | — |
| `script_contents` | 159 | 1.060 | 0.028 | — | — | — |
| `script_vm` | 32 | 0.541 | 0.015 | — | — | — |
| `light` | 3401 | 0.728 | 0.028 | — | — | — |
| `sound` | 577 | 0.256 | 0.010 | — | — | — |
| `sound_load` | 581 | 367.388 | 10.670 | — | — | — |
| `pfx` | 1090 | 9.816 | 0.439 | — | — | — |
| `pfx_load` | 719 | 0.665 | 0.023 | — | — | — |

Complete `loadMesh`: hit **5,854 ms / 14 290**, miss **2218,178 ms / 530**; full time does not add up with daughter substages. **530 unique cache keys `loadMesh`**, 14 820  cold miss **3,576%** Q Requests. Generated decals and a separate emitter-cache are not included in these keys. Cold — first access to the prototype in the new process, without resetting the OS disk cache.

| Only inside loadMesh miss (subset of the overall table) | Mac: number | Mac: ms | Mac: % stage | Ryzen: number | Ryzen: ms | Ryzen: % stage |
|---|---:|---:|---:|---:|---:|---:|
| `mesh_read` | 776 | 459.933 | 12.128 | — | — | — |
| `mesh_pack` | 571 | 50.033 | 1.319 | — | — | — |
| `mesh_gpu` | 617 | 1344.131 | 33.998 | — | — | — |
| `mesh_shape` | 560 | 1.710 | 0.045 | — | — | — |
| `mesh_proto_cpu` | 540 | 14.728 | 0.411 | — | — | — |
| `texture_request` | 1170 | 2.227 | 0.051 | — | — | — |
| `texture_load` | 207 | 335.837 | 9.326 | — | — | — |

Physical form in miss - preparation of the CPU shell; expensive lazy cooking Jolt is called later at the first physical instance and remains in the general line `mesh_shape_cook`.

Measured boundaries can be deferred representation: draw-instance, GPU interfering and texture loading — **2524.597 ms (63.692%)**. Requests/Texture Demand Separately — **25.269 ms (0.562%)**; together — **2556.497 ms (64.254%)**. This is the cost of operations, not the promise of the same streaming win: the logic is still related to proto and attach points, Near should remain synchronized.

Remain in /CPU logic: reading/decoding, PackedMesh and CPU proto — **527.707 ms (13.915%)**; physical forms, Jolt cook, PhysicMesh and bodies — **93.625 ms (2.642%)**; Item, chest contents and other calls VM — **13.042 ms (0.328%)**. Together — **637.511 ms (16.810%)**. /PFX/light is shown separately; their transfer by this PR is not investigated. Groups are added in each run until the median is calculated.

All the common substages together — **3586.624 ms (93.995%)**. Remainder – factory/object code, transformations, registration and overhead between hooks; it is not attributed to representation or logic. The `miss_part` slice is not included in the sum again.

Ryzen blocked by a common queue baseline main (`986f9b04a80b`) stood **3650,828 with** with `start=null`, cancelled 2026-10-31 in 22:15:33,943 UTC (exit 143); build/play/measurement **0/0/0**. The final Branch Assembly Application (`3b25af8b07c9`) is cancelled before start after **2128,873 with** team including 34 from source download (launcher exit 143); build/game too **0/0**.  `gothic-worldbase-contract` (`925fb168e8d1`) contract cancelled before execution, `check_walk` suspended pending runner-lock; games and attempts at verification **0**. Other processes did not touch, their own games on Ryzen did not run.  `ryzen.sh` build preparation does not transmit `--wait-max`, so `RYZEN_LOCK_WAIT=3600` did not automatically end the wait; runner  PR hasn't changed in this. All applications are stopped, temporary net worktree main removed. **Tables Ryzen, mainbranch 3+3, threshold ≤3%, contract and e2e remain untested;  5 acceptance blocked to available Ryzen.**  `Gothic2Notr` final on Mac collected (exit 0), `scripts/tests/test_loadprobe_summary.py` — **2 passed / 1,10 with**. Final series journals Mac: `.bench/sw-vobs-probe/final/local/repeat{1,2,3}/runs/local-work-NEWWORLD-par/game.log`; summary — `python3 scripts/loadprobe_summary.py .bench/sw-vobs-probe/final/local --vobs --median`.

### Step 1paragraph 5b - Asynchronous initial loading of buffers Metal

2026-11-01. The initial copy of VBO/IBO/SSBO data in private memory no longer calls `waitUntilCompleted` unless specified `JIVAT_METAL_SYNC_UPLOAD=1`. Each copy is immediately committed to the main task of retaining both Metal buffers; `read`, draw/compute  RT uses the same queue, readback and RT maintain their expectations. Textural `uploadQueue` doesn't read these buffers. `waitIdle` the world/device takes into account the completion of all copies. FIFO limits the uncompleted staging budget to the 128 MMB, including the previous `updateAsync`; single buffers larger than budget are allowed separately.  command buffer is obtained before mutex staging, so that waiting for a free Metal slot does not prevent completion from freeing up the game FIFO. Deferred command packing is not added: it would require new flush points for all consumers.

**Mac / Metal:** Apple M1 Pro, 32 GiB; one binar `Gothic2Notr`, SHA-256 `5d25e8b4fcca74ff36485803bf846295d23d2d895358619945954ac4e5335544`, `APP_CADENCE=ON`, `FRAME_PROFILE=ON`,  800×600 window, standard streaming/mips flags and set `work`.  `7d2c94ec6ffd4acf53f7c78db00f390b92298c0013fc1f90d52155fb7b3ee3e4` database copied to task cache; current-importer main. The code and binar between launches did not change. `SYNC_UPLOAD=0`  async **ON**, `1` - the previous expectation (**OFF**).

Before each start, `pgrep -x Gothic2Notr` is empty and there is no outside process >300% CPU; Claude compilers are allowed. Alien games were waited at intervals of 3 minutes: 3 minutes before the probe and 12 minutes before the third flyby, less than the limit of 2 hour. In the pictures after the second and fourth flybys already has someone else's game; the second start after the second one was released. Load average — 1/5/15 minutes before and after each launch; high background of total Mac is stored in tables.

**probe:** `NO_BUILD=1 scripts/loadprobe.sh local work:NEWWORLD:par`, strictly `SYNC_UPLOAD=1,0,1,0,1,0`, **6/6 exit 0**.  5 partition included: `mesh_gpu` — **1213 call-ups in each launch**, all original `[loadprobe-vobs]` saved. `session_end` — precision `t_ms`; other times, ms. NPC — stage `scripts_startup`, player — `player_postinit`.

| № | SYNC_UPLOAD | session_end, with | vobs, ms | mesh_gpu, ms | landscape_pack, ms | landscape_view, ms | cloth_surfaces, ms | NPC, ms | player, ms |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 1 | 17.5662 | 4466.6 | 706.063 | 64.8 | 6745.7 | 1117.5 | 2550.1 | 183.2 |
| 2 | 0 | 5.5516 | 1057.4 | 110.070 | 65.9 | 489.8 | 42.6 | 1976.4 | 84.5 |
| 3 | 1 | 6.8117 | 1703.5 | 763.847 | 62.8 | 396.0 | 73.5 | 2490.4 | 179.2 |
| 4 | 0 | 6.5161 | 1165.3 | 104.143 | 65.7 | 515.2 | 41.3 | 2374.0 | 177.6 |
| 5 | 1 | 7.2253 | 1781.3 | 763.523 | 62.9 | 515.5 | 73.9 | 2472.3 | 172.3 |
| 6 | 0 | 5.8588 | 1013.7 | 100.151 | 64.4 | 387.6 | 41.7 | 2237.9 | 174.4 |
| median sync | 1 | 7.2253 | 1781.3 | 763.523 | 62.9 | 515.5 | 73.9 | 2490.4 | 179.2 |
| median async | 0 | 5.8588 | 1057.4 | 104.143 | 65.7 | 489.8 | 41.7 | 2237.9 | 174.4 |

Memory - MIB, end = `session_end`, warm = `stream_warm_5s`. In all six warm points `staging_n=0`, `staging_bytes=0`.

| № | SYNC_UPLOAD | malloc_in_use end / warm, MiB | GPU end / warm, MiB | Load average before, 1/5/15 min | Load average after, 1/5/15 min |
|---|---:|---:|---:|---|---|
| 1 | 1 | 550.597 / 568.246 | 278.9 / 376.0 | 208.11 / 385.96 / 388.10 | 189.50 / 358.47 / 377.90 |
| 2 | 0 | 554.848 / 571.217 | 280.5 / 376.6 | 189.50 / 358.47 / 377.90 | 181.51 / 345.76 / 372.89 |
| 3 | 1 | 550.416 / 568.600 | 279.1 / 376.6 | 181.51 / 345.76 / 372.89 | 185.02 / 333.39 / 367.64 |
| 4 | 0 | 557.485 / 574.555 | 271.8 / 376.6 | 185.02 / 333.39 / 367.64 | 185.59 / 323.83 / 363.41 |
| 5 | 1 | 551.315 / 568.994 | 287.8 / 376.6 | 185.59 / 323.83 / 363.41 | 185.49 / 312.75 / 358.27 |
| 6 | 0 | 558.308 / 574.661 | 280.5 / 376.6 | 185.49 / 312.75 / 358.27 | 189.10 / 305.25 / 354.52 |

Median `session_end`: **7.2253 → 5.8588 with**, shortened **1.3665 s ≥0,5 with**. `mesh_gpu`: **763.523 → 104.143 ms**, acceleration **×7.33 ≥×3**. median malloc warm: **568.600 → 574.555 MiB**, **+5.955 MMB ≤+8 MiB**; GPU warm — **376,6 → 376,6 MiB**. First sync run with `landscape_view=6745,7 мс` saved in sample. Download and memory thresholds passed.

**Flying:** `NO_BUILD=1 BENCH_HOST=local scripts/bench.sh streaming-flythrough`, strictly `SYNC_UPLOAD=0,1,0,1`, same binar. **4/4 exit 0**, **8/8 route**, warnings **0**. Below p99 intervals of sent frames from the staff `report.json`, MS; the medians of each mode’s two launches are compared.

| № | SYNC_UPLOAD | Intervals run / fly | p99 run, ms | p99 fly, ms | Load average before, 1/5/15 min | Load average after, 1/5/15 min |
|---|---:|---:|---:|---:|---|---|
| 1 | 0 | 7816 / 1926 | 22.633 | 22.129 | 189.10 / 305.25 / 354.52 | 135.44 / 222.41 / 309.43 |
| 2 | 1 | 7845 / 1937 | 21.986 | 23.272 | 135.44 / 222.41 / 309.43 | 175.71 / 200.84 / 282.59 |
| 3 | 0 | 7673 / 1876 | 23.031 | 27.601 | 58.97 / 89.14 / 169.30 | 32.95 / 63.58 / 142.09 |
| 4 | 1 | 6864 / 1702 | 27.918 | 32.103 | 32.95 / 63.58 / 142.09 | 42.15 / 53.25 / 121.95 |

Median p99 sync → async: run **24.952 → 22.832 ms**, Δ **-2.120 ms**; fly **27.687 → 24.865 ms**, Δ **-2.822 ms**. Both Δ **≤+1 ms**. Every couple is in a security clearance, too: run **+0,647 / −4,887 ms**, fly **−1,143 / −4,502 ms**. In the second pair, both modes are slower than the first; the table saves all four runs, no repetitions and no exceptions.

**Checks:** the final Mac build of `Gothic2Notr` and `content-convert` — exit **0**.  Ryzen first contract launch stopped before check due to old base `3f6bb968…` (`base importer format differs`); this is stand-up. In its folder through `gq quick` collected `content-convert`, `resolve-base` imported the current base of `15cdc40c93c19f3287ef0495111ecb098a556ad2d822f633accceac04bd9bae5` for **100,070 with**, published in its repository — **195,445 with**. After that `gothic-worldbase-contract` and `gothic-mesh-gltf-test` — **2/2 exit 0**last — **8711 check-up**.

**E2E, `LLM=ASR=TTS=fake`:** `SCENARIO=check_walk scripts/ryzen.sh e2e` — **3/3**, **142 with**, exit **0**, first-game. The first preparation with the old base stopped before the game; after the choice of the current base, the re-run. For `load_rewind` Ryzen returned **75** after **364 with** wait window  `e21c4197e163` application cancelled with `start=null`, game attempts **0**. Further waiting for the queue stopped by the restriction of the brief; all applications and monitors are complete. On the `SCENARIO=load_rewind scripts/e2e.sh` allowed backup path on Mac, the same binar with `JIVAT_METAL_SYNC_UPLOAD=0`, — **4/4**, **50,0 with**, exit **0**, first game attempt. Recoil **30,161 with**; `npc_views` **0,093 with**, `story_world` **0,143 with**, `npc_died` **0,452 with**, all ≤2 s First local call stopped before the game due to missing folder `LOG_DIR`; folder created, code has not changed. Gambling flops **0**. Logs: [check_walk Ryzen](../.bench/sw-metal-upload/ryzen-e2e-check_walk-current-base.log), [turn load_rewind](../.bench/sw-metal-upload/ryzen-e2e-load_rewind.log), [load_rewind Mac](../.bench/sw-metal-upload/mac-e2e-load_rewind/server.log).

Staff data: [launcher Mac](../.bench/sw-metal-upload/mac-series.log), [.bench/sw-metal-upload/](../.bench/sw-metal-upload/) (`probe-{1…6}-sync-*`, `fly-{1…4}-sync-*`, game.log broken down 5ah CSV frame, report.json); [contracts with a prepared base](../.bench/sw-metal-upload/ryzen-contracts-base.log).

###  1 step, 5 point - lazy vob sounds

2026-11-01. `WorldSound::addSound` leaves out names of effects; the first approach to `radius + 20 м` loads up to two per-frame effects, including daytime. Waiting to load activation is not consumed; previous start, time of day, loop and random delay are performed after readiness. `JIVAT_LAZY_VOB_SOUNDS=0` it returns the load when the world is created. The format of the saves and individual paths of the muvers, global and dialogue sounds did not change.

**Mac / Metal:** M1 Pro, 32 GB, one binar with `APP_CADENCE=ON` and `FRAME_PROFILE=ON`, SHA-256 `e9e26d884807caf80201938fd4497c7507f69089820315f5530369b994305d05`;  800×600 window, `work` set, standard streaming/mips flags. Current `7d2c94ec6ffd4acf53f7c78db00f390b92298c0013fc1f90d52155fb7b3ee3e4` database selected by `content-convert resolve-base` in task cache. The code and binar did not change between the probes, the first series of flybys and the only repeat.

**probe:** `NO_BUILD=1 scripts/loadprobe.sh local work:NEWWORLD:par`, strictly `JIVAT_LAZY_VOB_SOUNDS=0,1,0,1,0,1`, **6/6 exit 0**. `session_end` — difference of exact `t_ms`, other times - ms; memory, end = `session_end`, warm = `stream_warm_5s`. No launches are excluded from the tables.

| № | LAZY | session_end, with | vobs, ms | sound_load, number/ms | malloc_in_use end / warm, MiB | malloc_allocated end / warm, MiB |
|---|---:|---:|---:|---:|---:|---:|
| 1 | 0 | 7.3950 | 1146.5 | 581 / 235.636 | 568.832 / 585.183 | 727.890 / 747.890 |
| 2 | 1 | 6.6864 | 901.5 | 0 / 0.000 | 523.136 / 543.711 | 707.890 / 731.890 |
| 3 | 0 | 6.5281 | 1250.8 | 581 / 245.175 | 555.247 / 571.630 | 701.609 / 725.609 |
| 4 | 1 | 5.4740 | 779.5 | 0 / 0.000 | 522.307 / 543.700 | 695.890 / 711.890 |
| 5 | 0 | 5.9543 | 974.8 | 581 / 216.937 | 554.207 / 570.537 | 693.609 / 729.609 |
| 6 | 1 | 4.6426 | 579.9 | 0 / 0.000 | 524.035 / 544.654 | 671.890 / 695.890 |
| Median OFF | 0 | 6.5281 | 1146.5 | 581 / 235.636 | 555.247 / 571.630 | 701.609 / 729.609 |
| Median ON | 1 | 5.4740 | 779.5 | 0 / 0.000 | 523.136 / 543.711 | 695.890 / 711.890 |

Median `sound_load` in `vobs`: **581 / 235,636 ms → 0 / 0 ms**, **0% former ≤10%**. `vobs`: **1146,5 → 779,5 ms**; `session_end`: **6,5281 → 5,4740 with**, reduction **1,0541 with**. All three pairs are shorter on 0,7086 / 1,0541 / 1,3117 s `malloc_in_use` warm: **571,630 → 543,711 MiB** (−27,919 MiB). The background of the overall Mac changed during the series; load average all launches saved below.

**Flying:** `NO_BUILD=1 BENCH_HOST=local scripts/bench.sh streaming-flythrough`, in each series strictly `JIVAT_LAZY_VOB_SOUNDS=0,1,0,1`. First series and one repeat unchanged: **8/8 exit 0**, **16/16 route**, warning reports **0**. p99 intervals of sent personnel - from the staff `report.json`; maximum downloads per frame checked across `frameprofile.csv`, including warming up.

| Series / № | LAZY | Intervals run / fly | p99 run, ms | p99 fly, ms | Delayed loads run / fly | Max, off-screen |
|---|---:|---:|---:|---:|---:|---:|
| 1 / 1 | 0 | 7979 / 1992 | 21.526 | 21.877 | 0 / 0 | 0 |
| 1 / 2 | 1 | 7931 / 1964 | 21.948 | 23.134 | 46 / 0 | 2 |
| 1 / 3 | 0 | 7819 / 1996 | 22.197 | 21.549 | 0 / 0 | 0 |
| 1 / 4 | 1 | 7959 / 1959 | 21.747 | 23.064 | 46 / 0 | 2 |
| 2 / 1 | 0 | 7974 / 1969 | 21.464 | 22.962 | 0 / 0 | 0 |
| 2 / 2 | 1 | 7932 / 2011 | 22.055 | 21.447 | 46 / 0 | 2 |
| 2 / 3 | 0 | 7976 / 2005 | 22.150 | 22.296 | 0 / 0 | 0 |
| 2 / 4 | 1 | 7996 / 1998 | 21.850 | 21.741 | 46 / 0 | 2 |

 1 series, medians of two OFF mode launches → ON: run **21.861 → 21.848 ms**, Δ **-0.014 ms**; fly **21.713 → 23.099 ms**, Δ **+1.386 ms**; **fly >+1 ms, threshold not crossed**.

 2 series, medians of two OFF mode launches → ON: run **21.807 → 21.952 ms**, Δ **+0.146 ms**; fly **22.629 → 21.594 ms**, Δ **-1.035 ms**; **both Δ ≤+1 ms, threshold passed**.

In each ON – **54** of a delayed `loadSoundFx`: 8 outside measured routes and **46** on run, maximum **2** per frame. On a re- fly on the same new download path **0**. The meter includes hits to the cache. On fly of the first series, the average time of the `Sound` — 0,0410–0,0419 ms in both modes; the reason for exceeding the p99 frame interval in the first series is not established. The only replay of all A/B without edits has passed; the initial values of the first series are retained.

**Employment Mac:** before each start `pgrep -x Gothic2Notr` empty, extraneous processes >300% CPU no; Claude compilers are allowed. Before the first probe of someone else's game waited **12 minute**, checking every **3 minute**, less than the 2 limit of the hour. Load average — 1/5/15 minutes before and after launch.

| Running | LAZY | Load average before, 1/5/15 min | Load average after, 1/5/15 min |
|---|---:|---|---|
| probe-1 | 0 | 206.10 / 203.85 / 133.30 | 203.67 / 203.41 / 135.18 |
| probe-2 | 1 | 203.67 / 203.41 / 135.18 | 207.64 / 204.22 / 137.05 |
| probe-3 | 0 | 221.19 / 208.94 / 143.40 | 196.13 / 204.04 / 143.16 |
| probe-4 | 1 | 196.13 / 204.04 / 143.16 | 171.34 / 197.88 / 142.36 |
| probe-5 | 0 | 171.34 / 197.88 / 142.36 | 134.41 / 187.37 / 140.20 |
| probe-6 | 1 | 134.41 / 187.37 / 140.20 | 107.82 / 178.89 / 138.00 |
| fly-1 | 0 | 107.82 / 178.89 / 138.00 | 43.36 / 112.19 / 117.65 |
| fly-2 | 1 | 43.36 / 112.19 / 117.65 | 37.69 / 77.08 / 101.66 |
| fly-3 | 0 | 37.69 / 77.08 / 101.66 | 34.29 / 54.67 / 87.01 |
| fly-4 | 1 | 34.11 / 54.29 / 86.69 | 42.37 / 47.75 / 77.36 |
| fly-retry-1 | 0 | 28.54 / 42.78 / 73.16 | 32.85 / 35.87 / 63.90 |
| fly-retry-2 | 1 | 32.85 / 35.87 / 63.90 | 28.10 / 34.24 / 57.72 |
| fly-retry-3 | 0 | 28.10 / 34.24 / 57.72 | 32.71 / 32.68 / 52.21 |
| fly-retry-4 | 1 | 32.71 / 32.68 / 52.21 | 36.33 / 35.06 / 49.35 |

**Assemblies and inspections:** Mac `Gothic2Notr`/`content-convert` — exit **0**; Linux-build — exit **0**. On Ryzen via `gq` passed `gothic-worldbase-contract`: **23 288 vob' 403 piece, 473 502 triangle**, physics, fabric and GPU- Mesh equals. Import the current `15cdc40c…` database in your folder – **92,673 with**, published in your NAS storage — **172,056 with**.

`LLM=ASR=TTS=fake`, both e2e on Ryzen: `check_walk` — **3/3**, **141 with**, exit **0**; `load_rewind` — **4/4**, **54 with**, exit **0**. Recoil **30,330 with**; after `world_loaded` events `npc_views` / `story_world` / `npc_died` back **0,334 / 0,637 / 0,445 with**, everything <2 s The first `check_walk` preparations stopped before the game `base importer format differs`; after `resolve-base` and the explicit choice of the current base, both first game attempts were completed. Errors of **0** mechanics, no active applications left.

Staff data: [.bench/sw-lazy-sounds/](../.bench/sw-lazy-sounds/), [Mac, first-line](../.bench/sw-lazy-sounds/mac-series.log), [Mac, repeat](../.bench/sw-lazy-sounds/mac-fly-retry.log), [contract Ryzen](../.bench/sw-lazy-sounds/ryzen-worldbase-contract.log), [check_walk](../.bench/sw-lazy-sounds/ryzen-check-walk-retry.log), [load_rewind](../.bench/sw-lazy-sounds/ryzen-load-rewind.log), [ID time of application gq](../.bench/sw-lazy-sounds/ryzen-queue.log).

### Step 1paragraph 5d - asynchronous initial loading of textures Metal

2026-11-01.  Pixmap Texture Designer in the Main Line No Longer Waits for `waitUntilCompleted` by Default. He uses a common with buffers FIFO `MtDevice`same mutex/CVbudget **128 MiB**, completion and `onSubmit/onFinish`. The staging size is reserved until Metal size query is allocated rounded to the memory page;  FIFO is based on the actual `allocatedSize`. Command buffer holds staging and target texture, copy commits immediately. A single resource is allowed to exceed the budget separately, as in 5b.

Consumers verified: draw/compute/RT and `readPixels` commit later in the main; readback preserves waiting for your own copy before CPU reading. `uploadReady()` the initial texture returns true without a separate texture fence. Runtime-increase the new payload from CPU Pixmap to `uploadQueue` and are published after the previous fence; this scheme and policy of the MIPs are preserved. `JIVAT_METAL_SYNC_UPLOAD=1` returns the wait for buffers and textures;  `JIVAT_METAL_SYNC_TEXTURE_UPLOAD=1` constant – texture only.

**Mac / Metal:** Apple M1 Pro, 32 GB, 800×600, `APP_CADENCE=ON`, `FRAME_PROFILE=ON`, standard streaming/mips flags, set `work`. One binar SHA-256 `e501a2d3c26f417bd8382348bf132d4a55988e876057c360a511146c8754920a`; the code and binar between launches did not change.  `7d2c94ec6ffd4acf53f7c78db00f390b92298c0013fc1f90d52155fb7b3ee3e4` database copied to task cache; the importer's format is the same as the current assembly.  `pgrep -x Gothic2Notr` and no extraneous process checked before each start >300% CPU; Claude compilers are allowed. Between 2 and 3, total Mac waited for **42 minute**, checking every 3 minute, without running a second game.

**probe:** `NO_BUILD=1 scripts/loadprobe.sh local work:NEWWORLD:par`, **12/12 exit 0**. First, the general `SYNC_UPLOAD=1,0,1,0,1,0` with `SYNC_TEXTURE_UPLOAD=0`then only `SYNC_TEXTURE_UPLOAD=1,0,1,0,1,0` constant `SYNC_UPLOAD=0`.  `1` is waiting (**async OFF**), `0` is waiting without waiting (**async ON**). `session_end` — difference in exact `t_ms`, seconds; other times, ms.

In all 12 launches, `texture_load` contains **299** calls "Type Textures:" The increment of `tex_ms` between `mesh_chunks_read` and `cloth_surfaces` to vob (**427** downloads); " NPC"textures between `player_postinit` and `scripts_startup` (**239**). This is the accumulated loading time, not the additional stage duration; `landscape_view` separately contains the initial form and publication Near.

**Common buffer and texture switch:**

| № | SYNC_UPLOAD | session_end, with | vobs, ms | texture_load, ms | Textures of view, MS | Textures NPC, ms | landscape_view, ms |
|---|---:|---:|---:|---:|---:|---:|---:|
| 1 | 1 | 24.7495 | 9024.9 | 449.557 | 652.4 | 406.9 | 7636.0 |
| 2 | 0 | 5.1200 | 959.1 | 80.301 | 185.3 | 47.2 | 291.7 |
| 3 | 1 | 7.2351 | 1701.0 | 226.443 | 409.4 | 379.8 | 522.7 |
| 4 | 0 | 5.7506 | 995.1 | 154.778 | 271.7 | 276.2 | 377.7 |
| 5 | 1 | 5.7773 | 1503.4 | 119.571 | 171.9 | 123.4 | 273.9 |
| 6 | 0 | 4.5624 | 679.5 | 42.134 | 60.6 | 40.3 | 163.1 |
| median sync | 1 | 7.2351 | 1701.0 | 226.443 | 409.4 | 379.8 | 522.7 |
| median async | 0 | 5.1200 | 959.1 | 80.301 | 185.3 | 47.2 | 291.7 |

**Only textures, buffers are constantly asynchronous:**

| № | SYNC_TEXTURE_UPLOAD | session_end, with | vobs, ms | texture_load, ms | Textures of view, MS | Textures NPC, ms | landscape_view, ms |
|---|---:|---:|---:|---:|---:|---:|---:|
| 1 | 1 | 4.7705 | 741.6 | 134.018 | 178.2 | 140.0 | 283.1 |
| 2 | 0 | 4.4719 | 668.6 | 38.149 | 101.8 | 35.0 | 204.2 |
| 3 | 1 | 5.3527 | 987.3 | 168.968 | 277.8 | 229.6 | 379.4 |
| 4 | 0 | 4.4983 | 670.2 | 37.151 | 49.0 | 34.5 | 152.8 |
| 5 | 1 | 4.7481 | 780.5 | 124.944 | 167.0 | 137.0 | 269.5 |
| 6 | 0 | 4.5377 | 676.8 | 39.239 | 53.9 | 35.5 | 158.0 |
| median sync | 1 | 4.7705 | 780.5 | 134.018 | 178.2 | 140.0 | 283.1 |
| median async | 0 | 4.4983 | 670.2 | 38.149 | 53.9 | 35.0 | 158.0 |

Memory - MIB, end = `session_end`, warm = `stream_warm_5s`. Load average — 1/5/15 minutes before and after each launch.

| Series / № | SYNC | malloc in use end / warm, MiB | GPU end / warm, MiB | Load average up to | Load average after |
|---|---:|---:|---:|---|---|
| Common / 1 | 1 | 561.517 / 579.119 | 278.9 / 376.0 | 123.93 / 94.53 / 72.21 | 67.13 / 83.80 / 69.52 |
| Common / 2 | 0 | 556.293 / 573.512 | 271.8 / 376.6 | 67.13 / 83.80 / 69.52 | 50.61 / 78.95 / 68.11 |
| Common / 3 | 1 | 550.698 / 568.708 | 279.1 / 376.6 | 35.94 / 35.09 / 48.70 | 31.52 / 34.12 / 47.95 |
| Common / 4 | 0 | 555.710 / 572.833 | 279.1 / 376.6 | 31.52 / 34.12 / 47.95 | 25.51 / 32.58 / 47.08 |
| Common / 5 | 1 | 551.349 / 568.640 | 287.8 / 376.6 | 25.51 / 32.58 / 47.08 | 20.74 / 31.03 / 46.19 |
| Common / 6 | 0 | 557.652 / 574.755 | 271.8 / 376.6 | 20.74 / 31.03 / 46.19 | 17.23 / 29.56 / 45.30 |
| Textures / 1 | 1 | 555.954 / 573.071 | 279.1 / 376.6 | 17.23 / 29.56 / 45.30 | 19.76 / 29.46 / 44.99 |
| Textures / 2 | 0 | 558.298 / 574.656 | 280.5 / 376.6 | 19.38 / 29.22 / 44.81 | 22.67 / 29.48 / 44.64 |
| Textures / 3 | 1 | 557.740 / 574.095 | 280.5 / 376.6 | 22.67 / 29.48 / 44.64 | 23.46 / 29.22 / 44.19 |
| Textures / 4 | 0 | 558.414 / 574.768 | 280.5 / 376.6 | 23.46 / 29.22 / 44.19 | 28.86 / 30.05 / 44.14 |
| Textures / 5 | 1 | 554.578 / 571.697 | 271.8 / 376.6 | 28.86 / 30.05 / 44.14 | 31.22 / 30.52 / 43.98 |
| Textures / 6 | 0 | 557.535 / 574.656 | 271.8 / 376.6 | 31.22 / 30.52 / 43.98 | 33.94 / 31.17 / 43.90 |

**Texture-only contributions:**  `texture_load` **134,018 → 38,149 ms**, acceleration **×3,51**; `session_end` **4,7705 → 4,4983 with**, reduction **0,2722 with**. All three pairs are shorter: **−0,2986 / −0,8544 / −0,2104 with**. Textures of the view **178,2 → 53,9 ms**, NPC **140,0 → 35,0 ms**; accumulated texture downloads from `session_begin` to `session_end` **452,8 → 128,8 ms**. Malloc end **555,954 → 558,298 MiB** (**+2,344**), warm **573,071 → 574,656 MiB** (**+1,585 ≤+8 MiB**); GPU warm **376,6 → 376,6 MiB**. Load and memory goals for textures passed.

**Common switch:** median `session_end` **7,2351 → 5,1200 with** (**−2,1151 with**), `texture_load` **226,443 → 80,301 ms** (**×2,82**), `vobs` **1701,0 → 959,1 ms**. Malloc end **551,349 → 556,293 MiB** (**+4,944**), warm **568,708 → 573,512 MiB** (**+4,804 ≤+8 MiB**), GPU warm **376,6 → 376,6 MiB**. First sync with `session_end=24,7495 с` and `landscape_view=7636,0 мс` saved in sample. The series was not restarted, the results were not excluded; both series were held on a common Mac with the background shown in the table.

**Assembly and contracts:** Mac `Gothic2Notr`  `content-convert` — exit **0**, the final re-build of two Metal files exit **0**. Ryzen through `gq quick`, their own source/build/cache/store: `gothic-material-texture-test` — **512 check-up**, exit **0**; `gothic-worldbase-contract` — exit **0**, packed **363171** triangle, land **352641**, water **10530**; GPU- **335 submeshes / 747008 vertices / 2241024 indices / 11672 meshlets** package matched. Current `15cdc40c93c19f3287ef0495111ecb098a556ad2d822f633accceac04bd9bae5` base prepared by `content-convert resolve-base`: **94,392 with** import, publication **142,066 with**.  **757,766 with** was waiting for the contract application, **492,761 with** was executed, including assembly and import. [Commands](../.bench/sw-metal-tex-upload/ryzen-contracts.sh), [contract](../.bench/sw-metal-tex-upload/ryzen-contract-results/).

**E2E on Ryzen, `LLM=ASR=TTS=fake`:** `SCENARIO=check_walk scripts/ryzen.sh e2e` — **3/3**, **142 with**, exit **0**, window-stop **50 with**; `SCENARIO=load_rewind scripts/ryzen.sh e2e` — **4/4**, **56 with**, exit **0**, window-stop **1037 with**. Recoil **30,325 with**; reaction `npc_views` **0,317 with**, `story_world` **0,621 with**, `npc_died` **0,456 with**, all **≤2 with**. Both scenarios have passed from the first actual attempt on an apparent current base. Initial game bid with old global fingerprint cancelled before kick-off **29,014 with**; extra preparation application is also cancelled before the assembly is completed. Real **0** check failures, all own applications and monitors completed. [check_walk](../.bench/sw-metal-tex-upload/ryzen-e2e-check_walk-current-base/), [load_rewind](../.bench/sw-metal-tex-upload/ryzen-e2e-load_rewind/).

Status data of the probe: [launch log Mac](../.bench/sw-metal-tex-upload/mac-series.log), [all initial game.log and events](../.bench/sw-metal-tex-upload/) (`probe-general-{1…6}-sync-*`, `probe-texture-{1…6}-sync-*`).

**Fly, first episode:** `NO_BUILD=1 BENCH_HOST=local scripts/bench.sh streaming-flythrough`,  `SYNC_UPLOAD=0,1,0,1`, `SYNC_TEXTURE_UPLOAD=0`, same binar. **4/4 exit 0**, **8/8 route**, warnings **0**. Below p99 intervals of sent frames from the staff `report.json`, MS; the median of the two runs of each mode.

| № | SYNC_UPLOAD | Intervals run / fly | p99 run, ms | p99 fly, ms | Load average before, 1/5/15 min | Load average after, 1/5/15 min |
|---|---:|---:|---:|---:|---|---|
| 1 | 0 | 7791 / 1723 | 22.107 | 27.038 | 4.39 / 17.90 / 33.54 | 13.32 / 14.46 / 28.86 |
| 2 | 1 | 7446 / 1946 | 25.281 | 22.529 | 14.83 / 14.69 / 27.73 | 9.61 / 13.06 / 24.43 |
| 3 | 0 | 7817 / 1942 | 21.925 | 22.521 | 9.61 / 13.06 / 24.43 | 6.92 / 10.23 / 20.94 |
| 4 | 1 | 7770 / 1949 | 22.916 | 23.193 | 7.99 / 9.15 / 18.43 | 11.91 / 10.17 / 16.94 |

Median p99 sync → async: run **24,098 → 22,016 ms**, Δ **−2,082 ms**; fly **22,861 → 24,780 ms**, Δ **+1,919 ms**.  **OFF+1 ms** threshold by fly **passed**.  fly Spread of Two async Runs — **27,038 / 22,521 ms**. To check reproducibility, one repeat of the entire series is performed without changing the code and binary; the result is shown below.

Before the first flyby, Mac waited for **11 min 29 **, between the first and second - **1 min 17 **, before the fourth — **3 minute**. The waiting launcher restarted twice before the game kicks off after fresh free-kick check Mac; completed reports saved, game interruptions **0**. [First series](../.bench/sw-metal-tex-upload/) (`fly-{1…4}-sync-*`).

**Footage for Claude:** `NO_BUILD=1 BENCH_HOST=local scripts/bench.sh streaming-shots`, `SYNC_UPLOAD=0,1`, **2/2 exit 0**, **8/8 PNG by 800×600**. Size and number of files checked; compare Claude.

| Point | Async ON, SYNC_UPLOAD=0 | Async OFF, SYNC_UPLOAD=1 |
|---|---|---|
| Market | [ON](../.bench/sw-metal-tex-upload/shots-sync-0/perf-market.png) | [OFF](../.bench/sw-metal-tex-upload/shots-sync-1/perf-market.png) |
| harbor | [ON](../.bench/sw-metal-tex-upload/shots-sync-0/perf-harbour.png) | [OFF](../.bench/sw-metal-tex-upload/shots-sync-1/perf-harbour.png) |
| Forest | [ON](../.bench/sw-metal-tex-upload/shots-sync-0/perf-forest.png) | [OFF](../.bench/sw-metal-tex-upload/shots-sync-1/perf-forest.png) |
| far island | [ON](../.bench/sw-metal-tex-upload/shots-sync-0/perf-island.png) | [OFF](../.bench/sw-metal-tex-upload/shots-sync-1/perf-island.png) |

| SYNC_UPLOAD | Load average before, 1/5/15 min | Load average after, 1/5/15 min |
|---|---|---|
| 0 | 11.91 / 10.17 / 16.94 | 14.35 / 11.11 / 17.02 |
| 1 | 14.35 / 11.11 / 17.02 | 14.94 / 11.63 / 16.97 |

**Fly, one repeat unchanged:** the same four `SYNC_UPLOAD=0,1,0,1` launches, the same flags and binar. **4/4 exit 0**, **8/8 route**, warning **0**.

| № | SYNC_UPLOAD | Intervals run / fly | p99 run, ms | p99 fly, ms | Load average before, 1/5/15 min | Load average after, 1/5/15 min |
|---|---:|---:|---:|---:|---|---|
| 1 | 0 | 7574 / 1977 | 25.274 | 21.849 | 15.36 / 12.01 / 16.95 | 10.66 / 11.89 / 15.96 |
| 2 | 1 | 7415 / 1954 | 25.615 | 22.062 | 10.66 / 11.89 / 15.96 | 7.26 / 10.13 / 14.44 |
| 3 | 0 | 7771 / 1848 | 23.201 | 25.390 | 7.26 / 10.13 / 14.44 | 13.31 / 11.03 / 13.89 |
| 4 | 1 | 7638 / 1921 | 24.168 | 24.287 | 13.31 / 11.03 / 13.89 | 9.00 / 10.18 / 12.96 |

Repeat: median p99 sync → async, run **24,891 → 24,238 ms**, Δ **−0,654 ms**; fly **23,175 → 23,619 ms**, Δ **+0,445 ms**. Both Δ **≤+1 ms**, the goal passed in one repeat unchanged. The first series with fly **+1,919 ms** is saved in its entirety; according to the rule of the problem, a test that has passed without change during one repetition is not considered a failure of the task.  **8/8 overflights/ 16/16 routes**, no additional series. [Repeat](../.bench/sw-metal-tex-upload/) (`fly-repeat-{1…4}-sync-*`).


### Step 1paragraph 5d - static mixes and decals in pieces

2026-11-01. `ObjVisual` retains proto and the former `PhysicMesh`, and `WorldView` registers the visuals of ordinary `StaticObj` by the position cell. Mobsi  `staticDraw=true` is transmitted, so this flag alone is not enough: registration is limited to `zCVob`, `zCVobStair`, `zCVobAnimate`, MESH/MULTI_RESOLUTION_MESH and conventional types DECAL. Supported fabric excluded before creation view. Real VobBundle children don't have `Static`: torch causes `setVisual(...,false)`, Fireplace transmits `Startup`; their path is unchanged.

Near residency update to the first frame; for cells without landscape triangles, the same ring calculation and Far is applied in the final phase of the renewal, until the initial phase of the regeneration `finishTextureLoading`.  Far tests deadline between individual visuals, keeping the cursor inside the dense cell. Outside removes only `MeshObjects::Mesh`: the former RAII removes texture demand, draw clusters and registration RT. CPU-proto and physics are not unloaded. The vob switch saves the immediate publication, but leaves the same counters for comparison on a single binar.

 `mesh.view` customers tested after creation:

| Place | Conduct without view |
|---|---|
| `setObjMatrix`, wind, `createView` | The latest renderMatrix, wind mode/strength and the hiding of the main interference in fracture are applied to the publication; physics is always updated. Transferring a position to another cell transfers registration. |
| Move-designer, move-assignment, `cleanup`, change visual/type | Registration replaces owner's address with move and is deleted before destruction mesh; delayed work does not have a raw pointer for destroyed ObjVisual. |
| `Interactive::setVisualBody`, animation/bones/layers | Mobsi  Mdl is not part of this mechanism; previous creation and updates maintained. |
| `setupFracture`, `FractureView::update` (stage 8) | The cut-view and CPU states are maintained; re-created core view gets actual cover-up. |
| `renderPosition`, `StaticObj::fillAttachmentSnapshot`, debugging |  `node(0)` is already being tested `isEmpty`; missing view gives `hasRenderedPosition=false`. |
| RT shadow | They work through living objects `VisualObjects`; creating /RAII Removal Updates TLAS, Clusters, and Common draw Commands in the Same Way. |
| Built-in benchmark / TIMEDEMO | It doesn't create a hero or renew residency; recorder vobIt's not starting, it's all view they are created in the same way when loading. |
| `setTextureOwner` | Real calls are NPC/objects that are excluded; static view Restores renderMatrix Demand. |
| `voblayer`, `ai_bridge` | The layer operates with descriptions of vob's; there are no direct `ObjVisual::mesh.view` readings on the bridge. |

 `vob_created`/`vob_released` counters count visuals. `vob_draw_instances` considers real nodes `MeshObjects::Mesh`, `vob_create_ms` – accumulated time of creation. In `session_end`, they include synchronous Near published after the stage `vobs`; the old `[loadprobe-vobs] part=draw_instance` still measures only the stage itself, so the transfer of work from it is not lost in the measurements. `vob_ready_ms` counts from the first renewal of residency to the readiness of all requested Near/Far-view. CSV the route stores interval created/released and near-missing integral from the beginning of the route; integral is measured in visual-seconds.

For a cell without landscape triangles, the subscriber immediately selects `desired(id, previousVobState)`: the transition Near→Far saves the already published ones view. The existing contract checks both view and created/released immutability immediately after the transition, before waiting for the queue. This corrects the temporary Far upload found during the check per frame.

**Binary measurement files and inputs:** Mac — Apple M1 Pro, 32 GiB, SHA-256 `272ec27698a7cfc4365e3f4d522146125702786e8e62bb9e299a91c4644f2593`; Ryzen/Vulkan — SHA-256 `275581ab5a1cf6f81f849125802b0ff463974534ca84b7fe3bed6455890ed664`. Each binar with `APP_CADENCE=ON`, `FRAME_PROFILE=ON` is used for all OFF/ON tests and flybys.  800×600 window, `work` set, standard streaming/mips flags. The databases are selected as current `content-convert resolve-base` in their own cache/store: Mac `7d2c94ec6ffd4acf53f7c78db00f390b92298c0013fc1f90d52155fb7b3ee3e4` (select 6,466 s/publish 22,370 s) Ryzen `15cdc40c93c19f3287ef0495111ecb098a556ad2d822f633accceac04bd9bae5` (100,478 import with/ 155,505 publication with). `GOTHIC_DIR`, base and content are fixed.

Before each start of Mac, the absence of someone else’s game and an extraneous process is checked >300% CPU; Claude compilers are allowed. Before the primary series, someone else's game was waiting, checking every 3 minutes. Ryzen launches 6+4 single-application `gq quiet`without the transfer of artifacts during measurements. Reception Memory: `malloc_in_use` on `stream_warm_5s`, median of three: ≤OFF+8 MiB; GPU ≤OFF+8 MB according to this brief. `malloc_allocated` referenced.

**probe:** `NO_BUILD=1 OUT=<папка> JIVAT_VOB_STREAMING=0,1,0,1,0,1 scripts/loadprobe.sh local work:NEWWORLD:par`;  Ryzen is the equivalent of a bench-runner standard with the same profiled binary and `loadprobe-idle` script in `gq quiet`. Every platform **6/6 exit 0**. `session_end` — precision `t_ms`; memory after all Far and 5 s Old `draw_instance` only measures stage `vobs`; the static node column includes synchronous Near when `session_end`. In OFF, the static view is already in the `vobs` stage, it cannot be folded again.

| Mac: № | VOB | session_end, with | vobs, ms | draw_instance stage: number/ms | Static nodes / create_ms at session_end | vob_ready_ms | All Far after session_end, with | Malloc in-use / allocated / GPU, MiB |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 0 | 8.2974 | 1021.7 | 35289 / 118.727 | 20870 / 58.410 | 155.459 | 8.8925 | 543.827 / 687.890 / 376.0 |
| 2 | 1 | 8.3296 | 1235.2 | 14419 / 109.340 | 3375 / 26.627 | 1537.038 | 9.0545 | 541.928 / 696.250 / 375.8 |
| 3 | 0 | 8.5385 | 1127.1 | 35289 / 138.833 | 20870 / 59.550 | 136.201 | 9.2336 | 540.801 / 687.890 / 376.6 |
| 4 | 1 | 7.4338 | 1087.4 | 14419 / 90.285 | 3375 / 18.995 | 1411.909 | 8.9497 | 544.819 / 692.250 / 375.8 |
| 5 | 0 | 7.9022 | 1242.3 | 35289 / 139.344 | 20870 / 54.976 | 125.324 | 8.9139 | 545.450 / 687.890 / 376.0 |
| 6 | 1 | 6.5260 | 973.0 | 14419 / 74.667 | 3375 / 17.503 | 1322.570 | 8.5924 | 541.165 / 692.250 / 376.5 |

| Ryzen: № | VOB | session_end, with | vobs, ms | draw_instance stage: number/ms | Static nodes / create_ms at session_end | vob_ready_ms | All Far after session_end, with | Malloc in-use / allocated / GPU, MiB |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 0 | 8.0477 | 603.8 | 35289 / 63.164 | 20870 / 44.754 | 177.808 | 16.0098 | 587.241 / 707.848 / 787.8 |
| 2 | 1 | 8.2445 | 1619.7 | 14419 / 27.824 | 3375 / 14.449 | 2898.628 | 15.9803 | 586.071 / 720.509 / 915.8 |
| 3 | 0 | 6.7308 | 460.3 | 35289 / 65.047 | 20870 / 46.022 | 151.192 | 16.1381 | 587.163 / 710.407 / 915.7 |
| 4 | 1 | 6.7817 | 451.5 | 14419 / 24.958 | 3375 / 15.920 | 2960.236 | 16.3421 | 586.014 / 723.591 / 915.9 |
| 5 | 0 | 6.7688 | 437.0 | 35289 / 62.974 | 20870 / 44.242 | 165.909 | 16.0988 | 587.181 / 707.290 / 915.9 |
| 6 | 1 | 6.7638 | 385.4 | 14419 / 24.534 | 3375 / 15.557 | 2853.594 | 15.8977 | 586.040 / 721.462 / 915.9 |

On both platforms, the initial focus is **Near 2029 / Far 10357 / Outside 0**. OFF creates **12386 visuals / 20870 static draw-instance**, ON at `session_end` – only **2029 Near-visual / 3375 draw-instance**, leaving a queue **10357**.  `stream_warm` queue **0**, created **12386**, released **0**. All of them checkpoints near-missing **0 / 0 visual-second**.

| Median OFF → ON | Mac | Ryzen, first-series |
|---|---:|---:|
| session_end, with | 8.2974 → 7.4338 (-0.8636) | 6.7688 → 6.7817 (+0.0129) |
| vobs, ms | 1127.1000 → 1087.4000 (-39.7000) | 460.3000 → 451.5000 (-8.8000) |
| Malloc in-use, MiB | 543.8270 → 541.9280 (-1.8990) | 587.1810 → 586.0400 (-1.1410) |
| Malloc allocated, MIB (referenced) | 687.8900 → 692.2500 (+4.3600) | 707.8480 → 721.4620 (+13.6140) |
| GPU, MiB | 376.0000 → 375.8000 (-0.2000) | 915.7000 → 915.9000 (+0.2000) |

Mac  **−0,8636 with** boot reduction and memory: in-use **−1,899 MiB**, GPU **−0,2 MiB**. Ryzen the (in-use **−1,141 MiB**, GPU **+0,2 MiB**), but the first `session_end` series is a memory system **+0,0129 with**. The only completed replay on the same binar was completed: **−0,0647 with**; data and preparation are provided below.

**Final flyby:** `NO_BUILD=1 BENCH_HOST=local JIVAT_VOB_STREAMING=0,1,0,1 scripts/bench.sh streaming-flythrough`;  Ryzen is the same sequence in one `gq quiet`. Each platform – **4/4 exit 0**, **8/8 route**, warnings **0**. p99 — intervals of sent personnel from staff `report.json`.

| Platform / № | VOB | p99 run, ms | p99 fly, ms | near-missing / visual-second |
|---|---:|---:|---:|---:|
| Mac / 1 | 0 | 24.070130 | 23.868799 | 0 / 0 |
| Mac / 2 | 1 | 24.095907 | 23.895000 | 0 / 0 |
| Mac / 3 | 0 | 27.239169 | 25.964832 | 0 / 0 |
| Mac / 4 | 1 | 23.796166 | 27.519199 | 0 / 0 |
| Ryzen / 1 | 0 | 15.045262 | 15.703661 | 0 / 0 |
| Ryzen / 2 | 1 | 15.374477 | 14.871614 | 0 / 0 |
| Ryzen / 3 | 0 | 13.963571 | 14.541230 | 0 / 0 |
| Ryzen / 4 | 1 | 13.836354 | 14.268302 | 0 / 0 |

Median ON-OFF: Mac **run -1.708613 ms/ fly +0.790284 ms**, Ryzen **run +0.100999 ms/ fly -0.552487 ms**. All ≤OFF+1 ms, near-missing **0**. The initial work of the queues measured by the probe; routes begin after `streaming wait`.

**Footage Mac:** `streaming-shots` OFF/ON — **2/2 exit 0**, **5 pair PNG**. [OFF](../.bench/sw-vob-chunks/acceptance/mac-shots-1-vob-0/), [ON](../.bench/sw-vob-chunks/acceptance/mac-shots-2-vob-1/): `perf-market`, `perf-harbour`, `perf-forest`, `perf-island`, `perf-market-teleport`. The latter is shot in the first frame of return from `(200000,10000,200000)` to the city without `streaming wait`: **4090 Near / 0 absent view**, Far queue in ON **8296**, in OFF **0**. [OFF Teleport](../.bench/sw-vob-chunks/acceptance/mac-shots-1-vob-0/perf-market-teleport.png), [teleport](../.bench/sw-vob-chunks/acceptance/mac-shots-2-vob-1/perf-market-teleport.png) — comparatively Claude.

**`movable-vobs` Mac:** final launch — exit **0**, **3 checkpoints / 1 rec_stop / 0 mistake**, **80,481 with**. Final assembly Mac `Gothic2Notr` — exit **0**; checking Existing Parsers — **13 passed / 0,77 with**.

**Contracts Ryzen:** own current base is higher, `GOTHIC_DIR` is fixed. Five targets are collected via `gq quick` with actual **2 streams / 4 GiB** instead of the expected acceptance of a large helper query; line didn't go by.

| Contract | Result |
|---|---|
| `gothic-worldbase-contract` | packed **363171**, land **352641**, water **10530**; GPU **335 submeshes / 747008 vertices / 2241024 indices / 11672 meshlets**, geometry matched |
| `gothic-mesh-gltf-test` | **8729 assertions**, two cycles Near→Outside→Near, return the transformation, reuse instances, remove/return demand of both textures, immediate preservation of Far-view in the cage without landscape |
| `gothic-wayheights-contract --collision` | **356284 ray/ 279769 hits**, mistake **0 cm**; norms, materials, sectors and **1080 staff CV** coincide; nav **2638676 + 10530** triangles, the **10730357322897728251** key matches |

**Preparation and previous series:** three initial samples with a 255-byte logger string cropped are excluded from acceptance; metrics are broken down into short records without changes Tempest. The original lifecycle run used the old `visualobjects.cpp.o` and stopped after 5 with the Far phase; after forced reassembly, the necessary condition is checked in the facility, the first correct start has passed. Then an immediate Near→Far save check and final contract were added 8729. Prior to the last edit, the primary Mac series yielded a `session_end` **+0,7404 with**, one replay on the same binar — **−0,2104 with**; the current series above is re-executed at the final `272ec276…`. The data from these preparatory and previous series are stored separately in the `.bench/sw-vob-chunks/final/`, `repeat/`, `ryzen-quiet-series/`, `ryzen-contract-preparation/`, `ryzen-rebuild-results/`. Failures of tested mechanics **0**.

Load average Mac before/after each final start (1 / 5 / 15 minutes):

| Running | Do | After |
|---|---:|---:|
| mac-probe-1-vob-0 | 11.44 / 13.03 / 18.29 | 13.85 / 13.48 / 18.30 |
| mac-probe-2-vob-1 | 13.85 / 13.48 / 18.30 | 16.87 / 14.16 / 18.40 |
| mac-probe-3-vob-0 | 16.87 / 14.16 / 18.40 | 20.76 / 15.31 / 18.69 |
| mac-probe-4-vob-1 | 20.76 / 15.31 / 18.69 | 18.32 / 15.17 / 18.55 |
| mac-probe-5-vob-0 | 18.32 / 15.17 / 18.55 | 17.60 / 15.24 / 18.47 |
| mac-probe-6-vob-1 | 17.60 / 15.24 / 18.47 | 18.94 / 15.73 / 18.57 |
| mac-fly-1-vob-0 | 18.94 / 15.73 / 18.57 | 16.52 / 17.21 / 18.73 |
| mac-fly-2-vob-1 | 16.52 / 17.21 / 18.73 | 19.46 / 19.00 / 19.21 |
| mac-fly-3-vob-0 | 19.46 / 19.00 / 19.21 | 17.62 / 18.72 / 19.12 |
| mac-fly-4-vob-1 | 17.62 / 18.72 / 19.12 | 17.54 / 18.03 / 18.72 |
| mac-shots-1-vob-0 | 17.54 / 18.03 / 18.72 | 19.72 / 18.69 / 18.94 |
| mac-shots-2-vob-1 | 19.72 / 18.69 / 18.94 | 23.92 / 19.63 / 19.26 |
| mac-movable-1-vob-1 | 23.92 / 19.63 / 19.26 | 16.75 / 18.13 / 18.70 |

Final data: `.bench/sw-vob-chunks/acceptance/`, `ryzen-final-quiet-series/`, `ryzen-retention-contract-results/`, `ryzen-contract-results-final/`;  UTC, load average and duration `mac-series.jsonl`.

**Finals e2e Ryzen:** `SCENARIO=<имя> scripts/ryzen.sh e2e`, both streaming flags = 1, `LLM=off ASR=fake TTS=fake`, the same current base. All three have passed from the first game try on the final regular playway:

| Scenario | Checks | Time e2e | Waiting for a window | Outcome |
|---|---:|---:|---:|---|
| `check_walk` | 3/3 | 141 s | 1035 s | exit 0; returned 296,75 cm |
| `load_rewind` | 4/4 | 53 s | 582 s | exit 0; rollback 30,347 s |
| `chests` | 5/5 | 42 s | 262 s | exit 0; onions taken/put on, NPC returned to 0,2 m |

After `world_loaded` in `load_rewind`: `rewound` 0,027 s, `npc_views` 0,290 s `story_world` 0,635 s `npc_died` 0,446 s <2 s Logs: `.bench/sw-vob-chunks/ryzen-final-e2e-{check_walk,load_rewind,chests}/`.

**Preparation of a single loading repeat Ryzen:** the first OFF run didn't wait for the landscape beyond 60 s: 308 frames instead of conventional ~382 before `streaming_ready`; all 12386 static visuals created, `vob_pending=0`, near-missing=0, `vob_ready_ms=144,876`. ON did not start, there is no numerical median of this incomplete series. The `loadprobe-idle` temporal copy is different `streaming wait 120000`;  `275581ab…` binar, entrances, visibility and pacing saved.  `716345e86fb7` Repeated Quiet Application sent by 07:39:57,805409 UTC with a tolerance limit of exactly 3600 s, no extension. Source data: `.bench/sw-vob-chunks/ryzen-final-load-repeat/` (60 s) and `ryzen-final-load-repeat-wait120/` (120 s).

**Compatibility of built-in benchmark:** when the code is finalized, a separate path is found without a hero: `GameSession` does not create it in `isBenchmarkMode()`, and residency without a hero is not updated. In this mode, the vob registrar is no longer running; existing fallback creates view immediately. Guard repeats landscape exclusion and does not change the normal path of measured scenarios. After this isolated edit, the final Mac build — exit **0**, SHA-256 `626d04286a3124720f2a62f3ac9a4c74ff3362817946069b7fa40e5f3c336f81`. Separate `-benchmark ci -rt 0` both streaming-flags=1 it ended itself **exit 0 / 40,347 with**, when loaded created by the **35289 draw-instance**. Load average before **53,77 / 39,28 / 40,56**, after **57,53 / 42,03 / 41,51**; before the start of another's game and an outside process >300% CPU no. Logs and precise parameters: `.bench/sw-vob-chunks/builtin-benchmark-compat/`; build — `mac-benchmark-compat-build.log`. The OFF/ON numbers above refer to `272ec276…` / `275581ab…`, without changing the binary within the series; the usual game path is not affected by the last edit.

**Repeat result Ryzen:** tolerance obtained by 08:31:14,381276 UTC to the specified limit, waiting **3076,576 s (51 min 16,576 s)**. All **6/6 exit 0**, order `0,1,0,1,0,1`, same `275581ab…`; the new readiness timeout didn’t work. `session_end` is removed to `streaming wait`, so increasing deadline training does not change this measured stage.

| № | VOB | session_end, with | vobs, ms | draw_instance stage: number/ms | Static nodes / create_ms at session_end | vob_ready_ms | All Far after session_end, with | Malloc in-use / allocated / GPU, MiB |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 0 | 5.6688 | 575.6 | 35289 / 61.323 | 20870 / 42.827 | 143.872 | 15.3241 | 585.263 / 698.837 / 787.9 |
| 2 | 1 | 5.0891 | 439.7 | 14419 / 24.367 | 3375 / 14.407 | 2735.114 | 15.2064 | 584.117 / 714.208 / 915.8 |
| 3 | 0 | 5.0882 | 427.3 | 35289 / 60.854 | 20870 / 42.677 | 144.802 | 15.1494 | 585.242 / 702.360 / 914.7 |
| 4 | 1 | 5.0482 | 368.5 | 14419 / 23.376 | 3375 / 13.973 | 2717.996 | 15.0755 | 584.121 / 712.411 / 915.8 |
| 5 | 0 | 5.1129 | 426.5 | 35289 / 61.988 | 20870 / 43.360 | 147.036 | 15.0895 | 585.262 / 703.184 / 915.9 |
| 6 | 1 | 5.0442 | 385.1 | 14419 / 23.770 | 3375 / 14.071 | 2709.417 | 14.9916 | 584.157 / 714.313 / 915.9 |

Media OFF→ON: `session_end` **5,1129→5,0482 s (−0,0647)**, `vobs` **427,3→385,1 ms**, malloc in-use **585,262→584,121 MiB (−1,141)**, GPU **914,7→915,8 MiB (+1,1)**. The goals of reducing load and ≤+8 MB are passed. Allocated **702,360→714,208 MiB (+11,848)** — informatively, according to the accepted rule in-use. Near-missing **0 / 0 visual-second**. The first **+0,0129 with** series is retained; one successful repeat on an unchanged binar according to the rule of the task is not considered a failure.

Outcome 5e.goals Mac and Ryzen passed; all three final e2e contracts are green. After running/queued gq **0**, guards is closed. The journal and pictures are saved for review in PR #683. Claude received the code and pixel match of all five frame pairs, including the first frame after the teleport.

After the branch revue PR #683 united `main` (`243584ddf`), including `scripts/check.py` and new CI. The meaning of the automerger is checked with respect to both sides: demand for empty cells, vob metrics, waiting for a queue and a frame after a teleport are saved;  `setFog`/`drawMultiply` and `perf_report series` from `main` are saved. `VobStreaming::finish()` sums up the finished counters of pieces instead of frame-by-frame bypassing visuals: deltas are updated in add/remove/publish/release. The existing lifecycle contract is supplemented by a check of two unpublished Far visuals and unprepared queues before entering Near. The type and order of publication has not changed; under the condition of review, new performance measurements are not necessary.

### Step 1paragraph 5e. objects in the world

2026-11-01. Ordinary visuals of world objects connected to the mechanism 5ed; the script state and physics remain resident. Recoil – General `JIVAT_VOB_STREAMING=0`, without a new flag, base change, protocol or save format.

 view Dependences and Replacement:

| Place | Dependence | After the change |
|---|---|---|
| `Item::drawVobBox`, `bBox`, `midPosition` | `visual.protoMesh()` for OBB, frame, center | preserved CPU-proto; pose `Vob` |
| `displayPosition`, `Npc::canSeeItem`/`rayBox`, pick-up animation, spell impulse | frame centre |  CPU-proto is available outside Near without view |
| `setPhysicsEnable`, `wakePhysics`/`retainForItemWake`, `addSpellImpulse` | `view.nodesCount`, `bounds`, `protoMesh` | `proto->bboxMesh` and the former proto for hull; body does not create view |
| Recovery of placed items from old save | bbox posture-match | frame CPU-proto; reading/writing unchanged |
| `Inventory::addItem`, `WorldObjects::addItemDyn`, callback physics | removal of view during selection; displacement draw-instance | withdrawal of registration, registration in the cast piece, `moveVob` when changing the piece |
| `Item::save`/`savePhysics`, `ai_bridge/NpcSteal` | already using `hitem->visual`, transform, native velocities/sleep, index and scripting fields | do not depend on view, format and selection path of the previous |

**Checks Ryzen:** imported base of `content-convert resolve-base` for **106,528 with**, fingerprint `15cdc40c93c19f3287ef0495111ecb098a556ad2d822f633accceac04bd9bae5`. Build and check through `gq quick`, without queuing.

| Verification | Result |
|---|---|
| `gothic-worldbase-contract` | exit **0**, **11 with**; packed **363171** triangle, native land **352339** / water **10530**, GPU geometry matched |
| `gothic-mesh-gltf-test` | exit **0**, **9 with**, **8753 assertions**; statics/decals and two cycles of the subject, precise deferred transform and material, moving between pieces, deregistration/return, reuse of slots, freeing up demand for textures |

Logs: [contract](../.bench/item-streaming/ryzen-contract/contracts/).

**Python electively `scripts/check.py`:** only `shorts/tests/test_cut.py` is selected from the link to `item.h`; **22 passed / 278,15 with**, exit **0**. Complete regression has not started.

** 1: blocked, the Two Failure Rule.** Before the final series, `origin/main` (`9a753c5f5`) merge committ `79942ad55`; Mac successfully reassembled with `APP_CADENCE=ON` and `FRAME_PROFILE=ON` (**163 goal**, exit **0**). The contracts and e2e below relate to the implementation of `1d7632349` prior to this merger; repeat after merger was not started due to a stoppage.

| E2E, Ryzen | Attempts/checks | Time | Result |
|---|---|---|---|
| `check_walk` | 1; **3/3** | **142 with** everything | exit **0**,  1043 cm for 71,2 s, returned to 297,04 cm for 54,3 cm; FPS 21,3–30,3 |
| `load_rewind` | 1; **4/4** | **54 with**, rollback **30,108 with** | exit **0**, tick 30209 → 101; after `world_loaded`: `npc_views` 0,371 s / `story_world` 0,643 s / `npc_died` 0,421 s |
| `ground`, branch | 1; **3/5** | **72 with** | `take`/`has` failed: NPC sees a letter, `take_item` ends with timeout, the letter stays on the ground |
| `ground`, same code and settings | 2; **3/5** | **71 with** | same two refusals unchanged; FPS 20,5–30,3,  ~1 FPS is not required |
| `ground`, pure `origin/main` (`b48ba0769`) | 1 well-prepared; **5/5** | **32 with** | exit **0**, the actual selection and transfer to the inventory was |

First clean `main` launch fails to reach inspections: `storygraph: base importer format differs`. It's preparation, not an attempt at mechanics. After `resolve-base` in its folder (fingerprint `47ca8259f90e6f881bb8f89912128c8818c59eb3d7d18acb8a5f21b0ac883b92`) pure `main` passed. Temporary detached worktree used for this diagnosis. Two branch failures are not reproduced on the verified net `main`; further corrections and game runs stopped by brief. The cause of the regression is not established.

Logs: [check_walk](../.bench/item-streaming/e2e-check_walk/), [load_rewind](../.bench/item-streaming/e2e-load_rewind/), [ground 1](../.bench/item-streaming/e2e-ground/), [ground 2](../.bench/item-streaming/e2e-ground-retry/), [ground clean main](../.bench/item-streaming/main-ground-e2e-ready/).

**Didn't start after the shutdown:** `movable-vobs`, `placed-items`, Mac- **0/6**, Mac-fly **0/4**, Mac-frames **0/2**, probe and flyby Ryzen. No productivity and staffing tables; download, p99, memory and near-missing goals are not accepted in the game. Primary Mac-assembly passed **1278 objectives**, preparation of a separate base — **339,613 with**; repeated import after `main` update cancelled at stop. Other games and processes did not stop.

The warden posted PR [#698](https://github.com/kaifaty/GothicAI/pull/698). The next round is allowed by the user with a new bounce counter.

####  2 Round – `ground` Diagnostics and Approach Condition

Before the change in behavior, exactly one pair is made with the same time logs `Npc::takeItem`, the origin of the object and the boundaries of the physical body: branch and pure `main` `2ca9e2075`. Both gave **72 s/ 3 from 5 checks**, `take` and `has` failed; both **0 challenge `Npc::takeItem`**. Therefore, neither theft, nor `interactive`, nor body state, nor animation, nor `owner.takeItem` were the causes of these timeouts. Previous successful `main` performance did not prove regression from view.

 `ground` Letter Goes Through `player_drop` → Hero Inventory → `Npc::dropItem` → `WorldObjects::addItemDyn` With Right-Hand Matrix → `Item(T_WorldDyn)`. No `Item(Item&&)`, `clearView` or save constructor are called before the first selection. Visual — `ItWr_Scroll_02.3DS`, proto there's on both assemblies;  `.ZEN` pass is not involved here.

| Data from a diagnostic couple | Branch | main |
|---|---|---|
| Type/origin/type/origin/origin/ / proto | `T_WorldDyn` / inventory-drop → addItemDyn / eat | same |
| Form: min, cm | −23,5 / −5,884995 / −4,558910 | matched |
| Form: max, cm | 23 / 4,306904 / 4,685679 | matched |
| Hand posture, cm | 25392,890625 / 3251,819824 / −21151,367188 | 25392,867188 / 3251,835938 / −21151,427734 |
| Recovery of the Earth-bound Body | 0 record | 0 record |
| FPS | 20,46–30,30 | 22,35–30,30 |

An additional run with only the approach goal logs passed **29 s/ 5 from 5** without correcting behavior - the error depended on the movement. Outdated NPC/waypoint targets are excluded: both pointers are empty. The goal is equal to the position of the lying object `(25390,220703; 3172,327881; −21156,761719)`. Measured **ΔY = −90,754150 cm at 20 cm**. `MoveAlgo::isClose(Vec3)` the distance from the center of NPC is not possible at this altitude; there was only a backup **XZ <1 cm**. This gave an accidental completion instead of a regular admission of the approach. After arrival: 9 failures `pickup-animation`, then successful transfer; ΔY for −94,019…−87,194 calls, low animation combination 1.

Correction is limited to `GT_Item`: the distance of arrival is considered to be XZ with the previous one `dist`; the ground and table do not require a match to the height of the center NPC. The choice of low/medium/high animations has not changed. The rest of the movement's goals and physical forms have not changed. In the existing `ground`, **`pickup_time ≤10 с`** is added for the nearest subject, without changing the preparation; now **6 check-up**. All time fields and logs deleted to commit.

Diagnostic logics: [branch](../.bench/item-streaming/round2/diag-branch/), [main](../.bench/item-streaming/round2/diag-main/), [goal](../.bench/item-streaming/round2/diag-goto/). Fresh `origin/main` `268ed391e` infused with merge Commit `f91396943` before final checks.

First final `ground` on the combined line: **exit 0 / 30 s/ 6 from 6**, `pickup_time` **2,13 with**. The real transfer to inventory, `model_off` and `givens_used` passed. [Logs](../.bench/item-streaming/round2/final-ground/).

Final checks after correction (same combined branch; time-logs):

| Verification | Result |
|---|---|
| `gothic-worldbase-contract`, Ryzen | exit **0**, **11 with**, geometry matched |
| `gothic-mesh-gltf-test`, Ryzen | exit **0**, **4 with**, **8753 assertions**, including static mixes/decals and cycles of the world subject |
| `check_walk`, Ryzen | exit **0**, **142 with**, **3/3**;  71,4 s, back 54,4 s / 297,062 cm |
| `scripts/check.py run` | exit **0**: server **271 passed / 40,40 with**; shorts **22 passed / 94,35 with**; scripts **21 passed + 53 subtests / 9,86 with** |
| `ruff check src/gothic_ai/scenarios/perception.py` | exit **0**, comment **0** |
| Mac `Gothic2Notr` + `content-convert` | exit **0**, `APP_CADENCE=ON`, `FRAME_PROFILE=ON`; SHA-256 `febd2cce784dbb4b331cd064863449465f4059cf93855a501f5dcc81f2e33763` fixed for the whole series |

Logs: [contract](../.bench/item-streaming/round2/final-contracts/), [check_walk](../.bench/item-streaming/round2/final-check_walk/), [Python](../.bench/item-streaming/round2/check-run.log), [build Mac](../.bench/item-streaming/round2/mac-build.log).

| Additional final check | Result |
|---|---|
| `load_rewind`, Ryzen | exit **0**, **54 with**, **4/4**; rollback **30,109 with**, tick 30210 → 101; `npc_views` 0,306 s / `story_world` 0,617 s / `npc_died` 0,453 s |
| `movable-vobs`, Ryzen | exit **0**, **53 with**, **472 events / 0 errors**; 19  60 seconds of play without drift, all asleep; contact when walking 115,690 cm, explosion 529,951 cm; preserved **917 bodies/ 917 of sleeping bodies** |
| GitHub fluffy `e85ecdc49` | **6/6** green checks, including `tests`, run `41318377857` |

Logs: [load_rewind](../.bench/item-streaming/round2/final-load_rewind/), [movable-vobs](../.bench/item-streaming/round2/final-movable-vobs/).

**Preparation `placed-items`:** the original test bench on the branch stopped behind **23 with**, on pure `main` `268ed391e` - behind **22 with**, in one place: `placed Item owned table preparation requires admitted owned and excluded authored Items on one native table`. It is an existing failure of preparation, not a failure of proven mechanics; the PR booth has not changed. Before it, **3/3** statements passed on the branch: walking - shift 89,472 cm / 1167 ms, arrow - 21,968 cm table - 14,180 cm / 4 allowed subject shifted / 0 excluded shifted.  **2331** placed items and **10 089 239 byte** saves saved. Inventory — **2331 subject/ 227 of the approved**;  4778,193 ms loading, 850,784 ms.  owned-table error is saved separately from the results of the mechanics. [Branch](../.bench/item-streaming/round2/final-placed-items/), [pure main](../.bench/item-streaming/round2/main-placed-items/).

**Mac: first series of probe, same `febd2cce…33763` binar, order 0,1,0,1,0,1.** Every run — `scripts/loadprobe.sh local work:NEWWORLD:par`;  **6/6 exit 0**, `Item` **2331** in all, near-missing **0**. Memory — `stream_warm_5s`.

| № / VOB | session_end, with | vobs, ms | Item, ms | Malloc in-use / allocated / GPU, MiB | Load average before (1/5/15) |
|---|---:|---:|---:|---|---|
| 1 / 0 | 9.8585 | 1008.6 | 163.029 | 573.850 / 739.875 / 376.0 | 89.82 / 180.60 / 208.18 → 71.38 / 167.47 / 202.47 |
| 2 / 1 | 14.0477 | 1791.2 | 250.719 | 563.311 / 728.250 / 376.4 | 73.76 / 145.55 / 191.10 → 74.87 / 137.93 / 186.49 |
| 3 / 0 | 15.9192 | 2133.0 | 495.530 | 561.231 / 715.890 / 376.0 | 74.87 / 137.93 / 186.49 → 78.51 / 131.70 / 182.25 |
| 4 / 1 | 17.0846 | 2721.5 | 355.788 | 560.369 / 707.047 / 375.7 | 78.51 / 131.70 / 182.25 → 73.14 / 123.64 / 176.98 |
| 5 / 0 | 17.6720 | 1799.0 | 242.323 | 562.739 / 719.890 / 376.0 | 73.14 / 123.64 / 176.98 → 73.63 / 118.58 / 173.01 |
| 6 / 1 | 7.5406 | 1101.8 | 195.263 | 561.660 / 708.250 / 376.4 | 73.63 / 118.58 / 173.01 → 61.42 / 111.16 / 168.42 |

Media OFF→ON: `session_end` **15.9192→14.0477 s (-1.8715)**, `vobs` **1799.0→1791.2 ms**, Item **242.323→250.719 ms (+8.396)**, malloc **-1.079 MiB**, GPU **+0.4 MiB**.  Item Time Threshold in the First Series **passed**. One repetition is provided without modification; the source data is not excluded. Local parsing error of `Item`/`item` type is fixed without replaying the first OFF.

[All the input data and load average](../.bench/item-streaming/mac-round2/).

A separate timeline from existing teams repeated tavern preparation, table push and transition to `pickup-ready`, missing only the inaccessible owned-table. He also stopped **pre-selection** for **22 with**: `pickup requires a moved owned authored floor or tabletop object`; prior assertions **3 passed / 0 false**. New API ownership and test bench changes not added. Testing the hero on such an original owned-item remains unavailable at this test bench; NPC-the letter selection is verified by the final `ground` (**6/6**).

**Footage Mac OFF/ON:**  `streaming-shots` — exit **0**, **5 pair PNG**, without agent evaluation. The process monitor every 2 with did not detect other people's games in these runs (27 / 18 countdowns).

| Frame | OFF | ON | Near / missing (regime) |
|---|---|---|---|
| market | [PNG](../.bench/item-streaming/mac-round2/mac-shots-0/perf-market.png) | [PNG](../.bench/item-streaming/mac-round2/mac-shots-1/perf-market.png) | 5467 / 0 |
| harbour | [PNG](../.bench/item-streaming/mac-round2/mac-shots-0/perf-harbour.png) | [PNG](../.bench/item-streaming/mac-round2/mac-shots-1/perf-harbour.png) | 5076 / 0 |
| forest | [PNG](../.bench/item-streaming/mac-round2/mac-shots-0/perf-forest.png) | [PNG](../.bench/item-streaming/mac-round2/mac-shots-1/perf-forest.png) | 5142 / 0 |
| island | [PNG](../.bench/item-streaming/mac-round2/mac-shots-0/perf-island.png) | [PNG](../.bench/item-streaming/mac-round2/mac-shots-1/perf-island.png) | 6900 / 0 |
| market-teleport | [PNG](../.bench/item-streaming/mac-round2/mac-shots-0/perf-market-teleport.png) | [PNG](../.bench/item-streaming/mac-round2/mac-shots-1/perf-market-teleport.png) | 4582 / 0 |

`market-teleport` — first frame after return, **t=45566 ms** without waiting Far: **4582 Near / 0 missing**, Far pending **OFF 0 / ON 10265**. Load average (1 minute) before→after: OFF **247,68→182,55**, ON **182,55→113,41**; full threes - in `host-load.log`.

Two flyby runs are excluded only as incorrect preparation due to the external launch of the game after our start: the original third OFF crossed with PID 81484 (alien start 18:09:09, our interval 18:07–18:10); the original fourth ON is interrupted by the monitor via 10 with the appearance of someone else's PID 27866. Only their processes are stopped; original Logs and `process-overlap.log`/`invalid-setup.json` are saved. Valid sequence: OFF 1, ON 2, replacing OFF 3, replacing ON 4; everyone uses one SHA.

**Mac: first-valid fly-by 0,1,0,1**, `APP_CADENCE+FRAME_PROFILE`, SHA same.

| № / VOB | run p99, ms/frame | fly p99, ms/frame | Near missing peak / integral |
|---|---|---|---|
| 1 / 0 | 38.079091 / 5829 | 40.757712 / 1448 | 0 / 0 |
| 2 / 1 | 37.543116 / 5583 | 41.468117 / 1439 | 0 / 0 |
| 3 / 0 | 33.387898 / 6224 | 33.852390 / 1495 | 0 / 0 |
| 4 / 1 | 49.284977 / 5457 | 33.872511 / 1410 | 0 / 0 |

Median run: OFF **35.733495** → ON **43.414046 ms**, Δ **+7.680552 ms**;  +1 ms threshold not passed.

Median fly: OFF **37.305051** → ON **37.670314 ms**, Δ **+0.365263 ms**;  +1 ms threshold passed.

In all valid view **0/0**, pending peak **0**, near-missing peak/ **0/0**, Near/Far at the end of **5076/9771** (including items). The Mac load has changed significantly; valid-scoring due to loading was not excluded. After the re-probe, one re-fly without changing the binary is provided if the probe passes.

| Valid flyby | Load average before (1/5/15) |
|---|---|
| 1 | 61.42 / 111.16 / 168.42 → 131.59 / 114.94 / 156.09 |
| 2 | 132.96 / 116.06 / 155.77 → 69.68 / 105.92 / 143.64 |
| 3 | 116.67 / 134.06 / 140.99 → 105.20 / 101.18 / 123.75 |
| 4 | 254.65 / 193.55 / 159.32 → 267.03 / 262.19 / 199.71 |

**Mac: single repeat of the probe without modification, 0,1,0,1,0,1.** SHA it was in all 6 launches; **6/6 exit 0**, Item **2331**, near-missing **0**. Between the second and third rounds 12 waiting minutes for someone else's importer >300% CPU and other people's games; the run was not launched at this time.

| № / VOB | session_end, with | vobs, ms | Item, ms | Malloc in-use / allocated / GPU, MiB | Load average before (1/5/15) |
|---|---:|---:|---:|---|---|
| 1 / 0 | 23.5080 | 3262.3 | 367.250 | 580.225 / 742.547 / 368.6 | 103.44 / 149.37 / 165.95 → 105.82 / 144.00 / 163.14 |
| 2 / 1 | 8.3781 | 883.2 | 131.306 | 563.315 / 713.047 / 369.1 | 105.82 / 144.00 / 163.14 → 91.95 / 137.70 / 160.32 |
| 3 / 0 | 6.6484 | 945.1 | 153.165 | 563.036 / 719.890 / 376.0 | 35.54 / 63.10 / 99.50 → 27.19 / 58.87 / 96.92 |
| 4 / 1 | 6.0778 | 837.4 | 124.330 | 563.129 / 724.250 / 376.5 | 27.19 / 58.87 / 96.92 → 23.86 / 55.51 / 94.60 |
| 5 / 0 | 6.3202 | 869.4 | 138.559 | 562.911 / 723.890 / 376.6 | 23.86 / 55.51 / 94.60 → 27.37 / 53.91 / 92.90 |
| 6 / 1 | 6.0001 | 835.7 | 127.802 | 562.771 / 708.250 / 376.5 | 27.37 / 53.91 / 92.90 → 20.89 / 50.28 / 90.46 |

Media OFF→ON: `session_end` **6.6484→6.0778 s (-0.5706)**, `vobs` **945.1→837.4 ms**, Item **153.165→127.802 ms (-25.363)**, malloc **+0.093 MiB**, GPU **+0.5 MiB**. Thresholds of /Item boot and ≤+8 MiB **passed**. The first unpassed result that passed on one repeat unchanged, according to the rule of brief is not considered a failure of the task; both series saved.

[Repeat: reference data](../.bench/item-streaming/mac-round2-repeat/).

Profile of the first two valid run single repeat passes without (causal inference from different quantiles):

| Mode | Frame p99, ms | CPU p99, ms | Residency update p99, ms | GPU mean, ms |
|---|---:|---:|---:|---:|
| OFF | 36.696370 | 36.633773 | 0.019596 | 23.917798 |
| ON | 61.204705 | 60.841581 | 0.040472 | 24.952552 |

 vob-view Publications and Releases on these Routes **0/0**, near-missing **0**. Full CSV and GPU zones are saved with the test bench; the change in the p99 of a frame is not attributed to a separate zone by these aggregate numbers.

**Ryzen: quiet probe, valid 0,1,0,1,0,1.** All right **6/6 exit 0**one cachebinary `1eb750013440`, `Item` **2331**, near-missing peak/integral **0/0**. Used a copy of existing `loadprobe-idle.bench` only with `streaming wait 120000`; the engine and the original script have not changed. Basic memory — `stream_warm_5s`.

| № / VOB | session_end, with | vobs, ms | Item, ms | Malloc in-use / allocated / GPU, MiB |
|---|---:|---:|---:|---|
| 1 / OFF | 8.1906 | 617.3 | 82.461 | 604.823 / 765.962 / 787.9 |
| 2 / ON | 7.9164 | 512.1 | 60.544 | 603.185 / 778.102 / 787.7 |
| 3 / OFF | 8.0668 | 592.4 | 78.379 | 604.791 / 767.024 / 915.1 |
| 4 / ON | 7.9243 | 534.9 | 62.534 | 603.127 / 776.985 / 787.9 |
| 5 / OFF | 7.9003 | 565.0 | 73.874 | 604.825 / 764.606 / 788.0 |
| 6 / ON | 7.9426 | 531.3 | 68.143 | 603.185 / 777.770 / 1043.6 |

Media OFF→ON: `session_end` **8.0668→7.9243 s (-0.1425)**, `vobs` **592.4→531.3 ms**, Item **78.379→62.534 ms (-15.845)**, malloc in-use **-1.638 MiB**, GPU **-0.1 MiB**. Numerical thresholds of the probe passed. Malloc allocated **+11.808 MiB**, RSS **+32.9 MiB** — informatively, according to the accepted rule in-use.

First OFF with expectation 60 c did not reach readiness: exit **1 / 73 with**, no warm labels, memory from it is not compared. The ratio of the recording staff to full wall time does not prove ~1 FPS; existing `JIVAT_FPS_LOG=1` (is then turned on valid OFF was observed 48,04 / 27,05 FPS). The old ON with the expectation of 60 has passed, but its GPU **1043,8 MiB** does not merge with the valid consistent series; the selected Vulkan blocks were also changed in OFF (**787,9 / 915,1 / 788,0 MiB**). All previous logs are saved. Request for own first queued attempt cancelled before game (155 pending);  OFF120 has been granted access through **957 with**.

The supply of silent measurements is limited to the initial hourly budget **18:23:52–19:23:52**. The last ON is allowed to the limit and completed **19:23:50**. **Ryzen- 0/2 flight: not launched**, until the end of the window there was no confirmed admission of the couple, after the limit, no new requests were submitted. All own gq applications are completed or cancelled, temporary main-worktree applications are deleted.

[Summary of 6 probes](../.bench/item-streaming/round2/final-ryzen-valid-probes.csv), [18 starting-point](../.bench/item-streaming/round2/final-ryzen-valid-probe-points.csv).

**Mac: single replay of the flight unchanged, 0,1,0,1.** All four valid runs are exit **0**, one SHA; the monitor did not find any other games in them. Interrupted due to other people's launches attempts are saved separately and are not included in the statistics.

| № / VOB | run p99, ms/frame | fly p99, ms/frame | Near missing peak / integral |
|---|---|---|---|
| 1 / 0 | 36.696370 / 5590 | 50.234532 / 1303 | 0 / 0 |
| 2 / 1 | 61.204705 / 5199 | 46.510501 / 1334 | 0 / 0 |
| 3 / 0 | 25.925427 / 6762 | 25.663601 / 1688 | 0 / 0 |
| 4 / 1 | 32.718596 / 6131 | 43.632261 / 1438 | 0 / 0 |

Median run: OFF **31.310898** → ON **46.961651 ms**, Δ **+15.650752 ms**;  +1 ms threshold not passed.

Median fly: OFF **37.949066** → ON **45.071381 ms**, Δ **+7.122315 ms**;  +1 ms threshold not passed.

| Valid flyby of repeat | Load average before (1/5/15) |
|---|---|
| 1 | 16.18 / 46.31 / 87.63 → 197.61 / 100.74 / 100.25 |
| 2 | 198.69 / 102.57 / 100.90 → 162.35 / 141.81 / 119.43 |
| 3 | 168.51 / 224.19 / 179.53 → 25.17 / 131.39 / 149.31 |
| 4 | 47.76 / 54.92 / 65.24 → 44.92 / 45.26 / 58.66 |

In the replay also 0 publications/releases view on routes and 0 missing Near-view, including items. Valid CPU emissions were not ruled out, the first pair of replays were not restarted after expectations. Interrupted third OFF replay: Alien PID 42557 kicked off at the same second our game; the monitor only stopped its processes through 2. Interrupted fourth ON repeat: alien PID 37280 started through 1 with our; only their processes are stopped. Additional Other People's Games and CPU >300% detected before launch and caused a wait, without numerical attempts.

** 2 — blocked round result under two failure rule.**  `ground` fix checked (**6/6**, **2,13 with** selection), other functional checks and static/decal cycles green;  owned-table failure is reproduced on a net main.  Mac and Ryzen probe thresholds passed; 5 frame pair saved. But Mac `run p99` is twice as high as OFF+1 ms: **+7,680552 ms** then **+15,650752 ms**; `fly p99` second-set **+7,122315 ms**. After the second result of the game and the corrections stopped, the third series is not. The reason for the difference in p99 is not established; for the total load, no causal conclusion is made.

[All overflight replay and profile](../.bench/item-streaming/mac-round2-fly-repeat/). To continue, a separate round of p99 analysis and a decision on measurements are needed; the format of the saves, the base, the protocol and Tempest/Metal did not change in this work.

After the game checks stop, fresh `origin/main` **fedcb789e** is poured in, including mobsi from the game **#700**. Conflicts between `ObjVisual`, `WorldView` and the general mesh test are resolved with both branches Item uses dynamic material-view, and mobsi uses constant `MdlVisual` and general publishing/release operations. The game checks and all the comparative measurements above refer to the source codes prior to this merger (Mac binary `febd2cce…`); after two p99 failures, there are no replays of the game. The `Gothic2Notr content-convert` combination on Mac is completed exit **0**. The source of the combined `gothic-mesh-gltf-test` was also compiled; linkage Mac finished exit **1** because absent `Tempest::VulkanApi` with `TEMPEST_BUILD_VULKAN=OFF` (same Vulkan- There's a call in main). The configuration and Tempest did not change. GitHub CI check-in; runtime the group will remain in the next authorized round.

### Step 1, summary of paragraph 5

** 5 closed 2026-11-01 without separate PR for muvers and PFX.** probe `main` after #698 (`b05c764ba`) on Ryzen, `gq quiet`, `work:NEWWORLD:par`, 3 launch, medians: **7,95 with** load, stage `vobs` **521 ms**. (56) — **9,7 ms** of its own time (**30,9 ms** with nested) PFX (672) — **12,2 ms**: together around **0,3 %** download. Transfer to residency by chunks does not pay off the risk for the condition of the moovers, their collision and active emitters. Return to them if the frame profile or memory shows their price.

**p99 #698.** Mac-flights where ON was worse at +7,7 and +15,7 ms were filmed with and without load average 60–200   view publications on the route, therefore, are not suitable as evidence. Quiet flyby of Ryzen on the fused head `c7a72dc9d`, `0,1,0,1`: run p99 OFF 14,44/14,22 → ON 14,69/14,46 ms (**+0,24**), fly 15,27/14,88 → 16,42/15,00 ms (**+0,63**) – at the tolerance of +1 ms.  `ground` and `check_walk` were also held.

**Where is the load time now (Ryzen, medians 3 launches, MS):** STARTUP **2265**, view **1778**, physics **1076**, waynet_idx **823**, chunks **656**, vobs **521**, data **310**, dialogs_player **290**, movable **152**, pack **118**, vm **107**. Within `vobs`, the bulk is produced by static mixes (**323 ms**: reading, packaging, etc. texture cook collisions), objects (**65 ms**) and mobsi (~**85 ms**). STARTUP (NPC) scripts and inserts – subject of paragraph 6. Mac-measurement of the entire point was postponed to a quiet machine: on the closing day load average Mac kept in range 46–414.

### Step 1paragraph 5g-drawing mobsi piecewise

2026-11-01. Extended `WorldView::VobStreaming`: Publishing, releasing and counting operations added `M_Mdl`. The manager also uses them for the former statics and decals; rings, queues and deadlines do not change. The mobsi branch is selected by `VMovableObject`, including for conventional MESH. `MdlVisual` it is not re-established when the residency changes. The body and drawing attachments are re-attached to the former skeleton and the current one pose; slot-item retains proto, texture variant and bone. The formats of the database, protocol and saves have not changed.

Proven dependencies of logic:

| Consumer | Residential data |
|---|---|
| `Interactive::setVisual`, `schemeName`, `canSeeNpc`, `nodeTranform`, `mapBone` |  `protoMesh()->pos` points, proto/skeleton nodes and bones pose. Draw-instance readless. |
| `WorldObjects::updateAnimation`, `Interactive::tick`, `ObjVisual::syncPhysics` | All right `interactiveObj` updated regardless of residency; current pose is transmitted to a constant `PhysicMesh`. |
| `Interactive::invokeStateFunc`, ladder | Scriptural state/`OnStateFunc`; number of steps from the model name. |
| `Interactive::save/load`, `MdlVisual::save/load(Interactive&)` | Status, content, users of attach points, solver/pose; after downloading matrix and collision synchronize even without the body. |
| `NpcChests::find/of`, robbery | Full `world.mobsiById()` table, content and owner; registration mobsi preserved. |
| `MdlVisual::implSetBody`, `fitHitZones` | Read proto from draw-body to create drawing attachments and NPC hit zones. Mobsi use separate body publication on a permanent basis proto; NPC-path change. |
| `Inventory::moveItem` → `Interactive::setSlotItem` | Transmitted draw is replaced by stored proto/texture/bone out of residency; the publication restores it to the current pose. |

A separate server e2e, which confirms the successful use of the bench / boiler, in the existing set is not available. `m5b` it runs `ZS_SIT_CAMPFIRE`, but only checks the script state; the boxes are actually being used `AI_UseMob`. The existing `own-mesh-mob` test bench uses a real `AI_UseMob` bench through the `npccharacter seat/sit/stand/end`; numerical check outside Near takes away both the hero and the camera. Results and unfinished acceptance are listed below.


**First round acceptance status: blocked, 2026-11-01.** Implementation and contracts ready; performance targets, frames and separate save/load seated NPC outside of Near not accepted. According to the rule of the task, the work was stopped after two unsuccessful launches of the prepared Mac-bench. Both ended before `AI_UseMob`: cadence setup errors are described below; no third launch was made.

Fresh `origin/main` is infused without conflict: animation/importer code is `6892e35a5`, then `9788638e5` content and bench launch without any conflicts intro `2ca9e2075`. The last two updates are not changing C++ or format. In `ObjVisual::setObjMatrix`, Mdl spatial demand additionally gains an actual position, including delayed transform after loading.

**Final assembly:** Mac `Gothic2Notr` — exit 0, SHA-256 `e1aa275252928ededa2fe07478d9c20540fd0f46a7a5858eeeb39fc4e2a6efd4`; Ryzen profiled — `8a6d1cfe46ef969c071e08dfbc9dd3499d465634953799efb01bfadd807fc7e7`. Both `APP_CADENCE=ON`, `FRAME_PROFILE=ON`. The previous base was replaced by the current `content-convert resolve-base` in the task folders: Mac `288c025eee4a271ab0815c62c4c5d2c1cba41050db9f46bd02222884d0e20c1e`, **352,974 with** import, publication **63,958 with**; Ryzen `47ca8259f90e6f881bb8f89912128c8818c59eb3d7d18acb8a5f21b0ac883b92`,  **95,064 with** import, publication NAS **159,588 with**. Format of both — `f200baa6eba7bc4ddae61cae4782802c9c292a777cd84dfcf18e738bcab1edf6`. Services, other people’s folders and global databases have not changed.

| Final check Ryzen | Outcome |
|---|---|
| `gothic-worldbase-contract` | exit 0; **473502** triangle, **403** piece |
| `gothic-mesh-gltf-test` | exit 0; **8850 assertions**; previous static/decal and new mobsi cycles Near→Outside→Near, current pose/bone, slot-item with material variant cluster reuse, freeing/returning texture demand, near-missing **0** |
| `SCENARIO=check_walk scripts/ryzen.sh e2e` | exit 0; **3/3**, **142 with**, near **30,3 FPS** |
| `SCENARIO=load_rewind scripts/ryzen.sh e2e` | exit 0; **4/4**, **58 with** |
| `SCENARIO=chests scripts/ryzen.sh e2e` | exit 0; **5/5**, **47 with** |
| `LLM=chatgpt SCENARIO=chests_lobart scripts/ryzen.sh e2e` | live launch cancelled under the stop rule **160,472 with**, code **143**; no final verdict  |
| `SCENARIO=m5b scripts/ryzen.sh e2e` | not started after stopping |

Total completed e2e: **12/12** checks, **0** failures. ASR/TTS — fake;  `chests_lobart` is configured with ChatGPT subscription, paid API is not connected.  `LLM=auto` challenge rejected by CLI prior to gameplay: script relates to LIVE. Preparatory `check_walk` before the main update also passed 3/3 beyond 142 s, the final numbers are not re-enabled. Logs – [Ryzen](../.ryzen/mobsi/), including [cancelled live](../.ryzen/mobsi/final-chests_lobart-cancelled/).

The first mesh contract before final assembly was completed by exit 1 upon slot-item: preserved proto had a normalized name `OWN_SLOT.MRM`and the repeated request for this name did not find the original `.3DS` override. Fixed by creating draw directly from permanent proto with stored material, without re-searching by name. The next launch was completed 8850 assertions; after the merger of the current main and the selection of a new base, both contracts were re-executed. There were no additional mechanical failures. `scripts/check.py plan` / `run` no Python tests were selected (**0**);  diff reread, `git diff --check` passed.

**Preliminary Mac probe prior to update main:** one `6282928d433d38767d2a773247a09b334907e94f672e40ea5167039d4726462f` binar, the old then current base `7d2c94ec…`, `JIVAT_VOB_STREAMING=0,1,0,1,0,1`, work/NEWWORLD/par. **6/6 exit 0**. In each mobsi **996** sample: **159** containers, **190** doors, others **647**. Memory — `stream_warm_5s`. These numbers do not replace the final series on the updated main/importer.

| № | VOB | session_end, with | vobs, ms | Containers/Doors/Other, MS | malloc in_use / allocated, MiB | GPU, MiB |
|---|---:|---:|---:|---|---:|---:|
| 1 | 0 | 95.0048 | 7236.0 | 41.148 / 24.188 / 103.962 | 555.349 / 727.875 | 368.6 |
| 2 | 1 | 4.3518 | 459.2 | 16.473 / 8.475 / 35.434 | 544.289 / 684.250 | 369.2 |
| 3 | 0 | 6.7683 | 830.8 | 26.382 / 18.464 / 87.835 | 541.750 / 683.890 | 369.3 |
| 4 | 1 | 8.9339 | 1330.0 | 46.651 / 31.922 / 127.619 | 545.017 / 700.250 | 369.1 |
| 5 | 0 | 10.2012 | 2586.0 | 78.646 / 60.747 / 246.978 | 543.874 / 703.890 | 369.3 |
| 6 | 1 | 9.3863 | 1453.6 | 37.508 / 30.309 / 152.817 | 542.932 / 704.250 | 368.4 |

Median ON−OFF: `session_end` **−1,2673 with**, the total time of three mobsi types **+36,893 ms** (169,299 → 206,191 ms), malloc in_use **+0,415 MiB**, GPU **−0,2 MiB**. The second round of the game is a noisy **unsuitable as admission evidence** (LA1 33–105, the first OFF 95 s a new version). Its historical numbers do not confirm the purpose of time or memory; mixing them with a new binary/base. One preliminary OFF-flight completed, paired ON-series no; final 6 samples and 4 flybys were not started after the shutdown. `streaming-shots` — **0 launches / 0 pairs of frames**, no comparison was made. Ryzen quiet 6+4 — **0 launches**; at the time of the stop, the queue was available, the cancellation is not associated with an hour-long wait.

Before Mac-runs, the absence of foreign `Gothic2Notr` and an extraneous process was checked >300% CPU;  Claude window and compilers do not block the start. [Log of the pre-series](../.bench/sw-vob-mobsi/mac-series.log)  load average is stored before/after:

| Running | Before (1 / 5 / 15 min) | After |
|---|---|---|
| mac-probe-1-vob-0 | 105.61 / 101.73 / 181.48 | 45.04 / 82.78 / 164.47 |
| mac-probe-2-vob-1 | 45.04 / 82.78 / 164.47 | 33.98 / 77.81 / 160.78 |
| mac-probe-3-vob-0 | 33.98 / 77.81 / 160.78 | 41.19 / 75.90 / 157.69 |
| mac-probe-4-vob-1 | 41.19 / 75.90 / 157.69 | 63.44 / 78.21 / 156.14 |
| mac-probe-5-vob-0 | 63.44 / 78.21 / 156.14 | 64.07 / 76.74 / 152.90 |
| mac-probe-6-vob-1 | 64.07 / 76.74 / 152.90 | 49.12 / 72.29 / 149.09 |
| mac-fly-1-vob-0 | 49.12 / 72.29 / 149.09 | no mark controller; play-off |

**Two Mac- Launching a special check NPC outside Near:**  `own-mesh-mob` used without any frames; hero and camera are set aside 1000000 sm, then planned native sit/standcomplete preservation of the seated NPC Outside, loading and return to Near. Mechanics of use/save was not achieved: both launches stopped at setting the metrics. So that's why **proof** NPC use/save-load Outside.

| Running | Time exit | Reason |
|---|---|---|
| [Preparation 1](../.bench/sw-vob-mobsi/acceptance/mac-mobsi-cadence-preparation/) | **38,743 s / exit 1** | `perf expects sample <segment under 64 bytes> or stop, after cadence normal` —  `perf sample` not included normal clock |
| [Preparation 2](../.bench/sw-vob-mobsi/acceptance/mac-mobsi-far/) | **36,037 s / exit 1** | `perf sample could not arm app cadence` — normal clock on and arm is called in the same frame until the next `AppCadence::beginAttempt`; script didn't make it `npccharacter sit` |

The reason for the second failure is `AppCadence::arm` checked: it requires `enabled && !armed && entry!=0`. Next launch should take `cadence normal` and `perf sample` at least one shot; the cadence record itself also requires the completion of a 30 second window. The third launch was not performed, the code of the test bench / engine for it did not change. [Logs of two launches](../.bench/sw-vob-mobsi/acceptance/), [scheduled load](../.bench/sw-vob-mobsi/acceptance/planned-mobsi-reload.bench). Prior to the first series, your automatic video import stopped before the game launches (exit 143 / 149,060 s the game); then the base was always clearly set.

Cleanup after stop: its expected gq `89c523d5bc1c` preparation cancelled by **14:03:26.145807 UTC**, no game (code 143, duration 0);  `chests_lobart` (`2f80d789fb1b`) cancelled by **14:25:48 UTC**, group ended **14:25:49.691058 UTC**, code 143. Separate release time of the game is not recorded; by the end of the group, the process disappeared.  Ryzen of its running/queued **0** applications, processes `Gothic2Notr` **0**. Other processes have not stopped.

Remains for acceptance: final Mac 6+4 and `streaming-shots` OFF/ON (including the first frame of the teleport) successful native NPC use and save/load Outside→Near, `chests_lobart` and `m5b`, quiet probe/fly Ryzen; after publication, the PR number in the 5 line and the green GitHub checks. At the time of the first round, `gh pr checks` reported `no pull requests found for branch "codex/sw-vob-mobsi"`; PR it was not created according to the instructions of the task.


#### Acceptance PR #700round 2

2026-11-01. The two-waiver rule is reopened at the user's direction. Mechanics and e2e are tested on the previous Mac `e1aa2752…` / Ryzen `8a6d1cfe…` binary, with the same current databases. Before the start of the `origin/main` test, it was. The mobsi code has not changed in this round. Temporary `.bench` scripts fixed without engine changes: cadence/perf removed completely, they are not necessary for mechanics. Existing `npccharacter seat/sit/stand/end`, `mark stream_warm_5s`, full save and bone images are used `ragdoll session-snapshot/session-initial`.

**NPC  Near and save/load – passed on Ryzen from the first valid attempt of each phase.**  `JIVAT_VOB_STREAMING=1`, LoadProbe enabled, models/server not involved. Precisely crafted NPC — `id:225`, `BAU_904_BAUER`.

| Verification | Result |
|---|---|
| FAR, gq `96a7964f4ece` | **22 with**, native-window **11 s/ 330 of the frames**; `success/sat/standing=true`, stalls **0** |
| Three faraways checkpoint | Near **0**, Far **0**, Outside **13364**, Pending/Missing **0** — the bench body is missing along with the rest of the view, native sit/stand works |
| Full save seated NPC | **10108884 byte**, tick **7067 ms**, **34** bone; saved up to the team stand |
| RELOAD, gq `fa269c72f7a9` | **31 with**,  `session-initial` before the first positive step, `initial_dt=0`, same tick **7067 ms** |
| Save → load beforehand | **34/34** name of the bones matched; maximum error of bone positions **0 cm**, root **0 cm**, component object matrix **0** |
| Right after load Outside | Near **0**, Far **0**, Outside **13364**, Created **0**, draw-instances **0**, Pending/Missing **0** |
| Back in Near | Near **4405**, Far **8959**, Outside **0**, Created **13364**, draw-instances **23055**, Pending/Missing **0** |
| Loaded NPC | **1057/1057** record `interactive=true`, `S_BENCH_S1`; loaded-near snapshot precise `id:225` and root without shifting |
| The door after load | **3/3**: state **1**, cracked, unlocked |

After **35,2 with** continuation of normal Near animation, the maximum difference in bone positions with the old one save — **2,378 cm**; it is the promotion of animation, not the comparison of draw-matrixes. The existing test bench does not display individual draw-matrixes mobsi: their match with the current pose checks the lifecycle-contract **8850 assertions**, a the game test bench confirms the saved pose and the publication of all Near-view without passes.  Codex 's images were not evaluated.

Scenarios and actual results: [FAR](../.ryzen/mobsi/round2-functional/far/), [RELOAD](../.ryzen/mobsi/round2-functional/reload/); the same data is archived in `/mnt/shared/gothic-ai/sw-vob-mobsi/round2-functional/`. All output paths are absolute, both phases were through `gq quick`, 4 stream / 6 GiB / 2 GiB GPU, exclusive window. Games were not cancelled or killed.

**Others e2e:**

| Scenario | Second round result |
|---|---|
| `m5b`, first-launch | exit **1**, **99 with**, **12/14**; `free_fight` gave `npc_idle` for **60,2 with**then `start_activity` stayed `ZS_ATTACK`; near **30,3 FPS** |
| `m5b`, single repeat without modification | exit **0**, **50 with**, **14/14**; battle ended **6,4 with**, `start_activity=ZS_SIT_CAMPFIRE`. The first refusal is considered random by the user rule; the script and combat code didn't change |
| `chests_lobart`, single-handed LIVE | CLI exit **0**, **257 with**; raw verdict **no_decision / incomplete**. Lobart passed **2415,8 cm**, took `ITAR_BAU_L×1` from `CHEST_LOBART`, came back and offered a deal for **80** gold. Subject **0→0**, `deal_acceptance=[]` for **240 with**: transfer to the hero **unconfirmed** |

The live run used ChatGPT and fake ASR/TTS configured, no paid API and no repeats. The work of the chest and the full mobsi table was observed; CLI exit 0 not named as successful transfer. [Round two e2e logs](../.ryzen/mobsi/round2/).

**Mac: silent series didn't start.** Before the first pair waited for `load average 1 мин <12` and the absence of someone else's game;  **1200,1 with** has never been met. Total **29** observations: LA1 **46,1177–414,6660**, first **129,7368**, last **279,5137**; was often a stranger `Gothic2Notr`. Controller  exit **75**, START recordings completed **0**. Other people's games/processes were not touched. Therefore, the final Mac probes **0/6**, flybys **0/4**; no new Mac time numbers such as session_end, memory and p99. [Log 20-minute waiting](../.bench/sw-vob-mobsi/round2/mac-series.log).

Checking the download paths by code did not reveal additional resident setup only in ON: proto, skeleton/solver/pose, PhysicMesh, attach points and registration is performed in both modes.  draw-body publication and residency transitions differ. Old noisy type growth was not used as an excuse for optimisation. Substages of existing LoadProbe are common to all vob’s; A separate increase in mobsi should be confirmed by quiet data, not attributed to it by a global counter.

**Ryzen quiet — preparation and availability.** The first OFF probe `20f3fac1ff8c` received the tolerance immediately (load **1,42 / 2,28 / 2,77**), but ended because of `streaming wait` 60 s: for **72 with** all **61 frame**, about **1 FPS**. The loadprobe window was Minimized by default. Primary `session_end=7,024 с` all created **13364 view**, Pending/Missing **0**: it's not an absence mobsi in Near. The rest of the series did not start after the refusal.

Preparation Adjustment – existing `JIVAT_BENCH_VISIBLE=1` and `JIVAT_FPS_LOG=1` for all samples, with the same binary, base and exclusive window; code 60-second deadline unchanged.  `0a9371d5346e` application filed by **15:22:58.803686 UTC**, total waiting limit for access **16:22:58.803686 UTC**; no series or footage was launched before the release of the user game. The result of the queue and measurements is given below.


 `origin/main` Updated to `cce5475e7`: 56 Destiny Map/Protocol and Documentation Flowed, No ObjVisual/MdlVisual/WorldView/Physics Changes. This `d2c539994` image is collected on Mac, exit **0**, SHA-256 `b1b9da02339123dff39326067f56fab84750070f3baa089fd9c517ea7509610b`; APP_CADENCE/FRAME_PROFILE still. BaseFormat **f200…** no change, no need to re-import the base. `check.py plan` I have chosen **0** Python tests again.

 `0a9371d5346e` 's pending quiet bid filmed by **15:40:43 UTC** before game start to avoid triggering the former binar after merger main. Preparation of the new Linux binary `ac98545d0165` passed through `gq quick`, **2 stream / 4 GiB**, without a window: waiting for **217,943 with**, assembly **275,597 with**, exit **0**. Initial total access limit for **16:22:58.803686 UTC** not extended.

**Quiet Ryzen series completed.** One `gq quiet` with exclusive viewable window, **4 stream / 5 GB / 4 GiB GPU**, performed 6 probes `0,1,0,1,0,1`, 4 flyby `0,1,0,1` and 2 `streaming-shots` `0,1`: **12/12 exit 0**.  `6f22bada6fdb` application: waiting for **0,511 with**, work **1058,079 with**, **15:54:08–16:11:46 UTC**, OOM **0**. LA1/5/15 before **2,23 / 5,05 / 5,20**, after **3,59 / 4,06 / 4,36**. All applications have been completed before the initial time limit; others' games were not interrupted.

All 12 launches use one Linux/Vulkan SHA-256 `7ba5a862a399d0b6f99a4aa834fd3d31d71cce76e5ee4976b2a585c2c8f09ea4`,  `47ca8259…` base, `f200…` format, work content anchored, `NEWWORLD`, `par` mode, window **800×600**. HD-textures disabled by explicit `JIVAT_TEXTURES=` in both modes.  `JIVAT_VOB_STREAMING` is the only thing that changes between OFF/ON; APP_CADENCE/FRAME_PROFILE included. These are Ryzen results, not replacements for the Mac series.

| № | VOB | session_end, with¹ | vobs, ms¹ | malloc in_use / allocated, MiB | Vulkan reserved, MiB¹ |
|---|---:|---:|---:|---:|---:|
| 1 | 0 | 6,97 | 502 | 584,731 / 705,446 | 788 |
| 2 | 1 | 6,53 | 291 | 590,668 / 718,594 | 1172 |
| 3 | 0 | 6,46 | 340 | 584,748 / 706,895 | 1044 |
| 4 | 1 | 6,54 | 352 | 590,515 / 716,430 | 1172 |
| 5 | 0 | 6,60 | 343 | 584,801 / 705,755 | 1300 |
| 6 | 1 | 6,42 | 295 | 590,626 / 717,591 | 1044 |

¹ Lines with standard accuracy CSV `loadprobe_summary.py`; the medians below are calculated from the initial values. Memory at `stream_warm_5s` after the end of the queue Far. [CSV six-piece](../.ryzen/mobsi/round2/probe-summary.csv), [breakdown `--vobs --median`](../.ryzen/mobsi/round2/vobs-median.csv).

| Median of three repetitions | OFF | ON | ON−OFF |
|---|---:|---:|---:|
| session_end, ms | 6598,1 | 6529,7 | **−68,4** |
| vobs, ms | 343,2 | 295,1 | **−48,1** |
| Mobsi, sum of three types of each launch, MS | 58,142052 | 51,464862 | **−6,677190** |
| Containers (159), ms | 14,259202 | 11,700254 | −2,558948 |
| Doors (190), ms | 8,550313 | 7,526811 | −1,023502 |
| Other mobsi (647), ms | 36,373370 | 32,220814 | −4,152556 |
| malloc in_use, MiB | 584,748 | 590,626 | **+5,878** |
| malloc allocated, MiB | 705,755 | 717,591 | **+11,836** |
| Vulkan reserved counter, MiB | 1043,9 | 1171,8 | **+127,9** |
| Live textures, MiB | 113,901405 | 113,901405 | **0** |

The median of mobsi is calculated by the sum of the three types of **at each launch**, not by adding the median of the categories. In all six samples, **996 mobsi**, NearMissing and its integral **0**, at the warmest point Pending **0**. Time of all three categories and `session_end` on quiet Ryzen decreased: additional optimization of loading on these data is not required. Total substage of all vob's `draw_instance` decreased **42,923074→10,103447 ms**, `mesh_shape_cook` remained **62,721276→62,633866 ms**. Global cumulative `vob_create_ms` has grown **39,594694→80,065173 ms**: in ON it includes delayed publication of all types after download and is not a builder time mobsi.

**The +8 MIB memory threshold is not fully accepted.** In-use  allocated grew on **11,836 MiB**, warm RSS **1127→1160 MiB**. Vulkan-the counter counts entire `vkAllocateMemory` pages, including host-visible upload/readback, with **128 MiB** step and free block cache; it's not the size of the living draw-payload. OFF is already fluctuating **788,0 / 1043,9 / 1299,9 MiB**, ON — **1171,9 / 1171,8 / 1043,8 MiB**. These numbers do not prove either the leakage or the fulfillment of the GPU threshold. Live textures are the same, retired **0** in both modes; contract cycles do not leave copies/demand. Tempest/Metal and allocators didn't change. For the final budget, you need quiet Mac/Metal measurements.

| Flying | p99 run, ms | p99 fly, ms | NearMissing peak / integral |
|---|---:|---:|---:|
| OFF 1 | 14,436242 | 15,483259 | 0 / 0 |
| ON 1 | 14,145382 | 14,989897 | 0 / 0 |
| OFF 2 | 14,440819 | 14,966569 | 0 / 0 |
| ON 2 | 14,033812 | 14,632329 | 0 / 0 |
| OFF median | 14,438530 | 15,224914 | 0 / 0 |
| ON median | 14,089597 | 14,811113 | 0 / 0 |
| ON−OFF | **−0,348933** | **−0,413801** | 0 / 0 |

 p99 **ON ≤ OFF +1 ms** is met on both routes. All four **2/2** route files are accepted, APP_CADENCE complete, overflow **0**, warnings **0**. Total **8/8** passes without a pass Near. [ p99 source and counter](../.ryzen/mobsi/round2/fly-metrics.log).

**Footage for Claude, Ryzen/Vulkan:** both `streaming-shots` exit **0**, **10/10 PNG**, five pairs **800×600**;  Codex images are not opened or evaluated.

| Point | OFF | ON |
|---|---|---|
| Market | [PNG](../.ryzen/mobsi/round2/acceptance/shots-0/perf-market.png) | [PNG](../.ryzen/mobsi/round2/acceptance/shots-1/perf-market.png) |
| Port port | [PNG](../.ryzen/mobsi/round2/acceptance/shots-0/perf-harbour.png) | [PNG](../.ryzen/mobsi/round2/acceptance/shots-1/perf-harbour.png) |
| Forest | [PNG](../.ryzen/mobsi/round2/acceptance/shots-0/perf-forest.png) | [PNG](../.ryzen/mobsi/round2/acceptance/shots-1/perf-forest.png) |
| island | [PNG](../.ryzen/mobsi/round2/acceptance/shots-0/perf-island.png) | [PNG](../.ryzen/mobsi/round2/acceptance/shots-1/perf-island.png) |
| First post-teleport shot | [PNG](../.ryzen/mobsi/round2/acceptance/shots-0/perf-market-teleport.png) | [PNG](../.ryzen/mobsi/round2/acceptance/shots-1/perf-market-teleport.png) |

In all **10** frames NearMissing **0**. The first four Pending **0** points have both modes. Immediate teleporter shot in **t=45200 ms**, without `streaming wait`: ON Far Pending **8815**, OFF **0**, NearMissing **0** for both. Full raw records are stored in `/mnt/shared/gothic-ai/sw-vob-mobsi/runs/acceptance-round2`, locally selected artifacts — [acceptance](../.ryzen/mobsi/round2/acceptance/).

Before this series, `gothic-worldbase-contract` (**473502** triangle / **403** piece) and `gothic-mesh-gltf-test` (**8850 assertions**, including the previous static/decal and two mobsi cycles,) exit **0/0**, total **15,743 with**. After the series, fresh `origin/main` **af04e5006** (Chapter End/Fate Map and Dialogues, unchanged ObjVisual/MdlVisual/WorldView/Physics is poured in). Final Mac-Assembly on the merge **6878b3c0c**: exit **0**, SHA-256 `5a7433746054b3d1b9803fc28dcbc980347464b2e1e90c709a4ee5e0852b84af`. The above data relate entirely to Linux-binaryu `7ba5a862…` before the last merger;  mobsi game code has not changed between the images. There was no new LIVE run.

**Round result 2: blocked under conditions Mac.**  NPC Outside mechanics, full save/load and Near, contracts `m5b`quiet Ryzen 6+4 and the staff completed; #700 lined 5. Mac 6+4  Mac frames were not started after the **20 minute** silent machine waiting period had expired; /session_end time and total memory budget on Mac not confirmed. The only LIVE `chests_lobart` allowed confirmed the removal of the clothes, but not the transfer of the clothes to the hero (`no_decision`). There are no repetitions beyond the permitted limit and no changes in the fight/dialogues for the sake of this result.

### Step 1paragraph 6a - Simulation levels NPC day-test bench

2026-11-02. The first ~6 PR item 6. Behavior does not change: both levels perform the previous `Npc::tick`. PR it gives you what you need for each of the following: a NPC level, separate from the 30/60 policy m, and a test bench that proves that the population lives the same in two modes in continuous play day.

**Level.** `NpcSimTier {Full, Simplified}` (`common/game/constants.h`) stored in `Npc` and is not stored.  `NpcSimTiers::desired` (`common/world/npcsimtier.*`) - The hero is always a hero Full;  `auto` actors `NavDemos::fullSimulation` and `BodyArena` are also Full,  Full, if `ChunkResidency::desired(кусок NPC, прежнее состояние)` gives the Near. The previous level selects the output radius of 3, as the previous state of vob; Near includes the camera ring. Without a Manager (`JIVAT_STREAMING=0`, RT) `auto` gives everyone Full. `WorldObjects::updateSimTiers` it is the first in `WorldObjects::tick` (by the residence of the previous frame) and once after downloading save, new world and changing the world; the first appointment is not considered a transition. `NpcProcessPolicy`,  30/60 m, perception and format of the saves are not affected.

**Counters.** `NpcSimTiers::Stats`: NPC by levels, transitions to Full/Simplified, `Npc::tick` time by levels over the last tick and accumulated. Time is measured by one reading of a clock per series of neighbouring clocks NPC one level in the array, not each NPC. The probe is writing a separate recording `[loadprobe-npc-tier]` (`loadprobe_summary.py`: `npc_*_{end,warm,warm_5s}`); `streaming.csv` — five-column `npc_*`; frame profile —  `npc_full_tick`/`npc_simplified_tick` within `world_logic` and the quantity `npc_full`/`npc_simplified`/`npc_tier_transitions`; `toggle chunks` — two-line.

**Stand of the day.** The `npcday <минуты> [период] [shared]` (`common/npcdayjournal.*`) team writes a journal of all NPC (routine, ZS, location, nearest point, etc. queue head, body, HP, inventory hash, mobsi, level) and ZS/routine/death events; [`npc-day-parity.bench`](../scripts/bench/npc-day-parity.bench) — day from fresh `NEWWORLD` (0, 08:00 day), without `set time` and without acceleration of time, the immortal hero test benchs in the valley at the Xardas Tower. [`scripts/npc_day_parity.py`](../scripts/npc_day_parity.py) double-run ([file-metrics](../scripts/bench/README.md#npc-day-parity)).

**What is random and how fixed.**
- Scripts (`Hlp_Random`) and combat (`DamageCalculator`, choice of `FightAlgo` techniques) take `GameScript::rand`: one common `mt19937` in order of tics. `npcday` gives each NPC its own flow (`isolateRandom`, grain from `seed`, stream from the NPC key) so that an extra throw of one NPC in a future simplified performer does not shift the bones of all the following. The game off the test bench remains on the overall flow.
- `std::rand()` (variations of sounds, gestures of dialogue, variant of parrying G2, pauses of sounds of the world, `GlobalEffects`) do not overlap: the process starts from one state, consumption is the same with the same hero and camera.
- The step of the test bench is fixed (30 frames / from game time), so the speed of the machine does not affect the result. Physics Jolt, parallel animation and background downloads in the journal did not give discrepancies.
- Simulation should not depend on memory addresses: ASLR gives each process its own memory. Violation of this rule in LOD animation broke the repeatability of the day ([analysis 2026-11-07](#why-the-day-stopped-repeating-the-lod-animation-phase-2026-11-07)).

**Baseline on Ryzen**, one binar, `seed 73106`, NPC streams separate. full-1  970 game minute: personal game (`ryzen-play`, `--interactive`) by `gq` rules closed the bench window.  full-1 also stood around 10 minutes in a swap due to neighboring applications and ran parallel to engine checks; the magazine didn't get affected.

| Comparison | NPC-sample | Same ZS / TA / HP /Inventory | Position p50 / p95 / max, m | ZS-starts, matching | Death | Magazines |
|---|---:|---|---|---|---|---|
| full-1 vs full-2, up to 970 min | 205 140 | 100 / 100 / 100 / 100 % | 0 / 0 / 0 | 20 126, 100 %, shift 0 | 6 / 6 | casually |
| full-2 vs full-3, day-night | 304 028 | 100 / 100 / 100 / 100 % | 0 / 0 / 0 | 28 944, 100 %, shift 0 | 6 / 6 | casually |
| full-2 vs simplified-1, day-night | 304 028 | 100 / 100 / 100 / 100 % | 0 / 0 / 0 | 28 944, 100 %, shift 0 | 6 / 6 | equal, except for the column `tier` |

Natural discrepancy of the test bench - **zero**: with one performer, the day is repeated by byte, including the time in the state, the heads of queues and the hashes of inventory.  [`npc-day-parity.tolerances.json`](../scripts/bench/npc-day-parity.tolerances.json) requires a complete match. First, completeness checks are performed: both runs are completed (`end_reason` = `done`), reached the requested minutes and ended at the same time there are no samples of only one run and NPC, which is at the end of one run and disappeared in another (such NPC is considered in the checks of life and inventory at the end of the run). Metrics on the general samples of truncated run do not see. With these checks, the full-2/full-3 and full-2/simplified-1 pairs pass (exit 0),  full-1/full-2 fails, as it should: full-1 is not complete finished at 970 minute, 98 888 samples are only available in full-2,  17 NPC has different inventory at the end (970 and 1440 minutes). Any discrepancy gives a verifiable edit; PR, the person who changes the performer declares his or her admission to the path and time on top of it (`--max-pos-p95` and other keys). Comparison reports and raw runs — `/mnt/shared/gothic-ai/sw-npc-tier/` (`runs/day-*`, `reports/*.md`).

**The price of tics NPC** (base next PR; 1053 NPC, stand-up 12–15 ms). full-2: `Npc::tick`  NPC averages **2,65 ms** per tick world (p50 2,44, p95 3,86, max 4,28). simplified-1 with the same performer Simplified **2,28 ms** (p50 2,23, p95 2,99), hero in Full **0,08 ms**;  2,36 ms - in the noise of neighboring applications. Short probe in `auto` (60 min, `JIVAT_LOADPROBE=1`): on `session_end` to the first tick 151 Full / 902 Simplified,  `goto` Hero to Valley and `streaming wait` — 274 / 779 (125 transitions to Valley Full); hourly 3 transition Full and 2 in Simplifiedat the end 275 / 778. Full **0,78 ms** per tick (~2,8 μx on NPC: next to the hero `AiNormal` and perception), Simplified **1,45 ms** (~1,9 μs per NPC). This probe starts at 2 minutes later because of `streaming wait`, so it is not comparable to a day.

**Limitations of the test bench.**
- The hero stands in the valley: rats and blood flies attack the immortal hero all day, 6 monsters die nearby. For comparison, only the distant life is `--min-hero-distance 60`.
- Twins - monsters that appeared at one point - receive a number in order of the launch array: when they diverge, they can swap roles.
- A state that begins and ends in one tick of the world, the survey of events does not see.
- The journal removes its streams of random numbers at completion and stop. With `bodyarena` in one scenario, `npcday` does not start: the arena itself isolates the actors and when reset clears all streams.
- Days in the window – 37–45 minutes of exclusive Ryzen and ~55 MB magazine window; user's personal game closes the bench window.
- 2026-11-02: booth goes without a window ([measurement](../reports/compute/2026-11-02-headless-bench/README.md)). `gothic-body-runner --game-parity`  lockstep, `batch` application without window and graphics card, ~2 core, 440 MB, day ~30 minutes. The flag gives the runner what the window changes the simulation: the AI bridge, the radius of 40 m effects from the camera, the body tracks turned off. Days of window and runner of the same build passed `npc_day_parity.py` with these tolerances (code 0). Only Leicester’s `queue`/`head` differ: in the window, his conversation with the hero takes away the dialogue menu. With the baseline above the run of this assembly is not compared: it has a different base and cache of furniture and destruction. Levels are matched in pairs of runs without a window; A window is only needed when the window changes what the window does differently.

Check: assembly of `Gothic2Notr` on Mac;  Ryzen `gothic-worldbase-contract` (including new level checks) `gothic-mesh-gltf-test` (8850 assertions), `gothic-body-watch-test` (28 cases, 469 assertions); e2e `check_walk` (3/3) and `load_rewind` (4/4); `scripts/check.py run` — 104 + 11 test.

### Step 1paragraph 6b - logical state of the body and hours of action

2026-11-02. Second PR of the point 6. `NpcLogicalState` (`common/world/npclogicalstate.*`)  NPC belongs to the player and is still working in the shadow of the former artist: game readers remain on the Internet `Pose`/`MdlVisual`. Position and turn are not copied. The state stores the final body state, states of all layers for accurate `hasState`/`hasStateFlag`, mobsi mask, weapon, sequence and clock. Start, speed, combination and loop/transition class allow you to calculate progress and expected end in `Animation::Sequence` without reading the current time of live `Pose` to predict the end.

Between the inputs, `advance(now)` does not read `Npc` or `Pose`: it completes the layer and launches `Sequence::nextPtr`, calculates the state of the body from the predicted layers and changes the weapon over time `SET_FIGHT_MODE`. Beginning/speed is copied only when downloaded and in an explicit record of change of the performer, not at every tick. Selecting the next animation via overlay/item destination/rotation, mobsi mask, drop and script states – external inputs of the next steps. Their re-bounds have their own counters; body/weapon, affected by the apparent input of this tick, excluded from the scalar comparison. Unknown natural-next is separately compared and counted as re-anchor, without claiming a life cycle overlap of the layer.

The full item insert/remove, `DEF_*`, windows, morph, steps, sound and PFX schedule is built with only the following `JIVAT_NPC_LOGIC_AUDIT=1`. In default mode `0` remain hours of layers and the minimum events of the weapon, necessary for the forecast itself.  6d does not have full-time readers; when they are available, they can be built on request. It's a record, not a performance: objects, damage, effects and real weapons are changed by the former performer. The observer of actual events covers tags, ground and morph; /PFX sound and windows are not declared checked at the time of execution.

Once after animation workers, on the main stream: first advances the previous forecast, then compares with the body, then applies the accumulated inputs of this tick. Fields modified by the explicit input are considered re-anchor and excluded from scalar comparison. `body_samples`/`weapon_samples` the number of comparisons made. Native layer removals  weapon events is an observation, not a source of correct prediction; unpredicted next is marked separately before re-binding.

`JIVAT_NPC_LOGIC_AUDIT=0` by default, turns off comparisons and histograms. `npc-day.json` contains `by_action`/`by_animation`: `end_error_ms`, an error regarding the actual departure of the layer from Pose, `wait_error_ms` – separately relative to the passage of the native AI barrier. The predicted time of both comparisons is taken from its own layer, its beginning, speed and speed Sequence; `aniWaitTime` it is not used to calculate the beginning or end. The ambiguous layer is maintained unknown. For a repeat PlayAni of an existing loop, the admission entry begins one new period Sequence;  loop itself has no natural care.

Error distributions are stored in milliseconds; events are considered mismatch only at `|error| > dt` of the current world tick. Early/Late Ends and Expectations Separated. `reanchored_inputs` distinguishes explicit start/removal layer, speed, hit-stop, combo, weapons  mobsi mask, drop, script state and next solutions requiring performer. The counters are available in load probe and frame profile. `deferred_admissions` counts path/physics (6c), rotation (6c) and dialogue output (6d) attempts, including repeated queue calls.

**Conservation: Canonical Recovery, a solution for 6b.** After loading, the standard is a really restored body: the `Pose` layers, the remaining queue, waiting times and the rest of the body ZS.  [`body_watch_test.cpp`](../Jivat/tests/body_watch_test.cpp) (`gothic-body-watch-test`) checks in the middle of `PlayAni`, getting up and getting a weapon and compares the logical state with this reference. Format of the same format, existing saves are read by the same code. Equality of previous history of action before preservation is not promised:

- [`nextAiAction`](../Jivat/common/world/objects/npc_aiqueue.cpp) remove the team from the line before execution. Successful [`AI_PlayAnim`/`AI_PlayAnimBs`](../Jivat/common/world/objects/npc.cpp#L6138) they may leave the same time frame and time frame; [`AI_StandUp`/`AI_StandUpQuick`](../Jivat/common/world/objects/npc.cpp#L6176) they also do not retain the origin of the rise. [`saveAiState`](../Jivat/common/world/objects/npc_save.cpp) writes deadlines, ZS and remaining queues, but not already removed team.
- [`Pose::save`](../Jivat/common/graphics/mesh/pose.cpp#L191) the sequence name, body state and the beginning. In 195–204 lines, the beginning at the changed speed is recalculated to save the current frame; time velocity, hit-stop and initial beginning are not recorded. Downloading returns its own animation speed and canonical beginning.
- Therefore 6b Restores a recognizable kind of action from the surviving layers and expectations. **Point 6f is open:** for a NPC without a body, you need your own stored record of the logical action, its origin, clock, and events already performed; the existing format does not contain such a history.

**Reader's census.** Below the links are rechecked for the current code of this branch. "Covered" means that the data is already presented in the `NpcLogicalState`; the game is still reading the body. Having a timer doesn't mean that a bodyless performer has appeared in this PR.

| Group | Readers and Real Sources | What's in 6b; what remains |
|---|---|---|
| General state boundary | [`Npc::bodyState`, `bodyStateMasked`, `hasState`, `hasStateFlag`](../Jivat/common/world/objects/npc.cpp#L7039); [`Pose::bodyState`, `hasState`, `hasStateFlag`](../Jivat/common/graphics/mesh/pose.cpp#L274); [`Npc::weaponState`](../Jivat/common/world/objects/npc_weapons.cpp); [`Npc::animProgress`](../Jivat/common/world/objects/npc_ranged.cpp#L329) | The states of all layers are covered, their flags/modifiers, weapons, progress by name. `bodyState`: dead/unconscious/falling priority;  mobsi mask replaces the layers; `hasState` and `hasStateFlag` check each layer separately and mobsiSo one bits are not enough. |
| 6c: turn-and-turn | [`MoveAlgo`](../Jivat/common/game/movealgo.cpp#L199): body/weapon, `Pose::isStanding/hasState`, `Npc::isFlyAnim/isJumpAnim/isAttackAnim`; [`Npc::isStanding/isJumpAnim/isFlyAnim/isFallingDeep`](../Jivat/common/world/objects/npc_visual.cpp), `animMoveSpeed`, `prepareTurn`; [`NpcKeys`](../Jivat/common/game/npckeys.cpp#L58): condition, standing/attack; [`AnimationSolver`](../Jivat/common/graphics/mesh/animationsolver.cpp#L118): `isInAnim`, body state, standing, hasAnim | Body/weapon/identity and clock layers covered. Graph path, angle and turn time, root motion, jump, water, fall and collisions require 6c. `Pose::translateY`/bones not replaced. |
| 6d: queue | [`Npc::tick`](../Jivat/common/world/objects/npc.cpp#L5828): hasAnim and waiting times; [`nextAiAction`](../Jivat/common/world/objects/npc_aiqueue.cpp): `PlayAnim*`, remove/draw weapon, stand-up, `UseItemToState`, mobsi and output; [`MdlVisual::isStanding/hasAnim`](../Jivat/common/graphics/mdlvisual.cpp#L1640), [`Interactive::setMobState`](../Jivat/common/world/objects/interactive.cpp#L497) | Sequences, predicted dates and events recorded. Event execution, items and slots, mobsi, availability of animation scheme in solver, confirmation of transitions and duration of the present are postponed dialogue output. |
| 6d: externals Daedalus | [`npc_getbodystate`](../Jivat/common/game/gamescript_npc.cpp#L213), [`npc_isinfightmode`](../Jivat/common/game/gamescript_npc.cpp#L426), [`npc_hasreadiedweapon/meleeweapon/rangedweapon`](../Jivat/common/game/gamescript_npc.cpp#L602), [`npc_hasbodyflag`](../Jivat/common/game/gamescript_npc.cpp#L723) | All six places are read by body/weapon/flags through the `Npc`; no external is translated into a logical state. |
| 6d: bridge | [`npcview::weapon/body`](../Jivat/ai_bridge/npcview.cpp#L75), [`npccontroller`](../Jivat/ai_bridge/npccontroller.cpp#L682): weapons, waiting for `animProgress`, body in diagnosis, [`hasAnim` beforehand play_ani](../Jivat/ai_bridge/npccontroller.cpp#L424); [`stucklogger`](../Jivat/ai_bridge/stucklogger.cpp#L116): item-interaction | Observable scalar data covered; controller lifecycle, animation performance and dialogue output remain 6d/6f. The conduct and protocol of the bridge. |
| 6e: fight | [`FightAlgo`](../Jivat/common/game/fightalgo.cpp#L48), including `isPrehit`; [`ArcherAi`](../Jivat/common/game/archerai.cpp#L222), [duration reload `animTime`](../Jivat/common/game/archerai.cpp#L195) from `Sequence::totalTime` to solver (not progressing Pose); [`Npc::implAttack`](../Jivat/common/world/objects/npc_attack.cpp#L37): standing/attack, duration and windows; [`bodyObservationState`](../Jivat/common/world/objects/npc_observation.cpp); [`BodyController`](../Jivat/common/game/bodycontroller.cpp#L220), [`BodyObservations`](../Jivat/common/game/bodyobservations.cpp#L463), [`BodyTrajectory`](../Jivat/common/game/bodytrajectory.cpp#L214) | Body/weapon/sequences, predicted events and windows recorded. Combo/interruptions, dynamic /hit-stop speed, precision hit/block/damage, P30 and physical reactions require 6e; animation time does not replace the decision of the battle. |
| 6e: perceptions and witnesses | [`Attention`](../Jivat/common/world/objects/attention.cpp#L40): armed/sneak/lie/run; [`WorldObjects::isTargetedBy`](../Jivat/common/world/worldobjects.cpp#L841); [`Npc::isLie`](../Jivat/common/world/objects/npc.cpp#L8738) → perception/witness; weapon physics-noise; [`canSeeNpc/canSeeNpcOverEdge`](../Jivat/common/world/objects/npc_perception.cpp) |  body/weapon scalars covered. Head, bones, sight/shot availability, rooms, remote perception and combat remain 6e. Dead/unconscious they are from ZS, not from the script Pose. |
| 6e: bridge-watcher | [`npcfind`](../Jivat/ai_bridge/npcfind.h#L79), [`npcobserver`](../Jivat/ai_bridge/npcobserver.cpp#L158): weapon/lie, [`isLie` battlefield](../Jivat/ai_bridge/npcobserver.cpp#L1059); [`aibridge_debug`](../Jivat/ai_bridge/aibridge_debug.cpp#L667), [`beasts`](../Jivat/ai_bridge/beasts.cpp#L46), [`necromancy`](../Jivat/ai_bridge/necromancy.cpp#L212) | Body/weapon/lie presented; event monitoring, NPC availability checks and controllers are unchanged. |
| Body performance | [`MdlVisual`](../Jivat/common/graphics/mdlvisual.cpp#L964): body/weapon, reload progress, hasAnim/standing, combo, gesture `isInAnim`; [`FootIk`](../Jivat/common/graphics/mesh/footik.cpp#L297) | Conditions and times are presented; IK, bones, geometry, ammo-view, gestures and body effects are not executed by a logical state. Their absence/return — 6f; implication — 6d. |

Index of all scalar readings across the boundary (`bodyState`, `bodyStateMasked`, `hasState`, `hasStateFlag`, `weaponState`, `animProgress`, `animDuration`); numbers – file lines, several calls in a line are listed once. It includes the player and the diagnostics so that they don't disappear in a future reader replacement. New `npclogicalstate.cpp` reads the body only in rebuild and audit; these readings don't advance the forecast. Direct identity queries animation, windows and standing are listed by groups above.

| File |  scalar readings strings |
|---|---|
| [`common/game/archerai.cpp`](../Jivat/common/game/archerai.cpp#L222) | 222, 223 |
| [`common/game/bodyarena.cpp`](../Jivat/common/game/bodyarena.cpp#L435) | 435 |
| [`common/game/bodycontroller.cpp`](../Jivat/common/game/bodycontroller.cpp#L220) | 220, 331, 332, 354, 869, 875, 887, 901 |
| [`common/game/bodyobservations.cpp`](../Jivat/common/game/bodyobservations.cpp#L463) | 463, 467 |
| [`common/game/fightalgo.cpp`](../Jivat/common/game/fightalgo.cpp#L48) | 48, 59, 68, 71, 79, 82, 384 |
| [`common/game/gamescript.cpp`](../Jivat/common/game/gamescript.cpp#L2293) | 2293, 2510, 2682, 2692, 2700, 2803 |
| [`common/game/inventory.cpp`](../Jivat/common/game/inventory.cpp#L911) | 911 |
| [`common/game/movealgo.cpp`](../Jivat/common/game/movealgo.cpp#L199) | 199, 250, 260, 268, 303, 734, 836, 857, 940, 1070, 1072, 1364, 1482 |
| [`common/game/npckeys.cpp`](../Jivat/common/game/npckeys.cpp#L58) | 58, 65, 112, 146, 148, 150 |
| [`common/game/npckeysbench.cpp`](../Jivat/common/game/npckeysbench.cpp#L284) | 284 |
| [`common/game/playercontrol.cpp`](../Jivat/common/game/playercontrol.cpp#L98) | 98, 131, 226, 250, 331, 373, 487, 582, 588, 742, 822, 823, 824, 1046, 1106, 1146, 1150, 1155, 1222, 1502, 1533 |
| [`common/game/simulationstep.cpp`](../Jivat/common/game/simulationstep.cpp#L80) | 80 |
| [`common/graphics/mdlvisual.cpp`](../Jivat/common/graphics/mdlvisual.cpp#L964) | 964, 983, 1011, 1044, 1045, 1075, 1182, 1817, 1979, 2020, 2022, 2058, 2059, 2092 |
| [`common/graphics/mesh/animationsolver.cpp`](../Jivat/common/graphics/mesh/animationsolver.cpp#L128) | 128, 162, 169, 201, 325, 349, 374 |
| [`common/graphics/mesh/footik.cpp`](../Jivat/common/graphics/mesh/footik.cpp#L297) | 297, 311 |
| [`common/mainwindow.cpp`](../Jivat/common/mainwindow.cpp#L257) | 257, 782, 783, 889, 1181, 1257 |
| [`common/navbench.cpp`](../Jivat/common/navbench.cpp#L394) | 394 |
| [`common/navdemos.cpp`](../Jivat/common/navdemos.cpp#L242) | 242, 1023, 1705 |
| [`common/navtransitions.cpp`](../Jivat/common/navtransitions.cpp#L109) | 109, 350, 562 |
| [`common/npcdayjournal.cpp`](../Jivat/common/npcdayjournal.cpp#L178) | 178 |
| [`common/testbench.cpp`](../Jivat/common/testbench.cpp#L1634) | 1634, 6112, 6151, 8116, 8183, 10277, 10333, 11355, 11356, 12709, 12710, 14550, 15265, 16384, 16385, 16597, 16606, 18292, 18494, 18551, 18578, 19638, 19658, 20002, 20849 |
| [`common/ui/inventorymenu.cpp`](../Jivat/common/ui/inventorymenu.cpp#L113) | 113, 115, 208 |
| [`common/world/objects/attention.cpp`](../Jivat/common/world/objects/attention.cpp#L40) | 40, 44, 63, 70 |
| [`common/world/objects/npc.cpp`](../Jivat/common/world/objects/npc.cpp#L1614) | 1614, 1716, 1880, 2071, 2155, 2156, 2408, 2646, 2648, 3270, 3280, 3313, 3378, 3388, 3773, 3791, 3921, 3922, 4193, 4322, 4401, 4486, 4487, 4510, 4631, 4668, 4669, 4730, 4898, 4987, 5015, 5029, 5388, 5600, 5805, 5809, 5814, 5820, 5997, 6129, 6186, 7047, 7054, 7059, 7067, 7127, 7179, 7182, 7465, 7509, 7517, 7544, 7569, 7596, 7629, 7631, 7665, 7699, 7707, 7718, 7737, 7841, 7927, 7963, 7970, 8018, 8037, 8104, 8105, 8226, 8253, 8281, 8350, 8452, 8531, 8537, 8539, 8555, 8603, 8614, 8637, 8656, 8669, 8739, 8804, 9157, 9188, 9712, 9782, 9995, 9996 |
| [`common/world/npclogicalstate.cpp`](../Jivat/common/world/npclogicalstate.cpp#L364) | 364, 529, 531, 536, 538 |
| [`common/world/world.cpp`](../Jivat/common/world/world.cpp#L884) | 884, 892, 1498 |
| [`common/world/worldobjects.cpp`](../Jivat/common/world/worldobjects.cpp#L841) | 841 |
| [`common/world/worldsound.cpp`](../Jivat/common/world/worldsound.cpp#L349) | 349 |
| [`ai_bridge/aibridge_debug.cpp`](../Jivat/ai_bridge/aibridge_debug.cpp#L667) | 667 |
| [`ai_bridge/beasts.cpp`](../Jivat/ai_bridge/beasts.cpp#L46) | 46 |
| [`ai_bridge/necromancy.cpp`](../Jivat/ai_bridge/necromancy.cpp#L212) | 212 |
| [`ai_bridge/npccontroller.cpp`](../Jivat/ai_bridge/npccontroller.cpp#L682) | 682, 740, 772 |
| [`ai_bridge/npcfind.h`](../Jivat/ai_bridge/npcfind.h#L79) | 79 |
| [`ai_bridge/npcobserver.cpp`](../Jivat/ai_bridge/npcobserver.cpp#L158) | 158, 360, 422, 829 |
| [`ai_bridge/npcview.cpp`](../Jivat/ai_bridge/npcview.cpp#L75) | 75, 94 |
| [`ai_bridge/stucklogger.cpp`](../Jivat/ai_bridge/stucklogger.cpp#L116) | 116 |

Direct `Pose`/`MdlVisual` queries (including `pose`/`targetPose` local links, schema availability, and layer identity;  `Pose` methods are not duplicated):

| File | Lines of direct requests |
|---|---|
| [`ai_bridge/npccontroller.cpp`](../Jivat/ai_bridge/npccontroller.cpp#L424) | 424 |
| [`common/game/bodycontroller.cpp`](../Jivat/common/game/bodycontroller.cpp#L513) | 513, 918, 924, 925, 964 |
| [`common/game/bodytrajectory.cpp`](../Jivat/common/game/bodytrajectory.cpp#L214) | 214, 220, 246, 266, 267, 297 |
| [`common/game/movealgo.cpp`](../Jivat/common/game/movealgo.cpp#L250) | 250 |
| [`common/graphics/mdlvisual.cpp`](../Jivat/common/graphics/mdlvisual.cpp#L1075) | 1075, 1182, 1622, 1629, 1636, 1641, 1817, 1872, 1979, 2029, 2045 |
| [`common/graphics/mesh/animationsolver.cpp`](../Jivat/common/graphics/mesh/animationsolver.cpp#L118) | 118, 128, 162, 165, 169, 201, 325, 337, 339, 349, 371, 372, 374, 376, 381, 382, 384 |
| [`common/world/npclogicalstate.cpp`](../Jivat/common/world/npclogicalstate.cpp#L354) | 354, 355, 358, 524 (rebuild and Diagnosis of Disparity) |
| [`common/world/objects/interactive.cpp`](../Jivat/common/world/objects/interactive.cpp#L497) | 497 |
| [`common/world/objects/npc.cpp`](../Jivat/common/world/objects/npc.cpp#L70) | 70, 87, 88, 705, 1450, 1891, 1933, 2119, 2367, 2368, 2644, 2646, 2648, 3077, 3079, 3374, 3380, 3390, 3394, 3414, 3418, 3426, 3937, 3940, 4006, 4009, 4018, 4087, 4099, 4116, 4219, 4259, 4284, 4298, 4338, 4437, 4438, 4456, 4471, 4484, 4485, 4695, 4696, 4697, 4698, 4699, 4700, 4702, 4707, 4712, 4714, 4802, 4970, 4974, 5174, 5178, 5179, 5180, 5215, 5218, 5881, 5958, 6144, 6156, 6197, 6811, 6820, 7047, 7059, 7067, 7659, 7735, 7749, 7754, 8019, 8026, 8037, 8039, 8063, 8146, 8196, 8427, 8603, 8825, 8829 |

**Save/load, post-review #758.** `gothic-body-watch-test`: **32 case / 2872 verification**, exit 0. Immediately after downloading, the audit reads the already constructed forecast without repeating the forecast sync. The test is setting up the outdated body/weapon and check that the audit finds them; A separate copy of the state goes on `advance(now)` without Pose inputs, including layer end, `nextPtr`, and weapon change. Type and proper sequence of the reconstituted action are clearly checked. In three phases **240 682 sample**, body/weapon mismatches **0/0**; step of the world 33 ms. Draw it is maintained after positive progress, until the first `SET_FIGHT_MODE`.

| Action and its own sequence | Beginning of the layer before → after, ms | Speed to and after | Canonical type | End of layer before → after, ms | Layer removal/release error wait, MS |
|---|---:|---|---|---:|---|
| PlayAni, `T_STAND_2_PEE` | 12046 → 12145 | 0,5 → 1 | `AI_PlayAnim` | 20048 → 16146 | +25 / −41 |
| Getting up, `T_WOUNDED_2_STAND` | 16369 → 16369 | 1 → 1 | `AI_StandUp` | 19770 → 19770 | +31 / +31 |
| Getting out, `T_1H_2_1HRUN` | 19999 → 19999 | 1 → 1 | `AI_DrawWeaponMelee` → `AI_DrawWeapon` | 20320 → 20320 | +29 / no wait |

Removal of the layer in all three cases fits into the tick. The difference between PlayAni and the native expectation of **−41 ms** is now visible, not hidden, by calculating the prediction from `aniWaitTime`: preserved **16079 ms** barrier, **16105 ms** barrier passage, forecast of end of reconstituted **16146 ms** layer, actual layer departure **16171 ms**. The game retains the old anticipation, but normalizes the time speed; this is a loss of information format, not an error of independent watches.  draw has no native wait at all. After getting up native clearly Idle: a copy without this new entry body **0**- The performer **98304**. This is a separate re-anchor, not a match to the forecast `nextPtr`.

Preexisting 6b. preservation **9 277 540 byte** it was a complete one body-watch: **32 case / 2868 inspections**, exit 0, **46,972 queue**. The format hasn't changed.  6f 's open point on its own stored record remains valid.

**Contracts.**  `~/.codex/checks/gothic/engine-targets.sh` on Ryzen via `gq quick`, 12 streams / 13 GiB: worldbase — **473 502 triangle, 403 piece, CRC32 c6175151**; mesh/glTF — **8850 check-up**; body-watch — **32/2872**. Exit **0**, **451,035 queue**. Mac `Gothic2Notr`: exit **0**, **354,476 with**. `scripts/check.py run`: **6/6  0,76 with**, exit 0; first expectation of CSV columns corrected from 226 to 241 (five new fields in three stages).

When preparing new checks, two test bench expectations were corrected: a copy without inputs is not obliged to guess the explicit Idle after standing up;  draw retention must precede fight-mode tag, not occur after four fixed steps. Both cases are then tested on proper preparation. GCC- JSON indentation warning corrected before acceptance assemblies.

**Cost by default, audit off.** Quiet Ryzen run of the same first **60,0058 play-minute**, seed 73106: **1053 NPC**, **7449 tics**, `end_reason=done`, **95,569 with** magazine proper (**105 with** of the entire game). `logic_audit.enabled=false`, histograms and complete event schedules are missing. The sum of the measured path is **2 150 160 958 snuff**, or **0,288651 ms/tick of the world**, **0,274122 μ/NPC tick**. Now pass one after animation workers, not 3–4 copying Pose per tick. Time includes moving the clock, applying inputs and rearranging the minimum events of weapons; recording the entry to the Pose queue outside this timer. Its full price, along with the rest of the frame, is checked by a separate pair `streaming-flythrough`. The cost hours are included in the journal only for the time of this measurement; play-play audit=0 they're gone.

**One quiet flyby of audit off against main.** `BENCH_HOST=ryzen scripts/bench.sh streaming-flythrough`, one pair on the previous `288c025e…` base, unchanged route/window/content. Main — A `54d65a79d` image in a normal ignored source folder; other branches and worktree have not changed. Both runs exit **0**, main **194 with**, branch **193 with**.

| Route | Main p99, ms | Branch p99, ms | Difference, Ms |
|---|---:|---:|---:|
| run | 14,708625 | 14,643035 | −0,065591 |
| fly | 15,255381 | 14,725794 | −0,529587 |

There was no deterioration in this pair; it's one pass of each side, not a series to assess the noise. The first run of the branch did not complete normal cadence and did not give frameprofile.csv for the first time **305 with**; he's out. The same code replay ended. Between preparations, the general index of the base was replaced by an incompatible format: one cost-The run is completed before the world is loaded for **1 with**without npc-day.json. For the cost/fly-by and subsequent days, the path and fingerprint of the previous base are clearly fixed; pointer.

**Daily admission after revue #758.** Previous mirror results removed. New full is complete: `done`, seed **73106**, **1440,003 play-minute**, **178 759 tics**, **1053 NPC**, **2306,280 with**. Binary SHA-256 `f18fb025ee23d1442ef569680c3e0506aa5e4ef59f1e152a4002bd3a21cde87f`, cache `eb6d1adb6834…`; past-base `288c025e…`. Simplified finished in the same binar: **1440,003 play-minute**, **178 759 tics**, **2288,976 with**; at the end of **1 Full / 1052 Simplified**, y full **1053 Full**. Both `done` magazines, without truncation.

| Comparison with strict tolerances | NPC-sample | ZS / TA / HP / stock | Position p50 / p95 / max, m | ZS-kick-off | Death | Outcome |
|---|---:|---|---|---|---|---|
| full → simplified | 304028 | 100 / 100 / 100 / 100 % | 0 / 0 / 0 | 100 %, shift 0 | 6 / 6 | 15/15, exit 0 |
| full → 6? `day-full-2` | 304028 | 100 / 100 / 100 / 100 % | 0 / 0 / 0 | 100 %, shift 0 | 6 / 6 | 15/15, exit 0 |

CSV unchanged. Additional `logic_audit` in JSON comparer ignores. Completeness checks passed: no samples of only one side and missing NPC at the end. Comparison full/simplified occupied **23,816 with**s 6 — **59,909 with**. In all 14472 pairs, ZS starts shift 0.  baseline copy previously verified on SHA-256 three files from `/mnt/shared/gothic-ai/sw-npc-tier/runs/day-full-2/`.

**Independent full-time audit.** All the full and simplified counters and distributions are the same except for the `wall_ns`; the tables below are the same for each mode. **188 233 227** NPC-tics; comparison body **188 061 554**, weapon **188 233 221**. Explicit new inputs have ruled out the corresponding field in **171 673** body and **6** weapon ticks. The unknown natural-next is first compared to the previous forecast, then considered a separate re-anchor; the coincidence of the scalar is not declared a coincidence of the unknown life cycle of the layer.

| Disparity/observation | Number | Reason |
|---|---:|---|
| body `65536 → 98304`, T_WALKTURNL → S_WALK | 140 | The role of the retained turn is not transferred (6c) |
| body `65536 → 98304`, T_WALKTURNR → S_WALK | 2027 | Same turnaround role (6c) |
| body `0 → 98304`, layer → S_WALK | 22 | The next layer is determined by the performer, not by the performer `nextPtr` (6c/6d) |
| body, everything | **2189** | All pairs are higher, there are no other types |
| weapon | **0** |  SET_FIGHT_MODE forecast checked before inputs |
| layer removal: earlier/later | **0 / 112645** | 112854 deleting 209 in time for the time being; late ≤33 ms |
| native wait: sooner or later | **0 / 87265** | 87408 releases, 143 just in time; late ≤33 ms |
| event beyond `dt` | **0 / 155856** | Distribution is maintained, maximum 34 ms at step 33–34 ms |

The reason for the turns is checked by code: [`isRotate`](../Jivat/common/graphics/mesh/animation.h#L102) is the Asset flag, and [`Pose::solveNext`](../Jivat/common/graphics/mesh/pose.cpp#L926) holds only the Asset flag `sq==rotation`. Role assigned [after startAnim](../Jivat/common/graphics/mesh/pose.cpp#L1627); PlayAni this can be used without the same WALKTURN. Removing guard `isRotate` would have broken recorded turns. This is clearly left input **6c**: role-set/clear plus angle; it must also be rebuilt from the saved name `rotation`. The full `executor_next_6c_6d` below takes into account repeated bindings rather than layer matching.

**Separate clocks by type.** `n` removals - natural cares of the layer, including canonically defined transitions; `n` wait — real-life passages of the native barrier. These are not unique teams. Interruptions are not included in the distribution of removal. `—` this means that there was no such observation, not zero error.

| Type | n removal | Removal of p50/p95/max, ms | n wait | Wait p50/p95/max, ms |
|---|---:|---|---:|---|
| `AI_RemoveWeapon` | 27 | 26/32/33 | 0 | — |
| `AI_PlayAnim` | 38208 | 32/33/33 | 37415 | 32/33/33 |
| `AI_PlayAnimBs` | 68778 | 32/33/33 | 48956 | 32/33/33 |
| `AI_StandUp` | 87 | 32/33/33 | 0 | — |
| `AI_UseMob` | 4558 | 32/33/33 | 0 | — |
| `AI_UseItemToState` | 1091 | 6/26/33 | 1037 | 6/26/33 |
| `AI_DrawWeaponMelee` | 36 | 26/32/32 | 0 | — |
| `AI_Attack` | 69 | 32/33/33 | 0 | — |

In all observed distributions of p95/max ≤33 ms. To stand up with wait, there is a separate save/load check above; the daytime standings in this section did not give exemption aniWaitTime. `by_animation` contain **268 name-name**ooh **176** there is a natural end, everyone has p95/max ≤33 ms. Examples: T_STAND_2_PEE — 4 end, 32/32/32 ms; T_1H_2_1HRUN — 32, 26/26/26 ms; T_1HRUN_2_1H — 25, 26/26/26 ms.  loop S_FISTWALKL has no natural end; 16737 events, error 20/27/34 ms, mismatch **0**.

| Repeated binding/unpredicted entry | Number | Stage/value |
|---|---:|---|
| `admitted_action_layer_unknown` | 105254 | own layer of tolerance is not defined |
| `combo_6e` | 1265 | combo |
| `executor_next_6c_6d` | 21806 | the next layer depends on the performer |
| `explicit_layer_remove` | 98252 | stripping |
| `explicit_weapon` | 6 | weaponry |
| `hit_stop_6e` | 12 | hit-stop |
| `hit_stop_end_6e` | 12 | ending hit-stop |
| `interactive_mask_6d` | 1491 | mask mobsi |
| `layer_start` | 182477 | start-up |
| `script_state_6e` | 6 | script state/death |
| `speed_6e` | 20 | speed |

Unknown — number of admission attempts, including repeated calls/lack of new layer; for them, the watch is not selected on the longest layer and zero error they are not considered. The following data on the path, angle, dialogue and the role of /next remain inputs 6c–6e.

| Admissions without a predictable timer | Attempts | Breakdown |
|---|---:|---|
| path/physics, 6c | 17089 | GoToNpc 4622; GoToNextFp 6566; GoToPoint 5853; Flee 48 |
| angle/alignment, 6c | 706241 | TurnToNpc 36317; AlignToFp 425812; AlignToWp 244112 |
| dialogue output, 6d | 31620 | Output 567; OutputSvm 31051; OutputSvmOverlay 2 |

**Price audit on:** **75 734 597 391 snuff**, **0,423669 ms/tick of the world** day-by-day. This is the time of the shadow/audit path itself, not the difference of the full frame with OFF. Separate OFF Measurement above – first 60 minutes; periods are not given as A/B difference of the same frames.

**E2e final-code, audit=1:** `check_walk` **3/3  137 with**, `load_rewind` **4/4  50 with**, both exit 0, fake ASR/TTS.

Raw data and complete distributions: `/mnt/shared/gothic-ai/sw-npc-logic/review758/runs/review-full-pinned/` and `/mnt/shared/gothic-ai/sw-npc-logic/review758/runs/review-simplified-pinned/`; check-up — `/mnt/shared/gothic-ai/sw-npc-logic/review758/checks/`.  SHA-256 archives matched local **6/6** files of the day received.

**Inventory:** 36  scalar reads and 9 direct Pose/MdlVisual requests files, including scripts externals, ai_bridge and reading the audit itself only at rebuild/comparison. Layer/mask states, weapons and clocks are presented; motion/turning – 6c, events/objects /mobsi/dialogues – 6d, perception/fight — 6e. Preserving one’s own history of logical action remains open to the public 6f.

### Twisting frame on Vulkan from the growth of bindless arrays (2026-11-02)

**Symptoms.**  e2e on Ryzen `neural` and `neural-group` was 0,6–0,75  hero teleports and then every 1,5–2,5 from the entire battle. P30 catch up 13 solution ~120.  `JIVAT_STREAMING=0` went smoothly ( [e2e](e2e.md#plan-and-log) magazine, entry 2026-11-01).

**Measurement.** Time log of long frames by phase (`JIVAT_HITCH_MS`, `main` is not included), script `neural`, Ryzen/Vulkan:
- the entire snatch falls on the recording of the frame `renderer.draw`: 544–783 ms; tick, residency update, focus and texture demand – less than 1 ms;
- in each such frame, Tempest creates 18–26 of new graphics PSO (`vkCreateGraphicsPipelines`), 530–741 ms. New sets of descriptors cost 1–4 ms, re-creation of arrays - 0–1 ms;
- in the same seconds published 26 → 352 piece Far (ring drips after teleport), bakets becomes 1794 → 5133.

**Reason.** `VPoolCache::allocBindless` created a set layout from the exact size of each bindless array. `DrawBuckets` rounds the arrays to 1024, so each new size gives a new layout of the pipeline and a new instance of each PSO frame (`VPipeline::instance` caches them in the layout). Without streaming, the landscape is one, the number of buckets is constant, and the layout does not change. Metal does not build a layout out of the size of an array.

**Change.** Arrays from 1024 elements receive a folding capacity of the degree of two, not less than 8192; only their own descriptors are copied.  `[app-cadence]` line in e2e now writes longest window frame `max_ms`.

**Verification.** Same `neural` with magazine and editing: after the first frame (original 43 PSO, 1,06 s) and scene preparation frame (NPC creation, 279 ms tick) no frame longer than 100 ms; P30 made 195 decisions. The fight in this run was thwarted by animals: a bloody fly between the swordsman and the hero, then a rat on a swordsman.

Final clean build runs on Ryzen, one by one (`scripts/e2e-regression.sh`). Only the first frame (1,03–1,09 s, first assembly line compilation) and frames outside the battle remain long:
- `neural` — 7/7, longest shot in 81 ms;
- `neural-group` — in combat all the shots 34–54 ms, the bandits 151–288 solutions; the third fight twice ended `target_lost` near the knockdown - it is a defect of the pilot and combat, not the frames;
- `neural-soak` — in waves, frames on 34 ms, `fault_fallbacks` and `server_log` pass, `body_watch_timeout` does not; capture 11/13 (pilot failures). Outside the waves – one frame of 25 with immediately after recording `soak-wave` in preparation and on the frame of 348–383 ms in two of the six lines of the traveler.

Summary of both scenarios - in ["Known defects" e2e](e2e.md#known-defects).

###  bindless patch on Vulkan reaches cached sets (2026-11-02)

**Defect.** Patch slot from #614 (`VDescriptorArray::setTexture`) wrote the descriptor only in his own set of arrays. This set does not tie the frame: `VPoolCache::allocBindless` collects its sets with a copy of the array descriptors and stores them while all the binding resources are alive, and `VCommandBuffer` binds these copies. Therefore, on Vulkan, the substitution of Tail↔Full did not reach the frame to the nearest complete reassembly of the buckets and he kept a copy view payloadwho's already gone to retired and was destroyed after fence. Metal  DX12 is written where the shader reads and is not affected. Defect seen in the analysis of jerks (record above).

**Change.** `VPoolCache` remembers which bindings of each cached set are copied from the array. `notifyUpdate` copies the corrected element (`VkCopyDescriptorSet`, one descriptor) into all sets with this array. Recreate the set did not: it is a copy of thousands of descriptors for each patch. No new synchronization is needed. The set with the array of the bank is tied only in the frames of this bank, and `DrawBuckets::commit(fId)` goes after waiting for `fence[fId]` and before the first binding of the array in the frame. This is the same condition that `DescriptorArray::set` already requires from the caller; there are no other `set` calls.

**Verification.** Ryzen/Vulkan, RTX 3080, `gq quick`:
- In `gothic-material-texture-test`, the color probe now reads and through a permanent output SSBO. So he reuses the set cached for each bank before the swap. The previous probe took a new exit, received a new set and did not see a defect. With editing — exit 0, 520 assertions.  `notifyUpdate` — exit 1 on the new `a partial descriptor update must reach descriptor sets cached before it` test, on the first substitution Tail→Full.
- The same test with Khronos validation and GPU-AV — exit 0. In addition to the GPU-AV service warning about the turned off copy check, there are no messages. The Ryzen layer is only in Steam (`~/.local/share/Steam/ubuntu12_64/libVkLayer_khronos_validation.so`, without manifest): the manifest is placed in its folder and connected `VK_ADD_LAYER_PATH`. Messages only come in `ApiFlags::Validation`: this is how Tempest registers its message callback. With one `VK_INSTANCE_LAYERS` layer, the silence is in any case. For the run, the flag was placed in the temporary assembly of the test. Reading already destroyed view in the control assembly deliberately not called: on the shared graphics card it can drop the device.
- E2E `neural`: first run of 6/7, not only `neural_engine_p99` — 8050 μs at the threshold 2000. This is the time of P30 step in the engine, and next to it was someone else’s build on 12 streams. Repeat - 7/7, p99 798 µs. Footage: first - 1,21–1,29 s (compilation of pipelines), stage preparation window - 107–115 ms, battle windows in the first run - 33,9 ms. No new long-term staff. E2E  validation is not run: `-validation` is not transmitted to e2e, and without callback, the layer is not audible.

### Step 1paragraph 6c - graph movement and turns

2026-11-03. **Accepted as a measured approximation by the user's decision from 2026-11-03.** Outside the near ring NPC need a believable executor of the routine; no byte matching with root motion is required. All four final days ended in one binary `2224ffa81a7e322dc240bc5a5f809e64023bacec93f75880369b6bc7b2be4747`. Full and switch=0 closely matched main-control. For active Simplified/auto, the following is declared to be a tolerance from the completed day: a few seconds of the difference in arrival shifts script random and the number script iterations, what changes the Bürgerin495 food, the number of Herold ads/scrolls and the start of the battle at the camp. These are the accepted consequences of the approximation; deaths, final HP and NPC remain stringent. Mixed-tier the influence on native combat, including Full actors in 20–57 m from the hero, is carried over to 6. Binary does not change, new daily runs for the declaration of admission are not necessary.

**Enforcement.** `JIVAT_NPC_SIMPLE_MOVE=1` by default, it includes graph routine movement Simplified. Hero, `NavDemos::fullSimulation` and BodyArena remain Full. Used before `WayPath`/`World::wayTo`; there's no new planner. Unbound FP keeps native planner's direct path: bypassing someone else's waypoint could take NPC from island to shore. For the off-network connected network, the start of Simplified is a straight cut to the nearest waypoint. Full this recovery does not receive. `AiNormal/AiFar/AiFar2`, perception and combat algorithms unchanged. `=0` return former.

| queue commands: 11 types | Enforcement |
|---|---|
| `AI_GoToPoint` (scripted GotoWP/GotoFP), `AI_GoToNextFp`, `AI_GoToNpc`, `AI_GotoItem` | route; NPC/the object remains a living target, as it moves, the remaining suffix changes |
| `AI_SetWalkMode` | speed own movement Sequence with overlay and current reproduction rate: horizontal root translation / duration |
| `AI_TurnToNpc`, `AI_WhirlToNpc`, `AI_TurnAway`, `AI_AlignToWp`, `AI_AlignToFp` | current angle and native `guildVal.turn_speed`, without turn animation; waiting is released when the angle is reached |
| `AI_Teleport` | prior immediate action |

 routine point returns to the same path.  distance thresholds and FP occupancy are former. The inner top is reached with an accuracy of 0,01 cm before the rib switch: the radius of the occupied WP in 165 cm should not cut the author's angle. This fixed the `NW_CITY_MERCHANT_PATH_23 → PATH_18 → TAVERN01_BACKROOM` Tavern: the former chord ran on a 79 cm sideways from the rib through the wall, with no floor in one of the 18 samples; author's edge has 17/17 supported samples. Stairs are used native `setGoToLadder`.

`Npc::nativeCombatMovement` centrally leaves native executor with finished weapons `currentTarget`/combat targetinstructions FightAlgo, attack, melee stun/knockdown and `GT_Flee`/enemy hint. List ZS: `ZS_ATTACK`, `ZS_MM_ATTACK`, `ZS_FLEE`, `ZS_FLEETOWP`, `ZS_MAGICFLEE`, `ZS_MM_FLEE`, `ZS_MM_THREATENENEMY`, `ZS_MM_EATBODY`, `ZS_WATCHFIGHT`. The condition is considered before/after NPC-tick in `npc_native_combat_ticks`. PlayAni, stand-up, draw, UseItemToState, mobsi and dialogue save native layers and clocks; puppet it doesn't replace them walk/idle. The direct approach `AI_UseMob` and ToStand after disconnection also retain the native root motion and support. The latter is determined by Pose itself and after downloading. `npc_native_mobsi_approach_ticks` takes a direct approach.

The body of the graph NPC remains an animated doll and hit sensor: root motion movement, gravity, CharacterVirtual and physical shocks do not move it; he's not pushing physics. Walk/run/idle corresponds to logical motion. Full→Simplified restores progress along the current edge, the reverse transition with one beam restores the earth; the path, goal, action and current angle are retained. `npctier <npc> full|simplified|auto` — non-save override for the test bench.

**Sex and cut-off.** `WayHeights` builds a profile at the first tolerance of the segment: the grid to 25 cm  native step height and slide angle Guild limited. The upper reachable contact is selected in the step range: the ladder above the lower deck remains a support, the roof outside the range does not participate. Ticks interpolate the cache without rays; the grid is tied to the target end, the valid current height of the start is maintained when cold loading. The last segment of the living NPC/object uses the reference plane of the latter anchor.  `.wayheights.profiles` derivative version of 3 is separated from native waypoint cache;  `groundPos`, algorithm and format of game saves.

If the profile does not find the floor or the existing planner does not give a permissible segment, **current action is transmitted to native prior to arrival/cancellation**. The goal, queue and the rest of the way are retained;  tier change does not cancel fallback. The cause is considered as `npc_graph_fallback_ground`/`npc_graph_fallback_segment`, a continuation of the — `npc_graph_fallback_ticks`. The log contains NPC, world ID, segment and cause. Profile error is no exception to the NPC-tic of a regular game. Only appointed `npctier-test`/`npcspeed` actors keep rigorous checks with test bench error; body-watch checks the absence of substitution on the canonical path, and the safe transfer of artificially unsupported segment.

Both active days ended with the same two ground fallback, segment fallback 0, native fallback 1612 NPC-tics Ehnim (world ID 254),  `(29984.543,3189.969,11220.886) → (31496.766,3497.040,10033.396)` cm, no continuous support; NOV609 (world ID 188), `(50288.402,5088.564,20526.342) → (50094.797,5042.756,20484.301)` the profile comes to the other floor. This is handoff, without abort and without a bypass heuristic for Full. Contexts are saved in `game.log` every day.

**Preservation and FP.** Position, path, queue and ZS are retained by the same fields. Retained GotoItem records world-item ID plus one in an existing unused one `i1`; `postValidate` restores the pointer after loading the items. Old Full GotoItem with one snapshot position continues to be the same. Body-watch checks WP/item mid-edge and the next tick within the same tick travel.

When first assigned tier after load **only on Simplified** resolves ambiguous FP queue links /overlay, currentFp, currentFpLock, GoTo and tracks: the nearest FP with the exact same name to the **preserved** position NPC. For old and new files, the rule is the same, there are no new fields / versions of save. After switching to Full, selected pointers continue the same action without lookup. Full when loading and switch=0 retain native `WayMatrix::findPoint` (First coincidence); this is an existing main problem for a separate fix, but it does not change in 6. `npc_graph_fp_load_resolutions` it is a question of each ambiguous reference, including unchanged; the log contains NPC, world ID, FP, the kind of reference and changed.

 SIGABRT in `load_rewind` was caused by `std::runtime_error` from the gender profile MEATBUG#9 after load got eponymous FP in 33,5 m. The final `load_rewind` passed 4/4: 18 allowed links from 7 NPC,  6 links are actually changed in MEATBUG world701 and SCAVENGER world773, fallback 0. All four days start with a fresh world: FP load resolutions 0.

**Control and admission.** Sleet main (`f0addf970`); frozen merge base — `c9a8b9da61f3689138a5e4a56437b700b3a7a8a4`. Two Full-day main gave bystanderly the same samples (55 096 895 bytes) and events (2 181 851 bytes) strict exit0, 5,651 s New control is deterministic; the old 6 is no longer in use. Seed 73106, `npc-day-parity.bench`, native inputs, headless,  `032e902a…` base (a)/(g) is compared to this main, (b)/(c) is compared to branch Full (a).

| Final day | Game / magazine / launch with a queue, with | Result |
|---|---:|---|
| (?) Full | 2038 / 1982,370 / 2179,705 | strict pass, 16/16 check-up; samples/events casually main;  comparer 9,182 s final |
| (b) Simplified | 1663 / 1635,091 / 3715,094 | play exit0;  6 tolerance in pass, 15/15 checks, comparer 9,409 s |
| (in) auto | 1945 / 1916,026 / 2733,783 | play exit0;  6 tolerance in pass, 15/15 checks, comparer 9,845 s |
| (s) Simplified, switch=0 | 2061 / 2005,206 / 2313,220 | strict pass, 16/16 check-up; events  samples equal after removal **only tier**;  comparer 9,865 s final |

Every day: `done`, 1440,003 min, 1053 NPC, 289 samples / 304317 strings, 178759 tics of the world, missing 0. B (a)/(g) all 15491 raw ZS start, including the latest post-sample tick, coincided with main shift 0; 15489 these are included in the standard scheduled window to 1440 min. TA/ZS/HP/inventory and the positions in (a)/(d) are exactly the same. Raw samples (d) longer solely because of the word simplified in tier: 56 921 063 against 55 096 895 byte.

| Admission/measurement |  6 requirement | (b) Simplified | (in) auto |
|---|---:|---:|---:|
| Same TA | ≥99,5% | 100% | 100% |
| Same ZS | ≥99% | 303770/304028 = 99,91514% | 303820/304028 = 99,93159% |
| Stationary-both position p95 | ≤1 m | 0,546195 m | 0,358517 m |
| Moving-either position p95 / max | just a report, no limit | 6,626964 / 47,208142 m | 6,927364 / 47,208142 m |
| Final deaths / HP / missing | identically | 3→3 / 0 difference / 0 | 3→3 / 0 / 0 |
| Simplified crash / abort | 0, day completed | 0, done | 0, done |
| Finite inventory | ≤3 NPC, only proven script random/iterations | 2 NPC | 1 NPC |
| All right raw ZS starts, standard matched | ≥99% | 99,31836%, 15299 pair/ 30808 records | 99,33130%, 15300 / 30806 |
| Scheduled ZS starts, standard matched | ≥99% | 99,33444% | 99,33444% |
| Standard ZS start shift p95 / max | report | 1087,500 / 3465,024 s | 1087,500 / 3465,024 s |
| Mutual-nearest ZS start shift p95 / max | p95 ≤8 game-with | 6,276 / 1968,606 s | 4,350 / 1190,928 s |

Admission is in [`scripts/bench/npc-day-parity.tolerances-6c.json`](../scripts/bench/npc-day-parity.tolerances-6c.json); applies **active Simplified/auto**. The numerical limits of strict [`npc-day-parity.tolerances.json`](../scripts/bench/npc-day-parity.tolerances.json) for (a)/(g) are not weakened  gameplay diff, including inventory and ZS starts, fails to compare. Additionally, `require_journal_identical` requires the exact matching of all non-hero samples, except tier (including queue/head/body), and all raw eventsincluding post-sample tail; (a)/(d) shall be subject to this examination. Tier — a diagnostic column, so the difference in its text in (d) is not a game changer. Fullness of day, same end time and absence of one-way samples are mandatory in both tolerances.

The reasoning of numbers: the former boundaries of TA 99,5%, ZS 99% and stationary p95 1 m retained; measured maximum stationary p95 0,546 m leaves 0,454 m of reserve. For ZS starts, the greedy matcher standard is stored and ≥99% matching is declared record scheduled full-on raw windows: worst 99,318% leave 0,318 percentage point.  raw comparisons do not match 192 Full +18 Simplified records (b) 191 Full +15 auto (iv). These omissions are not hidden by diagnostics matcher.

Standard p95 1087,5 game-c – an artifact of matching repeating ATTACK/EATBODY cycles: after a lost cycle, greedy retains the numbering shift. To estimate the time, an additional mutual-nearest matcher is used for the same NPC and ZS,  60 game minute window and no reuse of pairs. He found a 15106/15107 pair;  p95 6,276/4,350 game-C is limited to **8 with**: +1,724 with (27,5%) over worst measured p95. He's not replacing it standard matched share. With a window only 5 with 92,4565/93,6960% would match, so there is no window replacement for the sake of passing. Real Rare First Fight Starts Moved Minutes, Their max Specified; subject 6not a movement error, hidden percentile.

Inventory  **up to 3 differing NPC**: 2/1 measured, one NPC on top of worst day. The limit does not allow for an arbitrary difference: you need a proven object from script random or an extra script iteration, as in the table below. Current permitted cases are additional `FAKESCROLL` Herold and `ITFO_BACON` Bürgerin495; their original and final hashes restored precisely. An unexplained NPC/object or thing lost/created by graph executor itself always fails to be verified regardless of the limit. New proven script cause requires explicit addition of evidence, stock does not automatically allow. The moving positions are published separately without bound; stationary/moving  body state is divided by both samples, dead is not in the position percentile.

**Distinction analysis.** () ZS differs in 98 NPC: 94, including Lester, and Monster 4; () 65: 61 Man and 4 Monster.  callback shifts in 36/30 people consistent with measured shift of current/previous arrival;  57/30 native body/routine callback causes no further evidence.  Lester and four monsters have no known cause of native 's first battle discrepancy. `FightAlgo` use isolated `rand(...,&npc)`;  shared `std::rand()` dialogue gesture/sword block does not prove their fault.

Lester (`PC_PSIONIC#0`): Full starts ATTACK on 188,1779 min auto on 208,0267 (+1190,928 game-c) Simplified on 220,9880 (+1968,606 s). Initial arrival to FP: auto is exactly the same, Simplified −0,492 s On the total sample 190,0063 min Full already `ZS_ATTACK`, `(277,966;8,157;−121,142)` m; Simplified  `ZS_SIT_CAMPFIRE`, `(279,238;7,275;−139,968)` m; auto sits in a `(278,847;7,243;−139,624)` m. Auto-castsmanship Full; distance at the first divergence Lester 46,31/57,01 m rats 20–22 m, wolf 25,6 m, bloodfly 41–46 m. This remains an investigation into mixed-tier 's impact on native fight in 6; the native combatant 6 does not change.

In both active modes Wolf7 has ATTACK 5000→4934 and EATBODY 4999→4933; Rat1 — 74→48  Rat0 — 57→63 each. PAL228: GUARD 90→84, first `SHIP_DECK_03` arrival +16,920 c and next state +16,902 c - measured cycle slowdown. Elena receiver ARMSCROSSED; Talamon —  GUARD_PASSAGE on the most recent 1440,003 min. B (b) is also added one by one SMALLTALK at rangerbandit and GUARD_PASSAGE at PAL204/PAL205one lost SMALLTALK at Alvares. The full counts, callback/arrival pairs and the first positions of each affected person are shown in the indices below and NAS JSON.

| Inventory NPC | Full / Simplified / auto, summative quantity | Proven subject matter and cause |
|---|---|---|
| `VLK_406_HEROLD#0` | 21 / 23 / 22 | +2/+1 `FAKESCROLL`; full DAT cards accurately reproduce all three FNV hashes. `B_ANNOUNCE_HEROLD` creates a scroll on every call; loop allow for announcements false `HERO.AIVAR[AIV_INVINCIBLE]`. First inventory diff 205,0058 min. Lester enters TALK on 190,7637/223,5417/210,5320 min; TALK writer invincibility SELF/OTHER. This is consistent with the extra announcements, but OTHER=hero in this chain, the journal is not directly recorded. Own first FP coming Herold +3,378 c does not explain the delay in the dialogue in tens of minutes |
| `VLK_495_BUERGERIN#0` | 11 / 12 / 11 | +1 `ITFO_BACON` only in (b) is it restored exactly initial/shared-cheese/extra-bacon FNV. First diff 365,0054 min TA `ZS_STAND_EATING`. Two smalltalk FP arrivals +43,500/+61,872 with  106 instead of 108 lines 14:00. Every `B_SAY_SMALLTALK` makes two Hlp_Random; stream NPC shift minimum 4 draw.  eating init selects food and creates missing food bacon. It is a change in the selection/number of iterations, not a consumption of food |

**Transitions and speeds in the final binary.** `npc-tier-transitions`: 80/80 switching over 20 Full→Simplified and back to mid-edge and mid-turn; 20/20 parishes, 20/20 turns, path/goal saved, fallback 0. Max jump 0,0455043 m, max height correction 0,00404541 m; limit "Tick travel +0,3 m height" is maintained. Game 619 s, gq 619,721 s, run with 881,381 queue with.

| Body / mode | Sequence, m/s | Full ribbed, m/s | Simplified, m/s |
|---|---:|---:|---:|
| Man walk | 0,84433 | 0,84542 | 0,84439 |
| Man run | 3,45025 | 3,46415 | 3,45021 |
| Man sneak | 0,75833 | 0,77198 | 0,75832 |
| orc walk | 1,68631 | 1,64510 | 1,68642 |
| orc run | 4,42087 | 4,42994 | 4,42074 |
| orc sneak | 0,61849 | 0,62664 | 0,61839 |
| Wolf walk | 0,93092 | 0,93716 | 0,93084 |
| Wolf run | 5,01027 | 4,84958 | 5,01028 |
| Wolf sneak (native fallback run) | 5,01027 | 4,97342 | 5,01028 |

18/18 passways.  `NW_FARM1_OUT_01 → NW_FARM1_OUT_02`: 21,7287 m horizontally, 0,79955 m difference, measurement between 20% and 80% rib. Full real phases include root motion; the graph uses its own average Sequence.

**Height for the completed day.** Checking beams are launched only on periodic journal samples;  graph movement does not make ground rays every tick.

| Measurement | Simplified | Auto |
|---|---:|---:|
| Samples / hits / misses | 90413 / 90413 / 0 | 65872 / 65872 / 0 |
| p95 / max | 0,006 / 0,705 m | 0,007 / 0,705 m |
| >0,15 m | 9, everything t0 | 7, everything t0 |
| Active WP: samples, p95/max | 1703; 0 / 0,038 m | 1260; 0 / 0,038 m |
| Active FP: samples, p95/max | 854; 0,001 / 0,008 m | 702; 0,001 / 0,008 m |

All large end outliers – the beam hits the furniture/bed above separately the correct gender in the original t0: Ulthar `NW_MONASTERY_THRONE_03` 0,705 m Pyrokar `THRONE_01` 0,673 m;  BAU974 `NW_TAVERNE_IN_07` / Boltan `NW_CITY_HABOUR_KASERN_PRISON_SIT` 0,501 m. This is not an error in the height of the reference profile. NPC/item live-terminal height samples both days 0; their movement is covered with body-watch, the daily height percentile of these species is not measured.

Analysis of the previous 4375 problem points showed **0** differences native WP cache with the new native waypoint ray. All old 1628 misses were under geometry above the beginning of the beam `position+1 м`: 1539 higher walkable floor with 50°, 89 - only steeper surfaces (67 WARAN10/11, 11 MEATBUG18, 7 skeleton, 2 zombie, 2 WARAN1/7). Therefore, the motion support was corrected, not the WP cache / verification criterion.

| The old worst place | Classification |
|---|---|
| `NW_CITYFOREST2_01`, 34,868 m | the body under the upper ground, ray hit the lower ground STONE |
| `NW_CITY_WAY_TO_SHIP_FISCHER_06`, 24,765 m | wrong onshore anchor/bypass for direct native FP path |
| `NW_FARM1_MILL_03`, 13,651 m | the body at 1,015 m under the upper ground, the beginning of ray below it, then the lower STONE |
| `NW_XARDAS_TOWER_VALLEY_09`, 8,763 m | position between the steep upper STONE and the lower walkable EARTH |
| `SHIP_DECK_16`, 8,527 m |  ray beginning under deck, hitting bottom WOOD; linear height/selection of lower deck under the ladder |

Additional diagnosed cases: Rupert stood on the side of 82,4° furniture - only such a non-valid initial contact is corrected on the confirmed associated floor; Hilda  native mobsi query-opor; on `SHIP_DECK_23 → 18`, the upper contact in the same step band passes the ladder (46,13° at 50°, max sample step 0,26005 m). Waypoint, the action outside the walkable surface does not justify the unsupported continuation: the action now returns native.

**Cost and audit.** One batch pass per mode, not quiet; same-sex Ryzen/bench. Cost  native combat/body is used inside the Simplified tier. Behavior is assumed to be in approximation tolerance, so the difference in the number of script/combat iterations is also included in the measured savings.

| Mode | Full / Simplified, μ/NPC tick | Full / Simplified, ms/tick of the world | Total NPC cost, MS/Tick of the World |
|---|---:|---:|---:|
| Full (?) | 2,533002 / — | 2,667251 / — | 2,667251 |
| Simplified (b) | 61,987 (hero) / 2,027388 | 0,061987 / 2,132812 | 2,194799 |
| Auto (in) | 3,099767 / 2,217193 | 0,857499 / 1,721355 | 2,578854 |
| Switch=0 (s) | 72,335 (hero) / 2,571618 (native) | 0,072335 / 2,705342 | 2,777677 |

Simplified NPC-tick is cheaper than Full (a) on 19,96% in (b), on 12,47% in auto. Total cost of NPC on world tick is lower by 17,71%/3,31%.  auto Full and Simplified are different populations, not a comparison of one actor. Native-combat condition ticks: 113666976/85215546 (b), native-mobsi-approach 7853/6225.

| Audit | Full (a) = off (g) | Simplified (b) | Auto (in) |
|---|---:|---:|---:|
| All right shadow ticks | 188233227 | 188233227 | 188233227 |
| Informative body samples | 169225397 | 169038676 | 169081845 |
| Interactive override samples | 17799762 | 17868631 | 17872076 |
| External override samples | 1037418 | 1033359 | 1034963 |
| Graph/Simplified body samples | 0 | 55737953 | 40581499 |
| Body mismatch: everything / Simplified | 2189 / 0 | 39 / 25 | 115 / 17 |
| All right kinds: empty→S_WALK / left-turn / right-turn | 22 / 140 / 2027 | 25 / 8 / 6 | 22 / 59 / 34 |
| Item/mobsi / T_WALKL_2_WALK kinds | 0 / 0 | 0 / 0 | 0 / 0 |
| Weapon / event mismatch | 0 / 0 | 0 / 0 | 0 / 0 |

Override samples, the same is true for the construction, highlighted from the informative; body-input/reanchor ticks are also not declared to be layer comparisons. For 25/17 Simplified mismatches, a separate per-kind counter is not written existing `npc-day.json` and `game.log` do not allow to reliably divide them into types. The general table contains only empty→S_WALK and turn→S_WALK, item/mobsi and T_WALKL_2_WALK are equal to zero; attributing the entire Simplified subsumm to one species is not possible. Exact attribution of these 25/17 and reconciliation native body transitions remain 6e. on the decision of acceptance 6in; A new instrumental game for this is not being launched. `npcInvalid`/`npcRemoved` they turn off the collection and clean up inputs; time leap/revival rearrange logical body.

**Checks.**  body-watch stand-up 's initial rejection was a native stunner from remaining opponent; canonical fixture isolated, PlayAni/stand-up/draw tested in both tier. The old 1/124951 body mismatch is the background Full BAU955, 37594 ms `T_WALKL_2_WALK`/`T_WALKTURNR` → `S_WALK`/`T_WALKTURNR`, 65536→98304, former unknown-next look 6b. This is an explanation of shadow audit, not a change native action. Temporary diagnostics removed.

LLDB  exit139: `Gothic::~ → GameSession::~ → Npc::~ → finishMeleeShadowSwing → noteMeleeShadowMarks` was already zeroed out singleton. Pending/active sessions now destroyed earlier singleton;  failed expect ended with exit1 without segfault per 27,79.

| Checking on the final code | Result/time |
|---|---|
| Mac Gothic2Notr + body-watch build | exit0; final replay in engine-targets: No work; the individual time of the original compilation was not measured |
| Mac body-watch | 45  5341 test, exit0, 44,04 s |
| Mac old-fashioned save | 45 / 5336, exit0, 37,12 s |
| New unsupported-ground fixture, preparation |  exit1 per 47,00 s: native stop-transition still owned the body; after the explicit clean idle, both lines above were passed |
| Ryzen worldbase / mesh / body-watch | exit0; 473502 triangles / 403 chunks; mesh 8860 assertions; body 45 / 5341, missing-net child 1 / 15; wrapper 2956,15 with waiting gq and final Mac build |
| `python3 scripts/check.py run` | 234 passed +101 subtests, exit0, 178,724 s; server 104 / 3,30 s, scripts 130 +101 / 172,30 s |
| `SCENARIO=check_walk scripts/ryzen.sh e2e` | 3/3, exit0; 215 with the game / 237,335 with gq / 345,447 with preparation |
| `SCENARIO=load_rewind scripts/ryzen.sh e2e` | 4/4, exit0; 130 / 153,032 / 261,560 s; FP 18 reference / 7 NPC, changed 6 / 2 NPC, fallback0 |
| Complete OFF/GIVEN, `scripts/e2e-regression.sh` | one full launch, **119/125 done**, exit1, **7500,292 with** with queue and separate checks; six rejections are broken down below |

Full regression performed once on the same `2224ffa81a7e…` binary (confirmed in all 125 launches), without new days and engine edits.  `model_off` and `givens_used` were tested by 125/125 each. Raw **119/125** results are not replaced by results of individual test runs. Normal e2e without SCENARIO launcher m0 it does not replace the full OFF/GIVEN. The successful ones included `rescue` 6/6 (68,36 s) `rescue_self` (68,19 s) and `neural-still` (268,01 s).

| Refusal to complete regression | Raw result / launch time | Monitoring and classification |
|---|---|---|
| `crimes` | 15/16, 136,87 with | One repeat unchanged: 28/28, exit0; 118 with the game / 257,133 with preparation. Unstable Startup, Not a 6 Defect |
| `trace` | 4/6, 91,68 s | One repeat unchanged: 17/17, exit0; 63 / 501,365 s Unstable Startup, Not a 6 Defect |
| `companion` | 11/12, 180,36 s; pace 1,6 <2,5 m/s | Branch repeat: same 11/12, 159 / 213,616 s Clean frozen main `c9a8b9da`same 11/12, distance 17→5 m for 7,5 s =1,6 m/s 163 / 243,270 s Existing defect main |
| `fight_reactions_wolf` | `intercepts_before_bite` failed, 71,91 s; HP  1000→995, wolf 46 | [ native combat balance defect known](e2e.md#known-defects): the first bite before the first bite, not graph movement; the previous decision not to change the fight in this job |
| `neural-soak` | 9/10, 369,17 c (348 of gameplay); capture 12/13 =92,3077% <95% | Same [type-of-failure P30 acquisition](e2e.md#known-defects): 1,006 window with, 7 `target_not_allowed` → `acquire_exhausted`. Fault fallback, timeout, release and server errors — 0; there is no separate soak repeat |
| `neural-talk` | 1/2, 89,03 s; lease 1,  0 for 25 with | Actor Full, 2,5 m from hero. Pure main `c9a8b9da`: 19/19, exit0, 122 with game / 143,624 with preparation. One repeat of the branch unchanged: 19/19, exit0, 110 / 131,978 s; first lease 1 and solutions 6. Unstable launch, unplayed defect main |

Failures that are reproduced on pure main or that have passed on a single repeat unchanged are not considered a failed 6 attempt by the rule of the problem. Three unstable launches (`crimes`, `trace`, `neural-talk`) were repeated without changes; there are three existing defects in main/known species (`companion`, `fight_reactions_wolf`, `neural-soak`). The fight and P30 were not fixed here; their refusals are given with numbers. The full script remains **exit1, 119/125**, not declared green backdate. All 125 launches have passed model/data guards, Simplified abort/crash — 0. When the decision is made on the approximation and exceptions for previous / unstable inspections **6ready for rev**; the engine code has not changed since the final day.

**Open paragraphs of the following PR.** 6e: mixed-tier impact on native Lester, Wolf7, Rat0/Rat1 and bloodfly, including shifting the first combat starts of the remaining Full actors; the chain of influence requires a separate analysis. 6 25/17 Simplified body mismatches attribution by species and further performance of item/mobsi/dialogue without the body's native. Separate fix: native `WayMatrix::findPoint` selects first match for Full after load; 6c intentionally changing only Simplified and retain the selected FP transitional Full. These limits do not change the approved tolerance 6c and do not require new days on the current binary.

Results - Textual paths:

- Main noise floor: `/mnt/shared/gothic-ai/sw-npc-move/runs/main-current-full-1/`, `/mnt/shared/gothic-ai/sw-npc-move/runs/main-current-full-2/`, `/mnt/shared/gothic-ai/sw-npc-move/checks-main-noise/`.
- Final days: `/mnt/shared/gothic-ai/sw-npc-move/runs/branch-complete-full-2/`, `/mnt/shared/gothic-ai/sw-npc-move/runs/branch-complete-simplified-2/`, `/mnt/shared/gothic-ai/sw-npc-move/runs/branch-complete-auto-2/`, `/mnt/shared/gothic-ai/sw-npc-move/runs/branch-complete-off-2/`.
- Final acceptance by tolerances: `/mnt/shared/gothic-ai/sw-npc-move/acceptance-6c-final/` (all four comparisons, no new gaming days).
- Initial comparisons: `/mnt/shared/gothic-ai/sw-npc-move/checks-complete-a-2/`, `/mnt/shared/gothic-ai/sw-npc-move/checks-complete-b-2/`, `/mnt/shared/gothic-ai/sw-npc-move/checks-complete-c-2/`, `/mnt/shared/gothic-ai/sw-npc-move/checks-complete-d-2/`.
- Diagnostic comparison: `/mnt/shared/gothic-ai/sw-npc-move/diagnostics-complete-b-2/`, `/mnt/shared/gothic-ai/sw-npc-move/diagnostics-complete-c-2/`.
- Each person affected, first sample/event, ZS/TA/XYZ, callback/arrival pair and distance to the hero: `/mnt/shared/gothic-ai/sw-npc-move/classifications-complete-b-2/classified.json`, `/mnt/shared/gothic-ai/sw-npc-move/classifications-complete-c-3/classified.json`.
- Transitions/speeds: `/mnt/shared/gothic-ai/sw-npc-move/runs/transitions-complete-2/`.
- E2E and replay save: `/mnt/shared/gothic-ai/sw-npc-move/e2e-complete-2224ffa81a7e/`.
- Complete OFF/GIVEN: `/mnt/shared/gothic-ai/sw-npc-move/regression-complete-2/`; repeat `/mnt/shared/gothic-ai/sw-npc-move/crimes-repeat-accepted-1/`, `/mnt/shared/gothic-ai/sw-npc-move/trace-repeat-accepted-1/`, `/mnt/shared/gothic-ai/sw-npc-move/companion-repeat-accepted-1/`, `/mnt/shared/gothic-ai/sw-npc-move/neural-talk-repeat-accepted-1/`; controls main `/mnt/shared/gothic-ai/sw-npc-move/companion-main-c9-accepted-1/`, `/mnt/shared/gothic-ai/sw-npc-move/neural-talk-main-c9-accepted-1/`. Full regression moved with content verification: 1544 file, 1130163881 byte.
- Finals Mac/Python/Linux logs: `/mnt/shared/gothic-ai/sw-npc-move/checks-final/` (8 files 1455940 bytes, including a new `accepted-check.log`).
- Initial geometric diagnostics: `/mnt/shared/gothic-ai/sw-npc-move/runs/height-probe-3/`, `/mnt/shared/gothic-ai/sw-npc-move/runs/height-tavern-edge-geometry-1/`.

<details>
<summary>First-time index ZS-Samples of each person 94 Simplified and 61 auto</summary>

All coordinates in meters; time is the actual total 5-minute sample in game-minutes from the beginning of the day. Δarrival refers to the occurrence-paired preceding the arrival before the first modified callback, and does not necessarily refer to this sample. R — first callback is consistent with current/preceding route arrival (measured phase coupling); U — native body/routine callback, root cause not established; K — native combat, root cause not established. The first full events between sample times and their own XYZ timestamps eat NAS JSON; the table does not interpolate the positions between them.

| Mode | NPC | Min Min | ZS Full → regime | XYZ Full → regimen | Δarrival, game-c | Type |
|---|---|---:|---|---|---:|---|
| b | `BAU_902_GUNNAR#0` | 1440.0030 | `-` → `ZS_SIT_CHAIR` | (717.36, 31.59, -128.56) → (717.36, 31.59, -128.56) | +0.000 | U |
| b | `BAU_905_BAUER#0` | 1380.0054 | `-` → `ZS_SIT_CHAIR` | (717.47, 31.59, -130.90) → (717.47, 31.59, -130.90) | -1316.604 | U |
| b | `BAU_911_ELENA#0` | 1415.0067 | `ZS_SIT_THRONE` → `ZS_STAND_ARMSCROSSED` | (747.75, 38.34, -98.26) → (757.39, 35.14, -105.40) | -0.972 | U |
| b | `BAU_913_THEKLA#0` | 180.0013 | `ZS_COOK_STOVE` → `-` | (716.65, 31.53, -86.26) → (716.65, 31.53, -86.26) | -2.898 | U |
| b | `BAU_915_BAEUERIN#0` | 1320.0075 | `ZS_SLEEP` → `-` | (725.46, 31.59, -131.07) → (725.48, 31.59, -131.07) | -2772.894 | U |
| b | `BAU_933_REGA#0` | 845.0037 | `-` → `ZS_SIT_CAMPFIRE` | (590.83, 20.77, -61.60) → (594.43, 20.73, -59.59) | -172.074 | U |
| b | `BAU_938_BAUER#0` | 845.0037 | `-` → `ZS_SIT_CAMPFIRE` | (591.35, 20.61, -54.53) → (594.56, 20.73, -59.65) | -2747.268 | U |
| b | `BAU_943_BAUER#0` | 1260.0017 | `-` → `ZS_SIT_CAMPFIRE` | (320.56, 34.41, 100.41) → (321.47, 34.55, 98.21) | +41.082 | U |
| b | `BAU_944_EHNIM#0` | 360.0029 | `-` → `ZS_SIT_CAMPFIRE` | (297.45, 32.44, 101.21) → (296.92, 32.35, 100.99) | +0.480 | R |
| b | `BAU_950_LOBART#0` | 910.0038 | `ZS_SLEEP` → `ZS_GOTOBED` | (139.38, 15.98, -138.22) → (139.61, 15.98, -137.81) | +0.474 | R |
| b | `BAU_955_BAUER#0` | 430.0055 | `ZS_PICK_FP` → `-` | (113.75, 13.67, -118.86) → (112.98, 13.53, -119.17) | -154.176 | U |
| b | `BAU_967_BAUER#0` | 1440.0030 | `-` → `ZS_SIT_CAMPFIRE` | (502.14, 31.53, -163.66) → (505.98, 31.40, -162.71) | +3158.100 | U |
| b | `BAU_969_BAUER#0` | 1440.0030 | `ZS_SIT_CAMPFIRE` → `-` | (487.71, 30.65, -163.24) → (487.53, 30.64, -163.07) | +680.052 | U |
| b | `BDT_10301_ADDON_RANGERBANDIT_M#0` | 1440.0030 | `-` → `ZS_STAND_ARMSCROSSED` | (309.12, 41.20, -7.01) → (306.89, 41.23, -4.38) | -0.492 | R |
| b | `KDF_507_TALAMON#0` | 900.0070 | `-` → `ZS_GUARD_PASSAGE` | (479.98, 42.43, 210.11) → (480.16, 42.43, 210.31) | +0.972 | R |
| b | `KDF_511_DARON#0` | 1415.0067 | `ZS_SLEEP` → `-` | (91.28, 2.70, 33.53) → (91.26, 2.70, 33.53) | -0.972 | U |
| b | `MIL_305_TORWACHE#0` | 840.0012 | `-` → `ZS_GUARD_PASSAGE` | (92.91, 5.90, -48.59) → (93.17, 5.90, -48.52) | -0.972 | R |
| b | `MIL_307_TUERWACHE#0` | 1110.0071 | `ZS_STAND_ARMSCROSSED` → `-` | (119.33, 9.00, -16.72) → (119.06, 9.00, -16.88) | +21.750 | U |
| b | `MIL_312_WULFGAR#0` | 1260.0017 | `-` → `ZS_SIT_THRONE` | (27.98, 7.50, 78.41) → (27.98, 7.50, 78.41) | +3.852 | R |
| b | `MIL_314_MORTIS#0` | 40.0038 | `-` → `ZS_SMITH_ANVIL` | (66.44, 7.50, 66.40) → (66.44, 7.50, 66.40) | +0.960 | R |
| b | `MIL_317_RUGA#0` | 1380.0054 | `ZS_SIT_CHAIR` → `-` | (66.53, 7.50, 90.02) → (66.55, 7.50, 90.05) | +0.480 | R |
| b | `MIL_318_MILIZ#0` | 785.0058 | `-` → `ZS_STAND_GUARDING` | (34.66, 7.50, 69.88) → (34.67, 7.50, 69.84) | -0.492 | U |
| b | `MIL_319_PABLO#0` | 1260.0017 | `-` → `ZS_STAND_GUARDING` | (95.70, 2.70, -16.45) → (95.74, 2.70, -16.45) | -0.480 | U |
| b | `MIL_322_MILIZ#0` | 180.0013 | `ZS_STAND_GUARDING` → `-` | (66.01, 1.34, 10.42) → (65.99, 1.34, 10.40) | -0.972 | U |
| b | `MIL_323_MILIZ#0` | 60.0058 | `-` → `ZS_STAND_GUARDING` | (66.02, 1.34, 10.46) → (66.05, 1.34, 10.42) | +0.480 | U |
| b | `MIL_324_PECK#0` | 1440.0030 | `ZS_SMALLTALK` → `-` | (23.45, 1.02, -33.03) → (23.48, 1.02, -33.06) | -0.954 | R |
| b | `MIL_326_MILIZ#0` | 360.0029 | `-` → `ZS_STAND_GUARDING` | (119.14, 9.00, -16.86) → (119.06, 9.00, -16.91) | -83.622 | U |
| b | `MIL_328_MILIZ#0` | 1440.0030 | `-` → `ZS_STAND_GUARDING` | (24.02, 1.10, 32.87) → (24.04, 1.10, 32.92) | -0.954 | R |
| b | `NOV_601_IGARAZ#0` | 1440.0030 | `-` → `ZS_SLEEP` | (481.46, 49.93, 215.09) → (481.46, 49.93, 215.09) | -0.972 | R |
| b | `NOV_603_AGON#0` | 1440.0030 | `ZS_SLEEP` → `-` | (488.89, 49.93, 175.65) → (488.88, 49.93, 175.63) | -0.960 | R |
| b | `NOV_604_DYRIAN#0` | 930.0058 | `ZS_STAND_WP` → `-` | (488.26, 48.93, 191.46) → (489.11, 48.93, 191.66) | -0.492 | R |
| b | `NOV_607_NOVIZE#0` | 860.0030 | `ZS_SLEEP` → `ZS_GOTOBED` | (488.46, 49.93, 168.66) → (488.25, 49.93, 170.62) | +20.778 | U |
| b | `NOV_611_NOVIZE#0` | 910.0038 | `ZS_SLEEP` → `ZS_GOTOBED` | (477.79, 49.93, 220.11) → (477.77, 49.93, 217.77) | -2.898 | R |
| b | `NOV_612_BABO#0` | 1440.0030 | `-` → `ZS_SLEEP` | (499.63, 49.93, 175.02) → (499.63, 49.93, 175.02) | -0.960 | R |
| b | `PAL_204_TORWACHE#0` | 1440.0030 | `-` → `ZS_GUARD_PASSAGE` | (141.86, 11.00, -10.37) → (142.10, 11.00, -10.23) | -0.972 | U |
| b | `PAL_205_TORWACHE#0` | 1440.0030 | `-` → `ZS_GUARD_PASSAGE` | (143.69, 11.00, -12.45) → (143.94, 11.00, -12.31) | -0.972 | U |
| b | `PAL_208_PALADIN#0` | 900.0070 | `ZS_SMALLTALK` → `-` | (145.77, 9.00, -40.35) → (145.82, 9.00, -40.23) | -37.224 | U |
| b | `PAL_212_SCHIFFSWACHE#0` | 900.0070 | `ZS_GUARD_PASSAGE` → `-` | (-88.16, 0.64, -147.59) → (-88.02, 0.60, -147.67) | +0.474 | R |
| b | `PAL_214_RITTER#0` | 900.0070 | `-` → `ZS_READ_BOOKSTAND` | (148.17, 9.00, -35.51) → (148.17, 9.00, -35.51) | +17.400 | U |
| b | `PAL_216_CEDRIC#0` | 665.0022 | `ZS_PRACTICE_SWORD` → `-` | (129.41, 10.16, -5.68) → (129.12, 10.10, -5.84) | -1236.366 | U |
| b | `PAL_225_SCHIFFSWACHE#0` | 900.0070 | `-` → `ZS_STAND_GUARDING` | (-102.49, -1.13, -147.89) → (-102.48, -1.13, -147.96) | -0.480 | U |
| b | `PAL_226_SCHIFFSWACHE#0` | 340.0008 | `-` → `ZS_STAND_GUARDING` | (-98.83, 0.47, -107.82) → (-98.81, 0.47, -108.09) | +14.022 | U |
| b | `PAL_227_SCHIFFSWACHE#0` | 80.0079 | `-` → `ZS_STAND_GUARDING` | (-100.26, 10.14, -190.77) → (-103.79, 8.63, -180.03) | — | R |
| b | `PAL_228_SCHIFFSWACHE#0` | 35.0013 | `-` → `ZS_STAND_GUARDING` | (-96.94, 1.99, -193.50) → (-98.25, 1.98, -193.30) | — | R |
| b | `PAL_238_RITTER#0` | 900.0070 | `-` → `ZS_SMALLTALK` | (-13.96, -1.68, -48.84) → (-13.96, -1.69, -48.92) | -10.626 | U |
| b | `PAL_240_RITTER#0` | 240.0071 | `ZS_STAND_GUARDING` → `-` | (-72.60, -2.27, -219.87) → (-72.49, -2.27, -219.69) | -1.446 | R |
| b | `PAL_241_RITTER#0` | 420.0005 | `-` → `ZS_STAND_GUARDING` | (-72.60, -2.27, -219.88) → (-72.49, -2.27, -219.69) | +42.048 | U |
| b | `PAL_298_RITTER#0` | 840.0012 | `-` → `ZS_GUARD_PASSAGE` | (367.31, 31.62, -263.10) → (367.46, 31.59, -263.29) | +2.904 | U |
| b | `PC_PSIONIC#0` | 190.0063 | `ZS_ATTACK` → `ZS_SIT_CAMPFIRE` | (277.97, 8.16, -121.14) → (279.24, 7.28, -139.97) | -0.492 | K |
| b | `PIR_1301_ADDON_SKIP_NW#0` | 720.0055 | `ZS_SIT_CAMPFIRE` → `-` | (-31.86, -4.12, 116.51) → (-32.03, -4.15, 117.03) | -0.972 | R |
| b | `SLD_803_CIPHER#0` | 935.0004 | `ZS_GOTOBED` → `ZS_SMALLTALK` | (732.28, 31.83, -110.34) → (732.30, 31.83, -110.35) | -1.452 | U |
| b | `SLD_809_BENNET#0` | 40.0038 | `ZS_SMITH_ANVIL` → `-` | (729.64, 31.53, -104.67) → (729.65, 31.53, -104.68) | +3.870 | R |
| b | `SLD_815_SOELDNER#0` | 1440.0030 | `ZS_SIT_CAMPFIRE` → `-` | (683.21, 23.95, -122.23) → (682.85, 23.99, -121.81) | -1.446 | U |
| b | `SLD_816_FESTER#0` | 425.0030 | `ZS_PRACTICE_SWORD` → `-` | (672.98, 24.84, -117.16) → (673.35, 24.85, -118.06) | -0.972 | R |
| b | `SLD_817_SOELDNER#0` | 1440.0030 | `-` → `ZS_STAND_GUARDING` | (683.55, 24.37, -113.34) → (683.50, 24.36, -113.31) | -0.954 | R |
| b | `SLD_818_SOELDNER#0` | 1430.0062 | `ZS_SIT_CHAIR` → `-` | (721.68, 31.55, -93.07) → (721.68, 31.55, -93.07) | +93.768 | U |
| b | `SLD_819_SOELDNER#0` | 970.0017 | `ZS_SLEEP` → `ZS_GOTOBED` | (748.96, 35.14, -132.68) → (750.10, 35.14, -127.95) | -0.972 | R |
| b | `SLD_823_KHALED#0` | 1435.0005 | `ZS_SLEEP` → `-` | (761.12, 38.34, -131.83) → (761.12, 38.34, -131.83) | +0.480 | R |
| b | `VLK_4003_BUERGERIN#0` | 850.0062 | `ZS_SLEEP` → `ZS_GOTOBED` | (100.68, 13.00, -27.98) → (103.29, 13.04, -28.23) | -3.378 | U |
| b | `VLK_4004_ARBEITER#0` | 780.0033 | `-` → `ZS_STAND_SWEEPING` | (113.39, 9.00, 22.57) → (113.29, 9.00, 22.46) | +0.474 | U |
| b | `VLK_4005_ARBEITER#0` | 965.0072 | `ZS_SIT_BENCH` → `-` | (105.97, 9.01, -56.63) → (105.97, 9.01, -56.63) | +1.452 | U |
| b | `VLK_405_FERNANDO#0` | 180.0013 | `ZS_SMALLTALK` → `ZS_STAND_WP` | (114.37, 9.00, -29.42) → (114.38, 9.00, -29.43) | +0.480 | U |
| b | `VLK_410_BALTRAM#0` | 1265.0042 | `ZS_SLEEP` → `-` | (76.68, 5.72, 38.33) → (76.68, 5.72, 38.33) | -0.972 | R |
| b | `VLK_411_GAERTNER#0` | 510.0054 | `-` → `ZS_RAKE_FP` | (160.21, 10.48, -11.06) → (160.20, 10.45, -11.23) | -0.972 | R |
| b | `VLK_412_HARAD#0` | 40.0038 | `ZS_SMITH_ANVIL` → `-` | (58.15, 2.70, -14.18) → (58.15, 2.70, -14.18) | +0.474 | R |
| b | `VLK_415_MELDOR#0` | 965.0072 | `ZS_SLEEP` → `ZS_GOTOBED` | (31.95, -1.85, -1.27) → (31.18, -1.85, -4.17) | +0.480 | U |
| b | `VLK_418_GRITTA#0` | 600.0020 | `ZS_STAND_SWEEPING` → `-` | (76.74, 2.70, -20.57) → (76.54, 2.70, -20.46) | +0.000 | U |
| b | `VLK_419_BUERGER#0` | 270.0062 | `-` → `ZS_STAND_DRINKING` | (126.29, 9.00, -37.27) → (126.17, 9.00, -37.20) | -12.078 | U |
| b | `VLK_4201_WIRT#0` | 785.0058 | `-` → `ZS_PEE` | (57.22, 3.17, 20.37) → (57.21, 3.17, 20.37) | +0.000 | U |
| b | `VLK_420_CORAGON#0` | 1440.0030 | `-` → `ZS_STAND_ARMSCROSSED` | (78.62, 1.28, 13.86) → (78.61, 1.28, 13.77) | -0.474 | U |
| b | `VLK_421_VALENTINO#0` | 1245.0022 | `ZS_SLEEP` → `ZS_GOTOBED` | (125.18, 13.05, -41.94) → (126.30, 13.05, -42.42) | +80.226 | U |
| b | `VLK_422_SALANDRIL#0` | 1440.0030 | `-` → `ZS_SLEEP` | (122.49, 9.02, 37.71) → (122.49, 9.02, 37.71) | +8.700 | U |
| b | `VLK_427_BUERGERIN#0` | 930.0058 | `-` → `ZS_SIT_CHAIR` | (83.67, 2.70, -32.44) → (83.68, 2.70, -32.40) | +5.304 | U |
| b | `VLK_432_MOE#0` | 1440.0030 | `ZS_STAND_GUARDING` → `-` | (11.86, -1.91, -13.38) → (11.86, -1.91, -13.38) | -0.960 | R |
| b | `VLK_435_NADJA#0` | 540.0042 | `-` → `ZS_STAND_DRINKING` | (11.68, -1.83, -29.51) → (11.37, -1.83, -29.19) | -0.972 | U |
| b | `VLK_441_GARVELL#0` | 1250.0047 | `ZS_STAND_DRINKING` → `-` | (18.53, -1.86, -8.94) → (18.55, -1.86, -9.22) | +0.480 | U |
| b | `VLK_444_JACK#0` | 1245.0022 | `-` → `ZS_SIT_THRONE` | (6.30, -1.75, -34.38) → (6.29, -1.75, -34.40) | -13.524 | U |
| b | `VLK_448_JOE#0` | 1440.0030 | `ZS_SIT_CAMPFIRE` → `-` | (77.88, 2.70, -7.68) → (78.13, 2.70, -8.14) | -0.492 | U |
| b | `VLK_453_BUERGER#0` | 70.0029 | `ZS_SMITH_SHARP` → `-` | (39.24, -1.17, -62.05) → (39.24, -1.17, -62.05) | +13.050 | U |
| b | `VLK_455_BUERGER#0` | 740.0075 | `-` → `ZS_STAND_ARMSCROSSED` | (87.56, 1.28, -2.47) → (88.28, 1.28, -2.90) | — | U |
| b | `VLK_457_BRIAN#0` | 1385.0079 | `-` → `ZS_SLEEP` | (59.49, 2.75, 0.26) → (59.49, 2.75, 0.26) | +15.954 | U |
| b | `VLK_458_RUPERT#0` | 120.0037 | `-` → `ZS_STAND_SWEEPING` | (73.56, 2.70, -51.84) → (73.53, 2.70, -52.00) | -0.492 | U |
| b | `VLK_459_BUERGER#0` | 215.0029 | `ZS_STAND_DRINKING` → `ZS_SMALLTALK` | (2.64, -1.61, 2.26) → (2.66, -1.61, 2.27) | -0.480 | U |
| b | `VLK_460_BUERGER#0` | 930.0058 | `ZS_STAND_DRINKING` → `-` | (15.73, -1.86, -8.59) → (15.74, -1.86, -8.85) | +0.000 | R |
| b | `VLK_461_CARL#0` | 190.0063 | `ZS_SMITH_FIRE` → `-` | (47.12, -1.17, -63.71) → (47.12, -1.17, -63.71) | -1.452 | R |
| b | `VLK_462_THORBEN#0` | 360.0029 | `ZS_REPAIR_HUT` → `ZS_SMALLTALK` | (65.41, 2.70, -28.22) → (65.39, 2.70, -28.21) | -0.492 | U |
| b | `VLK_476_FENIA#0` | 850.0062 | `ZS_SLEEP` → `ZS_GOTOBED` | (5.67, -1.86, -59.94) → (8.08, -1.86, -57.34) | +24.648 | U |
| b | `VLK_477_BUERGERIN#0` | 475.0038 | `-` → `ZS_STAND_EATING` | (18.83, -1.90, -18.45) → (18.81, -1.90, -18.45) | -1.452 | U |
| b | `VLK_480_FELLAN#0` | 480.0063 | `-` → `ZS_REPAIR_HUT` | (36.58, -1.86, 2.36) → (36.58, -1.86, 2.36) | +6.294 | R |
| b | `VLK_486_BUERGERIN#0` | 570.0030 | `ZS_STAND_ARMSCROSSED` → `-` | (91.21, 2.70, 53.55) → (91.29, 2.70, 53.56) | -0.972 | R |
| b | `VLK_487_BUERGERIN#0` | 480.0063 | `ZS_SMALLTALK` → `ZS_STOMP_HERB` | (29.94, -1.45, -14.96) → (29.94, -1.45, -14.91) | -0.960 | R |
| b | `VLK_495_BUERGERIN#0` | 420.0005 | `-` → `ZS_STAND_EATING` | (82.83, 2.70, 46.64) → (82.82, 2.70, 46.69) | -0.492 | R |
| b | `VLK_496_BUERGERIN#0` | 300.0050 | `ZS_SMALLTALK` → `-` | (96.58, 2.70, 45.03) → (96.57, 2.70, 45.02) | -2.898 | U |
| b | `VLK_497_BUERGERIN#0` | 120.0037 | `ZS_SMALLTALK` → `-` | (99.21, 2.70, 45.06) → (99.27, 2.70, 45.06) | -0.480 | R |
| in | `BAU_902_GUNNAR#0` | 1440.0030 | `-` → `ZS_SIT_CHAIR` | (717.36, 31.59, -128.56) → (717.36, 31.59, -128.56) | +0.000 | U |
| in | `BAU_905_BAUER#0` | 1380.0054 | `-` → `ZS_SIT_CHAIR` | (717.47, 31.59, -130.90) → (717.47, 31.59, -130.90) | -1316.604 | U |
| in | `BAU_911_ELENA#0` | 1415.0067 | `ZS_SIT_THRONE` → `ZS_STAND_ARMSCROSSED` | (747.75, 38.34, -98.26) → (757.39, 35.14, -105.40) | -0.972 | U |
| in | `BAU_913_THEKLA#0` | 180.0013 | `ZS_COOK_STOVE` → `-` | (716.65, 31.53, -86.26) → (716.65, 31.53, -86.26) | -2.898 | U |
| in | `BAU_915_BAEUERIN#0` | 1320.0075 | `ZS_SLEEP` → `-` | (725.46, 31.59, -131.07) → (725.48, 31.59, -131.07) | -2772.894 | U |
| in | `BAU_933_REGA#0` | 845.0037 | `-` → `ZS_SIT_CAMPFIRE` | (590.83, 20.77, -61.60) → (594.43, 20.73, -59.59) | -172.074 | U |
| in | `BAU_938_BAUER#0` | 845.0037 | `-` → `ZS_SIT_CAMPFIRE` | (591.35, 20.61, -54.53) → (594.56, 20.73, -59.65) | -2747.268 | U |
| in | `BAU_944_EHNIM#0` | 360.0029 | `-` → `ZS_SIT_CAMPFIRE` | (297.45, 32.44, 101.21) → (296.92, 32.35, 100.99) | +0.480 | R |
| in | `BAU_967_BAUER#0` | 1440.0030 | `-` → `ZS_SIT_CAMPFIRE` | (502.14, 31.53, -163.66) → (505.98, 31.40, -162.71) | +3158.100 | U |
| in | `BAU_969_BAUER#0` | 1440.0030 | `ZS_SIT_CAMPFIRE` → `-` | (487.71, 30.65, -163.24) → (487.53, 30.64, -163.07) | +680.052 | U |
| in | `KDF_507_TALAMON#0` | 900.0070 | `-` → `ZS_GUARD_PASSAGE` | (479.98, 42.43, 210.11) → (480.16, 42.43, 210.31) | +0.972 | R |
| in | `MIL_312_WULFGAR#0` | 1260.0017 | `-` → `ZS_SIT_THRONE` | (27.98, 7.50, 78.41) → (27.98, 7.50, 78.41) | +3.852 | R |
| in | `MIL_314_MORTIS#0` | 40.0038 | `-` → `ZS_SMITH_ANVIL` | (66.44, 7.50, 66.40) → (66.44, 7.50, 66.40) | +1.452 | R |
| in | `MIL_317_RUGA#0` | 1380.0054 | `ZS_SIT_CHAIR` → `-` | (66.53, 7.50, 90.02) → (66.55, 7.50, 90.05) | +0.480 | R |
| in | `MIL_318_MILIZ#0` | 785.0058 | `-` → `ZS_STAND_GUARDING` | (34.66, 7.50, 69.88) → (34.67, 7.50, 69.84) | -0.492 | U |
| in | `MIL_319_PABLO#0` | 1260.0017 | `-` → `ZS_STAND_GUARDING` | (95.70, 2.70, -16.45) → (95.69, 2.70, -16.45) | -0.480 | U |
| in | `MIL_322_MILIZ#0` | 1140.0062 | `ZS_STAND_GUARDING` → `-` | (95.70, 2.70, -16.45) → (95.69, 2.70, -16.45) | +3.378 | U |
| in | `MIL_323_MILIZ#0` | 780.0033 | `ZS_STAND_GUARDING` → `-` | (66.01, 1.34, 10.42) → (66.01, 1.34, 10.42) | +3.390 | U |
| in | `MIL_324_PECK#0` | 1440.0030 | `ZS_SMALLTALK` → `-` | (23.45, 1.02, -33.03) → (23.48, 1.02, -33.06) | -0.954 | R |
| in | `MIL_328_MILIZ#0` | 1440.0030 | `-` → `ZS_STAND_GUARDING` | (24.02, 1.10, 32.87) → (24.04, 1.10, 32.92) | -0.954 | R |
| in | `NOV_601_IGARAZ#0` | 1440.0030 | `-` → `ZS_SLEEP` | (481.46, 49.93, 215.09) → (481.46, 49.93, 215.09) | -0.972 | R |
| in | `NOV_603_AGON#0` | 1440.0030 | `ZS_SLEEP` → `-` | (488.89, 49.93, 175.65) → (488.88, 49.93, 175.63) | -0.960 | R |
| in | `NOV_604_DYRIAN#0` | 930.0058 | `ZS_STAND_WP` → `-` | (488.26, 48.93, 191.46) → (489.11, 48.93, 191.66) | -0.492 | R |
| in | `NOV_607_NOVIZE#0` | 860.0030 | `ZS_SLEEP` → `ZS_GOTOBED` | (488.46, 49.93, 168.66) → (488.25, 49.93, 170.62) | +20.778 | U |
| in | `NOV_611_NOVIZE#0` | 910.0038 | `ZS_SLEEP` → `ZS_GOTOBED` | (477.79, 49.93, 220.11) → (477.77, 49.93, 217.77) | -2.898 | R |
| in | `NOV_612_BABO#0` | 1440.0030 | `-` → `ZS_SLEEP` | (499.63, 49.93, 175.02) → (499.63, 49.93, 175.02) | -0.960 | R |
| in | `PAL_212_SCHIFFSWACHE#0` | 900.0070 | `ZS_GUARD_PASSAGE` → `-` | (-88.16, 0.64, -147.59) → (-88.02, 0.60, -147.67) | +0.474 | R |
| in | `PAL_225_SCHIFFSWACHE#0` | 900.0070 | `-` → `ZS_STAND_GUARDING` | (-102.49, -1.13, -147.89) → (-102.48, -1.13, -147.96) | -0.480 | U |
| in | `PAL_226_SCHIFFSWACHE#0` | 340.0008 | `-` → `ZS_STAND_GUARDING` | (-98.83, 0.47, -107.82) → (-98.81, 0.47, -108.09) | +14.022 | U |
| in | `PAL_227_SCHIFFSWACHE#0` | 80.0079 | `-` → `ZS_STAND_GUARDING` | (-100.26, 10.14, -190.77) → (-103.79, 8.63, -180.03) | — | R |
| in | `PAL_228_SCHIFFSWACHE#0` | 35.0013 | `-` → `ZS_STAND_GUARDING` | (-96.94, 1.99, -193.50) → (-98.25, 1.98, -193.30) | — | R |
| in | `PAL_238_RITTER#0` | 900.0070 | `-` → `ZS_SMALLTALK` | (-13.96, -1.68, -48.84) → (-13.96, -1.69, -48.92) | -10.626 | U |
| in | `PAL_240_RITTER#0` | 240.0071 | `ZS_STAND_GUARDING` → `-` | (-72.60, -2.27, -219.87) → (-72.49, -2.27, -219.69) | -1.446 | R |
| in | `PAL_241_RITTER#0` | 420.0005 | `-` → `ZS_STAND_GUARDING` | (-72.60, -2.27, -219.88) → (-72.49, -2.27, -219.69) | +42.048 | U |
| in | `PC_PSIONIC#0` | 190.0063 | `ZS_ATTACK` → `ZS_SIT_CAMPFIRE` | (277.97, 8.16, -121.14) → (278.85, 7.24, -139.62) | +0.000 | K |
| in | `PIR_1301_ADDON_SKIP_NW#0` | 720.0055 | `ZS_SIT_CAMPFIRE` → `-` | (-31.86, -4.12, 116.51) → (-32.03, -4.15, 117.03) | -0.972 | R |
| in | `SLD_803_CIPHER#0` | 935.0004 | `ZS_GOTOBED` → `ZS_SMALLTALK` | (732.28, 31.83, -110.34) → (732.30, 31.83, -110.35) | -1.452 | U |
| in | `SLD_809_BENNET#0` | 40.0038 | `ZS_SMITH_ANVIL` → `-` | (729.64, 31.53, -104.67) → (729.65, 31.53, -104.68) | +3.870 | R |
| in | `SLD_815_SOELDNER#0` | 1440.0030 | `ZS_SIT_CAMPFIRE` → `-` | (683.21, 23.95, -122.23) → (682.85, 23.99, -121.81) | -1.446 | U |
| in | `SLD_816_FESTER#0` | 425.0030 | `ZS_PRACTICE_SWORD` → `-` | (672.98, 24.84, -117.16) → (673.35, 24.85, -118.06) | -0.972 | R |
| in | `SLD_817_SOELDNER#0` | 1440.0030 | `-` → `ZS_STAND_GUARDING` | (683.55, 24.37, -113.34) → (683.50, 24.36, -113.31) | -0.954 | R |
| in | `SLD_818_SOELDNER#0` | 1430.0062 | `ZS_SIT_CHAIR` → `-` | (721.68, 31.55, -93.07) → (721.68, 31.55, -93.07) | +93.768 | U |
| in | `SLD_819_SOELDNER#0` | 970.0017 | `ZS_SLEEP` → `ZS_GOTOBED` | (748.96, 35.14, -132.68) → (750.10, 35.14, -127.95) | -0.972 | R |
| in | `SLD_823_KHALED#0` | 1435.0005 | `ZS_SLEEP` → `-` | (761.12, 38.34, -131.83) → (761.12, 38.34, -131.83) | +0.480 | R |
| in | `VLK_412_HARAD#0` | 40.0038 | `ZS_SMITH_ANVIL` → `-` | (58.15, 2.70, -14.18) → (58.15, 2.70, -14.18) | +0.474 | R |
| in | `VLK_415_MELDOR#0` | 965.0072 | `ZS_SLEEP` → `ZS_GOTOBED` | (31.95, -1.85, -1.27) → (31.18, -1.85, -4.17) | +0.480 | U |
| in | `VLK_4201_WIRT#0` | 785.0058 | `-` → `ZS_PEE` | (57.22, 3.17, 20.37) → (57.21, 3.17, 20.37) | +0.000 | U |
| in | `VLK_432_MOE#0` | 1440.0030 | `ZS_STAND_GUARDING` → `-` | (11.86, -1.91, -13.38) → (11.86, -1.91, -13.38) | -0.960 | R |
| in | `VLK_435_NADJA#0` | 540.0042 | `-` → `ZS_STAND_DRINKING` | (11.68, -1.83, -29.51) → (11.37, -1.83, -29.19) | -0.972 | U |
| in | `VLK_441_GARVELL#0` | 1250.0047 | `ZS_STAND_DRINKING` → `-` | (18.53, -1.86, -8.94) → (18.55, -1.86, -9.22) | +0.480 | U |
| in | `VLK_444_JACK#0` | 1245.0022 | `-` → `ZS_SIT_THRONE` | (6.30, -1.75, -34.38) → (6.29, -1.75, -34.40) | -13.524 | U |
| in | `VLK_453_BUERGER#0` | 70.0029 | `ZS_SMITH_SHARP` → `-` | (39.24, -1.17, -62.05) → (39.24, -1.17, -62.05) | +13.050 | U |
| in | `VLK_457_BRIAN#0` | 1385.0079 | `-` → `ZS_SLEEP` | (59.49, 2.75, 0.26) → (59.49, 2.75, 0.26) | +7.734 | R |
| in | `VLK_459_BUERGER#0` | 215.0029 | `ZS_STAND_DRINKING` → `ZS_SMALLTALK` | (2.64, -1.61, 2.26) → (2.66, -1.61, 2.27) | -0.480 | U |
| in | `VLK_460_BUERGER#0` | 930.0058 | `ZS_STAND_DRINKING` → `-` | (15.73, -1.86, -8.59) → (15.74, -1.86, -8.85) | +0.000 | R |
| in | `VLK_461_CARL#0` | 190.0063 | `ZS_SMITH_FIRE` → `-` | (47.12, -1.17, -63.71) → (47.12, -1.17, -63.71) | -1.452 | R |
| in | `VLK_476_FENIA#0` | 850.0062 | `ZS_SLEEP` → `ZS_GOTOBED` | (5.67, -1.86, -59.94) → (8.08, -1.86, -57.34) | +24.648 | U |
| in | `VLK_477_BUERGERIN#0` | 475.0038 | `-` → `ZS_STAND_EATING` | (18.83, -1.90, -18.45) → (18.81, -1.90, -18.45) | -1.452 | U |
| in | `VLK_480_FELLAN#0` | 480.0063 | `-` → `ZS_REPAIR_HUT` | (36.58, -1.86, 2.36) → (36.58, -1.86, 2.36) | +6.294 | R |
| in | `VLK_487_BUERGERIN#0` | 480.0063 | `ZS_SMALLTALK` → `ZS_STOMP_HERB` | (29.94, -1.45, -14.96) → (29.94, -1.45, -14.91) | -0.960 | R |
| in | `VLK_497_BUERGERIN#0` | 1320.0075 | `-` → `ZS_STAND_EATING` | (102.00, 2.70, 47.33) → (102.00, 2.70, 47.32) | +6.282 | R |

</details>

### Cache of piplins on disk (point 2 optimization study, 2026-11-03)

Made: one `VkPipelineCache` per Vulkan and `MTLBinaryArchive` device for render/compute-PSO on Metal. Files are stored in `<JIVAT_BASE_CACHE>/derived/pipelines/` and recorded atomically when exited and once via 20 from the game. Disable switch — `JIVAT_PIPELINE_CACHE=0`. On Ryzen (n=5) warm cache gives first  1194 → 149 ms and load 6,45 → 5,23 with the download was waiting for the compilation of 97 compute-pipelines. p99 fly-over (5+5): run +0,10 ms fly +0,44 ms - within 1 ms; early failure fly with 3+3 load-noise (LA1 9,5–10). On Mac, with a warm Metal system cache, the archive gives all 150 PSO, but the gain is about 15 ms, in noise; main article there: SPIRV-Cross, ~0,3 s. Measurements, choice of Metal mechanism and open questions — [pipeline-cache.md](../reports/engine/2026-11-03-streaming-optimisation/pipeline-cache.md).

### Cache of SPIR-V → MSL to Metal (continued paragraph 2, 2026-11-05)

 Tempest on Mac takes MSL text and anchorage table from `derived/msl/msl-<хеш>.bin` instead of translating SPIRV-Cross at each start; key – SHA-256 of the translator’s source codes, calculated by CMake, and device options. `JIVAT_MSL_CACHE=0` turns off, `JIVAT_MSL_CACHE_CHECK=1` checks each hit with a live translation and falls when the difference is made. Mac, n=5 noisy (LA1 200–1024): `convert` 559 → 10,7 ms over median, cold ≈ off. The download never waited for the shader flow (new line of the `[loadprobe-shaders] wait_ms` probe), so with a warm Metal system cache, the wall wins ≈ 0. One off-run showed what happens when the Metal system cache fails to respond: `newLibrary` 184 s, download 189 s.  297/297 at the start of NEWWORLD and 299/299 at the three-point test bench. There are no squats: the table is different and in pair off↔off quietly pairwarm (LA1 ≈ 8) - noise in 1–2 level; with `JIVAT_TAA=0` the difference drops from 71,7 to 17,3 % (remainder - NPC, foliage, shadows), so the probable cause — TAA (#852). Acceptance – byte reconciliation of MSL and bindings 299/299. Measurements and open questions — [msl-cache.md](../reports/engine/2026-11-03-streaming-optimisation/msl-cache.md).

### LOD  NPC animations off-frame (1 line optimization research, part 1, 2026-11-04)

Done: NPC outside the frustum camera and outside its shadow solves the pose once in the 4 frame with the accumulated image dt. Dogon is used when entering the frame (at the end of `finishStep`, after the game camera and the test environment camera) and before reading the bones with logic; before preservation, all are caught up. Visible NPC, 30 m around the hero, 10 m from the camera, fighting with targets and neighbors, mobsi, ragdolls and living bodies updated each frame. `JIVAT_ANIM_LOD=0` returns to the old behavior. The first version fixed each with a weapon in his hands and did not give a win: monsters and in peace keep the `Fist` mode, it is 54 % of invisible NPC. The fastener is narrowed to fighters.

Verified: `npc-day-parity` on/off day on dev-ubuntu matched fully (ZS/TA/HP/ 100 %, positions 0 m, 15/15 tolerances 6 in). The reconciliation was level `auto`;  `full` phase changes the log of individual NPC ([analysis](#why-the-day-stopped-repeating-the-lod-animation-phase-2026-11-07)). Without a window, ~690 from 1053 NPC is deposited, and the day goes by 17 % faster by the hour. Shooting camera turn to market on Mac: off and on on the eye are the same, visible outdated poses 0 (without dogon – up to 146 in the frame). e2e `load_rewind` and `fight_reactions_bandits` on Mac passed. Ryzen, `streaming-flythrough` 5+5 `quiet` on one binary: p99 frame run 15,49 → 14,37 ms (−1,12), fly 16,12 → 15,49 ms (−0,64); `parallel_animation` mean run 5,14 → 4,63 ms (−0,50), p99 6,07 → 5,48 ms; all five on the fastest five off p99 run. On Mac `parallel_animation` −0,3 ms p99 the frame without change (emphasis on the GPU). Numbers, readers of poses and method of checking — [anim-lod.md](../reports/engine/2026-11-03-streaming-optimisation/anim-lod.md).

Full Pass and Lower Frequency for Visible Long-Range NPC after 6e when logic ceases to read the posture.

### Why the day stopped repeating: the LOD animation phase (2026-11-07)

**What happened.** 2026-11-05 with reception P21a two runs of the same assembly `main` (`c4331f0d`level `full`) on dev-ubuntu disperse  6 536 samples and 188 events, and the strict tolerance of `require_journal_identical` has ceased to prove anything. Then they took it for a noise dev-ubuntu. The host has nothing to do with Ryzen diverging as well.

**Reason.** `AnimationLod::phase` (#855, infused 2026-11-04, after byte control 2026-11-03) selected frames in which long-range NPC solves the pose, by hash address `Npc`. ASLR it was enabled on both machines (`randomize_va_space=2`), so each process had its own addresses and phase. And the phase changes the world: Hilda transition `ZS_GOTOBED` → `ZS_SLEEP` shifts exactly to 3 frame and 20 cm, this is the limit of the posture lag at frequency 4. Usually a few faraways are hit NPCBut if the shift hits the animals, it cascades. Which posture reader in logic gives this shift is not clear. Bridging on/off from #855 went `auto` he didn't show it.

**Change.** The phase is considered from the sequence number of the creation of NPC (`AnimationLod::nextSeed`, `Npc::animationLodSeed`) the same function splitmix64: the order of creation is the same in each run, the range of frames is the same.  `remove` log events are written by key, not by hash order. There are no such events in these days, so it is a protection for the future, not a cause of discrepancies.

**Measurements.**  `JIVAT_NPC_SIM_TIER=full scripts/bench.sh npc-day-parity`, seed 73106, 304 028 samples and about 13 150 events in each run. `main` — `9dca767a`, the slack is plus this slack. Experience – temporary assembly (in PR is not included), in which the grain phase shifted to `k`, and everything else as edited.

| Build | host | Log `npc-day.csv` | Distinction from editing journal |
|---|---|---|---|
| editing, 6 runs | dev-ubuntu ×3, Ryzen ×3 | `09323496` all | 0 |
| `main`, run-through 1 | dev-ubuntu | `09323496` | 0, coincidentally |
| `main`, run-through 2 | dev-ubuntu | `73981a6f` | 5 619  35 NPC, 366 events, position up to 8,7 m |
| `main`, run-through 1 | Ryzen | `d3c78b41` | 300  2 NPC, 18 events |
| `main`, run-through 2 | Ryzen | `353ee100` | 180  1 NPC, 14 events |
| experience, `k=1` | Ryzen | `09323496` | 0 |
| experience, `k=2` | Ryzen | `2a59e65f` | 120 sample from Hilda, 4 event |
| experience, `k=3` | Ryzen | `353ee100` | 180 sample from Bürgerin, 14 events: byte as `main`, run 2 on Ryzen |

Four `main` runs yielded four different journals. Hilda and Burgerin switch independently, as is proper in their phase in each NPC. The experience differs only in grain, and reproduces the `main` magazine byte: the reason is in the phase. `scripts/npc_day_parity.py` with strict tolerances: a pair of edits to dev-ubuntu - code 0, pairs `main` - code 1.

The case of 2026-11-05 with the first divergence in `YGIANT_RAT#1` on this assembly is not repeated: the assembly is different, and the cascade here began with `KEILER#7` at the 415 minute.

**Limitations.**
- Another phase is another journal for several NPC. If the branch changes the order or number of NPCphases will shift, and the reconciliation with `main` it'll show you that shift. Journal P21and Hilda on 3 the same effect: the previous reception is correct, but it is not host noise.
- The number comes from the beginning of the process. The second download in the same process will give different phases than the first in the new one.

###  `WorldView` Boundaries in Streaming: Sky and Fog Height (2026-11-09)

**What happened.** S #581 streamline `World::World` builder `WorldView` from `worldMesh.bbox`. In the compiled world, this box is zero, so `SceneGlobals::setWorld` got `min.y = 0` instead of −22 965,9 cm, and `plPosY`, the observer height for the sky, LUT fog and VSM fog, was 229,7 m lower than in the solid path. Mi smoke (`exp(−h/1,2 км)`) in the eyes from this is 21 % denser, Raleigh on 3 %. The same zero gave a false FAIL "below the world" in the `routine-return` (#1059).

**Change.** `PackedMesh::landscapeBbox` counts the box on tops that use mesh polygons, without packaging - the same as the `bbox()` packet of the `PK_VisualLnd` whole path.  `World bounds (streaming=…)` magazine line prints box of view and root BSP.

**Measurement.** NEWWORLD, Ryzen: streaming download with editing and `JIVAT_STREAMING=0` give one box, and it matches the root BSP: min (−55 912,5; −22 965,9; −82 036,1), max (99 558,8; 17 599,2; 88 573,0) cm. `item-hulls`  `ITEM_HULLS=1` to main and edited the same 6/6 surfaces `pass`, `below_world` 0 (its supports are higher than the surfaces y=0).

**Stand on the way.** Deterministic `streaming wait` on Ryzen did not wait for readiness on any assembly: `texturesReady()` at `benchTexturesSettle` waited for an empty LRU-queue of downgrade, and it is disassembled only at memory pressure.  LRU now interferes with readiness only above texture memory target; the timeout tells what they were waiting for pieces, (pieces, etc. vob's, texture lines).

**Type.** Pairs of personnel and the difference in [report](../reports/engine/2026-11-09-world-view-bounds/README.md).

### Mips in size on the screen, step 1: landscape and statics (2026-11-10)

**Work completed.**  1 [research](../reports/engine/2026-11-10-texture-mips/README.md) step: The level of landscape and static textures is selected by the distance and density of the owner's UV  texture recording stores the first resident level, in flight two loads, downgrading - one, only over the target, to the desired level. NPC, items and other owners remain on the rule of rings. How it works is in [texture](world-streaming-textures.md); switcher `texture_screen_mips` / `JIVAT_TEXTURE_SCREEN_MIPS=0`.

**Decisions on the go.**
- The owner reports a portion of the demand without the scale of the species `K`; `K` texture-writing. Sight and window change levels without re-registration of thousands of owners.
- Recalculation by movement - the queue of owners by odometer of the species. The first option (ordered set, complete re-registration of each attacker) on the flyby cost +0,18 ms per frame on the run and +0,29 ms on the flight. He was a great lazy man, and he was a lazy man; the former owner is only in line again; when moving away, the owner holds a sharper degree a quarter of the strip longer; the degree of coarseness, in which any texture is already at the grossest level, do not differ the (limit from the current type); change of demand – one passage through textures.
- The decrease is in one texture: the order "most bytes" is then strict and checked by the test.

**Measurements (Ryzen, RTX 3080, `c885037e0d82` base, one run per variant).** Loading probe `orig:NEWWORLD:par`: live textures at the end of the load 49,6 MMB level-versus-level 60,0 MB by the rule of rings, after warming up 51,9 against 59,7 MB (repeated bytes in bytes); the loss of 0 in both. Warm Cache Boot: 4,32 vs. 4,29 vs. Quiet Machine, 5,89 vs. 5,60 vs. 12 vs. Quiet Machine 6; first frame 187 vs 185 ms. The collision and altitude cache stores one record per world, so the flyby and e2e with a different set of content between the probes force the next probe to build it again - these are not levels. Overflight (`quiet`): `texture_demand_elapsed_sum` 0,038 vs. 0,004 ms per frame on the run  0,115 vs. 0,016 ms on flight, `texture_update` unchanged; shortage on the 3,5 texture-second run against 7,3 by the rule of rings, on flight 0. p99  11,9 vs. 11,2 ms, 13,2 vs. 11,9 ms; on six runs with flight levels 12,3–13,2 ms; in the top percentage of frames, the difference is mainly in the zones of NPC and the logic of the world. "Near on Tail" with levels no longer means a disadvantage: the near texture is legally at the level of 1–2, if the size on the screen so requires. `check_walk` 3/3.

### Mips by size on the screen, step 2: NPC, items, interactive objects, download, jump view (2026-11-11)

**Work completed.** Step 2 [research](../reports/engine/2026-11-10-texture-mips/README.md). Owners placed by position (bodies, heads, armor and weapons NPC, objects in the world, torches, quivers and arrows, interactive objects) take the level by the distance to the sphere around its position and by the density of UV (in the skeletal mesh - in the binding position). While the world is loaded, tail textures are read at the roughest level; the required levels are brought before the first frame. The jump of the hero or camera is more than 50 m to the next frame recounts the owners and synchronously loads textures with a gap from two levels in the budget `JIVAT_TEXTURE_JUMP_MS` (300 ms). Metrics of jumps - in the probe, CSV overflight and `perf_report.py`. How it works is in [texture](world-streaming-textures.md).

**Decisions on the go.**
- One degree reserve was divided by two triggers: the species received the (entire reserve queue on)the odometer, and the owner (also all range). Together they could leave a degree grosser than the present, up to two levels; the queue of the species also measured from the point, and not from the place where the owner is now. Now the range of `R` sets only its own recalculation of the owner, any recalculation measures to a sphere inflated by `R`, and the view gets the entire stock of the inflated sphere. The error is only in the sharp side and no more `R`; no need to reset the `MdlVisual` and `MeshObjects::Mesh` caches. The owner who has just been placed gets `R = 0`: otherwise, the item placed when loading far away would hold a stock of tens of meters and close would ask for the entire chain. `R` no more than 4 m and edge of the piece.
- At first, the power reserve was always limited to the edge of the piece. For measured owners, the ring only needs metrics and order of downloads, so the first option was removed; in the final it remained only for the sake of changing the rule on the move.
- Synchronous loading after a jump does not start a new texture if the budget runs out while it waited for the previous one.
- Parts on the bones (head, weapon) are considered to be a sphere around the NPC position with its radius, as in the brief; the distance from the hero (foot to foot) is mostly covered by this error.

**Performance measurements** (Ryzen, RTX 3080, `quiet`; code to adjust the power reserve from the first point of the decisions, that is, with the "reserve of the species and the owner's stock - the entire margin of the degree"; accepting memory, frame and view on stress sets after editing does Claude).
- Flying on the base set, 800×600: p99 frame on the 12,18 run and 11,96 ms on `main` vs 11,95 (first variant) and 12,25 ms on flight 12,84 and 12,98 vs. 12,88 and 12,41 ms.  `texture_demand_elapsed_sum` zone average: 0,034 versus 0,045–0,047 ms, 0,102–0,103 versus 0,134–0,140 ms. Animation and tic areas of NPC – within ±0,03 ms. Failure on the run - 3,5 vs 5,4–5,5 texture-second: NPC textures and items now rise as they get closer. Races of the species - 2, synchronous part to 5,4–26,8 ms, to zero defect - 1,2–1,4 s
- Probe loading on `t4`, warm caches, two runs: download 4,66 and 4,54 with against 4,90 and 4,42 with on `main`. Textures to the End of the World – 17,5 vs. 89,4 MIB first frame: 106 and 159 vs. 242 and 160 ms. After the start scripts – 364,5 vs. 497,1 MiB (landscape 172,6 / 183,4,  81,7 / 107,3 statics, 95,5 / 164,4, other 14,7 / 42,1), via 5 c after warming up 224,1 against 359,6 MMB (dynamics 56,6 against 146,3).
-  `t4` overflight in 1728×1117, one run with dump: live textures at the end of the 260,8 MiB run (landscape 157,7,  24,4 statics, 65,3 dynamics, other 13,5), flight — 285,3; on `main` in brief 457 and 486 (dynamics 205 and 217). Above the desired level is kept 12,1 and 36,6 MB, all in a five-second delay of the decline. Nebor - 27,3 and 33,2 texture-seconds (step 1 — 16,5 and 12,5). Races 2, synchronous part - 79 and 28 ms supplemented with 150 and 125 textures, to zero shortage - 2,5 and 1,6 s

### Mips in size on the screen, step 3: target from video memory and steps above it (2026-11-11)

**Work completed.** Step 3 [research](../reports/engine/2026-11-10-texture-mips/README.md). Tempest reports the process video memory budget (`Device::memoryBudget`: `VK_EXT_memory_budget`, without it 80 % of `DEVICE_LOCAL` heaps and bytes of its allocator; on Metal — `recommendedMaxWorkingSetSize` and `currentAllocatedSize`). The default texture memory target is the rule from it: the share of 1/4 (on the total memory of 1/8), but with a margin for the rest of the game and not lower than 192 MiB;  `texture_target_mb` or `JIVAT_TEXTURE_TARGET_MB` is fixed, `JIVAT_TEXTURE_VRAM_MB` is replaced by budget. LRU-the default budget of unclaimed follows the goal. Over the target in order: unclaimed leave, textures are lowered sharply than the desired level, then the step coarses the desired level of measured owners; the step is selected by the exact sum of `D(s)`, in depth immediately, back - after 5 with `D(s−1) ≤ 0,9·цели`. Metrics - probe, CSV and flyby report, overlay, dump. How it works, in [texture](world-streaming-textures.md).

**Decisions on the go.**
- The step coarsens the level after the `[0, самый грубый]`: `+1` also affects the texture, which is not enough for the screen even the upper level. Otherwise, the steps would not reduce the memory of the near textures, and a small budget would not reach the end of the stairs.
- Do not get rough, except in whole by rule, owners demanding the entire chain (`WholeChain`: area is, UV is collapsed, measurement failure).
- The Ring for the Step is the nearest owner of any kind; the owner of the rings in the 0–2 rings keeps the 0 level and so on.
- The ladder goes straight to the smallest step within the 0,9 goal, not one: the return from the deep step does not take on the 5 from the step to the step.
- Built-in Vulkan graphics card: only a pile goes into the budget, from which the allocator has allocated the latest texture (up to the first - a pile of the first type `DEVICE_LOCAL`), marked with "general memory". The sum of all the `DEVICE_LOCAL` heaps of drivers that mark both APU dedicated video memory and system memory could count one memory twice. Our machines are not checked: Ryzen and `dev-ubuntu` are discrete NVIDIA, Mac — Metal.
- Passing records once per second first cost 0,23–0,34 ms on 910 textures `t4`; the record now stores `0,5·log2(W·H)` and bytes of the chain by levels – 0,19 ms on average, 0,30 ms maximum.
- The device is polled no more than once per second, including during forced evaluation (boot of the world, new settings). "budget exceeded with no unrequested resident payloads"is written only with a given `texture_budget_mb`: with a budget equal to the goal, the excess is indicated by the goal line and the stage.

**Performance measurements** (Ryzen, RTX 3080, `quiet`, one-on-one run-ahead `t4`; memory-taking, frame-taking and viewing — Claude).
- Flight `t4` in 1728×1117, 90 frames / s, default settings: line `textures: device "NVIDIA GeForce RTX 3080" budget 9253 MiB, usage 573 MiB, own memory, measured; target 2313 MiB (rule)`.  0 on both passes, `D(0)` — 260 and 255 MiB. Nothing goes down: live textures at the end of running and flying - 791 MiB (level 0 — 756). Nebor - 13,1 texture-seconds on the run and 0 on the (fly `main` in brief 27–30 and 34–41). Elevations on the 564 run, on the flight 0; session downloads – 715 (2 step 4000).
- `JIVAT_TEXTURE_TARGET_MB=192`: live textures at the end of the 192,0 MIB run, flight - 196,2 (limit 201,6). The step at the end of both passes is 3, the deepest — 4; on the run 40 with at the stage 3 and 87 with at the stage 4, on flight 6 and 26 s. `D(0)` 260  257 MiB, `D(3)` 144 and 147 MiB. Nedobor – 18,1 and 15,5 texture-seconds; session-loading 1858; unclaimed pushed out by the end of the 25 run, by the end of the flight 35.
- `JIVAT_TEXTURE_VRAM_MB=2048`:  512 MIB target by rule (share 1/4; budget - other - reserve - 982 MiB at loading), stage 0, live textures at the end of the 510,2 MiB run, flight 510,9. Sub-borough – 17,2 and 10,9 texture-seconds, downloads 1932.
- Pass `D(s)` once per second on 910 `t4`: 0,19 ms average, 0,30 ms maximum (with chain byte cache).
- The frame on the base set, 800×600, two runs, wicket against `main`: p99 running 12,16 and 12,30 vs 12,38 and 11,74 ms  12,60 and 12,98 vs. 12,95 and 12,45 ms.  `texture_update` zone average: 0,0040 and 0,0038 versus 0,0021 and 0,0020 ms  0,0031 and 0,0030 flight vs 0,0012 and 0,0012 ms. Live textures 69,4 MiB, undertake on 5,5–5,7 run vs 5,5–5,7.
- Mac, M1 Pro, Metal, source base, `BENCH_HOST=local`: `textures: device "Apple M1 Pro" budget 25559 MiB, usage 116 MiB, shared memory, measured; target 3194 MiB (rule)`, 0 stage, live textures of 74,8 MiB, shortfall on 5,3 run, on flight 0;  `D(s)` 0,10 ms pass average.

**Second circle (2026-11-12): distance class instead of ring and occupied free bytes.**
- The 2 steps and deeper coarse the texture along the ring of the piece that the measured owner recorded along with the degree: the change in focus cell did not touch it (otherwise, on `t4`, one cell transition would re-register the 2200–2900 owners). Now the measured owner registers the distance class (0 - closer to 64 m, 1 - closer to 128 m, 2 - further; when withdrawing, keeping the near class at the 1/8 border longer) at the same distance as the degree, the queue is up to the lesser of the two stocks, and a change of class will re-register it in the same way as a change of degree. On `t4` with 192 MIB target: 531 re-registration per second due to class average, 5785 at densest second; calculation 10 291 second-on 6941.  `texture_demand_elapsed_sum` zone: 0,083 vs. 0,063 ms, 0,234 vs. 0,193 ms average; live textures at the end of 191,9 run, flight 205,3 MiB (the last 10 from flight on both variants range from 191 to 222–242 MiB: increases are ahead of the five-second decline; above 201,6 MiB - 8 % of flight frames vs 5)%, stage 3, deepest 4, 18,6 and 17,3 shortfalls.
- Target loop. With the goal from the remainder (`budget − other − запас` less than a fraction), the decrease reduced live bytes immediately, and usage - only when the entire page of the allocator was released; bytes of reduced texture moved to "other" and lowered the target by the same amount. Reproduced on `t4` with `JIVAT_TEXTURE_VRAM_MB=1800` (other when downloading 555 MB  853): usage stood at 1332 MiB live bytes went from 479 to 197 MB, the rest grew to 1135 MB the target was 450 → 317 → 283 → 249 → 199 MiB and to the floor 192, step 4. Now Tempest reports `unused` - free space in the pages of the Vulkan allocator and saved freed page (on `t4` 300–620 MB from 1332–1460),  = usage − unused - live. Same run: the rest is held on 545 MB, the goal 450 MB (by share) the entire pass, step 0. At 1350 MB, the target is limited to the remainder: 295,7 MB from 10 second to end unchanged, although the decline is underway and usage has grown on flight to 1460 MiB. On Metal `currentAllocatedSize` goes along with textures (Mac, the goal of 40 MIB: other 216–217 MIB all flyby); the remainder there does not limit the target above the floor (share 1/8, other around 216 MIB: the remainder is less than the share only below the 832 MIB budget, where it is around 104 MiB).
- The frame on the base set, 800×600, branch with a class against `main` in one series p99 running 12,08 and 11,53 vs 11,49 and 11,53 ms  12,65 and 12,40 vs. 12,32 and 12,15 ms ( +0,29 ms on average on both passes). `texture_update` 0,0038 / 0,0037  0,0021 ms on the run, 0,0029 / 0,0028 vs 0,0012 ms on the flight.  `texture_demand_elapsed_sum` zone average: 0,077 versus 0,048 ms, 0,221 versus 0,139 ms;  p99: 0,13–0,14 vs. 0,088 ms, 0,27 vs. 0,243 ms. On the flight, the queue of the view reaches its 0,25 ms budget in 1061–1074 frames from ~3300 vs. 29: extra calculations rest on the budget and move to the next frames.

**Third round (2026-11-12): class margin only at 2 and deeper.** In the second round, the view queue on the flight of the base set reached the budget of 0,25 ms in a third of frames, although the class is needed only by the 2 steps and deeper, and on 10 GB `t4` stands at the stage 0. Now on the steps of 0–1, the owner expects only a margin of degree, as on the `main`; the class is still calculated and recorded at each count. Going to the 2 step, the ladder includes a class reserve and counts each measured owner once with a cursor after the onset, in the queue budget; on the 0–1 steps, the class reserve is switched off again.
- Basic set, 800×600, branch vs. `main` in one series p99 running 11,53 and 11,51 vs 11,49 and 11,37 ms  11,89 and 12,26 vs. 12,22 and 12,18 ms.  `texture_demand_elapsed_sum` zone average: 0,053 versus 0,048 ms, 0,150 versus 0,140 ms;  p99: 0,095 vs. 0,087 and 0,257 vs. 0,248 ms. Flight footage, where the zone is larger than 0,25 ms: 40 and 48 vs. 32 and 29 (in the second round - about the 1070). `texture_update` 0,0039 / 0,0038  0,0021 ms on the run, 0,0029 vs 0,0012 ms on the flight.
- `t4` with the goal of 192 MIB: the ladder there stands on the steps of 3–4 the whole route, so the class stock is included, and the price is the same as in the second round: 531 re-registration due to class per second (5784 in the densest) 10 588 per second, the zone average 0,082 ms on the run and 0,230 ms on the flight flight frames with their zone greater than 0,25 ms – 1520 from 3371 (Rule of Rings — 451). The cursor, when moving to the 2 stage, counted the 43 512 owners, to 38 278 per second, in the queue budget. Live textures at the end of 190,6 run, 208,9 MiB;  3, the deepest step 4;  19,0 and 17,8 shortfalls in texture-second.
- Why `t4` flight ends above 201,6 MiB: in the end-of-flight dump is `D(3)` 161,2 MiB  46,9 MB (45 textures) waiting for a five-second delay in the downgrade and 1,0 MB are in the downgrade queue. With the ring was `D(3)` 146,8 MiB and 43,6 MiB delayed (end of flight 196,2). The delay holds as much; `D(3)` higher 14,5 MIB, because class 0 - All the owners are closer 64 b In the next section, and the ring 0 it was just a cell of a hero or a camera at the end of the flight, 0 117 textures and 91,7 MMB of the necessary bytes against 110 textures and 65,4 MB at the ring 0.

### Mips in size on the screen, step 4: where does the shortage, downloads and pre-emption (2026-11-12)

**Work completed.**  4 [research](../reports/engine/2026-11-10-texture-mips/README.md) step: the gap is disassembled by texture states, direct publication is made in parsing, four loads in flight under the ceiling bytes and pre-emption by speed of the view. How it works, in [texture](world-streaming-textures.md).

**Discussion of the defect (part A, before edits B and C).** Ryzen, RTX 3080, fly-over, run; texture-seconds by states "waiting for slot / read / download / waits for publication / loads outdated level":

| Set | bacon | Discussion | Visible (substance 0) |  p50 / p90 / max delay, ms | Splashes p50 / p90 / max |
|---|---:|---|---:|---:|---:|
| `t4`, default, 1728×1117 | 11,8 | 1,24 / 5,20 / 0,00 / 5,38 / 0 | 0 | 19 / 29 / 99 | 4 / 15 / 27 |
| `t4`, target 192 MIB (steps 3–4) | 19,0 run, 17,4 flight | 6,59 / 6,17 / 0 / 6,29 / 0 and 6,14 / 5,46 / 0 / 5,85 / 0 | 19,0 and 17,4 | 19 / 29 / 362 | 6 / 13 / 37 and 15 / 36 / 40 |
| `base`, 800×600 | 5,4 | 0,53 / 2,40 / 0,00 / 2,46 / 0 | 0 | 21 / 25 / 90 | 3 / 9 / 12 |

- The accounting in part A saw the phase of the working flow only once per frame and attributed the entire interval between frames to the previous phase: "reading" in the table includes waiting until the main stream notices the finished load. After the review, the workflow writes the start time of upload and the end of the load; the same `t4` (B, without preemption) gives 5,76 = 0,21 / 1,43 / 0,08 / 4,05 / 0:  upload and 1,5 texture second on 564 load. So in part A of 5,20, the "reading" around 3,7 is waiting for publication, and the `t4` parsing with correction is about 1,24 / 1,4 / 0,1 / 9,1 / 0.
- The working flow is small: reading p50 0,06 ms p90 0,3 ms, upload p50 0,12 ms (flight texture profile `t4`). Delay – two frames of the survey: the main stream sees the finished download only in the next `updateTextures`, and the publication through the `ChunkResidency::enqueue` queue was still a frame later. The download keeps the slot before publication, so the two slots gave no more than one download per frame; waiting for the slot on `t4` — 10 % of the shortage, on the goals of 192 MIB - a third (in line to 34 textures).
- With the default goal, all the shortcomings are hidden in a stock in one level: visible - zero. On the steps of 1 and deeper stock is not, and the shortage is all visible.
- The queue of owners on the odometer is not the reason: frames where the advancing owners did not meet the 0,25 ms, units, lag up to 0,7 m of the odometer (not counting teleports `goto`).

**Decisions on the go.**
- Publication in the same `updateTextures` where the download is seen ready, in the 0,1 ms budget (one is always available). Its publication cost is 4,6–5,8 μs on average, up to 0,3 ms at the longest per session.
- Slots: 2, 4 and 6 on `t4` and `base` with direct publication - defects in 6,04 / 5,70 / 5,70 and 2,62 / 2,45 / 2,45, p90 delay 17 / 11 / 11 and 11 / 10 / 10 ms. Four - knee; the ceiling of 64 MB on routes is not reached (peak 5,3 MB on `t4`, 18,7 MB for 192), he's against the surge in textures 4K (chain 4096² DXT5 — 21 MiB).
- Download stream (`std::async`) left: about 600 downloads per pass, stream creation - tens of microseconds.
- Precaution: The shortfall is considered against the current distance level, otherwise it could not become (zero each download takes about a frame from the growth of its demand). The delay for the horizon is from queuing downloads to publishing, and p90 is taken through the window of the latest 32 downloads: throughout the session, the loading queue of the world kept the horizon on the ceiling of 0,5 s the queuing of the world.
-  2 horizon multiplier: loading should start before the need for its delay (about the frame), and the owner sees the band boundary before the frame later. With `T` around 21 ms on the run, 0,01–0,03 texture-seconds remain: two frames one texture per pass.
- Histograms of distributions first lay in `TextureStats`, and flyby stores them in each line of the frame: 2,3 KB per frame, 50 MB per pass and frame peaks up to 41 ms when transposing the vector. Now `TextureStats` only numbers, distributions – `Resources::textureFlowDistributions` at the beginning and end of the pass.

**Performance measurements** (Ryzen, RTX 3080, `quiet`; `main` — `594424a28` at the same session; two-run).
- `t4`, by default 1728×1117, 90 frames/s  0,032 and 0,013 (`main` 12,39 and 11,99), flight 0 and 0 (`main` 0); visible 0. Without preemption (`JIVAT_TEXTURE_LOOKAHEAD=0`only B) — 5,76 and 5,50. Downloads on 564 (as on `main`),  p50 / p90 / max 9,5 / 11,3–12,3 / 20,7 ms horizon 21–35 ms. Live textures at the end of the 791,3 MiB pass (flight to 793,3) vs. 791,3–791,4, `D(0)` 257,6–258,0 vs 250,5–260,2.
- `t4`,  192 MIB target  2,27 and 2,40 (`main` 18,72 and 19,53),  5,39 and 4,74 (`main` 18,07 flight 18,99); without preemptive 7,87 / 8,10 and 7,18 / 6,96. Live textures at the end of the 190,6–191,8 MIB run (`main` 190,6),  207,3 (`main` 207,4 and 217,1: above the texture target, waiting for a five-second delay, as on `main`). The residue – bursts of 32–34 texture as the ladder returns from 4 to 3 (all the required levels are sharper at once) – is the stepping stone of 3, not the movement of the ladder.
- Frame on `base`, 800×600, branch vs. `main` through one p99 running 11,70 and 11,65 vs 11,67 and 11,74 ms  12,90 and 12,04 vs. 12,74 and 12,00 ms. `texture_update`  0,0038–0,0039 versus 0,0036–0,0037 ms on the run, 0,0029 versus 0,0028 on the flight;  0,0645 demand zone vs 0,052 ms on the run 0,186–0,190 vs. 0,149–0,151 on-flight (without preemption – +0,003 and +0,006 ms).  `base` defect on 0,011 and 0,039 versus 5,31 and 5,40; live textures 69,4 MB, `D(0)` 34,1 in both. The first pair of the series (before the histograms were taken out of the frame lines) gave p99 runs on 0,10 and 0,43 ms higher `main`.
- Species leap (`goto` overflight): time to zero shortfall on `t4` 0,70–0,79 vs. 2,10–2,16 with on `main`; synchronous loading – 54–91 ms vs 34–36 ms on the same 139 textures (253 with a shortage), in the budget 300 ms. According to the texture profile, this is not a fight against loads in flight: before the frame jump on both versions of two asynchronous downloads, which ended in 90–150 ms, and the loading of the frame itself begins after the synchronous part. The difference is within the same synchronous downloads; the reason for the short analysis is not found.
- Mac, M1 Pro, Metal, base, `BENCH_HOST=local`, one flyby: short run 0,17 (3 — 5,3), flight 0, visible 0;  0 / 0,02 / 0,15 / 0 / 0 —  Metal is marked by waiting for `uploadReady` (fence queue blit); 212 four in flight at the same time  p50 / p90 / max 10 / 16 / 181 ms horizon 29 ms. Multiple stream downloads on Metal work.
- `gothic-material-texture-test` — 724 confirmation; `check_walk`  Ryzen — 3 checks, 0 failures.
- Review (2026-11-12): the analysis of the gap received the times of transitions of the working flow (above); visible shortage is considered from the current demand without a stock, and not from the demand with pre-emptive; bytes in flight at texture without readable tail - bytes of its former payload (the device builds a chain of PNG or a single-level DDS itself);  `JIVAT_TEXTURE_LOADS` and `JIVAT_TEXTURE_LOAD_MB` variables, which selected 2 / 4 / 6 slots, are removed - the number and ceiling are now constants. The test is supplemented by the order at occupied slots, the publication budget, the horizon of 32 measured downloads, the smoothing speed and the jump threshold of 50 m: 870 statements.
- Second round of review: texture, whose demand is re-registered while it is loaded, first receives transitions of the workflow at its times, and waiting for the frame does not go into "reading"; the download order test distinguishes between near and far candidates by size and falls when the ring is inverted; added budget checks with expensive publication, pre-emption from the owner-sphere and the growth of visible shortage; in the overlay line - maximum delay. Test - 878 statements.
- **2026-11-12.**  8 (HLOD) is now in step D6 [landscape-plan](landscape-plan.md). [Exploring the Detailing of the World](../reports/engine/2026-11-12-world-detail/README.md) it showed that the far ring is cheaper to get the rough levels of one hierarchy of clusters than a separate pipeline of tiles; users have selected "mix and local SDF".
- **2026-11-13.** The landscape is loaded in pieces and with `-rt 1` ([ 1 step in revising the tracing](../reports/render-features/2026-11-08-rt-revisit/step-1c.md#step-1c-done)): the piece enters the scene of the rays with two of its BLAS at publication and leaves when unloaded. With a ray scene, the page has a third buffer – 32-bit indexes (+30 % to pages). Publication with BLAS — p99 ≈1,0 ms, maximum 1,23 ms (without rays 0,75 / 0,97). Without rays, frames and pages bypassed the former.

### Synchronous load jump #1250: control and phases (2026-11-15)

**Conclusion for [#1250](https://github.com/kaifaty/GothicAI/issues/1250): 4 step regression not confirmed by agreed criterion.** Synchronous median loading to step 4 / on `main` — 82,0 / 87,1 ms;  5,1 ms difference is less than `main` 7,9 ms (`max − min`;  3,7 ms). Ranges overlap: 81,7–85,4 / 80,5–88,4 ms. There is no steady increase in 20–55 ms, which was assumed by issue. The original 34–36 ms did not reproduce even on the old commite. The loading code in the branch does not change; the value is recorded as a property in [streaming textures](world-streaming-textures.md).

**Conditions and procedure.** Ryzen 3950X, RTX 3080, `quiet`, `t4`, 1728×1117, about 90 frames/s, `JIVAT_RT=0`, `JIVAT_CONTENT=` and `JIVAT_TEXTURES=`. Total unchanged `streaming-flythrough`, including both routes and normal clock measurements; order strictly to / main / to / main / to / main. Before step 4 — `cab057fc7` (`aa4fa4ad9c^1`), control of `main` is fixed at `12580c9f0`. For the old side, `Jivat/`, `scripts/convert/` and `scripts/engine_layers.py` are taken from the same old committ; launch scripts - from `12580c9f0`. On each side there is one binary with counters: `fb70a7611cba` / `e426b934c4df` (build cache keys); between runs there are no reassemblies. All 6 full runs ended with 0 code, no repeats or crashes in this series.

Both ready-made bases of their format have byte the same 2770 source textures.  `stress_textures.py --base … --scale 4` increased in each 2562 DDS chain: 249,8 → 3992,6 MiB; 206 chainless. Bases and derivative caches during the game - in the task folder on the local disk Ryzen. The INI test bench was temporarily set `[ENGINE] zMaxFps=90`;  `JIVAT_JUMP_PHASES=1` and catalogue were transmitted in the environment `JIVAT_TEXTURE_DUMP`. Counters, diagnostic flag and INI editing removed after series.

**Both jumps of each run.** In the first `goto`: 253 textures with a shortage, candidates with a shortage of two levels and loaded – 139, payload — 138 803 248 bytes (132,373 MiB) on all six runs. In the second `goto` after running, the shortfall, candidates, extraloads and volume are zero. Time to zero shortfall includes a diagnostic dump recorded after the timer stops sync; the empty second jump is almost just a dump record.

| Procedure | Version | Sync first race, ms | To zero one, ms | Sync second, ms | To zero second, ms |
|---|---|---:|---:|---:|---:|
| 1 | Step by step 4 | 85,4 | 2272,8 | 0,0 | 2,5 |
| 2 | main | 87,1 | 809,1 | 0,0 | 2,4 |
| 3 | Step by step 4 | 82,0 | 2212,9 | 0,0 | 2,3 |
| 4 | main | 80,5 | 754,8 | 0,0 | 2,4 |
| 5 | Step by step 4 | 81,7 | 2207,4 | 0,0 | 2,3 |
| 6 | main | 88,4 | 752,6 | 0,0 | 2,3 |

To zero deficiency after the first jump, the median improved from 2212,9 to 754,8 ms (2,93 times).

**Phase of the first leap: median [minimum]Ms.** Reading/ parsing DDS, preparing the device format, creating /upload and checking readiness are summed up by two workflows; the preparation line also includes the selection of the desired level in the main stream, the publication - the main stream. The workflows overlap, and `future::get` waits for them: you can not add all the lines like wall time. For DDS BC, there is no separate CPU pixel unpacking in RGBA: the reading area includes deconstructing the header, highlighting the buffer and reading the compressed pixel payload (`PixmapCodecDDS::loadMipTail`).

| Phase | Step by step 4 | main |
|---|---:|---:|
| Reading and debriefing DDS | 120,617 [118,629–132,072] | 133,109 [117,814–135,623] |
| Preparation of levels and format | 0,150 [0,148–0,152] | 0,159 [0,147–0,172] |
| Texture creation and upload | 19,556 [18,896–19,610] | 19,599 [18,998–21,001] |
| Checking readiness | 0,005 [0,005–0,005] | 0,005 [0,004–0,005] |
| Publication | 0,301 [0,296–0,351] | 0,377 [0,306–0,456] |
| CPU-reading-time | 46,062 [45,680–47,252] | 46,325 [45,606–47,278] |
| CPU-creation/upload | 16,682 [16,124–16,683] | 16,362 [16,140–17,495] |
| `future::get` mainstream | 78,291 [77,891–82,058] | 82,579 [76,547–85,163] |
| Running `std::async` | 2,971 [2,891–3,556] | 3,356 [2,822–3,893] |

Cost determines reading/examination and expectation of workflows. The difference in the median reading of 12,492 ms is smaller than its size on each side (13,443 / 17,809 ms), the volume is the same, the CPU time is almost the same. The creation of /upload and the publication also does not have an increase beyond the scope of the project `main`; publication is always cheaper than 0,5 ms.  Vulkan `uploadReady` returns to readiness immediately, there is no separate expectation of fence in this way. The likely source of variation is reading expectations and flow planning, not extra payload or more expensive post-step unpacking 4. The state of the file cache and the expectation of CPU were not separately fixed, so cold cache as the exact cause of the original numbers is not confirmed.

**Post-race levels.** After the first jump, all 903 records in all six dumps matched by name, type, format, size, number of meps, first resident and desired level, and residency. After the second, all 909 shared records matched; in five runs was additionally unclaimed `BLOOD1.dds` (21 824 byte  0 demand, the required −1)level, which was not created in the third `main`. For the loading and textures with demand, this difference does not apply.

**Raw data and reproduction.** Archive on Ryzen — `/mnt/shared/gothic-ai/debt-1250/`: `phase.patch`, `full-series.py`,  `results/full-{1,2,3}-{before,main}/` — `game.log`, `controller.log`, `frameprofile.csv`, reports, `run/Gothic.ini`, dumps `dump/jump-{1,2}-textures.csv`. `results/analyse-full.py` reads these catalogs, counts medians/spans, and compares dumps. Transmission with removal of local copies is performed through `rsync --checksum --remove-source-files`; journals and dams are maintained regardless of worktree.

Preliminary materials are also preserved in `results/{before-1,before-2,before-2-retry,main-1,main-2,before-phases,main-phases}/`. One preliminary old control did not complete the route beyond 300 s; his replay was cancelled. Two short profiles finished the first jump, but did not satisfy the handler of full flyby: these are preparation errors, not unsuccessful acceptance attempts. The reason for the conclusion is a new series of six complete successful runs above.
