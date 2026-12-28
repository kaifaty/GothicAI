# Their own fragments of indexed barrel GLB

2026-10-20.  2: `NW_HARBOUR_BARREL_01` is loaded from our GLB and broken down into our 12 parts. Without an index, the same script breaks the original with its former shards. The working directories of content and original cache have not changed; there is no automatic switching on.

| Variant | Before the punches | After the punches |
|---|---|---|
| Our GLB and `.fracture` v2 | ![Our barrel](own-before.jpg) | ![Our shards](own-after.jpg) |
| Original and cache v1 | ![The original barrel](original-before.jpg) | ![Original fragments](original-after.jpg) |

JPG reduced to 640×480 for reporting only (source frames — PNG 800×600). Footage viewed: its barrel is visible procedural rivets, hoops, lid and their fragments; original - the former material and shape of parts.

## What changed

[`scripts/fracture.sh content <каталог> [--verify]`](../../../scripts/fracture.sh) selects indexed visuals from the table of degradables. A separate `fracture-gltf-extract` calls the same `common/gltfmesh.cpp` as the game and transfers its own positions, normals, UV and materials from the previous Voronogo cutting.  Gothic, MRM, Resources and GPU archives are not required. The main material of our mix covers the slices; the external edges retain the original material and UV.

The result is neighboring `meshes/test/nw_harbour_barrel_01.fracture`. After the title of the 2 version is recorded `source 10904 894eb41f`. Size and `zlib.crc32` refer to the image of GLB bytes that is transmitted to the converter. The engine retains the size and `mz_crc32` bytes of successful GLB boot and accepts only matching v2. If there are no fragments of destruction missing, error or mismatch, `Log::i` is limited to one message per visual. The swap never uses the original cache; original and MRM after GLB error read the previous v1.

## Cutting

Content created unchanged [`make_test_barrel.py`](../../../scripts/meshes/make_test_barrel.py): proprietary geometry and procedural DDS, without the vertices and pixels of the original. Real `content` and `content --verify` on Ryzen via `gq quick`, 2 flow / 2 GiB. Sources/Assembly – `~/gothic-ai/own-meshes/check-codex-own-meshes-fracture/`, Content — `~/gothic-ai/own-meshes/fracture-content/`. Parameters: 12 cells, seed 601, numpy 2.3.5, scipy 1.16.3.

| Indicator | Ours GLB / v2 | Original v1 cache, read only |
|---|---:|---:|
| Parts | 12 | 12 |
| Size of shell, cm³ | 484016,167158 | 451518,619216 |
| Total volume of parts, see³ | 484016,193579 | 451518,636381 |
| Parts/shell | **1,000000055** | 1,000000038 |
| Size `.fracture`, byte | 427903 | 185083 |
| Materials | `OWN_TEST_BARREL_WOOD.TGA` | `NW_CITY_BARREL_01.TGA` |

The converter outputs the 224 triangle GLB; the result contains the 1106 triangles. All 12 parts are tested for closure, consistent bypass and bulge of serialized float geometry. `--verify` slicing: SHA-256 `40e76f1fedf00de950fea39c0e2dd32024cbec84dfbb8b1f4a98ecf265bc6f9e`. In the `strace -f -e trace=open,openat` mode `content` — **0 discoveries of `.MRM` and `.VDF`**. Original numbers are taken from existing numbers `.fracture` and `validation.csv`; there was no re-cutting of the original.

## Game check

Ryzen 3950X / RTX 3080, Vulkan, RelWithDebInfo, code `5c10f1fe`, engine digest `deca01517614`. [`own-mesh-fracture.bench`](../../../scripts/bench/own-mesh-fracture.bench) uses a ready-made `destruction2 setup barrel 1h` production from `destruction-step2-melee`: fresh NEWWORLD, seed 73013, noon, regular visual barrels in the open area near the `NW_PATH_TO_MONASTERY_08`. The power of 100 hero, damage to the staff sword 40; the breakdown goes through the events of the actual impact animation. There's no direct damage call by the test bench.

Both final games are run sequentially via `BENCH_HOST=ryzen scripts/bench.sh` and `gq quick`, with absolute output and census paths. `GOTHIC_AI=0`, `JIVAT_TEXTURES=`, `MOVABLE_VOBS=1`, `DESTRUCTION=1`; the original cache was sent to launcher for read/copying only in isolated run. `RYZEN_CLEAN_IDLE_HOURS=0` shut off the catalogues. Launcher used his own staff catalogue `e2e/own-meshes-fracture`; the results are copied to `.bench/own-meshes-fracture/own-final` and `original`  worktree.

| Verification | Ours GLB, `20261020T124112Z-67676` | No index, `20261020T124157Z-68873` |
|---|---:|---:|
| Exit | 0 | 0 |
| Accepted attacks/hits | 2 / 2 | 2 / 2 |
| Broken test bodies | 1 | 1 |
| Parts in the breakdown event / checkpoint | 12 / 12 | 12 / 12 |
| Health after breakdown | 0 | 0 |
| Time of event breakage test bench, ms | 3200 | 3200 |
| Discovery `NW_HARBOUR_BARREL_01.MRM` | **0** | 1 |
| Discovery `NW_CITY_BARREL_01-C.TEX` | **0** | 1 |
| Discovery `NW_CITY_BARREL_01.TGA` | **0** | 0 |
| Replacement of target barrel mix | 1 | 0 |

It's on his barrel `NW_HARBOUR_BARREL_01.MRM → meshes/test/nw_harbour_barrel_01.glb`, `opens=1`;  `OWN_TEST_BARREL_WOOD.TGA → materials/test/barrel_wood.dds`, `opens=13` (whole barrel and 12 parts).

**Overall texture of the world.** Other NEWWORLD visuals are also used `NW_CITY_BARREL_01.TGA`. To ensure that the full game census has zero openings of this texture, only in the `materials.json` test this name is additionally directed to our procedural game `test/barrel_wood.dds`; census shows 15 references to this substitution. Own GLB and all its parts use a separate name `OWN_TEST_BARREL_WOOD.TGA`, which is verified in the file and engine tests. In the control game, `JIVAT_CONTENT=` disables both indexes, so the original gets its material. Generator and Work Content Unchanged.

The `20261020T122946Z-46709` prep run has already smashed our barrel with two strikes on 12 parts, exit 0. He identified one discovery of the overall texture by other visuals and the absence of the last PNG: asynchronous `shot` did not have time to finish the script. Expectations for 100 ms after the images and the specified recording of the test material are added; both final couples are filmed with a new script. There were no failures of the destruction mechanics itself.

## Code checks

- Prescribed `bash /private/tmp/claude-501/-Volumes-DevSSD-Dev-projects-gothic--claude-worktrees-competent-mahavira-60dad2/318ee011-1b1c-4418-b85a-222b6f236b6c/scratchpad/own-meshes/check.sh`: **exit 0 first-time**. Unittest generator 11/11; Ryzen via `gq quick`: `gothic-mesh-gltf-test` **3319 check-up**, `gothic-material-texture-test` **133**, both exit 0.
- The engine test checks v2 with the correct identity, incorrect CRC32 and size, lack of sidecar, abandoning v1 for substitution original v1 without index, broken/missing/unsupported GLB with spare MRM and previous cache. Changing GLB on the disk after download does not change the saved identity of the bytes read. Parts and one message per visual are also checked.
- `uv run --quiet --no-project --with numpy==2.3.5 --with scipy==1.16.3 python -m unittest discover -s scripts/fracture -p 'test_*.py' -v`: **3/3**, exit 0.  `source` string, serialized geometry, rejection of foreign GLB (including same size as other CRC), v1 and `content` isolation from Gothic/original cache installation.
- `git diff --check` and `bash -n scripts/fracture.sh scripts/bench.sh`: exit 0. Complete regression was not started on a given scope of work.

## Repeat

Cut and assemble on Ryzen through `scripts/gq`; the absolute content directory must be created by the generator before the launch:

```sh
scripts/fracture.sh content /absolute/test-content
scripts/fracture.sh content /absolute/test-content --verify
```

After copying the test content with fragments in this worktree add the described record of the general material and run from the root:

```sh
TASK_ROOT="$PWD/.bench/own-meshes-fracture"
python3 - "$TASK_ROOT/content/materials/materials.json" <<'PY'
import json
from pathlib import Path
import sys
path = Path(sys.argv[1])
index = json.loads(path.read_text())
index['NW_CITY_BARREL_01.TGA'] = {'albedo': 'test/barrel_wood.dds'}
path.write_text(json.dumps(index, indent=2) + '\n')
PY
BENCH_HOST=ryzen RYZEN_CLEAN_IDLE_HOURS=0 RYZEN_WORKTREE=own-meshes-fracture \
  WORLD=NEWWORLD.ZEN MOVABLE_VOBS=1 DESTRUCTION=1 GOTHIC_AI=0 JIVAT_TEXTURES= \
  JIVAT_CONTENT="$TASK_ROOT/content" \
  JIVAT_CENSUS="$TASK_ROOT/own-final/census.json" \
  scripts/bench.sh own-mesh-fracture "$TASK_ROOT/own-final"
BENCH_HOST=ryzen RYZEN_CLEAN_IDLE_HOURS=0 RYZEN_WORKTREE=own-meshes-fracture \
  WORLD=NEWWORLD.ZEN MOVABLE_VOBS=1 DESTRUCTION=1 GOTHIC_AI=0 JIVAT_TEXTURES= \
  JIVAT_CONTENT= JIVAT_CENSUS="$TASK_ROOT/original/census.json" \
  scripts/bench.sh own-mesh-fracture "$TASK_ROOT/original"
```
