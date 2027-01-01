# Checking chunk geometry: Python, NumPy or Rust (#2879)

[Issue #2879](https://github.com/kaifaty/GothicAI/issues/2879), part of #2875. **Decision:** `same_geometry` compares triangles with NumPy, about 12 times faster than the Python loops. `open_edges` stays as it was. No Rust.

## How it was measured

Ten real pairs, the base chunks of NEWWORLD and the chunks of the staging set cityroofs-test-6: 898–15,457 triangles in the base, 1,150–37,673 in the edited chunk. For scale, half of the 403 base chunks have at most 120 triangles and a tenth more than 3,398. dev-ubuntu (Ryzen 9 9955HX), Python 3.12.13, NumPy 2.2.3, one process on the shared queue. Every stage ran five times. The table gives the sum over the pairs of the fastest run, and the largest pair, 0_-1. All rows are in [stages.csv](stages.csv), and [measure.py](measure.py) repeats them.

The bar was set before the first run: the whole command gets at least 30 % faster and saves a second on a large chunk, with no more memory.

## Where the time goes

| Stage | Ten pairs, ms | 0_-1, ms | Share of check |
|---|---:|---:|---:|
| Source triangles | 1,054 | 295 | 30 % |
| Border vertices | 833 | 203 | 24 % |
| **Open edges** | 695 | 173 | 20 % |
| Vertex light | 382 | 57 | 11 % |
| Ids of the neighbour chunks | 262 | 36 | 7 % |
| Reading both chunks | 132 | 34 | 4 % |
| `check`, whole | 3,524 | 838 | 100 % |
| **`same_geometry`**, base and edited | 2,956 | 713 | separate command |
| **`same_geometry`**, equal chunks | 3,866 | 1,132 | separate command |

**Open edges.** Taking the loop away completely would speed `check` up by 20 % and save 0.17 s on the largest pair. That is below the bar whatever language does it. A NumPy prototype gave the same edges on all ten pairs about four times faster, 0.05 s instead of 0.19 s on that pair, and was not kept.

**same_geometry.** Nearly all of its time was the tuples of the corners. NumPy brings the ten pairs from 2,956 to 253 ms and the equal ones from 3,866 to 312 ms.

## The command

A fresh process with the imports, `same_geometry(full=True)`, seven runs of each version in turn, median:

| Chunk | Compared with | Before | After | Peak memory |
|---|---|---:|---:|---:|
| 0_-1, 37,673 triangles | itself | 1,304 ms | 228 ms | 173 → 65 MB |
| 0_-1 | base | 864 ms | 239 ms | 120 → 58 MB |
| 0_0, 29,468 triangles | itself | 1,033 ms | 212 ms | 142 → 55 MB |
| −2_−3, 15,493 triangles | itself | 612 ms | 180 ms | 89 → 43 MB |
| −2_−4, 1,150 triangles | itself | 205 ms | 108 ms | 35 → 31 MB |

It passes the bar where the largest chunk equals the other one. In the remaining rows the share is met and the saving is below a second. The change needs no new dependency and six more lines, so it was kept. The function now takes 0.09 s on the largest chunk, at least a third of it reading the files. Rust could save at most the rest, for an extension to build and install on three systems. It was not written.

`build` and `build-region` also call `same_geometry` when a published chunk exists, but Blender runs first there. The whole build was not timed.

## The same answers

`measure.py parity` compares both versions over the ten pairs and 51 base chunks. In three rounds of four the primitives are damaged at random: another order, another first corner, the other winding, a triangle twice, a corner twice, one bit of UV, the sign of zero, normals with colour and `_VERTEX`, another material. All 488 comparisons gave the same text, 349 of them with differences. `test_same_geometry_ignores_order` now holds the first corner, the winding, the count and the sign of zero.

`canonical_triangles` returns byte strings instead of tuples of numbers. Their order inside a material is another one, and only `same_geometry` uses them.
