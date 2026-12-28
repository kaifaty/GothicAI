# Working content set and remaster pipeline

Connecting working content, source base, resource accounting and remaster order. Summary - in the section ["How it works now"](own-content.md#how-it-works-now).

## Work Content and Original Base

- **Working content** with 2026-10-22 (user decision) lies on Mac in `~/.local/share/gothic-ai/content`, set `working-4`:
  - roofing `roofs-8`;
  - tree of the city `timber-7` (carving of the board of the stables by eights);
  - walls, window and pediment of port huts and beam of farms `hut-10`;
  - port-barrel.

  The game and launcher take it without it `JIVAT_CONTENT`. The set collects `building_set.py compose`, puts `building_set.py enable`, the composition is recorded in `enabled.json`. You can turn off in two ways: `JIVAT_CONTENT=` or remove from the `materials/` directory and `meshes/`. On Ryzen, the directory is not filled by default: it is read by benches and e2e. The personal setup receives the same set in `~/.local/share/gothic-ai/play-content` with `scripts/ryzen-play.sh install|update`The launcher passes it to the game through `JIVAT_CONTENT`.
- The basic content of the game is original: the world, sets of objects, cameras, light, static mixes and textures are read from a mandatory database imported from `.VDF` and the game’s content `_work`; characters, animations, sound and scripts - still from archives through ZenKit ([P8b](asset-migration.md#how-it-works-now)). Your materials and meds are connected by separate indexes of the content catalog described below. Logic, dialogs and objects – Daedalus scripts from `GOTHIC.DAT` and others `.DAT`.
- HD-character textures (`scripts/hd-textures.sh`, `JIVAT_TEXTURES`) replace textures by name, but are made with the originals’ upscale, that is, derivatives. This is a transitional path: it will not be in his game.
- Original voices of actors are cloned for play (only user decision 2026-10-27); shorts remain on invented voices ([current behavior TTS](MVP.md#how-it-works-now)). Vanilla lines of scripts sound original voiceover.

## Accounting and limitations

- Session Census: `JIVAT_CENSUS=<путь к json>` records open original files by type, source and number of discoveries, separately HD-substitution; JSON is stored at the output and Marvin `census`, summary — `python3 scripts/content-census.py <json...>`; for Ryzen, set the absolute path inside the `BENCH_HOST=ryzen scripts/bench.sh smoke <out>` (output directory no variable counting off).

Restrictions Now: Without Gothic 2 installed, the game won't start.

### Remaster pipeline

With 2026-10-21, buildings and sets of items are remade according to [pipeline](remaster-pipeline.md), skill `remaster`:
- original design sheet with atomic preservation checklist;
- concept and Concept, Textures as Concept Editing;
- `building_set.py`: color on materials, set on top of the basic;
- couples "Original | Ours" in the Game;
-  `remaster-reviewer` reviewer in pure context, blind and in two orders of magnitude;
- user-decision.

Assets lie in `reports/content/remaster/<ассет>/`, their source `image_gen` c C2PA and dev-ubuntu. First Assets:
- house by market - standard of calibration;
- port-hut - set `hut-1`.

With 2026-10-21, everything that was done before – `city-1`…`city-4`, pilots, `house-2`, market items – is remade along the pipeline line. Order and layout of 78 textures for assets - in [turn-up](remaster-pipeline.md#rework-queue). New sets are assembled on the basis of the original and connected by a team `building_set.py compose`.

[Rejected defaults](remaster-defaults.md) renewed after each refusal.

### Home by the Market: Concept and Textures

[Accepted concept and textures](../reports/content/2026-10-market-house-concept/README.md#textures-at-home) start with the building and facade by its geometry. Six albedoes obtained by editing the accepted concept in one thread. `scripts/content/market_house.py prepare/build` takes selected attempts from `content-sources/market-house-selection.json`one Lanczos in 1024², narrow junctions of 1/64 over U/V (WINDOW_03 has only U), then one common set of linear RGB amplifiers. His goal is an average of six `target_oklab`, converted to linear RGB and the square-weighted triangles of this house `market-house-measurement.json`. Maximum channel error after quantization — 0,0000278; individual brightness ±25% is only noted: beyond the limit of three stone modules and a beam. Fitting part, Marigold and shoulder no, the light detector is only recorded; normal/ORM the same CPU filter is obtained from the final albedo.

Register `data/content/market-house.jsonl` keeps six recipes house-1 / house-2 and all nine attempts with the prompts, the model and SHA. Cards – `content-staging/market-house-sources/`, separate set – `content-staging/house-1/`: 58 records, 12 targeted (replacements six homes and six other pilots). Six records have been changed for `pilot-3b`; the remaining 52 records and 156 DDS are saved by byte. Shutdown - don't plug in `house-1`;  content working and previous sets are retained. The `QUALITY_PILOT_TASK=gothic-ai/market-house` shoot uses one build, the same save, noon and three `market-house.bench` cameras: the entire front facade from the ground, side with the stone bottom and the former `facade`. `--compose-house` assembling original / iteration 3b / house-1 with panels 768×432. Checks – `pytest scripts/content/`, table, source registry and game census of all 12 goals; brightness boundaries and light flags are visible in the report and require visual acceptance.

Three original / pilot-3b / house-1 games have ended with exit 0,  9/9 shots.  house-1 has 12/12 replacements and 0 open target originals, original — 12/12 discoveries. The report contains three JPEG comparisons and a 369 KB albedo sheet;  814 passed, 78 strings, registry 6 recipes / 9 PNG.  dev-ubuntu source backup matched in 18/18 files.

`house-2` (`market_house.py prepare/build --set house-2`) corrects color according to materials: the beam sets T_oak, three stone modules have common reinforcements, WALL/WINDOW - general reinforcements of oak and plaster. `oak_masks` uses ln Y → Gaussian σ6 with a twist on the axes of the joints → general Otsu → sigmoid width 0,3; there is no color condition. The panel reinforcements together preserve the area-weighted overall color and the middle of the final tree on the mask >0,5. All six brightnesses and oak of both panels pass through ±25%; assessment of top spots in the mask - 0,335% / 1,925% of the marked plaster. The register contains 12 recipes and the same 9 PNG; previous records and sets retained. One new game with the same build: exit 0, three frames, 12/12 replacements, 0 target originals. `--compose-house-2` re-uses original/house-1 and writes individual JPEG. [Mask, table and pictures](../reports/content/2026-10-market-house-concept/README.md#color-by-material-house-2).
