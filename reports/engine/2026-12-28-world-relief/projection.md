# Projected shading on the staged Khorinis pack (#2945)

## Decision

The [#2857 method](../../content/2026-11-landscape-pilot/b3-rock-material.md#shared-projection-gradients-2857)
allows **+0.200 ms per view** for median surface cost on the road, ledge
and slide. The road passes. The other three views are diagnostic.
The ledge exceeds the limit by 0.022176 ms and the slide by 0.021120 ms.
The owner accepted these two exceptions for #2946. The limit stays unchanged.
The dense view references more maps than the ledge but costs less.
All six views already exceed 8.33 ms at full GPU p95 in A.

Keep the pilot assignments on the ledge. The [inventory](README.md) shows
194,515 rock pixels on `NW_NATURE_STEIN_02.TGA` versus 3,354 on 03 at the
ledge, and 190,712 versus 8,180 at slide end. These are inventory samples,
not GPU counters. Both entries match the rollback index and use the same
8K `landscape_rock` set with 11.5 m repeat, 24 cm range and subdivision
cap 8. Only 02 has the grass fringe. Restoring those two entries is an
identity operation. No installed content changed.

On the ledge, median Resolve rises from 1.716 to 1.934 ms and Disp from
0.120 to 0.123 ms. During the slide they go from 1.667 to 1.886 and
0.120 to 0.122 ms. The five approximate one-second slide windows add
0.178, 0.237, 0.224, 0.234 and 0.230 ms to surface time.
This points to close-up material evaluation (#2393). The pair cannot
attribute cost to individual maps or isolate GBuffer or shadow work
(#2392). Keep a single shipping rendering path.

## Protocol and budget

One exclusive RTX 3080 10 GiB session, Vulkan, TAA, 2560×1440, noon,
seed 73013. One build of `d7f80dbd2` with a temporary comparison patch.
A uses mesh UV for rock shading, B uses projected shading. Both use
world height, the same grass fringe, LOD, lighting and [63 material
records](staging.md). The first attempt stopped before any samples.
The authorized replacement pair started sampling after the first
20 s warm-up. Each stationary view warms for 20 s. Each measurement
lasts 5 s. The slide moves 3 m along the ledge. The turn moves from
x = 321.38 m to 318.94 m while facing the adjacent slope.

Before launch we allowed 600 MiB for unique DDS payload and 8192 MiB
device use to leave 2 GiB on this card. With mips, 61 shared files need
555.33 MiB versus 3344.67 MiB counted per reference. The reverse Akil
road view leads the inventory with 27 maps (353.33 MiB), followed here
by the arch (21, 310 MiB), ledge (15, 288 MiB) and cave approach (15, 258.67 MiB).
The full set bounds unique map overlap during a turn. These are file
sizes, not allocated VRAM. The [arch repair](profile.md) adds one vertex
and two triangles, taking the GLBs from 49,752,492 to 49,755,216 bytes.
All 403 cooked cells verified (72,666,480 bytes). Of 473,504 triangles,
1,280 go to cloth and 472,224 to collision.

## Measurements

Milliseconds. Surface is the median of per-frame sums of all
`VisBuffer-Disp*` and `VisBuffer-Resolve*` GPU passes. Deltas use
unrounded medians. Margin is 8.33 minus full GPU p95. All attempts in
these windows had valid GPU times.

| View | Mode | Frames | Surface | Delta | GPU p50 | p95 | p99 | Margin |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| Road | A | 589 | 1.379 | | 8.255 | 8.412 | 8.520 | −0.082 |
| Road | B | 576 | 1.507 | +0.127 | 8.462 | 8.643 | 8.885 | −0.313 |
| Ledge | A | 577 | 1.836 | | 8.469 | 8.599 | 8.665 | −0.269 |
| Ledge | B | 561 | 2.058 | +0.222 | 8.698 | 8.860 | 9.098 | −0.530 |
| Slide | A | 565 | 1.787 | | 8.628 | 8.890 | 9.048 | −0.560 |
| Slide | B | 551 | 2.008 | +0.221 | 8.880 | 9.078 | 9.372 | −0.748 |
| Dense | A | 568 | 1.558 | | 8.686 | 8.755 | 8.977 | −0.425 |
| Dense | B | 564 | 1.658 | +0.100 | 8.645 | 8.821 | 8.963 | −0.491 |
| Turn | A | 564 | 1.312 | | 8.711 | 8.979 | 9.181 | −0.649 |
| Turn | B | 567 | 1.409 | +0.098 | 8.673 | 8.966 | 9.157 | −0.636 |
| Control | A | 510 | 0.995 | | 9.561 | 9.984 | 10.103 | −1.654 |
| Control | B | 523 | 1.057 | +0.062 | 9.411 | 9.806 | 9.902 | −1.476 |

The [#2946 audit](khorinis.md) found that both runs fell back without
the ground carpet. The 61 maps and timings here describe that original
bake. The restored 12 carpet maps are outside these measurements.

Both modes peaked at 4475 MiB device use with at least 5579 MiB free
at 250 ms sampling. Outside steady windows, streaming waits occupied
112/110 ms at the ledge, 73/68 ms on the dense view and 809/663 ms on
the control jump (A/B wall time). At the control, peak update took 95.86/87.72 ms,
individual page publication peaked at 32.56/12.88 ms, and visible texture
shortfall peaked at seven in both modes. All waits completed with zero
missing near objects. A turn upload took 5.31 ms in A. Recorded frame
upload waits remained zero throughout both sets of measured windows.

## Paired captures

See `~/.local/share/gothic-ai/relief2938/2945/retry/compare45-{1..4}.jpg`
(A left, B right), with full frames in `uv45` and `tri45`. Road landmarks
match. Projected cracks align with the large ledge blocks and remain
recognizable after the shift and slide. The dense slope looks smoother
on the right. The arch shows little change. The [shadow wedge](shadow.md)
persists in both modes. The outbound and return shots show no obvious
new gap, but stills cannot rule out flicker. The control is outside the
tuning area. Its camera sees exposed slabs and ends against a rock.
It cannot validate a cave interior or ceiling for #2946.
