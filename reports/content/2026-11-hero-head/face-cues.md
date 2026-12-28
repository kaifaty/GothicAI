# Facial gestures and leakage of feeling

2026-11-09. User question: is it possible, in addition to the mouth and emotions, to give the face facial techniques, which read non-verbal information. For example, an eyebrow raised from distrust, a grin, squeezed lips, a look to the side and a breakthrough of real feeling when the character lies.

It's a continuation [emotion-test Audio2Face](audio2face.md#emotions-at-the-entrance-2026-11-09). The emotion mark gives a face that speaks in feeling: eyebrows, eyelids, squints, cheeks, corners of the mouth. But the network itself doesn't make gestures that communicate anything other than speech. This is a new layer, so first study.

## Goal

The character in the conversation shows the face what he did not say in words:
- attitude to what has been said: doubt, ridicule, contempt, restraint;
- listener;
- when lying is a rare short break of a real feeling that the attentive player can notice.

Gestures lie over the face in sound and emotion and do not break the lips of speech.

## Like it is

**Three Types of Face Signals in Conversation** (Chovil 1991, analysis recorded):
- **syntactic** — stress, question, exclamation. This is the most frequent type, and it has the most eyebrow movements: raise or lower at the word;
- **commentator** — I say, I don’t know, "I’m" (not sure,)I’m "just"kidding. ";
- **listener** — response while another speaks: flash of eyebrows, half-smile, understanding, doubt.

**Gestures and their time:**
- **Eyebrow flash** — greeting. Eyebrows rise beyond 100 ms, and at the same rate in all cultures. The whole outbreak lasts about 1/5 s (Grammer, etc. 1987, paraphrasingly; source is not open).
- **Eyebrows and tone.** Eyebrows rise with tone of voice in 71 % of cases, and 38 % of eyebrow movements are silent (Cavé 1996, [eyes.md](eyes.md)).
- **A real smile** — smile of the mouth along with the squint of the lower eyelids and raised (cheeks Duchenne marker). A polite or pretended smile has no squint. The present lasts from 0,5 to 4 s, played is shorter and longer (Ekman, Friesen 1982, according to the review).
- **Micro-expression** — short-lived. Measurement of Yan et al. 2013, this is up to 500 ms in full and up to 260 ms on the rise.

**Leakage when lying is actually weak and rare:**
- Porter, ten Brinke 2008: people showed real, playful, depressed or disguised feelings, all 697 expressions.
  - Microexpressions were in 22 % of people, but only in 2 % of expressions, and always half of the face - upper or lower, never once whole.
  - In disguised feelings, the face is more contradictory, and a person blinks more often.
  - Negative feeling is harder to fake than joy. No one could fake it perfectly.
- Summary of 116 studies (DePaulo, etc. 2003): lie signals are on average very weak, the average effect is very low d ≈ 0,1. The most noticeable are tension and voice: d ≈ 0,27, and the tone is higher.
- **A look away from lies does not betray**, although it is considered the main feature throughout the world.

Hence the conclusion for the game: the real signs of lying are almost invisible, and the sign that everyone believes in is false. Therefore, a leak in the game is a conditional, but honestly rare sign. He doesn’t have to be a distant eye and he doesn’t have to decide the scene for the player.

## How other projects handle this

- **Embedded Agents, BML and SmartBody** (USC ICT). Speech and facial gestures – different behaviors in one block. Face is given by units FACS: `<face type="FACS" au="1" amount="0.5"/>`. Each gesture has a time point `start`, `ready`, `stroke`, `relax`, `end`, and they are tied to the words of speech. Face gestures separated from lip movement. Greta (Pelachaud) goes a step higher: from the intention ("underline", "doubt") chooses signals.
  - This is our schema: LLM puts intent and word, the engine plays gesture on forms.
- **Speech Graphics SGX** by sound switches modes of behavior (positive, negative, effort, laughter), and they can be set by marking. Modifiers control the strength and speed of movements and the frequency of blinking, there are turns of the head and eye jumps. That's what the company says.
- **NVIDIA ACE**: Audio2Emotion he can guess the emotion and put it in Audio2Face. There are no gestures beyond emotion.
- **Microexpressions in Virtual Faces** (Queiroz, Musse, Badler 2014; repeated in 2021 and 2023). Viewers recognize both the main expression and the short inserted second, and the face seems emotionally deeper. So you can see the leak on the animated face.
- **L.A. Noire** (2011) — interrogation on persons removed from actors (MotionScan).
  - Pitfalls:
    - the early witnesses give out lies so exaggerated that they almost declare them, and the later ones are unreadable;
    - there is only one correct answer to every question;
    - players reduced reading face to the "rule of freeze - true, running eyes - doubt".
  - Lesson: Face is a clue, not a lock. The strength of the sign must be even, and a mistake in reading must not interrupt the scene.

## Current implementation

**Engine** (the path from `Jivat/common/graphics/`, except `ai_bridge/`):
- **`FaceRig`** (`mesh/facerig.*`).
  - Expression - ready-made animation from the profile `face`: frames with shape weights by their names, their `frame_ms`, frames loop (`facerig.cpp:376-379`).
  - Running — `startAnim(name, intensity, timeUntil)`. New animation on the layer extinguishes the former on the same layer (`facerig.cpp:266-273`), there are no priorities between the layers.
  - All layers are folded, each shape is cut to 0–1 (`facerig.cpp:381-390`). Entry and exit - linear.
  - Speech ( `VISEME` layer) mutes the mouth of the remaining layers to 0,7 (`facerig.cpp:355-361`), the top of the face does not touch.
  - **No**: take a short gesture from the curve on the move and add it without quenching the layer.
- **`TalkGestures`** (`mesh/talkgestures.*`). Hand gestures begin on the syllable. Nod down - on the percussion syllable, that is, louder than 1,1 average, no more times in 350 ms. Head shaking - every 1,3 s ±40 %. While listening, a nod to the recognized piece of the player's speech, with a probability of 0,45 and a pause of 1,5 s. "Thinks" - tilt the head and eyes to the side and up.
  - All this goes in volume and syllables (`mesh/lipsync.h:15-37`): volume every 10 ms, **word-word no**.
- **Mood** (`ai_bridge/aibridge.cpp:52-63`). One for a line: `neutral`, `friendly`, `angry`, `hostile`, `afraid` → `S_*`, `pain` → `T_HURT`. It is a line and 2 s
  - The face of the listener does not change: `listenTo()` gives only swaying and nods.
- **morgania** — casual, more often in speech, in pauses and when changing eyes. Fear increases, anger less often (`mdlvisual.cpp:2586-2601`).
- **Looking** turns only the head and body, the eye does not move (`mesh/gaze.h:11-13`). You cannot ask "for a look to the side" from the outside, except for "thinking".
- **There is no word time in the engine anywhere.**

**Server** (path `server/src/gothic_ai/`):
- **Line - text flow** with individual instrument calls, without object "remark with gestures" (`llm/base.py:45`).
- **The model puts labels directly in the text**: `[angry] Опять ты? [neutral] Ладно, говори, раз пришёл.` (characterization, `persona.py:72-75`).
  - Marks cuts `MoodTags` (`dialogue_text.py:319-330`). Changing the mood in the middle of the answer cuts it into lines.
  - Another short text in square brackets is considered a remark: it is not pronounced and it disappears.
  - So, the place of the label in the text already serves as an anchor - the word number is not needed.
- **Play** it's `say{npc, line, text, audio?, mood?, …}` (v60, `protocol.py:1585`). Engine puts `mood` on face with force 1 (`aibridge.cpp:1844`). There are no gesture fields, emotion strength, and word time.
- **Lies.** There is no separate flag for "this line is a lie," but the deception is known before it is generated in several systems:
  - the witness has what he saw and what he reveals, plus a legend and a guarantee (`witnesses.py:157`, `:648`);
  - character withholds a secret (`bounty.py:153`);
  - dishonest intention in the transaction is resolved with consent and filed in the following moves (`deals.py:1364`, `:734`);
  - the hero lies: truth and faith are kept separate, `catch_lie{said, seen}` catches it after it is said (`quests.py:239`, `sightings.py:647`).
- **Listener.** The game gets `transcript{text, final, to?}` without a mood. Pieces of player speech evoke only `heardWords()`: nod without face (`aibridge.cpp:1563`).

## Approach

As in BML: LLM selects intent and word, the engine plays a gesture from the dictionary over speech.

**1. dictionary of gestures.** About a dozen gestures, each - a recipe for ARKit scales by units of FACS, side and envelope (lift, hold, fall):

| Gesture | Units FACS | Forms ARKit | Time |
|---|---|---|---|
| flash of eyebrows (recognized, hello, yes, come "on, come on?") | AU1+2 | `browInnerUp`, `browOuterUp*` |  0,1 rise with total ~0,2 s |
| doubt (one eyebrow) | AU2 one side, AU4 of the other | `browOuterUp` on the one hand, `browDown` on the other | 0,5–1,5 s |
| grin, contempt | AU12+14 sideways | `mouthSmile`, `mouthDimple` sideways | 0,5–1,5 s |
| lip-squeezed (contained) | AU24 | `mouthPress*`, `mouthRollLower` | 0,3–1 s |
| squeamishness | AU9 | `noseSneer*` | 0,3–0,8 s |
| squint | AU7 | `eyeSquint*` smileless | 0,5–2 s |
| frowns, thinks | AU4 | `browDown*` | 0,5–2 s |
| sloppy chin (stubbornness) | AU17 | `mouthShrugLower` | 0,3–1 s |
| squirm | AU6+7+9 | `cheekSquint*`, `eyeSquint*`, `noseSneer*` | 0,2–0,5 s |
| looking away, rolling his eyes | eye-pop | apple turns (step 5) | 0,3–1 s |

Time numbers are limiters for the first sample, not measurement. Accepting the video.

**2. LLM gesture tagged**, as already puts the mood: `[neutral] Ну да, [doubt] конечно, ты его не видел.` Gesture anchored on the word after the tag.
-  `MoodTags` recognizes the names of gestures, and someone else’s text in parentheses, as now, disappears.
- In the line no more than one or two gestures: so in the rules of the character, and the server cuts off the extra.
- The power of the gesture is by default from the dictionary, without a number in the label: the models are simpler, and the even force of gestures is a lesson L.A. Noire.
- The listener gestures to the line of the player chooses the same move of the model that prepares the answer. He's playing right away, until he gets a response.

**3. Time for words.** The anchor is placed on the word, which means that you need the time of each word in the sound of the line. It is not currently in the engine or server. Inworld TTS it can give away word tags along with sound, and [step 6 plan](engine-plan.md) is already going to ask for them for the sake of viseme. Gestures take from the same track only the beginning of words. For voice acting of the original and the player's voice, the word tag gives alignment in the text: this is solved together with the Audio2Face track for them.

**4. Layer in `FaceRig`.** A gesture is a short curve of scales added to the sum without quenching others. The gestures of the mouth (smirk, squeezed lips) are put on pauses and ends of phrases: in the middle of speech they argue with the lips. The gestures of the top of the face can be put anywhere. Amount cut to 1, lips checked [`lip_gap.py`](shapes/lip_gap.py).

**5. Leaked by lying.** Lies have two feelings: the one shown (Audio2Face) and the present.
- **Who knows that's a lie.** The code knows what the character is covering up for (witness legend, secret, dishonest deal), but doesn't know which offer is lying. That's the model. Therefore, before a false sentence, she puts the label of real feeling: `[friendly] [felt:afraid] Я весь вечер был дома.`
- **The code decides if it breaks through.** The probability depends on how much a character can lie and what he loses. How to deal with a lie that the model invented herself, without the system of deception behind it, is an open question (below).

The real feeling breaks out as in measurements:
- short: 0,25–0,5 s, rise to 0,26 s;
- the half of the face is only the top or the bottom;
- rarely: not every lie, with the probability of the above;
- blinks more often while lying;
- if you are happy, you will have a smile without a squint: a `cheekiness` tag or a weak `joy`, and `eyeSquint*` is cut off.

We do not use a blind eye as a sign of lies; in fact, it does not betray lies.

**Procedure.**
1. **Test without engine** (gestures)and leaks are added to the Audio2Face weight of the same lines, a video in Blender as in previous samples. Check if each gesture is read and if the leak is visible. It does Claude.
2. Server: gesture field in LLM response, dictionary check, word time, message protocol with reservation number. **Done 2026-11-10:** sign tags and `[felt:…]`, solution to code leakage, `say.cues` / `say.leak` (v61, PR #1123);  Inworld word-time asynchronous, `say_audio.words` (v62, PR #1124).
3. Engine: gesture layer in `FaceRig` and anchor by word time. **Done 2026-11-10:**  `cues` section of the (profile nine gestures of the sample; `glance`  `roll` – 5 point), gesture layer, `words` v62 time or symbols, mouth gestures – in pauses of voice; and the head of the NPC  `characters.json`; staff — `scripts/bench/face-cues.bench`. How it works — [characterization](../../../docs/own-content-characters.md).
4. Lie leak: the server decides when and what breaks out, the engine only plays. **Done 2026-11-10:**  `leaks` section of profile - [`cues/leak_table.py`](cues/leak_table.py) weights, `say.leak` break through 0,1 from word to word, two liar blinks, `friendly` has a smile without squint; manual launch of `faceleak` / `ai leak`, frames — `scripts/bench/face-leaks.bench`. How it works — [characterization](../../../docs/own-content-characters.md).
5.  `glance` and `roll` eye gestures after step eyes 5 [plan](engine-plan.md). **Done 2026-11-11:**  `eyes` zone of `cues`, plays `Eyes` ([below](#eye-gestures-2026-11-11)).

## Acceptance

Takes the user by eye, by rollers with sound.
- **Dictionary.** Video: Each gesture on one neutral line. The gesture is accepted if it is visible and clear what it means, without a signature.
- **Leak.** Blind video: ten lines of one character, part - a lie with a leak. The user notes where the lie is, and only then watches the answer. The goal "is seen if you look, but not screaming.". Restrictions:
  - guessed well over half;
  - no lie is obvious at first sight, without thinking.
- **Lips.** Mouth gestures do not turn the lower lip behind the upper lip more often than without them ([`lip_gap.py`](shapes/lip_gap.py)).
- **In game** — the same close-up clip as in the 10 plan step, with gestures and one lie.

## Test without engine (2026-11-09)

Step 1 of order. I did the Claude artist by brief, the sheets and rollers checked I.

**Implementation** — [`cues/`](cues/):
- `cues.py` — dictionary of 11 gestures, breakouts and blinks, everything is added to the weight Audio2Face;
- `cues.sh` — rendering;
- `render_cues.py` —  [`a2f/render_a2f.py`](a2f/render_a2f.py) render plus eyes: apples rotate around their center (towards 30°, up and down to 22°), with dark iris with pupils on them. The `eyeLook*` shapes of this head only move the eyelids, and white apples without iris would show neither a look to the side nor rolled eyes;
- `sheet.py` — self-test sheet.
- `render_a2f.py` received an optional frame size, by default the previous 480.

**Gestures.** Time of each gesture - up / hold / fall, in seconds:

| Gesture | Shapes at their peak | Time |
|---|---|---|
| eyebrow-flush | `browInnerUp` 0,55, `browOuterUp` 0,70, `eyeWide` 0,25 | 0,10 / 0,08 / 0,16 |
| doubt | `browOuterUpLeft` 0,80, `browDownRight` 0,65, `eyeSquintRight` 0,25 | 0,25 / 0,55 / 0,30 |
| grin | `mouthSmileLeft` 0,75, `mouthDimpleLeft` 0,55, `cheekSquintLeft` 0,20 | 0,20 / 0,40 / 0,30 |
| lip-squeezed | `mouthPress` 0,70, `mouthRoll*` 0,15–0,20 | 0,15 / 0,40 / 0,20 |
| squeamishness | `noseSneer` 0,60, `cheekSquint` 0,25, `browDown` 0,20 | 0,15 / 0,30 / 0,20 |
| squint | `eyeSquint` 0,75, `browDown` 0,20 | 0,25 / 0,80 / 0,35 |
| frown | `browDown` 0,75 | 0,30 / 0,90 / 0,40 |
| chin | `mouthShrugLower` 0,70, `mouthFrown` 0,25 | 0,15 / 0,40 / 0,25 |
| squirm | `cheekSquint` and `eyeSquint` 0,65, `noseSneer` 0,45 | 0,08 / 0,10 / 0,20 |
| side-look | `eyeLookOut`/`In` 0,80 (~24°) | 0,08 / 0,60 / 0,12 |
| rolled his eyes | `eyeLookUp` 0,90, `eyeBlink` 0,20, side-arc | 0,25 / 0,30 / 0,30 |

The gestures of the mouth (smirk, squeezed lips, chin) stand only in pauses of voices found on volume. If the pause is shorter than the gesture, the holding is shortened.

**Breakthrough of feeling:**
- **What's breaking through.** Take the difference "run with emotion minus neutral" of the same line, averaged around the moment of breakthrough, and only half of the face:
  - top - eyebrows, squint, wide eyes, eyelids;
  - bottom - only forms of expression smile, (corners of the mouth, dimples, stretching, compression, cheeks, nose). Forms of speech (jaw, `mouthClose`, straw, corner) are not touched so as not to break the lips.
- **Time:**  0,12 rise with, 0,12 hold with, 0,16 decline with, total 0,40 s
- **Force** aligned: The strongest form of breakthrough — 0,45. One constant portion of anger is not visible from below, but gross disgust is gross.
- **morphia.** During the lie, two more blinks. The truth is the truth, and the truth is the truth, and the truth is the truth. Bottom line: Liars' segments 3–4 blinking, with the truthful 1–3.

**Rollers** — outside git, `~/.local/share/gothic-ai/remaster/hero-head/cues-1/`:
- `cues-dictionary.mp4` —  12 cell line: no gestures and with every gesture, twice for 9 s;
- `cues-blind.mp4` — ten segments in 4,5 s, only the number. Four are breakthroughs, each has one gesture. Key key — `answers.txt`.

**What you see on the sheets.**
- All 11 gestures are visible at peak. Looking aside and rolled eyes can only be read thanks to the iris.
- The squeezed lips and chin leave a small kink in the corners of the mouth.
- Squeamishness in Mark opens the upper lip to the teeth and closer to the scalp.
- Breakthroughs: disgust at the bottom - a distinct grin on 0,4 s, fear on the horse is noticeable, anger at the bottom - the most subtle.
- Weight rests on 1 in two segments of the blind roller: 2 and 7 frames, on the gestures of the mouth. In the dictionary, never.
- No clicks in the sound.

**Not checked:**
- lipstick `lip_gap.py`;
- time of gestures in motion - only in stop frames.

**User's verdict (2026-11-09):** "overall, it looks good, it’s pretty easy for us to play". The blind test is not marked, the key remains in the `answers.txt`. Next – steps of 2–4 order: server, engine and breakthrough from lies.

## Clip in play (2026-11-10)

Point "In Play" acceptance. Made by Claude performer on brief.

**How it's taken.** The whole way is real:
- tagged text disassembles the server (`MoodTags`, `say.cues`, `say.leak`);
- voice - Inworld via `tts-service` with word time;
- signs for words and pauses puts the engine (`LineCues`, `SpeechCues`).

Tools:
-  `face_cues_demo` server script: Puts Wine in the open with Lobart and the hero in 2 m in front of him, the hero asks where Wine was in the evening;
-  [`face-cues-clip.bench`](../../../scripts/bench/face-cues-clip.bench) booth: close-up 1280×720, 30 frames per second, sound, no overlay and no interface;
- [`cues/ingame_clip.py`](cues/ingame_clip.py): video with the signature of the number of the line, key and sheet.

The server breaks down with no higher probability 0,6. For the clip, it is true: the debugging flag of the `--debug-leak upper` server, the formula is untouched. Running — [README test bench](../../../scripts/bench/README.md#face-cues-clip).

**Head.** The head of the hero from `hero-head-2` (form MPFB) `BAU_952_VINO`. Profile – her `head.face.json` plus `cues` and `leaks` from [`test-head.face.json`](mpfb/test-head.face.json): all 67 goals are in your head. The wine is chosen because it already has a Inworld voice and is a farmhand who naturally protects himself.

**Remarks** — how the model would write them:

| № | Labeled text | Gestures (word) |
|---|---|---|
| 1 | `[friendly] [flash] А, это опять ты.` | brow flash ("A") |
| 2 | `[neutral] Овцы, значит, [doubt] сами ушли, а ищут меня.` | self-doubt (") |
| 3 | `[friendly] [felt:afraid] Я весь вечер был в амбаре, [smirk] спроси кого хочешь.` | smirk ("ask"), lie fear, top of face |
| 4 | `[angry] [frown] Всё, некогда мне, [press] иди отсюда.` | squinted ("All,")squeezed lips ("Go") |

Two lines in a row with one mood the server glues into one line, so the 1 line has a mood `friendly`. Eyebrow flash is a greeting, so it's to the place.

**Outcome** — outside git, `~/.local/share/gothic-ai/remaster/hero-head/cues-ingame-1/`:
- `clip.mp4` — 17,9 soundily;
- `key.txt` — key;
- `sheet.jpg` — for each gesture and breakout frame before it and frame of the peak;
- `run/` — game logs, servers and TTS, `metrics.csv`.

What the magazines showed:
- every line has a line `[ai] cues`from the lying — `leak:afraid:upper@0 posed`;
- at the peak of each gesture, the `cue_<жест>` = 1,00 sample column, at the breakout `cue_leak` = 0,45;
- two liars blink on 10,10 and 10,87 s, inside a false line (7,53–11,63 s a false line);
- lips follow the sound: opening the mouth (`lip_open`) and the volume of the track on frames give a correlation of 0,91 without shifting;
- the length of the lines in the clip is the same as the length of the Inworld: 2,18 / 3,42 / 4,09 / 3,06 s

The `FACE` line of the overlay with a width of 1280 is cut off by the right edge: gestures on it are not visible, the weight is taken from the sample columns.

**Noticed:**
- gestures of the mouth (smirk, squeezed lips) get up late, closer to the end of the line: the pause of the voice after the word is only there;
- the face at noon is darker than the neck and body of Wine: the skin of the hero’s head is darker than his native;
- the forehead shows dark spots of head texture.

It's the head, not the gestures; this task is not.

**Paid calls:** 8  Inworld, 4 for double. In the first take, the debugging overlay of the test bench got into the frame, so the test bench received `overlay off`, and the clip was shot by the second double. The performance was checked for free, by voice `--provider fake`.

**User's verdict (2026-11-10):** video accepted - gestures and lies in the game.  2–4 steps of order closed. Blind lie test not marked; `glance` and `roll` was waiting for the eye of the 5 — eyes 2026-11-10 (PR #1133), gestures can be added;  Mark forms in the game - license decisions.

## Eye gestures (2026-11-11)

The last two dictionary gestures. Made by Claude performer on brief.

**Implementation.**
- Server: `glance` and `roll` entered the `say.cues` dictionary with Russian ("synonyms look to"the "side, look"away, "rolled eyes"). This is a compatible v61 add-on: an old engine, an unfamiliar gesture misses.
- Character Rule: `[glance]` - awkward, doesn't want to talk about it, recalls; `[roll]` — annoyance, "well, of course," mockery. Averted look is not a lie sign, it is not tied to `[felt:…]`.
- Profile: gesture with `zone: "eyes"` and `look` — `move`, `side_deg`, `up_deg`, `on_ms`, `hold_ms`, `off_ms`.
- Engine: `Eyes` leaves its surges on the face of the interlocutor for the time of the gesture, the point for `Gaze` does not change. A gesture is not considered a change of sight `EyeBlink`. How it works — [characterization](../../../docs/own-content-characters.md).

**Meanings** test-head:

| Gesture | The Eyes | Time, ms | Forms |
|---|---|---|---|
| `glance` | saccadate 22° sideways and 4° downwards | 80 / 600 / 120 | — |
| `roll` | smoothly: sideways and upwards on 22°, through top to other side (arc ±10°), down | 250 / 300 / 300 | `eyeBlink` 0,20 peak |

Eyelids follow the eye on the table `lids`.

**Verification** `gothic-facerig-test` on a synthetic head, the interlocutor in 110 cm:
- `glance` at the peak – 22,2–22,4° from the interlocutor in his direction and 4° down; exactly;  0,76 from the eye again on the interlocutor;
- `roll` — up to 22,0°, up 10° in both directions, step no more than 0,13° per 1 ms, no saccades;
- no gesture changes your eyes; point of `Gaze` is.

**Footage** `face-cues.bench` — `glance-rest/apex`, `roll-rest/apex`: iris go sideways and down;  `roll`, they're under the upper eyelid, below the protein.

**Clip in play** — outside git, `~/.local/share/gothic-ai/remaster/hero-head/cues-ingame-2/`: `clip.mp4`, `key.txt`, `sheet.jpg`, journals in `run/`. The staging and the head - like in [clip 2026-11-10](#clip-in-play-2026-11-10).  `hero-head-2` profile is supplemented with a `eyes` section and two gestures from the `test-head.face.json`;  `eye_L`, `eye_R` and all eyelids have their head. The server script is `face_eyes_demo`, without lies and `--debug-leak`.

| № | Labeled text | Gestures (word) |
|---|---|---|
| 1 | `[neutral] Я вечером [glance] вроде по хозяйству возился.` | look away ("likely") |
| 2 | `[angry] [roll] Ну конечно, как овцы пропали, так сразу Вино.` | rolled his eyes ("Well") |
| 3 | `[neutral] Лобарт их, [doubt] небось, сам и проглядел.` | doubt no ("doubt,") |
| 4 | `[angry] [frown] Всё, некогда мне, [roll] иди уже.` | he scorned, ("and)rolled his eyes ("Go.") |

The first line is one sentence without a comma. With a voice, the first line of the answer ends at the first comma, and in a free run it was cut into two.

What the magazines showed:
- every line has a line `[ai] cues`;
- sample-column clout = 1,00;
- `glance`: eyes to 21,6° sideways and to 4° downwards;
- `roll`: up to 23–24° and upwards ±10–11°, no saccades;
-  `ey_big` high jump counter does not grow during gestures.

`roll` reaches the limit of the socket 25°, when the interlocutor is above the level of the eyes of Wine, and there for several frames rests on the limit.

**Paid calls:** 4  Inworld, one take. The performance was checked for free, by voice `--provider fake`, two runs.

**Notice, not rule** — head, no gestures: in the sun, the `hero-head-2` eyebrows look gray over the eyes; in the last clip, it was a dark spot in the shadows.

**User's verdict (2026-11-11):** video accepted – `glance` and `roll` in game (PR #1199).  5 Order is closed, the entire dictionary of eleven gestures in the game. Wine has dark iris and proteins (the texture of the original eye on the new head), so `roll` at the peak is read closer to the squint - this is the material of the eye, step 7.

## Open questions

- **Lies without a system of deception.** If the model lied on its own, without legend or secret behind it, does the feeling break through? If so, it gives the player a sign that the code cannot verify. If not, this lie is clearer than the witness's.
- **The hero's face.** There are no gestures under the voice of the player: the model does not write his line. The hero is the emotion of the voice and the face of the listener.
- **The power of emotion by default**  Audio2Face: Testing showed that 1,0 exaggerates the face.

## Sources

- Chovil N. Discourse-oriented facial displays in conversation. Research on Language and Social Interaction 25, 1991 — [description](https://dspace.library.uvic.ca/items/1fb3cc1a-fbe1-47ef-9592-e435606f74e6/full).
- Eyebrow flash — [Wikipedia](https://en.wikipedia.org/wiki/Eyebrow_flash), [PMC2238342](https://pmc.ncbi.nlm.nih.gov/articles/PMC2238342).
- Yan W.-J. etc. How Fast are the Leaked Facial Expressions: The Duration of Micro-Expressions. J. Nonverbal Behavior, 2013 — [doi](https://www.doi.org/10.1007/s10919-013-0159-8).
- Porter S., ten Brinke L. Reading Between the Lies. Psychological Science, 2008 — [journal](https://www.psychologicalscience.org/journals/psychological-science/j.1467-9280.2008.02116.x/), analysis — [PMC6158306](https://www.ncbi.nlm.nih.gov/pmc/articles/PMC6158306/).
- DePaulo B. etc. Cues to deception. Psychological Bulletin, 2003 — paraphrasingly: [1](https://typeset.io/pdf/moderators-of-nonverbal-indicators-of-deception-a-meta-3kfqtv8271.pdf), [2](https://typeset.io/pdf/lessons-from-pinocchio-cues-to-deception-may-be-highly-2h6vzs5dhk.pdf).
- Smile — [survey](https://www.frontiersin.org/journals/psychology/articles/10.3389/fpsyg.2018.00202/full), [Ekman 1993](https://www.ffri.hr/~ibrdar/komunikacija/seminari/Ekman,%201993%20-%20Smile%20of%20enjoyment.pdf).
- BML 1.0 — [standard](https://projects.cs.ru.is/projects/behavior-markup-language/wiki); SmartBody — [person](https://smartbody.ict.usc.edu/HTML/documentation/SB/Face_8552847.html), [reference BML](https://smartbody.ict.usc.edu/HTML/documentation/SB/Quick-BML-Reference-for-SmartBody_8552818.html).
- Speech Graphics — [food](https://mayflower-puma-nl6b.squarespace.com/products), [voice-over](https://80.lv/articles/leveraging-voice-analysis-for-immersive-interactions-with-speech-graphics-metadata).
- Queiroz R., Musse S., Badler N. Investigating Macroexpressions and Microexpressions in Computer Graphics Animated Faces. Presence, 2014 — [repository](https://repository.upenn.edu/handle/20.500.14332/36477); repeat 2023 — [arXiv 2312.03590](https://ar5iv.labs.arxiv.org/html/2312.03590).
- L.A. Noire — [Engadget](https://www.engadget.com/2011-05-16-la-noire-review.html), [Giant Bomb](https://giantbomb.com/user-reviews/id/125732/la-noire-no-angels-in-this-city), [Stevivor](https://stevivor.com/reviews/l-a-noire-feature-2-of-2/).
