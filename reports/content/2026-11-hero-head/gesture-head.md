# Head of the speaker under hand gestures

Research and editing 13.11.2026. The reason: on clips of the hero's face ([player's voice](player-voice-face.md), video `player-voice-3`) the head twitches when speaking. Measurement divided two sources: a nod to the percussion syllable (its fate is decided by the user there) and jerks on the recorded voices when hand gestures play `T_DIALOGGESTURE_xx`. Here is the second: it is also when the nod and swaying are turned off and concerns all people, not only the hero.

## How it works now

While the speaker is playing the gesture of the hands, the head is held by a layer of glance, not a clip of the gesture:

- **Head gestured** (`Gaze::Input::steady`, `graphics/mesh/gaze.*`). The clip of the gesture rocks the body along with the head. The look and before took the turn of the head to the side completely, and from the tilt forward and backward - only a slow part. Now, under gesture, he's taking everything the clip gives his head: a turn, a full tilt back and forth, and a sideways tilt. The head looks at the interlocutor (without the interlocutor – right on the body) and moves only from the voice (`TalkGestures`), the body and hands gesture under it. Limits: 50° sideways, 45° back and forth and 45° sideways.
- **When he holds** (`MdlVisual::updateGestures`, field `gestureHead`). From the beginning of the gesture and 0,9 after the end of the gesture - until the bones return to the rack. The gesture starts from the rack, the clip has not yet moved its head, so the retention is switched on immediately completely; if the head is already shifted, the weight goes beyond 0,15 with a smooth curve. He's leaving for 0,25 s. If the gesture is interrupted by another animation (weapon, object, nod from the AI queue), the hold is removed immediately: the head belongs to this animation. Novoc and other animations outside the gesture work as before.
- **Stopping the gesture without jerking** (`AnimBlend::easeOut`, `Pose::stopAnim(name, atEase)`). A gesture that is interrupted because the line has ended (via 0,5 with after the voice, `Tail`) or another (`DialogMenu`) has spoken stops "at will" his bones return to the rack no faster than they would return linear transition from the script model (`blendOut` gestures - 0,4 with the model). The inertial transition curve has a velocity in the middle of 1,875 times higher than that of a linear of the same length, so the transition lasts 0,4 × 1,875 = 0,75 s. The 0,3 limit with (`maxTime`) does not apply to such a transition: it is necessary for the legs, and the gesture does not lead them to the transition. The bones of another switch in the same frame save their time. A cliff for a weapon or object is the old, fast.
- **Disable switch:** `JIVAT_GESTURE_HEAD=0` (in the `gestures head off` booth) - head goes for the clip of the gesture, the gesture is cut off for 0,3 s, as it was. Multiplier and limit of free stop — `aniblend param ease`, `easemax`.
- **Test setup:** [`gesture-head-clip.bench`](../../../scripts/bench/gesture-head-clip.bench) — hero speaks lines of his voice with the gesture that assigned the test bench (`gestures pick 6 3` - following gestures on the list instead of random gestures).  `metrics.csv` – tilt of the head sideways on the clip and on the screen (`g_animroll`, `g_froll`) and the weight of the retention (`g_steady`);  `gaze_jerk` report flag test bench now sees and tilt to the side.
- **Tests:** `gothic-facerig-test` — head on a synthetic body under a gesture with 10 keys once per second, free stop, gestures on the list of the test bench.

**Limitations.** Along with the body, the head itself is transferred (to 56 cm / s in the 09 gesture): in close terms, the camera test benchs behind the head bone, and this is not visible; in a still camera game, you can see the hull swinging. There are no more speed steps in this movement: gesture clips (10 keys per second) go along a curve through the keys — [smooth-sampling](../../engine/2026-11-13-smooth-sampling/README.md). In models without a head-bound posture (face axes are not determined), the slope to the side is not removed.

## What the measurement showed

 `player-voice-clip.bench` booth, `own` segment: hero with a head 3a speaks two lines with a recorded voice  `cam face 38` (38 cm from the head bone), 1280×720, 30 frames/s. Movement of the face on the screen against the wall per frame - optical flux (`tools/track.py` in the image `~/.local/share/gothic-ai/remaster/hero-head/player-voice-3/`).

| what | staff `own.mp4` | offscreen |
|---|---|---|
|  3 gesture plays | 28–29 | 9–10 px |
|  9 gesture plays | 121–122 | 8–9 px |
|  9 gesture is severed, via 0,17 with gesture started 6 | 171–174 | 8–11 px, wall 2,8 px |
|  6 gesture plays | 196–204 | 8–9 px, three-step: 9,0 → 5,7 → 9,3 |
|  6 gesture cut off | 309–313 | 11–24 px |

By comparison, the nod the user rejected gave 5,1 px per frame, without a nod — 1,5 px.

Recalculation for this camera: 539 px focus, eyes in 11 cm above bone head and in 8 cm in front of it, before them 30 cm - 18 px per centimeter. Slope tilt on 1° shifts eyes to 3,4 px, turn or nod to 1° - to 2,5 px.

## Reason

**1. The look takes a turn, but not a tilt to the side.** Sign clips (`HUMANS-T_DIALOGGESTURE_01…10`, 20 layer) lead to 14 bones: two vertebrae, neck, head and hands. The body swings with the head. Head relative to hips in the clips themselves:

| gesture | length, with | sideways, ° | back-and-forth, ° | sideways, ° | speed: sideways/forwards-backs/sideways, °/s | head transfer, cm/s |
|---|---|---|---|---|---|---|
| 01 | 2,4 | −4…+31 | −35…−5 | −24…+3 | 87 / 67 / 62 | 10 |
| 02 | 2,0 | +1…+21 | +2…+7 | −3…+5 | 58 / 10 / 14 | 24 |
| 03 | 2,2 | −19…+7 | −9…+3 | −4…+26 | 56 / 25 / 60 | 21 |
| 04 | 2,2 | −1…+30 | 0…+9 | −2…+23 | 71 / 22 / 94 | 9 |
| 05 | 2,0 | −9…+17 | −9…+1 | −4…0 | 68 / 45 / 13 | 19 |
| 06 | 9,6 | −1…+25 | −4…+8 | −32…+29 | 51 / 30 / 75 | 30 |
| 07 | 6,0 | 0…+20 | −15…+12 | +1…+15 | 76 / 109 / 53 | 28 |
| 08 | 3,2 | −1…+22 | −22…+1 | 0…+20 | 98 / 44 / 67 | 37 |
| 09 | 6,0 | −7…+27 | −18…+3 | 0…+14 | 116 / 66 / 47 | 56 |
| 10 | 2,6 | −1…+20 | −15…+26 | 0…+9 | 95 / 86 / 25 | 36 |

`Gaze::apply` he considers where the clip has turned the face (`animYaw`, `animPitch`), and subtracts it in the same frame: turn to the side - whole, tilt back and forth - only the slow part (0,12 filter with to nod animation remained a nod). There is no delay in the frame: in metrics, `g_head` repeats `g_animyaw` with a reverse sign, and the direction of the face `g_fyaw` per frame changes to the next one 0,1–0,2°. He did not know the scent of the eye, he was as he was.

Number check. The step of tilting sideways on the clip, multiplied by 3,4 px/°, coincides with the screen measurement frame in frame.  6 gesture, 196–206:  8,1 / 7,9 / 7,9 / 5,6 / 5,5 / 5,5 / 8,8 / 8,5 / 8,5 / 5,1 / 4,9 px, measurement 9,0 / 8,6 / 8,4 / 5,7 / 5,7 / 5,6 / 9,3 / 8,9 / 9,4 / 5,1 / 5,2 px. So the rest of the screen is a sideways tilt from the clip.

It turned out a movement that in the clip is not: in the clip the head turns and bends along with the body, and after deducting the turn, it swung to the side at ±30° with a still look.

**2. Three-frame steps.** Gesture clips are recorded with a frequency of 10 keys per second (`FPS:10` in the model script, the source 25 frames / s), between the keys `Pose::updateFrame` leads in a straight line. The speed is constant 0,1 with and changes by jumping on the key: up to 89° / s in one frame. With 30 frames / s this step of three frames.

**3. Breaking the gesture.** Through 0,5 with after the end of the line, `TalkGestures` gives `Act::Stop`, `Pose::stopAnim` removes the layer, the bones return to the rack by an inertial transition `AnimBlend`. Its time is the greatest of the script times (in `blendOut` 0,4 c gestures), but no more than `maxTime` = 0,3 c: the limit is selected on the legs of creatures that stop from the gallop.  6 gesture with 2,0 over 5,0 with head tilted to 30°; cliff on 4,4 with straightened it beyond 0,3 s. The speed in the middle of the curve is 1,875 × 30° / 0,3 with = 187° / s 6°/frame, 21 px (measured to 23,7 px). Hands passed to 100° for the same 0,3 c - 625° / s.

The original led this transition linearly beyond 0,4 s: 75°/s for the head, 250°/s for the hands. Our transition was 2,5 times faster in the middle.

## Reference

- **Original.** Clips - table above: head in gestures goes one piece with the body, to 30° sideways, 35° down and 32° sideways, to 116°/s. From the dialogue camera in 2–3 m, it reads like live gestures. In close-up (38 cm), each degree is 2,5–3,4 px, and the steps on 0,1 with are seen as jerks.
- **Man.** The speaker’s head moves almost continuously: 89,9% frames with non-zero speed versus 12,8% in pauses and in the listener (Hadar et al., 1983, by [Tiede etc., 2019](https://www.frontiersin.org/articles/10.3389/fpsyg.2019.02459)). This movement comes with a voice -- we have `TalkGestures` (). Reflexes keep the head in space from the movements of the body: with visual support below ~1 Hz, the compensation is good, on 1–2 Hz, the head goes along with the body ([Keshner, Peterson](https://pmc.ncbi.nlm.nih.gov/articles/PMC4886158)). Gothic gestures rock the body with a period of 2–10 c, that is, in the strip where a person holds his head. Return of the hand to rest after gesture (retraction) - about 0,4 with in the disassembled example ([gesture-play](https://pmc.ncbi.nlm.nih.gov/articles/PMC6790953/figure/cogs12789-fig-0001)). Published head speeds in conversation quick search did not give.
- **Our threshold.** The user on the clip rejected the nod with 5,1 px per frame and left options with the 1,5–2,2 px. Threshold for gestures: movement of the face against the wall in close-up of the test bench - no more than 3 px per frame (about 1° per frame, 30° / s). Free stop: the hand and body return no faster than the script of the original.

## How Others Decide and Traps

- **A look over the animation** (Look At and Control Rig in Unreal, Multi-Aim in Unity Animation Rigging). The target sets the direction of the bone, the weight of the layer mixes it with animation. Pitfalls:
  - subtract only the turn - the slope remains sideways: our case;
  - a filter with delay instead of exact deduction gives the head on the "rubber band";
  - stratum-weight jump - head click; weight should come in and out smoothly and not before the bones return;
  - all the bending in one joint breaks the neck on the net; spread out. In the skeleton of Gothic, the collarbone hangs around the neck, so you can not turn the neck - the bend remains in the joint of the head, the limits 45°.
- **Inertial transitions** (Bollo, GDC 2018 — built-in `AnimBlend`). One time for all the switches is good for running and bad for returning the hand to rest: the length of the transition is chosen according to what kind of movement it is.
- **Rare keys.** Clips with 10 keys per second in other engines smooth during sampling (cubic interpolation on neighboring keys) or resample when imported. We have a sample curve with 13.11.2026, cm. [smooth-sampling](../../engine/2026-11-13-smooth-sampling/README.md).

## What Engines and Tools Can Do

- `Gaze` works after posture and IK, knows the axis of the face from the anchor posture, knows how to turn the head tree around any axis. Missing: axis up "head," tilt sideways and entrance "plays gesture".
- `AnimBlend` stores the transition time for each bone, but chose one time for all the switching of the frame and cut it `maxTime`. Was not enough: the sign of "stopped free" and a separate time for such bones.
- `MdlVisual::updateGestures` knows what gesture is playing (`gestureSeq`) and why it is stopped (`in.allowed`).
- Stand: the gesture was chosen by chance, the slope to the side in the metrics was not written.
- Clips read outside the game: `scripts/content/anim/gothic_anim.py` - so removed the gesture table.

## Acceptance

1. Numbers are watchmen, not reception.  `gesture-head-clip.bench` booth on Ryzen, "was" (`JIVAT_GESTURE_HEAD=0`) and "became", 3, 6, 8, 9, nod and voice swing switched off. Facial motion against wall per frame (`track.py`): the largest and most p95; threshold — 3 px.
2. The look holds the interlocutor: `g_err` and the `gaze_off` flag report.
3. Clip "Was | Became" - takes the user's eye. Close-up on gestures and general plan for the break of the (gesture hands drop).
4. `gothic-facerig-test` reddens on the previous behavior: without holding the head swings with the clip (step more 2° per frame, slope more 20°), with it - step less 0,35°.

## Verification

 13.11.2026 runs on Ryzen, `gesture-head-clip.bench`,  3a hero head with Mark (`content-tests/hero-head-3a-voice1`), 1280×720, 30 frames / s. "There was" - the same build with `JIVAT_GESTURE_HEAD=0`. Video, key and graph — `~/.local/share/gothic-ai/remaster/hero-head/gesture-head-1/` (`clip.mp4`, `key.txt`, `steps.png`; outside git).

| double | | screen: naib., px per frame | p95, px | higher-level 3 px | wall: naib., px | side-tilt, ° | pitch-over, ° | gaze, ° |
|---|---|---|---|---|---|---|---|---|
| gesture 03 | was | 10,5 | 5,3 | 19 from 215 | 1,1 | −26,2…+3,8 | 2,61 | 2,3 |
| | became | 1,0 | 0,5 | 0 | 1,2 | 0 | 0 | 0,0 |
|  06 gesture, break on 4,4 s | was | 24,3 | 8,6 | 40 from 206 | 0,6 | −17,5…+32,4 | 6,16 | 2,4 |
| | became | 0,5 | 0,4 | 0 | 0,3 | 0 | 0 | 0,0 |
| gesture 08 | was | 10,1 | 4,0 | 18 from 215 | 1,2 | −19,5…0 | 2,35 | 3,6 |
| | became | 1,7 | 0,3 | 0 | 1,2 | 0 | 0 | 0,0 |
|  09 gesture, break on 4,4 s | was | 9,6 | 4,7 | 22 from 206 | 2,4 | −13,3…0 | 1,95 | 6,9 |
| | became | 2,5 | 1,1 | 0 | 2,4 | 0 | 0 | 0,5 |
| Xardas, gesture 06 | was | 11,7 | 5,7 | 67 from 290 | 0,2 | −31,3…+35,0 | 2,81 | 3,7 |
| | became | 1,3 | 0,5 | 0 | 0,1 | 0 | 0 | 2,8 |

- "It was" repeats the original measurement: 9–10 px inside the gestures, 24 px on the cliff of the gesture 6.
- "Became:"no frame above the threshold. The residue in the 09 (2,5 px) is the transfer of the head by the body: the wall in the same frames is shifted to the 2,4 px, that is, the camera moves behind the head bone, rather than the face turning.
- The look holds the interlocutor better than before: the tilt to the side shifted the eyes, and the error reached 6,9°. Xardas 2,8° has the start of a double when he only turns to the hero.
- Gesture break: `bl_time` 0,75 transition time instead of 0,3 (doubles `g6`, `g9`, `wide`).
- The test run became "became" after the merger with the `main` (already PR #1307, speaker's nod off) 1,0 / 0,4 / 1,5 / 2,4 / 1,4 px same doubles, same thing.
- The neck on the strongest tilt of the body (gesture 06, 32°) in close-up and Xardas looks whole: the collar and neck do not diverge.
- `gothic-facerig-test` — 1714 checks, of which new: head under gesture, holding without an interlocutor, holding from the first frame of the gesture, nod of other animation, withdrawal of retention, free stop, gestures on the list.

The clip "was | became" was accepted by the user 13.11.2026.

## Remaining work

- **Speed steps in the body and hands** — done with a separate task: clips with rare keys go along the curve through the keys ([study](../../engine/2026-11-13-smooth-sampling/README.md), `JIVAT_ANIM_SMOOTH=0` returns direct).
- **Inhumans.** Orcs and Draconids have their own gesture clips; the book is general, but it is not written.
