# The quiver in evasions and near the ground

2026-11-05. Branch `claude/quiver-rolls`.

## Rationale

The quiver on the right hip is taken by clips of walking and running ([report](../2026-11-04-quiver-mount/README.md)). The first test of this branch showed that in evasions ([`docs/physics.md`](../../../docs/physics.md), "Hero's evasion in melee") he goes to the ground: to 47 cm pipe in slow rolling back, to 21 cm in sneaking. The user watched the clips and asked to fix.

## Design intent

A real quiver on a belt in a tumbler presses the ground: it lies along the body, and then returns. That's it:
- **The Earth is another source of concession**, in the same solution as the foot, hand, floors and equipment on the back.
- **Ground to land 90°.** The usual touches are still 12°.
- **Body weaker than earth.** While the earth is pushing, the body and armor weigh 0,1 against 4 near the ground: the quiver goes where the body lies on the ground and the camera barely sees it.
- **Weight.** In the same decision - a fine for the height of the middle of the pipe above the ground. The quiver that the earth pushes falls on it, not rises.
- **The earth is pushing fast:** no faster than 20° per 1/60 s, no instant jump. The target is taken and the position of the pelvis through 50 ms.
- **Returns** — critically fading filter without flight: 90 % per 0,25 s.
- **General mechanism.** Standing, walking, running and sighting the ground does not reach the quiver: there are no rays, the behavior is the same.

## Design

Code — [`quiver.cpp`](../../../Jivat/common/graphics/mesh/quiver.cpp) (`Quiver::step`), [`MdlVisual::updateQuiver`](../../../Jivat/common/graphics/mdlvisual.cpp).

- **Where is the land.** The rays on the static collision of the world (`DynamicWorld::rayStatic`) are launched only when the bottom of the pipe is closer to 10 cm to the ground, and to 16 cm back.
  - Three beams - around the pelvis in 30 cm from it, two - under the middle and bottom of the pipe.
  - Through the hits, the plane of the least squares is put, raised to the highest hit.
  - New rays – when the pelvis or bottom of the tube has moved to 10 cm.
- **Solution.** First the usual concession to 12°, now the land.
  - If the earth is still in the pipe, the decision is repeated at the corner, until 90°.
  - In this solution: ground, body and armor (far points of armor to 120 - back, thigh, second leg), weight of the quiver.
  - Start - past response and rough brute force: 8 sides at three corners.
- **Regimes.** Earth pushes (`qv_gmode=1`) – the quiver goes straight to the target, no faster than 20° per 1/60 s The push is held until the pipe moves away from the ground at 2 cm.
  - (`qv_gmode=2`) - 90 % filter per 0,25 s, same limit.
  - S 12° and closer, the usual concession (12°, 1° for 1/60 s 0,15 s).
- **lying still** non-count. The quiver step is also called in the body in the ragdoll.
- **Disable switch** former: `JIVAT_QUIVER=0`.

## Test setup

[`quiver-rolls`](../../../scripts/bench/quiver-rolls.bench), onara field, 16:00, `slowmo 4` ( `metrics.csv` — 1/120 from game):
- single-handed `HUMANS_1HST1`, bow and quiver worn;
-  `MIL_M` medium armor: rolling in four directions;
- heavy `PAL_H`: slow rolling in four directions (forward - with `toggle melee_barge`) and push shoulder;
- light `Leather_L`: Lever forward and right;
- sneaking up in light armor and in the robe of a fire-magician `KDF_H`;
- NPC-the archer sits on the ground like a fire (frozen, so that he does not get a weapon on the hero);
- A real knockdown of the hero: stunned balance and a two-handed punch, from kick to lift.

 [`rolls.py`](rolls.py) script writes tables below, [`rolls.json`](rolls.json) and clips:
- the evasion is compared with the clip on the tag `rec` in `bench.log`;
- the jump is divided by the mode: "from the ground", where `qv_gmode` is not 0, and "other".

```
TEMPEST_WINDOW_SIZE=1280x720 JIVAT_CONTENT=<корень> WORLD=NEWWORLD.ZEN BENCH_HOST=local scripts/bench.sh quiver-rolls <out>
python3 reports/archery/2026-11-05-quiver-rolls/rolls.py <out> --clips <папка> --json reports/archery/2026-11-05-quiver-rolls/rolls.json
```

Content root: `models` – from `content-staging/anim-strikes/models` (avoidance and `T_1HBARGE`), `meshes` and `materials` – from `content-staging/quiver/content` (model of quiver).

Stand columns:

| Column | Purpose |
|---|---|
| `qv_gnd`, `qv_gndm`, `qv_gndt` | under the collision of the world, see: the whole pipe, the ring of the mouth, the pipe from 16,75 cm down; rays downwards over 108 points of the wall |
| `qv_botup` | the centre of the ground below, see |
| `qv_gmode`, `qv_gon` | (0 – normal concession, 1 – earth pushes, 2 – return); rays included |
| `qv_trunk` | points of the bones of the pelvis and back in the (tube, cm torch, buttock, belt of armor) |
| `qv_clear` | the bottom of the tube above the ground according to the quiver, see |
| `qv_rays`, `qv_rayus`, `qv_cpu` | beaming at a step, their time, Mx; quiver-time on stream, μx |
| `qv_ax`, `qv_ay`, `qv_az` | quiver-axis |
| `qv_need`, `qv_needb`, `qv_needo`, `qv_needbody` | the smallest turn, taking the pipe out of the ground without taking into account the body, its direction and how much body is in the way |

## Figures

Mac, finale.

### Before and after: pipe in the ground

"Do" is the first sample of this branch: a quiver without land in the solution, the whole pipe under the collision of the "world." After is the whole (pipe at the ring it reaches behind the mouth) and a pipe from 16,75 cm down.

| Evasion | before, cm | after: all/from 16,75 cm | slope after, ° |
|---|---|---|---|
| middle armor, roll back | 21,09 | 5,77 / 0,14 | 2,1 → 38,4 |
| middle armour, left | 32,91 | 3,32 / 0 | 4,1 → 85,0 |
| middle armour, right | 3,00 | 0 / 0 | 4,9 → 7,4 |
| middle armour, forward | 40,18 | 1,57 / 0 | 0,4 → 69,6 |
| heavy, slow-back | 47,29 | 8,28 / 0 | 0 → 89,4 |
| heavy, slow to the left | 20,19 | 1,30 / 1,30 | 11,4 → 52,7 |
| heavy, slow to the right | 19,85 | 0,01 / 0,01 | 0 → 29,2 |
| heavy, slow forward | 44,29 | 0,07 / 0,07 | 5,7 → 80,7 |
| shoulder-push, jerk-push | 0 | 0 / 0 | 0 → 0 |
| sneaking (`quiver-quick`, valley at Xardas Tower) | 18,9 / 19,2 / 21,5 (skin / `KDF_H` / `PAL_H`) | 29,3 / 28,3 / 12,1 — 2 / 8 / 3  108 frames deeper than 2 cm (up to: 16 / 19 / 27) | — |
| sneaking up (Onara field, this test bench) | — | 0 / 0 | to 5,6 and 12,0 |

The whole pipe after editing is basically the mouth: it is rigid (below, "Limitations").

### All cases

| clip | what | extends, MS | tube in the ground, cm (MS > 2 cm) | mouth, cm | torso | leg (left leg) | hand | armor | deviation, ° | jump off the ground/other, ° |
|---|---|---|---|---|---|---|---|---|---|---|
| `mil_roll_back` | medium: roll back `T_1HROLLB` | 920 | 0.14 (0) | 5.77 | 0.00 | 3.94 (3.94) | 0.00 | 0.00 | 38.4 | 19.83 / 0.98 |
| `mil_roll_left` | medium: roll left `T_1HROLLL` | 920 | 0.00 (0) | 3.32 | 0.60 | 2.58 (0.00) | 0.00 | 0.60 | 85.0 | 19.94 / 0.31 |
| `mil_roll_right` | medium: roll right `T_1HROLLR` | 920 | 0.00 (0) | 0.00 | 2.41 | 2.80 (0.00) | 0.00 | 2.41 | 7.4 | 7.25 / 1.02 |
| `mil_roll_forward` | medium: roll forward `T_1HROLLF` | 920 | 0.00 (0) | 1.57 | 1.87 | 2.55 (0.00) | 0.00 | 1.87 | 69.6 | 19.94 / 0.54 |
| `pal_heavyroll_back` | heavy: heavy_roll back `T_1HROLLHEAVYB` | 1280 | 0.00 (0) | 8.28 | 4.95 | 4.38 (4.38) | 0.00 | 4.95 | 89.4 | 20.00 / 0.44 |
| `pal_heavyroll_left` | heavy: heavy_roll left `T_1HROLLHEAVYL` | 1280 | 1.30 (0) | 0.00 | 2.94 | 1.67 (0.00) | 0.00 | 2.94 | 52.7 | 19.99 / 1.01 |
| `pal_heavyroll_right` | heavy: heavy_roll right `T_1HROLLHEAVYR` | 1280 | 0.01 (0) | 0.00 | 1.94 | 0.00 (0.00) | 0.00 | 1.94 | 29.2 | 19.94 / 0.27 |
| `pal_heavyroll_forward` | heavy: heavy_roll forward `T_1HROLLHEAVYF` | 1280 | 0.07 (0) | 0.00 | 1.23 | 0.00 (0.00) | 0.00 | 1.23 | 80.7 | 19.96 / 1.00 |
| `pal_barge_forward` | heavy: barge forward `T_1HBARGE` | 1040 | 0.00 (0) | 0.00 | 3.91 | 0.00 (0.00) | 0.00 | 3.91 | 0.0 | 0.00 / 0.00 |
| `lea_dash_forward` | light: dash forward `T_1HDASHF` | 600 | 0.00 (0) | 0.00 | 0.00 | 0.00 (0.00) | 0.00 | 0.00 | 0.0 | 0.00 / 0.00 |
| `lea_dash_right` | light: dash right `T_1HDASHR` | 600 | 0.00 (0) | 0.00 | 0.00 | 0.00 (0.00) | 0.00 | 0.00 | 0.0 | 0.00 / 0.00 |
| `lea_sneak` | sneaking, light armor | 3991 | 0.00 (0) | 0.00 | 0.00 | 0.00 (0.00) | 0.00 | 0.00 | 5.6 | 5.17 / 0.00 |
| `kdf_sneak` | sneaking, the fire-bender's robe | 3991 | 0.00 (0) | 0.00 | 0.00 | 0.00 (0.00) | 0.00 | 0.00 | 12.0 | 8.19 / 1.00 |
| `npc_sit_ground` | NPC bonfire | 3991 | 2.64 (8) | 0.00 | 1.79 | 0.46 (0.00) | 5.55 | 5.55 | 90.0 | 20.00 / 1.00 |
| `hero_knockdown` | knockdown of the hero: kick, lying down, lifting | 6491 | 11.99 (117) | 6.84 | 3.27 | 5.00 (4.21) | 4.68 | 4.68 | 88.6 | 20.00 / 1.00 |

| clip | ground pushes, ms | the ground in the ground, see below | rays | price p50 / p95 /naib., μx | time of naib flow, μx |
|---|---|---|---|---|---|
| `mil_roll_back` | 275 | 4.4–36.8 | 85 | 16.5 / 41.0 / 2661 | 110 |
| `mil_roll_left` | 267 | 2.7–38.0 | 85 | 16.6 / 53.8 / 192 | 71 |
| `mil_roll_right` | 83 | 2.4–8.4 | 45 | 16.1 / 34.8 / 314 | 58 |
| `mil_roll_forward` | 200 | 3.2–36.0 | 65 | 16.2 / 43.1 / 158 | 64 |
| `pal_heavyroll_back` | 250 | 5.0–50.3 | 110 | 19.5 / 66.9 / 696 | 86 |
| `pal_heavyroll_left` | 525 | 2.8–34.4 | 80 | 19.8 / 61.5 / 383 | 170 |
| `pal_heavyroll_right` | 208 | 4.3–23.1 | 55 | 20.2 / 45.2 / 164 | 66 |
| `pal_heavyroll_forward` | 350 | 2.1–24.3 | 80 | 19.8 / 56.5 / 126 | 87 |
| `pal_barge_forward` | 0 | — | 0 | 19.6 / 26.0 / 807 | 42 |
| `lea_dash_forward` | 0 | — | 20 | 16.6 / 25.1 / 584 | 99 |
| `lea_dash_right` | 0 | — | 0 | 17.0 / 22.5 / 65 | 50 |
| `lea_sneak` | 250 | 2.8–7.9 | 135 | 17.7 / 40.0 / 98 | 52 |
| `kdf_sneak` | 300 | 2.0–8.3 | 140 | 16.9 / 37.5 / 584 | 53 |
| `npc_sit_ground` | 2750 | 1.8–15.1 | 110 | 15.0 / 53.6 / 441 | 144 |
| `hero_knockdown` | 3033 | -8.0–37.8 | 165 | 17.5 / 43.6 / 132 | 88 |

- "armour:" all points of armour and body except (legs with torso and arms); "torso": points of the pelvic and back bones.
- "The leap of other" 1,01–1,02° - error of the counting on two rows; code-limit — 1°.
- "Below the pipe above the ground" negative in the knockdown - shots of the fall, when the quiver has not yet had time.

### Sitting and lying down while the body is still

| Chance | stretch, ms | bottom of the pipe above the ground, see | pipe from 16,75 cm in the ground, cm | mouth, cm | torso/leg/hand, cm | quid 1/60 s, ° |
|---|---|---|---|---|---|---|
| campfire | 2300–3990 | 4,8–6,4 | 0 | 0 | 0 / 0 / 5,6 | ≤ 1,6 |
| knockdown, back | 1250–1650 | 21,1–27,8 | 0,72 | 6,8 | 3,3 / 5,0 / 3,3 | to 20 (quiver looking for an exit) |
| knockdown, on your side | 1750–3700 | −0,5–28,4 | 5,1 | 5,8 | 1,5 / 1,7 / 1,9 | up to 20 |

The quiver is sitting on the ground next to NPC. The hand of the seated person touches the tube on 5,6 cm: the hand lies on the knee at the thigh.

### Cost

**Scenes without land** (`quiver-quick`, five armors, against the base of the `9db701b6` branch on the same Mac). Budget: No more than base plus 2 μx for 95 % of frames for each scene.

| Scene | base, p95: run 1 / 2 | branch, p95: run 1 / 2 | base, p50 | branch, p50 |
|---|---|---|---|---|
| sight | 17,6 / 19,1 | 18,7 / 19,3 | 11,9 / 12,3 | 13,5 / 13,8 |
| bow-running | 24,1 / 19,5 | 20,2 / 19,3 | 12,2 / 12,4 | 13,8 / 13,9 |
| walk | 23,9 / 30,2 | 25,4 / 24,3 | 15,7 / 16,1 | 17,1 / 17,2 |
| militia-walk | 25,5 / 37,1 | 28,9 / 27,2 | 16,7 / 17,5 | 18,2 / 18,3 |
| relaxed walk | 25,0 / 27,3 | 26,3 / 26,2 | 16,6 / 17,3 | 18,5 / 18,2 |
| run | 26,3 / 27,5 | 27,4 / 26,9 | 17,6 / 18,5 | 19,7 / 19,4 |

- On average, two runs of the branch against the base  p95 from −3,3 to +0,7 μs  p50 +1,2…+1,6 µs. Checking the proximity of the ground every frame.
- The militia's gait in the first comparison gave +3,4 µs (25,5 → 28,9). The second run of the base is 37,1: the base itself in this scene walks at 11,6 μs, so +3,4 is noise.
- The quiver values in these scenes coincide with the base up to 0,01 cm (`qv_legt` is written in 0,1 cm increments and diverges by one step). There are no rays in walking, running, walking and sighting in any frame.

**Land regime.** Budget: 95 % of frames is not more than 70 μs, processor time of quiver in the frame is not more than 200 µs. In the second table above:
- rollovers: p50 16,1–20,2, p95 34,8–66,9 µs;
- sneaking: p50 16,9–17,7, p95 37,5–40,0 µs;
- sitting: p50 15,0, p95 53,6 µs;
- knockdown: p50 17,5, p95 43,6 µs;
- CPU quiver time - the highest 170 μs (slow roll to the left).

Emissions of the total step time to 2,7 ms is not the time of the quiver: the processor time of its flow to the same frames is not higher than 170 μs, the flow just waited. In a previous run of the same code, CPU time was once 216 μs (slow rollback), in the final run of the code — 86.

## Clips

The user took a quiver near the ground on these clips 2026-11-05.

On NAS: `/mnt/shared/gothic-ai/quiver-rolls/`, 1280×720, 60 k/s, up to 4,5 MB.  sha256 of all 71 files matched local copies.
- For each case, two files are: `<клип>.mp4` in real time, `<клип>_slow2x.mp4` is twice as slow.
- Clips: eight rolls, two jerks, shoulder push, two sneaks, sitting by the fire, hero knockdown.
- Camera in 2 m back-right; seated — `view full`. Knockdown shot from top to right in 2,3 m: while the hero lies, his position goes to 85 cm underground, and the camera test bench now looks at the ground above it.
- Former clips - in `before/`Attempts to `attempts/`.
- `compare/` — five rolls twice as slow, left was (`before/`), right became.

## Limitations

- **Lying on the back of the quiver can't lie down.** On the back of the hero lies about 0,4 s (in the test environment 1250–1650 ms). The ring sits on the pelvis and there it goes into the ground on 6,7 cm. To the pipe does not go into the ground, it has to rise from the ring: the bottom of the pipe on 21–28 cm above the ground, in the body to 3,3 cm in (previous runs to the ground 3,7). This is a user decision, option "g". The next step is if the user doesn’t take the form: the ring slides down the belt when pressed by the ground.
- **Knockdown, on the side (1750–3700 ms): the pipe goes into the ground to 5,1 cm**, for the entire clip of the knockdown - up to 12 cm on (the footage of the fall). This is above the 2 cm; decision "D" only concerned the position on the back. The reason is the same: the ring on the pelvis in the ground to 5,8 cm, and the body prevents the quiver from lying down.
- **The plane of the earth takes support from the feet.** The proximity of the earth is considered from the position of the character or the previous plane. On the slope that rises to the right thigh, the rays will turn on later. In measurements, this was not: in all frames with a pipe deeper than 2 cm the rays are included.
- **The mouth goes into the ground to 8 cm** (slow rollback - 8,3, knockdown — 6,8). The ring is hard on the pelvis, turning it does not take away.
- **The knocked down and dead have no NPC quiver.** Gothic scripts perform unconsciousness and death `AI_UnEquipWeapons`: `Npc::nextAiAction` → `Inventory::unequipWeapons` ([`npc.cpp:7512`](../../../Jivat/common/world/objects/npc.cpp), [`inventory.cpp:571`](../../../Jivat/common/game/inventory.cpp)). The bow is removed and the quiver is visible only while the bow is on. When the combat knockdown of the hero (stunning and punching) the bow remains.
- **Slow roll back in lats** now goes into the ground on 0 cm, to edit - 47 cm. There is no threshold for it: heavy rolls according to the plan of combat will be remade with their animations, the new one will be checked with this test bench.
- **Snacking in `quiver-quick`** (valley at the Xardas Tower:)frames with a pipe deeper than 2 cm became less (2 / 8 / 3 against 16 / 19 / 27), but in single frames deeper - to 29 see (to be corrected 21). On the Onara field in this test bench — 0.
- **Sitting by the fire**  NPC touches the pipe to 5,6 cm.
- **Land-plane** — five-ray. A step or stone between the quiver rays cannot see. The overhanging object of the world is counted as land.
