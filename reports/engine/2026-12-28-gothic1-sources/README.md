# Gothic I source inventory and Old Camp sample

[Import 1A](https://github.com/kaifaty/GothicAI/issues/2903) · [Full importer](https://github.com/kaifaty/GothicAI/issues/2384) · [Content contract](https://github.com/kaifaty/GothicAI/issues/2905)

A classic Steam installation with Russian resources was inspected on Linux. Input comprised the top-level Data archives and the compiled scripts and cutscene directories. ModVDF, saves and mod overrides were excluded. The converter and bundled ZenKit were built from 0f15e2c88. The baseline change in #2922 did not change the converter sources. Results apply to this installation. The retired [Gothic I mode](../../../docs/gothic1-differences.md) had unreachable branches. Its differences are useful questions for an edition profile, not proof of working import.

## Reading matrix

| Source | Observation | Boundary |
|---|---|---|
| VDF | Mounted 16 archives separately with ZenKit. Opened streams for 14,227 file entries, before overlay resolution. | This counts entries and checks access. It does not decode every payload or establish patch priority. |
| Compiled programs | `programs` and `verify-programs` passed for all eight sources without skips. The game script has 36,103 symbols. | Reading bytecode alone does not establish Gothic II class layout or gameplay compatibility. |
| Menu | The independent Daedalus reader counted 1,094 symbols in MENU.DAT, also covered by the eight program records. | Test menu bindings separately before enabling a playable profile. |
| Output units | `outputunits` and `verify-outputunits` passed for one library from nine candidates, with eight skips. The Gothic I reader found 7,360 OU.BIN blocks and 7,354 distinct names after ASCII case folding. | Preserve source identity and occurrence. A name-only map loses multiplicity. No claim of OU.CSL equivalence. |
| WORLD.ZEN | The existing `world` command exited 1 on a BinSafe raw-byte read. ZenKit detected Gothic I on the same input and loaded the mesh, VOB tree and navigation graph. | [The importer](../../../converters/zengin/baseimport.cpp) at the measured revision forced Gothic II. Successful reading with the correct profile rules out an unreadable world archive for this case. |
| Other ZEN files | The independent `zen` command stopped on an ASCII enum versus boolean mismatch. | Investigate object layouts per edition. This failure does not establish that every other ZEN file fails or has the same cause. |

### Recheck on a private worker

Set `TOOL` to the built content-convert executable, `GAME` to the installation and `OUT` to a new private directory. Keep all logs local. Run both negative probes independently and revisit their expected failures when the edition adapter lands.

```bash
set -eu
mkdir -p "$OUT"
for kind in programs outputunits; do
  mkdir "$OUT/$kind"
  "$TOOL" "$kind" "$GAME" "$OUT/$kind"
  "$TOOL" "verify-$kind" "$GAME" "$OUT/$kind"
done
"$TOOL" world "$GAME" WORLD.ZEN "$OUT/world" || echo "world failed ($?)"
mkdir "$OUT/zen"
"$TOOL" zen "$GAME" "$OUT/zen" || echo "zen failed ($?)"
```

The following measurements used temporary C++ probes against the vendored library. The commands above cover the converter rows only. To repeat archive counting, use a fresh [Vfs](../../../converters/zengin/vendor/ZenKit/include/zenkit/Vfs.hh) per archive, traverse directories recursively and call open_read on each file. For geometry, mount the worlds archive, open WORLD.ZEN and use the version-detecting [World::load](../../../converters/zengin/vendor/ZenKit/src/World.cc). Check the returned edition before walking references.

## One connected Old Camp sample

The example follows the resident who commissions a sword. It traces static references without executing the quest. It uses the character's daily routine to locate the hut. The world had zero saved NPCs, so looking only for an NPC object in the world would miss this association.

1. Inspect the NPC initializer in GOTHIC.DAT for the human visual and daily routine assignment. Decode the routine's four activity calls, retaining their order. The two distinct destinations each matched one waypoint. The points share a direct edge of length 518.235 source units and two edges to the rest of the graph.
2. Select VOB positions and triangle centroids within 500 source units in 3D of either destination. This selects 10 VOBs and 56 triangles. All nine referenced materials had texture names. Resolve each stem with the compiled texture suffix `-C.TEX` in the texture archives. All nine loaded with positive dimensions. Pixel decoding was not tested.
3. Across the world, count 2,784 waypoints, 3,500 edges, 14,049 VOBs, 55,439 mesh vertices and 106,722 triangles. The probe found no duplicate waypoint names, invalid edge endpoints, nonfinite object positions or out-of-range vertex, feature or material references. The 2,263 material records included 1,397 used by triangles.
4. Follow the human visual to its MDH hierarchy. All 34 nodes terminate at a single root without cycles. A run animation has 34 distinct valid tracks and 50 frames at 25 fps, with 1,700 samples. Its MAN checksum matches the hierarchy. A one-handed stance also matched all 34 nodes. These checks cover binding to the shared skeleton, not animation selection during a quest.
5. Follow the success dialogue's NPC, condition and information fields. In the condition, verify the item argument to the inventory check along with the day and running-state checks. The handler references the same item in the transfer call, writes the success state and awards experience. All three direct output calls in that handler matched library names with text and an audio name. The lookup retained the last block per folded name and did not verify uniqueness. Audio playback and branching behaviour remain unverified. Only interpret an integer as a symbol reference when the consuming field or call establishes its type.
6. Resolve the requested item's visual from the script's 3DS stem to the compiled MRM. Its 35 vertices and 48 triangles span two textured submeshes. Its longest dimension is 85.846 source units. The human hierarchy bounds are 169.193 units tall. With the centimetre convention the sword spans 0.858 m, the human bounds 1.692 m and the path 5.182 m. This checks relative scale without assuming that bounds equal standing height.

## Synthetic input for the contract discussion

The following invented identifiers and values illustrate relationships. They are independent of any proposed file layout. Preserve both the source symbol and the placed instance when assigning persistent IDs.

```json
{
  "profile": "sample-v1",
  "unit": "cm",
  "points": [{"id":"a","xyz":[0,0,0]}, {"id":"b","xyz":[300,0,0]}],
  "edges": [["a","b"]],
  "actor": {"id":"resident.1","template":"worker","routine":["a","b"],"rig":"rig.1"},
  "rig": {"id":"rig.1","parents":[-1,0]},
  "clip": {"id":"walk","rig":"rig.1","tracks":[0,1]},
  "item": {"id":"tool","mesh":"mesh.1"},
  "mesh": {"id":"mesh.1","materials":["metal"]},
  "dialogue": {"speaker":"resident.1","requires":"tool","output":["library",7],"changes":"task.1"},
  "quest": {"id":"task.1","from":"active","to":"complete"}
}
```

For #2905, distinguish missing external resources from missing local references. The template, material and output library above require external definitions. Reject a missing local destination or a track outside its rig. Preserve duplicate output names with distinct source positions. Keep edition-specific script state in the game extension.

For #2909, propagate the edition through world and [object serialization](../../../converters/zengin/asset/worldfromzenkit.cpp), [dialogue reading](../../../converters/zengin/basesources.cpp) and resource selection. Test the Gothic II path as a control. For #2915, verify actual spawn, script class bindings, quest outcomes, overlay order, media selection and repeated import. Treat currency, refresh behaviour and animation aliases from the retired mode as profile-specific candidates. This inventory does not establish a playable Gothic I package.
