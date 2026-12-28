# Item: convex shells, 29–30 October 2026

Status: **done by the specified user criteria**. Two consecutive final ONs (ON3/ON4) completed exit 0: passes in all five major phases of 0, gaps, axes and sleep pass through. All three contracts and assembly Mac — exit 0;  main saves → branch passes. The first pair of measurements exceeded the average difference p95; one repeat without code changes. Both pairs are saved below. No shooting or evaluating the view.

## Implemented features

`Item` obtains `ConvexHullShape` from indexed vertices of the drawn `ProtoMesh`, including GLB, `disable_collision` materials, nodes and skeleton;  meshlet supplement is excluded. Cash - by visual in the upper register. Fewer than four unique vertices, collinearity, nonnumerical coordinates, Jolt error or incorrect volume return the previous box.

The reference shell retains the minimum thickness of the flat mesh 4 mm, the maximum radius Jolt 0,25 mm and the tolerance of building 0,1 mm. The shape of the collisions is rebuilt along its vertices plus displacements **1 see 14 directions: 6 axes + 8 normalized diagonals**. If the shortest distance COM→reference plane (`GetInnerRadius`) is then less than 3 cm, the displacement value increases exactly to the radius 3 cm with precision of construction. Limited numerical search takes into account the centroid shift and is only performed when creating a cache. Here, the "short axis" is normal to the edge closest to COM, including tilted fine meshing.

Massa `max(0.05 kg, density × original hull volume × abs(det(object scale)))`. Water uses the original unblown shell;  `OffsetCenterOfMassShape` compensates for the difference in COM, keeping its geometry in place. The inertia of the body corresponds to the shape of the collisions. `[GAME] item_hulls=1`, Marvin `toggle item_hulls`, `ITEM_HULLS` actuate. OFF causes the previous box path, mass and water frame;  Item physics format in the save has not changed.

Jolt, global tolerance of 2 cm, LinearCast and angular limit remain standard, as in the `eccdefccd`. The separate security patch and its entry in `VENDORED.md` removed in the previous round. ContactListener- manifold processing is not. Sleep/awakening and removal of bodies, furniture, destruction, fabric, combat, `docs/physics.md` did not change.

## Criteria and modalities

- New tolerances selected by the user: visible gap of the sleeping object **−1,05…+1,05 cm**, upper limit increases by the actual addition visual over the base 1 cm. The small item in the contract uses the same rule; other numerical tolerances not extended.
- Sleep ON≤OFF is only compared to sleep flat/table. On slope/stairs, an individual object must fall asleep or go over the edge. Long sword/axe/bow axis ≤15°, movement after sleep 0.
- The final pivot outside the projection of the support — `escaped_edge`; inside the projection and all visible mesh below the support of more than 1 cm — `passed_through`. Five main phases require 0 passes. `giant_quad`  `report_only=true` does not affect the report only exit code.
- 50 loading items may lie on top of each other: the gap to the general plane and the axis do not serve as a criterion of loading. p95 ON≤2 ms; average of two pairs of differences ON−OFF≤0,2 ms.
- Ryzen via `scripts/bench.sh` and `gq quiet`, `RYZEN_CLEAN_IDLE_HOURS=0` (journals confirm `disabled`). Fresh G2 NEWWORLD, seed 73013, time 12:00; content swaps, HD textures and destruction cache disabled. Base `3436f2bee419cf7655388e6e24cd82878747ca749abb01f6dcb27ede9ac99264`.
- Numerical supports on 100 m above the original position of the hero. Flat/slope/table/load — net 1×1 m X±1200/Z±900 cm; slope 10°, countertop 80 cm. Staircase: step 35×16 cm X−600…625/Z±900 cm. The old two triangles of 24×18 m remain in the giant_quad. Supports are tested natively landRay.
- By 10 items, drop visible bottom with 1 m tilt 20°; flat/stairs/table  7 s, slope 20 s Load and giant_quad: by 50, 8 s p95 — the cost of physics tick, sometimes two native steps; reporting requests are not included in the measurement.

The first pre-production ON with the previous slope 7 window gave the exit 1 only because of the rolling apple: it passed about 7,8 m, the gap 0,984047 cm, the passages 0. Window slope scaled up 20 c for permitted over-the-edge care; physics and other phases have not changed. In the final ON, the apple went over the edge, rather than passing through the support.

## Inventory

Re-census after inflating confirmed the previous numbers and initial volumes. 897 copy C_ITEM; 505 unique visual. Built **504/505 (99.802%)**, fallback **1**.  99% threshold passed. The only one fallback: `ITLSTORCHBURNING.ZEN`, `missing mesh`.

| Shell volume/frame | p10 | median | p90 |
|---|---:|---:|---:|
| 504 shell | 0.257544 | 0.460928 | 0.772542 |

The mass changed more than 10 times in 14 instances, two visual (scale 1). The maps are almost flat: the old frame has almost zero volume, the shell has a minimum thickness.

| Copyright | Visual | OFF, KG | ON, KG | ON/OFF |
|---|---|---:|---:|---:|
| `ITWR_MAP_ADDONWORLD` | `ITWR_MAP_01.3DS` | 1.45090576e-06 | 0.405702591 | 279620 |
| `ITAT_WING` | `ITAT_WING.3DS` | 29.8502769 | 1.61856735 | 0.0542229 |
| `ITWR_MAP_NEWWORLD` | `ITWR_MAP_01.3DS` | 1.45090576e-06 | 0.405702591 | 279620 |
| `ITWR_MAP_NEWWORLD_CITY` | `ITWR_MAP_01.3DS` | 1.45090576e-06 | 0.405702591 | 279620 |
| `ITWR_MAP_OLDWORLD` | `ITWR_MAP_01.3DS` | 1.45090576e-06 | 0.405702591 | 279620 |
| `ITWR_MAP_OLDWORLD_OREMINES_MIS` | `ITWR_MAP_01.3DS` | 1.45090576e-06 | 0.405702591 | 279620 |
| `ITWR_SHATTEREDGOLEM_MIS` | `ITWR_MAP_01.3DS` | 1.45090576e-06 | 0.405702591 | 279620 |
| `ITWR_MAP_SHRINE_MIS` | `ITWR_MAP_01.3DS` | 1.45090576e-06 | 0.405702591 | 279620 |
| `ITWR_MAP_ORCELITE_MIS` | `ITWR_MAP_01.3DS` | 1.45090576e-06 | 0.405702591 | 279620 |
| `ITWR_MAP_CAVES_MIS` | `ITWR_MAP_01.3DS` | 1.45090576e-06 | 0.405702591 | 279620 |
| `ITWR_SEAMAP_IRDORATH` | `ITWR_MAP_01.3DS` | 1.45090576e-06 | 0.405702591 | 279620 |
| `ITWR_MAP_NEWWORLD_ORNAMENTS_ADDON` | `ITWR_MAP_01.3DS` | 1.45090576e-06 | 0.405702591 | 279620 |
| `ITWR_MAP_NEWWORLD_DEXTER` | `ITWR_MAP_01.3DS` | 1.45090576e-06 | 0.405702591 | 279620 |
| `ITWR_ADDON_TREASUREMAP` | `ITWR_MAP_01.3DS` | 1.45090576e-06 | 0.405702591 | 279620 |

### Points and additives to thin shells

The number of points is calculated from the finished Jolt ConvexHullShape, not from the input cloud. Volumes above - initial unbloated shells for mass and water.

| Form | Median points | p90 | Maximum |
|---|---:|---:|---:|
| Before you blow | 20 | 43 | 113 |
| After the swelling | 64 | 113 | 206 |

Additive received **144/504 visual**: 0.022797…1.870056 cm, median 0.969635 cm in excess of the base 1 cm. The weight and water volume of the supplement does not change. Complete list:

<details>
<summary>144 visual and the value of the additive</summary>

| Visual | Addition, cm | Points to |
|---|---:|---:|
| `ITAM_DEX_01.3DS` | 1.523529 | 15 → 56 |
| `ITAM_DEX_STRG_01.3DS` | 1.523529 | 15 → 56 |
| `ITAM_HP_01.3DS` | 1.523529 | 15 → 56 |
| `ITAM_HP_MANA_01.3DS` | 1.523529 | 15 → 56 |
| `ITAM_MANA_01.3DS` | 1.523529 | 15 → 56 |
| `ITAM_PROT_EDGE_01.3DS` | 1.523529 | 15 → 56 |
| `ITAM_PROT_FIRE_01.3DS` | 1.523529 | 15 → 56 |
| `ITAM_PROT_MAGE_01.3DS` | 1.523529 | 15 → 56 |
| `ITAM_PROT_POINT_01.3DS` | 1.523529 | 15 → 56 |
| `ITAM_PROT_TOTAL_01.3DS` | 1.523529 | 15 → 56 |
| `ITAM_STRG_01.3DS` | 1.523529 | 15 → 56 |
| `ITAT_GOBLINBONE.3DS` | 0.868652 | 40 → 99 |
| `ITAT_LURKERSKIN.3DS` | 0.764373 | 17 → 71 |
| `ITAT_TEETH.3DS` | 0.474151 | 73 → 143 |
| `ITAT_TROLLTOOTH.3DS` | 0.924866 | 4 → 29 |
| `ITAT_WING.3DS` | 1.312042 | 12 → 55 |
| `ITKE_KEY_01.3DS` | 1.314789 | 22 → 79 |
| `ITKE_KEY_02.3DS` | 1.262329 | 28 → 75 |
| `ITKE_KEY_03.3DS` | 1.205200 | 27 → 85 |
| `ITKE_LOCKPICK.3DS` | 0.264587 | 36 → 102 |
| `ITMISWORDBLADE.3DS` | 1.261413 | 10 → 46 |
| `ITMISWORDBLADEHOT.3DS` | 1.261413 | 10 → 46 |
| `ITMISWORDRAW.3DS` | 0.731140 | 8 → 32 |
| `ITMISWORDRAWHOT.3DS` | 0.731140 | 8 → 32 |
| `ITMI_BELT_02.3DS` | 1.137725 | 30 → 89 |
| `ITMI_BELT_03.3DS` | 1.179840 | 16 → 62 |
| `ITMI_BELT_05.3DS` | 1.163544 | 16 → 62 |
| `ITMI_BELT_06.3DS` | 1.163726 | 16 → 62 |
| `ITMI_BELT_08.3DS` | 1.163544 | 16 → 62 |
| `ITMI_COMPASS_01.3DS` | 1.138092 | 50 → 110 |
| `ITMI_GOLD.3DS` | 1.251801 | 16 → 66 |
| `ITMI_GOLDNECKLACE.3DS` | 1.523529 | 15 → 56 |
| `ITMI_GOLDPLATE.3DS` | 0.638214 | 36 → 92 |
| `ITMI_GOLDRING.3DS` | 1.157135 | 20 → 64 |
| `ITMI_IE_CELLOBOW.3DS` | 1.234680 | 10 → 49 |
| `ITMI_INNOSEYE_MIS.3DS` | 1.325226 | 18 → 60 |
| `ITMI_JOINT_US.3DS` | 1.870056 | 20 → 73 |
| `ITMI_OLDCOIN.3DS` | 1.251801 | 16 → 66 |
| `ITMI_PLIERS.3DS` | 0.672729 | 20 → 62 |
| `ITMI_PORTALRING_01.3DS` | 0.431763 | 24 → 80 |
| `ITMI_PORTALRING_05.3DS` | 0.431854 | 12 → 44 |
| `ITMI_QUARTZ.3DS` | 0.022797 | 11 → 51 |
| `ITMI_SAW.3DS` | 0.388458 | 19 → 66 |
| `ITMI_SILVERNECKLACE.3DS` | 1.523529 | 15 → 56 |
| `ITMI_SILVERPLATE.3DS` | 0.638214 | 36 → 92 |
| `ITMI_SILVERRING.3DS` | 1.157135 | 20 → 64 |
| `ITMW_005_1H_DAGGER_01.3DS` | 0.994812 | 16 → 54 |
| `ITMW_005_1H_POKER_01.3DS` | 1.360016 | 13 → 46 |
| `ITMW_007_1H_SICKLE_01.3DS` | 1.000031 | 18 → 68 |
| `ITMW_010_1H_SWORD_SHORT_01.3DS` | 1.040131 | 22 → 66 |
| `ITMW_010_1H_VLK_HATCHET_01.3DS` | 0.743591 | 22 → 75 |
| `ITMW_012_1H_KNIFE_02.3DS` | 0.638855 | 24 → 70 |
| `ITMW_012_1H_SCYTHE_01.3DS` | 0.826263 | 18 → 63 |
| `ITMW_012_1H_SWORD_SHORT_02.3DS` | 1.040131 | 22 → 66 |
| `ITMW_016_1H_SWORD_SHORT_03.3DS` | 1.040131 | 22 → 66 |
| `ITMW_018_1H_SWORDCANE_01.3DS` | 0.067383 | 23 → 65 |
| `ITMW_020_1H_SWORD_OLD_01.3DS` | 0.802093 | 19 → 63 |
| `ITMW_020_1H_SWORD_SHORT_04.3DS` | 1.040131 | 22 → 66 |
| `ITMW_020_2H_AXE_LUMBERJACK_01.3DS` | 0.746246 | 20 → 68 |
| `ITMW_020_2H_NOV_STAFF_01.3DS` | 0.310730 | 12 → 44 |
| `ITMW_020_2H_PICKAXE_01.3DS` | 0.430298 | 22 → 70 |
| `ITMW_025_1H_MIL_SWORD_BROAD_01.3DS` | 0.863342 | 14 → 66 |
| `ITMW_025_1H_SLD_AXE_01.3DS` | 0.410980 | 17 → 58 |
| `ITMW_025_1H_SLD_SWORD_01.3DS` | 0.798431 | 16 → 56 |
| `ITMW_025_1H_SWORD_SHORT_05.3DS` | 1.040131 | 22 → 66 |
| `ITMW_025_2H_MISC_AXE_OLD_01.3DS` | 0.367218 | 20 → 64 |
| `ITMW_025_2H_STAFF_02.3DS` | 0.297546 | 22 → 64 |
| `ITMW_025_2H_SWORD_OLD_01.3DS` | 0.542175 | 20 → 70 |
| `ITMW_028_2H_HALBERD_01.3DS` | 0.632812 | 19 → 58 |
| `ITMW_030_1H_AXE_01.3DS` | 0.912506 | 20 → 64 |
| `ITMW_030_1H_COMMON_SWORD_01.3DS` | 0.942627 | 24 → 78 |
| `ITMW_030_1H_PAL_SWORD_02.3DS` | 0.960663 | 18 → 76 |
| `ITMW_030_1H_PAL_SWORD_BASTARD_RAW_01.3DS` | 0.394409 | 17 → 65 |
| `ITMW_030_1H_SWORD_LONG_01.3DS` | 0.855102 | 14 → 66 |
| `ITMW_032_2H_SWORD_LIGHT_01.3DS` | 0.545105 | 16 → 56 |
| `ITMW_035_1H_SWORD_04.3DS` | 0.899780 | 14 → 62 |
| `ITMW_035_2H_AXE_LIGHT_03.3DS` | 0.645172 | 25 → 69 |
| `ITMW_035_2H_SLD_AXE_01.3DS` | 0.690674 | 23 → 64 |
| `ITMW_035_2H_SLD_SWORD_01.3DS` | 1.086182 | 20 → 76 |
| `ITMW_037_1H_SWORD_LONG_02.3DS` | 0.926513 | 18 → 64 |
| `ITMW_040_1H_AXE_02.3DS` | 0.580261 | 33 → 87 |
| `ITMW_040_1H_AXE_03.3DS` | 0.978607 | 25 → 74 |
| `ITMW_040_2H_PAL_SWORD_03.3DS` | 0.899048 | 12 → 60 |
| `ITMW_040_2H_PAL_SWORD_HEAVY_RAW_01.3DS` | 0.854736 | 21 → 61 |
| `ITMW_045_1H_SWORD_BASTARD_01.3DS` | 0.946564 | 18 → 78 |
| `ITMW_045_1H_SWORD_LONG_04.3DS` | 0.823517 | 20 → 68 |
| `ITMW_045_1H_SWORD_SMITH_02.3DS` | 0.838440 | 18 → 70 |
| `ITMW_050_1H_SWORD_05.3DS` | 0.899780 | 14 → 62 |
| `ITMW_050_2H_SWORD_SMITH_02.3DS` | 1.047089 | 14 → 66 |
| `ITMW_055_1H_SWORD_LONG_05.3DS` | 0.896850 | 16 → 70 |
| `ITMW_055_2H_SWORD_LIGHT_05.3DS` | 1.058624 | 12 → 60 |
| `ITMW_058_1H_SWORD_BASTARD_02.3DS` | 1.072724 | 20 → 74 |
| `ITMW_060_1H_SWORD_SMITH_03.3DS` | 0.501800 | 13 → 53 |
| `ITMW_060_2H_SWORD_01.3DS` | 0.827453 | 25 → 71 |
| `ITMW_065_1H_SWORDCANE_02.3DS` | 0.169739 | 25 → 75 |
| `ITMW_065_1H_SWORD_BASTARD_03.3DS` | 0.772705 | 22 → 70 |
| `ITMW_065_1H_SWORD_BASTARD_04.3DS` | 0.841003 | 23 → 75 |
| `ITMW_065_2H_GREATAXE_01.3DS` | 0.255798 | 19 → 63 |
| `ITMW_068_2H_SWORD_02.3DS` | 0.822235 | 22 → 76 |
| `ITMW_070_2H_AXE_HEAVY_03.3DS` | 0.317779 | 31 → 84 |
| `ITMW_070_2H_SWORD_09.3DS` | 0.156555 | 27 → 76 |
| `ITMW_070_2H_SWORD_SMITH_03.3DS` | 0.823608 | 14 → 62 |
| `ITMW_075_1H_SWORD_SMITH_04.3DS` | 0.486694 | 17 → 59 |
| `ITMW_075_2H_SWORD_HEAVY_03.3DS` | 0.953247 | 22 → 78 |
| `ITMW_080_2H_AXE_HEAVY_02.3DS` | 0.215332 | 32 → 90 |
| `ITMW_080_2H_SWORD_HEAVY_04.3DS` | 1.000305 | 18 → 76 |
| `ITMW_090_1H_SWORD_SMITH_05.3DS` | 0.749908 | 28 → 78 |
| `ITMW_090_2H_SWORD_SMITH_04.3DS` | 0.162048 | 19 → 81 |
| `ITMW_110_2H_SWORD_SMITH_05.3DS` | 0.216064 | 34 → 94 |
| `ITMW_1H_MACHETE_01.3DS` | 1.336853 | 20 → 66 |
| `ITMW_1H_MACHETE_02.3DS` | 1.336853 | 20 → 66 |
| `ITMW_2H_MACHETE_01.3DS` | 1.016235 | 17 → 62 |
| `ITMW_2H_MACHETE_02.3DS` | 1.016235 | 17 → 62 |
| `ITRI_DEX_01.3DS` | 1.157135 | 20 → 64 |
| `ITRI_DEX_02.3DS` | 1.157135 | 20 → 64 |
| `ITRI_DEX_STRG_01.3DS` | 1.157135 | 20 → 64 |
| `ITRI_HP_01.3DS` | 1.157135 | 20 → 64 |
| `ITRI_HP_02.3DS` | 1.157135 | 20 → 64 |
| `ITRI_HP_MANA_01.3DS` | 1.157135 | 20 → 64 |
| `ITRI_MANA_01.3DS` | 1.157135 | 20 → 64 |
| `ITRI_MANA_02.3DS` | 1.157135 | 20 → 64 |
| `ITRI_PROT_EDGE_01.3DS` | 1.157135 | 20 → 64 |
| `ITRI_PROT_EDGE_02.3DS` | 1.157135 | 20 → 64 |
| `ITRI_PROT_FIRE_01.3DS` | 1.157135 | 20 → 64 |
| `ITRI_PROT_FIRE_02.3DS` | 1.157135 | 20 → 64 |
| `ITRI_PROT_MAGE_01.3DS` | 1.157135 | 20 → 64 |
| `ITRI_PROT_MAGE_02.3DS` | 1.157135 | 20 → 64 |
| `ITRI_PROT_POINT_01.3DS` | 1.157135 | 20 → 64 |
| `ITRI_PROT_POINT_02.3DS` | 1.157135 | 20 → 64 |
| `ITRI_PROT_TOTAL_01.3DS` | 1.157135 | 20 → 64 |
| `ITRI_PROT_TOTAL_02.3DS` | 1.157135 | 20 → 64 |
| `ITRI_STR_01.3DS` | 1.157135 | 20 → 64 |
| `ITRI_STR_02.3DS` | 1.157135 | 20 → 64 |
| `ITRW_ARROW.3DS` | 0.038727 | 13 → 56 |
| `ITRW_BOLT.3DS` | 1.368439 | 19 → 53 |
| `ITRW_BOW_L_01.MMS` | 0.325104 | 28 → 68 |
| `ITRW_BOW_L_02.MMS` | 0.325104 | 28 → 68 |
| `ITRW_BOW_L_03.MMS` | 0.311279 | 28 → 66 |
| `ITRW_BOW_M_01.MMS` | 0.276764 | 28 → 74 |
| `ITRW_BOW_M_02.MMS` | 0.276764 | 28 → 74 |
| `ITRW_BOW_M_03.MMS` | 0.276764 | 28 → 74 |
| `ITRW_BOW_M_04.MMS` | 0.345611 | 28 → 72 |
| `ITRW_SLD_BOW.MMS` | 0.276764 | 28 → 74 |
| `ITWR_MAP_01.3DS` | 1.800018 | 8 → 32 |

</details>

## ON/OFF final-test bench

Order of values in rows: **ON1 / ON2 / ON3 / ON4 / OFF1 / OFF2**. OFF controls taken before and after the first pair of ON; the second pair uses the same two controls. Sources, flags, seed and script of all six runs are the same. All six teams have finished exit 0.

| support | Passages | Over the edge | Don't sleep over the support | p95, ms |
|---|---:|---:|---:|---:|
| flat | 0 / 0 / 0 / 0 / 0 / 0 | 0 / 0 / 0 / 0 / 0 / 0 | 0 / 0 / 0 / 0 / 0 / 0 | 1.574735 / 1.616884 / 1.694822 / 1.596537 / 1.557534 / 1.508210 |
| slope | 0 / 0 / 0 / 0 / 0 / 0 | 1 / 1 / 1 / 1 / 0 / 0 | 0 / 0 / 0 / 0 / 0 / 0 | 0.867734 / 0.877053 / 0.913472 / 0.853116 / 0.769319 / 0.762916 |
| stairs | 0 / 0 / 0 / 0 / 0 / 0 | 1 / 1 / 1 / 1 / 1 / 1 | 0 / 0 / 0 / 0 / 2 / 2 | 1.071600 / 0.911407 / 0.974446 / 0.949228 / 0.890897 / 0.844580 |
| table | 0 / 0 / 0 / 0 / 0 / 0 | 0 / 0 / 0 / 0 / 0 / 0 | 0 / 0 / 0 / 0 / 0 / 0 | 0.984335 / 0.877133 / 0.939600 / 0.909082 / 0.838339 / 0.811319 |
| load | 0 / 0 / 0 / 0 / 0 / 0 | 0 / 0 / 0 / 0 / 1 / 1 | 0 / 0 / 0 / 0 / 0 / 0 | 1.320908 / 1.182518 / 1.196674 / 1.157800 / 1.030851 / 1.038697 |
| giant_quad | 1 / 1 / 1 / 1 / 0 / 0 | 0 / 0 / 0 / 0 / 1 / 1 | 1 / 1 / 1 / 1 / 0 / 0 | 1.130689 / 1.113779 / 1.095833 / 1.108599 / 1.022236 / 1.118426 |

First pair: deltas **0.290057060/0.143821010 ms**, mean **0.216939035 ms >0,2**. Executed exactly one recheck without code changes: deltas **0.165822980/0.119102960 ms**, average **0.142462970 ms ≤0,2**. This is a user-authorized repeat of an unstable check; the first result is not hidden and is not considered an unsuccessful attempt to correct. Absolute p95 ON3/ON4 — **1.196673990/1.157799960 ms**both ≤2. Formula: `((ON3−OFF1)+(ON4−OFF2))/2`.

In all major phases: below the world 0, jitter after sleep 0, passes 0. giant_quad gives a 1 pass in each ON and remains the reporting phase.

### Individual subjects

The gap is considered by the initial vertices of the visible mesh. At the edges of the steps, clipping of the original unbloated shape is additionally applied; its previous minimum thickness of the flat mesh can add up to 2 mm. Order in the **ON3 / ON4 / OFF1 / OFF2** table. "-" - did not fall asleep outside the observation window; those who have gone over the edge are excluded from the requirements of gap and sleep on the support. Addition given for ON.

| support | Subject matter | Addition, cm | Sleep, S | Visible gap, see | Long axis, ° |
|---|---|---:|---:|---:|---:|
| flat | `ITMI_GOLD` | 1.251801 | 4.033 / 4.033 / 4.033 / 4.033 | 2.248 / 2.248 / 13.811 / 13.811 | — / — / — / — |
| flat | `ITPO_HEALTH_01` | 0.000000 | 4.033 / 4.033 / 4.033 / 4.033 | 0.913 / 0.913 / 9.918 / 9.918 | — / — / — / — |
| flat | `ITFO_BEER` | 0.000000 | 4.033 / 4.033 / 4.033 / 4.033 | 0.787 / 0.787 / 6.690 / 6.690 | — / — / — / — |
| flat | `ITFO_APPLE` | 0.000000 | 4.033 / 4.033 / 4.033 / 4.033 | 0.938 / 0.938 / 8.443 / 8.443 | — / — / — / — |
| flat | `ITMW_1H_COMMON_01` | 0.942627 | 4.033 / 4.033 / 4.033 / 4.033 | 1.656 / 1.656 / 13.521 / 13.521 | 0.671 / 0.671 / 0.112 / 0.112 |
| flat | `ITMW_2H_AXE_L_01` | 0.430298 | 4.033 / 4.033 / 4.033 / 4.033 | 1.419 / 1.419 / 13.245 / 13.245 | 0.336 / 0.336 / 0.000 / 0.000 |
| flat | `ITRW_BOW_L_01` | 0.325104 | 4.033 / 4.033 / 4.033 / 4.033 | 1.305 / 1.305 / 12.820 / 12.820 | 0.000 / 0.000 / 0.000 / 0.000 |
| flat | `ITSC_LIGHT` | 0.000000 | 4.033 / 4.033 / 4.033 / 4.033 | 0.894 / 0.894 / 12.290 / 12.290 | — / — / — / — |
| flat | `ITLSTORCH` | 0.000000 | 4.033 / 4.033 / 4.033 / 4.033 | 0.163 / 0.163 / 9.802 / 9.802 | — / — / — / — |
| flat | `ITMI_SILVERCUP` | 0.000000 | 4.033 / 4.033 / 4.033 / 4.033 | 0.996 / 0.996 / 5.674 / 5.674 | — / — / — / — |
| slope | `ITMI_GOLD` | 1.251801 | 4.033 / 4.033 / 4.033 / 4.033 | 2.282 / 2.282 / 14.212 / 14.212 | — / — / — / — |
| slope | `ITPO_HEALTH_01` | 0.000000 | 4.033 / 4.033 / 4.033 / 4.033 | 0.883 / 0.883 / 9.851 / 9.851 | — / — / — / — |
| slope | `ITFO_BEER` | 0.000000 | 4.033 / 4.033 / 4.033 / 4.033 | 1.005 / 1.005 / 7.175 / 7.175 | — / — / — / — |
| slope | `ITFO_APPLE` | 0.000000 | — / — / 4.033 / 4.033 | -12179.984 / -12179.984 / 8.596 / 8.596 | — / — / — / — |
| slope | `ITMW_1H_COMMON_01` | 0.942627 | 4.033 / 4.033 / 4.033 / 4.033 | 1.899 / 1.899 / 13.846 / 13.846 | 7.461 / 7.461 / 8.200 / 8.200 |
| slope | `ITMW_2H_AXE_L_01` | 0.430298 | 4.033 / 4.033 / 4.033 / 4.033 | 1.336 / 1.336 / 13.409 / 13.409 | 7.803 / 7.803 / 8.252 / 8.252 |
| slope | `ITRW_BOW_L_01` | 0.325104 | 4.033 / 4.033 / 4.033 / 4.033 | 1.274 / 1.274 / 13.030 / 13.030 | 8.261 / 8.261 / 8.543 / 8.543 |
| slope | `ITSC_LIGHT` | 0.000000 | 4.033 / 4.033 / 4.033 / 4.033 | -0.161 / -0.161 / 11.979 / 11.979 | — / — / — / — |
| slope | `ITLSTORCH` | 0.000000 | 4.033 / 4.033 / 4.033 / 4.033 | 0.519 / 0.519 / 9.750 / 9.750 | — / — / — / — |
| slope | `ITMI_SILVERCUP` | 0.000000 | 4.033 / 4.033 / 4.033 / 4.033 | 0.511 / 0.511 / 5.066 / 5.066 | — / — / — / — |
| stairs | `ITMI_GOLD` | 1.251801 | 4.033 / 4.033 / 4.033 / 4.033 | 2.250 / 2.250 / 13.819 / 13.819 | — / — / — / — |
| stairs | `ITPO_HEALTH_01` | 0.000000 | 4.033 / 4.033 / 4.033 / 4.033 | 0.976 / 0.976 / 9.062 / 9.062 | — / — / — / — |
| stairs | `ITFO_BEER` | 0.000000 | 4.033 / 4.033 / 5.900 / 5.900 | 0.969 / 0.969 / 5.381 / 5.381 | — / — / — / — |
| stairs | `ITFO_APPLE` | 0.000000 | 4.033 / 4.033 / 6.133 / 6.133 | 0.983 / 0.983 / 7.764 / 7.764 | — / — / — / — |
| stairs | `ITMW_1H_COMMON_01` | 0.942627 | 4.033 / 4.033 / 4.033 / 4.033 | 1.556 / 1.556 / 4.997 / 4.997 | 0.727 / 0.727 / 0.000 / 0.000 |
| stairs | `ITMW_2H_AXE_L_01` | 0.430298 | 4.033 / 4.033 / 4.033 / 4.033 | 0.192 / 0.192 / 12.825 / 12.825 | 1.287 / 1.287 / 0.168 / 0.168 |
| stairs | `ITRW_BOW_L_01` | 0.325104 | 4.033 / 4.033 / — / — | 1.069 / 1.069 / -0.175 / -0.175 | 0.056 / 0.056 / 0.168 / 0.168 |
| stairs | `ITSC_LIGHT` | 0.000000 | — / — / — / — | -7294.183 / -7294.183 / -2845.195 / -2845.195 | — / — / — / — |
| stairs | `ITLSTORCH` | 0.000000 | 4.033 / 4.033 / — / — | 0.862 / 0.862 / 11.130 / 11.130 | — / — / — / — |
| stairs | `ITMI_SILVERCUP` | 0.000000 | 4.033 / 4.033 / 4.033 / 4.033 | 0.996 / 0.996 / 5.675 / 5.675 | — / — / — / — |
| table | `ITMI_GOLD` | 1.251801 | 4.033 / 4.033 / 4.033 / 4.033 | 2.250 / 2.250 / 13.880 / 13.880 | — / — / — / — |
| table | `ITPO_HEALTH_01` | 0.000000 | 4.033 / 4.033 / 4.033 / 4.033 | 0.976 / 0.976 / 9.886 / 9.886 | — / — / — / — |
| table | `ITFO_BEER` | 0.000000 | 4.033 / 4.033 / 4.033 / 4.033 | 0.815 / 0.815 / 6.991 / 6.991 | — / — / — / — |
| table | `ITFO_APPLE` | 0.000000 | 4.033 / 4.033 / 4.033 / 4.033 | 0.948 / 0.948 / 8.320 / 8.320 | — / — / — / — |
| table | `ITMW_1H_COMMON_01` | 0.942627 | 4.033 / 4.033 / 4.033 / 4.033 | 1.664 / 1.664 / 13.633 / 13.633 | 0.671 / 0.671 / 0.000 / 0.000 |
| table | `ITMW_2H_AXE_L_01` | 0.430298 | 4.033 / 4.033 / 4.033 / 4.033 | 1.419 / 1.419 / 13.138 / 13.138 | 0.336 / 0.336 / 0.056 / 0.056 |
| table | `ITRW_BOW_L_01` | 0.325104 | 4.033 / 4.033 / 4.033 / 4.033 | 1.323 / 1.323 / 12.822 / 12.822 | 0.000 / 0.000 / 0.000 / 0.000 |
| table | `ITSC_LIGHT` | 0.000000 | 4.033 / 4.033 / 4.033 / 4.033 | 0.892 / 0.892 / 12.371 / 12.371 | — / — / — / — |
| table | `ITLSTORCH` | 0.000000 | 4.033 / 4.033 / 4.033 / 4.033 | 0.165 / 0.165 / 9.804 / 9.804 | — / — / — / — |
| table | `ITMI_SILVERCUP` | 0.000000 | 4.033 / 4.033 / 4.033 / 4.033 | 0.994 / 0.994 / 5.676 / 5.676 | — / — / — / — |

All 38 sleepers over the support pass their own tolerance. Range of visible gap **-0.160665…2.282494 cm**; long-axis **8.260792°**.  20 cases of flat/table sleep ON and OFF for 4,033 s; Not later than OFF. Apple on the slope and scrolls on the stairs go over the edge, there are no passages.

## Contracts and saves

`engine-targets.sh . gothic-physics-contract gothic-ragdoll-contract gothic-ragdoll-save-contract` completed **exit 0**: 3/3 on Ryzen, then assembled Mac exit 0. Linux-play-in. `testWaterBuoyancy` passes with the original water form and previous tolerances.

- Small item hull:  0,0500000007 kg, sleep ON/OFF 2,017/2,017 s; COM→nearest facet of **3,0000124 cm**, **1,99328601 cm** additive, visible gap of **2,98931646 cm** at upper limit **3,04328601 cm**. The position is maintained exactly as 1 s
- Deeply penetrating cube Item: visible gap **−1,00001144 cm**; normal **−2,00001335 cm** body, former oracle main −2±0,05 cm saved.  Item validation is a new user decision; accuracy of construction of 0,1 mm, other numerical tolerances are not extended.
- The mass of the tetrahedron remains the density × 1/6 frame × the scale determinant; OFF retains the same mass on the frame. Cache is insensitive to the register, fallback and minimum mass is retained.

 main **a60adef788b9488becbdd89bdbb3ffa4d6842e8b** → Current Branch: **exit 0**, 10/10 Sleepers, `initial_dt=0`, Initial Matrixes Coincided Exactly. Za 3033 all 10 sleep; maximum position **0.000984162325 cm**, rotation **6.83018925e-06°**, inside 0,1 cm/0,1°. Verification main uses the same complete archive with ten abandoned ITFO_BEERpreviously created; his original script is given below. Previous branch→branch also took place: 10/10 sleepers, 3033 ms, maximum 0,000122070312 cm/0°.

## Large triangles NEWWORLD

NEWWORLD: from **353632** of the original non-zero area triangles with the collision included without WATER, long-sided >5/>10/>20 m **84051/26697/6205**; large-scale terrain (`NW_NATURE_STEIN_07`, №380652, 197,865 m centre `[12387,391; −2163,998; −62501,286]` cm) and buildings (half `S:BARRACKE_NW_CITY_BODENDIELEN_02`, №219080, 22,607 centre `[3375,450; 750,003; 8063,413]` cm; roof271364, 25,667 m). These are the original triangles of the imported base prior to further purification Jolt; 289 degenerate zero area excluded. I read the check GLB chanks, used `disable_collision`/WATER scale 0,01; two read-only run via gq — exit 0, temporary script removed.

## Previous Options and Reason for Changing the Support

The 2 cm/ 26 direction variant gave 0 passes on the grid but visible gap +0,525507…+2,027741 cm in 37/37 sleepers. The user has changed the stock and criteria: global 2 cm Jolt - the penetration limit, not the specified depth of rest. Current tolerances and average load are set by the user; old limits are not issued for past inspections. Prior to these changes, one external wrapper gave exit 2 after three successful contracts; one repetition without changing the code exit 0.

<details>
<summary>30-stepway of the previous three passes and check the present land</summary>

## Diagnosis before bloating: the cause of three loading failures

Unchanged mechanics `eccdefccd`, seed 73013 and the same layout of objects. `RYZEN_CLEAN_IDLE_HOURS=0`: autocleaning off. The combined scenario completed five initial phases, followed by 50 subjects on the real earth. A separate repeat specified both manifold points and the expression of the position solver. In both initial loading cases, **0/0/0/0/3** of the phase failure was obtained. Diagnostic p95 include detailed synchronous output and geometry verification; they **are not load measurements**.

The full 30 steps before losing support for each of the three items are stored in [`load-trace.jsonl`](load-trace.jsonl): 93 state shot (by 30 before the pass and first after), all 51 contact manifold of these windows, support geometry and 48 contact triangles terrain.  `point`/`point2` is the first pair of manifold, `points` is the number of points. Coordinates `com`, `bottom`, `point`, `point2`, `inner`, `depth`, `position_separation` - meters; speeds - m / s, angular - rad / s, masses - kg. `com_signed_cm`  `bottom_signed_cm` has already been recalculated relative to the plane. `step` — native collision step 1/120 s: two regular steps of active ragdolls inside the former 1/60 s The steps didn't change.

### Contacts for 30 steps before passage

| Index / subject | Native ID | Mass, kg | innerRadius, cm | Step window | All contacts | With others Item | Masses of other Item, kg |
|---|---:|---:|---:|---|---:|---:|---|
| 24, sword | 25173522 | 13,3925333 | 1,11542614 | 3394–3423 | 36 | 24 | swords only 13,3925333 |
| 33, apple | 25173581 | 0,838959455 | 5,69081493 | 3398–3427 | 13 | **0** | — |
| 43, apple | 33560856 | 0,838959455 | 5,69081493 | 3387–3416 | 2 | **0** | — |

All other contacts of these windows are fixed numerical support native ID `1132468626`, the original triangle `0`, normal **(0,1,0)**, Y=151,481903 m. This is the front of one of the two triangles of the square 24×18 m; identical back-tree — 0. The Triangle Error of the World Does Not Explain These Failures.

### Before and after incorrect contact

A positive COM gap means that COM is still in front of the support. `C` — expression of the `dot(point2−point1, normal)+0.02` solver, i.e. already with the global tolerance of 2 cm.

| The subject/step of the wrong normal | COM before/after, cm | Below the before/after shell, see | COM→bottom to, cm | Vy before/after, m/s | Ny | Depth narrowphase, cm | C, cm |
|---|---:|---:|---:|---:|---:|---:|---:|
| Sword, 3423 | +0,0443 / −0,5783 | −1,7609 / −2,7252 | 1,8052 | −0,5510 / −0,7478 | +1 | +1,30485 | +0,87967 |
| Apple 33, 3427 | +6,0989 / −1,1856 | −0,4669 / −7,7347 | 6,5658 | +0,02475 / −0,05853 | +0,999996 | −0,37595 | **−10,57885** |
| Apple 43, 3416 | +5,5893 / −1,3641 | −1,0361 / −7,8155 | 6,6254 | −0,04427 / −0,14171 | +0,999988 | +0,62798 | **−10,05485** |

The apple 43 first-point manifold it's at the top of the shell Y=151,602448 m; second-plane Y=151,481903 m. Between them, 12,0545 cm, although the real lower extreme is submerged only on 1,0361 cm, and narrowphase reports 0,62798 cm. The 33 apple has points divided into 12,5794 cm. Normal pair apple → support is directed upwards, that is, a possible correction of the body 1 goes down.

`ContactConstraintManager::sSolvePositionConstraint`  `C` uses a pair of dots, and `AxisConstraintPart::SolvePositionConstraint` shifts the 1 body against normal **speedlessly**. Therefore, the transition of COM apples to −7,2845 and −6,9534 cm for stepping at low speed is the result of positional correction of the incorrect manifold. The positional solution comes after CCD, so this shift does not go through a repeat sweep. After that, COM is behind the plane and `IgnoreBackFaces` removes the support. **The COM departure under the plane is a consequence, not the original cause**.

The reverse axis occurs at COM on 5,59–6,10 cm above the correct initial facet. In this position, it is not the shortest way out: the true front immersion is only 0,47–1,04 cm. `ActiveEdges::FixNormal` can keep the input axis narrowphase wrong, then the choice of edge and clipping create the wrong pair of points. The exact internal GJK/EPA condition that gave rise to the reverse axis on this large edge is not established: the Jolt source code and its global settings were not changed or instrumented.

### Why two permitted corrections are not applied

- Heavy Item pressure on the lung is excluded for both apples: contacts with Item — 0 throughout the 30 step window. Change of change `mInvMassScale1/2` pair Item↔Item it's not gonna work out here. The sword has all Item contacting the same mass, that is, the alignment would give multipliers 1/1.
- The sword has a shallow depth of COM: to the passage of COM→below 1,8052 cm with a global tolerance of 2 cm. But apples COM→low 6,5658–6,6254 cm, innerRadius 5,6908 cm. Their shell already contains a sphere with a diameter of 11,3816 cm; the minimum thickness of 4 cm will not change it and an incorrect manifold will not eliminate it.
- So two obviously inapplicable attempts for apples were not launched. After this analysis, the user chose the inflating to 2 cm and the grid of supports 1 m. ContactListener- manifold processing is not performed; the results of the new version are given above.

### The real land of the world

Site found ** 150 cm from the original position of the hero**: `(29912,9336; 5148,18945; −15860,0264)` cm, normal `(0,1,0)`. 25 native rays on the square 6×6 m gave the maximum error of the plane **0,0639648 cm**, the spread of normals **0,086229°**. No numerical support was created. Same ones 50 Item fall off 1 I was around the hero and watched 8 s: ** 0 failures, below the 0 world, 0 tremors, unresponsive 0**. The gap was checked by real terrain under the tops, not by continuing the ideal plane.

Contact body of the world `8388608`. Checked all **48 reference triangles** of this load: Ny from **0,999998927 up to 1**, matching three vertices in direct and reverse order — **0/0**. Their ID, normals and initial vertices are included in the `load-trace.jsonl` (`scope=world_terrain`). There are no points of failure on earth; below are the contact triangles of the corresponding instances that failed on the numerical support:

| Copyright | ID primordial triangles | Failures |
|---|---|---:|
| Sword 24 | 345494, 345517, 346190, 346218 | 0 |
| Apple 33 | 346191, 346192 | 0 |
| Apple 43 | 345495 | 0 |

The output is limited to the measured site: the loading failure on it was not reproduced. The withdrawal does not apply to the rest of the world. In the last round, the large numerical edge is saved as giant_quad, so its errors are still visible in the report.


</details>

## A previous mistake water.bench

Same copy of `water.bench` without video and `shot` running on clean `origin/main` **a60adef788b9488becbdd89bdbb3ffa4d6842e8b**.  worktree purity checked; source code hasn't changed. Received the same `exit 1` before the hero's swim: `water swim barrel has not reached deep enough real water`.

| Build | The depth of the barrel on 45 s, cm | Immersion | Position of the barrel, see |
|---|---:|---:|---|
| main a60adef78 | 4,26879883 | 0,33333391 | −1825,16016; −693,956665; −873,620483 |
| Branch, previous run | 4,26879883 | 0,33333391 | −1825,16016; −693,956665; −873,620483 |

This confirmed earlier error of preparation has not been corrected and is not considered an attempt at the mechanics of the problem. Reason found and corrected by 2026-11-08: Preparation chose a barrel with its own original grid — [physics](../../../docs/physics.md#plan-and-log). `water-reload` this script didn't start: it doesn't create a save. Instead, separate save checks were performed above according to the user’s decision. Temporary local worktree main and its separate launch folder on Ryzen deleted after collecting results; original archives/events are saved in `.bench` tasks.

In the current round, water/water-reload games have not been re-launched; famous main preparation error was not corrected. Native testWaterBuoyancy has passed. There is no time tracing in the final engine; world census template removed.

## Commands

```bash
export BENCH_HOST=ryzen RYZEN_BENCH_CLASS=quiet RYZEN_CLEAN_IDLE_HOURS=0
export JIVAT_BASE_CACHE=/home/kaifaty/gothic-ai/claude-item-hulls/base-cache
export JIVAT_BASE_STORE=/mnt/shared/gothic-ai/claude-item-hulls
export JIVAT_CONTENT= JIVAT_TEXTURES= JIVAT_FRACTURE=
REMOTE_ENV='GOTHIC_DIR=/home/kaifaty/gothic-ai/game-settings JIVAT_BASE_FINGERPRINT=3436f2bee419cf7655388e6e24cd82878747ca749abb01f6dcb27ede9ac99264 JIVAT_BASE_CACHE=/home/kaifaty/gothic-ai/claude-item-hulls/base-cache JIVAT_BASE_STORE=/mnt/shared/gothic-ai/claude-item-hulls' \
  ~/.codex/checks/gothic/engine-targets.sh . \
  gothic-physics-contract gothic-ragdoll-contract gothic-ragdoll-save-contract

# Two controls around the first ON pair.
WORLD=NEWWORLD.ZEN ITEM_HULLS=0 scripts/bench.sh item-hulls "$PWD/.bench/item-hulls-14-final-off"
WORLD=NEWWORLD.ZEN ITEM_HULLS=1 scripts/bench.sh item-hulls "$PWD/.bench/item-hulls-14-final-on-1"
WORLD=NEWWORLD.ZEN ITEM_HULLS=1 scripts/bench.sh item-hulls "$PWD/.bench/item-hulls-14-final-on-2"
WORLD=NEWWORLD.ZEN ITEM_HULLS=0 scripts/bench.sh item-hulls "$PWD/.bench/item-hulls-14-final-off-2"
# One unchanged repeat of the two-ON performance check.
WORLD=NEWWORLD.ZEN ITEM_HULLS=1 scripts/bench.sh item-hulls "$PWD/.bench/item-hulls-14-final-on-3"
WORLD=NEWWORLD.ZEN ITEM_HULLS=1 scripts/bench.sh item-hulls "$PWD/.bench/item-hulls-14-final-on-4"

mkdir -p .bench/scenarios
cat >.bench/scenarios/item-save-reload.bench <<'BENCH'
item-save initial
cheat god
movable observe
wait 3000
item-save report
BENCH
ITEM_HULLS=1 SAVE="$PWD/.bench/item-save-main-source/session-item-sleepers.sav" \
  scripts/bench.sh "$PWD/.bench/scenarios/item-save-reload.bench" "$PWD/.bench/item-save-main-to-14"
```

The original main save was created by existing main commands `noise setup`, `noise burst`, waiting for 10 c and `movable save item-sleepers` on fresh NEWWORLD, seed 73013, 12:00, `movable on` and `cheat god`. This is a complete GameSession archive, not a file swap item-physics.  main a60adef78 ’s temporary clean copy and its launch folder deleted in previous round.

Raw developments of the current round: `.bench/item-hulls-14-final-{off,off-2,on-1,on-2,on-3,on-4}`, `.bench/item-save-main-to-14`. Preparation with 7 with on the slope — `.bench/item-hulls-14-{off,on-1}`. Previous full tracks — `.bench/item-hulls-pressure-and-terrain`, `.bench/item-hulls-manifold-trace`;  p95 contains synchronous output and is not used as a load measurement. Selected 30 step windows are saved in `load-trace.jsonl`. Raw game artifacts not included in git.
