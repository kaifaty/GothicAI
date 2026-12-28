# Pilot Megascans: Bulk and ground

Testing, 2026-11-06. Work content is not included. Scan files are outside git: Fab license prohibits sharing them separately. It's just code, numbers and conclusions. Video of the results: [23 000 scanning again free](https://youtu.be/Y_78G-7cVJQ).

## Goal

Find out on a real frame from the game, what the scans give Khorinis and what it costs, and whether the place becomes a stranger. Reception – the user’s eye on a couple of frames and a clip, numbers only limiters.

## What you tried

| | Original | Scan |
|---|---|---|
| The boulder at Lobart Farm | `NW_NATURE_STONE_BIGHIGH_01`: 40 triangles, 6,5 × 2,9 × 6,4 m, 85 pieces in Khorinis, texture 512 px | Megascans: 44 060 triangles, 4096 px, height 2,54 m vs 2,94 |
| Forest land | `NW_NATURE_WALDBODEN_03`: 512 px  5 m | Forest Floor, Megascans: 3 × 3 m, 8K at source |
| Bulk, free scan check | same | `boulder_01` with Poly Haven (CC0): 1,3 × 1,8 × 1,0 m increased by 3,4 times, 61 010 vertices in GLB |

## Summary

**The block is working.** No hole, color adjusted to the average of the original. The shape is different: a split stone with a canopy instead of a smooth dome. Blender  12 000 triangles gave folds and holes, so simplification of the MeshLab; below 44 thousand it has not fallen, hold the seams UV.

**The Earth did not come out the first time, but one scan of many was tested.** Close to convincing, from afar, the original is better than all three options: as is, with a adjusted color and with spots of the original. Painted grass with fern transmits volume that is not in a flat soil scan. It seems like you need a real herb (4 [schedule](../../../../docs/graphics-plan.md)) rather than a third round of color correction.

**CC0 fits.** Stone with Poly Haven of the same class: the relief is larger, but the color is more colorful, moss is not, from the angle of 225° silhouette is like a stack of tiles, and the increase makes cracks large. One scan was tried, no selection was made. Megascans gives the choice and blocks of the desired size without magnification, CC0 gives the distribution without conditions Fab.

## Cost

Ryzen, RTX 3080, 1080×1920, the block fills the frame, 30 s:

| Set | Scene, Ms | Class of the line |
|---|---|---|
| Original | 9,95 | quiet |
| Megascans | 9,78 | quiet |
| Poly Haven | 10,08 | not quiet, the difference is within noise |

The lump takes 44 MB of texture vs. less 1 MB. In the frame one such block: Mac and many blocks are not measured at once, there are no 85, LOD for GLB all over the world.

## Pitfalls

- **Limit GLB.** The engine takes no more 65 535 positions and 65 535 vertices with attributes on the material (`Jivat/common/gltfmesh.cpp`). Above the limit, he writes `meshes: unable to replace` and silently shows the original, so after shooting, look for this line in the video `game.log`.
- **The tight sweep keeps simplification.**  Poly Haven scan not simplified with preservation UV. The work path is simplification without UV, new sweep and bake color, normal and ORM: `scan_decimate.py ... plain`, then `scan_rock.py --diffuse --arm`. The simplification itself has almost failed (66 122 → 65 526 triangles), the reason is not disassembled.
- **The middle color is only counted on baked teksels.** Black slits of the sweep knocked down the gain: 1,37/1,92/1,48 instead of 0,76/1,06/0,82, and the stone came out too light.
- **`rock_moss_set_*`  `rock_face_*` with Poly Haven is not a block:** it's a scattering of rocks and slivers. The size in the card there refers to the layout.

## How to reproduce

Scans are placed by hand in `~/.local/share/gothic-ai/content-sources/`.

```sh
uv run --no-project --with numpy --with pillow --with scipy python scripts/content/megascans_pilot.py check
uv run --no-project --with numpy --with pillow --with scipy python scripts/content/megascans_pilot.py build megascans-pilot-3 --size 4096
uv run --no-project --with numpy --with pillow --with scipy python scripts/content/polyhaven_pilot.py polyhaven-pilot-1
BENCH_HOST=ryzen TEMPEST_WINDOW_SIZE=1080x1920 JIVAT_CONTENT=<набор> scripts/bench.sh scripts/bench/megascans-pilot.bench <папка>
```

`megascans-clip.bench` fly-by. Empty `JIVAT_CONTENT=` gives the original. Copies of scans on Ryzen removes `scripts/ryzen.sh clean`.

## Conclusion for content

The basis to take from CC0, Megascans keep in reserve. Supply scheme for Fab scans in [`docs/content-delivery.md`](../../../../docs/content-delivery.md#decisions), not yet done.
