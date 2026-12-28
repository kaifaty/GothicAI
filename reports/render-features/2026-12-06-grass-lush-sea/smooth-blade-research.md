# Study: steps "in the" blade of grass near (geometric facetization and diagonal fracture UV)

Date: 2026-12-07
Context: `feat/grass-lush-sea` branch, parsing of artifacts on 4K macro-crope (`grass_lush_sea_v2` → `v4`, 3×crope `blade_zoom3x.png`).

---

## 1. What it looks like in practice - diagnosis with numbers

Transition from `3` segments (`v2`) to `7` segments (`v4`) the fractures on the front blade of grass have indeed become **there are fewer, but more** (`2 → 6` joints). 3×- `v4` (`blade_zoom3x.png`) increase and calculation of `grass.vert` geometry showed **three-way** of the folding factor:

### 1.1. Discrete polygonal arc (`> 1 px` chord errors in `7` segments)
In `grass.vert`, the blade of grass near bends together to **`95°` (`1.66 рад`)** (`lean0 + archScale + droop + curl`). For a large front blade of grass length **`~400 px`** in 4K (`0.3–1.2 м` from the camera), the radius of curvature `R ≈ 255 px`, chord error (sagitta) `e = (400 / N)² / (8 · R) = 78.4 / N²`:

| Segments `N` | Max. corner at the junction (from `bladeDir`) | Deflection of `e` chord (on the 400 px stem) | Visual assessment in macro 4K |
|---:|---:|---:|---|
| 3 (`v2`) | **33.0°** | **8.71 px** | 2 "knee-deep" |
| 5 (`v2` hero) | **19.9°** | **3.14 px** | 4 shattering |
| 7 (`v4`) | **14.3°** | **1.60 px** | 6 small, but still >1 px facet |
| 10 | **10.0°** | **0.78 px** | It is almost smooth, on contrasting strips it is still read |
| **14** | **7.1°** | **0.40 px** | **The subpixel error of the chord (`< 0.5 px`)** |
| **16** | **5.9°** | **0.31 px** | **Visually indistinguishable from smooth splice** |

### 1.2. Diagonal fracture of UV within each segment (*Trapezoid Quad Shear*)
Each stem segment in `grasspack.h` is **trapezoid** (`grassBladeProfile(t)` + `twAng` + different the length of the inner and outer edges of the arc,)broken down into **2 flat-triangle** `(v0,v1,v2)` and `(v1,v3,v2)`.
In `grass.vert`, the coordinate `outBlade.x = atlasU` is linearly transmitted. GPU interpolates it affinally within each triangle separately – as a result of **diagonally, the `(v1, v2)` of each quad**, the lines of constant `U` (all longitudinal veins) make an additional angular fracture. In `7` segments, this gives **12–13 slack-break** instead of smooth lines.

### 1.3. "Velvet" contrast of longitudinal veins (effect of vernier ruler)
The human eye has vernier visual acuity (~5–10 of angle seconds – an order of magnitude higher than the pixel resolution) precisely to the point of view of the eye **parallel-line**. In `grassbladeatlas.cpp` (`Specs`: `5.0..6.5` veins `veinRelief = 0.36..0.44`) and `grass.frag` (`nStr = 1.20`) 5–6 contrasting and the silk turns every silk into a silk which increases the visibility of both segment joints and diagonal fracture by 2–3 times UV.

### 1.4. Granularity of `2×2 м` squares in `grassdraw.cpp`
`grassdraw.cpp` selects `links` per square **`2×2 м`**. Therefore, the threshold `lodDist < 200 см` in `v4` translating `7` segments all grasses up **`~4.8 м`** (`~5 000` records) although macro-sized blades of grass (`> 200 px` in the frame) sit only in `0–1.5 м` (`~250–600` records - almost 10 times less).

---

## 2. How to solve it in other engines and what are the traps there

1. **Projective (uniform) UV interpolation for trapezoids** (Nathan Reed, *Quadrilateral Interpolation*, 2012; alternative — `invBilinear` Inigo Quilez):
   - **Essence:** from the top shader instead of `(u)` is transmitted `(u * across, across)`, in fragmentary is made `u = uW / w`. For trapezoids with parallel bases, this gives **mathematically** interpolation without a diagonal seam (`0` additional triangles, `1` pixel division).
   - **Trap:** pure projective scheme is ideal for flat trapezoids; in strong 3D twisting (`twAng`), the residual artifact is minimal if the segments are short (`N ≥ 12`), and `u` is normalized at the local coordinates of the stem `[-0.5..+0.5]` before packing into the atlas strip `stripIdx`.

2. **Extra-Near-Segment Multi-Segment LOD (Ghost of Tsushima, UE5/Nanite, RDR2, Horizon):**
   - **Ghost of Tsushima (Sucker Punch, GDC 2021):** cubic Bezier, near LOD to 15 vertices (`7` segments), but **noncontrast longitudinal stripes in texture** is only a soft vertical gradient and smooth V normal across width.
   - **Jahrmann & Wimmer / Hardware Tessellation (`tesc`/`tese`):** dynamic splitting to `12–16` segments by height at the camera (itself by screen size).
   - **The hardware tessellation trap:** open-world 300k+ grass grasses (especially under the MoltenVK/Metal) `tesc`/`tese` lose simple LOD instantaneous throughput and piplin switching. In modern AAA (UE5, Horizon, RDR2) for grass uses **discrete Instant LOD Levels** (or Mesh Shaders) rather than hardware tessellation.

3. **Curve-adaptive distribution of nodes `t(k)`:**
   - Instead of uniform `t = k / N` (where the first 15% near the ground is almost straight), the nodes are thickened in the zone of maximum bending (`t ∈ [0.25..0.95]`), reducing the maximum angle at the junction by ~15–20% with the same number of triangles.

---

## 3. What our Jivat engine can do - code audit

- **`packIndices(pack)` (`grasspack.h`):** index buffer `uint16_t` with `PackSizes.back() = 64`. Upper limit on the record - `65535 / 64 = 1023` vertices.
  - For **`Clump3MacroLink` (`3 × 14` segments)**: `3 × 29 = 87` vertices (`64 × 87 = 5 568 << 65 535`), `81` triangle.
  -  **`Clump3MacroLink` (`3 × 16` segments)**: `3 × 33 = 99` vertices (`64 × 99 = 6 336 << 65 535`), `93` triangle.
- **The price of the ultranear belt `lodDist < 60 см`** (1–4 the nearest square of `2×2 м`, covers all blades of grass in `0–2.6 м` from the lens - i.e. **100%** macro-grass):
  - `~800–1 100` × `+42` triug. relative (to the base records `7+7+7`) ≈ **`+35–45k` triangle**.
  - If `Clump3UltraLink` (`7+7+7`) is returned to the narrow `0.6–1.8 м` belt at the same time (instead of `0–2.0 м`),  `meadow_dense` ’s final budget will be **lower `v4`** (`~1.55M` vs. `1.65M`), while the camera will see the camera up close **subpixel-smooth 14-segment arcs (`0.40 px`)**!
- **Texture and shader (`grass.vert`, `grass.frag`, `grassbladeatlas.cpp`):**
  -  `outBlade` (`vec4`) has all 4 channels; can transmit `(side * across, t, across, stripAndFlags)` (or a separate `vec2`) for precise projective interpolation of `side` without diagonal seam – `0` of the extra triangles is stored `early_fragment_tests` (`0` `discard`).
  - The contrast of secondary veins in `grassbladeatlas.cpp` (`Specs`) and `nStr` in `grass.frag` is adjusted by 5 lines (leaving the natural central keel and the lively fine texture of the sheet, removing "the velvet stripes").

---

## 4. Purpose, method of decision and acceptance criterion

- **Goal:** on 4K macro-crope (`0.3–1.5 м`, 3 x zoom), the stems of the grass grasses appear as **smooth organic arcs without visible angular joints and without diagonal zigzag veins**, without growth of RAM/CPU and without loss of Early-Z.
- **Recommended solution (3 step together):**
  1. **Projective UV Interpolation of Trapez (Reed 2012)**  `grass.vert` + `grass.frag` – removes the diagonal fracture of the bands within each quad (`0` triangles).
  2. **Extra-near macro belt of `14` segments (`Clump3MacroLink`, `lodDist < 60 см` – covers `0–2.6 м`) + `Clump2MacroLink` (`12` segments in the `< 60 см` forest) + curvature-adaptive pitch `t`** — reduces chord error from `1.60 px` to **`≤ 0.35 px` (subpixel)** and the angle at the junction with `14.3°` to **`≤ 6.5°`**, with a general budget lower `v4`.
  3. **Softening of the "velvet" contrast of secondary veins**  `grassbladeatlas.cpp` / `grass.frag` (preserving central keel relief and botanical texture).
- **Acceptance:** 3× crop of the same front blade of grass in `meadow_macro_close.png` (comparison `v2` / `v4` / `v5`),  `east_forest_low.png`, `meadow_dense.png` (Triangle Budget ≤ `v4`), `gothic-grass-test` (`placementKept` not affected).
