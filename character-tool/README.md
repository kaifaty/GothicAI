# character-tool

Offline tools for head, body, animations and facial expressions of the character Gothic. To install from the root of the repository, you need Python 3.10 or newer and active virtual environment.

The `character-tool/` directory can be copied separately. It has all the source and templates — normal files. Previous paths within `scripts/` and `reports/` use symbolic links. In checkout with `core.symlinks=false`, use the commands of the installed package.

```sh
python -m pip install './character-tool[authoring]'
character-tool --help
character-tool face --help
```

The `authoring` variant sets NumPy and Pillow for the head, body recording, movement and expression preparation.  `face wav`, `face json` and `body install` are sufficient `python -m pip install ./character-tool`. Same paths take `uv pip install`. To transfer, collect wheel with the `uv build --wheel ./character-tool` command and install the `.whl` file via pip or uv on another machine.

## The Speech Path

```sh
character-tool face wav /path/to/Gothic ./audio DIA_VINO_HALLO_05_02
a2f-weights diffusion /path/to/model.json 2 audio/DIA_VINO_HALLO_05_02.wav line.csv anger=0.8,disgust=0.3
character-tool face json line.csv DIA_VINO_HALLO_05_02.face.json --emotion anger:0.8,disgust:0.3
```

1. `wav` extract one or more cues from VDF speech in `Gothic/Data`. When names match, the last archive wins by sorting names. Need a `ffmpeg` in `PATH`. The result is mono WAV, PCM s16, 16 kHz.
2. `a2f-weights` — A separate program for a machine with Audio2Face SDK, CUDA, TensorRT and a local model. The path to the source and `CMakeLists.txt` of the installed packet prints `python -c 'from importlib.resources import files; print(files("character_tool.face") / "native")'`. Connect this folder via `add_subdirectory(<путь> a2f-weights)` in the SDK build with `audio2x` and `AudioFile::AudioFile` targets, then execute `cmake --build <сборка-SDK> --target a2f-weights`. The first argument of the program is `regression` or `diffusion`.  Mark uses an identifier in v3.0  2. The last argument sets emotions on the whole line, by default it is neutral.
3. `json` standard Python. The input CSV string contains the sample number at 16 kHz, 52 skin weight ARKit in order of solver and, if present, language weight. In output JSON, the `shapes` field sets the order of the 52 channels, `fps` is equal to 30,  `data` contains frames in a row in base64, per byte per channel. Weights interpolated at `i/30` moments with. The `--emotion` key retains the transferred tag with values from 0 to 1. Engine reads `<имя звука>.face.json` from track catalog.

## Expression data

```sh
character-tool face cues ./cue-tracks --seed 2026
character-tool face leak-table ./weights > leaks.json
```

Both teams use both NumPy. `cues` records a set of gesture tracks, blinks and breakthroughs of emotions in `a/*.csv` and `b/*.csv`, their markup in `plan.json` and the key to the key to the key `answers.txt`. The author's set consists of six lines — `inworld_hero`, `inworld_xardas`, `orig_hero`, `orig_sylvio`, `orig_biff`, `player_mic`. Relatively `~/.local/share/gothic-ai` sound `face-sources/clips/<реплика>.wav`neutral weights of `remaster/hero-head/face-shapes-2/weights/<реплика>.v3.csv`, emotionally `remaster/hero-head/{emotions-1,cues-1}/weights/<реплика>.<эмоция>.csv`.

`leak-table` writes to stdout JSON for the `leaks` section of the head profile. In the specified folder you need `<реплика>.<эмоция>.csv` for three lines (`orig_hero`, `orig_biff`, `inworld_xardas`) and six states (`neutral`, `anger`, `fear`, `disgust`, `joy`, `pain`). The command is reading from the default `~/.local/share/gothic-ai/remaster/hero-head/emotions-1/weights`.

## Head, body and movement

The `GOTHIC_AI_DATA` variable defines the root of the external data for the head collector and `face cues` commands and `face leak-table`. By default, it's `~/.local/share/gothic-ai`.

`character-tool body --help`  `character-tool anim --help` lists the operations. Blender runs without a window via `BLENDER` or `blender` command from `PATH`. For the body, it needs a profile with the MPFB 2 extension enabled, its base grid, targets and rigs `game_engine`. Enter this profile in `BLENDER_USER_RESOURCES` and in `models`, the catalog of imported database records Gothic.

```sh
export BLENDER_USER_RESOURCES="$HOME/.local/share/gothic-ai/mpfb/blender"
mpfb_data="$BLENDER_USER_RESOURCES/extensions/.user/user_default/mpfb/data"
skin_png="$mpfb_data/skins/middleage_caucasian_male/middleage_lightskinned_male_diffuse.png"
models=/path/to/base/models
run="$PWD/run"

RIG=1 character-tool body create "$run" "$models/HUMANS.MDH.json"
character-tool body outfit "$run/body.blend" "$run" trousers,boots,vest,belt,flap,bracers,guards
character-tool body export "$run/outfit.blend" "$run" "$models/HUMANS.MDH.json"
character-tool body write "$run" "$models/HUMANS.MDH.json" "$models/HUM_BODY_NAKED0.MDM.json" "$skin_png" ./staged
character-tool body install ./staged ./test-content
```

For a dressed hero, ask `RIG=1` when `create`. The step creates `body.blend` and saves the choice of riga in the `landmarks.json`. In `outfit`, the list of parts is transmitted by one argument in order of assembly, by default it is `trousers,boots`. Isa `outfit.blend` step `export` part-written NPZ ryg `rig.json`.  `write` steps collect MDM/MDH records, rig tables and materials in `staged`. The last argument is to specify the color of the neck, for example `'#8a604a'`. When installed, `--dry` shows changes, and `--models-only` uses pre-prepared materials from the target directory.

### Pipeline of bodies of a new generation (NVIDIA SOMA-X + Tripo 3.5)

For assembly of high polygon bodies and clothing on 110-bone  `HUM_RIG_SOMA` (33 twist Bones + Dual-Quaternion Skinning in Jivat) modules are used `character_tool.body.soma.*`. Prerequisites: Assets NVIDIA SOMA-X (`Apache 2.0`: `SOMA_neutral.npz`, `SOMA_template_rig.usda`, `SOMA_procedural_transforms.json`) in `~/.local/share/gothic-ai/soma-x/assets/`,  Tripo 3.5 (`naked/model.glb`, `outfit/model.glb`), Blender 5.x base cache (`HUMANS.MDH.json`, `HUM_BODY_NAKED0.MDM.json`).

```sh
# 1.  SOMA-X PCA fit + hand posture + application of proportion (archetype default gothic_male_hero)
PYTHONPATH=character-tool/src uv run --with numpy --with scipy --with trimesh --with pillow \
  python3 -m character_tool.body.soma.soma_fit \
  --naked ~/.local/share/gothic-ai/soma-x/hero-body-tripo/naked/model.glb \
  --outfit ~/.local/share/gothic-ai/soma-x/hero-body-tripo/outfit_v9/model.glb \
  --out ~/.local/share/gothic-ai/soma-x/hero-run-1 --archetype gothic_male_hero

# 2. Extraction of clothing by cylindrical axes of hands, retopology (~40k s.), transfer raw-weights and 4K Cycles bake
blender -b --python character-tool/src/character_tool/body/soma/soma_blender_bake.py -- \
  ~/.local/share/gothic-ai/soma-x/hero-run-1 --tex-size 4096 --outfit-tris 40000

# 3. Smart weight transfer of clothes + auto-lock metal + hierarchical top-4 + 6-posterous DQS-Audit/flex + export MDM/MDH/DDS
PYTHONPATH=character-tool/src uv run --with numpy --with pillow --with scipy \
  python3 -m character_tool.body.soma.soma_export \
  --run ~/.local/share/gothic-ai/soma-x/hero-run-1 \
  --mdh "$JIVAT_BASE/models/HUMANS.MDH.json" \
  --orig-mdm "$JIVAT_BASE/models/HUM_BODY_NAKED0.MDM.json" \
  --head-skin ~/.local/share/gothic-ai/content/materials/head/skin.dds \
  --out ~/.local/share/gothic-ai/soma-x/hero-run-1/staged --archetype gothic_male_hero

# 4. Installation in isolated test content (active content is not touched)
character-tool body install ~/.local/share/gothic-ai/soma-x/hero-run-1/staged ./test-content
```

Keys: `--archetype gothic_male_hero|gothic_male_standard|gothic_male_heavy|none`, `--skip-skin-bake`, `--reuse-outfit` (recalculates raw weight and skin cut on top of the saved grid and 4K cards), `--skip-dds`, `--no-auto-tuck`; in the `JIVAT_SKIN_DQS=0` engine, it returns LBS. Detailed description and journal - in [piple-body](../reports/content/2026-12-07-body-pipeline-research/README.md#how-it-works-now).

| Team team | Programme and data |
|---|---|
| `character-tool head ./recipe --work ./work --content ./out` | `head --help` shows the parameters of the `head/build_head.py`. The collector reads `npc.json`, species sheets and dense models. He needs him Blender/MPFBindividually Python-environment MPFB and MediaPipe and `texpack`. Output includes `head.glb`, `head.face.json`, `head.frame.json`, `head.groom` and materials. |
| `character-tool anim retarget motion.npz ./models/HUMANS.MDH.json ./walk.MAN.json --name S_WALK` | Transfers SOMA clip to Gothic skeleton and writes MAN recording with buffer. `anim retarget --help` shows all `retarget_soma.py` parameters, including entry and exit frequencies, reference posture and clavicle mode. |
| `character-tool anim info ./clip.MAN.json` | Python  NumPy starts `anim/gothic_anim.py` and reads MAN with its binary buffer. |
| `character-tool anim preview ./rig.json` | Blender launcher `anim/blender/gothic_rig.py`. The configuration specifies the `models` directory, the names `skeleton` and `body`, the list of `anims` clips and the output of `blend` or `render`. |

### Head recipe

Put in `recipe/npc.json` the names of two sheets (face and left profile on each) and ready-made dense mixes. Relative paths are counted from the recipe catalog.

```json
{
  "name": "pilot",
  "instance": "PC_HERO",
  "sheet": "full.png",
  "bald": "bald.png",
  "mesh": {"full": "full.npz", "bald": "bald.npz"}
}
```

```sh
character-tool head ./recipe --list --work ./work --content ./out
character-tool head ./recipe --work ./work --content ./out
```

Steps save intermediate files in `work` and check them the next time you run them. `--only export` repeats export from finished intermediate files. The result is recorded in `out/characters/hero/` and `out/materials/`. For each recipe, use your output catalogue. The current exporter records the head index for the `PC_HERO`.

The collector reads the imported game base from `JIVAT_BASE_CACHE` and the original source from `GOTHIC_AI_DATA`, including `mpfb/work/probe.blend`. Program paths and models can be specified via `BLENDER`, `BLENDER_USER_RESOURCES`, `MPFB_PYTHON`, `MEDIAPIPE_PYTHON`, `FACE_LANDMARKER`, and `TEXPACK`. To transfer Mark forms, add `"shapes": "mark"` and provide external data Mark.  Pixal3D launch source and DDS packer are included in the distribution. [Building texpack](src/character_tool/backends/texpack/BUILD.md)
