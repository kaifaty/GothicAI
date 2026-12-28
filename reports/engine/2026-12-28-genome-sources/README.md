# Gothic III source study

[Import 3A](https://github.com/kaifaty/GothicAI/issues/2904) · [Gothic III](https://github.com/kaifaty/GothicAI/issues/2385) · [Shared contract](https://github.com/kaifaty/GothicAI/issues/2905)

**Evidence so far.** This compares published reader implementations. The Trelis sample, patch configuration, runtime transforms and actual source versions still require a local installation. No third-party reader was executed or incorporated into Jivat. No original data appears in this report.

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

Check that actor world position is [12,0,3], the second material is selected and the second command targets the item. Switching the creator to the item header, dropping an empty column cell or referencing node 2 must fail the example. The concrete mapping from source material switches to variants needs a real sample.

## Remaining Trelis checks

1. On a private copy, inventory the active archive generations and select one placed resident, one nearby static reference and the resident's item. Freeze the exact bytes for each reader. Compare counts, versions, identity fields, template resolution and hierarchy. Report a missing reader capability explicitly.
2. Compare raw axes, local and world transforms, parent composition and distances against two visible landmarks. Establish handedness and units from observation. Trace one material to its textures, check a joint hierarchy and validate influence indices and sums per vertex.
3. Link a dialogue owner to the resident and the quest to its definition. Verify conditions, ordered actions, item references, localization and resulting state. Separate static links from executed behaviour.
4. Publish only aggregate matches, differences and limitations. Keep original identifiers, dialogue, coordinates, extracted files and reader logs private. Do not mark the shared contract ready on source inspection alone.
