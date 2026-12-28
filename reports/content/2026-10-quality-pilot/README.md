# Materials Quality Pilot, Step 2

20 october 2026. **Comparison is ready, sets and templates are waiting for user acceptance.** Seven B and seven C received, 11 built-in image_gen (290,259 s) calls performed, maximum two attempts on material; no third attempt.  B numerical criteria pass **4/7** completely: boards, steps and two materials without known periods. Three refusals saved with reasons below. This is not a acceptance of all seven materials.

 `house` — **NW_CITY_BODENDIELEN_01.TGA**, the list has not changed. The beam above the waypoint at home is the first to cross triangle 23 / patch 43 texture Y=547,91027832,normal [0,−1,0]. Coordinates and camera recorded in [scenario](../../../scripts/content/quality-pilot.bench).

## What's the comparison

- **Original** — A blank catalogue substitution, only a game.
- **A** — unchanged city-3.
- **B** — new [pilot-pattern](../../../docs/content-style.md#pilot-pattern), numbers and scale from [step-plan 1](../2026-10-pilot-measures/scale-plan.csv), narrow CPU docking of permitted axes, channel correction of middle color.
- **C** — save B → Marigold IID Lighting v1-1  dev-ubuntu: A correction of the middle color. Both normal/ORM cards are obtained by the same CPU filter.

Two sets are in `~/.local/share/gothic-ai/content-staging/pilot-b/` and `pilot-c/`. In each 58 record, only seven pilots have been replaced. **51  153 DDS on the set coincide with the city-3**; city-3, work content and Jivat source codes have not changed. The current engine of this worktree is assembled in its folder for shooting Ryzen; all four games have one binary and one script. The strict census here refers to seven target materials, does not close the previous problem of other ways to download city-3 from a separate source PR #307.

## Part size, direction and color B

Full numbers: [scale-b.csv](scale-b.csv). Dimensions - estimation by UV median; the test is based on **spectral period**, not on the promised number of stones in the Prompt. Comparison below - with `planned_detail_*_metres`; the unknown axis does not create a limit.

| Materials | scale | Plan U/V, m | Measuring U/V, m | Direction: objective → B | Result |
|---|---:|---|---|---|---|
| ROOF_01 | 3,16228 | 2,72580 / 0,90860 | no peak / 0,30287 | U → U | failure: U not confirmed, V −66,7% |
| PFLASTERSTEIN_01 | 3,2 | 0,375 / 0,375 | 0,18750 / 0,12500 | none → none | refusal: U −50%, V −66,7% |
| BODENDIELEN_01 | 2 | — / 1,08620 | — / 1,08620 | U → U | famous V |
| ROOF_INSIDE_01 | 1 | 2,44899 / 0,36735 | 2,44899 / 0,22959 | U → none | failure: V −37,5%, direction not confirmed |
| WALL_03 | 1 | — / — | — / — | none → none | colour; physical size is not confirmed without purpose |
| HARBOUR_STAIRS_01 | 1 | — / 0,62205 | — / 0,62205 | U → U | famous V |
| HAFENKAI_BODEN_01 | 2,00127 | — / — | — / — | none → none | colour; physical size is not confirmed without purpose |

ROOF_01 it shows the limitation of the plan itself: one detail of the plan U has k=1which the general meter excludes as a large field. Manual count was not substituted instead of measurement. Visible three V courses give stronger harmonics k=9; in addition, the attempt of 2 became like a wide board, losing a separate shingle. The paving shows 5×5 stones, but the meter selects harmonics k=10/15. This is a divergence of semantic number and spectrum; ±15% cannot be declared. The interior roof has three supports, but the model drew around 16 rows instead of 20 and lost its measured direction. Repeating with the exact number in the prompt did not correct this.

ROOF_INSIDE it's made up of three square modules 681² with  253–254 px overlap on the **1536×681**: origins x=0/428/855, pole-point x=256/768/1280horizontal shifts and minimum cuts of floors. Anisotropic stretching of the initial modules **1,0 ≤1,25**; after the composition – one resemblance in square UV storage 1024². The correct proportions of the composition did not automatically provide the correct details.

The middle color is gone **7/7 B and 7/7 C**. Maximum error of average linear RGB: **A 0,04701835 → B 0,00100800 → C 0,00062952**, threshold 0,005. It's a midpoint PNG; DDS compression by this number is not certified.

## Light detector A/B/C

Complete 21 table of the row, including plane directions, edge strength, SHA and color: [lighting-abc.csv](lighting-abc.csv). E — maximum one-sided band, LF - the spread of blurred log brightness, P - the amplitude of the plane. Flag - a viewing signal: pigment, construction and dirt can also work.

| Materials | E A/B/C | LF A/B/C | P A/B/C | Flag A/B/C |
|---|---|---|---|---|
| ROOF_01 | 0,1147 / 0,2029 / 0,0045 | 0,0659 / 0,0626 / 0,0656 | 0,0430 / 0,0016 / 0,0409 | yes/yes/no |
| PFLASTERSTEIN_01 | 0,0596 / 0,0231 / 0,0380 | 0,0808 / 0,0486 / 0,0617 | 0,0739 / 0,0078 / 0,0459 | no yes/no |
| BODENDIELEN_01 | 0,0288 / 0,0342 / 0,0166 | 0,2044 / 0,0620 / 0,0875 | 0,2392 / 0,0479 / 0,0798 | no no / no |
| ROOF_INSIDE_01 | 0,0477 / 0,0343 / 0,0197 | 0,0802 / 0,0673 / 0,0629 | 0,0782 / 0,0363 / 0,0425 | yes/no/no/no/no/no/no/no/ |
| WALL_03 | 0,1155 / 0,0525 / 0,0711 | 1,2034 / 1,1711 / 1,0440 | 0,3271 / 0,2950 / 0,3344 | yes yes |
| HARBOUR_STAIRS_01 | 0,0639 / 0,1566 / 0,0139 | 0,1453 / 0,0639 / 0,0550 | 0,1008 / 0,0132 / 0,0320 | yes/yes/no |
| HAFENKAI_BODEN_01 | 0,0983 / 0,0284 / 0,0094 | 0,2101 / 0,1160 / 0,1162 | 0,1974 / 0,0162 / 0,0265 | yes/no/no/no/no/no/no/no/ |

Total flags **5/7 A, 4/7 B, 1/7 C**. The new pump did not eliminate the light: E at the roof and steps of B increased. IID significantly reduces their one-sided dimming, but can simultaneously erase useful seams.

## Game comparisons and sheets

In each picture, left to right: **original / city-3 / B / C**. All shots are shot on Ryzen via gq, 12:00, the same cameras and settings. Four games exit 0; each gave a 7 frame and a completed script.  7/7 target originals and 0 replacements are open;  A/B/C — 7/7 target substitutions, 0 of their originals, 58 content records. Total **28 staff**, seven comparisons 3072×476.

| Point | What's being tested | Comparison |
|---|---|---|
| Roof | ROOF_01 | [roof.jpg](roof.jpg) |
| Upper quarter | PFLASTERSTEIN_01 | [upper.jpg](upper.jpg) |
| Ceiling house | BODENDIELEN_01 | [house.jpg](house.jpg) |
| Interior | ROOF_INSIDE_01 | [interior.jpg](interior.jpg) |
| facade | WALL_03 | [facade.jpg](facade.jpg) |
| Port port | HAFENKAI_BODEN_01 | [quay.jpg](quay.jpg) |
| Steps | HARBOUR_STAIRS_01 | [stairs.jpg](stairs.jpg) |

[Sheet of seven materials A/B/C](materials-abc.jpg) and [repeat 2×2](materials-abc-repeat-2x2.jpg). It's our albedo; original textures were not transmitted to the generator.

According to game frames, the color correction brings the facade and embankment closer to the original, and B corrects the direction of the ceiling boards. At the same time, individual boards and shingles are read weaker; the bridge became large and regular. C smooths the flow of the facade, strengthens the yellow-green seams of the embankment; on the steps excessively smoothes the structure. In a dark interior, the difference in B/C is small. There is no overall visual winner: you need to take IID materially.

## Sources, consumption and reproduction

[Generation costs](generation-cost.csv): two-time ROOF_01, PFLASTERSTEIN_01, BODENDIELEN_01, ROOF_INSIDE_01; one-on-one WALL_03, STAIRS_01, HAFENKAI_BODEN_01. The second is chosen where they are, the first is the rest. **11 call-up 14**, 290,259 waiting-in; cost in money, internal model and seed instrument not disclosed. All exact prompts, selected attempts, SHA, processing parameters and paths are in [14 draft](../../../data/content/quality-pilot.jsonl).

The original 11 PNG imagegen and seven PNG IID bytes are in the `~/.local/share/gothic-ai/content-sources/quality-pilot/`; backup  dev-ubuntu checked **18/18**. Prepared B, raw IID, JSONL models and original PNG game models `~/.local/share/gothic-ai/quality-pilot/`.  PNG B/C cards - in `content-staging/quality-pilot-sources/`. Large source and DDS outside git.

Marigold: fixed revision of `08c3930bb641abf786ba44ce92547507ebefbc16`, fp16, DDIM, 4 step, ensemble 1, resolution 768, match_input_resolution, seed 20261020. Download 4,791 s; seven images of 9,547 s, peak 3863,5 MiB allocated / 5010 MiB reserved. Before launch 5144 MiB, after stopping only gothic-gemma — 12525 MiB. Stop window **09:35:43–09:36:02 UTC, 19 with**; trap restore service. After warming up all four services active, Gemma HTTP 200, GPU again 5144 MiB free. Decider and the rest of the services didn't stop. SHA  B inputs and IID outputs are checked when build.

```bash
raw="$HOME/.local/share/gothic-ai/content-sources/quality-pilot"
run="$HOME/.local/share/gothic-ai/quality-pilot"
uv run --no-project --with numpy --with pillow --with scipy python scripts/content/quality_pilot.py prepare --input-dir "$raw" --prepared-dir "$run/prepared-b"
#  dev-ubuntu: marigold_iid.py gets seven prepared-b PNG;
# his JSON-line stdout persist marigold.jsonlThe conclusions are copied back.
# build it requires non-existent pilot-b/pilot-c (for repetition, new --staging-parent).
uv run --no-project --with numpy --with pillow --with scipy python scripts/content/quality_pilot.py build --input-dir "$raw" --prepared-dir "$run/prepared-b" --marigold-dir "$run/marigold-output" --marigold-log "$run/marigold.jsonl"
scripts/content/backup-sources.sh --registry data/content/quality-pilot.jsonl
scripts/content/capture-quality-pilot.sh --prepare
# Alternately: original, city-3, pilot-b, pilot-c.
scripts/content/capture-quality-pilot.sh --capture pilot-b "$run/captures"
scripts/content/capture-quality-pilot.sh --compose "$run/captures" reports/content/2026-10-quality-pilot
```

Checks: **484 passed  26,37 with** (`pytest scripts/content/`); `map_textures.py check` — 71 line;  `registry.py check --source-root` — 188 recipes / 238 source; separate pilot register with maps — 14 / 18; backup — 18 PNG on dev-ubuntu; bash syntax and Python compile — exit 0. Full server regression was not triggered: the overall game/conversation code was not changed.

**What's working:** accurate correction of the middle color, direction of ceiling boards, six rows of steps, physical composition of the panel without stretching, IID to remove part of one-way strips. **What's not confirmed:** universality of the new prompt, the connection of a given semantic count with the spectral period, the preservation of details after the IID. The next choice is to accept the user from these seven comparisons; automatic inclusion and translation of the template in the rule is not.
