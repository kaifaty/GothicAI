# Blast links: only what is near is ripped by the impact

**Goal.** The box and barrel do not break down into all the details at once. The punch rips nails and hoops next to it. Everything that is left connected falls with one body: the wall, the corner of the box, the barrel with the break. How long it breaks, decides the blow:
- fist knocks out board-two;
- two-handed weapon pulls out the wall;
- fireball blows everything away.

This is the 1 [destruction](../2026-11-destruction-system/README.md) step ("tree standard"), the second circle of the view. User solution - 2026-11-08: "Yes, make connections".

**Why.** Video after [#1000](https://github.com/kaifaty/GothicAI/pull/1000): boards no longer fall, hoops fall, but both things fall apart too flat. The barrel is laid with chamomile from 20 rivets, the box is laid out in rows, as if it had been dismantled.

| Barrel, 15 with after impact | Box, 15 with after impact |
|---|---|
| ![chamomile](barrel-daisy.jpg) | ![box is laid out](crate-laid-out.jpg) |

There are two reasons:
- when broken, all connections are broken at once: all nails, all hoops, all grooves of the bottoms;
- each piece receives the same push from the center (`outward`). It is a trap of "a smooth push in all directions" from [tree-notes](../../content/2026-11-wood-fracture/README.md#how-other-projects-handle-this).

## How it breaks down in practice

**Author's Broken Visuals of Gothic** — standard ([census](../2026-11-destruction-system/README.md#which-looks-like-its-destructible-but-doesnt-break)):
- `NW_HARBOUR_CRATEBROKEN_01` — a box without part of the walls, next to it lies a whole wall, its boards and remained knocked together;
- `OC_BARREL_V1_DESTROYED` — slab-head.

![broken Box: Original on left, our remaster on right](gothic-broken-crate.jpg)

**The box is ripping at the joints.** Nails come out at the struck boards, the boards are torn through the hats ([tree-note](../../content/2026-11-wood-fracture/README.md#how-it-breaks-down-in-practice), CSIR 1932). The rest of the nails hold. Conclusion: After impact, the walls and corners are knocked together.

**The barrel is held by hoops tightened on rivets.** No description of the broken barrel was found. Output from the device and author's visual:
- the slacks are broken and broken, and the hoop remains on the other rivets;
- the hoop falls off when he has nothing to hold - it took more than half of the rivets of his belt.

## How other projects solve this

- **NVIDIA Blast.** Pieces have connections to safety margins. Damage comes to a point, with radius and distance decline. The link to the exhausted supply is broken. After that, the connected groups of pieces ("islands") become separate bodies ([Blast 1.1](https://docs.nvidia.com/gameworks/content/gameworkslibrary/blast/1.1/api_docs/files/pageintroduction.html)). New versions consider the graph voltage, and the strength of broken ties receive divergent groups ([Omniverse](https://docs.omniverse.nvidia.com/extensions/latest/ext_blast.html)).
- **Unreal Chaos.** There are clusters, the threshold of damage by the level of the cluster or by the strength of the material and connectivity ([DamageModelTypeEnum](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/DamageModelTypeEnum)). Forum traps:
  - the cluster breaks down completely if any of its pieces are touched;
  - extra ties in the graph leave pieces hanging in the air ([forum UE](https://forums.unrealengine.com/t/break-geometry-collection-smallest-pieces-first/501898)).
- **Source.** The wreckage is drawn with hands, immediately with walls and stumps, without connections ([Prop_Data](https://developer.valvesoftware.com/wiki/Prop_Data)). Cheap, but every break looks the same, from the fist and from the explosion.

## Current implementation in code

- **Point and type of impact.** `meleeStrike`  `damageMovableVob` stores the `breakPoint` impact point and direction `breakDirection`. The type of impact on the spot is known: fist, one-handed or two-handed (`FractureRule::Melee`), arrow (`arrow`), push or spell force. And it does not persist.
- **Breakdown.** `breakMovableVob` chunk-up. The speed of the pieces is set by `FractureMotion` - blow with attenuation, push from the center, rotation and limit.  Jolt group filter prevents hoops from colliding with their broken tree.
- **Pieces of format 3** lie in the coordinate system of the whole thing, and the body of the piece stands in the position of the thing. Therefore, several pieces are folded into a single composite body (`StaticCompoundShape`) without shifts.
- **Drawing and preservation - piece by piece.** `syncFragments` gives a piece a matrix of his body; preservation writes in a piece of `present`, `permanent` and sleep time. Cleaning (`cleanupFragments`) and the "three biggest" are also going down the chunk.

## Approach

### 1. Format

In 3 version, after the pieces there is an optional block:

```
bonds N
bond A B KIND x y z
```

- `A < B` — piece-room.
- `x y z` — the point of communication in centimeters of the source, in the same system as the tops of the pieces.
- The file without the block behaves as it does now: each piece is its own body.

| `KIND` | What | Strength |
|---|---|---|
| `NAIL` | nail: board to rack, bar, end | 1,0 |
| `HOOP` | hoop stick; all the connections of one hoop - his ring | 1,0 |
| `GROOVE` | bottom-board | 1,2 |
| `DOWEL` | bottom-board | 0,8 |
| `ALONG` | strip of board not yet split along the fibre | 0,7 |
| `ACROSS` | half a rivet or board not yet broken across | 1,5 |

### 2. Who writes the connections

Links find [`scripts/fracture/debris.py`](../../../scripts/fracture/debris.py) cutter when cutting 3 version, next to shells. The generators and packaging did not rule.
- **Where do they touch.** Two pieces touch if the points of the closed parts of one lie no further than 3 mm from the faces of the other on an area from 1 cm². Sampling step - 5 mm. Nail hats don't count.
- **Point of contact** — mid-touch.
- **Type of communication** — the names of the parts that the generator gives: `stave-`, `hoop-`, `lid-`, `bottom-` at the barrel; `plank-`, `post-`, `batten-`, `lid-` box-side.  `-strip-`, `-half-`, `-top` suffixes are chunks of one part.
- **No ties.** The debris with other names is cut without a block of connections, as before.

- **Box.**
  - `NAIL` — in parts of different orientations relating to the edge: board to the rack, board to the middle bar, board of cover to the end. The boards of one wall lying together are not connected.
  - `ALONG` — between the split bands, `ACROSS` - between the halves of the fracture.
- **Barrel.**
  - `HOOP` — a rivet to each hoop through which it passes.
  - `GROOVE` — bottom-board to rivets in its arc.
  - `DOWEL` — bottom-board.
  - The rivets get cuts across between hoops bound `ACROSS`. Then the slacks break, not come out completely.
  - Limit - 64 piece.

### 3. Rule of failure (engine)

The rule of determinism.
1. **Impact-like radius** `R`:  20 cm fist, single-handed 35, two-handed 55, 12 arrow, push 30. Fireball and other blows by the power of spells break all ties.
2. **Communication's breaking**, if the nearest of its two pieces is from the point of impact no further `R / прочность`. Distance to the shell of the piece. In `HOOP` communication, distance is taken only from the rivet (a piece not from `METAL`): the hoop is held on the rivets until the ring is whole.
3. **Hit by a piece** — the nearest piece is not from `METAL` – loses all its connections. The hoop is not struck: the sword on the hoop beats the rivet under it. The whole thing from `METAL` takes just the nearest piece.
4. **The Ring.** The only way the hoop lets go is if more than three-quarters of the `HOOP` connections are broken, the rest of them break, and the hoop falls off (`ring=0.75`;  2026-11-10 – more than half, `ring=0.5`, user decision on clips A and B).
5. **Islands.** Linked groups by surviving connections become bodies.
   - One piece is his shell, like it is now.
   - Several pieces – `StaticCompoundShape` from their shells.
   - Group mass - sum of mass of pieces. Friction, sound and buoyancy are taken on the material with the largest volume in the group.
6. **Push.** Single chunks get `FractureMotion` as they do now. A group of several pieces receives an inherited movement and a blow with attenuation from its center of mass, without a push from the center of the thing and without rotation.
7. **Filter hoops - between groups.** The `METAL` group only does not encounter groups of its own fault in which there are `WOOD`.

Numbers change without assembly: `JIVAT_FRACTURE_BONDS="fist=20,one=35,two=55,arrow=12,impact=30,nail=1,hoop=1,groove=1.2,dowel=0.8,along=0.7,across=1.5,ring=0.75,remnant=0.5"`. They're picked up by clip.

**Cleaning, residues and preservation - by group.**
- The group disappears.
- Forever there are three largest groups in terms of volume.
- Saving writes the number of his group at the piece. Old save without numbers - each piece has its own group.

**Second step, after taking.** The second blow to the group rips her further — [method](#step-two-re-strike). The group's strong hit on the ground tears its ties - the next step.

## Acceptance

The user accepts - by clip of the test bench `own-wood-fracture-clip`: "was" - `working-12` (without links), "became" - a set with links. Single-handed, side-and-close impact.

** 2026-11-09 verdict: accepted.** The user took the clips of the third circle and the box, and the barrel I ("accept both of them").  `working-13` set is included in the game’s work content (`building_set.py enable working-13`). Accepted with known flaws of the barrel: a gap of five rivets is read weakly, the inside of the rivets is illuminated as the outer. The residues don't break a second time - this is the second step.

Fences are not a reason to accept, only protection from obvious breakdown:
- **One-handed punch.**
  - Groups more than one.
  - The largest group is not less than the 40% of the volume of a thing: a thing does not crumble completely.
  - No more individual pieces 12.
- **Fireball** (`destruction-on`): all ties are broken.
- **Physics.**
  - 0 failure.
  - Through 15 with everything on land sleeps.
  - Physics p95 ≤ 2 ms.
  - Bodies after breakage are smaller than pieces.

## Liaison wreckage: set `working-13`

2026-11-08, branch `claude/debris-bonds-content`. The link is found by the cutter (paragraph 2 "Method"). The engine doesn’t read them yet – it’s a separate task.

**Barrel: Ten rivets clipped.**  `barrel.json` key `debris.broken` 3 → 10. Cut rivet - two halves with a torn edge in the middle between the second and third hoop. Half are connected `ACROSS`: at the site of impact, the rivet breaks, in the distance remains intact.
- Whole `model.glb` hasn't changed (SHA-256 `cae24a5a…`).
- Open edges 0, twisted shells 0, pieces come into each other no more than 0,04 mm.
- In the collection of seams, the cuts are not visible: the debris is read with a whole barrel.

| Gathered | Up |
|---|---|
| ![assembled](barrel-precut-assembled.jpg) | ![fly-off](barrel-precut-exploded.jpg) |

Atlas overbaked on `barrel-debris-atlas.json`, wreckage packed `pack_prop.py --debris`. The packaging was then recycled into a copy of the `barrel-bonds-1` barrel to keep `barrel-wear-metal0` and `working-12` as they were. The former remains are preserved in `mesh3d-barrel-concept/debris-b3` and `debris-atlas-b3`.

**Set `working-13`** assembled `building_set.py compose` of the same twelve parts as `working-12`only with `barrel-bonds-1` instead `barrel-wear-metal0`. The crate's wreckage, just like in `working-12`copied from `rigging-build/crate/atlas/`source is recorded in `composition.json`. `.convex-parts` furniture `convex-parts.sh content`. `enable` never-start.

**Cutting** — `fracture.sh content`,  `--verify` 's repeat yields the same bytes:

| | Pieces | Shells | Links | Groups in whole |
|---|---|---|---|---|
| Barrel | 42 (was 35) | 164 (was 160) | `HOOP` 80, `GROOVE` 56, `DOWEL` 6, `ACROSS` 10 | 1 |
| Box | 38 | 38 | `NAIL` 127, `ALONG` 5, `ACROSS` 1 | 1 |

Box connections:
- the slacks are nailed to their pillars;
- sideboards - to the racks and the middle bar;
- boards of the cover - to the upper boards of the ends, the extreme ones also to the pillars and upper boards of the sides.

The boards of one wall are not connected. Each rivet or half of the barrel is held on those hoops through the belt of which it passes. The bottoms of the boards sit in the slots of their rivets and are connected by cantons among themselves.

## Linked clip

2026-11-08, branch `codex/debris-bonds`. The engine reads the connections (1 and 3 "Method"), the `working-13` set carries them.  `JIVAT_FRACTURE_BONDS` and fly-off numbers are silent, nothing was picked up. Second circle: the hoop rule (3, the user's decision on the first clip) and the camera from the impact side. Third: the hero leaves the gap in front of a large "couple".

**Test setup** — `own-wood-fracture-clip`, Ryzen,  1280×720 window, the same single-handed weapon hitting +z. "Was" - `working-12` (no ties), "became" - `working-13`, the same engine and the same cameras. Clips (left "was: no ties", right "became: links") collected [`make_clip.py`](../../content/2026-11-wood-fracture/clips/make_clip.py) notes about the tree:
- [`clips/barrel-was-now.mp4`](clips/barrel-was-now.mp4) — barrel;
- [`clips/crate-was-now.mp4`](clips/crate-was-now.mp4) — box.

**Cameras.** The impact opens a quarter of +x/−z things: the barrel is a rivet `stave-06…10`, the box - the angle at the rack `post-al`. Both cameras are on this side at an angle, the hero is on the left:
- large pair - `240 100 -140`, target `20 5 -20`, 2,9 m;
-  `300 120 -200`, `0 -10 -10`, 3,8 m target.

The cameras were selected by four test runs, 24 points: from the side −z under 45°, from the side of +x, low, top. The impact, connections and flight did not change.

**The hero in the breach.** The attack one-handed leads the hero with a body in the contour of the thing. The barrel has exactly a quarter of a breach, and any camera on the impact side has closed the breach ([second-round](barrel-bonds-hole-hidden.jpg)). So after recording, when the pieces are asleep, `destruction2 stand` puts the hero where he stood before the impact, and only then a large pair is "filmed". It is done for both items and for "was" that pairs are compared the same way. The recording goes as before, with a hero. The hero moves at the barrel on 70,5 cm, at the box on 18,9 cm. Stand announces `# @timeout 600`. Why the capsule of the hero enters the body of the group is a separate question, it is not understood.

Groups with names of pieces give [`clip_groups.py`](clip_groups.py). Order of the pieces in `model.fracture` This is the order of nodes in the output `fracture-gltf-extract --nodes model.debris.glb <вывод>`not in order JSON GLB. Warning: The extractor has two arguments, and the second one is overwriting. A single path call after `--nodes` takes `--nodes` for the source and zeros out GLB.

| Barrel, 15 s | Box, 15 s |
|---|---|
| ![tie-barrel](barrel-bonds-after.jpg) | ![link-box](crate-bonds-after.jpg) |

**Fences** (one-handed;  15 after breakdown, unless otherwise stated):

| Fence | barrel | box | threshold |
|---|---|---|---|
| cuskov | 42 | 38 | — |
|  = tel | 9 (first-round 12) | 13 | more than one, fewer bodies than pieces |
| Share of the largest group | 0,80 (was 0,76) | 0,66 | ≥ 0,40 |
| Single chunks | 8 (was 11) | 12 | ≤ 12 |
| Failed (pieces/bodies) | 0 / 0 | 0 / 0 | 0 |
| Sleeping (pieces/bodies) | 42/42, 9/9 | 38/38, 13/13 | everything |
| Entering the ground by contact Jolt, see | 0,09 | 0,50 | ≤ 1 |
| The drawing below the ground on the tops, see | 7,24 (`stave-08-top`; test-run 2,10) | 0,71 | — |
| They are in each other’s hands, (and they are in different)groups | 0,50 | 0,50 | ≤ 1 |
| Hoops on the ground | 0 from 4 (was 3) | — | — |
| Median displacement of pieces, see | 4,4 (loose-knit 80,7) | 1,1 (loose-knit 82,4) | — |
| Trembling 13→15 s, cm | 0 | 0 | 0 |
| Engine breakdown, MS | 0,58 and 8,14 in two identical runs (without 0,31 connections and 0,56) | 0,20 and 0,18 (without 0,20 links 0,22) | — |

**What groups are in 0,5, 2 and 15 s.** The groups are the same in all three marks: the connections are broken only in the moment of breakdown (repeated impact and impact on the ground - the second step of the note).
- **Barrel.** The largest group (34 piece): rivets `stave-01…05`, `stave-11…20` with the upper halves of `stave-02-top`, `05-top`, `11-top`, `13-top`, `15-top`, `16-top`, `17-top`, `lid-1…4`,  `bottom-1…4` bottom and all four hoops `hoop-1…4`. Single (8): `stave-06`, `stave-07` and `stave-07-top`, `stave-08` and `stave-08-top`, `stave-09` and `stave-09-top`, `stave-10` – a five-pillar gap. There are no other groups. The hoops were torn by 5 connections from 20 (no more than half), so they all remained on the barrel.
- **Box** — first-round. The largest group (26 pieces): racks `post-ar`, `post-bl`, `post-br`, all side B (`plank-side-b-1…5`), upper board of side A (`plank-side-a-1` in three stripes) end B (`plank-end-b-1…5`), upper end board A (`plank-end-a-1` in two halves), `lid-3…6` cover, slats `batten-a`, `batten-b`. Single (12): `post-al` rack, A `plank-side-a-2` side boards (two lanes) `-3`, `-4`, `-5`, A `plank-end-a-2…5` end boards, cover `lid-1`, `lid-2`.

**Fireball** (`destruction-on`, `working-13`,  `destruction_compare.measured` parsing) not re-shooted: hoop rule only works for radius impacts, spell force still tears all ties. Numbers of the first round:
- five things (three boxes, two barrels) – all ties are broken  15 each item has the same number of groups how many pieces (3 × 38 + 2 × 42 = 198 tel);
-  p95 1,84 ms (2 threshold), mean 0,70 ms frame with a breakdown of 15,7 ms, a breakdown in the engine 0,10–0,40 ms, 119,5 FPS;
- sleep through 15 s: on land sleep 197/197, in water 1 (sleeps to 30 s), underground 0.

**View - what you see in the clip.**
- **Box** from the side of the impact reads better than before: the angle is knocked out, you can see inside the box, the boards lie in front of it. The rest is a box with a lid, nothing hangs.
- **Barrel.** Hoops no longer fall: the barrel stands whole with four hoops. The upper halves of `07…09-top` have fallen out, the two lower rivets of the breach are bent outwards. A big couple now without a hero ([before | after, large](barrel-bonds-breach.jpg)). You can see the curved rivets, the light chips on the fractures and the notch in the edge at the lid. The upper part of the breach is weakly read: through it you can see the inner side of the far wall with hoops, illuminated in the same way as the outer one. It's an observation of the light inside the thing, it's not a rule here.

![before and after, big](barrel-bonds-breach.jpg)

**First round (before the hoop rule).** The `hoop-2…4` hoops lost all ties and fell through a standing barrel: the hoop itself was considered the closest piece of its `HOOP` connections and, being closer to `R = 35 см` to the impact, tore all 20, no matter how far the rivets stood. There were 12 bodies, 11 single pieces, a share of the largest group of 0,76, 3 hoop on earth. The cameras were on the side of +x and back (+x/+z); snatch.

## Step two: re-strike

2026-11-09, user decision after acceptance: "Let's make sure that the repeated blows continue to destroy".

**Goal.** The rest of the world beats on the same rules as the whole thing. A box with a knocked out angle from the next impact loses another wall or angle, a barrel with a breach - more rivets. So, let's get to the details. Now the remainder does not break at all: the blade stops against it, and only. The hero also passes through the remainder.

**Current implementation in code.**
- Blade sees debris bodies (`C_Fragment`): body larger than 0,5 m stops swing, small pieces only push (`collisionworld_melee.cpp`). The only thing that calls a failure is `meleeStoppedMovableVob`, and it only accepts the whole thing (`contact.movableVob`).
- Arrows, spell power and push break through `damageMovableVob`: also only the whole thing.
- Character controller (`CharacterVirtual`) is facing `C_Item` and `C_MovableVob`but not with `C_Fragment` (`collisionworld_character.cpp`). Living Body Shells (`C_LivingBody`) do not collide with debris either. Therefore, the attack of the hero leads him into the contour of the barrel, and you can enter the rest of the box.

### Approach

1. **Remainder** — multi-piece. A single piece is one detail, it does not break further, only pushes, as it is now.
2. **What's hitting.** The blade and fist as the rest stopped the swing; arch; spell-power. The kind of blow is the same `FractureHit`. The push (`Impact`: body against body, residue against ground) does not break the remainder in this step: otherwise the pieces of the first breakage would break when falling, and the accepted appearance would change. Hitting the ground is the next step.
3. **Safety margin.** The whole thing accumulates damage to `health` of its class. The rest is saved the same way, his stock — `health × доля объёма × remnant`.  `remnant = 0,5` default: broken thing shattered, nails half out, hoop loose. At `remnant = 0`, breaks every beat. The new number is in `JIVAT_FRACTURE_BONDS`, along with the rest. A hit below stock only pushes the rest, as it is now.
4. **Rule** —  1–5 "Method", but only over the surviving links within the impact residue. The point of impact is translated into the system of pieces through the posture of the body residue. The next piece of the leftover is not the `METAL`. The hoop ring counts all of its `HOOP` ties, broken before. The power of the spell tears all the remnant's ties.
5. **New bodies.** Each new group and each piece receives the speed of the old body in its center of mass (`v + ω × r`) and the push on the 6 item "Method": center - center of mass of the residue. Filter hoops - between all groups of things.
6. **One stroke, one break of the remainder**, whole-piece.
7. **Character and remnant.** The character controller encounters the bodies of debris, the largest size of which is from 0,5 m (the blade threshold): rests on them and pushes, like a moving thing. Small pieces remain passable. Trap: in the moment of breakdown, the hero can stand inside a new body, and then the breeding will push the rest. The new body doesn't collide with the character until they're separated.
8. **The remains are forever.** After each breakdown, the three largest groups of things are re-selected forever. The group that fell out of the three receives the usual cleaning time from this moment.
9. **Conservation** writes which ties are broken, and the accumulated damage of each residue. Preserving the 3 circuit loads as follows: the connections between the pieces of one group are intact, there is no damage.

### Acceptance

The user takes the video: the same one-handed blow on the barrel and the box, then the second and third blow to the remainder, the camera from the impact side. Fences:
- the first blow gives the same groups as in the received clip: the barrel 9 bodies, the box 13;
- each second strike that breaks through the stock, tears the rest: more bodies, the largest group less;
- the hero does not enter the remainder, and on the boards on the ground passes without stopping;
- 0 failure;  15 after the last stroke, everything sleeps; penetration - no more than 1 cm;
- fireball still tearing up everything;  p95 `destruction-on` is no more than 2 ms; residual breakage time recorded;
- the preservation between the strokes gives the same connections and groups after loading, and the next strike is the same result that without saving the.

## Clip of re-blows

2026-11-11, branch `codex/bonds-repeat`. Engine – second step on the 1–9 "Method" above: `remnant=0.5`, `ring=0.75` (user decision 2026-11-10, B option)below, single pieces when the residue is broken without push from the center (section below).  `working-13` set, all numbers are silent.

**Test setup** — [`own-wood-remnant-clip`](../../../scripts/bench/own-wood-remnant-clip.bench), Ryzen, window 1280×720. Place, seed, noon and cameras like `own-wood-fracture-clip`. On the barrel, then on the box:
1. first blow with one hand, as in the accepted clip;
2. three repeated strikes on the largest group: `destruction2 remnant 6` hits until the remainder breaks, no more than 6 swings;
3. hero-walk (`destruction2 walk 300`).

Recording one-on-thing: from first hit to pass after third break. A large frame - after each break, in front of him `destruction2 stand`.

Clips:
- [`clips/barrel-remnant.mp4`](clips/barrel-remnant.mp4) — barrel, 74,4 s;
- [`clips/crate-remnant.mp4`](clips/crate-remnant.mp4) — box, 76,3 s

Large footage after the first strike and each of the three ruptures of the remnant (left to right, top to bottom):

| Barrel | Box |
|---|---|
| ![barrel: four ruptures](barrel-remnant.jpg) | ![box: four tears](crate-remnant.jpg) |

**Where to put a hero.** Direct single-handed (`S_1HATTACK`) strikes the blade to the top of the thing in 126 cm forward and 28 cm to the right of the hero's feet. This is the `melee-blade-shadow.jsonl` blade log, touching the top at 110 height see: 125,8–128,9 and 27,3–28,9 cm in six runs.

The test bench looks for a point of material from above. Starts from the first strike and walks around the rest of the steps 30°. On the line to the center of mass of the largest group of rays down through 2 cm find the first point of its own body, not lower than 30 cm under its top. The side he misses if on top of the broken piece before or it is above this point in 20 cm around it (rays through 4 cm). The hero test benchs up so that the blade landing falls on this point.

Two 2026-11-10 sight corrections, both by blade log:
- ** 4 grid instead of 10.** With hoops held, the second approach to the barrel stopped six times on top of the broken rivet `stave-06`: it is held by whole hoops. The touch was at a height of 107 cm, in 7 cm from its center. The 5 cm thick rivet passed between the rays of the grid through 10 cm, and the side was considered free.
- **Point not lower than 30 cm under the top.** With a small grid at the box, a side was selected, where the first point of the residue on top is the bottom of the open box, 19 cm above the ground. The blade falls at a height of about 100 cm and did not touch anything, 12 swings in a row.

**Fences.** Values are taken through 15 with after each rupture.

| Fence | Barrel: kick → 1 → 2 → 3 | Box: kick → 1 → 2 → 3 | Threshold |
|---|---|---|---|
| Swing for the break | — → 1 → 1 → 1 | — → 1 → 1 → 2 | ≤ 6 |
| Tel | 9 → 18 → 27 → 30 | 13 → 15 → 17 → 23 | growing |
| Share of the largest group | 0,803 → 0,529 → 0,333 → 0,234 | 0,661 → 0,620 → 0,547 → 0,377 | fall |
| The pieces are in it | 34 → 25 → 16 → 13 | 26 → 24 → 22 → 16 | — |
| Failed (pieces/bodies) | 0 / 0 everywhere | 0 / 0 everywhere | 0 |
| Sleeping (tel) | 9/9, 18/18, 27/27, 30/30 | 13/13, 15/15, 17/17, 23/23 | everything |
| Entering the ground by contact Jolt, see | 0,01; 0,17; 0,49; 0,50 | 0,50 everywhere | ≤ 1 |
| They are in each other’s hands, (and they are in different)groups | 0,50; 0,49; 0,50; 0,50 | 0,50; 0,50; 0,50; 0,52 | ≤ 1 |
| Hoops on the ground | 0, 0, 2, 2 from 4 | — | — |
| Hero in the remainder/in a piece from 10 kg, see | 0 / 0 everywhere | 0 / 0 everywhere | ≤ 2 |
| Hero in a light piece (less than 10 kg), cm | 0 everywhere | 0; 0; 2,42; 0,55 | observation |
| Engine breakdown, MS | 0,49; 0,15; 0,16; 0,14 | 0,28; 0,09; 0,08; 0,09 | — |

Explanations to the table:
- **Pieces into each other** only pairs that the engine pushes together are considered, according to the rule of groups, as `fractureGroupFilter`. A metal-only group does not encounter a group where there is a tree.
- **A hero in the wreckage** measured by the controller capsule: radius 8,2 cm (`hero_radius_cm`), height 180 cm. Previous measurements took a radius of 25 cm and overstated the depth (8,25 and 6,44 cm in one of the previous circles).
- **Light piece** (less than 10 kg) according to the rule of movable things does not serve as a support, and the sock enters its top. A thin board on the ground under the toe is not a fault (2026-11-10 solution), so the depth in it is recorded as an observation: 2,42 cm at the box after the second rupture.

**What pieces fall off.** Po Po Po [`clip_groups.py`](clip_groups.py) after each break, the remainder is divided into the largest group and single pieces. No other composite groups appear.

The barrel (first strike - as in the section "Clip with connections"):
1. The `lid-2…4` cover and six rivets or their halves fall off: `stave-01`, `02-top`, `03`, `04`, `05-top`, `20`. All four hoops are in place.
2. Falling off the top hoops `hoop-3`, `hoop-4`, `lid-1` and six rivets or halves: `stave-11-top`, `12`, `13-top`, `14`, `15-top`, `16-top`.
3. Fall back `stave-17-top`, `stave-18`, `stave-19`. The bottom of the barrel remains on the lower hoops `hoop-1`, `hoop-2`: the bottom of `bottom-1…4` and rivets `stave-02`, `05`, `11`, `13`, `15`, `16`, `17`.

Box:
1. Falling the middle bar `batten-a` and the board cover `lid-3`.
2. The lid boards fall off `lid-4`, `lid-5`.
3. The `post-ar` rack and the B side without the bottom board fall off (`plank-side-b-2…5`, both lanes `plank-side-b-2`). Remains the box without the lid and the transmission: end B, bottom board side B and strips of side A, bottom boards of end A, racks `post-bl`, `post-br`, `lid-6`, `batten-b`.

**Passage through the wreckage.** It's done by `destruction2 walk 300`, the pass goes on the same record. The 3 m line runs through the centre of the broken pieces and is held from the largest group to its radius plus 40 cm. From directions with a step 30° is taken that on which more pieces are considered only pieces from 0,5 m (smaller hero passes through), whose shell is closer to 10 cm to the line (Hero capsule - 8 cm). There is no such line through the center, but a line is searched through each such piece; no, and her - the test bench stops with a mistake in preparation. The hero goes with the "forward" keys to and from there, no more than 4 with the aisle. Passage is counted only if at least one piece is moved (`moved_pieces`, `counted`).

| | Barrel | Box | Threshold |
|---|---|---|---|
| Custom line | 1 | 2 | ≥ 1 |
| Passed there/back, see | 310,5 / 302,2 (104 / 101%)  1,07 / 1,30 s | 310,5 / 302,2 (104 / 101%)  1,07 / 1,30 s | ≥ 90% path |
| Legs above the ground, the largest, see | 0,01 / 0,01 | 0,04 / 0,14 | ≤ 20 |
| Legs underground, largest, see | 0,04 / 0,05 | 0,15 / 0,00 | faillessly |
| Shifted the pieces per (pass there/back/all) | 0 / 1 / 1 | 2 / 3 / 3 | ≥ 1 |

The hero passes without stopping or jumping, and pushes the rivets and boards. The previous line of the barrel (the center of the piece in 40 cm from the line) did not touch a single piece: shifted 0.

**Time to break the engine residue** — from 0,08 to 0,16 ms per rupture (0,14–0,16 barrel, box 0,08–0,09); in runs A and B of this circle - up to 0,36 ms. First strike - 0,28–0,49 ms; single emissions up to 1,8–3,7 ms are at the first stroke, it is not the price of the remainder.

**Fireball** (`destruction-on`, `working-13`, Ryzen `quiet`, analysis `destruction_compare.measured`). Small pieces (less than 0,5 m) lie in a separate layer of `C_FragmentSmall`, which is not in the mask of the character controller. Three runs of the branch and one pure `main` (d4bddd984) at the same hour:

| | Branch, 1 | Branch, 2 | Branch, 3 | `main` |
|---|---|---|---|---|
| Physics p95, MS (threshold 2) | 1,89 | 1,95 | 1,91 | 1,83 |
| Physics, medium, MS | 0,71 | 0,73 | 0,72 | 0,72 |
| FPS | 117,2 | 118,6 | 116,5 | 116,6 |
| Longest frame of breakdown, MS | 26,5 | 14,7 | 15,4 | 136,6 |

- On land in all runs sleep 197/197, in water 1 (sleeps to 30 s), underground 0.
-  198 Bodies: The Power of the Spell Still Breaks All Connections.
- Median p95 branch 1,91 ms, 0,07 ms more expensive `main`. Before the layer separation was 1,96 / 2,04 / 1,96 ms vs. 1,83: the controller collected from a wide phase and small pieces.
- Long frame with a breakdown happens and `main` (136,6 ms) – this is not the price of the branch.

**What you see on the clip.**
- **Box** it is gradually falling apart as planned. First fly the bar and boards of the cover, then side with the counter. The back of the box stands to the end, the boards lie in front of it.
- **Barrel** stand-up. The first rupture of the residue removes the lid and six rivets from one side, all four hoops hold. The second removes the upper hoops and six more rivets, the lower hoops hold the rest standing. The third removes three more rivets: the barrel stands "skeleton" on the two lower hoops, the rivets lie next to each other, there are no rays around the bottom.
- **Hero** on the left side of the picture, it is returned before each frame `destruction2 stand`. The tape shows him walking around the rest and hitting the side.

### Breaking residue without push from center

2026-11-10. At the request of the user, when the residue is broken, the fallen single pieces do not receive a push from the center (`outward = 0`); first strike didn't change. The decision of the presenter of the same day: leave. `own-wood-fracture-clip` after all the edits of this circle gives the same: barrel 9 bodies, median displacement 4,40 cm; box 13 bodies, 1,09 cm;  0 failures, everything sleeps.

**With the former ring (`ring=0.5`), the barrel without a push still lay down with rays** (variant A).

**The speed of the pieces in the moment of rupture** (`destruction2_start.motion`, run the same break code to repair the hero's sleep.)Outside, "from" the center of the remnant, tilt, long axis from the vertical:

| The rupture | Piece | Speed, cm/s: total/outside/up | ω, rad/s | 0,5 s: outwards, inclination | 2 s: outwards, inclination |
|---|---|---|---|---|---|
| 2 | `stave-19` | 52,5 / +28,5 / −44,0 | 0,75 | +19 cm, 21° | +50 cm, 87° |
| 2 | `stave-18` | 54,8 / +27,2 / −46,0 | 1,13 | +19 cm, 18° | +55 cm, 88° |
| 2 | `stave-15-top` | 94,0 / −11,8 / −78,9 | 3,00 | +43 cm, 50° | +49 cm, 90° |
| 2 | `stave-14` | 56,6 / −19,1 / −47,5 | 0,75 | +7 cm, 6° | +52 cm, 89° |
| 2 | `stave-13-top` | 79,1 / −37,7 / −66,4 | 1,12 | −20 cm, 19° | −21 cm, 83° |
| 2 | `stave-12` | 48,9 / −26,2 / −41,0 | 1,87 | +0,4 cm, 1° | +50 cm, 79° |
| 3 | `stave-20` | 57,5 / +12,3 / −47,2 | 0,44 | +17 cm, 18° | +51 cm, 86° |
| 3 | `stave-01` | 58,7 / +1,5 / −48,3 | 2,31 | +7 cm, 8° | +52 cm, 90° |

What you can see:
- **The main speed in the moment of rupture is down.** This is 41–79 cm/s: the blow with attenuation (`hit=150`, `falloff=60`) goes in the direction of the blade, and the direct blow falls from above. Outside and inside the pieces go with ±12–41 cm / s, the sign is different.
- **The rivets stand first.**  0,5 with the tilt of most 1–21°.
- **To 2 lie with rivet (79–90°), almost all out.** Their center goes to 50–55 cm - this is half the length of the rivet 110 cm. And the ones that started in are falling out (`stave-14`, `stave-12`).
- **The rays give not a push, but a rollover.** The rivet without hoops and neighbors capsizes itself, through the lower edge outwards. The `hoop-1…4` hoops had already fallen by the ring rule by this time.

**Comparison A (`ring=0.5`) and B (`ring=0.75`).** 2026-11-10, same booth, cameras and punches; B then I asked the variable `JIVAT_FRACTURE_BONDS="ring=0.75"`. Option A is left for comparison.

**User solution (2026-11-10): "B, hoops hold".** Since then, `ring=0.75` has been silenced in the code, and clips of the "Repeat Blow Clip" section are filmed with it.

| A, `ring=0.5` | B, `ring=0.75` |
|---|---|
| ![barrel A](barrel-remnant-a.jpg) | ![ B barrel, silence](barrel-remnant.jpg) |

Kark clips: [`clips/barrel-remnant-a.mp4`](clips/barrel-remnant-a.mp4) (A) and [`clips/barrel-remnant.mp4`](clips/barrel-remnant.mp4) (B, silence;  2026-11-11 removed, the gaps are the same as in the B comparison run).

| Barrel | A | B |
|---|---|---|
| Swing for the break | 1, 1, 1 | 1, 1, 1 |
| Body: hit → 1 → 2 → 3 | 9 → 20 → 31 → 32 | 9 → 18 → 27 → 30 |
| Share of the largest group | 0,803 → 0,504 → 0,232 → 0,209 | 0,803 → 0,529 → 0,333 → 0,234 |
| The slack (half) falls off for the break | 6, 8, 1 | 6, 6, 3 |
| Hoops on the ground | 0, 2, 3, 3 from 4 | 0, 0, 2, 2 from 4 |
| The last hoop falls off | second-break (`hoop-1`, `hoop-2`) |  `hoop-1`, `hoop-2` keep the bottom down |
| Sleeping through 15 s (body) | 9/9, 20/20, 31/31, 32/32 | 9/9, 18/18, 27/27, 30/30 |
| Pieces into each other, see | up to 0,51 | up to 0,53 |
| Passage, % of the way | 101 / 104 | 104 / 103 |

What do you see:
- **A.** First tear removes top hoops and six rivets. The second releases the lower hoops, and eight rivets at once lie beams around the bottom - "chamomile". By the third gap from the barrel remains the bottom with seven rivets.
- **B.** After the first rupture, all four hoops are in place: the barrel stands with a breach, fallen rivets fall from one side. Second gap removes top hoops `hoop-3…4` and six rivets; lower `hoop-1…2` hold the rest up. The third removes three more rivets, the barrel and stands as a "skeleton" on two hoops. The rivets fall in smaller portions, there are no rays around the bottom.
- **Box.** It has no `HOOP` connections, and the B groups are the same as the A on each break (13 → 15 → 17 → 23, the same pieces). His video is [`clips/crate-remnant.mp4`](clips/crate-remnant.mp4) with silence. The number of strokes on the third gap is different (A - 6, B — 1): in A, the blade first touched the lying boards of the end of the end.
- In the B comparison run, the passage through the wreckage of the barrel did not touch a single piece: the line passed in the side. After that, the line is selected by the shells of pieces that the hero pushes (section "Clip of repeated blows").

### Sleeping of pieces at the hero's feet

2026-11-10. **Reason.** In the battle rack (`S_1HRUN`), the root wobbles, and the `MoveAlgo` transmits this shift to the controller as a movement. The rule of "a sleeping wreck pushes only if the character goes into it" took swaying for a step into the piece. The jolt awoke the piece along with the island, and Jolt began the sleep count again. Even earlier repaired: the weight of the standing character is not transferred to the sleeping support.

**Fixing** (`collisionworld_character.cpp`):
- standing character (without moving or only with swaying the rack) sleeping wreckage does not push or wake up;
- the piece that is leaning against it wakes up when the character has walked, moved, or removed, otherwise it would be hanging in the air.

**Contract** (`physics_bonds_contract.cpp`, `testCharacterDebris`): capsule 25 cm, swaying 1,5 cm back and forth once per second.

| Chance | I fell asleep on the frame (without a hero) | Wake up | Capsule in piece, see |
|---|---|---|---|
| Stands on a rivet 15 kg / 3 kg | 470 (470) | 0 | 0 / 5,00 (light foothold) |
| Swings on a 15 kg | 470 (470) | 0 | 0 |
| Entered the 15 board kg on the rib and sways | 470 (470) | 0 | 0 |
| A 15 kg rivet fell on him, wobbling | 470 (470) | 0 | 0,53 |
| He leaned against a rivet 3 kg, swaying | 470 (470) | 0 | 0 |
| Rivet 3 kg under the toe, wobbling | 470 (470) | 0 | 0,30 |

- Without editing, swaying wakes up a fallen rivet (1 awakening).
- The leaning rivet 3 kg sleeps standing, top on 109,8 cm. When the hero moves away, it falls (top 5,0 cm). Without awakening when leaving the rivet 15 kg remained tilted (top 73,7 cm).
- The piece falls asleep on the 470-m frame (about 8 s), and not through 2 -s: the dream Jolt saves the time of one step per frame, and the debris 4 the step of collisions.

On the test bench through 15 c after each rupture sleep all the bodies, in A and in B.
