# Mapping source content to SDK v4

The [migration formats](../../docs/asset-migration-formats.md) describe stored data. [SDK v4](../v4/llms.txt) describes how a game registers definitions and behaviour. Keep the portable package independent of the runtime. An importer records the edition, resource selection and losses. A game adapter chooses which records to expose to v4.

## Three source checks

| Evidence | Shared data | Game extension and v4 projection |
|---|---|---|
| [Gothic I, Old Camp](../../reports/engine/2026-12-28-gothic1-sources/README.md) | Keep the actor template, waypoints, edges, rig, clip and mesh references. The world contained zero saved NPCs. A routine destination alone cannot establish a spawn. | Preserve initializer symbols and ordered schedule calls. Resolve the two destinations before projecting [routine rows](../v4/schemas/data/routines.schema.json). Keep output library and occurrence together. Case folding collapsed 7,360 blocks to 7,354 names. |
| [Gothic II, combined base](../../reports/engine/2026-12-28-import-baseline/README.md) | Preserve placement keys, world chunks, material order and language-specific resource selections. Retain the identity mapping used by existing mods and saves. | Keep program records, dialogue libraries and binding inputs for offline projection. The native catalogue omits programs. A native-only installation cannot supply every input to regenerate definitions. |
| [Gothic III, Trelis](../../reports/engine/2026-12-28-genome-sources/README.md) | Separate placed identity from template reference header, parent and material selection. Keep the full source ID in the extension. Calibrate units and axes before publishing converted poses. | Preserve overrides, quest conditions, speakers, actions and empty column positions. A delivery target does not prove item ownership. Map declared language columns by name. Project supported [dialogues](../v4/schemas/data/dialogs.schema.json) and [quests](../v4/schemas/data/quests.schema.json) without requiring Daedalus. |

Use the game's namespace for new registrations. Check each destination schema. For example, [entity placements](../v4/schemas/data/placements.schema.json) require a world, position and components, and their ID suffix excludes slashes. Preserve a stable mapping when a source key cannot be registered verbatim. Reject collisions. Never derive identity from the installation directory, translated label or runtime handle.

## Reusing payloads

- Keep [world data](native/common/worlddata.h) in centimetres and preserve [placement keys](native/common/worldentities.h). Retain format 2 vertex, feature and material numbering, including unreferenced data. Renumbering changed meshlet grouping in the migration study.
- Reuse the [static mesh](native/common/basemesh.h) and [model](native/common/modeldata.h) codecs for representable geometry, hierarchies and animation. Before projection check track and influence indices against the selected rig. Report unsupported bindings rather than dropping them.
- Use [program data](native/common/programdata.h) and [output units](native/common/outputunits.h) for matching ZenGin payloads inside game extensions. Keep schedules, dialogue logic and source programs out of the common placement format. An author can supply v4 definitions directly.

The [native libraries](native/cmake/offline/CMakeLists.txt) provide these shared codecs. Structural validation does not load Jivat, execute programs or establish that a codec can represent every source variant.

## The Gothic I sample

[Old Camp](../../docs/asset-migration-converter.md#gothic-i-old-camp-sample) uses SDK schema 1 with
stable `gothic1:` IDs. The manifest binds a world-space scene and a separately positioned resident.
The resident transform comes from the startup insertion waypoint. The routine supplies the two
centres for selecting nearby objects and triangle centroids within five metres.

The v1 JSON resources expose the selected records together for offline inspection. The local
mesh indices address compact arrays with per-corner normals and UVs. They must never be used
as full world vertex IDs. Unlike a complete native base, the sample cannot regenerate world
chunks, programs or a whole dialogue library.

| Resource | Bindings |
|---|---|
| `scene` | Spawn and routine waypoints, edge, object positions, world and item triangles. The item visual selects its compiled mesh. Each triangle indexes its own mesh's material table. |
| `animation` | The resident visual selects the shared rig. Parent indices and column-major local matrices describe the hierarchy. Root translation is separate. Samples are frame-major in track order with translation followed by quaternion xyzw. Positions use SDK centimetres and reflected X. |
| `story_ru` | The program digest identifies the NPC, item, schedule and dialogue symbols. Each activity carries start hour, start minute, end hour and end minute. Pair each zero-based output block with the library digest. The reader decodes Windows-1251 once during import. |
| `report`, `scope` | Provider completion and the profile's interpretation limits. Both belong to the optional `gothic1:sample` extension. |

The importer reads the NPC, item and information initializers by class and symbol. The offer
requires knowledge of an earlier conversation. The first response starts the task, transfers
100 ore to the hero and records the day. The other responses leave task status unchanged.
For the two outcome predicates the importer evaluates a bounded instruction sequence using
the recorded day as zero. A running task permits delivery with the item on days zero and one.
From day two it exposes the timeout instead. The success handler transfers one item back,
marks success and grants 200 XP. Its third output depends on guild membership. These are
observed script effects for this edition, not general SDK rules.

## The Gothic II package

The [producer](../../converters/gothic2/package.py) places the combined base in `base/` and the separate video base in `videos/`. Each keeps its own index and identity. The optional `gothic2:combined` v1 extension lists the selected profile and resource IDs. A generic reader can validate the graph. A Gothic II consumer also needs to interpret the base, program, dialogue and media records.

Each placement uses `gothic2:` plus the lowercase world placement key. Its template binds the scene resource. Both retain the exact `source_key` for lookups by mods and saves. Resolve parents by stable ID, never by row number. Convert the source world pose into a parent-local pose before mirroring X on both sides of the rotation and in the translation. Keep centimetres. The root pose has no parent transform.

The resource index covers the original base inventory, the videos and the aggregate `report.json`. Localized projections carry the selected locale. A stock filename with spaces keeps its original base entry for existing readers. Its SDK resource uses a portable copy under `payloads/` and records `original_path`. Check the base inventory separately when using the original paths. Follow the [build and comparison procedure](../../docs/asset-migration-converter.md#standalone-gothic-ii-package) before changing any active selection.

## Rebuild criterion

A full package must supply every selected payload, index, locale, definition input and required extension, including any external targets omitted from a synthetic example. Include separately selected media when claiming coverage of those families. A source inventory, digest or pointer to an installation cannot replace the bytes. Record unsupported and missing inputs explicitly.

On a clean worker with only the package and matching offline tools, verify digests and resolve all references. Recreate the native projection where applicable, world pages and packed meshes into an empty output directory. Compare stable keys, placements, resource and locale bindings, and counts with the same profile's baseline. Repeat after discarding derived outputs without modifying the package. This is the acceptance test for a full importer. Passing the standalone manifest check alone establishes only the checks documented in the [contract](README.md).

## Gothic III diagnostic index

The [audit command](../../docs/asset-migration-converter.md#gothic-iii-coverage-audit)
writes optional extension `gothic3:audit` version 1 under `evidence/`.
The SDK binds two resources by SHA-256. The index uses `genome.catalog.v2`
(SQLite) and the data file uses `genome.members.v1` (concatenated member bytes).
The index has no references to other games' catalogues.

| Table | Meaning |
|---|---|
| profile | Source version, language, balance choice and verified reference status |
| records | Category and key identify one record within this Gothic III catalogue. Source is a lowercase virtual path. JSON fields retain the original spelling, ordered source data or entity byte span where applicable. |
| payloads | Virtual path, byte offset, stored and decoded byte counts, compression (0 raw, 2 zlib) and decoded SHA-256. Use the span on the decoded member. |
| links | Source category and key, relation, destination category and key. Missing or ambiguous targets stay visible. Match full 20-byte identities. |
| duplicates | Identities with multiple definitions, excluded from dependency selection |
| counts | Found and written counts by category, compared with offline reads |
| losses | Source and reason per failure, with a record category and count when the source supplies a reliable count |

For private investigation, open the SQLite database read-only and use
`SELECT source,reason,category,missing FROM losses ORDER BY source`.
Counts distinguish file entries from decoded placements, headers, dialogue records
and translations. Component counts overlap. A serialized file can survive even
when some classes cannot be interpreted. Members without readable record counts
have a diagnostic and no guessed entity count.

### Legacy world members

Static nodes use inline strings at version 30 and string tables at versions
56 and 72. Dynamic layers can start with an inline context or a version 56
`GENOMEDL` header and a table. The [format study](https://github.com/HenrySchwerdt/gothic-reforged/blob/ad8c561515b5c93f978e46704df4c492fa8a8656/docs/research/WORLD_SURVEY.md#L102-L137)
describes the separate document and entity versions. The audit checks the
component lengths and parent list before adding a member's placements.
Spans in dynamic contexts are relative to the decoded member, including
the bytes preceding the context body. Version 39 mesh collision shapes of type 1
have cached bounds without a previous position.

A version 56 header with no following bytes counts as `region.header_only`.
The observed 124-byte fragments with an unfinished context and no string
table count as `region.unfinished` and remain in the loss report. Both retain
their payloads. Neither contributes a guessed entity count. Other truncated
layouts still report parse failures. The [comparison](../../docs/asset-migration-converter.md#legacy-world-follow-up)
counts archive placements regardless of which sectors load them in game.

### Routine points

The `routine_points` section in `coverage.json` counts work, rest and sleep
references separately for placements and templates. Zone links remain in
`unresolved_by_relation`. Each occurrence counts once, including a start point
that also occurs in the routine list. Missing targets stay in the loss report.

The [property ID layout](https://github.com/georgeto/gothic3sdk/blob/master/g3/SharedBase/include/g3sdk/SharedBase/propertysystem/base/ge_propertyid.h)
consists of a 16-byte core and a 4-byte counter. Only twenty zero bytes denote
an empty point in this audit. The [routine checker](https://github.com/georgeto/g3dit/blob/master/g3dit/src/main/java/de/george/g3dit/scripts/ScriptSpotNonExistentRoutineGuids.java)
illustrates how to pair each list entry with its name in `RoutineNames`.

| Result | Evidence |
|---|---|
| `exact` | One placement matches the entire ID. |
| `ambiguous` | The full ID has duplicate definitions. |
| `start_counter_mismatch` | A list entry differs only in the counter from the resolved start point for the same role. The start name occurs once at that index. |
| `counter_mismatch` | Only the core matches a single placement, without that start confirmation. |
| `multiple_counters` | More than one placement ID shares the core and none matches in full. |
| `also_in_template` | No placement shares the core. A template uses this full ID in the same role. This alone cannot establish inheritance or a placeholder. |
| `absent` | Any remaining missing point. |

`distinct_missing_ids` and `top_three_occurrences` summarize missing full IDs
across both source categories, excluding ambiguous definitions. No counter
is discarded or repaired. The audit never redirects a link by core alone.

`npc_templates` compares each NPC placement with work, rest or sleep points
to its own [creator template](https://github.com/georgeto/g3dit/blob/master/g3dit/src/main/java/de/george/g3dit/check/checks/CheckInvalidTemplateReferences.java#L29-L47).
`owners` counts placements once. A direct match uses the full creator ID.
A linked match follows explicit [template references](https://github.com/georgeto/g3dit/blob/master/LrentNode/src/main/java/de/george/lrentnode/template/TemplateEntity.java#L232-L280).
Missing, deleted, helper, duplicate or cyclic records and templates without
NPC navigation leave the comparison unavailable. Even when duplicate
headers agree on [all three routine points](../../reports/engine/2027-01-01-genome-routines/README.md#origins-of-the-75-unresolved-slots),
the creator's identity remains ambiguous.

`resolved` and `unresolved` count point occurrences by world lookup result.
Compare starts only with starts of the same routine and role. Pair list
entries by unique routine name and role, even if the order differs.
`same` requires all 20 bytes. Here `counter_mismatch` compares the point to
the template, while `different` means the cores differ. Unpaired or ambiguous
names and missing or ambiguous points have separate counts.
`top_three` restricts the unresolved NPC comparison to the three most frequent
missing IDs across both categories, breaking ties by ascending full ID.
These comparisons describe stored values. They cannot establish which point
the game selects at runtime.

### Routine selection

For live replay, resolve the NPC's placement ID first. If the owner
is absent, record the row as untested. A missing owner gives no evidence
about the destination the NPC would choose. Record which
[sector list](../../reports/engine/2027-01-01-genome-routines/README.md#local-sector-list)
was used for the replay. On the tested CP installation, the local list
in `Ini` takes precedence over the packed list at new game start.
A sector listed as `false` can still have resolvable owners. Keep all
archive rows regardless of the installation's local settings.

For a named routine, read the NPC placement's optional
`fields.routine_targets[routineName][role]`. Roles are `Working`,
`Relaxing` and `Sleeping`. Each value is the full 20-byte placement ID
encoded in hex. The importer pairs each array slot with its name by index.
Once all regions are indexed, it looks up the unique placement with the
same nonzero 16-byte core. This supplies the placement's counter even when
the list stores another counter. Both the NPC and the point must have
unique cores and definitions. Empty or repeated names, repeated slots
and targets missing from the archives produce no entry. A placement
that exists in the archives keeps its binding even when the running
game cannot resolve it. The importer omits empty maps.

The `routine_target` category counts bound roles across named rows. This
CP projection also runs on comparison inputs. It leaves `references`,
`links`, scalar start points and template fields unchanged.

Pass the placement fields, routine name, requested role and set of
currently resolvable full IDs to [`named_destination`](../../converters/gothic3/routines.py).
It prefers the direct target. When that target is bound but unavailable,
it tries the same routine's `Working` point. If neither resolves it returns
`None`. Use `role_at(species, hour)` to determine the requested role.
Refresh the set for each decision. A [static point](../../reports/engine/2027-01-01-genome-routines/README.md#static-targets-near-the-player)
can disappear and return while the routine name stays the same. Include
it whenever its ID resolves, even outside the processing range or when
`IsCachedIn()` is false.

For roles without a direct binding, only those listed in
`fields.routine_work_fallbacks[routineName]` may use work. The optional
list can contain `Relaxing`, `Sleeping` or both. The importer lists a role
when its slot is unset, has a zero core or lacks a matching placement,
and work has a unique binding. An ambiguous or repeated slot blocks
substitution. Reimport older catalogues to populate the map.

`routine_work_fallback` counts these conditional choices once per named
row and role. A species may never request a particular role. The count
does not measure visits, reservations or availability in a loaded sector.

The [CP replay](../../reports/engine/2027-01-01-genome-routines/README.md)
adds `routine_points.selection` when navigation placements carry
`gCNPC_PS.Species`. It applies CP rules to the input, including comparison
editions. The raw links, counts and losses retain their full IDs.

- `summary` separates replayed owners from ambiguous owners and unknown
  species. It reports whether at least two scalar IDs are valid and whether
  two resolve exactly. It also counts unique start names and named slots
  differing only in counter from an exact, same-role start point.
- `start` counts three scalar slots per owner. `named` counts three per
  routine name by array index. `unset` includes absent and zero fields.
  `invalid` has a zero core and a nonzero counter. `missing` has no matching
  core. A unique placement gives `exact` or `counter_only`. Duplicate
  definitions or multiple placements with the same core give `ambiguous`.
  Multiple references for one slot give `repeated_slot`.
- `hourly` holds 24 independent snapshots at integer game hours starting
  at midnight. `human_orc` groups these species by requested role.
  Both use the scalar points. A missing, invalid or unset sleep or relax
  point can give `work_fallback` for an exact working point. No remaining
  candidate gives `none`. Ambiguity and counter-only results remain
  undecided. These snapshots assume every eligible archive target is
  available and omit dispatch checks, reservations and movement.

### Limitations

The catalogue preserves source-space bytes. It does not convert an entire game to
native meshes or runnable rules. Some older world and component encodings remain
unsupported. The reader indexes named navigation targets, inventory references,
clip events and dialogue operands. Terrain, path networks, transition graphs,
settlement control, reputation changes, interface layouts and embedded fonts still
need semantic checks. Media counts refer to files. Speech matches use the longest
unambiguous token sequence in a filename and remain candidates. Animation selection
checks keyed names without validating playback or deriving transitions. Keep
[#2919](https://github.com/kaifaty/GothicAI/issues/2919) open for unresolved targets
and missing coverage.

## Gothic I diagnostic index

The [optional audit](../../docs/asset-migration-converter.md#gothic-i-coverage-audit)
keeps the sample package separate. Its sibling `base/catalog.jsonl` contains UTF-8 objects.
Every row has a kind and source. A loss carries a reason. A record carries a unique local key,
a relative path (empty for inline metadata), ordered links and a data object. Shared SDK
payloads use the same path for multiple records. Program symbols retain their index and, for
code, guarded effects and returns. Placements can carry lens flare and camera controller metadata.
The root audit supplies game, edition, language, counts, hashes and loss details. Keys only
resolve within that audit. This index has no ready-package consumer.

- Each entry in `routineCorrections` or `spawnCorrections` identifies the script and instruction
  (`script`, `pc`), original name (`requested`) and linked waypoint key (`destination`).
  New entries include `siteHash`, the SHA-256 of the script key and original event.
  Older audits verify against their original fields and set of reviewed sites.
  In a routine or corrected startup query, the event retains `requestedWaypoint` and uses the corrected
  literal in its last argument. The script links to each destination once. See the [Classic audit](../../docs/asset-migration-converter.md#gothic-i-coverage-audit).
- A placement with `lensFlareIndex` also links to the flare archive. The zero-based index
  selects a matching name in `data.presets`. Each preset preserves the ordered textures,
  types and numeric parameters. An absent upper range stays absent.
- `fallbackTexture` identifies the verified default texture used by a material when its
  original request is missing. Keep the requested name and the loss as well.
- `outputLocation` records carry a script path, one-based line and byte offset plus an
  output block reference. The selected dialogue library supplies the text.
- The splash screen uses an uncompressed bottom-up BGR24 TGA. `ancillary` records only
  describe source-control metadata, an empty marker and an executable patch by role,
  length and SHA-256. The converter never applies patches to the game.
