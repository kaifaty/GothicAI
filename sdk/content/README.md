# Portable content package v1

## How it works now

Run the standalone check with Python 3.9 or later from the repository root.

```sh
python3 -I sdk/content/validate.py sdk/content/example
```

Copy [validate.py](validate.py) and the [example directory](example/manifest.json) anywhere to repeat it. Exit status 0 means the manifest, resource hashes and declared graph passed. Errors identify the offending key or field on stderr. Running this check leaves the launcher and existing bases unchanged.

For Gothic II, follow the [standalone build and package instructions](../../docs/asset-migration-converter.md#standalone-gothic-ii-package). The [producer](../../converters/gothic2/package.py) runs this validator before publishing. See [the Gothic II mapping](mapping.md#the-gothic-ii-package) for the combined base, videos and placement IDs. The [C++20 libraries](native/cmake/offline/CMakeLists.txt) provide shared record readers and capture tools. The Python validator needs only the standard library.

### Distribution checks

The game archive includes `sdk/content/validate.py`. Its `validate(directory)` function returns the checked manifest. The tools archive includes a matching copy beside `content-convert`. Both packers reopen each archive and verify its inventory, notices, file hashes and SHA256SUMS before moving it into the output directory. Windows manifests list non-binary files under `resources`.

Use the manual Release workflow with `release: none` to check a platform without publishing. The smoke check runs the unpacked tools on a synthetic world and prepares the author example with only the coordinator and validator present. The SDK reader from the game archive follows the instance and template to the text resource. This checks data access. A playable world still requires a game adapter.

For Gothic III, the [region command](../../docs/asset-migration-converter.md#gothic-iii-region-sample) publishes SDK v1 instances named by their complete source IDs. The shared placement template links the region files. The selected resident's template uses the reference header ID and links the source template, actors, materials and `resident.json`. The optional `gothic3:genome` extension preserves these files for game-specific readers. Its version 1 binding records ordered primary and alternate slots, material resource IDs, switches, rig hierarchy and capsule geometry. Placements, capsules and bounds use SDK space. Raw Genome payloads keep their original coordinates.

With [a delivery quest and motion](../../docs/asset-migration-converter.md#following-a-delivery-quest), optional extension `gothic3:quest_links` version 1 also links the item templates, motion and `gothic3:story` resource (`story.json`). Its `instance` joins the resident binding. Inventory entries retain the source item and template IDs. The separate `delivery` points to an SDK template. The motion index records channels and the original clip resource. The quest keeps condition fields, dialogue rows, journal keys and localized values in source order. The shared validator checks the package graph and hashes. Run `check-story` for the additional Genome checks. This extension supplies source evidence for one delivery without simulating quest state.

All Gothic III imports use the [Community Patch 1.75.14 reference](../../docs/asset-migration-converter.md#gothic-iii-reference-installation) by default. The `gothic3:genome` extension records `sourceVersion`, `balance` and `reference`. The [audit](../../docs/asset-migration-converter.md#gothic-iii-coverage-audit) reports the source edition as `version` alongside the same two flags. It places an SDK v1 evidence package under a private report directory. Its [diagnostic index](mapping.md#gothic-iii-diagnostic-index) records source members, graph links and losses. It cannot replace an installed base.

### Directory contract

Each directory has a UTF-8 JSON object in `manifest.json`. Use unique JSON member names. All fields below are required unless marked optional. See the [mapping and rebuild criteria](mapping.md) for codec choices and game boundaries.

- `schema` is integer 1. This governs the interchange format independently of SDK v4, importer revision and derived cache keys. Readers reject other versions. New fields within v1 must be safe to ignore.
- `coordinates` is `right-handed-y-up-cm`. Use centimetres, +X right, +Y up, +Z toward the viewer. Producers convert source transforms and geometry to this basis once. Existing binary codecs retain their own documented space and require a matching adapter at decode time.
- `locales` is an ordered array of unique language tags, possibly empty. Use 2–8 ASCII letters followed by zero or more hyphenated groups of 1–8 ASCII letters or digits. Tags differing only by case collide. References use the exact spelling. A game supplies any fallback policy.
- `resources`, `templates`, `instances` and `extensions` are arrays of objects. Their `id` values share one namespace and match `[a-z][a-z0-9_]{0,63}:[a-z0-9_./-]{1,128}`. A key is opaque. Bind it to a stable source identity or authored name. Preserve the binding across installation moves, language changes and reordering.

### Records

| Array | Fields in addition to id |
|---|---|
| resources | `path` relative to the package, nonblank `codec` identifying the payload format, lowercase `sha256` of the exact file bytes and optional `locale`. Use separate keys for different translations. |
| templates | Ordered `resources` array of resource IDs. Preserve slot order and repeated references. |
| instances | `template` ID, optional `parent` instance ID and local `transform`. Parents form an acyclic forest. |
| extensions | Positive integer `version`, boolean `required` and ordered `resources` array of resource IDs. The extension ID and version select the game-specific interpretation. |

A transform has 16 finite numbers in column-major order acting on column vectors. The final row is [0,0,0,1]. Translation starts at index 12. Compose parent world times local. Root transforms are world transforms. The example places a sign one metre along +X.

Use slash-separated file paths with ASCII letters, digits, underscores, hyphens and internal dots. No leading or trailing dots, duplicate case-insensitive paths, manifest references or targets outside the directory. Ship regular files. Only listed files contribute to the graph. The digest checks consistency with the manifest, without authenticating its origin.

### Compatibility and limitations

A reader must reject any required extension ID and version pair it cannot interpret. This core validator implements no game extensions. It skips the semantics of optional extensions while still checking their resource references and file hashes. Preserve opaque optional records and payloads when republishing. Essential dependencies cannot hide in optional fields.

Payload decoding, embedded references, game semantics and reproducible regeneration require the corresponding tools. A minimal author package can pass without supplying a complete game. See the [CLI tests](../../scripts/tests/test_content_package.py) for corruption and compatibility examples.

## Plan and log

[Import contract #2905](https://github.com/kaifaty/GothicAI/issues/2905) introduces the manifest and standalone validation. [Version separation #2906](https://github.com/kaifaty/GothicAI/issues/2906) covers the existing base and cache compatibility checks.

[Standalone Gothic II import #2910](https://github.com/kaifaty/GothicAI/issues/2910) moves shared codecs and offline capture into `sdk/content/native` and adds the first ZenGin package producer.

[Gothic III import #2917](https://github.com/kaifaty/GothicAI/issues/2917) adds an independent Genome reader and repeatable regional sample.

[Character links #2918](https://github.com/kaifaty/GothicAI/issues/2918) adds an offline inventory, animation and dialogue check to that sample.

[Coverage audit #2919](https://github.com/kaifaty/GothicAI/issues/2919) extends enumeration and offline selection to an installation. The remaining coverage gaps keep the audit incomplete.

The [routine point diagnostics](mapping.md#routine-points) in #2919 distinguish repeated template values from counter mismatches. Rebuild older reports before running `verify` with this version.

The [legacy world follow-up](../../docs/asset-migration-converter.md#legacy-world-follow-up) in #2919 recovers placements in ten members and distinguishes header-only and unfinished dynamic layers.

The [NPC template comparison](../../docs/asset-migration-converter.md#npc-template-comparison) in #2919 checks stored points against each NPC's creator without changing navigation links.

The [CP 1.75.14 audit](../../docs/asset-migration-converter.md#gothic-iii-coverage-audit) in #2919 uses one source check for regions, character links and installation coverage.
