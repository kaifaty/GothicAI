# Cluster tree rendering. Stage 1

26 november 2026. [Design](tree-nanite-design.md) · [Programme plan](../../../docs/trees-nanite-plan.md).

## Asset and slice

Source - corrected spruce A, grain 7, `forest-1024/meshes/trees_fir/OWN_TREE_FIR_A_4.glb` from the accepted set `crown-fix`.  L0 45 167 oriented triangles these include 6 422 bark and 38 745 needles. Pilot covers the pixel with the geometry of these triangles and disables the alpha test cards. Maps of the material test bench synthetic, with a chain of mips. They check the recovery and filtration on one material in both pathways. Acceptance of geometric needles in appearance and the skeleton of the wind refers to the stage 2.

`content-convert cook-tree-nanite <glb> <materials.json> <out>`  `TNDG` forms 1 s SHA-256 of both inputs. Statistics compare two offline profiles D6 on the same peaks UV and wind-like. Exports check the oriented geometry of L0, the monotony of the error, the common scope of both sides of the transition and the immutability of fixed boundaries, seams and attributes of the wind. The box of each physical meslet includes a margin from the current wind formula on the cards. The cut is selected at τ = 1 internal pixel. The pilot rasterizer uses a stationary slice, different frame transforms are set to check motion.

| Indicator | Logical 64/64 | Logical ≤128 triangles |
|---|---:|---:|
| Clusters L0 | 896 | 360 |
| Physical mesmerizing L0 | 896 | 1 021 |
| Local references L0 | 54 668 | 55 200 |
| The Duplicate Tops on 53 061 are Unique | 1 607 | 2 139 |
| The tops of the physical meslete L0, min/P50/P95/max | 19/64/64/64 | 3/62/64/64 |
| The Triangles of the Physical Messlete L0, min/P50/P95/max | 21/51/64/64 | 1/50/64/64 |
| Checked crossings | 32 | 6 |
| Terminal groups | 44 | 20 |
| Maximum extension of the free edge, see | 7,45 | 6,41 |
| Triangles after frustum at 3 m | 18 921 | 19 415 |
| Cut-off triangles at 300 m | 44 615 | 45 167 |
| Cut-off triangles at 1 km | 33 791 | 40 025 |

In both embodiments, the physical limit is 64 of the vertex, 64 of the triangle. The large L0 profile has a median of 128 triangles per logical cluster, three physical barlets per cluster, and a 50 triangle per medlet.  64/64 median 51 triangle per medley. 64/64 reduces the supply of smullets and repetitions of peaks on this asset; useful cut appears earlier. Both profiles between 30 and 100 m retain all of the L0. This range is important for forecasting within the forest.

The two independent exports yielded the same `TNDG` and TSV.  128 — 2 691 424 byte, SHA-256 `36ba13c6a48e2a3a100812daa6df8e3905b8d9fd5a9cf69c140da7f2d48b8791`. The 1 021 slug L0 median diagonal box is 185,45 cm at rest and 376,84 cm with wind reserve. P95 increases in 370,87 to 603,39 cm.

## Vulkan and reconciliation

A separate Vulkan test bench on 1280×720 writes `R32G32_UINT` and `D32_SFLOAT` a mishasheder. The second graphics pass loads four attachments with the formats of the standard G buffer – RGBA8, R32U, RGBA8, RG16F – and leaves a background with pre-recorded values. Direct raster uses the same grid, screening, order and strict `Less`. Prospective weights are calculated from homogeneous coordinates. Derivatives are taken at the centers of the 2×2 square on the same triangle, separately from the owner's record of the adjacent pixel. The state game does not call this test bench.

The first test shoulder on RTX 3080, the NVIDIA 615.71.09 driver, passed nine pairs. On 794 683, tree pixels and diagnostic geometry matched owners, D32 bits and flags. Lost, added and replaced winners — 0. Background in all pairs saved. The color in all scenes fits into 1 level RGBA8, maximum motion — 0,011205 of the internal pixel.

| Scene | The pixels that won | Max Max. ORM, level | Max. It's okay, ° | Max Max. motion, px |
|---|---:|---:|---:|---:|
| Eel A | 6 007 | 3 | 6,59266 | 0,000076 |
| Equal depth, one list | 86 642 | 1 | 0,03277 | 0,001373 |
| Equal depth, two phases | 86 642 | 1 | 0,03277 | 0,001373 |
| Equal depth, reverse phase order | 86 642 | 1 | 0,03308 | 0,001373 |
| Near-plane clipping | 205 548 | 1 | 0,03831 | 0,009766 |
| Clipping with top behind camera | 141 599 | 1 | 0,03535 | 0,011205 |
| Bilateral boundaries | 62 156 | 1 | 0,03480 | 0 |
| Seam UV | 119 446 | 1 | 0,04554 | 0,002441 |
| Subpixel triangle | 1 | 0 | 0,02554 | 0 |

The 2 pixels exceeded 1° in normal, the 1 pixel exceeded the 1 level ORM. All excesses lie inside the 948 subpixel hit mask. On all 6 007 winning pixels, the spruce matched ID and depth. In the equid-deep test, the winner of all 86 642 pixels changed when the phases were reshuffled, and the direct raster with VB matched within each order. The source of the first exceedance is recorded in `verify.jsonl`, coordinate (638, 420).

Offline for (638, 420) the triangle has been restored 8 filing 643 squarely 0,09525 px². Rounding the screen coordinates of the vertices with a step 1/256 px changed the weights from (0,60139 / 0,33515 / 0,06347) to (0,56235 / 0,39151 / 0,04614). The recalculation predicts the discrepancy between 6,58° and ORM alpha 179 → 176, near the measured 6,59° and 3 levels. The transition from FP32 to FP64 in the original formula changes weights by approximately one 2×10⁻⁵. The fix uses a subpixel driver grid for triangles entirely within the scope of visibility. For clipping, the original homogeneous formula is used. Control of the new arithmetic against the offline benchmark with rounding on all 6 007 winning pixels gave 0,086° normal and up to one level of diffuse and ORM. [Prospective interpolation in the specification Vulkan](https://docs.vulkan.org/spec/latest/chapters/primsrast.html).

 `359dbca2ef07` reconciliation takes 19,54 s Driver confirms 8 bit of subpixel accuracy. All nine pairs passed the initial tolerances, including edges.  794 683 wins pixels of loss, substitution, addition and divergence of bits depth or flags — 0. The maximums for all scenes were 1 level diffuse and ORM, 0,82012° by normal and 0,011205 px by normal motion. The motion is no more than a 0,000077 px. Peak of the main local heap again amounted to 64,06 MiB.

On the driver, the limit of the mesh shader output memory is 32 KIB, the granularity of vertices and primitives is according to 32, the preferred workgroup — 32 call, the maximum — 128. The limit of the peaks and primitives - 256. There were counters of calls of mesh- and fragmentary shaders. On the main local heap Vulkan reported peak 64,06 MBI with a budget 8,86 GiB. The increase to the beginning of the process is 63,88 MB, of which 63,55 MB is explicit pilot allocation with verification attachments. Peak of other local heap has not changed. This is the memory of a separate test bench, the delta relative to the regular game requires a combined run.

## Price and model

The first test shoulder was taken by 20,54 s. Launcher completes first application on material discrepancies. Her `2222eaf41c39` archive is preserved in the `/mnt/shared/gothic-ai/tree-nanite-step1/run-20261125T220852Z/`. The presenter agreed the second application with the ceiling 7 min. After a successful reconciliation, four price shoulders passed in it A/B/B/A. Their durations are 62,80 / 63,45 / 63,41 / 62,71 s. The second application was 273,57 with archiving. Both applications together took 294,68 with and six shoulders. Price archive `359dbca2ef07` — `/mnt/shared/gothic-ai/tree-nanite-step1/run-snap-20261125T222828Z/`. It contains separate `verify.jsonl` and `01-A.jsonl`–`04-A.jsonl`, `gpu.csv`, `summary.json`, DAG, offline summary and build hashes.

In each price leverage 50 with warming up and four windows on 2,50 s. Summary eliminates first 250 ms window. A draws directly, B performs VB cleaning, raster and resolve. Checking pair, reading counters and shortened resolve variants are taken from the price lines. In the time pair table - P50 / P95 in MS.

| Profile | Triangles/Winning Pixels | A1 | B1 | B2 | A2 | Δ P50 B−A paired |
|---|---:|---:|---:|---:|---:|---:|
| Empty | 0 / 0 | 0,0010 / 0,0020 | 0,0102 / 0,0113 | 0,0102 / 0,0113 | 0,0010 / 0,0020 | +0,0092 / +0,0092 |
| Sparse | 45 167 / 6 007 | 0,0246 / 0,0276 | 0,0297 / 0,0317 | 0,0287 / 0,0317 | 0,0246 / 0,0266 | +0,0051 / +0,0041 |
| Tight | 36 376 872 / 918 801 | 6,345 / 11,907 | 4,663 / 10,746 | 4,690 / 10,430 | 6,392 / 12,100 | −1,681 / −1,702 |
| Tight, re-fill | 72 753 744 / 918 801 | 12,541 / 15,912 | 9,058 / 14,139 | 9,086 / 13,970 | 12,739 / 16,225 | −3,483 / −3,653 |

Dense profile at τ = 1 px selected L0 of all 1 024 firs. Frustum with a wind reserve removed 223 389 from the 1 045 504 mellets and 21,35 % triangles.  822 115 records and 36,377 million triangles remain. Re-submission after base list with strict `Less` doubled the geometry and calls of mesh shader with 26 307 680 to 52 615 360. The number of fragment shader calls on the raster remained 3 140 348, coating - 918 801 pixel. This profile measures additional hidden feed at resident geometry.

|  B zone over P50, MS | Empty | Sparse | Tight | Tight with doubles |
|---|---:|---:|---:|---:|
| Building records on CPU, everything A/B | 0,00013–0,00015 | 0,0347–0,0350 | 31,08–31,28 | 32,86–33,15 |
| Cleanup VB | 0,0010–0,0020 | 0,0020 | 0,0020 | 0,0020 |
| rattle VB | 0,0010 | 0,0143 | 4,424–4,448 | 8,795–8,823 |
| Barriers VB | below | below | below | below |
| Complete resolve | 0,0082 | 0,0133 | 0,241–0,242 | 0,262–0,263 |
| Attribute recovery, diagnostic delta | −0,00034…+0,00009 | +0,00213…+0,00222 | +0,0394…+0,0540 | +0,0101…+0,0160 |
| Gradients, diagnostic delta | −0,00017…+0,00017 | +0,00017…+0,00043 | −0,0241…−0,0238 | +0,00111…+0,00179 |
| Samples and recording of material, diagnostic delta | −0,00017…+0,00043 | +0,00171 | −0,00085…+0,03038 | +0,0166…+0,0168 |

Negative gradient difference in dense mode shows that the change in payload and MRT compression is comparable to the price of an individual operation. These deltas are calculated by the average 12 repeats per variant and show sensitivity. A dense straight raster cost 6,345–6,392 ms P50. Peak delta of local heap between resident A and B was 7,56 MIB, 48,06 → 55,63 MiB. Test maximum with diagnostic investments - 64,06 MB with a budget of about 8,84 GiB.

Frequency recordings were recorded in normal energy mode. In the dense windows, SM was 1 155–1 935 / 1 905 / 870–1 905 / 1 065–1 920 MHz on A/B/B/A at two to three counts per window. The memory frequency also changed. The delta sign was confirmed in both pairs, the calibration remains the estimate for these conditions.

### Model of the phase 3

Raster slopes on dense and re-supply were 0,17033 / 0,17447 ms / million triangles in A and 0,12016 / 0,12026 y B. To the archival reference point 0,45 ms/mln, this gives `q = 0,26702 / 0,26723`. After subtracting the slope difference from the dense delta, `H₁ = 0,14387 / 0,27034` ms. This is the measured basis of the stage model 1.  `H₃` also includes history updates, HiZ, barriers, sealing, wind and publication minus the full-time job. Their value is still open.

With conditional `H₃ = 0,30` ms and this `q` for 1 ms saving GPU from the inside, the permissible feed is 5,786–5,790 million triangles. A tight pilot is required to remove another 84,08–84,10 % after the flight frustum. At `H₃ = 0,50` ms, the ceiling is reduced to 4,12 million. Pilot confirms VB chain doesn't eat 0,30 ms on profile. The transition to 3 is still closed. Need geometric needles and LOD, real residual feed after fresh HZB and price of the game `H₃`. The GPU model defines the necessary boundary. The purpose of the program is checked by the full frame.

## Project audits

`scripts/check.py plan/run` I picked six tests, all passed. `gothic-cluster-lod-test` passed standard scenarios and synthetic transition of foliage with preservation of fastening. All nine SPIR-V passed `spirv-val`. Seven assembled full-time render options, including object swirls and crowns, HiZ and branch opening, matched bytely with the base. Analysis of engine layers did not add violations.

 `scripts/island.sh` ’s mandatory run on Ryzen has passed 835 contract checks and 60 route with four chunk transitions, 14 downloads and five unloads. `strace`  1 487 tracks checked, no prohibited accesses. Archives — `/mnt/shared/gothic-ai/e2e/tree-nanite-step1/island/run-20261125T220949-73113/output/`. This is a separate quick check of the platform.

## Reproduction

The exact entrance lies in the accepted set `~/.local/share/gothic-ai/remaster/trees-fir/crown-fix/forest-1024/`. A copy of GLB is in the `/mnt/shared/gothic-ai/tree-crown-fix/recovery-20261125T171331Z/out/control/meshes/trees_fir/`.

```bash
content-convert cook-tree-nanite "$fir_glb" "$materials_json" "$out/fir-a.tndg" > "$out/fir-a.tsv"

shader_src=Jivat/shader/materials
compile() {
  local source=$1 target=$2
  shift 2
  glslangValidator -V --target-env vulkan1.2 -IJivat/shader "$@" \
    "$shader_src/tree_nanite_$source" -o "$out/tree_nanite_$target.spv"
  spirv-val --target-env vulkan1.2 "$out/tree_nanite_$target.spv"
}
for variant in raster.mesh visibility.frag direct.frag resolve.vert resolve.frag; do
  compile "$variant" "$variant"
done
compile raster.mesh direct.mesh -DDIRECT_RASTER
compile raster.mesh direct_verify.mesh -DDIRECT_RASTER -DVERIFY
compile direct.frag direct_verify.frag -DVERIFY
compile resolve.frag resolve_verify.frag -DVERIFY

c++ -std=c++20 -O3 -I"$vulkan_headers/include" -IJivat/common \
  Jivat/tools/treenanitepilot.cpp Jivat/tools/treenaniteasset.cpp \
  -l:libvulkan.so.1 -o "$out/tree-nanite-pilot"
```

Compilation of C++ is designed for Linux with Vulkan loader. The pilot used headlines Khronos `v1.3.296`. Run runs `python3 scripts/tree_nanite_step1.py run "$binary" "$spv_dir" "$dag" "$result"` with absolute paths within one application `gq quiet`. Resume — `python3 scripts/tree_nanite_step1.py report "$result"`.

Price profiles use a common resident list. List building is recorded on CPU in each frame. Its loading is before the sampling. Reading pixels and counters is carried out in separate commands. The difference between consecutive shortened variants of resolve estimates the incremental recovery price, derivatives and samples. The recording formats are the same, the values and compression of attachments may vary. [Measurement of the publication of the list for the game path](https://github.com/kaifaty/GothicAI/issues/1825).
