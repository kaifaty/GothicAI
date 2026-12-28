# Smooth selection of clips with rare keys

Research and editing 13.11.2026. The reason is the third reason for jerks when speaking from the ["Head of the speaker under hand gestures"](../../content/2026-11-hero-head/gesture-head.md#remaining-work) note: gesture clips are recorded 10 keys per second and between the keys went in a straight line, the speed of the hands and body changed steps on 0,1 s the help of the scoring of the keys. The mechanism is common to all clips with rare keys, so it is disassembled separately.

## How it works now

- **What it does.** A clip with keys less than 16 per second goes between keys on a cubic curve, not a straight line: the speed of the bone on the key does not change with a jump. The rest of the clips (in the database it is 19 and 25 keys per second - all the beats, walking and running people) go in a straight line, as before, frame in frame.
- **Curve** (`AnimSample::mix`, `Jivat/common/graphics/mesh/animsample.*`). Hermitian cube through two keys around the moment. Touch key – half sum of chords to neighboring keys (Catmull-Rom), but not longer than three lengths of the shorter of them. The rotation is considered as four quaternion numbers and is normalized. Pose in key equals key. Retention (two equal keys in a row) remains a retention. The neighbors are taken through the seam at the loop.
- **Beginning and end of the clip.** The clip, which is not a loop, comes to rest in the last key (touching there is zero): the game holds the last key another interval of keys after the keys have run out, and at the speed of the extreme chord joints stood up in one frame. The clip begins, as before, at the speed of the first chord: the clip begins with a switch from another pose, and the acceleration makes an inertial transition `AnimBlend`.
- **Root and foot** (`Pose::updateFrame`, `Pose::settleRootShift`). The body is still moving on the ground – in a straight line between the root keys (`Animation::Sequence::translateXZ`), the logic of moving is not touched. The legs follow a curve, so the root of the posture shifts from the body to the difference of "root curve minus straight" (up to 3,7 cm, usually less than 0,9): otherwise the supporting foot would slide on this difference. On the keys, the shift is zero. When the root moves to another animation, the remainder of the shift goes beyond 0,15 s the.
- **Transitions** (`AnimBlend::drive`, `prepare`). When switching to a clip with a curve, the inertial transition takes the speed of the new animation with the curve at that moment, rather than from the chords between the keys.
- **What clips.** `AnimData::sparse`: key frequency below 16 per second (`AnimSample::SparseRate`) and frames at least three times. In the database, this is the 433 clip from 3977: 141 in humans (gestures, gun racks, sitting, sleeping, working at objects, guard gestures, dancing, falling and rising), 292 in creatures.
- **Disable switch:** `JIVAT_ANIM_SMOOTH=0`, in the `sample off` booth - all clips go in a straight line, as it was.
- **Checked out:**  `gothic-animsample-contract` (`check-animsample`), `smoothSwitchCases` case in `gothic-facerig-test`, [`anim-smooth-clip.bench`](../../../scripts/bench/anim-smooth-clip.bench) test bench with speakers `an_hand`, `an_head`, `an_chest`, `sm_on`.

**Limitations.**
- Clips with 19 and 25 keys per second are not smoothed out. On 30 frames / s this does not give anything (measurement below);  60 frames/s inside the clip would give about 20% - a separate solution, it will affect the blows.
- Coming to rest at the end of the clip is our solution for what the game shows (holding the last key), not restoring the source the original clips are cut in motion, and in the last interval the curve is further from the source than at the speed of the chord (brush: 0,9 → 1,6 cm at 12,5 key / s).
- The beginning of the clip or the loop from the pose that coincides with the first key (the transition is over, the loop began at its speed) it still gives a speed jump in one frame: it does not smooth out neither the sample nor `AnimBlend` - it smoothes out the difference in poses, and here only the speed differs. In gestures, sitting and examining the sword, the beginning goes through the transition with a difference in the poses of 19–67°, there is no jump.
- The speed of the shown bone `AnimBlend` takes the last two frames, that is, with a delay of half a frame; when the clip is sharply braking, a small push remains on the switch (test: 14° / s at 2800° / s²).
- The body travels in a straight line between the keys of the root. The speed of movement of a creature with rare walking keys (scavenger, cutter, swamp shark - `S_FISTWALKL`, 15 keys / s; man in Water – `S_WALKWL`) – still changing keys: the posture is smoothed, not the path.
- The loop in the place where the last key repeats the first (11 of 35 rare loops of people, for example `S_SIT`, `S_SNEAK`), is seamless one key interval, as before. Now she enters this pause and comes out of it smoothly, but the pause remains.
- There are no source (ASC, 25 frames / s) in the game installation: the curve restores movement on rare keys, rather than returning the original one.
- Between the keys, the position is different by centimeters, and it sees everything that the bones read: the hit zones and the bodies of the living, the rays of vision from the head, the sound. The logic of animations (time, events, body path) is not touched, but the course of the battle depends on the pose: the `ik-moves` test bench, where the hero is attacked by the darker, twice on straights passes the bit into the bit the same way, and on the curve the battle is different.

## Inventory

 `693b937092b1`, 3977 clips (`tools/census.py`).

| keys per second | clip | less than three of them (their) |
|---|---|---|
| 30 | 3 | 3 |
| 25 | 3388 | 836 |
| 19 | 2 | 0 |
| 15 | 161 | 2 |
| 12,5 | 63 | 0 |
| 10 | 175 | 0 |
| 5 | 36 | 0 |
| 1 | 149 | 149 |

Clips with movement (three frames and more) and frequency below 25 keys / s - 435, below 16 — 433. In humans (`HUMANS`) their 143 and 141:

- **10 keys/s (122):** dialogue `T_DIALOGGESTURE_01…10`; weapons with `S_1HRUN`, `S_2HRUN`, `S_BOWRUN`, `S_CBOWRUN`, `S_FISTRUN`, `S_MAGRUN` and Sneaking; seat, sleep, bench, chair; work at objects (boiler, book, fire, grass, anvil); guard-piece `T_HGUARD_*`, `T_LGUARD_*`; randomness `R_SCRATCH*`, `R_LEGSHAKE`;  `T_1HSFREE` Sword Training and Magic `T_PRACTICEMAGIC*`; fall-up `T_STAND_2_WOUNDED`, `T_WOUNDED_2_STAND`; death `T_DEAD`; waterwalk `S_WALKWL`; stop sneak `T_*SNEAKL_2_*SNEAK`; turn-off `T_1HRUNTURNL/R`.
- **15 keys/s (12):**  `T_DANCE_01…09` dancing, prayer, spell sacrifice.
- **5 keys/s (6):** `S_DIVE`, `S_SWIM`, `S_FALLEN`, `S_FALLENB`, `S_HGUARD`, `S_LGUARD`.
- **12,5 (1) and 19 (2):** `S_BRUSH_S1`; `S_FEAR_VICTIM2` and then the last two are straight forward.

**What's not rare:** no hits (all 110 clips `*ATTACK*` — 25 keys / s), walking and running people (`S_WALKL`, `S_RUNL` and other loops of the stroke — 25). The creatures are rare - food, sleep, warning, scratching, death, swimming and walking three models (`S_FISTWALKL` in scavenger, biter, swamp shark).

## Reference

- **Man.** The hand in free motion comes with a smooth bell-shaped speed profile, without jumps (minimum jerk model, Flash and sprinting Hogan, 1985). The speed that 0,1 is constant and changes in a single frame is not found in live motion; the eye reads it like a jitter with a key frequency — the same as animation "on threes".
- **Source.** Clips taken from 25 animation frames / s and saved less often (`FPS:10` in the model script) for the sake of 2001 memory of the year. This is the case when "it is done because of iron".
- **Number of steps** (`tools/sparse.py`: video out of the game with 30 frames / s; measure - change of step of the joint between two frames, see, it is `an_pop` test bench). On the straight lines of gestures 3, 6, 8, 9 greatest change in brush pitch is 3,6 / 1,6 / 4,0 / 4,2 cm head (it carries the body) - 0,5–1,1 cm, chest - 0,12–0,24 cm, and 84–91% of all changes falls on the frames at the key. On the curve inside the clip - 1,6 / 1,0 / 2,2 / 2,3 cm for the brush, half the size for the head and chest, and the change is distributed across all frames. All of them 141 rare clips of people the median of the greatest change in the step of the brush falls with 4,68 up to 3,17 see p95 c 2,02 up to 1,68.
- **Acceptance threshold: "ladder".** The frames of the test bench go through 33, 33 and 34 ms, so three frames are exactly one interval of the clip with 10 keys / s, and the keys all loss of the clip fall on the same frame of three. Ladder - how many times the step of the joint changes more in the frames at the key than in the other two. On the straight it is 6–17 (first run of the test bench), at the movement without steps - about 1. Threshold on curve: no more than 2,5 for the hand, head and chest on the 3, 6, 8, 9 gestures, and the largest step change does not grow against the straight lines. The ratio of the highest values is not suitable for the threshold: the highest is at the beginning and end of the clip, not on the keys. Numbers are watchman; the view takes the user's eye on the clip "was | became".

## What a curve: experience with thinning

There are no sources, but the database has a 182 clip of people with 25 keys / c. `tools/decimate.py` leaves every second or third key (12,5 and 8,3 key/s – around our 10), recovers missed frames in each way and compares with the real ones. Calm clips (gestures, work at objects, transitions between racks - 149 pieces), error of position in the space of the model, see:

| method | hand, 12,5/s: cf. / p99 | hand, 8,3/s | head, 8,3/s | foot, 8,3/s | hand on hold shifted, 8,3/s: p99 |
|---|---|---|---|---|---|
| straight (as it was) | 1,40 / 5,78 | 2,39 / 10,02 | 0,93 | 1,21 | 1,17 |
| Catmull-Rom | 0,98 / 4,30 | 1,83 / 8,00 | 0,63 | 1,04 | 1,91 |
| Catmull-Rom limiter | 1,00 / 4,40 | 1,85 / 8,07 | 0,65 | 1,05 | 1,88 |
| monotonous | 1,06 / 4,51 | 1,95 / 8,24 | 0,69 | 1,14 | 1,68 |
| squad | 0,97 / 4,28 | 1,89 / 8,01 | 0,63 | 1,04 | 2,00 |

- Any cubic returns the motion to 25–30% more accurately than the straight line; walking and impacting – too (brush on 6,1 → 5,2 cm at 12,5 / s).
- The difference between the cubics is within the 5%. Squad more expensive (three spherical interpolations and logarithms per bone) and gave speed emissions on rare keys (change of step 63 and 116 cm against 28 and 45 in the rest) - fell off.
- The monotonous for each quaternion number (as "Auto Clamped"in Blender) was not more accurate: the extreme of a single quaternion number is not the extreme of rotation.
- Selected Catmull-Rom with a tangent length limiter: the accuracy is the same, and the traps below it closes.

In this comparison, the ends of the clip went at the speed of the extreme chord, so that the methods differ only by what they do between the keys.

## Pitfalls

- **Ejection for key at a sharp stop.** Catmull-Rom the keys "0, 1, 1" are used to pass the key to the 7,4% of the last step. On rare clips of people found 89 brush stops (entry from 3 cm for the key, output less than 15% from the entrance, `tools/traps.py stops`): ordinary Catmull-Rom leads the brush by the key to 2,77 cm (p95 1,64), with limiter - up to 1,69 cm (p95 0,73, median 0). The limiter is the Fritsch and Carlson boundary for monotone cubic (touching no more than three chord inclinations), taken along the length of the entire vector, and not for each number.
- **Beginning and end of the clip.** The first run of the test bench showed: on the curve, the greatest change in the step of the hand remained where the clip ends, the gesture came to the last key at full speed and stood behind the frame (88 → 1 cm / s), as well as on straight lines. The original clips are cropped in motion: 104 clips with 25 keys / s step in the last frame - 0,95 from the average on the last interval, in the first — 0,98 (`tools/ends.py`). But the game holds the last key another interval, so the movement there breaks. Rules for a key that is not at the end: the extreme chord continues; peace; half-speed. In 102 rare clips shown as in a game without transition, the greatest change in the brush pitch against the straight lines at the ends of the clip: chord - 0,97, rest - 0,67, half — 0,76. The second run tested the calm on both sides: the end became softer (gesture 03: 3,09 → 2,23 cm), and the beginning – sharper (2,28 → 3,56 cm). Reason: the clip in the game begins with a switch from another pose (gesture - 19,6°, inspection of the sword - 67°, sitting - 28°), and the acceleration makes an inertial transition that knows the speed of the clip; then he started to make his own speed. The beginning - at the speed of the first chord, the end - at rest.
- **Holdings and hand contact.** Two equal keys in a row give zero tangents on both sides: the posture is exactly. The hand, which the source holds motionless in space while the body moves ( `T_HANG_2_STAND` pull-up), in any sample in the joints goes by centimeters (straight - up to 8,1 cm, curve - up to 6,3): this property of rare keys, not a curve.
- **Feet.** The body travels in a straight line between the keys of the root, the posture subtracts the root. If the legs are put on a curve, and the body is left on a straight line, the supporting foot slides on the difference of the curve and the straight root: on 382 rare clips with the root - the median 0,14 cm, p90 0,89, the largest 3,67 (troll death). Therefore, the root of the posture shifts to this difference (see "How it works now"): legs and root on one curve, logic on a straight line. At the loop that carries the body, the keys of the root after the seam are taken with a shift in the path of the cycle, otherwise the root curve would break at the seam.
- **Shock shot.** All the beats – 25 keys / s, go in a straight line: the choice of two keys and the share between them are the same as in the previous code (the contract checks by brute force of frequencies, lengths, loops and reverse stroke). The curve passes through the keys, and the punch marks are on the keys, so the rare clip pose in the frame of the label is the same.
- **Loops and seams.** Neighbors are taken in circles through the seam; the speed on the seam does not (jump contract). Repeating the first key at the end of the loop in place - the previous pause, "see Limitations".
- **Quaternion sign.** `q` and `−q`, one turn; before the curve, each key is given to the neighbor's sign (in the `w ≥ 0` database, in their clips - as recorded).
- **Transition between animations.** Inertial transition subtracts the speed of new animation. If you take it from the chord, and show the curve, the bone on the switching twitches (test: 70° / s vs less 15).

## How other projects solve this

- **Resampling on import.** Unreal counts FBX curves into uniform keys (by default 30 per second) and leads linearly or by a step between them - the property of `Interpolation` at Animation Sequence ([documentation](https://dev.epicgames.com/documentation/unreal-engine/animation-sequence-editor-in-unreal-engine)). Unity importation can do the same (`ModelImporter.resampleCurves`). It would cost us to reimport the base and grow the clips in 2,5–3 times, and the switch on the fly would not give.
- **Cubic in sample.** glTF:  `CUBICSPLINE` mode - Hermitian curve with tangents in keys, quaternion after it is normalized ([textbook Khronos](https://github.khronos.org/glTF-Tutorials/gltfTutorial/gltfTutorial_007_Animations.html)). Godot: the track has cubic interpolation on adjacent keys; documentation notes that it is more expensive than linear and that imported complex 3D animations are usually left linear ([Animation](https://godot.readthedocs.io/en/4.2/classes/class_animation.html)) – that is, dense keys of the curve do not require a linear key. It matched our measurement.
- **Limitation of tangential.** Blender advises for the keys handle "Auto Clamped": they do not allow the curve to go beyond the values of the keys, and the usual automatic throw and fluctuate ([F-Curve Properties](https://docs.blender.org/manual/en/4.2/editors/graph_editor/fcurves/properties.html)). Mathematics: A monotonous cubic interpolation of Fritsch and Carlson (1980).
- **Squad** (Shoemake, 1987) — spherical-cubic corner-way; we have not won on our data.
- **Original.** ZenGin lantern linearly; rare keys were memory savings.

## What Engines and Tools Can Do

- The keys of the clip were read in one place - `Pose::updateFrame`: two keys and `mix` (direct for position, slerp for rotation). The rest of the code (events, impact marks, root path) works from time and frame numbers and the sample pose does not touch.
- Body path - `Animation::Sequence::translateXZ`: straight between the root keys, with shift to the loop path. Pose subtracts the root `Pose::mkBaseTranslation`.
- `AnimBlend` received two keys and frequency, the speed of the new animation counted by chord.
- The test bench wrote the largest second difference across all joints (`an_pop`), but not across the hand, head and chest separately; no sample switch was available.
- Clips are read off-the-scenes: `scripts/content/anim/gothic_anim.py`. It is based on research tools in [`tools/`](tools/): `census.py` (census), `sampling.py` (sampling methods), `decimate.py` (experience with thinning), `ends.py` (ends of the clip) `sparse.py` (rare clips at 30 frames / s), `traps.py` (stops, stops), `steps.py` (measurement and roller on the run of the test bench), `compare.py` (two runs of the test bench next to the other side).

## What clips to include

Clips of people outside the game at 30 frames / s, the change in step between frames on the curve against the straight line, the median on the clips is the largest / p95 (`tools/sparse.py <база> HUMANS . 30 26`):

| keys/s | clip | brush | breast-bone |
|---|---|---|---|
| 5 | 4 | 0,39 / 0,86 | 0,58 / 1,20 |
| 10 | 116 | 0,68 / 0,74 | 0,64 / 0,70 |
| 12,5 | 1 | 0,67 / 0,77 | 0,56 / 0,80 |
| 15 | 12 | 0,84 / 0,85 | 0,77 / 0,78 |
| 19 | 2 | 1,12 / 1,07 | 1,04 / 1,13 |
| 25 | 493 | 1,01 / 1,06 | 1,00 / 1,05 |

The rarer the keys, the greater the gain. With 19 and 25 keys/s on 30 frames/s, almost every frame crosses the key, and the curve changes nothing. With 5 keys/s (four clips, almost fixed poses), the greatest change falls, and p95 in the chest increases: the movement that was compressed into one frame at the key is distributed throughout the interval. On 60 frames / s rare clips win more (10 keys / s — 0,52 / 0,60, 15 — 0,51 / 0,63). So the boundary is 16 keys/s: in the database they fall under it 5, 10, 12,5 and 15. People’s kicks and walks (25) remain the same frame in the frame without a separate check of each clip.

Price: 50 ns bone vs 20 ns straight (M1) - about 1 μs per person per frame, and only while playing a rare clip.

## Acceptance

1.  `gothic-animsample-contract` contract blushes on the previous sample (speed jump on the 45,7° / s key) and on the usual Catmull-Rom (retention is not held).
2.  `anim-smooth-clip.bench` test bench on Ryzen: each take twice in the same run, on straights and on the curve. According to the gestures 3, 6, 8, 9 - the ladder of the hand, head and chest is no larger than 2,5, the largest step change does not grow (`tools/steps.py`). In the clips of the whole body - the slide of the supporting foot is no worse.
3. Stands `anim`, `ik-ab`, `ik-moves` with and without `JIVAT_ANIM_SMOOTH=0`: report flags and stop contact is no worse (`tools/compare.py`).
4. Clip "Was | Became" shared plan - takes the user's eye.

## Verification

Runs 13.11.2026. Video "Was | Became", Key and Graph — `~/.local/share/gothic-ai/remaster/hero-head/anim-smooth-1/` (`clip.mp4`, `key.txt`, `steps.png`; outside git).

**Tests.** `gothic-animsample-contract`  `gothic-facerig-test` (1734) tests are performed on Ryzen (GCC) and on Mac (Apple clang); the game is going on in both machines. In the previous sample, the contract blushes to "speed on the key should not jump: 45,7° / s", on the usual Catmull-Rom – to "holding should remain a retention". Seven close-quarters and `gothic-stopfoot-contract` contracts go through; they don't depend on the sample.

**Gestures.** Stand `anim-smooth-clip.bench` on Ryzen, 1280×720, 30 frames / s, the head of the hero 3a (`content-tests/hero-head-3a-voice1`); both variants in one run, in each take the gesture is played the same number of times. Change in joint pitch between frames, cm (highest / p95), and staircase (hand/head/breast):

| gesture | hand: straight → curve | head | breast-bone | ladder | curved |
|---|---|---|---|---|---|
| 03 | 3,44 / 2,41 → 3,54 / 1,80 | 0,53 / 0,19 → 0,26 / 0,18 | 0,12 / 0,05 → 0,06 / 0,04 | 8,2 / 17,0 / 16,4 | 1,4 / 1,4 / 1,4 |
| 08 | 3,98 / 0,57 → 2,12 / 1,00 | 0,91 / 0,09 → 0,52 / 0,16 | 0,17 / 0,02 → 0,10 / 0,03 | 7,6 / 14,1 / 13,4 | 1,4 / 1,5 / 1,6 |
| 09 | 3,94 / 1,03 → 2,27 / 0,73 | 1,10 / 0,29 → 0,71 / 0,29 | 0,14 / 0,03 → 0,09 / 0,03 | 12,5 / 11,3 / 8,3 | 1,4 / 1,4 / 1,5 |
| 06 | 1,56 / 0,53 → 1,03 / 0,42 | 0,15 / 0,08 → 0,14 / 0,07 | 0,06 / 0,02 → 0,05 / 0,03 | 8,3 / 6,1 / 7,0 | 1,4 / 1,6 / 1,9 |

- Threshold sustained: ladder on the 1,4–1,9 curve at the threshold 2,5 (on the straight 6–17), the largest step change did not increase (03 — 3,44 and 3,54: this is a frame where the second gesture starts while the first gesture is still back in the stand, that is, the transition work, not the sampling).
- In `steps.png`, straight lines are a comb with a tooth on every third frame, the curve is a solid line.
- p95  08 gesture on the curve above (0,57 → 1,00): the movement that was compressed into frames at the key on the straight lines is distributed over the adjacent ones.
- End of clip: gesture 03 stood in the last key with a change in step 3,09 cm, on the curve — 2,23.

**Whole body clips**, same run: sword rack `S_1HRUN` (loop, 10 keys / s), inspection of the sword `T_1HSINSPECT`, sat down and stood up `T_STAND_2_SIT`, dance `T_DANCE_01` (15 keys/s, root passes meter).

| double | hand: straight → curve | ladder crooked | slip of the supporting foot per frame, see (average / p95 / naib): straight | curve |
|---|---|---|---|---|
| sword-stack | 0,21 / 0,17 → 0,18 / 0,14 | 24,3 / 28,1 / 32,5 → 1,8 / 1,0 / 1,4 | 0,13 / 0,27 / 0,36 | 0,13 / 0,27 / 0,38 |
| sword-shoot | 11,80 / 2,38 → 11,80 / 1,73 | 5,9 / 28,2 / 32,6 → 1,8 / 1,0 / 1,4 | 0,20 / 0,43 / 0,51 | 0,20 / 0,43 / 0,51 |
| sat down | 4,91 / 3,03 → 2,88 / 2,15 | 1,8 / 1,9 / 2,1 → 1,2 / 1,1 / 1,1 | 0,38 / 1,62 / 6,34 | 0,38 / 1,58 / 6,42 |
| dance | 22,77 / 5,62 → 18,59 / 5,63 | — | 1,17 / 3,86 / 8,72 | 1,18 / 3,79 / 9,29 |

- The feet did not go: the slide is the same within tenths of a millimeter, including in dance, where the root goes along a curve, and the body in a straight line.
- The biggest change in the step of the hand in the examination of the sword (11,8 cm) - the beginning of the clip: the transition from the stand with a difference in the poses 67° for 0,19 s the first step. This is `AnimBlend`, it doesn't depend on the sample.
- In dance (15 keys / s), the ladder for every third frame is not considered; the largest change in hand pitch fell from 22,8 to 18,6 cm.

**Control test benchs**, `JIVAT_ANIM_SMOOTH=0` default-build (`tools/compare.py`). Stands repeat bit to bit: two runs on straight lines give the same reports.

| test bench | doubles | final |
|---|---|---|
| `anim` (start and stop, walking and running, turns, steps sideways, jumps, sneaking, fists: punches, combos, block) | 7 | flags and numbers matched (`anim_pop` 9 and 9, stop contact and step change the same) |
| `ik-ab` | 2 | match (`pelvis` 7, `pop` 7, `toe_sink` 3) |
| `ik-moves` without creatures (`clear 8000` at the beginning of each slope) | 30 | match (`knee` 6, `pelvis` 8, `toe_sink` 5) |
| `ik-moves` how | 30 | on the slopes of 2, 4 and 5, the hero is beaten by the dark-colored, and the battle on the curve is different (see "Limits"): the stop flags are not worse – `knee` 5 and the sliding of the sliding line 5, `pelvis` 9 → 8, `pop` 2 → 1, `toe_sink` 2 → 1; `anim_pop` 2 → 4 — it's a tripping from a punch |

**Found in passing.**
- `gothic-facerig-test` after PR #1321 I didn't GCC (`memcpy` in `asset::Mat4`, `-Werror=class-memaccess`); corrected here by the type-device.
- The loop on the spot, whose root is swinging (arm racks), carries the feet of the standing on the ground the stronger the longer it plays: the path of the body is fixed on the `numFrames − 1` interval (`translateXZ`), the posture is on `numFrames` (`loopFrames`), and they diverge in phase. In `S_1HRUN`, the foot path per 5 s - 20 cm in the third second after the start of the loop and 37 cm in the ninth; it does not depend on the sample (simulation outside the game gives the same numbers for the straight and curve). Not corrected: separate task.

**Type.** Clip "was | became" sent to the user, the verdict in appearance there is no.  13.11.2026 user decision: pour as is and do not further refine - clips of the original are temporary, movements will be filmed again through Kimodo on a new skeleton.  1–3 Acceptance Points Completed, 4 Unanswered.
