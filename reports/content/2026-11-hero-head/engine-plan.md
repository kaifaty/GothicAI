# Engine Plan: New Heads and Mimics

2026-11-05. What to improve in the engine to the new head of the hero based on MPFB 2 lived in the game: blinked, looked with eyes, spoke lips to sounds and changed facial expression. The head and its design are described in [README](README.md) and [intent.md](intent.md). Code verified from `main` to `9b3c8d1f`.

## What you need from the engine

The MPFB head comes from Blender with a set of mixes: face, eyebrows, eyelashes, beard, eyes, teeth, tongue, hair and tail. In the face of about 80 forms: 54 facial expressions ARKit, 15 mouth shapes by sounds and their own.

A living face is held on three things:
- **dozens of shapes are mixed at the same time**: squint, eyebrow, corner of the mouth, blinking and the sound of speech in one frame;
- **eyes move themselves** and lead the eyelids;
- **mouth speech-sound**, not just the volume.

Old names must work: scripts, AI bridges and our systems are called `S_ANGRY`, `R_EYESBLINK`, `VISEME` and others.

## What's up now

| What | Location | How it works | What's missing |
|---|---|---|---|
| Original morphs | `VisualObjects::preFrameUpdateMorph`, `shader/materials/vertex_process.glsl` (`morphOffset`) | Head `.MMB` - a mesh `T_MORPH`.  4 object has an animation slot (`MAX_MORPH_LAYERS`). The shader for each top folds shifts from the 4 slots, interpolating two frames. That's how all the original heads still work | Slots are animations, not shape weights: 4 instead of tens at once. Only positions move, normals move from a neutral person |
| Facilitating your head | `FaceRig` (`graphics/mesh/facerig.*`), profile `face`  `characters.json` | Old names (`S_*`, `R_EYESBLINK`, `VISEME`, `T_HURT`, `T_EAT`) through the profile give shape weights with time `.MMB`: slots by layers, entrance and exit, frames. The weights add up, speech mutes the mouth of other layers.  `cues` section of the profile - facial gestures on top of everything, their time, according to the line puts `SpeechCues` ([gesture](face-cues.md)). The positions and normals are counted on CPU only on shifted vertices and go to `setDeformation`, each mix is only its changed vertices. With the `eyes` section of the profile, apples rotate in the same deformation, eyelids follow them (step 5) | Mixing on CPU: Many heads need a computational pass. Mouth - louder |
| Immissage deformation | `VisualObjects::Item::setDeformation` | The fabric and face write at each top the position and normal in the `instanceMem`. Shader takes them in **everyone** passes: G buffer, shadows, VSM, Metal. An object can only take its range of packed tops and update only the changed ones | — |
| Your smudge | `common/gltfmesh.*`, `Resources::loadVisualMesh`, `Resources::replaceModelMesh`, `Resources::loadCharacterHead` | glTF 2.0: static messes and rigid attachments of models named file; head with morph-goals - from copies from `characters.json`: hero and listed NPC | Skin is still deflecting. `replaceModelMesh` it still refuses models with soft skin |
| Normalie in the shader | `main.frag`, `mappedNormal` | The tangents are considered in pixel by derivatives UV | To store tangents do not need: with deformation, there will be enough positions and normals |
| Head on the skeleton | `MdlVisual::head`, `setVisualBody`, `headMesh()` | Your hero head or NPC from `characters/characters.json` or the original `.MMB` sits entirely on the head `BIP01 HEAD`. Parts and purposes data are available via `headMesh()`, forms mix `FaceRig`. Eyes without bones: parts of `eye_L`, `eye_R` turn to the tops | No tail knots |
| morgania | `EyeBlink`, `MdlVisual::updateBlink` | Decides when to blink: speech, pause, change of gaze (at his head and by eye jump from 20°), mood.  `R_EYESBLINK`: In your head, through your profile (`eyeBlinkLeft/Right`) | — |
| Lips | `LipSync`, `MdlVisual::updateMouth` | Voice volume every 10 ms selects a `VISEME` frame by strength of disclosure. It works for streaming, too TTS. In his head, `VISEME` frames from the profile, the strength of the frame is the average shift of its tops | No speech sounds: the mouth opens, but does not "make "y,"m, "f" |
| Mood | `aibridge.cpp`, `moodFace` | Mood of the line (`friendly`, `angry`, `hostile`, `afraid`, `pain`) puts `S_*` on line time and 2 on cue time | Five expressions in their entirety. The face of the listener does not change |
| Looking | `Gaze`, `Eyes` (`graphics/mesh/eyes.*`) | `Gaze` he turns his head, chest and belt to the interlocutor and considers changes in his eyes, uses them `EyeBlink`. In his head with `eyes`, the eyes go to the same goal before the head, roll back when it is turned, make saccades on the face of the interlocutor; "thinks," takes away mostly eyes, head takes away. 30%. The head of such a head `Gaze` points from the middle of the eyes, not from the bone | The original heads do not move, "eyes to the side" - turn the head, `Gaze` aims from the bone of the head |
| Lighting | delayed: `outDiffuse`, `outNormal`, `outOrm`, bits of hints in `outDiffuse.a` | Their materials — GGX. Three of the bits of clues are occupied: flat surface, alpha test, water | Scattering under the skin, shaders of eyes and hair no. There is no tangent hair in the G buffer. There are free bits of clues |
| Verification | `Gaze::subjectProbe`, `EyeBlink::subjectProbe`, `LipSync::subjectProbe`, `FaceRig::subjectProbe`, `Eyes::subjectProbe` test-bed | Numbers of eyes, blinks and mouth; at the head - active animations and their strength, weight goals, mixing and loading time ( `rig_*` columns, "Faces"section in `report.md`, line `FACE`); eye angles, error to the fixation point, view of the point, saccades (columns `ey_*`, section "Eyes") | — |

## How other projects handle this

- **Morph targets on GPU.** Unreal  Unity only stores the tops that are shifting, with shifting position and normals. Before drawing a separate passage mixes the goals with the scales in the peak buffer, and then it takes all the passes. glTF morph targets are stored in the same way: `POSITION`, `NORMAL` and `TANGENT` for each target, weight for the mesh.
- **MetaHuman**: 669 shapes and 713 of bones leads RigLogic. Wrinkles - maps of normals, which are manifested from the weights of forms. It's superfluous for one head, but wrinkles from the scales are a cheap trick, we take it later.
- **Lips by sounds.**
  - The Inworld TTS itself can give time stamps: words, phonemes and a vizem symbol to each phoneme, along with audio in each piece of stream ([documentation](https://docs.inworld.ai/tts/capabilities/timestamps)). Documentation warns that tags may add latency. In v62 TTS asks for words (`WORD`, `timestampTransportStrategy: "ASYNC"`) by default: sound comes immediately late tags are transmitted to `say_audio.words`, including those with an empty `data` after the last sound. Phonemes and visemes are not yet transmitted.
  - NVIDIA she posted Audio2Face-3D ([article](https://arxiv.org/abs/2508.16401v1), [model](https://huggingface.co/nvidia/Audio2Face-3D-v2.3-Mark/blob/main/README.md)): by sound, she counts the weight of ARKit for the entire face, not only the mouth. SDK under MIT, weights under NVIDIA Open Model License. This is an option for voice acting of the original and the player's voice, a separate service on the `dev-ubuntu`. How much it costs and how to check it – [note](audio2face.md): video memory 1,5–4,5 GB, the bill – fractions of a second per line, the main risk – Russian speech.

## How to arrange

The main decision: **the head has one vector of shape scales, and it leads all its meddlings**. Eyebrows, eyelashes, beard, teeth and tongue carry the same shapes as the face: in Blender, the shapes are transferred to them from the face. Then the smile moves the mustache, and the "jaw down" lowers the lower teeth.

 `FaceRig` collects this vector from multiple sources:

| Source | What gives | Where's that from |
|---|---|---|
| expression | presetting scales with strength and smooth entry and exit | `S_*`, `T_HURT`, `T_EAT` from scripts and AI bridge |
| blink | `eyeBlink_L/R`, small sideways | `EyeBlink` |
| look-out | eyeball angles and `eyeLook*` for the eyelids | `Gaze` |
| speech | mouth shapes by sounds and jaw opening | `LipSync` |
| squabbling | eyebrows on the question, squint with distrust, microsaccades |  `say.cues` gestures according to line words (`SpeechCues`, section `cues` profile, [gesture](face-cues.md)); microsaccades - the new |

Sources are folded by the areas of the face. While speaking, the mouth listens to speech, and from the expression takes only a part. Eyebrows and eyes remain behind expression and look.

**Deformation.** First on CPU through the tissue pathway `setDeformation`. Weights change → only shifted peaks of active forms are mixed, positions and normals go into the mix `instanceMem`. The path is already working in all the passages and on Metal. For a single head on a 10–15 thousand vertices, that’s tens of thousands of additions and about 0,5 MB of per-frame loading only while the face is moving and visible up close. Computational pass on GPU is needed when new heads will get many NPC.

**Old names.** The head has a profile file (JSON next to the head glTF). In it for each old name - weights of shapes: `S_ANGRY` → eyebrows down, squint, clenched lips.  `startFaceAnim`, `startMMAnim` and `setMMShape` are transferred to `FaceRig` if the head has one. The original heads stay on `.MMB` and four slots: their path remains unchanged.

## Steps

Order - depending on the order. The first visible result appears after the 4 step: the hero's head blinks and changes expressions through a new path.

### 0. Test head and base clips

-  MPFB head in glTF: all meds, around 80 forms with normals, profile of old names. It's a machine that's made while the nameless one is made.
- Videos of the original from the pilot’s cameras (step 0 [README](README.md#pilot)): close-up in dialogue and running from the back.
- Check if the player’s lips are moving when the player is speaking.

Does Claude (model and shooting - visual work).

### 1.  glTF bootloader: morph (goals implemented 2026-11-05)

- Morph goals: `POSITION` and `NORMAL` for each target, names from `mesh.extras.targetNames` - so they write export Blender. They are stored in thin air: only shifted tops.
- Head neck skinning (updated by 2026-12-07): one optional head skinning is allowed glTF skin (`skins` + `JOINTS_0`/`WEIGHTS_0`) with the following names bones (`Chest`/`Neck1`/`Neck2`/`Head`, etc.) which is considered to be CPU in `HeadSkin` (`FaceRig`, after facial expressions and eye turns) with DQS mode on `RenderRig` and LBS on the vanilla body; for static props, `skins` is still rejected, as are more than one skin or unpaired skins `JOINTS_0`/`WEIGHTS_0`. Heads without `skins` follow scalp rigidly.
- The head is a multi-message asset: knots `face`, `brows`, `lashes`, `beard`, `eye_L`, `eye_R`, `teeth`, `tongue`, `hair`; unknown names of nodes with a mix are rejected.
- Mistakes are like the current downloader: failure with a cause, the game goes with an old head.

`loadGltfHeadMesh` collects one mix of materials. `GltfHeadMesh` stores part ranges and goals in indexes of source vertices; `renderVertexIds` matching them with the tops after dubbing / rearranging the meshlet packer (`UINT32_MAX` — padding). For the 3 step: mix the starting positions / normals, normalize the normals, deploy through this card in pairs `Vec4` for the `setDeformation`. Acceptance – synthetic GLB in `tests/mesh_gltf_test.cpp`: parts, common targets, dense/sparse accessories and cause failures.

### 2. His hero's head (realized 2026-11-05)

- Character-based, not-mess-name: `characters/characters.json` in the same content root as `meshes/meshes.json` contains `{"PC_HERO": {"head": "hero/head.glb"}}`. Key without register, relative `.glb` without `..` and absolute paths. Old name profile - step 4.  NPC with `HUM_HEAD_PONY` is not changed.
- The head is saved when changing the armor (the one again calls `setVisualBody`), when loading the save and in the inventory window.
- Head with portrait resemblance - derived from the original. So it's in a GothicMOD ([content-delivery](../../../docs/content-delivery.md)) package, and the engine reads it from there.
- On by default, turned off by flag `--no-hero-head`. Line in [`docs/features.md`](../../../docs/features.md).

Acceptance - a game contract in `gothic-mesh-gltf-test` with `GOTHIC_DIR` and `JIVAT_BASE`: synthetic head  `BIP01 HEAD` bone, armor and repeat `setVisualBody`, save/load, original NPC and `--no-hero-head`. Repeated command on Ryzen: `bash ~/.codex/checks/gothic/engine-targets.sh . gothic-mesh-gltf-test`.  3 — `MdlVisual::headMesh()`, list of `targets` with names and vertices. Before the 4 step, old facial names silently do nothing.

 2026-11-05 tested: the contract passed Ryzen (8 935 checks)  [`hero-head.bench`](../../../scripts/bench/hero-head.bench) with [test-head](test-head.md) showed it on the neck of the body. In `7 parts, 10536 vertices, 67 targets`, the head rotates with the skeleton. Eyes of the test head are dark: the MPFB cornea is not yet transparent, the eyes will take a step apart 7.

### 3. `FaceRig`: weight vector and deformation (implemented 2026-11-05)

- Head weight vector, mixing on CPU, `setDeformation` for each head mesh: positions and normals.
- Works only close (`processPolicy` ≤ `AiNormal`, as blinking) and only while weights change.
-  `FaceRig::subjectProbe` test: active forms and their weights, mixing time.
-  `perf.sh` measurement on Mac and Ryzen: the price of a frame with a talking hero in a dialogue. Limiter - 0,3 ms CPU on the head. If more expensive, the computational passage to GPU.

 Claude Opus: This is a face (animation a user decision about visual work).  `codex-worker --executor claude` on Opus with a rev Claude.

Made 2026-11-05 — `FaceRig` (`common/graphics/mesh/facerig.*`), the device - in ["How it works now'" of the game](../../../docs/own-content.md#how-it-works-now).
- Only the shifted tops are mixed. Target shifts less than 1 μm and 1e-3 normals are discarded: export of the test head carries the noise of the normals at almost all the tops of each goal (357 thousand shifts of normals, of which 104 thousand more 1e-3).
- Each head mix gets only its packed tops, when changing the scales - only changed ones. To do this, `VisualObjects::Item::setDeformation` takes the range, shaders did not change.
- Price of Ryzen on [`hero-head.bench`](../../../scripts/bench/hero-head.bench), 213 mixing: mixing - median 236 μs, maximum 516 µs; head loading – median 118–276 μx by segment. Ryzen in this run shared the processor with another application: the previous run of the same mixing gave the median 203 µs. The first version (the entire mesh and the entire buffer for each of the six mixers) cost 309 μs and 1,1–1,7 ms.
- Together, this is 0,3–0,5 ms per frame while the face changes, near the 0,3 ms.  `perf.sh` measurement was not performed. Further acceleration – computational passage on GPU (9 step) or layout of the face tops by zones.

### 4. Old names through profile (implemented 2026-11-05)

- `S_NEUTRAL`, `S_FRIENDLY`, `S_ANGRY`, `S_HOSTILE`, `S_FRIGHTENED`, `S_EYESCLOSED`, `T_HURT`, `T_EAT` — weight-setting. The speed of entry and exit is like the original morphs (`blendIn`, `blendOut`).
- `R_EYESBLINK` — `eyeBlink_L/R` equally. `EyeBlink` change.
- `VISEME` speech loop without voice - opening the jaw and shape of the mouth by strength.  `LipSync` is working on a new head with volume.
- `faceWeight` (it is used by blinking and test bench,) reads weights from `FaceRig`.

Acceptance: Close-up clip - conversation with NPC, all five bridge moods, blinking. It does Claude Opus.

Made 2026-11-05: `face` profile in `characters.json`, format — [`test-head.face.json`](mpfb/test-head.face.json). `startFaceAnim`, `startMMAnim` heads, `updateBlink`, `startSpeech` and `updateMouth` go to `FaceRig`, `faceWeight` reads from it. On the test head test bench, `face_*` heroes reach 1,00 in their sentiment segments, blinking through the profile. There are no profile errors in the journal. Clips - outside git, on the machine where the test bench was going. The `speak` segment test benchs and the original head does not give a hero with speech (`lip_on` = 0 and in the base shot), so the lips on the clip are not checked; `VISEME` test-tested `gothic-facerig-test`.

### 5. Eyes and top of face

Study – [eyes.md](eyes.md): Eye movements in conversation, eyelids, and with 2026-11-09 and upper face under speech.

- The eyeballs rotate around their center: `FaceRig` rigidly rotates the tops of the `eye_L` and `eye_R` parts, bones are not needed for this ([eyes.md](eyes.md#what-we-have-by-code)).
- The goal is the same as the one `Gaze`. Eyes go to the target first, head catches up through 150–250 ms. Limits: about 35° sideways, 25° up and 30° down; squirts his head further.
- At close range, eyes are reduced.
- Eyelids follow the eye: the corners of the eyes give the weight of each eye's `eyeLookUp/Down/In/Out`. Looking down lowers the upper eyelid.
- As the character listens or thinks, the eyes make saccades: short jumps across the face and sideways. Eyes "aside becomes" the movement of the eyes, not the head.
- A big change of sight gives a blink: `EyeBlink` already knows how to do it `shiftCount`.
- **Upside down** ([eyes.md](eyes.md#upside-down-2026-11-09)):
  - brows without a track Audio2Face - by the tone of the sound of the line, a little earlier than the syllable; the question raises eyebrows to the end of the sentence;
  - squinting at a smile – `cheekSquint` and `eyeSquint` share of smile weight;
  - face of the listener - flashes of eyebrows and a half-smile in the stroke of nods `TalkGestures`, rarely;
  -  Audio2Face (learned movements and saccad table) - the test after the 10 step, instead of our "talking" saccads, rather than with them.
- Sample: corners of the eyes, error to the target, number of saccades, flashes of eyebrows.

Acceptance -- clips:
- "he listens to the interlocutor" "and the interlocutor walks around him";
- "he speaks a long line,"with or without a track;
- "listener";
- "smile".

It does Claude Opus.

Eyes are made 2026-11-05 (PR #970), transferred to cut `main` 2026-11-10 — `Eyes` (`common/graphics/mesh/eyes.*`) in the `eyes` section of the profile ([`test-head.face.json`](mpfb/test-head.face.json)), the device – in the ["How it works now'" of the game](../../../docs/own-content.md#how-it-works-now).
- **Turn.** Apple - a hard turn of the vertices of its part, positions and normals, around the center of the sphere, adjusted at its tops: on the test head 276 vertices, the radius of 1,76 cm. First tilt, then turn, in the scalp system. No bones or shader edits. If only the angles have changed, and there is no weight, one apple top is written, without mixing.
- **Goal.** The same as `Gaze`: `updateGaze` remembers it. Each eye is directed from its center in the scalp bone system as it is drawn in this frame. Therefore, the face and eyes are counted after the frame pose: the `updateFace` call is transferred from `Npc::tick` to the main stream after the animation passes (`WorldObjects::updateAnimation`), there is also a load of the strain. Beyond the profile of the eyes is at the limit. The target beyond 160° from the face is not taken. If `Gaze` looks at the head of NPC (interviewer, script, focus, attention), the eyes go to its eyes: `Npc::mapEyes` gives the centers of the eyes of its head, and the head of the original – a point in 11 cm above the head bone along its axis "up" with regard to rotation. The head bone of Gothic sits on the neck: the former `Gaze` target (bone + 6 cm vertically) lay on 5,5 cm below the eyes of the interlocutor, and the hero's eyes looked down on 6° (median in the socket), the eyelids were half-lowered. The `Gaze` target has not changed.
- **Movement.** Error greater than 1° - saccad 21 ms + 2,2 ms / ° with a profile of the minimum jerk: speed bell, without flight. Saccada flies to where the point was at its beginning. The residue after landing closes the tracking to 30° / s. The catching saccada does not go earlier than through 150 ms after the last one, the jump of the goal itself is immediately. The leap from 20° counts as `EyeBlink` as a change of mind.
- **Conversation.** Fixation points: the interlocutor's eyes (±3 cm), mouth (7 cm below), withdrawal to 4–12° sideways and slightly down.
  - "Listening" (and any conversation without)speech: 62% eyes, mouth 18%, retraction 20%; fixation of 300–800, 250–600 and 500–1200 ms.
  - "Speaks by himself:" 45%, 5% and 50%;  600–1500 ms at the beginning of the line; the last 0,8 from lines are eyes.
  - "Thinks:"With the weight of `eyesAside` 's withdrawal from 0,5, the eyes go all the way, the head with the eyes takes the head 30%.
  - Unchallenged – jumping to 2–8° once in 0,5–2 with around the `Gaze` target or point in 5 m ahead. This point is fixed in the world, eyes roll back when turning the head;  15° in the eye socket is taken a new.
  - Accident - with a grain of the symbol NPC.
- **Centuries.** The weights on the `lids` table from the corners of each eye add up with the rest of the weights until the limit is reached 0.1.
- **Test setup.**  [`hero-head.bench`](../../../scripts/bench/hero-head.bench) has added `listen`, `think`, `circle` (Xardas under 0°, ±40°, ±80°, 0°), `lookdown` and `lookup` (point on 20° below and 18° above the hero's eyes, a meter away, within the eyes). New booth commands: `place <dist> <angle> <npc>`, `hear player`, `think player`, `gazeat` (from the eyes).  `# @timeout 600`: Shooting is now longer than 300.  `ey_*` columns, section "Eyes" in `report.md`; `ey_dy`, `ey_down`  `ey_hp` - the point of fixation above the eyes of the (hero)cm, its angle below eye level and the tilt of the head upwards (degrees, in the world).
- ** Ryzen numbers, first run** (`~/.local/share/gothic-ai/bench-runs/hero-eyes-run1` on Mac; the machine divides learning by 22 flow). Beyond the eye sockets — 0,00°.  `listen` 1,69 saccades/s on the face of 87% frames. Median error after landing 0,00° ( `lookdown` 3,15°: goal unattainable). Mixing: median 191 μs by 1418 mixing, in 273 μs sentiment segments vs. previous 236. The run ran into the old 300 limit with up to `lookup` and `behind`, hence the label `# @timeout 600`.
- ** Ryzen numbers, second run** — eyes to the eyes of the interlocutor, full test bench see below (`~/.local/share/gothic-ai/bench-runs/hero-eyes-run2` on Macall 13 segments, play 281 s, exit 0). Beyond the eye sockets — 0,00°. In `listen` 1,69 saccades/secs; to the "eyes"point of the median 0,5° below the level of the hero’s eyes (the point on 1,0 see below) head raised `Gaze` on 2,9°, eye in −3,5° (socket was −6,1°);  `circle` — 0,6° and 1,0 cm. Median error after landing 0,00° in all segments. Mixing – median 96 μx across all segments; mood-segment 460 max: first 158 sil 282 there was a bid from the game next to someone else `gq` on 12 the number of streams (queue log), the goals and their number are the same as in the first run.  `game.log` has no profile errors or deformation.
- **`lookdown`, `lookup`.** In the frame, both eyes and eyelids. The head is completed by `Gaze`: on −12° and +21°. He is aiming at the head bone, and it is 11 cm below the eyes, so for a point on 18° above the eye, the head stands on 21° and flies over. Eyes in the socket: in `lookdown` −8…−9°, in `lookup` −9°. The eyelids in `lookup` follow the eye in the socket, that is, downwards.
- **Transfer to `main` and head flight (2026-11-10).** With 2026-11-05 `main` cut test bench, `Npc` and `MdlVisual` into files, and `FaceRig` got gestures and a lie break. Eyes are transferred to new places: the weights of the eyelids are added with gestures and a breakthrough, `updateFace` (gestures according to words, a breakthrough, a liar's blink, eyes) comes after the frame pose. The flight is solved as follows (user decision): at his head with a `eyes` `Gaze` head from the middle between the eyes - centers from `FaceRig`, their place is taken from the posture of the previous frame, so the tilt of the head converges for a frame or two. Original head and `Gaze` are bone-stripped like before.  `ey_dy` and `ey_down` measure the point where `Gaze` is looking without its own eye-jumps around it; in the section "Eyes"added the median tilt of the eye in the socket and the difference "head minus point".
- ** Ryzen numbers, run after transfer** (`~/.local/share/gothic-ai/bench-runs/hero-eyes-run4` on Mac: `report.md`, `sheets/`, clips; all 13 segments, game 149 s, exit 0). Beyond the eye sockets — 0,00°. Error after landing - median 0,00°.  `listen` 1,69 saccades / s, in front of the interlocutor 70% frames. `lookdown`: a point on 18,7° below the eyes, head −18,6°, eye in the socket −0,8° (was −12,1° and the −7,6°). `lookup`: a point on 14,6° above the eye, head +14,6°, eye in the socket −3,0° (was +21,1° and the −9,3°); head raised on the leaf, eyelids open. Mixing – median 100 μs across all segments, in 166–278 µs. In conversation, the head is lowered on 2,8° to the `Gaze` target (head bone Xardas + 6 cm) eye in the socket +2,7° (in the second run +2,9° and −3,5°).  `game.log` has no profile errors or deformation; profile – 10 animations, 9 gestures, 10 breakthroughs.
- **Limitations.** The original head and their `Gaze` have not changed. `Gaze` head-on. The target is the head bone of the interlocutor + 6 cm, on 5 cm below his eyes: his head, which aims from the eyes, with the interlocutor of the same height, the head is lowered on 2,8°, and the eyes in the socket look up at the same 3°. The eyes lead only during the turn of the head, then stand near the middle of the eye socket.  `glance` and `roll` gestures are a separate task.

**User's verdict (2026-11-10):** eyes received by clips `hero-eyes-run4` - "listens,"the interlocutor goes around,"thinks,"looks above the eye" (PR #1133). The first acceptance point of the 5 step is closed. Remain the top of the face under the speech (brows in tone, squint when smiling, the face of the listener) and his clips.  `glance` and `roll` gestures accepted 2026-11-11 (PR #1199, [face-cues.md](face-cues.md#eye-gestures-2026-11-11)).

**Eyebrows tone of voice (2026-11-11)** — paragraphs 1 and 2 [plan eyes.md](eyes.md#plan-eyebrows-in-tone-and-face-of-the-listener-2026-11-11); device — [characterization](../../../docs/own-content-characters.md).
- **Tone.** `LipSync::Track` it thinks it's near the volume, the pitch of 10 ms, as the sound comes in: everything above 1 kHz is cut off thinning to 8 kHz, YIN on the 30 ms window, 60–400 Hz, 0,15 threshold, parabola. The step is known through 25 ms of sound after it.  Mac — 0,6–0,9 ms count per second of sound at 24 and 44,1 kHz. The frontal YIN cost ~13 ms/s; the external cycle through the window and the internal lags is vectored.  42 voice samples (original, Inworld, VoxCPM): medians 83–217 Hz, voiced 45–70 % of loud steps. Octave errors – 1 % of neighboring steps, all in 11–13 and 18–20 pt.
- **Accents.** `SpeechBrows` searches for syllables according to the `LipSync` rule, but in steps the track is ahead of playback. Accent – raising the tone from 3 pt per 200 ms in the first 150 ms of the syllable at volume from 0,5. The threshold of the "octave error" first stood at 9 pt. In the video he ate the rise of the question "You are in it**and**what was yesterday" (9,0–10,4)pt: IR-3 nearly octave. Threshold raised to 10,5 pt 8 and 11 pt leap YIN no. The pause of 1 c and the probability of 0,7 give one motion on 2,4 with the same samples.
- **clip** — outside git, `~/.local/share/gothic-ai/remaster/hero-head/brows-1/`: `clip.mp4`, `clip-off.mp4` (same clip with `JIVAT_SPEECH_BROWS=0`), `key.txt`, `sheet.jpg`, journals in `run/`. Head and profile – as in `cues-ingame-2`, plus a `speech_brows` section from [`test-head.face.json`](mpfb/test-head.face.json). Scene - [`face-brows-clip.bench`](../../../scripts/bench/face-brows-clip.bench) with `face_brows_demo` script, shot on Mac (Ryzen was occupied by `quiet` measurements), speed 99 %.
  - Three Inworld Remarks: Question, Statement, Evil. Then two lines in the original voice: `DIA_Vino_HALLO_05_02`, `DIA_Vino_PERM_05_04`.
  - The question raised eyebrows to "saw it.". In the statement of 3 accent and 2 lift. In the evil 4 accent and 2 lowering: `S_ANGRY` eyebrows are already almost at the bottom, the stress is visible on the squint. In lines of the original 6 and 12 accents, 2 and 5 lifts.
- **Requests Inworld — 6.** The first take was shot with the threshold 9 pt, and there was an error on it. In the second take, the provider’s time wrapper (outside git, `run/replay_tts.py`) recorded the sound and time of the words. Dubbing without layer repeated the same sound without queries, so `clip-off.mp4` sounds the same.
- **Limitations.** In the close-up 40 cm lift reads on the folds of the forehead, not along the line of the eyebrows: the weight of 0,5/0,35 is a limiter, the view is taken by the user. The hero of the eyebrows under his speech does not receive. The listener's face is the next task (Paragraph 3).
- **User's verdict (2026-11-11):** eyebrows tone taken by clip `brows-1` (PR #1214). The listener's face (point 3 of the) plan and his clip "listen remain".

**The face of the hearer (2026-11-12)** — point 3 [plan eyes.md](eyes.md#plan-eyebrows-in-tone-and-face-of-the-listener-2026-11-11); device — [characterization](../../../docs/own-content-characters.md).
- **Reason and decision.** `ListenFace` decides on each nod started by the listener `TalkGestures` (and on the second nod of the double): pause 4 from the previous answer, probability 0,45 on the grain NPC. Mood - his line of the bridge, while it lasts (replication time and `MoodHoldMs`), otherwise the attitude to the speaker of the game (`personAttitude`). `friendly` — half-smile (0,5 `S_FRIENDLY`, 400 / 700 / 600 ms) with a probability of 0,6, it has a 0,3 flash, or a flash; `angry`/`hostile` —  0,6 weight and 0,45 time frowning `frown`; others: 0,6 weight and 0,8 time flash `flash`. Face busy with gesture, breakthrough, voice and expression stronger than 0,5 - no answer.
- **Recipient's nods NPC.** The bridge (`tickAddressed`) gives the `heard` addressee on each accent of the speaker's voice, which has reached the reproduction. Accents – `SpeechBrows` of the speaker, and if his head does not have `speech_brows` (all the head of the original) – a separate `SpeechBrows` on his voice according to the rule of the listener. Otherwise, Wine would not nod to Lobart: he has the head of the original.
- **clip** — outside git, `~/.local/share/gothic-ai/remaster/hero-head/listen-1/`: `clip.mp4`, `clip-off.mp4` (`JIVAT_LISTEN_FACE=0`), `key.txt`, `sheet.jpg`, logs and recorded sound in `run/`. Profile - as in `brows-1` plus `listen_face` from [`test-head.face.json`](mpfb/test-head.face.json). Scene - [`face-listen-clip.bench`](../../../scripts/bench/face-listen-clip.bench) with `face_listen_demo` script, shot on Ryzen, speed 99 %.
  - Lobart says Wine two lines in Inworld: 14 accents heard, 4 nod, first half smile (Wine to Lobart `friendly` by Guild).
  - Hero friendly (`hear … friendly`): 9 nods, flash and half smile. Hero Evil (`hear … angry`): 5 nods, two frowns, no smile, no flash.
- **Requests Inworld — 2.**  `run/replay_tts.py` wrapper recorded the sound; take without layer repeated it without requests (the same 14 accents, nods are, faces no).
- **Limitations.** On the 40 plan, the answers are restrained: half smile - `mouthSmile*` about 0,2, flash - `browOuterUp*` rise about 0,4; share - limiters, the view is taken by the user. The hero doesn't listen to his face. NPC the head of the original, which says NPC with the head of the original, does not nod on the accents: the `speech_brows` rule is not anyone.
- **User's verdict (2026-11-12):** listener clip-on `listen-1` (PR #1227).  5 closed: eyes, eye gestures, eyebrows in tone and face of listener accepted; squint as a share of a smile went to the step 10, the exit of the eyes Audio2Face - a test after a step 10.

### 6. Lips by sounds

- **Voices NPC (Inworld TTS-2).** The server asks for phoneme and visa tags from TTS and transmits them in a line. This is a new version of the protocol: the number is first booked in the [`docs/protocol.md`](../../../docs/protocol.md#reserving-a-number).
- **`LipSync` receiver soundtrack.** Each vizem is turned on slightly earlier than the sound, at 60–80 ms, and flows into the neighboring one. The opening of the jaw remains behind the volume, then the scream and whisper differ.
- **No labels, volume, like this.** It's a voiceover of the original.
- **Player's voice** ([research](player-voice-face.md)). Now the hero’s lips do not move under him: the microphone writes the server, and the engine receives only the press of the conversation key ([step 0](test-head.md#the-heros-lips-when-the-player-speaks)). The server sends the volume of the player's voice, the hero's mouth goes through it.
- **First, check it out:**
  - does Inworld give phonemes to Russian speech;
  - how much does the tag increase the delay of the first phrase;
  - **Measuring words again, 2026-11-10 (v62, `ASYNC`):** the same three Russian lines in one voice, exactly 6 paid requests; connection is opened in advance by free request, the order with / without alternated.  6/6, 7/7 and 7/7 words matched (20/20). First sound labeled: 0,2361 / 0,2596 / 0,2371 c, median **0,2371 with**; without 0,2447 / 0,5241 / 0,2365 c median **0,2447 with** (difference −0,0076 c, below the threshold +0,05 c). The first word came via 0,1614 / 0,0950 / 0,0004 after the first sound ( **0,0950 with**), all words - via 0,3951 / 0,5240 / 0,3268 with (median **0,3951 with**). Word times are absolute; the tail of the marks occurs after the last PCM. Tags remain on by default; shutdown — `inworld:timestamps=false`. The phonomes and visemes were not checked by this measurement. Former `SYNC`: medians 0,5007 / 0,2568 c, +0,2439 c – replaced by asynchronous delivery.

  If there are no Russian phonemes, there is a spare way: a visaem by the letters of the line text, decomposed by the word marks.
- **Face is all sound** — [step 10](#10-face-in-full-sound-after-step-7): Audio2Face-3D, escape — LAM.  Inworld tags from this step remain the last backup for the mouth.

Acceptance: clip of the line with lip "m", "p", "b" and "y" in the frame. Server and protocol – performer on `agent-router`, mouth movement — Claude Opus.

### 7. Shaders of skin, eyes and hair

 Claude work: shaders - visual part.

- **Skin.** Bit "skin" in G buffer hints. Dispersion is the shared blurring of illuminated diffuse across the screen inside the skin mask, with profile: red further than blue. Light of the ears and nostrils against the light.

  Trap - wax skin: take the clip at the torch and in the day. First study: where in our delayed lighting to separate diffuse and glare.
- **Eyes.** Cornea with glare, iris with parallax, wet edge of the century, shadow membrane at the eyelids: without it, the eye glows.
  Study and method - [eye-shader.md](eye-shader.md) (2026-11-12): all in a delayed path patterned on hair, shadow of the eyelid counts `FaceRig` at the edge of the eyelids, without shell. Eyes lead to head, skin and hair flow – [pipeline NPC](../../../docs/npc-pipeline.md) (stream user decision 2026-11-12).
   1 (2026-11-12, [final](eye-shader.md#outcome-of-the-task-1-2026-11-12)): a feature of the `eye` material wet glare (F0 0,021, roughness from the ORM eye) shadow of the eyelids on the edge of the skin mesh (`LidShade` in `FaceRig`, `eyes.lid_shade` profile section), warm sclera and dark limb (`scripts/content/npc/eye_material.py`); switcher `JIVAT_EYE_SHADER=0`. Squirrels no longer glow at the torch and candle, under the upper eyelid the apple is darker. Under the midday sun there is no clear glare: the sun above the eyebrow, and the flat iris disc reflects the sky at the horizon - the glare of the sky will come with a corneal (dome task 2). Accepted by 2026-11-12 user on sheet and clips `eye-shader-1` (#1244); next is the 2 problem: the iris in the depth and the wet seam.
   2 (2026-11-12, [final](eye-shader.md#outcome-of-the-task-2-2026-11-12)): iris raised on the protein sphere, corneal dome (0,646 apple radius) - in normal and in the depth of the iris in the ORM of the eye (up to 2,95 mm), `main.frag` shifts the UV albedo along the refracted beam (`scripts/content/npc/eye_cornea.py`, export `--cornea`). The flare on the edge of the torch disk is gone, the iris moves under the dome as it waits. Accepted: the dome is not in geometry (the eyelids lie on the sphere of)protein, there is no glare of the sky at (noon the cornea looks at the horizon). The wet seam was postponed by the user's decision: the strip was read with its light, not with glare. Accepted by 2026-11-12 user on sheet and clips of `eye-shader-2` without strip (#1252). Eyes of 7 step closed; wet seam - later, smoothing the normal and roughness of the century.
- **Hair.** Hashed alpha cards under TAA. Anisotropic glare requires the direction of the strand, and in the G buffer it has no place. Study chooses between direction packaging and separate hair passage.
- **Wrinkles from the scales.** Later: forehead from `browInnerUp`, "crow's feet" from `eyeSquint`, nasolabial folds from a smile. For this, the weight must reach the pixel shader.

Acceptance: clips at three lights from [intent.md](intent.md#place) and measurement `perf.sh`.

### 8. Tail and helmets

-  glTF: `JOINTS_0`/`WEIGHTS_0`, matching to `HUMANS.MDH` by name and virtual bones for additional nodes. Moved out of step 1; before that skin is rejected. Skin will also need new bodies and armor.

- Tail – 2–3 virtual bones with spring on Jolt, collisions with neck and shoulders.
- Helmet-in-the-mix armor (`ARMOR_PAL_H`, `ARMOR_DJG_H`) hides hair and head tail. The helmet sign is placed in the armor manifest.

Acceptance: clip of running and turning from the back, clip in the helmet. It does Claude Opus.

### 9. Later: New heads NPC

 NPC ’s head and profile are loaded in the same way as the hero’s – by recording an instance in `characters.json` (2026-11-10, for the sake of facial gestures). This step is about many of those heads. If the new heads are many, many will be NPC:
- mixing goes into the computational passage GPU;
- levels of detail are needed;
- the shapes are divided between the heads of a topology MPFB;
- each NPC has its own profile.

The solution - after the pilot of the hero.

### 10. Face in full sound (after step 7)

 2026-11-05 user decision: Face by sound counts Audio2Face-3D v3.0, spare path — LAM Audio2Expression. Both models are tested on Russian speech, measurements and rollers - in the [audio2face.md](audio2face.md).

- ** `gothic-a2f` on `dev-ubuntu` – works with 2026-11-12** ([README](../../../a2f-service/README.md), `scripts/deploy-gpu.sh a2f`, `GOTHIC_A2F_URL`, port 47839). Inside SDK Audio2Face with TensorRT 10.13, two-edited CUDA 13 and gcc 15 (build note). The server calls it for each voiced line (#1263), the engine leads the face along the track (#1264).
  - Model v3.0, face Mark. The model loads once, cold start 1,5 s; lines take turns.
  -  CPU form solver, like `a2f-weights`: the weights match it to half a byte.  SDK solver on GPU is another method (ADMM, 4 iteration), it differs on average by 0,028, so switched off.  9 c is considered as 0,85 c, 3 c is considered as 0,3 c.
  -  30 frames per second are output, each second 60.
  - The emotion tag is from `mood` line, from the table from [emotion-test](audio2face.md#emotions-at-the-entrance-2026-11-09): `friendly` → joy `angry` → Anger, `hostile` → Anger with Disgust, `afraid` → Fear, `pain` → Pain. Labeled, the net moves its eyebrows, eyelids, cheeks and corners of the mouth under speech.
  - Unit user, 2–11 cores, as in other models. Video Memory - 1,66 GB.
- **Server.** The Inworld line sound first goes into service, then into the game along with the scale track. We'll wait for the whole line first Inworld it sends sound faster than real time and the delay increases 0,1–0,3 s. Submission of pieces with a window near 0,75 c is done only if the delay is noticeable. The player's voice from the microphone gives the hero's face: this closes the 6 step point about the hero's lips under the player's voice. New report of the protocol - with reservation of the number in [`docs/protocol.md`](../../../docs/protocol.md#reserving-a-number).
  - Made 2026-11-12 (server): [v63 `say_face`](../../../docs/protocol.md#face-by-sound-v63) protocol, `server/src/gothic_ai/face_track.py`,  `--a2f service|fake|off` ( `service` default address: decider host and 47839), emotion from `mood` on the settings table, waiting for the 1,0 track with + 0,2 with per second of sound, pause 30 with after unavailability. Without a track – quick reactions and lines `DIA_*`. Addition to the first phrase (TTS `fake`, Mac, medians 40 responses) `fake` +13 ms, +367 ms service, service response to 1,7 with sound - 318 ms. The feed in pieces was postponed to measurement with Inworld and clip. Player's voice separately.
  - The player's voice is [research 2026-11-13](player-voice-face.md): the Audio2Face stream lags behind 0,3–0,75 with the threshold of visibility 45–90 ms, so the hero's face under a live voice goes along the sound of the player in the engine (mouth on volume eyebrows in tone, ready-made layers), and the shape of the lips can later give a small causal network trained on the tracks Audio2Face.
  - Player Voice Delivery – 2026-11-13: v64 `ptt_audio`, PCM16 mono over 20 ms from the /WAV microphone parallel ASR; `--no-player-face` switch off. The bridge creates a silent live `LipSync::Track` hero, the time from the first piece with a 20 ms reserve is limited to the added sound; ready-made `VISEME` and `SpeechBrows` read `playedMs`. Stop/Cancel/Boot closes the track, game log counts chunks, duration and delivery median/p95. Checks: `test_voice.py`, `test_protocol.py`, `gothic-facerig-test`, e2e `m5e` (`scenarios/basics.py:m5e_talk`) — 7 checks, 0 failures (Ryzen, TTS/ASR/A2F `fake`). Delivery server → track: 174 piece / 3461 ms – median 16,74 ms, p95 31,49 ms; cancelled phrase 25 pieces / 500 ms – 15,54 / 28,91 ms; unknown `ptt_audio` — 0. Face view, adjustment and clip remain a separate task.
  - The hero's face to the player's voice — 2026-11-13, [step-up 1](player-voice-face.md#outcome-of-step-1-2026-11-13). The living track has its own level support (−16 dB): breathing to the first word does not open the mouth. Mouth faster (15 / 40 ms), clock goes down the earliest piece with 10 ms. Voice NPC next muffling microphone on 18 dB, eyebrow stress is searched for 80 ms syllable.  `player-voice-clip.bench` test bench with a head 3a on Mark forms: mouth lag behind sound in the server microphone - 29–31 ms in four phrases; pauses from 150 ms closed (`lip_open` ≤ 0,012); xardas' voice in the microphone on 12 dB quieter than the hero opened his mouth to 0,62, with a muted — 0. The mouthspan is the same as the recorded voice of the hero, the profile Mark did not rule. Clip outside git — `player-voice-1/`, waiting for user acceptance.
  - Head nod at speech - 2026-11-13, [analysis](player-voice-face.md#nod-of-the-head-2026-11-13): spring push (4,3° per frame, nod on each syllable) replaced by a smooth nod - minimal jerk down for 150 ms (in live voice for 120), back for 320, on a syllable louder than average at 1 dB, no more times in 800 ms; nod of the listener. On four phrases nods 7 instead 13step-by-step 1,6° instead 4,3°; clip `player-voice-2/`.
  - Speaker's nod off - 2026-11-13, user selection by clip of four `player-voice-3/` ([final](player-voice-face.md#nod-of-the-head-2026-11-13)): `Nod` 0, swaying remains, nod of the listener former. Punching from hand gestures on a recorded voice is a separate task.
  - End-to-end verification with this service, 2026-11-13: `SCENARIO=tts A2F=service scripts/ryzen.sh e2e` (TTS `fake`,  Ryzen, `gothic-a2f` on `dev-ubuntu`) — 2 checks, 0 failures; all 4 lines left with `say_face` (13–85 frames, `joy:0.6` and `anger:0.8`), the 0,07–0,26 c track was recorded, the line left via 0,07–0,26 with the first sound; bridge took all the tracks. Trap: on Ryzen, the service address is not taken from `.env` itself - without `GOTHIC_A2F_URL` in the environment (and without `DECIDER_URL`) `service` is turned off, the server writes `npc faces from voice: off`, and e2e passes without tracks. Before the run: `export GOTHIC_A2F_URL=…` from `.env`.
- **`FaceRig`.** New layer of "face by sound" with a scale track aligned to playback of sound.
  - Rules for weight transfer: `mouthClose` no more `jawOpen`, `mouthRoll*` ×0,5.
    The reason for breaking the lip is the meaning of `mouthClose`: in MPFB, it raises the lower lip by 37 mm  Mark, which is considered Audio2Face - on 1,3 mm. With Mark forms transferred to our head, the rule is not necessary ([facial expressions](face-shapes.md)).
  - `eyeLook*` they are thrown out of the path: the look remains behind the step 5.
  - `eyeBlink*` from the track - not blinking, but the level of the eyelids: with emotion it is held on 0,14–0,24 (anger, sadness, disgust). It remains as a level, and the blinks of `EyeBlink` lie on top, the sum is no more 1.
  - Facial gestures (doubt, grin, squeezed lips) and leaking feelings when lying - a separate layer on top of the track: [research](face-cues.md).
  - Mood (`S_*`) only falls on top of the track when there is no emotion in the track; otherwise the expression will double. After the line, `S_*` keeps its face still 2 s, as it is now. Without a track, the step path works 6.
- **Emergency path - LAM on CPU.** For players without a NVIDIA graphics card and in case the service is not available. The line in 9 c is counted as 0,3 c on four threads.
  - Gives mouth and jaw. Eyebrows, gaze and blink give our layers.
  - Random blinks of LAM cut off.
  - The sound is disassembled by English `wav2vec2`, so the lips on Russian sounds are taken by the clip.
  - Where it works: in the AI server, next to the game.  Mac also: the user allowed 2026-11-05, the exception is recorded in the [`AGENTS.md`](../../../AGENTS.md#where-models-run). If LAM is not available, the mouth will take the Inworld (tag step 6).
- **Voiceover of the original.** The sound is in the player's installation, the server can't see it. Weight tracks can be calculated in advance when importing the base, the same service. It's a separate solution, after the lines Inworld.

Acceptance - a close-up clip in the game:
-  Inworld line with lip "m", "p", "b" and "y", eyebrows in the stroke of speech, without lip failure;
- the same with the player's voice on the hero's face;
- measurement of delay of the first phrase and video memory `dev-ubuntu`.

Who does: service, server and protocol - performer `agent-router`;  `FaceRig` layer and translation rules — Claude Opus.

** `FaceRig` Layer – made by 2026-11-12, clip by `speech-face-1` accepted by user 2026-11-13** ("generally"; lip failure on MPFB forms remains to the Mark forms - with them removed 2026-11-13, below). Device and limitations - in [characterization](../../../docs/own-content-characters.md), section on face by sound.
- **Engine.** `SpeechFace` (`graphics/mesh/speechface.*`) plays a track by voice playback time, between frames linearly, with input 80 ms and departure 250 ms. The bridge takes `say_face` (v63, `ProtocolVersion` 63) and gives the track to the id speaker, in any order with the voice. The original voice takes a `<звук>.face.json` near or from the head `JIVAT_FACE_TRACKS`. Under the track silence `VISEME` and eyebrows `speech_brows`, the path with emotion – `S_*` and `T_HURT` from the `mood_faces`. Translation Rules – `speech_face` section of the profile. Disable switch — `JIVAT_SPEECH_FACE=0`.
- **Video tracks.** Four lines of the original Wine from VDF ([`a2f/face_track.py`](a2f/face_track.py) `wav`), `a2f-weights` v3.0 on `dev-ubuntu`,  Mark face: neutral - `DIA_Vino_SEEKWORK_05_04` and `DIA_Vino_PERM45UND6_05_03` (lipial "m, "p,"b" and "y"), `DIA_Vino_HALLO_05_02`, `DIA_Vino_PERM_05_04`; two last ones `anger=0.8`. Account - 0,7–1,2 with line 6,5–10,8 s.
- **clip** — outside git, `~/.local/share/gothic-ai/remaster/hero-head/speech-face-1/`: `clip.mp4` (became 64 s), `clip-off.mp4` (was, `JIVAT_SPEECH_FACE=0`, 42 s) `sheet.jpg`, `key.txt`, magazines and `face.csv` in `run/`,the paths in `tracks/`weights `weights/`. Scene - [`speech-face-clip.bench`](../../../scripts/bench/speech-face-clip.bench) without server, Ryzen, 1280×720, speed 99 %;  `hero-head-2` head in Wine with `speech_face` section from [`test-head.face.json`](mpfb/test-head.face.json). Build — [`a2f/speech_clip.py`](a2f/speech_clip.py).
- **What do you see.** On "m / p / b" lips are closed, in "was" in the same places the mouth with teeth is open. On the "y" lips are stretched out. Eyebrows walk with speech (`browInnerUp` to 0,26–0,28 at peaks of neutral lines). With `anger:0.8` eyebrows lowered (`browDown` to 0,8), face angry; `S_ANGRY`, set by the test bench on these lines, under the track goes out to 0,00 and returns after it. With a neutral track, `S_ANGRY` holds 1,00 on top of it. Morgania go: 4–5 on line.
- **Failure of the lip** ([`a2f/lip_gap_game.py`](a2f/lip_gap_game.py),  `face.csv` frame weight, full-layer shots, jaw almost closed – `jawOpen` < 0,15): neutral – 11,7 % of 515 frames, with anger – 7,6 % of 722, worst – −4,7 mm. Same lines outside the game on the same head: no rules - 28–48 %, with rules — 4–22 %.  9,6 % of [mimicry](face-shapes.md) (other lines) – same order. To −35…−40 mm, as without rules, the lip does not go away.
- **Price for CPU** (Ryzen, `rig_us`, median Speech)Frames: Mixing `FaceRig` — 263 μs with track (31 target with weight) vs. 213 μs of previous path (16 goals); track frame sampling - 0,05 µs (`gothic-facerig-test`).
- **Verification** — `gothic-facerig-test` (1675 check-up); 23 code breakdowns gave a red test, each a different check.
- **Staging the test bench.** In 15 cm, the near plane of `view clean` cut off the forehead of Wine, which test benchs above the hero and tilts its head towards it. Now the plane in 30 cm in front of the mouth, the camera just below the mouth, Wine to the left of the hero - the sun on the face.
- **Forms Mark — 2026-11-13** ([analysis](face-shapes.md#mark-shapes-in-play-2026-11-13)). Head Wine with shapes Mark and then the profile on the same clip is recalculated: lip by top 1,6 The percentage of the staff is neutral and 1,0 % with anger (was 11,7 and 7,6 %). Where Mark closes the lips, the head is closed, except for 5 frames from 155 with a 1,09–1,21 mm.  `speech_face` rules revised by measurement: `cap` and `mouthRoll*` ×0,5 removed, added `mouthClose` ×1,4. The form is put by the step `shapes` of the collector (`"shapes": "mark"` in the form `npc.json`). The video for "MPFB | Mark"is out git, `~/.local/share/gothic-ai/remaster/hero-head/mark-shapes-1/`.
- ** Mark forms, second circle — 2026-11-13** ([analysis](face-shapes.md#second-round-2026-11-13)). The eyelid limiter was upside down and held the skin of the apple in place. Now the eyelid slides across the apple, and the limiter doesn't move any of the tops. "Wide" opens the eye as Mark, the funnel has a smooth inner edge of the lips, the profile is symmetrical and matched across all zones. Wine: lip by top - 1,6 % neutral and 1,0 % with anger; where Mark closes lips, head is closed in all 154 frames, worst slit 0,98 mm. Roller — `~/.local/share/gothic-ai/remaster/hero-head/mark-shapes-2/`.
- ** Mark forms, third circle — 2026-11-13** ([analysis](face-shapes.md#third-circle-2026-11-13)). In the second round, smoothing the inside of the lips flattened the change in movement of the jaw from the lip to the vestibule, and the inside of the lower lip stood flap in front of the teeth. Now the inside of each lip goes behind the nearest outer skin of its lip, the lower teeth on the jaw are open; measurement — `shapes/lip_inside.py`. In the game of Wine, the lip behind the top is 1,6 and 1,0 %; where Mark closes the lips, 6 frames from 154 are ajared at 1,06–1,21 mm, as in the first round (0 in the second was the result of the same breakdown). Roller — `~/.local/share/gothic-ai/remaster/hero-head/mark-shapes-3/`. **Video accepted by the user 2026-11-13**, six frames above the threshold are accepted as is.

## Who does and what is seen

| Step | Executive | What do you see after |
|---|---|---|
| 0 | Claude | test head in Blender, clips of the original |
| 1–2 | performer `agent-router` | the hero's head in the game, still |
| 3–4 | Claude Opus | the hero blinks and changes expression, the mouth opens at volume |
| 5 | Claude Opus | eyes look at the interlocutor |
| 6 | server - by `agent-router`, mouth — Claude Opus | lipstick Inworld |
| 7 | Claude | skin, eyes and hair without "plastic" |
| 8 | Claude Opus | tail on the run, helmets |
| 10 | service and server - by `agent-router`, face layer — Claude Opus | the face is entirely sounded by Inworld voices and the player |

The steps 1 and 2 are independent of the head and can be taken while the Nameless is sculpted.  3–5 steps start on the test head of the step 0.

## Risks

- **Two paths of morphs in the engine**: old for `.MMB` and `FaceRig`. It's not a duty: the original heads stay until they're replaced. They only have a single entrance by name.
- **Forms after stretching on the form of the Nameless** you need to check on heavily changed places: eyebrows and cheekbones. Verification – rendering of all presets of the profile before export.
- **The price of CPU blending** it grows with the number of talking heads. While the head is new only in the hero, it is one head.
- **License of forms Mark.** Content Package or Build with Head on Mark carries the text NVIDIA Open Model License and `NOTICE` (user decision 2026-11-13, [facial expressions](face-shapes.md#solution-2026-11-09)). Without this, you don't give such a head away.
- **Video memory.** Audio2Face adds 1,66 GB to `dev-ubuntu` models that already occupy around 16 GB. The goal of "all on one PC from 16 GB" is moving away from this. LAM it is about 1,1 GB in GPU or is considered to be CPU.
- **Label delay Inworld.** If it is noticeable, the labels go asynchronously, and the first syllables of the mouth are taken by volume.
