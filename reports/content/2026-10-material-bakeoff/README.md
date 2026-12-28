# Comparison of PBR Tile Materials

Ready **50  10 sheets and 10 images from the game**. Missed models no longer: the FLUX agreement was accepted by the user. All resources — `draft`; the generator selects the user.

[Register](../../../data/content/registry.jsonl) stores English prompts, negative, seed, parameters, complete HF revisions, licenses, measurements and map paths. Generators received only text. Marigold and the filter processed the created tiles;  Gothic pixels were not transmitted to them.

## Material sheets

Five columns: FLUX+Marigold, FLUX+ filter, SDXL+Marigold, SDXL+ filter, StableMaterials. Four lines: 2×2 color for viewing seams, normal, roughness, plane under oblique light. [CPU-preview](../../../scripts/content/material_preview.py) lambert + GGX in numpy with the same camera, light and exposure.

| Materials | List |
|---|---|
| Cobblesbridge | [Open up](cobblestone.jpg) |
| Stonework of the city wall | [Open up](stone-wall.jpg) |
| Fachwerk plaster | [Open up](plaster.jpg) |
| Floor boards | [Open up](floorboards.jpg) |
| Logs and beams | [Open up](timber.jpg) |
| Straw roof | [Open up](thatch.jpg) |
| Tile | [Open up](roof-tiles.jpg) |
| Trawn earth and mud | [Open up](mud.jpg) |
| Forest grass-bedding | [Open up](forest-floor.jpg) |
| Rock | [Open up](rock.jpg) |

## Pictures from the game

Ryzen,  [rf.bench](../../render-features/2026-10-18/tools/rf.bench): `NW_CITY_MERCHANT_SHOP01_FRONT_03`, face 0, game camera, noon, 26 seconds of waiting. Substitution via `JIVAT_CONTENT`: `NW_MISC_OLDSTONEPATH_01.TGA` only or `NW_CITY_WALL_03.TGA`, scale=1. The bridge is visible in front of the hero, the wall is on the left facade of the house.

| pipeline | Bridge | The wall |
|---|---|---|
| FLUX+Marigold | [Photo](game-cobblestone-flux-marigold.jpg) | [Photo](game-stone-wall-flux-marigold.jpg) |
| FLUX+filter | [Photo](game-cobblestone-flux-filter.jpg) | [Photo](game-stone-wall-flux-filter.jpg) |
| SDXL+Marigold | [Photo](game-cobblestone-sdxl-marigold.jpg) | [Photo](game-stone-wall-sdxl-marigold.jpg) |
| SDXL+filter | [Photo](game-cobblestone-sdxl-filter.jpg) | [Photo](game-stone-wall-sdxl-filter.jpg) |
| StableMaterials | [Photo](game-cobblestone-stablematerials.jpg) | [Photo](game-stone-wall-stablematerials.jpg) |

All 10 games ended with code 0; uploading of material and the desired point confirmed by logs.  `gq`: `c35d79720ea8` (former 6), `6622a795be67` (2 FLUX+ filter), `22af7a408206` (2 FLUX+Marigold). JPG reduced from 1920×1080 to 1280×720. Color and ORM — DXT1, normal – DXT5nm, with mip levels. The game takes into account the normal and AO; GGX shown in a CPU preview.

In packaging DDS for Z<0 put Z=1e-6 normalized then the Y sign changes to the engine basis. **Pressed 2 from 1 048 576 wall pixels SDXL+Marigold; the remaining nine options, including four FLUX, — 0.** Source PNG retained: four normals FLUX after packaging coincide SHA-256 original dev-ubuntu; six previous checks before and after packaging.

## Speed and VRAM

Measurement of 19 October 2026, RTX 3090. Time includes text coding, maps and saving PNG, without downloading and downloading models.  FLUX and SDXL have one source tile per pair of ways to get maps; her time is counted in both lines.

| pipeline | Size | Mediana, with | Amount on 10, with | Peak allocated / reserved, MiB |
|---|---:|---:|---:|---:|
| FLUX+Marigold | 1024 | 13,99 | 144,00 | 6373,9 / 7230,0 |
| FLUX+filter | 1024 | 8,61 | 88,15 | 6373,9 / 7230,0 |
| SDXL+Marigold | 1024 | 17,07 | 174,85 | 5439,6 / 9714,0 |
| SDXL+filter | 1024 | 11,79 | 118,68 | 5439,6 / 9714,0 |
| StableMaterials | 512 | 3,34 | 33,78 | 3831,1 / 5416,0 |

These are peaks of CUDA allocator process when receiving cards, without memory of other services and full driver context. Successful stages took 352,631 with plus 53,598 with download.  FLUX download separately took 1698,734 s. Before downloads and GPU-inferentials were performed `nvidia-smi`.

FLUX:  `741f7c3ce8b383c54771c7003378a50191e9efe9`, 4 step, guidance 0, NF4 s double quantization for transformer and T5, BF16, CPU offload. T5 first encodes the text and is unloaded; then load transformer. VAE using circular padding, denoiser moves latents halfway through the tiles and returns the prediction to the original coordinates. Negative  guidance 0 is not used for. Implicit HF authorization disabled; explicit authorization applies only to FLUX.

SDXL: 30 steps, guidance 7, FP16, CPU offload, circular padding UNet/VAE with asymmetrical Downsample2D. Marigold: 4 step, ensemble 1, 1024 px, circular UNet/VAE. Filter: periodic bandpass brightness=2/32 px, normal and AO from height, roughness in appearance of the material with variation in brightness, metallicity 0. StableMaterials:  512 px, 50 DDIM native cards, guidance 10, `tileable=True`; AO high-rise. Sids 31000–31009, Marigold 41000–41009; precise recipes - in the register.

Before the successful NF4 run, there were two errors of different causes: lack of `protobuf` (added 5.29.5); int8  T5 left 11 353 MiB with the required 14 000 before transformer. Every reason met once. Images obtained by following successful run NF4. After measuring the reserve for restarting FLUX reduced to 10 000 MiB.

## Licenses

| Model | License |
|---|---|
| [FLUX.1-schnell](https://huggingface.co/black-forest-labs/FLUX.1-schnell) | Apache-2.0 |
| [SDXL base 1.0](https://huggingface.co/stabilityai/stable-diffusion-xl-base-1.0) | CreativeML OpenRAIL++-M |
| [Marigold normals v1-1](https://huggingface.co/prs-eth/marigold-normals-v1-1) | CreativeML OpenRAIL++-M |
| [Marigold appearance v1-1](https://huggingface.co/prs-eth/marigold-iid-appearance-v1-1) | CreativeML OpenRAIL++-M |
| [StableMaterials](https://huggingface.co/gvecchio/StableMaterials) | `openrail` from HF metadata |

[License SDXL](https://huggingface.co/stabilityai/stable-diffusion-xl-base-1.0/blob/462165984030d82259a11f4367a4eed129e94a7b/LICENSE.md) it allows for results with its limitations; the rightholder does not claim the rights to the result. StableMaterials calls game development its application, but publishes only `openrail` without an exact sub-variation; it's on the register.

## Service stops

 UTC, 19 October 2026. Windows – from stop request to response of last recoverable unit. Readiness: `is-active=active`, Gemma HTTP 200, WS port response Decider; the actual address is determined via `ss` before the stop.

| Stage | Units | Stop | Start | Ready | One second |
|---|---|---|---|---|---:|
| StableMaterials | Gemma | 04:28:00 | 04:28:42 | 04:28:48 | 48 |
| SDXL | Gemma | 04:29:20 | 04:31:27 | 04:31:33 | 133 |
| Marigold normals, SDXL | Gemma | 04:31:41 | 04:32:13 | 04:32:17 | 36 |
| Marigold appearance, SDXL | Gemma | 04:32:20 | 04:32:55 | 04:32:59 | 39 |
| FLUX, no protobuf | Gemma + Decider | 05:49:20 | 05:49:36 | 05:50:22 | 62 |
| FLUX int8, check-up VRAM | Gemma + Decider | 05:51:39 | 05:51:55 | 05:52:39 | 60 |
| FLUX NF4 | Gemma + Decider | 05:59:55 | 06:01:54 | 06:02:39 | 164 |
| Marigold normals, FLUX | Gemma | 06:08:21 | 06:08:57 | 06:09:06 | 45 |
| Marigold appearance, FLUX | Gemma | 06:09:14 | 06:09:52 | 06:10:00 | 46 |

**All units restored.** The sum of windows is 633 s; with a separate count of each unit - 799 from the allowed 3600 s. Before the stops, the runner waited for the lack of play on the Mac. Final check Gemma HTTP 200, Decider HTTP 426, both `active`.

## Files and checks

Maps: `~/gothic-ai/materials/out/bakeoff/` on dev-ubuntu; copy - `~/.local/share/gothic-ai/content/bakeoff/` on Mac.  300 PNG and 20 cards of the original tiles. The task directory takes 56,37 GB from 80 GB.  git Recipes and 20 Reduced JPG;  PNG and DDS – Excluded git.

Registry checked 50 records and external files; 30 the previous records have not changed. Four new normals match the originals after DDS packaging. All 66 target tests passed; they cover the registry, explicit authorization, T5 release, Marigold source selection, unit recovery, and isolation of two pending captures. Results of generation – 70 of successful diffusion inferencing; text coding counted separately.

Repeat the pictures: `RYZEN_LOCK_WAIT=7200 scripts/content/capture-materials.sh --content-root ~/.local/share/gothic-ai/content --output ~/.local/share/gothic-ai/content/bakeoff/captures`. Each RUN saves its own binary, save and scripts in `inputs/$RUN/runtime`. Source frames - in `captures/<RUN>/captures/<id>/city.png` on Mac and `~/gothic-ai/material-bakeoff/runs/<RUN>/<id>/city.png` on Ryzen; RUN: `20261019T044335Z-19309`, `20261019T060648Z-5myjQnd1`, `20261019T061038Z-JjT6669o`. Generation: [bakeoff.py](../../../scripts/content/bakeoff.py), [run-materials.sh](../../../scripts/content/run-materials.sh), [requirements.txt](../../../scripts/content/requirements.txt).
