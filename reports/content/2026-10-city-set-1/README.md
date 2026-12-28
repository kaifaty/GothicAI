# The first set of Khorinis — city-1

Ready **36 material** for all `include` [table](../../../data/content/city-materials.csv) strings, new sheet and 10 pairs "was → became". The set remains `draft` in `~/.local/share/gothic-ai/content-staging/city-1/`: `materials/materials.json` + 108 DDS. The `~/.local/share/gothic-ai/content` working directory has not changed; viewing and Including – for the User.

## Materials

![Sheet: repeat 2×2, normal, oblique light; signatures - texture and class](materials.jpg)

FLUX.1-schnell, audit `741f7c3ce8b383c54771c7003378a50191e9efe9`, Apache-2.0; 1024², 4  guidance 0, NF4, circular padding – as in [comparison](../2026-10-material-bakeoff/README.md). Input – only text from [grammar](../../../docs/content-style.md) and tables, the sid – on behalf of texture and attempt number. The original pixels were not transmitted to the generator.

After user edits, **11 material** is regenerated: three soils, all six `plaster`, a stone curb and a boardwalk harbour wall.  CSV corrects five states with position;  include/exclude classes, scales and solutions are retained. The rest of **25** is saturation restriction only applied albedo; previous seats, prompts and other maps are saved.

Brightness outside the class range is brought to its middle by a common multiplier. After that, the average HSV S in pixels is limited to **0,30**,  `roof_tiles` — **0,40**, by a general shift of linear RGB to gray of the same brightness. All right 36 chosen PNG both limitations. Cards - their filter, roughness in the class range, metallicity 0; scale CSV.

 **74 try**, of which **29 new**: for nine materials used all three new attempts, two was enough for one. All the seeds, recipes, maps and amendments - in [register](../../../data/content/registry.jsonl). After the limit left the best available options with a mark `best_available`:

| Materials | Remaining work |
|---|---|
| `NW_CITY_DIRTYGROUND_WEG_03.TGA` | The wide cracks in places resemble paving |
| `NW_CITY_INSIDEWALL_13.TGA`, `NW_CITY_RICH_WALL_01.TGA` | Large plaster spots |
| `NW_CITY_WALL_03.TGA`, `NW_CITY_WALL_04.TGA`, `NW_CITY_WALL_05.TGA` | Large spots and chips are noticeable when repeated |

Candidate with drawn letters rejected. By the decision of the user, the best options are left after the limit without stopping work.

## In game

[Scenario](../../../scripts/content/city.bench) retains the starting point of the "city" from `rf.bench` and adds the market, harbor, upper quarter and Zuris house. Noon and 23:00, the same camera and save; original on the left, set on the right. JPG reduced to 768×432 by half a pair, the color did not improve.

| Point | 12:00 | 23:00 |
|---|---|---|
| City, by the stairs to the top quarter | [It was](city.jpg) | [It was](city_night.jpg) |
| Market Square | [It was](market.jpg) | [It was](market_night.jpg) |
| harbor | [It was](harbour.jpg) | [It was](harbour_night.jpg) |
| Upper quarter | [It was](upper.jpg) | [It was](upper_night.jpg) |
| Inside the house | [It was](house.jpg) | [It was](house_night.jpg) |

Ryzen,  `gq` **62636d4288f1**: Two games ended with 0, **15 staff**, no booth errors; 128 c without set and 214 with set. All 10 pairs viewed, house shot from inside. Census `JIVAT_CENSUS`: without a set - **0 substitution / 36 of Open Originals**, with a set — **36 substitution / 0 of Open Originals**.  `-C.TEX` Archival Names and Ways to DDS Set. Before the game, a clear blank index is used, with a set of `JIVAT_CONTENT` on its separate copy. Local pair assembly was continued from ready-made PNG after editing the read shell file; there were no repeat Ryzen games.

**Mac, M1 Pro:** free at launch, waiting for the slot is not required. Method of initial render measurement: 6 with warm-up and 20 with play time between markers, FPS = presented frames / real time;  960×540 window points, Retina 1920×1080, RelWithDebInfo with `JIVAT_ENABLE_FRAME_PROFILE=ON`.

| | FPS | Staffing | Real window | Playing window |
|---|---:|---:|---:|---:|
| No set | **55,74** | 292 | 5,238 s | 19,967 s |
| With a set | **54,14** | 280 | 5,171 s | 19,967 s |

Difference in **−1,60 FPS (−2,87%)** in a single pair of runs. It's a FPS fixed test bench, not a live game.  Mac: 36 Substitute/ 0 Originals, Profile Overflow 0. First launch without profiler repeated; window check corrected for playing time. In both Mac logs, one OpenAL message about an unavailable audio device when the sound is turned off, the games ended with the code 0.

Sources, censuses and profiles - outside git, in `~/.local/share/gothic-ai/content-staging/city-1-captures/`.

## Time and checks

The amount of generation and filter of all 74 attempts is **654,537 with**, of which the new 29 — 259,048 s, without loading the model and waiting for machines.  dev-ubuntu was used only for the `~/gothic-ai/materials/`.  `gothic-gemma` 19 stop windows October 2026, UTC, before successful port check:

| Stopping | Running | Port checked | Window |
|---|---|---|---:|
| 08:43:30 | 08:49:32 | 08:49:38 | 368 s |
| 08:51:50 | 08:53:19 | 08:53:26 | 96 s |
| 09:02:18 | 09:03:15 | 09:03:21 | 63 s |
| 09:24:15 | 09:26:27 | 09:26:34 | 139 s |
| 09:29:39 | 09:32:52 | 09:32:58 | 199 s |

Totally city-1 **865 s (14 min 25 s)**; with the previous windows of materials - **1498 with**, less than the limit of 3600 s Before each stop, the game was checked Mac. `gothic-decider`, ASR and TTS didn't stop. After each window, services are restored and the port is checked; after the last four units are active. The token was only transmitted by FLUX and was not printed.

- `uv run --no-project --with pytest --with numpy --with pillow --with scipy python -m pytest scripts/content/test_*.py -q` — **170 passed**.
- `registry.py check` — **86 record**, including 36 of urban `draft`; `map_textures.py check` — **71 line: 36 include, 35 exclude**,  72,30% coverage.
- Selected **216 PNG 1024²**, **108 DDS + materials.json**; 36 names and scales match the table. Pressing negative Z normals: 0 pixels in all selected materials.
- `capture-city.sh --check` passed for both series Ryzen; `--check-fps` verify both Mac profiles with real frames and windows. `bash -n` both runners passed.
- Mac-the binary is assembled from this worktree: first the 1208 steps, then the 223 step with the profiler enabled, exit 0. The engine, shaders and `server/` source codes have not changed.

The following sets are made by the same pipeline from CSV and the Bible: `generate.py prepare`, `run-materials.sh city`, packaging and shooting. Commands and rules of repeated series - in [description](../../../docs/own-content.md#how-it-works-now).
