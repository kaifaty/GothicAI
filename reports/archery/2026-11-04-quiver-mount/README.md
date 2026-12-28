# The quiver behind the right side: place, movement, measurements

2026-11-04. Branch `claude/quiver-mount`, PR #864.

## Purpose and what is accepted

**Goal.** Hang a quiver with arrows at the hero and NPC archers while wearing a bow. His reloading will then take the arrow from the quiver with his hand ([recharging](../2026-11-04-reload-from-quiver/README.md), variant A - thigh).

**How we got to the bottom of this.** The quiver cannot be pierced by the body. Hardly on his thigh, his arm and leg pierced him. The pendulum twitched from the push of the brush. Discussion of these problems — [research.md](research.md).

**The outcome differs from the review recommendation.** The analysis advised the place of 60° and the spring of 3,5 Hz. The result is 50°, no spring:
-  50° is chosen by re-sampling on armor mesh, not on the bare body ([`research/sweep_armour.json`](research/sweep_armour.json));
- spring removed: pelvic acceleration noise.

**What the user has accepted** (2026-11-04, clip-wise):
- quiver-like appearance in place of 50° with rigid fastening and cession;
- touching at the ring to 3,4 cm and at the bottom in the run to 5 cm (full test bench - up to 5,2 cm). These are listed in "the Restrictions".

## Design

Code — [`quiver.h`/`quiver.cpp`](../../../Jivat/common/graphics/mesh/quiver.cpp), `MdlVisual::updateQuiver`, `Npc::updateQuiver`.

- **When you see it.** While wearing a bow, in the hands or behind the back. With a crossbow and without a bow, there is no quiver, without arrows it is empty.
- **Place.** The ring at the mouth is hard on `BIP01 PELVIS`:
  - 50° right-side;
  - not closer than 20,5 cm from the axis of the body;
  - mouth at 105 cm above the soles;
  - back to 20° and out to 8°.

  Outwardly, the ring shifts the smack of the worn armor standing, in the binding position, with a gap 2 cm.
- **Turn.** Tough quiver. Around the vertical, he turns halfway around the pelvis against the pelvis `BIP01 SPINE1`. The quick part of the turn is separated from the slow filter with constant 0,6 s, so the turn of the onion rack is not transmitted.
- **Assignment.**
  - The quiver rotates around the ring on two axes, to 12°.
  - A turn is sought by one solution for all touches at once: the smallest sum of squares of penetrations. Touching at the ring, closer to 7 cm on the axis, are not considered.
  - Sources: right thigh, shin, foot, forearm and hand (hit capsules), up to 80 points of armour at the foot and 80 others (floors), bow and two-handed on the back.
  - The solution is a gradient descent from the past response, with a small penalty per corner and per shift.
  - The result is through a critically attenuated filter: 90 % per 0,15 s, no more than 1° per 1/60 s
  - Wide sleeves of quiver mantles do not push.
- **Arrows.** The arrow bag the character wears. Arrow is placed on the pole, the points converge to the axis at the bottom.  0/1/3/6/9/12 arrows on the steps 0, 1, 2–4, 5–9, 10–19, 20+.
- **Reloading backlog.** `Npc::setQuiverTaken(n)` it shows fewer arrows in n.
- **Body.** Model `ITRW_QUIVER` ([model](../../content/2026-11-quiver/README.md)). The suspension belts are deployed under the place 50° parameter `around` in [`quiver.py`](../../../scripts/content/mesh3d/blender/quiver.py). The shape of the pipe hasn't changed.
- **Cost.** Only a layer of the species, without Jolt and without collision with the world. Further 25 m from the camera or with an undrawn body, the quiver hangs at rest without calculation.
- **Disable switch.** `JIVAT_QUIVER=0`.

## Stand columns

 `metrics.csv` refers to the hero or the person being watched `watch`.

| Column | Purpose |
|---|---|
| `qv_on` | quiver |
| `qv_arrows` | boom |
| `qv_leg`, `qv_legt`, `qv_legl` | leg in the pipe, cm; the depth of this axis, cm; left leg, cm |
| `qv_arm` | hand or head in the tube, cm (the mantle - sleeves) |
| `qv_armor` | armour, except for legs and hands (floors), cm |
| `qv_bow`, `qv_2h`, `qv_blade` | bow and two-handed on his back in the pipe; arrow behind wall, see |
| `qv_mx`, `qv_my`, `qv_mz` | pelvic-head |
| `qv_out` | removal of the ring from the axis of the body, cm |
| `qv_top`, `qv_bottom` | archer estuary; their bottoms, see |
| `qv_swing`, `qv_back`, `qv_outward` | deviation from rest: all, bottom back, out, ° |
| `qv_yield` | assignment, ° |
| `qv_twist` | quivering against `SPINE1` around the vertical, ° |
| `qv_us` | pitch price, quiver, μs |
| `qv_gnd`, `qv_gndm` | pipe and mouth under the world, see: beam down the collision of the world over the points of the outer wall ([evasion](../2026-11-05-quiver-rolls/README.md)) |

Test environments:
- [`quiver-quick`](../../../scripts/bench/quiver-quick.bench) — no video, five armors;
- [`quiver-mount`](../../../scripts/bench/quiver-mount.bench) — full, clip-perfect;
- [`quiver-clips`](../../../scripts/bench/quiver-clips.bench) — user-slip;
- [`quiver-places`](../../../scripts/bench/quiver-places.bench) —  `quiver place/still` site probe, for study only.
- [`quiver-rolls`](../../../scripts/bench/quiver-rolls.bench) — heroism quivery ([sample](../2026-11-05-quiver-rolls/README.md)).

Stand teams: `arrows <npc> <n>`, `mds <npc> <ОВЕРЛЕЙ.MDS> [off]`, `quiver place …`, `quiver still on|off`.

## Mouth for recharging animation

The mouth in the axes of the bone `BIP01 PELVIS`: x - up the body, y - left (minus - right), z - forward. Values by `quiver-quick`:

| Armour | `qv_mx` | `qv_my` | `qv_mz` | takeaway |
|---|---|---|---|---|
| `Leather_L` | 4,5 | −13,5 | −16,1 | 21,0 |
| `BDT_H` | 3,2 | −15,1 | −18,0 | 23,5 |
| `MIL_M` | 3,9 | −14,1 | −16,8 | 21,9 |
| `PAL_H` | 3,2 | −13,2 | −15,7 | 20,5 |
| `KDF_H` | 5,0 | −15,2 | −18,2 | 23,7 |

**Way of the hand.** The mouth stands behind the right side, 13–15 cm to the right and 16–18 cm back from the pelvis. Hand to quiver goes back and down, behind the thigh. In the position of the shot from the right shoulder to the mouth of 46–47 cm with a length of the arm about 64 cm, from the hand after release - about 65 cm ([`research/analysis.py`](research/analysis.py)).

## Figures

### `quiver-quick`

Mac, five-armour. Scenes: gunshot sight, bow running, `S_WALKL` walking, militia gait and relaxed, running, sneaking. Worst scenes:

| Armour | leg deeper than 10 cm | ring-leg | hand and forearm | flooring | bow/two-hander/blade | largest deviation, ° | leap-over, ° |
|---|---|---|---|---|---|---|---|
| `Leather_L` | 4,99 | 2,03 | 0,33 | 0,33 | 0,00 | 11,82 | 1,03 |
| `BDT_H` | 3,98 | 0,00 | 1,72 | 2,77 | 0,00 | 11,79 | 1,02 |
| `MIL_M` | 4,17 | 3,36 | 0,15 | 3,14 | 0,00 | 11,95 | 1,03 |
| `PAL_H` | 4,58 | 0,00 | 3,37 | 3,94 | 0,00 | 11,99 | 1,03 |
| `KDF_H` | 4,42 | 0,00 | 5,02 (sleeve) | 5,02 | 0,00 | 11,99 | 1,03 |

Price: median 13,9 μs, 95 % — 23,7 μs per quiver per frame (4920 frames).

### Complete `quiver-mount`

Mac, 227 clip. Five armors of the hero and NPC, two-handed bow on the back, arrow steps. Worst scenes:

| Whoa | Armour | leg deeper than 10 cm | ring-leg | hand and forearm | flooring | bow/two-hander/blade | deviation, ° | leap, ° |
|---|---|---|---|---|---|---|---|---|
| hero | `Leather_L` | 5,20 | 2,01 | 0,24 | 0,24 | 0,00 | 11,84 | 1,03 |
| hero | `BDT_H` | 3,89 | 0,00 | 1,72 | 2,77 | 0,00 | 11,73 | 1,02 |
| hero | `MIL_M` | 5,04 | 3,36 | 0,00 | 3,14 | 0,00 | 11,96 | 1,02 |
| hero | `PAL_H` | 4,78 | 0,00 | 3,33 | 3,71 | 0,00 | 11,99 | 1,03 |
| hero | `KDF_H` | 4,25 | 0,00 | 5,00 (sleeve) | 5,00 | 0,00 | 12,00 | 1,03 |
| hero | `Leather_L + двуручник` | 0,00 | 0,14 | 0,00 | 0,00 | 0,00 | 5,17 | 0,88 |
| NPC | `Leather_L` | 0,00 | 0,00 | 0,00 | 0,00 | 0,00 | 11,76 | 1,02 |
| NPC | `BDT_H` | 0,00 | 0,00 | 0,00 | 2,72 | 0,00 | 11,22 | 1,02 |
| NPC | `MIL_M` | 0,00 | 2,88 | 0,00 | 0,67 | 0,00 | 11,91 | 1,02 |
| NPC | `PAL_H` | 3,55 | 0,00 | 0,00 | 2,85 | 0,00 | 11,98 | 1,03 |
| NPC | `KDF_H` | 3,69 | 0,00 | 2,97 (sleeve) | 2,97 | 0,00 | 11,73 | 1,02 |
| NPC | `Leather_L + двуручник` | 0,00 | 0,00 | 0,00 | 0,00 | 0,00 | 0,03 | 0,01 |

Price: median 10,70 μs, 95 % — 20,40 μs per quiver per frame (19632 frames).

Arrow steps: `hero_arrows00_fr` — 0; `hero_arrows01_fr` — 1; `hero_arrows05_fr` — 6; `hero_arrows20_fr` — 12; `hero_arrows50_fr` — 12; `npc_arrows00_fr` — 0; `npc_arrows01_fr` — 1; `npc_arrows05_fr` — 6; `npc_arrows20_fr` — 12; `npc_arrows50_fr` — 12.

### Shot line

`manual-aim.bench` on the final assembly of Mac, on the 44 shot in each run:
- the speed of the arrows coincides in all pairs;
- direction: two identical runs with quiver diverge to 0,041, with quiver against `JIVAT_QUIVER=0` - to 0,040.

The test bench is non-deterministic, therefore, the distributions of `m_off` (arrow angle from the point of sight are compared, °):

| Run | p50 | p90 |
|---|---|---|
| quivery, 1 | 0,994 | 54,388 |
| quivery, 2 | 0,992 | 54,395 |
| quiverless | 0,994 | 54,395 |

- two runs with quiver diverge on 0,002 on p50 and 0,007 on p90;
- with quiver against no more than 0,002 and 0,007.

The difference between "quiver against without" is no more than the spread of two identical runs. Data on NAS in `manual-aim/`.

**Ways of quiver code.** None of them hit the sight, the appearance of an arrow or physics:
- `Npc::updateQuiver` — decides if the quiver is visible; reads the bow and number of arrows from inventory and builds a mix of the species. It is called at the beginning of `Npc::tick` and from `Inventory::updateView`.
- `Npc::setQuiverTaken`, `Npc::refitQuiver` — reload and test bench team.
- `MdlVisual::setQuiver`, `MdlVisual::clearQuiver`, `quiverPoints` — poke-up armour.
- `MdlVisual::updateQuiver` — the concession step at the end of `Npc::updateAnimation`, after all the layers of posture. Reads the bones of the species, writes only matrices of quiver mesh.
- `MdlVisual::syncAttaches`, `setTextureOwner`, `rebindAttaches`, `clearVisualBody` — position of the quiver and arrows in it, texture, change of skeleton.
- `Inventory::itemOfClass`, `ProtoMesh::skinVertexData` — reading.

Pose (`Pose`), `BowDraw`, `Aim`, `Bullet`, `DynamicWorld` and Arrow in Hand (`setAmmoItem`) do not change quiver.

## Clips

On NAS: `/mnt/shared/gothic-ai/quiver-mount/`:
- `full/` — full `quiver-mount`: 227 clips translated into 60 k/s, `metrics.csv`, `bench.log`;
- `quick/` — `metrics.csv` and the short-bed `bench.log`;
- `user/` — videos for the user (`quiver-clips`): walking and running in light skin, gait of the militia in paladin armor, NPC in bandit armor, two large frames of suspension;
- `manual-aim/` — three-run matching shot line;
- `old-rigid-2026-11-04/` — clips of the first, hard circle.

 sha256 of all 243 files matched local copies.

## Limitations

- **Touching at the ring to 3,4 cm** (militia, relaxed walk). The thigh reaches the mouth. To remove 2–3 cm rotation, you need to 17–25° ([`research/need_angle.json`](research/need_angle.json)). Accepted by the user's eye.
- **Touching at the bottom in running to 5,2 cm** (pulp; militia — 5,0). The foot covers the pipe on two sides: the thigh outside in the middle, the lower leg at the bottom. The turn to 12° does not remove both, the turn is not faster than 1° per frame. Accepted by the user's eye.
- **Paladin’s brush in the gait of the militia – 3,4 cm.** The search of places did not find a place where the plate hand passes by, and the bow and two-handed do not interfere.
- **Mantles - up to 5 cm.** Wide sleeves of mantles - fabric: they do not push the quiver.
- **Why there's no spring.**  G2 clips go to 25 k/s, and the engine interpolates the keys linearly. Acceleration of the point on the quiver axis in walking 7,75 m/s² in medium-square, up to 36,6 m/s², peak spectra 24,9 Hz. A 1,8 Hz spring from one pelvis swung the quivers on 11°.  3,5 Hz spring rested on the 3° limit and jumped to 2° per frame. So the quiver is hard.
- **A jump over the frame 1,03°.** The concession step is limited to 1° at a point on 30 cm on the axis, and the measurement considers the deviation at the angles of inclination, hence the unnecessary 0,03°.
- **Knicker doesn't face the world** and not swinging by the wind.
- **One exit of the ring to the armor.** Fitting under armor is in the position of binding.
