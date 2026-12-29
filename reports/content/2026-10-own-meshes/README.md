# Static mixes: a barrel in the port

2026-10-20. Stand [`own-mesh-barrel.bench`](../../../scripts/bench/own-mesh-barrel.bench) on Ryzen 3950X / RTX 3080, Vulkan, 800×600. Procedural GLB is loaded instead of `NW_HARBOUR_BARREL_01.MRM`: the whole two adjacent copies of this visual in the port of Khorinis are visible on the frame. The control pair without the index matched all RGB pixels; average FPS branch relative to `main` — **−1,545%**.

| His barrel | Original |
|---|---|
| ![ GLB procedural barrel in port](own-barrel.jpg) | ![Original MRM barrel in the same perspective](original-barrel.jpg) |

JPG reduced to 640×480 for reporting purposes only. The difference numbers below are derived from the original PNG 800×600, before reduction and JPEG compression.

## Conditions

Branch engine code – `62cfcd63`, general script and start — `7bcb173f`. Base — `origin/main` `dcb639d60548de2dad6b6abcca137d27dcadccef`. It created a separate photo of the source via `git archive`, without switching the branch or creating another one worktree; it also features the same launcher and script. Both builds - RelWithDebInfo, `JIVAT_ENABLE_APP_CADENCE=ON`, one toolchain; the assembly was carried out through `gq quick` in `~/gothic-ai/own-meshes/check/`.

Fresh `NEWWORLD.ZEN`, noon, seed 73013, camera in the test environmentard ZEN id 19986 barrel, next to id 19987. `MOVABLE_VOBS=0`, `GOTHIC_AI=0`, `JIVAT_TEXTURES=`, `JIVAT_FRACTURE=`; UI and the effects are off the script. Content created by [`make_test_barrel.py`](../../../scripts/meshes/make_test_barrel.py) in the temporary catalog: own geometry and DXT1-text, 16 rivets and covers, `OWN_TEST_BARREL_WOOD` material, group `WOOD`. The working directory of content has not changed.

All five games are run via `BENCH_HOST=ryzen scripts/bench.sh`, with absolute output paths and a wide range of games `JIVAT_CENSUS`. The swapping was going through `gq quick`; four measurements without index - through `gq quiet`, after the background work is over, one game in order **A/B/A/B**. All exits — 0. `RYZEN_CLEAN_IDLE_HOURS=0` shut off the deletion of other people's folders.

## Inventory

Target name — `NW_HARBOUR_BARREL_01.MRM`. Number of discoveries – the sum of `files[].opens` of that name; substitution - `replacements` type recording `mesh`.

| Run | Index | Smack-switching | Openings of the original MRM |
|---|---|---:|---:|
| His barrel, `20261020T110855Z-43650` | procedural | 1 | **0** |
| A1, branch, `20261020T111349Z-12988` | `JIVAT_CONTENT=` | 0 | 1 |
| B1, main, `20261020T111417Z-13774` | `JIVAT_CONTENT=` | 0 | 1 |
| A2, branch, `20261020T111449Z-14801` | `JIVAT_CONTENT=` | 0 | 1 |
| B2, main, `20261020T111524Z-15517` | `JIVAT_CONTENT=` | 0 | 1 |

The switch is recorded `NW_HARBOUR_BARREL_01.MRM` → `meshes/test/nw_harbour_barrel_01.glb`, `opens: 1`. The texture was also changed once: `OWN_TEST_BARREL_WOOD.TGA` → `materials/test/barrel_wood.dds`.

## Comparison without index

The average difference is the average absolute deviation of all RGB components on the scale 0…255; maximum - the largest deviation of the component.

| Pair PNG | Average difference | Maximum | Altered pixels from 480 000 |
|---|---:|---:|---:|
| Controlling A1 / B1 | **0** | **0** | **0** |
| Repeated FPS measurements A2 / B2 | 0,000126389 | 25 | 7 |

A1, B1 and A2 is exactly the same. In the second `main` image, seven pixels are distinguished at the edges of geometry; repeat pair is not bitwise identical. The first control frame was taken to illustrate the original A1.

## FPS indexless

The script first shoots PNG, then turns on the normal game clock and measures the completed frames of the application without video capture. FPS = `frames / ((final_end_ns − start_ns) / 1e9)` from `appcadence.csv` and his JSON; last interval fully included. In all four windows `complete=true`, `overflow=0`; the before/after counters are the same: 1 model, 7395 parts, dead 0.

| Procedure | Build | Staffing | The real window, with | FPS |
|---|---|---:|---:|---:|
| A1 | branch | 4500 | 30,001658589 | 149,991708 |
| B1 | main | 4587 | 30,005882874 | 152,870023 |
| A2 | branch | 4546 | 30,006065998 | 151,502699 |
| B2 | main | 4601 | 30,002279047 | 153,355017 |

Arithmetic mean of two runs: **branch 150,747204 FPS**, **main 153,112520 FPS**. Change of change `(ветка / main − 1) × 100` = **−1,544822%**. This is the result of two runs to build in this angle, without inference about the price of the bootloader in other scenes.

## Code checks

The prescribed `check.sh` ended with the code 0: stdlib unittest generator — **11/11**; Ryzen, `gq quick`, `-Wall -Wconversion -Werror`: `gothic-mesh-gltf-test` — **1763 checks**, `gothic-material-texture-test` — **133**, both exit 0. Tests include `WATER` failure for `OPAQUE` and `MASK`, as well as a valid temporary cache of eight shards: without an index it loads, with a record of the swap - no, log once per visual. The fragments are not yet being generated. Separately `python3 -m unittest scripts.tests.test_ryzen.ContentTests` — **5/5**: directory load, empty/undefined value and transfer via bench; syntax of both shell-launcher checked.

After the F2 review, the protection of fragments is specified: it is valid only after a successful download GLB. With a bit, missing or unsupported substitution, the original MRM retains its cache and the ability to recover the stored destruction; the new regressions are described in [journal](../../../docs/own-content.md#plan-and-log). `check.sh` after the correction, it was completed on the first attempt 11 Python- tests 2163 checks on the interstitials 133 material Ryzen via `gq quick`. The game frames and FPS above are related to these builds; their input GLB is correct.

Repeat shooting your barrel from the root of the repository (both paths are absolute):

```sh
RUN_ROOT="$(mktemp -d)"
python3 scripts/meshes/make_test_barrel.py "$RUN_ROOT/content"
BENCH_HOST=ryzen RYZEN_CLEAN_IDLE_HOURS=0 WORLD=NEWWORLD.ZEN \
  MOVABLE_VOBS=0 GOTHIC_AI=0 JIVAT_TEXTURES= JIVAT_FRACTURE= \
  JIVAT_CONTENT="$RUN_ROOT/content" \
  JIVAT_CENSUS="$RUN_ROOT/with-index/census.json" \
  scripts/bench.sh own-mesh-barrel "$RUN_ROOT/with-index"
```

For the original, `JIVAT_CONTENT=` and another output directory are specified. For FPS — `RYZEN_BENCH_CLASS=quiet`; two launches of each assembly with the same scenario, alternating A/B.
