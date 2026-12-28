# Materials quality pilot: 1 step, measurements without generation

20 october 2026. The numerical targets of all **71** originals are prepared  **58** tested selected city-3 albedo, **3/3** run Marigold IID run on dev-ubuntu. New Part Size Plan gives **5,41%** maximum of 53 calculation error of known 60 axes of materials allowed to be replaced; limit — ±15%. After IID and color correction, the detector removes the risk of the STAIRS_03;  STAIRS_01 and WALL_03 are at risk.

The original pixels in this step were not saved, nor were they transmitted to Python or the model. Generations image_gen — **0**. Registry, staging city-3, Work Content and Jivat remain unchanged.  git: Numbers, code and reduced comparisons of **ours** images. This is the preparation of the next pilot; current DDS and scale unpacked.

## Numerical results and reproduction

- [71 line nine-stack](../../../data/content/city-materials.csv), [field-field](../../../docs/own-content.md#numerical-measurements-of-material-quality).
- [Scale and number of parts for 71 line](scale-plan.csv): `eligible=false`  11 excluded atlases/materials; inclusion does not change.
- [Measurements and physical comparison of 58 of selected albedo](city3-measures.csv), including SHA-256 PNG, periods, directions and OKLab.
- [Detector for all 58 materials](city3-lighting.csv), [up to/IID/color correction: nine lines](marigold-lighting.csv).
- [Seven materials of the market and gate: names, squares, places](unchanged-surfaces.csv).

```bash
scripts/content/measure-originals.sh '/Volumes/DevSSD/Dev/games/Gothic II' --write
python3 scripts/content/map_textures.py check
uv run --no-project --with numpy --with pillow python scripts/content/measure_city.py \
  --content-root "$HOME/.local/share/gothic-ai/content-staging/city-3/sources" \
  --output reports/content/2026-10-pilot-measures
uv run --no-project --with numpy --with pillow --with scipy python scripts/content/material_lighting.py \
  --registry data/content/registry.jsonl \
  --content-root "$HOME/.local/share/gothic-ai/content-staging/city-3/sources" \
  --output reports/content/2026-10-pilot-measures/city3-lighting.csv
```

`measure-originals.sh` only collects ZenKit and its decoder in a temporary directory outside the repository. `measure_luminance.py --materials` requires an accurate 71 name set and an accurate scalar response scheme, only updates new fields atomically. Previous 19 of CSV columns saved by values. `map_textures.py update` retains the measured UV period, direction, color, brightness and coating; meters are recalculated when the UV median changes.

## Algorithm of the original and our picture

The only function is `material_measures::measure` in [material-measures.h](../../../scripts/content/material-measures.h). Decoder calls it directly to RGBA mip 0 ZenKit; [material_measures.py](../../../scripts/content/material_measures.py)  **ours** PNG transmits the same function through the C ABI. A small library is automatically collected and cached in a temporary directory. Original RGBA does not leave C++ and is not serialized; the decoder interface only displays scalars.

sRGB linear RGB. The middle color is **OKLab linear RGB**, D65, not the average of the nonlinear coordinates of individual pixels. The pixels of the alpha ≥128. Matrixes — [primary OKLab](https://bottosson.github.io/posts/oklab/). This definition allows the pointer amplification to accurately reproduce the target average RGB and is consistent with the average linear brightness.

Linear Rec.709 brightness is taken for the period. In memory, a box grid is built at maximum 128×128. On each axis, the DFT power of individual rows is summed up: shifted rows of masonry do not extinguish each other in phase. From frequencies k=2…32 the local peak with the maximum excess of the neighboring background is selected power ≥1,5 of the middle neighbors and ≥2,5% of the total power. k=1 it is considered a large field, not a repeatable detail. period 1/k UV; 0 it means there is no reliable peak. Meters - period × `uv_m_per_unit_median`.

The direction of the long details gives the tensor of the central gradients. Confidence — |E_U−E_V|/(E_U+E_V). With pronounced anisotropy and axial predominance ≥0,20, U is given or V; otherwise `none`. Diagonal bands don't get false axial confidence. Synthetic tests check horizontal, vertical and inclined stripes with known periods / angles, diagonal 45°, pouring and cutting off invisible pixels.

According to 71 original: directions **U 22 / V 10 / none 39**; there is no reliable period of time **39  U and 34 axes V**. This is a measured result, not data omissions. Spectrum captures the rhythm of the pattern: in a complex module, the peak may refer to a frame or groups of parts. It does not count semantic "stones" and does not guarantee visible stacking without viewing. Meters for total UV median – the required comparable estimate; for an elongated panel, its real individual dimensions of U/V are given by geometry.

## Scale, number of parts and roof panel

Designations m — UV- Median in meters p₀ — period UV, k=1/p₀ number repeat UV- One n - the number of details on your tiles. Size after render: **d=m/(scale×n)**; target size **d₀=m×p₀**.

[material_scale.py](../../../scripts/content/material_scale.py) it starts with `s₀=m/плитка_класса`, crosses neighboring whole n along known axes and general scale as a geometric mean k/n. Only options with c are allowed |d/d₀−1|≤0,15 peraxle. The choice minimizes `|log(scale/s₀)| + 2×max_error`: a small shift in the size of the tile is preferable to excessive distortion of details. Number of parts at least 1 on a known axis; the zero peak does not create a fictitious limit. Checking all 53 known axes of 60 allowed strings: maximum error **0,054093**. The period is unknown on both axes of some materials: for them, no physical warranty is declared.

Modules, panels and bands retain **scale=1** and **n=k**. The class sets the reference point, not cancels the measured size. New plan – separate CSV: current scale tables and saved recipes are left compatible with the already collected city-3. For the future drawing, the **both** values of the new plan are taken - scale and the number of details, then the result is measured again. A single change in the scale of the current image is not enough if the axes or directions do not agree.

For the finished albedo with a period of p on each axis, allow an interval **p/(1,15×p₀) ≤ scale ≤ p/(0,85×p₀)**. Intersection of intervals is mandatory. Modules are only allowed 1. No peak, mismatch of direction or empty intersection require viewing/new drawing. V `city3-measures.csv` status `within_15_percent` means that scalenot the acceptance of the current scale: **6** case; **16** with missing axis peak, **19** without target period, **6** with mismatch of direction and **11** modules with mismatched part size. The direction columns are retained with another main status.

Specific examples:

| Texture | The original period U/V, UV | The size of the UV median U/V, m | Plan scale |  U/V details on your tiles |
|---|---|---|---:|---|
| ROOF_01 | 1/3; 1/10 | 2,87325; 0,86197 | 3,16228 | 1; 3 |
| PFLASTERSTEIN_01 | 1/16; 1/16 | 0,37500; 0,37500 | 3,2 | 5; 5 |
| BODENDIELEN_01 | no; 1/4 | no; 1,08620 | 2 | no; 2 |
| ROOF_INSIDE_01 | 1/3; 1/20 | 2,44899; 0,36735 | 1 | 3; 20 |

current ROOF_01 scale=4,31, measured period of a series of V=1/6: **0,33332 m instead of 0,86197 m**. This is consistent with the observation of too small series, but the spectral ten repetitions on UV are not equal to the number of rows on the entire ray (~14 by user observation).  U/V does not allow one suitable scale. U PFLASTERSTEIN V=1/12 and scale=3 give **0,16667 m instead of 0,375 m**, there is no reliable own peak U.  BODENDIELEN_01 and DRECK_01 are in the direction **U → V**;  BODENDIELEN_02 algorithm gives U on both sides, so automatic measurement does not confirm the rotation of this particular map. Moderate confidence of original boards (0,22–0,30) also requires viewing.

For **ROOF_INSIDE_01** physical panel 14,48×6,42 m, ratio **2,25545**. The square original pattern would stretch by a 2,255 times;  1536×1024 would require 1,5036 times more 1,25. Selected **not a new generator call**, and the method of the next step: three square modules with overlap on the canvas **1536×681**, first a single layout of boards / beams, then docking the floors, one resemble in square UV storage. The square pieces are not stretched during assembly; approximately 37% overlapping adjacent modules covers the desired width. The ratio of the canvas 2,25551 differs from the physical by less than one 0,003%. The square storage after assembly is compensated by physical UV, and the original composition is constructed in the correct proportions. The generator and module assembly were not started here;  `panel_canvas` checks the numerical limit 1,25.

## Medium color correction

[material_colour.correct_mean_colour](../../../scripts/content/material_colour.py) solves three uniform linear amplifications with the help of clipping, encodes sRGB and repeats the measurement by stored 8-bit values. At alpha, the mean is considered to be on the visible part. The inability to create the missing RGBMultiplication channel or error >0,005 dismiss. The new `target_oklab` takes precedence over the old one `target_luminance`; for the target color, the 0,30/0,25 saturation ceiling is not applied. Recipes without color are processed according to the same rules.  `city_set.py`, `generate.py`, `alpha_material.py` adapters updated, existing registry not rewritten. `reuse` apply the new color target to the selected albedo and all retained attempts, save the remaining maps and raw source, record new immutable PNG and check the selected result before updating the registry. Reuse of the same files reproduces the same files. Choosing the best attempt at limit exhaustion estimates the error of the average RGB to the current `target_oklab`, even if there is no separate `target_luminance`.

Marigold shifting the middle color. After IID, only these amplifications are applied, without spatial editing:

| Materials | Reinforcements linear R/G/B | Maximum Error of the Average RGB | Average HSV S after |
|---|---|---:|---:|
| STAIRS_01 | 0,733209 / 1,205046 / 1,549911 | 0,00002324 | 0,3474 |
| STAIRS_03 | 0,836806 / 1,531948 / 1,385617 | 0,00003051 | 0,5635 |
| WALL_03 | 0,557426 / 0,624793 / 0,547122 | 0,00004965 | 0,2090 |

Clipping's gone. Saturation above 0,30 at two stages corresponds to the permitted color target; repeated desaturation would violate the measured average.

## Baked light detector: method and calibration

[material_lighting.py](../../../scripts/content/material_lighting.py) it reduces our image to the long side 256. After sRGB→linear Rec.709 is taken log(max(Y,1/65535)). Horizontal/vertical bands compare brightness on both sides of the edge: near-point ± tyle/128, long ± tile/32Averaging along the edge of the length of the tiles/8. For each polarity, a q99 of positive darkening and brightness restoration is taken;  **E_H/E_V** polarity difference suppresses symmetrical dark seams. **C** — the smaller of the maximum forces of the H/V bands to notice a strong frame with mutually compensating opposite bands. The boundary of the tiles and transparent silhouettes are excluded.

Low-frequency field - Gaussian σ=(H/8,W/8) by log brightness, with normalization of the visible mask. **LF** — p90−p10; **P** — the best-plane gradient in normalized UV. Angle to the light side: 0°=+U, 90°=+V; R² and the components of the plane are in CSV. Small R² means alone the direction of the field is poorly explained.

The viewing flag is OR: **max(E_H,E_V)≥0,062**, **C≥0,50**, **LF≥0,35**, **P≥0,35**. In the examples given **8/8 bad marked, 3/3 good missed**.  **40/58**, the rest of 18 without a flag. This is calibration on 11 examples, not independent dialing, and not automatic admission. The border is narrow: good PFLASTERSTEIN has E_max=0,05958bad STAIRS_01 — 0,06387. Wear, color, frame half-timbered can simulate light; other 47 images have not received new expert markup. The recurring shadow of different polarities can also be compensated for – so the raw band and field forces are retained, not one binary response.

Table of all 58 selected PNG; full values and SHA-256 in [CSV](city3-lighting.csv). "bad."/"chorus." - only the 11 user-provided tags.

| Materials | E_H | E_V | C | LF | P | Corner, ° | Flag | Mark |
|---|---:|---:|---:|---:|---:|---:|---|---|
| CITY_BODENDIELEN_01 | 0.0186 | 0.0288 | 0.0881 | 0.2044 | 0.2392 | 159.2 | — | choir. |
| CITY_BODENDIELEN_02 | 0.1090 | 0.0056 | 0.0929 | 0.0890 | 0.0564 | 125.9 | yes | — |
| CITY_BODENDIELEN_DRECK_01 | 0.0020 | 0.0010 | 0.0701 | 0.0817 | 0.0528 | 151.7 | — | — |
| CITY_BROKENSTONE_01 | 0.0645 | 0.0066 | 0.1884 | 0.0760 | 0.0458 | 61.8 | yes | — |
| CITY_DIRTYGROUND_02 | 0.0044 | 0.0150 | 0.1782 | 0.1045 | 0.0932 | 12.6 | — | — |
| CITY_DIRTYGROUND_WEG_02 | 0.0014 | 0.0035 | 0.1059 | 0.3668 | 0.0544 | 52.7 | yes | — |
| CITY_DIRTYGROUND_WEG_03 | 0.0022 | 0.0068 | 0.1256 | 0.0432 | 0.0187 | 354.2 | — | — |
| CITY_DIRTYGROUND_WEG_END_01 | 0.0029 | 0.0078 | 0.1153 | 0.3696 | 0.4074 | 170.4 | yes | — |
| CITY_DIRTYGROUND_WEG_TRANS_02 | 0.0161 | 0.0176 | 0.2317 | 0.3980 | 0.5260 | 359.3 | yes | — |
| CITY_DUNGEONFLOOR_02 | 0.0006 | 0.0257 | 0.2210 | 0.1973 | 0.1045 | 217.8 | — | choir. |
| CITY_DUNGEONFLOOR_03 | 0.0099 | 0.0209 | 0.2869 | 0.1759 | 0.0295 | 155.1 | — | — |
| CITY_DUNGEONWALL_05 | 0.0706 | 0.0051 | 0.1831 | 0.1184 | 0.0582 | 177.9 | yes | — |
| CITY_FACHWERKBASEMENT_CHAIN_01 | 0.0480 | 0.0059 | 0.3772 | 0.4487 | 0.2068 | 127.6 | yes | — |
| CITY_FACHWERKBASEMENT_EMPTY_01 | 0.0280 | 0.0166 | 0.1728 | 0.5745 | 0.1472 | 276.7 | yes | — |
| CITY_FACHWERKBASEMENT_WINDOW_01 | 0.0678 | 0.0010 | 0.1783 | 0.3867 | 0.2312 | 70.6 | yes | — |
| CITY_FLAG_01 | 0.0090 | 0.0221 | 0.1012 | 1.0115 | 0.0573 | 272.9 | yes | — |
| CITY_HAFEN_GIEBEL_01 | 0.1596 | 0.0032 | 0.0896 | 0.0508 | 0.0334 | 132.4 | yes | — |
| CITY_HAFEN_HOLZWAND_01 | 0.0063 | 0.1152 | 0.1011 | 0.3885 | 0.3034 | 293.2 | yes | — |
| CITY_HAFEN_HOLZWAND_02 | 0.0252 | 0.0214 | 0.4638 | 0.0841 | 0.0434 | 26.1 | — | — |
| CITY_HAFENKAI_BODEN_01 | 0.0983 | 0.0386 | 0.2576 | 0.2101 | 0.1974 | 212.7 | yes | — |
| CITY_HAFENKAI_BODEN_TRANS_01 | 0.0192 | 0.0206 | 0.2034 | 0.2689 | 0.3741 | 176.6 | yes | — |
| CITY_HAFENKAI_MAUER_01 | 0.0367 | 0.0057 | 0.1839 | 0.0980 | 0.1125 | 280.3 | — | — |
| CITY_HAFENRANDSTEIN_01 | 0.0385 | 0.0551 | 0.2733 | 0.2255 | 0.0419 | 181.9 | — | — |
| CITY_INSIDEFLOOR_11 | 0.0019 | 0.0289 | 0.0536 | 0.0791 | 0.0396 | 203.2 | — | — |
| CITY_INSIDEWALL_11 | 0.0808 | 0.0030 | 0.1704 | 0.5824 | 0.2529 | 46.1 | yes | bad. |
| CITY_INSIDEWALL_12 | 0.0660 | 0.0228 | 0.3921 | 0.0427 | 0.0319 | 105.7 | yes | bad. |
| CITY_INSIDEWALL_13 | 0.3400 | 0.0097 | 0.1142 | 0.7361 | 0.3184 | 44.7 | yes | bad. |
| CITY_IVY_BORDER_01 | 0.0600 | 0.0119 | 0.4473 | 0.0704 | 0.1412 | 15.0 | — | — |
| CITY_IVY_FULL_01 | 0.0004 | 0.0127 | 0.4353 | 0.1315 | 0.0923 | 97.2 | — | — |
| CITY_PFLASTERSTEIN_01 | 0.0596 | 0.0148 | 0.3089 | 0.0808 | 0.0739 | 80.6 | — | choir. |
| CITY_PFLASTERSTEIN_BORDER_01 | 0.0052 | 0.0036 | 0.5331 | 0.0418 | 0.0361 | 30.8 | yes | — |
| CITY_RICH_BLACKWOOD_01 | 0.0153 | 0.1164 | 0.1182 | 0.1267 | 0.0422 | 65.7 | yes | — |
| CITY_RICH_WALL_01 | 0.0657 | 0.0016 | 0.0850 | 1.4830 | 0.0541 | 226.2 | yes | — |
| CITY_RICH_WALL_HALF_01 | 0.1040 | 0.0050 | 0.1406 | 1.4065 | 0.2635 | 356.3 | yes | — |
| CITY_RICH_WINDOW_01 | 0.0519 | 0.1219 | 0.7877 | 1.2417 | 1.1531 | 102.5 | yes | — |
| CITY_ROOF_01 | 0.1147 | 0.0110 | 0.4483 | 0.0659 | 0.0430 | 118.6 | yes | — |
| CITY_ROOF_04 | 0.1301 | 0.0028 | 0.1267 | 0.0633 | 0.0715 | 156.1 | yes | — |
| CITY_ROOF_INSIDE_01 | 0.0477 | 0.0029 | 0.6107 | 0.0802 | 0.0782 | 94.4 | yes | — |
| CITY_ROPE_01 | 0.0023 | 0.2815 | 0.0919 | 0.0263 | 0.0076 | 37.4 | yes | — |
| CITY_SHRINEFLOOR_01 | 0.0218 | 0.1051 | 1.0156 | 0.1338 | 0.1349 | 254.6 | yes | — |
| CITY_STONEWALL_02 | 0.0366 | 0.0049 | 0.1519 | 0.0717 | 0.0516 | 7.4 | — | — |
| CITY_WALL_03 | 0.0684 | 0.1155 | 0.1522 | 1.2034 | 0.3271 | 19.6 | yes | — |
| CITY_WALL_04 | 0.3226 | 0.0090 | 0.1674 | 0.7625 | 0.2404 | 28.2 | yes | — |
| CITY_WALL_05 | 0.1839 | 0.0125 | 0.1576 | 1.3727 | 0.1431 | 344.7 | yes | — |
| CITY_WINDOW_03 | 0.0477 | 0.0748 | 0.3047 | 1.0653 | 0.8352 | 107.7 | yes | — |
| CITY_WOOD_01 | 0.0033 | 0.0236 | 0.1720 | 0.0620 | 0.0368 | 91.3 | — | — |
| CITY_WOOD_ORNAMENT_01 | 0.0790 | 0.0269 | 0.4777 | 0.2238 | 0.2372 | 87.6 | yes | — |
| CITY_WOOD_ORNAMENT_02 | 0.0163 | 0.0231 | 0.1188 | 0.0768 | 0.0719 | 270.9 | — | — |
| CITY_WOODBEAM_01 | 0.1118 | 0.0105 | 0.6274 | 0.0694 | 0.0527 | 1.7 | yes | — |
| CITY_WOODBEAM_02 | 0.0029 | 0.0035 | 0.1708 | 0.0921 | 0.1007 | 150.4 | — | — |
| CITY_WOODBEAM_03 | 0.0102 | 0.0459 | 0.5521 | 0.1125 | 0.0863 | 265.4 | yes | — |
| HARBOUR_ROPEWALL_01 | 0.0553 | 0.0003 | 0.0980 | 0.0255 | 0.0209 | 83.8 | — | — |
| HARBOUR_ROPEWALL_02 | 0.5641 | 0.0086 | 0.1557 | 0.0503 | 0.0588 | 78.4 | yes | — |
| HARBOUR_STAIRS_01 | 0.0639 | 0.0039 | 0.1257 | 0.1453 | 0.1008 | 93.1 | yes | bad. |
| HARBOUR_STAIRS_03 | 0.3351 | 0.0007 | 0.1663 | 0.1550 | 0.0870 | 96.5 | yes | bad. |
| HARBOUR_WOOD_IRON_01 | 0.0423 | 0.0083 | 0.8039 | 0.0795 | 0.0273 | 328.7 | yes | bad. |
| HARBOUR_WOODCRATE_01 | 0.3196 | 0.0396 | 0.8767 | 0.1170 | 0.0400 | 141.5 | yes | bad. |
| HARBOUR_WOODCRATE_02 | 0.2170 | 0.0446 | 0.8647 | 0.1119 | 0.0715 | 171.5 | yes | bad. |

## Marigold IID Lighting v1-1 on dev-ubuntu

Installed in `~/gothic-ai/materials/marigold/`, separate `.venv`, Python **3.11.16**.  **prs-eth/marigold-iid-lighting-v1-1** model, fixed revision **08c3930bb641abf786ba44ce92547507ebefbc16**. [The card of this particular revision](https://huggingface.co/prs-eth/marigold-iid-lighting-v1-1/blob/08c3930bb641abf786ba44ce92547507ebefbc16/README.md) point-blank **CreativeML Open RAIL++-M** (OpenRAIL++-M; metadata `openrail++`). The [LICENSE-MODEL SD2](https://huggingface.co/stabilityai/stable-diffusion-2/blob/main/LICENSE-MODEL) associated in the audit answered HTTP 401; approval of the model license is confirmed by its card. Available [the original license with the same name Stability AI](https://huggingface.co/stabilityai/stable-diffusion-xl-base-1.0/raw/main/LICENSE.md).

Dependencies: torch 2.5.1+cu124, torchvision 0.20.1+cu124, diffusers 0.35.2, transformers 4.57.1, accelerate 1.11.0, huggingface-hub 0.36.0, safetensors 0.6.2, numpy 2.2.6, Pillow 12.0.0, scipy 1.16.2, sentencepiece 0.2.1, protobuf 5.29.5. Installation via uv only in your venv, no system packages. Snapshot:

```text
~/gothic-ai/materials/marigold/hf/hub/models--prs-eth--marigold-iid-lighting-v1-1/snapshots/08c3930bb641abf786ba44ce92547507ebefbc16
```

 [marigold_iid.py](../../../scripts/content/marigold_iid.py) downloads local snapshot, checks Linux/CUDA and free VRAM, does not refer to the originals or overwrite PNG. Input sRGB; prediction of the model - linear RGB, before saving the sRGB encoding is used. Parameters: **fp16, DDIM, 4 step, ensemble=1, processing_resolution=768, match_input_resolution=True, seed=20261020**, outputs 1024². The service was not created, the model after the command is unloaded.

The actual command inside the free VRAM (window requires fresh repetition `--output-dir`):

```bash
cd ~/gothic-ai/materials/marigold
export HF_HOME="$PWD/hf" HF_HUB_DISABLE_IMPLICIT_TOKEN=1
snapshot="$PWD/hf/hub/models--prs-eth--marigold-iid-lighting-v1-1/snapshots/08c3930bb641abf786ba44ce92547507ebefbc16"
timeout -k 10 600 .venv/bin/python -u marigold_iid.py \
  --model-path "$snapshot" --output-dir "$PWD/output" \
  inputs/NW_HARBOUR_STAIRS_01.png inputs/NW_HARBOUR_STAIRS_03.png inputs/NW_CITY_WALL_03.png
```

Before the run free **5144 MiB**, occupied 18981 MiB; on a 330 GB disk free of charge.  `gothic-gemma` is now free: it is now free **12525 MiB**. Window **07:58:48–07:58:57 UTC, 9 seconds**; recovery was carried out immediately through trap. Decider, Voxtral, VoxCPM and the shipping containers didn't stop. After: all four gothic services, active, Gemma `/v1/models` HTTP 200, GPU returns 18981 MiB used / 5144 MiB free. Docker the system configuration has not changed.

Run **3/3, first GPU attempt, exit 0**. Loading the model **2,299 with**; STAIRS_01 **1,696 with**, STAIRS_03 **1,096 with**, WALL_03 **1,085 with**. Peak **3863,5 MiB allocated / 5010 MiB reserved**. Pre/raw IID/color PNG saved outside git in `~/.local/share/gothic-ai/pilot-measures/marigold/`  Mac and `~/gothic-ai/materials/marigold/{inputs,output}/` on dev-ubuntu (on the server - input and raw IID; color correction on Mac without model). Names locally: `NW_HARBOUR_STAIRS_01`, `NW_HARBOUR_STAIRS_03`, `NW_CITY_WALL_03`; suffix / `-albedo` / `-colour`.

| Materials | Stage | E_max | LF | P | Flag |
|---|---|---:|---:|---:|---|
| STAIRS_01 | city-3 | 0.06387 | 0.14531 | 0.10079 | yes |
| STAIRS_01 | IID raw | 0.06925 | 0.08922 | 0.05901 | yes |
| STAIRS_01 | IID + middle-coloured | 0.07005 | 0.09152 | 0.06174 | yes |
| STAIRS_03 | city-3 | 0.33514 | 0.15495 | 0.08699 | yes |
| STAIRS_03 | IID raw | 0.03081 | 0.10394 | 0.08619 | — |
| STAIRS_03 | IID + middle-coloured | 0.02900 | 0.11208 | 0.09384 | — |
| WALL_03 | city-3 | 0.11551 | 1.20344 | 0.32707 | yes |
| WALL_03 | IID raw | 0.09301 | 1.02163 | 0.27440 | yes |
| WALL_03 | IID + middle-coloured | 0.09175 | 1.02316 | 0.27481 | yes |

After the STAIRS_03 E_max color correction, **on 91,35%** decreases, flag removed.  STAIRS_01 field decreases **on 37,01%**, but E_max grows **on 9,68%**, flag remains.  WALL_03 has a field that decreases **on 14,99%** but remains strong; flag. Marigold useful for one of the two stages, the general solution of the baked light, this experience has not confirmed. The middle color is returned exactly, the spatial remnants of light are not corrected by this amplification.

On each sheet on the left is a selected city-3 albedo, in the center of a raw IID, on the right is a IID with a target average color. All three columns are our pictures, there are no pixels of the original texture.

![STAIRS_01: city-3, IID, IID color-corrected](marigold-stairs-01.jpg)

![STAIRS_03: city-3, IID, IID color-corrected](marigold-stairs-03.jpg)

![WALL_03: city-3, IID, IID color-corrected](marigold-wall-03.jpg)

## Market cobbles and fortress walls at the gate

Names confirmed by NEWWORLD geometry via ZenKit, no texture export. No additions to the set. Total area – sum of world mesh surfaces NEWWORLD; local – full areas of triangles with a centroid inside a horizontal circle. This is not the visible area of the pixels of the frame. Market: radius 20 m around MARKT, X=10044,136, Z=4239,259 cm. Gate: radius 15 around X=9500, Z=−4650 see the upper quarter in front of the stairs city.jpg. Total bounds and the number of triangles in CSV.

| Texture | Location | Locally, m² | NEWWORLD, m² |
|---|---|---:|---:|
| `NW_MISC_OLDSTONEPATH_01.TGA` | The main paving stones of the market MARKT | 530.481 | 3685.953 |
| `NW_MISC_OLDSTONEPATH_WAY_01.TGA` | The squatting of the squats in the market MARKT | 145.134 | 871.052 |
| `NW_MISC_STRONG_STONEWALL_01.TGA` | Main masonry of fortress walls and retaining walls of the ramp in front of the gates of the upper quarter | 447.931 | 8927.385 |
| `NW_MISC_STRONG_STONEWALL_SIDE_01.TGA` | Front gate block around the upper quarter arch | 145.002 | 1652.576 |
| `NW_MISC_STRONG_STONEWALL_ENTRANCE_01.TGA` | The arch of the gate of the upper quarter | 10.640 | 255.902 |
| `NW_MISC_STRONG_STONEWALL_BLOCKBORDER_01.TGA` | Upper and end contours of fortress walls and ramp at the gate | 228.181 | 4384.958 |
| `NW_MISC_STRONG_STONEWALL_ROUNDBORDER_01.TGA` | The cornice directly above the arch of the gate of the upper quarter | 30.924 | 759.090 |

## Checks

- `uv run --no-project --with numpy --with scipy --with pillow --with pytest pytest -q scripts/content/`: **480 passed, 19,11 with**, exit 0. Complete regression of the project and the game were not required: the engine / conversation did not change.
- `python3 scripts/content/map_textures.py check`: **71 line**, new fields and old rules; exit 0.
- decoder C++ `--self-test`: **15/15**, exit 0. Assembly through `measure-originals.sh` and fresh unloading - **71/71**, all values coincide with the CSV; previous 19 columns matched to HEAD unchanged. No pixel exits.
- Plan: **71 string / 60 allowed / 53 known axes**, **≤5,41%** error, modules scale 1;  **58/58** detector, control tags **8/8 + 3/3**.
- Marigold: **3/3**  GPU run on the first attempt, exit 0;  **3/3** color is allowed, service restored.
- Selection Regression and reuse: Five new cases, including the present city-1 recipe without a brightness target, unattainable color, source preservation and repeatability. Real HAFENKAI_BODEN_01 checked in time directory: RGB **0,01356578 → 0,000096924** error, other cards and original PNG saved. No new model runs for these corrections were available.

The next step uses these numerical targets for the new generation pilot and the subsequent game. The two remaining Marigold signals and unknown periods require review when selecting materials; this step does not automatically accept or connect anything.
