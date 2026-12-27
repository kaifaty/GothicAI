# Substitution of the MOB model: shop and regular landing NPC

2026-10-20. The two final runs on Ryzen through `scripts/bench.sh` / `gq quick`,
one game at a time: GLB and the original, both exit 0. The shop has retained its place and direction;
NPC he sat down in the seat and stood in both runs. Difference in sitting posture — **0 cm / 0°**.

#20649 roundabout prop-survey = ZEN id 23479

## Conditions and identity of the object

Stand - [`own-mesh-mob.bench`](../../../scripts/bench/own-mesh-mob.bench), fresh
`NEWWORLD.ZEN`, 12:00, seed 73013, `MOVABLE_VOBS=0`, `NPC_CHARACTER_VIRTUAL=1`,
`GOTHIC_AI=0`, without HD textures and cache of fragments. Both games used a single binary
from engine-cache, source hash `02ba9d155525706ae8202d31e789ddd4f3ccfd5e9626d25ec507e0b6c1c78180`.

Direct reading of the original ZEN knitted20649 s `BENCH_NW_CITY_01.ASC`, ZEN id 23479
and position `(2981.984375, −120.9642639, −5630.73584)` cm. Nearest point —
`NW_CITY_HABOUR_BENCH_01`, distance 203,2793506 cm; it's the only one BENCH,
to whom this nearest point is assigned. Both `npc_character_seat_setup`
 `mob_cm` field coincides with the initial position with an error less than 0,001 cm.
Unchanged `mob_id=801` field – internal MOB index of the engine.

GLB it is taken from the unchanged `content-staging/mesh3d-bench-atlas/`: 552 triangle
and the DDS atlas from `materials.json`. A direct reading of JSON's GLB part revealed one material
`OWN_BENCH_CITY_WOOD`; three `OWN_BENCH_CITY_{WOOD,STONE,IRON}.TGA` records are available
in the index of materials, but GLB uses only WOOD. Stone and iron are seen as
atlas. The original 64 triangle and two materials. SHA-256 six files staging
before and after the check matched; the content directory has not changed.

## Numbers of two runs

| Parameter | GLB | Original |
|---|---|---|
| Catalogue of results in `.bench/own-mesh-mob/` | `glb-2` | `original-1` |
| Run ID launcher | `20261020T184357Z-95288` | `20261020T184453Z-96539` |
| Exit code | 0 | 0 |
| `mob_id` / starting-point ZEN id | 801 / 23479 | 801 / 23479 |
| `mob_cm`, cm | (2981.98438, −120.964264, −5630.73584) | (2981.98438, −120.964264, −5630.73584) |
| Socket `socket_cm`, see | (2943.49268, −23.5642624, −5542.74512) | (2943.49268, −23.5642624, −5542.74512) |
| Readiness of approach `ready` | true | true |
| NPC / `npc_id` | `BAU_904_BAUER` / 195 | `BAU_904_BAUER` / 195 |
| Sitting: `root_cm` and `visual_root_cm`, cm | (3002.80615, −116.514709, −5582.64062) | (3002.80615, −116.514709, −5582.64062) |
| Sitting: `yaw_deg` | −35.0092087° | −35.0092087° |
| Seat animation | `S_BENCH_S1` | `S_BENCH_S1` |
| Achieved `stateId≥1` of the selected MOB (`sat`) | true | true |
| Rise after exit (`standing`) / route success | true / true | true / true |
| After release: `root_cm`, cm | (2943.1936, −116.515038, −5543.03857) | (2943.1936, −116.515038, −5543.03857) |
| Time to complete standing from the beginning of the approach | 7234 ms | 7234 ms |
| Discoveries of the original `BENCH_NW_CITY_01.MDL` | 1 | 1 |
| `replaced` this is a `.MDL` look `mesh` | 1 | 0 |
| Loading errors / substitution of this store in the log | 0 | 0 |

Position and turn taken from the last `npc_character_motion_trace` before
`npc_character_snapshot` tagged `seated`; position also coincides with snapshot.
Difference of roots in X/Y/Z — `(0, 0, 0)` cm, length of difference - 0 cm; angle difference
turnover-adjusted — 0°. Both tolerances (1 cm and 1°) are met.

Landing is performed by regular `AI_GoToPoint` → `AI_UseMob("BENCH", 1)`, output —
`AI_UseMob("BENCH", -1)`. The test bench only sets `sat` when
`npc->interactive()==route.seat && route.seat->stateId()>=1` and interrupt the check,
if NPC chose another MOB. `standing` requires withdrawal from the interactive and
`isStanding()`. In both final `npc_character_route_end` all three flags
`success`, `sat`, `standing` equal `true`.

The GLB Census contains:

```json
{"name":"BENCH_NW_CITY_01.MDL","kind":"mesh","replacement":"meshes/mesh3d-bench-atlas/model.glb","opens":1}
```

There's no control over this substitution. The original `.MDL` remains in the section `files`
 `model`, the source of `Anims.vdf`, one discovery in each game
hierarchy. Start, approach, socket and start camera from setup event also matched.

## Pictures

The same cameras and lighting inside each pair. JPG 640×480, reduction
 JPEG encoding of the original game images. There's no hero in the empty frame.  GLB 's visible
two boards, stone pillars and iron brackets; direction and place
the wooden wall is the same as the original. NPC situate seat-plane,
spotless failure gap.

| GLB | Original |
|---|---|
| ![My own shop](glb-empty.jpg) | ![The original shop](original-empty.jpg) |
| ![NPC sits on his bench](glb-seated.jpg) | ![NPC sits on the original shop](original-seated.jpg) |

## Repeat and check

From the root worktree; launcher it copies the input content on Ryzen:

```bash
OUT="$(pwd)/.bench/own-mesh-mob/glb-2"
env -u GOTHIC_AI_URL BENCH_HOST=ryzen RYZEN_WORKTREE=mob-glb \
  RYZEN_CLEAN_IDLE_HOURS=0 RYZEN_LOCK_WAIT=1800 WORLD=NEWWORLD.ZEN \
  GOTHIC_AI=0 JIVAT_TEXTURES= JIVAT_FRACTURE= MOVABLE_VOBS=0 TIMEOUT=240 \
  JIVAT_CONTENT="$HOME/.local/share/gothic-ai/content-staging/mesh3d-bench-atlas" \
  JIVAT_CENSUS="$OUT/census.json" scripts/bench.sh own-mesh-mob "$OUT"

OUT="$(pwd)/.bench/own-mesh-mob/original-1"
env -u GOTHIC_AI_URL BENCH_HOST=ryzen RYZEN_WORKTREE=mob-glb \
  RYZEN_CLEAN_IDLE_HOURS=0 RYZEN_LOCK_WAIT=1800 WORLD=NEWWORLD.ZEN \
  GOTHIC_AI=0 JIVAT_TEXTURES= JIVAT_FRACTURE= MOVABLE_VOBS=0 TIMEOUT=240 \
  JIVAT_CONTENT= JIVAT_CENSUS="$OUT/census.json" \
  scripts/bench.sh own-mesh-mob "$OUT"
```

`check.sh` after rebatch: 14 Python tests, 4371 interference checks and 133 checks
material, exit 0. For the game stage, the engine code has not changed. First GLB run
the landing was completed, and then pauses were added after the delay
`shot` and large-camera. The comparison above uses two final runs of one
scripture; mechanical landing failures – 0 from 3 game launches.

Outside of the task: both logos report `INVISIBLE_VOBBOX.3DS`, two sounds, in the same way
entourage and two original spawnpoint guards; no mistakes about the shop.
