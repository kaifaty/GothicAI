# Test head and base clips

2026-11-05, step 0 [engine-plan](engine-plan.md). The test head is needed to make the engine (1–5 steps) while the nameless one is sculpted. This is the MPFB head: the middle face and skin of MPFB, not a hero.

## Test head

[`mpfb/export_test_head.py`](mpfb/export_test_head.py) collect GLB sampled MPFB (`probe.blend` from [`mpfb/probe_head.py`](mpfb/probe_head.py)):

```sh
BLENDER_USER_RESOURCES=~/.local/share/gothic-ai/mpfb/blender \
  blender -b ~/.local/share/gothic-ai/mpfb/work/probe.blend -P export_test_head.py -- ~/.local/share/gothic-ai/content-tests/hero-head
```

What's going on:

- `characters/hero/test-head.glb`, 6,3 MB: nodes `face`, `brows`, `lashes`, `teeth`, `tongue`, `eye_L`, `eye_R`. Parts and numbers:

  | Part part | Tops | Triangles | form |
  |---|---|---|---|
  | `face` | 4 158 | 8 260 | 67 |
  | `brows` | 124 | 192 | 24 |
  | `lashes` | 250 | 368 | 27 |
  | `teeth` | 3 868 | 7 120 | 12 |
  | `tongue` | 226 | 448 | 13 |
  | `eye_L`, `eye_R` | by 532 | by 1 020 | 0 |

  Facial shapes – 15 mouth shapes Meta and 52  ARKit. Each form stores shifts of positions and normals, names are written in `mesh.extras.targetNames`.
- `characters/characters.json` — `{"PC_HERO": {"head": "hero/test-head.glb", "face": "hero/test-head.face.json"}}`.
- `characters/hero/test-head.face.json` — face profile, copy [`mpfb/test-head.face.json`](mpfb/test-head.face.json). It has old animation names (`S_*`, `R_EYESBLINK`, `T_*`, `VISEME`) translated into ARKit weights and visas. Time taken from `HUM_HEAD_PONY.MMB` morphs: layer, input and output, frame time. The faces are slightly different. The view of each animation checks `render_test_head.py` with a profile of the third argument.
- `materials/materials.json`  `materials/test-head/*.dds` is the MPFB (CC0) albedo packed `scripts/hd/texpack.cpp`.  `OWN_TEST_HEAD_SKIN`, `EYE`, `BROWS`, `LASHES` (alpha test), `TEETH`, `TONGUE`.

 `content-tests/` directory is separate: the head does not enter the game’s working content until it is explicitly connected through the game `JIVAT_CONTENT`.

**The forms are transferred to all parts.** MPFB it does this by itself (`FaceService.interpolate_targets`) by binding parts to the auxiliary geometry of the body. Therefore:
- `jawOpen` lowering the lower teeth and tongue;
- `eyeBlink*` closes the eyelashes with the centuries;
- brow shapes move the browm mix.

Parts that the form does not touch, it is not obtained: in the eyebrows 24 form, not form 67.

**Situation.** The head is in the original `BIP01 HEAD` bone system: x upwards, y across, z forwards. The axles are translated so that the engine loader (`gltfmesh.cpp`: X mirrors, meters are translated into centimeters) returns them to their place.

The head of the original is about 1,18 times larger than the real one in height and width. Therefore, the test head is enlarged 1,16 times: so it fills the volume of the old one, and the neck is trimmed along its seam. We will choose our hero proportion by the clip in the game.

![Test head and head of the original (red grid): face and profile](test-head-align.jpg)

 [`mpfb/render_test_head.py`](mpfb/render_test_head.py): downloads the GLB itself back and puts the forms on all parts at once.

![Top left to right: neutral face, jawOpen, blinking, smile; bottom: eyebrows up, viseme_U, look up, "distrust"](test-head-shapes.jpg)

![Profile. Upstairs: S_NEUTRAL, S_FRIENDLY, S_ANGRY, S_HOSTILE, S_FRIGHTENED, T_HURT; bottom: T_EAT, VISEME 0, 5, 10, 15, S_EYESCLOSED](test-head-profile.jpg)

What the test head doesn't have:
- **Eyes don't turn.** `eyeLookUp` he lifts only his eyelids, the apples turn a step 5.
- **Teeth are heavy**: 7 120 triangle. For the hero's head, they're easy.
- **No hair, no beard, no tail.**

## Basic clips

Stand script [`scripts/bench/hero-head.bench`](../../../scripts/bench/hero-head.bench):
- the hero’s face is large: peace and blink, five moods of the AI bridge, the voiced player line in dialogue with Xardas;
- back-run.

The same clips are then shot with a new head and compared by a pair of "original | is ours".

```sh
TEMPEST_WINDOW_SIZE=1920x1080 BENCH_HOST=ryzen scripts/bench.sh scripts/bench/hero-head.bench <каталог>
```

The clips of the original were shot by 2026-11-05 on Ryzen and lie outside git `~/.local/share/gothic-ai/remaster/hero-head/baseline-1/`: `quiet`, `friendly`, `angry`, `hostile`, `frightened`, `hurt`, `speak`, `behind`.

![Original: peace, anger, fear (top row, frame in a second); dialog line, running from the back](baseline-original.jpg)

## The hero's lips when the player speaks

Code-checked: **hero's lips don't move.**

Microphone writes server (`ptt_start` and `ptt_stop` in `aibridge.cpp`), sound does not reach the engine. So the hero doesn't have a path `LipSync`. His voiced lines of the hero from the dialogues of the game move his mouth at the volume, like the one in the game NPC.

To move the mouth under the player’s voice, the server must send the player’s voice volume, for example, according to the value at 10 ms, according to the source `LipSync::Track`. This is part of the 6 plan's step.
