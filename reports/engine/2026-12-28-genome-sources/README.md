# Gothic III source study

[Import 3A](https://github.com/kaifaty/GothicAI/issues/2904) · [Gothic III](https://github.com/kaifaty/GothicAI/issues/2385) · [Shared contract](https://github.com/kaifaty/GothicAI/issues/2905)

Two readers agreed on the identifiers and positions of all 770 entities in the Trelis sample. The study follows a resident and a quest item through their source records. Only aggregates and an invented example are included.

## Selecting the same input

Record the edition, patch level, locale, Alternative Balancing (AB) setting and enabled modifications. The [Community Patch 1.7x addendum, sections 1.1.1–1.1.3](https://www.scribd.com/document/212511927/CP-1-7x-Manual-Addendum-for-Modders) describes this order for a given archive family. Later generations supersede earlier entries. Stop the numeric chain at the first gap.

| Layer | Base and subsequent generations | Active |
|---|---|---|
| Original | .pak, .p00, .p01, … | Always |
| Balance | .cpt, .c00, .c01, … | AB |
| Mod | .mod, .m00, .m01, … | Always |
| Balance mod | .nod, .n00, .n01, … | AB |

Do not extrapolate this to other editions or loose files. In the inspected [AdanosEdit resolver](https://github.com/ghostnomadmusic/AdanosEdit/blob/6a9390853219bea19b29d9eae57b8811f9a8f0be/g3/pak.go#L188-L212) the middle layer is a single .cpt whenever present. It omits the .cXX and .nod families. For a synthetic path present in .pak, .cpt and .nod only, the manual predicts .pak with AB off and .nod with AB on. This resolver would select .cpt in both cases. Make archive choice explicit before comparing parsers. Keep the winning archive, member, generation and digest in the private trace.

## Reader comparison by source

- [g3dit](https://github.com/georgeto/g3dit/blob/0b31aabbcc900f81acb7643540186f44a7dfbf5e/LICENSE) carries GPLv3. Use it as a separate reference editor. [AdanosEdit](https://github.com/ghostnomadmusic/AdanosEdit/blob/6a9390853219bea19b29d9eae57b8811f9a8f0be/LICENSE) carries MIT and provides another world reader. [G3Archive](https://github.com/gekonnn/G3Archive/blob/10a446be58f5ac40d9abb26b9102dc3cd402adb2/LICENSE.md) carries MIT and addresses the container layer. Its [header reader](https://github.com/gekonnn/G3Archive/blob/10a446be58f5ac40d9abb26b9102dc3cd402adb2/src/classes/G3Pak_Archive_Header.cs#L28-L48) distinguishes version, product, revision and offsets. These are repository license observations. Review dependencies and notices separately before reuse.
- [GenomeFile](https://github.com/georgeto/g3dit/blob/0b31aabbcc900f81acb7643540186f44a7dfbf5e/G3Utils/src/main/java/de/george/g3utils/io/GenomeFile.java#L18-L42) recognizes GENOMFLE and skips a version field while reading. The inspected [archive reader](https://github.com/georgeto/g3dit/blob/0b31aabbcc900f81acb7643540186f44a7dfbf5e/LrentNode/src/main/java/de/george/lrentnode/archive/ArchiveFile.java#L19-L67) expects version 83 and restores parent links by index. [.lrentdat](https://github.com/georgeto/g3dit/blob/0b31aabbcc900f81acb7643540186f44a7dfbf5e/LrentNode/src/main/java/de/george/lrentnode/archive/lrentdat/LrentdatFile.java#L22-L48) checks GENOMEDL. [.node](https://github.com/georgeto/g3dit/blob/0b31aabbcc900f81acb7643540186f44a7dfbf5e/LrentNode/src/main/java/de/george/lrentnode/archive/node/NodeFile.java#L28-L45) reads a version and handles an extra creator marker. Record the observed wrapper, archive and per-class versions independently. A reader warning about a version cannot establish support.
- [ArchiveEntity](https://github.com/georgeto/g3dit/blob/0b31aabbcc900f81acb7643540186f44a7dfbf5e/LrentNode/src/main/java/de/george/lrentnode/archive/ArchiveEntity.java#L42-L80) reads identity and both world and local matrices. Compare with [ParseWorldFile](https://github.com/ghostnomadmusic/AdanosEdit/blob/6a9390853219bea19b29d9eae57b8811f9a8f0be/g3/entity.go#L128-L205). The [Java GUID reader](https://github.com/georgeto/g3dit/blob/0b31aabbcc900f81acb7643540186f44a7dfbf5e/G3Utils/src/main/java/de/george/g3utils/io/G3FileReader.java#L139-L141) consumes 20 bytes. The Go entity copies the first 16 from a 20-byte field. Retain all source bytes including the trailing field, and compare the normalized identifier separately.
- [.tple](https://github.com/georgeto/g3dit/blob/0b31aabbcc900f81acb7643540186f44a7dfbf5e/LrentNode/src/main/java/de/george/lrentnode/template/TemplateFile.java#L25-L87) carries GENOMETP, header relationships and a string table. Compare the item and reference headers with the [Go template reader](https://github.com/ghostnomadmusic/AdanosEdit/blob/6a9390853219bea19b29d9eae57b8811f9a8f0be/g3/template.go#L3-L45). Keep instance identity separate from the optional creator reference. Resolve a creator against the reference header. Preserve instance properties and any [further template reference](https://github.com/georgeto/g3dit/blob/0b31aabbcc900f81acb7643540186f44a7dfbf5e/LrentNode/src/main/java/de/george/lrentnode/template/TemplateEntity.java#L67-L85). Avoid merging records by display name.
- Resolve [mesh submeshes](https://github.com/ghostnomadmusic/AdanosEdit/blob/6a9390853219bea19b29d9eae57b8811f9a8f0be/g3/mesh.go#L9-L25) through [material and texture references](https://github.com/ghostnomadmusic/AdanosEdit/blob/6a9390853219bea19b29d9eae57b8811f9a8f0be/g3/material.go#L22-L66). For inhabitants preserve [equipment slots](https://github.com/georgeto/g3dit/blob/0b31aabbcc900f81acb7643540186f44a7dfbf5e/LrentNode/src/main/java/de/george/lrentnode/util/NPCUtil.java#L34-L56), [actor parts and material switches](https://github.com/georgeto/g3dit/blob/0b31aabbcc900f81acb7643540186f44a7dfbf5e/LrentNode/src/main/java/de/george/lrentnode/classes/eCVisualAnimation_PS.java#L100-L123), and [bone indices and weights](https://github.com/georgeto/g3dit/blob/0b31aabbcc900f81acb7643540186f44a7dfbf5e/LrentNode/src/main/java/de/george/lrentnode/archive/animation/Chunks.java#L269-L304). A rest-pose mesh alone cannot verify skinning.
- Compare [info records](https://github.com/ghostnomadmusic/AdanosEdit/blob/6a9390853219bea19b29d9eae57b8811f9a8f0be/g3/info.go#L177-L210) with [quest records](https://github.com/ghostnomadmusic/AdanosEdit/blob/6a9390853219bea19b29d9eae57b8811f9a8f0be/g3/quest.go). Treat owner and quest names as scoped lookup keys. Preserve parallel command, entity, ID and localized text columns in order, including empty positions. Record missing and ambiguous matches. Determine whether the installation uses compiled data before assuming loose records are authoritative.

## Synthetic example for the SDK discussion

This invented graph uses a translation-only parent to expose double application of the parent transform. Coordinates are arbitrary source units. It is not a proposed binary layout.

```json
{
  "scope": "sample-zone",
  "template": {"itemHeader":"item.h","referenceHeader":"ref.h","mesh":"mesh.a"},
  "parent": {"id":"p","world":[10,0,0]},
  "actor": {"id":"a","ownerKey":"worker","parent":"p","local":[2,0,3],"world":[12,0,3],"rig":"r"},
  "rig": {"id":"r","parents":[-1,0],"influences":[[0,0.25],[1,0.75]]},
  "item": {"id":"i","creator":"ref.h","owner":"a","materialSwitch":1},
  "mesh": {"id":"mesh.a","materials":["plain","painted"]},
  "info": {"owner":"worker","quest":"job","commands":["speak","transfer"],"entities":["","i"],"textKeys":["line.1",""]},
  "quest": {"name":"job","requires":"i"}
}
```

Check that actor world position is [12,0,3], the second material is selected and the second command targets the item. Switching the creator to the item header, dropping an empty column cell or referencing node 2 must fail the example. The concrete mapping from source material switches to variants needs a rendering check.

## Trelis sample on disk

Steam build 1037023, executable 1.60.25931.29. The sample uses only the original archive family. No balancing or mod layers were present. This checks static data, including archived strings, without starting the game.

### Repeating the comparison

1. Index G3V0 archives by normalized case-insensitive member path, replacing earlier entries in generation order. For Projects_compiled the base exposed 8,066 paths. Of 786 entries in .p00, 781 replaced earlier entries. Both entries in .p01 replaced existing paths. This leaves 8,071 paths. Treat empty entries separately.
2. Select all paths containing Trelis (case insensitive) ending in .node or .lrentdat, including outdoor files. Read them with the pinned AdanosEdit Go resolver and ParseWorldFile above and separately with a temporary Python reader following the documented structures. The latter walks the archive directory, inflates compressed entries, reads the string table by offset, steps over sized properties and restores parent links. Both readers share format assumptions. g3dit and G3Archive were compared by source only. No reader code was added to Jivat.
3. Pair files by case-insensitive basename (unique in this sample) and compare SHA-256 of decompressed bytes, entity count and SHA-256 of the ordered concatenation of the first 16 identity bytes and three little-endian float32 world translations per entity. All three checks matched for all nine nodes and three dynamic archives. All had GENOMFLE version 1 and archive version 83, with GENOMEDL in the three dynamic files. The Python reader consumed the entire payload and string table in each.
4. Across 770 entities (79 NPCs, 248 creator fields present), all 770 identifiers were distinct at both widths. The final four bytes were zero throughout. All local and world matrices were finite. For 758 parent links, multiply the local translation row including its homogeneous component by the parent world matrix. Compare the first three components with child world elements 12–14. Maximum absolute component error was below 0.00126 source units. This verifies stored placement consistency. Absolute scale, handedness and conversion to SDK axes still need calibration against landmarks before importing geometry.

### Following one delivery quest

- Select the city resident targeted by a one-sword delivery with five linked info records and an orc rig. The resident's archive contained 143 records, 142 parent links and 45 NPCs. Match the resident's 20-byte creator to the template reference header. The quest delivery key resolves separately to the sword template by name. No placed instance of that sword was identified by creator in the twelve files. The delivery requirement alone does not establish inventory ownership.
- For both templates the two archive readers returned identical bytes by SHA-256. Both had GENOMFLE 1, GENOMETP 62 and reference header version 62. Use ParseTemplate to resolve the sword's .xcmsh. ParseMesh returned one part with 1,938 indices. Its .xshmat yielded two texture stems, each with a unique matching .ximg basename. This checks references only, without evaluating shaders.
- Follow the resident's main, body and head animation slots from .fxa names to .xact actors. Body and head both requested switch 4. All 112 main skeleton nodes (one root) matched by name and parent in both parts. Body had 123 nodes, 5,276 skinned vertices and 9,760 influences on 54 nodes. Head had 113 nodes, 2,251 vertices and 2,599 influences on five nodes. All weighted nodes existed in the main skeleton. No invalid indices or unweighted vertices were found. Maximum absolute deviation of the weight sum from one was below 9e-8. Bind transforms, motion playback and rendered variants remain unverified.
- Index the archived quest definitions by name. All 2,884 nonempty quest references among 4,381 infos resolved uniquely against 641 definitions. Four of the five selected infos named the resident as owner. Preserve the other speaker and the five distinct condition codes. Splitting all six script columns while retaining empty cells gave equal widths per record and 27 rows in total. The actions include setting an event, granting currency and enabling teaching. They describe possible transitions. Execution order across infos and resulting game state were not tested.
- All 24 distinct speech keys matched exactly once in the archived string table. Its language header lists five languages without Russian. A fixed ninth-slot lookup would miss every key here. Preserve the declared language order, empty values and unresolved translations. This does not establish the active runtime localization or precedence of compiled caches.

### Requirements for the shared contract

Keep scoped stable identities for instances, reference headers and assets, explicit parent and creator edges, a declared coordinate basis and units, and ordered material, rig and skin bindings. Keep the original identifier width, template overrides, condition codes, column positions, event targets and locale mapping in versioned source extensions. Report ambiguous joins and unsupported versions. Neither a ZenGin object tree nor a Daedalus program is required for these records. The next [Genome importer](https://github.com/kaifaty/GothicAI/issues/2917) must repeat the placement check after basis conversion.
