# D4The verses of the verses are the same, (then the verses are the same)

Study Note Before Implementing Step D4 ([`docs/landscape-plan.md`](../../../docs/landscape-plan.md#the-engine-track)).

## Purpose and orientation

- Goal of step D4: untie static collision of the landscape Jolt (`DynamicWorld` / `StaticCollision`) from full L0- drawing bag:
  1. **Same smack first:** support a separate conflicting mesh (`collision.wcol` next to `chunks.wci`/`cloth.wcl` and the role of `"collision"` in `world.json` / `chunks/*_collision.glb`), making sure that the bitwise coincidence of rays, normals, materials, sectors, `CharacterVirtual`, path heights and navigation.
  2. **Then a rough smack:** simplify static collision offline with the tolerance of geometric error **≤ 5 passable**, preserving the boundaries of materials / sectors, water, edges and without cracks at the 64 m joints.
- Acceptance criteria (`docs/landscape-plan.md#L69`):
  - rays (network on the island + 1 m seams at the boundaries of 64 m with a step of −1/0/+1 mm), `CharacterVirtual`, track heights and the placement of objects in the test environment coincide;
  - cold and warm `physics_static` build/load and `.collision` cache size at **×16 (`g16`)** density are comparable to **×1**;
  - base `BaseFormat.cmake` format does not (change existing bases are valid without re-importation);
  -  `JIVAT_COLLISION_MESH=0` switch returns the previous path on `draw` L0 without mixing the cache.

## How the industry is solved and traps

- **UE5 / Frostbite / Bluepoint (Demon's Souls, Shadow of the Colossus):** visual mesh (tens of millions of triangles/ Nanite) separated from physical collision mesh. Simplification of collision always comes with a rigid geometric error (order 2–5 cm on the passable), binding of the boundaries of materials / sectors and protection of folds / frames.
- ** 1 — T-junction and cracks at the boundaries of chunks and materials:** if you simplify the materials or pieces separately without synchronous compression of the seams 64 and the stains are stained with rays −1/0/+1 mm and hook `CharacterVirtual`. In `meshoptimizer`, the tops on the seam (`Kind_Seam`: same `(x, y, z)` position, different `physicsKey`) collapse synchronously on both sides of the rib without the rib T-junction.
- ** 2 Trap – Visual Materials of vs Physical Groups:** `PackedMesh::packPhysics` (`Jivat/common/graphics/mesh/submesh/packedmesh.cpp:989`) combines all materials without `:` in the name of `MaterialGroup` (6 groups: `EARTH`, `STONE`, `WOOD`, `WATER`, `METAL`, `SNOW`) and retains separately named sectors only (`S:...`, `P:...`).  `physicsKey = (group, hasColon ? name : "")` simplification removes artificial barriers between ~350 visual textures of the earth at 100 % saving footstep, water and sector sounds.
- **The 3 trap is a `.collision` cache and `wayheights`:**  `JIVAT_COLLISION_MESH=0/1` switching or `collision.wcol` update should change the cache key, but should not change the old ×1 database keys without the need to change the cache key `collision.wcol`.
- ** 4 Trap – Existing Synthetic Fixtures:** `worldbase_contract.cpp:423`  `wcb_contract.cpp:268` indicates non-existent `*_collision.glb` in `world.json` to check that the bootloader does not fall. If there is no `role: "collision"` file on the disk, the boot should quietly/with one log line roll back to the `draw` mess.

## Audit of our engine

- `Jivat/common/worldchunkmanifest.{h,cpp}`  `{"file": ..., "role": "collision"}` (`ChunkMeshRole::Collision`) is already parsite and validated, but no reader has yet discovered it.
- `Jivat/common/physics/worldcollisionmesh.{h,cpp}` builds input for `DynamicWorld` from `.wcb` L0 pieces + `cloth.wcl`. On `g16` (7,58 million triangles), this results in a ~450 ms reading  Jolt > 2–3 build and cache file `.collision` ~236 MiB (warm reading ~350 ms).
- V `Jivat/lib/meshoptimizer` already connected `meshopt_simplifyWithAttributes` with `meshopt_SimplifyErrorAbsolute` (Absolute error in centimeters of the world) `meshopt_SimplifyPreserveFolds`, `vertex_lock` and `Kind_Seam`.
- `Jivat/cmake/BaseRuntime.cmake`  `WorldCloth.cmake` is outside `BaseFormat.cmake`, so the new collision modules do not change the print of the finished base.

## Architecture D4

1. **Manifest (`worldchunkmanifest.{h,cpp}`, `world_manifest.py`):**
   - `ChunkCell::collisionFile()` returns the path of `role: "collision"` or `nullptr`.
2. **Binary conflict package `collision.wcol` (`common/physics/worldcollisionbundle.{h,cpp}`):**
   - Magic `"GWCO"` v1, little-endian, header 144 B + catalog of sections in style `chunks.wci`/`cloth.wcl`.
   - Tied to `worldSize/worldCrc32`, `indexSha256` (`chunks.wci`), `WorldCloth::rulesSha256()` and `WorldCloth::Algorithm`, stores `flags` (`Coarse`/`SameAsDraw`/`FromCollisionGlb`), `targetErrorCm`, `maxErrorCm`.
   - Sections: `positions` (12 B) `triangles` (16 B: `v[3], material`), `materials` (16 B `group, disable_collision, name`), `strings`, `cells` (optional metadata by chunks).
3. **Offline builder and simplification (`common/physics/worldcollisionbuild.{h,cpp}`):**
   - `buildWorldCollisionMesh(postClothMesh, opts)`:
     -  `simplify=false` mode ("first of the same"): retains accurate post-tissue geometry for bitwise reconciliation;
     -  `simplify=true` mode ("then rough"): filters `disable_collision`, combines solid landscape and water into a single domain over `physicsKey = (group, hasColon ? name : "")`, canonizes positions, builds `(canonicalPos, physicsMat)` wedge vertices and executes **3-parallel local simplification** (Pass 0: `1×1` pieces of 64 m with a budget of 50 % `targetErrorCm`, Pass 1: `2×2` tiles 128 m with a shift of `(0, 0)` and a budget of 25 %, Pass 2: `2×2` tiles 128 m with a shift of `(1, 1)` and a budget of 25 %, the sum ≤ 100 % `targetErrorCm`). The local scale of `≤ 128 м` eliminates the quadratic noise of `float32` inside `meshoptimizer` (which on the 1,4 km of the world casts off half of the coplanar collapses and inhibits compression on ×2,3), freezing of the outer limits of the active tile ensures the absence of cracks and T-junctiona degenerate filter/sub-0,1 mm slits protect quantization `JPH::MeshShape`.
   - `readRoleCollisionMeshes(...)`  `writeCollisionGlb(...)`: Support for explicit `chunks/*_collision.glb` (in database or content override) with missing chunks rolled back `draw`.
4. **Rantim and cache (`worldcollisionmesh.{h,cpp}`, `staticcollision.cpp`, `resources_base.cpp`):**
   - Priority for `JIVAT_COLLISION_MESH != 0`: Valid `collision.wcol` → Existing `role: "collision"` GLB → Previous path `chunks` (`.wcb`) → `landscape`.
   - `JIVAT_COLLISION_MESH=0` puts a 3 bit in `CollisionCache::Key::collisionFlags`; the presence of `collision.wcol` in the database is home to `Resources::wayHeightInputs`. For old ×1 databases, the cache keys do not change.
5. **Tools (`scripts/convert/worldcook.cpp`, `stressbase.cpp`):**
   - `content-convert build-collision <world dir> [--content <dir>] [--out <dir>] [--same | --error-cm <cm>]`.
   - `content-convert stress-base --subdivide N`  `N > 0` automatically builds a rough `collision.wcol` (switch `--no-collision-mesh`).
   - `verify-cooked-world`  `time-world` is tested and measured by `collision.wcol`.

## Measurement and acceptance results Ryzen (`NEWWORLD`, `origin/main` `9bd21918d`)

###  `physics_static` performance and cache size (×1 vs. `g16` 7,56 million triangles)

| Indicator | ×1 (`473k` draw) | `g16` draw (`7,56M`, no4) | `g16` D4 Half A (`--same`) | `g16` D4 Half B (rough ≤ 5 cm) | Winning to `g16` draw |
|---|---:|---:|---:|---:|---:|
| Triangles of collision input | 473 502 | 7 556 000 | 7 556 000 | **402 300** | **×18,8 less** |
| Conflict entry points | 238 084 | 3 505 786 | 3 505 786 | **216 768** | **×16,2 less** |
| `collision.wcol` (size) | — | — | 155,5 MIB/ 1,30 s | **8,67 MIB/ 3,23 with** | — |
| Reading the entrance (`input_ms`) | 0–15 ms | 470,8 ms | 168,5 ms | **9,6 ms** | **×49,0 faster** |
| Cold assembly Jolt (`build_ms`) | **722,3 ms** | 4 465,5 ms | 4 255,3 ms | **773,0 ms** | **×5,78 (as ×1)** |
| Cold stage `physics_static` | **742,0 ms** | 5 233,4 ms | 4 753,2 ms | **867,5 ms** | **×6,03 (as ×1)** |
| Recording a `.collision` cache (`write_ms`) | 17,4 ms | 284,5 ms | 303,8 ms | **80,8 ms** | **×3,52 faster** |
| Warm reading of the cache (`read_ms`) | **40,8 ms** | 249,2 ms | 180,2 ms | **49,0 ms** | **×5,09 (as ×1)** |
| The size of the `.collision` cache file | ~32 MiB | 224,87 MiB | 224,87 MiB | **40,31 MiB** | **×5,58 less** |

### Accuracy and permeability on `g16` (`gothic-wayheights-contract --d4-parity`, 403 084 beam + 1 080 frames CV)

| Mode `collision.wcol` | `hitMismatch` | `secMismatch` | `matMismatch` | The ray error (p50 / p99 / p999) | `CharacterVirtual` (6 routes, 1 080 personnel) |
|---|---:|---:|---:|---|---|
| **Half A (`--same`)** | **0 / 281 659** | **0** | **0** | **0,0000 / 0,0000 / 0,0000 cm** (`max 0,0000`) | **max 0,0000 cm, `groundDiff=0`** |
| **Half B (rough ≤ 5 cm)** | **0 / 281 659** | **0** | **3** (0,001 %) | **0,0015 / 0,78 / 3,86 cm** (`>5 см`: 121 slant-beam = 0,043 %) | **max 3,28 cm (≤ 5 cm), `groundDiff=0`** |

### Contracts, parity and invariants

- **Synthetic D4-contract (`gothic-worldcollision-chunks-contract --d4`):** Half A (`2050 -> 2050`, `0.00 cm`, bit rays and navigation) Half B (`2050 -> 20` triangles `err <= 5.00 cm`, `ray max dy = 2.07 cm` on the 301 beam 0 cracks at 64 m seams), switch `JIVAT_COLLISION_MESH=0`, recoiling of damaged `collision.wcol`, partial `role: "collision"` GLB + `draw` rollback — **PASSED**.
- **Track heights (`gothic-wayheights-contract` on `g16` with rough `collision.wcol`):** 5 249 / 5 249 the heights are bitwise the same between the miss and the cache (`warm 3.98 ms`) — **PASSED**.
- **Contracts and measurement `content-convert`:** `gothic-physics-contract`, `content-convert verify-cooked-world` and `time-world` on `g16` (`collision.wcol` reading median **2,8 ms**, `PackedMesh PK_Physic`: **627,9 → 34,5 ms**, ×18,2 faster) — **PASSED**.
- **24-clock-time `npc-day-parity`  `dev-ubuntu`:** bitwise matching `npc-day.csv` and `npc-day-events.csv` with the standard `main` — **PASSED**.
- **Repository guards:** `BaseFormat.cmake` unchanged, `scripts/engine_layers.py` (0 new violations) `scripts/debt.py check --base origin/main` (0 debt growth), `scripts/check.py run` (30/30 Python tests) — **PASSED**.
