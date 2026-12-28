---
name: own-animations
description: Select, refine and test Kimodo clips for BIP01 in GothicAI, including 1H variants and fix_layer.py edits. Use the X-SOMA architecture for new locomotion and parkour.
---

# Your own motion animations

Contrast [motion-layer](../../../docs/movement-architecture.md) and the record that the engine plays. The scripts of this skill read `HUMANS.MDH` (BIP01). Apply them only to those records.

- New locomotion and parkour used X-SOMA. Out-of-fight skid `T_ROLL_FORWARD` enters `traversal_xsoma.parkourclips`. Build — [locomatch_db.py](../../../scripts/locomatch_db.py) `build-traversal --roll-forward <образец.npz> --out <черновик>/traversal_xsoma.parkourclips`. For the test, point `JIVAT_PARKOUR_DIR=<черновик>`. Testing - [scripture Traversal](../../../scripts/bench/xsoma-parkour-traversal.bench), take `roll-forward`.
- For migrated `AnimationSolver` clips (Layer 2B), export directly to native `HUM_RIG_SOMA.MDH` sidecars without `BIP01` retargeting via `scripts/content/anim/xsoma_export.py` (accepts Kimodo `somaskel77`/`somaskel30` `.npz` and BVH, supports `--warp`, `--trim`, `--fps`, `--mirror`, `--mask upper_body --mask-root Spine1`, `.json`/`.glb`) and pack into `<content>/animations/xsoma/` via `scripts/content/anim/xsoma_pack.py` (`--base-models <base>/content/models --strict-keys`, `--remove` for rollback). Measure and diff Khorinis migration coverage via `scripts/bench/xsoma-anim-coverage.bench` + `scripts/xsoma_anim_coverage.py --humans-only [--compare BEFORE AFTER]`. Editing a `BIP01` backup will not take effect on `HUM_RIG_SOMA` actors when an `animations/xsoma/*.json` sidecar is present.

## Choice of task

Before work, read the "User Solutions" and the section of the move in [journal](../../../reports/Свои%20анимации%20для%20боя.md). Formats and conventions of the skeleton - in [README tool](../../../scripts/content/anim/README.md).

- **Evaluation** — start with [visualization](../move-principles/SKILL.md) and step 3. For a video without source, specify the visible phases and timecodes. To edit, you need a user-confirmed list of flaws on numbered frames. New findings to offer separately.
- **Selection of options** — stepping-step 1–3. The beginner (`HUMANS`), fighter (`HUMANS_1HST1`) and master (`HUMANS_1HST2`) have the same stroke name in different layers of the model, the same path, duration and window of invulnerability. There's a difference in pace and upswing. Even a beginner has to roll over in a rollover. The corrected move is left to the master.
- **Conclusion** — `finish.py` step 2–6. Keep the initial movement Kimodo. `--warp` changes time, `fix_layer.py` changes poses only in confirmed windows with smooth entry and exit. The script checks the immutability of the rest of the frames. MotionBricks generates another movement and is excluded for fine-tuning.
- **Acceptance** — the user evaluates the game video "was | became" (step 7).

## Wherever there is

| What | Location |
|---|---|
|  Kimodo generation: folders of moves, keys, run | `scripts/content/anim/kimodo_moves.py`, `run_kimodo.sh` (README) |
| Kimodo and ready-made sample sets | `dev-ubuntu:~/gothic-ai/kimodo/<набор>/` (`dodge-st0`, `dodge-st2`, `dodge1`, `dist`, `v2`, `pilot1`, `pilot2`, …): `stance.json` and `<ход>/out/out_NN.npz`. Copy `rsync -a` into a draft before measuring.  `v2` does not have `stance.json`: write `{"stance": "HUMANS-S_1HRUN.MAN"}` |
| Loop on key postures of the finished loop (2026-11-10 user decision: walking, then running - in poses Gothic) | `scripts/content/anim/loop_keys.py --clip HUMANS-S_WALKL.MAN --keys 2,4,8` → `kimodo_moves.py` → `run_kimodo.sh`; cut `loop_cycle.py --period`. The request with words gives the passer-by, the actor gives himself;  Gothic poses hold posture and hands. Walking enough 4 keys per cycle, running need 6 (`--keys 6`): with 4, the pelvis jumps twice as high as that of Gothic, no matter how the keys stand.  Gothic is another `--symmetric`: its left and right step are different (the body leans back and leans forward once in a cycle, the chest is unfolded), the keys copy this one into one |
| Live actor recordings 100STYLE (CC BY 4.0): 100 walking and running styles, BVH 60 frames/s | depository `anim/100style/100STYLE.zip`; translation: `scripts/content/anim/bvh_to_soma.py --straighten 2.5`, then as a sample Kimodo (`retarget_soma.py --src-fps 60`). The actor walks slowly (0,8–1,1 m / s) and in circles: take the segments with the least turn, raise the pace no more than a quarter |
| Transfer, refinement, layer of edits, packaging | `scripts/content/anim/`: `retarget_soma.py`, `finish.py`, `fix_layer.py`, `content_pack.py`, `blender/gothic_rig.py` |
| Scripts of this skill | `.agents/skills/own-animations/scripts/`, table |
| Models of the base |  `models` is the same database that it uses `scripts/bench.sh` (`base: cache …`) |
| Game content Mac | `~/.local/share/gothic-ai/content/models/` |
| Records, sheets, rollers, measurements | storage `/Volumes/shared/gothic-ai/anim/<дата>-<задача>/` with `README.md`. Gothic body footage and `.blend` are original content, not in git  |

Skill scripts run from the root of the repository. If the script is drawing (Pillow), run it through `uv run -q --with pillow python`.

| Script | What it does |
|---|---|
| `scan_moves.py` | transfers all samples of one move from sets to `BIP01` and measures: path, turn, flight, turn of the pelvis, speed, squat, hands on the ground |
| `diverse.py` | from suitable samples chooses the most unlike move in the game: poses for normalized time, the choice of the most distant |
| `finish_levels.py` | brings the sample for 1H levels, as brought to the game set of deviations: level stand, `--ref-below` master, `--clear-sword`, ends; `--warp` phased |
| `envelope.py`, `timeline.py` | stroke envelope (t10/50/80/95 % path, low, upside down, peak) and phase through frame: hence keys `--warp` |
| `defects.py` | measured list of flaws in one record |
| `scan.py` | frame-by-frame table: pelvis, step, turn of hips, head above the pelvis, lowest parts, point; bone jerks, quick ends, feet near the ground |
| `worldturn.py`, `feet.py`, `d2.py` | flip-flop; foot and knees by frame; joint-twisting |
| `blender_sheet.py` | frame sheets from Blender with numbers and time, side, front and three-quarter, with a blade |
| `tile.py`, `strip.py`, `cmpstrip.py` | render-sheet; frame-line a.b; pre/after "stripes" |
| `variants_bench.py`, `compose_variants.py` | test bench "option next to the move in the game" and a roller-grid of options |
| `levels_bench.py`, `take_sheet.py`, `compose_ba.py` | three-level; play-list; the video was " \| became a" |
| `gait_cues.py` | loop running or walking against men's and women's Gothic running: pelvic span, feet apart, wrist bending, elbow hand, hand height, knee in mach, foot lift, body tilt, chest, neck and head |
| `transfer_cues.py` | what changes the transfer to `BIP01`: the Kimodo pattern versus the same frames after `retarget_soma.py` (and after late steps) - knee and elbow fold, feet and hands from the pelvis, tilt. The eyes have `scripts/content/anim/blender/soma_view.py` (Kimodo on their body) `gothic_rig.py` |
| `walk_cues.py` | walking loop on the signs of a weighty gait: pace and frames per step, legs apart, hand from the body, pelvis and body movement sideways, up and down, turning hips and shoulders and their opposite approach |
| `gait_defects.py` | **race on every loop and every transition before shooting:** 17 signs with a limit near the standard (`--ref Gothic=…`, for hinges `--loop`): sock under the floor and above the floor, swinging the sole, foot is moving up and out the leg before staging, knee back, knee and joint jerk, hard back knee, straight hand, soaring hand, seam |
| `stance_cues.py` | stand in place against the Gothic `S_RUN` stand: (posture foot, weight, knees, hands, elbows, inclinations of the chest, neck)and head, how much movement (pelvis, chest, shoulders, head, hands and) flaws walking (of the ankle and sock, seam) |
| `trans_cues.py` | transition between the counter and the loop (start, stop): time and path when the root rose, the divergence of postures and steps at both ends, where the feet stand and how many slide, socks under the floor, the inclination of the body |
| `scripts/content/anim/knee_floor.py` | the pass, not the freeze, but his report says whether the knee bends backwards: the smallest fold of the `BIP01` chain before and after, how many frames are raised, how much the foot has moved |
| `posture_cues.py` | posture in running, starting and stopping against the rack: pelvic height, tilt of the body, knee on the stage and on the support, elbow bending, where the brushes walk; `--series` — staffed. The hat is a standard of people and that was rejected as "high and straight" |

## How the engine plays the move

- **Name of move.** `MeleeDodge::animationName` it is assembled from the prefix of the rack, the form and the direction `T_1H` + `DASH`, `ROLL` or `ROLLHEAVY` + `B`, `L`, `R` or `F`. The type depends on the armor: light - jerk, medium - roll, heavy - heavy roll. Heavy forward with the battering ram on, a ram plays, a heavy roll forward - only a spare one.
- **Invulnerability.** Window of invulnerability engine holds its, MS from the beginning: snatch 40–360, roll 40–470, heavy 40–390 (`Jivat/common/game/meleedodge.cpp`). The course lies on the ground and flips inside this window.
- **Stand teams:**
  - `melee-shadow weapon 1h` sword-leading 2;
  - `stats 1h <n> talent 0|1|2` level-up;
  - `ani player T_X` playback;
  - `animinfo S_1HRUN T_X` printer;
  - `slowmo 3` — slow-motion.

  Stands are shot on Mac (`BENCH_HOST=local`), one game at a time: `until ! pgrep -x Gothic2Notr >/dev/null; do sleep 5; done`.

## Scheme

Below are the variables:

```sh
B="<base>/models"
S=.agents/skills/own-animations/scripts
W="<черновик>/<задача>"
```

**0. A new kind of move - first study** (`AGENTS.md`): A standard with numbers, as others do, that the engine and tools can do. Bottom line - section in the report.

**1. Source.** New move generate Kimodo over README: `kimodo_moves.py` → `rsync` on `dev-ubuntu` → `run_kimodo.sh`. If you need options, first look at the samples already made: there are hundreds of them.

```sh
python3 $S/scan_moves.py $B $W fwd '^(roll_forward|forward_\d+m_\d+)$' $W/kimodo/dodge-st0 $W/kimodo/dodge-st2 …
python3 $S/diverse.py $B $W/scan-fwd.json dodge-st2-roll_forward-00 6 --path 2.6,3.4
python3 $S/finish_levels.py $W/src/HUMANS-T_<TAG>.MAN.json $B $W/prev/FA --name T_VARFA --levels master --warp "0:0,<s>:1.12"
python3 $S/variants_bench.py $W/picks.txt $W/var.bench
```

Next steps:
1. Pack the preview into a copy of the content - a step 5.
2. Take down the `variants_bench.py` booth with `TIMEOUT=900`.
3. Gather a net: `uv run -q --with pillow python $S/compose_variants.py …`.
4. **Sign each option on the Blender sheet from the side**, not the little cells of the game.
5. Show the user the video and layout by level.

**2. Phase-rate refining.** The following references refer to the squashing. Find the source phases: `timeline.py`, `envelope.py`. Put the `--warp` keys in phases: end of squat, flip, landing, lift. Don't stretch evenly.
- **Start.** About 0,20 s to 10 % of the path, speed in the first frame to 1,5 m / s.
- **Peak.** The turn is not faster than the moves taken, the peak is not higher than 6,6 m / s. Give the time to the coup from the squat and from the calm at the end.
- **envelope.** Length, path and window of invulnerability – as with other options. The `finish.py` path leads to the game.
- **Pull from the rack.** If the start gives a jerk from the rack, not the pace, stretch the wagon: `--fade 0.24,0.2`.

```sh
python3 $S/finish_levels.py <src> $B $W/out-raw --name T_1HROLLF --levels novice --warp "0:0,0.12:0.20,0.48:0.68,0.76:0.92,1.08:1.12"
```

**3. Staffing list and flaw list.**

```sh
uv run -q --with pillow python $S/blender_sheet.py $B $W/sheet-novice "перекат вперёд, новичок, до правок" $W/out-raw/HUMANS-T_1HROLLF.MAN.json
python3 $S/defects.py $B $W/out-raw/HUMANS-T_1HROLLF.MAN.json $B/HUMANS-S_1HRUN.MAN.json
python3 $S/scan.py $B $W/out-raw/HUMANS-T_1HROLLF.MAN.json $B/HUMANS-S_1HRUN.MAN.json
```

- View each frame sideways and in three-quarters. Count the numbers where the eye sees the strange.
- Pass the list of skills [`move-principles`](../move-principles/SKILL.md): swing, weight, arcs, dogon, rhythm, silhouette. The number of flaws does not tell if the move looks good. Add "each" no to the table marked "view".
- The user received sheets reduced to 2400 px (`sips -Z 2400`), and table: No | flaw | frames | measurement | editing.
- Separately listed that you do not touch as a form of movement: for example, a leg thrown up on a dive.
- Wait for confirmation.

**4. Editing.** Time is ruled by `--warp` keys (2 step again), poses - edit file. Its format is described in the cap `fix_layer.py`.

```json
{"stance": "HUMANS-S_1HRUN", "fixes": [
 {"kind": "calm", "bone": "BIP01 NECK", "window": [7, 9, 11, 13], "sigma": 1.5},
 {"kind": "keep", "bones": ["BIP01 R CLAVICLE"], "window": [6, 8, 12, 14]},
 {"kind": "step", "limb": "R leg", "from": 17, "to": 21, "lift": 6, "joint_clear": 3},
 {"kind": "soles", "window": [0, 0, 999, 999], "clear": 3}]}
```

```sh
python3 scripts/content/anim/fix_layer.py $B $W/out-raw/HUMANS-T_1HROLLF.MAN.json $W/fixes-novice.json $W/out/HUMANS-T_1HROLLF.MAN.json
```

After each edit, run `defects.py` again: the edit should not give birth to a new flaw, especially a blade in the ground or in the leg. When the numbers are clean, remove the sheet after editing.

**5. Shooting in play.**
1. In a new draft, create a copy of models with the same index location `content/models/models.json`. Perform `mkdir -p "$W/content" && cp -R ~/.local/share/gothic-ai/content/models "$W/content/"`.
2. For each model, a package `{"model": "HUMANS", "script": "HUMANS.MSB", "animations": [{"file": "/abs/HUMANS-T_1HROLLF.MAN.json"}]}`. Pack: `python3 scripts/content/anim/content_pack.py $W/content $W/pack-HUMANS.json`, check `cmp` records `.bin`.
3. Scenario: `python3 $S/levels_bench.py T_1HROLLF $W/look.bench` (for sideways moves — `--side`).
4. Two runs, "was" with the game's content and "became" with a copy:

```sh
TIMEOUT=900 WORLD=NEWWORLD.ZEN BENCH_HOST=local JIVAT_CONTENT=$HOME/.local/share/gothic-ai/content scripts/bench.sh $W/look.bench $W/bench-old
TIMEOUT=900 WORLD=NEWWORLD.ZEN BENCH_HOST=local JIVAT_CONTENT=$W/content scripts/bench.sh $W/look.bench $W/bench-new
```

**6. View and video.**
- Each take is viewed by frames: `take_sheet.py` with step 0,08 s For blade and stop — `--crop 280:300:260:140 --tile 168,180 --start <с>`.
- Watch `anim pop` in `report.md` test bench: jump pose on the transition to the test bench and back.
- Collect a roller: `compose_ba.py <bench-old> <bench-new> labels.json <abs out.mp4>`.
- Came the video (up to 30 MB, otherwise compress) and the table "was → became" for each level. Separately write what is not corrected.

**7. Acceptance.**
1. Record the user's decision according to the shown version. When instructed to install the accepted version, pack entries in `~/.local/share/gothic-ai/content` and check `cmp`. Use the working version to check and take into account the working version [asset-manifest](../asset-manifest/SKILL.md).
2. Add to the report the section of the move: list, edits, table of measurements, which is not corrected, user words with date. Add the solution "to the User Solutions".
3. Put the records, edit lists, sheets and rollers on the vault with `README.md`.
4. If you are tasked with delivering code and report to `main`, follow [rules PR](../gothic-pr-review/SKILL.md).

## Flaws: How to find and how to rule

| Flaw | You can see | Change |
|---|---|---|
| Start from the spot by jerk (g-overload), a coup for 2 frame | `defects.py`:  f0→1, acceleration per 0,24 s; `envelope.py` | time: `--warp` by phase |
| Starting from the sling from the sling | head and sharpness 20–50 cm per frame in 1–2 frames at a flat source | `--fade 0.24,0.2` |
| The foot is on the ground | `defects.py` "sliding", `feet.py` | `step` from the frame where the foot stands, to the frame where it stands; `lift` 6–10 cm |
| Sock in the ground | "under the floor: TOE0" | `soles` full-time, `clear` 3 |
| Knee or elbow underground | "under the floor: CALF/FOREARM" | `joint_clear` at `step`, `lift`, `tuck`; `lift` with `cm 0` raises the elbow without shifting the hand |
| Leg's out straight | sheet | `tuck` |
| The foot is twisting on the ground | sheet, `feet.py` | `lift` turn-round |
| Bone twitching | `worldturn.py`: flip-flopping | `calm` |
| The blade jumps from one side of the body to the other | turning the hand with the sword 150–180° per frame, the point of 100 + cm per frame | `hold`: hand holds the frame pose relative to the chest |
| The right of the neck or chest moved his hand with a sword | blade lower than before the edit | `keep`  `BIP01 R CLAVICLE` (and `L`) on the same window |
| Knee after step hits blade | `defects.py` "closest to the body" < 0 | `rot` `BIP01 R UPPERARM`, `space: model`, 8–10° window-light |
| Step gave birth to knee jump | "bone turns > 60°: CALF" window-side | slide the edges of the step window into the frame |
| Sock in the ground at the sheer (foot squat on toes) | `feet.py`: foot on 20–30 cm, sock under the floor | `lift` entire foot, `soles` only on frames where the foot is not steep |
| The foot slams on top of the wheel or roller coaster | `worldturn.py --bones "BIP01 R FOOT"` 60–80° per frame, `d2.py` sock 40–55 cm | `calm` foot, sigma 2,5 |
| Head reels when the body itself turns to 30–37° per frame | `worldturn.py` head-on 10–15° faster `SPINE2` | `calm` neck and head, sigma 2,5, window wider per frame, `keep` of both collarbone |
| The back foot after the knee turns into a rack in place | end of turn: ankle stands, sock sweeps 13–30 cm per frame; the direction of the foot (toe to ankle) for 2–3 frame changes to 150–180° | `step` on 6 frames from the last frame, where the foot lies, the height of 16–22 cm: at 6–8 cm the sock passes in 7–9 cm above the ground |
| Smoothing the hand with the sword lowered the blade | "blade lowest" lessened 0 |  `calm` window is already, `lift` hand with sword on 8 cm on the same window |
| Body goes to the floor as it rolls over its shoulder | According to the frames relative to the sex: shoulder and elbow below the floor on 10–13 cm, the accepted rolls are not lower −6 | `raise`  12–16 cm (only root height, same path); hand on the ground return `lift` to the hand with negative `cm` and `joint_clear 3` |
| Running reads like a woman's: brushes hang, pelvis swings up and down | `gait_cues.py`: wrist flexion, pelvic swing, elbow hand against male and female running Gothic (`HUMANS_BABE`) | `wrist` with `max` 10; `pelvis` with `roll` 0,5; looped — `"loop": true` |
| Running is a light jock, heel low | knee in mach 81–104°, foot on 22–35 cm;  Gothic 129° and 62 cm | `rot` tibia, axis `[0, 1, 0]`, `local`, 28–32° on the mach window: from the sock to the top of the mach and back to the lower leg removal |
| Head "pitting" on the run | head tilt in the world over 10° cycle and up to 4° per frame;  Gothic 6° and 1,6° per frame | `steady`  `BIP01 NECK` and `BIP01 HEAD`, `share` 0,4, and `keep` of both clavicles |
| Runner slouched, head ahead of chest | `gait_cues.py`: tilt forward of chest, neck and head axis against the Gothic `S_RUN` strut ( −8,6° chest, +11,4° neck, head 0°) | `rot` each vertebra, neck and head around the transverse axis (`space: model`), to the shape of the waist-tilted rack; collarbone — `keep` |
| The knee arches backwards at the end of the transfer and at the setting of the leg, on the new body clicks (walking Kimodo) |  `knee_floor.py`: `least_before` less than 10° at 13,5° in anchor position; walking Kimodo 0,6° | `knee_floor.py --loop` on the loop, before `run_style.py`; the foot is moved no more than by 0,6 cm |
| "He pulls his sock like a" (stride Kimodo) | `gait_defects.py`: the sock above the floor at the end of the transfer of 15 cm and the foot is uprooted on 28° at 5 cm and 7° y Gothic | `move` back and down (`by` 0, −4, −6) and `rot` foots at the end of transfer window |
| "The feet dangle, fall through the surface" | `gait_defects.py`: sock under the floor 2 cm, above the floor 2 cm, the sole is swinging on 12° (y Gothic 6°) | `tread` all the time while the foot is on the ground |
| The end of the stop step diverges from the counter on 10 cm, the foot reaches | `trans_cues.py`: `end pose` 10 cm with the support foot fixed | `trans_clip.py --plant`: body comes to foot |
| Stand's not breathing | `stance_cues.py`: the period of breast inclination is equal to the length of the loop, not 3–5 s | `breath`: 2 loop-in 6 s, `chest` 1,5–2,5, `shoulders` 0,7–1,2; the game is played with a weak 1,5 and 0,7 |
| The average pose of the sample rack left the Gothic (rack socks, elbows, twisted hand) | `stance_cues.py` against `S_RUN`; jumping-off | `loop_idle.py --onto`: posture Gothic |

## Guidelines for progress made

They're limiters, not targets.

| Mera | Accepted rollovers |
|---|---|
| Duration | 1,12–1,20 s (was 0,88: compression gave 10–11 g) |
| Speed in the first frame | 0,4–1,5 m/s |
| Acceleration in the first 0,24 s | up to 3,6 g |
| Peak pelvic speed | 4,6–6,6 m/s |
| Turning the pelvis over the frame | up to 40° |
| Turning the head off the frame | up to 40°; fighter-wheel 41° |
| Sock, knee, elbow, hand | over the floor, sock through `soles` at 3 cm |
| Blade | not lower than 5 cm above the flat floor and not in the body; in the test environment the ground is uneven, 7 cm the fighter touched the slope |
| Foot on the ground | up to 6–8 cm per frame, in the first frame of the step to 9 |
| The jump of the pose in the game on the transition | 15–31 cm; the original 18–21 bounce, the master back 48 |
| Heavy rolls | 1,4 s, 2,2 m;  0,39 s (end of invulnerability) 16–31 % path; peak 2,3–3,8 m/s; leap 1,6 g |

## Grabbley

- **The blade lies along the −X slot `ZS_RIGHTHAND`.**  `.glb` bags are reflected by X, they do not take the axis: with the +X axis, the 2026-11-02 blade went underground to 74 cm, and no one saw this. Blade is on every flaw list: 2026-11-04 rookie list measured only feet, knees and hands and missed scrolling sword.
- **Both clavicles are attached to `BIP01 NECK`.** The neck is straightened with both hands, so put it together `keep`.
- **The shoulders of skeletons are different and at rest.** The shoulder joint in Gothic in the 9° stand in front of the clavicle root  Kimodo is behind 15°, MPFB is behind 2°. The transfer copy the direction of the bones, so before 2026-11-12, the Gothic postures reduced the Kimodo shoulders to the chest, and its free run came on `BIP01` with the shoulders set back. Now `retarget_soma.py` transfers the collarbone "from rest to rest" in both directions (`--clavicles copy` - old transfer). The move made earlier, when reworked, will give other shoulders.
- **Local bone twist exaggerates jerk,** if the child is turning the parent. The neck of a newcomer local 98° per frame, at the head in the world — 65°. Judith `worldturn.py`.
- **`--clear-sword` looks for a clean pose in each frame separately.** At the bottom of the coup, he can sling the blade to the other side off-screen. `calm` then he took the blade on 40 cm into the ground, helped `hold`.
- **`step` legs while knee is on the ground,** turns the plane of the knee: the master’s hip turned forward on 131° per frame. Step such a foot only after the knee has risen, and the `soles` of this foot on the frames on the knee do not let.
- **The `HUMANS_1HST2-S_1HRUN` Master's Stand Does Not Write Right Foot.** Therefore, the master `--ref-below`, and the floor - on the socks, which the rack writes: `common.floor_of`, as in `fix_layer.py`.
- **Kimodo keeps socks outstretched.** The key of the 2026-11-01 set rack gave the socks down on the 79–89°, and in the middle of the move the socks go to the floor. Healing `soles`.
- **Time compression creates overload and a tilt on the knee.** Stretching in phases and checking the peak with the accepted moves.
- **Signature of the option - only on the Blender sheet on the side.** The C variant of rolling forward, signed "low rollercoaster", turned out to be a jump in a slide on the back: the pelvis is never higher than the head. This was found only at the step of the list, and the choice of the master had to be returned to the user.
- **`soles` hops on a steep foot.** The edit tilts the foot around its axis forward, and at the sheer foot this axis changes the sign from frame to frame: the sock jumped on 30 cm per frame (newcomer to the right, 2026-11-04).
- **`joint_clear` the knee that is on the ground, tears the leg.** Knee plane rotates in one frame: thigh and tibia 60° per frame. While the knee is on the ground, put `lift` or `step` without `joint_clear`.
- **One move - one test bench, levels by increase.** The test bench "left and right in a row" removed the beginner to the right immediately after the master, and the beginner played the master's record: the master's overlay remained after the master's `stats 1h 10 talent 0`. No reason found; A separate check showed that lowering the level of the lining removes. Check the `animinfo` line of each take: `tr` and `hips … at frames` of the new variant are different from the old one.
- **`scripts/bench.sh` default kills the game through 300 s.** Stands of options and levels - c `TIMEOUT=900`.
- **ffmpeg concat reads relative paths from the list file.** In `compose_*.py`, transmit the output in an absolute way.
- **Don’t look for small edits by blindly selecting.** After the second unaccepted circle on one element - analysis of the cause (`AGENTS.md`). Step can drive the knee into the blade, smoothing the neck - lower the sword: after each edit, measure everything again.
