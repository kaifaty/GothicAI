# Asset migration, conversion and base validation

Converter commands, common modules, numerical results and edits of pieces of the world. Summary - in the section ["How it works now"](asset-migration.md#how-it-works-now).

## Reading, importing and preparing caches

Use `content-convert formats` to inspect the keys. `cmake -DPRINT_BASE_IMPORT=ON -P sdk/content/native/cmake/BaseFormat.cmake` prints the reader and importer digests in that order. Without the option it prints only the reader digest.

| Decision | Key and update rule |
|---|---|
| Can the reader open the base? | Check `gothic-base` version 2 and `format_sha256` against the verified v2 reader ID or a specific historical catalogue pair in `checkIdentity`. Change the reader ID when the storage contract becomes incompatible. Validate the catalogue profile and manifest as before. Unknown layouts fail before use. |
| Can an automatic import reuse its output? | The combined fingerprint binds the ordered archive names, sizes, timestamps and hashes, relative loose file names, sizes and hashes, reader ID and `import_sha256`. The latter covers the fixed Gothic II expansion profile, output options, generated record fields and the enumerated implementation and dependency inputs. Update the input list for new dependencies. Bump `BASE_IMPORT_PROFILE` for changes in edition, selection policy, build flags affecting output or other settings outside those files. Native projections additionally bind their source fingerprint and catalogue. |
| Can derived data be reused? | World directories use the selected fingerprint and `d4-v1` with per-world validation. Change the directory revision for incompatible world preparation. [Mesh archives](world-streaming.md) use the fingerprint plus a checked packing revision. Change that revision for new packing rules. Video selection has its own source identity and `VideoFormat.cmake`. |

Implementation inputs contribute sorted pairs of basename and file digest. Moving directories while updating the source list preserves the key. Renaming a file conservatively invalidates it. If two files with the same basename exchange roles, bump the profile. Reconfigure after source moves. The fast pointer compares the importer and a metadata snapshot. As before, changes to loose bytes that preserve all observed metadata require a fresh identification. Keep the existing file verification and publication checks.

### Incremental resource compilation

Static GPM1 keeps the 36-byte vertex for both raster and ray access. The [28-byte layout comparison](../reports/engine/2026-12-30-static-vertices/README.md) records the storage savings, image tolerances and remaining GPU checks. It requires no changes to authoring or published archives.

The engine build of `content-convert` uses [ResourceCook](../Jivat/tools/prepare/resourcecook.h) to produce static GPM1 blocks. When a base archive needs rebuilding, `prepare` and `resolve` share the last mesh index under `<base cache>/resource-cook/meshes`. A valid GPA1 still takes the existing fast path. For a project containing standalone static GLBs, run either command from the project root.

```sh
python3 scripts/gothic_mod.py build-meshes content/meshes --out build/models --converter /path/to/content-convert
content-convert build-meshes content/meshes build/models
```

Use a dedicated build directory outside the sources and the distributed mod. The command processes the immediate `.glb` files in name order. Use the supported static glTF subset with embedded geometry and named materials. Converted base meshes use a separate profile with converter-specific metadata. Both paths validate the codec round trip on a miss and verify the assembled archive. The project command publishes `meshes.gpa` after verification and keeps its private cache in `.resource-cook`. Rebuilding still checks sources and assembles the archive, including eligible DDS tails from the sibling textures directory. Only GPM1 conversion is incremental here.

The SDK provides the command and input contract. The tool owns dependency resolution, compilation and the disposable cache. The game opens the existing GPA1 format and never needs the build index. Automatic runtime selection of mod archives and source-free packaging are outside this step. Existing mod overrides still use their source GLBs.

#### Material references

Each GPM1 submesh keeps its source material. The compiler extracts the uppercase texture name, including its extension, into the mesh record's sorted, unique `references`. StaticMesh resolves named slots even when their index range is empty. Unnamed colours contribute no link. The extractor runs on verified packed bytes even when reusing an older block. Identical blocks share the result. A converter supplying an extractor must leave `Input.references` empty. Neither the resolved file path nor the DDS bytes enter the mesh key. Repacking the archive can replace a texture tail while reusing geometry. An existing valid GPA1 needs no migration.

`Resources::indexMaterialMaps` resolves package records at installation of the content layers. It visits extra roots in order and then the configured content root. The last valid entry for the same case-insensitive key wins as a whole. Paths are relative to that package's `materials` directory. An absent albedo field retains the source colour texture. An explicit but unreadable albedo uses the fallback. Missing optional maps leave their channels unbound. Reloading layers drops failed texture lookups and rebuilds the index. Replacing the bytes of a successfully loaded DDS at the same path requires a fresh resource session.

For ordinary PBR materials, albedo is sRGB colour with linear coverage, DXT5nm stores tangent X in alpha and Y in green, and linear ORM stores occlusion, roughness and metalness in RGB. The manifest selects additional channel uses such as height or emission. `Material` combines these shared settings with the source alpha function, the chosen DDS format and the draw's cutout policy. A change from opaque to cutout changes the pipeline. Optional normal and ORM bindings on an ordinary movable object do not. Animation, instance parameters, mip demand, GPU bindings and pass selection stay in the renderer. The build index never creates a texture or a descriptor.

Use `content-convert --self-test` to check archive repacking and `gothic-material-texture-test` for layer precedence, recovery, pipeline identity and texture streaming. The existing `JIVAT_PACKED_MESHES=0` override selects source geometry. Material resolution also applies to that path.

#### Adding another resource type

1. Resolve the project's logical names and assemble `ResourceCook::Input` records. A higher package priority wins. Two definitions at the same priority are an error. The mesh command takes one directory of already selected files and uses the UTF-8 filename as its local ID.
2. Supply canonical options, tool revision, schema and target profile. List byte-affecting inputs under `dependencies` and late-bound names under `references`. Only dependencies require a local record. They are sorted and evaluated before the consumer. Runtime references may point to other packages.
3. Call `ResourceCook::build` with a dedicated cache directory and a deterministic converter. For example, a clip compiler can read a previously compiled skeleton through `partial.read("rig")` when `"rig"` is a declared dependency. Include any identity baked into the output in the options. Do not derive bytes from the absolute path, timestamp, priority, undeclared inputs or late-bound references.
4. The key hashes length-prefixed type, tool, schema, options, profile, source SHA-256 and ordered dependency IDs with their output digests. A change that produces identical dependency bytes need not invalidate its consumers. Bump the tool revision for changed cooking rules and the schema for changed encodings. Incompatible GPA readers also require a new packing revision.

The returned report maps each ID to `hit`, `shared`, `new`, `source`, `dependencies`, `options`, `version`, `profile` or `damaged`. The converter prints per-type counters and rebuild reasons such as `miss_source=1` to stderr. Logical byte totals include aliases. Times cover source reads, lookup and conversion, excluding archive assembly.

#### Cache layout and recovery

`manifest.bin` contains a length-prefixed `resource-cook-1` tag, profile, record count and records sorted by ID. Every number is unsigned little-endian 32-bit. Strings carry a byte count and lists an element count. Records contain ID, type, tool, schema, options, source hash, build key, output digest, size, dependencies and references. The final 64 lowercase hexadecimal characters are the SHA-256 of all preceding bytes. The digest addresses one whole file at `blocks/<digest>` from offset zero. Limits are 64 MiB per index, 256 MiB per source or block, 4096 bytes per string, 100000 records or list entries and 128 dependency levels.

Writers hold the cache lock through validation and atomic replacement of the manifest. A failed build can leave unreferenced blocks, but the prior index stays readable. Snapshots retain their index and read immutable blocks by digest. Old blocks remain available until the cache is cleaned offline with no readers or writers. A corrupt index forces a fresh build. A corrupt referenced block is rejected on read and regenerated at the next build. The cache and the verified runtime archive are separate publication units.

Run `content-convert --self-test` for graph invalidation, relocation, concurrent writers, interrupted publication, malformed data and BaseStore archive repair. For a project, repeat the command above, compare archive bytes and check that the second report shows `converted=0`.

### Animation pose archives

The [pose codec comparison](../reports/engine/2026-12-30-animation-codecs/README.md) explains why the runtime keeps decoded float32 poses in JCA1. Compact keys reduce storage but cost more CPU during playback. The offline experiment adds no dependency to the converter or player.

The engine converter prepares `<base cache>/animations/<fingerprint>.jca` alongside the mesh archive. Run `content-convert resolve <game>` to prepare a missing archive. Run `content-convert prepare <full base>` to verify every block and repair damaged data. [ClipCook](../Jivat/tools/prepare/clipcook.cpp) keys each MAN record on its JSON and the digest of its binary sibling. The offline cache under `resource-cook/animations` can reuse unchanged records across bases.

JCA1 keeps the existing seven float32 values per sample. Blocks are contiguous in MAN key order. The trailing index stores the base fingerprint, sorted keys, names, layers, frame counts, frame rates, node indices, root positions and a SHA-256 per block. Each block contains exactly one sample per frame and indexed node. The footer stores the index length, its SHA-256 and the tag `JCA1`. The reader bounds the index to 64 MiB, each pose block to 256 MiB and the library to 100,000 clips. Opening a generation reads the footer and index. The model script still supplies transitions, aliases and events, so the logical clock and root travel can run without pose reads. Clips with no bones retain their timing.

Visible layers request the current clip and its next transition. One worker verifies each requested block and shares its sample array between consumers. Cold layers retain the previous pose until the next sample at the current clock time. The 8 MiB sample budget includes live references across world changes. Unpinned entries are evicted in least recently used order. Requests retry when pins prevent allocation. A bad block fails for the current generation. Changing the world or content set discards pending publications. An absent or invalid index leaves the source reader available. To use it explicitly, omit the derived archive when launching directly against a prepared base. Mod records and retargeted clips keep their existing precedence and storage.

When drawing a bow or crossbow, the solver requests the run and walk transitions into aim, the aim and shot clips and the reload. Direct equips use the same requests when entering a physical fighting stance. These hints use the existing asynchronous queue and sample budget. They do not delay input or guarantee residency.

Drawing a melee weapon or entering a physical fighting stance requests standing and running attacks and the possible parries. This also covers direct equips. Only the actual block chooses a random variant. A physical attack needs the hand trajectory before it can start. Player input retains one cold strike for up to the tap threshold (200 ms), including retries under temporary memory pressure. A new command, an interruption or a change of world, actor, weapon or target cancels it. Damage windows start only after the pose is ready. Logical actors continue to use event times. When a block fails or cannot fit, bones without an available driver return to the bind pose and other layers keep moving.

With `JIVAT_LOADPROBE=1`, distinguish the first available sample block from the first reported pose change (`npc_pose`) and the first NPC skeleton published after successful layer sampling (`npc_sampled_pose`). The last marker excludes pending reads, fallback poses, retargeted rigs and sidecar animation. These process-wide milestones can belong to different actors. None measures display latency.

Check with `content-convert --self-test`, the animation, skeleton and pose contracts, then `hero-walk-startstop`, `melee-parry` and [fixed parries](../scripts/bench/melee-parry-fixed.bench). With `JIVAT_LOADPROBE=1`, compare `[animation-cache]` index bytes, reads, first pose latency, failed requests and lock contention. Its `peak_bytes` covers the decoded base samples subject to the 8 MiB budget.

The `[loadprobe-owner]` line for `animation_cpu` reports current `bytes` and the largest simultaneous `peak_bytes` since resource initialization. It includes published animation libraries, their scripts, root tracks and owned poses, the archive index, live sample leases and estimated cache entry and queue storage. Updating these counters on growth avoids scanning libraries every frame. The estimate excludes separate glTF retargeting sources, allocator overhead, temporary reader buffers, skeletons and GPU allocations. The `session_end` marker ends world loading. Use `stream_warm_5s` during play and `resources_shutdown` for the final snapshot before resource destruction. See [the fixed combat comparison](../reports/engine/2026-12-31-prepared-resources/README.md#animation-memory).

### Prepared skeletons and skins

The engine build of `content-convert resolve <game>` creates `skins/<base fingerprint>.jsa2` in the base cache. Direct launches can omit this derivative. Run `content-convert prepare <full base>` to verify every payload and rebuild a damaged archive. The converter stages and checks the replacement before switching generations. A running reader keeps its file open. A missing or damaged native record falls back to the source loader. Indexed package overrides and rigid GLB replacements still take precedence.

[SkinCook](../Jivat/tools/prepare/skincook.cpp) uses the model catalog and keys each record on the JSON, its binary sibling and the format revision. The compiler splits MDL into a rig and a dependent mesh. A same-name MDH supplies the dependency for MDM when present. Its digest participates in the mesh key. JSA2 stores contiguous blocks and a trailing index with the base fingerprint, keys, sizes and SHA-256 digests. The footer stores the index digest, length and magic. The index is limited to 16 MiB and read once. Each block is checked on demand.

* JSR1 preserves the original node order used by JCA1, names including equipment sockets, parent indices, local transforms, root offset, bounds, bind and inverse bind matrices and detected roles. The ordered hierarchy and local pose determine the compatibility fingerprint. A MAN track uses original indices within its base. It has no separate rig signature.
* SKB1 stores draw ranges, material references, texel densities, meshlets, both index streams, skin weights, local positions, source vertex IDs, bounds and named rigid attachments. It uses little-endian 32-bit floats and the current packed vertex layout. Bump the compiler schema and archive revision when changing this layout. No device handle crosses the file boundary.
* A separate equipment MDM may lack a target hierarchy. The compiler checks all four indices against the engine limit. The visual checks the selected palette again when equipping or changing skeleton. Only a known binding can verify bone order. A character can also use its package's explicit render rig. Selection, pose, animation overlays, dynamic retargeting, attachment matching, physics shapes, material and GPU resource creation stay in the game.

For an authored skinned GLB, run `content-convert build-skin hero.glb hero.jsk`. Set the existing `glb` field of the `HERO` entry in `meshes/meshes.json` to `hero.jsk`. Keep the logical visual name `HERO.GLB`. JSK1 contains the rig, mesh and embedded float32 clips with one SHA-256. It opens without the GLB and with no attribute conversion or skin packing. Rebuild it explicitly after editing the source. Point the entry back to the GLB for authoring. Remove the override and reload content to restore the base selection. JSK1 covers one skinned model up to 512 MiB. It does not replace static meshes, head morphs or external animation libraries.

`Resources` shares a published prototype by visual name. Characters own their poses, equipment and mutable draw buffers. A world reset releases decoded rig tables. The ordinary resource cache retains published prototypes until a content reset. Use `JIVAT_LOADPROBE=1` to check `[skin-cache]` selections. Run `content-convert --self-test`, `gothic-protomesh-contract`, `gothic-gltf-skin-test` and the UNIX `gothic-mesh-gltf-test`. Compare the side views of the weapon hand in `melee-parry` and check armour changes.

### Prepared morphs

[SkinCook](../Jivat/tools/prepare/skincook.cpp) also compiles each base MMB into a [JMP1 block](../Jivat/common/graphics/mesh/morphblock.cpp) in JSA2. The archive has a separate filename so old tools can use the original JSA1 cache. Rebuild with the same converter as the game. A direct launch without JSA2 uses the catalog. An indexed package override takes priority and uses the source path. No new runtime switch is needed.

Keep a model's geometry and channels together. Vertex numbers refer to the original positions before packing. Every wedge on a material or UV seam inherits that position's delta. Changing the topology, material layout, vertex order or channel samples requires rebuilding the block. The topology digest covers the canonical MMB identifier and packed geometry, including the source mapping. A channel carries its name, layer, frame counts, timing, fades, movement bounds and strengths for speech. Supply one delta per listed source position per frame. A missing optional channel contributes no displacement. A model without channels needs no morph buffers. Use the existing names and layers for speech, blinking and bow animations.

The reader checks the digest, dimensions, finite bounds and signed sample indices before upload. A dense row of int32 indices per channel addresses float4 deltas in frame order. The converter uses meshoptimizer to store the float4 stream losslessly. The reader decodes it directly into the upload array. A value of -1 leaves that vertex unchanged. MMS and MMB refer to the same prototype. The prototype owns the two GPU buffers and immutable channel metadata. The visual owns the current phase, weights, speech input and skeletal pose. Replacing a head binds the new model's tables. World reset cancels outstanding reads before publication. A cancelled request can retry. Published prototypes remain in the resource cache across world changes. A full package reload drops cached MMB prototypes once the previous session has ended. A data-only reload keeps live models. Temporary CPU arrays expire after upload. Generated cloth and package models can still build their own mappings.

Run `content-convert --self-test` and `gothic-protomesh-contract`. With `JIVAT_LOADPROBE=1`, check `[morph-cache]` for the expected identifier, channel count and upload sizes. Compare a spoken line, blink, rest and bow draw with a source run.

#### Morph storage decision (#3305)

The Gothic II catalog at base `c946f567302f` contains 61 MMB records with 255 source channels and 26 extra bow channels. The following figures cover the morph payloads only. The index and other kinds of models are excluded.

| Representation | Payload bytes | First sweep peak heap bytes | Allocations on a repeat sweep |
| --- | ---: | ---: | ---: |
| Source JSON and binary | 4,057,101 | 3,733,856 | 958,108 |
| Prepared with raw float4 | 5,697,482 | 4,018,224 | 3,407 |
| Prepared with lossless float4 | 2,755,014 | 2,658,368 | 3,407 |

The CPU probe read each model and constructed a headless prototype, kept all 61 alive, then released them. It counted usable sizes of C++ allocations on that thread, excluding the open archive, device and driver. File requests dropped from 122 to 61 per sweep. The first read of one small model can still cost more memory. For example, HUM_HEAD_BALD peaked at 196,816 bytes versus 171,904 from source. The morph buffers for the entire corpus hold 4,659,808 bytes, excluding driver overhead. The 60 animated models each need two uploads.

Keep dense indices. Aligned sparse pairs of uint32 slot and int32 sample, including 8-byte channel ranges and 16-byte row alignment, took 309,536 bytes versus 364,800 dense. They saved 55,264 bytes but required filling and scattering into the same dense GPU layout. In a CPU microbenchmark (13 batches of 40 copies), median expansion took 15.03 µs for all models versus 3.87 µs for a direct copy. The shader and mixing cost stay independent of the disk codec.

The probe compared 1,532,672 displacements against the source mapping, including meshlet padding. It covered neutral, individual and combined layers, transitions and extreme weights. The maximum error was zero against a 0.0001 cm tolerance for all positions including lips, eyelids and seams. To check motion, record `DIA_Addon_Xardas_Hello_14_00` on Xardas with audio loopback at 48 kHz, trigger `R_EYESBLINK` after the line and fire two arrows with `ItRw_Bow_L_01`. Compare the speech clock and mouth inputs at 30 Hz, allow at most one frame of timing difference and check the return to rest.

### Transition and rollback

Use an explicit compatible base or fingerprint for offline reads. Existing v2 data can lack the importer field. An automatic preparation from the originals with this converter needs a matching importer field and may create a new fingerprint on the first run. Use a separate cache for migration, retain the previous base, tools and lock, and compare the [baseline](../reports/engine/2026-12-28-import-baseline/README.md) before publishing. To roll back, reselect the previous tools, cache and pin. Never edit stored digests to make a mismatch pass.

The release lock binds one particular base and tool set. `world_lock.py --build-format` checks the reader ID. It does not certify a new importer or replace the signed restore proof. Check the existing pin separately from a new import. Run `gothic-base-store-contract`, the engine build of `content-convert --self-test` and the cache tests in `scripts/tests/test_ryzen.py` for selection, relocation and isolated recooking.

## Launcher import

Run `gothic-launcher prepare DIR` for Gothic II or a ready SDK package. Select a provider explicitly with
`gothic-launcher prepare DIR --game gothic2`. The underlying command is
`content-convert resolve DIR [--game gothic1|gothic2|gothic3]`. It accepts a single source per invocation.
Use separate invocations for separate installations. The launcher passes the configured repository’s authored `server/src/gothic_ai/gamedata` to Gothic II imports when present. The launcher’s game profile for play is independent of this option.

- `resolve-base` selects the combined Gothic II base. `resolve-videos` selects the independent video cache.
  `resolve` projects the native base and prepares world caches plus packed meshes in the engine build.
  A nonempty `JIVAT_BASE` or fingerprint keeps the existing ready selection. An empty
  `JIVAT_VIDEOS_FINGERPRINT` disables video preparation in `resolve`.
- On a cache miss the [coordinator](../scripts/convert/provider.cpp) starts the sibling
  `gothic2-import base DIR STAGE` or `gothic2-import videos DIR STAGE`. BaseStore holds the part lock,
  validates metadata and payloads against the installation and publishes the completed directory by rename.
  A failed video import warns in `resolve` and fails in `resolve-videos`.
- A ready `manifest.json` bypasses provider execution. Keep `content-validate.py` beside the converter
  and Python 3 on PATH for SDK packages. Validation uses the [SDK rules](../sdk/content/README.md).
  Gothic II combined packages additionally require their loss report, base inventory and matching videos.
  Author packages return their validated directory. Loading an author game still requires its game adapter.

### Migrate a Gothic II installation

Keep the previous tools, native base, cache, mod versions and a copy of your saves until you have
loaded a copied save and checked its inventory. In a fresh POSIX shell, set `GAME_ROOT` and
`TOOLS_ROOT` to the unpacked roots of the matching Linux game and tools archives, `INSTALL` to
your installation and `NEW_CACHE` to an unused directory. Use absolute paths. Explicitly select
the shipped AI data so that the import also includes it outside the game directory.

```sh
set -e
unset JIVAT_BASE JIVAT_BASE_FINGERPRINT JIVAT_VIDEOS_FINGERPRINT
export PATH="${TOOLS_ROOT:?}/Jivat/build/jivat:$PATH"
export GOTHIC_AI_GAMEDATA="${GAME_ROOT:?}/server/src/gothic_ai/gamedata"
test -s "$GOTHIC_AI_GAMEDATA/characters.json"
export JIVAT_BASE_CACHE="${NEW_CACHE:?}" JIVAT_BASE_STORE=''
mkdir "$NEW_CACHE"
content-convert formats
content-convert resolve-base "$INSTALL"
native=$(content-convert resolve "$INSTALL" --game gothic2)
videos=$(content-convert resolve-videos "$INSTALL")
printf '%s\n' "$native" "$videos"
```

Record both paths and their final directory names (fingerprints). Check that all three selections
return the same paths on a second run before switching
the game to `JIVAT_BASE="$native"` and `JIVAT_VIDEOS_FINGERPRINT="${videos##*/}"` with that cache.
Use the combined base only for tools that require the original programs. If import or loading fails,
stop the game, restore the previous tools, mods and cache settings, unset `JIVAT_BASE_FINGERPRINT`
and point `JIVAT_BASE` at the previous native directory. Restore the previous video fingerprint or
set it to an empty string to disable video. Keep the failed import separate for diagnosis.

For recovery without an installation see the [NAS and cache procedure](../reports/engine/2026-12-29-import-migration/README.md#recovery).

### Provider process contract

Use trusted sibling executables only. On Windows append `.exe`. Progress goes to stderr.
Exit zero after closing all output files and print one UTF-8 JSON object on stdout, at most 64 KiB.
For example, a Gothic I provider would return
`{"schema":1,"game":"gothic1","kind":"package","status":"complete"}`.
Use the requested game and kind. A diagnostic result uses `"status":"diagnostic"` and cannot be published.
The coordinator returns only the selected path on stdout, exits 1 on execution or validation failures and 2 for usage errors.

The Gothic I and III interfaces are tested with synthetic providers. The standalone Gothic I sample can also be installed beside the coordinator.
Automatic CLI detection uses the ZenGin edition markers or a root `Gothic3.exe`. Mixed executable markers fail.
`gothic1-import package DIR STAGE` and `gothic3-import package DIR STAGE` receive an existing empty directory.
Include `report.json` with the completion fields as a hashed resource. Validated packages are published
under `packages/GAME/MANIFEST_SHA256` in the base cache. Concurrent producers may share only a validated winner.
Pass the resulting directory directly to avoid another import. Separate video selection is specific to Gothic II.

Run `python3 scripts/tests/test_content_package.py /path/to/content-convert` on Linux with pytest installed
for Unicode paths, concurrent calls, interrupted imports, incompatible results and ready packages.
For Gothic II compare a fresh import, repeated selection and a ready package using separate empty caches.
Check `resolve-videos` independently and exercise `prepare` with the engine tools.

## Gothic I Old Camp sample

[The standalone importer](../converters/gothic1/) reads one linked sample from the Russian Steam
Classic edition identified in the [source inventory](../reports/engine/2026-12-28-gothic1-sources/README.md).
It requires CMake 3.21+, C and C++20 compilers. Python 3 is only needed for the offline check.
Build from a checkout containing `converters/gothic1`, `converters/zengin` and `sdk/content`.
Use a private, new output directory. Converted content includes original dialogue.

```sh
set -e
cmake -S converters/gothic1 -B build/gothic1 -DCMAKE_BUILD_TYPE=Release
cmake --build build/gothic1 --target gothic1-import
mkdir "$OUTPUT"
build/gothic1/gothic1-import package "$INSTALL" "$OUTPUT"
python3 -I converters/gothic1/check.py "$OUTPUT"
```

The final command needs only the transferred package, the checker and `sdk/content/validate.py` in
the same relative layout. It follows the two SDK instances to their templates and checks the links
and the stock quest outcomes. See the [payload mapping](../sdk/content/mapping.md#the-gothic-i-sample).
For coordinator use, put the executable beside `content-convert` and `content-validate.py`, unset
Gothic II base overrides and run `content-convert resolve "$INSTALL" --game gothic1`. Reuse the
returned directory to bypass conversion. Omit the provider to disable import.

### Verification and limitations

- [Profile selection](../converters/zengin/profile.cpp) must detect Gothic I. The importer checks
  the two compiled script and dialogue digests and ten stock world, mesh, animation and texture
  archives. It mounts those archives by folded filename in a new VFS with ZenGin's newer-file
  precedence. Other archives, loose overrides and mods are outside the sample. Unknown source
  pairs and changed selected archives fail. This profile does not assume Gothic II class layouts.
- On Linux the isolated build had no engine sources. Automatic selection, explicit selection and
  a relocated input produced the same package. A Gothic II installation and a Gothic I tree with
  the Gothic II animation archive were both rejected. A moved package passed the offline check.
- The sample contains 56 world triangles, 10 object positions and a 48-triangle item. The actor
  has one startup placement, four ordered activities and two connected routine destinations.
  The clip binds 34 tracks to 34 nodes over 50 frames at 25 fps. Texture dimensions and audio
  names are references only. The package omits texture pixels, speech, animation events and
  runtime selection of overlays.
- The script check covers the prior-conversation gate, three responses, 16 direct output calls
  and 12 combinations of task state, elapsed days and item availability. It extracts direct effects
  from the stock handlers. It does not execute the game, simulate combat, apply log updates or
  reproduce every branch. The completion report refers to this sample. Use the separate [coverage audit](#gothic-i-coverage-audit) to inspect the rest of the installation.

## Gothic I coverage audit

Build the [same standalone importer](#gothic-i-old-camp-sample). The optional audit requires
Python 3.9+ and the Russian Steam Classic profile. Use a new directory outside the installation,
the package cache and the source tree. Keep it private, including its logs.

```sh
set -e
python3 -I converters/gothic1/full.py import build/gothic1/gothic1-import "$INSTALL" "$AUDIT" || test "$?" = 2
python3 -I converters/gothic1/full.py sources "$INSTALL" "$AUDIT"
python3 -I converters/gothic1/full.py check "$AUDIT"
python3 -I converters/gothic1/full.py select "$AUDIT" "$KEY"
```

Import first verifies the pinned sample, then scans the runtime VDF winners and loose work tree
without mods. It writes the SDK payloads and a private index under `base/`. The diagnostic
exit is 2 with `ready=false` and an `audit.json`. Errors can leave a partial directory. Retry
in a new one. There is no root package manifest, cache update or change to the sample provider.
Omit the audit command to disable it.

Run `sources` against the same unmodified installation after import. It first repeats
the offline check. It then verifies archive hashes, walks the VDF file tables and loose
work tree, and compares selected basenames by family in both directions. It counts
a compiled texture or dialogue library once. DirectMusic styles and banks are inputs
to segment conversion. Loose files are matched by name, not authenticated by this
check. Keep the installation unchanged throughout.

The command checks output location offsets, dialogue blocks, voice bindings, program
symbol indices, scene placements, waypoints and route endpoints against the indexes. It fails on an unaccounted
loss, including an omitted category, dangling link, missing payload or an allegedly
absent name found in the relevant namespace. Success reports `selected` files and
`absent` source requests. It does not suppress diagnostics, prove runtime behavior
or change `ready`. Only `import` and `sources` require the installation.

The Classic reader accepts an idle dialogue camera preset in save layout only under the
dedicated preset name. It rejects active playback and save archives in the world reader.
It decodes version-zero lens flares and checks placement references by index and name.
The [index mapping](../sdk/content/mapping.md#gothic-i-diagnostic-index) describes
fallbacks, source locations and non-game inputs. Built-in global effects keep their
operation names. Particle references require matching particle definitions.

The import and offline check print `missingBindings` with request and distinct-name
counts per extension and waypoint group. `particleEffect` counts unresolved
effect definitions separately, including names with file extensions. A texture
with the same stem does not establish a particle definition. `worldStartup` follows direct calls from
the imported worlds' startup functions, including guarded calls. Routine requests
are counted separately. Within `routine.byAssignment`, `startupNpc` takes
precedence when a direct spawn in that graph names an NPC with a matching
unconditional daily routine assignment. `otherNpc` has a direct assignment
but no such spawn. `noDirectOwner` lacks either kind of assignment. These
groups count requests once even for shared routines. Distinct names may overlap.

When a literal routine change matches a missing request, `routine.byExchange`
counts it separately from daily assignments. The two breakdowns can overlap.
The checker matches a linked NPC with one unconditional ID assignment and a
literal routine name to a routine in the same program. It recognizes direct
exchanges and the Classic helper that forwards both arguments.

Each matching request counts once, with `worldStartup` taking precedence over
`dialogue`, then `other`. The dialogue graph starts at information handlers
and follows direct calls and explicit response choices. It includes guarded
calls without evaluating their conditions.

For a direct exchange on `SELF`, the checker uses the NPC assigned to the
dialogue. A choice belongs to the dialogue named by the first argument of
its registration. Both bindings use linked symbol indices in the same program.
Only the NPC's own ID supplies the final part of the routine name. Conflicting
owners, conditional speaker assignments and a preceding write to `SELF`
prevent attribution. Computed names remain unresolved.

A shared helper can inherit the speaker for the first event of a stage.
The checker follows one direct, argument-free call from a dialogue callback.
The caller must first assign a literal to the linked stage variable. Only
queued speech, movement to an NPC and dialogue termination may accompany
the assignment. The helper must test that variable for equality, optionally
excluding previous stages. All matching callers must agree on one speaker.
Unknown stages and ambiguous callbacks remain unresolved.

`missingBindings.speakerExchanges` counts matched calls, distinct actors and
distinct target routines, including routines with valid destinations. The
optional group describes static coverage. When the first exchange in a
shared helper stage resolves through the speaker, `stages` lists the script,
guard and resolved assignments under that same guard. Each assignment
records the instruction address, actor and routine. Repeated assignments
remain in script order. A stage without a resolved speaker exchange is
omitted. Compare the last assignment per actor with a subsequent save.
Neither a static path nor its absence proves what the client executes.

Routine changes, inheritance and indirect spawns can affect runtime use.
`outsideStartupGraph` does not prove that code is unused.
An interrupted script pass can leave a loss with an unknown source. The private
audit retains each occurrence even if the same name is requested several times.

For a routine key, `select` returns the effective schedule and its waypoint
records. For a startup rule with corrected NPC insertions it returns the rule
and its waypoint records. The Classic importer repairs four misspelled names
across five routine calls and two NPC insertions. It matches the SHA-256
of the script key and entire
original event, including the guard, hours, address and argument list. A changed
call gets no edit. The request must be unresolved, the replacement unique
across waypoint names and linked to another point in the main world. Both
program and network payloads must be present. No nearest-name search runs.

At the end of one ritual, the second speaker restores their own schedule
twice. The importer redirects the explicit duplicate to the ritual leader.
It matches a SHA-256 over the helper key, all original events and the ordered
resolved assignments. A different speaker, changed event or missing target
routine prevents the edit. The projected lookup, local assignment and exchange
agree. The exchange retains the original actor in `requestedActor`. For this
rule, `select` includes the directly linked NPCs and routine. Stage summaries
use the corrected assignments.

New imports record `routineCorrections`, `spawnCorrections` and
`exchangeCorrections` in `audit.json`. Check recomputes the three lists and
prints their total as `correctedCalls`. Older audits still verify against their
original inventory and receive the same corrections at query time. Read
`base/catalog.jsonl` directly for the unmodified schedule. The graph hash,
loss counts and Classic log comparison describe the original requests.
These edits do not change the installation, program bytes or playable sample.

A missing NPC spawn point can link to a single verified destination in the same
world when every routine entry agrees. The importer also recognizes a literal
routine assignment followed by simple inventory setup. It rejects uncertain item
constructors and equipment changes that could run equip or unequip callbacks. The original
spawn argument stays in the event. The offline check verifies the destination's
world, type and link.

Copy the output, checker scripts and SDK validator to repeat the last two commands offline.
Check reads every payload, compares its SHA-256 with the inventory and retries the three
sample queries. Success means the diagnostics are reproducible. It does not certify completeness.
Compare the `graph` fields of independent imports for identical keys, kinds and ordered links.

Use a key from `base/catalog.jsonl` for `select`. Items follow model, material and texture
links. Clips follow a checksum and track-compatible hierarchy and their own events. Quest
states follow their writers, owning dialogues, conditions, response handlers, direct helper
references, actors, items and voiced lines. Other dialogues of an actor and the internals of
shared helpers are outside this projection. Except for added waypoint destinations, records keep their original links and
paths relative to `base/`. Shared files can contain additional records. See the
[coverage and limitations](../reports/engine/2026-12-30-gothic1-coverage/README.md).

The Classic quest check compares the 16 standalone sample lines and the three
additional repayment outputs with the selected records. For the latter it
reads the original block positions in the converted dialogue library and checks
the handler's speakers, order, inventory guards and state assignment. All 19
blocks must link to their corresponding speech records. The symbol index and
block positions apply only to the sample's fixed program and library.

### Missing resource consumers

Run this optional command on a private audit with the standalone executable.
Write the result outside the audit directory. It contains original identifiers.

```sh
python3 -I converters/gothic1/full.py usage build/gothic1/gothic1-import "$AUDIT" > "$AUDIT.usage.json"
```

The command verifies the inventory first. It accepts the pinned Classic game and
sound program records. The SDK VM executes four lock outcomes and reads a quest
document twice through the item's state callback. A synthetic hero supplies the
actor context. Document rendering, journal updates, screen output and spawns
are stubbed. Sound playback is intercepted at the script boundary. A second VM
runs the requested sound constructors to recover the actual filenames.

- `cases` lists all intercepted sound requests, including available files.
- `files` groups the audit's missing script resources by filename and keeps their
  source definitions. `calls` records a VM request for the matching symbol and file.
- `references` covers direct catalog links, animation sound events, literal effect
  sounds, placed sources, pickups, particles and candidate zone themes. A
  `variantOf` entry is a conditional lookup. Follow consecutive numbered
  definitions even when an earlier definition names a missing WAV. Stop at a
  gap in the definitions. Ground material selection and dynamic names are
  outside this pass.
- `materialTextures` groups missing texture filenames by material key.
  Each material lists its recorded fallback key and maps each direct owner
  to the catalog rows linking to that owner. An empty list means no recorded
  incoming links. Runtime name lookups can still select the model. A skin
  listed by an animation script need not be active in the world.
- `audioSites` maps missing filenames to literal `SND_PLAY`, `SND_PLAY3D`
  and `AI_OUTPUT` calls through sound definitions and linked output blocks.
  Each entry retains the script, bytecode offset, guard and definition or
  block key. Computed arguments are outside this search. The VM cases can
  still demonstrate a request with a computed argument.
- `voiceTables` checks missing WAVs whose names match numbered SVM sound
  definitions. For each voice it lists explicit NPC voice assignments, direct
  speech table entries and how many entries link through output units to audio.
  Each candidate records whether the suffix exists as a speech field, whether
  the full symbol has an output unit and where speech helpers receive a matching
  literal. Sites retain the original token including any dollar prefix. These
  comparisons do not infer the speaker at a call site. The probe rejects inherited,
  conditional or repeated assignments in the selected speech tables.

An empty list means no evidence in these checks. The command does not run the game
client, establish quest reachability, load the requested audio or change readiness.
Omit `usage` to skip this step.

### Classic client warnings

The importer checks literal particle shape meshes, sprite textures, trail
textures and mark textures. Empty assignments add no dependency.
Reimport into a new directory to include these links and diagnostics. Older
catalogs retain the assignments but may lack the corresponding losses.

To compare a private Classic zSpy log with a verified audit of the same installation,
run the following command. Keep the log and output outside the audit and Git.

```sh
python3 -I converters/gothic1/full.py client "$AUDIT" "$ZSPY_LOG" > "$AUDIT.client.json"
```

The command reads Windows-1251 logs and recognizes specific English Classic
loader and movement diagnostics. Each group lists one-based log line numbers.

- `spawns` matches NPC and waypoint names to literal unresolved spawn sites.
- `routes` groups movement failures by NPC and requested waypoint. Only a
  direct daily routine assignment in the same program and a recorded missing
  waypoint in that routine yield candidate sites. The activity and four clock
  arguments come from each matching literal schedule entry. Session timestamps
  cannot distinguish morning and evening requests. An empty list of sites
  leaves the warning unmatched. A failed route does not imply zero movement.
- `meshes` combines mesh and progressive mesh warnings for the same bare 3DS
  name. Candidate sites are particle shapes and item visuals with a missing
  MRM binding in that script.
- `waves` and `models` record failed WAV and MDS loads. An unknown sound symbol
  or a line mentioning a file does not establish a failed lookup.
  When a missing WAV matches `audioSites`, the wave's `sites` lists those
  candidates. The optional `effects` list traces a failed WAV through each
  directly matching sound definition to literal visual effect and emitter
  key `SFXID` assignments. Use `usage` for numbered variants. Multiple
  assignments can share one file. A loader warning alone cannot identify
  the active effect, charge level or call.
- `textures` and `music` record explicit substitutions of a default texture or
  music segment. These four file lists retain all missing script bindings for
  the filename. A warning can have no matching source. For matching missing
  material textures, `materials` lists the material keys separately from
  particle assignments.
- `defaultTextureFailures` records the logical filename and one-based line
  of each fatal default texture lookup. This is separate from requests
  that triggered substitution. It does not identify a script or prove
  that a replacement was loaded.

For texture and music warnings, `sites` also searches literal particle visual,
trail, mark and theme file assignments, including scripts without a loss.
Each site gives the script, bytecode offset and field. `reported` means the
audit recorded a missing binding for that script and filename. It cannot
distinguish multiple assignments of the same name within one script.

`defaultCandidate` is the catalog key for the standard texture (compiled
before source) or default segment, or null without an available payload.
`scriptLinksDefault` checks the script's direct links only. Another field
may account for that link. Neither the warning nor the link identifies
the bytes used by Classic or proves equivalent playback or rendering.

For missing literal particle textures and music segments, new imports link
the verified default and record `fallbackTextureCandidate` or
`fallbackSegmentCandidate` on the assignment. Music requires a direct,
unindexed `C_MUSICTHEME.FILE` assignment ending in `.SGT`. The offline
check requires the original missing binding, a direct link and the matching
default payload. The client comparison copies the annotation to the matching
site only. Older catalogs and imports without a verified default receive no
inferred site link. The original request and diagnostic remain. This
metadata does not change rendering or playback.

Repeated warnings do not identify which instruction ran. Verify log provenance
and separate ordinary play, triggered events and direct console commands. A
failed lookup during a direct command cannot establish that normal gameplay
uses that resource. Other messages are ignored. A log without supported failures
raises an error. This optional comparison never changes readiness.

## Gothic I development package

The [package builder](../converters/gothic1/package.py) projects the private
[coverage audit](#gothic-i-coverage-audit) into a standalone Mod Kit game.
Run it explicitly for Russian Steam Classic. Use a dedicated private destination
outside the installation, the audit and the launcher's ready cache. Omit the
command to skip it. The importer builds [separately](#gothic-i-old-camp-sample).

```sh
set -eu
umask 077
work=$(mktemp -d)
for n in 1 2; do
  audit="$work/audit$n"
  python3 -I converters/gothic1/full.py import "$TOOL" "$INSTALL" "$audit" || test "$?" = 2
  python3 -I converters/gothic1/package.py build "$INSTALL" "$audit" "$work/dev" > "$work/report$n.json"
  game="$work/dev/$(cat "$work/dev/current")"
  python3 -I converters/gothic1/package.py check "$game"
  python3 -I sdk/content/validate.py "$game"
  python3 scripts/gothic_mod.py validate "$game"
  python3 scripts/gothic_mod.py check "$game"
  if test "$n" = 1; then first="$game"; else diff -r "$first" "$game"; fi
done
```

Set `TOOL` to the standalone `gothic1-import` executable, `INSTALL` to the
installation and `GOTHIC_MOD_RUNNER` to the client build's `gothic-mod-runner`.
Exit 2 from the audit means the catalog is diagnostic. The builder repeats the
source and index checks, compares the readback with the private report and
requires a reviewed key and link digest. The output report assigns a use or
exclusion to every category, with found, written and reread counts. Unknown
categories stop publication. Keep the audits, reports and generations private.

The development directory uses the client's 32-character generation pointer.
Only a validated generation can replace `current`. Previous generations remain
available. Use a fresh destination for a different profile. The strict offline
check needs just Python and a copy of `package.py`. It accepts only the three
canonical files for this version, including a world digest pinned in the reader.
Renaming source bytes or rewriting the package's own checksums cannot authorize
a different payload. Review changes against the original installation before
versioning a new projection.

- `manifest.json` declares SDK content schema 1, the Steam Classic RU profile,
  language, coordinate basis, resource codecs and hashes. It keeps `ready=false`.
- `mod.json` declares game `gothic1`, Mod Kit v4, a state version and no other
  game dependencies. The client loads the data through `ModHost::loadGamePackage`.
- `worlds.json` carries world IDs, namespaced by game, and world-local waypoint
  names, positions, directions, free-point flags and adjacency lists. The X axis
  follows the Old Camp SDK sample. Each source edge appears once in its original
  orientation. The reader verifies these lists. The current RPG loader reads the
  points but ignores their links.

### Limitations

This package supports data loading. It has no playable terrain, hero model or
campaign logic. The remaining scene, rule and media records stay in the private
audit until their consumers are available. No archive, source program, catalog
or compatibility loader ships in the generation. The generic SDK validator
checks interchange structure only. Run the profile check before using a copy.

### Development package verification, 2 January 2027

The full Linux import reproduced 119,666 keys, 144,487 links and 416 unresolved
requests from the [Windows audit](../reports/engine/2026-12-30-gothic1-coverage/README.md#stock-installation-comparison-2-january-2027).
The two raw graphs have different diagnostic ordinals. All 183 differing material
bindings matched by model, material properties and texture with multiplicity.
Two identical dialogue blocks exchanged the unqualified lookup key. Their text,
audio and per-block bindings matched. The builder accepts both reviewed audit
digests. Future material and dialogue consumers must use stable identities
independent of attachment iteration and equal-name sort order.

Projecting both platforms' world indexes produced identical bytes for five worlds,
3,643 points and 5,046 edges. The two Old Camp routine points and spawn matched
the sample within 0.00001 cm. A separate copy passed the offline reader, SDK
validator and Linux Mod Kit runner with zero faults. File tracing of the runner
showed no use of the installation or importer. A partial installation with
119,633 keys failed source verification.

## Standalone Gothic II package

The [Gothic II project](../converters/gothic2/CMakeLists.txt) builds with CMake 3.21 or later, a C compiler and a C++20 compiler. It uses [ZenGin](../converters/zengin/) and the [native content SDK](../sdk/content/native/). A source checkout containing `converters/gothic2`, `converters/zengin` and `sdk/content` can import without Jivat, Tempest, a GPU or a server process. Use Python 3.9 or later for publication. From the repository root, set `INSTALL` to an original installation and `OUTPUT` to a new directory under an existing parent.

```sh
cmake -S converters/gothic2 -B build/gothic2 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/gothic2 --target gothic2-import
export GOTHIC_AI_GAMEDATA="$PWD/server/src/gothic_ai/gamedata"
python3 converters/gothic2/package.py build/gothic2/gothic2-import "$INSTALL" "$OUTPUT"
python3 -I sdk/content/validate.py "$OUTPUT"
```

For the full base, point `GOTHIC_AI_GAMEDATA` to the same [authored data](../server/src/gothic_ai/gamedata/) on every run. Supply a separate copy with a reduced checkout. Without that input the [AI exporter](../sdk/content/native/common/import/basegothic_ai.cpp) searches upward from the working directory and can omit `base/ai/`. The installation fingerprint alone does not identify those files.

The [import command](../converters/gothic2/main.cpp) calls the same `BaseImport::build` and video implementation as `content-convert`. It selects the game, menu and dialogue library together. The supported [Night of the Raven profiles](../sdk/content/native/common/stocklanguage.h) are Russian (Windows-1251, including compatible replacement subtitles) and Polish Steam (Windows-1250). The [Polish media check](../sdk/content/native/common/polishmedia.cpp) verifies the selected font, glyphs, atlas and a speech sample. Unsupported selections fail.

Use the [Python entry point](../converters/gothic2/package.py) to publish. It stages the combined base and separate videos beside the destination, writes the [SDK manifest](../sdk/content/mapping.md#the-gothic-ii-package) and `report.json`, runs the SDK validator, then renames the staged directory. It refuses an existing output. Review the report for resource, program, NPC, quest, dialogue, sound and video counts, uncaptured definitions, skipped sources and repeated video frames. Keep the installation, package and detailed logs private.

### Verification and limitations

Compare `OUTPUT/base` with the same edition's [combined baseline](../reports/engine/2026-12-28-import-baseline/README.md) using `scripts/content/import_baseline.py`. Repeat from a different installation directory and compare the manifest's placement IDs, parents and transforms. Compare the prepared story graph and output unit records as well as the sampled key and link hashes. Investigate every difference, including changes in the importer digest.

The package keeps the original scene keys, imported program records and media. The game expects a native projection and Jivat owns derived caches. With the matching engine tools, run `content-convert native-base-v3 "$OUTPUT/base" "$NATIVE"` into a new directory. Select it with `JIVAT_BASE="$NATIVE"` for the mod and save replay. Server comparisons that require programs use `JIVAT_BASE="$OUTPUT/base"`. The [migration replay](../reports/engine/2026-12-28-import-baseline/README.md#migration-replay) describes both checks. Omit the package command to keep using the existing launcher workflow. The reader ID and published video format remain compatible. Changed implementation inputs can still invalidate automatic import reuse.

## Gothic III reference installation

Use **Community Patch 1.75.14** with the regular balance and no mods for
region imports, quest samples and installation audits. Start from a clean
copy of Gothic III. The [full patch from THQ Nordic](https://ds.thqnordic.com/gothic3ee/)
and the [Steam branch](https://steamcommunity.com/app/39500/discussions/0/612823460277516777/)
are distribution options. Keep each installation and its outputs separate.
Old numbered archives can override patched members in a mixed directory.

Both entry points check the [reference archives](../converters/gothic3/catalog.py)
before publishing. They compare SHA-256 digests of all 22 active archives
shared across languages, including the numbered updates. Other files under
`Data` must be speech archives (`.pak` and `.p00`), videos (`.bik`) or
balance layers (`.cpt`). Keep loose overrides and unrelated files outside
the directory. This check does not certify speech, videos, alternative
balance data or executables. Speech archives are trusted by name and can
contribute files to the audit. Use original language packs and check the
complete installation inventory separately before comparing results.
Select the language from the installed content.
The [CP archive rules](../reports/engine/2026-12-28-genome-sources/README.md#selecting-the-same-input)
enable the separate `.cpt` layer only for Alternative Balancing.

For comparison with a different edition, supply its name through `--version`.
Only a different version skips validation and marks the result as non-reference.
`--balance` also produces a non-reference result. Keep the original edition
label with historical counts. Regenerate earlier audits before using
`verify` or `select`. Index v2 stores the verified profile.

## Gothic III region sample

The [Genome importer](../converters/gothic3/) exports the placement graph of a region and resolves one resident through the template, collision, models and materials. Run Python 3.9 or later from a tree containing only `converters/gothic3/` and `sdk/content/validate.py`. Use a new output directory. Skipping this command leaves existing installations unchanged.

```sh
python3 -I converters/gothic3 "$DATA" "$OUT" --region "$REGION" --template "$TEMPLATE"
python3 -I sdk/content/validate.py "$OUT"
```

Set `DATA` to the installation's Data directory, `REGION` to a case-insensitive substring of the virtual world path and `TEMPLATE` to an unambiguous .tple member in Templates. For the [Trelis study](../reports/engine/2026-12-28-genome-sources/README.md#following-one-delivery-quest), use Trelis and the city resident's reference template from the one-sword delivery. Exactly one placement must identify this template by its full 20-byte creator ID.

The reader follows the [archive order](../reports/engine/2026-12-28-genome-sources/README.md#selecting-the-same-input) independently per family. Add `--balance` for the balance and balance-mod layers. A missing numeric generation stops that chain. A deleted member masks earlier versions. Loose files are outside this profile. The importer supports the observed G3V0 archives, GENOMFLE 1, world 83, template 62 and XACT 54 with FXA 1.1. It validates the staged directory before publishing beside the destination.

### Following a delivery quest

To include the selected resident's inventory and dialogue, pass both the quest's exact source name and one compatible motion member. Omit both for the placement sample. The second command reads only the resulting directory.

```sh
python3 -I converters/gothic3 "$DATA" "$OUT" --region "$REGION" --template "$TEMPLATE" --quest "$QUEST" --motion "$MOTION"
python3 -I converters/gothic3 check-story "$OUT"
```

The [story reader](../converters/gothic3/story.py) follows version 9 inventory slots to child placements and item template headers. Stacks can have a quantity without a placed instance. The one required delivery item resolves separately by template name. A quest requirement alone conveys no ownership. Inventory generators are unsupported. The [motion reader](../converters/gothic3/motion.py) checks version 5 XMOT with LMA 1.1 against the main XACT skeleton. Every keyed translation, rotation or scale channel needs a bone and increasing key times. Static helpers outside the rig are listed separately. The source clip supplies the key values. Compatibility here concerns channel targets, without inferring which clip the game selects or how it blends.

The [quest reader](../converters/gothic3/quest.py) joins the delivery definition to all matching Infos by quest name. Keep each owner's condition and response codes with the six aligned script columns, including empty cells. Read the journal and speech keys in StringTable language order. Commands, event targets and reward fields describe possible effects. The importer executes no scripts and makes no claim about runtime ordering, active translations, journal updates or awarded items.

### Verification and limitations

Genome stores poses in centimetres with Y up. For the SDK, transpose the row-vector convention and reflect Z on both sides of each transform. This keeps east at +X and places north at −Z. The northward offset from Trelis to Geldern, eastward offset to Montera and southward offset to Braga check the horizontal axes. A primary capsule spans about 200 cm. The combined body and head extents agree with the stored local box on all axes within 0.01 cm. The importer checks parent composition against the stored world position within 0.01 cm and linear components within 0.00001.

On CP 1.75.14, 12 Trelis files supplied 793 placements. The region and
delivery samples both resolved one resident with four model bindings
and two capsules. The offline story check found two occupied slots,
112 bones, 58 channels, five Infos, 27 script rows and 25 text keys
across ten language columns. Region import and audit share the
[material reader](../converters/gothic3/visuals.py) for inline class
names and the indexed names in `GENOMFLE` wrappers.

#### Historical 1.60 sample

The [synthetic test](../scripts/tests/test_content_package.py) exercises generation precedence, a gap, rotation and scale, a changed bone, a missing shader, an unknown version and truncation in an isolated tree. Two imports of the Trelis sample produced byte-identical packages accepted by the standalone validator. The 12 source files supplied 770 placements and 758 parent links. Two primary parts share a 112-bone rig and bind 7,527 vertices to 12,359 influences. The resident has two capsules and three distinct materials.

The Trelis inventory has two equipped child items and no stacks. One motion binds 58 channels with four additional static helpers. The archived delivery recipient matches the resident. Four of the five linked Infos belong to this resident. The other speaker's record remains distinct. The five condition codes cover 27 script rows. The extracted actions include setting an event, granting currency and enabling teaching. The definition also records experience and reputation fields. The 24 speech keys and one journal topic resolved across five language columns. This quest has no separate journal text. Five speech rows have additional data in the second cell of a language pair. The reader preserves those cells without interpreting them.

The synthetic case exercises a stack, a dialogue action, two language columns and an empty translation. It rejects a missing motion bone during import. The offline check rejects a dropped model, a different recipient and a missing response even after updating each resource hash.

Other placements retain their transforms and source records. Only the selected resident has resolved model bindings. The importer preserves source payloads and material switches. It checks the alternate face's own skin, leaving animation playback, shader evaluation and texture selection to later stages. This sample does not launch a playable game. See [full coverage](https://github.com/kaifaty/GothicAI/issues/2919).

## Gothic III coverage audit

The [catalogue](../converters/gothic3/catalog.py) reads one Gothic III Data directory.
Use the same standalone Python tree as the [region command](#gothic-iii-region-sample).
Use the [reference installation](#gothic-iii-reference-installation) and specify the source language.
The reader retains all available translation columns and speech families.
Use a new private destination outside the installation. Keep the output, queries
and logs private. Omit the command to leave the region sample unchanged.

```sh
set -e
python3 -I converters/gothic3 audit "$DATA" "$OUT" --language "$LANGUAGE" || test "$?" = 2
python3 -I converters/gothic3 verify "$OUT"
python3 -I converters/gothic3 select "$OUT" item "$ITEM_NAME"
python3 -I converters/gothic3 select "$OUT" animation "$MOTION"
python3 -I converters/gothic3 select "$OUT" quest "$QUEST_NAME"
```

The audit applies the archive layers above, including the optional `--balance` profile,
and includes loose data such as videos and effects. A name conflict across families
is a loss. The reader never looks up an absent asset in a different game.
It stages the result beside the destination and refuses to replace an existing directory.
Exit 1 indicates an error. Exit 2 means a diagnostic result was written with
`status=incomplete`. No package manifest or installation pointer is published at the root.

`verify` and `select` need only this directory and the standalone code.
`verify` checks the SDK evidence, reopens the catalogue, decompresses and hashes
each indexed member and compares the counts with `coverage.json`. Its success
certifies that the evidence survived the round trip. Inspect the loss report
before drawing conclusions about semantic coverage.

Select an item by its exact template name, a clip by its virtual path or unique
filename, or a quest by its exact name. Results contain private source fields.
Item selection follows geometry, materials and images. Motion selection chooses a
compatible skeleton by keyed bone coverage, preferring a skeleton-only actor.
Quest selection follows the linked Infos, speakers, delivery requirements,
speech and journal entries. It preserves conditions and effects without running
the game. Each query follows only those relationships. Candidate voices are
available in the catalogue separately, since the archive name cannot establish
which recording the game plays.

After reading all regions the audit binds [named NPC routine points](../sdk/content/mapping.md#routine-selection)
in `routine_targets`. The placement ID can differ from the archived reference
in its counter. The separate `routine_work_fallbacks` map records which
unbound roles can use work. Pass the available placement IDs to
`named_destination` to account for bound points missing from the live world.
With NPC species data the audit also replays the CP helper
each hour using the scalar start points. The [Genome study](../reports/engine/2027-01-01-genome-routines/README.md)
compares these inputs with live routine changes. Omit the audit to skip
both steps. Reimport older v2 indexes to populate the new fields.

See the [index format and known gaps](../sdk/content/mapping.md#gothic-iii-diagnostic-index)
and the [synthetic regression](../scripts/tests/test_content_package.py).

### Community Patch 1.75.14 results and gaps

The English installation used the full international patch (executable
1.75.20108.14), standard balance, no mods and the original English speech
archive. The installation inventory covered 87 files. The audit covered
`Data` only. It stored 104914 active files, 382285 catalogue records
including those files, and 720801 links. The first nine rows count files.
The remaining rows describe records and overlapping components.

| Category | Found | Written | Read back |
|---|---:|---:|---:|
| World, sector, terrain, region, navigation | 8095 | 8095 | 8095 |
| Mesh, material, texture, collision | 27451 | 27451 | 27451 |
| Actors and motions | 6324 | 6324 | 6324 |
| Animation sets and effects | 18 | 18 | 18 |
| Template and story files | 12434 | 12434 | 12434 |
| Music, sound, voice, lip and video | 50493 | 50493 | 50493 |
| Interface and support | 97 | 95 | 95 |
| Unclassified files | 4 | 4 | 4 |
| Standalone fonts | 0 | 0 | 0 |
| Placements | 232008 | 231998 | 231998 |
| Templates | 18062 | 17956 | 17956 |
| Placed NPC components | 10279 | 10277 | 10277 |
| Placed item components | 17259 | 17255 | 17255 |
| Inventory stacks and slots | 9314 | 9295 | 9295 |
| Routine names | 9105 | 9089 | 9089 |
| Bound roles in named NPC routines (derived) | 6132 | 6132 | 6132 |
| Unbound roles eligible for work fallback (derived) | 1954 | 1954 | 1954 |
| Collision shapes | 106141 | 106099 | 106099 |
| Animation events | 2969 | 2969 | 2969 |
| Quests | 570 | 570 | 570 |
| Infos | 4591 | 4591 | 4591 |
| Translation keys | 22256 | 22256 | 22256 |

All written counts survived offline verification. Duplicate identities
accounted for 10 placement and 106 template occurrences. Two support files
were excluded. Eight meshes, four actors and three motions retained their
bytes with a parse failure. The reader classified four files as unknown
and found no standalone fonts in `Data`. Two dynamic contexts still end
before the entity section.

Of 51653 diagnostics, 47067 were unresolved links, including 42778
navigation references and 2088 collision references on placements.
Another 4349 motions lacked an actor matching every keyed channel.
The graph contained 11101 placement links across files. The three
offline selections recovered an item with one mesh, one material and
four textures, a motion with a compatible actor, and a quest with five
Infos, two placements and 25 text keys. A second audit in an empty
directory reproduced the evidence fingerprint, coverage report, placement
IDs, unresolved navigation links and all three selection results. Both
runs returned `incomplete`. Keep the evidence outside the playable base.

Among 35172 unresolved NPC point references, 31795 matched the creator
template exactly for that routine and role. Another 2224 differed only
in the counter. Three frequent IDs accounted for 31432 occurrences,
31418 of them exact template matches. Matching defaults supply no
world coordinates. The new import binds 5373 exact and 759 counter-only
named slots, each to a unique placement. These bindings preserve the
original archive diagnostics. The 17260 named slots without a matching
core still lack a placement. They cannot be recovered from counters.

The same reader audited a separate installation with
`--version 1.60.25931.29 --language English`. The control also passed
`verify` and all three offline selections. Its counts supersede the
historical scan below for edition comparisons.

| Metric | 1.60 control | 1.75.14 reference |
|---|---:|---:|
| Stored files | 104938 | 104914 |
| Records including files | 393041 | 382285 |
| Distinct placement IDs | 230337 | 231998 |
| Placement links across files | 10420 | 11101 |
| Unresolved links | 47917 | 47067 |
| Unresolved navigation links | 42864 | 42778 |
| Distinct missing routine point IDs | 860 | 713 |
| Diagnostics | 52518 | 51653 |

The two catalogues shared 209343 placement IDs. Another 20994 occurred
only in the control and 22655 only in CP. Matching unresolved navigation
links by source category, source ID, relation and full destination ID
gave 41694 shared occurrences, 1170 only in the control and 1084 only
in CP. No missing navigation target from the control matched a CP
placement by full ID. The net decrease of 86 does not establish that
the patch restored any of those destinations.

### Original installation results and gaps

The historical 1.60.25931.29 installation with the English profile and default archive layers yielded
104934 files and 392487 catalogue records including those files. The first
rows count files. The remaining rows count
decoded records and overlapping component occurrences. The private report
lists all categories. A preserved file can still contain unreadable records.

| Category | Found | Written | Read back |
|---|---:|---:|---:|
| World, sector, terrain, region, navigation files | 8062 | 8062 | 8062 |
| Mesh, material, texture, collision files | 28075 | 28075 | 28075 |
| Actors and motions | 6131 | 6131 | 6131 |
| Animation sets and effects | 54 | 54 | 54 |
| Template and story files | 12062 | 12062 | 12062 |
| Music, sounds, voice, lip and video files | 50447 | 50447 | 50447 |
| Interface and support files | 107 | 103 | 103 |
| Standalone fonts | 0 | 0 | 0 |
| Placement headers with readable counts | 230242 | 229787 | 229787 |
| Template headers | 17636 | 17630 | 17630 |
| Placed NPC components | 10238 | 10238 | 10238 |
| Placed item components | 17353 | 17353 | 17353 |
| Inventory stacks and slots | 8966 | 8966 | 8966 |
| Routine names | 8983 | 8981 | 8981 |
| Collision shapes | 104196 | 104192 | 104192 |
| Animation events | 2965 | 2965 | 2965 |
| Quests | 641 | 641 | 641 |
| Infos | 4381 | 4381 | 4381 |
| Translation keys | 35114 | 35114 | 35114 |

The reader resolved 10420 placement links across files. File boundaries alone
cannot establish travel between distinct towns. Of 51108 diagnostic entries,
46417 concerned unresolved links, including 42864 navigation references.

The original placement scan found 35522 unresolved references to work, rest
and sleep points. At least 31315 occurrences used just three full IDs also
present in templates for the same roles. Another 970 matched the core of
a placement ID with a different counter. These figures exclude template
sources and zone references. They describe the original scan, which skipped
IDs with an all-zero core. Regenerate the audit to include nonzero counters
on such IDs and inspect the [routine breakdown](../sdk/content/mapping.md#routine-points).

Six version 30 nodes and one version 56 node originally accounted for 455
missing placements. Twelve dynamic layers had no readable count in that scan.
See the [world follow-up](#legacy-world-follow-up). Six template identities collided.
Conflicting paths excluded four interface and support files. Two actors and
three motion files failed decoding. Twenty Infos have uneven script columns
and thirteen translation rows have unexpected widths. The original columns
remain available for inspection.

Offline queries recovered one item with a mesh, a material and two images,
one motion with a compatible skeleton and one quest with five Infos, two
characters and 25 text keys. The synthetic test repeats the import and compares
fingerprints and query results with the input hidden. These figures describe
the initial 1.60 scan, before the world reader changes below.

### Legacy world follow-up

The [world reader](../converters/gothic3/world.py) now distinguishes these
cases in the same archive profile. Run the audit and verification commands
above on a fresh output directory to include the new placements.

| Members previously unreadable | Files | Additional placements |
|---|---:|---:|
| Version 30 nodes with inline names | 6 | 452 |
| Version 56 node with indexed names | 1 | 3 |
| Inline dynamic context | 1 | 2 |
| Version 56 dynamic contexts with tables | 2 | 93 |
| Version 56 layer headers only | 7 | No payload |
| Unfinished version 83 contexts | 2 | No entity section |

The world and template comparison kept all 229787 previous placements and
added 550 distinct IDs, bringing the total to 230337. All 10420 links across
placement files survived. None of the new IDs matched a missing navigation
target, even when comparing just the core. The set of 42864 unresolved
navigation references was unchanged. This check covers the world graph.
The original installation totals above also include media and story content.

### NPC template comparison

The [routine point audit](../sdk/content/mapping.md#routine-points) found
7581 NPC placements with point references. Of these, 7579 had a unique
direct creator. Duplicate template IDs prevented comparison for two NPCs.
The earlier role-only search found 34118 unresolved references in some
template. Requiring the NPC's own creator, the same routine name, role and
start or list position type gave the following breakdown.

| Comparison with the NPC's template | Unresolved NPC references |
|---|---:|
| Identical full ID | 31735 |
| Same core with a different counter | 2369 |
| Different core | 1240 |
| No matching routine | 166 |
| Creator unavailable | 12 |
| Total | 35522 |

For the three most frequent missing IDs, 31307 of 31315 NPC references
matched exactly. Only three of the 10335 resolved NPC references matched
their template exactly. This pattern is consistent with copied defaults.
It supplies no replacement targets. All 42864 unresolved navigation
references remain in the report, including template and zone links.

## Component archives

`content-convert prepare <base>` validates each world's catalogue and prepares
`worlds/<fingerprint>/went-v1/<world directory>.wca` under the base cache.
Automatic preparation uses the same path. A stale or damaged archive is rebuilt
under the world cache lock and fully decoded before atomic replacement.
If preparation fails, the previous file and the immutable base stay in place.
Rerun preparation after repairing the source. An explicitly selected base without
a cache can still read loose WENT files. A corrupt selected archive fails validation.

For a standalone SDK world, run `content-convert world-entities <world> <provider> <new directory>`.
Install the output as `entities/`, including `components.wca`. The placement input
format is unchanged. For a sparse override, prepare a replacement catalogue and run
`content-convert world-component-layer <base world> <replacement entities> <new components.wclayer>`.
Install the file under `worlds/<name>/` in the content root. Apply local content first,
then enabled packages in resolved order. The last layer addressing a block wins.
Changes to placement or ownership, component membership or indexed defaults require
a new catalogue. Layer hashes contribute to save requirements.

[WCA1 and WCL1](../sdk/content/native/common/worldentityarchive.cpp) are little-endian.
Raw records precede a directory and a 12-byte footer (four magic bytes, directory
length and directory CRC32 as u32). The directory starts with 0x01020304 and
64 lowercase ASCII hex digits. WCA1 uses the base fingerprint or the SDK index
SHA-256, then a u32 byte count and canonical WENT v9 index. This index supplies
the ordered cell pages and (kind, cell) blocks, owners, stored lengths and CRC32.
Each page then each block has a u64 absolute offset and u32 decoded length.
WCL1 binds the SHA-256 of the canonical base index, then stores a u32 count
and strictly increasing records (u32 slot, stored length, CRC32, u64 offset,
u32 decoded length). Both formats require contiguous ranges with equal stored
and decoded lengths, at most 256 MiB per record and 512 MiB per directory.
Runtime reads only the requested ranges, checks each CRC and decodes before
publication. An entire layer must validate before any replacement becomes visible.

## Incremental component conversion

An installation cache hit still skips import. On a miss, the combined importer
can read the last local generation selected for that installation. A changed
installation snapshot does not discard that hint. An explicit previous input
is optional for direct conversions. Use a fresh output directory outside it.

```sh
content-convert world INSTALL NEWWORLD.ZEN NEW_WORLD OLD_WORLD/entities
content-convert base INSTALL NEW_BASE OLD_BASE
content-convert world-entities WORLD PROVIDER NEW_ENTITIES OLD_ENTITIES
```

Omit the last argument to do a clean direct conversion. The SDK equivalent is
`Catalogue::write` or `writeStandalone` with a `BuildInput` containing the
previous entities directory and the converter revision. Bump that revision
when a converter setting or a shared dictionary changes how values are encoded.
The stock importer includes its build stamp, game edition and import scope.
Standalone input defaults to the authored format revision and provider.

`cook.bin` contains a 64-character SHA-256 stamp binding the world name, grid,
WENT version, raw WCA1 encoding, converter revision and complete index bytes.
It is a conversion hint and does not participate in standalone save compatibility.
An absent, incompatible or damaged hint or directory triggers a clean rebuild.
For each candidate the converter checks the indexed CRC32 and compares the
source fields directly with the old bytes using the writer's field order.
This includes length prefixes, bit-exact floats and any resolved values.
Matching ranges are copied into new packs without re-encoding. An unreadable
range is rebuilt from source. No published generation is patched in place.

- Typed blocks depend on kind, cell, ordered owner keys and the component fields.
  Resource references store names. Renaming a shared reference invalidates
  every referring block. Replacing mesh or sound bytes under the same name
  belongs to that resource's importer.
- Placement pages depend on ordered keys, parent keys, sockets, relative poses
  and bounds. A parent transform can invalidate a child page in a different cell.
  Moving an owner changes membership in both cells. Empty groups disappear.
- The global index is rebuilt for the current source, numeric owner positions,
  links and defaults. Unrelated row renumbering does not invalidate a range.
  Outputs include full new files and the standalone archive is packed again.
  This saves encoding work, not the space required for a second generation.

The conversion summary reports rebuilt, reused, new, changed, damaged and
removed blocks separately from placement page counts. Retry a failed conversion
with the same requested destination. A fresh staging directory isolates any
interrupted write. `gothic-world-catalogue-contract` checks invalidation and
byte equivalence. `gothic-worldbase-contract` compares a local edit with a clean
conversion in NEWWORLD and an authored fixture.

## ZenGin import profiles

[The ZenGin importer](../converters/zengin/Import.cmake) owns the source archives, models, animations, fonts, world and program adapters. [Profile detection](../converters/zengin/profile.cpp) checks regular files in the installation, ignoring ASCII case. `System/Gothic.exe` selects Gothic I and `System/Gothic2.exe` selects Gothic II. Both markers together are an error. For data-only installations the importer checks the directory of `Data/Worlds.vdf` for `WORLD.ZEN` (I) or `NEWWORLD.ZEN` (II). Both entries together are ambiguous. A partial export without any marker retains the Gothic II default.

For Gothic I `WORLD.ZEN`, as for the four stock Gothic II worlds, `world` preserves the full source scene and builds the entity catalogue from supported components only. Other scene names require complete placement support.

The selected edition controls VOBs, light presets, cameras and dialogue libraries, including repeat reads and serialization checks. It is independent of text encoding. A single external library has no installation marker. Use `content-convert outputunits-file <OU.BIN|OU.DAT> <record.json> [windows-1250|windows-1251] [gothic1|gothic2]`. Omitting the edition selects Gothic II. The converter self-test covers synthetic archives and loose files for both editions. This support covers resource import only. A playable Gothic I package still needs its own gameplay and content checks.

Build `storygraph` with the source adapters for offline analysis. To read prepared lines without ZenKit, use a separate build directory from the repository root.

```sh
cmake -S Jivat/ai_bridge/storygraph -B build/ou -G Ninja -DSTORYGRAPH_TOOL=OFF
cmake --build build/ou --target storygraph-ou
```

### Dependency inventory

[Vendored revisions and local changes](../Jivat/lib/VENDORED.md) track the source snapshots. License links below point to the notices in those snapshots.

| Component | Purpose and license |
|---|---|
| [ZenKit](../converters/zengin/vendor/ZenKit/license.md) | GothicKit archive and resource parsers, MIT. The separate Daedalus code in `sdk/content/native/common/daedalus/` derives from the same project. |
| [libsquish](../converters/zengin/vendor/ZenKit/vendor/libsquish/LICENSE.txt) | ZenKit texture blocks, MIT. [Cluster fitting](../converters/zengin/vendor/ZenKit/vendor/libsquish/clusterfit.cpp) also credits Ignacio Castano. The importer uses distinct symbols from the copy in Tempest. |
| [miniz](../sdk/content/native/lib/miniz/LICENSE) | Image and video compression in the converter, MIT. ZenKit's optional zipped VDF support is off by default. |
| [RapidJSON](../sdk/content/native/lib/rapidjson/license.txt), [cgltf](../sdk/content/native/lib/cgltf/LICENSE), [meshoptimizer](../Jivat/lib/meshoptimizer/LICENSE.md) | Record I/O, GLB and geometry preparation. MIT, with separate third-party notices in the RapidJSON license. |
| [dmusic](../sdk/content/native/lib/dmusic/LICENSE.md), [TinySoundFont](../sdk/content/native/lib/TinySoundFont/LICENSE) | DirectMusic parsing and soundfont processing, MIT Modern Variant and MIT respectively. |
| [Tempest](../Jivat/lib/Tempest/LICENSE) | MIT. Jivat uses Tempest. The standalone Gothic II importer and offline libraries build independently. |

## Offline libraries

Build the C++20 record readers and capture tools without configuring the application, graphics, ZenKit, audio or server. From the repository root run

```sh
cmake -S sdk/content/native/cmake/offline -B build/offline -G Ninja
cmake --build build/offline
ctest --test-dir build/offline --output-on-failure
```

| Owner | Inputs and consumers |
|---|---|
| `gothic-content-codecs` | SHA-256, GLB file I/O, meshes, models, world data and chunks. The platform and offline tools use the same implementations. The world reader contract exercises versions 1 and 2. |
| `gothic-definition-codecs` and `gothic-record-codecs` | The first reads NPC, helper, routine and activity records. The second adds RPG records, effects, dialogue metadata and output units. Only the RPG layer and tools link the second library. |
| `gothic-program-index` | Read `programs.json` metadata. On a combined base, `storygraph-ou` uses this index to match the dialogue language without decoding bytecode. |
| `gothic-program-codec` and `gothic-npc-snapshot` | Decode complete programs and evaluate constructors using the shared Daedalus data, state and bytecode targets. Generate field visitors from the record declarations and member bindings. Enabled script diagnostics go to stderr. |
| `gothic-story-import` and `gothic-offline-bindings` | Capture story callbacks, dialogue and quest links, then retain slots from the selected client and prepared definitions. StoryGraphRuntime remains usable without the bytecode interpreter. |

The standalone [binding recipe](../sdk/content/native/cmake/RuntimeBindingRecipe.cmake) scans the SDK sources. The integrated build also passes the client sources through `RUNTIME_CLIENT_ROOT`. To reproduce that client's literal references when building the offline libraries alone, pass `-DOFFLINE_BINDING_ROOTS=/absolute/path/to/runtimebindingroots.h` from its matching `runtime-bindings-generated` directory. Keep the relative layout of the SDK sources, RapidJSON, cgltf, schema generator and contract.

The module is a library boundary. Raw archive conversion still uses the source adapters in `gothic-base-import`. Cache generation stays in `Jivat/tools/prepare`. The portable manifest validator never executes game rules. To compare captures, use a fresh directory with the reference programs, output units and worlds, regenerate definitions and story data, then compare their bytes against the combined base. Run `gothic-npc-snapshot-contract` with that base selected for the runtime comparison.

## Converter commands

- **converter** [`scripts/convert/convert.cpp`](../scripts/convert/convert.cpp),  CMake `content-convert` ( `gothic-base-import` / `gothic-video-import`, share with the game own codecs `gothic-base-runtime` / `gothic-video-runtime`, ZenKit, without a window):
  - `content-convert world <папка Gothic> NEWWORLD.ZEN <папка>` cuts the world's mess into pieces, writes five world data files next to each other and lists `archives` in `world.json`; read it all back and compare it to the original `.ZEN`;
  - `verify-world … <папка> [папка правок]` compares finished chunks, world data, `source` and archive list. The edit folder so far only applies to pieces;
  - `textures <папка Gothic> <папка>` — all textures in `<ИМЯ>.dds` (DXT1–5: blocks and mips as is, exactly the bytes, etc. what the import gets through `zenkit::to_dds`) or `<ИМЯ>.png` (other formats: top level RGBA, how the engine gives it to the graphics card); `.TGA` without a compiled pair, copied as is. `textures.json` — list and archives from which it is made (name and size). Recorded is immediately checked; `verify-textures` check-in;
  - `meshes <папка Gothic> <папка>` — all static `.MRM` interlocks in `<ИМЯ>.glb` (`common/basemesh.{h,cpp}`) and `meshes.json` with list and archives; each one is read back and checked, and `verify-meshes` is matched;
  - `models <папка Gothic> <папка>`  `verify-models …`: All seven extensions of models, skeletons, animations, and morphs, including individual `_work` files, in JSON and adjacent files little-endian `.bin`; each entry is read back and checked, the index — `models.json`;
  - `zen <папка Gothic> <папка>`  `verify-zen …` – sets of items, `DIALOGCAMS.ZEN` and `LIGHTPRESETS.ZEN` from archives and individual `_work`, JSON by file name and `zen.json` with source list. `_work` mounted by the importer after the archives with `NONE`, the file selects the previous one `Vfs::find`. Unused `LENSFLARE.ZEN` engine skipped with message; unknown class: a name mistake;
  - `base <папка Gothic> <папка>` — the entire base of a single `BaseImport::build` function, including `base.json`; she's calling `build-base.sh`;
  - `formats` reports SHA-256 database and video formats and the native catalog version. On Ryzen, automatic selection looks for the ready-made v3 database with this version of the directory or a full base for its preparation. `JIVAT_BASE` it fixes the clear path, and `JIVAT_BASE_FINGERPRINT` fixes the print of the ready base.
  - `stress-base <готовая база> <папка> --subdivide N [--meshes M]` (N, M = 0–3, without `--meshes` M = N) – a weighted copy of the base for [stress-measurement](../reports/performance/2026-11-10-content-stress/README.md), code - [`scripts/convert/stressbase.cpp`](../scripts/convert/stressbase.cpp), static disturbances — [`stressmeshes.cpp`](../scripts/convert/stressmeshes.cpp). Each triangle of all N worlds is divided into four ribs in the middle: the `t` triangle becomes `4t…4t+3` with its material, flags, sector and silk lightmap; position, normal, UV and the color of the middle - the middle ends, the middle of the common rib (by the numbers of vertices and signs) one on all. The pieces are read by the game reader (`readWorldChunks`) and written by the import writer (`writeWorldChunks`), so the piece of the triangle is chosen by the same rule as when imported - by centroid; about 1,4 % of children fall into the next piece. Each recorded world is immediately baked in `.wcb` next to the pieces, the `chunks.wci` index and the `cloth.wcl` tissue set in the world folder (`cook-world`), they fall into the folder `base-files.json`. The list of `archives` in `world.json`, which is added after the writer and without which the game will not load, is transferred from the source, reconciliation requires its equality. The static mixes (`meshes/*.glb` from `meshes.json`) M are divided in the same way: the `t` submixture triangle becomes `4t…4t+3`, middle - one position per pair of position numbers (total and between mixings) and one wedge per pair of wedges of mixing, normal and UV - the middle ends; material and fields of mixing, their number and order, name, `alpha_test` and bbox former. Mesh reads the game reader and writes the import writer (`readBaseMesh`/`writeBaseMesh`). The mesh format stores the wedge position number and triangle wedge number in uint16, so a mesh that has more 65536 positions after division or more 65536 wedges in some submixture it does not divide at all: it remains a hard reference and falls into `meshes_skipped` in `stress.json` with a cause the (number of triangles mixed format does not limit the size of the link). Based on Mac at M = 1 and M = 2 divides all 1351 mesh  M = 3 passes 8 (trees, treasures, torture shells of the island). `--meshes 0` leaves `meshes/` referenced. Only files from `base-files.json` source are transferred to the copy; others (for example, `._*` macOS after copying the base from Mac) are skipped, their number is printed. `unreferenced.bin`, `bsp.bin`, `rooms.bin`, `sectors.json` and other families - hard references to the source (on another file system - copies): the numbers of triangles of the world in them are not, new vertices and signs are written at the end of the arrays.  `base.json` ’s fingerprint and identity are the same, `base-files.json` is recalculated and associated with it; `stress.json` it stores N, the print and manifest of the source, the number of triangles and pieces before and after by worlds, `meshes` (M, number of interstitials and separated, triangles before and after) and `meshes_skipped`. Failure without record: no base, output is not empty, output inside the source base, `~/.cache/gothic-ai/base`, `JIVAT_BASE_CACHE` or `~/.local/share/gothic-ai`, N outside 0–3, more 2^24 triangles in the world (limit of the piece format  N = 3 - Khorinis and Yarkendar).  `JIVAT_BASE=<папка>` and `JIVAT_BASE_CACHE=<папка>.cache`,  M > 0 is still empty `JIVAT_FRACTURE=` and `JIVAT_CONVEX_PARTS=<папка>.convex-parts` (caches are keyed only by the name of the mesh and lie in `~/.local/share/gothic-ai`): the copy retains the imprint a derivative caches (`derived/<отпечаток>/` - collision, path heights, census of objects) and the `current/` pointer are keyed on it, so without their cache they are mixed with real ones. `verify-stress-base <исходная база> <копия>` hashes the copy manifest, checks identity and unmodified files, reads each piece again by the game’s stream reader and every world checks: triangles x 4^NThe same volume, the area of the entire world with an error is no more 1e-5, material area - no more than 1e-5 or within the rounding range of the middle to float, the parts of each common edge (including at the edge of the pieces) are again common a triangle with the same number material, lightmap, flags and plane of the original, new degenerate and rotated. The initial "slivers" are thinner than the step float at their coordinates of the plane do not have; their children are considered separately. These rules are adopted (2026-11-10 decision): the piece of the child is centroid as in the import of dense smack (in Khorinis at N = 1 pieces 403 → 439), material area – 1e-5 or rounding boundary middle to float, chips are not judged, but are considered a separate line. Each divided mesh of reconciliation reads the reader of the game: triangles of mixing - the original × 4^M- And then mix them up `alpha_test` and bbox are equal to the original, the area of each submixture - according to the same rule, there are no new degenerate, turned and out of the plane; the missed mesh is byte equal to the source, and there can be no undivided and unlisted mesh with M > 0. Caches games that depend on the interference, and their isolation for copy - in [stress-measurement](../reports/performance/2026-11-10-content-stress/README.md#cache-games-that-depend-on-static-interference). N = 3 for Khorinis and Yarkendar is deflected: the numbers of vertices, signs and triangles in chunks are stored in float and are accurate only up to 2^24. Measured on Mac (2026-11-10): N = 1 — 22–24 s `worlds/` 166 → 329 MB (pieces of 101 → 264 MB) reconciliation 25 s; N = 2 — 26–29 s, 912 MB (pieces of 848 MB), 60 MB reconciliation with; with interstitial division (2026-11-10): N = M = 1 — 21 s `meshes/` 25 → 51 MB, 25 matching with; N = M = 2 — 27,5 s, `meshes/` 142 MB, 64 MB reconciliation with;
  - `cook-world <папка мира> [--content <папка правок мира>] [--out <папка>]` writes next to everyone GLB baking `.wcb` version 6 (`common/worldchunkbinary.*`, `common/worldchunkcook.*`): A cell with its original numbers GLB and `world.json`, cluster-graph6, texture entry section (`textures.json` and DDS-headings) and section 12 with rare interchanc non-manifold contacts; A piece of edits – next to GLB edits, `--out` puts everything in one folder. Everything that depends on the set of edits in the whole is in the `chunks.wci` (`common/worldchunkindex.*`): in the world folder, in the edit folder, if any, or in the `--out`. Next to the index lies a ready set of fabric of the world `cloth.wcl` (`common/physics/worldclothbundle.*`): the result of the search for the islands of cloth on the glued mesh and the triangles that leave each piece. All the baking of the folder is under the lock of the index folder: the second is waiting. A piece whose bytes are already on the disk is not rewritten; the team prints how many pieces it has written down and how many it has left, and whether the tissue set, the size of the sections of the graph, and the number of contacts are recorded. `verify-cooked-world` with the same arguments, collects the world from `.wcb` and an index without glTF and compares the mix and table of pieces with `readWorldChunks` field by field, comparing the length and SHA-256 of each GLB, sections of input textures and contacts and five sections of the v6 graph - byte with fresh assembly, and a set of fabric - with fresh search for islands the first (difference is called the surface of the surface); non-zero output code with first difference. `time-world …` prints the steps (five runs) of reading GLB, `.wcb` and index, finding fabric islands and reading and applying the set, constructing the static collision input from the pieces records (`common/physics/worldcollisionmesh.*`) and the `PackedMesh PK_Physic` packet from it and from the glued landscape (only in the assembly with the game: the package needs a Tempest graphics library), bytes and memory of the graph in the Near ring around the start point. The game reads v2–v5 as L0. V6 preserves the boundaries of bilateral sheets, non-manifold joints and interchance contacts, and leaves maps with alpha test on the L0. Conventional imports write GLB ([measurement](../reports/engine/2026-11-12-world-detail/research/d3_wcb_measure.md));
  - `cluster-lod-census <папка мира> [--out <файл>]` builds GLB level 0 detail graphs with zero border flags. TSV output to stdout or to the specified file. Lines of pieces go in order `world.json`, behind them `TOTAL`. For each level, the number of triangles and clusters is indicated, for the top - the sum of the completed branches. The proportion of the boundary is calculated by the triangles of the top concerning the local open chain. Time and bytes are summed up in pieces and take into account only the assembly and useful data of the graph. The following tables show positional and total error with engagement distances at 1 px, reasons for stopping and general positions outside of open chains. If the top exceeds 30 % of the 0 level, the census compares the separately removed restrictions on the same input data. [Plan and results](../reports/engine/2026-11-18-cluster-lod/README.md#task-1b-whats-changed).
  - `cluster-lod-census --meshes <каталог контента>... [--out <файл>]` reads the `meshes/meshes.json` of each set.  TSV has a string of mesh and summaries for each set and the entire sample. `cook-mesh-lod <каталог контента>...` neighbourly `.clod` static GLB. To distinguish between statics and MOB, the team reads the finished base directories (`JIVAT_BASE` or cache), skips MOB -only substitutions, and reports every unread mesh. `stress-base <каталог контента> <пустая папка> --meshes M` copy the set and increase the density of its indexed GLB in 4^M one where M from 0 to 3. Discrete layer bags and files that go beyond the bootloader retain the original geometry. [Census and format](../reports/engine/2026-11-18-cluster-lod/README.md#5-task-what-is-built).
  - `--self-test` — circle on the synthetic world and the mesh (and on the world with the banner across the boundary of the pieces: fabric set and its reading), all 44 classes vob, nested objects, shared decal, camera frames, network paths, BSP and enclosed room with portal;  latin-1 strings, zero sign, unnamed enum `anim_mode=3` and `light_type=17`. For cameras and lights that are not installed, the original BINARY and BIN_SAFE archives created by the installation are also checked ZenKit;
  - `content-convert resolve <папка Gothic>` selects or prepares the staff base of v3 of the verified "Night of the Raven" and prepares videos separately. `native-base-v3 <полная готовая база> <новая папка>` it also prepares the same game format from the existing full base. The catalog fixes ID states for v57 saves, NPC and item templates, routines, dialogues and engine definitions. World data tied to manifest. The game package contains prepared StoryGraph and lines, the `programs/` catalog and complete character tables are missing.
  - `resolve-base`  `base` is preparing a full base for offline tools. `native-base` creates a v2 profile for comparison checks. These teams work with the original data of the state game. Transferring DAT modes remains a separate task.
- **Archives** converter mounts according to the same rules of the game: all `Data/*.vdf` with `OLDER`, each name wins the newest archive.
- **Common modules**, they're taken by the engine loader:
  - `converters/zengin/baseimport.cpp` — imports with reconciliation and base identity; `common/basestore.*` — selection, locking, copying and storage; `cmake/BaseImport.cmake` — general library, `cmake/BaseFormat.cmake` defines the reader ID and importer digest;
  - `common/worlddata.{h,cpp}` — world data and other `.ZEN`, without Tempest: writing, reading, room volumes and independent verification through ASCII ZenKit;
  - `common/modeldata.{h,cpp}` — own records of models, skeletons, animations and morphs: JSON, binary arrays and reconciliation;
  - `common/asset/` contains the record types. [Source adapters](../converters/zengin/asset/) translate the ZenKit objects into these types.
  - `common/worldchunks.{h,cpp}` — chunks of the world (`asset::WorldMesh`): writing, reading with edits over, canonical view of the mesh and bit-by-bit comparison;
  - `common/basemesh.{h,cpp}` — (`asset::StaticMesh`): Write, read, and compare `.MRM` fields that the engine reads;
  - `common/gothicglb.{h,cpp}` — general format assistants: complete Gothic recording of `extras` material, accurate number recording, assembly and strict parsing GLB.
- **Khorinis** (2026-10-24, Mac): 473 502 triangle, 260 696 vertices 711 615 signs 1 400 materials (of which they are without triangles 1 292 vertices, 3 957 features, 319 materials); 403 piece, 48 MB; recording and verification - 1,7 s The read-back mesh is bitwise equal to the original. Conclusion — `~/.local/share/gothic-ai/base/v1/worlds/NEWWORLD/`.
- **Textures** (2026-10-24, Mac): 2 769 texture: 2 768 DDS and one PNG, 281 MB, 3,3 s; re-checking with archives – all equal. Individuals `.TGA` there is no such installation in the archives. Conclusion — `~/.local/share/gothic-ai/base/v1/textures/`.
- **Objects** (2026-10-24, Mac): 1 351 `.MRM`, 230 395 triangles, 22 MB, less than a second; each is read back and equal to the original. Conclusion — `~/.local/share/gothic-ai/base/v1/meshes/`.
- **Editing the piece** (pilot2, [port-staircase](../reports/content/2026-10-harbour-stairs/README.md)): script Blender opens a piece of the base, changes geometry, and writes a piece with the same name in the `content/worlds/<МИР>/chunks/`. New peaks are marked `_VERTEX = _FEATURE = -1`; the copies into which the export divides the top by normal or UV are again reduced by the reader to one by exact values.
- **Blender** opens the piece as is: 0,01, `_VERTEX`/`_FEATURE` and material recording (`extras` → material properties survive import and export). What is lost in a piece that passes through Blender: degenerate triangles (in a piece of `5_4` — 14 from 5 800), normals are shifted to 0,4°, part UV to the last rank, the order of triangles between materials. Positions remain accurate.

The rest of what the plan is based on:

- **Content catalogue** `~/.local/share/gothic-ai/content` (or `JIVAT_CONTENT`). It's got our replacements on top of the original:
  - `materials/materials.json` replaces textures by name, including on the world's meddling and on particles (`visName_S`; particles are only taken `albedo`);
  - `meshes/meshes.json` replaces visual objects (`.MRM`) with visual objects `.glb`.
- ** glTF loader items** `common/gltfmesh.cpp` — subset: only GLB, no more than 65 535 vertices, no color of vertices, no group `WATER`. Gives `asset::StaticMesh`.
- **DDS** —  DXT1/3/5 with an old title (`pixmapcodecdds.cpp`).
- **Inventory** `JIVAT_CENSUS` considers the original open files by type. A database of textures, mesh and models writes `replacements` with `base/textures/<файл>`, `base/meshes/<файл>`, `base/models/<файл>` paths and `basetexture`, `basemesh`, `basemodel`: individual rows and the Out of the "Base column" in `scripts/content-census.py`, without increasing the share of their content. The whole world from the base `baseworld` pathwise `base/worlds/<МИР>/world.json`others ZEN — `basezen` with `base/zen/<файл>`. Everybody's going "from base". Previous `worldmesh` records are also considered base, not our replacement;  `.ZEN` is considered as original `world`.

The entire database is one command - `scripts/content/build-base.sh [папка]` (by default `~/.local/share/gothic-ai/base/v1`): collects a converter, runs a self-test, four worlds, `zen/`, textures, mixes and models, each is checked with the source. Freeze to P6on Mac — 9 s 416 MB  104 MB (Khorinis 473 502 triangle, 87 963,  331 888, Dragon Island 93 002),  287 MB textures, mixing 25 MB. New dimensions and time of the data of the world are given in the journal P6below.  Ryzen – with an explicit task folder only.

Build and check the standalone converter in a full checkout. For engine-specific preparation commands use the [developer build](development.md#developer-tools).

```sh
cmake -S scripts/convert -B ~/.cache/gothic-ai/content-convert-build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build ~/.cache/gothic-ai/content-convert-build
~/.cache/gothic-ai/content-convert-build/content-convert --self-test
```
