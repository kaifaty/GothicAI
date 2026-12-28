# Incident radiance on fixed gather rays

[Issue #3018](https://github.com/kaifaty/GothicAI/issues/3018) follows the [intersection audit](../2026-12-28-gather-audit/README.md). Does replacing screen radiance with a path-traced estimate on the same rays recover the lost light? Keep the [two-target 20% threshold and individual tolerance](../2026-12-28-gather-rotated/README.md#decision-rules-and-reproduction). This is an offline diagnostic. The patch is outside the build.

## Reproduction and precision

Apply [incident.patch](incident.patch) alone to c8e8c28b2e23ebf5c8d74daedcc32c8077ae1496. Use the same binary for both probe and PT captures, following the [previous settings, shot order and filenames](../2026-12-28-gather-audit/README.md#reproduction). Keep incidentN.bin beside auditN.bin and tapsN.bin. Run [measure.py](measure.py) with NumPy from the capture root once with argument room and once with game. The planned ceiling was six game and eight room launches, including retries.

The shot shader follows each of the eight fixed cosine-weighted rays from 0.5 cm above the receiver. It evaluates the PT loop from bounce one, with unit throughput, PT texture filtering, the stochastic light tree, direct illumination at the first hit and the usual subsequent bounces. It continues beyond 45 cm to include distant light and sky. The independent camera PT omits primary direct light. Both operate before tone mapping. The receiver gain includes exposure and albedo once.

Each incident record contains two groups of eight float32 RGBA vectors. RGB averages four continuation seeds per direction and group. Alpha holds first distance. Require identical group distances, matching short-hit classifications and agreement within 0.01 cm for RT hits. Keep directions and seeds fixed across repeats. Treat a signed effect as unresolved if its sign reverses or its magnitude is below the group spread. Continuation noise is the spatial standard deviation of half the difference between group estimates. It excludes finite angular sampling, camera PT noise and scene drift. The eight directions do not integrate a continuous hemisphere exactly.

## Accounting

A and B capture probe and pilot light. For each receiver, U is applied diffuse probe light including contact AO. S and T are screen and PT contributions in receiver units. H selects accepted rays after sharing tests, p is their fraction and M is the mean of all eight T values. Angle brackets sum over eight slots and divide by eight, including rejected slots as zeros. Before half-float rounding the pilot change is

    B − A ≈ <H(S − T)> + p(M − U) + <H(T − M)> + cap

The terms measure incoming error, baseline level, selection and the original channel clamp. The script checks closure per channel and pixel against replay. Selection compares the actual directions to an equal fraction of the full eight. The average over cyclic shifts of H would remove this term. The level term includes differences between GI and this particular quadrature.

Cell repeats center rays with receiver gain. Pixel uses the receiver's own rays. Match5 and far separate accepted short RT hits by 5 cm first-point agreement. False means no short RT hit, missed includes short hits rejected by sharing. Energy columns average over the entire region. Missing screen estimates are blank.

Sector replaces uniform subtraction with the [directional proxy](../2026-12-28-gather-audit/README.md#light-controls), normalized per channel to recover U over all eight slots. Incoming uses T on H with uniform removal. Both uses T and sector removal on H. RT expands to all first hits within 45 cm with sector removal, RT_mean uses uniform removal there. Full uses all active directions. PT substitutions omit the screen clamp. Sector weights approximate the raw probe field and cannot recover the exact filtered SH contribution. Centered and uniform compare spatial Y residuals with a constant gain on A fitted to the same mean. Y and RGB errors use the prior relative mean definitions.

## Room

Four RTX 3090 runs at 640×480 with 481 camera PT frames per lamp side. In the narrow gap all 340 shared accepted rays meet Match5. The [energy table](room-energy.csv) shows that the screen overestimates incoming Y on both sides. Red-side screen and PT contribute 0.01055 and 0.00694, white-side 0.00536 and 0.00487. Both continuation groups agree on the sign. Per pixel, 6,450 missed short hits carry 0.13469 and 0.06940 respectively. These are gross contributions before replacing probe light.

[Mean Y error](room.csv) on red and white goes from 20.69/30.59% in A to 17.56/28.24% in B. Correcting only incoming light gives 19.56/28.71%. The extra screen light was compensating for the dark baseline. Per-pixel RT with sector removal reaches 4.42/10.57%, but centered errors of 0.01839/0.01632 include estimated continuation noise of 0.01690/0.01462. Equal-mean scaling gives 0.00874/0.00552. These samples cannot establish a spatial improvement.

## Game

Four valid 1920×1080 RTX 3080 runs in pilot, PT, PT, pilot order, 370/370/639 camera PT frames in each reference. Two earlier launches were excluded, one with an intermediate base rejected at startup and one at 800×600. The valid runs used the native base and the [PID and window class lookup](../2026-12-26-gi-baseline/README.md) without a visibility predicate. All room and game regions passed the first-distance and integration checks.

### Lower board

[Energy balance](game-energy.csv) in millionths of linear Y averaged over the whole board. Each row uses the same accepted cell rays. Signs describe changes from A to B.

| Term | Pair 1 | Pair 2 |
|---|---:|---:|
| Screen minus PT incoming | −41.57 | −42.44 |
| Level at the accepted fraction | −26.20 | −26.82 |
| Selection relative to all eight directions | −273.78 | −271.31 |
| Clamp | −0.010 | −0.002 |
| Total replay change | −341.57 | −340.57 |

In pair one the pilot removes 599.55 and returns 257.99. PT returns 299.57 on those same rays. Even a perfect estimate of that sampled incoming term would still leave a deficit of about 300. The accepted directions carry much less light than a uniform share of this receiver's hemisphere. Selection accounts for about 80% of the observed loss, incoming error about 12%. The remaining level term is smaller than the spread of the continuation groups (−43.40 vs −8.99 in pair one), so its magnitude is unresolved. Both groups show large selection losses (−265.51 and −282.05) and incoming losses (−32.64 and −50.51). The second capture uses the same seed schedule.

The effect survives per-pixel evaluation (selection −261.47 and −262.19). In the first cell replay Match5 alone has incoming error −45.97, distant hits +4.39 and false hits +0.006. The false-hit sign is unresolved (+0.032 vs −0.020 across groups). Directional removal reduces the debit to 504.43, recovering 95.12 of the loss. This is a separate substitution experiment, not an additional term in the balance. It captures only part of the directional difference. The data cannot assign the entire selection term to an implementation error. Nearby surfaces really are dark and the probe field can already include some of their occlusion.

### Coverage and quality

[Errors](game.csv) for pair one in percent, Y / RGB. Gain uses the relative reduction of median shelf and wheel Y error. Detail is inside the wheel and excluded from both medians.

| Variant | Shelf | Wheel | Detail | Upper | Lower | Gain % |
|---|---:|---:|---:|---:|---:|---:|
| A | 32.26 / 29.69 | 18.30 / 18.13 | 35.64 / 35.58 | 1.80 / 2.39 | 4.93 / 5.08 | 0 |
| B | 28.43 / 25.97 | 16.51 / 16.35 | 26.23 / 26.25 | 1.60 / 2.18 | 13.09 / 12.76 | 11.11 |
| Cell incoming | 28.53 / 26.06 | 16.40 / 16.20 | 30.03 / 29.85 | 1.56 / 2.14 | 12.10 / 11.81 | 11.13 |
| Cell sector | 30.43 / 27.89 | 17.80 / 17.66 | 30.58 / 30.58 | 1.22 / 1.80 | 10.82 / 10.47 | 4.62 |
| Cell both | 30.52 / 27.97 | 17.69 / 17.51 | 34.38 / 34.17 | 1.18 / 1.76 | 9.82 / 9.52 | 4.65 |
| Pixel RT | 17.03 / 15.07 | 4.22 / 4.25 | 34.51 / 34.45 | 0.39 / 1.49 | 12.83 / 12.56 | 57.98 |

The screen misses 131,800 of 151,342 short RT hits on the shelf and 54,464 of 65,307 on the wheel in pair one, counting individual pixels. Those missed directions return 125 and 130 millionths against sector debits of 573 and 905. Including them darkens two overlit regions. The lower board is already too dark. Its missed rays return 172 against a debit of 319, further increasing the error.

Pixel RT improves centered Y error relative to equal-mean scaling on shelf (0.002568 vs 0.002581) and wheel (0.005427 vs 0.005654), with the same ordering in pair two. The board worsens (0.002762 vs 0.002390). Four-mask median Y errors are 11.62/11.64% for A, 14.80/14.81% for B and 8.52/8.53% for pixel RT. Pair two confirms a 58.67% target gain but lower-board error rises from 4.98% to 12.84%, beyond both two points and repeat spread. Even the full fixed hemisphere is a poor camera reference on the upper board (125.02/125.59% Y error). Its two continuation groups agree closely on mean Y (0.01740 and 0.01724 in pair one). More continuations alone do not address angular sampling or differences from camera receivers.

## Decision

Keep #2665 blocked. Correcting incoming radiance on the selected rays barely changes target gain. Full short-range RT can exceed the target but fails the individual tolerance. Keep production GI unchanged. Before another spatial pilot, test whether the probe contribution from near geometry can be isolated and replaced without subtracting unrelated distant light. Vary first directions separately from continuation seeds and compare to camera PT. No motion or timing claim follows from these diagnostic captures.
