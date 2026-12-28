# Choosing relief maps (#2939)

## Controls and rights

Use the three [Poly Haven CC0](https://polyhaven.com/license) controls below.
The scales are repeat and height **settings for this comparison**, without
a claim that the displacement image measures absolute elevation. Periods
follow the rounded Poly Haven dimensions in millimetres for the
[cliff](https://api.polyhaven.com/info/marble_cliff_03),
[mud](https://api.polyhaven.com/info/brown_mud_03) and
[brick](https://api.polyhaven.com/info/brick_wall_001). Keep the
cliff's pale strata for the sunlit Khorinis rock. The brown mud and red
brick test fine clumps and ordered joints. Neither authorizes recolouring
a grey road or replacing authored masonry courses.

| Family | Reference | Native inputs used | Test period / range |
|---|---|---|---|
| Cliff | [marble_cliff_03](https://polyhaven.com/a/marble_cliff_03) from the local rock pilot | 4096 diffuse JPG, GL normal and displacement PNG, ARM JPG | 5.75 m / 24 cm |
| Ground | [brown_mud_03](https://polyhaven.com/a/brown_mud_03) | 1024 diffuse, GL normal, displacement and ARM PNG | 1.30 m / 6 cm |
| Wall | [brick_wall_001](https://polyhaven.com/a/brick_wall_001) | same channels, 1024 PNG | 3 m / 4 cm |

[ambientCG Rock 045](https://ambientcg.com/view?id=Rock045) is a CC0
photogrammetric alternative up to 8K covering around 2.4 m. It has a
shorter repeat and jagged relief. Catalogue only. Do not assign by the
word "rock" alone. Check the regional reference and palette first.

## Shortlist

Reuse the [October outputs](../../content/2026-10-material-bakeoff/README.md#speed-and-vram)
and [registry](../../../data/content/registry.jsonl) seeds. The old times are
medians over ten surfaces on RTX 3090 including PNG output. VRAM is peak
allocated / reserved by the allocator in MiB. No retouching of any candidate
(0 of 3 samples per method). Selection and physical calibration are manual.
No original game image went to a remote model service.

| Method | Version and rights | Seconds | MiB |
|---|---|---:|---:|
| Text, FLUX + filter | [schnell](https://huggingface.co/black-forest-labs/FLUX.1-schnell) 741f7c3c, Apache-2.0, NF4, 1024 | 8.61 | 6374 / 7230 |
| Same FLUX tile + Marigold | normals 09cfdd25 and IID e7280a0a v1.1, OpenRAIL++-M, same luminance height | 13.99 | 6374 / 7230 |
| Text, [StableMaterials](https://huggingface.co/gvecchio/StableMaterials) | 4d452731 OpenRAIL, native 512 | 3.34 | 3831 / 5416 |
| Filter only on scan diffuse | [periodic filter](../../../scripts/content/bakeoff.py), base roughness .82 / .78 / .85 | 1.56 / 1.60 / 1.42 | CPU |
| Scan | existing CC0 maps | no inference | 0 |

Keep OpenRAIL use restrictions with the respective models. No redistribution
of weights or synthetic tiles in this comparison. Exclude research-only
[CHORD](https://huggingface.co/Ubisoft/ubisoft-laforge-chord) and non-commercial
[MatLat weights](https://github.com/KAIST-Visual-AI-Group/MatLat) from delivery.

## Registered reconstruction

Shrink the cliff to 1024 with box filtering. Preserve 16-bit height.
Split the first two ARM channels into AO and roughness. Give the filter
and [Tatami](https://huggingface.co/Comfy-Org/Comfy-Tatami) only the same
diffuse PNG. Withhold all other maps for scoring. This is a held-out
channel test. Training-set overlap is unknown.

Use ComfyUI 908b255d, Tatami d80a5905 (Apache-2.0), Qwen Image Edit 2509
INT8 ConvRot and the [official graph](https://comfy.org/catalog-media/225d7b90-21f0-4201-99e0-068919a87998/03df9d47-d875-493d-b824-adcee63ebdf6).
Set node 99 to the 1024 tile. Keep both wrap axes, the five separate
adapters at strength one, Euler, sigmas 0.5 and 0, disabled noise.
Use [local inference](https://docs.comfy.org/tutorials/3d/comfy-tatami)
offline with custom nodes disabled. Model files total about 30 GB.
Tatami normalizes log height per sample. Treat this as a relative signal.

```sh
python3 scripts/content/relief_compare.py rock/tatami --reference rock/scan --tile-m 5.75 --range-cm 24
```

Use NumPy, Pillow and SciPy. Read albedo in linear RGB, normal in OpenGL
orientation and scalar maps in linear space. Score height after matching
percentiles 1 and 99 without flipping polarity. The false relief proxy
counts local deviations above or below 2% of full range on high contrast,
locally flat texels (33 px window at 1K). This does not identify real
shadows. Use a labeled mask if available. Compare wrap steps with interior
steps on the same axis. Do not compare unrelated text outputs pixelwise.

### Measurements on the three local tiles

The single Tatami batch produced 1024 PNGs including 16-bit height.
Cliff, mud and wall took 102.6 / 89.1 / 106.5 seconds per prompt including
saving. The maximum device memory increases over the pre-server baseline
were 15,855 / 15,887 / 15,919 MiB, sampled once per second. These are
device deltas, sensitive to other processes and not directly comparable
to the October allocator figures.

| Tile | Method | Normal MAE ° | Aligned height MAE mm | Roughness / AO / linear albedo MAE | False peaks / pits % | Mean wrap U / V mm |
|---|---|---:|---:|---|---|---|
| Cliff | Tatami | 24.50 | 19.87 | .081 / .146 / .079 | 4.72 / 3.18 | .63 / .39 |
| Cliff | filter | 35.14 | 24.80 | .053 / .161 / 0 | 50.14 / 37.94 | 5.63 / 4.68 |
| Mud | Tatami | 22.78 | 7.29 | .287 / .109 / .020 | 19.40 / 21.94 | .19 / .38 |
| Mud | filter | 43.87 | 8.79 | .256 / .175 / 0 | 61.51 / 35.88 | 1.73 / 1.57 |
| Wall | Tatami | 14.65 | 2.47 | .119 / .032 / .024 | 14.32 / 3.41 | .64 / .60 |
| Wall | filter | 35.03 | 7.82 | .063 / .090 / 0 | 56.11 / 38.51 | .85 / 1.03 |

Proxy pixel counts were 193,000 / 20,677 / 23,896. The filter copies
albedo by design. Wrap steps are measured before height alignment. For
Tatami the mean interior steps (U / V mm) were .56 / .84, .27 / .33
and .22 / .52. The wall U join stands out even in the scan (.69 / .73
wrap against .22 / .44 interior). Inspect the mortar phase at any cut.

### Blind sheets

One evaluator inspected shuffled six-column sheets with 2×2 albedo and
height and an obliquely lit plane before reading the keys. Preferred
columns 2 / 2 / 4 were the scans. Tatami (3 / 1 / 3) kept broad rock
layers but lost fine cracks, smoothed the mud and deepened regular mortar
lines. These are three examples, not population estimates.

| Source | Columns cliff / mud / wall | Mean angle between supplied and height-derived normals ° |
|---|---|---|
| Scan | 2 / 2 / 4 | 17.3 / 9.8 / 10.3 |
| Tatami | 3 / 1 / 3 | 7.7 / 12.7 / 6.9 |
| Filter on scan | 4 / 6 / 6 | 11.8 / 14.0 / 11.2 |
| FLUX + filter | 6 / 3 / 5 | 9.7 / 8.3 / 7.5 |
| FLUX + Marigold | 1 / 4 / 2 | 31.9 / 26.3 / 11.8 |
| StableMaterials | 5 / 5 / 1 | 35.2 / 13.0 / 11.4 |

Low internal error can reward a smooth or circularly derived normal.
FLUX produced cracked slabs and conspicuous repeating stains. Its mean
mud wrap step along V was 1.60 mm against .54 mm inside. Marigold left
the same heights and washed out the albedo. StableMaterials gave masonry
for cliff, circles for mud and pavers for wall. Reject these text samples.

## Game comparison

Pack the cliff tiles as in [rock_relief.py](../../../scripts/content/rock_relief.py)
but use one unwarped 1024 repeat, no colour variation or slope detail
subtraction. Flip normal Y for the engine. Store sRGB colour in BC1,
DXT5nm and linear AO / roughness / zero metal / height in BC3 with full
mips. Normalize heights at p01 and p99 and apply a periodic Gaussian
of sigma 6 mm before packing. Select ORM alpha, centre .5, range 24 cm,
subdivision cap 8 and 5.75 m period on STEIN_02/03/04. Keep the pilot
fringe. Decoding the top DDS mip gives [0,1] in both cases and mean
absolute height errors of .325 mm (scan) and .316 mm (Tatami).

Both 2560×1440 offscreen runs loaded nine material entries on the same
RTX 3090 with displacement enabled. Use the fixed Vulkan pilot build
084b1262d16d, seed 73013, TAA, noon and 17:30, with a 15 FPS cap.
Discard the earlier 800×600 scan. The local launcher on the Linux worker
writes the default host label `mac` in host.txt. The queue record and
Vulkan device in game.log identify the worker. No timing comparison.

Read the previous normal frame depth and its view-projection matrix
from the tree probe. Invert the matrix at every other pixel in both
axes and compare ray distances to the original opaque world. Keep first
hits on the same selected rock face within 15 m, absolute cosine above
.7 and both offsets below 18 cm in magnitude. For the two identical
matrix pairs the median / p90 absolute change between height sources
was 3.55 / 6.66 cm at the wall (277,139 samples) and 2.77 / 5.91 cm
at the road (220,398 samples). This verifies a change in rendered depth.
Exclude the moving ledge sequence from this statistic due to jitter.

The scan keeps dark horizontal fissures and fine vertical fractures on
the wall, along the 3.02 m lateral move and around the arch. Tatami
softens these and introduces yellow patches. The difference in the
ledge cracks persists in `end-low` at 17:30. The bench log records noon
before `ledge-low`, so exclude that frame from the low-light comparison. The road gap and angular dark
patches on the grass occur with both sets (#2942, #2943). The valley
camera clips the foreground and cannot serve as a quality reference.
Use `pair0.jpg` through `pair3.jpg` with scan on the left. Only rock
was swapped in game. Mud and wall are offline controls.

## Selection

Use appropriately coloured scans for exposed strata. Retain the existing
blended ground layers and ruts. Preserve authored masonry joints and UVs.
If no matching scan exists, try local Tatami on rights-cleared artwork
as a draft, check roughness and height manually and keep the original
if it fails. Allow about two minutes per 1K inference plus one manual
tile, scale and palette review per unique set. Never infer centimetres
from white level alone. No installation change.

Local evidence under `~/.local/share/gothic-ai/relief2938/2939/` includes
`evidence/{rock,mud,stone-wall}-blind.jpg`, shuffled keys, per-channel
JSON, the preparation scripts and the two game output folders.
