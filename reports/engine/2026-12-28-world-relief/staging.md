# Regional relief staging (#2944)

## How it works now

Compose a fresh materials root for offline review. Use the
[inventory](README.md) and [map comparison](materials.md) to choose
the stone. The [assignment list](../../../scripts/content/world/relief_sets.py)
maps 57 exact keys to 14 palettes. Twelve held keys remain unchanged,
including the glacial cave walls, carved surfaces and shared fireplace
textures. A cold marble scan loses the translucent streaks of cave ice.
The five snow-covered mountain keys are separate from that ice.
The static stalagmites sharing STEIN_03 need a support check in the game.

Keep the pilot ground, grass and road records including their original
rut coordinates. Preserve existing UVs and authored joints on masonry
and paving. Do not write to the installed root. This is a material layer,
without the arch patch or a change to the player settings.

### Recipe

Start with the three-region base used for #2940 and the
[8K pilot](../../content/2026-11-landscape-pilot/b3-rock-material.md#shared-projection-gradients-2857).
Use Python 3.11+, NumPy, Pillow and SciPy. For each new Poly Haven source
save the 2K PNGs as `$SOURCES/<id>/{Diffuse,nor_gl,arm,Displacement}.png`.
Use the matching entries of `https://api.polyhaven.com/files/<id>`,
checking the published file sizes and MD5s. No model or seed is involved.
The manifest records SHA-256s of these files and the local colour references.
The inherited maps are identified by their output hashes and pilot index.

```sh
python3 scripts/content/world_relief.py "$SOURCES" "$BASE/textures" "$PILOT/materials" "$OUT"
```

All new scans use the [Poly Haven CC0 licence](https://polyhaven.com/license).
Original DDS supply colour means only. Keep the staging set local under
the same restrictions as the inherited pilot. Period is the physical
width of the warped two-repeat tile. Range is white minus black, with
white outward and centre 0.5. Use at most eight subdivisions.

| Source | Palettes | Period m | Range cm | DDS side |
|---|---|---:|---:|---:|
| [marble_cliff_03](https://polyhaven.com/a/marble_cliff_03) | warm pilot | 11.50 | 24 | 8192 |
| [marble_cliff_01](https://polyhaven.com/a/marble_cliff_01) | grey, ice | 8.60 | 18 | 4096 |
| [marble_cliff_02](https://polyhaven.com/a/marble_cliff_02) | brown, dark | 13.60 | 22 | 4096 |
| [marble_cliff_06](https://polyhaven.com/a/marble_cliff_06) | moss, mountain | 16.28 | 24 | 4096 |
| [rock_face](https://polyhaven.com/a/rock_face) | cave, volcanic | 4.76 | 12 | 2048 |
| [rock_face_03](https://polyhaven.com/a/rock_face_03) | green, maya, red | 5.40 | 14 | 2048 |
| [cliff_side](https://polyhaven.com/a/cliff_side) | canyon, ochre | 3.66 | 10 | 2048 |

Use half-size sources for the three short repeats. They still provide
at least 379 texels/m. The longest period gives 252 texels/m.
Keep the warm close-up control at its validated resolution. These are
staging choices, subject to visibility and memory checks. Rotate the first
grey scan and its tangent vectors by 90° to align beds. Target 75% of
the original mean in linear RGB for the new palettes. Check tint under
game exposure before adopting it.

[Rock baking](../../../scripts/content/rock_relief.py) flips OpenGL Y
for downward V and combines residual detail with the slope of the
6 mm filtered height. Apply the same two periodic shears to all maps.
Store colour as BC1, DXT5nm X in alpha and Y in green, and linear
AO/roughness/metal/height as BC3. Keep the second layer's own height
rank in ORM blue for the existing 4 m grass and new 2 m
[snow_02](https://polyhaven.com/a/snow_02) masks. Snow reuses the grass
edge rule with per-mip ranking. Neither mask consumes rock alpha.

### Checks and rollback

Rebuild in an empty directory and compare `relief.json`, `rollback.json`
and `materials/materials.json`. All three matched, including every DDS
digest. Restore non-null values in the rollback table and remove keys
with null values to recover the input index. The reconstructed index
matched the pilot. Switch back to the untouched pilot root for rollback.

After the #2946 fix all 73 maps resolve and have complete block-compressed mip chains.
In a 2048² top-left sample of each rock, decoded XY normals agreed in sign
with height slopes on at least 98.3% of samples with absolute dot product
above .002 (unscaled central differences). Both mask channels span 0–255.
See `~/.local/share/gothic-ai/relief2938/2944/` for `originals.jpg` (initial groups before palette review),
`long44.jpg` (four repeats under oblique light), `final/check.jpg`
(close crops), `final/metrics44.log` and `verify44.log`.
The canyon ledge and grey diagonal are recognizable at each repeat.
Check them on long regional walls. The offline light is a diagnostic
and cannot assess streaming or shadow stability.

The loader caches material textures by resolved path and interpretation.
Palettes of a scan reuse normal and ORM. Each extra colour costs
2.67 MiB at 2K or 10.67 MiB at 4K. Full chains of the warm rock, grass,
new regional maps including snow, road and meadow total respectively
213.33, 42.67, 253.33, 24.67 and 37.33 MiB. That is 571.33 MiB of
unique payload, versus 3360.67 MiB summing references. Excludes GPU
alignment, residency changes, mesh data and the rest of the world.

## Plan and log

2026-12-28. Reject a single canyon tint and the same green for both
temple stone and red rock. Split the colour references. Keep the original
snow boundaries and forest bands via UV-controlled second layers.
A camera inventory estimates visibility before installation. It ranks
the reverse Akil road first with 27 referenced maps and 353.33 MiB
of full chains. Verify residency separately in #2945.

2026-12-29. [Khorinis assembly](khorinis.md) exposed missing carpet
slices in both original packages. The initial checker made the same
mistake as the baker by traversing objects only. Include maps inside
arrays. An independent scan of all DDS references verified 73 files,
including all 61 original maps with identical hashes. The reverse road
now references 39 files (369.33 MiB). The earlier GPU figures describe
the original package.
