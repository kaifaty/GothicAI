#  Bullet Replacement with Jolt: The Result of the Stage 1

** 1 step accepted by the user**, 14 october 2026. Jolt substitute Bullet. Known differences between spherical queries and p95 `crossbow` / `quad-wolf` are accepted as non-game-impacting; new runs are not required for them. [Migration plan](../../../docs/physics.md).

Game, editor and physical contracts are collected macOS;  CPU runner and contracts for the game Linux. All 11 game scenarios are complete: states, HP, hits and ordered combat outcomes match the original gameplay backend. E2E `see` / `seen` / `lie` — 25/25.  100 000 rays are checked: 99,997% points in tolerance, without differences in hit, normal, material and sector.

For NPC, the former capsule, ellipsoids and `implTryMove`.  Jolt contacts maintain acceptable positive gaps and conservative direction of split contacts used by walking and reflecting the rate of fall. When penetration is used native axis Jolt. Local changes to vendored Jolt are listed in the [VENDORED.md](../../../Jivat/lib/VENDORED.md); contractual examples - in [physics_contract.cpp](../../../Jivat/tests/physics_contract.cpp).

The scalar compatibility restored the `ik-sweep` movement and `lean`; the states and combat outcomes of all 11 scenarios are the same. Small continuous fields may differ: the maximum difference in the position of the hero is 0,024495 cm. Diagnostics also revealed a common ray-bypass stack in the original Bullet: its competitive use gave nonrepeatable flags foot IK. Isolated source version with bypass blocking matched Jolt on verified flags; production Jolt does not require this lock.

In the final comparison of 100 000 spheres, the 26 hit differences remain, the 315 points remain 75 materials, 98 sectors and 374 normal outside the initial exclusion. Correct Jolt Standards Retained; noisy or inverted Bullet normals for 1–10 mm spheres are not reproduced. All 14 Proven False Jolt Winners Eliminated by Precise Intermediate Computing without Radius Extension.  `sweep` / `landSweep` game calls outside the physical layer were not included in the migration. These differences are accepted by the user.

Historical p95 `crossbow` exceeded Bullet on 19,0077%, `quad-wolf` - on 1,7483%; in the other nine scenarios, both quantiles passed, p50 passed in all of them 11. These tails are also adopted. Intermediate JSON and reports removed from current tree; history available Git. Checks here were not re-started when ragdoll was enabled by default.
